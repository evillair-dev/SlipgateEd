//==============================
//	BuildDlg.h
//	compile and run the map, modelled on QBE's build window
//==============================
#ifndef __BUILDDLG_H__
#define __BUILDDLG_H__

#include <commdlg.h>
#include <shlobj.h>
#include <fstream>
#include <thread>
#include <vector>
#include <string>
#include "qe3.h"
#include "map.h"
#include "MapWriter.h"
#include "Layers.h"
#include "points.h"
#include "Window.h"
#include "Theme.h"
#include "FilePick.h"
#include "Mods.h"

extern std::string g_buildCfg;	// config.cpp: the settings kept in the settings file

namespace Build
{
	const int STEPS = 3;
	const UINT MSG_OUTPUT = WM_APP + 1;
	const UINT MSG_DONE = WM_APP + 2;

	enum {
		ID_TOOLS = 100, ID_MAPS, ID_GAME, ID_TOOLS_BROWSE, ID_MAPS_BROWSE, ID_GAME_BROWSE,
		ID_PROFILE, ID_ADD, ID_REMOVE, ID_RENAME, ID_MAPNAME, ID_GAMEARGS,
		ID_BUILDRUN, ID_COMPILE, ID_RUN, ID_RESET, ID_CUSTOMIZE, ID_OUTPUT, ID_CLOSE,
		ID_STEP_ON = 200, ID_STEP_PROG = 210, ID_STEP_ARGS = 220, ID_STEP_STOP = 230
	};

	struct step_t { bool run, stop; std::string program, args; };
	struct profile_t { std::string name, mapName, gameArgs; step_t steps[STEPS]; };
	struct settings_t {
		std::string tools, maps, game;
		std::string quickQbsp, quickLight = "-lit";	// File > Quick Light: options for qbsp and light
		std::vector<profile_t> profiles;
		int current = 0;
		bool closeOnRun = true, customize = false;
	};
	struct job_t {
		std::vector<step_t> steps;	// already expanded
		std::string workDir, game, gameArgs, gameDir;
		bool launch;
		HWND window;
	};

	inline HWND window = nullptr;
	inline settings_t settings;
	inline bool loading = false, busy = false;

	// controls below the customize block, which move when it is hidden
	inline std::vector<HWND> customControls, lowerControls;
	inline std::vector<int> lowerY;

	inline profile_t DefaultProfile(const std::string &name)
	{
		profile_t p;
		p.name = name;
		p.gameArgs = "+map {name}";
		p.steps[0] = { true, true, "qbsp.exe", "\"{map}\"" };
		p.steps[1] = { true, true, "vis.exe", "\"{bsp}\"" };
		p.steps[2] = { true, true, "light.exe", "\"{bsp}\"" };
		return p;
	}

	//	settings live in an ini file next to the exe
	inline std::string IniPath()
	{
		char path[MAX_PATH];
		GetModuleFileNameA(NULL, path, MAX_PATH);
		std::string s(path);
		return s.substr(0, s.find_last_of('\\') + 1) + "sge_build.ini";
	}

	// values are stored behind a '=' so that quotes around paths survive
	inline std::string ReadIni(const std::string &section, const std::string &key, const std::string &def)
	{
		char value[1024];
		GetPrivateProfileStringA(section.c_str(), key.c_str(), ("=" + def).c_str(), value, sizeof(value), IniPath().c_str());
		return value[0] == '=' ? value + 1 : value;
	}

	inline void WriteIni(const std::string &section, const std::string &key, const std::string &value)
	{
		WritePrivateProfileStringA(section.c_str(), key.c_str(), ("=" + value).c_str(), IniPath().c_str());
	}

	// the ini's text lives in the settings file too (one line, with quotes and line breaks escaped), so a
	// rebuild that wipes the folder next to the exe loses nothing
	inline std::string Escape(const std::string &s)
	{
		std::string o;
		for (char c : s)
		{
			if (c == '%') o += "%25";
			else if (c == '"') o += "%22";
			else if (c == '\n') o += "%0A";
			else if (c == '\r') o += "%0D";
			else o += c;
		}
		return o;
	}
	inline std::string Unescape(const std::string &s)
	{
		std::string o;
		for (size_t i = 0; i < s.size(); i++)
			if (s[i] == '%' && i + 2 < s.size() + 0 && isxdigit((unsigned char)s[i + 1]) && isxdigit((unsigned char)s[i + 2]))
			{
				o += (char)strtol(s.substr(i + 1, 2).c_str(), NULL, 16);
				i += 2;
			}
			else
				o += s[i];
		return o;
	}
	inline std::string IniText()
	{
		std::ifstream in(IniPath(), std::ios::binary);
		return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
	}
	inline void StoreInCfg()
	{
		WritePrivateProfileStringA(NULL, NULL, NULL, IniPath().c_str());	// flush
		const std::string text = Escape(IniText());
		if (text != g_buildCfg)
		{
			g_buildCfg = text;
			g_qeconfig.Save();
		}
	}

