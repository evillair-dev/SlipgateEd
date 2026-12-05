//==============================
//	WndTexture.cpp
//==============================

#include "pre.h"
#include "qe3.h"
#include "Theme.h"
#include "TextureGroup.h"
#include "WndTexture.h"
#include "TextureView.h"
#include "TexBrowserRenderer.h"
#include "Tool.h"
#include "TextureTool.h"
#include "select.h"
#include "WndTexList.h"

HWND g_hwndTexture;
static LRESULT CALLBACK TexScrollProc(HWND wnd, UINT uMsg, WPARAM wParam, LPARAM lParam);

WndTexture::WndTexture()
{
	name = "TextureWindow";
	vbits = W_TEXTURE;
	minWidth = TEXSEARCH_X + 120;
	minHeight = 160;
}

WndTexture::~WndTexture()
{
}

void WndTexture::Initialize()
{
	texv = &g_vTexture;
	v = texv;
	floating = true;
	Create();

	UpdateTitle();
	g_hwndTexture = wHwnd;

	tbr = new TexBrowserRenderer(*texv);
	r = tbr;

	texv->LoadFilters();
	w_hwndSearch = CreateWindowEx(0, "EDIT", "", WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL,
		0, 0, 10, 10, wHwnd, NULL, g_qeglobals.d_hInstance, NULL);
	SendMessage(w_hwndSearch, WM_SETFONT, (WPARAM)Theme::UIFont(), TRUE);
	SendMessageW(w_hwndSearch, 0x1501 /*EM_SETCUEBANNER*/, TRUE, (LPARAM)L"Search...");
	const char *labels[TEXBTN_COUNT] = { "Name", "Usage", "Group", "Used" };
	for (int i = 0; i < TEXBTN_COUNT; i++)
	{
		w_hwndButtons[i] = CreateWindowEx(0, "BUTTON", labels[i], WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
			0, 0, 10, 10, wHwnd, (HMENU)(INT_PTR)(100 + i), g_qeglobals.d_hInstance, NULL);
		SendMessage(w_hwndButtons[i], WM_SETFONT, (WPARAM)Theme::UIFont(), TRUE);
		Theme::NoErase(w_hwndButtons[i]);
	}
	WNDCLASSA wc = {};
	wc.lpfnWndProc = TexScrollProc;
	wc.hInstance = g_qeglobals.d_hInstance;
	wc.hCursor = LoadCursor(NULL, IDC_ARROW);
	wc.lpszClassName = "TexScroll";
	RegisterClassA(&wc);
	w_hwndScroll = CreateWindowA("TexScroll", "", WS_CHILD | WS_VISIBLE,
		0, 0, 10, 10, wHwnd, NULL, g_qeglobals.d_hInstance, NULL);
	GetClientRect(wHwnd, &clientRect);
	OnResized();
}

/*
============================================================================

SCROLLBAR

drawn here because the system one stays light

============================================================================
*/

static LRESULT CALLBACK TexScrollProc(HWND wnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
	return g_wndTexture->ScrollbarProc(wnd, uMsg, wParam, lParam);
}

// where the thumb sits in a bar of this size; the ends are left empty
struct texThumb_t { int arrow, top, length, track, range; };
static texThumb_t TexThumb(HWND wnd, TextureView &tv)
{
	RECT r;
	GetClientRect(wnd, &r);
	texThumb_t t;
	t.arrow = r.right;
	t.track = max(0, (int)r.bottom - 2 * t.arrow);
	int content = max(1, tv.ContentHeight()), page = tv.GetHeight();
	t.range = max(0, content - page);
	t.length = t.range ? max(24, t.track * page / content) : t.track;
	t.length = min(t.length, t.track);
	t.top = t.arrow + (t.range ? (t.track - t.length) * -tv.GetScroll() / t.range : 0);
	return t;
}

void WndTexture::UpdateScrollbar()
{
	if (!w_hwndScroll)
		return;

	static int scroll, content, page;
	if (scroll == texv->GetScroll() && content == texv->ContentHeight() && page == texv->GetHeight())
		return;
	scroll = texv->GetScroll();
	content = texv->ContentHeight();
	page = texv->GetHeight();
	InvalidateRect(w_hwndScroll, NULL, FALSE);
}

