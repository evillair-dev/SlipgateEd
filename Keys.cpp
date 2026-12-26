//==============================
//	Keys.cpp
//==============================

#include "pre.h"
#include "qe3.h"
#include "Keys.h"
#include "Log.h"
#include "select.h"
#include "CameraView.h"
#include "TextureTool.h"
#include "ManipTool.h"
#include "Pivot.h"
#include "Prefabs.h"
#include "ExtCmd.h"
#include "WndMain.h"
#include <algorithm>

#define	SPEED_MOVE	32.0f
#define	SPEED_TURN	22.5f

namespace Keys
{
	static const BYTE S = FSHIFT, C = FCONTROL, A = FALT;

	/*
	==============================================================================

		THE TABLE

	For one key the first line that fits wins. A command's first line is the one the menus show.

	==============================================================================
	*/
	static std::vector<Bind> s_binds =
	{
		// app-wide (these were the accelerator table in win_qe3.rc)
		{ ID_VIEW_LIGHTPREVIEW,				VK_F5,			0,		0,	APP },
		{ ID_FILE_QUICKLIGHT,				VK_F6,			0,		0,	APP },
	//	{ ID_TEXTURES_AUTOSKIP,				VK_F7,			0,		0,	APP },	// hidden for now
		{ ID_MISC_COMPILEONLY,				VK_F10,			0,		0,	APP },
		{ ID_MISC_BUILD,					VK_F9,			0,		0,	APP },
		{ ID_MISC_BUILDSETTINGS,			VK_F9,			S,		0,	APP },
		{ ID_BRUSH_CONE,					'B',			C,		0,	APP },
		{ ID_BRUSH_SPHERE,					'B',			C|S,	0,	APP },
		{ ID_EDIT_COPY,						'C',			C,		0,	APP },
		{ ID_EDIT_CUT,						'X',			C,		0,	APP },
		{ ID_VIEW_FRAME,					'F',			C,		0,	APP },
		{ ID_EDIT_FINDBRUSH,				'F',			C|S,	0,	APP },
		{ ID_SELECTION_REPEAT,				'D',			C,		0,	APP },
		{ ID_SELECTION_DROPLIFT,			'D',			C|S,	0,	APP },
		{ ID_EDIT_PASTE,					'V',			C,		0,	APP },
		{ ID_EDIT_REDO,						'Y',			C,		0,	APP },
		{ ID_EDIT_UNDO,						'Z',			C,		0,	APP },
		{ ID_FILE_NEW,						'N',			C,		0,	APP },
		{ ID_FILE_OPEN,						'O',			C,		0,	APP },
		{ ID_FILE_SAVE,						'S',			C,		0,	APP },
		{ ID_FILE_SAVEAS,					'S',			C|S,	0,	APP },
		{ ID_MISC_NEXTLEAKSPOT,				VK_OEM_PERIOD,	C,		0,	APP },
		{ ID_MISC_PREVIOUSLEAKSPOT,			VK_OEM_COMMA,	C,		0,	APP },
		{ ID_NUDGE_DOWN,					VK_DOWN,		A,		0,	APP },
		{ ID_NUDGE_LEFT,					VK_LEFT,		A,		0,	APP },
		{ ID_NUDGE_RIGHT,					VK_RIGHT,		A,		0,	APP },
		{ ID_NUDGE_UP,						VK_UP,			A,		0,	APP },
		{ ID_REGION_OFF,					'O',			A,		0,	APP },
		{ ID_REGION_SETBRUSH,				'B',			A,		0,	APP },
		{ ID_REGION_SETXY,					'X',			A,		0,	APP },
		{ ID_REGION_SETXZ,					'Z',			A,		0,	APP },
		{ ID_REGION_SETYZ,					'Y',			A,		0,	APP },
		{ ID_TEXTURES_REPLACEALL,			'R',			C,		0,	APP },
		{ ID_SELECTION_ARBITRARYROTATION,	'R',			C|S,	0,	APP },
		{ ID_SELECTION_CONNECT,				'K',			C,		0,	APP },
		{ ID_SELECTION_CSGHOLLOW,			'H',			A,		0,	APP },
		{ ID_SELECTION_CSGSUBTRACT,			'S',			A,		0,	APP },
		{ ID_SELECTION_EXPORTMAP,			'M',			C|S,	0,	APP },
		{ ID_SELECTION_FLIPCLIP,			VK_RETURN,		C,		0,	APP },
		{ ID_SELECTION_INSERTBRUSH,			'I',			C,		0,	APP },
		{ ID_SELECTION_SELECTALL,			'A',			C,		0,	APP },
		{ ID_SELECTION_SELECTALLTYPE,		'A',			C|S,	0,	APP },
		{ ID_SELECTION_SELECTCOMPLETETALL,	'C',			A,		0,	APP },
		{ ID_SELECTION_SELECTINSIDE,		'I',			A,		0,	APP },
		{ ID_SELECTION_SELECTMATCHINGKEYVALUE, 'E',			C,		0,	APP },
		{ ID_SELECTION_SELECTCONNECTED,		'E',			C|S,	0,	APP },
		{ ID_SELECTION_CONNECTEDFACESTEX,	'T',			C|S,	0,	APP },
		{ ID_SELECTION_CSGHOLLOWNOOVERLAP,	'H',			A|S,	0,	APP },
		{ ID_EDIT_PASTEATPOINTER,			'V',			C|S,	0,	APP },
		{ ID_SELECTION_SNAPTOGRID,			'G',			A,		0,	APP },
		{ ID_VIEW_SHOWFACEGRID,				'G',			S,		0,	APP },
		{ ID_VIEW_HIDEOCCLUDED,				'H',			C|A,	0,	APP },
		{ ID_SELECTION_SELECTMATCHINGTEXTURES, 'T',			C,		0,	APP },
		{ ID_SELECTION_SELECTPARTIALTALL,	'P',			A,		0,	APP },
		{ ID_SELECTION_SELECTTOUCHING,		'T',			A,		0,	APP },
		{ ID_SELECTION_SPLITSELECTED,		VK_RETURN,		S,		0,	APP },
		{ ID_SELECTION_UNGROUPENTITY,		'U',			C,		0,	APP },
		{ ID_SELECTION_GROUP,				'G',			C,		0,	APP },
		{ ID_SELECTION_UNGROUP,				'G',			C|S,	0,	APP },
		{ ID_SELECTION_RENAMEGROUPS,		'G',			C|A,	0,	APP },
		{ ID_VIEW_CUBICCLIP,				VK_OEM_5,		C,		0,	APP },
		{ ID_VIEW_CUBICCLIPFARTHER,			VK_OEM_6,		C,		0,	APP },
		{ ID_VIEW_CUBICCLIPNEARER,			VK_OEM_4,		C,		0,	APP },
		{ ID_VIEW_HIDESHOW_SHOWHIDDEN,		'H',			C,		0,	APP },
		{ ID_VIEW_TOGGLE_XY,				'1',			A,		0,	APP },
		{ ID_VIEW_TOGGLE_XZ,				'2',			A,		0,	APP },
		{ ID_VIEW_TOGGLE_YZ,				'3',			A,		0,	APP },
		{ ID_VIEW_TOGGLE_Z,					'4',			A,		0,	APP },
		{ ID_VIEW_Z100,						VK_HOME,		C,		0,	APP },
		{ ID_VIEW_ZZOOMIN,					VK_INSERT,		C,		0,	APP },
		{ ID_VIEW_ZZOOMOUT,					VK_DELETE,		C,		0,	APP },

		// in the views, repeating while held. The texture tool's arrows are exact, most others ignore Ctrl
		{ ID_SELECTION_GROWFACES,			VK_OEM_PLUS,	0,		C|A,	VIEW, true, "=" },	// only with faces selected, else grid size
		{ ID_SELECTION_GROWFACES,			VK_ADD,			0,		C|A,	VIEW, true },
		{ K_GROWANY,						VK_OEM_PLUS,	S,		C|A,	VIEW, true, "Shift+=" },
		{ K_GROWANY,						VK_ADD,			S,		C|A,	VIEW, true },
		{ ID_SELECTION_SHRINKFACES,			VK_OEM_MINUS,	0,		C|A,	VIEW, true },
		{ ID_SELECTION_SHRINKFACES,			VK_SUBTRACT,	0,		C|A,	VIEW, true },
		{ K_SHRINKANY,						VK_OEM_MINUS,	S,		C|A,	VIEW, true },
		{ K_SHRINKANY,						VK_SUBTRACT,	S,		C|A,	VIEW, true },
		{ K_CAMFORWARD,						VK_UP,			0,		A,		VIEW, true },
		{ K_CAMBACK,						VK_DOWN,		0,		A,		VIEW, true },
		{ K_CAMTURNLEFT,					VK_LEFT,		0,		A,		VIEW, true },
		{ K_CAMTURNRIGHT,					VK_RIGHT,		0,		A,		VIEW, true },
		{ K_TEXUP,							VK_UP,			S,		A,		VIEW, true },
		{ K_TEXDOWN,						VK_DOWN,		S,		A,		VIEW, true },
		{ K_TEXLEFT,						VK_LEFT,		S,		A,		VIEW, true },
		{ K_TEXRIGHT,						VK_RIGHT,		S,		A,		VIEW, true },
		{ K_TEXTALLER,						VK_UP,			C,		A,		VIEW, true },
		{ K_TEXSHORTER,						VK_DOWN,		C,		A,		VIEW, true },
		{ K_TEXWIDER,						VK_LEFT,		C,		A,		VIEW, true },
		{ K_TEXNARROWER,					VK_RIGHT,		C,		A,		VIEW, true },
		{ K_TEXROT1,						VK_UP,			C|S,	A,		VIEW, true },
		{ K_TEXROTM1,						VK_DOWN,		C|S,	A,		VIEW, true },
		{ K_TEXROT15,						VK_LEFT,		C|S,	A,		VIEW, true },
		{ K_TEXROTM15,						VK_RIGHT,		C|S,	A,		VIEW, true },
		{ ID_SELECTION_DROPTOFLOOR,			'D',			S,		C|A,	VIEW, true },
		{ K_CAMUP,							'D',			0,		C|A,	VIEW, true },
		{ K_CAMDOWN,						'C',			0,		S|C|A,	VIEW, true },
		{ K_CAMLOOKUP,						'A',			0,		S|C|A,	VIEW, true },
		{ K_CAMLOOKDOWN,					'Z',			0,		S|C|A,	VIEW, true },
		{ K_CAMLEFT,						VK_OEM_COMMA,	0,		S|C|A,	VIEW, true },
		{ K_CAMRIGHT,						VK_OEM_PERIOD,	0,		S|C|A,	VIEW, true },
		{ ID_VIEW_ZOOMIN,					VK_INSERT,		0,		S|C|A,	VIEW, true },	// FIXME: ins/del with mouse over a grid view zooms to point
		{ ID_VIEW_DOWNFLOOR,				VK_NEXT,		0,		S|C|A,	VIEW, true },
		{ ID_VIEW_UPFLOOR,					VK_PRIOR,		0,		S|C|A,	VIEW, true },

		// in the views, once per press
		{ ID_VIEW_NEXTVIEW,					VK_TAB,			0,		C|A,	VIEW },
		{ ID_VIEW_SWAPGRIDCAM,				VK_TAB,			S,		C|A,	VIEW },
		{ ID_GRID_TOGGLE,					'0',			0,		S|C|A,	VIEW },
		{ ID_GRID_1,						'1',			0,		S|C|A,	VIEW },
		{ ID_GRID_2,						'2',			0,		S|C|A,	VIEW },
		{ ID_GRID_4,						'3',			0,		S|C|A,	VIEW },
		{ ID_GRID_8,						'4',			0,		S|C|A,	VIEW },
		{ ID_GRID_16,						'5',			0,		S|C|A,	VIEW },
		{ ID_GRID_32,						'6',			0,		S|C|A,	VIEW },
		{ ID_GRID_64,						'7',			0,		S|C|A,	VIEW },
		{ ID_GRID_128,						'8',			0,		S|C|A,	VIEW },
		{ ID_GRID_256,						'9',			0,		S|C|A,	VIEW },
		{ ID_TOOLS_DRAWBRUSHESTOOL,			'B',			0,		S|C|A,	VIEW },
		{ ID_SELECTION_DRAGEDGES,			'E',			0,		S|C|A,	VIEW },
		{ ID_SELECTION_DRAGVERTICES,		'V',			0,		S|C|A,	VIEW },
		{ ID_VIEW_HIDESHOW_HIDESELECTED,	'H',			0,		C|A,	VIEW },
		{ ID_VIEW_HIDESHOW_HIDEUNSELECTED,	'H',			S,		C|A,	VIEW },
		{ ID_SELECTION_DRAGFACES,			'F',			0,		C|A,	VIEW },
		{ ID_SELECTION_FLIPVIEW,			'F',			S,		C|A,	VIEW },
		{ ID_SELECTION_ROTATEVIEW,			'R',			0,		S|C|A,	VIEW },
		{ K_ROT45,							'R',			A,		0,		APP },
		{ K_ROTM45,							'R',			C|A,	0,		APP },
		{ ID_SELECTION_INVERT,				'I',			0,		S|C|A,	VIEW },
		{ ID_MISC_SELECTENTITYCOLOR,		'K',			0,		S|C|A,	VIEW },
		{ ID_VIEW_LEVEL,					'L',			0,		C|A,	VIEW },
		{ ID_TEXTURES_LOCK,					'L',			S,		C|A,	VIEW },
		{ ID_SELECTION_CSGMERGE,			'M',			0,		S|C|A,	VIEW },
		{ ID_SELECTION_CSGMERGE,			'M',			A,		0,		APP },
		{ ID_VIEW_ENTITY,					'N',			0,		S|C|A,	VIEW },
		{ ID_VIEW_CONSOLE,					'O',			0,		S|C|A,	VIEW },
		{ ID_VIEW_SHOWSIZEINFO,				'Q',			0,		S|C|A,	VIEW },
		{ K_GIZMO,							'W',			0,		C|A,	VIEW },
		{ ID_TEXTURES_INSPECTOR,			'S',			0,		S|C|A,	VIEW },
		{ ID_VIEW_TEXTURE,					'T',			0,		S|C|A,	VIEW },
		{ ID_TEXTURES_HIDEUNUSED,			'U',			0,		S|C|A,	VIEW },
		{ ID_SELECTION_CLIPPER,				'X',			0,		S|C|A,	VIEW },
		{ ID_SELECTION_DELETE,				VK_DELETE,		0,		S|C|A,	VIEW },
		{ ID_SELECTION_DELETE,				VK_BACK,		0,		S|C|A,	VIEW },
		{ K_PIVOTCLEAR,						VK_ESCAPE,		0,		S|C|A,	VIEW },	// first Esc drops the working pivot, the next one deselects
		{ ID_SELECTION_DESELECT,			VK_ESCAPE,		0,		S|C|A,	VIEW },
		{ ID_SELECTION_CLIPSELECTED,		VK_RETURN,		0,		S|C|A,	VIEW },
		{ ID_VIEW_CENTER,					VK_END,			0,		S|C|A,	VIEW },
		{ ID_VIEW_100,						VK_HOME,		0,		S|C|A,	VIEW },
		{ ID_VIEW_ISOLATE,					VK_OEM_2,		0,		S|C|A,	VIEW },	// this and the next four may differ on non English keyboards
		{ ID_VIEW_ISOLATE,					VK_DIVIDE,		0,		S|C|A,	VIEW },
		{ ID_VIEW_CENTERONSELECTION,		VK_OEM_5,		0,		S|C|A,	VIEW },
		{ ID_GRID_DECREASE,					VK_OEM_MINUS,	0,		S|C|A,	VIEW },
		{ ID_GRID_INCREASE,					VK_OEM_PLUS,	0,		S|C|A,	VIEW },
		{ ID_HELP_HELP,						VK_F1,			0,		S|C|A,	VIEW },
		{ ID_EDIT_MAPINFO,					VK_F2,			0,		S|C|A,	VIEW },
		{ ID_EDIT_ENTITYINFO,				VK_F3,			0,		S|C|A,	VIEW },
		{ ID_EDIT_PREFERENCES,				VK_F4,			0,		S|C|A,	VIEW },
		{ K_PIVOT,							'P',			0,		A,		VIEW },

		// in ManipTool.cpp
		{ ID_SELECTION_CLONE,				VK_SPACE,		0,		C|A,	TOOL },
		{ ID_SELECTION_ARRAY,				VK_SPACE,		S,		C|A,	TOOL },
	};

