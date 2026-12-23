//==============================
//	WndEntity.cpp
//==============================

#include "pre.h"
#include "qe3.h"
#include "Theme.h"
#include "WndEntity.h"
#include "TextureTool.h"
#include "EntityView.h"
#include "WndCamera.h"
#include "WndGrid.h"
#include "GridView.h"
#include "CmdAddRemove.h"
#include "win_dlg.h"
#include "CmdSetSpawnflag.h"
#include "CmdSetKeyvalue.h"
#include "CameraView.h"
#include "select.h"
#include "modify.h"
#include "strlib.h"
#include "EntKeys.h"
#include "WindowGL.h"
#include "map.h"
#include "Renderer.h"
#include "Models.h"
#include "GhostFx.h"
#include "AnimClock.h"
#include "surface.h"
#include <glm/gtc/matrix_transform.hpp>
#include "ImGuiHost.h"
#include "imgui/imgui.h"
#include "imgui/imgui_internal.h"
#include <functional>
#include <set>
#include <map>
#include <algorithm>

#define IDC_E_DEFAULTS	5050
#define IDC_E_CHOICES	5060
#define IDC_E_FILTER	5051
#define IDC_E_CATEGORY	5052

// class name prefixes for the category dropdown; entry 0 is All, the last is Others
static const char *entCategories[] = {
	"All", "ambient", "func", "info", "item", "light", "misc", "monster", "trigger", "weapon", "Others"
};
static const int numEntCategories = sizeof(entCategories) / sizeof(entCategories[0]);

// "light" matches light and light_*, never lightning
static bool HasClassPrefix(const std::string &name, const char *prefix)
{
	size_t n = strlen(prefix);
	return !_strnicmp(name.c_str(), prefix, n) && (name.size() == n || name[n] == '_');
}

static bool InEntCategory(const std::string &name, int cat)
{
	if (cat <= 0 || cat >= numEntCategories)
		return true;
	if (cat < numEntCategories - 1)
		return HasClassPrefix(name, entCategories[cat]);
	for (int i = 1; i < numEntCategories - 1; i++)
		if (HasClassPrefix(name, entCategories[i]))
			return false;
	return true;
}

static HWND g_choiceBtn;	// drop-down for keys with choices, at the end of the value box
static bool g_choiceShown;	// ...and whether it shows (the ImGui panel draws it)

// where each part of the window goes, in the dialog's pixels (ResizeControls)
struct entBox_t { int x, y, w, h; };
struct entLayout_t
{
	entBox_t filter, mapBtn, pause, category, classList, splitV, preview, combo, split0, comment, split1, props, defaults;
	entBox_t keyLabel, keyField, valueLabel, valueField, choice, wads;
	entBox_t flags[EntClass::MAX_FLAGS];
	bool flagShown[EntClass::MAX_FLAGS];
	entBox_t dir[10];	// ENT_DIR0 .. ENT_DIRDOWN
	entBox_t addKey, delKey, create;
	bool commentShown, wadsShown;
};
static entLayout_t g_entLay;
static const int ENT_ARROW = 18, ENT_ARROW_GAP = 3;
static int g_flagItemW[EntClass::MAX_FLAGS];	// each spawnflag's box + label width as the panel last drew it (0: not yet)

// a spawnflag's label, short: "Not on Easy" reads "Not Easy", "Not in Deathmatch" "Not DM"
static std::string EntFlagLabel(std::string label)
{
	if (!label.compare(0, 7, "Not on ") || !label.compare(0, 7, "Not in "))
		label.erase(4, 3);
	size_t dm = label.find("Deathmatch");	// "!Deathmatch" reads "!DM"
	if (dm != std::string::npos)
		label.replace(dm, 10, "DM");
	return label;
}	// the panel's angle arrows: square size and gap

class EntPanel;
static EntPanel *s_entPanel;	// draws the window; the Win32 controls stay hidden as the values
static bool EntPanel_On();
static void EntPanel_Redraw();
static void EntPanel_Create(HWND dlg, HWND wads);

static void EntChoice_Show(bool on)
{
	g_choiceShown = on;
	if (!EntPanel_On())
		ShowWindow(g_choiceBtn, on ? SW_SHOWNA : SW_HIDE);
	EntPanel_Redraw();
}

// where the choices / targets menu opens: under the row's dropdown arrow when the
// key list opened it (screen pixels), else under the choices button
static bool g_choiceAtSet;
static POINT g_choiceAt;
static POINT EntChoice_At()
{
	if (g_choiceAtSet)
	{
		g_choiceAtSet = false;
		return g_choiceAt;
	}
	RECT r = {};
	if (g_choiceBtn)
		GetWindowRect(g_choiceBtn, &r);
	return POINT{ r.left, r.bottom };
}

// the class the key boxes talk about: the selected entity's, else the one picked in the list
static const EntClass *KeyClass()
{
	if (Selection::HasBrushes())
		return g_brSelectedBrushes.Next()->owner->eclass;
	return nullptr;
}

/*
target keys get a dropdown too: "target", "killtarget", "target2"... list the targetnames
in the map; "targetname" offers a new unique name and the targets still waiting for one
*/
// 0 not a target key, 1 points at a name (target, killtarget...), 2 is a name (targetname)
static int TargetKey_Kind(const char *key)
{
	std::string k(key ? key : "");
	for (auto &c : k)
		c = (char)tolower((unsigned char)c);
	if (k.compare(0, 10, "targetname") == 0)
		return 2;
	return k.find("target") != std::string::npos ? 1 : 0;
}

// "t2" before "t10"
static bool TargetKey_Less(const std::string &a, const std::string &b)
{
	size_t i = 0, j = 0;
	while (i < a.size() && j < b.size())
	{
		if (isdigit((unsigned char)a[i]) && isdigit((unsigned char)b[j]))
		{
			size_t i2 = i, j2 = j;
			while (i2 < a.size() && isdigit((unsigned char)a[i2])) i2++;
			while (j2 < b.size() && isdigit((unsigned char)b[j2])) j2++;
			unsigned long long x = strtoull(a.substr(i, i2 - i).c_str(), nullptr, 10);
			unsigned long long y = strtoull(b.substr(j, j2 - j).c_str(), nullptr, 10);
			if (x != y)
				return x < y;
			i = i2; j = j2;
			continue;
		}
		int ca = tolower((unsigned char)a[i]), cb = tolower((unsigned char)b[j]);
		if (ca != cb)
			return ca < cb;
		i++; j++;
	}
	return a.size() - i < b.size() - j;
}

struct targetName_t { std::string name, cls; };	// a name and the class of the first entity using it

// every targetname in the map, and every name a target key points at, both sorted;
// the selected entities' own keys are left out (an entity doesn't target itself)
static void TargetKey_Collect(std::vector<targetName_t> &names, std::vector<targetName_t> &wanted)
{
	std::set<const Entity*> sel;
	for (Brush *b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = b->Next())
		sel.insert(b->owner);
	auto add = [](std::vector<targetName_t> &v, const std::string &n, const Entity *e) {
		for (auto &t : v)
			if (t.name == n)
				return;
		v.push_back({ n, e->eclass ? e->eclass->name : std::string() });
	};
	const Entity &list = g_map.entities;
	if (!list.IsLinked())
		return;
	for (Entity *e = list.Next(); e != &list; e = e->Next())
	{
		if (sel.count(e))
			continue;
		for (EPair *ep = e->epairs; ep; ep = ep->next)
		{
			if (ep->GetValue().empty())
				continue;
			int kind = TargetKey_Kind(ep->GetKey().c_str());
			if (kind == 2)
				add(names, ep->GetValue(), e);
			else if (kind == 1)
				add(wanted, ep->GetValue(), e);
		}
	}
	auto less = [](const targetName_t &a, const targetName_t &b) { return TargetKey_Less(a.name, b.name); };
	std::sort(names.begin(), names.end(), less);
	std::sort(wanted.begin(), wanted.end(), less);
}

// the lowest "tN" nothing in the map uses yet, selection included
static std::string TargetKey_NewName()
{
	std::set<std::string> used;
	const Entity &list = g_map.entities;
	if (list.IsLinked())
		for (Entity *e = list.Next(); e != &list; e = e->Next())
			for (EPair *ep = e->epairs; ep; ep = ep->next)
				if (TargetKey_Kind(ep->GetKey().c_str()))
					used.insert(ep->GetValue());
	for (int n = 1;; n++)
	{
		std::string t = "t" + std::to_string(n);
		if (!used.count(t))
			return t;
	}
}

/*
jump pads aimed at a peak: "angles" and "speed" follow the target (Renderer::DrawPushArcs
writes them) and can't be edited here. the lock beside them in the key list sets
"_freespeed" 1 on the pad (the game skips keys starting with _), which frees both keys
and stops the editor deriving them; clicking it again locks them back to the peak
*/
// over the selection: 0 no aimed pad, 1 some follow the peak (locked), 2 all are free
static int PushLock_State()
{
	int state = 0;
	Entity *last = nullptr;
	for (Brush *b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = b->Next())
	{
		if (b->owner == last)
			continue;
		last = b->owner;
		if (!Push_FollowsPeak(last, true))
			continue;
		if (Push_FollowsPeak(last))
			return 1;
		state = 2;
	}
	return state;
}

static bool PushLock_Key(const char *key)
{
	return !strcmp(key, "speed") || !strcmp(key, "angles") || !strcmp(key, "angle");
}

// true when the key may not be edited now, with a word in the console if warn
static bool PushLock_Blocks(const char *key, bool warn = true)
{
	if (!PushLock_Key(key) || PushLock_State() != 1)
		return false;
	if (warn)
		Log::Warning((std::string("\"") + key + "\" follows the jump pad's peak: click the lock beside it in the key list to edit it\n").c_str());
	return true;
}

bool EntKey_Locked(const char *key) { return PushLock_Blocks(key); }

// lock or unlock every aimed pad in the selection, as one undo step
static void PushLock_Toggle()
{
	const bool unlock = PushLock_State() == 1;
	CmdSetKeyvalue *cmd;
	try
	{
		cmd = new CmdSetKeyvalue("_freespeed", unlock ? "1" : "");
		Entity *last = nullptr;
		for (Brush *b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = b->Next())
		{
			if (b->owner == last)
				continue;
			last = b->owner;
			if (Push_FollowsPeak(last, true))
				cmd->AddEntity(last);
		}
	}
	catch (qe3_exception)
	{
		return;
	}
	g_cmdQueue.Complete(cmd);
	WndMain_UpdateWindows(W_SCENE | W_ENTITY);
}

static bool ShowDefaultKeys()
{
	DWORD on = 0, size = sizeof(on);
	RegGetValueA(HKEY_CURRENT_USER, QE3_WIN_REGISTRY, "ShowDefaultKeys", RRF_RT_REG_DWORD, NULL, &on, &size);
	return on != 0;
}

static bool EntSelectRowIfInMap(HWND lb, int row);
static std::string EntListText(HWND list, int i);
static int LoadPct(const char *name, int fallback)
{
	DWORD value = 0, size = sizeof(value);
	if (RegGetValueA(HKEY_CURRENT_USER, QE3_WIN_REGISTRY, name, RRF_RT_REG_DWORD, NULL, &value, &size) != ERROR_SUCCESS)
		return fallback;
	return (int)value;
}

static void SavePct(const char *name, int pct)
{
	DWORD value = pct;
	RegSetKeyValueA(HKEY_CURRENT_USER, QE3_WIN_REGISTRY, name, REG_DWORD, &value, sizeof(value));
}

// each gap is a little window of its own, so the mouse goes straight to it
/*
========================================================================

DRAG TO CREATE

drag a class out of the list (or the preview) and drop it on a 2D or 3D view
========================================================================
*/

static struct {
	const EntClass *ec;
	POINT start;		// screen
	bool armed, active;
	int ghostView = -1;	// where the stand-in shows: 0-3 grid views, 4 the camera
	vec3 ghost;			// its origin
	const EntClass *shape;	// what the stand-in looks like: the class, or a cube for a brush class
	bool convert;		// a brush class with brushes selected: the drop turns them into it
} g_entDrag;

// a brush class dropped with nothing selected gets a new cube this size
#define ENTDRAG_CUBE	32

static const EntClass *EntDrag_Cube(const EntClass *ec)
{
	static EntClass cube;
	cube.name = ec->name;
	cube.color = ec->color;
	cube.mins = vec3(-ENTDRAG_CUBE);
	cube.maxs = vec3(ENTDRAG_CUBE);
	cube.form = EntClass::ECF_POINT;	// so the drop helpers treat it as a box to place
	return &cube;
}

// arrow with a small + badge: dragging will add something
static HCURSOR EntDrag_Cursor()
{
	static HCURSOR cur;
	if (cur)
		return cur;
	const int S = 32;
	static const POINT arrow[7] = { { 0, 0 }, { 0, 16 }, { 4, 12 }, { 7, 18 }, { 9, 17 }, { 6, 11 }, { 11, 11 } };
	auto inArrow = [](float x, float y) {
		bool in = false;
		for (int i = 0, j = 6; i < 7; j = i++)
			if (((arrow[i].y > y) != (arrow[j].y > y)) &&
				x < (arrow[j].x - arrow[i].x) * (y - arrow[i].y) / (float)(arrow[j].y - arrow[i].y) + arrow[i].x)
				in = !in;
		return in;
	};
	BITMAPV5HEADER bi = {};
	bi.bV5Size = sizeof(bi);
	bi.bV5Width = S;
	bi.bV5Height = -S;
	bi.bV5Planes = 1;
	bi.bV5BitCount = 32;
	bi.bV5Compression = BI_BITFIELDS;
	bi.bV5RedMask = 0x00FF0000;
	bi.bV5GreenMask = 0x0000FF00;
	bi.bV5BlueMask = 0x000000FF;
	bi.bV5AlphaMask = 0xFF000000;
	DWORD *px = NULL;
	HDC dc = GetDC(NULL);
	HBITMAP color = CreateDIBSection(dc, (BITMAPINFO*)&bi, DIB_RGB_COLORS, (void**)&px, NULL, 0);
	ReleaseDC(NULL, dc);
	HBITMAP mask = CreateBitmap(S, S, 1, 1, NULL);
	if (!color || !px || !mask)
		return cur = LoadCursor(NULL, IDC_CROSS);
	const DWORD black = 0xFF000000, white = 0xFFFFFFFF;
	for (int y = 0; y < S; y++)
		for (int x = 0; x < S; x++)
		{
			DWORD c = 0;
			bool in = inArrow(x + 0.5f, y + 0.5f);
			bool edge = !in && (inArrow(x - 0.5f, y + 0.5f) || inArrow(x + 1.5f, y + 0.5f) ||
				inArrow(x + 0.5f, y - 0.5f) || inArrow(x + 0.5f, y + 1.5f));
			if (in) c = white;
			else if (edge) c = black;
			// the badge: a white square with a black frame and a black +
			if (x >= 12 && x <= 22 && y >= 18 && y <= 28)
			{
				bool frame = x == 12 || x == 22 || y == 18 || y == 28;
				bool plus = (x == 17 && y >= 20 && y <= 26) || (y == 23 && x >= 15 && x <= 19);
				c = frame || plus ? black : white;
			}
			px[y * S + x] = c;
		}
	ICONINFO ii = { FALSE, 0, 0, mask, color };
	cur = CreateIconIndirect(&ii);
	DeleteObject(color);
	DeleteObject(mask);
	if (!cur)
		cur = LoadCursor(NULL, IDC_CROSS);
	return cur;
}

static void EntDrag_SetGhost(int view, const vec3 &origin)
{
	if (view == g_entDrag.ghostView && (view < 0 || origin == g_entDrag.ghost))
		return;
	g_entDrag.ghostView = view;
	g_entDrag.ghost = origin;
	WndMain_UpdateWindows(W_XY | W_CAMERA);
}

static void EntGhost_Box(const vec3 &mn, const vec3 &mx, const vec3 &col, float alpha, int onlyAxis)
{
	vec3 v[8];
	for (int i = 0; i < 8; i++)
		v[i] = vec3(i & 4 ? mx.x : mn.x, i & 2 ? mx.y : mn.y, i & 1 ? mx.z : mn.z);
	static const int faces[6][4] = { { 0, 2, 3, 1 }, { 4, 5, 7, 6 }, { 0, 1, 5, 4 }, { 2, 6, 7, 3 }, { 0, 4, 6, 2 }, { 1, 3, 7, 5 } };
	static const int faceAxis[6] = { 2, 2, 1, 1, 0, 0 };
	static const int edges[12][2] = { { 0, 1 }, { 2, 3 }, { 4, 5 }, { 6, 7 }, { 0, 2 }, { 1, 3 }, { 4, 6 }, { 5, 7 }, { 0, 4 }, { 1, 5 }, { 2, 6 }, { 3, 7 } };
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	glDepthMask(GL_FALSE);
	glColor4f(col.x, col.y, col.z, alpha);
	glBegin(GL_QUADS);
	for (int f = 0; f < 6; f++)
	{
		if (onlyAxis >= 0 && faceAxis[f] != onlyAxis)
			continue;	// in 2D one face is enough, more would stack up
		if (onlyAxis >= 0 && f % 2 == 0)
			continue;
		for (int k = 0; k < 4; k++)
			glVertex3fv(&v[faces[f][k]].x);
	}
	glEnd();
	glColor4f(col.x, col.y, col.z, 0.9f);
	glLineWidth(1);
	glBegin(GL_LINES);
	for (auto &e : edges)
	{
		glVertex3fv(&v[e[0]].x);
		glVertex3fv(&v[e[1]].x);
	}
	glEnd();
	glDepthMask(GL_TRUE);
	glDisable(GL_BLEND);
}

// "In Map" list: the entity of the clicked row pulses in the views
static Entity *g_entGlow = nullptr;

static bool EntGlow_Bounds(vec3 &mn, vec3 &mx)
{
	if (!g_entGlow)
		return false;
	const Entity &list = g_map.entities;
	bool found = false;
	if (list.IsLinked())
		for (Entity *e = list.Next(); e != &list && !found; e = e->Next())
			found = e == g_entGlow;
	if (!found || !g_entGlow->eclass)
	{
		g_entGlow = nullptr;
		return false;
	}
	if (g_entGlow->IsPoint())
	{
		mn = g_entGlow->GetOrigin() + g_entGlow->eclass->mins;
		mx = g_entGlow->GetOrigin() + g_entGlow->eclass->maxs;
		return true;
	}
	bool any = false;
	for (Brush *b = g_entGlow->brushes.ENext(); b != &g_entGlow->brushes; b = b->ENext())
	{
		mn = any ? glm::min(mn, b->mins) : b->mins;
		mx = any ? glm::max(mx, b->maxs) : b->maxs;
		any = true;
	}
	return any;
}

static void EntGlow_Draw(int axis)
{
	vec3 mn, mx;
	if (!EntGlow_Bounds(mn, mx))
		return;
	extern bool g_bAnimModelsDrawn;
	g_bAnimModelsDrawn = true;	// keeps the redraw timer pulsing it
	const float pulse = 0.5f + 0.5f * sinf((float)(GetTickCount() % 100000) * 0.008f);
	const vec3 col = glm::mix(g_entGlow->eclass->color, vec3(1.0f), 0.55f);
	vec3 pad(2.0f);
	glPushAttrib(GL_ENABLE_BIT | GL_CURRENT_BIT | GL_COLOR_BUFFER_BIT | GL_LINE_BIT | GL_DEPTH_BUFFER_BIT | GL_POLYGON_BIT);
	glDisable(GL_TEXTURE_2D);
	glDisable(GL_LINE_STIPPLE);
	glDisable(GL_CULL_FACE);
	glDisable(GL_LIGHTING);
	glDisable(GL_DEPTH_TEST);	// seen through walls, to find it
	glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
	EntGhost_Box(mn - pad, mx + pad, col, 0.15f + 0.3f * pulse, axis);
	EntGhost_Box(mn - pad * 2.0f, mx + pad * 2.0f, col, 0.05f + 0.1f * pulse, axis);
	glPopAttrib();
}

void EntGhost_Draw3D()
{
	EntGlow_Draw(-1);
	if (g_entDrag.ghostView < 0 || !g_entDrag.shape)	// shown in every view, wherever the cursor is
		return;
	const EntClass *ec = g_entDrag.shape;
	glPushAttrib(GL_ENABLE_BIT | GL_CURRENT_BIT | GL_COLOR_BUFFER_BIT | GL_LINE_BIT | GL_DEPTH_BUFFER_BIT | GL_POLYGON_BIT);
	glDisable(GL_CULL_FACE);
	glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
	glEnable(GL_DEPTH_TEST);
	glDepthFunc(GL_LEQUAL);
	{	// the model as a ghost: the class colour with a pale glow on its edges
		Models::dim = 0.8f;
		Models::rim = GhostFx::Animated() ? 0.9f + 0.3f * sinf(GhostFx::Now() * 4.0f) : 1.0f;
		Models::rimCol = glm::mix(ec->color, vec3(1.0f), 0.65f);
		if (GhostFx::Animated())
			g_bAnimModelsDrawn = true;
		Models::Draw(g_project.basePath, ec->name, 0, g_map.world ? g_map.world->GetKeyValueInt("worldtype") : 0,
			g_entDrag.ghost, 0, ec->color, false);
		Models::dim = 1.0f;
		Models::rim = 0;
		glBindTexture(GL_TEXTURE_2D, 0);
	}
	glDisable(GL_TEXTURE_2D);
	EntGhost_Box(g_entDrag.ghost + ec->mins, g_entDrag.ghost + ec->maxs, ec->color, 0.22f, -1);
	glPopAttrib();
}

void EntGhost_Draw2D(int axis)
{
	EntGlow_Draw(axis);
	if (g_entDrag.ghostView < 0 || !g_entDrag.shape)
		return;
	const EntClass *ec = g_entDrag.shape;
	glPushAttrib(GL_ENABLE_BIT | GL_CURRENT_BIT | GL_COLOR_BUFFER_BIT | GL_LINE_BIT | GL_DEPTH_BUFFER_BIT);
	glDisable(GL_TEXTURE_2D);
	glDisable(GL_LINE_STIPPLE);
	glDisable(GL_DEPTH_TEST);
	EntGhost_Box(g_entDrag.ghost + ec->mins, g_entDrag.ghost + ec->maxs, ec->color, 0.3f, axis);
	glPopAttrib();
}

// which view the screen point is over: 0-3 grid views, 4 the camera, -1 none
static int EntDrag_Target(POINT screen, POINT &client)
{
	HWND under = WindowFromPoint(screen);
	for (int i = 0; i < 4; i++)
		if (g_wndGrid[i] && g_wndGrid[i]->wHwnd && under == g_wndGrid[i]->wHwnd && IsWindowVisible(under))
		{
			client = screen;
			ScreenToClient(under, &client);
			return i;
		}
	if (g_hwndCamera && under == g_hwndCamera)
	{
		client = screen;
		ScreenToClient(under, &client);
		return 4;
	}
	return -1;
}

static void EntDrag_Arm(const EntClass *ec)
{
	g_entDrag.ec = ec;
	GetCursorPos(&g_entDrag.start);
	g_entDrag.armed = ec && ec != EntClass::Worldspawn();
	g_entDrag.active = false;
	g_entDrag.convert = false;
	g_entDrag.shape = ec;
	if (g_entDrag.armed && !ec->IsPointClass())
	{	// brush class: turn the selected brushes into it, or else make a cube for it
		g_entDrag.convert = Selection::HasBrushes() && !Selection::OnlyPointEntities();
		g_entDrag.shape = EntDrag_Cube(ec);
	}
}

// where the drop would put the stand-in's origin
static bool EntDrag_Origin(int target, POINT client, POINT screen, vec3 &origin)
{
	RECT cr;
	GetClientRect(WindowFromPoint(screen), &cr);
	int y = cr.bottom - 1 - client.y;	// the views count up from the bottom
	if (target == 4)
		return WndCamera_DropOrigin(g_entDrag.shape, client.x, y, origin);
	if (!WndGrid_DropOrigin(target, g_entDrag.shape, client.x, y, origin))
		return false;
	if (g_entDrag.shape != g_entDrag.ec)
	{	// a new cube stands on the working height rather than straddling it
		int axis = g_wndGrid[target]->gv->GetAxis();
		origin[axis] += ENTDRAG_CUBE;
	}
	return true;
}

// true while dragging: the caller then leaves the mouse move alone
static bool EntDrag_Move()
{
	if (!g_entDrag.armed)
		return false;
	POINT p;
	GetCursorPos(&p);
	if (!g_entDrag.active)
	{
		if (abs(p.x - g_entDrag.start.x) < GetSystemMetrics(SM_CXDRAG) * 2 &&
			abs(p.y - g_entDrag.start.y) < GetSystemMetrics(SM_CYDRAG) * 2)
			return false;
		g_entDrag.active = true;
	}
	POINT client;
	int target = EntDrag_Target(p, client);
	SetCursor(target >= 0 ? EntDrag_Cursor() : LoadCursor(NULL, IDC_NO));
	vec3 origin;
	if (target >= 0 && !g_entDrag.convert && !EntDrag_Origin(target, client, p, origin))
		target = -1;
	EntDrag_SetGhost(g_entDrag.convert ? -1 : target, origin);	// converting shows no stand-in
	return true;
}

// a tool texture ("trigger", "clip"...): from the loaded wads, else the first wad in the
// project's wad folder that has it gets loaded (the map's wad key follows)
Texture *EntDrag_ToolTex(const char *name)
{
	auto loadedTex = [name]() -> Texture* {
		auto it = Textures::texMap.find(name);
		return it == Textures::texMap.end() ? nullptr : it->second;
	};
	if (Texture *t = loadedTex())
		return t;
	std::string dir = g_project.wadPath;
	if (dir.empty())
		return nullptr;
	if (dir.back() != '/' && dir.back() != '\\')
		dir.push_back('/');
	WIN32_FIND_DATAA fd;
	HANDLE h = FindFirstFileA((dir + "*.wad").c_str(), &fd);
	if (h == INVALID_HANDLE_VALUE)
		return nullptr;
	std::string found;
	do
	{
		if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
			continue;
		FILE *f = fopen((dir + fd.cFileName).c_str(), "rb");
		if (!f)
			continue;
		struct { char id[4]; int numlumps, infotableofs; } hdr;
		struct { int filepos, disksize, size; char type, compression, pad1, pad2; char name[16]; } lump;
		if (fread(&hdr, sizeof(hdr), 1, f) == 1 && !strncmp(hdr.id, "WAD2", 4) &&
			hdr.numlumps > 0 && !fseek(f, hdr.infotableofs, SEEK_SET))
		{
			for (int i = 0; i < hdr.numlumps && found.empty(); i++)
			{
				if (fread(&lump, sizeof(lump), 1, f) != 1)
					break;
				lump.name[15] = 0;
				if (!_stricmp(lump.name, name))
					found = dir + fd.cFileName;
			}
		}
		fclose(f);
	} while (found.empty() && FindNextFileA(h, &fd));
	FindClose(h);
	if (found.empty())
		return nullptr;
	Textures::LoadWad(found);
	Textures::wadsDirty = true;
	Log::Print(("Loaded " + found + " for the " + name + " texture\n").c_str());
	return loadedTex();
}

Texture *EntDrag_TriggerTex() { return EntDrag_ToolTex("trigger"); }

// triggers get the trigger texture; says so when there is none
static Texture *EntDrag_TriggerTexOrWarn()
{
	Texture *t = EntDrag_TriggerTex();
	if (!t)
	{
		Log::Warning("No \"trigger\" texture in the loaded wads or the wad folder: the trigger keeps its texture\n");
		WndMain_Status("No \"trigger\" texture found: the trigger keeps its texture", 0);
	}
	return t;
}

