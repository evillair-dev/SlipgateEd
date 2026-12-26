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
#include "ImGuiHost.h"
#include "syslib.h"
#include "imgui/imgui.h"

#include <algorithm>
#include <functional>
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
	HWND g_bar;		// the toolbar's band: the sets window's icon, then the box
	HWND g_box, g_edit;
	int g_iconW;	// width of the icon's part
	bool g_hot;		// the mouse is over the icon

	void RefreshPanel();	// the sets window lists them again
	void TogglePanel();
	bool PanelOpen();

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
		RefreshPanel();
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
		RefreshPanel();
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

	// set i holds something else than before
	void SetChanged(int i)
	{
		if (i == g_active)
		{	// the selection may not be it any more
			g_showing = false;
			g_picked.clear();
			ShowActive();
		}
		Persist();
		Say("Set \"" + g_sets[i].name + "\": " + Summary(g_sets[i], LiveBrushes()));
	}

	void DeleteSet(int i)
	{
		Say("Set \"" + g_sets[i].name + "\" deleted (the objects stay)");
		g_sets.erase(g_sets.begin() + i);
		if (g_active == i)
			g_active = -1;
		else if (g_active > i)
			g_active--;
		ShowActive();
		Persist();
	}

	// false: another set has that name
	bool RenameSet(int i, const std::string &to)
	{
		const std::string name = Trim(to);
		const int other = Find(name);
		if (other >= 0 && other != i)
		{
			Say("There is already a set \"" + name + "\"");
			return false;
		}
		if (!name.empty() && name != g_sets[i].name)
		{
			g_sets[i].name = name;
			ShowActive();
			Persist();
		}
		return true;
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

	// what is selected joins set i, or leaves it
	void AddSelection(int i)
	{
		Set now, &s = g_sets[i];
		if (!Capture(now))
			return;
		if (now.faces != s.faces)
		{
			Say(s.faces ? "\"" + s.name + "\" is a set of faces: select faces to add" : "\"" + s.name + "\" is a set of brushes and entities: select those to add");
			return;
		}
		std::set<std::pair<unsigned, unsigned>> have;
		for (const Ref &r : s.refs)
			have.insert({ r.brush, r.face });
		for (const Ref &r : now.refs)
			if (have.insert({ r.brush, r.face }).second)
				s.refs.push_back(r);
		SetChanged(i);
	}

	void RemoveSelection(int i)
	{
		Set now, &s = g_sets[i];
		if (!Capture(now) || now.faces != s.faces)
			return;
		std::set<std::pair<unsigned, unsigned>> out;
		for (const Ref &r : now.refs)
			out.insert({ r.brush, r.face });
		std::vector<Ref> left;
		for (const Ref &r : s.refs)
			if (!out.count({ r.brush, r.face }))
				left.push_back(r);
		if (left.empty())
		{
			Say("That would leave \"" + s.name + "\" empty. Delete the set instead");
			return;
		}
		s.refs = left;
		SetChanged(i);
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
		TPMPARAMS around = { sizeof(around) };	// opens above the box when there is no room below it
		GetWindowRect(g_box, &around.rcExclude);
		const RECT r = around.rcExclude;
		const int cmd = (int)TrackPopupMenuEx(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_LEFTALIGN | TPM_TOPALIGN | TPM_VERTICAL, r.left, r.bottom, g_hwndMain, &around);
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
				RenameSet(g_active, name);
			ShowActive();
		}
		else if (cmd == C_DELETE)
			DeleteSet(g_active);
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
		case WM_MBUTTONDOWN:	// drags the toolbar
			return SendMessage(GetParent(wnd), msg, wParam, lParam);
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
		case WM_MBUTTONDOWN:	// drags the toolbar
			return SendMessage(GetParent(wnd), msg, wParam, lParam);
		case WM_LBUTTONDOWN:
			Menu();
			return 0;
		}
		return DefWindowProcA(wnd, msg, wParam, lParam);
	}

	// ---- the icon that opens the sets window: beside the box, or on its own while the toolbar is on the left or right ----

	const int ICON_CELL = 61;	// in toolbar48.bmp

	void PaintIcon(HWND wnd, HDC dc)
	{
		RECT r;
		GetClientRect(wnd, &r);
		Theme::Fill(dc, r, Theme::Panel);
		r.right = g_iconW;
		if (g_hot)
		{	// the toolbar buttons' outline
			RECT o = r;
			InflateRect(&o, -1, -1);
			Theme::RoundFill(dc, o, 4, Theme::Accent, Theme::Panel);
			InflateRect(&o, -1, -1);
			Theme::RoundFill(dc, o, 3, Theme::Panel, Theme::Accent);
		}
		if (HIMAGELIST icons = (HIMAGELIST)SendMessage(g_hwndToolbar[2], TB_GETIMAGELIST, 0, 0))
		{
			int w = 0, h = 0;
			ImageList_GetIconSize(icons, &w, &h);
			ImageList_Draw(icons, ICON_CELL, dc, (r.right - w) / 2, (r.bottom - h) / 2, ILD_TRANSPARENT);
		}
		if (PanelOpen())
		{	// on, like the toolbar's toggles
			RECT ul = { r.left + 2, r.bottom - 2, r.right - 2, r.bottom };
			Theme::Fill(dc, ul, Theme::Accent);
		}
	}

	LRESULT CALLBACK BarProc(HWND wnd, UINT msg, WPARAM wParam, LPARAM lParam)
	{
		switch (msg)
		{
		case WM_ERASEBKGND:	// drawn here too, like the box
			PaintIcon(wnd, (HDC)wParam);
			return 1;
		case WM_PAINT:
		{
			PAINTSTRUCT ps;
			PaintIcon(wnd, BeginPaint(wnd, &ps));
			EndPaint(wnd, &ps);
			return 0;
		}
		case WM_MOUSEMOVE:
			if (!g_hot)
			{
				TRACKMOUSEEVENT track = { sizeof(track), TME_LEAVE, wnd, 0 };
				TrackMouseEvent(&track);
				g_hot = true;
				InvalidateRect(wnd, NULL, FALSE);
			}
			return 0;
		case WM_MOUSELEAVE:
			g_hot = false;
			InvalidateRect(wnd, NULL, FALSE);
			return 0;
		case WM_LBUTTONDOWN:
			TogglePanel();
			return 0;
		case WM_MBUTTONDOWN:	// drags the toolbar it's in
			return SendMessage(GetParent(wnd), msg, wParam, lParam);
		}
		return DefWindowProcA(wnd, msg, wParam, lParam);
	}

	// ---- the sets window: a floating list to organize them, after 3ds Max's Named Selection Sets ----

	ImU32 Ink(COLORREF c, int a = 255) { return IM_COL32(GetRValue(c), GetGValue(c), GetBValue(c), a); }

	enum { I_NEW, I_DELETE, I_ADD, I_REMOVE, I_SELECT };

	void DrawPanelIcon(ImDrawList *dl, int kind, ImVec2 c, ImU32 ink, ImU32 mark)
	{
		c = ImVec2(floorf(c.x), floorf(c.y));
		auto box = [&](float x0, float y0, float x1, float y1, ImU32 col) { dl->AddRectFilled(ImVec2(c.x + x0, c.y + y0), ImVec2(c.x + x1, c.y + y1), col); };
		switch (kind)
		{
		case I_NEW:	// the list, and a plus
			box(-7, -6, 5, -4, ink);
			box(-7, -2, 1, 0, ink);
			box(-7, 2, -1, 4, ink);
			box(3, -1, 5, 7, mark);
			box(0, 2, 8, 4, mark);
			break;
		case I_DELETE:
			dl->AddLine(ImVec2(c.x - 5, c.y - 5), ImVec2(c.x + 5, c.y + 5), ink, 2);
			dl->AddLine(ImVec2(c.x + 5, c.y - 5), ImVec2(c.x - 5, c.y + 5), ink, 2);
			break;
		case I_ADD:
			box(-1, -6, 1, 6, ink);
			// fall through
		case I_REMOVE:
			box(-6, -1, 6, 1, ink);
			break;
		case I_SELECT:	// an arrow
			dl->AddTriangleFilled(ImVec2(c.x - 4, c.y - 7), ImVec2(c.x + 6, c.y + 3), ImVec2(c.x - 4, c.y + 6), ink);
			break;
		}
	}

	class SetsPanel : public ImGuiHost
	{
	public:
		SetsPanel()
		{
			name = (char*)"SelectionSets";
			vbits = W_XY;
			minWidth = 190;
			minHeight = 140;
			floating = true;
		}

		void Initialize()
		{
			Create();
			SetTitle("Selection Sets");
			wndPos_t saved;
			LONG size = sizeof(saved);
			if (!Sys_RegistryLoadInfo("SelectionSets0_float", &saved, &size))
			{	// first time: small, beside its icon or under its box
				RECT r;
				GetWindowRect(g_bar, &r);
				const int w = 240, h = 260;
				MONITORINFO mi = { sizeof(mi) };
				GetMonitorInfo(MonitorFromWindow(g_bar, MONITOR_DEFAULTTONEAREST), &mi);
				const int pos = WndMain_ToolbarPos();
				int x = pos == TOOLBAR_LEFT ? r.right + 8 : pos == TOOLBAR_RIGHT ? r.left - w - 8 : r.left;
				int y = pos == TOOLBAR_TOP ? r.bottom + 8 : pos == TOOLBAR_BOTTOM ? r.top - h - 8 : r.top;
				x = max((int)mi.rcWork.left, min(x, (int)mi.rcWork.right - w));
				y = max((int)mi.rcWork.top, min(y, (int)mi.rcWork.bottom - h - 8));
				Window::SetPosition(x, y, x + w, y + h, false);
			}
		}

		void ForceUpdate() override { Refresh(); }

		void Refresh()
		{
			if (!wHwnd || !IsWindowVisible(wHwnd))
				return;
			stale = true;
			Redraw();
		}

	protected:
		int cur = -1;				// the lit row: what the buttons work on
		bool stale = true;
		std::vector<std::string> sums;	// "4 brushes" per set
		int editing = -1;			// the row being named
		bool editFocus = false;
		char editBuf[41] = "";
		int drag = -1;				// the row being dragged to another place
		bool moved = false;			// it has changed places
		std::vector<std::function<void()>> todo;

		// work for after the frame: windows and lists must not change while ImGui draws
		void Later(std::function<void()> f)
		{
			todo.push_back(std::move(f));
			PostMessage(wHwnd, WM_APP + 7, 0, 0);
		}

		void OnShow() override { Refresh(); }

		void StartEdit(int i)
		{
			editing = i;
			editFocus = true;
			strncpy(editBuf, g_sets[i].name.c_str(), sizeof(editBuf) - 1);
			editBuf[sizeof(editBuf) - 1] = 0;
		}

		void NewSet()
		{
			std::string name;
			for (int n = 1; name.empty() || Find(name) >= 0; n++)
				name = "Set " + std::to_string(n);
			const size_t before = g_sets.size();
			SaveAs(name);
			if (g_sets.size() > before)
			{
				cur = (int)g_sets.size() - 1;
				StartEdit(cur);
			}
		}

		bool Button(int icon, const char *tip, bool enabled)
		{
			const ImVec2 p = ImGui::GetCursorScreenPos(), size(26, 22);
			ImGui::PushID(icon);
			const bool hit = ImGui::InvisibleButton("##button", size) && enabled;
			ImGui::PopID();
			const bool hot = ImGui::IsItemHovered();
			ImDrawList *dl = ImGui::GetWindowDrawList();
			if (hot && enabled)
				dl->AddRectFilled(p, ImVec2(p.x + size.x, p.y + size.y), ImGui::GetColorU32(ImGuiCol_ButtonHovered), 3);
			DrawPanelIcon(dl, icon, ImVec2(p.x + size.x * 0.5f, p.y + size.y * 0.5f), Ink(Theme::Text, enabled ? (hot ? 255 : 190) : 60), Ink(Theme::Accent, enabled ? 255 : 60));
			if (hot)
				ImGui::SetTooltip("%s", tip);
			ImGui::SameLine(0, 2);
			return hit;
		}

		void Draw() override
		{
			const int count = (int)g_sets.size();
			if (stale || (int)sums.size() != count)
			{
				stale = false;
				sums.clear();
				const std::unordered_map<unsigned, Brush*> live = LiveBrushes();
				for (const Set &s : g_sets)
					sums.push_back(Summary(s, live));
			}
			if (cur >= count)
				cur = -1;
			if (editing >= count)
				editing = -1;

			const ImGuiIO &io = ImGui::GetIO();
			ImGui::SetNextWindowPos(ImVec2(0, 0));
			ImGui::SetNextWindowSize(io.DisplaySize);
			ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(5, 5));
			ImGui::Begin("##selsets", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoMove
				| ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBringToFrontOnFocus);
			ImGui::PopStyleVar();

			const bool any = !Selection::IsEmpty(), on = cur >= 0 && editing < 0;
			const int at = cur;
			if (Button(I_NEW, "New set from the selection", any && editing < 0))
				Later([this]() { NewSet(); });
			if (Button(I_DELETE, "Delete the set (its objects stay)", on))
				Later([at]() { DeleteSet(at); });
			if (Button(I_ADD, "Add the selection to the set", on && any))
				Later([at]() { AddSelection(at); });
			if (Button(I_REMOVE, "Remove the selection from the set", on && any))
				Later([at]() { RemoveSelection(at); });
			if (Button(I_SELECT, "Select what is in the set, same as a double-click (Shift adds)", on))
			{
				const bool add = io.KeyShift;
				Later([at, add]() { SelectSet(at, add); });
			}
			ImGui::NewLine();
			DrawList();
			ImGui::End();
		}

		void DrawList()
		{
			const float fs = ImGui::GetFontSize(), rh = floorf(fs + 5);
			ImGui::PushStyleColor(ImGuiCol_ChildBg, Ink(Theme::Field));
			ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(1, 1));
			ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
			ImGui::BeginChild("##list", ImVec2(0, 0), ImGuiChildFlags_Borders);
			ImDrawList *dl = ImGui::GetWindowDrawList();
			const float w = max(1.0f, ImGui::GetContentRegionAvail().x);
			if (g_sets.empty())
			{
				ImGui::SetCursorPos(ImVec2(8, 6));
				ImGui::PushTextWrapPos(w - 8);
				ImGui::TextDisabled("Select something, then the first button makes a set of it");
				ImGui::PopTextWrapPos();
			}
			if (cur >= 0 && editing < 0 && ImGui::IsKeyPressed(ImGuiKey_F2, false))
				StartEdit(cur);
			if (drag >= (int)g_sets.size() || !ImGui::IsMouseDown(ImGuiMouseButton_Left))
			{
				if (drag >= 0 && moved)
					Later([]() { Persist(); });
				drag = -1;
			}
			if (drag >= 0 && editing < 0 && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 4))
			{	// the dragged row trades places with its neighbours until it is under the mouse
				const int to = max(0, min((int)g_sets.size() - 1, (int)floorf((ImGui::GetIO().MousePos.y - ImGui::GetCursorScreenPos().y) / rh)));
				for (; drag != to; drag += to > drag ? 1 : -1)
				{
					const int next = drag + (to > drag ? 1 : -1);
					std::swap(g_sets[drag], g_sets[next]);
					std::swap(sums[drag], sums[next]);
					if (g_active == drag)
						g_active = next;
					else if (g_active == next)
						g_active = drag;
					cur = next;
					moved = true;
				}
			}
			for (int i = 0; i < (int)g_sets.size(); i++)
			{
				const ImVec2 p = ImGui::GetCursorScreenPos();
				ImGui::PushID(i);
				if (i == editing)
				{	// Enter or clicking elsewhere keeps the name, Esc drops it (ImGui puts the old one back)
					const bool first = editFocus;
					if (editFocus)
						ImGui::SetKeyboardFocusHere();
					editFocus = false;
					ImGui::SetNextItemWidth(w);
					ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(6, floorf((rh - fs) * 0.5f)));
					ImGui::InputText("##name", editBuf, sizeof(editBuf), ImGuiInputTextFlags_AutoSelectAll);
					ImGui::PopStyleVar();
					if (!first && ImGui::IsItemDeactivated())
					{
						const std::string to = editBuf;
						editing = -1;
						Later([i, to]() { if (i < (int)g_sets.size()) RenameSet(i, to); });
					}
					ImGui::SetCursorScreenPos(p);
					ImGui::Dummy(ImVec2(w, rh));
					ImGui::PopID();
					continue;
				}
				ImGui::InvisibleButton("##row", ImVec2(w, rh));
				const bool hot = ImGui::IsItemHovered();
				if (ImGui::IsItemActivated())
				{
					cur = drag = i;
					moved = false;
				}
				if (hot && editing < 0 && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
				{
					const bool add = ImGui::GetIO().KeyShift;
					Later([i, add]() { if (i < (int)g_sets.size()) SelectSet(i, add); });
				}
				const bool lit = i == cur;
				if (lit || hot)
					dl->AddRectFilled(p, ImVec2(p.x + w, p.y + rh), ImGui::GetColorU32(lit ? ImGuiCol_Header : ImGuiCol_HeaderHovered, lit ? 1.0f : 0.6f));
				if (lit)
					dl->AddRectFilled(p, ImVec2(p.x + 3, p.y + rh), Ink(Theme::Accent));
				const float ty = p.y + floorf((rh - fs) * 0.5f), sw = ImGui::CalcTextSize(sums[i].c_str()).x;
				const bool selected = g_showing && i == g_active;	// the selection is this set
				const ImVec4 clip(p.x, p.y, p.x + w - sw - 14, p.y + rh);
				dl->AddText(ImGui::GetFont(), fs, ImVec2(p.x + 8, ty), Ink(selected ? Theme::Accent : Theme::Text), g_sets[i].name.c_str(), nullptr, 0.0f, &clip);
				dl->AddText(ImVec2(p.x + w - sw - 6, ty), Ink(Theme::Text, 110), sums[i].c_str());
				ImGui::PopID();
			}
			ImGui::EndChild();
			ImGui::PopStyleVar(2);
			ImGui::PopStyleColor();
		}

		int WindowProcedure(UINT uMsg, WPARAM wParam, LPARAM lParam) override
		{
			if (uMsg == WM_GETDLGCODE)
				return DLGC_WANTALLKEYS | DLGC_WANTCHARS | DLGC_WANTARROWS | DLGC_WANTTAB;
			if (uMsg == WM_SETTEXT && (!lParam || !*(const char*)lParam))
				return TRUE;	// Esc while typing clears the text of the focused window (main loop): this one's is its title
			if (uMsg == WM_WINDOWPOSCHANGED)
				InvalidateRect(g_bar, NULL, FALSE);	// the icon's underline follows it opening and closing
			if (uMsg == WM_APP + 7)
			{
				std::vector<std::function<void()>> run;
				run.swap(todo);
				for (auto &f : run)
					f();
				Refresh();
				return 0;
			}
			return ImGuiHost::WindowProcedure(uMsg, wParam, lParam);
		}

		int OnMessage(UINT uMsg, WPARAM wParam, LPARAM lParam) override
		{
			if (uMsg == WM_KEYDOWN && !WantsTyping())
			{
				if (wParam == VK_F2 && cur >= 0)
					return 0;	// names the row (DrawList)
				return QE_KeyDown((int)wParam, (int)lParam);
			}
			return 1;
		}
	};
	SetsPanel *g_panel;

	void RefreshPanel()
	{
		if (g_panel)
			g_panel->Refresh();
	}

	bool PanelOpen() { return g_panel && g_panel->IsOpen(); }

	void TogglePanel()
	{
		if (!g_panel)
		{
			g_panel = new SetsPanel();
			g_panel->Initialize();
		}
		if (g_panel->IsOpen())
			g_panel->Hide();
		else
		{
			g_panel->Show();
			g_panel->Focus();
		}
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

HWND SelSets::CreateBox(HWND parent, HINSTANCE inst, int iconW, int height, int &width)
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
		wc.lpfnWndProc = BarProc;
		wc.hbrBackground = NULL;
		wc.hCursor = LoadCursor(NULL, IDC_ARROW);
		wc.lpszClassName = "sgeSelSetsBar";
		RegisterClassA(&wc);
		registered = true;
	}
	const int boxW = 140;
	g_iconW = iconW;
	width = iconW + 2 + boxW;
	g_bar = CreateWindowExA(0, "sgeSelSetsBar", NULL, WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN, 0, 0, width, height, parent, NULL, inst, NULL);
	g_box = CreateWindowExA(0, "sgeSelSets", NULL, WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN, iconW + 2, 0, boxW, height, g_bar, NULL, inst, NULL);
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
		6, (height - textH) / 2, boxW - ARROW - 8, textH, g_box, NULL, inst, NULL);
	SendMessage(g_edit, WM_SETFONT, (WPARAM)Theme::UIFont(), FALSE);
	SendMessage(g_edit, EM_LIMITTEXT, 40, 0);
	SendMessageW(g_edit, 0x1501 /*EM_SETCUEBANNER*/, FALSE, (LPARAM)L"Selection set");
	SetWindowSubclass(g_edit, EditProc, 1, 0);
	ShowActive();

	HWND tips = CreateWindowExA(WS_EX_TOPMOST, TOOLTIPS_CLASSA, NULL, WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX, 0, 0, 0, 0, g_bar, NULL, inst, NULL);
	TOOLINFOA ti = { sizeof(ti) };	// the box is a window of its own, so this only shows over the icon
	ti.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
	ti.hwnd = g_bar;
	ti.uId = (UINT_PTR)g_bar;
	ti.lpszText = (LPSTR)"Selection Sets window";
	SendMessageA(tips, TTM_ADDTOOLA, 0, (LPARAM)&ti);
	return g_bar;
}

void SelSets::SetCompact(bool compact)
{
	if (g_box)
		ShowWindow(g_box, compact ? SW_HIDE : SW_SHOW);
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
