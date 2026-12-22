//==============================
//	select.c
//==============================

#include "pre.h"
#include "qe3.h"
#include "select.h"
#include "Layers.h"
#include "Groups.h"
#include <set>
#include <algorithm>
#include "map.h"
#include "TextureView.h"
#include "Tool.h"
#include "winding.h"
#include "modify.h"
#include "CmdTranslate.h"
#include "CmdSetKeyvalue.h"
#include "SelSets.h"

Brush	g_brSelectedBrushes;	// highlighted
bool	g_bSelectionChanged;
select_t	Selection::g_selMode;
std::vector<Face*> Selection::faces;
vec3	Selection::g_vMins, Selection::g_vMaxs;

void Selection::Changed() { g_bSelectionChanged = true;  }

/*
================
Selection::HandleChange

lunaran: handle all consequences of the selection changing in one place, so that
ui updates are consistent, centralized, and not repeated unnecessarily
================
*/
void Selection::HandleChange()
{
	if (!g_bSelectionChanged) return;

	Layers::DeselectFrozen();	// box selects, select all and the like can pick them up
	SelSets::SelectionChanged();

	vec3 vSize;

	if (HasBrushes())
	{
		CalcBounds();
		vSize = g_vMaxs - g_vMins;

		// Radiant-style summary: brush and entity counts, plus the selection's size
		int nBrushes = 0;
		std::set<Entity*> ents;
		for (Brush* b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = b->Next())
		{
			if (!b->owner->IsPoint())
				nBrushes++;
			if (!b->owner->IsWorld())
				ents.insert(b->owner);
		}

		std::string line = "Selected:";
		if (nBrushes)
			line += " " + std::to_string(nBrushes) + (nBrushes == 1 ? " brush" : " brushes");
		if (!ents.empty())
		{
			int nEnts = (int)ents.size();
			line += (nBrushes ? ", " : " ") + std::to_string(nEnts) + (nEnts == 1 ? " entity" : " entities");
			if (nEnts == 1)
				line += " (" + (*ents.begin())->GetKeyValue("classname") + ")";
		}
		char sz[96];
		snprintf(sz, sizeof(sz), "   Size: %g x %g x %g", vSize[0], vSize[1], vSize[2]);
		line += sz;
		WndMain_Status(line.c_str(), 3);
	}
	else if (!faces.empty())
	{
		vec3 mins, maxs;
		ClearBounds(mins, maxs);
		for (Face* f : faces)
			f->AddBounds(mins, maxs);
		vSize = maxs - mins;

		char line[128];
		int nf = (int)faces.size();
		snprintf(line, sizeof(line), "Selected: %d face%s   Size: %g x %g x %g",
			nf, nf == 1 ? "" : "s", vSize[0], vSize[1], vSize[2]);
		WndMain_Status(line, 3);
	}
	else
	{
		WndMain_Status("", 3);
	}

	for (auto tIt = Tool::stack.begin(); tIt != Tool::stack.end(); ++tIt)
	{
		(*tIt)->SelectionChanged();
	}

	WndMain_UpdateWindows(W_SCENE|W_ENTITY|W_SURF);
	if (g_cfgUI.PathlineMode == TargetGraph::tgm_selected || 
		g_cfgUI.PathlineMode == TargetGraph::tgm_selected_path )
		WndMain_UpdateWindows(W_TARGETGRAPH);

	WndMain_SelectionChanged();
	g_bSelectionChanged = false;
}

/*
================
interface functions
================
*/
bool Selection::HasBrushes()
{
	return (g_brSelectedBrushes.Next() && (g_brSelectedBrushes.Next() != &g_brSelectedBrushes));
}
int Selection::NumFaces()
{
	return faces.size();
}
bool Selection::IsEmpty()
{
	return !( HasBrushes() || faces.size() );
}
bool Selection::OnlyPointEntities()
{
	for (Brush* b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = b->Next())
		if (b->owner->IsBrush())
			return false;

	return true;
}
bool Selection::OnlyBrushEntities()
{
	for (Brush* b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = b->Next())
		if (b->owner->IsPoint())
			return false;

	return true;
}
bool Selection::OnlyWorldBrushes()
{
	for (Brush* b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = b->Next())
		if (!b->owner->IsWorld())
			return false;

	return true;
}
int Selection::NumBrushes()
{
	int i = 0;
	for (Brush* b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = b->Next()) i++;
	return i;
}
bool Selection::OneBrushEntity()
{
	Entity *first = nullptr;
	for (Brush* b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = b->Next())
	{
		if (b->owner->IsPoint() || b->owner->IsWorld())
			return false;
		if (!first)
			first = b->owner;
		else if (first != b->owner)
			return false;
	}

	return true;
}

/*
=================
Selection::IsBrushSelected
=================
*/
bool Selection::IsBrushSelected(const Brush* bSel)
{
	return bSel->IsOnList(g_brSelectedBrushes);
}

/*
=================
Selection::IsEntitySelected
=================
*/
bool Selection::IsEntitySelected(const Entity* eSel)
{
	Brush* b;

	for (b = g_brSelectedBrushes.Next(); (b != nullptr) && (b != &g_brSelectedBrushes); b = b->Next())
		if (b->owner == eSel)
			return true;

	return false;
}

/*
================
Selection::SelectBrush
================
*/
void Selection::SelectBrush(Brush* b)
{
	if (b->IsLinked())
		b->RemoveFromList();

	b->AddToList(g_brSelectedBrushes);
	Selection::Changed();
}

/*
================
Selection::SelectBrushSorted
add a brush to the selected list, but adjacent to other brushes in the same entity
================
*/
void Selection::SelectBrushSorted(Brush* b)
{
	if (b->IsLinked())
		b->RemoveFromList();

	// world brushes, point entities, and brush ents with only one brush go to the end 
	// of the list, so we don't keep looping over them looking for buddies
	if (b->owner->IsWorld() || b->owner->IsPoint() || b->ENext() == b)
	{
		//b->AddToList(g_brSelectedBrushes.prev);
		b->AddToList(g_brSelectedBrushes); // no, actually, add them up front because selection order matters
		Selection::Changed();
		return;
	}

	Brush* bCur;

	for (bCur = g_brSelectedBrushes.Next(); bCur != &g_brSelectedBrushes; bCur = bCur->Next())
	{
		if (bCur->owner == b->owner)
			break;
	}

	b->AddToList(*bCur);
	Selection::Changed();
}

