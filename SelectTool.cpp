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
#include "CmdCompound.h"
#include "Groups.h"
#include <array>
#include <map>
#include <set>

// copies rather than pointers, so nothing dangles if the map changes
static std::vector<vec3> s_hover;
static std::vector<std::vector<vec3>> s_preview;
static void DrawPoly(int mode, const std::vector<vec3> &pts);
static char s_label[32];	// distance shown beside a 2D face drag
static vec3 s_labelPos;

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

		if (uMsg == WM_LBUTTONDOWN && !AltDown() && !Tool::ModalTool() && (wParam & MK_CONTROL) &&
			Selection::g_selMode == sel_face && !Selection::faces.empty())
		{	// faces selected: dragging one of them pulls all of them out together
			trace_t ft = Selection::TestRay(v.GetOrigin(), ray, SF_CAMERA);
			if (ft.face && std::find(Selection::faces.begin(), Selection::faces.end(), ft.face) != Selection::faces.end())
			{
				faceDrag = FD_PENDING;
				multi = true;
				dragMakesBrush = true;
				dragFace = ft.face;
				clickOrg = v.GetOrigin();
				clickRay = ray;
				grab = v.GetOrigin() + glm::normalize(ray) * ft.dist;
				grabNormal = glm::normalize(vec3(ft.face->plane.normal));
				return true;
			}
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
	DragFaceDist(dist);
}

