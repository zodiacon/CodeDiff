#include "pch.h"
#include "GitSource.h"
#include "LocalSources.h"
#include "ProcessRunner.h"
#include "StringHelpers.h"

namespace {
	std::wstring Trim(std::string const& text) {
		auto result = Strings::FromUtf8(text);
		while (!result.empty() && iswspace(result.back()))
			result.pop_back();
		return result;
	}

	// NUL-separated fields (-z output)
	std::vector<std::wstring> SplitNul(std::string const& text) {
		std::vector<std::wstring> fields;
		size_t start = 0;
		while (start < text.size()) {
			auto end = text.find('\0', start);
			if (end == std::string::npos)
				end = text.size();
			fields.push_back(Strings::FromUtf8(std::string_view(text).substr(start, end - start)));
			start = end + 1;
		}
		return fields;
	}

	std::wstring ToWindowsPath(std::wstring path) {
		std::replace(path.begin(), path.end(), L'/', L'\\');
		return path;
	}

	std::wstring FolderName(std::wstring const& path) {
		auto name = ::PathFindFileNameW(path.c_str());
		return *name ? name : path;
	}
}

GitSource::GitSource(std::wstring folder, std::wstring base, std::wstring head) :
	m_Folder(std::move(folder)), m_Base(base.empty() ? L"HEAD" : std::move(base)), m_Head(std::move(head)) {
	while (m_Folder.size() > 3 && (m_Folder.back() == L'\\' || m_Folder.back() == L'/'))
		m_Folder.pop_back();
}

bool GitSource::Git(std::wstring const& dir, std::wstring const& arguments, std::string& output, std::stop_token const& stop, std::wstring& error) {
	// paths as they are (not octal-quoted), whatever the user's config
	ProcessResult result;
	if (!ProcessRunner::Run(L"git -c core.quotepath=off " + arguments, dir, result, stop, error)) {
		if (error.find(L"cannot find") != std::wstring::npos || error.find(L"not find") != std::wstring::npos)
			error = L"git isn't on the PATH: CodeDiff runs git to read a repository.";
		return false;
	}
	if (result.ExitCode != 0) {
		error = Trim(result.Errors);
		if (error.empty())
			error = std::format(L"git failed ({}).", result.ExitCode);
		return false;
	}
	output = std::move(result.Output);
	return true;
}

bool GitSource::IsRepository(std::wstring const& folder) {
	std::string output;
	std::wstring error;
	return Git(folder, L"rev-parse --show-toplevel", output, {}, error);
}

std::wstring GitSource::GetTitle() const {
	auto name = FolderName(m_Folder);
	if (m_Head.empty())
		return std::format(L"{} ({} \u2192 working tree)", name, m_Base);
	return std::format(L"{} {}..{}", name, m_Base, m_Head);
}

static std::wstring GetRootOrFolder(std::wstring const& root, std::wstring const& folder) {
	return root.empty() ? folder : root;
}

std::wstring GitSource::GetDescription() const {
	std::lock_guard lock(m_RootLock);
	return std::format(L"{}: {} \u2192 {}", GetRootOrFolder(m_Root, m_Folder), m_Base, m_Head.empty() ? L"working tree" : m_Head);
}

std::wstring GitSource::GetDisplayPath(FileEntry const& file, bool right) const {
	auto& ref = right ? file.NewRef : file.OldRef;
	auto& path = right ? file.NewPath : file.OldPath;
	if (ref == WorkTree)
		return path + L"  (working tree)";
	return std::format(L"{}  @ {}", path, ref.substr(0, 7));
}

std::wstring GitSource::GetLocalPath(FileEntry const& file, bool right) const {
	if (!right || !m_Head.empty())
		return {};
	std::lock_guard lock(m_RootLock);
	auto& path = file.HasSide(true) ? file.NewPath : file.OldPath;
	return m_Root.empty() || path.empty() ? std::wstring() : m_Root + L"\\" + ToWindowsPath(path);
}

std::wstring GitSource::GetPatchPath(FileEntry const& file, bool right) const {
	return right ? file.NewPath : file.OldPath;
}