// on button up: true if a drag ended here (dropped or not)
static bool EntDrag_Drop()
{
	bool was = g_entDrag.active;
	g_entDrag.armed = g_entDrag.active = false;
	EntDrag_SetGhost(-1, vec3(0));
	if (!was)
		return false;
	POINT p, client;
	GetCursorPos(&p);
	int target = EntDrag_Target(p, client);
	if (target < 0)
		return true;
	EntClass *ec = const_cast<EntClass*>(g_entDrag.ec);
	if (g_entDrag.convert)
	{	// the selected brushes become this brush entity
		if (!ec->name.compare(0, 8, "trigger_"))
		{
			// Entity::Create applies the trigger texture
		}
		Entity::Create(ec);
		WndMain_UpdateWindows(W_SCENE | W_ENTITY);
		return true;
	}
	vec3 origin;
	if (!EntDrag_Origin(target, client, p, origin))
		return true;
	if (g_entDrag.shape != ec)
	{	// a brush class with nothing selected: a new cube there, then made into the entity
		// triggers get the trigger texture
		TexDef td = g_qeglobals.d_workTexDef;
		if (!ec->name.compare(0, 8, "trigger_"))
			if (Texture *t = EntDrag_TriggerTexOrWarn())
				td.Set(t);
		Brush *b = Brush::Create(origin - vec3(ENTDRAG_CUBE), origin + vec3(ENTDRAG_CUBE), &td);
		b->owner = g_map.world;
		b->Build();
		Selection::DeselectAll();
		CmdAddRemove *cmdAR = new CmdAddRemove();
		cmdAR->AddedBrush(b);
		g_cmdQueue.Complete(cmdAR);
		cmdAR->Select();
		Entity::Create(ec);
	}
	else
	{
		Selection::DeselectAll();
		g_brSelectedBrushes.mins = origin;	// Entity::Create reads the spot from here
		Entity::Create(ec);
	}
	WndMain_UpdateWindows(W_SCENE | W_ENTITY);
	return true;
}

/*
========================================================================

PREVIEW

the selected class, in 3D beside the class list: its model where the game
has one, else a box in the class color. left-drag the model onto a view to create it, right-drag to turn it,
middle-drag to pan, wheel to zoom
========================================================================
*/

static struct {
	HWND wnd;
	HDC dc;
	HGLRC rc;
	const EntClass *ec;
	int spawnflags;			// the selected entity's, so its variant shows (big ammo box, small health...)
	float yaw = 30, pitch = 18, zoom = 1;
	float panX, panY;		// world units along the view's right and up
	int dragging;			// 0, 1 turning, 2 panning, 3 dragging the class out to a view
	bool hover;				// the cursor is over the model's box: it shows, and the hand
	POINT last;
	const Models::animModel_t *anim;	// the class's .mdl with all its frames, if it has one
	int animIndex;
	DWORD animStart;
	HWND combo;				// picks the animation
	bool hiddenForDrag;		// out of the way while a splitter is dragged
	bool noDrag;			// the Add Entity dialog's: no drag-create from the model
} g_ep;
static decltype(g_ep) g_epSaved;	// the panel's state while the Add Entity dialog has its own preview
static bool g_epSwapped;

// the class list is rebuilt (project or mod change): the preview must not keep a pointer into the old one
void WndEntity_ClassesReset()
{
	g_ep.ec = nullptr;
	g_ep.anim = nullptr;
	g_ep.spawnflags = 0;
	g_epSaved.ec = nullptr;
	g_epSaved.anim = nullptr;
}

#define EP_COMBO_H	24
#define EP_TIMER	1

// the animation list for the current class; idle-ish ones first choice
static void EntPreview_FillAnims()
{
	if (!g_ep.combo)
		return;
	SendMessage(g_ep.combo, CB_RESETCONTENT, 0, 0);
	g_ep.animIndex = 0;
	g_ep.animStart = PanelTick();
	const Models::animModel_t *m = g_ep.anim;
	bool many = m && m->anims.size() > 1;
	if (m)
	{
		static const char *idle[] = { "stand", "idle", "hover", "swim", "fly" };
		int pick = -1;
		for (const char *want : idle)
			for (int i = 0; i < (int)m->anims.size() && pick < 0; i++)
				if (!m->anims[i].name.compare(0, strlen(want), want))
					pick = i;
		g_ep.animIndex = pick < 0 ? 0 : pick;
		for (const Models::anim_t &a : m->anims)
		{
			char label[64];
			snprintf(label, sizeof(label), "%s (%d)", a.name.c_str(), a.count);
			SendMessageA(g_ep.combo, CB_ADDSTRING, 0, (LPARAM)label);
		}
		SendMessage(g_ep.combo, CB_SETCURSEL, g_ep.animIndex, 0);
	}
	if (!m)
	{
		SendMessageA(g_ep.combo, CB_ADDSTRING, 0, (LPARAM)"No animation");
		SendMessage(g_ep.combo, CB_SETCURSEL, 0, 0);
	}
	EnableWindow(g_ep.combo, many);
	if (g_ep.wnd)
	{
		if (m && m->frames.size() > 1)
			SetTimer(g_ep.wnd, EP_TIMER, 50, NULL);
		else
			KillTimer(g_ep.wnd, EP_TIMER);
	}
}

// spawnflags: the selected entity's when it's of this class, so the preview shows its variant
static void EntPreview_Set(const EntClass *ec, int spawnflags = 0)
{
	if (g_ep.ec == ec && g_ep.spawnflags == spawnflags)
		return;
	const bool sameClass = g_ep.ec == ec;
	g_ep.ec = ec;
	g_ep.spawnflags = spawnflags;
	if (!sameClass)
	{	// a new class is framed afresh; a flag change on the same one keeps the view
		g_ep.zoom = 1;
		g_ep.panX = g_ep.panY = 0;
	}
	const Models::animModel_t *prevAnim = g_ep.anim;
	g_ep.anim = nullptr;
	// the animated model is the class's plain one: a variant picked by spawnflags is drawn still
	bool variant = false;
	if (ec && spawnflags)
	{
		const int wt = g_map.world ? g_map.world->GetKeyValueInt("worldtype") : 0;
		std::string n0, n1;
		int f0 = 0, s0 = 0, f1 = 0, s1 = 0;
		bool r0 = Models::Resolve(ec->name, 0, wt, n0, f0, s0);
		bool r1 = Models::Resolve(ec->name, spawnflags, wt, n1, f1, s1);
		variant = r0 != r1 || n0 != n1 || f0 != f1 || s0 != s1;
	}
	if (ec && ec->IsPointClass() && !variant && WindowGL::wBaseHGLRC)
	{	// its skin is made now, so a context of ours has to be current
		HDC prevDC = wglGetCurrentDC();
		HGLRC prevRC = wglGetCurrentContext();
		if (!prevRC)
			wglMakeCurrent(WindowGL::wBaseHDC, WindowGL::wBaseHGLRC);
		g_ep.anim = Models::LoadAnim(g_project.basePath, ec->name, g_map.world ? g_map.world->GetKeyValueInt("worldtype") : 0);
		if (!prevRC)
			wglMakeCurrent(prevDC, prevRC);
	}
	if (!sameClass || g_ep.anim != prevAnim)	// a flag that changes nothing keeps the picked animation
		EntPreview_FillAnims();
	if (g_ep.wnd)
		InvalidateRect(g_ep.wnd, NULL, FALSE);
}

// the first selected entity's spawnflags when it's of this class, else 0
static int EntPreview_SelectedFlags(const EntClass *ec)
{
	if (!ec || !Selection::HasBrushes())
		return 0;
	const Entity *e = g_brSelectedBrushes.Next()->owner;
	return e && e->eclass == ec ? e->GetKeyValueInt("spawnflags") : 0;
}

// tex: drawn with it, projected per axis like the map's faces; else flat color
static void EntPreview_Box(const vec3 &mn, const vec3 &mx, const vec3 &color, Texture *tex = nullptr)
{
	static const int faces[6][4] = { { 0, 2, 3, 1 }, { 4, 5, 7, 6 }, { 0, 1, 5, 4 }, { 2, 6, 7, 3 }, { 0, 4, 6, 2 }, { 1, 3, 7, 5 } };
	static const vec3 normals[6] = { vec3(-1, 0, 0), vec3(1, 0, 0), vec3(0, -1, 0), vec3(0, 1, 0), vec3(0, 0, -1), vec3(0, 0, 1) };
	vec3 v[8];
	for (int i = 0; i < 8; i++)
		v[i] = vec3(i & 4 ? mx.x : mn.x, i & 2 ? mx.y : mn.y, i & 1 ? mx.z : mn.z);
	if (tex)
	{
		glEnable(GL_TEXTURE_2D);
		tex->glTex.Bind();
	}
	glBegin(GL_QUADS);
	for (int f = 0; f < 6; f++)
	{
		float s = FakeShade(normals[f]);
		if (tex)
			glColor3f(s, s, s);
		else
			glColor3f(color.x * s, color.y * s, color.z * s);
		// read from outside: sides upright, top and bottom with +y up, never mirrored
		vec3 up = f < 4 ? vec3(0, 0, 1) : vec3(0, 1, 0);
		vec3 right = glm::cross(-normals[f], up);
		for (int k = 0; k < 4; k++)
		{
			const vec3 &p = v[faces[f][k]];
			if (tex)
			{	// box mapped: one tile across each face, the texture's own proportions kept
				vec3 r = (p - mn) / glm::max(mx - mn, vec3(1));
				float aspect = (float)max(1, tex->width) / max(1, tex->height);
				glTexCoord2f(glm::dot(r, right), -glm::dot(r, up) * aspect);
			}
			glVertex3fv(&p.x);
		}
	}
	glEnd();
	if (tex)
	{
		glBindTexture(GL_TEXTURE_2D, 0);
		glDisable(GL_TEXTURE_2D);
	}
}

// where the preview looks from: shared by the GL view and the grid drawn while it's hidden
struct EntPreviewCam
{
	glm::mat4 proj, view;
	vec3 mn, mx, center;
	float radius;
};

static void EntPreview_Camera(const EntClass *ec, int w, int h, EntPreviewCam &cam)
{
	vec3 mn = ec->mins, mx = ec->maxs;
	if (!ec->IsPointClass() || mx.x <= mn.x)
	{	// brush entities have no size of their own: a cube stands in
		mn = vec3(-16);
		mx = vec3(16);
	}
	vec3 center = (mn + mx) * 0.5f;
	float radius = max(8.0f, glm::length(mx - mn) * 0.5f);
	const float fov = 40.0f * (float)Q_PI / 180;
	float dist = radius / sinf(fov * 0.5f) * 1.05f / g_ep.zoom;
	float yaw = g_ep.yaw * (float)Q_PI / 180, pitch = g_ep.pitch * (float)Q_PI / 180;
	vec3 eye = center + dist * vec3(cosf(pitch) * cosf(yaw), cosf(pitch) * sinf(yaw), sinf(pitch));
	{	// middle-drag pan, along the view's own right and up
		vec3 fwd = glm::normalize(center - eye);
		vec3 right = glm::normalize(glm::cross(fwd, vec3(0, 0, 1)));
		vec3 up = glm::cross(right, fwd);
		vec3 shift = right * g_ep.panX + up * g_ep.panY;
		eye += shift;
		center += shift;
	}
	cam.proj = glm::perspective(fov, (float)w / max(1, h), 1.0f, dist + radius * 4);
	cam.view = glm::lookAt(eye, center, vec3(0, 0, 1));
	cam.mn = mn;
	cam.mx = mx;
	cam.center = center;
	cam.radius = radius;
}

// true if the client point (x, y) is over the class's box, as the preview shows it
static bool EntPreview_HitBox(int x, int y)
{
	const EntClass *ec = g_ep.ec;
	RECT cr;
	if (!ec || !g_ep.wnd || !GetClientRect(g_ep.wnd, &cr) || cr.right <= 0 || cr.bottom <= 0)
		return false;
	EntPreviewCam cam;
	EntPreview_Camera(ec, cr.right, cr.bottom, cam);
	glm::mat4 inv = glm::inverse(cam.proj * cam.view);
	float nx = (x + 0.5f) / cr.right * 2 - 1, ny = 1 - (y + 0.5f) / cr.bottom * 2;
	glm::vec4 a = inv * glm::vec4(nx, ny, -1, 1), b = inv * glm::vec4(nx, ny, 1, 1);
	vec3 org = vec3(a) / a.w, dir = vec3(b) / b.w - org;
	float t0 = 0, t1 = 1;	// slabs, along the segment between the clip planes
	for (int i = 0; i < 3; i++)
	{
		if (fabsf(dir[i]) < 1e-6f)
		{
			if (org[i] < cam.mn[i] || org[i] > cam.mx[i])
				return false;
			continue;
		}
		float ta = (cam.mn[i] - org[i]) / dir[i], tb = (cam.mx[i] - org[i]) / dir[i];
		if (ta > tb)
			std::swap(ta, tb);
		t0 = max(t0, ta);
		t1 = min(t1, tb);
		if (t0 > t1)
			return false;
	}
	return true;
}

static void EntPreview_SetHover(bool on)
{
	on = on && !g_ep.noDrag;
	if (g_ep.hover == on)
		return;
	g_ep.hover = on;
	if (g_ep.wnd)
		InvalidateRect(g_ep.wnd, NULL, FALSE);
}

// the faint floor grid: its spacing and reach
#define EP_GRID_STEP	16.0f
static float EntPreview_GridExtent(const EntPreviewCam &cam)
{
	return ceilf(cam.radius * 1.5f / EP_GRID_STEP) * EP_GRID_STEP;
}

// the grid alone, drawn with GDI into the preview's spot while a splitter drag hides the GL view
static void EntPreview_DrawGridGDI(HDC dc, const RECT &pv)
{
	const EntClass *ec = g_ep.ec;
	int w = pv.right - pv.left, h = pv.bottom - pv.top;
	if (!ec || w <= 0 || h <= 0)
		return;
	EntPreviewCam cam;
	EntPreview_Camera(ec, w, h, cam);
	glm::mat4 m = cam.proj * cam.view;
	float ext = EntPreview_GridExtent(cam);
	auto lighter = [](int c) { return min(255, c + 20); };	// the GL view's +0.08
	HPEN pen = CreatePen(PS_SOLID, 1, RGB(lighter(GetRValue(Theme::Field)), lighter(GetGValue(Theme::Field)), lighter(GetBValue(Theme::Field))));
	int saved = SaveDC(dc);
	IntersectClipRect(dc, pv.left, pv.top, pv.right, pv.bottom);
	SelectObject(dc, pen);
	auto toScreen = [&](const glm::vec4 &c)
	{
		POINT s;
		s.x = pv.left + (int)lroundf((c.x / c.w * 0.5f + 0.5f) * w);
		s.y = pv.top + (int)lroundf((0.5f - c.y / c.w * 0.5f) * h);
		return s;
	};
	auto line = [&](vec3 a, vec3 b)
	{
		glm::vec4 p = m * glm::vec4(a, 1), q = m * glm::vec4(b, 1);
		// cut at the near plane (z >= -w), as GL does
		float da = p.z + p.w, db = q.z + q.w;
		if (da < 0 && db < 0)
			return;
		if (da < 0)
			p = p + (q - p) * (da / (da - db));
		else if (db < 0)
			q = q + (p - q) * (db / (db - da));
		if (p.w <= 1e-4f || q.w <= 1e-4f)
			return;
		POINT s[2] = { toScreen(p), toScreen(q) };
		Polyline(dc, s, 2);
	};
	const vec3 &c = cam.center;
	float z = cam.mn.z;
	for (float t = -ext; t <= ext; t += EP_GRID_STEP)
	{
		line(vec3(c.x + t, c.y - ext, z), vec3(c.x + t, c.y + ext, z));
		line(vec3(c.x - ext, c.y + t, z), vec3(c.x + ext, c.y + t, z));
	}
	RestoreDC(dc, saved);
	DeleteObject(pen);
}

static void EntPreview_Render(int w, int h)
{
	glViewport(0, 0, w, h);
	float bg[3] = { GetRValue(Theme::Field) / 255.0f, GetGValue(Theme::Field) / 255.0f, GetBValue(Theme::Field) / 255.0f };
	glClearColor(bg[0], bg[1], bg[2], 1);
	glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
	const EntClass *ec = g_ep.ec;
	if (!ec)
		return;

	EntPreviewCam cam;
	EntPreview_Camera(ec, w, h, cam);
	const vec3 mn = cam.mn, mx = cam.mx, center = cam.center;
	glMatrixMode(GL_PROJECTION);
	glLoadMatrixf(&cam.proj[0][0]);
	glMatrixMode(GL_MODELVIEW);
	glLoadMatrixf(&cam.view[0][0]);

	glDisable(GL_CULL_FACE);
	glDisable(GL_BLEND);
	glEnable(GL_DEPTH_TEST);
	glDepthFunc(GL_LEQUAL);
	glDepthMask(GL_TRUE);
	glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
	glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);

	// a faint grid under its feet
	glDisable(GL_TEXTURE_2D);
	glLineWidth(1);
	glColor3f(bg[0] + 0.08f, bg[1] + 0.08f, bg[2] + 0.08f);
	float ext = EntPreview_GridExtent(cam);
	glBegin(GL_LINES);
	for (float t = -ext; t <= ext; t += EP_GRID_STEP)
	{
		glVertex3f(center.x + t, center.y - ext, mn.z);
		glVertex3f(center.x + t, center.y + ext, mn.z);
		glVertex3f(center.x - ext, center.y + t, mn.z);
		glVertex3f(center.x + ext, center.y + t, mn.z);
	}
	glEnd();

	bool drawn = false;
	if (g_ep.anim && !g_ep.anim->anims.empty())
	{	// play the picked animation at Quake's 10 frames a second, blended between frames
		const Models::anim_t &a = g_ep.anim->anims[min(g_ep.animIndex, (int)g_ep.anim->anims.size() - 1)];
		float t = (PanelTick() - g_ep.animStart) / 100.0f;	// panel previews always play; Animate Models is 3D view only
		int step = (int)t % a.count;
		Models::DrawAnim(*g_ep.anim, a.first + step, a.first + (step + 1) % a.count, t - floorf(t), ec->color, true);
		drawn = true;
	}
	else if (ec->IsPointClass())
		drawn = Models::Draw(g_project.basePath, ec->name, g_ep.spawnflags,
			g_map.world ? g_map.world->GetKeyValueInt("worldtype") : 0, vec3(0), 0, ec->color, true);
	glBindTexture(GL_TEXTURE_2D, 0);
	glDisable(GL_TEXTURE_2D);
	if (!drawn)
	{
		Texture *tex = nullptr;	// triggers show the trigger texture when one is loaded
		if (!ec->IsPointClass() && !ec->name.compare(0, 8, "trigger_"))
		{
			auto it = Textures::texMap.find("trigger");
			if (it != Textures::texMap.end() && it->second && it->second->glTex.TexNum() != (unsigned)-1)
				tex = it->second;
		}
		EntPreview_Box(mn, mx, ec->color, tex);
	}

	if (g_ep.hover || g_ep.dragging == 3)
	{	// under the cursor: its bounding box, through the model, so it can be picked up
		glDisable(GL_DEPTH_TEST);
		glColor3f(0.75f, 0.75f, 0.75f);
		glBegin(GL_LINES);
		for (int i = 0; i < 8; i++)
			for (int k = 1; k < 8; k <<= 1)
				if (!(i & k))
				{
					int j = i | k;
					glVertex3f(i & 4 ? mx.x : mn.x, i & 2 ? mx.y : mn.y, i & 1 ? mx.z : mn.z);
					glVertex3f(j & 4 ? mx.x : mn.x, j & 2 ? mx.y : mn.y, j & 1 ? mx.z : mn.z);
				}
		glEnd();
		glEnable(GL_DEPTH_TEST);
	}
}

static void EntPreview_Paint()
{
	RECT r;
	GetClientRect(g_ep.wnd, &r);
	if (r.right <= 0 || r.bottom <= 0)
		return;
	// models' skins live in the main views' context, so wait until it exists
	if (!g_ep.rc)
	{
		if (!WindowGL::wBaseHGLRC)
		{
			FillRect(g_ep.dc, &r, Theme::Brush(Theme::Field));
			return;
		}
		g_ep.rc = wglCreateContext(g_ep.dc);
		if (!g_ep.rc)
			return;
		if (!wglShareLists(WindowGL::wBaseHGLRC, g_ep.rc))
		{
			wglDeleteContext(g_ep.rc);
			g_ep.rc = NULL;
			return;
		}
	}
	HDC prevDC = wglGetCurrentDC();
	HGLRC prevRC = wglGetCurrentContext();
	if (!wglMakeCurrent(g_ep.dc, g_ep.rc))
		return;
	EntPreview_Render(r.right, r.bottom);
	SwapBuffers(g_ep.dc);
	// the editor expects one of its own contexts to stay current
	if (prevRC)
		wglMakeCurrent(prevDC, prevRC);
	else if (WindowGL::wBaseHGLRC)
		wglMakeCurrent(WindowGL::wBaseHDC, WindowGL::wBaseHGLRC);
}

static LRESULT CALLBACK EntPreview_Proc(HWND wnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
	switch (msg)
	{
	case WM_CREATE:
		g_ep.dc = GetDC(wnd);
		if (!WindowGL::SetFormat(g_ep.dc))
			return -1;
		return 0;
	case WM_DESTROY:
		if (g_ep.rc)
		{
			if (wglGetCurrentContext() == g_ep.rc)
			{
				if (!WindowGL::wBaseHGLRC || !wglMakeCurrent(WindowGL::wBaseHDC, WindowGL::wBaseHGLRC))
					wglMakeCurrent(NULL, NULL);
			}
			wglDeleteContext(g_ep.rc);
		}
		if (g_ep.dc)
			ReleaseDC(wnd, g_ep.dc);
		g_ep.rc = NULL;
		g_ep.dc = NULL;
		g_ep.wnd = NULL;
		return 0;
	case WM_ERASEBKGND:
		return 1;
	case WM_PAINT:
	{
		PAINTSTRUCT ps;
		BeginPaint(wnd, &ps);
		if (!g_epSwapped || wnd == g_ep.wnd)	// the panel's own waits while the dialog's is up
			EntPreview_Paint();
		EndPaint(wnd, &ps);
		return 0;
	}
	case WM_LBUTTONDOWN:
	case WM_RBUTTONDOWN:
	case WM_MBUTTONDOWN:
		if (g_ep.dragging)
			return 0;	// one button at a time
		EntPreview_SetHover(EntPreview_HitBox((short)LOWORD(lParam), (short)HIWORD(lParam)));
		// left on the model picks it up; left beside it does nothing
		if (msg == WM_LBUTTONDOWN && !g_ep.hover)
			return 0;
		g_ep.dragging = msg == WM_LBUTTONDOWN ? 3 : msg == WM_MBUTTONDOWN ? 2 : 1;
		g_ep.last = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
		g_entDrag.armed = g_entDrag.active = false;
		if (g_ep.dragging == 3)
			EntDrag_Arm(g_ep.ec);	// left: the class goes to the views, like from the list
		else
			SetCursor(LoadCursor(NULL, IDC_SIZEALL));	// turning or panning, not the grab hand
		SetCapture(wnd);
		return 0;
	case WM_SETCURSOR:
		if (LOWORD(lParam) == HTCLIENT && !g_ep.dragging)
		{	// the hand only over the model: that's what can be dragged out
			SetCursor(LoadCursor(NULL, g_ep.hover ? IDC_HAND : IDC_ARROW));
			return TRUE;
		}
		break;
	case WM_MOUSELEAVE:
		if (!g_ep.dragging)
			EntPreview_SetHover(false);
		return 0;
	case WM_MOUSEMOVE:
		if (!g_ep.dragging)
		{
			TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, wnd, 0 };
			TrackMouseEvent(&tme);
			EntPreview_SetHover(EntPreview_HitBox((short)LOWORD(lParam), (short)HIWORD(lParam)));
			SetCursor(LoadCursor(NULL, g_ep.hover ? IDC_HAND : IDC_ARROW));
			return 0;
		}
		if (g_ep.dragging == 3 && GetCapture() == wnd)
		{
			if (!EntDrag_Move() && !g_entDrag.armed)
				SetCursor(LoadCursor(NULL, IDC_NO));	// worldspawn: nothing to drag
			return 0;
		}
		if (g_ep.dragging && GetCapture() == wnd)
		{
			POINT p = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
			SetCursor(LoadCursor(NULL, IDC_SIZEALL));
			if (g_ep.dragging == 2)
			{	// pan: about one pixel per pixel at the model's distance
				RECT cr;
				GetClientRect(wnd, &cr);
				const EntClass *ec = g_ep.ec;
				float size = ec ? max(16.0f, glm::length(ec->maxs - ec->mins)) : 32.0f;
				float perPixel = size * 1.2f / g_ep.zoom / max(1, (int)cr.bottom);
				g_ep.panX -= (p.x - g_ep.last.x) * perPixel;
				g_ep.panY += (p.y - g_ep.last.y) * perPixel;
			}
			else
			{
				g_ep.yaw -= (p.x - g_ep.last.x) * 0.6f;
				g_ep.pitch = min(85.0f, max(-60.0f, g_ep.pitch + (p.y - g_ep.last.y) * 0.4f));
			}
			g_ep.last = p;
			InvalidateRect(wnd, NULL, FALSE);
		}
		return 0;
	case WM_LBUTTONUP:
	case WM_RBUTTONUP:
	case WM_MBUTTONUP:
	case WM_CAPTURECHANGED:
	{
		int was = g_ep.dragging;
		if (msg != WM_CAPTURECHANGED && was != (msg == WM_LBUTTONUP ? 3 : msg == WM_MBUTTONUP ? 2 : 1))
			return 0;	// not the button that started it
		g_ep.dragging = 0;
		if (msg != WM_CAPTURECHANGED && GetCapture() == wnd)
			ReleaseCapture();	// comes back as WM_CAPTURECHANGED with nothing left to do
		{	// the box stays only if the cursor is still on it
			POINT c;
			GetCursorPos(&c);
			ScreenToClient(wnd, &c);
			RECT cr;
			GetClientRect(wnd, &cr);
			EntPreview_SetHover(PtInRect(&cr, c) && EntPreview_HitBox(c.x, c.y));
			InvalidateRect(wnd, NULL, FALSE);
		}
		if (was == 3)
		{
			if (msg == WM_LBUTTONUP)
				EntDrag_Drop();
			else
			{	// lost the mouse (alt-tab...): no drop
				g_entDrag.armed = g_entDrag.active = false;
				EntDrag_SetGhost(-1, vec3(0));
			}
		}
		return 0;
	}
	case WM_TIMER:
		if (wParam == EP_TIMER && IsWindowVisible(wnd) && (!g_epSwapped || wnd == g_ep.wnd))
			InvalidateRect(wnd, NULL, FALSE);
		return 0;

	case WM_MOUSEWHEEL:
		g_ep.zoom = min(4.0f, max(0.5f, g_ep.zoom * powf(1.15f, GET_WHEEL_DELTA_WPARAM(wParam) / (float)WHEEL_DELTA)));
		InvalidateRect(wnd, NULL, FALSE);
		return 0;
	}
	return DefWindowProc(wnd, msg, wParam, lParam);
}

static void EntPreview_Create(HWND parent)
{
	if (g_ep.wnd)
		return;
	// so the dialog's own painting leaves the GL view alone
	SetWindowLong(parent, GWL_STYLE, GetWindowLong(parent, GWL_STYLE) | WS_CLIPCHILDREN);
	WNDCLASSA wc = {};
	wc.style = CS_OWNDC;
	wc.lpfnWndProc = EntPreview_Proc;
	wc.hInstance = g_qeglobals.d_hInstance;
	wc.hCursor = LoadCursor(NULL, IDC_ARROW);	// the hand shows over the model only (WM_SETCURSOR)
	wc.lpszClassName = "EqdEntPreview";
	RegisterClassA(&wc);
	g_ep.wnd = CreateWindowExA(0, "EqdEntPreview", "", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_CLIPCHILDREN | WS_BORDER,
		0, 0, 10, 10, parent, NULL, g_qeglobals.d_hInstance, NULL);
	if (!g_ep.wnd)
		return;
	Theme::DarkBorder(g_ep.wnd);	// dark 1px frame, like the views'
	// the animation picker sits under the preview (a sibling: GL would paint over a child)
	g_ep.combo = CreateWindowExA(0, "COMBOBOX", "", WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST,
		4, 4, 100, 300, parent, NULL, g_qeglobals.d_hInstance, NULL);
	SendMessage(g_ep.combo, WM_SETFONT, (WPARAM)Theme::UIFont(), FALSE);
	Theme::DarkChild(g_ep.combo, 0);
	EntPreview_FillAnims();
}

static LRESULT CALLBACK EntSplitterProc(HWND wnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
	return g_wndEntity->SplitterProc(wnd, uMsg, wParam, lParam);
}

