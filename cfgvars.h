#pragma once

#include "mathlib.h"

enum class cloneMode { OFFSET, INPLACE, DRAG };
enum class cameraMode { CLASSIC, WASD };
enum class texProjectMode { AXIAL, FACE };
enum class drawMode { WIRE, FLAT, TEXTURED };

struct qecfgUI_t
{
	int		TextureMode;	// filtering: index into g_textureModes (GLTexture.cpp)
	int		Anisotropy;		// 1 (off), 2, 4, 8 or 16
	int		FieldOfView;	// 3D view, horizontal, degrees
	float	GridSize;		// grid step, remembered between sessions
	int		FogOn;			// 3D fog, View > Toggle > Fog
	int		FogDist;		// where the fog is solid, in units (when the map has no fog key)
	int		EnhancedLighting;	// the toolbar toggle: the light preview, shadows and contrast only apply while on
	int		UIFontSize;		// pixel height of the UI font (needs a restart)
	int		ToolOpacity;	// 3D view: opacity of clip, hint, trigger and skip brushes, percent (textured and Gray Box)
	int		QuickBlend;		// Quick Light: 0 = lightmaps only, 100 = the enhanced lighting only, percent
	int		SkyAmbient;		// extra flat light from the map's sky keys, percent (30 = default)
	int		Contrast;		// light preview: how much the areas no light reaches are darkened, percent
	int		LightShadows;	// light preview shadows: 0 off, 1 low (per face), 2 high (per corner)
	int		LightPreview;	// 3D light entity preview strength, percent: 0 = off
	int		ShadeStrength;	// 3D fake lighting contrast, percent: 0 = the old mild look
	int		Antialiasing;	// multisample count: 0, 2, 4 or 8; read at startup
	int		DrawMode;		// wireframe/flat/textured
	int		ViewFilter;
	int		Stipple;
	int		RadiantLights;
	int		GrayEdges;	// Gray Box: outline every face
	int		KeepLightModels;	// Lights filtered: their 3D models stay
	int		ToolbarSize;	// icon size in percent, read at startup
	int		ToolbarPos;		// which side of the window the toolbar is on: TOOLBAR_TOP, _BOTTOM, _LEFT, _RIGHT (WndMain.h)
	int		ToolbarAlign;	// where the buttons sit in their row or column: 0 left / top, 1 center, 2 right / bottom
	std::string	PlayerAnim;	// the player's animation in the 3D view ("" = none, the still pose)
	int		SelOutline;	// selected entity models get an outline instead of a tint
	int		GhostAnim;	// links and ghosts animate (flowing dots, pulses)
	int		LightAutoOff;	// Enhanced 3D Lighting turns itself off on a software renderer or when the first lit frames are too slow

	float	Gamma;
	float	Brightness;

	int		PathlineMode;
	bool	HideUnusedTextures;
	bool	ActiveViewFrame;	// a thin orange frame round the 3D/2D view last clicked
	bool	PanelsDocked;	// off: Entity, Surface, Textures and Layers float together in one window (tiled layout)

	bool	ShowAxis;
	bool	ShowBlocks;
	bool	ShowCameraGrid;
	bool	ShowCoordinates;
	bool	ShowLightRadius;
	bool	ShowMapBoundary;
	bool	ShowNames;
	bool	ShowSizeInfo;
	bool	SizeInfoColors;	// x red, y green, z blue instead of the selection colour
	bool	ShowWorkzone;
	bool	ShowAngles;
	bool	ShowGroupNames;
	bool	ShowNotes;		// editor_text notes in 3D
	bool	UpdateCheck;	// check for a newer version at startup
	bool	ShowGroupWire;	// the purple wireframe over grouped brushes in 3D
	bool	HideOccluded;	// vertex/edge/face mode in 3D: hide the handles and outline lines behind the surface
	bool	ShowMonsterHulls;

