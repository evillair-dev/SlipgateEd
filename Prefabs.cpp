//==============================
//	Prefabs.cpp
//==============================

#include "pre.h"
#include "qe3.h"
#include "Prefabs.h"
#include "ExtCmd.h"
#include "map.h"
#include "MapWriter.h"
#include "select.h"
#include "Command.h"
#include "CmdPaste.h"
#include "CmdTranslate.h"
#include "Groups.h"
#include "Log.h"
#include "Theme.h"
#include "CameraView.h"
#include <algorithm>
#include <fstream>
#include <sstream>
#include <vector>

namespace
{
	std::vector<std::string> s_files;	// full paths, index = menu id - CMD_BASE

	std::string Dir()
	{
		char path[MAX_PATH];
		GetModuleFileNameA(NULL, path, MAX_PATH);
		std::string s(path);
		return s.substr(0, s.find_last_of('\\') + 1) + "prefabs";
	}

	std::string Escaped(const std::string &s)
	{
		std::string o;
		for (char c : s)
		{
			o += c;
			if (c == '&')
				o += '&';
		}
		return o;
	}

	// one folder: subfolders first (as submenus), then the .map files
	HMENU Level(const std::string &dir, int depth)
	{
		std::vector<std::string> dirs, files;
		WIN32_FIND_DATAA fd;
		HANDLE h = FindFirstFileA((dir + "\\*").c_str(), &fd);
		if (h != INVALID_HANDLE_VALUE)
		{
			do
			{
				std::string n = fd.cFileName;
				if (n == "." || n == "..")
					continue;
				if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
					dirs.push_back(n);
				else if (n.size() > 4 && _stricmp(n.c_str() + n.size() - 4, ".map") == 0)
					files.push_back(n);
			} while (FindNextFileA(h, &fd));
			FindClose(h);
		}
		std::sort(dirs.begin(), dirs.end(), [](const std::string &a, const std::string &b) { return _stricmp(a.c_str(), b.c_str()) < 0; });
		std::sort(files.begin(), files.end(), [](const std::string &a, const std::string &b) { return _stricmp(a.c_str(), b.c_str()) < 0; });

		HMENU m = CreatePopupMenu();
		int added = 0;
		if (depth < 3)
		{
			for (const std::string &d : dirs)
			{
				HMENU sub = Level(dir + "\\" + d, depth + 1);
				if (GetMenuItemCount(sub) > 0)
				{
					AppendMenuA(m, MF_POPUP, (UINT_PTR)sub, Escaped(d).c_str());
					added++;
				}
				else
					DestroyMenu(sub);
			}
		}
		for (const std::string &f : files)
		{
			if ((int)s_files.size() >= Prefabs::CMD_MAX)
				break;
			AppendMenuA(m, MF_STRING, Prefabs::CMD_BASE + (UINT)s_files.size(), Escaped(f.substr(0, f.size() - 4)).c_str());
			s_files.push_back(dir + "\\" + f);
			added++;
		}
		return m;
	}

	bool ReadFile(const std::string &path, std::string &out)
	{
		std::ifstream in(path, std::ios::binary);
		if (!in)
			return false;
		std::stringstream ss;
		ss << in.rdbuf();
		out = ss.str();
		return !out.empty();
	}

	// letters, digits, space, _ - . and one level of folder ("walls/arch")
	std::string Clean(const std::string &in)
	{
		std::string o;
		for (char c : in)
		{
			if (c == '/' || c == '\\')
				o += '\\';
			else if (isalnum((unsigned char)c) || c == ' ' || c == '_' || c == '-' || c == '.')
				o += c;
		}
		// no leading/trailing separators or dots, no "..", no empty parts
		std::string r, part;
		std::vector<std::string> parts;
		for (char c : o)
		{
			if (c == '\\') { parts.push_back(part); part.clear(); }
			else part += c;
		}
		parts.push_back(part);
		for (std::string &p : parts)
		{
			while (!p.empty() && (p.back() == '.' || p.back() == ' '))
				p.pop_back();
			while (!p.empty() && (p.front() == '.' || p.front() == ' '))
				p.erase(p.begin());
			if (!p.empty())
				r += (r.empty() ? "" : "\\") + p;
		}
		return r;
	}

