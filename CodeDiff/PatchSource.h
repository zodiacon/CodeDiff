#pragma once

#include "DiffSource.h"
#include "PatchReader.h"
#include <mutex>

// A patch file (.diff, .patch): its files listed from the patch (PatchReader), each shown from its part of the patch
// (LoadPatch; DiffView's SetPatch), as there are no texts to compare. Read again by every Enumerate (F5).
class PatchFileSource : public IDiffSource {
public:
	explicit PatchFileSource(std::wstring path);

	std::wstring GetTitle() const override;
	std::wstring GetDescription() const override {
		return m_Path;
	}
	bool IsSingleFile() const override {
		return false;
	}
	std::wstring GetDisplayPath(FileEntry const& file, bool right) const override;
	std::wstring GetPatchPath(FileEntry const& file, bool right) const override;
	bool Enumerate(SourceListing& listing, std::atomic<int>& progress, std::stop_token stop, std::wstring& error) const override;
	bool LoadText(FileEntry const& file, bool right, DecodedText& text, std::stop_token stop, std::wstring& error) const override;
	bool IsPatch() const override {
		return true;
	}
	bool LoadPatch(FileEntry const& file, std::wstring& patch, std::wstring& error) const override;

	std::wstring const& GetPath() const {
		return m_Path;
	}

private:
	std::wstring m_Path;
	// the last Enumerate's files' parts (FileEntry::NewRef is the index: two commits of a mail can change one file)
	mutable std::mutex m_Lock;
	mutable std::vector<std::wstring> m_Parts;
};
