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

	// ---- Writing (merged text saved back) ----

	// text to bytes in an encoding (with its BOM); false if it has characters the ANSI code page can't hold
	bool Encode(std::wstring_view text, TextEncoding encoding, std::string& bytes);
	// writes it whole or not at all: a file beside it, then put in its place (attributes and ACL kept); the folders
	// it's in are made if they aren't there
	bool WriteFile(PCWSTR path, std::string_view bytes, std::wstring& error);
	// the last write time, to tell a file changed since it was read; 0 if it isn't there
	ULONGLONG GetWriteTime(PCWSTR path);

	// a text's line break (the first one: \r\n, \n or \r; \r\n if it has none) and whether it ends with one
	std::wstring_view DetectLineBreak(std::wstring_view text);
	bool EndsWithLineBreak(std::wstring_view text);
	// lines joined with \r\n (as DiffView gives them) to the file's line break, and one at the end if finalBreak (the file
	// had one and has lines: an empty file has none)
	std::wstring WithLineBreaks(std::wstring_view crlfText, std::wstring_view lineBreak, bool finalBreak);
}
