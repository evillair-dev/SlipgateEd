//==============================
//	CmdClone.cpp
//==============================

#include "pre.h"
#include "qe3.h"
#include "CmdClone.h"
#include "Groups.h"
#include "map.h"
#include "select.h"
#include <glm/gtc/matrix_transform.hpp>

CmdClone::CmdClone(Brush *brList, const vec3 offset) : Command("Clone")
{
	selectOnDo = true;
	modifiesSelection = true;
	chain = true;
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
			if (chain)
				ChainLink(b->owner, e);
			if (e->brushes.ENext() == &e->brushes)
			{	// a fresh copy has no marker brush yet: move the origin key, then build it
				vec3 org = glm::round(vec3(mat * glm::vec4(b->owner->GetOrigin(), 1)));
				e->SetKeyValueIVector("origin", org);
				e->MakeBrush();
			}
			else if (offset != vec3(0))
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

// cloning a path_corner named t1 gives t2, t1 now targets t2, and t2 targets what t1 did
bool CmdClone::ChainLink(Entity* orig, Entity* copy)
{
	if (orig->GetKeyValue("classname") != "path_corner")
		return false;
	std::string name = orig->GetKeyValue("targetname");
	if (name.empty())
		return false;

	std::string base = name;
	while (!base.empty() && isdigit((unsigned char)base.back()))
		base.pop_back();
	int n = base.size() == name.size() ? 2 : atoi(name.c_str() + base.size()) + 1;

	std::string cand;
	for (;; n++)
	{
		cand = base + std::to_string(n);
		bool used = std::find(newNames.begin(), newNames.end(), cand) != newNames.end();
		for (Entity* e = g_map.entities.Next(); e != &g_map.entities && !used; e = e->Next())
			used = (e->GetKeyValue("targetname") == cand);
		if (!used)
			break;
	}
	newNames.push_back(cand);

	const std::string oldTarget = orig->GetKeyValue("target");
	copy->SetKeyValue("targetname", cand);
	rewires.push_back({ orig, oldTarget, cand });
	return true;
}

static void SetTarget(Entity* e, const std::string& t)
{
	if (t.empty())
		e->DeleteKeyValue("target");
	else
		e->SetKeyValue("target", t);
}

void CmdClone::Do_Impl() { cmdAR.Do(); for (auto& r : rewires) SetTarget(r.e, r.newTarget); }
void CmdClone::Undo_Impl() { for (auto& r : rewires) SetTarget(r.e, r.oldTarget); cmdAR.Undo(); }
void CmdClone::Redo_Impl() { cmdAR.Redo(); for (auto& r : rewires) SetTarget(r.e, r.newTarget); }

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
