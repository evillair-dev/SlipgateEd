//==============================
//	Mods.h
//	mod profiles: a mod (Copper, Arcane Dimensions...) is a project preset whose base
//	folder isn't id1. this adds the quick switch, "add from folder", the map's own
//	"_sge_mod" key, and the -game argument for the build/run
//==============================
#ifndef __MODS_H__
#define __MODS_H__

#include <filesystem>
#include <fstream>
#include <algorithm>
#include <string>
#include <vector>
#include "qe3.h"
#include "Config.h"
#include "FilePick.h"
#include "WndFiles.h"
#include "WndConfig.h"
#include "WndMain.h"
#include "Theme.h"
#include "Window.h"
#include "textures.h"
#include "map.h"
#include "Command.h"

extern HWND g_hwndStatus;
extern HWND g_hwndModCombo;

namespace Mods
{
	inline bool noPeek = false;	// set while a map is reloaded after a switch the person made

	inline std::string Clean(std::string s)
	{
		for (char &c : s)
			if (c == '/') c = '\\';
		while (!s.empty() && s.back() == '\\')
			s.pop_back();
		return s;
	}

	inline std::string Lower(std::string s)
	{
		for (char &c : s)
			c = (char)tolower((unsigned char)c);
		return s;
	}

	inline std::string LastFolder(const std::string &path)
	{
		std::string b = Clean(path);
		size_t p = b.find_last_of('\\');
		return p == std::string::npos ? b : b.substr(p + 1);
	}

	// the mod's folder name ("copper"), or "" for plain Quake (id1)
	inline std::string Dir()
	{
		std::string d = LastFolder(g_project.basePath);
		return Lower(d) == "id1" ? "" : d;
	}
	inline bool IsMod() { return !Dir().empty(); }
	inline std::string MapsDir() { return Clean(g_project.mapPath); }

	// the arguments the game starts with: -game <mod> in front, unless they already pick one
	inline std::string GameArgs(const std::string &args)
	{
		if (!IsMod() || args.find("-game") != std::string::npos)
			return args;
		return "-game " + Dir() + " " + args;
	}

	// the dropdown at the right of the status bar shows the current project (its list is ShowMenu)
	inline void UpdateStatus()
	{
		if (!g_hwndModCombo || !IsWindow(g_hwndModCombo))
			return;
		SendMessageA(g_hwndModCombo, CB_RESETCONTENT, 0, 0);
		SendMessageA(g_hwndModCombo, CB_ADDSTRING, 0, (LPARAM)g_project.name.c_str());
		SendMessageA(g_hwndModCombo, CB_SETCURSEL, 0, 0);
		InvalidateRect(g_hwndModCombo, NULL, FALSE);
	}

	// the project that was on before a map brought its own mod: maps without a mod go back to it.
	// empty once the person picks a project. kept between sessions, like the project order is
	inline std::string ReturnTo()
	{
		char b[256] = "";
		long size = sizeof(b) - 1;
		return Sys_RegistryLoadInfo("ModReturnTo", b, &size) ? b : "";
	}
	inline void SetReturnTo(const std::string &name)
	{
		if (name != ReturnTo())
			Sys_RegistrySaveInfo("ModReturnTo", (void*)name.c_str(), (long)name.size() + 1);
	}

	inline int Find(const std::string &name)
	{
		auto &pp = g_qeconfig.projectPresets;
		for (size_t i = 0; i < pp.size(); i++)
			if (pp[i].name == name)
				return (int)i;
		return -1;
	}

	// loads the map under the project the person just picked, whatever mod the file was saved for
	inline void LoadKeep(const std::string &mapFile)
	{
		noPeek = true;
		g_map.Load(mapFile);
		noPeek = false;
		if (!g_map.world)
			return;
		const std::string tag = g_map.world->GetKeyValue("_sge_mod");
		if (tag != (IsMod() ? g_project.name : ""))
			Log::Print(_S("Save the map to keep it on %s\n") << g_project.name);
	}