// 0 below the class list, 1 below the description
void WndEntity::CreateSplitters()
{
	WNDCLASSA wc = {};
	wc.lpfnWndProc = EntSplitterProc;
	wc.hInstance = g_qeglobals.d_hInstance;
	wc.hCursor = LoadCursor(NULL, IDC_SIZENS);
	wc.lpszClassName = "EntSplitter";
	RegisterClassA(&wc);

	for (int i = 0; i < 3; i++)
	{
		w_hwndSplit[i] = CreateWindowA("EntSplitter", "", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS,
			0, 0, 10, 10, w_hwndEntDialog, NULL, g_qeglobals.d_hInstance, NULL);
		SetWindowLongPtr(w_hwndSplit[i], GWLP_USERDATA, i);
	}
}

LRESULT WndEntity::SplitterProc(HWND wnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
	POINT p;
	switch (uMsg)
	{
	case WM_PAINT:
	{
		PAINTSTRUCT ps;
		RECT r;
		HDC dc = BeginPaint(wnd, &ps);
		GetClientRect(wnd, &r);
		Theme::Fill(dc, r, Theme::Panel);	// same as the panel around it
		Theme::Grip(dc, r.right / 2, r.bottom / 2, GetWindowLongPtr(wnd, GWLP_USERDATA) == 2);
		EndPaint(wnd, &ps);
		return 0;
	}

	case WM_SETCURSOR:
		if (GetWindowLongPtr(wnd, GWLP_USERDATA) == 2)
		{	// the one between the list and the preview drags sideways
			SetCursor(LoadCursor(NULL, IDC_SIZEWE));
			return TRUE;
		}
		break;

	case WM_LBUTTONDOWN:
		GetCursorPos(&p);	// screen coordinates, because the splitter moves
		dragBar = (int)GetWindowLongPtr(wnd, GWLP_USERDATA);
		dragY = p.y;
		dragX = p.x;
		dragClass = availW * classPct / 10000;
		dragList = availH * listPct / 10000;
		dragComment = availH * commentPct / 10000;
		// bars that resize the preview: draw the dialog off screen while dragging,
		// so no ghost frames or flashes. the GL preview can't take part in that
		// (it goes black and smears the splitters), so it steps out until the drag
		// ends. the bar under the description leaves the preview alone: the preview
		// stays and only the boxes below it are redrawn
		if (dragBar != 1)
		{
			if (g_ep.wnd && IsWindowVisible(g_ep.wnd))
			{
				ShowWindow(g_ep.wnd, SW_HIDE);
				g_ep.hiddenForDrag = true;
			}
			SetWindowLong(w_hwndEntDialog, GWL_EXSTYLE, GetWindowLong(w_hwndEntDialog, GWL_EXSTYLE) | WS_EX_COMPOSITED);
		}
		SetCapture(wnd);
		return 0;

	case WM_MOUSEMOVE:
	{
		if (dragBar < 0 || availH <= 0 || GetCapture() != wnd)
			return 0;
		GetCursorPos(&p);
		if (dragBar == 2)
		{	// share the width between the class list and the preview
			if (availW <= 0)
				return 0;
			int w = max(80, min(dragClass + (int)(p.x - dragX), availW - 60));
			classPct = (w * 10000 + availW - 1) / availW;
			ResizeControls();
			return 0;
		}
		const int least = 40;
		int move = p.y - dragY;
		int list = dragList, comment = dragComment;
		// the description can be squeezed to nothing; its bar stays to drag it back
		const int fold = 16;
		if (dragBar == 0)
		{	// trade height between the class list and the description
			move = max(least - list, min(move, comment));
			list += move;
			comment -= move;
		}
		else
		{	// trade height between the description and the key/value table
			move = max(-comment, min(move, availH - list - comment - least));
			comment += move;
		}
		if (comment < fold)
		{
			if (dragBar == 0)
				list += comment;
			comment = 0;
		}
		// round up, so converting back to pixels doesn't creep
		listPct = (list * 10000 + availH - 1) / availH;
		commentPct = (comment * 10000 + availH - 1) / availH;
		ResizeControls();
		return 0;
	}

	case WM_LBUTTONUP:
		if (GetCapture() == wnd)
			ReleaseCapture();
		return 0;

	case WM_CAPTURECHANGED:
		if (dragBar >= 0)
		{
			dragBar = -1;
			SetWindowLong(w_hwndEntDialog, GWL_EXSTYLE, GetWindowLong(w_hwndEntDialog, GWL_EXSTYLE) & ~WS_EX_COMPOSITED);
			if (g_ep.hiddenForDrag)
			{
				g_ep.hiddenForDrag = false;
				ShowWindow(g_ep.wnd, SW_SHOWNA);
			}
			RedrawWindow(w_hwndEntDialog, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
			SavePct("EntListPct", listPct);
			SavePct("EntCommentPct", commentPct);
			SavePct("EntClassWPct", classPct);
		}
		return 0;
	}
	return DefWindowProc(wnd, uMsg, wParam, lParam);
}

HWND g_hwndEntity;

#define DLGBORDER_X		2
#define DLGBORDER_Y		2



WndEntity::WndEntity()
{
	name = "EntityWindow";
	vbits = W_ENTITY;
	minWidth = 320;
	minHeight = 480;
}

WndEntity::~WndEntity()
{
}

void WndEntity::Initialize()
{
	floating = true;
	Create();
	SetTitle("Entity Editor");
	g_hwndEntity = wHwnd;

	ev = new EntityView();
	listPct = LoadPct("EntListPct", listPct);
	commentPct = LoadPct("EntCommentPct", commentPct);
	classPct = max(1000, min(LoadPct("EntClassWPct", classPct), 9000));
	if (listPct <= 100) listPct *= 100;		// saved by an older build as percent
	if (commentPct <= 100) commentPct *= 100;
	listPct = max(500, min(listPct, 8000));
	if (commentPct > 0)	// 0: the description is folded away, only its bar shows
		commentPct = max(500, min(commentPct, 9000 - listPct));
	CreateControls();
	Theme::DarkDialog(w_hwndEntDialog);
	CreateSplitters();	// after theming, which would give them borders
	EntPreview_Create(w_hwndEntDialog);
	w_hwndWads = WadPanel_Create(w_hwndEntDialog);	// also after theming; hidden until the wad row is picked
	EntPanel_Create(w_hwndEntDialog, w_hwndWads);	// the ImGui panel over it all
	ResizeControls();
	RestorePosition();	// something in ResizeControls forces the window to visible
}



/*
========================================================================

	PROCS

========================================================================
*/

void WndEntity::SelectEntityColor(const char *key)
{
	WndMain_SetInspectorMode(W_ENTITY);

	vec3 color(1);
	bool prevColor;
	EntityView::entEpair_t* colorep;

	colorep = ev->FindKV(key);
	prevColor = (colorep && !colorep->mixed);
	if (prevColor)
	{
		sscanf(colorep->kv.GetValue().c_str(), "%f %f %f", &color.x, &color.y, &color.z);
		float mx = max(color.x, max(color.y, color.z));
		if (mx > 1)
			color /= 255.0f;	// written as 0-255
	}

	if ( (prevColor && DoColorSelect(color, color, true)) || DoColorSelect(color, true))
	{
		if (color == vec3(0))
			color = vec3(1);
		char buffer[64];
		VecToString(color, buffer);

		SetWindowTextA(w_hwndCtrls[ENT_KEYFIELD], key);
		SetWindowText(w_hwndCtrls[ENT_VALUEFIELD], buffer);
		SetKeyValue();

		WndMain_UpdateWindows(W_CAMERA | W_ENTITY);
	}

}

/*
=========================
WndEntity::FieldProc

handle tab and enter
=========================
*/
BOOL CALLBACK WndFieldProc( HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam )
{
	return g_wndEntity->FieldProc(hWnd, uMsg, wParam, lParam);
}

BOOL WndEntity::FieldProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
	switch (uMsg)
	{
	case WM_MOUSEWHEEL:
		if (hWnd == w_hwndCtrls[ENT_VALUEFIELD] && WheelValue((short)HIWORD(wParam) > 0))
			return 0;
		break;

	case WM_CHAR:
		if (LOWORD(wParam) == VK_TAB)
			return FALSE;
		if (LOWORD(wParam) == VK_RETURN)
			return FALSE;
		if (LOWORD(wParam) == VK_ESCAPE)
		{
			g_wndCamera->Focus();
			return FALSE;
		}
		break;

	case WM_KEYDOWN:
		if (LOWORD(wParam) == VK_TAB)
		{
			if (hWnd == w_hwndCtrls[ENT_KEYFIELD])
			{
				SetFocus(w_hwndCtrls[ENT_VALUEFIELD]);
				SendMessage(w_hwndCtrls[ENT_VALUEFIELD], EM_SETSEL, 0, -1);
			}
			else
			{
				SetFocus(w_hwndCtrls[ENT_KEYFIELD]);
				SendMessage(w_hwndCtrls[ENT_KEYFIELD], EM_SETSEL, 0, -1);
			}
		}
		if (LOWORD(wParam) == VK_RETURN)
		{
			if (hWnd == w_hwndCtrls[ENT_KEYFIELD])
			{
				SendMessage(w_hwndCtrls[ENT_VALUEFIELD], WM_SETTEXT, 0, (LPARAM)"");
				SetFocus(w_hwndCtrls[ENT_VALUEFIELD]);
			}
			else
			{
				SetKeyValue();
				SetFocus(w_hwndCtrls[ENT_KEYFIELD]);	// sikk - Made sense to keep focus 
				SendMessage(w_hwndCtrls[ENT_KEYFIELD], EM_SETSEL, 0, 1024);
			}
		}
		break;

	case WM_LBUTTONDOWN:
		g_wndEntity->BringToTop();
		SetFocus(wHwnd);
		break;
	}
	return CallWindowProc(DefaultFieldProc, hWnd, uMsg, wParam, lParam);
}

/*
=========================
WndEntity::EntityListProc

handle enter
=========================
*/
BOOL CALLBACK WndEntityListProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
	return g_wndEntity->EntityListProc(hWnd, uMsg, wParam, lParam);
}

/*
=========================
WndEntity::PropsProc

the key/value list: clicking the color square of a color key opens the picker
=========================
*/
static LRESULT CALLBACK WndPropsProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
	return g_wndEntity->PropsProc(hWnd, uMsg, wParam, lParam);
}

LRESULT WndEntity::PropsProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
	if (uMsg == WM_LBUTTONDOWN || uMsg == WM_LBUTTONDBLCLK)
	{
		POINT p = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
		LRESULT hit = SendMessage(hWnd, LB_ITEMFROMPOINT, 0, lParam);
		int row = LOWORD(hit);
		RECT r;
		char text[1024] = "";
		if (!HIWORD(hit) && SendMessage(hWnd, LB_GETITEMRECT, row, (LPARAM)&r) != LB_ERR &&
			SendMessageA(hWnd, LB_GETTEXTLEN, row, 0) < (LRESULT)sizeof(text))
		{
			SendMessageA(hWnd, LB_GETTEXT, row, (LPARAM)text);
			char *tab = strchr(text, '\t');
			if (tab)
				*tab = 0;
			RECT sw = Theme::KeyValueSwatch(r);
			InflateRect(&sw, 3, 3);
			if (Theme::IsColorKey(text) && PtInRect(&sw, p))
			{
				SendMessage(hWnd, LB_SETCURSEL, row, 0);
				EditKeyValue();		// fill the key and value fields like a normal click
				std::string key = text;
				SelectEntityColor(key.c_str());
				return 0;
			}
		}
	}
	return CallWindowProc(DefaultPropsProc, hWnd, uMsg, wParam, lParam);
}

BOOL WndEntity::EntityListProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
	switch (uMsg)
	{
	case WM_KEYDOWN:
		if (LOWORD(wParam) == VK_RETURN)
		{
			SendMessage(w_hwndEntDialog, WM_COMMAND, (LBN_DBLCLK << 16) + IDC_E_LIST, 0);
			return 0;
		}
		break;

	case WM_LBUTTONDOWN:
	{
		Focus();
		LRESULT r = CallWindowProc(DefaultEntityListProc, hWnd, uMsg, wParam, lParam);	// selects the row
		LRESULT hit = SendMessage(hWnd, LB_ITEMFROMPOINT, 0, lParam);
		g_entDrag.armed = false;
		if (!HIWORD(hit))
			EntDrag_Arm((const EntClass*)SendMessage(hWnd, LB_GETITEMDATA, LOWORD(hit), 0));
		return r;
	}
	case WM_MOUSEMOVE:
		if ((wParam & MK_LBUTTON) && EntDrag_Move())
			return 0;	// don't let the list drag its selection about
		break;
	case WM_LBUTTONUP:
		if (EntDrag_Drop())
		{
			if (GetCapture() == hWnd)
				ReleaseCapture();
			return 0;
		}
		break;
	case WM_CAPTURECHANGED:
		if (g_entDrag.active && (HWND)lParam != hWnd)
			{ g_entDrag.armed = g_entDrag.active = false; EntDrag_SetGhost(-1, vec3(0)); }
		break;
	}
	return CallWindowProc(DefaultEntityListProc, hWnd, uMsg, wParam, lParam);
}

/*
=========================
WndEntity::FilterProc

Esc clears the filter (or leaves it when already empty),
Down/Enter go to the class list
=========================
*/
static LRESULT CALLBACK WndFilterProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
	return g_wndEntity->FilterProc(hWnd, uMsg, wParam, lParam);
}

LRESULT WndEntity::FilterProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
	switch (uMsg)
	{
	case WM_GETDLGCODE:
		return CallWindowProc(DefaultFilterProc, hWnd, uMsg, wParam, lParam) | DLGC_WANTALLKEYS;

	case WM_CHAR:
		if (wParam == VK_RETURN || wParam == VK_ESCAPE || wParam == VK_TAB)
			return 0;	// no beep
		break;

	case WM_KEYDOWN:
		if (wParam == VK_ESCAPE)
		{
			if (GetWindowTextLength(hWnd) > 0)
				SetWindowText(hWnd, "");
			else
				g_wndCamera->Focus();
			return 0;
		}
		if (wParam == VK_DOWN || wParam == VK_RETURN)
		{
			HWND list = w_hwndCtrls[ENT_CLASSLIST];
			if (SendMessage(list, LB_GETCOUNT, 0, 0) > 0)
			{
				if (SendMessage(list, LB_GETCURSEL, 0, 0) == LB_ERR)
				{
					SendMessage(list, LB_SETCURSEL, 0, 0);
					UpdateListSel();
				}
				SetFocus(list);
			}
			return 0;
		}
		break;

	case WM_LBUTTONDOWN:
		g_wndEntity->BringToTop();
		break;
	}
	return CallWindowProc(DefaultFilterProc, hWnd, uMsg, wParam, lParam);
}

/*
=========================
EntityWndProc
=========================
*/

BOOL CALLBACK WndEntityProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
	if (!g_wndEntity->w_hwndEntDialog)
		g_wndEntity->w_hwndEntDialog = hWnd;
	return g_wndEntity->EntityDlgProc(uMsg, wParam, lParam);
}

// FIXME: htf do you keep the entity window bar focus-blue when the dialog controls are focused?
BOOL CALLBACK WndEntity::EntityDlgProc(UINT uMsg, WPARAM wParam, LPARAM lParam)
{
	INT_PTR themed;
	if (uMsg == WM_COMMAND)
		EntPanel_Redraw();	// a hidden control changed: show it
	if (uMsg == WM_ERASEBKGND && g_ep.hiddenForDrag && g_ep.wnd)
	{	// a splitter drag hid the preview: its spot keeps the dark background and the grid
		HDC dc = (HDC)wParam;
		RECT c, pv;
		GetClientRect(w_hwndEntDialog, &c);
		Theme::Fill(dc, c, Theme::Panel);
		GetWindowRect(g_ep.wnd, &pv);
		MapWindowPoints(NULL, w_hwndEntDialog, (POINT*)&pv, 2);
		Theme::Fill(dc, pv, Theme::Field);
		EntPreview_DrawGridGDI(dc, pv);	// the floor grid stays; only the model steps out
		SetWindowLongPtr(w_hwndEntDialog, DWLP_MSGRESULT, TRUE);
		return TRUE;
	}
	if (Theme::DialogMessage(w_hwndEntDialog, uMsg, wParam, lParam, themed))
		return (BOOL)themed;
	if (uMsg == WM_COMMAND && (HWND)lParam == g_ep.combo && g_ep.combo)
	{	// another animation for the preview
		if (HIWORD(wParam) == CBN_SELCHANGE)
		{
			g_ep.animIndex = max(0, (int)SendMessage(g_ep.combo, CB_GETCURSEL, 0, 0));
			g_ep.animStart = PanelTick();
			if (g_ep.wnd)
				InvalidateRect(g_ep.wnd, NULL, FALSE);
		}
		if (HIWORD(wParam) == CBN_CLOSEUP)
			SetFocus(g_hwndMain);	// hotkeys keep working
		return TRUE;
	}

	switch (uMsg)
	{
	case WM_COMMAND:
		switch (LOWORD(wParam))
		{
		case IDC_E_CREATE:
			Focus();
			CreateEntity();
			break;
		case IDC_E_DEFAULTS:
		{
			DWORD on = SendMessage(w_hwndDefaults, BM_GETCHECK, 0, 0) == BST_CHECKED;
			RegSetKeyValueA(HKEY_CURRENT_USER, QE3_WIN_REGISTRY, "ShowDefaultKeys", REG_DWORD, &on, sizeof(on));
			UpdateUI();
			break;
		}
		case IDC_E_CHOICES:
			ChoicePopup();
			break;
		case IDC_E_VALUE_FIELD:
		case IDC_E_KEY_FIELD:
			if (HIWORD(wParam) == EN_CHANGE)
				UpdateColorSwatch();
			break;
		case IDC_E_COLOR:
			SelectEntityColor();
			break;
		case IDC_E_ADDPROP:
			Focus();
			SetKeyValue();
			break;
		case IDC_E_DELPROP:
			Focus();
			RemoveKeyValue();
			break;
		case IDC_E_0:
			Focus();
			ApplyAngle(0);
			break;
		case IDC_E_45:
			Focus();
			ApplyAngle(45);
			break;
		case IDC_E_90:
			Focus();
			ApplyAngle(90);
			break;
		case IDC_E_135:
			Focus();
			ApplyAngle(135);
			break;
		case IDC_E_180:
			Focus();
			ApplyAngle(180);
			break;
		case IDC_E_225:
			Focus();
			ApplyAngle(225);
			break;
		case IDC_E_270:
			Focus();
			ApplyAngle(270);
			break;
		case IDC_E_315:
			Focus();
			ApplyAngle(315);
			break;
		case IDC_E_UP:
			Focus();
			ApplyAngle(-1);
			break;
		case IDC_E_DOWN:
			Focus();
			ApplyAngle(-2);
			break;

		case IDC_E_FLAG1:
		case IDC_E_FLAG2:
		case IDC_E_FLAG3:
		case IDC_E_FLAG4:
		case IDC_E_FLAG5:
		case IDC_E_FLAG6:
		case IDC_E_FLAG7:
		case IDC_E_FLAG8:
		case IDC_E_FLAG9:
		case IDC_E_FLAG10:
		case IDC_E_FLAG11:
		case IDC_E_FLAG12:
		case IDC_E_FLAG13:
		case IDC_E_FLAG14:
		case IDC_E_FLAG15:
		case IDC_E_FLAG16:
			Focus();
			FlagChecked(LOWORD(wParam) - IDC_E_FLAG1 + 1);
			break;

		case IDC_E_PROPS:
			switch (HIWORD(wParam))
			{
			case LBN_SELCHANGE:
				EditKeyValue();
				return TRUE;
			}
			break;

		case IDC_E_CATEGORY:
			if (HIWORD(wParam) == CBN_SELCHANGE)
			{
				FillClassList();
				SelectCurrentClass();
			}
			break;

		case IDC_E_FILTER:
			if (HIWORD(wParam) == EN_CHANGE)
			{
				FillClassList();
				SelectCurrentClass();
			}
			break;

		case IDC_E_LIST:
			switch (HIWORD(wParam))
			{
			case LBN_SELCHANGE:
			{
				UpdateListSel();

				return TRUE;
				break;
			}

			case LBN_DBLCLK:
			{
				int cur = (int)SendMessage(w_hwndCtrls[ENT_CLASSLIST], LB_GETCURSEL, 0, 0);
				if (!EntSelectRowIfInMap(w_hwndCtrls[ENT_CLASSLIST], cur))
					CreateEntity();
				g_wndCamera->Focus();
			}
				break;
			}
			break;

		default:
			return DefWindowProc(w_hwndEntDialog, uMsg, wParam, lParam);
		}
		return 0;

		// sikk---> LMB Bring to Top
	case WM_LBUTTONDOWN:
	case WM_RBUTTONDOWN:
	case WM_MBUTTONDOWN:
		break;
		// <---sikk
	}
	return DefWindowProc(w_hwndEntDialog, uMsg, wParam, lParam);
}

/*
==================
WndEntity::WindowProcedure
==================
*/
int WndEntity::WindowProcedure(UINT uMsg, WPARAM wParam, LPARAM lParam)
{
	switch (uMsg)
	{
	case WM_CLOSE:
		Hide();
		return 0;

	case WM_NCRBUTTONUP:
		if (floating && WndMain_CaptionMenu(wHwnd, wParam, lParam))
			return 0;
		break;

	case WM_CONTEXTMENU:
		if (floating && WndMain_FrameContextMenu(wHwnd, lParam))
			return 0;
		break;

	case WM_NCHITTEST:
		if (floating)
			if (int hit = WndMain_FloatHitTest(wHwnd, lParam))
				return hit;
		break;

	case WM_MOUSEWHEEL:
		Focus();
		POINT	point;
		HWND	wnd;
		point.x = (short)LOWORD(lParam);
		point.y = (short)HIWORD(lParam);
		wnd = ChildWindowFromPointEx(w_hwndEntDialog, point, CWP_SKIPINVISIBLE);	// not the hidden controls under the ImGui panel
		SendMessage(wnd, uMsg, wParam, lParam);
		return 0;

	case WM_SIZE:
		GetClientRect(wHwnd, &clientRect);
		OnResized();
		InvalidateRect(wHwnd, NULL, FALSE);
		return 0;

	case WM_SIZING:
		if (floating)
		{
			WndMain_SnapFloating(wHwnd, (LPRECT)lParam, (int)wParam);	// to the other floating windows
			return 1;
		}
		if (TryDocking(wParam, (LPRECT)lParam))
			return 1;
		break;

	case WM_MOVING:
		if (floating)
		{
			WndMain_SnapFloating(wHwnd, (LPRECT)lParam, 0);
			return 1;
		}
		if (TryDocking(0, (LPRECT)lParam))
			return 1;
		break;

	case WM_GETMINMAXINFO:
		{
			LPMINMAXINFO lpmmi = (LPMINMAXINFO)lParam;
			lpmmi->ptMinTrackSize.x = minWidth;
			lpmmi->ptMinTrackSize.y = minHeight;
		}
		return 0;

	// lunaran FIXME: this keeps the entity title bar activated when child ctrls are focused, but prevents 
	// it being darkened again when they're unfocused for another window, because no message goes through
	// this hwnd in that case
	case WM_KILLFOCUS:
	//	SendMessage(wHwnd, WM_NCACTIVATE, (GetParent((HWND)wParam) == w_hwndEntDialog), 0);
	//	return 0;
	case WM_SETFOCUS:
		SendMessage(wHwnd, WM_NCACTIVATE, (uMsg == WM_SETFOCUS), 0);
		return 0;

	case WM_NCLBUTTONDOWN:
	case WM_NCRBUTTONDOWN:
		Focus();
		break;
	}

	if (!OnMessage(uMsg, wParam, lParam))
		return 0;

	return DefWindowProc(wHwnd, uMsg, wParam, lParam);
}

int WndEntity::OnMessage(UINT uMsg, WPARAM wParam, LPARAM lParam)
{
	if (uMsg == WM_KEYDOWN)
		return QE_KeyDown(wParam, lParam);
	/*if (uMsg == WM_KEYUP)
		return QE_KeyUp(wParam);*/

	return 1;
}

int WndEntity::OnResized()
{
	ResizeControls();
	return 0;
}


/*
========================================================================

	WINDOW UPDATES

========================================================================
*/

// "In map" toggle for the class list: only classes the current map uses
static bool g_entInMap = LoadPct("EntInMap", 0) != 0;

static std::vector<Entity*> EntMapEnts()
{	// the map's entities except the world, in map order
	std::vector<Entity*> out;
	const Entity &list = g_map.entities;
	if (list.IsLinked())
		for (Entity *e = list.Next(); e != &list; e = e->Next())
			if (e->eclass && e != g_map.world)
				out.push_back(e);
	return out;
}
static std::vector<Entity*> g_entMapSeen;
static std::map<std::string, Entity*> g_entRowEnt;	// "In Map" rows: the entity each row stands for

static std::string EntRowLabel(const Entity *e, int k, int digits)
{	// what tells same-class rows apart: its number in the map and its name
	char num[16];
	sprintf(num, "#%0*d", digits, k);
	std::string tn = e->GetKeyValue("targetname");
	return tn.empty() ? std::string(num) : std::string(num) + "  " + tn;
}

// "In Map" mode double click: select that entity and zoom the views on it
static bool EntSelectRowIfInMap(HWND lb, int row)
{
	if (!g_entInMap)
		return false;
	if (row < 0)
		return true;
	auto it = g_entRowEnt.find(EntListText(lb, row));
	if (it == g_entRowEnt.end())
		return true;
	Entity *e = it->second;
	std::vector<Entity*> now = EntMapEnts();
	if (std::find(now.begin(), now.end(), e) == now.end())
		return true;
	Selection::DeselectAll();
	g_entGlow = nullptr;
	for (Brush *b = e->brushes.ENext(); b != &e->brushes; b = b->ENext())
		Selection::SelectBrush(b);
	Selection::HandleChange();	// the bounds the views centre on
	PostMessage(g_hwndMain, WM_COMMAND, ID_VIEW_CENTERONSELECTION, 0);
	return true;
}

/*
===============
WndEntity::FillClassList
===============
*/
void WndEntity::FillClassList()
{
	// the definitions may have just been reloaded (project or mod switch): classes the preview
	// and the drag still point at are gone, so let go of any that no longer exist
	{
		auto alive = [](const EntClass *ec) {
			for (auto it = EntClass::cbegin(); it != EntClass::cend(); it++)
				if (*it == ec)
					return true;
			return false;
		};
		if (g_ep.ec && !alive(g_ep.ec))
			EntPreview_Set(nullptr);
		if (g_entDrag.ec && !alive(g_entDrag.ec))
			g_entDrag.ec = nullptr, g_entDrag.shape = nullptr, g_entDrag.armed = g_entDrag.active = false, g_entDrag.ghostView = -1;
		else if (g_entDrag.shape && !alive(g_entDrag.shape))
			g_entDrag.shape = nullptr;
	}
	int			iIndex;
	std::map<const EntClass*, std::vector<Entity*>> inMap;
	g_entRowEnt.clear();
	if (g_entInMap)
	{
		g_entMapSeen = EntMapEnts();
		for (Entity *e : g_entMapSeen)
			inMap[e->eclass].push_back(e);
	}

	// only classes whose name contains the filter text (any case)
	char filter[64] = "";
	if (w_hwndFilter)
		GetWindowTextA(w_hwndFilter, filter, sizeof(filter));
	for (char *c = filter; *c; c++)
		*c = (char)tolower((unsigned char)*c);
	// first run: start on the monsters with one previewed, so the panel isn't empty
	static bool firstRun = LoadPct("EntFirstRun", 0) == 0;
	if (firstRun && w_hwndCategory && !filter[0])
		SendMessage(w_hwndCategory, CB_SETCURSEL, 7, 0);	// "monster"
	int cat = w_hwndCategory ? (int)SendMessage(w_hwndCategory, CB_GETCURSEL, 0, 0) : 0;

	SendMessage(w_hwndCtrls[ENT_CLASSLIST], WM_SETREDRAW, FALSE, 0);
	SendMessage(w_hwndCtrls[ENT_CLASSLIST], LB_RESETCONTENT, 0, 0);

	for (auto ecIt = EntClass::cbegin(); ecIt != EntClass::cend(); ecIt++)
	{
		if (!InEntCategory(std::string((*ecIt)->name), cat))
			continue;
		if (g_entInMap && !inMap.count(*ecIt))
			continue;
		if (filter[0])
		{
			std::string name((*ecIt)->name);
			for (char &c : name)
				c = (char)tolower((unsigned char)c);
			if (name.find(filter) == std::string::npos)
				continue;
		}
		if (g_entInMap)
		{	// one row per entity of the class in the map
			const std::vector<Entity*> &v = inMap[*ecIt];
			const int digits = v.size() >= 100 ? 3 : v.size() >= 10 ? 2 : 1;
			for (size_t k = 0; k < v.size(); k++)
			{
				std::string row = (*ecIt)->name + "\t" + EntRowLabel(v[k], (int)k + 1, digits);
				g_entRowEnt[row] = v[k];
				iIndex = SendMessage(w_hwndCtrls[ENT_CLASSLIST], LB_ADDSTRING, 0, (LPARAM)row.c_str());
				SendMessage(w_hwndCtrls[ENT_CLASSLIST], LB_SETITEMDATA, iIndex, (LPARAM)(*ecIt));
			}
			continue;
		}
		iIndex = SendMessage(w_hwndCtrls[ENT_CLASSLIST], LB_ADDSTRING, 0, (LPARAM)(*ecIt)->name.data());
		SendMessage(w_hwndCtrls[ENT_CLASSLIST], LB_SETITEMDATA, iIndex, (LPARAM)(*ecIt));
	}
	SendMessage(w_hwndCtrls[ENT_CLASSLIST], WM_SETREDRAW, TRUE, 0);
	InvalidateRect(w_hwndCtrls[ENT_CLASSLIST], NULL, TRUE);
	if (firstRun && !filter[0] && cat == 7)
	{
		const int row = (int)SendMessage(w_hwndCtrls[ENT_CLASSLIST], LB_FINDSTRINGEXACT, (WPARAM)-1, (LPARAM)"monster_ogre");
		if (row != LB_ERR)
		{
			SendMessage(w_hwndCtrls[ENT_CLASSLIST], LB_SETCURSEL, row, 0);
			EntPreview_Set((const EntClass*)SendMessage(w_hwndCtrls[ENT_CLASSLIST], LB_GETITEMDATA, row, 0));
			firstRun = false;
			SavePct("EntFirstRun", 1);
		}
	}
	EntPanel_Redraw();
}

