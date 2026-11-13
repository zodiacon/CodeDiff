#include "pch.h"
#include "PatchReader.h"

namespace {
	using Lines = std::vector<std::wstring_view>;
	constexpr auto npos = std::wstring_view::npos;

	Lines SplitLines(std::wstring_view text) {
		Lines lines;
		for (size_t start = 0; start < text.size();) {
			auto end = text.find(L'\n', start);
			auto line = text.substr(start, end == npos ? npos : end - start);
			if (!line.empty() && line.back() == L'\r')
				line.remove_suffix(1);
			lines.push_back(line);
			if (end == npos)
				break;
			start = end + 1;
		}
		return lines;
	}

	std::wstring Join(Lines const& lines, size_t first, size_t last) {
		std::wstring text;
		for (size_t i = first; i < last; i++) {
			text += lines[i];
			text += L'\n';
		}
		return text;
	}

	// "@@ -a[,b] +c[,d] @@...": the counts (1 when left out); where the "-a,b" and "+c,d" are
	bool ParseHunkHeader(std::wstring_view line, int& oldCount, int& newCount, std::wstring_view* oldPart = nullptr,
		std::wstring_view* newPart = nullptr, std::wstring_view* rest = nullptr) {
		if (!line.starts_with(L"@@ -"))
			return false;
		size_t i = 4;
		auto number = [&](int& value) {
			if (i >= line.size() || !iswdigit(line[i]))
				return false;
			value = 0;
			while (i < line.size() && iswdigit(line[i])) {
				value = value * 10 + (line[i] - L'0');
				if (value > 100'000'000)
					return false;
				i++;
			}
			return true;
			};
		auto range = [&](int& count) {
			int start = 0;
			count = 1;
			if (!number(start))
				return false;
			if (i < line.size() && line[i] == L',') {
				i++;
				return number(count);
			}
			return true;
			};
		size_t oldStart = 3;
		if (!range(oldCount))
			return false;
		size_t oldEnd = i;
		if (line.substr(i, 2) != L" +")
			return false;
		size_t newStart = ++i;
		i++;
		if (!range(newCount))
			return false;
		size_t newEnd = i;
		if (line.substr(i, 3) != L" @@")
			return false;
		if (oldPart)
			*oldPart = line.substr(oldStart, oldEnd - oldStart);
		if (newPart)
			*newPart = line.substr(newStart, newEnd - newStart);
		if (rest)
			*rest = line.substr(i);
		return true;
	}

	// a mail's signature line ("-- ", the space sometimes trimmed by an editor)
	bool IsSignature(std::wstring_view line) {
		return line == L"-- " || line == L"--";
	}

	enum class StartKind {
		None,
		Git,	// diff --git
		Diff,	// another "diff" line (diff -ruN, hg's diff -r) with --- after it
		Index,	// svn's Index: and =====
		Plain,	// ---, +++ and a hunk with no line before them
	};

	StartKind FileStart(Lines const& lines, size_t i) {
		auto line = lines[i];
		auto next = [&](size_t k) { return i + k < lines.size() ? lines[i + k] : std::wstring_view(); };
		if (line.starts_with(L"diff --git "))
			return StartKind::Git;
		if (line.starts_with(L"diff ") && (next(1).starts_with(L"--- ") || next(1).starts_with(L"Binary files ")))
			return StartKind::Diff;
		if (line.starts_with(L"Index: ") && next(1).starts_with(L"===="))
			return StartKind::Index;
		if (line.starts_with(L"--- ") && next(1).starts_with(L"+++ ") && next(2).starts_with(L"@@ -"))
			return StartKind::Plain;
		return StartKind::None;
	}

	// the end of a quoted path that starts at text[0] ('"'), past the closing quote; npos if none
	size_t QuotedEnd(std::wstring_view text) {
		for (size_t i = 1; i < text.size(); i++) {
			if (text[i] == L'\\')
				i++;
			else if (text[i] == L'"')
				return i + 1;
		}
		return npos;
	}

	// a ---/+++ line's path: up to a tab (a timestamp or svn's "(revision 5)" follows it), unquoted; /dev/null: empty
	std::wstring HeaderPath(std::wstring_view text) {
		if (text.starts_with(L'"')) {
			if (auto end = QuotedEnd(text); end != npos)
				text = text.substr(0, end);
		}
		else if (auto tab = text.find(L'\t'); tab != npos) {
			text = text.substr(0, tab);
		}
		while (!text.empty() && text.back() == L' ')
			text.remove_suffix(1);
		auto path = PatchReader::Unquote(text);
		return path == L"/dev/null" ? std::wstring() : path;
	}

