// MainFrm.cpp : implementation of the CMainFrame class
//
/////////////////////////////////////////////////////////////////////////////

#include "pch.h"
#include "MainFrm.h"
#include "AboutDlg.h"
#include "AppSettings.h"
#include "CompareView.h"
#include "CompareFilesDlg.h"
#include "LocalSources.h"
#include "GitHubSource.h"
#include "GitHubClient.h"
#include "GitHubDlgs.h"
#include "GitSource.h"
#include "GitCompareDlg.h"
#include "Patch.h"
#include "OptionsDlg.h"
#include "PatchSource.h"
#include "FindInFilesDlg.h"
#include <ClipboardHelper.h>

namespace {
	const ToolBarButtonInfo s_ToolBarButtons[] = {
		{ ID_FILE_COMPARE, IDI_OPEN },
		{ ID_FILE_COMPAREFOLDERS, IDI_FOLDERS },
		{ ID_FILE_OPENGITHUB, IDI_GITHUB },
		{ ID_FILE_RELOAD, IDI_REFRESH },
		{ ID_FILE_SAVE, IDI_SAVE },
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

	int s_Panes[] = { ID_DEFAULT_PANE, ID_PANE_FILE, ID_PANE_CHANGE, ID_PANE_LINES, ID_PANE_ENCODING, ID_PANE_RATE };
	// the view's text for each pane; -1: the frame's (the GitHub rate limit)
	const int s_PaneTexts[] = { CCompareView::StatusDescription, CCompareView::StatusFile, CCompareView::StatusChange,
		CCompareView::StatusLines, CCompareView::StatusEncoding, -1 };
	static_assert(_countof(s_Panes) == _countof(s_PaneTexts));

	// the commands that need a comparison to act on
	const UINT s_ViewCommands[] = {
		ID_FILE_RELOAD, ID_FILE_SAVEPATCH, ID_EDIT_COPY, ID_EDIT_COPYDIFF, ID_VIEW_EXPANDALL,
		ID_VIEW_NEXTCHANGE, ID_VIEW_PREVCHANGE, ID_VIEW_NEXTFILE, ID_VIEW_PREVFILE, ID_VIEW_NEXTCOMMENT, ID_VIEW_PREVCOMMENT, ID_EDIT_ADDCOMMENT, ID_EDIT_SUBMITREVIEW, ID_EDIT_FIND, ID_EDIT_FINDNEXT, ID_EDIT_FINDPREV, ID_EDIT_FINDINFILES, ID_EDIT_NEXTRESULT, ID_EDIT_PREVRESULT, ID_VIEW_FILTERFILES, ID_FILE_SAVE, ID_EDIT_UNDO, ID_EDIT_MERGETORIGHT, ID_EDIT_MERGETOLEFT, ID_FILE_SAVEALLPATCH, ID_EDIT_COPYALLDIFF, ID_VIEW_SWAP, ID_WINDOW_CLOSE,
		ID_WINDOW_CLOSE_ALL,
	};

	void ShowError(HWND hWnd, std::wstring const& text) {
		AtlMessageBox(hWnd, text.c_str(), IDS_TITLE, MB_ICONERROR);
	}
}

BOOL CMainFrame::PreTranslateMessage(MSG* pMsg) {
	// the Find dialog's keys (Tab, Enter, Esc) are its own
	if (m_FindDialog && ::IsDialogMessageW(m_FindDialog, pMsg))
		return TRUE;
	// typing in a comment's box: the keys are the box's (Ctrl+C, Ctrl+Z, F7...), not the menu's shortcuts
	if (pMsg->message >= WM_KEYFIRST && pMsg->message <= WM_KEYLAST) {
		// an edit control, or a superclass of one (ATL's contained windows register "ATL:Edit"-like names)
		WCHAR name[64];
		auto focus = ::GetFocus();
		if (focus && IsChild(focus) && ::GetClassNameW(focus, name, _countof(name)) && ::StrStrIW(name, L"Edit"))
			return FALSE;
	}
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
		bool changes = view->HasFile() && diff.GetChangeCount() > 0;
		UIEnable(ID_VIEW_NEXTCHANGE, changes);
		UIEnable(ID_VIEW_PREVCHANGE, changes);
		UIEnable(ID_FILE_SAVEPATCH, changes);
		UIEnable(ID_EDIT_COPYDIFF, changes);
		UIEnable(ID_VIEW_NEXTFILE, view->CanNextFile(true));
		UIEnable(ID_VIEW_PREVFILE, view->CanNextFile(false));
		UIEnable(ID_VIEW_NEXTCOMMENT, view->HasThreads());
		UIEnable(ID_VIEW_PREVCOMMENT, view->HasThreads());
		UIEnable(ID_EDIT_ADDCOMMENT, view->CanComment());
		UIEnable(ID_EDIT_SUBMITREVIEW, view->CanReview());
		UIEnable(ID_FILE_SAVE, view->IsModified());
		UIEnable(ID_FILE_SAVEALLPATCH, view->CanMakeWholePatch());
		UIEnable(ID_EDIT_COPYALLDIFF, view->CanMakeWholePatch());
		UIEnable(ID_EDIT_UNDO, view->CanUndo());
		UIEnable(ID_EDIT_MERGETORIGHT, view->CanMerge(true));
		UIEnable(ID_EDIT_MERGETOLEFT, view->CanMerge(false));
		UIEnable(ID_EDIT_FINDINFILES, view->CanFindInFiles());
		UIEnable(ID_EDIT_NEXTRESULT, view->HasFindResults());
		UIEnable(ID_EDIT_PREVRESULT, view->HasFindResults());
	}
	UpdateStatus();
	UIUpdateToolBar();
	return FALSE;
}

