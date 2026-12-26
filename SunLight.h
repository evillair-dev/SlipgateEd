//==============================
//	SunLight.h
//	the light that comes in through the sky, for the Live Lighting: _sunlight (one direction) and the
//	domes _sunlight2 (sky above) and _sunlight3 (from below), as ericw-tools' light.exe adds them.
//	a point gets it when nothing but a sky face stands in that direction (or nothing at all: a map
//	that isn't closed yet). Every direction keeps its own grid of the brushes as seen from there,
//	so a ray only tests the few that can be in its way
//==============================
#pragma once

#include <glm/glm.hpp>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <unordered_map>
#include <vector>

namespace SunLight
{
	struct Plane { glm::vec3 n; float dist; bool sky; };
	struct Solid { glm::vec3 mins, maxs; std::vector<Plane> planes; };
	struct Sun { glm::vec3 toSun, color; float light; };

	class Tracer
	{
	public:
		std::vector<Sun> suns;

		void Clear() { suns.clear(); solids.clear(); grids.clear(); cache.clear(); }

		// one light per direction, spread over the half sphere the way light.exe does it (it uses 65)
		void AddDome(const glm::vec3 &color, float light, bool below, int elevations)
		{
			const int around = elevations * 4, count = elevations * around + 1;
			const float z = below ? -1.0f : 1.0f, step = 90.0f / (elevations + 1);
			for (int e = 0; e < elevations; e++)
				for (int a = 0; a < around; a++)
				{
					const float el = glm::radians(step * (e + 0.5f)), yaw = glm::radians(360.0f * (a + 0.5f * (e & 1)) / around);
					suns.push_back({ glm::vec3(cosf(yaw) * cosf(el), sinf(yaw) * cosf(el), sinf(el) * z), color, light / count });
				}
			suns.push_back({ glm::vec3(0, 0, z), color, light / count });
		}

		// after the suns are in: takes the brushes and sorts them into the grids
		void Build(std::vector<Solid> &&brushes)
		{
			solids = std::move(brushes);
			cache.clear();
			grids.assign(suns.size(), Grid());
			if (solids.empty())
				return;
			const int side = std::min(128, std::max(8, (int)(2.0f * sqrtf((float)solids.size()))));
			std::vector<glm::vec4> rects(solids.size());
			for (size_t s = 0; s < suns.size(); s++)
			{
				Grid &g = grids[s];
				const glm::vec3 &d = suns[s].toSun;
				g.u = glm::normalize(glm::cross(d, fabsf(d.z) < 0.9f ? glm::vec3(0, 0, 1) : glm::vec3(1, 0, 0)));
				g.v = glm::cross(d, g.u);
				glm::vec2 lo(1e30f), hi(-1e30f);
				for (size_t i = 0; i < solids.size(); i++)
				{
					const glm::vec3 c = (solids[i].mins + solids[i].maxs) * 0.5f, h = (solids[i].maxs - solids[i].mins) * 0.5f;
					const glm::vec2 m(glm::dot(c, g.u), glm::dot(c, g.v));
					const glm::vec2 r(glm::dot(h, glm::abs(g.u)) + 0.5f, glm::dot(h, glm::abs(g.v)) + 0.5f);
					rects[i] = glm::vec4(m - r, m + r);
					lo = glm::min(lo, m - r);
					hi = glm::max(hi, m + r);
				}
				g.lo = lo;
				g.side = side;
				g.scale = glm::vec2((float)side) / glm::max(hi - lo, glm::vec2(1.0f));
				// count, then fill: cell c holds items[start[c]] up to items[start[c + 1]]
				auto each = [&](size_t i, auto &&fn)
				{
					const int x0 = g.Cell(rects[i].x, 0), y0 = g.Cell(rects[i].y, 1), x1 = g.Cell(rects[i].z, 0), y1 = g.Cell(rects[i].w, 1);
					for (int y = y0; y <= y1; y++)
						for (int x = x0; x <= x1; x++)
							fn((size_t)y * side + x);
				};
				g.start.assign((size_t)side * side + 1, 0);
				for (size_t i = 0; i < solids.size(); i++)
					each(i, [&](size_t c) { g.start[c + 1]++; });
				for (size_t c = 1; c < g.start.size(); c++)
					g.start[c] += g.start[c - 1];
				g.items.resize(g.start.back());
				std::vector<int> next(g.start.begin(), g.start.end() - 1);
				for (size_t i = 0; i < solids.size(); i++)
					each(i, [&](size_t c) { g.items[next[c]++] = (int)i; });
			}
		}

