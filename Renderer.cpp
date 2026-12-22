//==============================
//	Renderer.cpp
//==============================

#include "pre.h"
#include <set>
#include <map>
#include "qe3.h"
#include "Renderer.h"
#include "map.h"
#include "select.h"
#include "Tool.h"
#include "ManipTool.h"
#include "winding.h"
#include "ArrayTool.h"
#include "Bridge.h"
#include "GhostFx.h"


Renderer::Renderer() : timing(false)
{
}

Renderer::~Renderer()
{
}

void Renderer::Draw()
{
	glClearColor((float)rand() / RAND_MAX, (float)rand() / RAND_MAX, (float)rand() / RAND_MAX, 1);
	glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
}


/*
==================
Renderer::DrawPathLines

Draws connections between entities.
Called for both camera view and xy view.
TODO: TargetGraphRenderer
==================
*/
void Renderer::DrawPathLines()
{
	if (!g_cfgUI.PathlineMode)
		return;

	TargetGraph::edgeGeo line;
	while (g_map.targetGraph.YieldEdge(line))
	{
		vec3 col = line.color;
		switch (line.kind)
		{
		case TargetGraph::lk_teleport:	col = GhostFx::kTele; break;
		case TargetGraph::lk_trigger:	col = GhostFx::kTrigger; break;
		case TargetGraph::lk_mover:		col = GhostFx::kMover; break;
		case TargetGraph::lk_light:		col = GhostFx::kLight; break;
		}
		GhostFx::Link(line.start, line.end, col, line.hot ? 1.0f : 0.4f, line.hot);
	}
}

/*
==================
DrawChevronLine

a link from a to b, to be called inside glBegin(GL_LINES). it only queues: GhostFx::Flush() draws the band,
the arrow moving along it and the ring at b after the glEnd
==================
*/
static void DrawChevronLine(const vec3 &a, const vec3 &b, const vec3 &col, float al)
{
	if (glm::length(b - a) < 1.0f)
		return;
	GhostFx::Queue(a, b, col, al);
}

/*
==================
Mover_DragOffset / Mover_Bounds / Mover_Origin

where things are drawn right now: a move drag with texture lock only moves the
selection on release, drawn moved until then, and a point entity's "origin" is
only written on release too. the travel and path helpers follow these, live
==================
*/
static vec3 Mover_DragOffset()
{
	vec3 ofs(0);
	for (Tool *t : Tool::stack)
		if (ManipTool *mt = dynamic_cast<ManipTool*>(t))
			mt->PendingOffset(ofs);
	return ofs;
}

static vec3 Mover_EntOffset(Entity *e, const vec3 &dragOfs)
{
	if (dragOfs == vec3(0))
		return vec3(0);
	for (Brush *b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = b->Next())
		if (b->owner == e)
			return dragOfs;
	return vec3(0);
}

static bool Mover_Bounds(Entity *e, const vec3 &dragOfs, vec3 &mins, vec3 &maxs)
{
	ClearBounds(mins, maxs);
	for (Brush *b = e->brushes.ENext(); b != &e->brushes; b = b->ENext())
	{
		mins = glm::min(mins, b->mins);
		maxs = glm::max(maxs, b->maxs);
	}
	if (mins.x > maxs.x)
		return false;
	const vec3 o = Mover_EntOffset(e, dragOfs);
	mins += o;
	maxs += o;
	return true;
}

static vec3 Mover_Origin(Entity *e, const vec3 &dragOfs)
{
	vec3 o(0);
	e->GetKeyValueVector("origin", o);
	const EntClass *ec = e->GetEntClass();
	if (e->IsPoint() && ec && e->brushes.ENext() != &e->brushes)
		o = e->brushes.ENext()->mins - ec->mins;	// its box is where it is now
	return o + Mover_EntOffset(e, dragOfs);
}

