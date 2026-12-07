//==============================
//	EntFilter.cpp
//==============================

#include "pre.h"
#include "qe3.h"
#include "entclass.h"
#include "WndMain.h"
#include "resource.h"
#include "EntFilter.h"

#include <map>
#include <set>
#include <string>
#include <vector>
#include <algorithm>

extern std::string g_hiddenEntCats;	// comma separated category names, saved in the settings file (config.cpp)

namespace EntFilter
{
	namespace
	{
		struct Cat { std::string name, label; int legacyFlag; };	// legacyFlag: the existing view-filter bit this category uses
		std::vector<Cat> cats;

		std::string Prefix(const std::string &cls)
		{
			std::string p = cls.substr(0, cls.find('_'));
			for (char &c : p)
				c = (char)tolower((unsigned char)c);
			return p;
		}

		bool InSet(const std::string &name)
		{
			const std::string list = "," + g_hiddenEntCats + ",";
			return list.find("," + name + ",") != std::string::npos;
		}

		void SetHidden(const std::string &name, bool hide)
		{
			std::vector<std::string> names;
			size_t at = 0;
			while (at <= g_hiddenEntCats.size())
			{
				size_t comma = g_hiddenEntCats.find(',', at);
				if (comma == std::string::npos)
					comma = g_hiddenEntCats.size();
				const std::string s = g_hiddenEntCats.substr(at, comma - at);
				if (!s.empty() && s != name)
					names.push_back(s);
				at = comma + 1;
			}
			if (hide)
				names.push_back(name);
			g_hiddenEntCats.clear();
			for (const std::string &s : names)
				g_hiddenEntCats += (g_hiddenEntCats.empty() ? "" : ",") + s;
		}

		bool IsHidden(const Cat &c)
		{
			return c.legacyFlag ? (g_cfgUI.ViewFilter & c.legacyFlag) != 0 : InSet(c.name);
		}

		int CatOf(const EntClass *ec)
		{
			const std::string p = Prefix(ec->name);
			for (size_t i = 0; i < cats.size(); i++)
				if (cats[i].name == p)
					return (int)i;
			return (int)cats.size() - 1;	// Others
		}

		void Mark()
		{
			for (auto it = EntClass::cbegin(); it != EntClass::cend(); ++it)
			{
				EntClass *ec = *it;
				ec->showFlags &= ~EFL_CATHIDDEN;
				if (ec->name == "worldspawn" || cats.empty())
					continue;	// the world itself is never hidden here
				const Cat &c = cats[CatOf(ec)];
				if (!c.legacyFlag && InSet(c.name))
					ec->showFlags |= EFL_CATHIDDEN;
			}
			g_cfgUI.ViewFilter |= EFL_CATHIDDEN;	// stays on: the per-class bit above decides
			g_cfgUI.ViewFilter &= ~EFL_PLAYERSTART;	// the old separate Player Starts toggle is gone (they hide with Info)
		}
	}

	void Apply()
	{
		std::map<std::string, int> counts;
		for (auto it = EntClass::cbegin(); it != EntClass::cend(); ++it)
			if ((*it)->name != "worldspawn")
				counts[Prefix((*it)->name)]++;
		cats.clear();
		for (const auto &kv : counts)
			if (kv.second >= 3)
			{
				Cat c;
				c.name = kv.first;
				c.label = kv.first;
				c.label[0] = (char)toupper((unsigned char)c.label[0]);
				if (kv.first == "item" || kv.first == "light" || kv.first == "monster" || kv.first == "trigger" || kv.first == "weapon")
					c.label += "s";
				c.legacyFlag = kv.first == "monster" ? EFL_MONSTER : kv.first == "light" ? EFL_LIGHT : kv.first == "trigger" ? EFL_TRIGGER : 0;
				cats.push_back(c);
			}
		cats.push_back({ "others", "Others", 0 });
		Mark();
	}

	namespace
	{
		bool IsCatId(UINT id) { return id == ID_FILTER_CATEGORIES || (id >= (UINT)FIRST_ID && id < (UINT)FIRST_ID + MAX_CATS); }

		bool Find(HMENU menu, HMENU &found, int &pos)
		{
			const int n = GetMenuItemCount(menu);
			for (int i = 0; i < n; i++)
			{
				if (IsCatId(GetMenuItemID(menu, i)))
				{
					found = menu;
					pos = i;
					return true;
				}
				if (HMENU sub = GetSubMenu(menu, i))
					if (Find(sub, found, pos))
						return true;
			}
			return false;
		}
	}

	void FillMenu(HMENU menu)
	{
		HMENU where = NULL;
		int pos = 0;
		if (!menu || !Find(menu, where, pos))
			return;
		while (pos < GetMenuItemCount(where) && IsCatId(GetMenuItemID(where, pos)))
			DeleteMenu(where, pos, MF_BYPOSITION);
		for (size_t i = 0; i < cats.size() && i < MAX_CATS; i++)
		{
			const std::string text = "Show " + cats[i].label;
			InsertMenuA(where, pos + (int)i, MF_BYPOSITION | MF_STRING | (IsHidden(cats[i]) ? 0 : MF_CHECKED), FIRST_ID + (UINT)i, text.c_str());
		}
		if (cats.empty())
			InsertMenuA(where, pos, MF_BYPOSITION | MF_STRING | MF_GRAYED, ID_FILTER_CATEGORIES, "Entity categories (no entity definitions)");
	}

	bool Command(int id)
	{
		if (id < FIRST_ID || id >= FIRST_ID + MAX_CATS)
			return false;
		const size_t i = (size_t)(id - FIRST_ID);
		if (i >= cats.size())
			return true;
		if (cats[i].legacyFlag)
			g_cfgUI.ViewFilter ^= cats[i].legacyFlag;
		else
			SetHidden(cats[i].name, !InSet(cats[i].name));
		Mark();
		WndMain_UpdateToggleBand();
		WndMain_UpdateWindows(W_SCENE | W_TARGETGRAPH);
		return true;
	}
}
