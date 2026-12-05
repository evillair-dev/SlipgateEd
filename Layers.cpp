//==============================
//	Layers.cpp
//==============================

#include "pre.h"
#include "qe3.h"
#include "map.h"
#include "select.h"
#include "Command.h"
#include "Layers.h"
#include "WndLevel.h"

#include <algorithm>
#include <set>

namespace Layers
{
	std::vector<Layer> list;
	int active = 0;
	bool dirty = false;
}

int Layers_ActiveId() { return Layers::active; }

/*
========================================================================

MOVE TO LAYER

the only layer change that goes on the undo queue: which layer brushes are in
is map data. brushes never move in memory, so keeping pointers is safe

========================================================================
*/
class CmdSetLayer : public Command
{
public:
	CmdSetLayer(int id) : Command("Move to Layer"), layer(id) {}

	void AddBrush(Brush *b)
	{
		if (b->layer == layer || !seen.insert(b).second)
			return;
		changes.push_back({ b, b->layer });
		state = LIVE;
	}

private:
	struct change_t { Brush *br; int old; };
	int layer;
	std::vector<change_t> changes;
	std::set<Brush*> seen;

	void SetNew() { for (auto &c : changes) c.br->layer = layer; }
	void SetOld() { for (auto &c : changes) c.br->layer = c.old; }
	void Do_Impl() { SetNew(); }
	void Redo_Impl() { SetNew(); }
	void Undo_Impl() { SetOld(); }
};

//========================================================================

/*
==================
Layers::Reset
==================
*/
void Layers::Reset()
{
	list.clear();
	Layer def;
	def.id = 0;
	def.name = "Default Layer";
	list.push_back(def);
	active = 0;
	dirty = false;
	WndLevel_Refresh();
}

int Layers::IndexOf(int id)
{
	for (int i = 0; i < (int)list.size(); i++)
		if (list[i].id == id)
			return i;
	return -1;
}

bool Layers::IsHidden(int id)
{
	if (list.size() < 2 && (list.empty() || !list[0].hidden))
		return false;	// quick out for maps without layers
	int i = IndexOf(id);
	if (i < 0)
		i = 0;	// a layer that's gone counts as the default one
	return list[i].hidden;
}

bool Layers::IsOmitted(int id)
{
	int i = IndexOf(id);
	return list[i < 0 ? 0 : i].omit;
}

bool Layers::IsFrozen(int id)
{
	if (list.size() < 2 && (list.empty() || !list[0].locked))
		return false;
	int i = IndexOf(id);
	return list[i < 0 ? 0 : i].locked;
}

bool Layers::AnyFrozen()
{
	for (auto &l : list)
		if (l.locked)
			return true;
	return false;
}

// frozen things never stay selected, however they got there
void Layers::DeselectFrozen()
{
	if (!AnyFrozen())
		return;
	Brush *next;
	for (Brush *b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = next)
	{
		next = b->Next();
		if (IsFrozen(b->layer))
		{
			Selection::DeselectFaces(b);
			b->RemoveFromList();
			b->AddToList(g_map.brActive);
			Selection::Changed();
		}
	}
}

bool Layers::AnyOmitted()
{
	for (auto &l : list)
		if (l.omit)
			return true;
	return false;
}

// brushes left tagged with a deleted layer belong to the default one
static int Layers_Resolve(int id) { return Layers::IndexOf(id) < 0 ? 0 : id; }

int Layers::EntityLayer(const Entity *e)
{
	if (e->brushes.ENext() == &e->brushes)
		return 0;
	return Layers_Resolve(e->brushes.ENext()->layer);
}

int Layers::Count(int id)
{
	int n = 0;
	if (g_map.world)
		for (Brush *b = g_map.world->brushes.ENext(); b != &g_map.world->brushes; b = b->ENext())
			if (Layers_Resolve(b->layer) == id)
				n++;
	for (Entity *e = g_map.entities.Next(); e != &g_map.entities; e = e->Next())
		if (EntityLayer(e) == id)
			n++;
	return n;
}

