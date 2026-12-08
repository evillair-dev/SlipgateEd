//==============================
//	WndConsole.cpp
//==============================

#include "pre.h"
#include <uxtheme.h>
#include <commctrl.h>
#include <richedit.h>
#include "Theme.h"
#include "qe3.h"
#include "WndMain.h"
#include "WndConsole.h"

HWND g_hwndConsole;
std::vector<std::pair<std::string, COLORREF>> WndConsole::chunks;
bool (*WndConsole::lineClick)(const std::string&) = nullptr;
const char *(*WndConsole::lineFixLabel)(const std::string&) = nullptr;
bool (*WndConsole::lineFixRun)(const std::string&) = nullptr;

static bool ConsoleLineAt(HWND wnd, POINT screen, std::string &out)
{
	POINT c = screen;
	ScreenToClient(wnd, &c);
	POINTL pt = { c.x, c.y };
	LRESULT ch = SendMessage(wnd, EM_CHARFROMPOS, 0, (LPARAM)&pt);
	int line = (int)SendMessage(wnd, EM_LINEFROMCHAR, (WPARAM)ch, 0);
	char buf[512];
	*(WORD*)buf = (WORD)(sizeof(buf) - 1);
	int n = (int)SendMessage(wnd, EM_GETLINE, (WPARAM)line, (LPARAM)buf);
	if (n <= 0 || n >= (int)sizeof(buf))
		return false;
	buf[n] = 0;
	out = buf;
	return true;
}

// double click on a line runs the hook (the map checker selects what the line names)
static LRESULT CALLBACK ConsoleLineProc(HWND wnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR id, DWORD_PTR)
{
	if (msg == WM_LBUTTONDBLCLK && WndConsole::lineClick)
	{
		POINTL pt = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
		LRESULT ch = SendMessage(wnd, EM_CHARFROMPOS, 0, (LPARAM)&pt);
		int line = (int)SendMessage(wnd, EM_LINEFROMCHAR, (WPARAM)ch, 0);
		char buf[512];
		*(WORD*)buf = (WORD)(sizeof(buf) - 1);
		int n = (int)SendMessage(wnd, EM_GETLINE, (WPARAM)line, (LPARAM)buf);
		if (n > 0 && n < (int)sizeof(buf))
		{
			buf[n] = 0;
			if (WndConsole::lineClick(buf))
				return 0;
		}
	}
	if (msg == WM_CONTEXTMENU)
	{	// right click: Copy / Select All / Clear (empties the text only, eqd.log keeps everything)
		POINT pt = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
		if (pt.x == -1 && pt.y == -1)
			GetCursorPos(&pt);
		CHARRANGE sel = {};
		SendMessage(wnd, EM_EXGETSEL, 0, (LPARAM)&sel);
		HMENU menu = CreatePopupMenu();
		std::string fixLine;
		const char *fixLabel = nullptr;
		if (WndConsole::lineFixLabel && ConsoleLineAt(wnd, pt, fixLine))
			fixLabel = WndConsole::lineFixLabel(fixLine);
		if (fixLabel)
		{
			AppendMenuA(menu, MF_STRING, 4, fixLabel);
			AppendMenuA(menu, MF_SEPARATOR, 0, NULL);
		}
		AppendMenuA(menu, MF_STRING | (sel.cpMax > sel.cpMin ? 0 : MF_GRAYED), 1, "&Copy");
		AppendMenuA(menu, MF_STRING, 2, "Select &All");
		AppendMenuA(menu, MF_SEPARATOR, 0, NULL);
		AppendMenuA(menu, MF_STRING, 3, "C&lear Console");
		int cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY, pt.x, pt.y, 0, wnd, NULL);
		DestroyMenu(menu);
		if (cmd == 1)
			SendMessage(wnd, WM_COPY, 0, 0);
		else if (cmd == 2)
			SendMessage(wnd, EM_SETSEL, 0, -1);
		else if (cmd == 4 && WndConsole::lineFixRun)
			WndConsole::lineFixRun(fixLine);
		else if (cmd == 3)
		{
			WndConsole::Clear();
		}
		return 0;
	}
	return DefSubclassProc(wnd, msg, wParam, lParam);
}

WndConsole::WndConsole()
{
	name = "ConsoleWindow";
	vbits = W_CONSOLE;
	minWidth = 64;
	minHeight = 48;
}


WndConsole::~WndConsole()
{
}

void WndConsole::Initialize()
{
	Create();
	SetTitle("Console");
	GetClientRect(wHwnd, &clientRect);

	// a rich edit so lines can have colors (the map checker's errors and warnings)
	static HMODULE richLib = LoadLibraryA("Msftedit.dll");
	w_hwndCons = CreateWindowEx(0,
		richLib ? "RICHEDIT50W" : "EDIT",
		NULL,
		ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | WS_CHILD | WS_TABSTOP | WS_VISIBLE | WS_VSCROLL,
		clientRect.left, clientRect.top, clientRect.right - clientRect.left, clientRect.bottom - clientRect.top,
		wHwnd,
		(HMENU)IDC_E_STATUS,
		g_qeglobals.d_hInstance,
		NULL);

	if (!w_hwndCons)
		Error(_S("CreateWindowEx: Failed %i") << (int)GetLastError());

	HFONT font = CreateFont(-(Theme::uiFontSize - 1), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
		OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN, "Consolas");
	SendMessage(w_hwndCons, WM_SETFONT, (WPARAM)font, (LPARAM)TRUE);
	SetWindowTheme(w_hwndCons, L"DarkMode_Explorer", NULL);		// dark scrollbar
	if (richLib)
		SendMessage(w_hwndCons, EM_SETBKGNDCOLOR, 0, (LPARAM)Theme::Console);
	SetWindowSubclass(w_hwndCons, ConsoleLineProc, 1, 0);

	g_hwndConsole = w_hwndCons;
}

