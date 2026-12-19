//==============================
//	FgdReader.cpp
//
//	.fgd entity definitions (TrenchBroom/Valve style) into entity classes.
//	the parsing itself is in FgdParse.h
//==============================

#include "pre.h"
#include "strlib.h"
#include "IO.h"
#include "qedefs.h"
#include "FgdReader.h"
#include "Notes.h"
#include "TextFileReader.h"
#include "EntClass.h"
#include "ModelSpecs.h"
#include "syslib.h"
#include <map>

static std::string Fgd_Lower(std::string s)
{
	for (auto &c : s)
		c = (char)tolower((unsigned char)c);
	return s;
}

void FgdReader::ReadFromPath(const std::string& path)
{
	std::list<std::string> files;
	if (path.find('*') != std::string::npos)
		IO::AllWithWildcard(path, files);
	else
		files.push_back(path);
	for (auto &file : files)
		ReadFile(file);
	// the built-in note class (editor_text), unless a file defines it
	if (!classes.count(Fgd_Lower(Notes::ClassName)))
	{
		Fgd::File parsed;
		Fgd::Parse(Notes::FgdText, parsed);
		for (auto &c : parsed.classes)
		{
			names.push_back(c.name);
			classes[Fgd_Lower(c.name)] = c;
		}
	}
}

void FgdReader::ReadFile(const std::string& file)
{
	std::string key = Fgd_Lower(file);
	if (filesRead.count(key))
		return;	// @include loops, or a file listed twice
	filesRead.insert(key);

	std::string text;
	try
	{
		TextFileReader reader;
		reader.Open(file);
		reader.ReadAll(text);
	}
	catch (qe3_exception)
	{
		Log::Warning(_S("Couldn't read entity definitions from %s\n") << file);
		return;
	}

	Fgd::File parsed;
	Fgd::Parse(text, parsed);
	for (auto &w : parsed.warnings)
		Log::Warning(_S("%s, %s\n") << file << w);

	for (auto &c : parsed.classes)
	{
		std::string lname = Fgd_Lower(c.name);
		if (c.type == Fgd::BASE)
		{
			baseClasses[lname] = c;
			continue;
		}
		if (!classes.count(lname))
			names.push_back(c.name);
		classes[lname] = c;
	}

	// included files sit next to this one
	size_t slash = file.find_last_of("\\/");
	std::string dir = slash == std::string::npos ? "" : file.substr(0, slash + 1);
	for (auto &inc : parsed.includes)
	{
		std::string path = inc.find(':') != std::string::npos || inc[0] == '\\' || inc[0] == '/' ? inc : dir + inc;
		if (!IO::FileExists(path))
		{	// not beside it: the fgds folder next to the exe may have it (shared files like the ericw-tools base)
			std::string alt = g_qePath + "\\fgds\\" + IO::FileName(inc);
			if (IO::FileExists(alt))
				path = alt;
		}
		ReadFile(path);
	}
}

const Fgd::Class *FgdReader::Find(const std::string& name) const
{
	auto it = classes.find(Fgd_Lower(name));
	return it == classes.end() ? nullptr : &it->second;
}

// base() looks among the base classes first; some files use entity classes as bases too
const Fgd::Class *FgdReader::FindBase(const std::string& name) const
{
	auto it = baseClasses.find(Fgd_Lower(name));
	return it != baseClasses.end() ? &it->second : Find(name);
}

bool FgdReader::HasClass(const std::string& name)
{
	return Find(name) != nullptr;
}

