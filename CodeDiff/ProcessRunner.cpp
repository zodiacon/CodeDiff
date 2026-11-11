#include "pch.h"
#include "ProcessRunner.h"
#include "TextDecoder.h"
#include <thread>

namespace {
	void ReadAll(HANDLE pipe, std::string& text) {
		char buffer[1 << 16];
		DWORD bytes;
		while (::ReadFile(pipe, buffer, sizeof(buffer), &bytes, nullptr) && bytes)
			text.append(buffer, bytes);
	}
}

std::wstring ProcessRunner::Quote(std::wstring const& argument) {
	if (!argument.empty() && argument.find_first_of(L" \t\"") == std::wstring::npos)
		return argument;
	// backslashes before a quote (or the closing one) are doubled, the quote escaped
	std::wstring quoted = L"\"";
	size_t backslashes = 0;
	for (auto c : argument) {
		if (c == L'\\') {
			backslashes++;
			continue;
		}
		if (c == L'"')
			quoted.append(backslashes * 2 + 1, L'\\');
		else
			quoted.append(backslashes, L'\\');
		backslashes = 0;
		quoted += c;
	}
	quoted.append(backslashes * 2, L'\\');
	return quoted + L"\"";
}

bool ProcessRunner::Run(std::wstring commandLine, std::wstring const& directory, ProcessResult& result, std::stop_token const& stop,
	std::wstring& error, DWORD timeoutMs) {
	result = {};
	SECURITY_ATTRIBUTES sa{ sizeof(sa), nullptr, TRUE };
	wil::unique_handle outRead, outWrite, errRead, errWrite;
	if (!::CreatePipe(outRead.addressof(), outWrite.addressof(), &sa, 0) || !::CreatePipe(errRead.addressof(), errWrite.addressof(), &sa, 0)) {
		error = TextDecoder::ErrorMessage(::GetLastError());
		return false;
	}
	::SetHandleInformation(outRead.get(), HANDLE_FLAG_INHERIT, 0);
	::SetHandleInformation(errRead.get(), HANDLE_FLAG_INHERIT, 0);

	STARTUPINFOW si{ sizeof(si) };
	si.dwFlags = STARTF_USESTDHANDLES;
	si.hStdOutput = outWrite.get();
	si.hStdError = errWrite.get();
	si.hStdInput = nullptr;
	PROCESS_INFORMATION pi{};
	if (!::CreateProcessW(nullptr, commandLine.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr,
		directory.empty() ? nullptr : directory.c_str(), &si, &pi)) {
		error = TextDecoder::ErrorMessage(::GetLastError());
		return false;
	}
	wil::unique_handle process(pi.hProcess), thread(pi.hThread);
	// only the child has the write ends now: the pipes end when it exits
	outWrite.reset();
	errWrite.reset();

	// both pipes at once, so neither fills up while the other is read
	std::jthread errors([&] { ReadAll(errRead.get(), result.Errors); });
	std::stop_callback cancel(stop, [&] { ::TerminateProcess(process.get(), 1); });
	std::jthread timeout([&](std::stop_token done) {
		auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
		while (!done.stop_requested() && std::chrono::steady_clock::now() < deadline)
			std::this_thread::sleep_for(std::chrono::milliseconds(50));
		if (!done.stop_requested())
			::TerminateProcess(process.get(), 2);
		});
	ReadAll(outRead.get(), result.Output);
	errors.join();
	::WaitForSingleObject(process.get(), INFINITE);
	timeout.request_stop();
	timeout.join();
	::GetExitCodeProcess(process.get(), &result.ExitCode);
	if (stop.stop_requested()) {
		error = L"Canceled.";
		return false;
	}
	return true;
}
