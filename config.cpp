//==============================
//	config.cpp
//==============================

#include "pre.h"
#include "ColorTable.h"
#include "qedefs.h"
#include "strlib.h"
#include "cmdlib.h"
#include "Config.h"
#include "ConfigReader.h"
#include "WndConfig.h"
#include "UpdateCheck.h"
#include "IO.h"

#include <algorithm>

Config::Config() { /*Defaults();*/ }
Config::~Config() {}

qecfgUI_t g_cfgUI;
qecfgEditor_t g_cfgEditor;
qecfgProject_t g_project;
qecfgColors_t g_colors;

Config	g_qeconfig;
bool	g_perfFirstRun = false;	// no settings file at startup: main.cpp picks a performance level (PerfProfile.h)

// here we are, a big dumbass flat global list of cvars, just like every id engine

// ui/drawing vars:
ConfigVarInt	cfgv_RenderMode(g_cfgUI.TextureMode, "TextureMode", 1);	// pixelated
ConfigVarInt	cfgv_Anisotropy(g_cfgUI.Anisotropy, "Anisotropy", 1);
ConfigVarInt	cfgv_FieldOfView(g_cfgUI.FieldOfView, "FieldOfView", 90);
ConfigVarInt	cfgv_ShadeStrength(g_cfgUI.ShadeStrength, "ShadeStrength", 50);
ConfigVarFloat	cfgv_GridSize(g_cfgUI.GridSize, "GridSize", 32);
ConfigVarInt	cfgv_FogOn(g_cfgUI.FogOn, "FogOn", 0);
ConfigVarInt	cfgv_FogDist(g_cfgUI.FogDist, "FogDist", 2048);
ConfigVarInt	cfgv_EnhancedLighting(g_cfgUI.EnhancedLighting, "EnhancedLighting", 0);	// off for new installs: a weak GPU froze on it
ConfigVarInt	cfgv_LightAutoOff(g_cfgUI.LightAutoOff, "LightAutoOff", 1);
ConfigVarInt	cfgv_GhostAnim(g_cfgUI.GhostAnim, "GhostAnim", 1);
ConfigVarInt	cfgv_SelOutline(g_cfgUI.SelOutline, "SelOutline", 1);
ConfigVarInt	cfgv_UIFontSize(g_cfgUI.UIFontSize, "UIFontSize", 13);
ConfigVarInt	cfgv_Contrast(g_cfgUI.Contrast, "Contrast", 50);
ConfigVarInt	cfgv_SkyAmbient(g_cfgUI.SkyAmbient, "SkyAmbient", 20);
ConfigVarInt	cfgv_QuickBlend(g_cfgUI.QuickBlend, "QuickBlend", 20);
ConfigVarInt	cfgv_ToolOpacity(g_cfgUI.ToolOpacity, "ToolBrushOpacity", 40);
ConfigVarInt	cfgv_LightShadows(g_cfgUI.LightShadows, "LightShadows", 0);
ConfigVarInt	cfgv_LightPreview(g_cfgUI.LightPreview, "LightPreview", 50);
ConfigVarInt	cfgv_Antialiasing(g_cfgUI.Antialiasing, "Antialiasing", 0);
ConfigVarInt	cfgv_DrawMode(g_cfgUI.DrawMode, "DrawMode", 2);
ConfigVarInt	cfgv_ViewFilter(g_cfgUI.ViewFilter, "ViewFilter", BFL_HIDDEN);
std::string g_hiddenEntCats;	// View > Filter: entity categories hidden (EntFilter.cpp)
ConfigVarString	cfgv_HiddenEntCats(g_hiddenEntCats, "HiddenEntCats", "");
ConfigVarInt	cfgv_Stipple(g_cfgUI.Stipple, "Stipple", 1);
ConfigVarInt	cfgv_RadiantLights(g_cfgUI.RadiantLights, "RadiantLights", 1);
ConfigVarInt	cfgv_GrayEdges(g_cfgUI.GrayEdges, "GrayEdges", 1);
ConfigVarInt	cfgv_KeepLightModels(g_cfgUI.KeepLightModels, "KeepLightModels", 0);
ConfigVarInt	cfgv_ToolbarSize(g_cfgUI.ToolbarSize, "ToolbarSize", 150);
ConfigVarInt	cfgv_ToolbarPos(g_cfgUI.ToolbarPos, "ToolbarPos", 0);
ConfigVarInt	cfgv_ToolbarAlign(g_cfgUI.ToolbarAlign, "ToolbarAlign", 0);
ConfigVarFloat	cfgv_Gamma(g_cfgUI.Gamma, "Gamma", 0.8f);
ConfigVarFloat	cfgv_Brightness(g_cfgUI.Brightness, "Brightness", 1.1f);
ConfigVarInt	cfgv_PathlineMode(g_cfgUI.PathlineMode, "PathMode", 1);
ConfigVarBool	cfgv_HideUnusedTextures(g_cfgUI.HideUnusedTextures, "HideUnusedTextures", 1);
ConfigVarBool	cfgv_ActiveViewFrame(g_cfgUI.ActiveViewFrame, "ActiveViewFrame", 0);
ConfigVarBool	cfgv_PanelsDocked(g_cfgUI.PanelsDocked, "PanelsDocked", 1);

