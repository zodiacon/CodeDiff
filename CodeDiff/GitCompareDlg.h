#pragma once

#include "resource.h"

// File > Compare Git Changes: a repository (a folder in it), the base commit (HEAD) and what to compare it with (a
// commit, or nothing for the working tree).
class CGitCompareDlg : public CDialogImpl<CGitCompareDlg> {
public:
	enum { IDD = IDD_GITCOMPARE };

	std::wstring Folder, Base{ L"HEAD" }, Head;

	BEGIN_MSG_MAP(CGitCompareDlg)
		MESSAGE_HANDLER(WM_INITDIALOG, OnInitDialog)
		COMMAND_ID_HANDLER(IDOK, OnOK)
		COMMAND_ID_HANDLER(IDCANCEL, OnCancel)
		COMMAND_ID_HANDLER(IDC_BROWSE_REPO, OnBrowse)
		COMMAND_HANDLER(IDC_REPO, EN_CHANGE, OnChange)
	END_MSG_MAP()

private:
	LRESULT OnInitDialog(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnOK(WORD, WORD, HWND, BOOL&);
	LRESULT OnCancel(WORD, WORD, HWND, BOOL&);
	LRESULT OnBrowse(WORD, WORD, HWND, BOOL&);
	LRESULT OnChange(WORD, WORD, HWND, BOOL&);

	std::wstring GetText(UINT id) const;
};
