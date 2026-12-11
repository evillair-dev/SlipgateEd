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
#include "CmdTranslate.h"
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

	float dist = g_cfgEditor.CloneDist > 0 ? (float)g_cfgEditor.CloneDist : 32.0f;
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
	CmdSnapToGrid(int gridIn, int* snappedOut, int* failedOut) : Command("Snap to Grid"),
		grid(gridIn > 0 ? gridIn : 1), pSnapped(snappedOut), pFailed(failedOut) {}
	void UseBrush(Brush* b) { brushes.push_back(b); state = LIVE; }
private:
	int *pSnapped, *pFailed;	// reported back to the caller during Do only (the queue may delete a no-op command)
	int snapped = 0, failed = 0;
	CmdBrushMod cmdBM;
	std::vector<Brush*> brushes;
	int grid;

	bool SnapFace(Face* f)	// returns true if the plane changed
	{
		Winding& w = f->GetWinding();
		int n = w.Count();
		if (n < 3)
			return false;

		std::vector<vec3> sp(n);
		for (int i = 0; i < n; i++)
			sp[i] = glm::round(w[i]->point / (float)grid) * (float)grid;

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
		if (bi < 0 || best < 0.5)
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
		Log::Print(_S("Snapped %i brushes to grid %i\n") << snapped << g_qeglobals.d_nGridSize);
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

	CmdPaste *cmd = new CmdPaste(out.str());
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

	CmdPaste *cmd = new CmdPaste(out.str());
	cmd->name = "Insert Jumppad";
	g_cmdQueue.Complete(cmd);
	WndMain_UpdateWindows(W_SCENE | W_ENTITY | W_TEXTURE);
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

