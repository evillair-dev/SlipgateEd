//==============================
//	qe3.c
//==============================

#include "pre.h"
#include "EntFilter.h"
#include "qe3.h"
#include "map.h"
#include "SafeSave.h"
#include "Theme.h"
#include "select.h"
#include "points.h"

#include "Command.h"
#include "NavTool.h"
#include "SelectTool.h"
#include "TextureTool.h"
#include "ManipTool.h"
#include "Pivot.h"
#include "EntClassInitializer.h"

#include "CameraView.h"
#include "GridView.h"
#include "WndMain.h"
#include "WndEntity.h"
#include "WndGrid.h"
#include "WndFiles.h"
#include "Mods.h"

extern bool g_bShowFaceGrid;
extern bool g_startupLoad;	// map.cpp: Map::Load of startup.map is not an autosave recovery

// A new map (start up with no last map, File > New): worldspawn plus a 512x512 floor in the
// dark gray sge_gray texture (SGE_startup.wad, next to the exe), camera above it. Built as map text and
// loaded unnamed, so saving asks for a name. Always true; false only if the temp file fails.
bool QE_LoadStartupMap()
{
	auto box = [](int x0, int y0, int z0, int x1, int y1, int z1, bool valve)
	{
		const char *T = "sge_gray";
		auto P = [](int x, int y, int z) { char b[64]; snprintf(b, sizeof(b), "( %i %i %i ) ", x, y, z); return std::string(b); };
		auto F = [&](const std::string &pts, const char *ax)
		{
			return pts + T + (valve ? std::string(" ") + ax + " 0 1 1\n" : std::string(" 0 0 0 1 1\n"));
		};
		std::string s = "{\n";
		s += F(P(x1, y0, z1) + P(x0, y0, z1) + P(x0, y1, z1), "[ 1 0 0 0 ] [ 0 -1 0 0 ]");	// top
		s += F(P(x0, y1, z0) + P(x0, y0, z0) + P(x1, y0, z0), "[ 1 0 0 0 ] [ 0 -1 0 0 ]");	// bottom
		s += F(P(x0, y1, z0) + P(x1, y1, z0) + P(x1, y1, z1), "[ 1 0 0 0 ] [ 0 0 -1 0 ]");	// +y
		s += F(P(x1, y0, z0) + P(x0, y0, z0) + P(x0, y0, z1), "[ 1 0 0 0 ] [ 0 0 -1 0 ]");	// -y
		s += F(P(x1, y1, z0) + P(x1, y0, z0) + P(x1, y0, z1), "[ 0 1 0 0 ] [ 0 0 -1 0 ]");	// +x
		s += F(P(x0, y0, z0) + P(x0, y1, z0) + P(x0, y1, z1), "[ 0 1 0 0 ] [ 0 0 -1 0 ]");	// -x
		return s + "}\n";
	};

	const bool valve = g_cfgEditor.NewMapValve;
	std::string txt = "{\n\"classname\" \"worldspawn\"\n";
	if (valve)
		txt += "\"mapversion\" \"220\"\n";
	txt += "\"wad\" \"SGE_startup.wad\"\n";
	txt += "\"_camera_pos\" \"-640 -640 760\"\n\"_camera_angles\" \"-40 45 0\"\n";
	txt += box(-256, -256, -32, 256, 256, 0, valve);
	txt += "}\n";

	char tmpDir[_MAX_PATH], tmp[_MAX_PATH];
	GetTempPathA(_MAX_PATH, tmpDir);
	if (!GetTempFileNameA(tmpDir, "sge", 0, tmp))
		return false;
	FILE *f = fopen(tmp, "wb");
	if (!f)
		return false;
	fwrite(txt.data(), 1, txt.size(), f);
	fclose(f);

	g_startupLoad = true;
	g_map.Load("", tmp);
	g_startupLoad = false;
	DeleteFileA(tmp);

	// grid 64 and the grid on faces
	g_qeglobals.d_nGridSize = 64;
	g_cfgUI.GridSize = 64;
	g_bShowFaceGrid = true;
	Sys_RegistrySaveInfo("ShowFaceGrid", &g_bShowFaceGrid, sizeof(g_bShowFaceGrid));
	if (g_hwndMain)
		SendMessage(g_hwndMain, WM_COMMAND, ID_GRID_64, 0);
	return true;
}


