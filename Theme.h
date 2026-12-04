//==============================
//	Theme.h
//	dark theme: every UI color lives here
//==============================
#ifndef __THEME_H__
#define __THEME_H__

#include <commctrl.h>
#include <uxtheme.h>

namespace Theme
{
	const COLORREF Panel	= RGB(57, 58, 59);
	const COLORREF Field	= RGB(31, 32, 33);
	const COLORREF Console	= RGB(27, 27, 27);
	const COLORREF Button	= RGB(74, 76, 78);
	const COLORREF Hot		= RGB(88, 90, 92);
	const COLORREF Edge		= RGB(40, 41, 42);
	const COLORREF Text		= RGB(214, 214, 214);
	const COLORREF Accent	= RGB(255, 141, 10);

	// Source Sans Pro is built into the exe (see win_qe3.rc)
	inline void LoadFonts(HINSTANCE inst)
	{
		for (int id = 5001; id <= 5002; id++)
		{
			HRSRC res = FindResourceA(inst, MAKEINTRESOURCEA(id), (LPCSTR)RT_RCDATA);
			if (!res) continue;
			DWORD count;
			AddFontMemResourceEx(LockResource(LoadResource(inst, res)), SizeofResource(inst, res), NULL, &count);
		}
	}

	inline HFONT UIFont()
	{
		static HFONT font = CreateFontA(-15, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
			OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, "Source Sans Pro");
		return font;
	}

	// one cached brush per color
	inline HBRUSH Brush(COLORREF c)
	{
		static COLORREF colors[16];
		static HBRUSH brushes[16];
		int i = 0;
		for (; i < 15 && brushes[i]; i++)
			if (colors[i] == c)
				return brushes[i];
		colors[i] = c;
		return brushes[i] = CreateSolidBrush(c);
	}

	inline void Fill(HDC dc, const RECT &r, COLORREF c) { FillRect(dc, &r, Brush(c)); }
	inline void Frame(HDC dc, const RECT &r, COLORREF c) { FrameRect(dc, &r, Brush(c)); }

	// dark popup and context menus. uses unnamed uxtheme exports (Windows 10 1903+)
	inline void DarkMenus()
	{
		HMODULE ux = LoadLibraryA("uxtheme.dll");
		if (!ux) return;
		typedef int (WINAPI *setMode_t)(int);
		typedef void (WINAPI *flush_t)();
		setMode_t setMode = (setMode_t)GetProcAddress(ux, MAKEINTRESOURCEA(135));
		flush_t flush = (flush_t)GetProcAddress(ux, MAKEINTRESOURCEA(136));
		if (setMode) setMode(2);	// force dark
		if (flush) flush();
	}

	//	menu bar: undocumented messages Windows sends to let a window draw it
	enum { UahDrawMenu = 0x0091, UahDrawMenuItem = 0x0092 };
	struct uahMenu_t { HMENU hmenu; HDC hdc; DWORD flags; };
	struct uahItem_t { DRAWITEMSTRUCT dis; uahMenu_t um; int position; };

	inline void DrawMenuBar(HWND wnd, const uahMenu_t *um)
	{
		MENUBARINFO mbi = { sizeof(mbi) };
		RECT wr;
		if (!GetMenuBarInfo(wnd, OBJID_MENU, 0, &mbi)) return;
		GetWindowRect(wnd, &wr);
		OffsetRect(&mbi.rcBar, -wr.left, -wr.top);
		Fill(um->hdc, mbi.rcBar, Panel);
	}

	inline void DrawMenuItem(uahItem_t *item)
	{
		char text[128] = "";
		GetMenuStringA(item->um.hmenu, item->position, text, sizeof(text), MF_BYPOSITION);
		bool hot = (item->dis.itemState & (ODS_HOTLIGHT | ODS_SELECTED)) != 0;
		Fill(item->um.hdc, item->dis.rcItem, hot ? Hot : Panel);
		SetBkMode(item->um.hdc, TRANSPARENT);
		SetTextColor(item->um.hdc, Text);
		DWORD fmt = DT_CENTER | DT_VCENTER | DT_SINGLELINE;
		if (item->dis.itemState & ODS_NOACCEL)
			fmt |= DT_HIDEPREFIX;
		DrawTextA(item->um.hdc, text, -1, &item->dis.rcItem, fmt);
	}

	// Windows leaves a light line under the menu bar
	inline void HideMenuLine(HWND wnd)
	{
		RECT cr, wr;
		GetClientRect(wnd, &cr);
		MapWindowPoints(wnd, NULL, (POINT*)&cr, 2);
		GetWindowRect(wnd, &wr);
		OffsetRect(&cr, -wr.left, -wr.top);
		RECT line = { cr.left, cr.top - 1, cr.right, cr.top };
		HDC dc = GetWindowDC(wnd);
		Fill(dc, line, Panel);
		ReleaseDC(wnd, dc);
	}