/*
==================
Renderer::DrawLifts

a func_plat is built at the top of its travel: show the column it moves through
and an outline where it waits at the bottom. selected lifts are drawn brighter
==================
*/
void Renderer::DrawLifts(bool fill)
{
	std::vector<Entity*> done;
	const vec3 dragOfs = Mover_DragOffset();

	glPushAttrib(GL_ENABLE_BIT | GL_CURRENT_BIT | GL_DEPTH_BUFFER_BIT | GL_COLOR_BUFFER_BIT | GL_POLYGON_BIT);
	glDisable(GL_TEXTURE_1D);
	glDisable(GL_TEXTURE_2D);
	glDisable(GL_CULL_FACE);
	glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

	// selected ones first, so a lift with any brush selected counts as selected
	Brush *lists[2] = { &g_brSelectedBrushes, &g_map.brActive };
	for (int l = 0; l < 2; l++)
	{
		for (Brush *br = lists[l]->Next(); br != lists[l]; br = br->Next())
		{
			Entity *e = br->owner;
			if (!e || br->IsFiltered())
				continue;
			const std::string ecn = e->GetKeyValue("classname");
			if (ecn != "func_plat" && ecn != "func_door" && ecn != "func_button" && ecn != "func_door_secret")
				continue;
			if (std::find(done.begin(), done.end(), e) != done.end())
				continue;
			done.push_back(e);

			vec3 mins, maxs;
			if (!Mover_Bounds(e, dragOfs, mins, maxs))
				continue;

			auto corner = [](const vec3 &lo, const vec3 &hi, int i, float z) {
				return vec3((i == 1 || i == 2) ? hi.x : lo.x, (i >= 2) ? hi.y : lo.y, z);
			};
			auto ghost = [&](const vec3 &lo, const vec3 &hi) {
				for (int i = 0; i < 4; i++)
				{
					const int j = (i + 1) % 4;
					for (float z : { lo.z, hi.z })
					{
						const vec3 a = corner(lo, hi, i, z), b = corner(lo, hi, j, z);
						glVertex3fv(&a.x); glVertex3fv(&b.x);
					}
					const vec3 u = corner(lo, hi, i, hi.z), d = corner(lo, hi, i, lo.z);
					glVertex3fv(&u.x); glVertex3fv(&d.x);
				}
			};
			const std::string cname = ecn;

			// a secret door, as the game moves it: first along its right (or down), by
			// its width, then along its angle by its length
			if (cname == "func_door_secret")
			{
				const int sf = e->GetKeyValueInt("spawnflags");
				const float yaw = glm::radians(e->GetKeyValueFloat("angle"));
				const vec3 fwd(cosf(yaw), sinf(yaw), 0), right(sinf(yaw), -cosf(yaw), 0), size = maxs - mins;
				const float side = (sf & 2) ? -1.0f : 1.0f;
				float w = e->GetKeyValueFloat("t_width"), len = e->GetKeyValueFloat("t_length");
				if (!w)
					w = fabsf(glm::dot((sf & 4) ? vec3(0, 0, 1) : right, size));
				if (!len)
					len = fabsf(glm::dot(fwd, size));
				const vec3 d1 = (sf & 4) ? vec3(0, 0, -w) : right * (w * side), d2 = d1 + fwd * len;
				const float al = (l == 0) ? 1.0f : 0.45f;
				if (l == 0)
					glDisable(GL_DEPTH_TEST);
				glColor4f(g_colors.doorTravel.r, g_colors.doorTravel.g, g_colors.doorTravel.b, al);
				glBegin(GL_LINES);
				GhostFx::BoxBrackets(mins + d1, maxs + d1);
				GhostFx::BoxBrackets(mins + d2, maxs + d2);
				const vec3 c0 = (mins + maxs) * 0.5f;
				DrawChevronLine(c0, c0 + d1, g_colors.doorTravel, al);
				DrawChevronLine(c0 + d1, c0 + d2, g_colors.doorTravel, al);
				glEnd();
				GhostFx::Flush();
				if (l == 0)
					glEnable(GL_DEPTH_TEST);
				continue;
			}

			// doors and buttons slide along their angle by their size less the lip
			if (cname != "func_plat")
			{
				float ang = e->GetKeyValueFloat("angle");
				vec3 dir;
				if (ang == -1) dir = vec3(0, 0, 1);
				else if (ang == -2) dir = vec3(0, 0, -1);
				else dir = vec3(cosf(glm::radians(ang)), sinf(glm::radians(ang)), 0);
				float lip = e->GetKeyValue("lip").empty() ? (cname == "func_button" ? 4.0f : 8.0f) : e->GetKeyValueFloat("lip");
				const float dist = fabsf(glm::dot(dir, maxs - mins)) - lip;
				if (dist <= 0)
					continue;
				const vec3 off = dir * dist, lo = mins + off, hi = maxs + off;
				const float al = (l == 0) ? 1.0f : 0.45f;
				if (l == 0)
					glDisable(GL_DEPTH_TEST);	// only the selected one shows through walls
				glColor4f(g_colors.doorTravel.r, g_colors.doorTravel.g, g_colors.doorTravel.b, al);
				glBegin(GL_LINES);
				GhostFx::BoxBrackets(lo, hi);
				{	// link line from where it sits to where it ends up, dots flowing along it
					const vec3 c0 = (mins + maxs) * 0.5f, c1 = c0 + off;
					DrawChevronLine(c0, c1, g_colors.doorTravel, al);
				}
				glEnd();
				GhostFx::Flush();
				if (l == 0)
					glEnable(GL_DEPTH_TEST);
				continue;
			}

			// as the game works it out: the "height" key, or its own height less 8
			float travel = e->GetKeyValueFloat("height");
			if (!travel)
				travel = maxs.z - mins.z - 8;
			if (!travel)
				continue;

			// corners 0-3 at one end, 4-7 the same ones at the other
			const vec3 low(mins.x, mins.y, mins.z - travel);
			const float top = maxs.z, bottom = maxs.z - travel;	// travel of the walking surface

			const float alpha = (l == 0) ? 1.0f : 0.45f;

			glColor4f(g_colors.platTravel.r, g_colors.platTravel.g, g_colors.platTravel.b, alpha);
			glBegin(GL_LINES);
			for (int i = 0; i < 4; i++)
			{
				const int j = (i + 1) % 4;
				// the platform where it waits at the bottom
				for (float z : { low.z, maxs.z - travel })
				{
					const vec3 a = corner(mins, maxs, i, z), b = corner(mins, maxs, j, z);
					glVertex3fv(&a.x);
					glVertex3fv(&b.x);
				}
				// the platform at the top, as built
				for (float z : { mins.z, maxs.z })
				{
					const vec3 a = corner(mins, maxs, i, z), b = corner(mins, maxs, j, z);
					glVertex3fv(&a.x);
					glVertex3fv(&b.x);
				}
				// each box's own short sides (no column between the two: the middle line links them)
				for (float z0 : { mins.z, low.z })
				{
					const vec3 up = corner(mins, maxs, i, z0 + (maxs.z - mins.z));
					const vec3 down = corner(mins, maxs, i, z0);
					glVertex3fv(&up.x);
					glVertex3fv(&down.x);
				}
			}
			{	// travel: a line down the middle from the top to where it waits, with arrows
				const vec3 mid((mins.x + maxs.x) * 0.5f, (mins.y + maxs.y) * 0.5f, 0);
				DrawChevronLine(vec3(mid.x, mid.y, top), vec3(mid.x, mid.y, bottom), g_colors.platTravel, alpha);
			}
			glEnd();
			GhostFx::Flush();
		}
	}

	glPopAttrib();
}

