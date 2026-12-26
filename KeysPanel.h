//==============================
//	KeysPanel.h
//	Preferences > Shortcuts: every command with its keys, to search and change (the table is Keys.cpp)
//==============================

#pragma once

#include <windows.h>
#include "Keys.h"

namespace KeysPanel
{
	void	Create(HWND dlg, const RECT &r, bool *changed);	// the list itself is made by the first Show; *changed is set when a key is
	void	Place(const RECT &r);
	void	Show(bool on);
	void	RestoreDefaults();
	const Keys::Edits *Edited();	// the shortcuts as they are in the list, null if the tab was never opened
	void	Destroy();				// after the dialog is gone
}
