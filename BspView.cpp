//==============================
//	BspView.cpp
//==============================
// Reads a compiled .bsp (BSP29, BSP2, 2PSB) and keeps it as a mesh per texture, its edges for the
// 2D views and its entity list. Nothing of it enters the map: it is only drawn.

#include "pre.h"
#include "AnimClock.h"
#include "face.h"
#include "Models.h"
#include "cfgvars.h"
#include <map>
#include "qe3.h"
#include "map.h"
#include "Texture.h"
#include "Textures.h"
#include "Palette.h"
#include "Window.h"
#include "Log.h"
#include "IO.h"
#include "WndMain.h"
#include "points.h"
#include "BspView.h"
#include "BspVis.h"
#include "Theme.h"
#include "CameraView.h"
#include "resource.h"
#include "GridView.h"
#include "ExtCmd.h"
#include "WndFiles.h"
#include "win_dlg.h"
#include "FilePick.h"
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_TGA
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#include "stb_image.h"
#include "syslib.h"
#include "cfgvars.h"

#include <fstream>
#include <tuple>
#include <string>
#include <vector>
#include <set>
#include <algorithm>
#include <cstdio>

extern bool g_bAnimModels, g_bBoxEntities, g_bAnimModelsDrawn, g_bSpinDrawn;

namespace
{
	struct Lump { int ofs, len; };
	struct bplane { float n[3], dist; int type; };
	struct btexinfo { float vecs[2][4]; int miptex, flags; };
	struct bface16 { short plane, side; int firstedge; short numedges, texinfo; unsigned char styles[4]; int lightofs; };
	struct bface32 { int plane, side, firstedge, numedges, texinfo; unsigned char styles[4]; int lightofs; };
	struct bmip { char name[16]; unsigned w, h, ofs[4]; };
	enum { G_QUAKE, G_HEXEN2, G_HALFLIFE, G_QUAKE2 };
	int g_game = G_QUAKE;

	// Quake 2 skybox: six pictures from env/<sky>ft, bk, up, dn, rt, lf (the cube map's face order, as in the .LIT Preview)
	struct SkyImg { int w = 0, h = 0; std::vector<unsigned char> rgb; };	// top row first
	SkyImg g_skyImg[6];
	bool g_skyOn = false;
	GLuint g_skyCube = 0;
	const char *const g_skySides[6] = { "ft", "bk", "up", "dn", "rt", "lf" };

	bool ReadPcx(const std::vector<unsigned char> &f, SkyImg &im)
	{	// 8 bit, RLE, palette at the end
		if (f.size() < 128 + 769 || f[0] != 10 || f[2] != 1 || f[3] != 8 || f[f.size() - 769] != 12)
			return false;
		const int w = (f[8] | f[9] << 8) - (f[4] | f[5] << 8) + 1, h = (f[10] | f[11] << 8) - (f[6] | f[7] << 8) + 1;
		const int bpl = f[66] | f[67] << 8;
		if (w < 1 || h < 1 || w > 4096 || h > 4096 || bpl < w)
			return false;
		std::vector<unsigned char> idx((size_t)bpl * h);
		size_t pos = 128, o = 0;
		const size_t end = f.size() - 769;
		while (o < idx.size() && pos < end)
		{
			unsigned char c = f[pos++];
			int run = 1;
			if ((c & 0xC0) == 0xC0)
			{
				run = c & 0x3F;
				if (pos >= end)
					break;
				c = f[pos++];
			}
			while (run-- > 0 && o < idx.size())
				idx[o++] = c;
		}
		const unsigned char *pal = &f[f.size() - 768];
		im.w = w;
		im.h = h;
		im.rgb.resize((size_t)w * h * 3);
		for (int y = 0; y < h; y++)
			for (int x = 0; x < w; x++)
				memcpy(&im.rgb[((size_t)y * w + x) * 3], pal + idx[(size_t)y * bpl + x] * 3, 3);
		return true;
	}

	std::string g_gameName = "Quake";

	struct Mesh
	{
		std::string name;
		int w = 64, h = 64;
		bool liquid = false;
		std::vector<float> pos, uv, col;	// 3, 2, 3 floats per vertex (triangles)
		Texture *own = nullptr;				// made from the .bsp's own miptex when first drawn
		std::vector<unsigned char> pix;		// palette indices, w*h, kept until the texture exists
		bool tried = false;
		std::vector<int> seq;				// animated +0.. / +a.. set: mesh indices of every frame
		std::vector<float> wuv;				// warped coordinates for liquids
		std::vector<unsigned char> pal;		// 768 bytes: this texture's own palette (Half-Life, Hexen II, Quake 2); empty = the editor's
		float alpha = -1;					// >= 0: how opaque (Quake 2 translucent surfaces)
		bool warp = false;					// the liquid wobble
		bool additive = false;				// Half-Life rendermode 5: light that adds to what is behind it
	};
	struct Ent { std::string cls, name; glm::vec3 org; bool hasOrg = false; int leaf = 0; std::map<std::string, std::string> kv; };

	const int LMSIZE = 1024;
	struct LmPage
	{
		std::vector<unsigned char> rgb;		// LMSIZE^2 * 3
		int x = 0, y = 0, rowH = 0;
		unsigned id = 0;
		bool dirty = true;
		std::vector<float> pos, uv;			// triangles of the faces on this page
	};
	std::vector<LmPage> g_pages;
	std::vector<unsigned> g_deadTex;
	bool g_lit = true, g_haveLight = false, g_litFile = false;
	enum { DRAW_TEXTURED, DRAW_FLATWIRE, DRAW_WIRE };
	int g_drawAs = DRAW_WIRE;				// the 3D view while the BSP Debugger is open; textured without it

	// what the window keeps between runs
	struct Look
	{
		int opacity;						// of the flat walls, percent
		COLORREF edge, hidden;				// edges in view; those behind walls or out of the camera's view
	};
	Look g_look = { 50, RGB(115, 178, 255), RGB(47, 47, 47) };

	void EdgeColor(COLORREF c, float alpha) { glColor4f(GetRValue(c) / 255.0f, GetGValue(c) / 255.0f, GetBValue(c) / 255.0f, alpha); }

	const void *g_world = nullptr;
	float g_aWater = 0.3f, g_aLava = 0.3f, g_aSlime = 0.3f, g_aTele = 0.3f;	// worldspawn wateralpha etc.
	bool g_loaded = false, g_visible = true, g_showEnts = false, g_showModels = true;
	std::string g_path;
	std::vector<Mesh> g_meshes;
	std::vector<float> g_lines;				// 2 vertices (6 floats) per edge
	std::vector<Ent> g_ents;
	std::vector<Texture*> g_dead;			// freed on the next draw, when the GL context is current
	glm::vec3 g_mins, g_maxs;
	int g_numFaces = 0;
	int g_lmFaces = 0;
	double g_lmSum = 0, g_lmCount = 0;	// lightmap faces and their mean brightness (for the console line)

	// Visible from Camera: what each drawn face added to the lists above, and the part of them vis lets through
	struct FaceRef { int face, mesh, first, count, page, pageFirst, edge, edges, flat; glm::vec3 normal; float dist; bool liquid, seen; };
	BspVis g_vis;
	std::vector<FaceRef> g_faceRefs;
	std::vector<float> g_faceEdges;			// every face's outline, 2 vertices per edge
	size_t g_bspFaces = 0;
	bool g_fromCam = false, g_locked = false;
	bool g_visOn = false;					// this frame: on, and the camera (or the locked spot) is in the map
	glm::vec3 g_spot;
	int g_visLeaf = -1, g_seenLeafs = 0, g_seenFaces = 0;	// -1: work it out again
	std::vector<char> g_leafSeen;
	std::vector<std::vector<unsigned>> g_meshIdx, g_pageIdx;
	std::vector<float> g_visLines;

	// Flat + wireframe: every face in one list, coloured by its direction, and the part of it that faces the camera
	std::vector<float> g_flatPos, g_flatCol;	// 3 floats per vertex
	std::vector<unsigned> g_flatIdx, g_flatLiquidIdx;
	glm::vec3 g_flatEye;
	bool g_flatOld = true;					// make them again
	bool g_flatVis = false;

	glm::vec3 FlatColor(const std::string &tex, const glm::vec3 &n)
	{
		glm::vec3 c(0.62f, 0.70f, 0.82f);
		if (tex.compare(0, 5, "*lava") == 0)
			c = glm::vec3(1.0f, 0.45f, 0.15f);
		else if (tex.compare(0, 6, "*slime") == 0)
			c = glm::vec3(0.45f, 0.75f, 0.25f);
		else if (tex.compare(0, 5, "*tele") == 0)
			c = glm::vec3(0.65f, 0.4f, 0.95f);
		else if (!tex.empty() && tex[0] == '*')
			c = glm::vec3(0.25f, 0.55f, 1.0f);
		else if (tex.compare(0, 3, "sky") == 0)
			c = glm::vec3(0.35f, 0.5f, 0.75f);
		// floors brightest, the two wall directions apart from each other, ceilings darkest
		return c * (n.x * n.x * 0.76f + n.y * n.y * 0.48f + n.z * n.z * (n.z > 0 ? 1.0f : 0.36f));
	}

	void UpdateFlat()
	{
		const glm::vec3 eye = g_vCamera.GetOrigin();
		if (!g_flatOld && eye == g_flatEye && g_flatVis == g_visOn)
			return;
		g_flatOld = false;
		g_flatEye = eye;
		g_flatVis = g_visOn;
		g_flatIdx.clear();
		g_flatLiquidIdx.clear();
		for (const FaceRef &r : g_faceRefs)
		{
			if ((g_visOn && !r.seen) || glm::dot(r.normal, eye) <= r.dist)
				continue;	// seen from its back: left out, so the rooms are open from outside
			std::vector<unsigned> &idx = r.liquid ? g_flatLiquidIdx : g_flatIdx;
			for (int i = 0; i < r.count; i++)
				idx.push_back(r.flat + i);
		}
	}

	// the lists for the spot's leaf, made again when it changes
	void UpdateVis()
	{
		g_visOn = false;
		if (!g_fromCam || !g_vis.HasVis())
			return;
		if (!g_locked)
			g_spot = g_vCamera.GetOrigin();
		const int leaf = g_vis.LeafAt(&g_spot.x);
		if (!leaf)
			return;		// outside the map or in a wall: all of it shows
		g_visOn = true;
		if (leaf == g_visLeaf)
			return;
		g_visLeaf = leaf;
		g_seenLeafs = g_vis.LeafsFrom(leaf, g_leafSeen);
		std::vector<char> shown;
		g_vis.FacesFrom(g_leafSeen, g_bspFaces, shown);
		g_meshIdx.assign(g_meshes.size(), {});
		g_pageIdx.assign(g_pages.size(), {});
		g_visLines.clear();
		g_seenFaces = 0;
		g_flatOld = true;
		for (FaceRef &r : g_faceRefs)
		{
			r.seen = shown[r.face] != 0;
			if (!r.seen)
				continue;
			g_seenFaces++;
			for (int i = 0; i < r.count; i++)
			{
				g_meshIdx[r.mesh].push_back(r.first + i);
				if (r.page >= 0)
					g_pageIdx[r.page].push_back(r.pageFirst + i);
			}
			g_visLines.insert(g_visLines.end(), g_faceEdges.begin() + r.edge, g_faceEdges.begin() + r.edge + r.edges);
		}
	}

	bool EntSeen(const Ent &e) { return !g_visOn || !e.leaf || g_leafSeen[e.leaf]; }

	// all of a list, or the part vis lets through
	void DrawTris(size_t all, const std::vector<std::vector<unsigned>> &idx, size_t which)
	{
		if (!g_visOn)
			glDrawArrays(GL_TRIANGLES, 0, (GLsizei)all);
		else if (!idx[which].empty())
			glDrawElements(GL_TRIANGLES, (GLsizei)idx[which].size(), GL_UNSIGNED_INT, idx[which].data());
	}

	bool ReadAll(const std::string &path, std::vector<unsigned char> &out)
	{
		std::ifstream in(path, std::ios::binary);
		if (!in)
			return false;
		out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
		return true;
	}

	template<class T> std::vector<T> Get(const std::vector<unsigned char> &d, const Lump &l)
	{
		std::vector<T> v(l.len / sizeof(T));
		if (!v.empty())
			memcpy(&v[0], &d[l.ofs], v.size() * sizeof(T));
		return v;
	}