LRESULT CMainFrame::OnCreate(UINT, WPARAM, LPARAM, BOOL&) {
	InitToolBar();
	InitStatusBar();

	m_hWndClient = m_Tabs.Create(m_hWnd, rcDefault, nullptr, WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_CLIPCHILDREN, WS_EX_CLIENTEDGE);

	m_Recent = Recent::Load(AppSettings::Get().Recent());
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
		{ ID_FILE_COMPAREFOLDERS, IDI_FOLDERS },
		{ ID_FILE_OPENGITHUB, IDI_GITHUB },
		{ ID_FILE_RELOAD, IDI_REFRESH },
		{ ID_FILE_SAVE, IDI_SAVE },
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
	// one of a set: a radio bullet (the IDs of each set are consecutive)
	static_assert(ID_VIEW_UNIFIED == ID_VIEW_SIDEBYSIDE + 1 && ID_CONTEXT_10 == ID_CONTEXT_3 + 1 && ID_CONTEXT_ALL == ID_CONTEXT_10 + 1);
	UISetRadioMenuItem(settings.Unified() ? ID_VIEW_UNIFIED : ID_VIEW_SIDEBYSIDE, ID_VIEW_SIDEBYSIDE, ID_VIEW_UNIFIED);
	UISetCheck(ID_VIEW_TOGGLELAYOUT, settings.Unified());
	UISetCheck(ID_VIEW_IGNOREWHITESPACE, settings.IgnoreWhitespace());
	UISetCheck(ID_VIEW_IGNORECASE, settings.IgnoreCase());
	UISetCheck(ID_VIEW_LINENUMBERS, settings.LineNumbers());
	UISetCheck(ID_VIEW_SHOWIDENTICAL, settings.ShowIdentical());
	UISetCheck(ID_VIEW_SYNTAX, settings.SyntaxHighlighting());
	auto context = settings.ContextLines();
	UISetRadioMenuItem(context < 0 ? ID_CONTEXT_ALL : context == 10 ? ID_CONTEXT_10 : ID_CONTEXT_3, ID_CONTEXT_3, ID_CONTEXT_ALL);
}

