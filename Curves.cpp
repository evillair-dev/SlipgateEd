//==============================
//	Curves.cpp
//==============================
// Generate > Pipe: one selected brush makes a straight pipe along its long side; two brushes laid
// out as an L (or three: two legs and a corner block) make a bent pipe through their centre lines.
// Legs that stop short of the corner leave a gap, which sets the bend radius. The
// section fits the brushes: 4 sides is the box section itself, more is an n-sided ellipse; filled or
// hollow. A bend step's faces are mirror images across its middle plane, so every face is flat and
// every piece convex. Textures: the first selected leg leads, and its texture runs on around the bend and down
// the other leg, turned to it. Build = one undo step,
// one group

#include "pre.h"
#include "qe3.h"
#include "map.h"
#include "select.h"
#include "face.h"
#include "brush.h"
#include "Command.h"
#include "CmdAddRemove.h"
#include "Groups.h"
#include "Theme.h"
#include "Window.h"
#include "Log.h"
#include "Curves.h"
#include <commctrl.h>
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

bool Curves::active = false;

namespace
{
	enum { ID_SIDES = 4501, ID_BENDR, ID_STEPS, ID_THICK, ID_SNAP, ID_HOLLOW, ID_TEXB, ID_INFO, ID_SPIN = 100 };

	HWND g_dlg = NULL;
	bool ready = false, setting = false, refused = false;
	std::string info;

	// settings, kept between uses in a session
	int sides = 8, bendR = 0, steps = 4, thick = 8, snap = 1;
	bool hollow = false;
	const bool texFromB = false;	// the first selected leg (A) leads the texture

	// the path, from the selected brushes
	bool havePath = false, bent = false;
	bool keepLegs = false;		// the legs stop short of the corner: the gap sets the bend radius
	vec3 farA, farB, corner;	// leg A runs farA -> corner, leg B corner -> farB (straight: farA -> farB)
	vec3 nearA, nearB;			// keepLegs: where the legs end, on their centre lines
	vec3 dA, dB, bAx;			// leg directions (unit), the section's second axis
	float ra = 16, rb = 16;		// section half sizes: across the bend plane, along bAx
	Brush *legA = nullptr, *legB = nullptr;
	std::vector<Brush*> extras;	// selected brushes that are not legs (a corner block)

	// one convex piece: its corners and its faces (corner indices, any winding). kind: 0 straight on
	// leg A, 1 straight on leg B, 2 bend step (phi = its middle angle)
	struct Piece
	{
		std::vector<vec3> v;
		std::vector<std::vector<int>> f;
		int kind = 0;
		double phi = 0;
		// the tube's own faces (around the outside or inside): where they start around the section,
		// -1 for the rest. Their corners are listed start ring a0 a1, then end ring b1 b0
		std::vector<float> around;
		vec3 cA, cB;			// the ring centres
		float sA = 0, sB = 0;	// distance along the centre line at those rings
	};

	// running distance round a ring, at each corner
	std::vector<float> Perimeter(const std::vector<vec3> &r)
	{
		std::vector<float> per(1, 0.0f);
		for (size_t k = 0; k < r.size(); k++)
			per.push_back(per.back() + glm::length(r[(k + 1) % r.size()] - r[k]));
		return per;
	}

	float Snap(float x) { return snap > 1 ? std::round(x / snap) * snap : std::round(x); }

	vec3 Axis(int i) { vec3 a(0); a[i] = 1; return a; }

