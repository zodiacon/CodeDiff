#include "pch.h"
#include "LocalSources.h"

namespace {
	std::wstring Combine(std::wstring const& root, std::wstring const& relative) {
		if (relative.empty())
			return root;
		if (!root.empty() && (root.back() == L'\\' || root.back() == L'/'))
			return root + relative;
		return root + L'\\' + relative;
	}

	std::wstring WithoutTrailingSlash(std::wstring path) {
		// but keep a drive's root (C:\)
		while (path.size() > 3 && (path.back() == L'\\' || path.back() == L'/'))
			path.pop_back();
		return path;
	}

	std::wstring FolderName(std::wstring const& path) {
		auto name = ::PathFindFileNameW(path.c_str());
		return *name ? name : path;
	}

	// the same bytes; false if they differ or either can't be read (it shows as changed: the user sees why when it loads)
	bool SameContents(std::wstring const& left, std::wstring const& right, std::stop_token const& stop) {
		CAtlFile files[2];
		if (FAILED(files[0].Create(left.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN))
			|| FAILED(files[1].Create(right.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN)))
			return false;
		const DWORD chunk = 1 << 16;
		auto buffers = std::make_unique<BYTE[]>(chunk * 2);
		for (;;) {
			if (stop.stop_requested())
				return false;
			DWORD read[2]{};
			if (FAILED(files[0].Read(buffers.get(), chunk, read[0])) || FAILED(files[1].Read(buffers.get() + chunk, chunk, read[1])))
				return false;
			if (read[0] != read[1] || ::memcmp(buffers.get(), buffers.get() + chunk, read[0]) != 0)
				return false;
			if (read[0] < chunk)
				return true;
		}
	}

	std::vector<std::wstring> SplitList(std::wstring const& list) {
		std::vector<std::wstring> items;
		size_t start = 0;
		while (start <= list.size()) {
			auto end = list.find(L';', start);
			if (end == std::wstring::npos)
				end = list.size();
			auto item = list.substr(start, end - start);
			while (!item.empty() && iswspace(item.back()))
				item.pop_back();
			while (!item.empty() && iswspace(item.front()))
				item.erase(item.begin());
			if (!item.empty())
				items.push_back(std::move(item));
			start = end + 1;
		}
		return items;
	}

	int ComparePaths(std::wstring const& a, std::wstring const& b) {
		return ::CompareStringOrdinal(a.c_str(), (int)a.size(), b.c_str(), (int)b.size(), TRUE) - CSTR_EQUAL;
	}
}

bool LoadLocalText(std::wstring const& path, DecodedText& text, std::wstring& error) {
	std::string bytes;
	if (!TextDecoder::ReadFile(path.c_str(), bytes, error)) {
		error = path + L"\n\n" + error;
		return false;
	}
	text = TextDecoder::Decode(bytes);
	return true;
}

//
// LocalFilePairSource
//

LocalFilePairSource::LocalFilePairSource(std::wstring left, std::wstring right) : m_Paths{ std::move(left), std::move(right) } {
}

std::wstring LocalFilePairSource::GetTitle() const {
	auto left = ::PathFindFileNameW(m_Paths[0].c_str()), right = ::PathFindFileNameW(m_Paths[1].c_str());
	if (::_wcsicmp(left, right) == 0)
		return left;
	return std::format(L"{} \u2194 {}", left, right);
}

std::wstring LocalFilePairSource::GetDescription() const {
	return m_Paths[0] + L"  \u2194  " + m_Paths[1];
}

std::wstring LocalFilePairSource::GetDisplayPath(FileEntry const&, bool right) const {
	return m_Paths[right];
}

std::wstring LocalFilePairSource::GetPatchPath(FileEntry const&, bool right) const {
	// paths with drive letters mean little to a patch tool
	return ::PathFindFileNameW(m_Paths[right].c_str());
}

std::shared_ptr<IDiffSource> LocalFilePairSource::Swapped() const {
	return std::make_shared<LocalFilePairSource>(m_Paths[1], m_Paths[0]);
}

bool LocalFilePairSource::Enumerate(SourceListing& listing, std::atomic<int>& progress, std::stop_token, std::wstring&) const {
	auto& files = listing.Files;
	FileEntry file;
	file.OldPath = m_Paths[0];
	file.NewPath = m_Paths[1];
	files.assign(1, std::move(file));
	progress = 1;
	return true;
}

bool LocalFilePairSource::LoadText(FileEntry const&, bool right, DecodedText& text, std::stop_token, std::wstring& error) const {
	return LoadLocalText(m_Paths[right], text, error);
}

//
// LocalFolderSource
//

LocalFolderSource::LocalFolderSource(std::wstring left, std::wstring right, std::wstring const& ignore) :
	LocalFolderSource(std::move(left), std::move(right), SplitList(ignore)) {
}

LocalFolderSource::LocalFolderSource(std::wstring left, std::wstring right, std::vector<std::wstring> ignore) :
	m_Roots{ WithoutTrailingSlash(std::move(left)), WithoutTrailingSlash(std::move(right)) }, m_Ignore(std::move(ignore)) {
}

std::wstring LocalFolderSource::GetTitle() const {
	auto left = FolderName(m_Roots[0]), right = FolderName(m_Roots[1]);
	if (::_wcsicmp(left.c_str(), right.c_str()) == 0)
		return left + L"\\";
	return std::format(L"{}\\ \u2194 {}\\", left, right);
}

