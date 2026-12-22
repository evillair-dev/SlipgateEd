//==============================
//	Pivot.cpp
//==============================

#include "pre.h"
#include "qe3.h"
#include "Pivot.h"
#include "map.h"
#include "select.h"
#include "entity.h"
#include "brush.h"
#include "face.h"
#include "winding.h"
#include "CameraView.h"
#include "GridView.h"
#include "WndCamera.h"
#include "WndGrid.h"
#include "WndMain.h"
#include "Log.h"

vec3 Pivot::pos(0);

namespace
{
	bool on = false;
	const Entity *world = nullptr;	// the map it was set in: a new or loaded map drops it

	const float PICK_PX = 12.0f;

	// the best point under the cursor so far: nearest on screen, then nearest the eye
	struct Pick
	{
		float px = PICK_PX, depth = 1e30f;
		vec3 point = vec3(0);
		const char *what = nullptr;

		void Offer(float d, float z, const vec3 &p, const char *name)
		{
			if (d > PICK_PX)
				return;
			if (d < px - 2.0f || (d <= px + 2.0f && z < depth))
			{
				px = std::min(px, d);
				depth = z;
				point = p;
				what = name;
			}
		}
	};

	// every point of a brush the pivot can snap to
	template <class F> void Points(Brush *b, F fn)
	{
		if (b->owner->IsPoint())
		{
			fn(b->owner->GetOrigin(), "entity origin");
			return;
		}
		if (!b->owner->IsWorld() && !b->owner->GetKeyValue("origin").empty())
			fn(b->owner->GetOrigin(), "entity origin");
		for (Face *f = b->faces; f; f = f->fnext)
		{
			if (!f->HasWinding())
				continue;
			Winding &w = f->GetWinding();
			vec3 mid(0);
			for (int i = 0; i < w.Count(); i++)
			{
				fn(w.Vertex(i)->point, "corner");
				mid += w.Vertex(i)->point;
			}
			if (w.Count())
				fn(mid / (float)w.Count(), "face centre");
		}
	}

	// selected brushes first: what is being worked on wins over what lies behind it
	template <class F> Pick Search(F offer)
	{
		Pick pick;
		for (Brush *b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = b->Next())
			Points(b, [&](const vec3 &p, const char *n) { offer(pick, p, n); });
		if (!pick.what)
			for (Brush *b = g_map.brActive.Next(); b != &g_map.brActive; b = b->Next())
				if (!b->IsFiltered() && !b->IsHidden())
					Points(b, [&](const vec3 &p, const char *n) { offer(pick, p, n); });
		return pick;
	}

	void Ring(const vec3 &c, const vec3 &u, const vec3 &v, float r)
	{
		glBegin(GL_LINE_LOOP);
		for (int i = 0; i < 24; i++)
		{
			const float a = i * 6.2831853f / 24;
			const vec3 p = c + (u * cosf(a) + v * sinf(a)) * r;
			glVertex3f(p.x, p.y, p.z);
		}
		glEnd();
	}

	void Line(const vec3 &a, const vec3 &b)
	{
		glBegin(GL_LINES);
		glVertex3f(a.x, a.y, a.z);
		glVertex3f(b.x, b.y, b.z);
		glEnd();
	}

	void BeginDraw()
	{
		glPushAttrib(GL_ENABLE_BIT | GL_CURRENT_BIT | GL_LINE_BIT | GL_COLOR_BUFFER_BIT);
		glDisable(GL_TEXTURE_1D);
		glDisable(GL_TEXTURE_2D);
		glDisable(GL_DEPTH_TEST);
		glDisable(GL_CULL_FACE);
		glDisable(GL_LIGHTING);
		glDisable(GL_FOG);
		glDisable(GL_ALPHA_TEST);
		glDisable(GL_STENCIL_TEST);
		glDisable(GL_LINE_STIPPLE);
		glEnable(GL_LINE_SMOOTH);
		glEnable(GL_BLEND);
		glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	}
}

bool Pivot::Active()
{
	return on && world == g_map.world;
}

void Pivot::Set(const vec3 &p)
{
	pos = p;
	on = true;
	world = g_map.world;
	WndMain_UpdateWindows(W_SCENE);
}

void Pivot::Clear()
{
	on = false;
	WndMain_UpdateWindows(W_SCENE);
}

void Pivot::Move(const vec3 &delta)
{
	if (Active())
		pos += delta;
}

vec3 Pivot::Center()
{
	if (Active())
		return pos;
	return Selection::OnlyPointEntities() ? Selection::GetTrueMid() : Selection::GetMid();
}

