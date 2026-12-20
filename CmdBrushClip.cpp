//==============================
//	CmdBrushClip.cpp
//==============================

#include "pre.h"
#include "qe3.h"
#include "csg.h"
#include "CmdBrushClip.h"
#include "winding.h"
#include "surface.h"

CmdBrushClip::CmdBrushClip() : side(CLIP_FRONT), pointsSet(false), segments(1), segmentsMade(0), inward(false), Command("Brush Clip")
{
	selectOnDo = true;
	selectOnUndo = true;
	modifiesSelection = true;
}

CmdBrushClip::~CmdBrushClip()
{
	if (state == LIVE)
		ClearSplitLists();

	// DONE and UNDONE have moved appropriate brushes into the CmdAddRemove lists,
	// so cmdAR's destructor is already taking care of those cases
}

void CmdBrushClip::StartBrushes(Brush *brList)
{
	// only allow setting the list once; if the selection list changes, the tool
	// can destroy the command and create a new one
	assert(state == NOOP);
	for (Brush* br = brList->Next(); br != brList; br = br->Next())
	{
		if (br->owner->IsPoint())
			continue;

		brIn.push_back(br);
		state = LIVE;
	}
}

void CmdBrushClip::SetPoints(vec3 p1, vec3 p2, vec3 p3)
{
	if (cp1 == p1 && cp2 == p2 && cp3 == p3)
		return;

	cp1 = p1;
	cp2 = p2;
	cp3 = p3;
	pointsSet = (VectorLength(CrossProduct(p1 - p2, p1 - p3)) > 0.1f);	// don't accept collinear points
	if (pointsSet)
		CreateSplitLists();
}

void CmdBrushClip::UnsetPoints()
{
	pointsSet = false;
	ClearSplitLists();
}

void CmdBrushClip::SetSide(clipside s)
{
	if (side == s)
		return;
	side = s;
	if (segments > 1 && pointsSet)
		CreateSplitLists();	// the rounding follows the side that is kept
}

void CmdBrushClip::SetInward(bool in)
{
	if (inward == in)
		return;
	inward = in;
	if (segments > 1 && pointsSet)
		CreateSplitLists();
}

void CmdBrushClip::SetSegments(int n)
{
	if (segments == n)
		return;
	segments = n;
	if (pointsSet)
		CreateSplitLists();
}

//==============================

void CmdBrushClip::CreateSplitLists()
{
	if (!pointsSet)
		CmdError("Tried to 3-point clip without 3 points");

	ClearSplitLists();
	segmentsMade = 0;

	Brush *f, *b;

	Face splitf;
	splitf.texdef = g_qeglobals.d_workTexDef;
	splitf.plane.FromPoints(cp1, cp2, cp3);

	for (auto brIt = brIn.begin(); brIt != brIn.end(); ++brIt)
	{
		CSG::SplitBrushByFace(*brIt, &splitf, &f, &b);
		assert(b || f);

		// a split keeps both halves flat, as the offcut of a round one isn't a brush
		if (segments > 1 && side != CLIP_BOTH && f && b)
		{
			Brush *&kept = (side == CLIP_FRONT) ? f : b;
			if (inward)
			{
				std::vector<Brush*> pieces;
				InwardCut(*brIt, kept, pieces);
				if (!pieces.empty())
				{
					delete kept;
					kept = nullptr;
					std::vector<Brush*> &dest = (side == CLIP_FRONT) ? brFront : brBack;
					dest.insert(dest.end(), pieces.begin(), pieces.end());
				}
			}
			else
			{
				Brush *round = RoundedCut(*brIt, kept);
				if (round)
				{
					delete kept;
					kept = round;
				}
			}
		}
		if (f)
		{
			assert(std::find(brFront.begin(), brFront.end(), f) == brFront.end());
			brFront.push_back(f);
		}
		if (b)
		{
			assert(std::find(brBack.begin(), brBack.end(), b) == brBack.end());
			brBack.push_back(b);
		}
	}
}

struct CmdBrushClip::EdgeCut
{
	vec3 v0, along, dir[2];
	float reach[2];
	Face *sides[2];
};

