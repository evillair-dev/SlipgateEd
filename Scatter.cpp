//==============================
//	Scatter.cpp
//==============================

#include "pre.h"
#include "qe3.h"
#include "map.h"
#include "select.h"
#include "winding.h"
#include "CmdClone.h"
#include "CmdCompound.h"
#include "Groups.h"
#include "Theme.h"
#include "Window.h"
#include "Scatter.h"
#include <commctrl.h>
#include <glm/gtc/matrix_transform.hpp>
#include <random>
#include <unordered_map>
#include <algorithm>

namespace
{
	const int MAX_COPIES = 256, TRIES = 40;
	enum { ID_COUNT = 4301, ID_TILT, ID_SINK, ID_YAW, ID_APART, ID_GROUP, ID_SHUFFLE, ID_STATUS, ID_SPIN = 4320 };
	enum { YAW_90, YAW_FREE, YAW_KEEP };
	const char *yawNames[3] = { "90\xB0 steps", "Any angle", "Keep" };

	// settings stay for the next run
	int count = 10, yawMode = YAW_90;
	float maxTilt = 0, sink = 0;
	bool apart = true, grouped = false;
	unsigned seed = 1;

	HWND g_dlg = NULL;
	bool loading = false;
	std::vector<std::vector<unsigned>> sources;	// each rock: the uids of its brushes

	struct Object { std::vector<Brush*> brushes; vec3 mins, maxs; bool points; };
	struct Spot { int object; mat4 mat; float yaw; };
	struct Tri { vec3 a, b, c, n; float upto; };	// upto = area of this and all before it

	//==================================================================

	// the picked brushes sorted into rocks: a group is one, an entity is one, and
	// loose brushes that touch are one
	void TakeSources()
	{
		sources.clear();
		std::vector<std::pair<vec3, vec3>> looseBounds;
		std::vector<std::vector<unsigned>> loose;
		std::map<std::pair<int, const Entity*>, size_t> keyed;
		for (Brush *b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = b->Next())
		{
			if (b->group || !b->owner->IsWorld())
			{
				const std::pair<int, const Entity*> key(b->group, b->group ? nullptr : b->owner);
				auto it = keyed.find(key);
				if (it == keyed.end())
				{
					it = keyed.insert({ key, sources.size() }).first;
					sources.push_back({});
				}
				sources[it->second].push_back(b->uid);
				continue;
			}
			// join every loose clump this brush touches into one
			std::vector<unsigned> ids(1, b->uid);
			vec3 mins = b->mins, maxs = b->maxs;
			for (size_t i = 0; i < loose.size();)
			{
				const vec3 &lo = looseBounds[i].first, &hi = looseBounds[i].second;
				if (mins.x > hi.x + 0.5f || maxs.x < lo.x - 0.5f || mins.y > hi.y + 0.5f || maxs.y < lo.y - 0.5f
					|| mins.z > hi.z + 0.5f || maxs.z < lo.z - 0.5f)
				{
					i++;
					continue;
				}
				ids.insert(ids.end(), loose[i].begin(), loose[i].end());
				mins = glm::min(mins, lo);
				maxs = glm::max(maxs, hi);
				loose.erase(loose.begin() + i);
				looseBounds.erase(looseBounds.begin() + i);
				i = 0;	// the bigger clump may now reach ones already passed
			}
			loose.push_back(ids);
			looseBounds.push_back({ mins, maxs });
		}
		sources.insert(sources.end(), loose.begin(), loose.end());
	}

	// uids back to brushes; a rock that lost a brush since is left out
	std::vector<Object> Resolve()
	{
		std::unordered_map<unsigned, Brush*> live;
		for (Brush *list : { &g_map.brActive, &g_brSelectedBrushes })
			for (Brush *b = list->Next(); b && b != list; b = b->Next())
				live[b->uid] = b;

		std::vector<Object> out;
		for (auto &ids : sources)
		{
			Object o;
			o.points = true;
			ClearBounds(o.mins, o.maxs);
			for (unsigned id : ids)
			{
				auto it = live.find(id);
				if (it == live.end())
				{
					o.brushes.clear();
					break;
				}
				Brush *b = it->second;
				o.brushes.push_back(b);
				o.mins = glm::min(o.mins, b->mins);
				o.maxs = glm::max(o.maxs, b->maxs);
				o.points = o.points && b->owner->IsPoint();
			}
			if (!o.brushes.empty())
				out.push_back(o);
		}
		return out;
	}