	// the toolbar bitmap is classic 16-color art made for light gray; remap it
	inline HIMAGELIST ToolbarIcons(HINSTANCE inst, int resource)
	{
		COLORMAP map[] = {
			{ RGB(192, 192, 192), Panel },
			{ RGB(0, 0, 0), RGB(225, 225, 225) },
			{ RGB(128, 128, 128), RGB(140, 140, 140) },
			{ RGB(255, 255, 255), RGB(100, 102, 104) },
			{ RGB(128, 0, 0), Accent },
			{ RGB(0, 0, 128), RGB(110, 170, 255) },
			{ RGB(0, 0, 255), RGB(130, 190, 255) },
		};
		HBITMAP bmp = CreateMappedBitmap(inst, resource, 0, map, sizeof(map) / sizeof(map[0]));
		BITMAP info;
		GetObject(bmp, sizeof(info), &info);
		HIMAGELIST list = ImageList_Create(16, 16, ILC_COLOR24 | ILC_MASK, info.bmWidth / 16, 0);
		ImageList_AddMasked(list, bmp, Panel);
		DeleteObject(bmp);
		return list;
	}

	// parent of the toolbars
	inline LRESULT CALLBACK RebarProc(HWND wnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR, DWORD_PTR)
	{
		if (msg == WM_ERASEBKGND)
		{
			RECT r;
			GetClientRect(wnd, &r);
			Fill((HDC)wParam, r, Panel);
			return 1;
		}
		if (msg == WM_NOTIFY && ((NMHDR*)lParam)->code == NM_CUSTOMDRAW)
		{
			NMTBCUSTOMDRAW *cd = (NMTBCUSTOMDRAW*)lParam;
			if (cd->nmcd.dwDrawStage == CDDS_PREPAINT)
				return CDRF_NOTIFYITEMDRAW;
			if (cd->nmcd.dwDrawStage == CDDS_ITEMPREPAINT)
			{
				bool checked = (cd->nmcd.uItemState & CDIS_CHECKED) != 0;
				bool hot = (cd->nmcd.uItemState & (CDIS_HOT | CDIS_SELECTED)) != 0;
				Fill(cd->nmcd.hdc, cd->nmcd.rc, hot ? Hot : Panel);
				if (checked)
					Frame(cd->nmcd.hdc, cd->nmcd.rc, Accent);
				return TBCDRF_NOEDGES | TBCDRF_NOOFFSET | TBCDRF_NOBACKGROUND | TBCDRF_NOMARK;
			}
		}
		return DefSubclassProc(wnd, msg, wParam, lParam);
	}