#define	SPEED_MOVE	32.0f
#define	SPEED_TURN	22.5f

qeglobals_t	g_qeglobals;

void QE_FixMonFlags()
{
}

void QE_FindKTs()
{/*
	char *killtarget = nullptr;
	char *targetname = nullptr;
	char *target = nullptr;
	char *target2 = nullptr;
	char *target3 = nullptr;
	char *target4 = nullptr;

	for (Entity *e = g_map.entities.Next(); e != &g_map.entities; e = e->Next())
	{
		killtarget = e->GetKeyValue("killtarget");
		if (!killtarget || killtarget[0] == 0) continue;
		targetname = e->GetKeyValue("targetname");
		target = e->GetKeyValue("target");
		target2 = e->GetKeyValue("target2");
		target3 = e->GetKeyValue("target3");
		target4 = e->GetKeyValue("target4");

		if (!strcmp(killtarget, targetname) ||
			!strcmp(killtarget, target) ||
			!strcmp(killtarget, target2) ||
			!strcmp(killtarget, target3) ||
			!strcmp(killtarget, target4))
			Selection::HandleBrush(e->brushes.Next(), true);
	}*/
}


#pragma optimize("", off)
void QE_TestSomething()
{
#ifdef _DEBUG
	QE_FixMonFlags();
	//QE_RebarSpew();
	//QE_FindKTs();
	//WndMain_UpdateWindows(W_ALL);
#endif
}

#pragma optimize("", on)



/*
==================
pointOnGrid
==================
*/
vec3 pointOnGrid(const vec3 point)
{
	vec3 out;
	out = glm::round(point / (float)g_qeglobals.d_nGridSize) * (float)g_qeglobals.d_nGridSize;

	return out;
}


/*
==============
AxializeVector
lunaran: matches function of TextureAxisFromPlane now, used to fail on diagonal cases
==============
*/
vec3 AxializeVector(const vec3 &v)
{
	vec3	out;

	out = AxisForVector(v);

	for (int i = 0; i < 3; i++)
	{
		out[i] = fabs(v[i]) * out[i];
	}
	return out;
}

/*
==============
AxisForVector
==============
*/
vec3 AxisForVector(const vec3 &v)
{
	int		i, bestaxis;
	float	dot, best;

	best = 0;
	bestaxis = 0;

	for (i = 0; i < 6; i++)
	{
		dot = DotProduct(v, g_v3BaseAxis[i * 3]);
		if (dot > best)
		{
			best = dot;
			bestaxis = i;
		}
	}

	return g_v3BaseAxis[bestaxis * 3];
}