ConfigVarBool	cfgv_ShowAxis(g_cfgUI.ShowAxis, "ShowAxis", 0);
ConfigVarBool	cfgv_ShowBlocks(g_cfgUI.ShowBlocks, "ShowBlocks", 0);
ConfigVarBool	cfgv_ShowCameraGrid(g_cfgUI.ShowCameraGrid, "ShowCameraGrid", 0);
ConfigVarBool	cfgv_ShowCoordinates(g_cfgUI.ShowCoordinates, "ShowCoordinates", 1);
ConfigVarBool	cfgv_ShowLightRadius(g_cfgUI.ShowLightRadius, "ShowLightRadius", 0);
ConfigVarBool	cfgv_ShowMapBoundary(g_cfgUI.ShowMapBoundary, "ShowMapBoundary", 1);
ConfigVarBool	cfgv_ShowNames(g_cfgUI.ShowNames, "ShowNames", 0);
ConfigVarBool	cfgv_ShowSizeInfo(g_cfgUI.ShowSizeInfo, "ShowSizeInfo", 1);
ConfigVarBool	cfgv_SizeInfoColors(g_cfgUI.SizeInfoColors, "SizeInfoColors", 0);
ConfigVarBool	cfgv_ShowWorkzone(g_cfgUI.ShowWorkzone, "ShowWorkzone", 0);
ConfigVarBool	cfgv_ShowAngles(g_cfgUI.ShowAngles, "ShowAngles", 1);
ConfigVarBool	cfgv_ShowGroupNames(g_cfgUI.ShowGroupNames, "ShowGroupNames", 1);
ConfigVarBool	cfgv_ShowGroupWire(g_cfgUI.ShowGroupWire, "ShowGroupWire", 1);
ConfigVarBool	cfgv_ShowNotes(g_cfgUI.ShowNotes, "ShowNotes", 1);
ConfigVarBool	cfgv_UpdateCheck(g_cfgUI.UpdateCheck, "UpdateCheck", 1);
ConfigVarString	cfgv_UpdateSeen(g_updateSeen, "UpdateSeen", "");
ConfigVarString	cfgv_PlayerAnim(g_cfgUI.PlayerAnim, "PlayerAnim", "none");
ConfigVarBool	cfgv_HideOccluded(g_cfgUI.HideOccluded, "HideOccluded", 1);
ConfigVarBool	cfgv_ShowMonsterHulls(g_cfgUI.ShowMonsterHulls, "ShowMonsterHulls", 0);
ConfigVarBool	cfgv_TextureLock(g_cfgUI.TextureLock, "TextureLock", 1);
ConfigVarBool	cfgv_TextureVertexLock(g_cfgUI.TextureVertexLock, "TextureVertexLock", 0);
ConfigVarBool	cfgv_SnapToGrid(g_cfgUI.SnapToGrid, "SnapToGrid", 1);
ConfigVarBool	cfgv_ShowGrid(g_cfgUI.ShowGrid, "ShowGrid", 1);

