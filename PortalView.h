//==============================
//	PortalView.h
//	View > Show Portals: the compiler's .prt file (the openings vis sees through between leafs),
//	drawn as outlines in the 3D and 2D views
//==============================
#pragma once

namespace PortalView
{
	void Draw3D();	// call with the camera's matrices set
	void Draw2D();	// in world coordinates
}
