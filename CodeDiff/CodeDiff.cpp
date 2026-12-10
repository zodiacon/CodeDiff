// CodeDiff.cpp : main source file for CodeDiff.exe
//

#include "pch.h"
#include "MainFrm.h"
#include "AppSettings.h"

CAppModule _Module;

namespace {
	AppSettings s_Settings;	// AppSettings::Get()

	int Run(LPWSTR cmdLine, int nCmdShow) {
		CMessageLoop theLoop;
		_Module.AddMessageLoop(&theLoop);

		CMainFrame wndMain;
		if (wndMain.CreateEx() == nullptr) {
			ATLTRACE(L"Main window creation failed!\n");
			return 0;
		}

		// the last position, but never minimized
		auto& settings = AppSettings::Get();
		if (settings.LoadWindowPosition(wndMain, AppSettings::MainWindowPlacement)) {
			WINDOWPLACEMENT wp{ sizeof(wp) };
			wndMain.GetWindowPlacement(&wp);
			if (wp.showCmd == SW_SHOWMINIMIZED || wp.showCmd == SW_MINIMIZE)
				wndMain.ShowWindow((wp.flags & WPF_RESTORETOMAXIMIZED) ? SW_SHOWMAXIMIZED : SW_SHOWNORMAL);
		}
		else {
			wndMain.ShowWindow(nCmdShow);
		}
		wndMain.UpdateWindow();
		wndMain.ProcessCommandLine(cmdLine);

		int nRet = theLoop.Run();

		_Module.RemoveMessageLoop();
		return nRet;
	}
}

int WINAPI wWinMain(_In_ HINSTANCE hInstance, _In_opt_ HINSTANCE, _In_ LPWSTR lpstrCmdLine, _In_ int nCmdShow) {
	HRESULT hRes = ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
	ATLASSERT(SUCCEEDED(hRes));

	AtlInitCommonControls(ICC_BAR_CLASSES | ICC_TAB_CLASSES | ICC_COOL_CLASSES | ICC_LISTVIEW_CLASSES | ICC_TREEVIEW_CLASSES | ICC_UPDOWN_CLASS | ICC_LINK_CLASS);

	hRes = _Module.Init(nullptr, hInstance);
	ATLASSERT(SUCCEEDED(hRes));

	if (s_Settings.Load(AppSettings::RegistryPath))
		WTLHelper::InitDarkMode(s_Settings.DarkMode() ? DarkModeKind::Dark : DarkModeKind::Light);
	else
		WTLHelper::InitDarkMode();

	int nRet = Run(lpstrCmdLine, nCmdShow);

	_Module.Term();
	::CoUninitialize();

	return nRet;
}
