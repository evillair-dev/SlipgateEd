#ifndef __SKIPFILL_H__
#define __SKIPFILL_H__

//==============================
//	SkipFill.h
//
//	the fill behind Auto Skip: cuts the space around the solid brushes into cells the way qbsp
//	does (a BSP tree with portals between its empty leafs), floods it from points inside the map,
//	and tells which faces have some of the reached space in front of them.
//	only geometry in here, nothing of the editor
//==============================

#include <vector>
#include <unordered_map>
#include <algorithm>
#include <math.h>

class SkipFill
{
public:
	typedef std::vector<dvec3> poly_t;
	enum result_t { SEALED, INSOLID, LEAK };

	// the planes of a solid brush, normals pointing out. returns its number, -1 if it has no volume
	int AddBrush(const std::vector<dvec3> &normals, const std::vector<double> &dists)
	{
		frag_t br;
		std::vector<int> nums;
		for (size_t i = 0; i < normals.size(); i++)
			nums.push_back(PlaneNum(normals[i], dists[i]));
		for (size_t i = 0; i < nums.size(); i++)
		{
			if (std::find(nums.begin(), nums.begin() + i, nums[i]) != nums.begin() + i)
				continue;	// the same plane twice
			poly_t w = BasePoly(normals[i], dists[i]);
			for (size_t j = 0; j < nums.size() && w.size() >= 3; j++)
				if (nums[j] != nums[i])
					w = Clip(w, -normals[j], -dists[j], 0.001);
			if (w.size() >= 3)
				br.sides.push_back({ nums[i], false, w });
		}
		if (br.sides.size() < 4)
			return -1;
		for (const side_t &s : br.sides)
			for (const dvec3 &p : s.w)
			{
				mins = glm::min(mins, p);
				maxs = glm::max(maxs, p);
			}
		brushes.push_back(br);
		return (int)brushes.size() - 1;
	}

	void Build()
	{
		nodes.clear();
		portals.clear();
		nodes.push_back(node_t());	// 0 is the void around everything
		std::vector<frag_t> all = brushes;
		const int head = BuildTree(all);
		root = head;
		HeadPortals();
		MakePortals(head);
	}

	// flood from a point. on a leak, path is the way out from there (and nothing counts as reached)
	result_t Flood(const dvec3 &org, std::vector<dvec3> *path = nullptr)
	{
		for (int i = 0; i < 3; i++)
			if (org[i] < mins[i] - 63 || org[i] > maxs[i] + 63)
			{
				if (path)
					*path = { org, org + dvec3(0, 0, 64) };
				return LEAK;
			}
		std::vector<int> starts;
		Locate(root, org, starts);
		if (starts.empty())
			return INSOLID;
		std::vector<int> reached;
		std::unordered_map<int, std::pair<int, int>> from;	// leaf -> the leaf before it, the portal between
		for (int s : starts)
			if (!nodes[s].reached)
			{
				nodes[s].reached = true;
				reached.push_back(s);
				from[s] = { -1, -1 };
			}
		for (size_t i = 0; i < reached.size(); i++)	// breadth first: the way out is a short one
		{
			const int leaf = reached[i];
			for (int pn : nodes[leaf].portals)
			{
				const portal_t &p = portals[pn];
				const int other = p.nodes[0] == leaf ? p.nodes[1] : p.nodes[0];
				if (nodes[other].solid || nodes[other].reached || Width(p.w) < MINWIDTH)
					continue;
				if (other == 0)
				{
					if (path)
					{
						path->clear();
						path->push_back(Middle(p.w));
						for (int l = leaf; from[l].first >= 0; l = from[l].first)
							path->push_back(Middle(portals[from[l].second].w));
						path->push_back(org);
						std::reverse(path->begin(), path->end());
					}
					for (int l : reached)
						nodes[l].reached = false;
					return LEAK;
				}
				nodes[other].reached = true;
				reached.push_back(other);
				from[other] = { leaf, pn };
			}
		}
		return SEALED;
	}

