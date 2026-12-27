//==============================
//	modify.cpp
//==============================

#include "pre.h"
#include "qe3.h"
#include "map.h"
#include "select.h"
#include "modify.h"
#include "WndGrid.h"
#include "GridView.h"
#include "CameraView.h"
#include "ZView.h"
#include "WndCamera.h"
#include "Log.h"
#include "SkipFill.h"
#include "Notes.h"
#include "points.h"
#include "Theme.h"

#include "CmdDelete.h"
#include "CmdReparentBrush.h"
#include "CmdClone.h"
#include "CmdSetKeyvalue.h"
#include "CmdCylinder.h"
#include "CmdCZGCylinder.h"
#include "CmdCone.h"
#include "CmdSphere.h"
#include "CmdCompound.h"
#include "CmdPaste.h"
#include "CmdBrushMod.h"
#include "strlib.h"
#include "CmdTranslate.h"
#include "Repeat.h"
#include "CmdPlaneBrush.h"
#include "CmdTextureApply.h"
#include "CmdCreateBrushEntity.h"
#include <random>
#include <map>
#include <ctime>
#include <sstream>
#include <algorithm>


/*
===============
Modify::Delete
===============
*/
void Modify::Delete()
{
	if (!Selection::HasBrushes())
		return;

	Selection::DeselectAllFaces();
	
	Selection::g_selMode = sel_brush;

	CmdDelete *cmd = new CmdDelete(&g_brSelectedBrushes);
	g_cmdQueue.Complete(cmd);
}

/*
================
Modify::Clone

Creates an exact duplicate of the selection in place, then moves
the selected brushes off of their old positions
================
*/
// which way Space clones: a unit step along one axis, toward the mouse
// (2D: the view axis the cursor is farther along; 3D: nearest horizontal axis)
static bool Clone_MouseDir(vec3 &dir)
{
	vec3 mins, maxs;
	if (!Selection::GetBounds(mins, maxs))
		return false;
	vec3 mid = (mins + maxs) * 0.5f;

	POINT pt;
	if (!GetCursorPos(&pt))
		return false;
	HWND hw = WindowFromPoint(pt);
	if (!hw)
		return false;

	for (int i = 0; i < 4; i++)
	{
		if (!g_hwndGrid[i] || (hw != g_hwndGrid[i] && !IsChild(g_hwndGrid[i], hw)))
			continue;
		POINT c = pt;
		ScreenToClient(g_hwndGrid[i], &c);
		RECT cr;
		GetClientRect(g_hwndGrid[i], &cr);
		vec3 w(0.0f);
		g_vGrid[i].ScreenToWorld(c.x, (int)cr.bottom - c.y, w);	// the view wants y from the bottom
		int u = g_vGrid[i].DimU(), v = g_vGrid[i].DimV();
		float du = w[u] - mid[u], dv = w[v] - mid[v];
		dir = vec3(0.0f);
		if (fabsf(du) >= fabsf(dv))
			dir[u] = du >= 0 ? 1.0f : -1.0f;
		else
			dir[v] = dv >= 0 ? 1.0f : -1.0f;
		{ char b[200]; sprintf(b, "clone: view %d cursor %.0f %.0f %.0f  center %.0f %.0f %.0f  dir %.0f %.0f %.0f\n", i,
			w[0], w[1], w[2], mid[0], mid[1], mid[2], dir[0], dir[1], dir[2]); Log::Print(b); }
		return true;
	}

	if (g_hwndCamera && (hw == g_hwndCamera || IsChild(g_hwndCamera, hw)))
	{
		POINT c = pt;
		ScreenToClient(g_hwndCamera, &c);
		vec3 ray, R, U, F;
		RECT cr;
		GetClientRect(g_hwndCamera, &cr);
		g_vCamera.PointToRay(c.x, (int)cr.bottom - c.y, ray);	// y from the bottom, like the grid
		if (!g_vCamera.GetBasis(R, U, F))
			return false;
		vec3 org = g_vCamera.GetOrigin();
		// screen position (tangent units) of a world point; false when behind the camera
		auto proj = [&](const vec3 &pt, float &sx, float &sy) {
			vec3 p = pt - org;
			float f = glm::dot(p, F);
			if (f < 1.0f) return false;
			sx = glm::dot(p, R) / f;
			sy = glm::dot(p, U) / f;
			return true;
		};
		float cf = glm::dot(ray, F);
		if (cf <= 0.0001f)
			return false;
		float cx = glm::dot(ray, R) / cf, cy = glm::dot(ray, U) / cf;
		float mx, my;
		if (!proj(mid, mx, my))
			return false;
		static const float ax[4][2] = { {1,0}, {-1,0}, {0,1}, {0,-1} };
		float best = -1e30f;
		int bi = 0;
		for (int k = 0; k < 4; k++)
		{
			float px, py;
			vec3 q = mid + vec3(ax[k][0], ax[k][1], 0.0f) * 64.0f;
			if (!proj(q, px, py))
				continue;
			float sc = (px - mx) * (cx - mx) + (py - my) * (cy - my);
			if (sc > best) { best = sc; bi = k; }
		}
		dir = vec3(ax[bi][0], ax[bi][1], 0.0f);
		{ char b[200]; sprintf(b, "clone: 3D cursor %.2f %.2f sel %.2f %.2f  dir %.0f %.0f\n", cx, cy, mx, my, dir[0], dir[1]); Log::Print(b); }
		return true;
	}
	return false;
}

/*
================
Modify::PasteAtPointer

Radiant-style paste at the pointer: over the 3D view the paste rests on the
surface under the cursor (like the right-click Paste Here); over a 2D view it
is centred on the mouse in that view's plane, keeping its depth; anywhere else
it is a plain paste. Moves are grid steps, so pasted brushes stay on the grid.
================
*/
void WndCamera_PasteHere(const vec3 hit, const vec3 normal);

void Modify::PasteAtPointer()
{
	POINT pt;
	HWND hw = GetCursorPos(&pt) ? WindowFromPoint(pt) : NULL;

	if (hw && g_hwndCamera && (hw == g_hwndCamera || IsChild(g_hwndCamera, hw)))
	{
		POINT c = pt;
		ScreenToClient(g_hwndCamera, &c);
		RECT cr;
		GetClientRect(g_hwndCamera, &cr);
		vec3 ray;
		g_vCamera.PointToRay(c.x, (int)cr.bottom - c.y, ray);	// y from the bottom, like Clone
		trace_t t = Selection::TestRay(g_vCamera.GetOrigin(), ray, SF_NOFIXEDSIZE | SF_CAMERA);
		if (t.brush && t.face)
			WndCamera_PasteHere(g_vCamera.GetOrigin() + ray * t.dist, vec3(t.face->plane.normal));
		else	// nothing under the cursor: a little way out along the ray, resting on nothing
			WndCamera_PasteHere(g_vCamera.GetOrigin() + ray * 256.0f, -ray);
		return;
	}

	for (int i = 0; hw && i < 4; i++)
	{
		if (!g_hwndGrid[i] || (hw != g_hwndGrid[i] && !IsChild(g_hwndGrid[i], hw)))
			continue;
		POINT c = pt;
		ScreenToClient(g_hwndGrid[i], &c);
		RECT cr;
		GetClientRect(g_hwndGrid[i], &cr);
		vec3 w(0.0f);
		g_vGrid[i].ScreenToWorld(c.x, (int)cr.bottom - c.y, w);
		int u = g_vGrid[i].DimU(), v = g_vGrid[i].DimV();

		CmdPaste *cmdP = new CmdPaste();
		if (!g_cmdQueue.Complete(cmdP) || !Selection::HasBrushes())
			return;
		Selection::CalcBounds();	// the cached bounds lag a frame behind
		vec3 mins, maxs;
		if (!Selection::GetBounds(mins, maxs))
			return;
		vec3 center = (mins + maxs) * 0.5f;
		vec3 delta(0.0f);
		delta[u] = w[u] - center[u];
		delta[v] = w[v] - center[v];
		delta = pointOnGrid(delta);
		delta[g_vGrid[i].GetAxis()] = 0;
		if (delta == vec3(0))
			return;
		CmdTranslate *cmd = new CmdTranslate();
		cmd->UseBrushes(&g_brSelectedBrushes);
		cmd->TextureLock(g_qeglobals.d_bTextureLock);
		cmd->Translate(delta, true);
		g_cmdQueue.Complete(cmd);
		WndMain_UpdateWindows(W_SCENE);
		return;
	}

	g_map.Paste();
}

void Modify::Clone()
{
	if (Selection::g_selMode != sel_brush) return;
	if (!Selection::HasBrushes()) return;

	float dist = (float)max(0, g_cfgEditor.CloneDist);	// 0 = clone in place
	vec3 delta(dist);

	vec3 dir;
	if (g_cfgEditor.CloneToMouse && Clone_MouseDir(dir))
	{
		delta = dir * dist;
	}
	else
	{
		// move cloned brushes based on active XY view
		delta[g_vGrid[0].GetAxis()] = 0;
	}

	CmdClone *cmd = new CmdClone(&g_brSelectedBrushes, delta);
	Selection::DeselectAll();
	g_cmdQueue.Complete(cmd);
	Repeat::Note(cmd);
}



/*
================
Modify::SnapToGrid

Radiant-style snap: each face plane is rebuilt through three of its own vertices
rounded to the current grid, so off-grid vertices left by rotations, imports or
vertex edits land back on the grid. A brush that would collapse is left alone.
================
*/
class CmdSnapToGrid : public Command
{
public:
	CmdSnapToGrid(float gridIn, int* snappedOut, int* failedOut) : Command("Snap to Grid"),
		grid(gridIn > 0 ? gridIn : 1), pSnapped(snappedOut), pFailed(failedOut) {}
	void UseBrush(Brush* b) { brushes.push_back(b); state = LIVE; }
private:
	int *pSnapped, *pFailed;	// reported back to the caller during Do only (the queue may delete a no-op command)
	int snapped = 0, failed = 0;
	CmdBrushMod cmdBM;
	std::vector<Brush*> brushes;
	float grid;

