//==============================
//	BridgeMath.h
//==============================
#pragma once

// the geometry of Array > Arch Bridge, with no editor types in it so it can be tested on its own

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <array>
#include <cmath>
#include <cstdlib>
#include <set>
#include <vector>

namespace BridgeMath
{
	typedef glm::vec3 V3;
	typedef long long ll;
	typedef std::array<ll, 3> iv;

	inline iv ToI(const V3 &v) { return { (ll)std::llround(v.x), (ll)std::llround(v.y), (ll)std::llround(v.z) }; }
	inline iv Sub(const iv &a, const iv &b) { return { a[0] - b[0], a[1] - b[1], a[2] - b[2] }; }
	inline iv Cross(const iv &a, const iv &b) { return { a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0] }; }
	inline ll Dot(const iv &a, const iv &b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
	inline ll Gcd(ll a, ll b) { a = std::llabs(a); b = std::llabs(b); while (b) { ll t = a % b; a = b; b = t; } return a; }

	inline glm::quat Arc(V3 a, V3 b)
	{	// the shortest turn taking direction a onto direction b
		float c = glm::clamp(glm::dot(a, b), -1.0f, 1.0f);
		V3 ax = glm::cross(a, b);
		float l = glm::length(ax);
		if (l < 1e-6f)
		{
			if (c > 0) return glm::quat(1, 0, 0, 0);
			ax = std::fabs(a.x) < 0.9f ? glm::cross(a, V3(1, 0, 0)) : glm::cross(a, V3(0, 1, 0));
			return glm::angleAxis(3.14159265358979f, glm::normalize(ax));
		}
		return glm::angleAxis(std::acos(c), ax / l);
	}

	/*
	the cross sections. the path is a quadratic curve from A's center to B's center whose control
	point is where the two normal rays meet (two faces looking the same way: half the gap above
	them), so one cut makes a clean /\ . the ring is carried along the path and every ring is a
	miter between its two neighboring pieces, keeping the leg thickness the same. face A's corners
	fade into face B's on the way
	*/
	inline void Rings(const std::vector<V3> &fa, const std::vector<V3> &fb, V3 na, V3 nb, int cuts,
		std::vector<std::vector<V3>> &out)
	{
		out.clear();
		const int n = (int)fa.size();
		if (n < 3 || (int)fb.size() != n || cuts < 1)
			return;
		na = glm::normalize(na);
		nb = glm::normalize(nb);

		V3 ca(0), cb(0);
		for (int i = 0; i < n; i++) { ca += fa[i]; cb += fb[i]; }
		ca /= (float)n; cb /= (float)n;
		const V3 d = cb - ca;
		const float k = glm::length(d);
		if (k < 0.01f)
			return;
		const V3 mid = (ca + cb) * 0.5f;

		// control point: where the normal rays meet
		V3 C = mid;
		bool cubic = false;
		const float bb = glm::dot(na, nb);
		if (glm::dot(na, -nb) > 0.99f)
			C = mid;
		else if (1 - bb * bb < 1e-4f)
			C = mid + na * (k * 0.5f);
		else
		{
			V3 w = ca - cb;
			float dd = glm::dot(na, w), e = glm::dot(nb, w), den = 1 - bb * bb;
			float s = (bb * e - dd) / den, u = (e - bb * dd) / den;
			if (s > 0 && u > 0 && s < 4 * k && u < 4 * k && glm::length((ca + na * s) - (cb + nb * u)) < 0.05f * k)
				C = ((ca + na * s) + (cb + nb * u)) * 0.5f;
			else
				cubic = true;		// the rays never meet in front of the faces: a smooth curve that still leaves along each normal
		}

		const int S = cuts + 1;
		std::vector<V3> pts(S + 1);
		// two faces looking the same way: a semicircle over the gap, one point every 180/S degrees
		const V3 dp = d - na * glm::dot(d, na);
		const float rp = glm::length(dp) * 0.5f;
		const bool arch = glm::dot(na, nb) > 0.99f && rp > 1e-3f;
		for (int j = 0; j <= S; j++)
		{
			float t = (float)j / S, m = 1 - t;
			if (arch)
			{
				const float ph = 3.14159265358979f * t;
				pts[j] = ca + dp * 0.5f - (dp / (2 * rp)) * (rp * std::cos(ph)) + na * (rp * std::sin(ph) + glm::dot(d, na) * t);
			}
			else if (cubic)
			{
				const float h = k * 0.4f;
				const V3 p1 = ca + na * h, p2 = cb + nb * h;
				pts[j] = ca * (m * m * m) + p1 * (3 * m * m * t) + p2 * (3 * m * t * t) + cb * (t * t * t);
			}
			else if (cuts == 1)
				pts[j] = j == 0 ? ca : (j == 1 ? C : cb);
			else
				pts[j] = ca * (m * m) + C * (2 * m * t) + cb * (t * t);
		}
		std::vector<V3> dir(S);
		for (int j = 0; j < S; j++)
		{
			V3 dv = pts[j + 1] - pts[j];
			dir[j] = glm::length(dv) > 1e-6f ? glm::normalize(dv) : na;
		}
		auto segdir = [&](int j) { return dir[j < S ? j : S - 1]; };

		const glm::quat Q = Arc(dir[S - 1], -nb) * Arc(na, dir[S - 1]), Qinv = glm::inverse(Q);

		std::vector<V3> oa(n), ob(n);
		for (int i = 0; i < n; i++) { oa[i] = fa[i] - ca; ob[i] = fb[i] - cb; }
		// which corner of B goes with which of A, and how far B's section is turned about the path
		// relative to A's: B's corners are carried back into A's frame and every start corner and both
		// winding directions are tried; each is scored by how well one rigid turn plus a little
		// stretching lines the corners up
		std::vector<V3> obA(n);
		for (int i = 0; i < n; i++) obA[i] = Qinv * ob[i];
		V3 e1 = oa[0] - na * glm::dot(oa[0], na);
		if (glm::length(e1) < 1e-4f) e1 = glm::cross(na, std::fabs(na.x) < 0.9f ? V3(1, 0, 0) : V3(0, 1, 0));
		e1 = glm::normalize(e1);
		const V3 e2 = glm::cross(na, e1);
		auto angle = [&](const V3 &v) { return std::atan2(glm::dot(v, e2), glm::dot(v, e1)); };
		float scale2 = 0;
		for (int i = 0; i < n; i++) scale2 += glm::dot(oa[i], oa[i]);
		std::vector<int> pair(n);
		float best = 1e30f, twist = 0;
		for (int rev = 0; rev < 2; rev++)
			for (int s = 0; s < n; s++)
			{
				std::vector<int> p(n);
				float sn = 0, cs = 0;
				for (int i = 0; i < n; i++)
				{
					p[i] = rev ? ((s - i) % n + n) % n : (s + i) % n;
					float dl = angle(obA[p[i]]) - angle(oa[i]);
					sn += std::sin(dl); cs += std::cos(dl);
				}
				float psi = std::atan2(sn, cs);
				glm::quat rq = glm::angleAxis(psi, na);
				float cost = 0;
				for (int i = 0; i < n; i++)
				{
					V3 dd = rq * oa[i] - obA[p[i]];
					cost += glm::dot(dd, dd);
				}
				cost += 1e-3f * psi * psi * scale2;		// ties go to the smaller turn
				if (cost < best - 0.001f) { best = cost; pair = p; twist = psi; }
			}

		// legs are thinner than the faces are wide when they lean: the faces' width is met after the miter
		const float fA = glm::clamp(glm::dot(na, dir[0]), 0.2f, 1.0f), fB = glm::clamp(glm::dot(-nb, dir[S - 1]), 0.2f, 1.0f);

		for (int j = 0; j <= S; j++)
		{
			const float t = (float)j / S;
			const V3 sd = segdir(j);
			V3 nj = j == 0 ? na : (j == S ? nb : dir[j - 1] + dir[j]);
			if (glm::length(nj) < 1e-4f) nj = sd; else nj = glm::normalize(nj);
			V3 axv = j == 0 ? glm::cross(na, sd) : (j == S ? glm::cross(sd, -nb) : glm::cross(dir[j - 1], dir[j]));
			const float f = glm::mix(fA, fB, t);	// the same leg thickness all the way along
			std::vector<V3> ring(n);
			for (int i = 0; i < n; i++)
			{
				V3 r = Arc(na, sd) * (glm::angleAxis(twist * t, na) * glm::mix(oa[i], glm::angleAxis(-twist, na) * obA[pair[i]], t));
				if (glm::length(axv) > 1e-4f)
				{
					V3 ax = glm::normalize(axv);
					float al = glm::dot(ax, r);
					r = ax * al + (r - ax * al) * f;
				}
				float den = glm::dot(sd, nj);
				if (std::fabs(den) > 0.05f)
					r += sd * (-glm::dot(r, nj) / den);
				V3 p = pts[j] + r;
				ring[i] = V3(std::round(p.x), std::round(p.y), std::round(p.z));
			}
			out.push_back(ring);
		}
	}

	// the straight loft: B's corners are matched to A's (nearest start corner and winding direction) and
	// every ring is a blend between the two
	inline void Loft(const std::vector<V3> &fa, const std::vector<V3> &fb, int cuts, std::vector<std::vector<V3>> &out)
	{
		out.clear();
		const int n = (int)fa.size();
		if (n < 3 || (int)fb.size() != n || cuts < 0)
			return;
		std::vector<int> pair(n);
		float best = 1e30f;
		for (int rev = 0; rev < 2; rev++)
			for (int s = 0; s < n; s++)
			{
				std::vector<int> p(n);
				float cost = 0;
				for (int i = 0; i < n; i++)
				{
					p[i] = rev ? ((s - i) % n + n) % n : (s + i) % n;
					V3 dd = fa[i] - fb[p[i]];
					cost += glm::dot(dd, dd);
				}
				if (cost < best - 0.001f) { best = cost; pair = p; }
			}
		const int S = cuts + 1;
		for (int j = 0; j <= S; j++)
		{
			const float t = (float)j / S;
			std::vector<V3> ring(n);
			for (int i = 0; i < n; i++)
			{
				V3 p = glm::mix(fa[i], fb[pair[i]], t);
				ring[i] = V3(std::round(p.x), std::round(p.y), std::round(p.z));
			}
			out.push_back(ring);
		}
	}

	struct plane_t { iv n; ll d; iv p0, p1, p2; };

	// the planes of the convex brush around two neighboring rings (the hull of their corners), in
	// whole number math so coplanar corners really share a plane. empty if they make no solid
	inline std::vector<plane_t> Hull(const std::vector<V3> &r0, const std::vector<V3> &r1)
	{
		std::vector<iv> pts;
		for (auto &p : r0) pts.push_back(ToI(p));
		for (auto &p : r1) pts.push_back(ToI(p));
		const int m = (int)pts.size();

		std::vector<plane_t> planes;
		std::set<std::array<ll, 4>> seen;
		for (int i = 0; i < m; i++)
			for (int j = i + 1; j < m; j++)
				for (int k = j + 1; k < m; k++)
				{
					iv nrm = Cross(Sub(pts[j], pts[i]), Sub(pts[k], pts[i]));
					if (!nrm[0] && !nrm[1] && !nrm[2])
						continue;
					ll d = Dot(nrm, pts[i]);
					bool front = false, back = false;
					for (int q = 0; q < m && !(front && back); q++)
					{
						ll s = Dot(nrm, pts[q]) - d;
						if (s > 0) front = true;
						else if (s < 0) back = true;
					}
					if (front && back)
						continue;		// not a face of the hull
					if (!front && !back)
						return {};		// everything on one plane: flat
					if (front)
					{	// every other corner is in front: turn it round so it points out
						nrm = { -nrm[0], -nrm[1], -nrm[2] };
						d = -d;
					}
					ll g = Gcd(Gcd(nrm[0], nrm[1]), Gcd(nrm[2], d));
					std::array<ll, 4> key = { nrm[0] / g, nrm[1] / g, nrm[2] / g, d / g };
					if (!seen.insert(key).second)
						continue;
					planes.push_back({ nrm, d, pts[i], pts[j], pts[k] });
				}
		if (planes.size() < 4)
			return {};
		return planes;
	}
}