	void Free()
	{
		for (Mesh &m : g_meshes)
			if (m.own)
				g_dead.push_back(m.own);
		g_meshes.clear();
		for (LmPage &p : g_pages)
			if (p.id)
				g_deadTex.push_back(p.id);
		g_pages.clear();
		g_haveLight = g_litFile = false;
		if (g_skyCube)
			g_deadTex.push_back(g_skyCube);
		g_skyCube = 0;
		g_skyOn = false;
		for (SkyImg &im : g_skyImg)
			im = SkyImg();
		g_lines.clear();
		g_ents.clear();
		g_loaded = false;
		g_numFaces = 0;
		g_lmFaces = 0;
		g_lmSum = g_lmCount = 0;
		g_vis = BspVis();
		g_faceRefs.clear();
		g_faceEdges.clear();
		g_flatPos.clear();
		g_flatCol.clear();
		g_flatOld = true;
		g_bspFaces = 0;
		g_visLeaf = -1;
		g_visOn = g_locked = false;
		g_aWater = g_aLava = g_aSlime = g_aTele = 0.3f;
	}

	void ParseEntities(const char *text, size_t len)
	{
		const char *p = text, *end = text + len;
		auto str = [&](std::string &out) -> bool {
			while (p < end && *p != '"' && *p != '{' && *p != '}')
				p++;
			if (p >= end || *p != '"')
				return false;
			const char *s = ++p;
			while (p < end && *p != '"')
				p++;
			out.assign(s, p - s);
			if (p < end)
				p++;
			return true;
		};
		while (p < end)
		{
			while (p < end && *p != '{')
				p++;
			if (p >= end)
				break;
			p++;
			Ent e;
			for (;;)
			{
				std::string k, v;
				if (!str(k))
					break;
				if (!str(v))
					break;
				e.kv[k] = v;
				if (k == "classname")
					e.cls = v;
				else if (k == "targetname")
					e.name = v;
				else if (g_ents.empty() && (k == "wateralpha" || k == "lavaalpha" || k == "slimealpha" || k == "telealpha"))
				{
					const float a = (float)atof(v.c_str());
					if (a > 0 && a <= 1)
						*(k == "wateralpha" ? &g_aWater : k == "lavaalpha" ? &g_aLava : k == "slimealpha" ? &g_aSlime : &g_aTele) = a;
				}
				else if (k == "origin")
				{
					float x, y, z;
					if (sscanf(v.c_str(), "%f %f %f", &x, &y, &z) == 3)
					{
						e.org = glm::vec3(x, y, z);
						e.hasOrg = true;
					}
				}
			}
			while (p < end && *p != '}')
				p++;
			if (p < end)
				p++;
			g_ents.push_back(e);
		}
	}

	// ---- game files: a game's data folder with its .pak files, for palettes and Quake 2 textures ----
	struct Pak
	{
		std::string path;
		std::map<std::string, std::pair<unsigned, unsigned>> files;	// lowercase name -> offset, length
	};
	struct GameSrc
	{
		std::string dir;
		std::vector<Pak> paks;

		static std::string Slashes(std::string s)
		{
			for (char &c : s)
				if (c == '/')
					c = '\\';
			return s;
		}
		void Open(const std::string &d)
		{
			dir = d;
			while (dir.size() > 3 && (dir.back() == '\\' || dir.back() == '/'))
				dir.pop_back();
			for (int i = 0; i < 10; i++)
			{
				Pak pk;
				pk.path = dir + "\\pak" + std::to_string(i) + ".pak";
				std::ifstream in(pk.path, std::ios::binary);
				char head[12];
				if (!in || !in.read(head, 12) || memcmp(head, "PACK", 4))
					continue;
				int ofs, len;
				memcpy(&ofs, head + 4, 4);
				memcpy(&len, head + 8, 4);
				if (ofs < 12 || len < 0 || len > 64 * 262144)
					continue;
				std::vector<char> dirData(len);
				in.seekg(ofs);
				if (!in.read(dirData.data(), len))
					continue;
				for (int o = 0; o + 64 <= len; o += 64)
				{
					char nm[57] = {};
					memcpy(nm, &dirData[o], 56);
					unsigned pos, sz;
					memcpy(&pos, &dirData[o + 56], 4);
					memcpy(&sz, &dirData[o + 60], 4);
					std::string n = nm;
					for (char &c : n)
						c = (char)tolower((unsigned char)c);
					pk.files[n] = { pos, sz };
				}
				paks.push_back(std::move(pk));
			}
		}
		// loose files first, then the paks from the highest number down
		bool Get(const std::string &rel, std::vector<unsigned char> &out) const
		{
			if (ReadAll(dir + "\\" + Slashes(rel), out))
				return true;
			std::string n = rel;
			for (char &c : n)
				c = c == '\\' ? '/' : (char)tolower((unsigned char)c);
			for (size_t i = paks.size(); i-- > 0;)
			{
				auto it = paks[i].files.find(n);
				if (it == paks[i].files.end())
					continue;
				std::ifstream in(paks[i].path, std::ios::binary);
				out.resize(it->second.second);
				in.seekg(it->second.first);
				if (in.read((char *)out.data(), out.size()))
					return true;
			}
			return false;
		}
	};

	std::string RegString(const char *name)
	{
		char b[512] = "";
		long size = sizeof(b) - 1;
		return Sys_RegistryLoadInfo(name, b, &size) ? std::string(b) : std::string();
	}

	// a data folder of the game (data1, baseq2): remembered, else found next to the Quake folder, else asked once
	std::string FindGameDir(int game, const char *what, const char *regName, const char *sub, const char *marker)
	{
		auto valid = [&](const std::string &d) {
			return !d.empty() && (IO::FileExists(d + "\\pak0.pak") || IO::FileExists(d + "\\" + marker));
		};
		auto tryRoot = [&](const std::string &root) -> std::string {
			for (const std::string &d : { root, root + "\\" + sub, root + "\\rerelease\\" + sub })
				if (valid(d))
					return d;
			return std::string();
		};
		std::string d = RegString(regName);
		if (valid(d))
			return d;
		std::string q = g_cfgEditor.QuakePath;
		std::replace(q.begin(), q.end(), '/', '\\');
		while (q.size() > 3 && q.back() == '\\')
			q.pop_back();
		const size_t cut = q.find_last_of('\\');
		if (cut != std::string::npos)
		{
			const std::string parent = q.substr(0, cut);
			const char *names[2] = { game == G_HEXEN2 ? "Hexen 2" : "Quake 2", game == G_HEXEN2 ? "Hexen II" : "Quake II" };
			for (const char *n : names)
			{
				d = tryRoot(parent + "\\" + n);
				if (!d.empty())
					break;
			}
		}
		if (d.empty())
		{
			std::string picked;
			const std::string prompt = std::string("Select the ") + what + " folder (to find its palette / textures)";
			if (FilePick::Show(g_hwndMain, FilePick::FOLDER, picked, q.c_str(), NULL, prompt.c_str()))
				d = tryRoot(picked);
		}
		if (!d.empty())
			Sys_RegistrySaveInfo(regName, (void *)d.c_str(), (long)d.size() + 1);
		return d;
	}

	bool LoadPalette768(const std::vector<unsigned char> &raw, std::vector<unsigned char> &pal, bool pcx)
	{
		if (!pcx)
		{
			if (raw.size() < 768)
				return false;
			pal.assign(raw.begin(), raw.begin() + 768);
			return true;
		}
		if (raw.size() < 769 || raw[raw.size() - 769] != 0x0C)
			return false;
		pal.assign(raw.end() - 768, raw.end());
		return true;
	}

	bool Place(int w, int h, int &page, int &x, int &y)
	{
		for (size_t i = 0; i < g_pages.size(); i++)
		{
			LmPage &p = g_pages[i];
			if (p.x + w + 1 > LMSIZE)
			{
				p.y += p.rowH + 1;
				p.x = 0;
				p.rowH = 0;
			}
			if (p.y + h + 1 > LMSIZE)
				continue;
			page = (int)i; x = p.x; y = p.y;
			p.x += w + 1;
			p.rowH = std::max(p.rowH, h);
			return true;
		}
		g_pages.emplace_back();
		g_pages.back().rgb.assign((size_t)LMSIZE * LMSIZE * 3, 0);
		return Place(w, h, page, x, y);
	}