	std::vector<Tri> Surface()
	{
		std::vector<Tri> tris;
		float total = 0;
		for (Face *f : Selection::faces)
		{
			if (!f->HasWinding() || f->owner->owner->IsPoint())
				continue;
			Winding &w = f->GetWinding();
			const vec3 a = w.Vertex(0)->point;
			for (int i = 1; i + 1 < w.Count(); i++)
			{
				const vec3 b = w.Vertex(i)->point, c = w.Vertex(i + 1)->point;
				const float area = 0.5f * glm::length(glm::cross(b - a, c - a));
				if (area <= 0)
					continue;
				total += area;
				tris.push_back({ a, b, c, vec3(f->plane.normal), total });
			}
		}
		return tris;
	}

	// a point entity's box stays upright: only its middle moves
	void MovedBounds(const Object &o, const mat4 &m, vec3 &mins, vec3 &maxs)
	{
		ClearBounds(mins, maxs);
		for (Brush *b : o.brushes)
		{
			const bool box = b->owner->IsPoint();
			const vec3 mid = b->Center();
			const vec3 d = box ? vec3(m * glm::vec4(mid, 1.0f)) - mid : vec3(0);
			for (Face *f = b->faces; f; f = f->fnext)
			{
				if (!f->HasWinding())
					continue;
				Winding &w = f->GetWinding();
				for (int v = 0; v < w.Count(); v++)
				{
					const vec3 p = box ? w.Vertex(v)->point + d : vec3(m * glm::vec4(w.Vertex(v)->point, 1.0f));
					mins = glm::min(mins, p);
					maxs = glm::max(maxs, p);
				}
			}
		}
	}

	float Grid()
	{
		return g_qeglobals.bGridSnap ? std::max(1.0f, (float)g_qeglobals.d_nGridSize) : 1.0f;
	}

	// the same seed gives the same spots, so the ghosts stand still and a bigger count only adds
	std::vector<Spot> Spots(const std::vector<Object> &objects)
	{
		std::vector<Spot> spots;
		const std::vector<Tri> tris = Surface();
		if (objects.empty() || tris.empty())
			return spots;

		std::mt19937 rng(seed);
		auto rnd = [&rng] { return (float)(rng() >> 8) / 16777216.0f; };	// 0 up to 1
		const float g = Grid();
		std::vector<std::pair<vec3, vec3>> taken;
		for (const Object &o : objects)
			taken.push_back({ o.mins, o.maxs });

		for (int n = 0; n < count; n++)
		{
			for (int attempt = 0; attempt < TRIES; attempt++)
			{
				const int obj = (int)(rng() % objects.size());
				const Object &o = objects[obj];

				const float pick = rnd() * tris.back().upto;
				size_t t = 0;
				while (t + 1 < tris.size() && tris[t].upto < pick)
					t++;
				const Tri &tri = tris[t];
				float u = rnd(), v = rnd();
				if (u + v > 1) { u = 1 - u; v = 1 - v; }
				const vec3 p = tri.a + (tri.b - tri.a) * u + (tri.c - tri.a) * v;

				float yaw = 0;
				if (yawMode == YAW_90)
					yaw = 90.0f * (rng() % 4);
				else if (yawMode == YAW_FREE)
					yaw = floorf(rnd() * 360);
				const float heading = rnd() * 6.2831853f, lean = o.points ? 0 : rnd() * maxTilt;

				// turned about the grid point nearest its middle, so quarter turns stay on grid
				const vec3 anchor((o.mins.x + o.maxs.x) * 0.5f, (o.mins.y + o.maxs.y) * 0.5f, o.mins.z);
				vec3 pivot(floorf(anchor.x / g + 0.5f) * g, floorf(anchor.y / g + 0.5f) * g, o.mins.z);
				if (o.points && o.brushes.size() == 1)
					pivot = o.brushes[0]->owner->GetOrigin();
				mat4 turn = glm::rotate(mat4(1), yaw * (float)Q_DEG2RAD, vec3(0, 0, 1));
				if (yawMode == YAW_90)
					for (int c = 0; c < 3; c++)
						for (int r = 0; r < 3; r++)
							turn[c][r] = floorf(turn[c][r] + 0.5f);	// exact quarter turns
				if (lean > 0)
					turn = glm::rotate(mat4(1), lean * (float)Q_DEG2RAD, vec3(cosf(heading), sinf(heading), 0)) * turn;
				const mat4 spin = glm::translate(mat4(1), pivot) * turn * glm::translate(mat4(1), -pivot);

				vec3 mins, maxs;
				MovedBounds(o, spin, mins, maxs);
				const vec3 base = vec3(spin * glm::vec4(anchor, 1.0f));
				vec3 move;
				if (tri.n.z > 0.5f)
				{	// floors and slopes: stand it on the spot, then settle the height at the snapped spot
					move.x = floorf((p.x - base.x) / g + 0.5f) * g;
					move.y = floorf((p.y - base.y) / g + 0.5f) * g;
					const float z = p.z - (tri.n.x * (base.x + move.x - p.x) + tri.n.y * (base.y + move.y - p.y)) / tri.n.z;
					move.z = floorf((z - sink - mins.z) / g + 0.001f) * g;	// down, so it never floats
				}
				else
				{	// walls and ceilings: push it out until it only touches
					move = p - base;
					float low = 1e9f;
					for (int c = 0; c < 8; c++)
					{
						const vec3 corner((c & 1) ? maxs.x : mins.x, (c & 2) ? maxs.y : mins.y, (c & 4) ? maxs.z : mins.z);
						low = std::min(low, glm::dot(corner + move - p, tri.n));
					}
					move -= tri.n * (low + sink);
					for (int i = 0; i < 3; i++)
					{
						const float s = move[i] / g;
						if (tri.n[i] > 0.01f)		move[i] = ceilf(s - 0.001f) * g;
						else if (tri.n[i] < -0.01f)	move[i] = floorf(s + 0.001f) * g;
						else						move[i] = floorf(s + 0.5f) * g;
					}
				}

				mins += move;
				maxs += move;
				if (apart)
				{
					bool hit = false;
					for (auto &b : taken)
						if (mins.x < b.second.x - 0.5f && maxs.x > b.first.x + 0.5f && mins.y < b.second.y - 0.5f
							&& maxs.y > b.first.y + 0.5f && mins.z < b.second.z - 0.5f && maxs.z > b.first.z + 0.5f)
						{
							hit = true;
							break;
						}
					if (hit)
						continue;	// no room here, try another spot
				}
				taken.push_back({ mins, maxs });
				spots.push_back({ obj, glm::translate(mat4(1), move) * spin, yaw });
				break;
			}
		}
		return spots;
	}