	bool SnapFace(Face* f)	// returns true if the plane changed
	{
		Winding& w = f->GetWinding();
		int n = w.Count();
		if (n < 3)
			return false;

		std::vector<vec3> sp(n);
		for (int i = 0; i < n; i++)
			sp[i] = glm::round(w[i]->point / grid) * grid;

		// the snapped triangle that best keeps the face's facing
		dvec3 on = f->plane.normal;
		double best = 0;
		int bi = -1, bj = 0, bk = 0;
		for (int i = 0; i < n; i++)
			for (int j = i + 1; j < n; j++)
				for (int k = j + 1; k < n; k++)
				{
					dvec3 c = CrossProduct(dvec3(sp[j] - sp[i]), dvec3(sp[k] - sp[i]));
					double d = fabs(DotProduct(c, on));
					if (d > best) { best = d; bi = i; bj = j; bk = k; }
				}
		if (bi < 0 || best < 0.5 * min(1.0f, grid * grid))
			return false;

		Plane p = f->plane;
		if (!p.FromPoints(sp[bi], sp[bj], sp[bk]))
			return false;
		if (DotProduct(p.normal, on) < 0 && !p.FromPoints(sp[bi], sp[bk], sp[bj]))
			return false;
		if (DotProduct(p.normal, on) < 0.5)	// would flip or swing the face too far
			return false;

		bool same = fabs(p.dist - f->plane.dist) < 0.001 &&
			fabs(DotProduct(p.normal, on) - 1.0) < 1e-9;
		f->plane = p;
		return !same;
	}

	void Do_Impl()
	{
		for (Brush* b : brushes)
		{
			cmdBM.ModifyBrush(b);
			bool changed = false;
			for (Face* f = b->faces; f; f = f->fnext)
				changed |= SnapFace(f);

			if (!changed)
			{
				cmdBM.RevertBrush(b);	// already on the grid
				continue;
			}
			bool ok = b->Build();
			if (ok)
			{
				b->RemoveEmptyFaces();
				ok = b->NumFaces() >= 4;
			}
			if (!ok)
			{
				cmdBM.RevertBrush(b);
				failed++;
				continue;
			}
			snapped++;
		}
		cmdBM.Do();
		if (pSnapped) *pSnapped = snapped;
		if (pFailed) *pFailed = failed;
		pSnapped = pFailed = nullptr;
		if (cmdBM.state == NOOP)
			state = NOOP;	// nothing moved: don't leave an empty undo step
	}
	void Undo_Impl() { cmdBM.Undo(); }
	void Redo_Impl() { cmdBM.Redo(); }
};

void Modify::SnapToGrid()
{
	std::vector<Brush*> list;
	for (Brush* b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = b->Next())
		if (!b->owner->IsPoint())
			list.push_back(b);
	if (list.empty())	// face selection: snap the faces' brushes
		for (Face* f : Selection::faces)
			if (f->owner && !f->owner->owner->IsPoint() &&
				std::find(list.begin(), list.end(), f->owner) == list.end())
				list.push_back(f->owner);
	if (list.empty())
	{
		Log::Warning("Select some brushes to snap.");
		return;
	}

	int snapped = 0, failed = 0;
	CmdSnapToGrid* cmd = new CmdSnapToGrid(g_qeglobals.d_nGridSize, &snapped, &failed);
	for (Brush* b : list)
		cmd->UseBrush(b);
	g_cmdQueue.Complete(cmd);

	if (snapped)
		Log::Print(_S("Snapped %i brushes to grid %s\n") << snapped << strlib::FloatToStringNice(g_qeglobals.d_nGridSize, 3));
	else
		Log::Print("Selection is already on the grid\n");
	if (failed)
		Log::Warning(_S("%i brushes would collapse on this grid and were left alone") << failed);
	Selection::Changed();
	WndMain_UpdateWindows(W_SCENE);
}

/*
================================================================================

GROUP SELECTIONS

================================================================================
*/


/*
=================
Modify::Ungroup

Turn the currently selected entity back into normal brushes
=================
*/
void Modify::Ungroup()
{
	CmdReparentBrush *cmd;
	try
	{
		cmd = new CmdReparentBrush();
		cmd->Destination(g_map.world);
		for (Brush *br = g_brSelectedBrushes.Next(); br != &g_brSelectedBrushes; br = br->Next())
		{
			cmd->AddBrush(br);
		}
	}
	catch (qe3_exception)
	{
		//ReportError(ex);
		return;
	}
	g_cmdQueue.Complete(cmd);
	WndMain_UpdateWindows(W_SCENE);
}

// sikk---> Insert Brush into Entity
/*
===============
Modify::InsertBrush
===============
*/
void Modify::InsertBrush()
{
	Brush *br;
	Entity *dest;

	dest = nullptr;
	for (br = g_brSelectedBrushes.Next(); br != &g_brSelectedBrushes; br = br->Next())
	{
		if (br->owner->IsWorld() || br->owner->IsPoint())
			continue;
		dest = br->owner;
		break;
	}

	if (!dest)
	{
		Log::Warning("No brush entity selected to add brushes to.");
		return;
	}
	
	CmdReparentBrush *cmd;
	try
	{
		cmd = new CmdReparentBrush();
		cmd->Destination(dest);
		for (br = g_brSelectedBrushes.Next(); br != &g_brSelectedBrushes; br = br->Next())
		{
			cmd->AddBrush(br);
		}
	}
	catch (qe3_exception)
	{
		//ReportError(ex);
		return;
	}

	g_cmdQueue.Complete(cmd);
	WndMain_UpdateWindows(W_SCENE);
}
// <---sikk


//=========================================================================

/*
===============
Modify::HideSelected
===============
*/
void Modify::HideSelected()
{
	Brush *b;

	for (b = g_brSelectedBrushes.Next(); b && b != &g_brSelectedBrushes; b = b->Next())
	{
		b->showFlags |= BFL_HIDDEN;
	}

	WndMain_UpdateWindows(W_SCENE | W_TARGETGRAPH);
	Selection::Changed();
}

/*
===============
Modify::HideUnselected
===============
*/
void Modify::HideUnselected()
{
	if (Selection::IsEmpty())
		return;

	Brush *b;

	for (b = g_map.brActive.Next(); b && b != &g_map.brActive; b = b->Next())
	{
		b->showFlags |= BFL_HIDDEN;
	}

	WndMain_UpdateWindows(W_SCENE | W_TARGETGRAPH);
}


/*
===============
FrameFlatViews

centers and zooms the grid and Z views on a box; the camera isn't touched
===============
*/
static void FrameFlatViews(const vec3 &mins, const vec3 &maxs)
{
	// the grid views share one zoom, so it has to fit the box in all of them
	vec3 size = maxs - mins + vec3(64);
	vec3 mid = (mins + maxs) * 0.5f;
	float scale = 8.0f;
	for (int i = 0; i < 4; i++)
	{
		if (!IsWindowVisible(g_hwndGrid[i]))
			continue;
		scale = min(scale, g_vGrid[i].GetWidth() / size[g_vGrid[i].DimU()]);
		scale = min(scale, g_vGrid[i].GetHeight() / size[g_vGrid[i].DimV()]);
	}
	scale = max(scale, 0.04f);
	if (!IsWindowVisible(g_hwndGrid[0]) && !IsWindowVisible(g_hwndGrid[1]) && !IsWindowVisible(g_hwndGrid[2]))
		scale = g_vGrid[0].GetScale();
	for (int i = 0; i < 4; i++)
		g_vGrid[i].SetView(scale, mid);

	vec3 z = g_vZ.GetOrigin();
	z.z = mid.z;
	g_vZ.SetOrigin(z);
	if (g_vZ.GetHeight() > 0)
		g_vZ.SetScale(max(0.05f, min(8.0f, g_vZ.GetHeight() / size.z)));
}

/*
===============
Modify::FrameViews

fits the selection, or the whole visible map when nothing is selected
===============
*/
void Modify::FrameViews()
{
	vec3 mins, maxs;
	if (!Selection::HasBrushes() || !Selection::GetBounds(mins, maxs))
	{
		mins = vec3(999999);
		maxs = vec3(-999999);
		for (Brush *b = g_map.brActive.Next(); b != &g_map.brActive; b = b->Next())
		{
			if (b->IsFiltered())
				continue;
			for (int i = 0; i < 3; i++)
			{
				mins[i] = min(mins[i], b->mins[i]);
				maxs[i] = max(maxs[i], b->maxs[i]);
			}
		}
		if (mins.x > maxs.x)
			return;		// empty map
	}

	FrameFlatViews(mins, maxs);
	WndMain_UpdateWindows(W_XY | W_Z);
}

/*
===============
Modify::ToggleIsolate

first press shows only the selection and frames it, second press shows everything
again and puts the views back. brushes hidden by hand stay hidden throughout.
===============
*/
void Modify::ToggleIsolate()
{
	static struct {
		vec3	camOrg, camAng, gridOrg[4], zOrg;
		float	gridScale[4], zScale;
	} saved;

	if (g_cfgUI.ViewFilter & BFL_ISOLATED)
	{
		g_cfgUI.ViewFilter &= ~BFL_ISOLATED;

		g_vCamera.SetView(saved.camOrg, saved.camAng);
		for (int i = 0; i < 4; i++)
			g_vGrid[i].SetView(saved.gridScale[i], saved.gridOrg[i]);
		g_vZ.SetOrigin(saved.zOrg);
		g_vZ.SetScale(saved.zScale);
	}
	else
	{
		vec3 mins, maxs;
		if (!Selection::HasBrushes() || !Selection::GetBounds(mins, maxs))
			return;

		saved.camOrg = g_vCamera.GetOrigin();
		saved.camAng = g_vCamera.GetAngles();
		for (int i = 0; i < 4; i++)
		{
			saved.gridOrg[i] = g_vGrid[i].GetOrigin();
			saved.gridScale[i] = g_vGrid[i].GetScale();
		}
		saved.zOrg = g_vZ.GetOrigin();
		saved.zScale = g_vZ.GetScale();

		// flags left over from last time are stale, so set or clear every brush
		for (Brush *b = g_map.brActive.Next(); b != &g_map.brActive; b = b->Next())
			b->showFlags |= BFL_ISOLATED;
		for (Brush *b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = b->Next())
			b->showFlags &= ~BFL_ISOLATED;
		g_cfgUI.ViewFilter |= BFL_ISOLATED;

		g_vCamera.PositionCenter();
		FrameFlatViews(mins, maxs);
	}

	WndMain_UpdateWindows(W_SCENE | W_TARGETGRAPH);
}

/*
===============
Modify::ShowHidden
===============
*/
void Modify::ShowHidden()
{
	Brush *b;

	for (b = g_brSelectedBrushes.Next(); b && b != &g_brSelectedBrushes; b = b->Next())
		b->showFlags -= BFL_HIDDEN & b->showFlags;

	for (b = g_map.brActive.Next(); b && b != &g_map.brActive; b = b->Next())
		b->showFlags -= BFL_HIDDEN & b->showFlags;
	
	WndMain_UpdateWindows(W_SCENE | W_TARGETGRAPH);
}


