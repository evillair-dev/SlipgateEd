//==============================
//	UVStrip.h
//==============================
#pragma once

#include <vector>
#include <glm/glm.hpp>

class CmdTextureMod;

// Unwrap: the selected faces laid out flat, with one texture across all of them. The Surface
// panel's UV view shows the layout and moves the texture on it; there is no window of its own
namespace UVStrip
{
	// the texture on the layout. texels from a place on it (s to the right, t down, world units):
	//	u = (s cos - t sin) / su + ou		v = (s sin + t cos) / sv + ov
	struct Params { double su = 1, sv = 1, ang = 0, ou = 0, ov = 0; };

	bool Can();			// enough faces are selected
	bool On();			// the selected faces are unwrapped: their textures join up on the layout
	void Unwrap();		// do that, as one undo step

	// only good right after On() said yes
	const Params &Get();
	const std::vector<std::vector<glm::dvec2>> &Flat();	// the faces' corners on the layout
	glm::dvec2 Size();

	glm::dvec2 Texel(const Params &p, const glm::dvec2 &at);
	Params KeepAt(Params p, const Params &was, const glm::dvec2 &at);	// p, moved so the texel there stays
	double Wrap(double angle);		// into -180..180

	void Write(CmdTextureMod *cmd, const Params &p);	// into a command that is still being dragged
	void Apply(const Params &p);						// as an undo step of its own
}