	//==================================================================

	void UpdateStatus(HWND dlg)
	{
		const std::vector<Object> objects = Resolve();
		const int faces = Selection::NumFaces();
		char text[160];
		if (objects.empty())
			snprintf(text, sizeof(text), "The picked objects are gone.");
		else if (!faces)
			snprintf(text, sizeof(text), "%d object%s. Now Ctrl+Shift+click\nthe target faces in 3D.",
				(int)objects.size(), objects.size() == 1 ? "" : "s");
		else
		{
			const int n = (int)Spots(objects).size();
			char room[64] = "";
			if (n < count)
				snprintf(room, sizeof(room), "Room for %d of %d.", n, count);
			else if (maxTilt > 0 || yawMode == YAW_FREE)
				snprintf(room, sizeof(room), "Turned brushes go off grid.");
			snprintf(text, sizeof(text), "%d object%s on %d face%s.\n%s",
				(int)objects.size(), objects.size() == 1 ? "" : "s", faces, faces == 1 ? "" : "s", room);
		}
		char old[160];
		GetDlgItemTextA(dlg, ID_STATUS, old, sizeof(old));
		if (strcmp(old, text))
			SetDlgItemTextA(dlg, ID_STATUS, text);
	}

	void Changed(HWND dlg)
	{
		UpdateStatus(dlg);
		WndMain_UpdateWindows(W_SCENE);
	}

	void ReadFields(HWND dlg)
	{
		char buf[32];
		GetDlgItemTextA(dlg, ID_COUNT, buf, sizeof(buf));
		count = std::max(1, std::min(MAX_COPIES, atoi(buf)));
		GetDlgItemTextA(dlg, ID_TILT, buf, sizeof(buf));
		maxTilt = std::max(0.0f, std::min(45.0f, (float)atof(buf)));
		GetDlgItemTextA(dlg, ID_SINK, buf, sizeof(buf));
		sink = (float)atof(buf);
		apart = SendDlgItemMessage(dlg, ID_APART, BM_GETCHECK, 0, 0) == BST_CHECKED;
		grouped = SendDlgItemMessage(dlg, ID_GROUP, BM_GETCHECK, 0, 0) == BST_CHECKED;
	}

