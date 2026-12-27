//==============================
//	map.h
//==============================

#ifndef __MAP_H__
#define __MAP_H__

#include "Brush.h"
#include "Entity.h"
#include "TargetGraph.h"
#include <time.h>

// the state of the current world that all views are displaying

#include <map>

// browser settings remembered per map (texture size and filters, entity
// category, dividers...), in sge_maps.cfg next to the exe: the .map stays clean
typedef std::map<std::string, std::string> mapState_t;
namespace MapState
{
	void	Store(const std::string &mapName);		// what the browsers show now
	void	Restore(const std::string &mapName);	// nothing saved: the browsers stay as they are
}

// camera bookmarks: Ctrl+Shift+1-9 saves the 3D camera, Ctrl+1-9 jumps back; kept per map
namespace CamBookmarks
{
	void	Save(int i);	// 0-8
	bool	Go(int i);
	bool	IsSet(int i);
	void	Clear();
}

class Map
{
public:
	Map();
	~Map() {};

	// PER MAP
	std::string	name;
	bool		valve220 = false;	// texture projection format of this map
	bool		hasFilename;	// has this map ever been saved?
	int			numBrushes, numEntities, numTextures;
	Entity		*world;			// the world entity is NOT included in the entities chain
	Entity		entities;

	// head/tail of doubly linked lists
	Brush		brActive;		// brushes currently being displayed
	Brush		brRegioned;		// brushes that are outside the region

	vec3		regionMins, regionMaxs;
	bool		regionActive;
	bool		regionCompile = false;	// Region > Compile Region Only: Build leaves the rest of the map out

	// WHOLE SCENE
	clock_t		autosaveTime; // why is this here
	TargetGraph targetGraph;


	void	New();
	void	Save();	// does not change name
	void	Save(const std::string& filename, bool autosave = false);	// atomic; autosave = no backups, no state, no messages
	void	SaveSelection(const std::string& filename);
	bool	Load(const std::string& filename, const std::string& contentFrom = "");	// contentFrom: read this file but keep filename as the map's name (recovery)

	void	Free();
	Entity* CreateWorldspawn();
	int		BuildBrushData(Brush &blist);	// returns how many degenerate brushes it removed
	void	BuildBrushData(bool report = true);	// report = false: the caller logs the time and removals
	bool	SetFormat(bool valve);	// Standard / Valve220; false if the user backed out

	void	SanityCheck();
	bool	LoadFromFile(const std::string& filename, Entity& elist, Brush& blist);
	void	ImportFromFile(const std::string& filename);
	void	SaveBetween(std::string& buf);
	bool	LoadBetween(const std::string& buf);

	void	Cut();
	void	Copy();
	void	Paste();

	void	RegionOff();
	void	RegionXYZ(int gwin);
	void	RegionXY();
	void	RegionXZ();	// sikk - Multiple Orthographic Views
	void	RegionYZ();	// sikk - Multiple Orthographic Views
	void	RegionTallBrush();
	void	RegionBrush();
	void	RegionSelectedBrushes();
	void	RegionApply();

	Entity* FindEntity(char *pszKey, char *pszValue);
	Entity* FindEntity(char *pszKey, int iValue);

	bool	IsBrushFiltered(Brush *b);
	int		CountTextures();	// different textures on the map's brushes; also stored in numTextures
private:
	void	RegionAdd();
	void	RegionRemove();

};

extern Map	g_map;


#endif
