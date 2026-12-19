//==============================
//	textures.h
//==============================
#ifndef __TEXTURES_H__
#define __TEXTURES_H__

#include <map>

class TextureGroup;
class Texture;

namespace Textures
{
	extern std::vector<TextureGroup*> groups;
	extern std::map<std::string, Texture*> texMap;

	extern TextureGroup group_unknown;	// bucket for bad textures
	extern TextureGroup group_solid;	// bucket for silly solid color entity textures

	extern bool animate;	// View > Animate Textures
	bool IsAnimated(Texture* t);	// is it one frame of a +0.. / +a.. set?
	Texture* Frame(Texture* t, bool firstOnly = false);	// the frame to show now (t itself if not animated)
	bool DrawSky(Texture* t, const double* normal, const std::vector<vec3>& pts, float dim);	// moving two-layer sky; false = not a sky
	extern bool animDrawn;	// something animated was drawn: the timer keeps redrawing
	bool AnyAnimated();	// any + set or * liquid loaded (decides whether the views redraw on a timer)
	void WarpST(Texture* t, const vec3& p, const float* st, float* out);	// * liquids: the wobble Quake gives them

	void Init();
	void LibraryChanged();
	void HandleChange();
	void ReloadAll();
	void RefreshUsedStatus();
	void FlushAll();

	Texture* CreateSolid(const std::string& name);
	Texture* CreateBroken(const std::string& name);
	Texture* ForName(const std::string& name);

	void MergeWadStrings(const std::string& wad1, const std::string& wad2, std::string& out);
	void LoadWadsFromWadstring(const std::string& wadstring);
	void LoadWad(const std::string& wadfile);
	void LoadFallbackWad(const std::string& wadstring);	// the project's fallbackWad, unless the wad string lists it
	int UnloadWad(const std::string& wadfile);	// returns how many of its textures were in use, -1 if not loaded
	int WadTexturesInUse(const std::string& wadfile);
	void LoadPalette();

	extern bool wadsDirty;	// the map changed: check which wads it needs
	void SyncMapWads();
	void RemoveFromNameMap(TextureGroup* tg);
	void AddToNameMap(TextureGroup* tg);
	void SelectFirstTexture();
	void ReloadGroup(TextureGroup* tg);
	void ReloadGroup(std::vector<TextureGroup*>::iterator tgIt);
	void CleanUnknowns();
	void FixWorkTexDef();

	void MenuLoadWad(const std::string& menuwad);
	void MenuReloadAll();
	void WadDirectoryChanged();	// the Wad Directory setting changed: read the wads again from there
	void MenuReloadGroup(TextureGroup* tg);

	// textures from the map's compiled .bsp, for names no loaded wad has (the map file is left alone)
	int LoadBspTextures(const std::string& bspPath, bool quiet);	// returns how many were added
	std::string BspSource();	// the .bsp textures were last filled in from, "" if none
	int LoadMapBspTextures();	// the .bsp next to the map, or in the build / project maps folder
	void MenuLoadBsp();
	void MenuExtractWad();	// Tools: write a .bsp's textures out as a .wad

	void SetTextureMode(const int mode);
	void SetDrawMode(const int mode);
};



#endif
