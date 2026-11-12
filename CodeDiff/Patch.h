#pragma once

#include "DiffSource.h"

// A patch of a whole comparison, in git's format: for each file a "diff --git" line, the lines git adds for a new,
// deleted or renamed file, and the unified diff (DiffView's GetUnifiedDiff), with LF line breaks, which git apply and
// patch take; a binary file, or one that couldn't be read, is a "#" note (which both skip).
namespace Patch {
	// a file's part. oldPath/newPath: the sides' paths with '/' (empty: the side the file isn't on); unified: DiffView's
	// unified diff (CR LF, its ---/+++ names a/oldPath and b/newPath or /dev/null), empty if the texts are the same.
	// Empty if there's nothing to say (the same texts, not renamed).
	std::wstring Entry(std::wstring const& oldPath, std::wstring const& newPath, FileStatus status, std::wstring_view unified,
		bool binary, std::wstring const& error);
	// the ---/+++ names of a side: a/path, b/path, or /dev/null
	std::wstring SideName(std::wstring const& path, bool right);
	std::wstring ToLf(std::wstring_view text);
	// a file name for a comparison's patch: its title without the characters a file name can't have
	std::wstring FileName(std::wstring const& title);
}
