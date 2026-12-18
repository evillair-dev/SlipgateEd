//==============================
//	ManipTool.cpp
//==============================

#include "pre.h"
#include "qe3.h"
#include "ManipTool.h"
#include "map.h"
#include "select.h"
#include "winding.h"
#include "modify.h"

#include "ZView.h"
#include "ZViewRenderer.h"
#include "WndZChecker.h"

#include "CameraView.h"
#include "CameraRenderer.h"
#include "WndCamera.h"

#include "GridView.h"
#include "GridViewRenderer.h"
#include "WndGrid.h"

#include "CmdGeoMod.h"
#include "CmdClone.h"
#include "CmdCompound.h"
#include "CmdPlaneShift.h"
#include "CmdTranslate.h"
#include "CmdAddRemove.h"
#include "Transform.h"

bool ManipTool::swallowAltMenu = false;

ManipTool::ManipTool() :
	state(MT_OFF), cloneReady(false),
	brDragNew(nullptr), cmdPS(nullptr), cmdTr(nullptr), cmdGM(nullptr), cmdCmpClone(nullptr),
	lastNudge(nullptr), lastNudgeTime(0),
	Tool("Manipulate", false)	// not modal
{
	inst = this;
}

ManipTool::~ManipTool()
{
}

// ----------------------------------------------------------------

bool ManipTool::Input3D(UINT uMsg, WPARAM wParam, LPARAM lParam, CameraView &v, WndCamera &vWnd)
{
	int keys = wParam;
	int mx, my;
	mouseContext_t mc;

	// new brush: Esc or right click cancels; once the base is down, the mouse sets
	// the depth and a click places it
	if (state == MT_NEW && new3D)
	{
		if (uMsg == WM_RBUTTONDOWN || (uMsg == WM_KEYDOWN && wParam == VK_ESCAPE))
		{
			NewCancel3D(vWnd);
			swallowRUp = (uMsg == WM_RBUTTONDOWN);
			return true;
		}
		if (newHeightMode)
		{
			switch (uMsg)
			{
			case WM_MOUSEMOVE:
				vWnd.GetMsgXY(lParam, mx, my);
				NewMove3D(v.GetMouseContext(mx, my));
				WndMain_UpdateWindows(W_SCENE);
				return true;
			case WM_LBUTTONDOWN:
				DragFinish();
				ReleaseCapture();
				hot = false;
				WndMain_UpdateWindows(W_SCENE);
				return true;
			case WM_LBUTTONUP:
			case WM_LBUTTONDBLCLK:
				return true;
			}
			return true;	// nothing else while placing
		}
	}
	if (swallowRUp && uMsg == WM_RBUTTONUP)
	{	// the release of the right click that cancelled a new brush
		swallowRUp = false;
		return true;
	}
	if (GizmoInput3D(uMsg, wParam, lParam, v, vWnd))
		return true;

	if (Input(uMsg, wParam, lParam))
		return true;

	switch (uMsg)
	{
	case WM_COMMAND:
		if (hot) return true;
		switch (LOWORD(wParam)) {
		case ID_NUDGE_UP:
		case ID_NUDGE_DOWN:
		case ID_NUDGE_LEFT:
		case ID_NUDGE_RIGHT:
			vWnd.GetMsgXY(lParam, mx, my);
			mc = v.GetMouseContext(mx, my);
			Nudge(LOWORD(wParam), mc.right, mc.up);
			WndMain_UpdateWindows(W_SCENE);
			return true;
		default:
			return false;
		}
	case WM_LBUTTONDOWN:
		if (ShiftDown())
			return false;
		if (AltDown())
		{
			// Alt+drag on the selection moves it vertically
			vWnd.GetMsgXY(lParam, mx, my);
			mc = v.GetMouseContext(mx, my);
			if (CtrlDown() || Tool::ModalTool() ||
				!Selection::TestRay(mc.org, mc.ray, SF_SELECTED_ONLY | SF_CAMERA).selected)
				return false;
			swallowAltMenu = true;
			altClick = true;
		}
		else
		{
			swallowAltMenu = false;
			altClick = false;
		}
		SetCapture(vWnd.wHwnd);
		hot = true;
		pending = true;
		vWnd.GetMsgXY(lParam, downX, downY);
		return true;
	case WM_MOUSEMOVE:
		if (keys & MK_LBUTTON)
		{
			vec3 pt;
			vWnd.GetMsgXY(lParam, mx, my);
			if (pending)
			{
				if (!PastDragThreshold(mx, my))
					return true;
				pending = false;
				mc = v.GetMouseContext(downX, downY);
				DragStart3D(mc);

				drag3D = (state == MT_TRANSLATE || state == MT_CLONE);
				if (drag3D)
				{
					// grab the selection where it was clicked, if it was
					trace_t t = Selection::TestRay(mc.org, mc.ray, SF_SELECTED_ONLY | SF_CAMERA);
					ptDown = t.selected ? mc.org + mc.ray * t.dist : Selection::GetMid();
					dragVertical = false;
					dragTotal = vec3(0);
					dragBase = vec3(0);
					dragAnchored = DragPlaneHit(mc, false, dragHit);
				}
			}
			mc = v.GetMouseContext(mx, my);
			if (state == MT_NEW && new3D)
				NewMove3D(mc);
			else if (drag3D)
				DragMove3D(mc);
			else
			{
				mousePlane.TestRay(mc.org, mc.ray, pt);
				DragMove(mc, pt);
			}

			WndMain_UpdateWindows(W_SCENE);
			return true;
		}
		return false;
	case WM_LBUTTONUP:
		if (!hot) return false;

		if (!pending && state == MT_NEW && new3D && brDragNew)
		{	// base drawn: keep the capture, the mouse now sets the depth until the next click
			vWnd.GetMsgXY(lParam, mx, my);
			newHeightMode = true;
			newHeightStart = newHeight;
			newGrabbed = NewHeightHit(v.GetMouseContext(mx, my), newHeightGrab);
			return true;
		}
		if (pending)
		{
			pending = false;
			mc = v.GetMouseContext(downX, downY);
			if (!altClick)	// a plain Alt+click leaves the selection alone
				ClickSelect(mc.org, mc.ray, SF_CAMERA);
		}
		else
			DragFinish();
		drag3D = false;

		WndMain_UpdateWindows(W_SCENE);
		if (!(keys & (MK_LBUTTON | MK_RBUTTON | MK_MBUTTON)))
			ReleaseCapture();
		hot = false;
		return true;
	}
	return hot;
}

