//==============================
//	Validate.cpp
//==============================

#include "pre.h"
#include "qe3.h"
#include "map.h"
#include "select.h"
#include "entity.h"
#include "entclass.h"
#include "Texture.h"
#include "CameraView.h"
#include "GridView.h"
#include "ZView.h"
#include "textures.h"
#include "TextureGroup.h"
#include "WndConsole.h"
#include "Log.h"
#include "points.h"
#include "Validate.h"

#include <map>
#include <set>
#include <vector>
#include <string>

namespace
{
	struct Issue { Entity *e; Brush *b; };
	std::vector<Issue> issues;	// what the numbered console lines point at
	int numErrors = 0, numWarnings = 0;

	std::string Num(float f)
	{
		char buf[32];
		snprintf(buf, sizeof(buf), "%g", f);
		return buf;
	}

	std::string Where(const vec3 &v)
	{
		return "(" + Num(v[0]) + " " + Num(v[1]) + " " + Num(v[2]) + ")";
	}

	// target = the entity or brush a double click should go to (either may be null)
	void Report(bool error, const std::string &text, Entity *e = nullptr, Brush *b = nullptr)
	{
		std::string line = "  ";
		if (e || b)
		{
			issues.push_back({ e, b });
			line += "[" + std::to_string(issues.size()) + "] ";
		}
		line += text + "\n";
		Log::PrintColor(line.c_str(), error ? Log::ErrorColor : Log::WarningColor);
		(error ? numErrors : numWarnings)++;
	}

	std::string Name(Entity *e)
	{
		std::string c = e->GetKeyValue("classname");
		return c.empty() ? "entity" : c;
	}

	bool Unknown(Texture *t)
	{
		for (Texture *u = Textures::group_unknown.first; u; u = u->next)
			if (u == t)
				return true;
		return false;
	}

	bool AliveEntity(Entity *e)
	{
		if (e == g_map.world)
			return true;
		for (Entity *x = g_map.entities.Next(); x != &g_map.entities; x = x->Next())
			if (x == e)
				return true;
		return false;
	}

	bool AliveBrush(Brush *b)
	{
		if (!AliveEntity(b->owner))
			return false;
		for (Brush *x = b->owner->brushes.ENext(); x != &b->owner->brushes; x = x->ENext())
			if (x == b)
				return true;
		return false;
	}

	// a double click on a numbered line
	bool LineClick(const std::string &line)
	{
		size_t open = line.find('[');
		size_t close = line.find(']');
		if (open == std::string::npos || close == std::string::npos || close < open + 2 || open > 4)
			return false;
		int n = atoi(line.c_str() + open + 1);
		if (n < 1 || n > (int)issues.size())
			return false;

		Issue &is = issues[n - 1];
		if (is.b ? !AliveBrush(is.b) : (!is.e || !AliveEntity(is.e)))
		{
			Log::Print("  that one has changed since the check, check the map again\n");
			return true;
		}

		Selection::DeselectAll();
		if (is.b)
			Selection::SelectBrushSorted(is.b);
		else
			for (Brush *b = is.e->brushes.ENext(); b != &is.e->brushes; b = b->ENext())
				Selection::SelectBrushSorted(b);

		if (Selection::HasBrushes())
		{
			for (int i = 0; i < 4; i++)
				g_vGrid[i].PositionView();
			g_vCamera.PositionCenter();
			g_vZ.PositionCenter();
		}
		WndMain_UpdateWindows(W_SCENE | W_ENTITY);
		return true;
	}

	// convex when no corner of any face sticks out past another face's plane (planes point outward).
	// Brush::IsConvex is for vertex editing and has the sign the other way round
	bool Convex(Brush *b)
	{
		for (Face *f1 = b->faces; f1; f1 = f1->fnext)
		{
			if (!f1->HasWinding())
				continue;
			Winding &w = f1->GetWinding();
			for (Face *f2 = b->faces; f2; f2 = f2->fnext)
			{
				if (f1 == f2 || !f2->HasWinding())
					continue;
				for (int i = 0; i < w.Count(); i++)
				{
					const vec3 &p = w.Vertex(i)->point;
					double d = (double)f2->plane.normal[0] * p[0] + (double)f2->plane.normal[1] * p[1] + (double)f2->plane.normal[2] * p[2] - f2->plane.dist;
					if (d > 0.1)
						return false;
				}
			}
		}
		return true;
	}

