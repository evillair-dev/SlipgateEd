//==============================
//	WndEntity.cpp
//==============================

#include "pre.h"
#include "qe3.h"
#include "map.h"
#include "WndConfig.h"
#include "Mods.h"
#define IDC_BUTTON_CUSTOMPROJ 4999
#define IDC_BUTTON_RENAMEPROJ 4998
#include "win_dlg.h"
#include "strlib.h"
#include "IO.h"
#include "Theme.h"
#include "KeysPanel.h"
#include "ImGuiHost.h"
#include "Command.h"
#include "CameraView.h"
#include "BuildDlg.h"
#include "ColorTable.h"
#include "PerfProfile.h"
#include <algorithm>
#include <filesystem>
#include <Shlobj.h>

static HWND hwndCfg, hwndCfgEditor, hwndCfgProject, hwndCfgColor, hwndCfgUI;

struct cfgContext_t
{
	qecfgEditor_t &cfgEd;
	qecfgUI_t &cfgUI;
	qecfgProject_t &cfgProj;
	qecfgColors_t &cfgColor;
	cfgContext_t(qecfgEditor_t &e, qecfgUI_t &u, qecfgProject_t &p, qecfgColors_t &c) :
		cfgEd(e), cfgUI(u), cfgProj(p), cfgColor(c) {}
};

/*
=====================================================================

	PROJECT

=====================================================================
*/

static bool g_noProject;
static bool g_cfgNeedReload;
static bool g_needApply;

static OPENFILENAME ofn;			// common dialog box structure
static char szDirName[_MAX_PATH];   // directory string
static char szFile[_MAX_PATH];		// filename string
static char szFileTitle[_MAX_FNAME];// file title string
static char szFilter[64] = "Quake Executables (*.exe)\0*.exe\0\0";	// filter string
char	g_szCurrentDirectory[MAX_PATH];

/*
==================
WndCfg_FormatPath
==================
*/
void WndCfg_FormatPath(char* dst, char* src)
{
	assert(src != dst);
	char szTemp[512];

	Path_Convert(szTemp, '\\', src);

	//if (!_strnicmp(szTemp, g_cfgEditor.QuakePath, strlen(g_cfgEditor.QuakePath)))
	if (strlib::StartsWith(szTemp, g_cfgEditor.QuakePath))
		sprintf(dst, "$QUAKE\\%s", &szTemp[g_cfgEditor.QuakePath.length()]);
	else
		strcpy(dst, szTemp);
}

/*
==================
SelectDir
==================
*/
bool SelectDir(HWND h, bool format, char* title)
{
	// the Explorer folder picker (dark with Windows' dark mode), like the other file pickers
	char current[MAX_PATH] = "";
	GetWindowTextA(h, current, sizeof(current));
	std::string chosen;
	if (FilePick::Show(GetAncestor(h, GA_ROOT), FilePick::FOLDER, chosen, current, NULL, title))
	{
		char DirName[MAX_PATH];
		strncpy(DirName, chosen.c_str(), MAX_PATH - 1);
		DirName[MAX_PATH - 1] = 0;
		{
			SetStr(szDirName, DirName, "\\", NULL, NULL);
			if (format)
				WndCfg_FormatPath(DirName, szDirName);
			else
				Path_Convert(DirName, '\\', szDirName);
			SetWindowText(h, DirName);
		}
		return true;
	}
	return false;
}

bool SelectDir(HWND hwndDlg, int idDlgItem, bool format, char* title)
{
	HWND hwndEdit = GetDlgItem(hwndDlg, idDlgItem);

	if (!SendMessage(hwndEdit, WM_GETTEXT, (WPARAM)MAX_PATH - 1, (LPARAM)szDirName))
		strcpy(szDirName, g_szCurrentDirectory);

	return SelectDir(hwndEdit, format, title);
}

/*
==================
WndCfg_GetAutosaveMap
==================
*/
bool WndCfg_GetAutosaveMap(HWND hwndDlg)
{
	sprintf(szDirName, "%smaps", g_szCurrentDirectory);

	szFile[0] = 0;

	GetCurrentDirectory(MAX_PATH - 1, szDirName);

	ofn.lStructSize = sizeof(OPENFILENAME);
	ofn.hwndOwner = hwndDlg;
	ofn.lpstrFilter = "Quake Map (*.map)\0*.map\0\0";
	ofn.nFilterIndex = 1;
	ofn.lpstrFile = szFile;
	ofn.nMaxFile = sizeof(szFile);
	ofn.lpstrFileTitle = szFileTitle;
	ofn.nMaxFileTitle = sizeof(szFileTitle);
	ofn.lpstrInitialDir = szDirName;
	ofn.Flags = OFN_PATHMUSTEXIST | OFN_OVERWRITEPROMPT;
	ofn.lpstrTitle = "Select Auto-Save Map File";

	if (GetSaveFileName(&ofn))
	{
		char szTemp[512];
		WndCfg_FormatPath(szTemp, szFile);
		SetDlgItemText(hwndDlg, IDC_EDIT_AUTOSAVEMAP, szTemp);
		return true;
	}
	return false;
}

/*
==================
WndCfg_GetEntityFiles
==================
*/
bool WndCfg_GetEntityFiles(HWND hwndDlg)
{
	// several .fgd files can be picked at once; they all end up in the box, separated by ;
	std::vector<char> files(8192, 0);
	const std::string fgdDir = g_qePath + "\\fgds";
	if (IO::DirExists(fgdDir))
		strncpy(szDirName, fgdDir.c_str(), MAX_PATH - 1);
	else
		GetCurrentDirectory(MAX_PATH - 1, szDirName);
	szDirName[MAX_PATH - 1] = 0;

	ofn.lStructSize = sizeof(OPENFILENAME);
	ofn.hwndOwner = hwndDlg;
	ofn.lpstrFilter = "Forge Game Data (*.fgd)\0*.fgd\0All Files\0*.*\0\0";
	ofn.nFilterIndex = 1;
	ofn.lpstrFile = files.data();
	ofn.nMaxFile = (DWORD)files.size();
	ofn.lpstrFileTitle = szFileTitle;
	ofn.nMaxFileTitle = sizeof(szFileTitle);
	ofn.lpstrInitialDir = szDirName;
	ofn.Flags = OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST | OFN_ALLOWMULTISELECT | OFN_EXPLORER;
	ofn.lpstrTitle = "Select Entity Definition File(s)";

	if (GetOpenFileName(&ofn))
	{
		// one file: the buffer holds its full path. several: the folder, then each name
		std::vector<std::string> picked;
		const char *first = files.data();
		const char *next = first + strlen(first) + 1;
		if (*next == '\0')
			picked.push_back(first);
		else
			for (; *next; next += strlen(next) + 1)
				picked.push_back(std::string(first) + "\\" + next);

		// files under the exe's folder are written as $SGE, ones under the Quake folder as $QUAKE
		std::string text;
		for (const std::string &p : picked)
		{
			std::string one = p;
			if (strlib::StartsWith(one, g_qePath + "\\"))
				one = "$SGE" + one.substr(g_qePath.size());
			else if (!g_cfgEditor.QuakePath.empty() && strlib::StartsWith(one, g_cfgEditor.QuakePath))
				one = "$QUAKE\\" + one.substr(g_cfgEditor.QuakePath.size());
			if (!text.empty())
				text += ";";
			text += one;
		}
		SetDlgItemTextA(hwndDlg, IDC_EDIT_ENTITYFILES, text.c_str());
		return true;
	}
	return false;
}

/*
==================
WndCfg_GetDefaultWads
==================
*/
bool WndCfg_GetDefaultWads(HWND hwndDlg)
{
	HWND hwndEdit = GetDlgItem(hwndDlg, IDC_EDIT_TEXTUREDIRECTORY);

	if (!SendMessage(hwndEdit, WM_GETTEXT, (WPARAM)MAX_PATH - 1, (LPARAM)szDirName))
		strcpy(szDirName, g_szCurrentDirectory);

	// the box holds $QUAKE and friends: the file dialog needs a real folder
	const std::string quakeDir = GetDialogText(hwndCfgEditor, IDC_EDIT_GAMEPATH);
	std::string wadDirNow;
	Config::ExpandProjectPath(szDirName, wadDirNow, quakeDir, true);
	if (!IO::DirExists(wadDirNow))
		wadDirNow = quakeDir;
	strncpy(szDirName, wadDirNow.c_str(), MAX_PATH - 1);
	szDirName[MAX_PATH - 1] = 0;

	szFile[0] = 0;

	ofn.lStructSize = sizeof(OPENFILENAME);
	ofn.hwndOwner = hwndDlg;
	ofn.lpstrFilter = "Wad Files (*.wad)\0*.wad\0\0";
	ofn.nFilterIndex = 1;
	ofn.lpstrFile = szFile;
	ofn.nMaxFile = sizeof(szFile);
	ofn.lpstrFileTitle = szFileTitle;
	ofn.nMaxFileTitle = sizeof(szFileTitle);
	ofn.lpstrInitialDir = szDirName;
	ofn.Flags = OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST | OFN_LONGNAMES | OFN_EXPLORER | OFN_ALLOWMULTISELECT;
	ofn.lpstrTitle = "Select Default Wad File(s)";

	if (GetOpenFileName(&ofn))
	{
		if (strlen(ofn.lpstrFile))
		{
			char *dir, *file;

			dir = ofn.lpstrFile;
			file = (ofn.lpstrFile + strlen(ofn.lpstrFile) + 1);

			// the folder the wads are in; it becomes the Wad Directory if that one holds no wads
			std::string folder = dir;
			if (*file == '\0' && strrchr(dir, '\\'))
				folder = std::string(dir, strrchr(dir, '\\') - dir);
			{
				std::string cur;
				Config::ExpandProjectPath(GetDialogText(hwndCfgProject, IDC_EDIT_TEXTUREDIRECTORY), cur, quakeDir, true);
				if (!IO::FileWithExtensionExists(cur, "wad"))
				{
					std::string q = quakeDir;
					if (!q.empty() && q.back() != '\\' && q.back() != '/')
						q.push_back('\\');
					if (!q.empty() && folder.size() + 1 >= q.size() && _strnicmp((folder + "\\").c_str(), q.c_str(), q.size()) == 0)
						folder = "$QUAKE\\" + folder.substr(std::min(folder.size(), q.size()));
					if (folder.back() != '\\')
						folder.push_back('\\');
					SetDlgItemTextA(hwndDlg, IDC_EDIT_TEXTUREDIRECTORY, folder.c_str());
					g_needApply = true;
				}
			}

			if (*file == '\0') // Single file selected
			{
				// the name only: wads are looked up in the Wad Directory
				file = strrchr(dir, '\\') + 1;
				SetDlgItemText(hwndDlg, IDC_EDIT_DEFAULTWADS, file);
			}
			else
			{
				szFile[0] = 0;
				while (*file)
				{
					if (szFile[0])
						strcat(szFile, ";");
					strcat(szFile, file);
					file = (file + strlen(file) + 1);
				}
				SetDlgItemText(hwndDlg, IDC_EDIT_DEFAULTWADS, szFile);
			}
		}
		return true;
	}
	return false;
}


/*
============
WndCfg_ProjectComboChanged
============
*/
void WndCfg_ProjectComboChanged()
{
	int i = SendDlgItemMessage(hwndCfgProject, IDC_COMBO_PROJECT, CB_GETCURSEL, 0, 0);

	qecfgProject_t &prj = g_qeconfig.projectPresets[i];
	SetDialogText(hwndCfgProject, IDC_EDIT_GAMEBASEPATH, prj.basePath);
	SetDialogText(hwndCfgProject, IDC_EDIT_MAPSDIRECTORY, prj.mapPath);
	SetDialogText(hwndCfgProject, IDC_EDIT_AUTOSAVEMAP, prj.autosaveFile);
	SetDialogText(hwndCfgProject, IDC_EDIT_ENTITYFILES, prj.entityFiles);
	SetDialogText(hwndCfgProject, IDC_EDIT_TEXTUREDIRECTORY, prj.wadPath);
	SetDialogText(hwndCfgProject, IDC_EDIT_DEFAULTWADS, prj.defaultWads);
	SetDialogText(hwndCfgProject, IDC_EDIT_PALETTEFILE, prj.paletteFile);

	SendDlgItemMessage(hwndCfgProject, IDC_CHECK_EXTTARGETS, BM_SETCHECK, (prj.extTargets ? BST_CHECKED : BST_UNCHECKED), 0);	
}


/*
============
WndCfg_ProjectsDifferent

only for critical project differences - if any of these fields are different,
reinitializing the editor/project state is necessary
============
*/
bool WndCfg_ProjectsDifferent(qecfgProject_t &a, qecfgProject_t &b)
{
	if (a.name != b.name) return true;
	if (a.basePath != b.basePath) return true;
	if (a.entityFiles != b.entityFiles) return true;
	if (a.paletteFile != b.paletteFile) return true;
	return false;
}

/*
============
WndCfg_CheckProjectAlteration
============
*/
void WndCfg_CheckProjectAlteration()
{
	qecfgProject_t oldPrj = g_project;
	int p = SendDlgItemMessage(hwndCfgProject, IDC_COMBO_PROJECT, CB_GETCURSEL, 0, 0);
	if (p > 0 && p < (int)g_qeconfig.projectPresets.size())
	{	// put the selected project first, and save that order: the first one is the project the next start opens
		std::rotate(g_qeconfig.projectPresets.begin(), g_qeconfig.projectPresets.begin() + p, g_qeconfig.projectPresets.begin() + p + 1);
		g_qeconfig.Save();
		Mods::SetReturnTo("");	// picked by hand: it stays
	}

	g_qeconfig.ExpandProjectPaths(*(g_qeconfig.projectPresets.begin()), g_project);
	const bool wadDirChanged = oldPrj.wadPath != g_project.wadPath;
	Mods::UpdateStatus();

	// if the config has changed in a significant way, force a save and reload to 
	// get any new entity definitions/palette/etc
	if (g_cfgNeedReload || WndCfg_ProjectsDifferent(oldPrj, g_project))
	{
		if (g_cmdQueue.IsModified())
		{
			if (Theme::Message(g_hwndMain,
				"Changes to the configuration require the current map to be reloaded.\nWould you like to do this now? (Map will be saved first.)",
				"SlipgateEd: Confirm Project Change", MB_YESNO | MB_ICONQUESTION) == IDNO)
			{
				return;
			}
			QE_SaveMap();
			if (g_cmdQueue.IsModified())
				return;	// Save As was cancelled: keep the open map
		}
		std::string maptemp;
		if (g_map.hasFilename)
			maptemp = g_map.name;
		QE_InitProject();
		if (!maptemp.empty())
			Mods::LoadKeep(maptemp);	// the project picked here, not the one the map was saved for
	}
	else if (wadDirChanged)
	{
		Textures::WadDirectoryChanged();
		WndMain_UpdateWindows(W_SCENE | W_TEXTURE);
	}
}

/*
============
WndCfg_ProjectPresetsToWnd
============
*/
void WndCfg_ProjectPresetsToWnd()
{
	SendDlgItemMessage(hwndCfgProject, IDC_COMBO_PROJECT, CB_RESETCONTENT, 0, 0);
	if (g_qeconfig.projectPresets.empty())
		return;
	for (auto prjIt = g_qeconfig.projectPresets.begin(); prjIt != g_qeconfig.projectPresets.end(); ++prjIt)
		SendDlgItemMessage(hwndCfgProject, IDC_COMBO_PROJECT, CB_ADDSTRING, 0, (LPARAM)prjIt->name.data());
	qecfgProject_t &prj = *g_qeconfig.projectPresets.begin();
	SendDlgItemMessage(hwndCfgProject, IDC_COMBO_PROJECT, CB_SETCURSEL, 0, 0);
	WndCfg_ProjectComboChanged();
}


/*
============
ConfigNewProjDlgProc
============
*/
INT_PTR CALLBACK ConfigNewProjDlgProc( HWND hwndDlg, UINT uMsg, WPARAM wParam, LPARAM lParam )
{
	std::string nm;

	INT_PTR themed;
	if (Theme::Dialog(hwndDlg, uMsg, wParam, lParam, themed))
		return themed;

	switch (uMsg)
	{
	case WM_INITDIALOG:
		return TRUE;

	case WM_COMMAND:
		switch (LOWORD(wParam))
		{
		case IDOK:
			nm = GetDialogText(hwndDlg, IDC_EDIT_NEWNAME);
			if (nm.empty())
			{
				EndDialog(hwndDlg, 0);
				break;
			}
			g_qeconfig.projectPresets.emplace_back();
			g_qeconfig.projectPresets.back().name = nm;
			WndCfg_ProjectPresetsToWnd();
			SendDlgItemMessage(hwndCfgProject, IDC_COMBO_PROJECT, CB_SETCURSEL, (WPARAM)g_qeconfig.projectPresets.size() - 1, 0);
			WndCfg_ProjectComboChanged();

			EndDialog(hwndDlg, 1);
			break;
		case IDCANCEL:
			EndDialog(hwndDlg, 0);
			break;
		}
		return 0;
	}
	return FALSE;
}

/*
============
WndCfg_DoRenameProject

the project picked in the list gets a new name (the active one's maps are tagged with it from now on)
============
*/
static std::string s_renameText;
static INT_PTR CALLBACK ConfigRenameProjDlgProc(HWND hwndDlg, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
	INT_PTR themed;
	if (Theme::Dialog(hwndDlg, uMsg, wParam, lParam, themed))
		return themed;
	switch (uMsg)
	{
	case WM_INITDIALOG:
		SetWindowTextA(hwndDlg, "Rename");
		SetDialogText(hwndDlg, IDC_EDIT_NEWNAME, s_renameText);
		SendDlgItemMessage(hwndDlg, IDC_EDIT_NEWNAME, EM_SETSEL, 0, -1);
		SetFocus(GetDlgItem(hwndDlg, IDC_EDIT_NEWNAME));
		return FALSE;
	case WM_COMMAND:
		if (LOWORD(wParam) == IDOK)
		{
			s_renameText = GetDialogText(hwndDlg, IDC_EDIT_NEWNAME);
			EndDialog(hwndDlg, 1);
		}
		else if (LOWORD(wParam) == IDCANCEL)
			EndDialog(hwndDlg, 0);
		return 0;
	}
	return FALSE;
}

void WndCfg_DoRenameProject()
{
	int i = (int)SendDlgItemMessage(hwndCfgProject, IDC_COMBO_PROJECT, CB_GETCURSEL, 0, 0);
	auto &pp = g_qeconfig.projectPresets;
	if (i < 0 || i >= (int)pp.size())
		return;
	s_renameText = pp[i].name;
	if (DialogBox(g_qeglobals.d_hInstance, MAKEINTRESOURCE(IDD_NEWNAME), g_hwndMain, ConfigRenameProjDlgProc) != 1)
		return;
	const std::string nm = s_renameText;
	if (nm.empty() || nm == pp[i].name)
		return;
	if (Mods::Find(nm) >= 0)
	{
		Theme::Message(g_hwndMain, _S("There is already a project named %s.") << nm, "SlipgateEd: Rename", MB_OK | MB_ICONINFORMATION);
		return;
	}
	pp[i].name = nm;
	if (i == 0)
	{	// the active one: no reload needed for a new name
		g_project.name = nm;
		Mods::UpdateStatus();
	}
	WndCfg_ProjectPresetsToWnd();
	SendDlgItemMessage(hwndCfgProject, IDC_COMBO_PROJECT, CB_SETCURSEL, (WPARAM)i, 0);
	WndCfg_ProjectComboChanged();
	g_qeconfig.Save();
}

/*
============
WndCfg_DoNewProject
============
*/
void WndCfg_DoNewProject()
{
	DialogBox(g_qeglobals.d_hInstance, MAKEINTRESOURCE(IDD_NEWNAME), g_hwndMain, ConfigNewProjDlgProc);
}

/*
============
WndCfg_DoDeleteProject
============
*/
void WndCfg_DoDeleteProject()
{
	int i = SendDlgItemMessage(hwndCfgProject, IDC_COMBO_PROJECT, CB_GETCURSEL, 0, 0);
	if (i == -1)
		return;
	if (Theme::Message(g_hwndMain, 
		_S("Are you sure you want to delete project %s?") << g_qeconfig.projectPresets[i].name, 
		"SlipgateEd: Confirm Project Delete", 
		MB_YESNO | MB_ICONQUESTION) 
		== IDNO)
		return;

	g_qeconfig.projectPresets.erase(g_qeconfig.projectPresets.begin() + i);
	if (g_qeconfig.projectPresets.size() == 0)
		g_qeconfig.projectPresets.emplace_back();	// always have one project
	WndCfg_ProjectPresetsToWnd();
}



/*
=====================================================================

	COLORS

=====================================================================
*/

struct cfgColorTab_s {
	int btnIDD = 0;
	vec3 color;			// 0-1 float
	HWND hwndBtn = 0;
	HBRUSH br = NULL;	// 0-255 int
};

#define CFG_COLORS 40	// room for the table (ColorTable.h)
#define IDC_COLORSW0 5200	// the swatches are made from the table: this id + its row
static int cfgColorCount = 0;
static cfgColorTab_s cfgColorTabs[CFG_COLORS];

/*
============
WndCfg_WndToColors
============
*/
void WndCfg_WndToColors(qecfgColors_t &colors = g_colors)
{
	const std::vector<colorDef_t> &defs = ColorDefs();
	for (int i = 0; i < (int)defs.size() && i < cfgColorCount; i++)
		colors.*defs[i].member = cfgColorTabs[i].color;
}

/*
============
WndCfg_ColorMakeHBrush
============
*/
void WndCfg_ColorMakeHBrush(int i)
{
	if (cfgColorTabs[i].br)
		DeleteObject(cfgColorTabs[i].br);
	cfgColorTabs[i].br = CreateSolidBrush(RGB(
		(int)(cfgColorTabs[i].color.r * 255), 
		(int)(cfgColorTabs[i].color.g * 255),
		(int)(cfgColorTabs[i].color.b * 255)
	));
}

/*
============
WndCfg_SetColorTab
============
*/
void WndCfg_SetupColorTab(int i, int btnIDD, vec3 col)
{
	cfgColorTabs[i].btnIDD = btnIDD;
	cfgColorTabs[i].hwndBtn = GetDlgItem(hwndCfgColor, btnIDD);
	cfgColorTabs[i].color = col;
	WndCfg_ColorMakeHBrush(i);
}

/*
============
WndCfg_SetColorTabs
============
*/
void WndCfg_ColorsToWnd(qecfgColors_t &colors = g_colors)
{
	const std::vector<colorDef_t> &defs = ColorDefs();
	for (int i = 0; i < (int)defs.size() && i < cfgColorCount; i++)
	{
		WndCfg_SetupColorTab(i, IDC_COLORSW0 + i, colors.*defs[i].member);
		if (cfgColorTabs[i].hwndBtn)
			InvalidateRect(cfgColorTabs[i].hwndBtn, NULL, FALSE);
	}
}

