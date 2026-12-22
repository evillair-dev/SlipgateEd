//==============================
//	Outliner.cpp
//	every entity of the map in one panel: search, type filters, hide/show, keys (F3)
//==============================

#include "pre.h"
#include "qe3.h"
#include "Outliner.h"
#include "Theme.h"
#include "ImGuiHost.h"
#include "WndMain.h"
#include "WndEntity.h"
#include "CmdSetKeyvalue.h"
#include "EPair.h"
#include "entclass.h"
#include "select.h"
#include "modify.h"
#include "map.h"
#include "Layers.h"
#include "syslib.h"
#include "imgui/imgui.h"
#include <functional>
#include <map>
#include <set>
#include <unordered_set>
#include <algorithm>

Window *g_wndOutliner;

enum { OK_POINT, OK_BRUSH, OK_LIGHT, OK_TRIGGER, OK_ITEM, OK_MONSTER, NUM_KINDS };
enum { OG_CLASS, OG_CHAIN, OG_FLAT, NUM_GROUPINGS };

static const char *s_kindTips[NUM_KINDS] = { "Point entities", "Brush entities", "Lights", "Triggers", "Items and weapons", "Monsters" };
static const char *s_groupings[NUM_GROUPINGS] = { "By class", "By target chain", "Flat list" };

static ImU32 OutCol(COLORREF c, int a = 255) { return IM_COL32(GetRValue(c), GetGValue(c), GetBValue(c), a); }

static std::string OutLower(std::string s)
{
	for (char &c : s)
		c = (char)tolower((unsigned char)c);
	return s;
}

static int OutKind(const Entity *e)
{
	const std::string &c = e->eclass->name;
	auto starts = [&c](const char *p) { return !_strnicmp(c.c_str(), p, strlen(p)); };
	if (!_stricmp(c.c_str(), "light") || starts("light_"))
		return OK_LIGHT;
	if (starts("trigger_"))
		return OK_TRIGGER;
	if (starts("item_") || starts("weapon_"))
		return OK_ITEM;
	if (starts("monster_"))
		return OK_MONSTER;
	return e->IsPoint() ? OK_POINT : OK_BRUSH;
}

static bool OutHidden(const Entity *e)
{
	for (Brush *b = e->brushes.ENext(); b != &e->brushes; b = b->ENext())
		if (!b->IsHidden())
			return false;
	return e->brushes.ENext() != &e->brushes;
}

// hidden by hand, by its layer or by a View > Filter: it can't be selected
static bool OutUnseen(const Entity *e)
{
	for (Brush *b = e->brushes.ENext(); b != &e->brushes; b = b->ENext())
		if (!b->IsFiltered())
			return false;
	return true;
}

/*
==============================================================================

changes to the map. they run after the panel's frame, so the entities are
looked up again first: one may be gone by then

==============================================================================
*/

static std::vector<Entity*> Out_Alive(const std::vector<Entity*> &ents)
{
	std::unordered_set<Entity*> now;
	for (Entity *e = g_map.entities.Next(); e != &g_map.entities; e = e->Next())
		now.insert(e);
	if (g_map.world)
		now.insert(g_map.world);
	std::vector<Entity*> out;
	for (Entity *e : ents)
		if (now.count(e))
			out.push_back(e);
	return out;
}

static void Out_Deselect(const std::vector<Entity*> &ents)
{
	std::unordered_set<const Entity*> drop(ents.begin(), ents.end());
	Brush *next;
	for (Brush *b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = next)
	{
		next = b->Next();
		if (!drop.count(b->owner))
			continue;
		b->RemoveFromList();
		b->AddToList(g_map.brActive);
		Selection::Changed();
	}
}

static void Out_Select(const std::vector<Entity*> &wanted, bool add, bool center)
{
	std::vector<Entity*> ents = Out_Alive(wanted);
	if (add)
		Selection::DeselectAllFaces();
	else
		Selection::DeselectAll();
	for (Entity *e : ents)
	{
		if (e->IsWorld())
			continue;
		for (Brush *b = e->brushes.ENext(); b != &e->brushes; b = b->ENext())
			if (!b->IsFiltered())
				Selection::SelectBrush(b);
	}
	Selection::Changed();
	Selection::HandleChange();	// the bounds the views center on
	if (center && Selection::HasBrushes())
		PostMessage(g_hwndMain, WM_COMMAND, ID_VIEW_CENTERONSELECTION, 0);
}

static void Out_Hide(const std::vector<Entity*> &wanted, bool hide)
{
	std::vector<Entity*> ents = Out_Alive(wanted);
	if (hide)
		Out_Deselect(ents);
	for (Entity *e : ents)
	{
		if (e->IsWorld())
			continue;
		for (Brush *b = e->brushes.ENext(); b != &e->brushes; b = b->ENext())
		{
			if (hide)
				b->showFlags |= BFL_HIDDEN;
			else
				b->showFlags &= ~BFL_HIDDEN;
		}
	}
	WndMain_UpdateWindows(W_SCENE | W_TARGETGRAPH);
}

static void Out_SetKey(const std::vector<Entity*> &wanted, const std::string &key, const std::string &value)
{
	std::vector<Entity*> ents = Out_Alive(wanted);
	if (ents.empty())
		return;
	CmdSetKeyvalue *cmd;
	try
	{
		cmd = new CmdSetKeyvalue(key, value);
		for (Entity *e : ents)
			cmd->AddEntity(e);
	}
	catch (qe3_exception)
	{
		return;
	}
	g_cmdQueue.Complete(cmd);
	WndMain_UpdateWindows(W_SCENE | W_ENTITY | W_TARGETGRAPH);
}

/*
==============================================================================

OutlinerPanel

==============================================================================
*/

struct outItem_t
{
	Entity		*e;
	int			kind, num;		// num: which one of its class, from 1
	int			group;
	std::string	tname, label;
	std::string	search;			// lower case label and class
};

