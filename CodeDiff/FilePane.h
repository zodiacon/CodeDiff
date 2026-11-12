#pragma once

// The left pane of a comparison: a filter box over the file tree (the view makes the tree, a child of this). The box's
// EN_CHANGE and the tree's notifications go on to the parent (the splitter, which passes them to the view). In the
// box, Down or Enter go to the tree and Esc clears it.
class CFilePane : public CWindowImpl<CFilePane> {
public:
	DECLARE_WND_CLASS_EX(L"CodeDiff_FilePane", 0, COLOR_WINDOW)

	enum { IdFilter = 1 };

	CFilePane() : m_Filter(this, 1) {
	}

	void SetTree(HWND tree) {
		m_Tree = tree;
		Layout();
	}
	std::wstring GetFilter() const {
		CString text;
		m_Filter.GetWindowText(text);
		text.Trim();
		return std::wstring(text);
	}
	void FocusFilter() {
		m_Filter.SetFocus();
		m_Filter.SetSel(0, -1);
	}

	BEGIN_MSG_MAP(CFilePane)
		MESSAGE_HANDLER(WM_CREATE, OnCreate)
		MESSAGE_HANDLER(WM_SIZE, OnSize)
		MESSAGE_HANDLER(WM_ERASEBKGND, OnEraseBkgnd)
		MESSAGE_HANDLER(WM_DPICHANGED_AFTERPARENT, OnDpiChanged)
		FORWARD_NOTIFICATIONS()
	ALT_MSG_MAP(1)	// the box
		MESSAGE_HANDLER(WM_KEYDOWN, OnFilterKeyDown)
		MESSAGE_HANDLER(WM_CHAR, OnFilterChar)
	END_MSG_MAP()

private:
	LRESULT OnCreate(UINT, WPARAM, LPARAM, BOOL&) {
		m_Filter.Create(m_hWnd, rcDefault, nullptr, WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL, WS_EX_CLIENTEDGE, IdFilter);
		m_Filter.SetCueBannerText(L"Filter files (Ctrl+E)", TRUE);
		UpdateFont();
		return 0;
	}

	LRESULT OnDpiChanged(UINT, WPARAM, LPARAM, BOOL& bHandled) {
		UpdateFont();
		Layout();
		bHandled = FALSE;
		return 0;
	}

	void UpdateFont() {
		m_Font = DpiHelper::CreateControlFont(DpiHelper::GetDpi(m_hWnd));
		m_Filter.SetFont(m_Font);
	}

	LRESULT OnSize(UINT, WPARAM, LPARAM, BOOL&) {
		Layout();
		return 0;
	}

	void Layout() {
		if (!m_Filter)
			return;
		CRect rc;
		GetClientRect(&rc);
		int pad = DpiHelper::Scale(4, m_hWnd), height = DpiHelper::Scale(24, m_hWnd);
		m_Filter.MoveWindow(pad, pad, std::max(0, rc.Width() - 2 * pad), height);
		if (m_Tree)
			::MoveWindow(m_Tree, 0, height + 2 * pad, rc.Width(), std::max(0, rc.Height() - height - 2 * pad), TRUE);
	}

	LRESULT OnEraseBkgnd(UINT, WPARAM wParam, LPARAM, BOOL&) {
		// the mode's color (GetSysColor follows WTLHelper's dark mode; the class brush doesn't)
		CDCHandle dc((HDC)wParam);
		CRect rc;
		GetClientRect(&rc);
		dc.FillSolidRect(&rc, ::GetSysColor(COLOR_WINDOW));
		return 1;
	}

	LRESULT OnFilterKeyDown(UINT, WPARAM wParam, LPARAM, BOOL& bHandled) {
		switch (wParam) {
			case VK_DOWN:
			case VK_RETURN:
				if (m_Tree)
					::SetFocus(m_Tree);
				return 0;
			case VK_ESCAPE:
				m_Filter.SetWindowText(L"");
				return 0;
		}
		bHandled = FALSE;
		return 0;
	}

	LRESULT OnFilterChar(UINT, WPARAM wParam, LPARAM, BOOL& bHandled) {
		// Enter's and Esc's characters: no beep
		if (wParam == VK_RETURN || wParam == VK_ESCAPE)
			return 0;
		bHandled = FALSE;
		return 0;
	}

	CContainedWindowT<CEdit> m_Filter;
	CFont m_Font;
	HWND m_Tree{ nullptr };
};