/*
================
Selection::HandleBrush
================
*/
void Selection::HandleBrush (Brush *brush, bool bComplete)
{
	Brush	   *b;
	Entity   *e;

	DeselectAllFaces();	// sikk - Multiple Face Selection

	// we have hit an unselected brush
	e = brush->owner;
	if (e)
	{
		// select complete entity on first click
		if (!e->IsWorld() && bComplete == true)
		{
			/*
			for (b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = b->Next())
			{
				if (b->owner != e) continue;

				// current entity is partially selected, select just this brush
				//SelectBrush(brush);
				brush->RemoveFromList();
				brush->AddToList(*b);	// add next to its partners to minimize entity fragmentation in the list
				Selection::Changed();
				return;
			}*/
			// current entity is not selected at all, select the whole thing
			for (b = e->brushes.ENext(); b != &e->brushes; b = b->ENext())
			{
				SelectBrushSorted(b);
			}
		}
		else
		{
			// select just this brush
			SelectBrushSorted(brush);
		}
	}
}

/*
================
Selection::DeselectAllFaces
================
*/
bool Selection::DeselectAllFaces()
{
	if (faces.empty()) return false;

	faces.clear();
	//g_vfSelectedFaces[0] = NULL;
	//g_nSelFaceCount = 0;
	g_selMode = sel_brush;

	Selection::Changed();
	return true;
}

/*
================
Selection::IsFaceSelected
================
*/
bool Selection::IsFaceSelected (const Face *face)
{
	//for (int i = 0; i < g_nSelFaceCount; i++)
	//	if (face == g_vfSelectedFaces[i])
	//		return true;
	//return false;

	return (std::find(faces.begin(), faces.end(), face) != faces.end());
}


/*
================
Selection::SelectFace
================
*/
void Selection::SelectFace(Face* f)
{
	assert(!IsFaceSelected(f));
	if (!f->HasWinding())
		return;
	//g_vfSelectedFaces[g_nSelFaceCount++] = f;
	//g_vfSelectedFaces[g_nSelFaceCount] = NULL;	// maintain list null-terminated
	faces.push_back(f);

	Selection::Changed();
}

/*
================
Selection::SelectFaces
================
*/
void Selection::SelectFaces(Brush *b)
{
	for (Face *f = b->faces; f; f = f->fnext)
		if (!IsFaceSelected(f))
			faces.push_back(f);

	Selection::Changed();
}

/*
================
Selection::DeselectFace

returns true or false if face could be deselected or not
================
*/
bool Selection::DeselectFace(const Face* f)
{
	std::vector<Face*>::iterator fIdx;
	fIdx = std::find(faces.begin(), faces.end(), f);
	if (fIdx == faces.end())
		return false;

	faces.erase(fIdx);
	Selection::Changed();
	return true;

	/*
	for (int i = 0; i < g_nSelFaceCount; i++)
	{
		if (f == g_vfSelectedFaces[i])
		{
			g_vfSelectedFaces[i] = NULL;
			for (i; i < g_nSelFaceCount; i++)
				if (g_vfSelectedFaces[i + 1] != NULL)
					g_vfSelectedFaces[i] = g_vfSelectedFaces[i + 1];
				else
					g_vfSelectedFaces[i] = NULL;

			Selection::Changed();
			g_nSelFaceCount--;
			return true;
		}
	}
	return false;
	*/
}

/*
================
Selection::DeselectFace

returns true or false if face could be deselected or not
================
*/
void Selection::DeselectFaces(const Brush *b)
{
	std::vector<Face*>::iterator fIdx;
	for (Face *f = b->faces; f; f = f->fnext)
	{
		fIdx = std::find(faces.begin(), faces.end(), f);
		if (fIdx == faces.end())
			continue;

		faces.erase(fIdx);
	}
	Selection::Changed();
}

/*
===============
Selection::NumBrushFacesSelected
===============
*/
int Selection::NumBrushFacesSelected(const Brush* b)
{
	int sum;
	sum = 0;

	for (auto fIt = faces.begin(); fIt != faces.end(); ++fIt)
	{
		if ((*fIt)->owner == b)
			sum++;
	}
	/*
	for (int i = 0; i < g_nSelFaceCount; i++)
	{
		if (g_vfSelectedFaces[i]->owner == b)
			sum++;
	}
	*/
	return sum;
}

/*
===============
Selection::FacesToBrushes
===============
*/
void Selection::FacesToBrushes(bool partial)
{
	Brush *b;

	if (faces.empty())
		return;

	b = nullptr;
	for (auto fIt = faces.begin(); fIt != faces.end(); ++fIt)
	{
		if ((*fIt)->owner == b)
			continue;

		b = (*fIt)->owner;
		if (partial || NumBrushFacesSelected(b) == b->NumFaces())
		{
			SelectBrushSorted(b);
		}
	}
	DeselectAllFaces();
	Selection::Changed();
	g_selMode = sel_brush;
}

/*
===============
Selection::BrushesToFaces
===============
*/
void Selection::BrushesToFaces()
{
	Brush *b;
	Face *f;

	if (!HasBrushes())
		return;

	for (b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = b->Next())
	{
		for (f = b->faces; f; f = f->fnext)
		{
			SelectFace(f);
		}
	}
	g_selMode = sel_face;
	g_brSelectedBrushes.MergeListIntoList(g_map.brActive);
	Selection::Changed();
}





// ============================================================




/*
===============
Test_BrushFilter
===============
*/
bool Test_BrushFilter(Brush *brush, int flags)
{
//	if ((flags & SF_ENTITIES_FIRST) && brush->owner->IsWorld())
//		return false;
	if (flags & (SF_NOFIXEDSIZE | SF_FACES) && brush->owner->IsPoint())
		return false;
	if (brush->IsFiltered())
		return false;
	if (Layers::IsFrozen(brush->layer))
		return false;	// frozen layers can be seen through for picking
	return true;
}

/*
===============
HitBrush

a hidden Skip face is a hole in the 3D view, so the ray passes through
===============
*/
static Face *HitBrush(Brush *brush, const vec3 origin, const vec3 dir, float *dist, int flags)
{
	Face *face = brush->RayTest(origin, dir, dist);
	if (face && (flags & SF_CAMERA) && (g_cfgUI.ViewFilter & face->texdef.Tex()->showflags & BFL_SKIP))
		return nullptr;
	return face;
}