bool ManipTool::Input2D(UINT uMsg, WPARAM wParam, LPARAM lParam, GridView &v, WndGrid &vWnd)
{
	if (GizmoInput2D(uMsg, wParam, lParam, v, vWnd))
		return true;
	if (Input(uMsg, wParam, lParam))
		return true;

	int keys = wParam;
	int x, y, mx, my;
	mouseContext_t mc;

	switch (uMsg)
	{
	case WM_COMMAND:
		if (hot) return true;
		switch (LOWORD(wParam)) {
		case ID_NUDGE_UP:
		case ID_NUDGE_DOWN:
		case ID_NUDGE_LEFT:
		case ID_NUDGE_RIGHT:
			mc = v.GetMouseContext(0,0);
			Nudge(LOWORD(wParam), mc.right, mc.up);
			WndMain_UpdateWindows(W_SCENE | W_ENTITY);
			return true;
		default:
			return false;
		}
	case WM_LBUTTONDOWN:
		if (ShiftDown() || (!CtrlDown() && AltDown()))
			return false;
		SetCapture(vWnd.wHwnd);
		hot = true;

		vWnd.GetMsgXY(lParam, downX, downY);
		if (CtrlDown() && AltDown())
		{
			// teleport happens on the press itself
			pending = false;
			mc = v.GetMouseContext(downX, downY);
			DragStart2D(mc, v.GetAxis());
		}
		else
			pending = true;
		WndMain_UpdateWindows(W_SCENE | W_ENTITY);
		return true;

	case WM_MOUSEMOVE:
		if (keys & MK_LBUTTON)
		{
			//assert(hot);	// happens after a context menu click
			vWnd.GetMsgXY(lParam, mx, my);
			if (pending)
			{
				if (!PastDragThreshold(mx, my))
					return true;
				pending = false;
				mc = v.GetMouseContext(downX, downY);
				DragStart2D(mc, v.GetAxis());
			}
			v.ScreenToWorld(mx, my, x, y);
			mc = v.GetMouseContext(mx, my);
			DragMove(mc, mc.org);
			WndMain_UpdateWindows(W_SCENE | W_ENTITY);
			return true;
		}
		return false;

	case WM_LBUTTONUP:
		if (!hot) return false;
		if (pending)
		{
			pending = false;
			vec3 rayOrg, rayDir;
			v.ScreenToWorld(downX, downY, rayOrg);
			rayOrg[v.GetAxis()] = g_cfgEditor.MapSize / 2;
			rayDir[v.GetAxis()] = -1;
			ClickSelect(rayOrg, rayDir, SF_ENTITIES_FIRST);
		}
		else
			DragFinish();

		WndMain_UpdateWindows(W_SCENE);
		if (!(keys & (MK_LBUTTON | MK_RBUTTON | MK_MBUTTON)))
			ReleaseCapture();
		hot = false;
		return true;
	}
	return hot;
}

bool ManipTool::Input1D(UINT uMsg, WPARAM wParam, LPARAM lParam, ZView &v, WndZChecker &vWnd)
{
	if (Input(uMsg, wParam, lParam))
		return true;

	int keys = wParam;
	int mx, my;
	mouseContext_t mc;

	switch (uMsg)
	{
	case WM_COMMAND:
		if (hot) return true;
		switch (LOWORD(wParam)) {
		case ID_NUDGE_UP:
		case ID_NUDGE_DOWN:
		//case ID_NUDGE_LEFT:
		//case ID_NUDGE_RIGHT:
			Nudge(LOWORD(wParam), vec3(0,0,0), vec3(0,0,1));
			WndMain_UpdateWindows(W_SCENE);
			return true;
		default:
			return false;
		}
	case WM_LBUTTONDOWN:
		if (ShiftDown() || CtrlDown() || AltDown())
			return false;
		SetCapture(vWnd.wHwnd);
		hot = true;

		// do stuff
		vWnd.GetMsgXY(lParam, mx, my);
		mc = v.GetMouseContext(mx, my);
		DragStart1D(mc);

		WndMain_UpdateWindows(W_SCENE);
		return true;
	case WM_MOUSEMOVE:
		if (keys & MK_LBUTTON)
		{
			vWnd.GetMsgXY(lParam, mx, my);
			mc = v.GetMouseContext(mx, my);
			DragMove(mc, mc.org);

			WndMain_UpdateWindows(W_SCENE);
			return true;
		}
		return false;
	case WM_LBUTTONUP:
		if (!hot) return false;

		// do stuff
		vWnd.GetMsgXY(lParam, mx, my);
		mc = v.GetMouseContext(mx, my);
		DragFinish();

		WndMain_UpdateWindows(W_SCENE);
		if (!(keys & (MK_LBUTTON | MK_RBUTTON | MK_MBUTTON)))
			ReleaseCapture();
		hot = false;
		return true;
	}
	return hot;
}

bool ManipTool::Input(UINT uMsg, WPARAM wParam, LPARAM lParam)
{
	if (uMsg == WM_COMMAND)
	{
		if (hot) return false;
		int what = LOWORD(wParam);
		if (what == ID_SELECTION_CLONE)
		{
			Modify::Clone();
			return true;
		}
		if (what == ID_SELECTION_FLIPVIEW || what == ID_SELECTION_ROTATEVIEW)
		{
			POINT pt;
			GetCursorPos(&pt);
			HWND wnd = WndMain_WindowForPoint(pt);
			if (wnd == g_hwndCamera)
			{
				if (what == ID_SELECTION_FLIPVIEW)
					Flip3D(g_vCamera);
				else
					Rotate3D(g_vCamera);
				g_wndCamera->Focus();
			}
			else for (int i = 0; i < 4; i++)
			{
				if (wnd == g_hwndGrid[i])
				{
					if (what == ID_SELECTION_FLIPVIEW)
						Flip2D(g_vGrid[i]);
					else
						Rotate2D(g_vGrid[i]);
					g_wndGrid[i]->Focus();
					break;
				}
			}
			return true;
		}
		return false;
	}
	if (uMsg == WM_KEYUP)
	{
		if (wParam == VK_SPACE)
		{
			return true;
		}
		return false;
	}
	if (state != MT_OFF) return false;

	if (uMsg == WM_KEYDOWN)
	{
		if (wParam == VK_SPACE)
		{
			PostMessage(g_hwndMain, WM_COMMAND, ID_SELECTION_CLONE, 0);
			return true;
		}
		return false;
	}


	return false;
}

// ----------------------------------------------------------------

// plain click selects only what was clicked, Ctrl+click adds or removes
void ManipTool::ClickSelect(const vec3 org, const vec3 ray, int flags)
{
	if (Tool::ModalTool())
		return;
	Selection::DeselectAllFaces();
	if (!CtrlDown())
		Selection::DeselectAll();
	Selection::Ray(org, ray, flags);
	WndMain_UpdateWindows(W_SCENE | W_ENTITY);
}

void ManipTool::SelectionChanged()
{
	lastNudge = nullptr;
	lastNudgeTime = 0;
}

// ----------------------------------------------------------------

void ManipTool::Flip3D(CameraView& v)
{
	if (CtrlDown())	// forward/back
		Transform_FlipAxis(CrossProduct(v.GetPlanarUp(), v.GetPlanarRight()));
	else if (ShiftDown())	// up/down
		Transform_FlipAxis(v.GetPlanarUp());
	else	// left/right
		Transform_FlipAxis(v.GetPlanarRight());
}

