//==============================
//	SelSets.cpp
//==============================

#include "pre.h"
#include "qe3.h"
#include "Theme.h"
#include "Log.h"
#include "WndMain.h"
#include "map.h"
#include "select.h"
#include "Groups.h"
#include "SelSets.h"

#include <algorithm>
#include <map>
#include <set>
#include <sstream>
#include <unordered_map>
#include <vector>

namespace
{
	struct Ref
	{
		unsigned brush;		// Brush::uid
		unsigned face;		// Face::uid, 0 in a brush set
		vec3 normal;		// last known facing: vertex and edge edits replace a brush's faces
	};
	struct Set
	{
		std::string name;
		bool faces;
		std::vector<Ref> refs;	// in selection order. members that are gone stay listed: an undo brings them back
	};

	// what the .map on disk holds. sets are written in these terms, so closing without saving can't break them
	struct DiskFace { unsigned uid; vec3 normal; float dist; };
	struct DiskBrush { vec3 mins, maxs; bool world; std::vector<DiskFace> faces; };

	std::vector<Set> g_sets;
	int g_active = -1;		// the last one picked or saved: Update, Rename and Delete act on it
	bool g_showing = false;	// the selection still is that set, so the box names it
	std::vector<unsigned> g_picked;	// what was selected when it was picked
	std::unordered_map<unsigned, DiskBrush> g_disk;
	HWND g_box, g_edit;

	const int ARROW = 18;	// width of the arrow at the right of the box

	template <class F> void ForEachBrush(F fn)
	{
		auto ent = [&](Entity *e) {
			for (Brush *b = e->brushes.ENext(); b != &e->brushes; b = b->ENext())
				fn(b);
		};
		if (g_map.world)
			ent(g_map.world);
		for (Entity *e = g_map.entities.Next(); e && e != &g_map.entities; e = e->Next())
			ent(e);
	}

	std::unordered_map<unsigned, Brush*> LiveBrushes()
	{
		std::unordered_map<unsigned, Brush*> live;
		ForEachBrush([&](Brush *b) { live[b->uid] = b; });
		return live;
	}

	// the face a member means now: itself, or the one facing most like it if an edit rebuilt the brush
	Face *FindFace(Brush *b, Ref &r)
	{
		Face *best = nullptr;
		float bestDot = 0.7f;
		for (Face *f = b->faces; f; f = f->fnext)
		{
			const vec3 n(f->plane.normal);
			if (f->uid == r.face)
			{
				r.normal = n;
				return f;
			}
			const float d = glm::dot(n, r.normal);
			if (d > bestDot && f->HasWinding())
			{
				bestDot = d;
				best = f;
			}
		}
		return best;
	}

	bool Capture(Set &s)
	{
		s.refs.clear();
		s.faces = Selection::NumFaces() > 0;
		if (s.faces)
		{
			for (Face *f : Selection::faces)
				s.refs.push_back({ f->owner->uid, f->uid, vec3(f->plane.normal) });
		}
		else
		{
			for (Brush *b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = b->Next())
				s.refs.push_back({ b->uid, 0, vec3(0) });
		}
		return !s.refs.empty();
	}

	int Find(const std::string &name)
	{
		for (size_t i = 0; i < g_sets.size(); i++)
			if (!_stricmp(g_sets[i].name.c_str(), name.c_str()))
				return (int)i;
		return -1;
	}

	std::string Trim(const std::string &s)
	{
		const size_t a = s.find_first_not_of(" \t"), b = s.find_last_not_of(" \t");
		return a == std::string::npos ? "" : s.substr(a, b - a + 1);
	}

	void Say(const std::string &s) { WndMain_Status(s.c_str(), 0); }

	std::string Plural(int n, const char *one, const char *many) { return std::to_string(n) + " " + (n == 1 ? one : many); }

	// "4 brushes, 2 entities": what is still in the map
	std::string Summary(const Set &s, const std::unordered_map<unsigned, Brush*> &live)
	{
		int brushes = 0, faces = 0;
		std::set<Entity*> ents;
		for (const Ref &r : s.refs)
		{
			auto it = live.find(r.brush);
			if (it == live.end())
				continue;
			if (s.faces)
				faces++;
			else if (it->second->owner->IsWorld())
				brushes++;
			else
				ents.insert(it->second->owner);
		}
		if (s.faces)
			return Plural(faces, "face", "faces");
		std::string t;
		if (brushes || ents.empty())
			t = Plural(brushes, "brush", "brushes");
		if (!ents.empty())
			t += (t.empty() ? "" : ", ") + Plural((int)ents.size(), "entity", "entities");
		return t;
	}

