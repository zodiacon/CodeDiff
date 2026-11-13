#pragma once

#include "TextDecoder.h"
#include <atomic>
#include <stop_token>

// What a comparison is of: a pair of files, two folders, a GitHub pull request, commit or compare. A source lists the
// files that differ and reads a file's two sides; the view (CCompareView) shows the list and the diff.

enum class FileStatus {
	Modified,
	Added,		// only on the right (new) side
	Deleted,	// only on the left (old) side
	Renamed,	// OldPath to NewPath, maybe changed too
	Identical,	// the same bytes (hidden unless View > Show Identical Files)
};

// A review comment's thread (a pull request's): its comments, oldest first, after a line of a side.
struct ReviewComment {
	std::wstring Author, Date, Body;	// Body: Markdown
};

struct ReviewThread {
	bool Right{ true };		// the side whose line it's on
	int Line{ 0 };			// 1-based, in that side's text: the last of its lines
	int StartLine{ 0 };		// the first, for a comment on several lines; 0: just Line
	int64_t Id{ 0 };		// its first comment's (what a reply is to); 0: not posted yet
	std::vector<ReviewComment> Comments;	// empty: a new comment being written

	// the view's: what's being written (kept while the box scrolls away or another file is shown)
	UINT Key{ 0 };			// the view's id for it (its annotation's)
	bool Editing{ false };	// a new comment, or a reply, is being written
	bool Posting{ false };	// sent, no answer yet
	std::wstring Draft;
	bool Pending{ false };	// a new comment in the review being written, not sent yet
	std::wstring PendingBody;	// what it says (Draft while it's edited again)
};

// a review's verdict (POST /pulls/{n}/reviews' event)
enum class ReviewEvent {
	Comment,
	Approve,
	RequestChanges,
};

// a pending comment of a review, for SubmitReview
struct PendingComment;

// a review's comment as posted: where (to match it with its pending one) and what
struct PostedComment {
	std::wstring Path;
	bool Right{ true };
	int Line{ 0 };
	int64_t Id{ 0 };
	ReviewComment Comment;
};

// what to post: a new thread on lines of a side, or a reply to a thread
struct CommentRequest {
	bool Right{ true };
	int StartLine{ 0 }, Line{ 0 };	// 1-based; StartLine 0 or Line: one line
	int64_t ReplyTo{ 0 };			// a thread's Id: a reply (the lines don't matter)
	std::wstring Body;				// Markdown
};

// One file of a comparison. The paths are the source's: relative to the folders ('\') or the repository ('/'),
// full paths for a file pair. The side a file isn't on has no path.
struct FileEntry {
	std::wstring OldPath, NewPath;
	std::wstring OldRef, NewRef;			// where the source reads a side from (GitHub: owner/repo@sha); its own
	FileStatus Status{ FileStatus::Modified };
	int Additions{ -1 }, Deletions{ -1 };	// lines; -1: not known until the file is compared (or the source says)
	bool Binary{ false };					// a side was found to be binary
	std::vector<ReviewThread> Threads;		// review comments on its lines
	std::wstring Group;						// the tree's top-level item it's under (a patch's commit, when it has
											// several, which can change the same file); empty: none
	int OutdatedThreads{ 0 };				// on lines of an older commit: not shown

	std::wstring const& GetPath() const {
		return NewPath.empty() ? OldPath : NewPath;
	}
	bool HasSide(bool right) const {
		return !(right ? NewPath : OldPath).empty();
	}
	FileEntry Swapped() const;				// the other way around: added is deleted, + is -
	// the file tree's filter: either path has the text (ignoring case); an empty filter matches everything
	bool Matches(std::wstring_view filter) const;
};

// the posted comment (of a submitted review's) that is a pending thread's, or nullptr: by file and line, or, as GitHub
// lists a review's comments without their lines, by file and text (line breaks and trailing space aside)
PostedComment* FindPostedComment(std::vector<PostedComment>& posted, FileEntry const& file, ReviewThread const& thread);

// a pending comment of a review: its file and what it says where
struct PendingComment {
	FileEntry File;
	CommentRequest Request;
};

// what listing found
struct SourceListing {
	std::vector<FileEntry> Files;
	std::wstring Title, Description;	// learned while listing (a pull request's number and title); empty: the source's
	std::wstring Warning;				// told the user once (a pull request with more files than GitHub lists)
	std::wstring Overview;				// Markdown: a pull request's description and conversation, a commit's message
};

// A source doesn't change once made (Swapped makes another), so the worker thread's calls (Enumerate, LoadText) can
// run while the UI thread asks the others. Sources are made with std::make_shared.
class IDiffSource : public std::enable_shared_from_this<IDiffSource> {
public:
	virtual ~IDiffSource() = default;

	virtual std::wstring GetTitle() const = 0;			// the tab's
	virtual std::wstring GetDescription() const = 0;	// the status bar's: both sides in full
	virtual bool IsSingleFile() const = 0;				// one file: no list
	// a side's file as the diff's title shows it
	virtual std::wstring GetDisplayPath(FileEntry const& file, bool right) const = 0;
	// the path in a unified diff, after a/ or b/ (with '/')
	virtual std::wstring GetPatchPath(FileEntry const& file, bool right) const = 0;
	// the same comparison the other way around (by default, this one with the sides swapped)
	virtual std::shared_ptr<IDiffSource> Swapped() const;

