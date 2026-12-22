//==============================
//	ArrayTool.h
//==============================
#pragma once

// Selection > Clone Array (Shift+Space): a small panel of copies, a move per copy and a
// turn per copy about the working pivot (or the selection's middle). while it is open the
// copies show as ghosts in the 2D and 3D views; Build makes them as real brushes
namespace ArrayTool
{
	extern bool active;		// the panel is open, ghosts are drawn
	extern int count;		// copies, not counting the original
	extern vec3 offset;		// move per copy
	extern float angle;		// degrees per copy, counterclockwise seen down the axis
	extern int axis;		// 0 1 2 = X Y Z

	mat4 Step(int i);		// where copy i goes (1 = the first)
	bool Moves();			// false: every copy would sit on the original

	void Open();
	void Close();
	bool Message(MSG *msg);	// the panel gets its keys first (Tab, Enter builds, Esc closes)
}
