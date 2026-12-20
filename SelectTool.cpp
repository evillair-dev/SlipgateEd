//==============================
//	SelectTool.cpp
//==============================

#include "pre.h"
#include "qe3.h"
#include "SelectTool.h"
#include "ManipTool.h"
#include "select.h"
#include "CameraView.h"
#include "GridView.h"
#include "ZView.h"
#include "WndZChecker.h"
#include "WndCamera.h"
#include "WndGrid.h"
#include "win_dlg.h"
#include "CmdPlaneShift.h"
#include "CmdAddRemove.h"
#include "CmdBrushClip.h"

// copies rather than pointers, so nothing dangles if the map changes
static std::vector<vec3> s_hover;
static std::vector<std::vector<vec3>> s_preview;

static std::vector<vec3> FacePoints(Face *f)
{
	std::vector<vec3> pts;
	Winding &w = f->GetWinding();
	for (int i = 0; i < w.Count(); i++)
		pts.push_back(w[i]->point);
	return pts;
}

static void ClearHover()
{
	if (s_hover.empty())
		return;
	s_hover.clear();
	WndMain_UpdateWindows(W_CAMERA);
}

SelectTool::SelectTool() : 
	selecting(true),
	Tool("Selection", false)	// always on (not modal)
{
}


SelectTool::~SelectTool()
{
}

/*
Shift - brush select/deselect
Shift + Ctrl - face select/deselect
Shift + Alt - brush drill select (exclusive by nature)
Shift + Ctrl + Alt - face + all touching faces with the same texture (3D click)
*/

bool SelectTool::Input3D(UINT uMsg, WPARAM wParam, LPARAM lParam, CameraView &v, WndCamera &vWnd)
{
	vec3 ray;
	int x, y;
	vWnd.GetMsgXY(lParam, x, y);

	switch (uMsg)
	{
	//case WM_COMMAND:
	//	return InputCommand(wParam);
	case WM_RBUTTONDOWN:
	case WM_MBUTTONDOWN:
		ClearHover();
		return false;

	case WM_LBUTTONDOWN:
	case WM_LBUTTONDBLCLK:
		if (faceDrag != FD_NONE) return true;
		ClearHover();
		if ((wParam & MK_CONTROL) && (wParam & MK_SHIFT) && AltDown() && !Tool::ModalTool())
		{	// Ctrl+Shift+Alt+click: the face and every touching face with the same texture
			v.PointToRay(x, y, ray);
			trace_t lt = Selection::TestRay(v.GetOrigin(), ray, SF_CAMERA);
			if (lt.brush && lt.face && !lt.brush->owner->IsPoint())
			{
				Selection::TouchingSameTexture(lt.face, false);
				WndMain_UpdateWindows(W_SCENE | W_SURF);
			}
			ManipTool::swallowAltMenu = true;
			return true;
		}
		if (!(wParam & MK_SHIFT)) return false;
		hot = true;
		SetCapture(vWnd.wHwnd);
		xDown = x;
		yDown = y;
		v.PointToRay(x, y, ray);

		if (wParam & MK_CONTROL)
		{
			selFlags = SF_FACES | SF_CAMERA;
			if (AltDown())
				selFlags |= SF_EXCLUSIVE;
		}
		else
		{
			selFlags = SF_CAMERA;
			if (AltDown())
				selFlags |= SF_CYCLE;
		}
		if (uMsg == WM_LBUTTONDBLCLK)
		{
			hot = false;
			ReleaseCapture();
			selFlags |= SF_EXPAND;
		}

		if (uMsg == WM_LBUTTONDOWN && !AltDown() && !Tool::ModalTool())
		{
			vec3 point;
			Face *picked = PickDragFace(x, y, v, point);
			if (picked)
			{
				// wait to see whether this is a click or a drag
				faceDrag = FD_PENDING;
				dragMakesBrush = !!(wParam & MK_CONTROL);
				dragFace = picked;
				clickOrg = v.GetOrigin();
				clickRay = ray;
				grab = point;
				grabNormal = glm::normalize(vec3(picked->plane.normal));
				return true;
			}
		}

		TrySelect(wParam, v.GetOrigin(), ray, selFlags);
		return true;

	case WM_MOUSEMOVE:
		if (!hot)
		{
			if ((wParam & MK_SHIFT) && !(wParam & (MK_LBUTTON | MK_RBUTTON | MK_MBUTTON)) && !Tool::ModalTool())
				Hover(x, y, v);
			else
				ClearHover();
			return false;
		}
		if (faceDrag != FD_NONE)
		{
			if (!(wParam & MK_LBUTTON)) return true;
			if (faceDrag == FD_PENDING)
			{
				if (abs(x - xDown) + abs(y - yDown) < 5) return true;
				if (dragMakesBrush)
					faceDrag = FD_NEW;
				else
				{
					faceDrag = FD_MOVE;
					std::vector<Face*> faces(1, dragFace);
					cmdShift = new CmdPlaneShift();
					cmdShift->SetFaces(faces);
				}
			}
			v.PointToRay(x, y, ray);
			DragFace(v.GetOrigin(), ray);
			return true;
		}
		if (x == xDown && y == yDown) return false;	// ignore the one immediate move that gets sent after a mousedown
		if (!(wParam & MK_LBUTTON)) return false;
		if (selFlags & SF_CYCLE) return false;
		if (selFlags & SF_FACES && selFlags & SF_EXCLUSIVE) return false;
		v.PointToRay(x, y, ray);
		TrySelect(wParam, v.GetOrigin(), ray, selFlags);
		return true;

	case WM_LBUTTONUP:
		if (!hot) return false;
		if (faceDrag != FD_NONE)
			FinishFaceDrag();
		hot = false;
		if (!(wParam & (MK_LBUTTON | MK_RBUTTON | MK_MBUTTON)))
			ReleaseCapture();
		return true;
	}
	return faceDrag != FD_NONE;
}