/*
===============
Selection::TestRay

two selection priorities along a ray: distance, and 'rank' (point/bmodel/world)
- point entities > brush entities > worldspawn
- distance is the higher priority unless SF_ENTITIES_FIRST
- return best trace unless SF_CYCLE, then return next best trace after the lowest already-selected brush on the ray
===============
*/
trace_t Selection::TestRay(const vec3 origin, const vec3 dir, int flags)
{
	Brush	*brush;
	Face	*face;
	trace_t bestP, bestB, bestW;
	float	dist, pMin = 0, bMin = 0, wMin = 0;

	const int DIST_START = g_cfgEditor.MapSize * 2;	// exceed longest diagonal

	bestP.dist = DIST_START;
	bestB.dist = DIST_START;
	bestW.dist = DIST_START;

	if (flags & SF_CYCLE && HasBrushes())
	{
		trace_t	lastS;

		for (brush = g_brSelectedBrushes.Next(); brush != &g_brSelectedBrushes; brush = brush->Next())
		{
			if (!Test_BrushFilter(brush, flags))
				continue;
			face = HitBrush(brush, origin, dir, &dist, flags);
			if (!face || !dist)
				continue;
			if (dist > lastS.dist)	// furthest
				lastS = { brush, face, dist, true };
		}

		if (lastS.brush)
		{
			if (flags & SF_ENTITIES_FIRST)
			{
				if (lastS.brush->owner->IsPoint())
				{
					pMin = lastS.dist;
				}
				else if (!lastS.brush->owner->IsWorld())
				{
					pMin = DIST_START;
					bMin = lastS.dist;
				}
				else
				{
					pMin = bMin = DIST_START;
					wMin = lastS.dist;
				}
			}
			else
				pMin = bMin = wMin = lastS.dist;
		}
	}

	// search unselected
	if (!(flags & SF_SELECTED_ONLY))
	{
		for (brush = g_map.brActive.Next(); brush != &g_map.brActive; brush = brush->Next())
		{
			if (!Test_BrushFilter(brush, flags))
				continue;
			face = HitBrush(brush, origin, dir, &dist, flags);
			if (!face || !dist)
				continue;

			if (brush->owner->IsPoint())
			{
				if (dist < bestP.dist && dist > pMin)
					bestP = { brush, face, dist, false };
			}
			else if (!brush->owner->IsWorld())
			{
				if (dist < bestB.dist && dist > bMin)
					bestB = { brush, face, dist, false };
			}
			else
			{
				if (dist < bestW.dist && dist > wMin)
					bestW = { brush, face, dist, false };
			}
		}
	}

	// search selection
	if ((flags & (SF_FACES|SF_CYCLE)) == 0)
	{
		for (brush = g_brSelectedBrushes.Next(); brush != &g_brSelectedBrushes; brush = brush->Next())
		{
			if (!Test_BrushFilter(brush, flags))
				continue;
			face = HitBrush(brush, origin, dir, &dist, flags);
			if (!face || !dist)
				continue;

			if (brush->owner->IsPoint())
			{
				if (dist < bestP.dist && dist > pMin)
					bestP = { brush, face, dist, true };
			}
			else if (!brush->owner->IsWorld())
			{
				if (dist < bestB.dist && dist > bMin)
					bestB = { brush, face, dist, true };
			}
			else
			{
				if (dist < bestW.dist && dist > wMin)
					bestW = { brush, face, dist, true };
			}
		}
	}

	if (flags & SF_ENTITIES_FIRST)
	{
		if (bestP.brush)
			return bestP;
		if (bestB.brush)
			return bestB;
		if (bestW.brush)
			return bestW;
	}
	else
	{
		if (bestP.dist < bestB.dist && bestP.dist < bestW.dist)
			return bestP;
		if (bestB.dist < bestW.dist)
			return bestB;
		if (bestW.dist < DIST_START)
			return bestW;
	}

	if (flags & SF_CYCLE)	// loop to beginning
		return TestRay(origin, dir, flags - SF_CYCLE);

	return bestW;
}


/*
===============
Selection::DropToFloor

move the selection straight down, as one piece, until something under it stops it
===============
*/
void Selection::DropToFloor()
{
	if (!HasBrushes())
		return;

	const float lift = 0.5f;	// so a surface we're already resting on counts
	float best = -1;

	for (Brush *s = g_brSelectedBrushes.Next(); s != &g_brSelectedBrushes; s = s->Next())
	{
		// probe a 3x3 grid under each brush, just inside its edges
		for (int i = 0; i < 9; i++)
		{
			vec3 from;
			float fx = (i % 3) * 0.5f, fy = (i / 3) * 0.5f;
			from.x = s->mins.x + 0.5f + (s->maxs.x - s->mins.x - 1) * fx;
			from.y = s->mins.y + 0.5f + (s->maxs.y - s->mins.y - 1) * fy;
			from.z = s->mins.z + lift;

			for (Brush *b = g_map.brActive.Next(); b != &g_map.brActive; b = b->Next())
			{
				float dist;
				if (b->IsFiltered() || b->owner->IsPoint())
					continue;
				if (!b->RayTest(from, vec3(0, 0, -1), &dist) || dist <= 0)
					continue;
				// distance for the whole selection to fall before this spot touches
				float fall = dist - lift;
				if (fall < 0)
					fall = 0;
				if (best < 0 || fall < best)
					best = fall;
			}
		}
	}

	if (best < 0.01f)
		return;		// nothing below, or already resting

	CmdTranslate *cmd = new CmdTranslate();
	cmd->UseBrushes(&g_brSelectedBrushes);
	cmd->TextureLock(g_qeglobals.d_bTextureLock);
	cmd->Translate(vec3(0, 0, -best), true);
	g_cmdQueue.Complete(cmd);
}

