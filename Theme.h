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
	// the defaults; at startup they're taken from the ImGui style (ImGuiHost::ThemeFromStyle),
	// so the Win32 panels and dialogs match the ImGui ones
	inline COLORREF Panel	= RGB(57, 58, 59);
	inline COLORREF Field	= RGB(31, 32, 33);
	inline COLORREF Console	= RGB(27, 27, 27);
	inline COLORREF Button	= RGB(74, 76, 78);
	inline COLORREF Hot		= RGB(88, 90, 92);
	inline COLORREF Edge		= RGB(40, 41, 42);
	inline COLORREF Text		= RGB(214, 214, 214);
	inline COLORREF Accent	= RGB(255, 141, 10);
	inline COLORREF Check	= RGB(255, 141, 10);	// checkbox tick and radio dot
	inline int		Rounding = 0;					// corner radius of fields and buttons, px
	inline COLORREF ScrollTrack = RGB(31, 32, 33);	// scrollbars, as ImGui draws them
	inline COLORREF ScrollGrab = RGB(79, 79, 79);
	inline COLORREF ScrollGrabHot = RGB(105, 105, 105);
	inline COLORREF Select = RGB(66, 68, 70);
	// set by ImGuiHost: puts an ImGui view of a read-only multi-line edit over it (the edit keeps the text)
	inline HWND (*TextViewHook)(HWND edit) = nullptr;	// selected row in tree and list views (ImGui Header)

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

	// GDI sizes a font by its em, ImGui by its whole line (about 1.26 em for Source Sans Pro):
	// this em makes Win32 text the size of the ImGui panels' (uiFontSize + 2 px)
	inline int UIFontEm() { return (int)((uiFontSize + 2) / 1.257f + 0.5f); }

	inline HFONT UIFont()
	{
		static HFONT font = CreateFontA(-UIFontEm(), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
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

	inline COLORREF Mix(COLORREF a, COLORREF b, int alpha256)	// a over b
	{
		return RGB((GetRValue(a) * alpha256 + GetRValue(b) * (256 - alpha256)) >> 8,
			(GetGValue(a) * alpha256 + GetGValue(b) * (256 - alpha256)) >> 8,
			(GetBValue(a) * alpha256 + GetBValue(b) * (256 - alpha256)) >> 8);
	}

	// a filled box with rounded corners (smooth, like ImGui's), on bg.
	// left/right: which side's corners are round
	inline void RoundFill(HDC dc, const RECT &r, int rad, COLORREF fill, COLORREF bg, bool left = true, bool right = true)
	{
		int w = r.right - r.left, h = r.bottom - r.top;
		if (rad > w / 2) rad = w / 2;
		if (rad > h / 2) rad = h / 2;
		if (rad <= 0 || w <= 0 || h <= 0)
		{
			Fill(dc, r, fill);
			return;
		}
		RECT mid = { r.left + (left ? rad : 0), r.top, r.right - (right ? rad : 0), r.bottom };
		Fill(dc, mid, fill);
		if (left)
		{
			RECT side = { r.left, r.top + rad, r.left + rad, r.bottom - rad };
			Fill(dc, side, fill);
		}
		if (right)
		{
			RECT side = { r.right - rad, r.top + rad, r.right, r.bottom - rad };
			Fill(dc, side, fill);
		}
		for (int corner = 0; corner < 4; corner++)
		{
			bool isRight = (corner & 1) != 0, isBottom = (corner & 2) != 0;
			if ((isRight && !right) || (!isRight && !left))
				continue;
			int x0 = isRight ? r.right - rad : r.left, y0 = isBottom ? r.bottom - rad : r.top;
			float cx = isRight ? (float)(r.right - rad) : (float)(r.left + rad);
			float cy = isBottom ? (float)(r.bottom - rad) : (float)(r.top + rad);
			for (int y = 0; y < rad; y++)
				for (int x = 0; x < rad; x++)
				{
					int hits = 0;
					for (int s = 0; s < 4; s++)
					{
						float px = x0 + x + 0.25f + 0.5f * (s & 1), py = y0 + y + 0.25f + 0.5f * (s >> 1);
						if ((px - cx) * (px - cx) + (py - cy) * (py - cy) <= (float)(rad * rad))
							hits++;
					}
					SetPixel(dc, x0 + x, y0 + y, hits == 4 ? fill : hits == 0 ? bg : Mix(fill, bg, hits * 64));
				}
		}
	}

	// a Windows scrollbar painted over as ImGui's: a dark track and a thin rounded grab, no arrows.
	// Windows still does the clicking and dragging (the arrows' ends just look like track)
	inline void PaintScrollbar(HWND wnd, LONG which)
	{
		SCROLLBARINFO sbi = { sizeof(sbi) };
		if (!GetScrollBarInfo(wnd, which, &sbi) || (sbi.rgstate[0] & (STATE_SYSTEM_INVISIBLE | STATE_SYSTEM_OFFSCREEN)))
			return;
		RECT wr, bar = sbi.rcScrollBar;
		GetWindowRect(wnd, &wr);
		OffsetRect(&bar, -wr.left, -wr.top);
		if (bar.right <= bar.left || bar.bottom <= bar.top)
			return;
		const bool vertical = which == OBJID_VSCROLL;
		HDC dc = GetWindowDC(wnd);
		Fill(dc, bar, ScrollTrack);
		if (!(sbi.rgstate[0] & STATE_SYSTEM_UNAVAILABLE) && sbi.xyThumbBottom > sbi.xyThumbTop)
		{
			POINT cur;
			GetCursorPos(&cur);
			const bool hot = PtInRect(&sbi.rcScrollBar, cur) != 0;
			const int inset = 3;
			RECT grab = vertical
				? RECT{ bar.left + inset, bar.top + sbi.xyThumbTop, bar.right - inset, bar.top + sbi.xyThumbBottom }
				: RECT{ bar.left + sbi.xyThumbTop, bar.top + inset, bar.left + sbi.xyThumbBottom, bar.bottom - inset };
			int thick = vertical ? grab.right - grab.left : grab.bottom - grab.top;
			RoundFill(dc, grab, thick / 2, hot ? ScrollGrabHot : ScrollGrab, ScrollTrack);
		}
		ReleaseDC(wnd, dc);
	}
	inline void PaintScrollbars(HWND wnd)
	{
		LONG style = GetWindowLong(wnd, GWL_STYLE);
		if (style & WS_VSCROLL)
			PaintScrollbar(wnd, OBJID_VSCROLL);
		if (style & WS_HSCROLL)
			PaintScrollbar(wnd, OBJID_HSCROLL);
	}

	// a 1 px rounded outline (smooth corners), leaving the inside alone
	inline void RoundFrame(HDC dc, const RECT &r, int rad, COLORREF line, COLORREF bg)
	{
		int w = r.right - r.left, h = r.bottom - r.top;
		if (rad > w / 2) rad = w / 2;
		if (rad > h / 2) rad = h / 2;
		if (rad <= 1)
		{
			Frame(dc, r, line);
			return;
		}
		RECT t = { r.left + rad, r.top, r.right - rad, r.top + 1 }, b = { r.left + rad, r.bottom - 1, r.right - rad, r.bottom };
		RECT lft = { r.left, r.top + rad, r.left + 1, r.bottom - rad }, rgt = { r.right - 1, r.top + rad, r.right, r.bottom - rad };
		Fill(dc, t, line);
		Fill(dc, b, line);
		Fill(dc, lft, line);
		Fill(dc, rgt, line);
		for (int corner = 0; corner < 4; corner++)
		{
			bool isRight = (corner & 1) != 0, isBottom = (corner & 2) != 0;
			int x0 = isRight ? r.right - rad : r.left, y0 = isBottom ? r.bottom - rad : r.top;
			float cx = isRight ? (float)(r.right - rad) : (float)(r.left + rad);
			float cy = isBottom ? (float)(r.bottom - rad) : (float)(r.top + rad);
			const float outer = (float)rad, inner = (float)rad - 1;
			for (int y = 0; y < rad; y++)
				for (int x = 0; x < rad; x++)
				{
					int hits = 0;
					for (int s = 0; s < 4; s++)
					{
						float px = x0 + x + 0.25f + 0.5f * (s & 1), py = y0 + y + 0.25f + 0.5f * (s >> 1);
						float d2 = (px - cx) * (px - cx) + (py - cy) * (py - cy);
						if (d2 <= outer * outer && d2 >= inner * inner)
							hits++;
					}
					if (hits)	// the rest of the corner is the inside or outside: left as it is
						SetPixel(dc, x0 + x, y0 + y, Mix(line, bg, hits * 64));
				}
		}
	}

	// text boxes and listboxes draw their own vertical scrollbar, as ImGui's: Windows' one is taken
	// away (it painted itself over ours on every scroll, which flickered). the bar sits in the frame
	const int FieldRing = 2;	// the rounded frame round fields and lists, px
	const int OwnBarW = 10;
	struct ownScroll_t { int first, total, visible; };
	inline bool OwnBar(HWND wnd) { return GetPropA(wnd, "EqdOwnVS") != NULL; }
	inline bool OwnScrollInfo(HWND wnd, ownScroll_t &s)
	{
		char cls[16] = "";
		GetClassNameA(wnd, cls, sizeof(cls));
		RECT c;
		GetClientRect(wnd, &c);
		if (!_stricmp(cls, "Edit"))
		{
			s.first = (int)SendMessage(wnd, EM_GETFIRSTVISIBLELINE, 0, 0);
			s.total = (int)SendMessage(wnd, EM_GETLINECOUNT, 0, 0);
			HDC dc = GetDC(wnd);
			HGDIOBJ old = SelectObject(dc, (HFONT)SendMessage(wnd, WM_GETFONT, 0, 0));
			TEXTMETRICA tm;
			GetTextMetricsA(dc, &tm);
			SelectObject(dc, old);
			ReleaseDC(wnd, dc);
			s.visible = max(1, (int)c.bottom / max(1, (int)tm.tmHeight));
		}
		else
		{
			s.first = (int)SendMessage(wnd, LB_GETTOPINDEX, 0, 0);
			s.total = (int)SendMessage(wnd, LB_GETCOUNT, 0, 0);
			int ih = (int)SendMessage(wnd, LB_GETITEMHEIGHT, 0, 0);
			s.visible = max(1, (int)c.bottom / max(1, ih));
		}
		return s.total > 0;
	}
	inline void OwnScrollTo(HWND wnd, int first)
	{
		ownScroll_t s;
		if (!OwnScrollInfo(wnd, s))
			return;
		first = max(0, min(first, s.total - s.visible));
		if (first == s.first)
			return;
		char cls[16] = "";
		GetClassNameA(wnd, cls, sizeof(cls));
		if (!_stricmp(cls, "Edit"))
			SendMessage(wnd, EM_LINESCROLL, 0, first - s.first);
		else
			SendMessage(wnd, LB_SETTOPINDEX, first, 0);
	}
	inline RECT OwnBarRect(HWND wnd)	// window coordinates
	{
		RECT w;
		GetWindowRect(wnd, &w);
		OffsetRect(&w, -w.left, -w.top);
		RECT b = { w.right - FieldRing - OwnBarW, w.top + FieldRing, w.right - FieldRing, w.bottom - FieldRing };
		return b;
	}
	inline bool OwnGrab(HWND wnd, RECT &grab, ownScroll_t &s)
	{
		RECT bar = OwnBarRect(wnd);
		if (!OwnScrollInfo(wnd, s) || s.total <= s.visible)
			return false;
		int h = bar.bottom - bar.top - 4, len = max(20, h * s.visible / s.total);
		len = min(len, h);
		int top = bar.top + 2 + (h - len) * min(s.first, s.total - s.visible) / max(1, s.total - s.visible);
		grab = { bar.left + 2, top, bar.right - 2, top + len };
		return true;
	}
	inline HWND ownDragWnd;
	inline int ownDragOffset;
	inline void PaintOwnBar(HWND wnd)
	{
		RECT bar = OwnBarRect(wnd), grab;
		ownScroll_t s;
		HDC dc = GetWindowDC(wnd);
		Fill(dc, bar, ScrollTrack);
		if (OwnGrab(wnd, grab, s))
		{
			POINT p;
			GetCursorPos(&p);
			RECT w;
			GetWindowRect(wnd, &w);
			p.x -= w.left;
			p.y -= w.top;
			bool hot = ownDragWnd == wnd || PtInRect(&bar, p);
			RoundFill(dc, grab, (grab.right - grab.left) / 2, hot ? ScrollGrabHot : ScrollGrab, ScrollTrack);
		}
		ReleaseDC(wnd, dc);
	}
	inline void OwnDragTo(HWND wnd, int y)	// y in window coordinates
	{
		RECT bar = OwnBarRect(wnd), grab;
		ownScroll_t s;
		if (!OwnGrab(wnd, grab, s))
			return;
		int h = bar.bottom - bar.top - 4, len = grab.bottom - grab.top;
		int top = y - ownDragOffset - (bar.top + 2);
		OwnScrollTo(wnd, (int)((long long)top * (s.total - s.visible) / max(1, h - len) + 0) );
	}

	// tree and list views keep Windows' scrollbars (they need them to scroll), but those are cut away with a window
	// region and a small window of ours sits in their place, drawn as ImGui's. Windows 11's dark bars repaint and
	// fade by themselves, so painting over them never held
	struct sbOverlay_t
	{
		HWND target;
		int bar;			// SB_VERT or SB_HORZ
		int corner;			// px at the end that is the size box, not track
		SCROLLINFO last;
		bool hot, drag;
		int dragOffset;
	};
	inline bool OverlayGrab(sbOverlay_t *o, const RECT &c, RECT &grab, SCROLLINFO &si)
	{
		si = { sizeof(si), SIF_ALL };
		if (!GetScrollInfo(o->target, o->bar, &si))
			return false;
		const bool v = o->bar == SB_VERT;
		int len = (v ? c.bottom : c.right) - o->corner - 4;
		int range = si.nMax - si.nMin + 1, page = max(1, (int)si.nPage);
		if (len <= 0 || range <= page)
			return false;
		int glen = min(len, max(20, (int)((long long)len * page / range)));
		int off = (int)((long long)(len - glen) * (si.nPos - si.nMin) / max(1, range - page));
		const int in = max(2, (v ? c.right : c.bottom) / 4);	// a slim pill down the middle, as ImGui's
		grab = v ? RECT{ in, 2 + off, c.right - in, 2 + off + glen } : RECT{ 2 + off, in, 2 + off + glen, c.bottom - in };
		return true;
	}
	inline void OverlayScrollTo(sbOverlay_t *o, int target)
	{	// line steps until there: works whatever units the control counts in
		const UINT msg = o->bar == SB_VERT ? WM_VSCROLL : WM_HSCROLL;
		for (int i = 0; i < 2000; i++)
		{
			SCROLLINFO si = { sizeof(si), SIF_POS };
			GetScrollInfo(o->target, o->bar, &si);
			if (si.nPos == target)
				break;
			SendMessage(o->target, msg, si.nPos < target ? SB_LINEDOWN : SB_LINEUP, 0);
			SCROLLINFO after = { sizeof(after), SIF_POS };
			GetScrollInfo(o->target, o->bar, &after);
			if (after.nPos == si.nPos || (si.nPos < target) != (after.nPos < target))
				break;	// stuck, or stepped past it
		}
		SendMessage(o->target, msg, SB_ENDSCROLL, 0);
	}
	inline LRESULT CALLBACK OverlayProc(HWND wnd, UINT msg, WPARAM wParam, LPARAM lParam)
	{
		sbOverlay_t *o = (sbOverlay_t*)GetWindowLongPtr(wnd, GWLP_USERDATA);
		if (!o)
			return DefWindowProc(wnd, msg, wParam, lParam);
		RECT c;
		GetClientRect(wnd, &c);
		const bool v = o->bar == SB_VERT;
		switch (msg)
		{
		case WM_NCDESTROY:
			delete o;
			SetWindowLongPtr(wnd, GWLP_USERDATA, 0);
			break;
		case WM_ERASEBKGND:
			return TRUE;
		case WM_PAINT:
		{
			PAINTSTRUCT ps;
			HDC out = BeginPaint(wnd, &ps);
			// drawn off screen and copied in one go: track then grab straight on screen showed in between
			HDC dc = CreateCompatibleDC(out);
			HBITMAP bmp = CreateCompatibleBitmap(out, max(1, (int)c.right), max(1, (int)c.bottom));
			HGDIOBJ oldBmp = SelectObject(dc, bmp);
			Fill(dc, c, ScrollTrack);
			RECT grab;
			SCROLLINFO si;
			if (OverlayGrab(o, c, grab, si))
				RoundFill(dc, grab, (v ? grab.right - grab.left : grab.bottom - grab.top) / 2,
					(o->hot || o->drag) ? ScrollGrabHot : ScrollGrab, ScrollTrack);
			BitBlt(out, 0, 0, c.right, c.bottom, dc, 0, 0, SRCCOPY);
			SelectObject(dc, oldBmp);
			DeleteObject(bmp);
			DeleteDC(dc);
			EndPaint(wnd, &ps);
			return 0;
		}
		case WM_LBUTTONDOWN:
		case WM_LBUTTONDBLCLK:
		{
			int p = v ? (short)HIWORD(lParam) : (short)LOWORD(lParam);
			RECT grab;
			SCROLLINFO si;
			if (OverlayGrab(o, c, grab, si))
			{
				int g0 = v ? grab.top : grab.left, g1 = v ? grab.bottom : grab.right;
				if (p >= g0 && p < g1)
				{
					o->drag = true;
					o->dragOffset = p - g0;
					SetCapture(wnd);
				}
				else
					SendMessage(o->target, v ? WM_VSCROLL : WM_HSCROLL, p < g0 ? SB_PAGEUP : SB_PAGEDOWN, 0);
			}
			InvalidateRect(wnd, NULL, FALSE);
			return 0;
		}
		case WM_MOUSEMOVE:
			if (!o->hot)
			{
				o->hot = true;
				TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, wnd, 0 };
				TrackMouseEvent(&tme);
				InvalidateRect(wnd, NULL, FALSE);
			}
			if (o->drag)
			{
				RECT grab;
				SCROLLINFO si;
				if (OverlayGrab(o, c, grab, si))
				{
					int len = (v ? c.bottom : c.right) - o->corner - 4;
					int glen = v ? grab.bottom - grab.top : grab.right - grab.left;
					int at = (v ? (short)HIWORD(lParam) : (short)LOWORD(lParam)) - o->dragOffset - 2;
					int range = si.nMax - si.nMin + 1, page = max(1, (int)si.nPage);
					int pos = si.nMin + (int)((long long)at * (range - page) / max(1, len - glen));
					OverlayScrollTo(o, max(si.nMin, min(pos, si.nMin + range - page)));
				}
				InvalidateRect(wnd, NULL, FALSE);
				UpdateWindow(wnd);
			}
			return 0;
		case WM_MOUSELEAVE:
			o->hot = false;
			InvalidateRect(wnd, NULL, FALSE);
			return 0;
		case WM_LBUTTONUP:
			if (o->drag)
				ReleaseCapture();
			return 0;
		case WM_CAPTURECHANGED:
			o->drag = false;
			InvalidateRect(wnd, NULL, FALSE);
			return 0;
		case WM_MOUSEWHEEL:
		case WM_MOUSEHWHEEL:
			return SendMessage(o->target, msg, wParam, lParam);
		}
		return DefWindowProc(wnd, msg, wParam, lParam);
	}
	inline HWND OverlayFor(HWND target, int bar)
	{
		HWND ov = (HWND)GetPropA(target, bar == SB_VERT ? "EqdOvV" : "EqdOvH");
		if (ov && IsWindow(ov))
			return ov;
		static ATOM atom = 0;
		if (!atom)
		{
			WNDCLASSA wc = {};
			wc.style = CS_DBLCLKS;
			wc.lpfnWndProc = OverlayProc;
			wc.hInstance = GetModuleHandle(NULL);
			wc.hCursor = LoadCursor(NULL, IDC_ARROW);
			wc.lpszClassName = "EqdSBOverlay";
			atom = RegisterClassA(&wc);
		}
		ov = CreateWindowExA(0, "EqdSBOverlay", "", WS_CHILD | WS_CLIPSIBLINGS, 0, 0, 0, 0,
			GetParent(target), NULL, GetModuleHandle(NULL), NULL);
		sbOverlay_t *o = new sbOverlay_t{};
		o->target = target;
		o->bar = bar;
		SetWindowLongPtr(ov, GWLP_USERDATA, (LONG_PTR)o);
		SetPropA(target, bar == SB_VERT ? "EqdOvV" : "EqdOvH", ov);
		return ov;
	}
	// puts the overlays where Windows' bars are now and cuts those out of the control; cheap when nothing changed
	inline void OverlaySync(HWND wnd)
	{
		if (GetPropA(wnd, "EqdOvBusy"))
			return;
		SetPropA(wnd, "EqdOvBusy", (HANDLE)1);
		RECT wr;
		GetWindowRect(wnd, &wr);
		const bool shown = IsWindowVisible(wnd) != 0;
		// where Windows' bars are: between the client area and our ring (GetScrollBarInfo gave listboxes wrong)
		RECT bars[2] = {};
		bool has[2] = {};
		{
			const LONG style = GetWindowLong(wnd, GWL_STYLE);
			RECT c;
			GetClientRect(wnd, &c);
			MapWindowPoints(wnd, NULL, (POINT*)&c, 2);	// screen
			RECT v = { c.right, c.top, wr.right - FieldRing, c.bottom };
			RECT h = { c.left, c.bottom, c.right, wr.bottom - FieldRing };
			has[0] = shown && (style & WS_VSCROLL) && v.right > v.left && v.bottom > v.top;
			has[1] = shown && (style & WS_HSCROLL) && h.right > h.left && h.bottom > h.top;
			bars[0] = v;
			bars[1] = h;
		}
		int corner = 0;
		if (has[0] && has[1])
		{	// the size box between them goes to the vertical one
			corner = bars[1].bottom - bars[1].top;
			bars[0].bottom += corner;
		}
		// the region: the window without the bars
		RECT cut[2];
		for (int i = 0; i < 2; i++)
		{
			cut[i] = has[i] ? bars[i] : RECT{};
			OffsetRect(&cut[i], -wr.left, -wr.top);
		}
		RECT *saved = (RECT*)GetPropA(wnd, "EqdOvCut");
		if (!saved)
		{
			saved = new RECT[3]{};
			SetPropA(wnd, "EqdOvCut", saved);
		}
		RECT size = { 0, 0, wr.right - wr.left, wr.bottom - wr.top };
		if (memcmp(&saved[0], &cut[0], sizeof(RECT)) || memcmp(&saved[1], &cut[1], sizeof(RECT)) || memcmp(&saved[2], &size, sizeof(RECT)))
		{
			saved[0] = cut[0];
			saved[1] = cut[1];
			saved[2] = size;
			if (has[0] || has[1])
			{
				HRGN rgn = CreateRectRgnIndirect(&size);
				for (int i = 0; i < 2; i++)
					if (has[i])
					{
						HRGN hole = CreateRectRgnIndirect(&cut[i]);
						CombineRgn(rgn, rgn, hole, RGN_DIFF);
						DeleteObject(hole);
					}
				SetWindowRgn(wnd, rgn, TRUE);
			}
			else
				SetWindowRgn(wnd, NULL, TRUE);
		}
		const int sb[2] = { SB_VERT, SB_HORZ };
		for (int i = 0; i < 2; i++)
		{
			HWND ov = (HWND)GetPropA(wnd, i ? "EqdOvH" : "EqdOvV");
			if (!has[i])
			{
				if (ov && IsWindowVisible(ov))
					ShowWindow(ov, SW_HIDE);
				continue;
			}
			ov = OverlayFor(wnd, sb[i]);
			sbOverlay_t *o = (sbOverlay_t*)GetWindowLongPtr(ov, GWLP_USERDATA);
			o->corner = i == 0 ? corner : 0;
			RECT r = bars[i];
			MapWindowPoints(NULL, GetParent(wnd), (POINT*)&r, 2);
			RECT cur;
			GetWindowRect(ov, &cur);
			MapWindowPoints(NULL, GetParent(wnd), (POINT*)&cur, 2);
			if (!EqualRect(&cur, &r) || !IsWindowVisible(ov))
				SetWindowPos(ov, HWND_TOP, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOACTIVATE | SWP_SHOWWINDOW);
			SCROLLINFO si = { sizeof(si), SIF_ALL };
			GetScrollInfo(wnd, sb[i], &si);
			if (si.nPos != o->last.nPos || si.nPage != o->last.nPage || si.nMax != o->last.nMax || si.nMin != o->last.nMin)
			{
				o->last = si;
				InvalidateRect(ov, NULL, FALSE);
				UpdateWindow(ov);
			}
		}
		RemovePropA(wnd, "EqdOvBusy");
	}

	// fields and lists: a rounded box of the field color round the control, in place of WS_BORDER's light line.
	// the frame is 2 px of non-client area, so the square client sits inside the rounded corners
	inline LRESULT FieldFrameMsg(HWND wnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR id);
	inline LRESULT CALLBACK FieldFrameProc(HWND wnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR id, DWORD_PTR)
	{
		if (msg == WM_NCDESTROY || !GetPropA(wnd, "EqdOverlay"))
			return FieldFrameMsg(wnd, msg, wParam, lParam, id);
		LRESULT res = FieldFrameMsg(wnd, msg, wParam, lParam, id);
		OverlaySync(wnd);	// Windows may have moved, shown or hidden its bars
		return res;
	}
	inline LRESULT FieldFrameMsg(HWND wnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR id)
	{
		const bool own = OwnBar(wnd);
		switch (msg)
		{
		case WM_NCDESTROY:
			RemovePropA(wnd, "EqdOwnVS");
			RemovePropA(wnd, "EqdOverlay");
			RemovePropA(wnd, "EqdOvV");
			RemovePropA(wnd, "EqdOvH");
			delete[] (RECT*)RemovePropA(wnd, "EqdOvCut");
			RemoveWindowSubclass(wnd, FieldFrameProc, id);
			break;
		case WM_NCCALCSIZE:
		{
			RECT *r = wParam ? &((NCCALCSIZE_PARAMS*)lParam)->rgrc[0] : (RECT*)lParam;
			InflateRect(r, -FieldRing, -FieldRing);
			if (own)
				r->right -= OwnBarW;
			return DefSubclassProc(wnd, msg, wParam, lParam);	// scrollbars inside the ring
		}
		case WM_STYLECHANGING:
			if (own && wParam == GWL_STYLE)	// keep Windows' scrollbar away
				((STYLESTRUCT*)lParam)->styleNew &= ~WS_VSCROLL;
			break;
		case WM_NCPAINT:
		{
			LRESULT res = DefSubclassProc(wnd, msg, wParam, lParam);	// scrollbars
			HDC dc = GetWindowDC(wnd);
			RECT w;
			GetWindowRect(wnd, &w);
			OffsetRect(&w, -w.left, -w.top);
			RECT in = w;
			InflateRect(&in, -FieldRing, -FieldRing);
			int saved = SaveDC(dc);
			ExcludeClipRect(dc, in.left, in.top, in.right, in.bottom);
			RoundFill(dc, w, Rounding, Field, Panel);
			RestoreDC(dc, saved);
			ReleaseDC(wnd, dc);
			if (own)
				PaintOwnBar(wnd);
			else
				PaintScrollbars(wnd);
			return res;
		}
		case WM_NCHITTEST:
			if (own)
			{
				POINT p = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
				RECT w, bar = OwnBarRect(wnd);
				GetWindowRect(wnd, &w);
				p.x -= w.left;
				p.y -= w.top;
				if (PtInRect(&bar, p))
					return HTVSCROLL;
			}
			break;
		case WM_NCLBUTTONDOWN:
		case WM_NCLBUTTONDBLCLK:
			if (own && wParam == HTVSCROLL)
			{	// on the grab: drag it; above or below it: a page
				POINT p = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
				RECT w, grab;
				GetWindowRect(wnd, &w);
				p.x -= w.left;
				p.y -= w.top;
				ownScroll_t s;
				if (OwnGrab(wnd, grab, s))
				{
					if (p.y >= grab.top && p.y < grab.bottom)
					{
						ownDragWnd = wnd;
						ownDragOffset = p.y - grab.top;
						SetCapture(wnd);
					}
					else
						OwnScrollTo(wnd, s.first + (p.y < grab.top ? -s.visible : s.visible));
				}
				PaintOwnBar(wnd);
				return 0;
			}
			break;
		case WM_MOUSEMOVE:
			if (own && ownDragWnd == wnd)
			{
				POINT p = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
				ClientToScreen(wnd, &p);
				RECT w;
				GetWindowRect(wnd, &w);
				OwnDragTo(wnd, p.y - w.top);
				PaintOwnBar(wnd);
				return 0;
			}
			break;
		case WM_LBUTTONUP:
			if (own && ownDragWnd == wnd)
			{
				ReleaseCapture();
				return 0;
			}
			break;
		case WM_CAPTURECHANGED:
			if (ownDragWnd == wnd)
			{
				ownDragWnd = NULL;
				PaintOwnBar(wnd);
			}
			break;
		case WM_MOUSEWHEEL:
			if (own)
			{
				UINT lines = 3;
				SystemParametersInfoA(SPI_GETWHEELSCROLLLINES, 0, &lines, 0);
				ownScroll_t s;
				if (OwnScrollInfo(wnd, s))
				{
					int notches = GET_WHEEL_DELTA_WPARAM(wParam) / WHEEL_DELTA;
					int step = lines == WHEEL_PAGESCROLL ? s.visible : (int)lines;
					OwnScrollTo(wnd, s.first - notches * step);
				}
				PaintOwnBar(wnd);
				return 0;
			}
			break;
		}
		switch (msg)
		{
		// these can scroll (or Windows draws its scrollbar straight away on them): show where it is now
		case WM_PAINT: case WM_VSCROLL: case WM_HSCROLL: case WM_MOUSEWHEEL: case WM_MOUSEHWHEEL:
		case WM_KEYDOWN: case WM_KEYUP: case WM_CHAR: case WM_SIZE: case WM_SETTEXT: case WM_TIMER:
		case WM_NCMOUSEMOVE: case WM_NCMOUSELEAVE: case WM_NCLBUTTONDOWN: case WM_NCLBUTTONUP: case WM_NCLBUTTONDBLCLK:
		case WM_LBUTTONUP: case WM_MOUSELEAVE: case WM_CAPTURECHANGED:
		case EM_REPLACESEL: case EM_SCROLLCARET: case EM_LINESCROLL: case EM_SCROLL: case EM_SETSEL:
		case LB_SETTOPINDEX: case LB_SETCURSEL: case LB_RESETCONTENT: case LB_DELETESTRING: case LB_ADDSTRING: case LB_INSERTSTRING:
		{
			LRESULT res = DefSubclassProc(wnd, msg, wParam, lParam);
			if (own)
				PaintOwnBar(wnd);
			else
				PaintScrollbars(wnd);
			return res;
		}
		case WM_MOUSEMOVE:
		{	// dragging a selection can scroll
			LRESULT res = DefSubclassProc(wnd, msg, wParam, lParam);
			if (wParam & MK_LBUTTON)
			{
				if (own)
					PaintOwnBar(wnd);
				else
					PaintScrollbars(wnd);
			}
			return res;
		}
		}
		return DefSubclassProc(wnd, msg, wParam, lParam);
	}
	inline void FieldFrame(HWND wnd)
	{
		SetWindowLong(wnd, GWL_EXSTYLE, GetWindowLong(wnd, GWL_EXSTYLE) & ~(WS_EX_CLIENTEDGE | WS_EX_STATICEDGE));
		LONG style = GetWindowLong(wnd, GWL_STYLE) & ~WS_BORDER;
		char cls[16] = "";
		GetClassNameA(wnd, cls, sizeof(cls));
		// (an empty listbox has already dropped WS_VSCROLL, so go by the class too)
		if ((style & (WS_VSCROLL | WS_HSCROLL)) || !_stricmp(cls, "ListBox") || (!_stricmp(cls, "Edit") && (style & ES_MULTILINE))
			|| !_stricmp(cls, "SysTreeView32") || !_stricmp(cls, "SysListView32"))
		{	// Windows' bars cut away, ours on top (see OverlaySync); never drawn over our bars
			SetPropA(wnd, "EqdOverlay", (HANDLE)1);
			style |= WS_CLIPSIBLINGS;
		}
		SetWindowLong(wnd, GWL_STYLE, style);
		SetWindowSubclass(wnd, FieldFrameProc, 0xFF0, 0);
		SetWindowPos(wnd, 0, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
		if (GetPropA(wnd, "EqdOverlay"))
			OverlaySync(wnd);
	}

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
				// under the mouse: a thin rounded orange outline. a filled box showed the icons' edges, which
				// are blended into the toolbar color, as a dark square inside it
				Fill(cd->nmcd.hdc, cd->nmcd.rc, Panel);
				if (hot)
				{
					RECT o = cd->nmcd.rc;
					InflateRect(&o, -1, -1);
					RoundFill(cd->nmcd.hdc, o, 4, Accent, Panel);
					InflateRect(&o, -1, -1);
					RoundFill(cd->nmcd.hdc, o, 3, Panel, Accent);
				}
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
				// fields within a part are tab separated: draw each with a thin divider between
				for (const char *seg = text;;)
				{
					const char *tab = strchr(seg, '\t');
					int len = tab ? (int)(tab - seg) : -1;
					RECT tr = r;
					DrawTextA(dc, seg, len, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
					if (!tab)
						break;
					SIZE sz;
					GetTextExtentPoint32A(dc, seg, len, &sz);
					r.left += sz.cx + 8;
					if (r.left >= r.right)
						break;
					RECT div = { r.left, r.top + 4, r.left + 1, r.bottom - 3 };
					Fill(dc, div, Hot);
					r.left += 9;
					seg = tab + 1;
				}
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
		// like ImGui's: a rounded box (a circle for radio buttons) of the field color, no outline
		const COLORREF boxFill = (push & BST_PUSHED) ? Hot : Field;
		if (radio)
		{
			RoundFill(dc, box, size / 2 + 1, boxFill, Panel);
			if (state == BST_CHECKED)
			{
				RECT dot = { box.left + 4, box.top + 4, box.right - 4, box.bottom - 4 };
				RoundFill(dc, dot, size, enabled ? Check : ink, boxFill);
			}
		}
		else
			RoundFill(dc, box, Rounding, boxFill, Panel);
		if (!radio && state == BST_CHECKED)
		{
			HPEN pen = CreatePen(PS_SOLID, 2, enabled ? Check : ink);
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
			RoundFill(dc, mark, Rounding / 2, enabled ? Check : ink, boxFill);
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
		if (!text[0])
		{	// an unnamed group box only framed a few fields: no line, like ImGui (draws nothing: the labels may sit under it)
			return;
		}
		HGDIOBJ oldFont = SelectObject(dc, (HFONT)SendMessage(wnd, WM_GETFONT, 0, 0));
		SIZE s = { 0, 0 };
		GetTextExtentPoint32A(dc, text, (int)strlen(text), &s);
		RECT frame = { r.left, r.top + s.cy / 2, r.right, r.bottom };
		RoundFrame(dc, frame, Rounding, Edge, Panel);	// a quiet rounded line, like ImGui's child borders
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
		RoundFill(dc, r, Rounding, Field, Panel);	// like ImGui's combo: rounded, no outline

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
		RoundFill(dc, r, Rounding, Button, Panel, false, true);	// the field's rounded end
		RECT line = { r.left, mid, r.right, mid + 1 };
		Fill(dc, line, Panel);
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
	// inline autocomplete: grey completion after the caret, Tab / Right accepts. the provider returns
	// the full name that starts with the typed text (false = none)
	typedef bool (*SuggestFn)(const std::string &typed, std::string &full);
	inline bool SearchGhost(HWND wnd, SuggestFn fn, std::string &typed, std::string &rest)
	{
		if (!fn)
			return false;
		int len = GetWindowTextLengthA(wnd);
		DWORD a = 0, b = 0;
		SendMessage(wnd, EM_GETSEL, (WPARAM)&a, (LPARAM)&b);
		if (len <= 0 || len > 60 || (int)a != len || (int)b != len)
			return false;
		char buf[64] = "";
		GetWindowTextA(wnd, buf, sizeof(buf));
		typed = buf;
		std::string full;
		if (!fn(typed, full) || full.size() <= typed.size())
			return false;
		rest = full.substr(typed.size());
		return true;
	}
	inline LRESULT CALLBACK SearchBoxProc(HWND wnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR id, DWORD_PTR ref)
	{
		SuggestFn fn = (SuggestFn)ref;
		if (msg == WM_NCDESTROY)
			RemoveWindowSubclass(wnd, SearchBoxProc, id);
		if (fn)
		{
			std::string typed, rest;
			if (msg == WM_GETDLGCODE && SearchGhost(wnd, fn, typed, rest))
				return DefSubclassProc(wnd, msg, wParam, lParam) | DLGC_WANTTAB;
			if ((msg == WM_KEYDOWN && (wParam == VK_TAB || wParam == VK_RIGHT)) && SearchGhost(wnd, fn, typed, rest))
			{
				SetWindowTextA(wnd, (typed + rest).c_str());
				SendMessage(wnd, EM_SETSEL, 10000, 10000);
				return 0;
			}
			if (msg == WM_CHAR && wParam == VK_TAB)
				return 0;	// no beep
		}
		LRESULT r = DefSubclassProc(wnd, msg, wParam, lParam);
		if (fn && (msg == WM_CHAR || msg == WM_KEYUP || msg == WM_LBUTTONUP || msg == WM_SETTEXT || msg == WM_KILLFOCUS))
			InvalidateRect(wnd, NULL, TRUE);	// the ghost follows the text and caret
		if (msg == WM_PAINT || msg == WM_ERASEBKGND || msg == WM_SETFOCUS || msg == WM_KILLFOCUS || msg == WM_SIZE)
		{
			RECT c;
			GetClientRect(wnd, &c);
			HDC dc = GetDC(wnd);
			DrawMagnifier(dc, 4, (c.bottom - 16) / 2, Field, RGB(150, 152, 155));
			std::string typed, rest;
			if (msg == WM_PAINT && GetFocus() == wnd && SearchGhost(wnd, fn, typed, rest))
			{
				LRESULT pos = SendMessage(wnd, EM_POSFROMCHAR, (WPARAM)typed.size(), 0);
				int x = (short)LOWORD(pos), y = (short)HIWORD(pos);
				HGDIOBJ old = SelectObject(dc, (HFONT)SendMessage(wnd, WM_GETFONT, 0, 0));
				SetBkMode(dc, TRANSPARENT);
				SetTextColor(dc, RGB(100, 103, 108));
				IntersectClipRect(dc, 0, 0, c.right - 2, c.bottom);
				TextOutA(dc, x, y, rest.c_str(), (int)rest.size());
				SelectObject(dc, old);
			}
			ReleaseDC(wnd, dc);
		}
		return r;
	}
	// themed edit (one border, field colors from the parent's WM_CTLCOLOREDIT) with the magnifier
	inline void SearchBox(HWND edit, const wchar_t *cue = L"Search...", SuggestFn suggest = nullptr)
	{
		SendMessage(edit, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(24, 2));
		if (cue)
			SendMessageW(edit, 0x1501 /*EM_SETCUEBANNER*/, TRUE, (LPARAM)cue);
		SetWindowSubclass(edit, SearchBoxProc, 7, (DWORD_PTR)suggest);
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

	// a dropdown's entries as the dark popup menu (like the ImGui panels' dropdowns) in place of
	// Windows' list with its blue selection. the parent gets the same notifications a pick in the list sends
	inline bool ComboMenu(HWND combo)
	{
		LONG style = GetWindowLong(combo, GWL_STYLE);
		if ((style & (CBS_OWNERDRAWFIXED | CBS_OWNERDRAWVARIABLE)) && !(style & CBS_HASSTRINGS))
			return false;	// items drawn by the owner: no text for a menu
		int n = (int)SendMessage(combo, CB_GETCOUNT, 0, 0), cur = (int)SendMessage(combo, CB_GETCURSEL, 0, 0);
		if (n <= 0)
			return true;
		HWND parent = GetParent(combo);
		int id = GetDlgCtrlID(combo);
		SendMessage(parent, WM_COMMAND, MAKEWPARAM(id, CBN_DROPDOWN), (LPARAM)combo);
		HMENU menu = CreatePopupMenu();
		for (int i = 0; i < n; i++)
		{
			char text[256] = "";
			if (SendMessageA(combo, CB_GETLBTEXTLEN, i, 0) < (LRESULT)sizeof(text))
				SendMessageA(combo, CB_GETLBTEXT, i, (LPARAM)text);
			// a menu breaks into columns past the screen's height on its own
			AppendMenuA(menu, MF_STRING | (i == cur ? MF_CHECKED : 0), 1 + i, text);
		}
		RECT r;
		GetWindowRect(combo, &r);
		SetFocus(combo);
		int pick = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN, r.left, r.bottom, 0, parent, NULL);
		DestroyMenu(menu);
		if (pick > 0)
		{
			SendMessage(combo, CB_SETCURSEL, pick - 1, 0);
			SendMessage(parent, WM_COMMAND, MAKEWPARAM(id, CBN_SELENDOK), (LPARAM)combo);
			if (pick - 1 != cur)
				SendMessage(parent, WM_COMMAND, MAKEWPARAM(id, CBN_SELCHANGE), (LPARAM)combo);
		}
		else
			SendMessage(parent, WM_COMMAND, MAKEWPARAM(id, CBN_SELENDCANCEL), (LPARAM)combo);
		SendMessage(parent, WM_COMMAND, MAKEWPARAM(id, CBN_CLOSEUP), (LPARAM)combo);
		InvalidateRect(combo, NULL, FALSE);
		return true;
	}
	inline LRESULT CALLBACK ComboMenuProc(HWND wnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR id, DWORD_PTR)
	{
		switch (msg)
		{
		case WM_NCDESTROY:
			RemoveWindowSubclass(wnd, ComboMenuProc, id);
			break;
		case WM_LBUTTONDOWN:
		case WM_LBUTTONDBLCLK:
		{
			if (!IsWindowEnabled(wnd))
				break;
			if ((GetWindowLong(wnd, GWL_STYLE) & 3) == CBS_DROPDOWN)
			{	// an editable one: only its arrow opens the menu, the text box stays a text box
				COMBOBOXINFO info = { sizeof(info) };
				POINT p = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
				if (!GetComboBoxInfo(wnd, &info) || !PtInRect(&info.rcButton, p))
					break;
			}
			if (ComboMenu(wnd))
				return 0;
			break;
		}
		case WM_KEYDOWN:
			if (wParam == VK_F4 && ComboMenu(wnd))
				return 0;
			break;
		case WM_SYSKEYDOWN:
			if ((wParam == VK_DOWN || wParam == VK_UP) && ComboMenu(wnd))
				return 0;
			break;
		case CB_SHOWDROPDOWN:
			if (wParam && ComboMenu(wnd))
				return TRUE;
			break;
		}
		return DefSubclassProc(wnd, msg, wParam, lParam);
	}

	//	dialogs
	inline BOOL CALLBACK DarkChild(HWND child, LPARAM)
	{
		char cls[32], parent[32] = "";
		GetClassNameA(child, cls, sizeof(cls));
		GetClassNameA(GetParent(child), parent, sizeof(parent));
		if (!_stricmp(parent, "ComboBox") || !_stricmp(parent, "SysListView32"))
			return TRUE;	// parts of another control
		if (GetPropA(child, "EqdNoTheme"))
			return TRUE;	// draws itself (an ImGui text view)
		LONG style = GetWindowLong(child, GWL_STYLE);
		if (!_stricmp(cls, "Edit") && (style & ES_MULTILINE) && (style & ES_READONLY) && TextViewHook
			&& !(GetWindowLong(GetParent(child), GWL_STYLE) & WS_CHILD))
		{	// read-only text in a dialog (Key/Mouse Commands, About): an ImGui view over it, which scrolls without flicker
			if (!GetPropA(child, "EqdTextView"))
			{
				HWND view = TextViewHook(child);
				if (view)
				{
					SetPropA(child, "EqdTextView", view);
					ShowWindow(child, SW_HIDE);
				}
			}
			if (GetPropA(child, "EqdTextView"))
				return TRUE;
		}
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
			SetWindowSubclass(child, ComboMenuProc, 0xC0B, 0);	// opens as the dark menu
		}
		else
		{
			SetWindowTheme(child, L"DarkMode_Explorer", NULL);	// dark scrollbars
			if (!_stricmp(cls, "Static"))
			{	// labels get no border, not even the sunken one some dialogs give their notes
				LONG type = style & SS_TYPEMASK;
				if (type == SS_LEFT || type == SS_CENTER || type == SS_RIGHT || type == SS_LEFTNOWORDWRAP || type == SS_SIMPLE)
				{
					SetWindowLong(child, GWL_STYLE, style & ~(WS_BORDER | SS_SUNKEN));
					SetWindowLong(child, GWL_EXSTYLE, GetWindowLong(child, GWL_EXSTYLE) & ~(WS_EX_CLIENTEDGE | WS_EX_STATICEDGE));
					SetWindowPos(child, 0, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
				}
				return TRUE;
			}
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
			FieldFrame(child);	// rounded, no light outline: like the ImGui fields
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
		case WM_NOTIFY:
		{	// tree and list views: the selected row in the theme's colour, not Windows' blue
			NMHDR *nm = (NMHDR*)lParam;
			if (nm->code != NM_CUSTOMDRAW)
				return false;
			char cls[32] = "";
			GetClassNameA(nm->hwndFrom, cls, sizeof(cls));
			const bool tree = !_stricmp(cls, "SysTreeView32");
			if (!tree && _stricmp(cls, "SysListView32"))
				return false;
			NMCUSTOMDRAW *cd = (NMCUSTOMDRAW*)lParam;
			LRESULT r = CDRF_DODEFAULT;
			if (cd->dwDrawStage == CDDS_PREPAINT)
				r = CDRF_NOTIFYITEMDRAW;
			else if (cd->dwDrawStage == CDDS_ITEMPREPAINT)
			{
				bool selected;
				if (tree)
					selected = (cd->uItemState & CDIS_SELECTED) != 0;
				else	// a list view's uItemState can say selected for rows that aren't
					selected = ListView_GetItemState(nm->hwndFrom, (int)cd->dwItemSpec, LVIS_SELECTED) != 0;
				cd->uItemState &= ~(CDIS_SELECTED | CDIS_FOCUS);
				COLORREF &fg = tree ? ((NMTVCUSTOMDRAW*)lParam)->clrText : ((NMLVCUSTOMDRAW*)lParam)->clrText;
				COLORREF &bk = tree ? ((NMTVCUSTOMDRAW*)lParam)->clrTextBk : ((NMLVCUSTOMDRAW*)lParam)->clrTextBk;
				fg = Text;
				bk = selected ? Select : Field;
			}
			SetWindowLongPtr(dlg, DWLP_MSGRESULT, r);
			result = TRUE;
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
			RoundFill(dis->hDC, dis->rcItem, Rounding, (dis->itemState & ODS_SELECTED) ? Hot : Button, Panel);	// like ImGui's buttons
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
			SetWindowTextA(dlg, mb->caption ? mb->caption : "SlipgateEd");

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
			Fill(dc, footer, Panel);	// one colour, like the ImGui popups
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
