#include "pch.h"
#include "HttpClient.h"
#include "TextDecoder.h"
#include <winhttp.h>

#pragma comment(lib, "winhttp")

namespace {
	struct InternetHandle {
		std::atomic<HINTERNET> Handle{ nullptr };

		~InternetHandle() {
			Close();
		}
		void Close() {
			if (auto h = Handle.exchange(nullptr))
				::WinHttpCloseHandle(h);
		}
		HINTERNET Get() const {
			return Handle.load();
		}
	};

	std::wstring QueryHeader(HINTERNET request, PCWSTR name) {
		DWORD size = 0;
		::WinHttpQueryHeaders(request, WINHTTP_QUERY_CUSTOM, name, WINHTTP_NO_OUTPUT_BUFFER, &size, WINHTTP_NO_HEADER_INDEX);
		if (::GetLastError() != ERROR_INSUFFICIENT_BUFFER || size == 0)
			return {};
		std::wstring value(size / sizeof(WCHAR), L'\0');
		if (!::WinHttpQueryHeaders(request, WINHTTP_QUERY_CUSTOM, name, value.data(), &size, WINHTTP_NO_HEADER_INDEX))
			return {};
		value.resize(size / sizeof(WCHAR));
		return value;
	}

	std::wstring WinHttpError(DWORD error) {
		switch (error) {
			case ERROR_WINHTTP_CANNOT_CONNECT: return L"Can't connect to the server.";
			case ERROR_WINHTTP_NAME_NOT_RESOLVED: return L"The server's name can't be resolved (offline?).";
			case ERROR_WINHTTP_TIMEOUT: return L"The server didn't answer in time.";
			case ERROR_WINHTTP_SECURE_FAILURE: return L"The secure connection failed (certificate?).";
			case ERROR_WINHTTP_OPERATION_CANCELLED: return L"Canceled.";
		}
		WCHAR text[512];
		if (::FormatMessageW(FORMAT_MESSAGE_FROM_HMODULE | FORMAT_MESSAGE_IGNORE_INSERTS, ::GetModuleHandleW(L"winhttp.dll"),
			error, 0, text, _countof(text), nullptr))
			return text;
		return TextDecoder::ErrorMessage(error);
	}
}

HttpClient::HttpClient() {
	m_Session = ::WinHttpOpen(L"CodeDiff/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
	if (!m_Session)	// before Windows 8.1
		m_Session = ::WinHttpOpen(L"CodeDiff/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
	if (m_Session) {
		DWORD decompress = WINHTTP_DECOMPRESSION_FLAG_ALL;
		::WinHttpSetOption(m_Session, WINHTTP_OPTION_DECOMPRESSION, &decompress, sizeof(decompress));
		DWORD protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2 | WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3;
		if (!::WinHttpSetOption(m_Session, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof(protocols))) {
			protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
			::WinHttpSetOption(m_Session, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof(protocols));
		}
		::WinHttpSetTimeouts(m_Session, 0, 30000, 30000, 60000);
	}
}

HttpClient::~HttpClient() {
	if (m_Session)
		::WinHttpCloseHandle(m_Session);
}

bool HttpClient::Get(std::wstring const& url, std::vector<std::wstring> const& headers, HttpResponse& response,
	std::stop_token const& stop, std::wstring& error, size_t maxSize) const {
	return Send(L"GET", url, headers, {}, response, stop, error, maxSize);
}

bool HttpClient::Send(PCWSTR method, std::wstring const& url, std::vector<std::wstring> const& headers, std::string_view body,
	HttpResponse& response, std::stop_token const& stop, std::wstring& error, size_t maxSize) const {
	response = {};
	if (!m_Session) {
		error = WinHttpError(::GetLastError());
		return false;
	}

	URL_COMPONENTS parts{ sizeof(parts) };
	parts.dwHostNameLength = parts.dwUrlPathLength = parts.dwExtraInfoLength = (DWORD)-1;
	if (!::WinHttpCrackUrl(url.c_str(), (DWORD)url.size(), 0, &parts)) {
		error = L"Not a valid URL: " + url;
		return false;
	}
	std::wstring host(parts.lpszHostName, parts.dwHostNameLength);
	std::wstring path(parts.lpszUrlPath, parts.dwUrlPathLength);
	path.append(parts.lpszExtraInfo, parts.dwExtraInfoLength);

	InternetHandle connection, request;
	connection.Handle = ::WinHttpConnect(m_Session, host.c_str(), parts.nPort, 0);
	if (connection.Get())
		request.Handle = ::WinHttpOpenRequest(connection.Get(), method, path.c_str(), nullptr, WINHTTP_NO_REFERER,
			WINHTTP_DEFAULT_ACCEPT_TYPES, parts.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0);
	if (!request.Get()) {
		error = WinHttpError(::GetLastError());
		return false;
	}
	// a stop closes the request under the blocked call, which then fails
	std::stop_callback cancel(stop, [&] { request.Close(); });

	for (auto& header : headers)
		::WinHttpAddRequestHeaders(request.Get(), header.c_str(), (DWORD)header.size(), WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE);

	auto fail = [&] {
		error = stop.stop_requested() ? L"Canceled." : WinHttpError(::GetLastError());
		return false;
		};
	auto data = body.empty() ? WINHTTP_NO_REQUEST_DATA : const_cast<char*>(body.data());
	if (!::WinHttpSendRequest(request.Get(), WINHTTP_NO_ADDITIONAL_HEADERS, 0, data, (DWORD)body.size(), (DWORD)body.size(), 0)
		|| !::WinHttpReceiveResponse(request.Get(), nullptr))
		return fail();

	DWORD status = 0, size = sizeof(status);
	::WinHttpQueryHeaders(request.Get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
		&status, &size, WINHTTP_NO_HEADER_INDEX);
	response.Status = status;
	response.Link = QueryHeader(request.Get(), L"Link");
	response.RateLimit = QueryHeader(request.Get(), L"X-RateLimit-Limit");
	response.RateRemaining = QueryHeader(request.Get(), L"X-RateLimit-Remaining");
	response.RateReset = QueryHeader(request.Get(), L"X-RateLimit-Reset");
	response.ContentType = QueryHeader(request.Get(), L"Content-Type");
	response.GitHubSso = QueryHeader(request.Get(), L"X-GitHub-SSO");

	char buffer[1 << 16];
	for (;;) {
		DWORD read = 0;
		if (!::WinHttpReadData(request.Get(), buffer, sizeof(buffer), &read))
			return fail();
		if (read == 0)
			break;
		if (response.Body.size() + read > maxSize) {
			error = std::format(L"The response is larger than {} MB.", maxSize >> 20);
			return false;
		}
		response.Body.append(buffer, read);
	}
	return true;
}
