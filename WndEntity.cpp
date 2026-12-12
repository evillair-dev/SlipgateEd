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
#include "Models.h"
#include "surface.h"
#include <glm/gtc/matrix_transform.hpp>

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

// the class the key boxes talk about: the selected entity's, else the one picked in the list
static const EntClass *KeyClass()
{
	if (Selection::HasBrushes())
		return g_brSelectedBrushes.Next()->owner->eclass;
	return nullptr;
}

static bool ShowDefaultKeys()
{
	DWORD on = 0, size = sizeof(on);
	RegGetValueA(HKEY_CURRENT_USER, QE3_WIN_REGISTRY, "ShowDefaultKeys", RRF_RT_REG_DWORD, NULL, &on, &size);
	return on != 0;
}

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

void EntGhost_Draw3D()
{
	if (g_entDrag.ghostView < 0 || !g_entDrag.shape)	// shown in every view, wherever the cursor is
		return;
	const EntClass *ec = g_entDrag.shape;
	glPushAttrib(GL_ENABLE_BIT | GL_CURRENT_BIT | GL_COLOR_BUFFER_BIT | GL_LINE_BIT | GL_DEPTH_BUFFER_BIT | GL_POLYGON_BIT);
	glDisable(GL_CULL_FACE);
	glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
	glEnable(GL_DEPTH_TEST);
	glDepthFunc(GL_LEQUAL);
	{	// the model, a little dimmed
		Models::dim = 0.75f;
		bool textured = g_cfgUI.DrawMode == CD_TEXTURED;
		Models::Draw(g_project.basePath, ec->name, 0, g_map.world ? g_map.world->GetKeyValueInt("worldtype") : 0,
			g_entDrag.ghost, 0, ec->color, textured);
		Models::dim = 1.0f;
		glBindTexture(GL_TEXTURE_2D, 0);
	}
	glDisable(GL_TEXTURE_2D);
	EntGhost_Box(g_entDrag.ghost + ec->mins, g_entDrag.ghost + ec->maxs, ec->color, 0.22f, -1);
	glPopAttrib();
}