	void CheckBrush(Entity *e, Brush *b, std::map<std::string, std::pair<int, Brush*>> &missing)
	{
		const float half = g_cfgEditor.MapSize * 0.5f;
		std::string who = Name(e) + " brush at " + Where(b->Center());

		int faces = b->NumFaces();
		bool noGeo = false;
		for (Face *f = b->faces; f; f = f->fnext)
			if (!f->HasWinding())
				noGeo = true;

		if (faces < 4)
			Report(true, who + ": only " + std::to_string(faces) + " faces, not a solid", e, b);
		else if (noGeo)
			Report(true, who + ": a face has no geometry (planes don't close up)", e, b);
		else if (!Convex(b))
			Report(true, who + ": not convex", e, b);
		else if (b->maxs[0] - b->mins[0] <= 0.01f || b->maxs[1] - b->mins[1] <= 0.01f || b->maxs[2] - b->mins[2] <= 0.01f)
			Report(true, who + ": zero thickness", e, b);

		for (int i = 0; i < 3; i++)
			if (b->mins[i] < -half || b->maxs[i] > half)
			{
				Report(true, who + ": outside the world bounds (+-" + Num(half) + ")", e, b);
				break;
			}

		for (Face *f = b->faces; f; f = f->fnext)
		{
			Texture *t = f->texdef.Tex();
			if (!t || !Unknown(t))
				continue;
			auto &m = missing[t->name];
			if (!m.second)
				m.second = b;
			m.first++;
		}
	}
	struct Pending { bool error; std::string text; Entity *e; Brush *b; };

	// prints a group header with the count, then its lines (each one keeps its double click target)
	void Flush(const char *title, std::vector<Pending> &v, size_t cap = 100)
	{
		if (v.empty())
			return;
		std::string h = std::string(title) + " (" + std::to_string(v.size()) + "):\n";
		Log::Print(h.c_str());
		size_t n = 0;
		for (Pending &p : v)
		{
			if (n++ >= cap)
			{
				std::string m = "  ... and " + std::to_string(v.size() - cap) + " more\n";
				Log::Print(m.c_str());
				numWarnings += (int)(v.size() - cap);
				break;
			}
			Report(p.error, p.text, p.e, p.b);
		}
		v.clear();
	}

	// signed distance of p in front of the plane of f (positive = outside the brush)
	double Dist(Face *f, const vec3 &p)
	{
		return (double)f->plane.normal[0] * p[0] + (double)f->plane.normal[1] * p[1] + (double)f->plane.normal[2] * p[2] - f->plane.dist;
	}

	// true when some face plane of a has all of b's corners on its outer side (touching counts as outside)
	bool SeparatedBy(Brush *a, Brush *b)
	{
		for (Face *fa = a->faces; fa; fa = fa->fnext)
		{
			if (!fa->HasWinding())
				continue;
			bool allOut = true;
			for (Face *fb = b->faces; fb && allOut; fb = fb->fnext)
			{
				if (!fb->HasWinding())
					continue;
				Winding &w = fb->GetWinding();
				for (int i = 0; i < w.Count(); i++)
					if (Dist(fa, w.Vertex(i)->point) < -0.1)
					{
						allOut = false;
						break;
					}
			}
			if (allOut)
				return true;
		}
		return false;
	}

	bool Valid(Brush *b)
	{
		if (b->NumFaces() < 4)
			return false;
		for (Face *f = b->faces; f; f = f->fnext)
			if (!f->HasWinding())
				return false;
		return true;
	}

	// textures of brushes that are not real world geometry (a point inside them is fine)
	bool Special(Brush *b)
	{
		for (Face *f = b->faces; f; f = f->fnext)
		{
			Texture *t = f->texdef.Tex();
			if (!t)
				continue;
			std::string n = t->name;
			for (char &c : n) c = (char)tolower((unsigned char)c);
			if (n.compare(0, 4, "clip") == 0 || n.compare(0, 4, "skip") == 0 || n.compare(0, 4, "hint") == 0 ||
				n.compare(0, 7, "trigger") == 0 || n.compare(0, 6, "origin") == 0 || n.compare(0, 4, "null") == 0)
				return true;
		}
		return false;
	}

	bool Inside(Brush *b, const vec3 &p)
	{
		for (Face *f = b->faces; f; f = f->fnext)
			if (Dist(f, p) > -0.1)
				return false;
		return true;
	}

	bool OnGrid(float v) { return fabsf(v - floorf(v + 0.5f)) < 0.01f; }

	void CheckGeometry(const std::vector<Entity*> &all)
	{
		std::vector<Pending> offgrid, embedded;

		// world brushes only: brush entities (doors, plats) overlapping the world is normal
		std::vector<Brush*> wb;
		for (Brush *b = g_map.world->brushes.ENext(); b != &g_map.world->brushes; b = b->ENext())
			if (Valid(b) && Convex(b))
				wb.push_back(b);

		for (Entity *e : all)
		{
			if (!e)
				continue;
			if (e->IsBrush() || e->IsWorld())
				for (Brush *b = e->brushes.ENext(); b != &e->brushes; b = b->ENext())
				{
					if (!Valid(b))
						continue;
					int bad = 0;
					for (Face *f = b->faces; f; f = f->fnext)
					{
						Winding &w = f->GetWinding();
						for (int i = 0; i < w.Count(); i++)
						{
							const vec3 &p = w.Vertex(i)->point;
							if (!OnGrid(p[0]) || !OnGrid(p[1]) || !OnGrid(p[2]))
								bad++;
						}
					}
					if (bad)
						offgrid.push_back({ false, Name(e) + " brush at " + Where(b->Center()) + ": " + std::to_string(bad) + " corner(s) off the whole-unit grid", nullptr, b });
				}
			else if (e->IsPoint())
			{
				vec3 c = e->GetCenter();
				for (Brush *b : wb)
					if (c[0] > b->mins[0] && c[0] < b->maxs[0] && c[1] > b->mins[1] && c[1] < b->maxs[1] && c[2] > b->mins[2] && c[2] < b->maxs[2] &&
						!Special(b) && Inside(b, c))
					{
						embedded.push_back({ true, Name(e) + " at " + Where(c) + " is inside a solid brush", e, nullptr });
						break;
					}
			}
		}

		Flush("Brushes off the grid", offgrid);
		Flush("Entities inside solid", embedded);
	}
}