	/*
	==============================================================================

		KEY ACTIONS

	Commands that are in no menu (named here for the list), and what a key runs directly
	instead of posting its command.

	==============================================================================
	*/
	struct Act
	{
		int			id;
		const char *name;
		void		(*run)();		// null: post the command
		bool		(*when)();		// null: always; false: the key goes on to the next line that fits
		bool		stop;			// a repeating key that ends here, without trying the once-per-press lines
	};

	static int GridStep() { return (int)max(1.0f, g_qeglobals.d_nGridSize); }

	static void Moved(int bits = W_CAMERA | W_XY) { WndMain_UpdateWindows(bits); }
	static void Look(float a) { g_vCamera.Pitch(a); g_vCamera.BoundAngles(); Moved(); }
	static void TexShift(int x, int y) { g_texTool->ShiftTexture(x, y); Moved(W_SURF | W_CAMERA | W_XY); }
	static void TexScale(float x, float y) { g_texTool->ScaleTexture(x, y); Moved(W_SURF | W_CAMERA | W_XY); }
	static void TexRotate(int a) { g_texTool->RotateTexture(a); Moved(W_SURF | W_CAMERA | W_XY); }

	static bool HasFaces() { return !Selection::faces.empty(); }
	static void Grow(bool anyTex) { Selection::GrowFaces(anyTex); WndMain_UpdateWindows(W_SCENE | W_SURF); }
	static void Shrink(bool anyTex) { Selection::ShrinkFaces(anyTex); WndMain_UpdateWindows(W_SCENE | W_SURF); }

