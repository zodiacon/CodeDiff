#include "pch.h"
#include "resource.h"
#include "CompareView.h"
#include "AppSettings.h"
#include "SubmitReviewDlg.h"
#include "Patch.h"
#include "FileIcon.h"
#include "GitHubClient.h"
#include <ClipboardHelper.h>
#include <map>
#include <shellapi.h>

namespace {
	PCWSTR StatusName(FileStatus status) {
		switch (status) {
			case FileStatus::Modified: return L"Modified";
			case FileStatus::Added: return L"Added";
			case FileStatus::Deleted: return L"Deleted";
			case FileStatus::Renamed: return L"Renamed";
			case FileStatus::Identical: return L"Identical";
		}
		return L"";
	}

	// the file name, either separator
	std::wstring_view NamePart(std::wstring const& path) {
		auto slash = path.find_last_of(L"\\/");
		return slash == std::wstring::npos ? std::wstring_view(path) : std::wstring_view(path).substr(slash + 1);
	}

	int CompareText(std::wstring_view a, std::wstring_view b) {
		return ::CompareStringEx(LOCALE_NAME_USER_DEFAULT, NORM_IGNORECASE | SORT_DIGITSASNUMBERS,
			a.data(), (int)a.size(), b.data(), (int)b.size(), nullptr, nullptr, 0) - CSTR_EQUAL;
	}

	struct LessText {
		bool operator()(std::wstring const& a, std::wstring const& b) const {
			return CompareText(a, b) < 0;
		}
	};

	// the folders of the shown files, to build the tree from
	struct FolderNode {
		std::map<std::wstring, std::unique_ptr<FolderNode>, LessText> Folders;
		std::vector<int> Files;	// into m_Files
	};

	LPARAM FolderData(size_t index) {
		return -1 - (LPARAM)index;
	}
}

void CCompareView::OnFinalMessage(HWND) {
	delete this;
}

LRESULT CCompareView::OnCreate(UINT, WPARAM, LPARAM, BOOL&) {
	m_Worker = std::make_unique<BackgroundWorker>();
	m_PostWorker = std::make_unique<BackgroundWorker>();
	m_FindWorker = std::make_unique<BackgroundWorker>();

	m_Splitter.Create(m_hWnd, rcDefault, nullptr, WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | WS_CLIPSIBLINGS);
	m_FilePane.Create(m_Splitter, rcDefault, nullptr, WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | WS_CLIPSIBLINGS);
	m_Tree.Create(m_FilePane, rcDefault, nullptr, WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | WS_CLIPSIBLINGS | WS_TABSTOP);
	m_FilePane.SetTree(m_Tree);
	m_Tree.SetCallbackMode(true);
	m_Tree.SetExtendedStyle(m_Tree.GetExtendedStyle() | LVS_EX_DOUBLEBUFFER | LVS_EX_INFOTIP);
	struct {
		PCWSTR Name;
		int Width;	// at 96 DPI
		int Format;
	} const columns[] = {
		{ L"Name", 230, LVCFMT_LEFT },
		{ L"Status", 70, LVCFMT_LEFT },
		{ L"Changes", 80, LVCFMT_RIGHT },
		{ L"Comments", 70, LVCFMT_RIGHT },
	};
	static_assert(_countof(columns) == (int)Column::_Count);
	auto dpi = DpiHelper::GetDpi(m_hWnd);
	for (int i = 0; i < _countof(columns); i++) {
		m_Tree.InsertColumn(i, columns[i].Name, DpiHelper::Scale(columns[i].Width, dpi), columns[i].Format);
		m_Tree.SetColumnSortable(i, true);
	}
	UpdateTreeColors();
	UpdateTreeImages();

	// the right pane: the diff (or the overview) over Find in Files' results (shown once there's a search)
	m_RightSplitter.Create(m_Splitter, rcDefault, nullptr, WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | WS_CLIPSIBLINGS);
	m_Diff.Create(m_RightSplitter, rcDefault, nullptr, WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_CLIPCHILDREN);
	m_Results.Create(m_RightSplitter, rcDefault, nullptr, WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS);
	// never shown: makes the whole patch's diffs, exact and on this thread whatever the size
	m_PatchDiff.Create(m_hWnd, rcDefault, nullptr, WS_CHILD);
	m_PatchDiff.SetBackgroundThreshold(SIZE_MAX);
	// in the right pane in place of the diff, when the overview is selected
	m_Overview.Create(m_RightSplitter, rcDefault, nullptr, WS_CHILD | WS_TABSTOP | WS_CLIPCHILDREN | MDVS_CENTERED);
	auto icon = DpiHelper::SmallIconSize(m_hWnd) * 2;	// the diff scales it to the row
	m_CommentIcon = (HICON)::LoadImage(_Module.GetResourceInstance(), MAKEINTRESOURCE(IDI_COMMENT), IMAGE_ICON, icon, icon, LR_DEFAULTCOLOR);
	// resizing the window resizes the diff: the results keep their height
	m_RightSplitter.SetSplitterExtendedStyle(m_RightSplitter.GetSplitterExtendedStyle() | SPLIT_BOTTOMALIGNED);
	m_RightSplitter.SetSplitterPanes(m_Diff, m_Results);
	m_RightSplitter.SetSinglePaneMode(SPLIT_PANE_TOP);
	m_Splitter.SetSplitterPanes(m_FilePane, m_RightSplitter);
	ApplySettings();
	return 0;
}

LRESULT CCompareView::OnDestroy(UINT, WPARAM, LPARAM, BOOL& bHandled) {
	m_Diff.ClearGutterIcons();
	if (m_CommentIcon)
		::DestroyIcon(m_CommentIcon);
	if (m_Source && !m_Source->IsSingleFile()) {
		auto& settings = AppSettings::Get();
		settings.FileListWidth(m_Splitter.GetSplitterPosPct());
	}
	// waits for a job still running; then no more results come, and those posted are dropped
	m_Worker.reset();
	m_PostWorker.reset();
	m_FindWorker.reset();
	// WM_QUIT comes whatever the filter (the frame posts it before its views are destroyed): it goes back to the app's
	// loop, after this one (which would only get it again)
	MSG msg;
	std::optional<int> quit;
	while (::PeekMessage(&msg, m_hWnd, WM_ENUMDONE, WM_LASTRESULT, PM_REMOVE)) {
		if (msg.message == WM_QUIT)
			quit = (int)msg.wParam;
		else if (msg.message == WM_ENUMDONE)
			delete reinterpret_cast<EnumResult*>(msg.lParam);
		else if (msg.message == WM_LOADDONE)
			delete reinterpret_cast<LoadResult*>(msg.lParam);
		else if (msg.message == WM_POSTDONE)
			delete reinterpret_cast<PostResultData*>(msg.lParam);
		else if (msg.message == WM_REVIEWDONE)
			delete reinterpret_cast<ReviewResult*>(msg.lParam);
		else if (msg.message == WM_PATCHDONE)
			delete reinterpret_cast<PatchResult*>(msg.lParam);
		else if (msg.message == WM_FINDFILE)
			delete reinterpret_cast<FindFileResult*>(msg.lParam);
	}
	if (quit)
		::PostQuitMessage(*quit);
	bHandled = FALSE;
	return 0;
}

LRESULT CCompareView::OnSize(UINT, WPARAM, LPARAM lParam, BOOL&) {
	int cx = GET_X_LPARAM(lParam), cy = GET_Y_LPARAM(lParam);
	if (m_Splitter) {
		m_Splitter.MoveWindow(0, 0, cx, cy);
		if (!m_SplitterSet && cx > 0) {
			// the list's width, now that there is one to take a part of
			m_SplitterSet = true;
			m_Splitter.SetSplitterPosPct(std::clamp(AppSettings::Get().FileListWidth(), 10, 70), false);
		}
	}
	return 0;
}

LRESULT CCompareView::OnSetFocus(UINT, WPARAM, LPARAM, BOOL&) {
	if (m_LastFocus && ::IsWindow(m_LastFocus) && ::IsWindowVisible(m_LastFocus))
		::SetFocus(m_LastFocus);
	else if (m_Source && !m_Source->IsSingleFile() && !HasFile())
		m_Tree.SetFocus();
	else if (m_Diff)
		m_Diff.SetFocus();
	return 0;
}

LRESULT CCompareView::OnShowWindow(UINT, WPARAM wParam, LPARAM, BOOL& bHandled) {
	// another tab is shown: the control with the focus gets it back when this one is shown again
	if (!wParam) {
		auto focus = ::GetFocus();
		if (focus && IsChild(focus))
			m_LastFocus = focus;
	}
	bHandled = FALSE;
	return 0;
}

LRESULT CCompareView::OnThemeChanged(UINT, WPARAM, LPARAM, BOOL& bHandled) {
	UpdateTreeColors();
	UpdatePalette();
	bHandled = FALSE;
	return 0;
}

