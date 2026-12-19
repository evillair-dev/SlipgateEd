//==============================
//	Curves.h
//==============================
#pragma once

// Generate > Pipe: one brush = a straight pipe, two or three laid out as an L (legs + corner block)
// = a bent pipe; filled or hollow, shown as ghosts while a small panel sets it up
namespace Curves
{
	extern bool active;

	bool CanOpen();			// 1-3 world brushes are selected
	void Open();
	void Close();
	bool Message(MSG *msg);
	void DrawGhost(bool fill);
}
