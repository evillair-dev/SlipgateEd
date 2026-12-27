//==============================
//	WndCamera.c
//==============================

#include "pre.h"
#include "qe3.h"
#include "CameraView.h"
#include "CameraRenderer.h"
#include "WndCamera.h"
#include "Tool.h"
#include "select.h"
#include "ManipTool.h"
#include "map.h"
#include "entity.h"
#include "entclass.h"
#include "TextureTool.h"
#include "TextureView.h"
#include "CmdTextureApply.h"
#include "CmdTranslate.h"
#include "Repeat.h"
#include "CmdPaste.h"
#include "Theme.h"
#include "WndLevel.h"
#include "Groups.h"
extern bool g_bShowFaceGrid;
#include "Scatter.h"
#include "Bridge.h"
#include "Terrain.h"
#include "Curves.h"
#include "modify.h"
#include "Prefabs.h"
#include "Keys.h"
#include <algorithm>

HWND g_hwndCamera;

WndCamera::WndCamera() : cv(nullptr), cr(nullptr)
{
	name = "CameraWindow";
	vbits = W_CAMERA;
}

WndCamera::~WndCamera()
{
	delete r;
}

void WndCamera::Initialize()
{
	cv = &g_vCamera;
	v = cv;
	Create();
	cv->Init();

	SetTitle("Camera View");
	g_hwndCamera = wHwnd;

	cr = new CameraRenderer(*cv);
	r = cr;
}

int WndCamera::OnMessage(UINT uMsg, WPARAM wParam, LPARAM lParam)
{
	ManipTool::ImgFeed(wHwnd, uMsg, wParam, lParam);	// the 3D gizmo (ImGuizmo) sees the mouse first
	if (Tool::HandleInput3D(uMsg, wParam, lParam, *cv, *this))
	{
		if (uMsg > WM_MOUSEFIRST && uMsg <= WM_MOUSELAST)
			Focus();
		return 1;
	}

	return 1;
}

int WndCamera::OnResized()
{
	cv->Resize(clientRect.right, clientRect.bottom);
	return 0;
}

void WndCamera::Render()
{
	cr->Draw();
}

/*
================
WndCamera::RealtimeControl
================
*/
void WndCamera::RealtimeControl(float dtime)
{
	int		xl, xh;
	int		yl, yh;
	float	xf, yf;
	float	width, height;

	if (!(nCamButtonState & MK_RBUTTON))
		return;

	width = clientRect.right;
	height = clientRect.bottom;

	{
		float fwd, rt;
		fwd = 0;
		rt = 0;
		if (nCamButtonState & MK_SHIFT)	// orbiting
		{
			float yaw = 0;
			if (GetKeyState('D') < 0 || GetKeyState(VK_RIGHT) < 0) yaw -= 1;
			if (GetKeyState('A') < 0 || GetKeyState(VK_LEFT) < 0) yaw += 1;
			if (yaw)
				StartOrbit();
			if (yaw)
				cv->Orbit(0, yaw * dtime * (float)g_cfgEditor.CameraSpeed * 0.0625f);
		}
		else	// flying
		{
			if (GetKeyState('D') < 0 || GetKeyState(VK_RIGHT) < 0) rt += 1;
			if (GetKeyState('A') < 0 || GetKeyState(VK_LEFT) < 0) rt -= 1;
			//if (GetKeyState(VK_SHIFT) < 0) move *= 4.0f;
		}
		if (GetKeyState('W') < 0 || GetKeyState(VK_UP) < 0) fwd += 1;
		if (GetKeyState('S') < 0 || GetKeyState(VK_DOWN) < 0) fwd -= 1;
		if (!fwd && !rt)
			return;
		rClick = false;	// flying with the keys, not a click
		cv->Move(fwd * dtime * (float)g_cfgEditor.CameraSpeed, rt * dtime * (float)g_cfgEditor.CameraSpeed, 0);
	}

	WndMain_UpdateWindows(W_SCENE);
}

/*
================
WndCamera::StartOrbit

shift pressed partway through a drag: pivot on whatever is in the middle of the
view, not wherever the last orbit was
================
*/
void WndCamera::StartOrbit()
{
	if (orbiting)
		return;
	cv->SetOrbit((int)clientRect.right / 2, (int)clientRect.bottom / 2);
	orbiting = true;
}