	bool Load(const std::string &path, std::string &why)
	{
		std::vector<unsigned char> d;
		if (!ReadAll(path, d) || d.size() < 4 + 15 * 8)
		{
			why = "couldn't read the file";
			return false;
		}
		int version;
		memcpy(&version, &d[0], 4);
		const bool wide = version == 0x32505342 || version == 0x42535032;	// "BSP2" / "2PSB"
		const bool q2 = version == 0x50534249;								// "IBSP": Quake 2 (version 38) or Quake 3 (46)
		int nLumps = 15, lumpBase = 4;
		if (q2)
		{
			int v2 = 0;
			memcpy(&v2, &d[4], 4);
			if (v2 != 38)
			{
				why = "this IBSP is version " + std::to_string(v2) + ": only Quake 2 (38) is supported";
				return false;
			}
			nLumps = 19;
			lumpBase = 8;
		}
		else if (version != 29 && version != 30 && !wide)
		{
			why = "not a Quake, Hexen II, Half-Life or Quake 2 .bsp";
			return false;
		}
		if (d.size() < (size_t)lumpBase + nLumps * 8)
		{
			why = "the bsp is damaged";
			return false;
		}
		Lump L[19];
		memcpy(L, &d[lumpBase], nLumps * sizeof(Lump));
		for (int i = 0; i < nLumps; i++)
			if (L[i].ofs < 0 || L[i].len < 0 || (size_t)L[i].ofs + L[i].len > d.size())
			{
				why = "the bsp is damaged";
				return false;
			}
		// the lumps by what they hold (Quake 2 orders them differently)
		const Lump &lEnt = L[0], &lPlanes = L[1], &lVerts = q2 ? L[2] : L[3], &lTexinfo = q2 ? L[5] : L[6], &lFaces = q2 ? L[6] : L[7];
		const Lump &lLight = q2 ? L[7] : L[8], &lEdges = q2 ? L[11] : L[12], &lSurf = q2 ? L[12] : L[13], &lModels = q2 ? L[13] : L[14];

		// which game: Hexen II shares Quake's version 29 but its submodels are 80 bytes, not 64
		g_game = q2 ? G_QUAKE2 : version == 30 ? G_HALFLIFE : G_QUAKE;
		if (!q2 && version == 29)
		{
			const int numFaces = lFaces.len / 20;
			auto modelsFit = [&](int stride) {
				if (lModels.len < stride || lModels.len % stride)
					return false;
				for (int o = 0; o < lModels.len; o += stride)
				{
					int first, count, leafs;
					memcpy(&leafs, &d[lModels.ofs + o + stride - 12], 4);
					memcpy(&first, &d[lModels.ofs + o + stride - 8], 4);
					memcpy(&count, &d[lModels.ofs + o + stride - 4], 4);
					if (first < 0 || count < 0 || first + count > numFaces || leafs < 0 || leafs > 100000)
						return false;
				}
				return true;
			};
			if (!modelsFit(64) && modelsFit(80))
				g_game = G_HEXEN2;
		}
		g_gameName = g_game == G_HEXEN2 ? "Hexen II" : g_game == G_HALFLIFE ? "Half-Life" : g_game == G_QUAKE2 ? "Quake 2" : "Quake";

		auto planes = Get<bplane>(d, lPlanes);
		auto verts = Get<glm::vec3>(d, lVerts);
		std::vector<btexinfo> texinfo;
		if (!q2)
			texinfo = Get<btexinfo>(d, lTexinfo);
		std::vector<bface32> faces;
		struct bedge { unsigned int v[2]; };
		std::vector<bedge> edges;
		if (wide)
		{
			faces = Get<bface32>(d, lFaces);
			edges = Get<bedge>(d, lEdges);
		}
		else
		{
			for (const bface16 &o : Get<bface16>(d, lFaces))
			{
				bface32 f = { o.plane, o.side, o.firstedge, (int)(unsigned short)o.numedges, o.texinfo, { 0, 0, 0, 0 }, o.lightofs };
				memcpy(f.styles, o.styles, 4);
				faces.push_back(f);
			}
			struct bedge16 { unsigned short v[2]; };
			for (const bedge16 &o : Get<bedge16>(d, lEdges))
				edges.push_back({ { o.v[0], o.v[1] } });
		}
		auto surfedges = Get<int>(d, lSurf);

		Free();

		// the palette the game's textures use (Quake keeps the editor's own)
		GameSrc src;
		std::vector<unsigned char> gamePal;
		if (g_game == G_HEXEN2)
		{
			const std::string dir = FindGameDir(G_HEXEN2, "Hexen 2 data (data1)", "BspViewHexen2", "data1", "gfx\\palette.lmp");
			std::vector<unsigned char> raw;
			if (!dir.empty())
				src.Open(dir);
			if (!dir.empty() && src.Get("gfx/palette.lmp", raw) && LoadPalette768(raw, gamePal, false))
				Log::Print("BSP reference: Hexen II palette loaded\n");
			else
				Log::Warning("BSP reference: no Hexen II palette found: using Quake's colours\n");
		}
		else if (g_game == G_QUAKE2)
		{
			const std::string dir = FindGameDir(G_QUAKE2, "Quake 2 data (baseq2)", "BspViewQuake2", "baseq2", "pics\\colormap.pcx");
			std::vector<unsigned char> raw;
			if (!dir.empty())
				src.Open(dir);
			if (!dir.empty() && src.Get("pics/colormap.pcx", raw) && LoadPalette768(raw, gamePal, true))
				Log::Print("BSP reference: Quake 2 palette loaded\n");
			else
				Log::Warning("BSP reference: no Quake 2 colormap.pcx found: textures will be missing\n");
		}

		// Quake 2: the skybox named by worldspawn "sky"
		g_skyOn = false;
		if (g_game == G_QUAKE2 && lEnt.len > 0)
		{
			const std::string ents((const char *)&d[lEnt.ofs], (size_t)lEnt.len);
			const size_t endw = ents.find('}');
			const size_t k = ents.find("\"sky\"");
			std::string skyName;
			if (k != std::string::npos && k < endw)
			{
				const size_t a = ents.find('"', k + 5), b = a == std::string::npos ? a : ents.find('"', a + 1);
				if (b != std::string::npos)
					skyName = ents.substr(a + 1, b - a - 1);
			}
			if (!skyName.empty())
			{
				int found = 0;
				for (int i = 0; i < 6; i++)
				{
					std::vector<unsigned char> file;
					const std::string base = "env/" + skyName + g_skySides[i];
					int w, h, n;
					if (src.Get(base + ".tga", file) || src.Get(base + ".png", file))
					{
						unsigned char *px = stbi_load_from_memory(file.data(), (int)file.size(), &w, &h, &n, 3);
						if (px)
						{
							g_skyImg[i].w = w;
							g_skyImg[i].h = h;
							g_skyImg[i].rgb.assign(px, px + (size_t)w * h * 3);
							stbi_image_free(px);
							found++;
							continue;
						}
					}
					if (src.Get(base + ".pcx", file) && ReadPcx(file, g_skyImg[i]))
						found++;
				}
				g_skyOn = found > 0;
				if (g_skyOn)
					Log::Print(("BSP reference: skybox \"" + skyName + "\" (" + std::to_string(found) + " of 6 sides)\n").c_str());
				else
				{
					Log::Warning(("BSP reference: skybox env/" + skyName + "* not found, sky drawn as a plain colour\n").c_str());
					// what the game folder holds, to see where the sky really lives
					std::string info = "  folder " + src.dir + ": ";
					WIN32_FIND_DATAA fd;
					HANDLE h = FindFirstFileA((src.dir + "\\pak*").c_str(), &fd);
					if (h != INVALID_HANDLE_VALUE)
					{
						do { info += std::string(fd.cFileName) + " "; } while (FindNextFileA(h, &fd));
						FindClose(h);
					}
					info += "| .pak files read: " + std::to_string(src.paks.size());
					int shown = 0;
					for (const Pak &pk : src.paks)
						for (const auto &kv : pk.files)
							if (shown < 12 && (kv.first.find("env/") == 0 || kv.first.find("unit1") != std::string::npos) && kv.first.find("textures/") != 0)
							{
								info += (shown ? ", " : " | e.g. ") + kv.first;
								shown++;
							}
					Log::Print((info + "\n").c_str());
				}
			}
		}

		// textures: the .bsp's own miptex (qbsp leaves external ones empty, those are looked up by name)
		std::vector<int> meshOf;
		if (!q2 && L[2].len >= 4)
		{
			int num;
			memcpy(&num, &d[L[2].ofs], 4);
			if (num < 0 || 4 + (long long)num * 4 > L[2].len)
				num = 0;
			for (int i = 0; i < num; i++)
			{
				Mesh m;
				int ofs;
				memcpy(&ofs, &d[L[2].ofs + 4 + i * 4], 4);
				if (ofs > 0 && (long long)ofs + (long long)sizeof(bmip) <= L[2].len)
				{
					bmip mip;
					memcpy(&mip, &d[L[2].ofs + ofs], sizeof(mip));
					char nm[17] = "";
					memcpy(nm, mip.name, 16);
					m.name = nm;
					if (mip.w >= 1 && mip.h >= 1 && mip.w <= 4096 && mip.h <= 4096)
					{
						m.w = mip.w;
						m.h = mip.h;
						const long long px = (long long)ofs + mip.ofs[0];
						if (mip.ofs[0] && px + (long long)mip.w * mip.h <= L[2].len)
							m.pix.assign(&d[L[2].ofs + px], &d[L[2].ofs + px] + (size_t)mip.w * mip.h);
						if (g_game == G_HALFLIFE && !m.pix.empty())
						{	// Half-Life keeps a palette of its own after the last mip
							const long long pw = mip.w, ph = mip.h;
							const long long after = px + pw * ph + (pw / 2) * (ph / 2) + (pw / 4) * (ph / 4) + (pw / 8) * (ph / 8) + 2;
							if (after + 768 <= L[2].len)
								m.pal.assign(&d[L[2].ofs + after], &d[L[2].ofs + after] + 768);
						}
						else if (!m.pix.empty() && !gamePal.empty())
							m.pal = gamePal;
					}
				}
				for (char &c : m.name)
					c = (char)tolower((unsigned char)c);
				m.liquid = !m.name.empty() && (m.name[0] == '*' || (g_game == G_HALFLIFE && m.name[0] == '!'));
				m.warp = m.liquid;
				if (g_game == G_HALFLIFE && m.liquid)
					m.alpha = 0.5f;
				g_meshes.push_back(std::move(m));
			}
		}

		if (q2)
		{	// a mesh per texture name and set of surface flags; the .wal comes from the game's folder
			std::map<std::string, int> byKey;
			int missing = 0;
			for (int o = 0; o + 76 <= lTexinfo.len; o += 76)
			{
				const unsigned char *p = &d[lTexinfo.ofs + o];
				btexinfo ti;
				memcpy(ti.vecs, p, 32);
				memcpy(&ti.flags, p + 32, 4);
				char nm[33] = {};
				memcpy(nm, p + 40, 32);
				std::string name = nm;
				for (char &c : name)
					c = (char)tolower((unsigned char)c);
				const std::string key = name + "|" + std::to_string(ti.flags);
				auto it = byKey.find(key);
				if (it == byKey.end())
				{
					Mesh m;
					m.name = (ti.flags & 4) ? "sky" : name;	// sky faces: plain sky colour, no texture
					m.warp = (ti.flags & 8) != 0;
					m.liquid = (ti.flags & (8 | 0x10 | 0x20)) != 0;
					m.alpha = (ti.flags & 0x20) ? 0.66f : (ti.flags & 0x10) ? 0.33f : (m.warp ? 1.0f : -1.0f);
					std::vector<unsigned char> wal;
					if (!(ti.flags & 4) && !gamePal.empty() && src.Get("textures/" + name + ".wal", wal) && wal.size() >= 100)
					{
						unsigned w, h, o0;
						memcpy(&w, &wal[32], 4);
						memcpy(&h, &wal[36], 4);
						memcpy(&o0, &wal[40], 4);
						if (w >= 1 && h >= 1 && w <= 4096 && h <= 4096 && (size_t)o0 + (size_t)w * h <= wal.size())
						{
							m.w = w;
							m.h = h;
							m.pix.assign(wal.begin() + o0, wal.begin() + o0 + (size_t)w * h);
							m.pal = gamePal;
						}
					}
					if (m.pix.empty() && !(ti.flags & 4))
						missing++;
					it = byKey.emplace(key, (int)g_meshes.size()).first;
					g_meshes.push_back(std::move(m));
				}
				ti.miptex = it->second;
				texinfo.push_back(ti);
			}
			if (missing)
				Log::Print((std::to_string(missing) + " Quake 2 textures were not found in the game folder\n").c_str());
		}

		for (size_t i = 0; i < g_meshes.size(); i++)
		{
			const std::string &n = g_meshes[i].name;
			if (n.size() < 3 || n[0] != '+')
				continue;
			const char c = n[1];
			const bool dig = c >= '0' && c <= '9', alt = c >= 'a' && c <= 'j';
			if (!dig && !alt)
				continue;
			for (int k = 0; k < 10; k++)
			{
				const std::string want = std::string("+") + (char)((dig ? '0' : 'a') + k) + n.substr(2);
				for (size_t j = 0; j < g_meshes.size(); j++)
					if (g_meshes[j].name == want)
					{
						g_meshes[i].seq.push_back((int)j);
						break;
					}
			}
		}
		g_mins = glm::vec3(1e9f);
		g_maxs = glm::vec3(-1e9f);
		std::vector<unsigned char> lit;
		const unsigned char *lighting = lLight.len ? &d[lLight.ofs] : nullptr;
		const int lightLen = lLight.len;
		const bool lightRgb = g_game == G_HALFLIFE || g_game == G_QUAKE2;	// 3 bytes a luxel in the lump itself
		const unsigned char *litRgb = nullptr;
		size_t litLen = 0;
		{
			std::string lp = path;
			const size_t dot = lp.find_last_of('.');
			if (dot != std::string::npos)
				lp = lp.substr(0, dot);
			if (!lightRgb && ReadAll(lp + ".lit", lit) && lit.size() >= 8 && !memcmp(&lit[0], "QLIT", 4))
			{
				litRgb = &lit[8];
				litLen = lit.size() - 8;
			}
		}
		g_litFile = litRgb != nullptr;
		g_haveLight = lighting != nullptr || litRgb != nullptr;
		std::vector<bool> edgeUsed(edges.size(), false);
		const glm::vec3 sun = glm::normalize(glm::vec3(0.35f, 0.25f, 0.9f));

		if (lEnt.len > 0)
			ParseEntities((const char *)&d[lEnt.ofs], (size_t)lEnt.len);

		// brush entities act on their submodel's faces: triggers are left out, Half-Life's render modes make glass and beams
		const int modelStride = q2 ? 48 : g_game == G_HEXEN2 ? 80 : 64;
		std::vector<float> faceAlpha(faces.size(), -1.0f);
		std::vector<char> faceHide(faces.size(), 0), faceAdd(faces.size(), 0);
		for (const Ent &e : g_ents)
		{
			auto mi = e.kv.find("model");
			if (mi == e.kv.end() || mi->second.size() < 2 || mi->second[0] != '*')
				continue;
			const int idx = atoi(mi->second.c_str() + 1);
			if (idx < 1 || (idx + 1) * modelStride > lModels.len)
				continue;
			int first, count;
			memcpy(&first, &d[lModels.ofs + idx * modelStride + modelStride - 8], 4);
			memcpy(&count, &d[lModels.ofs + idx * modelStride + modelStride - 4], 4);
			if (q2)
			{
				memcpy(&first, &d[lModels.ofs + idx * modelStride + 40], 4);
				memcpy(&count, &d[lModels.ofs + idx * modelStride + 44], 4);
			}
			if (first < 0 || count < 0 || (size_t)first + count > faces.size())
				continue;
			const bool trig = e.cls.compare(0, 8, "trigger_") == 0;
			float alpha = -1;
			bool add = false;
			if (g_game == G_HALFLIFE)
			{
				auto rm = e.kv.find("rendermode");
				auto ra = e.kv.find("renderamt");
				const int mode = rm == e.kv.end() ? 0 : atoi(rm->second.c_str());
				if (mode == 1 || mode == 2 || mode == 5)
				{
					alpha = std::min(1.0f, std::max(0.0f, (ra == e.kv.end() ? 255 : atoi(ra->second.c_str())) / 255.0f));
					add = mode == 5;
				}
			}
			for (int i = first; i < first + count; i++)
			{
				if (trig)
					faceHide[i] = 1;
				else if (alpha >= 0)
				{
					faceAlpha[i] = alpha;
					faceAdd[i] = add;
				}
			}
		}
		std::map<std::tuple<int, int, int>, int> variants;

		// Quake 2 Remaster / ericw-tools: "decoupled" lightmaps, their own size and mapping per face, in a BSPX lump
		const unsigned char *dlm = nullptr;
		if (q2)
		{
			size_t end = 0;
			for (int i = 0; i < nLumps; i++)
				end = std::max(end, (size_t)L[i].ofs + L[i].len);
			end = (end + 3) & ~(size_t)3;
			if (end + 8 <= d.size() && !memcmp(&d[end], "BSPX", 4))
			{
				int num;
				memcpy(&num, &d[end + 4], 4);
				for (int i = 0; i < num && end + 8 + (size_t)(i + 1) * 32 <= d.size(); i++)
				{
					const unsigned char *e = &d[end + 8 + (size_t)i * 32];
					int ofs, len;
					memcpy(&ofs, e + 24, 4);
					memcpy(&len, e + 28, 4);
					if (!strncmp((const char *)e, "DECOUPLED_LM", 24) && ofs >= 0 && len >= 0 && (size_t)ofs + len <= d.size() && (size_t)len >= faces.size() * 40)
						dlm = &d[ofs];
				}
			}
		}

		g_bspFaces = faces.size();
		for (const bface32 &bf : faces)
		{
			if (bf.numedges < 3 || bf.plane < 0 || bf.plane >= (int)planes.size() || bf.texinfo < 0 || bf.texinfo >= (int)texinfo.size())
				continue;
			const btexinfo &ti = texinfo[bf.texinfo];
			if (ti.miptex < 0 || ti.miptex >= (int)g_meshes.size())
				continue;
			const size_t faceNo = &bf - &faces[0];
			if (faceHide[faceNo])
				continue;
			int mi = ti.miptex;
			if (faceAlpha[faceNo] >= 0)
			{	// a copy of the texture's mesh drawn see-through
				const auto key = std::make_tuple(mi, (int)(faceAlpha[faceNo] * 255), (int)faceAdd[faceNo]);
				auto vit = variants.find(key);
				if (vit == variants.end())
				{
					Mesh v;
					const Mesh &src0 = g_meshes[mi];
					v.name = src0.name;
					v.w = src0.w;
					v.h = src0.h;
					v.pix = src0.pix;
					v.pal = src0.pal;
					v.alpha = faceAlpha[faceNo];
					v.additive = faceAdd[faceNo] != 0;
					v.liquid = true;
					vit = variants.emplace(key, (int)g_meshes.size()).first;
					g_meshes.push_back(std::move(v));
				}
				mi = vit->second;
			}
			Mesh &m = g_meshes[mi];
			if (m.name == "trigger" || m.name == "clip" || m.name == "origin" || m.name == "skip" || m.name == "hint" || m.name.compare(0, 7, "trigger") == 0)
				continue;
			if (g_game == G_QUAKE2 && (ti.flags & (0x80 | (g_skyOn ? 4 : 0))))
				continue;	// nodraw faces, and sky when the skybox shows there
			std::vector<glm::vec3> pts;
			for (int i = 0; i < bf.numedges; i++)
			{
				if (bf.firstedge < 0 || (size_t)(bf.firstedge + i) >= surfedges.size())
					break;
				const int se = surfedges[bf.firstedge + i];
				const size_t ei = (size_t)(se >= 0 ? se : -se);
				if (ei >= edges.size())
					break;
				const unsigned int v = se >= 0 ? edges[ei].v[0] : edges[ei].v[1];
				if (v >= verts.size())
					break;
				pts.push_back(verts[v]);
				if (!edgeUsed[ei])
				{
					edgeUsed[ei] = true;
					if (edges[ei].v[0] < verts.size() && edges[ei].v[1] < verts.size())
						for (int k = 0; k < 2; k++)
							for (int c = 0; c < 3; c++)
								g_lines.push_back(verts[edges[ei].v[k]][c]);
				}
			}
			if (pts.size() < 3)
				continue;
			glm::vec3 nrm(planes[bf.plane].n[0], planes[bf.plane].n[1], planes[bf.plane].n[2]);
			if (bf.side)
				nrm = -nrm;
			const float shade = 0.55f + 0.45f * std::max(0.0f, glm::dot(nrm, sun));
			g_numFaces++;

			// its lightmap: one luxel per 16 units of texture space, style 0 only
			int lmPage = -1, lmx = 0, lmy = 0, lmw = 0, lmh = 0;
			float mins16s = 0, mins16t = 0;
			std::vector<float> fs(pts.size()), ft(pts.size()), ls(pts.size()), lt(pts.size());	// ls, lt: luxel coordinates
			{
				float mnS = 1e9f, mxS = -1e9f, mnT = 1e9f, mxT = -1e9f;
				for (size_t i = 0; i < pts.size(); i++)
				{
					const glm::vec3 &p = pts[i];
					fs[i] = p.x * ti.vecs[0][0] + p.y * ti.vecs[0][1] + p.z * ti.vecs[0][2] + ti.vecs[0][3];
					ft[i] = p.x * ti.vecs[1][0] + p.y * ti.vecs[1][1] + p.z * ti.vecs[1][2] + ti.vecs[1][3];
					mnS = std::min(mnS, fs[i]); mxS = std::max(mxS, fs[i]);
					mnT = std::min(mnT, ft[i]); mxT = std::max(mxT, ft[i]);
				}
				const int bs = (int)floorf(mnS / 16), be = (int)ceilf(mxS / 16), ts = (int)floorf(mnT / 16), te = (int)ceilf(mxT / 16);
				lmw = be - bs + 1;
				lmh = te - ts + 1;
				mins16s = bs * 16.0f;
				mins16t = ts * 16.0f;
				int lofs = bf.lightofs;
				for (size_t i = 0; i < pts.size(); i++)
				{
					ls[i] = (fs[i] - mins16s) / 16.0f;
					lt[i] = (ft[i] - mins16t) / 16.0f;
				}
				if (dlm)
				{
					const unsigned char *e = dlm + (size_t)(&bf - &faces[0]) * 40;
					unsigned short w, h;
					int off;
					float v[8];
					memcpy(&w, e, 2);
					memcpy(&h, e + 2, 2);
					memcpy(&off, e + 4, 4);
					memcpy(v, e + 8, 32);
					if (w >= 1 && h >= 1 && w <= 512 && h <= 512)
					{
						lmw = w;
						lmh = h;
						lofs = off;
						for (size_t i = 0; i < pts.size(); i++)
						{
							const glm::vec3 &p = pts[i];
							ls[i] = p.x * v[0] + p.y * v[1] + p.z * v[2] + v[3];
							lt[i] = p.x * v[4] + p.y * v[5] + p.z * v[6] + v[7];
						}
					}
					else
						lofs = -1;
				}
				const bool ok = lofs >= 0 && bf.styles[0] == 0 && lmw >= 1 && lmh >= 1 && lmw <= 130 && lmh <= 130 && m.name[0] != '{' && !m.warp && m.alpha < 0 && m.name[0] != '*' && m.name.compare(0, 3, "sky") != 0;
				const size_t n = (size_t)lmw * lmh;
				const bool inLit = litRgb && (size_t)lofs * 3 + n * 3 <= litLen;
				const bool inMono = !litRgb && !lightRgb && lighting && (size_t)lofs + n <= (size_t)lightLen;
				const bool inRgb = lightRgb && lighting && (size_t)lofs + n * 3 <= (size_t)lightLen;
				if (ok && (inLit || inMono || inRgb))
				{
					int pg, px, py;
					Place(lmw, lmh, pg, px, py);
					LmPage &page = g_pages[pg];
					for (int y = 0; y < lmh; y++)
						for (int x = 0; x < lmw; x++)
						{
							unsigned char *dst = &page.rgb[((size_t)(py + y) * LMSIZE + px + x) * 3];
							const size_t i = (size_t)y * lmw + x;
							if (inRgb)
								memcpy(dst, lighting + (size_t)lofs + i * 3, 3);
							else if (inLit)
								memcpy(dst, litRgb + (size_t)lofs * 3 + i * 3, 3);
							else
								dst[0] = dst[1] = dst[2] = lighting[lofs + i];
						}
					lmPage = pg; lmx = px; lmy = py;
					g_lmFaces++;
					for (int y = 0; y < lmh; y++)
						for (int x = 0; x < lmw; x++)
						{
							const unsigned char *c = &page.rgb[((size_t)(py + y) * LMSIZE + px + x) * 3];
							g_lmSum += (c[0] + c[1] + c[2]) / 3.0;
							g_lmCount++;
						}
				}
			}
			g_faceRefs.push_back({ (int)(&bf - &faces[0]), mi, (int)(m.pos.size() / 3), (int)(pts.size() - 2) * 3,
				lmPage, lmPage >= 0 ? (int)(g_pages[lmPage].pos.size() / 3) : 0, (int)g_faceEdges.size(), (int)pts.size() * 6,
				(int)(g_flatPos.size() / 3), nrm, glm::dot(nrm, pts[0]), m.liquid, true });
			const glm::vec3 flat = FlatColor(m.name, nrm);
			for (size_t i = 0; i < pts.size(); i++)
				for (const glm::vec3 *p : { &pts[i], &pts[(i + 1) % pts.size()] })
					g_faceEdges.insert(g_faceEdges.end(), { p->x, p->y, p->z });
			for (size_t i = 1; i + 1 < pts.size(); i++)
			{
				const glm::vec3 *tri[3] = { &pts[0], &pts[i], &pts[i + 1] };
				for (const glm::vec3 *p : tri)
				{
					m.pos.insert(m.pos.end(), { p->x, p->y, p->z });
					g_flatPos.insert(g_flatPos.end(), { p->x, p->y, p->z });
					g_flatCol.insert(g_flatCol.end(), { flat.r, flat.g, flat.b });
					const size_t vi = (size_t)(p - &pts[0]);
					const float s = fs[vi], t = ft[vi];
					m.uv.insert(m.uv.end(), { s / m.w, t / m.h });
					if (lmPage >= 0)
					{
						LmPage &pg = g_pages[lmPage];
						pg.pos.insert(pg.pos.end(), { p->x, p->y, p->z });
						pg.uv.insert(pg.uv.end(), { (lmx + ls[vi] + 0.5f) / LMSIZE, (lmy + lt[vi] + 0.5f) / LMSIZE });
					}
					m.col.insert(m.col.end(), { shade, shade, shade });
					g_mins = glm::min(g_mins, *p);
					g_maxs = glm::max(g_maxs, *p);
				}
			}
		}

		if (g_game == G_QUAKE2)
			g_vis = BspVis();	// its nodes and leafs are laid out differently: no visibility there
		else
			g_vis.Load(d, g_game == G_HEXEN2);
		for (Ent &e : g_ents)
			if (e.hasOrg)
				e.leaf = g_vis.LeafAt(&e.org.x);

		g_path = path;
		g_world = g_map.world;
		g_loaded = true;
		g_visible = true;
		return true;
	}

