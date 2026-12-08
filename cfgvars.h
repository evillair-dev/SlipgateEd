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
	int		GridSize;		// grid step, remembered between sessions
	int		FogOn;			// 3D fog, View > Toggle > Fog
	int		FogDist;		// where the fog is solid, in units (when the map has no fog key)
	int		EnhancedLighting;	// the toolbar toggle: the light preview, shadows and contrast only apply while on
	int		UIFontSize;		// pixel height of the UI font (needs a restart)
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
	int		KeepLightModels;	// Lights filtered: their 3D models stay
	int		ToolbarSize;	// icon size in percent, read at startup

	float	Gamma;
	float	Brightness;

	int		PathlineMode;
	bool	HideUnusedTextures;

	bool	ShowAxis;
	bool	ShowBlocks;
	bool	ShowCameraGrid;
	bool	ShowCoordinates;
	bool	ShowLightRadius;
	bool	ShowMapBoundary;
	bool	ShowNames;
	bool	ShowSizeInfo;
	bool	ShowWorkzone;
	bool	ShowAngles;
	bool	ShowGroupNames;
	bool	ShowMonsterHulls;

	// toggles that live in g_qeglobals while running
	bool	TextureLock;
	bool	SnapToGrid;
	bool	ShowGrid;
};

struct qecfgEditor_t
{
	std::string QuakePath;
	bool LogConsole;
	bool LoadLastMap;
	int	AutosaveTime;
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
	int	CloneDist;		// Space clone distance, units; 0 = grid size
	int	MouseSpeed;	// percent, scales 3D look and orbit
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
		entityFiles("$EQD/fgds/Quake.fgd"), entityFiles2(""),
		wadPath("$QUAKE\\id1\\gfx\\"), defaultWads("start.wad"), fallbackWad("zznetCom.wad"), paletteFile(""),
		extTargets(false)
	{}
};

extern qecfgUI_t g_cfgUI;
extern qecfgEditor_t g_cfgEditor;
extern qecfgProject_t g_project;	// not saved, paths with macros expanded
extern qecfgColors_t g_colors;