/*
==================
Renderer::DrawTrainPaths

func_train / path_corner chains: an arrowed line from each corner to its target
(red marker if the target is missing), a tick where a corner has a wait, and a
ghost of each train at its first corner (its mins sit on the corner origin).
chains touching a selected train or corner are drawn through walls
==================
*/
void Renderer::DrawTrainPaths()
{
	std::map<std::string, Entity*> corners;
	std::vector<Entity*> trains, all;
	std::set<Entity*> sel;

	for (Brush *b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = b->Next())
		if (b->owner)
			sel.insert(b->owner);

	for (Entity *e = g_map.entities.Next(); e != &g_map.entities; e = e->Next())
	{
		const std::string cn = e->GetKeyValue("classname");
		if (cn == "path_corner")
		{
			all.push_back(e);
			const std::string tn = e->GetKeyValue("targetname");
			if (!tn.empty())
				corners[tn] = e;
		}
		else if (cn == "func_train")
			trains.push_back(e);
	}
	if (all.empty() && trains.empty())
		return;

	const vec3 dragOfs = Mover_DragOffset();
	auto pos = [&](Entity *e) { return Mover_Origin(e, dragOfs); };
	auto next = [&](Entity *e) -> Entity* {
		auto it = corners.find(e->GetKeyValue("target"));
		return it == corners.end() ? nullptr : it->second;
	};

	// corners reachable from a selected train or corner
	std::set<Entity*> hot;
	auto mark = [&](Entity *c) {
		for (; c && !hot.count(c); c = next(c))
			hot.insert(c);
	};
	for (Entity *e : all)
		if (sel.count(e))
			mark(e);
	for (Entity *t : trains)
	{
		auto it = corners.find(t->GetKeyValue("target"));
		if (sel.count(t) && it != corners.end())
			mark(it->second);
	}

	glPushAttrib(GL_ENABLE_BIT | GL_CURRENT_BIT | GL_DEPTH_BUFFER_BIT | GL_COLOR_BUFFER_BIT | GL_POLYGON_BIT);
	glDisable(GL_TEXTURE_1D);
	glDisable(GL_TEXTURE_2D);
	glDisable(GL_CULL_FACE);
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

	for (int pass = 0; pass < 2; pass++)	// 0: plain, depth tested; 1: selected chains on top
	{
		if (pass == 1)
			glDisable(GL_DEPTH_TEST);
		const float al = pass ? 1.0f : 0.6f;

		glBegin(GL_LINES);
		for (Entity *e : all)
		{
			if ((hot.count(e) != 0) != (pass == 1))
				continue;
			const vec3 a = pos(e);
			const std::string tgt = e->GetKeyValue("target");

			// wait tick
			if (e->GetKeyValueFloat("wait") != 0)
			{
				glColor4f(g_colors.trainPath.r, g_colors.trainPath.g, g_colors.trainPath.b, al);
				const vec3 t1 = a + vec3(0, 0, 4), t2 = a + vec3(0, 0, 20);
				glVertex3fv(&t1.x); glVertex3fv(&t2.x);
				const vec3 s1 = a + vec3(-4, 0, 20), s2 = a + vec3(4, 0, 20);
				glVertex3fv(&s1.x); glVertex3fv(&s2.x);
			}

			Entity *n = next(e);
			if (!n)
			{
				// no target: fine for a one-way end only if it has none at all
				if (!tgt.empty())
				{
					glColor4f(1.0f, 0.15f, 0.15f, al);
					for (const vec3 &d : { vec3(-8, -8, 0), vec3(8, -8, 0) })
					{
						const vec3 p = a + d, q = a - d;
						glVertex3fv(&p.x); glVertex3fv(&q.x);
					}
				}
				continue;
			}
			const vec3 b = pos(n);
			glColor4f(g_colors.trainPath.r, g_colors.trainPath.g, g_colors.trainPath.b, al);
			DrawChevronLine(a, b, g_colors.trainPath, al);	// same look as the lift and door travel
		}

		// train ghosts at every corner of the chain
		for (Entity *t : trains)
		{
			auto it = corners.find(t->GetKeyValue("target"));
			if (it == corners.end())
				continue;
			vec3 mins, maxs;
			if (!Mover_Bounds(t, dragOfs, mins, maxs))
				continue;
			const vec3 size = maxs - mins;
			std::set<Entity*> seen;
			for (Entity *c = it->second; c && !seen.count(c); c = next(c))
			{
				seen.insert(c);
				if ((hot.count(c) != 0) != (pass == 1))
					continue;
				const vec3 lo = pos(c), hi = lo + size;
				glColor4f(g_colors.trainPath.r, g_colors.trainPath.g, g_colors.trainPath.b, al);
				for (int i = 0; i < 4; i++)
				{
					const int j = (i + 1) % 4;
					const vec3 p0((i == 1 || i == 2) ? hi.x : lo.x, (i >= 2) ? hi.y : lo.y, 0);
					const vec3 p1((j == 1 || j == 2) ? hi.x : lo.x, (j >= 2) ? hi.y : lo.y, 0);
					for (float z : { lo.z, hi.z })
					{
						glVertex3f(p0.x, p0.y, z); glVertex3f(p1.x, p1.y, z);
					}
					glVertex3f(p0.x, p0.y, lo.z); glVertex3f(p0.x, p0.y, hi.z);
				}
			}
		}
		glEnd();
		GhostFx::Flush();
	}

	glPopAttrib();
}