// how far outside a selected brush's outline the mouse still grabs a hidden face
#define EDGE_GRAB_PIXELS	80

static bool HasEdge(Face *f, const vec3 &a, const vec3 &b)
{
	std::vector<vec3> pts = FacePoints(f);
	bool hasA = false, hasB = false;
	for (const vec3 &p : pts)
	{
		hasA = hasA || glm::distance(p, a) < 0.1f;
		hasB = hasB || glm::distance(p, b) < 0.1f;
	}
	return hasA && hasB;
}

static bool FacesViewer(Face *f, const vec3 &eye)
{
	std::vector<vec3> pts = FacePoints(f);
	return !pts.empty() && glm::dot(vec3(f->plane.normal), eye - pts[0]) > 0.01f;
}

// the visible face of a selected brush under the mouse, or else the hidden face
// behind the nearest outline edge
Face *SelectTool::PickDragFace(int x, int y, CameraView &v, vec3 &grabPoint)
{
	vec3 eye = v.GetOrigin();
	vec3 ray, side;
	v.PointToRay(x, y, ray);
	vec3 dir = glm::normalize(ray);

	trace_t t = Selection::TestRay(eye, ray, SF_CAMERA);
	if (t.brush && t.face && t.selected)
	{
		if (t.brush->owner->IsPoint())
			return nullptr;
		grabPoint = eye + dir * t.dist;
		return t.face;
	}
	// over the selection but something is in the way
	if (Selection::TestRay(eye, ray, SF_SELECTED_ONLY | SF_CAMERA).face)
		return nullptr;

	v.PointToRay(x + EDGE_GRAB_PIXELS, y, side);
	side = glm::normalize(side);
	float best = glm::length(glm::cross(dir, side)) / glm::dot(dir, side);
	Face *found = nullptr;

	for (Brush *b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = b->Next())
	{
		if (b->owner->IsPoint())
			continue;
		for (Face *back = b->faces; back; back = back->fnext)
		{
			if (FacesViewer(back, eye))
				continue;
			std::vector<vec3> pts = FacePoints(back);
			for (size_t i = 0; i < pts.size(); i++)
			{
				vec3 a = pts[i], end = pts[(i + 1) % pts.size()];
				bool outline = false;
				for (Face *front = b->faces; front && !outline; front = front->fnext)
					outline = front != back && FacesViewer(front, eye) && HasEdge(front, a, end);
				if (!outline)
					continue;

				// closest point on the edge to the mouse ray
				vec3 e = end - a, w = a - eye;
				float de = glm::dot(dir, e);
				float denom = glm::dot(e, e) - de * de;
				float u = denom > 0.001f ? (de * glm::dot(dir, w) - glm::dot(e, w)) / denom : 0;
				u = u < 0 ? 0 : (u > 1 ? 1 : u);
				vec3 q = w + e * u;
				float along = glm::dot(dir, q);
				if (along <= 1)
					continue;
				float spread = glm::length(q - dir * along) / along;
				if (spread < best)
				{
					best = spread;
					found = back;
					grabPoint = a + e * u;
				}
			}
		}
	}
	return found;
}

