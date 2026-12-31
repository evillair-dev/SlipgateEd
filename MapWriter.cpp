#include "pre.h"
#include "qedefs.h"
#include "cfgvars.h"
#include "strlib.h"
#include "StringFormatter.h"
#include "MapWriter.h"
#include "Map.h"
#include "Entity.h"
#include "EPair.h"
#include "Brush.h"
#include "Face.h"
#include "select.h"
#include "Layers.h"
#include "Groups.h"
#include "Notes.h"
#include "CameraView.h"

#include <fstream>
#include <algorithm>
#include <map>
#include <set>

// TODO: something better than ostringstream

MapWriter::MapWriter() : writtenEnts(0), writtenBrushes(0), writtenEntBrushes(0), writeLayers(false)
{
}

MapWriter::~MapWriter()
{
}

void MapWriter::WriteMap(Map& map, std::ostream& out, const int subset)
{
	int count = 0;
	if (subset == WRITE_ALL)	// ignore the test and write everything
	{
		// the whole document carries its layers, in TrenchBroom's layout:
		// worldspawn is the default layer, then one func_group per layer
		writeLayers = true;
		WriteCompleteEntity(*map.world, map, out);
		for (int i = 1; i < (int)Layers::list.size(); i++)
			if (!forCompile || !Layers::list[i].omit)
				WriteLayer(i, map, out);
		WriteGroups(map, out);
		for (Entity* e = map.entities.Next(); e != &map.entities; e = e->Next())
			if ((!forCompile || !Layers::IsOmitted(Layers::EntityLayer(e))) && !(forCompile && Notes::IsNote(e)))
				WriteCompleteEntity(*e, map, out);
		return;
	}

	std::vector<Brush*> brToWrite;
	brToWrite.reserve(128);
	if (subset & (int)BrushListFlag::SELECTED)
	{
		for (Brush* b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = b->Next())
			brToWrite.push_back(b);
	}
	if (subset & (int)BrushListFlag::ACTIVE)
	{
		for (Brush* b = g_map.brActive.Next(); b != &g_map.brActive; b = b->Next())
			brToWrite.push_back(b);
	}
	/*
	// brushes hidden by regioning currently only need to be written during a WRITE_ALL
	if (subset & (int)BrushListFlag::REGIONED)
	{
		for (Brush* b = g_map.brRegioned.Next(); b != &g_map.brRegioned; b = b->Next())
			brToWrite.push_back(b);
	}*/

	// a brush ent can't be assumed to be contiguous because brushes are in the selected 
	// list in order of selection, so put everything in order
	std::sort(brToWrite.begin(), brToWrite.end(), 
		[](const Brush* a, const Brush* b) -> bool {return a->owner < b->owner; });
	// (stability/retaining the map brush/entity order aren't really important except
	// for the full-document save/load)

	if (keepGroups)
		WriteSelectedGroups(brToWrite, map, out);

	auto brWrIt = brToWrite.begin();
	while (brWrIt != brToWrite.end())
	{
		count = 0;
		auto b = brWrIt;
		Entity* e = (*b)->owner;
		while (brWrIt != brToWrite.end() && (*brWrIt)->owner == e)
		{
			++brWrIt;
			++count;
		}
		WritePartialEntity(*e, map, out, b, count);
	}
}

// ----------------------------------------------------------------
// region compile

// a player standing at org touches none of these brushes
static bool Region_PlayerFits(const std::vector<Brush*> &solids, const vec3 &org)
{
	const dvec3 center = dvec3(org) + dvec3(0, 0, 4), half(16, 16, 28);	// the player's box: -16 -16 -24 to 16 16 32
	for (Brush *b : solids)
	{
		bool clear = false;
		for (Face *f = b->faces; f && !clear; f = f->fnext)
		{
			const dvec3 &n = f->plane.normal;
			clear = DotProduct(center, n) - f->plane.dist >= fabs(n[0]) * half[0] + fabs(n[1]) * half[1] + fabs(n[2]) * half[2];
		}
		if (!clear)
			return false;
	}
	return true;
}