/*
==============
WndCamera::MouseDown
==============
*/
void WndCamera::MouseDown(const int x, const int y, const int btndown, const int buttons)
{
	Sys_GetCursorPos(&cursorX, &cursorY);

	nCamButtonState = buttons;
	buttonX = x;
	buttonY = y;

	// a plain right-click (no drag, no keys) opens the context menu on release
	rClick = (btndown == MK_RBUTTON && buttons == MK_RBUTTON);
	rDownTick = GetTickCount();
	rTravel = 0;

	// look-at for starting the camera orbit
	if (btndown == MK_RBUTTON && buttons == (MK_RBUTTON | MK_SHIFT))
	{
		cv->SetOrbit(x, y);
		orbiting = true;
		WndMain_UpdateWindows(W_CAMERA);
	}
	else
		orbiting = false;
}

/*
==============
WndCamera::MouseUp
==============
*/
void WndCamera::MouseUp(const int x, const int y, const int btnup, const int buttons)
{
	//Drag_MouseUp();
	WndMain_UpdateWindows(W_SCENE);
	nCamButtonState = 0;
	orbiting = false;

	bool popup = rClick && btnup == MK_RBUTTON && !buttons && GetTickCount() - rDownTick < 400;
	rClick = false;
	if (popup)
		DoPopupMenu(x, y);
}

/*
==============
WndCamera::MouseMoved
==============
*/
void WndCamera::MouseMoved(const int x, const int y, const int buttons)
{
	std::string camstring;
	vec3		dir;
	trace_t		t;
	int			nx, ny;

	nCamButtonState = buttons;
	if (!(buttons & MK_SHIFT))
		orbiting = false;

	if (!buttons)
	{
		// calc ray direction
		cv->PointToRay(x, y, dir);
		t = Selection::TestRay(cv->GetOrigin(), dir, SF_CAMERA);

		if (t.brush)
		{
			vec3	size;
			size = t.brush->maxs - t.brush->mins;
			if (t.brush->owner->IsPoint())
				camstring = (_S("%s (%0)") << t.brush->owner->eclass->name << size).Emit();
			else
				camstring = (_S("%s (%0) %s") << t.brush->owner->eclass->name << size << t.face->texdef.Name()).Emit();
		}
		else
			camstring = "";

		WndMain_Status(camstring.data(), 0);

		return;
	}

	buttonX = x;
	buttonY = y;

	Sys_GetCursorPos(&nx, &ny);

	if (buttons & MK_RBUTTON)
	{
		int dX, dY;
		dX = nx - cursorX;
		dY = ny - cursorY;
		SetCursor(NULL); 

		// SetCursorPos below in a response to WM_MOUSEMOVE is bad because it generates WM_MOUSEMOVE,
		// so return early if the comparison is 0 to throw away the second WM_MOUSEMOVE
		if (!dX && !dY)
			return;
		rTravel += abs(dX) + abs(dY);
		if (rTravel > 4)
			rClick = false;
		else if (rClick)
		{	// a little jitter during a click shouldn't turn the camera
			Sys_SetCursorPos(cursorX, cursorY);
			return;
		}

		if (buttons == (MK_RBUTTON | MK_CONTROL) || (buttons == MK_RBUTTON && GetKeyState(VK_MENU) < 0))
		{	// pan in the view plane, scaled by camera speed (1024 = 1 unit per pixel)
			float ps = (float)g_cfgEditor.CameraSpeed / 1024.0f;
			cv->Strafe((int)glm::round(dX * ps), (int)glm::round(dY * ps));
		}
		else if (buttons == (MK_RBUTTON | MK_SHIFT))
		{
			StartOrbit();
			float s = 0.3f * g_cfgEditor.MouseSpeed * 0.01f;
			cv->Orbit(dX * s, dY * s);
		}
		else if (buttons == (MK_RBUTTON | MK_CONTROL | MK_SHIFT) ||
			buttons == MK_RBUTTON)
		{
			cv->FreeLook(dX,dY);
		}
		Sys_SetCursorPos(cursorX, cursorY);	// doing this in a response to WM_MOUSEMOVE is bad because it generates WM_MOUSEMOVE...
		WndMain_UpdateWindows(W_SCENE);
	}

	/*
	if (buttons & MK_LBUTTON)
	{
		if (GetKeyState(VK_MENU) < 0)
		{
			Sys_GetCursorPos(&x, &y);
			cursorX = x;
			cursorY = y;
		}
		else
		{
			Sys_GetCursorPos(&cursorX, &cursorY);
			WndMain_UpdateWindows(W_SCENE);
		}
	}
	*/
}

/*
==============
3D VIEW CONTEXT MENU

right-click without dragging: what's offered depends on what's under the
cursor (a face, a brush, nothing) and what's selected
==============
*/

enum {
	CTX_PASTEHERE = 49900,
	CTX_REVEALTEX,
	CTX_COPYTEXNAME,
	CTX_APPLYTEX,
	CTX_SELECTTEX,
	CTX_FINDREPLACETEX,
	CTX_CONNFACESTEX,
	CTX_CONNSURFACE,
	CTX_STARTHERE,
	CTX_POINTENT = 50000,	// + index into the class list
	CTX_BRUSHENT = 51000,
	CTX_ENTMAX = 999
};

