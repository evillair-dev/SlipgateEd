//==============================
//	Window.cpp
//==============================

#include "pre.h"
#include <dwmapi.h>
#include "qe3.h"
#include "Theme.h"
#include "Window.h"
#include "View.h"


#define WND_RESIZE_SNAP 8
#define WND_MOVE_SNAP 2

WNDCLASS Window::wBaseWC;
std::vector<Window*> Window::windex;
Window* Window::wbInitializing;


/*
==================
Window
==================
*/
Window::Window() :
	v(nullptr), wHwnd(nullptr), 
	instance(0), minWidth(64), minHeight(32), vbits(0), 
	clientRect({ 0,0,0,0 }),
	cursorX(-1), cursorY(-1), mouseWithin(false),
	name(nullptr)
{
	windex.push_back(this);
}

/*
==================
~Window
==================
*/
Window::~Window()
{
	windex.erase(std::find(windex.begin(), windex.end(), this));
}

/*
==================
Window::BaseWindowProc

map win32 msg hwnd to our window class and message the right instance
==================
*/
LONG WINAPI Window::BaseWindowProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
	// CreateWindowEx doesn't return the hwnd until after calling the windowproc a 
	// few times, so keep a temporary note to bypass the still-null pointer during 
	// those calls
	if (Window::wbInitializing)
	{
		Window::wbInitializing->wHwnd = hWnd;
		return Window::wbInitializing->WindowProcedure(uMsg, wParam, lParam);
	}

	for (auto wvIt = Window::windex.begin(); wvIt != Window::windex.end(); ++wvIt)
	{
		if ((*wvIt)->wHwnd == hWnd)
			return (*wvIt)->WindowProcedure(uMsg, wParam, lParam);
	}

	Error("Couldn't find window for hWnd");
	return 0;
}

/*
==================
Window::DarkTitleBar
==================
*/
// floating panels: no Windows frame at all. a header drawn like a docked pane's
// tab strip, and a 1px border like the panes': orange while the window is active
#define FLOAT_EDGE 6	// grab width for sizing, inside the window

static bool FloatChromeOn(HWND hwnd)
{
	LONG style = GetWindowLong(hwnd, GWL_STYLE);
	return !(style & (WS_CHILD | WS_CAPTION)) && (style & WS_THICKFRAME);
}

static void FloatPaintFrame(HWND hwnd, bool active)
{
	HDC dc = GetWindowDC(hwnd);
	RECT w;
	GetWindowRect(hwnd, &w);
	OffsetRect(&w, -w.left, -w.top);
	RECT head = { 1, 1, w.right - 1, 1 + QE3_FLOAT_HEADER };
	Theme::Fill(dc, head, Theme::Panel);
	HBRUSH edge = CreateSolidBrush(active && WndMain_SeveralViews() ? Theme::Accent : Theme::Hot);
	FrameRect(dc, &w, edge);
	DeleteObject(edge);
	char title[64];
	GetWindowTextA(hwnd, title, sizeof(title));
	SetBkMode(dc, TRANSPARENT);
	SetTextColor(dc, active ? Theme::Text : RGB(150, 150, 150));
	HGDIOBJ old = SelectObject(dc, GetStockObject(DEFAULT_GUI_FONT));
	head.left += 8;
	DrawTextA(dc, title, -1, &head, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOPREFIX | DT_END_ELLIPSIS);
	SelectObject(dc, old);
	ReleaseDC(hwnd, dc);
}