ConfigVar* const cfgUIVars[] = {
	&cfgv_RenderMode,
	&cfgv_Anisotropy,
	&cfgv_FieldOfView,
	&cfgv_ShadeStrength,
	&cfgv_GridSize,
	&cfgv_FogOn,
	&cfgv_FogDist,
	&cfgv_EnhancedLighting,
	&cfgv_LightAutoOff,
	&cfgv_GhostAnim,
	&cfgv_SelOutline,
	&cfgv_PlayerAnim,
	&cfgv_UIFontSize,
	&cfgv_Contrast,
	&cfgv_SkyAmbient,
	&cfgv_QuickBlend,
	&cfgv_ToolOpacity,
	&cfgv_LightShadows,
	&cfgv_LightPreview,
	&cfgv_Antialiasing,
	&cfgv_DrawMode,
	&cfgv_ViewFilter,
	&cfgv_HiddenEntCats,
	&cfgv_Stipple,
	&cfgv_RadiantLights,
	&cfgv_KeepLightModels,
	&cfgv_GrayEdges,
	&cfgv_ToolbarSize,
	&cfgv_ToolbarPos,
	&cfgv_ToolbarAlign,
	&cfgv_Gamma,
	&cfgv_Brightness,
	&cfgv_PathlineMode,
	&cfgv_HideUnusedTextures,
	&cfgv_ActiveViewFrame,
	&cfgv_PanelsDocked,

	&cfgv_ShowAxis,
	&cfgv_ShowBlocks,
	&cfgv_ShowCameraGrid,
	&cfgv_ShowCoordinates,
	&cfgv_ShowLightRadius,
	&cfgv_ShowMapBoundary,
	&cfgv_ShowNames,
	&cfgv_ShowSizeInfo,
	&cfgv_SizeInfoColors,
	&cfgv_ShowWorkzone,
	&cfgv_ShowAngles,
	&cfgv_ShowGroupNames,
	&cfgv_ShowGroupWire,
	&cfgv_ShowNotes,
	&cfgv_UpdateCheck,
	&cfgv_UpdateSeen,
	&cfgv_HideOccluded,
	&cfgv_ShowMonsterHulls,

	&cfgv_TextureLock,
	&cfgv_TextureVertexLock,
	&cfgv_SnapToGrid,
	&cfgv_ShowGrid
};
const int cfgUIVarCount = sizeof(cfgUIVars) / sizeof(ConfigVar*);

// editor/env vars:
std::string g_buildCfg;	// File > Build Settings (tools, game, profiles, Quick Light), the sge_build.ini text kept in the settings file so it survives a rebuild
ConfigVarString	cfgv_BuildSettings(g_buildCfg, "BuildSettings", "");
ConfigVarString	cfgv_QuakePath(g_cfgEditor.QuakePath, "QuakePath", "c:/quake/");
ConfigVarBool	cfgv_LogConsole(g_cfgEditor.LogConsole, "LogConsole", 1);	// on for the betas: testers can send sge.log
ConfigVarBool	cfgv_LoadLastMap(g_cfgEditor.LoadLastMap, "LoadLastMap", 1);
ConfigVarInt	cfgv_AutosaveTime(g_cfgEditor.AutosaveTime, "AutosaveTime", 5);
ConfigVarBool	cfgv_Autosave(g_cfgEditor.Autosave, "Autosave", 1);
ConfigVarInt	cfgv_BackupCount(g_cfgEditor.BackupCount, "BackupCount", 3);

ConfigVarInt	cfgv_MapSize(g_cfgEditor.MapSize, "MapSize", 8192);
ConfigVarInt	cfgv_UndoLevels(g_cfgEditor.UndoLevels, "UndoLevels", 32);
ConfigVarBool	cfgv_BrushPrecision(g_cfgEditor.BrushPrecision, "BrushPrecision", 0);
ConfigVarBool	cfgv_VFEModesExclusive(g_cfgEditor.VFEModesExclusive, "VFEModesExclusive", 1);
ConfigVarInt	cfgv_TexProjectionMode(g_cfgEditor.TexProjectionMode, "TexProjectionMode", TEX_PROJECT_AXIAL);

