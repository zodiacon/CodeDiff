#pragma once

// UTF-8 (the web's, JSON's) to and from the UTF-16 Windows takes.
namespace Strings {
	inline std::string ToUtf8(std::wstring_view text) {
		if (text.empty())
			return {};
		int size = ::WideCharToMultiByte(CP_UTF8, 0, text.data(), (int)text.size(), nullptr, 0, nullptr, nullptr);
		std::string result(size, '\0');
		::WideCharToMultiByte(CP_UTF8, 0, text.data(), (int)text.size(), result.data(), size, nullptr, nullptr);
		return result;
	}

	inline std::wstring FromUtf8(std::string_view text) {
		if (text.empty())
			return {};
		int size = ::MultiByteToWideChar(CP_UTF8, 0, text.data(), (int)text.size(), nullptr, 0);
		std::wstring result(size, L'\0');
		::MultiByteToWideChar(CP_UTF8, 0, text.data(), (int)text.size(), result.data(), size);
		return result;
	}

	// percent-encodes all but the unreserved characters (RFC 3986) and those in keep (a path keeps its '/')
	inline std::wstring UrlEncode(std::wstring_view text, std::string_view keep = "") {
		std::wstring result;
		for (unsigned char c : ToUtf8(text)) {
			if (isalnum(c) || c == '-' || c == '.' || c == '_' || c == '~' || keep.find((char)c) != std::string_view::npos)
				result += (wchar_t)c;
			else
				result += std::format(L"%{:02X}", c);
		}
		return result;
	}

	// %XX runs are UTF-8 bytes; the other characters stay as they are (a surrogate pair isn't split)
	inline std::wstring UrlDecode(std::wstring_view text) {
		std::wstring result;
		std::string bytes;	// the run of %XX being decoded
		for (size_t i = 0; i < text.size(); i++) {
			if (text[i] == L'%' && i + 2 < text.size() && iswxdigit(text[i + 1]) && iswxdigit(text[i + 2])) {
				bytes += (char)std::stoi(std::wstring(text.substr(i + 1, 2)), nullptr, 16);
				i += 2;
				continue;
			}
			if (!bytes.empty()) {
				result += FromUtf8(bytes);
				bytes.clear();
			}
			result += text[i];
		}
		return result + FromUtf8(bytes);
	}
}