//=========================================================================


/*
===============
Modify::ConnectEntities

Sets target/targetname on the first two entities selected in order
lunaran TODO: confirmation box if target & targetname already clash before overwriting
===============
*/
void Modify::ConnectEntities()
{
	Entity	*e1, *e2, *e;
	std::string target, tn;
	std::string newtarg;
	Brush		*b;

	b = g_brSelectedBrushes.Prev();
	e1 = b->owner;
	e2 = e1;
	while (e2 == b->owner)
	{
		if (b->Prev() == &g_brSelectedBrushes)
		{
			Log::Warning("Must have two entities selected.");
			Sys_Beep();
			return;
		}
		b = b->Prev();
	}
	e2 = b->owner;

	if (e1->IsWorld() || e2->IsWorld())
	{
		Log::Warning("Cannot connect to the world.");
		Sys_Beep();
		return;
	}

	target = e1->GetKeyValue("target");
	if (!target.empty())
		newtarg = target;
	else
	{
		target = e2->GetKeyValue("targetname");
		if (!target.empty())
			newtarg = target;
		else
		{
			int maxtarg, targetnum;
			// make a unique target value
			maxtarg = 0;
			for (e = g_map.entities.Next(); e != &g_map.entities; e = e->Next())
			{
				tn = e->GetKeyValue("targetname");
				if (!tn.empty())
				{
					targetnum = atoi(tn.data() + 1);
					if (targetnum > maxtarg)
						maxtarg = targetnum;
				}
			}
			newtarg = "t" + std::to_string(maxtarg + 1);	// (was "t" + int: pointer maths, gave an empty name)
		}
	}

	// use a compound cmd, because we need to set two different keyvalues but
	// they'll be expected to undo as one operation
	CmdCompound *cmdc = new CmdCompound("Connect Entities");
	CmdSetKeyvalue *cmdKV1, *cmdKV2;

	cmdKV1 = new CmdSetKeyvalue("target", newtarg);
	cmdKV1->AddEntity(e1);
	cmdKV2 = new CmdSetKeyvalue("targetname", newtarg);
	cmdKV2->AddEntity(e2);
	cmdc->Complete(cmdKV1);
	cmdc->Complete(cmdKV2);

	g_cmdQueue.Complete(cmdc);

	Log::Print(_S("Entities connected as '%s'.\n")<< newtarg);
	WndMain_UpdateWindows(W_XY | W_CAMERA);

	Selection::DeselectAll();
	Selection::HandleBrush(b, true);
}


/*
===============
Modify::SetKeyValue
===============
*/
void Modify::SetKeyValue(const char *key, const char *value)
{
	Entity *last;
	CmdSetKeyvalue *cmd;
	last = nullptr;

	try
	{
		cmd = new CmdSetKeyvalue(key, value);
		for (Brush *b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = b->Next())
		{
			// skip entity brushes in sequence
			if (b->owner == last)
				continue;
			last = b->owner;
			cmd->AddEntity(last);
		}
	}
	catch (qe3_exception)
	{
		//ReportError(ex);
		return;
	}

	g_cmdQueue.Complete(cmd);
	WndMain_UpdateWindows(W_SCENE | W_ENTITY);
}


/*
===============
Prefab_Group

the generators' map text with its world brushes (the worldspawn part) made a group, and
its trigger_ brushes tagged into the same group, so the pieces that belong together
move as one. Point entities (teleporter exit...) and other brush entities (func_door,
func_plat...) stay out. CmdPaste turns the func_group entity into a Groups group.
===============
*/
static std::string Prefab_Group(std::string text, const std::string &groupName)
{
	const std::string world = "\"classname\" \"worldspawn\"\n";
	size_t at = text.find(world);
	if (at == std::string::npos)
		return text;	// no world brushes: nothing to group
	text.replace(at, world.size(), "\"classname\" \"func_group\"\n\"_tb_type\" \"_tb_group\"\n\"_tb_name\" \"" +
		groupName + "\"\n\"_tb_id\" \"1\"\n");

	const std::string trig = "\"classname\" \"trigger_";
	for (size_t p = 0; (p = text.find(trig, p)) != std::string::npos; )
	{
		size_t eol = text.find('\n', p);
		text.insert(eol + 1, "\"_tb_group\" \"1\"\n");
		p = eol;
	}
	return text;
}

/*
===============
Modify::InsertTeleporter

the QBE teleporter: two posts and a beam, a *teleport portal facing the camera,
its trigger_teleport, and a linked destination 96 units out in front
===============
*/
void Modify::InsertTeleporter()
{
	// which way the camera looks, to the nearest quarter turn
	const vec3 view = g_vCamera.GetViewDir();
	vec3 front = (fabs(view.x) > fabs(view.y)) ?
		vec3(view.x > 0 ? -1.0f : 1.0f, 0, 0) : vec3(0, view.y > 0 ? -1.0f : 1.0f, 0);
	const vec3 side(-front.y, front.x, 0);

	// stand it a little short of what's in the middle of the view, then on the floor
	trace_t t = Selection::TestRay(g_vCamera.GetOrigin(), view, SF_NOFIXEDSIZE | SF_CAMERA);
	float dist = 256;
	if (t.brush)
		dist = std::min(std::max(t.dist - 24.0f, 0.0f), 512.0f);
	vec3 at = g_vCamera.GetOrigin() + view * dist;

	float fall = -1;
	for (Brush *b = g_map.brActive.Next(); b != &g_map.brActive; b = b->Next())
	{
		float d;
		if (b->IsFiltered() || !b->owner->IsWorld())
			continue;
		if (b->RayTest(at + vec3(0, 0, 1), vec3(0, 0, -1), &d) && d > 0 && (fall < 0 || d < fall))
			fall = d;
	}
	at.x = floor(at.x / 16 + 0.5f) * 16;
	at.y = floor(at.y / 16 + 0.5f) * 16;
	at.z = floor((fall >= 0 ? at.z + 1 - fall : at.z) + 0.5f);

	// the first tp<n> nothing is using
	int n = 1;
	for (bool used = true; used; )
	{
		const std::string name = "tp" + std::to_string(n);
		used = false;
		for (Entity *e = g_map.entities.Next(); e != &g_map.entities && !used; e = e->Next())
			used = e->GetKeyValue("targetname") == name || e->GetKeyValue("target") == name;
		if (used)
			n++;
	}
	const std::string name = "tp" + std::to_string(n);

	std::stringstream out;
	auto point = [&](int x, int y, int z) {
		out << "( " << x << " " << y << " " << z << " ) ";
	};
	// a box given across (x), front to back (y, front is negative) and up (z).
	// frontTex goes on the face looking out the front
	auto box = [&](float x0, float x1, float y0, float y1, float z0, float z1,
				   const char *tex, const char *frontTex, const char *bottomTex)
	{
		const vec3 a = at + side * x0 - front * y0, b = at + side * x1 - front * y1;
		const vec3 lo = glm::min(a, b), hi = glm::max(a, b);
		const int X0 = (int)lo.x, X1 = (int)hi.x, Y0 = (int)lo.y, Y1 = (int)hi.y;
		const int Z0 = (int)(at.z + z0), Z1 = (int)(at.z + z1);
		const int corners[6][9] = {
			{ X0,Y0,Z1, X0,Y0,Z0, X0,Y1,Z0 },	// -x
			{ X1,Y1,Z0, X1,Y0,Z0, X1,Y0,Z1 },	// +x
			{ X1,Y0,Z0, X0,Y0,Z0, X0,Y0,Z1 },	// -y
			{ X0,Y1,Z1, X0,Y1,Z0, X1,Y1,Z0 },	// +y
			{ X0,Y1,Z0, X0,Y0,Z0, X1,Y0,Z0 },	// -z
			{ X1,Y0,Z1, X0,Y0,Z1, X0,Y1,Z1 },	// +z
		};
		const int frontFace = front.x < 0 ? 0 : front.x > 0 ? 1 : front.y < 0 ? 2 : 3;

		out << "{\n";
		for (int f = 0; f < 6; f++)
		{
			for (int p = 0; p < 3; p++)
				point(corners[f][p * 3], corners[f][p * 3 + 1], corners[f][p * 3 + 2]);
			out << (f == frontFace ? frontTex : f == 4 ? bottomTex : tex) << " 0 0 0 1 1\n";
		}
		out << "}\n";
	};

	out << "{\n\"classname\" \"worldspawn\"\n";
	box(-48, -32, -8, 8, 0, 128, "metal1_1", "metal1_1", "skip");		// posts
	box(32, 48, -8, 8, 0, 128, "metal1_1", "metal1_1", "skip");
	box(-32, 32, -8, 8, 112, 128, "metal1_1", "metal1_1", "metal1_1");	// beam
	box(-32, 32, -4, 4, 0, 112, "*waterskip", "*teleport", "*waterskip");	// portal
	out << "}\n";

	out << "{\n\"classname\" \"trigger_teleport\"\n\"target\" \"" << name << "\"\n";
	box(-32, 32, -8, 8, 0, 112, "trigger", "trigger", "trigger");
	out << "}\n";

	const vec3 dest = at + front * 96.0f;
	const int yaw = front.x > 0 ? 0 : front.y > 0 ? 90 : front.x < 0 ? 180 : 270;
	out << "{\n\"classname\" \"info_teleport_destination\"\n"
		<< "\"origin\" \"" << (int)dest.x << " " << (int)dest.y << " " << (int)dest.z + 32 << "\"\n"
		<< "\"targetname\" \"" << name << "\"\n"
		<< "\"angle\" \"" << yaw << "\"\n}\n";

	CmdPaste *cmd = new CmdPaste(Prefab_Group(out.str(), "Teleporter"));
	cmd->name = "Insert Teleporter";
	g_cmdQueue.Complete(cmd);
	WndMain_UpdateWindows(W_SCENE | W_ENTITY | W_TEXTURE);
}

Texture *EntDrag_TriggerTex();	// WndEntity.cpp: loads the wad that has "trigger" if needed