	// how the next flip or rotate is meant (they look at the modifiers when they run)
	static bool s_exact = false;
	static int s_angle = 0;

	static void Rotate(int angle)
	{
		s_exact = true;
		s_angle = angle;
		PostMessage(g_hwndMain, WM_COMMAND, ID_SELECTION_ROTATEVIEW, 0);
	}

	static const Act s_acts[] =
	{
		{ K_CAMFORWARD,		"Camera Forward",			[] { g_vCamera.Step(SPEED_MOVE, 0, 0); Moved(); } },
		{ K_CAMBACK,		"Camera Back",				[] { g_vCamera.Step(-SPEED_MOVE, 0, 0); Moved(); } },
		{ K_CAMTURNLEFT,	"Camera Turn Left",			[] { g_vCamera.Turn(SPEED_TURN); Moved(); } },
		{ K_CAMTURNRIGHT,	"Camera Turn Right",		[] { g_vCamera.Turn(-SPEED_TURN); Moved(); } },
		{ K_CAMUP,			"Camera Up",				[] { g_vCamera.Step(0, 0, SPEED_MOVE); Moved(W_CAMERA | W_XY | W_Z); } },
		{ K_CAMDOWN,		"Camera Down",				[] { g_vCamera.Step(0, 0, -SPEED_MOVE); Moved(W_CAMERA | W_XY | W_Z); } },
		{ K_CAMLOOKUP,		"Camera Look Up",			[] { Look(SPEED_TURN); } },
		{ K_CAMLOOKDOWN,	"Camera Look Down",			[] { Look(-SPEED_TURN); } },
		{ K_CAMLEFT,		"Camera Strafe Left",		[] { g_vCamera.Step(0, -SPEED_MOVE, 0); Moved(); } },
		{ K_CAMRIGHT,		"Camera Strafe Right",		[] { g_vCamera.Step(0, SPEED_MOVE, 0); Moved(); } },
		{ K_TEXUP,			"Shift Texture Up",			[] { TexShift(0, GridStep()); } },
		{ K_TEXDOWN,		"Shift Texture Down",		[] { TexShift(0, -GridStep()); } },
		{ K_TEXLEFT,		"Shift Texture Left",		[] { TexShift(GridStep(), 0); } },
		{ K_TEXRIGHT,		"Shift Texture Right",		[] { TexShift(-GridStep(), 0); } },
		{ K_TEXTALLER,		"Scale Texture Up (Y)",		[] { TexScale(0, 0.05f); } },
		{ K_TEXSHORTER,		"Scale Texture Down (Y)",	[] { TexScale(0, -0.05f); } },
		{ K_TEXWIDER,		"Scale Texture Up (X)",		[] { TexScale(0.05f, 0); } },
		{ K_TEXNARROWER,	"Scale Texture Down (X)",	[] { TexScale(-0.05f, 0); } },
		{ K_TEXROT1,		"Rotate Texture 1",			[] { TexRotate(1); } },
		{ K_TEXROTM1,		"Rotate Texture -1",		[] { TexRotate(-1); } },
		{ K_TEXROT15,		"Rotate Texture 15",		[] { TexRotate(15); } },
		{ K_TEXROTM15,		"Rotate Texture -15",		[] { TexRotate(-15); } },
		{ ID_SELECTION_GROWFACES,	"Grow Face Selection",				[] { Grow(false); },	HasFaces, true },
		{ K_GROWANY,				"Grow Face Selection (Any Texture)",	[] { Grow(true); },		HasFaces, true },
		{ ID_SELECTION_SHRINKFACES,	"Shrink Face Selection",			[] { Shrink(false); },	HasFaces, true },
		{ K_SHRINKANY,				"Shrink Face Selection (Any Texture)",	[] { Shrink(true); },	HasFaces, true },
		{ K_GIZMO,			"Move / Rotate Gizmo",		[] { ManipTool::GizmoKey(ManipTool::GZ_TRANSLATE); },
			[] { return g_cfgEditor.TransformGizmos && GetKeyState(VK_RBUTTON) >= 0; } },	// W flies the camera while the right mouse is held
		{ K_PIVOT,			"Working Pivot Under Mouse",	[] { Pivot::DropAtCursor(); } },
		{ K_PIVOTCLEAR,		"Clear Working Pivot",		[] { Pivot::Clear(); },		[] { return Pivot::Active(); } },
		{ ID_NUDGE_UP,		"Nudge Up" },
		{ ID_NUDGE_DOWN,	"Nudge Down" },
		{ ID_NUDGE_LEFT,	"Nudge Left" },
		{ ID_NUDGE_RIGHT,	"Nudge Right" },
		{ ID_SELECTION_ROTATEVIEW,	"Rotate 90 in View Under Mouse" },
		{ K_ROT45,			"Rotate 45 in View Under Mouse",	[] { Rotate(45); } },
		{ K_ROTM45,			"Rotate -45 in View Under Mouse",	[] { Rotate(-45); } },
		{ ID_SELECTION_FLIPVIEW,	"Flip in View Under Mouse" },
		{ ID_HELP_HELP,		"SlipgateEd Manual" },
		{ Prefabs::CMD_SAVE,	"Save Selection as Prefab..." },	// their menu is filled when it opens
		{ Prefabs::CMD_OPEN,	"Open Prefabs Folder" },
	};

