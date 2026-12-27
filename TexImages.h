//==============================
//	TexImages.h
//	.tga, .png and .jpg images from the game's textures folder, shown in place of the wad texture of the
//	same name as the engines do. the wad still gives the size, so scale and offsets stay as they are,
//	and nothing about them is saved in the map
//==============================
#pragma once

#include <string>
#include <vector>

class Texture;

namespace TexImages
{
	extern bool enabled;		// View > Toggle > External Textures
	extern unsigned stamp;		// Texture::imageStamp == stamp: looked up already
	void Rescan();				// list the folders again and read the images again
	void Check();				// once a frame: another map or mod has other images
	bool Resolve(Texture *t);	// finds and reads a texture's image; false = not now, there is a time limit per frame
	bool Decode(const void *file, int size, int &w, int &h, std::vector<unsigned char> &rgba);	// an image file in memory
}