	// the current preset (already first in the list) takes effect: definitions, palette, a fresh map,
	// then the open map again under them
	inline void Reload(const std::string &mapFile)
	{
		auto &pp = g_qeconfig.projectPresets;
		g_qeconfig.ExpandProjectPaths(pp[0], g_project);
		g_qeconfig.Save();
		Log::Print(_S("Mod: %s\n") << g_project.name);
		{	// the entity definitions must be on disk (or in the exe's fgds folder)
			std::string all = g_project.entityFiles, missing;
			for (size_t b = 0; b <= all.size();)
			{
				size_t e = all.find(';', b);
				if (e == std::string::npos) e = all.size();
				std::string one = all.substr(b, e - b);
				b = e + 1;
				if (one.empty() || one.find('*') != std::string::npos) continue;
				std::string nm = one.substr(one.find_last_of("/\\") + 1);
				std::error_code ec;
				if (!std::filesystem::exists(one, ec) && !std::filesystem::exists(std::filesystem::path(g_qePath) / "fgds" / nm, ec))
					missing += (missing.empty() ? "" : ", ") + nm;
			}
			if (!missing.empty())
				Theme::Message(g_hwndMain, _S("Entity definitions not found: %s\nCopy it into the fgds folder next to SlipgateEd.exe (%s\\fgds), or set the path in the Mod settings.") << missing << g_qePath,
					"SlipgateEd: Mod", MB_OK | MB_ICONWARNING);
		}
		QE_InitProject();	// entity definitions, palette, and a fresh map
		UpdateStatus();
		if (!mapFile.empty())
		{
			LoadKeep(mapFile);
		}
		WndMain_UpdateWindows(W_SCENE | W_TEXTURE | W_ENTITY);
	}

	// make the preset the current project; with ask, the open map is kept (saved or dropped first)
	// and reloaded under the new definitions
	inline bool Switch(const std::string &name, bool ask)
	{
		const int i = Find(name);
		if (i < 0)
			return false;
		if (i == 0)
			return true;
		auto &pp = g_qeconfig.projectPresets;
		if (ask && !ConfirmModified())
			return false;
		std::string mapFile = (ask && g_map.hasFilename) ? g_map.name : "";
		std::rotate(pp.begin(), pp.begin() + i, pp.begin() + i + 1);
		if (ask)
			SetReturnTo("");	// picked by hand: it stays
		Reload(mapFile);
		return true;
	}

	// a map made for a mod brings its profile: the "_sge_mod" key in the first lines of the file
	inline void PeekForMap(const std::string &file)
	{
		if (noPeek || file.empty())
			return;
		std::ifstream in(file, std::ios::binary);
		if (!in)
			return;
		std::string head(8192, '\0');
		in.read(&head[0], (std::streamsize)head.size());
		head.resize((size_t)in.gcount());
		size_t k = head.find("\"_sge_mod\"");
		if (k == std::string::npos)
		{	// a map without a mod: back from the mod the last map brought
			const std::string back = ReturnTo();
			if (back.empty())
				return;
			SetReturnTo("");
			if (back != g_project.name && Find(back) >= 0)
			{
				Log::Print(_S("This map has no mod: back to '%s'\n") << back);
				Switch(back, false);
			}
			return;
		}
		size_t a = head.find('"', k + 10);
		size_t b = a == std::string::npos ? a : head.find('"', a + 1);
		if (b == std::string::npos)
			return;
		const std::string name = head.substr(a + 1, b - a - 1);
		if (name == g_project.name)
			return;
		if (Find(name) < 0)
		{
			Log::Warning(_S("This map was made for the mod '%s', which has no profile here (use Mod > Add mod from folder).\n") << name);
			return;
		}
		Log::Print(_S("This map belongs to the mod '%s': switching\n") << name);
		if (ReturnTo().empty())
			SetReturnTo(g_project.name);
		Switch(name, false);
		UpdateStatus();
	}

	// written with the map, so it reopens under the same mod
	inline void TagWorld(Entity *world)
	{
		if (!world)
			return;
		if (IsMod())
			world->SetKeyValue("_sge_mod", g_project.name);
		else
			world->DeleteKeyValue("_sge_mod");
	}

	// "E:\QuakeDev\copper" -> "$QUAKE\copper" when it sits inside the Quake folder
	inline std::string Relative(const std::string &path)
	{
		const std::string q = Clean(g_cfgEditor.QuakePath);
		if (!q.empty() && path.size() > q.size() && !_strnicmp(path.c_str(), q.c_str(), q.size()) && path[q.size()] == '\\')
			return "$QUAKE" + path.substr(q.size());
		return path;
	}