void ManipTool::Flip2D(GridView& v)
{
	if (CtrlDown()) Transform_FlipAxis(v.GetAxis());	// forward/back
	else if (ShiftDown()) Transform_FlipAxis(v.DimV());	// up/down
	else Transform_FlipAxis(v.DimU());	// left/right
}

// R in the 3D view always turns around Z: the look axis tipped brushes onto their side
void ManipTool::Rotate3D(CameraView &v)
{
	(void)v;
	Transform_RotateAxis(2, WndMain_RotForModifiers(), false);
}

void ManipTool::Rotate2D(GridView& v)
{
	Transform_RotateAxis(v.GetAxis(), WndMain_RotForModifiers(), false);
}

// ----------------------------------------------------------------

void ManipTool::DragStart1D(const mouseContext_t &mc)
{
	if (Selection::IsEmpty())
		return;

	ptDown = mc.org;

	std::vector<Face*> fSides, fSidesTest;
	Brush* b;

	// faces selected: always go for a plane drag
	if (Selection::NumFaces())
	{
		fSides = Selection::faces;
	}
	else
	{
		if (!Selection::OnlyBrushEntities())
		{
			SetupTranslate();
			return;
		}
		vec3 ray;
		for (b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = b->Next())
		{
			if (b->IsFiltered())
				continue;

			// check select hit first
			if (mc.org.z < b->maxs.z && mc.org.z > b->mins.z) // select by bounds because that's the outline the user sees
			{
				SetupTranslate();
				return;
			}

			for (Face *f = b->faces; f; f = f->fnext)
			{
				if (f->TestSideSelectAxis(mc.org, GRID_XY))
					fSidesTest.push_back(f);
			}
		}

		if (fSidesTest.empty())
			return;		// is this even possible

		// match backfaces to sliding front faces, so brush contacts move with their planes
		for (Brush* b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = b->Next())
		{
			for (Face *f = b->faces; f; f = f->fnext)
			{
				for (auto fsIt = fSidesTest.begin(); fsIt != fSidesTest.end(); ++fsIt)
				{
					if (f->plane.EqualTo(&(*fsIt)->plane, SIDE_ON)) // match front faces too
						fSides.push_back(f);
				}
			}
		}
	}

	if (fSides.empty())
		return;

	state = MT_PLANESHIFT;
	cmdPS = new CmdPlaneShift();
	cmdPS->SetFaces(fSides);
}

void ManipTool::DragStart2D(const mouseContext_t &mc, int vDim)
{
	// no selection: in 2D view, start dragging new brush
	if (Selection::IsEmpty())
	{
		// set state but don't make a new brush until a significant enough mouse move has happened
		ptDown = pointOnGrid(mc.org);
		ptDown[vDim] = 0;
		state = MT_NEW;
		return;
	}

	if (Selection::HasBrushes())
	{
		// ctrl-alt-click to start a translate with an offset, for 'teleporting' the selection
		if (CtrlDown() && AltDown())
		{
			vec3 ptDelta;
			ptDown = Selection::GetMid();
			ptDown[vDim] = mc.org[vDim];
			ptDelta = pointOnGrid(mc.org) - ptDown;

			SetupTranslate();
			StartTranslate();
			cmdTr->Translate(ptDelta);
			return;
		}

		ptDown = mc.org;

		if (!Selection::OnlyBrushEntities())
		{
			SetupTranslate();
			return;
		}
		// translate if click hit the selection, side-detect for auto plane drag otherwise
		trace_t t = Selection::TestRay(mc.org, mc.ray, SF_SELECTED_ONLY);	
			std::vector<Face*> fSides;
			if (CtrlDown())
			{
				if (t.selected)
					fSides.push_back(t.face);
				else
					SideSelectShearFaces(mc.org, mc.ray, fSides);
				StartQuickShear(fSides);
			}
			else
			{
				if (t.selected)
				{
					SetupTranslate();
					return;
				}
				else
				{
					SideSelectFaces(mc.org, mc.ray, fSides);
					StartPlaneShift(fSides);
				}
			}
			return;
	}
	else if (Selection::NumFaces())
	{
		ptDown = mc.org;
		if (CtrlDown())
			//StartQuickShear(Selection::faces);
			return;	// can't shear w/selected faces because CmdGeoMod replaces face pointers,
					// which would have to nuke the selection annoyingly
		else
			StartPlaneShift(Selection::faces);
	}
}

void ManipTool::DragStart3D(const mouseContext_t &mc)
{
	vec3 mpN = CrossProduct(mc.right, mc.up);
	mousePlane.normal = mpN;

	trace_t t;

	// nothing selected: drag out a new brush, like in the 2D views
	if (Selection::IsEmpty() && !AltDown())
	{
		NewStart3D(mc);
		return;
	}

	// brushes selected: translate if click hit the selection, shear if ctrl-click, side-detect for auto plane drag otherwise
	if (Selection::HasBrushes())
	{
		if (!Selection::OnlyBrushEntities())
		{
			mousePlane.dist = DotProduct(Selection::GetMid(), mpN);
			mousePlane.TestRay(mc.org, mc.ray, ptDown);
			SetupTranslate();
			return;
		}
		std::vector<Face*> fSides;
		t = Selection::TestRay(mc.org, mc.ray, SF_SELECTED_ONLY | SF_CAMERA);
		if (t.selected)
		{
			// we'll trace future mouse events against an implied plane centered on where we hit
			// the selection, so it feels like we're dragging the selection by the point we 'grabbed'
			ptDown = mc.org + mc.ray * t.dist;
			mousePlane.dist = DotProduct(ptDown, mpN);

			if (CtrlDown())
			{
				FrontSelectShearFaces(t.face, fSides);
				StartQuickShear(fSides);
			}
			else
				SetupTranslate();
		}
		else
		{
			mousePlane.dist = DotProduct(Selection::GetMid(), mpN);
			mousePlane.TestRay(mc.org, mc.ray, ptDown);

			if (CtrlDown())
			{
				SideSelectShearFaces(mc.org, mc.ray, fSides);
				StartQuickShear(fSides);
			}
			else
			{
				SideSelectFaces(mc.org, mc.ray, fSides);
				StartPlaneShift(fSides);
			}
		}
		return;
	}
	else if (Selection::NumFaces())
	{
		// faces selected: always go for a plane drag
		t = Selection::TestRay(mc.org, mc.ray, SF_FACES | SF_CAMERA);
		if (t.face && Selection::IsFaceSelected(t.face))
		{
			ptDown = mc.org + mc.ray * t.dist;
			mousePlane.dist = DotProduct(ptDown, mpN);
		}
		else
		{
			mousePlane.dist = DotProduct(Selection::GetMid(), mpN);
			mousePlane.TestRay(mc.org, mc.ray, ptDown);
		}
		if (CtrlDown())
			//StartQuickShear(Selection::faces);
			return;	// can't shear w/selected faces because CmdGeoMod replaces face pointers,
					// which would have to nuke the selection annoyingly
					// user can go into face component mode if they want this
		else
			StartPlaneShift(Selection::faces);
	}
}

