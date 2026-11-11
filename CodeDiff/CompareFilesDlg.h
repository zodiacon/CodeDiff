#pragma once

#include "resource.h"

// File > Compare Files or Compare Folders: the two paths, typed (with autocompletion), browsed for, or given (a dropped one)
class CCompareFilesDlg : public CDialogImpl<CCompareFilesDlg> {
public:
	enum { IDD = IDD_COMPAREFILES };

	std::wstring Left, Right;
	bool Folders{ false };

	BEGIN_MSG_MAP(CCompareFilesDlg)
		MESSAGE_HANDLER(WM_INITDIALOG, OnInitDialog)
		COMMAND_ID_HANDLER(IDOK, OnOK)
		COMMAND_ID_HANDLER(IDCANCEL, OnCancel)
		COMMAND_ID_HANDLER(IDC_BROWSE_LEFT, OnBrowse)
		COMMAND_ID_HANDLER(IDC_BROWSE_RIGHT, OnBrowse)
		COMMAND_ID_HANDLER(IDC_SWAP, OnSwap)
		COMMAND_CODE_HANDLER(EN_CHANGE, OnChange)
	END_MSG_MAP()

private:
	LRESULT OnInitDialog(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnOK(WORD, WORD, HWND, BOOL&);
	LRESULT OnCancel(WORD, WORD, HWND, BOOL&);
	LRESULT OnBrowse(WORD, WORD, HWND, BOOL&);
	LRESULT OnSwap(WORD, WORD, HWND, BOOL&);
	LRESULT OnChange(WORD, WORD, HWND, BOOL&);

	std::wstring GetPath(UINT id) const;
	void UpdateOK();
};
