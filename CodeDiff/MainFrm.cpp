// MainFrm.cpp : implementation of the CMainFrame class
//
/////////////////////////////////////////////////////////////////////////////

#include "pch.h"
#include "MainFrm.h"
#include "AboutDlg.h"
#include "AppSettings.h"
#include "CompareView.h"
#include "CompareFilesDlg.h"
#include <ClipboardHelper.h>

namespace {
	const ToolBarButtonInfo s_ToolBarButtons[] = {
		{ ID_FILE_COMPARE, IDI_OPEN },
		{ ID_FILE_RELOAD, IDI_REFRESH },
		{ ID_FILE_SAVEPATCH, IDI_SAVE },
		{ 0 },
		{ ID_EDIT_COPY, IDI_COPY },
		{ 0 },
		{ ID_VIEW_PREVCHANGE, IDI_PREV },
		{ ID_VIEW_NEXTCHANGE, IDI_NEXT },
		{ 0 },
		{ ID_VIEW_TOGGLELAYOUT, IDI_UNIFIED, BTNS_CHECK },
		{ ID_VIEW_IGNOREWHITESPACE, IDI_WHITESPACE, BTNS_CHECK },
	};
	const int ToolBarIconSize = 24;	// at 96 DPI

	int s_Panes[] = { ID_DEFAULT_PANE, ID_PANE_CHANGE, ID_PANE_LINES, ID_PANE_ENCODING };

	// the commands that need a comparison to act on
	const UINT s_ViewCommands[] = {
		ID_FILE_RELOAD, ID_FILE_SAVEPATCH, ID_EDIT_COPY, ID_EDIT_COPYDIFF, ID_VIEW_EXPANDALL,
		ID_VIEW_NEXTCHANGE, ID_VIEW_PREVCHANGE, ID_VIEW_SWAP, ID_WINDOW_CLOSE, ID_WINDOW_CLOSE_ALL,
	};

	void ShowError(HWND hWnd, std::wstring const& text) {
		AtlMessageBox(hWnd, text.c_str(), IDS_TITLE, MB_ICONERROR);
	}
}

BOOL CMainFrame::PreTranslateMessage(MSG* pMsg) {
	if (CFrameWindowImpl<CMainFrame>::PreTranslateMessage(pMsg))
		return TRUE;

	return m_Tabs.PreTranslateMessage(pMsg);
}

BOOL CMainFrame::OnIdle() {
	auto view = GetActiveView();
	for (auto id : s_ViewCommands)
		UIEnable(id, view != nullptr);
	if (view) {
		auto& diff = view->Diff();
		UIEnable(ID_EDIT_COPY, true);	// nothing selected: the caret's line
		UIEnable(ID_VIEW_NEXTCHANGE, diff.GetChangeCount() > 0);
		UIEnable(ID_VIEW_PREVCHANGE, diff.GetChangeCount() > 0);
		UIEnable(ID_FILE_SAVEPATCH, diff.GetChangeCount() > 0);
		UIEnable(ID_EDIT_COPYDIFF, diff.GetChangeCount() > 0);
	}
	UpdateStatus();
	UIUpdateToolBar();
	return FALSE;
}

LRESULT CMainFrame::OnCreate(UINT, WPARAM, LPARAM, BOOL&) {
	InitToolBar();
	InitStatusBar();

	m_hWndClient = m_Tabs.Create(m_hWnd, rcDefault, nullptr, WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_CLIPCHILDREN, WS_EX_CLIENTEDGE);

	UIAddMenu(GetMenu());
	InitMenu(GetMenu());

	auto& settings = AppSettings::Get();
	ShowToolBar(settings.ToolBar());
	ShowStatusBar(settings.StatusBar());
	UISetCheck(ID_OPTIONS_DARKMODE, settings.DarkMode());
	SetDarkMode(settings.DarkMode());
	UpdateViewChecks();

	DragAcceptFiles();

	CMessageLoop* pLoop = _Module.GetMessageLoop();
	ATLASSERT(pLoop != nullptr);
	pLoop->AddMessageFilter(this);
	pLoop->AddIdleHandler(this);

	return 0;
}