std::vector<int> Layers::CountAll()
{
	std::vector<int> counts(list.size(), 0);
	auto add = [&](int id) {
		int i = IndexOf(id);
		counts[i < 0 ? 0 : i]++;
	};
	if (g_map.world)
		for (Brush *b = g_map.world->brushes.ENext(); b != &g_map.world->brushes; b = b->ENext())
			add(b->layer);
	for (Entity *e = g_map.entities.Next(); e != &g_map.entities; e = e->Next())
		add(EntityLayer(e));
	return counts;
}

std::string Layers::NewName()
{
	for (int n = (int)list.size();; n++)
	{
		std::string name = "Layer " + std::to_string(n);
		bool used = false;
		for (auto &l : list)
			used = used || !_stricmp(l.name.c_str(), name.c_str());
		if (!used)
			return name;
	}
}

static void Layers_Changed(bool modified)
{
	if (modified)
	{
		Layers::dirty = true;
		WndMain_UpdateWindows(W_TITLE);
	}
	WndLevel_Refresh();
}

int Layers::Add(const std::string &name)
{
	if (list.empty())
		Reset();
	// TrenchBroom shares one id counter between layers and groups
	int id = 0;
	for (auto &l : list)
		id = max(id, l.id);
	for (Entity *e = g_map.entities.Next(); e != &g_map.entities; e = e->Next())
		id = max(id, e->GetKeyValueInt("_tb_id"));
	Layer l;
	l.id = id + 1;
	l.name = name;
	list.push_back(l);
	Layers_Changed(true);
	return (int)list.size() - 1;
}

static void Layers_Retag(Entity *e, int from, int to)
{
	for (Brush *b = e->brushes.ENext(); b != &e->brushes; b = b->ENext())
		if (b->layer == from)
			b->layer = to;
}

void Layers::Remove(int index)
{
	if (index <= 0 || index >= (int)list.size())
		return;
	int id = list[index].id;
	if (g_map.world)
		Layers_Retag(g_map.world, id, 0);
	for (Entity *e = g_map.entities.Next(); e != &g_map.entities; e = e->Next())
		Layers_Retag(e, id, 0);
	if (active == id)
		active = 0;
	list.erase(list.begin() + index);
	Layers_Changed(true);
	WndMain_UpdateWindows(W_SCENE | W_TARGETGRAPH);
}

void Layers::Move(int index, int dir)
{
	int to = index + dir;
	if (index <= 0 || to <= 0 || index >= (int)list.size() || to >= (int)list.size())
		return;	// the default layer stays on top
	std::swap(list[index], list[to]);
	Layers_Changed(true);
}

void Layers::Rename(int index, const std::string &name)
{
	if (index < 0 || index >= (int)list.size() || name.empty() || name == list[index].name)
		return;
	list[index].name = name;
	Layers_Changed(true);
}

void Layers::SetHidden(int index, bool hidden)
{
	if (index < 0 || index >= (int)list.size())
		return;
	list[index].hidden = hidden;
	if (hidden)
	{
		Selection::DeselectAllFaces();
		Selection::DeselectFiltered();
	}
	Layers_Changed(false);	// saved with the map, but not worth a "modified"
	WndMain_UpdateWindows(W_SCENE | W_TARGETGRAPH);
}

void Layers::SetOmit(int index, bool omit)
{
	if (index <= 0 || index >= (int)list.size())
		return;	// the default layer always compiles
	list[index].omit = omit;
	Layers_Changed(true);
}

void Layers::SetLocked(int index, bool locked)
{
	if (index < 0 || index >= (int)list.size())
		return;
	list[index].locked = locked;
	if (locked)
		DeselectFrozen();
	Layers_Changed(false);	// saved with the map, like hiding
	WndMain_UpdateWindows(W_SCENE);
}

/*
==================
Layers::SelectObjects

replaces the selection with everything visible in the layer
==================
*/
void Layers::SelectObjects(int index)
{
	if (index < 0 || index >= (int)list.size() || list[index].hidden || list[index].locked)
		return;
	int id = list[index].id;
	Selection::DeselectAll();
	std::vector<Brush*> pick;
	for (Brush *b = g_map.brActive.Next(); b != &g_map.brActive; b = b->Next())
		if (Layers_Resolve(b->layer) == id && !b->IsFiltered())
			pick.push_back(b);
	for (Brush *b : pick)
		Selection::SelectBrushSorted(b);
	WndMain_UpdateWindows(W_SCENE);
}

