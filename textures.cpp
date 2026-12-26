//==============================
//	textures.cpp
//==============================

#include "pre.h"
#include "AnimClock.h"
#include "qe3.h"
#include "cfgvars.h"
#include "Tokenizer.h"
#include "StringFormatter.h"
#include "IO.h"
#include "PaletteReader.h"
#include "Texture.h"
#include "TexImages.h"
#include "TextureGroup.h"
#include "Textures.h"
#include "Map.h"
#include "select.h"
#include "WadReader.h"
#include "TextureView.h"
#include "WndMain.h"
#include "points.h"
#include <algorithm>
#include <set>
#include <fstream>


int		g_nTextureMode = GL_LINEAR_MIPMAP_LINEAR; // default
int		g_nTextureExtensionNumber = 1;
bool	g_bTexturesChanged = false;

//=====================================================

std::vector<TextureGroup*>	Textures::groups;
static std::string Wad_FullPath(const std::string& wadfile);
static std::vector<TextureGroup*> detachedGroups;	// unloaded wads: faces and undo steps may still point at their textures until the map closes
std::map<std::string, Texture*>	Textures::texMap;
bool Textures::animate = false;
bool Textures::animDrawn = false;

// animated texture sets: +0name..+9name cycle, +aname..+jname is the alternate set
static void FindAnimSeq(Texture *t)
{
	t->animSeq.clear();
	t->animStamp = Textures::texMap.size();
	const std::string &n = t->name;
	if (n.size() < 3 || n[0] != '+')
		return;
	const char c = (char)tolower((unsigned char)n[1]);
	const bool digit = c >= '0' && c <= '9';
	if (!digit && !(c >= 'a' && c <= 'j'))
		return;
	std::string base = n.substr(2);
	for (char &ch : base)
		ch = (char)tolower((unsigned char)ch);
	for (int i = 0; i < 10; i++)
	{
		std::string key = std::string("+") + (char)((digit ? '0' : 'a') + i) + base;
		auto it = Textures::texMap.find(key);
		if (it == Textures::texMap.end() || !it->second)
			break;
		t->animSeq.push_back(it->second);
	}
}

bool Textures::IsAnimated(Texture *t)
{
	if (!t || t->name.size() < 3 || t->name[0] != '+')
		return false;
	if (t->animStamp != texMap.size())
		FindAnimSeq(t);
	return t->animSeq.size() > 1;
}

void Textures::WarpST(Texture *t, const vec3 &p, const float *st, float *out)
{
	out[0] = st[0];
	out[1] = st[1];
	if (!animate || !t || t->name.empty() || t->name[0] != '*')
		return;
	const float tm = (float)(AnimTick() / 1000.0);
	animDrawn = true;
	out[0] += 0.035f * sinf(p.y * 0.04f + tm * 1.6f) + 0.02f * sinf(p.z * 0.05f + tm * 1.1f);
	out[1] += 0.035f * sinf(p.x * 0.04f + tm * 1.3f) + 0.02f * sinf(p.z * 0.05f + tm * 1.9f);
}

bool Textures::DrawSky(Texture *t, const double *normal, const std::vector<vec3> &pts, float dim)
{
	if (!animate || !t || !t->sky2 || pts.size() < 3)
		return false;
	// flat mapping from the dominant axis of the face, so neighbouring faces line up
	const double ax = fabs(normal[0]), ay = fabs(normal[1]), az = fabs(normal[2]);
	const int ua = ax >= ay && ax >= az ? 1 : 0, va = (az >= ax && az >= ay) ? 1 : 2;
	animDrawn = true;
	const float tm = (float)(AnimTick() / 1000.0);
	glPushAttrib(GL_ENABLE_BIT | GL_COLOR_BUFFER_BIT | GL_CURRENT_BIT);
	glEnable(GL_TEXTURE_2D);
	glColor4f(dim, dim, dim, 1.0f);
	for (int layer = 0; layer < 2; layer++)
	{
		if (layer == 0)
		{
			glDisable(GL_BLEND);
			t->skyBack.Bind();
		}
		else
		{
			glEnable(GL_BLEND);
			glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
			t->skyFront.Bind();
		}
		const float scale = 1.0f / 256.0f, speed = layer == 0 ? 0.012f : 0.03f;
		glBegin(GL_POLYGON);
		for (const vec3 &p : pts)
		{
			glTexCoord2f(p[ua] * scale + tm * speed, p[va] * scale + tm * speed * 0.5f);
			glVertex3f(p.x, p.y, p.z);
		}
		glEnd();
	}
	glPopAttrib();
	return true;
}

bool Textures::AnyAnimated()
{
	for (auto &kv : texMap)
		if (kv.second && (kv.second->sky2 || IsAnimated(kv.second) || (!kv.second->name.empty() && kv.second->name[0] == '*')))
			return true;
	return false;
}

Texture *Textures::Frame(Texture *t, bool firstOnly)
{
	if (!animate || !IsAnimated(t))
		return t;
	if (firstOnly)
	{
		const char c = (char)tolower((unsigned char)t->name[1]);
		if (c != '0' && c != 'a')
			return t;
	}
	animDrawn = true;
	// quake cycles at 5 frames a second
	const size_t frame = (size_t)((AnimTick() / 1000.0) * 5.0) % t->animSeq.size();
	return t->animSeq[frame];
}
TextureGroup				Textures::group_solid;
TextureGroup				Textures::group_unknown;

