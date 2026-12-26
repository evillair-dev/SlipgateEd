//==============================
//	ManipTool.cpp
//==============================

#include "pre.h"
#include "qe3.h"
#include "ManipTool.h"
#include "map.h"
#include "select.h"
#include "Keys.h"
#include "CmdScale.h"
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
#include "CmdRotate.h"
#include "Repeat.h"
#include "Pivot.h"
#include "imgui/imgui.h"
#include "imgui/imgui_impl_win32.h"
#include "imgui/imgui_impl_opengl3.h"
#include "imgui/ImGuizmo.h"
#include <glm/gtc/matrix_transform.hpp>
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
	if (BoxInput2D(uMsg, wParam, lParam, v, vWnd))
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
		if (what == ID_SELECTION_REPEAT)
		{
			Repeat::Again();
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
		{	// Shift+Space: Clone Array, copies by the numbers
			PostMessage(g_hwndMain, WM_COMMAND, ShiftDown() ? ID_SELECTION_ARRAY : ID_SELECTION_CLONE, 0);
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
	if (CtrlDown() && !Keys::Exact())	// forward/back
		Transform_FlipAxis(CrossProduct(v.GetPlanarUp(), v.GetPlanarRight()));
	else if (ShiftDown() && !Keys::Exact())	// up/down
		Transform_FlipAxis(v.GetPlanarUp());
	else	// left/right
		Transform_FlipAxis(v.GetPlanarRight());
}

void ManipTool::Flip2D(GridView& v)
{
	if (CtrlDown() && !Keys::Exact()) Transform_FlipAxis(v.GetAxis());	// forward/back
	else if (ShiftDown() && !Keys::Exact()) Transform_FlipAxis(v.DimV());	// up/down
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
	newHeight = depth >= min(1.0f, g_qeglobals.d_nGridSize) ? depth : (float)g_qeglobals.d_nGridSize;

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
	if (gzDrag >= 0 && !gzRot && !gzCopy && cmdTr)
		Pivot::Move(cmdTr->trans);	// moved by the gizmo sitting on it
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
		Repeat::Note(cmdCmpClone);
		cmdTr = nullptr;
		cmdCmpClone = nullptr;
		break;
	case MT_TRANSLATE:
		if(!cmdTr)
			break;
		g_cmdQueue.Complete(cmdTr);
		Repeat::Note(cmdTr);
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
		Repeat::Note(cmdCmpClone);
	}
	else
	{
		if (!reuse)
			g_cmdQueue.Complete(lastNudge);
		Repeat::Note(lastNudge);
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

	case MT_SCALEBOX:
	{
		if (!boxDrag)
			return false;
		v.BeginDrawSelection(g_colors.selection);
		glPushMatrix();
		glMultMatrixf(&boxMat[0][0]);
		for (Brush *b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = b->Next())
			b->DrawXY(boxAxis);
		glPopMatrix();
		v.EndDrawSelection();
		v.DrawSizeInfo(boxCurMn, boxCurMx);
		return true;
	}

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
int ManipTool::boxHover = -1;
const void *ManipTool::boxHoverView = nullptr;
const void *ManipTool::gzHoverView = nullptr;

static const float gzCol[3][3] = { { 0.93f, 0.30f, 0.38f }, { 0.55f, 0.80f, 0.22f }, { 0.25f, 0.56f, 0.96f } };	// as the axis gizmo
static const float gzHot[3] = { 1.0f, 0.86f, 0.30f };
#define GZ_PIX_2D	38.0f	// 2D arm length in pixels
#define GZ_GRAB_2D	5.0f	// 2D grab distance in pixels

void ManipTool::GizmoKey(int mode)
{
	gizmo = (gizmo == mode) ? GZ_NONE : mode;
	gzHover = -1;
	WndMain_UpdateWindows(W_SCENE);
}

bool ManipTool::GizmoShown() const
{
	if (!g_cfgEditor.TransformGizmos || (gizmo != GZ_TRANSLATE && gizmo != GZ_ROTATE))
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
	if (Pivot::Active())
		return Pivot::pos;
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
	return max(4.0f, glm::length(c - v.GetOrigin()) * 0.12f);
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

// arrows first, then the rings: 0-2 an arrow, 3-5 a ring (axis + 3), -2 a near miss on the rings
int ManipTool::GizmoHit3D(CameraView &v, const mouseContext_t &mc, float *tOut) const
{
	const int h = GizmoHitArrow3D(v, mc, tOut);
	if (h >= 0)
		return h;
	const int r = GizmoHitRing3D(v, mc, tOut);
	return r >= 0 ? 3 + r : r;
}

int ManipTool::GizmoHitArrow3D(CameraView &v, const mouseContext_t &mc, float *tOut) const
{
	const vec3 c = GizmoCenter();
	const float len = Gizmo_Size3D(v, c);
	const vec3 dir = glm::normalize(mc.ray);
	int best = -1;
	float bestGap = len * 0.12f;
	for (int a = 0; a < 3; a++)
	{
		vec3 u(0);
		u[a] = 1;
		float t, gap;
		if (!Gizmo_RayAxis(mc.org, dir, c, u, t, gap))
			continue;
		const float ts = (mc.org[a] - c[a] >= 0) ? t : -t;	// the arrow points to the camera's side, as the rotate corner does
		if (ts < len * 0.12f || ts > len * 1.08f || gap >= bestGap)
			continue;
		best = a;
		bestGap = gap;
		if (tOut)
			*tOut = t;
	}
	return best;
}

int ManipTool::GizmoHit2D(GridView &v, const mouseContext_t &mc, float *ang) const
{
	const int h = GizmoHitArrow2D(v, mc);
	if (h >= 0)
		return h;
	const int r = GizmoHitRing2D(v, mc, ang);
	return r >= 0 ? 3 + r : r;
}

int ManipTool::GizmoHitArrow2D(GridView &v, const mouseContext_t &mc) const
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

// ---- rotate rings
#define GZ_RING	0.46f	// ring radius as a fraction of the arm length

static float Gizmo_Angle(const vec3 &d, int a)	// degrees, counterclockwise about +axis a
{
	return atan2f(d[(a + 2) % 3], d[(a + 1) % 3]) * (float)Q_RAD2DEG;
}

static bool Gizmo_RingAxis(int a)	// point entities only have a yaw
{
	return a == 2 || !Selection::OnlyPointEntities();
}

static bool Gizmo_RayPlane(const vec3 &org, const vec3 &dir, const vec3 &c, int a, vec3 &hit)
{
	if (fabsf(dir[a]) < 0.02f)
		return false;
	const float t = (c[a] - org[a]) / dir[a];
	if (t <= 0)
		return false;
	hit = org + dir * t;
	return true;
}

// -1 nothing, -2 a near miss (the press is swallowed so it doesn't move or resize the brush), else the axis
int ManipTool::GizmoHitRing3D(CameraView &v, const mouseContext_t &mc, float *ang) const
{
	const vec3 c = GizmoCenter();
	const float len = Gizmo_Size3D(v, c), R = len * GZ_RING;
	const vec3 dir = glm::normalize(mc.ray);
	const float tolHit = 0.016f, tolNear = 0.04f;	// angular: about 8 and 20 pixels
	int best = -1;
	float bestK = tolHit;
	bool closeMiss = false;
	const int N = 48;
	for (int a = 0; a < 3; a++)
	{
		if (!Gizmo_RingAxis(a))
			continue;
		vec3 p(0), q(0);
		p[(a + 1) % 3] = 1;
		q[(a + 2) % 3] = 1;
		const float sp = glm::dot(p, mc.org - c) >= 0 ? 1.0f : -1.0f, sq = glm::dot(q, mc.org - c) >= 0 ? 1.0f : -1.0f;
		for (int i = 0; i <= N; i++)
		{
			const float f = (float)i / N * 1.5707963f;	// the quarter facing the camera is the one drawn and grabbed
			const float x = sp * cosf(f), y = sq * sinf(f);
			const float r = atan2f(y, x);
			const vec3 pt = c + (p * x + q * y) * R;
			const vec3 w = pt - mc.org;
			const float s = glm::dot(w, dir);
			if (s <= 0)
				continue;
			const float k = glm::length(w - dir * s) / s;
			if (k < tolNear)
				closeMiss = true;
			if (k >= bestK)
				continue;
			best = a;
			bestK = k;
			if (ang)
				*ang = r * (float)Q_RAD2DEG;
		}
	}
	return best >= 0 ? best : (closeMiss ? -2 : -1);
}

int ManipTool::GizmoHitRing2D(GridView &v, const mouseContext_t &mc, float *ang) const
{
	const int a = 3 - v.DimU() - v.DimV();
	if (a < 0 || a > 2 || !Gizmo_RingAxis(a))
		return -1;
	const vec3 c = GizmoCenter();
	const float sc = v.GetScale(), R = GZ_PIX_2D / sc * GZ_RING;
	vec3 d = mc.org - c;
	d[a] = 0;
	const float gap = fabsf(glm::length(d) - R) * sc;	// pixels
	if (gap >= 20.0f)
		return -1;
	if (gap >= 8.0f)
		return -2;
	if (ang)
		*ang = Gizmo_Angle(d, a);
	return a;
}

CmdRotate *ManipTool::RotMake(float deg) const
{
	vec3 axis(0);
	axis[gzDrag >= 0 ? gzDrag : 2] = 1;
	CmdRotate *r = new CmdRotate();
	r->UseBrushes(&g_brSelectedBrushes);
	r->TextureLock(g_qeglobals.d_bTextureLock);
	r->EntitiesInPlace(Selection::OnlyPointEntities() && Selection::NumBrushes() == 1 && !Pivot::Active());
	r->Rotate(deg, gzOrigin, axis);
	return r;
}

void ManipTool::RotUndoLive()
{
	if (!cmdRot)
		return;
	if (cmdRot->state == Command::DONE)
		cmdRot->Undo();
	delete cmdRot;
	cmdRot = nullptr;
}

// ang = where the mouse is on the ring now; the turn snaps to 15 degrees (Ctrl: 1)
void ManipTool::RotateTo(float ang)
{
	float d = ang - gzLastAng;
	while (d > 180) d -= 360;
	while (d < -180) d += 360;
	gzLastAng = ang;
	rotAccum += d;
	const float step = CtrlDown() ? 1.0f : 15.0f;
	const float snapped = floorf(rotAccum / step + 0.5f) * step;
	if (snapped == rotApplied)
		return;
	RotUndoLive();
	rotApplied = snapped;
	if (snapped == 0)
	{
		if (gzCopy)
			RotCopyDrop();
		return;
	}
	if (gzCopy)
		RotCopyStart();
	cmdRot = RotMake(snapped);
	cmdRot->Do();
}

// copy-rotate: the copy is made (and selected) when the turn first leaves 0
void ManipTool::RotCopyStart()
{
	if (rcClone)
		return;
	rcOrig.clear();
	for (Brush *b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = b->Next())
		rcOrig.push_back(b);
	rcClone = new CmdClone(&g_brSelectedBrushes);
	Selection::DeselectAll();
	rcClone->Do();
}

// takes the live copy away again and selects the originals
void ManipTool::RotCopyDrop()
{
	if (!rcClone)
		return;
	if (rcClone->state == Command::DONE)
		rcClone->Undo();
	delete rcClone;
	rcClone = nullptr;
	Selection::DeselectAll();
	for (size_t i = rcOrig.size(); i-- > 0;)
		Selection::SelectBrushSorted(rcOrig[i]);
	rcOrig.clear();
}

void ManipTool::RotFinish()
{
	RotUndoLive();
	if (rcClone)
	{	// one undo step: copy + turn
		RotCopyDrop();
		if (rotApplied != 0 && !Selection::IsEmpty() && gzDrag >= 0)
		{
			CmdCompound *c = new CmdCompound("Clone Rotate");
			CmdClone *cl = new CmdClone(&g_brSelectedBrushes);
			Selection::DeselectAll();
			c->Complete(cl);
			c->Complete(RotMake(rotApplied));
			g_cmdQueue.Complete(c);
			Repeat::Note(c);
		}
	}
	else if (rotApplied != 0 && !Selection::IsEmpty() && gzDrag >= 0)
	{
		CmdRotate *r = RotMake(rotApplied);
		g_cmdQueue.Complete(r);
		Repeat::Note(r);
	}
	rotApplied = 0;
	rotAccum = 0;
	gzRot = false;
	gzCopy = false;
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
	// ImGuizmo: a press over a handle is its; the drag itself runs in ImgFrame
	if (imgActive)
	{
		if (uMsg == WM_MOUSEMOVE)
		{
			WndMain_UpdateWindows(W_CAMERA);
			return true;
		}
		if (uMsg == WM_LBUTTONUP)
		{
			imgActive = false;
			if (!(wParam & (MK_LBUTTON | MK_RBUTTON | MK_MBUTTON)))
				ReleaseCapture();
			WndMain_UpdateWindows(W_SCENE | W_ENTITY);	// the frame sees the release and finishes the drag
			return true;
		}
		return uMsg != WM_COMMAND;
	}
	if (imgUsing)
		return uMsg != WM_COMMAND;
	if (hot || !GizmoShown())
		return false;
	if (uMsg == WM_MOUSEMOVE && !(wParam & (MK_LBUTTON | MK_RBUTTON | MK_MBUTTON)))
	{	// ImGuizmo only knows the hover when it is drawn: redraw while the mouse is near the gizmo
		const glm::vec4 cl = v.GetProjection() * glm::vec4(GizmoCenter(), 1.0f);
		if (cl.w > 0)
		{
			const float sx = (cl.x / cl.w * 0.5f + 0.5f) * v.GetWidth();
			const float sy = (1.0f - (cl.y / cl.w * 0.5f + 0.5f)) * v.GetHeight();
			const float dx = (float)(short)LOWORD(lParam) - sx, dy = (float)(short)HIWORD(lParam) - sy;
			const float r = v.GetHeight() * 0.3f;
			if (imgHover || dx * dx + dy * dy < r * r)
				WndMain_UpdateWindows(W_CAMERA);
		}
		return false;
	}
	if (uMsg == WM_LBUTTONDOWN && !CtrlDown() && !AltDown())
	{
		if (!imgHover)
			return false;
		imgActive = true;
		hot = true;
		SetCapture(vWnd.wHwnd);
		WndMain_UpdateWindows(W_CAMERA);
		return true;
	}
	return false;
}

bool ManipTool::GizmoInput3D_Old(UINT uMsg, WPARAM wParam, LPARAM lParam, CameraView &v, WndCamera &vWnd)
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
			if (gzRot)
			{
				const vec3 dir = glm::normalize(mc.ray);
				vec3 p;
				if (gzTan)
				{	// head on to the ring's edge: follow the mouse along the tangent at the current angle
					const vec3 P = mc.org + dir * gzDepth;
					vec3 ax(0), pp(0), qq(0);
					ax[gzDrag] = 1;
					pp[(gzDrag + 1) % 3] = 1;
					qq[(gzDrag + 2) % 3] = 1;
					const float r = gzLastAng * (float)Q_DEG2RAD;
					const vec3 tang = glm::cross(ax, pp * cosf(r) + qq * sinf(r));
					RotateTo(gzLastAng + glm::dot(P - gzLastP, tang) / gzRingR * (float)Q_RAD2DEG);
					gzLastP = P;
				}
				else if (Gizmo_RayPlane(mc.org, dir, gzOrigin, gzDrag, p))
					RotateTo(Gizmo_Angle(p - gzOrigin, gzDrag));
				WndMain_UpdateWindows(W_SCENE);
				return true;
			}
			vec3 u(0);
			u[gzDrag] = 1;
			float t, gap;
			if (Gizmo_RayAxis(mc.org, glm::normalize(mc.ray), gzOrigin, u, t, gap))
				GizmoMove(u * (t - gzStart));
			WndMain_UpdateWindows(W_SCENE);
			return true;
		}
		case WM_LBUTTONUP:
			if (gzRot)
				RotFinish();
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
		int h = GizmoHit3D(v, v.GetMouseContext(mx, my), nullptr);
		if (h < 0)
			h = -1;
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
		const mouseContext_t mc = v.GetMouseContext(mx, my);
		const int h = GizmoHit3D(v, mc, &t);
		if (h == -2)
			return true;	// a near miss on the rings does nothing
		if (h < 0)
			return false;
		RotFinish();
		SetupTranslate();
		gzOrigin = GizmoCenter();	// before gzDrag is set: the centre follows the drag once it is
		gzRot = h >= 3;
		gzDrag = h % 3;
		gzStart = t;
		gzStartAng = gzLastAng = t;
		rotAccum = rotApplied = 0;
		if (gzRot)
		{
			const vec3 dir = glm::normalize(mc.ray);
			vec3 p;
			gzTan = fabsf(dir[gzDrag]) < 0.35f || !Gizmo_RayPlane(mc.org, dir, gzOrigin, gzDrag, p);
			if (gzTan)
			{
				gzDepth = glm::length(gzOrigin - mc.org);
				gzLastP = mc.org + dir * gzDepth;
				gzRingR = Gizmo_Size3D(v, gzOrigin) * GZ_RING;
			}
			else
				gzStartAng = gzLastAng = Gizmo_Angle(p - gzOrigin, gzDrag);
		}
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
			if (gzRot)
			{
				vec3 r = mc.org - gzOrigin;
				r[gzDrag] = 0;
				RotateTo(Gizmo_Angle(r, gzDrag));
				WndMain_UpdateWindows(W_SCENE);
				return true;
			}
			vec3 d(0);
			d[gzDrag] = mc.org[gzDrag] - gzStart2D[gzDrag];
			GizmoMove(d);
			WndMain_UpdateWindows(W_SCENE);
			return true;
		}
		case WM_LBUTTONUP:
			if (gzRot)
				RotFinish();
			DragFinish();
			gzDrag = -1;
			gzCopy = false;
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
		int h = GizmoHit2D(v, v.GetMouseContext(mx, my), nullptr);
		if (h < 0)
			h = -1;
		if (h != gzHover || gzHoverView != &v)
		{
			gzHover = h;
			gzHoverView = &v;
			WndMain_UpdateWindows(W_SCENE);
		}
		return false;
	}
	if (uMsg == WM_LBUTTONDOWN && !CtrlDown() && !AltDown())
	{
		vWnd.GetMsgXY(lParam, mx, my);
		const mouseContext_t mc = v.GetMouseContext(mx, my);
		float ang = 0;
		const int h = GizmoHit2D(v, mc, &ang);
		if (h == -2)
			return true;
		if (h < 0)
			return false;
		RotFinish();
		SetupTranslate();
		gzCopy = ShiftDown();
		gzOrigin = GizmoCenter();	// before gzDrag is set: the centre follows the drag once it is
		gzRot = h >= 3;
		gzDrag = h % 3;
		if (gzCopy && !gzRot)
			state = MT_CLONE;
		gzStart2D = mc.org;
		gzStartAng = gzLastAng = ang;
		rotAccum = rotApplied = 0;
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
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	glHint(GL_LINE_SMOOTH_HINT, GL_NICEST);
	glEnable(GL_LINE_SMOOTH);
	glEnable(GL_POINT_SMOOTH);
}

