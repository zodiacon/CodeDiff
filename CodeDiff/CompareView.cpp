#include "pch.h"
#include "resource.h"
#include "CompareView.h"
#include "AppSettings.h"
#include <ListViewhelper.h>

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

	// the file name and the folder it's in, either separator
	std::wstring_view NamePart(std::wstring const& path) {
		auto slash = path.find_last_of(L"\\/");
		return slash == std::wstring::npos ? std::wstring_view(path) : std::wstring_view(path).substr(slash + 1);
	}

	std::wstring_view FolderPart(std::wstring const& path) {
		auto slash = path.find_last_of(L"\\/");
		return slash == std::wstring::npos ? std::wstring_view() : std::wstring_view(path).substr(0, slash);
	}

	int CompareText(std::wstring_view a, std::wstring_view b) {
		return ::CompareStringEx(LOCALE_NAME_USER_DEFAULT, NORM_IGNORECASE | SORT_DIGITSASNUMBERS,
			a.data(), (int)a.size(), b.data(), (int)b.size(), nullptr, nullptr, 0) - CSTR_EQUAL;
	}

	// the list's default order: by folder, then name (a folder's files together)
	int CompareByPath(FileEntry const& a, FileEntry const& b) {
		if (int c = CompareText(FolderPart(a.GetPath()), FolderPart(b.GetPath())); c)
			return c;
		return CompareText(NamePart(a.GetPath()), NamePart(b.GetPath()));
	}
}

void CCompareView::OnFinalMessage(HWND) {
	delete this;
}

LRESULT CCompareView::OnCreate(UINT, WPARAM, LPARAM, BOOL&) {
	m_Worker = std::make_unique<BackgroundWorker>();

	m_Splitter.Create(m_hWnd, rcDefault, nullptr, WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | WS_CLIPSIBLINGS);
	m_List.Create(m_Splitter, rcDefault, nullptr, WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | WS_CLIPSIBLINGS | WS_TABSTOP |
		LVS_REPORT | LVS_OWNERDATA | LVS_SINGLESEL | LVS_SHOWSELALWAYS);
	m_List.SetExtendedListViewStyle(LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_HEADERDRAGDROP | LVS_EX_INFOTIP);
	struct {
		PCWSTR Name;
		int Width;	// at 96 DPI
		int Format;
	} const columns[] = {
		{ L"Name", 170, LVCFMT_LEFT },
		{ L"Folder", 130, LVCFMT_LEFT },
		{ L"Status", 70, LVCFMT_LEFT },
		{ L"Changes", 80, LVCFMT_RIGHT },
	};
	static_assert(_countof(columns) == (int)Column::_Count);
	auto dpi = DpiHelper::GetDpi(m_hWnd);
	for (int i = 0; i < _countof(columns); i++)
		m_List.InsertColumn(i, columns[i].Name, columns[i].Format, DpiHelper::Scale(columns[i].Width, dpi));
	ListViewHelper::EnableColumnDpiScaling(m_List);

	m_Diff.Create(m_Splitter, rcDefault, nullptr, WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_CLIPCHILDREN);
	m_Splitter.SetSplitterPanes(m_List, m_Diff);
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
		m_List.SetFocus();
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
	UpdateFileStats();
	return 0;
}