	bool TakePath()
	{
		if (!(Selection::g_selMode == sel_brush && Selection::HasBrushes() && Selection::OnlyWorldBrushes()))
			return false;
		std::vector<Brush*> br;
		for (Brush *b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = b->Next())
			br.push_back(b);
		if (br.size() > 3)
			return false;
		std::reverse(br.begin(), br.end());	// selecting adds at the head: first selected first
		extras.clear();
		if (br.size() == 3)
		{	// two legs and a corner block: the corner is the least stretched one, and goes
			auto stretch = [](Brush *b) {
				vec3 d = vec3(b->maxs) - vec3(b->mins);
				float s[3] = { d.x, d.y, d.z };
				std::sort(s, s + 3);
				return s[2] / std::max(1.0f, s[1]);
			};
			auto it = std::min_element(br.begin(), br.end(), [&](Brush *a, Brush *b) { return stretch(a) < stretch(b); });
			extras.push_back(*it);
			br.erase(it);
		}
		vec3 mn[2], mx[2], c[2], sz[2];
		int ax[2];
		for (size_t i = 0; i < br.size(); i++)
		{
			mn[i] = glm::round(vec3(br[i]->mins));
			mx[i] = glm::round(vec3(br[i]->maxs));
			c[i] = (mn[i] + mx[i]) * 0.5f;
			sz[i] = mx[i] - mn[i];
			ax[i] = sz[i].x >= sz[i].y && sz[i].x >= sz[i].z ? 0 : (sz[i].y >= sz[i].z ? 1 : 2);
		}
		legA = br[0];
		legB = br.size() > 1 ? br[1] : br[0];
		if (br.size() == 1)
		{	// straight, along the long side; the section's second axis is the next one round
			const int a = ax[0], n = a == 2 ? 0 : (a == 0 ? 1 : 0), b = 3 - a - n;
			bent = keepLegs = false;
			farA = glm::round(c[0]); farA[a] = mn[0][a];
			farB = glm::round(c[0]); farB[a] = mx[0][a];
			dA = dB = Axis(a);
			bAx = Axis(b);
			ra = sz[0][n] / 2;
			rb = sz[0][b] / 2;
			havePath = true;
			return true;
		}
		if (ax[0] == ax[1])
			return false;	// not an L
		const int a1 = ax[0], a2 = ax[1], a3 = 3 - a1 - a2;
		bent = true;
		corner[a1] = c[1][a1];
		corner[a2] = c[0][a2];
		corner[a3] = (c[0][a3] + c[1][a3]) * 0.5f;
		corner = glm::round(corner);
		farA = corner;
		farA[a1] = std::fabs(mn[0][a1] - corner[a1]) > std::fabs(mx[0][a1] - corner[a1]) ? mn[0][a1] : mx[0][a1];
		farB = corner;
		farB[a2] = std::fabs(mn[1][a2] - corner[a2]) > std::fabs(mx[1][a2] - corner[a2]) ? mn[1][a2] : mx[1][a2];
		if (glm::length(corner - farA) < 1 || glm::length(farB - corner) < 1)
			return false;
		dA = glm::normalize(corner - farA);
		dB = glm::normalize(farB - corner);
		bAx = Axis(a3);
		ra = std::min(sz[0][a2], sz[1][a1]) / 2;	// across: leg A's size along B, and the other way
		rb = std::min(sz[0][a3], sz[1][a3]) / 2;
		// the legs' ends nearest the corner; both short of it = the bend fills the gap
		nearA = farA; nearA[a1] = farA[a1] == mn[0][a1] ? mx[0][a1] : mn[0][a1];
		nearB = farB; nearB[a2] = farB[a2] == mn[1][a2] ? mx[1][a2] : mn[1][a2];
		keepLegs = glm::dot(corner - nearA, dA) >= 1 && glm::dot(nearB - corner, dB) >= 1;
		havePath = true;
		return true;
	}

	// the section ring at a point: n is the across direction, the ring starts half a side round so
	// a flat side faces each axis; 4 sides = the box section exactly
	void Ring(const vec3 &p, const vec3 &n, float sa, float sb, std::vector<vec3> &out)
	{
		out.clear();
		const double pi = 3.14159265358979, k4 = sides == 4 ? std::sqrt(2.0) : 1.0;
		for (int k = 0; k < sides; k++)
		{
			const double t = (k + 0.5) * 2 * pi / sides;
			// the section is snapped, not the points: every ring is the same shape, so the bend's faces
			// stay exactly flat and neighbours meet. the leg rings land on the grid; the rings inside
			// the bend can't, at angles that aren't square
			out.push_back(p + n * Snap((float)(sa * k4 * std::cos(t))) + bAx * Snap((float)(sb * k4 * std::sin(t))));
		}
	}

	// the pieces between two rings
	void Between(const vec3 &p0, const vec3 &n0, const vec3 &p1, const vec3 &n1, int kind, double phi, float sA, float sB, std::vector<Piece> &out)
	{
		std::vector<vec3> o0, o1, i0, i1;
		Ring(p0, n0, ra, rb, o0);
		Ring(p1, n1, ra, rb, o1);
		const int m = sides;
		const std::vector<float> perO = Perimeter(o0);
		auto base = [&](Piece &pc) { pc.kind = kind; pc.phi = phi; pc.cA = p0; pc.cB = p1; pc.sA = sA; pc.sB = sB; };
		if (!hollow)
		{
			Piece pc;
			base(pc);
			pc.v = o0;
			pc.v.insert(pc.v.end(), o1.begin(), o1.end());
			std::vector<int> c0, c1;
			for (int k = 0; k < m; k++) { c0.push_back(k); c1.push_back(m + k); }
			pc.f.push_back(c0);
			pc.f.push_back(c1);
			pc.around = { -1, -1 };
			for (int k = 0; k < m; k++)
			{
				pc.f.push_back({ k, (k + 1) % m, m + (k + 1) % m, m + k });
				pc.around.push_back(perO[k]);
			}
			out.push_back(pc);
			return;
		}
		Ring(p0, n0, ra - thick, rb - thick, i0);
		Ring(p1, n1, ra - thick, rb - thick, i1);
		const std::vector<float> perI = Perimeter(i0);
		for (int k = 0; k < m; k++)
		{
			const int k2 = (k + 1) % m;
			Piece pc;
			base(pc);
			pc.v = { o0[k], o0[k2], i0[k2], i0[k], o1[k], o1[k2], i1[k2], i1[k] };
			pc.f = { { 0, 1, 2, 3 }, { 4, 5, 6, 7 }, { 0, 1, 5, 4 }, { 1, 2, 6, 5 }, { 3, 2, 6, 7 }, { 3, 0, 4, 7 } };
			pc.around = { -1, -1, perO[k], -1, perI[k], -1 };
			out.push_back(pc);
		}
	}

