//==============================
//	CmdClone.cpp
//==============================

#include "pre.h"
#include "qe3.h"
#include "CmdClone.h"
#include "Groups.h"
#include "select.h"
#include <glm/gtc/matrix_transform.hpp>

CmdClone::CmdClone(Brush *brList, const vec3 offset) : Command("Clone")
{
	selectOnDo = true;
	modifiesSelection = true;
	Clone(brList, offset);
	state = LIVE;
}

CmdClone::CmdClone(Brush *brList, const vec3 offset, int count) : Command("Array")
{
	selectOnDo = true;
	modifiesSelection = true;
	for (Brush *b = brList->Next(); b != brList; b = b->Next())
		sources.push_back(b);
	for (int i = 1; i <= count; i++)
		Clone(brList, offset * (float)i);
	state = LIVE;
}

CmdClone::~CmdClone()
{
}

void CmdClone::Clone(Brush *brList, const vec3 offset)
{
	Brush	*n;
	Entity	*e, *laste;
	std::map<int, int> made;	// a copy of a group is a group of its own

	laste = nullptr;

	for (Brush *b = brList->Next(); b != brList; b = b->Next())
	{
		mat4 mat = glm::translate(mat4(1), offset);

		// lunaran TODO: "copy within entity" parameter
		if (b->owner != laste)		// selections are sorted by entity
		{
			if (b->owner->IsWorld())	// don't clone the worldspawn
				e = b->owner;
			else
			{
				e = b->owner->Clone();
				cmdAR.AddedEntity(e);
			}
			laste = b->owner;
		}

		// lunaran TODO: "clear target/targetname on clone" parameter
		// DeleteKey(e, "target");
		// DeleteKey(e, "targetname");

		if (e->IsPoint())
		{
			if (offset == vec3(0))
				e->MakeBrush();
			else
				e->Transform(mat);
			if (b->group && e->brushes.ENext() != &e->brushes)
				e->brushes.ENext()->group = Groups::Remap(made, b->group);
		}
		else
		{
			n = b->Clone();
			n->Build();		// must have geo before the move for texture lock
			n->owner = e;
			n->group = Groups::Remap(made, b->group);
			if (offset != vec3(0))
				n->Transform(mat, g_qeglobals.d_bTextureLock);
			cmdAR.AddedBrush(n);
		}
	}
}

void CmdClone::Do_Impl() { cmdAR.Do(); }
void CmdClone::Undo_Impl() { cmdAR.Undo(); }
void CmdClone::Redo_Impl() { cmdAR.Redo(); }

void CmdClone::Sel_Impl()
{
	if (state == DONE)
	{
		cmdAR.Select();
		for (Brush *b : sources)
			if (!Selection::IsBrushSelected(b))
				Selection::SelectBrushSorted(b);
	}
}
