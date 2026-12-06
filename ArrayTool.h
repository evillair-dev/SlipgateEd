//==============================
//	ArrayTool.h
//==============================
#pragma once

// Selection > Array...: a small panel (count and offset per step). while it is open the
// copies show as ghosts in the 2D and 3D views; Build makes them as real brushes
namespace ArrayTool
{
	extern bool active;		// the panel is open, ghosts are drawn
	extern int count;		// copies, not counting the original
	extern vec3 offset;		// per step

	void Open();
	void Close();
	bool Message(MSG *msg);	// the panel gets its keys first (Tab, Enter builds, Esc closes)
}