	// the bend's centre-line radius: with the legs kept it is the gap (the shorter side)
	int BendR()
	{
		if (keepLegs)
			return (int)std::floor(std::min(glm::dot(corner - nearA, dA), glm::dot(nearB - corner, dB)));
		return std::max((int)std::ceil(ra) + 1, bendR);
	}
	vec3 BendCentre() { return corner - dA * (float)BendR() + dB * (float)BendR(); }

	bool Shapes(std::vector<Piece> &out)
	{
		out.clear();
		if (!havePath || ra < 2 || rb < 2)
			return false;
		if (hollow && (ra - thick < 1 || rb - thick < 1))
			return false;
		if (!bent)
		{
			const vec3 n = glm::cross(bAx, dA);
			Between(farA, n, farB, n, 0, 0, 0, glm::length(farB - farA), out);
			return true;
		}
		const float R = (float)BendR();
		if (R < ra + 1)
			return false;
		const vec3 startA = farA, endB = farB;
		const float lenA = glm::dot(corner - startA, dA), lenB = glm::dot(endB - corner, dB);
		if (R > lenA || R > lenB)
			return false;
		const vec3 s1 = corner - dA * R, s2 = corner + dB * R, o = s1 + dB * R;
		// across direction points out of the bend: -dB on leg A, dA on leg B
		float run = 0;	// along the centre line
		if (lenA - R >= 1)
		{
			Between(startA, -dB, s1, -dB, 0, 0, run, run + (lenA - R), out);
			run += lenA - R;
		}
		const double half = 3.14159265358979 / 2;
		for (int k = 0; k < steps; k++)
		{
			const double f0 = half * k / steps, f1 = half * (k + 1) / steps;
			const vec3 n0 = -dB * (float)std::cos(f0) + dA * (float)std::sin(f0);
			const vec3 n1 = -dB * (float)std::cos(f1) + dA * (float)std::sin(f1);
			const float step = glm::length((o + n1 * R) - (o + n0 * R));
			Between(o + n0 * R, n0, o + n1 * R, n1, 2, (f0 + f1) / 2, run, run + step, out);
			run += step;
		}
		if (lenB - R >= 1)
			Between(s2, dA, endB, dA, 1, 0, run, run + (lenB - R), out);
		return !out.empty();
	}

	void Compute()
	{
		refused = false;
		sides = std::max(3, std::min(64, sides));
		steps = std::max(1, std::min(32, steps));
		std::vector<Piece> ps;
		if (!havePath)
			info = "select 1 brush, or an L of 2-3";
		else if (hollow && (ra - thick < 1 || rb - thick < 1))
			info = "wall too thick";
		else if (bent && BendR() < ra + 1)
			info = keepLegs ? "gap too small" : "bend radius too small";
		else if (!Shapes(ps))
			info = keepLegs ? "too small" : "bend radius too big";
		else
		{
			info = std::to_string(ps.size()) + " brushes";
			return;
		}
		refused = true;
	}

	// ---- textures: every face takes the leg face that points the same way. a bend step takes it
	// turned round the bend and slid along by the arc length, so the texture runs on around the curve;
	// the first half of the bend continues leg A, the second half leg B (one seam, in the middle) ----
	vec3 Rot(const vec3 &v, double a)
	{	// turns dA toward dB, about bAx
		const float c = (float)std::cos(a), s = (float)std::sin(a);
		const float x = glm::dot(v, dA), y = glm::dot(v, dB), z = glm::dot(v, bAx);
		return bAx * z + dA * (x * c - y * s) + dB * (x * s + y * c);
	}
	mat4 Move(const vec3 &t) { mat4 m(1.0f); m[3] = glm::vec4(t, 1); return m; }
	mat4 RotM(double a)
	{
		mat4 m(1.0f);
		for (int i = 0; i < 3; i++)
			m[i] = glm::vec4(Rot(Axis(i), a), 0);
		return m;
	}

	mat4 Shear(const vec3 &a, const vec3 &b, float k)
	{	// v + k * a * (b . v)
		mat4 m(1.0f);
		for (int j = 0; j < 3; j++)
			for (int i = 0; i < 3; i++)
				m[j][i] += k * a[i] * b[j];
		return m;
	}