// where something of this size should sit to rest on the clicked surface:
// moved out along the face normal, kept on the grid along the other axes
static vec3 Ctx_RestingCenter(const vec3 hit, const vec3 normal, const vec3 size)
{
	int axis = 0;
	for (int i = 1; i < 3; i++)
		if (fabs(normal[i]) > fabs(normal[axis]))
			axis = i;
	vec3 c = hit;
	vec3 snapped = pointOnGrid(hit);
	for (int i = 0; i < 3; i++)
		if (i != axis)
			c[i] = snapped[i];
	c[axis] += (normal[axis] > 0 ? 0.5f : -0.5f) * size[axis];
	return c;
}

static void Ctx_PasteHere(const vec3 hit, const vec3 normal, const std::string *text = nullptr)
{
	// only move what the paste itself added: if it fails, the old selection stays
	// selected and must not be touched
	CmdPaste *cmdP = text ? new CmdPaste(*text) : new CmdPaste();
	if (!g_cmdQueue.Complete(cmdP) || !Selection::HasBrushes())
	{
		Theme::Message(g_hwndMain, "Nothing on the clipboard to paste.", "Paste Here", MB_OK | MB_ICONINFORMATION);
		return;
	}
	// the cached bounds are only refreshed after the frame, so measure the pasted brushes now
	Selection::CalcBounds();
	vec3 mins, maxs;
	if (!Selection::GetBounds(mins, maxs))
		return;
	vec3 center = (mins + maxs) * 0.5f;
	vec3 to = Ctx_RestingCenter(hit, normal, maxs - mins);
	// keep the pasted brushes on the grid they came from
	vec3 delta = to - center;
	vec3 snapped = pointOnGrid(delta);
	int axis = 0;
	for (int i = 1; i < 3; i++)
		if (fabs(normal[i]) > fabs(normal[axis]))
			axis = i;
	for (int i = 0; i < 3; i++)
		if (i != axis)
			delta[i] = snapped[i];
	if (delta == vec3(0))
		return;
	CmdTranslate *cmd = new CmdTranslate();
	cmd->UseBrushes(&g_brSelectedBrushes);
	cmd->TextureLock(g_qeglobals.d_bTextureLock);
	cmd->Translate(delta, true);
	g_cmdQueue.Complete(cmd);
	WndMain_UpdateWindows(W_SCENE);
}

// a prefab from the Tools menu, at the centre of the 3D view
void WndCamera_PasteTextHere(const std::string &text, const vec3 hit, const vec3 normal)
{
	Ctx_PasteHere(hit, normal, &text);
}

// Paste at Pointer (Ctrl+Shift+V) over the 3D view
void WndCamera_PasteHere(const vec3 hit, const vec3 normal)
{
	Ctx_PasteHere(hit, normal);
}

static vec3 Ctx_PointEntityOrigin(const EntClass *ec, const vec3 hit, const vec3 normal, bool haveHit)
{
	if (haveHit)
		return Ctx_RestingCenter(hit, normal, ec->maxs - ec->mins) - (ec->mins + ec->maxs) * 0.5f;
	return pointOnGrid(g_vCamera.GetOrigin());
}

static void Ctx_CreatePointEntity(EntClass *ec, const vec3 hit, const vec3 normal, bool haveHit)
{
	vec3 origin = Ctx_PointEntityOrigin(ec, hit, normal, haveHit);
	Selection::DeselectAll();
	g_brSelectedBrushes.mins = origin;	// Entity::Create reads the spot from here
	Entity::Create(ec);
	WndMain_UpdateWindows(W_SCENE | W_ENTITY);
}

/*
============
WndCamera_DropEntity

an entity class dropped from the Entities tab: set against the surface under
the cursor, like Create Entity in the right-click menu
============
*/
bool WndCamera_DropOrigin(const EntClass *ec, int x, int y, vec3 &origin)
{
	if (!ec || !ec->IsPointClass() || ec == EntClass::Worldspawn() || !g_wndCamera)
		return false;
	CameraView *cv = g_wndCamera->cv;
	vec3 dir;
	cv->PointToRay(x, y, dir);
	trace_t t = Selection::TestRay(cv->GetOrigin(), dir, SF_NOFIXEDSIZE | SF_CAMERA);
	bool haveHit = t.brush && t.face;
	vec3 hit = haveHit ? cv->GetOrigin() + dir * t.dist : vec3(0);
	vec3 normal = haveHit ? vec3(t.face->plane.normal) : vec3(0, 0, 1);
	origin = Ctx_PointEntityOrigin(ec, hit, normal, haveHit);
	return true;
}

