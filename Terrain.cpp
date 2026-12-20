//==============================
//	Terrain.cpp
//==============================
// the height field is value noise on a grid of points (ported from the Quarry web tool). every
// cell is one brush if its four corners are flat, otherwise two wedges split along the gentler
// diagonal; a triangle is always flat, so every brush is convex and valid

#include "pre.h"
#include "qe3.h"
#include "map.h"
#include "select.h"
#include "face.h"
#include "brush.h"
#include "entity.h"
#include "Command.h"
#include "CmdAddRemove.h"
#include "CmdCompound.h"
#include "CmdDelete.h"
#include "Groups.h"
#include "Theme.h"
#include "Window.h"
#include "Log.h"
#include "ExtCmd.h"
#include "Terrain.h"
#include <commctrl.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <climits>
#include <numeric>
#include <vector>

bool Terrain::active = false;

namespace
{
	enum { ID_CELL = 4401, ID_HEIGHT, ID_BASE, ID_SNAP, ID_BRUSH, ID_STR, ID_FLAT, ID_HIDE, ID_GRID, ID_RELOAD, ID_FIT, ID_RANDOM, ID_FLATTEN, ID_INFO, ID_HINT, ID_CANVAS,
		ID_T_RAISE, ID_T_LOWER, ID_T_FLATTEN, ID_T_SMOOTH, ID_T_ROUGH, ID_SPIN = 100 };

	HWND g_dlg = NULL, g_canvas = NULL;
	bool ready = false, setting = false;

	// settings, kept between uses in a session
	int cell = 32, relief = 64, baseThick = 16, snap = 8, brushR = 8, strength = 10, tool = ID_T_RAISE, seed = 1;
	bool flatEdge = false, showGrid = true, hideSrc = true;
	std::vector<Brush*> hiddenSrc;	// the source brushes hidden while the panel is open
	bool editing = false;			// an existing terrain group is being changed

	// the area, taken from the selected brushes
	float ox, oy, oz, areaW, areaL, areaH;
	int nx, ny;
	std::vector<float> hm;			// 0..1 per point, (nx+1) * (ny+1), row j = y
	int brushCount = 0;
	std::string info;
	bool refused = false;
	Face *texSrc = nullptr;
	float flattenTo = 0;
	const int kCvW = 560, kCvH = 470;	// the height map's fixed size
	int cvW = kCvW, cvH = kCvH;
	float zoom = 1, panX = 0, panY = 0;	// the view of the height map
	bool panning = false;
	POINT panLast = { 0, 0 };
	POINT hover = { -1, -1 };
	bool painting = false;
	bool imgDirty = true;
	std::vector<uint32_t> img;
	int paintBtn = 0;				// 1 left, 2 right
	DWORD lastTick = 0;

	// ---- the noise ----
	float Rnd(int x, int y, int s)
	{
		uint32_t n = (uint32_t)x * 374761393u ^ (uint32_t)y * 668265263u ^ (uint32_t)s * 1442695041u;
		n = (n ^ (n >> 13)) * 1274126177u;
		return (float)((n ^ (n >> 16)) / 4294967295.0);
	}
	float Smooth(float t) { return t * t * (3 - 2 * t); }
	float Layer(float x, float y, int s)
	{
		int x0 = (int)std::floor(x), y0 = (int)std::floor(y);
		float fx = Smooth(x - x0), fy = Smooth(y - y0);
		float a = Rnd(x0, y0, s), b = Rnd(x0 + 1, y0, s), c = Rnd(x0, y0 + 1, s), d = Rnd(x0 + 1, y0 + 1, s);
		return a + (b - a) * fx + (c - a) * fy + (a - b - c + d) * fx * fy;
	}
	void MakeNoise(int w, int h, int sd, std::vector<float> &out)
	{
		out.assign((size_t)w * h, 0.0f);
		float lo = 1e30f, hi = -1e30f;
		for (int j = 0; j < h; j++)
			for (int i = 0; i < w; i++)
			{
				float v = 0, amp = 1, f = 0.22f;
				for (int o = 0; o < 4; o++)
				{
					v += amp * Layer(i * f + 7.3f, j * f + 3.1f, sd * 31 + o);
					amp *= 0.5f;
					f *= 2;
				}
				out[(size_t)j * w + i] = v;
				lo = std::min(lo, v);
				hi = std::max(hi, v);
			}
		for (float &v : out)
			v = hi > lo ? (v - lo) / (hi - lo) : 0.0f;
	}

	// height of a point above the floor, in whole snap steps (with the base under it)
	int HeightAt(int i, int j)
	{
		const int g = std::max(1, snap);
		if (flatEdge && (i == 0 || j == 0 || i == nx || j == ny))
			return baseThick;
		float v = std::max(0.0f, std::min(1.0f, hm[(size_t)j * (nx + 1) + i]));
		return baseThick + (int)std::lround(v * relief / g) * g;
	}

	vec3 TopPt(int i, int j) { return vec3(ox + i * cell, oy + j * cell, oz + HeightAt(i, j)); }

	// the cells' pieces: each is a list of grid corners (i,j)
	typedef std::vector<std::pair<int, int>> Piece;
	void CellPieces(int i, int j, std::vector<Piece> &out)
	{
		const int a = HeightAt(i, j), b = HeightAt(i + 1, j), c = HeightAt(i + 1, j + 1), d = HeightAt(i, j + 1);
		if (a + c == b + d)
			out.push_back({ { i, j }, { i + 1, j }, { i + 1, j + 1 }, { i, j + 1 } });
		else if (std::abs(a - c) <= std::abs(b - d))
		{
			out.push_back({ { i, j }, { i + 1, j }, { i + 1, j + 1 } });
			out.push_back({ { i, j }, { i + 1, j + 1 }, { i, j + 1 } });
		}
		else
		{
			out.push_back({ { i, j }, { i + 1, j }, { i, j + 1 } });
			out.push_back({ { i + 1, j }, { i + 1, j + 1 }, { i, j + 1 } });
		}
	}

	// bilinear resample of the painted heights when the cell size changes the grid
	void Resample(int nw, int nh)
	{
		const int w = nx + 1, h = ny + 1;
		std::vector<float> out((size_t)nw * nh);
		for (int j = 0; j < nh; j++)
			for (int i = 0; i < nw; i++)
			{
				float x = nw > 1 ? i * (w - 1) / (float)(nw - 1) : 0, y = nh > 1 ? j * (h - 1) / (float)(nh - 1) : 0;
				int x0 = std::min(w - 1, (int)x), y0 = std::min(h - 1, (int)y), x1 = std::min(w - 1, x0 + 1), y1 = std::min(h - 1, y0 + 1);
				float fx = x - x0, fy = y - y0;
				auto g = [&](int a, int b) { return hm[(size_t)b * w + a]; };
				out[(size_t)j * nw + i] = g(x0, y0) * (1 - fx) * (1 - fy) + g(x1, y0) * fx * (1 - fy) + g(x0, y1) * (1 - fx) * fy + g(x1, y1) * fx * fy;
			}
		hm.swap(out);
	}

