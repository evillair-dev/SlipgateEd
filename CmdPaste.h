//==============================
//	CmdPaste.h
//==============================

#ifndef __COMMAND_PASTE_H__
#define __COMMAND_PASTE_H__

#include "Command.h"
#include "CmdAddRemove.h"

class CmdPaste : public Command
{
public:
	CmdPaste();
	CmdPaste(const std::string& mapText);	// add this instead of the clipboard
	~CmdPaste() {}

	int BrushDelta() { return cmdAR.BrushDelta(); };
	int EntityDelta() { return cmdAR.EntityDelta(); };
private:
	CmdAddRemove cmdAR;
	std::string text;

	void Do_Impl();
	void Undo_Impl();
	void Redo_Impl();
	void Sel_Impl();

};

#endif	// __COMMAND_PASTE_H__