static vec3 gzEye(0);	// camera position for the 3D arrow cones

// one arm: a stem and an arrowhead; p and q are the two directions across the axis
static void Gizmo_Arm(const vec3 &c, const vec3 &u, const vec3 &p, const vec3 &q, float len, const float *col, bool lit, bool solidHead)
{
	const float *cc = lit ? gzHot : col;
	const vec3 base = c + u * (len * (solidHead ? 0.78f : 0.72f));
	const vec3 tip = c + u * len;
	if (solidHead)
	{	// 3D: a thin shaded cylinder and a small shaded cone, lit from the camera.
		// depth test is off, so only camera-facing triangles are drawn (else the back paints over the front)
		auto shade = [&](const vec3 &n, const vec3 &at) -> bool {
			const vec3 e = glm::normalize(gzEye - at);
			const float d = glm::dot(glm::normalize(n), e);
			if (d <= 0)
				return false;
			const float k = 0.45f + 0.55f * d;
			glColor3f(min(1.0f, cc[0] * k + 0.05f), min(1.0f, cc[1] * k + 0.05f), min(1.0f, cc[2] * k + 0.05f));
			return true;
		};
		const int S = 24;
		const float rs = len * 0.022f, rc = len * 0.075f;
		const vec3 s0 = c + u * (len * 0.05f);
		glBegin(GL_TRIANGLES);
		for (int i = 0; i < S; i++)
		{
			const float a0 = (float)i / S * 6.2831853f, a1 = (float)(i + 1) / S * 6.2831853f;
			const vec3 d0 = p * cosf(a0) + q * sinf(a0), d1 = p * cosf(a1) + q * sinf(a1);
			// shaft side
			if (shade(d0 + d1, s0 + (d0 + d1) * (rs * 0.5f)))
			{
				const vec3 a = s0 + d0 * rs, b = s0 + d1 * rs, e = base + d1 * rs, f = base + d0 * rs;
				glVertex3fv(&a.x); glVertex3fv(&b.x); glVertex3fv(&e.x);
				glVertex3fv(&a.x); glVertex3fv(&e.x); glVertex3fv(&f.x);
			}
			// cone side
			const vec3 r0 = base + d0 * rc, r1 = base + d1 * rc;
			const vec3 nCone = glm::cross(r0 - tip, r1 - tip);
			if (glm::dot(nCone, gzEye - tip) > 0 && shade(nCone, (r0 + r1) * 0.5f))
			{
				glVertex3fv(&tip.x); glVertex3fv(&r0.x); glVertex3fv(&r1.x);
			}
			// cone base cap
			if (glm::dot(glm::cross(r1 - base, r0 - base), gzEye - base) > 0)
			{
				glColor3f(cc[0] * 0.42f, cc[1] * 0.42f, cc[2] * 0.42f);
				glVertex3fv(&base.x); glVertex3fv(&r1.x); glVertex3fv(&r0.x);
			}
		}
		glEnd();
		return;
	}
	glColor3fv(cc);
	glLineWidth(lit ? 3.0f : 2.0f);
	glBegin(GL_LINES);
	glVertex3fv(&c.x);
	glVertex3fv(&base.x);
	glEnd();
	const float r = len * 0.09f;
	glBegin(GL_TRIANGLE_FAN);
	glVertex3fv(&tip.x);
	{	// a flat triangle in 2D
		const vec3 r1 = base + p * r, r2 = base - p * r;
		glVertex3fv(&r1.x);
		glVertex3fv(&r2.x);
	}
	glEnd();
}

