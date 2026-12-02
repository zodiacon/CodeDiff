#pragma once

#include <string>
#include <string_view>
#include <vector>

// Find in Files: the lines of a comparison's files that have a text. The pure part (no windows): matching a line,
// a file's two sides, and a patch file's part (its hunks); the view reads the files on a worker thread and shows
// the matches in its results pane (CFindResultsPane).

enum class FindSides {
	Both,	// the new side, and the old side's lines that aren't also on the new one
	New,	// the right side (the old one for a file that isn't on the new side)
	Old,	// the left side (the new one for a file that isn't on the old side)
};

struct FindOptions {
	std::wstring Text;
	bool MatchCase{ false };
	bool WholeWord{ false };
	FindSides Sides{ FindSides::Both };
};

// a line with a match: its first one
struct FindMatch {
	bool Right{ true };
	int Line{ 0 };			// 1-based
	int Column{ 0 };		// 0-based, in characters (a tab is one)
	int Length{ 0 };
	std::wstring Text;		// the line (trimmed of its line break)
	int Count{ 1 };			// matches on the line
};

namespace FindInFiles {
	// where the text is in the line from a column, -1 if not; the case ignored unless asked, a whole word's ends
	// not next to a letter, digit or underscore
	int FindInLine(std::wstring_view line, FindOptions const& options, size_t from = 0);
	// every line of a text with a match (CR LF, LF or CR breaks)
	void FindInText(std::wstring_view text, bool right, FindOptions const& options, std::vector<FindMatch>& matches);
	// a file's sides (empty for a side the file isn't on), as the options' sides say: the right side's matches by
	// line, then the left side's. Both: a left line that reads the same as a right one with a match is the same
	// line (unchanged), shown once, as the right's; what's left is the old side's removed or changed lines.
	std::vector<FindMatch> FindInFile(std::wstring_view left, std::wstring_view right, bool hasLeft, bool hasRight,
		FindOptions const& options);
	// a patch file's part of a file (its headers and hunks): the lines the hunks show, at their files' line numbers;
	// a context line is both sides' (shown as the right's, unless only the old side is asked for)
	std::vector<FindMatch> FindInPatch(std::wstring_view patch, FindOptions const& options);
	// the summary: "12 matches in 3 files", "No matches"
	std::wstring Summary(size_t matches, size_t files);
}