	inline void Save()
	{
		WritePrivateProfileStringA(NULL, NULL, NULL, IniPath().c_str());
		DeleteFileA(IniPath().c_str());
		WriteIni("general", "tools", settings.tools);
		WriteIni("general", "maps", settings.maps);
		WriteIni("general", "game", settings.game);
		WriteIni("general", "current", std::to_string(settings.current));
		WriteIni("general", "count", std::to_string(settings.profiles.size()));
		WriteIni("general", "close", settings.closeOnRun ? "1" : "0");
		WriteIni("general", "customize", settings.customize ? "1" : "0");
		WriteIni("quick", "qbsp", settings.quickQbsp);
		WriteIni("quick", "light", settings.quickLight);
		for (size_t i = 0; i < settings.profiles.size(); i++)
		{
			const profile_t &p = settings.profiles[i];
			std::string s = "profile" + std::to_string(i);
			WriteIni(s, "name", p.name);
			WriteIni(s, "mapname", p.mapName);
			WriteIni(s, "gameargs", p.gameArgs);
			for (int k = 0; k < STEPS; k++)
			{
				std::string n = std::to_string(k);
				WriteIni(s, "run" + n, p.steps[k].run ? "1" : "0");
				WriteIni(s, "stop" + n, p.steps[k].stop ? "1" : "0");
				WriteIni(s, "program" + n, p.steps[k].program);
				WriteIni(s, "args" + n, p.steps[k].args);
			}
		}
		StoreInCfg();
	}

	inline void Load()
	{
		if (!g_buildCfg.empty())
		{	// the settings file has them: rebuild the ini from it (a fresh build folder has none)
			const std::string text = Unescape(g_buildCfg);
			if (text != IniText())
			{
				std::ofstream out(IniPath(), std::ios::binary | std::ios::trunc);
				out << text;
			}
		}
		else if (!IniText().empty())
			StoreInCfg();	// an older install: the ini moves into the settings file
		std::string maps = g_project.mapPath;
		for (char &c : maps)
			if (c == '/') c = '\\';
		while (!maps.empty() && maps.back() == '\\')
			maps.pop_back();

		settings.tools = ReadIni("general", "tools", "");
		settings.maps = ReadIni("general", "maps", maps);
		settings.game = ReadIni("general", "game", "");
		settings.current = atoi(ReadIni("general", "current", "0").c_str());
		settings.closeOnRun = ReadIni("general", "close", "1") == "1";
		settings.customize = ReadIni("general", "customize", "0") == "1";
		settings.quickQbsp = ReadIni("quick", "qbsp", "");
		settings.quickLight = ReadIni("quick", "light", "-lit");
		settings.profiles.clear();
		int count = atoi(ReadIni("general", "count", "0").c_str());
		const int savedCurrent = settings.current;
		for (int i = 0; i < count; i++)
		{
			std::string s = "profile" + std::to_string(i);
			profile_t p = DefaultProfile(ReadIni(s, "name", "Basic"));
			p.mapName = ReadIni(s, "mapname", "");
			p.gameArgs = ReadIni(s, "gameargs", p.gameArgs);
			for (int k = 0; k < STEPS; k++)
			{
				std::string n = std::to_string(k);
				p.steps[k].run = ReadIni(s, "run" + n, "1") == "1";
				p.steps[k].stop = ReadIni(s, "stop" + n, "1") == "1";
				p.steps[k].program = ReadIni(s, "program" + n, p.steps[k].program);
				p.steps[k].args = ReadIni(s, "args" + n, p.steps[k].args);
			}
			if (p.name == "Enhanced Lighting")
			{	// the old default preset is gone: drop it from saved settings too
				if (savedCurrent == i)
					settings.current = 0;
				else if (savedCurrent > i)
					settings.current--;
				continue;
			}
			settings.profiles.push_back(p);
		}
		if (settings.profiles.empty())
		{
			settings.profiles.push_back(DefaultProfile("Basic"));
			profile_t fast = DefaultProfile("Fast");
			fast.steps[1].args = "-fast \"{bsp}\"";
			settings.profiles.push_back(fast);

			profile_t fin = DefaultProfile("Final");	// full quality: vis level 4, extra4 light with bounce
			fin.steps[1].args = "-level 4 \"{bsp}\"";
			fin.steps[2].args = "-extra4 -bounce 2 -lit \"{bsp}\"";
			settings.profiles.push_back(fin);
		}
		if (settings.current < 0 || settings.current >= (int)settings.profiles.size())
			settings.current = 0;
	}

	//	the window's controls
	inline std::string Text(int id)
	{
		char text[1024] = "";
		GetDlgItemTextA(window, id, text, sizeof(text));
		return text;
	}

	inline bool Checked(int id) { return SendDlgItemMessageA(window, id, BM_GETCHECK, 0, 0) == BST_CHECKED; }

	//	the output box. The compilers redraw their progress in place ("[ 45%]  est: 00:00:12\r"):
	//	those updates become one live bar line, rewritten as they come, like a console does
	inline int liveStart = -1;		// where the live bar line starts in the box, -1 if none
	inline int liveBucket = -1;	// the bar redraws every 10%
	inline std::string pending;		// a line that hasn't ended yet

	inline std::wstring Widen(const std::string &s)
	{
		if (s.empty())
			return L"";
		int n = MultiByteToWideChar(CP_ACP, 0, s.data(), (int)s.size(), NULL, 0);
		std::wstring w(n, L'\0');
		MultiByteToWideChar(CP_ACP, 0, s.data(), (int)s.size(), &w[0], n);
		return w;
	}

