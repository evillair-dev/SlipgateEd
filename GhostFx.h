//==============================
//	GhostFx.h
//	Look of the entity links and ghosts: gradient lines, flowing dots, target
//	rings, rim glow. Fixed-function GL, a few points per link. Header only.
//==============================
#ifndef __GHOSTFX_H__
#define __GHOSTFX_H__

#include "AnimClock.h"
#include <vector>
#include <cmath>

extern bool g_bAnimModelsDrawn;	// brush.cpp: keeps the 10 Hz redraw timer repainting the camera

namespace GhostFx
{
	inline vec3 eye(0.0f);	// the 3D camera, set once a frame: the chevrons face it
	inline bool camera = false;	// set while the 3D view draws: only it animates

	inline bool Animated() { return camera && g_cfgUI.GhostAnim != 0; }
	inline float Now() { return (float)(AnimTick() % 600000) / 1000.0f; }
	inline float Frac(float v) { return v - floorf(v); }

	// link colours by what the source does
	inline const vec3 kTele(0.62f, 0.38f, 0.95f);
	inline const vec3 kTrigger(0.25f, 0.85f, 1.0f);
	inline const vec3 kMover(1.0f, 0.62f, 0.2f);
	inline const vec3 kLight(1.0f, 0.88f, 0.4f);

	// a flat ring lying on the floor plane round 'at': a solid band, wide and not deep
	inline void Annulus(const vec3 &at, float r, float half, const vec3 &col, float al)
	{
		glColor4f(col.r, col.g, col.b, al);
		glBegin(GL_QUAD_STRIP);
		for (int i = 0; i <= 28; i++)
		{
			const float a = i * 2 * 3.14159265f / 28;
			const float c = cosf(a), s = sinf(a);
			glVertex3f(at.x + c * (r - half), at.y + s * (r - half), at.z);
			glVertex3f(at.x + c * (r + half), at.y + s * (r + half), at.z);
		}
		glEnd();
	}

	// a ring round 'at', facing along unit 'dir' (the 2D views)
	inline void Ring(const vec3 &at, const vec3 &dir, float r, const vec3 &col, float al, float bandHalf = 1.4f)
	{
		if (camera)
		{
			Annulus(at, r, bandHalf, col, al);
			return;
		}
		vec3 u = glm::cross(dir, vec3(0, 0, 1));
		if (glm::length(u) < 0.01f)
			u = vec3(1, 0, 0);
		u = glm::normalize(u);
		const vec3 v = glm::cross(dir, u);
		glColor4f(col.r, col.g, col.b, al);
		glBegin(GL_LINE_LOOP);
		for (int i = 0; i < 20; i++)
		{
			const float a = i * 2 * 3.14159265f / 20;
			const vec3 p = at + (u * cosf(a) + v * sinf(a)) * r;
			glVertex3fv(&p.x);
		}
		glEnd();
	}

	// the way a flat band is wide: horizontal and across the direction, so seen from the side it is thin
	inline vec3 FlatSide(const vec3 &dir)
	{
		vec3 s = glm::cross(dir, vec3(0, 0, 1));
		if (glm::length(s) < 0.01f)
			s = vec3(1, 0, 0);
		return glm::normalize(s);
	}

	// a flat band along a polyline, faint at the start and strong at the end
	inline void Ribbon(const vec3 *pts, int n, const vec3 &col, float al, float half)
	{
		if (n < 2)
			return;
		glBegin(GL_QUAD_STRIP);
		for (int i = 0; i < n; i++)
		{
			const vec3 d = pts[std::min(i + 1, n - 1)] - pts[std::max(i - 1, 0)];
			const vec3 sd = FlatSide(glm::length(d) > 0.001f ? glm::normalize(d) : vec3(0, 0, 1)) * half;
			glColor4f(col.r, col.g, col.b, al * 0.85f);	// one flat tone, so the arrows and the band read as one piece
			const vec3 l = pts[i] - sd, r = pts[i] + sd;
			glVertex3fv(&l.x);
			glVertex3fv(&r.x);
		}
		glEnd();
	}