void WndEntity::GetMapState(std::map<std::string, std::string> &kv)
{
	kv["ent.inmap"] = g_entInMap ? "1" : "0";
	kv["ent.paused"] = g_animPaused ? "1" : "0";
	kv["ent.cat"] = std::to_string(w_hwndCategory ? (int)SendMessage(w_hwndCategory, CB_GETCURSEL, 0, 0) : 0);
	kv["ent.class"] = g_ep.ec ? g_ep.ec->name : std::string();
	kv["ent.anim"] = std::to_string(g_ep.animIndex);
	kv["ent.listpct"] = std::to_string(listPct);
	kv["ent.descpct"] = std::to_string(commentPct);
	kv["ent.classpct"] = std::to_string(classPct);
}

void WndEntity::SetMapState(const std::map<std::string, std::string> &kv)
{
	auto num = [&](const char *k, int fallback) {
		auto it = kv.find(k);
		return it == kv.end() || it->second.empty() ? fallback : atoi(it->second.c_str());
	};
	listPct = max(500, min(num("ent.listpct", listPct), 8000));
	commentPct = num("ent.descpct", commentPct);
	if (commentPct > 0)
		commentPct = max(500, min(commentPct, 9000 - listPct));
	classPct = max(1000, min(num("ent.classpct", classPct), 9000));
	g_entInMap = num("ent.inmap", LoadPct("EntInMap", 0)) != 0;
	AnimSetPaused(num("ent.paused", 0) != 0);
	int cat = num("ent.cat", -1);
	if (w_hwndCategory && cat >= 0 && cat < (int)SendMessage(w_hwndCategory, CB_GETCOUNT, 0, 0))
		SendMessage(w_hwndCategory, CB_SETCURSEL, cat, 0);
	FillClassList();
	auto cls = kv.find("ent.class");
	if (!Selection::HasBrushes() && cls != kv.end() && !cls->second.empty())
	{	// nothing selected: the class previewed last time, with its animation
		int row = (int)SendMessage(w_hwndCtrls[ENT_CLASSLIST], LB_FINDSTRINGEXACT, (WPARAM)-1, (LPARAM)cls->second.c_str());
		if (row != LB_ERR)
		{
			SendMessage(w_hwndCtrls[ENT_CLASSLIST], LB_SETCURSEL, row, 0);
			EntPreview_Set((const EntClass*)SendMessage(w_hwndCtrls[ENT_CLASSLIST], LB_GETITEMDATA, row, 0));
			int anim = num("ent.anim", -1);
			if (g_ep.anim && anim >= 0 && anim < (int)g_ep.anim->anims.size())
			{
				g_ep.animIndex = anim;
				g_ep.animStart = PanelTick();
				if (g_ep.combo)
					SendMessage(g_ep.combo, CB_SETCURSEL, anim, 0);
			}
		}
	}
	else
		SelectCurrentClass();
	ResizeControls();
}

// after refilling, highlight the selected entity's class again if it's still listed
void WndEntity::SelectCurrentClass()
{
	if (!Selection::HasBrushes())
		return;
	EntClass *pec = g_brSelectedBrushes.Next()->owner->eclass;
	int nIndex = (int)SendMessage(w_hwndCtrls[ENT_CLASSLIST], LB_FINDSTRINGEXACT, (WPARAM)-1, (LPARAM)pec->name.data());
	if (g_entInMap)
	{	// the row of the selected entity itself
		nIndex = LB_ERR;
		const Entity *cur = g_brSelectedBrushes.Next()->owner;
		const int n = (int)SendMessage(w_hwndCtrls[ENT_CLASSLIST], LB_GETCOUNT, 0, 0);
		for (int i = 0; i < n && nIndex == LB_ERR; i++)
		{
			auto it = g_entRowEnt.find(EntListText(w_hwndCtrls[ENT_CLASSLIST], i));
			if (it != g_entRowEnt.end() && it->second == cur)
				nIndex = i;
		}
	}
	if (nIndex != LB_ERR)
		SendMessage(w_hwndCtrls[ENT_CLASSLIST], LB_SETCURSEL, nIndex, 0);
	EntPreview_Set(pec, EntPreview_SelectedFlags(pec));
}

/*
===============
WndEntity::CreateControls
===============
*/
void WndEntity::CreateControls()
{
	w_hwndEntDialog = nullptr;
	w_hwndEntDialog = CreateDialog(g_qeglobals.d_hInstance, MAKEINTRESOURCE(IDD_ENTITY), wHwnd, (DLGPROC)WndEntityProc);
	if (!w_hwndEntDialog)
		Error("CreateDialog failed building entity editor");

	GetClientRect(wHwnd, &clientRect);
	MoveRect(w_hwndEntDialog, clientRect);
	ShowWindow(w_hwndEntDialog, SW_SHOWNORMAL);
	UpdateWindow(w_hwndEntDialog);

	const int entDialogIDs[ENT_LAST] =
	{
		IDC_E_LIST,
		IDC_E_COMMENT,
		IDC_E_FLAG1, IDC_E_FLAG2, IDC_E_FLAG3, IDC_E_FLAG4, IDC_E_FLAG5, IDC_E_FLAG6, IDC_E_FLAG7, IDC_E_FLAG8,
		IDC_E_FLAG9, IDC_E_FLAG10, IDC_E_FLAG11, IDC_E_FLAG12, IDC_E_FLAG13, IDC_E_FLAG14, IDC_E_FLAG15, IDC_E_FLAG16,
		IDC_E_0, IDC_E_45, IDC_E_90, IDC_E_135, IDC_E_180, IDC_E_225, IDC_E_270, IDC_E_315, IDC_E_UP, IDC_E_DOWN,
		IDC_E_PROPS, IDC_E_ADDPROP, IDC_E_DELPROP,
		IDC_E_CREATE,
		IDC_STATIC_KEY, IDC_E_KEY_FIELD, IDC_STATIC_VALUE, IDC_E_VALUE_FIELD,
		IDC_E_COLOR
	};

	for (int i = 0; i < ENT_LAST; i++)
	{
		w_hwndCtrls[i] = GetDlgItem(w_hwndEntDialog, entDialogIDs[i]);
		if (w_hwndCtrls[i])
		{
			SendMessage(w_hwndCtrls[i], WM_SETFONT, (WPARAM)Theme::UIFont(), (LPARAM)TRUE);
		}
	}

	DefaultFieldProc = (WNDPROC)GetWindowLongPtr(w_hwndCtrls[ENT_KEYFIELD], GWLP_WNDPROC);
	SetWindowLongPtr(w_hwndCtrls[ENT_KEYFIELD], GWLP_WNDPROC, (LONG_PTR)&WndFieldProc);
	SetWindowLongPtr(w_hwndCtrls[ENT_VALUEFIELD], GWLP_WNDPROC, (LONG_PTR)&WndFieldProc);

	DefaultEntityListProc = (WNDPROC)GetWindowLongPtr(w_hwndCtrls[ENT_CLASSLIST], GWLP_WNDPROC);
	SetWindowLongPtr(w_hwndCtrls[ENT_CLASSLIST], GWLP_WNDPROC, (LONG_PTR)&WndEntityListProc);

	// themed with the rest of the dialog by Theme::DarkDialog
	w_hwndFilter = CreateWindowA("EDIT", "", WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
		0, 0, 10, 10, w_hwndEntDialog, (HMENU)IDC_E_FILTER, g_qeglobals.d_hInstance, NULL);
	SendMessage(w_hwndFilter, WM_SETFONT, (WPARAM)Theme::UIFont(), (LPARAM)TRUE);
	Theme::SearchBox(w_hwndFilter, L"Filter entities...");
	SetWindowPos(w_hwndFilter, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);	// first in tab order
	DefaultFilterProc = (WNDPROC)GetWindowLongPtr(w_hwndFilter, GWLP_WNDPROC);
	SetWindowLongPtr(w_hwndFilter, GWLP_WNDPROC, (LONG_PTR)&WndFilterProc);

	w_hwndCategory = CreateWindowA("COMBOBOX", "", WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST,
		0, 0, 10, 300, w_hwndEntDialog, (HMENU)IDC_E_CATEGORY, g_qeglobals.d_hInstance, NULL);
	SendMessage(w_hwndCategory, WM_SETFONT, (WPARAM)Theme::UIFont(), (LPARAM)TRUE);
	for (int i = 0; i < numEntCategories; i++)
		SendMessageA(w_hwndCategory, CB_ADDSTRING, 0, (LPARAM)entCategories[i]);
	SendMessage(w_hwndCategory, CB_SETCURSEL, 0, 0);
	SetWindowPos(w_hwndCategory, w_hwndFilter, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);	// next in tab order

	SendMessage(w_hwndCtrls[ENT_PROPS], LB_SETITEMHEIGHT, 0, 22);
	DefaultPropsProc = (WNDPROC)GetWindowLongPtr(w_hwndCtrls[ENT_PROPS], GWLP_WNDPROC);
	SetWindowLongPtr(w_hwndCtrls[ENT_PROPS], GWLP_WNDPROC, (LONG_PTR)&WndPropsProc);
	w_hwndDefaults = CreateWindowA("BUTTON", "Show default properties", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
		0, 0, 10, 10, w_hwndEntDialog, (HMENU)IDC_E_DEFAULTS, g_qeglobals.d_hInstance, NULL);
	SendMessage(w_hwndDefaults, WM_SETFONT, (WPARAM)Theme::UIFont(), (LPARAM)TRUE);
	SendMessage(w_hwndDefaults, BM_SETCHECK, ShowDefaultKeys() ? BST_CHECKED : BST_UNCHECKED, 0);
	// the choices button at the end of the value box, for keys a definition lists choices for
	g_choiceBtn = CreateWindowA("BUTTON", "v", WS_CHILD | BS_OWNERDRAW | WS_TABSTOP,
		0, 0, 10, 10, w_hwndEntDialog, (HMENU)IDC_E_CHOICES, g_qeglobals.d_hInstance, NULL);
	SetPropA(g_choiceBtn, "EqdDropArrow", (HANDLE)1);
	Theme::KeyHasChoices = [](const char *key) -> bool {
		const EntClass *pec = KeyClass();
		const EntClass::KeyDef *kd = pec ? pec->FindKey(key) : nullptr;
		return (kd && !kd->choices.empty()) || (pec && TargetKey_Kind(key)) || (pec && !_stricmp(key, "angle"));
	};
	ResizeControls();
	FillClassList();
	return;
}

/*
==============
WndEntity::UpdateListSel
==============
*/
void WndEntity::UpdateListSel()
{
	int			iIndex;
	EntClass   *pec;
	iIndex = SendMessage(w_hwndCtrls[ENT_CLASSLIST], LB_GETCURSEL, 0, 0);
	pec = (EntClass *)SendMessage(w_hwndCtrls[ENT_CLASSLIST], LB_GETITEMDATA, iIndex, 0);

	if (iIndex != LB_ERR)
		SendMessage(w_hwndCtrls[ENT_CLASSLIST], LB_SETCURSEL, iIndex, 0);

	if (pec)
		SendMessage(w_hwndCtrls[ENT_COMMENT], WM_SETTEXT, 0, (LPARAM)pec->comments.data());
	EntPreview_Set(pec, EntPreview_SelectedFlags(pec));
	if (g_choiceBtn)
		EntChoice_Show(false);
}

/*
==============
WndEntity::UpdateUI

Update the listbox, checkboxes and k/v pairs to reflect the new selection
==============
*/
void WndEntity::UpdateUI()
{
	int i;

	// WM_SETREDRAW TRUE would show a closed window, so only use it on an open one
	bool open = !EntPanel_On() && IsWindowVisible(g_hwndEntity) != 0;
	if (open)
		SendMessage(g_hwndEntity, WM_SETREDRAW, 0, 0);
	ev->Refresh();
	if (g_entInMap && EntMapEnts() != g_entMapSeen)
		FillClassList();	// entities were added or deleted

	if (!Selection::HasBrushes())
	{
		SendMessage(w_hwndCtrls[ENT_COMMENT], WM_SETTEXT, 0, (LPARAM)"");
		SendMessage(w_hwndCtrls[ENT_CLASSLIST], LB_SETCURSEL, -1, 0);
		if (g_choiceBtn)
			EntChoice_Show(false);
		for (i = 0; i < EntClass::MAX_FLAGS; i++)
		{
			HWND hwnd = w_hwndCtrls[ENT_CHECK1 + i];
			// disable check box
			SendMessage(hwnd, WM_SETTEXT, 0, (LPARAM)" ");
			EnableWindow(hwnd, FALSE);
		}
	}
	else
	{
		EntClass *pec = g_brSelectedBrushes.Next()->owner->eclass;
		int nIndex = (int)SendMessage(w_hwndCtrls[ENT_CLASSLIST], LB_FINDSTRINGEXACT, (WPARAM)-1, (LPARAM)pec->name.data());
		if (nIndex != LB_ERR)
			SendMessage(w_hwndCtrls[ENT_CLASSLIST], LB_SETCURSEL, nIndex, 0);

		// Set up the description
		SendMessage(w_hwndCtrls[ENT_COMMENT], WM_SETTEXT, 0, (LPARAM)pec->comments.data());
		UpdateKeyHelp();
		// the 3D preview shows the selected entity's model or item too, even when the
		// class list's filter hides its row, in the variant its spawnflags pick
		EntPreview_Set(pec, EntPreview_SelectedFlags(pec));

		// if a spawnflag has no name it doesn't exist
		for (i = 0; i < EntClass::MAX_FLAGS; i++)
		{
			HWND hwnd = w_hwndCtrls[ENT_CHECK1 + i];
			const std::string_view name = ev->GetFlagName(i);
			if (!name.empty())
			{
				EnableWindow(hwnd, TRUE);
				SendMessage(hwnd, WM_SETTEXT, 0, (LPARAM)name.data());
			}
			else
			{
				// disable check box
				SendMessage(hwnd, WM_SETTEXT, 0, (LPARAM)" ");
				EnableWindow(hwnd, FALSE);
			}
		}
	}
	FlagsFromEnt();
	RefreshKeyValues();
	ResizeControls();
	EntPanel_Redraw();

	if (open)
	{
		SendMessage(g_hwndEntity, WM_SETREDRAW, 1, 0);
		RedrawWindow(g_hwndEntity, NULL, NULL, RDW_ERASE | RDW_INVALIDATE | RDW_FRAME | RDW_ERASENOW | RDW_UPDATENOW | RDW_ALLCHILDREN);
	}
}

void WndEntity::ForceUpdate()
{
	UpdateUI();
}


/*
==============
WndEntity::TryFieldCNP

message passing is still a mess...
==============
*/
bool WndEntity::TryFieldCNP(int tryMsg)
{
	HWND focus = GetFocus();
	if (focus == w_hwndCtrls[ENT_KEYFIELD])
	{
		SendMessage(w_hwndCtrls[ENT_KEYFIELD], tryMsg, 0, 0);
		return true;
	}
	if (focus == w_hwndCtrls[ENT_VALUEFIELD])
	{
		SendMessage(w_hwndCtrls[ENT_VALUEFIELD], tryMsg, 0, 0);
		return true;
	}
	return false;
}

bool WndEntity::TryCut() { return TryFieldCNP(WM_CUT); }
bool WndEntity::TryCopy() { return TryFieldCNP(WM_COPY); }
bool WndEntity::TryPaste() { return TryFieldCNP(WM_PASTE); }

/*
========================================================================

	IMGUI PANEL

everything in the entity window but the 3D preview and the Wad Files is
drawn by ImGui in one GL window, so moving the panes can't leave old
pixels behind. the Win32 controls stay, hidden, and keep the values: the
panel shows what they hold and sends them the same messages a click or a
keystroke would, so the editing code above and below is unchanged
========================================================================
*/

class EntPanel : public ImGuiHost
{
public:
	EntPanel() { name = "EntPanel"; vbits = 0; minWidth = minHeight = 1; }
	void Initialize(HWND dlg)
	{
		Create();
		SetWindowLong(wHwnd, GWL_EXSTYLE, 0);
		SetWindowLong(wHwnd, GWL_STYLE, WS_CHILD | WS_CLIPSIBLINGS | WS_CLIPCHILDREN | WS_TABSTOP);
		SetParent(wHwnd, dlg);
		// under the preview and the Wad Files, which stay windows of their own
		SetWindowPos(wHwnd, HWND_BOTTOM, 0, 0, 10, 10, SWP_NOACTIVATE | SWP_FRAMECHANGED | SWP_SHOWWINDOW);
	}

	// work for after the frame: it can refill the lists, move windows or open menus,
	// none of which may happen while ImGui is drawing
	void Later(std::function<void()> f)
	{
		todo.push_back(std::move(f));
		PostMessage(wHwnd, WM_APP + 7, 0, 0);
	}

protected:
	std::vector<std::function<void()>> todo;
	char	filterBuf[64] = "";
	std::vector<char> descBuf;
	bool	filterActive = false, descActive = false;
	RECT	valueRect = {};		// the selected row's value cell, client pixels: the wheel over it steps the number (WindowProcedure)
	bool	releaseValue = false;	// a wheel step while typing in it: let go so it shows the new number
	int		wheelCarry = 0;		// fine-grained wheels send less than a notch at a time
	int		focusField = 0;		// 1 new key, 2 selected row's value, 3 filter: takes the keyboard on the next frame

	// editing in the key list itself: the value cell of one row, or a new row at the end
	std::string	editKey;			// the row whose value is typed in, empty when none
	std::string	editOrig;			// ...and its value before
	char	editBuf[1024] = "";
	bool	editFocus = false, editDirty = false;
	const Entity *editEnt = nullptr;	// what was selected when it started: another selection drops the edit
	int		newKey = 0;				// the new row: 0 none, 1 typing the key, 2 typing the value
	char	newKeyBuf[256] = "", newValBuf[1024] = "";
	bool	newFocus = false, newScroll = false;
	bool	editWasActive = false, newWasActive = false, newClickLast = false;	// typing last frame (Esc may end it before we look)
	ImGuiID	editId = 0;
	bool	noFocusEdit = false;	// a dropdown's pick: the value box taking focus is not a request to type
	void	StartEdit(const std::string &key);
	void	StartNewKey();
	void	EndEdit(bool commit);
	bool	selectAll = false;	// ...with its text selected
	int		focusList = 0;		// 1 class list, 2 key list: the arrow keys move its selection
	int		scrollTo = 0;		// the list whose selection should be scrolled into view

	void Draw() override;
	int WindowProcedure(UINT uMsg, WPARAM wParam, LPARAM lParam) override
	{
		if (uMsg == WM_GETDLGCODE)
			return DLGC_WANTALLKEYS | DLGC_WANTCHARS | DLGC_WANTARROWS | DLGC_WANTTAB;	// the dialog keeps none of our keys
		if (uMsg == WM_MOUSEWHEEL)
		{	// over the value box: step it here, not through ImGui's hover state (which missed notches)
			POINT p;
			GetCursorPos(&p);
			ScreenToClient(wHwnd, &p);
			if (PtInRect(&valueRect, p))
			{
				wheelCarry += GET_WHEEL_DELTA_WPARAM(wParam);
				const int n = wheelCarry / WHEEL_DELTA;
				wheelCarry -= n * WHEEL_DELTA;
				bool stepped = false;
				for (int i = 0; i < abs(n); i++)
					stepped |= g_wndEntity->WheelValue(n > 0);
				if (stepped && !editKey.empty())
					releaseValue = true;
				Redraw();
				return 0;
			}
			wheelCarry = 0;
		}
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

	void DrawFilter(const entBox_t &b);
	void DrawMapToggle(const entBox_t &b);
	void DrawPauseButton(const entBox_t &b);
	void DrawDropBox(const char *id, HWND combo, const entBox_t &b);
	void DrawClassList(const entBox_t &b);
	void DrawSplitter(int bar, const entBox_t &b);
	void DrawDescription(const entBox_t &b);
	void DrawKeyList(const entBox_t &b);
	void DrawKeyButtons(const entBox_t &b);
	void DrawAngleArrows(bool &picked);
	void DrawAnglePopup();
	bool	openAngle = false;		// the angle row's arrow was clicked: the arrows pop up under it
	ImVec2	anglePos;
	void DrawCheck(HWND check, int id, const entBox_t &b);
	void DrawButton(HWND button, const entBox_t &b, bool wrap = false);
	void ListKeys();
};

static bool EntPanel_On()
{
	return s_entPanel && s_entPanel->wHwnd;
}

static void EntPanel_Redraw()
{
	if (EntPanel_On())
		s_entPanel->Redraw();
}

// the panel fills the dialog; the preview and the Wad Files sit over it
static void EntPanel_Place(const RECT &client, const entLayout_t &L)
{
	auto move = [](HWND wnd, int x, int y, int w, int h) {
		RECT r;
		GetWindowRect(wnd, &r);
		MapWindowPoints(NULL, GetParent(wnd), (POINT*)&r, 2);
		if (r.left != x || r.top != y || r.right - r.left != w || r.bottom - r.top != h)
			SetWindowPos(wnd, NULL, x, y, max(0, w), max(0, h), SWP_NOZORDER | SWP_NOACTIVATE);
	};
	move(s_entPanel->wHwnd, 0, 0, (int)client.right, (int)client.bottom);
	if (g_ep.wnd)
		move(g_ep.wnd, L.preview.x, L.preview.y, L.preview.w, L.preview.h);
	if (g_choiceBtn)	// stays hidden; the choices menu opens under where it would be
		move(g_choiceBtn, L.choice.x, L.choice.y, L.choice.w, L.choice.h);
	if (HWND wads = g_wndEntity->w_hwndWads)
	{
		if (L.wadsShown)
			move(wads, L.wads.x, L.wads.y, L.wads.w, L.wads.h);
		if (!(GetWindowLong(wads, GWL_STYLE) & WS_VISIBLE) != !L.wadsShown)
			ShowWindow(wads, L.wadsShown ? SW_SHOWNA : SW_HIDE);
	}
	s_entPanel->Redraw();
}

// over the whole dialog; every other control hides behind it and keeps the values
static void EntPanel_Create(HWND dlg, HWND wads)
{
	s_entPanel = new EntPanel();
	s_entPanel->Initialize(dlg);
	if (!s_entPanel->wHwnd)
	{
		delete s_entPanel;
		s_entPanel = nullptr;
		return;
	}
	for (HWND c = GetWindow(dlg, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT))
		if (c != s_entPanel->wHwnd && c != g_ep.wnd && c != wads)
			ShowWindow(c, SW_HIDE);
	g_choiceShown = false;
}

static ImU32 EntCol(COLORREF c, int a = 255)
{
	return IM_COL32(GetRValue(c), GetGValue(c), GetBValue(c), a);
}

static float EntPadY(float h)
{
	return max(0.0f, floorf((h - ImGui::GetFontSize()) * 0.5f));
}

static ImVec2 EntAt(const entBox_t &b, float dx = 0, float dy = 0)
{
	return ImVec2(b.x + dx, b.y + dy);
}

static ImVec2 EntEnd(const entBox_t &b)
{
	return ImVec2((float)(b.x + b.w), (float)(b.y + b.h));
}

// a hidden control's text
static std::string EntText(HWND wnd)
{
	int n = wnd ? GetWindowTextLengthA(wnd) : 0;
	std::string s(n, 0);
	if (n > 0)
		GetWindowTextA(wnd, &s[0], n + 1);
	return s;
}

static std::string EntListText(HWND list, int i)
{
	LRESULT n = SendMessageA(list, LB_GETTEXTLEN, i, 0);
	if (n == LB_ERR || n <= 0)
		return std::string();
	std::string s((size_t)n, 0);
	std::vector<char> tmp((size_t)n + 1);
	SendMessageA(list, LB_GETTEXT, i, (LPARAM)tmp.data());
	s.assign(tmp.data());
	return s;
}

// a list's new selection, told to the dialog the way a click on the listbox would
static void EntList_Select(HWND list, int row)
{
	SendMessage(list, LB_SETCURSEL, row, 0);
	SendMessage(g_wndEntity->w_hwndEntDialog, WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(list), LBN_SELCHANGE), (LPARAM)list);
	if (g_entInMap && GetDlgCtrlID(list) == IDC_E_LIST)
	{	// "In Map": the row's entity glows in the views
		auto it = g_entRowEnt.find(EntListText(list, row));
		g_entGlow = it == g_entRowEnt.end() ? nullptr : it->second;
		WndMain_UpdateWindows(W_XY | W_CAMERA);
	}
}

// the dropdown's entries as a menu under its box; the GL preview would hide an ImGui list
static void EntDrop_Popup(HWND owner, HWND combo, POINT below)
{
	int n = (int)SendMessage(combo, CB_GETCOUNT, 0, 0), cur = (int)SendMessage(combo, CB_GETCURSEL, 0, 0);
	if (n <= 0)
		return;
	HMENU menu = CreatePopupMenu();
	for (int i = 0; i < n; i++)
	{
		char text[256] = "";
		if (SendMessageA(combo, CB_GETLBTEXTLEN, i, 0) < (LRESULT)sizeof(text))
			SendMessageA(combo, CB_GETLBTEXT, i, (LPARAM)text);
		UINT gray = 0;
		if (g_entInMap && GetDlgCtrlID(combo) == IDC_E_CATEGORY && i != cur)
		{	// "Filter Used": categories with nothing in the map are greyed
			bool any = false;
			for (const Entity *e : g_entMapSeen)
				if (InEntCategory(std::string(e->eclass->name), i))
				{
					any = true;
					break;
				}
			gray = any ? 0 : MF_GRAYED;
		}
		AppendMenuA(menu, MF_STRING | gray | (i == cur ? MF_CHECKED : 0), 1 + i, text);
	}
	int pick = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN, below.x, below.y, 0, owner, NULL);
	DestroyMenu(menu);
	if (pick > 0 && pick - 1 != cur)
	{
		SendMessage(combo, CB_SETCURSEL, pick - 1, 0);
		SendMessage(g_wndEntity->w_hwndEntDialog, WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(combo), CBN_SELCHANGE), (LPARAM)combo);
	}
}

// the 7 dot grip of every draggable gap
static void EntGrip(ImDrawList *dl, float x, float y, bool vertical, ImU32 col)
{
	const int dots = 7, step = 4;
	int start = -(dots * step - 2) / 2;
	for (int i = 0; i < dots; i++)
	{
		float o = (float)(start + i * step);
		ImVec2 a = vertical ? ImVec2(x - 1, y + o) : ImVec2(x + o, y - 1);
		dl->AddRectFilled(a, ImVec2(a.x + 2, a.y + 2), col);
	}
}

