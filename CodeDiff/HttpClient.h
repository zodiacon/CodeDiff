#pragma once

#include <stop_token>

struct HttpResponse {
	DWORD Status{ 0 };
	std::string Body;
	// the headers the GitHub client reads; empty if absent
	std::wstring Link, RateLimit, RateRemaining, RateReset, ContentType;
	// X-GitHub-SSO: "required; url=..." when the token isn't authorized for an organization's SAML SSO
	std::wstring GitHubSso;
};

// GET requests over WinHTTP, synchronous (on a worker thread). One session, shared by the threads; a request in
// flight stops when its stop token is asked to (its handle is closed under it).
class HttpClient {
public:
	HttpClient();
	~HttpClient();
	HttpClient(HttpClient const&) = delete;
	HttpClient& operator=(HttpClient const&) = delete;

	// headers: "Name: value" lines; false (and why in error) if there's no response; any status is a response
	bool Get(std::wstring const& url, std::vector<std::wstring> const& headers, HttpResponse& response,
		std::stop_token const& stop, std::wstring& error, size_t maxSize = 128 << 20) const;
	// another method (POST) with a body; headers should say its Content-Type
	bool Send(PCWSTR method, std::wstring const& url, std::vector<std::wstring> const& headers, std::string_view body,
		HttpResponse& response, std::stop_token const& stop, std::wstring& error, size_t maxSize = 16 << 20) const;

private:
	void* m_Session{ nullptr };	// HINTERNET
};
