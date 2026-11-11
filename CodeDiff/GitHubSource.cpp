#include "pch.h"
#include "GitHubSource.h"
#include "GitHubClient.h"
#include "StringHelpers.h"
#include <map>

using nlohmann::json;

namespace {
	// what GitHub lists at most: a pull request's or a commit's files (3000), a compare's (300)
	constexpr size_t MaxFiles = 3000;
	constexpr size_t MaxCompareFiles = 300;
	constexpr size_t MaxCacheBytes = 64 << 20;

	std::wstring Text(json const& value) {
		return value.is_string() ? Strings::FromUtf8(value.get<std::string>()) : std::wstring();
	}

	std::wstring Member(json const& object, std::initializer_list<char const*> path) {
		json const* node = &object;
		for (auto name : path) {
			if (!node->is_object() || !node->contains(name))
				return {};
			node = &(*node)[name];
		}
		return Text(*node);
	}

	std::wstring FirstLine(std::wstring text) {
		if (auto end = text.find_first_of(L"\r\n"); end != std::wstring::npos)
			text.resize(end);
		return text;
	}

	std::wstring ShortSha(std::wstring const& sha) {
		return sha.substr(0, 7);
	}

	// a ref of FileEntry: owner/repo@sha
	std::wstring MakeRef(std::wstring const& repo, std::wstring const& sha) {
		return repo + L"@" + sha;
	}

	bool SplitRef(std::wstring const& ref, std::wstring& repo, std::wstring& sha) {
		auto at = ref.rfind(L'@');
		if (at == std::wstring::npos)
			return false;
		repo = ref.substr(0, at);
		sha = ref.substr(at + 1);
		return true;
	}

	// a file of a pull request's, commit's or compare's "files"
	FileEntry ToFile(json const& item, std::wstring const& oldRef, std::wstring const& newRef) {
		FileEntry file;
		auto name = Text(item.value("filename", json()));
		auto previous = Text(item.value("previous_filename", json()));
		auto status = item.value("status", std::string());
		file.Additions = item.value("additions", -1);
		file.Deletions = item.value("deletions", -1);
		if (status == "added") {
			file.Status = FileStatus::Added;
			file.NewPath = name;
		}
		else if (status == "removed") {
			file.Status = FileStatus::Deleted;
			file.OldPath = name;
		}
		else if (status == "renamed") {
			file.Status = FileStatus::Renamed;
			file.OldPath = previous.empty() ? name : previous;
			file.NewPath = name;
		}
		else if (status == "copied") {
			file.Status = FileStatus::Added;
			file.NewPath = name;
		}
		else {
			// modified, changed (the mode), unchanged
			file.Status = status == "unchanged" ? FileStatus::Identical : FileStatus::Modified;
			file.OldPath = file.NewPath = name;
		}
		if (file.HasSide(false))
			file.OldRef = oldRef;
		if (file.HasSide(true))
			file.NewRef = newRef;
		return file;
	}

	std::wstring EncodeRef(std::wstring const& ref) {
		// branch names keep their '/', cross-fork refs their ':'
		return Strings::UrlEncode(ref, "/:");
	}
}

struct GitHubSource::Cache {
	std::mutex Lock;
	std::map<std::wstring, std::string> Files;	// by ref:path
	size_t Bytes{ 0 };
};

GitHubSource::GitHubSource(GitHubTarget target, std::wstring const& apiUrl) : m_Target(std::move(target)),
	m_Client(std::make_shared<GitHubClient>(m_Target.Host, GitHubUrl::GetApiUrl(m_Target.Host, apiUrl))),
	m_Cache(std::make_shared<Cache>()) {
}

std::wstring GitHubSource::GetTitle() const {
	switch (m_Target.Kind) {
		case GitHubKind::PullRequest: return std::format(L"{}#{}", m_Target.Repo, m_Target.Number);
		case GitHubKind::Commit: return std::format(L"{}@{}", m_Target.Repo, ShortSha(m_Target.Sha));
		case GitHubKind::Compare: return std::format(L"{} {}{}{}", m_Target.Repo, m_Target.Base, m_Target.ThreeDot ? L"..." : L"..", m_Target.Head);
	}
	return m_Target.Repo;
}

std::wstring GitHubSource::GetDescription() const {
	return m_Target.ToString();
}