/*
===============
Selection::DropLift

set "height" on each selected func_plat so that, lowered, its top rests 8 units
above the floor under it (the step a default plat makes)
===============
*/
void Selection::DropLift()
{
	std::vector<Entity*> done;
	bool found = false;

	for (Brush *s = g_brSelectedBrushes.Next(); s != &g_brSelectedBrushes; s = s->Next())
	{
		Entity *e = s->owner;
		if (e->GetKeyValue("classname") != "func_plat" || std::find(done.begin(), done.end(), e) != done.end())
			continue;
		done.push_back(e);

		vec3 mins, maxs;
		ClearBounds(mins, maxs);
		for (Brush *b = e->brushes.ENext(); b != &e->brushes; b = b->ENext())
		{
			mins = glm::min(mins, b->mins);
			maxs = glm::max(maxs, b->maxs);
		}

		// the highest world surface under a 3x3 grid of spots below the plat
		float best = -1;
		for (int i = 0; i < 9; i++)
		{
			vec3 from;
			from.x = mins.x + 0.5f + (maxs.x - mins.x - 1) * ((i % 3) * 0.5f);
			from.y = mins.y + 0.5f + (maxs.y - mins.y - 1) * ((i / 3) * 0.5f);
			from.z = maxs.z - 1;

			for (Brush *b = g_map.brActive.Next(); b != &g_map.brActive; b = b->Next())
			{
				float dist;
				if (b->IsFiltered() || !b->owner->IsWorld())
					continue;
				if (!b->RayTest(from, vec3(0, 0, -1), &dist) || dist <= 0)
					continue;
				if (best < 0 || dist < best)
					best = dist;
			}
		}
		if (best < 0)
			continue;

		const int height = (int)floor(best + 1 - 8 + 0.5f);	// ray started 1 below the top
		if (height <= 0)
			continue;

		CmdSetKeyvalue *cmd = new CmdSetKeyvalue("height", std::to_string(height));
		cmd->AddEntity(e);
		g_cmdQueue.Complete(cmd);
		found = true;
	}

	if (!found)
		WndMain_Status("Drop Lift: select a func_plat with a floor below its top", 0);
}

/*
===============
Selection::Drill

move the selection to the next brush behind (or in front of) it along a ray
===============
*/
void Selection::Drill(const vec3 origin, const vec3 dir, bool deeper, int flags)
{
	std::vector<std::pair<float, Brush*>> hits;
	Brush* lists[2] = { &g_map.brActive, &g_brSelectedBrushes };
	for (Brush* list : lists)
	{
		for (Brush* b = list->Next(); b != list; b = b->Next())
		{
			float dist;
			if (Test_BrushFilter(b, 0) && HitBrush(b, origin, dir, &dist, flags) && dist > 0)
				hits.push_back({ dist, b });
		}
	}
	if (hits.empty())
		return;
	std::stable_sort(hits.begin(), hits.end(),
		[](const std::pair<float, Brush*> &a, const std::pair<float, Brush*> &b) { return a.first < b.first; });

	// start from the nearest selected brush under the mouse, if there is one
	int at = -1;
	for (int i = 0; i < (int)hits.size() && at < 0; i++)
		if (IsBrushSelected(hits[i].second))
			at = i;
	int next = at < 0 ? 0 : at + (deeper ? 1 : -1);
	if (next < 0 || next >= (int)hits.size())
		return;

	DeselectAllFaces();
	DeselectAll();
	SelectBrush(hits[next].second);
}

/*
===============
Selection::DrillGroup

Ctrl+Shift+wheel: step through the members of the group under the mouse, one at
a time, nearest first, wrapping around. everything outside the group is ignored
===============
*/
void Selection::DrillGroup(const vec3 origin, const vec3 dir, bool deeper, int flags)
{
	std::vector<std::pair<float, Brush*>> hits;
	Brush* lists[2] = { &g_map.brActive, &g_brSelectedBrushes };
	for (Brush* list : lists)
	{
		for (Brush* b = list->Next(); b != list; b = b->Next())
		{
			float dist;
			if (Test_BrushFilter(b, 0) && HitBrush(b, origin, dir, &dist, flags) && dist > 0)
				hits.push_back({ dist, b });
		}
	}
	if (hits.empty())
		return;
	std::stable_sort(hits.begin(), hits.end(),
		[](const std::pair<float, Brush*> &a, const std::pair<float, Brush*> &b) { return a.first < b.first; });

	// the group being walked: the one already being walked if the mouse is still over it,
	// else the one of the front object under the mouse
	int group = hits[0].second->group;
	for (auto &h : hits)
		if (h.second->group && IsBrushSelected(h.second))
		{
			group = h.second->group;
			break;
		}
	if (!group)
		return;

	// every member, in order of distance: the ones under the mouse by where the ray meets them,
	// the others by their centre
	std::vector<std::pair<float, Brush*>> members;
	for (Brush* list : lists)
		for (Brush* b = list->Next(); b != list; b = b->Next())
		{
			if (b->group != group || !Test_BrushFilter(b, 0))
				continue;
			float d = glm::length((b->mins + b->maxs) * 0.5f - origin) + 100000.0f;	// after the ones under the mouse
			for (auto &h : hits)
				if (h.second == b) { d = h.first; break; }
			members.push_back({ d, b });
		}
	if (members.empty())
		return;
	std::stable_sort(members.begin(), members.end(),
		[](const std::pair<float, Brush*> &a, const std::pair<float, Brush*> &b) { return a.first < b.first; });

	// a single member selected is where we are; anything else starts at the front
	int count = 0, at = -1;
	for (int i = 0; i < (int)members.size(); i++)
		if (IsBrushSelected(members[i].second))
		{
			count++;
			at = i;
		}
	const int n = (int)members.size();
	int next = (count == 1 && n > 1) ? at + (deeper ? 1 : -1) : 0;
	next = (next % n + n) % n;

	DeselectAllFaces();
	DeselectAll();
	SelectBrush(members[next].second);
}