	Face *TexFor(const Piece &p, const vec3 &normal, const vec3 &centroid)
	{
		Brush *leg = legA;
		vec3 look = normal;
		mat4 m(1.0f);
		bool turn = false;
		if (bent)
		{	// one leg leads: its texture runs on around the bend and down the other leg
			const double quarter = 3.14159265358979 / 2;
			const double phi = p.kind == 0 ? 0 : (p.kind == 1 ? quarter : p.phi);
			const vec3 o = BendCentre();
			// the standard (id) format can't hold a skew, so there every face turns rigidly (small slips
			// at the seams). Valve 220 gets the exact map: turned, slid on by each point's own arc
			// length (a shear), and with the step's chord stretched back to the arc (across by
			// 1/cos, along by x/sin of the half step), so every seam matches exactly, legs included
			const bool flat = !g_map.valve220;
			const double xh = p.kind == 2 ? quarter / steps / 2 : 0;
			auto chord = [&](const vec3 &radial, const vec3 &along) {
				const float c = (float)std::cos(xh), sn = xh > 1e-6 ? (float)(std::sin(xh) / xh) : 1.0f;
				mat4 k(1.0f);
				for (int j = 0; j < 3; j++)
					for (int i = 0; i < 3; i++)
						k[j][i] += (c - 1) * radial[i] * radial[j] + (sn - 1) * along[i] * along[j];
				return k;
			};
			const float rc = glm::length((centroid - o) - bAx * glm::dot(centroid - o, bAx));
			if (!texFromB)
			{
				leg = legA;
				if (p.kind != 0)
				{	// turned on by phi and slid on by the arc length at each point's own radius (a shear),
					// so neighbouring steps agree all along their shared edges
					look = Rot(normal, -phi);
					// the straight leg after the bend is turned and slid by the centre line's arc only, so
					// it stays an ordinary unskewed texture (a small slip along the grain at that joint)
					if (p.kind == 1)
						m = Move(o) * RotM(phi) * Move(-o) * Move(-dA * (float)(phi * BendR()));
					else
					m = flat ? Move(o) * RotM(phi) * Move(-o) * Move(-dA * (float)(phi * rc))
						: Move(o) * RotM(phi) * chord(dB, dA) * Shear(dA, dB, (float)phi) * Move(-o);
					turn = true;
				}
			}
			else
			{
				leg = legB;
				if (p.kind != 1)
				{	// turned back by what is left of the bend
					const double left = quarter - phi;
					look = Rot(normal, left);
					m = flat ? Move(o) * RotM(-left) * Move(-o) * Move(dB * (float)(left * rc))
						: Move(o) * RotM(-left) * chord(dA, dB) * Shear(dB, dA, (float)left) * Move(-o);
					turn = true;
				}
			}
		}
		Face *best = nullptr;
		float bd = -2;
		for (Face *f = leg->faces; f; f = f->fnext)
		{
			// a slanted face can sit exactly between two box faces: rounding noise must not pick one
			// for the leg and the other for the bend, so a near tie keeps the first face found
			const float d = glm::dot(vec3(f->plane.normal), look);
			if (d > bd + 0.001f) { bd = d; best = f; }
		}
		if (!best)
			return nullptr;
		Face *src = new Face(best);
		if (turn)
			src->Transform(m, true);
		return src;
	}

	// Valve 220: the pipe's own faces are wrapped like Quarry's pipes. Around the section the texture
	// runs on from face to face by the distance round it; along the pipe it runs by the distance along
	// the centre line, so every ring sits at one texture row. The axes stay square on every face (no
	// skew), straight lengths are laid plain, and each bend face fits its two ring edges exactly. The
	// texture, its scale, and which way it runs come from the main leg's side face
	Face *TubeTex(const Piece &pc, float around, const std::vector<vec3> &pts, const vec3 &outN)
	{
		Face *side = nullptr;
		float bd = -2;
		for (Face *f = legA->faces; f; f = f->fnext)
		{	// the main leg's side that faces most like the start of this pipe's first face
			const float d = -std::fabs(glm::dot(vec3(f->plane.normal), dA));
			if (d > bd + 0.001f) { bd = d; side = f; }
		}
		if (!side)
			return nullptr;
		Face *src = new Face(side);
		TexDef &td = src->texdef;
		dvec3 ax0 = td.valve ? td.axis[0] : dvec3(1, 0, 0), ax1 = td.valve ? td.axis[1] : dvec3(0, 1, 0);
		const bool uAlong = std::fabs(glm::dot(ax0, dvec3(dA))) >= std::fabs(glm::dot(ax1, dvec3(dA)));
		const int iAl = uAlong ? 0 : 1, iAr = 1 - iAl;
		const float scAl = td.scale[iAl] ? td.scale[iAl] : 1, scAr = td.scale[iAr] ? td.scale[iAr] : 1;

		const vec3 a0 = pts[0], a1 = pts[1], b1 = pts[2], b0 = pts[3];
		vec3 u = ((b0 + b1) - (a0 + a1)) * 0.5f;
		if (glm::length(u) < 0.001f) { delete src; return nullptr; }
		u = glm::normalize(u);
		const vec3 v = glm::normalize(glm::cross(u, outN));
		const float sgn = glm::dot(a1 - a0, v) >= 0 ? 1.0f : -1.0f;
		// along: the best square fit to sA on the start ring's corners and sB on the end ring's (exact on
		// straight lengths; a bend face's ring edges slant a little, so there it is within a unit or two)
		const float X[4] = { glm::dot(a0, u), glm::dot(a1, u), glm::dot(b1, u), glm::dot(b0, u) };
		const float T[4] = { pc.sA, pc.sA, pc.sB, pc.sB };
		const float mx = (X[0] + X[1] + X[2] + X[3]) / 4, mt = (T[0] + T[1] + T[2] + T[3]) / 4;
		float sxx = 0, sxt = 0;
		for (int k = 0; k < 4; k++) { sxx += (X[k] - mx) * (X[k] - mx); sxt += (X[k] - mx) * (T[k] - mt); }
		const float al = sxx > 1e-6f ? sxt / sxx : 1.0f;
		// around: exact. the long edges are parallel, so stretching across by edge / width puts the
		// running distance round the section on both of them
		const float E = glm::length(a1 - a0), W = std::fabs(glm::dot(a1 - a0, v));
		const float st = W > 0.001f ? E / W : 1.0f;
		// texture = p . axis / scale + shift
		td.valve = true;
		td.rotate = 0;
		td.axis[iAl] = dvec3(u);
		td.scale[iAl] = scAl / al;
		td.shift[iAl] = (mt - al * mx) / scAl;
		td.axis[iAr] = dvec3(v * sgn);
		td.scale[iAr] = scAr / st;
		td.shift[iAr] = (around - glm::dot(a0, v * sgn) * st) / scAr;
		return src;
	}