LRESULT WndTexture::ScrollbarProc(HWND wnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
	static int grabY, grabScroll;
	static bool dragging;
	int y = (short)HIWORD(lParam);
	int to = texv->GetScroll();

	switch (uMsg)
	{
	case WM_ERASEBKGND:
		return 1;

	case WM_PAINT:
	{
		PAINTSTRUCT ps;
		RECT r;
		HDC dc = BeginPaint(wnd, &ps);
		GetClientRect(wnd, &r);
		texThumb_t t = TexThumb(wnd, *texv);
		// matches the dark system scrollbar on the lists
		Theme::Fill(dc, r, RGB(23, 23, 23));
		if (t.range)
		{
			int mid = r.right / 2;
			RECT thumb = { mid - 3, t.top, mid + 3, t.top + t.length };
			Theme::Fill(dc, thumb, RGB(159, 159, 159));
		}
		EndPaint(wnd, &ps);
		return 0;
	}

	case WM_LBUTTONDOWN:
	{
		texThumb_t t = TexThumb(wnd, *texv);
		if (y < t.top)						to += texv->GetHeight();
		else if (y >= t.top + t.length)			to -= texv->GetHeight();
		else
		{
			dragging = true;
			grabY = y;
			grabScroll = to;
			SetCapture(wnd);
		}
		break;
	}

	case WM_MOUSEMOVE:
	{
		if (!dragging)
			return 0;
		texThumb_t t = TexThumb(wnd, *texv);
		if (t.track > t.length)
			to = grabScroll - (y - grabY) * t.range / (t.track - t.length);
		break;
	}

	case WM_LBUTTONUP:
		if (dragging)
			ReleaseCapture();
		return 0;

	case WM_CAPTURECHANGED:
		dragging = false;
		return 0;

	default:
		return DefWindowProc(wnd, uMsg, wParam, lParam);
	}

	texv->Scroll(to - texv->GetScroll(), false);
	RedrawWindow(wHwnd, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW | RDW_NOCHILDREN);
	RedrawWindow(wnd, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
	return 0;
}

void WndTexture::RefreshButtons()
{
	for (HWND button : w_hwndButtons)
		InvalidateRect(button, NULL, FALSE);
	WndTexStrip_Refresh();
}

void WndTexture::ShowBar(bool on)
{
	g_texBarHeight = on ? TEXBAR_FULL : 0;
	for (HWND button : w_hwndButtons)
		if (button)
			ShowWindow(button, on ? SW_SHOW : SW_HIDE);
	if (w_hwndSearch)
		ShowWindow(w_hwndSearch, on ? SW_SHOW : SW_HIDE);
	if (wHwnd)
	{
		GetClientRect(wHwnd, &clientRect);
		OnResized();
		texv->Refresh();
		InvalidateRect(wHwnd, NULL, FALSE);
	}
}

void WndTexture::UpdateTitle()
{
	SetTitle("Textures");	// the [Used] button shows the filter state
}

void WndTexture::DoPopupMenu(int x, int y)
{
	HMENU	hMenu;
	POINT	point;
	int		mnum, retval;

	Texture* tx = texv->TexAtCursorPos(x, y);
	TextureGroup* tg = texv->TexGroupAtCursorPos(x, y);
	
	if (tx) mnum = 2;
	else if (tg) mnum = 1;
	else mnum = 0;

	GetCursorPos(&point);
	hMenu = GetSubMenu(LoadMenu(g_qeglobals.d_hInstance, MAKEINTRESOURCE(IDR_CONTEXT_TEXGRP)), mnum);

	WndMain_CheckMenuItem(hMenu, ID_TEXTURES_HIDEUNUSED, g_cfgUI.HideUnusedTextures);
	const int removeWad = 49950;
	if (tg && mnum == 1)
	{
		std::string label = "Remove " + tg->name + " from Map";
		for (size_t i = 0; (i = label.find('&', i)) != std::string::npos; i += 2)
			label.insert(i, "&");
		InsertMenuA(hMenu, 3, MF_BYPOSITION | MF_STRING, removeWad, label.c_str());
	}

	retval = TrackPopupMenu(hMenu, TPM_LEFTALIGN | TPM_NONOTIFY | TPM_RETURNCMD | TPM_RIGHTBUTTON, point.x, point.y, 0, wHwnd, NULL);

	switch (retval)
	{
	case ID_TEXTURES_RELOADWAD:
		Textures::MenuReloadGroup(tg);
		break;
	case removeWad:
		g_texTool->RemoveWad(tg->name);
		break;
	case ID_TEXTURES_SELECTMATCHINGCTX:
		Selection::MatchingTextures(tx);
		break;
	case ID_TEXTURES_REPLACEMATCHINGCTX:
		g_texTool->FindTextureDialog(tx);
		break;
	default:
		PostMessage(g_hwndMain, WM_COMMAND, retval, 0);
	}

	DestroyMenu(hMenu);
}


int WndTexture::OnMessage(UINT uMsg, WPARAM wParam, LPARAM lParam)
{
	if (uMsg == WM_DRAWITEM)
	{
		DRAWITEMSTRUCT *dis = (DRAWITEMSTRUCT*)lParam;
		int i = (int)dis->CtlID - 100;
		const bool on[TEXBTN_COUNT] = { !texv->SortByUsage(), texv->SortByUsage(), texv->Grouped(), g_cfgUI.HideUnusedTextures };
		if (i < 0 || i >= TEXBTN_COUNT)
			return 1;
		char text[16] = "";
		GetWindowText(dis->hwndItem, text, sizeof(text));
		Theme::Fill(dis->hDC, dis->rcItem, on[i] ? Theme::Accent : Theme::Button);
		SetBkMode(dis->hDC, TRANSPARENT);
		SetTextColor(dis->hDC, on[i] ? Theme::Field : Theme::Text);
		DrawText(dis->hDC, text, -1, &dis->rcItem, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
		return 0;
	}

	if (uMsg == WM_COMMAND && LOWORD(wParam) >= 100 && LOWORD(wParam) < 100 + TEXBTN_COUNT)
	{
		int i = LOWORD(wParam) - 100;
		if (i == TEXBTN_USED)
			PostMessage(g_hwndMain, WM_COMMAND, ID_TEXTURES_HIDEUNUSED, 0);
		else if (i == TEXBTN_GROUP)
			texv->ToggleGrouped();
		else
			texv->SetSortByUsage(i == TEXBTN_USAGE);
		RefreshButtons();
		SetFocus(wHwnd);	// so hotkeys keep working
		WndMain_UpdateWindows(W_TEXTURE);
		return 0;
	}

	if (uMsg == WM_COMMAND && w_hwndSearch && (HWND)lParam == w_hwndSearch)
	{
		if (HIWORD(wParam) == EN_CHANGE)
		{
			char text[64] = "";
			GetWindowText(w_hwndSearch, text, sizeof(text));
			texv->SetSearch(text);
			WndMain_UpdateWindows(W_TEXTURE);
		}
		return 0;
	}

	if (Tool::HandleInputTex(uMsg, wParam, lParam, *texv, *this))
	{
		if (uMsg > WM_MOUSEFIRST && uMsg <= WM_MOUSELAST)
			Focus();
		return 1;
	}
	/*
	int xPos, yPos, fwKeys;
	switch (uMsg)
	{
	case WM_KEYDOWN:
		return QE_KeyDown(wParam, lParam);
	//case WM_KEYUP:
	//	return QE_KeyUp(wParam);

	case WM_MOUSEWHEEL:
		Focus();
		fwKeys = wParam;
		if (fwKeys & MK_CONTROL)
		{
			if ((short)HIWORD(wParam) < 0)
				texv->Scale(0.8f);
			else
				texv->Scale(1.25f);
		}
		else
		{
			texv->Scroll(((short)HIWORD(wParam) < 0) ? -64.0f : 64.0f, (fwKeys & MK_SHIFT) > 0);
		}
		WndMain_UpdateWindows(W_TEXTURE);
		return 0;

	case WM_MBUTTONDOWN:
	case WM_RBUTTONDOWN:
	case WM_LBUTTONDOWN:
		Focus();
		SetCapture(w_hwnd);
		xPos = (short)LOWORD(lParam);  // horizontal position of cursor 
		yPos = (short)HIWORD(lParam);  // vertical position of cursor 

		texv->MouseDown(xPos, yPos, wParam);
		return 0;

	case WM_MBUTTONUP:
	case WM_RBUTTONUP:
	case WM_LBUTTONUP:
		xPos = (short)LOWORD(lParam);  // horizontal position of cursor 
		yPos = (short)HIWORD(lParam);  // vertical position of cursor 

		texv->MouseUp(xPos, yPos, wParam);
		if (!(wParam & (MK_LBUTTON | MK_RBUTTON | MK_MBUTTON)))
			ReleaseCapture();
		return 0;

	case WM_MOUSEMOVE:
		xPos = (short)LOWORD(lParam);  // horizontal position of cursor 
		yPos = (short)HIWORD(lParam);  // vertical position of cursor 

		texv->MouseMoved(xPos, yPos, wParam);
		return 0;
	}
	*/
	return 1;
}

int WndTexture::OnResized()
{
	int bar = GetSystemMetrics(SM_CXVSCROLL);
	int width = max(1, (int)clientRect.right - bar);
	texv->extraWidth = bar;
	texv->Resize(width, clientRect.bottom);
	if (w_hwndScroll)	// stops above the filter bar
		MoveWindow(w_hwndScroll, width, 0, bar, max(0, (int)clientRect.bottom - TEXBAR_HEIGHT), TRUE);
	for (int i = 0; i < TEXBTN_COUNT; i++)
		if (w_hwndButtons[i])
			MoveWindow(w_hwndButtons[i], MARGIN_X + i * TEXBTN_STEP, clientRect.bottom - TEXBAR_HEIGHT + 4,
				TEXBTN_WIDTH, TEXBAR_HEIGHT - 8, TRUE);
	if (w_hwndSearch)
		MoveWindow(w_hwndSearch, TEXSEARCH_X, clientRect.bottom - TEXBAR_HEIGHT + 4,
			max(40, (int)clientRect.right - TEXSEARCH_X - MARGIN_X), TEXBAR_HEIGHT - 8, TRUE);
	return 0;
}

void WndTexture::Render()
{
	tbr->Draw();
	UpdateScrollbar();
}

/*
==============
WndTexture::MouseDown
==============
*/
void WndTexture::MouseDown(const int x, const int y, const int btndown, const int buttons)
{
	Sys_GetCursorPos(&cursorX, &cursorY);	// necessary for scrolling
	
	// Context Menu
	if (buttons == MK_RBUTTON)
	{
		rMoved = false;
		mDownX = x;
		mDownY = y;
	}

	if (btndown == MK_LBUTTON && y < clientRect.bottom - TEXBAR_HEIGHT)
		texv->FoldTextureGroup(x, y);
}

/*
==============
WndTexture::MouseMoved
==============
*/
void WndTexture::MouseMoved(const int x, const int y, const int buttons)
{
	int cx, cy;
	float scale;
	texv->Arrange();

	// sikk--->	Mouse Zoom Texture Window
	// rbutton+control = zoom texture view
	if (buttons == (MK_CONTROL | MK_RBUTTON))
	{
		SetCursor(NULL); // sikk - Remove Cursor
		Sys_GetCursorPos(&cx, &cy);
		if (cy != cursorY)
		{
			if (cy > cursorY)
				scale = powf(1.01f, fabs(cy - cursorY));
			else
				scale = powf(0.99f, fabs(cy - cursorY));

			texv->Scale(scale);
			Sys_SetCursorPos(cursorX, cursorY);

			WndMain_UpdateWindows(W_TEXTURE);
		}
		return;
	}
	// <---sikk

	// rbutton = drag texture origin
	if (buttons == MK_RBUTTON)
	{
		// Context Menu
		if (!rMoved && (abs(mDownX - x) > 1 || abs(mDownY - y) > 1))
			rMoved = true;

		if (rMoved) SetCursor(NULL);

		Sys_GetCursorPos(&cx, &cy);
		if ((cy != cursorY) && rMoved)
		{
			texv->Scroll(cy - cursorY, (buttons & MK_SHIFT) > 0);
			Sys_SetCursorPos(cursorX, cursorY);

			WndMain_UpdateWindows(W_TEXTURE);
		}
	}
	else
		MouseOver(x, y);
}

/*
============
WndTexture::MouseOver
============
*/
void WndTexture::MouseOver(const int x, const int y)
{
	char		texstring[256];
	Texture*	tex;

	tex = texv->TexAtCursorPos(x, y);
	if (tex)
	{
		sprintf(texstring, "%s (%dx%d)", tex->name.c_str(), tex->width, tex->height);
		WndMain_Status(texstring, 0);
		return;
	}
	sprintf(texstring, "");
	WndMain_Status(texstring, 0);
}

void WndTexture::OnShow()
{
	UpdateTitle();
}

void WndTexture::MouseUp(const int x, const int y, const int btnup, const int buttons)
{
	// Context Menu
	if (btnup == MK_RBUTTON && !buttons && !rMoved)
		DoPopupMenu(x, y);
}