void Pivot::DropAtCursor()
{
	POINT pt;
	GetCursorPos(&pt);
	const HWND wnd = WndMain_WindowForPoint(pt);
	RECT rc;
	POINT cp = pt;
	Pick pick;
	vec3 fallback(0);

	if (wnd == g_hwndCamera)
	{
		CameraView &v = g_vCamera;
		ScreenToClient(wnd, &cp);
		GetClientRect(wnd, &rc);
		const glm::mat4 m = v.GetProjection();
		auto project = [&](const vec3 &p, float &sx, float &sy, float &z)
		{
			const glm::vec4 cl = m * glm::vec4(p, 1.0f);
			if (cl.w <= 0)
				return false;
			sx = (cl.x / cl.w * 0.5f + 0.5f) * rc.right;
			sy = (0.5f - cl.y / cl.w * 0.5f) * rc.bottom;
			z = cl.w;
			return true;
		};
		pick = Search([&](Pick &best, const vec3 &p, const char *name)
		{
			float sx, sy, z;
			if (project(p, sx, sy, z))
				best.Offer(hypotf(sx - cp.x, sy - cp.y), z, p, name);
		});
		if (!pick.what)
		{	// nothing to snap to: the surface under the mouse, on the grid
			const mouseContext_t mc = v.GetMouseContext(cp.x, rc.bottom - 1 - cp.y);
			const trace_t t = Selection::TestRay(mc.org, mc.ray, SF_NOFIXEDSIZE);
			if (!t.brush)
				return;
			fallback = pointOnGrid(mc.org + glm::normalize(mc.ray) * t.dist);
		}
	}
	else
	{
		int i = 0;
		while (i < 4 && wnd != g_hwndGrid[i])
			i++;
		if (i == 4)
			return;
		GridView &v = g_vGrid[i];
		ScreenToClient(wnd, &cp);
		GetClientRect(wnd, &rc);
		const mouseContext_t mc = v.GetMouseContext(cp.x, rc.bottom - 1 - cp.y);
		const int du = v.DimU(), dv = v.DimV(), dz = v.GetAxis();
		pick = Search([&](Pick &best, const vec3 &p, const char *name)
		{	// corners stacked in depth: the one nearest the viewer
			best.Offer(hypotf(p[du] - mc.org[du], p[dv] - mc.org[dv]) * v.GetScale(), -p[dz], p, name);
		});
		if (!pick.what)
		{	// empty space: on the grid, at the selection's depth
			fallback = pointOnGrid(mc.org);
			fallback[dz] = Selection::IsEmpty() ? 0.0f : Selection::GetMid()[dz];
		}
	}

	const vec3 p = pick.what ? pick.point : fallback;
	if (Active() && glm::length(p - pos) < 0.01f)
	{	// P on the pivot again takes it away
		Clear();
		Log::Print("Pivot cleared\n");
		return;
	}
	Set(p);
	char msg[128];
	snprintf(msg, sizeof(msg), "Pivot on %s at %g %g %g (Esc clears)\n", pick.what ? pick.what : "the grid", p.x, p.y, p.z);
	Log::Print(msg);
}

void Pivot::Draw3D(CameraView &v)
{
	if (!Active())
		return;
	const float r = std::max(1.0f, glm::length(pos - v.GetOrigin()) * 0.012f);
	const vec3 right = v.GetViewRight(), up = v.GetViewUp();
	BeginDraw();
	for (int pass = 0; pass < 2; pass++)
	{	// dark under light, so it shows on any texture
		glLineWidth(pass ? 1.5f : 3.5f);
		if (pass)
			glColor4f(1.0f, 0.82f, 0.25f, 1.0f);
		else
			glColor4f(0.0f, 0.0f, 0.0f, 0.65f);
		Ring(pos, right, up, r);
		for (int k = 0; k < 3; k++)
		{
			vec3 a(0);
			a[k] = r * 2.0f;
			Line(pos - a, pos + a);
		}
	}
	glPopAttrib();
}

void Pivot::Draw2D(GridView &v)
{
	if (!Active())
		return;
	const float r = 5.0f / v.GetScale();
	vec3 u(0), w(0);
	u[v.DimU()] = 1;
	w[v.DimV()] = 1;
	BeginDraw();
	for (int pass = 0; pass < 2; pass++)
	{
		glLineWidth(pass ? 1.5f : 3.5f);
		if (pass)
			glColor4f(1.0f, 0.82f, 0.25f, 1.0f);
		else
			glColor4f(0.0f, 0.0f, 0.0f, 0.65f);
		Ring(pos, u, w, r);
		Line(pos - u * (r * 2), pos + u * (r * 2));
		Line(pos - w * (r * 2), pos + w * (r * 2));
	}
	glPopAttrib();
}