void Validate::CheckMap()
{
	issues.clear();
	numErrors = numWarnings = 0;
	WndConsole::lineClick = LineClick;

	std::vector<Entity*> all;
	all.push_back(g_map.world);
	for (Entity *e = g_map.entities.Next(); e != &g_map.entities; e = e->Next())
		all.push_back(e);

	Log::Print("Checking map...\n");

	bool hasStart = false;
	std::map<std::string, std::vector<Entity*>> targetnames;
	std::map<std::string, std::pair<int, Brush*>> missing;	// texture name -> faces, first brush

	for (Entity *e : all)
	{
		if (!e) continue;
		std::string cls = e->GetKeyValue("classname");
		std::string tn = e->GetKeyValue("targetname");
		if (!tn.empty())
			targetnames[tn].push_back(e);
		if (cls == "info_player_start")
			hasStart = true;

		if (!e->IsWorld())
		{
			if (e->eclass && (e->eclass->form & EntClass::ECF_UNKNOWN))
				Report(true, "unknown class '" + cls + "' at " + Where(e->GetCenter()), e);
			else if (e->IsBrush() && e->brushes.ENext() == &e->brushes)
				Report(true, cls + " has no brushes", e);

			if (cls == "light" || cls == "light_fluoro" || cls == "light_fluorospark")
			{
				std::string lv = e->GetKeyValue("light");
				if (lv.empty())
					Report(false, cls + " at " + Where(e->GetCenter()) + ": no light value (the engine default, 300, is used)", e);
				else if (atof(lv.c_str()) <= 0)
					Report(false, cls + " at " + Where(e->GetCenter()) + ": light value " + lv + " gives no light", e);
			}
		}

		if (e->IsBrush() || e->IsWorld())
			for (Brush *b = e->brushes.ENext(); b != &e->brushes; b = b->ENext())
				CheckBrush(e, b, missing);
	}

	if (!hasStart)
		Report(true, "no info_player_start in the map");

	for (auto &m : missing)
		Report(false, "texture '" + m.first + "' not found in any loaded wad (" + std::to_string(m.second.first) + " faces)", nullptr, m.second.second);

	// targets and targetnames
	std::set<std::string> targeted;
	for (Entity *e : all)
	{
		if (!e || e->IsWorld())
			continue;
		for (const char *key : { "target", "killtarget" })
		{
			std::string t = e->GetKeyValue(key);
			if (t.empty())
				continue;
			targeted.insert(t);
			if (targetnames.find(t) == targetnames.end())
				Report(true, Name(e) + " at " + Where(e->GetCenter()) + ": " + key + " '" + t + "' matches no targetname", e);
		}
	}
	for (auto &tn : targetnames)
	{
		if (tn.second.size() > 1 && Name(tn.second[0]) == "info_teleport_destination")
			Report(false, "targetname '" + tn.first + "' is used by " + std::to_string(tn.second.size()) + " teleport destinations", tn.second[1]);
		if (targeted.count(tn.first))
			continue;
		Entity *e = tn.second[0];
		if (Name(e).compare(0, 5, "light") == 0)	// lights are switched by name from the game code
			continue;
		Report(false, Name(e) + " at " + Where(e->GetCenter()) + ": targetname '" + tn.first + "' is never targeted", e);
	}

	CheckGeometry(all);

	if (Pointfile_Exists())
	{
		Log::PrintColor("  Leak: a .pts file from the last compile exists, so that compile found a leak (loading it now; it may be out of date if the map changed since).\n", Log::ErrorColor);
		numErrors++;
		Pointfile_Check();
	}

	if (!numErrors && !numWarnings)
		Log::PrintColor("Map check: all good.\n", Log::GoodColor);
	else
	{
		std::string s = "Map check: " + std::to_string(numErrors) + " error(s), " + std::to_string(numWarnings) + " warning(s). Double click a [number] line to select it.\n";
		Log::PrintColor(s.c_str(), numErrors ? Log::ErrorColor : Log::WarningColor);
		if (!WndMain_ConsoleShown())
			WndMain_ToggleConsole();		// show the console when there's something to read
	}
}