	inline void ReplaceTail(int from, const std::wstring &text)
	{
		HWND edit = GetDlgItem(window, ID_OUTPUT);
		int end = GetWindowTextLengthW(edit);
		SendMessageW(edit, EM_SETSEL, from < 0 ? end : from, end);
		SendMessageW(edit, EM_REPLACESEL, FALSE, (LPARAM)text.c_str());
	}

	inline void EndLive()
	{
		if (liveStart < 0)
			return;
		liveStart = -1;
		liveBucket = -1;
		ReplaceTail(-1, L"\r\n");
	}

	// a progress segment: "[ 45%] ...", "[100%] ...", "[done] ...", "[|]", or a bare "45%".
	// pct gets -1 for a spinner only, rest gets the text after the bracket (eta, elapsed time)
	inline bool ParseProgress(const std::string &seg, int &pct, std::string &rest)
	{
		size_t a = seg.find_first_not_of(" \t");
		if (a == std::string::npos)
			return false;
		std::string t = seg.substr(a, seg.find_last_not_of(" \t") + 1 - a);
		pct = -1;
		rest.clear();
		if (t[0] == '[')
		{
			size_t b = t.find(']');
			if (b == std::string::npos || b > 6)
				return false;
			std::string in = t.substr(1, b - 1);
			if (in == "done")
				pct = 100;
			else if (in.size() == 1 && strchr("|/-\\", in[0]))
				pct = -1;
			else
			{
				size_t d = in.find_first_not_of(' ');
				if (d == std::string::npos || in.back() != '%')
					return false;
				std::string num = in.substr(d, in.size() - 1 - d);
				if (num.empty() || num.size() > 3 || num.find_first_not_of("0123456789") != std::string::npos)
					return false;
				pct = atoi(num.c_str());
			}
			size_t r = t.find_first_not_of(' ', b + 1);
			if (r != std::string::npos)
				rest = t.substr(r);
			return true;
		}
		if (t.size() >= 2 && t.size() <= 4 && t.back() == '%' && t.find_first_not_of("0123456789") == t.size() - 1)
		{
			pct = atoi(t.c_str());
			return true;
		}
		return false;
	}

	//	[##########--------]  60%  /  est: 00:00:12  (drawn with block glyphs)
	inline std::wstring Bar(int pct, const std::string &rest, bool final)
	{
		const int cells = 20;
		std::wstring s = L"[";
		if (pct < 0)
			s += std::wstring(cells, L'\u2591');	// count unknown yet: empty bar
		else
		{
			if (pct > 100)
				pct = 100;
			int full = pct * cells / 100;
			s += std::wstring(full, L'\u2588') + std::wstring(cells - full, L'\u2591');
		}
		s += L"] ";
		wchar_t num[8] = L"     ";
		if (pct >= 0)
			swprintf(num, 8, L"%3d%%", pct);
		s += num;
		
		if (!rest.empty())
			s += L" " + Widen(rest);
		return s;
	}

	inline void ShowProgress(int pct, const std::string &rest, bool final)
	{
		int bucket = pct < 0 ? -1 : pct / 10;
		if (!final && liveStart >= 0 && bucket == liveBucket)
			return;	// same 10% step: keep the line as it is
		liveBucket = bucket;
		HWND edit = GetDlgItem(window, ID_OUTPUT);
		if (liveStart < 0)
			liveStart = GetWindowTextLengthW(edit);
		ReplaceTail(liveStart, Bar(pct, rest, final));
		if (final)
			EndLive();
	}

	// one line or progress update, without its end
	inline void Segment(const std::string &seg, bool lineEnd)
	{
		int pct;
		std::string rest;
		if (ParseProgress(seg, pct, rest))
		{
			ShowProgress(pct, rest, lineEnd && pct == 100);
			return;
		}
		if (seg.find_first_not_of(" \t") == std::string::npos)
		{	// an empty redraw, or the blank that clears the bar line
			if (lineEnd && liveStart < 0)
				ReplaceTail(-1, L"\r\n");
			return;
		}
		EndLive();
		ReplaceTail(-1, Widen(seg) + (lineEnd ? L"\r\n" : L""));
	}

	inline void Flush()
	{
		if (!pending.empty())
			Segment(pending, false);
		pending.clear();
		EndLive();
	}

	inline void ClearOutput()
	{
		SetDlgItemTextA(window, ID_OUTPUT, "");
		liveStart = -1;
		liveBucket = -1;
		pending.clear();
	}

	inline void Print(const std::string &text)
	{
		std::string all = pending + text;
		pending.clear();
		size_t i = 0, from = 0;
		while (i < all.size())
		{
			char c = all[i];
			if (c == '\n')
			{
				Segment(all.substr(from, i - from), true);
				from = ++i;
			}
			else if (c == '\r' || c == '\b')
			{
				if (c == '\r' && i + 1 == all.size())
					break;	// "\r\n" may be split between two reads
				if (c == '\r' && all[i + 1] == '\n')
				{
					Segment(all.substr(from, i - from), true);
					i += 2;
					from = i;
					continue;
				}
				Segment(all.substr(from, i - from), false);	// redrawn in place
				while (i < all.size() && (all[i] == '\r' || all[i] == '\b'))
					i++;
				from = i;
			}
			else
				i++;
		}
		pending = all.substr(from);
		HWND edit = GetDlgItem(window, ID_OUTPUT);
		SendMessageW(edit, EM_SCROLLCARET, 0, 0);
	}

