#pragma once

// Bytes (a file's, or a blob from GitHub) to the UTF-16 text DiffView compares.

enum class TextEncoding {
	Utf8,		// no BOM (ASCII too)
	Utf8Bom,
	Utf16LE,	// with a BOM
	Utf16BE,
	Ansi,		// not valid UTF-8: the system's ANSI code page
};

struct DecodedText {
	std::wstring Text;
	TextEncoding Encoding{ TextEncoding::Utf8 };
	bool Binary{ false };		// a NUL byte early on (as git decides); Text is empty
};

namespace TextDecoder {
	DecodedText Decode(std::string_view bytes);
	PCWSTR EncodingName(TextEncoding encoding);

	// the whole file; false and the system's message in error if it can't be read (or is larger than maxSize)
	bool ReadFile(PCWSTR path, std::string& bytes, std::wstring& error, size_t maxSize = 512 << 20);
	// what the user sees for a failed Win32 call
	std::wstring ErrorMessage(DWORD error);
}
