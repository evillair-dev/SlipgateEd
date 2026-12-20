//==============================
//	Prefabs.h
//==============================
// Prefab library: .map snippets in a "prefabs" folder next to the exe (subfolders
// become submenus). Saved from the selection (same text as Copy, so groups and
// textures come along), inserted as one undo step.

#pragma once

#include <windows.h>
#include <string>
#include "mathlib.h"

namespace Prefabs
{
	enum {
		CMD_BASE = 52000,	// + index into the listed prefabs
		CMD_MAX = 400,
		CMD_SAVE = 52500,
		CMD_OPEN = 52501
	};

	HMENU	BuildMenu();	// popup: Save / Open Folder / the list; caller appends it as a submenu
	bool	IsCmd(int id);	// one of the ids above
	bool	Run(int id, std::string *insertText);	// Save/Open run here; for a prefab, its text comes back and false is returned
	void	OnInitMenuPopup(HMENU bar, HMENU popup);	// keeps a "Prefabs" submenu at the end of the Tools menu, listed fresh each time it opens
	void	MainMenuCommand(int id);	// a prefab or Save/Open picked from the Tools menu: inserted at the centre of the 3D view
	void	Insert2D(const std::string &text, const vec3 &org, int axis);	// at org in a 2D view's plane, bottom on the work plane
}