	Texture *MakeTexture(Mesh &m)
	{
		if (!m.own && !m.tried)
		{
			m.tried = true;
			if (!m.pix.empty())
			{
				std::vector<unsigned int> buf(m.pix.size());
				vec3 color(0);
				const bool own = m.pal.size() >= 768;
				for (size_t i = 0; i < m.pix.size(); i++)
				{
					if (own)
					{
						const unsigned char *c = &m.pal[m.pix[i] * 3];
						buf[i] = 0xFF000000u | (c[2] << 16) | (c[1] << 8) | c[0];
						color += vec3(c[0], c[1], c[2]) / 255.0f;
					}
					else
					{
						buf[i] = g_palette.ColorAsInt(m.pix[i]);
						color += g_palette.ColorAsVec3(m.pix[i]);
					}
				}
				color /= (float)m.pix.size();
				if (!m.name.empty() && m.name[0] == '{')
					for (size_t i = 0; i < m.pix.size(); i++)
						if (m.pix[i] == 255)
							buf[i] &= 0x00ffffff;	// see-through
				m.own = new Texture(m.w, m.h, m.name, color, (char *)buf.data());
				m.pix.clear();
				m.pix.shrink_to_fit();
			}
		}
		if (!m.own && g_game == G_QUAKE2 && m.name == "sky")
		{	// Quake 2 sky has no texture here: a plain sky colour
			unsigned int px[4];
			for (unsigned int &c : px)
				c = 0xFF000000u | (0xC0u << 16) | (0x80u << 8) | 0x59u;
			m.own = new Texture(2, 2, m.name, vec3(0.35f, 0.5f, 0.75f), (char *)px);
		}
		return m.own ? m.own : Textures::ForName(m.name);
	}