	// the grid for the current cell size; keeps the painting
	void Compute()
	{
		refused = false;
		cell = std::max(8, std::min(512, cell));
		const int nnx = std::max(1, (int)std::lround(areaW / cell)), nny = std::max(1, (int)std::lround(areaL / cell));
		if (hm.size() != (size_t)(nx + 1) * (ny + 1) || nx < 1 || ny < 1)
			MakeNoise(nnx + 1, nny + 1, seed, hm);
		else if (nnx != nx || nny != ny)
			Resample(nnx + 1, nny + 1);
		nx = nnx;
		ny = nny;
		long n = 0;
		std::vector<Piece> tmp;
		for (int j = 0; j < ny; j++)
			for (int i = 0; i < nx; i++)
			{
				tmp.clear();
				CellPieces(i, j, tmp);
				n += (long)tmp.size();
			}
		brushCount = (int)n;
		char b[160];
		snprintf(b, sizeof b, "%d x %d cells, %d brushes", nx, ny, brushCount);
		info = b;
		if (brushCount > 4000)
		{
			info += ": too many, use a bigger cell";
			refused = true;
		}
		else if (brushCount > 1500)
			info += ": a lot, a bigger cell makes fewer";
	}

	// one brush tick at a point (grid units), after Quarry's paint tools. dt is in seconds, so the
	// speed does not depend on how fast the mouse sends events
	void Stroke(float px, float py, float dt)
	{
		const int w = nx + 1, h = ny + 1;
		const float R = brushR * 0.25f, S = strength * dt;
		const std::vector<float> src = hm;
		for (int j = std::max(0, (int)std::floor(py - R)); j <= std::min(h - 1, (int)std::ceil(py + R)); j++)
			for (int i = std::max(0, (int)std::floor(px - R)); i <= std::min(w - 1, (int)std::ceil(px + R)); i++)
			{
				const float d = std::hypot(i - px, j - py);
				if (d > R)
					continue;
				const float f = 1 - d / R;
				float v = src[(size_t)j * w + i];
				switch (tool)
				{
				case ID_T_RAISE: v += 0.05f * S * f; break;		// strength 10 = half the height a second, 20 = all of it
				case ID_T_LOWER: v -= 0.05f * S * f; break;
				case ID_T_FLATTEN: v += (flattenTo - v) * std::min(1.0f, 0.5f * S * f); break;
				case ID_T_SMOOTH:
				{
					float sum = 0; int n = 0;
					for (int b = -1; b <= 1; b++)
						for (int a = -1; a <= 1; a++)
						{
							int x = i + a, y = j + b;
							if (x >= 0 && y >= 0 && x < w && y < h) { sum += src[(size_t)y * w + x]; n++; }
						}
					v += (sum / n - v) * std::min(1.0f, 0.6f * S * f);
					break;
				}
				case ID_T_ROUGH: v += ((rand() / (float)RAND_MAX) - 0.5f) * 0.1f * S * f; break;
				}
				hm[(size_t)j * w + i] = std::max(0.0f, std::min(1.0f, v));
			}
	}

	// the height map's view: pixels per cell and where the map's top-left corner sits, from zoom and pan
	float ViewPPC()
	{
		const float fit = std::min((cvW - 24) / std::max(1.0f, (float)(nx * cell)), (cvH - 24) / std::max(1.0f, (float)(ny * cell)));
		return fit * zoom * cell;
	}
	void ViewOrigin(float ppc, float &x0, float &y0)
	{
		x0 = (cvW - nx * ppc) * 0.5f + panX;
		y0 = (cvH - ny * ppc) * 0.5f + panY;
	}
	// canvas pixel -> grid point (the map's y runs up the canvas)
	void CanvasToGrid(float x, float y, float &px, float &py)
	{
		const float ppc = ViewPPC();
		float x0, y0;
		ViewOrigin(ppc, x0, y0);
		px = (x - x0) / ppc;
		py = ny - (y - y0) / ppc;
	}

	// ---- brushes ----
	void MakeFace(Brush *b, const vec3 &c0, const vec3 &faceMid, vec3 p0, vec3 p1, vec3 p2, int tag, bool top)
	{
		vec3 n = glm::cross(p0 - p1, p2 - p1);
		if (glm::dot(n, faceMid - c0) < 0)
			std::swap(p0, p2);
		Face *f = new Face(b, texSrc);
		f->plane.FromPoints(p0, p1, p2);
		f->texdef.shift[0] = f->texdef.shift[1] = 0;
		f->texdef.rotate = 0;
		if (tag)
		{
			auto it = Textures::texMap.find("skip");
			if (it != Textures::texMap.end())
				f->texdef.Set(it->second);
		}
		f->texdef.valve = false;
		f->NormalizeProjection();
		if (top && g_map.valve220 && f->plane.normal[2] >= 0.35)
		{	// the surface texture lies on flat from above, so it runs unbroken across pieces
			f->texdef.valve = true;
			f->texdef.axis[0] = dvec3(1, 0, 0);
			f->texdef.axis[1] = dvec3(0, -1, 0);
		}
	}

	Brush *MakePiece(const Piece &pc)
	{
		const int m = (int)pc.size();
		std::vector<vec3> top(m), bot(m);
		vec3 c0(0);
		for (int k = 0; k < m; k++)
		{
			top[k] = TopPt(pc[k].first, pc[k].second);
			bot[k] = vec3(top[k].x, top[k].y, oz);
			c0 += top[k] + bot[k];
		}
		c0 /= (float)(2 * m);
		const float x1 = ox + nx * cell, y1 = oy + ny * cell;

		Brush *b = new Brush();
		b->owner = g_map.world;
		MakeFace(b, c0, (top[0] + top[1] + top[2]) / 3.0f, top[0], top[1], top[2], 0, true);
		MakeFace(b, c0, (bot[0] + bot[1] + bot[2]) / 3.0f, bot[0], bot[1], bot[2], 1, false);
		for (int k = 0; k < m; k++)
		{
			const int k2 = (k + 1) % m;
			const vec3 &a = top[k], &bb = top[k2], &c = bot[k2];
			const vec3 mid = (top[k] + top[k2] + bot[k] + bot[k2]) * 0.25f;
			MakeFace(b, c0, mid, a, bb, c, 1, false);
		}
		if (!b->Build())
		{
			delete b;
			return nullptr;
		}
		return b;
	}