bool GitSource::Enumerate(SourceListing& listing, std::atomic<int>& progress, std::stop_token stop, std::wstring& error) const {
	std::string output;
	if (!Git(m_Folder, L"rev-parse --show-toplevel", output, stop, error)) {
		error = m_Folder + L"\n\n" + error;
		return false;
	}
	auto root = ToWindowsPath(Trim(output));
	{
		std::lock_guard lock(m_RootLock);
		m_Root = root;
	}

	// the commits, as hashes: what's shown doesn't move if a branch does
	auto resolve = [&](std::wstring const& ref, std::wstring& sha) {
		std::string out;
		if (!Git(root, L"rev-parse --verify " + ProcessRunner::Quote(ref + L"^{commit}"), out, stop, error))
			return false;
		sha = Trim(out);
		return true;
		};
	std::wstring baseSha, headSha;
	if (!resolve(m_Base, baseSha) || (!m_Head.empty() && !resolve(m_Head, headSha)))
		return false;

	auto arguments = L"diff --name-status -z -M --no-color " + baseSha + (headSha.empty() ? L"" : L" " + headSha) + L" --";
	if (!Git(root, arguments, output, stop, error))
		return false;
	auto oldRef = baseSha, newRef = headSha.empty() ? std::wstring(WorkTree) : headSha;
	for (auto& file : ParseNameStatus(output, oldRef, newRef))
		listing.Files.push_back(std::move(file));
	progress = (int)listing.Files.size();

	// against the working tree: the files git doesn't know (and doesn't ignore) are new
	if (headSha.empty()) {
		if (!Git(root, L"ls-files --others --exclude-standard -z", output, stop, error))
			return false;
		for (auto& path : SplitNul(output)) {
			FileEntry file;
			file.Status = FileStatus::Added;
			file.NewPath = path;
			file.NewRef = WorkTree;
			listing.Files.push_back(std::move(file));
		}
		progress = (int)listing.Files.size();
	}
	else {
		// the commits between, newest first
		if (Git(root, L"log --no-color -n 200 --format=%h%x09%an%x09%s " + baseSha + L".." + headSha, output, stop, error)) {
			auto& overview = listing.Overview;
			overview = std::format(L"# {}..{}\n\n`{}` \u2192 `{}` in `{}`\n\n", m_Base, m_Head, baseSha.substr(0, 7), headSha.substr(0, 7), root);
			auto text = Strings::FromUtf8(output);
			size_t start = 0;
			while (start < text.size()) {
				auto end = text.find(L'\n', start);
				auto line = text.substr(start, end == std::wstring::npos ? std::wstring::npos : end - start);
				auto tab1 = line.find(L'\t'), tab2 = line.find(L'\t', tab1 + 1);
				if (tab1 != std::wstring::npos && tab2 != std::wstring::npos)
					overview += std::format(L"- `{}` {} \u2014 {}\n", line.substr(0, tab1), line.substr(tab2 + 1), line.substr(tab1 + 1, tab2 - tab1 - 1));
				if (end == std::wstring::npos)
					break;
				start = end + 1;
			}
		}
		error.clear();
	}
	listing.Description = std::format(L"{}: {} ({}) \u2192 {}", root, m_Base, baseSha.substr(0, 7),
		headSha.empty() ? std::wstring(L"working tree") : std::format(L"{} ({})", m_Head, headSha.substr(0, 7)));
	return true;
}

std::vector<FileEntry> GitSource::ParseNameStatus(std::string const& output, std::wstring const& oldRef, std::wstring const& newRef) {
	std::vector<FileEntry> files;
	auto fields = SplitNul(output);
	for (size_t i = 0; i < fields.size();) {
		auto status = fields[i++];
		if (status.empty() || i >= fields.size())
			break;
		FileEntry file;
		switch (status[0]) {
			case L'A':
				file.Status = FileStatus::Added;
				file.NewPath = fields[i++];
				break;
			case L'D':
				file.Status = FileStatus::Deleted;
				file.OldPath = fields[i++];
				break;
			case L'R':
			case L'C':
				// R100<NUL>old<NUL>new: a copy is a new file
				if (i + 1 >= fields.size())
					return files;
				file.Status = status[0] == L'R' ? FileStatus::Renamed : FileStatus::Added;
				file.OldPath = status[0] == L'R' ? fields[i] : L"";
				file.NewPath = fields[i + 1];
				i += 2;
				break;
			default:	// M, T (type), U (unmerged)
				file.OldPath = file.NewPath = fields[i++];
				break;
		}
		if (file.HasSide(false))
			file.OldRef = oldRef;
		if (file.HasSide(true))
			file.NewRef = newRef;
		files.push_back(std::move(file));
	}
	return files;
}

bool GitSource::LoadText(FileEntry const& file, bool right, DecodedText& text, std::stop_token stop, std::wstring& error) const {
	text = {};
	if (!file.HasSide(right))
		return true;
	auto& path = right ? file.NewPath : file.OldPath;
	auto& ref = right ? file.NewRef : file.OldRef;
	std::wstring root;
	{
		std::lock_guard lock(m_RootLock);
		root = m_Root;
	}
	if (ref == WorkTree)
		return LoadLocalText(root + L"\\" + ToWindowsPath(path), text, error);

	std::string bytes;
	if (!Git(root, L"cat-file blob " + ProcessRunner::Quote(ref + L":" + path), bytes, stop, error)) {
		error = std::format(L"{} @ {}\n\n{}", path, ref.substr(0, 7), error);
		return false;
	}
	text = TextDecoder::Decode(bytes);
	return true;
}
