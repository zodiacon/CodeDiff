#include "pch.h"
#include "Recent.h"
#include "GitHubUrl.h"

namespace {
	struct KindName {
		RecentKind Kind;
		std::wstring_view Name;
	};
	constexpr KindName s_Kinds[] = {
		{ RecentKind::Files, L"files" },
		{ RecentKind::Folders, L"folders" },
		{ RecentKind::Git, L"git" },
		{ RecentKind::GitHub, L"github" },
		{ RecentKind::Patch, L"patch" },
	};

	std::wstring Compact(std::wstring const& path, int max) {
		if ((int)path.size() <= max)
			return path;
		std::wstring result(path.size() + 1, L'\0');
		if (!::PathCompactPathExW(result.data(), path.c_str(), max + 1, 0))
			return path;
		result.resize(wcslen(result.c_str()));
		return result;
	}

	bool SamePath(std::wstring const& a, std::wstring const& b) {
		return ::CompareStringOrdinal(a.c_str(), (int)a.size(), b.c_str(), (int)b.size(), TRUE) == CSTR_EQUAL;
	}
}

std::wstring RecentItem::Serialize() const {
	std::wstring text;
	for (auto& kind : s_Kinds)
		if (kind.Kind == Kind)
			text = kind.Name;
	text += L'\t' + First;
	if (Kind != RecentKind::GitHub && Kind != RecentKind::Patch)
		text += L'\t' + Second;
	if (Kind == RecentKind::Git)
		text += L'\t' + Third;
	return text;
}

std::optional<RecentItem> RecentItem::Parse(std::wstring_view text) {
	std::vector<std::wstring> parts;
	for (size_t start = 0;;) {
		auto tab = text.find(L'\t', start);
		parts.emplace_back(text.substr(start, tab == std::wstring_view::npos ? std::wstring_view::npos : tab - start));
		if (tab == std::wstring_view::npos)
			break;
		start = tab + 1;
	}
	RecentItem item;
	bool known = false;
	for (auto& kind : s_Kinds)
		if (parts[0] == kind.Name) {
			item.Kind = kind.Kind;
			known = true;
		}
	size_t count = item.Kind == RecentKind::GitHub || item.Kind == RecentKind::Patch ? 2 : item.Kind == RecentKind::Git ? 4 : 3;
	if (!known || parts.size() != count || parts[1].empty())
		return std::nullopt;
	item.First = parts[1];
	if (count > 2) {
		item.Second = parts[2];
		if (item.Second.empty())
			return std::nullopt;
	}
	if (count > 3)
		item.Third = parts[3];
	return item;
}

std::wstring RecentItem::Label(int maxPath) const {
	switch (Kind) {
		case RecentKind::Files:
		case RecentKind::Folders:
			return Compact(First, maxPath) + L" ↔ " + Compact(Second, maxPath);
		case RecentKind::Git:
			return std::format(L"Git: {} ({} ↔ {})", Compact(First, maxPath), Second, Third.empty() ? L"working tree" : Third);
		case RecentKind::GitHub:
			if (auto target = GitHubUrl::Parse(First))
				return L"GitHub: " + target->ToString();
			return L"GitHub: " + First;
		case RecentKind::Patch:
			return L"Patch: " + Compact(First, maxPath);
	}
	return First;
}

bool RecentItem::SameAs(RecentItem const& other) const {
	if (Kind != other.Kind)
		return false;
	if (Kind == RecentKind::GitHub)
		return First == other.First;
	if (Kind == RecentKind::Patch)
		return SamePath(First, other.First);
	return SamePath(First, other.First) && (Kind == RecentKind::Git ? Second == other.Second && Third == other.Third : SamePath(Second, other.Second));
}

void Recent::Add(std::vector<RecentItem>& list, RecentItem item) {
	std::erase_if(list, [&](auto& existing) { return existing.SameAs(item); });
	list.insert(list.begin(), std::move(item));
	if (list.size() > MaxItems)
		list.resize(MaxItems);
}

std::vector<RecentItem> Recent::Load(std::vector<std::wstring> const& strings) {
	std::vector<RecentItem> list;
	for (auto& text : strings) {
		auto item = RecentItem::Parse(text);
		if (item && list.size() < MaxItems && std::none_of(list.begin(), list.end(), [&](auto& existing) { return existing.SameAs(*item); }))
			list.push_back(std::move(*item));
	}
	return list;
}

std::vector<std::wstring> Recent::Save(std::vector<RecentItem> const& list) {
	std::vector<std::wstring> strings;
	for (auto& item : list)
		strings.push_back(item.Serialize());
	return strings;
}

bool Recent::IsTemporary(std::wstring const& path, std::wstring const& tempFolder) {
	if (tempFolder.empty() || path.size() < tempFolder.size())
		return false;
	auto folder = tempFolder;
	if (folder.back() != L'\\')
		folder += L'\\';
	return path.size() >= folder.size() && SamePath(path.substr(0, folder.size()), folder);
}
