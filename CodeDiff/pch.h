// pch.h : the precompiled header: ATL/WTL, the STL, and the libraries from the wtlhelper submodule

#pragma once

#define WINVER			0x0A00
#define _WIN32_WINNT	0x0A00
#define _WIN32_IE		0x0700
#define _RICHEDIT_VER	0x0500
#define NOMINMAX

#include <atlbase.h>
#include <atlapp.h>
#include <atlstr.h>
#include <atlfile.h>

extern CAppModule _Module;

#include <atlwin.h>
#include <atlframe.h>
#include <atlctrls.h>
#include <atldlgs.h>
#include <atlctrlx.h>
#include <atlsplit.h>
#include <atlctrlw.h>
#include <atltypes.h>

#include <shellapi.h>
#include <shlwapi.h>

#include <string>
#include <string_view>
#include <vector>
#include <memory>
#include <optional>
#include <algorithm>
#include <format>
#include <span>

#include <wil/resource.h>
#include <strsafe.h>

#include <DiffView.h>
#include <WTLHelper.h>
#include <DpiHelper.h>
#include <IconHelper.h>
#include <ToolbarHelper.h>
#include <Settings.h>

#pragma comment(linker, "/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")