	void ShowActive()
	{
		if (g_edit && IsWindow(g_edit))
			SetWindowTextA(g_edit, g_showing && g_active >= 0 && g_active < (int)g_sets.size() ? g_sets[g_active].name.c_str() : "");
	}

	std::vector<unsigned> SelectedIds()
	{
		std::vector<unsigned> ids;
		if (Selection::NumFaces() > 0)
			for (Face *f : Selection::faces)
				ids.push_back(f->uid);
		else
			for (Brush *b = g_brSelectedBrushes.Next(); b && b != &g_brSelectedBrushes; b = b->Next())
				ids.push_back(b->uid);
		ids.push_back(Selection::NumFaces() > 0);
		std::sort(ids.begin(), ids.end() - 1);
		return ids;
	}

	// set i is what is selected now
	void SetActive(int i)
	{
		g_active = i;
		g_picked = SelectedIds();
		g_showing = true;
		ShowActive();
	}

	// written right away, so a crash doesn't lose it
	void Persist()
	{
		if (g_map.hasFilename)
			MapState::Store(g_map.name);
	}

	void SelectSet(int i, bool add)
	{
		Set &s = g_sets[i];
		std::unordered_map<unsigned, Brush*> live = LiveBrushes();
		if (!add || s.faces != (Selection::NumFaces() > 0))	// faces and brushes can't be selected together
			Selection::DeselectAll();

		int hidden = 0, gone = 0;
		if (s.faces)
		{
			Selection::g_selMode = sel_face;
			std::set<Face*> have(Selection::faces.begin(), Selection::faces.end());
			for (Ref &r : s.refs)
			{
				auto it = live.find(r.brush);
				Face *f = it == live.end() ? nullptr : FindFace(it->second, r);
				if (!f || !f->HasWinding())
					gone++;
				else if (it->second->IsFiltered() || !it->second->IsOnList(g_map.brActive))
					hidden++;
				else if (have.insert(f).second)
					Selection::SelectFace(f);
			}
			if (Selection::faces.empty())
				Selection::g_selMode = sel_brush;
		}
		else
		{
			// new ones go to the head of the selected list, so back to front keeps the order they were picked in
			for (auto r = s.refs.rbegin(); r != s.refs.rend(); ++r)
			{
				auto it = live.find(r->brush);
				if (it == live.end())
					gone++;
				else if (Selection::IsBrushSelected(it->second))
					continue;
				else if (it->second->IsFiltered() || !it->second->IsOnList(g_map.brActive))
					hidden++;
				else
					Selection::SelectBrush(it->second);
			}
		}
		Selection::Changed();
		Selection::HandleChange();
		if (add)
			SelSets::SelectionChanged();	// a mix of sets has no name
		else
			SetActive(i);
		WndMain_UpdateWindows(W_ALL);

		std::string msg = "Set \"" + s.name + "\": " + Summary(s, live);
		if (hidden)
			msg += ", " + std::to_string(hidden) + " hidden";
		if (gone)
			msg += ", " + std::to_string(gone) + " no longer in the map";
		Say(msg);
	}

	void SaveAs(const std::string &name)
	{
		Set s;
		s.name = name;
		if (!Capture(s))
		{
			Say("Select brushes, entities or faces first, then name the set");
			ShowActive();
			return;
		}
		g_sets.push_back(s);
		SetActive((int)g_sets.size() - 1);
		Persist();
		Say("Set \"" + name + "\" saved: " + Summary(s, LiveBrushes()));
	}

	// Enter in the box: a known name selects that set, a new one saves the selection
	void Enter()
	{
		char buf[80] = "";
		GetWindowTextA(g_edit, buf, sizeof(buf));
		const std::string name = Trim(buf);
		SetFocus(g_hwndMain);
		if (name.empty())
		{
			ShowActive();
			return;
		}
		const int i = Find(name);
		if (i >= 0)
			SelectSet(i, false);
		else
			SaveAs(name);
	}

	std::string MenuText(const std::string &s)
	{
		std::string o;
		for (char c : s)
			o += c == '&' ? std::string("&&") : std::string(1, c);
		return o;
	}

