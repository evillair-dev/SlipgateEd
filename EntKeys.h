//==============================
//	EntKeys.h
//	keys the stock Quake game code reads, for "show default properties"
//	the .def files don't list these in a way a program can read
//==============================
#ifndef __ENTKEYS_H__
#define __ENTKEYS_H__

#include <string>
#include <vector>

inline std::vector<std::string> EntKeys_ForClass(const std::string &name)
{
	struct entry_t { const char *prefix, *keys; };
	// first match wins, so longer names come before their prefixes
	static const entry_t table[] = {
		{ "worldspawn", "_minlight _sun_mangle _sunlight message sounds wad worldtype" },
		{ "light", "_color angle delay light mangle style target targetname wait" },
		{ "func_door_secret", "angle dmg message sounds t_length t_width target targetname wait" },
		{ "func_door", "angle delay dmg health killtarget lip message sounds speed target targetname wait" },
		{ "func_button", "angle delay health killtarget lip message sounds speed target targetname wait" },
		{ "func_plat", "height sounds speed targetname" },
		{ "func_train", "dmg sounds speed target targetname" },
		{ "func_wall", "targetname" },
		{ "func_detail", "_minlight _phong _shadow" },
		{ "trigger_changelevel", "map target targetname" },
		{ "trigger_counter", "count delay killtarget message target targetname" },
		{ "trigger_hurt", "dmg targetname" },
		{ "trigger_push", "angle speed targetname" },
		{ "trigger_teleport", "target targetname" },
		{ "trigger_", "angle delay health killtarget message sounds target targetname wait" },
		{ "monster_", "angle delay killtarget target targetname" },
		{ "item_", "delay killtarget message target targetname" },
		{ "weapon_", "delay killtarget message target targetname" },
		{ "path_corner", "target targetname" },
		{ "info_notnull", "killtarget nextthink noise spawnflags target targetname think touch use" },
		{ "info_null", "targetname" },
		{ "info_teleport_destination", "angle targetname" },
		{ "info_intermission", "mangle" },
		{ "info_player", "angle" },
		{ "trap_", "angle nextthink speed targetname wait" },
	};

	std::vector<std::string> keys;
	for (const entry_t &e : table)
	{
		if (name.compare(0, strlen(e.prefix), e.prefix) != 0)
			continue;
		std::string list(e.keys);
		for (size_t at = 0; at < list.size();)
		{
			size_t end = list.find(' ', at);
			if (end == std::string::npos)
				end = list.size();
			keys.push_back(list.substr(at, end - at));
			at = end + 1;
		}
		break;
	}
	return keys;
}

#endif