ConfigVarBool	cfgv_CubicClip(g_cfgEditor.CubicClip, "CubicClip", 1);
ConfigVarInt	cfgv_CubicScale(g_cfgEditor.CubicScale, "CubicScale", 32);
ConfigVarInt	cfgv_CameraSpeed(g_cfgEditor.CameraSpeed, "CameraSpeed", 1024);
ConfigVarInt	cfgv_MouseSpeed(g_cfgEditor.MouseSpeed, "MouseSpeed", 100);
ConfigVarInt	cfgv_NameDist(g_cfgEditor.NameDist, "NameDistance", 1024);
ConfigVarBool	cfgv_NewMapValve(g_cfgEditor.NewMapValve, "NewMapValve", 1);
ConfigVarBool	cfgv_CloneToMouse(g_cfgEditor.CloneToMouse, "CloneToMouse", 1);
ConfigVarBool	cfgv_TransformGizmos(g_cfgEditor.TransformGizmos, "TransformGizmos", 0);
ConfigVarBool	cfgv_TransformBox2D(g_cfgEditor.TransformBox2D, "TransformBox2D", 0);
ConfigVarBool	cfgv_ExtrudeGroup(g_cfgEditor.ExtrudeGroup, "ExtrudeGroup", 1);
ConfigVarString	cfgv_Shortcuts(g_cfgEditor.Shortcuts, "Shortcuts", "");
ConfigVarInt	cfgv_CloneDist(g_cfgEditor.CloneDist, "CloneDist", 32);

ConfigVar* const cfgEditorVars[] = {
	&cfgv_QuakePath,
	&cfgv_BuildSettings,
	&cfgv_LogConsole,
	&cfgv_LoadLastMap,
	&cfgv_AutosaveTime,
	&cfgv_Autosave,
	&cfgv_BackupCount,

	&cfgv_MapSize,
	&cfgv_UndoLevels,
	&cfgv_BrushPrecision,
	&cfgv_VFEModesExclusive,
	&cfgv_TexProjectionMode,

	&cfgv_CubicClip,
	&cfgv_CubicScale,
	&cfgv_CameraSpeed,
	&cfgv_MouseSpeed,
	&cfgv_NameDist,
	&cfgv_NewMapValve,
	&cfgv_CloneToMouse,
	&cfgv_TransformGizmos,
	&cfgv_TransformBox2D,
	&cfgv_ExtrudeGroup,
	&cfgv_CloneDist,
	&cfgv_Shortcuts
};
const int cfgEditorVarCount = sizeof(cfgEditorVars) / sizeof(ConfigVar*);

void ConfigVarInt::Write(std::ofstream &f)		{ f << "\"" << name << "\" \"" << val << "\"\n"; }
void ConfigVarBool::Write(std::ofstream &f)		{ f << "\"" << name << "\" \"" << (val ? "1" : "0") << "\"\n"; }
void ConfigVarFloat::Write(std::ofstream &f)	{ f << "\"" << name << "\" \"" << val << "\"\n"; }
void ConfigVarString::Write(std::ofstream &f)	{ f << "\"" << name << "\" \"" << val << "\"\n"; }

void ConfigVarInt::Read(ConfigReader& cfgFile)		{ cfgFile.ReadInt(name, val); }
void ConfigVarBool::Read(ConfigReader& cfgFile)		{ cfgFile.ReadBool(name, val); }
void ConfigVarFloat::Read(ConfigReader& cfgFile)	{ cfgFile.ReadFloat(name, val); }
void ConfigVarString::Read(ConfigReader& cfgFile)	{ cfgFile.ReadString(name, val); }

void Config::Defaults()
{
	for (int i = 0; i < cfgEditorVarCount; i++)
		cfgEditorVars[i]->Reset();
	for (int i = 0; i < cfgUIVarCount; i++)
		cfgUIVars[i]->Reset();

	colorPresets.clear();
	StandardColorPresets();
	g_colors = colorPresets[0];

	projectPresets.clear();
	projectPresets.emplace_back();
	ExpandProjectPaths();
}

void Config::DefaultEditor(qecfgEditor_t &out)
{
	qecfgEditor_t live = g_cfgEditor;
	for (int i = 0; i < cfgEditorVarCount; i++)
		cfgEditorVars[i]->Reset();
	out = g_cfgEditor;
	g_cfgEditor = live;
}

void Config::DefaultUI(qecfgUI_t &out)
{
	qecfgUI_t live = g_cfgUI;
	for (int i = 0; i < cfgUIVarCount; i++)
		cfgUIVars[i]->Reset();
	out = g_cfgUI;
	g_cfgUI = live;
}

bool Config::ParseUI(ConfigReader& cfgFile)
{
	for (int i = 0; i < sizeof(cfgUIVars) / sizeof(cfgUIVars[0]); i++)
	{
		cfgUIVars[i]->Read(cfgFile);
	}
	return false;
}

bool Config::ParseEditor(ConfigReader& cfgFile)
{
	for (int i = 0; i < sizeof(cfgEditorVars)/sizeof(cfgEditorVars[0]); i++)
	{
		cfgEditorVars[i]->Read(cfgFile);
	}
	std::string temp = g_cfgEditor.QuakePath;
	ExpandProjectPath(temp, g_cfgEditor.QuakePath, "", true);
	return false;
}


