#pragma once

#include "resource.h"
#include "GitHubUrl.h"

// File > Open from GitHub: a pull request's, commit's or compare's link (or owner/repo#123), from the clipboard if it
// has one, else the last one opened.
class COpenGitHubDlg : public CDialogImpl<COpenGitHubDlg> {
public:
	enum { IDD = IDD_OPENGITHUB };

	std::wstring Url;		// in: to start with; out: what was typed
	GitHubTarget Target;	// out

	BEGIN_MSG_MAP(COpenGitHubDlg)
		MESSAGE_HANDLER(WM_INITDIALOG, OnInitDialog)
		COMMAND_ID_HANDLER(IDOK, OnOK)
		COMMAND_ID_HANDLER(IDCANCEL, OnCancel)
		COMMAND_HANDLER(IDC_URL, EN_CHANGE, OnChange)
	END_MSG_MAP()

private:
	LRESULT OnInitDialog(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnOK(WORD, WORD, HWND, BOOL&);
	LRESULT OnCancel(WORD, WORD, HWND, BOOL&);
	LRESULT OnChange(WORD, WORD, HWND, BOOL&);
};

// Options > GitHub: the API's URL for github.com, and a host's token in the Credential Manager (saved or removed here;
// without one, the GitHub CLI's is used).
class CGitHubSettingsDlg : public CDialogImpl<CGitHubSettingsDlg> {
public:
	enum { IDD = IDD_GITHUBSETTINGS };

	BEGIN_MSG_MAP(CGitHubSettingsDlg)
		MESSAGE_HANDLER(WM_INITDIALOG, OnInitDialog)
		COMMAND_ID_HANDLER(IDOK, OnOK)
		COMMAND_ID_HANDLER(IDCANCEL, OnCancel)
		COMMAND_ID_HANDLER(IDC_REMOVETOKEN, OnRemoveToken)
		COMMAND_HANDLER(IDC_HOST, EN_CHANGE, OnHostChange)
	END_MSG_MAP()

private:
	LRESULT OnInitDialog(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnOK(WORD, WORD, HWND, BOOL&);
	LRESULT OnCancel(WORD, WORD, HWND, BOOL&);
	LRESULT OnRemoveToken(WORD, WORD, HWND, BOOL&);
	LRESULT OnHostChange(WORD, WORD, HWND, BOOL&);

	std::wstring GetText(UINT id) const;
	void UpdateTokenStatus();
};