// the swatches: one owner-draw button for each row of the table (the old fixed ones in the .rc go)
static void WndCfg_CreateColorSwatches()
{
	for (int id = IDC_BUTTON_COLOR1; id <= IDC_BUTTON_COLOR14; id++)
		if (id != IDC_COMBO_COLOR && id != IDC_BUTTON_COLORSAVE && id != IDC_BUTTON_COLORDELETE && id != IDC_EDIT_KEYLIST && id != IDC_EDIT_MOUSELIST)
			if (HWND old = GetDlgItem(hwndCfgColor, id))
				DestroyWindow(old);
	cfgColorCount = (int)std::min<size_t>(ColorDefs().size(), CFG_COLORS);
	for (int i = 0; i < cfgColorCount; i++)
		CreateWindowExA(0, "BUTTON", "", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW | BS_FLAT,
			0, 0, 40, 22, hwndCfgColor, (HMENU)(INT_PTR)(IDC_COLORSW0 + i), g_qeglobals.d_hInstance, NULL);
}

void WndCfg_FillColorCombo()
{
	SendDlgItemMessage(hwndCfgColor, IDC_COMBO_COLOR, CB_RESETCONTENT, 0, 0);

	SendDlgItemMessage(hwndCfgColor, IDC_COMBO_COLOR, CB_ADDSTRING, 0, (LPARAM)"Current");
	for (auto colIt = g_qeconfig.colorPresets.begin(); colIt != g_qeconfig.colorPresets.end(); ++colIt)
		SendDlgItemMessage(hwndCfgColor, IDC_COMBO_COLOR, CB_ADDSTRING, 0, (LPARAM)colIt->name.data());

	SendDlgItemMessage(hwndCfgColor, IDC_COMBO_COLOR, CB_SETCURSEL, 0,0);
}

/*
============
WndCfg_SelectColor
============
*/
void WndCfg_SelectColor(int btnIDD)
{
	for (int i = 0; i < CFG_COLORS; i++)
	{
		if (cfgColorTabs[i].btnIDD == btnIDD)
		{
			DoColorSelect(cfgColorTabs[i].color, cfgColorTabs[i].color);
			WndCfg_ColorMakeHBrush(i);
			InvalidateRect(cfgColorTabs[i].hwndBtn, NULL, FALSE);
			return;
		}
	}
}

INT_PTR CALLBACK ConfigSaveColorsDlgProc(HWND hwndDlg, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
	std::string buf;

	int i;
	INT_PTR themed;
	if (Theme::Dialog(hwndDlg, uMsg, wParam, lParam, themed))
		return themed;

	switch (uMsg)
	{
	case WM_INITDIALOG:
		return TRUE;

	case WM_COMMAND:
		switch (LOWORD(wParam))
		{
		case IDOK:
			buf = GetDialogText(hwndDlg, IDC_EDIT_NEWNAME);
			if (buf.empty())
			{
				EndDialog(hwndDlg, 0);
				break;
			}
			i = SendDlgItemMessage(hwndCfgColor, IDC_COMBO_COLOR, CB_GETCURSEL, 0, 0);
			if (i==0)
				g_qeconfig.colorPresets.push_back(g_colors);
			else if (i > 0)
				g_qeconfig.colorPresets.push_back(g_qeconfig.colorPresets[i-1]);
			WndCfg_WndToColors(g_qeconfig.colorPresets.back());
			g_qeconfig.colorPresets.back().name = buf;

			EndDialog(hwndDlg, 1);
			WndCfg_ColorsToWnd();
			WndCfg_FillColorCombo();
			break;
		case IDCANCEL:
			EndDialog(hwndDlg, 0);
			break;
		}
		return 0;
	}
	return FALSE;
}

void WndCfg_DoSaveColors() 
{
	DialogBox(g_qeglobals.d_hInstance, MAKEINTRESOURCE(IDD_NEWNAME), g_hwndMain, ConfigSaveColorsDlgProc);
}

void WndCfg_DoDeleteColors() 
{
	int i = SendDlgItemMessage(hwndCfgColor, IDC_COMBO_COLOR, CB_GETCURSEL, 0, 0);
	if (i < 1)
		return;
	if (Theme::Message(g_hwndMain, _S("Are you sure you want to delete color preset %s?") << g_qeconfig.colorPresets[i - 1].name, 
		"SlipgateEd: Confirm Preset Delete", MB_YESNO | MB_ICONQUESTION) == IDNO)
		return;

	g_qeconfig.colorPresets.erase(g_qeconfig.colorPresets.begin() + i - 1);
	WndCfg_ColorsToWnd();
	WndCfg_FillColorCombo();
}

void WndCfg_ColorComboChanged()
{
	int i = SendDlgItemMessage(hwndCfgColor, IDC_COMBO_COLOR, CB_GETCURSEL, 0, 0);
	if (i < 0)
		return;
	if (i)
		WndCfg_ColorsToWnd(g_qeconfig.colorPresets[i - 1]);
	else
		WndCfg_ColorsToWnd();
}

/*
=====================================================================

	LAYOUT

	the subpanes come from the .rc, but every control is moved into
	place here, in pixels: tabs on top, headed sections, label column
	on the left, footer with Restore Defaults / OK / Cancel / Apply
=====================================================================
*/

#define PREF_W			780
#define PREF_H			724		// most the dialog can be; it shrinks to fit the tallest page
static int g_prefH = PREF_H;	// actual client height, set by Pref_FitHeight
#define PREF_TABS_H		34
#define PREF_FOOTER_H	56
#define PREF_PAGES		6

#define IDC_PREF_LABEL		4901
#define IDC_PREF_HEADING	4902
#define IDC_PREF_HINT		4903
#define IDC_PREF_GAMMAVAL	4904
#define IDC_PREF_BRIGHTVAL	4905
#define IDC_PREF_DEFAULTS	4906
#define IDC_PREF_LAYOUT0	4910	// the layout cards, one id each
#define IDC_PREF_TURN		4920	// camera sliders, in 10% steps from 10% to 400%
#define IDC_PREF_CAMSPEED	4921
#define IDC_PREF_TURNVAL	4922
#define IDC_PREF_CAMSPEEDVAL	4923
#define IDC_PREF_NAMEDIST	4982	// 3D entity names: fade distance slider, 1-16 = 256-4096 units
#define IDC_PREF_NAMEDISTVAL	4983
#define PREF_CAMSPEED_100	1024	// CameraSpeed at 100%, its old default
#define IDC_PREF_ANISO		4924	// anisotropic filtering slider: 0 off, 1-4 = 2x-16x
#define IDC_PREF_ANISOVAL	4925
#define IDC_PREF_FOV		4926	// field of view slider: 12-24 = 60-120 degrees
#define IDC_PREF_FOVVAL		4927
#define IDC_PREF_MSAA		4928	// antialiasing: Off, 2x, 4x, 8x
#define IDC_PREF_SHADE		4929	// 3D shading slider: 0-10 = 0-100%
#define IDC_PREF_SHADEVAL	4930
#define IDC_PREF_CLONEMOUSE	4940	// clone toward mouse checkbox
#define IDC_PREF_BACKUPS	4985	// backups kept per map: combo Off, 1-9
#define IDC_PREF_CLONEDIST	4941	// clone distance edit
#define IDC_PREF_GIZMOS	4975	// transform gizmos on W/Q/R
#define IDC_PREF_GHOSTANIM	4977	// animate links and ghosts
#define IDC_PREF_LIGHTAUTO	4976	// Enhanced 3D Lighting: turn off if too slow
#define IDC_PREF_PERF	4978	// performance level: Low, Medium, High, Custom (PerfProfile.h)
#define IDC_PREF_ANIMTEX	4979	// View > Toggle > Animate Textures
#define IDC_PREF_ANIMMODELS	4980	// View > Toggle > Animate Models
#define IDC_PREF_BOXES	4981	// View > Toggle > Show Entities as Boxes
#define IDC_PREF_XFORMBOX	4987	// 2D transform box
#define IDC_PREF_EXTRUDEGROUP	4995	// multi-face extrude: group the new pieces
#define IDC_PREF_PLAYERANIM	4993	// the player's animation in the 3D view
#define IDC_PREF_SELOUTLINE	4986	// selected models: outline instead of tint
#define IDC_PREF_SIZECOLORS	4988	// selection sizes: x red, y green, z blue
#define IDC_PREF_NEWFORMAT	4942	// format of new maps
#define IDC_PREF_LIGHT		4931	// light preview slider: 0-10 = off, 10-100%
#define IDC_PREF_LIGHTVAL	4932
#define IDC_PREF_FOG		4934	// fog distance slider: 1-16 = 512-8192 units
#define IDC_PREF_FOGVAL		4935
#define IDC_PREF_CONTRAST	4943	// contrast slider (light preview only): 0-10 = 0-100%
#define IDC_PREF_CONTRASTVAL	4944
#define IDC_PREF_FONTSIZE	4945	// UI font size slider: 11-18 px, applies after a restart
#define IDC_PREF_FONTSIZEVAL	4946
#define IDC_PREF_SKYAMB	4947	// sky ambient slider: 0-10 = 0-100%
#define IDC_PREF_SKYAMBVAL	4948
#define IDC_PB_TOOLS	4960	// the Build section of the Project page (stored in sge_build.ini, same as the Build Settings window)
#define IDC_PB_TOOLS_BTN	4961
#define IDC_PB_GAME	4962
#define IDC_PB_GAME_BTN	4963
#define IDC_PB_QBSP	4964
#define IDC_PB_LIGHT	4965
#define IDC_PB_SETTINGS	4966
#define IDC_PREF_ACTIVEFRAME	4952	// orange frame round the active view
#define IDC_PREF_PANELSDOCKED	4953	// off: the panels float together in one window
#define IDC_PREF_TBALIGN	4951	// toolbar alignment: Left, Center, Right (Top, Center, Bottom on the sides)
#define IDC_PREF_TBPOS	4994	// toolbar position: Top, Bottom, Left, Right
#define IDC_PREF_QBLEND	4955	// quick light blend slider: 0-10 = 0-100%
#define IDC_PREF_QBLENDVAL	4956
#define IDC_PREF_TOOLALPHA	4957	// tool brush opacity slider: 1-10 = 10-100%
#define IDC_PREF_TOOLALPHAVAL	4958
#define IDC_PREF_SHADOWS	4933	// light preview shadows: Off, Low, High

// texture filtering choices and the g_textureModes entry each one uses
static const struct { const char *name; int mode; bool aniso; } prefFilters[] = {
	{ "Pixelated", 2, true },			// nearest texels, mip levels blended far away
	{ "Retro", 1, false },				// nearest texels and one mip level, like software Quake
	{ "Smooth", 3, false },				// linear, no mipmaps (anisotropic does nothing)
	{ "Smooth + mipmaps", 5, true } };	// trilinear
#define PREF_FILTERS	4
// the choice that shows a saved mode, old values too
static int Pref_FilterChoice(int mode) { return mode == 1 ? 1 : mode <= 2 ? 0 : mode == 3 ? 2 : 3; }
static int Pref_AnisoPos(int a) { int p = 0; while (p < 4 && (1 << p) < a) p++; return p; }

// viewport layouts, in the order the cards show them (the default first)
static const struct { int layout; const char *name; } prefLayouts[NUM_LAYOUTS] = {
	{ LAYOUT_C, "3D + side panel" },
	{ LAYOUT_A, "Four views" },
	{ LAYOUT_B, "3D + three views" } };
static int g_prefLayout = LAYOUT_C;	// picked on the page, applied with the rest

// page 4 (Display) is the lower half of the UI page: the UI page got too tall, so it shows as two tabs
static const char *prefTabNames[PREF_PAGES] = { "Editor", "Rendering", "Project", "Colors", "Display", "Shortcuts" };
static const int prefTabOrder[PREF_PAGES] = { 0, 1, 4, 5, 2, 3 };	// left to right
static int g_uiSplitY = -1;	// the UI page's y where the Display part begins
static RECT prefTabRects[PREF_PAGES];
static int prefPage = 0, prefTabHot = -1;

static HFONT Pref_BoldFont()
{
	static HFONT font = CreateFontA(-Theme::UIFontEm(), 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
		OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, "Source Sans Pro");
	return font;
}

static BOOL CALLBACK Pref_SetFontProc(HWND child, LPARAM)
{
	SendMessage(child, WM_SETFONT, (WPARAM)Theme::UIFont(), FALSE);
	return TRUE;
}

// tabs: gear, monitor, folder, palette, keyboard; drawn 4x larger then shrunk smoothly
static void Pref_DrawTabIcon(HDC dc, int x, int y, int kind, COLORREF ink, COLORREF bg)
{
	const int size = 16, big = 88;	// drawn big, shrunk smooth
	HDC mem = CreateCompatibleDC(dc);
	HBITMAP bmp = CreateCompatibleBitmap(dc, big, big);
	HGDIOBJ oldBmp = SelectObject(mem, bmp);
	RECT all = { 0, 0, big, big };
	Theme::Fill(mem, all, bg);
	HGDIOBJ oldPen = SelectObject(mem, GetStockObject(NULL_PEN));
	HGDIOBJ oldBrush = SelectObject(mem, Theme::Brush(ink));

	auto hole = [&](int cx, int cy, int r) {
		SelectObject(mem, Theme::Brush(bg));
		Ellipse(mem, cx - r, cy - r, cx + r, cy + r);
		SelectObject(mem, Theme::Brush(ink));
	};

	switch (kind)
	{
	case 0:	// gear
	{
		POINT pts[360];
		for (int d = 0; d < 360; d++)
		{
			double r = fmod(d + 11.0, 45.0) < 22.0 ? 42.0 : 32.0;
			double a = d * 3.14159265 / 180.0;
			pts[d].x = (LONG)(44 + r * cos(a));
			pts[d].y = (LONG)(44 + r * sin(a));
		}
		Polygon(mem, pts, 360);
		hole(44, 44, 14);
		break;
	}
	case 1:	// monitor
	{
		RoundRect(mem, 2, 8, 86, 66, 12, 12);
		RECT screen = { 11, 17, 77, 57 };
		Theme::Fill(mem, screen, bg);
		RECT stand = { 38, 64, 50, 76 };
		Theme::Fill(mem, stand, ink);
		RoundRect(mem, 22, 74, 66, 84, 8, 8);
		break;
	}
	case 2:	// folder
	{
		POINT pts[6] = { { 4, 12 }, { 34, 12 }, { 43, 22 }, { 84, 22 }, { 84, 78 }, { 4, 78 } };
		Polygon(mem, pts, 6);
		RECT flap = { 4, 30, 84, 35 };
		Theme::Fill(mem, flap, bg);
		break;
	}
	case 3:	// palette
		Ellipse(mem, 2, 4, 86, 84);
		hole(26, 30, 8);
		hole(46, 20, 8);
		hole(66, 32, 8);
		hole(22, 52, 8);
		hole(58, 62, 11);
		break;
	case 5:	// keyboard
	{
		RoundRect(mem, 0, 16, 88, 74, 14, 14);
		for (int row = 0; row < 2; row++)
			for (int col = 0; col < 4; col++)
			{
				RECT key = { 11 + col * 18, 27 + row * 14, 22 + col * 18, 35 + row * 14 };
				Theme::Fill(mem, key, bg);
			}
		RECT space = { 25, 56, 63, 64 };
		Theme::Fill(mem, space, bg);
		break;
	}
	}

	SetStretchBltMode(dc, HALFTONE);
	SetBrushOrgEx(dc, 0, 0, NULL);
	StretchBlt(dc, x, y, size, size, mem, 0, 0, big, big, SRCCOPY);
	SelectObject(mem, oldBrush);
	SelectObject(mem, oldPen);
	SelectObject(mem, oldBmp);
	DeleteObject(bmp);
	DeleteDC(mem);
}