/*
==================
QE_Init
==================
*/
void QE_Init ()
{
	Log::Print("Initializing SlipgateEd\n");

	// check if registry key exists and do default windows if not
	HKEY hKey;
	if (RegOpenKeyEx(HKEY_CURRENT_USER, QE3_WIN_REGISTRY, 0, KEY_READ, &hKey) != ERROR_SUCCESS)
	{
		PostMessage(g_hwndMain, WM_COMMAND, ID_WINDOW_QE3DEFAULT, 0);
		RegCloseKey(hKey);
	}

	Textures::Init();
	QE_InitProject();

	// initialize variables
	g_qeglobals.d_nGridSize = 32;
	{	// the grid from last time, if it's one of the steps on the Grid menu
		static const int steps[] = { 1, 2, 4, 8, 16, 32, 64, 128, 256 };
		static const int ids[] = { ID_GRID_1, ID_GRID_2, ID_GRID_4, ID_GRID_8, ID_GRID_16, ID_GRID_32, ID_GRID_64, ID_GRID_128, ID_GRID_256 };
		for (int i = 0; i < 9; i++)
			if (steps[i] == g_cfgUI.GridSize)
			{
				g_qeglobals.d_nGridSize = steps[i];
				PostMessage(g_hwndMain, WM_COMMAND, ids[i], 0);	// menu check mark and status bar
			}
	}
	g_qeglobals.d_bShowGrid = g_cfgUI.ShowGrid;
	g_qeglobals.bGridSnap = g_cfgUI.SnapToGrid;
	g_qeglobals.d_bTextureLock = g_cfgUI.TextureLock;
	g_vGrid[0].SetAxis(GRID_XY);
	g_qeglobals.d_fDefaultTexScale = 1.00f;	// sikk - Default Texture Size Dialog
	g_qeglobals.d_v3WorkMin = vec3(0);
	g_qeglobals.d_v3WorkMax = vec3(8);

	g_cfgUI.ViewFilter |= BFL_HIDDEN;	// hidden things are always filtered
	g_cfgUI.ViewFilter &= ~BFL_ISOLATED;	// never start up isolated

	g_cmdQueue.SetSize(g_cfgEditor.UndoLevels);

	// create tools - creation order determines which tools get first chance to 
	// handle inputs (created later = top of stack, first to handle)
	Log::Print("Creating base tools\n");
	new NavTool();
	new SelectTool();
	new TextureTool();
	new ManipTool();
	{
		extern void MeasureTool_Create();
		extern void LightDragTool_Create();
		extern void JumpPeakTool_Create();
		MeasureTool_Create();	// Shift + right-drag ruler in the 2D views (on top: sees the drag first)
		LightDragTool_Create();	// drag a selected light's radius rim to set its "light" key
		JumpPeakTool_Create();	// drag a selected trigger_push's peak target without selecting it
	}

	WndMain_UpdateGridStatusBar();

	// other stuff
	g_map.RegionOff();	// sikk - For initiating Map Size change

	// sikk - Update User Interface
	WndMain_UpdateMenu();

	// an unnamed map left an autosave behind: the last session ended without saving
	if (!g_project.autosaveFile.empty() && SafeSave::MTime(g_project.autosaveFile))
	{
		WndSplash_Destroy();	// the splash is topmost: it would hide this question and the editor would look frozen
		if (Theme::Message(g_hwndMain, _S("An autosave of an unsaved map from %s was found. Restore it?") << SafeSave::TimeText(SafeSave::MTime(g_project.autosaveFile)),
			"Recover map", MB_YESNO | MB_ICONQUESTION) == IDYES)
		{
			g_map.Load("", g_project.autosaveFile);
			return;
		}
		SafeSave::Remove(g_project.autosaveFile);
	}

	// check command line for a map to load at startup
	char szMap[_MAX_PATH];
	for (int i = 0; i < g_nArgC; i++)
	{
		int l = strlen(g_pszArgV[i]);
		if (l <= 4)
			continue;
		if (!strcmp(g_pszArgV[i] + (l - 4), ".map"))
		{
			if (IsPathAbsolute(g_pszArgV[i]))
				strcpy(szMap, g_pszArgV[i]);
			else	// path is relative, look in project maps dir
				sprintf(szMap, "%s%s", g_project.mapPath.data(), g_pszArgV[i]);	// config guarantees map path ends with /
			g_map.Load(szMap);
			return;
		}
	}
	bool loaded = false;
	if (g_cfgEditor.LoadLastMap)// && GetMenuItem(g_qeglobals.d_lpMruMenu, 0, false, szMap, _MAX_PATH))
		loaded = WndMain_UpdateMRU(1) != FALSE;
	if (!loaded)
	{
		// nothing to reopen: show startup.map
		QE_LoadStartupMap();
	}
}