static LRESULT CALLBACK FloatChromeProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR, DWORD_PTR)
{
	if (!FloatChromeOn(hwnd))
		return DefSubclassProc(hwnd, msg, wParam, lParam);
	switch (msg)
	{
	case WM_NCCALCSIZE:
	{
		// the client fills the window but for our border and header: no invisible frame
		RECT *rc = wParam ? &((NCCALCSIZE_PARAMS*)lParam)->rgrc[0] : (RECT*)lParam;
		rc->left += 1;
		rc->right -= 1;
		rc->bottom -= 1;
		rc->top = min((int)rc->bottom, (int)rc->top + 1 + QE3_FLOAT_HEADER);
		return 0;
	}
	case WM_NCHITTEST:
	{
		RECT w;
		GetWindowRect(hwnd, &w);
		POINT p = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
		bool l = p.x < w.left + FLOAT_EDGE, r = p.x >= w.right - FLOAT_EDGE;
		bool t = p.y < w.top + 4, b = p.y >= w.bottom - FLOAT_EDGE;
		if (t) return l ? HTTOPLEFT : r ? HTTOPRIGHT : HTTOP;
		if (b) return l ? HTBOTTOMLEFT : r ? HTBOTTOMRIGHT : HTBOTTOM;
		if (l) return HTLEFT;
		if (r) return HTRIGHT;
		if (p.y < w.top + 1 + QE3_FLOAT_HEADER)
			return HTCAPTION;
		return DefSubclassProc(hwnd, msg, wParam, lParam);
	}
	case WM_NCPAINT:
		FloatPaintFrame(hwnd, GetActiveWindow() == hwnd);
		return 0;
	case WM_NCACTIVATE:
		FloatPaintFrame(hwnd, wParam != 0);
		return TRUE;	// nothing of Windows' own frame to draw
	case WM_SETTEXT:
	{
		LRESULT res = DefSubclassProc(hwnd, msg, wParam, lParam);
		FloatPaintFrame(hwnd, GetActiveWindow() == hwnd);
		return res;
	}
	}
	return DefSubclassProc(hwnd, msg, wParam, lParam);
}

void Window::FloatChrome(HWND hwnd)
{
	SetWindowSubclass(hwnd, FloatChromeProc, 0x51E0, 0);	// does nothing while it's docked or has a real caption
	int policy = 1;	// DWMNCRP_DISABLED: DWM would paint over our header and border with its own frame
	DwmSetWindowAttribute(hwnd, 2, &policy, sizeof(policy));	// DWMWA_NCRENDERING_POLICY
	int square = 1;	// DWMWCP_DONOTROUND: our own border, so no rounding or DWM border
	DwmSetWindowAttribute(hwnd, 33, &square, sizeof(square));
	COLORREF none = 0xFFFFFFFE;	// DWMWA_COLOR_NONE
	DwmSetWindowAttribute(hwnd, 34, &none, sizeof(none));
	SetWindowPos(hwnd, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
}

void Window::DarkTitleBar(HWND hwnd)
{
	BOOL dark = TRUE;
	DwmSetWindowAttribute(hwnd, 20, &dark, sizeof(dark));	// DWMWA_USE_IMMERSIVE_DARK_MODE
	if (hwnd != g_hwndMain)
	{
		COLORREF border = RGB(96, 98, 102);	// floating windows get a visible frame (Windows 11; ignored before)
		DwmSetWindowAttribute(hwnd, 34, &border, sizeof(border));	// DWMWA_BORDER_COLOR
		// look like the docked panes: rounded corners, title bar in the tab strip's colours
		int round = 2;	// DWMWCP_ROUND
		DwmSetWindowAttribute(hwnd, 33, &round, sizeof(round));	// DWMWA_WINDOW_CORNER_PREFERENCE
		COLORREF caption = Theme::Panel, text = Theme::Text;
		DwmSetWindowAttribute(hwnd, 35, &caption, sizeof(caption));	// DWMWA_CAPTION_COLOR
		DwmSetWindowAttribute(hwnd, 36, &text, sizeof(text));	// DWMWA_TEXT_COLOR
	}
	AppIcon(hwnd);	// every themed title bar shows the eQuakEd icon, not the blank window one
	if (hwnd != g_hwndMain && !(GetWindowLong(hwnd, GWL_STYLE) & WS_CAPTION))
		FloatChrome(hwnd);	// floating panels and views
}

/*
==================
Window::AppIcon
==================
*/
void Window::AppIcon(HWND hwnd)
{
	static HICON iconBig, iconSmall;
	if (!iconBig)
	{
		iconBig = (HICON)LoadImage(g_qeglobals.d_hInstance, MAKEINTRESOURCE(IDI_ICON1), IMAGE_ICON,
			GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), LR_SHARED);
		iconSmall = (HICON)LoadImage(g_qeglobals.d_hInstance, MAKEINTRESOURCE(IDI_ICON1), IMAGE_ICON,
			GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_SHARED);
	}
	if (iconBig)
		SendMessage(hwnd, WM_SETICON, ICON_BIG, (LPARAM)iconBig);
	if (iconSmall)
		SendMessage(hwnd, WM_SETICON, ICON_SMALL, (LPARAM)iconSmall);
}

