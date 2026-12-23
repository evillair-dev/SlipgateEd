//==============================
//	TexDef.cpp
//==============================

#include "pre.h"
#include "qe3.h"
#include "texture.h"
#include "Textures.h"
#include "texdef.h"

void TexDef::Reset()
{
	tex = nullptr;
	name = "";
	before = "";
	rotate = { 0 };
	valve = false;
	axis[0] = axis[1] = dvec3(0);
	shift[0] = shift[1] = 0;
	scale[0] = scale[1] = g_qeglobals.d_fDefaultTexScale;
}

// turn the axis pair the same way the standard format's rotation turns its texture
void TexDef::RotateAxes(float degrees)
{
	double a = degrees * Q_PI / 180.0;
	dvec3 u = axis[0], v = axis[1];
	axis[0] = u * cos(a) - v * sin(a);
	axis[1] = u * sin(a) + v * cos(a);
}

void TexDef::SetRotation(float degrees)
{
	if (valve && degrees != rotate)
		RotateAxes(degrees - rotate);
	rotate = degrees;
}

void TexDef::Set(Texture* stx)
{
	tex = stx; 
	gen = Texture::generation;
	if (name != tex->name)
		before.clear();
	name = tex->name;
	tex->Use();
}
void TexDef::Set(const char* txn)
{
	if (name != txn)
		before.clear();
	name = std::string(txn); 
	tex = Textures::ForName(name);
	tex->Use();
}
void TexDef::Set(const std::string& txn)
{
	if (name != txn)
		before.clear();
	name = txn; 
	tex = Textures::ForName(name);
	tex->Use();
}
void TexDef::SetTemp(const std::string_view txn)
{
	name = txn;
	tex = nullptr;
}

Texture* const TexDef::Tex()
{
	if (tex && gen != Texture::generation)
		tex = nullptr;	// some texture was deleted (wad reload): the pointer may dangle
	if (!tex)
	{
		if (name.empty())
			name = "none";
		tex = Textures::ForName(name);
		gen = Texture::generation;
	}
	return tex;
}

const std::string& TexDef::Name()
{
	if (name.empty())
		name = "none";
	return name;
}

void TexDef::Clamp()
{
	int i;
	Texture* tex = Tex();

	// lunaran: don't bound a value by repeatedly summing floats
	for (i = 0; i * tex->width < shift[0]; i++);
	shift[0] -= i * tex->width;
	for (i = 0; i * tex->height < shift[1]; i++);
	shift[1] -= i * tex->height;

	for (i = 0; i * tex->width > shift[0]; i--);
	shift[0] -= i * tex->width;
	for (i = 0; i * tex->height > shift[1]; i--);
	shift[1] -= i * tex->height;
}
