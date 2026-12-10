// aboutdlg.h : interface of the CAboutDlg class
//
/////////////////////////////////////////////////////////////////////////////

#pragma once

#include <DialogHelper.h>

// Help > About: the program's name, version, description and copyright, read from its version resource, and a link
// to the project on GitHub.
class CAboutDlg :
	public CDialogImpl<CAboutDlg>,
	public CDialogHelper<CAboutDlg> {
public:
	enum { IDD = IDD_ABOUTBOX };

	BEGIN_MSG_MAP(CAboutDlg)
		MESSAGE_HANDLER(WM_INITDIALOG, OnInitDialog)
		MESSAGE_HANDLER(WM_DPICHANGED, OnDpiChanged)
		NOTIFY_HANDLER(IDC_LINK, NM_CLICK, OnLink)
		NOTIFY_HANDLER(IDC_LINK, NM_RETURN, OnLink)
		COMMAND_ID_HANDLER(IDOK, OnCloseCmd)
		COMMAND_ID_HANDLER(IDCANCEL, OnCloseCmd)
		CHAIN_MSG_MAP(CDialogHelper<CAboutDlg>)
	END_MSG_MAP()

	LRESULT OnInitDialog(UINT /*uMsg*/, WPARAM /*wParam*/, LPARAM /*lParam*/, BOOL& /*bHandled*/);
	LRESULT OnDpiChanged(UINT /*uMsg*/, WPARAM /*wParam*/, LPARAM /*lParam*/, BOOL& bHandled);
	LRESULT OnCloseCmd(WORD /*wNotifyCode*/, WORD wID, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnLink(int, LPNMHDR hdr, BOOL&);

private:
	// the big icon and the title's font, in the sizes for the dialog's DPI
	void UpdateLook();

	CFont m_TitleFont;
};