	void StepField(HWND dlg, int id, int dir)
	{
		char buf[32];
		GetDlgItemTextA(dlg, id, buf, sizeof(buf));
		double v = atof(buf) + dir * (id == ID_COUNT ? 1.0 : id == ID_TILT ? 5.0 : (double)Grid());
		if (id == ID_COUNT)
			v = std::max(1.0, std::min((double)MAX_COPIES, v));
		if (id == ID_TILT)
			v = std::max(0.0, std::min(45.0, v));
		snprintf(buf, sizeof(buf), "%g", v);
		SetDlgItemTextA(dlg, id, buf);	// the change message updates the ghosts
	}

	void Build(HWND dlg)
	{
		ReadFields(dlg);
		const std::vector<Object> objects = Resolve();
		const std::vector<Spot> spots = Spots(objects);
		if (spots.empty())
		{
			MessageBeep(MB_ICONEXCLAMATION);	// no target faces, or no room
			return;
		}
		std::vector<CmdClone::Piece> pieces;
		for (const Spot &s : spots)
			pieces.push_back({ objects[s.object].brushes, s.mat, s.yaw });

		Scatter::Close();
		Selection::DeselectAllFaces();
		Selection::DeselectAll();	// the copies alone end up selected
		CmdCompound *cmd = new CmdCompound("Random Scatter");
		cmd->Complete(new CmdClone(pieces));
		if (grouped)
		{
			std::vector<Brush*> made;
			for (Brush *b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = b->Next())
				made.push_back(b);
			cmd->Complete(Groups::MakeGroupCmd(made, Groups::NewName()));
		}
		g_cmdQueue.Complete(cmd);
		WndMain_UpdateWindows(W_SCENE | W_ENTITY | W_TITLE);
	}

	// Enter builds, Esc closes, from any of the number fields
	LRESULT CALLBACK FieldProc(HWND wnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR, DWORD_PTR)
	{
		if (msg == WM_KEYDOWN && (wParam == VK_RETURN || wParam == VK_ESCAPE))
		{
			PostMessage(GetParent(wnd), WM_COMMAND, wParam == VK_RETURN ? IDOK : IDCANCEL, 0);
			return 0;
		}
		if (msg == WM_CHAR && (wParam == VK_RETURN || wParam == VK_ESCAPE))
			return 0;
		if (msg == WM_MOUSEWHEEL)
		{
			StepField(GetParent(wnd), GetDlgCtrlID(wnd), (short)HIWORD(wParam) > 0 ? 1 : -1);
			return 0;
		}
		return DefSubclassProc(wnd, msg, wParam, lParam);
	}

