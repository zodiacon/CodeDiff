// aboutdlg.cpp : implementation of the CAboutDlg class
//
/////////////////////////////////////////////////////////////////////////////

#include "pch.h"
#include "resource.h"

#include "aboutdlg.h"
#include <VersionResourceHelper.h>

namespace {
#if defined(_M_ARM64)
	PCWSTR const Platform = L"ARM64";
#elif defined(_M_X64)
	PCWSTR const Platform = L"x64";
#else
	PCWSTR const Platform = L"x86";
#endif

	int const TitlePoints = 15;
}

LRESULT CAboutDlg::OnInitDialog(UINT /*uMsg*/, WPARAM /*wParam*/, LPARAM /*lParam*/, BOOL& /*bHandled*/) {
	SetDialogIcon(IDR_MAINFRAME);

	VersionResourceHelper vh;
	auto name = vh.GetValue(L"ProductName");
	if (name.IsEmpty())
		name = L"CodeDiff";
	SetDlgItemText(IDC_APPNAME, name);
	SetDlgItemText(IDC_VERSION, L"Version " + vh.GetValue(L"ProductVersion") + L" (" + Platform + L")");
	SetDlgItemText(IDC_DESCRIPTION, vh.GetValue(L"FileDescription"));
	auto copyright = vh.GetValue(L"LegalCopyright");
	copyright.Replace(L"(C)", L"\x00A9 ");
	copyright.Replace(L"(c)", L"\x00A9 ");
	SetDlgItemText(IDC_COPYRIGHT, copyright);

	UpdateLook();
	CenterWindow(GetParent());
	GotoDlgCtrl(GetDlgItem(IDOK));	// not the link, the first tab stop, which would show highlighted
	return FALSE;
}

LRESULT CAboutDlg::OnDpiChanged(UINT, WPARAM, LPARAM, BOOL& bHandled) {
	// the dialog manager rescales the rest after this, in the default processing
	UpdateLook();
	bHandled = FALSE;
	return 0;
}

void CAboutDlg::UpdateLook() {
	auto dpi = DpiHelper::GetDpi(m_hWnd);

	if (!m_TitleFont.IsNull())
		m_TitleFont.DeleteObject();
	LOGFONT lf{};
	lf.lfHeight = -::MulDiv(TitlePoints, dpi, 72);
	lf.lfWeight = FW_SEMIBOLD;
	lf.lfQuality = CLEARTYPE_QUALITY;
	wcscpy_s(lf.lfFaceName, L"Segoe UI");
	m_TitleFont.CreateFontIndirect(&lf);
	GetDlgItem(IDC_APPNAME).SetFont(m_TitleFont);

	// the icon is drawn at its own size, centered in its frame: as big as fits, up to 48 pixels at 96 DPI
	CStatic icon(GetDlgItem(IDC_APPICON));
	CRect rc;
	icon.GetWindowRect(&rc);
	int size = std::min({ (int)rc.Width(), (int)rc.Height(), DpiHelper::Scale(48, dpi) });
	icon.SetIcon(IconHelper::LoadCached(IDR_MAINFRAME, size));
}

LRESULT CAboutDlg::OnCloseCmd(WORD /*wNotifyCode*/, WORD wID, HWND /*hWndCtl*/, BOOL& /*bHandled*/) {
	EndDialog(wID);
	return 0;
}

LRESULT CAboutDlg::OnLink(int, LPNMHDR hdr, BOOL&) {
	auto link = reinterpret_cast<PNMLINK>(hdr);
	::ShellExecute(m_hWnd, L"open", link->item.szUrl, nullptr, nullptr, SW_SHOWNORMAL);
	return 0;
}
