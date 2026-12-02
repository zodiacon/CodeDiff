#include "pch.h"
#include "GitHubClient.h"
#include "StringHelpers.h"
#include "resource.h"

namespace {
	std::mutex s_RateLock;
	GitHubClient::RateLimit s_Rate;

	void NoteRateLimit(HttpResponse const& response) {
		if (response.RateRemaining.empty())
			return;
		std::lock_guard lock(s_RateLock);
		s_Rate.Remaining = _wtoi(response.RateRemaining.c_str());
		s_Rate.Limit = _wtoi(response.RateLimit.c_str());
		s_Rate.Reset = (time_t)_wtoi64(response.RateReset.c_str());
	}

	std::wstring PathWithQuery(std::wstring const& path, PCWSTR query) {
		return path + (path.find(L'?') == std::wstring::npos ? L"?" : L"&") + query;
	}
}

std::wstring GetNextLink(std::wstring const& link) {
	// <https://api.github.com/...&page=2>; rel="next", <...>; rel="last"
	size_t start = 0;
	while (start < link.size()) {
		auto open = link.find(L'<', start);
		auto close = link.find(L'>', open);
		if (open == std::wstring::npos || close == std::wstring::npos)
			break;
		auto end = link.find(L',', close);
		auto params = link.substr(close + 1, end == std::wstring::npos ? std::wstring::npos : end - close - 1);
		if (params.find(L"rel=\"next\"") != std::wstring::npos)
			return link.substr(open + 1, close - open - 1);
		if (end == std::wstring::npos)
			break;
		start = end + 1;
	}
	return {};
}

namespace {
	PCWSTR const SsoPrefix = L"Authorize it here:\n";
}

std::wstring GetSsoUrl(std::wstring const& header) {
	auto pos = header.find(L"url=");
	if (pos == std::wstring::npos)
		return {};
	auto url = header.substr(pos + 4);
	if (auto end = url.find_first_of(L"; \t\r\n"); end != std::wstring::npos)
		url.resize(end);
	return url.starts_with(L"https://") ? url : std::wstring();
}

std::wstring FindSsoUrl(std::wstring const& error) {
	auto pos = error.find(SsoPrefix);
	if (pos == std::wstring::npos)
		return {};
	auto url = error.substr(pos + wcslen(SsoPrefix));
	if (auto end = url.find_first_of(L" \t\r\n"); end != std::wstring::npos)
		url.resize(end);
	return url.starts_with(L"https://") ? url : std::wstring();
}