	static const Act *FindAct(int id)
	{
		for (const Act &a : s_acts)
			if (a.id == id)
				return &a;
		return nullptr;
	}

	/*
	==============================================================================

		THE USER'S CHANGES

	s_user has the commands with their own keys. A key that is also in the table keeps its line there
	(loose modifiers and all); the others get a line in s_new, which goes before the table.

	==============================================================================
	*/
	static Edits s_user;
	static std::vector<Bind> s_new;

	static const Bind *Line(int cmd, const Key &k)		// the table's line for this key of the command
	{
		for (const Bind &b : s_binds)
			if (b.cmd == cmd && b.vk == k.vk && b.mods == k.mods)
				return &b;
		return nullptr;
	}

	static bool Has(const std::vector<Key> &keys, const Bind &b)
	{
		for (const Key &k : keys)
			if (k.vk == b.vk && k.mods == b.mods)
				return true;
		return false;
	}

	bool Fixed(const Bind &b)
	{
		return b.route == TOOL || b.vk == VK_ESCAPE;
	}

	static bool Active(const Bind &b)	// a line of the table that still counts
	{
		if (s_user.empty() || Fixed(b))
			return true;
		auto it = s_user.find(b.cmd);
		return it == s_user.end() || Has(it->second, b);
	}

	static Bind NewLine(int cmd, const Key &k)
	{
		const bool fkey = k.vk >= VK_F1 && k.vk <= VK_F24;
		const bool nav = k.vk >= VK_PRIOR && k.vk <= VK_DOWN || k.vk == VK_INSERT || k.vk == VK_DELETE || k.vk == VK_BACK || k.vk == VK_TAB || k.vk == VK_RETURN;
		Bind n = { cmd, k.vk, k.mods, 0, VIEW };
		// the views never get Alt keys; what a text field uses (letters, Ctrl+arrows) must not be an accelerator
		if (fkey || (k.mods & A) || ((k.mods & C) && !nav))
			n.route = APP;
		for (const Bind &b : s_binds)
			n.repeat = n.repeat || (b.cmd == cmd && b.repeat);
		return n;
	}

