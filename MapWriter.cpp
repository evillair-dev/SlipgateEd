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

#include <fstream>
#include <algorithm>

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
		for (Entity* e = map.entities.Next(); e != &map.entities; e = e->Next())
			if (!forCompile || !Layers::IsOmitted(Layers::EntityLayer(e)))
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

void MapWriter::WriteCompleteEntity(Entity& e, Map& map, std::ostream& out)
{
	OpenEntity(e, out);

	if (e.IsBrush())
	{
		writtenEntBrushes = 0;
		for (Brush* b = e.brushes.ENext(); b != &e.brushes; b = b->ENext())
			if (!writeLayers || !e.IsWorld() || Layers::IndexOf(b->layer) <= 0)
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
		if (b->layer == l.id)
			WriteBrush(*b, out);
	CloseEntity(out);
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
		if (!writeLayers || ep->GetKey() != "_tb_layer")
			WriteEPair(*ep, out);
	if (writeLayers && !e.IsWorld())
	{
		int layer = Layers::EntityLayer(&e);
		if (layer)
			out << "\"_tb_layer\" \"" << layer << "\"\n";
	}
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
	for (i = 0; i < 3; i++)
		if (g_cfgEditor.BrushPrecision)
			out << "( " << f.plane.pts[i][0] << " " << f.plane.pts[i][1] << " " << f.plane.pts[i][2] << " ) ";
		else
			out << "( " << (int)f.plane.pts[i][0] << " " << (int)f.plane.pts[i][1] << " " << (int)f.plane.pts[i][2] << " ) ";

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
