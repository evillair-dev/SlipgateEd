//==============================
//	Groups.cpp
//==============================

#include "pre.h"
#include "qe3.h"
#include "map.h"
#include "select.h"
#include "Command.h"
#include "Layers.h"
#include "Groups.h"
#include "Theme.h"

#include <set>
#include <algorithm>

namespace Groups
{
	std::map<int, std::string> names;
	bool dirty = false;

	static std::map<int, int> parents;			// child group -> the group around it, from TrenchBroom maps
	static std::map<Entity*, int> loadLayers;	// the layer of each group entity, read before Layers::AfterLoad eats the key
}

/*
========================================================================

UNDO

which group brushes are in is map data, so it goes on the undo queue.
brushes never move in memory, so keeping pointers is safe

========================================================================
*/
class CmdSetGroup : public Command
{
public:
	CmdSetGroup(const char *what, int group, int layer) : Command(what), group(group), layer(layer) {}

	void AddBrush(Brush *b)
	{
		if (!seen.insert(b).second)
			return;
		if (b->group == group && (layer < 0 || b->layer == layer))
			return;
		changes.push_back({ b, b->group, b->layer });
		state = LIVE;
	}

private:
	struct change_t { Brush *br; int oldGroup, oldLayer; };
	int group, layer;	// layer < 0 leaves layers alone
	std::vector<change_t> changes;
	std::set<Brush*> seen;

	void SetNew()
	{
		for (auto &c : changes)
		{
			c.br->group = group;
			if (layer >= 0)
				c.br->layer = layer;
		}
	}
	void SetOld() { for (auto &c : changes) { c.br->group = c.oldGroup; c.br->layer = c.oldLayer; } }
	void Do_Impl() { SetNew(); }
	void Redo_Impl() { SetNew(); }
	void Undo_Impl() { SetOld(); }
};

class CmdRenameGroups : public Command
{
public:
	CmdRenameGroups(const std::string &name, const std::vector<int> &ids) : Command("Rename Groups"), name(name)
	{
		for (int id : ids)
			if (Groups::Name(id) != name)
				old.push_back({ id, Groups::Name(id) });
		if (!old.empty())
			state = LIVE;
	}

private:
	std::string name;
	std::vector<std::pair<int, std::string>> old;

	void Do_Impl() { for (auto &o : old) Groups::names[o.first] = name; Groups::dirty = true; }
	void Redo_Impl() { Do_Impl(); }
	void Undo_Impl() { for (auto &o : old) Groups::names[o.first] = o.second; Groups::dirty = true; }
};

//========================================================================

void Groups::Reset()
{
	names.clear();
	parents.clear();
	loadLayers.clear();
	dirty = false;
}

std::string Groups::Name(int id)
{
	auto it = names.find(id);
	return it == names.end() ? std::string("Group") : it->second;
}

int Groups::NewId()
{
	int top = 0;
	for (auto &n : names)
		top = max(top, n.first);
	for (auto &l : Layers::list)
		top = max(top, l.id);
	for (Brush *list : { &g_map.brActive, &g_brSelectedBrushes })
		for (Brush *b = list->Next(); b != list; b = b->Next())
			top = max(top, b->group);
	return top + 1;
}

std::string Groups::NewName()
{
	std::set<std::string> used;
	for (auto &n : names)
		used.insert(n.second);
	for (int i = 1;; i++)
	{
		std::string s = "Group " + std::to_string(i);
		if (!used.count(s))
			return s;
	}
}

int Groups::EntityGroup(const Entity *e)
{
	if (e->brushes.ENext() == &e->brushes)
		return 0;
	return e->brushes.ENext()->group;
}

int Groups::Count(int id)
{
	int n = 0;
	for (Brush *list : { &g_map.brActive, &g_brSelectedBrushes })
		for (Brush *b = list->Next(); b != list; b = b->Next())
			if (b->group == id)
				n++;
	return n;
}

void Groups::Collect(std::vector<int> &ids)
{
	std::set<int> found;
	for (Brush *list : { &g_map.brActive, &g_brSelectedBrushes })
		for (Brush *b = list->Next(); b != list; b = b->Next())
			if (b->group)
				found.insert(b->group);
	ids.assign(found.begin(), found.end());
}

static std::set<int> SelectedGroups()
{
	std::set<int> ids;
	if (Selection::g_selMode == sel_face)
		return ids;
	for (Brush *b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = b->Next())
		if (b->group)
			ids.insert(b->group);
	return ids;
}

bool Groups::CanGroup() { return Selection::HasBrushes() && Selection::g_selMode != sel_face; }
bool Groups::CanUngroup() { return !SelectedGroups().empty(); }
bool Groups::CanMerge() { return SelectedGroups().size() > 1; }
bool Groups::CanRename() { return !SelectedGroups().empty(); }

