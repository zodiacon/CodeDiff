#pragma once

// The recent comparisons (File > Recent Comparisons): what was compared, to open it again. Kept in the settings as
// one string each (Serialize/Parse: the kind and the parts, separated by tabs, which no path or link has).
enum class RecentKind {
	Files,		// First, Second: the files
	Folders,	// First, Second: the folders
	Git,		// First: the repository's folder; Second: the base; Third: the head (empty: the working tree)
	GitHub,		// First: the link
	Patch,		// First: the patch file
};

struct RecentItem {
	RecentKind Kind{ RecentKind::Files };
	std::wstring First, Second, Third;

	std::wstring Serialize() const;
	static std::optional<RecentItem> Parse(std::wstring_view text);
	// the menu's text (no '&' escaping, no number): paths shortened to about maxPath characters each
	std::wstring Label(int maxPath = 40) const;
	// the same comparison (local paths ignoring case)
	bool SameAs(RecentItem const& other) const;
};

namespace Recent {
	constexpr size_t MaxItems = 10;

	// the item first, an earlier same one removed, at most MaxItems
	void Add(std::vector<RecentItem>& list, RecentItem item);
	std::vector<RecentItem> Load(std::vector<std::wstring> const& strings);
	std::vector<std::wstring> Save(std::vector<RecentItem> const& list);
	// a path in the temp folder (git difftool's copies): not worth remembering
	bool IsTemporary(std::wstring const& path, std::wstring const& tempFolder);
}
