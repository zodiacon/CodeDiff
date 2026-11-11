#include "pch.h"
#include "resource.h"
#include "CompareView.h"
#include "AppSettings.h"
#include <map>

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

	m_Splitter.Create(m_hWnd, rcDefault, nullptr, WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | WS_CLIPSIBLINGS);
	m_Tree.Create(m_Splitter, rcDefault, nullptr, WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | WS_CLIPSIBLINGS | WS_TABSTOP);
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
	};
	static_assert(_countof(columns) == (int)Column::_Count);
	auto dpi = DpiHelper::GetDpi(m_hWnd);
	for (int i = 0; i < _countof(columns); i++) {
		m_Tree.InsertColumn(i, columns[i].Name, DpiHelper::Scale(columns[i].Width, dpi), columns[i].Format);
		m_Tree.SetColumnSortable(i, true);
	}
	UpdateTreeColors();

	m_Diff.Create(m_Splitter, rcDefault, nullptr, WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_CLIPCHILDREN);
	m_Splitter.SetSplitterPanes(m_Tree, m_Diff);
	ApplySettings();
	return 0;
}

LRESULT CCompareView::OnDestroy(UINT, WPARAM, LPARAM, BOOL& bHandled) {
	if (m_Source && !m_Source->IsSingleFile()) {
		auto& settings = AppSettings::Get();
		settings.FileListWidth(m_Splitter.GetSplitterPosPct());
	}
	// waits for a job still running; then no more results come, and those posted are dropped
	m_Worker.reset();
	MSG msg;
	while (::PeekMessage(&msg, m_hWnd, WM_ENUMDONE, WM_LOADDONE, PM_REMOVE)) {
		if (msg.message == WM_ENUMDONE)
			delete reinterpret_cast<EnumResult*>(msg.lParam);
		else
			delete reinterpret_cast<LoadResult*>(msg.lParam);
	}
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

LRESULT CCompareView::OnDiffDone(int, LPNMHDR, BOOL&) {
	if (m_HighlightPending)
		InstallHighlighter(std::move(m_PendingHighlighter), m_PendingStates);
	UpdateFileStats();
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
	if (data < 0) {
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
	if (data >= 0)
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
		AtlMessageBox(GetTopLevelParent(), result->Error.c_str(), IDS_TITLE, MB_ICONERROR);
		return 0;
	}

	auto& listing = result->Listing;
	m_Files = std::move(listing.Files);
	m_Title = std::move(listing.Title);
	m_Description = std::move(listing.Description);
	m_Current = -1;
	BuildTree();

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
		result->Ok = source->LoadText(file, false, result->Texts[0], stop, result->Error)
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
		AtlMessageBox(GetTopLevelParent(), result->Error.c_str(), IDS_TITLE, MB_ICONERROR);
		return 0;
	}
	if (result->Texts[0].Binary || result->Texts[1].Binary) {
		m_Error = L"Binary file";
		file.Binary = true;
		ClearDiff(L"(binary) " + titles[0], L"(binary) " + titles[1]);
		m_Tree.Invalidate();
		return 0;
	}

	m_Encodings[0] = result->Texts[0].Encoding;
	m_Encodings[1] = result->Texts[1].Encoding;
	auto& left = result->Texts[0].Text;
	auto& right = result->Texts[1].Text;
	std::vector<uint32_t> states[2];
	auto highlighter = MakeHighlighter(file.GetPath(), left, right, states);
	m_Diff.SetTitles(titles[0].c_str(), titles[1].c_str());
	m_Diff.SetTexts(left.c_str(), right.c_str(), (int)left.size(), (int)right.size());
	if (m_Diff.IsComparing()) {
		// the old texts are shown until the compare is done (DFVN_DIFFDONE)
		m_PendingHighlighter = std::move(highlighter);
		m_PendingStates[0] = std::move(states[0]);
		m_PendingStates[1] = std::move(states[1]);
		m_HighlightPending = true;
	}
	else {
		InstallHighlighter(std::move(highlighter), states);
		UpdateFileStats();
	}
	return 0;
}

void CCompareView::ClearDiff(std::wstring const& leftTitle, std::wstring const& rightTitle) {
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
// The tree
//

void CCompareView::BuildTree() {
	bool all = AppSettings::Get().ShowIdentical() || (m_Source && m_Source->IsSingleFile());
	m_ShowIdentical = AppSettings::Get().ShowIdentical();

	// the folders of the shown files
	FolderNode root;
	for (int i = 0; i < (int)m_Files.size(); i++) {
		if (!all && m_Files[i].Status == FileStatus::Identical)
			continue;
		auto const& path = m_Files[i].GetPath();
		auto node = &root;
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
			auto item = m_Tree.InsertItem(parent, TLV_LAST, LPSTR_TEXTCALLBACK, -1, FolderData(m_Folders.size()));
			m_Folders.push_back(std::move(label));
			self(self, *folder, item);
		}
		for (auto index : node.Files)
			m_Items[index] = m_Tree.InsertItem(parent, TLV_LAST, LPSTR_TEXTCALLBACK, -1, index);
		};
	emit(emit, root, TLV_ROOT);
	m_Tree.EndUpdate();

	SortTree();
	SelectFile(m_Current);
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
	// folders first, by name (whatever the sort column)
	if ((a < 0) != (b < 0))
		return a < 0 ? -1 : 1;
	if (a < 0)
		return CompareText(m_Folders[-1 - a], m_Folders[-1 - b]);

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
		return true;
	return forward ? row + 1 < (int)m_Order.size() : row > 0;
}

bool CCompareView::NextFile(bool forward) {
	if (!CanNextFile(forward))
		return false;
	int row = GetCurrentRow();
	row = row < 0 ? (forward ? 0 : (int)m_Order.size() - 1) : row + (forward ? 1 : -1);
	ShowFile(m_Order[row]);
	SelectFile(m_Order[row]);
	return true;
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

std::wstring CCompareView::GetTitle() const {
	if (!m_Title.empty())
		return m_Title;
	return m_Source ? m_Source->GetTitle() : L"";
}

void CCompareView::GetStatusTexts(std::wstring (&texts)[StatusCount]) const {
	for (auto& text : texts)
		text.clear();
	if (!m_Source)
		return;
	bool single = m_Source->IsSingleFile();
	auto file = GetCurrentFile();
	auto description = m_Description.empty() ? m_Source->GetDescription() : m_Description;

	texts[StatusDescription] = !single && file ? file->GetPath() + L"  —  " + description : description;

	if (m_Scanning) {
		texts[StatusFile] = std::format(L"Listing: {} files", m_Progress ? m_Progress->load() : 0);
	}
	else if (!single) {
		int row = GetCurrentRow();
		auto count = m_Order.size();
		texts[StatusFile] = row >= 0 ? std::format(L"File {} of {}", row + 1, count) : std::format(L"{} file{}", count, count == 1 ? L"" : L"s");
	}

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
