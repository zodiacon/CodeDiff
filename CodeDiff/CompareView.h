#pragma once

#include "DiffSource.h"
#include "BackgroundWorker.h"
#include "SyntaxHighlighter.h"
#include "ThreadWindow.h"
#include "FilePane.h"
#include "FindResultsPane.h"
#include "FileIcon.h"
#include <TreeListView.h>
#include <CustomSplitterWindow.h>
#include <MarkdownView.h>
#include <map>

// A tab: one comparison (an IDiffSource). The files that differ in a tree on the left, by folder (hidden for a single
// file), the selected one's diff on the right. Listing the files and reading a file's sides run on the tab's worker
// thread, the results posted back; a newer request makes older results moot (m_Request). The frame's commands act on
// the active view, and the status bar shows what it says (GetStatusTexts).
class CCompareView :
	public CWindowImpl<CCompareView>,
	public CThreadWindow::IOwner,
	public CFindResultsPane::IOwner {
public:
	DECLARE_WND_CLASS_EX(L"CodeDiff_CompareView", 0, -1)

	enum { StatusFile, StatusChange, StatusLines, StatusEncoding, StatusDescription, StatusCount };

	// lists the files and shows the first that differs (or the one with keepPath, as Reload keeps it)
	void Open(std::shared_ptr<IDiffSource> source, std::wstring const& keepPath = L"");
	void Reload();
	bool Swap();	// false if the source can't be turned around
	// the options in AppSettings (layout, ignoring whitespace or case, context, line numbers, tab size, identical files)
	void ApplySettings();
	bool NextFile(bool forward);	// in the tree's order; false if there's none that way
	bool CanNextFile(bool forward) const;
	// the file shown's review threads, by line: scrolls to the next one
	bool NextThread(bool forward);
	bool HasThreads() const;
	bool CanComment() const;	// on the file shown (a pull request's)
	// the review being written: its comments, in every file
	int GetPendingCount() const;
	bool CanReview() const;		// a pull request's, listed
	void SubmitReview();		// asks for the verdict and a summary, and submits it
	// unsaved merges or pending comments would be lost (a reload, closing the tab): asks (saving the merges, or not);
	// false: canceled, keep them
	bool ConfirmDiscard();
	bool HasUnsavedWork() const;

	// merging (copying a change's lines to the other side) and saving the merged side back to its file
	bool IsModified() const;			// a side of the file shown was merged into, not saved
	bool CanMerge(bool toRight) const;	// the caret's change, toward a side that can be saved
	bool Merge(bool toRight);
	bool CanUndo() const;
	bool Undo();
	bool Save();						// the modified sides; false if one wasn't saved (canceled or failed)

	// a patch of every changed file (not just the one shown): their sides read on a worker, diffed exactly (no
	// ignoring), then saved to the path, or copied (path empty)
	// finding (DFVFF_* flags; the overview's are MarkdownView's, the same values): the next match in the diff or the
	// overview shown, and every match shaded (highlight) or none (text empty)
	bool Find(std::wstring const& text, UINT flags);
	void Highlight(std::wstring const& text, UINT flags);
	std::wstring GetFindText() const;	// the selection, if it's on one line: what to look for

	// Find in Files: the files the tree shows, read on a worker (GitHub's texts kept for the next search), the lines
	// with matches in the results pane under the diff as each file is done; a new search or a new listing stops it
	bool CanFindInFiles() const;
	void FindInFiles(FindOptions const& options);
	bool HasFindResults() const;		// the pane is shown, with a result
	bool NextFindResult(bool forward);	// the next (previous) row: shown and selected; going round

	// the file tree's filter box (Ctrl+E); false for a single file (no tree)
	bool FocusFilter();

	bool CanMakeWholePatch() const;
	void MakeWholePatch(std::wstring const& savePath);
	std::wstring GetWholePatchName() const;

	CDiffViewCtrl& Diff() {
		return m_Diff;
	}
	IDiffSource const* GetSource() const {
		return m_Source.get();
	}
	bool HasFile() const;				// a file's texts are shown
	FileEntry const* GetCurrentFile() const;	// shown or being read
	std::wstring GetTitle() const;		// the tab's
	void GetStatusTexts(std::wstring (&texts)[StatusCount]) const;
	std::wstring GetPatchName() const;	// a file name for the unified diff
	ATL::CString GetUnifiedDiff() const;	// the file shown

	BEGIN_MSG_MAP(CCompareView)
		MESSAGE_HANDLER(WM_CREATE, OnCreate)
		MESSAGE_HANDLER(WM_DESTROY, OnDestroy)
		MESSAGE_HANDLER(WM_SIZE, OnSize)
		MESSAGE_HANDLER(WM_SETFOCUS, OnSetFocus)
		MESSAGE_HANDLER(WM_SHOWWINDOW, OnShowWindow)
		MESSAGE_HANDLER(WM_ERASEBKGND, OnEraseBkgnd)
		MESSAGE_HANDLER(WM_ENUMDONE, OnEnumDone)
		MESSAGE_HANDLER(WM_LOADDONE, OnLoadDone)
		MESSAGE_HANDLER(WM_POSTDONE, OnPostDone)
		MESSAGE_HANDLER(WM_THREADCANCEL, OnThreadCancelled)
		MESSAGE_HANDLER(WM_SHOWTHREAD, OnShowThread)
		MESSAGE_HANDLER(WM_REVIEWDONE, OnReviewDone)
		MESSAGE_HANDLER(WM_PATCHDONE, OnPatchDone)
		MESSAGE_HANDLER(WM_FINDFILE, OnFindFile)
		MESSAGE_HANDLER(WM_FINDDONE, OnFindDone)
		MESSAGE_HANDLER(WTLHelper::ThemeChangedMessage, OnThemeChanged)
		MESSAGE_HANDLER(WM_CONTEXTMENU, OnContextMenu)
		MESSAGE_HANDLER(WM_DPICHANGED_AFTERPARENT, OnDpiChanged)
		COMMAND_HANDLER(CFilePane::IdFilter, EN_CHANGE, OnFilterChange)
		NOTIFY_CODE_HANDLER(DFVN_CONTEXTMENU, OnDiffContextMenu)
		NOTIFY_CODE_HANDLER(DFVN_DIFFDONE, OnDiffDone)
		NOTIFY_CODE_HANDLER(DFVN_TEXTCHANGED, OnTextChanged)
		NOTIFY_CODE_HANDLER(DFVN_GETLINESTYLE, OnGetLineStyle)
		NOTIFY_CODE_HANDLER(DFVN_ANNOTATIONSHOW, OnAnnotationShow)
		NOTIFY_CODE_HANDLER(DFVN_ANNOTATIONHIDE, OnAnnotationHide)
		NOTIFY_CODE_HANDLER(DFVN_GUTTERADD, OnGutterAdd)
		NOTIFY_CODE_HANDLER(DFVN_PATCHGAP, OnPatchGap)
		NOTIFY_CODE_HANDLER(MDVN_LINKCLICK, OnLinkClick)
		NOTIFY_CODE_HANDLER(NM_CUSTOMDRAW, OnCustomDraw)
		NOTIFY_CODE_HANDLER(TLVN_GETDISPINFO, OnTreeGetDispInfo)
		NOTIFY_CODE_HANDLER(TLVN_SELCHANGED, OnTreeSelChanged)
		NOTIFY_CODE_HANDLER(TLVN_ACTIVATE, OnTreeActivate)
		NOTIFY_CODE_HANDLER(TLVN_SORT, OnTreeSort)
	END_MSG_MAP()

private:
	static constexpr UINT WM_ENUMDONE = WM_APP + 1;	// lParam: EnumResult*, the view's to delete
	static constexpr UINT WM_LOADDONE = WM_APP + 2;	// lParam: LoadResult*
	static constexpr UINT WM_POSTDONE = WM_APP + 3;	// lParam: PostResultData*
	static constexpr UINT WM_THREADCANCEL = WM_APP + 4;	// wParam: the thread's key
	static constexpr UINT WM_SHOWTHREAD = WM_APP + 5;	// wParam: the thread's key: scrolled into view
	static constexpr UINT WM_REVIEWDONE = WM_APP + 6;	// lParam: ReviewResult*
	static constexpr UINT WM_PATCHDONE = WM_APP + 7;	// lParam: PatchResult*
	static constexpr UINT WM_FINDFILE = WM_APP + 8;	// lParam: FindFileResult* (a file looked in)
	static constexpr UINT WM_FINDDONE = WM_APP + 9;	// wParam: the search (m_FindRequest)
	// OnDestroy drops the results still queued: WM_ENUMDONE to the last of these
	static constexpr UINT WM_LASTRESULT = WM_FINDDONE;

	enum class Column { Name, Status, Changes, Comments, _Count };
	// the tree item of the overview (a folder's LPARAM is -1 - index, a file's its index)
	static constexpr LPARAM OverviewData = INTPTR_MIN;
	// the tree's images: a FileIcon's, then the overview's and the folders'
	static constexpr int OverviewImage = (int)FileIcon::_Count;
	static constexpr int FolderImage = OverviewImage + 1;

	struct EnumResult {
		int Request;
		bool Ok;
		SourceListing Listing;
		std::wstring Error;
		std::wstring KeepPath;
	};
	struct PostResultData {
		int Generation;	// of m_Files
		int File;
		UINT Key;		// the thread's
		bool Ok;
		ReviewComment Comment;
		int64_t ThreadId{ 0 };
		std::wstring Error;
	};
	struct ReviewResult {
		int Generation;
		bool Ok;
		std::vector<PostedComment> Posted;
		std::wstring Error;
	};
	struct PatchFile {
		FileEntry File;
		bool Ok{ false };
		DecodedText Texts[2];
		std::wstring Patch;		// a patch file's: its part, as it is
		std::wstring Error;
	};
	struct PatchResult {
		std::shared_ptr<IDiffSource> Source;	// what the files are of (the view's may have been swapped since)
		std::wstring SavePath;					// empty: to the clipboard
		std::vector<PatchFile> Files;
	};
	struct LoadResult {
		int Request;
		int File;	// index into m_Files
		bool Ok;
		DecodedText Texts[2];
		bool IsPatch{ false };	// a patch file's: Patch, not Texts
		std::wstring Patch;
		std::wstring Error;
	};
	struct FindFileResult {
		int Request;
		int File;
		bool Ok;	// read (a binary file is, and has no matches)
		std::vector<FindMatch> Matches;
	};
	// Find in Files' texts of the sources that don't change (GitHub's, a commit's), by file: a second search
	// doesn't read them again; a listing makes a new one
	struct FindCache {
		std::mutex Lock;
		std::map<int, std::shared_ptr<std::array<DecodedText, 2> const>> Texts;
	};
	// OnLoadDone's for a patch file's file: its part shown with SetPatch
	void ShowPatch(LoadResult& result, std::wstring const (&titles)[2]);

	void OnFinalMessage(HWND) override;

	LRESULT OnCreate(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnDestroy(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnSize(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnSetFocus(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnShowWindow(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnEraseBkgnd(UINT, WPARAM, LPARAM, BOOL&) {
		return 1;	// the splitter covers the whole window
	}
	LRESULT OnEnumDone(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnLoadDone(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnThemeChanged(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnContextMenu(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnPatchGap(int, LPNMHDR, BOOL&);
	LRESULT OnDpiChanged(UINT, WPARAM, LPARAM, BOOL&);
	// the diff's font from the settings, at the view's DPI (made again only when either changed)
	void UpdateDiffFont();
	LRESULT OnFilterChange(WORD, WORD, HWND, BOOL&);
	// a folder item's path (its parents' names and its own, with the source's separator)
	std::wstring GetFolderPath(HTLITEM item) const;
	LRESULT OnDiffContextMenu(int, LPNMHDR, BOOL&);
	LRESULT OnDiffDone(int, LPNMHDR, BOOL&);
	LRESULT OnTextChanged(int, LPNMHDR, BOOL&);
	void TextChanged();					// after a merge or undo: highlighting, counts
	// before showing another file: its unsaved merges saved or dropped (asks); false: canceled, stay
	bool LeaveFile();
	LRESULT OnGetLineStyle(int, LPNMHDR, BOOL&);
	LRESULT OnAnnotationShow(int, LPNMHDR, BOOL&);
	LRESULT OnAnnotationHide(int, LPNMHDR, BOOL&);
	LRESULT OnGutterAdd(int, LPNMHDR, BOOL&);
	LRESULT OnPostDone(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnThreadCancelled(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnShowThread(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnReviewDone(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnPatchDone(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnFindFile(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnFindDone(UINT, WPARAM, LPARAM, BOOL&);

	// Find in Files
	void ShowFindResults(bool show);	// the pane under the diff, or the diff alone
	void StopFind();					// the search running is moot; its results stay
	void UpdateFindStatus();			// the pane's line: how far, or the summary
	void GoToFindResult(size_t index, bool focusDiff);
	void ApplyGoTo();					// m_GoTo, once its file's texts are shown
	// CFindResultsPane::IOwner
	void OnFindResultActivate(size_t index, bool focusDiff) override;
	void OnFindResultsClose() override;

	// CThreadWindow::IOwner
	void OnThreadDraft(UINT key, std::wstring const& text) override;
	void OnThreadPost(UINT key) override;
	void OnThreadCancel(UINT key) override;
	void OnThreadReply(UINT key) override;
	void OnThreadAddToReview(UINT key) override;
	void OnThreadEditPending(UINT key) override;
	void OnThreadRemovePending(UINT key) override;
	void UpdateThreadWindows();			// all of them: whether a review is being written changed
	void DestroyThreadWindows();		// new files listed: the old comments' annotations and windows go
	LRESULT OnLinkClick(int, LPNMHDR, BOOL&);
	LRESULT OnCustomDraw(int, LPNMHDR, BOOL&);
	LRESULT OnTreeGetDispInfo(int, LPNMHDR, BOOL&);
	LRESULT OnTreeSelChanged(int, LPNMHDR, BOOL&);
	LRESULT OnTreeActivate(int, LPNMHDR, BOOL&);
	LRESULT OnTreeSort(int, LPNMHDR, BOOL&);

	// a result to the window; deleted if it's gone
	template<typename T>
	static void PostResult(HWND hWnd, UINT msg, std::unique_ptr<T> result) {
		if (::PostMessage(hWnd, msg, 0, reinterpret_cast<LPARAM>(result.get())))
			result.release();
	}

	void StartEnumerate(std::wstring const& keepPath);
	void ShowFile(int index);			// into m_Files; reads it on the worker thread
	void ClearDiff(std::wstring const& leftTitle = L"", std::wstring const& rightTitle = L"");
	void UpdateFileStats();				// the file shown's +/- from the diff
	void BuildTree();					// the tree from m_Files: the ones shown, by folder
	void SortTree();					// by the sort column, folders first; then m_Order
	void UpdateOrder();					// m_Order from the tree
	void SelectFile(int index);			// in the tree, without loading
	int GetCurrentRow() const;			// m_Current's place in m_Order, -1 if it isn't shown
	void UpdateTreeColors();
	void UpdateTreeImages();			// the file and folder icons, at the view's DPI
	static int FileImage(FileEntry const& file);	// its icon's index in the tree's images (its FileIcon)
	// a highlighter for the file (nullptr: none, or highlighting is off), with its sides' line states
	std::unique_ptr<SyntaxHighlighter> MakeHighlighter(std::wstring const& path, std::wstring_view left, std::wstring_view right,
		std::vector<uint32_t> (&states)[2]) const;
	// for the texts the diff shows (after a compare on its worker thread, when it's done)
	void InstallHighlighter(std::unique_ptr<SyntaxHighlighter> highlighter, std::vector<uint32_t> (&states)[2]);
	void UpdatePalette();
	// the review threads of the file shown, as annotations under their lines (and icons in the gutter)
	void AddThreads();
	ReviewThread* FindThread(UINT key);		// of the file shown, by its key
	DFVANNOTATION MakeAnnotation(ReviewThread const& thread, bool canComment) const;
	void UpdateThread(ReviewThread const& thread);	// its window and its room
	// the right pane: the overview (a pull request's description and conversation) or the diff
	void ShowOverview();
	void ShowDiffPane();
	// LPARAM of a tree item: a file's index into m_Files, or a folder's (into m_Folders) as -1 - index
	int CompareItems(LPARAM a, LPARAM b) const;
	static int CALLBACK CompareTreeItems(HTLITEM a, HTLITEM b, LPARAM view);

	CCustomSplitterWindow m_Splitter;
	CCustomHorSplitterWindow m_RightSplitter;	// m_Splitter's right pane: the diff (or the overview), the results under it
	CFindResultsPane m_Results{ this };
	bool m_ResultsShown{ false };
	bool m_ResultsSplitSet{ false };	// the results' height, once the pane is first shown
	CFilePane m_FilePane;				// the filter box over the tree
	CFont m_DiffFont;					// the diff's (the settings' font), made for m_DiffFontKey
	std::wstring m_DiffFontKey;			// the font's name, size, weight, italic and DPI
	CTreeListViewCtrl m_Tree;
	std::wstring m_FilterText;			// the tree shows the files whose paths have it
	CDiffViewCtrl m_Diff;
	HWND m_LastFocus{ nullptr };		// when the tab was hidden, to give it back
	bool m_SplitterSet{ false };		// the list's width, once the view has a size
	bool m_ShowIdentical{ false };		// as the tree was built

	std::shared_ptr<IDiffSource> m_Source;
	std::wstring m_Title, m_Description;	// from the listing (a pull request's), else the source's
	std::vector<FileEntry> m_Files;		// all of them, as the source listed them
	std::vector<std::wstring> m_Folders;	// the folder items' names (compacted: src\util); the groups' first
	size_t m_GroupCount{ 0 };			// m_Folders' first ones that are FileEntry::Group's (in their order, not a path)
	std::vector<HTLITEM> m_Items;		// m_Files' items, nullptr for the ones not shown
	std::vector<int> m_Order;			// into m_Files: the shown files in the tree's order
	int m_Current{ -1 };				// into m_Files: the file shown or being read
	TextEncoding m_Encodings[2]{};		// the shown file's sides
	std::wstring m_Error;				// why the file shown isn't
	// merging: the shown file's sides on disk (empty: can't be saved), their line breaks, and their write times when
	// read (a change on disk since is asked about); whether a side ends with a line break is DiffView's (GetText)
	std::wstring m_SidePaths[2];
	std::wstring m_LineBreaks[2]{ L"\r\n", L"\r\n" };
	ULONGLONG m_WriteTimes[2]{};
	int m_LeaveAnswered{ -1 };			// the file whose unsaved merges were saved or dropped on leaving (asked once)

	// syntax highlighting: the shown texts' language and each line's start state; pending: for texts the diff is still
	// comparing on its worker thread (it paints the old ones until then)
	std::unique_ptr<SyntaxHighlighter> m_Highlighter, m_PendingHighlighter;
	std::vector<uint32_t> m_States[2], m_PendingStates[2];
	bool m_HighlightPending{ false };
	bool m_SyntaxEnabled{ true };		// as the highlighter was made
	std::vector<DFVSTYLESPAN> m_Spans;	// DFVN_GETLINESTYLE's answer

	CMarkdownViewCtrl m_Overview;		// in the right pane when the overview item is selected
	std::wstring m_OverviewText;		// Markdown, from the listing; empty: no overview item
	bool m_ShowingOverview{ false };
	HTLITEM m_OverviewItem{ nullptr };
	int m_Thread{ -1 };					// the thread NextThread went to last
	bool m_ThreadsPending{ false };		// added when the diff's compare on its worker thread is done
	// the comment threads' windows (children of the diff), by annotation id: shown only while near the view
	std::map<UINT, std::unique_ptr<CThreadWindow>> m_ThreadWindows;
	UINT m_NextKey{ 0 };				// the threads' keys (their annotations' ids)
	UINT m_FocusKey{ 0 };				// the thread whose box gets the focus when its window is made
	int m_Generation{ 0 };				// of m_Files: a listing replaces them
	bool m_Submitting{ false };			// a review is being sent
	// the whole patch: being made, and how far (the files read)
	CDiffViewCtrl m_PatchDiff;			// hidden: diffs each file for the patch, without the view's options
	bool m_Patching{ false };
	int m_PatchTotal{ 0 };
	std::shared_ptr<std::atomic<int>> m_PatchProgress;
	std::unique_ptr<BackgroundWorker> m_PostWorker;	// posting comments: not canceled by showing another file
	HICON m_CommentIcon{ nullptr };

	// Find in Files: on its own worker (showing a file doesn't stop it); the search's request, what it asked, how far
	// it went; the result to show once its file is (m_GoTo.File -1: none)
	std::unique_ptr<BackgroundWorker> m_FindWorker;
	int m_FindRequest{ 0 };
	bool m_Finding{ false };
	FindOptions m_FindOptions;
	int m_FindTotal{ 0 }, m_FindDone{ 0 }, m_FindUnread{ 0 }, m_FindFiles{ 0 };
	size_t m_FindMatches{ 0 };
	std::shared_ptr<FindCache> m_FindCache{ std::make_shared<FindCache>() };
	struct {
		int File{ -1 };
		FindMatch Match;
	} m_GoTo;

	std::unique_ptr<BackgroundWorker> m_Worker;
	int m_Request{ 0 };					// the latest request: older results are dropped
	bool m_Scanning{ false }, m_Loading{ false };
	std::shared_ptr<std::atomic<int>> m_Progress;	// files looked at while listing
};