/*
===============
Modify::InsertJumppad

a 64x64x16 trigger_push pad on the floor in the middle of the view, pushing up
===============
*/
void Modify::InsertJumppad()
{
	const vec3 view = g_vCamera.GetViewDir();
	trace_t t = Selection::TestRay(g_vCamera.GetOrigin(), view, SF_NOFIXEDSIZE | SF_CAMERA);
	float dist = 256;
	if (t.brush)
		dist = std::min(std::max(t.dist - 24.0f, 0.0f), 512.0f);
	vec3 at = g_vCamera.GetOrigin() + view * dist;

	float fall = -1;
	for (Brush *b = g_map.brActive.Next(); b != &g_map.brActive; b = b->Next())
	{
		float d;
		if (b->IsFiltered() || !b->owner->IsWorld())
			continue;
		if (b->RayTest(at + vec3(0, 0, 1), vec3(0, 0, -1), &d) && d > 0 && (fall < 0 || d < fall))
			fall = d;
	}
	const int cx = (int)(floor(at.x / 32 + 0.5f) * 32), cy = (int)(floor(at.y / 32 + 0.5f) * 32);
	const int z0 = (int)floor((fall >= 0 ? at.z + 1 - fall : at.z) + 0.5f), z1 = z0 + 16;
	const int X0 = cx - 32, X1 = cx + 32, Y0 = cy - 32, Y1 = cy + 32;

	const char *tex = "trigger";
	if (!EntDrag_TriggerTex())
		Log::Warning("No \"trigger\" texture in the loaded wads or the wad folder\n");

	// the first jp<n> nothing is using
	int n = 1;
	for (bool used = true; used; )
	{
		used = false;
		for (Entity *e = g_map.entities.Next(); e != &g_map.entities && !used; e = e->Next())
			used = e->GetKeyValue("targetname") == "jp" + std::to_string(n);
		if (used)
			n++;
	}
	const std::string jp = "jp" + std::to_string(n);
	const int tx = X0 + 32, ty = Y0 + 96, tz = z0 + 160;

	// the plate under the trigger: slip2, else whatever texture is current
	std::string plateTex = Textures::texMap.count("slip2") ? "slip2" : g_qeglobals.d_workTexDef.Name();
	std::stringstream out;
	auto box = [&](int zTop, const char *top, const char *bottom) {
		const int c[6][9] = {
			{ X0,Y0,zTop, X0,Y0,z0, X0,Y1,z0 },
			{ X1,Y1,z0, X1,Y0,z0, X1,Y0,zTop },
			{ X1,Y0,z0, X0,Y0,z0, X0,Y0,zTop },
			{ X0,Y1,zTop, X0,Y1,z0, X1,Y1,z0 },
			{ X0,Y1,z0, X0,Y0,z0, X1,Y0,z0 },
			{ X1,Y0,zTop, X0,Y0,zTop, X0,Y1,zTop },
		};
		out << "{\n";
		for (int f = 0; f < 6; f++)
		{
			for (int p = 0; p < 3; p++)
				out << "( " << c[f][p * 3] << " " << c[f][p * 3 + 1] << " " << c[f][p * 3 + 2] << " ) ";
			out << (f == 4 ? bottom : top) << " 0 0 0 1 1\n";
		}
		out << "}\n";
	};
	out << "{\n\"classname\" \"worldspawn\"\n";
	box(z0 + 4, plateTex.c_str(), "skip");
	out << "}\n";
	out << "{\n\"classname\" \"trigger_push\"\n\"target\" \"" << jp << "\"\n\"speed\" \"50\"\n";
	box(z1, tex, tex);
	out << "}\n";
	out << "{\n\"classname\" \"info_notnull\"\n\"targetname\" \"" << jp << "\"\n\"origin\" \"" << tx << " " << ty << " " << tz << "\"\n}\n";

	CmdPaste *cmd = new CmdPaste(Prefab_Group(out.str(), "Jumppad"));
	cmd->name = "Insert Jumppad";
	g_cmdQueue.Complete(cmd);
	WndMain_UpdateWindows(W_SCENE | W_ENTITY | W_TEXTURE);
}

/*
===============
Modify::CanInsertWeaponSpawnpad / InsertWeaponSpawnpad

a 64x64x4 pad under each selected weapon_ point entity: centered on its x/y,
top 8 units under its origin. tele_top on the top and sides, skip underneath,
top texture lined up with the pad's corner. One undo step for all of them.
===============
*/
static bool IsWeaponEntity(const Entity *e)
{
	return e && e->IsPoint() && e->GetKeyValue("classname").compare(0, 7, "weapon_") == 0;
}

bool Modify::CanInsertWeaponSpawnpad()
{
	for (Brush *b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = b->Next())
		if (IsWeaponEntity(b->owner))
			return true;
	return false;
}

void Modify::InsertWeaponSpawnpad()
{
	std::string tex = "tele_top";
	if (!Textures::texMap.count(tex))
	{
		tex = g_qeglobals.d_workTexDef.Name();
		Log::Warning(_S("No \"tele_top\" texture in the loaded wads, using '%s'\n") << tex);
	}

	std::stringstream out;
	int pads = 0;
	const Entity *last = nullptr;
	out << "{\n\"classname\" \"worldspawn\"\n";
	for (Brush *b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = b->Next())
	{
		if (b->owner == last || !IsWeaponEntity(b->owner))
			continue;
		last = b->owner;

		const vec3 org = b->owner->GetOrigin();
		const int cx = (int)floor(org.x + 0.5f), cy = (int)floor(org.y + 0.5f);
		const int z1 = (int)floor(org.z + 0.5f) - 8, z0 = z1 - 4;
		const int X0 = cx - 32, X1 = cx + 32, Y0 = cy - 32, Y1 = cy + 32;
		const int c[6][9] = {
			{ X0,Y0,z1, X0,Y0,z0, X0,Y1,z0 },	// -x
			{ X1,Y1,z0, X1,Y0,z0, X1,Y0,z1 },	// +x
			{ X1,Y0,z0, X0,Y0,z0, X0,Y0,z1 },	// -y
			{ X0,Y1,z1, X0,Y1,z0, X1,Y1,z0 },	// +y
			{ X0,Y1,z0, X0,Y0,z0, X1,Y0,z0 },	// -z
			{ X1,Y0,z1, X0,Y0,z1, X0,Y1,z1 },	// +z
		};
		out << "{\n";
		for (int f = 0; f < 6; f++)
		{
			for (int p = 0; p < 3; p++)
				out << "( " << c[f][p * 3] << " " << c[f][p * 3 + 1] << " " << c[f][p * 3 + 2] << " ) ";
			if (f == 4)
				out << "skip 0 0 0 1 1\n";
			else if (f == 5)	// start the top texture at the pad's -x/+y corner
				out << tex << " " << -X0 << " " << Y1 << " 0 1 1\n";
			else
				out << tex << " 0 0 0 1 1\n";
		}
		out << "}\n";
		pads++;
	}
	out << "}\n";

	if (!pads)
	{
		Log::Warning("Select a weapon entity first.\n");
		Sys_Beep();
		return;
	}

	CmdPaste *cmd = new CmdPaste(out.str());
	cmd->name = "Insert Weapon Spawnpad";
	g_cmdQueue.Complete(cmd);
	WndMain_UpdateWindows(W_SCENE | W_ENTITY | W_TEXTURE);
}

/*
===============
prewired prefabs (Generate menu): placed like the teleporter, on the floor a little
short of what the camera looks at, facing the camera. Local coordinates: x across,
y front to back (negative is toward the camera), z up from the floor
===============
*/
namespace
{
struct PrefabSpot
{
	vec3 at, front, side;	// front points back at the camera
};

PrefabSpot Prefab_Place()
{
	PrefabSpot s;
	const vec3 view = g_vCamera.GetViewDir();
	s.front = (fabs(view.x) > fabs(view.y)) ?
		vec3(view.x > 0 ? -1.0f : 1.0f, 0, 0) : vec3(0, view.y > 0 ? -1.0f : 1.0f, 0);
	s.side = vec3(-s.front.y, s.front.x, 0);

	trace_t t = Selection::TestRay(g_vCamera.GetOrigin(), view, SF_NOFIXEDSIZE | SF_CAMERA);
	float dist = 256;
	if (t.brush)
		dist = std::min(std::max(t.dist - 24.0f, 0.0f), 512.0f);
	vec3 at = g_vCamera.GetOrigin() + view * dist;

	float fall = -1;
	for (Brush *b = g_map.brActive.Next(); b != &g_map.brActive; b = b->Next())
	{
		float d;
		if (b->IsFiltered() || !b->owner->IsWorld())
			continue;
		if (b->RayTest(at + vec3(0, 0, 1), vec3(0, 0, -1), &d) && d > 0 && (fall < 0 || d < fall))
			fall = d;
	}
	at.x = floor(at.x / 16 + 0.5f) * 16;
	at.y = floor(at.y / 16 + 0.5f) * 16;
	at.z = floor((fall >= 0 ? at.z + 1 - fall : at.z) + 0.5f);
	s.at = at;
	return s;
}

// yaw of a world axis direction, for "angle"
int Prefab_Yaw(const vec3 &d)
{
	return d.x > 0.5f ? 0 : d.y > 0.5f ? 90 : d.x < -0.5f ? 180 : 270;
}

// the first <prefix><n> for which no entity uses <prefix><n><suffix> as a target or targetname
std::string Prefab_Name(const char *prefix, const char *suffix = "")
{
	for (int n = 1; ; n++)
	{
		const std::string name = prefix + std::to_string(n);
		const std::string test = name + suffix;
		bool used = false;
		for (Entity *e = g_map.entities.Next(); e != &g_map.entities && !used; e = e->Next())
			used = e->GetKeyValue("targetname") == test || e->GetKeyValue("target") == test;
		if (!used)
			return name;
	}
}

// the first stock texture that is loaded, else the current texture
std::string Prefab_Tex(std::initializer_list<const char *> names)
{
	for (const char *n : names)
		if (Textures::texMap.count(n))
			return n;
	return g_qeglobals.d_workTexDef.Name();
}

// one face's texture as Yves laid it out on a sample facing the camera from -y (side +x,
// back +y), in standard-format values: name, s and t offsets, rotation, s and t scale
struct FaceTex
{
	const char *tex;
	float s, t, rot, sx, sy;
};
// a box's faces in local order: left, right, front (toward the camera), back, bottom, top
typedef FaceTex BoxTex[6];

bool Prefab_Have(const char *tex)
{
	return !strcmp(tex, "skip") || Textures::texMap.count(tex);
}

// Quake's texture axes for a face normal (z faces first, then x, then y)
void Prefab_Axes(const vec3 &n, vec3 &S, vec3 &T)
{
	if (fabs(n.z) > 0.5f)		{ S = vec3(1, 0, 0); T = vec3(0, -1, 0); }
	else if (fabs(n.x) > 0.5f)	{ S = vec3(0, 1, 0); T = vec3(0, 0, -1); }
	else						{ S = vec3(1, 0, 0); T = vec3(0, 0, -1); }
}

struct PrefabOut
{
	PrefabSpot s;
	std::stringstream out;