/*
==================
Textures::Init
==================
*/
void Textures::Init()
{
	Log::Print("Initializing textures\n");

	LoadPalette();

	// prepare null texture
	g_qeglobals.d_workTexDef.SetTemp("none");

	// create solid color group
	group_solid.name = "*solid";
	// * is invalid as a filename character, so a theoretical wad named "solid" can't collide
	
	//g_qeglobals.d_qtextures = nullptr;
}



/*
==================
Textures::LibraryChanged
==================
*/
void Textures::LibraryChanged()
{
	g_bTexturesChanged = true;
	g_vTexture.Refresh();
}

/*
==================
Textures::SyncMapWads

a wad goes into worldspawn's "wad" key as soon as a texture from it is used,
and comes out again once nothing uses it, if it was put there this way. wads
added by hand stay. runs after commands (and their undos), post-frame
==================
*/
bool Textures::wadsDirty = false;
static std::set<std::string> g_autoAddedWads;	// bases of the wads put in the key by this, for this map

static std::string Wads_Base(const std::string &path)
{
	size_t slash = path.find_last_of("/\\");
	std::string base = slash == std::string::npos ? path : path.substr(slash + 1);
	for (char &c : base)
		c = (char)tolower((unsigned char)c);
	return base;
}

static void Wads_UsedBy(Brush &list, std::set<const Texture*> &used)
{
	for (Brush *b = list.Next(); b && b != &list; b = b->Next())
	{
		if (b->owner && b->owner->IsPoint())
			continue;
		for (Face *f = b->faces; f; f = f->fnext)
			used.insert(f->texdef.Tex());
	}
}

void Textures::SyncMapWads()
{
	if (!wadsDirty || !g_map.world)
		return;
	wadsDirty = false;
	std::set<std::string> &autoAdded = g_autoAddedWads;

	std::set<const Texture*> used;
	Wads_UsedBy(g_map.brActive, used);
	Wads_UsedBy(g_brSelectedBrushes, used);
	Wads_UsedBy(g_map.brRegioned, used);

	// the key as it stands
	std::vector<std::string> key;
	std::string keyStr = g_map.world->GetKeyValue("wad");
	for (size_t start = 0; start <= keyStr.size();)
	{
		size_t end = keyStr.find(';', start);
		if (end == std::string::npos)
			end = keyStr.size();
		std::string w = keyStr.substr(start, end - start);
		while (!w.empty() && isspace((unsigned char)w.front())) w.erase(0, 1);
		while (!w.empty() && isspace((unsigned char)w.back())) w.pop_back();
		if (!w.empty())
			key.push_back(w);
		start = end + 1;
	}

	bool changed = false;
	std::set<std::string> usedBases;
	for (TextureGroup *tg : groups)
	{
		if (tg->fromBsp)
			continue;	// read from the compiled map: not a wad, never goes in the key
		bool inUse = false;
		for (Texture *t = tg->first; t && !inUse; t = t->next)
		{
			auto found = texMap.find(t->name);
			inUse = used.count(t) && found != texMap.end() && found->second == t;	// not stomped by another wad
		}
		if (!inUse)
			continue;
		std::string base = Wads_Base(tg->name);
		usedBases.insert(base);
		bool listed = false;
		for (const std::string &k : key)
			listed = listed || Wads_Base(k) == base;
		if (!listed)
		{
			std::string name = tg->name;
			std::replace(name.begin(), name.end(), '\\', '/');
			key.push_back(name);
			autoAdded.insert(base);
			changed = true;
			Log::Print(_S("Added %s to the map's wads\n") << name);
		}
	}
	for (auto it = key.begin(); it != key.end();)
	{
		std::string base = Wads_Base(*it);
		if (autoAdded.count(base) && !usedBases.count(base))
		{
			Log::Print(_S("Removed %s from the map's wads (no longer used)\n") << *it);
			autoAdded.erase(base);
			it = key.erase(it);
			changed = true;
		}
		else
			++it;
	}
	if (!changed)
		return;

	std::string out;
	for (size_t i = 0; i < key.size(); i++)
		out += (i ? ";" : "") + key[i];
	g_map.world->SetKeyValue("wad", out);
	WndMain_UpdateWindows(W_ENTITY | W_TEXTURE);
}

/*
==================
Textures::HandleChange

some texture housekeeping is best done post-frame so it isn't repeated
wastefully, ie after each wad loaded in sequence
==================
*/
void Textures::HandleChange()
{
	if (!g_bTexturesChanged) return;

	// 1) remove dead unknown textures that may have been replaced by real textures
	Textures::CleanUnknowns();
	// 2) remove any dead icons in the texture browser
	g_vTexture.Refresh();
	// 3) sort out what texture is selected/bound
	Textures::FixWorkTexDef();
	// 2 comes before 3 because FWTD may select the first texture in the browser as a
	// default, but if the map is new and all textures are flushed, that first texture
	// is a null reference

	WndMain_UpdateWindows(W_CAMERA | W_TEXTURE | W_SURF);

	g_bTexturesChanged = false;
}


/*
==================
Textures::CleanUnknowns

clean up old unknown textures since they're not owned by a wad, and thus not
cleaned up the normal way

TODO: interfaces exist to solve this problem
==================
*/
void Textures::CleanUnknowns()
{
	Texture **tex, *temp;

	if (group_unknown.numTextures > 0)
	{
		for (tex = &group_unknown.first; *tex; )
		{
			if (*tex != texMap[(*tex)->name])
			{
				temp = *tex;
				*tex = (*tex)->next;
				delete temp;
				group_unknown.numTextures--;
			}
			else
			{
				tex = &(*tex)->next;
			}
		}
	}
}