/*
==================
CmdBrushClip::FindCutEdge

true if the cut takes off exactly one edge of the brush that runs alongside it.
gives the corner, the edge direction, and for both faces at the edge the direction
into the face and how far the cut reaches along it
==================
*/
bool CmdBrushClip::FindCutEdge(Brush *original, Brush *flatKept, EdgeCut &e)
{

	const vec3 cut = glm::normalize(glm::cross(cp1 - cp2, cp1 - cp3));

	// which side of the cut stays
	float keep = 0;
	for (Face *face = flatKept->faces; face; face = face->fnext)
	{
		Winding &w = face->GetWinding();
		for (int i = 0; i < w.Count(); i++)
			keep += glm::dot(cut, w[i]->point - cp1);
	}
	const float keepSign = keep < 0 ? -1.0f : 1.0f;
	auto removed = [&](const vec3 &p) { return glm::dot(cut, p - cp1) * keepSign < -0.05f; };
	auto same = [](const vec3 &a, const vec3 &b) { return glm::length(a - b) < 0.1f; };

	// find the edge being cut off, its two faces, and make sure nothing else goes
	std::vector<vec3> gone;
	std::vector<Face*> sides;
	vec3 v0, v1;
	bool haveEdge = false;
	for (Face *face = original->faces; face; face = face->fnext)
	{
		Winding &w = face->GetWinding();
		for (int i = 0; i < w.Count(); i++)
		{
			const vec3 p = w[i]->point, q = w[(i + 1) % w.Count()]->point;
			if (removed(p) && std::none_of(gone.begin(), gone.end(), [&](const vec3 &g) { return same(g, p); }))
				gone.push_back(p);
			if (!removed(p) || !removed(q) || fabs(glm::dot(glm::normalize(q - p), cut)) > 0.001f)
				continue;
			if (!haveEdge)
			{
				v0 = p;
				v1 = q;
				haveEdge = true;
			}
			if ((same(p, v0) && same(q, v1)) || (same(p, v1) && same(q, v0)))
				sides.push_back(face);
			else
				return false;	// more than one edge
		}
	}
	if (!haveEdge || sides.size() != 2 || gone.size() != 2)
		return false;

	const vec3 along = glm::normalize(v1 - v0);

	// from the corner, the direction into each face and how far the cut reaches
	vec3 dir[2];
	float reach[2];
	for (int s = 0; s < 2; s++)
	{
		Winding &w = sides[s]->GetWinding();
		vec3 mid(0);
		for (int i = 0; i < w.Count(); i++)
			mid += w[i]->point;
		mid /= (float)w.Count();

		dir[s] = glm::normalize(glm::cross(vec3(sides[s]->plane.normal), along));
		if (glm::dot(dir[s], mid - v0) < 0)
			dir[s] = -dir[s];

		const float rate = glm::dot(cut, dir[s]);
		if (fabs(rate) < 0.001f)
			return false;
		reach[s] = -glm::dot(cut, v0 - cp1) / rate;
		if (reach[s] <= 0.1f)
			return false;
	}

	e.v0 = v0;
	e.along = along;
	for (int s = 0; s < 2; s++)
	{
		e.dir[s] = dir[s];
		e.reach[s] = reach[s];
		e.sides[s] = sides[s];
	}
	return true;
}