	void MakeFace(Brush *b, const Piece &pc, int fi, const vec3 &c0, const std::vector<vec3> &pts)
	{
		vec3 mid(0);
		for (auto &p : pts) mid += p;
		mid /= (float)pts.size();
		const int m = (int)pts.size();
		vec3 p0 = pts[0], p1 = pts[m / 3], p2 = pts[(2 * m) / 3];	// spread out, for a steady plane
		if (m == 4) { p1 = pts[1]; p2 = pts[2]; }
		vec3 n = glm::cross(p0 - p1, p2 - p1);
		if (glm::dot(n, mid - c0) < 0)
			std::swap(p0, p2);
		auto onGrid = [](const vec3 &v) { return glm::length(v - glm::round(v)) < 0.001f; };
		if (!(onGrid(p0) && onGrid(p1) && onGrid(p2)))
		{	// off the grid (inside the bend): the plane points pushed far apart on the plane, so
			// rounding them tilts it the least
			const float span = std::max({ glm::length(p0 - mid), glm::length(p1 - mid), glm::length(p2 - mid), 1.0f });
			const float k = std::max(1.0f, std::round(256.0f / span));
			p0 = mid + (p0 - mid) * k;
			p1 = mid + (p1 - mid) * k;
			p2 = mid + (p2 - mid) * k;
		}
		vec3 out = mid - c0;
		if (glm::length(n) > 0.0001f)
		{
			out = glm::normalize(n);
			if (glm::dot(out, mid - c0) < 0)
				out = -out;
		}
		Face *src = nullptr;
		if (g_map.valve220 && fi < (int)pc.around.size() && pc.around[fi] >= 0 && pts.size() == 4)
			src = TubeTex(pc, pc.around[fi], pts, out);
		if (!src)
			src = TexFor(pc, out, mid);
		if (!src)
			return;
		Face *f = new Face(b, src);
		delete src;
		f->plane.FromPoints(p0, p1, p2);
	}

	Brush *MakeBrush(const Piece &p)
	{
		vec3 c0(0);
		for (auto &v : p.v) c0 += v;
		c0 /= (float)p.v.size();
		Brush *b = new Brush();
		b->owner = g_map.world;
		for (int fi = 0; fi < (int)p.f.size(); fi++)
		{
			std::vector<vec3> pts;
			for (int i : p.f[fi]) pts.push_back(p.v[i]);
			MakeFace(b, p, fi, c0, pts);
		}
		if (!b->Build())
		{
			delete b;
			return nullptr;
		}
		return b;
	}

	class CmdCurve : public Command
	{
	public:
		CmdCurve(std::vector<Brush*> &made, std::vector<Brush*> &gone, const char *title) : Command(title)
		{
			selectOnDo = true;
			modifiesSelection = true;
			for (Brush *b : gone)
				cmdAR.RemovedBrush(b);
			for (Brush *b : made)
				cmdAR.AddedBrush(b);
			state = LIVE;
		}
	private:
		CmdAddRemove cmdAR;
		void Do_Impl() { cmdAR.Do(); }
		void Undo_Impl() { cmdAR.Undo(); }
		void Redo_Impl() { cmdAR.Redo(); }
		void Sel_Impl() { if (state == DONE) cmdAR.Select(); }
	};

