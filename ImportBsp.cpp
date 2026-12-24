//==============================
//	ImportBsp.cpp
//==============================
// File > Import BSP...: copies the .bsp to a temp folder, runs "bsputil --decompile" on the
// copy (bsputil writes its .map beside its input, so nothing next to the original is touched)
// and loads the result as a new unsaved map. bsputil.exe comes from the Build Settings tools folder.

#include "pre.h"
#include "qe3.h"
#include "map.h"
#include "Layers.h"
#include "Log.h"
#include "IO.h"
#include "Theme.h"
#include "WndMain.h"
#include "WndFiles.h"
#include "BuildDlg.h"
#include "points.h"
#include "ImportBsp.h"

#include <algorithm>
#include <fstream>
#include <string>
#include <vector>

namespace
{
	void Fail(const std::string &text)
	{
		Log::Warning(("Import BSP: " + text + "\n").c_str());
		Theme::Message(g_hwndMain, text.c_str(), "Import BSP", MB_OK | MB_ICONERROR);
	}

	void Remove(const std::string &path)
	{
		SetFileAttributesA(path.c_str(), FILE_ATTRIBUTE_NORMAL);	// a copy of a read-only file is read-only
		DeleteFileA(path.c_str());
	}

	// the .map files bsputil left in the temp folder
	std::vector<std::string> Maps(const std::string &dir)
	{
		std::vector<std::string> out;
		WIN32_FIND_DATAA fd;
		HANDLE h = FindFirstFileA((dir + "*.map").c_str(), &fd);
		if (h == INVALID_HANDLE_VALUE)
			return out;
		do
			out.push_back(dir + fd.cFileName);
		while (FindNextFileA(h, &fd));
		FindClose(h);
		return out;
	}

	std::string ReadText(const std::string &path)
	{
		std::ifstream in(path, std::ios::binary);
		return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
	}

	// the last lines the tool printed, for the error box
	std::string Tail(const std::string &path)
	{
		std::vector<std::string> lines;
		std::string cur;
		for (char c : ReadText(path) + "\n")
		{
			if (c != '\r' && c != '\n')
			{
				cur.push_back(c);
				continue;
			}
			if (cur.find_first_not_of(" \t") != std::string::npos)
				lines.push_back(cur.substr(0, 100));
			cur.clear();
		}
		std::string out;
		for (size_t i = lines.size() > 6 ? lines.size() - 6 : 0; i < lines.size(); i++)
			out += "\n" + lines[i];
		return out;
	}

	// runs hidden with its output in the log file. false + why if it couldn't run to the end
	bool RunTool(const std::string &command, const std::string &dir, const std::string &logPath, DWORD &code, std::string &why)
	{
		SECURITY_ATTRIBUTES sa = { sizeof(sa), NULL, TRUE };
		HANDLE out = CreateFileA(logPath.c_str(), GENERIC_WRITE, FILE_SHARE_READ, &sa, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
		if (out == INVALID_HANDLE_VALUE)
		{
			why = "Couldn't write to the temp folder.";
			return false;
		}
		HANDLE nul = CreateFileA("NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, NULL);
		STARTUPINFOA si = { sizeof(si) };
		si.dwFlags = STARTF_USESTDHANDLES;
		si.hStdOutput = si.hStdError = out;
		si.hStdInput = nul;	// a "press any key" must not hang the editor
		PROCESS_INFORMATION pi = {};
		std::string line = command;
		const BOOL ok = CreateProcessA(NULL, &line[0], NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, dir.c_str(), &si, &pi);
		bool done = false;
		if (ok)
		{
			done = WaitForSingleObject(pi.hProcess, 5 * 60 * 1000) == WAIT_OBJECT_0;
			if (!done)
			{
				TerminateProcess(pi.hProcess, 1);	// the bsputil started just above
				why = "bsputil was still running after 5 minutes and was stopped.";
			}
			else
				GetExitCodeProcess(pi.hProcess, &code);
			CloseHandle(pi.hProcess);
			CloseHandle(pi.hThread);
		}
		else
			why = "Couldn't start bsputil.exe.";
		if (nul != INVALID_HANDLE_VALUE)
			CloseHandle(nul);
		CloseHandle(out);
		return done;
	}
}

void ImportBsp_Run()
{
	Build::Load();
	const std::string tools = Build::settings.tools;
	if (tools.empty())
	{
		Fail("Set the tools folder (the one with qbsp.exe) in File > Build > Build Settings first.\nImport BSP needs bsputil.exe from ericw-tools.");
		return;
	}
	const std::string exe = tools + "\\bsputil.exe";
	if (!IO::FileExists(exe))
	{
		Fail("bsputil.exe was not found in the tools folder:\n" + tools + "\n\nIt comes with ericw-tools.");
		return;
	}

	std::string dir = g_buildMapsDir.empty() ? g_project.mapPath : g_buildMapsDir;
	std::replace(dir.begin(), dir.end(), '/', '\\');
	while (dir.size() > 3 && dir.back() == '\\')
		dir.pop_back();
	std::string bsp;
	if (!Dlg_FileOpen(bsp, dir.c_str(), "Quake BSP (*.bsp)\0*.bsp\0\0", "Import BSP",
			OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST))
		return;

	char tmp[MAX_PATH];
	GetTempPathA(MAX_PATH, tmp);
	const std::string work = std::string(tmp) + "sge_import\\";
	const std::string copy = work + "import.bsp";
	const std::string log = work + "bsputil.log";
	CreateDirectoryA(work.c_str(), NULL);
	auto cleanup = [&]() {
		for (const std::string &m : Maps(work))
			Remove(m);
		Remove(copy);
		Remove(log);
	};
	cleanup();	// leftovers must not pass for this run's result
	if (!CopyFileA(bsp.c_str(), copy.c_str(), FALSE))
	{
		Fail("Couldn't copy the .bsp to the temp folder:\n" + bsp);
		return;
	}
	SetFileAttributesA(copy.c_str(), FILE_ATTRIBUTE_NORMAL);

	Log::Print(("Import BSP: decompiling " + bsp + "\n").c_str());
	Sys_BeginWait();
	DWORD code = 1;
	std::string why;
	const bool ran = RunTool("\"" + exe + "\" --decompile \"" + copy + "\"", work, log, code, why);
	Sys_EndWait();

	const std::vector<std::string> maps = Maps(work);
	if (!ran || code != 0 || maps.empty())
	{
		if (ran)
			why = "bsputil could not decompile this .bsp." + Tail(log);
		cleanup();
		Fail(why);
		return;
	}

	// remember the .bsp in the map: textures the wads don't have are taken from it
	std::string text = ReadText(maps[0]);
	const size_t brace = text.find('{');
	if (brace != std::string::npos)
		text.insert(brace + 1, "\n\"_sge_texbsp\" \"" + bsp + "\"");
	{
		std::ofstream out(maps[0], std::ios::binary | std::ios::trunc);
		out << text;
	}

	if (!ConfirmModified())
	{
		cleanup();
		return;
	}
	extern bool g_startupLoad;	// map.cpp: loading this file is not an autosave recovery
	g_startupLoad = true;
	const bool loaded = g_map.Load("", maps[0]);
	g_startupLoad = false;
	cleanup();
	if (!loaded)
	{
		Fail("The decompiled map could not be read.");
		return;
	}
	Layers::dirty = true;	// not saved yet: the title shows *, closing asks
	WndMain_UpdateTitle();
	Log::Print("Import BSP: done, save to keep it\n");
}
