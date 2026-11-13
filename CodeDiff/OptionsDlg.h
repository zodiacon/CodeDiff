#pragma once

#include "resource.h"

// Options > General: the diff's font and tab size, and the names left out of folder comparisons. OK saves them to the
// settings; the frame applies them to the open views.
class COptionsDlg : public CDialogImpl<COptionsDlg> {
public:
	enum { IDD = IDD_OPTIONS };

	BEGIN_MSG_MAP(COptionsDlg)
		MESSAGE_HANDLER(WM_INITDIALOG, OnInitDialog)
		COMMAND_ID_HANDLER(IDOK, OnOK)
		COMMAND_ID_HANDLER(IDCANCEL, OnCancel)
		COMMAND_ID_HANDLER(IDC_CHOOSEFONT, OnChooseFont)
		COMMAND_ID_HANDLER(IDC_DEFAULTFONT, OnDefaultFont)
	END_MSG_MAP()

private:
	LRESULT OnInitDialog(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnOK(WORD, WORD, HWND, BOOL&);
	LRESULT OnCancel(WORD, WORD, HWND, BOOL&);
	LRESULT OnChooseFont(WORD, WORD, HWND, BOOL&);
	LRESULT OnDefaultFont(WORD, WORD, HWND, BOOL&);

	// the font's name and size in the dialog, and the sample in it
	void ShowFont();

	std::wstring m_FontName;
	int m_FontSize{ 10 };		// points
	int m_FontWeight{ FW_NORMAL };
	bool m_FontItalic{ false };
	CFont m_SampleFont;
	bool m_Associated{ false };	// as it was when the dialog opened
};
