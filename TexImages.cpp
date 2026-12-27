//==============================
//	TexImages.cpp
//==============================

#include "pre.h"
#include "qe3.h"
#include "map.h"
#include "cfgvars.h"
#include "Texture.h"
#include "TextureGroup.h"
#include "textures.h"
#include "PaletteReader.h"
#include "Models.h"
#include "WndMain.h"
#include "Log.h"
#include "TexImages.h"

#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_TGA
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#include "stb_image.h"

#include <algorithm>
#include <fstream>
#include <map>
#include <string>
#include <vector>

namespace TexImages
{
	bool enabled = true;
	unsigned stamp = 1;

	namespace
	{
		struct Source { std::string dir, name; bool pak; int rank; };	// lower rank wins
		std::map<std::string, Source> files;	// "name" or "folder/name", lower case, without the extension
		bool listed = false;
		std::string listedBase, listedMap;

		std::string Lower(std::string s)
		{
			for (char &c : s)
				c = c == '\\' ? '/' : (char)tolower((unsigned char)c);
			return s;
		}

		std::string Stem(const std::string &path)
		{
			const size_t a = path.find_last_of("/\\"), from = a == std::string::npos ? 0 : a + 1;
			const size_t dot = path.find_last_of('.');
			return Lower(path.substr(from, dot == std::string::npos || dot < from ? std::string::npos : dot - from));
		}

		// name: from the game folder, "textures/..."
		void Add(const std::string &dir, const std::string &name, bool pak, int rank)
		{
			std::string key = Lower(name).substr(9);
			const size_t dot = key.find_last_of('.');
			if (dot == std::string::npos)
				return;
			const std::string ext = key.substr(dot + 1);
			const int e = ext == "tga" ? 0 : ext == "png" ? 1 : ext == "jpg" ? 2 : ext == "jpeg" ? 3 : -1;
			key.resize(dot);
			if (e < 0 || std::count(key.begin(), key.end(), '/') > 1)
				return;
			for (char &c : key)
				if (c == '#')
					c = '*';	// a file name can't have the * of the liquids
			const Source s = { dir, name, pak, rank * 4 + e };
			auto it = files.find(key);
			if (it == files.end())
				files[key] = s;
			else if (s.rank < it->second.rank)
				it->second = s;
		}

		void ListFolder(const std::string &dir, const std::string &sub, int rank)
		{
			WIN32_FIND_DATAA fd;
			HANDLE h = FindFirstFileA((dir + "/" + sub + "*").c_str(), &fd);
			if (h == INVALID_HANDLE_VALUE)
				return;
			do
			{
				if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
					Add(dir, sub + fd.cFileName, false, rank);
				else if (fd.cFileName[0] != '.' && sub == "textures/")
					ListFolder(dir, sub + fd.cFileName + "/", rank);
			} while (FindNextFileA(h, &fd));
			FindClose(h);
		}

		void ListPaks(const std::string &dir, int rank)
		{
			for (int i = 9; i >= 0; i--)	// later paks win, as in Models::ReadGameDir
			{
				std::ifstream pak(dir + "/pak" + std::to_string(i) + ".pak", std::ios::binary);
				std::vector<char> head, list;
				if (!pak || !Models::ReadBlock(pak, 0, 12, head) || memcmp(head.data(), "PACK", 4))
					continue;
				int ofs, len;
				memcpy(&ofs, &head[4], 4);
				memcpy(&len, &head[8], 4);
				if (!Models::ReadBlock(pak, ofs, len, list))
					continue;
				for (size_t e = 0; e + 64 <= list.size(); e += 64)
				{
					const std::string name(&list[e], strnlen(&list[e], 56));
					if (!_strnicmp(name.c_str(), "textures/", 9))
						Add(dir, name, true, rank);
				}
			}
		}

		void List()
		{
			listed = true;
			files.clear();
			std::string dir = listedBase;
			while (!dir.empty() && (dir.back() == '/' || dir.back() == '\\'))
				dir.pop_back();
			if (dir.empty())
				return;
			// the mod's folder first, then id1 beside it
			ListFolder(dir, "textures/", 0);
			ListPaks(dir, 1);
			const size_t p = dir.find_last_of("/\\");
			if (p != std::string::npos && _stricmp(dir.c_str() + p + 1, "id1"))
			{
				ListFolder(dir.substr(0, p) + "/id1", "textures/", 2);
				ListPaks(dir.substr(0, p) + "/id1", 3);
			}
			if (!files.empty())
				Log::PrintColor((std::to_string(files.size()) + " images in the textures folder\n").c_str(), Log::DimColor);
		}