	// dots running along a polyline toward its end
	inline void DotsPath(const vec3 *pts, int n, const vec3 &col, float al, bool hot)
	{
		if (n < 2)
			return;
		float total = 0;
		for (int i = 1; i < n; i++)
			total += glm::length(pts[i] - pts[i - 1]);
		if (total < 12)
			return;
		const float S = std::max(100.0f, total / 4.0f);
		const bool anim = Animated() && hot;	// only links of the selection move; the rest sit still
		const float off = anim ? fmodf(Now() * 90.0f, S) : S * 0.5f;
		if (anim)
			g_bAnimModelsDrawn = true;
		const float h = 8.0f;	// quiet links get small arrows
		if (!camera)
			glLineWidth(hot ? 2.5f : 2.0f);
		glBegin(camera ? GL_QUADS : GL_LINES);
		int seg = 1;
		float segStart = 0, segLen = glm::length(pts[1] - pts[0]);
		for (float s = off; s < total - 4; s += S)
		{
			while (seg < n - 1 && s > segStart + segLen)
			{
				segStart += segLen;
				seg++;
				segLen = glm::length(pts[seg] - pts[seg - 1]);
			}
			const float k = segLen > 0.001f ? (s - segStart) / segLen : 0;
			const vec3 dir = segLen > 0.001f ? (pts[seg] - pts[seg - 1]) / segLen : vec3(0, 0, 1);
			const vec3 tip = pts[seg - 1] + (pts[seg] - pts[seg - 1]) * k;
			const float t = s / total;
			const float fade = std::min(1.0f, std::min(s / 20.0f, (total - s) / 20.0f));
			glColor4f(col.r, col.g, col.b, camera ? al * 0.85f : al * (0.5f + 0.5f * t) * fade);
			if (camera)
			{	// a flat chevron lying in the plane of the link and its horizontal side: wide, not deep
				const vec3 side = FlatSide(dir);
				const float w = h * 0.8f, th = h * 0.45f, half = 0.7f;
				const float tuck = std::max(half - 0.8f, 0.0f);
				const float x0 = tuck * h / w;	// the arms start at the band's edge, so nothing is drawn twice
				for (int sgn = -1; sgn <= 1; sgn += 2)
				{
					const vec3 e0 = tip - dir * x0 + side * (tuck * sgn);	// tucked 0.8 under the band: no hairline gap, the stencil stops a double blend
					const vec3 q1 = tip - dir * h + side * (w * sgn);
					const vec3 q2 = q1 - dir * th;
					const vec3 e1 = e0 - dir * th;
					glVertex3fv(&e0.x); glVertex3fv(&q1.x); glVertex3fv(&q2.x); glVertex3fv(&e1.x);
				}
			}
			else
			{	// 2D views: crossed V's in lines, they show from any side
				vec3 side = FlatSide(dir);
				const vec3 up = glm::normalize(glm::cross(side, dir));
				for (int kk = 0; kk < 4; kk++)
				{
					const vec3 w = kk == 0 ? side : kk == 1 ? -side : kk == 2 ? up : -up;
					const vec3 q = tip - dir * h * 0.8f + w * h * 0.5f;
					glVertex3fv(&tip.x);
					glVertex3fv(&q.x);
				}
			}
		}
		glEnd();
		glLineWidth(1.0f);
	}

	// the target end: a ring facing the link, with a soft pulse going out from it
	inline void Arrive(const vec3 &at, const vec3 &dir, const vec3 &col, float al, bool hot)
	{
		glLineWidth(1.5f);
		Ring(at, dir, 4.0f, col, al, 0.6f);
		if (Animated() && hot)
		{
			g_bAnimModelsDrawn = true;
			const float f = Frac(Now() * 0.8f);
			Ring(at, dir, 4.0f + 12.0f * f, col, al * (1.0f - f) * 0.55f);
		}
		glLineWidth(1.0f);
	}

	// one shape, drawn once: inside Begin..End a pixel the shape already covered is skipped, so the parts of a
	// link (band, arrows, ring) never blend over each other. uses the stencil buffer when there is one
	inline int stencilRef = 1;
	inline bool HasStencil()
	{
		static int bits = -1;
		if (bits < 0)
		{
			GLint b = 0;
			glGetIntegerv(GL_STENCIL_BITS, &b);
			bits = b;
		}
		return bits > 0;
	}
	inline void Begin()
	{
		if (!camera || !HasStencil())
			return;
		if (stencilRef >= 250)
		{
			glClear(GL_STENCIL_BUFFER_BIT);
			stencilRef = 1;
		}
		glEnable(GL_STENCIL_TEST);
		glStencilMask(0xFF);
		glStencilFunc(GL_NOTEQUAL, stencilRef, 0xFF);
		glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
	}
	inline void End()
	{
		if (!camera || !HasStencil())
			return;
		glDisable(GL_STENCIL_TEST);
		stencilRef++;
	}

