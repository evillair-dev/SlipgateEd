//==============================
//	ExtCmd.cpp
//==============================

#include "pre.h"
#include "qe3.h"
#include "ExtCmd.h"
#include "Log.h"
#include "Exceptions.h"
#include <vector>
#include <string>

namespace Ext
{
	static const int ID_FIRST = 42000;
	static const int ID_LAST = 42499;

	struct Item { Def def; int id; std::string menuName; bool installed; };

	// function-local so static Reg objects in other files can register before main
	static std::vector<Item> &Items()
	{
		static std::vector<Item> items;
		return items;
	}

	static std::string Plain(const char *s)	// strip '&' and anything after a tab
	{
		std::string out;
		for (; s && *s && *s != '\t'; s++)
			if (*s != '&')
				out += *s;
		return out;
	}

	int Add(const Def &d)
	{
		int id = ID_FIRST + (int)Items().size();
		if (id > ID_LAST)
			return 0;
		Items().push_back({ d, id, Plain(d.menu), false });
		return id;
	}

	bool Command(int id)
	{
		if (id < ID_FIRST || id > ID_LAST)
			return false;
		for (auto &it : Items())
		{
			if (it.id != id)
				continue;
			if (!it.def.run)
				return true;
			try {
				it.def.run();
			}
			catch (qe3_exception &e) {
				Log::Warning((std::string(it.def.label) + ": " + e.what() + "\n").c_str());
			}
			catch (std::exception &e) {
				Log::Warning((std::string(it.def.label) + " failed: " + e.what() + "\n").c_str());
			}
			return true;
		}
		return false;
	}

	// "Ctrl+Shift+D" -> virtual key + modifiers. false if unparseable.
	static bool ParseKey(const char *text, WORD &vk, BYTE &mods)
	{
		vk = 0;
		mods = FVIRTKEY | FNOINVERT;
		std::string s = text, tok;
		s += '+';
		for (char c : s)
		{
			if (c != '+') { tok += c; continue; }
			if (tok.empty()) continue;
			std::string t;
			for (char x : tok) t += (char)toupper((unsigned char)x);
			if (t == "CTRL")		mods |= FCONTROL;
			else if (t == "ALT")	mods |= FALT;
			else if (t == "SHIFT")	mods |= FSHIFT;
			else if (t.size() == 1 && ((t[0] >= 'A' && t[0] <= 'Z') || (t[0] >= '0' && t[0] <= '9')))
				vk = (WORD)t[0];
			else if (t.size() >= 2 && t[0] == 'F' && atoi(t.c_str() + 1) >= 1 && atoi(t.c_str() + 1) <= 12)
				vk = (WORD)(VK_F1 + atoi(t.c_str() + 1) - 1);
			else if (t == "DEL" || t == "DELETE")	vk = VK_DELETE;
			else if (t == "INS" || t == "INSERT")	vk = VK_INSERT;
			else if (t == "HOME")	vk = VK_HOME;
			else if (t == "END")	vk = VK_END;
			else if (t == "PGUP")	vk = VK_PRIOR;
			else if (t == "PGDN")	vk = VK_NEXT;
			else
				return false;
			tok.clear();
		}
		return vk != 0;
	}

	static HACCEL s_accel = nullptr;
	static bool s_accelBuilt = false;

