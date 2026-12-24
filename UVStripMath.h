//==============================
//	UVStripMath.h
//==============================
// Lays touching faces out flat. No editor types in here, so it can be tested on its own.
//
// Rows of four-sided faces (arches, pipes, curved walls, also when each one is split into two
// triangles) come out as a straight grid. Any other run of faces, one after the other, becomes a
// straight strip between its two long sides. The rest is unfolded and then relaxed until
// neighbours fit together.
#pragma once

#include <algorithm>
#include <cmath>
#include <map>
#include <numeric>
#include <utility>
#include <vector>
#include <glm/glm.hpp>

namespace UVStripMath
{
	typedef glm::dvec2 dvec2;
	typedef glm::dvec3 dvec3;

	struct Poly { std::vector<dvec3> p; dvec3 n; };

	// where a face lies on the flat layout: s to the right, t down, both in world units
	struct Frame
	{
		dvec3 o = dvec3(0);									// a point on the face, and where it lies
		dvec2 at = dvec2(0);
		dvec3 GS = dvec3(1, 0, 0), GT = dvec3(0, 1, 0);		// how s and t grow over the face
		dvec3 WS = dvec3(1, 0, 0), WT = dvec3(0, 1, 0);		// the step on the face for one unit of s, of t

		dvec2 At(const dvec3 &p) const { return at + dvec2(glm::dot(p - o, GS), glm::dot(p - o, GT)); }
		dvec3 World(double s, double t) const { return o + WS * (s - at.x) + WT * (t - at.y); }
	};

	struct Layout
	{
		std::vector<Frame> frames;
		std::vector<std::vector<dvec2>> flat;	// each face's outline on the layout
		std::vector<std::vector<dvec2>> plain;	// the same for a texture that can't be skewed, where that differs
		dvec2 size = dvec2(0);
		int parts = 0;							// pieces that don't touch: they all start at the top left
		int grids = 0, strips = 0;				// how many of them came out straight
	};

	inline dvec3 InPlane(const dvec3 &v, const dvec3 &n)
	{
		const dvec3 r = v - n * glm::dot(v, n);
		const double l = glm::length(r);
		return l > 1e-9 ? r / l : dvec3(0);
	}

	inline dvec3 Middle(const std::vector<dvec3> &p)
	{
		dvec3 c(0);
		for (const dvec3 &v : p)
			c += v;
		return p.empty() ? c : c / (double)p.size();
	}

	// brush windings can have doubled corners and corners in the middle of a side: without those
	inline std::vector<dvec3> Outline(std::vector<dvec3> p)
	{
		while (p.size() > 3)
		{
			size_t worst = 0;
			double least = 1e30;
			for (size_t i = 0; i < p.size(); i++)
			{
				const dvec3 a = p[(i + p.size() - 1) % p.size()], b = p[(i + 1) % p.size()];
				const double l = glm::length(b - a);
				double d = std::min(glm::length(p[i] - a), glm::length(p[i] - b));
				if (l > 1e-6)
					d = std::min(d, glm::length(glm::cross(p[i] - a, (b - a) / l)));
				if (d < least)
				{
					least = d;
					worst = i;
				}
			}
			if (least > 0.3)
				break;
			p.erase(p.begin() + worst);
		}
		return p;
	}

	struct Joint { int to; int e, k; dvec3 mid, dir; double len, part; };	// edge e here is edge k there

	// the longest stretch two outlines' edges have in common; part: how much of the longer edge that is
	inline bool Shared(const std::vector<dvec3> &a, const std::vector<dvec3> &b, Joint &j)
	{
		const double eps = 0.6;		// corners of separate brushes are rounded on their own
		bool found = false;
		j.len = 0;
		for (size_t i = 0; i < a.size(); i++)
		{
			const dvec3 a0 = a[i], a1 = a[(i + 1) % a.size()];
			const double la = glm::length(a1 - a0);
			if (la < 0.1)
				continue;
			const dvec3 d = (a1 - a0) / la;
			for (size_t k = 0; k < b.size(); k++)
			{
				const dvec3 b0 = b[k], b1 = b[(k + 1) % b.size()];
				const double s0 = glm::dot(b0 - a0, d), s1 = glm::dot(b1 - a0, d), lb = glm::length(b1 - b0);
				if (glm::length(b0 - (a0 + d * s0)) > eps || glm::length(b1 - (a0 + d * s1)) > eps)
					continue;
				const double lo = std::max(0.0, std::min(s0, s1)), hi = std::min(la, std::max(s0, s1));
				if (hi - lo < std::max(0.5, 0.25 * std::min(la, lb)) || hi - lo <= j.len)
					continue;
				j.len = hi - lo;
				j.part = j.len / std::max(la, lb);
				j.mid = a0 + d * ((lo + hi) * 0.5);
				j.dir = d;
				j.e = (int)i;
				j.k = (int)k;
				found = true;
			}
		}
		return found;
	}

