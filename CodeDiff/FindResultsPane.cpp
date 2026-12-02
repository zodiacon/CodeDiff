#include "pch.h"
#include "FindResultsPane.h"

void CFindResultsPane::Clear(std::wstring const& status) {
	m_Results.clear();
	if (m_List)
		m_List.SetItemCountEx(0, 0);
	SetStatus(status);
}

void CFindResultsPane::Add(std::vector<Result>&& results) {
	if (results.empty())
		return;
	m_Results.insert(m_Results.end(), std::make_move_iterator(results.begin()), std::make_move_iterator(results.end()));
	// keeps the selection and the scroll position
	m_List.SetItemCountEx((int)m_Results.size(), LVSICF_NOINVALIDATEALL | LVSICF_NOSCROLL);
	m_List.Invalidate(FALSE);
}

void CFindResultsPane::SetStatus(std::wstring const& status) {
	if (status == m_Status)
		return;
	m_Status = status;
	if (IsWindow()) {
		CRect rc;
		GetClientRect(&rc);
		rc.bottom = HeaderHeight();
		InvalidateRect(&rc);
	}
}

int CFindResultsPane::GetSelected() const {
	return m_List.GetNextItem(-1, LVNI_SELECTED);
}

void CFindResultsPane::Select(size_t index) {
	if (index >= m_Results.size())
		return;
	m_List.SetItemState(-1, 0, LVIS_SELECTED);
	m_List.SetItemState((int)index, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
	m_List.EnsureVisible((int)index, FALSE);
}

void CFindResultsPane::FocusList() {
	m_List.SetFocus();
	if (GetSelected() < 0 && !m_Results.empty())
		Select(0);
}

LRESULT CFindResultsPane::OnCreate(UINT, WPARAM, LPARAM, BOOL&) {
	m_List.Create(m_hWnd, rcDefault, nullptr, WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_CLIPSIBLINGS | LVS_REPORT | LVS_OWNERDATA
		| LVS_SINGLESEL | LVS_SHOWSELALWAYS, 0, IdList);
	m_List.SetExtendedListViewStyle(LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP);
	struct {
		PCWSTR Name;
		int Width;	// at 96 DPI
		int Format;
	} const columns[] = {
		{ L"File", 260, LVCFMT_LEFT },
		{ L"Line", 60, LVCFMT_RIGHT },
		{ L"Side", 50, LVCFMT_LEFT },
		{ L"Text", 700, LVCFMT_LEFT },
	};
	auto dpi = DpiHelper::GetDpi(m_hWnd);
	for (int i = 0; i < _countof(columns); i++)
		m_List.InsertColumn(i, columns[i].Name, columns[i].Format, DpiHelper::Scale(columns[i].Width, dpi));
	m_Close.Create(m_hWnd, rcDefault, L"\x2715", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 0, IdClose);
	UpdateFont();
	// made after the mode was set: themed now (a switch later themes it with the rest)
	WTLHelper::ApplyMode(m_hWnd);
	return 0;
}

LRESULT CFindResultsPane::OnSize(UINT, WPARAM, LPARAM, BOOL&) {
	Layout();
	return 0;
}

int CFindResultsPane::HeaderHeight() const {
	return DpiHelper::Scale(26, m_hWnd);
}

void CFindResultsPane::Layout() {
	if (!m_List)
		return;
	CRect rc;
	GetClientRect(&rc);
	int header = HeaderHeight(), pad = DpiHelper::Scale(3, m_hWnd), button = header - 2 * pad;
	m_Close.MoveWindow(std::max(0, (int)rc.right - button - pad), pad, button, button);
	m_List.MoveWindow(0, header, rc.Width(), std::max(0, rc.Height() - header));
}

void CFindResultsPane::UpdateFont() {
	m_Font = DpiHelper::CreateControlFont(DpiHelper::GetDpi(m_hWnd));
	m_List.SetFont(m_Font);
	m_Close.SetFont(m_Font);
}

LRESULT CFindResultsPane::OnEraseBkgnd(UINT, WPARAM, LPARAM, BOOL&) {
	return 1;	// the header is painted, the list covers the rest
}

LRESULT CFindResultsPane::OnPaint(UINT, WPARAM, LPARAM, BOOL&) {
	CPaintDC dc(m_hWnd);
	CRect rc;
	GetClientRect(&rc);
	rc.bottom = HeaderHeight();
	// the mode's colors (GetSysColor follows WTLHelper's dark mode)
	dc.FillSolidRect(&rc, ::GetSysColor(COLOR_BTNFACE));
	auto old = dc.SelectFont(m_Font);
	dc.SetBkMode(TRANSPARENT);
	dc.SetTextColor(::GetSysColor(COLOR_BTNTEXT));
	CRect text = rc;
	text.left += DpiHelper::Scale(6, m_hWnd);
	text.right -= rc.Height() + DpiHelper::Scale(6, m_hWnd);
	dc.DrawText(m_Status.c_str(), (int)m_Status.size(), &text, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
	dc.SelectFont(old);
	return 0;
}

LRESULT CFindResultsPane::OnDpiChanged(UINT, WPARAM, LPARAM, BOOL& bHandled) {
	UpdateFont();
	Layout();
	bHandled = FALSE;
	return 0;
}

LRESULT CFindResultsPane::OnThemeChanged(UINT, WPARAM, LPARAM, BOOL& bHandled) {
	Invalidate();
	bHandled = FALSE;
	return 0;
}

LRESULT CFindResultsPane::OnClose(WORD, WORD, HWND, BOOL&) {
	m_Owner->OnFindResultsClose();
	return 0;
}

std::wstring CFindResultsPane::ShownText(FindMatch const& match) {
	std::wstring_view line = match.Text;
	auto start = line.find_first_not_of(L" \t");
	if (start == std::wstring_view::npos)
		return {};
	std::wstring text(line.substr(start, 1000));	// a minified line: its start is enough
	std::replace(text.begin(), text.end(), L'\t', L' ');
	return text;
}

LRESULT CFindResultsPane::OnGetDispInfo(int, LPNMHDR hdr, BOOL&) {
	auto di = reinterpret_cast<NMLVDISPINFOW*>(hdr);
	auto& item = di->item;
	if (!(item.mask & LVIF_TEXT) || item.iItem < 0 || item.iItem >= (int)m_Results.size())
		return 0;
	auto& r = m_Results[item.iItem];
	switch (item.iSubItem) {
		case ColFile: m_Buffer = r.Path; break;
		case ColLine: m_Buffer = std::to_wstring(r.Match.Line); break;
		case ColSide: m_Buffer = r.Match.Right ? L"new" : L"old"; break;
		case ColText:
			m_Buffer = ShownText(r.Match);
			if (r.Match.Count > 1)
				m_Buffer = std::format(L"({}\x00D7) {}", r.Match.Count, m_Buffer);
			break;
		default: m_Buffer.clear(); break;
	}
	item.pszText = m_Buffer.data();
	return 0;
}

LRESULT CFindResultsPane::OnItemActivate(int, LPNMHDR hdr, BOOL&) {
	auto nm = reinterpret_cast<NMITEMACTIVATE*>(hdr);
	if (nm->iItem >= 0)
		m_Owner->OnFindResultActivate((size_t)nm->iItem, true);
	return 0;
}

LRESULT CFindResultsPane::OnListKeyDown(UINT, WPARAM wParam, LPARAM, BOOL& bHandled) {
	if (wParam == VK_ESCAPE) {
		m_Owner->OnFindResultsClose();
		return 0;
	}
	bHandled = FALSE;	// Enter: the list's LVN_ITEMACTIVATE
	return 0;
}

LRESULT CFindResultsPane::OnListChar(UINT, WPARAM wParam, LPARAM, BOOL& bHandled) {
	// Enter's and Esc's characters: no beep
	if (wParam == VK_RETURN || wParam == VK_ESCAPE)
		return 0;
	bHandled = FALSE;
	return 0;
}

LRESULT CFindResultsPane::OnListGetDlgCode(UINT, WPARAM wParam, LPARAM lParam, BOOL&) {
	// Enter and Esc are the list's (not a dialog's default button)
	auto code = m_List.DefWindowProc(WM_GETDLGCODE, wParam, lParam);
	auto msg = reinterpret_cast<MSG*>(lParam);
	if (msg && msg->message == WM_KEYDOWN && (msg->wParam == VK_RETURN || msg->wParam == VK_ESCAPE))
		code |= DLGC_WANTMESSAGE;
	return code;
}