// a class with everything its base() classes give it; its own settings win,
// spawnflags lists are joined
void FgdReader::Resolve(const Fgd::Class& c, Fgd::Class& out, int depth) const
{
	if (depth > 16)
	{
		Log::Warning(_S("Entity definitions: base() classes of %s go round in a circle\n") << c.name);
		return;
	}
	for (auto &b : c.bases)
	{
		const Fgd::Class *base = FindBase(b);
		if (base == &c)
			base = nullptr;	// light : base(Light) must not find itself
		if (!base)
		{
			if (warnedBases.insert(Fgd_Lower(b)).second)
				Log::Warning(_S("Entity definitions: base class %s isn't defined (first used by %s; a missing @include?)\n") << b << c.name);
			continue;
		}
		Resolve(*base, out, depth + 1);
	}
	if (c.hasSize)
	{
		for (int i = 0; i < 3; i++) { out.mins[i] = c.mins[i]; out.maxs[i] = c.maxs[i]; }
		out.hasSize = true;
	}
	if (c.hasColor)
	{
		for (int i = 0; i < 3; i++) out.color[i] = c.color[i];
		out.hasColor = true;
	}
	if (!c.model.empty())
		out.model = c.model;
	if (!c.desc.empty())
		out.desc = c.desc;
	for (auto &p : c.props)
	{
		Fgd::Prop *have = nullptr;
		for (auto &q : out.props)
			if (!_stricmp(q.name.c_str(), p.name.c_str()))
				have = &q;
		if (!have)
		{
			out.props.push_back(p);
			continue;
		}
		if (p.type == "flags" && have->type == "flags")
		{	// join, the later label winning for a bit both name
			for (auto &f : p.flags)
			{
				bool found = false;
				for (auto &g : have->flags)
					if (g.bit == f.bit) { g = f; found = true; }
				if (!found)
					have->flags.push_back(f);
			}
			continue;
		}
		*have = p;
	}
}

void FgdReader::GetClassnames(StringViewList& clist)
{
	clist.reserve(clist.size() + names.size());
	for (const auto &n : names)
		clist.push_back(n);
}

