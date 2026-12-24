//==============================
//	Validate.cpp
//==============================

#include <algorithm>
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
#include "modify.h"
#include "Command.h"
#include "CmdBrushMod.h"
#include "Validate.h"

#include <map>
#include <set>
#include <vector>
#include <string>

namespace
{
	struct Issue { Entity *e; Brush *b; Brush *b2; };	// b2: the second brush of a z-fighting pair (what the fix deletes)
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
	void Report(bool error, const std::string &text, Entity *e = nullptr, Brush *b = nullptr, Brush *b2 = nullptr)
	{
		std::string line = "  ";
		if (e || b)
		{
			issues.push_back({ e, b, b2 });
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

	// right click on a z-fight line: offer to delete the second brush of the pair
	bool SnapBrush(Brush *b);

	int IssueOf(const std::string &line)
	{
		size_t open = line.find('['), close = line.find(']');
		if (open == std::string::npos || close == std::string::npos || close < open + 2 || open > 4)
			return -1;
		int n = atoi(line.c_str() + open + 1);
		return (n >= 1 && n <= (int)issues.size()) ? n - 1 : -1;
	}

	const char *FixLabel(const std::string &line)
	{
		int i = IssueOf(line);
		static std::string label;
		if (i >= 0 && issues[i].b2 && line.find("z-fight") != std::string::npos)
		{
			label = "Fix: delete the smaller brush at " + Where(issues[i].b2->Center()) + " (Ctrl+Z undoes)";
			return label.c_str();
		}
		if (i >= 0 && issues[i].b && line.find("off the whole-unit grid") != std::string::npos)
			return "Fix: snap the brush's corners to the grid (Ctrl+Z undoes)";
		return nullptr;
	}

	bool FixRun(const std::string &line)
	{
		int i = IssueOf(line);
		if (i >= 0 && !issues[i].b2 && issues[i].b && line.find("off the whole-unit grid") != std::string::npos)
		{
			if (!AliveBrush(issues[i].b))
			{
				Log::Print("  that one has changed since the check, check the map again\n");
				return true;
			}
			if (SnapBrush(issues[i].b))
			{
				Log::Print("  snapped the brush's corners to the grid\n");
				WndMain_UpdateWindows(W_SCENE | W_ENTITY);
				Validate::CheckMap();	// check again so the fixed line goes away
			}
			else
				Log::Print("  can't snap that brush without breaking its shape, left as it is\n");
			return true;
		}
		if (i < 0 || !issues[i].b2)
			return false;
		Brush *b2 = issues[i].b2;
		if (!AliveBrush(b2))
		{
			Log::Print("  that one has changed since the check, check the map again\n");
			return true;
		}
		Selection::DeselectAll();
		Selection::SelectBrushSorted(b2);
		Modify::Delete();
		issues[i].b2 = nullptr;
		Log::Print("  deleted the smaller brush of that pair\n");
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
	struct Pending { bool error; std::string text; Entity *e; Brush *b; Brush *b2 = nullptr; };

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
			Report(p.error, p.text, p.e, p.b, p.b2);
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

	// area of the overlap of two coplanar convex faces (A clipped by the side planes of B)
	double OverlapArea(Face *fa, Face *fb)
	{
		const vec3 n = fa->plane.normal;
		Winding &wa = fa->GetWinding(), &wb = fb->GetWinding();
		std::vector<dvec3> poly;
		for (int i = 0; i < wa.Count(); i++)
			poly.push_back(dvec3(wa.Vertex(i)->point));
		const int nb = wb.Count();
		for (int i = 0; i < nb && poly.size() >= 3; i++)
		{
			const dvec3 e0 = dvec3(wb.Vertex(i)->point), e1 = dvec3(wb.Vertex((i + 1) % nb)->point);
			const dvec3 side = glm::cross(dvec3(n), e1 - e0);	// points out of B's face
			std::vector<dvec3> out;
			for (size_t k = 0; k < poly.size(); k++)
			{
				const dvec3 &a = poly[k], &b = poly[(k + 1) % poly.size()];
				const double da = glm::dot(side, a - e0), db = glm::dot(side, b - e0);
				if (da <= 0)
					out.push_back(a);
				if ((da < 0 && db > 0) || (da > 0 && db < 0))
					out.push_back(a + (b - a) * (da / (da - db)));
			}
			poly.swap(out);
		}
		if (poly.size() < 3)
			return 0;
		dvec3 sum(0);
		for (size_t k = 0; k < poly.size(); k++)
			sum += glm::cross(poly[k], poly[(k + 1) % poly.size()]);
		return fabs(glm::dot(sum, dvec3(n))) * 0.5;
	}

	// brushes whose faces lie in the same plane facing the same way and overlap: they z-fight
	void CheckZFight(std::vector<Brush*> &wb, std::vector<Pending> &out)
	{
		std::vector<Brush*> v;
		for (Brush *b : wb)
		{
			bool sky = false;	// sky brushes are left out of the check
			for (Face *f = b->faces; f; f = f->fnext)
				if (f->texdef.Tex() && !_strnicmp(f->texdef.Tex()->name.c_str(), "sky", 3))
					sky = true;
			if (!sky && !Special(b))
				v.push_back(b);
		}
		std::sort(v.begin(), v.end(), [](Brush *a, Brush *b) { return a->mins[0] < b->mins[0]; });
		for (size_t i = 0; i < v.size(); i++)
			for (size_t j = i + 1; j < v.size() && v[j]->mins[0] < v[i]->maxs[0]; j++)
			{
				Brush *a = v[i], *b = v[j];
				if (a->mins[1] >= b->maxs[1] || b->mins[1] >= a->maxs[1] || a->mins[2] >= b->maxs[2] || b->mins[2] >= a->maxs[2])
					continue;
				bool done = false;
				for (Face *fa = a->faces; fa && !done; fa = fa->fnext)
					for (Face *fb = b->faces; fb && !done; fb = fb->fnext)
					{
						if (glm::dot(vec3(fa->plane.normal), vec3(fb->plane.normal)) < 0.9999f || fabs((double)fa->plane.dist - fb->plane.dist) > 0.05)
							continue;
						const double area = OverlapArea(fa, fb);
						if (area < 1.0)
							continue;
						// the smaller brush is the one the fix removes (a brush inside the other has the smaller box)
						auto vol = [](Brush *x) { return (double)(x->maxs[0] - x->mins[0]) * (x->maxs[1] - x->mins[1]) * (x->maxs[2] - x->mins[2]); };
						Brush *keep = vol(a) >= vol(b) ? a : b, *gone = keep == a ? b : a;
						out.push_back({ false, "Brush at " + Where(a->Center()) + " and brush at " + Where(b->Center()) + ": faces share a plane and overlap (" + std::to_string((int)area) + " sq units), they z-fight. The fix deletes the smaller one, at " + Where(gone->Center()), nullptr, gone, gone });
						done = true;
					}
			}
	}

	bool OnGrid(float v) { if (g_fineGeometry) v *= 8; return fabsf(v - floorf(v + 0.5f)) < 0.01f; }

	// one undo step for the snap fix: the brush's faces are swapped for the snapped ones
	class CmdSnapFix : public Command
	{
	public:
		CmdSnapFix() : Command("Snap Brush To Grid") {}
		CmdBrushMod bm;
		Brush *br = nullptr;
		void MarkLive() { state = LIVE; }	// else the queue throws it away as a no-op
	private:
		void Do_Impl() { bm.Do(); }
		void Undo_Impl() { bm.Undo(); }
		void Redo_Impl() { bm.Redo(); }
		void Sel_Impl() { Selection::HandleBrush(br, false); }
	};

	// snap the brush's corners to whole units: each face's plane is rebuilt from three of its snapped
	// corners. only kept when the result is still a closed convex brush with every corner on the grid
	bool SnapBrush(Brush *b)
	{
		struct P3 { vec3 p[3]; };
		std::vector<P3> np;
		for (Face *f = b->faces; f; f = f->fnext)
		{
			if (!f->HasWinding())
				return false;
			Winding &w = f->GetWinding();
			std::vector<vec3> v;
			for (int i = 0; i < w.Count(); i++)
				v.push_back(roundGeo(vec3(w.Vertex(i)->point)));
			P3 q;
			bool found = false;
			for (size_t i = 0; i + 2 < v.size() + 0 && !found; i++)
				for (size_t j = i + 1; j < v.size() && !found; j++)
					for (size_t k = j + 1; k < v.size() && !found; k++)
						if (glm::length(glm::cross(v[i] - v[j], v[k] - v[j])) > (g_fineGeometry ? 0.01f : 0.5f))
						{
							q.p[0] = v[i]; q.p[1] = v[j]; q.p[2] = v[k];
							found = true;
						}
			if (!found)
				return false;
			// same facing as before (Make() takes the normal from the point order)
			const vec3 n = glm::cross(q.p[0] - q.p[1], q.p[2] - q.p[1]);
			if (glm::dot(n, vec3(f->plane.normal)) < 0)
				std::swap(q.p[0], q.p[2]);
			np.push_back(q);
		}

		CmdSnapFix *cmd = new CmdSnapFix();
		cmd->br = b;
		cmd->bm.ModifyBrush(b);
		size_t k = 0;
		bool ok = true;
		for (Face *f = b->faces; f && k < np.size(); f = f->fnext, k++)
		{
			for (int i = 0; i < 3; i++)
				f->plane.pts[i] = np[k].p[i];
			if (!f->plane.Make())
				ok = false;
		}
		if (ok)
			ok = b->Build() && Valid(b) && Convex(b);
		if (ok)
			for (Face *f = b->faces; f && ok; f = f->fnext)
			{
				Winding &w = f->GetWinding();
				for (int i = 0; i < w.Count(); i++)
				{
					const vec3 &p = w.Vertex(i)->point;
					if (!OnGrid(p[0]) || !OnGrid(p[1]) || !OnGrid(p[2]))
						ok = false;
				}
			}
		if (!ok)
		{
			cmd->bm.RevertBrush(b);
			b->Build();
			delete cmd;
			return false;
		}
		cmd->MarkLive();
		g_cmdQueue.Complete(cmd);
		return true;
	}

	void CheckGeometry(const std::vector<Entity*> &all)
	{
		std::vector<Pending> offgrid, embedded, zfight;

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

		CheckZFight(wb, zfight);
		Flush("Z-fighting overlaps", zfight);
		Flush("Brushes off the grid", offgrid);
		Flush("Entities inside solid", embedded);
	}
}

void Validate::CheckMap()
{
	issues.clear();
	numErrors = numWarnings = 0;
	WndConsole::lineClick = LineClick;
	WndConsole::lineFixLabel = FixLabel;
	WndConsole::lineFixRun = FixRun;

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
