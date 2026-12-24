//==============================
//	PortalView.cpp
//==============================
// Reads the .prt that qbsp leaves for vis and draws its portals as outlines. Nothing of it enters the map.
// The file is looked at again when a compile rewrites it, so the outlines follow the last build.

#include "pre.h"
#include "qe3.h"
#include "map.h"
#include "ExtCmd.h"
#include "Log.h"
#include "Theme.h"
#include "WndMain.h"
#include "points.h"
#include "PortalView.h"
#include "PrtFile.h"

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace
{
	namespace fs = std::filesystem;

	bool g_show = false;			// off at every start
	std::vector<float> g_lines;		// the outlines' ends, 3 floats each
	std::string g_file;				// what g_lines came from
	fs::file_time_type g_time;
	std::string g_map_;				// the map it was looked up for
	DWORD g_checked = 0;

	// the newest .prt of the open map: next to the .map, or where the last compile ran
	std::string Find(fs::file_time_type &time, std::string *tried = nullptr)
	{
		if (!g_map.hasFilename)
			return "";
		const fs::path map(g_map.name);
		const std::string base = map.stem().string();
		std::vector<std::string> dirs = { map.parent_path().string(), g_buildMapsDir, g_project.mapPath };
		std::string found;
		for (const std::string &d : dirs)
		{
			if (d.empty())
				continue;
			for (const char *suffix : { ".prt", "_compile.prt", "_region.prt" })
			{
				const fs::path p = fs::path(d) / (base + suffix);
				std::error_code ec;
				const fs::file_time_type t = fs::last_write_time(p, ec);
				if (tried)
					*tried += "  " + p.string() + "\n";
				if (ec || (!found.empty() && t <= time))
					continue;
				found = p.string();
				time = t;
			}
		}
		return found;
	}

	bool Load(const std::string &file, fs::file_time_type time)
	{
		std::ifstream in(file);
		std::vector<float> lines;
		std::string why;
		int count = 0;
		if (!in)
			why = "can't be opened";
		else if (PrtFile::Read(in, lines, count, why))
		{
			g_lines.swap(lines);
			g_file = file;
			g_time = time;
			Log::Print(_S("Portals: %d from %s\n") << count << file);
			return true;
		}
		Log::Warning(_S("Portals: %s %s\n") << file << why);
		return false;
	}

	void Clear()
	{
		g_lines.clear();
		g_file.clear();
	}

	// once a second while shown: another map, or a newer file from a compile
	void Refresh()
	{
		const DWORD now = GetTickCount();
		if (g_map_ == g_map.name && now - g_checked < 1000)
			return;
		g_checked = now;
		if (g_map_ != g_map.name)
			Clear();
		g_map_ = g_map.name;

		fs::file_time_type time;
		const std::string file = Find(time);
		if (file.empty())
		{	// qbsp removes the old one when the map leaks
			Clear();
			return;
		}
		if (file == g_file && time == g_time)
			return;
		// still being written: wait until it has been left alone for a moment
		if (fs::file_time_type::clock::now() - time < std::chrono::seconds(1))
			return;
		WndMain_UpdateWindows(W_SCENE);	// every view shows the new ones
		if (!Load(file, time))
		{	// don't read the same bad file every second
			g_lines.clear();
			g_file = file;
			g_time = time;
		}
	}

	void Toggle()
	{
		if (!g_show)
		{
			fs::file_time_type time;
			std::string tried;
			const std::string file = Find(time, &tried);
			if (file.empty())
			{
				Log::Print(_S("No portal file found. Looked for:\n%s") << tried);
				Theme::Message(g_hwndMain, "No portal file found.\n\nqbsp writes a .prt file next to the .bsp when the map has no leaks. Compile the map first.",
					"SlipgateEd: Portals", MB_OK | MB_ICONINFORMATION);
				return;
			}
			Clear();
			if (!Load(file, time))
			{
				Theme::Message(g_hwndMain, "The portal file could not be read. See the console for the reason.", "SlipgateEd: Portals", MB_OK | MB_ICONWARNING);
				return;
			}
			g_map_ = g_map.name;
			g_checked = GetTickCount();
		}
		else
			Clear();
		g_show = !g_show;
		WndMain_UpdateWindows(W_SCENE);
	}

	void DrawLines()
	{
		glEnableClientState(GL_VERTEX_ARRAY);
		glVertexPointer(3, GL_FLOAT, 0, g_lines.data());
		glDrawArrays(GL_LINES, 0, (GLsizei)(g_lines.size() / 3));
		glDisableClientState(GL_VERTEX_ARRAY);
	}

	void Begin()
	{
		glPushAttrib(GL_ENABLE_BIT | GL_CURRENT_BIT | GL_COLOR_BUFFER_BIT | GL_LINE_BIT | GL_DEPTH_BUFFER_BIT);
		glPushClientAttrib(GL_CLIENT_VERTEX_ARRAY_BIT);
		glDisable(GL_TEXTURE_1D);
		glDisable(GL_TEXTURE_2D);
		glDisable(GL_LIGHTING);
		glDisable(GL_LINE_STIPPLE);
		glEnable(GL_BLEND);
		glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
		glDepthMask(GL_FALSE);
		glLineWidth(1.0f);
	}

	void End()
	{
		glPopClientAttrib();
		glPopAttrib();
	}

	Ext::Reg r1({ "View", "Show Portals", nullptr, Toggle, nullptr, nullptr, [] { return g_show; } });
}

void PortalView::Draw3D()
{
	if (!g_show)
		return;
	Refresh();
	if (g_lines.empty())
		return;
	Begin();
	glEnable(GL_DEPTH_TEST);
	glDepthFunc(GL_LEQUAL);
	glColor4f(0.25f, 0.9f, 0.75f, 0.85f);
	DrawLines();
	glDisable(GL_DEPTH_TEST);	// a hint of the ones behind walls
	glColor4f(0.25f, 0.9f, 0.75f, 0.10f);
	DrawLines();
	End();
}

void PortalView::Draw2D()
{
	if (!g_show)
		return;
	Refresh();
	if (g_lines.empty())
		return;
	Begin();
	glDisable(GL_DEPTH_TEST);
	glColor4f(0.25f, 0.9f, 0.75f, 0.45f);
	DrawLines();
	End();
}