	inline LRESULT CALLBACK StatusProc(HWND wnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR, DWORD_PTR)
	{
		if (msg == WM_ERASEBKGND)
			return 1;
		if (msg == WM_PAINT)
		{
			PAINTSTRUCT ps;
			RECT r;
			HDC dc = BeginPaint(wnd, &ps);
			GetClientRect(wnd, &r);
			Fill(dc, r, Panel);
			HGDIOBJ old = SelectObject(dc, (HFONT)SendMessage(wnd, WM_GETFONT, 0, 0));
			SetBkMode(dc, TRANSPARENT);
			SetTextColor(dc, Text);
			int parts = (int)SendMessage(wnd, SB_GETPARTS, 0, 0);
			for (int i = 0; i < parts; i++)
			{
				char text[512] = "";
				if (LOWORD(SendMessage(wnd, SB_GETTEXTLENGTHA, i, 0)) < sizeof(text))
					SendMessage(wnd, SB_GETTEXTA, i, (LPARAM)text);
				SendMessage(wnd, SB_GETRECT, i, (LPARAM)&r);
				if (i)
				{
					RECT line = { r.left - 2, r.top + 2, r.left - 1, r.bottom - 2 };
					Fill(dc, line, Hot);
				}
				r.left += 4;
				DrawTextA(dc, text, -1, &r, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
			}
			SelectObject(dc, old);
			EndPaint(wnd, &ps);
			return 0;
		}
		return DefSubclassProc(wnd, msg, wParam, lParam);
	}

	// a "key<tab>value" listbox row drawn as a two column table
	inline void DrawKeyValueRow(DRAWITEMSTRUCT *dis)
	{
		RECT r = dis->rcItem;
		bool selected = (dis->itemState & ODS_SELECTED) != 0;
		Fill(dis->hDC, r, selected ? Button : Field);
		if ((int)dis->itemID < 0)
			return;

		char text[4096] = "";
		if (SendMessage(dis->hwndItem, LB_GETTEXTLEN, dis->itemID, 0) < (LRESULT)sizeof(text))
			SendMessageA(dis->hwndItem, LB_GETTEXT, dis->itemID, (LPARAM)text);
		char *value = strchr(text, '\t');
		if (value)
			*value++ = 0;

		int split = r.left + (r.right - r.left) * 2 / 5;
		RECT under = { r.left, r.bottom - 1, r.right, r.bottom };
		RECT column = { split, r.top, split + 1, r.bottom };
		Fill(dis->hDC, under, Panel);
		Fill(dis->hDC, column, Panel);
		if (selected)
		{
			RECT mark = { r.left, r.top, r.left + 3, r.bottom };
			Fill(dis->hDC, mark, Accent);
		}

		SetBkMode(dis->hDC, TRANSPARENT);
		// rows without item data are keys that aren't set: grey italics
		static HFONT italic = NULL;
		if (!italic)
		{
			LOGFONTA lf;
			GetObjectA(UIFont(), sizeof(lf), &lf);
			lf.lfItalic = TRUE;
			italic = CreateFontIndirectA(&lf);
		}
		bool unset = !dis->itemData;
		HGDIOBJ oldFont = unset ? SelectObject(dis->hDC, italic) : NULL;
		SetTextColor(dis->hDC, unset ? RGB(130, 130, 130) : Text);
		const DWORD fmt = DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS;
		RECT left = { r.left + 8, r.top, split - 4, r.bottom };
		RECT right = { split + 8, r.top, r.right - 4, r.bottom };
		DrawTextA(dis->hDC, text, -1, &left, fmt);
		if (value)
			DrawTextA(dis->hDC, value, -1, &right, fmt);
		if (oldFont)
			SelectObject(dis->hDC, oldFont);
	}

	//	dialogs
	inline BOOL CALLBACK DarkChild(HWND child, LPARAM)
	{
		char cls[32];
		GetClassNameA(child, cls, sizeof(cls));
		LONG style = GetWindowLong(child, GWL_STYLE);
		if (!_stricmp(cls, "Button"))
		{
			SetWindowTheme(child, L"", L"");	// classic buttons accept our colors
			LONG type = style & BS_TYPEMASK;
			if (type == BS_PUSHBUTTON || type == BS_DEFPUSHBUTTON)
				SetWindowLong(child, GWL_STYLE, (style & ~BS_TYPEMASK) | BS_OWNERDRAW);
		}
		else
		{
			SetWindowTheme(child, L"DarkMode_Explorer", NULL);	// dark scrollbars
			if (!_stricmp(cls, "Static"))
				return TRUE;	// labels get no border
			SetWindowLong(child, GWL_EXSTYLE, GetWindowLong(child, GWL_EXSTYLE) & ~WS_EX_CLIENTEDGE);
			SetWindowLong(child, GWL_STYLE, style | WS_BORDER);
			SetWindowPos(child, 0, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
		}
		return TRUE;
	}

	inline void DarkDialog(HWND dlg) { EnumChildWindows(dlg, DarkChild, 0); }

	// call from a dialog proc; true if the message was handled and result should be returned
	inline bool DialogMessage(HWND dlg, UINT msg, WPARAM wParam, LPARAM lParam, INT_PTR &result)
	{
		HDC dc = (HDC)wParam;
		switch (msg)
		{
		case WM_ERASEBKGND:
		{
			RECT r;
			GetClientRect(dlg, &r);
			Fill(dc, r, Panel);
			result = TRUE;
			return true;
		}
		case WM_CTLCOLORDLG:
		case WM_CTLCOLORBTN:
		case WM_CTLCOLORSTATIC:
		case WM_CTLCOLOREDIT:
		case WM_CTLCOLORLISTBOX:
		{
			char cls[32] = "";
			GetClassNameA((HWND)lParam, cls, sizeof(cls));
			bool field = !_stricmp(cls, "Edit") || !_stricmp(cls, "ListBox");
			SetTextColor(dc, Text);
			SetBkColor(dc, field ? Field : Panel);
			result = (INT_PTR)Brush(field ? Field : Panel);
			return true;
		}
		case WM_DRAWITEM:
		{
			DRAWITEMSTRUCT *dis = (DRAWITEMSTRUCT*)lParam;
			if (dis->CtlType == ODT_LISTBOX)
			{
				DrawKeyValueRow(dis);
				result = TRUE;
				return true;
			}
			if (dis->CtlType != ODT_BUTTON)
				return false;
			char text[64] = "";
			GetWindowTextA(dis->hwndItem, text, sizeof(text));
			Fill(dis->hDC, dis->rcItem, (dis->itemState & ODS_SELECTED) ? Hot : Button);
			Frame(dis->hDC, dis->rcItem, (dis->itemState & ODS_FOCUS) ? Accent : Edge);
			SetBkMode(dis->hDC, TRANSPARENT);
			SetTextColor(dis->hDC, Text);
			DrawTextA(dis->hDC, text, -1, &dis->rcItem, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
			result = TRUE;
			return true;
		}
		}
		return false;
	}
}

#endif