	typedef std::vector<std::vector<Joint>> Joints;

	inline Joints FindJoints(const std::vector<Poly> &polys)
	{
		const int n = (int)polys.size();
		Joints next(n);
		std::vector<dvec3> lo(n), hi(n);
		for (int i = 0; i < n; i++)
		{
			lo[i] = dvec3(1e30);
			hi[i] = dvec3(-1e30);
			for (const dvec3 &v : polys[i].p)
			{
				lo[i] = glm::min(lo[i], v);
				hi[i] = glm::max(hi[i], v);
			}
		}
		for (int i = 0; i < n; i++)
			for (int k = i + 1; k < n; k++)
			{
				if (glm::any(glm::greaterThan(lo[i], hi[k] + 1.0)) || glm::any(glm::greaterThan(lo[k], hi[i] + 1.0)))
					continue;
				Joint j;
				if (glm::dot(polys[i].n, polys[k].n) < -0.99 || !Shared(polys[i].p, polys[k].p, j))
					continue;	// back to back faces of two brushes don't join
				j.to = k;
				next[i].push_back(j);
				j.to = i;
				std::swap(j.e, j.k);
				next[k].push_back(j);
			}
		return next;
	}

	// the faces that hang together, in walking order
	inline std::vector<std::vector<int>> Groups(const std::vector<int> &of, const Joints &next)
	{
		std::vector<char> todo(next.size(), 0);
		for (int i : of)
			todo[i] = 1;
		std::vector<std::vector<int>> out;
		for (int i : of)
		{
			if (!todo[i])
				continue;
			std::vector<int> all(1, i);
			todo[i] = 0;
			for (size_t q = 0; q < all.size(); q++)
				for (const Joint &j : next[all[q]])
					if (todo[j.to])
					{
						todo[j.to] = 0;
						all.push_back(j.to);
					}
			out.push_back(all);
		}
		return out;
	}

	// the nearest a face's texture can get to its corners on the layout: exact for triangles,
	// on other faces the corners share the error
	inline Frame MakeFrame(const Poly &p, const std::vector<dvec2> &flat)
	{
		Frame f;
		f.o = Middle(p.p);
		const dvec3 x = InPlane(fabs(p.n.x) < 0.8 ? dvec3(1, 0, 0) : dvec3(0, 1, 0), p.n), y = glm::cross(x, p.n);
		for (const dvec2 &q : flat)
			f.at += q / (double)flat.size();
		double xx = 0, xy = 0, yy = 0;
		dvec2 a(0), b(0);
		for (size_t i = 0; i < flat.size(); i++)
		{
			const double u = glm::dot(p.p[i] - f.o, x), v = glm::dot(p.p[i] - f.o, y);
			xx += u * u;
			xy += u * v;
			yy += v * v;
			a += (flat[i] - f.at) * u;
			b += (flat[i] - f.at) * v;
		}
		const double det = xx * yy - xy * xy;
		dvec2 dx(1, 0), dy(0, 1);
		if (det > 1e-9)
		{
			dx = (a * yy - b * xy) / det;
			dy = (b * xx - a * xy) / det;
		}
		double k = dx.x * dy.y - dx.y * dy.x;
		if (fabs(k) < 1e-6)
		{
			dx = dvec2(1, 0);
			dy = dvec2(0, 1);
			k = 1;
		}
		f.GS = x * dx.x + y * dy.x;
		f.GT = x * dx.y + y * dy.y;
		f.WS = (x * dy.y - y * dx.y) / k;
		f.WT = (y * dx.x - x * dy.x) / k;
		return f;
	}

	// four-sided pieces: a face, or two flat triangles side by side. Corners run counterclockwise seen from outside
	struct Quad { dvec3 v[4]; dvec3 n; int face[2]; };

