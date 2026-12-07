//==============================
//	Quarry.cpp
//==============================

#include "pre.h"
#include "qe3.h"
#include "Window.h"
#include "syslib.h"
#include "Theme.h"
#include "WndMain.h"
#include "Quarry.h"

#include <string>

#ifdef EQ_HAS_WEBVIEW2
#include <wrl.h>
#include <WebView2.h>
using namespace Microsoft::WRL;
#endif

namespace
{
	const char *CLASSNAME = "eQuakEdQuarry";
	HWND s_wnd = NULL;

	std::string ExeDir()
	{
		char path[MAX_PATH];
		GetModuleFileNameA(NULL, path, MAX_PATH);
		std::string s(path);
		return s.substr(0, s.find_last_of('\\') + 1);
	}

	void Note(const std::string &text)
	{
		Theme::Message(g_hwndMain, text.c_str(), "eQuakEd: Quarry", MB_OK | MB_ICONINFORMATION);
	}

	void SavePlacement(HWND h)
	{
		WINDOWPLACEMENT wp = { sizeof(wp) };
		if (GetWindowPlacement(h, &wp))
			Sys_RegistrySaveInfo("QuarryPlacement", &wp, sizeof(wp));
	}

#ifdef EQ_HAS_WEBVIEW2
	ComPtr<ICoreWebView2Controller> s_ctrl;
	ComPtr<ICoreWebView2> s_web;

	void FitWebView()
	{
		if (!s_ctrl || !s_wnd)
			return;
		RECT r;
		GetClientRect(s_wnd, &r);
		s_ctrl->put_Bounds(r);
	}

	std::wstring Wide(const std::string &s)
	{
		if (s.empty())
			return std::wstring();
		int n = MultiByteToWideChar(CP_ACP, 0, s.c_str(), -1, NULL, 0);
		std::wstring w(n, 0);
		MultiByteToWideChar(CP_ACP, 0, s.c_str(), -1, &w[0], n);
		w.resize(n - 1);
		return w;
	}

	void StartWebView(HWND wnd)
	{
		std::string data = ExeDir() + "quarry_webview_data";	// the browser's cache and storage
		HRESULT hr = CreateCoreWebView2EnvironmentWithOptions(nullptr, Wide(data).c_str(), nullptr,
			Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
				[wnd](HRESULT res, ICoreWebView2Environment *env) -> HRESULT
				{
					if (FAILED(res) || !env)
					{
						Note("Quarry could not start the WebView2 runtime.\n\nInstall the \"Microsoft Edge WebView2 Runtime\" (Evergreen) from Microsoft and try again.");
						DestroyWindow(wnd);
						return S_OK;
					}
					env->CreateCoreWebView2Controller(wnd,
						Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
							[wnd](HRESULT res2, ICoreWebView2Controller *ctrl) -> HRESULT
							{
								if (FAILED(res2) || !ctrl)
									return S_OK;
								s_ctrl = ctrl;
								s_ctrl->get_CoreWebView2(&s_web);
								ComPtr<ICoreWebView2Controller2> c2;
								if (SUCCEEDED(s_ctrl.As(&c2)))
									c2->put_DefaultBackgroundColor({ 255, 10, 10, 10 });	// no white flash while it loads
								FitWebView();

								std::string dir = ExeDir() + "quarry";
								// a virtual https host makes the page a secure context (clipboard, downloads)
								ComPtr<ICoreWebView2_3> web3;
								if (SUCCEEDED(s_web.As(&web3)))
								{
									web3->SetVirtualHostNameToFolderMapping(L"quarry.eqd.local", Wide(dir).c_str(), COREWEBVIEW2_HOST_RESOURCE_ACCESS_KIND_ALLOW);
									s_web->Navigate(L"https://quarry.eqd.local/Quarry.html");
								}
								else
								{
									std::string url = "file:///" + dir + "\\Quarry.html";
									for (char &c : url) if (c == '\\') c = '/';
									s_web->Navigate(Wide(url).c_str());
								}
								return S_OK;
							}).Get());
					return S_OK;
				}).Get());
		if (FAILED(hr))
		{
			Note("Quarry could not start the WebView2 runtime.\n\nInstall the \"Microsoft Edge WebView2 Runtime\" (Evergreen) from Microsoft and try again.");
			DestroyWindow(wnd);
		}
	}
