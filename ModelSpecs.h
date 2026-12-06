#pragma once
//==============================
//	ModelSpecs.h
//
//	the model() part of .fgd class definitions: which file an entity class wears,
//	with its frame and skin, optionally chosen by spawnflags:
//		model({ "path": ":progs/x.mdl", "skin": 2, "frame": 1 })
//		model({{ spawnflags & 8 -> { "path": "progs/end4.mdl" }, ":progs/end1.mdl" }})
//		model("progs/x.mdl")
//	only plain std here; Models.h asks it which file to draw
//==============================

#include <string>
#include <vector>
#include <map>
#include <cstdlib>
#include <cctype>

namespace ModelSpecs
{
	struct Rule
	{
		int mask = 0;			// the rule applies when spawnflags & mask; 0 means always
		std::string path;		// as written, minus a leading ':'
		int frame = 0, skin = 0;
	};

	struct Spec { std::vector<Rule> rules; };

	inline std::map<std::string, Spec> &All()
	{
		static std::map<std::string, Spec> specs;
		return specs;
	}
	inline void Clear() { All().clear(); }
	inline const Spec *Find(const std::string &classname)
	{
		auto it = All().find(classname);
		return it == All().end() ? nullptr : &it->second;
	}

	inline std::string Trim(const std::string &s)
	{
		size_t b = s.find_first_not_of(" \t\r\n"), e = s.find_last_not_of(" \t\r\n");
		return b == std::string::npos ? "" : s.substr(b, e - b + 1);
	}

	// the number after "key": in a { } body, or the default
	inline int JsonInt(const std::string &body, const char *key, int def)
	{
		std::string k = std::string("\"") + key + "\"";
		size_t at = body.find(k);
		if (at == std::string::npos)
			return def;
		at = body.find(':', at + k.size());
		if (at == std::string::npos)
			return def;
		const char *c = body.c_str() + at + 1;
		char *end;
		long v = std::strtol(c, &end, 10);
		return end == c ? def : (int)v;
	}

	inline std::string JsonString(const std::string &body, const char *key)
	{
		std::string k = std::string("\"") + key + "\"";
		size_t at = body.find(k);
		if (at == std::string::npos)
			return "";
		at = body.find(':', at + k.size());
		if (at == std::string::npos)
			return "";
		size_t q = body.find('"', at);
		if (q == std::string::npos)
			return "";
		size_t e = body.find('"', q + 1);
		return e == std::string::npos ? "" : body.substr(q + 1, e - q - 1);
	}

	// "path", or a { } object, into a rule
	inline bool ReadTarget(const std::string &text, Rule &r)
	{
		std::string t = Trim(text);
		if (t.empty())
			return false;
		if (t[0] == '"')
		{
			size_t e = t.find('"', 1);
			if (e == std::string::npos)
				return false;
			r.path = t.substr(1, e - 1);
		}
		else if (t[0] == '{')
		{
			r.path = JsonString(t, "path");
			r.frame = JsonInt(t, "frame", 0);
			r.skin = JsonInt(t, "skin", 0);
		}
		else
			return false;
		if (!r.path.empty() && r.path[0] == ':')
			r.path.erase(0, 1);
		return !r.path.empty();
	}

	// the items of a {{ }} body, split at commas that aren't inside quotes or braces
	inline std::vector<std::string> SplitItems(const std::string &body)
	{
		std::vector<std::string> items;
		std::string cur;
		int depth = 0;
		bool quote = false;
		for (char c : body)
		{
			if (c == '"')
				quote = !quote;
			if (!quote && c == '{')
				depth++;
			if (!quote && c == '}')
				depth--;
			if (!quote && depth == 0 && c == ',')
			{
				items.push_back(cur);
				cur.clear();
				continue;
			}
			cur += c;
		}
		if (!Trim(cur).empty())
			items.push_back(cur);
		return items;
	}

	// the argument text of model(...); false when there's nothing usable in it
	inline bool Parse(const std::string &args, Spec &out)
	{
		std::string a = Trim(args);
		out.rules.clear();
		if (a.size() >= 4 && a[0] == '{' && a[1] == '{')
		{
			size_t e = a.rfind("}}");
			if (e == std::string::npos || e < 2)
				return false;
			for (const std::string &item : SplitItems(a.substr(2, e - 2)))
			{
				Rule r;
				size_t arrow = item.find("->");
				if (arrow != std::string::npos)
				{	// only "spawnflags & N" conditions are understood; others are skipped
					std::string cond = item.substr(0, arrow);
					size_t sf = cond.find("spawnflags"), amp = cond.find('&');
					if (sf == std::string::npos || amp == std::string::npos || cond.find("&&") != std::string::npos)
						continue;
					r.mask = std::atoi(cond.c_str() + amp + 1);
					if (r.mask <= 0)
						continue;
					if (!ReadTarget(item.substr(arrow + 2), r))
						continue;
				}
				else if (!ReadTarget(item, r))
					continue;
				out.rules.push_back(r);
			}
		}
		else
		{
			Rule r;
			if (!ReadTarget(a, r))
				return false;
			out.rules.push_back(r);
		}
		return !out.rules.empty();
	}

	// the rule an entity with these spawnflags wears, or null
	inline const Rule *Pick(const Spec &s, int spawnflags)
	{
		for (const Rule &r : s.rules)
			if (!r.mask || (spawnflags & r.mask))
				return &r;
		return nullptr;
	}

	inline void Set(const std::string &classname, const std::string &args)
	{
		Spec s;
		if (Parse(args, s))
			All()[classname] = s;
		else
			All().erase(classname);
	}
}
