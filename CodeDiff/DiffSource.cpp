#include "pch.h"
#include "DiffSource.h"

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