// does a hull (mins/maxs relative to org) overlap any of these brushes?
static bool HullBlocked(const std::vector<Brush*> &solids, const vec3 &org, const vec3 &hmins, const vec3 &hmaxs)
{
	const vec3 half = (hmaxs - hmins) * 0.5f, mid = org + (hmins + hmaxs) * 0.5f;

	for (Brush *b : solids)
	{
		if (glm::any(glm::greaterThanEqual(mid - half, b->maxs - 0.1f)) ||
			glm::any(glm::lessThanEqual(mid + half, b->mins + 0.1f)))
			continue;

		bool inside = true;
		for (Face *f = b->faces; f && inside; f = f->fnext)
		{
			const vec3 n = f->plane.normal;
			const float reach = glm::dot(glm::abs(n), half);
			if (glm::dot(n, mid) - f->plane.dist >= reach - 0.1f)
				inside = false;
		}
		if (inside)
			return true;
	}
	return false;
}

/*
==================
Renderer::DrawMonsterHulls

monster_* hull box, facing arrow and a 90 degree sight cone on the floor plane.
selected monsters draw through walls, the rest (View > Toggle > Monster Hulls)
fade and are depth tested. a hull overlapping solid world turns red
==================
*/
void Renderer::DrawMonsterHulls()
{
	std::vector<Entity*> mons, sel;
	std::vector<Brush*> solids;

	Brush *lists[2] = { &g_brSelectedBrushes, &g_map.brActive };
	for (int l = 0; l < 2; l++)
	{
		for (Brush *br = lists[l]->Next(); br != lists[l]; br = br->Next())
		{
			Entity *e = br->owner;
			if (!e || br->IsFiltered())
				continue;
			const std::string cls = e->GetKeyValue("classname");
			if (!cls.compare(0, 8, "monster_"))
			{
				if (std::find(mons.begin(), mons.end(), e) == mons.end())
				{
					mons.push_back(e);
					if (l == 0)
						sel.push_back(e);
				}
				continue;
			}
			if (!e->IsWorld() && cls != "func_wall" && cls != "func_group" && cls.compare(0, 11, "func_detail"))
				continue;
			if (br->faces && br->faces->texdef.Name()[0] == '*')
				continue;
			solids.push_back(br);
		}
	}
	if (mons.empty())
		return;

	glPushAttrib(GL_ENABLE_BIT | GL_CURRENT_BIT | GL_DEPTH_BUFFER_BIT | GL_COLOR_BUFFER_BIT | GL_LINE_BIT);
	glDisable(GL_TEXTURE_1D);
	glDisable(GL_TEXTURE_2D);
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

	for (Entity *e : mons)
	{
		const bool selected = std::find(sel.begin(), sel.end(), e) != sel.end();
		if (!selected && !g_cfgUI.ShowMonsterHulls)
			continue;

		const EntClass *ec = e->GetEntClass();
		vec3 hmins(-16, -16, -24), hmaxs(16, 16, 40);
		if (ec && ec->maxs != ec->mins && ec->maxs.x > 0 && ec->mins.x < 0)
		{
			hmins = ec->mins;
			hmaxs = ec->maxs;
		}
		const vec3 org = e->GetOrigin();
		const bool blocked = HullBlocked(solids, org, hmins, hmaxs);
		const float al = selected ? 1.0f : 0.4f;
		const vec3 col = blocked ? vec3(1.0f, 0.2f, 0.2f) : g_colors.monsterHull;

		if (selected)
			glDisable(GL_DEPTH_TEST);
		else
			glEnable(GL_DEPTH_TEST);

		const vec3 lo = org + hmins, hi = org + hmaxs;
		glColor4f(col.r, col.g, col.b, al);
		glBegin(GL_LINES);
		for (int i = 0; i < 4; i++)
		{
			const int j = (i + 1) % 4;
			const vec3 p0((i == 1 || i == 2) ? hi.x : lo.x, (i >= 2) ? hi.y : lo.y, 0);
			const vec3 p1((j == 1 || j == 2) ? hi.x : lo.x, (j >= 2) ? hi.y : lo.y, 0);
			for (float z : { lo.z, hi.z })
			{
				glVertex3f(p0.x, p0.y, z); glVertex3f(p1.x, p1.y, z);
			}
			glVertex3f(p0.x, p0.y, lo.z); glVertex3f(p0.x, p0.y, hi.z);
		}

		// facing arrow from the middle of the hull
		const float yaw = glm::radians(e->GetKeyValueFloat("angle"));
		const vec3 dir(cosf(yaw), sinf(yaw), 0), side(-dir.y, dir.x, 0);
		const vec3 mid = org + (hmins + hmaxs) * 0.5f, tip = mid + dir * 40.0f;
		glVertex3fv(&mid.x); glVertex3fv(&tip.x);
		const vec3 w1 = tip - dir * 10.0f + side * 6.0f, w2 = tip - dir * 10.0f - side * 6.0f;
		glVertex3fv(&tip.x); glVertex3fv(&w1.x);
		glVertex3fv(&tip.x); glVertex3fv(&w2.x);

		// 90 degree sight cone on the floor plane, faint
		glColor4f(col.r, col.g, col.b, al * 0.45f);
		const float len = 512.0f;
		const vec3 fl(org.x, org.y, lo.z + 1);
		vec3 prev = fl;
		for (int i = 0; i <= 12; i++)
		{
			const float a = yaw + glm::radians(-45.0f + 90.0f * i / 12.0f);
			const vec3 p = fl + vec3(cosf(a), sinf(a), 0) * len;
			if (i == 0 || i == 12)
			{
				glVertex3fv(&fl.x); glVertex3fv(&p.x);
			}
			if (i > 0)
			{
				glVertex3fv(&prev.x); glVertex3fv(&p.x);
			}
			prev = p;
		}
		glEnd();
	}

	glPopAttrib();
}