/*
==================
Textures::FixWorkTexDef

keep texture name in surface inspector, texture pointer in worktexdef, and selected
texture in the texture browser all valid and in sync

TODO: interfaces exist to solve this problem
==================
*/
void Textures::FixWorkTexDef()
{
	const Texture* tex = g_qeglobals.d_workTexDef.Tex();	// ensure name/ptr sync
	g_vTexture.ChooseTexture(&g_qeglobals.d_workTexDef);
	g_vTexture.ResetScroll();
}


//=====================================================



/*
==================
Textures::FlushAll
==================
*/
void Textures::FlushAll()
{
	g_autoAddedWads.clear();	// a new map starts with its own wad list
	g_map.numTextures = 0;

	// delete all texture groups
	for (auto tgIt = groups.begin(); tgIt != groups.end(); tgIt++)
		delete *tgIt;
	groups.clear();
	for (auto tg : detachedGroups)
		delete tg;
	detachedGroups.clear();
	group_unknown.Flush();
	g_qeglobals.d_workTexDef.SetTemp("none");
	Textures::texMap.clear();
	LibraryChanged();
}


/*
==================
Textures::RefreshUsedStatus
==================
*/
void Textures::RefreshUsedStatus()
{
	g_map.numTextures = 0;

	// call clearused on all texture groups
	for (auto tgIt = groups.begin(); tgIt != groups.end(); tgIt++)
		(*tgIt)->ClearUsed();
	group_unknown.ClearUsed();	// don't forget meee

	// refresh texdefs to reset used status
	// TODO: this should go anywhere else?
	Brush* b;
	for (b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = b->Next())
		b->RefreshTexdefs();
	for (b = g_map.brActive.Next(); b != &g_map.brActive; b = b->Next())
		b->RefreshTexdefs();
	for (b = g_map.brRegioned.Next(); b != &g_map.brRegioned; b = b->Next())
		b->RefreshTexdefs();

	g_vTexture.Refresh();
}



//=====================================================




/*
==================
Textures::CreateSolid

lunaran TODO: do we really still need a 1px texture for a color, or can we just
	render vtx color on a universal white texture
==================
*/
Texture *Textures::CreateSolid(const std::string& name)
{
	int			gltex = 0;
	WadReader	wl;
	vec3		color;
	byte		data[4];
	Texture		*solidtex;

	// make solid texture from name
	//sscanf(name, "#%f %f %f", &color[0], &color[1], &color[2]);
	strlib::HexToRGB(name, color);

	data[0] = color[0];// * 255;
	data[1] = color[1];// * 255;
	data[2] = color[2];// * 255;
	data[3] = 1;

	solidtex = new Texture(1, 1, name, color, (char*)data);

	// stash in the solid color group
	group_solid.Add(solidtex);
	return solidtex;
}

/*
==================
Textures::CreateBroken

universal stand in for all broken texture entries
==================
*/
Texture* Textures::CreateBroken(const std::string& name)
{
	int			gltex = 0;
	WadReader	wl;
	vec3		color;
	byte		data[64 * 64 * 4] = { 0 };
	int			x, y, ofs;

	// hot programmer pink checkerboard
	for (x = 0; x < 32; x++) for (y = 0; y < 32; y++)
	{
		ofs = 4 * (x * 64 + y);
		data[ofs] = 255;
		data[ofs + 2] = 255;
		data[ofs + 3] = 255;

		ofs = 4 * ((x+32) * 64 + y + 32);
		data[ofs] = 255;
		data[ofs + 2] = 255;
		data[ofs + 3] = 255;
	}
	
	color[0] = color[2] = 128;
	color[1] = 0;

	return new Texture(64, 64, name, color, (char*)data);
}

/*
==================
Textures::ForName

keeping every wad in a separate group means textures with matching names
never clash, which would be great if not for the fact that it's inconsistent with
the way qbsp behaves (where textures loaded later override those loaded earlier).
an unordered_map speeds up lookups, and also provides late-stomps-early as a
convenient side effect.
==================
*/
Texture *Textures::ForName(const std::string& name)
{
	Texture* tx;
	std::string namelc = name;
	strlib::ToLower(namelc);

	// keep the solid textures out of the main texture space
	if (name[0] == '#')
	{
		// don't use ForName here - if it's not in the hash map, it's strcmp city
		vec3 color;
		strlib::HexToRGB(name, color);
		tx = group_solid.ByColor(color);
		if (!tx)
		{
			tx = CreateSolid(name);
		}
		return tx;
	}

	// check the global texture name map
	tx = texMap[namelc];
	if (tx)
	{
		tx->Use();
		return tx;
	}

	// still not found, make nulltexture and put it in the unknown wad
	tx = CreateBroken(namelc);
	tx->next = nullptr;

	group_unknown.Add(tx);
	texMap[namelc] = tx;

	LibraryChanged();
	return tx;
}

/*
==================
Textures::RemoveFromNameMap

do before deleting a texturegroup that is potentially used

the null indexes are okay because they'll turn into notextures in 
the unknown group if they're used again
==================
*/
void Textures::RemoveFromNameMap(TextureGroup* tg)
{
	for (Texture* q = tg->first; q; q = q->next)
	{
		texMap[q->name] = nullptr;
		if (q->used)
			g_map.numTextures--;
	}
	
	LibraryChanged();
}

/*
==================
Textures::AddToNameMap
==================
*/
static bool Tex_IsUnknown(const Texture* t)
{
	for (Texture* u = Textures::group_unknown.first; u; u = u->next)
		if (u == t)
			return true;
	return false;
}

