#include "pch.h"
#include "GitHubUrl.h"
#include "StringHelpers.h"

namespace {
	std::vector<std::wstring> Split(std::wstring_view text, wchar_t separator) {
		std::vector<std::wstring> parts;
		size_t start = 0;
		while (start <= text.size()) {
			auto end = text.find(separator, start);
			if (end == std::wstring_view::npos)
				end = text.size();
			if (end > start)
				parts.emplace_back(text.substr(start, end - start));
			start = end + 1;
		}
		return parts;
	}

	bool IsNumber(std::wstring const& text) {
		return !text.empty() && text.size() <= 9 && std::all_of(text.begin(), text.end(), iswdigit);
	}

	bool IsName(std::wstring const& text) {
		// owner and repository names: letters, digits, '-', '_', '.'
		return !text.empty() && std::all_of(text.begin(), text.end(), [](wchar_t c) {
			return iswalnum(c) || c == L'-' || c == L'_' || c == L'.';
			});
	}

	std::wstring Trim(std::wstring_view text) {
		while (!text.empty() && (iswspace(text.front()) || text.front() == L'"' || text.front() == L'<'))
			text.remove_prefix(1);
		while (!text.empty() && (iswspace(text.back()) || text.back() == L'"' || text.back() == L'>'))
			text.remove_suffix(1);
		return std::wstring(text);
	}

	// base...head or base..head
	bool SplitCompare(std::wstring const& spec, GitHubTarget& target) {
		auto dots = spec.find(L"...");
		size_t length = 3;
		if (dots == std::wstring::npos) {
			dots = spec.find(L"..");
			length = 2;
		}
		if (dots == std::wstring::npos || dots == 0 || dots + length >= spec.size())
			return false;
		target.Base = spec.substr(0, dots);
		target.Head = spec.substr(dots + length);
		target.ThreeDot = length == 3;
		target.Kind = GitHubKind::Compare;
		return true;
	}
}

std::wstring GitHubTarget::ToString() const {
	auto repo = GetRepo();
	if (Host != L"github.com")
		repo = Host + L"/" + repo;
	switch (Kind) {
		case GitHubKind::PullRequest: return std::format(L"{}#{}", repo, Number);
		case GitHubKind::Commit: return std::format(L"{}@{}", repo, Sha.substr(0, 12));
		case GitHubKind::Compare: return std::format(L"{} {}{}{}", repo, Base, ThreeDot ? L"..." : L"..", Head);
	}
	return repo;
}

std::wstring GitHubTarget::ToUrl() const {
	auto root = std::format(L"https://{}/{}", Host, GetRepo());
	switch (Kind) {
		case GitHubKind::PullRequest: return std::format(L"{}/pull/{}", root, Number);
		case GitHubKind::Commit: return std::format(L"{}/commit/{}", root, Strings::UrlEncode(Sha, "/"));
		case GitHubKind::Compare:
			return std::format(L"{}/compare/{}{}{}", root, Strings::UrlEncode(Base, "/"), ThreeDot ? L"..." : L"..", Strings::UrlEncode(Head, "/"));
	}
	return root;
}

std::optional<GitHubTarget> GitHubUrl::Parse(std::wstring_view input) {
	auto text = Trim(input);
	if (text.empty())
		return {};

	GitHubTarget target;
	target.Host = L"github.com";

	// the short forms: owner/repo#123, owner/repo@sha
	if (text.find(L"://") == std::wstring::npos) {
		if (auto hash = text.find(L'#'); hash != std::wstring::npos) {
			auto parts = Split(text.substr(0, hash), L'/');
			auto number = text.substr(hash + 1);
			if (parts.size() == 2 && IsName(parts[0]) && IsName(parts[1]) && IsNumber(number)) {
				target.Owner = parts[0];
				target.Repo = parts[1];
				target.Number = std::stoi(number);
				return target;
			}
			return {};
		}
		if (auto at = text.find(L'@'); at != std::wstring::npos) {
			auto parts = Split(text.substr(0, at), L'/');
			auto sha = text.substr(at + 1);
			if (parts.size() == 2 && IsName(parts[0]) && IsName(parts[1]) && !sha.empty()) {
				target.Owner = parts[0];
				target.Repo = parts[1];
				target.Kind = GitHubKind::Commit;
				target.Sha = sha;
				return target;
			}
			return {};
		}
	}

	// a URL, maybe without the scheme; or owner/repo/pull/123 (github.com)
	std::wstring_view rest = text;
	if (auto scheme = rest.find(L"://"); scheme != std::wstring_view::npos) {
		auto name = rest.substr(0, scheme);
		if (_wcsicmp(std::wstring(name).c_str(), L"https") != 0 && _wcsicmp(std::wstring(name).c_str(), L"http") != 0)
			return {};
		rest.remove_prefix(scheme + 3);
	}
	// the query and fragment don't matter (#diff-..., ?w=1)
	if (auto end = rest.find_first_of(L"?#"); end != std::wstring_view::npos)
		rest = rest.substr(0, end);

	auto parts = Split(rest, L'/');
	if (parts.empty())
		return {};
	// the first part is a host if it has a dot (owner names can't)
	if (parts[0].find(L'.') != std::wstring::npos) {
		target.Host = parts[0];
		std::transform(target.Host.begin(), target.Host.end(), target.Host.begin(), towlower);
		if (target.Host == L"www.github.com")
			target.Host = L"github.com";
		parts.erase(parts.begin());
	}
	if (parts.size() < 4 || !IsName(parts[0]) || !IsName(parts[1]))
		return {};
	target.Owner = parts[0];
	target.Repo = parts[1];
	if (target.Repo.ends_with(L".git"))
		target.Repo.resize(target.Repo.size() - 4);

	auto& kind = parts[2];
	if (kind == L"pull" && IsNumber(parts[3])) {
		// a commit of the pull request: that commit
		if (parts.size() >= 6 && parts[4] == L"commits") {
			target.Kind = GitHubKind::Commit;
			target.Sha = parts[5];
			return target;
		}
		target.Number = std::stoi(parts[3]);
		return target;
	}
	if (kind == L"commit") {
		target.Kind = GitHubKind::Commit;
		target.Sha = parts[3];
		return target;
	}
	if (kind == L"compare") {
		// the refs can have '/' (feature/x): all the rest
		std::wstring spec;
		for (size_t i = 3; i < parts.size(); i++) {
			if (!spec.empty())
				spec += L'/';
			spec += parts[i];
		}
		if (SplitCompare(Strings::UrlDecode(spec), target))
			return target;
	}
	return {};
}

std::wstring GitHubUrl::GetApiUrl(std::wstring const& host, std::wstring const& gitHubApiUrl) {
	std::wstring url;
	if (host == L"github.com")
		url = gitHubApiUrl.empty() ? L"https://api.github.com" : gitHubApiUrl;
	else
		url = L"https://" + host + L"/api/v3";
	while (!url.empty() && url.back() == L'/')
		url.pop_back();
	return url;
}