void CMainFrame::UpdateStatus() {
	std::wstring texts[CCompareView::StatusCount], title = L"CodeDiff";
	if (auto view = GetActiveView()) {
		view->GetStatusTexts(texts);
		title = view->GetTitle() + L" - CodeDiff";
		// a listing can name the comparison (a pull request's number)
		int page = m_Tabs.GetActivePage();
		auto tab = view->GetTitle();
		if (auto current = m_Tabs.GetPageTitle(page); !current || tab != current)
			m_Tabs.SetPageTitle(page, tab.c_str());
	}
	else {
		texts[CCompareView::StatusDescription] = L"Ready";
	}
	// what GitHub said last of the rate limit
	std::wstring rate;
	if (auto limit = GitHubClient::GetRateLimit(); limit.Remaining >= 0)
		rate = std::format(L"GitHub: {}/{}", limit.Remaining, limit.Limit);
	for (int i = 0; i < _countof(s_Panes); i++) {
		auto& text = s_PaneTexts[i] < 0 ? rate : texts[s_PaneTexts[i]];
		if (text != m_StatusTexts[i]) {
			m_StatusTexts[i] = text;
			m_StatusBar.SetPaneText(s_Panes[i], text.c_str());
		}
	}
	if (title != m_Title) {
		m_Title = title;
		SetWindowText(title.c_str());
	}
}

bool CMainFrame::Compare(std::shared_ptr<IDiffSource> source) {
	auto view = new CCompareView;
	if (!view->Create(m_Tabs, rcDefault, nullptr, WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_CLIPCHILDREN)) {
		delete view;
		return false;
	}
	auto title = source->GetTitle();
	// the files are listed and read on the view's worker thread: it says when it can't
	view->Open(std::move(source));
	m_Tabs.AddPage(view->m_hWnd, title.c_str(), -1, view);
	view->SetFocus();
	return true;
}

bool CMainFrame::CompareFiles(std::wstring const& left, std::wstring const& right) {
	for (auto& path : { left, right }) {
		if (!::PathFileExistsW(path.c_str()) || ::PathIsDirectoryW(path.c_str())) {
			ShowError(m_hWnd, std::format(L"File not found:\n{}", path));
			return false;
		}
	}
	if (!Compare(std::make_shared<LocalFilePairSource>(left, right)))
		return false;
	AddRecent({ RecentKind::Files, left, right });
	return true;
}

bool CMainFrame::OpenGitHub(GitHubTarget const& target) {
	if (!Compare(std::make_shared<GitHubSource>(target, AppSettings::Get().GitHubApiUrl())))
		return false;
	AddRecent({ RecentKind::GitHub, target.ToUrl() });
	return true;
}

bool CMainFrame::CompareGit(std::wstring const& folder, std::wstring const& base, std::wstring const& head) {
	if (!::PathIsDirectoryW(folder.c_str())) {
		ShowError(m_hWnd, std::format(L"Folder not found:\n{}", folder));
		return false;
	}
	if (!Compare(std::make_shared<GitSource>(folder, base, head)))
		return false;
	AddRecent({ RecentKind::Git, folder, base.empty() ? L"HEAD" : base, head });
	return true;
}

bool CMainFrame::CompareFolders(std::wstring const& left, std::wstring const& right) {
	for (auto& path : { left, right }) {
		if (!::PathIsDirectoryW(path.c_str())) {
			ShowError(m_hWnd, std::format(L"Folder not found:\n{}", path));
			return false;
		}
	}
	m_LastFolders[0] = left;
	m_LastFolders[1] = right;
	if (!Compare(std::make_shared<LocalFolderSource>(left, right, AppSettings::Get().FolderIgnore())))
		return false;
	AddRecent({ RecentKind::Folders, left, right });
	return true;
}

bool CMainFrame::OpenPatch(std::wstring const& path) {
	if (!::PathFileExistsW(path.c_str()) || ::PathIsDirectoryW(path.c_str())) {
		ShowError(m_hWnd, std::format(L"File not found:\n{}", path));
		return false;
	}
	if (!Compare(std::make_shared<PatchFileSource>(path)))
		return false;
	AddRecent({ RecentKind::Patch, path });
	return true;
}