/*
=====================================================================

	PROJECT

=====================================================================
*/

void Config::ExpandProjectPaths()
{
	ExpandProjectPaths(*projectPresets.begin(), g_project);
}

void Config::ExpandProjectPaths(qecfgProject_t &src, qecfgProject_t &dest, const std::string& qPath)
{
	//auto prj = projectPresets.begin();
	dest.name = src.name;
	ExpandProjectPath(src.basePath, dest.basePath, qPath, true);
	ExpandProjectPath(src.mapPath, dest.mapPath, qPath, true);
	ExpandProjectPath(src.autosaveFile, dest.autosaveFile, qPath);
	ExpandProjectPath(src.entityFiles, dest.entityFiles, qPath);
	ExpandProjectPath(src.entityFiles2, dest.entityFiles2, qPath);
	ExpandProjectPath(src.wadPath, dest.wadPath, qPath, true);
	ExpandProjectPath(src.defaultWads, dest.defaultWads, qPath);
	ExpandProjectPath(src.paletteFile, dest.paletteFile, qPath);

	dest.extTargets = src.extTargets;
}

void Config::ExpandProjectPath(const std::string& src, std::string& dest, const std::string& qPath, bool dir)
{
	std::string path = src;
	size_t ofs = 0, last = 0;
	size_t srclen = src.size();

	dest.clear();
	dest.reserve(srclen * 2);

	while (ofs < srclen)
	{
		if (!(src[ofs] == '$' || src[ofs] == '\\' || src[ofs] == '/'))
		{
			++ofs;
			continue;
		}
		dest.append(&src[last], ofs - last);
		if (src[ofs] == '\\' || src[ofs] == '/')
		{
			if (!strlib::EndsWith(dest,"\\"))
				dest.append("\\");
			while (src[ofs] == '\\' || src[ofs] == '/')
			{
				++ofs;
				if (ofs == srclen)
					break;
			}
			last = ofs;
			continue;
		}
		++ofs;
		if (std::strncmp(&src[ofs], "QUAKE", 5) == 0)
		{
			dest.append(qPath);
			ofs += 5;
			last = ofs;
			continue;
		}
		// $SGE is the folder SlipgateEd runs from; $EQD and $QE3, its old names, still work in saved projects
		if (std::strncmp(&src[ofs], "SGE", 3) == 0 || std::strncmp(&src[ofs], "EQD", 3) == 0 || std::strncmp(&src[ofs], "QE3", 3) == 0)
		{
			dest.append(g_qePath);
			ofs += 3;
			last = ofs;
			continue;
		}
	}
	dest.append(&src[last], ofs - last);

	if (dir && dest[dest.size() - 1] != '\\')
		dest.append("\\");
}

bool Config::ParseProject(ConfigReader& cfgFile)
{
	qecfgProject_t proj;

	cfgFile.ReadString("name", proj.name);
	cfgFile.ReadString("basePath", proj.basePath);
	cfgFile.ReadString("mapPath", proj.mapPath);
	cfgFile.ReadString("autosaveFile", proj.autosaveFile);
	cfgFile.ReadString("entityFiles", proj.entityFiles);
	cfgFile.ReadString("entityFiles2", proj.entityFiles2);
	cfgFile.ReadString("wadPath", proj.wadPath);
	cfgFile.ReadString("defaultWads", proj.defaultWads);
	cfgFile.ReadString("fallbackWad", proj.fallbackWad);
	cfgFile.ReadString("paletteFile", proj.paletteFile);

	cfgFile.ReadBool("extTargets", proj.extTargets);

	// paths saved before the rename say $EQD (or $QE3): shown and saved as $SGE from now on
	for (std::string *path : { &proj.basePath, &proj.mapPath, &proj.autosaveFile, &proj.entityFiles, &proj.entityFiles2,
		&proj.wadPath, &proj.defaultWads, &proj.fallbackWad, &proj.paletteFile })
		for (const char *old : { "$EQD", "$QE3" })
			for (size_t at = path->find(old); at != std::string::npos; at = path->find(old, at + 4))
				path->replace(at, 4, "$SGE");

	projectPresets.push_back(proj);
	return false;
}