// a small down chevron centred on x, y
static void EntChevron(ImDrawList *dl, float x, float y, ImU32 col, float half, float weight)
{
	ImVec2 p[3] = { ImVec2(x - half, y - half / 2), ImVec2(x, y + half / 2 + 1), ImVec2(x + half + 1, y - half / 2 - 1) };
	dl->AddPolyline(p, 3, col, 0, weight);
}

// search box: the magnifier in the left margin
// a small padlock centred on (cx, cy): shut, or open with the shackle lifted
static void EntLock(ImDrawList *dl, float cx, float cy, bool shut, ImU32 col)
{
	cx = floorf(cx) + 0.5f;
	cy = floorf(cy);
	const float l = cx - 4.5f, r = cx + 4.5f, t = cy - 1, btm = cy + 5;
	dl->AddRectFilled(ImVec2(l, t), ImVec2(r, btm), col, 1);
	const float top = shut ? t - 3 : t - 6;	// where the shackle's posts end
	dl->PathArcTo(ImVec2(cx, top), 2.5f, IM_PI, 2 * IM_PI, 8);
	dl->PathStroke(col, 1.2f);
	dl->AddLine(ImVec2(cx + 2.5f, top), ImVec2(cx + 2.5f, t), col, 1.2f);
	dl->AddLine(ImVec2(cx - 2.5f, top), ImVec2(cx - 2.5f, shut ? t : top + 2), col, 1.2f);
}

void EntPanel::DrawFilter(const entBox_t &b)
{
	WndEntity *we = g_wndEntity;
	ImGuiID id = ImGui::GetID("##filter");
	const bool wasActive = ImGui::GetActiveID() == id;
	if (!wasActive)
		strncpy(filterBuf, EntText(we->w_hwndFilter).c_str(), sizeof(filterBuf) - 1);
	if (focusField == 3 && GetFocus() == wHwnd)
	{
		ImGui::SetKeyboardFocusHere();
		focusField = 0;
	}
	const bool wasEmpty = !filterBuf[0];
	const bool esc = ImGui::IsKeyPressed(ImGuiKey_Escape, false);
	const bool down = ImGui::IsKeyPressed(ImGuiKey_DownArrow) || ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false);
	ImGui::SetCursorPos(EntAt(b));
	ImGui::SetNextItemWidth((float)b.w);
	ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(24, EntPadY((float)b.h)));
	if (ImGui::InputTextWithHint("##filter", "Filter entities...", filterBuf, sizeof(filterBuf), ImGuiInputTextFlags_EscapeClearsAll))
	{
		std::string s = filterBuf;
		Later([we, s]() { SetWindowTextA(we->w_hwndFilter, s.c_str()); });	// refills the class list
	}
	ImGui::PopStyleVar();
	if (ImGui::IsItemActivated())
		Later([we]() { we->BringToTop(); });
	if (wasActive && esc && wasEmpty)
		Later([]() { g_wndCamera->Focus(); });	// Esc on an empty filter leaves it
	if (wasActive && down)
	{	// Down or Enter goes on to the class list
		if (ImGui::GetActiveID() == id)
			ImGui::ClearActiveID();
		focusList = 1;
		Later([we]() {
			HWND list = we->w_hwndCtrls[WndEntity::ENT_CLASSLIST];
			if (SendMessage(list, LB_GETCOUNT, 0, 0) > 0 && SendMessage(list, LB_GETCURSEL, 0, 0) == LB_ERR)
				EntList_Select(list, 0);
		});
	}
	ImDrawList *dl = ImGui::GetWindowDrawList();
	const ImU32 ink = IM_COL32(150, 152, 155, 255);
	ImVec2 o = EntAt(b, 4, floorf((b.h - 16) * 0.5f));
	dl->AddCircle(ImVec2(o.x + 6.5f, o.y + 6.5f), 4.4f, ink, 0, 1.6f);
	dl->AddLine(ImVec2(o.x + 9.8f, o.y + 9.8f), ImVec2(o.x + 13.4f, o.y + 13.4f), ink, 2.4f);
}

// small toggle: limit the class list to the classes in the current map
void EntPanel::DrawMapToggle(const entBox_t &b)
{
	if (b.w <= 0 || b.h <= 0)
		return;
	WndEntity *we = g_wndEntity;
	const float fh = ImGui::GetFrameHeight();
	ImGui::SetCursorPos(EntAt(b, 0, floorf((b.h - fh) * 0.5f)));
	bool on = g_entInMap;
	ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(3, 3));
	const bool hit = ImGui::Checkbox("Filter Used##inmap", &on);
	ImGui::PopStyleVar();
	if (ImGui::IsItemHovered())
		ImGui::SetTooltip("Filter entities currently in map\nOne row per entity; click glows it, double click selects it");
	if (hit)
		Later([we, on]() {
			g_entInMap = on;
			g_entGlow = nullptr;
			SavePct("EntInMap", g_entInMap ? 1 : 0);
			we->FillClassList();
			we->SelectCurrentClass();
		});
}

// pause / play for the animations (3D view and the previews), next to the animation dropdown
void EntPanel::DrawPauseButton(const entBox_t &b)
{
	if (b.w <= 0 || b.h <= 0)
		return;
	ImGui::SetCursorPos(EntAt(b));
	const bool hit = ImGui::InvisibleButton("##animpause", ImVec2((float)b.w, (float)b.h));
	const bool hov = ImGui::IsItemHovered();
	ImDrawList *dl = ImGui::GetWindowDrawList();
	const float r = ImGui::GetStyle().FrameRounding;
	dl->AddRectFilled(EntAt(b), EntEnd(b), ImGui::GetColorU32(hov ? ImGuiCol_FrameBgHovered : ImGuiCol_FrameBg), r);
	dl->AddRect(EntAt(b), EntEnd(b), ImGui::GetColorU32(ImGuiCol_Border), r);
	const float cx = b.x + b.w * 0.5f, cy = b.y + b.h * 0.5f;
	if (g_animPaused)
	{	// paused: the play triangle, same colour as the bars
		const ImU32 col = ImGui::GetColorU32(ImGuiCol_Text);
		dl->AddTriangleFilled(ImVec2(cx - 4, cy - 6), ImVec2(cx - 4, cy + 6), ImVec2(cx + 6, cy), col);
	}
	else
	{	// running: the pause bars
		const ImU32 col = ImGui::GetColorU32(ImGuiCol_Text);
		dl->AddRectFilled(ImVec2(cx - 5, cy - 6), ImVec2(cx - 1.5f, cy + 6), col);
		dl->AddRectFilled(ImVec2(cx + 1.5f, cy - 6), ImVec2(cx + 5, cy + 6), col);
	}
	if (hov)
		ImGui::SetTooltip(g_animPaused ? "Play previews" : "Pause previews");
	if (hit)
		Later([]() {
			AnimSetPaused(!g_animPaused);
			WndMain_UpdateWindows(W_CAMERA);
			EntPanel_Redraw();
		});
}

// a closed dropdown like the Win32 ones; the click opens its entries as a menu
void EntPanel::DrawDropBox(const char *id, HWND combo, const entBox_t &b)
{
	if (!combo || b.w <= 0 || b.h <= 0)
		return;
	const bool enabled = IsWindowEnabled(combo) != 0;
	ImGui::SetCursorPos(EntAt(b));
	bool hit = ImGui::InvisibleButton(id, ImVec2((float)b.w, (float)b.h));
	ImDrawList *dl = ImGui::GetWindowDrawList();
	ImU32 bg = ImGui::GetColorU32(enabled && ImGui::IsItemHovered() ? ImGuiCol_FrameBgHovered : ImGuiCol_FrameBg);
	dl->AddRectFilled(EntAt(b), EntEnd(b), bg, ImGui::GetStyle().FrameRounding);
	dl->AddRect(EntAt(b), EntEnd(b), ImGui::GetColorU32(ImGuiCol_Border), ImGui::GetStyle().FrameRounding);
	std::string text;
	int cur = (int)SendMessage(combo, CB_GETCURSEL, 0, 0);
	if (cur >= 0)
	{
		char t[256] = "";
		if (SendMessageA(combo, CB_GETLBTEXTLEN, cur, 0) < (LRESULT)sizeof(t))
			SendMessageA(combo, CB_GETLBTEXT, cur, (LPARAM)t);
		text = t;
	}
	ImU32 ink = ImGui::GetColorU32(enabled ? ImGuiCol_Text : ImGuiCol_TextDisabled);
	ImVec2 tmin = EntAt(b, 6, 0), tmax = ImVec2((float)(b.x + b.w - 22), (float)(b.y + b.h));
	ImGui::PushStyleColor(ImGuiCol_Text, ink);
	ImGui::RenderTextEllipsis(dl, ImVec2(tmin.x, b.y + floorf((b.h - ImGui::GetFontSize()) * 0.5f)), tmax, tmax.x, text.c_str(), nullptr, nullptr);
	ImGui::PopStyleColor();
	EntChevron(dl, (float)(b.x + b.w - 12), (float)(b.y + b.h / 2 - 1) + 1, ink, 4, 2);
	if (hit && enabled)
	{
		POINT below = { b.x, b.y + b.h };
		ClientToScreen(wHwnd, &below);
		HWND owner = g_wndEntity->w_hwndEntDialog;
		Later([owner, combo, below]() { EntDrop_Popup(owner, combo, below); });
	}
}

// the classes: click picks one (and can drag it out to a view), double click creates it
void EntPanel::DrawClassList(const entBox_t &b)
{
	WndEntity *we = g_wndEntity;
	HWND lb = we->w_hwndCtrls[WndEntity::ENT_CLASSLIST];
	const int n = (int)SendMessage(lb, LB_GETCOUNT, 0, 0), sel = (int)SendMessage(lb, LB_GETCURSEL, 0, 0);
	const float rh = ImGui::GetFontSize() + 4;
	ImGui::SetCursorPos(EntAt(b));
	ImGui::PushStyleColor(ImGuiCol_ChildBg, ImGui::GetStyleColorVec4(ImGuiCol_FrameBg));
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(1, 1));
	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
	if (ImGui::BeginChild("##classes", ImVec2((float)b.w, (float)b.h), ImGuiChildFlags_Borders))
	{
		if (scrollTo == 1 && sel >= 0)
		{
			float top = sel * rh, view = ImGui::GetWindowHeight() - 2;
			if (top < ImGui::GetScrollY())
				ImGui::SetScrollY(top);
			else if (top + rh > ImGui::GetScrollY() + view)
				ImGui::SetScrollY(top + rh - view);
			scrollTo = 0;
		}
		ImDrawList *dl = ImGui::GetWindowDrawList();
		const float w = ImGui::GetContentRegionAvail().x;
		ImGuiListClipper clip;
		clip.Begin(n, rh);
		while (clip.Step())
			for (int i = clip.DisplayStart; i < clip.DisplayEnd; i++)
			{
				ImGui::PushID(i);
				ImVec2 p = ImGui::GetCursorScreenPos();
				ImGui::InvisibleButton("##row", ImVec2(max(1.0f, w), rh));
				bool hov = ImGui::IsItemHovered();
				if (i == sel || hov)
					dl->AddRectFilled(p, ImVec2(p.x + w, p.y + rh), ImGui::GetColorU32(i == sel ? ImGuiCol_Header : ImGuiCol_HeaderHovered));
				if (i == sel)	// the accent bar, like the selected key row
					dl->AddRectFilled(p, ImVec2(p.x + 3, p.y + rh), EntCol(Theme::Accent));
				if (hov)	// a class can be dragged out to a view
					ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
				std::string text = EntListText(lb, i);
				const size_t tab = text.find('\t');
				if (tab != std::string::npos)
				{	// "In Map" row: class, then the entity's number and name dimmed
					dl->AddText(ImVec2(p.x + 8, p.y + 2), ImGui::GetColorU32(ImGuiCol_Text), text.c_str(), text.c_str() + tab);
					dl->AddText(ImVec2(p.x + 8 + ImGui::CalcTextSize(text.c_str(), text.c_str() + tab).x + 8, p.y + 2),
						ImGui::GetColorU32(ImGuiCol_TextDisabled), text.c_str() + tab + 1);
				}
				else
					dl->AddText(ImVec2(p.x + 8, p.y + 2), ImGui::GetColorU32(ImGuiCol_Text), text.c_str());
				if (hov && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
				{
					focusList = 1;
					const EntClass *ec = (const EntClass*)SendMessage(lb, LB_GETITEMDATA, i, 0);
					bool twice = ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
					Later([we, lb, i, ec, twice]() {
						we->BringToTop();
						EntList_Select(lb, i);
						g_entDrag.armed = false;
						if (twice)
						{	// the listbox's double click: create it (Map mode: go to one in the map)
							if (!EntSelectRowIfInMap(lb, i))
								we->CreateEntity();
							g_wndCamera->Focus();
						}
						else
							EntDrag_Arm(ec);
					});
				}
				ImGui::PopID();
			}
		clip.End();
	}
	ImGui::EndChild();
	ImGui::PopStyleVar(2);
	ImGui::PopStyleColor();
}

// a draggable gap: 0 under the class list, 1 under the description, 2 between the list and the preview
void EntPanel::DrawSplitter(int bar, const entBox_t &b)
{
	WndEntity *we = g_wndEntity;
	if (b.w <= 0 || b.h <= 0)
		return;
	const bool vertical = bar == 2;
	ImGui::SetCursorPos(EntAt(b));
	ImGui::PushID(900 + bar);
	ImGui::InvisibleButton("##split", ImVec2((float)b.w, (float)b.h));
	ImGui::PopID();
	const bool hov = ImGui::IsItemHovered(), act = ImGui::IsItemActive();
	if (hov || act)
		ImGui::SetMouseCursor(vertical ? ImGuiMouseCursor_ResizeEW : ImGuiMouseCursor_ResizeNS);
	if (ImGui::IsItemActivated())
	{
		POINT p;
		GetCursorPos(&p);	// screen coordinates, as the bar moves
		we->dragBar = bar;
		we->dragY = p.y;
		we->dragX = p.x;
		we->dragClass = we->availW * we->classPct / 10000;
		we->dragList = we->availH * we->listPct / 10000;
		we->dragComment = we->availH * we->commentPct / 10000;
	}
	if (act && we->dragBar == bar && (ImGui::GetIO().MouseDelta.x != 0 || ImGui::GetIO().MouseDelta.y != 0))
	{
		Later([we, bar]() {
			if (we->dragBar != bar || we->availH <= 0)
				return;
			POINT p;
			GetCursorPos(&p);
			if (bar == 2)
			{	// share the width between the class list and the preview
				if (we->availW <= 0)
					return;
				int w = max(80, min(we->dragClass + (int)(p.x - we->dragX), we->availW - 60));
				we->classPct = (w * 10000 + we->availW - 1) / we->availW;
				we->ResizeControls();
				return;
			}
			const int least = 40, fold = 16;	// the description can be squeezed to nothing; its bar stays
			int move = p.y - we->dragY;
			int list = we->dragList, comment = we->dragComment;
			if (bar == 0)
			{	// trade height between the class list and the description
				move = max(least - list, min(move, comment));
				list += move;
				comment -= move;
			}
			else
			{	// trade height between the description and the key/value table
				move = max(-comment, min(move, we->availH - list - comment - least));
				comment += move;
			}
			if (comment < fold)
			{
				if (bar == 0)
					list += comment;
				comment = 0;
			}
			// round up, so converting back to pixels doesn't creep
			we->listPct = (list * 10000 + we->availH - 1) / we->availH;
			we->commentPct = (comment * 10000 + we->availH - 1) / we->availH;
			we->ResizeControls();
		});
	}
	if (ImGui::IsItemDeactivated() && we->dragBar == bar)
	{
		we->dragBar = -1;
		Later([we]() {
			we->ResizeControls();
			SavePct("EntListPct", we->listPct);
			SavePct("EntCommentPct", we->commentPct);
			SavePct("EntClassWPct", we->classPct);
		});
	}
	ImU32 col = act ? ImGui::GetColorU32(ImGuiCol_SeparatorActive) : hov ? ImGui::GetColorU32(ImGuiCol_SeparatorHovered) : IM_COL32(112, 112, 112, 255);
	EntGrip(ImGui::GetWindowDrawList(), b.x + floorf(b.w * 0.5f), b.y + floorf(b.h * 0.5f), vertical, col);
}

// the class's description (and the key's help above it): read only, can be selected and copied
void EntPanel::DrawDescription(const entBox_t &b)
{
	if (!descActive || descBuf.empty())
	{
		std::string s = EntText(g_wndEntity->w_hwndCtrls[WndEntity::ENT_COMMENT]);
		s.erase(std::remove(s.begin(), s.end(), '\r'), s.end());
		descBuf.assign(s.begin(), s.end());
		descBuf.push_back(0);
	}
	ImGui::SetCursorPos(EntAt(b));
	ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(4, 3));
	ImGui::InputTextMultiline("##desc", descBuf.data(), descBuf.size(), ImVec2((float)b.w, (float)b.h),
		ImGuiInputTextFlags_ReadOnly | ImGuiInputTextFlags_WordWrap);
	ImGui::PopStyleVar();
	descActive = ImGui::IsItemActive();
}

// "key<tab>value" rows as a two column table, like Theme::DrawKeyValueRow
// the selection's first entity: an edit started on another one is dropped
static const Entity *EntPanel_SelEnt()
{
	return Selection::HasBrushes() ? g_brSelectedBrushes.Next()->owner : nullptr;
}

// type in the value cell of the row with this key; the hidden boxes already hold the pair
void EntPanel::StartEdit(const std::string &key)
{
	WndEntity *we = g_wndEntity;
	EndEdit(true);
	newKey = 0;
	if (key.empty() || !Selection::HasBrushes() || PushLock_Blocks(key.c_str(), false))
		return;
	editKey = key;
	std::string v;
	if (EntText(we->w_hwndCtrls[WndEntity::ENT_KEYFIELD]) == key)
		v = EntText(we->w_hwndCtrls[WndEntity::ENT_VALUEFIELD]);
	strncpy(editBuf, v.c_str(), sizeof(editBuf) - 1);
	editBuf[sizeof(editBuf) - 1] = 0;
	editOrig = v;
	editFocus = true;
	editDirty = false;
	editEnt = EntPanel_SelEnt();
	Redraw();
}

// a new row at the end of the list: the key, then its value
void EntPanel::StartNewKey()
{
	EndEdit(true);
	if (!Selection::HasBrushes())
		return;
	newKey = 1;
	newKeyBuf[0] = newValBuf[0] = 0;
	newFocus = true;
	newScroll = true;
	editEnt = EntPanel_SelEnt();
	Redraw();
}

// done typing in a value cell: apply what changed, or (commit false) leave it as it was
void EntPanel::EndEdit(bool commit)
{
	if (editKey.empty())
		return;
	WndEntity *we = g_wndEntity;
	if (commit && editDirty && editEnt == EntPanel_SelEnt())
	{
		std::string k = editKey, v = editBuf;
		Later([we, k, v]() {
			we->SetKeyValue(k.c_str(), v.c_str());
			WndMain_UpdateWindows(W_CAMERA | W_ENTITY);
		});
	}
	else if (EntText(we->w_hwndCtrls[WndEntity::ENT_KEYFIELD]) == editKey)
		SetWindowTextA(we->w_hwndCtrls[WndEntity::ENT_VALUEFIELD], editOrig.c_str());	// it followed the typing: back as it was
	if (editId && ImGui::GetActiveID() == editId)
		ImGui::ClearActiveID();
	editKey.clear();
	editDirty = false;
	editWasActive = false;
}

void EntPanel::DrawKeyList(const entBox_t &b)
{
	WndEntity *we = g_wndEntity;
	HWND lb = we->w_hwndCtrls[WndEntity::ENT_PROPS];
	const int n = (int)SendMessage(lb, LB_GETCOUNT, 0, 0), sel = (int)SendMessage(lb, LB_GETCURSEL, 0, 0);
	const float rh = floorf(ImGui::GetFontSize() + 7);

	// another selection under an edit: drop it, it was meant for the old one
	if ((!editKey.empty() || newKey) && editEnt != EntPanel_SelEnt())
	{
		EndEdit(false);
		newKey = 0;
	}
	if (releaseValue)
	{	// the wheel stepped (and applied) the value being typed: show the new number
		if (editId && ImGui::GetActiveID() == editId)
			ImGui::ClearActiveID();
		editKey.clear();
		editDirty = editWasActive = false;
		releaseValue = false;
	}

	ImGui::SetCursorPos(EntAt(b));
	ImGui::PushStyleColor(ImGuiCol_ChildBg, EntCol(Theme::Field));
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(1, 1));
	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
	if (b.h > 0 && ImGui::BeginChild("##keys", ImVec2((float)b.w, (float)b.h), ImGuiChildFlags_Borders))
	{
		if (scrollTo == 2 && sel >= 0)
		{
			float top = sel * rh, view = ImGui::GetWindowHeight() - 2;
			if (top < ImGui::GetScrollY())
				ImGui::SetScrollY(top);
			else if (top + rh > ImGui::GetScrollY() + view)
				ImGui::SetScrollY(top + rh - view);
			scrollTo = 0;
		}
		ImDrawList *dl = ImGui::GetWindowDrawList();
		const float w = ImGui::GetContentRegionAvail().x;
		const float fy = floorf((rh - ImGui::GetFontSize()) * 0.5f);
		const ImVec2 clipMin = ImGui::GetWindowPos(), clipMax = ImVec2(clipMin.x + ImGui::GetWindowWidth(), clipMin.y + ImGui::GetWindowHeight());
		const int pushLock = PushLock_State();	// jump pads aimed at a peak: lock on angles / speed
		const bool esc = ImGui::IsKeyPressed(ImGuiKey_Escape, false);
		bool editSeen = false;

		// a cell's text box: no frame of its own, the text where the row's text would be
		auto cellStyle = [&](bool push) {
			if (push)
			{
				ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(7, fy));
				ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 0.0f);
				ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
				ImGui::PushStyleColor(ImGuiCol_FrameBg, EntCol(Theme::Field));
			}
			else
			{
				ImGui::PopStyleColor();
				ImGui::PopStyleVar(3);
			}
		};

		ImGuiListClipper clip;
		clip.Begin(n, rh);
		if (!editKey.empty())
			for (int i = 0; i < n; i++)	// the row being typed in is drawn even when scrolled away
			{
				std::string t = EntListText(lb, i);
				if (t.substr(0, t.find('\t')) == editKey)
				{
					clip.IncludeItemByIndex(i);
					break;
				}
			}
		while (clip.Step())
			for (int i = clip.DisplayStart; i < clip.DisplayEnd; i++)
			{
				ImGui::PushID(i);
				ImVec2 p = ImGui::GetCursorScreenPos();
				const float l = p.x, t = p.y, r = p.x + w, btm = p.y + rh;
				float split = floorf(l + w * 2 / 5);

				std::string text = EntListText(lb, i);
				std::string key = text, value;
				size_t tab = text.find('\t');
				bool hasValue = tab != std::string::npos;
				if (hasValue)
				{
					key = text.substr(0, tab);
					value = text.substr(tab + 1);
				}
				const bool editing = !editKey.empty() && key == editKey;
				editSeen |= editing;

				// the whole row selects; while its value is typed in, only the key cell
				ImGui::InvisibleButton("##row", ImVec2(max(1.0f, editing ? split - l : w), rh));
				const bool selected = i == sel, hov = ImGui::IsItemHovered();	// no hover shade, like the listbox
				dl->AddRectFilled(p, ImVec2(r, btm), EntCol(selected ? Theme::Button : Theme::Field));
				dl->AddRectFilled(ImVec2(l, btm - 1), ImVec2(r, btm), EntCol(Theme::Panel));
				dl->AddRectFilled(ImVec2(split, t), ImVec2(split + 1, btm), EntCol(Theme::Panel));
				if (selected)
				{
					dl->AddRectFilled(ImVec2(l, t), ImVec2(l + 3, btm), EntCol(Theme::Accent));
					// the wheel over its value steps the number (WindowProcedure)
					valueRect = { (LONG)max(split, clipMin.x), (LONG)max(t, clipMin.y), (LONG)min(r, clipMax.x), (LONG)min(btm, clipMax.y) };
					if (valueRect.bottom <= valueRect.top)
						valueRect = {};
				}

				// rows without item data are keys that aren't set: grey
				const bool unset = !SendMessage(lb, LB_GETITEMDATA, i, 0);
				const ImU32 ink = unset ? IM_COL32(130, 130, 130, 255) : EntCol(Theme::Text);
				float rightEnd = r - 4;
				const bool choices = Theme::KeyHasChoices && Theme::KeyHasChoices(key.c_str());
				if (choices)
					rightEnd -= 18;	// room for the dropdown arrow
				const bool lockRow = pushLock && (key == "speed" || key == "angles");
				const bool lockedRow = lockRow && pushLock == 1;
				ImVec2 lockMin, lockMax;
				bool onLock = false;
				if (lockRow)
				{	// shut: the value follows the peak; open: set free ("_freespeed")
					rightEnd -= 16;
					const float lx = rightEnd + 10, ly = floorf((t + btm) * 0.5f);
					lockMin = ImVec2(lx - 7, t);
					lockMax = ImVec2(lx + 7, btm);
					onLock = hov && ImGui::IsMouseHoveringRect(lockMin, lockMax);
					EntLock(dl, lx, ly, lockedRow, onLock ? EntCol(Theme::Text) : lockedRow ? IM_COL32(140, 140, 140, 255) : EntCol(Theme::Accent));
					if (onLock)
						ImGui::SetTooltip(lockedRow ? "Follows the jump pad's peak. Click to unlock" : "Set by hand. Click to follow the peak again");
				}
				RECT rowRect = { (LONG)l, (LONG)t, (LONG)r, (LONG)btm };
				RECT sw = Theme::KeyValueSwatch(rowRect);
				const bool colorKey = Theme::IsColorKey(key.c_str());
				if (colorKey)
				{	// a swatch of the color, or an empty square when it isn't set
					rightEnd = (float)sw.left - 6;
					float c[3];
					const char *shown = editing ? editBuf : value.c_str();
					if ((hasValue || editing) && sscanf(shown, "%f %f %f", &c[0], &c[1], &c[2]) == 3)
					{
						float mx = max(c[0], max(c[1], c[2]));
						float scale = mx > 1 ? 1.0f / 255 : 1.0f;	// 0-255 values work too
						int rgb[3];
						for (int k = 0; k < 3; k++)
						{
							float f = c[k] * scale;
							rgb[k] = (int)((f < 0 ? 0 : f > 1 ? 1 : f) * 255 + 0.5f);
						}
						dl->AddRectFilled(ImVec2((float)sw.left, (float)sw.top), ImVec2((float)sw.right, (float)sw.bottom), IM_COL32(rgb[0], rgb[1], rgb[2], 255));
						dl->AddRect(ImVec2((float)sw.left, (float)sw.top), ImVec2((float)sw.right, (float)sw.bottom), EntCol(Theme::Edge));
					}
					else
						dl->AddRect(ImVec2((float)sw.left, (float)sw.top), ImVec2((float)sw.right, (float)sw.bottom), IM_COL32(130, 130, 130, 255));
				}
				ImGui::PushStyleColor(ImGuiCol_Text, ink);
				ImGui::RenderTextEllipsis(dl, ImVec2(l + 8, t + fy), ImVec2(split - 4, btm), split - 4, key.c_str(), nullptr, nullptr);
				ImGui::PopStyleColor();
				if (lockedRow)	// derived: dimmed like a key that isn't set
					ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(130, 130, 130, 255));
				else
					ImGui::PushStyleColor(ImGuiCol_Text, ink);
				if (!editing && hasValue && rightEnd > split + 8)
					ImGui::RenderTextEllipsis(dl, ImVec2(split + 8, t + fy), ImVec2(rightEnd, btm), rightEnd, value.c_str(), nullptr, nullptr);
				ImGui::PopStyleColor();
				if (choices)
				{
					const bool onArrow = !editing && hov && ImGui::GetMousePos().x >= r - 22;
					EntChevron(dl, r - 12, floorf((t + btm) * 0.5f), onArrow ? EntCol(Theme::Text) : selected ? IM_COL32(190, 190, 190, 255) : IM_COL32(125, 125, 125, 255), 3, 1);
				}

				if (editing)
				{	// the value cell becomes a text box: Enter applies, Esc leaves it as it was,
					// clicking elsewhere applies what was typed
					ImGui::SetCursorScreenPos(ImVec2(split + 1, t));
					ImGuiInputTextFlags fl = ImGuiInputTextFlags_EnterReturnsTrue;
					if (editFocus && GetFocus() == wHwnd)
					{
						ImGui::SetKeyboardFocusHere();
						fl |= ImGuiInputTextFlags_AutoSelectAll;
						editFocus = false;
					}
					cellStyle(true);
					ImGui::SetNextItemWidth(max(1.0f, rightEnd - split - 1));
					const bool enter = ImGui::InputText("##edit", editBuf, sizeof(editBuf), fl);
					cellStyle(false);
					editId = ImGui::GetItemID();
					if (ImGui::IsItemActivated())
						Later([we]() { we->BringToTop(); });
					if (ImGui::IsItemEdited())
					{
						editDirty = true;
						SetWindowTextA(we->w_hwndCtrls[WndEntity::ENT_VALUEFIELD], editBuf);	// the color swatch reads it
					}
					const bool act = ImGui::IsItemActive();
					if (enter)
					{
						if (unset)
							editDirty = true;	// a default taken as it is
						EndEdit(true);
					}
					else if (esc && (act || editWasActive))
						EndEdit(false);
					else if (ImGui::IsItemDeactivated())
						EndEdit(true);
					else
						editWasActive = act;
					ImGui::SetCursorScreenPos(ImVec2(l, btm));
				}

				if (hov && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
				{
					focusList = 2;
					ImVec2 m = ImGui::GetMousePos();
					InflateRect(&sw, 3, 3);
					POINT mp = { (LONG)m.x, (LONG)m.y };
					const bool onSwatch = colorKey && PtInRect(&sw, mp);
					const bool onArrow = choices && !onLock && !onSwatch && m.x >= r - 22;
					const bool onValue = !editing && m.x > split && !onLock && !onSwatch && !onArrow && !lockedRow;
					const bool dbl = ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && !onLock && !onSwatch && !lockedRow;
					if (!editing)
						EndEdit(true);	// another row: what was typed in the last one goes in
					POINT below = { (LONG)split, (LONG)btm };
					ClientToScreen(wHwnd, &below);
					const ImVec2 belowCell(split, btm);
					Later([this, we, lb, i, onSwatch, onLock, onArrow, onValue, dbl, key, below, belowCell]() {
						if (onLock)
						{	// select the row too, so the help shows what the lock did
							EntList_Select(lb, i);
							PushLock_Toggle();
						}
						else if (onSwatch)
						{	// fill the hidden key and value like a normal click, then the color picker
							SendMessage(lb, LB_SETCURSEL, i, 0);
							noFocusEdit = true;
							we->EditKeyValue();
							if (GetFocus() == we->w_hwndCtrls[WndEntity::ENT_VALUEFIELD])
								SetFocus(wHwnd);
							noFocusEdit = false;
							we->SelectEntityColor(key.c_str());
						}
						else if (onArrow && !_stricmp(key.c_str(), "angle"))
						{	// the direction arrows pop up under the value cell
							SendMessage(lb, LB_SETCURSEL, i, 0);
							noFocusEdit = true;
							we->EditKeyValue();
							if (GetFocus() == we->w_hwndCtrls[WndEntity::ENT_VALUEFIELD])
								SetFocus(wHwnd);
							noFocusEdit = false;
							openAngle = true;
							anglePos = belowCell;
						}
						else if (onArrow)
						{	// the key's choices, or the map's targetnames, under the value cell
							SendMessage(lb, LB_SETCURSEL, i, 0);
							noFocusEdit = true;
							we->EditKeyValue();
							g_choiceAt = below;
							g_choiceAtSet = true;
							we->ChoicePopup();
							g_choiceAtSet = false;
							noFocusEdit = false;
							if (GetFocus() == we->w_hwndCtrls[WndEntity::ENT_VALUEFIELD])
								SetFocus(wHwnd);
						}
						else
						{
							EntList_Select(lb, i);
							if (onValue || dbl)
								StartEdit(key);
						}
					});
				}
				ImGui::PopID();
			}
		clip.End();
		if (!editKey.empty() && !editSeen && !editFocus)
			EndEdit(true);	// its row is gone (the list was filled again)

		if (newKey)
		{	// a new key: type its name, Enter (or Tab) for its value, Enter to add it; Esc drops it
			ImVec2 p = ImGui::GetCursorScreenPos();
			const float l = p.x, t = p.y, r = p.x + w, btm = p.y + rh;
			const float split = floorf(l + w * 2 / 5);
			dl->AddRectFilled(p, ImVec2(r, btm), EntCol(Theme::Button));
			dl->AddRectFilled(ImVec2(split, t), ImVec2(split + 1, btm), EntCol(Theme::Panel));
			dl->AddRectFilled(ImVec2(l, t), ImVec2(l + 3, btm), EntCol(Theme::Accent));
			const bool tabKey = ImGui::IsKeyPressed(ImGuiKey_Tab, false);
			const bool clicked = ImGui::IsMouseClicked(ImGuiMouseButton_Left) || newClickLast;	// a click may end the typing a frame later
			newClickLast = ImGui::IsMouseClicked(ImGuiMouseButton_Left);
			bool keyActive = false, valActive = false, deact = false, done = false, add = false;
			cellStyle(true);

			ImGui::SetCursorScreenPos(ImVec2(l + 3, t));
			ImGuiInputTextFlags fl = ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_CharsNoBlank;
			if (newFocus && newKey == 1 && GetFocus() == wHwnd)
			{
				ImGui::SetKeyboardFocusHere();
				newFocus = false;
			}
			ImGui::SetNextItemWidth(max(1.0f, split - l - 3));
			bool enter = ImGui::InputTextWithHint("##newkey", "key", newKeyBuf, sizeof(newKeyBuf), fl);
			keyActive = ImGui::IsItemActive();
			deact |= ImGui::IsItemDeactivated();
			if (ImGui::IsItemActivated())
				Later([we]() { we->BringToTop(); });
			if ((enter || (keyActive && tabKey)) && newKeyBuf[0])
			{
				newKey = 2;
				newFocus = true;
				if (ImGui::GetActiveID())
					ImGui::ClearActiveID();
				keyActive = false;
			}

			ImGui::SetCursorScreenPos(ImVec2(split + 1, t));
			fl = ImGuiInputTextFlags_EnterReturnsTrue;
			if (newFocus && newKey == 2 && GetFocus() == wHwnd)
			{
				ImGui::SetKeyboardFocusHere();
				newFocus = false;
			}
			ImGui::SetNextItemWidth(max(1.0f, r - split - 5));
			enter = ImGui::InputTextWithHint("##newval", "value", newValBuf, sizeof(newValBuf), fl);
			valActive = ImGui::IsItemActive();
			deact |= ImGui::IsItemDeactivated();
			if (enter)
				add = done = true;
			else if (valActive && tabKey)
			{	// back to the key
				newKey = 1;
				newFocus = true;
				ImGui::ClearActiveID();
				valActive = false;
			}
			cellStyle(false);
			ImGui::SetCursorScreenPos(ImVec2(l, btm));
			ImGui::Dummy(ImVec2(1, 1));

			if (esc && (deact || keyActive || valActive || newWasActive))
				done = true;
			else if (deact && clicked && !keyActive && !valActive && !newFocus)
				add = done = true;	// clicked away: keep it if it has both halves
			if (add && newKeyBuf[0] && newValBuf[0] && editEnt == EntPanel_SelEnt())
			{
				std::string k = newKeyBuf, v = newValBuf;
				Later([we, k, v]() {
					we->SetKeyValue(k.c_str(), v.c_str());
					WndMain_UpdateWindows(W_CAMERA | W_ENTITY);
				});
			}
			newWasActive = !done && (keyActive || valActive);
			if (done)
			{
				newKey = 0;
				if (ImGui::GetActiveID())
					ImGui::ClearActiveID();
			}
			if (newScroll)
			{
				ImGui::SetScrollHereY(1.0f);
				newScroll = false;
			}
		}
	}
	if (b.h > 0)
		ImGui::EndChild();
	ImGui::PopStyleVar(2);
	ImGui::PopStyleColor();
}