LRESULT CMainFrame::OnFileOpenPatch(WORD, WORD, HWND, BOOL&) {
	static const COMDLG_FILTERSPEC filters[] = {
		{ L"Patch Files (*.patch;*.diff)", L"*.patch;*.diff" },
		{ L"All Files", L"*.*" },
	};
	SuspendResumeHook sr;
	CShellFileOpenDialog dlg(nullptr, FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST | FOS_PATHMUSTEXIST, L"patch", filters, _countof(filters));
	if (dlg.DoModal(m_hWnd) != IDOK)
		return 0;
	CString path;
	dlg.GetFilePath(path);
	OpenPatch(std::wstring(path));
	return 0;
}

//
// Recent comparisons
//

void CMainFrame::AddRecent(RecentItem item) {
	auto full = [](std::wstring& path) {
		if (path.empty())
			return;
		WCHAR buffer[MAX_PATH * 4];
		if (auto len = ::GetFullPathNameW(path.c_str(), _countof(buffer), buffer, nullptr); len > 0 && len < _countof(buffer))
			path = buffer;
		};
	if (item.Kind != RecentKind::GitHub) {
		full(item.First);
		if (item.Kind == RecentKind::Files || item.Kind == RecentKind::Folders)
			full(item.Second);
		WCHAR temp[MAX_PATH + 1];
		auto len = ::GetTempPathW(_countof(temp), temp);
		std::wstring tempFolder(temp, len);
		WCHAR longTemp[MAX_PATH * 4];
		if (auto n = ::GetLongPathNameW(tempFolder.c_str(), longTemp, _countof(longTemp)); n > 0 && n < _countof(longTemp))
			tempFolder = longTemp;
		bool two = item.Kind == RecentKind::Files || item.Kind == RecentKind::Folders;
		if (Recent::IsTemporary(item.First, tempFolder) || (two && Recent::IsTemporary(item.Second, tempFolder)))
			return;
	}
	Recent::Add(m_Recent, std::move(item));
	SaveRecent();
}

void CMainFrame::SaveRecent() {
	auto& settings = AppSettings::Get();
	settings.Recent(Recent::Save(m_Recent));
	settings.Save();
}

LRESULT CMainFrame::OnInitMenuPopup(UINT, WPARAM wParam, LPARAM, BOOL& bHandled) {
	// the update UI goes on with the menu
	bHandled = FALSE;
	CMenuHandle menu((HMENU)wParam);
	int count = menu.GetMenuItemCount();
	if (count < 1 || menu.GetMenuItemID(count - 1) != ID_FILE_RECENT_CLEAR)
		return 0;
	while (menu.GetMenuItemCount() > 0)
		menu.DeleteMenu(0, MF_BYPOSITION);
	if (m_Recent.empty())
		menu.AppendMenu(MF_STRING | MF_GRAYED, ID_FILE_RECENT_NONE, L"(None)");
	for (size_t i = 0; i < m_Recent.size() && i < Recent::MaxItems; i++) {
		// '&' in a path is shown, not a mnemonic
		auto label = m_Recent[i].Label();
		std::wstring escaped;
		for (auto ch : label) {
			if (ch == L'&')
				escaped += L'&';
			escaped += ch;
		}
		menu.AppendMenu(MF_STRING, ID_FILE_RECENT_FIRST + (UINT)i, std::format(L"&{} {}", (i + 1) % 10, escaped).c_str());
	}
	menu.AppendMenu(MF_SEPARATOR);
	menu.AppendMenu(MF_STRING | (m_Recent.empty() ? MF_GRAYED : 0), ID_FILE_RECENT_CLEAR, L"&Clear List");
	return 0;
}