// the ring about axis a. In 3D only the quarter facing the camera (an octant corner, as in Unreal):
// a dark-edged coloured band plus a faint quarter disc; in 2D the whole circle
static void Gizmo_Ring(const vec3 &c, int a, float R, const float *col, bool lit, const vec3 *eye)
{
	vec3 p(0), q(0);
	p[(a + 1) % 3] = 1;
	q[(a + 2) % 3] = 1;
	const float *base = lit ? gzHot : col;
	if (!eye)
	{
		glLineWidth(lit ? 5.0f : 4.0f);
		glColor3fv(base);
		glBegin(GL_LINE_LOOP);
		for (int i = 0; i < 64; i++)
		{
			const float r = (float)i / 64 * 6.2831853f;
			const vec3 w = c + (p * cosf(r) + q * sinf(r)) * R;
			glVertex3fv(&w.x);
		}
		glEnd();
		return;
	}
	const vec3 sp = p * (glm::dot(p, *eye - c) >= 0 ? 1.0f : -1.0f), sq = q * (glm::dot(q, *eye - c) >= 0 ? 1.0f : -1.0f);
	const int N = 24;
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	glColor4f(base[0], base[1], base[2], 0.12f);
	glBegin(GL_TRIANGLE_FAN);
	glVertex3fv(&c.x);
	for (int i = 0; i <= N; i++)
	{
		const float r = (float)i / N * 1.5707963f;
		const vec3 w = c + (sp * cosf(r) + sq * sinf(r)) * R;
		glVertex3fv(&w.x);
	}
	glEnd();
	// a real ribbon (width scales with the gizmo): dark edge strip, then the colour
	const float w = R * 0.16f;
	for (int pass = 0; pass < 2; pass++)
	{
		const float hw = pass == 0 ? w * 1.3f : w;
		if (pass == 0)
			glColor3f(0.08f, 0.08f, 0.10f);
		else
			glColor3fv(base);
		glBegin(GL_TRIANGLE_STRIP);
		for (int i = 0; i <= N; i++)
		{
			const float r = (float)i / N * 1.5707963f;
			const vec3 d = sp * cosf(r) + sq * sinf(r);
			const vec3 in = c + d * (R - hw * 0.5f), out = c + d * (R + hw * 0.5f);
			glVertex3fv(&in.x);
			glVertex3fv(&out.x);
		}
		glEnd();
	}
}