	// On a worker thread. Enumerate: the files, with progress the number looked at so far (for the status bar);
	// LoadText: a side's text (empty for the side the file isn't on). False with the reason in error; stop asks to
	// give up (the result is then not used).
	virtual bool Enumerate(SourceListing& listing, std::atomic<int>& progress, std::stop_token stop, std::wstring& error) const = 0;
	virtual bool LoadText(FileEntry const& file, bool right, DecodedText& text, std::stop_token stop, std::wstring& error) const = 0;

	// a patch file's: the files are shown from their parts of the patch (LoadPatch, on a worker thread; a file's headers
	// and hunks, for DiffView's SetPatch), not from texts (LoadText isn't used)
	virtual bool IsPatch() const {
		return false;
	}
	virtual bool LoadPatch(FileEntry const& file, std::wstring& patch, std::wstring& error) const {
		error = L"Not a patch.";
		return false;
	}
	// the file on disk a side is, to save a merged text to (it may not be there yet: a file copied to the other folder);
	// empty: the side can't be saved (GitHub's, a commit's)
	virtual std::wstring GetLocalPath(FileEntry const& file, bool right) const {
		return {};
	}
	// a side's page on the web (the file at its commit on GitHub; the other side if the file isn't on this one); empty:
	// none
	virtual std::wstring GetWebUrl(FileEntry const& file, bool right) const {
		return {};
	}
	// review comments can be posted (a pull request's)
	virtual bool CanComment() const {
		return false;
	}
	// on a worker thread: posts it; the comment as posted, and the thread's Id (a new one's)
	virtual bool PostComment(FileEntry const& file, CommentRequest const& request, ReviewComment& posted, int64_t& threadId,
		std::stop_token stop, std::wstring& error) const {
		error = L"Comments can't be posted here.";
		return false;
	}
	// on a worker thread: a review with its comments (new threads; replies are posted on their own) and verdict;
	// the comments as posted
	virtual bool SubmitReview(std::vector<PendingComment> const& comments, ReviewEvent event, std::wstring const& body,
		std::vector<PostedComment>& posted, std::stop_token stop, std::wstring& error) const {
		error = L"Reviews can't be submitted here.";
		return false;
	}
};

// Another source with its sides swapped: its files turned around (FileEntry::Swapped), its sides asked for the other way.
class SwappedSource : public IDiffSource {
public:
	explicit SwappedSource(std::shared_ptr<IDiffSource const> inner) : m_Inner(std::move(inner)) {
	}

	std::wstring GetTitle() const override;
	std::wstring GetDescription() const override;
	bool IsSingleFile() const override {
		return m_Inner->IsSingleFile();
	}
	std::wstring GetDisplayPath(FileEntry const& file, bool right) const override {
		return m_Inner->GetDisplayPath(file.Swapped(), !right);
	}
	std::wstring GetPatchPath(FileEntry const& file, bool right) const override {
		return m_Inner->GetPatchPath(file.Swapped(), !right);
	}
	std::shared_ptr<IDiffSource> Swapped() const override {
		return std::const_pointer_cast<IDiffSource>(m_Inner);
	}
	bool Enumerate(SourceListing& listing, std::atomic<int>& progress, std::stop_token stop, std::wstring& error) const override;
	bool LoadText(FileEntry const& file, bool right, DecodedText& text, std::stop_token stop, std::wstring& error) const override {
		return m_Inner->LoadText(file.Swapped(), !right, text, stop, error);
	}
	std::wstring GetLocalPath(FileEntry const& file, bool right) const override {
		return m_Inner->GetLocalPath(file.Swapped(), !right);
	}
	bool IsPatch() const override {
		return m_Inner->IsPatch();
	}
	// the inner patch turned around
	bool LoadPatch(FileEntry const& file, std::wstring& patch, std::wstring& error) const override;
	std::wstring GetWebUrl(FileEntry const& file, bool right) const override {
		return m_Inner->GetWebUrl(file.Swapped(), !right);
	}
	bool CanComment() const override {
		return m_Inner->CanComment();
	}
	bool PostComment(FileEntry const& file, CommentRequest const& request, ReviewComment& posted, int64_t& threadId,
		std::stop_token stop, std::wstring& error) const override {
		auto turned = request;
		turned.Right = !request.Right;
		return m_Inner->PostComment(file.Swapped(), turned, posted, threadId, stop, error);
	}
	bool SubmitReview(std::vector<PendingComment> const& comments, ReviewEvent event, std::wstring const& body,
		std::vector<PostedComment>& posted, std::stop_token stop, std::wstring& error) const override {
		auto turned = comments;
		for (auto& c : turned) {
			c.File = c.File.Swapped();
			c.Request.Right = !c.Request.Right;
		}
		if (!m_Inner->SubmitReview(turned, event, body, posted, stop, error))
			return false;
		for (auto& p : posted)
			p.Right = !p.Right;
		return true;
	}

private:
	std::shared_ptr<IDiffSource const> m_Inner;
};