LRESULT CMainFrame::OnFileRecent(WORD, WORD id, HWND, BOOL&) {
	size_t index = id - ID_FILE_RECENT_FIRST;
	if (index >= m_Recent.size())
		return 0;
	auto item = m_Recent[index];
	// a local one that isn't there any more: forget it?
	std::wstring missing;
	switch (item.Kind) {
		case RecentKind::Files:
			for (auto& path : { item.First, item.Second })
				if (missing.empty() && (!::PathFileExistsW(path.c_str()) || ::PathIsDirectoryW(path.c_str())))
					missing = path;
			break;
		case RecentKind::Folders:
			for (auto& path : { item.First, item.Second })
				if (missing.empty() && !::PathIsDirectoryW(path.c_str()))
					missing = path;
			break;
		case RecentKind::Git:
			if (!::PathIsDirectoryW(item.First.c_str()))
				missing = item.First;
			break;
		case RecentKind::Patch:
			if (!::PathFileExistsW(item.First.c_str()) || ::PathIsDirectoryW(item.First.c_str()))
				missing = item.First;
			break;
		case RecentKind::GitHub:
			break;
	}
	if (!missing.empty()) {
		if (AtlMessageBox(m_hWnd, std::format(L"{}\n\nisn't there any more. Remove the comparison from the recent list?", missing).c_str(),
			IDS_TITLE, MB_ICONWARNING | MB_YESNO) == IDYES) {
			m_Recent.erase(m_Recent.begin() + index);
			SaveRecent();
		}
		return 0;
	}
	switch (item.Kind) {
		case RecentKind::Files: CompareFiles(item.First, item.Second); break;
		case RecentKind::Folders: CompareFolders(item.First, item.Second); break;
		case RecentKind::Git: CompareGit(item.First, item.Second, item.Third); break;
		case RecentKind::Patch: OpenPatch(item.First); break;
		case RecentKind::GitHub:
			if (auto target = GitHubUrl::Parse(item.First))
				OpenGitHub(*target);
			break;
	}
	return 0;
}

LRESULT CMainFrame::OnFileRecentClear(WORD, WORD, HWND, BOOL&) {
	m_Recent.clear();
	SaveRecent();
	return 0;
}

void CMainFrame::ShowCompareDialog(bool folders, std::wstring const& left, std::wstring const& right) {
	CCompareFilesDlg dlg;
	dlg.Folders = folders;
	dlg.Left = left;
	dlg.Right = right;
	if (dlg.DoModal(m_hWnd) != IDOK)
		return;
	if (folders)
		CompareFolders(dlg.Left, dlg.Right);
	else
		CompareFiles(dlg.Left, dlg.Right);
}

void CMainFrame::ProcessCommandLine(PCWSTR) {
	int count = 0;
	auto args = ::CommandLineToArgvW(::GetCommandLineW(), &count);
	if (!args)
		return;
	if (count >= 3 && ::_wcsicmp(args[1], L"--git") == 0) {
		// --git <folder> [base [head]]
		CompareGit(args[2], count > 3 ? args[3] : L"HEAD", count > 4 ? args[4] : L"");
	}
	else if (count >= 3) {
		if (::PathIsDirectoryW(args[1]) && ::PathIsDirectoryW(args[2]))
			CompareFolders(args[1], args[2]);
		else
			CompareFiles(args[1], args[2]);
	}
	else if (count == 2) {
		// a GitHub link, a patch file, or a file or folder (the other is asked for)
		auto target = ::PathFileExistsW(args[1]) ? std::nullopt : GitHubUrl::Parse(args[1]);
		if (target)
			OpenGitHub(*target);
		else if (PatchReader::IsPatchFile(args[1]) && ::PathFileExistsW(args[1]) && !::PathIsDirectoryW(args[1]))
			OpenPatch(args[1]);
		else
			ShowCompareDialog(::PathIsDirectoryW(args[1]) != FALSE, args[1]);
	}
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

	if (files.empty())
		return 0;
	// patch files: each shown
	if (std::all_of(files.begin(), files.end(), [](auto& f) { return PatchReader::IsPatchFile(f) && !::PathIsDirectoryW(f.c_str()); })) {
		for (auto& f : files)
			OpenPatch(f);
		return 0;
	}
	// two files or folders: compare them; one: the other is asked for
	bool folder = ::PathIsDirectoryW(files[0].c_str()) != FALSE;
	if (files.size() == 1) {
		ShowCompareDialog(folder, files[0]);
	}
	else if (folder != (::PathIsDirectoryW(files[1].c_str()) != FALSE)) {
		ShowError(m_hWnd, L"Drop two files or two folders to compare them.");
	}
	else if (folder) {
		CompareFolders(files[0], files[1]);
	}
	else {
		CompareFiles(files[0], files[1]);
	}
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
	// the active comparison's files to start from (a file pair's, or the file shown of two folders)
	std::wstring paths[2];
	if (auto view = GetActiveView(); view && view->GetSource() && view->GetCurrentFile()) {
		auto file = view->GetCurrentFile();
		if (file->HasSide(false) && file->HasSide(true))
			for (int side = 0; side < 2; side++)
				paths[side] = view->GetSource()->GetDisplayPath(*file, side);
	}
	ShowCompareDialog(false, paths[0], paths[1]);
	return 0;
}

