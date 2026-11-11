#pragma once

#include "TextDecoder.h"
#include <atomic>
#include <stop_token>

// What a comparison is of: a pair of files, two folders, and later a GitHub pull request, commit or compare. A source
// lists the files that differ and reads a file's two sides; the view (CCompareView) shows the list and the diff.

enum class FileStatus {
	Modified,
	Added,		// only on the right (new) side
	Deleted,	// only on the left (old) side
	Renamed,	// OldPath to NewPath, maybe changed too
	Identical,	// the same bytes (hidden unless View > Show Identical Files)
};

// One file of a comparison. The paths are the source's: relative to the folders ('\') or the repository ('/'),
// full paths for a file pair. The side a file isn't on has no path.
struct FileEntry {
	std::wstring OldPath, NewPath;
	FileStatus Status{ FileStatus::Modified };
	int Additions{ -1 }, Deletions{ -1 };	// lines; -1: not known until the file is compared (or the source says)
	bool Binary{ false };					// a side was found to be binary

	std::wstring const& GetPath() const {
		return NewPath.empty() ? OldPath : NewPath;
	}
	bool HasSide(bool right) const {
		return !(right ? NewPath : OldPath).empty();
	}
};

// A source doesn't change once made (Swapped makes another), so the worker thread's calls (Enumerate, LoadText) can
// run while the UI thread asks the others.
class IDiffSource {
public:
	virtual ~IDiffSource() = default;

	virtual std::wstring GetTitle() const = 0;			// the tab's
	virtual std::wstring GetDescription() const = 0;	// the status bar's: both sides in full
	virtual bool IsSingleFile() const = 0;				// one file: no list
	// a side's file as the diff's title shows it
	virtual std::wstring GetDisplayPath(FileEntry const& file, bool right) const = 0;
	// the path in a unified diff, after a/ or b/ (with '/')
	virtual std::wstring GetPatchPath(FileEntry const& file, bool right) const = 0;
	// the same comparison the other way around; nullptr if there's no such thing
	virtual std::shared_ptr<IDiffSource> Swapped() const = 0;

	// On a worker thread. Enumerate: the files, with progress the number looked at so far (for the status bar);
	// LoadText: a side's text (empty for the side the file isn't on). False with the reason in error; stop asks to
	// give up (the result is then not used).
	virtual bool Enumerate(std::vector<FileEntry>& files, std::atomic<int>& progress, std::stop_token stop, std::wstring& error) const = 0;
	virtual bool LoadText(FileEntry const& file, bool right, DecodedText& text, std::stop_token stop, std::wstring& error) const = 0;
};