void Layers::SetActive(int index)
{
	if (index < 0 || index >= (int)list.size())
		return;
	active = list[index].id;
	if (list[index].hidden)
		SetHidden(index, false);	// or new brushes would vanish as they're made
	if (list[index].locked)
		SetLocked(index, false);	// or they'd drop out of the selection
	Layers_Changed(false);
}

/*
==================
Layers::MoveSelectionTo

whole entities move together, so an entity never straddles two layers
==================
*/
void Layers::MoveSelectionTo(int index)
{
	if (index < 0 || index >= (int)list.size() || !Selection::HasBrushes())
		return;

	CmdSetLayer *cmd = new CmdSetLayer(list[index].id);
	for (Brush *b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = b->Next())
	{
		if (b->owner->IsWorld())
			cmd->AddBrush(b);
		else
			for (Brush *eb = b->owner->brushes.ENext(); eb != &b->owner->brushes; eb = eb->ENext())
				cmd->AddBrush(eb);
	}
	g_cmdQueue.Complete(cmd);

	if (list[index].hidden)
		Selection::DeselectFiltered();
	WndMain_UpdateWindows(W_SCENE | W_TARGETGRAPH);
	WndLevel_Refresh();
}

/*
==================
Layers::AfterLoad

called once the world entity is known, before brushes are built. TrenchBroom
layer entities give their brushes to the world and go away; "_tb_layer" keys
become tags on the brushes. anything pointing at a missing layer is default
==================
*/
void Layers::AfterLoad(Map &map)
{
	Reset();

	struct loaded_t { Entity *e; int sort; };
	std::vector<loaded_t> found;
	int maxId = 0;
	for (Entity *e = map.entities.Next(); e != &map.entities; e = e->Next())
	{
		maxId = max(maxId, e->GetKeyValueInt("_tb_id"));
		if (e->GetKeyValue("classname") == "func_group" && e->GetKeyValue("_tb_type") == "_tb_layer")
			found.push_back({ e, e->GetKeyValue("_tb_layer_sort_index").empty() ? INT_MAX : e->GetKeyValueInt("_tb_layer_sort_index") });
	}
	std::stable_sort(found.begin(), found.end(), [](const loaded_t &a, const loaded_t &b) { return a.sort < b.sort; });

	std::vector<std::pair<Entity*, int>> layerEnts;
	for (auto &f : found)
	{
		Layer l;
		l.id = f.e->GetKeyValueInt("_tb_id");
		if (l.id <= 0 || IndexOf(l.id) >= 0)
			l.id = ++maxId;	// broken or repeated id
		l.name = f.e->GetKeyValue("_tb_name");
		if (l.name.empty())
			l.name = NewName();
		l.hidden = f.e->GetKeyValue("_tb_layer_hidden") == "1";
		l.locked = f.e->GetKeyValue("_tb_layer_locked") == "1";
		l.omit = f.e->GetKeyValue("_tb_layer_omit_from_export") == "1";
		list.push_back(l);
		layerEnts.push_back({ f.e, l.id });
	}

	for (Brush *b = map.world->brushes.ENext(); b != &map.world->brushes; b = b->ENext())
		b->layer = 0;

	for (auto &le : layerEnts)
	{
		Entity *e = le.first;
		while (e->brushes.ENext() != &e->brushes)
		{
			Brush *b = e->brushes.ENext();
			Entity::UnlinkBrush(b);
			map.world->LinkBrush(b, true);
			b->layer = le.second;
		}
		delete e;
		map.numEntities--;
	}

	for (Entity *e = map.entities.Next(); e != &map.entities; e = e->Next())
	{
		std::string tag = e->GetKeyValue("_tb_layer");
		int id = tag.empty() ? 0 : Layers_Resolve(atoi(tag.c_str()));
		for (Brush *b = e->brushes.ENext(); b != &e->brushes; b = b->ENext())
			b->layer = id;
		if (!tag.empty())
			e->DeleteKeyValue("_tb_layer");
	}

	if (layerEnts.size())
		Log::Print(_S("%i layers\n") << (int)layerEnts.size());
	dirty = false;
	WndLevel_Refresh();
}
