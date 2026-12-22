//==============================
//	Scatter.h
//==============================
#pragma once

#include <windows.h>

// Array > Random Scatter: copies of the selected rocks (brushes and entities) dropped at random
// on the faces picked while the panel is open. ghosts in the 2D and 3D views, Build makes them real
namespace Scatter
{
	bool CanOpen();
	void Open();			// the selection becomes the set of things to scatter
	void Close();
	bool Message(MSG *msg);	// the panel gets its keys first
	void DrawGhost(bool fill);
}
