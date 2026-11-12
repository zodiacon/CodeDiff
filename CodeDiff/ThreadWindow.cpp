#include "pch.h"
#include "ThreadWindow.h"
#include <shellapi.h>

namespace {
	std::wstring ThreadMarkdown(ReviewThread const& thread) {
		std::wstring text;
		for (auto& comment : thread.Comments) {
			if (!text.empty())
				text += L"\n\n---\n\n";
			text += std::format(L"**{}** \u00B7 {}\n\n", comment.Author, comment.Date);
			text += comment.Body.empty() ? L"_No text._" : comment.Body;
		}
		return text;
	}

	// the comments' lines at the view's style (13 DIPs, 1.5 line height): a header and the body's lines, wrapped at
	// about 7 DIPs a character
	int CommentsHeight(ReviewThread const& thread, int widthDips) {
		if (thread.Comments.empty())
			return 0;
		const int lineHeight = 20, padding = 10;
		int perLine = std::max(20, (widthDips - 2 * padding) / 7);
		int lines = 0;
		for (auto& comment : thread.Comments) {
			lines += 2;
			size_t start = 0;
			auto& body = comment.Body;
			while (start <= body.size()) {
				auto end = body.find(L'\n', start);
				auto length = (end == std::wstring::npos ? body.size() : end) - start;
				lines += 1 + (int)(length / perLine);
				if (end == std::wstring::npos)
					break;
				start = end + 1;
			}
			lines += 2;	// the rule between comments
		}
		return std::clamp(lines * lineHeight + 2 * padding, 48, 420);
	}
}

int CThreadWindow::GetHeight(ReviewThread const& thread, bool canComment, int widthDips) {
	int height = CommentsHeight(thread, widthDips);
	if (thread.Editing || thread.Comments.empty())
		height += EditorDips + ButtonRowDips + PaddingDips;
	else if (canComment)
		height += ButtonRowDips;
	return height;
}

int CThreadWindow::Scale(int dips) const {
	return DpiHelper::Scale(dips, DpiHelper::GetDpi(m_hWnd));
}

LRESULT CThreadWindow::OnCreate(UINT, WPARAM, LPARAM, BOOL&) {
	m_Font = DpiHelper::CreateControlFont(DpiHelper::GetDpi(m_hWnd));
	m_View.Create(m_hWnd, rcDefault, nullptr, WS_CHILD | WS_CLIPSIBLINGS);
	MDVSTYLE style{};
	style.mask = MDVSM_FONTSIZE | MDVSM_PADDING | MDVSM_SPACING;
	style.fontSize = 13;
	style.padding = 8;
	style.spacing = 0.6f;
	m_View.SetTextStyle(style);

	m_Edit.Create(m_hWnd, rcDefault, nullptr, WS_CHILD | WS_TABSTOP | WS_BORDER | WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN,
		0, IdEdit);
	m_Post.Create(m_hWnd, rcDefault, L"Comment", WS_CHILD | WS_TABSTOP | BS_DEFPUSHBUTTON, 0, IDOK);
	m_Cancel.Create(m_hWnd, rcDefault, L"Cancel", WS_CHILD | WS_TABSTOP, 0, IDCANCEL);
	m_Reply.Create(m_hWnd, rcDefault, L"Reply...", WS_CHILD | WS_TABSTOP, 0, IdReply);
	m_Status.Create(m_hWnd, rcDefault, L"", WS_CHILD | SS_LEFT | SS_CENTERIMAGE | SS_ENDELLIPSIS, 0, IdStatus);
	for (HWND h : { m_Edit.m_hWnd, m_Post.m_hWnd, m_Cancel.m_hWnd, m_Reply.m_hWnd, m_Status.m_hWnd })
		::SendMessage(h, WM_SETFONT, (WPARAM)m_Font.m_hFont, FALSE);
	return 0;
}

LRESULT CThreadWindow::OnDestroy(UINT, WPARAM, LPARAM, BOOL& bHandled) {
	bHandled = FALSE;
	return 0;
}

void CThreadWindow::Update(ReviewThread const& thread, bool canComment) {
	m_HasComments = !thread.Comments.empty();
	m_Editing = thread.Editing || !m_HasComments;
	m_CanComment = canComment;
	if (m_HasComments) {
		auto text = ThreadMarkdown(thread);
		m_View.SetText(text.c_str(), text.size());
	}
	m_View.ShowWindow(m_HasComments ? SW_SHOWNOACTIVATE : SW_HIDE);

	CString current;
	m_Edit.GetWindowText(current);
	if (std::wstring_view((PCWSTR)current) != thread.Draft) {
		m_Updating = true;
		m_Edit.SetWindowText(thread.Draft.c_str());
		m_Updating = false;
	}
	m_Edit.SetReadOnly(thread.Posting);
	m_Post.SetWindowText(m_HasComments ? L"Reply" : L"Comment");
	m_Post.EnableWindow(!thread.Posting);
	m_Cancel.EnableWindow(!thread.Posting);
	m_Status.SetWindowText(thread.Posting ? L"Posting..." : L"Markdown · Ctrl+Enter posts, Esc cancels");
	auto show = [](CWindow w, bool visible) { w.ShowWindow(visible ? SW_SHOWNOACTIVATE : SW_HIDE); };
	show(m_Edit, m_Editing);
	show(m_Post, m_Editing);
	show(m_Cancel, m_Editing);
	show(m_Status, m_Editing);
	show(m_Reply, !m_Editing && canComment);
	Layout();
}

