#pragma once

#include "EntityDefReader.h"
#include "FgdParse.h"
#include <map>
#include <set>

class FgdReader : public EntityDefReader
{
public:
	FgdReader() {};
	~FgdReader() {};

	void ReadFromPath(const std::string& path) override;
	void GetTypes(std::map<std::string, EPairType>& epf) override;
	void GetClassnames(StringViewList& clist) override;
	void GetDefinition(EntClass& ec) override;
	bool HasClass(const std::string& name) override;

private:
	void ReadFile(const std::string& file);
	const Fgd::Class *Find(const std::string& name) const;		// an entity class
	const Fgd::Class *FindBase(const std::string& name) const;	// what base() names
	void Resolve(const Fgd::Class& c, Fgd::Class& out, int depth) const;

	// by lowercased name, the last definition wins. kept apart, because a base
	// class may share its name with an entity class (Quake.fgd's Light and light)
	std::map<std::string, Fgd::Class> classes, baseClasses;
	std::list<std::string> names;				// entity classes in file order (string_views point here)
	std::set<std::string> filesRead;
	mutable std::set<std::string> warnedBases;	// a missing base class is reported once, not per class
};
