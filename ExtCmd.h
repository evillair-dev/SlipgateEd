//==============================
//	ExtCmd.h
//==============================
// One-stop registry for new menu commands + shortcuts, so a feature touches
// ONE .cpp file instead of resource.h + .rc + WndMain_Menu.cpp + accelerators.
//
// In any .cpp:
//	static Ext::Reg r1({ "Tools", "Dump Selection to Console", "Ctrl+Shift+D",
//		[]{ ... },				// run
//		nullptr });				// optional: enabled check
//
// The id (42000+) is assigned automatically. The item is appended to the end
// of the named top-level menu. Shortcuts that clash with a built-in one are
// reported in the console (the built-in wins).
// Existing menu items/shortcuts are NOT affected by this.

#pragma once

#include <windows.h>
#include <functional>

namespace Ext
{
	struct Def
	{
		const char *menu;		// top-level menu name, '&' ignored: "Tools", "File", "Edit"...
		const char *label;		// menu text
		const char *key;		// "Ctrl+Alt+K", "F9", "Shift+Ctrl+7", or nullptr
		std::function<void()> run;
		std::function<bool()> enabled;	// optional, null = always enabled
		const char *sub = nullptr;		// optional: put the item in a submenu of that name (made on demand; in File it sits above Exit)
		std::function<bool()> checked;	// optional: shows a checkmark when it returns true
	};

	int		Add(const Def &d);		// returns the command id
	bool	Command(int id);		// run it; false if id isn't an Ext command
	void	InstallMenus(HMENU bar);	// once, after the main menu exists
	void	UpdateMenus(HMENU bar);		// refresh enabled/disabled state
	bool	Translate(HWND wnd, MSG *msg, HACCEL builtin);	// after the built-in accelerators

	struct Reg { Reg(const Def &d) { Add(d); } };
}