// would a standing player (32 x 32 x 56, origin 24 above the feet) at this spot
// be inside one of these brushes?
static bool PlayerBlocked(const std::vector<Brush*> &solids, const vec3 &org)
{
	const vec3 half(16, 16, 28), mid = org + vec3(0, 0, 4);

	for (Brush *b : solids)
	{
		if (glm::any(glm::greaterThanEqual(mid - half, b->maxs - 0.1f)) ||
			glm::any(glm::lessThanEqual(mid + half, b->mins + 0.1f)))
			continue;

		bool inside = true;
		for (Face *f = b->faces; f && inside; f = f->fnext)
		{
			const vec3 n = f->plane.normal;
			const float reach = glm::dot(glm::abs(n), half);
			if (glm::dot(n, mid) - f->plane.dist >= reach - 0.1f)
				inside = false;
		}
		if (inside)
			return true;
	}
	return false;
}

/*
==================
Renderer::DrawArrayGhosts

each selected brush again, moved and turned for every copy. translucent in the 3D view,
outlines in the 2D views
==================
*/
void Renderer::DrawArrayGhosts(bool fill)
{
	if (!ArrayTool::active || ArrayTool::count < 1 || !ArrayTool::Moves())
		return;
	if (!Selection::HasBrushes())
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
	glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);	// whatever drew before us may have left wireframe on
	glShadeModel(GL_FLAT);
	glDepthFunc(GL_LEQUAL);
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	glDepthMask(GL_FALSE);
	glLineWidth(1.0f);

	for (int pass = 0; pass < (fill ? 2 : 1); pass++)
	{
		for (int i = 1; i <= ArrayTool::count; i++)
		{
			const mat4 m = ArrayTool::Step(i);
			for (Brush *b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = b->Next())
			{
				// a point entity's box stays upright: only its middle goes round
				const bool box = b->owner->IsPoint();
				const vec3 d = box ? vec3(m * glm::vec4(b->Center(), 1.0f)) - b->Center() : vec3(0);
				for (Face *f = b->faces; f; f = f->fnext)
				{
					if (!f->HasWinding())
						continue;
					Winding &w = f->GetWinding();
					if (fill && pass == 0)
					{
						const float sh = 0.4f + 0.7f * FakeShade(f->plane.normal);	// each face its own shade, so the shape reads
						glColor4f(std::min(1.0f, 0.5f * sh), std::min(1.0f, 0.85f * sh), std::min(1.0f, 1.0f * sh), 0.42f);
						glBegin(GL_POLYGON);
					}
					else
					{
						glColor4f(0.45f, 0.85f, 1.0f, 0.9f);
						glBegin(GL_LINE_LOOP);
					}
					for (int v = 0; v < w.Count(); v++)
					{
						const vec3 p = box ? w.Vertex(v)->point + d : vec3(m * glm::vec4(w.Vertex(v)->point, 1.0f));
						glVertex3f(p.x, p.y, p.z);
					}
					glEnd();
				}
			}
		}
	}
	glPopAttrib();
}

