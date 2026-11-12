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
		// both, even for a side the file isn't on: a comment on a deleted file's lines needs the head's commit
		file.OldRef = oldRef;
		file.NewRef = newRef;
		return file;
	}

	// 2026-01-15T10:22:33Z: 2026-01-15 10:22 (UTC, as GitHub gives it)
	std::wstring FormatDate(std::wstring const& iso) {
		if (iso.size() < 16)
			return iso;
		return iso.substr(0, 10) + L" " + iso.substr(11, 5);
	}

	std::wstring Login(json const& item) {
		auto login = Member(item, { "user", "login" });
		return login.empty() ? L"ghost" : login;
	}

	// a comment's body as a block of the overview (or a thread): who and when, then the text
	std::wstring CommentBlock(std::wstring const& author, std::wstring const& action, std::wstring const& date, std::wstring const& body) {
		auto block = std::format(L"**{}** {} on {}\n\n", author, action, date);
		block += body.empty() ? L"_No text._" : body;
		return block + L"\n\n";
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

	// the review comments, on the files' lines; a failure to read them isn't one to list the files
	std::wstring commentsError;
	std::vector<json> comments;
	if (!m_Client->GetPaged(std::format(L"/repos/{}/pulls/{}/comments", repo, m_Target.Number), nullptr, MaxFiles, comments, nullptr, stop, commentsError)) {
		if (stop.stop_requested())
			return false;
		comments.clear();
	}
	AttachReviewComments(listing.Files, comments);

	std::vector<json> conversation, reviews;
	std::wstring conversationError;
	if (!m_Client->GetPaged(std::format(L"/repos/{}/issues/{}/comments", repo, m_Target.Number), nullptr, 1000, conversation, nullptr, stop, conversationError)
		|| !m_Client->GetPaged(std::format(L"/repos/{}/pulls/{}/reviews", repo, m_Target.Number), nullptr, 1000, reviews, nullptr, stop, conversationError)) {
		if (stop.stop_requested())
			return false;
	}

	auto title = Text(pr.value("title", json()));
	listing.Overview = MakePullRequestOverview(pr, conversation, reviews, comments.size());
	if (!commentsError.empty())
		listing.Overview += L"\n\n> [!WARNING]\n> The review comments couldn't be read: " + commentsError + L"\n";
	if (!conversationError.empty())
		listing.Overview += L"\n\n> [!WARNING]\n> The conversation couldn't be read: " + conversationError + L"\n";
	listing.Title = std::format(L"{}#{}", m_Target.Repo, m_Target.Number);
	listing.Description = std::format(L"{}#{}: {}  ({} \u2190 {})", repo, m_Target.Number, title,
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
	{
		auto message = Member(commit, { "commit", "message" });
		auto subject = FirstLine(message);
		auto rest = message.size() > subject.size() ? message.substr(subject.size()) : std::wstring();
		auto& overview = listing.Overview;
		overview = L"# " + subject + L"\n\n";
		overview += std::format(L"**{}** committed on {} \u00B7 `{}`", Member(commit, { "commit", "author", "name" }),
			FormatDate(Member(commit, { "commit", "author", "date" })), sha);
		if (!parent.empty())
			overview += std::format(L" \u00B7 parent `{}`", ShortSha(parent));
		overview += L"\n\n";
		// the message's body is plain text: kept as written
		if (auto body = rest.find_first_not_of(L"\r\n"); body != std::wstring::npos)
			overview += L"```text\n" + rest.substr(body) + L"\n```\n";
		if (auto& stats = commit["stats"]; stats.is_object())
			overview += std::format(L"\n{} file{} changed: **+{}** **-{}**\n", listing.Files.size(), listing.Files.size() == 1 ? L"" : L"s",
				stats.value("additions", 0), stats.value("deletions", 0));
	}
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

	{
		auto& overview = listing.Overview;
		overview = std::format(L"# {}{}{}\n\n{} commit{} \u00B7 `{}` \u2192 `{}` \u00B7 {} file{}\n\n", m_Target.Base, dots, m_Target.Head,
			total, total == 1 ? L"" : L"s", ShortSha(oldSha), ShortSha(headSha), listing.Files.size(), listing.Files.size() == 1 ? L"" : L"s");
		if (commits.is_array()) {
			for (auto& c : commits) {
				overview += std::format(L"- `{}` {} \u2014 {}\n", ShortSha(Text(c.value("sha", json()))),
					FirstLine(Member(c, { "commit", "message" })), Member(c, { "commit", "author", "name" }));
			}
			if ((int)commits.size() < total)
				overview += std::format(L"- _and {} more_\n", total - (int)commits.size());
		}
	}
	listing.Description = std::format(L"{}: {}{}{} ({} \u2192 {}), {} commit{}", repo, m_Target.Base, dots, m_Target.Head,
		ShortSha(oldSha), ShortSha(headSha), total, total == 1 ? L"" : L"s");
	if (listing.Files.size() >= MaxCompareFiles)
		listing.Warning = std::format(L"GitHub lists only the first {} files of a comparison.", MaxCompareFiles);
	return true;
}

FileEntry GitHubSource::ToFileEntry(json const& item, std::wstring const& oldRef, std::wstring const& newRef) {
	return ToFile(item, oldRef, newRef);
}

void GitHubSource::AttachReviewComments(std::vector<FileEntry>& files, std::vector<json> const& comments) {
	// threads by their first comment's id (a reply's in_reply_to_id is the first's), in the order GitHub gave them
	struct Thread {
		std::wstring Path;
		bool Right{ true };
		int Line{ 0 }, StartLine{ 0 };	// Line 0: outdated (on an older commit's lines)
		int64_t Id{ 0 };
		std::vector<ReviewComment> Comments;
	};
	std::vector<Thread> threads;
	std::map<int64_t, size_t> byId;
	for (auto& c : comments) {
		auto id = c.value("id", (int64_t)0);
		auto reply = c.contains("in_reply_to_id") && c["in_reply_to_id"].is_number() ? c["in_reply_to_id"].get<int64_t>() : 0;
		ReviewComment comment{ Login(c), FormatDate(Text(c.value("created_at", json()))), Text(c.value("body", json())) };
		if (reply) {
			if (auto it = byId.find(reply); it != byId.end()) {
				threads[it->second].Comments.push_back(std::move(comment));
				byId[id] = it->second;
				continue;
			}
		}
		Thread thread;
		thread.Path = Text(c.value("path", json()));
		thread.Right = c.value("side", std::string("RIGHT")) != "LEFT";
		thread.Line = c.contains("line") && c["line"].is_number() ? c["line"].get<int>() : 0;
		thread.StartLine = c.contains("start_line") && c["start_line"].is_number() ? c["start_line"].get<int>() : 0;
		thread.Id = id;
		thread.Comments.push_back(std::move(comment));
		byId[id] = threads.size();
		threads.push_back(std::move(thread));
	}
	for (auto& thread : threads) {
		auto file = std::find_if(files.begin(), files.end(), [&](auto& f) {
			return f.GetPath() == thread.Path || (!f.OldPath.empty() && f.OldPath == thread.Path);
			});
		if (file == files.end())
			continue;
		if (thread.Line <= 0 || !file->HasSide(thread.Right)) {
			file->OutdatedThreads++;
			continue;
		}
		ReviewThread review;
		review.Right = thread.Right;
		review.Line = thread.Line;
		review.StartLine = thread.StartLine;
		review.Id = thread.Id;
		review.Comments = std::move(thread.Comments);
		file->Threads.push_back(std::move(review));
	}
}

std::wstring GitHubSource::MakePullRequestOverview(json const& pr, std::vector<json> const& conversation, std::vector<json> const& reviews,
	size_t reviewComments) const {
	std::wstring overview = std::format(L"# {} #{}\n\n", Text(pr.value("title", json())), m_Target.Number);

	auto state = Text(pr.value("state", json()));
	if (pr.value("merged", false) || !Text(pr.value("merged_at", json())).empty())
		state = L"Merged";
	else if (pr.value("draft", false))
		state = L"Draft";
	else if (!state.empty())
		state[0] = towupper(state[0]);
	auto commits = pr.value("commits", 0);
	overview += std::format(L"**{}** \u00B7 **{}** wants to merge {} commit{} into `{}` from `{}` \u00B7 opened on {}\n\n", state, Login(pr),
		commits, commits == 1 ? L"" : L"s", Member(pr, { "base", "ref" }), Member(pr, { "head", "label" }),
		FormatDate(Text(pr.value("created_at", json()))));
	overview += std::format(L"{} file{} changed: **+{}** **-{}** \u00B7 {} review comment{}\n\n", pr.value("changed_files", 0),
		pr.value("changed_files", 0) == 1 ? L"" : L"s", pr.value("additions", 0), pr.value("deletions", 0), reviewComments,
		reviewComments == 1 ? L"" : L"s");

	auto body = Text(pr.value("body", json()));
	overview += (body.empty() ? L"_No description._" : body) + L"\n\n";

	// the conversation: its comments and the reviews with text, by date
	struct Entry {
		std::wstring Date, Block;
	};
	std::vector<Entry> entries;
	for (auto& c : conversation) {
		auto date = Text(c.value("created_at", json()));
		entries.push_back({ date, CommentBlock(Login(c), L"commented", FormatDate(date), Text(c.value("body", json()))) });
	}
	for (auto& r : reviews) {
		auto text = Text(r.value("body", json()));
		auto verdict = r.value("state", std::string());
		if (text.empty() && verdict == "COMMENTED")
			continue;	// a review that's only line comments: they're with the lines
		auto action = verdict == "APPROVED" ? L"approved" : verdict == "CHANGES_REQUESTED" ? L"requested changes" : verdict == "DISMISSED" ? L"reviewed (dismissed)" : L"reviewed";
		auto date = Text(r.value("submitted_at", json()));
		entries.push_back({ date, text.empty() ? std::format(L"**{}** {} on {}\n\n", Login(r), action, FormatDate(date))
			: CommentBlock(Login(r), action, FormatDate(date), text) });
	}
	std::stable_sort(entries.begin(), entries.end(), [](auto& a, auto& b) { return a.Date < b.Date; });
	if (!entries.empty()) {
		overview += L"---\n\n## Conversation\n\n";
		for (auto& entry : entries)
			overview += entry.Block + L"---\n\n";
	}
	return overview;
}

std::wstring GitHubSource::GetWebUrl(FileEntry const& file, bool right) const {
	if (!file.HasSide(right))
		right = !right;
	std::wstring repo, sha;
	if (!file.HasSide(right) || !SplitRef(right ? file.NewRef : file.OldRef, repo, sha))
		return {};
	auto& path = right ? file.NewPath : file.OldPath;
	return std::format(L"https://{}/{}/blob/{}/{}", m_Target.Host, repo, sha, Strings::UrlEncode(path, "/"));
}

bool GitHubSource::PostComment(FileEntry const& file, CommentRequest const& request, ReviewComment& posted, int64_t& threadId,
	std::stop_token stop, std::wstring& error) const {
	auto repo = m_Target.GetRepo();
	json body{ { "body", Strings::ToUtf8(request.Body) } };
	std::wstring path;
	if (request.ReplyTo) {
		path = std::format(L"/repos/{}/pulls/{}/comments/{}/replies", repo, m_Target.Number, request.ReplyTo);
	}
	else {
		// a comment is on the head commit, LEFT meaning the lines of the base it's compared with
		std::wstring headRepo, headSha;
		if (!SplitRef(file.NewRef, headRepo, headSha)) {
			error = L"The pull request's head commit isn't known.";
			return false;
		}
		body["commit_id"] = Strings::ToUtf8(headSha);
		body["path"] = Strings::ToUtf8(request.Right || file.OldPath.empty() ? file.GetPath() : file.OldPath);
		body["side"] = request.Right ? "RIGHT" : "LEFT";
		body["line"] = request.Line;
		if (request.StartLine > 0 && request.StartLine < request.Line) {
			body["start_line"] = request.StartLine;
			body["start_side"] = request.Right ? "RIGHT" : "LEFT";
		}
		path = std::format(L"/repos/{}/pulls/{}/comments", repo, m_Target.Number);
	}
	json comment;
	try {
		if (!m_Client->PostJson(path, body, comment, stop, error))
			return false;
		posted.Author = Login(comment);
		posted.Date = FormatDate(Text(comment.value("created_at", json())));
		posted.Body = Text(comment.value("body", json()));
		threadId = request.ReplyTo ? request.ReplyTo : comment.value("id", (int64_t)0);
	}
	catch (std::exception const& e) {
		error = L"GitHub's answer wasn't as expected: " + Strings::FromUtf8(e.what());
		return false;
	}
	return true;
}

bool GitHubSource::SubmitReview(std::vector<PendingComment> const& comments, ReviewEvent event, std::wstring const& body,
	std::vector<PostedComment>& posted, std::stop_token stop, std::wstring& error) const {
	auto repo = m_Target.GetRepo();
	json review{ { "event", event == ReviewEvent::Approve ? "APPROVE" : event == ReviewEvent::RequestChanges ? "REQUEST_CHANGES" : "COMMENT" } };
	if (!body.empty())
		review["body"] = Strings::ToUtf8(body);
	auto items = json::array();
	for (auto& c : comments) {
		auto& file = c.File;
		auto& request = c.Request;
		json item{
			{ "path", Strings::ToUtf8(request.Right || file.OldPath.empty() ? file.GetPath() : file.OldPath) },
			{ "body", Strings::ToUtf8(request.Body) },
			{ "line", request.Line },
			{ "side", request.Right ? "RIGHT" : "LEFT" },
		};
		if (request.StartLine > 0 && request.StartLine < request.Line) {
			item["start_line"] = request.StartLine;
			item["start_side"] = request.Right ? "RIGHT" : "LEFT";
		}
		items.push_back(std::move(item));
		// the comments are on the head commit's lines
		std::wstring headRepo, headSha;
		if (!review.contains("commit_id") && SplitRef(file.NewRef, headRepo, headSha))
			review["commit_id"] = Strings::ToUtf8(headSha);
	}
	if (!items.empty())
		review["comments"] = std::move(items);

	try {
		json result;
		if (!m_Client->PostJson(std::format(L"/repos/{}/pulls/{}/reviews", repo, m_Target.Number), review, result, stop, error))
			return false;
		auto id = result.value("id", (int64_t)0);
		if (comments.empty() || !id)
			return true;
		// its comments, with their ids (the answer doesn't have them)
		std::vector<json> list;
		std::wstring listError;
		if (!m_Client->GetPaged(std::format(L"/repos/{}/pulls/{}/reviews/{}/comments", repo, m_Target.Number, id), nullptr, 1000, list, nullptr, stop, listError))
			return true;	// submitted: the comments show when listed again
		for (auto& c : list) {
			PostedComment p;
			p.Path = Text(c.value("path", json()));
			p.Right = c.value("side", std::string("RIGHT")) != "LEFT";
			p.Line = c.contains("line") && c["line"].is_number() ? c["line"].get<int>() : 0;
			p.Id = c.value("id", (int64_t)0);
			p.Comment = { Login(c), FormatDate(Text(c.value("created_at", json()))), Text(c.value("body", json())) };
			posted.push_back(std::move(p));
		}
	}
	catch (std::exception const& e) {
		error = L"GitHub's answer wasn't as expected: " + Strings::FromUtf8(e.what());
		return false;
	}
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