struct outGroup_t
{
	std::string	name;
	bool		header;			// worldspawn and the flat list have no heading
};

struct outRow_t { int item, group; };	// item -1: the group's heading

class OutlinerPanel : public ImGuiHost
{
public:
	OutlinerPanel()
	{
		name = "Outliner";
		vbits = W_XY | W_ENTITY | W_TARGETGRAPH;
		minWidth = 240;
		minHeight = 200;
		floating = true;
	}

	void Initialize()
	{
		Create();
		SetTitle("Outliner");
		Hide();
		int saved[2];
		LONG size = sizeof(saved);
		if (Sys_RegistryLoadInfo("OutlinerView", saved, &size) && size == sizeof(saved))
		{
			grouping = max(0, min(NUM_GROUPINGS - 1, saved[0]));
			keysPct = max(10, min(70, saved[1]));
		}
	}

	// something in the map or the selection may have changed: draw again only if it did
	void ForceUpdate() override
	{
		if (!wHwnd || !IsWindowVisible(wHwnd) || !g_map.world)
			return;
		if (Signature() != drawnSig)
			Redraw();
	}

protected:
	std::vector<outItem_t>	items;
	std::vector<outGroup_t>	groups;
	std::vector<outRow_t>	rows;		// as listed now
	std::vector<std::vector<int>> shown;	// each group's items that pass the filters
	std::unordered_set<const Entity*> selected;
	std::vector<Entity*>	selOrder;	// the same, in selection order
	std::set<std::string>	collapsed;
	const Entity *foldWorld = nullptr;	// the map the folding was set up for
	std::string foldName;

	unsigned long long drawnSig = 0, builtSig = 0;
	int		grouping = OG_CLASS;
	int		builtGrouping = -1;
	int		keysPct = 34;				// the key list's share of the height
	unsigned kinds = 0;					// lit type filters, 0 for everything
	bool	onlySelected = false, onlyHidden = false;
	char	filter[96] = "";

	Entity	*anchor = nullptr;			// Shift+click starts here
	Entity	*clicked = nullptr;			// last row clicked: its keys show while it's selected
	Entity	*pinned = nullptr;			// clicked but not selectable (worldspawn, hidden)
	Entity	*menuEnt = nullptr;			// the row or heading right-clicked
	int		menuGroup = -1;
	const Entity *lastFirst = nullptr;	// first selected at the last frame
	size_t	lastCount = 0;
	bool	ownPick = false;			// the selection change comes from this list: don't scroll

	// a value typed in place: a row's name, or a key's value
	bool	editing = false, editName = false, editFocus = false, editDrawn = false;
	int		editFrames = 0;
	std::vector<Entity*> editEnts;
	Entity	*editRow = nullptr;
	std::string editKey, editOrig;
	char	editBuf[1024] = "";

	std::vector<std::function<void()>> todo;

	// work for after the frame: windows and lists must not change while ImGui draws
	void Later(std::function<void()> f)
	{
		todo.push_back(std::move(f));
		PostMessage(wHwnd, WM_APP + 7, 0, 0);
	}

	unsigned long long Signature() const;
	void	Rebuild();
	void	BuildChains();
	void	Filter();
	bool	Matches(const outItem_t &it, const std::string &text, const std::string &key, const std::string &value) const;

	void	Pick(Entity *e, bool add, bool center);
	void	PickRange(Entity *e, bool add);
	std::vector<Entity*> Targets(Entity *e) const;
	std::vector<Entity*> GroupEnts(int g) const;
	void	StartEdit(const std::vector<Entity*> &ents, Entity *row, const std::string &key, const std::string &value, bool nameCell);
	void	EditBox(float w, float h);
	void	EndEdit();

	void	Draw() override;
	void	DrawTop();
	void	DrawList(float h);
	void	DrawMenu();
	void	DrawKeys(float h);

	int		WindowProcedure(UINT uMsg, WPARAM wParam, LPARAM lParam) override;
	int		OnMessage(UINT uMsg, WPARAM wParam, LPARAM lParam) override
	{
		if (uMsg == WM_KEYDOWN && !WantsTyping())
		{
			if (wParam == VK_F2 && clicked && selected.count(clicked))
				return 0;	// names the row (DrawList) instead of Map Info
			return QE_KeyDown((int)wParam, (int)lParam);
		}
		return 1;
	}
};

int OutlinerPanel::WindowProcedure(UINT uMsg, WPARAM wParam, LPARAM lParam)
{
	if (uMsg == WM_GETDLGCODE)
		return DLGC_WANTALLKEYS | DLGC_WANTCHARS | DLGC_WANTARROWS | DLGC_WANTTAB;
	if (uMsg == WM_SETTEXT && (!lParam || !*(const char*)lParam))
		return TRUE;	// Esc while typing clears the text of the focused window (main loop): this one's is its title
	if (uMsg == WM_APP + 7)
	{
		std::vector<std::function<void()>> run;
		run.swap(todo);
		for (auto &f : run)
			f();
		Redraw();
		return 0;
	}
	return ImGuiHost::WindowProcedure(uMsg, wParam, lParam);
}

