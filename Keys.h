//==============================
//	Keys.h
//==============================
// The one table of keyboard shortcuts (Keys.cpp). It feeds the accelerators, the keys the views
// handle themselves, the shortcut texts in the menus and Help > Key Commands.
//
// A new shortcut for a command = one line in s_binds, or the key text of an Ext::Reg (ExtCmd.h).
// What the user changes in Preferences > Shortcuts lies over the table, for each command its own keys.

#pragma once

#include <windows.h>
#include <map>
#include <string>
#include <vector>

// things only a key does: see s_acts. New ones go at the end: changed shortcuts are saved by these numbers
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
	K_ROT45, K_ROTM45,
	K_END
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

	struct Key
	{
		WORD		vk;
		BYTE		mods;
		bool operator==(const Key &k) const { return vk == k.vk && mods == k.mods; }
	};
	typedef std::map<int, std::vector<Key>> Edits;	// the commands whose shortcuts aren't the table's, with all their keys

	bool		Down(int vk, bool repeat);		// VIEW keys; true if the key means something here
	HACCEL		Accelerators();					// APP keys, for TranslateAccelerator
	void		Add(int cmd, const char *label, const char *key);	// an Ext command's key, "Ctrl+Shift+K"

	bool		OnCommand(int id, bool fromKey);	// WM_COMMAND first comes here: true if it was a K_... or done as one
	bool		Exact();						// the flip or rotate now running came from a shortcut the user made:
	int			Angle();						// its modifiers mean nothing more; the angle, 0 to go by the modifiers

	// changing shortcuts: work on a copy of Current(), then Apply it
	const Edits	&Current();
	void		Apply(const Edits &e);			// use these from now on, menus included
	std::string	Save();							// the current ones as text for the settings file, "" when none is changed
	void		Load(const std::string &text);
	std::vector<Bind> Of(int cmd, const Edits &e);	// a command's keys, first the one the menus show
	void		Set(Edits &e, int cmd, const std::vector<Key> &keys);
	std::vector<int> Users(const Key &k, int cmd, const Edits &e);	// the other commands that have this key
	bool		Fixed(const Bind &b);			// Space and Esc stay as they are
	const char *Refuse(const Key &k);			// why the key can't be used, or null

	std::string	Text(const Key &k);
	std::string	Text(const Bind &b);			// "Ctrl+Shift+S"
	std::string	Text(int cmd);					// a command's first shortcut, "" if none
	std::string	TextAll(int cmd);				// "M / Alt+M"
	std::string	TextOf(const std::vector<int> &cmds);	// "Ctrl+X / C / V"
	std::string	ExtList();						// Key Commands lines of the Ext commands
	std::string	Tab(int cmd);					// "\tCtrl+R" for a menu item, "" if the command has no key
	std::string	Tip(int cmd, const char *text);	// a tooltip with the command's key at its end, in place of a typed one

	void		LabelMenu(HMENU menu, bool add);	// shortcut texts from the table; add: also where the item has none
	std::vector<Command> Commands();			// everything a key can be given to: all menu commands, with or without a shortcut, and K_...
}
