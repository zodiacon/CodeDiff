#pragma once

// What a GitHub link (or a short form) points at: a pull request, a commit, or a comparison of two refs.
//
//   https://github.com/owner/repo/pull/123[/files|/commits|...]
//   https://github.com/owner/repo/pull/123/commits/<sha>     (a commit of the pull request: that commit)
//   https://github.com/owner/repo/commit/<sha>
//   https://github.com/owner/repo/compare/<base>...<head>    (also <base>..<head>; refs may have '/')
//   owner/repo#123   owner/repo@<sha>   owner/repo/pull/123 (github.com)
//
// Another host (GitHub Enterprise Server) is kept as is; its API is at https://<host>/api/v3.

enum class GitHubKind {
	PullRequest,
	Commit,
	Compare,
};

struct GitHubTarget {
	std::wstring Host;		// github.com, or an Enterprise server's
	std::wstring Owner, Repo;
	GitHubKind Kind{ GitHubKind::PullRequest };
	int Number{ 0 };		// PullRequest
	std::wstring Sha;		// Commit (or a ref)
	std::wstring Base, Head;	// Compare
	bool ThreeDot{ true };	// Compare: from the merge base (...) or base itself (..)

	std::wstring GetRepo() const {
		return Owner + L"/" + Repo;
	}
	std::wstring ToString() const;	// the short form: owner/repo#123, owner/repo@sha, owner/repo base...head
	std::wstring ToUrl() const;		// the page's link (Parse gives this target back)
};

namespace GitHubUrl {
	std::optional<GitHubTarget> Parse(std::wstring_view text);
	// the REST API's root for a host: the setting for github.com (a proxy can stand in), else https://<host>/api/v3
	std::wstring GetApiUrl(std::wstring const& host, std::wstring const& gitHubApiUrl);
}
