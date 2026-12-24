//==============================
//	Repeat.h
//==============================
#pragma once

class Command;

// Repeat Transform (Ctrl+D): does the last move, rotate or clone again.
// After a clone, every move and turn of the fresh copy counts as part of one step,
// so clone + move + turn, then Ctrl+D again and again, builds stairs and spirals
namespace Repeat
{
	void Note(Command *cmd);	// right after completing a move, rotate or clone made by the user
	bool Can();
	void Again();
	void Reset();				// the undo queue was cleared: new or loaded map
}