/*
================
ManipTool::NewStart3D

drag on a surface to draw the footprint, flat on it, snapped to the grid; the
brush stands out of the surface along its normal. Over empty space the floor of
the work zone is used. Let go and the mouse sets the depth, starting at the work
zone's (as in the 2D views); click again to place it. Esc or right click cancels.
================
*/
bool ManipTool::NewStart3D(const mouseContext_t &mc)
{
	vec3 ray = glm::normalize(mc.ray);
	vec3 hit;
	trace_t t = Selection::TestRay(mc.org, ray, SF_CAMERA | SF_NOFIXEDSIZE);
	if (t.brush && t.face)
	{
		dvec3 n = t.face->plane.normal;
		newAxis = 0;
		for (int i = 1; i < 3; i++)
			if (fabs(n[i]) > fabs(n[newAxis]))
				newAxis = i;
		newSign = n[newAxis] > 0 ? 1 : -1;
		hit = mc.org + ray * t.dist;
		newBase = hit[newAxis];
		float snapped = (float)qround(newBase, g_qeglobals.d_nGridSize);
		if (fabs(newBase - snapped) < 0.05f)
			newBase = snapped;
	}
	else
	{	// empty space: the floor of the work zone
		newAxis = 2;
		newSign = 1;
		newBase = g_qeglobals.d_v3WorkMin[2];
		if (fabs(ray.z) < 0.02f)
			return false;
		float d = (newBase - mc.org.z) / ray.z;
		if (d <= 0 || d > 8192)
			return false;
		hit = mc.org + ray * d;
	}

	float depth = g_qeglobals.d_v3WorkMax[newAxis] - g_qeglobals.d_v3WorkMin[newAxis];
	newHeight = depth >= 1 ? depth : (float)g_qeglobals.d_nGridSize;

	ptDown = pointOnGrid(hit);
	ptDown[newAxis] = newBase;
	newCorner = ptDown;
	newHeightMode = false;
	new3D = true;
	state = MT_NEW;
	return true;
}

// where the mouse ray meets the plane that holds the push-out direction and faces the camera
bool ManipTool::NewHeightHit(const mouseContext_t &mc, vec3 &hit)
{
	vec3 axis(0);
	axis[newAxis] = 1;
	vec3 center = (ptDown + newCorner) * 0.5f;
	vec3 normal = mc.org - center;
	normal -= axis * glm::dot(normal, axis);
	if (glm::length(normal) < 0.001f)
		return false;	// looking straight down the push-out direction
	normal = glm::normalize(normal);
	vec3 ray = glm::normalize(mc.ray);
	float facing = glm::dot(ray, normal);
	if (fabs(facing) < 0.02f)
		return false;
	float d = glm::dot(center - mc.org, normal) / facing;
	if (d <= 0 || d > 8192)
		return false;
	hit = mc.org + ray * d;
	return true;
}

void ManipTool::NewCancel3D(WndCamera &vWnd)
{
	delete brDragNew;
	brDragNew = nullptr;
	state = MT_OFF;
	new3D = newHeightMode = newGrabbed = false;
	pending = false;
	if (GetCapture() == vWnd.wHwnd)
		ReleaseCapture();
	hot = false;
	WndMain_UpdateWindows(W_SCENE);
}

void ManipTool::NewMove3D(const mouseContext_t &mc)
{
	if (newHeightMode)
	{
		vec3 hit;
		if (!newGrabbed)
		{	// the depth plane was edge on when the base was let go
			newGrabbed = NewHeightHit(mc, newHeightGrab);
			return;
		}
		if (NewHeightHit(mc, hit))
		{
			float grid = (float)g_qeglobals.d_nGridSize;
			float h = newHeightStart + (hit[newAxis] - newHeightGrab[newAxis]) * newSign;
			newHeight = (std::max)(grid, (float)qround(h, grid));
		}
	}
	else
	{	// footprint: where the ray meets the surface's plane
		vec3 ray = glm::normalize(mc.ray);
		if (fabs(ray[newAxis]) < 0.001f)
			return;
		float d = (newBase - mc.org[newAxis]) / ray[newAxis];
		if (d <= 0 || d > 8192)
			return;
		newCorner = pointOnGrid(mc.org + ray * d);
		newCorner[newAxis] = newBase;
	}
	NewRebuild3D();
}

void ManipTool::NewRebuild3D()
{
	vec3 mins = glm::min(ptDown, newCorner);
	vec3 maxs = glm::max(ptDown, newCorner);
	if (newSign > 0)
	{
		mins[newAxis] = newBase;
		maxs[newAxis] = newBase + newHeight;
	}
	else
	{
		mins[newAxis] = newBase - newHeight;
		maxs[newAxis] = newBase;
	}

	if (glm::all(glm::lessThan(mins, maxs)))
	{
		if (brDragNew)
			brDragNew->Recreate(mins, maxs, &g_qeglobals.d_workTexDef);
		else
			brDragNew = Brush::Create(mins, maxs, &g_qeglobals.d_workTexDef);
		brDragNew->owner = g_map.world;
		brDragNew->Build();
	}
	else
	{	// flat on one axis: no brush yet
		delete brDragNew;
		brDragNew = nullptr;
	}
}

// where the mouse ray meets the horizontal or vertical plane through the grabbed point
bool ManipTool::DragPlaneHit(const mouseContext_t &mc, bool vertical, vec3 &hit)
{
	vec3 grab = ptDown + dragTotal;
	vec3 normal(0, 0, 1);
	if (vertical)
	{
		normal = vec3(mc.org.x - grab.x, mc.org.y - grab.y, 0);
		if (glm::length(normal) < 0.001f)
			return false;
		normal = glm::normalize(normal);
	}

	vec3 ray = glm::normalize(mc.ray);
	float facing = glm::dot(ray, normal);
	if (fabs(facing) < 0.02f)
		return false;	// edge on
	float dist = glm::dot(grab - mc.org, normal) / facing;
	if (dist <= 0 || dist > 8192)
		return false;	// behind the camera or out at the horizon
	hit = mc.org + ray * dist;
	return true;
}

void ManipTool::DragMove3D(const mouseContext_t &mc)
{
	bool vertical = AltDown();
	if (vertical)
		swallowAltMenu = true;

	if (vertical != dragVertical || !dragAnchored)
	{
		// continue from where the selection is now
		dragVertical = vertical;
		dragBase = dragTotal;
		dragAnchored = DragPlaneHit(mc, vertical, dragHit);
		return;
	}

	// both hits must be on the same plane, so measure from the drag base
	vec3 current = dragTotal;
	dragTotal = dragBase;
	vec3 hit;
	bool ok = DragPlaneHit(mc, vertical, hit);
	dragTotal = current;
	if (!ok)
		return;

	vec3 delta = hit - dragHit;
	if (vertical)
		delta.x = delta.y = 0;
	else
		delta.z = 0;
	dragTotal = dragBase + delta;

	if (!cmdTr)
	{
		if (pointOnGrid(dragTotal) == vec3(0))
			return;
		StartTranslate();
	}
	cmdTr->Translate(pointOnGrid(dragTotal));
}

