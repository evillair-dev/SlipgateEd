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

HWND g_hwndTexture;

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
	}
	GetClientRect(wHwnd, &clientRect);
	OnResized();
}

void WndTexture::RefreshButtons()
{
	for (HWND button : w_hwndButtons)
		InvalidateRect(button, NULL, FALSE);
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

	retval = TrackPopupMenu(hMenu, TPM_LEFTALIGN | TPM_NONOTIFY | TPM_RETURNCMD | TPM_RIGHTBUTTON, point.x, point.y, 0, wHwnd, NULL);

	switch (retval)
	{
	case ID_TEXTURES_RELOADWAD:
		Textures::MenuReloadGroup(tg);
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
	texv->Resize(clientRect.right, clientRect.bottom);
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