	std::wstring StripPrefix(std::wstring path, std::wstring_view prefix) {
		if (path.starts_with(prefix))
			path.erase(0, prefix.size());
		return path;
	}

	// "diff --git a/x b/y": a/x and b/y (quoted ones, or split where both halves name the same file, else at " b/")
	void SplitGitLine(std::wstring_view rest, std::wstring& left, std::wstring& right) {
		if (rest.starts_with(L'"')) {
			auto end = QuotedEnd(rest);
			if (end == npos)
				return;
			left = PatchReader::Unquote(rest.substr(0, end));
			right = PatchReader::Unquote(rest.substr(std::min(rest.size(), end + 1)));
			return;
		}
		if (rest.size() % 2 == 1) {
			auto half = rest.size() / 2;
			auto a = rest.substr(0, half), b = rest.substr(half + 1);
			if (rest[half] == L' ' && a.size() > 2 && a.substr(2) == b.substr(2)) {
				left = a;
				right = b;
				return;
			}
		}
		auto split = rest.find(L" b/");
		if (split == npos)
			split = rest.find(L' ');
		if (split == npos)
			return;
		left = rest.substr(0, split);
		right = PatchReader::Unquote(rest.substr(split + 1));
	}

	// the folders before the paths in a plain diff (diff -ruN old new: old/x and new/x; hg and others: a/x and b/x)
	void StripFolders(std::wstring& oldPath, std::wstring& newPath) {
		auto first = [](std::wstring const& path) { return path.find_first_of(L"/\\"); };
		if (!oldPath.empty() && !newPath.empty()) {
			auto o = first(oldPath), n = first(newPath);
			if (o == std::wstring::npos || n == std::wstring::npos)
				return;
			bool differ = oldPath.substr(0, o) != newPath.substr(0, n);
			bool ab = oldPath.starts_with(L"a/") && newPath.starts_with(L"b/");
			if ((differ || ab) && oldPath.substr(o + 1) == newPath.substr(n + 1)) {
				oldPath.erase(0, o + 1);
				newPath.erase(0, n + 1);
			}
			else if (ab) {
				oldPath.erase(0, 2);
				newPath.erase(0, 2);
			}
		}
		else {
			oldPath = StripPrefix(oldPath, L"a/");
			newPath = StripPrefix(newPath, L"b/");
		}
	}

	// a file from lines[i] (a start of kind); the line after it
	size_t ParseFile(Lines const& lines, size_t i, StartKind kind, PatchReader::File& file) {
		size_t start = i;
		std::wstring gitOld, gitNew, minus, plus, renameFrom, renameTo;
		bool haveMinus = false, havePlus = false, newFile = false, deletedFile = false;
		if (kind == StartKind::Git)
			SplitGitLine(lines[i].substr(11), gitOld, gitNew);
		if (kind != StartKind::Plain)
			i++;
		if (kind == StartKind::Index)
			i++;	// =====

		// the headers
		for (; i < lines.size(); i++) {
			auto line = lines[i];
			if (line.starts_with(L"@@ -") || IsSignature(line))	// the hunks, a mail's signature
				break;
			if (!haveMinus && line.starts_with(L"--- ")) {
				minus = HeaderPath(line.substr(4));
				haveMinus = true;
				continue;
			}
			if (haveMinus && !havePlus && line.starts_with(L"+++ ")) {
				plus = HeaderPath(line.substr(4));
				havePlus = true;
				continue;
			}
			if (havePlus)	// only a hunk comes after +++
				break;
			if (auto next = FileStart(lines, i); next != StartKind::None && next != StartKind::Plain)
				break;
			if (line.starts_with(L"new file mode "))
				newFile = true;
			else if (line.starts_with(L"deleted file mode "))
				deletedFile = true;
			else if (line.starts_with(L"rename from ") || line.starts_with(L"copy from "))
				renameFrom = PatchReader::Unquote(line.substr(line.find(L"from ") + 5));
			else if (line.starts_with(L"rename to ") || line.starts_with(L"copy to "))
				renameTo = PatchReader::Unquote(line.substr(line.find(L"to ") + 3));
			else if (line.starts_with(L"Binary files ") || line == L"GIT binary patch")
				file.Binary = true;
		}

		// the hunks, by their counts
		int oldCount = 0, newCount = 0;
		while (i < lines.size() && ParseHunkHeader(lines[i], oldCount, newCount)) {
			file.HasHunks = true;
			i++;
			while (i < lines.size() && (oldCount > 0 || newCount > 0)) {
				auto line = lines[i];
				auto c = line.empty() ? L' ' : line[0];	// an empty context line some tools trim
				if (c == L' ') {
					oldCount--;
					newCount--;
				}
				else if (c == L'-') {
					oldCount--;
					file.Deletions++;
				}
				else if (c == L'+') {
					newCount--;
					file.Additions++;
				}
				else if (c != L'\\') {
					break;	// cut short: DiffView says what's wrong
				}
				i++;
			}
			if (i < lines.size() && lines[i].starts_with(L"\\"))
				i++;
		}
		file.Text = Join(lines, start, i);

		// the paths: ---/+++ first, then rename from/to, then the diff --git line
		std::wstring oldPath, newPath;
		bool git = kind == StartKind::Git;
		if (haveMinus && havePlus) {
			oldPath = git ? StripPrefix(minus, L"a/") : minus;
			newPath = git ? StripPrefix(plus, L"b/") : plus;
			if (!git)
				StripFolders(oldPath, newPath);
		}
		else if (!renameFrom.empty() && !renameTo.empty()) {
			oldPath = renameFrom;
			newPath = renameTo;
		}
		else if (git) {
			oldPath = StripPrefix(gitOld, L"a/");
			newPath = StripPrefix(gitNew, L"b/");
		}
		else if (kind == StartKind::Index) {
			oldPath = newPath = std::wstring(lines[start].substr(7));
		}
		if (!renameFrom.empty() && !renameTo.empty() && !haveMinus) {
			oldPath = renameFrom;
			newPath = renameTo;
		}
		if (newFile && !haveMinus)
			oldPath.clear();
		if (deletedFile && !havePlus)
			newPath.clear();
		if (oldPath.empty() && newPath.empty())
			newPath = L"(unnamed)";
		file.OldPath = oldPath;
		file.NewPath = newPath;
		file.Status = oldPath.empty() ? FileStatus::Added : newPath.empty() ? FileStatus::Deleted
			: oldPath != newPath ? FileStatus::Renamed : FileStatus::Modified;
		return i;
	}