void WndCamera_DropEntity(EntClass *ec, int x, int y)
{
	vec3 origin;
	if (!WndCamera_DropOrigin(ec, x, y, origin))
		return;
	Selection::DeselectAll();
	g_brSelectedBrushes.mins = origin;	// Entity::Create reads the spot from here
	Entity::Create(ec);
	WndMain_UpdateWindows(W_SCENE | W_ENTITY);
}

void WndMain_StartFromHere(vec3 org, float yaw);	// WndMain_Menu.cpp: Build::StartFromHere

static void Ctx_CopyText(const std::string &text)
{
	if (!OpenClipboard(g_hwndMain))
		return;
	EmptyClipboard();
	HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, text.size() + 1);
	if (mem)
	{
		memcpy(GlobalLock(mem), text.c_str(), text.size() + 1);
		GlobalUnlock(mem);
		SetClipboardData(CF_TEXT, mem);
	}
	CloseClipboard();
}

// entity classes grouped by their prefix (func_, info_, light...) as submenus
static HMENU Ctx_EntityMenu(bool point, int baseId, std::vector<EntClass*> &classes)
{
	std::vector<std::pair<std::string, HMENU>> groups;
	HMENU menu = CreatePopupMenu();
	for (auto it = EntClass::cbegin(); it != EntClass::cend(); ++it)
	{
		EntClass *ec = *it;
		if (ec->IsPointClass() != point || ec == EntClass::Worldspawn() || ec->name == "worldspawn")
			continue;
		if ((int)classes.size() >= CTX_ENTMAX)
			break;
		size_t us = ec->name.find('_');
		std::string group = us == std::string::npos ? "other" : ec->name.substr(0, us);
		HMENU sub = NULL;
		for (auto &g : groups)
			if (g.first == group)
				sub = g.second;
		if (!sub)
		{
			sub = CreatePopupMenu();
			groups.push_back({ group, sub });
		}
		AppendMenuA(sub, MF_STRING, baseId + classes.size(), ec->name.c_str());
		classes.push_back(ec);
	}
	std::sort(groups.begin(), groups.end(), [](const std::pair<std::string, HMENU> &a, const std::pair<std::string, HMENU> &b) {
		if ((a.first == "other") != (b.first == "other"))
			return b.first == "other";
		return a.first < b.first;
	});
	for (auto &g : groups)
		AppendMenuA(menu, MF_POPUP, (UINT_PTR)g.second, g.first.c_str());
	return menu;
}