// the free spot nearest to want, inside the box
static bool Region_FindStart(const std::vector<Brush*> &solids, const vec3 &mins, const vec3 &maxs, const vec3 &want, vec3 &org)
{
	const vec3 lo = mins + vec3(17, 17, 25), hi = maxs - vec3(17, 17, 33);
	int count[3];
	for (int i = 0; i < 3; i++)
	{
		if (hi[i] < lo[i])
			return false;	// too tight for a player
		count[i] = min(16, (int)((hi[i] - lo[i]) / 32) + 1);
	}
	bool inside = true;
	for (int i = 0; i < 3; i++)
		inside = inside && want[i] >= lo[i] && want[i] <= hi[i];
	org = glm::round(want);
	if (inside && Region_PlayerFits(solids, org))
		return true;

	std::vector<std::pair<float, vec3>> spots;
	for (int x = 0; x < count[0]; x++) for (int y = 0; y < count[1]; y++) for (int z = 0; z < count[2]; z++)
	{
		const int at[3] = { x, y, z };
		vec3 p;
		for (int i = 0; i < 3; i++)
			p[i] = floorf(count[i] == 1 ? (lo[i] + hi[i]) * 0.5f : lo[i] + (hi[i] - lo[i]) * at[i] / (count[i] - 1));
		const vec3 d = p - want;
		spots.push_back({ DotProduct(d, d), p });
	}
	std::sort(spots.begin(), spots.end(), [](const std::pair<float, vec3> &a, const std::pair<float, vec3> &b) { return a.first < b.first; });
	for (auto &s : spots)
		if (Region_PlayerFits(solids, s.second))
		{
			org = s.second;
			return true;
		}
	return false;
}

static std::string Region_Lower(std::string s)
{
	for (char &c : s) c = (char)tolower((unsigned char)c);
	return s;
}

// what the box is made of: the map's sky if it has one, else the region's most used wall texture
static std::string Region_BoxTexture(Map& map, const std::vector<Brush*> &world)
{
	for (Brush *b = map.world->brushes.ENext(); b != &map.world->brushes; b = b->ENext())
		for (Face *f = b->faces; f; f = f->fnext)
			if (!Region_Lower(f->texdef.Name()).compare(0, 3, "sky"))
				return f->texdef.Name();

	std::map<std::string, int> used;
	for (Brush *b : world)
		for (Face *f = b->faces; f; f = f->fnext)
		{
			const std::string n = Region_Lower(f->texdef.Name());
			if (n.empty() || n[0] == '*' || n[0] == '{' || n == "none" || n == "clip" || n == "trigger" || !n.compare(0, 4, "hint") || !n.compare(0, 4, "skip"))
				continue;
			used[f->texdef.Name()]++;
		}
	std::string best = "skip";
	int most = 0;
	for (auto &u : used)
		if (u.second > most)
		{
			most = u.second;
			best = u.first;
		}
	return best;
}