	std::wstring EscapeMarkdown(std::wstring_view text) {
		std::wstring escaped;
		for (auto c : text) {
			if (c == L'<' || c == L'>' || c == L'*' || c == L'_' || c == L'`' || c == L'[' || c == L']' || c == L'\\')
				escaped += L'\\';
			escaped += c;
		}
		return escaped;
	}

	// the text outside the files: git format-patch's mails (headers, message; the diffstat after "---" and the
	// signature after "-- " left out), anything else as a code block
	// "[PATCH 2/3] Fix it" (or [PATCH v2 2/3], [RFC PATCH]...): "Fix it"
	std::wstring PlainSubject(std::wstring subject) {
		if (subject.starts_with(L'[')) {
			if (auto end = subject.find(L']'); end != std::wstring::npos) {
				subject.erase(0, end + 1);
				subject.erase(0, subject.find_first_not_of(L' '));
			}
		}
		return subject.empty() ? L"(no subject)" : subject;
	}

	void AddOutside(Lines const& lines, size_t first, size_t last, std::wstring& overview, std::vector<std::wstring>& commits) {
		std::vector<std::wstring_view> loose;
		auto flushLoose = [&] {
			while (!loose.empty() && loose.back().empty())
				loose.pop_back();
			size_t from = 0;
			while (from < loose.size() && loose[from].empty())
				from++;
			if (from < loose.size()) {
				overview += L"```\n";
				for (size_t k = from; k < loose.size(); k++)
					overview += std::wstring(loose[k]) + L"\n";
				overview += L"```\n\n";
			}
			loose.clear();
			};
		auto isHeader = [](std::wstring_view line) {
			return line.starts_with(L"From: ") || line.starts_with(L"Subject: ") || line.starts_with(L"Date: ");
			};
		size_t i = first;
		while (i < last) {
			auto line = lines[i];
			if (IsSignature(line)) {	// a signature: to the next blank line
				while (i < last && !lines[i].empty())
					i++;
				continue;
			}
			bool mbox = line.starts_with(L"From ") && i + 1 < last && isHeader(lines[i + 1]);
			if (!mbox && !isHeader(line)) {
				loose.push_back(line);
				i++;
				continue;
			}
			flushLoose();
			if (mbox)
				i++;
			// the headers (a long one goes on in lines that start with a space)
			std::wstring from, date, subject, *last_ = nullptr;
			for (; i < last && !lines[i].empty(); i++) {
				auto header = lines[i];
				if ((header[0] == L' ' || header[0] == L'\t') && last_) {
					*last_ += L" " + std::wstring(header.substr(header.find_first_not_of(L" \t")));
					continue;
				}
				last_ = nullptr;
				if (header.starts_with(L"From: "))
					last_ = &(from = header.substr(6));
				else if (header.starts_with(L"Date: "))
					last_ = &(date = header.substr(6));
				else if (header.starts_with(L"Subject: "))
					last_ = &(subject = header.substr(9));
			}
			// the message, to "---" (the diffstat after it isn't needed: the files are listed)
			std::vector<std::wstring_view> body;
			for (; i < last && lines[i] != L"---" && !IsSignature(lines[i]); i++)
				body.push_back(lines[i]);
			if (i < last && lines[i] == L"---") {
				while (i < last && !IsSignature(lines[i]) && !(lines[i].starts_with(L"From ") && i + 1 < last && isHeader(lines[i + 1])))
					i++;
			}
			while (!body.empty() && body.back().empty())
				body.pop_back();
			size_t b = 0;
			while (b < body.size() && body[b].empty())
				b++;
			overview += L"## " + EscapeMarkdown(subject.empty() ? L"(no subject)" : subject) + L"\n\n";
			commits.push_back(PlainSubject(subject));
			if (!from.empty())
				overview += L"**From:** " + EscapeMarkdown(from) + (date.empty() ? L"\n\n" : L"  \n");
			if (!date.empty())
				overview += L"**Date:** " + EscapeMarkdown(date) + L"\n\n";
			for (; b < body.size(); b++)
				overview += std::wstring(body[b]) + L"\n";
			overview += L"\n";
		}
		flushLoose();
	}
}

