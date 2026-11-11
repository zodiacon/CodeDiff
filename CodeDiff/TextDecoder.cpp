#include "pch.h"
#include "TextDecoder.h"

namespace {
	// git's test: a NUL in the first 8000 bytes makes a file binary (a UTF-16 file has a BOM, checked first)
	bool LooksBinary(std::string_view bytes) {
		return bytes.substr(0, 8000).find('\0') != std::string_view::npos;
	}

	std::wstring FromCodePage(UINT cp, std::string_view bytes, DWORD flags, bool& ok) {
		ok = true;
		if (bytes.empty())
			return {};
		int count = ::MultiByteToWideChar(cp, flags, bytes.data(), (int)bytes.size(), nullptr, 0);
		if (count <= 0) {
			ok = false;
			return {};
		}
		std::wstring text(count, L'\0');
		::MultiByteToWideChar(cp, flags, bytes.data(), (int)bytes.size(), text.data(), count);
		return text;
	}

	std::wstring FromUtf16(std::string_view bytes, bool bigEndian) {
		std::wstring text(bytes.size() / 2, L'\0');
		for (size_t i = 0; i < text.size(); i++) {
			auto b0 = (unsigned char)bytes[2 * i], b1 = (unsigned char)bytes[2 * i + 1];
			text[i] = bigEndian ? (wchar_t)((b0 << 8) | b1) : (wchar_t)((b1 << 8) | b0);
		}
		return text;
	}
}

DecodedText TextDecoder::Decode(std::string_view bytes) {
	DecodedText result;
	if (bytes.size() >= 3 && bytes.starts_with("\xEF\xBB\xBF")) {
		bool ok;
		result.Encoding = TextEncoding::Utf8Bom;
		result.Text = FromCodePage(CP_UTF8, bytes.substr(3), 0, ok);
		return result;
	}
	if (bytes.size() >= 2 && bytes.starts_with("\xFF\xFE")) {
		result.Encoding = TextEncoding::Utf16LE;
		result.Text = FromUtf16(bytes.substr(2), false);
		return result;
	}
	if (bytes.size() >= 2 && bytes.starts_with("\xFE\xFF")) {
		result.Encoding = TextEncoding::Utf16BE;
		result.Text = FromUtf16(bytes.substr(2), true);
		return result;
	}
	if (LooksBinary(bytes)) {
		result.Binary = true;
		return result;
	}
	bool ok;
	result.Text = FromCodePage(CP_UTF8, bytes, MB_ERR_INVALID_CHARS, ok);
	if (!ok) {
		result.Encoding = TextEncoding::Ansi;
		result.Text = FromCodePage(CP_ACP, bytes, 0, ok);
	}
	return result;
}

PCWSTR TextDecoder::EncodingName(TextEncoding encoding) {
	switch (encoding) {
		case TextEncoding::Utf8: return L"UTF-8";
		case TextEncoding::Utf8Bom: return L"UTF-8 BOM";
		case TextEncoding::Utf16LE: return L"UTF-16 LE";
		case TextEncoding::Utf16BE: return L"UTF-16 BE";
		case TextEncoding::Ansi: return L"ANSI";
	}
	return L"";
}

std::wstring TextDecoder::ErrorMessage(DWORD error) {
	PWSTR buffer = nullptr;
	auto len = ::FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
		nullptr, error, 0, (PWSTR)&buffer, 0, nullptr);
	std::wstring text;
	if (len && buffer) {
		text.assign(buffer, len);
		while (!text.empty() && (text.back() == L'\n' || text.back() == L'\r' || text.back() == L' '))
			text.pop_back();
	}
	else {
		text = std::format(L"Error {}", error);
	}
	if (buffer)
		::LocalFree(buffer);
	return text;
}

bool TextDecoder::ReadFile(PCWSTR path, std::string& bytes, std::wstring& error, size_t maxSize) {
	CHandle file(::CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
		OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr));
	if (file == INVALID_HANDLE_VALUE) {
		file.Detach();
		error = ErrorMessage(::GetLastError());
		return false;
	}
	LARGE_INTEGER size;
	if (!::GetFileSizeEx(file, &size)) {
		error = ErrorMessage(::GetLastError());
		return false;
	}
	if ((unsigned long long)size.QuadPart > maxSize) {
		error = std::format(L"The file is too large ({} MB; at most {} MB)", size.QuadPart >> 20, maxSize >> 20);
		return false;
	}
	bytes.resize((size_t)size.QuadPart);
	size_t done = 0;
	while (done < bytes.size()) {
		DWORD read = 0;
		auto chunk = (DWORD)std::min<size_t>(bytes.size() - done, 1 << 24);
		if (!::ReadFile(file, bytes.data() + done, chunk, &read, nullptr)) {
			error = ErrorMessage(::GetLastError());
			return false;
		}
		if (read == 0)
			break;
		done += read;
	}
	bytes.resize(done);
	return true;
}