void WndCamera::DoPopupMenu(int x, int y)
{
	vec3 dir;
	cv->PointToRay(x, y, dir);
	trace_t t = Selection::TestRay(cv->GetOrigin(), dir, SF_NOFIXEDSIZE | SF_CAMERA);
	bool haveHit = t.brush && t.face;
	vec3 hit = haveHit ? cv->GetOrigin() + dir * t.dist : vec3(0);
	vec3 normal = haveHit ? vec3(t.face->plane.normal) : vec3(0, 0, 1);

	bool sel = Selection::HasBrushes() || Selection::NumFaces() > 0;
	bool brushes = Selection::HasBrushes();
	bool worldOnly = brushes && Selection::OnlyWorldBrushes();
	bool pointOnly = brushes && Selection::OnlyPointEntities();
	bool clip = IsClipboardFormatAvailable(CF_TEXT) != 0;
	auto on = [](bool b) { return (UINT)(MF_STRING | (b ? MF_ENABLED : MF_GRAYED)); };

	HMENU menu = CreatePopupMenu();
	AppendMenuA(menu, on(brushes), ID_EDIT_CUT, "Cut\tCtrl+X");
	AppendMenuA(menu, on(brushes), ID_EDIT_COPY, "Copy\tCtrl+C");
	AppendMenuA(menu, on(clip), ID_EDIT_PASTE, "Paste\tCtrl+V");
	AppendMenuA(menu, on(clip && haveHit), CTX_PASTEHERE, "Paste Here");
	AppendMenuA(menu, MF_POPUP, (UINT_PTR)Prefabs::BuildMenu(), "Prefabs");
	AppendMenuA(menu, on(brushes), ID_SELECTION_DELETE, "Delete\tDel");
	AppendMenuA(menu, MF_SEPARATOR, 0, NULL);
	{	// groups in one submenu, like Texture
		HMENU grpMenu = CreatePopupMenu();
		AppendMenuA(grpMenu, on(Groups::CanGroup()), ID_SELECTION_GROUP, "Group Selected Objects\tCtrl+G");
		AppendMenuA(grpMenu, on(Groups::CanUngroup()), ID_SELECTION_UNGROUP, "Ungroup Selected Objects\tCtrl+Shift+G");
		AppendMenuA(grpMenu, on(Groups::CanMerge()), ID_SELECTION_MERGEGROUPS, "Merge Groups");
		AppendMenuA(grpMenu, on(Groups::CanRename()), ID_SELECTION_RENAMEGROUPS, "Rename Selected Groups\tCtrl+Alt+G");
		AppendMenuA(menu, MF_POPUP, (UINT_PTR)grpMenu, "Group");
	}
	AppendMenuA(menu, MF_SEPARATOR, 0, NULL);
	HMENU selMenu = CreatePopupMenu();
	AppendMenuA(selMenu, MF_STRING, ID_SELECTION_SELECTALL, "Select All\tCtrl+A");
	AppendMenuA(selMenu, on(sel), ID_SELECTION_INVERT, "Invert Selection\tI");
	AppendMenuA(selMenu, on(sel), ID_SELECTION_DESELECT, "Deselect\tEsc");
	AppendMenuA(selMenu, MF_SEPARATOR, 0, NULL);
	AppendMenuA(selMenu, on(brushes), ID_SELECTION_SELECTTOUCHING, "Touching\tAlt+T");
	AppendMenuA(selMenu, on(brushes), ID_SELECTION_SELECTINSIDE, "Inside\tAlt+I");
	AppendMenuA(selMenu, on(brushes), ID_SELECTION_SELECTALLTYPE, "All of Type\tCtrl+Shift+A");
	AppendMenuA(selMenu, on(brushes && !worldOnly), ID_SELECTION_SELECTCONNECTED, "Connected\tCtrl+Shift+E");
	AppendMenuA(menu, MF_POPUP, (UINT_PTR)selMenu, "Select");

	// everything about textures in one place: the face under the cursor first, then the selection
	std::string texName;
	{
		HMENU texMenu = CreatePopupMenu();
		const bool faceSel = Selection::NumFaces() > 0;
		if (haveHit)
		{
			texName = t.face->texdef.Name();
			std::string shown = texName.size() > 32 ? texName.substr(0, 32) + "..." : texName;
			for (size_t i = 0; (i = shown.find('&', i)) != std::string::npos; i += 2)
				shown.insert(i, "&");	// & would underline the next letter
			bool entTex = !texName.empty() && texName[0] == '#';
			AppendMenuA(texMenu, on(!entTex), CTX_REVEALTEX, ("Reveal " + shown + " in Texture Browser").c_str());
			AppendMenuA(texMenu, MF_STRING, CTX_COPYTEXNAME, "Copy Texture Name");
			AppendMenuA(texMenu, MF_STRING, CTX_APPLYTEX, "Apply Current Texture Here");
			AppendMenuA(texMenu, MF_SEPARATOR, 0, NULL);
			AppendMenuA(texMenu, on(!entTex), CTX_SELECTTEX, ("Select Faces Using " + shown).c_str());
			AppendMenuA(texMenu, MF_STRING, CTX_CONNFACESTEX, ("Select Connected Faces (Same Texture)" + Keys::Tab(ID_SELECTION_CONNECTEDFACESTEX)).c_str());
			AppendMenuA(texMenu, MF_STRING, CTX_CONNSURFACE, "Select Connected Surface");
		}
		else
		{	// nothing under the cursor: the same, from the selection
			AppendMenuA(texMenu, on(sel), ID_SELECTION_SELECTMATCHINGTEXTURES, "Select Matching Textures\tCtrl+T");
			AppendMenuA(texMenu, on(faceSel), ID_SELECTION_CONNECTEDFACESTEX, "Select Connected Faces (Same Texture)\tCtrl+Shift+T");
			AppendMenuA(texMenu, on(faceSel), ID_SELECTION_CONNECTEDSURFACE, "Select Connected Surface");
		}
		AppendMenuA(texMenu, on(faceSel), ID_SELECTION_GROWFACES, "Grow Face Selection\t= (Shift: any texture)");
		AppendMenuA(texMenu, on(faceSel), ID_SELECTION_SHRINKFACES, "Shrink Face Selection\t- (Shift: any texture)");
		AppendMenuA(texMenu, on(faceSel), ID_SELECTION_SIMILAR_TEX, "Select Similar: Same Texture");
		AppendMenuA(texMenu, on(faceSel), ID_SELECTION_SIMILAR_FACING, "Select Similar: Same Facing");
		AppendMenuA(texMenu, on(faceSel), ID_SELECTION_SIMILAR_SIZE, "Select Similar: Same Size");
		AppendMenuA(texMenu, on(faceSel), ID_SELECTION_SIMILAR_TEXFACING, "Select Similar: Texture + Facing");
		AppendMenuA(texMenu, MF_SEPARATOR, 0, NULL);
		if (haveHit && !(texName.size() && texName[0] == '#'))
		{
			std::string shown = texName.size() > 32 ? texName.substr(0, 32) + "..." : texName;
			for (size_t i = 0; (i = shown.find('&', i)) != std::string::npos; i += 2)
				shown.insert(i, "&");
			AppendMenuA(texMenu, MF_STRING, CTX_FINDREPLACETEX, ("Find / Replace " + shown + "..." + Keys::Tab(ID_TEXTURES_REPLACEALL)).c_str());
		}
		else
			AppendMenuA(texMenu, MF_STRING, ID_TEXTURES_REPLACEALL, "Find / Replace...\tCtrl+R");
		AppendMenuA(texMenu, MF_STRING, ID_TEXTURES_INSPECTOR, "Surface Inspector\tS");
		AppendMenuA(menu, MF_POPUP, (UINT_PTR)texMenu, "Texture");
	}
	AppendMenuA(menu, MF_SEPARATOR, 0, NULL);
	{
		HMENU visMenu = CreatePopupMenu();
		AppendMenuA(visMenu, on(brushes), ID_VIEW_HIDESHOW_HIDESELECTED, "Hide Selected\tH");
		AppendMenuA(visMenu, on(brushes), ID_VIEW_HIDESHOW_HIDEUNSELECTED, "Hide Unselected\tShift+H");
		AppendMenuA(visMenu, MF_STRING, ID_VIEW_HIDESHOW_SHOWHIDDEN, "Show Hidden\tCtrl+H");
		AppendMenuA(menu, MF_POPUP, (UINT_PTR)visMenu, "Visibility");
		if (brushes && !pointOnly)
		{
			HMENU csgMenu = CreatePopupMenu();
			AppendMenuA(csgMenu, MF_STRING, ID_SELECTION_CSGHOLLOW, "Hollow\tAlt+H");
			AppendMenuA(csgMenu, MF_STRING, ID_SELECTION_CSGHOLLOWNOOVERLAP, "Hollow (No Overlap)\tAlt+Shift+H");
			AppendMenuA(csgMenu, MF_STRING, ID_SELECTION_CSGROOM, "Make Room");
			AppendMenuA(csgMenu, MF_STRING, ID_SELECTION_CSGSUBTRACT, "Subtract\tAlt+S");
			AppendMenuA(csgMenu, on(Selection::NumBrushes() > 1), ID_SELECTION_CSGMERGE, "Merge\tM");
			AppendMenuA(csgMenu, on(Selection::NumBrushes() > 1), ID_SELECTION_CSGINTERSECT, "Intersect");
			AppendMenuA(menu, MF_POPUP, (UINT_PTR)csgMenu, "CSG");
		}
		HMENU convMenu = CreatePopupMenu();
		AppendMenuA(convMenu, MF_STRING, ID_CONVERT_TRIGGER, "Trigger Texture\tRMB icon");
		AppendMenuA(convMenu, MF_STRING, ID_CONVERT_CLIP, "Clip Texture\tRMB icon");
		AppendMenuA(convMenu, MF_STRING, ID_CONVERT_HINT, "Hint Texture\tRMB icon");
		AppendMenuA(convMenu, MF_STRING, ID_CONVERT_SKIP, "Skip Texture\tRMB icon");
		AppendMenuA(convMenu, MF_SEPARATOR, 0, NULL);
		AppendMenuA(convMenu, MF_STRING, ID_CONVERT_DETAIL, "func_detail\tRMB icon");
		AppendMenuA(convMenu, MF_STRING, ID_CONVERT_GROUP, "func_group\tCtrl+Shift+RMB detail icon");
		AppendMenuA(convMenu, MF_STRING, ID_CONVERT_WORLD, "worldspawn");
		Modify::UpdateConvertMenu(convMenu);
		AppendMenuA(menu, MF_POPUP, (UINT_PTR)convMenu, "Convert To");
		HMENU toolMenu = CreatePopupMenu();
		AppendMenuA(toolMenu, MF_STRING | (g_bShowFaceGrid ? MF_CHECKED : 0), ID_VIEW_SHOWFACEGRID, "Grid on Faces\tShift+G");
		AppendMenuA(toolMenu, MF_STRING | (g_cfgUI.HideOccluded ? MF_CHECKED : 0), ID_VIEW_HIDEOCCLUDED, "Hide Hidden Handles in Vertex Mode\tCtrl+Alt+H");
		AppendMenuA(toolMenu, on(brushes && !worldOnly && !pointOnly), ID_SELECTION_DROPLIFT, "Drop Lift to Floor\tCtrl+Shift+D");
		WndLevel_AddToLayerMenu(toolMenu, brushes ? 0 : MF_GRAYED);
		AppendMenuA(menu, MF_POPUP, (UINT_PTR)toolMenu, "Tools");
	}
	AppendMenuA(menu, MF_SEPARATOR, 0, NULL);
	AppendMenuA(menu, on(brushes), ID_SELECTION_CLONE, "Clone\tSpace");
	AppendMenuA(menu, on(brushes && Repeat::Can()), ID_SELECTION_REPEAT, "Repeat Transform\tCtrl+D");
	AppendMenuA(menu, on(brushes), ID_SELECTION_DROPTOFLOOR, "Drop to Floor\tShift+D");
	AppendMenuA(menu, on(brushes && !pointOnly), ID_SELECTION_SNAPTOGRID, "Snap to Grid\tAlt+G");

	{	// same items as Tools > Array and Tools > Generate
		AppendMenuA(menu, MF_SEPARATOR, 0, NULL);
		HMENU arrMenu = CreatePopupMenu();
		AppendMenuA(arrMenu, on(Selection::g_selMode == sel_brush && brushes), ID_SELECTION_ARRAY, "Clone Array...\tShift+Space");
		AppendMenuA(arrMenu, on(Scatter::CanOpen()), ID_ARRAY_SCATTER, "Random Scatter...");
		AppendMenuA(arrMenu, on(Bridge::CanOpen()), ID_GENERATE_BRIDGE, "Bridge...");
		AppendMenuA(arrMenu, on(Bridge::CanOpen()), ID_ARRAY_BRIDGE, "Arch Bridge...");
		AppendMenuA(menu, MF_POPUP, (UINT_PTR)arrMenu, "Array");
		HMENU genMenu = CreatePopupMenu();
		AppendMenuA(genMenu, MF_STRING, ID_PRIMITIVES_TELEPORTER, "Teleporter");
		AppendMenuA(genMenu, MF_STRING, ID_GENERATE_JUMPPAD, "Jumppad");
		AppendMenuA(genMenu, on(Modify::CanInsertWeaponSpawnpad()), ID_GENERATE_WEAPONPAD, "Weapon Spawnpad");
		AppendMenuA(genMenu, MF_SEPARATOR, 0, NULL);
		AppendMenuA(genMenu, MF_STRING, ID_GENERATE_DOOR, "Door");
		AppendMenuA(genMenu, MF_STRING, ID_GENERATE_BUTTONDOOR, "Button Door");
		AppendMenuA(genMenu, MF_STRING, ID_GENERATE_SECRETDOOR, "Secret Door");
		AppendMenuA(genMenu, MF_STRING, ID_GENERATE_LIFT, "Lift");
		AppendMenuA(genMenu, MF_STRING, ID_GENERATE_MOVINGPLAT, "Moving Platform");
		AppendMenuA(genMenu, MF_SEPARATOR, 0, NULL);
		AppendMenuA(genMenu, on(Curves::CanOpen() && !Curves::active), ID_GENERATE_PIPE, "Pipe...");
		AppendMenuA(genMenu, on(Terrain::CanOpen() || Terrain::active), ID_GENERATE_TERRAIN, "Terrain... (experimental)");
		AppendMenuA(menu, MF_POPUP, (UINT_PTR)genMenu, "Generate");
	}

	// entities
	std::vector<EntClass*> pointClasses, brushClasses;
	AppendMenuA(menu, MF_SEPARATOR, 0, NULL);
	AppendMenuA(menu, MF_POPUP, (UINT_PTR)Ctx_EntityMenu(true, CTX_POINTENT, pointClasses), "Create Point Entity");
	HMENU brushEnts = Ctx_EntityMenu(false, CTX_BRUSHENT, brushClasses);
	AppendMenuA(menu, MF_POPUP | (worldOnly ? 0 : MF_GRAYED), (UINT_PTR)brushEnts, "Create Brush Entity");
	if (brushes && !worldOnly)
	{
		AppendMenuA(menu, on(Selection::NumBrushes() > 1), ID_SELECTION_CONNECT, "Connect Entities\tCtrl+K");
		AppendMenuA(menu, on(!pointOnly), ID_SELECTION_UNGROUPENTITY, "Move to World\tCtrl+U");
	}
	AppendMenuA(menu, on(sel), ID_VIEW_ENTITY, "Entity Properties\tN");
	AppendMenuA(menu, MF_SEPARATOR, 0, NULL);
	AppendMenuA(menu, MF_STRING, CTX_STARTHERE, "Start from Here");

	Keys::LabelMenu(menu, false);
	POINT pt;
	GetCursorPos(&pt);
	int cmd = TrackPopupMenu(menu, TPM_LEFTALIGN | TPM_NONOTIFY | TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, wHwnd, NULL);
	DestroyMenu(menu);	// takes the submenus with it
	if (!cmd)
		return;

	if (Prefabs::IsCmd(cmd))
	{
		std::string text;
		if (!Prefabs::Run(cmd, &text))
		{
			vec3 at = hit, up = normal;
			if (!haveHit)
			{	// nothing under the cursor: out in front of the camera, resting on nothing
				vec3 R, U, F;
				g_vCamera.GetBasis(R, U, F);
				at = g_vCamera.GetOrigin() + F * 256.0f;
				up = vec3(0, 0, 1);
			}
			Ctx_PasteHere(at, up, &text);
		}
	}
	else if (WndLevel_MenuCommand(cmd))
		WndMain_UpdateWindows(W_SCENE);
	else if (cmd >= CTX_POINTENT && cmd < CTX_POINTENT + (int)pointClasses.size())
		Ctx_CreatePointEntity(pointClasses[cmd - CTX_POINTENT], hit, normal, haveHit);
	else if (cmd >= CTX_BRUSHENT && cmd < CTX_BRUSHENT + (int)brushClasses.size())
	{
		Entity::Create(brushClasses[cmd - CTX_BRUSHENT]);
		WndMain_UpdateWindows(W_SCENE | W_ENTITY);
	}
	else switch (cmd)
	{
	case CTX_PASTEHERE:
		Ctx_PasteHere(hit, normal);
		break;
	case CTX_REVEALTEX:
		g_vTexture.ChooseTexture(&t.face->texdef);
		break;
	case CTX_COPYTEXNAME:
		Ctx_CopyText(texName);
		break;
	case CTX_APPLYTEX:
	{
		// onto the selection if the clicked face is part of it, otherwise just that face
		CmdTextureApply *cmdTA = new CmdTextureApply();
		if (Selection::NumFaces() && Selection::IsFaceSelected(t.face))
			cmdTA->UseFaces(Selection::faces);
		else if (Selection::IsBrushSelected(t.brush))
			cmdTA->UseBrushes(&g_brSelectedBrushes);
		else
			cmdTA->UseFace(t.face);
		cmdTA->Apply(g_qeglobals.d_workTexDef, SFI_ALL - SFI_NAME);
		g_cmdQueue.Complete(cmdTA);
		WndMain_UpdateWindows(W_SCENE | W_SURF);
		break;
	}
	case CTX_SELECTTEX:
		Selection::MatchingTextures(t.face->texdef.Tex());
		WndMain_UpdateWindows(W_SCENE);
		break;
	case CTX_CONNFACESTEX:
	case CTX_CONNSURFACE:
		Selection::ConnectedFaces(cmd == CTX_CONNFACESTEX, t.face);
		WndMain_UpdateWindows(W_SCENE | W_SURF);
		break;
	case CTX_STARTHERE:
	{
		// standing on the floor that was clicked, otherwise with the eye where the camera is
		bool onFloor = haveHit && normal[2] > 0.7f;
		vec3 org = onFloor ? hit + vec3(0, 0, 25) : cv->GetOrigin() - vec3(0, 0, 22);
		WndMain_StartFromHere(org, cv->GetAngles()[YAW]);
		break;
	}
	case CTX_FINDREPLACETEX:
		g_texTool->FindTextureDialog(t.face->texdef.Tex());
		break;
	default:
		PostMessage(g_hwndMain, WM_COMMAND, cmd, 0);
	}
}

/*
============
WndCamera::MouseWheel
============
*/
void WndCamera::MouseWheel(const int x, const int y, bool up, const int buttons)
{
	if (GetKeyState(VK_MENU) < 0)
	{
		cv->ChangeFloor(up);
		ManipTool::swallowAltMenu = true;
	}
	else if ((buttons & MK_CONTROL) && (buttons & MK_SHIFT))
	{	// cycle through just the members of the group under the mouse
		vec3 ray;
		cv->PointToRay(x, y, ray);
		Selection::DrillGroup(cv->GetOrigin(), ray, up, SF_CAMERA);
		WndMain_UpdateWindows(W_SCENE | W_ENTITY);
	}
	else if (buttons & MK_CONTROL)
	{	// cycle through the brushes under the mouse
		vec3 ray;
		cv->PointToRay(x, y, ray);
		Selection::Drill(cv->GetOrigin(), ray, up, SF_CAMERA);
		WndMain_UpdateWindows(W_SCENE | W_ENTITY);
	}
	else
	{	// cameraSpeed is huge because it's scaled for driving around
		float fwd = (float)g_cfgEditor.CameraSpeed * 0.0625f;
		fwd *= up ? 1 : -1;
		cv->Move(fwd, 0, 0);
	}
}