	std::vector<Bind> Of(int cmd, const Edits &e)
	{
		std::vector<Bind> out;
		auto it = e.find(cmd);
		for (const Bind &b : s_binds)
			if (b.cmd == cmd && (it == e.end() || Fixed(b)))
				out.push_back(b);
		if (it != e.end())
			for (const Key &k : it->second)
			{
				const Bind *b = Line(cmd, k);
				out.push_back(b ? *b : NewLine(cmd, k));
			}
		return out;
	}

	void Set(Edits &e, int cmd, const std::vector<Key> &keys)
	{
		std::vector<Key> table;
		for (const Bind &b : s_binds)
			if (b.cmd == cmd && !Fixed(b))
				table.push_back({ b.vk, b.mods });
		if (keys == table)
			e.erase(cmd);
		else
			e[cmd] = keys;
	}

	std::vector<int> Users(const Key &k, int cmd, const Edits &e)
	{
		std::vector<int> cmds, out;
		for (const Bind &b : s_binds)
			if (b.vk == k.vk && std::find(cmds.begin(), cmds.end(), b.cmd) == cmds.end())
				cmds.push_back(b.cmd);
		for (auto &u : e)
			if (std::find(cmds.begin(), cmds.end(), u.first) == cmds.end())
				cmds.push_back(u.first);
		const bool mine = Line(cmd, k) != nullptr;
		for (int c : cmds)
		{
			if (c == cmd || (mine && Line(c, k)))	// two lines of the table share it: + and - are for faces or the grid
				continue;
			for (const Bind &b : Of(c, e))
				if (b.vk == k.vk && b.mods == k.mods)
				{
					out.push_back(c);
					break;
				}
		}
		return out;
	}

	const char *Refuse(const Key &k)
	{
		if (k.vk == VK_ESCAPE)
			return "Esc always cancels and deselects";
		if (k.vk == VK_SPACE && !(k.mods & (C | A)))
			return "Space always clones";
		if (k.mods == A && (k.vk == VK_F4 || k.vk == VK_SPACE || k.vk == VK_TAB))
			return "Windows uses this key itself";
		if (k.vk == VK_TAB && (k.mods & (C | A)))
			return "Ctrl+Tab and Alt+Tab can't be used";
		return nullptr;
	}

	// runs the first line of the key that fits. False if none did
	static void Fire(int cmd, const Act *act)
	{
		if (act && act->run)
			act->run();
		else
			PostMessage(g_hwndMain, WM_COMMAND, cmd, 0);
	}

	static bool RunView(int vk, BYTE mods, bool repeating, const Act *&act, bool &known)
	{
		for (const Bind &b : s_binds)
		{
			if (b.route != VIEW || b.vk != vk || b.repeat != repeating || !Active(b))
				continue;
			known = true;
			if ((mods & ~b.any) != b.mods)
				continue;
			act = FindAct(b.cmd);
			if (act && act->when && !act->when())
				continue;
			s_exact = false;
			s_angle = 0;
			Fire(b.cmd, act);
			return true;
		}
		return false;
	}