	void Wire(const glm::vec3 &o, float r)
	{
		const float x0 = o.x - r, x1 = o.x + r, y0 = o.y - r, y1 = o.y + r, z0 = o.z - r, z1 = o.z + r;
		glBegin(GL_LINES);
		glVertex3f(x0, y0, z0); glVertex3f(x1, y0, z0); glVertex3f(x0, y1, z0); glVertex3f(x1, y1, z0);
		glVertex3f(x0, y0, z1); glVertex3f(x1, y0, z1); glVertex3f(x0, y1, z1); glVertex3f(x1, y1, z1);
		glVertex3f(x0, y0, z0); glVertex3f(x0, y1, z0); glVertex3f(x1, y0, z0); glVertex3f(x1, y1, z0);
		glVertex3f(x0, y0, z1); glVertex3f(x0, y1, z1); glVertex3f(x1, y0, z1); glVertex3f(x1, y1, z1);
		glVertex3f(x0, y0, z0); glVertex3f(x0, y0, z1); glVertex3f(x1, y0, z0); glVertex3f(x1, y0, z1);
		glVertex3f(x0, y1, z0); glVertex3f(x0, y1, z1); glVertex3f(x1, y1, z0); glVertex3f(x1, y1, z1);
		glEnd();
	}

	glm::vec3 EntColor(const std::string &c)
	{
		if (c.compare(0, 5, "light") == 0)
			return glm::vec3(1.0f, 0.9f, 0.3f);
		if (c.compare(0, 4, "info") == 0)
			return glm::vec3(0.3f, 1.0f, 0.4f);
		if (c.compare(0, 8, "monster_") == 0)
			return glm::vec3(1.0f, 0.4f, 0.35f);
		if (c.compare(0, 5, "item_") == 0 || c.compare(0, 7, "weapon_") == 0)
			return glm::vec3(0.4f, 0.7f, 1.0f);
		return glm::vec3(0.75f, 0.75f, 0.8f);
	}

	// the point entities' models, as the editor draws its own (same rules, same animation and spin)
	void DrawModels()
	{
		if (g_game != G_QUAKE || !g_showModels || g_bBoxEntities || g_ents.empty() || !g_project.basePath.size())
			return;
		int worldtype = 0;
		{
			auto it = g_ents[0].kv.find("worldtype");
			if (it != g_ents[0].kv.end())
				worldtype = atoi(it->second.c_str());
		}
		glEnable(GL_TEXTURE_2D);
		glColor3f(1, 1, 1);
		struct KeyScope {
			KeyScope(const Ent *e) { ModelSpecs::keyLookup = [e](const std::string &k) { auto it = e->kv.find(k); return it == e->kv.end() ? std::string() : it->second; }; }
			~KeyScope() { ModelSpecs::keyLookup = nullptr; }
		};
		for (size_t n = 1; n < g_ents.size(); n++)
		{
			const Ent &e = g_ents[n];
			if (!e.hasOrg || e.cls.empty() || !EntSeen(e))
				continue;
			KeyScope ks(&e);
			auto kvi = [&](const char *k) { auto it = e.kv.find(k); return it == e.kv.end() ? 0.0f : (float)atof(it->second.c_str()); };
			const int flags = (int)kvi("spawnflags");
			float angle = kvi("angle");
			if (e.cls.compare(0, 5, "item_") == 0 && e.cls != "item_sigil")
				angle = 0;
			if (g_bAnimModels && Models::Spins(g_project.basePath, e.cls, flags, worldtype))
			{
				angle = fmodf(AnimTick() * 0.1f, 360.0f);
				g_bAnimModelsDrawn = true;
				g_bSpinDrawn = true;
			}
			if (angle < 0)
				angle = 0;
			const bool isPlayer = e.cls == "info_player_start" || e.cls == "info_player_start2" || e.cls == "info_player_deathmatch" ||
				e.cls == "info_player_coop" || e.cls == "info_teleport_destination";
			bool done = false;
			if (g_bAnimModels && !(isPlayer && (g_cfgUI.PlayerAnim.empty() || g_cfgUI.PlayerAnim == "none")))
			{
				const Models::animModel_t *am = Models::LoadAnim(g_project.basePath, e.cls, worldtype);
				if (am && !am->anims.empty() && !am->frames.empty())
				{
					static const char *idle[] = { "stand", "idle", "hover", "swim", "fly" };
					int pi = -1;
					for (const char *want : idle)
						for (int k = 0; k < (int)am->anims.size() && pi < 0; k++)
							if (!am->anims[k].name.compare(0, strlen(want), want))
								pi = k;
					if (pi < 0)
						pi = 0;
					if (isPlayer)
						for (int k = 0; k < (int)am->anims.size(); k++)
							if (am->anims[k].name == g_cfgUI.PlayerAnim)
								pi = k;
					const Models::anim_t &a = am->anims[pi];
					if (a.count > 0)
					{
						const float t = AnimTick() / 100.0f + (float)(n % 13);
						const int step = (int)t % a.count;
						Models::DrawAnim(*am, a.first + step, a.first + (step + 1) % a.count, t - floorf(t), EntColor(e.cls), true, e.org, angle);
						g_bAnimModelsDrawn = true;
						done = true;
					}
				}
			}
			if (!done)
				Models::Draw(g_project.basePath, e.cls, flags, worldtype, e.org, angle, EntColor(e.cls), true);
			glBindTexture(GL_TEXTURE_2D, 0);
			glEnable(GL_TEXTURE_2D);
		}
		glBindTexture(GL_TEXTURE_2D, 0);
		glDisable(GL_TEXTURE_2D);
	}

	// ---- commands ----
	HWND g_dlg = NULL;		// the BSP Debugger

	// asDebug: the .bsp takes the place of the open map. otherwise it is a reference behind the map
	void Open(bool asDebug)
	{
		char file[MAX_PATH] = {};
		std::string dir = g_buildMapsDir.empty() ? g_project.mapPath : g_buildMapsDir;
		std::replace(dir.begin(), dir.end(), '/', '\\');
		while (dir.size() > 3 && dir.back() == '\\')
			dir.pop_back();
		OPENFILENAMEA ofn = {};
		ofn.lStructSize = sizeof(ofn);
		ofn.hwndOwner = g_hwndMain;
		ofn.lpstrFilter = "BSP maps (*.bsp)\0*.bsp\0All Files (*.*)\0*.*\0";
		ofn.lpstrFile = file;
		ofn.nMaxFile = sizeof(file);
		ofn.lpstrInitialDir = dir.c_str();
		ofn.lpstrTitle = asDebug ? "Open BSP in the Debugger" : "Open BSP as Reference";
		ofn.Flags = OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST | OFN_LONGNAMES | OFN_EXPLORER | OFN_NOCHANGEDIR;
		if (!GetOpenFileNameA(&ofn))
			return;
		if (asDebug && !ConfirmModified())
			return;
		// for the debugger it is read once before that, so a file that can't be
		// read doesn't cost the map, and again after: its textures must not come from the old map's wads
		std::string why;
		bool ok = Load(file, why);
		if (ok && asDebug)
		{
			g_map.New();
			ok = Load(file, why);
		}
		if (!ok)
		{
			Log::Warning(("BSP reference: " + why + "\n").c_str());
			return;
		}
		g_visible = true;
		for (const char *cls : { "info_player_start", "info_player_deathmatch" })
		{	// start where the player does, like an opened map
			auto e = std::find_if(g_ents.begin(), g_ents.end(), [cls](const Ent &e) { return e.hasOrg && e.cls == cls; });
			if (!asDebug || e == g_ents.end())
				continue;
			g_vCamera.SetOrigin(e->org);
			g_vGrid[0].Center(e->org);
			auto a = e->kv.find("angle");
			g_vCamera.Turn(a == e->kv.end() ? 0.0f : (float)atof(a->second.c_str()), true);
			break;
		}
		char b[400];
		snprintf(b, sizeof(b), "BSP reference (%s): %s - %d faces, %d textures, %d entities; bounds %g %g %g to %g %g %g (read-only)\n",
			g_gameName.c_str(), file, g_numFaces, (int)g_meshes.size(), (int)g_ents.size(), g_mins.x, g_mins.y, g_mins.z, g_maxs.x, g_maxs.y, g_maxs.z);
		Log::Print(b);
		snprintf(b, sizeof(b), "BSP reference: %d faces with lightmaps, mean brightness %.0f of 255 (%d pages)\n", g_lmFaces, g_lmCount > 0 ? g_lmSum / g_lmCount : 0.0, (int)g_pages.size());
		Log::Print(b);
		WndMain_UpdateWindows(W_ALL);
	}

	void Close()
	{
		Free();
		WndMain_UpdateWindows(W_SCENE);
	}

	void Flip(bool &flag)
	{
		flag = !flag;
		WndMain_UpdateWindows(W_SCENE);
	}

	void ListEntities()
	{
		std::string out = "BSP reference entities (" + std::to_string(g_ents.size()) + "):\n";
		char b[256];
		for (size_t i = 0; i < g_ents.size(); i++)
		{
			const Ent &e = g_ents[i];
			snprintf(b, sizeof(b), "  %3d %-28s %s", (int)i, e.cls.c_str(), e.name.c_str());
			out += b;
			if (e.hasOrg)
			{
				snprintf(b, sizeof(b), "  (%g %g %g)", e.org.x, e.org.y, e.org.z);
				out += b;
			}
			out += "\n";
		}
		Log::Print(out.c_str());
	}

	// ---- the window ----
	// what File and View > BSP Reference had on, put back when the debugger closes
	struct Shown { bool lit, ents, models; } g_before;

	enum { ID_FILE = 100, ID_OPEN, ID_SHOW, ID_DRAWAS, ID_DRAWFLAT, ID_DRAWWIRE, ID_LIT, ID_OPACITYNAME, ID_OPACITY, ID_PERCENT,
		ID_EDGE, ID_HIDDEN, ID_EDGENAME, ID_HIDDENNAME, ID_MODELS, ID_ENTS, ID_CAM, ID_LOCK, ID_COUNTS, ID_RULE };
	POINT g_dlgPos;
	bool g_dlgPlaced = false;

	void SetText(int id, const std::string &text)
	{	// only when it changes: no flicker
		char old[512] = "";
		GetDlgItemTextA(g_dlg, id, old, sizeof(old));
		if (text != old)
			SetDlgItemTextA(g_dlg, id, text.c_str());
	}

	void SetCheck(int id, bool on, bool enabled)
	{
		HWND c = GetDlgItem(g_dlg, id);
		if ((SendMessage(c, BM_GETCHECK, 0, 0) == BST_CHECKED) != on)
			SendMessage(c, BM_SETCHECK, on ? BST_CHECKED : BST_UNCHECKED, 0);
		if (!!IsWindowEnabled(c) != enabled)
			EnableWindow(c, enabled);
	}

