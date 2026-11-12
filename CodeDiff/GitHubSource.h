#pragma once

#include "DiffSource.h"
#include "GitHubUrl.h"
#include <nlohmann/json.hpp>

class GitHubClient;

// A pull request, a commit or a comparison on GitHub. Listing asks the API for the files (a pull request's against the
// merge base with its base branch, as GitHub shows them; a commit's against its first parent; a compare's from the merge
// base for base...head, from base itself for base..head). A side's text is the file at its commit, from the contents
// API (from the head repository for a pull request from a fork), kept in a cache by commit and path: a commit doesn't
// change, so reloading lists again but reads only new commits.
class GitHubSource : public IDiffSource {
public:
	// apiUrl: the setting for github.com (GitHubUrl::GetApiUrl)
	GitHubSource(GitHubTarget target, std::wstring const& apiUrl);

	std::wstring GetTitle() const override;
	std::wstring GetDescription() const override;
	bool IsSingleFile() const override {
		return false;
	}
	std::wstring GetDisplayPath(FileEntry const& file, bool right) const override;
	std::wstring GetPatchPath(FileEntry const& file, bool right) const override;
	bool Enumerate(SourceListing& listing, std::atomic<int>& progress, std::stop_token stop, std::wstring& error) const override;
	bool LoadText(FileEntry const& file, bool right, DecodedText& text, std::stop_token stop, std::wstring& error) const override;
	// https://<host>/<repo>/blob/<sha>/<path>: the file at the side's commit
	std::wstring GetWebUrl(FileEntry const& file, bool right) const override;
	bool CanComment() const override {
		return m_Target.Kind == GitHubKind::PullRequest;
	}
	// POST /pulls/{n}/comments (on the head commit's lines, or the merge base's for LEFT), or .../{id}/replies
	bool PostComment(FileEntry const& file, CommentRequest const& request, ReviewComment& posted, int64_t& threadId,
		std::stop_token stop, std::wstring& error) const override;
	// POST /pulls/{n}/reviews with the comments, then its comments as posted (GET .../reviews/{id}/comments)
	bool SubmitReview(std::vector<PendingComment> const& comments, ReviewEvent event, std::wstring const& body,
		std::vector<PostedComment>& posted, std::stop_token stop, std::wstring& error) const override;

	GitHubTarget const& GetTarget() const {
		return m_Target;
	}

	// a file of a pull request's, commit's or compare's "files" (its status, paths and counts), both sides' refs set
	static FileEntry ToFileEntry(nlohmann::json const& item, std::wstring const& oldRef, std::wstring const& newRef);
	// the review comments (GET /pulls/{n}/comments) as threads on the files' lines
	static void AttachReviewComments(std::vector<FileEntry>& files, std::vector<nlohmann::json> const& comments);

private:
	struct Cache;

	bool ListPullRequest(SourceListing& listing, std::atomic<int>& progress, std::stop_token const& stop, std::wstring& error) const;
	bool ListCommit(SourceListing& listing, std::atomic<int>& progress, std::stop_token const& stop, std::wstring& error) const;
	bool ListCompare(SourceListing& listing, std::atomic<int>& progress, std::stop_token const& stop, std::wstring& error) const;
	std::wstring MakePullRequestOverview(nlohmann::json const& pr, std::vector<nlohmann::json> const& conversation,
		std::vector<nlohmann::json> const& reviews, size_t reviewComments) const;

	GitHubTarget m_Target;
	std::shared_ptr<GitHubClient> m_Client;
	std::shared_ptr<Cache> m_Cache;
};
