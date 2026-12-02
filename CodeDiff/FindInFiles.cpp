#include "pch.h"
#include "FindInFiles.h"
#include <unordered_map>

namespace {
	bool IsWordChar(wchar_t c) {
		return c == L'_' || ::IsCharAlphaNumericW(c);
	}

	wchar_t Fold(wchar_t c) {
		// one character at a time (CharLowerBuff would do the same, on a copy)
		return (wchar_t)(UINT_PTR)::CharLowerW((LPWSTR)(UINT_PTR)c);
	}

	// the text to find, folded once; then line after line
	class Matcher {
	public:
		explicit Matcher(FindOptions const& options) : m_Options(options), m_Needle(options.Text) {
			if (!options.MatchCase)
				for (auto& c : m_Needle)
					c = Fold(c);
		}

		// in the line (folded already when the case is ignored), from a column; -1 if not
		int Find(std::wstring_view line, std::wstring_view original, size_t from) const {
			if (m_Needle.empty())
				return -1;
			while (from + m_Needle.size() <= line.size()) {
				auto at = line.find(m_Needle, from);
				if (at == std::wstring_view::npos)
					return -1;
				if (!m_Options.WholeWord || IsWholeWord(original, at))
					return (int)at;
				from = at + 1;
			}
			return -1;
		}

		std::wstring_view Prepare(std::wstring_view line, std::wstring& buffer) const {
			if (m_Options.MatchCase)
				return line;
			buffer.assign(line);
			for (auto& c : buffer)
				c = Fold(c);
			return buffer;
		}

		// the line's first match and how many there are; false if none
		bool Match(std::wstring_view line, FindMatch& match, std::wstring& buffer) const {
			auto folded = Prepare(line, buffer);
			int at = Find(folded, line, 0);
			if (at < 0)
				return false;
			match.Column = at;
			match.Length = (int)m_Needle.size();
			match.Count = 1;
			for (int next = Find(folded, line, at + m_Needle.size()); next >= 0; next = Find(folded, line, next + m_Needle.size()))
				match.Count++;
			match.Text.assign(line);
			return true;
		}

	private:
		bool IsWholeWord(std::wstring_view line, size_t at) const {
			auto end = at + m_Needle.size();
			// a word's end only where the text itself is a word's character there ("a.b" in "x a.b y")
			if (at > 0 && IsWordChar(m_Needle.front()) && IsWordChar(line[at - 1]))
				return false;
			if (end < line.size() && IsWordChar(m_Needle.back()) && IsWordChar(line[end]))
				return false;
			return true;
		}

		FindOptions const& m_Options;
		std::wstring m_Needle;
	};

	// the lines of a text, without their breaks; f(line, 1-based number)
	template<typename F>
	void ForEachLine(std::wstring_view text, F&& f) {
		int number = 1;
		size_t start = 0;
		while (start < text.size()) {
			auto end = text.find_first_of(L"\r\n", start);
			if (end == std::wstring_view::npos) {
				f(text.substr(start), number);
				return;
			}
			f(text.substr(start, end - start), number++);
			start = end + (text[end] == L'\r' && end + 1 < text.size() && text[end + 1] == L'\n' ? 2 : 1);
		}
	}

	void FindIn(Matcher const& matcher, std::wstring_view text, bool right, std::vector<FindMatch>& matches) {
		std::wstring buffer;
		ForEachLine(text, [&](std::wstring_view line, int number) {
			FindMatch match;
			if (matcher.Match(line, match, buffer)) {
				match.Right = right;
				match.Line = number;
				matches.push_back(std::move(match));
			}
			});
	}

	// Both: the left matches whose lines read the same as a right match's are the same lines (one each)
	void DropUnchanged(std::vector<FindMatch> const& right, std::vector<FindMatch>& left) {
		std::unordered_map<std::wstring_view, int> counts;
		for (auto& m : right)
			counts[m.Text]++;
		std::erase_if(left, [&](FindMatch const& m) {
			auto it = counts.find(m.Text);
			if (it == counts.end() || it->second == 0)
				return false;
			it->second--;
			return true;
			});
	}

	// "@@ -a[,b] +c[,d] @@": the starts and counts; false if it isn't a hunk's header
	bool ParseHunkHeader(std::wstring_view line, int& oldStart, int& oldCount, int& newStart, int& newCount) {
		if (!line.starts_with(L"@@ -"))
			return false;
		auto number = [&](size_t& i, int& value) {
			if (i >= line.size() || !iswdigit(line[i]))
				return false;
			value = 0;
			while (i < line.size() && iswdigit(line[i]))
				value = value * 10 + (line[i++] - L'0');
			return true;
		};
		size_t i = 4;
		oldCount = newCount = 1;
		if (!number(i, oldStart))
			return false;
		if (i < line.size() && line[i] == L',' && !number(++i, oldCount))
			return false;
		if (line.substr(i, 2) != L" +")
			return false;
		i += 2;
		if (!number(i, newStart))
			return false;
		if (i < line.size() && line[i] == L',' && !number(++i, newCount))
			return false;
		return line.substr(i, 3) == L" @@";
	}
}