// the row under the key list: [+] [-] on the left, Show default properties on the right
void EntPanel::DrawKeyButtons(const entBox_t &b)
{
	WndEntity *we = g_wndEntity;
	HWND lb = we->w_hwndCtrls[WndEntity::ENT_PROPS];
	const int sel = (int)SendMessage(lb, LB_GETCURSEL, 0, 0);
	const bool any = Selection::HasBrushes();
	const bool canDel = any && sel >= 0 && SendMessage(lb, LB_GETITEMDATA, sel, 0) != 0;	// a key that is set
	ImDrawList *dl = ImGui::GetWindowDrawList();
	const float s = 18, cy = floorf(b.y + (b.h - s) * 0.5f);

	// a small square button with a + or - drawn in lines
	auto icon = [&](const char *id, float x, bool plus, bool enabled, const char *tip) -> bool {
		ImGui::SetCursorPos(ImVec2(x, cy));
		bool hit = ImGui::InvisibleButton(id, ImVec2(s, s)) && enabled;
		const bool hov = enabled && ImGui::IsItemHovered(), act = enabled && ImGui::IsItemActive();
		ImVec2 a = ImGui::GetItemRectMin(), e = ImGui::GetItemRectMax();
		dl->AddRectFilled(a, e, EntCol(act ? Theme::Hot : hov ? Theme::Button : Theme::Field), 3.0f);
		const ImU32 ink = !enabled ? IM_COL32(90, 90, 90, 255) : hov ? EntCol(Theme::Text) : IM_COL32(170, 170, 170, 255);
		const float mx = floorf((a.x + e.x) * 0.5f), my = floorf((a.y + e.y) * 0.5f);
		dl->AddRectFilled(ImVec2(mx - 4, my), ImVec2(mx + 5, my + 1), ink);
		if (plus)
			dl->AddRectFilled(ImVec2(mx, my - 4), ImVec2(mx + 1, my + 5), ink);
		if (hov)
			ImGui::SetTooltip("%s", tip);
		return hit;
	};
	if (icon("##addkey", (float)b.x, true, any, "Add a key"))
		StartNewKey();
	if (icon("##delkey", b.x + s + 4, false, canDel, "Remove the selected key"))
	{
		EndEdit(false);
		Later([we]() { we->RemoveKeyValue(); });
	}

	HWND chk = we->w_hwndDefaults;
	bool on = SendMessage(chk, BM_GETCHECK, 0, 0) == BST_CHECKED;
	const char *label = "Show default properties";
	ImGui::PushFont(nullptr, SmallPx());	// the size of the spawnflags under it
	ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(ImGui::GetStyle().FramePadding.x, 0));
	const float cw = ImGui::GetFrameHeight() + ImGui::GetStyle().ItemInnerSpacing.x + ImGui::CalcTextSize(label).x;
	ImGui::SetCursorPos(ImVec2(max(b.x + 2 * s + 12, b.x + b.w - cw), b.y + floorf((b.h - ImGui::GetFrameHeight()) * 0.5f)));
	if (ImGui::Checkbox(label, &on))
		Later([we, chk, on]() {
			SendMessage(chk, BM_SETCHECK, on ? BST_CHECKED : BST_UNCHECKED, 0);
			SendMessage(we->w_hwndEntDialog, WM_COMMAND, MAKEWPARAM(IDC_E_DEFAULTS, BN_CLICKED), (LPARAM)chk);
		});
	ImGui::PopStyleVar();
	ImGui::PopFont();
}

// a filled arrow centred on c pointing at (dx, dy), screen y down; s is half its length
static void EntArrow(ImDrawList *dl, ImVec2 c, float dx, float dy, float s, ImU32 col)
{
	const float px = -dy, py = dx;	// across it
	const ImVec2 tip(c.x + dx * s, c.y + dy * s);
	const ImVec2 neck(c.x + dx * (s * 0.1f), c.y + dy * (s * 0.1f));
	const ImVec2 tail(c.x - dx * s, c.y - dy * s);
	const float head = s * 0.85f, shaft = s * 0.32f;
	dl->AddTriangleFilled(tip, ImVec2(neck.x + px * head, neck.y + py * head), ImVec2(neck.x - px * head, neck.y - py * head), col);
	ImVec2 q[4] = { ImVec2(neck.x + px * shaft, neck.y + py * shaft), ImVec2(neck.x - px * shaft, neck.y - py * shaft),
		ImVec2(tail.x - px * shaft, tail.y - py * shaft), ImVec2(tail.x + px * shaft, tail.y + py * shaft) };
	dl->AddConvexPolyFilled(q, 4, col);
}

// the angle arrows: 8 small arrows round the current angle, Up and Dn (the -1 / -2
// the game reads as up and down: an arrow against a bar) in a column beside them.
// drawn where the cursor is; picked is set when one is clicked
void EntPanel::DrawAngleArrows(bool &picked)
{
	WndEntity *we = g_wndEntity;
	int cur = INT_MIN;
	bool mixed = false;
	if (EntityView::entEpair_t *kv = we->ev ? we->ev->FindKV("angle") : nullptr)
	{
		mixed = kv->mixed;
		if (!mixed)
			cur = atoi(kv->kv.GetValue().c_str());
	}
	ImDrawList *dl = ImGui::GetWindowDrawList();
	const float s = (float)ENT_ARROW, g = (float)ENT_ARROW_GAP, upX = 6;
	const ImVec2 o = ImGui::GetCursorScreenPos();

	// one small square button at a grid cell
	auto btn = [&](int col, int rowAt, int value, float extraX) {
		const ImVec2 a(o.x + col * (s + g) + extraX, o.y + rowAt * (s + g));
		ImGui::SetCursorScreenPos(a);
		ImGui::PushID(value);
		const bool hit = ImGui::InvisibleButton("##ang", ImVec2(s, s));
		ImGui::PopID();
		const bool hov = ImGui::IsItemHovered(), act = ImGui::IsItemActive(), on = cur == value && !mixed;
		dl->AddRectFilled(a, ImVec2(a.x + s, a.y + s), EntCol(on ? Theme::Accent : act ? Theme::Hot : hov ? Theme::Button : Theme::Field), 3.0f);
		if (hit)
		{
			picked = true;
			Later([we, value]() { we->ApplyAngle(value); });
		}
		return ImVec2(a.x + s * 0.5f, a.y + s * 0.5f);
	};
	auto ink = [&](int value) {
		return cur == value && !mixed ? IM_COL32(255, 255, 255, 255) : IM_COL32(190, 190, 190, 255);
	};

	static const int grid[3][3] = { { 135, 90, 45 }, { 180, INT_MIN, 0 }, { 225, 270, 315 } };
	for (int r = 0; r < 3; r++)
		for (int c = 0; c < 3; c++)
		{
			const int value = grid[r][c];
			if (value == INT_MIN)
				continue;
			const ImVec2 m = btn(c, r, value, 0);
			const float rad = value * IM_PI / 180.0f;
			EntArrow(dl, m, cosf(rad), -sinf(rad), s * 0.3f, ink(value));
		}

	// the middle: the angle as it is now
	char num[16];
	if (mixed)
		strcpy(num, "*");
	else if (cur == INT_MIN)
		strcpy(num, "-");
	else if (cur == -1)
		strcpy(num, "Up");
	else if (cur == -2)
		strcpy(num, "Dn");
	else
		snprintf(num, sizeof(num), "%d", cur);
	ImGui::PushFont(nullptr, SmallPx());
	const ImVec2 ts = ImGui::CalcTextSize(num);
	const ImVec2 mid(o.x + (s + g) + s * 0.5f, o.y + (s + g) + s * 0.5f);
	dl->AddText(ImVec2(floorf(mid.x - ts.x * 0.5f), floorf(mid.y - ts.y * 0.5f)), EntCol(Theme::Text), num);
	ImGui::PopFont();

	// Up and Dn, a little apart
	for (int k = 0; k < 2; k++)
	{
		const int value = k ? -2 : -1, rowAt = k ? 2 : 0;
		const ImVec2 m = btn(3, rowAt, value, upX);
		const float dy = k ? 1.0f : -1.0f, len = s * 0.3f;
		EntArrow(dl, ImVec2(m.x, m.y + dy * 1.5f), 0, dy, len * 0.8f, ink(value));
		const float barY = floorf(m.y + dy * (len + 2.5f));
		dl->AddRectFilled(ImVec2(m.x - len, barY - (k ? 0 : 1)), ImVec2(m.x + len + 1, barY + (k ? 1 : 0)), ink(value));
	}
	// what the arrows took, for the popup's size
	ImGui::SetCursorScreenPos(o);
	ImGui::Dummy(ImVec2(4 * s + 3 * g + upX, 3 * s + 2 * g));
}

// the arrows as a popup under the angle row; a pick closes it
void EntPanel::DrawAnglePopup()
{
	if (openAngle)
	{
		ImGui::OpenPopup("##angles");
		openAngle = false;
	}
	// under the row, or as low as it fits in the panel
	const float popH = (float)(3 * ENT_ARROW + 2 * ENT_ARROW_GAP + 12);
	ImGui::SetNextWindowPos(ImVec2(anglePos.x, max(0.0f, min(anglePos.y, ImGui::GetIO().DisplaySize.y - popH))));
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(6, 6));
	ImGui::PushStyleColor(ImGuiCol_PopupBg, EntCol(Theme::Panel));
	ImGui::PushStyleColor(ImGuiCol_Border, EntCol(Theme::Edge));
	if (ImGui::BeginPopup("##angles", ImGuiWindowFlags_NoMove | ImGuiWindowFlags_AlwaysAutoResize))
	{
		bool picked = false;
		DrawAngleArrows(picked);
		if (picked || !Selection::HasBrushes())
			ImGui::CloseCurrentPopup();
		ImGui::EndPopup();
	}
	ImGui::PopStyleColor(2);
	ImGui::PopStyleVar();
}

// a spawnflag (three states: on, off, mixed across the selection)
void EntPanel::DrawCheck(HWND check, int id, const entBox_t &b)
{
	std::string label = EntFlagLabel(EntText(check));
	const LRESULT state = SendMessage(check, BM_GETCHECK, 0, 0);
	const bool enabled = IsWindowEnabled(check) != 0;
	bool on = state == BST_CHECKED;
	ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(ImGui::GetStyle().FramePadding.x, 0));
	ImGui::SetCursorPos(EntAt(b, 0, floorf((b.h - ImGui::GetFrameHeight()) * 0.5f)));
	ImGui::PushID(id);
	ImGui::BeginDisabled(!enabled);
	ImGui::PushItemFlag(ImGuiItemFlags_MixedValue, state == BST_INDETERMINATE);
	ImGui::PushClipRect(EntAt(b), EntEnd(b), true);
	bool hit = ImGui::Checkbox(label.c_str(), &on);
	ImGui::PopClipRect();
	ImGui::PopItemFlag();
	ImGui::EndDisabled();
	ImGui::PopID();
	ImGui::PopStyleVar();
	if (hit)
	{
		HWND dlg = g_wndEntity->w_hwndEntDialog;
		Later([dlg, id]() { SendMessage(dlg, WM_COMMAND, MAKEWPARAM(id, BN_CLICKED), 0); });
	}
}

// a push button: the same command the Win32 one sends
void EntPanel::DrawButton(HWND button, const entBox_t &b, bool wrap)
{
	if (!button || b.w <= 0 || b.h <= 0)
		return;
	std::string label = EntText(button);
	if (wrap && ImGui::CalcTextSize(label.c_str()).x > b.w - 8)
	{	// onto two lines, like BS_MULTILINE
		size_t sp = label.find(' ');
		if (sp != std::string::npos)
			label[sp] = '\n';
	}
	const int id = GetDlgCtrlID(button);
	ImGui::SetCursorPos(EntAt(b));
	ImGui::PushID(id);
	ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(2, 0));
	bool hit = ImGui::Button(label.c_str(), ImVec2((float)b.w, (float)b.h));
	ImGui::PopStyleVar();
	ImGui::PopID();
	if (hit)
	{
		HWND dlg = g_wndEntity->w_hwndEntDialog;
		Later([dlg, id]() { SendMessage(dlg, WM_COMMAND, MAKEWPARAM(id, BN_CLICKED), 0); });
	}
}

// arrow keys for the list that was clicked last (or reached from the filter)
void EntPanel::ListKeys()
{
	WndEntity *we = g_wndEntity;
	if (!focusList || GetFocus() != wHwnd || ImGui::GetIO().WantTextInput || ImGui::GetActiveID())
		return;
	HWND lb = we->w_hwndCtrls[focusList == 1 ? WndEntity::ENT_CLASSLIST : WndEntity::ENT_PROPS];
	const int n = (int)SendMessage(lb, LB_GETCOUNT, 0, 0);
	if (n <= 0)
		return;
	int sel = (int)SendMessage(lb, LB_GETCURSEL, 0, 0);
	const int page = max(1, (focusList == 1 ? g_entLay.classList.h / (int)(ImGui::GetFontSize() + 4) : g_entLay.props.h / (int)(ImGui::GetFontSize() + 7)) - 1);
	int to = sel;
	if (ImGui::IsKeyPressed(ImGuiKey_DownArrow))	to = sel < 0 ? 0 : sel + 1;
	if (ImGui::IsKeyPressed(ImGuiKey_UpArrow))		to = sel < 0 ? 0 : sel - 1;
	if (ImGui::IsKeyPressed(ImGuiKey_PageDown))		to = sel + page;
	if (ImGui::IsKeyPressed(ImGuiKey_PageUp))		to = sel - page;
	if (ImGui::IsKeyPressed(ImGuiKey_Home, false))	to = 0;
	if (ImGui::IsKeyPressed(ImGuiKey_End, false))	to = n - 1;
	to = max(0, min(to, n - 1));
	if (to != sel)
	{
		scrollTo = focusList;
		Later([lb, to]() { EntList_Select(lb, to); });
	}
	if (focusList == 1 && (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false)))
		Later([we, lb]() {	// like a double click
			int cur = (int)SendMessage(lb, LB_GETCURSEL, 0, 0);
			if (!EntSelectRowIfInMap(lb, cur))
				we->CreateEntity();
			g_wndCamera->Focus();
		});
	if (focusList == 2 && sel >= 0 && to == sel && (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false) || ImGui::IsKeyPressed(ImGuiKey_F2, false)))
	{	// type in the selected row's value
		std::string t = EntListText(lb, sel);
		std::string key = t.substr(0, t.find('\t'));
		Later([this, we, key]() { we->EditKeyValue(); StartEdit(key); });
	}
}

/*
==================
EntPanel::Draw

the same boxes ResizeControls worked out for the Win32 controls
==================
*/
void EntPanel::Draw()
{
	WndEntity *we = g_wndEntity;
	const entLayout_t &L = g_entLay;
	ImGuiIO &io = ImGui::GetIO();
	valueRect = {};	// set again if the value box is drawn this frame

	// keyboard focus the editing code gives a hidden control comes to its ImGui twin
	HWND f = GetFocus();
	if (f && f != wHwnd && GetParent(f) == we->w_hwndEntDialog && !IsWindowVisible(f))
	{
		if (f == we->w_hwndCtrls[WndEntity::ENT_KEYFIELD])
			focusField = 1;
		else if (f == we->w_hwndCtrls[WndEntity::ENT_VALUEFIELD])
			focusField = noFocusEdit ? 0 : 2;
		else if (f == we->w_hwndFilter)
			focusField = 3;
		else if (f == we->w_hwndCtrls[WndEntity::ENT_CLASSLIST])
			focusList = 1;
		else if (f == we->w_hwndCtrls[WndEntity::ENT_PROPS])
			focusList = 2;
		HWND self = wHwnd;
		Later([self]() { SetFocus(self); });
	}

	// a class dragged out of the list: the drag picks the cursor
	if (g_entDrag.active)
		io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
	else
		io.ConfigFlags &= ~ImGuiConfigFlags_NoMouseCursorChange;
	if (g_entDrag.armed)
	{
		if (ImGui::IsMouseReleased(ImGuiMouseButton_Left))
			Later([]() { EntDrag_Drop(); });
		else if (ImGui::IsMouseDown(ImGuiMouseButton_Left) && (io.MouseDelta.x != 0 || io.MouseDelta.y != 0))
			Later([]() { EntDrag_Move(); });
	}

	ImGui::SetNextWindowPos(ImVec2(0, 0));
	ImGui::SetNextWindowSize(io.DisplaySize);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
	ImGui::Begin("##entity", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoMove
		| ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBringToFrontOnFocus);
	ImGui::PopStyleVar();
	ImGui::PushItemFlag(ImGuiItemFlags_NoTabStop, true);	// Tab is the key/value boxes' own

	DrawFilter(L.filter);
	DrawMapToggle(L.mapBtn);
	DrawDropBox("##category", we->w_hwndCategory, L.category);
	DrawClassList(L.classList);
	DrawSplitter(2, L.splitV);
	DrawDropBox("##anim", g_ep.combo, L.combo);
	DrawPauseButton(L.pause);
	DrawSplitter(0, L.split0);
	if (L.commentShown)
		DrawDescription(L.comment);
	DrawSplitter(1, L.split1);
	DrawKeyList(L.props);

	DrawKeyButtons(L.defaults);

	// the editing code gave a hidden box the keyboard: the key list takes it instead
	if (focusField == 1 || focusField == 2)
	{
		HWND lb = we->w_hwndCtrls[WndEntity::ENT_PROPS];
		const int sel = (int)SendMessage(lb, LB_GETCURSEL, 0, 0);
		if (focusField == 1)
			StartNewKey();
		else if (sel >= 0)
		{
			std::string t = EntListText(lb, sel);
			StartEdit(t.substr(0, t.find('\t')));
		}
		focusField = 0;
	}

	ImGui::PushFont(nullptr, SmallPx());	// the spawnflags are info-sized
	{	// their widths, for packing them on rows (ResizeControls): again when a label changed
		bool changed = false;
		ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(ImGui::GetStyle().FramePadding.x, 0));
		for (int i = 0; i < EntClass::MAX_FLAGS; i++)
			if (L.flagShown[i])
			{
				std::string label = EntFlagLabel(EntText(we->w_hwndCtrls[WndEntity::ENT_CHECK1 + i]));
				const int iw = (int)ceilf(ImGui::GetFrameHeight() + ImGui::GetStyle().ItemInnerSpacing.x + ImGui::CalcTextSize(label.c_str()).x);
				changed |= g_flagItemW[i] != iw;
				g_flagItemW[i] = iw;
			}
		ImGui::PopStyleVar();
		if (changed)
			Later([we]() { we->ResizeControls(); });
	}
	for (int i = 0; i < EntClass::MAX_FLAGS; i++)
		if (L.flagShown[i])
			DrawCheck(we->w_hwndCtrls[WndEntity::ENT_CHECK1 + i], GetDlgCtrlID(we->w_hwndCtrls[WndEntity::ENT_CHECK1 + i]), L.flags[i]);
	ImGui::PopFont();
	DrawAnglePopup();

	ListKeys();

	ImGui::PopItemFlag();
	ImGui::End();
}

/*
==============
WndEntity::ResizeControls

Update the listbox, checkboxes and k/v pairs to reflect the new selection
==============
*/
RECT WndEntity::WndEntRect(int left, int top, int right, int bottom)
{
	RECT r;
	r.left = (clientRect.right + left + DLGBORDER_X) % clientRect.right;
	r.right = (clientRect.right + right - left - 2 * DLGBORDER_X) % clientRect.right; // width

	r.top = (clientRect.bottom + top + DLGBORDER_Y) % clientRect.bottom;
	r.bottom = (clientRect.bottom + bottom - top - 2 * DLGBORDER_Y) % clientRect.bottom; // height
	return r;
}

// the Wad Files section only appears while worldspawn's "wad" row is selected
void WndEntity::UpdateWadsShown()
{
	bool show = false;
	int i = (int)SendMessage(w_hwndCtrls[ENT_PROPS], LB_GETCURSEL, 0, 0);
	if (i != LB_ERR && (!Selection::HasBrushes() || Selection::OnlyWorldBrushes()))
	{
		char text[4096] = "";
		if (SendMessageA(w_hwndCtrls[ENT_PROPS], LB_GETTEXTLEN, i, 0) < (LRESULT)sizeof(text))
			SendMessageA(w_hwndCtrls[ENT_PROPS], LB_GETTEXT, i, (LPARAM)text);
		if (char *tab = strchr(text, '\t'))
			*tab = 0;
		show = !_stricmp(text, "wad");
	}
	if (show == wadsShown)
		return;
	wadsShown = show;
	ResizeControls();
}