// changes when anything the panel lists does: entities, classes, names, visibility, selection, the keys shown
unsigned long long OutlinerPanel::Signature() const
{
	unsigned long long h = 1469598103934665603ULL;
	auto mix = [&h](unsigned long long v) { h = (h ^ v) * 1099511628211ULL; };
	auto text = [&](const std::string &s) { mix(std::hash<std::string>()(s)); };
	auto keys = [&](const Entity *e) {
		for (const EPair *ep = e->epairs; ep; ep = ep->next)
		{
			text(ep->GetKey());
			text(ep->GetValue());
		}
	};
	if (!g_map.world)
		return 0;
	mix((unsigned long long)g_cfgUI.ViewFilter);
	keys(g_map.world);
	for (Entity *e = g_map.entities.Next(); e != &g_map.entities; e = e->Next())
	{
		mix((unsigned long long)(size_t)e);
		mix((unsigned long long)(size_t)e->eclass);
		for (Brush *b = e->brushes.ENext(); b != &e->brushes; b = b->ENext())
			mix(((unsigned long long)b->showFlags << 1) | (Layers::IsHidden(b->layer) ? 1 : 0));
		if (grouping == OG_CHAIN)
			keys(e);
		else if (const EPair *ep = e->GetEPair("targetname"))
			text(ep->GetValue());
	}
	const Entity *last = nullptr;
	for (Brush *b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = b->Next())
		if (b->owner != last)
		{
			last = b->owner;
			mix((unsigned long long)(size_t)last);
			if (!last->IsWorld())
				keys(last);
		}
	return h;
}

/*
==================
OutlinerPanel::BuildChains

entities joined by target and targetname go together, headed by the chain's first name
==================
*/
void OutlinerPanel::BuildChains()
{
	static const char *outKeys[] = { "target", "killtarget", "target2", "target3", "target4" };
	const int n = (int)items.size();
	std::vector<int> up(n);
	for (int i = 0; i < n; i++)
		up[i] = i;
	auto root = [&up](int i) {
		while (up[i] != i)
			i = up[i] = up[up[i]];
		return i;
	};
	std::map<std::string, int> byName;	// a name -> one item using it
	std::vector<int> links(n, 0);
	auto join = [&](const std::string &s, int i) {
		if (s.empty())
			return;
		auto at = byName.insert({ s, i });
		if (!at.second)
		{
			up[root(i)] = root(at.first->second);
			links[i]++;
			links[at.first->second]++;
		}
	};
	for (int i = 1; i < n; i++)
	{
		join(items[i].tname, i);
		for (const char *k : outKeys)
			join(items[i].e->GetKeyValue(k), i);
	}
	std::map<int, std::string> heads;
	for (int i = 1; i < n; i++)
	{
		if (!links[i])
			continue;
		std::string &h = heads[root(i)];
		if (!items[i].tname.empty() && (h.empty() || _stricmp(items[i].tname.c_str(), h.c_str()) < 0))
			h = items[i].tname;
	}
	std::vector<std::pair<std::string, int>> order;
	for (auto &h : heads)
		order.push_back({ h.second.empty() ? "(missing target)" : h.second, h.first });
	std::sort(order.begin(), order.end());
	std::map<int, int> groupOf;
	for (auto &o : order)
	{
		groupOf[o.second] = (int)groups.size();
		groups.push_back({ o.first, true });
	}
	const int loose = (int)groups.size();
	groups.push_back({ "Not linked", true });
	for (int i = 1; i < n; i++)
		items[i].group = links[i] ? groupOf[root(i)] : loose;
}

void OutlinerPanel::Rebuild()
{
	items.clear();
	groups.clear();
	groups.push_back({ "worldspawn", false });

	auto add = [this](Entity *e, int num) {
		outItem_t it;
		it.e = e;
		it.kind = OutKind(e);
		it.num = num;
		it.group = 0;
		it.tname = e->IsWorld() ? std::string() : e->GetKeyValue("targetname");
		it.label = !it.tname.empty() ? it.tname : e->IsWorld() ? e->eclass->name : e->eclass->name + " #" + std::to_string(num);
		it.search = OutLower(it.label + "\n" + e->eclass->name);
		items.push_back(std::move(it));
	};
	add(g_map.world, 1);
	std::map<std::string, int> count;
	for (Entity *e = g_map.entities.Next(); e != &g_map.entities; e = e->Next())
		add(e, ++count[e->eclass->name]);
	std::stable_sort(items.begin() + 1, items.end(), [](const outItem_t &a, const outItem_t &b) {
		return _stricmp(a.e->eclass->name.c_str(), b.e->eclass->name.c_str()) < 0;
	});

	if (grouping == OG_CHAIN)
		BuildChains();
	else if (grouping == OG_FLAT)
	{
		groups.push_back({ "", false });
		for (size_t i = 1; i < items.size(); i++)
			items[i].group = 1;
	}
	else
		for (size_t i = 1; i < items.size(); i++)
		{
			const std::string &c = items[i].e->eclass->name;
			if (groups.size() == 1 || groups.back().name != c)
				groups.push_back({ c, true });
			items[i].group = (int)groups.size() - 1;
		}

	// a map just opened: big ones start folded up
	if (foldWorld != g_map.world || foldName != g_map.name || builtGrouping != grouping)
	{
		foldWorld = g_map.world;
		foldName = g_map.name;
		builtGrouping = grouping;
		collapsed.clear();
		if (items.size() > 40)
			for (const outGroup_t &g : groups)
				collapsed.insert(g.name);
	}

	// rows that went away with their entity
	std::unordered_set<const Entity*> now;
	for (const outItem_t &it : items)
		now.insert(it.e);
	for (Entity **e : { &anchor, &clicked, &pinned, &menuEnt })
		if (*e && !now.count(*e))
			*e = nullptr;
	if (editing)
		for (const Entity *e : editEnts)
			if (!now.count(e))
			{
				editing = false;
				break;
			}
}

bool OutlinerPanel::Matches(const outItem_t &it, const std::string &text, const std::string &key, const std::string &value) const
{
	if (kinds && (it.e->IsWorld() || !(kinds & (1u << it.kind))))
		return false;
	if (onlySelected && !selected.count(it.e))
		return false;
	if (onlyHidden && (it.e->IsWorld() || !OutUnseen(it.e)))
		return false;
	if (!key.empty())
	{	// key=value
		for (const EPair *ep = it.e->epairs; ep; ep = ep->next)
			if (OutLower(ep->GetKey()) == key && OutLower(ep->GetValue()).find(value) != std::string::npos)
				return true;
		return false;
	}
	return text.empty() || it.search.find(text) != std::string::npos;
}