LRESULT CMainFrame::OnDestroy(UINT, WPARAM, LPARAM, BOOL& bHandled) {
	auto& settings = AppSettings::Get();
	settings.SaveWindowPosition(m_hWnd, AppSettings::MainWindowPlacement);
	settings.Save();

	CMessageLoop* pLoop = _Module.GetMessageLoop();
	ATLASSERT(pLoop != nullptr);
	pLoop->RemoveMessageFilter(this);
	pLoop->RemoveIdleHandler(this);

	bHandled = FALSE;
	return 1;
}

void CMainFrame::InitToolBar() {
	CreateSimpleReBar(ATL_SIMPLE_REBAR_NOBORDER_STYLE);
	// the button images' size is at 96 DPI, scaled to the frame's
	m_ToolBar = ToolbarHelper::CreateAndInitToolBar(m_hWnd, s_ToolBarButtons, _countof(s_ToolBarButtons), ToolBarIconSize);
	AddSimpleReBarBand(m_ToolBar);
	UIAddToolBar(m_ToolBar);
}

void CMainFrame::InitStatusBar() {
	CreateSimpleStatusBar();
	m_StatusBar.SubclassWindow(m_hWndStatusBar);
	m_StatusBar.SetPanes(s_Panes, _countof(s_Panes), false);
	for (auto& text : m_StatusTexts)
		text = L"\x1";	// none yet: set on the first idle
}

void CMainFrame::InitMenu(HMENU hMenu) {
	const MenuItemData commands[] = {
		{ ID_FILE_COMPARE, IDI_OPEN },
		{ ID_FILE_RELOAD, IDI_REFRESH },
		{ ID_FILE_SAVEPATCH, IDI_SAVE },
		{ ID_EDIT_COPY, IDI_COPY },
		{ ID_VIEW_NEXTCHANGE, IDI_NEXT },
		{ ID_VIEW_PREVCHANGE, IDI_PREV },
		{ ID_VIEW_UNIFIED, IDI_UNIFIED },
		{ ID_VIEW_IGNOREWHITESPACE, IDI_WHITESPACE },
	};
	WTLHelper::InitMenu(hMenu, commands, _countof(commands), DpiHelper::SmallIconSize(m_hWnd));
}

LRESULT CMainFrame::OnDpiChanged(UINT, WPARAM, LPARAM lParam, BOOL&) {
	auto rc = reinterpret_cast<RECT*>(lParam);
	SetWindowPos(nullptr, rc, SWP_NOZORDER | SWP_NOACTIVATE);
	ToolbarHelper::UpdateToolBarImages(m_ToolBar, s_ToolBarButtons, _countof(s_ToolBarButtons), ToolBarIconSize);
	m_ToolBar.AutoSize();
	InitMenu(GetMenu());
	UpdateLayout();
	return 0;
}

void CMainFrame::ShowToolBar(bool show) {
	// m_hWndToolBar is the rebar hosting the toolbar
	::ShowWindow(m_hWndToolBar, show ? SW_SHOWNOACTIVATE : SW_HIDE);
	UISetCheck(ID_VIEW_TOOLBAR, show);
	UpdateLayout();
}

void CMainFrame::ShowStatusBar(bool show) {
	::ShowWindow(m_hWndStatusBar, show ? SW_SHOWNOACTIVATE : SW_HIDE);
	UISetCheck(ID_VIEW_STATUS_BAR, show);
	UpdateLayout();
}

