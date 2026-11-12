#pragma once

#include "DiffSource.h"
#include <mutex>

// A local git repository's changes, with the git command line (git on the PATH): a commit (base, HEAD by default)
// against the working tree (head empty: staged and unstaged changes, and untracked files), or against another commit.
// Renames are found (-M). The base side's text is the blob at the base commit (git cat-file, no filters, as git
// stores it); the working tree's is the file.
class GitSource : public IDiffSource {
public:
	// folder: the repository's or one inside it
	GitSource(std::wstring folder, std::wstring base = L"HEAD", std::wstring head = L"");

	std::wstring GetTitle() const override;
	std::wstring GetDescription() const override;
	bool IsSingleFile() const override {
		return false;
	}
	std::wstring GetDisplayPath(FileEntry const& file, bool right) const override;
	std::wstring GetPatchPath(FileEntry const& file, bool right) const override;
	bool Enumerate(SourceListing& listing, std::atomic<int>& progress, std::stop_token stop, std::wstring& error) const override;
	bool LoadText(FileEntry const& file, bool right, DecodedText& text, std::stop_token stop, std::wstring& error) const override;
	// the working tree's side (comparing against it): its file, there or not (a deleted file restored)
	std::wstring GetLocalPath(FileEntry const& file, bool right) const override;

	// a folder in a git work tree (git rev-parse --show-toplevel answers)
	static bool IsRepository(std::wstring const& folder);
	// git diff --name-status -z's output: the files with their statuses, the refs on the sides they're on
	static std::vector<FileEntry> ParseNameStatus(std::string const& output, std::wstring const& oldRef, std::wstring const& newRef);
	static constexpr PCWSTR WorkTree = L":worktree";	// a FileEntry's ref for the working tree's side

private:
	// runs git in dir with the arguments; its output, or false with git's message in error
	static bool Git(std::wstring const& dir, std::wstring const& arguments, std::string& output, std::stop_token const& stop, std::wstring& error);

	std::wstring m_Folder, m_Base, m_Head;
	// the repository's root, as listing found it (a source doesn't change once listed, but the root is learned then)
	mutable std::wstring m_Root;
	mutable std::mutex m_RootLock;
};