	inline bool MakeQuad(const std::vector<dvec3> &p, const dvec3 &n, Quad &q)
	{
		if (p.size() != 4)
			return false;
		int turn = 0;
		for (int i = 0; i < 4; i++)
		{
			const dvec3 a = p[(i + 1) % 4] - p[i], b = p[(i + 2) % 4] - p[(i + 1) % 4];
			const double c = glm::dot(glm::cross(a, b), n), l = glm::length(a) * glm::length(b);
			if (l < 0.01 || fabs(c) < 0.02 * l)
				return false;	// really a triangle
			turn += c > 0 ? 1 : -1;
		}
		if (turn != 4 && turn != -4)
			return false;
		for (int i = 0; i < 4; i++)
			q.v[i] = p[turn > 0 ? i : 3 - i];
		q.n = n;
		q.face[0] = q.face[1] = -1;
		return true;
	}

	inline bool MakeQuads(const std::vector<Poly> &polys, const std::vector<int> &of, const Joints &next, bool forced, std::vector<Quad> &quads)
	{
		struct Pair { double len; int a, b, e, k; };
		std::vector<Pair> pairs;
		size_t left = of.size();
		std::vector<char> used(polys.size(), 0);
		for (int i : of)
		{
			const std::vector<dvec3> &p = polys[i].p;
			if (p.size() == 4)
			{
				Quad q;
				if (!MakeQuad(p, polys[i].n, q))
					return false;
				q.face[0] = i;
				quads.push_back(q);
				left--;
				continue;
			}
			if (p.size() != 3)
				return false;
			for (const Joint &j : next[i])
				if (j.to > i && polys[j.to].p.size() == 3 && j.part > 0.8 && glm::dot(polys[i].n, polys[j.to].n) > 0.5)
				{	// two halves share their longest side: the diagonal
					Pair pr = { j.len, i, j.to, j.e, j.k };
					double longest = 0;
					for (int c = 0; c < 3; c++)
						longest = std::max(longest, std::max(glm::length(p[(c + 1) % 3] - p[c]), glm::length(polys[j.to].p[(c + 1) % 3] - polys[j.to].p[c])));
					if (j.len < longest - 1)
						pr.len -= 1e6;	// only if nothing better is left
					pr.len *= glm::dot(polys[i].n, polys[j.to].n);	// flat ones first
					pairs.push_back(pr);
				}
		}
		std::stable_sort(pairs.begin(), pairs.end(), [](const Pair &a, const Pair &b) { return a.len > b.len; });
		for (;;)
		{
			// the best pair there is; forced: first the triangles with only one possible partner left
			std::vector<int> open(polys.size(), 0);
			for (const Pair &c : pairs)
				if (!used[c.a] && !used[c.b])
				{
					open[c.a]++;
					open[c.b]++;
				}
			int pick = -1;
			for (size_t i = 0; i < pairs.size(); i++)
				if (!used[pairs[i].a] && !used[pairs[i].b])
				{
					if (pick < 0)
						pick = (int)i;
					if (forced && (open[pairs[i].a] == 1 || open[pairs[i].b] == 1))
					{
						pick = (int)i;
						break;
					}
				}
			if (pick < 0)
				break;
			const Pair pr = pairs[pick];
			pairs.erase(pairs.begin() + pick);
			const std::vector<dvec3> &a = polys[pr.a].p, &b = polys[pr.b].p;
			Quad q;
			if (!MakeQuad({ a[pr.e], b[(pr.k + 2) % 3], a[(pr.e + 1) % 3], a[(pr.e + 2) % 3] }, glm::normalize(polys[pr.a].n + polys[pr.b].n), q))
				continue;
			q.face[0] = pr.a;
			q.face[1] = pr.b;
			quads.push_back(q);
			used[pr.a] = used[pr.b] = 1;
			left -= 2;
		}
		// a half without a partner, at the end of a run: as if the other half were there
		if (left > 2 || quads.empty())
			return false;
		for (int i : of)
		{
			const std::vector<dvec3> &p = polys[i].p;
			if (p.size() != 3 || used[i])
				continue;
			int e = 0;
			for (int k = 1; k < 3; k++)
				if (glm::length(p[(k + 1) % 3] - p[k]) > glm::length(p[(e + 1) % 3] - p[e]))
					e = k;
			Quad q;
			if (!MakeQuad({ p[e], p[e] + p[(e + 1) % 3] - p[(e + 2) % 3], p[(e + 1) % 3], p[(e + 2) % 3] }, polys[i].n, q))
				return false;
			q.face[0] = i;
			quads.push_back(q);
		}
		return true;
	}

	inline int Mod(int a, int n) { return n ? ((a % n) + n) % n : a; }
	inline int Gcd(int a, int b) { a = abs(a); b = abs(b); while (b) { const int t = a % b; a = b; b = t; } return a; }