	void Menu()
	{
		enum { C_UPDATE = 1, C_RENAME, C_DELETE, C_SET = 100 };
		HMENU menu = CreatePopupMenu();
		if (g_sets.empty())
			AppendMenuA(menu, MF_STRING | MF_GRAYED, 0, "Type a name and press Enter to save the selection");
		else
		{
			const std::unordered_map<unsigned, Brush*> live = LiveBrushes();
			for (size_t i = 0; i < g_sets.size(); i++)
				AppendMenuA(menu, MF_STRING | (g_showing && (int)i == g_active ? MF_CHECKED : 0), C_SET + i,
					(MenuText(g_sets[i].name) + "\t" + Summary(g_sets[i], live)).c_str());
			if (g_active >= 0)
			{
				const std::string q = " \"" + MenuText(g_sets[g_active].name) + "\"";
				AppendMenuA(menu, MF_SEPARATOR, 0, NULL);
				AppendMenuA(menu, MF_STRING | (Selection::IsEmpty() ? MF_GRAYED : 0), C_UPDATE, ("Update" + q + " to Selection").c_str());
				AppendMenuA(menu, MF_STRING, C_RENAME, ("Rename" + q + "...").c_str());
				AppendMenuA(menu, MF_STRING, C_DELETE, ("Delete" + q).c_str());
			}
		}
		RECT r;
		GetWindowRect(g_box, &r);
		const int cmd = (int)TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_LEFTALIGN | TPM_TOPALIGN, r.left, r.bottom, 0, g_hwndMain, NULL);
		const bool shift = GetKeyState(VK_SHIFT) < 0;
		DestroyMenu(menu);

		if (cmd >= C_SET && cmd - C_SET < (int)g_sets.size())
			SelectSet(cmd - C_SET, shift);
		else if (cmd == C_UPDATE)
		{
			Set &s = g_sets[g_active];
			if (Capture(s))
			{
				SetActive(g_active);
				Persist();
				Say("Set \"" + s.name + "\" updated: " + Summary(s, LiveBrushes()));
			}
		}
		else if (cmd == C_RENAME)
		{
			std::string name = g_sets[g_active].name;
			if (Groups_Prompt(g_hwndMain, "Rename Selection Set", "Set name:", name))
			{
				name = Trim(name);
				const int other = Find(name);
				if (other >= 0 && other != g_active)
					Say("There is already a set \"" + name + "\"");
				else if (!name.empty())
				{
					g_sets[g_active].name = name;
					Persist();
				}
			}
			ShowActive();
		}
		else if (cmd == C_DELETE)
		{
			Say("Set \"" + g_sets[g_active].name + "\" deleted (the objects stay)");
			g_sets.erase(g_sets.begin() + g_active);
			g_active = -1;
			ShowActive();
			Persist();
		}
	}

	LRESULT CALLBACK EditProc(HWND wnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR id, DWORD_PTR)
	{
		switch (msg)
		{
		case WM_NCDESTROY:
			RemoveWindowSubclass(wnd, EditProc, id);
			break;
		case WM_KEYDOWN:
			if (wParam == VK_RETURN)
			{
				Enter();
				return 0;
			}
			if (wParam == VK_ESCAPE)
			{
				ShowActive();
				SetFocus(g_hwndMain);
				return 0;
			}
			if (wParam == VK_DOWN)
			{
				Menu();
				return 0;
			}
			break;
		case WM_CHAR:
			if (wParam == VK_RETURN || wParam == VK_ESCAPE || wParam == VK_TAB)
				return 0;	// no beep
			break;
		case WM_LBUTTONDOWN:
			if (GetFocus() != wnd)
			{	// the first click takes the whole name, ready to type a new one
				SetFocus(wnd);
				SendMessage(wnd, EM_SETSEL, 0, -1);
				return 0;
			}
			break;
		}
		return DefSubclassProc(wnd, msg, wParam, lParam);
	}

	void PaintBox(HWND wnd, HDC dc)
	{
		RECT r;
		GetClientRect(wnd, &r);
		Theme::Fill(dc, r, Theme::Panel);
		InflateRect(&r, 0, -3);
		Theme::Fill(dc, r, Theme::Field);
		Theme::Chevron(dc, r.right - ARROW / 2 - 1, (r.top + r.bottom) / 2, Theme::Text, 3);
	}

	LRESULT CALLBACK BoxProc(HWND wnd, UINT msg, WPARAM wParam, LPARAM lParam)
	{
		switch (msg)
		{
		case WM_ERASEBKGND:	// drawn here too: at startup the first WM_PAINT waits for the map to load, and the box stayed white
			PaintBox(wnd, (HDC)wParam);
			return 1;
		case WM_PAINT:
		{
			PAINTSTRUCT ps;
			PaintBox(wnd, BeginPaint(wnd, &ps));
			EndPaint(wnd, &ps);
			return 0;
		}
		case WM_CTLCOLOREDIT:
			SetTextColor((HDC)wParam, Theme::Text);
			SetBkColor((HDC)wParam, Theme::Field);
			return (LRESULT)Theme::Brush(Theme::Field);
		case WM_SETCURSOR:
			if ((HWND)wParam == wnd)
			{
				SetCursor(LoadCursor(NULL, IDC_ARROW));
				return TRUE;
			}
			break;
		case WM_LBUTTONDOWN:
			Menu();
			return 0;
		}
		return DefWindowProcA(wnd, msg, wParam, lParam);
	}

	// ---- sge_maps.cfg: name~B~brush,brush;name~F~brush normal dist,...;  a brush is "w|e mins maxs" ----

	std::string Encode(const std::string &s)
	{
		std::string o;
		char hex[4];
		for (unsigned char c : s)
			if (c < 32 || c == '~' || c == ';' || c == '%')
			{
				sprintf(hex, "%%%02X", c);
				o += hex;
			}
			else
				o += (char)c;
		return o;
	}

	std::string Decode(const std::string &s)
	{
		std::string o;
		for (size_t i = 0; i < s.size(); i++)
			if (s[i] == '%' && i + 2 < s.size())
			{
				o += (char)strtol(s.substr(i + 1, 2).c_str(), nullptr, 16);
				i += 2;
			}
			else
				o += s[i];
		return o;
	}

	bool Near(const vec3 &a, const vec3 &b, float eps)
	{
		return fabsf(a[0] - b[0]) < eps && fabsf(a[1] - b[1]) < eps && fabsf(a[2] - b[2]) < eps;
	}
}

