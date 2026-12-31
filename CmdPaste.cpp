//==============================
//	CmdPaste.cpp
//==============================

#include "pre.h"
#include "qe3.h"
#include "MapParser.h"
#include "CmdPaste.h"
#include "map.h"
#include "select.h"
#include "Groups.h"

CmdPaste::CmdPaste() : Command("Paste")
{
	selectOnDo = true;
	modifiesSelection = true;
	state = LIVE;
}

CmdPaste::CmdPaste(const std::string& mapText) : CmdPaste()
{
	text = mapText;
	name = "Insert";
}

//==============================

void CmdPaste::Do_Impl()
{
	HGLOBAL hglb = nullptr;
	const char*	cbdata;
	bool bSnapCheck = false;

	if (!text.empty())
		cbdata = text.c_str();
	else
	{
		if (!IsClipboardFormatAvailable(CF_TEXT))
			CmdError("Couldn't paste from clipboard");
		if (!OpenClipboard(g_hwndMain))
			CmdError("Couldn't paste from clipboard");

		hglb = GetClipboardData(CF_TEXT);
		if (!hglb)
		{
			CloseClipboard();
			CmdError("Couldn't paste from clipboard");
		}

		cbdata = (char*)GlobalLock(hglb);
		if (!cbdata)
		{
			GlobalUnlock(hglb);
			CloseClipboard();
			CmdError("Couldn't paste from clipboard");
		}
	}

	Brush *b, *next;
	Entity *e, *enext;
	Brush blist;
	Entity elist;
	std::map<int, int> madeGroups;

	// sikk---> make sure Grid Snap is off to insure complex brushes remain intact
	if (g_qeglobals.bGridSnap)
	{
		g_qeglobals.bGridSnap = false;
		bSnapCheck = true;
	}
	// <---sikk

	MapParser parser(cbdata);
	try
	{
		parser.Read(blist, elist);
	}
	catch (qe3_exception)
	{
		while (elist.Next() != &elist)
			delete elist.Next();
		if (hglb)
		{
			GlobalUnlock(hglb);
			CloseClipboard();
		}
		CmdError("Couldn't paste from clipboard");
	}

	DetectFineGeometry(blist);
	for (Entity *ent = elist.Next(); ent != &elist; ent = enext)
	{
		enext = ent->Next();
		// TrenchBroom group entities (Quarry pastes, copies from TB) become groups on world brushes.
		// all of them first: the list runs backwards, and the entities look their group up by id
		int grp = Groups::PastedGroup(ent, madeGroups);
		if (grp)
		{
			ent->RemoveFromList();
			for (b = ent->brushes.ENext(); b != &ent->brushes; b = next)
			{
				next = b->ENext();
				b->owner->UnlinkBrush(b);
				b->owner = g_map.world;
				b->group = grp;
			}
			delete ent;
		}
	}
	// (the next one is taken first, as worldspawn is deleted along the way)
	for (Entity *ent = elist.Next(); ent != &elist; ent = enext)
	{
		enext = ent->Next();
		bool has_brushes = (ent->brushes.ENext() != &ent->brushes);
		ent->eclass = EntClass::ForName(ent->GetKeyValue("classname"), has_brushes, false);

		if (ent->eclass->IsPointClass())
		{	// create a custom brush
			ent->MakeBrush()->AddToList(blist);
		}

		// entities tagged into a group (generators' triggers; TrenchBroom's "_tb_group" key)
		{
			const std::string tag = ent->GetKeyValue("_tb_group");
			if (!tag.empty() && !ent->IsWorld())
			{
				auto it = madeGroups.find(atoi(tag.c_str()));
				if (it != madeGroups.end())
					for (b = ent->brushes.ENext(); b != &ent->brushes; b = b->ENext())
						b->group = it->second;
				ent->DeleteKeyValue("_tb_group");
			}
		}

		// world brushes need to be merged into the existing worldspawn
		if (ent->IsWorld())
		{
			ent->RemoveFromList();
			for (b = ent->brushes.ENext(); b != &ent->brushes; b = next)
			{
				next = b->ENext();
				b->owner->UnlinkBrush(b);
				b->owner = g_map.world;
			}
			delete ent;
		}
	}

	if (hglb)
	{
		GlobalUnlock(hglb);
		CloseClipboard();
	}

	g_map.BuildBrushData(blist);

	if (bSnapCheck)	// sikk - turn Grid Snap back on if it was on before map load
		g_qeglobals.bGridSnap = true;

	// delink the lists to feed them to CmdAddRemove
	// lunaran FIXME: this is stupid and parse should change instead
	for (b = blist.Next(); b != &blist; b = next)
	{
		next = b->Next();
		b->RemoveFromList();
		if (b->owner->IsBrush() && !b->owner->IsWorld())
		{
			Entity::UnlinkBrush(b, true);
		}
		cmdAR.AddedBrush(b);
	}
	for (e = elist.Next(); e != &elist; e = enext)
	{
		enext = e->Next();
		e->RemoveFromList();
		cmdAR.AddedEntity(e);
	}

	cmdAR.Do();
}

void CmdPaste::Undo_Impl()
{
	cmdAR.Undo();
}

void CmdPaste::Redo_Impl()
{
	cmdAR.Redo();
}

void CmdPaste::Sel_Impl()
{
	// the pasted brushes replace the selection: leaving the originals selected
	// meant the next move (or Paste Here) dragged them along with the copy
	if (state == DONE)
		Selection::DeselectAll();
	cmdAR.Select();
}


