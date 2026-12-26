#pragma once

#include "mathlib.h"
#include "GLTexture.h"
#include <memory>
#include <string>
#include <vector>

//constexpr int MAX_TEXNAME = 16;

class Texture
{
public:
	Texture(int w, int h, const std::string& n, const vec3 c, const char* texData);
	~Texture() { generation++; }
	static inline unsigned generation = 0;	// bumped on every delete, so cached pointers can be revalidated

	Texture*	next;
	std::string	name;		// must remain limited to the WAD2 spec (16)
	int			width, height;
	GLTexture	glTex;		// gl bind
	std::unique_ptr<GLTexture>	image;	// shown instead: an image from the textures folder (TexImages.h)
	unsigned	imageStamp = 0;
	void		Bind();			// what the views show: the image if there is one, else glTex
	vec3		color;			// for flat shade mode
	bool		used;			// true = is present on the level
	unsigned	showflags;

	// animated sets (+0name.. +9name, +aname.. +jname): the frames, found lazily
	std::vector<Texture*>	animSeq;
	size_t					animStamp = (size_t)-1;

	// quake sky (2:1): the right half is the solid back layer, the left half the clouds in front
	GLTexture	skyBack, skyFront;
	bool		sky2 = false;

	void	Use();
private:
	void	SetFlags();
};