	// walk straight across from edge to opposite edge: if every quad gets one place, it's a grid
	inline bool GridWith(const std::vector<Poly> &polys, const std::vector<int> &of, const Joints &faceJoints, bool forced, Layout &out)
	{
		std::vector<Quad> quads;
		if (of.size() < 2 || !MakeQuads(polys, of, faceJoints, forced, quads))
			return false;
		const int n = (int)quads.size();
		std::vector<Poly> qp(n);
		for (int i = 0; i < n; i++)
		{
			qp[i].p.assign(quads[i].v, quads[i].v + 4);
			qp[i].n = quads[i].n;
		}
		const Joints next = FindJoints(qp);

		// which edge is at the right (+s); counterclockwise from there: top (-t), left, bottom (+t)
		std::vector<int> right(n, -1), col(n, 0), row(n, 0);
		static const int dc[4] = { 1, 0, -1, 0 }, dr[4] = { 0, -1, 0, 1 };
		int loopC = 0, loopR = 0;	// a ring: so many columns or rows, then the start again
		std::vector<int> queue(1, 0);
		right[0] = 0;
		for (size_t q = 0; q < queue.size(); q++)
		{
			const int i = queue[q];
			int taken = 0;
			for (const Joint &j : next[i])
			{
				if (j.part < 0.75 || (taken & (1 << j.e)))
					return false;	// edges that don't match up, or two neighbours on one
				taken |= 1 << j.e;
				const int d = Mod(j.e - right[i], 4), r = Mod(j.k - d - 2, 4), c = col[i] + dc[d], w = row[i] + dr[d];
				if (right[j.to] < 0)
				{
					right[j.to] = r;
					col[j.to] = c;
					row[j.to] = w;
					queue.push_back(j.to);
				}
				else if (right[j.to] != r)
					return false;	// around a corner where not four faces meet
				else if (c != col[j.to] || w != row[j.to])
				{
					if (c != col[j.to] && w != row[j.to])
						return false;
					loopC = Gcd(loopC, c - col[j.to]);
					loopR = Gcd(loopR, w - row[j.to]);
				}
			}
		}
		if ((int)queue.size() != n || (loopC && loopC < 3) || (loopR && loopR < 3))
			return false;

		auto edge = [&](int i, int d) { const int e = Mod(right[i] + d, 4); return (quads[i].v[e] + quads[i].v[(e + 1) % 4]) * 0.5; };

		// a ring is cut open at its lowest joint
		for (int axis = 0; axis < 2; axis++)
		{
			std::vector<int> &pos = axis ? row : col;
			const int loop = axis ? loopR : loopC;
			if (!loop)
				continue;
			std::vector<double> z(loop, 0), count(loop, 0);
			for (int i = 0; i < n; i++)
			{
				pos[i] = Mod(pos[i], loop);
				z[pos[i]] += edge(i, axis ? 1 : 2).z;	// where it starts: top or left
				count[pos[i]]++;
			}
			int cut = 0;
			for (int k = 1; k < loop; k++)
				if (z[k] / std::max(1.0, count[k]) < z[cut] / std::max(1.0, count[cut]) - 0.01)
					cut = k;
			for (int i = 0; i < n; i++)
				pos[i] = Mod(pos[i] - cut, loop);
		}

		// column widths and row heights: the average across the middle of their faces
		std::map<int, dvec2> wide, high;	// sum, count
		std::map<std::pair<int, int>, int> cells;
		dvec3 sumS(0), sumT(0);
		for (int i = 0; i < n; i++)
		{
			if (cells[std::make_pair(col[i], row[i])]++)
				return false;
			const dvec3 S = edge(i, 0) - edge(i, 2), T = edge(i, 3) - edge(i, 1);
			wide[col[i]] += dvec2(glm::length(S), 1);
			high[row[i]] += dvec2(glm::length(T), 1);
			sumS += glm::normalize(S) / (double)n;
			sumT += glm::normalize(T) / (double)n;
		}
		auto place = [](const std::map<int, dvec2> &m, std::map<int, double> &start) {
			double at = 0;
			for (auto &e : m)
			{
				start[e.first] = at;
				at += e.second.x / e.second.y;
			}
			start[m.rbegin()->first + 1] = at;
			return at;
		};
		std::map<int, double> left, top;
		const double W = place(wide, left), H = place(high, top);

		// the right way up: t runs down where the faces climb, otherwise the long way goes across
		const bool climbS = fabs(sumS.z) > 0.3, climbT = fabs(sumT.z) > 0.3;
		const bool turn = climbS != climbT ? climbS : H > W * 1.001;
		if (turn)
		{	// a quarter: t becomes s, s runs up or down
			std::swap(sumS, sumT);
			sumT = -sumT;
		}
		bool flip = sumT.z > 0;
		if (fabs(sumT.z) <= 0.3)
		{
			int a = 0;
			for (int c = 1; c < 3; c++)
				if (fabs(sumS[c]) > fabs(sumS[a]) + 0.001)
					a = c;
			flip = sumS[a] < -0.001;
		}
		const double fw = turn ? H : W, fh = turn ? W : H;
		out.size = glm::max(out.size, dvec2(fw, fh));
		out.grids++;

		for (int i = 0; i < n; i++)
		{
			const double l = left[col[i]], r = left.upper_bound(col[i])->second, t = top[row[i]], b = top.upper_bound(row[i])->second;
			const dvec2 box[4] = { dvec2(r, b), dvec2(r, t), dvec2(l, t), dvec2(l, b) };	// from the right edge's first corner on
			for (int f : quads[i].face)
			{
				if (f < 0)
					continue;
				out.flat[f].clear();
				for (const dvec3 &p : polys[f].p)
				{
					int best = 0;
					for (int k = 1; k < 4; k++)
						if (glm::length(p - quads[i].v[k]) < glm::length(p - quads[i].v[best]))
							best = k;
					dvec2 at = box[Mod(best - right[i], 4)];
					if (turn)
						at = dvec2(at.y, W - at.x);
					if (flip)
						at = dvec2(fw, fh) - at;
					out.flat[f].push_back(at);
				}
			}
			if (quads[i].face[1] >= 0)
			{	// both halves of a wedge need a skew to meet exactly. Without: treat them as the one face they are
				std::vector<dvec2> at;
				for (int k = 0; k < 4; k++)
				{
					dvec2 a = box[Mod(k - right[i], 4)];
					if (turn)
						a = dvec2(a.y, W - a.x);
					if (flip)
						a = dvec2(fw, fh) - a;
					at.push_back(a);
				}
				const Frame whole = MakeFrame(qp[i], at);
				for (int f : quads[i].face)
				{
					out.plain[f].clear();
					for (const dvec3 &p : polys[f].p)
						out.plain[f].push_back(whole.At(p));
				}
			}
		}
		return true;
	}