#endif

	LRESULT CALLBACK QuarryProc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
	{
		switch (msg)
		{
#ifdef EQ_HAS_WEBVIEW2
		case WM_SIZE:
			FitWebView();
			return 0;
		case WM_SETFOCUS:
			if (s_ctrl)
				s_ctrl->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
			return 0;
#endif
		case WM_CLOSE:	// keep it alive hidden, so it opens again where it was with its state
			SavePlacement(h);
			ShowWindow(h, SW_HIDE);
			return 0;
		case WM_ERASEBKGND:
		{
			RECT r;
			GetClientRect(h, &r);
			HBRUSH b = CreateSolidBrush(RGB(10, 10, 10));
			FillRect((HDC)wp, &r, b);
			DeleteObject(b);
			return 1;
		}
		case WM_DESTROY:
#ifdef EQ_HAS_WEBVIEW2
			if (s_ctrl)
				s_ctrl->Close();
			s_ctrl.Reset();
			s_web.Reset();
#endif
			if (h == s_wnd)
				s_wnd = NULL;
			return 0;
		}
		return DefWindowProc(h, msg, wp, lp);
	}
}

void Quarry::Show()
{
#ifndef EQ_HAS_WEBVIEW2
	Note("This build of eQuakEd has no WebView2 support, so Quarry can't open.\n\nThe WebView2 SDK is downloaded from NuGet when CMake configures. Delete the CMake cache, reconfigure with internet access, and rebuild.");
	return;
#else
	if (s_wnd)
	{
		ShowWindow(s_wnd, IsIconic(s_wnd) ? SW_RESTORE : SW_SHOW);
		SetForegroundWindow(s_wnd);
		return;
	}
	if (GetFileAttributesA((ExeDir() + "quarry\\Quarry.html").c_str()) == INVALID_FILE_ATTRIBUTES)
	{
		Note("quarry\\Quarry.html was not found next to eQuakEd.exe.\n\nThe quarry folder is copied next to the exe when the project is built. Build again.");
		return;
	}

	CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);	// harmless when the thread already has COM

	static bool registered = false;
	if (!registered)
	{
		WNDCLASSA wc = {};
		wc.lpfnWndProc = QuarryProc;
		wc.hInstance = g_qeglobals.d_hInstance;
		wc.hCursor = LoadCursor(NULL, IDC_ARROW);
		wc.hIcon = (HICON)GetClassLongPtr(g_hwndMain, GCLP_HICON);
		wc.lpszClassName = CLASSNAME;
		RegisterClassA(&wc);
		registered = true;
	}

	// a top-level window with no owner, so it can live on another monitor and not sit on top of the editor
	s_wnd = CreateWindowExA(0, CLASSNAME, "Quarry", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
		CW_USEDEFAULT, CW_USEDEFAULT, 1280, 800, NULL, NULL, g_qeglobals.d_hInstance, NULL);
	if (!s_wnd)
		return;
	Window::DarkTitleBar(s_wnd);

	WINDOWPLACEMENT wp = { sizeof(wp) };
	long size = sizeof(wp);
	if (Sys_RegistryLoadInfo("QuarryPlacement", &wp, &size) && size == sizeof(wp))
	{
		wp.showCmd = wp.showCmd == SW_SHOWMINIMIZED ? SW_SHOWNORMAL : wp.showCmd;
		SetWindowPlacement(s_wnd, &wp);
	}
	else
		ShowWindow(s_wnd, SW_SHOW);
	UpdateWindow(s_wnd);
	StartWebView(s_wnd);
#endif
}