void WndEntity::ResizeControls()
{
	// rows: checkboxes 22, entry boxes 24 with 4 between; the buttons are a grid of 3 rows of 24
	const bool panel = EntPanel_On();
	// the ImGui panel sets the angle from the key list (its arrows pop up from the angle row);
	// without the panel, the 3 rows of buttons at the bottom
	const int pad = 4, row = 22, fieldH = 24, fieldGap = 4, btnH = 24, btnGap = 4, bar = 8;
	const int angleH = !panel ? 3 * btnH + 2 * btnGap : 0;
	int		i, y;
	int		width = max(64, (int)clientRect.right - 2 * pad);
	RECT	rectAngle = { pad, clientRect.bottom - angleH - (angleH ? pad : 0), 300, angleH };	// right/bottom are sizes
	entLayout_t &L = g_entLay;

	// WM_SETREDRAW TRUE would show a closed window, so only use it on an open one
	bool dragging = dragBar >= 0;
	bool open = !panel && !dragging && IsWindowVisible(g_hwndEntity) != 0;
	if (open)
		SendMessage(g_hwndEntity, WM_SETREDRAW, 0, 0);
	if (!dragging)
		MoveRect(w_hwndEntDialog, clientRect);

	// only the spawnflags this selection actually has get a checkbox
	int shown[EntClass::MAX_FLAGS];
	int numShown = 0;
	for (i = 0; i < EntClass::MAX_FLAGS; i++)
	{
		bool used = Selection::HasBrushes() && !ev->GetFlagName(i).empty();
		L.flagShown[i] = used;
		if (!panel && !dragging)
			ShowWindow(w_hwndCtrls[ENT_CHECK1 + i], used ? SW_SHOWNA : SW_HIDE);
		if (used)
			shown[numShown++] = i;
	}

	// top to bottom: class list, description, key/value table, entry boxes, flags, buttons
	// the panel packs them by their width, a small gap apart; else 3 columns
	const int flagCols = 3, flagGap = 12;
	int flowX[EntClass::MAX_FLAGS], flowRow[EntClass::MAX_FLAGS], flowRows = 0;
	for (i = 0, flowX[0] = 0; i < numShown; i++)
	{
		const int iw = g_flagItemW[shown[i]] ? g_flagItemW[shown[i]] : 100;
		int x = i ? flowX[i - 1] + (g_flagItemW[shown[i - 1]] ? g_flagItemW[shown[i - 1]] : 100) + flagGap : 0;
		int r = i ? flowRow[i - 1] : 0;
		if (i && x + iw > width)
		{
			x = 0;
			r++;
		}
		flowX[i] = x;
		flowRow[i] = r;
		flowRows = r + 1;
	}
	int flagsH = panel ? flowRows * row : (numShown + flagCols - 1) / flagCols * row;
	// filter row: as tall as the dropdown's closed box, which the font decides
	int filterH = row;
	if (w_hwndCategory)
	{
		RECT cr;
		GetWindowRect(w_hwndCategory, &cr);
		filterH = max(row, (int)(cr.bottom - cr.top));
	}
	int top = pad + filterH + pad;	// filter box above the class list
	int wadsH = w_hwndWads && wadsShown ? WadPanel_Height() + 20 + pad : 0;	// Wad Files under the key/value boxes
	// the ImGui panel edits values in the key list itself: no key / value boxes under it
	const int fieldsH = panel ? 0 : 2 * fieldH + fieldGap + pad;
	int avail = max(150, rectAngle.top - flagsH - row - fieldsH - 3 * pad - 2 * bar - (top - pad) - wadsH);
	availH = avail;
	int listH = avail * listPct / 10000;
	int commentH = avail * commentPct / 10000;
	int propsH = avail - listH - commentH;
	// class list on the left, the 3D preview beside it, a draggable bar between
	availW = max(1, width - bar);
	int classW = max(80, min(availW * classPct / 10000, availW - 60)), previewW = max(0, width - classW - bar);
	// the animation picker: as tall as its closed box (the font decides), a small gap above the bar under it
	int comboH = EP_COMBO_H;
	if (g_ep.combo)
	{
		RECT cr;
		GetWindowRect(g_ep.combo, &cr);
		comboH = max(EP_COMBO_H, (int)(cr.bottom - cr.top));
	}
	const int comboY = max(0, listH - comboH - 2);		// from the top of the class list
	const int previewH = max(0, comboY - 2);

	// where everything goes
	const int catW = min(100, width / 3);
	const int mapW = 92;
	L.filter = { pad, pad, width - catW - pad - mapW - 2, filterH };
	L.mapBtn = { width - catW - mapW, pad, mapW, filterH };
	L.category = { pad + width - catW, pad, catW, filterH };
	y = top;
	L.classList = { pad, y, classW, listH };
	L.splitV = { pad + classW, y, bar, listH };
	L.preview = { pad + classW + bar, y, previewW, previewH };
	const int pauseW = min(comboH + 6, previewW / 3);
	L.combo = { pad + classW + bar, y + comboY, previewW - pauseW - 2, comboH };
	L.pause = { pad + classW + bar + previewW - pauseW, y + comboY, pauseW, comboH };
	L.split0 = { pad, y + listH, width, bar };
	y += listH + bar;
	L.comment = { pad, y, width, commentH };
	L.commentShown = commentH > 0;
	L.split1 = { pad, y + commentH, width, bar };
	y += commentH + bar;
	L.props = { pad, y, width, propsH };
	y += propsH + pad;
	L.defaults = { pad, y, width, row };
	y += row + pad;

	const int choiceW = 24;	// room for the choices button
	const int vy = y + fieldH + fieldGap;	// the value row
	L.keyLabel = { pad, y, 40, fieldH };
	L.keyField = { pad + 44, y, width - 44, fieldH };
	L.valueLabel = { pad, vy, 40, fieldH };
	L.valueField = { pad + 44, vy, width - 44 - choiceW, fieldH };
	// exactly the value box's top and bottom, sharing its right border
	L.choice = { L.valueField.x + L.valueField.w + 3, vy, pad + width - (L.valueField.x + L.valueField.w) - 3, fieldH };
	if (!panel)
		y = vy + fieldH + pad;
	L.wadsShown = w_hwndWads && wadsShown;
	if (L.wadsShown)
	{
		L.wads = { pad, y, width, wadsH - pad };
		y += wadsH;
	}

	for (i = 0; i < numShown; i++)
		if (panel)
			L.flags[shown[i]] = { pad + flowX[i], y + flowRow[i] * row, g_flagItemW[shown[i]] ? g_flagItemW[shown[i]] : 100, row };
		else
			L.flags[shown[i]] = { pad + (i % flagCols) * (width / flagCols), y + (i / flagCols) * row, width / flagCols, row };

	// buttons on one grid of 3 rows: the 8 directions around an empty middle, Up and Dn beside
	// the top and bottom rows, then Add Key | Del Key over a tall Create Entity
	const int ax = rectAngle.left, ay = rectAngle.top, cell = 38;
	auto at = [&](int col, int r) { return entBox_t{ ax + col * (cell + btnGap), ay + r * (btnH + btnGap), cell, btnH }; };
	L.dir[ENT_DIR135 - ENT_DIR0] = at(0, 0);
	L.dir[ENT_DIR90 - ENT_DIR0] = at(1, 0);
	L.dir[ENT_DIR45 - ENT_DIR0] = at(2, 0);
	L.dir[ENT_DIR180 - ENT_DIR0] = at(0, 1);
	L.dir[ENT_DIR0 - ENT_DIR0] = at(2, 1);
	L.dir[ENT_DIR225 - ENT_DIR0] = at(0, 2);
	L.dir[ENT_DIR270 - ENT_DIR0] = at(1, 2);
	L.dir[ENT_DIR315 - ENT_DIR0] = at(2, 2);
	L.dir[ENT_DIRUP - ENT_DIR0] = at(3, 0);
	L.dir[ENT_DIRDOWN - ENT_DIR0] = at(3, 2);
	L.dir[ENT_DIRUP - ENT_DIR0].x += 8;	// a little apart from the directions
	L.dir[ENT_DIRDOWN - ENT_DIR0].x += 8;
	const int rx = L.dir[ENT_DIRUP - ENT_DIR0].x + cell + 12, rw = max(80, pad + width - rx);
	const int half = (rw - btnGap) / 2;
	L.addKey = { rx, ay, half, btnH };
	L.delKey = { rx + half + btnGap, ay, rw - half - btnGap, btnH };
	L.create = { rx, ay + btnH + btnGap, rw, 2 * btnH + btnGap };

	if (panel)
	{	// the ImGui panel draws all of it; only the GL preview and the Wad Files are windows of their own
		EntPanel_Place(clientRect, L);
		return;
	}

	// no panel (no GL for it): the Win32 controls as before
	auto place = [this](HWND wnd, const entBox_t &b) { if (wnd) MoveRect(wnd, b.x, b.y, b.w, b.h); };
	if (w_hwndFilter)
		place(w_hwndFilter, L.filter);
	if (w_hwndCategory)
		MoveWindow(w_hwndCategory, L.category.x, L.category.y, L.category.w, 300, TRUE);	// height includes the drop list
	place(w_hwndCtrls[ENT_CLASSLIST], L.classList);
	place(w_hwndSplit[2], L.splitV);
	place(g_ep.wnd, L.preview);
	if (g_ep.combo)
		MoveWindow(g_ep.combo, L.combo.x, L.combo.y, L.combo.w, 300, TRUE);
	place(w_hwndSplit[0], L.split0);
	place(w_hwndCtrls[ENT_COMMENT], L.comment);
	ShowWindow(w_hwndCtrls[ENT_COMMENT], L.commentShown ? SW_SHOWNA : SW_HIDE);
	place(w_hwndSplit[1], L.split1);
	place(w_hwndCtrls[ENT_PROPS], L.props);
	place(w_hwndDefaults, L.defaults);
	place(w_hwndCtrls[ENT_KEYLABEL], L.keyLabel);
	place(w_hwndCtrls[ENT_KEYFIELD], L.keyField);
	place(w_hwndCtrls[ENT_VALUELABEL], L.valueLabel);
	place(w_hwndCtrls[ENT_VALUEFIELD], L.valueField);
	if (g_choiceBtn)
		MoveWindow(g_choiceBtn, L.choice.x, L.choice.y, L.choice.w, L.choice.h, TRUE);
	if (w_hwndWads)
	{
		ShowWindow(w_hwndWads, L.wadsShown ? SW_SHOWNA : SW_HIDE);
		if (L.wadsShown)
			place(w_hwndWads, L.wads);
	}
	for (i = 0; i < EntClass::MAX_FLAGS; i++)
		if (L.flagShown[i])
			place(w_hwndCtrls[ENT_CHECK1 + i], L.flags[i]);
	for (i = 0; i < 10; i++)
		place(w_hwndCtrls[ENT_DIR0 + i], L.dir[i]);
	place(w_hwndCtrls[ENT_ADDPROP], L.addKey);
	place(w_hwndCtrls[ENT_DELPROP], L.delKey);
	ShowWindow(w_hwndCtrls[ENT_COLOR], SW_HIDE);	// colors are set with the swatch beside the value box
	ShowWindow(w_hwndCtrls[ENT_CREATE], SW_HIDE);	// entities come from a drag, a double click or the right-click menu

	if (dragging)
		RedrawWindow(w_hwndEntDialog, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN | RDW_UPDATENOW);
	if (open)
	{
		SendMessage(g_hwndEntity, WM_SETREDRAW, 1, 0);
		RedrawWindow(g_hwndEntity, NULL, NULL, RDW_ERASE | RDW_INVALIDATE | RDW_FRAME | RDW_ERASENOW | RDW_UPDATENOW | RDW_ALLCHILDREN);
	}
}




/*
========================================================================

	ENTITY EDITING OPS

========================================================================
*/

/*
===============
WndEntity::ApplyAngle
===============
*/
void WndEntity::ApplyAngle(int ang)
{
	char sz[8];
	sprintf(sz, "%d", ang);
	SetKeyValue("angle", sz);

	WndMain_UpdateWindows(W_CAMERA);
}

/*
===============
WndEntity::FlagChecked
===============
*/
void WndEntity::FlagChecked(int flag)
{
	if (flag < 1 || flag > EntClass::MAX_FLAGS)
		return;	// sanity check, no such flag

	bool on = !(SendMessage(w_hwndCtrls[ENT_CHECK1 + flag - 1], BM_GETCHECK, 0, 0) == BST_CHECKED);
	SendMessage(w_hwndCtrls[ENT_CHECK1 + flag - 1], BM_SETCHECK, on, 0);

	int f = 1 << (flag - 1);

	Entity *last;

	last = nullptr;
	CmdSetSpawnflag *cmd = new CmdSetSpawnflag(flag, on);
	for (Brush *b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = b->Next())
	{
		// skip entity brushes in sequence
		if (b->owner == last)
			continue;
		last = b->owner;
		cmd->AddEntity(last);
	}
	if (!g_cmdQueue.Complete(cmd)) return;

	WndMain_UpdateWindows(W_SCENE|W_ENTITY);
}

/*
===============
WndEntity::SetKeyValue
===============
*/
void WndEntity::SetKeyValue(const char* key, const char* value)
{
	if (PushLock_Blocks(key))
		return;
	Modify::SetKeyValue(key,value);
}

void WndEntity::SetKeyValue()
{
	char	key[1024];
	char	value[1024];

	// Get current selection text
	// FIXME: strip accidental whitespace padding
	SendMessage(w_hwndCtrls[ENT_KEYFIELD], WM_GETTEXT, sizeof(key) - 1, (LPARAM)key);
	SendMessage(w_hwndCtrls[ENT_VALUEFIELD], WM_GETTEXT, sizeof(value) - 1, (LPARAM)value);

	if (PushLock_Blocks(key))
		return;
	Modify::SetKeyValue(key, value);
}

/*
===============
WndEntity::WheelValue

step a numeric value with the mouse wheel and apply it. distances move between
multiples of the grid size, angles by 15, speeds by 10, anything else by 1
===============
*/
bool WndEntity::WheelValue(bool up)
{
	char	key[1024];
	char	value[1024];

	SendMessage(w_hwndCtrls[ENT_KEYFIELD], WM_GETTEXT, sizeof(key) - 1, (LPARAM)key);
	SendMessage(w_hwndCtrls[ENT_VALUEFIELD], WM_GETTEXT, sizeof(value) - 1, (LPARAM)value);

	if (!key[0] || !Selection::HasBrushes() || PushLock_Blocks(key, false))
		return false;

	// a key with choices steps through them
	if (const EntClass *pec = KeyClass())
	{
		const EntClass::KeyDef *kd = pec->FindKey(key);
		if (kd && !kd->choices.empty())
		{
			int at = -1, n = (int)kd->choices.size();
			for (int i = 0; i < n; i++)
				if (kd->choices[i].first == value)
					at = i;
			at = up ? min(n - 1, at + 1) : max(0, at < 0 ? 0 : at - 1);
			SendMessageA(w_hwndCtrls[ENT_VALUEFIELD], WM_SETTEXT, 0, (LPARAM)kd->choices[at].first.c_str());
			SetKeyValue();
			WndMain_UpdateWindows(W_CAMERA | W_ENTITY);
			return true;
		}
	}

	// only a single number
	char *end;
	const double now = strtod(value, &end);
	if (end == value || *end)
		return false;

	const std::string k = key;
	double step = 1;
	if (k == "height" || k == "lip")
		step = g_qeglobals.d_nGridSize;
	else if (k == "angle")
		step = 15;
	else if (k == "speed")
		step = 10;

	const double next = (up ? floor(now / step + 1e-6) + 1 : ceil(now / step - 1e-6) - 1) * step;
	snprintf(value, sizeof(value), "%g", next);

	Modify::SetKeyValue(key, value);

	// the refresh may have cleared the fields: put them back for the next notch
	SendMessage(w_hwndCtrls[ENT_KEYFIELD], WM_SETTEXT, 0, (LPARAM)key);
	SendMessage(w_hwndCtrls[ENT_VALUEFIELD], WM_SETTEXT, 0, (LPARAM)value);
	return true;
}

/*
===============
WndEntity::RemoveKeyValue
===============
*/
void WndEntity::RemoveKeyValue ()
{
	char	sz[4096];

	// Get current selection text
	SendMessage(w_hwndCtrls[ENT_KEYFIELD], WM_GETTEXT, sizeof(sz) - 1, (LPARAM)sz);	

	SetKeyValue(sz, "");
}

/*
===============
WndEntity::EditKeyValue
===============
*/
void WndEntity::EditKeyValue ()
{
	int		i;
	EntityView::entEpair_t* evep;

	// Get current selection
	i = SendMessage(w_hwndCtrls[ENT_PROPS], LB_GETCURSEL, 0, 0);

	if (i < 0)
		return;

	// lunaran - get kv from view instead of redigesting it out of the field text
	evep = (EntityView::entEpair_t*)SendMessage(w_hwndCtrls[ENT_PROPS], LB_GETITEMDATA, i, 0);
	if (!evep)
	{	// a default property: fill in the key and wait for a value
		char text[256] = "";
		SendMessageA(w_hwndCtrls[ENT_PROPS], LB_GETTEXT, i, (LPARAM)text);
		if (char *tab = strchr(text, '\t'))
			*tab = 0;
		SetWindowTextA(w_hwndCtrls[ENT_KEYFIELD], text);
		// the definition's default, if it gives one
		const EntClass::KeyDef *kd = KeyClass() ? KeyClass()->FindKey(text) : nullptr;
		SetWindowTextA(w_hwndCtrls[ENT_VALUEFIELD], kd ? kd->def.c_str() : "");
		SetFocus(w_hwndCtrls[ENT_VALUEFIELD]);
		UpdateKeyHelp();
		UpdateWadsShown();
		return;
	}
	SendMessage(w_hwndCtrls[ENT_KEYFIELD], WM_SETTEXT, 0, (LPARAM)evep->kv.GetKey().c_str());
	if (evep->mixed)
		SendMessage(w_hwndCtrls[ENT_VALUEFIELD], WM_SETTEXT, 0, (LPARAM)"");
	else
		SendMessage(w_hwndCtrls[ENT_VALUEFIELD], WM_SETTEXT, 0, (LPARAM)evep->kv.GetValue().c_str());
	UpdateKeyHelp();
	UpdateWadsShown();
}

/*
==============
WndEntity::UpdateKeyHelp

what the definitions say about the key in the key box (its label, default, help
and choices) goes above the class description, and the choices button shows
when the key has choices
==============
*/
void WndEntity::UpdateKeyHelp()
{
	char key[1024] = "";
	SendMessageA(w_hwndCtrls[ENT_KEYFIELD], WM_GETTEXT, sizeof(key) - 1, (LPARAM)key);
	const EntClass *pec = KeyClass();
	const EntClass::KeyDef *kd = pec && key[0] ? pec->FindKey(key) : nullptr;

	std::string text;
	if (kd)
	{
		text = kd->name;
		if (!kd->label.empty())
			text += " - " + kd->label;
		if (!kd->def.empty())
			text += " (default " + kd->def + ")";
		if (!kd->desc.empty())
			text += "\n" + kd->desc;
		for (auto &ch : kd->choices)
			text += "\n    " + ch.first + " = " + ch.second;
		text += "\n\n";
		Sys_TranslateString(text);	// line breaks the edit box understands
	}
	if (pec)
		text += pec->comments;
	SendMessageA(w_hwndCtrls[ENT_COMMENT], WM_SETTEXT, 0, (LPARAM)text.c_str());
	if (g_choiceBtn)
	{
		bool color = key[0] && Theme::IsColorKey(key);
		EntChoice_Show(color || (kd && !kd->choices.empty()) || (pec && TargetKey_Kind(key)));
		UpdateColorSwatch();
	}
}

/*
==============
WndEntity::UpdateColorSwatch

for a color key, the button beside the value box shows the value's color
(white when there is none) and opens the color picker
==============
*/
void WndEntity::UpdateColorSwatch()
{
	if (!g_choiceBtn)
		return;
	char key[1024] = "", value[1024] = "";
	SendMessageA(w_hwndCtrls[ENT_KEYFIELD], WM_GETTEXT, sizeof(key) - 1, (LPARAM)key);
	if (!key[0] || !Theme::IsColorKey(key))
	{
		if (GetPropA(g_choiceBtn, "EqdSwatch"))
		{
			RemovePropA(g_choiceBtn, "EqdSwatch");
			InvalidateRect(g_choiceBtn, NULL, TRUE);
		}
		return;
	}
	SendMessageA(w_hwndCtrls[ENT_VALUEFIELD], WM_GETTEXT, sizeof(value) - 1, (LPARAM)value);
	float c[3] = { 1, 1, 1 };
	if (sscanf(value, "%f %f %f", &c[0], &c[1], &c[2]) != 3)
		c[0] = c[1] = c[2] = 1;
	float mx = max(c[0], max(c[1], c[2]));
	float scale = mx > 1 ? 1.0f / 255 : 1.0f;	// 0-255 values work too
	int rgb[3];
	for (int i = 0; i < 3; i++)
	{
		float f = c[i] * scale;
		rgb[i] = (int)((f < 0 ? 0 : f > 1 ? 1 : f) * 255 + 0.5f);
	}
	SetPropA(g_choiceBtn, "EqdSwatch", (HANDLE)(INT_PTR)(RGB(rgb[0], rgb[1], rgb[2]) | 0x1000000));
	InvalidateRect(g_choiceBtn, NULL, TRUE);
}


/*
the choice and target dropdowns: popup menus drawn in the panel's font and colors
(the native menu uses the bigger system font)
*/
struct entMenuItem_t { std::string left, right; bool checked, grey, sep; };
static std::vector<entMenuItem_t> s_entMenu;

