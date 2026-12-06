#pragma once

#include "EntityDefReader.h"

class QcDefReader : public EntityDefReader
{
public:
	QcDefReader() {};
	~QcDefReader() {};

	void ReadFromPath(const std::string& path) override;
	void GetTypes(std::map<std::string, EPairType> & epf) override;
	void GetClassnames(StringViewList& clist) override;
	void GetDefinition(EntClass& ec) override;
	bool HasClass(const std::string& name) override { return blocks.count(std::string_view(name)) != 0; }

private:
	size_t GetEntityBlock(const std::string_view qc, size_t ofs) override;
	size_t GetField(const std::string_view qc, size_t ofs) override;
};