	inline void SetBusy(bool b)
	{
		busy = b;
		for (int id : { ID_BUILDRUN, ID_COMPILE, ID_RUN })
		{
			EnableWindow(GetDlgItem(window, id), !b);
			InvalidateRect(GetDlgItem(window, id), NULL, TRUE);
		}
	}

	inline void ShowProfile()
	{
		loading = true;
		HWND combo = GetDlgItem(window, ID_PROFILE);
		SendMessageA(combo, CB_RESETCONTENT, 0, 0);
		for (const profile_t &p : settings.profiles)
			SendMessageA(combo, CB_ADDSTRING, 0, (LPARAM)p.name.c_str());
		SendMessageA(combo, CB_SETCURSEL, settings.current, 0);

		const profile_t &p = settings.profiles[settings.current];
		SetDlgItemTextA(window, ID_RENAME, p.name.c_str());
		SetDlgItemTextA(window, ID_MAPNAME, p.mapName.c_str());
		SetDlgItemTextA(window, ID_GAMEARGS, p.gameArgs.c_str());
		for (int i = 0; i < STEPS; i++)
		{
			CheckDlgButton(window, ID_STEP_ON + i, p.steps[i].run ? BST_CHECKED : BST_UNCHECKED);
			CheckDlgButton(window, ID_STEP_STOP + i, p.steps[i].stop ? BST_CHECKED : BST_UNCHECKED);
			SetDlgItemTextA(window, ID_STEP_PROG + i, p.steps[i].program.c_str());
			SetDlgItemTextA(window, ID_STEP_ARGS + i, p.steps[i].args.c_str());
		}
		loading = false;
	}

	inline void ReadControls()
	{
		settings.tools = Text(ID_TOOLS);
		settings.maps = Text(ID_MAPS);
		settings.game = Text(ID_GAME);
		settings.closeOnRun = Checked(ID_CLOSE);
		profile_t &p = settings.profiles[settings.current];
		p.name = Text(ID_RENAME);
		p.mapName = Text(ID_MAPNAME);
		p.gameArgs = Text(ID_GAMEARGS);
		for (int i = 0; i < STEPS; i++)
		{
			p.steps[i].run = Checked(ID_STEP_ON + i);
			p.steps[i].stop = Checked(ID_STEP_STOP + i);
			p.steps[i].program = Text(ID_STEP_PROG + i);
			p.steps[i].args = Text(ID_STEP_ARGS + i);
		}
		Save();
	}

