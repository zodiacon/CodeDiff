#pragma once

#include "DiffSource.h"
#include "BackgroundWorker.h"
#include <VirtualListView.h>
#include <CustomSplitterWindow.h>

// A tab: one comparison (an IDiffSource). The files that differ in a list on the left (hidden for a single file), the
// selected one's diff on the right. Listing the files and reading a file's sides run on the tab's worker thread, the
// results posted back; a newer request makes older results moot (m_Request). The frame's commands act on the active
// view, and the status bar shows what it says (GetStatusTexts).
class CCompareView :
	public CWindowImpl<CCompareView>,
	public CVirtualListView<CCompareView> {
public:
	DECLARE_WND_CLASS_EX(L"CodeDiff_CompareView", 0, -1)

	enum { StatusFile, StatusChange, StatusLines, StatusEncoding, StatusDescription, StatusCount };

	// lists the files and shows the first that differs (or the one with keepPath, as Reload keeps it)
	void Open(std::shared_ptr<IDiffSource> source, std::wstring const& keepPath = L"");
	void Reload();
	bool Swap();	// false if the source can't be turned around
	// the options in AppSettings (layout, ignoring whitespace or case, context, line numbers, tab size, identical files)
	void ApplySettings();
	bool NextFile(bool forward);	// false if there's none that way
	bool CanNextFile(bool forward) const;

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

	// CVirtualListView
	CString GetColumnText(HWND, int row, int col) const;
	void DoSort(SortInfo const* si);
	int GetSaveColumnRange(HWND, int&) const {
		return -1;	// DoSort keeps the selection
	}
	void OnStateChanged(HWND, int from, int to, UINT oldState, UINT newState);
	bool OnDoubleClickList(HWND, int row, int col, POINT const& pt);

	BEGIN_MSG_MAP(CCompareView)
		MESSAGE_HANDLER(WM_CREATE, OnCreate)
		MESSAGE_HANDLER(WM_DESTROY, OnDestroy)
		MESSAGE_HANDLER(WM_SIZE, OnSize)
		MESSAGE_HANDLER(WM_SETFOCUS, OnSetFocus)
		MESSAGE_HANDLER(WM_SHOWWINDOW, OnShowWindow)
		MESSAGE_HANDLER(WM_ERASEBKGND, OnEraseBkgnd)
		MESSAGE_HANDLER(WM_ENUMDONE, OnEnumDone)
		MESSAGE_HANDLER(WM_LOADDONE, OnLoadDone)
		NOTIFY_CODE_HANDLER(DFVN_CONTEXTMENU, OnDiffContextMenu)
		NOTIFY_CODE_HANDLER(DFVN_DIFFDONE, OnDiffDone)
		NOTIFY_CODE_HANDLER(NM_CUSTOMDRAW, OnCustomDraw)
		NOTIFY_CODE_HANDLER(NM_RETURN, OnListReturn)
		CHAIN_MSG_MAP(CVirtualListView<CCompareView>)
	END_MSG_MAP()

private:
	static constexpr UINT WM_ENUMDONE = WM_APP + 1;	// lParam: EnumResult*, the view's to delete
	static constexpr UINT WM_LOADDONE = WM_APP + 2;	// lParam: LoadResult*

	enum class Column { Name, Folder, Status, Changes, _Count };

	struct EnumResult {
		int Request;
		bool Ok;
		std::vector<FileEntry> Files;
		std::wstring Error;
		std::wstring KeepPath;
	};
	struct LoadResult {
		int Request;
		int File;	// index into m_Files
		bool Ok;
		DecodedText Texts[2];
		std::wstring Error;
	};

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
	LRESULT OnDiffContextMenu(int, LPNMHDR, BOOL&);
	LRESULT OnDiffDone(int, LPNMHDR, BOOL&);
	LRESULT OnCustomDraw(int, LPNMHDR, BOOL&);
	LRESULT OnListReturn(int, LPNMHDR, BOOL&);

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
	void BuildRows();					// m_Rows from m_Files: the ones shown, sorted
	void SelectRow(int row);			// in the list, without loading
	int GetCurrentRow() const;			// m_Current's row, -1 if it isn't shown
	void RedrawFile(int index);

	CCustomSplitterWindow m_Splitter;
	CListViewCtrl m_List;
	CDiffViewCtrl m_Diff;
	HWND m_LastFocus{ nullptr };		// when the tab was hidden, to give it back
	bool m_SplitterSet{ false };		// the list's width, once the view has a size

	std::shared_ptr<IDiffSource> m_Source;
	std::vector<FileEntry> m_Files;		// all of them, as the source listed them
	std::vector<int> m_Rows;			// into m_Files: the list's rows, in its order
	int m_Current{ -1 };				// into m_Files: the file shown or being read
	TextEncoding m_Encodings[2]{};		// the shown file's sides
	std::wstring m_Error;				// why the file shown isn't

	std::unique_ptr<BackgroundWorker> m_Worker;
	int m_Request{ 0 };					// the latest request: older results are dropped
	bool m_Scanning{ false }, m_Loading{ false };
	std::shared_ptr<std::atomic<int>> m_Progress;	// files looked at while scanning
};
