//==============================
//	Sky.h
//	the sky on sky faces in the .LIT Preview view, as the game shows it: the texture's two moving
//	cloud layers, or the skybox the map sets (worldspawn "sky": gfx\env\<name>rt.tga, bk, lf, ft, up, dn)
//==============================
#pragma once

#include <glm/glm.hpp>
#include <vector>

class Texture;

namespace Sky
{
	void BeginFrame(const glm::mat4 &view, const glm::vec3 &eye, int width, int height);	// start of the 3D view's frame
	void EndFrame();
	bool DrawFace(Texture *t, const std::vector<glm::vec3> &pts);	// false = not drawn (another view, or no sky): draw the face as usual
	void Reload();	// read the skybox files again
}
