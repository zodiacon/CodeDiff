#pragma once

#include "HttpClient.h"
#include "TokenStore.h"
#include <mutex>
#include <nlohmann/json.hpp>

// The GitHub REST API for one host, on worker threads: JSON (with paging), and a file's bytes at a commit. The token is
// looked up on the first request (TokenStore). Error messages say what to do: a 404 of a private repository needs a
// token, a spent rate limit says when it resets.
class GitHubClient {
public:
	GitHubClient(std::wstring host, std::wstring apiUrl);

	std::wstring const& GetHost() const {
		return m_Host;
	}

	// path: after the API's root (/repos/...); the JSON of the response
	bool GetJson(std::wstring const& path, nlohmann::json& json, std::stop_token const& stop, std::wstring& error) const;
	// a list over pages (per_page=100): each page's array, or the array in each page's member (a commit's "files"),
	// until there are no more pages or maxItems
	bool GetPaged(std::wstring const& path, char const* member, size_t maxItems, std::vector<nlohmann::json>& items,
		std::atomic<int>* progress, std::stop_token const& stop, std::wstring& error, nlohmann::json* firstPage = nullptr) const;
	// POST a JSON body (a review comment); the created object's JSON (201)
	bool PostJson(std::wstring const& path, nlohmann::json const& body, nlohmann::json& json, std::stop_token const& stop, std::wstring& error) const;
	// a file's bytes at a ref; found false (and true returned) if it isn't there
	bool GetContents(std::wstring const& repo, std::wstring const& path, std::wstring const& ref, std::string& bytes,
		bool& found, std::stop_token const& stop, std::wstring& error) const;

	// the last rate limit GitHub reported (any host): remaining < 0 if none yet
	struct RateLimit {
		int Remaining{ -1 }, Limit{ -1 };
		time_t Reset{ 0 };
	};
	static RateLimit GetRateLimit();

private:
	bool Request(std::wstring const& url, PCWSTR accept, HttpResponse& response, std::stop_token const& stop, std::wstring& error,
		PCWSTR method = L"GET", std::string_view body = {}) const;
	std::wstring Explain(HttpResponse const& response) const;
	GitHubToken GetToken() const;
	void ForgetToken() const;

	HttpClient m_Http;
	std::wstring m_Host, m_ApiUrl;
	// looked up on first use, and again after GitHub refused it (401, or SSO not authorized): a token
	// renewed meanwhile (gh auth refresh, Options > GitHub) is picked up on F5
	mutable std::mutex m_TokenLock;
	mutable bool m_HaveToken{ false };
	mutable GitHubToken m_Token;
};

// the next page's URL from a Link header (rel="next"), empty if none
std::wstring GetNextLink(std::wstring const& link);
// the authorization URL in an X-GitHub-SSO header ("required; url=https://..."), empty if none
std::wstring GetSsoUrl(std::wstring const& header);
// the SSO authorization URL an error message from GitHubClient carries, empty if none
std::wstring FindSsoUrl(std::wstring const& error);
// an error from GitHub in a message box; one that needs SSO authorization offers to open its page in the browser
void ShowGitHubError(HWND hWnd, std::wstring const& error);