	// toggles that live in g_qeglobals while running
	bool	TextureLock;
	bool	TextureVertexLock;	// textures follow vertex/edge drags
	bool	SnapToGrid;
	bool	ShowGrid;
};

struct qecfgEditor_t
{
	std::string QuakePath;
	std::string Shortcuts;	// the changed keyboard shortcuts (Keys::Save)
	bool LogConsole;
	bool LoadLastMap;
	int	AutosaveTime;
	int	BackupCount;	// rolling .bakN copies kept on save, 0 = none
	bool Autosave;

	int	MapSize;
	int	UndoLevels;
	bool BrushPrecision;
	bool VFEModesExclusive;
	int TexProjectionMode;

	bool CubicClip;
	int	CubicScale;
	int	CameraSpeed;
	bool NewMapValve;	// new maps start as Valve220
	bool CloneToMouse;	// Space clone goes toward the mouse
	bool TransformBox2D;	// 2D views: 8-handle scale box on the selection
	bool ExtrudeGroup;	// multi-face extrude: the new pieces are made one group
	bool TransformGizmos;	// W/Q/R pick a translate/skew/rotate gizmo for the selection
	int	CloneDist;		// Space clone distance, units; 0 = grid size
	int	MouseSpeed;	// percent, scales 3D look and orbit
	int	NameDist;	// 3D view: entity names fade out toward this distance, units
};

struct qecfgColors_t
{
	std::string name;
	vec3 brush,
		selection,
		tool,
		camBackground,
		camGrid,
		gridBackground,
		gridMinor,
		gridMajor,
		gridBlock,
		gridText,
		texBackground,
		texText;
	vec3 grayBase = vec3(73 / 255.0f, 79 / 255.0f, 81 / 255.0f),	// Gray Box: the colour of the faces
		grayWire = vec3(31 / 255.0f, 34 / 255.0f, 36 / 255.0f);	// and of the grid lines on them
	vec3 grayEdge = vec3(23 / 255.0f),	// Gray Box: the outline of each face
		graySelBrush = vec3(1.0f, 0.55f, 0.04f),	// Gray Box: the wireframe of a selected brush
		graySelFace = vec3(1.0f),				// and of a selected face
		groupWire = vec3(0.72f, 0.42f, 1.0f),		// group outlines and names
		groupSelected = vec3(0.86f, 0.22f, 0.22f),
		doorTravel = vec3(0.2f, 0.8f, 1.0f),		// helpers drawn over the map
		platTravel = vec3(1.0f, 0.55f, 0.1f),
		trainPath = vec3(0.7f, 1.0f, 0.3f),
		monsterHull = vec3(1.0f, 0.55f, 0.85f),
		jumpArc = vec3(0.2f, 0.85f, 1.0f);
	vec3 faceSelection = vec3(1.0f, 0.85f, 0.2f);	// outline of a selected face in the 3D view
};

struct qecfgProject_t
{
	std::string	name,
				basePath,
				mapPath,
				autosaveFile,
				entityFiles,
				entityFiles2,
				wadPath,
				defaultWads,
				fallbackWad,	// always loaded, under the map's wads: special textures (trigger, clip, skip...)
				paletteFile;
	bool	extTargets;

	qecfgProject_t() :
		name("Quake"), basePath("$QUAKE/id1/"), mapPath("$QUAKE/id1/maps/"), 
		autosaveFile("$QUAKE/id1/maps/autosave.map"), 
		entityFiles("$SGE/fgds/Quake.fgd"), entityFiles2(""),
		wadPath("$QUAKE\\id1\\gfx\\"), defaultWads("start.wad"), fallbackWad("zznetCom.wad"), paletteFile(""),
		extTargets(false)
	{}
};

extern qecfgUI_t g_cfgUI;
extern qecfgEditor_t g_cfgEditor;
extern qecfgProject_t g_project;	// not saved, paths with macros expanded
extern qecfgColors_t g_colors;
