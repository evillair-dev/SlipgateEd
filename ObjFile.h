//==============================
//	ObjFile.h
//	writes faces as a Wavefront .obj
//==============================
#pragma once

#include <cmath>
#include <cstdio>
#include <map>
#include <ostream>
#include <string>
#include <tuple>
#include <vector>

namespace ObjFile
{
	struct Point { float x, y, z, s, t; };
	struct Side { std::string tex; std::vector<Point> pts; };	// counterclockwise seen from the front
	struct Part { std::string name; std::vector<Side> sides; };

	// .obj is Y up where Quake is Z up, and its textures start at the bottom
	inline void Write(std::ostream &out, const std::string &mtlFile, const std::vector<Part> &parts)
	{
		char b[128];
		out << "# SlipgateEd\nmtllib " << mtlFile << "\n";
		int nv = 0, nt = 0;
		for (const Part &part : parts)
		{
			out << "o " << part.name << "\n";
			std::map<std::tuple<long, long, long>, int> index;	// corners the sides share are one vertex
			std::string body, tex;
			for (const Side &side : part.sides)
			{
				if (side.tex != tex)
					body += "usemtl " + (tex = side.tex) + "\n";
				body += "f";
				for (const Point &p : side.pts)
				{
					const auto key = std::make_tuple(lroundf(p.x * 100), lroundf(p.y * 100), lroundf(p.z * 100));
					auto it = index.find(key);
					if (it == index.end())
					{
						it = index.emplace(key, ++nv).first;
						snprintf(b, sizeof(b), "v %.7g %.7g %.7g\n", p.x, p.z, 0.0f - p.y);
						out << b;
					}
					snprintf(b, sizeof(b), "vt %.6f %.6f\n", p.s, 1.0f - p.t);
					out << b;
					snprintf(b, sizeof(b), " %d/%d", it->second, ++nt);
					body += b;
				}
				body += "\n";
			}
			out << body;
		}
	}
}