void Textures::AddToNameMap(TextureGroup* tg)
{
	Texture* old;
	for (Texture* q = tg->first; q; q = q->next)
	{
		old = texMap[q->name];
		if (tg->fromBsp && old && !Tex_IsUnknown(old))
			continue;	// textures from a .bsp only fill in what no wad has
		texMap[q->name] = q;
	}

	LibraryChanged();
}

/*
==================
Textures::SelectFirstTexture
FIXME: belongs in the view?
==================
*/
void Textures::SelectFirstTexture()
{
	if (groups.empty())
		return;
	if (!groups.front()->numTextures)
		return;

	Texture* tex = groups.front()->first;
	if (!tex) return;

	g_qeglobals.d_workTexDef.Set(tex);
	g_vTexture.ChooseTexture(&g_qeglobals.d_workTexDef);
}


/*
==================
Textures::ReloadGroup
==================
*/
void Textures::ReloadGroup(TextureGroup* tg)
{
	for (auto tgIt = groups.begin(); tgIt != groups.end(); tgIt++)
	{
		if (*tgIt == tg)
		{
			ReloadGroup(tgIt);
			return;
		}
	}
}

void Textures::ReloadGroup(std::vector<TextureGroup*>::iterator tgIt)
{
	TextureGroup *oldwad, *newwad;
	Texture* temp;
	WadReader wl;
	std::string wadpath;

	oldwad = *tgIt;
	if (oldwad->fromBsp)
		return;	// not a wad: MenuReloadGroup reads the .bsp again
	wadpath = Wad_FullPath(oldwad->name);
	try
	{
		newwad = wl.Read(wadpath);
	}
	catch (qe3_exception)
	{
		return;	// errors will already be in the console
	}
	if (!newwad)
		return;	// the wad is gone or damaged: keep what was loaded

	newwad->id = oldwad->id;

	// copy used status so we don't have to rebuild the whole map to restore it
	for (Texture* tex = newwad->first; tex; tex = tex->next)
	{
		Texture *otex = oldwad->ForName(tex->name);
		if (otex)	// already flushed if not
			tex->used = otex->used;
	}

	Textures::RemoveFromNameMap(oldwad);

	// swap new wad data into old TextureGroup so its position doesn't have to change
	// this lets the texture browser keep persistent state about texture groups
	assert(oldwad->id == newwad->id);
	temp = oldwad->first;
	oldwad->first = newwad->first;
	newwad->first = temp;
	oldwad->numTextures = newwad->numTextures;
	delete newwad;	// will now take oldwad's textures with it

	Textures::AddToNameMap(oldwad);

	LibraryChanged();
}


/*
==================
Textures::ReloadAll
==================
*/
void Textures::ReloadAll()
{
	for (auto tgIt = groups.begin(); tgIt != groups.end(); tgIt++)
		ReloadGroup(tgIt);

	LibraryChanged();
}

/*
==================
Textures::MergeWadStrings
==================
*/
void Textures::MergeWadStrings(const std::string& wad1, const std::string& wad2, std::string& out)
{
	if (wad1.length() <= 1 && wad2.length() <= 1)
		return;
	if (wad1.length() <= 1)
	{
		out = wad2;
		return;
	}
	if (wad2.length() <= 1)
	{
		out = wad1;
		return;
	}

	std::string w = wad1;
	StringViewList wads;
	w.append(" ");
	w.append(wad2);
	std::replace(w.begin(), w.end(), ';', ' ');

	Tokenizer tkr(w);
	tkr.All(wads);
	strlib::RemoveDuplicates(wads);

	out.clear();
	out.reserve(wads.size() * 16);
	for (int i = 0; i < wads.size(); out.append(";"))
	{
		out.append(wads[i++]);
		if (i == wads.size())
			break;
	}
}

/*
==================
Textures::UnloadWad

takes a wad out of the browser and the name lookup. the textures themselves
stay alive until the map is closed, so nothing that still points at them breaks
==================
*/
int Textures::WadTexturesInUse(const std::string& wadfile)
{
	for (auto tg : groups)
	{
		if (tg->name != wadfile)
			continue;
		int used = 0;
		for (Texture* t = tg->first; t; t = t->next)
			if (t->used)
				used++;
		return used;
	}
	return -1;
}

int Textures::UnloadWad(const std::string& wadfile)
{
	for (auto tgIt = groups.begin(); tgIt != groups.end(); ++tgIt)
	{
		if ((*tgIt)->name != wadfile)
			continue;
		TextureGroup* tg = *tgIt;
		int used = WadTexturesInUse(wadfile);
		groups.erase(tgIt);
		RemoveFromNameMap(tg);
		for (auto other : groups)	// names it shared with other wads go back to them
			AddToNameMap(other);
		detachedGroups.push_back(tg);
		LibraryChanged();
		return used;
	}
	return -1;
}

/*
==================
Textures::LoadWadsFromWadstring
==================
*/
void Textures::LoadWadsFromWadstring(const std::string& wadstring)
{
	LoadFallbackWad(wadstring);	// first, so the map's own wads win on shared names
	std::string w = wadstring;
	Tokenizer tkr(wadstring);
	tkr.SplitBy(";");

	while(!tkr.AtEnd())
	{
		w = std::string(tkr.Next());
		if (!w.empty() && w != ";")
			Textures::LoadWad(w);
	}

	LibraryChanged();
}

