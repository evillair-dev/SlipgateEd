//==============================
//	CmdHollow.cpp
//==============================

#include "pre.h"
#include "qe3.h"
#include "csg.h"
#include "CmdHollow.h"
#include <algorithm>

CmdHollow::CmdHollow(bool noOverlapIn, bool outwardIn) :
	Command(outwardIn ? "CSG Make Room" : noOverlapIn ? "CSG Hollow (No Overlap)" : "CSG Hollow"), noOverlap(noOverlapIn), outward(outwardIn)
{
	selectOnDo = true;
	selectOnUndo = true;
	modifiesSelection = true;
}

void CmdHollow::UseBrush(Brush *br)
{
	assert(br);
	assert(state == LIVE || state == NOOP);

	if (br->owner->IsPoint())
		CmdError("Can't hollow a point entity");
	else if (!br->IsHidden())
		brHollowed.push_back(br);

	state = LIVE;
}

void CmdHollow::UseBrushes(Brush *brList)
{
	for (Brush *br = brList->Next(); br != brList; br = br->Next())
		UseBrush(br);
}

//==============================

// a copy of the brush with every side pushed out one grid step, cut along the brush's own
// sides. Floor and ceiling are cut first so they stay whole, the walls stand between them
void CmdHollow::MakeRoom(Brush *br)
{
	Brush *rest = br->Clone();
	for (Face *f = rest->faces; f; f = f->fnext)
		f->plane.Translate(vec3(f->plane.normal * (double)g_qeglobals.d_nGridSize));
	if (!rest->Build())
	{
		delete rest;
		CmdError("Can't make a room out of this brush");
	}

	std::vector<Face*> sides;
	for (Face *f = br->faces; f; f = f->fnext)
		if (f->HasWinding())
			sides.push_back(f);
	std::stable_sort(sides.begin(), sides.end(), [](const Face *a, const Face *b) {
		return (fabs(a->plane.normal[2]) > 0.99) > (fabs(b->plane.normal[2]) > 0.99); });

	for (Face *f : sides)
	{
		Brush *wall = nullptr, *inside = nullptr;
		CSG::SplitBrushByFace(rest, f, &wall, &inside);
		if (wall)
		{	// the side seen from inside the room keeps the texture that side of the brush had
			for (Face *wf = wall->faces; wf; wf = wf->fnext)
				if (wf->plane.EqualTo(&f->plane, true))
					wf->texdef = f->texdef;
			wall->Build();
			cmdAR.AddedBrush(wall);
		}
		delete rest;
		rest = inside;
		if (!rest)
			break;
	}
	delete rest;	// the room itself
	cmdAR.RemovedBrush(br);
}

void CmdHollow::Do_Impl()
{
	Face *f, *split;
	vec3 move;
	Brush *front;// , *back;

	for (auto brIt = brHollowed.begin(); brIt != brHollowed.end(); ++brIt)
	{
		Brush *br = *brIt;
		if (outward)
		{
			MakeRoom(br);
			continue;
		}
		Brush *rest = nullptr;	// noOverlap: the part no wall has claimed yet (not in the scene)
		for (f = br->faces; f; f = f->fnext)
		{
			split = f->Clone();
			move = f->plane.normal * (double)g_qeglobals.d_nGridSize;
			split->plane.Translate(-move);

			if (noOverlap)
			{
				Brush *back = nullptr;
				CSG::SplitBrushByFace(rest ? rest : br, split, &front, &back);
				delete rest;
				rest = back;
			}
			else
				CSG::SplitBrushByFace(br, split, &front);
			delete split;
			if (front)
				cmdAR.AddedBrush(front);
			if (noOverlap && !rest)
				break;	// nothing left inside: the walls already fill the brush
		}
		delete rest;
		cmdAR.RemovedBrush(br);
	}
	cmdAR.Do();
}

void CmdHollow::Undo_Impl()
{
	cmdAR.Undo();
}

void CmdHollow::Redo_Impl()
{
	cmdAR.Redo();
}

void CmdHollow::Sel_Impl()
{
	cmdAR.Select();
}


