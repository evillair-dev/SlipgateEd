#pragma once
//==============================
//	ModelSpecs.h
//
//	the model() part of .fgd class definitions: which file an entity class wears,
//	with its frame and skin, optionally chosen by spawnflags:
//		model({ "path": ":progs/x.mdl", "skin": 2, "frame": 1 })
//		model({{ spawnflags & 8 -> { "path": "progs/end4.mdl" }, ":progs/end1.mdl" }})
//		model("progs/x.mdl")
//	and TrenchBroom's other forms: unquoted keys, a key's value as the path/skin/frame
//	({ "path": model, "skin": skin }), and "key == value" conditions (style == 3 -> ...)
//	only plain std here; Models.h asks it which file to draw
//==============================

#include <string>
#include <vector>
#include <map>
#include <cstdlib>
#include <cctype>
#include <functional>

namespace ModelSpecs
{
	struct Rule
	{
		int mask = 0;			// the rule applies when spawnflags & mask; 0 means always
		std::string path;		// as written, minus a leading ':'
		int frame = 0, skin = 0;
		std::string condKey, condVal;	// "key == value" (condKey empty: none); "key & N" on another key uses condVal = "&N"
		std::string pathKey, skinKey, frameKey;	// the value comes from this key of the entity
	};

	// the drawn entity's keys, set by the caller around a draw (empty: a preview, no entity)
	inline std::function<std::string(const std::string &)> keyLookup;
	inline std::string Key(const std::string &k) { return keyLookup ? keyLookup(k) : std::string(); }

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

	// a { } object's pairs: keys and string values with or without quotes; value_is_ident marks bare words
	struct Pair { std::string key, value; bool ident; };
	inline std::vector<Pair> ReadObject(const std::string &t)
	{
		std::vector<Pair> out;
		size_t i = t.find('{');
		if (i == std::string::npos)
			return out;
		i++;
		auto skip = [&]() { while (i < t.size() && (isspace((unsigned char)t[i]) || t[i] == ',')) i++; };
		auto word = [&](bool &quoted) {
			std::string w;
			skip();
			quoted = false;
			if (i < t.size() && t[i] == '"')
			{
				quoted = true;
				size_t e = t.find('"', i + 1);
				if (e == std::string::npos) { i = t.size(); return w; }
				w = t.substr(i + 1, e - i - 1);
				i = e + 1;
				return w;
			}
			while (i < t.size() && !isspace((unsigned char)t[i]) && t[i] != ':' && t[i] != ',' && t[i] != '}')
				w += t[i++];
			return w;
		};
		while (i < t.size())
		{
			skip();
			if (i >= t.size() || t[i] == '}')
				break;
			bool q;
			std::string k = word(q);
			skip();
			if (i >= t.size() || t[i] != ':')
				break;
			i++;
			std::string v = word(q);
			const bool number = !v.empty() && (isdigit((unsigned char)v[0]) || v[0] == '-');
			out.push_back({ k, v, !q && !number });
		}
		return out;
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
			for (const Pair &p : ReadObject(t))
			{
				if (p.key == "path")
				{
					if (p.ident) r.pathKey = p.value; else r.path = p.value;
				}
				else if (p.key == "skin")
				{
					if (p.ident) r.skinKey = p.value; else r.skin = std::atoi(p.value.c_str());
				}
				else if (p.key == "frame")
				{
					if (p.ident) r.frameKey = p.value; else r.frame = std::atoi(p.value.c_str());
				}
			}
		}
		else
			return false;
		if (!r.path.empty() && r.path[0] == ':')
			r.path.erase(0, 1);
		return !r.path.empty() || !r.pathKey.empty();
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
				{	// "key & N" and "key == value" conditions; anything fancier (&&, ||) is skipped
					std::string cond = Trim(item.substr(0, arrow));
					if (cond.find("&&") != std::string::npos || cond.find("||") != std::string::npos)
						continue;
					size_t eq = cond.find("=="), amp = cond.find('&');
					if (eq != std::string::npos)
					{
						r.condKey = Trim(cond.substr(0, eq));
						r.condVal = Trim(cond.substr(eq + 2));
						if (r.condVal.size() >= 2 && r.condVal.front() == '"' && r.condVal.back() == '"')
							r.condVal = r.condVal.substr(1, r.condVal.size() - 2);
					}
					else if (amp != std::string::npos)
					{
						const std::string key = Trim(cond.substr(0, amp));
						const int n = std::atoi(cond.c_str() + amp + 1);
						if (n <= 0)
							continue;
						if (key == "spawnflags")
							r.mask = n;
						else
						{
							r.condKey = key;
							r.condVal = "&" + std::to_string(n);
						}
					}
					else
						continue;
					if (r.condKey.empty() && !r.mask)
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

	// the rule an entity with these spawnflags (and keys, through keyLookup) wears, or null
	inline const Rule *Pick(const Spec &s, int spawnflags)
	{
		for (const Rule &r : s.rules)
		{
			if (r.mask && !(spawnflags & r.mask))
				continue;
			if (!r.condKey.empty())
			{
				std::string v = Key(r.condKey);
				if (!r.condVal.empty() && r.condVal[0] == '&')
				{
					if (!(std::atoi(v.c_str()) & std::atoi(r.condVal.c_str() + 1)))
						continue;
				}
				else
				{
					if (v.empty())
						v = "0";	// an unset key counts as 0, like the game
					const bool num = !r.condVal.empty() && (isdigit((unsigned char)r.condVal[0]) || r.condVal[0] == '-');
					if (num ? std::atof(v.c_str()) != std::atof(r.condVal.c_str()) : v != r.condVal)
						continue;
				}
			}
			return &r;
		}
		return nullptr;
	}

	// the rule with its key references filled in from the entity
	inline Rule Eval(const Rule &r)
	{
		Rule o = r;
		if (!r.pathKey.empty())
		{
			o.path = Key(r.pathKey);
			if (!o.path.empty() && o.path[0] == ':')
				o.path.erase(0, 1);
		}
		if (!r.skinKey.empty())
			o.skin = std::atoi(Key(r.skinKey).c_str());
		if (!r.frameKey.empty())
			o.frame = std::atoi(Key(r.frameKey).c_str());
		return o;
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