	// a key the user gave or took away. False: as if nothing was changed
	static bool RunNew(int vk, BYTE mods, bool repeat)
	{
		for (const Bind &b : s_new)
		{
			if (b.route != VIEW || b.vk != vk || b.mods != mods)
				continue;
			const Act *act = FindAct(b.cmd);
			if ((repeat && !b.repeat) || (act && act->when && !act->when()))
				return true;
			s_exact = true;
			s_angle = b.cmd == ID_SELECTION_ROTATEVIEW ? 90 : 0;
			Fire(b.cmd, act);
			return true;
		}
		// Ctrl+X taken from Cut does nothing, it is not a loose X now
		bool taken = false;
		for (const Bind &b : s_binds)
			if (b.vk == vk && b.mods == mods && b.route != TOOL)
			{
				if (Active(b))
					return false;
				taken = true;
			}
		return taken;
	}

	bool Down(int vk, bool repeat)
	{
		const BYTE mods = (GetKeyState(VK_SHIFT) < 0 ? S : 0) | (GetKeyState(VK_CONTROL) < 0 ? C : 0) | (GetKeyState(VK_MENU) < 0 ? A : 0);
		const Act *act = nullptr;
		bool known = false;

		if (!s_user.empty() && RunNew(vk, mods, repeat))
			return true;
		if (RunView(vk, mods, true, act, known) && act && act->stop)
			return true;
		if (repeat)
			return true;
		// a key that only repeats counts as not handled on its first press, as it always has;
		// one with a once-per-press line counts as handled even when no line fits
		known = false;
		return RunView(vk, mods, false, act, known) || known;
	}

	bool OnCommand(int id, bool fromKey)
	{
		const bool view = id == ID_SELECTION_ROTATEVIEW || id == ID_SELECTION_FLIPVIEW;
		if (fromKey || !view)
		{
			s_exact = fromKey && view;
			s_angle = fromKey && id == ID_SELECTION_ROTATEVIEW ? 90 : 0;
		}
		if (!fromKey && (id < K_FIRST || id >= K_END))
			return false;
		const Act *act = FindAct(id);
		if (!act || !act->run)
			return false;
		if (!act->when || act->when())
			act->run();
		return true;
	}

	bool Exact() { return s_exact; }
	int Angle() { return s_angle; }

	/*
	==============================================================================

		ACCELERATORS, EXT KEYS

	==============================================================================
	*/
	static HACCEL s_accel = nullptr;

	HACCEL Accelerators()
	{
		if (s_accel)
			return s_accel;
		std::vector<ACCEL> list;
		std::vector<Bind> all = s_new;	// first: the first one of a key wins
		for (const Bind &b : s_binds)
			if (Active(b))
				all.push_back(b);
		for (const Bind &b : all)
		{
			if (b.route != APP)
				continue;
			ACCEL a = {};
			a.fVirt = FVIRTKEY | FNOINVERT | b.mods;
			a.key = b.vk;
			a.cmd = (WORD)b.cmd;
			list.push_back(a);
		}
		s_accel = CreateAcceleratorTableA(list.data(), (int)list.size());
		return s_accel;
	}

	static void DropAccelerators()	// made again at the next key
	{
		if (s_accel)
			DestroyAcceleratorTable(s_accel);
		s_accel = nullptr;
	}

	const Edits &Current() { return s_user; }

	static void Use(const Edits &e)
	{
		s_user = e;
		s_new.clear();
		for (auto &u : s_user)
			for (const Key &k : u.second)
				if (!Line(u.first, k))
					s_new.push_back(NewLine(u.first, k));
		DropAccelerators();
	}

	void Apply(const Edits &e)
	{
		Use(e);
		LabelMenu(GetMenu(g_hwndMain), true);
	}

	// "40012=2.68,0.112;@Dump Selection to Console=;": command = modifiers.key, ... in numbers.
	// commands of ExtCmd.h by their label, their ids change from build to build
	static std::string Clean(std::string s)
	{
		for (char &c : s)
			if (strchr("\"\\;=@", c))
				c = '_';
		return s;
	}

	std::string Save()
	{
		std::string out;
		for (auto &u : s_user)
		{
			const char *label = Ext::Label(u.first);
			out += (label ? "@" + Clean(label) : std::to_string(u.first)) + "=";
			for (size_t i = 0; i < u.second.size(); i++)
				out += (i ? "," : "") + std::to_string(u.second[i].mods) + "." + std::to_string(u.second[i].vk);
			out += ";";
		}
		return out;
	}

	void Load(const std::string &text)
	{
		Edits e;
		for (size_t at = 0; at < text.size(); )
		{
			const size_t end = std::min<size_t>(text.find(';', at), text.size());
			const std::string one = text.substr(at, end - at);
			at = end + 1;
			const size_t eq = one.find('=');
			if (eq == std::string::npos || !eq)
				continue;
			const int cmd = one[0] == '@' ? Ext::Find(one.substr(1, eq - 1)) : atoi(one.c_str());
			if (cmd <= 0)
				continue;
			std::vector<Key> keys;
			for (const char *p = one.c_str() + eq + 1; *p; )
			{
				const int mods = atoi(p);
				const char *dot = strchr(p, '.');
				const int vk = dot ? atoi(dot + 1) : 0;
				const Key k = { (WORD)vk, (BYTE)(mods & (S | C | A)) };
				if (vk > 0 && vk < 256 && !Refuse(k) && std::find(keys.begin(), keys.end(), k) == keys.end())
					keys.push_back(k);
				p = strchr(p, ',');
				if (!p)
					break;
				p++;
			}
			Set(e, cmd, keys);
		}
		Use(e);
	}