void OutlinerPanel::Filter()
{
	std::string text = OutLower(filter), key, value;
	const size_t eq = text.find('=');
	if (eq != std::string::npos && eq > 0)
	{
		key = text.substr(0, eq);
		value = text.substr(eq + 1);
	}
	const bool narrowed = !text.empty() || kinds || onlySelected || onlyHidden;	// matches are never left folded away
	shown.assign(groups.size(), std::vector<int>());
	for (int i = 0; i < (int)items.size(); i++)
		if (Matches(items[i], text, key, value))
			shown[items[i].group].push_back(i);
	rows.clear();
	for (int g = 0; g < (int)groups.size(); g++)
	{
		if (shown[g].empty())
			continue;
		if (groups[g].header)
		{
			rows.push_back({ -1, g });
			if (!narrowed && collapsed.count(groups[g].name))
				continue;
		}
		for (int i : shown[g])
			rows.push_back({ i, g });
	}
}

void OutlinerPanel::Pick(Entity *e, bool add, bool center)
{
	ownPick = true;
	clicked = e;
	pinned = nullptr;
	if (!add && (e->IsWorld() || OutUnseen(e)))
		pinned = e;		// can't be selected, but its keys can be looked at
	Later([e, add, center]() { Out_Select({ e }, add, center); });
}

void OutlinerPanel::PickRange(Entity *e, bool add)
{
	int a = -1, b = -1;
	for (int i = 0; i < (int)rows.size(); i++)
	{
		if (rows[i].item < 0)
			continue;
		if (items[rows[i].item].e == anchor)
			a = i;
		if (items[rows[i].item].e == e)
			b = i;
	}
	if (a < 0 || b < 0)
	{
		anchor = e;
		Pick(e, add, false);
		return;
	}
	std::vector<Entity*> ents;
	for (int i = min(a, b); i <= max(a, b); i++)
		if (rows[i].item >= 0)
			ents.push_back(items[rows[i].item].e);
	ownPick = true;
	clicked = e;
	pinned = nullptr;
	Later([ents, add]() { Out_Select(ents, add, false); });
}

// what an action on this row works on: the whole selection when the row is part of it
std::vector<Entity*> OutlinerPanel::Targets(Entity *e) const
{
	if (selected.count(e))
		return selOrder;
	return { e };
}

std::vector<Entity*> OutlinerPanel::GroupEnts(int g) const
{
	std::vector<Entity*> ents;
	if (g >= 0 && g < (int)shown.size())
		for (int i : shown[g])
			ents.push_back(items[i].e);
	return ents;
}

void OutlinerPanel::StartEdit(const std::vector<Entity*> &ents, Entity *row, const std::string &key, const std::string &value, bool nameCell)
{
	if (value.size() >= sizeof(editBuf) || (!nameCell && EntKey_Locked(key.c_str())))
		return;
	editing = editFocus = true;
	editFrames = 0;
	editName = nameCell;
	editEnts = ents;
	editRow = row;
	editKey = key;
	editOrig = value;
	strcpy(editBuf, value.c_str());
}

// Enter or clicking elsewhere keeps the text, Esc drops it (ImGui puts the old text back)
void OutlinerPanel::EditBox(float w, float h)
{
	editDrawn = true;
	const bool first = editFocus;
	if (editFocus)
	{
		ImGui::SetKeyboardFocusHere();
		editFocus = false;
	}
	ImGui::SetNextItemWidth(w);
	ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(3, max(0.0f, floorf((h - ImGui::GetFontSize()) * 0.5f))));
	ImGui::InputText("##edit", editBuf, sizeof(editBuf), ImGuiInputTextFlags_AutoSelectAll);
	ImGui::PopStyleVar();
	if (!first && ImGui::IsItemDeactivated())
		EndEdit();
}

void OutlinerPanel::EndEdit()
{
	editing = false;
	if (editOrig != editBuf)
	{
		const std::vector<Entity*> ents = editEnts;
		const std::string key = editKey, value = editBuf;
		Later([ents, key, value]() { Out_SetKey(ents, key, value); });
	}
}

/*
==============================================================================

drawing

==============================================================================
*/

// little pixel pictures, one screen pixel per cell: crisp at this size, where lines would blur
static const char *axe[] = {
	".#.......#.",
	"##...#...##",
	"###..#..###",
	"###########",
	"###########",
	"###..#..###",
	"##...#...##",
	".#...#...#.",
	".....#.....",
	".....#.....",
	".....#.....",
	".....#.....",
};
static const char *skull[] = {
	"..#####..",
	".#######.",
	"#########",
	"#########",
	"#..###..#",
	"#..###..#",
	"####.####",
	".#######.",
	"..#####..",
	"..#.#.#..",
};

static const char *marquee[] = {
	"##.##.##.##",
	"##.......##",
	"...........",
	"#.........#",
	"#....#....#",
	".....##....",
	"#....###...",
	"#....####..",
	".....#####.",
	"##...######",
	"##.#.###...",
	".....#.##..",
	".......##..",
};

static void OutPixels(ImDrawList *dl, const char *const *pic, int h, ImVec2 c, ImU32 ink)
{
	const int w = (int)strlen(pic[0]);
	const float x0 = floorf(c.x) - w / 2, y0 = floorf(c.y) - h / 2;
	for (int y = 0; y < h; y++)
		for (int x = 0, end; x < w; x = end)
		{	// one rectangle per run of set cells
			for (end = x + 1; end < w && pic[y][end] == pic[y][x]; end++) {}
			if (pic[y][x] == '#')
				dl->AddRectFilled(ImVec2(x0 + x, y0 + y), ImVec2(x0 + end, y0 + y + 1), ink);
		}
}