void ManipTool::DragMove(const mouseContext_t &mc, vec3 point)
{
	vec3 ptDelta;

	switch (state)
	{
	case MT_NEW:
	{
		vec3 ray, mins, maxs;
		float dMin, dMax;

		// mc.ray is negative for xy/yz but positive for xz
		ray = -glm::abs(mc.ray);

		dMin = qround(DotProduct(g_qeglobals.d_v3WorkMin, ray), g_qeglobals.d_nGridSize);
		dMax = qround(DotProduct(g_qeglobals.d_v3WorkMax, ray), g_qeglobals.d_nGridSize);
		if (dMin == dMax)
			dMax -= g_qeglobals.d_nGridSize;	// subtract because ray is negative

		// snap the total delta rather than snapping start and end, feels better
		ptDelta = pointOnGrid(mc.org) * (ray + vec3(1));	// null out the extra large third dimension

		mins = dMin * ray + glm::min(ptDown, ptDelta);
		maxs = dMax * ray + glm::max(ptDown, ptDelta);

		if (glm::all(glm::lessThan(mins, maxs)))	// if all min components are < all max components
		{
			if (brDragNew)
				brDragNew->Recreate(mins, maxs, &g_qeglobals.d_workTexDef);
			else
				brDragNew = Brush::Create(mins, maxs, &g_qeglobals.d_workTexDef);
			brDragNew->owner = g_map.world;
			brDragNew->Build();
		}
		else
		{
			// drag doesn't make a valid brush (0 on at least one axis)
			delete brDragNew;
			brDragNew = nullptr;
		}
		return;
	}
	case MT_TRANSLATE:
	case MT_CLONE:
		if (!cmdTr)
			StartTranslate();
		ptDelta = pointOnGrid(point - ptDown);
		cmdTr->Translate(ptDelta);
		return;
	case MT_PLANESHIFT:
		assert(cmdPS);
		ptDelta = pointOnGrid(point - ptDown);
		cmdPS->Translate(ptDelta);
		return;
	case MT_SHEAR:
		assert(cmdGM);
		ptDelta = pointOnGrid(point - ptDown);
		cmdGM->Translate(ptDelta);
		return;
	}
}

void ManipTool::DragFinish()
{
	switch (state)
	{
	case MT_NEW:
	{
		if (!brDragNew)
			break;	// didn't drag a valid brush

		// new brush has been floating outside all lists
		// feed it to a command for undoable addition
		CmdAddRemove *cmdAR = new CmdAddRemove();
		cmdAR->AddedBrush(brDragNew);
		g_cmdQueue.Complete(cmdAR);
		cmdAR->Select();
		brDragNew = nullptr;
		break;
	}
	case MT_CLONE:
		assert(!!cmdCmpClone == !!cmdTr);
		if (!cmdCmpClone && !cmdTr)
			break;
		cmdCmpClone->Complete(cmdTr);
		g_cmdQueue.Complete(cmdCmpClone);
		cmdTr = nullptr;
		cmdCmpClone = nullptr;
		break;
	case MT_TRANSLATE:
		if(!cmdTr)
			break;
		g_cmdQueue.Complete(cmdTr);
		cmdTr = nullptr;
		break;
	case MT_PLANESHIFT:
		assert(cmdPS);
		g_cmdQueue.Complete(cmdPS);
		cmdPS = nullptr;
		break;
	case MT_SHEAR:
		assert(cmdGM);
		g_cmdQueue.Complete(cmdGM);
		cmdGM = nullptr;
		break;
	default:
		break;
	}
	if (cmdTr)
	{
		g_cmdQueue.Complete(cmdTr);
		cmdTr = nullptr;
	}
	state = MT_OFF;
	new3D = false;
	newHeightMode = false;
	newGrabbed = false;
}

// ----------------------------------------------------------------

// needs a lot more work
// CmdTranslate needs to be modifiable post-do
void ManipTool::Nudge(int nudge, vec3 right, vec3 up)
{
	if (Selection::IsEmpty()) return;
	bool reuse = true;

	if (!lastNudge || !g_cmdQueue.CanUndo() ||
		g_cmdQueue.LastUndo() != lastNudge ||
		lastNudgeTime + CMD_COMBINE_TIME < clock())
	{
		lastNudge = new CmdTranslate();
		lastNudge->UseBrushes(&g_brSelectedBrushes);
		lastNudge->TextureLock(g_qeglobals.d_bTextureLock);
		reuse = false;
	}
	//else
	//	Log::Print("combining nudge\n");

	switch (nudge)
	{
	case ID_NUDGE_UP:
		lastNudge->Translate(up * (float)g_qeglobals.d_nGridSize, true);
		break;
	case ID_NUDGE_DOWN:
		lastNudge->Translate(up * -(float)g_qeglobals.d_nGridSize, true);
		break;
	case ID_NUDGE_LEFT:
		lastNudge->Translate(right * -(float)g_qeglobals.d_nGridSize, true);
		break;
	case ID_NUDGE_RIGHT:
		lastNudge->Translate(right * (float)g_qeglobals.d_nGridSize, true);
		break;
	}

	if (cmdCmpClone)
	{
		if (!reuse)
			cmdCmpClone->Complete(lastNudge);
		g_cmdQueue.Complete(cmdCmpClone);
	}
	else
	{
		if (!reuse)
			g_cmdQueue.Complete(lastNudge);
	}
	lastNudgeTime = clock();
	cmdCmpClone = nullptr;
}



void ManipTool::StartQuickShear(std::vector<Face*> &fSides)
{
	assert(!cmdGM);
	if (fSides.empty())
		return;
	cmdGM = new CmdGeoMod();
	std::vector<vec3> points;
	std::vector<Brush*> brList;

	// we can't rely on the list of face pointers, because as soon as the
	// CmdGeoMod gets a hold of them they'll be duped and replaced and
	// the faces we're pointing to will be in 'undo space' without windings
	//std::vector<Winding*> fSideWindings;
	//fSideWindings.reserve(fSides.size());
	//for (auto fIt = fSides.begin(); fIt != fSides.end(); ++fIt)
	//	fSideWindings.push_back(&(*fIt)->GetWinding());

	if (Selection::HasBrushes())
	{
		cmdGM->SetBrushes(&g_brSelectedBrushes);
	}
	else
	{
		for (auto fIt = fSides.begin(); fIt != fSides.end(); ++fIt)
		{
			// face list is probably sorted by brush, but might not be, so verify but in reverse
			// so we at least pick up the most recently added brush first
			if (std::find(brList.rbegin(), brList.rend(), (*fIt)->owner) == brList.rend())
				brList.push_back((*fIt)->owner);
		}
		cmdGM->SetBrushes(brList);
	}
	
	//auto wIt = fSideWindings.begin();
	for (auto fIt = fSides.begin(); fIt != fSides.end(); ++fIt)
	{
		Winding& w = (*fIt)->GetWinding();
		points.clear();
		for (int i = 0; i < w.Count(); i++)
			points.push_back(w[i]->point);
		cmdGM->SetPoints((*fIt)->owner, points);
		//++wIt;
	}
	state = MT_SHEAR;
}

