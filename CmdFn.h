//==============================
//	CmdFn.h
//==============================
// Undo/redo for a new tool without writing a Command subclass:
//
//	CmdFn *c = new CmdFn("Do Thing",
//		[=]{ /* apply the change */ },
//		[=]{ /* revert it exactly */ });
//	g_cmdQueue.Complete(c);			// runs it and puts it on the undo stack
//
// Optional: c->OnRedo([=]{ ... }) if redo differs from the first run (default:
// the do function runs again); c->SelectResult() to reselect on undo/redo
// with your own selector via c->OnSelect(fn).
// Rules from Command.cpp still apply: don't move/free brushes or faces that
// the lambdas point at while the command is on the queue. Throw
// qe3_cmd_exception (or call Cancel() before Complete) to abort with no change.

#pragma once

#include "Command.h"
#include <functional>
#include <string>

class CmdFn : public Command
{
public:
	typedef std::function<void()> Fn;

	CmdFn(const std::string &title, Fn doFn, Fn undoFn) : Command("Command"), title(title), doFn(doFn), undoFn(undoFn)
	{
		name = this->title.c_str();	// Command keeps a bare pointer; the string lives as long as this object
		state = LIVE;
	}
	CmdFn &OnRedo(Fn f) { redoFn = f; return *this; }
	CmdFn &OnSelect(Fn f) { selFn = f; selectOnDo = true; selectOnUndo = true; return *this; }
	void Cancel() { state = NOOP; }	// drop it unused (Complete() then just deletes it)

private:
	std::string title;
	Fn doFn, undoFn, redoFn, selFn;

	void Do_Impl() { if (doFn) doFn(); }
	void Undo_Impl() { if (undoFn) undoFn(); }
	void Redo_Impl() { if (redoFn) redoFn(); else if (doFn) doFn(); }
	void Sel_Impl() { if (selFn) selFn(); }
};
