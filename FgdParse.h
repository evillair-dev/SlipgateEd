#pragma once
//==============================
//	FgdParse.h
//
//	reads .fgd entity definitions (Valve/TrenchBroom style) into plain structs:
//	@PointClass, @SolidClass, @BaseClass with base(), size(), color(), model(),
//	properties with types, labels, defaults, descriptions, choices and flags.
//	@include is reported back for the caller to load. no editor types here, so
//	it can be tested on its own
//==============================

#include <string>
#include <vector>
#include <cstdlib>
#include <cctype>
#include <cstring>

namespace Fgd
{
	struct Choice { std::string value, label; };
	struct Flag { int bit = 0; std::string label, desc; bool on = false; };

	struct Prop
	{
		std::string name, type, label, def, desc;
		std::vector<Choice> choices;
		std::vector<Flag> flags;
	};

	enum ClassType { POINT, SOLID, BASE };

	struct Class
	{
		ClassType type = POINT;
		std::string name, desc, model;
		std::vector<std::string> bases;
		bool hasSize = false, hasColor = false;
		float mins[3] = { -8, -8, -8 }, maxs[3] = { 8, 8, 8 };
		float color[3] = { 0.5f, 0.5f, 0.5f };	// 0-1
		std::vector<Prop> props;
		int line = 0;
	};

	struct File
	{
		std::vector<Class> classes;
		std::vector<std::string> includes;
		std::vector<std::string> warnings;	// "line N: ..."
	};

	class Parser
	{
	public:
		Parser(const std::string &text, File &out) : s(text), f(out) {}

		void Run()
		{
			while (true)
			{
				Skip();
				if (p >= s.size())
					break;
				if (s[p] != '@')
				{	// stray text: report it once and move on to the next definition
					Warn("expected @ at '" + Peek(20) + "'");
					size_t at = s.find('@', p);
					if (at == std::string::npos)
						break;
					p = at;
					continue;
				}
				++p;
				std::string kind = Word();
				std::string lower = Lower(kind);
				if (lower == "pointclass" || lower == "solidclass" || lower == "baseclass")
				{
					if (!ReadClass(lower == "pointclass" ? POINT : lower == "solidclass" ? SOLID : BASE))
						Resync();
				}
				else if (lower == "include")
				{
					Skip();
					if (At('"'))
						f.includes.push_back(String());
				}
				else
				{	// @mapsize(...), @MaterialExclusion [...], @AutoVisGroup = "..." [...] and the like
					Skip();
					if (At('('))
						Raw('(', ')');
					Skip();
					if (At('='))
					{
						++p;
						Skip();
						if (At('"'))
							String();
					}
					Skip();
					if (At('['))
						Raw('[', ']');
				}
			}
		}

	private:
		const std::string &s;
		File &f;
		size_t p = 0;

		static std::string Lower(std::string w) { for (auto &c : w) c = (char)std::tolower((unsigned char)c); return w; }
		bool At(char c) const { return p < s.size() && s[p] == c; }
		int Line() const
		{
			int n = 1;
			for (size_t i = 0; i < p && i < s.size(); i++)
				if (s[i] == '\n')
					n++;
			return n;
		}
		void Warn(const std::string &m) { f.warnings.push_back("line " + std::to_string(Line()) + ": " + m); }
		std::string Peek(size_t n) const
		{
			std::string t = s.substr(p, n);
			for (auto &c : t) if (c == '\n' || c == '\r' || c == '\t') c = ' ';
			return t;
		}

		void Skip()
		{
			while (p < s.size())
			{
				if (std::isspace((unsigned char)s[p]))
					++p;
				else if (s[p] == '/' && p + 1 < s.size() && s[p + 1] == '/')
				{
					while (p < s.size() && s[p] != '\n')
						++p;
				}
				else
					break;
			}
		}