	// ---- the panel ----
	int GetNum(HWND dlg, int id, int lo, int hi, int def)
	{
		char buf[32];
		GetDlgItemTextA(dlg, id, buf, sizeof buf);
		if (!buf[0] || (buf[0] == '-' && !buf[1]))
			return def;
		return std::max(lo, std::min(hi, atoi(buf)));
	}
	void SetNum(HWND dlg, int id, int v)
	{
		setting = true;
		SetDlgItemInt(dlg, id, (UINT)v, TRUE);
		setting = false;
	}
	void ReadFields(HWND dlg)
	{
		sides = GetNum(dlg, ID_SIDES, 3, 64, sides);
		bendR = GetNum(dlg, ID_BENDR, 1, 8192, bendR);
		steps = GetNum(dlg, ID_STEPS, 1, 32, steps);
		thick = GetNum(dlg, ID_THICK, 1, 2048, thick);
		snap = GetNum(dlg, ID_SNAP, 1, 64, snap);
		if (ready)
		{
			hollow = SendDlgItemMessage(dlg, ID_HOLLOW, BM_GETCHECK, 0, 0) == BST_CHECKED;
		}
	}
	void Refresh(HWND dlg)
	{
		ReadFields(dlg);
		TakePath();
		Compute();
		SetDlgItemTextA(dlg, ID_INFO, info.c_str());
		EnableWindow(GetDlgItem(dlg, IDOK), !refused);
		EnableWindow(GetDlgItem(dlg, ID_THICK), hollow);
		EnableWindow(GetDlgItem(dlg, ID_BENDR), bent && !keepLegs);	// kept legs: the gap sets it
		if (bent && keepLegs && GetFocus() != GetDlgItem(dlg, ID_BENDR))
			SetNum(dlg, ID_BENDR, BendR());
		EnableWindow(GetDlgItem(dlg, ID_STEPS), bent);
		InvalidateRect(dlg, NULL, FALSE);
		WndMain_UpdateWindows(W_SCENE);
	}
	void Step(HWND dlg, int id, int dir)
	{
		ReadFields(dlg);
		const int g = std::max(1, snap);
		switch (id)
		{
		case ID_SIDES: SetNum(dlg, id, std::max(3, std::min(64, sides + dir))); break;
		case ID_BENDR: SetNum(dlg, id, std::max(1, BendR() + dir * g)); break;
		case ID_STEPS: SetNum(dlg, id, std::max(1, std::min(32, steps + dir))); break;
		case ID_THICK: SetNum(dlg, id, std::max(1, thick + dir * g)); break;
		case ID_SNAP: SetNum(dlg, id, dir > 0 ? std::min(64, snap * 2) : std::max(1, snap / 2)); break;
		default: return;
		}
		Refresh(dlg);
	}

	void BuildIt(HWND dlg)
	{
		ReadFields(dlg);
		if (!TakePath())
		{
			Log::Warning("Pipe: select 1 brush, or 2-3 laid out as an L (legs + corner block).");
			return;
		}
		Compute();
		std::vector<Piece> ps;
		if (refused || !Shapes(ps))
			return;
		std::vector<Brush*> made;
		int bad = 0;
		for (auto &p : ps)
		{
			if (Brush *b = MakeBrush(p))
				made.push_back(b);
			else
				bad++;
		}
		if (made.empty())
		{
			MessageBeep(MB_ICONEXCLAMATION);
			Log::Warning("Pipe: no valid brushes were made.");
			return;
		}
		if (bad)
			Log::Warning(_S("Pipe: %i pieces were invalid and skipped.") << bad);
		Selection::DeselectAllFaces();
		Selection::g_selMode = sel_brush;
		std::vector<Brush*> gone = extras;		// the legs become the pipe
		gone.push_back(legA);
		if (legB != legA)
			gone.push_back(legB);
		g_cmdQueue.Complete(new CmdCurve(made, gone, "Pipe"));
		Groups::GroupSelected(false);
		if (Brush *f = g_brSelectedBrushes.Next(); f != &g_brSelectedBrushes && f->group)
		{
			Groups::names[f->group] = "Pipe";
			Groups::dirty = true;
		}
		Log::Print(_S("Pipe: %i brushes") << (int)made.size());
		if (bent && !g_cfgEditor.BrushPrecision)
			Log::Warning("Pipe: the bend's inner rings are off the grid, and rounding their planes leaves small seams. Prefs > Use Brush Float Precision keeps them exact.");
		Curves::Close();
	}