	void SaveSelection()
	{
		if (!Selection::HasBrushes())
		{
			Log::Warning("Select something to save as a prefab first.");
			return;
		}
		std::string name = "prefab";
		if (!Groups_Prompt(g_hwndMain, "Save Prefab", "Name (folder/name for a subfolder):", name))
			return;
		name = Clean(name);
		if (name.empty())
		{
			Log::Warning("Not a usable prefab name.");
			return;
		}
		const std::string dir = Dir();
		CreateDirectoryA(dir.c_str(), NULL);
		// subfolder, one level
		size_t cut = name.find_last_of('\\');
		if (cut != std::string::npos)
			CreateDirectoryA((dir + "\\" + name.substr(0, cut)).c_str(), NULL);
		const std::string path = dir + "\\" + name + ".map";
		if (GetFileAttributesA(path.c_str()) != INVALID_FILE_ATTRIBUTES &&
			Theme::Message(g_hwndMain, ("\"" + name + "\" already exists. Replace it?").c_str(), "Save Prefab", MB_YESNO | MB_ICONQUESTION) != IDYES)
			return;

		std::stringstream sstr;
		MapWriter mw;
		mw.WriteMap(g_map, sstr, (int)MapWriter::BrushListFlag::SELECTED);
		std::ofstream out(path, std::ios::binary);
		if (!out)
		{
			Log::Warning(_S("Couldn't write %s\n") << path);
			return;
		}
		out << sstr.str();
		Log::Print(_S("Saved prefab \"%s\"\n") << name);
	}

	void OpenFolder()
	{
		const std::string dir = Dir();
		CreateDirectoryA(dir.c_str(), NULL);
		ShellExecuteA(NULL, "open", dir.c_str(), NULL, NULL, SW_SHOWNORMAL);
	}

	std::string Plain(const char *s)
	{
		std::string o;
		for (; *s; s++)
			if (*s != '&')
				o += *s;
		return o;
	}

	void Fill(HMENU m);
}

HMENU Prefabs::BuildMenu()
{
	HMENU m = CreatePopupMenu();
	Fill(m);
	return m;
}

namespace
{
void Fill(HMENU m)
{
	s_files.clear();
	AppendMenuA(m, MF_STRING | (Selection::HasBrushes() ? MF_ENABLED : MF_GRAYED), Prefabs::CMD_SAVE, "Save Selection as Prefab...");
	AppendMenuA(m, MF_STRING, Prefabs::CMD_OPEN, "Open Prefabs Folder");
	AppendMenuA(m, MF_SEPARATOR, 0, NULL);
	HMENU list = Level(Dir(), 0);
	if (GetMenuItemCount(list) == 0)
	{
		AppendMenuA(m, MF_STRING | MF_GRAYED, 0, "(no prefabs yet)");
		DestroyMenu(list);
	}
	else
	{	// splice the entries in flat: move items out of the temp popup
		const int n = GetMenuItemCount(list);
		for (int i = 0; i < n; i++)
		{
			char text[260] = "";
			MENUITEMINFOA mi = { sizeof(mi) };
			mi.fMask = MIIM_ID | MIIM_SUBMENU | MIIM_STRING | MIIM_FTYPE;
			mi.dwTypeData = text;
			mi.cch = sizeof(text);
			GetMenuItemInfoA(list, i, TRUE, &mi);
			if (mi.hSubMenu)
				AppendMenuA(m, MF_POPUP, (UINT_PTR)mi.hSubMenu, text);
			else
				AppendMenuA(m, MF_STRING, mi.wID, text);
		}
		// the submenus now belong to m; free only the shell of the temp popup
		for (int i = n - 1; i >= 0; i--)
			RemoveMenu(list, i, MF_BYPOSITION);
		DestroyMenu(list);
	}
}
}

