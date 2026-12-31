#pragma once

class Map;
class Entity;
class EPair;
class Brush;
class Face;

class MapWriter
{
public:
	MapWriter();
	~MapWriter();

	enum class BrushListFlag : int {
		NONE = 0,
		SELECTED = 1,
		ACTIVE = 2,
		REGIONED = 4
	};

	const static int WRITE_ALL = ((int)BrushListFlag::ACTIVE | (int)BrushListFlag::SELECTED | (int)BrushListFlag::REGIONED);
	const static int WRITE_VISIBLE = ((int)BrushListFlag::ACTIVE | (int)BrushListFlag::SELECTED);

	void WriteMap(Map& map, std::ostream& dest, const int subset = WRITE_ALL );
	// the brushes in the region (g_map's active and selected lists) in a sealed box, for compiling on
	// their own. start: put the player there (Start from Here), else one is added if the region has none.
	// info gets lines for the build log. false: there is nothing to compile
	bool WriteRegion(Map& map, std::ostream& dest, const vec3 *start, int startYaw, std::string &info);
	bool forCompile = false;	// leave out layers marked "omit from compile"
	bool keepGroups = false;	// for a selection: write its groups too (Copy), else their brushes are plain world brushes


private:
	int writtenEnts, writtenBrushes, writtenEntBrushes;
	bool writeLayers;

	void WriteLayer(int index, Map& map, std::ostream& out);
	void WriteGroups(Map& map, std::ostream& out);
	void WriteSelectedGroups(std::vector<Brush*> &brList, Map& map, std::ostream& out);
	void WriteCompleteEntity(Entity& e, Map& map, std::ostream& out);
	void WritePartialEntity(Entity& e, Map& map, std::ostream& out, std::vector<Brush*>::iterator brIt, int count);
	void OpenEntity(Entity& e, std::ostream& out);
	void CloseEntity(std::ostream& out);
	void WriteEPair(EPair& ep, std::ostream& out);
	void WriteBrush(Brush& b, std::ostream& out);
	void WriteFace(Face& f, std::ostream& out);
};

