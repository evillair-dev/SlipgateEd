#include "pre.h"
#include "BinaryFileReader.h"
#include "WadReader.h"
#include "StringFormatter.h"
#include "Texture.h"
#include "Textures.h"
#include "TextureGroup.h"

#include "Palette.h"
#include "qfiles.h"
#include "strlib.h"
#include <fstream>

//  .MIP file format
#define	TYP_MIPTEX	68
#define	MIPLEVELS	4

struct miptex_t
{
	char		name[MAX_TEXNAME];
	unsigned	width, height;
	unsigned	offsets[MIPLEVELS];	// four mip maps stored
};

struct wadinfo_t
{
	char	identification[4];	// should be WAD2 or 2DAW
	int		numlumps;
	int		infotableofs;
};

struct lumpinfo_t
{
	int		filepos;
	int		disksize;
	int		size;				// uncompressed
	char	type;
	char	compression;
	char	pad1, pad2;
	char	name[16];			// must be null terminated
};

//=============================================================================

/*
==================
Mip_ToTexture

a miptex's first mip (palette indices, rows top-down) to a Texture. wads and the
texture lump of a .bsp store them the same way
==================
*/
static Texture* Mip_ToTexture(const miptex_t* qmip, const byte* src, std::vector<unsigned int>& texbuf)
{
	unsigned int j, count;
	vec3 color = vec3(0);

	count = qmip->width * qmip->height;
	texbuf.resize(count);

	// The bitmaps in wads are upside down, which is right side up relative to a 
	// GL bottom-left-origin, so we can just copy straight
	for (j = 0; j < count; ++j)
	{
		texbuf[j] = g_palette.ColorAsInt(src[j]);
		color += g_palette.ColorAsVec3(src[j]);
	}
	color = color / (float)count;

	// '{' fence textures: palette index 255 is see-through. those texels get alpha 0 and the
	// colour of their solid neighbours, so filtering and mips don't bleed pink or black into the edges
	if (qmip->name[0] == '{')
	{
		const int w = qmip->width, h = qmip->height;
		int solid = 0;
		color = vec3(0);
		for (j = 0; j < count; ++j)
		{
			if (src[j] != 255)
			{
				color += g_palette.ColorAsVec3(src[j]);
				solid++;
				continue;
			}
			const int x = j % w, y = j / w;
			unsigned r = 0, g = 0, b = 0, n = 0;
			for (int dy = -1; dy <= 1; dy++)
				for (int dx = -1; dx <= 1; dx++)
				{
					const byte c = src[((y + dy + h) % h) * w + (x + dx + w) % w];
					if (c == 255)
						continue;
					const unsigned v = g_palette.ColorAsInt(c);
					r += v & 255; g += (v >> 8) & 255; b += (v >> 16) & 255; n++;
				}
			texbuf[j] = n ? (r / n) | ((g / n) << 8) | ((b / n) << 16) : 0;	// alpha 0
		}
		color = solid ? color / (float)solid : vec3(0.5f);
	}

	// names in a .bsp may lack the terminating 0 at 16 chars
	char name[MAX_TEXNAME + 1] = {};
	memcpy(name, qmip->name, MAX_TEXNAME);
	return new Texture(qmip->width, qmip->height, name, color, (char*)texbuf.data());
}




/*
==================
WadReader::Read
==================
*/
TextureGroup* WadReader::Read(const std::string& filename)
{
	BinaryFileReader fr;
	wadinfo_t *wadinfo;
	lumpinfo_t *lumps;
	std::vector<char> buf;
	std::vector<unsigned int> texbuf;
	char* bufp;

	try
	{
		fr.Open(filename);
	}
	catch (qe3_exception) 
	{
		Log::Warning(_S("Couldn't open wad %s\n") << filename);
		return nullptr;
	}

	buf.resize(fr.Size());
	bufp = buf.data();

	fr.ReadAll(buf.data());
	wadinfo = (wadinfo_t*)bufp;

	if (strncmp(wadinfo->identification, "WAD2", 4))
	{
		Log::Warning(_S("Couldn't load wad %s (not a valid WAD2 file)\n") << filename);
		return nullptr;
	}

	lumps = (lumpinfo_t*)(&buf[wadinfo->infotableofs]);
	TextureGroup* wad = new TextureGroup();
	wad->name = filename;

	for (int i = 0; i < wadinfo->numlumps; ++i)
	{
		if (lumps[i].type != TYP_MIPTEX)
		{
			continue;	// palettes, pics and fonts in a wad are not textures: skipped without a warning
		}

		miptex_t* qmip = (miptex_t*)(&buf[lumps[i].filepos]);
		vec3 color;

		if (qmip->width > 1024 || qmip->width < 1 || qmip->height > 1024 || qmip->height < 1)
		{
			Log::Warning(_S("%s has bad size, ignoring") << lumps[i].name);
			continue;
		}

		if (lumps[i].filepos + (qmip->width * qmip->height) > fr.Size())
		{
			Log::Warning(_S("%s is incomplete, stopping after %i textures") << lumps[i].name << i);
			break;
		}

		wad->Add(Mip_ToTexture(qmip, (const byte*)qmip + qmip->offsets[0], texbuf));
	}

	return wad;
}

