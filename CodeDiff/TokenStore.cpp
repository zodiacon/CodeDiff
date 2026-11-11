#include "pch.h"
#include "TokenStore.h"
#include "TextDecoder.h"
#include <wincred.h>

#pragma comment(lib, "advapi32")

namespace {
	std::wstring TargetName(std::wstring const& host) {
		return L"CodeDiff:" + host;
	}

	std::wstring Trim(std::wstring text) {
		while (!text.empty() && iswspace(text.back()))
			text.pop_back();
		while (!text.empty() && iswspace(text.front()))
			text.erase(text.begin());
		return text;
	}

	std::wstring ReadSaved(std::wstring const& host) {
		PCREDENTIALW credential = nullptr;
		if (!::CredReadW(TargetName(host).c_str(), CRED_TYPE_GENERIC, 0, &credential))
			return {};
		std::wstring token;
		auto blob = credential->CredentialBlob;
		auto size = credential->CredentialBlobSize;
		// as cmdkey writes it (UTF-16); a token is ASCII, so UTF-8 shows as odd-sized or without NULs
		if (size % 2 == 0 && size >= 2 && blob[1] == 0)
			token.assign(reinterpret_cast<PCWSTR>(blob), size / 2);
		else
			token.assign(blob, blob + size);
		::SecureZeroMemory(blob, size);
		::CredFree(credential);
		return Trim(std::move(token));
	}

	// gh auth token --hostname <host>: its stdout, without a console window; empty if gh isn't there or not logged in
	std::wstring RunGitHubCli(std::wstring const& host) {
		SECURITY_ATTRIBUTES sa{ sizeof(sa), nullptr, TRUE };
		wil::unique_handle read, write;
		if (!::CreatePipe(read.addressof(), write.addressof(), &sa, 0))
			return {};
		::SetHandleInformation(read.get(), HANDLE_FLAG_INHERIT, 0);

		STARTUPINFOW si{ sizeof(si) };
		si.dwFlags = STARTF_USESTDHANDLES;
		si.hStdOutput = write.get();
		si.hStdError = nullptr;
		si.hStdInput = nullptr;
		auto commandLine = std::format(L"gh auth token --hostname \"{}\"", host);
		PROCESS_INFORMATION pi{};
		if (!::CreateProcessW(nullptr, commandLine.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi))
			return {};
		wil::unique_handle process(pi.hProcess), thread(pi.hThread);
		write.reset();	// only gh holds the write end now: the pipe ends when it exits

		std::string output;
		char buffer[512];
		DWORD bytes;
		while (output.size() < 4096 && ::ReadFile(read.get(), buffer, sizeof(buffer), &bytes, nullptr) && bytes)
			output.append(buffer, bytes);
		if (::WaitForSingleObject(process.get(), 10000) != WAIT_OBJECT_0) {
			::TerminateProcess(process.get(), 1);
			return {};
		}
		DWORD code = 1;
		::GetExitCodeProcess(process.get(), &code);
		if (code != 0)
			return {};
		std::wstring token(output.begin(), output.end());
		::SecureZeroMemory(output.data(), output.size());
		return Trim(std::move(token));
	}
}

GitHubToken TokenStore::Get(std::wstring const& host) {
	if (auto token = ReadSaved(host); !token.empty())
		return { std::move(token), GitHubTokenOrigin::CredentialManager };
	if (auto token = RunGitHubCli(host); !token.empty())
		return { std::move(token), GitHubTokenOrigin::GitHubCli };
	return {};
}

bool TokenStore::Save(std::wstring const& host, std::wstring const& token, std::wstring& error) {
	auto target = TargetName(host);
	CREDENTIALW credential{};
	credential.Type = CRED_TYPE_GENERIC;
	credential.TargetName = target.data();
	credential.UserName = const_cast<PWSTR>(L"token");
	credential.CredentialBlob = reinterpret_cast<LPBYTE>(const_cast<PWSTR>(token.data()));
	credential.CredentialBlobSize = (DWORD)(token.size() * sizeof(WCHAR));
	credential.Persist = CRED_PERSIST_LOCAL_MACHINE;
	credential.Comment = const_cast<PWSTR>(L"CodeDiff: GitHub API token");
	if (!::CredWriteW(&credential, 0)) {
		error = TextDecoder::ErrorMessage(::GetLastError());
		return false;
	}
	return true;
}

bool TokenStore::Remove(std::wstring const& host) {
	return ::CredDeleteW(TargetName(host).c_str(), CRED_TYPE_GENERIC, 0) || ::GetLastError() == ERROR_NOT_FOUND;
}

bool TokenStore::HasSaved(std::wstring const& host) {
	auto token = ReadSaved(host);
	bool has = !token.empty();
	::SecureZeroMemory(token.data(), token.size() * sizeof(WCHAR));
	return has;
}

PCWSTR TokenStore::OriginName(GitHubTokenOrigin origin) {
	switch (origin) {
		case GitHubTokenOrigin::CredentialManager: return L"Credential Manager";
		case GitHubTokenOrigin::GitHubCli: return L"GitHub CLI (gh)";
	}
	return L"none";
}