	inline bool Grid(const std::vector<Poly> &polys, const std::vector<int> &of, const Joints &next, Layout &out)
	{
		return GridWith(polys, of, next, false, out) || GridWith(polys, of, next, true, out);
	}

	// faces one after the other, of any shape: the two long sides of the run become the top and the
	// bottom edge, and each corner keeps its place along its side
	inline bool Strip(const std::vector<Poly> &polys, const std::vector<int> &of, const Joints &next, Layout &out)
	{
		int start = -1, ends = 0;
		for (int i : of)
		{
			if (next[i].size() > 2 || next[i].empty())
				return false;
			if (next[i].size() == 1)
			{
				if (start < 0)
					start = i;
				ends++;
			}
		}
		if (ends != 2)
			return false;

		// corners counterclockwise; a run that goes to the right has its bottom side in that order, its top side against it
		struct Side { std::vector<dvec3> p; std::vector<double> at; };
		Side side[2];
		auto put = [&](int w, const dvec3 &p) {
			Side &sd = side[w];
			if (!sd.p.empty() && glm::length(sd.p.back() - p) < 0.9)
				return;
			sd.at.push_back(sd.p.empty() ? 0 : sd.at.back() + glm::length(sd.p.back() - p));
			sd.p.push_back(p);
		};
		std::vector<int> order;
		for (int i = start, came = -1; i >= 0; )
		{
			order.push_back(i);
			int to = -1;
			for (const Joint &j : next[i])
				if (j.to != came)
					to = j.to;
			came = i;
			i = to;
		}
		if (order.size() != of.size())
			return false;

		// only when it bends within its own surface, like the front of an arch: anything else unfolds straight
		double bend = 0;
		for (size_t q = 1; q + 1 < order.size(); q++)
		{
			dvec3 d[2];
			for (const Joint &j : next[order[q]])
				d[j.to == order[q - 1] ? 0 : 1] = InPlane(j.dir, polys[order[q]].n);
			if (glm::dot(d[0], d[1]) < 0)
				d[1] = -d[1];
			bend += asin(std::max(-1.0, std::min(1.0, glm::dot(glm::cross(d[0], d[1]), polys[order[q]].n))));
		}
		if (fabs(bend) < 0.35)
			return false;

		std::vector<std::vector<int>> which(polys.size());	// the side each corner is on
		double area = 0;
		for (size_t q = 0; q < order.size(); q++)
		{
			const int f = order[q];
			std::vector<dvec3> p = polys[f].p;
			const int n = (int)p.size();
			dvec3 sum(0);
			for (int i = 0; i < n; i++)
				sum += glm::cross(p[i] - p[0], p[(i + 1) % n] - p[0]);
			area += glm::length(sum) * 0.5;
			const bool ccw = glm::dot(sum, polys[f].n) > 0;
			int in = -1, ex = -1;
			for (const Joint &j : next[f])
				(q > 0 && j.to == order[q - 1] ? in : ex) = j.e;
			// an end is closed by the side that runs most square to the strip
			const dvec3 run = q == 0 ? Middle(polys[order[1]].p) - Middle(p) : Middle(p) - Middle(polys[order[q - 1]].p);
			for (int *e : { &in, &ex })
				if (*e < 0)
				{
					double best = 1e30;
					for (int i = 0; i < n; i++)
					{
						const dvec3 d = p[(i + 1) % n] - p[i];
						const double c = fabs(glm::dot(glm::normalize(d), glm::normalize(run)));
						if (i != in && i != ex && c < best)
						{
							best = c;
							*e = i;
						}
					}
				}
			if (in < 0 || ex < 0 || in == ex)
				return false;
			// counterclockwise from the edge it comes in by to the edge it leaves by: the bottom
			which[f].assign(n, 0);
			const int step = ccw ? 1 : n - 1;
			const int in0 = ccw ? (in + 1) % n : in, in1 = ccw ? in : (in + 1) % n;		// its bottom and top corner
			const int ex0 = ccw ? ex : (ex + 1) % n, ex1 = ccw ? (ex + 1) % n : ex;
			for (int i = in0;; i = (i + step) % n)
			{
				put(0, p[i]);
				if (i == ex0)
					break;
			}
			for (int i = in1;; i = (i + n - step) % n)
			{
				which[f][i] = 1;
				put(1, p[i]);
				if (i == ex1)
					break;
			}
		}
		const double l0 = side[0].at.back(), l1 = side[1].at.back(), len = (l0 + l1) * 0.5;
		if (l0 < 1 || l1 < 1)
			return false;
		const double high = area / len;

		dvec3 down(0), along(0);
		for (int f : order)
		{
			out.flat[f].clear();
			for (size_t i = 0; i < polys[f].p.size(); i++)
			{
				const Side &sd = side[which[f][i]];
				size_t best = 0;
				for (size_t k = 1; k < sd.p.size(); k++)
					if (glm::length(sd.p[k] - polys[f].p[i]) < glm::length(sd.p[best] - polys[f].p[i]))
						best = k;
				out.flat[f].push_back(dvec2(sd.at[best] / sd.at.back() * len, which[f][i] ? 0 : high));
			}
			const Frame fr = MakeFrame(polys[f], out.flat[f]);
			down += glm::normalize(fr.WT) / (double)order.size();
			along += glm::normalize(fr.WS) / (double)order.size();
		}
		// the right way up, like the grid
		dvec2 size(len, high);
		const bool turn = fabs(along.z) > 0.3 && fabs(down.z) <= 0.3;
		if (turn)
		{
			std::swap(along, down);
			down = -down;
			std::swap(size.x, size.y);
		}
		bool flip = down.z > 0;
		if (fabs(down.z) <= 0.3)
		{
			int a = 0;
			for (int c = 1; c < 3; c++)
				if (fabs(along[c]) > fabs(along[a]) + 0.001)
					a = c;
			flip = along[a] < -0.001;
		}
		for (int f : order)
			for (dvec2 &p : out.flat[f])
			{
				if (turn)
					p = dvec2(p.y, len - p.x);
				if (flip)
					p = size - p;
			}
		out.size = glm::max(out.size, size);
		out.strips++;
		return true;
	}

