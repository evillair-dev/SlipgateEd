//==============================
//	Curves.h
//==============================
#pragma once

// Generate > Pipe: one brush = a straight pipe; legs picked in order along a path (corner blocks
// optional) = a pipe bending at every corner; filled or hollow, shown as ghosts while a small panel
// sets it up
namespace Curves
{
	extern bool active;

	bool CanOpen();			// world brushes are selected
	void Open();
	void Close();
	bool Message(MSG *msg);
	void DrawGhost(bool fill);
}
