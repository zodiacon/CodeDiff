#include "pch.h"
#include "CompareFilesDlg.h"

LRESULT CCompareFilesDlg::OnInitDialog(UINT, WPARAM, LPARAM, BOOL&) {
	CenterWindow(GetParent());
	SetDlgItemText(IDC_LEFT, Left.c_str());
	SetDlgItemText(IDC_RIGHT, Right.c_str());
	::SHAutoComplete(GetDlgItem(IDC_LEFT), SHACF_FILESYSTEM);
	::SHAutoComplete(GetDlgItem(IDC_RIGHT), SHACF_FILESYSTEM);
	UpdateOK();
	// the first box without a path
	GotoDlgCtrl(GetDlgItem(Left.empty() || !Right.empty() ? IDC_LEFT : IDC_RIGHT));
	return FALSE;
}

std::wstring CCompareFilesDlg::GetPath(UINT id) const {
	CString text;
	GetDlgItemText(id, text);
	text.Trim();
	// a path copied from Explorer (Copy as path) has quotes
	text.Trim(L'"');
	return std::wstring(text);
}

void CCompareFilesDlg::UpdateOK() {
	GetDlgItem(IDOK).EnableWindow(!GetPath(IDC_LEFT).empty() && !GetPath(IDC_RIGHT).empty());
}

LRESULT CCompareFilesDlg::OnChange(WORD, WORD, HWND, BOOL&) {
	UpdateOK();
	return 0;
}

LRESULT CCompareFilesDlg::OnOK(WORD, WORD, HWND, BOOL&) {
	Left = GetPath(IDC_LEFT);
	Right = GetPath(IDC_RIGHT);
	for (auto id : { IDC_LEFT, IDC_RIGHT }) {
		auto path = GetPath(id);
		if (!::PathFileExistsW(path.c_str()) || ::PathIsDirectoryW(path.c_str())) {
			AtlMessageBox(m_hWnd, std::format(L"File not found:\n{}", path).c_str(), IDS_TITLE, MB_ICONWARNING);
			GotoDlgCtrl(GetDlgItem(id));
			return 0;
		}
	}
	EndDialog(IDOK);
	return 0;
}

LRESULT CCompareFilesDlg::OnCancel(WORD, WORD, HWND, BOOL&) {
	EndDialog(IDCANCEL);
	return 0;
}

LRESULT CCompareFilesDlg::OnBrowse(WORD, WORD id, HWND, BOOL&) {
	UINT edit = id == IDC_BROWSE_LEFT ? IDC_LEFT : IDC_RIGHT;
	SuspendResumeHook sr;
	CShellFileOpenDialog dlg(nullptr, FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST | FOS_PATHMUSTEXIST);
	// start where the other file is
	auto current = GetPath(edit);
	if (current.empty())
		current = GetPath(edit == IDC_LEFT ? IDC_RIGHT : IDC_LEFT);
	if (!current.empty()) {
		std::wstring folder = current;
		::PathRemoveFileSpecW(folder.data());
		folder.resize(wcslen(folder.c_str()));
		CComPtr<IShellItem> item;
		if (SUCCEEDED(::SHCreateItemFromParsingName(folder.c_str(), nullptr, IID_PPV_ARGS(&item))))
			dlg.GetPtr()->SetFolder(item);
	}
	if (dlg.DoModal(m_hWnd) == IDOK) {
		CString path;
		dlg.GetFilePath(path);
		SetDlgItemText(edit, path);
	}
	return 0;
}

LRESULT CCompareFilesDlg::OnSwap(WORD, WORD, HWND, BOOL&) {
	auto left = GetPath(IDC_LEFT), right = GetPath(IDC_RIGHT);
	SetDlgItemText(IDC_LEFT, right.c_str());
	SetDlgItemText(IDC_RIGHT, left.c_str());
	return 0;
}