#define SCROLLBACK_MAX_LINES	600 // PGM
#define SCROLLBACK_DEL_CHARS	500 // PGM

void WndConsole::Clear()
{
	chunks.clear();
	SetWindowTextA(g_hwndConsole, "");
	WndMain_Status("", 0);			// the help text and "There were problems..." go with it
	WndMain_UpdateGridStatusBar();
}

void WndConsole::ScrollToEnd()
{
	SendMessage(g_hwndConsole, EM_SETSEL, (WPARAM)0, (LPARAM)-1);
	SendMessage(g_hwndConsole, EM_SETSEL, (WPARAM)-1, (LPARAM)-1);
	SendMessage(g_hwndConsole, EM_SCROLLCARET, 0, 0);
	SendMessage(g_hwndConsole, WM_VSCROLL, SB_BOTTOM, 0);	// the caret scroll does nothing in a read-only rich edit that has no focus
}

void WndConsole::Print(const char* txt, COLORREF col)
{
	std::string temp;
	temp.reserve(strlen(txt) + 8);

	for (const char* c = txt; *c; c++)
	{
		if (*c == '\n')
			temp.push_back('\r');
		temp.push_back(*c);
	}

	if (!chunks.empty() && chunks.back().second == col)
		chunks.back().first.append(temp);
	else
		chunks.push_back({ temp, col });
	WndMain_UpdateWindows(W_CONSOLE);
}

void WndConsole::AddText()
{
	LRESULT		result;				// PGM
	DWORD		oldPosS, oldPosE;	// PGM
	HWND cons = g_hwndConsole;

	if (chunks.empty())
		return;

	result = SendMessage(cons, EM_GETLINECOUNT, 0, 0);
	// sikk - place the caret at the end of Console before text is inserted. 
	// This is necessary for RichEdit Console to function correctly when text 
	// is selected or caret position moved
	SendMessage(cons, EM_SETSEL, (WPARAM)0, (LPARAM)-1);
	SendMessage(cons, EM_SETSEL, (WPARAM)-1, (LPARAM)-1);

	if (result >= SCROLLBACK_MAX_LINES)
	{
		char replaceText[5];

		replaceText[0] = '\0';

		SendMessage(cons, WM_SETREDRAW, (WPARAM)0, (LPARAM)0);
		SendMessage(cons, EM_GETSEL, (WPARAM)&oldPosS, (LPARAM)&oldPosE);
		SendMessage(cons, EM_SETSEL, 0, SCROLLBACK_DEL_CHARS);
		SendMessage(cons, EM_REPLACESEL, (WPARAM)0, (LPARAM)replaceText);
		SendMessage(cons, EM_SETSEL, oldPosS, oldPosE);
		SendMessage(cons, WM_SETREDRAW, (WPARAM)1, (LPARAM)0);
	}
	// <---PGM

	for (auto &c : chunks)
	{	// each chunk in its own color: set it on the (empty) selection at the end, then type
		CHARFORMATA cf = {};
		cf.cbSize = sizeof(cf);
		cf.dwMask = CFM_COLOR;
		cf.crTextColor = (c.second == (COLORREF)-1) ? Theme::Text : c.second;
		SendMessage(cons, EM_SETCHARFORMAT, SCF_SELECTION, (LPARAM)&cf);
		SendMessage(cons, EM_REPLACESEL, 0, (LPARAM)c.first.c_str());
	}
	SendMessage(cons, EM_SCROLLCARET, 0, 0); // eerie // sikk - removed comment

	g_wndConsole->ScrollToEnd();
	chunks.clear();
}

int WndConsole::OnResized()
{
	GetClientRect(wHwnd, &clientRect);
	MoveWindow(w_hwndCons, clientRect.left, clientRect.top, clientRect.right - clientRect.left, clientRect.bottom - clientRect.top, false);
	return 1;
}

bool WndConsole::TryCopy()
{
	if (GetFocus() != w_hwndCons) return false;
	SendMessage(w_hwndCons, WM_COPY, 0, 0);
	return true;
}

void WndConsole::ForceUpdate()
{
	AddText();
}

int WndConsole::OnMessage(UINT uMsg, WPARAM wParam, LPARAM lParam)
{
	switch (uMsg) {
	case WM_KEYDOWN:
		return QE_KeyDown(wParam, lParam);
	case WM_MOUSEWHEEL:
		Focus();
		if (wParam & MK_SHIFT)
		{
			SendMessage(w_hwndCons, EM_SCROLL, ((short)HIWORD(wParam) < 0) ? (WPARAM)SB_PAGEDOWN : (WPARAM)SB_PAGEUP, 0);
		}
		else
		{
			SendMessage(w_hwndCons, EM_SCROLL, ((short)HIWORD(wParam) < 0) ? (WPARAM)SB_LINEDOWN : (WPARAM)SB_LINEUP, 0);
		}

		return 0;
	}

	return 1;
}