HWND SelSets::CreateBox(HWND parent, HINSTANCE inst, int height, int &width)
{
	static bool registered = false;
	if (!registered)
	{
		WNDCLASSA wc = {};
		wc.lpfnWndProc = BoxProc;
		wc.hInstance = inst;
		wc.hbrBackground = Theme::Brush(Theme::Field);
		wc.lpszClassName = "sgeSelSets";
		RegisterClassA(&wc);
		registered = true;
	}
	width = 140;
	g_box = CreateWindowExA(0, "sgeSelSets", NULL, WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN, 0, 0, width, height, parent, NULL, inst, NULL);
	int textH = 18;
	if (HDC dc = GetDC(g_box))
	{
		HGDIOBJ old = SelectObject(dc, Theme::UIFont());
		TEXTMETRICA tm;
		if (GetTextMetricsA(dc, &tm))
			textH = tm.tmHeight;
		SelectObject(dc, old);
		ReleaseDC(g_box, dc);
	}
	g_edit = CreateWindowExA(0, "EDIT", "", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
		6, (height - textH) / 2, width - ARROW - 8, textH, g_box, NULL, inst, NULL);
	SendMessage(g_edit, WM_SETFONT, (WPARAM)Theme::UIFont(), FALSE);
	SendMessage(g_edit, EM_LIMITTEXT, 40, 0);
	SendMessageW(g_edit, 0x1501 /*EM_SETCUEBANNER*/, FALSE, (LPARAM)L"Selection set");
	SetWindowSubclass(g_edit, EditProc, 1, 0);
	ShowActive();
	return g_box;
}

bool SelSets::Typing(HWND wnd) { return wnd && wnd == g_edit; }

// the name leaves the box once something else is selected, so a new name reads as a new set
void SelSets::SelectionChanged()
{
	if (g_active < 0 || g_active >= (int)g_sets.size())
		return;
	const bool same = SelectedIds() == g_picked;
	if (same == g_showing)
		return;
	if (g_edit && GetFocus() == g_edit)
	{	// don't wipe a name being typed
		char buf[80] = "";
		GetWindowTextA(g_edit, buf, sizeof(buf));
		if (g_sets[g_active].name != buf && buf[0])
		{
			g_showing = same;
			return;
		}
	}
	g_showing = same;
	ShowActive();
}

