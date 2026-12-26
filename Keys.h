//==============================
//	Keys.h
//==============================
// The one table of keyboard shortcuts (Keys.cpp). It feeds the accelerators, the keys the views
// handle themselves, the shortcut texts in the menus and Help > Key Commands.
//
// A new shortcut for a command = one line in s_binds, or the key text of an Ext::Reg (ExtCmd.h).

#pragma once

#include <windows.h>
#include <string>
#include <vector>

// things only a key does, no WM_COMMAND: see s_acts
enum
{
	K_FIRST = 42600,
	K_CAMFORWARD = K_FIRST, K_CAMBACK, K_CAMTURNLEFT, K_CAMTURNRIGHT, K_CAMUP, K_CAMDOWN,
	K_CAMLOOKUP, K_CAMLOOKDOWN, K_CAMLEFT, K_CAMRIGHT,
	K_TEXUP, K_TEXDOWN, K_TEXLEFT, K_TEXRIGHT,
	K_TEXTALLER, K_TEXSHORTER, K_TEXWIDER, K_TEXNARROWER,
	K_TEXROT1, K_TEXROTM1, K_TEXROT15, K_TEXROTM15,
	K_GROWANY, K_SHRINKANY,
	K_GIZMO, K_PIVOT, K_PIVOTCLEAR,
};

namespace Keys
{
	// where a shortcut is handled, which decides when it works
	enum Route : BYTE
	{
		APP,	// accelerator: before the views and tools see the key, exact modifiers, off while typing in a panel
		VIEW,	// a key press the views and tools let through (QE_KeyDown). Plain letters and most Shift+letters
				// belong here: as accelerators they would be taken from text fields
		TOOL,	// handled in a tool's own code, listed for the texts only
	};

	struct Bind
	{
		int			cmd;		// a WM_COMMAND id or K_...
		WORD		vk;
		BYTE		mods;		// FSHIFT | FCONTROL | FALT that must be down
		BYTE		any;		// VIEW: modifiers that don't matter
		Route		route;
		bool		repeat;		// VIEW: runs again while the key is held
		const char *show;		// shown instead of the key's own name
	};

	struct Command
	{
		int			id;
		std::string	name;		// "Save As..."
		std::string	path;		// "File", "Edit", "View > Zoom"... or "Keyboard" if it's in no menu
	};

	bool		Down(int vk, bool repeat);		// VIEW keys; true if the key means something here
	HACCEL		Accelerators();					// APP keys, for TranslateAccelerator
	void		Add(int cmd, const char *label, const char *key);	// an Ext command's key, "Ctrl+Shift+K"

	std::string	Text(const Bind &b);			// "Ctrl+Shift+S"
	std::string	Text(int cmd);					// a command's first shortcut, "" if none
	std::string	TextAll(int cmd);				// "M / Alt+M"
	std::string	TextOf(const std::vector<int> &cmds);	// "Ctrl+X / C / V"
	std::string	ExtList();						// Key Commands lines of the Ext commands

	void		LabelMenu(HMENU menu, bool add);	// shortcut texts from the table; add: also where the item has none
	std::vector<Command> Commands();			// everything a key can be given to: all menu commands, with or without a shortcut, and K_...
}
