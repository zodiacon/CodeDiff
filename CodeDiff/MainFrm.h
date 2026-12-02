// MainFrm.h : interface of the CMainFrame class
//
/////////////////////////////////////////////////////////////////////////////

#pragma once

#include "Recent.h"
#include "FindInFiles.h"
#include "resource.h"
#include <NativeCustomTabView.h>

class CCompareView;
class IDiffSource;
struct GitHubTarget;

// a tab for each comparison, with close buttons; a page's data is its CCompareView
class CMainTabView : public CNativeCustomTabViewImpl<CMainTabView> {
public:
	DECLARE_WND_CLASS_EX(L"CodeDiff_TabView", 0, COLOR_APPWORKSPACE)
};

class CMainFrame :
	public CFrameWindowImpl<CMainFrame>,
	public CAutoUpdateUI<CMainFrame>,
	public CMessageFilter,
	public CIdleHandler {
public:
	DECLARE_FRAME_WND_CLASS(L"CodeDiffFrame", IDR_MAINFRAME)

	BOOL PreTranslateMessage(MSG* pMsg) override;
	BOOL OnIdle() override;

	// a new tab comparing the files or folders; false (after telling the user why) if they aren't there
	bool CompareFiles(std::wstring const& left, std::wstring const& right);
	bool CompareFolders(std::wstring const& left, std::wstring const& right);
	bool OpenGitHub(GitHubTarget const& target);
	bool CompareGit(std::wstring const& folder, std::wstring const& base, std::wstring const& head);
	bool OpenPatch(std::wstring const& path);
	// the command line: two files or folders, or one (the other is asked for)
	void ProcessCommandLine(PCWSTR cmdLine);

	BEGIN_MSG_MAP(CMainFrame)
		MESSAGE_HANDLER(WM_CREATE, OnCreate)
		MESSAGE_HANDLER(WM_DESTROY, OnDestroy)
		MESSAGE_HANDLER(WM_DROPFILES, OnDropFiles)
		MESSAGE_HANDLER(WM_DPICHANGED, OnDpiChanged)
		MESSAGE_HANDLER(WM_INITMENUPOPUP, OnInitMenuPopup)
		NOTIFY_CODE_HANDLER(TBVN_PAGEACTIVATED, OnPageActivated)
		COMMAND_ID_HANDLER(ID_APP_EXIT, OnFileExit)
		COMMAND_ID_HANDLER(ID_FILE_COMPARE, OnFileCompare)
		COMMAND_ID_HANDLER(ID_FILE_COMPAREFOLDERS, OnFileCompareFolders)
		COMMAND_ID_HANDLER(ID_FILE_OPENGITHUB, OnFileOpenGitHub)
		COMMAND_ID_HANDLER(ID_FILE_OPENPATCH, OnFileOpenPatch)
		COMMAND_ID_HANDLER(ID_FILE_GITCOMPARE, OnFileGitCompare)
		COMMAND_ID_HANDLER(ID_OPTIONS_GITHUB, OnOptionsGitHub)
		COMMAND_ID_HANDLER(ID_OPTIONS_GENERAL, OnOptionsGeneral)
		COMMAND_RANGE_HANDLER(ID_FILE_RECENT_FIRST, ID_FILE_RECENT_LAST, OnFileRecent)
		COMMAND_ID_HANDLER(ID_FILE_RECENT_CLEAR, OnFileRecentClear)
		COMMAND_ID_HANDLER(ID_FILE_RELOAD, OnFileReload)
		COMMAND_ID_HANDLER(ID_FILE_SAVEPATCH, OnFileSavePatch)
		COMMAND_ID_HANDLER(ID_FILE_SAVE, OnFileSave)
		COMMAND_ID_HANDLER(ID_FILE_SAVEALLPATCH, OnFileSaveAllPatch)
		COMMAND_ID_HANDLER(ID_EDIT_COPYALLDIFF, OnEditCopyAllDiff)
		COMMAND_ID_HANDLER(ID_EDIT_UNDO, OnEditUndo)
		COMMAND_ID_HANDLER(ID_EDIT_MERGETORIGHT, OnEditMerge)
		COMMAND_ID_HANDLER(ID_EDIT_MERGETOLEFT, OnEditMerge)
		COMMAND_ID_HANDLER(ID_EDIT_COPY, OnEditCopy)
		COMMAND_ID_HANDLER(ID_EDIT_COPYDIFF, OnEditCopyDiff)
		COMMAND_ID_HANDLER(ID_EDIT_ADDCOMMENT, OnEditAddComment)
		COMMAND_ID_HANDLER(ID_EDIT_FIND, OnEditFind)
		COMMAND_ID_HANDLER(ID_VIEW_FILTERFILES, OnViewFilterFiles)
		COMMAND_ID_HANDLER(ID_EDIT_FINDNEXT, OnEditFindNext)
		COMMAND_ID_HANDLER(ID_EDIT_FINDPREV, OnEditFindNext)
		COMMAND_ID_HANDLER(ID_EDIT_FINDINFILES, OnEditFindInFiles)
		COMMAND_ID_HANDLER(ID_EDIT_NEXTRESULT, OnEditNextResult)
		COMMAND_ID_HANDLER(ID_EDIT_PREVRESULT, OnEditNextResult)
		MESSAGE_HANDLER(s_FindMessage, OnFindMessage)
		COMMAND_ID_HANDLER(ID_EDIT_SUBMITREVIEW, OnEditSubmitReview)
		MESSAGE_HANDLER(WM_CLOSE, OnClose)
		NOTIFY_CODE_HANDLER(TBVN_TABCLOSEBTN, OnTabCloseButton)
		COMMAND_ID_HANDLER(ID_VIEW_SIDEBYSIDE, OnViewLayout)
		COMMAND_ID_HANDLER(ID_VIEW_UNIFIED, OnViewLayout)
		COMMAND_ID_HANDLER(ID_VIEW_TOGGLELAYOUT, OnViewLayout)
		COMMAND_ID_HANDLER(ID_VIEW_IGNOREWHITESPACE, OnViewOption)
		COMMAND_ID_HANDLER(ID_VIEW_IGNORECASE, OnViewOption)
		COMMAND_ID_HANDLER(ID_VIEW_LINENUMBERS, OnViewOption)
		COMMAND_ID_HANDLER(ID_VIEW_SHOWIDENTICAL, OnViewOption)
		COMMAND_ID_HANDLER(ID_VIEW_SYNTAX, OnViewOption)
		COMMAND_RANGE_HANDLER(ID_CONTEXT_3, ID_CONTEXT_ALL, OnViewContext)
		COMMAND_ID_HANDLER(ID_VIEW_EXPANDALL, OnViewExpandAll)
		COMMAND_ID_HANDLER(ID_VIEW_NEXTCHANGE, OnViewNextChange)
		COMMAND_ID_HANDLER(ID_VIEW_PREVCHANGE, OnViewNextChange)
		COMMAND_ID_HANDLER(ID_VIEW_NEXTFILE, OnViewNextFile)
		COMMAND_ID_HANDLER(ID_VIEW_PREVFILE, OnViewNextFile)
		COMMAND_ID_HANDLER(ID_VIEW_NEXTCOMMENT, OnViewNextComment)
		COMMAND_ID_HANDLER(ID_VIEW_PREVCOMMENT, OnViewNextComment)
		COMMAND_ID_HANDLER(ID_VIEW_SWAP, OnViewSwap)
		COMMAND_ID_HANDLER(ID_VIEW_TOOLBAR, OnViewToolBar)
		COMMAND_ID_HANDLER(ID_VIEW_STATUS_BAR, OnViewStatusBar)
		COMMAND_ID_HANDLER(ID_OPTIONS_DARKMODE, OnDarkMode)
		COMMAND_ID_HANDLER(ID_APP_ABOUT, OnAppAbout)
		COMMAND_ID_HANDLER(ID_WINDOW_CLOSE, OnWindowClose)
		COMMAND_ID_HANDLER(ID_WINDOW_CLOSE_ALL, OnWindowCloseAll)
		CHAIN_MSG_MAP(CAutoUpdateUI<CMainFrame>)
		CHAIN_MSG_MAP(CFrameWindowImpl<CMainFrame>)
	END_MSG_MAP()

private:
	LRESULT OnCreate(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnDestroy(UINT, WPARAM, LPARAM, BOOL& bHandled);
	LRESULT OnDropFiles(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnDpiChanged(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnPageActivated(int, LPNMHDR, BOOL&);
	LRESULT OnFileExit(WORD, WORD, HWND, BOOL&);
	LRESULT OnFileCompare(WORD, WORD, HWND, BOOL&);
	LRESULT OnFileCompareFolders(WORD, WORD, HWND, BOOL&);
	LRESULT OnFileOpenGitHub(WORD, WORD, HWND, BOOL&);
	LRESULT OnFileOpenPatch(WORD, WORD, HWND, BOOL&);
	LRESULT OnFileGitCompare(WORD, WORD, HWND, BOOL&);
	LRESULT OnOptionsGitHub(WORD, WORD, HWND, BOOL&);
	LRESULT OnOptionsGeneral(WORD, WORD, HWND, BOOL&);
	LRESULT OnInitMenuPopup(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnFileRecent(WORD, WORD id, HWND, BOOL&);
	LRESULT OnFileRecentClear(WORD, WORD, HWND, BOOL&);
	LRESULT OnFileReload(WORD, WORD, HWND, BOOL&);
	LRESULT OnFileSavePatch(WORD, WORD, HWND, BOOL&);
	LRESULT OnFileSave(WORD, WORD, HWND, BOOL&);
	LRESULT OnFileSaveAllPatch(WORD, WORD, HWND, BOOL&);
	LRESULT OnEditCopyAllDiff(WORD, WORD, HWND, BOOL&);
	LRESULT OnEditUndo(WORD, WORD, HWND, BOOL&);
	LRESULT OnEditMerge(WORD, WORD, HWND, BOOL&);
	LRESULT OnEditCopy(WORD, WORD, HWND, BOOL&);
	LRESULT OnEditCopyDiff(WORD, WORD, HWND, BOOL&);
	LRESULT OnEditAddComment(WORD, WORD, HWND, BOOL&);
	LRESULT OnEditFind(WORD, WORD, HWND, BOOL&);
	LRESULT OnViewFilterFiles(WORD, WORD, HWND, BOOL&);
	LRESULT OnEditFindNext(WORD, WORD, HWND, BOOL&);
	LRESULT OnFindMessage(UINT, WPARAM, LPARAM, BOOL&);
	void DoFind(bool up);
	LRESULT OnEditFindInFiles(WORD, WORD, HWND, BOOL&);
	LRESULT OnEditNextResult(WORD, WORD, HWND, BOOL&);
	LRESULT OnEditSubmitReview(WORD, WORD, HWND, BOOL&);
	LRESULT OnClose(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnTabCloseButton(int, LPNMHDR, BOOL&);
	LRESULT OnViewLayout(WORD, WORD, HWND, BOOL&);
	LRESULT OnViewOption(WORD, WORD, HWND, BOOL&);
	LRESULT OnViewContext(WORD, WORD, HWND, BOOL&);
	LRESULT OnViewExpandAll(WORD, WORD, HWND, BOOL&);
	LRESULT OnViewNextChange(WORD, WORD, HWND, BOOL&);
	LRESULT OnViewNextFile(WORD, WORD, HWND, BOOL&);
	LRESULT OnViewNextComment(WORD, WORD, HWND, BOOL&);
	LRESULT OnViewSwap(WORD, WORD, HWND, BOOL&);
	LRESULT OnViewToolBar(WORD, WORD, HWND, BOOL&);
	LRESULT OnViewStatusBar(WORD, WORD, HWND, BOOL&);
	LRESULT OnDarkMode(WORD, WORD, HWND, BOOL&);
	LRESULT OnAppAbout(WORD, WORD, HWND, BOOL&);
	LRESULT OnWindowClose(WORD, WORD, HWND, BOOL&);
	LRESULT OnWindowCloseAll(WORD, WORD, HWND, BOOL&);

	void InitToolBar();
	void InitStatusBar();
	void InitMenu(HMENU hMenu);
	void ShowToolBar(bool show);
	void ShowStatusBar(bool show);
	void SetDarkMode(bool dark);
	void ApplySettingsToViews();
	void UpdateViewChecks();
	void UpdateStatus();
	void ShowCompareDialog(bool folders, std::wstring const& left = L"", std::wstring const& right = L"");
	bool Compare(std::shared_ptr<IDiffSource> source);
	CCompareView* GetActiveView() const;
	// a comparison opened: first in File > Recent Comparisons (not git difftool's copies in the temp folder)
	void AddRecent(RecentItem item);
	void SaveRecent();

	CMainTabView m_Tabs;
	CToolBarCtrl m_ToolBar;
	CMultiPaneStatusBarCtrl m_StatusBar;
	// what the status bar and the title show, to set them only when they change
	std::wstring m_StatusTexts[6];
	std::wstring m_Title;
	std::wstring m_LastFolders[2];	// the dialog starts with them
	std::vector<RecentItem> m_Recent;	// the latest first

	// Edit > Find: the common Find dialog (modeless), what it looks for and how; every match is shaded while it's open
	inline static const UINT s_FindMessage = ::RegisterWindowMessageW(FINDMSGSTRINGW);
	FINDREPLACEW m_Find{};
	WCHAR m_FindText[256]{};
	DWORD m_FindFlags{ FR_DOWN };
	HWND m_FindDialog{ nullptr };
	// Edit > Find in Files: the last search's options (the dialog starts with them)
	FindOptions m_FindInFiles;
};
