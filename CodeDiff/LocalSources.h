#pragma once

#include "DiffSource.h"

// Two files on disk: one entry, its paths the full ones.
class LocalFilePairSource : public IDiffSource {
public:
	LocalFilePairSource(std::wstring left, std::wstring right);

	std::wstring GetTitle() const override;
	std::wstring GetDescription() const override;
	bool IsSingleFile() const override {
		return true;
	}
	std::wstring GetDisplayPath(FileEntry const& file, bool right) const override;
	std::wstring GetPatchPath(FileEntry const& file, bool right) const override;
	std::shared_ptr<IDiffSource> Swapped() const override;
	bool Enumerate(SourceListing& listing, std::atomic<int>& progress, std::stop_token stop, std::wstring& error) const override;
	bool LoadText(FileEntry const& file, bool right, DecodedText& text, std::stop_token stop, std::wstring& error) const override;
	std::wstring GetLocalPath(FileEntry const&, bool right) const override {
		return m_Paths[right];
	}

private:
	std::wstring m_Paths[2];
};

// Two folders, and the folders under them: the files matched by relative path (ignoring case, as Windows does). A file on
// both sides with the same size is compared byte by byte, so identical ones can be hidden. Folders and files whose names
// are in the ignore list (.git, bin, obj...) are skipped, as are links to folders (junctions can loop).
class LocalFolderSource : public IDiffSource {
public:
	// ignore: names separated by ';', with * and ? as wildcards (*.user)
	LocalFolderSource(std::wstring left, std::wstring right, std::wstring const& ignore);

	std::wstring GetTitle() const override;
	std::wstring GetDescription() const override;
	bool IsSingleFile() const override {
		return false;
	}
	std::wstring GetDisplayPath(FileEntry const& file, bool right) const override;
	std::wstring GetPatchPath(FileEntry const& file, bool right) const override;
	std::shared_ptr<IDiffSource> Swapped() const override;
	bool Enumerate(SourceListing& listing, std::atomic<int>& progress, std::stop_token stop, std::wstring& error) const override;
	bool LoadText(FileEntry const& file, bool right, DecodedText& text, std::stop_token stop, std::wstring& error) const override;
	// a side the file isn't on: where it goes in that folder (saving copies it there)
	std::wstring GetLocalPath(FileEntry const& file, bool right) const override;

private:
	struct Found {
		std::wstring Path;	// relative
		ULONGLONG Size;
	};
	LocalFolderSource(std::wstring left, std::wstring right, std::vector<std::wstring> ignore);
	bool Scan(std::wstring const& root, std::vector<Found>& files, std::atomic<int>& progress, std::stop_token stop, std::wstring& error) const;
	bool IsIgnored(PCWSTR name) const;

	std::wstring m_Roots[2];
	std::vector<std::wstring> m_Ignore;
};

// a file's text, decoded; false with the reason (the path first) if it can't be read
bool LoadLocalText(std::wstring const& path, DecodedText& text, std::wstring& error);