LRESULT CMainFrame::OnFileOpenGitHub(WORD, WORD, HWND, BOOL&) {
	auto& settings = AppSettings::Get();
	COpenGitHubDlg dlg;
	dlg.Url = settings.LastGitHubUrl();
	if (dlg.DoModal(m_hWnd) != IDOK)
		return 0;
	settings.LastGitHubUrl(dlg.Url);
	settings.Save();
	OpenGitHub(dlg.Target);
	return 0;
}

LRESULT CMainFrame::OnFileGitCompare(WORD, WORD, HWND, BOOL&) {
	auto& settings = AppSettings::Get();
	CGitCompareDlg dlg;
	dlg.Folder = settings.LastGitRepo();
	if (dlg.DoModal(m_hWnd) != IDOK)
		return 0;
	settings.LastGitRepo(dlg.Folder);
	settings.Save();
	CompareGit(dlg.Folder, dlg.Base, dlg.Head);
	return 0;
}

LRESULT CMainFrame::OnOptionsGeneral(WORD, WORD, HWND, BOOL&) {
	COptionsDlg dlg;
	if (dlg.DoModal(m_hWnd) == IDOK) {
		AppSettings::Get().Save();
		ApplySettingsToViews();
	}
	return 0;
}

LRESULT CMainFrame::OnOptionsGitHub(WORD, WORD, HWND, BOOL&) {
	CGitHubSettingsDlg dlg;
	dlg.DoModal(m_hWnd);
	return 0;
}

LRESULT CMainFrame::OnFileCompareFolders(WORD, WORD, HWND, BOOL&) {
	ShowCompareDialog(true, m_LastFolders[0], m_LastFolders[1]);
	return 0;
}