void ShowGitHubError(HWND hWnd, std::wstring const& error) {
	auto url = FindSsoUrl(error);
	if (url.empty()) {
		AtlMessageBox(hWnd, error.c_str(), IDS_TITLE, MB_ICONERROR);
		return;
	}
	if (AtlMessageBox(hWnd, (error + L"\n\nOpen the page in the browser?").c_str(), IDS_TITLE, MB_ICONWARNING | MB_YESNO) == IDYES)
		::ShellExecuteW(hWnd, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

GitHubClient::RateLimit GitHubClient::GetRateLimit() {
	std::lock_guard lock(s_RateLock);
	return s_Rate;
}

GitHubClient::GitHubClient(std::wstring host, std::wstring apiUrl) : m_Host(std::move(host)), m_ApiUrl(std::move(apiUrl)) {
}

GitHubToken GitHubClient::GetToken() const {
	std::lock_guard lock(m_TokenLock);
	if (!m_HaveToken) {
		m_Token = TokenStore::Get(m_Host);
		m_HaveToken = true;
	}
	return m_Token;
}

void GitHubClient::ForgetToken() const {
	std::lock_guard lock(m_TokenLock);
	m_HaveToken = false;
}

bool GitHubClient::Request(std::wstring const& url, PCWSTR accept, HttpResponse& response, std::stop_token const& stop, std::wstring& error,
	PCWSTR method, std::string_view body) const {
	std::vector<std::wstring> headers{
		std::wstring(L"Accept: ") + accept,
		L"X-GitHub-Api-Version: 2022-11-28",
	};
	if (auto token = GetToken(); !token.Token.empty())
		headers.push_back(L"Authorization: Bearer " + token.Token);
	if (!body.empty())
		headers.push_back(L"Content-Type: application/json; charset=utf-8");
	if (!m_Http.Send(method, url, headers, body, response, stop, error))
		return false;
	NoteRateLimit(response);
	return true;
}

std::wstring GitHubClient::Explain(HttpResponse const& response) const {
	std::wstring message;
	try {
		auto json = nlohmann::json::parse(response.Body);
		if (json.is_object() && json.contains("message") && json["message"].is_string())
			message = Strings::FromUtf8(json["message"].get<std::string>());
		// 422: what didn't validate ("pull_request_review_thread.line must be part of the diff")
		if (json.is_object() && json.contains("errors") && json["errors"].is_array()) {
			for (auto& e : json["errors"]) {
				std::wstring detail;
				if (e.is_string())
					detail = Strings::FromUtf8(e.get<std::string>());
				else if (e.is_object() && e.contains("message") && e["message"].is_string())
					detail = Strings::FromUtf8(e["message"].get<std::string>());
				else if (e.is_object() && e.contains("code") && e["code"].is_string())
					detail = Strings::FromUtf8(e.value("field", std::string()) + " " + e["code"].get<std::string>());
				if (!detail.empty())
					message += L"\n" + detail;
			}
		}
	}
	catch (...) {
	}
	auto current = GetToken();
	bool token = !current.Token.empty();
	auto origin = TokenStore::OriginName(current.Origin);
	// an organization with SAML single sign-on: the browser's session has signed in, the token isn't authorized for it
	if (response.GitHubSso.starts_with(L"required")) {
		ForgetToken();	// a renewed one is read on the next try
		auto text = std::format(L"The organization uses SAML single sign-on, and the token (from {}) isn't authorized for it.", origin);
		if (current.Origin == GitHubTokenOrigin::GitHubCli)
			// the CLI's OAuth token: one issued while signed in to the organization's SSO is authorized for it
			return text + L"\n\nSign in to the organization's SSO in the browser, then run:\n    gh auth refresh -h " + m_Host
				+ L"\nand try again (F5). Or save a token authorized for the organization in Options > GitHub.";
		if (auto url = GetSsoUrl(response.GitHubSso); !url.empty())
			return text + L"\n\n" + SsoPrefix + url + L"\n\nThen try again (F5).";
		return text + L"\n\nAuthorize it on GitHub: Settings > Developer settings > Personal access tokens > Configure SSO.";
	}
	switch (response.Status) {
		case 401:
			ForgetToken();
			return std::format(L"GitHub didn't accept the token (from {}): {}\n\nSet another in Options > GitHub.", origin, message);
		case 403:
		case 429:
			if (response.RateRemaining == L"0") {
				auto reset = (time_t)_wtoi64(response.RateReset.c_str());
				auto minutes = std::max<long long>(1, (reset - time(nullptr) + 59) / 60);
				return std::format(L"The GitHub API rate limit is used up; it resets in {} minute{}.{}", minutes, minutes == 1 ? L"" : L"s",
					token ? L"" : L"\n\nWith a token (Options > GitHub, or gh auth login) the limit is much higher.");
			}
			return L"GitHub refused the request: " + message;
		case 404:
			return token ? L"Not found on GitHub." + (message.empty() || message == L"Not Found" ? L"" : L" (" + message + L")")
				: L"Not found on GitHub. A private repository needs a token: Options > GitHub, or gh auth login.";
	}
	return std::format(L"GitHub answered {}: {}", response.Status, message);
}

bool GitHubClient::GetJson(std::wstring const& path, nlohmann::json& json, std::stop_token const& stop, std::wstring& error) const {
	HttpResponse response;
	auto url = path.starts_with(L"https://") || path.starts_with(L"http://") ? path : m_ApiUrl + path;
	if (!Request(url, L"application/vnd.github+json", response, stop, error))
		return false;
	if (response.Status != 200) {
		error = Explain(response);
		return false;
	}
	try {
		json = nlohmann::json::parse(response.Body);
	}
	catch (std::exception const& e) {
		error = L"GitHub's answer isn't valid JSON: " + Strings::FromUtf8(e.what());
		return false;
	}
	return true;
}

bool GitHubClient::PostJson(std::wstring const& path, nlohmann::json const& body, nlohmann::json& json, std::stop_token const& stop, std::wstring& error) const {
	HttpResponse response;
	if (!Request(m_ApiUrl + path, L"application/vnd.github+json", response, stop, error, L"POST", body.dump()))
		return false;
	if (response.Status != 201 && response.Status != 200) {
		error = Explain(response);
		return false;
	}
	try {
		json = nlohmann::json::parse(response.Body);
	}
	catch (std::exception const& e) {
		error = L"GitHub's answer isn't valid JSON: " + Strings::FromUtf8(e.what());
		return false;
	}
	return true;
}

bool GitHubClient::GetPaged(std::wstring const& path, char const* member, size_t maxItems, std::vector<nlohmann::json>& items,
	std::atomic<int>* progress, std::stop_token const& stop, std::wstring& error, nlohmann::json* firstPage) const {
	auto url = m_ApiUrl + PathWithQuery(path, L"per_page=100");
	bool first = true;
	while (!url.empty() && items.size() < maxItems) {
		if (stop.stop_requested())
			return false;
		HttpResponse response;
		if (!Request(url, L"application/vnd.github+json", response, stop, error))
			return false;
		if (response.Status != 200) {
			error = Explain(response);
			return false;
		}
		nlohmann::json json;
		try {
			json = nlohmann::json::parse(response.Body);
		}
		catch (std::exception const& e) {
			error = L"GitHub's answer isn't valid JSON: " + Strings::FromUtf8(e.what());
			return false;
		}
		auto& array = member ? json[member] : json;
		if (array.is_array()) {
			for (auto& item : array) {
				if (items.size() >= maxItems)
					break;
				items.push_back(std::move(item));
			}
		}
		if (progress)
			*progress = (int)items.size();
		if (first && firstPage)
			*firstPage = std::move(json);
		first = false;
		url = GetNextLink(response.Link);
	}
	return true;
}

bool GitHubClient::GetContents(std::wstring const& repo, std::wstring const& path, std::wstring const& ref, std::string& bytes,
	bool& found, std::stop_token const& stop, std::wstring& error) const {
	found = false;
	auto url = std::format(L"{}/repos/{}/contents/{}?ref={}", m_ApiUrl, repo, Strings::UrlEncode(path, "/"), Strings::UrlEncode(ref));
	HttpResponse response;
	if (!Request(url, L"application/vnd.github.raw+json", response, stop, error))
		return false;
	if (response.Status == 404) {
		// a path not at that commit; the repository itself being unreachable shows earlier, listing the files
		return true;
	}
	if (response.Status != 200) {
		error = Explain(response);
		return false;
	}
	found = true;
	bytes = std::move(response.Body);
	return true;
}