	inline void Layout()
	{
		const int hidden = 214;		// height of the customize block
		int shift = settings.customize ? 0 : -hidden;
		for (HWND c : customControls)
			ShowWindow(c, settings.customize ? SW_SHOW : SW_HIDE);
		for (size_t i = 0; i < lowerControls.size(); i++)
		{
			RECT r;
			GetWindowRect(lowerControls[i], &r);
			MapWindowPoints(NULL, window, (POINT*)&r, 2);
			SetWindowPos(lowerControls[i], NULL, r.left, lowerY[i] + shift, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
		}
		RECT r = { 0, 0, 640, 580 + shift };	// compact; Customize adds its block
		AdjustWindowRect(&r, GetWindowLong(window, GWL_STYLE), FALSE);
		SetWindowPos(window, NULL, 0, 0, r.right - r.left, r.bottom - r.top, SWP_NOMOVE | SWP_NOZORDER);
		InvalidateRect(window, NULL, TRUE);
	}

	//	running programs, on a worker thread
	inline void Post(HWND wnd, const std::string &text)
	{
		std::string *s = new std::string(text);
		if (!PostMessageA(wnd, MSG_OUTPUT, 0, (LPARAM)s))
			delete s;
	}

	// returns the exit code, or -1 if it couldn't be started
	inline int RunTool(const std::string &command, const std::string &dir, HWND wnd)
	{
		SECURITY_ATTRIBUTES sa = { sizeof(sa), NULL, TRUE };
		HANDLE readPipe, writePipe;
		if (!CreatePipe(&readPipe, &writePipe, &sa, 0))
			return -1;
		SetHandleInformation(readPipe, HANDLE_FLAG_INHERIT, 0);

		STARTUPINFOA si = { sizeof(si) };
		si.dwFlags = STARTF_USESTDHANDLES;
		si.hStdOutput = si.hStdError = writePipe;
		PROCESS_INFORMATION pi = {};
		std::string line = command;
		BOOL ok = CreateProcessA(NULL, &line[0], NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL,
			dir.empty() ? NULL : dir.c_str(), &si, &pi);
		CloseHandle(writePipe);
		if (!ok)
		{
			CloseHandle(readPipe);
			return -1;
		}

		char buf[2048];
		DWORD got;
		while (ReadFile(readPipe, buf, sizeof(buf), &got, NULL) && got)
			Post(wnd, std::string(buf, got));
		CloseHandle(readPipe);

		DWORD code = 1;
		WaitForSingleObject(pi.hProcess, INFINITE);
		GetExitCodeProcess(pi.hProcess, &code);
		CloseHandle(pi.hProcess);
		CloseHandle(pi.hThread);
		return (int)code;
	}

	inline void Worker(job_t job)
	{
		bool ok = true, stopped = false;
		for (const step_t &s : job.steps)
		{
			std::string command = "\"" + s.program + "\" " + s.args;
			Post(job.window, "\n> " + command + "\n");
			int code = RunTool(command, job.workDir, job.window);
			if (code == 0)
				continue;
			Post(job.window, code < 0 ? "Couldn't start " + s.program + "\n" :
				"Step failed with code " + std::to_string(code) + "\n");
			ok = false;
			if (s.stop)
			{
				stopped = true;
				break;
			}
		}

		bool launched = false;
		if (job.launch && !stopped)
		{
			STARTUPINFOA si = { sizeof(si) };
			PROCESS_INFORMATION pi = {};
			std::string line = "\"" + job.game + "\" " + job.gameArgs;
			Post(job.window, "\n> " + line + "\n");
			if (CreateProcessA(NULL, &line[0], NULL, NULL, FALSE, 0, NULL, job.gameDir.c_str(), &si, &pi))
			{
				CloseHandle(pi.hProcess);
				CloseHandle(pi.hThread);
				launched = true;
			}
			else
				Post(job.window, "Couldn't start the game.\n");
		}
		else
			Post(job.window, stopped ? "\nBuild stopped.\n" : "\nDone.\n");
		PostMessageA(job.window, MSG_DONE, launched && ok, 0);
	}

	inline std::string Replace(std::string s, const std::string &what, const std::string &with)
	{
		for (size_t at = s.find(what); at != std::string::npos; at = s.find(what, at + with.size()))
			s.replace(at, what.size(), with);
		return s;
	}

	inline std::string FolderOf(const std::string &path)
	{
		size_t at = path.find_last_of("\\/");
		return at == std::string::npos ? "" : path.substr(0, at);
	}

	inline std::string FullPath(const std::string &path)
	{
		char full[MAX_PATH] = "";
		GetFullPathNameA(path.c_str(), MAX_PATH, full, NULL);
		return full;
	}

	// "Start from Here": the player start used for one build, on the compiled copy only
	inline bool startHere = false;
	inline vec3 startOrg;
	inline int startYaw = 0;

	// writes the map for the compiler. With startHere, every info_player_start goes to
	// startOrg for the write only and gets its keys back right after: no undo, no dirty flag
	inline bool WriteCompileMap(const std::string &path)
	{
		struct saved_t { Entity *e; std::string origin, angle; bool hadAngle; };
		std::vector<saved_t> saved;
		char org[64], ang[16];
		snprintf(org, sizeof(org), "%d %d %d", (int)floor(startOrg[0] + 0.5f), (int)floor(startOrg[1] + 0.5f), (int)floor(startOrg[2] + 0.5f));
		snprintf(ang, sizeof(ang), "%d", startYaw);
		if (startHere)
			for (Entity *e = g_map.entities.Next(); e != &g_map.entities; e = e->Next())
				if (e->GetKeyValue("classname") == "info_player_start")
				{
					saved.push_back({ e, e->GetKeyValue("origin"), e->GetKeyValue("angle"), e->GetEPair("angle") != nullptr });
					e->SetKeyValue("origin", std::string(org));
					e->SetKeyValue("angle", std::string(ang));
				}

		std::ofstream out(path, std::ios::out | std::ios::trunc);
		bool ok = !out.fail();
		if (ok)
		{
			MapWriter writer;
			writer.forCompile = true;
			writer.WriteMap(g_map, out);
			if (startHere && saved.empty())	// the map has none: add one
				out << "{\n\"classname\" \"info_player_start\"\n\"origin\" \"" << org << "\"\n\"angle\" \"" << ang << "\"\n}\n";
		}

		for (saved_t &s : saved)
		{
			s.e->SetKeyValue("origin", s.origin);
			if (s.hadAngle)
				s.e->SetKeyValue("angle", s.angle);
			else
				s.e->DeleteKeyValue("angle");
		}
		return ok;
	}

	// Region > Compile Region Only: the region on its own, boxed in
	inline bool WriteRegionMap(const std::string &path, std::string &info)
	{
		std::ofstream out(path, std::ios::out | std::ios::trunc);
		if (out.fail())
		{
			info = "Couldn't write " + path + "\n";
			return false;
		}
		MapWriter writer;
		writer.forCompile = true;
		if (!writer.WriteRegion(g_map, out, startHere ? &startOrg : nullptr, startYaw, info))
			return false;
		out.flush();
		if (out.fail())
			info = "Couldn't write " + path + "\n";
		return !out.fail();
	}

	inline void Start(bool compile, bool launch)
	{
		if (busy)
			return;
		ReadControls();
		ClearOutput();
		const profile_t &p = settings.profiles[settings.current];

		// a mod profile builds into its own maps folder (the Maps setting stays as it was)
		struct MapsGuard { std::string saved; bool on; ~MapsGuard() { if (on) settings.maps = saved; } } mapsGuard{ settings.maps, Mods::IsMod() };
		if (mapsGuard.on)
			settings.maps = Mods::MapsDir();

		if (settings.maps.empty() || (compile && settings.tools.empty()) || (launch && settings.game.empty()))
		{
			Print("Set Tools, Maps and Game first.\n");
			return;
		}

		std::string name = p.mapName;
		if (name.empty() && g_map.hasFilename)
		{
			name = g_map.name.substr(g_map.name.find_last_of("\\/") + 1);
			name = name.substr(0, name.find_last_of('.'));
		}
		if (name.empty())
			name = "unnamed";
		for (char &c : name)
			if (c == ' ' || c == '"') c = '_';	// the game takes it as one word
		// the region gets files of its own, so the full map's .map and .bsp are never touched
		const bool region = g_map.regionCompile && g_map.regionActive;
		if (region)
			name += "_region";

		std::string map = FullPath(settings.maps + "\\" + name + ".map");
		std::string bsp = map.substr(0, map.size() - 4) + ".bsp";
		std::string gameDir = FolderOf(settings.game);
		auto expand = [&](std::string s) {
			s = Replace(s, "{map}", map);
			s = Replace(s, "{bsp}", bsp);
			s = Replace(s, "{name}", name);
			s = Replace(s, "{dir}", settings.maps);
			return Replace(s, "{gamedir}", gameDir);
		};

		g_buildMapsDir = settings.maps;
		job_t job;
		job.window = window;
		job.launch = launch;
		job.game = settings.game;
		job.gameDir = gameDir;
		job.gameArgs = Mods::GameArgs(expand(p.gameArgs));	// -game <mod> for a mod profile
		job.workDir = settings.maps;

		std::string source = map;	// what the compiler reads
		if (compile)
		{
			if (region)
			{
				std::string info;
				if (!WriteRegionMap(map, info))
				{
					Print(info);
					return;
				}
				Print("Compiling only the region, as " + map + "\n" + info);
			}
			else if (g_map.hasFilename && !_stricmp(FullPath(g_map.name).c_str(), map.c_str()))
			{
				QE_SaveMap();	// building the file being edited
				if (Layers::AnyOmitted() || startHere)
				{
					// keep the whole map in the file, compile a copy (omitted layers left out, moved start)
					source = map.substr(0, map.size() - 4) + "_compile.map";
					if (!WriteCompileMap(source))
					{
						Print("Couldn't write " + source + "\n");
						return;
					}
					Print("Compiling " + source + (Layers::AnyOmitted() ? " (layers marked \"omit from compile\" left out)\n" : "\n"));
				}
			}
			else
			{
				// don't lose whatever was there under this name
				CopyFileA(map.c_str(), (map + ".bak").c_str(), FALSE);
				if (!WriteCompileMap(map))
				{
					Print("Couldn't write " + map + "\n");
					return;
				}
				Print("Copied the map to " + map + (Layers::AnyOmitted() ? " (layers marked \"omit from compile\" left out)\n" : "\n"));
			}
			// relative wad paths are relative to where the map is being edited
			if (g_map.hasFilename && !FolderOf(g_map.name).empty())
				job.workDir = FolderOf(FullPath(g_map.name));

			for (const step_t &s : p.steps)
			{
				if (!s.run || s.program.empty())
					continue;
				step_t step = s;
				if (step.program.find(':') == std::string::npos)
					step.program = settings.tools + "\\" + step.program;
				if (source != map && step.args.find("{map}") != std::string::npos)
				{
					// the compiler reads the copy but must still write the real .bsp
					if (step.args.find("{bsp}") == std::string::npos)
						step.args += " \"{bsp}\"";
					step.args = Replace(step.args, "{map}", source);
				}
				step.args = expand(step.args);
				{	// a mod's textures live in its own wad folder: qbsp is told where
					std::string prog = step.program;
					for (char &c : prog) c = (char)tolower((unsigned char)c);
					if (Mods::IsMod() && prog.find("qbsp") != std::string::npos && step.args.find("-wadpath") == std::string::npos)
					{
						std::string wp = Mods::Clean(g_project.wadPath);
						if (!wp.empty())
							step.args += " -wadpath \"" + wp + "\"";
					}
				}
				job.steps.push_back(step);
			}
		}

		if (startHere)
			Print("Starting at " + std::to_string((int)startOrg[0]) + " " + std::to_string((int)startOrg[1]) + " " +
				std::to_string((int)startOrg[2]) + ", angle " + std::to_string(startYaw) + " (map file unchanged)\n");
		SetBusy(true);
		std::thread(Worker, job).detach();
	}

	//	browse buttons
	inline void BrowseFolder(int edit)
	{
		std::string path;
		if (FilePick::Show(window, FilePick::FOLDER, path, Text(edit).c_str(), NULL, "Select Folder"))
			SetDlgItemTextA(window, edit, path.c_str());
	}

	inline void BrowseGame()
	{
		std::string path;
		if (FilePick::Show(window, FilePick::OPEN, path, NULL, "Programs (*.exe)\0*.exe\0", "Select Game"))
			SetDlgItemTextA(window, ID_GAME, path.c_str());
	}

	inline void Command(int id, int code)
	{
		if (loading)
			return;
		switch (id)
		{
		case IDCANCEL:
			ShowWindow(window, SW_HIDE);
			return;
		case ID_TOOLS_BROWSE: BrowseFolder(ID_TOOLS); return;
		case ID_MAPS_BROWSE: BrowseFolder(ID_MAPS); return;
		case ID_GAME_BROWSE: BrowseGame(); return;
		case ID_BUILDRUN: Start(true, true); return;
		case ID_COMPILE: Start(true, false); return;
		case ID_RUN: Start(false, true); return;
		case ID_PROFILE:
			if (code == CBN_SELCHANGE)
			{
				settings.current = (int)SendDlgItemMessageA(window, ID_PROFILE, CB_GETCURSEL, 0, 0);
				Save();
				ShowProfile();
			}
			return;
		case ID_ADD:
		{
			profile_t copy = settings.profiles[settings.current];
			copy.name += " copy";
			settings.profiles.push_back(copy);
			settings.current = (int)settings.profiles.size() - 1;
			break;
		}
		case ID_REMOVE:
			if (settings.profiles.size() < 2)
				return;
			settings.profiles.erase(settings.profiles.begin() + settings.current);
			settings.current = 0;
			break;
		case ID_RESET:
			settings.profiles[settings.current] = DefaultProfile(settings.profiles[settings.current].name);
			break;
		case ID_CUSTOMIZE:
			settings.customize = !settings.customize;
			Save();
			Layout();
			return;
		default:
			if (code == EN_CHANGE && id != ID_OUTPUT)
			{
				ReadControls();
				if (id == ID_RENAME)
				{	// keep the dropdown in step without disturbing the typing
					loading = true;
					SendDlgItemMessageA(window, ID_PROFILE, CB_DELETESTRING, settings.current, 0);
					SendDlgItemMessageA(window, ID_PROFILE, CB_INSERTSTRING, settings.current,
						(LPARAM)settings.profiles[settings.current].name.c_str());
					SendDlgItemMessageA(window, ID_PROFILE, CB_SETCURSEL, settings.current, 0);
					loading = false;
				}
			}
			else if (code == BN_CLICKED && (id == ID_CLOSE || id >= ID_STEP_ON))
				ReadControls();
			return;
		}
		Save();
		ShowProfile();
	}

	inline LRESULT CALLBACK Proc(HWND wnd, UINT msg, WPARAM wParam, LPARAM lParam)
	{
		switch (msg)
		{
		case WM_COMMAND:
			Command(LOWORD(wParam), HIWORD(wParam));
			return 0;
		case MSG_OUTPUT:
		{
			std::string *s = (std::string*)lParam;
			Print(*s);
			delete s;
			return 0;
		}
		case MSG_DONE:
			Flush();
			SetBusy(false);
			if (wParam && settings.closeOnRun)
				ShowWindow(wnd, SW_HIDE);
			return 0;
		case WM_CLOSE:
			ShowWindow(wnd, SW_HIDE);
			return 0;
		}
		INT_PTR result = 0;
		if (Theme::DialogMessage(wnd, msg, wParam, lParam, result))
			return (LRESULT)result;
		return DefWindowProcA(wnd, msg, wParam, lParam);
	}

	inline HWND Add(const char *cls, const char *text, DWORD style, int x, int y, int w, int h, int id = -1)
	{
		HWND c = CreateWindowExA(0, cls, text, WS_CHILD | WS_VISIBLE | style, x, y, w, h,
			window, (HMENU)(INT_PTR)id, g_qeglobals.d_hInstance, NULL);
		SendMessageA(c, WM_SETFONT, (WPARAM)Theme::UIFont(), FALSE);
		return c;
	}

	inline void Create()
	{
		WNDCLASSA wc = {};
		wc.lpfnWndProc = Proc;
		wc.hInstance = g_qeglobals.d_hInstance;
		wc.hCursor = LoadCursor(NULL, IDC_ARROW);
		wc.lpszClassName = "SlipgateEdBuild";
		RegisterClassA(&wc);

		window = CreateWindowExA(WS_EX_CONTROLPARENT, wc.lpszClassName, "Build",
			WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN, 200, 100, 640, 580,
			g_hwndMain, NULL, wc.hInstance, NULL);
		Window::DarkTitleBar(window);

		const DWORD edit = WS_TABSTOP | ES_AUTOHSCROLL;
		const DWORD button = WS_TABSTOP | BS_PUSHBUTTON;
		const DWORD check = WS_TABSTOP | BS_AUTOCHECKBOX;
		customControls.clear();
		lowerControls.clear();
		lowerY.clear();
		loading = true;

		const char *labels[3] = { "Tools", "Maps", "Game" };
		for (int i = 0; i < 3; i++)
		{
			int y = 12 + i * 32;
			Add("STATIC", labels[i], 0, 12, y + 4, 80, 20);
			Add("EDIT", "", edit, 96, y, 492, 24, ID_TOOLS + i);
			Add("BUTTON", "...", button, 596, y, 32, 24, ID_TOOLS_BROWSE + i);
		}
		Add("STATIC", "Profile", 0, 12, 112, 80, 20);
		Add("COMBOBOX", "", WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST, 96, 108, 454, 300, ID_PROFILE);
		Add("BUTTON", "+", button, 558, 108, 32, 25, ID_ADD);
		Add("BUTTON", "-", button, 596, 108, 32, 25, ID_REMOVE);

		auto custom = [](HWND c) { customControls.push_back(c); };
		custom(Add("STATIC", "Rename", 0, 12, 150, 80, 20));
		custom(Add("EDIT", "", edit, 96, 146, 532, 24, ID_RENAME));
		custom(Add("STATIC", "Map name", 0, 12, 180, 80, 20));
		custom(Add("EDIT", "", edit, 96, 176, 532, 24, ID_MAPNAME));
		custom(Add("STATIC", "Run", 0, 12, 208, 40, 18));
		custom(Add("STATIC", "Program", 0, 56, 208, 80, 18));
		custom(Add("STATIC", "Arguments (blank map name = the file's name)", 0, 188, 208, 360, 18));
		custom(Add("STATIC", "Stop", 0, 592, 208, 36, 18));
		for (int i = 0; i < STEPS; i++)
		{
			int y = 228 + i * 30;
			custom(Add("BUTTON", "", check, 18, y + 3, 18, 18, ID_STEP_ON + i));
			custom(Add("EDIT", "", edit, 56, y, 124, 24, ID_STEP_PROG + i));
			custom(Add("EDIT", "", edit, 188, y, 392, 24, ID_STEP_ARGS + i));
			custom(Add("BUTTON", "", check, 598, y + 3, 18, 18, ID_STEP_STOP + i));
		}
		custom(Add("STATIC", "Game args", 0, 12, 322, 80, 20));
		custom(Add("EDIT", "", edit, 96, 318, 532, 24, ID_GAMEARGS));
		custom(Add("STATIC", "{map} .map file, {bsp}, {name} map name, {dir} maps folder, {gamedir}", 0, 12, 348, 616, 18));

		auto lower = [](HWND c, int y) { lowerControls.push_back(c); lowerY.push_back(y); };
		lower(Add("BUTTON", "Build && run", button, 12, 370, 140, 30, ID_BUILDRUN), 370);
		lower(Add("BUTTON", "Compile only", button, 260, 370, 112, 30, ID_COMPILE), 370);
		lower(Add("BUTTON", "Run only", button, 380, 370, 80, 30, ID_RUN), 370);
		lower(Add("BUTTON", "Reset", button, 468, 370, 62, 30, ID_RESET), 370);
		lower(Add("BUTTON", "Customize", button, 538, 370, 90, 30, ID_CUSTOMIZE), 370);
		// a Unicode box, for the progress bar glyphs; read-only after theming (below)
		HWND out = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL,
			12, 410, 616, 130, window, (HMENU)(INT_PTR)ID_OUTPUT, g_qeglobals.d_hInstance, NULL);
		lower(out, 410);
		lower(Add("BUTTON", "", check, 12, 551, 18, 18, ID_CLOSE), 551);
		lower(Add("STATIC", "Close when the game starts", 0, 36, 550, 300, 20), 550);

		Theme::DarkDialog(window);
		// the log turns read-only only now: a read-only box would get the ImGui text view, which
		// stays where the box was made (Layout moves it) and doesn't follow the live output
		SendMessageA(out, EM_SETREADONLY, TRUE, 0);
		SetWindowTheme(GetDlgItem(window, ID_PROFILE), L"DarkMode_CFD", NULL);
		static HFONT mono = CreateFontA(-13, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
			OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, FIXED_PITCH, "Consolas");
		SendMessageA(out, WM_SETFONT, (WPARAM)mono, FALSE);
		SendMessageA(out, EM_SETLIMITTEXT, 4 * 1024 * 1024, 0);

		Load();
		SetDlgItemTextA(window, ID_TOOLS, settings.tools.c_str());
		SetDlgItemTextA(window, ID_MAPS, settings.maps.c_str());
		SetDlgItemTextA(window, ID_GAME, settings.game.c_str());
		CheckDlgButton(window, ID_CLOSE, settings.closeOnRun ? BST_CHECKED : BST_UNCHECKED);
		ShowProfile();	// also ends loading
		Layout();
		Print("Set Tools, Maps and Game once. After that, F9 builds and runs.\n");
	}