/*
==================
Renderer::DrawBridgeGhosts

the bridge's cross sections joined up: shaded translucent sides in 3D, rings and edges in both
==================
*/
void Renderer::DrawBridgeGhosts(bool fill)
{
	if (!Bridge::active || Bridge::rings.size() < 2)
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

	const auto &R = Bridge::rings;
	const int n = (int)R[0].size();
	for (int pass = 0; pass < (fill ? 2 : 1); pass++)
	{
		for (size_t j = 0; j + 1 < R.size(); j++)
		{
			for (int i = 0; i < n; i++)
			{
				const vec3 &a = R[j][i], &b = R[j][(i + 1) % n], &c = R[j + 1][(i + 1) % n], &d = R[j + 1][i];
				if (fill && pass == 0)
				{
					vec3 nrm = glm::cross(c - a, d - b);
					float len = glm::length(nrm);
					if (len > 0.001f)
						nrm /= len;
					const float sh = 0.4f + 0.7f * FakeShade(nrm);
					glColor4f(std::min(1.0f, 0.5f * sh), std::min(1.0f, 0.85f * sh), std::min(1.0f, 1.0f * sh), 0.42f);
					glBegin(GL_QUADS);
				}
				else
				{
					glColor4f(0.45f, 0.85f, 1.0f, 0.9f);
					glBegin(GL_LINE_LOOP);
				}
				glVertex3f(a.x, a.y, a.z);
				glVertex3f(b.x, b.y, b.z);
				glVertex3f(c.x, c.y, c.z);
				glVertex3f(d.x, d.y, d.z);
				glEnd();
			}
		}
		// Fill: the prisms up to the rectangle, a little dimmer
		for (const auto &pr : Bridge::fill)
		{
			const int m = (int)pr.size() / 2;
			for (int e = 0; e < 2 + m; e++)
			{
				std::vector<vec3> poly;
				if (e < 2)
					for (int i = 0; i < m; i++) poly.push_back(pr[e * m + i]);
				else
				{
					const int i = e - 2, i2 = (i + 1) % m;
					poly = { pr[i], pr[i2], pr[m + i2], pr[m + i] };
				}
				if (fill && pass == 0)
				{
					vec3 nrm = glm::cross(poly[1] - poly[0], poly[2] - poly[0]);
					float len = glm::length(nrm);
					if (len > 0.001f)
						nrm /= len;
					const float sh = 0.4f + 0.7f * FakeShade(nrm);
					glColor4f(std::min(1.0f, 0.45f * sh), std::min(1.0f, 0.75f * sh), std::min(1.0f, 0.9f * sh), 0.3f);
					glBegin(GL_POLYGON);
				}
				else
				{
					glColor4f(0.45f, 0.85f, 1.0f, 0.6f);
					glBegin(GL_LINE_LOOP);
				}
				for (auto &p : poly)
					glVertex3f(p.x, p.y, p.z);
				glEnd();
			}
		}
	}
	glPopAttrib();
}

bool Push_FollowsPeak(const Entity *e, bool evenIfFree)
{
	if (!e || e->GetKeyValue("classname") != "trigger_push")
		return false;
	if (!evenIfFree && e->GetKeyValue("_freespeed") == "1")
		return false;
	const std::string tname = e->GetKeyValue("target");
	if (tname.empty())
		return false;
	vec3 o;
	for (Entity *t = g_map.entities.Next(); t != &g_map.entities; t = t->Next())
		if (t != e && t->GetKeyValue("targetname") == tname && t->GetKeyValueVector("origin", o))
			return true;
	return false;
}