void Config::WriteProject(std::ofstream &f, qecfgProject_t &proj)
{
	f << "\"name\" \"" << proj.name << "\"\n";
	f << "\"basePath\" \"" << proj.basePath << "\"\n";
	f << "\"mapPath\" \"" << proj.mapPath << "\"\n";
	f << "\"autosaveFile\" \"" << proj.autosaveFile << "\"\n";
	f << "\"entityFiles\" \"" << proj.entityFiles << "\"\n";
	f << "\"wadPath\" \"" << proj.wadPath << "\"\n";
	f << "\"defaultWads\" \"" << proj.defaultWads << "\"\n";
	f << "\"fallbackWad\" \"" << proj.fallbackWad << "\"\n";
	f << "\"paletteFile\" \"" << proj.paletteFile << "\"\n";

	f << "\"extTargets\" \"" << (proj.extTargets ? "1" : "0") << "\"\n";
}

/*
=====================================================================

	COLORS

=====================================================================
*/

bool Config::ParseColors(ConfigReader& cfgFile, qecfgColors_t &colors)
{
	cfgFile.ReadString("name", colors.name);

	int found = 0;
	for (const colorDef_t &d : ColorDefs())
		found += cfgFile.ReadVec3(d.key, colors.*d.member) ? 1 : 0;
	if (cfgFile.currentSection() == "colors")
		Log::Print(_S("Colors: %d of %d read from the settings file\n") << found << (int)ColorDefs().size());

	return false;
}

void Config::WriteColor(std::ofstream &f, qecfgColors_t &col)
{
	std::string vec;

	f << "\"name\" \"" << col.name << "\"\n";
	for (const colorDef_t &d : ColorDefs())
		f << "\"" << d.key << "\" \"" << strlib::VecToString(col.*d.member) << "\"\n";
}