void SelectTool::Hover(int x, int y, CameraView &v)
{
	vec3 point;
	Face *f = PickDragFace(x, y, v, point);
	std::vector<vec3> pts;
	if (f)
		pts = FacePoints(f);
	if (pts == s_hover)
		return;
	s_hover = pts;
	WndMain_UpdateWindows(W_CAMERA);
}

void SelectTool::DragFace(const vec3 org, const vec3 ray)
{
	// distance along the face normal closest to the mouse ray
	vec3 dir = glm::normalize(ray);
	vec3 w = grab - org;
	float b = glm::dot(grabNormal, dir);
	if (1 - b * b < 0.01f)
		return;		// looking straight down the normal
	float dist = (b * glm::dot(dir, w) - glm::dot(grabNormal, w)) / (1 - b * b);
	if (fabs(dist) > 8192)
		return;
	vec3 delta = pointOnGrid(grabNormal * dist);

	if (faceDrag == FD_MOVE)
	{
		cmdShift->Translate(delta);
		s_hover = FacePoints(dragFace);
	}
	else
	{
		delete newBrush;
		newBrush = nullptr;
		s_preview.clear();
		float height = glm::dot(delta, grabNormal);
		sliceDepth = 0;
		if (height > 0.5f)
			newBrush = Extrude(height);
		else if (height < -0.5f && dragFace->owner)
		{	// dragging inward: the brush is cut in two at that depth (shown as the face moved in)
			float room = BrushDepthAlong(dragFace->owner, grabNormal, vec3(dragFace->plane.pts[0]));
			if (-height < room - 0.5f)
			{
				sliceDepth = -height;
				std::vector<vec3> cut = FacePoints(dragFace);
				for (vec3 &p : cut)
					p -= grabNormal * sliceDepth;
				s_preview.push_back(cut);
			}
		}
		if (newBrush)
			for (Face *f = newBrush->faces; f; f = f->fnext)
				s_preview.push_back(FacePoints(f));
	}
	WndMain_UpdateWindows(W_SCENE);
}

