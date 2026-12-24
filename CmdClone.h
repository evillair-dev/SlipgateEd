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
	CmdClone(Brush* brList, const std::vector<mat4>& steps, const std::vector<float>& yaws);	// Clone Array: one transform per copy
	struct Piece { std::vector<Brush*> brushes; mat4 mat; float yaw; };
	CmdClone(const std::vector<Piece>& pieces);	// Random Scatter: each piece copies its own brushes
	CmdClone(const std::vector<Brush*>& set, const mat4& mat, float yaw);	// Repeat Transform: one copy, moved and turned
	~CmdClone();

	bool IsSingle() const { return single; }	// a plain clone: one copy moved by Offset()
	const mat4& Offset() const { return offsetMat; }

	int BrushDelta() { return cmdAR.BrushDelta(); };
	int EntityDelta() { return cmdAR.EntityDelta(); };
private:
	CmdAddRemove cmdAR;
	std::vector<Brush*> sources;	// Array: the originals stay selected with the copies

	void Clone(Brush* brList, const mat4 mat, float yaw = 0);
	void Clone(const std::vector<Brush*>& set, const mat4 mat, float yaw);
	bool ChainLink(Entity* orig, Entity* copy);	// t1 -> t2: the copy takes over the original's target
	void RenameInternal(std::vector<std::pair<Entity*, Entity*>>& pairs);	// copies get their own names
	std::string NextFreeName(const std::string& name);

	struct Rewire { Entity* e; std::string oldTarget, newTarget; };
	std::vector<Rewire> rewires;
	std::vector<std::string> newNames;
	bool chain = false;
	bool single = false;
	mat4 offsetMat = mat4(1);

	void Do_Impl();
	void Undo_Impl();
	void Redo_Impl();
	void Sel_Impl();
};

#endif