std::wstring GitHubSource::GetDisplayPath(FileEntry const& file, bool right) const {
	std::wstring repo, sha;
	SplitRef(right ? file.NewRef : file.OldRef, repo, sha);
	return std::format(L"{}  @ {}", right ? file.NewPath : file.OldPath, ShortSha(sha));
}

std::wstring GitHubSource::GetPatchPath(FileEntry const& file, bool right) const {
	return right ? file.NewPath : file.OldPath;
}

bool GitHubSource::Enumerate(SourceListing& listing, std::atomic<int>& progress, std::stop_token stop, std::wstring& error) const {
	try {
		switch (m_Target.Kind) {
			case GitHubKind::PullRequest: return ListPullRequest(listing, progress, stop, error);
			case GitHubKind::Commit: return ListCommit(listing, progress, stop, error);
			case GitHubKind::Compare: return ListCompare(listing, progress, stop, error);
		}
	}
	catch (std::exception const& e) {
		// a JSON value of an unexpected type
		error = L"GitHub's answer wasn't as expected: " + Strings::FromUtf8(e.what());
	}
	return false;
}

bool GitHubSource::ListPullRequest(SourceListing& listing, std::atomic<int>& progress, std::stop_token const& stop, std::wstring& error) const {
	auto repo = m_Target.GetRepo();
	json pr;
	if (!m_Client->GetJson(std::format(L"/repos/{}/pulls/{}", repo, m_Target.Number), pr, stop, error))
		return false;

	auto baseRepo = Member(pr, { "base", "repo", "full_name" });
	auto headRepo = Member(pr, { "head", "repo", "full_name" });
	auto baseSha = Member(pr, { "base", "sha" });
	auto headSha = Member(pr, { "head", "sha" });
	if (baseRepo.empty())
		baseRepo = repo;
	// the fork may be gone; its commits are still in the base repository
	if (headRepo.empty())
		headRepo = baseRepo;
	if (baseSha.empty() || headSha.empty()) {
		error = L"GitHub didn't say the pull request's commits.";
		return false;
	}

	// the files are against the merge base (base.sha is the base branch's tip, which may have moved on)
	auto mergeBase = baseSha;
	json compare;
	std::wstring compareError;
	if (m_Client->GetJson(std::format(L"/repos/{}/compare/{}...{}", baseRepo, baseSha, headSha), compare, stop, compareError)) {
		if (auto sha = Member(compare, { "merge_base_commit", "sha" }); !sha.empty())
			mergeBase = sha;
	}
	else if (stop.stop_requested()) {
		return false;
	}

	std::vector<json> items;
	if (!m_Client->GetPaged(std::format(L"/repos/{}/pulls/{}/files", repo, m_Target.Number), nullptr, MaxFiles, items, &progress, stop, error))
		return false;
	auto oldRef = MakeRef(baseRepo, mergeBase), newRef = MakeRef(headRepo, headSha);
	for (auto& item : items)
		listing.Files.push_back(ToFile(item, oldRef, newRef));

	auto title = Text(pr.value("title", json()));
	listing.Title = std::format(L"{}#{}", m_Target.Repo, m_Target.Number);
	listing.Description = std::format(L"{}#{}: {}  ({} ← {})", repo, m_Target.Number, title,
		Member(pr, { "base", "ref" }), Member(pr, { "head", "label" }));
	if (auto changed = pr.value("changed_files", 0); changed > (int)listing.Files.size())
		listing.Warning = std::format(L"The pull request changes {} files; GitHub lists only the first {}.", changed, listing.Files.size());
	return true;
}

bool GitHubSource::ListCommit(SourceListing& listing, std::atomic<int>& progress, std::stop_token const& stop, std::wstring& error) const {
	auto repo = m_Target.GetRepo();
	std::vector<json> items;
	json commit;
	if (!m_Client->GetPaged(std::format(L"/repos/{}/commits/{}", repo, EncodeRef(m_Target.Sha)), "files", MaxFiles, items, &progress, stop, error, &commit))
		return false;

	auto sha = Text(commit.value("sha", json()));
	std::wstring parent;
	if (auto& parents = commit["parents"]; parents.is_array() && !parents.empty())
		parent = Text(parents[0].value("sha", json()));
	// a root commit: everything is added (its files have no old side)
	auto oldRef = parent.empty() ? std::wstring() : MakeRef(repo, parent);
	for (auto& item : items) {
		auto file = ToFile(item, oldRef, MakeRef(repo, sha));
		if (parent.empty()) {
			file.OldPath.clear();
			file.OldRef.clear();
			file.Status = FileStatus::Added;
		}
		listing.Files.push_back(std::move(file));
	}

	listing.Title = std::format(L"{}@{}", m_Target.Repo, ShortSha(sha));
	listing.Description = std::format(L"{}@{}: {}  ({})", repo, ShortSha(sha), FirstLine(Member(commit, { "commit", "message" })),
		Member(commit, { "commit", "author", "name" }));
	return true;
}