//========================================================================

static void Groups_Changed()
{
	WndMain_UpdateWindows(W_SCENE | W_ENTITY | W_TITLE);
}

void Groups::GroupSelected(bool prompt)
{
	if (!CanGroup())
		return;

	std::string name = NewName();
	if (prompt && !Groups_Prompt(g_hwndMain, "Group Selected Objects", "Group name:", name))
		return;

	const int id = NewId();
	names[id] = name;
	CmdSetGroup *cmd = new CmdSetGroup("Group Objects", id, g_brSelectedBrushes.Next()->layer);
	for (Brush *b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = b->Next())
	{
		if (b->owner->IsWorld())
			cmd->AddBrush(b);
		else
			for (Brush *eb = b->owner->brushes.ENext(); eb != &b->owner->brushes; eb = eb->ENext())
				cmd->AddBrush(eb);
	}
	g_cmdQueue.Complete(cmd);
	Groups_Changed();
}

Command *Groups::MakeGroupCmd(const std::vector<Brush*> &brushes, const std::string &name)
{
	const int id = NewId();
	names[id] = name;
	CmdSetGroup *cmd = new CmdSetGroup("Group Objects", id, brushes.empty() ? -1 : brushes[0]->layer);
	for (Brush *b : brushes)
		cmd->AddBrush(b);
	dirty = true;
	return cmd;
}

void Groups::UngroupSelected()
{
	std::set<int> ids = SelectedGroups();
	if (ids.empty())
		return;

	CmdSetGroup *cmd = new CmdSetGroup("Ungroup Objects", 0, -1);
	for (Brush *list : { &g_map.brActive, &g_brSelectedBrushes })
		for (Brush *b = list->Next(); b != list; b = b->Next())
			if (ids.count(b->group))
				cmd->AddBrush(b);
	g_cmdQueue.Complete(cmd);
	Groups_Changed();
}

void Groups::MergeSelected()
{
	std::set<int> ids = SelectedGroups();
	if (ids.size() < 2)
		return;

	// the first group picked wins
	int target = 0;
	for (Brush *b = g_brSelectedBrushes.Prev(); b != &g_brSelectedBrushes && !target; b = b->Prev())
		target = b->group;
	int layer = 0;
	for (Brush *list : { &g_map.brActive, &g_brSelectedBrushes })
		for (Brush *b = list->Next(); b != list; b = b->Next())
			if (b->group == target)
				layer = b->layer;

	CmdSetGroup *cmd = new CmdSetGroup("Merge Groups", target, layer);
	for (Brush *list : { &g_map.brActive, &g_brSelectedBrushes })
		for (Brush *b = list->Next(); b != list; b = b->Next())
			if (ids.count(b->group))
				cmd->AddBrush(b);
	g_cmdQueue.Complete(cmd);
	Groups_Changed();
}

void Groups::RenameSelected()
{
	std::set<int> ids = SelectedGroups();
	if (ids.empty())
		return;

	std::string name = Name(*ids.begin());
	if (!Groups_Prompt(g_hwndMain, "Rename Groups", "Group name:", name))
		return;
	g_cmdQueue.Complete(new CmdRenameGroups(name, std::vector<int>(ids.begin(), ids.end())));
	Groups_Changed();
}

//========================================================================

void Groups::SelectGroup(int id)
{
	std::vector<Brush*> pick;
	for (Brush *b = g_map.brActive.Next(); b != &g_map.brActive; b = b->Next())
		if (b->group == id && !b->IsFiltered() && !Layers::IsFrozen(b->layer))
			pick.push_back(b);
	for (Brush *b : pick)
		Selection::SelectBrushSorted(b);
}

void Groups::DeselectGroup(int id)
{
	Brush *next;
	bool any = false;
	for (Brush *b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = next)
	{
		next = b->Next();
		if (b->group != id)
			continue;
		b->RemoveFromList();
		b->AddToList(g_map.brActive);
		any = true;
	}
	if (any)
		Selection::Changed();
}

bool Groups::IsSelected(int id)
{
	for (Brush *b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = b->Next())
		if (b->group == id)
			return true;
	return false;
}

int Groups::Remap(std::map<int, int> &made, int id)
{
	if (!id)
		return 0;
	auto it = made.find(id);
	if (it != made.end())
		return it->second;
	int n = NewId();
	names[n] = Name(id);
	made[id] = n;
	return n;
}

