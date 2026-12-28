//==============================
//	BspVis.h
//	the vis part of a compiled .bsp: which leaf a point is in, and which faces can be seen from it
//==============================
#pragma once

#include <climits>
#include <cstring>
#include <string>
#include <vector>

class BspVis
{
public:
	bool HasVis() const { return !vis.empty() && numVisLeafs > 0; }
	int NumLeafs() const { return numVisLeafs; }

	// d is the whole file (BSP29, BSP2 or 2PSB), its header already checked against the file's size
	bool Load(const std::vector<unsigned char> &d, bool hexen2 = false)
	{
		*this = BspVis();
		int version, L[15][2];
		if (d.size() < 4 + sizeof(L))
			return false;
		memcpy(&version, &d[0], 4);
		memcpy(L, &d[4], sizeof(L));
		const bool bsp2 = version == 0x32505342, rmq = version == 0x42535032;	// "BSP2", "2PSB": wide indices, float or short boxes
		const unsigned char *base = d.data();
		auto I = [](const unsigned char *p) { int v; memcpy(&v, p, 4); return v; };
		auto F = [](const unsigned char *p) { float v; memcpy(&v, p, 4); return v; };
		auto U16 = [](const unsigned char *p) { unsigned short v; memcpy(&v, p, 2); return (int)v; };

		for (int o = 0; o + 20 <= L[1][1]; o += 20)
		{
			const unsigned char *p = base + L[1][0] + o;
			planes.push_back({ { F(p), F(p + 4), F(p + 8) }, F(p + 12) });
		}
		const int nodeSize = bsp2 ? 44 : rmq ? 32 : 24, leafSize = bsp2 ? 44 : rmq ? 32 : 28;
		const int numNodes = L[5][1] / nodeSize, numLeafs = L[10][1] / leafSize;
		for (int i = 0; i < numNodes; i++)
		{
			const unsigned char *p = base + L[5][0] + i * nodeSize;
			node_t n;
			n.plane = I(p);
			for (int k = 0; k < 2; k++)
			{
				if (bsp2 || rmq)
					n.child[k] = I(p + 4 + k * 4);
				else
				{	// more than 32767 nodes fit: whatever is past them counts leafs down from 65535
					const int c = U16(p + 4 + k * 2);
					n.child[k] = c < numNodes ? c : c - 65536;
				}
			}
			nodes.push_back(n);
		}
		for (int i = 0; i < numLeafs; i++)
		{
			const unsigned char *p = base + L[10][0] + i * leafSize;
			leaf_t l;
			l.contents = I(p);
			l.visofs = I(p + 4);
			const unsigned char *m = p + 8 + (bsp2 ? 24 : 12);
			l.first = (bsp2 || rmq) ? I(m) : U16(m);
			l.count = (bsp2 || rmq) ? I(m + 4) : U16(m + 2);
			leafs.push_back(l);
		}
		const int ms = (bsp2 || rmq) ? 4 : 2;
		for (int o = 0; o + ms <= L[11][1]; o += ms)
			marks.push_back(ms == 4 ? I(base + L[11][0] + o) : U16(base + L[11][0] + o));
		vis.assign(base + L[4][0], base + L[4][0] + L[4][1]);
		const int ms2 = hexen2 ? 80 : 64;	// Hexen II's submodels have 8 headnodes
		for (int o = 0; o + ms2 <= L[14][1]; o += ms2)
		{
			const unsigned char *p = base + L[14][0] + o;
			model_t m;
			for (int k = 0; k < 3; k++)
			{
				m.mins[k] = F(p + k * 4);
				m.maxs[k] = F(p + 12 + k * 4);
			}
			m.head = I(p + 36);
			m.first = I(p + ms2 - 8);
			m.count = I(p + ms2 - 4);
			if (!o)
				numVisLeafs = I(p + ms2 - 12);
			models.push_back(m);
		}
		if (numVisLeafs < 0 || numVisLeafs >= (int)leafs.size())
			numVisLeafs = leafs.empty() ? 0 : (int)leafs.size() - 1;
		return !nodes.empty() && !models.empty();
	}