		// the map's own folder, the textures folder itself, then a folder named like the texture's wad
		const Source *Find(Texture *t)
		{
			auto it = files.find(listedMap + "/" + t->name);
			if (it == files.end())
				it = files.find(t->name);
			if (it != files.end())
				return &it->second;
			for (TextureGroup *g : Textures::groups)
			{
				it = files.find(Stem(g->name) + "/" + t->name);
				if (it == files.end())
					continue;
				for (Texture *x = g->first; x; x = x->next)
					if (x == t)
						return &it->second;
			}
			return nullptr;
		}

		bool ReadSource(const Source &s, std::vector<char> &out)
		{
			if (s.pak)
				return Models::ReadGameDir(s.dir, s.name, out);
			std::ifstream f(s.dir + "/" + s.name, std::ios::binary | std::ios::ate);
			const long long size = f ? (long long)f.tellg() : 0;
			if (size <= 0 || size > (256 << 20))
				return false;
			out.resize((size_t)size);
			f.seekg(0);
			f.read(out.data(), (std::streamsize)size);
			return (long long)f.gcount() == size;
		}
	}

	void Rescan()
	{
		listed = false;
		stamp++;
	}

	void Check()
	{
		const std::string map = g_map.hasFilename ? Stem(g_map.name) : std::string();
		if (g_project.basePath != listedBase)
		{
			listedBase = g_project.basePath;
			listedMap = map;
			Rescan();
		}
		else if (map != listedMap)
		{
			listedMap = map;
			stamp++;
		}
	}

	bool Resolve(Texture *t)
	{
		if (!listed)
		{
			Check();
			List();
		}
		const Source *s = (t->showflags & BFL_SKY) ? nullptr : Find(t);	// a sky's two layers come from the wad
		if (!s)
		{
			t->image.reset();
			t->imageStamp = stamp;
			return true;
		}

		// big images take a while: a few per frame, the rest shows the wad's texture until its turn
		static double windowStart = 0, spent = 0;
		const double start = Sys_DoubleTime();
		if (start - windowStart > 0.06)
		{
			windowStart = start;
			spent = 0;
		}
		if (spent > 0.025)
		{
			WndMain_UpdateWindows(W_CAMERA | W_TEXTURE | W_SURF);
			return false;
		}

		t->image.reset();
		t->imageStamp = stamp;
		std::vector<char> file;
		int w = 0, h = 0, comp = 0;
		unsigned char *px = ReadSource(*s, file) ? stbi_load_from_memory((const unsigned char*)file.data(), (int)file.size(), &w, &h, &comp, 4) : nullptr;
		GLint most = 2048;
		glGetIntegerv(GL_MAX_TEXTURE_SIZE, &most);
		if (px && w <= most && h <= most)
		{
			byte gamma[256];	// the same brightness as the wad's textures
			PaletteReader().GenerateGammaTable(gamma);
			for (size_t i = 0, n = (size_t)w * h * 4; i < n; i++)
				if ((i & 3) != 3)
					px[i] = gamma[px[i]];
			t->image = std::make_unique<GLTexture>();
			t->image->alpha = t->glTex.alpha;
			t->image->Make(w, h, (const char*)px);
		}
		else
			Log::Warning((s->name + ": couldn't read this image, showing the wad's texture\n").c_str());
		if (px)
			stbi_image_free(px);
		spent += Sys_DoubleTime() - start;
		return true;
	}

	bool Decode(const void *file, int size, int &w, int &h, std::vector<unsigned char> &rgba)
	{
		int comp = 0;
		unsigned char *px = stbi_load_from_memory((const unsigned char*)file, size, &w, &h, &comp, 4);
		if (!px)
			return false;
		rgba.assign(px, px + (size_t)w * h * 4);
		stbi_image_free(px);
		return true;
	}
}