/*
==================
Renderer::DrawPushArcs

follows a player standing in each trigger_push, the way the game throws them:
a steady speed while still touching the trigger, then gravity, until they run
into something. the box drawn at the end is the player: green when it comes down
on a floor, red when it hits a wall or ceiling. selected ones are brighter
==================
*/
void Renderer::DrawPushArcs()
{
	const float gravity = 800, maxSpeed = 2000, dt = 1.0f / 200;

	std::vector<Entity*> pushes, selected;
	std::vector<Brush*> solids;

	Brush *lists[2] = { &g_brSelectedBrushes, &g_map.brActive };
	for (int l = 0; l < 2; l++)
	{
		for (Brush *br = lists[l]->Next(); br != lists[l]; br = br->Next())
		{
			Entity *e = br->owner;
			if (!e || br->IsFiltered() || e->IsPoint())
				continue;
			const std::string cls = e->GetKeyValue("classname");
			if (cls == "trigger_push")
			{
				if (std::find(pushes.begin(), pushes.end(), e) == pushes.end())
				{
					pushes.push_back(e);
					if (l == 0)
						selected.push_back(e);
				}
				continue;
			}
			// what stops a flying player: not triggers and not liquids
			if (!e->IsWorld() && cls != "func_wall" && cls != "func_group" && cls.compare(0, 11, "func_detail"))
				continue;
			if (br->faces && br->faces->texdef.Name()[0] == '*')
				continue;
			solids.push_back(br);
		}
	}
	if (pushes.empty())
		return;

	glPushAttrib(GL_ENABLE_BIT | GL_CURRENT_BIT | GL_COLOR_BUFFER_BIT | GL_LINE_BIT | GL_POINT_BIT | GL_POLYGON_BIT | GL_DEPTH_BUFFER_BIT);
	glDisable(GL_TEXTURE_1D);
	glDisable(GL_TEXTURE_2D);
	glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

	// a move drag with texture lock moves the selection only on release, drawn moved
	// until then: the pads and targets in it count as where they're drawn
	vec3 dragOfs(0);
	for (Tool *t : Tool::stack)
		if (ManipTool *mt = dynamic_cast<ManipTool*>(t))
			mt->PendingOffset(dragOfs);
	auto ofsOf = [&](Entity *ent) {
		if (dragOfs == vec3(0))
			return vec3(0);
		for (Brush *b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = b->Next())
			if (b->owner == ent)
				return dragOfs;
		return vec3(0);
	};

	bool keysChanged = false;
	for (Entity *e : pushes)
	{
		// a target: the info_notnull marks the peak of the arc; move it to set where
		// the player lands. "_freespeed" 1 unlocks it: the keys stay as typed and the
		// arc is thrown the way the game does, from "angles" and "speed"
		vec3 tpos(0);
		bool aimed = false;
		Entity *tent = nullptr;
		const std::string tname = e->GetKeyValue("target");
		if (!tname.empty() && e->GetKeyValue("_freespeed") != "1")
			for (Entity *t = g_map.entities.Next(); t != &g_map.entities && !aimed; t = t->Next())
				if (t != e && t->GetKeyValue("targetname") == tname && t->GetKeyValueVector("origin", tpos))
				{
					aimed = true;
					tent = t;
					// where its box is now: a move in progress only writes "origin" on release
					if (t->IsPoint() && t->brushes.ENext() != &t->brushes)
						tpos = (t->brushes.ENext()->mins + t->brushes.ENext()->maxs) * 0.5f + ofsOf(t);
				}

		// direction as the game reads it. with no angle at all there is no push
		vec3 dir;
		vec3 angles(0);
		if (!e->GetKeyValueVector("angles", angles))
			angles = vec3(0, e->GetKeyValueFloat("angle"), 0);
		if (angles == vec3(0) && !aimed)
			continue;
		if (angles == vec3(0, -1, 0))
			dir = vec3(0, 0, 1);
		else if (angles == vec3(0, -2, 0))
			dir = vec3(0, 0, -1);
		else
		{
			const float pitch = glm::radians(angles.x), yaw = glm::radians(angles.y);
			dir = vec3(cos(pitch) * cos(yaw), cos(pitch) * sin(yaw), -sin(pitch));
		}

		float speed = e->GetKeyValueFloat("speed");
		if (!speed)
			speed = 1000;
		vec3 vel = glm::clamp(dir * (speed * 10), vec3(-maxSpeed), vec3(maxSpeed));

		vec3 mins, maxs;
		ClearBounds(mins, maxs);
		for (Brush *b = e->brushes.ENext(); b != &e->brushes; b = b->ENext())
		{
			mins = glm::min(mins, b->mins);
			maxs = glm::max(maxs, b->maxs);
		}
		{	// the pad itself in a move drag
			const vec3 po = ofsOf(e);
			mins += po;
			maxs += po;
		}

		// stand in the middle of the trigger, raised out of any floor
		vec3 pos((mins.x + maxs.x) * 0.5f, (mins.y + maxs.y) * 0.5f, mins.z + 24);
		for (int i = 0; i < 64 && PlayerBlocked(solids, pos); i++)
			pos.z += 1;

		if (aimed)
		{	// the target is the peak of the arc: thrown from where the player stands, it
			// passes through the target at the top of its flight, then falls to land
			const float apex = std::max(tpos.z - pos.z, 32.0f);
			const float up = sqrt(2 * gravity * apex);
			const float tm = up / gravity;
			vel = vec3((tpos.x - pos.x) / tm, (tpos.y - pos.y) / tm, up);

			// the game knows nothing of the target: trigger_push throws along "angles" at
			// "speed" x 10. keep both in step with the peak, live (derived, so undo of a
			// move just derives them again)
			const float horiz = sqrtf(vel.x * vel.x + vel.y * vel.y);
			char a[64], sp[32];
			sprintf(a, "%.1f %.1f 0", -glm::degrees(atan2f(vel.z, horiz)), horiz > 0.01f ? fmodf(glm::degrees(atan2f(vel.y, vel.x)) + 360.0f, 360.0f) : 0.0f);
			sprintf(sp, "%.1f", glm::length(vel) / 10);
			if (e->GetKeyValue("angles") != a || e->GetKeyValue("speed") != sp || !e->GetKeyValue("angle").empty())
			{
				e->SetKeyValue("angles", std::string(a));
				e->SetKeyValue("speed", std::string(sp));
				e->DeleteKeyValue("angle");
				keysChanged = true;
			}
		}

		std::vector<vec3> path;
		path.push_back(pos);
		bool hit = false, pushed = !aimed;
		for (int i = 0; i < 1200; i++)
		{
			if (pushed)
			{
				pushed = pos.x - 16 < maxs.x && pos.x + 16 > mins.x &&
						 pos.y - 16 < maxs.y && pos.y + 16 > mins.y &&
						 pos.z - 24 < maxs.z && pos.z + 32 > mins.z;
			}
			if (!pushed)
				vel.z = std::max(vel.z - gravity * dt, -maxSpeed);

			const vec3 next = pos + vel * dt;
			if (PlayerBlocked(solids, next))
			{
				hit = true;
				break;
			}
			pos = next;
			path.push_back(pos);
			if (glm::any(glm::greaterThan(glm::abs(pos), vec3((float)g_cfgEditor.MapSize))))
				break;
		}

		const float alpha = std::find(selected.begin(), selected.end(), e) != selected.end() ? 1.0f : 0.45f;

		if (GhostFx::camera)
		{	// a flat band, wide and not deep
			glDisable(GL_CULL_FACE);
			const int st = std::max(1, (int)path.size() / 150);
			std::vector<vec3> thin;
			for (size_t k = 0; k < path.size(); k += st)
				thin.push_back(path[k]);
			if (thin.back() != path.back())
				thin.push_back(path.back());
			GhostFx::Solid(true);
			GhostFx::Begin();	// band and arrows count as one shape: a pixel is drawn once
			GhostFx::Ribbon(thin.data(), (int)thin.size(), g_colors.jumpArc, alpha, 0.7f);
		}
		else
		{
			glLineWidth(2);
			glBegin(GL_LINE_STRIP);
			for (size_t k = 0; k < path.size(); k++)
			{	// dim at the pad, strong where it lands
				glColor4f(g_colors.jumpArc.r, g_colors.jumpArc.g, g_colors.jumpArc.b, alpha * (0.25f + 0.75f * k / path.size()));
				glVertex3fv(&path[k].x);
			}
			glEnd();
		}
		{	// dots flowing along the arc, the way the player flies
			const int stride = std::max(1, (int)path.size() / 150);
			std::vector<vec3> thin;
			for (size_t k = 0; k < path.size(); k += stride)
				thin.push_back(path[k]);
			if (thin.back() != path.back())
				thin.push_back(path.back());
			GhostFx::DotsPath(thin.data(), (int)thin.size(), g_colors.jumpArc, alpha, alpha > 0.99f);
		}
		if (GhostFx::camera)
		{
			GhostFx::End();
			GhostFx::Solid(false);
		}
		glLineWidth(1);

		auto box = [](const vec3 &lo, const vec3 &hi) {
			glBegin(GL_LINES);
			for (int axis = 0; axis < 3; axis++)
			{
				const int u = (axis + 1) % 3, v = (axis + 2) % 3;
				for (int i = 0; i < 4; i++)
				{
					vec3 a;
					a[u] = (i & 1) ? hi[u] : lo[u];
					a[v] = (i & 2) ? hi[v] : lo[v];
					a[axis] = lo[axis];
					glVertex3fv(&a.x);
					a[axis] = hi[axis];
					glVertex3fv(&a.x);
				}
			}
			glEnd();
		};
		if (tent)
		{	// the peak marker in the arc's colour
			vec3 lo = tpos - vec3(8.0f), hi = tpos + vec3(8.0f);
			if (tent->IsPoint() && tent->brushes.ENext() != &tent->brushes)
			{
				lo = tent->brushes.ENext()->mins + ofsOf(tent);
				hi = tent->brushes.ENext()->maxs + ofsOf(tent);
			}
			glColor4f(g_colors.jumpArc.r, g_colors.jumpArc.g, g_colors.jumpArc.b, alpha);
			box(lo, hi);
		}

		if (!hit)
			continue;

		// something just underneath means they came down on it
		const bool landed = vel.z <= 0 && PlayerBlocked(solids, pos - vec3(0, 0, 12));
		if (landed)	// the arc's colour; red only when it runs into a wall or ceiling
			glColor4f(g_colors.jumpArc.r, g_colors.jumpArc.g, g_colors.jumpArc.b, alpha);
		else
			glColor4f(1.0f, 0.25f, 0.2f, alpha);

		const vec3 lo = pos + vec3(-16, -16, -24), hi = pos + vec3(16, 16, 32);
		glBegin(GL_LINES);
		for (int axis = 0; axis < 3; axis++)
		{
			const int u = (axis + 1) % 3, v = (axis + 2) % 3;
			for (int i = 0; i < 4; i++)
			{
				vec3 a;
				a[u] = (i & 1) ? hi[u] : lo[u];
				a[v] = (i & 2) ? hi[v] : lo[v];
				a[axis] = lo[axis];
				glVertex3fv(&a.x);
				a[axis] = hi[axis];
				glVertex3fv(&a.x);
			}
		}
		glEnd();
	}

	if (keysChanged)
		WndMain_UpdateWindows(W_ENTITY);	// the inspector shows the new angles / speed
	glPopAttrib();
}

