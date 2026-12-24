//==============================
//	ObjExport.cpp
//==============================
// The selected brushes (or faces) as an .obj with texture coordinates, its .mtl, and the textures
// they use as .tga files in a folder next to it.

#include "pre.h"
#include "qe3.h"
#include "map.h"
#include "select.h"
#include "Texture.h"
#include "textures.h"
#include "Log.h"
#include "Theme.h"
#include "WndFiles.h"
#include "WndMain.h"
#include "WindowGL.h"
#include "ObjFile.h"
#include "ObjExport.h"

#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

namespace
{
	namespace fs = std::filesystem;

	// textures that never show in the game
	bool IsToolTexture(const std::string &n)
	{
		return n == "clip" || n == "trigger" || n == "origin" || n == "caulk" || !n.compare(0, 4, "skip") || !n.compare(0, 4, "hint");
	}

	bool AddSide(Face *f, ObjFile::Part &part, std::map<std::string, Texture*> &used, int &tools)
	{
		std::string name = f->texdef.Name();
		for (char &c : name)
			c = (char)tolower((unsigned char)c);
		if (IsToolTexture(name))
		{
			tools++;
			return false;
		}
		Winding &w = f->GetWinding();
		if (w.Count() < 3)
			return false;
		if (name.empty())
			name = "none";
		used[name] = f->texdef.Tex();

		ObjFile::Side side;
		side.tex = name;
		vec3 n(0);
		for (int i = 0; i < w.Count(); i++)
		{
			const Winding::vertex_t *v = w[i], *next = w[(i + 1) % w.Count()];
			side.pts.push_back({ v->point.x, v->point.y, v->point.z, v->s, v->t });
			n += glm::cross(v->point - w[0]->point, next->point - w[0]->point);
		}
		if (glm::dot(n, vec3(f->plane.normal)) < 0)
			std::reverse(side.pts.begin(), side.pts.end());	// the front faces out
		part.sides.push_back(side);
		return true;
	}

	// a texture's own pixels, read back from GL
	bool WriteTga(Texture *tex, const fs::path &file)
	{
		if (!tex || !WindowGL::wBaseHGLRC)
			return false;
		HDC prevDC = wglGetCurrentDC();
		HGLRC prevRC = wglGetCurrentContext();
		if (!wglMakeCurrent(WindowGL::wBaseHDC, WindowGL::wBaseHGLRC))
			return false;
		GLint w = 0, h = 0;
		std::vector<unsigned char> px;
		tex->glTex.Bind();
		glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &w);
		glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &h);
		if (w > 0 && h > 0 && w <= 4096 && h <= 4096)
		{
			px.resize((size_t)w * h * 4);
			glPixelStorei(GL_PACK_ALIGNMENT, 1);
			glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
		}
		tex->glTex.Unbind();
		if (prevRC)
			wglMakeCurrent(prevDC, prevRC);
		// else leave the base context current: the editor expects one to be
		if (px.empty())
			return false;

		const bool alpha = !tex->name.empty() && tex->name[0] == '{';
		const int bytes = alpha ? 4 : 3;
		unsigned char head[18] = { 0, 0, 2 };
		head[12] = (unsigned char)(w & 255); head[13] = (unsigned char)(w >> 8);
		head[14] = (unsigned char)(h & 255); head[15] = (unsigned char)(h >> 8);
		head[16] = (unsigned char)(bytes * 8);
		head[17] = alpha ? 8 : 0;	// rows from the bottom up
		std::vector<unsigned char> out(head, head + 18);
		for (int y = h - 1; y >= 0; y--)
			for (int x = 0; x < w; x++)
			{
				const unsigned char *p = &px[((size_t)y * w + x) * 4];
				out.insert(out.end(), { p[2], p[1], p[0] });
				if (alpha)
					out.push_back(p[3]);
			}
		std::ofstream f(file, std::ios::binary);
		f.write((const char *)out.data(), (std::streamsize)out.size());
		f.close();
		return !f.fail();
	}

	void Fail(const std::string &why)
	{
		Theme::Message(g_hwndMain, why.c_str(), "SlipgateEd: Export OBJ", MB_OK | MB_ICONWARNING);
	}
}

void ObjExport_Dialog()
{
	std::vector<ObjFile::Part> parts;
	std::map<std::string, Texture*> used;
	int tools = 0, sides = 0;
	for (Brush *b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = b->Next())
	{
		if (!b->owner || b->owner->IsPoint())
			continue;
		ObjFile::Part part;
		part.name = (b->owner->IsWorld() ? "brush" : b->owner->GetKeyValue("classname")) + "_" + std::to_string(parts.size() + 1);
		for (Face *f = b->faces; f; f = f->fnext)
			sides += AddSide(f, part, used, tools);
		if (!part.sides.empty())
			parts.push_back(part);
	}
	const size_t brushes = parts.size();
	if (!Selection::faces.empty())
	{
		ObjFile::Part part;
		part.name = "faces";
		for (Face *f : Selection::faces)
			sides += AddSide(f, part, used, tools);
		if (!part.sides.empty())
			parts.push_back(part);
	}
	if (parts.empty())
	{
		Fail(tools ? "The selection only has tool textures (clip, skip, hint, trigger), and those are not exported."
			: "Select the brushes or faces to export first.");
		return;
	}

	std::string file, dir = g_project.mapPath;
	if (g_map.hasFilename)
	{
		file = fs::path(g_map.name).stem().string() + ".obj";
		dir = fs::path(g_map.name).parent_path().string();
	}
	while (dir.size() > 3 && (dir.back() == '\\' || dir.back() == '/'))
		dir.pop_back();
	if (!Dlg_FileSave(file, dir.c_str(), "Wavefront OBJ (*.obj)\0*.obj\0\0", "Export Selection to OBJ",
			OFN_PATHMUSTEXIST | OFN_OVERWRITEPROMPT))
		return;
	fs::path obj(file);
	if (obj.extension().empty())
		obj += ".obj";
	fs::path mtl = obj;
	mtl.replace_extension(".mtl");
	const std::string texDir = obj.stem().string() + "_textures";

	Sys_BeginWait();
	std::ofstream o(obj);
	ObjFile::Write(o, mtl.filename().string(), parts);
	o.close();

	std::error_code ec;
	fs::create_directories(obj.parent_path() / texDir, ec);
	int images = 0;
	std::ofstream m(mtl);
	m << "# SlipgateEd\n";
	for (const auto &u : used)
	{
		std::string image = u.first;	// '*' can't be in a file name, a folder in the name (loose textures) must not be one here
		for (char &c : image)
			if (strchr("*/\\:?\"<>|", c))
				c = '#';
		image += ".tga";
		const vec3 col = u.second ? u.second->color : vec3(0.5f);
		m << "\nnewmtl " << u.first << "\nKa 0 0 0\nKs 0 0 0\nillum 1\n";
		if (WriteTga(u.second, obj.parent_path() / texDir / image))
		{
			images++;
			m << "Kd 1 1 1\nmap_Kd " << texDir << "/" << image << "\n";
			if (u.first[0] == '{')
				m << "map_d " << texDir << "/" << image << "\n";
		}
		else
			m << "Kd " << col.x << " " << col.y << " " << col.z << "\n";
	}
	m.close();
	Sys_EndWait();

	if (o.fail() || m.fail())
	{
		Fail("Couldn't write\n" + obj.string());
		return;
	}
	Log::Print(_S("Exported %d brushes, %d faces and %d textures to %s\n") << (int)brushes << sides << images << obj.string());
	if (tools)
		Log::Print(_S("%d faces with tool textures (clip, skip, hint, trigger) were left out\n") << tools);
}