bool PatchReader::Parse(std::wstring_view text, Result& result, std::wstring& error) {
	result = {};
	auto lines = SplitLines(text);
	size_t outside = 0;	// the first line not in a file
	for (size_t i = 0; i < lines.size();) {
		auto kind = FileStart(lines, i);
		if (kind == StartKind::None) {
			i++;
			continue;
		}
		AddOutside(lines, outside, i, result.Overview, result.Commits);
		File file;
		file.Commit = (int)result.Commits.size() - 1;
		i = ParseFile(lines, i, kind, file);
		result.Files.push_back(std::move(file));
		outside = i;
	}
	AddOutside(lines, outside, lines.size(), result.Overview, result.Commits);
	while (result.Overview.ends_with(L"\n\n"))
		result.Overview.pop_back();
	if (result.Files.empty()) {
		error = L"There are no file changes in it: it isn't a unified diff (git diff, diff -u, svn diff or git format-patch).";
		result.Overview.clear();
		return false;
	}
	// the commits with files (a cover letter has none), numbered again
	std::vector<int> renumber(result.Commits.size(), -1);
	std::vector<std::wstring> commits;
	for (auto& file : result.Files) {
		if (file.Commit < 0)
			continue;
		if (renumber[file.Commit] < 0) {
			renumber[file.Commit] = (int)commits.size();
			commits.push_back(result.Commits[file.Commit]);
		}
		file.Commit = renumber[file.Commit];
	}
	result.Commits = std::move(commits);
	// no files' text alone (a patch with only a comment before the files): an overview isn't worth it
	if (result.Overview.find(L"## ") == std::wstring::npos)
		result.Overview.clear();
	return true;
}

std::wstring PatchReader::CommitLabel(Result const& result, int commit) {
	if (commit < 0 || commit >= (int)result.Commits.size())
		return {};
	return std::format(L"{}/{} {}", commit + 1, result.Commits.size(), result.Commits[commit]);
}

