#include "pre.h"
#include "qedefs.h"
#include "cfgvars.h"
#include "qfiles.h"
#include "strlib.h"
#include "texdef.h"
#include "Texture.h"
#include "TextureView.h"
#include "palette.h"
#include "TexImages.h"


/*
==================
Texture::Texture
==================
*/
Texture::Texture(int w, int h, const std::string& n, vec3 c, const char* texData) :
	next(nullptr), name(n), width(w), height(h), used(false), color(c)
{
	glTex.alpha = !n.empty() && n[0] == '{';	// fence texture: index 255 is see-through
	glTex.Make(w, h, texData);
	if (name.size() > MAX_TEXNAME)
	{
		name.resize(MAX_TEXNAME);
		name[MAX_TEXNAME - 1] = 0;
	}
	strlib::ToLower(name);
	SetFlags();
	if (texData && w == 2 * h && w >= 2 && !name.compare(0, 3, "sky"))
	{
		const int hw = w / 2;
		std::vector<char> back((size_t)hw * h * 4), front((size_t)hw * h * 4);
		const unsigned clear = g_palette.ColorAsInt(0);	// not quite black: the brightness settings lift it
		for (int y = 0; y < h; y++)
			for (int x = 0; x < hw; x++)
			{
				const char *f = texData + ((size_t)y * w + x) * 4;
				const char *b = texData + ((size_t)y * w + hw + x) * 4;
				memcpy(&front[((size_t)y * hw + x) * 4], f, 4);
				memcpy(&back[((size_t)y * hw + x) * 4], b, 4);
				if (!memcmp(f, &clear, 3))
					memset(&front[((size_t)y * hw + x) * 4], 0, 4);	// colour 0 is see-through
				else
					front[((size_t)y * hw + x) * 4 + 3] = (char)255;
				back[((size_t)y * hw + x) * 4 + 3] = (char)255;
			}
		skyBack.Make(hw, h, back.data());
		skyFront.alpha = true;	// or the clouds would hide the back layer
		skyFront.Make(hw, h, front.data());
		sky2 = true;
	}
}

void Texture::Bind()
{
	if (TexImages::enabled && glGenerateMipmap && (imageStamp == TexImages::stamp || TexImages::Resolve(this)) && image)
		image->Bind();
	else
		glTex.Bind();
}

void Texture::Use()
{
	if (!used && g_cfgUI.HideUnusedTextures)
		g_vTexture.Refresh();

	used = true;
}

/*
==================
Texture::SetFlags
==================
*/
void Texture::SetFlags()
{
	showflags = 0;

	if (name._Starts_with("*"))
		showflags |= BFL_LIQUID | BFL_TRANS;
	else if (name._Starts_with("sky"))
		showflags |= BFL_SKY;
	else if (name._Starts_with("clip"))
		showflags |= BFL_CLIP | BFL_TRANS;
	else if (name._Starts_with("hint"))
		showflags |= BFL_HINT | BFL_TRANS;
	else if (name._Starts_with("skip") || name._Starts_with("caulk"))
		showflags |= BFL_SKIP;
	else if (name._Starts_with("trigger"))
		showflags |= BFL_TRANS;
}
