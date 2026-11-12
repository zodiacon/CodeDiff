#include "pch.h"
#include "ThreadWindow.h"
#include <shellapi.h>

namespace {
	// what the Markdown view shows: the comments, and a pending one (not being edited) marked so
	std::vector<ReviewComment> ShownComments(ReviewThread const& thread) {
		auto comments = thread.Comments;
		if (thread.Pending && !thread.Editing)
			comments.push_back({ L"Pending", L"in your review, not sent yet", thread.PendingBody });
		return comments;
	}

	std::wstring ThreadMarkdown(std::vector<ReviewComment> const& comments) {
		std::wstring text;
		for (auto& comment : comments) {
			if (!text.empty())
				text += L"\n\n---\n\n";
			text += std::format(L"**{}** \u00B7 {}\n\n", comment.Author, comment.Date);
			text += comment.Body.empty() ? L"_No text._" : comment.Body;
		}
		return text;
	}

	// the comments' lines at the view's style (13 DIPs, 1.5 line height): a header and the body's lines, wrapped at
	// about 7 DIPs a character
	int CommentsHeight(std::vector<ReviewComment> const& comments, int widthDips) {
		if (comments.empty())
			return 0;
		const int lineHeight = 20, padding = 10;
		int perLine = std::max(20, (widthDips - 2 * padding) / 7);
		int lines = 0;
		for (auto& comment : comments) {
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

	bool IsEditing(ReviewThread const& thread) {
		return thread.Editing || (thread.Comments.empty() && !thread.Pending);
	}
}

int CThreadWindow::GetHeight(ReviewThread const& thread, bool canComment, int widthDips) {
	int height = CommentsHeight(ShownComments(thread), widthDips);
	if (IsEditing(thread))
		height += EditorDips + ButtonRowDips + PaddingDips;
	else if (canComment || thread.Pending)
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
	m_AddToReview.Create(m_hWnd, rcDefault, L"Add to Review", WS_CHILD | WS_TABSTOP, 0, IdAddToReview);
	m_Post.Create(m_hWnd, rcDefault, L"Comment", WS_CHILD | WS_TABSTOP, 0, IDOK);
	m_Cancel.Create(m_hWnd, rcDefault, L"Cancel", WS_CHILD | WS_TABSTOP, 0, IDCANCEL);
	m_Reply.Create(m_hWnd, rcDefault, L"Reply...", WS_CHILD | WS_TABSTOP, 0, IdReply);
	m_EditPending.Create(m_hWnd, rcDefault, L"Edit", WS_CHILD | WS_TABSTOP, 0, IdEditPending);
	m_RemovePending.Create(m_hWnd, rcDefault, L"Remove", WS_CHILD | WS_TABSTOP, 0, IdRemovePending);
	m_Status.Create(m_hWnd, rcDefault, L"", WS_CHILD | SS_LEFT | SS_CENTERIMAGE | SS_ENDELLIPSIS, 0, IdStatus);
	for (HWND h : { m_Edit.m_hWnd, m_AddToReview.m_hWnd, m_Post.m_hWnd, m_Cancel.m_hWnd, m_Reply.m_hWnd, m_EditPending.m_hWnd,
		m_RemovePending.m_hWnd, m_Status.m_hWnd })
		::SendMessage(h, WM_SETFONT, (WPARAM)m_Font.m_hFont, FALSE);
	return 0;
}

void CThreadWindow::Update(ReviewThread const& thread, bool canComment, bool reviewing) {
	auto shown = ShownComments(thread);
	m_HasText = !shown.empty();
	m_Editing = IsEditing(thread);
	m_CanComment = canComment;
	m_Pending = thread.Pending && !m_Editing;
	m_NewThread = thread.Comments.empty();
	m_Reviewing = reviewing;
	if (m_HasText) {
		auto text = ThreadMarkdown(shown);
		m_View.SetText(text.c_str(), text.size());
	}
	m_View.ShowWindow(m_HasText ? SW_SHOWNOACTIVATE : SW_HIDE);

	CString current;
	m_Edit.GetWindowText(current);
	if (std::wstring_view((PCWSTR)current) != thread.Draft) {
		m_Updating = true;
		m_Edit.SetWindowText(thread.Draft.c_str());
		m_Updating = false;
	}
	m_Edit.SetReadOnly(thread.Posting);
	// a new thread can go in the review; Ctrl+Enter's button is the default one
	bool toReview = m_NewThread && reviewing;
	m_Post.SetWindowText(m_NewThread ? L"Comment" : L"Reply");
	m_Post.SetButtonStyle(toReview ? BS_PUSHBUTTON : BS_DEFPUSHBUTTON);
	m_AddToReview.SetButtonStyle(toReview ? BS_DEFPUSHBUTTON : BS_PUSHBUTTON);
	for (CWindow w : { m_Post, m_Cancel, m_AddToReview })
		w.EnableWindow(!thread.Posting);
	m_Status.SetWindowText(thread.Posting ? L"Posting..."
		: toReview ? L"Markdown \u00B7 Ctrl+Enter adds to the review" : L"Markdown \u00B7 Ctrl+Enter posts, Esc cancels");
	auto show = [](CWindow w, bool visible) { w.ShowWindow(visible ? SW_SHOWNOACTIVATE : SW_HIDE); };
	show(m_Edit, m_Editing);
	show(m_Post, m_Editing);
	show(m_Cancel, m_Editing);
	show(m_Status, m_Editing);
	show(m_AddToReview, m_Editing && m_NewThread && canComment);
	show(m_Reply, !m_Editing && !m_Pending && canComment);
	show(m_EditPending, m_Pending);
	show(m_RemovePending, m_Pending);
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
	int pad = Scale(PaddingDips), row = Scale(ButtonRowDips), button = Scale(80), wide = Scale(100), buttonHeight = Scale(24);
	int bottom = rc.bottom;
	int y = bottom - row + (row - buttonHeight) / 2;
	if (m_Editing) {
		// the buttons at the bottom right, the box over them
		int x = rc.right - pad - button;
		m_Cancel.MoveWindow(x, y, button, buttonHeight);
		x -= pad + button;
		m_Post.MoveWindow(x, y, button, buttonHeight);
		if (m_AddToReview.IsWindowVisible()) {
			x -= pad + wide;
			m_AddToReview.MoveWindow(x, y, wide, buttonHeight);
		}
		m_Status.MoveWindow(pad, y, std::max(0, x - 2 * pad), buttonHeight);
		bottom -= row;
		int edit = Scale(EditorDips);
		m_Edit.MoveWindow(pad, bottom - edit, std::max(0, rc.Width() - 2 * pad), edit);
		bottom -= edit + pad;
	}
	else if (m_Pending) {
		m_EditPending.MoveWindow(pad, y, button, buttonHeight);
		m_RemovePending.MoveWindow(2 * pad + button, y, button, buttonHeight);
		bottom -= row;
	}
	else if (m_CanComment) {
		m_Reply.MoveWindow(pad, y, button, buttonHeight);
		bottom -= row;
	}
	m_View.MoveWindow(0, 0, rc.Width(), std::max(0, bottom));
}

LRESULT CThreadWindow::OnCommand(WORD, WORD id, HWND, BOOL&) {
	switch (id) {
		case IDOK: m_Owner->OnThreadPost(m_Key); break;
		case IDCANCEL: m_Owner->OnThreadCancel(m_Key); break;
		case IdReply: m_Owner->OnThreadReply(m_Key); break;
		case IdAddToReview: m_Owner->OnThreadAddToReview(m_Key); break;
		case IdEditPending: m_Owner->OnThreadEditPending(m_Key); break;
		case IdRemovePending: m_Owner->OnThreadRemovePending(m_Key); break;
	}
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
		if (m_Post.IsWindowEnabled()) {
			if (m_NewThread && m_Reviewing && m_CanComment)
				m_Owner->OnThreadAddToReview(m_Key);
			else
				m_Owner->OnThreadPost(m_Key);
		}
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
