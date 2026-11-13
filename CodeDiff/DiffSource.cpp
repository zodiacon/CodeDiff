#include "pch.h"
#include "DiffSource.h"
#include "PatchReader.h"

FileEntry FileEntry::Swapped() const {
	FileEntry file(*this);
	std::swap(file.OldPath, file.NewPath);
	std::swap(file.OldRef, file.NewRef);
	std::swap(file.Additions, file.Deletions);
	if (Status == FileStatus::Added)
		file.Status = FileStatus::Deleted;
	else if (Status == FileStatus::Deleted)
		file.Status = FileStatus::Added;
	for (auto& thread : file.Threads)
		thread.Right = !thread.Right;
	return file;
}

std::shared_ptr<IDiffSource> IDiffSource::Swapped() const {
	return std::make_shared<SwappedSource>(shared_from_this());
}

std::wstring SwappedSource::GetTitle() const {
	return m_Inner->GetTitle() + L" (swapped)";
}

std::wstring SwappedSource::GetDescription() const {
	return m_Inner->GetDescription() + L" (swapped)";
}

bool SwappedSource::Enumerate(SourceListing& listing, std::atomic<int>& progress, std::stop_token stop, std::wstring& error) const {
	if (!m_Inner->Enumerate(listing, progress, stop, error))
		return false;
	for (auto& file : listing.Files)
		file = file.Swapped();
	if (!listing.Title.empty())
		listing.Title += L" (swapped)";
	if (!listing.Description.empty())
		listing.Description += L" (swapped)";
	return true;
}

PostedComment* FindPostedComment(std::vector<PostedComment>& posted, FileEntry const& file, ReviewThread const& thread) {
	auto normalized = [](std::wstring text) {
		std::erase(text, L'\r');
		while (!text.empty() && iswspace(text.back()))
			text.pop_back();
		return text;
		};
	auto body = normalized(thread.PendingBody);
	for (auto& p : posted) {
		if (!p.Id || (p.Path != file.GetPath() && p.Path != file.OldPath))
			continue;
		if (p.Line ? p.Right == thread.Right && p.Line == thread.Line : normalized(p.Comment.Body) == body)
			return &p;
	}
	return nullptr;
}

bool FileEntry::Matches(std::wstring_view filter) const {
	if (filter.empty())
		return true;
	auto has = [&](std::wstring const& path) {
		return !path.empty() && ::FindNLSStringEx(LOCALE_NAME_INVARIANT, FIND_FROMSTART | LINGUISTIC_IGNORECASE, path.c_str(), (int)path.size(),
			filter.data(), (int)filter.size(), nullptr, nullptr, nullptr, 0) >= 0;
		};
	return has(NewPath) || has(OldPath);
}

bool SwappedSource::LoadPatch(FileEntry const& file, std::wstring& patch, std::wstring& error) const {
	std::wstring inner;
	if (!m_Inner->LoadPatch(file.Swapped(), inner, error))
		return false;
	patch = PatchReader::Reverse(inner);
	return true;
}
