//==============================
//	BspView.h
//	File > BSP Reference: a compiled .bsp drawn read-only in the 3D and 2D views
//==============================
#pragma once

namespace BspView
{
	void OpenWindow();			// Tools > BSP Debugger: the floating window
	bool Message(MSG *msg);		// from the message loop: keys for that window
	bool Loaded();
	bool Visible();
	void Draw3D();	// the camera view: textured faces and entity markers (call with the camera's GL state set)
	void Draw2D();	// the grid views: wireframe and entity crosses (in world coordinates)
}