	INT_PTR CALLBACK ScatterProc(HWND dlg, UINT msg, WPARAM wParam, LPARAM lParam)
	{
		const int pad = 12, rowH = 22, rowGap = 5, labelW = 66, fieldW = 86, btnW = 56, btnH = 22, btnGap = 6, footerH = btnH + 18, clientW = 204;

		switch (msg)
		{
		case WM_INITDIALOG:
		{
			SetWindowTextA(dlg, "Random Scatter");
			// two whole lines of the UI font, whatever size it is set to
			TEXTMETRICA tm;
			HDC dc = GetDC(dlg);
			HGDIOBJ was = SelectObject(dc, Theme::UIFont());
			GetTextMetricsA(dc, &tm);
			SelectObject(dc, was);
			ReleaseDC(dlg, dc);
			const int statusH = 2 * tm.tmHeight + 2;
			const int clientH = pad + 6 * (rowH + rowGap) + statusH + footerH;
			RECT wr = { 0, 0, clientW, clientH };
			AdjustWindowRectEx(&wr, GetWindowLong(dlg, GWL_STYLE), FALSE, GetWindowLong(dlg, GWL_EXSTYLE));
			const int w = wr.right - wr.left, h = wr.bottom - wr.top;
			RECT around;
			GetWindowRect(g_hwndMain, &around);
			// centered over the main window
			SetWindowPos(dlg, HWND_TOP, (around.left + around.right - w) / 2, (around.top + around.bottom - h) / 2, w, h, SWP_NOACTIVATE);

			HINSTANCE inst = GetModuleHandle(NULL);
			auto make = [&](const char *cls, const char *text, DWORD style, int x, int y, int cw, int ch, int id)
			{
				HWND c = CreateWindowExA(0, cls, text, WS_CHILD | WS_VISIBLE | style, x, y, cw, ch, dlg, (HMENU)(INT_PTR)id, inst, NULL);
				SendMessage(c, WM_SETFONT, (WPARAM)Theme::UIFont(), FALSE);
				return c;
			};
			const char *labels[3] = { "Count", "Max tilt\xB0", "Sink" };
			const float vals[3] = { (float)count, maxTilt, sink };
			char val[32];
			int y = pad;
			for (int i = 0; i < 3; i++, y += rowH + rowGap)
			{
				make("STATIC", labels[i], SS_CENTERIMAGE, pad, y, labelW, rowH, -1);
				snprintf(val, sizeof(val), "%g", vals[i]);
				HWND f = make("EDIT", val, WS_TABSTOP | ES_AUTOHSCROLL, pad + labelW, y, fieldW, rowH, ID_COUNT + i);
				SendMessage(f, EM_SETLIMITTEXT, 8, 0);
				SetWindowSubclass(f, FieldProc, 1, 0);
				HWND sp = make(UPDOWN_CLASSA, "", UDS_ARROWKEYS | UDS_NOTHOUSANDS, pad + labelW + fieldW + 2, y, 20, rowH, ID_SPIN + i);
				SendMessage(sp, UDM_SETBUDDY, (WPARAM)f, 0);
				SendMessage(sp, UDM_SETRANGE32, -1000000, 1000000);
			}
			make("STATIC", "Rotate", SS_CENTERIMAGE, pad, y, labelW, rowH, -1);
			make("BUTTON", yawNames[yawMode], WS_TABSTOP | BS_PUSHBUTTON, pad + labelW, y, fieldW + 22, rowH, ID_YAW);
			y += rowH + rowGap;
			HWND a = make("BUTTON", "Avoid overlap", WS_TABSTOP | BS_AUTOCHECKBOX, pad, y, clientW - 2 * pad, rowH, ID_APART);
			SendMessage(a, BM_SETCHECK, apart ? BST_CHECKED : BST_UNCHECKED, 0);
			y += rowH + rowGap;
			HWND g = make("BUTTON", "Group the result", WS_TABSTOP | BS_AUTOCHECKBOX, pad, y, clientW - 2 * pad, rowH, ID_GROUP);
			SendMessage(g, BM_SETCHECK, grouped ? BST_CHECKED : BST_UNCHECKED, 0);
			y += rowH + rowGap;
			make("STATIC", "", 0, pad, y, clientW - 2 * pad, statusH, ID_STATUS);

			int bx = pad, by = clientH - footerH + (footerH - btnH) / 2;
			make("BUTTON", "Shuffle", WS_TABSTOP | BS_PUSHBUTTON, bx, by, btnW, btnH, ID_SHUFFLE);
			bx = clientW - pad - 2 * btnW - btnGap;
			make("BUTTON", "Build", WS_TABSTOP | BS_DEFPUSHBUTTON, bx, by, btnW, btnH, IDOK);
			make("BUTTON", "Cancel", WS_TABSTOP | BS_PUSHBUTTON, bx + btnW + btnGap, by, btnW, btnH, IDCANCEL);
			Theme::DarkDialog(dlg);
			Window::DarkTitleBar(dlg);
			SetTimer(dlg, 1, 200, NULL);	// the status follows the faces being clicked
			return TRUE;
		}
		case WM_TIMER:
			UpdateStatus(dlg);
			return TRUE;
		case WM_PAINT:
		{
			PAINTSTRUCT ps;
			HDC dc = BeginPaint(dlg, &ps);
			RECT r, footer;
			GetClientRect(dlg, &r);
			footer = r;
			footer.top = r.bottom - footerH;
			Theme::Fill(dc, footer, Theme::Panel);
			EndPaint(dlg, &ps);
			return TRUE;
		}
		case WM_COMMAND:
			if (HIWORD(wParam) == EN_CHANGE)
			{
				if (!loading)
				{
					ReadFields(dlg);
					Changed(dlg);
				}
				return TRUE;
			}
			if (HIWORD(wParam) != BN_CLICKED)
				break;
			switch (LOWORD(wParam))
			{
			case IDOK:
				Build(dlg);
				break;
			case IDCANCEL:
				Scatter::Close();
				break;
			case ID_YAW:
				yawMode = (yawMode + 1) % 3;
				SetDlgItemTextA(dlg, ID_YAW, yawNames[yawMode]);
				Changed(dlg);
				break;
			case ID_SHUFFLE:
				seed++;
				Changed(dlg);
				break;
			case ID_APART:
			case ID_GROUP:
				ReadFields(dlg);
				Changed(dlg);
				break;
			}
			return TRUE;
		case WM_NOTIFY:
		{
			NMHDR *nm = (NMHDR*)lParam;
			if (nm->code == UDN_DELTAPOS && nm->idFrom >= ID_SPIN && nm->idFrom < ID_SPIN + 3)
			{
				StepField(dlg, ID_COUNT + (int)nm->idFrom - ID_SPIN, ((NMUPDOWN*)lParam)->iDelta > 0 ? 1 : -1);
				SetWindowLongPtr(dlg, DWLP_MSGRESULT, TRUE);	// the field holds the value, not the spinner
				return TRUE;
			}
			break;
		}
		case WM_CLOSE:
			Scatter::Close();
			return TRUE;
		}
		INT_PTR result = 0;
		if (Theme::DialogMessage(dlg, msg, wParam, lParam, result))
			return result;
		return FALSE;
	}
}