/*
==================
Window::Create
==================
*/
void Window::Create()
{
	if (wBaseWC.hInstance != g_qeglobals.d_hInstance)
	{
		wBaseWC.style = CS_OWNDC | CS_DBLCLKS;
		wBaseWC.lpfnWndProc = (WNDPROC)Window::BaseWindowProc;
		wBaseWC.cbClsExtra = 0;
		wBaseWC.cbWndExtra = 0;
		wBaseWC.hInstance = g_qeglobals.d_hInstance;
		wBaseWC.hIcon = 0;
		wBaseWC.hCursor = LoadCursor(NULL, IDC_ARROW);
		wBaseWC.hbrBackground = NULL;
		wBaseWC.lpszMenuName = NULL;
		wBaseWC.lpszClassName = BASE_WINDOW_CLASS;

		if (!RegisterClass(&wBaseWC))
			Error("ViewWnd RegisterClass failed");
	}

	wbInitializing = this;
	wHwnd = CreateWindowEx(
		floating ? QE3_FLOAT_EXSTYLE : WS_EX_TOOLWINDOW,	// extended window style	// sikk---> changed window to "tool window"
		BASE_WINDOW_CLASS,		// registered class name
		name,					// window name
		floating ? QE3_FLOAT_STYLE : QE3_DOCKED_STYLE,	// window style
		64, 64,					// position of window	
		384, 256,				// window size
		g_hwndMain,	// parent or owner window
		NULL,					// menu or child-window identifier
		g_qeglobals.d_hInstance,// application instance
		NULL);					// window-creation data
	wbInitializing = nullptr;

	if (!wHwnd)
		Error(_S("Could not create window: %s, error %i") << name << (int)GetLastError());

	Window::DarkTitleBar(wHwnd);

	RestorePosition();
}






/*
==================
Window::SavePosition
==================
*/
void Window::SavePosition()
{
	wndPos_t pos;
	char lpszName[64];

	if (parked)
		return;		// its floating position was saved when it was parked
	sprintf(lpszName, "%s%i%s", name, instance, floating ? "_float" : "");
	pos = GetPosition();
	Sys_RegistrySaveInfo(lpszName, &pos, sizeof(pos));
}

/*
==================
Window::RestorePosition
==================
*/
void Window::RestorePosition()
{
	wndPos_t pos;
	LONG lSize = sizeof(pos);
	char lpszName[64];

	sprintf(lpszName, "%s%i%s", name, instance, floating ? "_float" : "");

	if (floating)
	{
		// screen coordinates; negative is valid for a monitor left of or above the primary
		if (!Sys_RegistryLoadInfo(lpszName, &pos, &lSize) || !MonitorFromRect(&pos.rc, MONITOR_DEFAULTTONULL))
			SetPosition(200, 200, 680, 840, false);
		else
			SetPosition(pos);
		return;
	}

	if (!Sys_RegistryLoadInfo(lpszName, &pos, &lSize))
	{
		SetPosition(32, 64, 320, 240, true);
		return;
	}

	if (pos.rc.left < 0)
		pos.rc.left = 0;
	if (pos.rc.top < 0)
		pos.rc.top = 0;
	if (pos.rc.right < pos.rc.left + minWidth)
		pos.rc.right = pos.rc.left + minWidth;
	if (pos.rc.bottom < pos.rc.top + minHeight)
		pos.rc.bottom = pos.rc.top + minHeight;

	SetPosition(pos);
}

/*
==================
Window::SetPosition
==================
*/
void Window::SetPosition(int l, int t, int r, int b, bool show)
{
	MoveWindow(wHwnd, l, t, r - l, b - t, FALSE);
	InvalidateRect(wHwnd, NULL, FALSE);

	if (show)
		Show();
	else
		Hide();
}

void Window::SetPosition(wndPos_t pos)
{
	SetPosition(pos.rc.left, pos.rc.top, pos.rc.right, pos.rc.bottom, (pos.vis > 0));
}