		static bool WordChar(char c)
		{
			return !std::isspace((unsigned char)c) && !std::strchr("()[]:=,+@{}\"", c);
		}
		std::string Word()
		{
			Skip();
			size_t b = p;
			while (p < s.size() && WordChar(s[p]))
				++p;
			return s.substr(b, p - b);
		}
		std::string String()
		{
			Skip();
			if (!At('"'))
				return Word();
			++p;
			std::string r;
			while (p < s.size() && s[p] != '"')
			{
				if (s[p] == '\\' && p + 1 < s.size())
				{	// \n in descriptions is a line break, \" a quote
					char n = s[p + 1];
					if (n == 'n') { r += '\n'; p += 2; continue; }
					if (n == '"' || n == '\\') { r += n; p += 2; continue; }
				}
				r += s[p++];
			}
			if (p < s.size())
				++p;
			return r;
		}
		// one string, or several joined with +
		std::string Strings()
		{
			std::string r = String();
			while (true)
			{
				Skip();
				if (!At('+'))
					return r;
				++p;
				r += String();
			}
		}
		// everything between an opening bracket and its match, quotes respected
		std::string Raw(char open, char close)
		{
			Skip();
			if (!At(open))
				return "";
			int depth = 0;
			size_t b = p + 1;
			while (p < s.size())
			{
				char c = s[p];
				if (c == '"')
				{
					++p;
					while (p < s.size() && s[p] != '"')
						p += s[p] == '\\' ? 2 : 1;
				}
				else if (c == open)
					depth++;
				else if (c == close && --depth == 0)
				{
					++p;
					return s.substr(b, p - 1 - b);
				}
				++p;
			}
			Warn(std::string("missing '") + close + "'");
			return s.substr(b);
		}
		// to the next definition, after a broken one
		void Resync()
		{
			size_t at = s.find("\n@", p);
			p = at == std::string::npos ? s.size() : at + 1;
		}

		static int Numbers(const std::string &a, float *out, int max)
		{
			int n = 0;
			const char *c = a.c_str();
			while (*c && n < max)
			{
				while (*c && !(std::isdigit((unsigned char)*c) || *c == '-' || *c == '+' || *c == '.'))
					++c;
				if (!*c)
					break;
				char *end;
				float v = std::strtof(c, &end);
				if (end == c) { ++c; continue; }
				out[n++] = v;
				c = end;
			}
			return n;
		}

		bool ReadClass(ClassType type)
		{
			Class c;
			c.type = type;
			c.line = Line();
			// header: name(args) ... until =
			while (true)
			{
				Skip();
				if (p >= s.size())
				{
					Warn("end of file inside a class header");
					return false;
				}
				if (At('='))
				{
					++p;
					break;
				}
				std::string item = Lower(Word());
				if (item.empty())
				{
					Warn("unexpected '" + Peek(20) + "' in a class header");
					return false;
				}
				Skip();
				std::string args = At('(') ? Raw('(', ')') : "";
				if (item == "base")
				{
					size_t b = 0;
					while (b <= args.size())
					{
						size_t e = args.find(',', b);
						if (e == std::string::npos)
							e = args.size();
						std::string n = args.substr(b, e - b);
						size_t l = n.find_first_not_of(" \t\r\n"), r = n.find_last_not_of(" \t\r\n");
						if (l != std::string::npos)
							c.bases.push_back(n.substr(l, r - l + 1));
						b = e + 1;
					}
				}
				else if (item == "size")
				{
					float v[6];
					int n = Numbers(args, v, 6);
					if (n == 6)
					{
						for (int i = 0; i < 3; i++) { c.mins[i] = v[i]; c.maxs[i] = v[i + 3]; }
						c.hasSize = true;
					}
					else if (n == 3)
					{	// size(x y z): centred on the origin
						for (int i = 0; i < 3; i++) { c.mins[i] = -v[i] / 2; c.maxs[i] = v[i] / 2; }
						c.hasSize = true;
					}
					else
						Warn("couldn't read size(" + args + ")");
				}
				else if (item == "color")
				{
					float v[3];
					if (Numbers(args, v, 3) == 3)
					{
						bool bytes = v[0] > 1 || v[1] > 1 || v[2] > 1;
						for (int i = 0; i < 3; i++)
							c.color[i] = bytes ? v[i] / 255.0f : v[i];
						c.hasColor = true;
					}
				}
				else if (item == "model" || item == "studio" || item == "studioprop")
					c.model = args;
				// iconsprite(), sprite(), decal(), halfgridsnap and others: not used here
			}

			c.name = Word();
			if (c.name.empty())
			{
				Warn("class without a name");
				return false;
			}
			Skip();
			if (At(':'))
			{
				++p;
				c.desc = Strings();
			}
			Skip();
			if (!At('['))
			{
				Warn("expected [ after " + c.name);
				return false;
			}
			++p;
			while (true)
			{
				Skip();
				if (p >= s.size())
				{
					Warn("end of file inside " + c.name);
					f.classes.push_back(c);
					return false;
				}
				if (At(']'))
				{
					++p;
					break;
				}
				if (!ReadProp(c))
				{
					// skip to the end of this class's block
					p = s.find(']', p);
					p = p == std::string::npos ? s.size() : p + 1;
					break;
				}
			}
			f.classes.push_back(c);
			return true;
		}