	// "Ctrl+Shift+D" -> virtual key + modifiers. false if unparseable.
	static bool Parse(const char *text, WORD &vk, BYTE &mods)
	{
		vk = 0;
		mods = 0;
		std::string s = text, tok;
		s += '+';
		for (char c : s)
		{
			if (c != '+') { tok += c; continue; }
			if (tok.empty()) continue;
			std::string t;
			for (char x : tok) t += (char)toupper((unsigned char)x);
			if (t == "CTRL")		mods |= C;
			else if (t == "ALT")	mods |= A;
			else if (t == "SHIFT")	mods |= S;
			else if (t.size() == 1 && ((t[0] >= 'A' && t[0] <= 'Z') || (t[0] >= '0' && t[0] <= '9')))
				vk = (WORD)t[0];
			else if (t.size() >= 2 && t[0] == 'F' && atoi(t.c_str() + 1) >= 1 && atoi(t.c_str() + 1) <= 12)
				vk = (WORD)(VK_F1 + atoi(t.c_str() + 1) - 1);
			else if (t == "DEL" || t == "DELETE")	vk = VK_DELETE;
			else if (t == "INS" || t == "INSERT")	vk = VK_INSERT;
			else if (t == "HOME")	vk = VK_HOME;
			else if (t == "END")	vk = VK_END;
			else if (t == "PGUP")	vk = VK_PRIOR;
			else if (t == "PGDN")	vk = VK_NEXT;
			else
				return false;
			tok.clear();
		}
		return vk != 0;
	}

	struct ExtKey { int cmd; std::string label; };
	static std::vector<ExtKey> s_ext;

	void Add(int cmd, const char *label, const char *key)
	{
		Bind n = { cmd, 0, 0, 0, APP };
		if (!Parse(key, n.vk, n.mods))
		{
			Log::Warning((std::string("Ext command '") + label + "': bad shortcut '" + key + "'\n").c_str());
			return;
		}
		for (const Bind &b : s_binds)
		{
			if (b.route == APP && b.vk == n.vk && b.mods == n.mods)
			{
				Log::Warning((std::string("Ext command '") + label + "': shortcut " + key + " is already used\n").c_str());
				return;
			}
		}
		s_binds.push_back(n);
		s_ext.push_back({ cmd, label });
		DropAccelerators();
	}

