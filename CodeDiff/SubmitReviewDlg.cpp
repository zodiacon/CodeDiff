#include "pch.h"
#include "SubmitReviewDlg.h"

LRESULT CSubmitReviewDlg::OnInitDialog(UINT, WPARAM, LPARAM, BOOL&) {
	CenterWindow(GetParent());
	SetDlgItemText(IDC_REVIEW_INFO, PendingCount == 0 ? L"No pending comments: the review is the summary and the verdict."
		: std::format(L"{} pending comment{} go{} with the review.", PendingCount, PendingCount == 1 ? L"" : L"s", PendingCount == 1 ? L"es" : L"").c_str());
	CheckRadioButton(IDC_REVIEW_COMMENT, IDC_REVIEW_CHANGES, IDC_REVIEW_COMMENT);
	GotoDlgCtrl(GetDlgItem(IDC_REVIEW_BODY));
	return FALSE;
}

LRESULT CSubmitReviewDlg::OnOK(WORD, WORD, HWND, BOOL&) {
	CString text;
	GetDlgItemText(IDC_REVIEW_BODY, text);
	text.Trim();
	Body = (PCWSTR)text;
	Event = IsDlgButtonChecked(IDC_REVIEW_APPROVE) ? ReviewEvent::Approve
		: IsDlgButtonChecked(IDC_REVIEW_CHANGES) ? ReviewEvent::RequestChanges : ReviewEvent::Comment;
	// GitHub wants something to say for these
	if (Body.empty() && (Event == ReviewEvent::RequestChanges || (Event == ReviewEvent::Comment && PendingCount == 0))) {
		AtlMessageBox(m_hWnd, L"Write a summary: a review that requests changes, or comments without line comments, needs one.",
			IDS_TITLE, MB_ICONWARNING);
		GotoDlgCtrl(GetDlgItem(IDC_REVIEW_BODY));
		return 0;
	}
	EndDialog(IDOK);
	return 0;
}

LRESULT CSubmitReviewDlg::OnCancel(WORD, WORD, HWND, BOOL&) {
	EndDialog(IDCANCEL);
	return 0;
}