	INT_PTR CALLBACK CurveProc(HWND dlg, UINT msg, WPARAM wParam, LPARAM lParam)
	{
		const int pad = 12, rowH = 22, rowGap = 5, labelW = 84, fieldW = 56, btnW = 70, btnH = 24, btnGap = 8, footerH = btnH + 16;
		switch (msg)
		{
		case WM_INITDIALOG:
		{
			ready = false;
			SetWindowTextA(dlg, "Pipe");
			const int rows = 6, clientW = 270;
			const int clientH = pad + rows * (rowH + rowGap) + footerH;
			RECT wr = { 0, 0, clientW, clientH };
			AdjustWindowRectEx(&wr, GetWindowLong(dlg, GWL_STYLE), FALSE, GetWindowLong(dlg, GWL_EXSTYLE));
			RECT around;
			GetWindowRect(g_hwndMain, &around);
			SetWindowPos(dlg, HWND_TOP, (around.left + around.right - (wr.right - wr.left)) / 2, (around.top + around.bottom - (wr.bottom - wr.top)) / 2,
				wr.right - wr.left, wr.bottom - wr.top, SWP_NOACTIVATE);	// the middle of the editor
			HINSTANCE inst = GetModuleHandle(NULL);
			std::vector<HWND> all;
			int y = pad;
			struct Row { const char *label; int id; int val; };
			const Row rowsDef[] = { { "Sides", ID_SIDES, sides }, { "Bend radius", ID_BENDR, BendR() }, { "Bend steps", ID_STEPS, steps },
				{ "Wall", ID_THICK, thick }, { "Vertex snap", ID_SNAP, snap } };
			for (const Row &r : rowsDef)
			{
				char val[32];
				snprintf(val, sizeof val, "%d", r.val);
				all.push_back(CreateWindowExA(0, "STATIC", r.label, WS_CHILD | WS_VISIBLE | SS_CENTERIMAGE, pad, y, labelW, rowH, dlg, (HMENU)(INT_PTR)-1, inst, NULL));
				HWND f = CreateWindowExA(0, "EDIT", val, WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL, pad + labelW, y, fieldW, rowH, dlg, (HMENU)(INT_PTR)r.id, inst, NULL);
				SendMessage(f, EM_SETLIMITTEXT, 4, 0);
				all.push_back(f);
				HWND sp = CreateWindowExA(0, UPDOWN_CLASSA, "", WS_CHILD | WS_VISIBLE | UDS_ARROWKEYS | UDS_NOTHOUSANDS, pad + labelW + fieldW + 2, y, 18, rowH, dlg, (HMENU)(INT_PTR)(ID_SPIN + r.id), inst, NULL);
				SendMessage(sp, UDM_SETBUDDY, (WPARAM)f, 0);
				SendMessage(sp, UDM_SETRANGE32, -1000000, 1000000);
				y += rowH + rowGap;
			}
			all.push_back(CreateWindowExA(0, "BUTTON", "Hollow", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX, pad, y, clientW - 2 * pad, rowH, dlg, (HMENU)(INT_PTR)ID_HOLLOW, inst, NULL));
			const int by = clientH - footerH + (footerH - btnH) / 2, bx = clientW - pad - 2 * btnW - btnGap;
			all.push_back(CreateWindowExA(0, "STATIC", "", WS_CHILD | WS_VISIBLE | SS_CENTERIMAGE, pad, by, bx - pad - 4, btnH, dlg, (HMENU)(INT_PTR)ID_INFO, inst, NULL));
			all.push_back(CreateWindowExA(0, "BUTTON", "Build", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, bx, by, btnW, btnH, dlg, (HMENU)(INT_PTR)IDOK, inst, NULL));
			all.push_back(CreateWindowExA(0, "BUTTON", "Cancel", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, bx + btnW + btnGap, by, btnW, btnH, dlg, (HMENU)(INT_PTR)IDCANCEL, inst, NULL));
			for (HWND c : all)
				SendMessage(c, WM_SETFONT, (WPARAM)Theme::UIFont(), FALSE);
			Theme::DarkDialog(dlg);
			Window::DarkTitleBar(dlg);
			SendDlgItemMessage(dlg, ID_HOLLOW, BM_SETCHECK, hollow ? BST_CHECKED : BST_UNCHECKED, 0);
			ready = true;
			Refresh(dlg);
			return TRUE;
		}
		case WM_PAINT:
		{
			PAINTSTRUCT ps;
			HDC dc = BeginPaint(dlg, &ps);
			RECT r, footer;
			GetClientRect(dlg, &r);
			footer = r;
			footer.top = r.bottom - footerH;
			Theme::Fill(dc, footer, Theme::Panel);
			EndPaint(dlg, &ps);
			return TRUE;
		}
		case WM_COMMAND:
			if (HIWORD(wParam) == EN_CHANGE)
			{
				if (ready && !setting)
					Refresh(dlg);
				return TRUE;
			}
			if (HIWORD(wParam) != BN_CLICKED)
				break;
			switch (LOWORD(wParam))
			{
			case IDOK:
				if (lParam)
					BuildIt(dlg);
				else
					Refresh(dlg);
				break;
			case ID_HOLLOW: case ID_TEXB: Refresh(dlg); break;
			case IDCANCEL: Curves::Close(); break;
			}
			return TRUE;
		case WM_MOUSEWHEEL:
		{
			HWND f = GetFocus();
			int id = f ? GetDlgCtrlID(f) : 0;
			if (id >= ID_SIDES && id <= ID_SNAP)
				Step(dlg, id, (short)HIWORD(wParam) > 0 ? 1 : -1);
			return TRUE;
		}
		case WM_NOTIFY:
		{
			NMHDR *nm = (NMHDR*)lParam;
			if (nm->code == UDN_DELTAPOS && nm->idFrom > ID_SPIN)
			{
				Step(dlg, (int)nm->idFrom - ID_SPIN, ((NMUPDOWN*)lParam)->iDelta > 0 ? 1 : -1);
				SetWindowLongPtr(dlg, DWLP_MSGRESULT, TRUE);
				return TRUE;
			}
			break;
		}
		case WM_CLOSE:
			Curves::Close();
			return TRUE;
		}
		INT_PTR result = 0;
		if (Theme::DialogMessage(dlg, msg, wParam, lParam, result))
		{
			if (msg == WM_CTLCOLORSTATIC && (HWND)lParam == GetDlgItem(dlg, ID_INFO))
				SetTextColor((HDC)wParam, refused ? RGB(255, 120, 110) : RGB(170, 170, 170));
			return result;
		}
		return FALSE;
	}
}