	// is any of the brush's face on this plane in reached space
	bool FaceReached(int brush, const dvec3 &normal, double dist)
	{
		const int num = PlaneNum(normal, dist);
		for (const side_t &s : brushes[brush].sides)
			if (s.plane == num)
				return PolyReached(root, s.w, num);
		return true;	// not found: leave it alone
	}

	int NumLeafs() const { return (int)nodes.size() / 2; }

private:
	static constexpr double MINWIDTH = 0.1;		// gaps narrower than this are rounding, not openings
	static constexpr double ONPLANE = 0.01;

	struct plane_t { dvec3 n; double d; };
	struct side_t { int plane; bool used; poly_t w; };	// used: the tree is already cut along it
	struct frag_t { std::vector<side_t> sides; };
	struct node_t
	{
		int plane = -1;		// -1 is a leaf
		int kids[2] = { -1, -1 };	// in front of the plane, behind it
		bool solid = false, reached = false;
		std::vector<int> portals;
	};
	struct portal_t { int plane; int nodes[2]; poly_t w; };	// nodes[0] is in front of the plane

	std::vector<plane_t> planes;	// in pairs: the odd one is the even one turned round
	std::unordered_map<long long, std::vector<int>> planeHash;
	std::vector<frag_t> brushes;
	std::vector<node_t> nodes;
	std::vector<portal_t> portals;
	int root = 0;
	dvec3 mins = dvec3(1e9), maxs = dvec3(-1e9);

	int PlaneNum(const dvec3 &n, double d)
	{
		const long long key = (long long)floor(fabs(d));
		for (long long k = key - 1; k <= key + 1; k++)
		{
			auto it = planeHash.find(k);
			if (it == planeHash.end())
				continue;
			for (int p : it->second)
				if (fabs(planes[p].d - d) < ONPLANE && fabs(planes[p].n.x - n.x) < 0.00001
					&& fabs(planes[p].n.y - n.y) < 0.00001 && fabs(planes[p].n.z - n.z) < 0.00001)
					return p;
		}
		const int num = (int)planes.size();
		planes.push_back({ n, d });
		planes.push_back({ -n, -d });
		planeHash[key].push_back(num);
		planeHash[key].push_back(num + 1);
		return num;
	}

	static bool Axial(const dvec3 &n) { return fabs(n.x) > 0.99999 || fabs(n.y) > 0.99999 || fabs(n.z) > 0.99999; }

	static poly_t BasePoly(const dvec3 &n, double d)
	{
		const dvec3 up = fabs(n.z) > 0.7 ? dvec3(1, 0, 0) : dvec3(0, 0, 1);
		const dvec3 u = glm::normalize(up - n * glm::dot(up, n)) * 100000.0, r = glm::cross(u, n);
		const dvec3 o = n * d;
		return { o - r + u, o + r + u, o + r - u, o - r - u };
	}

	// the part of the polygon in front of the plane. nothing if it only touches it
	static poly_t Clip(const poly_t &in, const dvec3 &n, double d, double eps)
	{
		poly_t out;
		const size_t c = in.size();
		bool any = false;
		for (size_t i = 0; i < c; i++)
		{
			const dvec3 &a = in[i], &b = in[(i + 1) % c];
			const double da = glm::dot(a, n) - d, db = glm::dot(b, n) - d;
			any |= da > eps;
			if (da >= -eps)
				out.push_back(a);
			if ((da > eps && db < -eps) || (da < -eps && db > eps))
				out.push_back(a + (b - a) * (da / (da - db)));
		}
		if (!any || out.size() < 3)
			out.clear();
		return out;
	}

	static void Range(const poly_t &w, const plane_t &p, double &lo, double &hi)
	{
		for (const dvec3 &v : w)
		{
			const double t = glm::dot(v, p.n) - p.d;
			lo = std::min(lo, t);
			hi = std::max(hi, t);
		}
	}

	static dvec3 Middle(const poly_t &w)
	{
		dvec3 sum(0);
		for (const dvec3 &v : w)
			sum += v;
		return sum / (double)w.size();
	}