/*
================
Selection::Ray

If the origin is inside a brush, that brush will be ignored

lunaran: now returns a modified version of flags based on what was hit first,
so paint-select can persistently select or deselect across the movement
================
*/
int Selection::Ray(const vec3 origin, const vec3 dir, int flags)
{
	trace_t	t;
	int out;

	t = TestRay(origin, dir, flags);
	if (!t.brush)
		return 0;

	// the EXPAND flag behaves in reverse, because it's only passed on a doubleclick, *after*
	// the first click has changed the selection status of what's now being doubleclicked

	out = flags;
	if (flags & SF_FACES)
	{
		g_selMode = sel_face;
		if (IsFaceSelected(t.face))
		{
			if (flags & SF_UNSELECTED) return 0;
			out |= SF_SELECTED;
			DeselectFace(t.face);
			if (flags & SF_EXPAND)
				SelectFaces(t.brush);
		}
		else
		{
			if (flags & SF_SELECTED) return 0;
			out |= SF_UNSELECTED;
			SelectFace(t.face);
			if (flags & SF_EXPAND)
				DeselectFaces(t.brush);
			else
				g_vTexture.ChooseTexture(&t.face->texdef);
		}
	}
	else
	{
		g_selMode = sel_brush;
		if (flags & SF_CYCLE || flags & SF_EXCLUSIVE)
		{
			DeselectAll();
			HandleBrush(t.brush, false);
			return 0;
		}
		// move the brush to the other list
		if (t.selected)
		{
			if (flags & SF_UNSELECTED) return 0;
			out |= SF_SELECTED;
			if (t.brush->group)
			{
				// a click takes the whole group out of the selection; a doubleclick
				// then picks just the entity under the mouse out of it
				Groups::DeselectGroup(t.brush->group);
			}
			else
			{
				t.brush->RemoveFromList();
				t.brush->AddToList(g_map.brActive);
				Selection::Changed();
			}
			if (flags & SF_EXPAND)
				HandleBrush(t.brush, true);	
		}
		else
		{
			if (flags & SF_SELECTED) return 0;
			out |= SF_UNSELECTED;
			if (flags & SF_EXPAND)
			{
				Brush *brNext;
				for (Brush *b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = brNext)
				{
					brNext = b->Next();
					if (b->owner != t.brush->owner) continue;
					b->RemoveFromList();
					b->AddToList(g_map.brActive);
					Selection::Changed();
				}
			}
			else if (t.brush->group)
			{
				// a click takes the whole group; Alt+click, Ctrl+wheel and doubleclick pick parts of it
				Groups::SelectGroup(t.brush->group);
				Selection::Changed();
			}
			else
				HandleBrush(t.brush, false);
		}
	}
	return out;
}

/*
================
Selection::TestPoint
================
*/
trace_t Selection::TestPoint(const vec3 origin, int flags)
{
	trace_t t;
	Brush* brush;

	if (!(flags & SF_SELECTED_ONLY))
	{
		for (brush = g_map.brActive.Next(); brush != &g_map.brActive; brush = brush->Next())
		{
			if (!Test_BrushFilter(brush, flags))
				continue;
			if (brush->PointTest(origin))
			{
				t.brush = brush;
				t.selected = false;
			}
		}
	}
	if (t.brush) return t;

	if (!(flags & SF_FACES))
	{
		for (brush = g_brSelectedBrushes.Next(); brush != &g_brSelectedBrushes; brush = brush->Next())
		{
			if (!Test_BrushFilter(brush, flags))
				continue;
			if (brush->PointTest(origin))
			{
				t.brush = brush;
				t.selected = true;
			}
		}
	}
	return t;
}

/*
================
Selection::Point
================
*/
void Selection::Point(const vec3 origin, int flags)
{
	if (flags & SF_FACES)
		return;

	trace_t t;
	t = TestPoint(origin, flags);
	if (!t.brush)
		return;

	g_selMode = sel_brush;
	// move the brush to the other list
	if (t.selected)
	{
		t.brush->RemoveFromList();
		t.brush->AddToList(g_map.brActive);
		Selection::Changed();
	}
	else
	{
		HandleBrush(t.brush, true);
	}
}






// ================================================================





/*
===============
Selection::SelectAll
===============
*/
void Selection::SelectAll()
{
	/*
	// sikk---> Select All
	Brush	*b, *next;

	for (b = g_map.brActive.next; b != &g_map.brActive; b = next)
	{
		next = b->next;
		SelectBrush(b);
	}
	// <---sikk
	*/

	DeselectAllFaces();

	g_map.brActive.MergeListIntoList(g_brSelectedBrushes);
	Layers::DeselectFrozen();

	Selection::Changed();
}

/*
===============
Selection::DeselectFiltered
===============
*/
void Selection::DeselectFiltered()
{
	Brush *b, *next;

	for (b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = next)
	{
		next = b->Next();

		if (b->IsFiltered())
		{
			b->RemoveFromList();
			b->AddToList(g_map.brActive);
			Selection::Changed();
		}
	}
}

/*
===============
Selection::DeselectAll
===============
*/
void Selection::DeselectAll()
{
	DeselectAllFaces();

	g_selMode = sel_brush;

	if (!HasBrushes())
		return;

	QE_UpdateWorkzone(g_brSelectedBrushes.Next());

	g_brSelectedBrushes.MergeListIntoList(g_map.brActive);
	Selection::Changed();
}

/*
===============
Selection::CalcBounds
===============
*/
bool Selection::CalcBounds()
{
	ClearBounds(g_vMins, g_vMaxs);

	if (IsEmpty())
		return false;

	if (HasBrushes())
	{
		for (Brush *b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = b->Next())
		{
			g_vMins = glm::min(g_vMins, b->mins);
			g_vMaxs = glm::max(g_vMaxs, b->maxs);
		}
	}
	else if (NumFaces())
	{
		for (auto fIt = faces.begin(); fIt != faces.end(); ++fIt)
		{
			(*fIt)->AddBounds(g_vMins, g_vMaxs);
		}
	}
	return true;
}

/*
===============
Selection::GetBounds
===============
*/
bool Selection::GetBounds(vec3& mins, vec3& maxs)
{
	if (IsEmpty())
		return false;

	// always from the brushes as they are now: the cached bounds go stale when a fresh clone is
	// moved, so R turned it about where it was
	CalcBounds();
	mins = g_vMins;
	maxs = g_vMaxs;
	return true;
}

/*
===============
Selection::GetTrueMid
===============
*/
vec3 Selection::GetTrueMid()
{
	vec3	mins, maxs;

	GetBounds(mins, maxs);

	return (mins + maxs) * 0.5f;
}

/*
===============
Selection::GetMid
===============
*/
vec3 Selection::GetMid()
{
	vec3	mid;
	vec3	mins, maxs;

	if (!g_qeglobals.bGridSnap)
	{
		return GetTrueMid();
	}

	GetBounds(mins, maxs);

	// lunaran: don't snap the midpoint to the grid, snap the bounds first so selections don't wander when rotated
	// ... this didn't help
	mins = glm::floor(mins / (float)g_qeglobals.d_nGridSize) * (float)g_qeglobals.d_nGridSize;
	maxs = glm::ceil(maxs / (float)g_qeglobals.d_nGridSize) * (float)g_qeglobals.d_nGridSize;
	mid = glm::round(((mins + maxs) * 0.5f) / (float)g_qeglobals.d_nGridSize) * (float)g_qeglobals.d_nGridSize;

	return mid;
}



