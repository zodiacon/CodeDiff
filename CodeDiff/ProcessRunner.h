#pragma once

#include <stop_token>

// Runs a console program without a window and collects what it writes (stdout and stderr, as bytes), on a worker
// thread. A stop ends it (TerminateProcess), as does the timeout.
struct ProcessResult {
	DWORD ExitCode{ 0 };
	std::string Output, Errors;
};

namespace ProcessRunner {
	// false (and why in error) if it couldn't be started, was stopped or ran too long; any exit code is a result
	bool Run(std::wstring commandLine, std::wstring const& directory, ProcessResult& result, std::stop_token const& stop,
		std::wstring& error, DWORD timeoutMs = 60000);
	// an argument for a command line, quoted as CommandLineToArgvW reads it back
	std::wstring Quote(std::wstring const& argument);
}