void SelSets::Clear()
{
	g_sets.clear();
	g_disk.clear();
	g_active = -1;
	g_showing = false;
	ShowActive();
}

void SelSets::Snapshot()
{
	g_disk.clear();
	ForEachBrush([](Brush *b) {
		DiskBrush &d = g_disk[b->uid];
		d.mins = b->mins;
		d.maxs = b->maxs;
		d.world = b->owner->IsWorld();
		for (Face *f = b->faces; f; f = f->fnext)
			d.faces.push_back({ f->uid, vec3(f->plane.normal), (float)f->plane.dist });
	});
}

std::string SelSets::ToString()
{
	std::string out;
	char buf[256];
	for (const Set &s : g_sets)
	{
		out += Encode(s.name) + (s.faces ? "~F~" : "~B~");
		bool first = true;
		for (const Ref &r : s.refs)
		{
			auto it = g_disk.find(r.brush);
			if (it == g_disk.end())
				continue;	// not in the saved map (yet): written at the next save
			const DiskBrush &d = it->second;
			const DiskFace *face = nullptr;
			if (s.faces)
			{
				float best = 0.7f;
				for (const DiskFace &f : d.faces)
				{
					const float dot = f.uid == r.face ? 2.0f : glm::dot(f.normal, r.normal);
					if (dot > best)
					{
						best = dot;
						face = &f;
					}
				}
				if (!face)
					continue;
			}
			if (!first)
				out += ',';
			first = false;
			sprintf(buf, "%c %.7g %.7g %.7g %.7g %.7g %.7g", d.world ? 'w' : 'e', d.mins[0], d.mins[1], d.mins[2], d.maxs[0], d.maxs[1], d.maxs[2]);
			out += buf;
			if (face)
			{
				sprintf(buf, " %.5f %.5f %.5f %.7g", face->normal[0], face->normal[1], face->normal[2], face->dist);
				out += buf;
			}
		}
		out += ';';
	}
	return out;
}

void SelSets::FromString(const std::string &str)
{
	g_sets.clear();
	g_active = -1;
	g_showing = false;

	std::unordered_multimap<int, unsigned> byX;	// brushes by their left edge, in whole units
	if (!str.empty())
		for (auto &p : g_disk)
			byX.emplace((int)floorf(p.second.mins[0]), p.first);

	std::stringstream sets(str);
	std::string line;
	while (std::getline(sets, line, ';'))
	{
		const size_t a = line.find('~');
		if (a == std::string::npos || a + 2 >= line.size())
			continue;
		Set s;
		s.name = Decode(line.substr(0, a));
		s.faces = line[a + 1] == 'F';
		std::set<unsigned> used;	// two brushes in the same place each get their own
		std::stringstream items(line.substr(a + 3));
		std::string item;
		while (std::getline(items, item, ','))
		{
			char kind;
			vec3 lo, hi, n(0);
			float dist = 0;
			const int got = sscanf(item.c_str(), "%c %f %f %f %f %f %f %f %f %f %f", &kind,
				&lo[0], &lo[1], &lo[2], &hi[0], &hi[1], &hi[2], &n[0], &n[1], &n[2], &dist);
			if (got != (s.faces ? 11 : 7))
				continue;
			bool found = false;
			const int x = (int)floorf(lo[0]);
			for (int k = x - 1; k <= x + 1 && !found; k++)
			{
				auto range = byX.equal_range(k);
				for (auto it = range.first; it != range.second && !found; ++it)
				{
					const DiskBrush &d = g_disk[it->second];
					if (d.world != (kind == 'w') || !Near(d.mins, lo, 0.1f) || !Near(d.maxs, hi, 0.1f))
						continue;
					if (!s.faces)
					{
						if (!used.insert(it->second).second)
							continue;
						s.refs.push_back({ it->second, 0, vec3(0) });
						found = true;
						continue;
					}
					for (const DiskFace &f : d.faces)
						if (glm::dot(f.normal, n) > 0.999f && fabsf(f.dist - dist) < 0.2f && used.insert(f.uid).second)
						{
							s.refs.push_back({ it->second, f.uid, f.normal });
							found = true;
							break;
						}
				}
			}
		}
		if (!s.name.empty())
			g_sets.push_back(s);
	}
	ShowActive();
}
