//==============================
//	CmdHollow.cpp
//==============================

#include "pre.h"
#include "qe3.h"
#include "csg.h"
#include "CmdHollow.h"

CmdHollow::CmdHollow(bool noOverlapIn) : Command(noOverlapIn ? "CSG Hollow (No Overlap)" : "CSG Hollow"), noOverlap(noOverlapIn)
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

void CmdHollow::Do_Impl()
{
	Face *f, *split;
	vec3 move;
	Brush *front;// , *back;

	for (auto brIt = brHollowed.begin(); brIt != brHollowed.end(); ++brIt)
	{
		Brush *br = *brIt;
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