LRESULT CMainFrame::OnFileReload(WORD, WORD, HWND, BOOL&) {
	if (auto view = GetActiveView(); view && view->ConfirmDiscard())
		view->Reload();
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

	// LF line breaks: git apply would take a CR as part of the line
	auto unified = view->GetUnifiedDiff();
	CStringA utf8(CW2A(Patch::ToLf(std::wstring_view(unified, unified.GetLength())).c_str(), CP_UTF8));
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

LRESULT CMainFrame::OnEditAddComment(WORD, WORD, HWND, BOOL&) {
	// as the gutter's "+": the caret's line, or the selection's lines
	if (auto view = GetActiveView(); !view || !view->CanComment() || !view->Diff().StartComment())
		::MessageBeep(MB_OK);
	return 0;
}

//
// Finding
//

LRESULT CMainFrame::OnViewFilterFiles(WORD, WORD, HWND, BOOL&) {
	if (auto view = GetActiveView(); !view || !view->FocusFilter())
		::MessageBeep(MB_OK);
	return 0;
}

LRESULT CMainFrame::OnEditFind(WORD, WORD, HWND, BOOL&) {
	if (m_FindDialog) {
		::SetActiveWindow(m_FindDialog);
		return 0;
	}
	// the selection, if it's on one line, to look for
	if (auto view = GetActiveView()) {
		if (auto text = view->GetFindText(); !text.empty())
			wcsncpy_s(m_FindText, text.c_str(), _TRUNCATE);
	}
	m_Find = { sizeof(m_Find) };
	m_Find.hwndOwner = m_hWnd;
	m_Find.lpstrFindWhat = m_FindText;
	m_Find.wFindWhatLen = (WORD)_countof(m_FindText);
	m_Find.Flags = m_FindFlags;
	m_FindDialog = ::FindTextW(&m_Find);
	return 0;
}

LRESULT CMainFrame::OnEditFindNext(WORD, WORD id, HWND, BOOL&) {
	if (!*m_FindText) {
		BOOL handled;
		return OnEditFind(0, ID_EDIT_FIND, nullptr, handled);
	}
	DoFind(id == ID_EDIT_FINDPREV);
	return 0;
}

LRESULT CMainFrame::OnFindMessage(UINT, WPARAM, LPARAM lParam, BOOL&) {
	auto find = reinterpret_cast<FINDREPLACEW*>(lParam);
	if (find->Flags & FR_DIALOGTERM) {
		// closed: the shading goes
		m_FindDialog = nullptr;
		for (int i = 0; i < m_Tabs.GetPageCount(); i++)
			static_cast<CCompareView*>(m_Tabs.GetPageData(i))->Highlight(L"", 0);
		return 0;
	}
	m_FindFlags = find->Flags & (FR_MATCHCASE | FR_WHOLEWORD | FR_DOWN);
	if (find->Flags & FR_FINDNEXT)
		DoFind((find->Flags & FR_DOWN) == 0);
	return 0;
}

void CMainFrame::DoFind(bool up) {
	auto view = GetActiveView();
	if (!view || !*m_FindText)
		return;
	UINT flags = (m_FindFlags & FR_MATCHCASE ? DFVFF_MATCHCASE : 0) | (m_FindFlags & FR_WHOLEWORD ? DFVFF_WHOLEWORD : 0);
	// every match shaded while the dialog is open
	if (m_FindDialog)
		view->Highlight(m_FindText, flags);
	if (!view->Find(m_FindText, flags | (up ? DFVFF_UP : 0))) {
		::MessageBeep(MB_OK);
		m_StatusBar.SetPaneText(ID_DEFAULT_PANE, std::format(L"Not found: {}", m_FindText).c_str());
		m_StatusTexts[0].clear();	// set again on the next idle
	}
}

LRESULT CMainFrame::OnEditFindInFiles(WORD, WORD, HWND, BOOL&) {
	auto view = GetActiveView();
	if (!view || !view->CanFindInFiles())
		return 0;
	CFindInFilesDlg dlg;
	dlg.Options = m_FindInFiles;
	// the selection, if it's on one line, else the last text (Ctrl+F's, if Find in Files hasn't been used)
	if (auto text = view->GetFindText(); !text.empty())
		dlg.Options.Text = text;
	else if (dlg.Options.Text.empty())
		dlg.Options.Text = m_FindText;
	if (dlg.DoModal(m_hWnd) != IDOK)
		return 0;
	m_FindInFiles = dlg.Options;
	view->FindInFiles(m_FindInFiles);
	return 0;
}

LRESULT CMainFrame::OnEditNextResult(WORD, WORD id, HWND, BOOL&) {
	if (auto view = GetActiveView(); !view || !view->NextFindResult(id == ID_EDIT_NEXTRESULT))
		::MessageBeep(MB_OK);
	return 0;
}

LRESULT CMainFrame::OnFileSaveAllPatch(WORD, WORD, HWND, BOOL&) {
	auto view = GetActiveView();
	if (!view || !view->CanMakeWholePatch())
		return 0;
	static const COMDLG_FILTERSPEC filters[] = {
		{ L"Patch Files (*.patch;*.diff)", L"*.patch;*.diff" },
		{ L"All Files", L"*.*" },
	};
	CShellFileSaveDialog dlg(view->GetWholePatchName().c_str(), FOS_OVERWRITEPROMPT | FOS_FORCEFILESYSTEM, L"patch", filters, _countof(filters));
	if (dlg.DoModal(m_hWnd) != IDOK)
		return 0;
	CString path;
	dlg.GetFilePath(path);
	view->MakeWholePatch((PCWSTR)path);
	return 0;
}

LRESULT CMainFrame::OnEditCopyAllDiff(WORD, WORD, HWND, BOOL&) {
	if (auto view = GetActiveView(); view && view->CanMakeWholePatch())
		view->MakeWholePatch(L"");
	return 0;
}

LRESULT CMainFrame::OnFileSave(WORD, WORD, HWND, BOOL&) {
	if (auto view = GetActiveView(); view && view->IsModified())
		view->Save();
	return 0;
}

LRESULT CMainFrame::OnEditUndo(WORD, WORD, HWND, BOOL&) {
	if (auto view = GetActiveView(); !view || !view->Undo())
		::MessageBeep(MB_OK);
	return 0;
}

LRESULT CMainFrame::OnEditMerge(WORD, WORD id, HWND, BOOL&) {
	if (auto view = GetActiveView(); !view || !view->Merge(id == ID_EDIT_MERGETORIGHT))
		::MessageBeep(MB_OK);
	return 0;
}

LRESULT CMainFrame::OnEditSubmitReview(WORD, WORD, HWND, BOOL&) {
	if (auto view = GetActiveView(); view && view->CanReview())
		view->SubmitReview();
	else
		::MessageBeep(MB_OK);
	return 0;
}

LRESULT CMainFrame::OnClose(UINT, WPARAM, LPARAM, BOOL& bHandled) {
	// unsaved merges or a review being written in any tab: asked first
	for (int i = 0; i < m_Tabs.GetPageCount(); i++) {
		auto view = static_cast<CCompareView*>(m_Tabs.GetPageData(i));
		if (view->HasUnsavedWork()) {
			m_Tabs.SetActivePage(i);
			if (!view->ConfirmDiscard())
				return 0;
		}
	}
	bHandled = FALSE;
	return 0;
}

LRESULT CMainFrame::OnTabCloseButton(int, LPNMHDR hdr, BOOL&) {
	auto page = (int)hdr->idFrom;
	auto view = page >= 0 && page < m_Tabs.GetPageCount() ? static_cast<CCompareView*>(m_Tabs.GetPageData(page)) : nullptr;
	// non-zero keeps the tab
	return view && !view->ConfirmDiscard() ? 1 : 0;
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
		case ID_VIEW_SHOWIDENTICAL: settings.ShowIdentical(!settings.ShowIdentical()); break;
		case ID_VIEW_SYNTAX: settings.SyntaxHighlighting(!settings.SyntaxHighlighting()); break;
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
		if (!view->ConfirmDiscard())
			return 0;
		if (view->Swap())
			m_Tabs.SetPageTitle(m_Tabs.GetActivePage(), view->GetTitle().c_str());
		else
			::MessageBeep(MB_OK);
	}
	return 0;
}