/*
===========
QE_KeyDown

any key combos which are ctrl+ or alt+ are in the accelerator table
any key combos which are shift+ can't be and have to go here, or else capital letters typed
	into non-modal dialogs are intercepted early ...
===========
*/
bool QE_KeyDown(int key, int parms)
{
	bool shift, ctrl, repeat;
	shift = (GetKeyState(VK_SHIFT) < 0);
	ctrl = (GetKeyState(VK_CONTROL) < 0);

	// commands which we allow to repeat if the user holds the button down
	switch (key)
	{
	case VK_OEM_PLUS:	// with faces selected: grow over touching faces (Shift: any texture)
	case VK_ADD:
		if (Selection::faces.empty())
			break;
		Selection::GrowFaces(shift);
		WndMain_UpdateWindows(W_SCENE | W_SURF);
		return true;
	case VK_OEM_MINUS:	// with faces selected: shrink back (Shift: any texture)
	case VK_SUBTRACT:
		if (Selection::faces.empty())
			break;
		Selection::ShrinkFaces(shift);
		WndMain_UpdateWindows(W_SCENE | W_SURF);
		return true;
	case VK_UP:
		if (shift || ctrl)
		{
			if (shift && ctrl)
				g_texTool->RotateTexture(1);
			else if (shift)
				g_texTool->ShiftTexture(0, g_qeglobals.d_nGridSize);
			else if (ctrl)
				g_texTool->ScaleTexture(0, 0.05f);
			WndMain_UpdateWindows(W_SURF);
		}
		else
			g_vCamera.Step(SPEED_MOVE, 0, 0);

		WndMain_UpdateWindows(W_CAMERA | W_XY);
		break;
	case VK_DOWN:
		if (shift || ctrl)
		{
			if (shift && ctrl)
				g_texTool->RotateTexture(-1);
			else if (shift)
				g_texTool->ShiftTexture(0, -g_qeglobals.d_nGridSize);
			else if (ctrl)
				g_texTool->ScaleTexture(0, -0.05f);
			WndMain_UpdateWindows(W_SURF);
		}
		else
			g_vCamera.Step(-SPEED_MOVE, 0, 0);

		WndMain_UpdateWindows(W_CAMERA | W_XY);
		break;
	case VK_LEFT:
		if (shift || ctrl)
		{
			if (shift && ctrl)
				g_texTool->RotateTexture(15);
			else if (shift)
				g_texTool->ShiftTexture(g_qeglobals.d_nGridSize, 0);
			else if (ctrl)
				g_texTool->ScaleTexture(0.05f, 0);
			WndMain_UpdateWindows(W_SURF);
		}
		else
			g_vCamera.Turn(SPEED_TURN);

		WndMain_UpdateWindows(W_CAMERA | W_XY);
		break;
	case VK_RIGHT:
		if (shift || ctrl)
		{
			if (shift && ctrl)
				g_texTool->RotateTexture(-15);
			else if (shift)
				g_texTool->ShiftTexture(-g_qeglobals.d_nGridSize, 0);
			else if (ctrl)
				g_texTool->ScaleTexture(-0.05f, 0);
			WndMain_UpdateWindows(W_SURF);
		}
		else
			g_vCamera.Turn(-SPEED_TURN);

		WndMain_UpdateWindows(W_CAMERA | W_XY);
		break;

	case 'D':
		if (shift)
		{
			PostMessage(g_hwndMain, WM_COMMAND, ID_SELECTION_DROPTOFLOOR, 0);
			break;
		}
		g_vCamera.Step(0, 0, SPEED_MOVE);
		WndMain_UpdateWindows(W_CAMERA | W_XY | W_Z);
		break;
	case 'C':
		g_vCamera.Step(0, 0, -SPEED_MOVE);
		WndMain_UpdateWindows(W_CAMERA | W_XY | W_Z);
		break;
	case 'A':
		g_vCamera.Pitch(SPEED_TURN);
		g_vCamera.BoundAngles();
		WndMain_UpdateWindows(W_CAMERA | W_XY);
		break;
	case 'Z':
		g_vCamera.Pitch(-SPEED_TURN);
		g_vCamera.BoundAngles();
		WndMain_UpdateWindows(W_CAMERA | W_XY);
		break;
	case VK_COMMA:
		g_vCamera.Step(0, -SPEED_MOVE, 0);
		WndMain_UpdateWindows(W_CAMERA | W_XY);
		break;
	case VK_PERIOD:
		g_vCamera.Step(0, SPEED_MOVE, 0);
		WndMain_UpdateWindows(W_CAMERA | W_XY);
		break;
	case VK_INSERT:	// FIXME: ins/del with mouse over a grid view zooms to point
		PostMessage(g_hwndMain, WM_COMMAND, ID_VIEW_ZOOMIN, 0);
		break;
	case VK_NEXT:
		PostMessage(g_hwndMain, WM_COMMAND, ID_VIEW_DOWNFLOOR, 0);
		break;
	case VK_PRIOR:
		PostMessage(g_hwndMain, WM_COMMAND, ID_VIEW_UPFLOOR, 0);
		break;
	}

	if ((HIWORD(parms) & KF_REPEAT) == KF_REPEAT)
		return true;

	// commands which we do not allow to repeat if the user holds the button down
	switch (key) {
	case VK_TAB:
		if (shift)
			PostMessage(g_hwndMain, WM_COMMAND, ID_VIEW_SWAPGRIDCAM, 0);
		else
			PostMessage(g_hwndMain, WM_COMMAND, ID_VIEW_NEXTVIEW, 0);
		break;
	case '0':
		PostMessage(g_hwndMain, WM_COMMAND, ID_GRID_TOGGLE, 0);
		break;
	case '1':
		PostMessage(g_hwndMain, WM_COMMAND, ID_GRID_1, 0);
		break;
	case '2':
		PostMessage(g_hwndMain, WM_COMMAND, ID_GRID_2, 0);
		break;
	case '3':
		PostMessage(g_hwndMain, WM_COMMAND, ID_GRID_4, 0);
		break;
	case '4':
		PostMessage(g_hwndMain, WM_COMMAND, ID_GRID_8, 0);
		break;
	case '5':
		PostMessage(g_hwndMain, WM_COMMAND, ID_GRID_16, 0);
		break;
	case '6':
		PostMessage(g_hwndMain, WM_COMMAND, ID_GRID_32, 0);
		break;
	case '7':
		PostMessage(g_hwndMain, WM_COMMAND, ID_GRID_64, 0);
		break;
	case '8':
		PostMessage(g_hwndMain, WM_COMMAND, ID_GRID_128, 0);
		break;
	case '9':
		PostMessage(g_hwndMain, WM_COMMAND, ID_GRID_256, 0);
		break;
	case 'B':
		PostMessage(g_hwndMain, WM_COMMAND, ID_TOOLS_DRAWBRUSHESTOOL, 0);
		break;
	case 'E':
		PostMessage(g_hwndMain, WM_COMMAND, ID_SELECTION_DRAGEDGES, 0);
		break;
	case 'V':
		PostMessage(g_hwndMain, WM_COMMAND, ID_SELECTION_DRAGVERTICES, 0);
		break;
	case 'H':
		if (shift)
			PostMessage(g_hwndMain, WM_COMMAND, ID_VIEW_HIDESHOW_HIDEUNSELECTED, 0);
		else
			PostMessage(g_hwndMain, WM_COMMAND, ID_VIEW_HIDESHOW_HIDESELECTED, 0);
		break;
	case 'F':
		PostMessage(g_hwndMain, WM_COMMAND, shift ? ID_SELECTION_FLIPVIEW : ID_SELECTION_DRAGFACES, 0);	// Frame in 2D Views is Ctrl+F
		break;
	case 'R':
		PostMessage(g_hwndMain, WM_COMMAND, ID_SELECTION_ROTATEVIEW, 0);
		break;
	case 'I':
		PostMessage(g_hwndMain, WM_COMMAND, ID_SELECTION_INVERT, 0);
		break;
	case 'K':
		PostMessage(g_hwndMain, WM_COMMAND, ID_MISC_SELECTENTITYCOLOR, 0);
		break;
	case 'L':	// Layers; Shift+L texture lock
		PostMessage(g_hwndMain, WM_COMMAND, shift ? ID_TEXTURES_LOCK : ID_VIEW_LEVEL, 0);
		break;
	case 'M':
		PostMessage(g_hwndMain, WM_COMMAND, ID_SELECTION_CSGMERGE, 0);
		break;
	case 'N':
		PostMessage(g_hwndMain, WM_COMMAND, ID_VIEW_ENTITY, 0);
		break;
	case 'O':
		PostMessage(g_hwndMain, WM_COMMAND, ID_VIEW_CONSOLE, 0);
		break;
	case 'Q':
		PostMessage(g_hwndMain, WM_COMMAND, ID_VIEW_SHOWSIZEINFO, 0);
		break;
	case 'W':
		if (g_cfgEditor.TransformGizmos && !shift && GetKeyState(VK_RBUTTON) >= 0)	// W flies the camera while the right mouse is held
			ManipTool::GizmoKey(ManipTool::GZ_TRANSLATE);
		break;
	case 'S':
		PostMessage(g_hwndMain, WM_COMMAND, ID_TEXTURES_INSPECTOR, 0);
		break;
	case 'T':
		PostMessage(g_hwndMain, WM_COMMAND, ID_VIEW_TEXTURE, 0);
		break;
	case 'U':
		PostMessage(g_hwndMain, WM_COMMAND, ID_TEXTURES_HIDEUNUSED, 0);
		break;
	case 'X':
		PostMessage(g_hwndMain, WM_COMMAND, ID_SELECTION_CLIPPER, 0);
		break;
	case VK_BACK:
	case VK_DELETE:	// either key deletes (Delete used to zoom the grid out)
		PostMessage(g_hwndMain, WM_COMMAND, ID_SELECTION_DELETE, 0);
		break;
	case VK_ESCAPE:
		if (Pivot::Active())	// first Esc drops the working pivot, the next one deselects
		{
			Pivot::Clear();
			break;
		}
		PostMessage(g_hwndMain, WM_COMMAND, ID_SELECTION_DESELECT, 0);
		break;
	case VK_RETURN:
		PostMessage(g_hwndMain, WM_COMMAND, ID_SELECTION_CLIPSELECTED, 0);
		break;
	case VK_END:
		PostMessage(g_hwndMain, WM_COMMAND, ID_VIEW_CENTER, 0);
		break;
	case VK_HOME:
		PostMessage(g_hwndMain, WM_COMMAND, ID_VIEW_100, 0);
		break;
	case VK_OEM_2:		// the / key, may not function on non English keyboards
	case VK_DIVIDE:
		PostMessage(g_hwndMain, WM_COMMAND, ID_VIEW_ISOLATE, 0);
		break;
	case VK_BACKSLASH:	// this may not function on non English keyboards
		PostMessage(g_hwndMain, WM_COMMAND, ID_VIEW_CENTERONSELECTION, 0);
		break;
	case VK_MINUS:	// this may not function on non English keyboards
	{
		int i = g_qeglobals.d_nGridSize / 2;
		switch (i)
		{
		case 1:
			PostMessage(g_hwndMain, WM_COMMAND, ID_GRID_1, 0);
			break;
		case 2:
			PostMessage(g_hwndMain, WM_COMMAND, ID_GRID_2, 0);
			break;
		case 4:
			PostMessage(g_hwndMain, WM_COMMAND, ID_GRID_4, 0);
			break;
		case 8:
			PostMessage(g_hwndMain, WM_COMMAND, ID_GRID_8, 0);
			break;
		case 16:
			PostMessage(g_hwndMain, WM_COMMAND, ID_GRID_16, 0);
			break;
		case 32:
			PostMessage(g_hwndMain, WM_COMMAND, ID_GRID_32, 0);
			break;
		case 64:
			PostMessage(g_hwndMain, WM_COMMAND, ID_GRID_64, 0);
			break;
		case 128:
			PostMessage(g_hwndMain, WM_COMMAND, ID_GRID_128, 0);
			break;
		default:
			break;
		}
	}
	break;
	case VK_PLUS:	// sikk - GridSize Increase: This may not function on foreign keyboards (non English)
	{
		int i = g_qeglobals.d_nGridSize * 2;
		switch (i)
		{
		case 2:
			PostMessage(g_hwndMain, WM_COMMAND, ID_GRID_2, 0);
			break;
		case 4:
			PostMessage(g_hwndMain, WM_COMMAND, ID_GRID_4, 0);
			break;
		case 8:
			PostMessage(g_hwndMain, WM_COMMAND, ID_GRID_8, 0);
			break;
		case 16:
			PostMessage(g_hwndMain, WM_COMMAND, ID_GRID_16, 0);
			break;
		case 32:
			PostMessage(g_hwndMain, WM_COMMAND, ID_GRID_32, 0);
			break;
		case 64:
			PostMessage(g_hwndMain, WM_COMMAND, ID_GRID_64, 0);
			break;
		case 128:
			PostMessage(g_hwndMain, WM_COMMAND, ID_GRID_128, 0);
			break;
		case 256:
			PostMessage(g_hwndMain, WM_COMMAND, ID_GRID_256, 0);
			break;
		default:
			break;
		}
	}
	break;
	case VK_F1:
		PostMessage(g_hwndMain, WM_COMMAND, ID_HELP_HELP, 0);
		break;
	case VK_F2:
		PostMessage(g_hwndMain, WM_COMMAND, ID_EDIT_MAPINFO, 0);
		break;
	case VK_F3:
		PostMessage(g_hwndMain, WM_COMMAND, ID_EDIT_ENTITYINFO, 0);
		break;
	case VK_F4:
		PostMessage(g_hwndMain, WM_COMMAND, ID_EDIT_PREFERENCES, 0);
		break;

	case 'P':	// working pivot on the point under the mouse
		if (!shift && !ctrl)
			Pivot::DropAtCursor();
		break;
		/*
	case ' ':
		if (false)
			WndMain_UpdateWindows(W_SCENE);
		else
			PostMessage(g_hwndMain, WM_COMMAND, ID_SELECTION_CLONE, 0);
		break;
		*/
	default:
		return false;
	}

	return true;
}