bool MapWriter::WriteRegion(Map& map, std::ostream& out, const vec3 *start, int startYaw, std::string &info)
{
	std::set<Brush*> in;
	for (Brush *list : { &map.brActive, &g_brSelectedBrushes })
		for (Brush *b = list->Next(); b != list; b = b->Next())
			in.insert(b);

	writeLayers = false;	// layers and groups mean nothing to the compiler, their brushes are plain world brushes

	std::vector<Brush*> world, solids;
	std::vector<std::pair<Entity*, std::vector<Brush*>>> brushEnts;
	std::vector<Entity*> pointEnts;
	vec3 mins(99999), maxs(-99999);
	auto grow = [&](Brush *b) { mins = glm::min(mins, b->mins); maxs = glm::max(maxs, b->maxs); };

	for (Brush *b = map.world->brushes.ENext(); b != &map.world->brushes; b = b->ENext())
		if (in.count(b) && !Layers::IsOmitted(b->layer))
		{
			world.push_back(b);
			grow(b);
		}
	for (Entity *e = map.entities.Next(); e != &map.entities; e = e->Next())
	{
		if (Layers::IsOmitted(Layers::EntityLayer(e)) || Notes::IsNote(e))
			continue;
		std::vector<Brush*> own;
		for (Brush *b = e->brushes.ENext(); b != &e->brushes; b = b->ENext())
			if (in.count(b))
				own.push_back(b);
		if (own.empty())
			continue;
		for (Brush *b : own)
			grow(b);
		if (e->IsPoint())
			pointEnts.push_back(e);
		else
			brushEnts.push_back({ e, own });
	}
	if (world.empty() && brushEnts.empty())
	{
		info = "There are no brushes in the region.\n";
		return false;
	}

	// the box: around what's in the region, but no bigger than the region (a long floor may stick out of it)
	for (int i = 0; i < 3; i++)
	{
		mins[i] = floorf(max(mins[i], map.regionMins[i]));
		maxs[i] = ceilf(min(maxs[i], map.regionMaxs[i]));
		if (maxs[i] - mins[i] < 1)
		{
			info = "The region is empty.\n";
			return false;
		}
	}

	for (Brush *b : world)
	{
		const std::string n = b->faces ? Region_Lower(b->faces->texdef.Name()) : std::string();
		if (n.compare(0, 4, "hint") && n != "trigger")
			solids.push_back(b);
	}
	for (auto &be : brushEnts)
		if (be.first->GetKeyValue("classname").compare(0, 8, "trigger_"))
			solids.insert(solids.end(), be.second.begin(), be.second.end());

	OpenEntity(*map.world, out);
	writtenEntBrushes = 0;
	for (Brush *b : world)
		WriteBrush(*b, out);

	TexDef td;
	td.SetTemp(Region_BoxTexture(map, world));
	const float thick = 16;
	for (int axis = 0; axis < 3; axis++)
		for (int side = 0; side < 2; side++)
		{	// each wall reaches over the edges of the others
			vec3 lo = mins - vec3(thick), hi = maxs + vec3(thick);
			if (side)
				lo[axis] = maxs[axis];
			else
				hi[axis] = mins[axis];
			Brush *wall = Brush::Create(lo, hi, &td);
			wall->MakeFacePlanes();
			WriteBrush(*wall, out);
			delete wall;
		}
	CloseEntity(out);

	for (auto &be : brushEnts)
	{
		OpenEntity(*be.first, out);
		writtenEntBrushes = 0;
		for (Brush *b : be.second)
			WriteBrush(*b, out);
		CloseEntity(out);
	}

	bool hasStart = false, hasLight = false;
	int outside = 0;
	for (Entity *e : pointEnts)
	{
		const std::string cls = e->GetKeyValue("classname");
		if (start && cls == "info_player_start")
			continue;	// Start from Here puts its own
		const vec3 o = e->GetOrigin();
		if (o[0] <= mins[0] || o[1] <= mins[1] || o[2] <= mins[2] || o[0] >= maxs[0] || o[1] >= maxs[1] || o[2] >= maxs[2])
		{	// outside the box it would leak
			outside++;
			continue;
		}
		hasStart = hasStart || cls == "info_player_start";
		hasLight = hasLight || !cls.compare(0, 5, "light");
		OpenEntity(*e, out);
		CloseEntity(out);
	}

	if (start || !hasStart)
	{
		const vec3 want = start ? *start : g_vCamera.GetOrigin() - vec3(0, 0, 22);	// the eyes are 22 above the origin
		vec3 org;
		if (!Region_FindStart(solids, mins, maxs, want, org))
		{
			org = glm::round((mins + maxs) * 0.5f);
			info += "No free spot for the player in the region, the start is in its middle.\n";
		}
		else if (!start)
			info += "No player start in the region: added one near the camera (this build only).\n";
		else if (glm::distance(org, want) > 2)
			info += "That spot isn't free inside the region, starting at the nearest one.\n";
		if (!start)
			startYaw = ((int)floorf(g_vCamera.GetAngles()[YAW] + 0.5f) % 360 + 360) % 360;
		out << "// entity " << writtenEnts << "\n{\n\"classname\" \"info_player_start\"\n\"origin\" \"" << (int)org[0] << " " << (int)org[1] << " " << (int)org[2]
			<< "\"\n\"angle\" \"" << startYaw << "\"\n}\n";
		++writtenEnts;
	}
	if (outside)
		info += std::to_string(outside) + " point entit" + (outside == 1 ? "y" : "ies") + " on the region's edge left out.\n";
	if (!hasLight)
		info += "There are no light entities in the region, it may be dark.\n";
	return true;
}

// ----------------------------------------------------------------

void MapWriter::WriteCompleteEntity(Entity& e, Map& map, std::ostream& out)
{
	OpenEntity(e, out);

	if (e.IsBrush())
	{
		writtenEntBrushes = 0;
		for (Brush* b = e.brushes.ENext(); b != &e.brushes; b = b->ENext())
			if (!writeLayers || !e.IsWorld() || (Layers::IndexOf(b->layer) <= 0 && !b->group))
				if (!forCompile || !e.IsWorld() || !Layers::list[0].omit)
					WriteBrush(*b, out);
	}

	CloseEntity(out);
}

