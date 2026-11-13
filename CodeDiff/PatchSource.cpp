#include "pch.h"
#include "PatchSource.h"

PatchFileSource::PatchFileSource(std::wstring path) : m_Path(std::move(path)) {
}

std::wstring PatchFileSource::GetTitle() const {
	return ::PathFindFileNameW(m_Path.c_str());
}

std::wstring PatchFileSource::GetDisplayPath(FileEntry const& file, bool right) const {
	return right ? file.NewPath : file.OldPath;
}

std::wstring PatchFileSource::GetPatchPath(FileEntry const& file, bool right) const {
	auto path = right ? file.NewPath : file.OldPath;
	std::replace(path.begin(), path.end(), L'\\', L'/');
	return path;
}

bool PatchFileSource::Enumerate(SourceListing& listing, std::atomic<int>& progress, std::stop_token, std::wstring& error) const {
	std::string bytes;
	if (!TextDecoder::ReadFile(m_Path.c_str(), bytes, error, 256 << 20)) {
		error = m_Path + L"\n\n" + error;
		return false;
	}
	auto text = TextDecoder::Decode(bytes);
	if (text.Binary) {
		error = m_Path + L"\n\nis a binary file, not a patch.";
		return false;
	}
	PatchReader::Result result;
	if (!PatchReader::Parse(text.Text, result, error)) {
		error = m_Path + L"\n\n" + error;
		return false;
	}
	std::vector<std::wstring> parts;
	for (auto& part : result.Files) {
		FileEntry file;
		file.OldPath = part.OldPath;
		file.NewPath = part.NewPath;
		file.Status = part.Status;
		file.Binary = part.Binary;
		file.Additions = part.Additions;
		file.Deletions = part.Deletions;
		file.OldRef = file.NewRef = std::to_wstring(parts.size());
		// several commits: each one's files under it (one can change a file another does)
		if (result.Commits.size() > 1)
			file.Group = PatchReader::CommitLabel(result, std::max(part.Commit, 0));
		parts.push_back(std::move(part.Text));
		listing.Files.push_back(std::move(file));
		progress++;
	}
	listing.Overview = std::move(result.Overview);
	std::lock_guard lock(m_Lock);
	m_Parts = std::move(parts);
	return true;
}

bool PatchFileSource::LoadText(FileEntry const&, bool, DecodedText& text, std::stop_token, std::wstring& error) const {
	// a patch's files are shown from their parts (LoadPatch): their whole texts aren't in it
	text = {};
	error = L"A patch doesn't have the files' whole texts.";
	return false;
}

bool PatchFileSource::LoadPatch(FileEntry const& file, std::wstring& patch, std::wstring& error) const {
	std::lock_guard lock(m_Lock);
	size_t index = (size_t)_wtoi(file.NewRef.c_str());
	if (file.NewRef.empty() || index >= m_Parts.size()) {
		error = L"The file isn't in the patch any more (read it again with F5).";
		return false;
	}
	patch = m_Parts[index];
	return true;
}