// a straight prism: the dragged face, a copy of it moved out, and a side for each edge
Brush *SelectTool::Extrude(float height)
{
	std::vector<vec3> pts = FacePoints(dragFace);
	if (pts.size() < 3)
		return nullptr;

	vec3 mid(0);
	for (vec3 &p : pts)
	{
		for (int i = 0; i < 3; i++)
			if (fabs(p[i] - roundf(p[i])) < 0.01f)
				p[i] = roundf(p[i]);
		mid += p;
	}
	mid /= (float)pts.size();

	Brush *b = new Brush();
	b->owner = dragFace->owner->owner;

	Face *top = new Face(b);
	top->texdef = dragFace->texdef;
	top->plane = dragFace->plane;
	top->plane.Translate(grabNormal * height);

	Face *bottom = new Face(b);
	bottom->texdef = dragFace->texdef;
	bottom->plane.FromPoints(vec3(dragFace->plane.pts[2]), vec3(dragFace->plane.pts[1]), vec3(dragFace->plane.pts[0]));

	for (size_t i = 0; i < pts.size(); i++)
	{
		vec3 p0 = pts[i], p1 = pts[(i + 1) % pts.size()];
		vec3 out = CrossProduct(p1 - p0, grabNormal);
		if (glm::length(out) < 0.01f)
			continue;
		if (glm::dot(out, p0 - mid) < 0)
			out = -out;
		Face *side = new Face(b);
		side->texdef = dragFace->texdef;
		side->plane.FromPoints(p0, p1, p0 + grabNormal * 64.0f);
		if (glm::dot(vec3(side->plane.normal), out) < 0)
			side->plane.FromPoints(p1, p0, p0 + grabNormal * 64.0f);
	}

	if (!b->Build())
	{
		delete b;
		return nullptr;
	}
	return b;
}

float SelectTool::BrushDepthAlong(Brush *b, const vec3 &n, const vec3 &p0)
{
	float lowest = 0;
	for (Face *f = b->faces; f; f = f->fnext)
	{
		if (!f->HasWinding())
			continue;
		Winding &w = f->GetWinding();
		for (int i = 0; i < w.Count(); i++)
			lowest = min(lowest, glm::dot(n, vec3(w.Vertex(i)->point) - p0));
	}
	return -lowest;
}

// cut the dragged face's brush in two, parallel to the face and sliceDepth in from it. one undo step
void SelectTool::SliceBrush()
{
	Brush *b = dragFace ? dragFace->owner : nullptr;
	if (!b || sliceDepth <= 0)
		return;
	vec3 p0 = vec3(dragFace->plane.pts[0]) - grabNormal * sliceDepth;
	vec3 p1 = vec3(dragFace->plane.pts[1]) - grabNormal * sliceDepth;
	vec3 p2 = vec3(dragFace->plane.pts[2]) - grabNormal * sliceDepth;

	Selection::DeselectAllFaces();
	Selection::DeselectAll();
	Selection::SelectBrushSorted(b);
	CmdBrushClip *cmd = new CmdBrushClip();
	cmd->SetSide(CmdBrushClip::clipside::CLIP_BOTH);
	cmd->StartBrushes(&g_brSelectedBrushes);
	cmd->SetPoints(p0, p1, p2);
	g_cmdQueue.Complete(cmd);
}

void SelectTool::FinishFaceDrag()
{
	if (faceDrag == FD_PENDING)
		TrySelect(0, clickOrg, clickRay, selFlags);	// never moved: just a click
	else if (faceDrag == FD_MOVE)
	{
		g_cmdQueue.Complete(cmdShift);
		cmdShift = nullptr;
	}
	else if (!newBrush && sliceDepth > 0)
	{
		SliceBrush();
		sliceDepth = 0;
	}
	else if (newBrush)
	{
		Selection::DeselectAllFaces();
		Selection::DeselectAll();
		CmdAddRemove *cmdAR = new CmdAddRemove();
		cmdAR->AddedBrush(newBrush);
		g_cmdQueue.Complete(cmdAR);
		cmdAR->Select();
		newBrush = nullptr;
	}
	faceDrag = FD_NONE;
	s_preview.clear();
	s_hover.clear();
	WndMain_UpdateWindows(W_SCENE);
}

static void DrawPoly(int mode, const std::vector<vec3> &pts)
{
	glBegin(mode);
	for (const vec3 &p : pts)
		glVertex3fv(&p[0]);
	glEnd();
}

