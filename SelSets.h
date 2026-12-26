//==============================
//	SelSets.h
//==============================
// Named selection sets, after 3ds Max: a small name box in the toolbar. Type a name and
// press Enter to save the selection (brushes, entities or faces) under it; pick the name
// from the arrow to select it again. Members are tracked by object id, so sets follow
// moves, edits and undo. Kept per map in sge_maps.cfg like the camera bookmarks (the .map
// stays clean), where members are described by their geometry and found again on load.

#pragma once

#include <windows.h>
#include <string>

namespace SelSets
{
	HWND	CreateBox(HWND parent, HINSTANCE inst, int iconW, int height, int &width);	// the toolbar band: the sets window's icon and the name box
	void	SetCompact(bool compact);	// toolbar on the left or right: just the icon
	bool	Typing(HWND wnd);			// the name box has the keyboard: no shortcuts

	void	SelectionChanged();			// from Selection::HandleChange
	void	Clear();					// a map is closing
	void	Snapshot();					// the map in memory is now the map on disk (just loaded or saved)
	std::string	ToString();				// for sge_maps.cfg
	void	FromString(const std::string &s);	// after the map is loaded and Snapshot
}
