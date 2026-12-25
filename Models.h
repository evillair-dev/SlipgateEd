//==============================
//	Models.h
//	Quake .mdl and .bsp models for point entities in the camera view
//	(only brush.cpp includes this)
//==============================
#ifndef __MODELS_H__
#define __MODELS_H__

#include "palette.h"
#include "ModelSpecs.h"
#include <fstream>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace Models
{
	struct vert_t { float xyz[3], st[2]; };

	// triangles sharing one texture
	struct part_t {
		unsigned			tex = 0;	// 0: use the model's skin
		std::vector<vert_t>	verts;		// three per triangle
		std::vector<vec3>	normal;		// one per triangle, shaded when drawn
	};

	struct model_t {
		std::vector<part_t>	 parts;
		std::vector<unsigned> skins;	// GL texture names (.mdl)
	};

	// which model an entity class wears
	struct entry_t { const char *classname, *model; int frame, skin; };
	const entry_t table[] = {
		{ "monster_army", "soldier" }, { "monster_dog", "dog" }, { "monster_ogre", "ogre" },
		{ "monster_ogre_marksman", "ogre" }, { "monster_knight", "knight" },
		{ "monster_hell_knight", "hknight" }, { "monster_wizard", "wizard" },
		{ "monster_demon1", "demon" }, { "monster_shambler", "shambler" }, { "monster_zombie", "zombie" },
		{ "monster_enforcer", "enforcer" }, { "monster_shalrath", "shalrath" },
		{ "monster_tarbaby", "tarbaby" }, { "monster_fish", "fish" }, { "monster_boss", "boss" },
		{ "monster_oldone", "oldone" },
		{ "weapon_supershotgun", "g_shot" }, { "weapon_nailgun", "g_nail" },
		{ "weapon_supernailgun", "g_nail2" }, { "weapon_grenadelauncher", "g_rock" },
		{ "weapon_rocketlauncher", "g_rock2" }, { "weapon_lightning", "g_light" },
		{ "light_torch_small_walltorch", "flame" }, { "light_flame_large_yellow", "flame2", 1 },
		{ "light_flame_small_yellow", "flame2" }, { "light_flame_small_white", "flame2" },
		{ "info_player_start", "player" }, { "info_player_start2", "player" },
		{ "info_player_deathmatch", "player" }, { "info_player_coop", "player" },
		{ "info_teleport_destination", "player" }, { "misc_teleporter_dest", "player" },	// drawn as a purple ghost, see Brush::Draw
		{ "item_armor1", "armor" }, { "item_armor2", "armor", 0, 1 }, { "item_armorInv", "armor", 0, 2 },
		{ "item_key1", "s_key" }, { "item_key2", "g_key" }, { "item_sigil", "end1" },
		{ "item_health", "maps/b_bh25.bsp" }, { "item_shells", "maps/b_shell0.bsp" },
		{ "item_spikes", "maps/b_nail0.bsp" }, { "item_rockets", "maps/b_rock0.bsp" },
		{ "item_cells", "maps/b_batt0.bsp" }, { "misc_explobox", "maps/b_explob.bsp" },
		{ "misc_explobox2", "maps/b_exbox2.bsp" }, { "misc_teleporttrain", "teleport" },
		{ "misc_fireball", "lavaball" },
		{ "item_artifact_invulnerability", "invulner" }, { "item_artifact_envirosuit", "suit" },
		{ "item_artifact_invisibility", "invisibl" }, { "item_artifact_super_damage", "quaddama" },
	};

	// reads little-endian data, never past the end
	struct reader_t {
		const std::vector<char> &data;
		size_t pos = 0;
		bool ok = true;
		const unsigned char *Take(size_t n)
		{
			if (!ok || n > data.size() - pos) { ok = false; return nullptr; }
			const unsigned char *p = (const unsigned char*)data.data() + pos;
			pos += n;
			return p;
		}
		int Int() { int v = 0; const unsigned char *p = Take(4); if (p) memcpy(&v, p, 4); return v; }
		float Float() { float v = 0; const unsigned char *p = Take(4); if (p) memcpy(&v, p, 4); return v; }
	};

	inline bool ReadBlock(std::ifstream &f, size_t pos, size_t len, std::vector<char> &out)
	{
		if (len > (32u << 20)) return false;
		out.resize(len);
		f.clear();
		f.seekg((std::streamoff)pos);
		f.read(out.data(), (std::streamsize)len);
		return (size_t)f.gcount() == len;
	}

	// a loose file wins over the paks, and later paks win over earlier ones
	inline bool ReadGameDir(const std::string &base, const std::string &name, std::vector<char> &out)
	{
		std::ifstream loose(base + "/" + name, std::ios::binary | std::ios::ate);
		if (loose)
			return ReadBlock(loose, 0, (size_t)loose.tellg(), out);

		for (int i = 9; i >= 0; i--)
		{
			std::ifstream pak(base + "/pak" + std::to_string(i) + ".pak", std::ios::binary);
			std::vector<char> head, dir;
			if (!pak || !ReadBlock(pak, 0, 12, head) || memcmp(head.data(), "PACK", 4))
				continue;
			int ofs, len;
			memcpy(&ofs, &head[4], 4);
			memcpy(&len, &head[8], 4);
			if (!ReadBlock(pak, ofs, len, dir))
				continue;
			for (size_t e = 0; e + 64 <= dir.size(); e += 64)
			{
				if (_strnicmp(&dir[e], name.c_str(), 56))
					continue;
				int pos, size;
				memcpy(&pos, &dir[e + 56], 4);
				memcpy(&size, &dir[e + 60], 4);
				return ReadBlock(pak, pos, size, out);
			}
		}
		return false;
	}

	// the mod's folder first, then Quake's own id1 beside it (a mod only holds what it changes)
	inline bool ReadGameFile(const std::string &base, const std::string &name, std::vector<char> &out)
	{
		if (ReadGameDir(base, name, out))
			return true;
		std::string b = base;
		while (!b.empty() && (b.back() == '/' || b.back() == '\\'))
			b.pop_back();
		size_t p = b.find_last_of("/\\");
		if (p == std::string::npos || !_stricmp(b.c_str() + p + 1, "id1"))
			return false;
		return ReadGameDir(b.substr(0, p) + "/id1", name, out);
	}

	inline unsigned MakeSkin(const unsigned char *pixels, int w, int h)
	{
		std::vector<unsigned> rgba(w * h);
		for (int i = 0; i < w * h; i++)
			rgba[i] = g_palette.ColorAsInt(pixels[i]);
		unsigned tex;
		glGenTextures(1, &tex);
		glBindTexture(GL_TEXTURE_2D, tex);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
		return tex;
	}

	// add a triangle, with a little fixed lighting so the shape reads
	inline void AddTriangle(part_t &part, const vert_t *tv)
	{
		vec3 a(tv[0].xyz[0], tv[0].xyz[1], tv[0].xyz[2]);
		vec3 b(tv[1].xyz[0], tv[1].xyz[1], tv[1].xyz[2]);
		vec3 c(tv[2].xyz[0], tv[2].xyz[1], tv[2].xyz[2]);
		vec3 n = glm::cross(c - a, b - a);
		float len = glm::length(n);
		part.normal.push_back(len > 0 ? n / len : vec3(0, 0, 1));
		part.verts.insert(part.verts.end(), tv, tv + 3);
	}

	// the small brush models used for ammo, health and exploding boxes
	inline std::unique_ptr<model_t> ParseBsp(const std::vector<char> &data)
	{
		reader_t r{ data };
		if (r.Int() != 29)
			return nullptr;
		int ofs[15], len[15];
		for (int i = 0; i < 15; i++)
		{
			ofs[i] = r.Int();
			len[i] = r.Int();
			if (!r.ok || ofs[i] < 0 || len[i] < 0 || (size_t)ofs[i] + len[i] > data.size())
				return nullptr;
		}
		enum { MIPTEX = 2, VERTS = 3, TEXINFO = 6, FACES = 7, EDGES = 12, SURFEDGES = 13 };

		struct texinfo_t { float vec[2][4]; int miptex, flags; };
		struct face_t { short plane, side; int firstedge; short numedges, texinfo; unsigned char styles[4]; int light; };
		struct edge_t { unsigned short v[2]; };
		auto count = [&](int lump, size_t size) { return (int)(len[lump] / size); };
		auto read = [&](int lump, int index, void *out, size_t size) {
			if (index < 0 || index >= count(lump, size)) return false;
			memcpy(out, &data[ofs[lump] + index * size], size);
			return true;
		};

		std::unique_ptr<model_t> m(new model_t);
		std::vector<int> widths, heights;

		// one part per texture
		int numTex = 0;
		if (!read(MIPTEX, 0, &numTex, 4) || numTex < 1 || numTex > 64)
			return nullptr;
		for (int t = 0; t < numTex; t++)
		{
			int at = -1;
			char head[24] = {};
			int w = 0, h = 0, pixels = 0;
			if (read(MIPTEX, t + 1, &at, 4) && at >= 0 && (size_t)at + 40 <= (size_t)len[MIPTEX])
			{
				size_t base = (size_t)ofs[MIPTEX] + at;
				memcpy(&w, &data[base + 16], 4);
				memcpy(&h, &data[base + 20], 4);
				memcpy(&pixels, &data[base + 24], 4);
				if (w < 1 || h < 1 || w > 1024 || h > 1024 || pixels < 0 || base + pixels + (size_t)w * h > data.size())
					w = h = 0;
				m->parts.emplace_back();
				if (w)
					m->parts.back().tex = MakeSkin((const unsigned char*)&data[base + pixels], w, h);
			}
			else
				m->parts.emplace_back();
			widths.push_back(w ? w : 64);
			heights.push_back(h ? h : 64);
		}

		for (int f = 0; f < count(FACES, sizeof(face_t)); f++)
		{
			face_t face;
			texinfo_t ti;
			if (!read(FACES, f, &face, sizeof(face)) || !read(TEXINFO, face.texinfo, &ti, sizeof(ti)) ||
				ti.miptex < 0 || ti.miptex >= numTex || face.numedges < 3 || face.numedges > 64)
				return nullptr;

			std::vector<vert_t> poly(face.numedges);
			for (int i = 0; i < face.numedges; i++)
			{
				int se;
				edge_t edge;
				if (!read(SURFEDGES, face.firstedge + i, &se, 4) || !read(EDGES, se < 0 ? -se : se, &edge, sizeof(edge))
					|| !read(VERTS, edge.v[se < 0 ? 1 : 0], poly[i].xyz, 12))
					return nullptr;
				for (int k = 0; k < 2; k++)
				{
					float v = poly[i].xyz[0] * ti.vec[k][0] + poly[i].xyz[1] * ti.vec[k][1]
						+ poly[i].xyz[2] * ti.vec[k][2] + ti.vec[k][3];
					poly[i].st[k] = v / (k ? heights[ti.miptex] : widths[ti.miptex]);
				}
			}
			for (int i = 2; i < face.numedges; i++)
			{
				vert_t tri[3] = { poly[0], poly[i - 1], poly[i] };
				AddTriangle(m->parts[ti.miptex], tri);
			}
		}
		return m;
	}

	inline std::unique_ptr<model_t> Parse(const std::vector<char> &data, int wantFrame)
	{
		reader_t r{ data };
		const unsigned char *ident = r.Take(4);
		if (!ident || memcmp(ident, "IDPO", 4) || r.Int() != 6)
			return nullptr;

		float scale[3], translate[3];
		for (float &v : scale) v = r.Float();
		for (float &v : translate) v = r.Float();
		r.Take(16);		// radius, eye position
		int numSkins = r.Int(), w = r.Int(), h = r.Int();
		int numVerts = r.Int(), numTris = r.Int(), numFrames = r.Int();
		r.Take(12);		// synctype, flags, size
		if (!r.ok || numSkins < 1 || numSkins > 64 || w < 1 || w > 4096 || h < 1 || h > 4096 ||
			numVerts < 1 || numVerts > 65536 || numTris < 1 || numTris > 65536 || numFrames < 1)
			return nullptr;

		std::unique_ptr<model_t> m(new model_t);
		m->parts.emplace_back();
		for (int s = 0; s < numSkins && r.ok; s++)
		{
			int count = 1;
			if (r.Int())	// animated skin group, use its first
			{
				count = r.Int();
				if (count < 1 || count > 64) return nullptr;
				r.Take(count * 4);
			}
			const unsigned char *pixels = r.Take((size_t)w * h * count);
			if (pixels)
				m->skins.push_back(MakeSkin(pixels, w, h));
		}

		struct st_t { int seam, s, t; };
		struct tri_t { int front, v[3]; };
		const st_t *st = (const st_t*)r.Take(numVerts * sizeof(st_t));
		const tri_t *tris = (const tri_t*)r.Take(numTris * sizeof(tri_t));

		const unsigned char *frame = nullptr;
		for (int f = 0; f < numFrames && r.ok && f <= wantFrame; f++)
		{
			int count = 1;
			if (r.Int())	// frame group, use its first
			{
				count = r.Int();
				if (count < 1 || count > 256) return nullptr;
				r.Take(8 + count * 4);
			}
			for (int k = 0; k < count; k++)
			{
				r.Take(24);		// bounds, name
				const unsigned char *v = r.Take(numVerts * 4);
				if (k == 0 && v)
					frame = v;
			}
		}
		if (!r.ok || !frame || !st || !tris)
			return nullptr;

		for (int t = 0; t < numTris; t++)
		{
			vert_t tv[3];
			for (int k = 0; k < 3; k++)
			{
				int i;
				memcpy(&i, &tris[t].v[k], 4);
				if (i < 0 || i >= numVerts)
					return nullptr;
				for (int a = 0; a < 3; a++)
					tv[k].xyz[a] = frame[i * 4 + a] * scale[a] + translate[a];
				st_t s;
				memcpy(&s, &st[i], sizeof(s));
				int front;
				memcpy(&front, &tris[t].front, 4);
				if (!front && s.seam)
					s.s += w / 2;
				tv[k].st[0] = (s.s + 0.5f) / w;
				tv[k].st[1] = (s.t + 0.5f) / h;
			}
			AddTriangle(m->parts[0], tv);
		}
		return m;
	}

	// returns false if there's no model, so the caller draws the box instead
	inline float alpha = 1.0f;	// below 1 the next Draw is see-through (the caller turns blending on)
	inline float dim = 1.0f;	// below 1 darkens the next draws (frozen layers)
	inline float rim = 0;		// above 0: ghost look, a soft glow on the edges turned away from the eye (untextured, unflat draws)
	inline vec3 rimCol(1.0f);
	inline vec3 eye(0.0f);		// the camera, set once a frame
	inline bool flat = false;	// true: no skin, no colour of its own (the caller's glColor), for the selection tint pass

	// the file a class wears, with its frame and skin; false if it has none
	inline bool Resolve(const std::string &classname, int spawnflags, int worldtype, std::string &name, int &frame, int &skin)
	{
		// the entity definitions' own model(), when the class has one
		if (const ModelSpecs::Spec *spec = ModelSpecs::Find(classname))
		{
			const ModelSpecs::Rule *picked = ModelSpecs::Pick(*spec, spawnflags);
			if (!picked)
				return false;
			const ModelSpecs::Rule rule = ModelSpecs::Eval(*picked);	// key references filled in
			if (rule.path.size() < 5)
				return false;
			name = rule.path;
			for (char &c : name)
				if (c == '\\') c = '/';
			frame = rule.frame;
			skin = rule.skin;
			std::string ext = name.substr(name.size() - 4);
			if (ext != ".mdl" && ext != ".bsp")
				return false;	// sprites and the like aren't drawn
			// the keys come in a set per world type
			if (classname.compare(0, 8, "item_key") == 0 && name.compare(0, 8, "progs/w_") == 0)
				name = std::string("progs/") + (worldtype == 1 ? "m_" : worldtype == 2 ? "b_" : "w_") + name.substr(8);
			return true;
		}

		const entry_t *entry = nullptr;
		for (const entry_t &e : table)
			if (classname == e.classname)
				entry = &e;
		if (!entry)
			return false;

		name = entry->model;
		frame = entry->frame;
		skin = entry->skin;

		// variants chosen by spawnflags or the map's worldtype
		if (classname == "item_health")
		{
			if (spawnflags & 1) name = "maps/b_bh10.bsp";
			if (spawnflags & 2) name = "maps/b_bh100.bsp";
		}
		else if (classname == "item_shells" || classname == "item_spikes" ||
				classname == "item_rockets" || classname == "item_cells")
		{
			if (spawnflags & 1) name[name.size() - 5] = '1';	// the big box
		}
		else if (classname == "item_key1" || classname == "item_key2")
			name = std::string(worldtype == 1 ? "m_" : worldtype == 2 ? "b_" : "w_") + name;
		else if (classname == "item_sigil")
			name = (spawnflags & 8) ? "end4" : (spawnflags & 4) ? "end3" : (spawnflags & 2) ? "end2" : "end1";
		else if (classname == "monster_zombie" && (spawnflags & 1))
			frame = 192;	// crucified

		if (name.find('/') == std::string::npos)
			name = "progs/" + name + ".mdl";
		return true;
	}

	// colour of one triangle with the rim glow mixed in: n and centre in world space
	inline vec3 Rimmed(const vec3 &col, const vec3 &n, const vec3 &centre)
	{
		vec3 v = eye - centre;
		const float l = glm::length(v);
		if (l < 0.001f)
			return col;
		const float f = 1.0f - fabsf(glm::dot(n, v / l));
		const float r = std::min(1.0f, f * f * f * rim);
		return col * (1.0f - r) + rimCol * r;
	}

	// a file that couldn't be read (missing, or held by another program) is looked for again
	// a few times, 5 seconds apart, before it's given up on for this session
	struct miss_t { int tries = 0; DWORD at = 0; };
	const int maxTries = 4;
	inline bool RetryDue(const miss_t &m) { return m.tries < maxTries && GetTickCount() - m.at > 5000; }
	inline void Missed(miss_t &m) { m.tries++; m.at = GetTickCount(); }

	// the loaded model, cached (a file that isn't a usable model is only tried once)
	inline const model_t *Get(const std::string &base, const std::string &name, int frame, bool bsp)
	{
		static std::map<std::string, std::unique_ptr<model_t>> cache;
		static std::map<std::string, miss_t> misses;
		std::string key = base + "|" + name + "|" + std::to_string(frame);
		auto it = cache.find(key);
		if (it != cache.end() && !it->second)
		{
			auto miss = misses.find(key);
			if (miss != misses.end() && RetryDue(miss->second))
			{
				cache.erase(it);
				it = cache.end();
			}
		}
		if (it == cache.end())
		{
			std::vector<char> data;
			std::unique_ptr<model_t> m;
			bool first = misses.find(key) == misses.end();
			if (ReadGameFile(base, name, data))
			{
				m = bsp ? ParseBsp(data) : Parse(data, frame);
				misses.erase(key);
			}
			else
				Missed(misses[key]);
			if (!m && first)
				Log::Warning(_S("Couldn't load %s from %s\n") << name << base);
			it = cache.emplace(key, std::move(m)).first;
		}
		return it->second.get();
	}

	// lowest point of an entity's model relative to its origin; false if it has none
	inline bool BottomZ(const std::string &base, const std::string &classname, int spawnflags, int worldtype, float &bot)
	{
		std::string name;
		int frame, skin;
		if (!Resolve(classname, spawnflags, worldtype, name, frame, skin) || name.size() < 4)
			return false;
		const model_t *m = Get(base, name, frame, name.compare(name.size() - 4, 4, ".bsp") == 0);
		if (!m)
			return false;
		bool any = false;
		for (const part_t &part : m->parts)
			for (const vert_t &v : part.verts)
				if (!any || v.xyz[2] < bot)
				{
					bot = v.xyz[2];
					any = true;
				}
		return any;
	}

	// lowest point of an entity's model relative to its origin; false if it has none
	inline bool BotZ(const std::string &base, const std::string &classname, int spawnflags, int worldtype, float &bot)
	{
		std::string name;
		int frame, skin;
		if (!Resolve(classname, spawnflags, worldtype, name, frame, skin) || name.size() < 4)
			return false;
		const model_t *m = Get(base, name, frame, name.compare(name.size() - 4, 4, ".bsp") == 0);
		if (!m)
			return false;
		bool any = false;
		for (const part_t &part : m->parts)
			for (const vert_t &v : part.verts)
				if (!any || v.xyz[2] < bot)
				{
					bot = v.xyz[2];
					any = true;
				}
		return any;
	}

	// does the entity's model turn in game? the .mdl header's EF_ROTATE flag (weapons, keys, powerups and so on)
	inline bool Spins(const std::string &base, const std::string &classname, int spawnflags, int worldtype)
	{
		std::string name;
		int frame, skin;
		if (!Resolve(classname, spawnflags, worldtype, name, frame, skin) || name.size() < 5 || name.compare(name.size() - 4, 4, ".mdl"))
			return false;
		static std::map<std::string, bool> cache;
		const std::string key = base + "|" + name;
		auto it = cache.find(key);
		if (it == cache.end())
		{
			bool spin = false;
			std::vector<char> data;
			if (ReadGameFile(base, name, data) && data.size() > 80 && !memcmp(data.data(), "IDPO", 4))
			{
				int flags;
				memcpy(&flags, &data[76], 4);	// after synctype
				spin = (flags & 8) != 0;	// EF_ROTATE
			}
			it = cache.emplace(key, spin).first;
		}
		return it->second;
	}

	// highest point of an entity's model above its origin; false if it has none
	inline bool TopZ(const std::string &base, const std::string &classname, int spawnflags, int worldtype, float &top)
	{
		std::string name;
		int frame, skin;
		if (!Resolve(classname, spawnflags, worldtype, name, frame, skin) || name.size() < 4)
			return false;
		const model_t *m = Get(base, name, frame, name.compare(name.size() - 4, 4, ".bsp") == 0);
		if (!m)
			return false;
		bool any = false;
		for (const part_t &part : m->parts)
			for (const vert_t &v : part.verts)
			{
				if (!any || v.xyz[2] > top)
					top = v.xyz[2];
				any = true;
			}
		return any;
	}

	inline bool Draw(const std::string &base, const std::string &classname, int spawnflags, int worldtype,
		const vec3 origin, float angle, const vec3 flatColor, bool textured)
	{
		std::string name;
		int frame, skin;
		if (!Resolve(classname, spawnflags, worldtype, name, frame, skin))
			return false;
		bool bsp = name.compare(name.size() - 4, 4, ".bsp") == 0;

		const model_t *m = Get(base, name, frame, bsp);
		if (!m)
			return false;

		// transformed here, as callers don't agree on the current matrix mode
		float s = sinf(angle * 3.14159265f / 180), c = cosf(angle * 3.14159265f / 180);
		for (const part_t &part : m->parts)
		{
			unsigned tex = part.tex;
			if (!tex && !m->skins.empty())
				tex = m->skins[skin < (int)m->skins.size() ? skin : 0];
			bool skinned = textured && tex && !flat;
			if (skinned)
			{
				glEnable(GL_TEXTURE_2D);
				glBindTexture(GL_TEXTURE_2D, tex);
			}
			else
				glDisable(GL_TEXTURE_2D);

			glBegin(GL_TRIANGLES);
			float light = 1;
			vec3 triCol(1.0f);
			for (size_t i = 0; i < part.verts.size(); i++)
			{
				const vert_t &v = part.verts[i];
				if (i % 3 == 0)
				{	// the same fake lighting as brush faces, turned with the model
					const vec3 &n = part.normal[i / 3];
					light = FakeShade(vec3(n.x * c - n.y * s, n.x * s + n.y * c, n.z)) * dim;
				}
				if (i % 3 == 0 && rim > 0 && !flat && !skinned)
				{
					const vec3 &n = part.normal[i / 3];
					vec3 ctr(0.0f);
					for (int k = 0; k < 3; k++)
					{
						const vert_t &w = part.verts[i + k];
						ctr += vec3(origin.x + w.xyz[0] * c - w.xyz[1] * s, origin.y + w.xyz[0] * s + w.xyz[1] * c, origin.z + w.xyz[2]);
					}
					triCol = Rimmed(flatColor * light, vec3(n.x * c - n.y * s, n.x * s + n.y * c, n.z), ctr / 3.0f);
				}
				if (flat)
					;	// the caller's colour
				else if (skinned)
					glColor4f(light, light, light, alpha);
				else if (rim > 0)
					glColor4f(triCol.x, triCol.y, triCol.z, alpha);
				else
					glColor4f(flatColor.x * light, flatColor.y * light, flatColor.z * light, alpha);
				glTexCoord2fv(v.st);
				glVertex3f(origin.x + v.xyz[0] * c - v.xyz[1] * s,
					origin.y + v.xyz[0] * s + v.xyz[1] * c,
					origin.z + v.xyz[2]);
			}
			glEnd();
		}
		return true;
	}

	//	ANIMATION (the Entities tab preview): every frame of an .mdl, played back

	struct anim_t { std::string name; int first, count; };

	struct animModel_t {
		int numVerts = 0, w = 1, h = 1;
		std::vector<int> tris;			// three vertex indices each
		std::vector<float> st;			// per triangle corner: s, t
		std::vector<std::vector<float>> frames;	// per frame: xyz for each vertex
		std::vector<anim_t> anims;		// frames grouped by name: stand1..stand9 is "stand"
		unsigned skin = 0;
	};

	inline std::unique_ptr<animModel_t> ParseAnim(const std::vector<char> &data, int skinIndex, bool namesOnly = false)
	{
		reader_t r{ data };
		const unsigned char *ident = r.Take(4);
		if (!ident || memcmp(ident, "IDPO", 4) || r.Int() != 6)
			return nullptr;
		float scale[3], translate[3];
		for (float &v : scale) v = r.Float();
		for (float &v : translate) v = r.Float();
		r.Take(16);
		int numSkins = r.Int(), w = r.Int(), h = r.Int();
		int numVerts = r.Int(), numTris = r.Int(), numFrames = r.Int();
		r.Take(12);
		if (!r.ok || numSkins < 1 || numSkins > 64 || w < 1 || w > 4096 || h < 1 || h > 4096 ||
			numVerts < 1 || numVerts > 65536 || numTris < 1 || numTris > 65536 || numFrames < 1 || numFrames > 2048)
			return nullptr;

		std::unique_ptr<animModel_t> m(new animModel_t);
		m->numVerts = numVerts;
		m->w = w;
		m->h = h;
		for (int s = 0; s < numSkins && r.ok; s++)
		{
			int count = 1;
			if (r.Int())
			{
				count = r.Int();
				if (count < 1 || count > 64) return nullptr;
				r.Take(count * 4);
			}
			const unsigned char *pixels = r.Take((size_t)w * h * count);
			if (!namesOnly && pixels && (s == skinIndex || (s == 0 && !m->skin)))
			{
				if (m->skin) glDeleteTextures(1, &m->skin);
				m->skin = MakeSkin(pixels, w, h);
			}
		}
		struct st_t { int seam, s, t; };
		struct tri_t { int front, v[3]; };
		const st_t *st = (const st_t*)r.Take(numVerts * sizeof(st_t));
		const tri_t *tris = (const tri_t*)r.Take(numTris * sizeof(tri_t));
		if (!st || !tris)
			return nullptr;
		for (int t = 0; t < numTris; t++)
		{
			tri_t tr;
			memcpy(&tr, &tris[t], sizeof(tr));
			for (int k = 0; k < 3; k++)
			{
				int i = tr.v[k];
				if (i < 0 || i >= numVerts)
					return nullptr;
				st_t s;
				memcpy(&s, &st[i], sizeof(s));
				if (!tr.front && s.seam)
					s.s += w / 2;
				m->tris.push_back(i);
				m->st.push_back((s.s + 0.5f) / w);
				m->st.push_back((s.t + 0.5f) / h);
			}
		}

		std::vector<std::string> names;
		for (int f = 0; f < numFrames && r.ok; f++)
		{
			int count = 1;
			if (r.Int())	// a frame group: each of its frames plays in turn
			{
				count = r.Int();
				if (count < 1 || count > 256) return nullptr;
				r.Take(8 + count * 4);
			}
			for (int k = 0; k < count; k++)
			{
				const unsigned char *head = r.Take(24);	// bounds, name
				const unsigned char *v = r.Take(numVerts * 4);
				if (!head || !v)
					break;
				char nm[17] = {};
				memcpy(nm, head + 8, 16);
				std::vector<float> xyz(numVerts * 3);
				for (int i = 0; i < numVerts; i++)
					for (int a = 0; a < 3; a++)
						xyz[i * 3 + a] = v[i * 4 + a] * scale[a] + translate[a];
				m->frames.push_back(std::move(xyz));
				names.push_back(nm);
			}
		}
		if (m->frames.empty())
			return nullptr;

		// group by name without its trailing number
		for (int f = 0; f < (int)names.size(); f++)
		{
			std::string n = names[f];
			while (!n.empty() && isdigit((unsigned char)n.back()))
				n.pop_back();
			if (n.empty())
				n = "frames";
			if (!m->anims.empty() && m->anims.back().name == n && m->anims.back().first + m->anims.back().count == f)
				m->anims.back().count++;
			else
				m->anims.push_back({ n, f, 1 });
		}
		return m;
	}

	// the class's model with every frame, or null (no model, or a .bsp box)
	inline const animModel_t *LoadAnim(const std::string &base, const std::string &classname, int worldtype)
	{
		std::string name;
		int frame, skin;
		if (!Resolve(classname, 0, worldtype, name, frame, skin) || name.compare(name.size() - 4, 4, ".mdl"))
			return nullptr;
		if (frame > 0)
			return nullptr;	// the definitions pick a still frame (a corpse): not animated
		static std::map<std::string, std::unique_ptr<animModel_t>> cache;
		static std::map<std::string, miss_t> misses;
		std::string key = base + "|" + name + "|" + std::to_string(skin);
		auto it = cache.find(key);
		if (it != cache.end() && !it->second)
		{
			auto miss = misses.find(key);
			if (miss != misses.end() && RetryDue(miss->second))
			{
				cache.erase(it);
				it = cache.end();
			}
		}
		if (it == cache.end())
		{
			std::vector<char> data;
			std::unique_ptr<animModel_t> m;
			if (ReadGameFile(base, name, data))
			{
				m = ParseAnim(data, skin);
				misses.erase(key);
			}
			else
				Missed(misses[key]);
			it = cache.emplace(key, std::move(m)).first;
		}
		return it->second.get();
	}

	// the animation names of a class's model (no GL), for the Prefs list
	inline std::vector<std::string> AnimNames(const std::string &base, const std::string &classname, int worldtype)
	{
		std::vector<std::string> out;
		std::string name;
		int frame, skin;
		std::vector<char> data;
		if (Resolve(classname, 0, worldtype, name, frame, skin) && name.size() > 4 && !name.compare(name.size() - 4, 4, ".mdl") &&
			ReadGameFile(base, name, data))
			if (std::unique_ptr<animModel_t> m = ParseAnim(data, 0, true))
				for (const anim_t &a : m->anims)
					out.push_back(a.name);
		return out;
	}

	// frame a blended toward frame b by t, at the origin, unturned
	inline void DrawAnim(const animModel_t &m, int a, int b, float t, const vec3 flatColor, bool textured,
		const vec3 origin = vec3(0), float angle = 0)
	{
		// moved and turned here, as callers don't agree on the current matrix mode
		const float sn = sinf(angle * 3.14159265f / 180), cs = cosf(angle * 3.14159265f / 180);
		a = a < 0 ? 0 : a % (int)m.frames.size();
		b = b < 0 ? 0 : b % (int)m.frames.size();
		const std::vector<float> &fa = m.frames[a], &fb = m.frames[b];
		bool skinned = textured && m.skin && !flat;
		if (skinned)
		{
			glEnable(GL_TEXTURE_2D);
			glBindTexture(GL_TEXTURE_2D, m.skin);
		}
		else
			glDisable(GL_TEXTURE_2D);
		glBegin(GL_TRIANGLES);
		for (size_t c = 0; c + 2 < m.tris.size(); c += 3)
		{
			vec3 p[3];
			for (int k = 0; k < 3; k++)
			{
				int i = m.tris[c + k] * 3;
				p[k] = vec3(fa[i] + (fb[i] - fa[i]) * t, fa[i + 1] + (fb[i + 1] - fa[i + 1]) * t, fa[i + 2] + (fb[i + 2] - fa[i + 2]) * t);
			}
			vec3 n = glm::cross(p[2] - p[0], p[1] - p[0]);
			float len = glm::length(n);
			vec3 nn = len > 0 ? n / len : vec3(0, 0, 1);
			float light = FakeShade(vec3(nn.x * cs - nn.y * sn, nn.x * sn + nn.y * cs, nn.z)) * dim;
			if (flat)
				;	// the caller's colour
			else if (skinned)
				glColor3f(light, light, light);
			else if (rim > 0)
			{
				const vec3 ctr = origin + vec3(((p[0] + p[1] + p[2]) / 3.0f).x * cs - ((p[0] + p[1] + p[2]) / 3.0f).y * sn,
					((p[0] + p[1] + p[2]) / 3.0f).x * sn + ((p[0] + p[1] + p[2]) / 3.0f).y * cs, ((p[0] + p[1] + p[2]) / 3.0f).z);
				const vec3 rc = Rimmed(flatColor * light, vec3(nn.x * cs - nn.y * sn, nn.x * sn + nn.y * cs, nn.z), ctr);
				glColor3f(rc.x, rc.y, rc.z);
			}
			else
				glColor3f(flatColor.x * light, flatColor.y * light, flatColor.z * light);
			for (int k = 0; k < 3; k++)
			{
				glTexCoord2fv(&m.st[(c + k) * 2]);
				glVertex3f(origin.x + p[k].x * cs - p[k].y * sn, origin.y + p[k].x * sn + p[k].y * cs, origin.z + p[k].z);
			}
		}
		glEnd();
	}

}

#endif