void CCompareView::UpdateTreeColors() {
	// as WinSysLive's trees: the view colors of the mode
	bool dark = WTLHelper::IsDarkMode();
	m_Tree.SetBkColor(dark ? DarkMode::getViewBackgroundColor() : ::GetSysColor(COLOR_WINDOW));
	m_Tree.SetTextColor(dark ? DarkMode::getViewTextColor() : ::GetSysColor(COLOR_WINDOWTEXT));
	m_Tree.Invalidate();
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

//
// Merging and saving
//

bool CCompareView::IsModified() const {
	return HasFile() && !m_ShowingOverview && (m_Diff.IsModified(false) || m_Diff.IsModified(true));
}

bool CCompareView::HasUnsavedWork() const {
	return IsModified() || GetPendingCount() > 0;
}

bool CCompareView::CanMerge(bool toRight) const {
	return HasFile() && !m_ShowingOverview && !m_Diff.IsComparing() && m_Diff.GetCurrentChange() >= 0
		&& (m_Diff.GetMergeFlags() & (toRight ? DFVMF_TORIGHT : DFVMF_TOLEFT));
}

bool CCompareView::Merge(bool toRight) {
	if (!CanMerge(toRight) || !m_Diff.MergeChange(m_Diff.GetCurrentChange(), toRight))
		return false;
	// MergeChange sends no DFVN_TEXTCHANGED
	TextChanged();
	return true;
}

bool CCompareView::CanUndo() const {
	return HasFile() && !m_ShowingOverview && m_Diff.CanUndo();
}

bool CCompareView::Undo() {
	if (!CanUndo() || !m_Diff.Undo())
		return false;
	TextChanged();
	return true;
}

LRESULT CCompareView::OnTextChanged(int, LPNMHDR, BOOL&) {
	TextChanged();
	return 0;
}

void CCompareView::TextChanged() {
	// the lines moved: the highlighting's line states from the texts as they are now
	if (m_Highlighter && !m_Diff.IsComparing()) {
		auto left = m_Diff.GetText(false), right = m_Diff.GetText(true);
		m_States[0] = m_Highlighter->ComputeStates(std::wstring_view(left, left.GetLength()));
		m_States[1] = m_Highlighter->ComputeStates(std::wstring_view(right, right.GetLength()));
		m_Diff.InvalidateStyles();
	}
	UpdateFileStats();
}

bool CCompareView::LeaveFile() {
	if (!IsModified() || m_LeaveAnswered == m_Current)
		return true;
	auto file = GetCurrentFile();
	auto answer = AtlMessageBox(GetTopLevelParent(), std::format(L"Save the changes to {}?", file ? file->GetPath() : L"the file").c_str(),
		IDS_TITLE, MB_ICONQUESTION | MB_YESNOCANCEL);
	if (answer == IDCANCEL || (answer == IDYES && !Save()))
		return false;
	m_LeaveAnswered = m_Current;
	return true;
}

bool CCompareView::Save() {
	if (!IsModified())
		return true;
	auto& file = m_Files[m_Current];
	for (int side = 0; side < 2; side++) {
		if (!m_Diff.IsModified(side))
			continue;
		auto& path = m_SidePaths[side];
		if (path.empty())
			continue;
		// changed on disk since it was read: asked
		auto now = TextDecoder::GetWriteTime(path.c_str());
		if (now != m_WriteTimes[side] && AtlMessageBox(GetTopLevelParent(),
			std::format(L"{}\n\nhas changed on disk since it was read. Overwrite it?", path).c_str(), IDS_TITLE, MB_ICONWARNING | MB_OKCANCEL) != IDOK)
			return false;

		// DiffView's text has CR LF between the lines and after the last one when the side ends with a line break (as
		// read, or as a merge left it): each becomes the file's line break
		auto merged = m_Diff.GetText(side);
		auto text = TextDecoder::WithLineBreaks(std::wstring_view(merged, merged.GetLength()), m_LineBreaks[side], false);
		std::string bytes;
		if (!TextDecoder::Encode(text, m_Encodings[side], bytes)) {
			if (AtlMessageBox(GetTopLevelParent(), std::format(L"{}\n\nhas characters the ANSI code page can't hold. Save it as UTF-8 (with a BOM)?",
				path).c_str(), IDS_TITLE, MB_ICONWARNING | MB_OKCANCEL) != IDOK)
				return false;
			m_Encodings[side] = TextEncoding::Utf8Bom;
			TextDecoder::Encode(text, m_Encodings[side], bytes);
		}
		std::wstring error;
		if (!TextDecoder::WriteFile(path.c_str(), bytes, error)) {
			AtlMessageBox(GetTopLevelParent(), std::format(L"{}\n\nwasn't saved: {}", path, error).c_str(), IDS_TITLE, MB_ICONERROR);
			return false;
		}
		m_WriteTimes[side] = TextDecoder::GetWriteTime(path.c_str());
		// a file copied to a folder that didn't have it is there now
		if (!file.HasSide(side)) {
			(side ? file.NewPath : file.OldPath) = file.GetPath();
			file.Status = FileStatus::Modified;
		}
	}
	// saved: the texts set again, so they're not modified (the merges can't be undone past this), and the titles (a
	// side that wasn't there is)
	auto left = m_Diff.GetText(false), right = m_Diff.GetText(true);
	auto leftTitle = m_Source->GetDisplayPath(file, false), rightTitle = m_Source->GetDisplayPath(file, true);
	m_Diff.SetTitles(leftTitle.c_str(), rightTitle.c_str());
	m_Diff.SetTexts(left, right, left.GetLength(), right.GetLength());
	if (!m_Diff.IsComparing()) {
		UpdateFileStats();
		// the same now, or not
		DFVINFO info{};
		m_Diff.GetInfo(&info);
		if (info.changes == 0)
			file.Status = FileStatus::Identical;
		else if (file.Status == FileStatus::Identical)
			file.Status = FileStatus::Modified;
	}
	m_Tree.Invalidate();
	return true;
}

//
// The whole patch
//

//
// Finding
//

bool CCompareView::Find(std::wstring const& text, UINT flags) {
	if (text.empty())
		return false;
	if (m_ShowingOverview)
		return m_Overview.Find(text.c_str(), flags) != FALSE;
	return HasFile() && m_Diff.Find(text.c_str(), flags) != FALSE;
}

void CCompareView::Highlight(std::wstring const& text, UINT flags) {
	// both: the overview's and the diff's (the one not shown, when it's shown again)
	m_Diff.HighlightAll(text.empty() ? nullptr : text.c_str(), flags);
	m_Overview.HighlightAll(text.empty() ? nullptr : text.c_str(), flags);
}

std::wstring CCompareView::GetFindText() const {
	auto text = m_ShowingOverview ? m_Overview.GetSelectedText() : m_Diff.GetSelectedText();
	if (text.IsEmpty() || text.FindOneOf(L"\r\n") >= 0 || text.GetLength() > 200)
		return {};
	return (PCWSTR)text;
}

//
// The filter and the tree's menu
//

bool CCompareView::FocusFilter() {
	if (!m_Source || m_Source->IsSingleFile())
		return false;
	m_FilePane.FocusFilter();
	return true;
}

LRESULT CCompareView::OnFilterChange(WORD, WORD, HWND, BOOL&) {
	auto filter = m_FilePane.GetFilter();
	if (filter == m_FilterText)
		return 0;
	m_FilterText = filter;
	if (!m_Scanning)
		BuildTree();
	return 0;
}

std::wstring CCompareView::GetFolderPath(HTLITEM item) const {
	wchar_t separator = std::any_of(m_Files.begin(), m_Files.end(), [](auto& file) {
		return file.GetPath().find(L'/') != std::wstring::npos;
		}) ? L'/' : L'\\';
	std::wstring path;
	for (; item; item = m_Tree.GetParentItem(item)) {
		auto data = m_Tree.GetItemData(item);
		if (data >= 0 || data == OverviewData || (size_t)(-1 - data) < m_GroupCount)	// a group isn't a folder
			continue;
		auto& name = m_Folders[(size_t)(-1 - data)];
		path = path.empty() ? name : name + separator + path;
	}
	return path;
}

LRESULT CCompareView::OnContextMenu(UINT, WPARAM, LPARAM lParam, BOOL& bHandled) {
	// the tree's; the diff has its own (DFVN_CONTEXTMENU). The splitter passes it on as its own (wParam is the
	// splitter), so it's the tree's by where the click was, or for the keyboard by the focus.
	POINT pt{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
	bool keyboard = pt.x == -1 && pt.y == -1;
	bool tree = false;
	if (m_Tree && m_Tree.IsWindowVisible()) {
		if (keyboard) {
			auto focus = ::GetFocus();
			tree = focus && (focus == m_Tree || m_Tree.IsChild(focus));
		}
		else {
			CRect rc;
			m_Tree.GetWindowRect(&rc);
			tree = rc.PtInRect(pt) != FALSE;
		}
	}
	if (!tree) {
		bHandled = FALSE;
		return 0;
	}
	HTLITEM item = nullptr;
	if (keyboard) {
		// the keyboard (Shift+F10, the menu key): the selected item
		item = m_Tree.GetSelectedItem();
		RECT rc{};
		if (!item || !m_Tree.GetItemRect(item, &rc))
			return 0;
		pt = { rc.left + DpiHelper::Scale(24, m_hWnd), rc.bottom };
		m_Tree.GetListCtrl().ClientToScreen(&pt);
	}
	else {
		POINT client = pt;
		m_Tree.ScreenToClient(&client);
		item = m_Tree.HitTest(client);
		if (item)
			m_Tree.SelectItem(item, false);
	}
	if (!item)
		return 0;
	auto data = m_Tree.GetItemData(item);
	if (data == OverviewData)
		return 0;

	enum { CmdOpenLeft = 1, CmdOpenRight, CmdExplorer, CmdWeb, CmdCopyPath, CmdCopyFullPath, CmdExpand, CmdCollapse };
	CMenu menu;
	menu.CreatePopupMenu();
	std::wstring local[2], web, path, shown;
	if (data >= 0) {
		auto& file = m_Files[(size_t)data];
		// the sides that are files on disk (a missing side's path is where a copy would go: not there)
		for (int side = 0; side < 2; side++) {
			auto p = file.HasSide(side) ? m_Source->GetLocalPath(file, side) : std::wstring();
			if (!p.empty() && ::PathFileExistsW(p.c_str()))
				local[side] = p;
		}
		shown = !local[1].empty() ? local[1] : local[0];
		web = m_Source->GetWebUrl(file, true);
		path = file.GetPath();
		menu.AppendMenu(MF_STRING | (local[0].empty() ? MF_GRAYED : 0), CmdOpenLeft, L"Open &Left File");
		menu.AppendMenu(MF_STRING | (local[1].empty() ? MF_GRAYED : 0), CmdOpenRight, L"Open &Right File");
		menu.AppendMenu(MF_STRING | (shown.empty() ? MF_GRAYED : 0), CmdExplorer, L"Show in &Explorer");
		if (!web.empty())
			menu.AppendMenu(MF_STRING, CmdWeb, L"Open on &GitHub");
		menu.AppendMenu(MF_SEPARATOR);
		menu.AppendMenu(MF_STRING, CmdCopyPath, L"&Copy Path");
		menu.AppendMenu(MF_STRING | (shown.empty() ? MF_GRAYED : 0), CmdCopyFullPath, L"Copy &Full Path");
	}
	else {
		path = GetFolderPath(item);	// empty for a group (a patch's commit)
		menu.AppendMenu(MF_STRING | (path.empty() ? MF_GRAYED : 0), CmdCopyPath, L"&Copy Path");
		menu.AppendMenu(MF_SEPARATOR);
		menu.AppendMenu(MF_STRING, CmdExpand, L"E&xpand All");
		menu.AppendMenu(MF_STRING, CmdCollapse, L"C&ollapse All");
	}

	auto open = [&](std::wstring const& target) {
		auto result = (INT_PTR)::ShellExecuteW(m_hWnd, L"open", target.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
		if (result <= 32)
			AtlMessageBox(GetTopLevelParent(), std::format(L"{}\n\ncouldn't be opened.", target).c_str(), IDS_TITLE, MB_ICONERROR);
		};
	switch (menu.TrackPopupMenu(TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, m_hWnd)) {
		case CmdOpenLeft: open(local[0]); break;
		case CmdOpenRight: open(local[1]); break;
		case CmdWeb: open(web); break;
		case CmdExplorer:
			if (auto pidl = ::ILCreateFromPathW(shown.c_str())) {
				::SHOpenFolderAndSelectItems(pidl, 0, nullptr, 0);
				::ILFree(pidl);
			}
			break;
		case CmdCopyPath: ClipboardHelper::CopyText(m_hWnd, path.c_str()); break;
		case CmdCopyFullPath: ClipboardHelper::CopyText(m_hWnd, shown.c_str()); break;
		case CmdExpand: m_Tree.ExpandAll(item); break;
		case CmdCollapse: m_Tree.CollapseAll(item); break;
	}
	return 0;
}

bool CCompareView::CanMakeWholePatch() const {
	return m_Source && !m_Source->IsSingleFile() && !m_Scanning && !m_Patching && !m_Order.empty();
}

std::wstring CCompareView::GetWholePatchName() const {
	auto title = !m_Title.empty() ? m_Title : m_Source ? m_Source->GetTitle() : L"";
	return Patch::FileName(title);
}

void CCompareView::MakeWholePatch(std::wstring const& savePath) {
	if (!CanMakeWholePatch())
		return;
	// the changed files, in the tree's order (the identical ones listed have nothing to say)
	std::vector<FileEntry> files;
	for (auto index : m_Order)
		if (m_Files[index].Status != FileStatus::Identical)
			files.push_back(m_Files[index]);
	if (files.empty()) {
		AtlMessageBox(GetTopLevelParent(), L"No files differ: there's nothing for a patch.", IDS_TITLE, MB_ICONINFORMATION);
		return;
	}
	m_Patching = true;
	m_PatchTotal = (int)files.size();
	m_PatchProgress = std::make_shared<std::atomic<int>>(0);
	auto source = m_Source;
	auto progress = m_PatchProgress;
	HWND hWnd = m_hWnd;
	// on the posting worker: showing another file doesn't stop it
	m_PostWorker->Post([=](std::stop_token stop) {
		auto result = std::make_unique<PatchResult>();
		result->Source = source;
		result->SavePath = savePath;
		for (auto& file : files) {
			PatchFile entry;
			entry.File = file;
			entry.Ok = source->IsPatch() ? source->LoadPatch(file, entry.Patch, entry.Error)
				: source->LoadText(file, false, entry.Texts[0], stop, entry.Error)
				&& source->LoadText(file, true, entry.Texts[1], stop, entry.Error);
			if (stop.stop_requested())
				return;
			result->Files.push_back(std::move(entry));
			(*progress)++;
		}
		CCompareView::PostResult(hWnd, WM_PATCHDONE, std::move(result));
		});
}

LRESULT CCompareView::OnPatchDone(UINT, WPARAM, LPARAM lParam, BOOL&) {
	std::unique_ptr<PatchResult> result(reinterpret_cast<PatchResult*>(lParam));
	m_Patching = false;
	std::wstring patch;
	int count = 0, binary = 0, unread = 0;
	for (auto& f : result->Files) {
		auto& file = f.File;
		auto oldPath = file.HasSide(false) ? result->Source->GetPatchPath(file, false) : L"";
		auto newPath = file.HasSide(true) ? result->Source->GetPatchPath(file, true) : L"";
		if (result->Source->IsPatch() && f.Ok) {
			// a patch file's part: as it was
			patch += Patch::ToLf(f.Patch);
			if (!patch.empty() && patch.back() != L'\n')
				patch += L'\n';
			count++;
			binary += file.Binary ? 1 : 0;
			continue;
		}
		bool isBinary = f.Ok && (f.Texts[0].Binary || f.Texts[1].Binary);
		ATL::CString unified;
		if (f.Ok && !isBinary) {
			auto& left = f.Texts[0].Text;
			auto& right = f.Texts[1].Text;
			m_PatchDiff.SetTexts(left.c_str(), right.c_str(), (int)left.size(), (int)right.size());
			unified = m_PatchDiff.GetUnifiedDiff(3, Patch::SideName(oldPath, false).c_str(), Patch::SideName(newPath, true).c_str());
		}
		auto entry = Patch::Entry(oldPath, newPath, file.Status, std::wstring_view(unified, unified.GetLength()), isBinary,
			f.Ok ? L"" : f.Error);
		if (entry.empty())
			continue;
		patch += entry;
		count += f.Ok ? 1 : 0;
		binary += isBinary ? 1 : 0;
		unread += f.Ok ? 0 : 1;
	}
	m_PatchDiff.SetTexts(L"", L"", 0, 0);

	if (patch.empty()) {
		AtlMessageBox(GetTopLevelParent(), L"No files differ: there's nothing for a patch.", IDS_TITLE, MB_ICONINFORMATION);
		return 0;
	}
	auto summary = std::format(L"{} file{}", count, count == 1 ? L"" : L"s");
	if (binary)
		summary += std::format(L", {} of them binary (noted, not diffed)", binary);
	if (unread)
		summary += std::format(L"; {} couldn't be read (noted with #)", unread);

	if (result->SavePath.empty()) {
		// the clipboard's text has CR LF
		std::wstring text;
		text.reserve(patch.size() + patch.size() / 32);
		for (auto c : patch) {
			if (c == L'\n')
				text += L'\r';
			text += c;
		}
		ClipboardHelper::CopyText(m_hWnd, ATL::CString(text.c_str(), (int)text.size()));
		AtlMessageBox(GetTopLevelParent(), (L"Copied the unified diff of " + summary + L".").c_str(), IDS_TITLE, MB_ICONINFORMATION);
		return 0;
	}
	std::string bytes;
	TextDecoder::Encode(patch, TextEncoding::Utf8, bytes);
	std::wstring error;
	if (!TextDecoder::WriteFile(result->SavePath.c_str(), bytes, error)) {
		AtlMessageBox(GetTopLevelParent(), std::format(L"{}\n\nwasn't saved: {}", result->SavePath, error).c_str(), IDS_TITLE, MB_ICONERROR);
		return 0;
	}
	AtlMessageBox(GetTopLevelParent(), std::format(L"Saved the patch of {} to\n{}", summary, result->SavePath).c_str(), IDS_TITLE, MB_ICONINFORMATION);
	return 0;
}

LRESULT CCompareView::OnDiffDone(int, LPNMHDR, BOOL&) {
	if (m_HighlightPending)
		InstallHighlighter(std::move(m_PendingHighlighter), m_PendingStates);
	if (m_ThreadsPending)
		AddThreads();
	UpdateFileStats();
	ApplyGoTo();
	return 0;
}

LRESULT CCompareView::OnCustomDraw(int, LPNMHDR hdr, BOOL& bHandled) {
	if (hdr->hwndFrom != m_Tree) {
		bHandled = FALSE;
		return 0;
	}
	auto cd = reinterpret_cast<NMTLVCUSTOMDRAW*>(hdr);
	switch (cd->nmcd.dwDrawStage) {
		case CDDS_PREPAINT:
			return CDRF_NOTIFYITEMDRAW;

		case CDDS_ITEMPREPAINT:
		case CDDS_ITEMPREPAINT | CDDS_SUBITEM:
		{
			if (!cd->hItem)
				break;
			auto data = m_Tree.GetItemData(cd->hItem);
			if (data < 0 || data >= (LPARAM)m_Files.size())
				break;
			// as git colors them: added green, deleted red; identical ones dimmed
			bool dark = WTLHelper::IsDarkMode();
			switch (m_Files[data].Status) {
				case FileStatus::Added: cd->clrText = dark ? RGB(110, 210, 130) : RGB(0, 128, 0); break;
				case FileStatus::Deleted: cd->clrText = dark ? RGB(240, 110, 110) : RGB(192, 0, 0); break;
				case FileStatus::Renamed: cd->clrText = dark ? RGB(120, 170, 250) : RGB(0, 80, 200); break;
				case FileStatus::Identical: cd->clrText = dark ? RGB(130, 130, 130) : RGB(128, 128, 128); break;
				default: break;
			}
			break;
		}
	}
	return CDRF_DODEFAULT;
}

LRESULT CCompareView::OnTreeGetDispInfo(int, LPNMHDR hdr, BOOL&) {
	auto di = reinterpret_cast<NMTLVDISPINFO*>(hdr);
	auto data = m_Tree.GetItemData(di->hItem);
	std::wstring text;
	if (data == OverviewData) {
		if (di->iSubItem == (int)Column::Name)
			text = L"Overview";
		else if (di->iSubItem == (int)Column::Comments) {
			if (auto pending = GetPendingCount())
				text = std::format(L"{} pending", pending);
		}
	}
	else if (data < 0) {
		// a folder: its name
		auto index = (size_t)(-1 - data);
		if (di->iSubItem == (int)Column::Name && index < m_Folders.size())
			text = m_Folders[index];
	}
	else if (data < (LPARAM)m_Files.size()) {
		auto& file = m_Files[data];
		switch (static_cast<Column>(di->iSubItem)) {
			case Column::Name: text = NamePart(file.GetPath()); break;
			case Column::Status:
				text = file.Status == FileStatus::Renamed ? std::wstring(L"Renamed from ") + std::wstring(NamePart(file.OldPath)) : StatusName(file.Status);
				break;
			case Column::Changes:
				if (file.Binary)
					text = L"Binary";
				else if (file.Additions >= 0)
					text = std::format(L"+{} -{}", file.Additions, file.Deletions);
				break;
			case Column::Comments:
			{
				size_t count = 0;
				for (auto& thread : file.Threads)
					count += thread.Comments.size();
				if (count)
					text = std::to_wstring(count);
				size_t pending = 0;
				for (auto& thread : file.Threads)
					pending += thread.Pending ? 1 : 0;
				if (pending)
					text += std::format(L"{}{} pending", text.empty() ? L"" : L" + ", pending);
				if (file.OutdatedThreads)
					text += std::format(L"{}{} outdated", text.empty() ? L"" : L" + ", file.OutdatedThreads);
				break;
			}
		}
	}
	if (di->pszText && di->cchTextMax > 0)
		::StringCchCopy(di->pszText, di->cchTextMax, text.c_str());
	return 0;
}

LRESULT CCompareView::OnTreeSelChanged(int, LPNMHDR hdr, BOOL&) {
	auto nm = reinterpret_cast<NMTLVITEMCHANGE*>(hdr);
	// the tree is rebuilt when the listing is in: what's selected meanwhile isn't loaded
	if (m_Scanning || !nm->hItemNew)
		return 0;
	auto data = m_Tree.GetItemData(nm->hItemNew);
	if (data == OverviewData)
		ShowOverview();
	else if (data >= 0)
		ShowFile((int)data);
	return 0;
}

LRESULT CCompareView::OnTreeActivate(int, LPNMHDR hdr, BOOL&) {
	// Enter or a double click on a file: to the diff (on a folder, the tree expands or collapses it)
	auto nm = reinterpret_cast<NMTLVACTIVATE*>(hdr);
	if (nm->hItem && m_Tree.GetItemData(nm->hItem) >= 0)
		m_Diff.SetFocus();
	return 0;
}

LRESULT CCompareView::OnTreeSort(int, LPNMHDR, BOOL&) {
	SortTree();
	return 0;
}

//
// The comparison
//

void CCompareView::Open(std::shared_ptr<IDiffSource> source, std::wstring const& keepPath) {
	m_Source = std::move(source);
	m_Splitter.SetSinglePaneMode(m_Source->IsSingleFile() ? SPLIT_PANE_RIGHT : SPLIT_PANE_NONE);
	m_Files.clear();
	m_Title.clear();
	m_Description.clear();
	BuildTree();
	m_Current = -1;
	m_Error.clear();
	ClearDiff();
	StartEnumerate(keepPath);
}

void CCompareView::Reload() {
	if (!m_Source)
		return;
	auto file = GetCurrentFile();
	StartEnumerate(file ? file->GetPath() : L"");
}

bool CCompareView::Swap() {
	if (!m_Source)
		return false;
	auto swapped = m_Source->Swapped();
	if (!swapped)
		return false;
	auto file = GetCurrentFile();
	auto keep = file ? file->GetPath() : L"";
	m_Source = std::move(swapped);
	StartEnumerate(keep);
	return true;
}

void CCompareView::StartEnumerate(std::wstring const& keepPath) {
	// what's shown stays until the new list is in (a reload then keeps the diff's position)
	m_Worker->Cancel();
	int request = ++m_Request;
	m_Scanning = true;
	m_Loading = false;
	m_Progress = std::make_shared<std::atomic<int>>(0);
	auto source = m_Source;
	auto progress = m_Progress;
	HWND hWnd = m_hWnd;
	m_Worker->Post([=](std::stop_token stop) {
		auto result = std::make_unique<EnumResult>();
		result->Request = request;
		result->KeepPath = keepPath;
		result->Ok = source->Enumerate(result->Listing, *progress, stop, result->Error);
		if (!stop.stop_requested())
			PostResult(hWnd, WM_ENUMDONE, std::move(result));
		});
}

LRESULT CCompareView::OnEnumDone(UINT, WPARAM, LPARAM lParam, BOOL&) {
	std::unique_ptr<EnumResult> result(reinterpret_cast<EnumResult*>(lParam));
	if (result->Request != m_Request)
		return 0;
	m_Scanning = false;
	if (!result->Ok) {
		// what was shown stays; nothing yet: the diff says what's wrong
		if (m_Files.empty())
			ClearDiff(L"Couldn't list the files: Reload (F5) to try again");
		ShowGitHubError(GetTopLevelParent(), result->Error);
		return 0;
	}

	auto& listing = result->Listing;
	m_Files = std::move(listing.Files);
	m_Generation++;	// comments being posted are for the old ones
	DestroyThreadWindows();
	// Find in Files' results are of the old files, and so are the texts kept
	StopFind();
	m_GoTo.File = -1;
	m_FindCache = std::make_shared<FindCache>();
	m_Results.Clear(L"");
	ShowFindResults(false);
	m_Title = std::move(listing.Title);
	m_Description = std::move(listing.Description);
	m_OverviewText = std::move(listing.Overview);
	m_Overview.SetText(m_OverviewText.c_str(), m_OverviewText.size());
	m_Current = -1;
	BuildTree();
	if (m_ShowingOverview && m_OverviewItem) {
		m_Tree.SelectItem(m_OverviewItem);
		ShowOverview();
		if (!listing.Warning.empty())
			AtlMessageBox(GetTopLevelParent(), listing.Warning.c_str(), IDS_TITLE, MB_ICONINFORMATION);
		return 0;
	}
	ShowDiffPane();

	// the file shown before, else the first
	int file = -1;
	if (!result->KeepPath.empty()) {
		for (auto index : m_Order)
			if (::_wcsicmp(m_Files[index].GetPath().c_str(), result->KeepPath.c_str()) == 0) {
				file = index;
				break;
			}
	}
	if (file < 0 && !m_Order.empty())
		file = m_Order.front();
	if (file >= 0) {
		ShowFile(file);
		SelectFile(file);
	}
	else {
		ClearDiff(m_Files.empty() ? L"No files" : L"No differences");
	}
	if (!listing.Warning.empty())
		AtlMessageBox(GetTopLevelParent(), listing.Warning.c_str(), IDS_TITLE, MB_ICONINFORMATION);
	return 0;
}

void CCompareView::ShowFile(int index) {
	if (index != m_Current && !LeaveFile()) {
		// stay: the tree back on the file shown
		SelectFile(m_Current);
		return;
	}
	ShowDiffPane();
	if (index == m_Current || index < 0 || index >= (int)m_Files.size())
		return;
	m_Worker->Cancel();
	int request = ++m_Request;
	m_Current = index;
	m_Loading = true;
	m_Error.clear();
	auto source = m_Source;
	auto file = m_Files[index];
	HWND hWnd = m_hWnd;
	m_Worker->Post([=](std::stop_token stop) {
		auto result = std::make_unique<LoadResult>();
		result->Request = request;
		result->File = index;
		result->IsPatch = source->IsPatch();
		result->Ok = result->IsPatch ? source->LoadPatch(file, result->Patch, result->Error)
			: source->LoadText(file, false, result->Texts[0], stop, result->Error)
			&& source->LoadText(file, true, result->Texts[1], stop, result->Error);
		if (!stop.stop_requested())
			PostResult(hWnd, WM_LOADDONE, std::move(result));
		});
}

LRESULT CCompareView::OnLoadDone(UINT, WPARAM, LPARAM lParam, BOOL&) {
	std::unique_ptr<LoadResult> result(reinterpret_cast<LoadResult*>(lParam));
	if (result->Request != m_Request || result->File != m_Current)
		return 0;
	m_Loading = false;

	auto& file = m_Files[m_Current];
	std::wstring titles[2];
	for (int side = 0; side < 2; side++)
		titles[side] = file.HasSide(side) ? m_Source->GetDisplayPath(file, side)
			: side ? L"(deleted)" : L"(new file)";

	if (!result->Ok) {
		m_Error = result->Error;
		ClearDiff(titles[0], titles[1]);
		ShowGitHubError(GetTopLevelParent(), result->Error);
		return 0;
	}
	if (result->IsPatch) {
		ShowPatch(*result, titles);
		ApplyGoTo();
		return 0;
	}
	if (result->Texts[0].Binary || result->Texts[1].Binary) {
		m_Error = L"Binary file";
		file.Binary = true;
		if (m_Items[m_Current])
			m_Tree.SetItemImage(m_Items[m_Current], FileImage(file));
		ClearDiff(L"(binary) " + titles[0], L"(binary) " + titles[1]);
		m_Tree.Invalidate();
		return 0;
	}

	m_Encodings[0] = result->Texts[0].Encoding;
	m_Encodings[1] = result->Texts[1].Encoding;
	auto& left = result->Texts[0].Text;
	auto& right = result->Texts[1].Text;
	UINT merge = 0;
	for (int side = 0; side < 2; side++) {
		// a side the file isn't on is saved as the other is (its encoding and line breaks)
		int from = file.HasSide(side) ? side : 1 - side;
		auto& text = result->Texts[from].Text;
		m_Encodings[side] = result->Texts[from].Encoding;
		m_LineBreaks[side] = TextDecoder::DetectLineBreak(text);
		m_SidePaths[side] = m_Source->GetLocalPath(file, side);
		m_WriteTimes[side] = m_SidePaths[side].empty() ? 0 : TextDecoder::GetWriteTime(m_SidePaths[side].c_str());
		if (!m_SidePaths[side].empty())
			merge |= side ? DFVMF_TORIGHT : DFVMF_TOLEFT;
	}
	m_Diff.EnableMerge(merge);
	m_LeaveAnswered = -1;
	std::vector<uint32_t> states[2];
	auto highlighter = MakeHighlighter(file.GetPath(), left, right, states);
	m_Diff.ClearAnnotations();
	m_Diff.ClearGutterIcons();
	m_Diff.SetTitles(titles[0].c_str(), titles[1].c_str());
	m_Diff.SetTexts(left.c_str(), right.c_str(), (int)left.size(), (int)right.size());
	if (m_Diff.IsComparing()) {
		m_ThreadsPending = true;
		// the old texts are shown until the compare is done (DFVN_DIFFDONE)
		m_PendingHighlighter = std::move(highlighter);
		m_PendingStates[0] = std::move(states[0]);
		m_PendingStates[1] = std::move(states[1]);
		m_HighlightPending = true;
	}
	else {
		InstallHighlighter(std::move(highlighter), states);
		AddThreads();
		UpdateFileStats();
		ApplyGoTo();
	}
	return 0;
}

void CCompareView::ShowPatch(LoadResult& result, std::wstring const (&titles)[2]) {
	auto& file = m_Files[m_Current];
	m_Diff.EnableMerge(0);
	m_LeaveAnswered = -1;
	for (int side = 0; side < 2; side++) {
		m_SidePaths[side].clear();
		m_WriteTimes[side] = 0;
	}
	if (file.Binary) {
		m_Error = L"Binary file";
		ClearDiff(L"(binary) " + titles[0], L"(binary) " + titles[1]);
		return;
	}
	if (result.Patch.find(L"\n@@ -") == std::wstring::npos && !result.Patch.starts_with(L"@@ -")) {
		// renamed, or its mode changed: no lines
		ClearDiff(titles[0], titles[1]);
		return;
	}
	m_Diff.ClearAnnotations();
	m_Diff.ClearGutterIcons();
	m_Diff.SetTitles(titles[0].c_str(), titles[1].c_str());
	if (!m_Diff.SetPatch(result.Patch.c_str(), (int)result.Patch.size())) {
		auto error = m_Diff.GetPatchError();
		m_Error = std::wstring(error);
		ClearDiff(titles[0], titles[1]);
		AtlMessageBox(GetTopLevelParent(), std::format(L"{}\n\ncan't be shown: {}", file.GetPath(), (PCWSTR)error).c_str(), IDS_TITLE, MB_ICONERROR);
		return;
	}
	// highlighting: the lines the patch has (the others are empty)
	auto left = m_Diff.GetText(false), right = m_Diff.GetText(true);
	std::vector<uint32_t> states[2];
	auto highlighter = MakeHighlighter(file.GetPath(), std::wstring_view(left, left.GetLength()), std::wstring_view(right, right.GetLength()), states);
	InstallHighlighter(std::move(highlighter), states);
	UpdateFileStats();
}

LRESULT CCompareView::OnPatchGap(int, LPNMHDR, BOOL&) {
	// a patch file has only its hunks: the lines between them aren't anywhere
	::MessageBeep(MB_OK);
	return 0;
}

void CCompareView::ClearDiff(std::wstring const& leftTitle, std::wstring const& rightTitle) {
	m_Diff.ClearAnnotations();
	m_Diff.ClearGutterIcons();
	m_ThreadsPending = false;
	m_Diff.SetTitles(leftTitle.c_str(), rightTitle.c_str());
	m_Diff.SetTexts(L"", L"", 0, 0);
	std::vector<uint32_t> none[2];
	m_PendingHighlighter.reset();
	m_HighlightPending = false;
	InstallHighlighter(nullptr, none);
}

//
// Syntax highlighting
//

std::unique_ptr<SyntaxHighlighter> CCompareView::MakeHighlighter(std::wstring const& path, std::wstring_view left, std::wstring_view right,
	std::vector<uint32_t> (&states)[2]) const {
	if (!AppSettings::Get().SyntaxHighlighting())
		return nullptr;
	auto language = SyntaxHighlighter::FindLanguage(path);
	if (!language)
		return nullptr;
	auto highlighter = std::make_unique<SyntaxHighlighter>(language);
	states[0] = highlighter->ComputeStates(left);
	states[1] = highlighter->ComputeStates(right);
	return highlighter;
}

void CCompareView::InstallHighlighter(std::unique_ptr<SyntaxHighlighter> highlighter, std::vector<uint32_t> (&states)[2]) {
	m_HighlightPending = false;
	m_Highlighter = std::move(highlighter);
	m_States[0] = std::move(states[0]);
	m_States[1] = std::move(states[1]);
	UpdatePalette();
	m_Diff.InvalidateStyles();
}

void CCompareView::UpdatePalette() {
	if (!m_Highlighter) {
		if (m_Diff.GetStylePaletteCount())
			m_Diff.SetStylePalette(nullptr, 0);
		return;
	}
	auto palette = SyntaxHighlighter::GetPalette(WTLHelper::IsDarkMode());
	m_Diff.SetStylePalette(palette.data(), palette.size());
}

LRESULT CCompareView::OnGetLineStyle(int, LPNMHDR hdr, BOOL&) {
	auto nm = reinterpret_cast<NMDFVLINESTYLE*>(hdr);
	if (!m_Highlighter)
		return 0;
	auto& states = m_States[nm->right ? 1 : 0];
	auto state = nm->line < states.size() ? states[nm->line] : 0;
	m_Highlighter->Tokenize(std::wstring_view(nm->text, nm->length), state, m_Spans);
	nm->spans = m_Spans.data();
	nm->spanCount = m_Spans.size();
	return 0;
}

void CCompareView::UpdateFileStats() {
	if (!HasFile() || m_Diff.IsComparing())
		return;
	DFVINFO info{};
	m_Diff.GetInfo(&info);
	auto& file = m_Files[m_Current];
	file.Additions = (int)info.inserted;
	file.Deletions = (int)info.deleted;
	m_Tree.Invalidate();
}

bool CCompareView::HasFile() const {
	return m_Current >= 0 && !m_Loading && m_Error.empty();
}

FileEntry const* CCompareView::GetCurrentFile() const {
	return m_Current >= 0 && m_Current < (int)m_Files.size() ? &m_Files[m_Current] : nullptr;
}

//
// The overview and the review threads
//

void CCompareView::ShowOverview() {
	if (m_ShowingOverview)
		return;
	if (!LeaveFile()) {
		SelectFile(m_Current);
		return;
	}
	// a file being read is moot
	m_Worker->Cancel();
	++m_Request;
	m_Loading = false;
	m_Current = -1;
	m_ShowingOverview = true;
	m_RightSplitter.SetSplitterPane(SPLIT_PANE_TOP, m_Overview);
	m_Diff.ShowWindow(SW_HIDE);
	m_Overview.ShowWindow(SW_SHOW);
}

void CCompareView::ShowDiffPane() {
	if (!m_ShowingOverview)
		return;
	m_ShowingOverview = false;
	m_RightSplitter.SetSplitterPane(SPLIT_PANE_TOP, m_Diff);
	m_Overview.ShowWindow(SW_HIDE);
	m_Diff.ShowWindow(SW_SHOW);
}

LRESULT CCompareView::OnLinkClick(int, LPNMHDR hdr, BOOL& bHandled) {
	if (hdr->hwndFrom != m_Overview) {
		bHandled = FALSE;
		return 0;
	}
	// web links open in the browser; #anchors scroll (the control does that)
	auto nm = reinterpret_cast<NMMDVLINK*>(hdr);
	std::wstring_view url(nm->pszUrl ? nm->pszUrl : L"");
	if (url.starts_with(L"https://") || url.starts_with(L"http://")) {
		::ShellExecuteW(m_hWnd, L"open", nm->pszUrl, nullptr, nullptr, SW_SHOWNORMAL);
		return 1;
	}
	return 0;
}

ReviewThread* CCompareView::FindThread(UINT key) {
	if (m_Current < 0 || m_Current >= (int)m_Files.size())
		return nullptr;
	for (auto& thread : m_Files[m_Current].Threads)
		if (thread.Key == key)
			return &thread;
	return nullptr;
}

bool CCompareView::CanComment() const {
	return m_Source && m_Source->CanComment() && HasFile() && !m_ShowingOverview;
}

bool CCompareView::HasThreads() const {
	auto file = GetCurrentFile();
	return HasFile() && !m_ShowingOverview && file && !file->Threads.empty();
}

bool CCompareView::NextThread(bool forward) {
	if (!HasThreads())
		return false;
	auto& threads = m_Files[m_Current].Threads;
	int count = (int)threads.size();
	// the threads are in the order of their lines (AddThreads sorts them); going round
	m_Thread = m_Thread < 0 || m_Thread >= count ? (forward ? 0 : count - 1) : (m_Thread + (forward ? 1 : count - 1)) % count;
	auto& thread = threads[m_Thread];
	DFVPOS pos{};
	pos.right = thread.Right;
	pos.line = (size_t)thread.Line - 1;
	m_Diff.SetCaret(pos);
	m_Diff.EnsureAnnotationVisible(thread.Key);
	m_Diff.SetFocus();
	return true;
}

void CCompareView::AddThreads() {
	m_ThreadsPending = false;
	m_Thread = -1;
	m_Diff.EnableGutterAdd(m_Source && m_Source->CanComment());
	if (m_Current < 0)
		return;
	auto& threads = m_Files[m_Current].Threads;
	// by line, the right side's first at a line
	std::stable_sort(threads.begin(), threads.end(), [](auto& a, auto& b) {
		return a.Line != b.Line ? a.Line < b.Line : a.Right > b.Right;
		});
	std::vector<DFVANNOTATION> annotations;
	bool canComment = m_Source->CanComment();
	for (auto& thread : threads) {
		if (!thread.Key)
			thread.Key = ++m_NextKey;
		annotations.push_back(MakeAnnotation(thread, canComment));
		if (m_CommentIcon)
			m_Diff.SetGutterIcon(thread.Right, (size_t)thread.Line - 1, m_CommentIcon);
	}
	if (!annotations.empty())
		m_Diff.AddAnnotations(annotations.data(), annotations.size());
}

DFVANNOTATION CCompareView::MakeAnnotation(ReviewThread const& thread, bool canComment) const {
	DFVANNOTATION annotation{};
	annotation.id = thread.Key;
	annotation.right = thread.Right;
	annotation.line = (size_t)thread.Line - 1;
	annotation.heightDips = CThreadWindow::GetHeight(thread, canComment, 700);
	annotation.data = thread.Key;
	return annotation;
}

void CCompareView::UpdateThread(ReviewThread const& thread) {
	bool canComment = m_Source->CanComment();
	if (auto it = m_ThreadWindows.find(thread.Key); it != m_ThreadWindows.end() && it->second->IsWindow()) {
		it->second->Update(thread, canComment, GetPendingCount() > 0);
		CRect rc;
		it->second->GetClientRect(&rc);
		auto width = ::MulDiv(rc.Width(), USER_DEFAULT_SCREEN_DPI, DpiHelper::GetDpi(m_hWnd));
		m_Diff.SetAnnotationHeight(thread.Key, CThreadWindow::GetHeight(thread, canComment, width));
	}
	else {
		m_Diff.SetAnnotationHeight(thread.Key, CThreadWindow::GetHeight(thread, canComment, 700));
	}
	m_Tree.Invalidate();
}

LRESULT CCompareView::OnAnnotationShow(int, LPNMHDR hdr, BOOL&) {
	auto nm = reinterpret_cast<NMDFVANNOTATION*>(hdr);
	auto thread = FindThread(nm->id);
	if (!thread)
		return 0;
	auto window = std::make_unique<CThreadWindow>(this, nm->id);
	RECT rc = nm->rc;
	if (!window->Create(hdr->hwndFrom, rc, nullptr, WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | WS_CLIPSIBLINGS | WS_BORDER))
		return 0;
	bool canComment = m_Source->CanComment();
	window->Update(*thread, canComment, GetPendingCount() > 0);
	// the room for its width, now that it's known
	auto width = ::MulDiv(rc.right - rc.left, USER_DEFAULT_SCREEN_DPI, DpiHelper::GetDpi(m_hWnd));
	auto height = CThreadWindow::GetHeight(*thread, canComment, width);
	DFVANNOTATION current{};
	if (m_Diff.GetAnnotation(nm->id, &current) && std::abs(current.heightDips - height) > current.heightDips / 10)
		m_Diff.SetAnnotationHeight(nm->id, height);
	if (m_FocusKey == nm->id) {
		m_FocusKey = 0;
		window->FocusEditor();
	}
	nm->hwnd = window->m_hWnd;
	auto& slot = m_ThreadWindows[nm->id];
	if (slot && slot->IsWindow())
		slot->DestroyWindow();	// not left behind, where the control no longer moves it
	slot = std::move(window);
	return 0;
}

void CCompareView::DestroyThreadWindows() {
	// the control says DFVN_ANNOTATIONHIDE for each window it has, which destroys it; then any it didn't have
	m_Diff.ClearAnnotations();
	m_Diff.ClearGutterIcons();
	for (auto& [key, window] : m_ThreadWindows)
		if (window->IsWindow())
			window->DestroyWindow();
	m_ThreadWindows.clear();
}

LRESULT CCompareView::OnAnnotationHide(int, LPNMHDR hdr, BOOL&) {
	auto nm = reinterpret_cast<NMDFVANNOTATION*>(hdr);
	if (auto it = m_ThreadWindows.find(nm->id); it != m_ThreadWindows.end()) {
		if (it->second->IsWindow())
			it->second->DestroyWindow();
		m_ThreadWindows.erase(it);
	}
	return 0;
}

LRESULT CCompareView::OnGutterAdd(int, LPNMHDR hdr, BOOL&) {
	auto nm = reinterpret_cast<NMDFVGUTTERADD*>(hdr);
	if (!CanComment())
		return 0;
	// a new thread, being written, on the line or the lines
	ReviewThread thread;
	thread.Right = nm->right != FALSE;
	thread.Line = (int)nm->lastLine + 1;
	thread.StartLine = nm->firstLine < nm->lastLine ? (int)nm->firstLine + 1 : 0;
	thread.Editing = true;
	thread.Key = ++m_NextKey;
	m_FocusKey = thread.Key;
	auto annotation = MakeAnnotation(thread, true);
	m_Files[m_Current].Threads.push_back(std::move(thread));
	m_Diff.AddAnnotation(&annotation);
	// once its window has its room (made in AddAnnotation, which can change the heights)
	PostMessage(WM_SHOWTHREAD, annotation.id);
	// shown already (it was in view): its box gets the focus now
	if (auto it = m_ThreadWindows.find(annotation.id); it != m_ThreadWindows.end()) {
		m_FocusKey = 0;
		it->second->FocusEditor();
	}
	return 0;
}

LRESULT CCompareView::OnShowThread(UINT, WPARAM wParam, LPARAM, BOOL&) {
	if (FindThread((UINT)wParam))
		m_Diff.EnsureAnnotationVisible((UINT)wParam);
	return 0;
}

void CCompareView::OnThreadDraft(UINT key, std::wstring const& text) {
	if (auto thread = FindThread(key))
		thread->Draft = text;
}

void CCompareView::OnThreadReply(UINT key) {
	auto thread = FindThread(key);
	if (!thread || !CanComment())
		return;
	thread->Editing = true;
	m_FocusKey = key;
	UpdateThread(*thread);
	PostMessage(WM_SHOWTHREAD, key);
	if (auto it = m_ThreadWindows.find(key); it != m_ThreadWindows.end()) {
		m_FocusKey = 0;
		it->second->FocusEditor();
	}
}

void CCompareView::OnThreadCancel(UINT key) {
	// not while the window's own handler runs: removing the annotation destroys it
	PostMessage(WM_THREADCANCEL, key);
}

LRESULT CCompareView::OnThreadCancelled(UINT, WPARAM wParam, LPARAM lParam, BOOL&) {
	auto key = (UINT)wParam;
	bool removePending = lParam != 0;
	auto thread = FindThread(key);
	if (!thread || thread->Posting)
		return 0;
	if (removePending) {
		if (AtlMessageBox(GetTopLevelParent(), L"Remove the comment from the review?", IDS_TITLE, MB_ICONQUESTION | MB_OKCANCEL) != IDOK)
			return 0;
		thread->Pending = false;
		thread->PendingBody.clear();
	}
	else if (thread->Pending) {
		// editing a pending comment: it stays as it was
		thread->Draft.clear();
		thread->Editing = false;
		UpdateThread(*thread);
		m_Diff.SetFocus();
		return 0;
	}
	else if (!thread->Draft.empty() && AtlMessageBox(GetTopLevelParent(), L"Discard the comment?", IDS_TITLE, MB_ICONQUESTION | MB_OKCANCEL) != IDOK) {
		return 0;
	}
	thread->Draft.clear();
	thread->Editing = false;
	if (thread->Comments.empty()) {
		// a new one: gone
		auto& threads = m_Files[m_Current].Threads;
		threads.erase(std::find_if(threads.begin(), threads.end(), [=](auto& t) { return t.Key == key; }));
		m_Diff.RemoveAnnotation(key);
		m_Tree.Invalidate();
		if (removePending)
			UpdateThreadWindows();
	}
	else {
		UpdateThread(*thread);
	}
	m_Diff.SetFocus();
	return 0;
}

void CCompareView::OnThreadPost(UINT key) {
	auto thread = FindThread(key);
	if (!thread || thread->Posting)
		return;
	auto body = thread->Draft;
	while (!body.empty() && iswspace(body.back()))
		body.pop_back();
	if (body.empty()) {
		::MessageBeep(MB_OK);
		return;
	}
	CommentRequest request;
	request.Right = thread->Right;
	request.Line = thread->Line;
	request.StartLine = thread->StartLine;
	request.ReplyTo = thread->Id;
	request.Body = body;
	thread->Posting = true;
	UpdateThread(*thread);

	// on its own worker: showing another file doesn't stop it
	auto source = m_Source;
	auto file = m_Files[m_Current];
	int fileIndex = m_Current, generation = m_Generation;
	HWND hWnd = m_hWnd;
	m_PostWorker->Post([=](std::stop_token stop) {
		auto result = std::make_unique<PostResultData>();
		result->Generation = generation;
		result->File = fileIndex;
		result->Key = key;
		result->Ok = source->PostComment(file, request, result->Comment, result->ThreadId, stop, result->Error);
		if (!stop.stop_requested())
			CCompareView::PostResult(hWnd, WM_POSTDONE, std::move(result));
		});
}

LRESULT CCompareView::OnPostDone(UINT, WPARAM, LPARAM lParam, BOOL&) {
	std::unique_ptr<PostResultData> result(reinterpret_cast<PostResultData*>(lParam));
	// listed again since: the comment is in the new listing (if it was posted)
	if (result->Generation != m_Generation || result->File < 0 || result->File >= (int)m_Files.size())
		return 0;
	auto& threads = m_Files[result->File].Threads;
	auto thread = std::find_if(threads.begin(), threads.end(), [&](auto& t) { return t.Key == result->Key; });
	if (thread == threads.end())
		return 0;
	thread->Posting = false;
	if (!result->Ok) {
		if (result->File == m_Current)
			UpdateThread(*thread);
		ShowGitHubError(GetTopLevelParent(), L"The comment wasn't posted.\n\n" + result->Error);
		return 0;
	}
	bool isNew = thread->Comments.empty();
	bool wasPending = thread->Pending;
	thread->Pending = false;
	thread->PendingBody.clear();
	thread->Id = result->ThreadId;
	thread->Comments.push_back(std::move(result->Comment));
	thread->Draft.clear();
	thread->Editing = false;
	if (result->File == m_Current) {
		UpdateThread(*thread);
		if (isNew && m_CommentIcon)
			m_Diff.SetGutterIcon(thread->Right, (size_t)thread->Line - 1, m_CommentIcon);
		if (wasPending)
			UpdateThreadWindows();
	}
	m_Tree.Invalidate();
	return 0;
}

//
// The review being written
//

int CCompareView::GetPendingCount() const {
	int count = 0;
	for (auto& file : m_Files)
		for (auto& thread : file.Threads)
			count += thread.Pending ? 1 : 0;
	return count;
}

bool CCompareView::CanReview() const {
	return m_Source && m_Source->CanComment() && !m_Scanning && !m_Submitting && !m_Files.empty();
}

void CCompareView::UpdateThreadWindows() {
	if (m_Current < 0)
		return;
	for (auto& thread : m_Files[m_Current].Threads)
		UpdateThread(thread);
}

void CCompareView::OnThreadAddToReview(UINT key) {
	auto thread = FindThread(key);
	if (!thread || thread->Posting || !thread->Comments.empty())
		return;
	auto body = thread->Draft;
	while (!body.empty() && iswspace(body.back()))
		body.pop_back();
	if (body.empty()) {
		::MessageBeep(MB_OK);
		return;
	}
	bool first = GetPendingCount() == 0;
	thread->Pending = true;
	thread->PendingBody = body;
	thread->Draft.clear();
	thread->Editing = false;
	if (m_CommentIcon)
		m_Diff.SetGutterIcon(thread->Right, (size_t)thread->Line - 1, m_CommentIcon);
	// the first one: Ctrl+Enter in the other boxes now adds to the review too
	if (first)
		UpdateThreadWindows();
	else
		UpdateThread(*thread);
	m_Diff.SetFocus();
}

void CCompareView::OnThreadEditPending(UINT key) {
	auto thread = FindThread(key);
	if (!thread || !thread->Pending)
		return;
	thread->Editing = true;
	thread->Draft = thread->PendingBody;
	m_FocusKey = key;
	UpdateThread(*thread);
	PostMessage(WM_SHOWTHREAD, key);
	if (auto it = m_ThreadWindows.find(key); it != m_ThreadWindows.end()) {
		m_FocusKey = 0;
		it->second->FocusEditor();
	}
}

void CCompareView::OnThreadRemovePending(UINT key) {
	// not while the window's own handler runs: removing the annotation destroys it
	PostMessage(WM_THREADCANCEL, key, 1);
}

bool CCompareView::ConfirmDiscard() {
	if (!LeaveFile())
		return false;
	auto count = GetPendingCount();
	if (count == 0)
		return true;
	return AtlMessageBox(GetTopLevelParent(), std::format(L"The review being written has {} comment{} not sent yet. Discard {}?",
		count, count == 1 ? L"" : L"s", count == 1 ? L"it" : L"them").c_str(), IDS_TITLE, MB_ICONWARNING | MB_OKCANCEL) == IDOK;
}

void CCompareView::SubmitReview() {
	if (!CanReview())
		return;
	CSubmitReviewDlg dlg;
	dlg.PendingCount = GetPendingCount();
	if (dlg.DoModal(GetTopLevelParent()) != IDOK)
		return;

	std::vector<PendingComment> comments;
	for (auto& file : m_Files) {
		for (auto& thread : file.Threads) {
			if (!thread.Pending)
				continue;
			CommentRequest request;
			request.Right = thread.Right;
			request.Line = thread.Line;
			request.StartLine = thread.StartLine;
			request.Body = thread.PendingBody;
			comments.push_back({ file, request });
		}
	}
	m_Submitting = true;
	auto source = m_Source;
	auto event = dlg.Event;
	auto body = dlg.Body;
	int generation = m_Generation;
	HWND hWnd = m_hWnd;
	m_PostWorker->Post([=](std::stop_token stop) {
		auto result = std::make_unique<ReviewResult>();
		result->Generation = generation;
		result->Ok = source->SubmitReview(comments, event, body, result->Posted, stop, result->Error);
		if (!stop.stop_requested())
			CCompareView::PostResult(hWnd, WM_REVIEWDONE, std::move(result));
		});
}

LRESULT CCompareView::OnReviewDone(UINT, WPARAM, LPARAM lParam, BOOL&) {
	std::unique_ptr<ReviewResult> result(reinterpret_cast<ReviewResult*>(lParam));
	m_Submitting = false;
	if (!result->Ok) {
		ShowGitHubError(GetTopLevelParent(), L"The review wasn't submitted.\n\n" + result->Error);
		return 0;
	}
	if (result->Generation != m_Generation)
		return 0;
	// the pending comments are posted: each with its posted one, else as it was written
	for (auto& file : m_Files) {
		for (auto& thread : file.Threads) {
			if (!thread.Pending)
				continue;
			auto posted = FindPostedComment(result->Posted, file, thread);
			if (posted) {
				thread.Id = posted->Id;
				thread.Comments.push_back(posted->Comment);
				posted->Id = 0;	// matched
			}
			else {
				thread.Comments.push_back({ L"You", L"just now", thread.PendingBody });
			}
			thread.Pending = false;
			thread.PendingBody.clear();
		}
	}
	UpdateThreadWindows();
	m_Tree.Invalidate();
	AtlMessageBox(GetTopLevelParent(), L"The review was submitted.", IDS_TITLE, MB_ICONINFORMATION);
	return 0;
}

//
// The tree
//

void CCompareView::BuildTree() {
	bool all = AppSettings::Get().ShowIdentical() || (m_Source && m_Source->IsSingleFile());
	m_ShowIdentical = AppSettings::Get().ShowIdentical();

	// the folders of the shown files, under their groups (in the order they come)
	FolderNode root;
	std::vector<std::pair<std::wstring, std::unique_ptr<FolderNode>>> groups;
	for (int i = 0; i < (int)m_Files.size(); i++) {
		if ((!all && m_Files[i].Status == FileStatus::Identical) || !m_Files[i].Matches(m_FilterText))
			continue;
		auto const& path = m_Files[i].GetPath();
		auto node = &root;
		if (auto& group = m_Files[i].Group; !group.empty()) {
			auto it = std::find_if(groups.begin(), groups.end(), [&](auto& g) { return g.first == group; });
			if (it == groups.end()) {
				groups.emplace_back(group, std::make_unique<FolderNode>());
				it = groups.end() - 1;
			}
			node = it->second.get();
		}
		size_t start = 0;
		for (;;) {
			auto slash = path.find_first_of(L"\\/", start);
			if (slash == std::wstring::npos)
				break;
			auto& sub = node->Folders[path.substr(start, slash - start)];
			if (!sub)
				sub = std::make_unique<FolderNode>();
			node = sub.get();
			start = slash + 1;
		}
		node->Files.push_back(i);
	}
	// the source's separator, for the compacted folder names
	wchar_t separator = std::any_of(m_Files.begin(), m_Files.end(), [](auto& file) {
		return file.GetPath().find(L'/') != std::wstring::npos;
		}) ? L'/' : L'\\';

	m_Tree.BeginUpdate();
	m_Tree.DeleteAllItems();
	m_Folders.clear();
	m_GroupCount = groups.size();
	for (auto& [name, node] : groups)
		m_Folders.push_back(name);
	m_Items.assign(m_Files.size(), nullptr);
	auto emit = [&](auto& self, FolderNode const& node, HTLITEM parent) -> void {
		for (auto& [name, sub] : node.Folders) {
			// a chain of folders with nothing else in them is one item: src\util
			auto folder = sub.get();
			auto label = name;
			while (folder->Files.empty() && folder->Folders.size() == 1) {
				auto& [childName, child] = *folder->Folders.begin();
				label += separator + childName;
				folder = child.get();
			}
			auto item = m_Tree.InsertItem(parent, TLV_LAST, LPSTR_TEXTCALLBACK, FolderImage, FolderData(m_Folders.size()));
			m_Folders.push_back(std::move(label));
			self(self, *folder, item);
		}
		for (auto index : node.Files)
			m_Items[index] = m_Tree.InsertItem(parent, TLV_LAST, LPSTR_TEXTCALLBACK, FileImage(m_Files[index]), index);
		};
	for (size_t g = 0; g < groups.size(); g++) {
		auto item = m_Tree.InsertItem(TLV_ROOT, TLV_LAST, LPSTR_TEXTCALLBACK, -1, FolderData(g));
		emit(emit, *groups[g].second, item);
	}
	emit(emit, root, TLV_ROOT);
	m_OverviewItem = m_OverviewText.empty() ? nullptr : m_Tree.InsertItem(TLV_ROOT, TLV_FIRST, LPSTR_TEXTCALLBACK, OverviewImage, OverviewData);
	m_Tree.EndUpdate();

	SortTree();
	SelectFile(m_Current);
}

void CCompareView::UpdateTreeImages() {
	// a FileIcon's image is its value, the overview's after them (OverviewImage)
	static const UINT icons[] = { IDI_FILE_TEXT, IDI_FILE_BINARY, IDI_FILE_C, IDI_FILE_CPP, IDI_FILE_H, IDI_FILE_SCRIPT, IDI_FILE_XML, IDI_OVERVIEW };
	static_assert(_countof(icons) == OverviewImage + 1);
	int size = DpiHelper::SmallIconSize(m_hWnd);
	CImageList images;
	images.Create(size, size, ILC_COLOR32 | ILC_MASK, _countof(icons) + 1, 0);
	for (auto id : icons) {
		HICON icon = nullptr;
		::LoadIconWithScaleDown(_Module.GetResourceInstance(), MAKEINTRESOURCE(id), size, size, &icon);
		images.AddIcon(icon);
		if (icon)
			::DestroyIcon(icon);
	}
	// the system's folder icon, extracted at the view's size (SHGSI_ICON's is for the system DPI). Last (FolderImage),
	// so without it the others' indices still hold
	SHSTOCKICONINFO info{ sizeof(info) };
	if (SUCCEEDED(::SHGetStockIconInfo(SIID_FOLDER, SHGSI_ICONLOCATION, &info))) {
		HICON icon = nullptr;
		if (::SHDefExtractIconW(info.szPath, info.iIcon, 0, &icon, nullptr, size) == S_OK && icon) {
			images.AddIcon(icon);
			::DestroyIcon(icon);
		}
	}
	// the tree's list owns its image list: the one it had goes
	CImageList old = m_Tree.SetImageList(images.Detach());
	if (old)
		old.Destroy();
	m_Tree.Invalidate();
}

int CCompareView::FileImage(FileEntry const& file) {
	return (int)FileIcons::Of(file.GetPath(), file.Binary);
}

void CCompareView::SortTree() {
	m_Tree.SortChildren(TLV_ROOT, CompareTreeItems, reinterpret_cast<LPARAM>(this), true);
	UpdateOrder();
	m_Tree.Invalidate();
}

int CALLBACK CCompareView::CompareTreeItems(HTLITEM a, HTLITEM b, LPARAM view) {
	auto self = reinterpret_cast<CCompareView*>(view);
	return self->CompareItems(self->m_Tree.GetItemData(a), self->m_Tree.GetItemData(b));
}

int CCompareView::CompareItems(LPARAM a, LPARAM b) const {
	// the overview first, then folders by name (whatever the sort column)
	if ((a == OverviewData) != (b == OverviewData))
		return a == OverviewData ? -1 : 1;
	if ((a < 0) != (b < 0))
		return a < 0 ? -1 : 1;
	if (a < 0) {
		// groups in their order, before folders
		size_t ia = (size_t)(-1 - a), ib = (size_t)(-1 - b);
		if (ia < m_GroupCount || ib < m_GroupCount)
			return ia < m_GroupCount && ib < m_GroupCount ? (int)ia - (int)ib : ia < m_GroupCount ? -1 : 1;
		return CompareText(m_Folders[ia], m_Folders[ib]);
	}

	auto& fa = m_Files[a];
	auto& fb = m_Files[b];
	int c = 0;
	switch (static_cast<Column>(m_Tree.GetSortColumn())) {
		case Column::Status: c = (int)fa.Status - (int)fb.Status; break;
		case Column::Changes:
		{
			auto changes = [](FileEntry const& f) { return f.Additions < 0 ? -1 : f.Additions + f.Deletions; };
			c = changes(fa) - changes(fb);
			break;
		}
		default: break;
	}
	if (c == 0)
		c = CompareText(NamePart(fa.GetPath()), NamePart(fb.GetPath()));
	return m_Tree.GetSortDirection() < 0 ? -c : c;
}

void CCompareView::UpdateOrder() {
	// the files depth first, as the tree shows them (expanded or not)
	m_Order.clear();
	auto walk = [&](auto& self, HTLITEM parent) -> void {
		for (auto item = parent ? m_Tree.GetChildItem(parent) : m_Tree.GetRootItem(); item; item = m_Tree.GetNextSiblingItem(item)) {
			auto data = m_Tree.GetItemData(item);
			if (data >= 0)
				m_Order.push_back((int)data);
			else
				self(self, item);
		}
		};
	walk(walk, TLV_ROOT);
}

void CCompareView::SelectFile(int index) {
	if (index < 0 || index >= (int)m_Items.size() || !m_Items[index]) {
		m_Tree.DeselectAll();
		return;
	}
	m_Tree.SelectItem(m_Items[index]);
}

int CCompareView::GetCurrentRow() const {
	auto it = std::find(m_Order.begin(), m_Order.end(), m_Current);
	return it == m_Order.end() ? -1 : (int)(it - m_Order.begin());
}

bool CCompareView::CanNextFile(bool forward) const {
	if (m_Scanning || m_Order.empty())
		return false;
	int row = GetCurrentRow();
	if (row < 0)
		return forward || !m_ShowingOverview;
	return forward ? row + 1 < (int)m_Order.size() : row > 0 || m_OverviewItem;
}

bool CCompareView::NextFile(bool forward) {
	if (!CanNextFile(forward))
		return false;
	int row = GetCurrentRow();
	if (row == 0 && !forward) {
		m_Tree.SelectItem(m_OverviewItem);
		ShowOverview();
		return true;
	}
	row = row < 0 ? (forward ? 0 : (int)m_Order.size() - 1) : row + (forward ? 1 : -1);
	ShowFile(m_Order[row]);
	SelectFile(m_Order[row]);
	return true;
}

//
// Find in Files
//

bool CCompareView::CanFindInFiles() const {
	return m_Source && !m_Scanning && !m_Order.empty();
}

void CCompareView::FindInFiles(FindOptions const& options) {
	if (!CanFindInFiles() || options.Text.empty())
		return;
	StopFind();
	m_GoTo.File = -1;
	int request = ++m_FindRequest;
	m_Finding = true;
	m_FindOptions = options;
	m_FindTotal = 0;
	m_FindDone = m_FindUnread = m_FindFiles = 0;
	m_FindMatches = 0;

	// the files the tree shows, in its order; a binary one has nothing to find
	std::vector<std::pair<int, FileEntry>> files;
	for (auto index : m_Order)
		if (!m_Files[index].Binary)
			files.emplace_back(index, m_Files[index]);
	m_FindTotal = (int)files.size();
	m_Results.Clear(L"");
	UpdateFindStatus();
	ShowFindResults(true);

	auto source = m_Source;
	auto cache = m_FindCache;
	HWND hWnd = m_hWnd;
	m_FindWorker->Post([=](std::stop_token stop) {
		for (auto& [index, file] : files) {
			auto result = std::make_unique<FindFileResult>();
			result->Request = request;
			result->File = index;
			std::wstring error;
			if (source->IsPatch()) {
				std::wstring patch;
				result->Ok = source->LoadPatch(file, patch, error);
				if (result->Ok)
					result->Matches = FindInFiles::FindInPatch(patch, options);
			}
			else {
				// GitHub's and a commit's texts don't change: kept for the next search; files on disk are read again
				bool keep = source->GetLocalPath(file, false).empty() && source->GetLocalPath(file, true).empty();
				std::shared_ptr<std::array<DecodedText, 2> const> texts;
				if (keep) {
					std::lock_guard lock(cache->Lock);
					if (auto it = cache->Texts.find(index); it != cache->Texts.end())
						texts = it->second;
				}
				if (!texts) {
					auto read = std::make_shared<std::array<DecodedText, 2>>();
					result->Ok = source->LoadText(file, false, (*read)[0], stop, error)
						&& source->LoadText(file, true, (*read)[1], stop, error);
					if (result->Ok) {
						texts = read;
						if (keep) {
							std::lock_guard lock(cache->Lock);
							cache->Texts[index] = texts;
						}
					}
				}
				result->Ok = texts != nullptr;
				if (texts && !(*texts)[0].Binary && !(*texts)[1].Binary)
					result->Matches = FindInFiles::FindInFile((*texts)[0].Text, (*texts)[1].Text, file.HasSide(false), file.HasSide(true), options);
			}
			if (stop.stop_requested())
				return;
			PostResult(hWnd, WM_FINDFILE, std::move(result));
		}
		::PostMessage(hWnd, WM_FINDDONE, request, 0);
		});
}

void CCompareView::StopFind() {
	if (m_FindWorker)
		m_FindWorker->Cancel();
	++m_FindRequest;	// what's still queued is dropped
	if (m_Finding) {
		m_Finding = false;
		UpdateFindStatus();
	}
}

LRESULT CCompareView::OnFindFile(UINT, WPARAM, LPARAM lParam, BOOL&) {
	std::unique_ptr<FindFileResult> result(reinterpret_cast<FindFileResult*>(lParam));
	if (result->Request != m_FindRequest || result->File >= (int)m_Files.size())
		return 0;
	m_FindDone++;
	m_FindUnread += result->Ok ? 0 : 1;
	if (!result->Matches.empty()) {
		m_FindFiles++;
		auto& file = m_Files[result->File];
		auto path = file.GetPath();
		std::vector<CFindResultsPane::Result> rows;
		rows.reserve(result->Matches.size());
		for (auto& match : result->Matches) {
			m_FindMatches += match.Count;
			rows.push_back({ result->File, path, std::move(match) });
		}
		bool first = m_Results.GetCount() == 0;
		m_Results.Add(std::move(rows));
		if (first)
			m_Results.Select(0);
	}
	UpdateFindStatus();
	return 0;
}

LRESULT CCompareView::OnFindDone(UINT, WPARAM wParam, LPARAM, BOOL&) {
	if ((int)wParam != m_FindRequest)
		return 0;
	m_Finding = false;
	UpdateFindStatus();
	return 0;
}

void CCompareView::UpdateFindStatus() {
	auto what = std::format(L"\"{}\"{}{}", m_FindOptions.Text, m_FindOptions.MatchCase ? L", match case" : L"",
		m_FindOptions.WholeWord ? L", whole word" : L"");
	if (m_FindOptions.Sides != FindSides::Both)
		what += m_FindOptions.Sides == FindSides::New ? L", new side" : L", old side";
	auto summary = FindInFiles::Summary(m_FindMatches, m_FindFiles);
	std::wstring status;
	if (m_Finding)
		status = std::format(L"Finding {} \x2014 {} of {} files \x2014 {}", what, m_FindDone, m_FindTotal, summary);
	else if (m_FindDone < m_FindTotal)
		status = std::format(L"{} for {} (stopped after {} of {} files)", summary, what, m_FindDone, m_FindTotal);
	else
		status = std::format(L"{} for {}", summary, what);
	if (m_FindUnread)
		status += std::format(L"; {} file{} couldn't be read", m_FindUnread, m_FindUnread == 1 ? L"" : L"s");
	m_Results.SetStatus(status);
}

void CCompareView::ShowFindResults(bool show) {
	if (show == m_ResultsShown)
		return;
	m_ResultsShown = show;
	if (show) {
		m_Results.ShowWindow(SW_SHOW);
		m_RightSplitter.SetSinglePaneMode(SPLIT_PANE_NONE);
		if (!m_ResultsSplitSet) {
			// the first time: the diff keeps about two thirds (then the user's choice, while the tab is open)
			m_ResultsSplitSet = true;
			CRect rc;
			m_RightSplitter.GetClientRect(&rc);
			m_RightSplitter.SetSplitterPos(rc.Height() * 2 / 3);
		}
	}
	else {
		auto focus = ::GetFocus();
		m_RightSplitter.SetSinglePaneMode(SPLIT_PANE_TOP);
		m_Results.ShowWindow(SW_HIDE);
		// the focus was in the pane: to what's above it
		if (focus && m_Results.IsChild(focus))
			::SetFocus(m_ShowingOverview ? m_Overview.m_hWnd : m_Diff.m_hWnd);
	}
}

bool CCompareView::HasFindResults() const {
	return m_ResultsShown && m_Results.GetCount() > 0;
}

bool CCompareView::NextFindResult(bool forward) {
	if (!HasFindResults())
		return false;
	auto count = m_Results.GetCount();
	int selected = m_Results.GetSelected();
	size_t next = selected < 0 ? (forward ? 0 : count - 1) : (selected + (forward ? 1 : count - 1)) % count;
	m_Results.Select(next);
	GoToFindResult(next, false);
	return true;
}

void CCompareView::OnFindResultActivate(size_t index, bool focusDiff) {
	GoToFindResult(index, focusDiff);
}

void CCompareView::OnFindResultsClose() {
	StopFind();
	ShowFindResults(false);
}

void CCompareView::GoToFindResult(size_t index, bool focusDiff) {
	auto result = m_Results.GetResult(index);
	if (!result || result->File >= (int)m_Files.size())
		return;
	m_GoTo.File = result->File;
	m_GoTo.Match = result->Match;
	if (result->File != m_Current || m_ShowingOverview) {
		ShowFile(result->File);
		if (m_Current != result->File) {
			// stayed (unsaved merges kept)
			m_GoTo.File = -1;
			return;
		}
		SelectFile(result->File);
	}
	ApplyGoTo();	// now, if the file is shown already; else once it is
	if (focusDiff)
		m_Diff.SetFocus();
}

void CCompareView::ApplyGoTo() {
	if (m_GoTo.File < 0 || m_GoTo.File != m_Current || !HasFile() || m_Diff.IsComparing())
		return;
	auto& match = m_GoTo.Match;
	m_GoTo.File = -1;
	DFVPOS start{ match.Right, (size_t)match.Line - 1, (size_t)match.Column };
	// unified, an unchanged line is the left side's: the right one's place there
	if (m_Diff.GetLayout() == DFVL_UNIFIED && match.Right && m_Diff.GetChangeOfLine(true, start.line) < 0) {
		size_t left = start.line;
		DFVCHANGE change;
		for (size_t i = 0; m_Diff.GetChange(i, &change) && change.rightLine + change.rightCount <= start.line; i++)
			left = start.line - (change.rightLine + change.rightCount) + (change.leftLine + change.leftCount);
		start.right = FALSE;
		start.line = left;
	}
	auto end = start;
	end.column += match.Length;
	// the caret at the match's start: scrolled into view from there (not past a long line's end)
	m_Diff.SetSelection(end, start);
}

//
// What the frame asks
//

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
	UpdateDiffFont();
	// the options change the counts
	UpdateFileStats();
	// highlighting turned on or off: for the texts shown (from the diff, which has them)
	if (settings.SyntaxHighlighting() != m_SyntaxEnabled) {
		m_SyntaxEnabled = settings.SyntaxHighlighting();
		if (auto file = GetCurrentFile(); file && HasFile() && !m_Diff.IsComparing()) {
			std::vector<uint32_t> states[2];
			auto left = m_Diff.GetText(false), right = m_Diff.GetText(true);
			auto highlighter = MakeHighlighter(file->GetPath(), std::wstring_view(left, left.GetLength()),
				std::wstring_view(right, right.GetLength()), states);
			InstallHighlighter(std::move(highlighter), states);
		}
	}
	// rebuilt only when the files shown change (it forgets what was collapsed)
	if (settings.ShowIdentical() != m_ShowIdentical && !m_Scanning)
		BuildTree();
}

void CCompareView::UpdateDiffFont() {
	if (!m_Diff)
		return;
	auto& settings = AppSettings::Get();
	auto dpi = DpiHelper::GetDpi(m_hWnd);
	auto name = settings.FontName();
	auto size = std::clamp(settings.FontSize(), 6, 72);
	auto key = std::format(L"{}|{}|{}|{}|{}", name, size, settings.FontWeight(), settings.FontItalic(), dpi);
	if (key == m_DiffFontKey)
		return;
	LOGFONTW lf{};
	lf.lfHeight = -::MulDiv(size, dpi, 72);
	lf.lfWeight = std::clamp(settings.FontWeight(), 100, 900);
	lf.lfItalic = settings.FontItalic();
	lf.lfCharSet = DEFAULT_CHARSET;
	lf.lfPitchAndFamily = FIXED_PITCH | FF_MODERN;
	wcsncpy_s(lf.lfFaceName, name.empty() ? L"Consolas" : name.c_str(), _TRUNCATE);
	CFont font;
	if (!font.CreateFontIndirect(&lf))
		return;
	m_DiffFontKey = key;
	// the diff uses it from now on: the old one can go after
	m_Diff.SetFont(font, TRUE);
	if (!m_DiffFont.IsNull())
		m_DiffFont.DeleteObject();
	m_DiffFont.Attach(font.Detach());
}

LRESULT CCompareView::OnDpiChanged(UINT, WPARAM, LPARAM, BOOL& bHandled) {
	UpdateDiffFont();
	UpdateTreeImages();
	bHandled = FALSE;
	return 0;
}

std::wstring CCompareView::GetTitle() const {
	auto title = !m_Title.empty() ? m_Title : m_Source ? m_Source->GetTitle() : L"";
	// merged, not saved
	return IsModified() ? title + L" *" : title;
}

void CCompareView::GetStatusTexts(std::wstring (&texts)[StatusCount]) const {
	for (auto& text : texts)
		text.clear();
	if (!m_Source)
		return;
	bool single = m_Source->IsSingleFile();
	auto file = GetCurrentFile();
	auto description = m_Description.empty() ? m_Source->GetDescription() : m_Description;

	texts[StatusDescription] = !single && file ? file->GetPath() + L"  \u2014  " + description : description;

	if (m_Scanning) {
		texts[StatusFile] = std::format(L"Listing: {} files", m_Progress ? m_Progress->load() : 0);
	}
	else if (m_Patching) {
		texts[StatusFile] = std::format(L"Patch: {} of {} files", m_PatchProgress ? m_PatchProgress->load() : 0, m_PatchTotal);
	}
	else if (!single) {
		int row = GetCurrentRow();
		auto count = m_Order.size();
		texts[StatusFile] = m_ShowingOverview ? std::wstring(L"Overview")
			: row >= 0 ? std::format(L"File {} of {}", row + 1, count) : std::format(L"{} file{}", count, count == 1 ? L"" : L"s");
		if (!m_FilterText.empty())
			texts[StatusFile] += L" (filtered)";
	}

	if (m_ShowingOverview)
		return;
	if (m_Loading)
		texts[StatusChange] = L"Loading...";
	else if (!m_Error.empty())
		texts[StatusChange] = file && file->Binary ? L"Binary" : L"Can't read";
	else if (!file)
		texts[StatusChange] = m_Scanning ? L"" : L"No differences";
	else if (m_Diff.IsComparing())
		texts[StatusChange] = L"Comparing...";
	else {
		DFVINFO info{};
		m_Diff.GetInfo(&info);
		if (info.changes == 0)
			texts[StatusChange] = L"Identical";
		else if (auto current = m_Diff.GetCurrentChange(); current >= 0)
			texts[StatusChange] = std::format(L"Change {} of {}", current + 1, info.changes);
		else
			texts[StatusChange] = std::format(L"{} change{}", info.changes, info.changes == 1 ? L"" : L"s");
		if (IsModified())
			texts[StatusChange] += L" \u00B7 modified";
		texts[StatusLines] = std::format(L"+{} -{}", info.inserted, info.deleted);
		auto left = m_Encodings[0], right = m_Encodings[1];
		// a side the file isn't on has no encoding to speak of
		if (!file->HasSide(false))
			left = right;
		else if (!file->HasSide(true))
			right = left;
		texts[StatusEncoding] = left == right ? TextDecoder::EncodingName(left)
			: std::format(L"{} -> {}", TextDecoder::EncodingName(left), TextDecoder::EncodingName(right));
		// the language, when it's highlighted
		if (auto language = SyntaxHighlighter::GetName(m_Highlighter ? m_Highlighter->GetLanguage() : nullptr); *language)
			texts[StatusEncoding] += std::wstring(L"  \u00B7  ") + language;
	}
}

std::wstring CCompareView::GetPatchName() const {
	auto file = GetCurrentFile();
	if (!file)
		return L"changes.patch";
	return std::wstring(NamePart(file->GetPath())) + L".patch";
}

ATL::CString CCompareView::GetUnifiedDiff() const {
	auto file = GetCurrentFile();
	if (!file || !HasFile())
		return L"";
	// as git names them: a/ and b/, and /dev/null for a side the file isn't on
	auto left = file->HasSide(false) ? L"a/" + m_Source->GetPatchPath(*file, false) : L"/dev/null";
	auto right = file->HasSide(true) ? L"b/" + m_Source->GetPatchPath(*file, true) : L"/dev/null";
	return m_Diff.GetUnifiedDiff(3, left.c_str(), right.c_str());
}