void SelectTool::DrawFaceDrag()
{
	if (s_hover.empty() && s_preview.empty())
		return;

	glPushAttrib(GL_ALL_ATTRIB_BITS);
	glDisable(GL_TEXTURE_2D);
	glDisable(GL_CULL_FACE);
	glEnable(GL_DEPTH_TEST);
	glDepthFunc(GL_LEQUAL);
	glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

	glColor4f(1.0f, 0.55f, 0.04f, 0.25f);
	if (!s_hover.empty())
		DrawPoly(GL_POLYGON, s_hover);
	for (auto &face : s_preview)
		DrawPoly(GL_POLYGON, face);

	glDisable(GL_DEPTH_TEST);
	glLineWidth(2);
	glColor4f(1.0f, 0.55f, 0.04f, 1.0f);
	if (!s_hover.empty())
		DrawPoly(GL_LINE_LOOP, s_hover);
	for (auto &face : s_preview)
		DrawPoly(GL_LINE_LOOP, face);
	glPopAttrib();
}

bool SelectTool::Input2D(UINT uMsg, WPARAM wParam, LPARAM lParam, GridView &v, WndGrid &vWnd)
{
	int x, y;
	vec3 rayOrg, rayEnd;
	vWnd.GetMsgXY(lParam, x, y);

	switch (uMsg)
	{
	//case WM_COMMAND:
	//	return InputCommand(wParam);
	case WM_LBUTTONDOWN:
	case WM_LBUTTONDBLCLK:
		if (!(wParam & MK_SHIFT)) return false;
		SetCapture(vWnd.wHwnd);
		hot = true;
		v.ScreenToWorld(x, y, rayOrg);

		// can't select faces in 2d view, but we do select entities first for ease of use reasons
		selFlags = SF_ENTITIES_FIRST;
		if (AltDown())
			selFlags |= SF_CYCLE;
		if (uMsg == WM_LBUTTONDBLCLK)
			selFlags |= SF_EXPAND;

		rayOrg[v.GetAxis()] = g_cfgEditor.MapSize / 2;
		rayEnd[v.GetAxis()] = -1;

		TrySelect(wParam, rayOrg, rayEnd, selFlags);
		return true;
	case WM_LBUTTONUP:
		if (!hot) return false;
		hot = false;
		if (!(wParam & (MK_LBUTTON | MK_RBUTTON | MK_MBUTTON)))
			ReleaseCapture();
		return true;
	}
	return false;
}

bool SelectTool::Input1D(UINT uMsg, WPARAM wParam, LPARAM lParam, ZView &v, WndZChecker &vWnd)
{
	int x, y;
	vec3 point;
	vWnd.GetMsgXY(lParam, x, y);

	switch (uMsg)
	{
	//case WM_COMMAND:
	//	return InputCommand(wParam);
	case WM_LBUTTONDOWN:
		if (!(wParam & MK_SHIFT)) return false;
		hot = true;
		SetCapture(vWnd.wHwnd);
		v.ScreenToWorld(x, y, point);

		Selection::Point(point, 0);
		return true;

	case WM_LBUTTONUP:
		if (!hot) return false;
		hot = false;
		if (!(wParam & (MK_LBUTTON | MK_RBUTTON | MK_MBUTTON)))
			ReleaseCapture();
		return true;
	}
	return false;
}

bool SelectTool::Input(UINT uMsg, WPARAM wParam, LPARAM lParam)
{
	if (faceDrag != FD_NONE)
		return true;	// nothing else may edit the map mid-drag

	// show or hide the face highlight as soon as Shift changes, without a mouse move
	if ((uMsg == WM_KEYDOWN || uMsg == WM_KEYUP) && wParam == VK_SHIFT && !hot)
	{
		POINT pt;
		RECT rc;
		GetCursorPos(&pt);
		if (uMsg == WM_KEYDOWN && !Tool::ModalTool() && WndMain_WindowForPoint(pt) == g_hwndCamera)
		{
			ScreenToClient(g_hwndCamera, &pt);
			GetClientRect(g_hwndCamera, &rc);
			Hover(pt.x, rc.bottom - 1 - pt.y, g_vCamera);
		}
		else
			ClearHover();
		return false;
	}

	if (uMsg != WM_COMMAND)
		return false;

	return InputCommand(wParam);
}