void MapWriter::WriteLayer(int index, Map& map, std::ostream& out)
{
	const Layers::Layer& l = Layers::list[index];
	if (writtenEnts > 0)
		out << "// entity " << writtenEnts << "\n";
	out << "{\n\"classname\" \"func_group\"\n\"_tb_type\" \"_tb_layer\"\n";
	out << "\"_tb_name\" \"" << l.name << "\"\n";
	out << "\"_tb_id\" \"" << l.id << "\"\n";
	out << "\"_tb_layer_sort_index\" \"" << index - 1 << "\"\n";
	if (l.hidden)
		out << "\"_tb_layer_hidden\" \"1\"\n";
	if (l.locked)
		out << "\"_tb_layer_locked\" \"1\"\n";
	if (l.omit)
		out << "\"_tb_layer_omit_from_export\" \"1\"\n";
	writtenEntBrushes = 0;
	for (Brush* b = map.world->brushes.ENext(); b != &map.world->brushes; b = b->ENext())
		if (b->layer == l.id && !b->group)
			WriteBrush(*b, out);
	CloseEntity(out);
}

/*
==================
MapWriter::WriteGroups

one func_group per group that has something in it (and per group around one),
holding its world brushes. its layer is the layer of its contents
==================
*/
void MapWriter::WriteGroups(Map& map, std::ostream& out)
{
	std::map<int, int> layerOf;		// group -> layer of its first member
	auto scan = [&](Brush *list)
	{
		for (Brush *b = list->Next(); b != list; b = b->Next())
			if (b->group && !layerOf.count(b->group))
				layerOf[b->group] = Layers::IndexOf(b->layer) < 0 ? 0 : b->layer;
	};
	scan(&g_map.brActive);
	scan(&g_brSelectedBrushes);
	// groups around those, which hold nothing themselves
	for (auto it = layerOf.begin(); it != layerOf.end(); ++it)
		for (int p = Groups::Parent(it->first), n = 0; p && n < 16; p = Groups::Parent(p), n++)
			if (!layerOf.count(p))
				layerOf[p] = it->second;

	for (auto &g : layerOf)
	{
		if (forCompile && Layers::IsOmitted(g.second))
			continue;
		if (writtenEnts > 0)
			out << "// entity " << writtenEnts << "\n";
		out << "{\n\"classname\" \"func_group\"\n\"_tb_type\" \"_tb_group\"\n";
		out << "\"_tb_name\" \"" << Groups::Name(g.first) << "\"\n";
		out << "\"_tb_id\" \"" << g.first << "\"\n";
		if (Groups::Parent(g.first))
			out << "\"_tb_group\" \"" << Groups::Parent(g.first) << "\"\n";
		else if (g.second)
			out << "\"_tb_layer\" \"" << g.second << "\"\n";
		writtenEntBrushes = 0;
		for (Brush* b = map.world->brushes.ENext(); b != &map.world->brushes; b = b->ENext())
			if (b->group == g.first)
				WriteBrush(*b, out);
		CloseEntity(out);
	}
}

/*
==================
MapWriter::WriteSelectedGroups

the groups of a selection, in the same form as in a saved map, with only the brushes
that are selected. they go before the entities, which refer to them by id: a group of
only entities is written empty. written world brushes are taken off the list
==================
*/
void MapWriter::WriteSelectedGroups(std::vector<Brush*> &brList, Map& map, std::ostream& out)
{
	std::map<int, std::vector<Brush*>> groups;
	std::vector<Brush*> world, ents;
	for (Brush *b : brList)
	{
		if (b->group)
			groups[b->group];
		if (!b->owner->IsWorld())
			ents.push_back(b);
		else if (b->group)
			groups[b->group].push_back(b);
		else
			world.push_back(b);
	}
	if (groups.empty())
		return;

	if (!world.empty())
		WritePartialEntity(*map.world, map, out, world.begin(), (int)world.size());
	for (auto &g : groups)
	{
		if (writtenEnts > 0)
			out << "// entity " << writtenEnts << "\n";
		out << "{\n\"classname\" \"func_group\"\n\"_tb_type\" \"_tb_group\"\n";
		out << "\"_tb_name\" \"" << Groups::Name(g.first) << "\"\n";
		out << "\"_tb_id\" \"" << g.first << "\"\n";
		writtenEntBrushes = 0;
		for (Brush *b : g.second)
			WriteBrush(*b, out);
		CloseEntity(out);
	}
	brList = ents;
}

