#include "pch.h"
#include "GitHubClient.h"
#include "StringHelpers.h"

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

GitHubClient::RateLimit GitHubClient::GetRateLimit() {
	std::lock_guard lock(s_RateLock);
	return s_Rate;
}

GitHubClient::GitHubClient(std::wstring host, std::wstring apiUrl) : m_Host(std::move(host)), m_ApiUrl(std::move(apiUrl)) {
}

std::wstring const& GitHubClient::GetToken() const {
	std::call_once(m_TokenOnce, [this] { m_Token = TokenStore::Get(m_Host); });
	return m_Token.Token;
}

bool GitHubClient::Request(std::wstring const& url, PCWSTR accept, HttpResponse& response, std::stop_token const& stop, std::wstring& error,
	PCWSTR method, std::string_view body) const {
	std::vector<std::wstring> headers{
		std::wstring(L"Accept: ") + accept,
		L"X-GitHub-Api-Version: 2022-11-28",
	};
	if (auto& token = GetToken(); !token.empty())
		headers.push_back(L"Authorization: Bearer " + token);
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
	bool token = !m_Token.Token.empty();
	switch (response.Status) {
		case 401:
			return std::format(L"GitHub didn't accept the token (from {}): {}\n\nSet another in Options > GitHub.",
				TokenStore::OriginName(m_Token.Origin), message);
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
