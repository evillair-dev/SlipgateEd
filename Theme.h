//==============================
//	Theme.h
//	dark theme: every UI color lives here
//==============================
#ifndef __THEME_H__
#define __THEME_H__

#include <commctrl.h>
#include <uxtheme.h>
#include "Window.h"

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

	inline int uiFontSize = 15;	// pixel height, set from the config at startup

	inline HFONT UIFont()
	{
		static HFONT font = CreateFontA(-uiFontSize, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
			OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, "Source Sans Pro");
		return font;
	}

	// one cached brush per color
	inline HBRUSH Brush(COLORREF c)
	{	// the first 16 colours stay for good; colours beyond them (a colour picker dragging) go through a ring of 64
		static COLORREF colors[80];
		static HBRUSH brushes[80];
		static int ring = 0;
		int i = 0;
		for (; i < 80 && brushes[i]; i++)
			if (colors[i] == c)
				return brushes[i];
		if (i >= 80)
		{
			i = 16 + ring;
			ring = (ring + 1) % 64;
			DeleteObject(brushes[i]);
		}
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
	inline HIMAGELIST ToolbarIcons(HINSTANCE inst, int resource, int size, int newArt, bool dimmed = false)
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
		int count = info.bmWidth / 16;
		if (size != 16)
		{
			// nearest-neighbour keeps the pixel art crisp and the mask color exact
			HDC screen = GetDC(NULL);
			HDC from = CreateCompatibleDC(screen), to = CreateCompatibleDC(screen);
			HBITMAP big = CreateCompatibleBitmap(screen, count * size, size);
			HGDIOBJ oldFrom = SelectObject(from, bmp), oldTo = SelectObject(to, big);
			SetStretchBltMode(to, COLORONCOLOR);
			StretchBlt(to, 0, 0, count * size, size, from, 0, 0, count * 16, 16, SRCCOPY);
			SelectObject(from, oldFrom);
			SelectObject(to, oldTo);
			DeleteDC(from);
			DeleteDC(to);
			ReleaseDC(NULL, screen);
			DeleteObject(bmp);
			bmp = big;
		}
		{
			// no blue in the old pixel icons (the new art is drawn after this, in colour): blue-leaning pixels become a grey of the same lightness
			HDC dc = CreateCompatibleDC(NULL);
			HGDIOBJ old = SelectObject(dc, bmp);
			for (int y = 0; y < size; y++)
				for (int x = 0; x < count * size; x++)
				{
					COLORREF c = GetPixel(dc, x, y);
					int r = GetRValue(c), g = GetGValue(c), b = GetBValue(c);
					if (c == Panel || b <= r + 10 || b < g)
						continue;
					int grey = (r * 30 + g * 59 + b * 11) / 100;
					grey = min(255, (grey + max(r, max(g, b))) / 2);	// keep light blues light
					SetPixel(dc, x, y, RGB(grey, grey, grey));
				}
			SelectObject(dc, old);
			DeleteDC(dc);
		}
		// new full-colour art (48px cells), drawn over the old icons it replaces. same slot order as the
		// old strip; a cell starting with magenta isn't drawn yet
		const int ARTCELL = 48;
		HBITMAP art = size >= 24 ? (HBITMAP)LoadImage(inst, MAKEINTRESOURCE(newArt), IMAGE_BITMAP, 0, 0, LR_CREATEDIBSECTION) : NULL;
		if (art)
		{
			HDC screen = GetDC(NULL);
			HDC from = CreateCompatibleDC(screen), to = CreateCompatibleDC(screen);
			HGDIOBJ oldFrom = SelectObject(from, art), oldTo = SelectObject(to, bmp);
			SetStretchBltMode(to, size == ARTCELL ? COLORONCOLOR : HALFTONE);	// smooth downscale of the 48px art
			SetBrushOrgEx(to, 0, 0, NULL);
			for (int i = 0; i < count; i++)
				if (GetPixel(from, i * ARTCELL, 0) != RGB(255, 0, 255))
					StretchBlt(to, i * size, 0, size, size, from, i * ARTCELL, 0, ARTCELL, ARTCELL, SRCCOPY);
			SelectObject(from, oldFrom);
			SelectObject(to, oldTo);
			DeleteDC(from);
			DeleteDC(to);
			ReleaseDC(NULL, screen);
			DeleteObject(art);
		}
		if (dimmed)
		{
			// greyed-out buttons: fade the art toward the toolbar color. the system's
			// own disabled effect embosses it and makes a mess
			HDC dc = CreateCompatibleDC(NULL);
			HGDIOBJ old = SelectObject(dc, bmp);
			for (int y = 0; y < size; y++)
				for (int x = 0; x < count * size; x++)
				{
					COLORREF c = GetPixel(dc, x, y);
					if (c == Panel)
						continue;
					int grey = (GetRValue(c) * 30 + GetGValue(c) * 59 + GetBValue(c) * 11) / 100;
					SetPixel(dc, x, y, RGB(
						(grey * 40 + GetRValue(Panel) * 60) / 100,
						(grey * 40 + GetGValue(Panel) * 60) / 100,
						(grey * 40 + GetBValue(Panel) * 60) / 100));
				}
			SelectObject(dc, old);
			DeleteDC(dc);
		}
		HIMAGELIST list = ImageList_Create(size, size, ILC_COLOR24 | ILC_MASK, count, 0);
		ImageList_AddMasked(list, bmp, Panel);
		DeleteObject(bmp);
		return list;
	}

	// one more 48px icon from its own bitmap, added at the end of a toolbar image list
	// (so new buttons don't need the shared strips widened). the background must be Panel
	inline int AddToolbarIcon(HIMAGELIST list, HINSTANCE inst, int resource, int size, bool dimmed = false)
	{
		HBITMAP art = (HBITMAP)LoadImage(inst, MAKEINTRESOURCE(resource), IMAGE_BITMAP, 0, 0, LR_CREATEDIBSECTION);
		if (!art)
			return -1;
		BITMAP info;
		GetObject(art, sizeof(info), &info);
		HDC screen = GetDC(NULL);
		HDC from = CreateCompatibleDC(screen), to = CreateCompatibleDC(screen);
		HBITMAP bmp = CreateCompatibleBitmap(screen, size, size);
		HGDIOBJ oldFrom = SelectObject(from, art), oldTo = SelectObject(to, bmp);
		SetStretchBltMode(to, size == info.bmWidth ? COLORONCOLOR : HALFTONE);
		SetBrushOrgEx(to, 0, 0, NULL);
		StretchBlt(to, 0, 0, size, size, from, 0, 0, info.bmWidth, info.bmHeight, SRCCOPY);
		if (dimmed)	// same fade as ToolbarIcons
			for (int y = 0; y < size; y++)
				for (int x = 0; x < size; x++)
				{
					COLORREF c = GetPixel(to, x, y);
					if (c == Panel)
						continue;
					int grey = (GetRValue(c) * 30 + GetGValue(c) * 59 + GetBValue(c) * 11) / 100;
					SetPixel(to, x, y, RGB(
						(grey * 40 + GetRValue(Panel) * 60) / 100,
						(grey * 40 + GetGValue(Panel) * 60) / 100,
						(grey * 40 + GetBValue(Panel) * 60) / 100));
				}
		SelectObject(from, oldFrom);
		SelectObject(to, oldTo);
		DeleteDC(from);
		DeleteDC(to);
		ReleaseDC(NULL, screen);
		DeleteObject(art);
		int index = ImageList_AddMasked(list, bmp, Panel);
		DeleteObject(bmp);
		return index;
	}

	inline bool rebarGrippers = false;	// toolbars unlocked: show a grip on each band, drag it to reorder
	inline int rebarDragFrom = -1, rebarDragTo = -1;
	inline bool rebarDropAfter = false;	// drop after the target band rather than before it
	inline void (*rebarLog)(const char *) = nullptr;	// drag diagnostics to the console
	inline void (*rebarMoved)() = nullptr;	// called after a band was moved
	inline void (*rebarContext)(POINT) = nullptr;	// right click on an empty part of the toolbars (screen point)

	// two columns of light dots per band (the system's grip is nearly invisible on a dark bar),
	// and while dragging a bar where the band would land
	inline void DrawRebarGrips(HWND wnd, HDC dc)
	{
		int count = (int)SendMessage(wnd, RB_GETBANDCOUNT, 0, 0);
		for (int i = 0; i < count; i++)
		{
			REBARBANDINFO band = {};
			band.cbSize = REBARBANDINFO_V3_SIZE;
			band.fMask = RBBIM_STYLE;
			RECT r;
			if (!SendMessage(wnd, RB_GETBANDINFO, (WPARAM)i, (LPARAM)&band) || (band.fStyle & RBBS_HIDDEN) ||
				!SendMessage(wnd, RB_GETRECT, (WPARAM)i, (LPARAM)&r))
				continue;
			// where each band starts and ends; the one being carried stands out
			Frame(dc, r, i == rebarDragFrom ? Accent : RGB(100, 102, 104));
			for (int y = r.top + 4; y + 2 <= r.bottom - 4; y += 4)
				for (int c = 0; c < 2; c++)
				{
					RECT dot = { r.left + 3 + c * 3, y, r.left + 5 + c * 3, y + 2 };
					Fill(dc, dot, RGB(160, 160, 160));
				}
			if (rebarDragFrom >= 0 && rebarDragTo == i && i != rebarDragFrom)
			{
				RECT bar = rebarDropAfter ? RECT{ r.right - 4, r.top, r.right, r.bottom } : RECT{ r.left, r.top, r.left + 4, r.bottom };
				Fill(dc, bar, Accent);
			}
		}
	}

	// parent of the toolbars
	inline LRESULT CALLBACK RebarProc(HWND wnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR, DWORD_PTR)
	{
		if ((msg == WM_CONTEXTMENU || msg == WM_RBUTTONUP) && rebarContext)
		{
			POINT pt = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
			if (msg == WM_RBUTTONUP)
				ClientToScreen(wnd, &pt);
			else if (pt.x == -1 && pt.y == -1)
				GetCursorPos(&pt);
			rebarContext(pt);
			return 0;
		}
		if (rebarGrippers)
		{
			// our own drag: grab a band by its grip, drop it over another band to put it there
			auto bandAt = [&](LPARAM lp, bool nearest = false) {
				POINT pt = { (short)LOWORD(lp), (short)HIWORD(lp) };
				int n = (int)SendMessage(wnd, RB_GETBANDCOUNT, 0, 0);
				for (int i = 0; i < n; i++)
				{
					RECT r;
					if (SendMessage(wnd, RB_GETRECT, (WPARAM)i, (LPARAM)&r) && PtInRect(&r, pt))
						return i;
				}
				if (!nearest)
					return -1;
				// beside a band (the gap after a short row, empty space): the nearest band on that row, else the nearest row
				int best = -1, bestDist = 1 << 30;
				for (int i = 0; i < n; i++)
				{
					RECT r;
					if (!SendMessage(wnd, RB_GETRECT, (WPARAM)i, (LPARAM)&r))
						continue;
					const int dy = pt.y < r.top ? r.top - pt.y : (pt.y > r.bottom ? pt.y - r.bottom : 0);
					const int dx = pt.x < r.left ? r.left - pt.x : (pt.x > r.right ? pt.x - r.right : 0);
					if (dy * 1000 + dx < bestDist)
					{
						bestDist = dy * 1000 + dx;
						best = i;
					}
				}
				return best;
			};
			if (msg == WM_SETCURSOR && LOWORD(lParam) == HTCLIENT)
			{	// a hand over the bands, closed-up while one is being carried
				SetCursor(LoadCursor(NULL, rebarDragFrom >= 0 ? IDC_SIZEALL : IDC_HAND));
				return TRUE;
			}
			if (msg == WM_LBUTTONDOWN)
			{
				int at = bandAt(lParam);
				if (rebarLog && at < 0)
					rebarLog("Toolbar drag: the click found no band\n");
				if (at >= 0)
				{
					rebarDragFrom = rebarDragTo = at;
					SetCapture(wnd);
					SetCursor(LoadCursor(NULL, IDC_SIZEALL));
					return 0;
				}
			}
			if (msg == WM_MOUSEMOVE && rebarDragFrom >= 0)
			{
				// nothing moves until the button is let go: the bar shows the drop spot, before or
				// after the band under the mouse, whichever half it is over
				if (!(wParam & MK_LBUTTON))
				{	// the button was let go where we didn't see it: never stay stuck mid-drag
					rebarDragFrom = rebarDragTo = -1;
					ReleaseCapture();
					RedrawWindow(wnd, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME);
					return 0;
				}
				int at = bandAt(lParam, true);
				if (at >= 0)
				{
					RECT theirs;
					SendMessage(wnd, RB_GETRECT, (WPARAM)at, (LPARAM)&theirs);
					bool after = (short)LOWORD(lParam) > (theirs.left + theirs.right) / 2;
					if (at != rebarDragTo || after != rebarDropAfter)
					{
						rebarDragTo = at;
						rebarDropAfter = after;
						RedrawWindow(wnd, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME);
					}
				}
				SetCursor(LoadCursor(NULL, IDC_SIZEALL));
				return 0;
			}
			if (msg == WM_LBUTTONUP && rebarDragFrom >= 0)
			{
				int from = rebarDragFrom, to = rebarDragTo;
				rebarDragFrom = rebarDragTo = -1;
				ReleaseCapture();
				if (to >= 0 && to != from)
				{
					// the index it ends up at once the band has been taken out of its old place
					int dest = rebarDropAfter ? (to > from ? to : to + 1) : (to > from ? to - 1 : to);
					if (dest != from)
					{
						const LRESULT ok = SendMessage(wnd, RB_MOVEBAND, (WPARAM)from, (LPARAM)dest);
						if (rebarLog)
						{
							char msg[96];
							snprintf(msg, sizeof(msg), "Toolbar drag: band %d -> %d (target %d, %s): %s\n", from, dest, to, rebarDropAfter ? "after" : "before", ok ? "moved" : "refused");
							rebarLog(msg);
						}
					}
				}
				if (rebarMoved)
					rebarMoved();
				RedrawWindow(wnd, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
				return 0;
			}
			if (msg == WM_CAPTURECHANGED)
				rebarDragFrom = rebarDragTo = -1;
			if (msg == WM_PAINT)
			{
				LRESULT result = DefSubclassProc(wnd, msg, wParam, lParam);
				HDC dc = GetDC(wnd);
				DrawRebarGrips(wnd, dc);
				ReleaseDC(wnd, dc);
				return result;
			}
		}
		if (msg == WM_ERASEBKGND)
		{
			RECT r;
			GetClientRect(wnd, &r);
			Fill((HDC)wParam, r, Panel);
			if (rebarGrippers)
				DrawRebarGrips(wnd, (HDC)wParam);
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
				// a pressed button sits a shade darker than the toolbar
				Fill(cd->nmcd.hdc, cd->nmcd.rc, hot ? Hot : Panel);
				if (checked)
				{	// the toolbar would lay its light checked-button dither under the icon
					// (it ignores NOBACKGROUND without the newer common controls), so a
					// pressed button is drawn here whole: background, icon, orange underline
					HWND tb = cd->nmcd.hdr.hwndFrom;
					TBBUTTONINFOA info = {};
					info.cbSize = sizeof(info);
					info.dwMask = TBIF_IMAGE;
					HIMAGELIST list = (HIMAGELIST)SendMessage(tb, (cd->nmcd.uItemState & CDIS_DISABLED) ? TB_GETDISABLEDIMAGELIST : TB_GETIMAGELIST, 0, 0);
					if (list && SendMessage(tb, TB_GETBUTTONINFOA, (WPARAM)cd->nmcd.dwItemSpec, (LPARAM)&info) >= 0 && info.iImage >= 0)
					{
						int w = 0, h = 0;
						ImageList_GetIconSize(list, &w, &h);
						const RECT &r = cd->nmcd.rc;
						ImageList_Draw(list, info.iImage, cd->nmcd.hdc, (r.left + r.right - w) / 2, (r.top + r.bottom - h) / 2, ILD_TRANSPARENT);
						RECT ul = { r.left + 2, r.bottom - 2, r.right - 2, r.bottom };
						Fill(cd->nmcd.hdc, ul, Accent);	// ON = a 2px orange underline, like the Textures strip toggles
						return CDRF_SKIPDEFAULT;
					}
				{
					RECT ul = { cd->nmcd.rc.left + 2, cd->nmcd.rc.bottom - 2, cd->nmcd.rc.right - 2, cd->nmcd.rc.bottom };
					Fill(cd->nmcd.hdc, ul, Accent);
				}
				}
				return TBCDRF_NOEDGES | TBCDRF_NOOFFSET | TBCDRF_NOBACKGROUND | TBCDRF_NOMARK;
			}
		}
		return DefSubclassProc(wnd, msg, wParam, lParam);
	}

	// a dark 1px frame (WS_BORDER's own is light), like the one round the docked views
	inline LRESULT CALLBACK DarkBorderProc(HWND wnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR, DWORD_PTR)
	{
		if (msg == WM_NCPAINT)
		{
			HDC dc = GetWindowDC(wnd);
			RECT w;
			GetWindowRect(wnd, &w);
			OffsetRect(&w, -w.left, -w.top);
			Frame(dc, w, Edge);
			ReleaseDC(wnd, dc);
			return 0;
		}
		return DefSubclassProc(wnd, msg, wParam, lParam);
	}
	inline void DarkBorder(HWND wnd) { SetWindowSubclass(wnd, DarkBorderProc, 0xDB0, 0); }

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
			RECT top = { r.left, r.top, r.right, r.top + 2 };	// the panels above end here, edge to edge
			Fill(dc, top, Edge);
			RECT lit = { r.left, r.top + 2, r.right, r.top + 3 };	// a soft highlight along the top and bottom
			Fill(dc, lit, Button);
			lit = { r.left, r.bottom - 1, r.right, r.bottom };
			Fill(dc, lit, Button);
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

	// keys holding a color: _color, and others ending in _color (like _sunlight_color)
	inline bool IsColorKey(const char *key)
	{
		size_t n = strlen(key);
		return !_stricmp(key, "_color") || !_stricmp(key, "color") || (n > 6 && !_stricmp(key + n - 6, "_color"));
	}

	// the clickable color square at the right end of a key/value row
	inline RECT KeyValueSwatch(const RECT &row)
	{
		int s = 14, cy = (row.top + row.bottom) / 2;
		RECT r = { row.right - 6 - s, cy - s / 2, row.right - 6, cy - s / 2 + s };
		return r;
	}

	// a small down chevron centred on x, y (the dropdown arrow)
	inline void Chevron(HDC dc, int x, int y, COLORREF ink, int half = 4, int weight = 1)
	{
		HPEN pen = CreatePen(PS_SOLID, weight, ink);
		HGDIOBJ old = SelectObject(dc, pen);
		MoveToEx(dc, x - half, y - half / 2, NULL);
		LineTo(dc, x, y + half / 2 + 1);
		LineTo(dc, x + half + 1, y - half / 2 - 1);
		SelectObject(dc, old);
		DeleteObject(pen);
	}

	// set by the entity editor: true for keys that have choices to pick from
	inline bool (*KeyHasChoices)(const char *key) = nullptr;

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
		bool choices = KeyHasChoices && KeyHasChoices(text);
		if (choices)
			right.right -= 18;	// room for the dropdown arrow
		if (IsColorKey(text))
		{	// a swatch of the color, or an empty square when it isn't set
			RECT sw = KeyValueSwatch(r);
			right.right = sw.left - 6;
			float c[3];
			if (value && sscanf(value, "%f %f %f", &c[0], &c[1], &c[2]) == 3)
			{
				float mx = c[0] > c[1] ? c[0] : c[1];
				if (c[2] > mx) mx = c[2];
				float scale = mx > 1 ? 1.0f / 255 : 1.0f;	// 0-255 values work too
				int rgb[3];
				for (int i = 0; i < 3; i++)
				{
					float f = c[i] * scale;
					rgb[i] = (int)((f < 0 ? 0 : f > 1 ? 1 : f) * 255 + 0.5f);
				}
				Fill(dis->hDC, sw, RGB(rgb[0], rgb[1], rgb[2]));
				Frame(dis->hDC, sw, Edge);
			}
			else
				Frame(dis->hDC, sw, RGB(130, 130, 130));
		}
		DrawTextA(dis->hDC, text, -1, &left, fmt);
		if (value)
			DrawTextA(dis->hDC, value, -1, &right, fmt);
		if (oldFont)
			SelectObject(dis->hDC, oldFont);
		if (choices)
			Chevron(dis->hDC, r.right - 12, (r.top + r.bottom) / 2, selected ? RGB(190, 190, 190) : RGB(125, 125, 125), 3);
	}

	//	checkboxes, group boxes and dropdowns have no dark style without a manifest,
	//	so paint over them
	inline void PaintCheckBox(HWND wnd, HDC dc)
	{
		RECT r;
		char text[128] = "";
		GetClientRect(wnd, &r);
		GetWindowTextA(wnd, text, sizeof(text));
		LRESULT state = SendMessageA(wnd, BM_GETCHECK, 0, 0);
		LRESULT push = SendMessageA(wnd, BM_GETSTATE, 0, 0);
		bool enabled = IsWindowEnabled(wnd) != 0;
		COLORREF ink = enabled ? Text : RGB(120, 120, 120);

		Fill(dc, r, Panel);
		const int size = 15;
		LONG type = GetWindowLong(wnd, GWL_STYLE) & BS_TYPEMASK;
		bool radio = type == BS_RADIOBUTTON || type == BS_AUTORADIOBUTTON;
		RECT box = { r.left, (r.top + r.bottom - size) / 2, r.left + size, 0 };
		box.bottom = box.top + size;
		if (radio)
		{
			HPEN ring = CreatePen(PS_SOLID, 1, (push & BST_FOCUS) ? Accent : Hot);
			HGDIOBJ oldPen = SelectObject(dc, ring);
			HGDIOBJ oldBrush = SelectObject(dc, Brush((push & BST_PUSHED) ? Hot : Field));
			Ellipse(dc, box.left, box.top, box.right, box.bottom);
			if (state == BST_CHECKED)
			{
				SelectObject(dc, GetStockObject(NULL_PEN));
				SelectObject(dc, Brush(enabled ? Accent : ink));
				Ellipse(dc, box.left + 4, box.top + 4, box.right - 3, box.bottom - 3);
			}
			SelectObject(dc, oldBrush);
			SelectObject(dc, oldPen);
			DeleteObject(ring);
		}
		else
		{
			Fill(dc, box, (push & BST_PUSHED) ? Hot : Field);
			Frame(dc, box, (push & BST_FOCUS) ? Accent : Hot);
		}
		if (!radio && state == BST_CHECKED)
		{
			HPEN pen = CreatePen(PS_SOLID, 2, enabled ? Accent : ink);
			HGDIOBJ old = SelectObject(dc, pen);
			MoveToEx(dc, box.left + 3, box.top + 7, NULL);
			LineTo(dc, box.left + 6, box.top + 10);
			LineTo(dc, box.left + 11, box.top + 4);
			SelectObject(dc, old);
			DeleteObject(pen);
		}
		else if (!radio && state == BST_INDETERMINATE)
		{
			RECT mark = { box.left + 4, box.top + 4, box.right - 4, box.bottom - 4 };
			Fill(dc, mark, enabled ? Accent : ink);
		}

		HGDIOBJ oldFont = SelectObject(dc, (HFONT)SendMessage(wnd, WM_GETFONT, 0, 0));
		SetBkMode(dc, TRANSPARENT);
		SetTextColor(dc, ink);
		RECT label = { box.right + 6, r.top, r.right, r.bottom };
		DrawTextA(dc, text, -1, &label, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
		SelectObject(dc, oldFont);
	}

	// only the border and caption, leaving the controls inside alone
	inline void PaintGroupBox(HWND wnd, HDC dc)
	{
		RECT r;
		char text[128] = "";
		GetClientRect(wnd, &r);
		GetWindowTextA(wnd, text, sizeof(text));
		HGDIOBJ oldFont = SelectObject(dc, (HFONT)SendMessage(wnd, WM_GETFONT, 0, 0));
		SIZE s = { 0, 0 };
		GetTextExtentPoint32A(dc, text, (int)strlen(text), &s);
		RECT frame = { r.left, r.top + s.cy / 2, r.right, r.bottom };
		Frame(dc, frame, Hot);
		SetBkMode(dc, OPAQUE);
		SetBkColor(dc, Panel);
		SetTextColor(dc, Text);
		TextOutA(dc, r.left + 8, r.top, text, (int)strlen(text));
		SelectObject(dc, oldFont);
	}

	inline void PaintDropList(HWND wnd, HDC dc)
	{
		RECT r;
		GetClientRect(wnd, &r);
		int saved = SaveDC(dc);
		bool editable = (GetWindowLong(wnd, GWL_STYLE) & 3) == CBS_DROPDOWN;
		if (editable)
		{	// leave the text box to draw itself
			COMBOBOXINFO info = { sizeof(info) };
			if (GetComboBoxInfo(wnd, &info))
				ExcludeClipRect(dc, info.rcItem.left, info.rcItem.top, info.rcItem.right, info.rcItem.bottom);
		}
		Fill(dc, r, Field);
		Frame(dc, r, GetFocus() == wnd ? Accent : Hot);

		char text[256] = "";
		int i = (int)SendMessageA(wnd, CB_GETCURSEL, 0, 0);
		if (!editable && i >= 0 && SendMessageA(wnd, CB_GETLBTEXTLEN, i, 0) < (LRESULT)sizeof(text))
			SendMessageA(wnd, CB_GETLBTEXT, i, (LPARAM)text);
		HGDIOBJ oldFont = SelectObject(dc, (HFONT)SendMessage(wnd, WM_GETFONT, 0, 0));
		SetBkMode(dc, TRANSPARENT);
		SetTextColor(dc, Text);
		RECT label = { r.left + 6, r.top, r.right - 22, r.bottom };
		DrawTextA(dc, text, -1, &label, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
		SelectObject(dc, oldFont);

		int x = r.right - 12, y = (r.top + r.bottom) / 2 - 1;
		HPEN pen = CreatePen(PS_SOLID, 2, Text);
		HGDIOBJ old = SelectObject(dc, pen);
		MoveToEx(dc, x - 4, y - 1, NULL);
		LineTo(dc, x, y + 3);
		LineTo(dc, x + 5, y - 2);
		SelectObject(dc, old);
		DeleteObject(pen);
		RestoreDC(dc, saved);
	}

	// column titles of a report list
	inline void PaintHeader(HWND wnd, HDC dc)
	{
		RECT r;
		GetClientRect(wnd, &r);
		Fill(dc, r, Button);
		HGDIOBJ oldFont = SelectObject(dc, (HFONT)SendMessage(wnd, WM_GETFONT, 0, 0));
		SetBkMode(dc, TRANSPARENT);
		SetTextColor(dc, Text);
		int count = (int)SendMessage(wnd, HDM_GETITEMCOUNT, 0, 0);
		for (int i = 0; i < count; i++)
		{
			char text[64] = "";
			HDITEMA item = {};
			item.mask = HDI_TEXT;
			item.pszText = text;
			item.cchTextMax = sizeof(text);
			SendMessageA(wnd, HDM_GETITEMA, i, (LPARAM)&item);
			RECT c;
			SendMessage(wnd, HDM_GETITEMRECT, i, (LPARAM)&c);
			RECT edge = { c.right - 1, c.top, c.right, c.bottom };
			Fill(dc, edge, Edge);
			c.left += 6;
			DrawTextA(dc, text, -1, &c, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
		}
		SelectObject(dc, oldFont);
	}

	// the up/down arrows beside a number field
	inline void PaintSpinner(HWND wnd, HDC dc)
	{
		RECT r;
		GetClientRect(wnd, &r);
		int mid = (r.top + r.bottom) / 2, x = (r.left + r.right) / 2;
		Fill(dc, r, Button);
		Frame(dc, r, Edge);
		RECT line = { r.left, mid, r.right, mid + 1 };
		Fill(dc, line, Edge);
		for (int i = 0; i < 3; i++)
		{
			int up = (r.top + mid) / 2 - 1 + i, down = (mid + r.bottom) / 2 + 1 - i;
			RECT a = { x - i, up, x + i + 1, up + 1 };
			RECT b = { x - i, down, x + i + 1, down + 1 };
			Fill(dc, a, Text);
			Fill(dc, b, Text);
		}
	}

	// data is the painter
	typedef void (*painter_t)(HWND, HDC);
	inline LRESULT CALLBACK PaintedProc(HWND wnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR id, DWORD_PTR data)
	{
		painter_t paint = (painter_t)data;
		if (msg == WM_NCDESTROY)
			RemoveWindowSubclass(wnd, PaintedProc, id);
		else if (msg == WM_ERASEBKGND)
			return 1;
		else if (msg == WM_PAINT)
		{
			PAINTSTRUCT ps;
			HDC dc = BeginPaint(wnd, &ps);
			paint(wnd, dc);
			EndPaint(wnd, &ps);
			return 0;
		}

		LRESULT result = DefSubclassProc(wnd, msg, wParam, lParam);

		// the classic control draws itself directly on these, so draw over it again
		switch (msg)
		{
		case WM_MOUSEMOVE:
			if (GetCapture() != wnd)
				break;
		case WM_LBUTTONDOWN: case WM_LBUTTONUP: case WM_LBUTTONDBLCLK: case WM_CAPTURECHANGED:
		case WM_KEYDOWN: case WM_KEYUP: case WM_SETFOCUS: case WM_KILLFOCUS:
		case WM_ENABLE: case WM_SETTEXT: case WM_UPDATEUISTATE: case WM_MOUSEWHEEL:
		case BM_SETCHECK: case BM_SETSTATE: case WM_TIMER: case UDM_SETPOS: case UDM_SETRANGE:
		case CB_SETCURSEL: case CB_RESETCONTENT: case CB_SHOWDROPDOWN:
		case WM_COMMAND:
			if (IsWindowVisible(wnd))
			{
				HDC dc = GetDC(wnd);
				paint(wnd, dc);
				ReleaseDC(wnd, dc);
			}
			break;
		}
		return result;
	}

	inline void Paint(HWND wnd, painter_t painter)
	{
		SetWindowSubclass(wnd, PaintedProc, 2, (DWORD_PTR)painter);
		InvalidateRect(wnd, NULL, TRUE);
	}

	// owner drawn buttons cover themselves completely, so never blank them first
	// (that shows as a white flash while panels are dragged)
	inline LRESULT CALLBACK NoEraseProc(HWND wnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR id, DWORD_PTR)
	{
		if (msg == WM_ERASEBKGND)
			return 1;
		if (msg == WM_NCDESTROY)
			RemoveWindowSubclass(wnd, NoEraseProc, id);
		return DefSubclassProc(wnd, msg, wParam, lParam);
	}
	inline void NoErase(HWND wnd) { SetWindowSubclass(wnd, NoEraseProc, 3, 0); }

	// every search box: a grey magnifier in the edit's own left margin.
	// drawn smooth: each pixel's cover from 4 samples against the lens ring and handle
	inline void DrawMagnifier(HDC dc, int ox, int oy, COLORREF bg, COLORREF fg)
	{
		for (int y = 0; y < 16; y++)
			for (int x = 0; x < 16; x++)
			{
				int hits = 0;
				for (int s = 0; s < 4; s++)
				{
					float px = x + 0.25f + 0.5f * (s & 1), py = y + 0.25f + 0.5f * (s >> 1);
					float ring = fabsf(hypotf(px - 6.5f, py - 6.5f) - 4.4f) - 0.8f;
					float t = ((px - 9.8f) + (py - 9.8f)) / 7.2f;	// along the handle, 0..1
					t = t < 0 ? 0 : t > 1 ? 1 : t;
					float hx = 9.8f + 3.6f * t, hy = 9.8f + 3.6f * t;
					float handle = hypotf(px - hx, py - hy) - 1.2f;
					if (min(ring, handle) < 0)
						hits++;
				}
				if (!hits)
					continue;
				int a = hits * 64;
				SetPixel(dc, ox + x, oy + y, RGB((GetRValue(fg) * a + GetRValue(bg) * (256 - a)) >> 8,
					(GetGValue(fg) * a + GetGValue(bg) * (256 - a)) >> 8, (GetBValue(fg) * a + GetBValue(bg) * (256 - a)) >> 8));
			}
	}
	inline LRESULT CALLBACK SearchBoxProc(HWND wnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR id, DWORD_PTR)
	{
		if (msg == WM_NCDESTROY)
			RemoveWindowSubclass(wnd, SearchBoxProc, id);
		LRESULT r = DefSubclassProc(wnd, msg, wParam, lParam);
		if (msg == WM_PAINT || msg == WM_ERASEBKGND || msg == WM_SETFOCUS || msg == WM_KILLFOCUS || msg == WM_SIZE)
		{
			RECT c;
			GetClientRect(wnd, &c);
			HDC dc = GetDC(wnd);
			DrawMagnifier(dc, 4, (c.bottom - 16) / 2, Field, RGB(150, 152, 155));
			ReleaseDC(wnd, dc);
		}
		return r;
	}
	// themed edit (one border, field colors from the parent's WM_CTLCOLOREDIT) with the magnifier
	inline void SearchBox(HWND edit, const wchar_t *cue = L"Search...")
	{
		SendMessage(edit, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(24, 2));
		if (cue)
			SendMessageW(edit, 0x1501 /*EM_SETCUEBANNER*/, TRUE, (LPARAM)cue);
		SetWindowSubclass(edit, SearchBoxProc, 7, 0);
	}

	// a draggable gap: dark strip with a short grip in the middle
	inline void Grip(HDC dc, int x, int y, bool vertical)
	{
		// one row of 7 small mid-gray dots
		const int dots = 7, step = 4;
		int start = -(dots * step - 2) / 2;
		for (int i = 0; i < dots; i++)
		{
			int o = start + i * step;
			RECT dot = vertical ? RECT{ x - 1, y + o, x + 1, y + o + 2 } : RECT{ x + o, y - 1, x + o + 2, y + 1 };
			Fill(dc, dot, RGB(112, 112, 112));
		}
	}

	//	dialogs
	inline BOOL CALLBACK DarkChild(HWND child, LPARAM)
	{
		char cls[32], parent[32] = "";
		GetClassNameA(child, cls, sizeof(cls));
		GetClassNameA(GetParent(child), parent, sizeof(parent));
		if (!_stricmp(parent, "ComboBox") || !_stricmp(parent, "SysListView32"))
			return TRUE;	// parts of another control
		LONG style = GetWindowLong(child, GWL_STYLE);
		if (!_stricmp(cls, "Button"))
		{
			SetWindowTheme(child, L"", L"");	// classic buttons accept our colors
			LONG type = style & BS_TYPEMASK;
			if (type == BS_PUSHBUTTON || type == BS_DEFPUSHBUTTON)
			{
				SetWindowLong(child, GWL_STYLE, (style & ~BS_TYPEMASK) | BS_OWNERDRAW);
				NoErase(child);
			}
			else if (type == BS_CHECKBOX || type == BS_AUTOCHECKBOX || type == BS_3STATE || type == BS_AUTO3STATE
				|| type == BS_RADIOBUTTON || type == BS_AUTORADIOBUTTON)
				Paint(child, PaintCheckBox);
			else if (type == BS_GROUPBOX)
				Paint(child, PaintGroupBox);
		}
		else if (!_stricmp(cls, UPDOWN_CLASSA))
		{
			Paint(child, PaintSpinner);
		}
		else if (!_stricmp(cls, "ComboBox") && (style & 3) != CBS_SIMPLE)
		{
			SetWindowTheme(child, L"DarkMode_CFD", NULL);
			Paint(child, PaintDropList);
		}
		else
		{
			SetWindowTheme(child, L"DarkMode_Explorer", NULL);	// dark scrollbars
			if (!_stricmp(cls, "Static"))
				return TRUE;	// labels get no border
			if (!_stricmp(cls, TRACKBAR_CLASSA))
				return TRUE;
			if (!_stricmp(cls, "SysTreeView32"))
			{
				SendMessage(child, TVM_SETBKCOLOR, 0, Field);
				SendMessage(child, TVM_SETTEXTCOLOR, 0, Text);
				SendMessage(child, TVM_SETLINECOLOR, 0, Hot);
			}
			if (!_stricmp(cls, "SysListView32"))
			{
				SendMessage(child, LVM_SETBKCOLOR, 0, Field);
				SendMessage(child, LVM_SETTEXTBKCOLOR, 0, Field);
				SendMessage(child, LVM_SETTEXTCOLOR, 0, Text);
			}
			SetWindowLong(child, GWL_EXSTYLE, GetWindowLong(child, GWL_EXSTYLE) & ~(WS_EX_CLIENTEDGE | WS_EX_STATICEDGE));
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
			if (GetPropA(dis->hwndItem, "EqdDropArrow"))
			{	// a dropdown button: field colours like the combo boxes, with an arrow
				// flush against the value box: its fill, the outline on three sides
				const RECT &b = dis->rcItem;
				Fill(dis->hDC, b, (dis->itemState & ODS_SELECTED) ? Hot : Button);
				RECT top = { b.left, b.top, b.right, b.top + 1 }, bottom = { b.left, b.bottom - 1, b.right, b.bottom },
					right = { b.right - 1, b.top, b.right, b.bottom };
				Fill(dis->hDC, top, Hot);
				Fill(dis->hDC, bottom, Hot);
				Fill(dis->hDC, right, Hot);
				HANDLE swatch = GetPropA(dis->hwndItem, "EqdSwatch");
				if (swatch)
				{	// a color key: the button is a swatch of the value instead of an arrow
					COLORREF c = (COLORREF)((INT_PTR)swatch & 0xFFFFFF);
					int cx = (b.left + b.right) / 2, cy = (b.top + b.bottom) / 2;
					RECT sq = { cx - 6, cy - 6, cx + 6, cy + 6 };
					Fill(dis->hDC, sq, c);
					Frame(dis->hDC, sq, RGB(130, 130, 130));
				}
				else
					Chevron(dis->hDC, (b.left + b.right) / 2, (b.top + b.bottom) / 2, Text, 4, 2);
				result = TRUE;
				return true;
			}
			Fill(dis->hDC, dis->rcItem, (dis->itemState & ODS_SELECTED) ? Hot : Button);
			Frame(dis->hDC, dis->rcItem, (dis->itemState & ODS_FOCUS) ? Accent : Edge);
			SetBkMode(dis->hDC, TRANSPARENT);
			SetTextColor(dis->hDC, Text);
			// picture buttons were made for a light background
			if ((GetWindowLong(dis->hwndItem, GWL_STYLE) & BS_BITMAP) && strcmp(text, "Pick"))
				strcpy(text, "...");
			if (GetWindowLong(dis->hwndItem, GWL_STYLE) & BS_MULTILINE)
			{
				// wrap onto more lines, centred both ways
				RECT tr = dis->rcItem;
				InflateRect(&tr, -2, 0);
				RECT calc = tr;
				DrawTextA(dis->hDC, text, -1, &calc, DT_CENTER | DT_WORDBREAK | DT_CALCRECT);
				int h = calc.bottom - calc.top;
				tr.top += (tr.bottom - tr.top - h) / 2;
				tr.bottom = tr.top + h;
				DrawTextA(dis->hDC, text, -1, &tr, DT_CENTER | DT_WORDBREAK);
			}
			else
				DrawTextA(dis->hDC, text, -1, &dis->rcItem, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
			result = TRUE;
			return true;
		}
		}
		return false;
	}

	// the whole job for an ordinary dialog: call first thing in its proc
	inline bool Dialog(HWND dlg, UINT msg, WPARAM wParam, LPARAM lParam, INT_PTR &result)
	{
		if (msg == WM_INITDIALOG)
		{
			DarkDialog(dlg);
			if (!(GetWindowLong(dlg, GWL_STYLE) & WS_CHILD))
				Window::DarkTitleBar(dlg);
		}
		return DialogMessage(dlg, msg, wParam, lParam, result);
	}

	//	message boxes: themed drop-in for MessageBox (same MB_ flags, same return values)
	struct msgBox_t
	{
		const char *text, *caption;
		UINT type;
		int kind;			// icon: 0 none, 1 info, 2 question, 3 warning, 4 error
		int ids[3], count;	// buttons, left to right
		RECT textRect;
	};

	inline void DrawMessageIcon(HDC dc, int x, int y, int kind)
	{
		const int size = 32, big = 128;	// drawn 4x larger, then shrunk smoothly
		static HFONT glyphFont = CreateFontA(-92, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
			OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, "Segoe UI");
		HDC mem = CreateCompatibleDC(dc);
		HBITMAP bmp = CreateCompatibleBitmap(dc, big, big);
		HGDIOBJ oldBmp = SelectObject(mem, bmp);
		RECT all = { 0, 0, big, big };
		Fill(mem, all, Panel);

		COLORREF c = kind == 4 ? RGB(214, 64, 56) : kind == 1 ? RGB(110, 113, 117) : Accent;
		HGDIOBJ oldPen = SelectObject(mem, GetStockObject(NULL_PEN));
		HGDIOBJ oldBrush = SelectObject(mem, Brush(c));
		RECT glyphRect = all;
		if (kind == 3)
		{
			POINT tri[3] = { { big / 2, 4 }, { big - 2, big - 10 }, { 2, big - 10 } };
			Polygon(mem, tri, 3);
			glyphRect.top = 30;
			glyphRect.bottom = big - 8;
		}
		else
			Ellipse(mem, 2, 2, big - 2, big - 2);

		const char *glyph = kind == 1 ? "i" : kind == 2 ? "?" : kind == 3 ? "!" : "\xD7";
		HGDIOBJ oldFont = SelectObject(mem, glyphFont);
		SetBkMode(mem, TRANSPARENT);
		SetTextColor(mem, kind == 4 || kind == 1 ? RGB(255, 255, 255) : Field);
		DrawTextA(mem, glyph, 1, &glyphRect, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

		SetStretchBltMode(dc, HALFTONE);
		SetBrushOrgEx(dc, 0, 0, NULL);
		StretchBlt(dc, x, y, size, size, mem, 0, 0, big, big, SRCCOPY);

		SelectObject(mem, oldFont);
		SelectObject(mem, oldBrush);
		SelectObject(mem, oldPen);
		SelectObject(mem, oldBmp);
		DeleteObject(bmp);
		DeleteDC(mem);
	}

	inline INT_PTR CALLBACK MessageProc(HWND dlg, UINT msg, WPARAM wParam, LPARAM lParam)
	{
		const int pad = 20, iconSize = 32, iconGap = 16, wrap = 440;
		const int btnW = 88, btnH = 28, btnGap = 8, footerH = btnH + 24;
		msgBox_t *mb = (msgBox_t*)GetWindowLongPtr(dlg, DWLP_USER);

		switch (msg)
		{
		case WM_INITDIALOG:
		{
			mb = (msgBox_t*)lParam;
			SetWindowLongPtr(dlg, DWLP_USER, (LONG_PTR)mb);
			SetWindowTextA(dlg, mb->caption ? mb->caption : "eQuakEd");

			// measure the text
			HDC dc = GetDC(dlg);
			HGDIOBJ old = SelectObject(dc, UIFont());
			RECT tr = { 0, 0, wrap, 0 };
			DrawTextA(dc, mb->text ? mb->text : "", -1, &tr, DT_CALCRECT | DT_WORDBREAK | DT_EXPANDTABS | DT_NOPREFIX);
			SelectObject(dc, old);
			ReleaseDC(dlg, dc);

			int iconW = mb->kind ? iconSize + iconGap : 0;
			int bodyH = tr.bottom > iconSize || !mb->kind ? tr.bottom : iconSize;
			int buttonsW = mb->count * btnW + (mb->count - 1) * btnGap;
			int clientW = pad + iconW + tr.right + pad;
			if (clientW < buttonsW + 2 * pad) clientW = buttonsW + 2 * pad;
			if (clientW < 320) clientW = 320;
			int clientH = pad + bodyH + pad + footerH;

			mb->textRect.left = pad + iconW;
			mb->textRect.top = pad + (bodyH - tr.bottom) / 2;
			mb->textRect.right = mb->textRect.left + tr.right;
			mb->textRect.bottom = mb->textRect.top + tr.bottom;

			// size the window around that, centered on its owner, kept on screen
			RECT wr = { 0, 0, clientW, clientH };
			AdjustWindowRectEx(&wr, GetWindowLong(dlg, GWL_STYLE), FALSE, GetWindowLong(dlg, GWL_EXSTYLE));
			int w = wr.right - wr.left, h = wr.bottom - wr.top;
			HWND owner = GetWindow(dlg, GW_OWNER);
			MONITORINFO mi = { sizeof(mi) };
			GetMonitorInfo(MonitorFromWindow(owner ? owner : dlg, MONITOR_DEFAULTTOPRIMARY), &mi);
			RECT around = mi.rcWork;
			if (owner && IsWindowVisible(owner) && !IsIconic(owner))
				GetWindowRect(owner, &around);
			int x = (around.left + around.right - w) / 2, y = (around.top + around.bottom - h) / 2;
			if (x + w > mi.rcWork.right) x = mi.rcWork.right - w;
			if (y + h > mi.rcWork.bottom) y = mi.rcWork.bottom - h;
			if (x < mi.rcWork.left) x = mi.rcWork.left;
			if (y < mi.rcWork.top) y = mi.rcWork.top;
			SetWindowPos(dlg, NULL, x, y, w, h, SWP_NOZORDER | SWP_NOACTIVATE);

			// buttons, right-aligned in the footer
			static const char *names[] = { "", "OK", "Cancel", "Abort", "Retry", "Ignore", "Yes", "No" };
			int def = (mb->type & MB_DEFMASK) >> 8;
			if (def >= mb->count) def = 0;
			HWND focus = NULL;
			int bx = clientW - pad - buttonsW, by = clientH - footerH + (footerH - btnH) / 2;
			for (int i = 0; i < mb->count; i++, bx += btnW + btnGap)
			{
				HWND b = CreateWindowExA(0, "BUTTON", names[mb->ids[i]],
					WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_NOTIFY | (i == def ? BS_DEFPUSHBUTTON : BS_PUSHBUTTON),
					bx, by, btnW, btnH, dlg, (HMENU)(INT_PTR)mb->ids[i], GetModuleHandle(NULL), NULL);
				SendMessage(b, WM_SETFONT, (WPARAM)UIFont(), FALSE);
				if (i == def) focus = b;
			}
			DarkDialog(dlg);
			Window::DarkTitleBar(dlg);
			SendMessage(dlg, DM_SETDEFID, mb->ids[def], 0);
			SetFocus(focus);
			MessageBeep(mb->type & MB_ICONMASK);
			return FALSE;	// we set the focus
		}
		case WM_PAINT:
		{
			PAINTSTRUCT ps;
			HDC dc = BeginPaint(dlg, &ps);
			RECT r;
			GetClientRect(dlg, &r);
			RECT footer = r;
			footer.top = r.bottom - footerH;
			Fill(dc, footer, Edge);
			if (mb->kind)
				DrawMessageIcon(dc, pad, mb->textRect.top + (mb->textRect.bottom - mb->textRect.top - iconSize) / 2, mb->kind);
			HGDIOBJ old = SelectObject(dc, UIFont());
			SetBkMode(dc, TRANSPARENT);
			SetTextColor(dc, Text);
			DrawTextA(dc, mb->text ? mb->text : "", -1, &mb->textRect, DT_WORDBREAK | DT_EXPANDTABS | DT_NOPREFIX);
			SelectObject(dc, old);
			EndPaint(dlg, &ps);
			return TRUE;
		}
		case WM_COMMAND:
		{
			int id = LOWORD(wParam);
			if (HIWORD(wParam) == BN_SETFOCUS)
			{
				SendMessage(dlg, DM_SETDEFID, id, 0);	// Enter presses the focused button
				return TRUE;
			}
			if (HIWORD(wParam) != BN_CLICKED)
				break;
			for (int i = 0; i < mb->count; i++)
			{
				if (mb->ids[i] == id)
				{
					EndDialog(dlg, id);
					return TRUE;
				}
			}
			if (id == IDCANCEL && mb->count == 1)	// Esc or close on a lone OK
				EndDialog(dlg, mb->ids[0]);
			return TRUE;	// Esc without a Cancel button does nothing
		}
		}
		INT_PTR result = 0;
		if (DialogMessage(dlg, msg, wParam, lParam, result))
			return result;
		return FALSE;
	}

	inline int Message(HWND owner, const char *text, const char *caption, UINT type)
	{
		msgBox_t mb = {};
		mb.text = text;
		mb.caption = caption;
		mb.type = type;
		switch (type & MB_ICONMASK)
		{
		case MB_ICONERROR: mb.kind = 4; break;
		case MB_ICONQUESTION: mb.kind = 2; break;
		case MB_ICONWARNING: mb.kind = 3; break;
		case MB_ICONINFORMATION: mb.kind = 1; break;
		}
		static const int sets[6][3] = {
			{ IDOK }, { IDOK, IDCANCEL }, { IDABORT, IDRETRY, IDIGNORE },
			{ IDYES, IDNO, IDCANCEL }, { IDYES, IDNO }, { IDRETRY, IDCANCEL } };
		static const int counts[6] = { 1, 2, 3, 3, 2, 2 };
		UINT set = type & MB_TYPEMASK;
		if (set > 5) set = 0;
		mb.count = counts[set];
		for (int i = 0; i < mb.count; i++)
			mb.ids[i] = sets[set][i];

		// an empty in-memory template: the proc builds everything
		struct alignas(4) { DLGTEMPLATE t; WORD menu, cls, title, pad; } tpl = {};
		bool closable = mb.count == 1 || mb.ids[mb.count - 1] == IDCANCEL;
		tpl.t.style = WS_POPUP | WS_CAPTION | WS_CLIPCHILDREN | DS_MODALFRAME | DS_SETFOREGROUND | (closable ? WS_SYSMENU : 0);
		tpl.t.dwExtendedStyle = WS_EX_DLGMODALFRAME | ((type & MB_TOPMOST) ? WS_EX_TOPMOST : 0);
		INT_PTR res = DialogBoxIndirectParamA(GetModuleHandle(NULL), &tpl.t, owner, MessageProc, (LPARAM)&mb);
		if (res <= 0)	// couldn't build ours: fall back to the system box
			return MessageBoxA(owner, text, caption, type);
		return (int)res;
	}
}

#endif