void ManipTool::StartPlaneShift(std::vector<Face*> &fSides)
{
	assert(!cmdPS);
	if (fSides.empty())
		return;
	cmdPS = new CmdPlaneShift();
	cmdPS->SetFaces(fSides);
	state = MT_PLANESHIFT;
}

void ManipTool::SetupTranslate()
{
	if (cmdTr)
	{	// an earlier translate never got its mouse-up (a screenshot or alt-tab took the capture): finish it now
		g_cmdQueue.Complete(cmdTr);
		cmdTr = nullptr;
	}
	state = MT_TRANSLATE;
}

bool ManipTool::PendingOffset(vec3 &t) const
{
	if (!cmdTr || !cmdTr->postDrag)
		return false;
	t = cmdTr->trans;
	return true;
}

void ManipTool::StartTranslate()
{
	if (state == MT_CLONE)
	{
		assert(!cmdCmpClone);
		cmdCmpClone = new CmdCompound("Clone Drag");
		CmdClone *cmdCl = new CmdClone(&g_brSelectedBrushes);
		Selection::DeselectAll();
		cmdCmpClone->Complete(cmdCl);
	}
	cmdTr = new CmdTranslate();
	cmdTr->UseBrushes(&g_brSelectedBrushes);
	cmdTr->TextureLock(g_qeglobals.d_bTextureLock);
}

void ManipTool::SideSelectFaces(const vec3 org, const vec3 ray, std::vector<Face*> &fSides)
{
	for (Brush* b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = b->Next())
	{
		if (b->owner->IsPoint())
			continue;
		for (Face *f = b->faces; f; f = f->fnext)
		{
			if (f->TestSideSelect(org, ray))
				fSides.push_back(f);
		}
	}

	SideSelectBackFaces(fSides);
}

void ManipTool::SideSelectShearFaces(const vec3 org, const vec3 ray, std::vector<Face*> &fSides)
{
	for (Brush* b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = b->Next())
	{
		if (b->owner->IsPoint())
			continue;
		for (Face *f = b->faces; f; f = f->fnext)
		{
			if (f->TestSideSelect(org, ray))
				fSides.push_back(f);
		}
	}
}

void ManipTool::SideSelectBackFaces(std::vector<Face*> &fSides)
{
	if (fSides.empty())
		return;

	std::vector<Face*> backSides;
	// match backfaces to sliding front faces, so brush contacts move with their planes
	for (Brush* b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = b->Next())
	{
		if (b->owner->IsPoint())
			continue;
		for (Face *f = b->faces; f; f = f->fnext)
		{
			for (auto fsIt = fSides.begin(); fsIt != fSides.end(); ++fsIt)
			{
				if (f->plane.EqualTo(&(*fsIt)->plane, true))
					backSides.push_back(f);
			}
		}
	}
	fSides.insert(fSides.end(), backSides.begin(), backSides.end());
}

void ManipTool::FrontSelectShearFaces(const Face *hit, std::vector<Face*> &fSides)
{
	// match backfaces to sliding front faces, so brush contacts move with their planes
	for (Brush* b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = b->Next())
	{
		for (Face *f = b->faces; f; f = f->fnext)
		{
			if (f->plane.EqualTo(&hit->plane, false))
				fSides.push_back(f);
		}
	}
}

// ----------------------------------------------------------------

bool ManipTool::Draw3D(CameraRenderer &rc)
{
	if (cloneReady)
	{
		if (cmdTr && cmdTr->postDrag)
		{
			glTranslatef(cmdTr->trans[0], cmdTr->trans[1], cmdTr->trans[2]);
			rc.DrawSelected(&g_brSelectedBrushes, g_colors.tool);
			glTranslatef(-cmdTr->trans[0], -cmdTr->trans[1], -cmdTr->trans[2]);
		}
		else
			rc.DrawSelected(&g_brSelectedBrushes, g_colors.tool);
		return true;
	}

	switch (state)
	{
	case MT_NEW:
		if (!brDragNew)
			break;

		glMatrixMode(GL_PROJECTION);

		brDragNew->Draw();

		// redraw tint on top
		glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
		glEnable(GL_BLEND);

		// lunaran: brighten & clarify selection tint, use selection color preference
		glColor4f(g_colors.selection[0],
			g_colors.selection[1],
			g_colors.selection[2],
			0.3f);
		glBlendFunc(GL_SRC_ALPHA, GL_ONE);
		glDisable(GL_TEXTURE_2D);
		for (Face *face = brDragNew->faces; face; face = face->fnext)
			face->Draw();
		
		// non-zbuffered outline
		glDisable(GL_BLEND);
		glDisable(GL_DEPTH_TEST);
		glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
		glColor3f(1, 1, 1);

		for (Face *face = brDragNew->faces; face; face = face->fnext)
			face->Draw();
		
		return true;

	case MT_TRANSLATE:
	case MT_CLONE:
		if (!cmdTr)
			return false;
		if (!cmdTr->postDrag)
			return false;
		glTranslatef(cmdTr->trans[0], cmdTr->trans[1], cmdTr->trans[2]);
		rc.DrawSelected(&g_brSelectedBrushes, g_colors.selection);
		glTranslatef(-cmdTr->trans[0], -cmdTr->trans[1], -cmdTr->trans[2]);
		return true;

	case MT_PLANESHIFT:
	default:
		break;
	}
	return false;
}

bool ManipTool::Draw2D(GridViewRenderer &v)
{
	if (cloneReady)
	{
		if (cmdTr && cmdTr->postDrag)
		{
			glTranslatef(cmdTr->trans[0], cmdTr->trans[1], cmdTr->trans[2]);
			v.DrawSelection(g_colors.tool);
			glTranslatef(-cmdTr->trans[0], -cmdTr->trans[1], -cmdTr->trans[2]);
		}
		else
			v.DrawSelection(g_colors.tool);
		return true;
	}

	switch (state)
	{
	case MT_NEW:
		if (!brDragNew)
			break;

		v.DrawBrushSelected(brDragNew);
		return true;

	case MT_TRANSLATE:
	case MT_CLONE:
		if (!cmdTr || !cmdTr->postDrag)
			return false;
		glTranslatef(cmdTr->trans[0], cmdTr->trans[1], cmdTr->trans[2]);
		v.DrawSelection(g_colors.selection);
		glTranslatef(-cmdTr->trans[0], -cmdTr->trans[1], -cmdTr->trans[2]);
		return true;

	case MT_PLANESHIFT:
	default:
		return false;
	}
	return false;
}