	// the window follows what is loaded and where the camera is
	void Sync()
	{
		if (!g_dlg)
			return;
		BspView::Visible();		// lets go of it when another map was opened
		const bool vis = g_loaded && g_vis.HasVis();
		SetText(ID_FILE, g_loaded ? g_path.substr(g_path.find_last_of("\\/") + 1) : "No .bsp open");
		SetCheck(ID_SHOW, g_visible, g_loaded);
		SetCheck(ID_LIT, g_lit, g_loaded && g_drawAs == DRAW_TEXTURED && g_haveLight);
		SetCheck(ID_MODELS, g_showModels, g_loaded);
		SetCheck(ID_ENTS, g_showEnts, g_loaded);
		SetCheck(ID_CAM, g_fromCam, vis);
		SetCheck(ID_LOCK, g_locked, vis && g_fromCam && (g_visOn || g_locked));
		for (int id : { ID_OPACITYNAME, ID_PERCENT, ID_EDGENAME, ID_HIDDENNAME })
		{	// not disabled, only grey: Windows embosses disabled text
			HWND c = GetDlgItem(g_dlg, id);
			const bool grey = !g_loaded || (g_drawAs != DRAW_FLATWIRE && (id == ID_OPACITYNAME || id == ID_PERCENT));
			if ((GetWindowLongPtr(c, GWLP_USERDATA) != 0) != grey)
			{
				SetWindowLongPtr(c, GWLP_USERDATA, grey);
				InvalidateRect(c, NULL, TRUE);
			}
		}
		for (int id : { ID_DRAWAS, ID_DRAWFLAT, ID_DRAWWIRE, ID_EDGE, ID_HIDDEN, ID_OPACITY })
		{
			const bool flat = id == ID_OPACITY;
			const bool on = g_loaded && (!flat || g_drawAs == DRAW_FLATWIRE);
			if (!!IsWindowEnabled(GetDlgItem(g_dlg, id)) != on)
			{
				EnableWindow(GetDlgItem(g_dlg, id), on);
				InvalidateRect(GetDlgItem(g_dlg, id), NULL, FALSE);
			}
		}
		SetText(ID_PERCENT, std::to_string(g_look.opacity) + "%");

		char b[160] = "";
		if (!g_loaded)
			;
		else if (!vis)
			snprintf(b, sizeof(b), "No vis data in this .bsp\nFaces: %d", g_numFaces);
		else if (!g_fromCam)
			snprintf(b, sizeof(b), "Leafs: %d\nFaces: %d", g_vis.NumLeafs(), g_numFaces);
		else if (!g_visOn)
			strcpy(b, g_visible ? "The camera is outside the map:\nall of it shows" : "");
		else
			snprintf(b, sizeof(b), "Leafs: %d of %d\nFaces: %d of %d", g_seenLeafs, g_vis.NumLeafs(), g_seenFaces, g_numFaces);
		SetText(ID_COUNTS, b);
	}

	// a button with one of the 48px cells of bsp_views.bmp, scaled and greyed out like the toolbar's icons
	void DrawViewIcon(DRAWITEMSTRUCT *dis, int kind)
	{
		const int CELL = 48, SIZE = 24;
		static HBITMAP art = (HBITMAP)LoadImageA(GetModuleHandle(NULL), MAKEINTRESOURCEA(IDB_BSPVIEWS), IMAGE_BITMAP, 0, 0, LR_CREATEDIBSECTION);
		const RECT r = dis->rcItem;
		HDC mem = CreateCompatibleDC(dis->hDC), from = CreateCompatibleDC(dis->hDC);
		HBITMAP bmp = CreateCompatibleBitmap(dis->hDC, r.right, r.bottom);
		HGDIOBJ old = SelectObject(mem, bmp), oldArt = SelectObject(from, art);
		Theme::Fill(mem, r, Theme::Panel);
		const int x = (r.right - SIZE) / 2;
		SetStretchBltMode(mem, HALFTONE);
		SetBrushOrgEx(mem, 0, 0, NULL);
		StretchBlt(mem, x, 0, SIZE, SIZE, from, kind * CELL, 0, CELL, CELL, SRCCOPY);
		const bool off = (dis->itemState & ODS_DISABLED) != 0;
		if (off)
			for (int py = 0; py < SIZE; py++)
				for (int px = x; px < x + SIZE; px++)
				{
					const COLORREF c = GetPixel(mem, px, py);
					const int grey = (GetRValue(c) * 30 + GetGValue(c) * 59 + GetBValue(c) * 11) / 100;
					SetPixel(mem, px, py, RGB((grey * 40 + GetRValue(Theme::Panel) * 60) / 100, (grey * 40 + GetGValue(Theme::Panel) * 60) / 100, (grey * 40 + GetBValue(Theme::Panel) * 60) / 100));
				}
		if (g_drawAs == kind)
		{	// the underline of the toolbar's toggles
			const RECT ul = { r.left + 2, r.bottom - 2, r.right - 2, r.bottom };
			Theme::Fill(mem, ul, off ? Theme::Button : Theme::Accent);
		}
		BitBlt(dis->hDC, 0, 0, r.right, r.bottom, mem, 0, 0, SRCCOPY);
		SelectObject(mem, old);
		SelectObject(from, oldArt);
		DeleteObject(bmp);
		DeleteDC(mem);
		DeleteDC(from);
	}

	// a thin slider: dark track, orange up to the knob
	void PaintSlider(HWND wnd, HDC dc)
	{
		RECT r, ch, th;
		GetClientRect(wnd, &r);
		SendMessage(wnd, TBM_GETCHANNELRECT, 0, (LPARAM)&ch);
		SendMessage(wnd, TBM_GETTHUMBRECT, 0, (LPARAM)&th);
		const bool on = IsWindowEnabled(wnd) != FALSE;
		const int cy = r.bottom / 2, x = (th.left + th.right) / 2;
		HDC mem = CreateCompatibleDC(dc);
		HBITMAP bmp = CreateCompatibleBitmap(dc, r.right, r.bottom);
		HGDIOBJ old = SelectObject(mem, bmp);
		Theme::Fill(mem, r, Theme::Panel);
		const RECT track = { ch.left, cy - 2, ch.right, cy + 2 }, fill = { ch.left, cy - 2, x, cy + 2 }, knob = { x - 4, cy - 7, x + 4, cy + 7 };
		Theme::Fill(mem, track, Theme::Field);
		Theme::Fill(mem, fill, on ? Theme::Accent : Theme::Button);
		Theme::Fill(mem, knob, on ? RGB(200, 202, 205) : Theme::Hot);
		BitBlt(dc, 0, 0, r.right, r.bottom, mem, 0, 0, SRCCOPY);
		SelectObject(mem, old);
		DeleteObject(bmp);
		DeleteDC(mem);
	}

	void DrawSwatch(DRAWITEMSTRUCT *dis, COLORREF c)
	{
		if (dis->itemState & ODS_DISABLED)
			c = Theme::Button;
		Theme::Fill(dis->hDC, dis->rcItem, c);
		Theme::Frame(dis->hDC, dis->rcItem, Theme::Edge);
	}

	void PickEdge(COLORREF &c)
	{
		glm::vec3 rgb(GetRValue(c) / 255.0f, GetGValue(c) / 255.0f, GetBValue(c) / 255.0f);
		if (DoColorSelect(rgb, rgb))
			c = RGB((int)lroundf(rgb.r * 255), (int)lroundf(rgb.g * 255), (int)lroundf(rgb.b * 255));
	}

	INT_PTR CALLBACK BspProc(HWND dlg, UINT msg, WPARAM wParam, LPARAM lParam)
	{
		const int pad = 12, rowH = 22, rowGap = 5, clientW = 238, ruleH = 11;
		switch (msg)
		{
		case WM_INITDIALOG:
		{
			SetWindowTextA(dlg, "BSP Debugger");
			TEXTMETRICA tm;
			HDC dc = GetDC(dlg);
			HGDIOBJ was = SelectObject(dc, Theme::UIFont());
			GetTextMetricsA(dc, &tm);
			SelectObject(dc, was);
			ReleaseDC(dlg, dc);
			const int countsH = 2 * tm.tmHeight + 2;
			const int clientH = pad + 8 * (rowH + rowGap) + 3 * ruleH + countsH + pad;
			RECT wr = { 0, 0, clientW, clientH };
			AdjustWindowRectEx(&wr, GetWindowLong(dlg, GWL_STYLE), FALSE, GetWindowLong(dlg, GWL_EXSTYLE));
			const int w = wr.right - wr.left, h = wr.bottom - wr.top;
			RECT around;
			GetWindowRect(g_hwndMain, &around);
			if (g_dlgPlaced)	// where it was left
				SetWindowPos(dlg, HWND_TOP, g_dlgPos.x, g_dlgPos.y, w, h, SWP_NOACTIVATE);
			else
				SetWindowPos(dlg, HWND_TOP, (around.left + around.right - w) / 2, (around.top + around.bottom - h) / 2, w, h, SWP_NOACTIVATE);

			auto make = [&](const char *cls, const char *text, DWORD style, int x, int y, int cw, int ch, int id)
			{
				HWND c = CreateWindowExA(0, cls, text, WS_CHILD | WS_VISIBLE | style, x, y, cw, ch, dlg, (HMENU)(INT_PTR)id, GetModuleHandle(NULL), NULL);
				SendMessage(c, WM_SETFONT, (WPARAM)Theme::UIFont(), FALSE);
				return c;
			};
			const int inner = clientW - 2 * pad, half = inner / 2;
			int y = pad;
			auto rule = [&] {	// a thin line between two groups
				make("STATIC", "", SS_OWNERDRAW, pad, y + 2, inner, 1, ID_RULE);
				y += ruleH;
			};

			// the file
			make("STATIC", "", SS_CENTERIMAGE | SS_ENDELLIPSIS | SS_NOPREFIX, pad, y, inner - 62, rowH, ID_FILE);
			make("BUTTON", "Open...", WS_TABSTOP | BS_PUSHBUTTON, pad + inner - 56, y, 56, rowH, ID_OPEN);
			y += rowH + rowGap;
			rule();

			// how it is drawn, with what belongs to each way below
			make("BUTTON", "Show", WS_TABSTOP | BS_AUTOCHECKBOX, pad, y, half - 4, rowH, ID_SHOW);
			// how the 3D view draws it: three icons
			const char *tips[3] = { "Textured", "Flat with wireframe", "Wireframe" };
			HWND tt = CreateWindowExA(WS_EX_TOPMOST, TOOLTIPS_CLASSA, NULL, WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX,
				0, 0, 0, 0, dlg, NULL, GetModuleHandle(NULL), NULL);
			for (int i = 0; i < 3; i++)
			{
				const int cw = 28;
				HWND b = make("BUTTON", tips[i], WS_TABSTOP | BS_OWNERDRAW, pad + inner - (3 - i) * cw - (2 - i) * 4, y - 2, cw, rowH + 4, ID_DRAWAS + i);
				Theme::NoErase(b);
				TOOLINFOA ti = { sizeof(ti) };
				ti.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
				ti.hwnd = dlg;
				ti.uId = (UINT_PTR)b;
				ti.lpszText = (LPSTR)tips[i];
				SendMessageA(tt, TTM_ADDTOOLA, 0, (LPARAM)&ti);
			}
			y += rowH + rowGap;
			make("BUTTON", "Lighting", WS_TABSTOP | BS_AUTOCHECKBOX, pad, y, inner, rowH, ID_LIT);
			y += rowH + rowGap;
			make("STATIC", "Flat opacity", SS_CENTERIMAGE, pad, y, 74, rowH, ID_OPACITYNAME);
			HWND tb = make(TRACKBAR_CLASSA, "", WS_TABSTOP | TBS_NOTICKS, pad + 74, y, inner - 74 - 38, rowH, ID_OPACITY);
			SendMessage(tb, TBM_SETRANGE, FALSE, MAKELONG(0, 20));	// steps of 5%
			SendMessage(tb, TBM_SETPAGESIZE, 0, 2);
			SendMessage(tb, TBM_SETPOS, TRUE, g_look.opacity / 5);
			Theme::Paint(tb, PaintSlider);
			make("STATIC", "", SS_CENTERIMAGE | SS_RIGHT, pad + inner - 36, y, 36, rowH, ID_PERCENT);
			y += rowH + rowGap;
			const char *names[2] = { "Edges", "Hidden edges" }, *what[2] = { "Color of the edges in view", "Color of the edges behind walls and out of the camera's view" };
			for (int i = 0; i < 2; i++)
			{
				const int x = pad + (i ? half - 14 : 0);
				HWND b = make("BUTTON", names[i], WS_TABSTOP | BS_OWNERDRAW, x, y + 3, 26, rowH - 6, ID_EDGE + i);
				Theme::NoErase(b);
				TOOLINFOA ti = { sizeof(ti) };
				ti.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
				ti.hwnd = dlg;
				ti.uId = (UINT_PTR)b;
				ti.lpszText = (LPSTR)what[i];
				SendMessageA(tt, TTM_ADDTOOLA, 0, (LPARAM)&ti);
				make("STATIC", names[i], SS_CENTERIMAGE, x + 32, y, i ? pad + inner - x - 32 : half - 14 - 34, rowH, ID_EDGENAME + i);
			}
			y += rowH + rowGap;
			rule();

			// what is in it
			make("BUTTON", "Models", WS_TABSTOP | BS_AUTOCHECKBOX, pad, y, half - 18, rowH, ID_MODELS);
			make("BUTTON", "Entity boxes", WS_TABSTOP | BS_AUTOCHECKBOX, pad + half - 14, y, half + 14, rowH, ID_ENTS);
			y += rowH + rowGap;
			rule();

			// what vis leaves of it
			make("BUTTON", "Visible from camera", WS_TABSTOP | BS_AUTOCHECKBOX, pad, y, inner, rowH, ID_CAM);
			y += rowH + rowGap;
			make("BUTTON", "Lock the spot", WS_TABSTOP | BS_AUTOCHECKBOX, pad + 18, y, inner - 18, rowH, ID_LOCK);
			y += rowH + rowGap;
			make("STATIC", "", 0, pad, y, inner, countsH, ID_COUNTS);
			Theme::DarkDialog(dlg);
			Window::DarkTitleBar(dlg);
			SetTimer(dlg, 1, 200, NULL);	// the counts follow the camera
			return TRUE;
		}
		case WM_TIMER:
			Sync();
			return TRUE;
		case WM_DRAWITEM:
		{
			DRAWITEMSTRUCT *dis = (DRAWITEMSTRUCT *)lParam;
			if (wParam >= ID_DRAWAS && wParam <= ID_DRAWWIRE)
				DrawViewIcon(dis, (int)wParam - ID_DRAWAS);
			else if (wParam == ID_EDGE || wParam == ID_HIDDEN)
				DrawSwatch(dis, wParam == ID_EDGE ? g_look.edge : g_look.hidden);
			else if (wParam == ID_RULE)
				Theme::Fill(dis->hDC, dis->rcItem, Theme::Button);
			else
				break;
			return TRUE;
		}
		case WM_HSCROLL:
			g_look.opacity = 5 * (int)SendDlgItemMessage(dlg, ID_OPACITY, TBM_GETPOS, 0, 0);
			InvalidateRect(GetDlgItem(dlg, ID_OPACITY), NULL, FALSE);	// the control only repaints around its knob
			Sync();
			WndMain_UpdateWindows(W_SCENE);
			if (LOWORD(wParam) == TB_ENDTRACK)
				SetFocus(g_hwndMain);
			return TRUE;
		case WM_COMMAND:
		{
			const int id = LOWORD(wParam);
			if (HIWORD(wParam) != BN_CLICKED)
				break;
			switch (id)
			{
			case IDCANCEL:
				SetFocus(g_hwndMain);	// Esc: closing would drop the .bsp, that takes the X
				return TRUE;
			case ID_OPEN: Open(true); break;
			case ID_EDGE:
			case ID_HIDDEN:
				PickEdge(id == ID_EDGE ? g_look.edge : g_look.hidden);
				InvalidateRect(GetDlgItem(dlg, id), NULL, FALSE);
				break;
			case ID_SHOW: g_visible = !g_visible; break;
			case ID_DRAWAS:
			case ID_DRAWFLAT:
			case ID_DRAWWIRE:
				g_drawAs = id - ID_DRAWAS;
				for (int i = 0; i < 3; i++)
					InvalidateRect(GetDlgItem(dlg, ID_DRAWAS + i), NULL, FALSE);
				break;
			case ID_LIT: g_lit = !g_lit; break;
			case ID_MODELS: g_showModels = !g_showModels; break;
			case ID_ENTS: g_showEnts = !g_showEnts; break;
			case ID_CAM:
				g_fromCam = !g_fromCam;
				g_locked = false;
				break;
			case ID_LOCK:
				if (!g_locked)
					g_spot = g_vCamera.GetOrigin();
				g_locked = !g_locked;
				break;
			}
			UpdateVis();
			Sync();
			WndMain_UpdateWindows(W_SCENE);
			SetFocus(g_hwndMain);	// the keys go on moving the camera
			return TRUE;
		}
		case WM_CLOSE:
			DestroyWindow(dlg);
			return TRUE;
		case WM_DESTROY:
		{
			RECT r;
			GetWindowRect(dlg, &r);
			g_dlgPos = { r.left, r.top };
			g_dlgPlaced = true;
			g_dlg = NULL;
			Sys_RegistrySaveInfo("BspReference", &g_look, sizeof(g_look));
			Free();		// the .bsp goes with its window
			g_lit = g_before.lit;
			g_showEnts = g_before.ents;
			g_showModels = g_before.models;
			g_fromCam = false;
			g_visible = true;
			WndMain_UpdateWindows(W_SCENE);
			return TRUE;
		}
		}
		INT_PTR result = 0;
		if (Theme::DialogMessage(dlg, msg, wParam, lParam, result))
		{
			if (msg == WM_CTLCOLORSTATIC && GetWindowLongPtr((HWND)lParam, GWLP_USERDATA))
				SetTextColor((HDC)wParam, RGB(130, 130, 130));
			return result;
		}
		return FALSE;
	}

