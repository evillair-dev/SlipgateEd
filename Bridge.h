//==============================
//	Bridge.h
//==============================
#pragma once

#include <vector>

// Array > Bridge...: with two faces selected, fills the gap between them with a chain of
// convex brushes that follows the face normals into an arch. a small panel sets the cuts,
// the ghosts show the result live, Build makes the brushes (one undo step)
namespace Bridge
{
	extern bool active;
	extern std::vector<std::vector<vec3>> rings;	// the cross sections, end to end
	extern std::vector<std::vector<vec3>> fill;		// Fill: prisms (front loop, then back loop) up to the arch's rectangle

	bool CanOpen();		// two selected faces with the same number of corners
	void Open(bool plain = false);	// plain: a straight loft (Generate > Bridge) instead of the arch
	void Close();
	bool Message(MSG *msg);
}