	// the polygon's narrowest extent
	static double Width(const poly_t &w)
	{
		double best = 1e9;
		for (size_t i = 0; i < w.size(); i++)
		{
			const dvec3 e = w[(i + 1) % w.size()] - w[i];
			const double len = glm::length(e);
			if (len < 0.001)
				continue;
			double wide = 0;
			for (const dvec3 &v : w)
				wide = std::max(wide, glm::length(glm::cross(v - w[i], e)) / len);
			best = std::min(best, wide);
		}
		return best > 1e8 ? 0 : best;
	}

	// the plane to cut a cell with, from the brushes in it. few cut brushes and an even split are good
	int PickPlane(const std::vector<frag_t> &list) const
	{
		std::vector<int> cands;
		for (const frag_t &f : list)
			for (const side_t &s : f.sides)
				if (!s.used)
					cands.push_back(s.plane & ~1);
		std::sort(cands.begin(), cands.end());
		cands.erase(std::unique(cands.begin(), cands.end()), cands.end());
		const size_t step = cands.size() / 40 + 1;
		int best = -1;
		double bestScore = 0;
		for (size_t c = 0; c < cands.size(); c += step)
		{
			const plane_t &p = planes[cands[c]];
			int infront = 0, behind = 0, cut = 0, facing = 0;
			for (const frag_t &f : list)
			{
				double lo = 1e9, hi = -1e9;
				bool on = false;
				for (const side_t &s : f.sides)
				{
					on |= (s.plane & ~1) == cands[c];
					Range(s.w, p, lo, hi);
				}
				facing += on;
				if (hi > 0.02 && lo < -0.02 && !on)
					cut++;
				else if (hi > -lo)
					infront++;
				else
					behind++;
			}
			double score = 5.0 * facing - 5.0 * cut - abs(infront - behind);
			if (Axial(p.n))
				score += 5;
			if (best < 0 || score > bestScore)
			{
				best = cands[c];
				bestScore = score;
			}
		}
		return best;
	}

	int BuildTree(std::vector<frag_t> &list)
	{
		const int num = (int)nodes.size();
		nodes.push_back(node_t());
		if (list.empty())
			return num;
		for (const frag_t &f : list)
		{
			bool full = true;	// all its sides are the cell's sides: it fills the cell
			for (const side_t &s : f.sides)
				full &= s.used;
			if (full)
			{
				nodes[num].solid = true;
				return num;
			}
		}

		const int pn = PickPlane(list);
		const plane_t p = planes[pn];
		std::vector<frag_t> parts[2];
		for (frag_t &f : list)
		{
			double lo = 1e9, hi = -1e9;
			int on = -1;
			for (side_t &s : f.sides)
			{
				if ((s.plane & ~1) == pn)
				{
					on = s.plane & 1;	// the brush is behind its own side
					s.used = true;
				}
				Range(s.w, p, lo, hi);
			}
			if (on >= 0 || hi < 0.02 || lo > -0.02)
			{
				const int side = on >= 0 ? !on : hi > -lo ? 0 : 1;
				parts[side].push_back(std::move(f));
				continue;
			}
			for (int side = 0; side < 2; side++)
			{
				const plane_t &q = planes[pn + side];
				frag_t half;
				for (const side_t &s : f.sides)
				{
					poly_t w = Clip(s.w, q.n, q.d, 0.001);
					if (w.size() >= 3)
						half.sides.push_back({ s.plane, s.used, w });
				}
				// the new side, facing out of this half
				poly_t w = BasePoly(-q.n, -q.d);
				for (const side_t &s : f.sides)
					if (w.size() >= 3)
						w = Clip(w, -planes[s.plane].n, -planes[s.plane].d, 0.001);
				if (w.size() >= 3)
					half.sides.push_back({ pn + !side, true, w });
				if (half.sides.size() >= 4)
					parts[side].push_back(std::move(half));
			}
		}
		std::vector<frag_t>().swap(list);
		nodes[num].plane = pn;
		for (int side = 0; side < 2; side++)
		{
			const int kid = BuildTree(parts[side]);
			nodes[num].kids[side] = kid;	// (nodes may have moved in there)
		}
		return num;
	}

	void AddPortal(int plane, int infront, int behind, const poly_t &w)
	{
		const int num = (int)portals.size();
		portals.push_back({ plane, { infront, behind }, w });
		nodes[infront].portals.push_back(num);
		nodes[behind].portals.push_back(num);
	}

