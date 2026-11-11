#include "pch.h"
#include "resource.h"
#include "CompareView.h"
#include "AppSettings.h"

void CCompareView::OnFinalMessage(HWND) {
	delete this;
}

LRESULT CCompareView::OnCreate(UINT, WPARAM, LPARAM, BOOL&) {
	m_Diff.Create(m_hWnd, rcDefault, nullptr, WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_CLIPCHILDREN);
	ApplySettings();
	return 0;
}

LRESULT CCompareView::OnSize(UINT, WPARAM, LPARAM lParam, BOOL&) {
	if (m_Diff)
		m_Diff.MoveWindow(0, 0, GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
	return 0;
}

LRESULT CCompareView::OnSetFocus(UINT, WPARAM, LPARAM, BOOL&) {
	if (m_Diff)
		m_Diff.SetFocus();
	return 0;
}

LRESULT CCompareView::OnDiffContextMenu(int, LPNMHDR hdr, BOOL&) {
	auto nm = reinterpret_cast<NMDFVCONTEXTMENU*>(hdr);
	CMenu menu;
	menu.LoadMenu(IDR_CONTEXT);
	// the commands are the frame's, which applies them to the active view: this one
	GetTopLevelParent().SendMessage(WM_INITMENUPOPUP, (WPARAM)menu.GetSubMenu(0).m_hMenu, 0);
	menu.GetSubMenu(0).TrackPopupMenu(TPM_RIGHTBUTTON, nm->pt.x, nm->pt.y, GetTopLevelParent());
	return 0;
}

bool CCompareView::LoadSide(std::wstring const& path, std::wstring& text, TextEncoding& encoding, std::wstring& error) {
	std::string bytes;
	if (!TextDecoder::ReadFile(path.c_str(), bytes, error)) {
		error = path + L"\n\n" + error;
		return false;
	}
	auto decoded = TextDecoder::Decode(bytes);
	if (decoded.Binary) {
		error = path + L"\n\nis a binary file.";
		return false;
	}
	text = std::move(decoded.Text);
	encoding = decoded.Encoding;
	return true;
}

bool CCompareView::LoadFiles(std::wstring const& left, std::wstring const& right, std::wstring& error) {
	std::wstring texts[2];
	TextEncoding encodings[2];
	if (!LoadSide(left, texts[0], encodings[0], error) || !LoadSide(right, texts[1], encodings[1], error))
		return false;

	m_Sides[0] = { left, encodings[0] };
	m_Sides[1] = { right, encodings[1] };
	m_Diff.SetTitles(left.c_str(), right.c_str());
	m_Diff.SetTexts(texts[0].c_str(), texts[1].c_str(), (int)texts[0].size(), (int)texts[1].size());
	return true;
}

bool CCompareView::Reload(std::wstring& error) {
	if (m_Sides[0].Path.empty())
		return true;
	return LoadFiles(m_Sides[0].Path, m_Sides[1].Path, error);
}

bool CCompareView::Swap(std::wstring& error) {
	// read again rather than swap GetText's: that joins the lines with CR LF, losing a missing last line break
	return LoadFiles(m_Sides[1].Path, m_Sides[0].Path, error);
}

void CCompareView::ApplySettings() {
	auto& settings = AppSettings::Get();
	UINT options = 0;
	if (settings.IgnoreWhitespace())
		options |= DFVF_IGNORESPACECHANGE;
	if (settings.IgnoreCase())
		options |= DFVF_IGNORECASE;
	if (m_Diff.GetOptions() != options)
		m_Diff.SetOptions(options);
	m_Diff.SetLayout(settings.Unified() ? DFVL_UNIFIED : DFVL_SIDEBYSIDE);
	m_Diff.SetContextLines(settings.ContextLines());
	m_Diff.ShowLineNumbers(settings.LineNumbers());
	m_Diff.SetTabSize(settings.TabSize());
}

std::wstring CCompareView::GetTitle() const {
	auto left = ::PathFindFileNameW(m_Sides[0].Path.c_str()), right = ::PathFindFileNameW(m_Sides[1].Path.c_str());
	if (::_wcsicmp(left, right) == 0)
		return left;
	return std::format(L"{} ↔ {}", left, right);
}

std::wstring CCompareView::GetDescription() const {
	return m_Sides[0].Path + L"  ↔  " + m_Sides[1].Path;
}

std::wstring CCompareView::GetPatchName() const {
	std::wstring name = ::PathFindFileNameW(m_Sides[1].Path.c_str());
	return name.empty() ? L"changes.patch" : name + L".patch";
}

ATL::CString CCompareView::GetUnifiedDiff() const {
	// as git names them: a/ and b/ and the file names (paths with drive letters mean little to a patch tool)
	auto left = std::wstring(L"a/") + ::PathFindFileNameW(m_Sides[0].Path.c_str());
	auto right = std::wstring(L"b/") + ::PathFindFileNameW(m_Sides[1].Path.c_str());
	return m_Diff.GetUnifiedDiff(3, left.c_str(), right.c_str());
}