	class CmdTerrain : public Command
	{
	public:
		CmdTerrain(std::vector<Brush*> &made) : Command("Terrain")
		{
			selectOnDo = true;
			modifiesSelection = true;
			for (Brush *b : made)
				cmdAR.AddedBrush(b);
			state = LIVE;
		}
	private:
		CmdAddRemove cmdAR;
		void Do_Impl() { cmdAR.Do(); }
		void Undo_Impl() { cmdAR.Undo(); }
		void Redo_Impl() { cmdAR.Redo(); }
		void Sel_Impl() { if (state == DONE) cmdAR.Select(); }
	};

	void BuildIt(HWND dlg);

	// hiding the source brushes while the terrain is worked on. hidden brushes drop out of the selection,
	// so they are remembered here and put back (and selected again) on Close, Build and Reload
	std::vector<Brush*> TakeHidden()
	{	// clears the flag on the ones that still exist; returns them
		std::vector<Brush*> found;
		if (hiddenSrc.empty())
			return found;
		Brush *lists[2] = { &g_brSelectedBrushes, &g_map.brActive };
		for (Brush *l : lists)
			for (Brush *b = l->Next(); b && b != l; b = b->Next())
				if (std::find(hiddenSrc.begin(), hiddenSrc.end(), b) != hiddenSrc.end())
				{
					b->showFlags &= ~BFL_HIDDEN;
					found.push_back(b);
				}
		hiddenSrc.clear();
		return found;
	}
	void ReselectHidden()
	{
		std::vector<Brush*> back = TakeHidden();
		for (Brush *b : back)
			if (!Selection::IsBrushSelected(b))
				Selection::SelectBrush(b);
		WndMain_UpdateWindows(W_SCENE | W_TARGETGRAPH);
	}
	void ApplyHide(bool on)
	{
		ReselectHidden();
		if (on)
		{
			for (Brush *b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = b->Next())
				if (!b->IsHidden())
				{
					b->showFlags |= BFL_HIDDEN;
					hiddenSrc.push_back(b);
				}
			Selection::DeselectFiltered();
			Selection::HandleChange();
		}
		WndMain_UpdateWindows(W_SCENE | W_TARGETGRAPH);
	}

	// the size-giving brushes' own bounds (the selection's cached ones go stale while a brush is dragged):
	// the selected ones, or the hidden ones when the brush is hidden
	bool SelectionBounds(vec3 &mn, vec3 &mx)
	{
		bool any = false;
		auto add = [&](Brush *b) {
			if (!any) { mn = b->mins; mx = b->maxs; any = true; }
			else { mn = glm::min(mn, b->mins); mx = glm::max(mx, b->maxs); }
		};
		for (Brush *b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = b->Next())
			add(b);
		if (!any && !hiddenSrc.empty())
			for (Brush *b = g_map.brActive.Next(); b != &g_map.brActive; b = b->Next())
				if (std::find(hiddenSrc.begin(), hiddenSrc.end(), b) != hiddenSrc.end())
					add(b);
		return any;
	}

	// ---- the height map canvas ----
	void ResetView() { zoom = 1; panX = panY = 0; imgDirty = true; }

	void ZoomAt(float x, float y, int notches)
	{	// the point under the cursor stays under the cursor
		float gx, gy;
		CanvasToGrid(x, y, gx, gy);
		zoom = std::max(0.5f, std::min(32.0f, zoom * std::pow(1.25f, (float)notches)));
		const float ppc = ViewPPC();
		float x0, y0;
		ViewOrigin(ppc, x0, y0);
		panX += x - (x0 + gx * ppc);
		panY += y - (y0 + (ny - gy) * ppc);
		imgDirty = true;
	}