// while turning: a thin wedge from the press to the snapped angle, with its two edges
static void Gizmo_Wedge(const vec3 &c, int a, float R, float startDeg, float turnDeg)
{
	vec3 p(0), q(0);
	p[(a + 1) % 3] = 1;
	q[(a + 2) % 3] = 1;
	auto at = [&](float deg) { const float r = deg * (float)Q_DEG2RAD; return c + (p * cosf(r) + q * sinf(r)) * R; };
	if (turnDeg != 0)
	{
		glEnable(GL_BLEND);
		glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
		glColor4f(gzHot[0], gzHot[1], gzHot[2], 0.22f);
		glBegin(GL_TRIANGLE_FAN);
		glVertex3fv(&c.x);
		const int n = max(1, (int)(fabsf(turnDeg) / 5.0f));
		for (int i = 0; i <= n; i++)
		{
			const vec3 v = at(startDeg + turnDeg * i / n);
			glVertex3fv(&v.x);
		}
		glEnd();
	}
	glLineWidth(1.0f);
	glBegin(GL_LINES);
	const vec3 s = at(startDeg), e = at(startDeg + turnDeg);
	glColor3f(0.6f, 0.6f, 0.64f);
	glVertex3fv(&c.x);
	glVertex3fv(&s.x);
	glColor3fv(gzHot);
	glVertex3fv(&c.x);
	glVertex3fv(&e.x);
	glEnd();
}