		// the light at a point of a face (1 = 255)
		glm::vec3 At(const glm::vec3 &p, const glm::vec3 &n)
		{
			// a face's triangles share their corners, and the point lights change more often than the sun
			const Key key = { (int)floorf(p.x * 8 + 0.5f), (int)floorf(p.y * 8 + 0.5f), (int)floorf(p.z * 8 + 0.5f),
				(int)floorf(n.x * 500 + 0.5f), (int)floorf(n.y * 500 + 0.5f), (int)floorf(n.z * 500 + 0.5f) };
			auto it = cache.find(key);
			if (it != cache.end())
				return it->second;
			glm::vec3 sum(0);
			for (size_t s = 0; s < suns.size(); s++)
			{
				const float c = glm::dot(n, suns[s].toSun);
				if (c > 0.001f && SeesSky(s, p + n * 1.5f))
					sum += suns[s].color * (suns[s].light / 255.0f * (0.5f + 0.5f * c));
			}
			if (cache.size() > 500000)
				cache.clear();
			cache[key] = sum;
			return sum;
		}

		bool SeesSky(size_t s, const glm::vec3 &a) const
		{
			const Grid &g = grids[s];
			if (g.items.empty())
				return true;
			const glm::vec3 &d = suns[s].toSun;
			const float u = (glm::dot(a, g.u) - g.lo.x) * g.scale.x, v = (glm::dot(a, g.v) - g.lo.y) * g.scale.y;
			if (u < 0 || v < 0 || u >= g.side || v >= g.side)
				return true;	// beside everything
			float skyAt = 1e30f, wallAt = 1e30f;	// the nearest of each
			const size_t cell = (size_t)(int)v * g.side + (int)u;
			for (int k = g.start[cell]; k < g.start[cell + 1]; k++)
			{
				const Solid &b = solids[g.items[k]];
				float t0 = 0, t1 = 1e30f;
				bool sky = false, miss = false;
				for (const Plane &pl : b.planes)
				{
					const float dist = glm::dot(pl.n, a) - pl.dist, along = glm::dot(pl.n, d);
					if (fabsf(along) < 1e-6f)
					{
						if (dist > 0) { miss = true; break; }
						continue;
					}
					const float t = -dist / along;
					if (along < 0) { if (t > t0) { t0 = t; sky = pl.sky; } }
					else if (t < t1) t1 = t;
					if (t0 >= t1) { miss = true; break; }
				}
				if (miss || t1 - t0 < 0.25f)
					continue;
				float &at = sky ? skyAt : wallAt;
				at = std::min(at, t0);
			}
			return wallAt >= 1e30f || skyAt <= wallAt;
		}

	private:
		struct Grid
		{
			glm::vec3 u, v;
			glm::vec2 lo, scale;
			int side = 0;
			std::vector<int> start, items;
			int Cell(float x, int axis) const { return std::min(side - 1, std::max(0, (int)((x - lo[axis]) * scale[axis]))); }
		};
		struct Key
		{
			int k[6];
			bool operator==(const Key &o) const { return !memcmp(k, o.k, sizeof(k)); }
		};
		struct KeyHash
		{
			size_t operator()(const Key &o) const
			{
				unsigned h = 2166136261u;
				for (int i : o.k)
					h = (h ^ (unsigned)i) * 16777619u, h ^= h >> 15;
				return h;
			}
		};
		std::vector<Solid> solids;
		std::vector<Grid> grids;
		std::unordered_map<Key, glm::vec3, KeyHash> cache;
	};
}