void Groups::Draw(std::vector<Info> &out)
{
	out.clear();
	std::map<int, int> at;
	for (int pass = 0; pass < 2; pass++)
	{
		Brush *list = pass ? &g_brSelectedBrushes : &g_map.brActive;
		for (Brush *b = list->Next(); b != list; b = b->Next())
		{
			if (!b->group || b->IsFiltered())
				continue;
			auto f = at.find(b->group);
			if (f == at.end())
			{
				at[b->group] = (int)out.size();
				out.push_back({ b->group, Name(b->group), b->mins, b->maxs, pass == 1 });
			}
			else
			{
				Info &i = out[f->second];
				i.mins = glm::min(i.mins, b->mins);
				i.maxs = glm::max(i.maxs, b->maxs);
				i.selected |= pass == 1;
			}
		}
	}
}

//========================================================================

/*
==================
Groups::AfterLoad

called with Layers::AfterLoad: TrenchBroom group entities give their brushes
to the world and go away; "_tb_group" keys become tags on the brushes. the
layer of a group entity is read first, because the layer pass removes the key
==================
*/
static bool IsGroupEntity(Entity *e)
{
	return e->GetKeyValue("classname") == "func_group" && e->GetKeyValue("_tb_type") == "_tb_group";
}

void Groups::PreLoad(Map &map)
{
	Reset();
	for (Entity *e = map.entities.Next(); e != &map.entities; e = e->Next())
		if (IsGroupEntity(e))
			loadLayers[e] = e->GetKeyValueInt("_tb_layer");
}

void Groups::AfterLoad(Map &map)
{
	int maxId = 0;
	for (Entity *e = map.entities.Next(); e != &map.entities; e = e->Next())
		maxId = max(maxId, e->GetKeyValueInt("_tb_id"));

	struct found_t { Entity *e; int id, layer; };
	std::vector<found_t> found;
	std::map<int, int> layerOf;
	for (Entity *e = map.entities.Next(); e != &map.entities; e = e->Next())
	{
		if (!IsGroupEntity(e))
			continue;
		int id = e->GetKeyValueInt("_tb_id");
		if (id <= 0 || names.count(id))
			id = ++maxId;	// broken or repeated id
		names[id] = e->GetKeyValue("_tb_name");
		if (names[id].empty())
			names[id] = NewName();
		int parent = e->GetKeyValueInt("_tb_group");
		if (parent > 0)
			parents[id] = parent;
		int layer = loadLayers.count(e) ? loadLayers[e] : 0;
		if (Layers::IndexOf(layer) < 0)
			layer = 0;
		layerOf[id] = layer;
		found.push_back({ e, id, layer });
	}

	for (auto &f : found)
	{
		Entity *e = f.e;
		while (e->brushes.ENext() != &e->brushes)
		{
			Brush *b = e->brushes.ENext();
			Entity::UnlinkBrush(b);
			map.world->LinkBrush(b, true);
			b->group = f.id;
			b->layer = f.layer;
		}
		delete e;
		map.numEntities--;
	}

	for (Entity *e = map.entities.Next(); e != &map.entities; e = e->Next())
	{
		std::string tag = e->GetKeyValue("_tb_group");
		if (tag.empty())
			continue;
		int id = atoi(tag.c_str());
		if (names.count(id))
			for (Brush *b = e->brushes.ENext(); b != &e->brushes; b = b->ENext())
			{
				b->group = id;
				b->layer = layerOf[id];
			}
		e->DeleteKeyValue("_tb_group");
	}

	loadLayers.clear();
	dirty = false;
}

static bool IsGroupEntity(Entity *e);

int Groups::PastedGroup(Entity *e, std::map<int, int> &made)
{
	if (!IsGroupEntity(e))
		return 0;
	int old = e->GetKeyValueInt("_tb_id");
	auto it = made.find(old);
	if (old > 0 && it != made.end())
		return it->second;
	int id = NewId();
	std::string name = e->GetKeyValue("_tb_name");
	names[id] = name.empty() ? NewName() : name;
	dirty = true;
	if (old > 0)
		made[old] = id;
	return id;
}

int Groups::Parent(int id)
{
	auto it = parents.find(id);
	return it == parents.end() || !names.count(it->second) ? 0 : it->second;
}

//========================================================================

/*
==================
Groups_Prompt

an empty in-memory dialog, like Theme::Message: the proc builds a label, a
one-line field and OK / Cancel
==================
*/
namespace
{
	struct prompt_t { const char *caption, *label; std::string *text; };