	// 0 is the solid outside (and the inside of walls)
	int LeafAt(const float p[3]) const
	{
		int n = models.empty() ? -1 : models[0].head;
		for (size_t guard = 0; n >= 0; guard++)
		{
			if (n >= (int)nodes.size() || nodes[n].plane < 0 || nodes[n].plane >= (int)planes.size() || guard > nodes.size())
				return 0;
			const plane_t &pl = planes[nodes[n].plane];
			const float d = p[0] * pl.n[0] + p[1] * pl.n[1] + p[2] * pl.n[2] - pl.dist;
			n = nodes[n].child[d < 0];
		}
		const int leaf = -1 - n;
		return leaf < (int)leafs.size() && leafs[leaf].contents != -2 ? leaf : 0;
	}

	// a flag per leaf; returns how many are visible. from inside a wall everything is
	int LeafsFrom(int leaf, std::vector<char> &seen) const
	{
		seen.assign(leafs.size(), 0);
		if (seen.empty())
			return 0;
		if (leaf <= 0 || leaf > numVisLeafs || leafs[leaf].visofs < 0 || !HasVis())
		{
			for (int i = 1; i <= numVisLeafs; i++)
				seen[i] = 1;
			return numVisLeafs;
		}
		int count = 0;
		size_t at = leafs[leaf].visofs;
		for (int bit = 0; bit < numVisLeafs && at < vis.size();)
		{
			const unsigned char b = vis[at++];
			if (!b)
			{	// a run of leafs that can't be seen, 8 to a byte
				if (at >= vis.size() || !vis[at])
					break;
				bit += 8 * vis[at++];
				continue;
			}
			for (int k = 0; k < 8 && bit + k < numVisLeafs; k++)
				if (b & (1 << k))
				{
					seen[bit + k + 1] = 1;
					count++;
				}
			bit += 8;
		}
		if (!seen[leaf])
		{
			seen[leaf] = 1;
			count++;
		}
		return count;
	}

	// a flag per face: the world's by the leafs' lists, brush entities' by the leafs their box touches
	void FacesFrom(const std::vector<char> &seen, size_t numFaces, std::vector<char> &shown) const
	{
		shown.assign(numFaces, 0);
		for (size_t i = 1; i < leafs.size() && i < seen.size(); i++)
		{
			if (!seen[i])
				continue;
			for (int k = 0; k < leafs[i].count; k++)
			{
				const long long at = (long long)leafs[i].first + k;
				if (at < 0 || at >= (long long)marks.size())
					break;
				if (marks[at] >= 0 && (size_t)marks[at] < numFaces)
					shown[marks[at]] = 1;
			}
		}
		for (size_t m = 1; m < models.size(); m++)
			if (BoxSeen(models[m], seen))
				for (long long f = models[m].first; f < (long long)models[m].first + models[m].count; f++)
					if (f >= 0 && f < (long long)numFaces)
						shown[(size_t)f] = 1;
	}

private:
	struct plane_t { float n[3], dist; };
	struct node_t { int plane, child[2]; };
	struct leaf_t { int contents, visofs, first, count; };
	struct model_t { float mins[3], maxs[3]; int head, first, count; };
	std::vector<plane_t> planes;
	std::vector<node_t> nodes;
	std::vector<leaf_t> leafs;
	std::vector<int> marks;
	std::vector<unsigned char> vis;
	std::vector<model_t> models;
	int numVisLeafs = 0;

	bool BoxSeen(const model_t &m, const std::vector<char> &seen) const
	{
		std::vector<int> todo(1, models[0].head);
		for (size_t guard = 0; !todo.empty() && guard < nodes.size() * 2 + 2; guard++)
		{
			const int n = todo.back();
			todo.pop_back();
			if (n < 0)
			{
				if ((size_t)(-1 - n) < seen.size() && seen[-1 - n])
					return true;
				continue;
			}
			if (n >= (int)nodes.size() || nodes[n].plane < 0 || nodes[n].plane >= (int)planes.size())
				continue;
			const plane_t &pl = planes[nodes[n].plane];
			float lo = -pl.dist, hi = -pl.dist;
			for (int k = 0; k < 3; k++)
			{
				lo += pl.n[k] * (pl.n[k] > 0 ? m.mins[k] : m.maxs[k]);
				hi += pl.n[k] * (pl.n[k] > 0 ? m.maxs[k] : m.mins[k]);
			}
			if (hi >= 0)
				todo.push_back(nodes[n].child[0]);
			if (lo <= 0)
				todo.push_back(nodes[n].child[1]);
		}
		return false;
	}
};
