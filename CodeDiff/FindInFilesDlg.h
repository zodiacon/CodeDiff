#pragma once

#include "resource.h"
#include "FindInFiles.h"

// Edit > Find in Files: what to look for, how, and on which sides. Options: in, as the last search left them (the
// text the selection's, if there's one on a line); out, what was asked.
class CFindInFilesDlg : public CDialogImpl<CFindInFilesDlg> {
public:
	enum { IDD = IDD_FINDINFILES };

	FindOptions Options;

	BEGIN_MSG_MAP(CFindInFilesDlg)
		MESSAGE_HANDLER(WM_INITDIALOG, OnInitDialog)
		COMMAND_ID_HANDLER(IDOK, OnOK)
		COMMAND_ID_HANDLER(IDCANCEL, OnCancel)
		COMMAND_HANDLER(IDC_FINDTEXT, EN_CHANGE, OnChange)
	END_MSG_MAP()

private:
	LRESULT OnInitDialog(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnOK(WORD, WORD, HWND, BOOL&);
	LRESULT OnCancel(WORD, WORD, HWND, BOOL&);
	LRESULT OnChange(WORD, WORD, HWND, BOOL&);
};