void CMainFrame::SetDarkMode(bool dark) {
	WTLHelper::SwitchToMode(dark ? DarkModeKind::Dark : DarkModeKind::Light, m_hWnd);

	// menu icon bitmaps are drawn on the current menu background, so rebuild them for the new mode
	InitMenu(GetMenu());

	CStatusBarCtrl(m_hWndStatusBar).SetBkColor(dark ? DarkMode::getBackgroundColor() : CLR_DEFAULT);

	::EnumThreadWindows(::GetCurrentThreadId(), [](auto h, auto) {
		::RedrawWindow(h, nullptr, nullptr, RDW_ERASENOW | RDW_INTERNALPAINT | RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
		return TRUE;
		}, 0);

	DrawMenuBar();
}

CCompareView* CMainFrame::GetActiveView() const {
	int page = m_Tabs.GetActivePage();
	return page < 0 ? nullptr : static_cast<CCompareView*>(m_Tabs.GetPageData(page));
}

void CMainFrame::ApplySettingsToViews() {
	for (int i = 0; i < m_Tabs.GetPageCount(); i++)
		static_cast<CCompareView*>(m_Tabs.GetPageData(i))->ApplySettings();
	UpdateViewChecks();
}

void CMainFrame::UpdateViewChecks() {
	auto& settings = AppSettings::Get();
	UISetCheck(ID_VIEW_SIDEBYSIDE, !settings.Unified());
	UISetCheck(ID_VIEW_UNIFIED, settings.Unified());
	UISetCheck(ID_VIEW_TOGGLELAYOUT, settings.Unified());
	UISetCheck(ID_VIEW_IGNOREWHITESPACE, settings.IgnoreWhitespace());
	UISetCheck(ID_VIEW_IGNORECASE, settings.IgnoreCase());
	UISetCheck(ID_VIEW_LINENUMBERS, settings.LineNumbers());
	auto context = settings.ContextLines();
	UISetCheck(ID_CONTEXT_3, context == 3);
	UISetCheck(ID_CONTEXT_10, context == 10);
	UISetCheck(ID_CONTEXT_ALL, context < 0);
}

void CMainFrame::UpdateStatus() {
	std::wstring texts[4], title = L"CodeDiff";
	if (auto view = GetActiveView()) {
		auto& diff = view->Diff();
		DFVINFO info{};
		diff.GetInfo(&info);
		texts[0] = view->GetDescription();
		if (diff.IsComparing())
			texts[1] = L"Comparing...";
		else if (info.changes == 0)
			texts[1] = L"Identical";
		else if (auto current = diff.GetCurrentChange(); current >= 0)
			texts[1] = std::format(L"Change {} of {}", current + 1, info.changes);
		else
			texts[1] = std::format(L"{} change{}", info.changes, info.changes == 1 ? L"" : L"s");
		texts[2] = std::format(L"+{} -{}", info.inserted, info.deleted);
		auto left = view->GetSide(false).Encoding, right = view->GetSide(true).Encoding;
		texts[3] = left == right ? TextDecoder::EncodingName(left)
			: std::format(L"{} -> {}", TextDecoder::EncodingName(left), TextDecoder::EncodingName(right));
		title = view->GetTitle() + L" - CodeDiff";
	}
	else {
		texts[0] = L"Ready";
	}
	for (int i = 0; i < 4; i++) {
		if (texts[i] != m_StatusTexts[i]) {
			m_StatusTexts[i] = texts[i];
			m_StatusBar.SetPaneText(s_Panes[i], texts[i].c_str());
		}
	}
	if (title != m_Title) {
		m_Title = title;
		SetWindowText(title.c_str());
	}
}

bool CMainFrame::CompareFiles(std::wstring const& left, std::wstring const& right) {
	auto view = new CCompareView;
	if (!view->Create(m_Tabs, rcDefault, nullptr, WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_CLIPCHILDREN)) {
		delete view;
		return false;
	}
	std::wstring error;
	CWaitCursor wait;
	if (!view->LoadFiles(left, right, error)) {
		view->DestroyWindow();	// deletes it
		ShowError(m_hWnd, error);
		return false;
	}
	m_Tabs.AddPage(view->m_hWnd, view->GetTitle().c_str(), -1, view);
	view->SetFocus();
	return true;
}

void CMainFrame::ShowCompareDialog(std::wstring const& left, std::wstring const& right) {
	CCompareFilesDlg dlg;
	dlg.Left = left;
	dlg.Right = right;
	if (dlg.DoModal(m_hWnd) == IDOK)
		CompareFiles(dlg.Left, dlg.Right);
}

void CMainFrame::ProcessCommandLine(PCWSTR) {
	int count = 0;
	auto args = ::CommandLineToArgvW(::GetCommandLineW(), &count);
	if (!args)
		return;
	if (count >= 3)
		CompareFiles(args[1], args[2]);
	else if (count == 2)
		ShowCompareDialog(args[1]);
	::LocalFree(args);
}

LRESULT CMainFrame::OnDropFiles(UINT, WPARAM wParam, LPARAM, BOOL&) {
	auto drop = reinterpret_cast<HDROP>(wParam);
	std::vector<std::wstring> files;
	auto count = ::DragQueryFile(drop, 0xFFFFFFFF, nullptr, 0);
	for (UINT i = 0; i < count; i++) {
		auto len = ::DragQueryFile(drop, i, nullptr, 0);
		std::wstring path(len, L'\0');
		::DragQueryFile(drop, i, path.data(), len + 1);
		files.push_back(std::move(path));
	}
	::DragFinish(drop);
	::SetForegroundWindow(m_hWnd);

	for (auto& file : files) {
		if (::PathIsDirectoryW(file.c_str())) {
			ShowError(m_hWnd, L"Comparing folders isn't supported yet.");
			return 0;
		}
	}
	// two files: compare them; one: the other is asked for
	if (files.size() >= 2)
		CompareFiles(files[0], files[1]);
	else if (files.size() == 1)
		ShowCompareDialog(files[0]);
	return 0;
}

LRESULT CMainFrame::OnPageActivated(int, LPNMHDR, BOOL& bHandled) {
	if (auto view = GetActiveView())
		view->SetFocus();
	bHandled = FALSE;
	return 0;
}

LRESULT CMainFrame::OnFileExit(WORD, WORD, HWND, BOOL&) {
	PostMessage(WM_CLOSE);
	return 0;
}

LRESULT CMainFrame::OnFileCompare(WORD, WORD, HWND, BOOL&) {
	// the active comparison's files to start from
	auto view = GetActiveView();
	ShowCompareDialog(view ? view->GetSide(false).Path : L"", view ? view->GetSide(true).Path : L"");
	return 0;
}

LRESULT CMainFrame::OnFileReload(WORD, WORD, HWND, BOOL&) {
	if (auto view = GetActiveView()) {
		std::wstring error;
		CWaitCursor wait;
		if (!view->Reload(error))
			ShowError(m_hWnd, error);
	}
	return 0;
}

LRESULT CMainFrame::OnFileSavePatch(WORD, WORD, HWND, BOOL&) {
	auto view = GetActiveView();
	if (!view)
		return 0;
	static const COMDLG_FILTERSPEC filters[] = {
		{ L"Patch Files (*.patch;*.diff)", L"*.patch;*.diff" },
		{ L"All Files", L"*.*" },
	};
	CShellFileSaveDialog dlg(view->GetPatchName().c_str(), FOS_OVERWRITEPROMPT | FOS_FORCEFILESYSTEM, L"patch", filters, _countof(filters));
	if (dlg.DoModal(m_hWnd) != IDOK)
		return 0;
	CString path;
	dlg.GetFilePath(path);

	CStringA utf8(CW2A(view->GetUnifiedDiff(), CP_UTF8));
	CAtlFile file;
	DWORD written = 0;
	if (FAILED(file.Create(path, GENERIC_WRITE, 0, CREATE_ALWAYS)) || FAILED(file.Write(utf8.GetString(), utf8.GetLength(), &written)))
		ShowError(m_hWnd, std::format(L"Failed to save {}\n\n{}", (PCWSTR)path, TextDecoder::ErrorMessage(::GetLastError())));
	return 0;
}

LRESULT CMainFrame::OnEditCopy(WORD, WORD, HWND, BOOL&) {
	if (auto view = GetActiveView())
		view->Diff().Copy();
	return 0;
}

LRESULT CMainFrame::OnEditCopyDiff(WORD, WORD, HWND, BOOL&) {
	if (auto view = GetActiveView())
		ClipboardHelper::CopyText(m_hWnd, view->GetUnifiedDiff());
	return 0;
}

LRESULT CMainFrame::OnViewLayout(WORD, WORD id, HWND, BOOL&) {
	auto& settings = AppSettings::Get();
	settings.Unified(id == ID_VIEW_TOGGLELAYOUT ? !settings.Unified() : id == ID_VIEW_UNIFIED);
	settings.Save();
	ApplySettingsToViews();
	return 0;
}

LRESULT CMainFrame::OnViewOption(WORD, WORD id, HWND, BOOL&) {
	auto& settings = AppSettings::Get();
	switch (id) {
		case ID_VIEW_IGNOREWHITESPACE: settings.IgnoreWhitespace(!settings.IgnoreWhitespace()); break;
		case ID_VIEW_IGNORECASE: settings.IgnoreCase(!settings.IgnoreCase()); break;
		case ID_VIEW_LINENUMBERS: settings.LineNumbers(!settings.LineNumbers()); break;
	}
	settings.Save();
	ApplySettingsToViews();
	return 0;
}

LRESULT CMainFrame::OnViewContext(WORD, WORD id, HWND, BOOL&) {
	auto& settings = AppSettings::Get();
	settings.ContextLines(id == ID_CONTEXT_3 ? 3 : id == ID_CONTEXT_10 ? 10 : DFV_ALLCONTEXT);
	settings.Save();
	ApplySettingsToViews();
	return 0;
}

LRESULT CMainFrame::OnViewExpandAll(WORD, WORD, HWND, BOOL&) {
	if (auto view = GetActiveView())
		view->Diff().ExpandAll();
	return 0;
}

LRESULT CMainFrame::OnViewNextChange(WORD, WORD id, HWND, BOOL&) {
	if (auto view = GetActiveView()) {
		if (!view->Diff().NextChange(id == ID_VIEW_NEXTCHANGE))
			::MessageBeep(MB_OK);
		view->Diff().SetFocus();
	}
	return 0;
}

LRESULT CMainFrame::OnViewSwap(WORD, WORD, HWND, BOOL&) {
	if (auto view = GetActiveView()) {
		std::wstring error;
		if (!view->Swap(error))
			ShowError(m_hWnd, error);
		m_Tabs.SetPageTitle(m_Tabs.GetActivePage(), view->GetTitle().c_str());
	}
	return 0;
}

LRESULT CMainFrame::OnViewToolBar(WORD, WORD, HWND, BOOL&) {
	bool show = !::IsWindowVisible(m_hWndToolBar);
	ShowToolBar(show);
	auto& settings = AppSettings::Get();
	settings.ToolBar(show);
	settings.Save();
	return 0;
}

LRESULT CMainFrame::OnViewStatusBar(WORD, WORD, HWND, BOOL&) {
	bool show = !::IsWindowVisible(m_hWndStatusBar);
	ShowStatusBar(show);
	auto& settings = AppSettings::Get();
	settings.StatusBar(show);
	settings.Save();
	return 0;
}

LRESULT CMainFrame::OnDarkMode(WORD, WORD id, HWND, BOOL&) {
	auto& settings = AppSettings::Get();
	bool dark = !settings.DarkMode();
	settings.DarkMode(dark);
	settings.Save();
	SetDarkMode(dark);
	UISetCheck(id, dark);
	return 0;
}

LRESULT CMainFrame::OnAppAbout(WORD, WORD, HWND, BOOL&) {
	CAboutDlg dlg;
	dlg.DoModal();
	return 0;
}

LRESULT CMainFrame::OnWindowClose(WORD, WORD, HWND, BOOL&) {
	int page = m_Tabs.GetActivePage();
	if (page >= 0)
		m_Tabs.RemovePage(page);
	else
		::MessageBeep((UINT)-1);
	return 0;
}

LRESULT CMainFrame::OnWindowCloseAll(WORD, WORD, HWND, BOOL&) {
	m_Tabs.RemoveAllPages();
	return 0;
}