bool QE_KeyUp(int key)
{
	//bool shift, ctrl;
	//shift = (GetKeyState(VK_SHIFT) < 0);
	//ctrl = (GetKeyState(VK_CONTROL) < 0);
	/*
	switch (key)
	{
	case ' ':
		if (false)
			WndMain_UpdateWindows(W_SCENE);
		break;
	default:
		return false;
	}*/
	return true;
}

/*
==================
QE_CheckOpenGLForErrors
==================
*/
void QE_CheckOpenGLForErrors (void)
{
	// bounded: with no current context (or a lost one) some drivers, Wine/Mesa among them, keep
	// returning an error forever and the old while() loop hung the editor. Each kind of error is
	// also reported once, not every frame: a console flooded each frame slows to a crawl
	static unsigned reported = 0;
	for (int n = 0; n < 16; n++)
	{
		const GLenum i = glGetError();
		if (i == GL_NO_ERROR)
			return;
		const char *what = nullptr;
		unsigned bit = 0;
		switch (i)
		{
		case GL_INVALID_ENUM: what = "GL_INVALID_ENUM"; bit = 1; break;
		case GL_INVALID_VALUE: what = "GL_INVALID_VALUE"; bit = 2; break;
		case GL_INVALID_OPERATION: what = "GL_INVALID_OPERATION"; bit = 4; break;
		case GL_STACK_OVERFLOW: what = "GL_STACK_OVERFLOW"; bit = 8; break;
		case GL_STACK_UNDERFLOW: what = "GL_STACK_UNDERFLOW"; bit = 16; break;
		case GL_OUT_OF_MEMORY: what = "GL_OUT_OF_MEMORY"; bit = 32; break;
		case GL_INVALID_FRAMEBUFFER_OPERATION: what = "GL_INVALID_FRAMEBUFFER_OPERATION"; bit = 64; break;
		case GL_CONTEXT_LOST: what = "GL_CONTEXT_LOST"; bit = 128; break;
		case GL_TABLE_TOO_LARGE: what = "GL_TABLE_TOO_LARGE"; bit = 256; break;
		default: what = "unknown"; bit = 512; break;
		}
		if (!(reported & bit))
		{
			reported |= bit;
			Log::Print(_S("OpenGL Error: %s (further ones of this kind are not shown)\n") << what);
		}
		if (i == GL_CONTEXT_LOST)
			return;	// nothing more will clear
	}
}

