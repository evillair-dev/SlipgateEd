#include "pre.h"
#include "strlib.h"
#include "qedefs.h"
#include "EntClassInitializer.h"
#include "EntClass.h"
#include "FgdReader.h"
#include "Config.h"
#include "IO.h"
#include <memory>
#include "ModelSpecs.h"

EntClassInitializer::EntClassInitializer()
{
}

EntClassInitializer::~EntClassInitializer()
{
}

/*
=================
EntClassInitializer::InitForProject
=================
*/
bool EntClassInitializer::InitForProject()
{
	StringViewList classnames;

	// the Entity Definitions path is one file, a wildcard, or several of those
	// separated by ; (e.g. Quake.fgd;extra.fgd). only .fgd is read: an old .def or
	// .qc in the list is skipped with a warning. on conflicts the file listed first
	// wins. the old second path (entityFiles2) still counts, after the rest
	std::vector<std::string> paths;
	std::string all = g_project.entityFiles;
	if (!g_project.entityFiles2.empty())
		all += ";" + g_project.entityFiles2;
	for (size_t b = 0; b <= all.size();)
	{
		size_t e = all.find(';', b);
		if (e == std::string::npos)
			e = all.size();
		std::string one = all.substr(b, e - b);
		size_t l = one.find_first_not_of(" \t"), r = one.find_last_not_of(" \t");
		if (l != std::string::npos)
			paths.push_back(one.substr(l, r - l + 1));
		b = e + 1;
	}

	// a file that isn't where the path says (an old setting pointing at defs/, or a default
	// that was never copied) is looked for by name in the fgds and defs folders by the exe
	for (auto &p : paths)
	{
		if (p.find('*') != std::string::npos || IO::FileExists(p))
			continue;
		const std::string name = IO::FileName(p);
		for (const char *folder : { "fgds", "defs" })
		{
			std::string alt = g_qePath + "\\" + folder + "\\" + name;
			if (IO::FileExists(alt))
			{
				Log::Print(_S("Entity definitions: '%s' not found, using '%s'\n") << p << alt);
				p = alt;
				break;
			}
		}
	}

	std::vector<std::unique_ptr<EntityDefReader>> readers;
	for (auto &path : paths)
	{
		std::string ext = path.substr(path.rfind('.') + 1);
		for (auto &c : ext)
			c = (char)tolower((unsigned char)c);
		EntityDefReader *rd;
		if (ext == "fgd")
			rd = new FgdReader();
		else if (ext == "qc" || ext == "def")
		{
			// the old QuakeC/def reader is gone: .fgd files are the entity definitions now
			Log::Warning(_S("Skipping '%s': only .fgd entity definitions are read now\n") << path);
			continue;
		}
		else
		{
			Error(_S("Unknown file format '%s' specified for entity definitions") << ext);
			return false;
		}
		readers.emplace_back(rd);
		rd->ReadFromPath(path);
	}
	if (readers.empty())
	{
		// nothing was read: the classes in use stay as they are (the caller can carry on with them)
		Error("No usable entity definitions (only .fgd files are read). The previous definitions were kept.");
		return false;
	}

	// only now, with every file in hand, drop the old classes. the map must hold no
	// entities at this point (QE_InitProject frees it first): they point at these classes
	extern void WndEntity_ClassesReset();
	WndEntity_ClassesReset();
	EntClass::Reset();
	EPair::defaultTypes.clear();
	ModelSpecs::Clear();


	// build classname list
	for (auto &rd : readers)
		rd->GetClassnames(classnames);
	if (readers.size() > 1)
		strlib::RemoveDuplicates(classnames);

	// zip the channels of information together
	for (std::string_view& classname : classnames)
	{
		EntClass* ec = new EntClass(classname);

		// cheap conflict resolution: read in reverse order and let late overwrite early.
		// each file only fills in the classes it defines
		for (size_t i = readers.size(); i-- > 0;)
			if (readers.size() == 1 || readers[i]->HasClass(ec->name))
				readers[i]->GetDefinition(*ec);

		FinalizeEntClass(*ec);
		ec->AddToClassList();
	}
	
	// digest global field defs - has to come after eclass parsing because the fgd reader
	// has to extract types on a per-entity basis and see which option is most popular
	// these are order-independent because there's a correct way some types override others
	for (auto &rd : readers)
		rd->GetTypes(EPair::defaultTypes);

	return true;
}

void EntClassInitializer::FinalizeEntClass(EntClass& ec)
{
	// setup show flags
	ec.showFlags = 0;

	if (ec.name == "worldspawn")
	{
		ec.showFlags = EFL_WORLDSPAWN;
		EntClass::worldspawn = &ec;
	}
	else
	{
		if (ec.form == EntClass::ECF_BRUSH)
		{
			ec.showFlags = EFL_BRUSHENTITY;
			if (ec.name._Starts_with("trigger"))
				ec.showFlags |= EFL_TRIGGER;
			else if (ec.name._Starts_with("func_wall"))
				ec.showFlags |= EFL_FUNCWALL;
			else if (ec.name._Starts_with("func_detail"))
				ec.showFlags |= EFL_DETAIL;
		}
		else
		{
			ec.showFlags = EFL_POINTENTITY;
			if (ec.name._Starts_with("light"))
				ec.showFlags |= EFL_LIGHT;
			else if (ec.name._Starts_with("info_player") || ec.name == "info_teleport_destination")
				ec.showFlags |= EFL_PLAYERSTART;
			else if (ec.name._Starts_with("monster"))
			{
				ec.showFlags |= EFL_MONSTER;
			}
			else if (ec.name._Starts_with("path"))
			{
				ec.showFlags |= EFL_PATH;
			}
		}
	}

	if ((ec.name._Starts_with("info_player")) ||
		(ec.name._Starts_with("info_teleport")) ||
		(ec.name._Starts_with("info_intermission")) ||
		(ec.name._Starts_with("monster")) ||
		(ec.name._Starts_with("path")) ||
		(ec.name._Starts_with("viewthing")))
		ec.form |= EntClass::ECF_ANGLE;
}