void CThreadWindow::FocusEditor() {
	if (m_Editing) {
		m_Edit.SetFocus();
		m_Edit.SetSel(-1, -1);
	}
}

LRESULT CThreadWindow::OnSize(UINT, WPARAM, LPARAM, BOOL&) {
	Layout();
	return 0;
}

void CThreadWindow::Layout() {
	if (!m_View)
		return;
	CRect rc;
	GetClientRect(&rc);
	int pad = Scale(PaddingDips), row = Scale(ButtonRowDips), button = Scale(80), buttonHeight = Scale(24);
	int bottom = rc.bottom;
	if (m_Editing) {
		// the buttons at the bottom, the box over them
		int y = bottom - row + (row - buttonHeight) / 2;
		m_Cancel.MoveWindow(rc.right - pad - button, y, button, buttonHeight);
		m_Post.MoveWindow(rc.right - 2 * (pad + button), y, button, buttonHeight);
		m_Status.MoveWindow(pad, y, std::max(0, (int)rc.right - 3 * (pad + button)), buttonHeight);
		bottom -= row;
		int edit = Scale(EditorDips);
		m_Edit.MoveWindow(pad, bottom - edit, std::max(0, rc.Width() - 2 * pad), edit);
		bottom -= edit + pad;
	}
	else if (m_CanComment) {
		int y = bottom - row + (row - buttonHeight) / 2;
		m_Reply.MoveWindow(pad, y, button, buttonHeight);
		bottom -= row;
	}
	m_View.MoveWindow(0, 0, rc.Width(), std::max(0L, (LONG)bottom));
}

LRESULT CThreadWindow::OnPost(WORD, WORD, HWND, BOOL&) {
	m_Owner->OnThreadPost(m_Key);
	return 0;
}

LRESULT CThreadWindow::OnCancel(WORD, WORD, HWND, BOOL&) {
	m_Owner->OnThreadCancel(m_Key);
	return 0;
}

LRESULT CThreadWindow::OnReply(WORD, WORD, HWND, BOOL&) {
	m_Owner->OnThreadReply(m_Key);
	return 0;
}

LRESULT CThreadWindow::OnEditChange(WORD, WORD id, HWND, BOOL& bHandled) {
	if (id != IdEdit) {
		bHandled = FALSE;
		return 0;
	}
	if (!m_Updating) {
		CString text;
		m_Edit.GetWindowText(text);
		m_Owner->OnThreadDraft(m_Key, (PCWSTR)text);
	}
	return 0;
}

LRESULT CThreadWindow::OnEditKeyDown(UINT, WPARAM wParam, LPARAM, BOOL& bHandled) {
	if (wParam == VK_RETURN && ::GetKeyState(VK_CONTROL) < 0) {
		if (m_Post.IsWindowEnabled())
			m_Owner->OnThreadPost(m_Key);
		return 0;
	}
	if (wParam == VK_ESCAPE) {
		m_Owner->OnThreadCancel(m_Key);
		return 0;
	}
	bHandled = FALSE;
	return 0;
}

LRESULT CThreadWindow::OnEditChar(UINT, WPARAM wParam, LPARAM, BOOL& bHandled) {
	// Ctrl+Enter's line feed and Esc's character: no beep, no new line
	if (wParam == 0x0A || wParam == VK_ESCAPE)
		return 0;
	bHandled = FALSE;
	return 0;
}

LRESULT CThreadWindow::OnEditGetDlgCode(UINT, WPARAM, LPARAM, BOOL&) {
	return DLGC_WANTALLKEYS | DLGC_WANTCHARS | DLGC_HASSETSEL;
}

LRESULT CThreadWindow::OnLinkClick(int, LPNMHDR hdr, BOOL&) {
	// web links open in the browser
	auto nm = reinterpret_cast<NMMDVLINK*>(hdr);
	std::wstring_view url(nm->pszUrl ? nm->pszUrl : L"");
	if (url.starts_with(L"https://") || url.starts_with(L"http://")) {
		::ShellExecuteW(m_hWnd, L"open", nm->pszUrl, nullptr, nullptr, SW_SHOWNORMAL);
		return 1;
	}
	return 0;
}

LRESULT CThreadWindow::OnEraseBkgnd(UINT, WPARAM wParam, LPARAM, BOOL&) {
	// the mode's color: the class brush is the system's own, light in dark mode too
	CDCHandle dc((HDC)wParam);
	CRect rc;
	GetClientRect(&rc);
	dc.FillSolidRect(&rc, ::GetSysColor(COLOR_WINDOW));
	return 1;
}

LRESULT CThreadWindow::OnCtlColorStatic(UINT, WPARAM wParam, LPARAM, BOOL&) {
	CDCHandle dc((HDC)wParam);
	dc.SetTextColor(::GetSysColor(COLOR_GRAYTEXT));
	dc.SetBkColor(::GetSysColor(COLOR_WINDOW));
	if (!m_Back.IsNull())
		m_Back.DeleteObject();
	m_Back.CreateSolidBrush(::GetSysColor(COLOR_WINDOW));
	return (LRESULT)m_Back.m_hBrush;
}