	// show the window. With run (F9), also build if everything is set up
	inline void Open(bool run = true)
	{
		if (!window)
			Create();
		ShowWindow(window, SW_SHOW);
		SetForegroundWindow(window);
		// paint everything now: starting a build saves the map first, and until
		// that returns, anything not yet painted shows as white boxes
		RedrawWindow(window, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN | RDW_UPDATENOW);
		if (run && !settings.tools.empty() && !settings.maps.empty() && !settings.game.empty())
			Start(true, true);
	}

	// 3D view menu: compile and run with the player start at org, facing yaw, for this build only
	inline void StartFromHere(vec3 org, float yaw)
	{
		Open(false);
		if (busy)
			return;
		if (settings.tools.empty() || settings.maps.empty() || settings.game.empty())
		{
			Print("Set Tools, Maps and Game first.\n");
			return;
		}
		yaw = fmodf(yaw, 360.0f);
		if (yaw < 0) yaw += 360.0f;
		startHere = true;
		startOrg = org;
		startYaw = (int)floor(yaw + 0.5f) % 360;
		Start(true, true);
		startHere = false;
	}

	// from the message loop: keys typed here must not trigger editor shortcuts
	inline bool Message(MSG *msg)
	{
		if (!window || (msg->hwnd != window && !IsChild(window, msg->hwnd)))
			return false;
		if (msg->message == WM_KEYDOWN && msg->wParam == VK_F9 && GetKeyState(VK_SHIFT) >= 0)
		{
			Start(true, true);
			return true;
		}
		if (IsDialogMessageA(window, msg))
			return true;
		TranslateMessage(msg);
		DispatchMessageA(msg);
		return true;
	}
}

#endif
