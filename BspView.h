//==============================
//	BspView.h
//	File > Open BSP as Reference: a compiled .bsp drawn read-only in the 3D and 2D views
//==============================
#pragma once

namespace BspView
{
	bool Loaded();
	bool Visible();
	void Draw3D();	// the camera view: textured faces and entity markers (call with the camera's GL state set)
	void Draw2D();	// the grid views: wireframe and entity crosses (in world coordinates)
}
