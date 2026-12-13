#include "pre.h"
#include "BinaryFileReader.h"
#include "WadReader.h"
#include "StringFormatter.h"
#include "Texture.h"
#include "Textures.h"
#include "TextureGroup.h"

#include "Palette.h"
#include "qfiles.h"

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

		unsigned int j, count;
		byte* src;
		color = vec3(0);

		src = (byte*)qmip + qmip->offsets[0];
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

		// instantiate a Texture and give it *miptex to draw parms and bitmap data from
		wad->Add(new Texture(qmip->width, qmip->height, qmip->name, color, (char*)texbuf.data()));
	}

	return wad;
}
