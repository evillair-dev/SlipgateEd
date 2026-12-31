//==============================
//	map.cpp
//============================== 

#include "pre.h"
#include "qe3.h"
#include "map.h"
#include "Mods.h"
#include "Theme.h"
#include "select.h"
#include "modify.h"
#include "points.h"
#include "winding.h"

#include "strlib.h"
#include "TextFileReader.h"
#include "MapParser.h"
#include "MapWriter.h"
#include "Layers.h"
#include "Groups.h"
#include "IO.h"
#include "SafeSave.h"
#include "SelSets.h"

#include "CameraView.h"
#include "GridView.h"
#include "TextureView.h"
#include "CmdImportMap.h"
#include "CmdPaste.h"
#include "win_dlg.h"
#include "WndTexList.h"
#include <unordered_set>
#include "WndEntity.h"

#include <fstream>
#include <sstream>
#include <set>
#include "Texture.h"
#include "Textures.h"
#include "TextureGroup.h"

Map		g_map;
Brush	*g_pbrRegionSides[4];

Map::Map() : numBrushes(0), numEntities(0), numTextures(0), world(nullptr)
{
	ClearBounds(regionMins, regionMaxs);
}

/*
===========
Map::New
===========
*/
void Map::New()
{
	std::string between;

	Log::Print("Map::New\n");

	SaveBetween(between);
	Free();

	world = CreateWorldspawn();
	if (g_cfgEditor.NewMapValve)
	{
		valve220 = true;
		world->SetKeyValue("mapversion", "220");
	}
	std::string wads = world->GetKeyValue("wad");
	Textures::LoadWadsFromWadstring(wads);	// an empty key still brings the fallback wad

	g_vCamera.Reset();
	g_vGrid[0].Center(vec3(0));
	g_vTexture.ChooseFirstTexture();

	if (LoadBetween(between))
		BuildBrushData(g_brSelectedBrushes);

	WndMain_SetInspectorMode(W_TEXTURE);
	WndMain_UpdateWindows(W_ALL);
}