	void DrawWire(bool onTop);

	// see-through walls shaded by direction, only a hint: the wireframe goes over all of
	// them. only the nearest wall shows at each spot, so they don't pile up into a haze
	void DrawFlat()
	{
		UpdateFlat();
		glDisable(GL_TEXTURE_2D);
		glEnable(GL_BLEND);
		glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
		glEnableClientState(GL_VERTEX_ARRAY);
		glLineWidth(1.0f);
		// glColor's alpha isn't used while a colour array is on: the opacity goes through the blend constant
		glBlendFunc(GL_CONSTANT_ALPHA, GL_ONE_MINUS_CONSTANT_ALPHA);
		glEnable(GL_POLYGON_OFFSET_FILL);
		glPolygonOffset(1.0f, 1.0f);
		glVertexPointer(3, GL_FLOAT, 0, g_flatPos.data());
		glColorPointer(3, GL_FLOAT, 0, g_flatCol.data());
		if (!g_flatIdx.empty())
		{
			glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
			glDrawElements(GL_TRIANGLES, (GLsizei)g_flatIdx.size(), GL_UNSIGNED_INT, g_flatIdx.data());
			glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
			glEnableClientState(GL_COLOR_ARRAY);
			glBlendColor(0, 0, 0, g_look.opacity / 100.0f);
			glDrawElements(GL_TRIANGLES, (GLsizei)g_flatIdx.size(), GL_UNSIGNED_INT, g_flatIdx.data());
		}
		glDepthMask(GL_FALSE);
		if (!g_flatLiquidIdx.empty())
		{
			glEnableClientState(GL_COLOR_ARRAY);
			glBlendColor(0, 0, 0, g_look.opacity / 100.0f * 0.7f);
			glDrawElements(GL_TRIANGLES, (GLsizei)g_flatLiquidIdx.size(), GL_UNSIGNED_INT, g_flatLiquidIdx.data());
		}
		glDisableClientState(GL_COLOR_ARRAY);
		glDisable(GL_POLYGON_OFFSET_FILL);
		glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
		glDisableClientState(GL_VERTEX_ARRAY);
		glDepthMask(GL_TRUE);
		glDisable(GL_BLEND);
		DrawWire(true);
	}

	// the edges: those in plain sight, and a hint of the ones behind something. with Visible from
	// Camera on, the rest of the map stays as a faint outline
	void DrawWire(bool onTop)
	{
		glDisable(GL_TEXTURE_2D);
		glEnable(GL_BLEND);
		glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
		glDepthMask(GL_FALSE);
		glLineWidth(1.0f);
		glEnableClientState(GL_VERTEX_ARRAY);
		auto lines = [](const std::vector<float> &l, COLORREF color, float alpha) {
			if (l.empty())
				return;
			EdgeColor(color, alpha);
			glVertexPointer(3, GL_FLOAT, 0, l.data());
			glDrawArrays(GL_LINES, 0, (GLsizei)(l.size() / 3));
		};
		const std::vector<float> &main = g_visOn ? g_visLines : g_lines;
		glDisable(GL_DEPTH_TEST);
		if (g_visOn)
			lines(g_lines, g_look.hidden, 0.6f);
		lines(main, g_look.hidden, 0.7f);
		if (!onTop)
			glEnable(GL_DEPTH_TEST);
		lines(main, g_look.edge, 0.8f);
		glEnable(GL_DEPTH_TEST);
		glDisableClientState(GL_VERTEX_ARRAY);
		glDepthMask(GL_TRUE);
		glDisable(GL_BLEND);
	}

}

void BspView::OpenWindow()
{
	if (g_dlg)
	{
		SetForegroundWindow(g_dlg);
		return;
	}
	Look saved;
	long size = sizeof(saved);
	if (Sys_RegistryLoadInfo("BspReference", &saved, &size) && size == sizeof(saved) && saved.opacity >= 0 && saved.opacity <= 100)
		g_look = saved;
	// it always starts as a wireframe of what the camera can see
	g_before = { g_lit, g_showEnts, g_showModels };
	g_drawAs = DRAW_WIRE;
	g_fromCam = g_visible = true;
	g_locked = g_showEnts = g_showModels = false;
	struct alignas(4) { DLGTEMPLATE t; WORD menu, cls, title, pad; } tpl = {};
	tpl.t.style = WS_POPUP | WS_CAPTION | WS_CLIPCHILDREN | WS_SYSMENU | WS_VISIBLE | DS_SETFOREGROUND;
	g_dlg = CreateDialogIndirectParamA(GetModuleHandle(NULL), &tpl.t, g_hwndMain, BspProc, 0);
	UpdateVis();
	Sync();
	WndMain_UpdateWindows(W_SCENE);
}

static Ext::Reg s_items[] = {
	{ { "File", "Open...", nullptr, [] { Open(false); }, nullptr, "BSP Reference" } },
	{ { "File", "Close", nullptr, Close, [] { return g_loaded; }, "BSP Reference" } },
	{ { "View", "Show / Hide", nullptr, [] { Flip(g_visible); }, nullptr, "BSP Reference", [] { return g_visible; } } },
	{ { "View", "Lighting", nullptr, [] { Flip(g_lit); }, nullptr, "BSP Reference", [] { return g_lit; } } },
	{ { "View", "Entities", nullptr, [] { Flip(g_showEnts); }, nullptr, "BSP Reference", [] { return g_showEnts; } } },
	{ { "View", "Models", nullptr, [] { Flip(g_showModels); }, nullptr, "BSP Reference", [] { return g_showModels; } } },
	{ { "View", "List Entities to Console", nullptr, ListEntities, [] { return g_loaded; }, "BSP Reference" } },
	{ { "Tools", "BSP Debugger...", nullptr, BspView::OpenWindow, nullptr } },
};

bool BspView::Message(MSG *msg) { return g_dlg && IsDialogMessage(g_dlg, msg); }

bool BspView::Loaded() { return g_loaded; }
bool BspView::Visible()
{
	if (g_loaded && g_world != g_map.world)
		Free();	// File > New or another map was opened: the reference goes with the old map
	return g_loaded && g_visible;
}

