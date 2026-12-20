//==============================
//	Groups.h
//==============================
#ifndef __GROUPS_H__
#define __GROUPS_H__

#include <map>
#include <string>
#include <vector>
#include "mathlib.h"

class Map;
class Entity;
class Brush;
class Command;

/*
groups tie brushes and entities together so they select, move, rotate, flip,
scale, copy and delete as one. every brush carries the id of its group (0 is
none); all brushes of an entity share it. a group lives in the layer of its
contents, and on disk it uses TrenchBroom's convention: a func_group with
"_tb_type" "_tb_group" holds the world brushes, and entities in it get a
"_tb_group" key with its id
*/
namespace Groups
{
	extern std::map<int, std::string> names;	// id -> name, for every group that was made
	extern bool dirty;

	void	Reset();
	std::string Name(int id);
	std::string NewName();					// "Group 1", "Group 2"... the first one unused
	int		NewId();
	int		EntityGroup(const Entity *e);	// 0 if none
	int		Count(int id);					// brushes in it
	void	Collect(std::vector<int> &ids);	// every group that has something in it

	// what the selection allows
	bool	CanGroup();
	bool	CanUngroup();
	bool	CanMerge();
	bool	CanRename();

	void	GroupSelected(bool prompt = true);	// prompt = false: a default name
	Command *MakeGroupCmd(const std::vector<Brush*> &brushes, const std::string &name);	// a new group around these, for a compound command
	void	UngroupSelected();
	void	MergeSelected();
	void	RenameSelected();

	// selecting by group: a click takes the whole group
	void	SelectGroup(int id);
	void	DeselectGroup(int id);
	bool	IsSelected(int id);				// anything of it is selected
	int		Remap(std::map<int, int> &made, int id);	// a copy of the group, once per id

	struct Info { int id; std::string name; vec3 mins, maxs; bool selected; };
	void	Draw(std::vector<Info> &out);	// the visible groups with their bounds

	void	PreLoad(Map &map);		// before Layers::AfterLoad
	int		PastedGroup(Entity *e, std::map<int, int> &made);	// a pasted TrenchBroom group entity: its new group id, 0 if it is not one
	void	AfterLoad(Map &map);	// turn TrenchBroom group entities into tags
	int		Parent(int id);			// the group around it (kept from TrenchBroom maps), or 0
}

// a themed one-line text prompt; false if cancelled
bool	Groups_Prompt(HWND owner, const char *caption, const char *label, std::string &text);

#endif
