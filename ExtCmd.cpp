//==============================
//	ExtCmd.cpp
//==============================

#include "pre.h"
#include "qe3.h"
#include "ExtCmd.h"
#include "Keys.h"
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

	const char *Label(int id)
	{
		for (auto &it : Items())
			if (it.id == id)
				return it.def.label;
		return nullptr;
	}

	int Find(const std::string &label)
	{
		for (auto &it : Items())
			if (label == it.def.label)
				return it.id;
		return 0;
	}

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
		for (auto &it : Items())
			if (it.installed && it.def.key && *it.def.key)
				Keys::Add(it.id, it.def.label, it.def.key);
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
}