	vec3 Local(const vec3 &v) const { return s.side * v.x - s.front * v.y + vec3(0, 0, v.z); }

	// world mins of a local box
	vec3 Mins(float x0, float x1, float y0, float y1, float z0)
	{
		const vec3 a = s.at + s.side * x0 - s.front * y0, b = s.at + s.side * x1 - s.front * y1;
		vec3 lo = glm::min(a, b);
		lo.z = s.at.z + z0;
		return lo;
	}

	// ref: where the sample's own "at" was, so its offsets carry over to any spot and facing
	void Box(float x0, float x1, float y0, float y1, float z0, float z1, const BoxTex &ft, const vec3 &ref)
	{
		const vec3 a = s.at + s.side * x0 - s.front * y0, b = s.at + s.side * x1 - s.front * y1;
		const vec3 lo = glm::min(a, b), hi = glm::max(a, b);
		const int X0 = (int)lo.x, X1 = (int)hi.x, Y0 = (int)lo.y, Y1 = (int)hi.y;
		const int Z0 = (int)(s.at.z + z0), Z1 = (int)(s.at.z + z1);
		const int c[6][9] = {
			{ X0,Y0,Z1, X0,Y0,Z0, X0,Y1,Z0 },	// -x
			{ X1,Y1,Z0, X1,Y0,Z0, X1,Y0,Z1 },	// +x
			{ X1,Y0,Z0, X0,Y0,Z0, X0,Y0,Z1 },	// -y
			{ X0,Y1,Z1, X0,Y1,Z0, X1,Y1,Z0 },	// +y
			{ X0,Y1,Z0, X0,Y0,Z0, X1,Y0,Z0 },	// -z
			{ X1,Y0,Z1, X0,Y0,Z1, X0,Y1,Z1 },	// +z
		};
		static const vec3 normals[6] = { vec3(-1,0,0), vec3(1,0,0), vec3(0,-1,0), vec3(0,1,0), vec3(0,0,-1), vec3(0,0,1) };
		const vec3 back = -s.front;
		out << "{\n";
		for (int f = 0; f < 6; f++)
		{
			for (int p = 0; p < 3; p++)
				out << "( " << c[f][p * 3] << " " << c[f][p * 3 + 1] << " " << c[f][p * 3 + 2] << " ) ";

			// which local face this world face is; the sample's local axes were the world's
			const vec3 &n = normals[f];
			const int li = glm::dot(n, s.side) > 0.5f ? 1 : glm::dot(n, s.side) < -0.5f ? 0 :
						   glm::dot(n, back) > 0.5f ? 3 : glm::dot(n, back) < -0.5f ? 2 : f;
			const FaceTex &x = ft[li];
			if (!Prefab_Have(x.tex))
			{
				out << g_qeglobals.d_workTexDef.Name() << " 0 0 0 1 1\n";
				continue;
			}
			if (x.rot != 0)
			{
				out << x.tex << " " << x.s << " " << x.t << " " << x.rot << " " << x.sx << " " << x.sy << "\n";
				continue;
			}
			vec3 Sh, Th, Sn, Tn;
			Prefab_Axes(normals[li], Sh, Th);
			Prefab_Axes(n, Sn, Tn);
			float kS = glm::dot(Local(Sh), Sn), kT = glm::dot(Local(Th), Tn);
			if (fabs(kS) < 0.5f) kS = 1;	// a top turned a quarter: keep its grain on the world axes
			if (fabs(kT) < 0.5f) kT = 1;
			const float sx = kS * x.sx, sy = kT * x.sy;
			float os = x.s + glm::dot(ref, Sh) / x.sx - glm::dot(s.at, Sn) / sx;
			float ot = x.t + glm::dot(ref, Th) / x.sy - glm::dot(s.at, Tn) / sy;
			os = fmodf(os, 1024.0f);
			ot = fmodf(ot, 1024.0f);
			out << x.tex << " " << os << " " << ot << " 0 " << sx << " " << sy << "\n";
		}
		out << "}\n";
	}
	void Box(float x0, float x1, float y0, float y1, float z0, float z1, const std::string &tex)
	{
		const FaceTex f = { tex.c_str(), 0, 0, 0, 1, 1 };
		const BoxTex ft = { f, f, f, f, f, f };
		Box(x0, x1, y0, y1, z0, z1, ft, s.at);
	}
	// "classname" plus key/value pairs; brushes follow, then End()
	void Begin(const char *classname, std::initializer_list<std::pair<const char *, std::string>> kv = {})
	{
		out << "{\n\"classname\" \"" << classname << "\"\n";
		for (auto &p : kv)
			out << "\"" << p.first << "\" \"" << p.second << "\"\n";
	}
	void End() { out << "}\n"; }
	void Point(const char *classname, const vec3 &org, std::initializer_list<std::pair<const char *, std::string>> kv)
	{
		Begin(classname, kv);
		out << "\"origin\" \"" << (int)org.x << " " << (int)org.y << " " << (int)org.z << "\"\n";
		End();
	}
	void Commit(const char *name)
	{
		const std::string label = !strncmp(name, "Insert ", 7) ? name + 7 : name;
		CmdPaste *cmd = new CmdPaste(Prefab_Group(out.str(), label));
		cmd->name = name;
		g_cmdQueue.Complete(cmd);
		WndMain_UpdateWindows(W_SCENE | W_ENTITY | W_TEXTURE);
	}
};

// Yves's textured samples (2026-12-11), the "at" each was built around, then its boxes
const vec3 kDoorRef(-48, 632, 128);
const BoxTex kFramePost = {
	{ "metal1_1", -152, 0, 0, 1, 1 }, { "metal1_1", -152, 0, 0, 1, 1 },
	{ "metal1_1", 96, 0, 0, 1, 1 }, { "metal1_1", 96, 0, 0, 1, 1 },
	{ "skip", 96, 152, 0, 1, 1 }, { "metal1_1", 96, 152, 0, 1, 1 } };
const BoxTex kFrameTop = {
	{ "metal1_1", -152, 0, 0, 1, 1 }, { "metal1_1", -152, 0, 0, 1, 1 },
	{ "metal1_1", 96, 0, 0, 1, 1 }, { "metal1_1", 96, 0, 0, 1, 1 },
	{ "metal1_1", 96, 152, 0, 1, 1 }, { "metal1_1", 96, 152, 0, 1, 1 } };
const BoxTex kDoorLeft = {
	{ "door02_2", -244, -64, 0, 1, 1 }, { "door02_2", -244, -64, 0, 1, 1 },
	{ "door02_2", 240, 0, 0, 1, 0.666667f }, { "door02_2", 112, 0, 0, 1, 0.666667f },
	{ "door02_2", -636, -366, 90, 1, 1 }, { "door02_2", -636, -368, 90, 1, 1 } };
const BoxTex kDoorRight = {
	{ "door02_2", -244, -64, 0, 1, 1 }, { "door02_2", -244, -64, 0, 1, 1 },
	{ "door02_2", -112, 0, 0, -1, 0.666667f }, { "door02_2", 112, 0, 0, 1, 0.666667f },
	{ "door02_2", 96, 152, 0, 1, 1 }, { "door02_2", -636, -418, 90, 1, 1 } };

const vec3 kSecretRef(32, 496, 128);
const BoxTex kSecretWall = {
	{ "brick2_4", 0, 0, 0, 1, 1 }, { "brick2_4", 0, 0, 0, 1, 1 },
	{ "brick2_4", 0, 0, 0, 1, 1 }, { "brick2_4", 0, 0, 0, 1, 1 },
	{ "brick2_4", 0, 0, 0, 1, 1 }, { "brick2_4", 0, 0, 0, 1, 1 } };
const BoxTex kSecretDoor = {
	{ "brick2_4", 0, 0, 0, 1, 1 }, { "brick2_4", 0, 0, 0, 1, 1 },
	{ "brick2_5", 0, 0, 0, 1, 1 }, { "brick2_5", 0, 0, 0, 1, 1 },
	{ "brick2_4", 0, 0, 0, 1, 1 }, { "brick2_4", 0, 0, 0, 1, 1 } };

const vec3 kPlatRef(-32, 576, 128);
const BoxTex kPlat = {
	{ "plat_top1", -176, 0, 0, 1, 1 }, { "plat_top1", -176, 0, 0, 1, 1 },
	{ "plat_top1", 48, 0, 0, 1, 1 }, { "plat_top1", 48, 0, 0, 1, 1 },
	{ "plat_top1", -16, 64, 0, 2, 2 }, { "plat_top1", 48, 64, 0, 2, 2 } };
const BoxTex kLiftBlock = {
	{ "brick2_4", 96, 0, 0, 1, 1 }, { "brick2_4", 96, 0, 0, 1, 1 },
	{ "brick2_4", 32, 0, 0, 1, 1 }, { "brick2_4", 32, 0, 0, 1, 1 },
	{ "brick2_4", 32, -96, 0, 1, 1 }, { "brick2_4", 32, -96, 0, 1, 1 } };

const vec3 kButtonRef(112, 596, 128);
const BoxTex kButton = {
	{ "+0button", 2627.428711f, -96, 0, 0.7f, 0.35f }, { "+0button", 2627.428711f, -96, 0, 0.7f, 0.35f },
	{ "+0button", -24, -72, 0, 0.333333f, 0.333333f }, { "+0button", 0, -8, 0, 1, 1 },
	{ "+0button", 396.571014f, -141.713852f, 0, 1.4f, 0.175f }, { "+0button", 396.571014f, -141.713852f, 0, 1.4f, 0.175f } };

const vec3 kTrainRef(-16, 416, 128);
const BoxTex kTrain = {
	{ "plat_top1", 0, 0, 0, 1, 1 }, { "plat_top1", 0, 0, 0, 1, 1 },
	{ "plat_top1", 0, 0, 0, 1, 1 }, { "plat_top1", 0, 0, 0, 1, 1 },
	{ "plat_top1", -24, -16, 0, 2, 2 }, { "plat_top1", -24, -16, 0, 2, 2 } };

// a doorway frame: posts either side of a 128 wide, 128 high opening, and a lintel
void Prefab_Frame(PrefabOut &p, float post)
{
	p.Begin("worldspawn");
	p.Box(-64 - post, -64, -8, 8, 0, 128, kFramePost, kDoorRef);
	p.Box(64, 64 + post, -8, 8, 0, 128, kFramePost, kDoorRef);
	p.Box(-64 - post, 64 + post, -8, 8, 128, 144, kFrameTop, kDoorRef);
	p.End();
}
}

