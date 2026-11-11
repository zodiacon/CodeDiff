#include "pch.h"
#include "GitCompareDlg.h"
#include "GitSource.h"

LRESULT CGitCompareDlg::OnInitDialog(UINT, WPARAM, LPARAM, BOOL&) {
	CenterWindow(GetParent());
	SetDlgItemText(IDC_REPO, Folder.c_str());
	SetDlgItemText(IDC_BASE, Base.c_str());
	SetDlgItemText(IDC_HEAD, Head.c_str());
	::SHAutoComplete(GetDlgItem(IDC_REPO), SHACF_FILESYS_DIRS);
	CEdit(GetDlgItem(IDC_HEAD)).SetCueBannerText(L"the working tree");
	BOOL handled;
	OnChange(0, 0, nullptr, handled);
	GotoDlgCtrl(GetDlgItem(IDC_REPO));
	return FALSE;
}

std::wstring CGitCompareDlg::GetText(UINT id) const {
	CString text;
	GetDlgItemText(id, text);
	text.Trim();
	text.Trim(L'"');
	return std::wstring(text);
}

LRESULT CGitCompareDlg::OnChange(WORD, WORD, HWND, BOOL&) {
	GetDlgItem(IDOK).EnableWindow(!GetText(IDC_REPO).empty());
	return 0;
}

LRESULT CGitCompareDlg::OnOK(WORD, WORD, HWND, BOOL&) {
	auto folder = GetText(IDC_REPO);
	if (!::PathIsDirectoryW(folder.c_str())) {
		AtlMessageBox(m_hWnd, std::format(L"Folder not found:\n{}", folder).c_str(), IDS_TITLE, MB_ICONWARNING);
		GotoDlgCtrl(GetDlgItem(IDC_REPO));
		return 0;
	}
	CWaitCursor wait;
	if (!GitSource::IsRepository(folder)) {
		AtlMessageBox(m_hWnd, std::format(L"Not in a git repository (or git isn't on the PATH):\n{}", folder).c_str(), IDS_TITLE, MB_ICONWARNING);
		GotoDlgCtrl(GetDlgItem(IDC_REPO));
		return 0;
	}
	Folder = folder;
	Base = GetText(IDC_BASE);
	if (Base.empty())
		Base = L"HEAD";
	Head = GetText(IDC_HEAD);
	EndDialog(IDOK);
	return 0;
}

LRESULT CGitCompareDlg::OnCancel(WORD, WORD, HWND, BOOL&) {
	EndDialog(IDCANCEL);
	return 0;
}

LRESULT CGitCompareDlg::OnBrowse(WORD, WORD, HWND, BOOL&) {
	CShellFileOpenDialog dlg(nullptr, FOS_FORCEFILESYSTEM | FOS_PICKFOLDERS | FOS_PATHMUSTEXIST);
	if (auto current = GetText(IDC_REPO); !current.empty()) {
		CComPtr<IShellItem> item;
		if (SUCCEEDED(::SHCreateItemFromParsingName(current.c_str(), nullptr, IID_PPV_ARGS(&item))))
			dlg.GetPtr()->SetFolder(item);
	}
	if (dlg.DoModal(m_hWnd) == IDOK) {
		CString path;
		dlg.GetFilePath(path);
		SetDlgItemText(IDC_REPO, path);
	}
	return 0;
}
