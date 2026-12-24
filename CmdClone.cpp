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
#include <map>
#include <set>
#include <algorithm>

CmdClone::CmdClone(Brush *brList, const vec3 offset) : Command("Clone")
{
	selectOnDo = true;
	modifiesSelection = true;
	chain = true;
	single = true;
	offsetMat = glm::translate(mat4(1), offset);
	Clone(brList, offsetMat);
	state = LIVE;
}

CmdClone::CmdClone(const std::vector<Brush*>& set, const mat4& mat, float yaw) : Command("Repeat Clone")
{
	selectOnDo = true;
	modifiesSelection = true;
	chain = true;
	Clone(set, mat, yaw);
	state = LIVE;
}

CmdClone::CmdClone(Brush *brList, const std::vector<mat4>& steps, const std::vector<float>& yaws) : Command("Clone Array")
{
	selectOnDo = true;
	modifiesSelection = true;
	for (Brush *b = brList->Next(); b != brList; b = b->Next())
		sources.push_back(b);
	for (size_t i = 0; i < steps.size(); i++)
		Clone(brList, steps[i], yaws[i]);
	state = LIVE;
}

CmdClone::CmdClone(const std::vector<Piece>& pieces) : Command("Random Scatter")
{
	selectOnDo = true;
	modifiesSelection = true;
	for (const Piece& p : pieces)
		Clone(p.brushes, p.mat, p.yaw);
	state = LIVE;
}

CmdClone::~CmdClone()
{
}

// an angle key (point entities, doors, buttons) turns with its copy
static void TurnAngle(Entity *e, float yaw)
{
	if (fabsf(yaw) < 0.001f || !(e->eclass->form & EntClass::ECF_ANGLE))
		return;
	const float ang = e->GetKeyValueFloat("angle");
	if (ang < 0)	// -1 up, -2 down: not a yaw
		return;
	int a = qround(ang + yaw, 1) % 360;
	if (a < 0) a += 360;
	e->SetKeyValue("angle", a);
}

void CmdClone::Clone(Brush *brList, const mat4 mat, float yaw)
{
	std::vector<Brush*> set;
	for (Brush *b = brList->Next(); b != brList; b = b->Next())
		set.push_back(b);
	Clone(set, mat, yaw);
}

void CmdClone::Clone(const std::vector<Brush*>& set, const mat4 mat, float yaw)
{
	Brush	*n;
	Entity	*e, *laste;
	std::map<int, int> made;	// a copy of a group is a group of its own
	std::vector<std::pair<Entity*, Entity*>> pairs;	// original -> copy

	laste = nullptr;

	for (Brush *b : set)
	{
		// lunaran TODO: "copy within entity" parameter
		if (b->owner != laste)		// selections are sorted by entity
		{
			if (b->owner->IsWorld())	// don't clone the worldspawn
				e = b->owner;
			else
			{
				e = b->owner->Clone();
				cmdAR.AddedEntity(e);
				pairs.push_back({ b->owner, e });
				TurnAngle(e, yaw);
			}
			laste = b->owner;
		}

		// lunaran TODO: "clear target/targetname on clone" parameter
		// DeleteKey(e, "target");
		// DeleteKey(e, "targetname");

		if (e->IsPoint())
		{
			if (e->brushes.ENext() == &e->brushes)
			{	// a fresh copy has no marker brush yet: move the origin key, then build it
				vec3 org = glm::round(vec3(mat * glm::vec4(b->owner->GetOrigin(), 1)));
				e->SetKeyValueIVector("origin", org);
				e->MakeBrush();
			}
			else if (mat != mat4(1))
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
			if (mat != mat4(1))
				n->Transform(mat, g_qeglobals.d_bTextureLock);
			cmdAR.AddedBrush(n);
		}
	}

	// a single path_corner extends its path (t1 -> t2); otherwise names that are
	// defined inside the cloned set get fresh ones, so a cloned button + door
	// pair works on its own instead of still firing the original door
	if (chain && pairs.size() == 1 && ChainLink(pairs[0].first, pairs[0].second))
		return;
	RenameInternal(pairs);
}

static const char* s_nameKeys[] = { "targetname", "target", "killtarget", "target2", "target3", "target4" };

// door1 -> door2 (or the next free number); t1 -> t5 when t2-t4 are taken
std::string CmdClone::NextFreeName(const std::string& name)
{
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
			for (const char* k : s_nameKeys)
				if (e->GetKeyValue(k) == cand) { used = true; break; }
		if (!used)
			break;
	}
	newNames.push_back(cand);
	return cand;
}

void CmdClone::RenameInternal(std::vector<std::pair<Entity*, Entity*>>& pairs)
{
	// names that some original in the set answers to AND some original in the set fires;
	// a lone door keeps its name, so the outside button still opens both doors
	std::set<std::string> fired;
	for (auto& p : pairs)
		for (int k = 1; k < 6; k++)
		{
			std::string v = p.first->GetKeyValue(s_nameKeys[k]);
			if (!v.empty())
				fired.insert(v);
		}
	std::map<std::string, std::string> remap;
	for (auto& p : pairs)
	{
		std::string tn = p.first->GetKeyValue("targetname");
		if (!tn.empty() && fired.count(tn) && !remap.count(tn))
			remap[tn] = "";
	}
	if (remap.empty())
		return;
	for (auto& r : remap)
		r.second = NextFreeName(r.first);

	for (auto& p : pairs)
	{
		for (const char* k : s_nameKeys)
		{
			std::string v = p.second->GetKeyValue(k);
			auto it = v.empty() ? remap.end() : remap.find(v);
			if (it != remap.end())
				p.second->SetKeyValue(k, it->second);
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

	std::string cand = NextFreeName(name);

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