// sikk---> Select Matching Key/Value
/*
===============
Selection::MatchingKeyValue
===============
*/
void Selection::MatchingKeyValue(const char *szKey, const char *szValue)
{
	Brush   *b, *bnext;
	EPair	*ep;
	bool	bFound;
	int		selected;

	DeselectAll();
	selected = 0;

	if (strlen(szKey) && strlen(szValue))	// if both "key" & "value" are declared
	{
		for (b = g_map.brActive.Next(); b != &g_map.brActive; b = bnext)
		{
			bnext = b->Next();
			if (b->IsFiltered()) continue;
			if (b->owner->GetKeyValue(szKey) == szValue)
			{
				SelectBrushSorted(b);
				selected++;
			}
		}
	}
	else if (strlen(szKey))	// if only "key" is declared
	{
		for (b = g_map.brActive.Next(); b != &g_map.brActive; b = bnext)
		{
			bnext = b->Next();
			if (b->IsFiltered()) continue;

			if (!b->owner->GetKeyValue(szKey).empty())
			{
				SelectBrushSorted(b);
				selected++;
			}
		}
	}
	else if (strlen(szValue))	// if only "value" is declared
	{
		for (b = g_map.brActive.Next(); b != &g_map.brActive; b = bnext)
		{
			bnext = b->Next();
			if (b->IsFiltered()) continue;
			bFound = false;

			for (ep = b->owner->epairs; ep && !bFound; ep = ep->next)
			{
				if (ep->GetValue() == szValue)
				{
					SelectBrushSorted(b);
					selected++;
					bFound = true;	// this is so an entity with two different keys 
				}					// with identical values are not selected twice
			}
		}
	}
	Selection::Changed();
	if (selected)
		Log::Print(_S("Selected %i entities\n") << selected);
	else
		Log::Print("No matching unhidden entities found\n");
}
// <---sikk

/*
===============
Selection::MatchingTextures
===============
*/
void Selection::MatchingTextures(Texture *txfind)
{
	Brush	*b, *next;
	Face	*f;
	TexDef	*texdef;
	int selected = 0;

	if (txfind == nullptr)
	{
		if (!faces.empty())
			texdef = &(*faces.begin())->texdef;
		else
			texdef = &g_qeglobals.d_workTexDef;
		txfind = texdef->Tex();
	}

	DeselectAll();

	for (b = g_map.brActive.Next(); b != &g_map.brActive; b = next)
	{
		next = b->Next();
		if (b->IsFiltered()) continue;
		for (f = b->faces; f; f = f->fnext)
		{
			if (f->texdef.Tex() == txfind)
			{
				SelectFace(f);
				selected++;
			}
		}
	}
	if (selected)
		Log::Print(_S("Selected %i faces with %s\n") << selected << txfind->name);
	else
		Log::Print(_S("No visible faces with %s found\n") << txfind->name);
}

/*
================
Selection::Invert
================
*/
void Selection::Invert()
{
	Brush temp;

	g_brSelectedBrushes.MergeListIntoList(temp);
	g_map.brActive.MergeListIntoList(g_brSelectedBrushes);
	temp.MergeListIntoList(g_map.brActive);
	Layers::DeselectFrozen();

	Selection::Changed();
}



// sikk---> Select All Type
/*
===============
Selection::AllType
===============
*/
void Selection::AllType()
{
	Brush	*b, *next, *selected;

	selected = g_brSelectedBrushes.Next();
	// if nothing is selected, do nothing and return
	if (selected == &g_brSelectedBrushes)
		return;

	for (b = g_map.brActive.Next(); b != &g_map.brActive; b = next)
	{
		next = b->Next();

		if (b->owner->eclass->name == selected->owner->eclass->name)
		{
			SelectBrushSorted(b);
		}
	}
}
// <---sikk

/*
===============
Selection::Connected

Radiant-style "select connected": grows the selection along every
target/targetname link (target, killtarget, target2-4), both ways,
until the whole chain of the selected entities is selected
===============
*/
void Selection::Connected()
{
	static const char* outKeys[] = { "target", "killtarget", "target2", "target3", "target4" };
	std::set<Entity*> found;
	std::vector<Entity*> queue;

	for (Brush* b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = b->Next())
		if (!b->owner->IsWorld() && found.insert(b->owner).second)
			queue.push_back(b->owner);

	if (queue.empty())
	{
		Log::Warning("Select an entity first.");
		return;
	}

	while (!queue.empty())
	{
		Entity* e = queue.back();
		queue.pop_back();

		std::vector<std::string> outs;
		for (const char* k : outKeys)
		{
			std::string v = e->GetKeyValue(k);
			if (!v.empty())
				outs.push_back(v);
		}
		std::string myName = e->GetKeyValue("targetname");
		if (outs.empty() && myName.empty())
			continue;

		for (Entity* o = g_map.entities.Next(); o != &g_map.entities; o = o->Next())
		{
			if (found.count(o))
				continue;

			bool link = false;
			std::string oName = o->GetKeyValue("targetname");
			if (!oName.empty())
				link = std::find(outs.begin(), outs.end(), oName) != outs.end();	// e fires o
			for (int k = 0; !link && !myName.empty() && k < 5; k++)
				link = (o->GetKeyValue(outKeys[k]) == myName);					// o fires e

			if (link)
			{
				found.insert(o);
				queue.push_back(o);
			}
		}
	}

	int added = 0;
	for (Entity* e : found)
	{
		for (Brush* b = e->brushes.ENext(); b != &e->brushes; b = b->ENext())
		{
			if (b->IsFiltered() || IsBrushSelected(b))
				continue;
			SelectBrushSorted(b);
			added++;
		}
	}
	Log::Print(_S("Select Connected: %i entities in the chain\n") << (int)found.size());
	if (added)
		Selection::Changed();
}