std::wstring PatchReader::Reverse(std::wstring_view text) {
	auto lines = SplitLines(text);
	std::wstring out;
	auto add = [&](std::wstring_view line) {
		out += line;
		out += L'\n';
		};
	size_t i = 0;
	// the headers
	std::optional<std::wstring_view> minus;
	std::wstring_view pendingRename;	// a "rename to" turned "rename from" goes before the other
	for (; i < lines.size() && !lines[i].starts_with(L"@@ -"); i++) {
		auto line = lines[i];
		auto swapped = [&](std::wstring_view a, std::wstring_view b) -> std::optional<std::wstring> {
			if (line.starts_with(a))
				return std::wstring(b) + std::wstring(line.substr(a.size()));
			if (line.starts_with(b))
				return std::wstring(a) + std::wstring(line.substr(b.size()));
			return std::nullopt;
			};
		if (line.starts_with(L"--- ") && !minus) {
			minus = line.substr(4);
			continue;
		}
		if (line.starts_with(L"+++ ") && minus) {
			add(L"--- " + std::wstring(line.substr(4)));
			add(L"+++ " + std::wstring(*minus));
			minus.reset();
			continue;
		}
		if (auto s = swapped(L"new file mode ", L"deleted file mode "))
			add(*s);
		else if (auto s = swapped(L"old mode ", L"new mode "))
			add(*s);
		else if (line.starts_with(L"rename from ")) {
			pendingRename = line.substr(12);
		}
		else if (line.starts_with(L"rename to ")) {
			add(L"rename from " + std::wstring(line.substr(10)));
			if (!pendingRename.empty())
				add(L"rename to " + std::wstring(pendingRename));
			pendingRename = {};
		}
		else
			add(line);
	}
	if (minus)
		add(L"--- " + std::wstring(*minus));
	if (!pendingRename.empty())
		add(L"rename to " + std::wstring(pendingRename));

	// the hunks: a change's lines (a "\ No newline" line goes with the line before it) with the removed ones first
	std::vector<std::wstring> removed, added;	// as they'll be written
	std::wstring* lastLine = nullptr;
	auto flush = [&] {
		for (auto& l : removed)
			out += l;
		for (auto& l : added)
			out += l;
		removed.clear();
		added.clear();
		lastLine = nullptr;
		};
	for (; i < lines.size(); i++) {
		auto line = lines[i];
		int o, n;
		std::wstring_view oldPart, newPart, rest;
		if (ParseHunkHeader(line, o, n, &oldPart, &newPart, &rest)) {
			flush();
			add(L"@@ -" + std::wstring(newPart.substr(1)) + L" +" + std::wstring(oldPart.substr(1)) + std::wstring(rest));
			continue;
		}
		auto c = line.empty() ? L' ' : line[0];
		if (c == L'-' || c == L'+') {
			// what was removed is added now, and the other way around
			auto& list = c == L'+' ? removed : added;
			list.push_back(std::wstring(1, c == L'+' ? L'-' : L'+') + std::wstring(line.substr(1)) + L"\n");
			lastLine = &list.back();
		}
		else if (c == L'\\' && lastLine) {
			*lastLine += std::wstring(line) + L"\n";
		}
		else {
			flush();
			add(line);
		}
	}
	flush();
	return out;
}

std::wstring PatchReader::Unquote(std::wstring_view path) {
	if (path.size() < 2 || path.front() != L'"' || path.back() != L'"')
		return std::wstring(path);
	path = path.substr(1, path.size() - 2);
	// the bytes (git's octal escapes are UTF-8's), then UTF-16 again
	std::string bytes;
	auto append = [&](std::wstring_view text) {
		if (text.empty())
			return;
		int size = ::WideCharToMultiByte(CP_UTF8, 0, text.data(), (int)text.size(), nullptr, 0, nullptr, nullptr);
		auto at = bytes.size();
		bytes.resize(at + size);
		::WideCharToMultiByte(CP_UTF8, 0, text.data(), (int)text.size(), bytes.data() + at, size, nullptr, nullptr);
		};
	size_t run = 0;
	for (size_t i = 0; i < path.size(); i++) {
		if (path[i] != L'\\' || i + 1 >= path.size())
			continue;
		append(path.substr(run, i - run));
		auto c = path[++i];
		if (c >= L'0' && c <= L'7') {
			int value = 0, digits = 0;
			for (; digits < 3 && i < path.size() && path[i] >= L'0' && path[i] <= L'7'; digits++, i++)
				value = value * 8 + (path[i] - L'0');
			i--;
			bytes += (char)value;
		}
		else {
			switch (c) {
				case L't': bytes += '\t'; break;
				case L'n': bytes += '\n'; break;
				case L'r': bytes += '\r'; break;
				case L'a': bytes += '\a'; break;
				case L'b': bytes += '\b'; break;
				case L'f': bytes += '\f'; break;
				case L'v': bytes += '\v'; break;
				default: append(std::wstring_view(&path[i], 1)); break;	// \\ and \"
			}
		}
		run = i + 1;
	}
	append(path.substr(run));
	int size = ::MultiByteToWideChar(CP_UTF8, 0, bytes.data(), (int)bytes.size(), nullptr, 0);
	std::wstring result(size, L'\0');
	::MultiByteToWideChar(CP_UTF8, 0, bytes.data(), (int)bytes.size(), result.data(), size);
	return result;
}

bool PatchReader::IsPatchFile(std::wstring_view path) {
	auto dot = path.find_last_of(L".\\/");
	if (dot == npos || path[dot] != L'.')
		return false;
	auto ext = path.substr(dot);
	return ::_wcsicmp(std::wstring(ext).c_str(), L".diff") == 0 || ::_wcsicmp(std::wstring(ext).c_str(), L".patch") == 0;
}