/*
==================
Textures::LoadFallbackWad

the project's fallback wad holds the special textures (trigger, clip, skip...)
so they always show; it only joins the map's wad key once one is used
==================
*/
void Textures::LoadFallbackWad(const std::string& wadstring)
{
	const std::string &fb = g_project.fallbackWad;
	if (fb.empty())
		return;
	std::string base = Wads_Base(fb);
	Tokenizer tkr(wadstring);
	tkr.SplitBy(";");
	while (!tkr.AtEnd())
	{
		std::string w(tkr.Next());
		if (w != ";" && Wads_Base(w) == base)
			return;	// the map lists it: loaded with the rest
	}
	for (TextureGroup *tg : groups)
		if (Wads_Base(tg->name) == base)
			return;	// already here
	if (!IO::FileExists(Wad_FullPath(fb)))
		return;
	LoadWad(fb);
}

/*
==================
Wad_FullPath

relative wad names: the project's wad folder first, then the map's own folder
(where qbsp looks)
==================
*/
static std::string Wad_FullPath(const std::string& wadfile)
{
	if (IO::IsPathAbsolute(wadfile))
		return wadfile;
	// the wad manager can write names relative to the map file or to the
	// Quake folder; older maps have names relative to the project's wad folder
	std::string candidates[7];
	candidates[0] = g_project.wadPath + wadfile;
	candidates[3] = g_project.wadPath + IO::FileName(wadfile);	// "gfx/start.wad" when the wad folder already is gfx
	if (!g_map.name.empty())
	{
		std::string mapDir = g_map.name;
		size_t slash = mapDir.find_last_of("/\\");
		if (slash != std::string::npos)
			candidates[1] = mapDir.substr(0, slash + 1) + wadfile;
	}
	if (!g_cfgEditor.QuakePath.empty())
	{
		std::string q = g_cfgEditor.QuakePath;
		if (q.back() != '/' && q.back() != '\\')
			q.push_back('/');
		candidates[2] = q + wadfile;
	}
	{
		// last: the folder of the exe, so the bundled startup map's wad needs no setup
		char exe[MAX_PATH];
		GetModuleFileNameA(NULL, exe, MAX_PATH);
		std::string d(exe);
		candidates[4] = d.substr(0, d.find_last_of('\\') + 1) + IO::FileName(wadfile);
	}
	if (!g_cfgEditor.QuakePath.empty())
	{	// a mod without wads of its own uses Quake's: id1/gfx, then id1
		std::string q = g_cfgEditor.QuakePath;
		if (q.back() != '/' && q.back() != '\\')
			q.push_back('/');
		candidates[5] = q + "id1/gfx/" + IO::FileName(wadfile);
		candidates[6] = q + "id1/" + IO::FileName(wadfile);
	}
	for (auto& c : candidates)
		if (!c.empty() && IO::FileExists(c))
			return c;
	return candidates[0];
}

/*
==================
Textures::LoadWad
==================
*/
void Textures::LoadWad(const std::string& wadfile)
{
	WadReader wl;
	TextureGroup *oldwad, *newwad;
	bool refresh = false;
	std::string wadpath;

	wadpath = Wad_FullPath(wadfile);

	// check if the wad is already loaded and replace it
	auto tgIt = groups.begin();
	for (tgIt; tgIt != groups.end(); tgIt++)
	{
		if ((*tgIt)->name == wadfile)
			break;
	}
	if (tgIt != groups.end())
	{
		oldwad = *tgIt;

		newwad = wl.Read(wadpath);
		if (!newwad) 
			return;	// errors will already be in the console
		newwad->name = wadfile;
		Textures::RemoveFromNameMap(oldwad);
		*tgIt = newwad;
		delete oldwad;
	}
	else
	{
		newwad = wl.Read(wadpath);
		if (!newwad)
			return;

		newwad->name = wadfile;
		groups.push_back(newwad);
		//std::sort(groups.begin(),groups.end(),TextureGroup::sortcmp);
	}

	Textures::AddToNameMap(newwad);
	LibraryChanged();
	Log::PrintColor(_S("  Wad  %s  (%i textures)\n") << wadpath << newwad->numTextures, Log::DimColor);
}

void Textures::LoadPalette()
{
	// palette load attempts, in order:
	// g_project.paletteFile
	// g_project.wadPath + paletteFile name
	// working dir/palette.lmp

	PaletteReader pr;

	if (!g_project.paletteFile.empty())
	{
		Log::Print(_S("Loading palette from project: %s\n") << g_project.paletteFile);
		if (pr.Load(g_project.paletteFile))
			return;

		std::string pfname = _S("%s/%s") << g_project.wadPath << IO::FileName(g_project.paletteFile);
		Log::Print(_S("Checking for palette in texture path: %s\n") << pfname);
		if (pr.Load(pfname))
			return;

		Log::Print("Palette file not found: using the built-in Quake palette.\n");
	}

	pr.LoadDefault();
}


//=====================================================



/*
==================
Textures::MenuLoadWad
==================
*/
void Textures::MenuLoadWad(const std::string& menuwad)
{
	LoadWad(menuwad);

	LibraryChanged();

	// refresh texture assignments on all brushes after a manual wad load, since
	// the loaded wad might refresh an existing wad or fill in some broken textures
	g_map.BuildBrushData();
}