	LRESULT CALLBACK CanvasProc(HWND wnd, UINT msg, WPARAM wParam, LPARAM lParam)
	{
		switch (msg)
		{
		case WM_PAINT:
		{
			PAINTSTRUCT ps;
			HDC wdc = BeginPaint(wnd, &ps);
			if (hm.size() == (size_t)(nx + 1) * (ny + 1))
			{
				// drawn off screen and copied once, so nothing flickers while the cursor moves
				HDC dc = CreateCompatibleDC(wdc);
				HBITMAP bmp = CreateCompatibleBitmap(wdc, cvW, cvH);
				HGDIOBJ obmp = SelectObject(dc, bmp);
				BITMAPINFO bi = {};
				bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
				bi.bmiHeader.biWidth = cvW;
				bi.bmiHeader.biHeight = -cvH;
				bi.bmiHeader.biPlanes = 1;
				bi.bmiHeader.biBitCount = 32;
				const float ppc = ViewPPC();
				float x0, y0;
				ViewOrigin(ppc, x0, y0);
				if (imgDirty || img.size() != (size_t)cvW * cvH)
				{
					img.assign((size_t)cvW * cvH, 0x262626);
					const int w = nx + 1;
					const bool grid = showGrid && ppc >= 6;
					const float lineW = 1.0f / ppc;		// one pixel, in cells
					for (int y = 0; y < cvH; y++)
					{
						const float gy = ny - (y - y0) / ppc;
						if (gy < 0 || gy > ny)
							continue;
						const int yb = std::min(ny - 1, (int)gy);
						const float fy = gy - yb;
						for (int x = 0; x < cvW; x++)
						{
							const float gx = (x - x0) / ppc;
							if (gx < 0 || gx > nx)
								continue;
							const int xb = std::min(nx - 1, (int)gx);
							const float fx = gx - xb;
							auto g = [&](int a, int b) { return hm[(size_t)b * w + a]; };
							float v = g(xb, yb) * (1 - fx) * (1 - fy) + g(xb + 1, yb) * fx * (1 - fy) + g(xb, yb + 1) * (1 - fx) * fy + g(xb + 1, yb + 1) * fx * fy;
							float c = std::max(0.0f, std::min(1.0f, v)) * 255.0f;
							if (grid && (fx < lineW || fy < lineW || (xb == nx - 1 && fx > 1 - lineW) || (yb == ny - 1 && fy > 1 - lineW)))
								c = c * 0.72f + 120 * 0.28f;		// a quiet grey line, seen on light and dark ground
							const unsigned u = (unsigned)(c + 0.5f);
							img[(size_t)y * cvW + x] = (u << 16) | (u << 8) | u;
						}
					}
					imgDirty = false;
				}
				SetDIBitsToDevice(dc, 0, 0, cvW, cvH, 0, 0, 0, cvH, img.data(), &bi, DIB_RGB_COLORS);
				if (hover.x >= 0 && !panning)
				{	// the brush
					const int r = std::max(2, (int)std::lround(brushR * 0.25f * ppc));
					HPEN pen = CreatePen(PS_SOLID, 1, RGB(255, 150, 40));
					HGDIOBJ op = SelectObject(dc, pen), ob = SelectObject(dc, GetStockObject(NULL_BRUSH));
					Ellipse(dc, hover.x - r, hover.y - r, hover.x + r + 1, hover.y + r + 1);
					SelectObject(dc, op);
					SelectObject(dc, ob);
					DeleteObject(pen);
				}
				// the keys, small, at the bottom edge
				SetBkMode(dc, TRANSPARENT);
				SetTextColor(dc, RGB(150, 150, 150));
				HGDIOBJ of = SelectObject(dc, Theme::UIFont());
				const char *keys1 = "L: raise    R: lower    Shift: smooth    Alt: flatten    Ctrl: roughen";
				const char *keys2 = "Wheel: zoom    Middle: pan    Dbl-middle: fit    [ ]: brush size";
				{	// darker box behind the legend
					HBRUSH bb = CreateSolidBrush(RGB(18, 18, 20));
					HPEN bp = CreatePen(PS_SOLID, 1, RGB(48, 48, 52));
					HGDIOBJ o1 = SelectObject(dc, bb), o2 = SelectObject(dc, bp);
					Rectangle(dc, 6, cvH - 62, cvW - 6, cvH - 6);
					SelectObject(dc, o1);
					SelectObject(dc, o2);
					DeleteObject(bb);
					DeleteObject(bp);
				}
				RECT tr0 = { 10, cvH - 60, cvW - 10, cvH - 44 };
				RECT tr1 = { 10, cvH - 44, cvW - 10, cvH - 26 }, tr2 = { 10, cvH - 26, cvW - 10, cvH - 8 };
				SetTextColor(dc, RGB(205, 205, 205));
				DrawTextA(dc, "Shortcuts", -1, &tr0, DT_CENTER | DT_SINGLELINE | DT_VCENTER);
				SetTextColor(dc, RGB(150, 150, 150));
				DrawTextA(dc, keys1, -1, &tr1, DT_CENTER | DT_SINGLELINE | DT_VCENTER);
				DrawTextA(dc, keys2, -1, &tr2, DT_CENTER | DT_SINGLELINE | DT_VCENTER);
				char zt[32];
				snprintf(zt, sizeof zt, "%d%%", (int)std::lround(zoom * 100));
				RECT zr = { 8, 4, cvW - 8, 22 };
				DrawTextA(dc, zt, -1, &zr, DT_RIGHT | DT_SINGLELINE);
				SelectObject(dc, of);
				BitBlt(wdc, 0, 0, cvW, cvH, dc, 0, 0, SRCCOPY);
				SelectObject(dc, obmp);
				DeleteObject(bmp);
				DeleteDC(dc);
			}
			EndPaint(wnd, &ps);
			return 0;
		}
		case WM_ERASEBKGND:
			return 1;
		case WM_LBUTTONDOWN:
		case WM_RBUTTONDOWN:
		{
			if (panning)
				return 0;
			hover.x = (short)LOWORD(lParam); hover.y = (short)HIWORD(lParam);
			painting = true;
			paintBtn = msg == WM_LBUTTONDOWN ? 1 : 2;
			SetCapture(wnd);
			lastTick = GetTickCount();
			float gx, gy;
			CanvasToGrid((float)hover.x, (float)hover.y, gx, gy);
			const int i = std::max(0, std::min(nx, (int)std::lround(gx))), j = std::max(0, std::min(ny, (int)std::lround(gy)));
			flattenTo = hm[(size_t)j * (nx + 1) + i];
			SetTimer(wnd, 1, 30, NULL);
			SendMessage(wnd, WM_TIMER, 1, 0);
			return 0;
		}
		case WM_MBUTTONDOWN:
			if (!painting)
			{
				panning = true;
				panLast.x = (short)LOWORD(lParam); panLast.y = (short)HIWORD(lParam);
				SetCapture(wnd);
				SetCursor(LoadCursor(NULL, IDC_SIZEALL));
				InvalidateRect(wnd, NULL, FALSE);
			}
			return 0;
		case WM_MBUTTONDBLCLK:
			ResetView();
			InvalidateRect(wnd, NULL, FALSE);
			return 0;
		case WM_MBUTTONUP:
			if (panning)
			{
				panning = false;
				ReleaseCapture();
				InvalidateRect(wnd, NULL, FALSE);
			}
			return 0;
		case WM_MOUSEMOVE:
		{
			const int x = (short)LOWORD(lParam), y = (short)HIWORD(lParam);
			hover.x = x; hover.y = y;
			if (panning)
			{
				panX += x - panLast.x;
				panY += y - panLast.y;
				panLast.x = x; panLast.y = y;
				imgDirty = true;
			}
			else if (!painting)
			{
				TRACKMOUSEEVENT te = { sizeof te, TME_LEAVE, wnd, 0 };
				TrackMouseEvent(&te);
			}
			InvalidateRect(wnd, NULL, FALSE);
			return 0;
		}
		case WM_SETCURSOR:
			if (panning)
			{
				SetCursor(LoadCursor(NULL, IDC_SIZEALL));
				return TRUE;
			}
			break;
		case WM_MOUSEWHEEL:
		{
			POINT p = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
			ScreenToClient(wnd, &p);
			ZoomAt((float)p.x, (float)p.y, (short)HIWORD(wParam) > 0 ? 1 : -1);
			InvalidateRect(wnd, NULL, FALSE);
			return 0;
		}
		case WM_TIMER:
			if (painting && hover.x >= 0)
			{	// the brush works while the button is held, even standing still
				DWORD now = GetTickCount();
				float dt = std::min(0.1f, (now - lastTick) / 1000.0f);
				lastTick = now;
				if (paintBtn == 2) tool = ID_T_LOWER;
				else if (GetKeyState(VK_CONTROL) < 0) tool = ID_T_ROUGH;
				else if (GetKeyState(VK_SHIFT) < 0) tool = ID_T_SMOOTH;
				else if (GetKeyState(VK_MENU) < 0) tool = ID_T_FLATTEN;
				else tool = ID_T_RAISE;
				float gx, gy;
				CanvasToGrid((float)hover.x, (float)hover.y, gx, gy);
				Stroke(gx, gy, dt);
				imgDirty = true;
				InvalidateRect(wnd, NULL, FALSE);
				WndMain_UpdateWindows(W_SCENE);
			}
			return 0;
		case WM_LBUTTONUP:
		case WM_RBUTTONUP:
			if (painting && (msg == WM_LBUTTONUP) == (paintBtn == 1))
			{
				painting = false;
				KillTimer(wnd, 1);
				ReleaseCapture();
			}
			return 0;
		case WM_MOUSELEAVE:
			hover.x = hover.y = -1;
			InvalidateRect(wnd, NULL, FALSE);
			return 0;
		}
		return DefWindowProc(wnd, msg, wParam, lParam);
	}