	// flat bands lie on walls and floors: pulled toward the eye a little and kept out of the depth buffer, so they don't flicker
	inline void Solid(bool on)
	{
		if (on)
		{
			glEnable(GL_POLYGON_OFFSET_FILL);
			glPolygonOffset(-2.0f, -4.0f);
			glDepthMask(GL_FALSE);
		}
		else
		{
			glDisable(GL_POLYGON_OFFSET_FILL);
			glDepthMask(GL_TRUE);
		}
	}

	inline void State()
	{
		Solid(true);
		glDisable(GL_TEXTURE_1D);
		glDisable(GL_TEXTURE_2D);
		glDisable(GL_CULL_FACE);
		glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
		glEnable(GL_BLEND);
		glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	}

	// the link's line: a flat band in 3D, a plain gradient line in the 2D views
	inline void Line(const vec3 *pts, const vec3 &col, float al, bool hot)
	{
		if (camera)
		{
			glDisable(GL_CULL_FACE);
			Ribbon(pts, 2, col, al, 0.7f);
			return;
		}
		glLineWidth(hot ? 2.0f : 1.2f);
		glBegin(GL_LINES);
		glColor4f(col.r, col.g, col.b, al * 0.2f);
		glVertex3fv(&pts[0].x);
		glColor4f(col.r, col.g, col.b, al);
		glVertex3fv(&pts[1].x);
		glEnd();
	}

	// a whole link: gradient line (dim at the source), dots flowing to the target, target ring
	inline void Link(const vec3 &a, const vec3 &b, const vec3 &col, float al, bool hot)
	{
		const vec3 d = b - a;
		const float len = glm::length(d);
		if (len < 1.0f)
			return;
		glPushAttrib(GL_ENABLE_BIT | GL_CURRENT_BIT | GL_COLOR_BUFFER_BIT | GL_LINE_BIT | GL_POINT_BIT | GL_POLYGON_BIT | GL_DEPTH_BUFFER_BIT);
		State();
		Begin();
		const vec3 pts[2] = { a, b };
		Line(pts, col, al, hot);
		DotsPath(pts, 2, col, al, hot);
		Arrive(b, d / len, col, al, hot);
		End();
		glPopAttrib();
	}

	// lines drawn inside the callers' glBegin leave their flow here, drawn after the glEnd
	struct flow_t { vec3 a, b, col; float al; };
	inline std::vector<flow_t> pending;

	inline void Queue(const vec3 &a, const vec3 &b, const vec3 &col, float al)
	{
		pending.push_back({ a, b, col, al });
	}

	inline void Flush()
	{
		if (pending.empty())
			return;
		glPushAttrib(GL_ENABLE_BIT | GL_CURRENT_BIT | GL_COLOR_BUFFER_BIT | GL_LINE_BIT | GL_POINT_BIT | GL_POLYGON_BIT | GL_DEPTH_BUFFER_BIT);
		State();
		for (const flow_t &f : pending)
		{
			const vec3 d = f.b - f.a;
			const float len = glm::length(d);
			if (len < 1.0f)
				continue;
			const bool hot = f.al > 0.99f;
			const vec3 pts[2] = { f.a, f.b };
			Begin();
			Line(pts, f.col, f.al, hot);
			DotsPath(pts, 2, f.col, f.al, hot);
			Arrive(f.b, d / len, f.col, f.al, hot);
			End();
		}
		pending.clear();
		glPopAttrib();
	}

	// corner brackets of a box: a quarter of each edge from each end, lighter than a full outline
	inline void BoxBrackets(const vec3 &lo, const vec3 &hi)
	{
		for (int axis = 0; axis < 3; axis++)
		{
			const int u = (axis + 1) % 3, v = (axis + 2) % 3;
			for (int i = 0; i < 4; i++)
			{
				vec3 a;
				a[u] = (i & 1) ? hi[u] : lo[u];
				a[v] = (i & 2) ? hi[v] : lo[v];
				a[axis] = lo[axis];
				vec3 b = a;
				b[axis] = hi[axis];
				const vec3 q = (b - a) * 0.25f;
				const vec3 a2 = a + q, b2 = b - q;
				glVertex3fv(&a.x); glVertex3fv(&a2.x);
				glVertex3fv(&b2.x); glVertex3fv(&b.x);
			}
		}
	}
}

#endif