/*
===========
SelectTool::TrySelect

buttons == wParam
===========
*/
bool SelectTool::TrySelect(int buttons, const vec3 origin, const vec3 dir, int &flags)
{
	if (!(flags & SF_FACES) || 
		(flags & SF_FACES && flags & SF_EXCLUSIVE))
		Selection::DeselectAllFaces();

	if ((flags & SF_FACES) && (Selection::g_selMode != sel_face))
	{
		Selection::DeselectAll();
		Selection::g_selMode = sel_face;
	}

	int newflags;
	newflags = Selection::Ray(origin, dir, flags);
	if (newflags && !(flags & (SF_SELECTED|SF_UNSELECTED)))
	{
		flags = newflags;
		return true;
	}
	return false;
}

bool SelectTool::InputCommand(WPARAM w)
{
	switch (LOWORD(w))
	{
	case ID_SELECTION_INVERT:
		Selection::Invert();
		return true;
	
	// lunaran - back and forth face<->brush conversion
	case ID_SELECTION_FACESTOBRUSHESPARTIAL:
		Selection::FacesToBrushes(true);
		return true;
	case ID_SELECTION_FACESTOBRUSHESCOMPLETE:
		Selection::FacesToBrushes(false);
		return true;
	case ID_SELECTION_BRUSHESTOFACES:
		Selection::BrushesToFaces();
		return true;

	case ID_SELECTION_SELECTCOMPLETETALL:
		Selection::CompleteTall();
		return true;
	case ID_SELECTION_SELECTTOUCHING:
		Selection::Touching();
		return true;
	case ID_SELECTION_SELECTPARTIALTALL:
		Selection::PartialTall();
		return true;
	case ID_SELECTION_SELECTINSIDE:
		Selection::Inside();
		return true;

	case ID_SELECTION_SELECTALL:	// sikk - Select All
		// lunaran FIXME: ensure this works in the entity edit fields
		Selection::SelectAll();
		return true;
	case ID_SELECTION_SELECTALLTYPE:	// sikk - Select All Type
		Selection::AllType();
		return true;
	case ID_SELECTION_SELECTMATCHINGTEXTURES:	// sikk - Select Matching Textures
		Selection::MatchingTextures();
		return true;
	case ID_SELECTION_SELECTMATCHINGKEYVALUE:	// sikk - Select Matching Key/Value
		DoFindKeyValue();
		return true;
	case ID_SELECTION_SELECTCONNECTED:	// Radiant-style: whole target chain; with faces selected, their surface
		if (!Selection::faces.empty())
			Selection::ConnectedFaces(false);
		else
			Selection::Connected();
		return true;
	case ID_SELECTION_CONNECTEDFACESTEX:
		Selection::ConnectedFaces(true);
		return true;
	case ID_SELECTION_CONNECTEDSURFACE:
		Selection::ConnectedFaces(false);
		return true;
	case ID_SELECTION_GROWFACES:	// from a menu: Shift held when clicking means any texture
		Selection::GrowFaces(GetKeyState(VK_SHIFT) < 0);
		WndMain_UpdateWindows(W_SCENE | W_SURF);
		return true;
	case ID_SELECTION_SHRINKFACES:
		Selection::ShrinkFaces(GetKeyState(VK_SHIFT) < 0);
		WndMain_UpdateWindows(W_SCENE | W_SURF);
		return true;
	case ID_SELECTION_SIMILAR_TEX:
	case ID_SELECTION_SIMILAR_FACING:
	case ID_SELECTION_SIMILAR_SIZE:
	case ID_SELECTION_SIMILAR_TEXFACING:
		Selection::SelectSimilar(LOWORD(w) - ID_SELECTION_SIMILAR_TEX);
		WndMain_UpdateWindows(W_SCENE | W_SURF);
		return true;
	}
	return false;
}