	void RegisterCanvas()
	{
		static bool done = false;
		if (done)
			return;
		WNDCLASSA wc = {};
		wc.style = CS_DBLCLKS;
		wc.lpfnWndProc = CanvasProc;
		wc.hInstance = GetModuleHandle(NULL);
		wc.hCursor = LoadCursor(NULL, IDC_CROSS);
		wc.lpszClassName = "SGETerrainCanvas";
		RegisterClassA(&wc);
		done = true;
	}

	// ---- the panel ----
	int GetNum(HWND dlg, int id, int lo, int hi, int def)
	{
		char buf[32];
		GetDlgItemTextA(dlg, id, buf, sizeof buf);
		if (!buf[0] || (buf[0] == '-' && !buf[1]))
			return def;
		return std::max(lo, std::min(hi, atoi(buf)));
	}
	void SetNum(HWND dlg, int id, int v)
	{
		setting = true;
		SetDlgItemInt(dlg, id, (UINT)v, TRUE);
		setting = false;
	}
	bool Checked(HWND dlg, int id) { return SendDlgItemMessage(dlg, id, BM_GETCHECK, 0, 0) == BST_CHECKED; }

	void ReadFields(HWND dlg)
	{
		cell = GetNum(dlg, ID_CELL, 8, 512, cell);
		relief = GetNum(dlg, ID_HEIGHT, 8, 4096, relief);
		baseThick = GetNum(dlg, ID_BASE, 1, 1024, baseThick);
		snap = GetNum(dlg, ID_SNAP, 1, 64, snap);
		brushR = GetNum(dlg, ID_BRUSH, 1, 48, brushR);
		strength = GetNum(dlg, ID_STR, 1, 20, strength);
		if (ready)
		{
			flatEdge = Checked(dlg, ID_FLAT);
			hideSrc = Checked(dlg, ID_HIDE);
			showGrid = Checked(dlg, ID_GRID);
		}
	}

	void Refresh(HWND dlg)
	{
		ReadFields(dlg);
		Compute();
		imgDirty = true;
		SetDlgItemTextA(dlg, ID_INFO, info.c_str());
		EnableWindow(GetDlgItem(dlg, IDOK), !refused);
		if (g_canvas)
			InvalidateRect(g_canvas, NULL, FALSE);
		WndMain_UpdateWindows(W_SCENE);
	}

	// [ ] and the spinner: steps of one quarter cell, growing with the size so the whole range is quick to cross
	int NextBrush(int dir)
	{
		const int up = std::max(brushR + 1, (int)std::lround(brushR * 1.25f)), down = std::min(brushR - 1, (int)std::lround(brushR * 0.8f));
		return std::max(1, std::min(48, dir > 0 ? up : down));
	}

	void Step(HWND dlg, int id, int dir)
	{
		ReadFields(dlg);
		switch (id)
		{
		case ID_CELL:
		{
			static const int sizes[] = { 8, 16, 32, 64, 128, 256, 512 };
			int k = 0;
			if (dir > 0) { k = 6; for (int s = 6; s >= 0; s--) if (sizes[s] > cell) k = s; }
			else { k = 0; for (int s = 0; s < 7; s++) if (sizes[s] < cell) k = s; }
			SetNum(dlg, id, sizes[k]);
			break;
		}
		case ID_HEIGHT: SetNum(dlg, id, std::max(8, std::min(4096, relief + dir * 8))); break;
		case ID_BASE: SetNum(dlg, id, std::max(1, std::min(1024, baseThick + dir * 8))); break;
		case ID_SNAP: SetNum(dlg, id, dir > 0 ? std::min(64, snap * 2) : std::max(1, snap / 2)); break;
		case ID_BRUSH: SetNum(dlg, id, NextBrush(dir)); break;
		case ID_STR: SetNum(dlg, id, std::max(1, std::min(20, strength + dir))); break;
		default: return;
		}
		Refresh(dlg);
	}

	void BuildIt(HWND dlg)
	{
		ReadFields(dlg);
		Compute();
		if (refused)
			return;
		std::vector<Brush*> made;
		std::vector<Piece> ps;
		int bad = 0;
		for (int j = 0; j < ny; j++)
			for (int i = 0; i < nx; i++)
			{
				ps.clear();
				CellPieces(i, j, ps);
				for (auto &pc : ps)
				{
					if (Brush *b = MakePiece(pc))
						made.push_back(b);
					else
						bad++;
				}
			}
		if (made.empty())
		{
			MessageBeep(MB_ICONEXCLAMATION);
			Log::Warning("Terrain: no valid brushes were made.");
			return;
		}
		if (bad)
			Log::Warning(_S("Terrain: %i pieces were invalid and skipped.") << bad);

		ReselectHidden();
		Selection::DeselectAllFaces();
		Selection::g_selMode = sel_brush;
		CmdCompound *cmp = new CmdCompound("Terrain");
		cmp->Complete(new CmdDelete(&g_brSelectedBrushes));	// the brush that gave the size, or the old terrain
		cmp->Complete(new CmdTerrain(made));
		g_cmdQueue.Complete(cmp);
		Groups::GroupSelected(false);
		if (Brush *f = g_brSelectedBrushes.Next(); f != &g_brSelectedBrushes && f->group)
		{	// the name is how Tools > Terrain finds it again
			Groups::names[f->group] = "Terrain";
			Groups::dirty = true;
		}
		Log::Print(_S("Terrain: %i brushes") << (int)made.size());
		Terrain::Close();
	}