	void HeadPortals()
	{
		const dvec3 lo = mins - dvec3(64), hi = maxs + dvec3(64);
		int nums[6];
		for (int i = 0; i < 6; i++)
		{
			dvec3 n(0);
			n[i % 3] = i < 3 ? 1 : -1;	// facing in
			nums[i] = PlaneNum(n, i < 3 ? lo[i] : -hi[i - 3]);
		}
		for (int i = 0; i < 6; i++)
		{
			poly_t w = BasePoly(planes[nums[i]].n, planes[nums[i]].d);
			for (int j = 0; j < 6; j++)
				if (j != i && w.size() >= 3)
					w = Clip(w, planes[nums[j]].n, planes[nums[j]].d, 0.001);
			AddPortal(nums[i], root, 0, w);
		}
	}

	void MakePortals(int num)
	{
		if (nodes[num].plane < 0)
			return;
		const plane_t p = planes[nodes[num].plane];
		const int kids[2] = { nodes[num].kids[0], nodes[num].kids[1] };
		std::vector<int> mine;
		mine.swap(nodes[num].portals);

		// the opening between the two halves
		poly_t w = BasePoly(p.n, p.d);
		for (int pn : mine)
		{
			if (w.size() < 3)
				break;
			const portal_t &o = portals[pn];
			const plane_t &q = planes[o.nodes[0] == num ? o.plane : o.plane ^ 1];
			w = Clip(w, q.n, q.d, 0.001);
		}
		if (w.size() >= 3)
			AddPortal(nodes[num].plane, kids[0], kids[1], w);

		// the openings to the neighbours go to the halves
		for (int pn : mine)
		{
			const portal_t o = portals[pn];
			const int me = o.nodes[0] == num ? 0 : 1, other = o.nodes[!me];
			std::vector<int> &op = nodes[other].portals;
			op.erase(std::find(op.begin(), op.end(), pn));
			poly_t().swap(portals[pn].w);
			for (int side = 0; side < 2; side++)
			{
				const poly_t part = side ? Clip(o.w, -p.n, -p.d, 0.001) : Clip(o.w, p.n, p.d, 0.001);
				if (part.size() >= 3)
					AddPortal(o.plane, me ? other : kids[side], me ? kids[side] : other, part);
			}
		}
		MakePortals(kids[0]);
		MakePortals(kids[1]);
	}

	// the empty leafs at a point: more than one if it's on their border
	void Locate(int num, const dvec3 &org, std::vector<int> &out) const
	{
		const node_t &n = nodes[num];
		if (n.plane < 0)
		{
			if (!n.solid)
				out.push_back(num);
			return;
		}
		const double t = glm::dot(org, planes[n.plane].n) - planes[n.plane].d;
		if (t > -0.05)
			Locate(n.kids[0], org, out);
		if (t < 0.05)
			Locate(n.kids[1], org, out);
	}

	bool PolyReached(int num, const poly_t &w, int facePlane) const
	{
		const node_t &n = nodes[num];
		if (n.plane < 0)
			return n.reached && Width(w) >= MINWIDTH;
		const plane_t &p = planes[n.plane];
		if ((facePlane & ~1) == n.plane)
			return PolyReached(n.kids[facePlane & 1], w, facePlane);	// the side it faces
		double lo = 1e9, hi = -1e9;
		Range(w, p, lo, hi);
		if (hi < ONPLANE && lo > -ONPLANE)	// as good as on the plane
			return PolyReached(n.kids[glm::dot(planes[facePlane].n, p.n) > 0 ? 0 : 1], w, facePlane);
		if (lo > -ONPLANE)
			return PolyReached(n.kids[0], w, facePlane);
		if (hi < ONPLANE)
			return PolyReached(n.kids[1], w, facePlane);
		const poly_t a = Clip(w, p.n, p.d, 0.001), b = Clip(w, -p.n, -p.d, 0.001);
		return (a.size() >= 3 && PolyReached(n.kids[0], a, facePlane)) || (b.size() >= 3 && PolyReached(n.kids[1], b, facePlane));
	}
};

#endif