// a 14 px icon around c
static void OutIcon(ImDrawList *dl, int kind, ImVec2 c, ImU32 ink)
{
	c = ImVec2(floorf(c.x) + 0.5f, floorf(c.y) + 0.5f);
	auto P = [c](float x, float y) { return ImVec2(c.x + x, c.y + y); };
	const float t = 1.3f;
	switch (kind)
	{
	case OK_POINT:
		dl->AddQuad(P(0, -5), P(5, 0), P(0, 5), P(-5, 0), ink, t);
		dl->AddCircleFilled(c, 1.4f, ink);
		break;
	case OK_BRUSH:
	{
		const ImVec2 hull[6] = { P(0, -5.5f), P(5, -2.8f), P(5, 2.8f), P(0, 5.5f), P(-5, 2.8f), P(-5, -2.8f) };
		dl->AddPolyline(hull, 6, ink, t, ImDrawFlags_Closed);
		dl->AddLine(P(0, 0), P(0, 5.5f), ink, t);
		dl->AddLine(P(0, 0), P(5, -2.8f), ink, t);
		dl->AddLine(P(0, 0), P(-5, -2.8f), ink, t);
		break;
	}
	case OK_LIGHT:
		dl->AddCircle(P(0, -1.5f), 3.8f, ink, 0, t);
		dl->AddLine(P(-1.8f, 3.6f), P(1.8f, 3.6f), ink, t);
		dl->AddLine(P(-1.2f, 5.6f), P(1.2f, 5.6f), ink, t);
		break;
	case OK_TRIGGER:
		for (int i = 0; i < 4; i++)
		{	// corner brackets
			const float x = i & 1 ? 5.0f : -5.0f, y = i & 2 ? 5.0f : -5.0f;
			dl->AddLine(P(x, y), P(x * 0.35f, y), ink, t);
			dl->AddLine(P(x, y), P(x, y * 0.35f), ink, t);
		}
		dl->AddCircleFilled(c, 1.5f, ink);
		break;
	case OK_ITEM:
		OutPixels(dl, axe, 12, c, ink);
		break;
	case OK_MONSTER:
		OutPixels(dl, skull, 10, c, ink);
		break;
	}
}

static void OutEye(ImDrawList *dl, ImVec2 c, bool open, ImU32 ink)
{
	c = ImVec2(floorf(c.x) + 0.5f, floorf(c.y) + 0.5f);
	const ImVec2 l(c.x - 6, c.y), r(c.x + 6, c.y);
	dl->AddBezierQuadratic(l, ImVec2(c.x, c.y + 7), r, ink, 1.3f);
	if (open)
	{
		dl->AddBezierQuadratic(l, ImVec2(c.x, c.y - 7), r, ink, 1.3f);
		dl->AddCircleFilled(c, 1.8f, ink);
	}
}

static void OutText(ImDrawList *dl, float x, float y, float right, ImU32 ink, const char *s)
{
	if (right <= x)
		return;
	const ImVec4 clip(x, y - 2, right, y + ImGui::GetFontSize() + 2);
	dl->AddText(ImGui::GetFont(), ImGui::GetFontSize(), ImVec2(x, y), ink, s, nullptr, 0.0f, &clip);
}

// a small toggle: orange underline while on, like the toolbar's
static bool OutToggle(const char *id, bool on, const char *tip, std::function<void(ImDrawList*, ImVec2, ImU32)> icon)
{
	const float w = 22, h = 20;
	const ImVec2 p = ImGui::GetCursorScreenPos();
	const bool hit = ImGui::InvisibleButton(id, ImVec2(w, h));
	const bool hot = ImGui::IsItemHovered();
	ImDrawList *dl = ImGui::GetWindowDrawList();
	if (on || hot)
		dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), ImGui::GetColorU32(on ? ImGuiCol_Button : ImGuiCol_ButtonHovered), 3);
	icon(dl, ImVec2(p.x + w * 0.5f, p.y + h * 0.5f - 1), on ? OutCol(Theme::Accent) : OutCol(Theme::Text, hot ? 255 : 170));
	if (on)
		dl->AddRectFilled(ImVec2(p.x + 3, p.y + h - 2), ImVec2(p.x + w - 3, p.y + h), OutCol(Theme::Accent));
	if (hot)
		ImGui::SetTooltip("%s", tip);
	return hit;
}

void OutlinerPanel::DrawTop()
{
	ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
	ImGui::InputTextWithHint("##search", "Search name, class or key=value", filter, sizeof(filter), ImGuiInputTextFlags_EscapeClearsAll);

	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(1, 3));
	for (int k = 0; k < NUM_KINDS; k++)
	{
		ImGui::PushID(k);
		if (OutToggle("##kind", (kinds & (1u << k)) != 0, s_kindTips[k], [k](ImDrawList *dl, ImVec2 c, ImU32 ink) { OutIcon(dl, k, c, ink); }))
			kinds ^= 1u << k;
		ImGui::PopID();
		ImGui::SameLine();
	}
	ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 6);
	if (OutToggle("##sel", onlySelected, "Selected only", [](ImDrawList *dl, ImVec2 c, ImU32 ink) {
			OutPixels(dl, marquee, 13, c, ink);
		}))
		onlySelected = !onlySelected;
	ImGui::SameLine();
	if (OutToggle("##hid", onlyHidden, "Hidden only", [](ImDrawList *dl, ImVec2 c, ImU32 ink) { OutEye(dl, c, false, ink); }))
		onlyHidden = !onlyHidden;
	ImGui::PopStyleVar();

	ImGui::SameLine(0, 6);
	ImGui::SetNextItemWidth(max(40.0f, ImGui::GetContentRegionAvail().x));
	if (ImGui::BeginCombo("##group", s_groupings[grouping]))
	{
		for (int i = 0; i < NUM_GROUPINGS; i++)
			if (ImGui::Selectable(s_groupings[i], i == grouping))
				grouping = i;	// the next frame lists it that way
		ImGui::EndCombo();
	}
}