	INT_PTR CALLBACK TerrainProc(HWND dlg, UINT msg, WPARAM wParam, LPARAM lParam)
	{
		// a fixed window: the settings in a column on the left, the height map on the right
		const int pad = 12, rowH = 22, rowGap = 5, labelW = 100, fieldW = 64, btnH = 26, btnGap = 8, leftW = 250;
		const int clientW = pad * 3 + leftW + kCvW, clientH = pad * 2 + kCvH;

		switch (msg)
		{
		case WM_INITDIALOG:
		{
			ready = false;
			SetWindowTextA(dlg, editing ? "Edit Terrain" : "Terrain");
			cvW = kCvW;
			cvH = kCvH;
			RECT wr = { 0, 0, clientW, clientH };
			AdjustWindowRectEx(&wr, GetWindowLong(dlg, GWL_STYLE), FALSE, GetWindowLong(dlg, GWL_EXSTYLE));
			int w = wr.right - wr.left, h = wr.bottom - wr.top;
			RECT around;
			GetWindowRect(g_hwndMain, &around);
			SetWindowPos(dlg, HWND_TOP, std::max(0, (int)around.right - w - 40), around.top + 40, w, h, SWP_NOACTIVATE);

			HINSTANCE inst = GetModuleHandle(NULL);
			std::vector<HWND> all;
			RegisterCanvas();
			g_canvas = CreateWindowExA(0, "SGETerrainCanvas", "", WS_CHILD | WS_VISIBLE, pad * 2 + leftW, pad, kCvW, kCvH, dlg, (HMENU)(INT_PTR)ID_CANVAS, inst, NULL);

			struct Row { const char *label; int id; int val; };
			int y = pad;
			auto numRow = [&](const Row &r) {
				char val[32];
				snprintf(val, sizeof val, "%d", r.val);
				all.push_back(CreateWindowExA(0, "STATIC", r.label, WS_CHILD | WS_VISIBLE | SS_CENTERIMAGE, pad, y, labelW, rowH, dlg, (HMENU)(INT_PTR)-1, inst, NULL));
				HWND f = CreateWindowExA(0, "EDIT", val, WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
					pad + labelW, y, fieldW, rowH, dlg, (HMENU)(INT_PTR)r.id, inst, NULL);
				SendMessage(f, EM_SETLIMITTEXT, 4, 0);
				all.push_back(f);
				HWND sp = CreateWindowExA(0, UPDOWN_CLASSA, "", WS_CHILD | WS_VISIBLE | UDS_ARROWKEYS | UDS_NOTHOUSANDS,
					pad + labelW + fieldW + 2, y, 18, rowH, dlg, (HMENU)(INT_PTR)(ID_SPIN + r.id), inst, NULL);
				SendMessage(sp, UDM_SETBUDDY, (WPARAM)f, 0);
				SendMessage(sp, UDM_SETRANGE32, -1000000, 1000000);
				y += rowH + rowGap;
			};
			auto button = [&](const char *t, int id, int x, int yy, int ww, int hh) {
				all.push_back(CreateWindowExA(0, "BUTTON", t, WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, x, yy, ww, hh, dlg, (HMENU)(INT_PTR)id, inst, NULL));
			};
			auto head = [&](const char *t) {
				all.push_back(CreateWindowExA(0, "STATIC", t, WS_CHILD | WS_VISIBLE | SS_CENTERIMAGE, pad, y, leftW, 18, dlg, (HMENU)(INT_PTR)-1, inst, NULL));
				y += 18 + 2;
			};
			head("BRUSH");
			numRow({ "Brush size", ID_BRUSH, brushR });
			numRow({ "Strength", ID_STR, strength });
			const int hw = (leftW - btnGap) / 2;
			button("New random", ID_RANDOM, pad, y, hw, rowH);
			button("Flatten all", ID_FLATTEN, pad + hw + btnGap, y, hw, rowH);
			y += rowH + rowGap + 8;
			head("TERRAIN");
			numRow({ "Cell size", ID_CELL, cell });
			numRow({ "Highest point", ID_HEIGHT, relief });
			numRow({ "Base thickness", ID_BASE, baseThick });
			numRow({ "Vertex snap", ID_SNAP, snap });
			y += 8;
			head("VIEW");
			const struct { const char *label; int id; bool on; } checks[] = {
				{ "Flat edges (held at the base)", ID_FLAT, flatEdge }, { "Hide the brush", ID_HIDE, hideSrc }, { "Show grid", ID_GRID, showGrid } };
			for (auto &c : checks)
			{
				all.push_back(CreateWindowExA(0, "BUTTON", c.label, WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX, pad, y, leftW, rowH, dlg, (HMENU)(INT_PTR)c.id, inst, NULL));
				y += rowH + rowGap;
			}
			button("Reload size", ID_RELOAD, pad, y, hw, rowH);
			button("Fit view", ID_FIT, pad + hw + btnGap, y, hw, rowH);

			// bottom of the column: the count, then Build and Cancel
			const int by = clientH - pad - btnH;
			all.push_back(CreateWindowExA(0, "STATIC", "", WS_CHILD | WS_VISIBLE | SS_CENTERIMAGE, pad, by - rowH - 6, leftW, rowH, dlg, (HMENU)(INT_PTR)ID_INFO, inst, NULL));
			button(editing ? "Update" : "Build", IDOK, pad, by, hw, btnH);
			button("Cancel", IDCANCEL, pad + hw + btnGap, by, hw, btnH);
			for (HWND c : all)
				SendMessage(c, WM_SETFONT, (WPARAM)Theme::UIFont(), FALSE);
			Theme::DarkDialog(dlg);
			Window::DarkTitleBar(dlg);
			for (auto &c : checks)
				SendDlgItemMessage(dlg, c.id, BM_SETCHECK, c.on ? BST_CHECKED : BST_UNCHECKED, 0);
			imgDirty = true;
			ready = true;
			SetDlgItemTextA(dlg, ID_INFO, info.c_str());
			return TRUE;
		}
		case WM_COMMAND:
			if (HIWORD(wParam) == EN_CHANGE)
			{
				if (ready && !setting)
					Refresh(dlg);
				return TRUE;
			}
			if (HIWORD(wParam) != BN_CLICKED)
				break;
			switch (LOWORD(wParam))
			{
			case IDOK:
				if (lParam)
					BuildIt(dlg);
				else
					Refresh(dlg);		// Enter in a field only applies it
				break;
			case ID_HIDE: hideSrc = Checked(dlg, ID_HIDE); ApplyHide(hideSrc); break;
			case IDCANCEL: Terrain::Close(); break;
			case ID_RELOAD: Terrain::Open(); break;
			case ID_FIT: ResetView(); if (g_canvas) InvalidateRect(g_canvas, NULL, FALSE); break;
			case ID_RANDOM: seed = 1 + rand() % 99998; MakeNoise(nx + 1, ny + 1, seed, hm); Refresh(dlg); break;
			case ID_FLATTEN: std::fill(hm.begin(), hm.end(), 0.0f); Refresh(dlg); break;
			default: Refresh(dlg); break;
			}
			return TRUE;
		case WM_MOUSEWHEEL:
		{	// over the height map it zooms (the map handles it); elsewhere it steps the field with focus
			POINT p = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
			RECT cr;
			if (g_canvas && GetWindowRect(g_canvas, &cr) && PtInRect(&cr, p))
				return SendMessage(g_canvas, WM_MOUSEWHEEL, wParam, lParam), TRUE;
			HWND f = GetFocus();
			int id = f ? GetDlgCtrlID(f) : 0;
			if (id >= ID_CELL && id <= ID_STR)
				Step(dlg, id, (short)HIWORD(wParam) > 0 ? 1 : -1);
			return TRUE;
		}
		case WM_NOTIFY:
		{
			NMHDR *nm = (NMHDR*)lParam;
			if (nm->code == UDN_DELTAPOS && nm->idFrom > ID_SPIN)
			{
				Step(dlg, (int)nm->idFrom - ID_SPIN, ((NMUPDOWN*)lParam)->iDelta > 0 ? 1 : -1);
				SetWindowLongPtr(dlg, DWLP_MSGRESULT, TRUE);
				return TRUE;
			}
			break;
		}
		case WM_CLOSE:
			Terrain::Close();
			return TRUE;
		}
		INT_PTR result = 0;
		if (Theme::DialogMessage(dlg, msg, wParam, lParam, result))
		{
			if (msg == WM_CTLCOLORSTATIC && (HWND)lParam == GetDlgItem(dlg, ID_INFO))
				SetTextColor((HDC)wParam, refused ? RGB(255, 120, 110) : (brushCount > 1500 ? RGB(255, 178, 90) : RGB(170, 170, 170)));
			return result;
		}
		return FALSE;
	}