	INT_PTR CALLBACK PromptProc(HWND dlg, UINT msg, WPARAM wParam, LPARAM lParam)
	{
		const int pad = 20, labelH = 22, fieldH = 28, btnW = 88, btnH = 28, btnGap = 8, footerH = btnH + 24, clientW = 380;
		const int ID_FIELD = 4101;
		prompt_t *p = (prompt_t*)GetWindowLongPtr(dlg, DWLP_USER);

		switch (msg)
		{
		case WM_INITDIALOG:
		{
			p = (prompt_t*)lParam;
			SetWindowLongPtr(dlg, DWLP_USER, (LONG_PTR)p);
			SetWindowTextA(dlg, p->caption);

			int clientH = pad + labelH + 4 + fieldH + pad + footerH;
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
			x = max((int)mi.rcWork.left, min(x, (int)mi.rcWork.right - w));
			y = max((int)mi.rcWork.top, min(y, (int)mi.rcWork.bottom - h));
			SetWindowPos(dlg, NULL, x, y, w, h, SWP_NOZORDER | SWP_NOACTIVATE);

			HINSTANCE inst = GetModuleHandle(NULL);
			HWND label = CreateWindowExA(0, "STATIC", p->label, WS_CHILD | WS_VISIBLE, pad, pad, clientW - 2 * pad, labelH, dlg, (HMENU)(INT_PTR)-1, inst, NULL);
			HWND field = CreateWindowExA(0, "EDIT", p->text->c_str(), WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
				pad, pad + labelH + 4, clientW - 2 * pad, fieldH, dlg, (HMENU)(INT_PTR)ID_FIELD, inst, NULL);
			int bx = clientW - pad - 2 * btnW - btnGap, by = clientH - footerH + (footerH - btnH) / 2;
			HWND ok = CreateWindowExA(0, "BUTTON", "OK", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
				bx, by, btnW, btnH, dlg, (HMENU)(INT_PTR)IDOK, inst, NULL);
			HWND cancel = CreateWindowExA(0, "BUTTON", "Cancel", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
				bx + btnW + btnGap, by, btnW, btnH, dlg, (HMENU)(INT_PTR)IDCANCEL, inst, NULL);
			for (HWND c : { label, field, ok, cancel })
				SendMessage(c, WM_SETFONT, (WPARAM)Theme::UIFont(), FALSE);
			SendMessage(field, EM_SETLIMITTEXT, 64, 0);
			Theme::DarkDialog(dlg);
			Window::DarkTitleBar(dlg);
			SendMessage(dlg, DM_SETDEFID, IDOK, 0);
			SetFocus(field);
			SendMessage(field, EM_SETSEL, 0, -1);
			return FALSE;	// we set the focus
		}
		case WM_PAINT:
		{
			PAINTSTRUCT ps;
			HDC dc = BeginPaint(dlg, &ps);
			RECT r, footer;
			GetClientRect(dlg, &r);
			footer = r;
			footer.top = r.bottom - footerH;
			Theme::Fill(dc, footer, Theme::Panel);	// no darker band under the buttons: like the ImGui panels
			EndPaint(dlg, &ps);
			return TRUE;
		}
		case WM_COMMAND:
			if (HIWORD(wParam) != BN_CLICKED)
				break;
			if (LOWORD(wParam) == IDOK)
			{
				char buf[80];
				GetDlgItemTextA(dlg, ID_FIELD, buf, sizeof(buf));
				std::string s = buf;
				size_t a = s.find_first_not_of(" \t"), b = s.find_last_not_of(" \t");
				if (a == std::string::npos)
				{
					MessageBeep(MB_ICONEXCLAMATION);	// a group needs a name
					return TRUE;
				}
				for (char &c : s)
					if (c == '"' || c == '\\')
						c = '\'';	// would break the .map line
				*p->text = s.substr(a, b - a + 1);
				EndDialog(dlg, IDOK);
				return TRUE;
			}
			if (LOWORD(wParam) == IDCANCEL)
			{
				EndDialog(dlg, IDCANCEL);
				return TRUE;
			}
			return TRUE;
		}
		INT_PTR result = 0;
		if (Theme::DialogMessage(dlg, msg, wParam, lParam, result))
			return result;
		return FALSE;
	}
}

bool Groups_Prompt(HWND owner, const char *caption, const char *label, std::string &text)
{
	prompt_t p = { caption, label, &text };
	struct alignas(4) { DLGTEMPLATE t; WORD menu, cls, title, pad; } tpl = {};
	tpl.t.style = WS_POPUP | WS_CAPTION | WS_CLIPCHILDREN | WS_SYSMENU | DS_MODALFRAME | DS_SETFOREGROUND;
	tpl.t.dwExtendedStyle = WS_EX_DLGMODALFRAME;
	INT_PTR res = DialogBoxIndirectParamA(GetModuleHandle(NULL), &tpl.t, owner, PromptProc, (LPARAM)&p);
	return res == IDOK;
}