/*
===============
Modify::InsertDoor

a framed pair of sliding func_doors (touching, so they link and open together)
===============
*/
void Modify::InsertDoor()
{
	PrefabOut p;
	p.s = Prefab_Place();
	Prefab_Frame(p, 16);

	p.Begin("func_door", { { "angle", std::to_string(Prefab_Yaw(-p.s.side)) },
		{ "speed", "100" }, { "wait", "3" }, { "lip", "4" }, { "sounds", "2" } });
	p.Box(-64, 0, -4, 4, 0, 128, kDoorLeft, kDoorRef);
	p.End();
	p.Begin("func_door", { { "angle", std::to_string(Prefab_Yaw(p.s.side)) },
		{ "speed", "100" }, { "wait", "3" }, { "lip", "4" }, { "sounds", "2" } });
	p.Box(0, 64, -4, 4, 0, 128, kDoorRight, kDoorRef);
	p.End();
	p.Commit("Insert Door");
}

/*
===============
Modify::InsertButtonDoor

a framed func_door that slides up only when the func_button on its right post is pressed,
and stays open
===============
*/
void Modify::InsertButtonDoor()
{
	PrefabOut p;
	p.s = Prefab_Place();
	const std::string name = Prefab_Name("bd");
	Prefab_Frame(p, 32);

	p.Begin("func_door", { { "targetname", name }, { "angle", "-1" },
		{ "speed", "100" }, { "wait", "-1" }, { "lip", "8" }, { "sounds", "2" } });
	p.Box(-64, 64, -4, 4, 0, 128, kDoorLeft, kDoorRef);
	p.End();

	// pushed into the post, away from the camera
	p.Begin("func_button", { { "target", name }, { "angle", std::to_string(Prefab_Yaw(-p.s.front)) },
		{ "wait", "1" }, { "lip", "4" } });
	p.Box(72, 88, -16, -8, 40, 56, kButton, kButtonRef);
	p.End();
	p.Commit("Insert Button Door");
}

/*
===============
Modify::InsertSecretDoor

a func_door_secret panel in a short stretch of brick wall; untargeted, so it opens
when shot. The game moves it along its right first, then along its angle: so the
angle points left, and it backs away from the camera, then slides left
===============
*/
void Modify::InsertSecretDoor()
{
	PrefabOut p;
	p.s = Prefab_Place();
	p.Begin("worldspawn");
	p.Box(-96, -64, -8, 8, 0, 128, kSecretWall, kSecretRef);
	p.Box(64, 96, -8, 8, 0, 128, kSecretWall, kSecretRef);
	p.Box(-96, 96, -8, 8, 128, 160, kSecretWall, kSecretRef);
	p.End();

	p.Begin("func_door_secret", { { "angle", std::to_string(Prefab_Yaw(-p.s.side)) },
		{ "wait", "5" } });
	p.Box(-64, 64, -8, 8, 0, 128, kSecretDoor, kSecretRef);
	p.End();
	p.Commit("Insert Secret Door");
}

/*
===============
Modify::InsertLift

a 128x128 func_plat in front of a 128 high ledge: drawn at its top position, it waits
at the bottom (resting on the floor) and rides up when stepped on
===============
*/
void Modify::InsertLift()
{
	PrefabOut p;
	p.s = Prefab_Place();
	p.Begin("worldspawn");
	p.Box(-64, 64, 64, 192, 0, 128, kLiftBlock, kPlatRef);
	p.End();

	p.Begin("func_plat", { { "height", "112" }, { "speed", "150" } });
	p.Box(-64, 64, -64, 64, 112, 128, kPlat, kPlatRef);
	p.End();
	p.Commit("Insert Lift");
}

/*
===============
Modify::InsertMovingPlatform

a 128x128 func_train looping between two path_corners 256 apart, across the view.
Quake moves a train's mins to each path_corner, so the corners sit at its mins
===============
*/
void Modify::InsertMovingPlatform()
{
	PrefabOut p;
	p.s = Prefab_Place();
	const std::string base = Prefab_Name("mp", "a");
	const std::string a = base + "a", b = base + "b";

	p.Begin("func_train", { { "target", a }, { "speed", "100" }, { "sounds", "1" } });
	p.Box(-64, 64, -64, 64, 0, 16, kTrain, kTrainRef);
	p.End();

	const vec3 m = p.Mins(-64, 64, -64, 64, 0);
	p.Point("path_corner", m, { { "targetname", a }, { "target", b }, { "wait", "1" } });
	p.Point("path_corner", m + p.s.side * 256.0f, { { "targetname", b }, { "target", a }, { "wait", "1" } });
	p.Commit("Insert Moving Platform");
}

/*
===============
Modify::SetKeyValueSeries
===============
*/
void Modify::SetKeyValueSeries(const char *key, const char *value, const char *firstSuffix)
{
	if (firstSuffix[0] >= '0' && firstSuffix[0] <= '9')
		Modify::SetKeyValueSeriesNum(key, value, atoi(firstSuffix));
	else if ((firstSuffix[0] >= 'a' && firstSuffix[0] <= 'z') ||
			 (firstSuffix[0] >= 'A' && firstSuffix[0] <= 'Z'))
		Modify::SetKeyValueSeriesAlpha(key, value, firstSuffix);
	else
		Error("Bad suffix specified for keyvalue series");
}

/*
===============
Modify::SetKeyValueSeriesNum
===============
*/
void Modify::SetKeyValueSeriesNum(const char *key, const char *value, const int firstSuffix)
{
	Entity *last;
	char valuesfx[260];
	int sfx = firstSuffix;

	last = nullptr;
	CmdCompound *cmdCmp = new CmdCompound("Set Sequential Keyvalues");

	for (Brush *b = g_brSelectedBrushes.Prev(); b != &g_brSelectedBrushes; b = b->Prev())
	{
		// skip entity brushes in sequence
		if (b->owner == last)
			continue;
		last = b->owner;
		sprintf(valuesfx, "%s%i", value, sfx++);

		CmdSetKeyvalue *cmd = new CmdSetKeyvalue(key, valuesfx);
		cmd->AddEntity(last);
		if (!cmdCmp->Complete(cmd))
		{
			delete cmdCmp;
			return;
		}
	}

	g_cmdQueue.Complete(cmdCmp);

	WndMain_UpdateWindows(W_SCENE | W_ENTITY);
}

/*
===============
Modify::SetKeyValueSeriesNum
===============
*/
void Modify::SetKeyValueSeriesAlpha(const char *key, const char *value, const char *firstSuffix)
{
	Entity *last;
	char valuesfx[260];
	char szSfx[4];
	char cap;
	int sfx;

	if (firstSuffix[0] >= 'a' && firstSuffix[0] <= 'z')
	{
		cap = 'a';
	}
	else if (firstSuffix[0] >= 'A' && firstSuffix[0] <= 'Z')
	{
		cap = 'A';
	}
	else
		assert(0);

	sfx = firstSuffix[0] - cap;
	last = nullptr;
	CmdCompound *cmdCmp = new CmdCompound("Set Sequential Keyvalues");
	
	for (Brush *b = g_brSelectedBrushes.Prev(); b != &g_brSelectedBrushes; b = b->Prev())
	{
		// skip entity brushes in sequence
		if (b->owner == last)
			continue;
		last = b->owner;

		if (sfx >= 26)
		{
			szSfx[0] = cap + sfx / 26 - 1;
			szSfx[1] = cap + (sfx % 26);
			szSfx[2] = 0;
		}
		else
		{
			szSfx[0] = cap + sfx;
			szSfx[1] = 0;
		}
		sprintf(valuesfx, "%s%s", value, szSfx);
		sfx++;

		CmdSetKeyvalue *cmd = new CmdSetKeyvalue(key, valuesfx);
		cmd->AddEntity(last);
		if (!cmdCmp->Complete(cmd))
		{
			delete cmdCmp;
			return;
		}
	}

	g_cmdQueue.Complete(cmdCmp);

	WndMain_UpdateWindows(W_SCENE | W_ENTITY);
}

/*
===============
Modify::SetColor
===============
*/
void Modify::SetColor(const vec3 color)
{
	char szColor[128];

	VecToString(color, szColor);
	Modify::SetKeyValue("_color", szColor);
}


//=========================================================================


/*
=============
Modify::MakeCzgCylinder

Makes the current brush into a czg-pattern cylinder because czg is the best
=============
*/
void Modify::MakeCzgCylinder(int degree)
{
	int axis;
	Brush* b;

	if (!QE_SingleBrush())
	{
		Log::Warning("Must have a single brush selected.");
		return;
	}

	// lunaran - grid view reunification
	axis = QE_BestViewAxis();

	b = g_brSelectedBrushes.Next();
	CmdCzgCylinder *cmdCzgC = new CmdCzgCylinder();

	cmdCzgC->SetAxis(axis);
	cmdCzgC->SetDegree(degree);
	cmdCzgC->UseBrush(b);

	g_cmdQueue.Complete(cmdCzgC);

	WndMain_UpdateWindows(W_SCENE);
}


/*
=============
Modify::MakeSided

Makes the current brush have the given number of 2d sides
=============
*/
void Modify::MakeSided(int sides)
{
	int axis;
	Brush* b;

	if (!QE_SingleBrush())
	{
		Log::Warning("Must have a single brush selected.");
		return;
	}

	// lunaran - grid view reunification
	axis = QE_BestViewAxis();

	b = g_brSelectedBrushes.Next();
	CmdCylinder	*cmdCyl = new CmdCylinder();

	cmdCyl->SetAxis(axis);
	cmdCyl->SetSides(sides);
	cmdCyl->UseBrush(b);

	g_cmdQueue.Complete(cmdCyl);

	WndMain_UpdateWindows(W_SCENE);
}


// sikk---> Brush Primitives
/*
=============
Modify::MakeSidedCone

Makes the current brush have the given number of 2D sides and turns it into a cone
=============
*/
void Modify::MakeSidedCone(int sides)
{
	int axis;
	Brush* b;

	if (!QE_SingleBrush())
	{
		Log::Warning("Must have a single brush selected.");
		return;
	}

	// lunaran - grid view reunification
	axis = QE_BestViewAxis();

	b = g_brSelectedBrushes.Next();
	CmdCone	*cmdCone = new CmdCone();

	cmdCone->SetAxis(axis);
	cmdCone->SetSides(sides);
	cmdCone->UseBrush(b);

	g_cmdQueue.Complete(cmdCone);

	WndMain_UpdateWindows(W_SCENE);
}