std::wstring LocalFolderSource::GetDescription() const {
	return m_Roots[0] + L"  \u2194  " + m_Roots[1];
}

std::wstring LocalFolderSource::GetDisplayPath(FileEntry const& file, bool right) const {
	auto& path = right ? file.NewPath : file.OldPath;
	return path.empty() ? std::wstring() : Combine(m_Roots[right], path);
}

std::wstring LocalFolderSource::GetLocalPath(FileEntry const& file, bool right) const {
	auto& path = file.HasSide(right) ? (right ? file.NewPath : file.OldPath) : file.GetPath();
	return path.empty() ? std::wstring() : Combine(m_Roots[right], path);
}

std::wstring LocalFolderSource::GetPatchPath(FileEntry const& file, bool right) const {
	auto path = right ? file.NewPath : file.OldPath;
	std::replace(path.begin(), path.end(), L'\\', L'/');
	return path;
}

std::shared_ptr<IDiffSource> LocalFolderSource::Swapped() const {
	return std::shared_ptr<IDiffSource>(new LocalFolderSource(m_Roots[1], m_Roots[0], m_Ignore));
}

bool LocalFolderSource::IsIgnored(PCWSTR name) const {
	for (auto& ignored : m_Ignore)
		if (ignored.find_first_of(L"*?") != std::wstring::npos ? ::PathMatchSpecW(name, ignored.c_str()) != FALSE : ::_wcsicmp(name, ignored.c_str()) == 0)
			return true;
	return false;
}

bool LocalFolderSource::Scan(std::wstring const& root, std::vector<Found>& files, std::atomic<int>& progress, std::stop_token stop, std::wstring& error) const {
	auto attributes = ::GetFileAttributesW(root.c_str());
	if (attributes == INVALID_FILE_ATTRIBUTES || !(attributes & FILE_ATTRIBUTE_DIRECTORY)) {
		error = std::format(L"{}\n\n{}", root, attributes == INVALID_FILE_ATTRIBUTES ? TextDecoder::ErrorMessage(::GetLastError()) : L"is not a folder.");
		return false;
	}

	// the folders still to look in, relative to the root
	std::vector<std::wstring> folders{ L"" };
	while (!folders.empty()) {
		if (stop.stop_requested())
			return false;
		auto folder = std::move(folders.back());
		folders.pop_back();

		WIN32_FIND_DATAW data;
		wil::unique_hfind find(::FindFirstFileExW(Combine(Combine(root, folder), L"*").c_str(), FindExInfoBasic, &data,
			FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH));
		if (!find) {
			// a subfolder that can't be read (access denied) is left out; the root itself is an error
			if (folder.empty()) {
				error = std::format(L"{}\n\n{}", root, TextDecoder::ErrorMessage(::GetLastError()));
				return false;
			}
			continue;
		}
		do {
			if (::wcscmp(data.cFileName, L".") == 0 || ::wcscmp(data.cFileName, L"..") == 0 || IsIgnored(data.cFileName))
				continue;
			auto path = Combine(folder, data.cFileName);
			if (path.front() == L'\\')
				path.erase(0, 1);
			if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
				if (!(data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT))
					folders.push_back(std::move(path));
			}
			else {
				files.push_back({ std::move(path), ((ULONGLONG)data.nFileSizeHigh << 32) | data.nFileSizeLow });
				progress++;
			}
		} while (::FindNextFileW(find.get(), &data));
	}
	std::sort(files.begin(), files.end(), [](auto& a, auto& b) { return ComparePaths(a.Path, b.Path) < 0; });
	return true;
}

bool LocalFolderSource::Enumerate(SourceListing& listing, std::atomic<int>& progress, std::stop_token stop, std::wstring& error) const {
	auto& files = listing.Files;
	std::vector<Found> found[2];
	if (!Scan(m_Roots[0], found[0], progress, stop, error) || !Scan(m_Roots[1], found[1], progress, stop, error))
		return false;

	// both sorted: walk them together
	files.clear();
	size_t left = 0, right = 0;
	auto& lefts = found[0];
	auto& rights = found[1];
	while (left < lefts.size() || right < rights.size()) {
		if (stop.stop_requested())
			return false;
		int compare = left == lefts.size() ? 1 : right == rights.size() ? -1 : ComparePaths(lefts[left].Path, rights[right].Path);
		FileEntry file;
		if (compare < 0) {
			file.OldPath = std::move(lefts[left++].Path);
			file.Status = FileStatus::Deleted;
		}
		else if (compare > 0) {
			file.NewPath = std::move(rights[right++].Path);
			file.Status = FileStatus::Added;
		}
		else {
			auto& l = lefts[left++];
			auto& r = rights[right++];
			bool same = l.Size == r.Size && SameContents(Combine(m_Roots[0], l.Path), Combine(m_Roots[1], r.Path), stop);
			file.OldPath = std::move(l.Path);
			file.NewPath = std::move(r.Path);
			file.Status = same ? FileStatus::Identical : FileStatus::Modified;
			if (same)
				file.Additions = file.Deletions = 0;
		}
		files.push_back(std::move(file));
	}
	return !stop.stop_requested();
}

bool LocalFolderSource::LoadText(FileEntry const& file, bool right, DecodedText& text, std::stop_token, std::wstring& error) const {
	text = {};
	if (!file.HasSide(right))
		return true;
	return LoadLocalText(GetDisplayPath(file, right), text, error);
}
