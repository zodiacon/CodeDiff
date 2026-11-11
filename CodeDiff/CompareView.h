#pragma once

#include "TextDecoder.h"

// A tab: one comparison. For now a pair of local files, shown in a DiffView filling the window; the frame drives it
// (the commands are the frame's, applied to the active view) and reads its state for the status bar.
class CCompareView : public CWindowImpl<CCompareView> {
public:
	DECLARE_WND_CLASS_EX(L"CodeDiff_CompareView", 0, -1)

	struct Side {
		std::wstring Path;
		TextEncoding Encoding{ TextEncoding::Utf8 };
	};

	// reads and compares the files; false with the reason in error (the view keeps what it showed)
	bool LoadFiles(std::wstring const& left, std::wstring const& right, std::wstring& error);
	bool Reload(std::wstring& error);
	bool Swap(std::wstring& error);
	// the options in AppSettings (layout, ignoring whitespace or case, context, line numbers, tab size)
	void ApplySettings();

	CDiffViewCtrl& Diff() {
		return m_Diff;
	}
	Side const& GetSide(bool right) const {
		return m_Sides[right];
	}
	std::wstring GetTitle() const;			// the tab's: the file name, or both if they differ
	std::wstring GetDescription() const;	// both full paths
	std::wstring GetPatchName() const;		// a file name for the unified diff
	ATL::CString GetUnifiedDiff() const;

	BEGIN_MSG_MAP(CCompareView)
		MESSAGE_HANDLER(WM_CREATE, OnCreate)
		MESSAGE_HANDLER(WM_SIZE, OnSize)
		MESSAGE_HANDLER(WM_SETFOCUS, OnSetFocus)
		MESSAGE_HANDLER(WM_ERASEBKGND, OnEraseBkgnd)
		NOTIFY_CODE_HANDLER(DFVN_CONTEXTMENU, OnDiffContextMenu)
	END_MSG_MAP()

private:
	void OnFinalMessage(HWND) override;

	LRESULT OnCreate(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnSize(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnSetFocus(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnEraseBkgnd(UINT, WPARAM, LPARAM, BOOL&) {
		return 1;	// the diff view covers the whole window
	}
	LRESULT OnDiffContextMenu(int, LPNMHDR, BOOL&);

	static bool LoadSide(std::wstring const& path, std::wstring& text, TextEncoding& encoding, std::wstring& error);

	CDiffViewCtrl m_Diff;
	Side m_Sides[2];
};
