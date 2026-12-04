//==============================
//	Models.h
//	Quake .mdl models for point entities in the camera view
//	(only brush.cpp includes this)
//==============================
#ifndef __MODELS_H__
#define __MODELS_H__

#include "palette.h"
#include <fstream>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace Models
{
	struct vert_t { float xyz[3], st[2]; };

	struct model_t {
		std::vector<vert_t>	verts;		// three per triangle
		std::vector<float>	shade;		// one per triangle
		std::vector<unsigned> skins;	// GL texture names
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
		{ "item_armor1", "armor" }, { "item_armor2", "armor", 0, 1 }, { "item_armorInv", "armor", 0, 2 },
		{ "item_key1", "w_s_key" }, { "item_key2", "w_g_key" },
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
	inline bool ReadGameFile(const std::string &base, const std::string &name, std::vector<char> &out)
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
			// a little fixed lighting so the shape reads
			vec3 a(tv[0].xyz[0], tv[0].xyz[1], tv[0].xyz[2]);
			vec3 b(tv[1].xyz[0], tv[1].xyz[1], tv[1].xyz[2]);
			vec3 c(tv[2].xyz[0], tv[2].xyz[1], tv[2].xyz[2]);
			vec3 n = glm::cross(c - a, b - a);
			float len = glm::length(n);
			float light = len > 0 ? glm::dot(n / len, glm::normalize(vec3(0.4f, 0.3f, 0.85f))) : 0;
			m->shade.push_back(0.78f + 0.22f * light);
			m->verts.insert(m->verts.end(), tv, tv + 3);
		}
		return m;
	}

	// returns false if there's no model, so the caller draws the box instead
	inline bool Draw(const std::string &base, const std::string &classname, const vec3 origin,
		float angle, const vec3 flatColor, bool textured)
	{
		const entry_t *entry = nullptr;
		for (const entry_t &e : table)
			if (classname == e.classname)
				entry = &e;
		if (!entry)
			return false;

		// failures are cached too, so a missing file is only looked for once
		static std::map<std::string, std::unique_ptr<model_t>> cache;
		std::string key = base + "|" + entry->model + "|" + std::to_string(entry->frame);
		auto it = cache.find(key);
		if (it == cache.end())
		{
			std::string name = std::string("progs/") + entry->model + ".mdl";
			std::vector<char> data;
			std::unique_ptr<model_t> m;
			if (ReadGameFile(base, name, data))
				m = Parse(data, entry->frame);
			if (!m)
				Log::Warning(_S("Couldn't load %s from %s\n") << name << base);
			it = cache.emplace(key, std::move(m)).first;
		}
		const model_t *m = it->second.get();
		if (!m)
			return false;

		bool skinned = textured && !m->skins.empty();
		if (skinned)
		{
			glEnable(GL_TEXTURE_2D);
			glBindTexture(GL_TEXTURE_2D, m->skins[entry->skin < (int)m->skins.size() ? entry->skin : 0]);
		}
		else
			glDisable(GL_TEXTURE_2D);

		// transformed here, as callers don't agree on the current matrix mode
		float s = sinf(angle * 3.14159265f / 180), c = cosf(angle * 3.14159265f / 180);
		glBegin(GL_TRIANGLES);
		for (size_t i = 0; i < m->verts.size(); i++)
		{
			const vert_t &v = m->verts[i];
			float light = m->shade[i / 3];
			if (skinned)
				glColor3f(light, light, light);
			else
				glColor3f(flatColor.x * light, flatColor.y * light, flatColor.z * light);
			glTexCoord2fv(v.st);
			glVertex3f(origin.x + v.xyz[0] * c - v.xyz[1] * s,
				origin.y + v.xyz[0] * s + v.xyz[1] * c,
				origin.z + v.xyz[2]);
		}
		glEnd();
		return true;
	}
}

#endif