	// turn and move from onto to, no stretching
	inline void Fit(const std::vector<dvec2> &from, const std::vector<dvec2> &to, std::vector<dvec2> &out)
	{
		dvec2 a(0), b(0);
		for (size_t i = 0; i < from.size(); i++)
		{
			a += from[i] / (double)from.size();
			b += to[i] / (double)from.size();
		}
		double c = 0, s = 0;
		for (size_t i = 0; i < from.size(); i++)
		{
			const dvec2 p = from[i] - a, q = to[i] - b;
			c += p.x * q.x + p.y * q.y;
			s += p.x * q.y - p.y * q.x;
		}
		const double l = sqrt(c * c + s * s);
		if (l < 1e-12)
			c = 1, s = 0;
		else
			c /= l, s /= l;
		out.resize(from.size());
		for (size_t i = 0; i < from.size(); i++)
		{
			const dvec2 p = from[i] - a;
			out[i] = b + dvec2(p.x * c - p.y * s, p.x * s + p.y * c);
		}
	}

	// no grid: unfold face by face about the shared edges, then let the corners settle
	inline void Unfold(const std::vector<Poly> &polys, const std::vector<int> &of, const Joints &next, Layout &out)
	{
		const int n = (int)polys.size();
		std::vector<std::vector<dvec2>> own(n);	// each face flat on its own
		std::vector<dvec3> ax(n), ay(n), org(n);
		for (int f : of)
		{
			const dvec3 nn = polys[f].n;
			ax[f] = InPlane(fabs(nn.x) < 0.8 ? dvec3(1, 0, 0) : dvec3(0, 1, 0), nn);
			ay[f] = glm::cross(ax[f], nn);
			org[f] = Middle(polys[f].p);
			for (const dvec3 &p : polys[f].p)
				own[f].push_back(dvec2(glm::dot(p - org[f], ax[f]), glm::dot(p - org[f], ay[f])));
		}
		auto &flat = out.flat;
		auto lay = [&](int f, const dvec3 &p, const std::vector<dvec2> &two, const std::vector<dvec3> &at) {
			// where a point of face f lies, given where two of its points do
			const dvec2 q0(glm::dot(at[0] - org[f], ax[f]), glm::dot(at[0] - org[f], ay[f])), q1(glm::dot(at[1] - org[f], ax[f]), glm::dot(at[1] - org[f], ay[f]));
			const dvec2 q(glm::dot(p - org[f], ax[f]), glm::dot(p - org[f], ay[f])), d = glm::normalize(q1 - q0), e = glm::normalize(two[1] - two[0]);
			const dvec2 r = q - (q0 + q1) * 0.5;
			const double u = glm::dot(r, d), v = -r.x * d.y + r.y * d.x;
			return (two[0] + two[1]) * 0.5 + e * u + dvec2(-e.y, e.x) * v;
		};
		std::vector<char> placed(n, 0);
		std::vector<int> queue(1, of[0]);
		flat[of[0]] = own[of[0]];
		placed[of[0]] = 1;
		struct Weld { int a, b; Joint j; };
		std::vector<Weld> welds;
		for (size_t q = 0; q < queue.size(); q++)
		{
			const int f = queue[q];
			for (const Joint &j : next[f])
			{
				if (placed[j.to])
				{
					if (j.to > f)
						welds.push_back({ f, j.to, j });
					continue;
				}
				placed[j.to] = 1;
				queue.push_back(j.to);
				welds.push_back({ f, j.to, j });
				const std::vector<dvec3> at = { j.mid - j.dir * (j.len * 0.5), j.mid + j.dir * (j.len * 0.5) };
				const std::vector<dvec3> &pf = polys[f].p;
				const std::vector<dvec2> two = { lay(f, at[0], { flat[f][0], flat[f][1] }, { pf[0], pf[1] }), lay(f, at[1], { flat[f][0], flat[f][1] }, { pf[0], pf[1] }) };
				flat[j.to].clear();
				for (const dvec3 &p : polys[j.to].p)
					flat[j.to].push_back(lay(j.to, p, two, at));
			}
		}

		// corners that belong together, except across a cut
		std::vector<int> base(n, 0);
		int total = 0;
		dvec2 mn(1e30), mx(-1e30);
		for (int f : of)
		{
			base[f] = total;
			total += (int)polys[f].p.size();
			for (const dvec2 &p : flat[f])
			{
				mn = glm::min(mn, p);
				mx = glm::max(mx, p);
			}
		}
		std::vector<int> root(total);
		std::iota(root.begin(), root.end(), 0);
		auto find = [&](int i) { while (root[i] != i) i = root[i] = root[root[i]]; return i; };
		for (const Weld &w : welds)
			for (size_t i = 0; i < polys[w.a].p.size(); i++)
				for (size_t k = 0; k < polys[w.b].p.size(); k++)
					if (glm::length(polys[w.a].p[i] - polys[w.b].p[k]) < 0.9 && glm::length(flat[w.a][i] - flat[w.b][k]) < 0.45 * glm::length(mx - mn))
						root[find(base[w.a] + (int)i)] = find(base[w.b] + (int)k);
		std::vector<dvec2> sum(total);
		std::vector<int> count(total);
		std::vector<dvec2> want;
		for (int pass = 0; of.size() > 1 && pass < 300; pass++)
		{
			std::fill(sum.begin(), sum.end(), dvec2(0));
			std::fill(count.begin(), count.end(), 0);
			for (int f : of)
				for (size_t i = 0; i < flat[f].size(); i++)
				{
					const int r = find(base[f] + (int)i);
					sum[r] += flat[f][i];
					count[r]++;
				}
			double moved = 0;
			for (int f : of)
			{
				want.clear();
				for (size_t i = 0; i < flat[f].size(); i++)
				{
					const int r = find(base[f] + (int)i);
					want.push_back(sum[r] / (double)count[r]);
				}
				std::vector<dvec2> was = flat[f];
				Fit(own[f], want, flat[f]);
				for (size_t i = 0; i < was.size(); i++)
					moved = std::max(moved, glm::length(was[i] - flat[f][i]));
			}
			if (moved < 0.001)
				break;
		}
		// each corner in one place now
		std::fill(sum.begin(), sum.end(), dvec2(0));
		std::fill(count.begin(), count.end(), 0);
		for (int f : of)
			for (size_t i = 0; i < flat[f].size(); i++)
			{
				const int r = find(base[f] + (int)i);
				sum[r] += flat[f][i];
				count[r]++;
			}
		dvec2 down(0), along(0);
		for (int f : of)
		{
			for (size_t i = 0; i < flat[f].size(); i++)
			{
				const int r = find(base[f] + (int)i);
				flat[f][i] = sum[r] / (double)count[r];
			}
			// where down and the X axis went
			const dvec2 a = own[f][1] - own[f][0], b = flat[f][1] - flat[f][0];
			const double c = glm::dot(a, b), s = a.x * b.y - a.y * b.x, l = sqrt(c * c + s * s);
			if (l < 1e-9)
				continue;
			auto to = [&](const dvec3 &d) {
				const dvec2 p(glm::dot(d, ax[f]), glm::dot(d, ay[f]));
				return dvec2(p.x * c - p.y * s, p.x * s + p.y * c) / l;
			};
			down += to(dvec3(0, 0, -1)) / (double)of.size();
			along += to(dvec3(1, 0, 0)) / (double)of.size();
		}
		// turn it upright, or along X on floors
		dvec2 X(1, 0);
		if (glm::length(down) > 0.3)
			X = dvec2(down.y, -down.x) / glm::length(down);
		else if (glm::length(along) > 0.1)
			X = glm::normalize(along);
		mn = dvec2(1e30);
		mx = dvec2(-1e30);
		for (int f : of)
			for (dvec2 &p : flat[f])
			{
				p = dvec2(glm::dot(p, X), -p.x * X.y + p.y * X.x);
				mn = glm::min(mn, p);
				mx = glm::max(mx, p);
			}
		for (int f : of)
			for (dvec2 &p : flat[f])
				p -= mn;
		out.size = glm::max(out.size, mx - mn);
	}