/*
===============
face neighbours, for Select Connected Faces and grow/shrink

two faces touch when an edge of one lies along an edge of the other for
some length (so T-junctions between brushes count too)
===============
*/
static bool Face_SharesEdge(Face* a, Face* b)
{
	Winding &wa = a->GetWinding(), &wb = b->GetWinding();
	const int na = wa.Count(), nb = wb.Count();
	for (int i = 0; i < na; i++)
	{
		vec3 p0 = wa[i]->point, p1 = wa[(i + 1) % na]->point;
		vec3 d = p1 - p0;
		float len = glm::length(d);
		if (len < 0.01f)
			continue;
		vec3 dn = d / len;
		for (int j = 0; j < nb; j++)
		{
			vec3 q0 = wb[j]->point, q1 = wb[(j + 1) % nb]->point;
			vec3 r0 = q0 - p0, r1 = q1 - p0;
			float t0 = glm::dot(r0, dn), t1 = glm::dot(r1, dn);
			if (glm::length(r0 - dn * t0) > 0.05f || glm::length(r1 - dn * t1) > 0.05f)
				continue;	// not on the same line
			if (t0 > t1)
				std::swap(t0, t1);
			if (std::min(len, t1) - std::max(0.0f, t0) > 0.1f)
				return true;
		}
	}
	return false;
}

static bool Face_Coplanar(Face* a, Face* b)
{
	return DotProduct(a->plane.normal, b->plane.normal) > 0.9999 && fabs(a->plane.dist - b->plane.dist) < 0.05;
}

static void Face_Neighbours(Face* f, std::vector<Face*>& out)
{
	vec3 mins, maxs;
	ClearBounds(mins, maxs);
	f->AddBounds(mins, maxs);
	mins -= vec3(1);
	maxs += vec3(1);
	Brush* lists[2] = { &g_map.brActive, &g_brSelectedBrushes };
	for (Brush* list : lists)
	{
		for (Brush* b = list->Next(); b != list; b = b->Next())
		{
			if (b->IsFiltered() || b->owner->IsPoint())
				continue;
			if (b->maxs[0] < mins[0] || b->mins[0] > maxs[0] ||
				b->maxs[1] < mins[1] || b->mins[1] > maxs[1] ||
				b->maxs[2] < mins[2] || b->mins[2] > maxs[2])
				continue;
			for (Face* g = b->faces; g; g = g->fnext)
				if (g != f && g->HasWinding() && Face_SharesEdge(f, g))
					out.push_back(g);
		}
	}
}

/*
===============
Selection::ConnectedFaces

grows from each seed across touching faces on the same plane: with sameTexture
only over faces wearing the seed's texture (a floor made of many brushes),
otherwise over any texture (the whole flat surface)
===============
*/
void Selection::ConnectedFaces(bool sameTexture, Face* seed)
{
	std::vector<Face*> seeds;
	if (seed)
	{
		DeselectAll();
		seeds.push_back(seed);
	}
	else
		seeds = faces;
	if (seeds.empty())
	{
		Log::Warning("Select a face first.");
		return;
	}

	std::set<Face*> found(faces.begin(), faces.end());
	std::vector<Face*> added;
	for (Face* s : seeds)
	{
		found.insert(s);
		if (seed)
			added.push_back(s);
		std::vector<Face*> queue(1, s), adj;
		while (!queue.empty())
		{
			Face* f = queue.back();
			queue.pop_back();
			adj.clear();
			Face_Neighbours(f, adj);
			for (Face* n : adj)
			{
				if (found.count(n) || !Face_Coplanar(n, s))
					continue;
				if (sameTexture && n->texdef.Tex() != s->texdef.Tex())
					continue;
				found.insert(n);
				added.push_back(n);
				queue.push_back(n);
			}
		}
	}
	for (Face* f : added)
		if (!IsFaceSelected(f))
			SelectFace(f);
	Log::Print(_S("Selected %i connected faces\n") << (int)faces.size());
}

// the last grows, so - can take them back in order; dropped when the selection changes otherwise
static std::vector<std::vector<Face*>> s_growSteps;
static std::vector<Face*> s_afterGrow;

static std::vector<Face*> SortedFaces()
{
	std::vector<Face*> v = Selection::faces;
	std::sort(v.begin(), v.end());
	return v;
}

void Selection::GrowFaces(bool anyTexture)
{
	if (faces.empty())
		return;
	if (SortedFaces() != s_afterGrow)
		s_growSteps.clear();

	std::set<Texture*> texs;
	for (Face* f : faces)
		texs.insert(f->texdef.Tex());
	std::set<Face*> sel(faces.begin(), faces.end());
	std::vector<Face*> step, adj;
	for (Face* f : std::vector<Face*>(faces))
	{
		adj.clear();
		Face_Neighbours(f, adj);
		for (Face* n : adj)
		{
			if (sel.count(n) || (!anyTexture && !texs.count(n->texdef.Tex())))
				continue;
			sel.insert(n);
			step.push_back(n);
		}
	}
	if (step.empty())
		return;
	for (Face* n : step)
		SelectFace(n);
	s_growSteps.push_back(step);
	s_afterGrow = SortedFaces();
}

void Selection::ShrinkFaces(bool anyTexture)
{
	if (faces.empty())
		return;
	if (!s_growSteps.empty() && SortedFaces() == s_afterGrow)
	{	// take back the last grow
		for (Face* f : s_growSteps.back())
			DeselectFace(f);
		s_growSteps.pop_back();
		s_afterGrow = SortedFaces();
		return;
	}
	s_growSteps.clear();

	// otherwise peel the edge: faces touching an unselected face on their own plane
	std::set<Face*> sel(faces.begin(), faces.end());
	std::vector<Face*> edge, adj;
	for (Face* f : faces)
	{
		adj.clear();
		Face_Neighbours(f, adj);
		for (Face* n : adj)
		{
			if (sel.count(n) || !Face_Coplanar(n, f))
				continue;
			if (!anyTexture && n->texdef.Tex() != f->texdef.Tex())
				continue;
			edge.push_back(f);
			break;
		}
	}
	if (edge.size() == faces.size())
		return;	// would empty the selection
	for (Face* f : edge)
		DeselectFace(f);
}

/*
===============
Selection::TouchingSameTexture

Ctrl+Shift+Alt+click: the clicked face and every face wearing the same texture
that touches it, edge to edge, across any plane and any brush
===============
*/
void Selection::TouchingSameTexture(Face* seed, bool add)
{
	if (!seed || !seed->HasWinding())
		return;
	Texture* tex = seed->texdef.Tex();
	std::set<Face*> found;
	found.insert(seed);
	std::vector<Face*> queue(1, seed), adj, order(1, seed);
	while (!queue.empty())
	{
		Face* f = queue.back();
		queue.pop_back();
		adj.clear();
		Face_Neighbours(f, adj);
		for (Face* n : adj)
		{
			if (found.count(n) || n->texdef.Tex() != tex)
				continue;
			found.insert(n);
			order.push_back(n);
			queue.push_back(n);
		}
	}
	if (!add)
		DeselectAll();
	g_selMode = sel_face;
	for (Face* f : order)
		if (!IsFaceSelected(f))
			SelectFace(f);
	Log::Print(_S("Touching faces with the same texture: %i\n") << (int)order.size());
}