int FindInFiles::FindInLine(std::wstring_view line, FindOptions const& options, size_t from) {
	Matcher matcher(options);
	std::wstring buffer;
	return matcher.Find(matcher.Prepare(line, buffer), line, from);
}

void FindInFiles::FindInText(std::wstring_view text, bool right, FindOptions const& options, std::vector<FindMatch>& matches) {
	FindIn(Matcher(options), text, right, matches);
}

std::vector<FindMatch> FindInFiles::FindInFile(std::wstring_view left, std::wstring_view right, bool hasLeft, bool hasRight,
	FindOptions const& options) {
	Matcher matcher(options);
	std::vector<FindMatch> rightMatches, leftMatches;
	bool doRight = hasRight && (options.Sides != FindSides::Old || !hasLeft);
	bool doLeft = hasLeft && (options.Sides != FindSides::New || !hasRight);
	if (doRight)
		FindIn(matcher, right, true, rightMatches);
	if (doLeft)
		FindIn(matcher, left, false, leftMatches);
	if (doRight && doLeft)
		DropUnchanged(rightMatches, leftMatches);
	rightMatches.insert(rightMatches.end(), std::make_move_iterator(leftMatches.begin()), std::make_move_iterator(leftMatches.end()));
	return rightMatches;
}

std::vector<FindMatch> FindInFiles::FindInPatch(std::wstring_view patch, FindOptions const& options) {
	// the hunks' lines first: which sides the part has decides which are looked at (a deleted file has only old lines)
	struct HunkLine {
		wchar_t Kind;	// ' ', '-', '+'
		int OldLine, NewLine;
		std::wstring_view Text;
	};
	std::vector<HunkLine> lines;
	bool hasOld = false, hasNew = false;
	int oldLine = 0, newLine = 0, oldLeft = 0, newLeft = 0;
	bool inHunk = false;
	ForEachLine(patch, [&](std::wstring_view line, int) {
		if (inHunk && oldLeft <= 0 && newLeft <= 0)
			inHunk = false;
		if (!inHunk) {
			int oldStart, oldCount, newStart, newCount;
			if (ParseHunkHeader(line, oldStart, oldCount, newStart, newCount)) {
				inHunk = true;
				oldLine = oldStart, newLine = newStart, oldLeft = oldCount, newLeft = newCount;
				hasOld |= oldCount > 0;
				hasNew |= newCount > 0;
			}
			return;
		}
		wchar_t kind = line.empty() ? L' ' : line[0];	// a trimmed empty context line
		auto text = line.empty() ? line : line.substr(1);
		switch (kind) {
			case L' ':
				lines.push_back({ kind, oldLine++, newLine++, text });
				oldLeft--, newLeft--;
				break;
			case L'-':
				lines.push_back({ kind, oldLine++, 0, text });
				oldLeft--;
				break;
			case L'+':
				lines.push_back({ kind, 0, newLine++, text });
				newLeft--;
				break;
			case L'\\':	// "\ No newline at end of file"
				break;
			default:	// not a hunk's line: the counts were off
				inHunk = false;
				break;
		}
		});

	bool doNew = hasNew && (options.Sides != FindSides::Old || !hasOld);
	bool doOld = hasOld && (options.Sides != FindSides::New || !hasNew);
	Matcher matcher(options);
	std::wstring buffer;
	std::vector<FindMatch> matches;
	for (auto& line : lines) {
		bool right;
		if (line.Kind == L'+')
			right = true;
		else if (line.Kind == L'-')
			right = false;
		else
			right = doNew;	// a context line: once, as the new side's unless only the old is looked at
		if (right ? !doNew : !doOld)
			continue;
		FindMatch match;
		if (!matcher.Match(line.Text, match, buffer))
			continue;
		match.Right = right;
		match.Line = right ? line.NewLine : line.OldLine;
		matches.push_back(std::move(match));
	}
	// as FindInFile: the new side's by line, then the old side's
	std::stable_partition(matches.begin(), matches.end(), [](auto& m) { return m.Right; });
	return matches;
}

std::wstring FindInFiles::Summary(size_t matches, size_t files) {
	if (matches == 0)
		return L"No matches";
	return std::format(L"{} match{} in {} file{}", matches, matches == 1 ? L"" : L"es", files, files == 1 ? L"" : L"s");
}
