//==============================
//	Terrain.h
//==============================
#pragma once

#include <vector>

// Tools > Terrain...: with a brush drawn the size of the terrain, a small panel makes a height
// field from seeded noise and shows it as ghosts. Build replaces the brush with the terrain
// (wedge and block brushes, one undo step)
namespace Terrain
{
	extern bool active;

	bool CanOpen();		// world brushes are selected
	void Open();
	void Close();
	bool Message(MSG *msg);
	bool WheelTarget(const POINT &screen, HWND &wnd);	// the wheel over the height map goes to it
	void DrawGhost(bool fill);	// the height field in the 3D view (fill) and 2D views
}
