#pragma once

#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <stop_token>
#include <thread>

// One thread running the jobs posted to it, in order. Cancel asks the running job to stop (its stop token) and drops the
// queued ones: a view cancels before asking for what it wants now (another file, the list again). The jobs post their
// results to a window; the destructor waits for the running job, so the window can then drop the results still queued.
class BackgroundWorker {
public:
	using Job = std::function<void(std::stop_token)>;

	BackgroundWorker();
	~BackgroundWorker();
	BackgroundWorker(BackgroundWorker const&) = delete;
	BackgroundWorker& operator=(BackgroundWorker const&) = delete;

	void Post(Job job);
	void Cancel();

private:
	void Run(std::stop_token stop);

	std::mutex m_Lock;
	std::condition_variable_any m_Ready;
	std::deque<Job> m_Jobs;
	std::stop_source m_JobStop;	// the running job's, replaced on Cancel
	std::jthread m_Thread;		// last: started once the rest is there
};