void MapWriter::WritePartialEntity(Entity& e, Map& map, std::ostream& out, std::vector<Brush*>::iterator brIt, int count)
{
	OpenEntity(e, out);
	if (e.IsBrush())
	{
		writtenEntBrushes = 0;
		for (int i = 0; i < count; i++)
		{
			Brush& b = **(brIt++);
			WriteBrush(b, out);
		}
	}
	CloseEntity(out);
}

void MapWriter::OpenEntity(Entity& e, std::ostream& out)
{
	if (writtenEnts > 0)
		out << "// entity " << writtenEnts << "\n{\n";
	else
		out << "{\n";
	for (EPair* ep = e.epairs; ep; ep = ep->next)
		if (!writeLayers || (ep->GetKey() != "_tb_layer" && ep->GetKey() != "_tb_group"))
			WriteEPair(*ep, out);
	if (writeLayers && !e.IsWorld())
	{
		// an entity in a group takes the layer from the group
		int group = Groups::EntityGroup(&e);
		int layer = Layers::EntityLayer(&e);
		if (group)
			out << "\"_tb_group\" \"" << group << "\"\n";
		else if (layer)
			out << "\"_tb_layer\" \"" << layer << "\"\n";
	}
	else if (keepGroups && !e.IsWorld() && Groups::EntityGroup(&e))
		out << "\"_tb_group\" \"" << Groups::EntityGroup(&e) << "\"\n";
}

void MapWriter::CloseEntity(std::ostream& out)
{
	out << "}\n";
	++writtenEnts;
}

void MapWriter::WriteEPair(EPair& ep, std::ostream& out)
{
	out << "\"" << ep.GetKey() << "\" \"" << ep.GetValue() << "\"\n";
}

void MapWriter::WriteBrush(Brush& b, std::ostream& out)
{
	out << "// brush " << writtenEntBrushes++ << "\n{\n";
	for (Face* f = b.faces; f; f = f->fnext)
	{
		WriteFace(*f, out);
	}
	out << "}\n";
	++writtenBrushes;
}

void MapWriter::WriteFace(Face& f, std::ostream& out)
{
	int i;
	const std::streamsize wholePrecision = out.precision(g_fineGeometry ? 9 : out.precision());	// 6 digits would cut 1024.125 short
	for (i = 0; i < 3; i++)
		if (g_cfgEditor.BrushPrecision || g_fineGeometry)
			out << "( " << f.plane.pts[i][0] << " " << f.plane.pts[i][1] << " " << f.plane.pts[i][2] << " ) ";
		else
			out << "( " << lroundf(f.plane.pts[i][0]) << " " << lroundf(f.plane.pts[i][1]) << " " << lroundf(f.plane.pts[i][2]) << " ) ";

	out.precision(wholePrecision);
	out << (f.texdef.Name().empty() ? "unnamed" : f.texdef.Name());

	if (g_map.valve220)
	{
		f.NormalizeProjection();
		std::streamsize precision = out.precision(10);
		for (i = 0; i < 2; i++)
		{
			out << " [";
			for (int k = 0; k < 3; k++)
			{
				double a = f.texdef.axis[i][k];
				out << " " << (fabs(a) < 0.0000001 ? 0.0 : a);	// no -0 or rounding dust
			}
			out << " " << f.texdef.shift[i] << " ]";
		}
		out << " " << f.texdef.rotate << " ";
		out.precision(precision);
	}
	else
		out << " " << f.texdef.shift[0] << " " << f.texdef.shift[1] << " " << f.texdef.rotate << " ";

	if (f.texdef.scale[0] == (int)f.texdef.scale[0])
		out << (int)f.texdef.scale[0] << " ";
	else
		out << f.texdef.scale[0] << " ";

	if (f.texdef.scale[1] == (int)f.texdef.scale[1])
		out << (int)f.texdef.scale[1] << " ";
	else
		out << f.texdef.scale[1] << " ";

	out << "\n";
}