	void InstallMenus(HMENU bar)
	{
		if (!bar)
			return;
		int n = GetMenuItemCount(bar);
		for (auto &it : Items())
		{
			if (it.installed)
				continue;
			for (int i = 0; i < n; i++)
			{
				char buf[128] = "";
				GetMenuStringA(bar, i, buf, sizeof(buf), MF_BYPOSITION);
				if (_stricmp(Plain(buf).c_str(), it.menuName.c_str()))
					continue;
				HMENU sub = GetSubMenu(bar, i);
				if (!sub)
					continue;
				if (it.def.sub && *it.def.sub)
				{	// a named submenu: found by its text, else made (File: just above the last item, Exit)
					HMENU pop = nullptr;
					const int cnt = GetMenuItemCount(sub);
					for (int k = 0; k < cnt && !pop; k++)
					{
						char nb[128] = "";
						GetMenuStringA(sub, k, nb, sizeof(nb), MF_BYPOSITION);
						if (!_stricmp(Plain(nb).c_str(), it.def.sub))
							pop = GetSubMenu(sub, k);
					}
					if (!pop)
					{
						pop = CreatePopupMenu();
						if (!_stricmp(it.menuName.c_str(), "File") && cnt > 0)
						{
							InsertMenuA(sub, cnt - 1, MF_BYPOSITION | MF_POPUP | MF_STRING, (UINT_PTR)pop, it.def.sub);
							InsertMenuA(sub, cnt, MF_BYPOSITION | MF_SEPARATOR, 0, nullptr);	// its own block
						}
						else
						{
							AppendMenuA(sub, MF_SEPARATOR, 0, nullptr);
							AppendMenuA(sub, MF_POPUP | MF_STRING, (UINT_PTR)pop, it.def.sub);
						}
					}
					std::string lab = it.def.label;
					if (it.def.key && *it.def.key)
						lab += std::string("\t") + it.def.key;
					AppendMenuA(pop, MF_STRING, it.id, lab.c_str());
					it.installed = true;
					break;
				}
				// one separator before the first Ext item of this menu
				bool first = true;
				for (auto &o : Items())
					if (&o != &it && o.installed && o.menuName == it.menuName)
						first = false;
				if (first)
					AppendMenuA(sub, MF_SEPARATOR, 0, nullptr);
				std::string label = it.def.label;
				if (it.def.key && *it.def.key)
					label += std::string("\t") + it.def.key;
				AppendMenuA(sub, MF_STRING, it.id, label.c_str());
				it.installed = true;
				break;
			}
			if (!it.installed)
				Log::Warning((std::string("Ext command '") + it.def.label + "': no menu named '" + it.def.menu + "'\n").c_str());
		}
		s_accelBuilt = false;	// rebuild shortcuts on next use
	}

	void UpdateMenus(HMENU bar)
	{
		if (!bar)
			return;
		for (auto &it : Items())
		{
			if (it.installed && it.def.enabled)
				EnableMenuItem(bar, it.id, it.def.enabled() ? MF_ENABLED : MF_GRAYED);
			if (it.installed && it.def.checked)
				CheckMenuItem(bar, it.id, MF_BYCOMMAND | (it.def.checked() ? MF_CHECKED : MF_UNCHECKED));
		}
	}

	static void BuildAccel(HACCEL builtin)
	{
		s_accelBuilt = true;
		if (s_accel)
		{
			DestroyAcceleratorTable(s_accel);
			s_accel = nullptr;
		}
		std::vector<ACCEL> own;
		std::vector<ACCEL> base;
		if (builtin)
		{
			int cnt = CopyAcceleratorTableA(builtin, nullptr, 0);
			if (cnt > 0)
			{
				base.resize(cnt);
				CopyAcceleratorTableA(builtin, base.data(), cnt);
			}
		}
		for (auto &it : Items())
		{
			if (!it.installed || !it.def.key || !*it.def.key)
				continue;
			ACCEL a = {};
			WORD vk; BYTE mods;
			if (!ParseKey(it.def.key, vk, mods))
			{
				Log::Warning((std::string("Ext command '") + it.def.label + "': bad shortcut '" + it.def.key + "'\n").c_str());
				continue;
			}
			bool clash = false;
			for (auto &b : base)
				if (b.key == vk && (b.fVirt & (FCONTROL | FALT | FSHIFT)) == (mods & (FCONTROL | FALT | FSHIFT)))
					clash = true;
			for (auto &o : own)
				if (o.key == vk && (o.fVirt & (FCONTROL | FALT | FSHIFT)) == (mods & (FCONTROL | FALT | FSHIFT)))
					clash = true;
			if (clash)
			{
				Log::Warning((std::string("Ext command '") + it.def.label + "': shortcut " + it.def.key + " is already used\n").c_str());
				continue;
			}
			a.fVirt = mods;
			a.key = vk;
			a.cmd = (WORD)it.id;
			own.push_back(a);
		}
		if (!own.empty())
			s_accel = CreateAcceleratorTableA(own.data(), (int)own.size());
	}

	bool Translate(HWND wnd, MSG *msg, HACCEL builtin)
	{
		if (!s_accelBuilt)
			BuildAccel(builtin);
		return s_accel && TranslateAcceleratorA(wnd, s_accel, msg);
	}
}
