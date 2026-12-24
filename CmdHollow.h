//==============================
//	CmdHollow.h
//==============================

#ifndef __COMMAND_HOLLOW_H__
#define __COMMAND_HOLLOW_H__

#include "qe3.h"
#include "Command.h"
#include "CmdAddRemove.h"

class CmdHollow : public Command
{
public:
	CmdHollow(bool noOverlapIn = false, bool outwardIn = false);
	~CmdHollow() {};

	void UseBrush(Brush* br);
	void UseBrushes(Brush* brList);

	int BrushDelta() { return cmdAR.BrushDelta(); };
	int EntityDelta() { return cmdAR.EntityDelta(); };
private:
	CmdAddRemove cmdAR;
	std::vector<Brush*> brHollowed;
	bool noOverlap;	// carve each wall from what the previous walls left, so corners belong to one wall

	bool outward;	// walls go around the brush instead of inside it (never overlapping)

	void MakeRoom(Brush *br);
	void Do_Impl();
	void Undo_Impl();
	void Redo_Impl();
	void Sel_Impl();

};

#endif	// __COMMAND_HOLLOW_H__