/*
==================
WadReader::ReadBsp

the textures a compiled map carries in its texture lump (lump 2 in BSP29, BSP2
and 2PSB alike). want() says which names to take (lower case); a texture qbsp
left without pixels (-notex, or a name it couldn't find) is counted in noPixels.
returns nullptr with a reason in why when the file can't be used
==================
*/
TextureGroup* WadReader::ReadBsp(const std::string& filename, const std::function<bool(const std::string&)>& want, int& total, int& noPixels, std::string& why)
{
	total = noPixels = 0;
	std::ifstream f(filename, std::ios::binary);
	if (!f)
	{
		why = "couldn't open it";
		return nullptr;
	}
	f.seekg(0, std::ios::end);
	const long long fileSize = (long long)f.tellg();
	f.seekg(0, std::ios::beg);

	int header[1 + 15 * 2] = {};
	if (fileSize < (long long)sizeof(header) || !f.read((char*)header, sizeof(header)))
	{
		why = "too short to be a .bsp";
		return nullptr;
	}
	const int version = header[0];
	const int VER_BSP29 = 29, VER_HL = 30, VER_BSP2 = 'B' | ('S' << 8) | ('P' << 16) | ('2' << 24), VER_BSP2RMQ = '2' | ('P' << 8) | ('S' << 16) | ('B' << 24);
	if (version == VER_HL)
	{
		why = "Half-Life .bsp (version 30) isn't supported";
		return nullptr;
	}
	if (version != VER_BSP29 && version != VER_BSP2 && version != VER_BSP2RMQ)
	{
		why = "not a Quake .bsp (BSP29, BSP2 or 2PSB)";
		return nullptr;
	}
	const long long lumpOfs = header[1 + 2 * 2], lumpLen = header[1 + 2 * 2 + 1];	// lump 2: textures
	if (lumpLen < 4 || lumpOfs < 0 || lumpOfs + lumpLen > fileSize)
	{
		why = "it has no texture lump";
		return nullptr;
	}

	std::vector<char> lump((size_t)lumpLen);
	f.seekg(lumpOfs, std::ios::beg);
	if (!f.read(lump.data(), lumpLen))
	{
		why = "couldn't read its texture lump";
		return nullptr;
	}

	const int count = *(const int*)lump.data();
	if (count < 0 || 4 + (long long)count * 4 > lumpLen)
	{
		why = "its texture lump is damaged";
		return nullptr;
	}
	const int* ofs = (const int*)(lump.data() + 4);

	TextureGroup* group = new TextureGroup();
	group->name = filename;
	group->fromBsp = true;
	std::vector<unsigned int> texbuf;
	for (int i = 0; i < count; ++i)
	{
		if (ofs[i] < 0 || ofs[i] + (long long)sizeof(miptex_t) > lumpLen)
			continue;	// -1: a texture qbsp couldn't find at all
		const miptex_t* qmip = (const miptex_t*)(lump.data() + ofs[i]);
		char name[MAX_TEXNAME + 1] = {};
		memcpy(name, qmip->name, MAX_TEXNAME);
		std::string lc = name;
		strlib::ToLower(lc);
		if (lc.empty())
			continue;
		total++;
		if (qmip->width < 1 || qmip->height < 1 || qmip->width > 4096 || qmip->height > 4096)
			continue;
		const long long pixels = (long long)ofs[i] + qmip->offsets[0];
		if (!qmip->offsets[0] || pixels + (long long)qmip->width * qmip->height > lumpLen)
		{
			noPixels++;	// a header only: -notex, or kept out of the .bsp
			continue;
		}
		if (!want(lc))
			continue;
		group->Add(Mip_ToTexture(qmip, (const byte*)lump.data() + pixels, texbuf));
	}
	return group;
}