LRESULT CCompareView::OnCustomDraw(int, LPNMHDR hdr, BOOL& bHandled) {
	if (hdr->hwndFrom != m_List) {
		bHandled = FALSE;
		return 0;
	}
	auto cd = reinterpret_cast<NMLVCUSTOMDRAW*>(hdr);
	switch (cd->nmcd.dwDrawStage) {
		case CDDS_PREPAINT:
			return CDRF_NOTIFYITEMDRAW;

		case CDDS_ITEMPREPAINT:
		{
			auto row = (int)cd->nmcd.dwItemSpec;
			if (row < 0 || row >= (int)m_Rows.size())
				break;
			// as git colors them: added green, deleted red; identical ones dimmed
			bool dark = WTLHelper::IsDarkMode();
			switch (m_Files[m_Rows[row]].Status) {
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

LRESULT CCompareView::OnListReturn(int, LPNMHDR hdr, BOOL& bHandled) {
	if (hdr->hwndFrom != m_List) {
		bHandled = FALSE;
		return 0;
	}
	// Enter: to the diff
	m_Diff.SetFocus();
	return 0;
}

bool CCompareView::OnDoubleClickList(HWND, int row, int, POINT const&) {
	if (row >= 0)
		m_Diff.SetFocus();
	return true;
}

void CCompareView::OnStateChanged(HWND hWnd, int from, int to, UINT oldState, UINT newState) {
	// the list is rebuilt when the scan is done: what's selected meanwhile isn't loaded
	if (hWnd != m_List || m_Scanning || from != to || from < 0 || from >= (int)m_Rows.size())
		return;
	if ((newState & LVIS_SELECTED) && !(oldState & LVIS_SELECTED))
		ShowFile(m_Rows[from]);
}

//
// The comparison
//

void CCompareView::Open(std::shared_ptr<IDiffSource> source, std::wstring const& keepPath) {
	m_Source = std::move(source);
	m_Splitter.SetSinglePaneMode(m_Source->IsSingleFile() ? SPLIT_PANE_RIGHT : SPLIT_PANE_NONE);
	m_Files.clear();
	m_Rows.clear();
	m_List.SetItemCount(0);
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
		result->Ok = source->Enumerate(result->Files, *progress, stop, result->Error);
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
		// what was shown stays
		AtlMessageBox(GetTopLevelParent(), result->Error.c_str(), IDS_TITLE, MB_ICONERROR);
		return 0;
	}

	m_Files = std::move(result->Files);
	m_Current = -1;
	BuildRows();

	// the file shown before, else the first
	int row = -1;
	if (!result->KeepPath.empty()) {
		for (int i = 0; i < (int)m_Rows.size(); i++)
			if (::_wcsicmp(m_Files[m_Rows[i]].GetPath().c_str(), result->KeepPath.c_str()) == 0) {
				row = i;
				break;
			}
	}
	if (row < 0 && !m_Rows.empty())
		row = 0;
	if (row >= 0) {
		ShowFile(m_Rows[row]);
		SelectRow(row);
	}
	else {
		ClearDiff(m_Files.empty() ? L"No files" : L"No differences");
	}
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
		RedrawFile(m_Current);
		return 0;
	}

	m_Encodings[0] = result->Texts[0].Encoding;
	m_Encodings[1] = result->Texts[1].Encoding;
	auto& left = result->Texts[0].Text;
	auto& right = result->Texts[1].Text;
	m_Diff.SetTitles(titles[0].c_str(), titles[1].c_str());
	m_Diff.SetTexts(left.c_str(), right.c_str(), (int)left.size(), (int)right.size());
	if (!m_Diff.IsComparing())
		UpdateFileStats();
	return 0;
}

void CCompareView::ClearDiff(std::wstring const& leftTitle, std::wstring const& rightTitle) {
	m_Diff.SetTitles(leftTitle.c_str(), rightTitle.c_str());
	m_Diff.SetTexts(L"", L"", 0, 0);
}

void CCompareView::UpdateFileStats() {
	if (!HasFile() || m_Diff.IsComparing())
		return;
	DFVINFO info{};
	m_Diff.GetInfo(&info);
	auto& file = m_Files[m_Current];
	file.Additions = (int)info.inserted;
	file.Deletions = (int)info.deleted;
	RedrawFile(m_Current);
}

bool CCompareView::HasFile() const {
	return m_Current >= 0 && !m_Loading && m_Error.empty();
}

FileEntry const* CCompareView::GetCurrentFile() const {
	return m_Current >= 0 && m_Current < (int)m_Files.size() ? &m_Files[m_Current] : nullptr;
}

//
// The list
//

void CCompareView::BuildRows() {
	bool all = AppSettings::Get().ShowIdentical() || (m_Source && m_Source->IsSingleFile());
	m_Rows.clear();
	for (int i = 0; i < (int)m_Files.size(); i++)
		if (all || m_Files[i].Status != FileStatus::Identical)
			m_Rows.push_back(i);
	DoSort(GetSortInfo(m_List));
	m_List.SetItemCountEx((int)m_Rows.size(), LVSICF_NOSCROLL);
	m_List.Invalidate();
	SelectRow(GetCurrentRow());
}

void CCompareView::DoSort(SortInfo const* si) {
	int column = si ? si->SortColumn : -1;
	bool ascending = si ? si->SortAscending : true;
	auto compare = [&](int ia, int ib) {
		auto& a = m_Files[ia];
		auto& b = m_Files[ib];
		int c = 0;
		switch (static_cast<Column>(column)) {
			case Column::Name: c = CompareText(NamePart(a.GetPath()), NamePart(b.GetPath())); break;
			case Column::Status: c = (int)a.Status - (int)b.Status; break;
			case Column::Changes:
			{
				auto changes = [](FileEntry const& f) { return f.Additions < 0 ? -1 : f.Additions + f.Deletions; };
				c = changes(a) - changes(b);
				break;
			}
			default: break;
		}
		if (c == 0)
			c = CompareByPath(a, b);
		return ascending ? c < 0 : c > 0;
		};
	std::stable_sort(m_Rows.begin(), m_Rows.end(), compare);

	// a column was clicked: the file shown stays selected
	if (si) {
		SelectRow(GetCurrentRow());
		m_List.Invalidate();
	}
}

CString CCompareView::GetColumnText(HWND, int row, int col) const {
	if (row < 0 || row >= (int)m_Rows.size())
		return L"";
	auto& file = m_Files[m_Rows[row]];
	switch (static_cast<Column>(col)) {
		case Column::Name: return CString(NamePart(file.GetPath()).data(), (int)NamePart(file.GetPath()).size());
		case Column::Folder:
		{
			auto folder = FolderPart(file.GetPath());
			return CString(folder.data(), (int)folder.size());
		}
		case Column::Status:
			if (file.Status == FileStatus::Renamed)
				return CString(L"Renamed from ") + NamePart(file.OldPath).data();
			return StatusName(file.Status);
		case Column::Changes:
			if (file.Binary)
				return L"Binary";
			if (file.Additions < 0)
				return L"";
			return std::format(L"+{} -{}", file.Additions, file.Deletions).c_str();
	}
	return L"";
}

void CCompareView::SelectRow(int row) {
	if (row < 0) {
		m_List.SetItemState(-1, 0, LVIS_SELECTED);
		return;
	}
	m_List.SetItemState(row, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
	m_List.EnsureVisible(row, FALSE);
}

int CCompareView::GetCurrentRow() const {
	auto it = std::find(m_Rows.begin(), m_Rows.end(), m_Current);
	return it == m_Rows.end() ? -1 : (int)(it - m_Rows.begin());
}

void CCompareView::RedrawFile(int index) {
	auto it = std::find(m_Rows.begin(), m_Rows.end(), index);
	if (it != m_Rows.end()) {
		int row = (int)(it - m_Rows.begin());
		m_List.RedrawItems(row, row);
	}
}

bool CCompareView::CanNextFile(bool forward) const {
	if (m_Scanning || m_Rows.empty())
		return false;
	int row = GetCurrentRow();
	if (row < 0)
		return true;
	return forward ? row + 1 < (int)m_Rows.size() : row > 0;
}

bool CCompareView::NextFile(bool forward) {
	if (!CanNextFile(forward))
		return false;
	int row = GetCurrentRow();
	row = row < 0 ? (forward ? 0 : (int)m_Rows.size() - 1) : row + (forward ? 1 : -1);
	ShowFile(m_Rows[row]);
	SelectRow(row);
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
	if (!m_Files.empty() && !m_Scanning)
		BuildRows();
}

std::wstring CCompareView::GetTitle() const {
	return m_Source ? m_Source->GetTitle() : L"";
}

void CCompareView::GetStatusTexts(std::wstring (&texts)[StatusCount]) const {
	for (auto& text : texts)
		text.clear();
	if (!m_Source)
		return;
	bool single = m_Source->IsSingleFile();
	auto file = GetCurrentFile();

	texts[StatusDescription] = !single && file ? file->GetPath() + L"  \u2014  " + m_Source->GetDescription() : m_Source->GetDescription();

	if (m_Scanning) {
		texts[StatusFile] = std::format(L"Scanning: {} files", m_Progress ? m_Progress->load() : 0);
	}
	else if (!single) {
		int row = GetCurrentRow();
		auto count = m_Rows.size();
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