void OutlinerPanel::DrawMenu()
{
	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(6, 4));
	const bool menuOpen = ImGui::BeginPopup("##menu");
	ImGui::PopStyleVar();
	if (!menuOpen)
		return;
	const bool head = !menuEnt;
	const std::vector<Entity*> ents = head ? GroupEnts(menuGroup) : Targets(menuEnt);
	const bool world = menuEnt && menuEnt->IsWorld();
	const bool sel = menuEnt && selected.count(menuEnt);
	bool anyHidden = false, anySeen = false;
	for (const Entity *e : ents)
		(OutHidden(e) ? anyHidden : anySeen) = true;

	if (head)
	{
		if (ImGui::MenuItem("Select All"))
		{
			ownPick = true;
			Later([ents]() { Out_Select(ents, false, false); });
		}
	}
	else
	{
		if (ImGui::MenuItem("Center in Views", nullptr, false, sel))
			Later([]() { PostMessage(g_hwndMain, WM_COMMAND, ID_VIEW_CENTERONSELECTION, 0); });
		if (ImGui::MenuItem("Select Linked", nullptr, false, sel))
			Later([]() { Selection::Connected(); });
		if (ImGui::MenuItem("Rename", "F2", false, !world))
			StartEdit({ menuEnt }, menuEnt, "targetname", menuEnt->GetKeyValue("targetname"), true);
	}
	ImGui::Separator();
	if (ImGui::MenuItem("Hide", nullptr, false, anySeen && !world))
		Later([ents]() { Out_Hide(ents, true); });
	if (ImGui::MenuItem("Show", nullptr, false, anyHidden && !world))
		Later([ents]() { Out_Hide(ents, false); });
	if (ImGui::MenuItem("Show All Hidden"))
		Later([]() { Modify::ShowHidden(); });
	ImGui::Separator();
	if (head)
	{
		if (ImGui::MenuItem("Expand All"))
			collapsed.clear();
		if (ImGui::MenuItem("Collapse All"))
			for (const outGroup_t &g : groups)
				collapsed.insert(g.name);
	}
	else if (ImGui::MenuItem("Delete", "Del", false, sel))
		Later([]() { Modify::Delete(); });
	ImGui::EndPopup();
}