Window::wndPos_t Window::GetPosition()
{
	wndPos_t pos;
	pos.vis = IsWindowVisible(wHwnd);
	GetWindowRect(wHwnd, &pos.rc);
	if (!floating)
		MapWindowPoints(NULL, g_hwndMain, (POINT *)&pos.rc, 2);
	return pos;
}



void Window::ForceUpdate()
{
	InvalidateRect(wHwnd, &clientRect, FALSE);
	//UpdateWindow(wHwnd);
}

/*
==================
Window::Park

turn a floating window into a child of the main window
==================
*/
void Window::Park(HWND parent)
{
	if (!parent)
		parent = g_hwndMain;
	if (parked)
	{
		if (GetParent(wHwnd) != parent)	// moving between hosts
		{
			ShowWindow(wHwnd, SW_HIDE);
			SetParent(wHwnd, parent);
		}
		return;
	}
	SavePosition();
	ShowWindow(wHwnd, SW_HIDE);
	floating = false;
	parked = true;
	SetWindowLong(wHwnd, GWL_STYLE, WS_CHILD | WS_CLIPSIBLINGS | WS_CLIPCHILDREN);
	SetParent(wHwnd, parent);
	SetWindowPos(wHwnd, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
}

/*
==================
Window::Unpark
==================
*/
void Window::Unpark()
{
	if (!parked)
		return;
	ShowWindow(wHwnd, SW_HIDE);
	SetParent(wHwnd, NULL);
	SetWindowLong(wHwnd, GWL_STYLE, QE3_FLOAT_STYLE);
	SetWindowLong(wHwnd, GWL_EXSTYLE, QE3_FLOAT_EXSTYLE);
	SetWindowLongPtr(wHwnd, GWLP_HWNDPARENT, (LONG_PTR)g_hwndMain);	// owner again
	SetWindowPos(wHwnd, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
	floating = true;
	parked = false;
	RestorePosition();
}

/*
==================
Window::SetFloating

for docked views (Float Windows): on gives it a frame of its own, at spot (outer,
screen) if given, else its saved floating spot or framed where it sat in the dock; off makes it a child of the
main window again, which then places it
==================
*/
void Window::SetFloating(bool on, const RECT *spot, bool show)
{
	if (floating == on || parked)
		return;

	RECT rc;
	GetWindowRect(wHwnd, &rc);	// screen
	if (!on)
		SavePosition();		// its floating spot, for next time
	ShowWindow(wHwnd, SW_HIDE);
	if (on)
	{
		SetParent(wHwnd, NULL);
		SetWindowLong(wHwnd, GWL_STYLE, QE3_FLOAT_STYLE);
		SetWindowLong(wHwnd, GWL_EXSTYLE, QE3_FLOAT_EXSTYLE);
		SetWindowLongPtr(wHwnd, GWLP_HWNDPARENT, (LONG_PTR)g_hwndMain);	// owner: stays above the main window
	}
	else
	{
		SetWindowLong(wHwnd, GWL_STYLE, QE3_DOCKED_STYLE);
		SetWindowLong(wHwnd, GWL_EXSTYLE, WS_EX_TOOLWINDOW);
		SetParent(wHwnd, g_hwndMain);
	}
	SetWindowPos(wHwnd, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
	floating = on;
	if (!on)
		return;

	Window::DarkTitleBar(wHwnd);
	wndPos_t pos;
	LONG lSize = sizeof(pos);
	char lpszName[64];
	sprintf(lpszName, "%s%i_float", name, instance);
	if (spot)
		rc = *spot;
	else if (Sys_RegistryLoadInfo(lpszName, &pos, &lSize) && MonitorFromRect(&pos.rc, MONITOR_DEFAULTTONULL))
		rc = pos.rc;
	else
	{
		RECT frame = { 0, 0, 0, 0 };
		frame = { -1, -1 - QE3_FLOAT_HEADER, 1, 1 };	// our own frame, see FloatChrome
		rc.left += frame.left;
		rc.top += frame.top;
		rc.right += frame.right;
		rc.bottom += frame.bottom;
		if (rc.right - rc.left < 200 || rc.bottom - rc.top < 150 || !MonitorFromRect(&rc, MONITOR_DEFAULTTONULL))
			rc = { 200, 200, 680, 600 };
	}
	SetPosition(rc.left, rc.top, rc.right, rc.bottom, show);
	RedrawWindow(wHwnd, NULL, NULL, RDW_INVALIDATE | RDW_FRAME | RDW_ERASE | RDW_ALLCHILDREN);	// child scroll bars repaint too
}

/*
==================
Window::Toggle
==================
*/
void Window::Toggle()
{
	if (IsWindowVisible(wHwnd))
	{
		// floating windows always sit above the main window, and clicking a toolbar
		// button activates the main window, so for them just close
		if (floating ? IsIconic(wHwnd) : !IsOnTop())
		{
			Focus();
		}
		else
			Hide();
	}
	else
	{
		Show();
		Focus();
	}
}

/*
==================
Window::Swap
==================
*/
void Window::Swap(Window &other)
{
	WINDOWPLACEMENT myWP, otherWP;
	BOOL meVis, otherVis;

	meVis = IsWindowVisible(wHwnd);
	otherVis = IsWindowVisible(other.wHwnd);

	memset(&myWP, 0, sizeof(myWP));
	memset(&otherWP, 0, sizeof(otherWP));
	myWP.length = otherWP.length = sizeof(otherWP);

	GetWindowPlacement(wHwnd, &myWP);
	GetWindowPlacement(other.wHwnd, &otherWP);

	SetWindowPlacement(wHwnd, &otherWP);
	SetWindowPlacement(other.wHwnd, &myWP);

	if (meVis) other.Show();
	else other.Hide();
	if (otherVis) Show();
	else Hide();
}

void Window::CopyPositionFrom(Window &other)
{
	wndPos_t mypos = GetPosition();
	wndPos_t pos = other.GetPosition();
	pos.vis = mypos.vis;
	SetPosition(pos);
}




/*
==================
Window::SetTitle
==================
*/
void Window::SetTitle(const char * title)
{
	SetWindowText(wHwnd, title);
}

/*
==================
Window::GetMsgXY
==================
*/
void Window::GetMsgXY(LPARAM l, int &x, int &y)
{
	x = (short)LOWORD(l);	// horizontal position of cursor 
	y = (int)clientRect.bottom - 1 - (short)HIWORD(l);	// vertical position of cursor 
}




/*
==================
Window::WindowProcedure
==================
*/
int Window::WindowProcedure(UINT uMsg, WPARAM wParam, LPARAM lParam)
{
	switch (uMsg)
	{
	case WM_CTLCOLOREDIT:		// the texture search box
		if (vbits == W_TEXTURE)
		{
			SetTextColor((HDC)wParam, Theme::Text);
			SetBkColor((HDC)wParam, Theme::Field);
			return (int)(LONG_PTR)Theme::Brush(Theme::Field);
		}
		break;

	case WM_CTLCOLORSTATIC:		// read-only edit boxes (the console)
		if (vbits == W_CONSOLE)
		{
			static HBRUSH consoleBrush = Theme::Brush(Theme::Console);
			SetTextColor((HDC)wParam, Theme::Text);
			SetBkColor((HDC)wParam, Theme::Console);
			return (int)(LONG_PTR)consoleBrush;		// GDI handles fit in 32 bits
		}
		break;

	case WM_DESTROY:
		//ReleaseDC(wHwnd, w_hdc);
		return OnDestroy();

	case WM_CREATE:
		//w_hdc = GetDC(wHwnd);
		return OnCreate();

	case WM_PAINT:
		if (!IsWindowVisible(wHwnd)) return 0;
		if (OnPaint())
			return DefWindowProc(wHwnd, uMsg, wParam, lParam);
		return 1;

	case WM_SIZE:
		GetClientRect(wHwnd, &clientRect);
		OnResized();
		InvalidateRect(wHwnd, NULL, FALSE);
		return 0;

		// sikk---> Window Management
	case WM_SIZING:
		if (floating)
		{
			WndMain_SnapFloating(wHwnd, (LPRECT)lParam, (int)wParam);	// to the other floating windows
			return 1;
		}
		if (TryDocking(wParam, (LPRECT)lParam))
			return 1;
		break;

	case WM_MOVING:
		if (floating)
		{
			WndMain_SnapFloating(wHwnd, (LPRECT)lParam, 0);
			return 1;
		}
		if (TryDocking(0, (LPRECT)lParam))
			return 1;
		break;
		// <---sikk

	case WM_NCCALCSIZE:// don't let windows copy pixels
		DefWindowProc(wHwnd, uMsg, wParam, lParam);
		return WVR_REDRAW;

	case WM_GETMINMAXINFO:
	{
		LPMINMAXINFO lpmmi = (LPMINMAXINFO)lParam;
		lpmmi->ptMinTrackSize.x = minWidth;
		lpmmi->ptMinTrackSize.y = minHeight;
		return 0;
	}

	case WM_KILLFOCUS:
	case WM_SETFOCUS:
		SendMessage(wHwnd, WM_NCACTIVATE, uMsg == WM_SETFOCUS, 0);
		return 0;

	case WM_CLOSE:
		if (floating)
			Hide();		// keep it around so the hotkey can bring it back
		else
			DestroyWindow(wHwnd);
		return 0;

	case WM_NCLBUTTONDOWN:
	case WM_NCRBUTTONDOWN:
		Focus();
		break;

	case WM_NCRBUTTONUP:
		if (floating && WndMain_CaptionMenu(wHwnd, wParam, lParam))
			return 0;
		break;

	case WM_CONTEXTMENU:
		if (floating && WndMain_FrameContextMenu(wHwnd, lParam))
			return 0;
		break;

	case WM_NCHITTEST:
		if (floating)
			if (int hit = WndMain_FloatHitTest(wHwnd, lParam))
				return hit;
		break;

	// generate mouseout events on all windows by default
	case WM_MOUSEMOVE:
		if (!mouseWithin)
		{
			mouseWithin = true;
			TRACKMOUSEEVENT tmev;
			tmev.cbSize = sizeof(TRACKMOUSEEVENT);
			tmev.hwndTrack = wHwnd;
			tmev.dwFlags = TME_LEAVE;

			TrackMouseEvent(&tmev);
		}
		break;
	case WM_MOUSELEAVE:
		mouseWithin = false;
		break;
	}

	if (!OnMessage(uMsg, wParam, lParam))
		return 0;

	return DefWindowProc(wHwnd, uMsg, wParam, lParam);
}

int Window::OnMessage(UINT uMsg, WPARAM wParam, LPARAM lParam) { return 1; }
int Window::OnCreate() { return 1; }
int Window::OnDestroy() { return 1; }
int Window::OnPaint() { return 1; }
int Window::OnResized() { return 1; }

void Window::MoveRect(HWND hwnd, RECT r)
{
	SetWindowPos(hwnd, HWND_TOP, r.left, r.top, r.right, r.bottom, SWP_NOACTIVATE | SWP_NOCOPYBITS | SWP_NOZORDER);
}

void Window::MoveRect(HWND hwnd, int left, int top, int right, int bottom)
{
	SetWindowPos(hwnd, HWND_TOP, left, top, right, bottom, SWP_NOACTIVATE | SWP_NOCOPYBITS | SWP_NOZORDER);
}



/*
========================================================================

	DOCKING

========================================================================
*/

/*
==================
Window::FindClosestHorizontal
==================
*/
int Window::FindClosestHorizontal(int h, LPRECT field)
{
	RECT wr;
	int best;

	if (field->bottom - h < h - field->top)
		best = field->bottom;
	else
		best = field->top;

	for (auto wvIt = windex.begin(); wvIt != windex.end(); ++wvIt)
	{
		if ((*wvIt) == this)
			continue;
		if (!IsWindowVisible((*wvIt)->wHwnd))
			continue;

		GetWindowRect((*wvIt)->wHwnd, &wr);
		if (abs(wr.top - h) < abs(best - h))
			best = wr.top;

		if (abs(wr.bottom - h) < abs(best - h))
			best = wr.bottom;
	}
	return best;
}

/*
==================
Window::SnapToClosestHorizontal
==================
*/
bool Window::SnapToClosestHorizontal(LPRECT win, LPRECT field, bool down)
{
	int best;
	int h = down ? win->bottom : win->top;

	best = FindClosestHorizontal(h, field);

	if (abs(best - h) < WND_RESIZE_SNAP)
	{
		if (down)
			win->bottom = best;
		else
			win->top = best;
		return true;
	}
	return false;
}

/*
==================
Window::FindClosestVertical
==================
*/
int Window::FindClosestVertical(int v, LPRECT field)
{
	RECT wr;
	int best;

	if (field->right - v < v - field->left)
		best = field->right;
	else
		best = field->left;

	for (auto wvIt = windex.begin(); wvIt != windex.end(); ++wvIt)
	{
		if ((*wvIt) == this)
			continue;
		if (!IsWindowVisible((*wvIt)->wHwnd))
			continue;

		GetWindowRect((*wvIt)->wHwnd, &wr);
		if (abs(wr.left - v) < abs(best - v))
			best = wr.left;

		if (abs(wr.right - v) < abs(best - v))
			best = wr.right;
	}
	return best;
}

/*
==================
Window::SnapToClosestVertical
==================
*/
bool Window::SnapToClosestVertical(LPRECT win, LPRECT field, bool right)
{
	int best;
	int v = right ? win->right : win->left;

	best = FindClosestVertical(v, field);

	if (abs(best - v) < WND_RESIZE_SNAP)
	{
		if (right)
			win->right = best;
		else
			win->left = best;
		return true;
	}
	return false;
}

/*
==================
Window::SnapMove
==================
*/
bool Window::SnapMove(LPRECT win, LPRECT field)
{
	int bestLo, bestHi, best, margin;
	bool moved = false;

	bestLo = FindClosestVertical(win->left, field);
	bestHi = FindClosestVertical(win->right, field);

	if (abs(bestLo - win->left) < abs(bestHi - win->right))
	{
		best = bestLo;
		margin = bestLo - win->left;
	}
	else
	{
		best = bestHi;
		margin = bestHi - win->right;
	}

	if (abs(margin) < WND_MOVE_SNAP)
	{
		win->left += margin;
		win->right += margin;
		moved = true;
	}

	bestLo = FindClosestHorizontal(win->top, field);
	bestHi = FindClosestHorizontal(win->bottom, field);
	if (abs(bestLo - win->top) < abs(bestHi - win->bottom))
	{
		best = bestLo;
		margin = bestLo - win->top;
	}
	else
	{
		best = bestHi;
		margin = bestHi - win->bottom;
	}

	if (abs(margin) < WND_MOVE_SNAP)
	{
		win->top += margin;
		win->bottom += margin;
		moved = true;
	}

	return moved;
}

/*
==================
Window::TryDocking
==================
*/
bool Window::TryDocking(long side, LPRECT rect)
{
	RECT	field, statusrect, toolbarrect;
	if (floating)
		return false;
	GetWindowRect(g_hwndRebar, &toolbarrect);
	GetWindowRect(g_hwndStatus, &statusrect);

	// FIXME: assumes toolbar is at the top of the screen
	GetClientRect(g_hwndMain, &field);
	field.top = toolbarrect.bottom;
	field.bottom = statusrect.top;

	switch (side)
	{
	case 0:
		if (SnapMove(rect, &field))
			return true;
		break;
	case WMSZ_LEFT:
		if (SnapToClosestVertical(rect, &field, false))
			return true;
		break;
	case WMSZ_RIGHT:
		if (SnapToClosestVertical(rect, &field, true))
			return true;
		break;
	case WMSZ_TOP:
		if (SnapToClosestHorizontal(rect, &field, false))
			return true;
		break;
	case WMSZ_BOTTOM:
		if (SnapToClosestHorizontal(rect, &field, true))
			return true;
		break;
	case WMSZ_TOPLEFT:		// the + operators here avoid short circuiting out of one of the tests
		if (SnapToClosestHorizontal(rect, &field, false) + SnapToClosestVertical(rect, &field, false))
			return true;
		break;
	case WMSZ_TOPRIGHT:
		if (SnapToClosestHorizontal(rect, &field, false) + SnapToClosestVertical(rect, &field, true))
			return true;
		break;
	case WMSZ_BOTTOMLEFT:
		if (SnapToClosestHorizontal(rect, &field, true) + SnapToClosestVertical(rect, &field, false))
			return true;
		break;
	case WMSZ_BOTTOMRIGHT:
		if (SnapToClosestHorizontal(rect, &field, true) + SnapToClosestVertical(rect, &field, true))
			return true;
		break;
	}
	return false;
}
