//==============================
//	QuickLight.h
//	File > Quick Light: compile the map (qbsp + light, no vis) into a temp folder and show the
//	compiler's lightmaps (.lit) in the 3D view. Faces edited since fall back to the Enhanced lighting
//==============================
#pragma once

class Brush;

namespace QuickLight
{
	extern bool enabled;		// View > Toggle > Quick Light Shading
	void Run();					// compile in the background, load the result when it is done
	void Poll();				// main loop: picks up a finished compile
	bool Loaded();
	extern int staleFaces;		// edited faces that no longer match the compile (for the toast)
	extern unsigned staleSince;	// GetTickCount when staleness began (0 = none)
	void Toggle();
	// the 3D view: draws the lit faces of the list over the base faces, call once per list per frame
	void DrawPass(Brush *list, const glm::vec3 &eye);
	void BeginFrame();
	extern unsigned frame;		// Face::qlDrawn == frame: the lightmap covers it this frame
}