void Prefabs::OnInitMenuPopup(HMENU bar, HMENU popup)
{
	if (!bar || !popup)
		return;
	HMENU tools = nullptr;
	for (int i = 0; i < GetMenuItemCount(bar) && !tools; i++)
	{
		char buf[128] = "";
		GetMenuStringA(bar, i, buf, sizeof(buf), MF_BYPOSITION);
		if (_stricmp(Plain(buf).c_str(), "Tools") == 0)
			tools = GetSubMenu(bar, i);
	}
	if (!tools || tools != popup)
		return;
	HMENU sub = nullptr;
	for (int i = 0; i < GetMenuItemCount(tools) && !sub; i++)
	{
		char buf[128] = "";
		GetMenuStringA(tools, i, buf, sizeof(buf), MF_BYPOSITION);
		if (strcmp(buf, "Prefabs") == 0)
			sub = GetSubMenu(tools, i);
	}
	if (!sub)
	{
		AppendMenuA(tools, MF_SEPARATOR, 0, NULL);
		sub = CreatePopupMenu();
		AppendMenuA(tools, MF_POPUP, (UINT_PTR)sub, "Prefabs");
	}
	while (GetMenuItemCount(sub) > 0)
		DeleteMenu(sub, 0, MF_BYPOSITION);
	Fill(sub);
}

void WndCamera_PasteTextHere(const std::string &text, const vec3 hit, const vec3 normal);

void Prefabs::MainMenuCommand(int id)
{
	std::string text;
	if (Run(id, &text))
		return;
	// centre of the 3D view: on the surface there, else a little way out in front
	const int w = g_vCamera.GetWidth(), h = g_vCamera.GetHeight();
	vec3 ray;
	g_vCamera.PointToRay(w / 2, h / 2, ray);
	trace_t t = Selection::TestRay(g_vCamera.GetOrigin(), ray, SF_NOFIXEDSIZE | SF_CAMERA);
	if (t.brush && t.face)
		WndCamera_PasteTextHere(text, g_vCamera.GetOrigin() + ray * t.dist, vec3(t.face->plane.normal));
	else
		WndCamera_PasteTextHere(text, g_vCamera.GetOrigin() + ray * 256.0f, vec3(0, 0, 1));
}

bool Prefabs::IsCmd(int id)
{
	return id == CMD_SAVE || id == CMD_OPEN || (id >= CMD_BASE && id < CMD_BASE + CMD_MAX);
}

bool Prefabs::Run(int id, std::string *insertText)
{
	if (id == CMD_SAVE)
	{
		SaveSelection();
		return true;
	}
	if (id == CMD_OPEN)
	{
		OpenFolder();
		return true;
	}
	const size_t idx = (size_t)(id - CMD_BASE);
	if (idx >= s_files.size())
		return true;
	std::string text;
	if (!ReadFile(s_files[idx], text))
	{
		Log::Warning(_S("Couldn't read %s\n") << s_files[idx]);
		return true;
	}
	if (insertText)
		*insertText = text;
	return false;
}

void Prefabs::Insert2D(const std::string &text, const vec3 &org, int axis)
{
	CmdPaste *cmdP = new CmdPaste(text);
	if (!g_cmdQueue.Complete(cmdP) || !Selection::HasBrushes())
		return;
	Selection::CalcBounds();	// the cached bounds lag a frame behind
	vec3 mins, maxs;
	if (!Selection::GetBounds(mins, maxs))
		return;
	vec3 center = (mins + maxs) * 0.5f;
	vec3 delta = org - center;
	delta[axis] = g_qeglobals.d_v3WorkMin[axis] - mins[axis];
	delta = pointOnGrid(delta);
	if (delta == vec3(0))
		return;
	CmdTranslate *cmd = new CmdTranslate();
	cmd->UseBrushes(&g_brSelectedBrushes);
	cmd->TextureLock(g_qeglobals.d_bTextureLock);
	cmd->Translate(delta, true);
	g_cmdQueue.Complete(cmd);
	WndMain_UpdateWindows(W_SCENE);
}
