#include "pch.h"
#include "FindInFilesDlg.h"

LRESULT CFindInFilesDlg::OnInitDialog(UINT, WPARAM, LPARAM, BOOL&) {
	CenterWindow(GetParent());
	SetDlgItemText(IDC_FINDTEXT, Options.Text.c_str());
	CEdit(GetDlgItem(IDC_FINDTEXT)).SetSel(0, -1);
	CheckDlgButton(IDC_MATCHCASE, Options.MatchCase ? BST_CHECKED : BST_UNCHECKED);
	CheckDlgButton(IDC_WHOLEWORD, Options.WholeWord ? BST_CHECKED : BST_UNCHECKED);
	CheckRadioButton(IDC_SIDES_BOTH, IDC_SIDES_OLD, Options.Sides == FindSides::New ? IDC_SIDES_NEW
		: Options.Sides == FindSides::Old ? IDC_SIDES_OLD : IDC_SIDES_BOTH);
	BOOL handled;
	OnChange(0, 0, nullptr, handled);
	GotoDlgCtrl(GetDlgItem(IDC_FINDTEXT));
	return FALSE;
}

LRESULT CFindInFilesDlg::OnChange(WORD, WORD, HWND, BOOL&) {
	GetDlgItem(IDOK).EnableWindow(GetDlgItem(IDC_FINDTEXT).GetWindowTextLength() > 0);
	return 0;
}

LRESULT CFindInFilesDlg::OnOK(WORD, WORD, HWND, BOOL&) {
	CString text;
	GetDlgItemText(IDC_FINDTEXT, text);
	if (text.IsEmpty())
		return 0;
	Options.Text = text;
	Options.MatchCase = IsDlgButtonChecked(IDC_MATCHCASE) == BST_CHECKED;
	Options.WholeWord = IsDlgButtonChecked(IDC_WHOLEWORD) == BST_CHECKED;
	Options.Sides = IsDlgButtonChecked(IDC_SIDES_NEW) == BST_CHECKED ? FindSides::New
		: IsDlgButtonChecked(IDC_SIDES_OLD) == BST_CHECKED ? FindSides::Old : FindSides::Both;
	EndDialog(IDOK);
	return 0;
}

LRESULT CFindInFilesDlg::OnCancel(WORD, WORD, HWND, BOOL&) {
	EndDialog(IDCANCEL);
	return 0;
}