void EntGhost_Draw2D(int axis)
{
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

// the "trigger" texture: from the loaded wads, else the first wad in the
// project's wad folder that has it gets loaded (the map's wad key follows)
Texture *EntDrag_TriggerTex()
{
	auto loadedTex = []() -> Texture* {
		auto it = Textures::texMap.find("trigger");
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
				if (!_stricmp(lump.name, "trigger"))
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
	Log::Print(_S("Loaded %s for the trigger texture\n") << found);
	return loadedTex();
}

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
			if (Texture *t = EntDrag_TriggerTexOrWarn())
			{
				TexDef td;
				td.Set(t);
				Surface::SetTexdef(td, SFI_ALL & ~SFI_NAME);	// only the name changes
			}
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
has one, else a box in the class color. drag to turn it, wheel to zoom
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
	int dragging;			// 0, 1 turning, 2 panning
	POINT last;
	const Models::animModel_t *anim;	// the class's .mdl with all its frames, if it has one
	int animIndex;
	DWORD animStart;
	HWND combo;				// picks the animation
	bool hiddenForDrag;		// out of the way while a splitter is dragged
} g_ep;

#define EP_COMBO_H	24
#define EP_TIMER	1

// the animation list for the current class; idle-ish ones first choice
static void EntPreview_FillAnims()
{
	if (!g_ep.combo)
		return;
	SendMessage(g_ep.combo, CB_RESETCONTENT, 0, 0);
	g_ep.animIndex = 0;
	g_ep.animStart = GetTickCount();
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
		extern bool g_bAnimModels;
		float t = g_bAnimModels ? (GetTickCount() - g_ep.animStart) / 100.0f : 0.0f;	// View > Toggle > Animate Models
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
		EntPreview_Paint();
		EndPaint(wnd, &ps);
		return 0;
	}
	case WM_LBUTTONDOWN:
	case WM_RBUTTONDOWN:
	case WM_MBUTTONDOWN:
		g_ep.dragging = msg == WM_MBUTTONDOWN ? 2 : 1;
		g_ep.last = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
		SetCapture(wnd);
		return 0;
	case WM_MOUSEMOVE:
		if (g_ep.dragging && GetCapture() == wnd)
		{
			POINT p = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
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
		g_ep.dragging = 0;
		if (msg != WM_CAPTURECHANGED && GetCapture() == wnd)
			ReleaseCapture();
		return 0;
	case WM_TIMER:
		if (wParam == EP_TIMER && IsWindowVisible(wnd))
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
	wc.hCursor = LoadCursor(NULL, IDC_HAND);	// it can be grabbed: turned, or dragged out to a view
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
			g_ep.animStart = GetTickCount();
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
				CreateEntity();
				g_wndCamera->Focus();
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
		wnd = ChildWindowFromPoint(w_hwndEntDialog,point);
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

/*
===============
WndEntity::FillClassList
===============
*/
void WndEntity::FillClassList()
{
	int			iIndex;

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
		if (filter[0])
		{
			std::string name((*ecIt)->name);
			for (char &c : name)
				c = (char)tolower((unsigned char)c);
			if (name.find(filter) == std::string::npos)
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
}

void WndEntity::GetMapState(std::map<std::string, std::string> &kv)
{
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
				g_ep.animStart = GetTickCount();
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
		return kd && !kd->choices.empty();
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
		ShowWindow(g_choiceBtn, SW_HIDE);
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
	bool open = IsWindowVisible(g_hwndEntity) != 0;
	if (open)
		SendMessage(g_hwndEntity, WM_SETREDRAW, 0, 0);
	ev->Refresh();

	if (!Selection::HasBrushes())
	{
		SendMessage(w_hwndCtrls[ENT_COMMENT], WM_SETTEXT, 0, (LPARAM)"");
		SendMessage(w_hwndCtrls[ENT_CLASSLIST], LB_SETCURSEL, -1, 0);
		if (g_choiceBtn)
			ShowWindow(g_choiceBtn, SW_HIDE);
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
	const int pad = 4, row = 20, angleH = 70, bar = 8;
	int		i, x, y;
	int		width = max(64, (int)clientRect.right - 2 * pad);
	RECT	rectAngle = { pad, clientRect.bottom - angleH - pad, 300, angleH };	// right/bottom are sizes

	// WM_SETREDRAW TRUE would show a closed window, so only use it on an open one
	bool dragging = dragBar >= 0;
	bool open = !dragging && IsWindowVisible(g_hwndEntity) != 0;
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
		if (!dragging)
			ShowWindow(w_hwndCtrls[ENT_CHECK1 + i], used ? SW_SHOWNA : SW_HIDE);
		if (used)
			shown[numShown++] = i;
	}

	// top to bottom: class list, description, key/value table, entry boxes, flags, buttons
	int flagsH = (numShown + 1) / 2 * row;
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
	int avail = max(150, rectAngle.top - flagsH - 3 * row - 4 * pad - 2 * bar - (top - pad) - wadsH);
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

	// dragging a splitter only moves the three boxes; redrawing everything
	// else each step makes it stutter and flash
	if (dragging)
	{
		ShowWindow(w_hwndCtrls[ENT_COMMENT], commentH > 0 ? SW_SHOWNA : SW_HIDE);
		const HWND moved[5] = { w_hwndCtrls[ENT_CLASSLIST], w_hwndSplit[0], w_hwndCtrls[ENT_COMMENT],
			w_hwndSplit[1], w_hwndCtrls[ENT_PROPS] };
		const int height[5] = { listH, bar, commentH, bar, propsH };
		HDWP defer = BeginDeferWindowPos(8);
		y = top;
		for (i = 0; i < 5 && defer; i++)
		{
			defer = DeferWindowPos(defer, moved[i], NULL, pad, y, i ? width : classW, height[i], SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS);
			y += height[i];
		}
		if (defer && w_hwndSplit[2])
			defer = DeferWindowPos(defer, w_hwndSplit[2], NULL, pad + classW, top, bar, listH, SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS);
		if (defer && g_ep.wnd)
			defer = DeferWindowPos(defer, g_ep.wnd, NULL, pad + classW + bar, top, previewW, previewH, SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS);
		if (defer && g_ep.combo)
			defer = DeferWindowPos(defer, g_ep.combo, NULL, pad + classW + bar, top + comboY, previewW, 300, SWP_NOZORDER | SWP_NOACTIVATE);
		if (defer)
			EndDeferWindowPos(defer);
		if (dragBar == 1)
		{	// the preview didn't move: only the description and what's below it
			RECT below;
			GetClientRect(w_hwndEntDialog, &below);
			below.top = top + listH + bar;
			RedrawWindow(w_hwndEntDialog, &below, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN | RDW_UPDATENOW);
		}
		else
			RedrawWindow(w_hwndEntDialog, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN | RDW_UPDATENOW);
		return;
	}

	const int catW = min(100, width / 3);
	if (w_hwndFilter)
		MoveRect(w_hwndFilter, pad, pad, width - catW - pad, filterH);
	if (w_hwndCategory)
		MoveWindow(w_hwndCategory, pad + width - catW, pad, catW, 300, TRUE);	// height includes the drop list
	y = top;
	MoveRect(w_hwndCtrls[ENT_CLASSLIST], pad, y, classW, listH);
	if (w_hwndSplit[2])
		MoveRect(w_hwndSplit[2], pad + classW, y, bar, listH);
	if (g_ep.wnd)	// the preview, its animation picker under it
		MoveRect(g_ep.wnd, pad + classW + bar, y, previewW, previewH);
	if (g_ep.combo)
		MoveWindow(g_ep.combo, pad + classW + bar, y + comboY, previewW, 300, TRUE);
	if (w_hwndSplit[0])
		MoveRect(w_hwndSplit[0], pad, y + listH, width, bar);
	y += listH + bar;
	MoveRect(w_hwndCtrls[ENT_COMMENT], pad, y, width, commentH);
	ShowWindow(w_hwndCtrls[ENT_COMMENT], commentH > 0 ? SW_SHOWNA : SW_HIDE);
	if (w_hwndSplit[1])
		MoveRect(w_hwndSplit[1], pad, y + commentH, width, bar);
	y += commentH + bar;
	MoveRect(w_hwndCtrls[ENT_PROPS], pad, y, width, propsH);
	y += propsH + pad;
	MoveRect(w_hwndDefaults, pad, y, width, row);
	y += row + pad;

	MoveRect(w_hwndCtrls[ENT_KEYLABEL], pad, y + 3, 40, row - 3);
	const int choiceW = 26;	// room for the choices button
	MoveRect(w_hwndCtrls[ENT_KEYFIELD], pad + 44, y, width - 44, row);
	MoveRect(w_hwndCtrls[ENT_VALUELABEL], pad, y + row + 3, 40, row - 3);
	MoveRect(w_hwndCtrls[ENT_VALUEFIELD], pad + 44, y + row, width - 44 - choiceW, row);
	if (g_choiceBtn)
	{	// exactly the value box's top and bottom, sharing its right border
		RECT vr;
		GetWindowRect(w_hwndCtrls[ENT_VALUEFIELD], &vr);
		MapWindowPoints(NULL, w_hwndEntDialog, (POINT*)&vr, 2);
		MoveWindow(g_choiceBtn, vr.right - 1, vr.top, pad + width - vr.right + 1, vr.bottom - vr.top, TRUE);
	}
	y += 2 * row + pad;
	if (w_hwndWads)
	{
		ShowWindow(w_hwndWads, wadsShown ? SW_SHOWNA : SW_HIDE);
		if (wadsShown)
		{
			MoveRect(w_hwndWads, pad, y, width, wadsH - pad);
			y += wadsH;
		}
	}

	for (i = 0; i < numShown; i++)
		MoveRect(w_hwndCtrls[ENT_CHECK1 + shown[i]], pad + (i % 2) * (width / 2), y + (i / 2) * row, width / 2, row);

	x = rectAngle.right / 9;
	y = rectAngle.bottom / 3;
	MoveRect(w_hwndCtrls[ENT_DIR135], rectAngle.left, rectAngle.top, x, y);
	MoveRect(w_hwndCtrls[ENT_DIR90], rectAngle.left + x, rectAngle.top, x, y);
	MoveRect(w_hwndCtrls[ENT_DIR45], rectAngle.left + 2 * x, rectAngle.top, x, y);

	MoveRect(w_hwndCtrls[ENT_DIR180], rectAngle.left, rectAngle.top + y, x, y);
	MoveRect(w_hwndCtrls[ENT_DIR0], rectAngle.left + 2 * x, rectAngle.top + y, x, y);

	MoveRect(w_hwndCtrls[ENT_DIR225], rectAngle.left, rectAngle.top + 2 * y, x, y);
	MoveRect(w_hwndCtrls[ENT_DIR270], rectAngle.left + x, rectAngle.top + 2 * y, x, y);
	MoveRect(w_hwndCtrls[ENT_DIR315], rectAngle.left + 2 * x, rectAngle.top + 2 * y, x, y);

	MoveRect(w_hwndCtrls[ENT_DIRUP], rectAngle.left + 3.25 * x, rectAngle.top + 0.5 * y, x, y);
	MoveRect(w_hwndCtrls[ENT_DIRDOWN], rectAngle.left + 3.25 * x, rectAngle.top + 1.5 * y, x, y);

	// wide enough for the "Sel Color" label
	int keyX = rectAngle.left + 4.4 * x, keyW = 2.6 * x;
	MoveRect(w_hwndCtrls[ENT_ADDPROP], keyX, rectAngle.top, keyW, y);	// sikk - Entity Window Addition
	MoveRect(w_hwndCtrls[ENT_DELPROP], keyX, rectAngle.top + y, keyW, y);
	ShowWindow(w_hwndCtrls[ENT_COLOR], SW_HIDE);	// colors are set with the swatch beside the value box

	int createX = keyX + keyW + pad;
	int room = (int)clientRect.right - pad - createX;
	int createW = min(3 * x, room);
	createX += (room - createW) / 2;	// centered in the space left over
	MoveRect(w_hwndCtrls[ENT_CREATE], createX, rectAngle.top + y * 0.5, createW, y * 2);	// sikk - Entity Window Addition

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

	if (!key[0] || !Selection::HasBrushes())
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
		ShowWindow(g_choiceBtn, color || (kd && !kd->choices.empty()) ? SW_SHOWNA : SW_HIDE);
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
	if (!kd || kd->choices.empty() || !Selection::HasBrushes())
		return;

	HMENU menu = CreatePopupMenu();
	for (size_t i = 0; i < kd->choices.size(); i++)
	{
		std::string label = kd->choices[i].first + "   " + kd->choices[i].second;
		UINT flags = MF_STRING | (kd->choices[i].first == value ? MF_CHECKED : 0);
		AppendMenuA(menu, flags, 1 + i, label.c_str());
	}
	RECT r;
	GetWindowRect(g_choiceBtn, &r);
	int pick = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN, r.left, r.bottom, 0, w_hwndEntDialog, NULL);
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
		Theme::Message(g_hwndMain, "You must have a class selected to create an entity.", "eQuakEd: Entity Creation Info", MB_OK | MB_ICONINFORMATION);
		return;
	}

	ec = (EntClass *)SendMessage(hwnd, LB_GETITEMDATA, i, 0);

	if (ec == EntClass::Worldspawn())
		return;	// just refuse silently here, they know what they did

	if (!Selection::HasBrushes())
	{
		g_vCamera.GetAimPoint(g_brSelectedBrushes.mins);	// FIXME: dum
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
