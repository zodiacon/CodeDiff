#pragma once

#include "FindInFiles.h"

// Find in Files' results, under the diff: a line saying what was looked for and how it went (the summary, or how far
// the search is), a close button, and the matches in a list (virtual: a search can find many), one row per line: the
// file, the line, the side, the line's text. Enter or a double click on a row goes to it (the owner shows the file
// and selects the match); Esc or the button closes the pane.
class CFindResultsPane : public CWindowImpl<CFindResultsPane> {
public:
	DECLARE_WND_CLASS_EX(L"CodeDiff_FindResults", 0, COLOR_WINDOW)

	struct IOwner {
		virtual void OnFindResultActivate(size_t index, bool focusDiff) = 0;
		virtual void OnFindResultsClose() = 0;
	};

	struct Result {
		int File;			// the owner's index of the file
		std::wstring Path;	// as shown
		FindMatch Match;
	};

	explicit CFindResultsPane(IOwner* owner) : m_Owner(owner), m_List(this, 1) {
	}

	void Clear(std::wstring const& status);
	void Add(std::vector<Result>&& results);	// at the end, in the order given
	void SetStatus(std::wstring const& status);
	size_t GetCount() const {
		return m_Results.size();
	}
	Result const* GetResult(size_t index) const {
		return index < m_Results.size() ? &m_Results[index] : nullptr;
	}
	// the selected row, -1 if none; selecting one scrolls it into view
	int GetSelected() const;
	void Select(size_t index);
	void FocusList();

	BEGIN_MSG_MAP(CFindResultsPane)
		MESSAGE_HANDLER(WM_CREATE, OnCreate)
		MESSAGE_HANDLER(WM_SIZE, OnSize)
		MESSAGE_HANDLER(WM_ERASEBKGND, OnEraseBkgnd)
		MESSAGE_HANDLER(WM_PAINT, OnPaint)
		MESSAGE_HANDLER(WM_DPICHANGED_AFTERPARENT, OnDpiChanged)
		MESSAGE_HANDLER(WTLHelper::ThemeChangedMessage, OnThemeChanged)
		COMMAND_ID_HANDLER(IdClose, OnClose)
		NOTIFY_CODE_HANDLER(LVN_GETDISPINFO, OnGetDispInfo)
		NOTIFY_CODE_HANDLER(LVN_ITEMACTIVATE, OnItemActivate)
	ALT_MSG_MAP(1)	// the list: Enter and Esc
		MESSAGE_HANDLER(WM_KEYDOWN, OnListKeyDown)
		MESSAGE_HANDLER(WM_CHAR, OnListChar)
		MESSAGE_HANDLER(WM_GETDLGCODE, OnListGetDlgCode)
	END_MSG_MAP()

private:
	enum { IdList = 1, IdClose };
	enum Column { ColFile, ColLine, ColSide, ColText };

	LRESULT OnCreate(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnSize(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnEraseBkgnd(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnPaint(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnDpiChanged(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnThemeChanged(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnClose(WORD, WORD, HWND, BOOL&);
	LRESULT OnGetDispInfo(int, LPNMHDR, BOOL&);
	LRESULT OnItemActivate(int, LPNMHDR, BOOL&);
	LRESULT OnListKeyDown(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnListChar(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnListGetDlgCode(UINT, WPARAM, LPARAM, BOOL&);

	void Layout();
	void UpdateFont();
	int HeaderHeight() const;
	// the text column's: the line without its indentation, tabs as spaces
	static std::wstring ShownText(FindMatch const& match);

	IOwner* m_Owner;
	CContainedWindowT<CListViewCtrl> m_List;
	CButton m_Close;
	CFont m_Font;
	std::wstring m_Status;
	std::vector<Result> m_Results;
	std::wstring m_Buffer;	// LVN_GETDISPINFO's text
};