void OutlinerPanel::DrawList(float h)
{
	const float fs = ImGui::GetFontSize(), rh = floorf(fs + 4), eyeW = 24;
	const ImU32 text = OutCol(Theme::Text), dim = OutCol(Theme::Text, 110), soft = OutCol(Theme::Text, 160);

	ImGui::PushStyleColor(ImGuiCol_ChildBg, OutCol(Theme::Field));
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(1, 1));
	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
	ImGui::BeginChild("##list", ImVec2(0, h), ImGuiChildFlags_Borders);
	ImDrawList *dl = ImGui::GetWindowDrawList();
	const float w = ImGui::GetContentRegionAvail().x;
	const ImGuiIO &io = ImGui::GetIO();

	// picked in a view: bring its row into sight
	const Entity *first = selOrder.empty() ? nullptr : selOrder[0];
	if (first != lastFirst || selOrder.size() != lastCount)
	{
		if (first && !ownPick)
			for (int i = 0; i < (int)rows.size(); i++)
				if (rows[i].item >= 0 && items[rows[i].item].e == first)
				{
					const float top = i * rh, view = ImGui::GetWindowHeight() - 2;
					if (top < ImGui::GetScrollY() || top + rh > ImGui::GetScrollY() + view)
						ImGui::SetScrollY(max(0.0f, top - view * 0.4f));
					break;
				}
		ownPick = false;
		lastFirst = first;
		lastCount = selOrder.size();
	}

	bool openMenu = false;
	if (!editing && !io.WantTextInput && ImGui::IsKeyPressed(ImGuiKey_F2, false) && clicked && selected.count(clicked))
		StartEdit({ clicked }, clicked, "targetname", clicked->GetKeyValue("targetname"), true);

	if (rows.empty())
	{
		ImGui::SetCursorPos(ImVec2(8, 6));
		ImGui::TextDisabled("Nothing matches");
	}
	ImGuiListClipper clip;
	clip.Begin((int)rows.size(), rh);
	if (editing && editName)	// keep the row being named alive while it's scrolled away
		for (int i = 0; i < (int)rows.size(); i++)
			if (rows[i].item >= 0 && items[rows[i].item].e == editRow)
				clip.IncludeItemByIndex(i);
	while (clip.Step())
		for (int i = clip.DisplayStart; i < clip.DisplayEnd; i++)
		{
			const outRow_t row = rows[i];
			const ImVec2 p = ImGui::GetCursorScreenPos();
			const float right = p.x + w, ty = p.y + floorf((rh - fs) * 0.5f);
			ImGui::PushID(i);

			if (row.item < 0)
			{	// a heading: click folds it, the eye works on all of it
				const outGroup_t &g = groups[row.group];
				const std::vector<int> &in = shown[row.group];
				int hidden = 0, picked = 0;
				for (int k : in)
				{
					hidden += OutHidden(items[k].e);
					picked += (int)selected.count(items[k].e);
				}
				const bool open = i + 1 < (int)rows.size() && rows[i + 1].item >= 0 && rows[i + 1].group == row.group;
				if (ImGui::InvisibleButton("##head", ImVec2(max(1.0f, w - eyeW), rh)))
				{
					if (!collapsed.erase(g.name))
						collapsed.insert(g.name);
				}
				const bool hot = ImGui::IsItemHovered();
				if (ImGui::IsItemClicked(ImGuiMouseButton_Right))
				{
					menuEnt = nullptr;
					menuGroup = row.group;
					openMenu = true;
				}
				dl->AddRectFilled(p, ImVec2(right, p.y + rh), OutCol(hot ? Theme::Hot : Theme::Panel, hot ? 150 : 170));
				const ImVec2 a(p.x + 9, p.y + rh * 0.5f);
				if (open)
					dl->AddTriangleFilled(ImVec2(a.x - 4, a.y - 2), ImVec2(a.x + 4, a.y - 2), ImVec2(a.x, a.y + 3), soft);
				else
					dl->AddTriangleFilled(ImVec2(a.x - 2, a.y - 4), ImVec2(a.x - 2, a.y + 4), ImVec2(a.x + 3, a.y), soft);
				OutText(dl, p.x + 18, ty, right - eyeW, hidden == (int)in.size() ? dim : text, g.name.c_str());
				const float nx = p.x + 18 + ImGui::CalcTextSize(g.name.c_str()).x + 8;
				const std::string n = picked ? std::to_string(picked) + " / " + std::to_string(in.size()) : std::to_string(in.size());
				OutText(dl, nx, ty, right - eyeW, picked ? OutCol(Theme::Accent) : dim, n.c_str());

				ImGui::SameLine(0, 0);
				const bool allHidden = hidden == (int)in.size();
				if (ImGui::InvisibleButton("##eye", ImVec2(eyeW, rh)))
				{
					const std::vector<Entity*> ents = GroupEnts(row.group);
					Later([ents, allHidden]() { Out_Hide(ents, !allHidden); });
				}
				const bool eyeHot = ImGui::IsItemHovered();
				OutEye(dl, ImVec2(right - eyeW * 0.5f, p.y + rh * 0.5f), !allHidden, eyeHot ? text : hidden ? dim : soft);
				ImGui::PopID();
				continue;
			}

			const outItem_t &it = items[row.item];
			Entity *e = it.e;
			const bool sel = selected.count(e) != 0, world = e->IsWorld();
			const bool hidden = !world && OutHidden(e), unseen = !world && OutUnseen(e);
			const float x = p.x + (groups[row.group].header ? 16.0f : 4.0f);

			if (editing && editName && editRow == e)
			{
				OutIcon(dl, it.kind, ImVec2(x + 8, p.y + rh * 0.5f), soft);
				ImGui::SetCursorScreenPos(ImVec2(x + 18, p.y));
				EditBox(max(40.0f, right - eyeW - x - 18), rh);
				ImGui::SetCursorScreenPos(ImVec2(p.x, p.y));
				ImGui::Dummy(ImVec2(w, rh));
				ImGui::PopID();
				continue;
			}

			ImGui::InvisibleButton("##row", ImVec2(max(1.0f, w - eyeW), rh));
			const bool hot = ImGui::IsItemHovered();
			if (sel || hot || e == pinned)
				dl->AddRectFilled(p, ImVec2(right, p.y + rh), ImGui::GetColorU32(sel ? ImGuiCol_Header : ImGuiCol_HeaderHovered, sel ? 1.0f : 0.6f));
			if (sel)
				dl->AddRectFilled(p, ImVec2(p.x + 3, p.y + rh), OutCol(Theme::Accent));
			OutIcon(dl, it.kind, ImVec2(x + 8, p.y + rh * 0.5f), unseen ? dim : soft);
			float labelEnd = right - eyeW - 4;
			if (grouping != OG_CLASS && !it.tname.empty())
			{	// the class, when neither the name nor the heading says it
				const char *c = e->eclass->name.c_str();
				const float cw = ImGui::CalcTextSize(c).x, from = max(x + 18 + (labelEnd - x - 18) * 0.5f, labelEnd - cw);
				OutText(dl, from, ty, labelEnd, dim, c);
				labelEnd = from - 6;
			}
			OutText(dl, x + 18, ty, labelEnd, unseen ? dim : text, it.label.c_str());

			if (ImGui::IsItemClicked(ImGuiMouseButton_Left))
			{
				if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && !io.KeyCtrl && !io.KeyShift)
					Pick(e, false, true);
				else if (io.KeyShift)
					PickRange(e, io.KeyCtrl);
				else if (io.KeyCtrl && sel)
				{
					anchor = e;
					ownPick = true;
					Later([e]() { Out_Deselect({ e }); });
				}
				else
				{
					anchor = e;
					Pick(e, io.KeyCtrl, false);
				}
			}
			if (ImGui::IsItemClicked(ImGuiMouseButton_Right))
			{
				if (!sel)
				{
					anchor = e;
					Pick(e, false, false);
				}
				menuEnt = e;
				openMenu = true;
			}

			ImGui::SameLine(0, 0);
			const bool eyeHit = ImGui::InvisibleButton("##eye", ImVec2(eyeW, rh));
			if (!world)
			{
				const bool eyeHot = ImGui::IsItemHovered();
				if (eyeHit)
				{
					const std::vector<Entity*> ents = Targets(e);
					Later([ents, hidden]() { Out_Hide(ents, !hidden); });
				}
				if (eyeHot && unseen && !hidden)
					ImGui::SetTooltip("Hidden by its layer or a View filter");
				OutEye(dl, ImVec2(right - eyeW * 0.5f, p.y + rh * 0.5f), !hidden, eyeHot ? text : unseen ? dim : soft);
			}
			ImGui::PopID();
		}
	clip.End();
	if (openMenu)
		ImGui::OpenPopup("##menu");
	ImGui::PopStyleVar(2);
	DrawMenu();
	ImGui::EndChild();
	ImGui::PopStyleColor();
}