/*
================
Map::SetFormat

changes the texture projection format of the whole map. Standard to Valve220
is exact; Valve220 to Standard loses skewed or free-angled axes
================
*/
bool Map::SetFormat(bool valve)
{
	if (valve == valve220 || !world)
		return true;

	if (!valve)
	{
		int lost = 0;
		for (Brush *b = brActive.Next(); b != &brActive; b = b->Next())
			for (Face *f = b->faces; f; f = f->fnext)
			{
				if (!f->texdef.valve)
					continue;
				TexDef t = f->texdef;
				f->plane.GetTextureAxis(t.axis[0], t.axis[1]);
				t.RotateAxes(f->texdef.rotate);
				if (glm::length(t.axis[0] - f->texdef.axis[0]) > 0.001 || glm::length(t.axis[1] - f->texdef.axis[1]) > 0.001)
					lost++;
			}
		if (lost)
		{
			char msg[200];
			sprintf(msg, "%d faces have skewed or free-angle textures that Standard can't keep. Convert anyway?", lost);
			if (Theme::Message(GetActiveWindow(), msg, "Map format", MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES)
				return false;
		}
	}

	valve220 = valve;
	if (valve)
		world->SetKeyValue("mapversion", "220");
	else
		world->DeleteKeyValue("mapversion");
	BuildBrushData();
	WndMain_UpdateWindows(W_ALL);
	return true;
}

/*
================
Map::Save
================
*/
void Map::Save()
{
	assert(hasFilename);
	Save(name);
}

void Map::Save(const std::string& filename, bool autosave)
{
	// written whole to a temp file first: a failed or interrupted save leaves the old map untouched
	const std::string tmp = filename + ".tmp";
	std::ofstream fOut(tmp, std::ios::out | std::ios::trunc);
	if (fOut.fail())
		Error(_S("Couldn't write to %s!\n") << tmp);

	//if (use_region)
	//	RegionAdd();

//	name = filename;
	// remember the camera, so the map reopens on the same view. the compilers
	// and the game ignore keys they don't know
	world->SetKeyValueFVector("_camera_pos", g_vCamera.GetOrigin());
	world->SetKeyValueFVector("_camera_angles", g_vCamera.GetAngles());
	Mods::TagWorld(world);	// which mod profile the map was made for
	{	// a map without a .bsp of its own (Save As) keeps where its filled-in textures came from
		const std::string src = Textures::BspSource();
		std::string own = filename.substr(0, filename.find_last_of('.')) + ".bsp";
		if (!src.empty() && !IO::FileExists(own) && _stricmp(src.c_str(), own.c_str()))
			world->SetKeyValue("_sge_texbsp", src);
	}

	MapWriter mOut;
	mOut.WriteMap(*this, fOut);

	fOut.flush();
	bool wrote = !fOut.fail();
	fOut.close();
	wrote = wrote && !fOut.fail();

	//if (use_region)
	//	RegionRemove();

	std::error_code ec;
	if (!wrote || std::filesystem::file_size(tmp, ec) == 0 || ec)
	{
		SafeSave::Remove(tmp);
		Error(_S("Saving %s failed (disk full?). The existing file was not changed.\n") << filename);
	}

	if (!autosave)
		SafeSave::RotateBackups(filename, g_cfgEditor.BackupCount);
	if (!SafeSave::Replace(tmp, filename))
	{
		SafeSave::Remove(tmp);
		Error(_S("Couldn't replace %s! The existing file was not changed.\n") << filename);
	}

	if (autosave)
	{
		return;
	}

	SafeSave::Remove(SafeSave::AutosavePath(true, filename, ""));	// saved: nothing left to recover
	SelSets::Snapshot();
	MapState::Store(filename);	// also files a Save As under its new name
	Log::Print(_S("Saved %s\n") << std::filesystem::path(filename).filename().string());
	WndMain_Status("Saved.", 0);
}

/*
================
Map::SaveSelection

write selected brushes and entities to a file
================
*/
void Map::SaveSelection(const std::string& filename)
{
	Log::Print(_S("Map::SaveSelection: %s\n") << filename);

	std::ofstream fOut(filename, std::ios::out | std::ios::trunc);
	if (fOut.fail())
		Error(_S("Couldn't write to %s!\n") << filename);

	MapWriter mOut;
	mOut.WriteMap(*this, fOut, (int)MapWriter::BrushListFlag::SELECTED);

	fOut.close();
	Log::Print("Selection exported.\n");
}


bool Map::LoadFromFile(const std::string& filename, Entity& elist, Brush& blist)
{
	// turn all this into something that returns new pools, not new data in the existing ones
	TextFileReader reader;
	try
	{
		reader.Open(filename);
	}
	catch (qe3_exception)
	{
		return false;
	}

	std::string buf;
	reader.ReadAll(buf);

	MapParser parser(buf);
	try
	{
		parser.Read(blist, elist);
	}
	catch (qe3_exception)
	{
		while (elist.Next() != &elist)
			delete elist.Next();
		return false;
	}
	return true;
}

/*
================
Map::Load

replace all current map data with the contents of a file

load map
load wads
build brush data
================
*/
bool g_startupLoad = false;	// set while the startup map loads: no "restored from autosave" note, not dirty

bool Map::Load(const std::string& filename, const std::string& contentFrom)
{
	bool bSnapCheck = false;
	double loadStart = Sys_DoubleTime();

	Log::PrintColor(_S("\nLoading map %s\n") << filename, Log::AccentColor);

	// an autosave newer than the map means the last session ended without saving
	std::string src = contentFrom.empty() ? filename : contentFrom;
	bool recovered = !contentFrom.empty() && !g_startupLoad;
	if (contentFrom.empty() && !filename.empty())
	{
		const std::string as = SafeSave::AutosavePath(true, filename, "");
		time_t ta = SafeSave::MTime(as);
		if (ta && ta > SafeSave::MTime(filename))
		{
			if (Theme::Message(GetActiveWindow(), _S("An autosave from %s is newer than this map. Restore it?") << SafeSave::TimeText(ta),
				"Recover map", MB_YESNO | MB_ICONQUESTION) == IDYES)
			{
				src = as;
				recovered = true;
			}
			else
				SafeSave::Remove(as);
		}
	}

	Sys_BeginWait();
	Mods::PeekForMap(src);	// a map made for a mod switches to its profile first

	if (g_qeglobals.bGridSnap)
	{
		g_qeglobals.bGridSnap = false;
		bSnapCheck = true;
	}

	WndMain_SetInspectorMode(W_CONSOLE);

	// FIXME: parsing the whole map into brushes and entities, then freeing the old map,
	// keeps loads/pastes/etc isolated until the parse is complete for exception guarantee
	// but leaves a ton of freed space in brush/face pools, and never at the end
	Entity elist;
	Brush blist;
	if (!LoadFromFile(src, elist, blist))
	{
		Log::Error(_S("Couldn't load %s") << filename);
		if (bSnapCheck)
			g_qeglobals.bGridSnap = true;
		Sys_EndWait();
		return false;
	}

	Free();
	name = filename;
	hasFilename = !filename.empty();

	// now merge the fully loaded data into the scene
	elist.MergeListIntoList(&entities);
	blist.MergeListIntoList(brActive);

	for (Brush* b = brActive.Next(); b != &brActive; b = b->Next())
		numBrushes++;

	for (Entity* e = entities.Next(); e != &entities; e = e->Next())
	{
		// create fixed/non-fixed entclasses on the fly for point entities with brushes or brush 
		//	entities without any, so that all the downstream code Just Works
		bool has_brushes = (e->brushes.ENext() != &e->brushes);
		e->eclass = EntClass::ForName(e->GetKeyValue("classname"), has_brushes, false);

		// an empty layer, or a group of only entities: no box for it, that would stay behind as a world brush
		const std::string tbType = has_brushes ? std::string() : e->GetKeyValue("_tb_type");
		if (tbType == "_tb_layer" || tbType == "_tb_group")
		{
			numEntities++;
			continue;
		}

		if (e->eclass->IsPointClass())
		{	// create a custom brush
			e->MakeBrush()->AddToList(brActive);
		}
		else if (e->eclass == EntClass::Worldspawn())
		{
			if (world)
				Log::Warning("Multiple worldspawns!\n");
			world = e;
		}

		numEntities++;
	}

	if (world)
	{
		world->RemoveFromList();
	}
	else
	{
		Log::Warning("No worldspawn in map! Creating new empty worldspawn ...\n");

		world = CreateWorldspawn();
	}

	// TrenchBroom layers become tags on the brushes
	Groups::PreLoad(*this);
	Layers::AfterLoad(*this);
	Groups::AfterLoad(*this);

	// must be known before the faces are built
	g_fineGeometry = g_qeglobals.d_nGridSize < 1;
	DetectFineGeometry(brActive);
	valve220 = world->GetKeyValueInt("mapversion") == 220;
	for (Brush* b = brActive.Next(); b != &brActive && !valve220; b = b->Next())
		for (Face* f = b->faces; f; f = f->fnext)
			valve220 = valve220 || (f->texdef.valve && !b->owner->IsPoint());
	if (valve220)
	{
		world->SetKeyValue("mapversion", "220");
	}
	Log::Print(_S("  Format  %s\n") << (valve220 ? "Valve 220" : "Standard (id)"));

	std::string wads = world->GetKeyValue("wad");
	if (wads.empty())
		Log::Warning("No \"wad\" key.");
	Textures::LoadWadsFromWadstring(wads);	// an empty key still brings the fallback wad

	double buildStart = Sys_DoubleTime();
	Winding::OnBeforeMapRebuild();
	int degenerate = BuildBrushData(brActive);
	WndMain_UpdateBrushStatusBar();
	double buildTime = Sys_DoubleTime() - buildStart;
	numBrushes -= degenerate;
	if (degenerate)
		Log::Warning(_S("Removed %i degenerate brush%s") << degenerate << (degenerate == 1 ? "" : "es"));

	// textures the loaded wads don't have: drawn as checkers, listed once here
	{
		std::set<Texture*> broken;
		for (Texture *t = Textures::group_unknown.first; t; t = t->next)
			broken.insert(t);
		std::set<std::string> missing;
		auto findMissing = [&]() {
			missing.clear();
			for (Brush *b = brActive.Next(); b != &brActive; b = b->Next())
				for (Face *f = b->faces; f; f = f->fnext)
					if (broken.count(f->texdef.Tex()))
						missing.insert(f->texdef.Tex()->name);
		};
		findMissing();
		// the wads don't have them: the compiled map may (qbsp puts the textures in the .bsp)
		if (!missing.empty() && Textures::LoadMapBspTextures())
		{
			BuildBrushData(brActive);
			findMissing();
		}
		if (!missing.empty())
		{
			std::string names;
			int shown = 0;
			for (const std::string &n : missing)
			{
				if (shown == 8) { names += ", ..."; break; }
				names += (shown++ ? ", " : "") + n;
			}
			Log::Warning(_S("%i missing texture%s: %s") << (int)missing.size() << (missing.size() == 1 ? "" : "s") << names);
		}
	}

	// move the view to a start position
	Entity *ent = g_map.FindEntity("classname", "info_player_start");
	if (!ent)
		ent = g_map.FindEntity("classname", "info_player_deathmatch");

	g_vCamera.Reset();
	g_vGrid[0].Center(vec3(0));
	g_vTexture.ChooseFirstTexture();

	if (ent)
	{
		vec3 startOrg;
		ent->GetKeyValueVector("origin", startOrg);
		ent->GetKeyValueVector("origin", startOrg);
		g_vCamera.SetOrigin(startOrg);
		g_vGrid[0].Center(startOrg);
		g_vCamera.Turn(ent->GetKeyValueFloat("angle"), true);
	}

	// the view from the last save wins over the player start
	vec3 camOrg, camAng;
	if (world->GetKeyValueVector("_camera_pos", camOrg) &&
		world->GetKeyValueVector("_camera_angles", camAng))
	{
		g_vCamera.SetView(camOrg, camAng);
		g_vGrid[0].Center(camOrg);
	}


	WndMain_UpdateTitle();
	RegionOff();

	SanityCheck();

	SelSets::Snapshot();
	if (hasFilename)
		MapState::Restore(name);
	WndMain_UpdateWindows(W_ALL);
	WndMain_SetInspectorMode(W_TEXTURE);

	if (bSnapCheck)
		g_qeglobals.bGridSnap = true;

	int groups = (int)Groups::names.size();
	int layers = (int)Layers::list.size() - 1;	// [0] is the default layer
	std::string counts = _S("  %i brushes, %i entities") << numBrushes << numEntities;
	if (groups)
		counts += (const std::string &)(_S(", %i group%s") << groups << (groups == 1 ? "" : "s"));
	if (layers > 0)
		counts += (const std::string &)(_S(", %i layer%s") << layers << (layers == 1 ? "" : "s"));
	Log::Print((counts + "\n").c_str());
	Log::PrintColor(_S("Map loaded in %2 s (brushes built in %3 s)\n") << (Sys_DoubleTime() - loadStart) << buildTime, Log::GoodColor);
	if (recovered)
	{
		Layers::dirty = true;	// not saved yet: the title shows *, closing asks
		WndMain_UpdateTitle();
		Log::Warning("Restored from autosave. Save to keep it.");
	}

	Sys_EndWait();
	return true;
}


/*
========================================================================

MAP STATE

one line per map in sge_maps.cfg: the path, then key=value pairs, tab separated
========================================================================
*/

static std::string MapState_File() { return g_qePath + "\\sge_maps.cfg"; }

//========================================================================

struct camMark_t { bool set; vec3 org, ang; };
static camMark_t g_camMarks[9];

void CamBookmarks::Clear()
{
	for (auto &m : g_camMarks)
		m.set = false;
}

bool CamBookmarks::IsSet(int i)
{
	return i >= 0 && i < 9 && g_camMarks[i].set;
}

void CamBookmarks::Save(int i)
{
	if (i < 0 || i >= 9)
		return;
	g_camMarks[i].set = true;
	g_camMarks[i].org = g_vCamera.GetOrigin();
	g_camMarks[i].ang = g_vCamera.GetAngles();
	char msg[64];
	sprintf(msg, "Camera bookmark %d saved", i + 1);
	Log::Print(_S("%s\n") << msg);
	WndMain_Status(msg, 0);
	if (g_map.hasFilename)
		MapState::Store(g_map.name);	// written now, so a crash doesn't lose it
}

bool CamBookmarks::Go(int i)
{
	if (i < 0 || i >= 9)
		return false;
	char msg[80];
	if (!g_camMarks[i].set)
	{
		sprintf(msg, "Camera bookmark %d is empty (Ctrl+Shift+%d saves one)", i + 1, i + 1);
		WndMain_Status(msg, 0);
		return false;
	}
	g_vCamera.SetView(g_camMarks[i].org, g_camMarks[i].ang);
	sprintf(msg, "Camera bookmark %d", i + 1);
	WndMain_Status(msg, 0);
	WndMain_UpdateWindows(W_SCENE);
	return true;
}

static std::string CamBookmarks_ToString()
{
	std::string s;
	char buf[128];
	for (int i = 0; i < 9; i++)
	{
		const camMark_t &m = g_camMarks[i];
		if (!m.set)
			continue;
		sprintf(buf, "%d %g %g %g %g %g %g;", i, m.org[0], m.org[1], m.org[2], m.ang[0], m.ang[1], m.ang[2]);
		s += buf;
	}
	return s;
}

static void CamBookmarks_FromString(const std::string &s)
{
	CamBookmarks::Clear();
	std::stringstream ss(s);
	std::string item;
	while (std::getline(ss, item, ';'))
	{
		int i;
		vec3 o, a;
		if (sscanf(item.c_str(), "%d %f %f %f %f %f %f", &i, &o[0], &o[1], &o[2], &a[0], &a[1], &a[2]) == 7 && i >= 0 && i < 9)
		{
			g_camMarks[i].set = true;
			g_camMarks[i].org = o;
			g_camMarks[i].ang = a;
		}
	}
}

static std::string MapState_Key(const std::string &mapName)
{
	std::string k = mapName;
	std::replace(k.begin(), k.end(), '/', '\\');
	for (char &c : k)
		c = (char)tolower((unsigned char)c);
	return k;
}

// every map's line, by key
static std::map<std::string, std::string> MapState_ReadAll()
{
	std::map<std::string, std::string> lines;
	std::ifstream f(MapState_File());
	std::string line;
	while (std::getline(f, line))
	{
		if (!line.empty() && line.back() == '\r')
			line.pop_back();
		size_t tab = line.find('\t');
		if (tab != std::string::npos && tab > 0)
			lines[line.substr(0, tab)] = line.substr(tab + 1);
	}
	return lines;
}

void MapState::Store(const std::string &mapName)
{
	if (mapName.empty())
		return;
	mapState_t kv;
	WndTexList_GetMapState(kv);
	if (g_wndEntity)
		g_wndEntity->GetMapState(kv);
	{	// 2D views' zoom + position
		float gv[16];
		GridView_SaveAll(gv);
		char buf[256];
		sprintf(buf, "%g %g %g %g %g %g %g %g %g %g %g %g %g %g %g %g",
			gv[0], gv[1], gv[2], gv[3], gv[4], gv[5], gv[6], gv[7],
			gv[8], gv[9], gv[10], gv[11], gv[12], gv[13], gv[14], gv[15]);
		kv["gridviews"] = buf;
	}
	{	// camera bookmarks
		std::string cm = CamBookmarks_ToString();
		if (!cm.empty())
			kv["cammarks"] = cm;
	}
	{	// named selection sets
		std::string sets = SelSets::ToString();
		if (!sets.empty())
			kv["selsets"] = sets;
	}
	std::string pairs;
	for (auto &p : kv)
	{
		std::string v = p.second;
		v.erase(std::remove_if(v.begin(), v.end(), [](char c) { return c == '\t' || c == '\n' || c == '\r'; }), v.end());
		if (!pairs.empty())
			pairs += '\t';
		pairs += p.first + "=" + v;
	}
	auto lines = MapState_ReadAll();
	lines[MapState_Key(mapName)] = pairs;
	std::ofstream f(MapState_File(), std::ios::out | std::ios::trunc);
	for (auto &l : lines)
		f << l.first << '\t' << l.second << '\n';
}

void MapState::Restore(const std::string &mapName)
{
	if (mapName.empty())
		return;
	auto lines = MapState_ReadAll();
	auto it = lines.find(MapState_Key(mapName));
	if (it == lines.end())
		return;
	mapState_t kv;
	std::stringstream ss(it->second);
	std::string pair;
	while (std::getline(ss, pair, '\t'))
	{
		size_t eq = pair.find('=');
		if (eq != std::string::npos)
			kv[pair.substr(0, eq)] = pair.substr(eq + 1);
	}
	WndTexList_SetMapState(kv);
	if (g_wndEntity)
		g_wndEntity->SetMapState(kv);
	auto gvIt = kv.find("gridviews");
	if (gvIt != kv.end())
	{
		float gv[16];
		if (sscanf(gvIt->second.c_str(), "%f %f %f %f %f %f %f %f %f %f %f %f %f %f %f %f",
			&gv[0], &gv[1], &gv[2], &gv[3], &gv[4], &gv[5], &gv[6], &gv[7],
			&gv[8], &gv[9], &gv[10], &gv[11], &gv[12], &gv[13], &gv[14], &gv[15]) == 16)
			GridView_LoadAll(gv);
	}
	auto cmIt = kv.find("cammarks");
	if (cmIt != kv.end())
		CamBookmarks_FromString(cmIt->second);
	auto ssIt = kv.find("selsets");
	if (ssIt != kv.end())
		SelSets::FromString(ssIt->second);
}

/*
================
Map::Free

trashes all map data, but does not restore a workable blank state (use New() for that)
================
*/
void Map::Free()
{
	// selected faces are pointers into the brushes freed below: drop them first, while
	// they're still valid, or the Surface inspector reads freed faces on the next update
	Selection::DeselectAllFaces();
	if (hasFilename)
		MapState::Store(name);	// the browsers as this map leaves them
	CamBookmarks::Clear();		// the next map brings its own
	SelSets::Clear();
	valve220 = false;
	g_fineGeometry = g_qeglobals.d_nGridSize < 1;
	g_cfgUI.ViewFilter &= ~BFL_ISOLATED;
	Pointfile_Clear();
	targetGraph.Clear();

	name.clear();
	hasFilename = false;
	//Sys_SetTitle(name);
	//g_qeglobals.d_nNumEntities = 0;
	g_map.numBrushes = 0;
	g_map.numEntities = 0;

	while (brActive.Next() != &brActive)
		delete brActive.Next();

	while (brRegioned.Next() != &brRegioned)
		delete brRegioned.Next();

	while (entities.Next() != &entities)
		delete entities.Next();

	while (g_brSelectedBrushes.Next() != &g_brSelectedBrushes)
		delete g_brSelectedBrushes.Next();

	if (world)
		delete world;
	world = nullptr;

	Textures::FlushAll();
	g_qeglobals.d_workTexDef = TexDef();
	Layers::Reset();
	Groups::Reset();

	g_cmdQueue.Clear();
	autosaveTime = 0;

	// winding allocator reset must come last, after all
	// brush geometry that might point into the winding pages is destroyed
	Winding::OnMapFree();

	WndMain_UpdateWindows(W_ALL);
}

/*
==================
Map::CreateWorldspawn
==================
*/
Entity* Map::CreateWorldspawn()
{
	Entity* w = new Entity();
	w->SetKeyValue("classname", "worldspawn");
	w->SetKeyValue("wad", g_project.defaultWads);
	w->eclass = EntClass::ForName("worldspawn", true, true);
	return w;
}


/*
==================
Map::CountTextures

counts the names on the faces, so it can't drift the way a running total does.
point entities are left out: their boxes only carry a flat color
==================
*/
int Map::CountTextures()
{
	std::unordered_set<std::string> names;
	std::string last, name;	// neighbouring faces mostly share a texture

	for (Brush *list : { &brActive, &g_brSelectedBrushes, &brRegioned })
	{
		if (!list->IsLinked())
			continue;
		for (Brush *b = list->Next(); b && b != list; b = b->Next())
		{
			if (b->owner && b->owner->IsPoint())
				continue;
			for (Face *f = b->faces; f; f = f->fnext)
			{
				if (f->texdef.Name() == last)
					continue;
				last = f->texdef.Name();
				name = last;
				strlib::ToLower(name);
				names.insert(name);
			}
		}
	}
	numTextures = (int)names.size();
	return numTextures;
}

/*
==================
Map::BuildBrushData
==================
*/
int Map::BuildBrushData(Brush &blist)
{
	Brush	*b, *next;
	int		removed = 0;

	if (!blist.IsLinked())
		return 0;

	for (b = blist.Next(); b != NULL && b != &blist; b = next)
	{
		next = b->Next();

		// buildbrushdata is called after a wad is loaded or refreshed to make sure names match texture pointers
		// wads are also not loaded until after worldspawn is parsed during a map load
		if (!b->FullBuild() || !b->faces)
		{
			Log::PrintColor(_S("  Degenerate brush removed: mins (%v) maxs (%v)\n") << b->mins << b->maxs, Log::DimColor);
			delete b;
			removed++;
		}
	}
	return removed;
}

/*
==================
Map::BuildBrushData
==================
*/
void Map::BuildBrushData(bool report)
{
	double time;

	Sys_BeginWait();	// this could take a while
	time = Sys_DoubleTime();

	Winding::OnBeforeMapRebuild();

	int removed = BuildBrushData(brActive);
	removed += BuildBrushData(g_brSelectedBrushes);
	removed += BuildBrushData(brRegioned);
	WndMain_UpdateBrushStatusBar();

	time = Sys_DoubleTime() - time;
	if (report)
	{
		if (removed)
			Log::Warning(_S("Removed %i degenerate brush%s") << removed << (removed == 1 ? "" : "es"));
		Log::PrintColor(_S("Brushes rebuilt in %3 s\n") << time, Log::DimColor);
	}
	Sys_EndWait();
}

//================================================================


void Map::SanityCheck()
{
#ifdef _DEBUG
	Entity *e;
	Brush *b;
	for (e = entities.Next(); e != &entities; e = e->Next())
	{
		assert(e->Next()->Prev() == e);
		assert(e->brushes.ENext()->EPrev() == &e->brushes);
		assert(e->brushes.EPrev()->ENext() == &e->brushes);

		for (b = e->brushes.ENext(); b != &e->brushes; b = b->ENext())
		{
			assert(b->ENext()->EPrev() == b);
		}
	}

#endif
}

/*
================
Map::ImportFromFile

merge the contents of a file into the current map data

load map
reload current wads + load wads added to wadstring
build brush data
================
*/
void Map::ImportFromFile(const std::string& filename)
{
	char	temp[1024];
	bool	bSnapCheck = false;

	Sys_BeginWait();

	WndMain_SetInspectorMode(W_CONSOLE);

	Path_Convert(temp, '\\', filename.c_str());

	Log::Print(_S("Map::ImportFromFile: %s\n") << temp);

	CmdImportMap* cmdIM = new CmdImportMap();

	if (ImportOptionsDialog(cmdIM))
	{
		cmdIM->File(filename);
		g_cmdQueue.Complete(cmdIM);

		if (world->GetKeyValue("wad").empty())
			Log::Warning("No \"wad\" key.");
		else
			Textures::LoadWadsFromWadstring(world->GetKeyValue("wad"));
		Textures::RefreshUsedStatus();

		g_map.BuildBrushData();

		WndMain_UpdateWindows(W_ALL);
	}
	else
	{
		Log::Print("Import canceled.\n");
		delete cmdIM;
	}

	Sys_EndWait();
}

//================================================================

/*
==================
Map::SaveBetween
==================
*/
void Map::SaveBetween(std::string& buf)
{
	if (!Selection::HasBrushes())
		return;

	if (Theme::Message(g_hwndMain, "Copy selection to new map?", "Slipgate", MB_YESNO | MB_ICONQUESTION) == IDNO)
		return;

	MapWriter mw;
	std::stringstream sstr;
	mw.WriteMap(*this, sstr, (int)MapWriter::BrushListFlag::SELECTED);
	buf = sstr.str();	// TODO: so many copies between stringstream and this
}

/*
==================
Map::LoadBetween
==================
*/
bool Map::LoadBetween(const std::string& buf)
{
	if (buf.empty())
		return false;		// nothing saved in it

	// TODO: generalized CmdMergeMapText or something

	MapParser parser(buf);
	Entity elist, *ne;
	Brush blist;
	try { parser.Read(blist, elist); }
	catch (qe3_exception)
	{
		while (elist.Next() != &elist)
			delete elist.Next();
		return false;
	}

	elist.MergeListIntoList(&entities);
	DetectFineGeometry(blist);
	blist.MergeListIntoList(g_brSelectedBrushes);	// select copied stuff	

	for (Brush* b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = b->Next())
		numBrushes++;
	for (Entity* e = entities.Next(); e != &entities; e = ne)
	{
		ne = e->Next();
		// create fixed/non-fixed entclasses on the fly for point entities with brushes or brush 
		//	entities without any, so that all the downstream code Just Works
		bool has_brushes = (e->brushes.ENext() != &e->brushes);
		e->eclass = EntClass::ForName(e->GetKeyValue("classname"), has_brushes, false);

		if (e->eclass->IsPointClass())
		{	// create a custom brush
			e->MakeBrush()->AddToList(g_brSelectedBrushes);
		}
		else if (e->eclass == EntClass::Worldspawn())
		{
			assert(world);
			for (Brush* b = e->brushes.EPrev(); b != &e->brushes; b = e->brushes.EPrev())
			{
				Entity::UnlinkBrush(b);
				world->LinkBrush(b);
			}
			assert(e->brushes.ENext() == &e->brushes);
			delete e;
		}

		numEntities++;
	}

	Log::Print(_S("%i brushes, %i entities\n") << numBrushes << numEntities);

	Selection::Changed();

	return true;
}


/*
================
Map::Cut

write selected brushes and entities to the windows clipboard and delete them
================
*/
void Map::Cut()
{
	Copy();
	Modify::Delete();
}

/*
================
Map::Copy

write selected brushes and entities to the windows clipboard
================
*/
void Map::Copy()
{
	if (!Selection::HasBrushes())
		return;
	if (!OpenClipboard(g_hwndMain))
		return;

	HGLOBAL hglbCopy;
	int copylen;
	std::stringstream sstr;
	MapWriter mw;
	mw.keepGroups = true;
	mw.WriteMap(*this, sstr, (int)MapWriter::BrushListFlag::SELECTED);

	copylen = (int)sstr.tellp();
	hglbCopy = GlobalAlloc(GMEM_MOVEABLE, copylen + 1);
	if (hglbCopy)
	{
		char* cpbuf;
		EmptyClipboard();
		cpbuf = (char*)GlobalLock(hglbCopy);
		// copy stringstream buffer straight to clipboard mem so we don't copy twice through an intermediate std::string
		sstr.read(cpbuf, copylen);
		cpbuf[copylen] = 0;
		GlobalUnlock(hglbCopy);
		SetClipboardData(CF_TEXT, hglbCopy);
	}
	CloseClipboard();
}

/*
================
Map::Paste

merge the contents of the windows clipboard into the current map data
================
*/
void Map::Paste()
{
	Sys_BeginWait();

	CmdPaste *cmdP = new CmdPaste();
	g_cmdQueue.Complete(cmdP);

	Sys_EndWait();
}

//================================================================

//================================================================

void Map::RegionOff()
{
	Brush	*b, *next;

	regionActive = false;

	for (int i = 0; i < 3; i++)
	{
		regionMaxs[i] = g_cfgEditor.MapSize / 2;
		regionMins[i] = -g_cfgEditor.MapSize / 2;
	}

	for (b = brRegioned.Next(); b != &brRegioned; b = next)
	{
		next = b->Next();
		if (IsBrushFiltered(b))
			continue;		// still filtered
		b->RemoveFromList();
		b->AddToList(brActive);
	}

	WndMain_UpdateWindows(W_SCENE | W_TARGETGRAPH);
}

void Map::RegionXYZ(int gwin)
{
	RegionOff();

	regionMins = g_vGrid[gwin].GetMins();
	regionMaxs = g_vGrid[gwin].GetMaxs();

	regionMins[g_vGrid[gwin].GetAxis()] = -g_cfgEditor.MapSize / 2;
	regionMaxs[g_vGrid[gwin].GetAxis()] = g_cfgEditor.MapSize / 2;

	RegionApply();
}
void Map::RegionXY() { RegionXYZ(0); }
void Map::RegionXZ() { RegionXYZ(2); }
void Map::RegionYZ() { RegionXYZ(1); }

void Map::RegionTallBrush()
{
	Brush	*b;

	if (!QE_SingleBrush())
		return;

	b = g_brSelectedBrushes.Next();

	RegionOff();

	regionMins = b->mins;
	regionMaxs = b->maxs;
	regionMins[2] = -g_cfgEditor.MapSize / 2;
	regionMaxs[2] = g_cfgEditor.MapSize / 2;

	Modify::Delete();
	RegionApply();
}

void Map::RegionBrush()
{
	Brush	*b;

	if (!QE_SingleBrush())
		return;

	b = g_brSelectedBrushes.Next();

	RegionOff();

	regionMins = b->mins;
	regionMaxs = b->maxs;

	Modify::Delete();
	RegionApply();
}

void Map::RegionSelectedBrushes()
{
	RegionOff();

	if (!Selection::HasBrushes())
		return;

	regionActive = true;
	Selection::GetBounds(regionMins, regionMaxs);

	// move the entire active_brushes list to filtered_brushes
	brActive.MergeListIntoList(brRegioned);

	// move the entire g_brSelectedBrushes list to brActive
	g_brSelectedBrushes.MergeListIntoList(brActive);
	Selection::Changed();
	WndMain_UpdateWindows(W_SCENE | W_TARGETGRAPH);
}

void Map::RegionApply()
{
	Brush	*b, *next;

	regionActive = true;
	for (b = brActive.Next(); b != &brActive; b = next)
	{
		next = b->Next();
		if (!IsBrushFiltered(b))
			continue;		// still filtered
		b->RemoveFromList();
		b->AddToList(brRegioned);
	}

	WndMain_UpdateWindows(W_SCENE | W_TARGETGRAPH);
}

void Map::RegionAdd()
{
	vec3		mins, maxs;
	int			i;
	TexDef	texdef;

	if (!regionActive)
		return;

	texdef.Reset();
	texdef.SetTemp("REGION");

	mins[0] = regionMins[0] - 16;
	maxs[0] = regionMins[0] + 1;
	mins[1] = regionMins[1] - 16;
	maxs[1] = regionMaxs[1] + 16;
	mins[2] = -2048;
	maxs[2] = 2048;
	g_pbrRegionSides[0] = Brush::Create(mins, maxs, &texdef);

	mins[0] = regionMaxs[0] - 1;
	maxs[0] = regionMaxs[0] + 16;
	g_pbrRegionSides[1] = Brush::Create(mins, maxs, &texdef);

	mins[0] = regionMins[0] - 16;
	maxs[0] = regionMaxs[0] + 16;
	mins[1] = regionMins[1] - 16;
	maxs[1] = regionMins[1] + 1;
	g_pbrRegionSides[2] = Brush::Create(mins, maxs, &texdef);

	mins[1] = regionMaxs[1] - 1;
	maxs[1] = regionMaxs[1] + 16;
	g_pbrRegionSides[3] = Brush::Create(mins, maxs, &texdef);

	for (i = 0; i < 4; i++)
	{
		g_pbrRegionSides[i]->AddToList(g_brSelectedBrushes);
		world->LinkBrush(g_pbrRegionSides[i]);
		g_pbrRegionSides[i]->Build();
	}
}

void Map::RegionRemove()
{
	if (!regionActive)
		return;
	for (int i = 0; i < 4; i++)
		delete g_pbrRegionSides[i];
}

bool Map::IsBrushFiltered(Brush *b)
{
	if (regionActive == false)
		return false;

	for (int i = 0; i < 3; i++)
	{
		if (b->mins[i] > regionMaxs[i])
			return true;
		if (b->maxs[i] < regionMins[i])
			return true;
	}
	return false;
}

//================================================================


/*
==============
Map::FindEntity
==============
*/
Entity *Map::FindEntity(char *pszKey, char *pszValue)
{
	Entity *pe;

	pe = entities.Next();

	for (; pe != nullptr && pe != &entities; pe = pe->Next())
		if (pe->GetKeyValue(pszKey) == pszValue)
			return pe;

	return nullptr;
}

Entity *Map::FindEntity(char *pszKey, int iValue)
{
	Entity *pe;

	pe = entities.Next();

	for (; pe != nullptr && pe != &entities; pe = pe->Next())
		if (pe->GetKeyValueInt(pszKey) == iValue)
			return pe;

	return nullptr;
}