/*
==================
QE_OpenGLError

unused; openGL error callback is 4.3+ and we're targeting 2.0 to be fair to quake people
==================
*/
void QE_OpenGLError(int errornum, const char *errorstr)
{
	Log::Print(_S("*** OpenGL Error %i ***\n%s")<< errornum<< errorstr);
}

/*
==================
QE_SaveMap
==================
*/
void QE_SaveMap()
{
	const bool wasUntitled = !g_map.hasFilename;
	if (wasUntitled)
		if (!Dlg_MapSaveAs())
			return;
	
	g_map.Save();	// ignore region
	if (wasUntitled)
		SafeSave::Remove(g_project.autosaveFile);
	g_cmdQueue.SetSaved();
	g_map.autosaveTime = clock();

	Pointfile_Clear();
	WndMain_UpdateWindows(W_TITLE);
}

/*
===============
QE_CheckAutoSave

If x minutes have passed since making a change and the map hasn't been saved, save it
===============
*/
void QE_CheckAutoSave ()
{
	static clock_t s_last = 0;
	static bool s_dirty = false;

	if (!g_cfgEditor.Autosave)
		return;
	if (!g_cmdQueue.IsModified())
	{
		if (s_dirty)	// back to the saved state (undo): the side file is stale
			SafeSave::Remove(SafeSave::AutosavePath(g_map.hasFilename, g_map.name, g_project.autosaveFile));
		s_dirty = false;
		return;
	}

	clock_t now = clock();
	if (!s_dirty)	// the timer starts at the first unsaved change, and no command resets it
	{
		s_dirty = true;
		s_last = now;
		return;
	}

	if (now - s_last > (CLOCKS_PER_SEC * 60 * g_cfgEditor.AutosaveTime))
	{
		s_last = now;
		try
		{
			g_map.Save(SafeSave::AutosavePath(g_map.hasFilename, g_map.name, g_project.autosaveFile), true);
			const std::string as = SafeSave::AutosavePath(g_map.hasFilename, g_map.name, g_project.autosaveFile);
			Log::Print((std::string("Autosaved ") + std::filesystem::path(as).filename().string() + "\n").c_str());
			WndMain_Status("Autosaved.", 0);
			WndMain_UpdateWindows(W_CONSOLE);
		}
		catch (...)
		{
			Log::Warning("Autosave failed.");
		}
	}
}

