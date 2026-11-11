#pragma once

#include "TextDecoder.h"
#include <atomic>
#include <stop_token>

// What a comparison is of: a pair of files, two folders, a GitHub pull request, commit or compare. A source lists the
// files that differ and reads a file's two sides; the view (CCompareView) shows the list and the diff.

enum class FileStatus {
	Modified,
	Added,		// only on the right (new) side
	Deleted,	// only on the left (old) side
	Renamed,	// OldPath to NewPath, maybe changed too
	Identical,	// the same bytes (hidden unless View > Show Identical Files)
};

// A review comment's thread (a pull request's): its comments, oldest first, after a line of a side.
struct ReviewComment {
	std::wstring Author, Date, Body;	// Body: Markdown
};

struct ReviewThread {
	bool Right{ true };		// the side whose line it's on
	int Line{ 0 };			// 1-based, in that side's text
	std::vector<ReviewComment> Comments;
};

// One file of a comparison. The paths are the source's: relative to the folders ('\') or the repository ('/'),
// full paths for a file pair. The side a file isn't on has no path.
struct FileEntry {
	std::wstring OldPath, NewPath;
	std::wstring OldRef, NewRef;			// where the source reads a side from (GitHub: owner/repo@sha); its own
	FileStatus Status{ FileStatus::Modified };
	int Additions{ -1 }, Deletions{ -1 };	// lines; -1: not known until the file is compared (or the source says)
	bool Binary{ false };					// a side was found to be binary
	std::vector<ReviewThread> Threads;		// review comments on its lines
	int OutdatedThreads{ 0 };				// on lines of an older commit: not shown

	std::wstring const& GetPath() const {
		return NewPath.empty() ? OldPath : NewPath;
	}
	bool HasSide(bool right) const {
		return !(right ? NewPath : OldPath).empty();
	}
	FileEntry Swapped() const;				// the other way around: added is deleted, + is -
};

// what listing found
struct SourceListing {
	std::vector<FileEntry> Files;
	std::wstring Title, Description;	// learned while listing (a pull request's number and title); empty: the source's
	std::wstring Warning;				// told the user once (a pull request with more files than GitHub lists)
	std::wstring Overview;				// Markdown: a pull request's description and conversation, a commit's message
};

// A source doesn't change once made (Swapped makes another), so the worker thread's calls (Enumerate, LoadText) can
// run while the UI thread asks the others. Sources are made with std::make_shared.
class IDiffSource : public std::enable_shared_from_this<IDiffSource> {
public:
	virtual ~IDiffSource() = default;

	virtual std::wstring GetTitle() const = 0;			// the tab's
	virtual std::wstring GetDescription() const = 0;	// the status bar's: both sides in full
	virtual bool IsSingleFile() const = 0;				// one file: no list
	// a side's file as the diff's title shows it
	virtual std::wstring GetDisplayPath(FileEntry const& file, bool right) const = 0;
	// the path in a unified diff, after a/ or b/ (with '/')
	virtual std::wstring GetPatchPath(FileEntry const& file, bool right) const = 0;
	// the same comparison the other way around (by default, this one with the sides swapped)
	virtual std::shared_ptr<IDiffSource> Swapped() const;

	// On a worker thread. Enumerate: the files, with progress the number looked at so far (for the status bar);
	// LoadText: a side's text (empty for the side the file isn't on). False with the reason in error; stop asks to
	// give up (the result is then not used).
	virtual bool Enumerate(SourceListing& listing, std::atomic<int>& progress, std::stop_token stop, std::wstring& error) const = 0;
	virtual bool LoadText(FileEntry const& file, bool right, DecodedText& text, std::stop_token stop, std::wstring& error) const = 0;
};

// Another source with its sides swapped: its files turned around (FileEntry::Swapped), its sides asked for the other way.
class SwappedSource : public IDiffSource {
public:
	explicit SwappedSource(std::shared_ptr<IDiffSource const> inner) : m_Inner(std::move(inner)) {
	}

	std::wstring GetTitle() const override;
	std::wstring GetDescription() const override;
	bool IsSingleFile() const override {
		return m_Inner->IsSingleFile();
	}
	std::wstring GetDisplayPath(FileEntry const& file, bool right) const override {
		return m_Inner->GetDisplayPath(file.Swapped(), !right);
	}
	std::wstring GetPatchPath(FileEntry const& file, bool right) const override {
		return m_Inner->GetPatchPath(file.Swapped(), !right);
	}
	std::shared_ptr<IDiffSource> Swapped() const override {
		return std::const_pointer_cast<IDiffSource>(m_Inner);
	}
	bool Enumerate(SourceListing& listing, std::atomic<int>& progress, std::stop_token stop, std::wstring& error) const override;
	bool LoadText(FileEntry const& file, bool right, DecodedText& text, std::stop_token stop, std::wstring& error) const override {
		return m_Inner->LoadText(file.Swapped(), !right, text, stop, error);
	}

private:
	std::shared_ptr<IDiffSource const> m_Inner;
};