void Renderer::GLSelectionColor()
{
	glColor4f(g_colors.selection[0],
			g_colors.selection[1],
			g_colors.selection[2],
			1.0f);
}

void Renderer::GLSelectionColorAlpha(float alpha)
{
	glColor4f(g_colors.selection[0],
			g_colors.selection[1],
			g_colors.selection[2],
			alpha);
}

void Renderer::Text(const char *str, int x, int y)
{
	glRasterPos2f(x,y);
	glCallLists(strlen(str), GL_UNSIGNED_BYTE, str);
}

/*
==============
DrawViewLabel
==============
*/
void DrawViewLabel(const char *name, int width, int height, bool lowerRight)
{
	glPushAttrib(GL_ENABLE_BIT | GL_CURRENT_BIT | GL_TRANSFORM_BIT);
	glDisable(GL_TEXTURE_1D);
	glDisable(GL_TEXTURE_2D);
	glDisable(GL_DEPTH_TEST);
	glDisable(GL_LIGHTING);
	glDisable(GL_BLEND);
	glMatrixMode(GL_PROJECTION);
	glPushMatrix();
	glLoadIdentity();
	glOrtho(0, width, 0, height, -1, 1);
	glMatrixMode(GL_MODELVIEW);
	glPushMatrix();
	glLoadIdentity();

	// clear of the grid coordinates along the top and left edges
	glColor3f(1.0f, 1.0f, 1.0f);
	GLsizei len = (GLsizei)strlen(name);
	if (lowerRight)
	{
		// draw once invisibly to measure how far the text moves the raster position
		GLfloat end[4];
		glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
		glRasterPos2i(0, 10);
		glCallLists(len, GL_UNSIGNED_BYTE, name);
		glGetFloatv(GL_CURRENT_RASTER_POSITION, end);
		glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
		glRasterPos2i(width - (int)end[0] - 10, 10);
	}
	else
		glRasterPos2i(40, height - 28);
	glCallLists(len, GL_UNSIGNED_BYTE, name);

	glPopMatrix();
	glMatrixMode(GL_PROJECTION);
	glPopMatrix();
	glPopAttrib();
}