	// an existing terrain: every brush of one group named "Terrain" is read back into a grid. the
	// top faces' corners give the heights, so nothing extra is stored in the map
	bool ReadBack()
	{
		int grp = 0, count = 0;
		for (Brush *b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = b->Next())
		{
			if (!b->group || (grp && b->group != grp))
				return false;
			grp = b->group;
			count++;
		}
		if (!grp || Groups::Name(grp).compare(0, 7, "Terrain") != 0 || Groups::Count(grp) != count)
			return false;

		struct P { long x, y, z; };
		std::vector<P> pts;
		long zmin = 1L << 30;
		for (Brush *b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = b->Next())
			for (Face *f = b->faces; f; f = f->fnext)
			{
				if (!f->HasWinding())
					continue;
				const bool top = f->plane.normal[2] > 0.01;
				for (int i = 0; i < f->GetWinding().Count(); i++)
				{
					const vec3 &v = f->GetWinding().Vertex(i)->point;
					if (top)
						pts.push_back({ std::lround(v.x), std::lround(v.y), std::lround(v.z) });
					else
						zmin = std::min(zmin, (long)std::lround(v.z));
				}
			}
		if (pts.size() < 4)
			return false;
		std::vector<long> xs, ys;
		for (auto &p : pts) { xs.push_back(p.x); ys.push_back(p.y); }
		std::sort(xs.begin(), xs.end()); xs.erase(std::unique(xs.begin(), xs.end()), xs.end());
		std::sort(ys.begin(), ys.end()); ys.erase(std::unique(ys.begin(), ys.end()), ys.end());
		if (xs.size() < 2 || ys.size() < 2)
			return false;
		long c = 0;
		for (size_t i = 1; i < xs.size(); i++) { long d = xs[i] - xs[i - 1]; c = c ? std::gcd(c, d) : d; }
		for (size_t i = 1; i < ys.size(); i++) c = std::gcd(c, ys[i] - ys[i - 1]);
		if (c < 8 || c > 512)
			return false;
		const int gx = (int)((xs.back() - xs.front()) / c), gy = (int)((ys.back() - ys.front()) / c);
		if (gx < 1 || gy < 1 || gx > 160 || gy > 160)
			return false;
		std::vector<long> hz((size_t)(gx + 1) * (gy + 1), LONG_MIN);
		for (auto &p : pts)
		{
			int i = (int)((p.x - xs.front()) / c), j = (int)((p.y - ys.front()) / c);
			if (i < 0 || j < 0 || i > gx || j > gy)
				return false;
			hz[(size_t)j * (gx + 1) + i] = std::max(hz[(size_t)j * (gx + 1) + i], p.z);
		}
		long lo = LONG_MAX, hi = LONG_MIN;
		for (long z : hz)
		{
			if (z == LONG_MIN)
				return false;		// a hole: not one of ours
			lo = std::min(lo, z);
			hi = std::max(hi, z);
		}
		ox = (float)xs.front(); oy = (float)ys.front(); oz = (float)zmin;
		areaW = (float)(gx * c); areaL = (float)(gy * c); areaH = (float)(hi - zmin);
		cell = (int)c;
		baseThick = std::max(1, (int)(lo - zmin));
		relief = std::max(8, (int)(hi - lo));
		hm.assign(hz.size(), 0.0f);
		for (size_t k = 0; k < hz.size(); k++)
			hm[k] = (float)(hz[k] - lo) / (float)relief;
		nx = gx;
		ny = gy;
		flatEdge = false;
		return true;
	}
}

bool Terrain::CanOpen()
{
	return Selection::g_selMode == sel_brush && Selection::HasBrushes() && Selection::OnlyWorldBrushes();
}

// the area from the selected brush; false if there is none that works
static bool TakeArea(bool quiet)
{
	vec3 mn, mx;
	if (!SelectionBounds(mn, mx))
		return false;
	if (mx.x - mn.x < 16 || mx.y - mn.y < 16)
	{
		if (!quiet)
			Log::Warning("Terrain: the brush is too small.");
		return false;
	}
	ox = std::round(mn.x); oy = std::round(mn.y); oz = std::round(mn.z);
	areaW = mx.x - mn.x; areaL = mx.y - mn.y; areaH = mx.z - mn.z;
	return true;
}

static void MakePanel()
{
	struct alignas(4) { DLGTEMPLATE t; WORD menu, cls, title, pad; } tpl = {};
	tpl.t.style = WS_POPUP | WS_CAPTION | WS_CLIPCHILDREN | WS_SYSMENU | WS_VISIBLE | DS_SETFOREGROUND;
	g_dlg = CreateDialogIndirectParamA(GetModuleHandle(NULL), &tpl.t, g_hwndMain, TerrainProc, 0);
	Terrain::active = g_dlg != NULL;
	if (g_dlg)
		WndMain_UpdateWindows(W_SCENE);
}