bool Scatter::CanOpen()
{
	return Selection::g_selMode == sel_brush && Selection::HasBrushes();
}

void Scatter::Open()
{
	if (g_dlg)
	{
		SetForegroundWindow(g_dlg);
		return;
	}
	if (!CanOpen())
		return;
	TakeSources();
	struct alignas(4) { DLGTEMPLATE t; WORD menu, cls, title, pad; } tpl = {};
	tpl.t.style = WS_POPUP | WS_CAPTION | WS_CLIPCHILDREN | WS_SYSMENU | WS_VISIBLE | DS_SETFOREGROUND;
	loading = true;
	g_dlg = CreateDialogIndirectParamA(GetModuleHandle(NULL), &tpl.t, g_hwndMain, ScatterProc, 0);
	loading = false;
	if (g_dlg)
	{
		SetFocus(GetDlgItem(g_dlg, ID_COUNT));
		Changed(g_dlg);
	}
}

bool Scatter::Message(MSG *msg)
{
	return g_dlg && IsDialogMessage(g_dlg, msg);
}

void Scatter::Close()
{
	if (g_dlg)
	{
		HWND d = g_dlg;
		g_dlg = NULL;
		DestroyWindow(d);
	}
	WndMain_UpdateWindows(W_SCENE);
}

// translucent in the 3D view, outlines in the 2D views (same look as Clone Array)
void Scatter::DrawGhost(bool fill)
{
	if (!g_dlg)
		return;
	const std::vector<Object> objects = Resolve();
	const std::vector<Spot> spots = Spots(objects);
	if (spots.empty())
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

	for (int pass = 0; pass < (fill ? 2 : 1); pass++)
		for (const Spot &s : spots)
			for (Brush *b : objects[s.object].brushes)
			{
				const bool box = b->owner->IsPoint();
				const vec3 d = box ? vec3(s.mat * glm::vec4(b->Center(), 1.0f)) - b->Center() : vec3(0);
				for (Face *f = b->faces; f; f = f->fnext)
				{
					if (!f->HasWinding())
						continue;
					Winding &w = f->GetWinding();
					if (fill && pass == 0)
					{
						const float sh = 0.4f + 0.7f * FakeShade(f->plane.normal);
						glColor4f(std::min(1.0f, 0.5f * sh), std::min(1.0f, 0.85f * sh), std::min(1.0f, 1.0f * sh), 0.42f);
						glBegin(GL_POLYGON);
					}
					else
					{
						glColor4f(0.45f, 0.85f, 1.0f, 0.9f);
						glBegin(GL_LINE_LOOP);
					}
					for (int v = 0; v < w.Count(); v++)
					{
						const vec3 p = box ? w.Vertex(v)->point + d : vec3(s.mat * glm::vec4(w.Vertex(v)->point, 1.0f));
						glVertex3f(p.x, p.y, p.z);
					}
					glEnd();
				}
			}
	glPopAttrib();
}
