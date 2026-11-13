#pragma once

#include "DiffSource.h"

// Reading a patch file (.diff, .patch): the files it changes, each with its part of the patch, which DiffView shows
// with SetPatch (the hunks only: the lines between and around them aren't in a patch).
//
// Takes git's format (diff --git, with the lines for new, deleted, renamed and binary files), plain unified diffs
// (diff -u, diff -ruN, with or without a "diff" line), svn's (Index: and =====), and git format-patch's mails, one
// or several (their headers and messages become the overview). A file's hunks are read by their headers' counts, so a
// removed line starting "--- " is a line, not a new file.
namespace PatchReader {
	struct File {
		std::wstring OldPath, NewPath;	// with the a/ and b/ (or the folders') prefixes taken off; empty: not on that side
		FileStatus Status{ FileStatus::Modified };
		int Additions{ 0 }, Deletions{ 0 };
		bool Binary{ false };			// "Binary files differ" or "GIT binary patch": no hunks to show
		bool HasHunks{ false };			// false: only a mode change, a rename, or binary
		int Commit{ -1 };				// the mail it's in (Result::Commits); -1: before any
		std::wstring Text;				// its part of the patch, headers and hunks, with LF line breaks
	};

	struct Result {
		std::vector<File> Files;
		std::wstring Overview;			// Markdown: the mails' subjects, authors, dates and messages; other text before
										// the first file (or between files) as a code block; empty if none
		std::vector<std::wstring> Commits;	// the mails' subjects ([PATCH n/m] taken off), in order
	};
	// a commit's name for the tree: "2/3 Subject"
	std::wstring CommitLabel(Result const& result, int commit);

	// false (and why) if there are no files in it
	bool Parse(std::wstring_view text, Result& result, std::wstring& error);
	// a file's part the other way around: + and - swapped (the removed lines first again), the hunks' headers, the
	// ---/+++ names and new/deleted, rename from/to, old/new mode
	std::wstring Reverse(std::wstring_view text);
	// a path as git writes it: in quotes with C escapes when it has unusual characters ("a\tb", octal UTF-8 bytes)
	std::wstring Unquote(std::wstring_view path);
	// .diff or .patch
	bool IsPatchFile(std::wstring_view path);
}