void Config::StandardColorPresets()
{
	colorPresets.reserve(colorPresets.size() + 10);
	colorPresets.push_back({ "QE/Radiant",
		vec3(0),		// brushes
		vec3(1,0,0),	// selection
		vec3(0,0,1),	// tool (clipper/etc)
		vec3(0.25f),		// camBack
		vec3(0.2f),		// camGrid
		vec3(1),		// gridBack
		vec3(0.75f),		// gridMinor
		vec3(0.5f),		// gridMajor
		vec3(0,0,1),	// gridBlock
		vec3(0),		// gridText
		vec3(0.2f),		// texBack
		vec3(0.7f)		// texText
	});
	colorPresets.push_back({ "Black & Green",
		vec3(0.8f),		// brushes
		vec3(0,1,0),	// selection
		vec3(1,1,0),	// tool (clipper/etc)
		vec3(0.25f),		// camBack
		vec3(0.2f),		// camGrid
		vec3(0),		// gridBack
		vec3(0.2f),		// gridMinor
		vec3(0.3f,0.5f,0.5f),		// gridMajor
		vec3(0,0,1),	// gridBlock
		vec3(1),		// gridText
		vec3(0.0f),		// texBack
		vec3(0.5f)		// texText
	});
	colorPresets.push_back({ "Lava",
		vec3(0.75f),	// brushes
		vec3(1,0,0),	// selection
		vec3(1.0f,0.9f,0.0f),	// tool (clipper/etc)
		vec3(0.2f),		// camBack
		vec3(0.3f),		// camGrid
		vec3(0.2f),		// gridBack
		vec3(0.25f),	// gridMinor
		vec3(0.3f),		// gridMajor
		vec3(0.35f),	// gridBlock
		vec3(0.9f),		// gridText
		vec3(0.2f),		// texBack
		vec3(0.7f)		// texText
	});
	colorPresets.push_back({ "Worldcraft",
		vec3(1),		// brushes
		vec3(1,0,0),	// selection
		vec3(0,1,1),	// tool (clipper/etc)
		vec3(0),		// camBack
		vec3(0.2f),		// camGrid
		vec3(0),		// gridBack
		vec3(0.2f),		// gridMinor
		vec3(0.35f),		// gridMajor
		vec3(0,0.5f,0.5f),	// gridBlock
		vec3(1),		// gridText
		vec3(0.0f),		// texBack
		vec3(0.75f)		// texText
	});
	colorPresets.push_back({ "UnrealEd",
		vec3(0),		// brushes
		vec3(1,0,0),	// selection
		vec3(0,1,1),	// tool (clipper/etc)
		vec3(0),		// camBack
		vec3(0,0,0.5f),		// camGrid
		vec3(0.64f),		// gridBack
		vec3(0.58f),		// gridMinor
		vec3(0.47f),		// gridMajor
		vec3(0.25f),	// gridBlock
		vec3(0),		// gridText
		vec3(0.0f),		// texBack
		vec3(0.6f)		// texText
	});
	colorPresets.push_back({ "Blender",
		vec3(0),		// brushes
		vec3(1),		// selection
		vec3(0.3f,0.7f,0.7f),	// tool (clipper/etc)
		vec3(0.25f),		// camBack
		vec3(0.2f),		// camGrid
		vec3(0.45f),		// gridBack
		vec3(0.4f),		// gridMinor
		vec3(0.36f),		// gridMajor
		vec3(0.25f),		// gridBlock
		vec3(1),		// gridText
		vec3(0.2f),		// texBack
		vec3(0.7f)		// texText
	});
	colorPresets.push_back({ "Maya",
		vec3(0,0,0.25f),		// brushes
		vec3(0,1,0.5f),		// selection
		vec3(1,0.5f,0.25f),	// tool (clipper/etc)
		vec3(0.57f),		// camBack
		vec3(0.47f),		// camGrid
		vec3(0.64f),		// gridBack
		vec3(0.58f),		// gridMinor
		vec3(0.47f),		// gridMajor
		vec3(0.25f),		// gridBlock
		vec3(0),		// gridText
		vec3(0.0f),		// texBack
		vec3(0.6f)		// texText
	});
	colorPresets.push_back({ "3DS Max",
		vec3(0.7f),		// brushes
		vec3(1),		// selection
		vec3(1,0,0),	// tool (clipper/etc)
		vec3(0.48f),	// camBack
		vec3(0.36f),	// camGrid
		vec3(0.48f),	// gridBack
		vec3(0.42f),	// gridMinor
		vec3(0.36f),	// gridMajor
		vec3(0.25f),	// gridBlock
		vec3(0),		// gridText
		vec3(0.2f),		// texBack
		vec3(0.7f)		// texText
	});
	colorPresets.push_back({ "Lightwave",
		vec3(0.75f),		// brushes
		vec3(1,1,0.75f),	// selection
		vec3(0,0.5f,1),	// tool (clipper/etc)
		vec3(0.42f),	// camBack
		vec3(0.56f),	// camGrid
		vec3(0.42f),	// gridBack
		vec3(0.48f),	// gridMinor
		vec3(0.56f),	// gridMajor
		vec3(0.25f),	// gridBlock
		vec3(0.75f),		// gridText
		vec3(0.2f),		// texBack
		vec3(0.7f)		// texText
	});
}


/*
=====================================================================

	IO

=====================================================================
*/

// debug builds keep their own settings, so a test run can't spoil the real ones.
// old: the names from before eQuakEd, still read if the new file isn't there yet
static const char *Config_FileName(bool old)
{
#ifdef _DEBUG
	return old ? "qe3d.cfg" : "sge_debug.cfg";
#else
	return old ? "qe3.cfg" : "sge.cfg";
#endif
}