LRESULT CMainFrame::OnViewNextComment(WORD, WORD id, HWND, BOOL&) {
	if (auto view = GetActiveView(); !view || !view->NextThread(id == ID_VIEW_NEXTCOMMENT))
		::MessageBeep(MB_OK);
	return 0;
}

LRESULT CMainFrame::OnViewNextFile(WORD, WORD id, HWND, BOOL&) {
	if (auto view = GetActiveView()) {
		if (!view->NextFile(id == ID_VIEW_NEXTFILE))
			::MessageBeep(MB_OK);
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
	if (auto view = GetActiveView(); view && !view->ConfirmDiscard())
		return 0;
	if (page >= 0)
		m_Tabs.RemovePage(page);
	else
		::MessageBeep((UINT)-1);
	return 0;
}

LRESULT CMainFrame::OnWindowCloseAll(WORD, WORD, HWND, BOOL&) {
	for (int i = 0; i < m_Tabs.GetPageCount(); i++) {
		auto view = static_cast<CCompareView*>(m_Tabs.GetPageData(i));
		if (view->HasUnsavedWork()) {
			m_Tabs.SetActivePage(i);
			if (!view->ConfirmDiscard())
				return 0;
		}
	}
	m_Tabs.RemoveAllPages();
	return 0;
}
