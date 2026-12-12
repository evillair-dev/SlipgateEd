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

/*
==================
scrollbar: the same thin one as the texture browser (the system one stays wide and light)
==================
*/
#define CONSCROLL_W 9
static HWND g_hwndConScroll;

struct conThumb_t { int top, length, track, range, first; };
static conThumb_t ConThumb(HWND bar)
{
	RECT r, cr;
	GetClientRect(bar, &r);
	GetClientRect(g_hwndConsole, &cr);
	conThumb_t t;
	int ends = r.right;	// left empty, like the texture browser's
	t.track = max(0, (int)r.bottom - 2 * ends);
	int lines = max(1, (int)SendMessage(g_hwndConsole, EM_GETLINECOUNT, 0, 0));
	t.first = (int)SendMessage(g_hwndConsole, EM_GETFIRSTVISIBLELINE, 0, 0);
	POINTL bottom = { 0, max(0, (int)cr.bottom - 1) };
	int last = (int)SendMessage(g_hwndConsole, EM_LINEFROMCHAR, (WPARAM)SendMessage(g_hwndConsole, EM_CHARFROMPOS, 0, (LPARAM)&bottom), 0);
	int page = max(1, last - t.first + 1);
	t.range = max(0, lines - page);
	t.length = t.range ? max(24, t.track * page / lines) : t.track;
	t.length = min(t.length, t.track);
	t.top = ends + (t.range ? (t.track - t.length) * min(t.first, t.range) / t.range : 0);
	return t;
}

static LRESULT CALLBACK ConScrollProc(HWND wnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
	static int grabY, grabFirst;
	static bool dragging;
	int y = (short)HIWORD(lParam);
	switch (msg)
	{
	case WM_ERASEBKGND:
		return 1;
	case WM_PAINT:
	{
		PAINTSTRUCT ps;
		RECT r;
		HDC dc = BeginPaint(wnd, &ps);
		GetClientRect(wnd, &r);
		Theme::Fill(dc, r, RGB(23, 23, 23));
		if (g_hwndConsole)
		{
			conThumb_t t = ConThumb(wnd);
			if (t.range)
			{
				int mid = r.right / 2;
				HGDIOBJ oldPen = SelectObject(dc, GetStockObject(NULL_PEN));
				HGDIOBJ oldBrush = SelectObject(dc, Theme::Brush(RGB(100, 100, 100)));
				RoundRect(dc, mid - 2, t.top, mid + 3, t.top + t.length + 1, 5, 5);
				SelectObject(dc, oldBrush);
				SelectObject(dc, oldPen);
			}
		}
		EndPaint(wnd, &ps);
		return 0;
	}
	case WM_LBUTTONDOWN:
	{
		conThumb_t t = ConThumb(wnd);
		if (y < t.top)
			SendMessage(g_hwndConsole, EM_SCROLL, SB_PAGEUP, 0);
		else if (y >= t.top + t.length)
			SendMessage(g_hwndConsole, EM_SCROLL, SB_PAGEDOWN, 0);
		else
		{
			dragging = true;
			grabY = y;
			grabFirst = t.first;
			SetCapture(wnd);
		}
		InvalidateRect(wnd, NULL, FALSE);
		return 0;
	}
	case WM_MOUSEMOVE:
	{
		if (!dragging)
			return 0;
		conThumb_t t = ConThumb(wnd);
		if (t.track > t.length)
		{
			int to = max(0, min(t.range, grabFirst + (y - grabY) * t.range / (t.track - t.length)));
			SendMessage(g_hwndConsole, EM_LINESCROLL, 0, to - t.first);
		}
		InvalidateRect(wnd, NULL, FALSE);
		return 0;
	}
	case WM_LBUTTONUP:
		if (dragging)
			ReleaseCapture();
		return 0;
	case WM_CAPTURECHANGED:
		dragging = false;
		return 0;
	}
	return DefWindowProc(wnd, msg, wParam, lParam);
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
	if (msg == WM_PAINT && g_hwndConScroll)
	{	// any scroll repaints the text: the bar follows
		LRESULT res = DefSubclassProc(wnd, msg, wParam, lParam);
		InvalidateRect(g_hwndConScroll, NULL, FALSE);
		return res;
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
		ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | WS_CHILD | WS_TABSTOP | WS_VISIBLE,	// our own scrollbar beside it
		clientRect.left, clientRect.top, max(0, (int)(clientRect.right - clientRect.left) - CONSCROLL_W), clientRect.bottom - clientRect.top,
		wHwnd,
		(HMENU)IDC_E_STATUS,
		g_qeglobals.d_hInstance,
		NULL);

	if (!w_hwndCons)
		Error(_S("CreateWindowEx: Failed %i") << (int)GetLastError());

	HFONT font = CreateFont(-(Theme::uiFontSize - 1), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
		OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN, "Consolas");
	SendMessage(w_hwndCons, WM_SETFONT, (WPARAM)font, (LPARAM)TRUE);
	SetWindowTheme(w_hwndCons, L"DarkMode_Explorer", NULL);
	if (richLib)
		SendMessage(w_hwndCons, EM_SETBKGNDCOLOR, 0, (LPARAM)Theme::Console);
	SetWindowSubclass(w_hwndCons, ConsoleLineProc, 1, 0);

	g_hwndConsole = w_hwndCons;

	WNDCLASSA wc = {};
	wc.lpfnWndProc = ConScrollProc;
	wc.hInstance = g_qeglobals.d_hInstance;
	wc.hCursor = LoadCursor(NULL, IDC_ARROW);
	wc.lpszClassName = "EqdConScroll";
	RegisterClassA(&wc);
	g_hwndConScroll = CreateWindowA("EqdConScroll", "", WS_CHILD | WS_VISIBLE,
		max(0, (int)clientRect.right - CONSCROLL_W), clientRect.top, CONSCROLL_W, clientRect.bottom - clientRect.top,
		wHwnd, NULL, g_qeglobals.d_hInstance, NULL);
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
	int w = max(0, (int)(clientRect.right - clientRect.left) - CONSCROLL_W);
	MoveWindow(w_hwndCons, clientRect.left, clientRect.top, w, clientRect.bottom - clientRect.top, false);
	if (g_hwndConScroll)
		MoveWindow(g_hwndConScroll, clientRect.left + w, clientRect.top, CONSCROLL_W, clientRect.bottom - clientRect.top, TRUE);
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