	inline bool HasFiles(const std::filesystem::path &dir, const char *ext, std::vector<std::string> *names = nullptr)
	{
		std::error_code ec;
		bool any = false;
		for (std::filesystem::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec))
			if (it->is_regular_file(ec) && Lower(it->path().extension().string()) == ext)
			{
				any = true;
				if (names)
					names->push_back(it->path().filename().string());
			}
		return any;
	}

	// the fields of a profile guessed from a mod folder: maps, wads and entity definitions are looked for inside it
	inline void FillFromFolder(qecfgProject_t &p, const std::string &folderPath)
	{
		namespace fs = std::filesystem;
		std::error_code ec;
		const std::string path = Clean(folderPath);
		const fs::path dir(path);
		const std::string folder = LastFolder(path);
		const std::string base = Relative(path);
		p.basePath = base + "\\";
		p.mapPath = base + "\\maps\\";
		p.autosaveFile = base + "\\maps\\autosave.map";

		std::vector<std::string> wads;
		if (HasFiles(dir, ".wad", &wads))
			p.wadPath = base + "\\";
		else if (HasFiles(dir / "textures", ".wad", &wads))
			p.wadPath = base + "\\textures\\";
		else if (HasFiles(dir / "gfx", ".wad", &wads))
			p.wadPath = base + "\\gfx\\";
		else if (fs::is_directory(dir / "textures", ec))
			p.wadPath = base + "\\textures\\";	// loose textures only: the wads come from the maps
		if (!wads.empty())
		{
			p.defaultWads.clear();
			for (auto &w : wads)
				p.defaultWads += (p.defaultWads.empty() ? "" : ";") + w;
		}

		std::vector<std::string> fgds;
		if (HasFiles(dir, ".fgd", &fgds))
			p.entityFiles = base + "\\" + fgds[0];
		else if (HasFiles(dir / "source", ".fgd", &fgds))
			p.entityFiles = base + "\\source\\" + fgds[0];
		else if (fs::exists(fs::path(g_qePath) / "fgds" / (Lower(folder) + ".fgd"), ec))
			p.entityFiles = "$SGE/fgds/" + Lower(folder) + ".fgd";
		// a .def beside it fills in what the .fgd lacks (Arcane Dimensions keeps its .def more up to date)
		for (const char *sub : { "", "source", "mapping" })
		{
			std::vector<std::string> defs;
			if (HasFiles(*sub ? dir / sub : dir, ".def", &defs))
			{
				p.entityFiles += ";" + base + (*sub ? "\\" + std::string(sub) : std::string()) + "\\" + defs[0];
				break;
			}
		}
	}

	// pick a mod folder and add it, filled in from the folder; returns its name ("" if cancelled).
	// an existing mod with that name is just picked
	inline std::string AddModFromFolder(HWND parent)
	{
		std::string path;
		if (!FilePick::Show(parent, FilePick::FOLDER, path, g_cfgEditor.QuakePath.c_str(), NULL, "Select the mod folder (e.g. copper)"))
			return "";
		path = Clean(path);
		std::string name = LastFolder(path);
		if (name.empty())
			return "";
		name[0] = (char)toupper((unsigned char)name[0]);
		if (Find(name) >= 0)
			return name;
		qecfgProject_t p;
		for (auto &q : g_qeconfig.projectPresets)
			if (Lower(LastFolder(q.basePath)) == "id1") { p = q; break; }
		p.name = name;
		FillFromFolder(p, path);
		g_qeconfig.projectPresets.push_back(p);
		Log::Print(_S("Mod '%s' added: maps %s, textures %s, wads %s, entities %s\n") << p.name << p.mapPath << p.wadPath << p.defaultWads << p.entityFiles);
		return name;
	}

	// the Mod settings window: the list of mods with their folders, textures and definitions
	namespace Dlg
	{
		enum { ID_MOD = 100, ID_ADD, ID_REMOVE, ID_NAME = 110, ID_FOLDER, ID_MAPS, ID_TEX, ID_WADS, ID_FGD,
			ID_BR_FOLDER = 120, ID_BR_MAPS, ID_BR_TEX, ID_BR_FGD, ID_OK = 130, ID_CANCEL, ID_DETAILS = 140, ID_SUMMARY, ID_CUSTOM };
		inline HWND wnd = nullptr;
		inline std::vector<qecfgProject_t> work;
		inline int cur = 0;
		inline bool loading = false, done = false, accepted = false, details = false, simple = false;
		inline std::vector<HWND> detailCtrls;
		inline HWND okBtn = nullptr, cancelBtn = nullptr;

		inline void Layout()
		{
			for (HWND c : detailCtrls)
				ShowWindow(c, details ? SW_SHOW : SW_HIDE);
			const int h = (details ? 400 : 250) - (simple ? 40 : 0);
			RECT r = { 0, 0, 600, h };
			AdjustWindowRect(&r, GetWindowLong(wnd, GWL_STYLE), FALSE);
			SetWindowPos(wnd, NULL, 0, 0, r.right - r.left, r.bottom - r.top, SWP_NOMOVE | SWP_NOZORDER);
			SetWindowPos(okBtn, NULL, 424, h - 40, 70, 26, SWP_NOZORDER);
			SetWindowPos(cancelBtn, NULL, 502, h - 40, 72, 26, SWP_NOZORDER);
		}

		inline std::string Text(int id)
		{
			char b[1024];
			GetDlgItemTextA(wnd, id, b, sizeof(b));
			return b;
		}
		inline void ToFields()
		{
			loading = true;
			const qecfgProject_t &p = work[cur];
			SetDlgItemTextA(wnd, ID_NAME, p.name.c_str());
			SetDlgItemTextA(wnd, ID_FOLDER, p.basePath.c_str());
			SetDlgItemTextA(wnd, ID_MAPS, p.mapPath.c_str());
			SetDlgItemTextA(wnd, ID_TEX, p.wadPath.c_str());
			SetDlgItemTextA(wnd, ID_WADS, p.defaultWads.c_str());
			SetDlgItemTextA(wnd, ID_FGD, p.entityFiles.c_str());
			EnableWindow(GetDlgItem(wnd, ID_REMOVE), work.size() > 1);
			SetDlgItemTextA(wnd, ID_SUMMARY, ("Maps      " + p.mapPath + "\nTextures  " + p.wadPath + "\nWads       " + p.defaultWads
				+ "\nEntities   " + p.entityFiles).c_str());
			loading = false;
		}
		inline void FillCombo()
		{
			loading = true;
			SendDlgItemMessageA(wnd, ID_MOD, CB_RESETCONTENT, 0, 0);
			for (auto &p : work)
				SendDlgItemMessageA(wnd, ID_MOD, CB_ADDSTRING, 0, (LPARAM)p.name.c_str());
			SendDlgItemMessageA(wnd, ID_MOD, CB_SETCURSEL, cur, 0);
			loading = false;
		}
		inline void FromFields()
		{
			qecfgProject_t &p = work[cur];
			p.name = Text(ID_NAME);
			p.basePath = Text(ID_FOLDER);
			p.mapPath = Text(ID_MAPS);
			p.wadPath = Text(ID_TEX);
			p.defaultWads = Text(ID_WADS);
			p.entityFiles = Text(ID_FGD);
			p.autosaveFile = p.mapPath + (p.mapPath.empty() || p.mapPath.back() == '\\' || p.mapPath.back() == '/' ? "" : "\\") + "autosave.map";
		}
		inline void BrowseFolder(int edit)
		{
			std::string path;
			if (FilePick::Show(wnd, FilePick::FOLDER, path, g_cfgEditor.QuakePath.c_str(), NULL, "Select Folder"))
			{
				path = Clean(path);
				SetDlgItemTextA(wnd, edit, (Relative(path) + "\\").c_str());
				if (edit == ID_FOLDER)
				{	// the rest follows from the mod folder
					FromFields();
					FillFromFolder(work[cur], path);
					if (work[cur].name.empty() || work[cur].name == "New mod")
					{
						std::string n = LastFolder(path);
						if (!n.empty())
							n[0] = (char)toupper((unsigned char)n[0]);
						work[cur].name = n;
					}
					ToFields();
					FillCombo();
				}
			}
		}
		inline void Command(int id, int code)
		{
			if (loading)
				return;
			if ((id >= ID_NAME && id <= ID_FGD) && code == EN_CHANGE)
			{
				FromFields();
				{
					const qecfgProject_t &p = work[cur];
					loading = true;
					SetDlgItemTextA(wnd, ID_SUMMARY, ("Maps      " + p.mapPath + "\nTextures  " + p.wadPath + "\nWads       " + p.defaultWads
						+ "\nEntities   " + p.entityFiles).c_str());
					loading = false;
				}
				if (id == ID_NAME)
				{
					loading = true;
					SendDlgItemMessageA(wnd, ID_MOD, CB_DELETESTRING, cur, 0);
					SendDlgItemMessageA(wnd, ID_MOD, CB_INSERTSTRING, cur, (LPARAM)work[cur].name.c_str());
					SendDlgItemMessageA(wnd, ID_MOD, CB_SETCURSEL, cur, 0);
					loading = false;
				}
				return;
			}
			switch (id)
			{
			case ID_MOD:
				if (code == CBN_SELCHANGE)
				{
					cur = (int)SendDlgItemMessageA(wnd, ID_MOD, CB_GETCURSEL, 0, 0);
					ToFields();
				}
				break;
			case ID_ADD:
			{
				qecfgProject_t p;
				for (auto &q : work)
					if (Lower(LastFolder(q.basePath)) == "id1") { p = q; break; }
				p.name = "New mod";
				work.push_back(p);
				cur = (int)work.size() - 1;
				FillCombo();
				ToFields();
				if (!simple)	// from the Preferences page: the mod folder's "..." picks it
					BrowseFolder(ID_FOLDER);
				break;
			}
			case ID_CUSTOM:
			{	// plain Quake with settings of your own: the details open, ready to rename and fill in
				qecfgProject_t p;
				for (auto &q : work)
					if (Lower(LastFolder(q.basePath)) == "id1") { p = q; break; }
				std::string name = "Custom";
				for (int k = 2;; k++)
				{
					bool used = false;
					for (auto &q : work)
						used = used || q.name == name;
					if (!used)
						break;
					name = "Custom " + std::to_string(k);
				}
				p.name = name;
				work.push_back(p);
				cur = (int)work.size() - 1;
				FillCombo();
				ToFields();
				details = true;
				CheckDlgButton(wnd, ID_DETAILS, BST_CHECKED);
				Layout();
				SetFocus(GetDlgItem(wnd, ID_NAME));
				SendDlgItemMessageA(wnd, ID_NAME, EM_SETSEL, 0, -1);
				break;
			}
			case ID_REMOVE:
				if (work.size() > 1)
				{
					work.erase(work.begin() + cur);
					cur = std::max(0, cur - 1);
					FillCombo();
					ToFields();
				}
				break;
			case ID_DETAILS:
				details = IsDlgButtonChecked(wnd, ID_DETAILS) == BST_CHECKED;
				Layout();
				break;
			case ID_BR_FOLDER: BrowseFolder(ID_FOLDER); break;
			case ID_BR_MAPS: BrowseFolder(ID_MAPS); break;
			case ID_BR_TEX: BrowseFolder(ID_TEX); break;
			case ID_BR_FGD:
			{
				std::string path;
				if (FilePick::Show(wnd, FilePick::OPEN, path, NULL, "Entity definitions (*.fgd;*.def)\0*.fgd;*.def\0", "Select Entity Definitions"))
					SetDlgItemTextA(wnd, ID_FGD, Relative(path).c_str());
				break;
			}
			case ID_OK:
				accepted = true;
				done = true;
				break;
			case ID_CANCEL:
				done = true;
				break;
			}
		}
		inline LRESULT CALLBACK Proc(HWND w, UINT msg, WPARAM wParam, LPARAM lParam)
		{
			switch (msg)
			{
			case WM_COMMAND:
				Command(LOWORD(wParam), HIWORD(wParam));
				return 0;
			case WM_CLOSE:
				done = true;
				return 0;
			}
			INT_PTR result = 0;
			if (Theme::DialogMessage(w, msg, wParam, lParam, result))
				return (LRESULT)result;
			return DefWindowProcA(w, msg, wParam, lParam);
		}
		inline HWND Add(const char *cls, const char *text, DWORD style, int x, int y, int w, int h, int id = -1)
		{
			HWND c = CreateWindowExA(0, cls, text, WS_CHILD | WS_VISIBLE | style, x, y, w, h,
				wnd, (HMENU)(INT_PTR)id, g_qeglobals.d_hInstance, NULL);
			SendMessageA(c, WM_SETFONT, (WPARAM)Theme::UIFont(), FALSE);
			return c;
		}
	}

	inline void Apply(const std::string &selName)
	{
		auto &pp = g_qeconfig.projectPresets;
		const qecfgProject_t old = pp.empty() ? qecfgProject_t() : pp[0];
		std::vector<qecfgProject_t> list = Dlg::work;
		int sel = 0;
		for (size_t i = 0; i < list.size(); i++)
			if (list[i].name == selName)
				sel = (int)i;
		std::rotate(list.begin(), list.begin() + sel, list.begin() + sel + 1);
		const qecfgProject_t &n = list[0];
		const bool reload = n.name != old.name || n.basePath != old.basePath || n.entityFiles != old.entityFiles || n.paletteFile != old.paletteFile;
		const bool wads = n.wadPath != old.wadPath;
		std::string mapFile = g_map.hasFilename ? g_map.name : "";
		if (reload && !ConfirmModified())
			return;
		pp = list;
		if (n.name != old.name)
			SetReturnTo("");
		if (reload)
			Reload(mapFile);
		else
		{
			g_qeconfig.ExpandProjectPaths(pp[0], g_project);
			g_qeconfig.Save();
			if (wads)
			{
				Textures::WadDirectoryChanged();
				WndMain_UpdateWindows(W_SCENE | W_TEXTURE);
			}
		}
	}

	// the Mod settings window; with add, a new mod starts with the folder picker
	inline void OpenDialog(HWND parent, bool add, bool deferred = false, std::string *picked = nullptr, bool custom = false)
	{
		using namespace Dlg;
		simple = deferred;	// from the Preferences page: one new entry, no list or list buttons
		WNDCLASSA wc = {};
		wc.lpfnWndProc = Proc;
		wc.hInstance = g_qeglobals.d_hInstance;
		wc.hCursor = LoadCursor(NULL, IDC_ARROW);
		wc.lpszClassName = "SlipgateEdMods";
		RegisterClassA(&wc);

		work = g_qeconfig.projectPresets;
		if (work.empty())
			work.emplace_back();
		cur = 0;
		done = accepted = false;
		wnd = CreateWindowExA(WS_EX_CONTROLPARENT, wc.lpszClassName, "Mod settings",
			WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN, 260, 160, 600, 300,
			parent, NULL, wc.hInstance, NULL);
		Window::DarkTitleBar(wnd);

		const DWORD edit = WS_TABSTOP | ES_AUTOHSCROLL;
		const DWORD button = WS_TABSTOP | BS_PUSHBUTTON;
		details = false;
		detailCtrls.clear();
		Add("STATIC", "Mod", 0, 12, 18, 88, 20);
		Add("COMBOBOX", "", WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST, 104, 14, 200, 300, ID_MOD);
		Add("BUTTON", "+ Custom", button, 312, 14, 92, 25, ID_CUSTOM);
		Add("BUTTON", "Add Mod", button, 412, 14, 84, 25, ID_ADD);
		Add("BUTTON", "Remove", button, 504, 14, 70, 25, ID_REMOVE);
		Add("STATIC", "Mod folder", 0, 12, 58, 90, 20);
		Add("EDIT", "", edit, 104, 54, 430, 24, ID_FOLDER);
		Add("BUTTON", "...", button, 542, 54, 32, 24, ID_BR_FOLDER);
		Add("STATIC", "", 0, 104, 90, 480, 76, ID_SUMMARY);
		Add("BUTTON", "Edit details", WS_TABSTOP | BS_AUTOCHECKBOX, 104, 174, 200, 20, ID_DETAILS);
		auto det = [&](HWND c) { detailCtrls.push_back(c); };
		const char *labels[5] = { "Name", "Maps folder", "Textures folder", "Wad files", "Entity defs (.fgd)" };
		const int rowId[5] = { ID_NAME, ID_MAPS, ID_TEX, ID_WADS, ID_FGD };
		for (int i = 0; i < 5; i++)
		{
			int y = 206 + i * 32;
			det(Add("STATIC", labels[i], 0, 12, y + 4, 90, 20));
			det(Add("EDIT", "", edit, 104, y, (i == 0 || i == 3) ? 470 : 430, 24, rowId[i]));
		}
		det(Add("BUTTON", "...", button, 542, 238, 32, 24, ID_BR_MAPS));
		det(Add("BUTTON", "...", button, 542, 270, 32, 24, ID_BR_TEX));
		det(Add("BUTTON", "...", button, 542, 334, 32, 24, ID_BR_FGD));
		okBtn = Add("BUTTON", "OK", button | BS_DEFPUSHBUTTON, 424, 210, 70, 26, ID_OK);
		cancelBtn = Add("BUTTON", "Cancel", button, 502, 210, 72, 26, ID_CANCEL);

		if (simple)
		{	// no Mod row: the rest moves up into its place
			for (int id : { ID_MOD, ID_CUSTOM, ID_ADD, ID_REMOVE })
				ShowWindow(GetDlgItem(wnd, id), SW_HIDE);
			HWND modLabel = GetWindow(wnd, GW_CHILD);	// the first control made: the "Mod" label
			ShowWindow(modLabel, SW_HIDE);
			for (HWND c = GetWindow(wnd, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT))
			{
				if (!(GetWindowLong(c, GWL_STYLE) & WS_VISIBLE))
					continue;	// the hidden Mod row
				if (c == okBtn || c == cancelBtn)
					continue;	// Layout places them
				RECT r;
				GetWindowRect(c, &r);
				POINT tl = { r.left, r.top };
				ScreenToClient(wnd, &tl);
				SetWindowPos(c, NULL, tl.x, tl.y - 40, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
			}
		}
		Theme::DarkDialog(wnd);
		SetWindowTheme(GetDlgItem(wnd, ID_MOD), L"DarkMode_CFD", NULL);
		FillCombo();
		ToFields();
		Layout();

		EnableWindow(parent, FALSE);
		ShowWindow(wnd, SW_SHOW);
		SetForegroundWindow(wnd);
		if (custom)
			Command(ID_CUSTOM, BN_CLICKED);
		else if (add || simple)
			Command(ID_ADD, BN_CLICKED);
		MSG m;
		while (!done && GetMessage(&m, NULL, 0, 0))
		{
			if (!IsDialogMessageA(wnd, &m))
			{
				TranslateMessage(&m);
				DispatchMessage(&m);
			}
		}
		const std::string selName = work[cur].name;
		const bool ok = accepted;
		EnableWindow(parent, TRUE);
		DestroyWindow(wnd);
		wnd = nullptr;
		SetForegroundWindow(parent);
		if (ok && deferred)
		{	// from the Preferences window: the list is updated, that window applies it with its own OK
			g_qeconfig.projectPresets = Dlg::work;
			if (picked)
				*picked = selName;
		}
		else if (ok)
			Apply(selName);
	}

	// the status bar dropdown's list, opening upward from it
	inline void ShowMenu(HWND wnd, const RECT &box)
	{
		HMENU menu = CreatePopupMenu();
		auto &pp = g_qeconfig.projectPresets;
		for (size_t i = 0; i < pp.size() && i < 40; i++)
			AppendMenuA(menu, MF_STRING | (i == 0 ? MF_CHECKED : 0), 1 + i, pp[i].name.c_str());
		AppendMenuA(menu, MF_SEPARATOR, 0, NULL);
		AppendMenuA(menu, MF_STRING, 1001, "Add / edit mods...");
		int cmd = TrackPopupMenu(menu, TPM_LEFTALIGN | TPM_BOTTOMALIGN | TPM_NONOTIFY | TPM_RETURNCMD | TPM_RIGHTBUTTON, box.left, box.top, 0, wnd, NULL);
		DestroyMenu(menu);
		if (cmd >= 1 && cmd <= (int)pp.size())
		{
			const std::string name = pp[cmd - 1].name;
			Switch(name, true);
		}
		else if (cmd == 1001)
			OpenDialog(wnd, false);
	}
}

#endif