void ManipTool::DrawGizmo3D(CameraView &v)
{
	return;	// the 3D view draws ImGuizmo now (ImgRender); kept for reference
	if (!inst || !inst->GizmoShown())
		return;
	const vec3 c = inst->GizmoCenter();
	const float len = Gizmo_Size3D(v, c);
	const int lit = inst->gzDrag >= 0 ? inst->gzDrag + (inst->gzRot ? 3 : 0) : (gzHoverView == &v ? gzHover : -1);

	Gizmo_GLBegin();
	gzEye = v.GetOrigin();
	{
		const vec3 eye = v.GetOrigin();
		for (int a = 0; a < 3; a++)
			if (Gizmo_RingAxis(a))
				Gizmo_Ring(c, a, len * GZ_RING, gzCol[a], a + 3 == lit, &eye);
		if (inst->gzDrag >= 0 && inst->gzRot)
			Gizmo_Wedge(c, inst->gzDrag, len * GZ_RING, inst->gzStartAng, inst->rotApplied);
	}
	for (int a = 0; a < 3; a++)
	{
		// each arrow points to the camera's side of the centre, along the edges of the rotate corner
		const float s = (gzEye[a] - c[a] >= 0) ? 1.0f : -1.0f;
		vec3 u(0), p(0), q(0);
		u[a] = s;
		p[(a + 1) % 3] = 1;
		q[(a + 2) % 3] = s;	// keeps p x q = u, so the cone's facing test holds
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
	if (inst && inst->BoxShown())
		inst->DrawBox2D(v);
	if (!inst || !inst->GizmoShown())
		return;
	const vec3 c = inst->GizmoCenter();
	const float len = GZ_PIX_2D / v.GetScale();
	const int lit = inst->gzDrag >= 0 ? inst->gzDrag + (inst->gzRot ? 3 : 0) : (gzHoverView == &v ? gzHover : -1);
	const int du = v.DimU(), dv = v.DimV();

	Gizmo_GLBegin();
	{
		const int a = 3 - du - dv;
		if (a >= 0 && a <= 2 && Gizmo_RingAxis(a))
		{
			Gizmo_Ring(c, a, len * GZ_RING, gzCol[a], a + 3 == lit, nullptr);
			if (inst->gzDrag >= 0 && inst->gzRot)
				Gizmo_Wedge(c, a, len * GZ_RING, inst->gzStartAng, inst->rotApplied);
		}
	}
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

// ----------------------------------------------------------------
// 2D transform box: eight handles (4 corners, 4 edge middles) on the bounds of the selection.
// Drag a handle to scale about the opposite edge or corner, snapped to the grid; Shift on a
// corner keeps the proportions. The drag is previewed with a matrix and applied on release as
// one CmdScale. A press anywhere else behaves as before (move inside, plane shift outside).

#define BOX_HANDLE_PX	3.0f	// half size of a handle, pixels
#define BOX_GRAB_PX		6.0f	// grab distance, pixels
#define BOX_MIN_PX		14.0f	// a selection smaller than this on screen gets no box
#define BOX_MID_PX		30.0f	// an edge shorter than this on screen gets no middle handle

bool ManipTool::BoxBounds(vec3 &mn, vec3 &mx) const
{
	mn = vec3(FLT_MAX);
	mx = vec3(-FLT_MAX);
	for (Brush *b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = b->Next())
	{
		mn = glm::min(mn, b->mins);
		mx = glm::max(mx, b->maxs);
	}
	return mn.x <= mx.x;
}

bool ManipTool::BoxShown() const
{
	if (boxDrag)
		return true;
	if (!g_cfgEditor.TransformBox2D || state != MT_OFF || hot)
		return false;
	if (Tool::ModalTool() || Selection::IsEmpty() || !Selection::faces.empty() || GizmoShown())
		return false;
	return g_brSelectedBrushes.Next() != &g_brSelectedBrushes;
}

// handle h: bits are (hx + 1) * 3 + (hy + 1) skipping the centre; 0-3 corners, 4-7 edge middles
static const int boxSx[8] = { -1,  1,  1, -1,  0,  1,  0, -1 };
static const int boxSy[8] = { -1, -1,  1,  1, -1,  0,  1,  0 };

void ManipTool::BoxHandlePos(int h, const vec3 &mn, const vec3 &mx, int du, int dv, vec3 &p) const
{
	const vec3 mid = (mn + mx) * 0.5f;
	p = mid;
	p[du] = boxSx[h] < 0 ? mn[du] : boxSx[h] > 0 ? mx[du] : mid[du];
	p[dv] = boxSy[h] < 0 ? mn[dv] : boxSy[h] > 0 ? mx[dv] : mid[dv];
}

bool ManipTool::BoxHandleVisible(int h, const vec3 &mn, const vec3 &mx, int du, int dv, float scale) const
{
	if (h < 4)
		return true;
	// edge middles only when that edge is long enough on screen
	const int d = boxSx[h] ? dv : du;
	return (mx[d] - mn[d]) * scale >= BOX_MID_PX;
}

int ManipTool::BoxHit2D(GridView &v, const mouseContext_t &mc) const
{
	vec3 mn, mx;
	if (!BoxBounds(mn, mx))
		return -1;
	const int du = v.DimU(), dv = v.DimV();
	const float sc = v.GetScale();
	if (std::max((mx[du] - mn[du]) * sc, (mx[dv] - mn[dv]) * sc) < BOX_MIN_PX)
		return -1;
	int best = -1;
	float bestD = BOX_GRAB_PX;
	for (int h = 0; h < 8; h++)
	{
		if (!BoxHandleVisible(h, mn, mx, du, dv, sc))
			continue;
		vec3 p;
		BoxHandlePos(h, mn, mx, du, dv, p);
		const float d = std::max(fabsf(mc.org[du] - p[du]), fabsf(mc.org[dv] - p[dv])) * sc;
		if (d <= bestD)
		{
			bestD = d;
			best = h;
		}
	}
	return best;
}

void ManipTool::BoxUpdate(GridView &v, const vec3 &mouse, bool uniform)
{
	const int d[2] = { v.DimU(), v.DimV() };
	const int s[2] = { boxSx[boxH], boxSy[boxH] };
	const float grid = (float)g_qeglobals.d_nGridSize;
	vec3 sc(1), pivot(0);
	for (int k = 0; k < 2; k++)
	{
		const int a = d[k];
		pivot[a] = (boxMn[a] + boxMx[a]) * 0.5f;
		if (!s[k])
			continue;
		const float e0 = s[k] > 0 ? boxMx[a] : boxMn[a];
		const float p = s[k] > 0 ? boxMn[a] : boxMx[a];
		float e = (float)qround(mouse[a], g_qeglobals.d_nGridSize);
		if (s[k] > 0)
			e = std::max(e, p + grid);
		else
			e = std::min(e, p - grid);
		pivot[a] = p;
		if (fabsf(e0 - p) > 0.001f)
			sc[a] = (e - p) / (e0 - p);
	}
	if (uniform && s[0] && s[1])
	{
		const float u = fabsf(sc[d[0]] - 1) > fabsf(sc[d[1]] - 1) ? sc[d[0]] : sc[d[1]];
		sc[d[0]] = sc[d[1]] = u;
	}
	boxSc = sc;
	boxPivot = pivot;
	boxMat = glm::translate(mat4(1), pivot) * glm::scale(mat4(1), sc) * glm::translate(mat4(1), -pivot);
	boxCurMn = pivot + (boxMn - pivot) * sc;
	boxCurMx = pivot + (boxMx - pivot) * sc;
}

void ManipTool::BoxFinish(bool apply)
{
	if (apply && boxSc != vec3(1))
	{
		CmdScale *cmdS = new CmdScale();
		cmdS->UseBrushes(&g_brSelectedBrushes);
		cmdS->TextureLock(g_qeglobals.d_bTextureLock);
		cmdS->Scale(boxPivot, boxSc);
		g_cmdQueue.Complete(cmdS);
	}
	boxDrag = false;
	boxH = -1;
	boxSc = vec3(1);
	state = MT_OFF;
}

bool ManipTool::BoxInput2D(UINT uMsg, WPARAM wParam, LPARAM lParam, GridView &v, WndGrid &vWnd)
{
	int mx, my;
	if (boxDrag)
	{
		switch (uMsg)
		{
		case WM_MOUSEMOVE:
			vWnd.GetMsgXY(lParam, mx, my);
			BoxUpdate(v, v.GetMouseContext(mx, my).org, ShiftDown());
			WndMain_UpdateWindows(W_SCENE);
			return true;
		case WM_KEYDOWN:
			if (wParam != VK_ESCAPE)
				return false;
			BoxFinish(false);
			hot = false;
			ReleaseCapture();
			WndMain_UpdateWindows(W_SCENE);
			return true;
		case WM_LBUTTONUP:
			BoxFinish(true);
			hot = false;
			if (!(wParam & (MK_LBUTTON | MK_RBUTTON | MK_MBUTTON)))
				ReleaseCapture();
			WndMain_UpdateWindows(W_SCENE | W_ENTITY);
			return true;
		}
		return uMsg != WM_COMMAND;
	}
	if (!BoxShown())
	{
		if (boxHover >= 0)
		{
			boxHover = -1;
			WndMain_UpdateWindows(W_SCENE);
		}
		return false;
	}
	if (uMsg == WM_MOUSEMOVE && !(wParam & (MK_LBUTTON | MK_RBUTTON | MK_MBUTTON)))
	{
		vWnd.GetMsgXY(lParam, mx, my);
		const int h = BoxHit2D(v, v.GetMouseContext(mx, my));
		if (h != boxHover || boxHoverView != &v)
		{
			boxHover = h;
			boxHoverView = &v;
			WndMain_UpdateWindows(W_SCENE);
		}
		return false;
	}
	if (uMsg == WM_LBUTTONDOWN && !ShiftDown() && !CtrlDown() && !AltDown())
	{
		vWnd.GetMsgXY(lParam, mx, my);
		const int h = BoxHit2D(v, v.GetMouseContext(mx, my));
		if (h < 0 || !BoxBounds(boxMn, boxMx))
			return false;
		boxH = h;
		boxAxis = v.GetAxis();
		boxDrag = true;
		boxHover = h;
		boxHoverView = &v;
		boxSc = vec3(1);
		boxMat = mat4(1);
		boxPivot = (boxMn + boxMx) * 0.5f;
		boxCurMn = boxMn;
		boxCurMx = boxMx;
		state = MT_SCALEBOX;
		hot = true;
		SetCapture(vWnd.wHwnd);
		WndMain_UpdateWindows(W_SCENE);
		return true;
	}
	return false;
}

void ManipTool::DrawBox2D(GridView &v)
{
	vec3 mn, mx;
	if (boxDrag)
	{
		if (!boxHoverView || boxHoverView != &v)
			return;	// the box shows in the view it is dragged in
		mn = boxCurMn;
		mx = boxCurMx;
	}
	else if (!BoxBounds(mn, mx))
		return;
	const int du = v.DimU(), dv = v.DimV();
	const float sc = v.GetScale();
	if (std::max((mx[du] - mn[du]) * sc, (mx[dv] - mn[dv]) * sc) < BOX_MIN_PX)
		return;
	const float hs = BOX_HANDLE_PX / sc;
	const vec3 mid = (mn + mx) * 0.5f;
	const int lit = boxDrag ? boxH : (boxHoverView == &v ? boxHover : -1);

	Gizmo_GLBegin();
	// thin outline
	glLineWidth(1);
	glColor4f(0.72f, 0.76f, 0.85f, 0.55f);
	glBegin(GL_LINE_LOOP);
	for (int k = 0; k < 4; k++)
	{
		vec3 p = mid;
		p[du] = (k == 0 || k == 3) ? mn[du] : mx[du];
		p[dv] = (k < 2) ? mn[dv] : mx[dv];
		glVertex3fv(&p.x);
	}
	glEnd();
	for (int h = 0; h < 8; h++)
	{
		if (!BoxHandleVisible(h, mn, mx, du, dv, sc))
			continue;
		vec3 p;
		BoxHandlePos(h, mn, mx, du, dv, p);
		vec3 q[4];
		for (int k = 0; k < 4; k++)
		{
			q[k] = p;
			q[k][du] += ((k == 0 || k == 3) ? -hs : hs);
			q[k][dv] += ((k < 2) ? -hs : hs);
		}
		if (h == lit)
			glColor4f(0.35f, 0.65f, 1.0f, 1.0f);
		else
			glColor4f(0.10f, 0.11f, 0.13f, 1.0f);
		glBegin(GL_QUADS);
		for (int k = 0; k < 4; k++)
			glVertex3fv(&q[k].x);
		glEnd();
		glColor4f(0.88f, 0.91f, 0.97f, 1.0f);
		glBegin(GL_LINE_LOOP);
		for (int k = 0; k < 4; k++)
			glVertex3fv(&q[k].x);
		glEnd();
	}
	glPopAttrib();
}

// ----------------------------------------------------------------
// ImGuizmo in the 3D view: its own ImGui context on the camera window, fed only mouse
// messages; one frame per camera redraw. The library moves a matrix, we turn the change
// since the press into our commands (CmdTranslate snapped to the grid, CmdRotate in
// 15 degree steps, Ctrl 1), previewed live and completed as one undo step on release

static ImGuiContext *s_imgCtx = nullptr;
static bool s_imgBegun = false;
extern HWND g_hwndCamera;
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

static void Img_Init()
{
	if (s_imgCtx)
		return;
	ImGuiContext *prev = ImGui::GetCurrentContext();
	s_imgCtx = ImGui::CreateContext();
	ImGui::SetCurrentContext(s_imgCtx);
	ImGuiIO &io = ImGui::GetIO();
	io.IniFilename = nullptr;
	io.LogFilename = nullptr;
	io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;	// the editor owns the cursor
	io.ConfigInputTrickleEventQueue = false;
	// the UI font (Source Sans Pro, built into the exe) for the drag readout
	ImFontConfig cfg;
	cfg.FontDataOwnedByAtlas = false;
	cfg.OversampleH = 2;
	ImFont *ui = nullptr;
	if (HRSRC res = FindResourceA(g_qeglobals.d_hInstance, MAKEINTRESOURCEA(5001), (LPCSTR)RT_RCDATA))
		if (void *data = LockResource(LoadResource(g_qeglobals.d_hInstance, res)))
			ui = io.Fonts->AddFontFromMemoryTTF(data, (int)SizeofResource(g_qeglobals.d_hInstance, res), 15.0f, &cfg);
	if (!ui)
		io.Fonts->AddFontDefault();
	ImGui_ImplWin32_InitForOpenGL(g_hwndCamera);
	ImGui_ImplOpenGL3_Init("#version 130");

	ImGuizmo::Style &st = ImGuizmo::GetStyle();
	st.TranslationLineThickness = 3.0f;
	st.TranslationLineArrowSize = 7.0f;
	st.RotationLineThickness = 4.0f;
	st.RotationOuterLineThickness = 2.0f;
	st.CenterCircleSize = 5.0f;
	st.HatchedAxisLineThickness = 0.0f;	// no dashed stripes on the arrows
	st.Colors[ImGuizmo::DIRECTION_X] = ImVec4(gzCol[0][0], gzCol[0][1], gzCol[0][2], 1.0f);
	st.Colors[ImGuizmo::DIRECTION_Y] = ImVec4(gzCol[1][0], gzCol[1][1], gzCol[1][2], 1.0f);
	st.Colors[ImGuizmo::DIRECTION_Z] = ImVec4(gzCol[2][0], gzCol[2][1], gzCol[2][2], 1.0f);
	st.Colors[ImGuizmo::SELECTION] = ImVec4(gzHot[0], gzHot[1], gzHot[2], 1.0f);
	st.Colors[ImGuizmo::TEXT] = ImVec4(0, 0, 0, 0);	// its own readout is hidden: Img_Readout draws ours
	st.Colors[ImGuizmo::TEXT_SHADOW] = ImVec4(0, 0, 0, 0);
	ImGuizmo::SetGizmoSizeClipSpace(0.13f);
	ImGuizmo::SetAxisLimit(1000.0f);	// (ImGuizmo's name) hides the plane handles: arrows and rings only
	if (prev)
		ImGui::SetCurrentContext(prev);
}

// the drag readout: a small dark tag by the mouse, axis letter in its colour, then the amount
static void Img_Readout(const char *axis, int a, const char *value)
{
	ImDrawList *dl = ImGui::GetForegroundDrawList();
	const ImVec2 mp = ImGui::GetIO().MousePos;
	const ImVec2 sa = ImGui::CalcTextSize(axis), sv = ImGui::CalcTextSize(value);
	const float padX = 6, padY = 3, gap = 6;
	const ImVec2 p0(mp.x + 18, mp.y + 14);
	const ImVec2 p1(p0.x + padX * 2 + sa.x + gap + sv.x, p0.y + padY * 2 + max(sa.y, sv.y));
	dl->AddRectFilled(p0, p1, IM_COL32(24, 25, 27, 235), 4.0f);
	dl->AddRect(p0, p1, IM_COL32(70, 72, 76, 255), 4.0f);
	const ImU32 ac = IM_COL32((int)(gzCol[a][0] * 255), (int)(gzCol[a][1] * 255), (int)(gzCol[a][2] * 255), 255);
	dl->AddText(ImVec2(p0.x + padX, p0.y + padY), ac, axis);
	dl->AddText(ImVec2(p0.x + padX + sa.x + gap, p0.y + padY), IM_COL32(222, 224, 228, 255), value);
}

void ManipTool::ImgFeed(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
	ManipTool *m = inst;
	if (!s_imgCtx || !m)
		return;
	if (uMsg < WM_MOUSEFIRST || uMsg > WM_MOUSELAST)
		return;
	const bool shown = m->GizmoShown() || m->imgActive || m->imgUsing;
	if (!shown && !m->imgDown)
		return;
	// a button only goes to ImGui when it is for the gizmo, so ImGui never captures the editor's clicks
	if (uMsg == WM_LBUTTONDOWN || uMsg == WM_LBUTTONDBLCLK)
	{
		if (!m->imgHover || m->hot || m->CtrlDown() || m->AltDown())
			return;
		m->imgShift = m->ShiftDown();
		m->imgDown = true;
	}
	else if (uMsg == WM_LBUTTONUP)
	{
		if (!m->imgDown)
			return;
		m->imgDown = false;
	}
	else if (uMsg != WM_MOUSEMOVE)
		return;
	ImGuiContext *prev = ImGui::GetCurrentContext();
	ImGui::SetCurrentContext(s_imgCtx);
	ImGui_ImplWin32_WndProcHandler(hwnd, uMsg, wParam, lParam);
	if (prev)
		ImGui::SetCurrentContext(prev);
}

void ManipTool::ImgFrame(CameraView &v)
{
	s_imgBegun = false;
	ManipTool *m = inst;
	if (!m || !g_cfgEditor.TransformGizmos)
		return;
	if (!(m->GizmoShown() || m->imgActive || m->imgUsing))
	{
		m->imgHover = false;
		return;
	}
	Img_Init();
	ImGuiContext *prev = ImGui::GetCurrentContext();
	ImGui::SetCurrentContext(s_imgCtx);
	ImGui_ImplOpenGL3_NewFrame();
	ImGui_ImplWin32_NewFrame();
	ImGui::NewFrame();
	ImGuizmo::SetImGuiContext(s_imgCtx);
	ImGuizmo::BeginFrame();
	ImGuizmo::SetOrthographic(false);
	ImGuizmo::SetDrawlist(ImGui::GetForegroundDrawList());
	ImGuizmo::SetRect(0, 0, (float)v.GetWidth(), (float)v.GetHeight());

	const vec3 ang = v.GetAngles();
	glm::mat4 view = RotateMatrix(glm::mat4(1.0f), ang[PITCH], ang[YAW]);
	view = glm::translate(view, -v.GetOrigin());
	const glm::mat4 proj = glm::perspective(v.VerticalFov(), (float)v.GetWidth() / (float)max(1, v.GetHeight()), 2.0f, (float)g_cfgEditor.MapSize);

	if (!m->imgUsing)
		m->imgMat = glm::translate(glm::mat4(1.0f), m->GizmoCenter());
	const glm::mat4 before = m->imgMat;

	ImGuizmo::OPERATION op = ImGuizmo::TRANSLATE | ImGuizmo::ROTATE_Z;
	if (!Selection::OnlyPointEntities())
		op = op | ImGuizmo::ROTATE_X | ImGuizmo::ROTATE_Y;
	const ImGuizmo::MOVETYPE act = ImGuizmo::GetActiveHandleType(), hov = ImGuizmo::GetHoveredHandleType();
	const bool rotType = (act >= ImGuizmo::MT_ROTATE_X && act <= ImGuizmo::MT_ROTATE_Z) || (act == ImGuizmo::MT_NONE && hov >= ImGuizmo::MT_ROTATE_X && hov <= ImGuizmo::MT_ROTATE_Z);
	const float rstep = m->CtrlDown() ? 1.0f : 15.0f, g = g_qeglobals.d_nGridSize;
	float snap[3] = { g, g, g };
	if (rotType)
		snap[0] = snap[1] = snap[2] = rstep;

	ImGuizmo::Manipulate(&view[0][0], &proj[0][0], op, ImGuizmo::WORLD, &m->imgMat[0][0], nullptr, snap);
	const bool using_ = ImGuizmo::IsUsing();

	if (using_ && !m->imgUsing)
	{	// the press: set up like our own handles
		const ImGuizmo::MOVETYPE t = ImGuizmo::GetActiveHandleType();
		m->RotFinish();
		m->SetupTranslate();
		m->gzCopy = m->imgShift;
		m->imgUsing = true;
		m->imgStart = before;
		m->gzOrigin = vec3(before[3]);
		m->gzRot = t >= ImGuizmo::MT_ROTATE_X && t <= ImGuizmo::MT_ROTATE_Z;
		m->gzDrag = m->gzRot ? (int)(t - ImGuizmo::MT_ROTATE_X) : 0;
		if (m->gzCopy && !m->gzRot)
			m->state = MT_CLONE;	// the move drags a copy: StartTranslate makes it
		m->rotAccum = m->rotApplied = 0;
		m->hot = true;
	}
	if (m->imgUsing && using_ && !m->gzCopy && m->ShiftDown())
	{	// Shift pressed during the drag: from here on it drags a copy
		m->gzCopy = true;
		if (m->gzRot)
		{
			m->RotUndoLive();
			if (m->rotApplied != 0)
			{
				m->RotCopyStart();
				m->cmdRot = m->RotMake(m->rotApplied);
				m->cmdRot->Do();
			}
		}
		else
		{
			if (m->cmdTr)
			{
				m->cmdTr->Translate(vec3(0));	// the original goes back
				delete m->cmdTr;
				m->cmdTr = nullptr;
			}
			m->state = MT_CLONE;
		}
	}
	if (m->imgUsing && using_)
	{
		if (m->gzRot)
		{	// the turn since the press, about the handle's axis
			const int a = m->gzDrag;
			vec3 p(0), q(0);
			p[(a + 1) % 3] = 1;
			q[(a + 2) % 3] = 1;
			const glm::mat4 R = m->imgMat * glm::inverse(m->imgStart);
			const vec3 w = vec3(R * glm::vec4(p, 0.0f));
			const float deg = atan2f(glm::dot(w, q), glm::dot(w, p)) * (float)Q_RAD2DEG;
			const float snapped = floorf(deg / rstep + 0.5f) * rstep;
			if (snapped != m->rotApplied)
			{
				m->RotUndoLive();
				m->rotApplied = snapped;
				if (snapped == 0 && m->gzCopy)
					m->RotCopyDrop();
				if (snapped != 0)
				{
					if (m->gzCopy)
						m->RotCopyStart();
					m->cmdRot = m->RotMake(snapped);
					m->cmdRot->Do();
				}
			}
		}
		else
			m->GizmoMove(vec3(m->imgMat[3]) - vec3(m->imgStart[3]));
	}
	if (m->imgUsing && !using_)
	{	// the release: one undo step
		if (m->gzRot)
			m->RotFinish();
		m->DragFinish();
		m->gzDrag = -1;
		m->gzRot = false;
		m->gzCopy = false;
		m->imgUsing = false;
		m->hot = false;
		WndMain_UpdateWindows(W_SCENE | W_ENTITY);
	}
	if (m->imgUsing)
	{
		char buf[64];
		static const char *names[3] = { "X", "Y", "Z" };
		if (m->gzRot)
		{
			snprintf(buf, sizeof(buf), "%+g\xC2\xB0", m->rotApplied);	// UTF-8 degree sign
			Img_Readout(names[m->gzDrag], m->gzDrag, buf);
		}
		else
		{	// the moved axes only, as the grid applies them
			const vec3 t = m->cmdTr ? m->cmdTr->trans : vec3(0);
			std::string s;
			int first = -1;
			for (int k = 0; k < 3; k++)
				if (fabsf(t[k]) > 0.001f)
				{
					snprintf(buf, sizeof(buf), "%s%s %+g", s.empty() ? "" : "   ", s.empty() ? "" : names[k], t[k]);
					if (first < 0)
						first = k;
					s += buf;
				}
			if (first < 0)
			{
				first = 0;
				s = "0";
			}
			Img_Readout(names[first], first, s.c_str());
		}
	}
	m->imgHover = ImGuizmo::IsOver();
	s_imgBegun = true;
	if (prev)
		ImGui::SetCurrentContext(prev);
}

void ManipTool::ImgRender()
{
	if (!s_imgBegun || !s_imgCtx)
		return;
	s_imgBegun = false;
	ImGuiContext *prev = ImGui::GetCurrentContext();
	ImGui::SetCurrentContext(s_imgCtx);
	ImGui::Render();
	ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
	if (prev)
		ImGui::SetCurrentContext(prev);
}