/*
==================
Textures::MenuReloadAll
==================
*/
void Textures::MenuReloadAll()
{	// "Reset wads": back to the worldspawn's wads (plus the fallback), read fresh;
	// wads opened just for browsing go, unless the map uses one of their textures
	TexImages::Rescan();
	std::string key = g_map.world ? g_map.world->GetKeyValue("wad") : std::string();
	std::vector<std::string> keep;
	if (!g_project.fallbackWad.empty())
		keep.push_back(Wads_Base(g_project.fallbackWad));
	Tokenizer tkr(key);
	tkr.SplitBy(";");
	while (!tkr.AtEnd())
	{
		std::string w(tkr.Next());
		if (!w.empty() && w != ";")
			keep.push_back(Wads_Base(w));
	}
	std::vector<std::string> drop;
	for (TextureGroup *tg : groups)
		if (std::find(keep.begin(), keep.end(), Wads_Base(tg->name)) == keep.end() && WadTexturesInUse(tg->name) <= 0)
			drop.push_back(tg->name);
	for (const std::string &w : drop)
	{
		UnloadWad(w);
		Log::Print(_S("Unloaded %s\n") << w);
	}
	ReloadAll();
	LoadWadsFromWadstring(key);	// anything listed but not loaded
	g_map.BuildBrushData();
}

/*
==================
Textures::WadDirectoryChanged

the Wad Directory setting changed: everything is read again from the new folder
(the worldspawn's wads and the fallback wad; wads opened just for browsing go)
==================
*/
void Textures::WadDirectoryChanged()
{
	std::vector<std::string> names, bsps;
	for (TextureGroup *tg : groups)
	{
		names.push_back(tg->name);
		if (tg->fromBsp)
			bsps.push_back(tg->name);
	}
	for (const std::string &w : names)
		UnloadWad(w);
	LoadWadsFromWadstring(g_map.world ? g_map.world->GetKeyValue("wad") : std::string());
	for (const std::string &b : bsps)
		LoadBspTextures(b, true);	// still fills whatever the new folder's wads lack
	LibraryChanged();
	g_map.BuildBrushData();
}

/*
==================
Textures::MenuReloadGroup
==================
*/
void Textures::MenuReloadGroup(TextureGroup* tg)
{
	TexImages::Rescan();
	if (tg && tg->fromBsp)
	{
		std::string path = tg->name;
		UnloadWad(path);
		LoadBspTextures(path, false);
		g_map.BuildBrushData();
		return;
	}
	ReloadGroup(tg);
	g_map.BuildBrushData();
}


/*
==================
Textures from a compiled map

a map whose wads are gone can still show its textures if qbsp put them in the
.bsp (it does unless run with -notex). they only fill in names no loaded wad
has, sit in the browser as their own group, and never go in the wad key, so the
map file is unchanged: to keep them, extract them to a wad with a wad tool
==================
*/
static std::string g_lastBspSource;	// the .bsp the textures were last filled in from
std::string Textures::BspSource() { return g_lastBspSource; }

static std::string Bsp_Find()
{
	if (g_map.name.empty())
	{	// unsaved: only a .bsp the map itself names (File > Import BSP)
		const std::string kept = g_map.world ? g_map.world->GetKeyValue("_sge_texbsp") : "";
		return !kept.empty() && IO::FileExists(kept) ? kept : std::string();
	}
	std::string path = g_map.name;
	size_t dot = path.find_last_of('.');
	size_t slash = path.find_last_of("\\/");
	std::string stem = (dot != std::string::npos && (slash == std::string::npos || dot > slash)) ? path.substr(0, dot) : path;
	std::string base = slash == std::string::npos ? stem : stem.substr(slash + 1);
	std::vector<std::string> cands;
	cands.push_back(stem + ".bsp");	// next to the .map
	for (std::string d : { g_buildMapsDir, g_project.mapPath })	// where the last build / the project puts them
	{
		if (d.empty())
			continue;
		if (d.back() != '/' && d.back() != '\\')
			d.push_back('\\');
		cands.push_back(d + base + ".bsp");
	}
	for (const std::string &c : cands)
		if (IO::FileExists(c))
			return c;
	// a map saved under a new name has no .bsp yet: the one its textures came from is kept in the map
	if (g_map.world)
	{
		const std::string kept = g_map.world->GetKeyValue("_sge_texbsp");
		if (!kept.empty() && IO::FileExists(kept))
			return kept;
	}
	return std::string();
}

int Textures::LoadBspTextures(const std::string& bspPath, bool quiet)
{
	for (TextureGroup *tg : groups)
		if (tg->fromBsp && !_stricmp(tg->name.c_str(), bspPath.c_str()))
		{
			UnloadWad(tg->name);	// read it fresh
			break;
		}

	// only names nothing else has: a wad texture always wins
	auto want = [](const std::string &lc) {
		auto it = texMap.find(lc);
		return it == texMap.end() || !it->second || Tex_IsUnknown(it->second);
	};
	int total = 0, noPixels = 0;
	std::string why;
	WadReader wl;
	TextureGroup *tg = wl.ReadBsp(bspPath, want, total, noPixels, why);
	if (!tg)
	{
		Log::Warning(_S("Couldn't read textures from %s: %s") << bspPath << why);
		return 0;
	}
	if (!tg->numTextures)
	{
		if (noPixels && noPixels == total)
			Log::Warning(_S("%s has no texture pixels (compiled with -notex?)") << bspPath);
		else if (!quiet)
			Log::Print(_S("%s has no textures the loaded wads are missing\n") << bspPath);
		delete tg;
		return 0;
	}
	const int added = tg->numTextures;
	g_lastBspSource = bspPath;
	groups.push_back(tg);
	AddToNameMap(tg);
	LibraryChanged();
	Log::PrintColor(_S("  Bsp  %s  (%i missing texture%s filled in; the wad key is unchanged)\n") << bspPath << added << (added == 1 ? "" : "s"), Log::DimColor);
	if (noPixels)
		Log::Warning(_S("%i texture%s in %s have no pixels (-notex)") << noPixels << (noPixels == 1 ? "" : "s") << bspPath);
	return added;
}

