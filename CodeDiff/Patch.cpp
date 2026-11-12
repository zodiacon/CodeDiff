#include "pch.h"
#include "Patch.h"

std::wstring Patch::SideName(std::wstring const& path, bool right) {
	return path.empty() ? std::wstring(L"/dev/null") : (right ? L"b/" : L"a/") + path;
}

std::wstring Patch::ToLf(std::wstring_view text) {
	std::wstring result;
	result.reserve(text.size());
	for (size_t i = 0; i < text.size(); i++) {
		if (text[i] == L'\r' && i + 1 < text.size() && text[i + 1] == L'\n')
			continue;
		result += text[i];
	}
	return result;
}

std::wstring Patch::Entry(std::wstring const& oldPath, std::wstring const& newPath, FileStatus status, std::wstring_view unified,
	bool binary, std::wstring const& error) {
	// git names both sides even for a new or deleted file
	auto& oldName = oldPath.empty() ? newPath : oldPath;
	auto& newName = newPath.empty() ? oldPath : newPath;
	if (!error.empty()) {
		auto first = error.substr(0, error.find_first_of(L"\r\n"));
		return std::format(L"# {}: not read: {}\n", newName, first);
	}
	bool renamed = status == FileStatus::Renamed && !oldPath.empty() && !newPath.empty() && oldPath != newPath;
	// a binary file: a note (git's "Binary files ... differ" needs an index line of blob hashes, without which git apply
	// reads on into the next file; and no tool could apply it without the bytes anyway)
	if (binary) {
		auto what = oldPath.empty() ? L"added" : newPath.empty() ? L"deleted" : renamed ? L"renamed from " + oldPath : std::wstring(L"changed");
		return std::format(L"# {}: binary, {}, not in the patch\n", newName, what);
	}
	if (unified.empty() && !renamed)
		return {};

	auto text = std::format(L"diff --git a/{} b/{}\n", oldName, newName);
	if (oldPath.empty())
		text += L"new file mode 100644\n";
	else if (newPath.empty())
		text += L"deleted file mode 100644\n";
	else if (renamed) {
		if (unified.empty())
			text += L"similarity index 100%\n";
		text += std::format(L"rename from {}\nrename to {}\n", oldPath, newPath);
	}
	return text + ToLf(unified);
}

std::wstring Patch::FileName(std::wstring const& title) {
	std::wstring name;
	for (auto c : title) {
		if (c < 32 || wcschr(L"<>:\"/\\|?*", c))
			name += L'_';
		else
			name += c;
	}
	while (!name.empty() && (name.back() == L' ' || name.back() == L'.'))
		name.pop_back();
	return (name.empty() ? std::wstring(L"changes") : name) + L".patch";
}
