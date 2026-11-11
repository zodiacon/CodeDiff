#include "pch.h"
#include "BackgroundWorker.h"

BackgroundWorker::BackgroundWorker() : m_Thread([this](std::stop_token stop) { Run(stop); }) {
}

BackgroundWorker::~BackgroundWorker() {
	Cancel();
	m_Thread.request_stop();
	m_Thread.join();
}

void BackgroundWorker::Post(Job job) {
	{
		std::lock_guard lock(m_Lock);
		m_Jobs.push_back(std::move(job));
	}
	m_Ready.notify_one();
}

void BackgroundWorker::Cancel() {
	std::lock_guard lock(m_Lock);
	m_Jobs.clear();
	m_JobStop.request_stop();
	m_JobStop = std::stop_source();
}

void BackgroundWorker::Run(std::stop_token stop) {
	for (;;) {
		Job job;
		std::stop_token jobStop;
		{
			std::unique_lock lock(m_Lock);
			if (!m_Ready.wait(lock, stop, [this] { return !m_Jobs.empty(); }))
				return;
			job = std::move(m_Jobs.front());
			m_Jobs.pop_front();
			jobStop = m_JobStop.get_token();
		}
		job(jobStop);
	}
}