// the keys of the selection, or of a row that can't be selected. click a value to type a new one
void OutlinerPanel::DrawKeys(float h)
{
	const float fs = ImGui::GetFontSize(), rh = floorf(fs + 4);
	const ImU32 text = OutCol(Theme::Text), soft = OutCol(Theme::Text, 160), dim = OutCol(Theme::Text, 110);

	Entity *e = nullptr;
	std::vector<Entity*> ents;
	if (!selOrder.empty())
	{
		e = clicked && selected.count(clicked) ? clicked : selOrder[0];
		ents = selOrder;
	}
	else if (pinned)
	{
		e = pinned;
		ents.push_back(e);
	}

	ImGui::PushStyleColor(ImGuiCol_ChildBg, OutCol(Theme::Field));
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(1, 1));
	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
	ImGui::BeginChild("##keys", ImVec2(0, h), ImGuiChildFlags_Borders);
	ImDrawList *dl = ImGui::GetWindowDrawList();
	const float w = ImGui::GetContentRegionAvail().x, split = floorf(w * 0.38f);
	if (!e)
	{
		ImGui::SetCursorPos(ImVec2(8, 6));
		ImGui::TextDisabled("Select an entity to see its keys");
	}
	else
	{
		int n = 0;
		for (const EPair *ep = e->epairs; ep; ep = ep->next, n++)
		{
			const std::string &key = ep->GetKey();
			const ImVec2 p = ImGui::GetCursorScreenPos();
			const float ty = p.y + floorf((rh - fs) * 0.5f);
			ImGui::PushID(key.c_str());
			if (n & 1)
				dl->AddRectFilled(p, ImVec2(p.x + w, p.y + rh), OutCol(Theme::Text, 8));
			OutText(dl, p.x + 7, ty, p.x + split - 4, soft, key.c_str());

			if (editing && !editName && editKey == key && editRow == e)
			{
				ImGui::SetCursorScreenPos(ImVec2(p.x + split, p.y));
				EditBox(w - split, rh);
			}
			else
			{
				bool mixed = false;
				for (size_t i = 0; i < ents.size() && !mixed; i++)
					mixed = ents[i]->GetKeyValue(key) != ep->GetValue();
				ImGui::SetCursorScreenPos(ImVec2(p.x + split, p.y));
				const bool fixed = key == "classname";	// the Entity panel changes classes
				if (ImGui::InvisibleButton("##value", ImVec2(max(1.0f, w - split), rh)) && !fixed)
					StartEdit(ents, e, key, ep->GetValue(), false);
				if (ImGui::IsItemHovered() && !fixed)
					dl->AddRectFilled(ImVec2(p.x + split, p.y), ImVec2(p.x + w, p.y + rh), OutCol(Theme::Hot, 90));
				OutText(dl, p.x + split + 3, ty, p.x + w - 3, mixed || fixed ? dim : text, mixed ? "(mixed)" : ep->GetValue().c_str());
			}
			ImGui::SetCursorScreenPos(p);
			ImGui::Dummy(ImVec2(w, rh));
			ImGui::PopID();
		}
	}
	ImGui::EndChild();
	ImGui::PopStyleVar(2);
	ImGui::PopStyleColor();
}

void OutlinerPanel::Draw()
{
	const ImGuiIO &io = ImGui::GetIO();
	ImGui::SetNextWindowPos(ImVec2(0, 0));
	ImGui::SetNextWindowSize(io.DisplaySize);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(5, 5));
	ImGui::Begin("##outliner", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoMove
		| ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBringToFrontOnFocus);
	ImGui::PopStyleVar();
	if (!g_map.world || !g_map.world->eclass)
	{
		ImGui::End();
		return;
	}

	drawnSig = Signature();
	if (drawnSig != builtSig || builtGrouping != grouping)
	{
		Rebuild();
		builtSig = drawnSig;
	}
	selected.clear();
	selOrder.clear();
	for (Brush *b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = b->Next())
		if (!b->owner->IsWorld() && selected.insert(b->owner).second)
			selOrder.push_back(b->owner);
	if (!selOrder.empty())
		pinned = nullptr;

	editDrawn = false;
	DrawTop();
	Filter();

	const float gap = 5, foot = ImGui::GetFontSize() + 2;
	const float avail = ImGui::GetContentRegionAvail().y - gap - foot;
	const float keysH = max(40.0f, floorf(avail * keysPct / 100.0f));
	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(6, 4));
	DrawList(max(40.0f, avail - keysH));

	// drag the gap to share out the height
	ImGui::InvisibleButton("##split", ImVec2(max(1.0f, ImGui::GetContentRegionAvail().x), gap));
	if (ImGui::IsItemHovered() || ImGui::IsItemActive())
		ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
	if (ImGui::IsItemActive() && avail > 0 && io.MouseDelta.y != 0)
	{
		const float bottom = io.DisplaySize.y - 5 - foot;
		keysPct = max(10, min(70, (int)((bottom - io.MousePos.y) * 100.0f / avail + 0.5f)));
	}
	DrawKeys(keysH);
	ImGui::PopStyleVar(2);
	if (editing && !editDrawn && editFrames++ > 0)
		EndEdit();	// its row went away (another selection): keep what was typed

	int listed = 0;
	for (const auto &g : shown)
		listed += (int)g.size();
	if (!shown.empty() && !shown[0].empty())
		listed--;	// worldspawn
	char line[96];
	const int total = (int)items.size() - 1;
	int len = listed == total ? snprintf(line, sizeof(line), "%d entities", total) : snprintf(line, sizeof(line), "%d of %d entities", listed, total);
	if (!selOrder.empty())
		snprintf(line + len, sizeof(line) - len, ", %d selected", (int)selOrder.size());
	ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 4);	// off the key list's edge
	ImGui::PushFont(nullptr, SmallPx());
	ImGui::TextDisabled("%s", line);
	ImGui::PopFont();

	if (ImGui::IsMouseReleased(ImGuiMouseButton_Left) || builtGrouping != grouping)
	{
		static int saved[2] = { -1, -1 };
		int now[2] = { grouping, keysPct };
		if (memcmp(saved, now, sizeof(now)))
		{
			memcpy(saved, now, sizeof(now));
			Sys_RegistrySaveInfo("OutlinerView", now, sizeof(now));
		}
	}
	if (builtGrouping != grouping)
		Redraw();
	ImGui::End();
}

void Outliner_Create()
{
	OutlinerPanel *p = new OutlinerPanel();
	p->Initialize();
	g_wndOutliner = p;
}