	// skew: the texture can be skewed on a face (Valve 220 can, the standard format can't)
	inline Layout Unwrap(std::vector<Poly> polys, bool skew = true)
	{
		Layout out;
		out.frames.resize(polys.size());
		out.flat.resize(polys.size());
		out.plain.resize(polys.size());
		for (Poly &p : polys)
			p.p = Outline(p.p);
		const Joints next = FindJoints(polys);
		Joints soft = next;		// without the sharp corners
		for (size_t i = 0; i < soft.size(); i++)
			soft[i].erase(std::remove_if(soft[i].begin(), soft[i].end(), [&](const Joint &j) { return glm::dot(polys[i].n, polys[j.to].n) < 0.5; }), soft[i].end());

		std::vector<int> all(polys.size());
		std::iota(all.begin(), all.end(), 0);
		for (const std::vector<int> &g : Groups(all, next))
		{
			if (Grid(polys, g, next, out) || Strip(polys, g, next, out))
			{
				out.parts++;
				continue;
			}
			for (const std::vector<int> &s : Groups(g, soft))
			{	// cut at the corners, then again
				out.parts++;
				if (!Grid(polys, s, soft, out) && !Strip(polys, s, soft, out))
					Unfold(polys, s, soft, out);
			}
		}
		for (size_t i = 0; i < polys.size(); i++)
			out.frames[i] = MakeFrame(polys[i], skew || out.plain[i].empty() ? out.flat[i] : out.plain[i]);
		return out;
	}
}
