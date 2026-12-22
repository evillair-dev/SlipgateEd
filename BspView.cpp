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
#include "ExtCmd.h"
#include "Log.h"
#include "IO.h"
#include "WndMain.h"
#include "points.h"
#include "BspView.h"

#include <fstream>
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
	};
	struct Ent { std::string cls, name; glm::vec3 org; bool hasOrg = false; std::map<std::string, std::string> kv; };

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
		g_lines.clear();
		g_ents.clear();
		g_loaded = false;
		g_numFaces = 0;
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
		if (version == 30)
		{
			why = "Half-Life .bsp (version 30) isn't supported";
			return false;
		}
		if (version != 29 && !wide)
		{
			why = "not a Quake .bsp (BSP29, BSP2 or 2PSB)";
			return false;
		}
		Lump L[15];
		memcpy(L, &d[4], sizeof(L));
		for (const Lump &l : L)
			if (l.ofs < 0 || l.len < 0 || (size_t)l.ofs + l.len > d.size())
			{
				why = "the bsp is damaged";
				return false;
			}

		auto planes = Get<bplane>(d, L[1]);
		auto verts = Get<glm::vec3>(d, L[3]);
		auto texinfo = Get<btexinfo>(d, L[6]);
		std::vector<bface32> faces;
		struct bedge { unsigned int v[2]; };
		std::vector<bedge> edges;
		if (wide)
		{
			faces = Get<bface32>(d, L[7]);
			edges = Get<bedge>(d, L[12]);
		}
		else
		{
			for (const bface16 &o : Get<bface16>(d, L[7]))
			{
				bface32 f = { o.plane, o.side, o.firstedge, (int)(unsigned short)o.numedges, o.texinfo, { 0, 0, 0, 0 }, o.lightofs };
				memcpy(f.styles, o.styles, 4);
				faces.push_back(f);
			}
			struct bedge16 { unsigned short v[2]; };
			for (const bedge16 &o : Get<bedge16>(d, L[12]))
				edges.push_back({ { o.v[0], o.v[1] } });
		}
		auto surfedges = Get<int>(d, L[13]);

		Free();

		// textures: the .bsp's own miptex (qbsp leaves external ones empty, those are looked up by name)
		std::vector<int> meshOf;
		if (L[2].len >= 4)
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
					}
				}
				for (char &c : m.name)
					c = (char)tolower((unsigned char)c);
				m.liquid = !m.name.empty() && m.name[0] == '*';
				g_meshes.push_back(std::move(m));
			}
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
		const unsigned char *lighting = L[8].len ? &d[L[8].ofs] : nullptr;
		const int lightLen = L[8].len;
		const unsigned char *litRgb = nullptr;
		size_t litLen = 0;
		{
			std::string lp = path;
			const size_t dot = lp.find_last_of('.');
			if (dot != std::string::npos)
				lp = lp.substr(0, dot);
			if (ReadAll(lp + ".lit", lit) && lit.size() >= 8 && !memcmp(&lit[0], "QLIT", 4))
			{
				litRgb = &lit[8];
				litLen = lit.size() - 8;
			}
		}
		g_litFile = litRgb != nullptr;
		g_haveLight = lighting != nullptr || litRgb != nullptr;
		std::vector<bool> edgeUsed(edges.size(), false);
		const glm::vec3 sun = glm::normalize(glm::vec3(0.35f, 0.25f, 0.9f));

		for (const bface32 &bf : faces)
		{
			if (bf.numedges < 3 || bf.plane < 0 || bf.plane >= (int)planes.size() || bf.texinfo < 0 || bf.texinfo >= (int)texinfo.size())
				continue;
			const btexinfo &ti = texinfo[bf.texinfo];
			if (ti.miptex < 0 || ti.miptex >= (int)g_meshes.size())
				continue;
			Mesh &m = g_meshes[ti.miptex];
			if (m.name == "trigger" || m.name == "clip" || m.name == "origin" || m.name == "skip" || m.name == "hint")
				continue;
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
			std::vector<float> fs(pts.size()), ft(pts.size());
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
				const bool ok = bf.lightofs >= 0 && bf.styles[0] == 0 && lmw >= 1 && lmh >= 1 && lmw <= 130 && lmh <= 130 && m.name[0] != '{' && m.name[0] != '*' && m.name.compare(0, 3, "sky") != 0;
				const size_t n = (size_t)lmw * lmh;
				const bool inLit = litRgb && (size_t)bf.lightofs * 3 + n * 3 <= litLen;
				const bool inMono = !litRgb && lighting && (size_t)bf.lightofs + n <= (size_t)lightLen;
				if (ok && (inLit || inMono))
				{
					int pg, px, py;
					Place(lmw, lmh, pg, px, py);
					LmPage &page = g_pages[pg];
					for (int y = 0; y < lmh; y++)
						for (int x = 0; x < lmw; x++)
						{
							unsigned char *dst = &page.rgb[((size_t)(py + y) * LMSIZE + px + x) * 3];
							const size_t i = (size_t)y * lmw + x;
							if (inLit)
								memcpy(dst, litRgb + (size_t)bf.lightofs * 3 + i * 3, 3);
							else
								dst[0] = dst[1] = dst[2] = lighting[bf.lightofs + i];
						}
					lmPage = pg; lmx = px; lmy = py;
				}
			}
			for (size_t i = 1; i + 1 < pts.size(); i++)
			{
				const glm::vec3 *tri[3] = { &pts[0], &pts[i], &pts[i + 1] };
				for (const glm::vec3 *p : tri)
				{
					m.pos.insert(m.pos.end(), { p->x, p->y, p->z });
					const size_t vi = (size_t)(p - &pts[0]);
					const float s = fs[vi], t = ft[vi];
					m.uv.insert(m.uv.end(), { s / m.w, t / m.h });
					if (lmPage >= 0)
					{
						LmPage &pg = g_pages[lmPage];
						pg.pos.insert(pg.pos.end(), { p->x, p->y, p->z });
						pg.uv.insert(pg.uv.end(), { (lmx + (s - mins16s) / 16.0f + 0.5f) / LMSIZE, (lmy + (t - mins16t) / 16.0f + 0.5f) / LMSIZE });
					}
					m.col.insert(m.col.end(), { shade, shade, shade });
					g_mins = glm::min(g_mins, *p);
					g_maxs = glm::max(g_maxs, *p);
				}
			}
		}

		if (L[0].len > 0)
			ParseEntities((const char *)&d[L[0].ofs], (size_t)L[0].len);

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
				for (size_t i = 0; i < m.pix.size(); i++)
				{
					buf[i] = g_palette.ColorAsInt(m.pix[i]);
					color += g_palette.ColorAsVec3(m.pix[i]);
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
		if (!g_showModels || g_bBoxEntities || g_ents.empty() || !g_project.basePath.size())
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
			if (!e.hasOrg || e.cls.empty())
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
	void Open()
	{
		char file[MAX_PATH] = {};
		std::string dir = g_buildMapsDir.empty() ? g_project.mapPath : g_buildMapsDir;
		std::replace(dir.begin(), dir.end(), '/', '\\');
		while (dir.size() > 3 && dir.back() == '\\')
			dir.pop_back();
		OPENFILENAMEA ofn = {};
		ofn.lStructSize = sizeof(ofn);
		ofn.hwndOwner = g_hwndMain;
		ofn.lpstrFilter = "Quake BSP (*.bsp)\0*.bsp\0All Files (*.*)\0*.*\0";
		ofn.lpstrFile = file;
		ofn.nMaxFile = sizeof(file);
		ofn.lpstrInitialDir = dir.c_str();
		ofn.lpstrTitle = "Open BSP as Reference";
		ofn.Flags = OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST | OFN_LONGNAMES | OFN_EXPLORER | OFN_NOCHANGEDIR;
		if (!GetOpenFileNameA(&ofn))
			return;
		std::string why;
		if (!Load(file, why))
		{
			Log::Warning(("BSP reference: " + why + "\n").c_str());
			return;
		}
		char b[400];
		snprintf(b, sizeof(b), "BSP reference: %s - %d faces, %d textures, %d entities; bounds %g %g %g to %g %g %g (read-only; View > BSP Reference > Show / Hide)\n",
			file, g_numFaces, (int)g_meshes.size(), (int)g_ents.size(), g_mins.x, g_mins.y, g_mins.z, g_maxs.x, g_maxs.y, g_maxs.z);
		Log::Print(b);
		WndMain_UpdateWindows(W_SCENE);
	}

	void Close()
	{
		Free();
		WndMain_UpdateWindows(W_SCENE);
	}

	void Toggle()
	{
		g_visible = !g_visible;
		Log::Print(g_visible ? "BSP reference shown\n" : "BSP reference hidden\n");
		WndMain_UpdateWindows(W_SCENE);
	}

	void ToggleEnts()
	{
		g_showEnts = !g_showEnts;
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

	Ext::Reg r1({ "File", "Open...", nullptr, Open, nullptr, "BSP Reference" });
	Ext::Reg r2({ "File", "Close", nullptr, Close, nullptr, "BSP Reference" });
	Ext::Reg r3({ "View", "Show / Hide", nullptr, Toggle, nullptr, "BSP Reference", [] { return g_visible; } });
	Ext::Reg r6({ "View", "Lighting", nullptr, [] { g_lit = !g_lit; WndMain_UpdateWindows(W_SCENE); }, nullptr, "BSP Reference", [] { return g_lit; } });
	Ext::Reg r5({ "View", "Entities", nullptr, ToggleEnts, nullptr, "BSP Reference", [] { return g_showEnts; } });
	Ext::Reg r7({ "View", "Models", nullptr, [] { g_showModels = !g_showModels; WndMain_UpdateWindows(W_SCENE); }, nullptr, "BSP Reference", [] { return g_showModels; } });
	Ext::Reg r4({ "View", "List Entities to Console", nullptr, ListEntities, nullptr, "BSP Reference" });
}

bool BspView::Loaded() { return g_loaded; }
bool BspView::Visible()
{
	if (g_loaded && g_world != g_map.world)
		Free();	// File > New or another map was opened: the reference goes with the old map
	return g_loaded && g_visible;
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

	glPushAttrib(GL_ENABLE_BIT | GL_CURRENT_BIT | GL_COLOR_BUFFER_BIT | GL_LINE_BIT | GL_DEPTH_BUFFER_BIT | GL_POLYGON_BIT | GL_TEXTURE_BIT);
	glPushClientAttrib(GL_CLIENT_VERTEX_ARRAY_BIT);
	glDisable(GL_CULL_FACE);
	glDisable(GL_LIGHTING);
	glDisable(GL_FOG);
	glEnable(GL_DEPTH_TEST);
	glDepthFunc(GL_LEQUAL);
	glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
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
			glBlendFunc(GL_DST_COLOR, GL_SRC_COLOR);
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
				glDrawArrays(GL_TRIANGLES, 0, (GLsizei)(p.pos.size() / 3));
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
			if (m.pos.empty() || m.liquid != (pass == 1))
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
				t->glTex.Bind();
			else
				glBindTexture(GL_TEXTURE_2D, 0);
			if (pass == 1)
			{
				const std::string &n = m.name;
				const float a = n.compare(0, 5, "*lava") == 0 ? g_aLava : n.compare(0, 6, "*slime") == 0 ? g_aSlime : n.compare(0, 5, "*tele") == 0 ? g_aTele : g_aWater;
				glColor4f(1, 1, 1, a);
			}
			const float *uv = m.uv.data();
			if (m.liquid && t && Textures::animate)
			{	// the wobble the editor gives liquids
				m.wuv.resize(m.uv.size());
				for (size_t i = 0; i < m.pos.size() / 3; i++)
					Textures::WarpST(t, glm::vec3(m.pos[i * 3], m.pos[i * 3 + 1], m.pos[i * 3 + 2]), &m.uv[i * 2], &m.wuv[i * 2]);
				uv = m.wuv.data();
			}
			glVertexPointer(3, GL_FLOAT, 0, m.pos.data());
			glTexCoordPointer(2, GL_FLOAT, 0, uv);
			if (pass == 0 && !lm)
				glColorPointer(3, GL_FLOAT, 0, m.col.data());
			glDrawArrays(GL_TRIANGLES, 0, (GLsizei)(m.pos.size() / 3));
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

	DrawModels();
	glColor3f(1, 1, 1);
	glLineWidth(1.0f);
	for (const Ent &e : g_ents)
	{
		if (!g_showEnts || !e.hasOrg)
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
	glColor4f(0.35f, 0.6f, 0.95f, 0.7f);
	glEnableClientState(GL_VERTEX_ARRAY);
	glVertexPointer(3, GL_FLOAT, 0, g_lines.data());
	glDrawArrays(GL_LINES, 0, (GLsizei)(g_lines.size() / 3));
	glDisableClientState(GL_VERTEX_ARRAY);
	glBegin(GL_LINES);
	for (const Ent &e : g_ents)
	{
		if (!g_showEnts || !e.hasOrg)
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
