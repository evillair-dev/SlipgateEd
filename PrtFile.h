//==============================
//	PrtFile.h
//	reads a compiler's .prt text: PRT1 (qbsp), PRT2 and PRT1-AM (qbsp with func_detail)
//==============================
#pragma once

#include <cstdlib>
#include <istream>
#include <string>
#include <vector>

namespace PrtFile
{
	// lines gets both ends of every portal edge, 3 floats each. false with why set when the file is no good
	inline bool Read(std::istream &in, std::vector<float> &lines, int &count, std::string &why)
	{
		lines.clear();
		std::string head, line;
		int counts[3] = { 0, 0, 0 };
		in >> head;
		const int heads = head == "PRT1" ? 2 : (head == "PRT2" || head == "PRT1-AM") ? 3 : 0;
		if (!heads)
		{
			why = "is not a portal file (PRT1, PRT2 or PRT1-AM)";
			return false;
		}
		for (int i = 0; i < heads; i++)
			in >> counts[i];
		// PRT1: leafs, portals. PRT2: leafs, clusters, portals. PRT1-AM: clusters, portals, leafs
		count = head == "PRT2" ? counts[2] : counts[1];
		if (!in || count < 0)
		{
			why = "has a damaged header";
			return false;
		}
		std::getline(in, line);

		std::vector<float> pts;
		for (int n = 0; n < count;)
		{
			if (!std::getline(in, line))
			{
				why = "ends after " + std::to_string(n) + " of " + std::to_string(count) + " portals";
				return false;
			}
			if (line.find_first_not_of(" \t\r") == std::string::npos)
				continue;
			// "points leaf leaf (x y z ) (x y z ) ...", some compilers add a number before the first point
			const int num = atoi(line.c_str());
			pts.clear();
			for (size_t at = line.find('('); at != std::string::npos; at = line.find('(', at + 1))
			{
				const char *s = line.c_str() + at + 1;
				for (int k = 0; k < 3; k++)
				{
					char *end;
					pts.push_back(strtof(s, &end));
					if (end == s)
					{
						why = "has a damaged portal, number " + std::to_string(n + 1);
						return false;
					}
					s = end;
				}
			}
			const int have = (int)pts.size() / 3;
			if (num < 3 || have != num)
			{
				why = "has a damaged portal, number " + std::to_string(n + 1);
				return false;
			}
			for (int i = 0; i < have; i++)
			{
				const int j = (i + 1) % have;
				lines.insert(lines.end(), pts.begin() + i * 3, pts.begin() + i * 3 + 3);
				lines.insert(lines.end(), pts.begin() + j * 3, pts.begin() + j * 3 + 3);
			}
			n++;
		}
		return true;
	}
}