/*
=============
Modify::MakeSidedSphere

Makes the current brush have the given number of 2d sides and turns it into a sphere
=============
*/
void Modify::MakeSidedSphere(int sides)
{
	Brush* b;

	if (!QE_SingleBrush())
	{
		Log::Warning("Must have a single brush selected.");
		return;
	}

	b = g_brSelectedBrushes.Next();
	CmdSphere *cmdSph = new CmdSphere();

	cmdSph->SetSides(sides);
	cmdSph->UseBrush(b);

	g_cmdQueue.Complete(cmdSph);

	WndMain_UpdateWindows(W_SCENE);

}
// <---sikk

/*
=============
Modify::MakeRock

Turns the selected brush into a lumpy rock: random planes around the ellipsoid that fits its bounds
=============
*/
void Modify::MakeRock(int faces)
{
	if (!QE_SingleBrush())
	{
		Log::Warning("Must have a single brush selected.");
		return;
	}
	faces = std::clamp(faces, 8, 200);

	Brush *b = g_brSelectedBrushes.Next();
	vec3 mid = (b->mins + b->maxs) * 0.5f;
	vec3 half = glm::max((b->maxs - b->mins) * 0.5f, vec3(8));
	const float rough = std::min(half.x, std::min(half.y, half.z)) * 0.15f;	// how far a face may sink in

	static std::mt19937 rng((unsigned)time(nullptr));
	std::uniform_real_distribution<float> rnd(0.0f, 1.0f);

	CmdPlaneBrush *cmd = new CmdPlaneBrush("Make Rock");
	cmd->UseBrush(b);
	// directions spread evenly over the sphere (golden spiral), then shaken a bit
	const float golden = Q_PI * (3.0f - sqrtf(5.0f));
	for (int i = 0; i < faces; i++)
	{
		float y = 1 - 2 * (i + 0.5f) / faces;
		float r = sqrtf(std::max(0.0f, 1 - y * y));
		float a = i * golden;
		vec3 d(r * cosf(a), r * sinf(a), y);
		d += vec3(rnd(rng) - 0.5f, rnd(rng) - 0.5f, rnd(rng) - 0.5f) * 0.35f;
		d = glm::normalize(d);
		vec3 n = glm::normalize(d / half);	// the ellipsoid's normal there
		vec3 p = mid + d * half - n * (rnd(rng) * rough);
		cmd->AddPlane(n, p);
	}
	// the bounds too, so a sparse rock is still closed
	for (int ax = 0; ax < 3; ax++)
	{
		vec3 n(0);
		n[ax] = 1;
		cmd->AddPlane(n, mid + n * half);
		cmd->AddPlane(-n, mid - n * half);
	}

	g_cmdQueue.Complete(cmd);
	WndMain_UpdateWindows(W_SCENE);
}

/*
=============
Modify::MakeIcosahedron

Turns the selected brush into a geodesic sphere fitting its bounds: an icosahedron with each
triangle split in four 'detail' times (0: 20 faces, 1: 80, 2: 320, 3: 1280)
=============
*/
void Modify::MakeIcosahedron(int detail)
{
	if (!QE_SingleBrush())
	{
		Log::Warning("Must have a single brush selected.");
		return;
	}
	detail = std::clamp(detail, 0, 3);

	Brush *b = g_brSelectedBrushes.Next();
	vec3 mid = (b->mins + b->maxs) * 0.5f;
	vec3 half = glm::max((b->maxs - b->mins) * 0.5f, vec3(8));

	const float t = (1 + sqrtf(5.0f)) / 2;
	std::vector<vec3> v = {
		{-1, t, 0}, {1, t, 0}, {-1, -t, 0}, {1, -t, 0},
		{0, -1, t}, {0, 1, t}, {0, -1, -t}, {0, 1, -t},
		{t, 0, -1}, {t, 0, 1}, {-t, 0, -1}, {-t, 0, 1} };
	for (vec3 &p : v)
		p = glm::normalize(p);
	std::vector<glm::ivec3> tris = {
		{0, 11, 5}, {0, 5, 1}, {0, 1, 7}, {0, 7, 10}, {0, 10, 11},
		{1, 5, 9}, {5, 11, 4}, {11, 10, 2}, {10, 7, 6}, {7, 1, 8},
		{3, 9, 4}, {3, 4, 2}, {3, 2, 6}, {3, 6, 8}, {3, 8, 9},
		{4, 9, 5}, {2, 4, 11}, {6, 2, 10}, {8, 6, 7}, {9, 8, 1} };
	for (int s = 0; s < detail; s++)
	{
		std::map<std::pair<int, int>, int> cache;
		auto midpoint = [&](int a, int c) {
			std::pair<int, int> key(std::min(a, c), std::max(a, c));
			auto it = cache.find(key);
			if (it != cache.end())
				return it->second;
			v.push_back(glm::normalize(v[a] + v[c]));
			return cache[key] = (int)v.size() - 1;
		};
		std::vector<glm::ivec3> next;
		for (const glm::ivec3 &tr : tris)
		{
			int a = midpoint(tr.x, tr.y), bb = midpoint(tr.y, tr.z), c = midpoint(tr.z, tr.x);
			next.push_back({ tr.x, a, c });
			next.push_back({ tr.y, bb, a });
			next.push_back({ tr.z, c, bb });
			next.push_back({ a, bb, c });
		}
		tris.swap(next);
	}

	CmdPlaneBrush *cmd = new CmdPlaneBrush("Make Icosahedron");
	cmd->UseBrush(b);
	for (const glm::ivec3 &tr : tris)
	{
		vec3 p0 = mid + v[tr.x] * half, p1 = mid + v[tr.y] * half, p2 = mid + v[tr.z] * half;
		vec3 n = glm::cross(p1 - p0, p2 - p0);
		if (glm::length(n) < 0.0001f)
			continue;
		n = glm::normalize(n);
		vec3 c = (p0 + p1 + p2) / 3.0f;
		if (glm::dot(n, c - mid) < 0)
			n = -n;
		cmd->AddPlane(n, c);
	}

	g_cmdQueue.Complete(cmd);
	WndMain_UpdateWindows(W_SCENE);
}

/*
=============
Modify::AutoSkip

Puts the skip texture on every face that can't be seen from inside the map: fills the open space
from the camera and from every point entity (rooms only a teleporter leads to), as qbsp does.
A face with any of that space in front of it stays. The selected faces, else the selected brushes,
else the whole map. If the fill gets out into the void nothing changes, and the way out is shown
=============
*/
Texture *EntDrag_ToolTex(const char *name);	// WndEntity.cpp: finds it in the loaded wads or the wad folder

// the name in the skip icon's color, the rest as normal text
static void AutoSkip_Say(std::string msg)
{
	std::replace(msg.begin(), msg.end(), '\n', ' ');	// one line
	Log::PrintColor("Auto Skip:", Log::SkipColor);
	Log::Print((" " + msg + "\n").c_str());
	WndMain_Status(("Auto Skip: " + msg).c_str(), 0);
}

namespace {
bool AutoSkip_Special(const std::string &tex)
{
	std::string t = tex;
	for (char &ch : t)
		ch = (char)tolower((unsigned char)ch);
	return t.empty() || t[0] == '*' || t == "skip" || t == "clip" || t == "hint" || t == "hintskip" || t == "trigger"
		|| t.rfind("sky", 0) == 0 || t == "origin" || t == "nodraw";
}

// a brush that is solid world in the compiled map, so it seals and hides what is behind it. not doors
// and such, liquids, see-through ones, or brushes made only of clip, skip, hint, trigger
bool AutoSkip_Solid(Brush *b)
{
	if (b->owner->IsPoint())
		return false;
	if (!b->owner->IsWorld())
	{	// func_group and func_detail brushes are part of the world when compiled
		std::string cn = b->owner->GetEntClass()->name;
		for (char &ch : cn)
			ch = (char)tolower((unsigned char)ch);
		if (cn != "func_group" && cn != "func_detail" && cn != "func_detail_wall")
			return false;	// (func_detail_fence and _illusionary are see-through)
	}
	bool solid = false;
	for (Face *f = b->faces; f; f = f->fnext)
	{
		const std::string &t = f->texdef.Name();
		if (!t.empty() && (t[0] == '*' || t[0] == '{'))
			return false;
		solid |= !AutoSkip_Special(t) || !_strnicmp(t.c_str(), "sky", 3);
	}
	return solid;
}
}