/*
==================
CmdBrushClip::RoundedCut

where the cut takes off exactly one edge that runs alongside it, replace the flat
face with up to 'segments' faces curving from one neighbouring face to the other.
each one is just another clip, so the brush stays convex. returns null if the cut
isn't of that kind
==================
*/
Brush *CmdBrushClip::RoundedCut(Brush *original, Brush *flatKept)
{
	EdgeCut e;
	if (!FindCutEdge(original, flatKept, e))
		return nullptr;

	const vec3 v0 = e.v0, along = e.along;
	const vec3 *dir = e.dir;
	const float *reach = e.reach;
	Face **sides = e.sides;

	// points along the curve, in distances along the two faces. with equal reach
	// this weighting makes a circular arc
	const float c = glm::clamp(glm::dot(dir[0], dir[1]), -0.999f, 0.999f);
	const float weight = sqrt((1.0f - c) * 0.5f);

	std::vector<glm::vec2> pts;
	pts.push_back(glm::vec2(0, reach[1]));
	for (int i = 1; i < segments; i++)
	{
		const float t = (float)i / segments;
		const float a = (1 - t) * (1 - t), m = 2 * t * (1 - t) * weight, z = t * t;
		vec3 p = v0 + (dir[0] * (reach[0] * a) + dir[1] * (reach[1] * z)) / (a + m + z);

		// snap to the working grid (points stay whole units), then back into the
		// cross section
		{
			// the grid only where it keeps the arc even, else whole units
			const vec3 g = glm::round(pointOnGrid(p));
			p = (glm::length(g - p) < 0.04f * 0.5f * (reach[0] + reach[1])) ? g : glm::round(p);
		}
		p -= along * glm::dot(along, p - v0);

		const float x = glm::dot(p - v0, dir[0]), y = glm::dot(p - v0, dir[1]);
		const glm::vec2 st((x - c * y) / (1 - c * c), (y - c * x) / (1 - c * c));
		if (st.x > 0.1f && st.x < reach[0] - 0.1f && st.y > 0.1f && st.y < reach[1] - 0.1f)
			pts.push_back(st);
	}
	pts.push_back(glm::vec2(reach[0], 0));

	// keep only points that leave it convex: snapping can make dents
	std::sort(pts.begin(), pts.end(), [](const glm::vec2 &a, const glm::vec2 &b) {
		return a.x < b.x || (a.x == b.x && a.y < b.y);
	});
	std::vector<glm::vec2> hull;
	for (const glm::vec2 &p : pts)
	{
		while (hull.size() > 1)
		{
			const glm::vec2 a = hull[hull.size() - 2], b = hull.back();
			if ((b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x) > 0.01f)
				break;
			hull.pop_back();
		}
		hull.push_back(p);
	}
	while (hull.size() > 1 && hull.back().y > hull[hull.size() - 2].y)
		hull.pop_back();
	if (hull.size() < 3)
		return nullptr;

	// clip the original brush once for every segment
	Brush *result = original->Clone();
	result->Build();
	for (size_t i = 0; i + 1 < hull.size(); i++)
	{
		const vec3 a = v0 + dir[0] * hull[i].x + dir[1] * hull[i].y;
		const vec3 b = v0 + dir[0] * hull[i + 1].x + dir[1] * hull[i + 1].y;

		Face splitf;
		splitf.texdef = g_qeglobals.d_workTexDef;
		splitf.plane.FromPoints(a, b, a + along * 128.0f);
		const bool cornerInFront = glm::dot(vec3(splitf.plane.normal), v0 - a) > 0;

		Brush *front = nullptr, *back = nullptr;
		CSG::SplitBrushByFace(result, &splitf, &front, &back);
		Brush *next = cornerInFront ? back : front;
		delete (cornerInFront ? front : back);
		delete result;
		if (!next)
			return nullptr;
		result = next;
	}

	// carry the texture around the curve, from one side face onto each segment in turn
	auto faceThrough = [&](const vec3 &a, const vec3 &b) -> Face* {
		for (Face *face = result->faces; face; face = face->fnext)
			if (face->plane.PointOn(a) && face->plane.PointOn(b) && face->plane.PointOn(a + along * 128.0f))
				return face;
		return nullptr;
	};
	Face *from = sides[1];	// the one the curve starts on
	TexDef td = from->texdef;
	for (size_t i = 0; i + 1 < hull.size(); i++)
	{
		Face *to = faceThrough(v0 + dir[0] * hull[i].x + dir[1] * hull[i].y,
							   v0 + dir[0] * hull[i + 1].x + dir[1] * hull[i + 1].y);
		if (!to)
			continue;
		Surface::WrapProjection(from, to, td);
		to->texdef = td;
		from = to;
	}
	result->Build();

	segmentsMade = std::max(segmentsMade, (int)hull.size() - 1);
	return result;
}

