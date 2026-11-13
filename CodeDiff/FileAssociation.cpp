#include "pch.h"
#include "FileAssociation.h"

namespace {
	constexpr PCWSTR Extensions[] = { L".diff", L".patch" };

	std::wstring Key(PCWSTR classesKey, std::wstring const& rest) {
		return std::wstring(classesKey) + L"\\" + rest;
	}

	bool SetString(std::wstring const& key, PCWSTR name, std::wstring const& value) {
		CRegKey reg;
		return reg.Create(HKEY_CURRENT_USER, key.c_str()) == ERROR_SUCCESS && reg.SetStringValue(name, value.c_str()) == ERROR_SUCCESS;
	}
}

std::wstring FileAssociation::Command(std::wstring const& exePath) {
	return L"\"" + exePath + L"\" \"%1\"";
}

bool FileAssociation::Register(std::wstring const& exePath, PCWSTR classesKey) {
	auto progId = Key(classesKey, ProgId);
	bool ok = SetString(progId, nullptr, L"Patch")
		&& SetString(progId, L"FriendlyTypeName", L"Patch")
		&& SetString(progId + L"\\DefaultIcon", nullptr, L"\"" + exePath + L"\",0")
		&& SetString(progId + L"\\shell\\open\\command", nullptr, Command(exePath));
	for (auto ext : Extensions) {
		CRegKey reg;
		ok = ok && reg.Create(HKEY_CURRENT_USER, Key(classesKey, std::wstring(ext) + L"\\OpenWithProgids").c_str()) == ERROR_SUCCESS
			&& reg.SetValue(ProgId, REG_NONE, nullptr, 0) == ERROR_SUCCESS;
	}
	if (::_wcsicmp(classesKey, ClassesKey) == 0)
		::SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
	return ok;
}

bool FileAssociation::Unregister(PCWSTR classesKey) {
	bool ok = true;
	for (auto ext : Extensions) {
		CRegKey reg;
		if (reg.Open(HKEY_CURRENT_USER, Key(classesKey, std::wstring(ext) + L"\\OpenWithProgids").c_str(), KEY_SET_VALUE) == ERROR_SUCCESS) {
			auto error = reg.DeleteValue(ProgId);
			ok = ok && (error == ERROR_SUCCESS || error == ERROR_FILE_NOT_FOUND);
		}
	}
	auto error = ::RegDeleteTreeW(HKEY_CURRENT_USER, Key(classesKey, ProgId).c_str());
	ok = ok && (error == ERROR_SUCCESS || error == ERROR_FILE_NOT_FOUND);
	if (::_wcsicmp(classesKey, ClassesKey) == 0)
		::SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
	return ok;
}

bool FileAssociation::IsRegistered(std::wstring const& exePath, PCWSTR classesKey) {
	CRegKey reg;
	if (reg.Open(HKEY_CURRENT_USER, Key(classesKey, std::wstring(ProgId) + L"\\shell\\open\\command").c_str(), KEY_READ) != ERROR_SUCCESS)
		return false;
	WCHAR value[MAX_PATH * 2 + 16];
	ULONG size = _countof(value);
	if (reg.QueryStringValue(nullptr, value, &size) != ERROR_SUCCESS || ::_wcsicmp(value, Command(exePath).c_str()) != 0)
		return false;
	for (auto ext : Extensions) {
		CRegKey list;
		if (list.Open(HKEY_CURRENT_USER, Key(classesKey, std::wstring(ext) + L"\\OpenWithProgids").c_str(), KEY_READ) != ERROR_SUCCESS
			|| ::RegQueryValueExW(list, ProgId, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS)
			return false;
	}
	return true;
}