// dist = how far along the face normal the mouse is from the grab point
void SelectTool::DragFaceDist(float dist)
{
	if (fabs(dist) > 8192)
		return;
	if (multi && faceDrag == FD_NEW)
	{	// every selected face, together: the distance steps in whole grid units along the normal
		for (Brush *b : newBrushes)
			delete b;
		newBrushes.clear();
		s_preview.clear();
		s_label[0] = 0;
		const float g = (float)g_qeglobals.d_nGridSize;
		float dd = roundf(dist / g) * g;
		if (fabs(dd) > g * 0.5f)
			newBrushes = ExtrudeFaces(dd);
		multiSlice = 0;
		if (!newBrushes.empty())
		{
			sprintf(s_label, "%+g", dd);
			s_labelPos = grab + grabNormal * dd;
		}
		for (Brush *b : newBrushes)
			for (Face *f = b->faces; f; f = f->fnext)
				s_preview.push_back(FacePoints(f));
		WndMain_UpdateWindows(W_SCENE);
		return;
	}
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
		s_label[0] = 0;
		vec3 mid(0);
		{
			std::vector<vec3> fp = FacePoints(dragFace);
			for (vec3 &p : fp)
				mid += p;
			if (!fp.empty())
				mid /= (float)fp.size();
		}
		const float least = min(0.5f, g_qeglobals.d_nGridSize * 0.5f);
		if (height > least)
		{
			newBrush = Extrude(delta);
			if (newBrush)
			{
				sprintf(s_label, "+%g", height);
				s_labelPos = mid + grabNormal * height;
			}
		}
		else if (height < -least && dragFace->owner)
		{	// dragging inward: the brush is cut in two at that depth (shown as the face moved in)
			float room = BrushDepthAlong(dragFace->owner, grabNormal, vec3(dragFace->plane.pts[0]));
			if (-height < room - least)
			{
				sliceDepth = -height;
				sprintf(s_label, "-%g", sliceDepth);
				s_labelPos = mid - grabNormal * sliceDepth;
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
Brush *SelectTool::Extrude(const vec3 &move)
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

	// move is a grid step, not necessarily along the normal, so every new point stays on the grid.
	// planes are built from the (snapped) face corners rather than the face's own plane points
	vec3 n = grabNormal;
	bool planeOk = false;
	auto planeFrom = [&](Plane &pl, const vec3 &off, const vec3 &want)
	{
		for (size_t i = 0; i < pts.size() && !planeOk; i++)
		{
			vec3 a = pts[i] + off, c = pts[(i + 1) % pts.size()] + off, d = pts[(i + 2) % pts.size()] + off;
			if (!pl.FromPoints(a, c, d))
				continue;
			if (glm::dot(vec3(pl.normal), want) < 0)
				pl.FromPoints(d, c, a);
			planeOk = true;
		}
		bool ok = planeOk;
		planeOk = false;
		return ok;
	};

	Face *top = new Face(b);
	top->texdef = dragFace->texdef;
	Face *bottom = new Face(b);
	bottom->texdef = dragFace->texdef;
	if (!planeFrom(top->plane, move, n) || !planeFrom(bottom->plane, vec3(0), -n))
	{
		delete b;
		return nullptr;
	}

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
		side->plane.FromPoints(p0, p1, p0 + move);
		if (glm::dot(vec3(side->plane.normal), out) < 0)
			side->plane.FromPoints(p1, p0, p0 + move);

		// keep the source brush's own texture on the side that faces the same way
		float bestDot = 0.9f;
		for (Face *src = dragFace->owner->faces; src; src = src->fnext)
		{
			float d = glm::dot(vec3(src->plane.normal), vec3(side->plane.normal));
			if (src != dragFace && d > bestDot)
			{
				bestDot = d;
				side->texdef = src->texdef;
			}
		}
	}

	if (!b->Build())
	{
		delete b;
		return nullptr;
	}
	return b;
}

// a plane through three corners of a polygon, facing the way 'want' says
static bool CornerPlane(Plane &pl, const std::vector<vec3> &pts, const vec3 &want)
{
	for (size_t i = 0; i < pts.size(); i++)
	{
		vec3 a = pts[i], c = pts[(i + 1) % pts.size()], d = pts[(i + 2) % pts.size()];
		if (!pl.FromPoints(a, c, d))
			continue;
		if (glm::dot(vec3(pl.normal), want) < 0)
			pl.FromPoints(d, c, a);
		return true;
	}
	return false;
}

/*
every selected face is pulled out along its normal by d, and the pieces stay joined: a corner two faces
share moves along the miter of their normals, so both new brushes reach the same point, and the corner
steps snap to the grid together. each edge two pieces share gets one plane both use, textured skip.
one brush per face: a curved band isn't convex
*/
std::vector<Brush*> SelectTool::ExtrudeFaces(float d)
{
	typedef std::array<long long, 3> Key;
	auto keyOf = [](const vec3 &p) { return Key{ llroundf(p.x * 64), llroundf(p.y * 64), llroundf(p.z * 64) }; };
	const float grid = (float)g_qeglobals.d_nGridSize;

	struct Piece { Face *f; std::vector<vec3> pts; std::vector<Key> keys; vec3 n; };
	std::vector<Piece> pieces;
	std::map<Key, vec3> pos;
	std::map<Key, std::vector<vec3>> normals;
	std::map<std::pair<Key, Key>, int> edgeUse;

	for (Face *f : Selection::faces)
	{
		if (!f->owner || f->owner->owner->IsPoint() || !f->HasWinding())
			continue;
		Piece pc;
		pc.f = f;
		pc.pts = FacePoints(f);
		if (pc.pts.size() < 3)
			continue;
		pc.n = glm::normalize(vec3(f->plane.normal));
		for (vec3 &p : pc.pts)
		{
			for (int i = 0; i < 3; i++)
				if (fabs(p[i] - roundf(p[i])) < 0.01f)
					p[i] = roundf(p[i]);
			Key k = keyOf(p);
			pc.keys.push_back(k);
			pos[k] = p;
			std::vector<vec3> &ns = normals[k];
			bool have = false;
			for (vec3 &o : ns)
				have = have || glm::dot(o, pc.n) > 0.9999f;
			if (!have && ns.size() < 6)
				ns.push_back(pc.n);
		}
		for (size_t i = 0; i < pc.keys.size(); i++)
		{
			Key a = pc.keys[i], b = pc.keys[(i + 1) % pc.keys.size()];
			edgeUse[a < b ? std::make_pair(a, b) : std::make_pair(b, a)]++;
		}
		pieces.push_back(pc);
	}
	std::vector<Brush*> out;
	for (Brush *c : coreBrushes)
		delete c;
	coreBrushes.clear();
	coreOrig.clear();
	if (pieces.empty())
		return out;
	if (d < 0)
		for (Piece &pc : pieces)	// can't go in further than the brush is deep
			if (-d >= BrushDepthAlong(pc.f->owner, pc.n, pc.pts[0]) - grid * 0.5f)
				return out;
	const float sgn = d > 0 ? 1.0f : -1.0f;

	// where each shared corner goes
	std::map<Key, vec3> moved;
	for (auto &kv : normals)
	{
		const std::vector<vec3> &ns = kv.second;
		// least squares: every face's normal . m = d, with a light pull toward the average normal so
		// nearly parallel normals (a twisted or curved surface) can't blow the corner up
		vec3 avg(0);
		for (const vec3 &nn : ns)
			avg += nn;
		avg = glm::length(avg) > 0.001f ? glm::normalize(avg) : ns[0];
		const double mu = 1e-3;
		double A[3][4];
		for (int r = 0; r < 3; r++)
		{
			for (int c = 0; c < 3; c++)
			{
				double v = (r == c) ? mu : 0.0;
				for (const vec3 &nn : ns)
					v += (double)nn[r] * nn[c];
				A[r][c] = v;
			}
			double rhs = mu * d * avg[r];
			for (const vec3 &nn : ns)
				rhs += (double)nn[r] * d;
			A[r][3] = rhs;
		}
		for (int c = 0; c < 3; c++)		// gauss-jordan, partial pivot
		{
			int piv = c;
			for (int r = c + 1; r < 3; r++)
				if (fabs(A[r][c]) > fabs(A[piv][c]))
					piv = r;
			for (int j = 0; j < 4; j++)
				std::swap(A[c][j], A[piv][j]);
			for (int r = 0; r < 3; r++)
			{
				if (r == c)
					continue;
				double fct = A[r][c] / A[c][c];
				for (int j = c; j < 4; j++)
					A[r][j] -= fct * A[c][j];
			}
		}
		vec3 m((float)(A[0][3] / A[0][0]), (float)(A[1][3] / A[1][1]), (float)(A[2][3] / A[2][2]));
		float len = glm::length(m);
		if (len > 3 * fabs(d))
			m *= 3 * fabs(d) / len;	// a very sharp corner: don't spike
		// a corner already on the grid moves by a whole grid step; shared corners get the same result from both faces
		// a corner that was off the grid (a twisted or clipped face) lands on a grid point
		const vec3 &p0 = pos[kv.first];
		vec3 w = p0;
		for (int i = 0; i < 3; i++)
		{
			bool onGrid = fabs(p0[i] - roundf(p0[i] / grid) * grid) < 0.01f;
			w[i] = onGrid ? p0[i] + roundf(m[i] / grid) * grid : roundf((p0[i] + m[i]) / grid) * grid;
		}
		moved[kv.first] = w;
	}

	Texture *dummy = nullptr;
	(void)dummy;
	for (Piece &pc : pieces)
	{
		std::vector<vec3> top;
		vec3 mid(0);
		for (size_t i = 0; i < pc.pts.size(); i++)
		{
			top.push_back(moved[pc.keys[i]]);
			mid += pc.pts[i] + top.back();
		}
		mid /= (float)(pc.pts.size() * 2);

		Brush *b = new Brush();
		b->owner = pc.f->owner->owner;
		bool ok = true;

		Face *ft = new Face(b);
		ft->texdef = pc.f->texdef;
		Face *fb = new Face(b);
		fb->texdef = pc.f->texdef;
		ok = CornerPlane(ft->plane, top, pc.n * sgn) && CornerPlane(fb->plane, pc.pts, -pc.n * sgn);

		for (size_t i = 0; ok && i < pc.pts.size(); i++)
		{
			size_t j = (i + 1) % pc.pts.size();
			Key ka = pc.keys[i], kb = pc.keys[j];
			bool aLow = ka < kb;
			Key lo = aLow ? ka : kb;
			vec3 pLo = pos[lo], pHi = pos[aLow ? kb : ka], qLo = moved[lo];
			Face *side = new Face(b);
			bool shared = edgeUse[ka < kb ? std::make_pair(ka, kb) : std::make_pair(kb, ka)] > 1;

			// going in, a free edge next to a face that isn't selected follows that face, so the pieces
			// fill the old brush exactly
			Face *adj = nullptr;
			if (d < 0 && !shared)
				for (Face *o = pc.f->owner->faces; o && !adj; o = o->fnext)
				{
					if (o == pc.f || std::find(Selection::faces.begin(), Selection::faces.end(), o) != Selection::faces.end())
						continue;
					const vec3 on = glm::normalize(vec3(o->plane.normal));
					if (fabs(glm::dot(on, pLo) - o->plane.dist) < 0.05f && fabs(glm::dot(on, pHi) - o->plane.dist) < 0.05f)
						adj = o;
				}
			if (adj)
			{
				side->plane = adj->plane;
				side->texdef = adj->texdef;
				continue;
			}
			if (!side->plane.FromPoints(pLo, pHi, qLo))
			{
				ok = false;
				break;
			}
			if (glm::dot(vec3(side->plane.normal), mid) > side->plane.dist)
				side->plane.FromPoints(qLo, pHi, pLo);

			side->texdef = pc.f->texdef;
			if (shared)
				side->texdef.Set("skip");
			else
			{
				float best = 0.5f;
				for (Face *src = pc.f->owner->faces; src; src = src->fnext)
				{
					float dt = glm::dot(vec3(src->plane.normal), vec3(side->plane.normal));
					if (src != pc.f && dt > best)
					{
						best = dt;
						side->texdef = src->texdef;
					}
				}
			}
		}
		if (!ok || !b->Build())
		{
			delete b;
			for (Brush *o : out)
				delete o;
			out.clear();
			return out;
		}
		out.push_back(b);
	}

	if (d < 0)
	{	// what is left of each brush: the same planes, with the selected faces pulled in
		std::set<Brush*> seen;
		for (Piece &pc : pieces)
		{
			Brush *orig = pc.f->owner;
			if (seen.count(orig))
				continue;
			seen.insert(orig);
			Brush *core = new Brush();
			core->owner = orig->owner;
			for (Face *f = orig->faces; f; f = f->fnext)
			{
				Face *nf = new Face(core, f);
				for (Piece &q : pieces)
					if (q.f == f)
					{
						nf->plane.Translate(q.n * d);
						nf->texdef.Set("skip");
					}
			}
			if (!core->Build())
			{
				delete core;
				for (Brush *c : coreBrushes)
					delete c;
				coreBrushes.clear();
				coreOrig.clear();
				for (Brush *o : out)
					delete o;
				out.clear();
				return out;
			}
			coreBrushes.push_back(core);
			coreOrig.push_back(orig);
		}
	}
	return out;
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
	s_label[0] = 0;
	if (faceDrag == FD_PENDING)
		TrySelect(0, clickOrg, clickRay, selFlags);	// never moved: just a click
	else if (faceDrag == FD_MOVE)
	{
		g_cmdQueue.Complete(cmdShift);
		cmdShift = nullptr;
	}
	else if (multi)
	{
		if (!newBrushes.empty())
		{
			std::vector<Brush*> made = newBrushes;
			newBrushes.clear();
			std::vector<Brush*> cores = coreBrushes, origs = coreOrig;
			coreBrushes.clear();
			coreOrig.clear();
			Selection::DeselectAllFaces();
			Selection::DeselectAll();
			Selection::g_selMode = sel_brush;
			CmdAddRemove *ar = new CmdAddRemove();
			for (Brush *o : origs)
				ar->RemovedBrush(o);
			ar->AddedBrushes(made);
			if (!cores.empty())
				ar->AddedBrushes(cores);
			CmdCompound *cmp = new CmdCompound("Extrude Faces");
			cmp->Complete(ar);
			if (made.size() > 1 && g_cfgEditor.ExtrudeGroup)
				cmp->Complete(Groups::MakeGroupCmd(made, "Extrude"));
			g_cmdQueue.Complete(cmp);
			ar->Select();
		}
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
	drag2D = false;
	multi = false;
	multiSlice = 0;
	for (Brush *c : coreBrushes)
		delete c;
	coreBrushes.clear();
	coreOrig.clear();
	for (Brush *b : newBrushes)
		delete b;
	newBrushes.clear();
	s_preview.clear();
	s_hover.clear();
	WndMain_UpdateWindows(W_SCENE);
}

// the selected brush face seen edge-on under the mouse in a 2D view
Face *SelectTool::PickDragFace2D(int x, int y, GridView &v, vec3 &grabPoint)
{
	vec3 m;
	v.ScreenToWorld(x, y, m);
	const int ax = v.GetAxis(), du = v.DimU(), dv = v.DimV();
	float best = 48.0f / v.GetScale();	// grab range in pixels
	Face *found = nullptr;

	auto test = [&](Face *f)
	{
		if (!f->HasWinding() || fabs(vec3(f->plane.normal)[ax]) > 0.01f)
			return;
		std::vector<vec3> pts = FacePoints(f);
		if (pts.size() < 3)
			return;
		// the face is a line here: its two furthest apart points
		size_t ia = 0, ib = 0;
		float farthest = -1;
		for (size_t i = 0; i < pts.size(); i++)
			for (size_t j = i + 1; j < pts.size(); j++)
			{
				float dd = glm::distance(glm::vec2(pts[i][du], pts[i][dv]), glm::vec2(pts[j][du], pts[j][dv]));
				if (dd > farthest)
					farthest = dd, ia = i, ib = j;
			}
		glm::vec2 a(pts[ia][du], pts[ia][dv]), e = glm::vec2(pts[ib][du], pts[ib][dv]) - a;
		float len2 = glm::dot(e, e);
		if (len2 < 0.01f)
			return;
		float u = glm::dot(glm::vec2(m[du], m[dv]) - a, e) / len2;
		u = u < 0 ? 0 : (u > 1 ? 1 : u);
		glm::vec2 q = a + e * u;
		float dist = glm::distance(q, glm::vec2(m[du], m[dv]));
		if (dist < best)
		{
			best = dist;
			found = f;
			grabPoint = vec3(0);
			grabPoint[du] = q.x;
			grabPoint[dv] = q.y;
		}
	};
	if (Selection::g_selMode == sel_face)
	{	// faces selected in 3D: any of them seen edge-on
		for (Face *f : Selection::faces)
			if (f->owner && !f->owner->owner->IsPoint())
				test(f);
	}
	else
		for (Brush *b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = b->Next())
		{
			if (b->owner->IsPoint())
				continue;
			for (Face *f = b->faces; f; f = f->fnext)
				test(f);
		}
	return found;
}

void SelectTool::DrawFaceDrag2D()
{
	if (s_preview.empty())
		return;
	glPushAttrib(GL_ALL_ATTRIB_BITS);
	glDisable(GL_TEXTURE_2D);
	glDisable(GL_DEPTH_TEST);
	glDisable(GL_CULL_FACE);
	glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	glColor4f(1.0f, 0.55f, 0.04f, 0.22f);
	for (auto &face : s_preview)
		DrawPoly(GL_POLYGON, face);
	glLineWidth(2);
	glColor4f(1.0f, 0.55f, 0.04f, 1.0f);
	for (auto &face : s_preview)
		DrawPoly(GL_LINE_LOOP, face);
	if (s_label[0])
	{
		glColor3f(1.0f, 0.75f, 0.3f);
		glRasterPos3f(s_labelPos.x, s_labelPos.y, s_labelPos.z);
		glCallLists((GLsizei)strlen(s_label), GL_UNSIGNED_BYTE, s_label);
	}
	glPopAttrib();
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

	if (faceDrag != FD_NONE && drag2D)
	{	// Ctrl+Shift+drag on a selected face: pull it out (or cut it in) with a live distance
		if (uMsg == WM_MOUSEMOVE)
		{
			if (!(wParam & MK_LBUTTON)) return true;
			if (faceDrag == FD_PENDING)
			{
				if (abs(x - xDown) + abs(y - yDown) < 5) return true;
				faceDrag = FD_NEW;
			}
			vec3 m;
			v.ScreenToWorld(x, y, m);
			DragFaceDist(glm::dot(m - grab, grabNormal));
			return true;
		}
		if (uMsg == WM_LBUTTONUP)
		{
			FinishFaceDrag();
			hot = false;
			if (!(wParam & (MK_LBUTTON | MK_RBUTTON | MK_MBUTTON)))
				ReleaseCapture();
			return true;
		}
		return true;
	}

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

		if (uMsg == WM_LBUTTONDOWN && (wParam & MK_CONTROL) && !AltDown() && !Tool::ModalTool())
		{
			vec3 point;
			Face *picked = PickDragFace2D(x, y, v, point);
			if (picked)
			{
				faceDrag = FD_PENDING;
				drag2D = true;
				dragMakesBrush = true;
				multi = Selection::g_selMode == sel_face;
				dragFace = picked;
				xDown = x;
				yDown = y;
				grab = point;
				grabNormal = glm::normalize(vec3(picked->plane.normal));
				s_label[0] = 0;
				selFlags = SF_ENTITIES_FIRST;
				vec3 rayEnd2;
				clickOrg = rayOrg;
				clickOrg[v.GetAxis()] = g_cfgEditor.MapSize / 2;
				rayEnd2[v.GetAxis()] = -1;
				clickRay = rayEnd2;
				return true;
			}
		}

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

