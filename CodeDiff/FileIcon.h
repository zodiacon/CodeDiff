#pragma once

#include <string_view>

// The file tree's icons: a file's kind from its name (its extension, or a few names without one), and binary when
// it was found to be (or its extension says so). Anything not covered is Text.
enum class FileIcon {
	Text,
	Binary,
	C,
	Cpp,
	Header,
	Script,
	Xml,
	_Count
};

namespace FileIcons {
	FileIcon Of(std::wstring_view path, bool binary = false);
}