static LRESULT CALLBACK EntMenu_Proc(HWND wnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
	if (msg == WM_MEASUREITEM)
	{
		MEASUREITEMSTRUCT *mi = (MEASUREITEMSTRUCT*)lParam;
		if (mi->CtlType != ODT_MENU || mi->itemData >= s_entMenu.size())
			return FALSE;
		const entMenuItem_t &it = s_entMenu[mi->itemData];
		if (it.sep)
		{
			mi->itemWidth = 10;
			mi->itemHeight = 7;
			return TRUE;
		}
		HDC dc = GetDC(wnd);
		HGDIOBJ old = SelectObject(dc, Theme::UIFont());
		SIZE a = {}, b = {};
		GetTextExtentPoint32A(dc, it.left.c_str(), (int)it.left.size(), &a);
		if (!it.right.empty())
			GetTextExtentPoint32A(dc, it.right.c_str(), (int)it.right.size(), &b);
		SelectObject(dc, old);
		ReleaseDC(wnd, dc);
		// the menu adds a check column of its own: give back a little less
		mi->itemWidth = a.cx + (b.cx ? b.cx + 28 : 0) + 8;
		mi->itemHeight = max(20, (int)a.cy + 6);
		return TRUE;
	}
	if (msg == WM_DRAWITEM)
	{
		DRAWITEMSTRUCT *di = (DRAWITEMSTRUCT*)lParam;
		if (di->CtlType != ODT_MENU || di->itemData >= s_entMenu.size())
			return FALSE;
		const entMenuItem_t &it = s_entMenu[di->itemData];
		RECT r = di->rcItem;
		const bool hot = (di->itemState & ODS_SELECTED) && !it.grey;
		FillRect(di->hDC, &r, Theme::Brush(hot ? Theme::Hot : Theme::Panel));
		if (it.sep)
		{
			RECT l = { r.left + 6, (r.top + r.bottom) / 2, r.right - 6, (r.top + r.bottom) / 2 + 1 };
			FillRect(di->hDC, &l, Theme::Brush(Theme::Button));
			return TRUE;
		}
		HGDIOBJ old = SelectObject(di->hDC, Theme::UIFont());
		SetBkMode(di->hDC, TRANSPARENT);
		if (it.checked)
		{	// a small accent bar, like the selected key row
			RECT c = { r.left + 6, r.top + 4, r.left + 9, r.bottom - 4 };
			FillRect(di->hDC, &c, Theme::Brush(Theme::Accent));
		}
		SetTextColor(di->hDC, it.grey ? RGB(130, 130, 130) : Theme::Text);
		RECT t = { r.left + 18, r.top, r.right - 10, r.bottom };
		DrawTextA(di->hDC, it.left.c_str(), -1, &t, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
		if (!it.right.empty())
		{
			SetTextColor(di->hDC, RGB(140, 140, 140));
			DrawTextA(di->hDC, it.right.c_str(), -1, &t, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
		}
		SelectObject(di->hDC, old);
		return TRUE;
	}
	return DefWindowProcA(wnd, msg, wParam, lParam);
}

// turns every item owner-drawn and shows the menu; returns the picked id, 0 for none
static int EntMenu_Track(HMENU menu, int x, int y, HWND parent)
{
	static HWND owner;
	if (!owner)
	{
		WNDCLASSA wc = {};
		wc.lpfnWndProc = EntMenu_Proc;
		wc.hInstance = g_qeglobals.d_hInstance;
		wc.lpszClassName = "EqdEntMenu";
		RegisterClassA(&wc);
		owner = CreateWindowExA(0, "EqdEntMenu", "", WS_POPUP, 0, 0, 0, 0, parent, NULL, g_qeglobals.d_hInstance, NULL);
	}
	s_entMenu.clear();
	const int n = GetMenuItemCount(menu);
	for (int i = 0; i < n; i++)
	{
		char text[512] = "";
		MENUITEMINFOA mii = { sizeof(mii) };
		mii.fMask = MIIM_FTYPE | MIIM_STATE | MIIM_ID | MIIM_STRING;
		mii.dwTypeData = text;
		mii.cch = sizeof(text) - 1;
		GetMenuItemInfoA(menu, i, TRUE, &mii);
		entMenuItem_t it;
		it.sep = !!(mii.fType & MFT_SEPARATOR);
		it.checked = !!(mii.fState & MFS_CHECKED);
		it.grey = !!(mii.fState & MFS_GRAYED);
		std::string s(text);
		size_t tab = s.find('\t');
		it.left = s.substr(0, tab);
		if (tab != std::string::npos)
			it.right = s.substr(tab + 1);
		s_entMenu.push_back(it);
		mii.fMask = MIIM_FTYPE | MIIM_DATA;
		mii.fType = (mii.fType & ~MFT_STRING) | MFT_OWNERDRAW;
		mii.dwItemData = (ULONG_PTR)(s_entMenu.size() - 1);
		SetMenuItemInfoA(menu, i, TRUE, &mii);
	}
	MENUINFO mi = { sizeof(mi) };
	mi.fMask = MIM_BACKGROUND;
	mi.hbrBack = Theme::Brush(Theme::Panel);
	SetMenuInfo(menu, &mi);
	return TrackPopupMenu(menu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN, x, y, 0, owner, NULL);
}

/*
==============
WndEntity::ChoicePopup

the choices of the key in the key box, to pick one from
==============
*/
void WndEntity::ChoicePopup()
{
	char key[1024] = "", value[1024] = "";
	SendMessageA(w_hwndCtrls[ENT_KEYFIELD], WM_GETTEXT, sizeof(key) - 1, (LPARAM)key);
	SendMessageA(w_hwndCtrls[ENT_VALUEFIELD], WM_GETTEXT, sizeof(value) - 1, (LPARAM)value);
	if (key[0] && Theme::IsColorKey(key))
	{	// a color key: the same picker as the swatch in the key list
		if (Selection::HasBrushes())
			SelectEntityColor(key);
		return;
	}
	const EntClass *pec = KeyClass();
	const EntClass::KeyDef *kd = pec && key[0] ? pec->FindKey(key) : nullptr;
	if ((!kd || kd->choices.empty()) && !_stricmp(key, "angle") && Selection::HasBrushes())
	{	// no ImGui panel (it pops up its arrows instead): the directions as a menu
		static const int dirs[] = { 0, 45, 90, 135, 180, 225, 270, 315, -1, -2 };
		HMENU menu = CreatePopupMenu();
		for (int i = 0; i < 10; i++)
		{
			char label[16];
			if (dirs[i] < 0)
				strcpy(label, dirs[i] == -1 ? "Up" : "Down");
			else
				snprintf(label, sizeof(label), "%d", dirs[i]);
			AppendMenuA(menu, MF_STRING | (atoi(value) == dirs[i] && value[0] ? MF_CHECKED : 0), 1 + i, label);
		}
		POINT at = EntChoice_At();
		int pick = EntMenu_Track(menu, at.x, at.y, w_hwndEntDialog);
		DestroyMenu(menu);
		if (pick > 0)
			ApplyAngle(dirs[pick - 1]);
		return;
	}
	if ((!kd || kd->choices.empty()) && key[0] && TargetKey_Kind(key) && Selection::HasBrushes())
	{
		TargetPopup(key, value);
		return;
	}
	if (!kd || kd->choices.empty() || !Selection::HasBrushes())
		return;

	HMENU menu = CreatePopupMenu();
	for (size_t i = 0; i < kd->choices.size(); i++)
	{
		std::string label = kd->choices[i].first + "   " + kd->choices[i].second;
		UINT flags = MF_STRING | (kd->choices[i].first == value ? MF_CHECKED : 0);
		AppendMenuA(menu, flags, 1 + i, label.c_str());
	}
	POINT at = EntChoice_At();
	int pick = EntMenu_Track(menu, at.x, at.y, w_hwndEntDialog);
	DestroyMenu(menu);
	if (pick > 0)
	{
		SendMessageA(w_hwndCtrls[ENT_VALUEFIELD], WM_SETTEXT, 0, (LPARAM)kd->choices[pick - 1].first.c_str());
		SetKeyValue();
		WndMain_UpdateWindows(W_CAMERA | W_ENTITY);
	}
}

/*
==============
WndEntity::TargetPopup

for target keys: the targetnames in the map to point at, or a new name. for
targetname: a new unique name, the targets that no entity answers to yet, and
the names already in use (entities may share one)
==============
*/
void WndEntity::TargetPopup(const char *key, const char *value)
{
	std::vector<targetName_t> names, wanted;
	TargetKey_Collect(names, wanted);
	const std::string fresh = TargetKey_NewName();
	const bool isName = TargetKey_Kind(key) == 2;

	std::vector<std::string> picks;	// menu id - 1 -> value
	HMENU menu = CreatePopupMenu();
	auto item = [&](const std::string &v, const std::string &label, bool grey = false) {
		picks.push_back(v);
		UINT flags = MF_STRING | (v == value ? MF_CHECKED : 0) | (grey ? MF_GRAYED : 0);
		AppendMenuA(menu, flags, picks.size(), label.c_str());
	};
	auto heading = [&](const char *text) {
		if (GetMenuItemCount(menu) > 0)
			AppendMenuA(menu, MF_SEPARATOR, 0, NULL);
		AppendMenuA(menu, MF_STRING | MF_GRAYED, 0, text);
	};
	auto label = [](const targetName_t &t, const char *prefix) {
		return t.name + "\t" + prefix + t.cls;
	};

	if (isName)
	{
		item(fresh, "New name\t" + fresh);
		std::vector<targetName_t> open;
		for (auto &w : wanted)
		{
			bool named = false;
			for (auto &n : names)
				if (n.name == w.name)
					named = true;
			if (!named)
				open.push_back(w);
		}
		if (!open.empty())
		{
			heading("Targeted, no entity yet");
			for (auto &w : open)
				item(w.name, label(w, "from "));
		}
		if (!names.empty())
		{
			heading("In use");
			for (auto &n : names)
				item(n.name, label(n, ""));
		}
	}
	else
	{
		if (names.empty())
			AppendMenuA(menu, MF_STRING | MF_GRAYED, 0, "No targetnames in the map");
		for (auto &n : names)
			item(n.name, label(n, ""));
		AppendMenuA(menu, MF_SEPARATOR, 0, NULL);
		item(fresh, "New name\t" + fresh);
	}

	POINT at = EntChoice_At();
	int pick = EntMenu_Track(menu, at.x, at.y, w_hwndEntDialog);
	DestroyMenu(menu);
	if (pick > 0 && pick <= (int)picks.size())
	{
		SendMessageA(w_hwndCtrls[ENT_VALUEFIELD], WM_SETTEXT, 0, (LPARAM)picks[pick - 1].c_str());
		SetKeyValue();
		WndMain_UpdateWindows(W_CAMERA | W_ENTITY);
	}
}

/*
==============
WndEntity::CreateEntity

Creates a new entity based on the currently selected brush and entity type.
==============
*/
void WndEntity::CreateEntity()
{
	EntClass	*ec;
	int			i;
	HWND		hwnd;

	// find out what type of entity we are trying to create
	hwnd = w_hwndCtrls[ENT_CLASSLIST];
	i = SendMessage(w_hwndCtrls[ENT_CLASSLIST], LB_GETCURSEL, 0, 0);

	if (i < 0)
	{
		Theme::Message(g_hwndMain, "You must have a class selected to create an entity.", "SlipgateEd: Entity Creation Info", MB_OK | MB_ICONINFORMATION);
		return;
	}

	ec = (EntClass *)SendMessage(hwnd, LB_GETITEMDATA, i, 0);

	if (ec == EntClass::Worldspawn())
		return;	// just refuse silently here, they know what they did

	if (!Selection::HasBrushes())
	{	// nothing selected: a point entity where the middle of the 3D view looks, resting
		// on the surface there (like the right-click menu). brush classes need brushes
		if (!ec->IsPointClass())
		{
			WndMain_Status("Select brushes to make them this entity, or drag the class into a view", 0);
			return;
		}
		vec3 origin;
		RECT cr = {};
		if (g_wndCamera && g_wndCamera->wHwnd)
			GetClientRect(g_wndCamera->wHwnd, &cr);
		if (cr.right <= 0 || cr.bottom <= 0 || !WndCamera_DropOrigin(ec, cr.right / 2, cr.bottom / 2, origin))
			g_vCamera.GetAimPoint(origin);
		Selection::DeselectAll();
		g_brSelectedBrushes.mins = origin;	// Entity::Create reads the spot from here
		Entity::Create(ec);
		WndMain_UpdateWindows(W_SCENE | W_ENTITY);
	}
	else if (Selection::OnlyPointEntities() && ec->IsPointClass())
	{
		auto cmdSKV = new CmdSetKeyvalue("classname", ec->name.data());
		for (Brush* br = g_brSelectedBrushes.Next(); br != &g_brSelectedBrushes; br = br->Next())
			cmdSKV->AddEntity(br->owner);
		g_cmdQueue.Complete(cmdSKV);
	}
	else
	{
		Entity::Create(ec);
	}
}

/*
==============
WndEntity::RefreshKeyValues

Reset the key/value listbox and fill it with the kv pairs from the entity being edited
==============
*/
void WndEntity::RefreshKeyValues()
{
	RECT rc;
	char sz[4096];
	int nTabs[] = { 64 };	// sikk - Tab fix
	int ep;

	// keep the same key selected across the refill (so the Wad Files stay up while they edit the key)
	std::string selKey;
	int selRow = (int)SendMessage(w_hwndCtrls[ENT_PROPS], LB_GETCURSEL, 0, 0);
	if (selRow != LB_ERR && SendMessageA(w_hwndCtrls[ENT_PROPS], LB_GETTEXTLEN, selRow, 0) < (LRESULT)sizeof(sz))
	{
		SendMessageA(w_hwndCtrls[ENT_PROPS], LB_GETTEXT, selRow, (LPARAM)sz);
		if (char *tab = strchr(sz, '\t'))
			*tab = 0;
		selKey = sz;
	}
	auto reselect = [&]() {
		int n = (int)SendMessage(w_hwndCtrls[ENT_PROPS], LB_GETCOUNT, 0, 0);
		for (int r = 0; !selKey.empty() && r < n; r++)
		{
			EntityView::entEpair_t *row = (EntityView::entEpair_t*)SendMessage(w_hwndCtrls[ENT_PROPS], LB_GETITEMDATA, r, 0);
			if (row && row != (EntityView::entEpair_t*)LB_ERR && row->kv.GetKey() == selKey)
			{
				SendMessage(w_hwndCtrls[ENT_PROPS], LB_SETCURSEL, r, 0);
				break;
			}
		}
		UpdateWadsShown();
	};

	SendMessage(w_hwndCtrls[ENT_PROPS], LB_RESETCONTENT, 0, 0);

	// set key/value pair list
	GetWindowRect(w_hwndCtrls[ENT_PROPS], &rc);
	SendMessage(w_hwndCtrls[ENT_PROPS], LB_SETCOLUMNWIDTH, (rc.right - rc.left) / 2, 0);
	SendMessage(w_hwndCtrls[ENT_PROPS], LB_SETTABSTOPS, (WPARAM)1, (LPARAM)(LPINT)nTabs);	// sikk - Tab fix

	// Walk through list and add pairs
	ep = 0;
	for (auto pepIt = ev->ePairsFirst(); pepIt != ev->ePairsLast(); ++pepIt)
	{
		if (pepIt->mixed)
			sprintf(sz, "%s\t%s", pepIt->kv.GetKey().c_str(), mixedKVLabel);
		else
			sprintf(sz, "%s\t%s", pepIt->kv.GetKey().c_str(), pepIt->kv.GetValue().c_str());

		ep = SendMessage(w_hwndCtrls[ENT_PROPS], LB_ADDSTRING, 0, (LPARAM)sz);
		SendMessage(w_hwndCtrls[ENT_PROPS], LB_SETITEMDATA, ep, (LPARAM)&(*pepIt));	// lunaran - save the epair location too
		ep++;
	}

	// greyed rows for keys that could be set but aren't
	if (!ShowDefaultKeys() || !Selection::HasBrushes())
	{
		reselect();
		return;
	}
	std::vector<std::string> defKeys;
	const EntClass *pec = g_brSelectedBrushes.Next()->owner->eclass;
	{
		for (const EntClass::KeyDef &k : pec->keys)	// from the entity definitions
			defKeys.push_back(k.name);
		// plus the keys the stock game code reads (an .fgd often leaves out _color, angle...)
		for (const std::string &k : EntKeys_ForClass(std::string(pec->name)))
			if (std::find_if(defKeys.begin(), defKeys.end(), [&](const std::string &d) { return !_stricmp(d.c_str(), k.c_str()); }) == defKeys.end())
				defKeys.push_back(k);
	}
	for (const std::string &key : defKeys)
	{
		if (ev->FindKV(key.c_str()))
			continue;
		// the value the game uses when the key isn't set, greyed like the key
		std::string def;
		if (const EntClass::KeyDef *kd = pec->FindKey(key))
			def = kd->def;
		if (def.empty() && !_stricmp(key.c_str(), "lip"))	// stock door/button code, when the .fgd gives none
			def = !_stricmp(pec->name.c_str(), "func_button") ? "4" : "8";
		std::string row = key + "\t" + def;
		int i = (int)SendMessageA(w_hwndCtrls[ENT_PROPS], LB_ADDSTRING, 0, (LPARAM)row.c_str());
		SendMessage(w_hwndCtrls[ENT_PROPS], LB_SETITEMDATA, i, 0);
	}
	reselect();
}

/*
==============
WndEntity::FlagsFromEnt

Update the checkboxes to reflect the flag state of the entity
==============
*/
void WndEntity::FlagsFromEnt()
{
	for (int i = 0; i < EntClass::MAX_FLAGS; i++)
	{
		SendMessage(w_hwndCtrls[ENT_CHECK1 + i], BM_SETCHECK, ev->GetFlagState(i), 0);
	}
}

/*
==============
WndEntity::RefreshEditEntityFlags
==============
*/
/*
void WndEntity::RefreshEditEntityFlags(int inFlags, bool first)
{
	int f;

	for (int i = 0; i < MAX_FLAGS; i++)
	{
		if (g_nEditEntFlags[i] == BST_INDETERMINATE)
			continue;

		f = !!(inFlags & (1 << i));
		if (first)
		{
			g_nEditEntFlags[i] = f;
		}
		else if (f != g_nEditEntFlags[i])
		{
			g_nEditEntFlags[i] = BST_INDETERMINATE;
		}
	}
}
*/

/*
==============
WndEntity::RefreshEditEntity
==============
*/

/*
========================================================================

ADD ENTITY DIALOG

the dialog of the 2D views' right-click Create menus: the Entity panel's
class list (filter, category), 3D preview and description, with Add / Cancel.
the position comes from the click, so there is no dragging here
========================================================================
*/

struct entAddBoxes_t { entBox_t title, filter, cat, list, preview, anim, desc, add, cancel; };

#define EA_W	560		// client size
#define EA_H	380

static entAddBoxes_t EntAdd_Layout(int w, int h)
{
	const int m = 8, gap = 6, rowH = 22, btnW = 64, descH = 64, titleH = 18;
	entAddBoxes_t L;
	const int lw = max(150, min(230, w * 38 / 100));
	L.filter = entBox_t{ m, m, lw, rowH };
	L.cat = entBox_t{ m, m + rowH + gap, lw, rowH };
	const int top = m + 2 * (rowH + gap);
	L.list = entBox_t{ m, top, lw, max(40, h - m - top) };
	const int rx = m + lw + m, rw = max(60, w - rx - m);
	L.title = entBox_t{ rx, m, rw, titleH };
	const int btnY = h - m - rowH;
	L.desc = entBox_t{ rx, btnY - gap - descH, rw, descH };
	L.anim = entBox_t{ rx, L.desc.y - gap - rowH, rw, rowH };
	const int py = m + titleH + 2;
	L.preview = entBox_t{ rx, py, rw, max(40, L.anim.y - gap - py) };
	L.add = entBox_t{ rx + rw - 2 * btnW - gap, btnY, btnW, rowH };
	L.cancel = entBox_t{ rx + rw - btnW, btnY, btnW, rowH };
	return L;
}

class EntAddPanel : public ImGuiHost
{
public:
	EntAddPanel() { name = "EntAddPanel"; vbits = 0; minWidth = minHeight = 1; }
	void Initialize(HWND dlg_, bool point_, bool brush_, bool (*make_)(EntClass *))
	{
		dlg = dlg_;
		point = point_;
		brush = brush_;
		make = make_;
		Create();
		SetWindowLong(wHwnd, GWL_EXSTYLE, 0);
		SetWindowLong(wHwnd, GWL_STYLE, WS_CHILD | WS_CLIPSIBLINGS | WS_CLIPCHILDREN | WS_TABSTOP);
		SetParent(wHwnd, dlg);
		RECT c;
		GetClientRect(dlg, &c);
		SetWindowPos(wHwnd, HWND_BOTTOM, 0, 0, c.right, c.bottom, SWP_NOACTIVATE | SWP_FRAMECHANGED | SWP_SHOWWINDOW);
	}

protected:
	HWND dlg = NULL;
	bool point = true, brush = true;
	bool (*make)(EntClass *) = nullptr;
	std::vector<EntClass *> list;
	int sel = -1, cat = 0;
	char filter[64] = "";
	bool scroll = false, focusFilter = true, listDirty = true;
	std::vector<char> descBuf;
	EntClass *descFor = nullptr;
	std::vector<std::function<void()>> todo;

	// work for after the frame (windows and dialogs must not change while ImGui draws)
	void Later(std::function<void()> f)
	{
		todo.push_back(std::move(f));
		PostMessage(wHwnd, WM_APP + 7, 0, 0);
	}

	void Select(int i)
	{
		if (i < 0 || i >= (int)list.size())
			return;
		sel = i;
		scroll = true;
		EntClass *ec = list[i];
		Later([ec]() { EntPreview_Set(ec); });
	}

	void Refill()
	{
		EntClass *prev = (sel >= 0 && sel < (int)list.size()) ? list[sel] : nullptr;
		std::string f(filter);
		for (char &c : f)
			c = (char)tolower((unsigned char)c);
		list.clear();
		for (auto it = EntClass::cbegin(); it != EntClass::cend(); it++)
		{
			EntClass *pec = *it;
			if (pec->IsPointClass() ? !point : !brush)
				continue;
			std::string n(pec->name);
			if (!InEntCategory(n, cat))
				continue;
			if (!f.empty())
			{
				for (char &c : n)
					c = (char)tolower((unsigned char)c);
				if (n.find(f) == std::string::npos)
					continue;
			}
			list.push_back(pec);
		}
		std::sort(list.begin(), list.end(), [](const EntClass *a, const EntClass *b) { return _stricmp(a->name.c_str(), b->name.c_str()) < 0; });
		sel = -1;
		for (int i = 0; i < (int)list.size(); i++)
			if (list[i] == prev)
				sel = i;
		if (sel >= 0)
			scroll = true;
		else if (!list.empty())
			Select(0);
	}

	void Add()
	{
		if (sel < 0 || sel >= (int)list.size())
			return;
		EntClass *ec = list[sel];
		Later([this, ec]() {
			if (make && make(ec))
				EndDialog(dlg, 1);
		});
	}

	void Draw() override;
	int WindowProcedure(UINT uMsg, WPARAM wParam, LPARAM lParam) override
	{
		if (uMsg == WM_GETDLGCODE)
			return DLGC_WANTALLKEYS | DLGC_WANTCHARS | DLGC_WANTARROWS | DLGC_WANTTAB;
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
};

void EntAddPanel::Draw()
{
	ImGuiIO &io = ImGui::GetIO();
	const entAddBoxes_t L = EntAdd_Layout((int)io.DisplaySize.x, (int)io.DisplaySize.y);
	if (listDirty)
	{
		listDirty = false;
		Refill();
	}
	ImGui::SetNextWindowPos(ImVec2(0, 0));
	ImGui::SetNextWindowSize(io.DisplaySize);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
	ImGui::Begin("##entadd", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoMove
		| ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBringToFrontOnFocus);
	ImGui::PopStyleVar();
	ImGui::PushItemFlag(ImGuiItemFlags_NoTabStop, true);
	ImDrawList *dl = ImGui::GetWindowDrawList();
	const bool popupOpen = ImGui::IsPopupOpen((ImGuiID)0, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);

	// filter
	{
		const ImGuiID id = ImGui::GetID("##filter");
		const bool typing = ImGui::GetActiveID() == id, wasEmpty = !filter[0];
		if (focusFilter)
		{
			ImGui::SetKeyboardFocusHere();
			focusFilter = false;
		}
		ImGui::SetCursorPos(EntAt(L.filter));
		ImGui::SetNextItemWidth((float)L.filter.w);
		ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(24, EntPadY((float)L.filter.h)));
		if (ImGui::InputTextWithHint("##filter", "Filter entities...", filter, sizeof(filter), ImGuiInputTextFlags_EscapeClearsAll))
			listDirty = true;
		ImGui::PopStyleVar();
		const ImU32 ink = IM_COL32(150, 152, 155, 255);
		ImVec2 o = EntAt(L.filter, 4, floorf((L.filter.h - 16) * 0.5f));
		ImVec2 w0 = ImGui::GetWindowPos();
		o = ImVec2(o.x + w0.x, o.y + w0.y);
		dl->AddCircle(ImVec2(o.x + 6.5f, o.y + 6.5f), 4.4f, ink, 0, 1.6f);
		dl->AddLine(ImVec2(o.x + 9.8f, o.y + 9.8f), ImVec2(o.x + 13.4f, o.y + 13.4f), ink, 2.4f);

		// keys: arrows move the pick, Enter adds, Esc leaves (or clears the filter first)
		const int n = (int)list.size();
		if (!popupOpen && n)
		{
			if (ImGui::IsKeyPressed(ImGuiKey_DownArrow))
				Select(min(n - 1, max(0, sel) + (sel < 0 ? 0 : 1)));
			if (ImGui::IsKeyPressed(ImGuiKey_UpArrow))
				Select(max(0, sel - 1));
			if (ImGui::IsKeyPressed(ImGuiKey_PageDown))
				Select(min(n - 1, max(0, sel) + 10));
			if (ImGui::IsKeyPressed(ImGuiKey_PageUp))
				Select(max(0, sel - 10));
		}
		if (!popupOpen && (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false)))
			Add();
		if (!popupOpen && ImGui::IsKeyPressed(ImGuiKey_Escape, false) && !(typing && !wasEmpty))
			Later([this]() { EndDialog(dlg, 0); });
	}

	// category
	ImGui::SetCursorPos(EntAt(L.cat));
	ImGui::SetNextItemWidth((float)L.cat.w);
	ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(6, EntPadY((float)L.cat.h)));
	if (ImGui::BeginCombo("##cat", entCategories[cat]))
	{
		for (int i = 0; i < numEntCategories; i++)
			if (ImGui::Selectable(entCategories[i], i == cat) && i != cat)
			{
				cat = i;
				listDirty = true;
			}
		ImGui::EndCombo();
	}
	ImGui::PopStyleVar();

	// the classes
	{
		const float rh = ImGui::GetFontSize() + 4;
		ImGui::SetCursorPos(EntAt(L.list));
		ImGui::PushStyleColor(ImGuiCol_ChildBg, ImGui::GetStyleColorVec4(ImGuiCol_FrameBg));
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(1, 1));
		ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
		if (ImGui::BeginChild("##classes", ImVec2((float)L.list.w, (float)L.list.h), ImGuiChildFlags_Borders))
		{
			if (scroll && sel >= 0)
			{
				float top = sel * rh, view = ImGui::GetWindowHeight() - 2;
				if (top < ImGui::GetScrollY())
					ImGui::SetScrollY(top);
				else if (top + rh > ImGui::GetScrollY() + view)
					ImGui::SetScrollY(top + rh - view);
			}
			scroll = false;
			ImDrawList *cl = ImGui::GetWindowDrawList();
			const float w = ImGui::GetContentRegionAvail().x;
			ImGuiListClipper clip;
			clip.Begin((int)list.size(), rh);
			while (clip.Step())
				for (int i = clip.DisplayStart; i < clip.DisplayEnd; i++)
				{
					ImGui::PushID(i);
					ImVec2 p = ImGui::GetCursorScreenPos();
					ImGui::InvisibleButton("##row", ImVec2(max(1.0f, w), rh));
					const bool hov = ImGui::IsItemHovered();
					if (i == sel || hov)
						cl->AddRectFilled(p, ImVec2(p.x + w, p.y + rh), ImGui::GetColorU32(i == sel ? ImGuiCol_Header : ImGuiCol_HeaderHovered));
					if (i == sel)
						cl->AddRectFilled(p, ImVec2(p.x + 3, p.y + rh), EntCol(Theme::Accent));
					cl->AddText(ImVec2(p.x + 8, p.y + 2), ImGui::GetColorU32(ImGuiCol_Text), list[i]->name.c_str());
					if (hov && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
					{
						Select(i);
						if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
							Add();
					}
					ImGui::PopID();
				}
			clip.End();
		}
		ImGui::EndChild();
		ImGui::PopStyleVar(2);
		ImGui::PopStyleColor();
	}

	EntClass *cur = (sel >= 0 && sel < (int)list.size()) ? list[sel] : nullptr;

	// the class's name over its preview (the GL window over this panel)
	if (cur)
	{
		ImGui::SetCursorPos(EntAt(L.title, 2, 0));
		ImGui::PushStyleColor(ImGuiCol_Text, EntCol(Theme::Accent));
		ImGui::TextUnformatted(cur->name.c_str());
		ImGui::PopStyleColor();
	}

	// animation
	{
		const Models::animModel_t *m = g_ep.anim;
		const bool many = m && m->anims.size() > 1;
		std::string text = "No animation";
		if (m && !m->anims.empty())
		{
			const Models::anim_t &a = m->anims[min(g_ep.animIndex, (int)m->anims.size() - 1)];
			text = a.name + " (" + std::to_string(a.count) + ")";
		}
		ImGui::SetCursorPos(EntAt(L.anim));
		ImGui::SetNextItemWidth((float)L.anim.w);
		ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(6, EntPadY((float)L.anim.h)));
		ImGui::BeginDisabled(!many);
		if (ImGui::BeginCombo("##anim", text.c_str()))
		{
			for (int i = 0; i < (int)m->anims.size(); i++)
			{
				const Models::anim_t &a = m->anims[i];
				std::string label = a.name + " (" + std::to_string(a.count) + ")";
				if (ImGui::Selectable(label.c_str(), i == g_ep.animIndex))
				{
					g_ep.animIndex = i;
					g_ep.animStart = PanelTick();
					if (g_ep.wnd)
						InvalidateRect(g_ep.wnd, NULL, FALSE);
				}
			}
			ImGui::EndCombo();
		}
		ImGui::EndDisabled();
		ImGui::PopStyleVar();
	}

	// description
	{
		if (cur != descFor)
		{
			descFor = cur;
			std::string s = cur ? cur->comments : std::string();
			s.erase(std::remove(s.begin(), s.end(), '\r'), s.end());
			descBuf.assign(s.begin(), s.end());
			descBuf.push_back(0);
		}
		ImGui::SetCursorPos(EntAt(L.desc));
		ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(4, 3));
		ImGui::InputTextMultiline("##desc", descBuf.data(), descBuf.size(), ImVec2((float)L.desc.w, (float)L.desc.h),
			ImGuiInputTextFlags_ReadOnly | ImGuiInputTextFlags_WordWrap);
		ImGui::PopStyleVar();
	}

	// buttons
	ImGui::SetCursorPos(EntAt(L.add));
	ImGui::BeginDisabled(!cur);
	if (ImGui::Button("Add", ImVec2((float)L.add.w, (float)L.add.h)))
		Add();
	ImGui::EndDisabled();
	ImGui::SetCursorPos(EntAt(L.cancel));
	if (ImGui::Button("Cancel", ImVec2((float)L.cancel.w, (float)L.cancel.h)))
		Later([this]() { EndDialog(dlg, 0); });

	ImGui::PopItemFlag();
	ImGui::End();
}

static EntAddPanel *s_addPanel;
static bool (*s_addMake)(EntClass *);
static bool s_addPoint, s_addBrush;

static INT_PTR CALLBACK EntAddDlgProc(HWND dlg, UINT msg, WPARAM wParam, LPARAM lParam)
{
	INT_PTR themed;
	if (Theme::Dialog(dlg, msg, wParam, lParam, themed))
		return themed;
	switch (msg)
	{
	case WM_INITDIALOG:
	{
		const char *stage = "size";
		try
		{
			RECT rc = { 0, 0, EA_W, EA_H }, mr;
			AdjustWindowRectEx(&rc, GetWindowLong(dlg, GWL_STYLE), FALSE, GetWindowLong(dlg, GWL_EXSTYLE));
			const int w = rc.right - rc.left, h = rc.bottom - rc.top;
			GetWindowRect(g_hwndMain, &mr);
			SetWindowPos(dlg, NULL, mr.left + (mr.right - mr.left - w) / 2, mr.top + (mr.bottom - mr.top - h) / 2, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
			// the preview: the panel's own, made again for this window
			stage = "preview";
			EntPreview_Create(dlg);
			if (g_ep.combo)
				ShowWindow(g_ep.combo, SW_HIDE);	// the animation list is drawn by the panel
			const entAddBoxes_t L = EntAdd_Layout(EA_W, EA_H);
			if (g_ep.wnd)
				SetWindowPos(g_ep.wnd, NULL, L.preview.x, L.preview.y, L.preview.w, L.preview.h, SWP_NOZORDER | SWP_NOACTIVATE);
			stage = "panel";
			s_addPanel = new EntAddPanel();
			s_addPanel->Initialize(dlg, s_addPoint, s_addBrush, s_addMake);
			if (s_addPanel->wHwnd)
				SetFocus(s_addPanel->wHwnd);
			ShowWindow(dlg, SW_SHOW);
		}
		catch (...)
		{	// never leave the main window disabled behind a dialog that isn't there
			Log::Print(_S("Add Entity dialog failed at: %s\n") << stage);
			PostMessage(dlg, WM_CLOSE, 0, 0);
		}
		return FALSE;
	}
	case WM_CLOSE:
		EndDialog(dlg, 0);
		return TRUE;
	case WM_COMMAND:
		if (LOWORD(wParam) == IDCANCEL)
		{
			EndDialog(dlg, 0);
			return TRUE;
		}
		break;
	}
	return FALSE;
}

// make(class) creates it and says whether it went through; false leaves the dialog open
bool EntAddDlg_Run(bool point, bool brush, bool (*make)(EntClass *))
{
	s_addPoint = point;
	s_addBrush = brush;
	s_addMake = make;
	g_epSaved = g_ep;	// the Entity panel's preview state waits while this dialog has its own
	g_epSwapped = true;
	g_ep = decltype(g_ep)();
	g_ep.noDrag = true;
	INT_PTR r = DialogBox(g_qeglobals.d_hInstance, MAKEINTRESOURCE(IDD_CREATEENTITY), g_hwndMain, EntAddDlgProc);
	g_ep = g_epSaved;
	g_epSwapped = false;
	if (g_ep.wnd)
		InvalidateRect(g_ep.wnd, NULL, FALSE);
	delete s_addPanel;
	s_addPanel = nullptr;
	return r == 1;
}
