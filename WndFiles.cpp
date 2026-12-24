/*
======================================================================

FILE DIALOGS

======================================================================
*/

#include "pre.h"
#include "qe3.h"
#include "strlib.h"
#include "WndFiles.h"
#include "Theme.h"

#include "map.h"
#include "SafeSave.h"
#include "Command.h"
#include "FilePick.h"

/*
==================
the secret rules for making windows open the file dialog where you want:

- lpstrInitialDir is used by windows to track when the user navigated away from
	that dir in a previous file dialog, so the dialog initializes there first
- lpstrFile receives the filename chosen in the dialog but can start with a
	filename already in it, so the dialog initializes there next
- lspstrInitialDir itself is used if the first two yield nothing
- ending a dir path with a trailing slash is bad and counts as no input!
- using unix style slashes is bad and counts as no input!
==================
*/

/*
==================
ConfirmModified
==================
*/
bool ConfirmModified()
{
	const std::string autosave = SafeSave::AutosavePath(g_map.hasFilename, g_map.name, g_project.autosaveFile);
	if (!g_cmdQueue.IsModified())
	{
		SafeSave::Remove(autosave);
		return true;
	}

	switch (Theme::Message(g_hwndMain, 
		_S("Save Changes to %s?") << (g_map.name.empty() ? "untitled" : g_map.name), 
		"SlipgateEd",
		MB_YESNOCANCEL | MB_ICONEXCLAMATION))
	{
	case IDYES:
		QE_SaveMap();
		return !g_cmdQueue.IsModified();	// Save As was cancelled: nothing is saved, so stay
	case IDNO:
		SafeSave::Remove(autosave);	// discarded on purpose: don't offer it back
		return true;
	case IDCANCEL:
		return false;
	}
	return true;
}


static const char szMapFilter[32] = "Quake Map (*.map)\0*.map\0\0";	// filter string for map files

bool Dlg_FileCommon(std::string& sel, const char* _dir, const char* _filter, const char* _title, DWORD flags, bool save)
{
	// the dialog's own defaults cover what the old OFN_ flags asked for
	return FilePick::Show(g_hwndMain, save ? FilePick::SAVE : FilePick::OPEN, sel, _dir, _filter, _title);
}

bool Dlg_FileOpen(std::string& sel, const char* _dir, const char* _filter, const char* _title, DWORD flags)
{
	return Dlg_FileCommon(sel, _dir, _filter, _title, flags, false);
}
bool Dlg_FileSave(std::string& sel, const char* _dir, const char* _filter, const char* _title, DWORD flags)
{
	return Dlg_FileCommon(sel, _dir, _filter, _title, flags, true);
}

/*
==================
Dlg_MapOpen
==================
*/
void Dlg_MapOpen()
{
	std::string mapfile, mappath;

	if (g_map.hasFilename)
		mapfile = g_map.name;

	// windows requires this path to not end with a trailing slash
	mappath = g_project.mapPath.substr(0, g_project.mapPath.length() - 1);

	if (!Dlg_FileOpen(mapfile,
		mappath.data(),
		szMapFilter,
		"Open Map",
		OFN_SHOWHELP | OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST))
		return;

	// Add the file to MRU
	WndMain_AddMRUItem(mapfile.data());

	// Open the file
	g_map.Load(mapfile);
}

/*
==================
Dlg_MapImport
==================
*/
void Dlg_MapImport()
{
	std::string mapfile, mappath;

	if (g_map.hasFilename)
		mapfile = g_map.name;

	// windows requires this path to not end with a trailing slash
	mappath = g_project.mapPath.substr(0, g_project.mapPath.length() - 1);

	if (!Dlg_FileOpen(mapfile,
		mappath.data(),
		szMapFilter,
		"Import Map",
		OFN_SHOWHELP | OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST))
		return;

	// Open the file.
	g_map.ImportFromFile(mapfile);
}

/*
==================
Dlg_MapSaveAs
==================
*/
bool Dlg_MapSaveAs()
{
	std::string mapfile, mappath;

	if (g_map.hasFilename)
		mapfile = g_map.name;

	// windows requires this path to not end with a trailing slash
	mappath = g_project.mapPath.substr(0, g_project.mapPath.length() - 1);

	if (!Dlg_FileSave(mapfile,
		mappath.data(),
		szMapFilter,
		"Save Map As",
		OFN_SHOWHELP | OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST | OFN_OVERWRITEPROMPT))
		return false;

	DefaultExtension(mapfile, ".map");
	g_map.name = mapfile;
	g_map.hasFilename = true;

	// Add the file to MRU
	WndMain_AddMRUItem(mapfile.data());

	return true;
}

/*
==================
Dlg_MapExport
==================
*/
void Dlg_MapExport()
{
	std::string mapfile, mappath;

	if (g_map.hasFilename)
		mapfile = g_map.name;

	// windows requires this path to not end with a trailing slash
	mappath = g_project.mapPath.substr(0, g_project.mapPath.length() - 1);

	if (!Dlg_FileSave(mapfile,
		mappath.data(),
		szMapFilter,
		"Export Map",
		OFN_SHOWHELP | OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST | OFN_OVERWRITEPROMPT))
		return;

	DefaultExtension(mapfile, ".map");

	g_map.SaveSelection(mapfile);	// ignore region
}