static void Pref_PaintFrame(HWND dlg, HDC dc)
{
	RECT strip = { 0, 0, PREF_W, PREF_TABS_H };
	HDC mem = CreateCompatibleDC(dc);
	HBITMAP bmp = CreateCompatibleBitmap(dc, strip.right, strip.bottom);
	HGDIOBJ oldBmp = SelectObject(mem, bmp);
	// like the panels' tabs: a dark strip, each tab rounded on top, the shown one the page's color running into it
	const COLORREF stripBg = RGB(26, 26, 27);
	const COLORREF tabHot = RGB((GetRValue(Theme::Edge) + GetRValue(Theme::Panel)) / 2,
		(GetGValue(Theme::Edge) + GetGValue(Theme::Panel)) / 2, (GetBValue(Theme::Edge) + GetBValue(Theme::Panel)) / 2);
	Theme::Fill(mem, strip, stripBg);

	HGDIOBJ oldFont = SelectObject(mem, Theme::UIFont());
	SetBkMode(mem, TRANSPARENT);
	for (int i = 0; i < PREF_PAGES; i++)
	{
		RECT r = prefTabRects[i];
		bool sel = i == prefPage, hot = i == prefTabHot;
		COLORREF bg = sel ? Theme::Panel : hot ? tabHot : Theme::Edge;
		RECT shape = { r.left, r.top, r.right, r.bottom + 6 };	// past the strip's bottom: only the top corners show round
		Theme::RoundFill(mem, shape, 5, bg, stripBg);
		Pref_DrawTabIcon(mem, r.left + 10, (r.top + r.bottom - 16) / 2, i == 4 ? 1 : i, sel ? Theme::Accent : RGB(170, 172, 175), bg);
		RECT t = r;
		t.left += 10 + 16 + 6;
		SetTextColor(mem, sel ? RGB(245, 245, 245) : hot ? RGB(215, 217, 220) : RGB(150, 152, 155));
		DrawTextA(mem, prefTabNames[i], -1, &t, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
	}
	SelectObject(mem, oldFont);
	BitBlt(dc, 0, 0, strip.right, strip.bottom, mem, 0, 0, SRCCOPY);
	SelectObject(mem, oldBmp);
	DeleteObject(bmp);
	DeleteDC(mem);

	// under the tabs: the page's color (the shown tab runs on into the page); a divider above the footer
	RECT line = { 0, PREF_TABS_H, PREF_W, PREF_TABS_H + 1 };
	Theme::Fill(dc, line, Theme::Panel);
	line.top = g_prefH - PREF_FOOTER_H;
	line.bottom = line.top + 1;
	Theme::Fill(dc, line, Theme::Edge);
}

static int Pref_TabAt(int x, int y)
{
	POINT p = { x, y };
	for (int i = 0; i < PREF_PAGES; i++)
		if (PtInRect(&prefTabRects[i], p))
			return i;
	return -1;
}

static void Pref_InvalidateTabs()
{
	RECT strip = { 0, 0, PREF_W, PREF_TABS_H };
	InvalidateRect(hwndCfg, &strip, FALSE);
}

// flat slider: dark track, accent fill up to the thumb, small ticks
static void Pref_PaintSlider(HWND wnd, HDC dc)
{
	RECT r;
	GetClientRect(wnd, &r);
	HDC mem = CreateCompatibleDC(dc);
	HBITMAP bmp = CreateCompatibleBitmap(dc, r.right, r.bottom);
	HGDIOBJ oldBmp = SelectObject(mem, bmp);
	Theme::Fill(mem, r, Theme::Panel);

	RECT ch, th;
	SendMessage(wnd, TBM_GETCHANNELRECT, 0, (LPARAM)&ch);
	SendMessage(wnd, TBM_GETTHUMBRECT, 0, (LPARAM)&th);
	int lo = (int)SendMessage(wnd, TBM_GETRANGEMIN, 0, 0), hi = (int)SendMessage(wnd, TBM_GETRANGEMAX, 0, 0);
	int cy = r.bottom / 2 - 3, tx = (th.left + th.right) / 2, half = (th.right - th.left) / 2;

	if (hi > lo)
	{
		for (int v = lo; v <= hi; v++)
		{
			int x = ch.left + half + (ch.right - ch.left - 2 * half) * (v - lo) / (hi - lo);
			RECT tick = { x, cy + 8, x + 1, cy + ((v - lo) % 5 ? 11 : 13) };
			Theme::Fill(mem, tick, Theme::Hot);
		}
	}
	RECT track = { ch.left, cy - 2, ch.right, cy + 2 };
	Theme::Fill(mem, track, Theme::Field);
	RECT fill = { ch.left, cy - 2, tx, cy + 2 };
	Theme::Fill(mem, fill, Theme::Accent);

	bool focus = GetFocus() == wnd;
	RECT knob = { tx - 6, cy - 9, tx + 6, cy + 9 };
	Theme::Fill(mem, knob, RGB(200, 202, 205));
	Theme::Frame(mem, knob, focus ? Theme::Accent : Theme::Edge);

	BitBlt(dc, 0, 0, r.right, r.bottom, mem, 0, 0, SRCCOPY);
	SelectObject(mem, oldBmp);
	DeleteObject(bmp);
	DeleteDC(mem);
}

// places controls row by row down a page
struct prefLayout_t
{
	static const int labelX = 24, labelW = 148, ctrlX = 184, rowH = 30, checkH = 26;
	HWND page;
	int y;
	int pitch = rowH;	// distance from one row to the next; a page can pack tighter

	prefLayout_t(HWND p) : page(p), y(14)
	{
		// the .rc labels and group boxes are replaced by our own
		for (HWND c = GetWindow(page, GW_CHILD); c; )
		{
			HWND next = GetWindow(c, GW_HWNDNEXT);
			int id = GetDlgCtrlID(c);
			if (id == -1 || id == 0xFFFF)
				DestroyWindow(c);
			c = next;
		}
		EnumChildWindows(page, Pref_SetFontProc, 0);
	}

	HWND Static(int id, const char *text, int x, int top, int w, int h, DWORD style)
	{
		HWND s = CreateWindowExA(0, "STATIC", text, WS_CHILD | WS_VISIBLE | SS_NOPREFIX | style,
			x, top, w, h, page, (HMENU)(INT_PTR)id, g_qeglobals.d_hInstance, NULL);
		SendMessage(s, WM_SETFONT, (WPARAM)(id == IDC_PREF_HEADING ? Pref_BoldFont() : Theme::UIFont()), FALSE);
		return s;
	}
	void Heading(const char *text, int x = labelX, int w = 300)
	{
		if (y > 20)
			y += 12;
		Static(IDC_PREF_HEADING, text, x, y, w, 22, SS_LEFT | SS_CENTERIMAGE);
		y += 28;
	}
	void Label(const char *text)
	{
		Static(IDC_PREF_LABEL, text, labelX, y, labelW, rowH, SS_RIGHT | SS_CENTERIMAGE);
	}
	void Unit(const char *text, int x, int w = 80)
	{
		Static(IDC_PREF_LABEL, text, x, y, w, rowH, SS_LEFT | SS_CENTERIMAGE);
	}
	// wraps onto as many lines as it needs
	void Hint(const char *text)
	{
		const int w = PREF_W - ctrlX - 24;
		RECT r = { 0, 0, w, 0 };
		HDC dc = GetDC(page);
		HGDIOBJ old = SelectObject(dc, Theme::UIFont());
		DrawTextA(dc, text, -1, &r, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
		SelectObject(dc, old);
		ReleaseDC(page, dc);
		int h = max(20, (int)r.bottom + 2);
		Static(IDC_PREF_HINT, text, ctrlX, y - 4, w, h, SS_LEFT);
		y += h - 2;
	}
	// centered vertically in the current row; dropdowns pick their own height
	HWND Place(int id, int x, int w, int h = 24)
	{
		HWND c = GetDlgItem(page, id);
		char cls[16] = "";
		GetClassNameA(c, cls, sizeof(cls));
		bool combo = !_stricmp(cls, "ComboBox");
		SetWindowPos(c, NULL, x, y + (rowH - h) / 2, w, combo ? 240 : h, SWP_NOZORDER | SWP_NOACTIVATE);
		if (combo)
		{
			RECT wr;
			GetWindowRect(c, &wr);
			int realH = wr.bottom - wr.top;
			SetWindowPos(c, NULL, x, y + (rowH - realH) / 2, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
		}
		return c;
	}
	void Spin(int spinId, int editId)
	{
		SendDlgItemMessage(page, spinId, UDM_SETBUDDY, (WPARAM)GetDlgItem(page, editId), 0);
	}
	void Check(int id, const char *text = NULL)
	{
		if (text)
			SetDlgItemTextA(page, id, text);
		HWND c = GetDlgItem(page, id);
		SetWindowPos(c, NULL, ctrlX, y + (checkH - 22) / 2, 420, 22, SWP_NOZORDER | SWP_NOACTIVATE);
		y += checkH;
	}
	void PathRow(const char *label, int editId, int buttonId)
	{
		Label(label);
		Place(editId, ctrlX, 440);
		Place(buttonId, ctrlX + 446, 32);
		Next();
	}
	void Swatch(int id, const char *text, int x, int colW = 248)
	{
		HWND c = GetDlgItem(page, id);
		SetWindowLong(c, GWL_EXSTYLE, GetWindowLong(c, GWL_EXSTYLE) & ~(WS_EX_STATICEDGE | WS_EX_CLIENTEDGE));
		SetWindowPos(c, NULL, x + 8, y + 3, 40, 22, SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
		Static(IDC_PREF_LABEL, text, x + 58, y, colW - 58, 28, SS_LEFT | SS_CENTERIMAGE);
		y += 28;
	}
	void Next(int h = -1) { y += h < 0 ? pitch : h; }
};

struct prefTip_t { int id; const char *text; };

// hover tips on a page's controls (the small grey info lines live here now)
static void Pref_Tips(HWND page, std::initializer_list<prefTip_t> tips)
{
	HWND tt = CreateWindowExA(WS_EX_TOPMOST, TOOLTIPS_CLASSA, NULL, WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX,
		0, 0, 0, 0, page, NULL, g_qeglobals.d_hInstance, NULL);
	SendMessageA(tt, TTM_SETMAXTIPWIDTH, 0, 320);
	SendMessageA(tt, TTM_SETDELAYTIME, TTDT_AUTOPOP, 20000);
	for (const prefTip_t &t : tips)
	{
		HWND c = GetDlgItem(page, t.id);
		if (!c) continue;
		TOOLINFOA ti = { sizeof(ti) };
		ti.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
		ti.hwnd = page;
		ti.uId = (UINT_PTR)c;
		ti.lpszText = (LPSTR)t.text;
		SendMessageA(tt, TTM_ADDTOOLA, 0, (LPARAM)&ti);
	}
}

static void Pref_LayoutEditor(HWND p)
{
	prefLayout_t L(p);
	const int x = L.ctrlX;
	L.Heading("Game");
	L.PathRow("Quake Path", IDC_EDIT_GAMEPATH, IDC_BUTTON_GAMEPATH);
	Pref_Tips(p, { { IDC_EDIT_GAMEPATH, "The folder that holds quake.exe." } });

	// second column: new map format and clone settings share rows with the first
	auto combo = [&](int id, int w, const char *const *items, int n) {
		HWND e = CreateWindowExA(0, "COMBOBOX", "", WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST,
			0, 0, 10, 200, p, (HMENU)(INT_PTR)id, g_qeglobals.d_hInstance, NULL);
		SendMessage(e, WM_SETFONT, (WPARAM)Theme::UIFont(), FALSE);
		for (int k = 0; k < n; k++)
			SendMessage(e, CB_ADDSTRING, 0, (LPARAM)items[k]);
		Theme::DarkChild(e, 0);
		L.Place(id, x + 390, w);
	};
	L.Heading("Editing");
	{	// two columns like the other pages: map settings left, saving + cloning right
		const int lx[2] = { 20, 380 }, lw = 120;
		const int cx[2] = { lx[0] + lw + 8, lx[1] + lw + 8 };
		auto lab = [&](const char *t, int col) {
			L.Static(IDC_PREF_LABEL, t, lx[col], L.y, lw, L.rowH, SS_RIGHT | SS_CENTERIMAGE);
		};
		auto unit = [&](const char *t, int col, int dx, int w) {
			L.Static(IDC_PREF_LABEL, t, cx[col] + dx, L.y, w, L.rowH, SS_LEFT | SS_CENTERIMAGE);
		};
		auto mkcheck = [&](int id) {
			if (GetDlgItem(p, id)) return;
			HWND c = CreateWindowExA(0, "BUTTON", "", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
				0, 0, 10, 22, p, (HMENU)(INT_PTR)id, g_qeglobals.d_hInstance, NULL);
			SendMessage(c, WM_SETFONT, (WPARAM)Theme::UIFont(), FALSE);
			Theme::DarkChild(c, 0);	// made after the page was themed: the dark check box
		};
		auto chk = [&](int id, int col, const char *text = NULL) {
			if (text) SetDlgItemTextA(p, id, text);
			SetWindowPos(GetDlgItem(p, id), NULL, cx[col] - 4, L.y + (L.checkH - 22) / 2, 250, 22, SWP_NOZORDER | SWP_NOACTIVATE);
		};
		L.y += 4;
		// row 1
		lab("Map Size", 0);
		L.Place(IDC_COMBO_MAPSIZE, cx[0], 150);
		unit("units", 0, 158, 50);
		lab("Autosave", 1);
		SetDlgItemTextA(p, IDC_CHECK_AUTOSAVE, "Every");
		L.Place(IDC_CHECK_AUTOSAVE, cx[1], 56, 22);
		L.Place(IDC_EDIT_AUTOSAVE, cx[1] + 58, 64);
		L.Spin(IDC_SPIN_AUTOSAVE, IDC_EDIT_AUTOSAVE);
		unit("minutes", 1, 130, 60);
		L.Next();
		// row 2
		lab("New map format", 0);
		{ static const char *const it[] = { "Standard", "Valve220" }; combo(IDC_PREF_NEWFORMAT, 110, it, 2); }
		L.Place(IDC_PREF_NEWFORMAT, cx[0], 110);
		lab("Backups", 1);
		{ static const char *const it[] = { "Off", "1", "2", "3", "4", "5", "6", "7", "8", "9" }; combo(IDC_PREF_BACKUPS, 70, it, 10); }
		L.Place(IDC_PREF_BACKUPS, cx[1], 70);
		unit("copies (.bak1, .bak2 ...)", 1, 78, 150);
		L.Next();
		// row 3
		lab("Undo Levels", 0);
		L.Place(IDC_EDIT_UNDOLEVELS, cx[0], 80);
		L.Spin(IDC_SPIN_UNDOLEVELS, IDC_EDIT_UNDOLEVELS);
		lab("Clone distance", 1);
		{ static const char *const it[] = { "0", "16", "32", "64" }; combo(IDC_PREF_CLONEDIST, 70, it, 4); }
		L.Place(IDC_PREF_CLONEDIST, cx[1], 70);
		unit("units", 1, 78, 60);
		L.Next();
		L.y += 4;
		// options: left = editing behaviour, right = cloning and startup
		mkcheck(IDC_PREF_GIZMOS);
		mkcheck(IDC_PREF_XFORMBOX);
		mkcheck(IDC_PREF_CLONEMOUSE);
		mkcheck(IDC_PREF_EXTRUDEGROUP);
		chk(IDC_CHECK_VFEEXCLUSIVE, 0);
		chk(IDC_PREF_CLONEMOUSE, 1, "Clone toward mouse");
		L.y += L.checkH;
		chk(IDC_CHECK_BRUSHPRECISION, 0);
		chk(IDC_CHECK_LOADLASTMAP, 1);
		L.y += L.checkH;
		{
			const std::string key = Keys::Text(K_GIZMO);
			chk(IDC_PREF_GIZMOS, 0, key.empty() ? "Transform gizmo" : ("Transform gizmo (" + key + ")").c_str());
		}
		chk(IDC_CHECK_LOGCONSOLE, 1);
		L.y += L.checkH;
		chk(IDC_PREF_XFORMBOX, 0, "Transform box (2D)");
		chk(IDC_PREF_EXTRUDEGROUP, 1, "Group extruded pieces");
		L.y += L.checkH;
	}

	L.Heading("Camera");
	// mouse turn (MouseSpeed) and camera speed (CameraSpeed) as sliders; the old
	// number field stays hidden
	ShowWindow(GetDlgItem(p, IDC_EDIT_MOUSESPEED), SW_HIDE);
	ShowWindow(GetDlgItem(p, IDC_SPIN_MOUSESPEED), SW_HIDE);
	static const struct { int id, val; const char *label, *hint; } sliders[] = {
		{ IDC_PREF_TURN, IDC_PREF_TURNVAL, "Mouse Turn", "How fast the 3D view turns and orbits when you look around with the mouse." },
		{ IDC_PREF_CAMSPEED, IDC_PREF_CAMSPEEDVAL, "Camera Speed", "How fast the 3D camera moves: flying with the keys or right mouse, and wheel steps." },
		{ IDC_PREF_NAMEDIST, IDC_PREF_NAMEDISTVAL, "Name Distance", "View > Show Names: how far entity names show in the 3D view. They fade out toward this distance." } };
	for (auto &s : sliders)
	{
		L.Label(s.label);
		HWND tb = CreateWindowExA(0, TRACKBAR_CLASSA, "", WS_CHILD | WS_VISIBLE | WS_TABSTOP | TBS_NOTICKS,
			0, 0, 10, 10, p, (HMENU)(INT_PTR)s.id, g_qeglobals.d_hInstance, NULL);
		SendMessage(tb, TBM_SETRANGE, TRUE, MAKELONG(1, s.id == IDC_PREF_NAMEDIST ? 16 : 40));
		SendMessage(tb, TBM_SETLINESIZE, 0, 1);
		SendMessage(tb, TBM_SETPAGESIZE, 0, 5);
		Theme::Paint(L.Place(s.id, x, 380, 30), Pref_PaintSlider);
		L.Static(s.val, "", x + 392, L.y, 60, L.rowH, SS_LEFT | SS_CENTERIMAGE);
		L.Next();
		Pref_Tips(p, { { s.id, s.hint } });
	}
}

static int Pref_CamSpeedPos(int speed) { return min(max(1, (int)lroundf(speed * 10.0f / PREF_CAMSPEED_100)), 40); }

static void Pref_UpdateCameraValues()
{
	char sz[16];
	sprintf(sz, "%d%%", (int)SendDlgItemMessage(hwndCfgEditor, IDC_PREF_TURN, TBM_GETPOS, 0, 0) * 10);
	SetDlgItemTextA(hwndCfgEditor, IDC_PREF_TURNVAL, sz);
	sprintf(sz, "%d%%", (int)SendDlgItemMessage(hwndCfgEditor, IDC_PREF_CAMSPEED, TBM_GETPOS, 0, 0) * 10);
	SetDlgItemTextA(hwndCfgEditor, IDC_PREF_CAMSPEEDVAL, sz);
	InvalidateRect(GetDlgItem(hwndCfgEditor, IDC_PREF_TURN), NULL, FALSE);
	InvalidateRect(GetDlgItem(hwndCfgEditor, IDC_PREF_CAMSPEED), NULL, FALSE);
	sprintf(sz, "%d", (int)SendDlgItemMessage(hwndCfgEditor, IDC_PREF_NAMEDIST, TBM_GETPOS, 0, 0) * 256);
	SetDlgItemTextA(hwndCfgEditor, IDC_PREF_NAMEDISTVAL, sz);
	InvalidateRect(GetDlgItem(hwndCfgEditor, IDC_PREF_NAMEDIST), NULL, FALSE);
}

// a layout card: a small flat drawing of the panes, the name under it.
// the 3D view is drawn in the accent color with a perspective floor, the
// 2D views as dark grids, the side panel as tabs over field rows
static int g_prefLayoutHot = -1;	// card under the mouse

static COLORREF Pref_Mix(COLORREF a, COLORREF b, float t)
{
	return RGB((int)(GetRValue(a) + (GetRValue(b) - GetRValue(a)) * t),
		(int)(GetGValue(a) + (GetGValue(b) - GetGValue(a)) * t),
		(int)(GetBValue(a) + (GetBValue(b) - GetBValue(a)) * t));
}

static void Pref_RoundRect(HDC dc, const RECT &r, int radius, COLORREF fill, COLORREF line, int width = 1)
{
	HPEN pen = CreatePen(PS_SOLID, width, line);
	HGDIOBJ oldPen = SelectObject(dc, pen);
	HGDIOBJ oldBrush = SelectObject(dc, Theme::Brush(fill));
	RoundRect(dc, r.left, r.top, r.right, r.bottom, radius, radius);
	SelectObject(dc, oldBrush);
	SelectObject(dc, oldPen);
	DeleteObject(pen);
}

// the icons follow the toolbar's: a light grey window outline with a dark
// title strip, flat panes, teal for the 3D view with a small orange cube
static const COLORREF iconLine = RGB(168, 170, 173), iconDark = RGB(52, 54, 56),
	iconTeal = RGB(60, 158, 148), iconGrid = RGB(92, 95, 98);

static void Pref_IconPane3D(HDC dc, RECT p)
{
	Theme::Fill(dc, p, iconTeal);
	// a small flat cube: front face, top and side
	int s = (std::max)(4, (int)(std::min)(p.right - p.left, p.bottom - p.top) / 3);
	int cx = (p.left + p.right) / 2, cy = (p.top + p.bottom) / 2 + 1;
	RECT front = { cx - s / 2 - 1, cy - s / 2 + 1, cx + s / 2 - 1, cy + s / 2 + 1 };
	Theme::Fill(dc, front, Theme::Accent);
	POINT top[4] = { { front.left, front.top }, { front.left + 2, front.top - 2 }, { front.right + 2, front.top - 2 }, { front.right, front.top } };
	POINT side[4] = { { front.right, front.top }, { front.right + 2, front.top - 2 }, { front.right + 2, front.bottom - 2 }, { front.right, front.bottom } };
	HGDIOBJ oldPen = SelectObject(dc, GetStockObject(NULL_PEN));
	HGDIOBJ oldBrush = SelectObject(dc, Theme::Brush(RGB(255, 186, 96)));
	Polygon(dc, top, 4);
	SelectObject(dc, Theme::Brush(RGB(196, 104, 6)));
	Polygon(dc, side, 4);
	SelectObject(dc, oldBrush);
	SelectObject(dc, oldPen);
}

static void Pref_IconPane2D(HDC dc, RECT p)
{
	Theme::Fill(dc, p, iconDark);
	int cx = (p.left + p.right) / 2, cy = (p.top + p.bottom) / 2;
	RECT v = { cx, p.top + 2, cx + 1, p.bottom - 2 };
	RECT h = { p.left + 2, cy, p.right - 2, cy + 1 };
	Theme::Fill(dc, v, iconGrid);
	Theme::Fill(dc, h, iconGrid);
}

static void Pref_IconPaneSide(HDC dc, RECT p)
{
	Theme::Fill(dc, p, iconDark);
	for (int y = p.top + 3; y + 2 <= p.bottom - 2; y += 4)
	{
		RECT ln = { p.left + 2, y, p.right - 2, y + 2 };
		Theme::Fill(dc, ln, y == p.top + 3 ? Theme::Accent : iconGrid);
	}
}

static void Pref_PaintLayoutCard(HWND wnd, HDC target)
{
	int card = GetDlgCtrlID(wnd) - IDC_PREF_LAYOUT0;
	if (card < 0 || card >= NUM_LAYOUTS)
		return;
	int layout = prefLayouts[card].layout;
	bool on = layout == g_prefLayout, hot = card == g_prefLayoutHot;

	RECT r;
	GetClientRect(wnd, &r);
	// drawn off screen, so hovering doesn't flicker
	HDC dc = CreateCompatibleDC(target);
	HBITMAP bmp = CreateCompatibleBitmap(target, r.right, r.bottom);
	HGDIOBJ oldBmp = SelectObject(dc, bmp);

	Theme::Fill(dc, r, Theme::Panel);
	if (hot)	// no border: the radio shows the pick, hovering just lifts the card
	{
		RECT body = { r.left + 1, r.top + 1, r.right - 1, r.bottom - 1 };
		Pref_RoundRect(dc, body, 8, Theme::Hot, Theme::Hot, 1);
	}

	// the icon: a window outline with a title strip, the panes inside
	const int iw = 48, ih = 33;
	RECT win = { (r.right - iw) / 2, r.top + 5, (r.right + iw) / 2, r.top + 5 + ih };
	Theme::Fill(dc, win, iconLine);
	RECT title = { win.left + 1, win.top + 1, win.right - 1, win.top + 4 };
	Theme::Fill(dc, title, iconDark);
	RECT in = { win.left + 2, win.top + 5, win.right - 2, win.bottom - 2 };
	Theme::Fill(dc, in, iconLine);	// the gaps between panes
	int mx = (in.left + in.right) / 2, my = (in.top + in.bottom) / 2;
	if (layout == LAYOUT_A)
	{
		Pref_IconPane3D(dc, { in.left, in.top, mx, my });
		Pref_IconPane2D(dc, { mx + 1, in.top, in.right, my });
		Pref_IconPane2D(dc, { in.left, my + 1, mx, in.bottom });
		Pref_IconPane2D(dc, { mx + 1, my + 1, in.right, in.bottom });
	}
	else if (layout == LAYOUT_B)
	{
		int sx = in.left + (in.right - in.left) * 56 / 100;
		int lx = (sx + 1 + in.right) / 2;
		Pref_IconPane3D(dc, { in.left, in.top, sx, in.bottom });
		Pref_IconPane2D(dc, { sx + 1, in.top, in.right, my });
		Pref_IconPane2D(dc, { sx + 1, my + 1, lx, in.bottom });
		Pref_IconPane2D(dc, { lx + 1, my + 1, in.right, in.bottom });
	}
	else
	{
		int sx = in.left + (in.right - in.left) * 70 / 100;
		Pref_IconPane3D(dc, { in.left, in.top, sx, in.bottom });
		Pref_IconPaneSide(dc, { sx + 1, in.top, in.right, in.bottom });
	}

	// a radio dot under the card, filled on the picked layout
	int rx = (r.left + r.right) / 2, ry = r.bottom - 9, rr = 6;
	HPEN ring = CreatePen(PS_SOLID, 1, on ? Theme::Accent : RGB(130, 133, 136));
	HGDIOBJ oldPen = SelectObject(dc, ring);
	HGDIOBJ oldBrush = SelectObject(dc, Theme::Brush(Theme::Field));
	Ellipse(dc, rx - rr, ry - rr, rx + rr + 1, ry + rr + 1);
	if (on)
	{
		SelectObject(dc, GetStockObject(NULL_PEN));
		SelectObject(dc, Theme::Brush(Theme::Accent));
		Ellipse(dc, rx - 2, ry - 2, rx + 4, ry + 4);
	}
	SelectObject(dc, oldBrush);
	SelectObject(dc, oldPen);
	DeleteObject(ring);

	RECT t = { r.left + 2, win.bottom + 2, r.right - 2, win.bottom + 18 };	// under the icon, inside the card
	HGDIOBJ oldFont = SelectObject(dc, Theme::UIFont());
	SetBkMode(dc, TRANSPARENT);
	SetTextColor(dc, on ? Theme::Accent : Theme::Text);
	DrawTextA(dc, prefLayouts[card].name, -1, &t, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
	SelectObject(dc, oldFont);

	BitBlt(target, 0, 0, r.right, r.bottom, dc, 0, 0, SRCCOPY);
	SelectObject(dc, oldBmp);
	DeleteObject(bmp);
	DeleteDC(dc);
}

// paints the card and lights it while the mouse is over it; clicks still reach the page
static LRESULT CALLBACK Pref_LayoutCardProc(HWND wnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR id, DWORD_PTR)
{
	int card = GetDlgCtrlID(wnd) - IDC_PREF_LAYOUT0;
	switch (msg)
	{
	case WM_NCDESTROY:
		RemoveWindowSubclass(wnd, Pref_LayoutCardProc, id);
		break;
	case WM_ERASEBKGND:
		return 1;
	case WM_PAINT:
	{
		PAINTSTRUCT ps;
		HDC dc = BeginPaint(wnd, &ps);
		Pref_PaintLayoutCard(wnd, dc);
		EndPaint(wnd, &ps);
		return 0;
	}
	case WM_SETCURSOR:
		SetCursor(LoadCursor(NULL, IDC_HAND));
		return TRUE;
	case WM_MOUSEMOVE:
		if (g_prefLayoutHot != card)
		{
			int old = g_prefLayoutHot;
			g_prefLayoutHot = card;
			if (old >= 0)
				InvalidateRect(GetDlgItem(GetParent(wnd), IDC_PREF_LAYOUT0 + old), NULL, FALSE);
			InvalidateRect(wnd, NULL, FALSE);
			TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, wnd, 0 };
			TrackMouseEvent(&tme);
		}
		break;
	case WM_MOUSELEAVE:
		if (g_prefLayoutHot == card)
		{
			g_prefLayoutHot = -1;
			InvalidateRect(wnd, NULL, FALSE);
		}
		break;
	}
	return DefSubclassProc(wnd, msg, wParam, lParam);
}

static void Pref_RefreshLayoutCards()
{
	if (!hwndCfgUI)
		return;
	for (int i = 0; i < NUM_LAYOUTS; i++)
		InvalidateRect(GetDlgItem(hwndCfgUI, IDC_PREF_LAYOUT0 + i), NULL, FALSE);
}

static void Pref_LayoutUI(HWND p)
{
	prefLayout_t L(p);
	// (the Layout cards are gone: layouts are the Window > Presets files now)
	L.Heading("Rendering");
	{
		// two aligned columns: label (right aligned) | slider or dropdown | value
		const int lw = 120, cw = 190, vw = 46;
		const int lx[2] = { 20, 400 };
		const int cx[2] = { lx[0] + lw + 8, lx[1] + lw + 8 };
		const int vx[2] = { cx[0] + cw + 6, cx[1] + cw + 6 };
		const int rowPitch = 34;
		auto label = [&](int col, const char *t) {
			L.Static(IDC_PREF_LABEL, t, lx[col], L.y, lw, L.rowH, SS_RIGHT | SS_CENTERIMAGE);
		};
		auto value = [&](int col, int id) {
			L.Static(id, "", vx[col], L.y, vw, L.rowH, SS_LEFT | SS_CENTERIMAGE);
		};
		auto slider = [&](int col, const char *t, int id, int valId, int lo, int hi, int page, bool create) {
			label(col, t);
			if (create)
			{
				HWND tb = CreateWindowExA(0, TRACKBAR_CLASSA, "", WS_CHILD | WS_VISIBLE | WS_TABSTOP | TBS_NOTICKS,
					0, 0, 10, 10, p, (HMENU)(INT_PTR)id, g_qeglobals.d_hInstance, NULL);
				SendMessage(tb, TBM_SETRANGE, TRUE, MAKELONG(lo, hi));
				SendMessage(tb, TBM_SETLINESIZE, 0, 1);
				SendMessage(tb, TBM_SETPAGESIZE, 0, page);
			}
			Theme::Paint(L.Place(id, cx[col], cw, 30), Pref_PaintSlider);
			value(col, valId);
		};
		auto combo = [&](int col, const char *t, int id, const char *const *items, int n, bool create) {
			label(col, t);
			if (create)
			{
				HWND cb = CreateWindowExA(0, "COMBOBOX", "", WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST,
					0, 0, 10, 200, p, (HMENU)(INT_PTR)id, g_qeglobals.d_hInstance, NULL);
				SendMessage(cb, WM_SETFONT, (WPARAM)Theme::UIFont(), FALSE);
				for (int i = 0; i < n; i++)
					SendMessage(cb, CB_ADDSTRING, 0, (LPARAM)items[i]);
				Theme::DarkChild(cb, 0);
			}
			L.Place(id, cx[col], cw);
		};
		static const char *const msaa[] = { "Off", "2x", "4x", "8x" };
		static const char *const shadows[] = { "Off", "Low", "High" };
		static const char *const perf[] = { "Low", "Medium", "High", "Custom" };

		combo(0, "Performance", IDC_PREF_PERF, perf, 4, true);
		L.Next(rowPitch);
		label(0, "Texture Filtering");
		L.Place(IDC_COMBO_RENDERMODE, cx[0], cw);
		combo(1, "Antialiasing", IDC_PREF_MSAA, msaa, 4, true);
		L.Next(rowPitch);
		slider(0, "Anisotropic", IDC_PREF_ANISO, IDC_PREF_ANISOVAL, 0, 4, 1, true);
		slider(1, "Field of View", IDC_PREF_FOV, IDC_PREF_FOVVAL, 12, 24, 2, true);
		L.Next(rowPitch);
		slider(0, "Fog Distance", IDC_PREF_FOG, IDC_PREF_FOGVAL, 1, 16, 2, true);
		slider(1, "Tool Brush Opacity", IDC_PREF_TOOLALPHA, IDC_PREF_TOOLALPHAVAL, 1, 10, 1, true);	// where UI Font Size was
		L.Next(rowPitch);
		slider(0, "Gamma", IDC_SLIDER_GAMMA, IDC_PREF_GAMMAVAL, 0, 20, 2, false);
		slider(1, "Brightness", IDC_SLIDER_BRIGHTNESS, IDC_PREF_BRIGHTVAL, 0, 20, 2, false);
		L.Next(rowPitch);

		// everything the toolbar's Enhanced 3D Lighting button switches, in one place
		L.Heading("Live Lighting");
		L.Check(IDC_PREF_ENHANCED, "Enabled (toolbar button)");
		{	// same row, right column
			HWND c = GetDlgItem(p, IDC_PREF_LIGHTAUTO);
			if (!c)
			{
				c = CreateWindowExA(0, "BUTTON", "Turn off if too slow", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
					0, 0, 10, 22, p, (HMENU)(INT_PTR)IDC_PREF_LIGHTAUTO, g_qeglobals.d_hInstance, NULL);
				SendMessage(c, WM_SETFONT, (WPARAM)Theme::UIFont(), FALSE);
				Theme::DarkChild(c, 0);
			}
			SetWindowPos(GetDlgItem(p, IDC_PREF_ENHANCED), NULL, L.ctrlX, L.y - L.checkH + (L.checkH - 22) / 2, 220, 22, SWP_NOZORDER | SWP_NOACTIVATE);
			SetWindowPos(c, NULL, L.ctrlX + 230, L.y - L.checkH + (L.checkH - 22) / 2, 190, 22, SWP_NOZORDER | SWP_NOACTIVATE);
		}
		L.y += 6;
		slider(0, "3D Shading", IDC_PREF_SHADE, IDC_PREF_SHADEVAL, 0, 10, 2, true);
		combo(1, "Shadows", IDC_PREF_SHADOWS, shadows, 3, true);
		L.Next(rowPitch);
		slider(0, "Light Preview", IDC_PREF_LIGHT, IDC_PREF_LIGHTVAL, 0, 10, 2, true);
		slider(1, "Contrast", IDC_PREF_CONTRAST, IDC_PREF_CONTRASTVAL, 0, 10, 2, true);
		L.Next(rowPitch);
		slider(0, "Sky Ambient", IDC_PREF_SKYAMB, IDC_PREF_SKYAMBVAL, 0, 10, 2, true);
		slider(1, ".LIT Preview Blend", IDC_PREF_QBLEND, IDC_PREF_QBLENDVAL, 0, 10, 2, true);
		L.Next(rowPitch);
	}

	g_uiSplitY = L.y;	// everything from here down is the Display tab
	L.Heading("Display");
	{	// two columns, two items each, so the page keeps its height
		const int colX[2] = { 40, 400 }, colW = 340;
		auto check = [&](int id, int col) {
			SetWindowPos(GetDlgItem(p, id), NULL, colX[col], L.y + (L.checkH - 22) / 2, colW, 22, SWP_NOZORDER | SWP_NOACTIVATE);
		};
		check(IDC_CHECK_NOSTIPPLE, 0);
		check(IDC_CHECK_RADIANTLIGHTS, 1);
		L.y += L.checkH + 4;
		check(IDC_CHECK_KEEPLIGHTMODELS, 0);
		L.Static(IDC_PREF_LABEL, "Toolbar", colX[1], L.y, 100, L.rowH, SS_LEFT | SS_CENTERIMAGE);
		for (int id : { IDC_PREF_TBPOS, IDC_PREF_TBALIGN })	// side of the window, then where the buttons sit along it
		{
			if (GetDlgItem(p, id))
				continue;
			HWND cb = CreateWindowExA(0, "COMBOBOX", "", WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST,
				0, 0, 10, 200, p, (HMENU)(INT_PTR)id, g_qeglobals.d_hInstance, NULL);
			SendMessage(cb, WM_SETFONT, (WPARAM)Theme::UIFont(), FALSE);
			if (id == IDC_PREF_TBPOS)
				for (const char *s : { "Top", "Bottom", "Left", "Right" })	// TOOLBAR_TOP...
					SendMessage(cb, CB_ADDSTRING, 0, (LPARAM)s);
			Theme::DarkChild(cb, 0);
		}
		L.Place(IDC_PREF_TBPOS, colX[1] + 108, 90);
		L.Place(IDC_PREF_TBALIGN, colX[1] + 204, 90);
		L.y += L.rowH + 4;
		if (!GetDlgItem(p, IDC_PREF_ACTIVEFRAME))
		{
			HWND c = CreateWindowExA(0, "BUTTON", "Frame the active view", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
				0, 0, 10, 22, p, (HMENU)(INT_PTR)IDC_PREF_ACTIVEFRAME, g_qeglobals.d_hInstance, NULL);
			SendMessage(c, WM_SETFONT, (WPARAM)Theme::UIFont(), FALSE);
			Theme::DarkChild(c, 0);
		}
		check(IDC_PREF_ACTIVEFRAME, 0);
		if (!GetDlgItem(p, IDC_PREF_PANELSDOCKED))
		{
			HWND c = CreateWindowExA(0, "BUTTON", "Docked panels", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
				0, 0, 10, 22, p, (HMENU)(INT_PTR)IDC_PREF_PANELSDOCKED, g_qeglobals.d_hInstance, NULL);
			SendMessage(c, WM_SETFONT, (WPARAM)Theme::UIFont(), FALSE);
			Theme::DarkChild(c, 0);
		}
		check(IDC_PREF_PANELSDOCKED, 1);
		L.y += L.checkH + 4;
		if (!GetDlgItem(p, IDC_PREF_GHOSTANIM))
		{
			HWND c = CreateWindowExA(0, "BUTTON", "Animate links and ghosts", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
				0, 0, 10, 22, p, (HMENU)(INT_PTR)IDC_PREF_GHOSTANIM, g_qeglobals.d_hInstance, NULL);
			SendMessage(c, WM_SETFONT, (WPARAM)Theme::UIFont(), FALSE);
			Theme::DarkChild(c, 0);
		}
		check(IDC_PREF_GHOSTANIM, 0);
		auto newCheck = [&](int id, const char *t) {
			if (GetDlgItem(p, id))
				return;
			HWND c = CreateWindowExA(0, "BUTTON", t, WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
				0, 0, 10, 22, p, (HMENU)(INT_PTR)id, g_qeglobals.d_hInstance, NULL);
			SendMessage(c, WM_SETFONT, (WPARAM)Theme::UIFont(), FALSE);
			Theme::DarkChild(c, 0);
		};
		newCheck(IDC_PREF_ANIMTEX, "Animate textures");
		check(IDC_PREF_ANIMTEX, 1);
		L.y += L.checkH + 4;
		newCheck(IDC_PREF_ANIMMODELS, "Animate models");
		check(IDC_PREF_ANIMMODELS, 0);
		newCheck(IDC_PREF_BOXES, "Show models as boxes");
		check(IDC_PREF_BOXES, 1);
		L.y += L.checkH + 4;
		newCheck(IDC_PREF_SELOUTLINE, "Outline selected models");
		check(IDC_PREF_SELOUTLINE, 0);
		L.Static(IDC_PREF_LABEL, "Player animation", colX[1], L.y, 104, L.rowH, SS_LEFT | SS_CENTERIMAGE);
		if (!GetDlgItem(p, IDC_PREF_PLAYERANIM))
		{
			HWND cb = CreateWindowExA(0, "COMBOBOX", "", WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST,
				0, 0, 10, 200, p, (HMENU)(INT_PTR)IDC_PREF_PLAYERANIM, g_qeglobals.d_hInstance, NULL);
			SendMessage(cb, WM_SETFONT, (WPARAM)Theme::UIFont(), FALSE);
			Theme::DarkChild(cb, 0);
		}
		L.Place(IDC_PREF_PLAYERANIM, colX[1] + 108, 150);
		L.y += L.rowH + 4;
		newCheck(IDC_PREF_SIZECOLORS, "Color sizes by axis");
		check(IDC_PREF_SIZECOLORS, 0);
		L.y += L.checkH;
	}
	Pref_Tips(p, {
		{ IDC_PREF_LAYOUT0, "Click a layout, then Apply or OK. View > Presets switches right away." },
		{ IDC_PREF_LAYOUT0 + 1, "Click a layout, then Apply or OK. View > Presets switches right away." },
		{ IDC_PREF_LAYOUT0 + 2, "Click a layout, then Apply or OK. View > Presets switches right away." },
		{ IDC_PREF_PERF, "Sets Live Lighting, shadows, antialiasing, anisotropic filtering, models and animations together. Low: no lighting, entities as boxes. Medium: no animations. High: everything on. Changing any of them afterwards shows Custom." },
		{ IDC_PREF_ANIMTEX, "Water, lava, slime, sky and +0 textures animate in the 3D view. Same as View > Toggle > Animate Textures." },
		{ IDC_PREF_BOXES, "Entities show as boxes instead of their 3D models (lightest). Same as View > Toggle > Show Entities as Boxes." },
		{ IDC_PREF_SELOUTLINE, "A selected entity model gets an orange outline (also seen through walls) and keeps its own colours. Off: the model is tinted the selection colour instead." },
		{ IDC_PREF_SIZECOLORS, "The selection's sizes in the 2D and 3D views show x in red, y in green and z in blue. Off: all in the selection colour. Q shows or hides the sizes." },
		{ IDC_PREF_ANIMMODELS, "Entity models play their animation in the 3D view. Same as View > Toggle > Animate Models." },
		{ IDC_PREF_PLAYERANIM, "What player starts (and teleport exits) do in the 3D view while Animate models is on. None shows the still pose." },
		{ IDC_PREF_MSAA, "Antialiasing smooths edges in the 3D view. It applies after a restart." },
		{ IDC_COMBO_RENDERMODE, "How textures are filtered in the 3D view." },
		{ IDC_PREF_ANISO, "Sharper textures at a slant. Off is fastest." },
		{ IDC_PREF_SHADOWS, "Shadows from light entities in the 3D view." },
		{ IDC_PREF_FOG, "How far the 3D view fogs out. Fog is switched on in View > Toggle > Fog." },
		{ IDC_PREF_LIGHTAUTO, "At startup, a software renderer or a slow first few lit frames (under ~16 fps) switch Live Lighting off, with a note in the console. F5 turns it back on." },
		{ IDC_PREF_ENHANCED, "Shows the light preview, shadows and contrast below in the 3D view. Off gives the plain viewport lighting. It always starts off when the editor opens; turn it on here or with F5. Same as the toolbar button in the Toggle Band and View > Toggle > Live Lighting." },
		{ IDC_PREF_QBLEND, ".LIT Preview (the compiled lightmaps) against Live Lighting. 0% shows the lightmaps only, 100% Live Lighting only, in between mixes them. Faces edited since the compile always use Live Lighting when it is on." },
		{ IDC_PREF_SKYAMB, "Extra flat light from the map's _sunlight, _sunlight2 and _minlight keys. 30% is the normal amount." },
		{ IDC_PREF_CONTRAST, "Darkens the areas no light reaches. Only available while Light Preview is on." },
		{ IDC_PREF_LIGHT, "Preview lighting from light entities in the 3D view. Off turns it off." },
		{ IDC_PREF_TOOLALPHA, "How solid clip, hint, trigger and skip brushes look in the 3D view, textured and Gray Box. Water, slime and lava are not affected." },
		{ IDC_PREF_SHADE, "How strongly faces are shaded by direction in the 3D view." },
		{ IDC_SLIDER_GAMMA, "Left is lighter. Applies to the textures right away." },
		{ IDC_SLIDER_BRIGHTNESS, "Texture brightness. Applies to the textures right away." },
		{ IDC_CHECK_NOSTIPPLE, "Draws selection outlines dotted." },
		{ IDC_CHECK_RADIANTLIGHTS, "Draws light entities as Radiant-style diamonds." },
		{ IDC_PREF_TBPOS, "Which side of the window the toolbar is on." },
		{ IDC_PREF_TBALIGN, "Where the toolbar's buttons sit along that side." },
		{ IDC_PREF_GHOSTANIM, "Target links in the 3D view show dots flowing toward the target, and ghosts pulse. Off: still, flat lines and rings (a little lighter on a weak GPU)." },
		{ IDC_PREF_ACTIVEFRAME, "A thin orange frame round the 3D or 2D view you last clicked in." },
		{ IDC_PREF_PANELSDOCKED, "On: Entity, Surface, Textures and Layers are panes of the layout. Off: they float together as tabs of one window; opening any of them opens it, closing the tab that shows closes it." },
		{ IDC_CHECK_KEEPLIGHTMODELS, "When Lights are hidden by the View filter, the lights that have a 3D model keep showing it (no diamonds or boxes)." },
	});
}

static void Pref_LayoutProject(HWND p)
{
	prefLayout_t L(p);
	const int x = L.ctrlX;
	L.Heading("Project");
	L.Label("Current Project");
	L.Place(IDC_COMBO_PROJECT, x, 220);
	SetDlgItemTextA(p, IDC_BUTTON_NEWPROJ, "Add Mod...");
	L.Place(IDC_BUTTON_NEWPROJ, x + 228, 80, 26);
	L.Place(IDC_BUTTON_DELPROJ, x + 486, 80, 26);
	{	// "+ Custom" sits between them: a plain Quake profile with the details open
		HWND del = GetDlgItem(p, IDC_BUTTON_DELPROJ);
		HWND cust = GetDlgItem(p, IDC_BUTTON_CUSTOMPROJ);
		if (!cust)
		{
			cust = CreateWindowExA(0, "BUTTON", "+ Custom", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 0, 0, 80, 26, p,
				(HMENU)(INT_PTR)IDC_BUTTON_CUSTOMPROJ, g_qeglobals.d_hInstance, NULL);
			SendMessageA(cust, WM_SETFONT, SendMessageA(del, WM_GETFONT, 0, 0), FALSE);
			Theme::DarkChild(cust, 0);	// dark like its neighbours
		}
		RECT r;
		GetWindowRect(GetDlgItem(p, IDC_BUTTON_NEWPROJ), &r);
		POINT tl = { r.left, r.top };
		ScreenToClient(p, &tl);
		SetWindowPos(cust, NULL, tl.x + 86, tl.y, 80, r.bottom - r.top, SWP_NOZORDER);
		HWND ren = GetDlgItem(p, IDC_BUTTON_RENAMEPROJ);
		if (!ren)
		{
			ren = CreateWindowExA(0, "BUTTON", "Rename", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 0, 0, 80, 26, p,
				(HMENU)(INT_PTR)IDC_BUTTON_RENAMEPROJ, g_qeglobals.d_hInstance, NULL);
			SendMessageA(ren, WM_SETFONT, SendMessageA(del, WM_GETFONT, 0, 0), FALSE);
			Theme::DarkChild(ren, 0);
		}
		SetWindowPos(ren, NULL, tl.x + 172, tl.y, 80, r.bottom - r.top, SWP_NOZORDER);
	}
	L.Next();
	L.Check(IDC_CHECK_EXTTARGETS);

	L.Heading("Paths");
	L.PathRow("Game Basepath", IDC_EDIT_GAMEBASEPATH, IDC_BUTTON_GAMEBASEPATH);
	L.PathRow("Maps Directory", IDC_EDIT_MAPSDIRECTORY, IDC_BUTTON_MAPSDIRECTORY);
	L.PathRow("Autosave Map", IDC_EDIT_AUTOSAVEMAP, IDC_BUTTON_AUTOSAVEMAP);
	L.PathRow("Entity Definitions", IDC_EDIT_ENTITYFILES, IDC_BUTTON_ENTITYFILES);
	L.PathRow("Wad Directory", IDC_EDIT_TEXTUREDIRECTORY, IDC_BUTTON_TEXTUREDIRECTORY);
	L.PathRow("Default Wads", IDC_EDIT_DEFAULTWADS, IDC_BUTTON_DEFAULTWADS);
	ShowWindow(GetDlgItem(p, IDC_EDIT_PALETTEFILE), SW_HIDE);	// the palette picker is gone from Prefs (the project keeps its value)
	ShowWindow(GetDlgItem(p, IDC_BUTTON_PALETTEFILE), SW_HIDE);
	// compile settings: the same values as File > Build Settings
	{
		L.Heading("Build");
		auto mk = [&](const char *cls, DWORD style, DWORD ex, int id, const char *text) {
			HWND c = CreateWindowExA(ex, cls, text, WS_CHILD | WS_VISIBLE | WS_TABSTOP | style, 0, 0, 10, 10, p, (HMENU)(INT_PTR)id, g_qeglobals.d_hInstance, NULL);
			SendMessage(c, WM_SETFONT, (WPARAM)Theme::UIFont(), FALSE);
			Theme::DarkChild(c, 0);
		};
		mk("EDIT", ES_AUTOHSCROLL, WS_EX_CLIENTEDGE, IDC_PB_TOOLS, "");
		mk("BUTTON", BS_PUSHBUTTON, 0, IDC_PB_TOOLS_BTN, "...");
		mk("EDIT", ES_AUTOHSCROLL, WS_EX_CLIENTEDGE, IDC_PB_GAME, "");
		mk("BUTTON", BS_PUSHBUTTON, 0, IDC_PB_GAME_BTN, "...");
		mk("EDIT", ES_AUTOHSCROLL, WS_EX_CLIENTEDGE, IDC_PB_QBSP, "");
		mk("EDIT", ES_AUTOHSCROLL, WS_EX_CLIENTEDGE, IDC_PB_LIGHT, "");
		mk("BUTTON", BS_PUSHBUTTON, 0, IDC_PB_SETTINGS, "Build Settings...");
		L.PathRow("Tools Folder", IDC_PB_TOOLS, IDC_PB_TOOLS_BTN);
		L.PathRow("Game Executable", IDC_PB_GAME, IDC_PB_GAME_BTN);
		L.Label(".LIT Preview qbsp");
		L.Place(IDC_PB_QBSP, x, 440);
		L.Next();
		L.Label(".LIT Preview light");
		L.Place(IDC_PB_LIGHT, x, 440);
		L.Next();
		L.Place(IDC_PB_SETTINGS, x, 170, 26);
		L.Next();
		Build::Load();
		SetDlgItemTextA(p, IDC_PB_TOOLS, Build::settings.tools.c_str());
		SetDlgItemTextA(p, IDC_PB_GAME, Build::settings.game.c_str());
		SetDlgItemTextA(p, IDC_PB_QBSP, Build::settings.quickQbsp.c_str());
		SetDlgItemTextA(p, IDC_PB_LIGHT, Build::settings.quickLight.c_str());
	}
	Pref_Tips(p, {
		{ IDC_PB_TOOLS, "The folder with qbsp.exe, vis.exe and light.exe (ericw-tools). Same as Tools in File > Build > Build Settings." },
		{ IDC_PB_GAME, "The game that File > Build > Build and Run starts." },
		{ IDC_PB_QBSP, "Extra options for qbsp when File > Build > .LIT Preview compiles (no vis is run)." },
		{ IDC_PB_LIGHT, "Options for light when File > Build > .LIT Preview compiles. Keep -lit to get coloured lightmaps." },
		{ IDC_PB_SETTINGS, "Profiles and the full qbsp / vis / light command lines." },
		{ IDC_EDIT_GAMEBASEPATH, "$QUAKE is the Quake Path from the Editor tab. $SGE is the folder SlipgateEd runs from." },
		{ IDC_EDIT_MAPSDIRECTORY, "$QUAKE is the Quake Path from the Editor tab. $SGE is the folder SlipgateEd runs from." },
		{ IDC_EDIT_ENTITYFILES, "Takes .fgd files. Use wildcards (*.fgd) or ; between files for several, the first one winning. $QUAKE is the Quake Path, $SGE the folder SlipgateEd runs from." },
		{ IDC_EDIT_DEFAULTWADS, "Leave blank for none." },
	});
}

static void Pref_LayoutColors(HWND p)
{
	prefLayout_t L(p);
	RECT pr;
	GetClientRect(p, &pr);
	const int pageW = pr.right > 0 ? (int)pr.right : PREF_W;

	// presets row, centered: label | dropdown | Delete | Save as Preset
	const int lblW = 60, comboW = 220, delW = 80, saveW = 130, g1 = 8, g2 = 6;
	const int rowW = lblW + g1 + comboW + g2 + delW + g2 + saveW;
	const int px = (pageW - rowW) / 2;
	L.Heading("Presets", px);
	L.Static(IDC_PREF_LABEL, "Preset", px, L.y, lblW, L.rowH, SS_RIGHT | SS_CENTERIMAGE);
	int cx = px + lblW + g1;
	L.Place(IDC_COMBO_COLOR, cx, comboW);
	L.Place(IDC_BUTTON_COLORDELETE, cx + comboW + g2, delW, 26);
	L.Place(IDC_BUTTON_COLORSAVE, cx + comboW + g2 + delW + g2, saveW, 26);
	L.Next(40);

	// three equal columns centered as a block, filled from the table (ColorTable.h)
	const int colW = 190, colGap = 30, cols = 3;
	const int x0 = (pageW - (cols * colW + (cols - 1) * colGap)) / 2;
	auto cxOf = [&](int c) { return x0 + c * (colW + colGap); };
	const int top = L.y;

	const std::vector<colorDef_t> &defs = ColorDefs();
	for (int col = 0; col < cols; col++)
	{
		L.y = top;
		const char *section = "";
		for (int i = 0; i < (int)defs.size() && i < cfgColorCount; i++)
		{
			if (defs[i].col != col)
				continue;
			if (strcmp(section, defs[i].section))
			{
				section = defs[i].section;
				L.Heading(section, cxOf(col) + 8, colW - 8);
			}
			L.Swatch(IDC_COLORSW0 + i, defs[i].label, cxOf(col), colW);
			if (!strcmp(defs[i].key, "grayEdge"))
			{	// the on/off for the outline, at the end of its row
				HWND chk = CreateWindowExA(0, "BUTTON", "On", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
					cxOf(col) + colW - 48, L.y - 28 + 3, 48, 22, p, (HMENU)(INT_PTR)IDC_CHECK_GRAYEDGES, g_qeglobals.d_hInstance, NULL);
				SendMessage(chk, WM_SETFONT, (WPARAM)Theme::UIFont(), FALSE);
				Theme::DarkChild(chk, 0);
				SendMessage(chk, BM_SETCHECK, g_cfgUI.GrayEdges ? BST_CHECKED : BST_UNCHECKED, 0);
			}
		}
	}
}

// the dialog itself: size, tab strip and footer buttons
static void Pref_LayoutFrame(HWND dlg)
{
	g_prefH = PREF_H;	// laid out full height, then Pref_FitHeight trims it once the pages exist
	RECT wr = { 0, 0, PREF_W, g_prefH };
	AdjustWindowRectEx(&wr, GetWindowLong(dlg, GWL_STYLE), FALSE, GetWindowLong(dlg, GWL_EXSTYLE));
	int w = wr.right - wr.left, h = wr.bottom - wr.top;
	RECT around;
	HWND owner = GetWindow(dlg, GW_OWNER);
	MONITORINFO mi = { sizeof(mi) };
	GetMonitorInfo(MonitorFromWindow(owner ? owner : dlg, MONITOR_DEFAULTTOPRIMARY), &mi);
	around = mi.rcWork;
	if (owner && IsWindowVisible(owner) && !IsIconic(owner))
		GetWindowRect(owner, &around);
	int x = (around.left + around.right - w) / 2, y = (around.top + around.bottom - h) / 2;
	x = max(mi.rcWork.left, min(x, mi.rcWork.right - w));
	y = max(mi.rcWork.top, min(y, mi.rcWork.bottom - h));
	SetWindowPos(dlg, NULL, x, y, w, h, SWP_NOZORDER | SWP_NOACTIVATE);

	// the old frame and page list give way to the tab strip
	for (HWND c = GetWindow(dlg, GW_CHILD); c; )
	{
		HWND next = GetWindow(c, GW_HWNDNEXT);
		int id = GetDlgCtrlID(c);
		if (id == -1 || id == 0xFFFF)
			DestroyWindow(c);
		c = next;
	}
	ShowWindow(GetDlgItem(dlg, IDC_CONFIG_LIST), SW_HIDE);

	// footer: Restore Defaults on the left, OK / Cancel / Apply on the right
	const int bw = 88, bh = 28, gap = 8, by = g_prefH - PREF_FOOTER_H + (PREF_FOOTER_H - bh) / 2;
	HWND close = GetDlgItem(dlg, IDCLOSE);
	SetWindowLongPtr(close, GWLP_ID, IDCANCEL);
	SetWindowTextA(close, "Cancel");
	HWND ok = CreateWindowExA(0, "BUTTON", "OK", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
		0, 0, 0, 0, dlg, (HMENU)IDOK, g_qeglobals.d_hInstance, NULL);
	HWND defaults = CreateWindowExA(0, "BUTTON", "Restore Defaults", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
		0, 0, 0, 0, dlg, (HMENU)IDC_PREF_DEFAULTS, g_qeglobals.d_hInstance, NULL);
	Theme::DarkChild(ok, 0);
	Theme::DarkChild(defaults, 0);
	HWND apply = GetDlgItem(dlg, IDAPPLY);
	SetWindowPos(apply, NULL, PREF_W - 16 - bw, by, bw, bh, SWP_NOZORDER);
	SetWindowPos(close, NULL, PREF_W - 16 - 2 * bw - gap, by, bw, bh, SWP_NOZORDER);
	SetWindowPos(ok, NULL, PREF_W - 16 - 3 * bw - 2 * gap, by, bw, bh, SWP_NOZORDER);
	SetWindowPos(defaults, NULL, 16, by, 136, bh, SWP_NOZORDER);
	// tab order follows the footer from left to right
	SetWindowPos(defaults, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
	SetWindowPos(ok, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
	SetWindowPos(close, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
	SetWindowPos(apply, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
	EnumChildWindows(dlg, Pref_SetFontProc, 0);
	SendMessage(dlg, DM_SETDEFID, IDOK, 0);

	// tab strip
	HDC dc = GetDC(dlg);
	HGDIOBJ old = SelectObject(dc, Theme::UIFont());
	int tx = 8;
	for (int o = 0; o < PREF_PAGES; o++)
	{
		const int i = prefTabOrder[o];
		SIZE sz;
		GetTextExtentPoint32A(dc, prefTabNames[i], (int)strlen(prefTabNames[i]), &sz);
		int tw = 10 + 16 + 6 + sz.cx + 14;
		SetRect(&prefTabRects[i], tx, 6, tx + tw, PREF_TABS_H);	// the dark strip shows above and between them
		tx += tw + 4;
	}
	SelectObject(dc, old);
	ReleaseDC(dlg, dc);
	prefTabHot = -1;
}

// the UI page as two tabs: Rendering = the part above g_uiSplitY, Display = the part below, moved up to the top
static void Pref_UISplit(bool display)
{
	struct item { HWND h; RECT r; };
	static std::vector<item> items;
	static HWND owner = NULL;
	if (!hwndCfgUI || g_uiSplitY < 0)
		return;
	if (owner != hwndCfgUI)
	{	// the layout as built, once per dialog
		owner = hwndCfgUI;
		items.clear();
		for (HWND c = GetWindow(hwndCfgUI, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT))
		{
			if (!(GetWindowLong(c, GWL_STYLE) & WS_VISIBLE))
				continue;
			RECT r;
			GetWindowRect(c, &r);
			MapWindowPoints(NULL, hwndCfgUI, (POINT*)&r, 2);
			items.push_back({ c, r });
		}
	}
	int top = INT_MAX;
	for (const item &it : items)
		top = min(top, (int)it.r.top);
	const int shift = g_uiSplitY + 12 - top;	// the Display heading lands where Rendering's is
	for (const item &it : items)
	{
		const bool lower = it.r.top >= g_uiSplitY;
		if (lower == display)
		{
			SetWindowPos(it.h, NULL, it.r.left, it.r.top - (display ? shift : 0), 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
			ShowWindow(it.h, SW_SHOW);
		}
		else
			ShowWindow(it.h, SW_HIDE);
	}
	InvalidateRect(hwndCfgUI, NULL, TRUE);
}

static void Pref_PlacePage(HWND page)
{
	SetWindowPos(page, HWND_TOP, 0, PREF_TABS_H + 1, PREF_W, g_prefH - PREF_TABS_H - PREF_FOOTER_H - 1,
		SWP_NOACTIVATE | SWP_NOCOPYBITS | SWP_NOZORDER);
}

static RECT Pref_KeysRect()
{
	return { 0, PREF_TABS_H + 1, PREF_W, g_prefH - PREF_FOOTER_H };
}

// the Performance combo shows the level the controls below match, or Custom
static Perf::values_t Pref_PerfFromWnd()
{
	auto checked = [](int id) { return SendDlgItemMessage(hwndCfgUI, id, BM_GETCHECK, 0, 0) == BST_CHECKED; };
	Perf::values_t v;
	v.enhanced = checked(IDC_PREF_ENHANCED);
	v.shadows = min(max(0, (int)SendDlgItemMessage(hwndCfgUI, IDC_PREF_SHADOWS, CB_GETCURSEL, 0, 0)), 2);
	int m = (int)SendDlgItemMessage(hwndCfgUI, IDC_PREF_MSAA, CB_GETCURSEL, 0, 0);
	v.msaa = m <= 0 ? 0 : 1 << m;
	v.aniso = 1 << (int)SendDlgItemMessage(hwndCfgUI, IDC_PREF_ANISO, TBM_GETPOS, 0, 0);
	v.ghostAnim = checked(IDC_PREF_GHOSTANIM);
	v.autoOff = checked(IDC_PREF_LIGHTAUTO);
	v.animTex = checked(IDC_PREF_ANIMTEX);
	v.animModels = checked(IDC_PREF_ANIMMODELS);
	v.boxes = checked(IDC_PREF_BOXES);
	return v;
}

static void Pref_UpdatePerfCombo()
{
	if (!hwndCfgUI || !GetDlgItem(hwndCfgUI, IDC_PREF_PERF))
		return;
	int level = Perf::Match(Pref_PerfFromWnd());
	SendDlgItemMessage(hwndCfgUI, IDC_PREF_PERF, CB_SETCURSEL, level < 0 ? 3 : level, 0);
}

// a level was picked: set its controls (applied with Apply or OK, like the rest of the page)
static void Pref_PerfPicked()
{
	int level = (int)SendDlgItemMessage(hwndCfgUI, IDC_PREF_PERF, CB_GETCURSEL, 0, 0);
	if (level < Perf::Low || level > Perf::High)
		return;	// Custom: nothing to set
	const Perf::values_t v = Perf::Values(level);
	auto check = [](int id, bool on) { SendDlgItemMessage(hwndCfgUI, id, BM_SETCHECK, on ? BST_CHECKED : BST_UNCHECKED, 0); };
	check(IDC_PREF_ENHANCED, v.enhanced != 0);
	if (v.enhanced && SendDlgItemMessage(hwndCfgUI, IDC_PREF_LIGHT, TBM_GETPOS, 0, 0) <= 0)
		SendDlgItemMessage(hwndCfgUI, IDC_PREF_LIGHT, TBM_SETPOS, TRUE, 5);	// the preview was Off: the lighting would show nothing
	SendDlgItemMessage(hwndCfgUI, IDC_PREF_SHADOWS, CB_SETCURSEL, v.shadows, 0);
	SendDlgItemMessage(hwndCfgUI, IDC_PREF_MSAA, CB_SETCURSEL, v.msaa >= 8 ? 3 : v.msaa >= 4 ? 2 : v.msaa >= 2 ? 1 : 0, 0);
	SendDlgItemMessage(hwndCfgUI, IDC_PREF_ANISO, TBM_SETPOS, TRUE, Pref_AnisoPos(v.aniso));
	check(IDC_PREF_GHOSTANIM, v.ghostAnim != 0);
	check(IDC_PREF_LIGHTAUTO, v.autoOff != 0);
	check(IDC_PREF_ANIMTEX, v.animTex);
	check(IDC_PREF_ANIMMODELS, v.animModels);
	check(IDC_PREF_BOXES, v.boxes);
}

static void Pref_UpdateSliderValues()
{
	char sz[16];
	sprintf(sz, "%.1f", SendDlgItemMessage(hwndCfgUI, IDC_SLIDER_GAMMA, TBM_GETPOS, 0, 0) * 0.1f);
	SetDlgItemTextA(hwndCfgUI, IDC_PREF_GAMMAVAL, sz);
	sprintf(sz, "%.1f", SendDlgItemMessage(hwndCfgUI, IDC_SLIDER_BRIGHTNESS, TBM_GETPOS, 0, 0) * 0.1f);
	SetDlgItemTextA(hwndCfgUI, IDC_PREF_BRIGHTVAL, sz);
	InvalidateRect(GetDlgItem(hwndCfgUI, IDC_SLIDER_GAMMA), NULL, FALSE);
	InvalidateRect(GetDlgItem(hwndCfgUI, IDC_SLIDER_BRIGHTNESS), NULL, FALSE);

	// anisotropic filtering, where the card has it and the filter uses it
	bool aniso = GLEW_EXT_texture_filter_anisotropic != 0;
	int choice = (int)SendDlgItemMessage(hwndCfgUI, IDC_COMBO_RENDERMODE, CB_GETCURSEL, 0, 0);
	bool used = choice < 0 || choice >= PREF_FILTERS || prefFilters[choice].aniso;
	EnableWindow(GetDlgItem(hwndCfgUI, IDC_PREF_ANISO), aniso && used);
	int pos = (int)SendDlgItemMessage(hwndCfgUI, IDC_PREF_ANISO, TBM_GETPOS, 0, 0);
	if (!aniso)
		strcpy(sz, "n/a");
	else if (!used)
		strcpy(sz, "-");
	else if (pos <= 0)
		strcpy(sz, "Off");
	else
		sprintf(sz, "%dx", 1 << pos);
	SetDlgItemTextA(hwndCfgUI, IDC_PREF_ANISOVAL, sz);
	InvalidateRect(GetDlgItem(hwndCfgUI, IDC_PREF_ANISO), NULL, FALSE);

	sprintf(sz, "%d\xB0", (int)SendDlgItemMessage(hwndCfgUI, IDC_PREF_FOV, TBM_GETPOS, 0, 0) * 5);
	SetDlgItemTextA(hwndCfgUI, IDC_PREF_FOVVAL, sz);
	InvalidateRect(GetDlgItem(hwndCfgUI, IDC_PREF_FOV), NULL, FALSE);

	sprintf(sz, "%d%%", (int)SendDlgItemMessage(hwndCfgUI, IDC_PREF_SHADE, TBM_GETPOS, 0, 0) * 10);
	SetDlgItemTextA(hwndCfgUI, IDC_PREF_SHADEVAL, sz);
	InvalidateRect(GetDlgItem(hwndCfgUI, IDC_PREF_SHADE), NULL, FALSE);

	sprintf(sz, "%d", (int)SendDlgItemMessage(hwndCfgUI, IDC_PREF_FOG, TBM_GETPOS, 0, 0) * 512);
	SetDlgItemTextA(hwndCfgUI, IDC_PREF_FOGVAL, sz);
	InvalidateRect(GetDlgItem(hwndCfgUI, IDC_PREF_FOG), NULL, FALSE);
	int light = (int)SendDlgItemMessage(hwndCfgUI, IDC_PREF_LIGHT, TBM_GETPOS, 0, 0) * 10;
	if (light > 0)
		sprintf(sz, "%d%%", light);
	else
		strcpy(sz, "Off");
	SetDlgItemTextA(hwndCfgUI, IDC_PREF_LIGHTVAL, sz);
	InvalidateRect(GetDlgItem(hwndCfgUI, IDC_PREF_LIGHT), NULL, FALSE);


	const bool enhanced = SendDlgItemMessage(hwndCfgUI, IDC_PREF_ENHANCED, BM_GETCHECK, 0, 0) == BST_CHECKED;
	EnableWindow(GetDlgItem(hwndCfgUI, IDC_PREF_SHADE), enhanced);
	EnableWindow(GetDlgItem(hwndCfgUI, IDC_PREF_SKYAMB), enhanced);
	sprintf(sz, "%d%%", (int)SendDlgItemMessage(hwndCfgUI, IDC_PREF_SKYAMB, TBM_GETPOS, 0, 0) * 10);
	SetDlgItemTextA(hwndCfgUI, IDC_PREF_SKYAMBVAL, sz);
	InvalidateRect(GetDlgItem(hwndCfgUI, IDC_PREF_SKYAMB), NULL, FALSE);
	sprintf(sz, "%d%%", (int)SendDlgItemMessage(hwndCfgUI, IDC_PREF_TOOLALPHA, TBM_GETPOS, 0, 0) * 10);
	SetDlgItemTextA(hwndCfgUI, IDC_PREF_TOOLALPHAVAL, sz);
	InvalidateRect(GetDlgItem(hwndCfgUI, IDC_PREF_TOOLALPHA), NULL, FALSE);
	sprintf(sz, "%d%%", (int)SendDlgItemMessage(hwndCfgUI, IDC_PREF_QBLEND, TBM_GETPOS, 0, 0) * 10);
	SetDlgItemTextA(hwndCfgUI, IDC_PREF_QBLENDVAL, sz);
	InvalidateRect(GetDlgItem(hwndCfgUI, IDC_PREF_QBLEND), NULL, FALSE);
	EnableWindow(GetDlgItem(hwndCfgUI, IDC_PREF_LIGHT), enhanced);	// all of these only count while Enhanced 3D Lighting is on
	EnableWindow(GetDlgItem(hwndCfgUI, IDC_PREF_SHADOWS), enhanced);
	{	// contrast belongs to the light preview: greyed while that is off
		HWND cs = GetDlgItem(hwndCfgUI, IDC_PREF_CONTRAST);
		EnableWindow(cs, enhanced && light > 0);
		int con = (int)SendMessage(cs, TBM_GETPOS, 0, 0) * 10;
		if (light > 0 && con > 0)
			sprintf(sz, "%d%%", con);
		else
			strcpy(sz, light > 0 ? "Off" : "");
		SetDlgItemTextA(hwndCfgUI, IDC_PREF_CONTRASTVAL, sz);
		InvalidateRect(cs, NULL, FALSE);
	}
	Pref_UpdatePerfCombo();
}

/*
=====================================================================

	MAIN WINDOW

=====================================================================
*/

/*
============
WndCfg_ListSel
============
*/
void WndCfg_ListSel(int idx)
{
	if (idx >= 0 && idx < PREF_PAGES && idx != prefPage)
	{
		prefPage = idx;
		Pref_InvalidateTabs();
	}
	SendDlgItemMessage(hwndCfg, IDC_CONFIG_LIST, LB_SETCURSEL, idx, 0);
	ShowWindow(GetDlgItem(hwndCfg, IDC_PREF_DEFAULTS), idx == 2 ? SW_HIDE : SW_SHOW);	// projects have no defaults

	ShowWindow(hwndCfgEditor, SW_HIDE);
	ShowWindow(hwndCfgProject, SW_HIDE);
	ShowWindow(hwndCfgColor, SW_HIDE);
	ShowWindow(hwndCfgUI, SW_HIDE);
	KeysPanel::Show(idx == 5);

	switch (idx)
	{
	case 0:
		ShowWindow(hwndCfgEditor, SW_SHOWNORMAL);
		UpdateWindow(hwndCfgEditor);
		break;
	case 1:
	case 4:
		Pref_UISplit(idx == 4);
		ShowWindow(hwndCfgUI, SW_SHOWNORMAL);
		UpdateWindow(hwndCfgUI);
		break;
	case 2:
		ShowWindow(hwndCfgProject, SW_SHOWNORMAL);
		UpdateWindow(hwndCfgProject);
		break;
	case 3:
		ShowWindow(hwndCfgColor, SW_SHOWNORMAL);
		UpdateWindow(hwndCfgColor);
		break;
	}
}

void WndCfg_ListSel(HWND hwndDlg)
{
	HWND	hwndList;
	int		iIndex;
	hwndList = GetDlgItem(hwndDlg, IDC_CONFIG_LIST);
	iIndex = SendMessage(hwndList, LB_GETCURSEL, 0, 0);
	if (iIndex != LB_ERR)
		WndCfg_ListSel(iIndex);
}

/*
============
WndCfg_ConfigToWnd
============
*/
void WndCfg_EditorToWnd(const qecfgEditor_t &ed)
{
	char sz[128];
	SetDialogText(hwndCfgEditor, IDC_EDIT_GAMEPATH, ed.QuakePath);

	sprintf(sz, "%d", (int)ed.UndoLevels);
	SetDlgItemText(hwndCfgEditor, IDC_EDIT_UNDOLEVELS, sz);

	SetDialogInt(hwndCfgEditor, IDC_EDIT_MOUSESPEED, ed.MouseSpeed);
	SendDlgItemMessage(hwndCfgEditor, IDC_PREF_TURN, TBM_SETPOS, TRUE, min(max(1, (int)lroundf(ed.MouseSpeed / 10.0f)), 40));
	SendDlgItemMessage(hwndCfgEditor, IDC_PREF_CAMSPEED, TBM_SETPOS, TRUE, Pref_CamSpeedPos(ed.CameraSpeed));
	SendDlgItemMessage(hwndCfgEditor, IDC_PREF_NAMEDIST, TBM_SETPOS, TRUE, min(max(1, (ed.NameDist + 128) / 256), 16));
	Pref_UpdateCameraValues();

	SendDlgItemMessage(hwndCfgEditor, IDC_CHECK_AUTOSAVE, BM_SETCHECK, (ed.Autosave ? BST_CHECKED : BST_UNCHECKED), 0);
	sprintf(sz, "%d", (int)ed.AutosaveTime);
	SetDlgItemText(hwndCfgEditor, IDC_EDIT_AUTOSAVE, sz);
	SendDlgItemMessage(hwndCfgEditor, IDC_PREF_BACKUPS, CB_SETCURSEL, min(max(0, (int)ed.BackupCount), 9), 0);

	// TexProjectionMode is in the surface dlg

	SendDlgItemMessage(hwndCfgEditor, IDC_CHECK_LOGCONSOLE, BM_SETCHECK, (ed.LogConsole ? BST_CHECKED : BST_UNCHECKED), 0);
	SendDlgItemMessage(hwndCfgEditor, IDC_CHECK_VFEEXCLUSIVE, BM_SETCHECK, (ed.VFEModesExclusive ? BST_CHECKED : BST_UNCHECKED), 0);
	SendDlgItemMessage(hwndCfgEditor, IDC_PREF_CLONEMOUSE, BM_SETCHECK, (ed.CloneToMouse ? BST_CHECKED : BST_UNCHECKED), 0);
	SendDlgItemMessage(hwndCfgEditor, IDC_PREF_XFORMBOX, BM_SETCHECK, (ed.TransformBox2D ? BST_CHECKED : BST_UNCHECKED), 0);
	SendDlgItemMessage(hwndCfgEditor, IDC_PREF_EXTRUDEGROUP, BM_SETCHECK, (ed.ExtrudeGroup ? BST_CHECKED : BST_UNCHECKED), 0);
	SendDlgItemMessage(hwndCfgEditor, IDC_PREF_GIZMOS, BM_SETCHECK, (ed.TransformGizmos ? BST_CHECKED : BST_UNCHECKED), 0);
	SendDlgItemMessage(hwndCfgEditor, IDC_PREF_NEWFORMAT, CB_SETCURSEL, ed.NewMapValve ? 1 : 0, 0);
	SendDlgItemMessage(hwndCfgEditor, IDC_PREF_CLONEDIST, CB_SETCURSEL, ed.CloneDist <= 0 ? 0 : ed.CloneDist <= 16 ? 1 : ed.CloneDist >= 64 ? 3 : 2, 0);
	SendDlgItemMessage(hwndCfgEditor, IDC_CHECK_BRUSHPRECISION, BM_SETCHECK, (ed.BrushPrecision ? BST_CHECKED : BST_UNCHECKED), 0);
	SendDlgItemMessage(hwndCfgEditor, IDC_CHECK_LOADLASTMAP, BM_SETCHECK, (ed.LoadLastMap ? BST_CHECKED : BST_UNCHECKED), 0);

	sprintf(sz, "%d", ed.MapSize);
	SendDlgItemMessage(hwndCfgEditor, IDC_COMBO_MAPSIZE, CB_SELECTSTRING, (WPARAM)-1, (LPARAM)sz);
}

// the align names follow the side the toolbar is on: it runs down the left and right ones
static void Pref_FillToolbarAlign(int align)
{
	const int pos = (int)SendDlgItemMessage(hwndCfgUI, IDC_PREF_TBPOS, CB_GETCURSEL, 0, 0);
	const bool vertical = pos == TOOLBAR_LEFT || pos == TOOLBAR_RIGHT;
	SendDlgItemMessage(hwndCfgUI, IDC_PREF_TBALIGN, CB_RESETCONTENT, 0, 0);
	for (const char *s : { vertical ? "Top" : "Left", "Center", vertical ? "Bottom" : "Right" })
		SendDlgItemMessageA(hwndCfgUI, IDC_PREF_TBALIGN, CB_ADDSTRING, 0, (LPARAM)s);
	SendDlgItemMessage(hwndCfgUI, IDC_PREF_TBALIGN, CB_SETCURSEL, min(max(0, align), 2), 0);
}

void WndCfg_UIToWnd(const qecfgUI_t &ui)
{
	SendDlgItemMessage(hwndCfgUI, IDC_CHECK_NOSTIPPLE, BM_SETCHECK, (ui.Stipple ? BST_CHECKED : BST_UNCHECKED), 0);
	SendDlgItemMessage(hwndCfgUI, IDC_CHECK_RADIANTLIGHTS, BM_SETCHECK, (ui.RadiantLights ? BST_CHECKED : BST_UNCHECKED), 0);
	SendDlgItemMessage(hwndCfgUI, IDC_CHECK_KEEPLIGHTMODELS, BM_SETCHECK, (ui.KeepLightModels ? BST_CHECKED : BST_UNCHECKED), 0);
	SendDlgItemMessage(hwndCfgUI, IDC_PREF_TBPOS, CB_SETCURSEL, min(max(0, ui.ToolbarPos), 3), 0);
	Pref_FillToolbarAlign(ui.ToolbarAlign);
	{	// the list comes from the player model itself, so a mod's own model works too
		extern std::vector<std::string> Brush_PlayerAnimNames();
		SendDlgItemMessage(hwndCfgUI, IDC_PREF_PLAYERANIM, CB_RESETCONTENT, 0, 0);
		SendDlgItemMessage(hwndCfgUI, IDC_PREF_PLAYERANIM, CB_ADDSTRING, 0, (LPARAM)"None");
		std::vector<std::string> names = Brush_PlayerAnimNames();
		if (names.empty())
			names = { "axrun", "rockrun", "stand" };
		for (const std::string &n : names)
			SendDlgItemMessage(hwndCfgUI, IDC_PREF_PLAYERANIM, CB_ADDSTRING, 0, (LPARAM)n.c_str());
		int sel = (ui.PlayerAnim.empty() || ui.PlayerAnim == "none") ? 0 : (int)SendDlgItemMessage(hwndCfgUI, IDC_PREF_PLAYERANIM, CB_FINDSTRINGEXACT, (WPARAM)-1, (LPARAM)ui.PlayerAnim.c_str());
		SendDlgItemMessage(hwndCfgUI, IDC_PREF_PLAYERANIM, CB_SETCURSEL, sel < 0 ? 0 : sel, 0);
	}
	SendDlgItemMessage(hwndCfgUI, IDC_PREF_ACTIVEFRAME, BM_SETCHECK, ui.ActiveViewFrame ? BST_CHECKED : BST_UNCHECKED, 0);
	SendDlgItemMessage(hwndCfgUI, IDC_PREF_PANELSDOCKED, BM_SETCHECK, ui.PanelsDocked ? BST_CHECKED : BST_UNCHECKED, 0);
	SendDlgItemMessage(hwndCfgColor, IDC_CHECK_GRAYEDGES, BM_SETCHECK, (ui.GrayEdges ? BST_CHECKED : BST_UNCHECKED), 0);
	SendDlgItemMessage(hwndCfgUI, IDC_COMBO_RENDERMODE, CB_SETCURSEL, Pref_FilterChoice(ui.TextureMode), 0);
	SendDlgItemMessage(hwndCfgUI, IDC_PREF_ANISO, TBM_SETPOS, TRUE, Pref_AnisoPos(ui.Anisotropy));
	SendDlgItemMessage(hwndCfgUI, IDC_PREF_FOV, TBM_SETPOS, TRUE, min(max(12, (ui.FieldOfView + 2) / 5), 24));
	SendDlgItemMessage(hwndCfgUI, IDC_PREF_SHADE, TBM_SETPOS, TRUE, min(max(0, (ui.ShadeStrength + 5) / 10), 10));
	SendDlgItemMessage(hwndCfgUI, IDC_PREF_FOG, TBM_SETPOS, TRUE, min(max(1, (ui.FogDist + 256) / 512), 16));
	SendDlgItemMessage(hwndCfgUI, IDC_PREF_LIGHT, TBM_SETPOS, TRUE, min(max(0, (ui.LightPreview + 5) / 10), 10));
	SendDlgItemMessage(hwndCfgUI, IDC_PREF_SHADOWS, CB_SETCURSEL, min(max(0, ui.LightShadows), 2), 0);
	SendDlgItemMessage(hwndCfgUI, IDC_PREF_ENHANCED, BM_SETCHECK, ui.EnhancedLighting ? BST_CHECKED : BST_UNCHECKED, 0);
	SendDlgItemMessage(hwndCfgUI, IDC_PREF_GHOSTANIM, BM_SETCHECK, ui.GhostAnim ? BST_CHECKED : BST_UNCHECKED, 0);
	SendDlgItemMessage(hwndCfgUI, IDC_PREF_SELOUTLINE, BM_SETCHECK, ui.SelOutline ? BST_CHECKED : BST_UNCHECKED, 0);
	SendDlgItemMessage(hwndCfgUI, IDC_PREF_SIZECOLORS, BM_SETCHECK, ui.SizeInfoColors ? BST_CHECKED : BST_UNCHECKED, 0);
	SendDlgItemMessage(hwndCfgUI, IDC_PREF_LIGHTAUTO, BM_SETCHECK, ui.LightAutoOff ? BST_CHECKED : BST_UNCHECKED, 0);
	SendDlgItemMessage(hwndCfgUI, IDC_PREF_ANIMTEX, BM_SETCHECK, Textures::animate ? BST_CHECKED : BST_UNCHECKED, 0);	// View > Toggle, not in the settings file
	SendDlgItemMessage(hwndCfgUI, IDC_PREF_ANIMMODELS, BM_SETCHECK, g_bAnimModels ? BST_CHECKED : BST_UNCHECKED, 0);
	SendDlgItemMessage(hwndCfgUI, IDC_PREF_BOXES, BM_SETCHECK, g_bBoxEntities ? BST_CHECKED : BST_UNCHECKED, 0);
	SendDlgItemMessage(hwndCfgUI, IDC_PREF_SKYAMB, TBM_SETPOS, TRUE, min(max(0, (ui.SkyAmbient + 5) / 10), 10));
	SendDlgItemMessage(hwndCfgUI, IDC_PREF_QBLEND, TBM_SETPOS, TRUE, min(max(0, (ui.QuickBlend + 5) / 10), 10));
	SendDlgItemMessage(hwndCfgUI, IDC_PREF_TOOLALPHA, TBM_SETPOS, TRUE, min(max(1, (ui.ToolOpacity + 5) / 10), 10));
	SendDlgItemMessage(hwndCfgUI, IDC_PREF_CONTRAST, TBM_SETPOS, TRUE, min(max(0, (ui.Contrast + 5) / 10), 10));
	SendDlgItemMessage(hwndCfgUI, IDC_PREF_MSAA, CB_SETCURSEL, ui.Antialiasing >= 8 ? 3 : ui.Antialiasing >= 4 ? 2 : ui.Antialiasing >= 2 ? 1 : 0, 0);
	SendDlgItemMessage(hwndCfgUI, IDC_SLIDER_GAMMA, TBM_SETPOS, (WPARAM)TRUE, (LPARAM)lroundf(ui.Gamma * 10));
	SendDlgItemMessage(hwndCfgUI, IDC_SLIDER_BRIGHTNESS, TBM_SETPOS, (WPARAM)TRUE, (LPARAM)lroundf(ui.Brightness * 10));
	Pref_UpdateSliderValues();
}

/*
============
WndCfg_RestoreDefaults

fills the current page with the default values; nothing is applied until Apply or OK
============
*/
void WndCfg_RestoreDefaults()
{
	switch (prefPage)
	{
	case 0:
	{
		qecfgEditor_t ed;
		Config::DefaultEditor(ed);
		ed.QuakePath = GetDialogText(hwndCfgEditor, IDC_EDIT_GAMEPATH);	// a path has no sensible default
		WndCfg_EditorToWnd(ed);
		break;
	}
	case 1:
	case 4:
	{
		qecfgUI_t ui;
		Config::DefaultUI(ui);
		WndCfg_UIToWnd(ui);
		g_prefLayout = LAYOUT_C;
		Pref_RefreshLayoutCards();
		break;
	}
	case 3:
	{
		// the standard dark preset
		int i = (int)SendDlgItemMessage(hwndCfgColor, IDC_COMBO_COLOR, CB_FINDSTRINGEXACT, (WPARAM)-1, (LPARAM)"QBE Dark");
		if (i == CB_ERR)
			i = 1;
		SendDlgItemMessage(hwndCfgColor, IDC_COMBO_COLOR, CB_SETCURSEL, i, 0);
		WndCfg_ColorComboChanged();
		InvalidateRect(hwndCfgColor, NULL, TRUE);
		break;
	}
	case 5:
		KeysPanel::RestoreDefaults();
		return;
	default:
		return;
	}
	g_needApply = true;
}

void WndCfg_ConfigToWnd()
{
	WndCfg_EditorToWnd(g_cfgEditor);
	WndCfg_UIToWnd(g_cfgUI);
	g_prefLayout = WndMain_Layout();
	Pref_RefreshLayoutCards();

	// --------------------------------
	// Project
	WndCfg_ProjectPresetsToWnd();

	// --------------------------------
	// Color
	WndCfg_ColorsToWnd();
	WndCfg_FillColorCombo();
}

/*
============
WndCfg_WndToConfigEditor
============
*/
void WndCfg_WndToConfigEditor(qecfgEditor_t &cfgEd)
{
	cfgEd.QuakePath = GetDialogText(hwndCfgEditor, IDC_EDIT_GAMEPATH);

	cfgEd.Autosave = SendDlgItemMessage(hwndCfgEditor, IDC_CHECK_AUTOSAVE, BM_GETCHECK, 0, 0) != 0;
	cfgEd.AutosaveTime = GetDialogInt(hwndCfgEditor, IDC_EDIT_AUTOSAVE);
	cfgEd.BackupCount = max(0, (int)SendDlgItemMessage(hwndCfgEditor, IDC_PREF_BACKUPS, CB_GETCURSEL, 0, 0));

	cfgEd.UndoLevels = GetDialogInt(hwndCfgEditor, IDC_EDIT_UNDOLEVELS);
	g_cmdQueue.SetSize((int)cfgEd.UndoLevels);

	cfgEd.MouseSpeed = (int)SendDlgItemMessage(hwndCfgEditor, IDC_PREF_TURN, TBM_GETPOS, 0, 0) * 10;
	{	// keep a distance that isn't a slider step unless the slider was moved
		int pos = (int)SendDlgItemMessage(hwndCfgEditor, IDC_PREF_NAMEDIST, TBM_GETPOS, 0, 0);
		if (pos != min(max(1, (g_cfgEditor.NameDist + 128) / 256), 16))
			cfgEd.NameDist = pos * 256;
	}
	{	// keep a speed set elsewhere (the camera speed slider) unless this one was moved
		int pos = (int)SendDlgItemMessage(hwndCfgEditor, IDC_PREF_CAMSPEED, TBM_GETPOS, 0, 0);
		if (pos != Pref_CamSpeedPos(g_cfgEditor.CameraSpeed))
			cfgEd.CameraSpeed = pos * PREF_CAMSPEED_100 / 10;
	}

	cfgEd.MapSize = GetDialogInt(hwndCfgEditor, IDC_COMBO_MAPSIZE);

	// TexProjectionMode is in the surface dlg

	cfgEd.LogConsole = SendDlgItemMessage(hwndCfgEditor, IDC_CHECK_LOGCONSOLE, BM_GETCHECK, 0, 0) != 0;
	cfgEd.VFEModesExclusive = SendDlgItemMessage(hwndCfgEditor, IDC_CHECK_VFEEXCLUSIVE, BM_GETCHECK, 0, 0) != 0;
	cfgEd.NewMapValve = SendDlgItemMessage(hwndCfgEditor, IDC_PREF_NEWFORMAT, CB_GETCURSEL, 0, 0) == 1;
	cfgEd.CloneToMouse = SendDlgItemMessage(hwndCfgEditor, IDC_PREF_CLONEMOUSE, BM_GETCHECK, 0, 0) != 0;
	cfgEd.TransformBox2D = SendDlgItemMessage(hwndCfgEditor, IDC_PREF_XFORMBOX, BM_GETCHECK, 0, 0) != 0;
	cfgEd.ExtrudeGroup = SendDlgItemMessage(hwndCfgEditor, IDC_PREF_EXTRUDEGROUP, BM_GETCHECK, 0, 0) != 0;
	cfgEd.TransformGizmos = SendDlgItemMessage(hwndCfgEditor, IDC_PREF_GIZMOS, BM_GETCHECK, 0, 0) != 0;
	{ int ci = (int)SendDlgItemMessage(hwndCfgEditor, IDC_PREF_CLONEDIST, CB_GETCURSEL, 0, 0); cfgEd.CloneDist = ci <= 0 ? 0 : 16 << (ci - 1); }
	cfgEd.BrushPrecision = SendDlgItemMessage(hwndCfgEditor, IDC_CHECK_BRUSHPRECISION, BM_GETCHECK, 0, 0) != 0;
	cfgEd.LoadLastMap = SendDlgItemMessage(hwndCfgEditor, IDC_CHECK_LOADLASTMAP, BM_GETCHECK, 0, 0);
}

/*
============
WndCfg_WndToConfigUI
============
*/
void WndCfg_WndToConfigUI(qecfgUI_t &cfgUI)
{
	cfgUI.Stipple = SendDlgItemMessage(hwndCfgUI, IDC_CHECK_NOSTIPPLE, BM_GETCHECK, 0, 0);
	cfgUI.RadiantLights = SendDlgItemMessage(hwndCfgUI, IDC_CHECK_RADIANTLIGHTS, BM_GETCHECK, 0, 0);
	cfgUI.KeepLightModels = SendDlgItemMessage(hwndCfgUI, IDC_CHECK_KEEPLIGHTMODELS, BM_GETCHECK, 0, 0);
	cfgUI.ToolbarPos = min(max(0, (int)SendDlgItemMessage(hwndCfgUI, IDC_PREF_TBPOS, CB_GETCURSEL, 0, 0)), 3);
	cfgUI.ToolbarAlign = min(max(0, (int)SendDlgItemMessage(hwndCfgUI, IDC_PREF_TBALIGN, CB_GETCURSEL, 0, 0)), 2);
	{
		const int sel = (int)SendDlgItemMessage(hwndCfgUI, IDC_PREF_PLAYERANIM, CB_GETCURSEL, 0, 0);
		char nm[64] = "none";	// an empty value would not survive the config file
		if (sel >= 0)
		{
			if (sel > 0)
				SendDlgItemMessage(hwndCfgUI, IDC_PREF_PLAYERANIM, CB_GETLBTEXT, sel, (LPARAM)nm);
			cfgUI.PlayerAnim = nm;
		}
	}
	cfgUI.ActiveViewFrame = SendDlgItemMessage(hwndCfgUI, IDC_PREF_ACTIVEFRAME, BM_GETCHECK, 0, 0) == BST_CHECKED;
	cfgUI.PanelsDocked = SendDlgItemMessage(hwndCfgUI, IDC_PREF_PANELSDOCKED, BM_GETCHECK, 0, 0) == BST_CHECKED;
	cfgUI.GrayEdges = SendDlgItemMessage(hwndCfgColor, IDC_CHECK_GRAYEDGES, BM_GETCHECK, 0, 0) == BST_CHECKED;
	cfgUI.Gamma = SendDlgItemMessage(hwndCfgUI, IDC_SLIDER_GAMMA, TBM_GETPOS, 0, 0) * 0.1f;
	cfgUI.Brightness = SendDlgItemMessage(hwndCfgUI, IDC_SLIDER_BRIGHTNESS, TBM_GETPOS, 0, 0) * 0.1f;
	{	// keep an old saved mode unless a different choice was picked
		int choice = min(max(0, (int)SendDlgItemMessage(hwndCfgUI, IDC_COMBO_RENDERMODE, CB_GETCURSEL, 0, 0)), PREF_FILTERS - 1);
		if (choice != Pref_FilterChoice(g_cfgUI.TextureMode))
			cfgUI.TextureMode = prefFilters[choice].mode;
	}
	cfgUI.Anisotropy = 1 << (int)SendDlgItemMessage(hwndCfgUI, IDC_PREF_ANISO, TBM_GETPOS, 0, 0);
	cfgUI.FieldOfView = (int)SendDlgItemMessage(hwndCfgUI, IDC_PREF_FOV, TBM_GETPOS, 0, 0) * 5;
	cfgUI.ShadeStrength = (int)SendDlgItemMessage(hwndCfgUI, IDC_PREF_SHADE, TBM_GETPOS, 0, 0) * 10;
	cfgUI.LightPreview = (int)SendDlgItemMessage(hwndCfgUI, IDC_PREF_LIGHT, TBM_GETPOS, 0, 0) * 10;
	cfgUI.FogDist = (int)SendDlgItemMessage(hwndCfgUI, IDC_PREF_FOG, TBM_GETPOS, 0, 0) * 512;
	cfgUI.LightShadows = min(max(0, (int)SendDlgItemMessage(hwndCfgUI, IDC_PREF_SHADOWS, CB_GETCURSEL, 0, 0)), 2);
	cfgUI.EnhancedLighting = SendDlgItemMessage(hwndCfgUI, IDC_PREF_ENHANCED, BM_GETCHECK, 0, 0) == BST_CHECKED;
	cfgUI.GhostAnim = SendDlgItemMessage(hwndCfgUI, IDC_PREF_GHOSTANIM, BM_GETCHECK, 0, 0) == BST_CHECKED;
	cfgUI.SelOutline = SendDlgItemMessage(hwndCfgUI, IDC_PREF_SELOUTLINE, BM_GETCHECK, 0, 0) == BST_CHECKED;
	cfgUI.SizeInfoColors = SendDlgItemMessage(hwndCfgUI, IDC_PREF_SIZECOLORS, BM_GETCHECK, 0, 0) == BST_CHECKED;
	cfgUI.LightAutoOff = SendDlgItemMessage(hwndCfgUI, IDC_PREF_LIGHTAUTO, BM_GETCHECK, 0, 0) == BST_CHECKED;
	cfgUI.SkyAmbient = (int)SendDlgItemMessage(hwndCfgUI, IDC_PREF_SKYAMB, TBM_GETPOS, 0, 0) * 10;
	cfgUI.QuickBlend = (int)SendDlgItemMessage(hwndCfgUI, IDC_PREF_QBLEND, TBM_GETPOS, 0, 0) * 10;
	cfgUI.ToolOpacity = (int)SendDlgItemMessage(hwndCfgUI, IDC_PREF_TOOLALPHA, TBM_GETPOS, 0, 0) * 10;
	cfgUI.Contrast = (int)SendDlgItemMessage(hwndCfgUI, IDC_PREF_CONTRAST, TBM_GETPOS, 0, 0) * 10;
	{
		int m = (int)SendDlgItemMessage(hwndCfgUI, IDC_PREF_MSAA, CB_GETCURSEL, 0, 0);
		cfgUI.Antialiasing = m <= 0 ? 0 : 1 << m;
	}
}

/*
============
WndCfg_WndToConfigProject
============
*/
void WndCfg_WndToConfigProject(qecfgProject_t &prj)
{
	prj.name = GetDialogText(hwndCfgProject, IDC_COMBO_PROJECT);
	prj.basePath = GetDialogText(hwndCfgProject, IDC_EDIT_GAMEBASEPATH);
	prj.mapPath = GetDialogText(hwndCfgProject, IDC_EDIT_MAPSDIRECTORY);
	prj.autosaveFile = GetDialogText(hwndCfgProject, IDC_EDIT_AUTOSAVEMAP);
	prj.entityFiles = GetDialogText(hwndCfgProject, IDC_EDIT_ENTITYFILES);
	prj.wadPath = GetDialogText(hwndCfgProject, IDC_EDIT_TEXTUREDIRECTORY);
	prj.defaultWads = GetDialogText(hwndCfgProject, IDC_EDIT_DEFAULTWADS);
	prj.paletteFile = GetDialogText(hwndCfgProject, IDC_EDIT_PALETTEFILE);

	prj.extTargets = SendDlgItemMessage(hwndCfgProject, IDC_CHECK_EXTTARGETS, BM_GETCHECK, 0, 0) != 0;

	if (GetDlgItem(hwndCfgProject, IDC_PB_TOOLS))
	{	// compile settings go to the same file as the Build Settings window
		Build::Load();
		Build::settings.tools = GetDialogText(hwndCfgProject, IDC_PB_TOOLS);
		Build::settings.game = GetDialogText(hwndCfgProject, IDC_PB_GAME);
		Build::settings.quickQbsp = GetDialogText(hwndCfgProject, IDC_PB_QBSP);
		Build::settings.quickLight = GetDialogText(hwndCfgProject, IDC_PB_LIGHT);
		Build::Save();
		if (Build::window)
		{
			SetDlgItemTextA(Build::window, Build::ID_TOOLS, Build::settings.tools.c_str());
			SetDlgItemTextA(Build::window, Build::ID_GAME, Build::settings.game.c_str());
		}
	}

}

/*
============
WndCfg_WndToConfig
============
*/
void WndCfg_WndToConfig(cfgContext_t cfgCtx)
{
	WndCfg_WndToConfigEditor(cfgCtx.cfgEd);
	WndCfg_WndToConfigUI(cfgCtx.cfgUI);
	WndCfg_WndToConfigProject(cfgCtx.cfgProj);
	WndCfg_WndToColors(cfgCtx.cfgColor);
}

// the file, or one of that name in the fgds or defs folder by the exe (the loader falls back to those)
static bool EntityFileFound(const std::string &path)
{
	if (IO::FileExists(path))
		return true;
	const std::string name = IO::FileName(path);
	return IO::FileExists(g_qePath + "\\fgds\\" + name) || IO::FileExists(g_qePath + "\\defs\\" + name);
}

// a default wad that exists (as a full path, or in the Wad or Quake folder) is as good as wads in the Wad Directory
static bool DefaultWadFound(const qecfgProject_t &prj)
{
	const std::string &all = prj.defaultWads;
	for (size_t b = 0; b <= all.size();)
	{
		size_t e = all.find(';', b);
		if (e == std::string::npos)
			e = all.size();
		std::string one = all.substr(b, e - b);
		b = e + 1;
		size_t l = one.find_first_not_of(" \t"), r = one.find_last_not_of(" \t");
		if (l == std::string::npos)
			continue;
		one = one.substr(l, r - l + 1);
		if (IO::FileExists(one) || IO::FileExists(prj.wadPath, one) || IO::FileExists(g_cfgEditor.QuakePath, one))
			return true;
	}
	return false;
}

/*
============
WndCfg_FindQuakeData

True when the Quake folder holds game data: any .pak (any case) in id1, in
rerelease\id1 (Steam/GOG 2021 layout), or in the folder itself when it points
at id1. Trims stray spaces/quotes and expands $SGE first. 'checked' gets the
folder that was looked at, for the message.
============
*/
static bool WndCfg_FindQuakeData(const std::string& quakePath, std::string& checked)
{
	namespace fs = std::filesystem;
	std::string q = quakePath;
	size_t l = q.find_first_not_of(" \t\""), r = q.find_last_not_of(" \t\"");
	q = (l == std::string::npos) ? std::string() : q.substr(l, r - l + 1);
	std::string base;
	Config::ExpandProjectPath(q, base, "", true);
	checked = base + "id1";

	const char* subs[] = { "id1", "rerelease\\id1", "" };
	for (const char* sub : subs)
	{
		std::error_code ec;
		fs::path dir = *sub ? fs::path(base) / sub : fs::path(base);
		fs::directory_iterator it(dir, ec), end;
		for (; !ec && it != end; it.increment(ec))
		{
			std::string ext = it->path().extension().string();
			std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return (char)tolower(c); });
			if (ext == ".pak" || ext == ".pk3")
				return true;
		}
	}
	return false;
}

bool WndCfg_VerifyConfig(cfgContext_t cfgCtx)
{
	int		nTexMode = g_cfgUI.TextureMode;
	bool	cfgOK;
	char	szErrors[2048];
	char*	errCur;

	qecfgProject_t projTest;
	g_qeconfig.ExpandProjectPaths(cfgCtx.cfgProj, projTest, cfgCtx.cfgEd.QuakePath);

	errCur = szErrors;
	*errCur = 0;
	
	const char ERR_INTRO[] = "The following problems were found with your configuration:\n\n";
	const char ERR_NOQUAKEDIR[] = "No Quake directory specified.\n";
	const char ERR_NOBASEPATH[] = "No game basepath specified.\n";
	const char ERR_NOMAPSPATH[] = "No maps path specified.\n";
	const char ERR_NOAUTOSAVE[] = "Autosaving is enabled, but no autosave map is specified.\n";
	const char ERR_NODEFS[] = "No entity definitions specified.\n";
	const char ERR_BADDEFS[] = "Specified entity definitions not found.\n";
	const char ERR_NOTEX[] = "No texture path specified.\n";
	const char ERR_BADTEX[] = "No .wad files found at specified texture path.\n";
	const char ERR_AREYOUSURE[] = "\nDo you want to apply these values and proceed anyway?\n";

#define DLGERRCOPY(x) strcpy(errCur, x); errCur += strlen(x);

	DLGERRCOPY(ERR_INTRO);

	cfgOK = true;

	// Editor
	if (cfgCtx.cfgEd.QuakePath.empty())
	{
		DLGERRCOPY(ERR_NOQUAKEDIR);
		cfgOK = false;
	}
	else
	{
		std::string checked;
		if (!WndCfg_FindQuakeData(cfgCtx.cfgEd.QuakePath, checked))
		{
			char msg[600];
			snprintf(msg, sizeof(msg), "No .pak files found in '%s' (check the Quake Path on the Editor tab).\n", checked.c_str());
			DLGERRCOPY(msg);
			cfgOK = false;
		}
	}

	// UI

	// Project
	if (cfgCtx.cfgProj.basePath.empty())
	{
		DLGERRCOPY(ERR_NOBASEPATH);
		cfgOK = false;
	}

	if (cfgCtx.cfgProj.mapPath.empty())
	{
		DLGERRCOPY(ERR_NOMAPSPATH);
		cfgOK = false;
	}

	if (cfgCtx.cfgEd.Autosave)
	{
		if (cfgCtx.cfgProj.autosaveFile.empty() || IO::DirExists(projTest.autosaveFile))
		{
			DLGERRCOPY(ERR_NOAUTOSAVE);
			cfgOK = false;
		}
	}

	if (cfgCtx.cfgProj.entityFiles.empty())
	{
		DLGERRCOPY(ERR_NODEFS);
		cfgOK = false;
	}
	else
	{	// one file, a wildcard, or several of those separated by ;
		bool any = false, bad = false;
		const std::string &all = projTest.entityFiles;
		for (size_t b = 0; b <= all.size();)
		{
			size_t e = all.find(';', b);
			if (e == std::string::npos)
				e = all.size();
			std::string one = all.substr(b, e - b);
			b = e + 1;
			size_t l = one.find_first_not_of(" \t"), r = one.find_last_not_of(" \t");
			if (l == std::string::npos)
				continue;
			one = one.substr(l, r - l + 1);
			any = true;
			if (IO::DirExists(one))
				bad = true;
			else if (one.find('*') != std::string::npos ? !IO::FileWithExtensionExists(one) : !EntityFileFound(one))
				bad = true;
		}
		if (!any)
		{
			DLGERRCOPY(ERR_NODEFS);
			cfgOK = false;
		}
		else if (bad)
		{
			DLGERRCOPY(ERR_BADDEFS);
			cfgOK = false;
		}
	}

	if (cfgCtx.cfgProj.wadPath.empty())
	{
		DLGERRCOPY(ERR_NOTEX);
		cfgOK = false;
	}
	else if (!IO::FileWithExtensionExists(projTest.wadPath, "wad") && !DefaultWadFound(projTest))
	{
		DLGERRCOPY(ERR_BADTEX);
		cfgOK = false;
	}

	if (!cfgOK)
	{
		DLGERRCOPY(ERR_AREYOUSURE);
		return (Theme::Message(g_hwndMain, szErrors, "SlipgateEd: Error", MB_YESNO | MB_ICONEXCLAMATION) == IDYES);
	}
	return cfgOK;

#undef DLGERRCOPY
}

/*
============
WndCfg_ApplyToConfig
============
*/
void WndCfg_ApplyToConfig(cfgContext_t cfgCtx)
{
	bool reloadPalette = false;

	// Editor
	if (g_cfgEditor.MapSize != cfgCtx.cfgEd.MapSize)
		g_map.RegionOff();

	// UI
	if (cfgCtx.cfgUI.Gamma != g_cfgUI.Gamma || cfgCtx.cfgUI.Brightness != g_cfgUI.Brightness)
	{
		// gamma is baked into the palette, so the palette and the wads are read again below (no map reload)
		reloadPalette = true;
	}

	bool reshade = cfgCtx.cfgUI.ShadeStrength != g_cfgUI.ShadeStrength;
	bool refilter = cfgCtx.cfgUI.TextureMode != g_cfgUI.TextureMode || cfgCtx.cfgUI.Anisotropy != g_cfgUI.Anisotropy;

	// copy values to the real config
	g_cfgEditor = cfgCtx.cfgEd;
	const bool enhChanged = cfgCtx.cfgUI.EnhancedLighting != g_cfgUI.EnhancedLighting;
	const bool movebar = cfgCtx.cfgUI.ToolbarPos != g_cfgUI.ToolbarPos;
	const bool realign = cfgCtx.cfgUI.ToolbarAlign != g_cfgUI.ToolbarAlign;
	const bool reframe = cfgCtx.cfgUI.ActiveViewFrame != g_cfgUI.ActiveViewFrame;
	const bool redock = cfgCtx.cfgUI.PanelsDocked != g_cfgUI.PanelsDocked;
	g_cfgUI = cfgCtx.cfgUI;
	if (hwndCfgUI && GetDlgItem(hwndCfgUI, IDC_PREF_ANIMTEX))
	{	// the View > Toggle switches on this page (registry, not the settings file)
		bool tex = SendDlgItemMessage(hwndCfgUI, IDC_PREF_ANIMTEX, BM_GETCHECK, 0, 0) == BST_CHECKED;
		bool models = SendDlgItemMessage(hwndCfgUI, IDC_PREF_ANIMMODELS, BM_GETCHECK, 0, 0) == BST_CHECKED;
		bool boxes = SendDlgItemMessage(hwndCfgUI, IDC_PREF_BOXES, BM_GETCHECK, 0, 0) == BST_CHECKED;
		if (tex != Textures::animate || models != g_bAnimModels || boxes != g_bBoxEntities)
		{
			Perf::SetToggles(tex, models, boxes);
			WndMain_UpdateWindows(W_CAMERA | W_TEXTURE);
		}
	}
	if (redock)
		WndMain_PanelDockChanged();
	if (reframe)
		RedrawWindow(g_hwndMain, NULL, NULL, RDW_INVALIDATE | RDW_ALLCHILDREN);	// the pane chrome draws it
	if (movebar)
		WndMain_ToolbarMoved();
	else if (realign)
		WndMain_PackRebar();
	(void)enhChanged;	// Game View is its own toggle: Prefs never switch it on
	{	// colours that are worked into the faces (Gray Box base): the brushes are built again
		bool facesChanged = false;
		for (const colorDef_t &d : ColorDefs())
			facesChanged = facesChanged || (d.faces && g_colors.*d.member != cfgCtx.cfgColor.*d.member);
		g_colors = cfgCtx.cfgColor;
		if (facesChanged)
			g_map.BuildBrushData();
	}
	if (refilter)	// after the copy, so the new mode and anisotropy are used
		Textures::SetTextureMode(g_cfgUI.TextureMode);
	if (reshade)	// face colors are worked out when brushes are built
		g_map.BuildBrushData();
	g_vCamera.Resize(g_vCamera.GetWidth(), g_vCamera.GetHeight());	// picks up the field of view
	WndMain_UpdateWindows(W_SCENE);
	WndMain_UpdateToggleBand();	// the Enhanced 3D Lighting button follows the checkbox
	WndMain_UpdateMenuFilters(GetMenu(g_hwndMain));
	SendDlgItemMessage(hwndCfgColor, IDC_COMBO_COLOR, CB_SETCURSEL, 0, 0);

	if (reloadPalette)
	{
		Textures::LoadPalette();
		Textures::MenuReloadAll();
		WndMain_UpdateWindows(W_SCENE | W_TEXTURE);
	}

	int i = (int)SendDlgItemMessage(hwndCfgProject, IDC_COMBO_PROJECT, CB_GETCURSEL, 0, 0);
	if (i < 0 || i >= (int)g_qeconfig.projectPresets.size())
		i = 0;	// nothing picked in the list: the first (active) project
	if (!g_qeconfig.projectPresets.empty())
		g_qeconfig.projectPresets[i] = cfgCtx.cfgProj;

	if (const Keys::Edits *keys = KeysPanel::Edited())
	{
		if (*keys != Keys::Current())
			Keys::Apply(*keys);
		g_cfgEditor.Shortcuts = Keys::Save();
	}

	g_qeconfig.Save();
	g_needApply = false;
}

/*
============
ConfigSubDlgProc

catch-all proc for all config subpanes
============
*/
INT_PTR CALLBACK ConfigSubDlgProc(HWND hwndDlg, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
	int nAutosave, nUndoLevel;

	// the color swatches paint their own color
	if (uMsg == WM_DRAWITEM)
	{
		DRAWITEMSTRUCT *dis = (DRAWITEMSTRUCT*)lParam;
		for (int i = 0; i < CFG_COLORS; i++)
		{
			if (cfgColorTabs[i].hwndBtn != dis->hwndItem)
				continue;
			FillRect(dis->hDC, &dis->rcItem, cfgColorTabs[i].br);
			Theme::Frame(dis->hDC, dis->rcItem, (dis->itemState & ODS_FOCUS) ? Theme::Accent : RGB(104, 106, 108));	// a light edge, so dark swatches show on the dark panel
			return TRUE;
		}
	}
	if (uMsg == WM_CTLCOLORSTATIC)
	{
		int id = GetDlgCtrlID((HWND)lParam);
		if (id == IDC_PREF_HINT || id == IDC_PREF_HEADING)
		{
			SetTextColor((HDC)wParam, id == IDC_PREF_HINT ? RGB(140, 143, 147) : RGB(240, 240, 240));
			SetBkColor((HDC)wParam, Theme::Panel);
			return (INT_PTR)Theme::Brush(Theme::Panel);
		}
	}
	if (uMsg == WM_CTLCOLORBTN)
	{
		for (int i = 0; i < CFG_COLORS; i++)
			if (cfgColorTabs[i].hwndBtn == (HWND)lParam)
				return (INT_PTR)cfgColorTabs[i].br;
	}
	// right click on a swatch: put its colour (or all of them) back to the default
	if (uMsg == WM_CONTEXTMENU)
	{
		for (int i = 0; i < cfgColorCount && i < CFG_COLORS; i++)
			if (cfgColorTabs[i].hwndBtn == (HWND)wParam)
			{
				POINT pt = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
				if (lParam == -1)
				{
					RECT r;
					GetWindowRect(cfgColorTabs[i].hwndBtn, &r);
					pt = { r.left, r.bottom };
				}
				HMENU m = CreatePopupMenu();
				AppendMenuA(m, MF_STRING, 1, "Reset to default");
				AppendMenuA(m, MF_STRING, 2, "Reset all colors on this page");
				const int pick = (int)TrackPopupMenu(m, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN | TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwndDlg, NULL);
				DestroyMenu(m);
				if (pick)
				{
					const std::vector<colorDef_t> &defs = ColorDefs();
					for (int k = 0; k < cfgColorCount && k < (int)defs.size(); k++)
						if (pick == 2 || k == i)
						{
							cfgColorTabs[k].color = defs[k].def;
							WndCfg_ColorMakeHBrush(k);
							InvalidateRect(cfgColorTabs[k].hwndBtn, NULL, FALSE);
						}
					WndCfg_ListSel(hwndCfg);
					g_needApply = true;
				}
				return TRUE;
			}
	}
	INT_PTR themed;
	if (Theme::Dialog(hwndDlg, uMsg, wParam, lParam, themed))
		return themed;

	// a layout card was clicked
	if (uMsg == WM_COMMAND && HIWORD(wParam) == STN_CLICKED
		&& LOWORD(wParam) >= IDC_PREF_LAYOUT0 && LOWORD(wParam) < IDC_PREF_LAYOUT0 + NUM_LAYOUTS)
	{
		g_prefLayout = prefLayouts[LOWORD(wParam) - IDC_PREF_LAYOUT0].layout;
		Pref_RefreshLayoutCards();
		g_needApply = true;
		return TRUE;
	}

	switch (uMsg)
	{
	case WM_INITDIALOG:
		return TRUE;

	case WM_HSCROLL:
		if ((HWND)lParam == GetDlgItem(hwndDlg, IDC_PREF_TURN) || (HWND)lParam == GetDlgItem(hwndDlg, IDC_PREF_CAMSPEED) || (HWND)lParam == GetDlgItem(hwndDlg, IDC_PREF_NAMEDIST))
		{
			g_needApply = true;
			Pref_UpdateCameraValues();
			return TRUE;
		}
		if ((HWND)lParam == GetDlgItem(hwndDlg, IDC_PREF_ANISO) || (HWND)lParam == GetDlgItem(hwndDlg, IDC_PREF_FOV) ||
			(HWND)lParam == GetDlgItem(hwndDlg, IDC_PREF_SHADE) || (HWND)lParam == GetDlgItem(hwndDlg, IDC_PREF_FOG) || (HWND)lParam == GetDlgItem(hwndDlg, IDC_PREF_LIGHT) || (HWND)lParam == GetDlgItem(hwndDlg, IDC_PREF_CONTRAST) || (HWND)lParam == GetDlgItem(hwndDlg, IDC_PREF_SKYAMB) || (HWND)lParam == GetDlgItem(hwndDlg, IDC_PREF_QBLEND) || (HWND)lParam == GetDlgItem(hwndDlg, IDC_PREF_TOOLALPHA) || (HWND)lParam == GetDlgItem(hwndDlg, IDC_PREF_FONTSIZE) ||
			(HWND)lParam == GetDlgItem(hwndDlg, IDC_SLIDER_GAMMA) || 
			(HWND)lParam == GetDlgItem(hwndDlg, IDC_SLIDER_BRIGHTNESS))
		{
			g_needApply = true;
			Pref_UpdateSliderValues();
		}
		return TRUE;

	case WM_COMMAND:
		if (LOWORD(wParam) >= IDC_COLORSW0 && LOWORD(wParam) < IDC_COLORSW0 + CFG_COLORS && HIWORD(wParam) == BN_CLICKED)
		{	// a colour swatch (made from the table)
			WndCfg_SelectColor(LOWORD(wParam));
			WndCfg_ListSel(hwndCfg);
			g_needApply = true;
			return TRUE;
		}
		if (HIWORD(wParam) == EN_CHANGE)
		{
			switch (LOWORD(wParam))
			{
			case IDC_EDIT_GAMEBASEPATH:
			case IDC_EDIT_MAPSDIRECTORY:
			case IDC_EDIT_AUTOSAVEMAP:
			case IDC_EDIT_ENTITYFILES:
			case IDC_EDIT_TEXTUREDIRECTORY:
			case IDC_EDIT_DEFAULTWADS:
			case IDC_EDIT_PALETTEFILE:
			case IDC_PB_TOOLS:
			case IDC_PB_GAME:
			case IDC_PB_QBSP:
			case IDC_PB_LIGHT:
			case IDC_EDIT_GAMEPATH:
			case IDC_EDIT_UNDOLEVELS:
			case IDC_EDIT_MOUSESPEED:
			case IDC_EDIT_AUTOSAVE:
				g_needApply = true;
			}
			return TRUE;
		}

		if (HIWORD(wParam) == CBN_SELCHANGE)
		{
			switch (LOWORD(wParam))
			{
			case IDC_COMBO_RENDERMODE:
				Pref_UpdateSliderValues();	// anisotropic only means something for some filters
				// fall through
			case IDC_PREF_PERF:
				Pref_PerfPicked();
				Pref_UpdateSliderValues();	// also sets the combo back to what the controls match
				g_needApply = true;
				return TRUE;
			case IDC_PREF_MSAA:
			case IDC_PREF_SHADOWS:
				Pref_UpdatePerfCombo();
				g_needApply = true;
				return TRUE;
			case IDC_PREF_TBPOS:
				Pref_FillToolbarAlign((int)SendDlgItemMessage(hwndCfgUI, IDC_PREF_TBALIGN, CB_GETCURSEL, 0, 0));
				g_needApply = true;
				return TRUE;
			case IDC_PREF_TBALIGN:
			case IDC_PREF_PLAYERANIM:
			case IDC_PREF_NEWFORMAT:
			case IDC_PREF_CLONEDIST:
			case IDC_PREF_BACKUPS:
			case IDC_COMBO_MAPSIZE:
				g_needApply = true;
				return TRUE;
			case IDC_COMBO_PROJECT:
				g_needApply = true;
				WndCfg_ProjectComboChanged();
				return TRUE;
			case IDC_COMBO_COLOR:
				WndCfg_ColorComboChanged();
				WndCfg_ListSel(hwndCfg);
				g_needApply = true;
				return TRUE;
			}
		}

		switch (LOWORD(wParam))
		{
		case IDC_BUTTON_GAMEPATH:
			SelectDir(hwndDlg, IDC_EDIT_GAMEPATH, false, "Select Quake Directory");
			break;
		case IDC_PB_TOOLS_BTN:
			SelectDir(hwndDlg, IDC_PB_TOOLS, false, "Select Tools Folder (qbsp, vis, light)");
			g_needApply = true;
			break;
		case IDC_PB_GAME_BTN:
		{
			std::string path;
			if (FilePick::Show(hwndDlg, FilePick::OPEN, path, NULL, "Programs (*.exe)\0*.exe\0", "Select Game"))
			{
				SetDlgItemTextA(hwndDlg, IDC_PB_GAME, path.c_str());
				g_needApply = true;
			}
			break;
		}
		case IDC_PB_SETTINGS:
			Build::Open(false);
			break;
		case IDC_BUTTON_GAMEBASEPATH:
			SelectDir(hwndDlg, IDC_EDIT_GAMEBASEPATH, true, "Select Game Base Directory");
			break;
		case IDC_BUTTON_MAPSDIRECTORY:
			SelectDir(hwndDlg, IDC_EDIT_MAPSDIRECTORY, true, "Select Maps Directory");
			break;
		case IDC_BUTTON_TEXTUREDIRECTORY:
			SelectDir(hwndDlg, IDC_EDIT_TEXTUREDIRECTORY, true, "Select Texture Directory");
			break;
		case IDC_BUTTON_AUTOSAVEMAP:
			WndCfg_GetAutosaveMap(hwndDlg);
			break;
		case IDC_BUTTON_ENTITYFILES:
			WndCfg_GetEntityFiles(hwndDlg);
			break;
		case IDC_BUTTON_DEFAULTWADS:
			WndCfg_GetDefaultWads(hwndDlg);
			break;
		case IDC_BUTTON_NEWPROJ:
		{
			const std::string picked = Mods::AddModFromFolder(GetAncestor(hwndDlg, GA_ROOT));	// the folder fills in the rest
			const int at = picked.empty() ? -1 : Mods::Find(picked);
			if (at >= 0)
			{
				WndCfg_ProjectPresetsToWnd();
				SendDlgItemMessage(hwndCfgProject, IDC_COMBO_PROJECT, CB_SETCURSEL, (WPARAM)at, 0);
				WndCfg_ProjectComboChanged();
			}
			break;
		}
		case IDC_BUTTON_RENAMEPROJ:
			WndCfg_DoRenameProject();
			break;
		case IDC_BUTTON_CUSTOMPROJ:
		{
			std::string picked;
			Mods::OpenDialog(GetAncestor(hwndDlg, GA_ROOT), false, true, &picked, true);
			const int at = picked.empty() ? -1 : Mods::Find(picked);
			if (at >= 0)
			{
				WndCfg_ProjectPresetsToWnd();
				SendDlgItemMessage(hwndCfgProject, IDC_COMBO_PROJECT, CB_SETCURSEL, (WPARAM)at, 0);
				WndCfg_ProjectComboChanged();
			}
			break;
		}
		case IDC_BUTTON_DELPROJ:
			WndCfg_DoDeleteProject();
			break;
		case IDC_BUTTON_COLORSAVE:
			WndCfg_DoSaveColors();
			break;
		case IDC_BUTTON_COLORDELETE:
			WndCfg_DoDeleteColors();
			break;

		case IDC_CHECK_NOSTIPPLE:
		case IDC_CHECK_RADIANTLIGHTS:
		case IDC_CHECK_KEEPLIGHTMODELS:
		case IDC_CHECK_GRAYEDGES:
		case IDC_CHECK_AUTOSAVE:
		case IDC_CHECK_LOGCONSOLE:
		case IDC_CHECK_VFEEXCLUSIVE:
		case IDC_CHECK_BRUSHPRECISION:
		case IDC_CHECK_LOADLASTMAP:
		case IDC_PREF_CLONEMOUSE:
		case IDC_PREF_GIZMOS:
		case IDC_PREF_XFORMBOX:
		case IDC_PREF_EXTRUDEGROUP:
		case IDC_PREF_LIGHTAUTO:
		case IDC_PREF_GHOSTANIM:
		case IDC_PREF_ANIMTEX:
		case IDC_PREF_ANIMMODELS:
		case IDC_PREF_SELOUTLINE:
		case IDC_PREF_SIZECOLORS:
			g_needApply = true;
			break;
		case IDC_PREF_BOXES:
			Pref_UpdatePerfCombo();
			g_needApply = true;
			break;
		case IDC_PREF_ACTIVEFRAME:
		case IDC_PREF_PANELSDOCKED:
			g_needApply = true;
			break;
		case IDC_PREF_ENHANCED:
			g_needApply = true;
			Pref_UpdateSliderValues();
			break;
		}
		return 0;

	case WM_NOTIFY:
		switch (((LPNMHDR)lParam)->code)
		{
		case UDN_DELTAPOS:
			switch ((int)wParam)
			{
			case IDC_SPIN_UNDOLEVELS:
				if (((LPNMUPDOWN)lParam)->iDelta < 0)
				{
					nUndoLevel = min(1024, GetDialogInt(hwndDlg, IDC_EDIT_UNDOLEVELS) + 1);
					SetDialogInt(hwndDlg, IDC_EDIT_UNDOLEVELS, nUndoLevel);
				}
				else
				{
					nUndoLevel = max(1, GetDialogInt(hwndDlg, IDC_EDIT_UNDOLEVELS) - 1);
					SetDialogInt(hwndDlg, IDC_EDIT_UNDOLEVELS, nUndoLevel);
				}
				break;
			case IDC_SPIN_MOUSESPEED:
			{
				int step = ((LPNMUPDOWN)lParam)->iDelta < 0 ? 10 : -10;
				int speed = (int)GetDialogInt(hwndDlg, IDC_EDIT_MOUSESPEED) + step;
				SetDialogInt(hwndDlg, IDC_EDIT_MOUSESPEED, min(max(10, speed), 400));
				break;
			}
			case IDC_SPIN_AUTOSAVE:
				if (((LPNMUPDOWN)lParam)->iDelta < 0)
				{
					nAutosave = min(60, GetDialogInt(hwndDlg, IDC_EDIT_AUTOSAVE) + 1);
					SetDialogInt(hwndDlg, IDC_EDIT_AUTOSAVE, nAutosave);
				}
				else
				{
					nAutosave = max(1, GetDialogInt(hwndDlg, IDC_EDIT_AUTOSAVE) - 1);
					SetDialogInt(hwndDlg, IDC_EDIT_AUTOSAVE, nAutosave);
				}
				break;
			}
			return 0;
		}
		return 0;
	case WM_CTLCOLORBTN:
		for (int i = 0; i < CFG_COLORS; i++)
		{
			if (cfgColorTabs[i].hwndBtn == (HWND)lParam)
				return (LRESULT)cfgColorTabs[i].br;
		}
		return 0;
	}

	return FALSE;
}

/*
============
WndCfg_CreateWnd
============
*/
void WndCfg_CreateWnd(HWND hwndDlg)
{
	HBITMAP hb = (HBITMAP)LoadImage(g_qeglobals.d_hInstance, (LPCTSTR)IDB_FIND, IMAGE_BITMAP, 0, 0, LR_DEFAULTSIZE | LR_LOADTRANSPARENT | LR_LOADMAP3DCOLORS);

	SendDlgItemMessage(hwndCfg, IDC_CONFIG_LIST, LB_ADDSTRING, 0, (LPARAM)"Editor");
	SendDlgItemMessage(hwndCfg, IDC_CONFIG_LIST, LB_ADDSTRING, 0, (LPARAM)"UI");
	SendDlgItemMessage(hwndCfg, IDC_CONFIG_LIST, LB_ADDSTRING, 0, (LPARAM)"Project");
	SendDlgItemMessage(hwndCfg, IDC_CONFIG_LIST, LB_ADDSTRING, 0, (LPARAM)"Colors");

	// --------------------------------
	// Editor

	hwndCfgEditor = CreateDialog(g_qeglobals.d_hInstance, MAKEINTRESOURCE(IDD_CONFIG_EDITOR), hwndCfg, (DLGPROC)ConfigSubDlgProc);
	Pref_PlacePage(hwndCfgEditor);
	ShowWindow(hwndCfgEditor, SW_HIDE);
	//UpdateWindow(hwndCfgEditor);

	// tooltips for options whose names don't explain themselves
	{
		HWND tt = CreateWindowExA(WS_EX_TOPMOST, TOOLTIPS_CLASSA, NULL, WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX,
			0, 0, 0, 0, hwndCfgEditor, NULL, g_qeglobals.d_hInstance, NULL);
		SendMessageA(tt, TTM_SETMAXTIPWIDTH, 0, 320);
		SendMessageA(tt, TTM_SETDELAYTIME, TTDT_AUTOPOP, 20000);
		struct { int id; const char *text; } tips[] = {
			{ IDC_CHECK_VFEEXCLUSIVE, "Vertex, edge and face editing are mutually exclusive: switching to one turns the others off and deselects their handles. When off, the modes can be combined." },
			{ IDC_PREF_XFORMBOX, "2D views: a thin box with 8 handles (corners and edge middles) around the selection. Drag a handle to scale about the opposite side, snapped to the grid; Shift on a corner keeps the proportions; Esc cancels. Dragging anywhere else works as before." },
			{ IDC_PREF_GIZMOS, "Its key shows a gizmo on the selection in the 3D and 2D views; the key again hides it. Drag an arrow to move along that axis, snapped to the grid. Drag a ring to turn around that axis in 15 degree steps (Ctrl: 1 degree)." },
			{ IDC_PREF_EXTRUDEGROUP, "Extruding several faces at once makes one brush per face. On: they are made one group, so they select and move as one piece. Off: separate brushes." },
			{ IDC_PREF_CLONEMOUSE, "Space clones to the side the mouse is on (2D: X or Y axis; 3D: nearest horizontal axis). Off: always the same direction." },
			{ IDC_PREF_NEWFORMAT, "Texture format of new maps. Valve220 allows skewed and free-angle textures; Standard works with every compiler." },
			{ IDC_PREF_BACKUPS, "On every save the previous file is kept as map.bak1 (older ones shift to .bak2, ...). Saves go to a temp file first, so a failed save never damages the map. Autosaves go to map.map.autosave and are offered back after a crash." },
			{ IDC_PREF_CLONEDIST, "How far Space moves the clone, in units. 0 = clone in place." },
			{ IDC_CHECK_BRUSHPRECISION, "Keeps brush plane points as decimals instead of rounding them to whole numbers: when saving, and also while editing with Grid Snap on (the editor no longer snaps the planes of existing brushes). Needed to keep decimal brushes, such as Quarry bends, exact. Some compilers and engines may not read decimal plane points." },
		};
		for (auto &t : tips)
		{
			HWND c = GetDlgItem(hwndCfgEditor, t.id);
			if (!c) continue;
			TOOLINFOA ti = { sizeof(ti) };
			ti.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
			ti.hwnd = hwndCfgEditor;
			ti.uId = (UINT_PTR)c;
			ti.lpszText = (LPSTR)t.text;
			SendMessageA(tt, TTM_ADDTOOLA, 0, (LPARAM)&ti);
		}
	}

	SendDlgItemMessage(hwndCfgEditor, IDC_COMBO_MAPSIZE, CB_ADDSTRING, 0, (LPARAM)"8192 (default)");
	SendDlgItemMessage(hwndCfgEditor, IDC_COMBO_MAPSIZE, CB_ADDSTRING, 0, (LPARAM)"16384");
	SendDlgItemMessage(hwndCfgEditor, IDC_COMBO_MAPSIZE, CB_ADDSTRING, 0, (LPARAM)"32768");
	SendDlgItemMessage(hwndCfgEditor, IDC_COMBO_MAPSIZE, CB_ADDSTRING, 0, (LPARAM)"65536");


	SendDlgItemMessage(hwndCfgEditor, IDC_BUTTON_GAMEPATH, BM_SETIMAGE, (WPARAM)IMAGE_BITMAP, (LPARAM)hb);
	Pref_LayoutEditor(hwndCfgEditor);

	// --------------------------------
	// UI

	hwndCfgUI = CreateDialog(g_qeglobals.d_hInstance, MAKEINTRESOURCE(IDD_CONFIG_UI), hwndCfg, (DLGPROC)ConfigSubDlgProc);
	Pref_PlacePage(hwndCfgUI);
	SendDlgItemMessage(hwndCfgUI, IDC_SLIDER_GAMMA, TBM_SETRANGE, (WPARAM)TRUE, (LPARAM)MAKELONG(0, 20));
	SendDlgItemMessage(hwndCfgUI, IDC_SLIDER_GAMMA, TBM_SETTICFREQ, (WPARAM)2, (LPARAM)0);
	SendDlgItemMessage(hwndCfgUI, IDC_SLIDER_GAMMA, TBM_SETLINESIZE, 0, (LPARAM)1);
	SendDlgItemMessage(hwndCfgUI, IDC_SLIDER_GAMMA, TBM_SETPAGESIZE, 0, (LPARAM)2);

	SendDlgItemMessage(hwndCfgUI, IDC_SLIDER_BRIGHTNESS, TBM_SETRANGE, (WPARAM)TRUE, (LPARAM)MAKELONG(0, 20));
	SendDlgItemMessage(hwndCfgUI, IDC_SLIDER_BRIGHTNESS, TBM_SETTICFREQ, (WPARAM)2, (LPARAM)0);
	SendDlgItemMessage(hwndCfgUI, IDC_SLIDER_BRIGHTNESS, TBM_SETLINESIZE, 0, (LPARAM)1);
	SendDlgItemMessage(hwndCfgUI, IDC_SLIDER_BRIGHTNESS, TBM_SETPAGESIZE, 0, (LPARAM)2);

	for (auto &f : prefFilters)
		SendDlgItemMessage(hwndCfgUI, IDC_COMBO_RENDERMODE, CB_ADDSTRING, 0, (LPARAM)f.name);
	Pref_LayoutUI(hwndCfgUI);
	Pref_UISplit(false);	// before the dialog fits its height to the tallest page


	ShowWindow(hwndCfgUI, SW_HIDE);

	// --------------------------------
	// Project

	hwndCfgProject = CreateDialog(g_qeglobals.d_hInstance, MAKEINTRESOURCE(IDD_CONFIG_PROJECT), hwndCfg, (DLGPROC)ConfigSubDlgProc);
	Pref_PlacePage(hwndCfgProject);
	ShowWindow(hwndCfgProject, SW_HIDE);

	SendDlgItemMessage(hwndCfgProject, IDC_BUTTON_GAMEBASEPATH, BM_SETIMAGE, (WPARAM)IMAGE_BITMAP, (LPARAM)hb);
	SendDlgItemMessage(hwndCfgProject, IDC_BUTTON_MAPSDIRECTORY, BM_SETIMAGE, (WPARAM)IMAGE_BITMAP, (LPARAM)hb);
	SendDlgItemMessage(hwndCfgProject, IDC_BUTTON_AUTOSAVEMAP, BM_SETIMAGE, (WPARAM)IMAGE_BITMAP, (LPARAM)hb);
	SendDlgItemMessage(hwndCfgProject, IDC_BUTTON_ENTITYFILES, BM_SETIMAGE, (WPARAM)IMAGE_BITMAP, (LPARAM)hb);
	SendDlgItemMessage(hwndCfgProject, IDC_BUTTON_TEXTUREDIRECTORY, BM_SETIMAGE, (WPARAM)IMAGE_BITMAP, (LPARAM)hb);
	SendDlgItemMessage(hwndCfgProject, IDC_BUTTON_DEFAULTWADS, BM_SETIMAGE, (WPARAM)IMAGE_BITMAP, (LPARAM)hb);
	SendDlgItemMessage(hwndCfgProject, IDC_BUTTON_PALETTEFILE, BM_SETIMAGE, (WPARAM)IMAGE_BITMAP, (LPARAM)hb);
	Pref_LayoutProject(hwndCfgProject);

	// --------------------------------
	// Color

	hwndCfgColor = CreateDialog(g_qeglobals.d_hInstance, MAKEINTRESOURCE(IDD_CONFIG_COLOR), hwndCfg, (DLGPROC)ConfigSubDlgProc);
	Pref_PlacePage(hwndCfgColor);
	WndCfg_CreateColorSwatches();
	WndCfg_ColorsToWnd();
	WndCfg_FillColorCombo();
	Pref_LayoutColors(hwndCfgColor);
	ShowWindow(hwndCfgColor, SW_HIDE);

	// --------------------------------
	// Shortcuts

	KeysPanel::Create(hwndCfg, Pref_KeysRect(), &g_needApply);

	// --------------------------------

	WndCfg_ConfigToWnd();
	if (g_noProject)
	{
		SendDlgItemMessage(hwndCfg, IDC_CONFIG_LIST, LB_SETCURSEL, 2, 0);
		WndCfg_ListSel(2);
		SelectDir(hwndCfgEditor, IDC_EDIT_GAMEPATH, false, "This is your first time running SlipgateEd. Please select your Quake directory:");
	}
	else
	{
		SendDlgItemMessage(hwndCfg, IDC_CONFIG_LIST, LB_SETCURSEL, 0, 0);
		WndCfg_ListSel(0);
	}

	g_needApply = false;
}


void WndCfg_OnApply()
{
	qecfgEditor_t cfgEd = g_cfgEditor;
	qecfgUI_t cfgUI = g_cfgUI;
	qecfgProject_t cfgProj;
	qecfgColors_t cfgColor;
	cfgContext_t cfgCtx(cfgEd, cfgUI, cfgProj, cfgColor);

	// copy window values to temp values
	WndCfg_WndToConfig(cfgCtx);

	// check temp values for errors
	if (!WndCfg_VerifyConfig(cfgCtx))
		return;

	// apply to live config
	WndCfg_ApplyToConfig(cfgCtx);

	WndMain_UpdateWindows(W_SCENE | W_TEXTURE);	// force windows to redraw to catch color changes
}

bool WndCfg_OnClose()
{
	qecfgEditor_t cfgEd = g_cfgEditor;
	qecfgUI_t cfgUI = g_cfgUI;
	qecfgProject_t cfgProj;
	qecfgColors_t cfgColor;
	cfgContext_t cfgCtx(cfgEd, cfgUI, cfgProj, cfgColor);

	// copy window values to temp values
	WndCfg_WndToConfig(cfgCtx);

	// compare to live config, ask to apply
	if (g_needApply)
	{
		int res = Theme::Message(g_hwndMain, "Apply changes?", "SlipgateEd: Confirm Changes", MB_YESNOCANCEL | MB_ICONQUESTION);
		if (res == IDCANCEL)
			return false;
		if (res == IDNO)
			return true;

		// check temp values for errors
		if (!WndCfg_VerifyConfig(cfgCtx))
			return false;

		// apply to live config
		WndCfg_ApplyToConfig(cfgCtx);
	}
	return true;
}

/*
============
Pref_FitHeight

shrinks the dialog to the tallest page's content, so no page has a blank
band above the footer; the footer buttons and pages follow the new height
============
*/
static void Pref_FitHeight(HWND dlg)
{
	HWND pages[] = { hwndCfgEditor, hwndCfgUI, hwndCfgProject, hwndCfgColor };
	int bottom = 0;
	for (HWND p : pages)
	{
		if (!p)
			continue;
		for (HWND c = GetWindow(p, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT))
		{
			if (!(GetWindowLong(c, GWL_STYLE) & WS_VISIBLE))
				continue;
			RECT r;
			GetWindowRect(c, &r);	// a dropdown combo reports its closed height
			MapWindowPoints(NULL, p, (POINT*)&r, 2);
			bottom = max(bottom, (int)r.bottom);
		}
	}
	if (bottom <= 0)
		return;

	int h = PREF_TABS_H + 1 + bottom + 24 + PREF_FOOTER_H;
	h = max(360, min(h, PREF_H));
	int delta = h - g_prefH;
	if (!delta)
		return;
	g_prefH = h;

	RECT wr;
	GetWindowRect(dlg, &wr);
	SetWindowPos(dlg, NULL, wr.left, wr.top - delta / 2, wr.right - wr.left, wr.bottom - wr.top + delta,
		SWP_NOZORDER | SWP_NOACTIVATE);

	const int footer[] = { IDOK, IDCANCEL, IDAPPLY, IDC_PREF_DEFAULTS };
	for (int id : footer)
	{
		HWND b = GetDlgItem(dlg, id);
		if (!b)
			continue;
		RECT r;
		GetWindowRect(b, &r);
		MapWindowPoints(NULL, dlg, (POINT*)&r, 2);
		SetWindowPos(b, NULL, r.left, r.top + delta, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
	}
	for (HWND p : pages)
		if (p)
			Pref_PlacePage(p);
	KeysPanel::Place(Pref_KeysRect());
	InvalidateRect(dlg, NULL, TRUE);
}

/*
============
ConfigDlgProc
============
*/
INT_PTR CALLBACK ConfigDlgProc(HWND hwndDlg, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
	INT_PTR themed;
	if (Theme::Dialog(hwndDlg, uMsg, wParam, lParam, themed))
		return themed;

	switch (uMsg)
	{
	case WM_INITDIALOG:
		hwndCfg = hwndDlg;
		GetCurrentDirectory(MAX_PATH, g_szCurrentDirectory);
		Pref_LayoutFrame(hwndDlg);
		WndCfg_CreateWnd(hwndDlg);
		Pref_FitHeight(hwndDlg);
		return TRUE;

	case WM_PAINT:
	{
		PAINTSTRUCT ps;
		HDC dc = BeginPaint(hwndDlg, &ps);
		Pref_PaintFrame(hwndDlg, dc);
		EndPaint(hwndDlg, &ps);
		return TRUE;
	}
	case WM_LBUTTONDOWN:
	{
		int tab = Pref_TabAt((short)LOWORD(lParam), (short)HIWORD(lParam));
		if (tab >= 0)
			WndCfg_ListSel(tab);
		return TRUE;
	}
	case WM_MOUSEMOVE:
	{
		int tab = Pref_TabAt((short)LOWORD(lParam), (short)HIWORD(lParam));
		if (tab != prefTabHot)
		{
			prefTabHot = tab;
			Pref_InvalidateTabs();
			TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, hwndDlg, 0 };
			TrackMouseEvent(&tme);
		}
		return TRUE;
	}
	case WM_MOUSELEAVE:
		if (prefTabHot >= 0)
		{
			prefTabHot = -1;
			Pref_InvalidateTabs();
		}
		return TRUE;

	case WM_COMMAND:
		switch (LOWORD(wParam))
		{
		case IDC_PREF_DEFAULTS:
			WndCfg_RestoreDefaults();
			return TRUE;
		case IDOK:
			if (g_needApply)
			{
				qecfgEditor_t cfgEd = g_cfgEditor;
				qecfgUI_t cfgUI = g_cfgUI;
				qecfgProject_t cfgProj;
				qecfgColors_t cfgColor;
				cfgContext_t cfgCtx(cfgEd, cfgUI, cfgProj, cfgColor);
				WndCfg_WndToConfig(cfgCtx);
				if (!WndCfg_VerifyConfig(cfgCtx))
					return TRUE;	// stay open on errors
				WndCfg_ApplyToConfig(cfgCtx);
				WndMain_UpdateWindows(W_SCENE | W_TEXTURE);
				WndMain_ForceUpdateWindows(W_SCENE);
			}
			EndDialog(hwndDlg, 0);
			WndCfg_CheckProjectAlteration();
			g_noProject = false;
			return TRUE;
		case IDCANCEL:	// Cancel, Esc: drop unapplied changes
			EndDialog(hwndDlg, 0);
			WndCfg_CheckProjectAlteration();
			g_noProject = false;
			return TRUE;
		case IDAPPLY:
			WndCfg_OnApply();
			WndMain_ForceUpdateWindows(W_SCENE);
			return TRUE;
		case IDCLOSE:
			if (!WndCfg_OnClose())
				return TRUE;
			EndDialog(hwndDlg, 0);
			WndCfg_CheckProjectAlteration();
			g_noProject = false;
			return TRUE;
		case IDC_CONFIG_LIST:
			switch (HIWORD(wParam))
			{
			case LBN_SELCHANGE:
				WndCfg_ListSel(hwndDlg);
				return TRUE;
			}
		}
		return FALSE;
	case WM_CLOSE:
		EndDialog(hwndDlg, 0);
		WndCfg_CheckProjectAlteration();
		g_noProject = false;
		return TRUE;
	}
	return FALSE;
}



void DoConfigWindow()
{
	g_noProject = false;
	g_cfgNeedReload = false;
	DialogBox(g_qeglobals.d_hInstance, MAKEINTRESOURCE(IDD_CONFIG), g_hwndMain, ConfigDlgProc);
	KeysPanel::Destroy();
}

void DoConfigWindowProject()
{
	WndSplash_Destroy();
	g_noProject = true;
	g_cfgNeedReload = false;
	DialogBox(g_qeglobals.d_hInstance, MAKEINTRESOURCE(IDD_CONFIG), g_hwndMain, ConfigDlgProc);
	KeysPanel::Destroy();
}