bool ManipTool::Draw1D(ZViewRenderer &v)
{
	if (cloneReady)
	{
		if (cmdTr && cmdTr->postDrag)
		{
			glTranslatef(0, cmdTr->trans[2], 0);
			v.DrawSelection(g_colors.tool);
			glTranslatef(0, -cmdTr->trans[2], 0);
		}
		else
			v.DrawSelection(g_colors.tool);
		return true;
	}
	switch (state)
	{
	case MT_NEW:
		if (!brDragNew)
			break;

		v.DrawBrush(brDragNew, g_colors.selection);
		return true;
	case MT_TRANSLATE:
	case MT_CLONE:
		if (!cmdTr || !cmdTr->postDrag)
			return false;
		glTranslatef(0, cmdTr->trans[2], 0);
		v.DrawSelection(g_colors.selection);
		glTranslatef(0, -cmdTr->trans[2], 0);
		return true;
	default:
		return false;
	}
	return false;
}

// ----------------------------------------------------------------
// transform gizmos: with the pref on, W/R/Q put a gizmo on the selection.
// a handle drag is one command; a press off the handles selects and drags as usual

ManipTool *ManipTool::inst = nullptr;
int ManipTool::gizmo = ManipTool::GZ_NONE;
int ManipTool::gzHover = -1;
const void *ManipTool::gzHoverView = nullptr;

static const float gzCol[3][3] = { { 0.93f, 0.30f, 0.38f }, { 0.55f, 0.80f, 0.22f }, { 0.25f, 0.56f, 0.96f } };	// as the axis gizmo
static const float gzHot[3] = { 1.0f, 0.86f, 0.30f };
#define GZ_PIX_2D	28.0f	// 2D arm length in pixels
#define GZ_GRAB_2D	5.0f	// 2D grab distance in pixels

void ManipTool::GizmoKey(int mode)
{
	gizmo = (gizmo == mode) ? GZ_NONE : mode;
	gzHover = -1;
	WndMain_UpdateWindows(W_SCENE);
}

bool ManipTool::GizmoShown() const
{
	if (!g_cfgEditor.TransformGizmos || gizmo != GZ_TRANSLATE)
		return false;
	if (Tool::ModalTool() || Selection::IsEmpty() || !Selection::faces.empty())
		return false;
	return state == MT_OFF || gzDrag >= 0;
}

vec3 ManipTool::GizmoCenter() const
{
	if (gzDrag >= 0)
	{	// follows the drag, and stays on the line the drag measures from
		vec3 t(0);
		if (cmdTr)
			t = cmdTr->trans;
		return gzOrigin + t;
	}
	// from the brushes themselves: the selection's cached bounds are stale after a move
	vec3 mn(FLT_MAX), mx(-FLT_MAX);
	for (Brush *b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = b->Next())
	{
		mn = glm::min(mn, b->mins);
		mx = glm::max(mx, b->maxs);
	}
	if (mn.x > mx.x)
		return Selection::GetTrueMid();
	return (mn + mx) * 0.5f;
}

// arm length: about the same size on screen at any distance
static float Gizmo_Size3D(CameraView &v, const vec3 &c)
{
	return max(4.0f, glm::length(c - v.GetOrigin()) * 0.05f);
}

// closest approach of a ray and the axis line through c: the axis parameter, and how far apart they pass
static bool Gizmo_RayAxis(const vec3 &org, const vec3 &dir, const vec3 &c, const vec3 &u, float &t, float &gap)
{
	const vec3 w0 = org - c;
	const float b = glm::dot(dir, u), d0 = glm::dot(dir, w0), e = glm::dot(u, w0);
	const float denom = 1 - b * b;
	if (denom < 0.0004f)
		return false;	// looking straight down the axis
	const float s = (b * e - d0) / denom;
	t = (e - b * d0) / denom;
	if (s <= 0)
		return false;
	gap = glm::length((org + dir * s) - (c + u * t));
	return true;
}

int ManipTool::GizmoHit3D(CameraView &v, const mouseContext_t &mc, float *tOut) const
{
	const vec3 c = GizmoCenter();
	const float len = Gizmo_Size3D(v, c);
	const vec3 dir = glm::normalize(mc.ray);
	int best = -1;
	float bestGap = len * 0.08f;
	for (int a = 0; a < 3; a++)
	{
		vec3 u(0);
		u[a] = 1;
		float t, gap;
		if (!Gizmo_RayAxis(mc.org, dir, c, u, t, gap))
			continue;
		if (t < len * 0.12f || t > len * 1.08f || gap >= bestGap)
			continue;
		best = a;
		bestGap = gap;
		if (tOut)
			*tOut = t;
	}
	return best;
}

int ManipTool::GizmoHit2D(GridView &v, const mouseContext_t &mc) const
{
	const vec3 c = GizmoCenter();
	const float sc = v.GetScale();
	const float len = GZ_PIX_2D / sc, grab = GZ_GRAB_2D / sc;
	const int du = v.DimU(), dv = v.DimV();
	int best = -1;
	float bestGap = grab;
	for (int k = 0; k < 2; k++)
	{
		const int a = k ? dv : du, o = k ? du : dv;
		const float along = mc.org[a] - c[a], gap = fabs(mc.org[o] - c[o]);
		if (along < grab || along > len * 1.08f || gap >= bestGap)
			continue;
		best = a;
		bestGap = gap;
	}
	return best;
}

void ManipTool::GizmoMove(const vec3 &delta)
{
	const vec3 tr = pointOnGrid(delta);
	if (!cmdTr)
	{
		if (tr == vec3(0))
			return;
		StartTranslate();
	}
	cmdTr->Translate(tr);
}

bool ManipTool::GizmoInput3D(UINT uMsg, WPARAM wParam, LPARAM lParam, CameraView &v, WndCamera &vWnd)
{
	int mx, my;
	if (gzDrag >= 0)
	{
		switch (uMsg)
		{
		case WM_MOUSEMOVE:
		{
			vWnd.GetMsgXY(lParam, mx, my);
			const mouseContext_t mc = v.GetMouseContext(mx, my);
			vec3 u(0);
			u[gzDrag] = 1;
			float t, gap;
			if (Gizmo_RayAxis(mc.org, glm::normalize(mc.ray), gzOrigin, u, t, gap))
				GizmoMove(u * (t - gzStart));
			WndMain_UpdateWindows(W_SCENE);
			return true;
		}
		case WM_LBUTTONUP:
			DragFinish();
			gzDrag = -1;
			hot = false;
			if (!(wParam & (MK_LBUTTON | MK_RBUTTON | MK_MBUTTON)))
				ReleaseCapture();
			WndMain_UpdateWindows(W_SCENE | W_ENTITY);
			return true;
		}
		return uMsg != WM_COMMAND;	// nothing else mid-drag
	}
	if (hot || !GizmoShown())
		return false;

	if (uMsg == WM_MOUSEMOVE && !(wParam & (MK_LBUTTON | MK_RBUTTON | MK_MBUTTON)))
	{
		vWnd.GetMsgXY(lParam, mx, my);
		const int h = GizmoHit3D(v, v.GetMouseContext(mx, my), nullptr);
		if (h != gzHover || gzHoverView != &v)
		{
			gzHover = h;
			gzHoverView = &v;
			WndMain_UpdateWindows(W_SCENE);
		}
		return false;
	}
	if (uMsg == WM_LBUTTONDOWN && !ShiftDown() && !CtrlDown() && !AltDown())
	{
		vWnd.GetMsgXY(lParam, mx, my);
		float t = 0;
		const int h = GizmoHit3D(v, v.GetMouseContext(mx, my), &t);
		if (h < 0)
			return false;
		SetupTranslate();
		gzOrigin = GizmoCenter();	// before gzDrag is set: the centre follows the drag once it is
		gzDrag = h;
		gzStart = t;
		gzHover = h;
		gzHoverView = &v;
		hot = true;
		SetCapture(vWnd.wHwnd);
		return true;
	}
	return false;
}

