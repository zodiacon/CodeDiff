#include "pch.h"
#include "OptionsDlg.h"
#include "AppSettings.h"
#include "FileAssociation.h"

namespace {
	std::wstring GetExePath() {
		WCHAR path[MAX_PATH * 2];
		auto len = ::GetModuleFileNameW(nullptr, path, _countof(path));
		return std::wstring(path, len);
	}

	constexpr int MinTabSize = 1, MaxTabSize = 16;
	constexpr int MinFontSize = 6, MaxFontSize = 72;
}

LRESULT COptionsDlg::OnInitDialog(UINT, WPARAM, LPARAM, BOOL&) {
	auto& settings = AppSettings::Get();
	m_FontName = settings.FontName();
	m_FontSize = std::clamp(settings.FontSize(), MinFontSize, MaxFontSize);
	m_FontWeight = settings.FontWeight();
	m_FontItalic = settings.FontItalic();
	ShowFont();

	CUpDownCtrl spin(GetDlgItem(IDC_TABSPIN));
	spin.SetRange(MinTabSize, MaxTabSize);
	spin.SetPos(std::clamp(settings.TabSize(), MinTabSize, MaxTabSize));
	SetDlgItemText(IDC_IGNORE, settings.FolderIgnore().c_str());
	m_Associated = FileAssociation::IsRegistered(GetExePath());
	CheckDlgButton(IDC_ASSOCIATE, m_Associated ? BST_CHECKED : BST_UNCHECKED);
	CenterWindow(GetParent());
	return TRUE;
}

void COptionsDlg::ShowFont() {
	std::wstring style;
	if (m_FontWeight >= FW_BOLD)
		style = L", bold";
	if (m_FontItalic)
		style += L", italic";
	SetDlgItemText(IDC_FONTNAME, std::format(L"{}, {} pt{}", m_FontName, m_FontSize, style).c_str());

	LOGFONTW lf{};
	lf.lfHeight = -::MulDiv(m_FontSize, DpiHelper::GetDpi(m_hWnd), 72);
	lf.lfWeight = m_FontWeight;
	lf.lfItalic = m_FontItalic;
	lf.lfCharSet = DEFAULT_CHARSET;
	lf.lfPitchAndFamily = FIXED_PITCH | FF_MODERN;
	wcsncpy_s(lf.lfFaceName, m_FontName.c_str(), _TRUNCATE);
	CFont font;
	font.CreateFontIndirect(&lf);
	GetDlgItem(IDC_FONTSAMPLE).SetFont(font);
	if (!m_SampleFont.IsNull())
		m_SampleFont.DeleteObject();
	m_SampleFont.Attach(font.Detach());
	SetDlgItemText(IDC_FONTSAMPLE, L"if (x != 0) return items[i] * 2; // 0O 1lI");
}

LRESULT COptionsDlg::OnChooseFont(WORD, WORD, HWND, BOOL&) {
	// ChooseFont's sizes are at the screen DC's DPI
	CClientDC dc(m_hWnd);
	LOGFONTW lf{};
	lf.lfHeight = -::MulDiv(m_FontSize, dc.GetDeviceCaps(LOGPIXELSY), 72);
	lf.lfWeight = m_FontWeight;
	lf.lfItalic = m_FontItalic;
	lf.lfCharSet = DEFAULT_CHARSET;
	wcsncpy_s(lf.lfFaceName, m_FontName.c_str(), _TRUNCATE);
	CHOOSEFONTW cf{ sizeof(cf) };
	cf.hwndOwner = m_hWnd;
	cf.lpLogFont = &lf;
	cf.Flags = CF_SCREENFONTS | CF_INITTOLOGFONTSTRUCT | CF_NOVERTFONTS | CF_LIMITSIZE;
	cf.nSizeMin = MinFontSize;
	cf.nSizeMax = MaxFontSize;
	if (!::ChooseFontW(&cf))
		return 0;
	m_FontName = lf.lfFaceName;
	m_FontSize = std::clamp((cf.iPointSize + 5) / 10, MinFontSize, MaxFontSize);
	m_FontWeight = lf.lfWeight;
	m_FontItalic = lf.lfItalic != 0;
	ShowFont();
	return 0;
}

LRESULT COptionsDlg::OnDefaultFont(WORD, WORD, HWND, BOOL&) {
	m_FontName = L"Consolas";
	m_FontSize = 10;
	m_FontWeight = FW_NORMAL;
	m_FontItalic = false;
	ShowFont();
	return 0;
}

LRESULT COptionsDlg::OnOK(WORD, WORD, HWND, BOOL&) {
	BOOL ok = FALSE;
	int tabSize = (int)GetDlgItemInt(IDC_TABSIZE, &ok, FALSE);
	if (!ok || tabSize < MinTabSize || tabSize > MaxTabSize) {
		AtlMessageBox(m_hWnd, std::format(L"The tab size is a number from {} to {}.", MinTabSize, MaxTabSize).c_str(), IDS_TITLE, MB_ICONWARNING);
		GotoDlgCtrl(GetDlgItem(IDC_TABSIZE));
		return 0;
	}
	CString ignore;
	GetDlgItemText(IDC_IGNORE, ignore);
	ignore.Trim();

	bool associate = IsDlgButtonChecked(IDC_ASSOCIATE) == BST_CHECKED;
	if (associate != m_Associated) {
		bool ok = associate ? FileAssociation::Register(GetExePath()) : FileAssociation::Unregister();
		if (!ok)
			AtlMessageBox(m_hWnd, L"Explorer's \"Open with\" for .diff and .patch files couldn't be changed.", IDS_TITLE, MB_ICONWARNING);
	}

	auto& settings = AppSettings::Get();
	settings.FontName(m_FontName);
	settings.FontSize(m_FontSize);
	settings.FontWeight(m_FontWeight);
	settings.FontItalic(m_FontItalic);
	settings.TabSize(tabSize);
	settings.FolderIgnore(std::wstring(ignore));
	EndDialog(IDOK);
	return 0;
}

LRESULT COptionsDlg::OnCancel(WORD, WORD, HWND, BOOL&) {
	EndDialog(IDCANCEL);
	return 0;
}