bool GitHubSource::ListCompare(SourceListing& listing, std::atomic<int>& progress, std::stop_token const& stop, std::wstring& error) const {
	auto repo = m_Target.GetRepo();
	json compare;
	auto dots = m_Target.ThreeDot ? L"..." : L"..";
	if (!m_Client->GetJson(std::format(L"/repos/{}/compare/{}{}{}", repo, EncodeRef(m_Target.Base), dots, EncodeRef(m_Target.Head)), compare, stop, error))
		return false;

	// the head's commit: the last of the commits if they're all there, else asked for
	std::wstring headSha;
	auto& commits = compare["commits"];
	int total = compare.value("total_commits", 0);
	if (commits.is_array() && !commits.empty() && (int)commits.size() == total)
		headSha = Text(commits.back().value("sha", json()));
	if (headSha.empty()) {
		json head;
		if (!m_Client->GetJson(std::format(L"/repos/{}/commits/{}", repo, EncodeRef(m_Target.Head)), head, stop, error))
			return false;
		headSha = Text(head.value("sha", json()));
	}
	auto oldSha = m_Target.ThreeDot ? Member(compare, { "merge_base_commit", "sha" }) : Member(compare, { "base_commit", "sha" });
	if (oldSha.empty() || headSha.empty()) {
		error = L"GitHub didn't say the compared commits.";
		return false;
	}

	auto oldRef = MakeRef(repo, oldSha), newRef = MakeRef(repo, headSha);
	if (auto& files = compare["files"]; files.is_array())
		for (auto& item : files)
			listing.Files.push_back(ToFile(item, oldRef, newRef));
	progress = (int)listing.Files.size();

	listing.Description = std::format(L"{}: {}{}{} ({} → {}), {} commit{}", repo, m_Target.Base, dots, m_Target.Head,
		ShortSha(oldSha), ShortSha(headSha), total, total == 1 ? L"" : L"s");
	if (listing.Files.size() >= MaxCompareFiles)
		listing.Warning = std::format(L"GitHub lists only the first {} files of a comparison.", MaxCompareFiles);
	return true;
}

bool GitHubSource::LoadText(FileEntry const& file, bool right, DecodedText& text, std::stop_token stop, std::wstring& error) const {
	text = {};
	if (!file.HasSide(right))
		return true;
	auto& path = right ? file.NewPath : file.OldPath;
	auto& ref = right ? file.NewRef : file.OldRef;
	std::wstring repo, sha;
	if (!SplitRef(ref, repo, sha)) {
		error = path + L"\n\nNo commit to read it from.";
		return false;
	}

	auto key = ref + L":" + path;
	{
		std::lock_guard lock(m_Cache->Lock);
		if (auto it = m_Cache->Files.find(key); it != m_Cache->Files.end()) {
			text = TextDecoder::Decode(it->second);
			return true;
		}
	}

	std::string bytes;
	bool found = false;
	if (!m_Client->GetContents(repo, path, sha, bytes, found, stop, error)) {
		error = std::format(L"{} @ {}\n\n{}", path, ShortSha(sha), error);
		return false;
	}
	if (!found) {
		error = std::format(L"{} isn't in {} @ {}.", path, repo, ShortSha(sha));
		return false;
	}
	text = TextDecoder::Decode(bytes);
	{
		std::lock_guard lock(m_Cache->Lock);
		if (m_Cache->Bytes + bytes.size() > MaxCacheBytes) {
			m_Cache->Files.clear();
			m_Cache->Bytes = 0;
		}
		m_Cache->Bytes += bytes.size();
		m_Cache->Files.emplace(std::move(key), std::move(bytes));
	}
	return true;
}