bool Curves::CanOpen()
{
	if (!(Selection::g_selMode == sel_brush && Selection::HasBrushes() && Selection::OnlyWorldBrushes()))
		return false;
	int n = 0;
	for (Brush *b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = b->Next())
		n++;
	return n <= 3;
}

void Curves::Open()
{
	if (g_dlg)
		return;
	if (!CanOpen() || !TakePath())
	{
		Log::Warning("Pipe: select 1 brush, or 2-3 laid out as an L (legs + corner block).");
		return;
	}
	bendR = (int)std::lround(ra * 1.5f);	// a fresh bend for these brushes
	struct alignas(4) { DLGTEMPLATE t; WORD menu, cls, title, pad; } tpl = {};
	tpl.t.style = WS_POPUP | WS_CAPTION | WS_CLIPCHILDREN | WS_SYSMENU | WS_VISIBLE | DS_SETFOREGROUND;
	g_dlg = CreateDialogIndirectParamA(GetModuleHandle(NULL), &tpl.t, g_hwndMain, CurveProc, 0);
	active = g_dlg != NULL;
	if (g_dlg)
		WndMain_UpdateWindows(W_SCENE);
}

bool Curves::Message(MSG *msg)
{
	if (!g_dlg)
		return false;
	if (msg->message == WM_KEYDOWN && msg->wParam == VK_RETURN && msg->hwnd && IsChild(g_dlg, msg->hwnd))
	{
		char cls[16] = "";
		GetClassNameA(msg->hwnd, cls, sizeof cls);
		if (!_stricmp(cls, "Edit"))
		{
			Refresh(g_dlg);
			return true;
		}
	}
	return IsDialogMessage(g_dlg, msg) != 0;
}

void Curves::Close()
{
	active = false;
	havePath = false;
	if (g_dlg)
	{
		HWND d = g_dlg;
		g_dlg = NULL;
		DestroyWindow(d);
	}
	WndMain_UpdateWindows(W_SCENE);
}

void Curves::DrawGhost(bool fill)
{
	if (!active || !havePath)
		return;
	TakePath();		// follows the brushes while they are moved or resized
	std::vector<Piece> ps;
	if (!Shapes(ps))
		return;

	glPushAttrib(GL_ENABLE_BIT | GL_CURRENT_BIT | GL_DEPTH_BUFFER_BIT | GL_COLOR_BUFFER_BIT | GL_POLYGON_BIT | GL_LINE_BIT);
	glDisable(GL_TEXTURE_1D);
	glDisable(GL_TEXTURE_2D);
	glDisable(GL_CULL_FACE);
	glDisable(GL_LIGHTING);
	glDisable(GL_FOG);
	glDisable(GL_ALPHA_TEST);
	glDisable(GL_STENCIL_TEST);
	glDisable(GL_LINE_STIPPLE);
	glDisable(GL_POLYGON_STIPPLE);
	glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
	glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
	glShadeModel(GL_FLAT);
	glDepthFunc(GL_LEQUAL);
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	glDepthMask(GL_FALSE);
	glLineWidth(1.0f);

	for (int dpass = 0; dpass < (fill ? 2 : 1); dpass++)
	{
		const bool seen = dpass == 0 && fill;	// a faint copy that ignores depth, so the source brushes can't hide it
		if (seen) glDisable(GL_DEPTH_TEST); else glEnable(GL_DEPTH_TEST);
		const float aF = seen ? 0.16f : 0.42f, aL = seen ? 0.35f : 0.9f;
		for (int pass = 0; pass < (fill ? 2 : 1); pass++)
		{
			const bool filled = fill && pass == 0;
			for (const Piece &p : ps)
				for (auto &f : p.f)
				{
					if (filled)
					{
						vec3 n = glm::cross(p.v[f[1]] - p.v[f[0]], p.v[f[2]] - p.v[f[0]]);
						float len = glm::length(n);
						if (len > 0.001f) n /= len;
						const float sh = 0.4f + 0.7f * FakeShade(n);
						glColor4f(std::min(1.0f, 0.5f * sh), std::min(1.0f, 0.85f * sh), std::min(1.0f, sh), aF);
						glBegin(GL_POLYGON);
					}
					else
					{
						glColor4f(0.45f, 0.85f, 1.0f, aL);
						glBegin(GL_LINE_LOOP);
					}
					for (int i : f)
						glVertex3f(p.v[i].x, p.v[i].y, p.v[i].z);
					glEnd();
				}
		}
	}
	glPopAttrib();
}