void Modify::AutoSkip()
{
	const bool someFaces = Selection::NumFaces() > 0, someBrushes = !someFaces && Selection::HasBrushes();
	HCURSOR oldCursor = SetCursor(LoadCursor(NULL, IDC_WAIT));

	// the solid brushes, hidden ones and those outside the region too: they are in the map all the same
	SkipFill fill;
	std::vector<std::pair<Face*, int>> check;	// the faces to look at, their brush's number in the fill
	for (Brush *list : { &g_map.brActive, &g_brSelectedBrushes, &g_map.brRegioned })
		for (Brush *b = list->Next(); b != list; b = b->Next())
		{
			if (!AutoSkip_Solid(b))
				continue;
			std::vector<dvec3> normals;
			std::vector<double> dists;
			for (Face *f = b->faces; f; f = f->fnext)
			{
				normals.push_back(f->plane.normal);
				dists.push_back(f->plane.dist);
			}
			const int num = fill.AddBrush(normals, dists);
			if (num < 0 || list == &g_map.brRegioned || (list == &g_map.brActive && (someBrushes || b->IsFiltered())))
				continue;
			for (Face *f = b->faces; f; f = f->fnext)
				if (f->HasWinding() && !AutoSkip_Special(f->texdef.Name()) && (!someFaces || Selection::IsFaceSelected(f)))
					check.push_back({ f, num });
		}
	if (check.empty())
	{
		SetCursor(oldCursor);
		AutoSkip_Say(someFaces || someBrushes ? "no solid world faces in the selection" : "no solid world faces in the map");
		return;
	}
	fill.Build();

	const dvec3 cam = g_vCamera.GetOrigin();
	std::vector<dvec3> line;
	SkipFill::result_t res = fill.Flood(cam, &line);
	bool inside = false;	// some entity is in a sealed room
	std::string problem;
	for (Entity *e = g_map.entities.Next(); e != &g_map.entities && problem.empty() && res != SkipFill::INSOLID; e = e->Next())
	{
		if (!e->IsPoint() || e->GetEntClass()->name == Notes::ClassName)
			continue;
		const dvec3 org = e->GetOrigin();
		std::vector<dvec3> way;
		const SkipFill::result_t r = fill.Flood(org, &way);
		inside |= r == SkipFill::SEALED;
		if (r == SkipFill::LEAK && org != dvec3(0))	// (the compilers ignore entities at 0 0 0 too)
		{
			if (res != SkipFill::LEAK)
				line = way;
			char at[96];
			sprintf(at, " at %g %g %g", org.x, org.y, org.z);
			problem = e->GetEntClass()->name + at + " is outside the map, or in a room with a leak.\nThe red line shows the way out.";
		}
	}
	if (res == SkipFill::INSOLID)
		problem = "The camera is inside a brush. Move it into the open space of a room.";
	else if (res == SkipFill::LEAK && problem.empty() && inside)
	{	// the rooms are fine, it's only the camera
		problem = "The camera is outside the map. Move it into a room.";
		line.clear();
	}
	else if (res == SkipFill::LEAK)
		problem = "The map has a leak, or the camera is outside it.\nThe red line shows the way out from the camera.";
	if (!problem.empty())
	{
		SetCursor(oldCursor);
		Pointfile_Show(line);
		AutoSkip_Say("nothing was changed. " + problem);
		Theme::Message(g_hwndMain, ("Nothing was changed.\n\n" + problem).c_str(), "Slipgate: Auto Skip", MB_OK | MB_ICONINFORMATION);
		return;
	}
	Pointfile_Show({});	// fixed since the last try

	std::vector<Face*> hidden;
	for (const auto &c : check)
		if (!fill.FaceReached(c.second, c.first->plane.normal, c.first->plane.dist))
			hidden.push_back(c.first);
	SetCursor(oldCursor);
	const std::string where = someFaces ? "selected faces" : someBrushes ? "faces of the selected brushes" : "faces of the map";
	if (hidden.empty())
	{
		AutoSkip_Say("nothing to do, the " + where + " can all be seen from inside");
		return;
	}
	Texture *t = EntDrag_ToolTex("skip");
	if (!t)
	{
		Theme::Message(g_hwndMain, "Nothing was changed.\n\nThere is no \"skip\" texture in the loaded wads or the wad folder.", "Slipgate: Auto Skip", MB_OK | MB_ICONINFORMATION);
		return;
	}
	CmdTextureApply *cmd = new CmdTextureApply();
	cmd->UseFaces(hidden);	// keeps the old state for undo
	for (Face *f : hidden)
	{
		const std::string before = f->texdef.Name();
		f->texdef.Set(t);	// only the name: alignment stays
		f->texdef.SetBefore(before);	// Convert To > skip can put it back
	}
	g_cmdQueue.Complete(cmd);
	AutoSkip_Say(std::to_string(hidden.size()) + " of " + std::to_string(check.size()) + " " + where + " set to skip");
	WndMain_UpdateWindows(W_SCENE | W_TEXTURE | W_SURF);
}

/*
===============
Convert To

tool textures and func_detail / func_group on the selection, and back again: the
Convert To submenus and a right click on the toolbar's filter icons. Each one is
a toggle: when all of the selection has it already, it goes back to normal
===============
*/
static void Convert_Say(const std::string &msg)
{
	Log::Print((msg + "\n").c_str());
	WndMain_Status(msg.c_str(), 0);
}

static bool Convert_IsToolTex(const std::string &name)
{
	return !_stricmp(name.c_str(), "trigger") || !_stricmp(name.c_str(), "clip") || !_stricmp(name.c_str(), "hint") || !_stricmp(name.c_str(), "skip");
}

// the selected faces, else all faces of the selected brushes (no point entities)
static std::vector<Face*> Convert_Faces()
{
	if (Selection::NumFaces())
		return Selection::faces;
	std::vector<Face*> faces;
	for (Brush *b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = b->Next())
		if (!b->owner->IsPoint())
			for (Face *f = b->faces; f; f = f->fnext)
				faces.push_back(f);
	return faces;
}

static std::vector<Brush*> Convert_Brushes()
{
	std::vector<Brush*> brushes;
	for (Brush *b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = b->Next())
		if (!b->owner->IsPoint())	// point entities in the selection stay what they are
			brushes.push_back(b);
	return brushes;
}

static bool Convert_AllTexture(const std::vector<Face*> &faces, const char *name)
{
	for (Face *f : faces)
		if (_stricmp(f->texdef.Name().c_str(), name))
			return false;
	return !faces.empty();
}

static bool Convert_AllEntity(const std::vector<Brush*> &brushes, const char *classname)
{
	for (Brush *b : brushes)
		if (b->owner->GetKeyValue("classname") != classname)
			return false;
	return !brushes.empty();
}

// for the menus: greyed without a fitting selection, checked when all of it has it already
void Modify::UpdateConvertMenu(HMENU menu)
{
	static const struct { int id; const char *name; } items[] = {
		{ ID_CONVERT_TRIGGER, "trigger" }, { ID_CONVERT_CLIP, "clip" }, { ID_CONVERT_HINT, "hint" }, { ID_CONVERT_SKIP, "skip" },
		{ ID_CONVERT_DETAIL, "func_detail" }, { ID_CONVERT_GROUP, "func_group" } };
	const std::vector<Face*> faces = Convert_Faces();
	const std::vector<Brush*> brushes = Convert_Brushes();
	for (const auto &it : items)
	{
		const bool ent = it.id == ID_CONVERT_DETAIL || it.id == ID_CONVERT_GROUP;
		const bool has = ent ? Convert_AllEntity(brushes, it.name) : Convert_AllTexture(faces, it.name);
		EnableMenuItem(menu, it.id, (ent ? brushes.empty() : faces.empty()) ? MF_GRAYED : MF_ENABLED);
		CheckMenuItem(menu, it.id, has ? MF_CHECKED : MF_UNCHECKED);
	}
	const bool world = Convert_AllEntity(brushes, "worldspawn");	// not a toggle: greyed when there is nothing to change
	EnableMenuItem(menu, ID_CONVERT_WORLD, brushes.empty() || world ? MF_GRAYED : MF_ENABLED);
	CheckMenuItem(menu, ID_CONVERT_WORLD, world ? MF_CHECKED : MF_UNCHECKED);
}

// back to the textures the faces had, or the current texture where that isn't known (after loading a map)
static void Convert_TextureBack(std::vector<Face*> &faces, const std::string &tex)
{
	const std::string current = g_qeglobals.d_workTexDef.Name();
	const bool currentOk = !AutoSkip_Special(current) && current != "none" && current[0] != '#';
	bool usedCurrent = false;
	for (Face *f : faces)
		usedCurrent = usedCurrent || f->texdef.Before().empty();
	if (usedCurrent && !currentOk)
	{
		Convert_Say("The texture from before " + tex + " isn't known: pick a normal texture in the browser, then try again");
		return;
	}
	CmdTextureApply *cmd = new CmdTextureApply();
	cmd->UseFaces(faces);	// keeps the old state for undo
	for (Face *f : faces)
	{
		const std::string back = f->texdef.Before().empty() ? current : f->texdef.Before();
		f->texdef.Set(back);	// only the name: alignment stays
	}
	g_cmdQueue.Complete(cmd);
	Convert_Say(usedCurrent ? "Changed from " + tex + " to the current texture, " + current : "Changed from " + tex + " back to the texture before");
	WndMain_UpdateWindows(W_SCENE | W_TEXTURE | W_SURF);
}

void Modify::ConvertTexture(const char *name)
{
	const std::string tex = name;
	std::vector<Face*> faces = Convert_Faces();
	if (faces.empty())
	{
		Convert_Say("Select faces or brushes first to give them the " + tex + " texture");
		return;
	}
	if (Convert_AllTexture(faces, name))
	{
		Convert_TextureBack(faces, tex);
		return;
	}
	Texture *t = EntDrag_ToolTex(name);
	if (!t)
	{
		Convert_Say("No \"" + tex + "\" texture in the loaded wads or the wad folder");
		return;
	}
	CmdTextureApply *cmd = new CmdTextureApply();
	cmd->UseFaces(faces);	// keeps the old state for undo
	for (Face *f : faces)
	{	// from one tool texture to another keeps the normal texture under it
		const std::string before = Convert_IsToolTex(f->texdef.Name()) ? f->texdef.Before() : f->texdef.Name();
		f->texdef.Set(t);	// only the name: alignment stays
		f->texdef.SetBefore(before);
	}
	g_cmdQueue.Complete(cmd);

	std::string msg = "Selected " + std::string(Selection::NumFaces() ? "faces" : "brushes") + " set to " + tex;
	if (g_cfgUI.ViewFilter & t->showflags & (BFL_CLIP | BFL_HINT | BFL_SKIP))
		msg += " (hidden now, click the toolbar's " + tex + " icon to show it)";
	Convert_Say(msg);
	WndMain_UpdateWindows(W_SCENE | W_TEXTURE | W_SURF);
}

void Modify::ConvertEntity(const char *classname)
{
	const std::string cls = classname;
	const std::vector<Brush*> brushes = Convert_Brushes();
	if (brushes.empty())
	{
		Convert_Say("Select brushes first to make them a " + cls);
		return;
	}
	std::string msg = std::to_string(brushes.size()) + (brushes.size() == 1 ? " brush" : " brushes");
	const bool toWorld = cls == "worldspawn", already = Convert_AllEntity(brushes, classname);
	if (toWorld && already)
	{
		Convert_Say("The selected brushes are already worldspawn");
		return;
	}
	if (toWorld || already)
	{	// back to normal world brushes. an entity that loses its last brush goes, keys and all
		CmdReparentBrush *cmd = new CmdReparentBrush();
		cmd->Destination(g_map.world);
		for (Brush *b : brushes)
			cmd->AddBrush(b);
		g_cmdQueue.Complete(cmd);
		msg += toWorld ? " made worldspawn" : " changed from " + cls + " back to normal";
	}
	else
	{
		CmdCreateBrushEntity *cmd = new CmdCreateBrushEntity(cls);
		for (Brush *b : brushes)
			cmd->AddBrush(b);
		g_cmdQueue.Complete(cmd);
		msg += " made " + cls;
		if (cls == "func_detail" && (g_cfgUI.ViewFilter & EFL_DETAIL))
			msg += " (hidden now, click the toolbar's func_detail icon to show it)";
	}
	Convert_Say(msg);
	WndMain_UpdateWindows(W_SCENE | W_ENTITY);
}