bool ManipTool::GizmoInput2D(UINT uMsg, WPARAM wParam, LPARAM lParam, GridView &v, WndGrid &vWnd)
{
	int mx, my;
	if (gzDrag >= 0)
	{
		switch (uMsg)
		{
		case WM_MOUSEMOVE:
		{
			vWnd.GetMsgXY(lParam, mx, my);
			const mouseContext_t mc = v.GetMouseContext(mx, my);
			vec3 d(0);
			d[gzDrag] = mc.org[gzDrag] - gzStart2D[gzDrag];
			GizmoMove(d);
			WndMain_UpdateWindows(W_SCENE);
			return true;
		}
		case WM_LBUTTONUP:
			DragFinish();
			gzDrag = -1;
			hot = false;
			if (!(wParam & (MK_LBUTTON | MK_RBUTTON | MK_MBUTTON)))
				ReleaseCapture();
			WndMain_UpdateWindows(W_SCENE | W_ENTITY);
			return true;
		}
		return uMsg != WM_COMMAND;
	}
	if (hot || !GizmoShown())
		return false;

	if (uMsg == WM_MOUSEMOVE && !(wParam & (MK_LBUTTON | MK_RBUTTON | MK_MBUTTON)))
	{
		vWnd.GetMsgXY(lParam, mx, my);
		const int h = GizmoHit2D(v, v.GetMouseContext(mx, my));
		if (h != gzHover || gzHoverView != &v)
		{
			gzHover = h;
			gzHoverView = &v;
			WndMain_UpdateWindows(W_SCENE);
		}
		return false;
	}
	if (uMsg == WM_LBUTTONDOWN && !ShiftDown() && !CtrlDown() && !AltDown())
	{
		vWnd.GetMsgXY(lParam, mx, my);
		const mouseContext_t mc = v.GetMouseContext(mx, my);
		const int h = GizmoHit2D(v, mc);
		if (h < 0)
			return false;
		SetupTranslate();
		gzOrigin = GizmoCenter();	// before gzDrag is set: the centre follows the drag once it is
		gzDrag = h;
		gzStart2D = mc.org;
		gzHover = h;
		gzHoverView = &v;
		hot = true;
		SetCapture(vWnd.wHwnd);
		return true;
	}
	return false;
}

static void Gizmo_GLBegin()
{
	glPushAttrib(GL_ENABLE_BIT | GL_CURRENT_BIT | GL_LINE_BIT | GL_POINT_BIT | GL_POLYGON_BIT | GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
	glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
	glDisable(GL_TEXTURE_1D);
	glDisable(GL_TEXTURE_2D);
	glDisable(GL_DEPTH_TEST);
	glDepthMask(GL_FALSE);
	glDisable(GL_LIGHTING);
	glDisable(GL_FOG);
	glDisable(GL_CULL_FACE);
	glDisable(GL_BLEND);
	glEnable(GL_LINE_SMOOTH);
}

// one arm: a stem and an arrowhead; p and q are the two directions across the axis
static void Gizmo_Arm(const vec3 &c, const vec3 &u, const vec3 &p, const vec3 &q, float len, const float *col, bool lit, bool solidHead)
{
	glColor3fv(lit ? gzHot : col);
	glLineWidth(lit ? 2.0f : 1.0f);
	glBegin(GL_LINES);
	glVertex3fv(&c.x);
	const vec3 base = c + u * (len * 0.72f);
	glVertex3fv(&base.x);
	glEnd();

	const vec3 tip = c + u * len;
	const float r = len * 0.09f;
	glBegin(GL_TRIANGLE_FAN);
	glVertex3fv(&tip.x);
	if (solidHead)
	{	// a cone in 3D
		for (int i = 0; i <= 12; i++)
		{
			const float ang = (float)i / 12 * 6.2831853f;
			const vec3 rim = base + (p * cosf(ang) + q * sinf(ang)) * r;
			glVertex3fv(&rim.x);
		}
	}
	else
	{	// a flat triangle in 2D
		const vec3 r1 = base + p * r, r2 = base - p * r;
		glVertex3fv(&r1.x);
		glVertex3fv(&r2.x);
	}
	glEnd();
}

void ManipTool::DrawGizmo3D(CameraView &v)
{
	if (!inst || !inst->GizmoShown())
		return;
	const vec3 c = inst->GizmoCenter();
	const float len = Gizmo_Size3D(v, c);
	const int lit = inst->gzDrag >= 0 ? inst->gzDrag : (gzHoverView == &v ? gzHover : -1);

	Gizmo_GLBegin();
	for (int a = 0; a < 3; a++)
	{
		vec3 u(0), p(0), q(0);
		u[a] = 1;
		p[(a + 1) % 3] = 1;
		q[(a + 2) % 3] = 1;
		Gizmo_Arm(c, u, p, q, len, gzCol[a], a == lit, true);
	}
	glPointSize(5);
	glColor3f(0.85f, 0.85f, 0.88f);
	glBegin(GL_POINTS);
	glVertex3fv(&c.x);
	glEnd();
	glPopAttrib();
}

void ManipTool::DrawGizmo2D(GridView &v)
{
	if (!inst || !inst->GizmoShown())
		return;
	const vec3 c = inst->GizmoCenter();
	const float len = GZ_PIX_2D / v.GetScale();
	const int lit = inst->gzDrag >= 0 ? inst->gzDrag : (gzHoverView == &v ? gzHover : -1);
	const int du = v.DimU(), dv = v.DimV();

	Gizmo_GLBegin();
	for (int k = 0; k < 2; k++)
	{
		const int a = k ? dv : du, o = k ? du : dv;
		vec3 u(0), p(0);
		u[a] = 1;
		p[o] = 1;
		Gizmo_Arm(c, u, p, vec3(0), len, gzCol[a], a == lit, false);
	}
	glPointSize(5);
	glColor3f(0.85f, 0.85f, 0.88f);
	glBegin(GL_POINTS);
	glVertex3fv(&c.x);
	glEnd();
	glPopAttrib();
}
