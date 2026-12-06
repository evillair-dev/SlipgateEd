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

	void Do_Impl();
	void Undo_Impl();
	void Redo_Impl();
	void Sel_Impl();
};

#endif