int Textures::LoadMapBspTextures()
{
	std::string bsp = Bsp_Find();
	if (bsp.empty())
	{
		Log::Print("No .bsp of this map found to take the missing textures from\n");
		return 0;
	}
	return LoadBspTextures(bsp, true);
}

void Textures::MenuLoadBsp()
{
	char file[MAX_PATH] = {};
	std::string found = Bsp_Find();
	strncpy(file, found.c_str(), MAX_PATH - 1);
	std::string dir;
	if (found.empty() && !g_map.name.empty() && g_map.name.find_last_of("\\/") != std::string::npos)
		dir = g_map.name.substr(0, g_map.name.find_last_of("\\/"));

	OPENFILENAMEA ofn = {};
	ofn.lStructSize = sizeof(ofn);
	ofn.hwndOwner = g_hwndMain;
	ofn.lpstrFilter = "Compiled Quake map (*.bsp)\0*.bsp\0All Files (*.*)\0*.*\0";
	ofn.lpstrFile = file;
	ofn.nMaxFile = sizeof(file);
	ofn.lpstrInitialDir = dir.empty() ? NULL : dir.c_str();
	ofn.lpstrTitle = "Load Missing Textures from BSP";
	ofn.Flags = OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST | OFN_LONGNAMES | OFN_EXPLORER | OFN_NOCHANGEDIR;
	if (!GetOpenFileNameA(&ofn))
		return;

	Sys_BeginWait();
	if (LoadBspTextures(file, false))
		g_map.BuildBrushData();
	Sys_EndWait();
}

/*
==================
Textures::MenuExtractWad

Tools > Extract .wad from .BSP: copies every texture that has pixels from a
compiled map's texture lump into a new WAD2 (the miptex lumps go across as they
are, so nothing is converted and the palette stays the engine's). textures with
no pixels (-notex) are skipped and counted
==================
*/
void Textures::MenuExtractWad()
{
	char file[MAX_PATH] = {};
	std::string found = Bsp_Find();
	strncpy(file, found.c_str(), MAX_PATH - 1);

	OPENFILENAMEA ofn = {};
	ofn.lStructSize = sizeof(ofn);
	ofn.hwndOwner = g_hwndMain;
	ofn.lpstrFilter = "Compiled Quake map (*.bsp)\0*.bsp\0All Files (*.*)\0*.*\0";
	ofn.lpstrFile = file;
	ofn.nMaxFile = sizeof(file);
	ofn.lpstrTitle = "Extract .wad from .BSP - choose the .bsp";
	ofn.Flags = OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST | OFN_LONGNAMES | OFN_EXPLORER | OFN_NOCHANGEDIR;
	if (!GetOpenFileNameA(&ofn))
		return;
	const std::string bsp = file;

	std::ifstream f(bsp, std::ios::binary);
	if (!f)
	{
		Log::Warning(_S("Extract wad: couldn't open %s") << bsp);
		return;
	}
	f.seekg(0, std::ios::end);
	const long long fileSize = (long long)f.tellg();
	f.seekg(0, std::ios::beg);
	int header[1 + 15 * 2] = {};
	if (fileSize < (long long)sizeof(header) || !f.read((char*)header, sizeof(header)))
	{
		Log::Warning(_S("Extract wad: %s is too short to be a .bsp") << bsp);
		return;
	}
	const int version = header[0];
	const int VER_BSP2 = 'B' | ('S' << 8) | ('P' << 16) | ('2' << 24), VER_BSP2RMQ = '2' | ('P' << 8) | ('S' << 16) | ('B' << 24);
	if (version != 29 && version != VER_BSP2 && version != VER_BSP2RMQ)
	{
		Log::Warning(_S("Extract wad: %s is not a Quake .bsp (BSP29, BSP2 or 2PSB)") << bsp);
		return;
	}
	const long long lumpOfs = header[1 + 2 * 2], lumpLen = header[1 + 2 * 2 + 1];
	if (lumpLen < 4 || lumpOfs < 0 || lumpOfs + lumpLen > fileSize)
	{
		Log::Warning(_S("Extract wad: %s has no texture lump") << bsp);
		return;
	}
	std::vector<char> lump((size_t)lumpLen);
	f.seekg(lumpOfs, std::ios::beg);
	if (!f.read(lump.data(), lumpLen))
	{
		Log::Warning(_S("Extract wad: couldn't read the texture lump of %s") << bsp);
		return;
	}
	const int count = *(const int*)lump.data();
	if (count < 0 || 4 + (long long)count * 4 > lumpLen)
	{
		Log::Warning(_S("Extract wad: the texture lump of %s is damaged") << bsp);
		return;
	}
	const int* ofs = (const int*)(lump.data() + 4);

	struct Entry { std::string name; long long start, size; };
	std::vector<Entry> list;
	std::set<std::string> seen;
	int noPixels = 0, bad = 0;
	for (int i = 0; i < count; ++i)
	{
		if (ofs[i] < 0 || ofs[i] + 40LL > lumpLen)
		{
			noPixels++;	// -1: qbsp found no such texture
			continue;
		}
		const char* p = lump.data() + ofs[i];
		char name[17] = {};
		memcpy(name, p, 16);
		if (!name[0])
			continue;
		const int w = *(const int*)(p + 16), h = *(const int*)(p + 20), o0 = *(const int*)(p + 24);
		if (w < 1 || h < 1 || w > 4096 || h > 4096 || (w & 15) || (h & 15))
		{
			bad++;
			continue;
		}
		if (o0 <= 0)
		{
			noPixels++;	// header only: -notex
			continue;
		}
		const long long size = (long long)o0 + (long long)w * h * 85 / 64;	// four mip levels
		if ((long long)ofs[i] + size > lumpLen)
		{
			noPixels++;
			continue;
		}
		std::string lc = name;
		strlib::ToLower(lc);
		if (!seen.insert(lc).second)
			continue;	// the same texture twice
		list.push_back({ name, ofs[i], size });
	}
	if (list.empty())
	{
		Log::Warning(_S("Extract wad: %s has no textures with pixels (compiled with -notex?)") << bsp);
		return;
	}

	std::string outDef = bsp.substr(0, bsp.find_last_of('.')) + ".wad";
	char out[MAX_PATH] = {};
	strncpy(out, outDef.c_str(), MAX_PATH - 1);
	OPENFILENAMEA sfn = {};
	sfn.lStructSize = sizeof(sfn);
	sfn.hwndOwner = g_hwndMain;
	sfn.lpstrFilter = "Quake wad (*.wad)\0*.wad\0";
	sfn.lpstrFile = out;
	sfn.nMaxFile = sizeof(out);
	sfn.lpstrDefExt = "wad";
	sfn.lpstrTitle = "Extract .wad from .BSP - save the .wad";
	sfn.Flags = OFN_PATHMUSTEXIST | OFN_OVERWRITEPROMPT | OFN_LONGNAMES | OFN_EXPLORER | OFN_NOCHANGEDIR;
	if (!GetSaveFileNameA(&sfn))
		return;

	std::vector<char> data;
	data.resize(12);
	struct Dir { int filepos, disksize, size; char type, comp, pad[2]; char name[16]; };
	std::vector<Dir> dir;
	for (const Entry& e : list)
	{
		Dir d = {};
		d.filepos = (int)data.size();
		d.disksize = d.size = (int)e.size;
		d.type = 0x44;	// miptex
		memcpy(d.name, e.name.c_str(), e.name.size() < 16 ? e.name.size() : 16);
		dir.push_back(d);
		data.insert(data.end(), lump.data() + e.start, lump.data() + e.start + e.size);
		while (data.size() & 3)
			data.push_back(0);
	}
	memcpy(data.data(), "WAD2", 4);
	*(int*)(data.data() + 4) = (int)dir.size();
	*(int*)(data.data() + 8) = (int)data.size();
	const char* dp = (const char*)dir.data();
	data.insert(data.end(), dp, dp + dir.size() * sizeof(Dir));

	std::ofstream o(out, std::ios::binary | std::ios::trunc);
	if (!o || !o.write(data.data(), (std::streamsize)data.size()))
	{
		Log::Warning(_S("Extract wad: couldn't write %s") << out);
		return;
	}
	Log::Print(_S("Extracted %i textures from %s to %s\n") << (int)list.size() << bsp << out);
	if (noPixels)
		Log::Warning(_S("%i texture%s skipped: no pixels (-notex)") << noPixels << (noPixels == 1 ? "" : "s"));
	if (bad)
		Log::Warning(_S("%i texture%s skipped: odd size") << bad << (bad == 1 ? "" : "s"));
}