/*
===========
QE_InitProject
===========
*/
bool QE_InitProject()
{
	Log::Print(_S("Initializing project '%s'\n") << g_project.name);

	Log::Print(_S("basePath: %s\n") << g_project.basePath);
	Log::Print(_S("mapPath: %s\n") << g_project.mapPath);
	Log::Print(_S("autosaveFile: %s\n") << g_project.autosaveFile);
	Log::Print(_S("entityFiles: %s\n") << g_project.entityFiles);
	Log::Print(_S("wadPath: %s\n") << g_project.wadPath);
	Log::Print(_S("defaultWads: %s\n") << g_project.defaultWads);
	Log::Print(_S("paletteFile: %s\n") << g_project.paletteFile);

	// the entities of the open map point at the entity classes that are about to be replaced:
	// free the map first (New() below makes a fresh one), or they dangle and the next redraw crashes
	if (g_map.world)
		g_map.Free();

	EntClassInitializer eci;
	try
	{
		eci.InitForProject();
	}
	catch (qe3_exception &ex)
	{
		// a bad or unreadable definitions file: keep whatever classes were loaded before
		Log::Warning(_S("Entity definitions not loaded: %s\n") << ex.what());
		WndSplash_Destroy();
		Theme::Message(g_hwndMain, (std::string("Entity definitions not loaded:\n") + ex.what()).c_str(), "SlipgateEd", MB_OK | MB_ICONWARNING);
	}
	EntFilter::Apply();	// the category filter list comes from the loaded defs

	if (g_wndEntity)	// not created yet when the first-run project setup runs; it fills its own list when created
		g_wndEntity->FillClassList();
	//FillBSPMenu();

	g_map.New();
	Mods::UpdateStatus();

	return true;
}

/*
==================
QE_BestViewAxis
==================
*/
int QE_BestViewAxis()
{
	for (int i = 0; i < 3; i++)
	{
		if (g_wndGrid[i]->IsOnTop())
			return g_wndGrid[i]->gv->GetAxis();
	}
	return GRID_XY;
}

/*
==================
QE_SingleBrush
==================
*/
bool QE_SingleBrush ()
{
	if ((!Selection::HasBrushes()) ||
		(g_brSelectedBrushes.Next()->Next() != &g_brSelectedBrushes))
	{
		Log::Warning("Must have a single brush selected.");
		return false;
	}
	if (g_brSelectedBrushes.Next()->owner->IsPoint())
	{
		Log::Warning("Cannot manipulate fixed size entities.");
		return false;
	}

	return true;
}

/*
===============
QE_UpdateWorkzone

update the workzone to a given brush
===============
*/
void QE_UpdateWorkzone(Brush* b)
{
	if (!b) return;
	assert(b != &g_brSelectedBrushes);

	// will update the workzone to the given brush
	g_qeglobals.d_v3WorkMin = b->mins;
	g_qeglobals.d_v3WorkMax = b->maxs;
}