		bool ReadProp(Class &c)
		{
			Prop pr;
			pr.name = Word();
			if (pr.name.empty())
			{
				Warn("unexpected '" + Peek(20) + "' in " + c.name);
				return false;
			}
			Skip();
			if (!At('('))
			{
				Warn("expected ( after " + c.name + "." + pr.name);
				return false;
			}
			pr.type = Lower(Raw('(', ')'));
			Skip();
			if (!At(':') && !At('=') && !At(']') && !At('"'))
			{	// "readonly" and other words before the label
				size_t save = p;
				std::string w = Word();
				if (Lower(w) != "readonly" && Lower(w) != "report")
					p = save;
			}
			// up to three : fields, any of them empty: label, default, description
			std::string *fields[3] = { &pr.label, &pr.def, &pr.desc };
			for (int i = 0; i < 3; i++)
			{
				Skip();
				if (!At(':'))
					break;
				++p;
				Skip();
				if (At(':') || At('=') || At(']'))
					continue;	// empty field
				if (At('"'))
					*fields[i] = Strings();
				else
				{
					std::string w = Word();
					if (w.empty())
						continue;
					// a bare word is the next property's name, not a value of this one
					size_t save = p;
					Skip();
					if (At('('))
					{
						p = save - w.size();
						break;
					}
					p = save;
					*fields[i] = w;
				}
			}
			Skip();
			if (At('='))
			{
				++p;
				Skip();
				if (!At('['))
				{
					Warn("expected [ after " + c.name + "." + pr.name + " =");
					return false;
				}
				++p;
				while (true)
				{
					Skip();
					if (p >= s.size())
						return false;
					if (At(']'))
					{
						++p;
						break;
					}
					std::string value = At('"') ? String() : Word();
					if (value.empty())
					{
						Warn("unexpected '" + Peek(20) + "' in " + c.name + "." + pr.name);
						return false;
					}
					std::string label, third, desc;
					Skip();
					if (At(':')) { ++p; label = Strings(); }
					Skip();
					if (At(':')) { ++p; Skip(); third = At('"') ? String() : Word(); }
					Skip();
					if (At(':')) { ++p; desc = Strings(); }	// TrenchBroom's long flag description
					if (pr.type == "flags")
					{
						Flag fl;
						fl.bit = std::atoi(value.c_str());
						fl.label = label;
						fl.desc = desc;
						fl.on = std::atoi(third.c_str()) != 0;
						pr.flags.push_back(fl);
					}
					else
						pr.choices.push_back({ value, label });
				}
			}
			c.props.push_back(pr);
			return true;
		}
	};

	inline void Parse(const std::string &text, File &out)
	{
		Parser(text, out).Run();
	}
}