bool Config::Load()
{
	// the dark theme: added once to a settings file, and picked when it is first added
	auto AddDarkPreset = [&]()
	{
		bool haveDark = false;
		for (auto &preset : colorPresets)
			haveDark = haveDark || preset.name == "QBE Dark";
		if (haveDark)
			return;
		colorPresets.push_back({ "QBE Dark",
			vec3(0.72f),					// brushes
			vec3(1.0f, 0.55f, 0.04f),		// selection
			vec3(0.35f, 0.7f, 1.0f),		// tool (clipper/etc)
			vec3(0.122f, 0.125f, 0.129f),	// camBack
			vec3(0.22f),					// camGrid
			vec3(0.122f, 0.125f, 0.129f),	// gridBack
			vec3(0.18f),					// gridMinor
			vec3(0.26f),					// gridMajor
			vec3(0.45f, 0.30f, 0.14f),		// gridBlock
			vec3(0.62f),					// gridText
			vec3(0.122f, 0.125f, 0.129f),	// texBack
			vec3(0.75f)						// texText
		});
		g_colors = colorPresets.back();
	};
	std::string cfgPath, cfgNextLine;
	bool	haveProject, haveColors, haveColorPresets;

	cfgPath = g_qePath + "\\" + Config_FileName(false);
	if (!IO::FileExists(cfgPath) && IO::FileExists(g_qePath + "\\" + Config_FileName(true)))
	{
		// settings from before the rename: read them, the next save writes the new name
		cfgPath = g_qePath + "\\" + Config_FileName(true);
		Log::Print(_S("Reading old settings file %s\n") << Config_FileName(true));
	}

	// a missing file is a first run, not an error (opening one that isn't there throws)
	ConfigReader cfgFile;
	if (!IO::FileExists(cfgPath) || !cfgFile.Open(cfgPath) || cfgFile.Empty())
	{
		// cfg doesn't exist, do first run dialog song and dance
		g_perfFirstRun = true;
		projectPresets.emplace_back();	// add one default project
		StandardColorPresets();
		g_colors = colorPresets[0];
		AddDarkPreset();	// a fresh install starts dark
		DoConfigWindowProject();
		return false;
	}

	Log::Print(_S("Reading settings from %s\n") << cfgPath);
	projectPresets.clear();
	colorPresets.clear();

	haveProject = false;
	haveColors = false; 
	haveColorPresets = false;

	while (cfgFile.ReadSection())
	{
		if (cfgFile.currentSection() == "editor")
			ParseEditor(cfgFile);
		else if (cfgFile.currentSection() == "ui")
			ParseUI(cfgFile);
		else if (cfgFile.currentSection() == "project")
		{
			haveProject = true;
			ParseProject(cfgFile);
		}
		else if (cfgFile.currentSection() == "colors")
		{
			haveColors = true;
			ParseColors(cfgFile, g_colors);
		}
		else if (cfgFile.currentSection() == "colorpreset")
		{
			haveColorPresets = true;
			colorPresets.push_back(g_colors);
			ParseColors(cfgFile, *colorPresets.rbegin());
		}
	};

	if (!haveColorPresets)
		StandardColorPresets();
	if (!haveColors)
		g_colors = colorPresets[0];

	// add the dark theme once, and switch to it when it's first added
	AddDarkPreset();
	if (!haveProject)
	{
		// we had a config but no project could be parsed from it
		projectPresets.emplace_back();	// add one default project
		DoConfigWindowProject();	// pop up the window
		return false;
	}

	// check for a project name on the command line
	if (g_nArgC > 1)
	{
		for (auto projIt = projectPresets.begin(); projIt != projectPresets.end(); ++projIt)
		{
			for (int i = 1; i < g_nArgC; i++)
			{
				if (!_stricmp(projIt->name.c_str(), g_pszArgV[i]))
				{
					Log::Print(_S("Selecting project %s from command line\n") << projIt->name);
					std::rotate(projectPresets.begin(), projIt, projIt + 1);
					break;
				}
			}
		}
	}

	Log::Print(_S("Loaded colours: 3D background %.3f %.3f %.3f, textures background %.3f %.3f %.3f\n") << g_colors.camBackground[0] << g_colors.camBackground[1] << g_colors.camBackground[2] << g_colors.texBackground[0] << g_colors.texBackground[1] << g_colors.texBackground[2]);
	ExpandProjectPaths();
	return true;
}

void Config::Save()
{
	std::string cfgpath = g_qePath;

	cfgpath += "\\";
	cfgpath += Config_FileName(false);

	std::ofstream fs(cfgpath);
	if (!fs)
		Log::Print(_S("Could not write settings to %s\n") << cfgpath);
	else
		Log::Print(_S("Settings saved.\n"));

	fs << "[editor]\n";
	for (int i = 0; i < cfgEditorVarCount; i++)
		cfgEditorVars[i]->Write(fs);

	fs << "\n[ui]\n";
	for (int i = 0; i < cfgUIVarCount; i++)
		cfgUIVars[i]->Write(fs);

	for (auto prjIt = projectPresets.begin(); prjIt != projectPresets.end(); ++prjIt)
	{
		fs << "\n[project]\n";
		WriteProject(fs, *prjIt);
	}

	fs << "\n[colors]\n";
	WriteColor(fs, g_colors);

	for (auto cpIt = colorPresets.begin(); cpIt != colorPresets.end(); ++cpIt)
	{
		fs << "\n[colorpreset]\n";
		WriteColor(fs, *cpIt);
	}

	fs << "\n";

	Log::Print(_S("Settings saved to %s\n") << Config_FileName(false));
}

