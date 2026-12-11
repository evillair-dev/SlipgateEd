//==============================
//	CmdClone.h
//==============================

#ifndef __COMMAND_CLONE_H__
#define __COMMAND_CLONE_H__

#include "Command.h"
#include "CmdAddRemove.h"
#include <vector>

class CmdClone : public Command
{
public:
	CmdClone(Brush* brList, const vec3 offset = { 0,0,0 });
	CmdClone(Brush* brList, const vec3 offset, int count);	// Array: copy i is moved by i * offset
	~CmdClone();

	int BrushDelta() { return cmdAR.BrushDelta(); };
	int EntityDelta() { return cmdAR.EntityDelta(); };
private:
	CmdAddRemove cmdAR;
	std::vector<Brush*> sources;	// Array: the originals stay selected with the copies

	void Clone(Brush* brList, const vec3 offset);
	bool ChainLink(Entity* orig, Entity* copy);	// t1 -> t2: the copy takes over the original's target
	void RenameInternal(std::vector<std::pair<Entity*, Entity*>>& pairs);	// copies get their own names
	std::string NextFreeName(const std::string& name);

	struct Rewire { Entity* e; std::string oldTarget, newTarget; };
	std::vector<Rewire> rewires;
	std::vector<std::string> newNames;
	bool chain = false;

	void Do_Impl();
	void Undo_Impl();
	void Redo_Impl();
	void Sel_Impl();
};

#endif