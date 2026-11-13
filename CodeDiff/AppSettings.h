#pragma once

#include <Settings.h>

// the app's settings, in HKCU\Software\ScorpioSoftware\CodeDiff (loaded in wWinMain, saved as they change)
struct AppSettings : Settings {
	BEGIN_SETTINGS(AppSettings)
		SETTING(DarkMode, 0, SettingType::Bool);
		SETTING(ToolBar, 1, SettingType::Bool);
		SETTING(StatusBar, 1, SettingType::Bool);
		// the comparison views' options, the same for every tab
		SETTING(Unified, 0, SettingType::Bool);				// DFVL_UNIFIED, else side by side
		SETTING(IgnoreWhitespace, 0, SettingType::Bool);	// DFVF_IGNORESPACECHANGE
		SETTING(IgnoreCase, 0, SettingType::Bool);			// DFVF_IGNORECASE
		SETTING(ContextLines, 3, SettingType::Int32);		// DFV_ALLCONTEXT (-1): every unchanged line
		SETTING(LineNumbers, 1, SettingType::Bool);
		SETTING(TabSize, 4, SettingType::Int32);
		// the diff's font (Options > General): points, and LOGFONT's weight
		SETTING_STRING(FontName, L"Consolas");
		SETTING(FontSize, 10, SettingType::Int32);
		SETTING(FontWeight, FW_NORMAL, SettingType::Int32);
		SETTING(FontItalic, 0, SettingType::Bool);
		SETTING(SyntaxHighlighting, 1, SettingType::Bool);
		// the file list (comparing folders, and later pull requests)
		SETTING(ShowIdentical, 0, SettingType::Bool);
		SETTING(FileListWidth, 25, SettingType::Int32);		// percent of the view
		// comparing folders: the folders and files left out, by name
		SETTING_STRING(FolderIgnore, L".git;.svn;.hg;.vs;node_modules;bin;obj");
		// GitHub: the REST API's root, for GitHub Enterprise Server: https://<host>/api/v3
		SETTING_STRING(GitHubApiUrl, L"https://api.github.com");
		SETTING_STRING(LastGitHubUrl, L"");	// Open from GitHub starts with it
		SETTING_STRING(LastGitRepo, L"");	// Compare Git Changes starts with it
		// File > Recent Comparisons: RecentItem::Serialize's, the latest first
		m_settings.insert({ L"Recent", Setting(L"Recent", std::vector<std::wstring>{}) });
	END_SETTINGS

	DEF_SETTING(DarkMode, bool)
	DEF_SETTING(ToolBar, bool)
	DEF_SETTING(StatusBar, bool)
	DEF_SETTING(Unified, bool)
	DEF_SETTING(IgnoreWhitespace, bool)
	DEF_SETTING(IgnoreCase, bool)
	DEF_SETTING(ContextLines, int)
	DEF_SETTING(LineNumbers, bool)
	DEF_SETTING(TabSize, int)
	DEF_SETTING_STRING(FontName)
	DEF_SETTING(FontSize, int)
	DEF_SETTING(FontWeight, int)
	DEF_SETTING(FontItalic, bool)
	DEF_SETTING(SyntaxHighlighting, bool)
	DEF_SETTING(ShowIdentical, bool)
	DEF_SETTING(FileListWidth, int)
	DEF_SETTING_STRING(FolderIgnore)
	DEF_SETTING_STRING(GitHubApiUrl)
	DEF_SETTING_STRING(LastGitHubUrl)
	DEF_SETTING_STRING(LastGitRepo)
	DEF_SETTING_MULTI(Recent)

	static constexpr PCWSTR RegistryPath = L"Software\\ScorpioSoftware\\CodeDiff";
	static constexpr PCWSTR MainWindowPlacement = L"MainWindowPlacement";
};
