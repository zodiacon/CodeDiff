#pragma once

// The GitHub token for a host: CodeDiff's own in the Windows Credential Manager (a generic credential named
// CodeDiff:<host>, so `cmdkey /generic:CodeDiff:github.com /user:token /pass:<token>` sets it too), else the GitHub
// CLI's (`gh auth token --hostname <host>`). Without one, public repositories still work, at a lower rate limit.

enum class GitHubTokenOrigin {
	None,
	CredentialManager,
	GitHubCli,
};

struct GitHubToken {
	std::wstring Token;
	GitHubTokenOrigin Origin{ GitHubTokenOrigin::None };
};

namespace TokenStore {
	// may run gh (up to a few seconds): on a worker thread, or behind a wait cursor
	GitHubToken Get(std::wstring const& host);
	bool Save(std::wstring const& host, std::wstring const& token, std::wstring& error);
	bool Remove(std::wstring const& host);
	bool HasSaved(std::wstring const& host);
	PCWSTR OriginName(GitHubTokenOrigin origin);
}