	/*
	==============================================================================

		TEXTS

	==============================================================================
	*/
	static std::string KeyName(WORD vk)
	{
		if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9'))
			return std::string(1, (char)vk);
		if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9)
			return "Num " + std::to_string(vk - VK_NUMPAD0);
		if (vk >= VK_F1 && vk <= VK_F24)
			return "F" + std::to_string(vk - VK_F1 + 1);
		switch (vk)
		{
		case VK_UP:			return "Up";
		case VK_DOWN:		return "Down";
		case VK_LEFT:		return "Left";
		case VK_RIGHT:		return "Right";
		case VK_HOME:		return "Home";
		case VK_END:		return "End";
		case VK_PRIOR:		return "Page Up";
		case VK_NEXT:		return "Page Down";
		case VK_INSERT:		return "Insert";
		case VK_DELETE:		return "Del";
		case VK_BACK:		return "Backspace";
		case VK_TAB:		return "Tab";
		case VK_RETURN:		return "Enter";
		case VK_ESCAPE:		return "Esc";
		case VK_SPACE:		return "Space";
		case VK_ADD:		return "Num +";
		case VK_SUBTRACT:	return "Num -";
		case VK_DIVIDE:		return "Num /";
		case VK_MULTIPLY:	return "Num *";
		case VK_DECIMAL:	return "Num .";
		case VK_CLEAR:		return "Num 5 (NumLock off)";
		case VK_OEM_PLUS:	return "+";
		case VK_OEM_MINUS:	return "-";
		case VK_OEM_COMMA:	return ",";
		case VK_OEM_PERIOD:	return ".";
		case VK_OEM_2:		return "/";
		case VK_OEM_4:		return "[";
		case VK_OEM_5:		return "\\";
		case VK_OEM_6:		return "]";
		}
		// the rest (; ' ` and what other keyboards have) as this keyboard prints it
		const UINT ch = MapVirtualKeyA(vk, MAPVK_VK_TO_CHAR) & 0xFF;
		if (ch > ' ')
			return std::string(1, (char)toupper(ch));
		char buf[64] = "";
		if (GetKeyNameTextA(MapVirtualKeyA(vk, MAPVK_VK_TO_VSC) << 16, buf, sizeof(buf)) > 0)
			return buf;
		return "Key " + std::to_string(vk);
	}

	static std::string ModText(BYTE mods)
	{
		return std::string(mods & C ? "Ctrl+" : "") + (mods & A ? "Alt+" : "") + (mods & S ? "Shift+" : "");
	}

	std::string Text(const Bind &b)
	{
		return b.show ? b.show : ModText(b.mods) + KeyName(b.vk);
	}

	std::string Text(const Key &k)
	{
		return ModText(k.mods) + KeyName(k.vk);
	}

	std::string Text(int cmd)
	{
		const std::vector<Bind> all = Of(cmd, s_user);
		return all.empty() ? "" : Text(all[0]);
	}

	std::string Tab(int cmd)
	{
		const std::string key = Text(cmd);
		return key.empty() ? "" : "\t" + key;
	}

	// "Del or Backspace", "Ctrl+N", "\\": a shortcut someone typed
	static bool IsKeyText(std::string s)
	{
		size_t at;
		while ((at = s.find(" or ")) != std::string::npos)
			if (!IsKeyText(s.substr(0, at)))
				return false;
			else
				s = s.substr(at + 4);
		for (const Bind &b : s_binds)
			if (Text(b) == s)
				return true;
		return false;
	}

	std::string Tip(int cmd, const char *text)
	{
		std::string s = text;
		const size_t at = s.rfind('(');
		if (at != std::string::npos && s.back() == ')' && IsKeyText(s.substr(at + 1, s.size() - at - 2)))
			s.erase(at);
		while (!s.empty() && s.back() == ' ')
			s.pop_back();
		const std::string key = Text(cmd);
		if (!key.empty() && !s.empty())
			s += " (" + key + ")";
		return s;
	}

	std::string TextAll(int cmd)
	{
		std::string out;
		for (const Bind &b : Of(cmd, s_user))
			out += (out.empty() ? "" : " / ") + Text(b);
		return out;
	}

	std::string TextOf(const std::vector<int> &cmds)
	{
		std::vector<Bind> list;
		size_t none = 0;
		for (int c : cmds)
		{
			const std::vector<Bind> all = Of(c, s_user);
			none += all.empty();
			list.push_back(all.empty() ? Bind() : all[0]);
		}
		if (none == list.size())
			return "";
		if (none)
		{	// "Up / none"
			std::string out;
			for (const Bind &b : list)
				out += (out.empty() ? "" : " / ") + (b.vk ? Text(b) : std::string("none"));
			return out;
		}

		bool sameMods = true, digits = true, arrows = list.size() == 4;
		for (size_t i = 0; i < list.size(); i++)
		{
			sameMods = sameMods && list[i].mods == list[0].mods && !list[i].show;
			digits = digits && list[i].vk >= '0' && list[i].vk <= '9' && list[i].vk == list[0].vk + i;
			arrows = arrows && list[i].vk >= VK_LEFT && list[i].vk <= VK_DOWN;	// four next to each other: 37-40
			for (size_t k = 0; k < i; k++)
				arrows = arrows && list[k].vk != list[i].vk;
		}
		if (sameMods && digits && list.size() > 4)
			return ModText(list[0].mods) + KeyName(list[0].vk) + "-" + KeyName(list.back().vk);
		if (sameMods && arrows)
			return ModText(list[0].mods) + "arrows";

		std::string out;
		for (size_t i = 0; i < list.size(); i++)
			out += (i ? " / " : "") + (i && sameMods ? KeyName(list[i].vk) : Text(list[i]));
		return out;
	}

	std::string ExtList()
	{
		std::string out;
		for (const ExtKey &e : s_ext)
			if (!Text(e.cmd).empty())
				out += TextAll(e.cmd) + "\t" + e.label + "\r\n";
		return out;
	}

	/*
	==============================================================================

		MENUS

	==============================================================================
	*/
	static std::string ItemText(HMENU menu, int pos)
	{
		char buf[256] = "";
		GetMenuStringA(menu, pos, buf, sizeof(buf), MF_BYPOSITION);
		return buf;
	}

	static std::string NoAmp(const std::string &s)
	{
		std::string out;
		for (char c : s)
			if (c != '&')
				out += c;
		return out;
	}

	struct MenuKey { std::string made, put; };		// the shortcut text an item came with, the one we gave it
	static std::map<std::pair<HMENU, int>, MenuKey> s_menuKeys;	// main menu

	static bool InTable(int cmd)
	{
		for (const Bind &b : s_binds)
			if (b.cmd == cmd)
				return true;
		return false;
	}

	void LabelMenu(HMENU menu, bool add)
	{
		const int n = GetMenuItemCount(menu);
		for (int i = 0; i < n; i++)
		{
			if (HMENU sub = GetSubMenu(menu, i))
			{
				LabelMenu(sub, add);
				continue;
			}
			const int id = (int)GetMenuItemID(menu, i);
			const std::string old = ItemText(menu, i);
			const size_t tab = old.find('\t');
			const std::string has = tab == std::string::npos ? "" : old.substr(tab + 1);
			if (has.empty() && !add)
				continue;
			// what the item was made with: a mnemonic (Grid 1, "\t&1"), a note ("= (Shift: any texture)") or a mouse way ("RMB icon")
			MenuKey fresh = { has, has };
			MenuKey &item = add ? s_menuKeys.insert({ { menu, id }, fresh }).first->second : fresh;
			const std::string &made = item.made;
			const std::string key = Text(id), plain = NoAmp(made);
			std::string want = made;
			if (key.empty())
			{
				if (InTable(id))
					want = "";
				else if (has != item.put)
					continue;	// not ours
			}
			else if (plain != key && plain.compare(0, key.size() + 1, key + " "))
				want = key;
			if (want == has)
				continue;
			item.put = want;
			std::string text = old.substr(0, tab) + (want.empty() ? "" : "\t" + want);
			MENUITEMINFOA mi = { sizeof(mi) };
			mi.fMask = MIIM_STRING;
			mi.dwTypeData = &text[0];
			SetMenuItemInfoA(menu, i, TRUE, &mi);
		}
	}

	static void ListMenu(HMENU menu, const std::string &path, std::vector<Command> &out)
	{
		const int n = GetMenuItemCount(menu);
		for (int i = 0; i < n; i++)
		{
			const std::string full = ItemText(menu, i);
			const std::string name = NoAmp(full.substr(0, full.find('\t')));
			if (HMENU sub = GetSubMenu(menu, i))
			{
				ListMenu(sub, path.empty() ? name : path + " > " + name, out);
				continue;
			}
			const int id = (int)GetMenuItemID(menu, i);
			// not the lists that change: recent files, prefabs, entity categories, saved layouts
			const bool plain = (id >= 40000 && id < K_FIRST) || (id >= 0xE100 && id < 0xE200);	// 0xE1xx: New, Open, Copy... (standard ids)
			if (!plain || id == ID_FILTER_CATEGORIES || id == ID_WINDOW_SPLITPANES || (id >= ID_WINDOW_PRESET0 && id < ID_WINDOW_PRESET0 + 32))
				continue;
			bool have = false;
			for (const Command &c : out)
				have = have || c.id == id;
			if (!have)
				out.push_back({ id, name, path });
		}
	}

	std::vector<Command> Commands()
	{
		std::vector<Command> out;
		ListMenu(GetMenu(g_hwndMain), "", out);
		for (const Act &a : s_acts)
		{
			bool have = false;
			for (const Command &c : out)
				have = have || c.id == a.id;
			if (!have)
				out.push_back({ a.id, a.name, "Keyboard" });
		}
		return out;
	}
}
