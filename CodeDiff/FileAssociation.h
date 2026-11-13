#pragma once

// CodeDiff in Explorer's "Open with" for .diff and .patch files (for the current user): a ProgID, CodeDiff.Patch, that
// opens a file with this exe, listed in each extension's OpenWithProgids. Windows lets only the user make it the
// default ("Always use this app"), so the files' defaults aren't touched. classesKey: under HKEY_CURRENT_USER
// (Software\Classes; the tests use another key).
namespace FileAssociation {
	constexpr PCWSTR ClassesKey = L"Software\\Classes";
	constexpr PCWSTR ProgId = L"CodeDiff.Patch";

	bool Register(std::wstring const& exePath, PCWSTR classesKey = ClassesKey);
	bool Unregister(PCWSTR classesKey = ClassesKey);
	// registered, to open with this exe
	bool IsRegistered(std::wstring const& exePath, PCWSTR classesKey = ClassesKey);
	// the command that opens a file
	std::wstring Command(std::wstring const& exePath);
}
