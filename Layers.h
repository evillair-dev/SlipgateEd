//==============================
//	Layers.h
//==============================
#ifndef __LAYERS_H__
#define __LAYERS_H__

class Map;
class Entity;
class Brush;

/*
layers sort the map into named sets that can be hidden as a whole. every
brush carries the id of its layer; an entity's layer is its first brush's.
on disk they use TrenchBroom's convention, so maps open there unchanged and
still compile: each extra layer is a func_group with "_tb_type" "_tb_layer"
holding its world brushes, and entities in it get a "_tb_layer" key
*/
namespace Layers
{
	struct Layer {
		int id;
		std::string name;
		bool hidden = false;
		bool locked = false;	// frozen: drawn darker, can't be selected
		bool omit = false;		// left out of the map the compilers get
	};

	extern std::vector<Layer> list;	// [0] is always the default layer, id 0
	extern int active;				// id new brushes go to
	extern bool dirty;				// layer list changed since the last save

	void	Reset();
	int		IndexOf(int id);		// -1 if no such layer
	bool	IsHidden(int id);
	bool	IsOmitted(int id);
	bool	IsFrozen(int id);
	bool	AnyFrozen();
	void	DeselectFrozen();
	bool	AnyOmitted();
	int		EntityLayer(const Entity *e);
	int		Count(int id);			// world brushes plus entities in it
	std::vector<int> CountAll();	// the same for every layer, by index, in one pass

	int		Add(const std::string &name);	// returns its index
	void	Remove(int index);		// its contents go to the default layer
	void	Move(int index, int dir);
	void	Rename(int index, const std::string &name);
	void	SetHidden(int index, bool hidden);
	void	SetOmit(int index, bool omit);
	void	SetLocked(int index, bool locked);
	void	SelectObjects(int index);
	void	SetActive(int index);
	void	MoveSelectionTo(int index);
	std::string NewName();

	void	AfterLoad(Map &map);	// turn TrenchBroom layer entities into tags
}

int		Layers_ActiveId();

#endif