void FgdReader::GetDefinition(EntClass& ec)
{
	const Fgd::Class *c = Find(ec.name);
	if (!c || c->type == Fgd::BASE)
		return;
	Fgd::Class r;
	r.name = c->name;
	r.type = c->type;
	Resolve(*c, r, 0);

	ec.form = r.type == Fgd::SOLID ? EntClass::ECF_BRUSH : EntClass::ECF_POINT;
	// a class the file gives no color or size keeps what a supplement file
	// (read before this one) gave it
	bool hadColor = ec.color != vec3(0);
	if (r.hasColor || !hadColor)
		ec.color = vec3(r.color[0], r.color[1], r.color[2]);
	ec.texdef.Set(strlib::RGBToHex(ec.color));
	if (ec.form == EntClass::ECF_POINT && (r.hasSize || ec.mins == ec.maxs))
	{
		ec.mins = vec3(r.mins[0], r.mins[1], r.mins[2]);
		ec.maxs = vec3(r.maxs[0], r.maxs[1], r.maxs[2]);
	}

	// spawnflags: bit 1 << n is flag n
	for (auto &p : r.props)
	{
		if (p.type != "flags" || _stricmp(p.name.c_str(), "spawnflags"))
			continue;
		for (auto &f : p.flags)
		{
			for (int i = 0; i < EntClass::MAX_FLAGS; i++)
				if (f.bit == (1 << i))
				{
					ec.flagnames[i] = f.label;
					ec.flagdescs[i] = f.desc;
				}
		}
	}
	// the skill flags, as the .def reader names them, where the file doesn't
	const char *skillFlags[] = { "!Easy", "!Normal", "!Hard", "!Deathmatch" };
	const char *skillHelp[] = { "removed on Easy skill", "removed on Normal skill",
		"removed on Hard and Nightmare skill", "removed in deathmatch" };
	for (int i = 0; i < 4; i++)
	{
		if (ec.flagnames[8 + i].empty())
			ec.flagnames[8 + i] = skillFlags[i];
		if (ec.flagdescs[8 + i].empty())
			ec.flagdescs[8 + i] = skillHelp[i];
	}

	// description: the class's own text, or a .qc's longer one read as the supplement
	std::string text;
	bool qcText = !ec.comments.empty() && ec.comments != "Not found in source.";
	if (qcText)
		text = ec.comments;
	else
	{	// Radiant style: the class's text, then what each key and flag does
		text = r.desc;
		std::string keys;
		for (auto &p : r.props)
		{
			if (p.type == "flags")
				continue;
			keys += p.name + " : " + (p.desc.empty() ? p.label : p.desc);
			if (!p.def.empty())
				keys += " (default " + p.def + ")";
			keys += "\n";
		}
		if (!keys.empty())
			text += "\n\n-------- KEYS --------\n" + keys;
		std::string flags;
		for (int i = 0; i < EntClass::MAX_FLAGS; i++)
			if (!ec.flagnames[i].empty())
			{
				flags += ec.flagnames[i] + " (" + std::to_string(1 << i) + ")";
				if (!ec.flagdescs[i].empty())
					flags += " : " + ec.flagdescs[i];
				flags += "\n";
			}
		if (!flags.empty())
			text += (keys.empty() ? "\n\n" : "\n") + std::string("-------- FLAGS --------\n") + flags;
		while (!text.empty() && text.back() == '\n')
			text.pop_back();
		Sys_TranslateString(text);
	}
	ec.comments = text;

	// the model it wears (point classes), for the preview and the 3D view
	if (ec.form == EntClass::ECF_POINT)
		ModelSpecs::Set(ec.name, r.model);

	// the keys: labels, defaults, help and choices, shown in the entity editor
	ec.keys.clear();
	for (auto &p : r.props)
	{
		if (p.type == "flags")
			continue;
		EntClass::KeyDef k;
		k.name = p.name;
		k.label = p.label;
		k.def = p.def;
		k.desc = p.desc;
		for (auto &ch : p.choices)
			k.choices.push_back({ ch.value, ch.label });
		ec.keys.push_back(k);
	}
	// light classes always get the stock Quake style names, whatever the .fgd lists
	if (!_strnicmp(ec.name.c_str(), "light", 5))
	{
		EntClass::KeyDef *sk = nullptr;
		for (auto &kd : ec.keys)
			if (!_stricmp(kd.name.c_str(), "style"))
				sk = &kd;
		if (!sk)
		{
			ec.keys.push_back(EntClass::KeyDef());
			sk = &ec.keys.back();
			sk->name = "style";
			sk->label = "Appearance";
		}
		if (sk->choices.empty())
		{
			static const char *names[12] = { "Normal", "Flicker (first variety)", "Slow strong pulse", "Candle (first variety)",
				"Fast strobe", "Gentle pulse", "Flicker (second variety)", "Candle (second variety)",
				"Candle (third variety)", "Slow strobe", "Flourescent flicker", "Slow pulse, no black" };
			for (int i = 0; i < 12; i++)
				sk->choices.push_back({ std::to_string(i), names[i] });
		}
	}
}

// key types for the whole file: integer/choices/flags/targets; a key typed
// differently by different classes takes the most common type
void FgdReader::GetTypes(std::map<std::string, EPairType>& epf)
{
	std::map<std::string, std::map<EPairType, int>> votes;
	for (auto *group : { &classes, &baseClasses })
	for (auto &pair : *group)
	{
		for (auto &p : pair.second.props)
		{
			EPairType t = EPairType::STRING;
			if (p.type == "integer")
				t = EPairType::INT;
			else if (p.type == "choices")
				t = EPairType::CHOICE;
			else if (p.type == "flags")
				t = EPairType::FLAGS;
			else if (p.type == "target_source" || p.type == "target_destination")
				t = EPairType::TARGETNAME;
			votes[p.name][t]++;
		}
	}
	for (auto &v : votes)
	{
		EPairType best = EPairType::STRING;
		int most = -1;
		for (auto &t : v.second)
			if (t.second > most) { most = t.second; best = t.first; }
		EPairType &have = epf[v.first];
		// int/flags/choice from fgd override float from qc, targetname overrides string
		if (have == EPairType::UNKNOWN ||
			(have == EPairType::FLOAT && (best == EPairType::INT || best == EPairType::CHOICE || best == EPairType::FLAGS)) ||
			(have == EPairType::STRING && best == EPairType::TARGETNAME))
			have = best;
	}
}