// textured, with the lightmaps over it
static void DrawSkyBox()
{
	if (!g_skyOn)
		return;
	if (!g_skyCube)
	{
		int n = 1;
		for (const SkyImg &im : g_skyImg)
			n = std::max(n, std::max(im.w, im.h));
		GLint most = 1024;
		glGetIntegerv(GL_MAX_CUBE_MAP_TEXTURE_SIZE, &most);
		n = std::min(n, (int)most);
		glGenTextures(1, &g_skyCube);
		glBindTexture(GL_TEXTURE_CUBE_MAP, g_skyCube);
		glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
		std::vector<unsigned char> scaled;
		for (int i = 0; i < 6; i++)
		{
			const SkyImg &im = g_skyImg[i];
			scaled.assign((size_t)n * n * 3, 0);
			if (im.w)
				for (int y = 0; y < n; y++)
					for (int x = 0; x < n; x++)
						memcpy(&scaled[((size_t)y * n + x) * 3], &im.rgb[((size_t)((long long)y * im.h / n) * im.w + (size_t)((long long)x * im.w / n)) * 3], 3);
			glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + i, 0, GL_RGB, n, n, 0, GL_RGB, GL_UNSIGNED_BYTE, scaled.data());
		}
		glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
		glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	}
	// a cube around the eye, at the far depth: only open space (nothing drawn yet) shows it
	const glm::vec3 e = g_vCamera.GetOrigin();
	glDisable(GL_TEXTURE_2D);
	glDisable(GL_ALPHA_TEST);
	glDisable(GL_BLEND);
	glEnable(GL_TEXTURE_CUBE_MAP);
	glBindTexture(GL_TEXTURE_CUBE_MAP, g_skyCube);
	glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
	// the lookup direction is (-y, z, x) of the point relative to the eye
	const double ps[4] = { 0, -1, 0, e.y }, pt[4] = { 0, 0, 1, -e.z }, pr[4] = { 1, 0, 0, -e.x };
	glTexGeni(GL_S, GL_TEXTURE_GEN_MODE, GL_OBJECT_LINEAR);
	glTexGeni(GL_T, GL_TEXTURE_GEN_MODE, GL_OBJECT_LINEAR);
	glTexGeni(GL_R, GL_TEXTURE_GEN_MODE, GL_OBJECT_LINEAR);
	glTexGendv(GL_S, GL_OBJECT_PLANE, ps);
	glTexGendv(GL_T, GL_OBJECT_PLANE, pt);
	glTexGendv(GL_R, GL_OBJECT_PLANE, pr);
	glEnable(GL_TEXTURE_GEN_S);
	glEnable(GL_TEXTURE_GEN_T);
	glEnable(GL_TEXTURE_GEN_R);
	glDepthRange(1.0, 1.0);
	glDepthMask(GL_FALSE);
	glColor3f(1, 1, 1);
	const float r = 64.0f;
	glBegin(GL_QUADS);
	for (int ax = 0; ax < 3; ax++)
		for (int sg = -1; sg <= 1; sg += 2)
		{
			const int a1 = (ax + 1) % 3, a2 = (ax + 2) % 3;
			for (int c = 0; c < 4; c++)
			{
				float v[3];
				v[ax] = sg * r;
				v[a1] = (c == 1 || c == 2) ? r : -r;
				v[a2] = (c >= 2) ? r : -r;
				glVertex3f(e.x + v[0], e.y + v[1], e.z + v[2]);
			}
		}
	glEnd();
	glDepthMask(GL_TRUE);
	glDepthRange(0.0, 1.0);
	glDisable(GL_TEXTURE_GEN_S);
	glDisable(GL_TEXTURE_GEN_T);
	glDisable(GL_TEXTURE_GEN_R);
	glDisable(GL_TEXTURE_CUBE_MAP);
	glBindTexture(GL_TEXTURE_CUBE_MAP, 0);
}

static void DrawFaces(bool lm)
{
	glEnable(GL_POLYGON_OFFSET_FILL);
	glPolygonOffset(1.0f, 1.0f);	// behind the map's own brushes where the two coincide
	glEnable(GL_TEXTURE_2D);
	glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
	glEnable(GL_ALPHA_TEST);	// fence textures: see-through texels
	glAlphaFunc(GL_GREATER, 0.5f);
	glEnableClientState(GL_VERTEX_ARRAY);
	glEnableClientState(GL_TEXTURE_COORD_ARRAY);
	glEnableClientState(GL_COLOR_ARRAY);

	if (lm)
	{	// lit faces keep their plain texture colour: the lightmaps multiply in afterwards
		glDisableClientState(GL_COLOR_ARRAY);
		glColor3f(1, 1, 1);
	}
	for (int pass = 0; pass < 2; pass++)
	{
		if (pass == 1 && lm)
		{	// the lightmaps: dst * lightmap * 2 (a sample of 128 leaves the texture as it is)
			glDisable(GL_ALPHA_TEST);
			glEnable(GL_BLEND);
			glBlendFunc(GL_DST_COLOR, g_game == G_QUAKE2 ? GL_ZERO : GL_SRC_COLOR);	// Quake 2 lightmaps do not double
			glDepthMask(GL_FALSE);
			glDisableClientState(GL_COLOR_ARRAY);
			glColor3f(1, 1, 1);
			for (LmPage &p : g_pages)
			{
				if (p.pos.empty())
					continue;
				if (!p.id)
					glGenTextures(1, &p.id);
				glBindTexture(GL_TEXTURE_2D, p.id);
				if (p.dirty)
				{
					glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
					glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
					glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP);
					glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP);
					glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
					glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, LMSIZE, LMSIZE, 0, GL_RGB, GL_UNSIGNED_BYTE, p.rgb.data());
					p.dirty = false;
				}
				glVertexPointer(3, GL_FLOAT, 0, p.pos.data());
				glTexCoordPointer(2, GL_FLOAT, 0, p.uv.data());
				DrawTris(p.pos.size() / 3, g_pageIdx, &p - &g_pages[0]);
			}
			glDisable(GL_BLEND);
			glDepthMask(GL_TRUE);
		}
		if (pass == 1)
		{
			glDisable(GL_ALPHA_TEST);
			glEnable(GL_BLEND);
			glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
			glDepthMask(GL_FALSE);
			glDisableClientState(GL_COLOR_ARRAY);
		}
		for (Mesh &m : g_meshes)
		{
			if (m.pos.empty() || m.liquid != (pass == 1) || (g_visOn && g_meshIdx[&m - &g_meshes[0]].empty()))
				continue;
			Texture *t = MakeTexture(m);
			if (Textures::animate && m.seq.size() > 1)
			{
				Textures::animDrawn = true;
				Mesh &fm = g_meshes[m.seq[(size_t)((AnimTick() / 1000.0) * 5.0) % m.seq.size()]];
				if (Texture *ft = MakeTexture(fm))
					t = ft;
			}
			if (t)
				t->Bind();
			else
				glBindTexture(GL_TEXTURE_2D, 0);
			if (pass == 1)
			{
				glBlendFunc(GL_SRC_ALPHA, m.additive ? GL_ONE : GL_ONE_MINUS_SRC_ALPHA);
				const std::string &n = m.name;
				const float a = m.alpha >= 0 ? m.alpha : n.compare(0, 5, "*lava") == 0 ? g_aLava : n.compare(0, 6, "*slime") == 0 ? g_aSlime : n.compare(0, 5, "*tele") == 0 ? g_aTele : g_aWater;
				glColor4f(1, 1, 1, a);
			}
			const float *uv = m.uv.data();
			if (m.warp && Textures::animate)
			{	// the wobble the editor gives liquids
				m.wuv.resize(m.uv.size());
				const float tm = (float)(AnimTick() / 1000.0);
				Textures::animDrawn = true;
				for (size_t i = 0; i < m.pos.size() / 3; i++)
				{
					const float px = m.pos[i * 3], py = m.pos[i * 3 + 1], pz = m.pos[i * 3 + 2];
					m.wuv[i * 2] = m.uv[i * 2] + 0.035f * sinf(py * 0.04f + tm * 1.6f) + 0.02f * sinf(pz * 0.05f + tm * 1.1f);
					m.wuv[i * 2 + 1] = m.uv[i * 2 + 1] + 0.035f * sinf(px * 0.04f + tm * 1.3f) + 0.02f * sinf(pz * 0.05f + tm * 1.9f);
				}
				uv = m.wuv.data();
			}
			glVertexPointer(3, GL_FLOAT, 0, m.pos.data());
			glTexCoordPointer(2, GL_FLOAT, 0, uv);
			if (pass == 0 && !lm)
				glColorPointer(3, GL_FLOAT, 0, m.col.data());
			DrawTris(m.pos.size() / 3, g_meshIdx, &m - &g_meshes[0]);
		}
	}
	glDepthMask(GL_TRUE);
	glDisable(GL_BLEND);
	glDisableClientState(GL_COLOR_ARRAY);
	glDisableClientState(GL_TEXTURE_COORD_ARRAY);
	glDisable(GL_ALPHA_TEST);
	glDisable(GL_POLYGON_OFFSET_FILL);
	glBindTexture(GL_TEXTURE_2D, 0);
	glDisable(GL_TEXTURE_2D);
}

void BspView::Draw3D()
{
	for (Texture *t : g_dead)
		delete t;
	g_dead.clear();
	if (!g_deadTex.empty())
	{
		glDeleteTextures((GLsizei)g_deadTex.size(), g_deadTex.data());
		g_deadTex.clear();
	}
	if (!Visible())
		return;
	const bool lm = g_lit && g_haveLight;
	UpdateVis();

	glPushAttrib(GL_ENABLE_BIT | GL_CURRENT_BIT | GL_COLOR_BUFFER_BIT | GL_LINE_BIT | GL_DEPTH_BUFFER_BIT | GL_POLYGON_BIT | GL_TEXTURE_BIT);
	glPushClientAttrib(GL_CLIENT_VERTEX_ARRAY_BIT);
	glDisable(GL_CULL_FACE);
	glDisable(GL_LIGHTING);
	glDisable(GL_FOG);
	glEnable(GL_DEPTH_TEST);
	glDepthFunc(GL_LEQUAL);
	glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
	if (g_dlg && g_drawAs == DRAW_FLATWIRE)
		DrawFlat();
	else if (g_dlg && g_drawAs == DRAW_WIRE)
		DrawWire(false);
	else
	{
		if (g_game == G_QUAKE2)
			DrawSkyBox();
		DrawFaces(lm);
	}

	DrawModels();
	if (g_visOn && g_locked)
	{	// the spot it is seen from
		glColor3f(1.0f, 0.55f, 0.1f);
		glLineWidth(2.0f);
		Wire(g_spot, 12.0f);
	}
	glColor3f(1, 1, 1);
	glLineWidth(1.0f);
	for (const Ent &e : g_ents)
	{
		if (!g_showEnts || !e.hasOrg || !EntSeen(e))
			continue;
		const glm::vec3 c = EntColor(e.cls);
		glColor3f(c.r, c.g, c.b);
		Wire(e.org, 8.0f);
	}
	glPopClientAttrib();
	glPopAttrib();
}

void BspView::Draw2D()
{
	if (!Visible())
		return;
	glPushAttrib(GL_ENABLE_BIT | GL_CURRENT_BIT | GL_COLOR_BUFFER_BIT | GL_LINE_BIT | GL_DEPTH_BUFFER_BIT);
	glDisable(GL_TEXTURE_2D);
	glDisable(GL_LINE_STIPPLE);
	glDisable(GL_DEPTH_TEST);
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	glLineWidth(1.0f);
	UpdateVis();
	EdgeColor(g_visOn ? g_look.hidden : g_look.edge, g_visOn ? 0.4f : 0.7f);
	glEnableClientState(GL_VERTEX_ARRAY);
	glVertexPointer(3, GL_FLOAT, 0, g_lines.data());
	glDrawArrays(GL_LINES, 0, (GLsizei)(g_lines.size() / 3));
	if (g_visOn && !g_visLines.empty())
	{
		EdgeColor(g_look.edge, 0.8f);
		glVertexPointer(3, GL_FLOAT, 0, g_visLines.data());
		glDrawArrays(GL_LINES, 0, (GLsizei)(g_visLines.size() / 3));
	}
	glDisableClientState(GL_VERTEX_ARRAY);
	if (g_visOn && g_locked)
	{
		glColor4f(1.0f, 0.55f, 0.1f, 1.0f);
		Wire(g_spot, 12.0f);
	}
	glBegin(GL_LINES);
	for (const Ent &e : g_ents)
	{
		if (!g_showEnts || !e.hasOrg || !EntSeen(e))
			continue;
		const glm::vec3 c = EntColor(e.cls);
		glColor4f(c.r, c.g, c.b, 0.9f);
		const float r = 6.0f;
		glVertex3f(e.org.x - r, e.org.y, e.org.z); glVertex3f(e.org.x + r, e.org.y, e.org.z);
		glVertex3f(e.org.x, e.org.y - r, e.org.z); glVertex3f(e.org.x, e.org.y + r, e.org.z);
		glVertex3f(e.org.x, e.org.y, e.org.z - r); glVertex3f(e.org.x, e.org.y, e.org.z + r);
	}
	glEnd();
	glPopAttrib();
}