/*
==================
CmdBrushClip::InwardCut

the cut takes off one edge: instead of keeping the corner rounded off, carve a
curve into the brush centred on that edge. the result isn't convex, so the brush
is cut into one wedge per segment, each bounded by its own flat chord
==================
*/
void CmdBrushClip::InwardCut(Brush *original, Brush *flatKept, std::vector<Brush*> &out)
{
	EdgeCut e;
	if (!FindCutEdge(original, flatKept, e))
		return;

	const float c = glm::clamp(glm::dot(e.dir[0], e.dir[1]), -0.999f, 0.999f);
	const float phi = acos(c), sphi = sin(phi);
	if (sphi < 0.05f)
		return;

	// points of the curve, from the face the existing clip starts on
	std::vector<vec3> pts;
	pts.push_back(e.v0 + e.dir[1] * e.reach[1]);
	for (int i = 1; i < segments; i++)
	{
		const float t = (float)i / segments;
		const vec3 u = (e.dir[1] * (float)sin((1 - t) * phi) + e.dir[0] * (float)sin(t * phi)) / sphi;
		const float r = e.reach[1] + (e.reach[0] - e.reach[1]) * t;
		vec3 p = e.v0 + u * r;

		const vec3 g = glm::round(pointOnGrid(p));
		p = (glm::length(g - p) < 0.04f * 0.5f * (e.reach[0] + e.reach[1])) ? g : glm::round(p);
		p -= e.along * glm::dot(e.along, p - e.v0);
		if (glm::length(p - pts.back()) > 0.5f)
			pts.push_back(p);
	}
	const vec3 last = e.v0 + e.dir[0] * e.reach[0];
	if (glm::length(last - pts.back()) < 0.5f)
		pts.pop_back();
	pts.push_back(last);
	if (pts.size() < 3)
		return;

	// keep the half of a brush on the side of 'ref' of the plane through a, b, c
	auto keepSide = [](Brush *&br, const vec3 &a, const vec3 &b, const vec3 &c2, const vec3 &ref) {
		Face splitf;
		splitf.texdef = g_qeglobals.d_workTexDef;
		splitf.plane.FromPoints(a, b, c2);
		const bool positive = glm::dot(vec3(splitf.plane.normal), ref - a) > 0;

		Brush *front = nullptr, *back = nullptr;
		CSG::SplitBrushByFace(br, &splitf, &front, &back);
		Brush *next = positive ? front : back;
		delete (positive ? back : front);
		delete br;
		br = next;
		return br != nullptr;
	};

	const size_t pieces = pts.size() - 1;
	std::vector<Brush*> made;
	bool ok = true;
	for (size_t i = 0; i < pieces && ok; i++)
	{
		const vec3 mid = (pts[i] + pts[i + 1]) * 0.5f;
		Brush *br = original->Clone();
		br->Build();

		// the wedge between the lines to either end of the chord...
		if (i > 0)
			ok = keepSide(br, e.v0, e.v0 + e.along * 128.0f, pts[i], mid);
		if (ok && i + 1 < pieces)
			ok = keepSide(br, e.v0, e.v0 + e.along * 128.0f, pts[i + 1], mid);
		// ...and what's beyond the chord
		if (ok)
			ok = keepSide(br, pts[i], pts[i + 1], pts[i] + e.along * 128.0f, mid + (mid - e.v0) * 0.5f);
		if (ok)
			made.push_back(br);
	}
	if (!ok)
	{
		for (Brush *b : made)
			delete b;
		return;
	}

	// carry the texture around the curve, from one side face onto each chord in turn
	Face *from = e.sides[1];
	TexDef td = from->texdef;
	for (size_t i = 0; i < pieces; i++)
	{
		Face *to = nullptr;
		for (Face *face = made[i]->faces; face; face = face->fnext)
			if (face->plane.PointOn(pts[i]) && face->plane.PointOn(pts[i + 1]) && face->plane.PointOn(pts[i] + e.along * 128.0f))
			{
				to = face;
				break;
			}
		if (to)
		{
			Surface::WrapProjection(from, to, td);
			to->texdef = td;
			from = to;
		}
		// the faces where wedges touch each other are never seen
		for (Face *face = made[i]->faces; face; face = face->fnext)
		{
			if (!face->plane.PointOn(e.v0) || !face->plane.PointOn(e.v0 + e.along * 128.0f))
				continue;
			for (size_t k = 1; k < pieces; k++)
				if ((k == i || k == i + 1) && face->plane.PointOn(pts[k]))
					face->texdef.Set("skip");
		}
		made[i]->Build();
	}

	segmentsMade = std::max(segmentsMade, (int)pieces);
	out = made;
}


void CmdBrushClip::ClearSplitLists()
{
	for (auto brIt = brFront.begin(); brIt != brFront.end(); ++brIt)
		delete (*brIt);
	brFront.clear();

	for (auto brIt = brBack.begin(); brIt != brBack.end(); ++brIt)
		delete (*brIt);
	brBack.clear();
}

void CmdBrushClip::Do_Impl()
{
	cmdAR.RemovedBrushes(brIn);
	if (side == CLIP_FRONT || side == CLIP_BOTH)
		cmdAR.AddedBrushes(brFront);
	if (side == CLIP_BACK || side == CLIP_BOTH)
		cmdAR.AddedBrushes(brBack);

	cmdAR.Do();
}

void CmdBrushClip::Undo_Impl()
{
	cmdAR.Undo();
}

void CmdBrushClip::Redo_Impl()
{
	cmdAR.Redo();
}

void CmdBrushClip::Sel_Impl()
{
	cmdAR.Select();
}