/*
===============
Selection::SelectSimilar

adds every face in the map that is like one of the selected faces:
mode 0 same texture, 1 same facing, 2 same size, 3 texture + facing
===============
*/
static float Face_Area(Face* f)
{
	Winding& w = f->GetWinding();
	const int n = w.Count();
	vec3 sum(0);
	for (int i = 1; i + 1 < n; i++)
		sum += glm::cross(w[i]->point - w[0]->point, w[i + 1]->point - w[0]->point);
	return glm::length(sum) * 0.5f;
}

void Selection::SelectSimilar(int mode)
{
	if (faces.empty())
	{
		Log::Warning("Select a face first.");
		return;
	}
	struct Key { Texture* tex; vec3 n; float area; };
	std::vector<Key> keys;
	for (Face* f : faces)
		if (f->HasWinding())
			keys.push_back({ f->texdef.Tex(), vec3(f->plane.normal), Face_Area(f) });

	std::vector<Face*> added;
	Brush* lists[2] = { &g_map.brActive, &g_brSelectedBrushes };
	for (Brush* list : lists)
	{
		for (Brush* b = list->Next(); b != list; b = b->Next())
		{
			if (b->IsFiltered() || b->owner->IsPoint())
				continue;
			for (Face* f = b->faces; f; f = f->fnext)
			{
				if (!f->HasWinding() || IsFaceSelected(f))
					continue;
				const float area = Face_Area(f);
				const vec3 nrm(f->plane.normal);
				for (const Key& k : keys)
				{
					bool tex = f->texdef.Tex() == k.tex;
					bool facing = glm::dot(nrm, k.n) > 0.999f;
					bool size = fabs(area - k.area) <= 0.02f * std::max(area, k.area);
					bool ok = mode == 0 ? tex : mode == 1 ? facing : mode == 2 ? size : (tex && facing);
					if (ok)
					{
						added.push_back(f);
						break;
					}
				}
			}
		}
	}
	for (Face* f : added)
		SelectFace(f);
	Log::Print(_S("Select Similar: %i faces added (%i selected)\n") << (int)added.size() << (int)faces.size());
}

/*
===============
Selection::CompleteTall
===============
*/
void Selection::CompleteTall()
{
	Brush	   *b, *next;
	//	int			i;
	vec3		mins, maxs;
	int			nDim1, nDim2;

	if (!QE_SingleBrush())
		return;

	g_selMode = sel_brush;

	mins = g_brSelectedBrushes.Next()->mins;
	maxs = g_brSelectedBrushes.Next()->maxs;
	Modify::Delete();

	// lunaran - grid view reunification
	{
		int nViewType;
		nViewType = QE_BestViewAxis();
		nDim1 = (nViewType == GRID_YZ) ? 1 : 0;
		nDim2 = (nViewType == GRID_XY) ? 1 : 2;
	}

	for (b = g_map.brActive.Next(); b != &g_map.brActive; b = next)
	{
		next = b->Next();

		if (b->IsFiltered())
			continue;

		if ((b->maxs[nDim1] > maxs[nDim1] || b->mins[nDim1] < mins[nDim1]) ||
			(b->maxs[nDim2] > maxs[nDim2] || b->mins[nDim2] < mins[nDim2]))
			continue;

		SelectBrushSorted(b);
	}
}

/*
===============
Selection::PartialTall
===============
*/
void Selection::PartialTall()
{
	Brush	   *b, *next;
	//	int			i;
	vec3		mins, maxs;
	int			nDim1, nDim2;

	if (!QE_SingleBrush())
		return;

	g_selMode = sel_brush;

	mins = g_brSelectedBrushes.Next()->mins;
	maxs = g_brSelectedBrushes.Next()->maxs;
	Modify::Delete();

	// lunaran - grid view reunification
	{
		int nViewType;
		nViewType = QE_BestViewAxis();
		nDim1 = (nViewType == GRID_YZ) ? 1 : 0;
		nDim2 = (nViewType == GRID_XY) ? 1 : 2;
	}

	for (b = g_map.brActive.Next(); b != &g_map.brActive; b = next)
	{
		next = b->Next();

		if (b->IsFiltered())
			continue;

		if ((b->mins[nDim1] > maxs[nDim1] || b->maxs[nDim1] < mins[nDim1]) ||
			(b->mins[nDim2] > maxs[nDim2] || b->maxs[nDim2] < mins[nDim2]))
			continue;

		SelectBrushSorted(b);
	}
}

/*
===============
Selection::Touching
===============
*/
void Selection::Touching()
{
	Brush	   *b, *next;
	int			i;
	vec3		mins, maxs;

	if (!QE_SingleBrush())
		return;

	g_selMode = sel_brush;

	mins = g_brSelectedBrushes.Next()->mins;
	maxs = g_brSelectedBrushes.Next()->maxs;

	for (b = g_map.brActive.Next(); b != &g_map.brActive; b = next)
	{
		next = b->Next();
		if (b->IsFiltered())
			continue;

		for (i = 0; i < 3; i++)
			if (b->mins[i] > maxs[i] + 1 || b->maxs[i] < mins[i] - 1)
				break;
		if (i == 3)
		{
			SelectBrushSorted(b);
		}
	}
}

/*
===============
Selection::Inside
===============
*/
void Selection::Inside()
{
	Brush	   *b, *next;
	int			i;
	vec3		mins, maxs;

	if (!QE_SingleBrush())
		return;

	g_selMode = sel_brush;

	mins = g_brSelectedBrushes.Next()->mins;
	maxs = g_brSelectedBrushes.Next()->maxs;
	Modify::Delete();

	for (b = g_map.brActive.Next(); b != &g_map.brActive; b = next)
	{
		next = b->Next();
		if (b->IsFiltered())
			continue;

		for (i = 0; i < 3; i++)
			if (b->maxs[i] > maxs[i] || b->mins[i] < mins[i])
				break;
		if (i == 3)
		{
			SelectBrushSorted(b);
		}
	}
}

// ================================================================


