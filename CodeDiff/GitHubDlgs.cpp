#include "pch.h"
#include "GitHubDlgs.h"
#include "TokenStore.h"
#include "AppSettings.h"

namespace {
	std::wstring GetClipboardText(HWND hWnd) {
		std::wstring text;
		if (!::IsClipboardFormatAvailable(CF_UNICODETEXT) || !::OpenClipboard(hWnd))
			return text;
		if (auto data = ::GetClipboardData(CF_UNICODETEXT)) {
			if (auto p = static_cast<PCWSTR>(::GlobalLock(data))) {
				text.assign(p, wcsnlen(p, 4096));
				::GlobalUnlock(data);
			}
		}
		::CloseClipboard();
		return text;
	}
}

//
// COpenGitHubDlg
//

LRESULT COpenGitHubDlg::OnInitDialog(UINT, WPARAM, LPARAM, BOOL&) {
	CenterWindow(GetParent());
	// a link just copied is the likely one
	auto clipboard = GetClipboardText(m_hWnd);
	if (GitHubUrl::Parse(clipboard))
		Url = clipboard;
	SetDlgItemText(IDC_URL, Url.c_str());
	CEdit(GetDlgItem(IDC_URL)).SetSel(0, -1);
	BOOL handled;
	OnChange(0, 0, nullptr, handled);
	GotoDlgCtrl(GetDlgItem(IDC_URL));
	return FALSE;
}

LRESULT COpenGitHubDlg::OnChange(WORD, WORD, HWND, BOOL&) {
	CString text;
	GetDlgItemText(IDC_URL, text);
	auto target = GitHubUrl::Parse((PCWSTR)text);
	GetDlgItem(IDOK).EnableWindow(target.has_value());
	SetDlgItemText(IDC_URL_INFO, target ? target->ToString().c_str() : text.IsEmpty() ? L"" : L"Not a pull request, commit or compare link");
	return 0;
}

LRESULT COpenGitHubDlg::OnOK(WORD, WORD, HWND, BOOL&) {
	CString text;
	GetDlgItemText(IDC_URL, text);
	auto target = GitHubUrl::Parse((PCWSTR)text);
	if (!target)
		return 0;
	Url = text.Trim();
	Target = *target;
	EndDialog(IDOK);
	return 0;
}

LRESULT COpenGitHubDlg::OnCancel(WORD, WORD, HWND, BOOL&) {
	EndDialog(IDCANCEL);
	return 0;
}

//
// CGitHubSettingsDlg
//

LRESULT CGitHubSettingsDlg::OnInitDialog(UINT, WPARAM, LPARAM, BOOL&) {
	CenterWindow(GetParent());
	SetDlgItemText(IDC_APIURL, AppSettings::Get().GitHubApiUrl().c_str());
	SetDlgItemText(IDC_HOST, L"github.com");
	CEdit(GetDlgItem(IDC_TOKEN)).SetCueBannerText(L"ghp_... or github_pat_...");
	UpdateTokenStatus();
	return TRUE;
}

std::wstring CGitHubSettingsDlg::GetText(UINT id) const {
	CString text;
	GetDlgItemText(id, text);
	text.Trim();
	return std::wstring(text);
}

void CGitHubSettingsDlg::UpdateTokenStatus() {
	auto host = GetText(IDC_HOST);
	bool saved = !host.empty() && TokenStore::HasSaved(host);
	SetDlgItemText(IDC_TOKENSTATUS, saved ? L"A token is saved in the Credential Manager for this host."
		: L"No token saved for this host: the GitHub CLI's is used if you're logged in (gh auth login).");
	GetDlgItem(IDC_REMOVETOKEN).EnableWindow(saved);
}

LRESULT CGitHubSettingsDlg::OnHostChange(WORD, WORD, HWND, BOOL&) {
	UpdateTokenStatus();
	return 0;
}

LRESULT CGitHubSettingsDlg::OnRemoveToken(WORD, WORD, HWND, BOOL&) {
	auto host = GetText(IDC_HOST);
	if (!TokenStore::Remove(host))
		AtlMessageBox(m_hWnd, L"The token couldn't be removed.", IDS_TITLE, MB_ICONERROR);
	UpdateTokenStatus();
	return 0;
}

LRESULT CGitHubSettingsDlg::OnOK(WORD, WORD, HWND, BOOL&) {
	auto url = GetText(IDC_APIURL);
	if (url.empty())
		url = L"https://api.github.com";
	if (!url.starts_with(L"https://") && !url.starts_with(L"http://")) {
		AtlMessageBox(m_hWnd, L"The API URL starts with https://", IDS_TITLE, MB_ICONWARNING);
		GotoDlgCtrl(GetDlgItem(IDC_APIURL));
		return 0;
	}
	auto host = GetText(IDC_HOST);
	auto token = GetText(IDC_TOKEN);
	if (!token.empty()) {
		std::wstring error;
		bool saved = !host.empty() && TokenStore::Save(host, token, error);
		::SecureZeroMemory(token.data(), token.size() * sizeof(WCHAR));
		SetDlgItemText(IDC_TOKEN, L"");
		if (!saved) {
			AtlMessageBox(m_hWnd, (L"The token couldn't be saved.\n\n" + error).c_str(), IDS_TITLE, MB_ICONERROR);
			return 0;
		}
	}
	auto& settings = AppSettings::Get();
	settings.GitHubApiUrl(url);
	settings.Save();
	EndDialog(IDOK);
	return 0;
}

LRESULT CGitHubSettingsDlg::OnCancel(WORD, WORD, HWND, BOOL&) {
	EndDialog(IDCANCEL);
	return 0;
}