void Terrain::Open()
{
	if (g_dlg)
	{	// already open: take the size of the brush as it is now, keeping the painting
		const bool picked = CanOpen();
		if (!picked && hiddenSrc.empty())
		{
			Log::Warning("Terrain: select the brush that sets the size first.");
			return;
		}
		if (picked)
			ReselectHidden();	// the selection is the size, whatever was hidden before
		if (!TakeArea(false))
		{
			if (picked)
				ApplyHide(hideSrc);
			return;
		}
		if (picked)
		{
			delete texSrc;
			texSrc = nullptr;
			if (Brush *first = g_brSelectedBrushes.Next(); first != &g_brSelectedBrushes && first->faces)
				texSrc = first->faces->Clone();
			if (!texSrc)
				return;
		}
		painting = false;
		HWND d = g_dlg;
		g_dlg = NULL;
		g_canvas = NULL;
		DestroyWindow(d);
		Compute();		// the painting is resampled to the new grid
		MakePanel();
		if (picked)
			ApplyHide(hideSrc);
		return;
	}
	if (!CanOpen())
	{
		Log::Warning("Terrain: draw and select a brush the size of the terrain first.");
		return;
	}
	delete texSrc;
	texSrc = nullptr;
	Brush *first = g_brSelectedBrushes.Next();
	if (first && first->faces)
		texSrc = first->faces->Clone();
	if (!texSrc)
		return;

	hm.clear();
	nx = ny = 0;
	ResetView();
	editing = ReadBack();
	if (!editing)
	{
		if (!TakeArea(false))
			return;
		// open with a height that fills the brush
		baseThick = std::max(8, std::min(16, (int)areaH / 2));
		relief = std::max(8, ((int)std::lround(areaH) - baseThick + 7) / 8 * 8);
		if (areaH < 24)
			relief = 64;
		if (cell < 16) cell = 32;
		seed = 1;
		while (true)
		{	// a cell that gives a sensible count
			int tx = std::max(1, (int)std::lround(areaW / cell)), ty = std::max(1, (int)std::lround(areaL / cell));
			if (tx * ty * 1.3 <= 1500 || cell >= 256)
				break;
			cell *= 2;
		}
	}
	Compute();
	MakePanel();
	if (g_dlg)
		ApplyHide(hideSrc);
}

bool Terrain::Message(MSG *msg)
{
	if (!g_dlg)
		return false;
	if (msg->message == WM_KEYDOWN && msg->wParam == VK_RETURN && msg->hwnd && IsChild(g_dlg, msg->hwnd))
	{	// Enter in a field applies it; it never builds
		char cls[16] = "";
		GetClassNameA(msg->hwnd, cls, sizeof cls);
		if (!_stricmp(cls, "Edit"))
		{
			Refresh(g_dlg);
			return true;
		}
	}
	if (msg->message == WM_KEYDOWN && (msg->wParam == VK_OEM_4 || msg->wParam == VK_OEM_6))
	{	// [ and ] size the brush, with the cursor over the height map or the keys in the panel
		POINT p;
		GetCursorPos(&p);
		RECT cr;
		const bool over = g_canvas && GetWindowRect(g_canvas, &cr) && PtInRect(&cr, p);
		char cls[16] = "";
		if (msg->hwnd)
			GetClassNameA(msg->hwnd, cls, sizeof cls);
		const bool inPanel = msg->hwnd && IsChild(g_dlg, msg->hwnd) && _stricmp(cls, "Edit");
		if (over || inPanel)
		{
			brushR = NextBrush(msg->wParam == VK_OEM_6 ? 1 : -1);
			SetNum(g_dlg, ID_BRUSH, brushR);
			if (g_canvas)
				InvalidateRect(g_canvas, NULL, FALSE);
			return true;
		}
	}
	return IsDialogMessage(g_dlg, msg) != 0;
}

bool Terrain::WheelTarget(const POINT &screen, HWND &wnd)
{
	if (!g_dlg || !g_canvas || WindowFromPoint(screen) != g_canvas)
		return false;
	wnd = g_canvas;		// the wheel zooms the height map, not the view under the panel
	return true;
}

void Terrain::Close()
{
	ReselectHidden();
	active = false;
	painting = false;
	delete texSrc;
	texSrc = nullptr;
	hm.clear();
	nx = ny = 0;
	g_canvas = NULL;
	if (g_dlg)
	{
		HWND d = g_dlg;
		g_dlg = NULL;
		DestroyWindow(d);
	}
	WndMain_UpdateWindows(W_SCENE);
}

void Terrain::DrawGhost(bool fill)
{
	if (!active || hm.size() != (size_t)(nx + 1) * (ny + 1))
		return;

	glPushAttrib(GL_ENABLE_BIT | GL_CURRENT_BIT | GL_DEPTH_BUFFER_BIT | GL_COLOR_BUFFER_BIT | GL_POLYGON_BIT | GL_LINE_BIT);
	glDisable(GL_TEXTURE_1D);
	glDisable(GL_TEXTURE_2D);
	glDisable(GL_CULL_FACE);
	glDisable(GL_LIGHTING);
	glDisable(GL_FOG);
	glDisable(GL_ALPHA_TEST);
	glDisable(GL_STENCIL_TEST);
	glDisable(GL_LINE_STIPPLE);
	glDisable(GL_POLYGON_STIPPLE);
	glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
	glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
	glShadeModel(GL_FLAT);
	glDepthFunc(GL_LEQUAL);
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	glDepthMask(GL_FALSE);
	glLineWidth(1.0f);

	std::vector<Piece> ps;
	// first a faint copy that ignores depth, so the brush being replaced can't hide it, then the real one
	for (int dpass = 0; dpass < (fill ? 2 : 1); dpass++)
	{
		const bool seen = dpass == 0 && fill;
		if (seen)
			glDisable(GL_DEPTH_TEST);
		else
			glEnable(GL_DEPTH_TEST);
		const float aF = seen ? 0.16f : 0.42f, aL = seen ? 0.35f : 0.9f;
		for (int pass = 0; pass < (fill ? 2 : 1); pass++)
			for (int j = 0; j < ny; j++)
				for (int i = 0; i < nx; i++)
				{
					ps.clear();
					CellPieces(i, j, ps);
					for (auto &pc : ps)
					{
						vec3 p[4];
						const int m = (int)pc.size();
						for (int k = 0; k < m; k++)
							p[k] = TopPt(pc[k].first, pc[k].second);
						if (fill && pass == 0)
						{
							vec3 nrm = glm::cross(p[1] - p[0], p[2] - p[0]);
							float len = glm::length(nrm);
							if (len > 0.001f)
								nrm /= len;
							if (nrm.z < 0)
								nrm = -nrm;
							const float sh = 0.4f + 0.7f * FakeShade(nrm);
							glColor4f(std::min(1.0f, 0.5f * sh), std::min(1.0f, 0.85f * sh), std::min(1.0f, 1.0f * sh), aF);
							glBegin(m == 4 ? GL_QUADS : GL_TRIANGLES);
						}
						else
						{
							glColor4f(0.45f, 0.85f, 1.0f, aL);
							glBegin(GL_LINE_LOOP);
						}
						for (int k = 0; k < m; k++)
							glVertex3f(p[k].x, p[k].y, p[k].z);
						glEnd();
					}
				}
	}
	glPopAttrib();
}