/*
==================
Textures::SetTextureMode
==================
*/
void Textures::SetTextureMode(const int mode)
{
	g_cfgUI.TextureMode = min(max(0, mode), 5);

	for (auto tmIt = texMap.begin(); tmIt != texMap.end(); ++tmIt)
	{
		tmIt->second->glTex.Bind();
		tmIt->second->glTex.SetMode(mode);
		if (tmIt->second->image)
		{
			tmIt->second->image->Bind();
			tmIt->second->image->SetMode(mode);
		}
	}

	// select the default texture
	glBindTexture(GL_TEXTURE_2D, 0);

	glFinish();
}

/*
==================
Textures::SetDrawMode
==================
*/
void Textures::SetDrawMode(const int mode)
{
	HMENU	hMenu;
	hMenu = GetMenu(g_hwndMain);

	CheckMenuItem(hMenu, ID_DRAWMODE_WIREFRAME, MF_UNCHECKED);
	CheckMenuItem(hMenu, ID_DRAWMODE_FLATSHADE, MF_UNCHECKED);
	CheckMenuItem(hMenu, ID_DRAWMODE_TEXTURED, MF_UNCHECKED);
	CheckMenuItem(hMenu, ID_DRAWMODE_GRAYBOX, MF_UNCHECKED);

	switch (mode)
	{
	case 0:	// wireframe
		g_cfgUI.DrawMode = CD_WIRE;
		CheckMenuItem(hMenu, ID_DRAWMODE_WIREFRAME, MF_CHECKED);
		break;
	case 1:	// flatshade
		g_cfgUI.DrawMode = CD_FLAT;
		CheckMenuItem(hMenu, ID_DRAWMODE_FLATSHADE, MF_CHECKED);
		break;
	case 3:	// graybox
		g_cfgUI.DrawMode = CD_GRAYBOX;
		CheckMenuItem(hMenu, ID_DRAWMODE_GRAYBOX, MF_CHECKED);
		break;
	case 2:	// textured
	default:
		g_cfgUI.DrawMode = CD_TEXTURED;
		CheckMenuItem(hMenu, ID_DRAWMODE_TEXTURED, MF_CHECKED);
		break;
	}
}
