//==============================
//	QuickLight.cpp
//==============================

#include "pre.h"
#include "qe3.h"
#include "map.h"
#include "select.h"
#include "entity.h"
#include "Texture.h"
#include "textures.h"
#include "MapWriter.h"
#include "WndMain.h"
#include "Log.h"
#include "BuildDlg.h"
#include "QuickLight.h"
#include "Sky.h"
#include "LightStyle.h"

#include <atomic>
#include <fstream>
#include <sstream>
#include <thread>
#include <vector>
#include <string>
#include <algorithm>

extern bool g_bFenceAlpha;	// CameraRenderer.cpp: View > Show Alpha Transparency
extern bool g_bAnimModelsDrawn;	// brush.cpp: keeps the redraw timer repainting the camera

namespace QuickLight
{
	bool enabled = true;
	unsigned frame = 1;

	namespace
	{
		const int ATLAS = 1024;

		struct StyleLayer { int style, page; std::vector<glm::vec2> lm; };	// the light of one animated style (1-11)
		struct LFace
		{
			Face *face;
			std::vector<glm::vec3> pts;
			std::vector<glm::vec2> st, lm;
			int page;		// the steady light: style 0 and the switchable lights
			std::vector<StyleLayer> animated;	// added on top at their brightness of the moment
		};
		struct Page { std::vector<unsigned char> rgb; unsigned id = 0; int x = 0, y = 0, rowH = 0; };

		std::vector<LFace> lfaces;		// grouped by editor face
		std::vector<Page> pages;
		std::vector<unsigned> deadTex;
		unsigned generation = 0;		// Face::qlGen == generation: matched in the current build
		bool loaded = false;
		int lastStale = -1;

		std::atomic<int> state(0);		// 0 idle, 1 running, 2 done ok, 3 failed
		std::string tempDir, logPath;

		unsigned FaceSig(Face *f)
		{
			Winding &w = f->GetWinding();
			unsigned h = 2166136261u;
			auto mix = [&](float v) { unsigned u; memcpy(&u, &v, 4); h = (h ^ u) * 16777619u; };
			for (int i = 0; i < w.Count(); i++)
			{
				mix((float)w[i]->point.x); mix((float)w[i]->point.y); mix((float)w[i]->point.z);
				mix((float)w[i]->s); mix((float)w[i]->t);
			}
			h = (h ^ (unsigned)(size_t)f->texdef.Tex()) * 16777619u;
			return h;
		}

		// ---- bsp29 ----
		struct Lump { int ofs, len; };
		struct bplane { float n[3], dist; int type; };
		struct btexinfo { float vecs[2][4]; int miptex, flags; };
		struct bface { short plane, side; int firstedge; short numedges, texinfo; unsigned char styles[4]; int lightofs; };

		template<class T> std::vector<T> Get(const std::vector<unsigned char> &d, const Lump &l)
		{
			std::vector<T> v(l.len / sizeof(T));
			if (!v.empty())
				memcpy(&v[0], &d[l.ofs], v.size() * sizeof(T));
			return v;
		}

		bool ReadAll(const std::string &path, std::vector<unsigned char> &out)
		{
			std::ifstream in(path, std::ios::binary);
			if (!in)
				return false;
			out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
			return true;
		}

		void Free()
		{
			for (Page &p : pages)
				if (p.id)
					deadTex.push_back(p.id);
			pages.clear();
			lfaces.clear();
			loaded = false;
			lastStale = -1;
		}

		bool Place(int w, int h, int &page, int &x, int &y)
		{
			for (size_t i = 0; i < pages.size(); i++)
			{
				Page &p = pages[i];
				if (p.x + w + 1 > ATLAS)
				{
					p.y += p.rowH + 1;
					p.x = 0;
					p.rowH = 0;
				}
				if (p.y + h + 1 > ATLAS)
					continue;
				page = (int)i; x = p.x; y = p.y;
				p.x += w + 1;
				p.rowH = std::max(p.rowH, h);
				return true;
			}
			pages.emplace_back();
			pages.back().rgb.assign(ATLAS * ATLAS * 3, 0);
			return Place(w, h, page, x, y);
		}

		bool PointInFace(Face *f, const glm::vec3 &c)
		{
			Winding &w = f->GetWinding();
			const int n = w.Count();
			if (n < 3)
				return false;
			const glm::vec3 nrm = glm::vec3(f->plane.normal);
			bool pos = true, neg = true;
			for (int i = 0; i < n; i++)
			{
				const glm::vec3 a = glm::vec3(w[i]->point), b = glm::vec3(w[(i + 1) % n]->point);
				const float d = glm::dot(glm::cross(b - a, c - a), nrm);
				if (d < -2.0f) pos = false;
				if (d > 2.0f) neg = false;
			}
			return pos || neg;
		}

		// how much of each light style the preview shows as steady light. light.exe gives every named light a style from 32 up and
		// writes it back to the entity: those show as on, Start Off ones dim (as in the Live Lighting). The layer of a switchable
		// shadow is the light that comes in while the shadow is off, so it stays out
		std::vector<float> StyleScales(const std::string &ents)
		{
			std::vector<float> scale(256, 1.0f);
			std::vector<std::string> tok;	// key, value, key, value...
			for (size_t i = 0; i < ents.size(); i++)
			{
				if (ents[i] == '{')
					tok.clear();
				else if (ents[i] == '"')
				{
					const size_t e = ents.find('"', i + 1);
					if (e == std::string::npos)
						break;
					tok.push_back(ents.substr(i + 1, e - i - 1));
					i = e;
				}
				else if (ents[i] == '}')
				{
					std::string cls;
					int style = 0, shadow = 0, flags = 0;
					for (size_t k = 0; k + 1 < tok.size(); k += 2)
					{
						if (tok[k] == "classname") cls = tok[k + 1];
						else if (tok[k] == "style") style = atoi(tok[k + 1].c_str());
						else if (tok[k] == "switchshadstyle") shadow = atoi(tok[k + 1].c_str());
						else if (tok[k] == "spawnflags") flags = atoi(tok[k + 1].c_str());
					}
					if (shadow > 0 && shadow < 255)
						scale[shadow] = 0;
					if (!cls.compare(0, 5, "light") && style >= 32 && style < 255 && (flags & 1))
						scale[style] = 0.25f;
				}
			}
			return scale;
		}

		// returns false with a reason
		bool Load(const std::string &bspPath, const std::string &litPath, std::string &why)
		{
			std::vector<unsigned char> d, lit;
			if (!ReadAll(bspPath, d) || d.size() < 4 + 15 * 8)
			{
				why = "couldn't read the compiled bsp";
				return false;
			}
			int version;
			memcpy(&version, &d[0], 4);
			// 29 = standard; "BSP2" / "2PSB" = 32-bit faces and edges (qbsp -bsp2)
			const bool wide = version == 0x32505342 || version == 0x42535032;
			if (version != 29 && !wide)
			{
				why = "unknown BSP version " + std::to_string(version);
				return false;
			}
			Lump L[15];
			memcpy(L, &d[4], sizeof(L));
			for (const Lump &l : L)
				if (l.ofs < 0 || l.len < 0 || (size_t)l.ofs + l.len > d.size())
				{
					why = "the bsp is damaged";
					return false;
				}

			auto planes = Get<bplane>(d, L[1]);
			auto verts = Get<glm::vec3>(d, L[3]);
			auto texinfo = Get<btexinfo>(d, L[6]);
			struct bface32 { int plane, side, firstedge, numedges, texinfo; unsigned char styles[4]; int lightofs; };
			struct bedge { unsigned int v[2]; };
			std::vector<bface32> faces;
			std::vector<bedge> edges;
			if (wide)
			{
				faces = Get<bface32>(d, L[7]);
				edges = Get<bedge>(d, L[12]);
			}
			else
			{
				for (const bface &o : Get<bface>(d, L[7]))
				{
					bface32 f = { o.plane, o.side, o.firstedge, (int)(unsigned short)o.numedges, o.texinfo, { 0, 0, 0, 0 }, o.lightofs };
					memcpy(f.styles, o.styles, 4);
					faces.push_back(f);
				}
				struct bedge16 { unsigned short v[2]; };
				for (const bedge16 &o : Get<bedge16>(d, L[12]))
					edges.push_back({ { o.v[0], o.v[1] } });
			}
			auto surfedges = Get<int>(d, L[13]);
			const unsigned char *lighting = L[8].len ? &d[L[8].ofs] : nullptr;
			const int lightLen = L[8].len;
			const std::vector<float> styleScale = StyleScales(std::string(d.begin() + L[0].ofs, d.begin() + L[0].ofs + L[0].len));

			// texture names
			std::vector<std::string> texNames;
			if (L[2].len >= 4)
			{
				int num;
				memcpy(&num, &d[L[2].ofs], 4);
				for (int i = 0; i < num; i++)
				{
					int ofs;
					memcpy(&ofs, &d[L[2].ofs + 4 + i * 4], 4);
					char name[17] = "";
					if (ofs > 0 && (size_t)L[2].ofs + ofs + 16 <= d.size())
						memcpy(name, &d[L[2].ofs + ofs], 16);
					texNames.push_back(name);
				}
			}

			// .lit: "QLIT", version 1, then RGB per light sample
			const unsigned char *rgb = nullptr;
			if (ReadAll(litPath, lit) && lit.size() >= 8 && !memcmp(&lit[0], "QLIT", 4))
				rgb = &lit[8];
			const bool haveLit = rgb != nullptr;
			if (!haveLit)
				Log::Print(".LIT Preview: no .lit found, using the bsp's grey lighting (add -lit to the light options)\n");

			// the editor's faces
			std::vector<Face*> editor;
			Brush *lists[2] = { &g_map.brActive, &g_brSelectedBrushes };
			for (Brush *l : lists)
				for (Brush *br = l->Next(); br != l; br = br->Next())
					for (Face *f = br->faces; f; f = f->fnext)
						if (f->GetWinding().Count() >= 3 && f->texdef.Tex())
							editor.push_back(f);

			generation++;
			Free();
			struct Hit { Face *face; LFace lf; };
			std::vector<Hit> hits;
			int unmatched = 0;
			for (const bface32 &bf : faces)
			{
				if (bf.lightofs < 0 || bf.styles[0] == 255 || bf.numedges < 3 || bf.plane < 0 || bf.plane >= (int)planes.size() || bf.texinfo < 0 || bf.texinfo >= (int)texinfo.size())
					continue;
				std::vector<glm::vec3> pts;
				for (int i = 0; i < bf.numedges; i++)
				{
					if (bf.firstedge < 0 || (size_t)(bf.firstedge + i) >= surfedges.size())
						break;
					const int se = surfedges[bf.firstedge + i];
					if ((size_t)(se >= 0 ? se : -se) >= edges.size())
						break;
					const unsigned int v = se >= 0 ? edges[se].v[0] : edges[-se].v[1];
					if (v >= verts.size())
						break;
					pts.push_back(verts[v]);
				}
				glm::vec3 nrm(planes[bf.plane].n[0], planes[bf.plane].n[1], planes[bf.plane].n[2]);
				float dist = planes[bf.plane].dist;
				if (bf.side)
				{
					nrm = -nrm;
					dist = -dist;
				}
				glm::vec3 c(0);
				for (const glm::vec3 &p : pts)
					c += p;
				c /= (float)pts.size();
				const btexinfo &ti = texinfo[bf.texinfo];
				const std::string &tn = ti.miptex >= 0 && ti.miptex < (int)texNames.size() ? texNames[ti.miptex] : "";

				Face *match = nullptr;
				for (Face *f : editor)
				{
					const glm::vec3 fn = glm::vec3(f->plane.normal);
					if (glm::dot(fn, nrm) < 0.999f || fabsf((float)f->plane.dist - dist) > 0.6f)
						continue;
					if (!tn.empty() && _stricmp(f->texdef.Tex()->name.c_str(), tn.c_str()))	// no name: qbsp found the texture in no wad, match by plane and position only
						continue;
					if (!PointInFace(f, c))
						continue;
					match = f;
					break;
				}
				if (!match)
				{
					unmatched++;
					if (unmatched <= 20)
						Log::Print((std::string("  unmatched: ") + tn + " at " + std::to_string((int)c.x) + " " + std::to_string((int)c.y) + " " + std::to_string((int)c.z) + " normal " + std::to_string(nrm.x) + " " + std::to_string(nrm.y) + " " + std::to_string(nrm.z) + "\n").c_str());
					continue;
				}

				// lightmap extent
				float mins[2] = { 1e9f, 1e9f }, maxs[2] = { -1e9f, -1e9f };
				std::vector<glm::vec2> sv;
				for (const glm::vec3 &p : pts)
				{
					glm::vec2 s(p.x * ti.vecs[0][0] + p.y * ti.vecs[0][1] + p.z * ti.vecs[0][2] + ti.vecs[0][3],
						p.x * ti.vecs[1][0] + p.y * ti.vecs[1][1] + p.z * ti.vecs[1][2] + ti.vecs[1][3]);
					sv.push_back(s);
					for (int k = 0; k < 2; k++)
					{
						mins[k] = std::min(mins[k], s[k]);
						maxs[k] = std::max(maxs[k], s[k]);
					}
				}
				int tmin[2], ext[2];
				for (int k = 0; k < 2; k++)
				{
					const int bmin = (int)floorf(mins[k] / 16), bmax = (int)ceilf(maxs[k] / 16);
					tmin[k] = bmin * 16;
					ext[k] = (bmax - bmin) * 16;
				}
				const int w = ext[0] / 16 + 1, h = ext[1] / 16 + 1;
				if (w > 64 || h > 64 || (size_t)bf.lightofs + (size_t)w * h > (size_t)lightLen)
					continue;

				Hit hit;
				hit.face = match;
				int px, py;
				if (!Place(w, h, hit.lf.page, px, py))
					continue;
				// up to four lightmaps follow each other, one per light style (255 ends the list)
				auto sample = [&](int layer, int i, int k) -> int
				{
					const size_t s = (size_t)bf.lightofs + (size_t)layer * w * h + i;
					return haveLit && s * 3 + 2 < lit.size() - 8 ? rgb[s * 3 + k] : lighting[s];
				};
				std::vector<float> steady(w * h * 3, 0.0f);
				struct Anim { int style, page, x, y; };
				std::vector<Anim> anims;
				for (int layer = 0; layer < 4 && bf.styles[layer] != 255; layer++)
				{
					if ((size_t)bf.lightofs + (size_t)(layer + 1) * w * h > (size_t)lightLen)
						break;
					const int style = bf.styles[layer];
					if (style >= 1 && style <= 11)
					{
						Anim an = { style, 0, 0, 0 };
						if (!Place(w, h, an.page, an.x, an.y))
							continue;
						for (int i = 0; i < w * h; i++)
							for (int k = 0; k < 3; k++)
								pages[an.page].rgb[((an.y + i / w) * ATLAS + an.x + i % w) * 3 + k] = (unsigned char)sample(layer, i, k);
						anims.push_back(an);
					}
					else if (styleScale[style] > 0)
						for (int i = 0; i < w * h; i++)
							for (int k = 0; k < 3; k++)
								steady[i * 3 + k] += sample(layer, i, k) * styleScale[style];
				}
				Page &pg = pages[hit.lf.page];
				for (int i = 0; i < w * h; i++)
					for (int k = 0; k < 3; k++)
						pg.rgb[((py + i / w) * ATLAS + px + i % w) * 3 + k] = (unsigned char)std::min(255.0f, steady[i * 3 + k]);
				Texture *tex = match->texdef.Tex();
				hit.lf.face = match;
				auto lmCoord = [&](size_t i, int x, int y)
				{
					return glm::vec2((x + (sv[i].x - tmin[0]) / 16.0f + 0.5f) / ATLAS, (y + (sv[i].y - tmin[1]) / 16.0f + 0.5f) / ATLAS);
				};
				for (size_t i = 0; i < pts.size(); i++)
				{
					hit.lf.pts.push_back(pts[i]);
					hit.lf.st.push_back(glm::vec2(sv[i].x / tex->width, sv[i].y / tex->height));
					hit.lf.lm.push_back(lmCoord(i, px, py));
				}
				for (const Anim &an : anims)
				{
					StyleLayer sl;
					sl.style = an.style;
					sl.page = an.page;
					for (size_t i = 0; i < pts.size(); i++)
						sl.lm.push_back(lmCoord(i, an.x, an.y));
					hit.lf.animated.push_back(std::move(sl));
				}
				hits.push_back(std::move(hit));
			}
			std::stable_sort(hits.begin(), hits.end(), [](const Hit &a, const Hit &b) { return a.face < b.face; });
			for (size_t i = 0; i < hits.size(); )
			{
				size_t j = i;
				while (j < hits.size() && hits[j].face == hits[i].face)
					j++;
				Face *f = hits[i].face;
				f->qlGen = generation;
				f->qlFirst = (int)lfaces.size();
				f->qlCount = (int)(j - i);
				f->qlSig = FaceSig(f);
				for (size_t k = i; k < j; k++)
					lfaces.push_back(std::move(hits[k].lf));
				i = j;
			}
			loaded = !lfaces.empty();
			Log::Print((std::string(".LIT Preview: ") + std::to_string(lfaces.size()) + " lit surfaces on " + std::to_string(hits.size()) + " matched, " +
				std::to_string(unmatched) + " compiler faces not matched to an editor face (shown with the normal lighting)\n").c_str());
			if (!loaded)
			{
				why = "no compiled face matched the map";
				return false;
			}
			return true;
		}

		struct Job { std::string qbsp, light, workDir, mapPath, bspPath, qbspArgs, lightArgs; };

		int RunTool(const std::string &command, const std::string &dir)
		{
			SECURITY_ATTRIBUTES sa = { sizeof(sa), NULL, TRUE };
			HANDLE out = CreateFileA(logPath.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
			if (out == INVALID_HANDLE_VALUE)
				return -1;
			std::string head = "\r\n> " + command + "\r\n";
			DWORD wrote;
			WriteFile(out, head.data(), (DWORD)head.size(), &wrote, NULL);
			STARTUPINFOA si = { sizeof(si) };
			si.dwFlags = STARTF_USESTDHANDLES;
			si.hStdOutput = si.hStdError = out;
			si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
			PROCESS_INFORMATION pi = {};
			std::string line = command;
			BOOL ok = CreateProcessA(NULL, &line[0], NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, dir.empty() ? NULL : dir.c_str(), &si, &pi);
			if (!ok)
			{
				CloseHandle(out);
				return -1;
			}
			WaitForSingleObject(pi.hProcess, INFINITE);
			DWORD code = 1;
			GetExitCodeProcess(pi.hProcess, &code);
			CloseHandle(pi.hProcess);
			CloseHandle(pi.hThread);
			CloseHandle(out);
			return (int)code;
		}

		void Worker(Job job)
		{
			int code = RunTool("\"" + job.qbsp + "\" " + job.qbspArgs + " \"" + job.mapPath + "\" \"" + job.bspPath + "\"", job.workDir);
			if (code == 0)
				code = RunTool("\"" + job.light + "\" " + job.lightArgs + " \"" + job.bspPath + "\"", job.workDir);
			state = code == 0 ? 2 : 3;
		}

		void PrintLogTail()
		{
			std::vector<unsigned char> d;
			if (!ReadAll(logPath, d))
				return;
			std::string s(d.begin(), d.end());
			// one clean line each: split on \r and \n, trim, drop blanks and progress-only lines (100%*****, [ 45%])
			std::vector<std::string> out;
			std::string cur;
			s.push_back('\n');
			for (char c : s)
			{
				if (c != '\r' && c != '\n')
				{
					cur.push_back(c);
					continue;
				}
				size_t a = cur.find_first_not_of(" \t");
				size_t b = cur.find_last_not_of(" \t");
				std::string t = a == std::string::npos ? std::string() : cur.substr(a, b - a + 1);
				cur.clear();
				if (t.empty() || t.find_first_not_of("0123456789.%*=#[]|/\\- ") == std::string::npos)
					continue;
				out.push_back(t);
			}
			size_t from = out.size() > 14 ? out.size() - 14 : 0;
			for (size_t i = from; i < out.size(); i++)
				Log::Print(("  " + out[i] + "\n").c_str());
		}
	}

	double runStart = 0;	// Sys_DoubleTime when Run started the compile

	bool Loaded() { return loaded; }

	static void SwitchOn()
	{
		enabled = true;
		if (g_cfgUI.EnhancedLighting)
		{	// the two lightings exclude each other
			g_cfgUI.EnhancedLighting = 0;
			g_qeconfig.Save();
		}
	}

	void Toggle()
	{
		if (!loaded)
		{	// nothing compiled yet: the button compiles
			Run();
			return;
		}
		if (enabled)
			enabled = false;
		else
			SwitchOn();
		WndMain_UpdateMenuFilters(GetMenu(g_hwndMain));
		WndMain_UpdateToggleBand();
		WndMain_UpdateWindows(W_CAMERA);
	}

	void Run()
	{
		if (state == 1)
		{
			Log::Print(".LIT Preview is still running\n");
			return;
		}
		Build::Load();
		const std::string tools = Build::settings.tools;
		if (tools.empty())
		{
			Log::Print(".LIT Preview needs the Tools folder (qbsp.exe, light.exe): set it in File > Build > Build Settings\n");
			return;
		}
		char tmp[MAX_PATH];
		GetTempPathA(MAX_PATH, tmp);
		tempDir = std::string(tmp) + "sge_quick\\";
		CreateDirectoryA(tempDir.c_str(), NULL);
		logPath = tempDir + "quick.log";
		DeleteFileA(logPath.c_str());

		Job job;
		job.mapPath = tempDir + "quick.map";
		job.bspPath = tempDir + "quick.bsp";
		DeleteFileA(job.bspPath.c_str());
		DeleteFileA((tempDir + "quick.lit").c_str());
		{
			std::ofstream out(job.mapPath, std::ios::out | std::ios::trunc);
			if (out.fail())
			{
				Log::Print(".LIT Preview: couldn't write the temp map\n");
				return;
			}
			MapWriter writer;
			writer.forCompile = true;
			writer.WriteMap(g_map, out);
		}
		job.qbsp = tools + "\\qbsp.exe";
		job.light = tools + "\\light.exe";
		job.qbspArgs = Build::ReadIni("quick", "qbsp", "");
		job.lightArgs = Build::ReadIni("quick", "light", "-lit");
		// wad paths in the map are relative to where it is edited
		job.workDir = g_map.hasFilename && !Build::FolderOf(g_map.name).empty() ? Build::FolderOf(Build::FullPath(g_map.name)) : tools;
		state = 1;
		runStart = Sys_DoubleTime();
		Log::Print(".LIT Preview: compiling (qbsp + light, no vis)...\n");
		WndMain_Status(".LIT Preview: compiling...", 0);
		std::thread(Worker, job).detach();
	}

	void Poll()
	{
		const int s = state;
		if (s < 2)
			return;
		state = 0;
		const double compileTime = Sys_DoubleTime() - runStart;
		if (s == 3)
		{
			PrintLogTail();
			Log::PrintColor(_S(".LIT Preview failed after %2 s\n") << compileTime, Log::ErrorColor);
			WndMain_Status(".LIT Preview failed", 0);
			return;
		}
		std::string why;
		const double loadStart = Sys_DoubleTime();
		if (Load(tempDir + "quick.bsp", tempDir + "quick.lit", why))
		{
			const double now = Sys_DoubleTime();
			Log::PrintColor(_S(".LIT Preview built in %2 s (compile %2 s, load %2 s)\n") << (now - runStart) << compileTime << (now - loadStart), Log::GoodColor);
			SwitchOn();
			Sky::Reload();
			WndMain_UpdateMenuFilters(GetMenu(g_hwndMain));
			WndMain_UpdateToggleBand();
			WndMain_Status(".LIT Preview: done", 0);
		}
		else
		{
			PrintLogTail();
			Log::Print((".LIT Preview: " + why + "\n").c_str());
			WndMain_Status(".LIT Preview failed", 0);
		}
		WndMain_UpdateWindows(W_CAMERA);
	}

	void BeginFrame()
	{
		frame++;
	}

	int staleFaces = 0;
	unsigned staleSince = 0;

	// binds the face's texture; a '{' texture is cut out as in the normal view (View > Show Alpha Transparency)
	static void BindFace(Face *face)
	{
		Texture *tex = face->texdef.Tex();
		Textures::Frame(tex)->Bind();
		if (g_bFenceAlpha && !tex->name.empty() && tex->name[0] == '{')
			glEnable(GL_ALPHA_TEST);
		else
			glDisable(GL_ALPHA_TEST);
	}

	void DrawPass(Brush *list, const glm::vec3 &eye)
	{
		if (!loaded || !enabled || !glActiveTexture)
			return;
		for (unsigned id : deadTex)
			glDeleteTextures(1, &id);
		deadTex.clear();
		for (Page &p : pages)
			if (!p.id)
			{
				glGenTextures(1, &p.id);
				glBindTexture(GL_TEXTURE_2D, p.id);
				glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
				glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
				glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP);
				glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP);
				glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
				glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, ATLAS, ATLAS, 0, GL_RGB, GL_UNSIGNED_BYTE, p.rgb.data());
				p.rgb.clear();
				p.rgb.shrink_to_fit();
			}

		glPushAttrib(GL_ENABLE_BIT | GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_CURRENT_BIT | GL_POLYGON_BIT);
		glDisable(GL_CULL_FACE);
		glDisable(GL_BLEND);
		glEnable(GL_DEPTH_TEST);
		glDepthFunc(GL_LEQUAL);
		glAlphaFunc(GL_GREATER, 0.5f);	// BindFace switches the test on for fence textures
		glEnable(GL_POLYGON_OFFSET_FILL);
		glPolygonOffset(-1.0f, -1.0f);
		glColor4f(1, 1, 1, 1);
		glActiveTexture(GL_TEXTURE0);
		glEnable(GL_TEXTURE_2D);
		glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
		glActiveTexture(GL_TEXTURE1);
		glEnable(GL_TEXTURE_2D);
		glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_COMBINE);
		glTexEnvi(GL_TEXTURE_ENV, GL_COMBINE_RGB, GL_MODULATE);
		glTexEnvi(GL_TEXTURE_ENV, GL_SOURCE0_RGB, GL_PREVIOUS);
		glTexEnvi(GL_TEXTURE_ENV, GL_SOURCE1_RGB, GL_TEXTURE);
		glTexEnvf(GL_TEXTURE_ENV, GL_RGB_SCALE, 2.0f);	// overbright: 128 is the texture as it is

		std::vector<const LFace*> animated;	// drawn faces that flickering lights reach
		int stale = 0;
		staleFaces = 0;
		for (Brush *brush = list->Next(); brush != list; brush = brush->Next())
		{
			if (brush->IsFiltered() || brush->owner->IsPoint() || (brush->showFlags & BFL_TRANS))
				continue;
			for (Face *face = brush->faces; face; face = face->fnext)
			{
				if (face->qlGen != generation || face->qlCount <= 0 || !face->texdef.Tex())
					continue;
				if (face->qlFirst < 0 || (size_t)(face->qlFirst + face->qlCount) > lfaces.size())
					continue;
				if (face->GetWinding().Count() < 3 || FaceSig(face) != face->qlSig)
				{
					stale++;
					continue;
				}
				if (glm::dot(glm::vec3(face->plane.normal), eye - glm::vec3(face->GetWinding()[0]->point)) <= 0)
				{
					face->qlDrawn = frame;
					continue;
				}
				face->qlDrawn = frame;
				glActiveTexture(GL_TEXTURE0);
				BindFace(face);
				int boundPage = -1;
				for (int k = 0; k < face->qlCount; k++)
				{
					const LFace &lf = lfaces[face->qlFirst + k];
					if (lf.page != boundPage)
					{
						glActiveTexture(GL_TEXTURE1);
						glBindTexture(GL_TEXTURE_2D, pages[lf.page].id);
						boundPage = lf.page;
					}
					glBegin(GL_POLYGON);
					for (size_t i = 0; i < lf.pts.size(); i++)
					{
						glMultiTexCoord2f(GL_TEXTURE0, lf.st[i].x, lf.st[i].y);
						glMultiTexCoord2f(GL_TEXTURE1, lf.lm[i].x, lf.lm[i].y);
						glVertex3fv(&lf.pts[i][0]);
					}
					glEnd();
					if (!lf.animated.empty())
						animated.push_back(&lf);
				}
			}
		}
		if (!animated.empty())
		{	// the animated light styles are added on top, so their brightness changes without a recompile
			g_bAnimModelsDrawn = true;	// keeps the redraw timer repainting the camera
			const float black[4] = { 0, 0, 0, 1 };	// added light: fog adds nothing
			GLfloat fogCol[4];
			glGetFloatv(GL_FOG_COLOR, fogCol);
			glFogfv(GL_FOG_COLOR, black);
			glEnable(GL_BLEND);
			glBlendFunc(GL_SRC_ALPHA, GL_ONE);
			glDepthMask(GL_FALSE);
			for (const LFace *lf : animated)
			{
				glActiveTexture(GL_TEXTURE0);
				BindFace(lf->face);
				glActiveTexture(GL_TEXTURE1);
				for (const StyleLayer &sl : lf->animated)
				{
					glBindTexture(GL_TEXTURE_2D, pages[sl.page].id);
					// a style goes up to double brightness and a color stops at 1: the rest is a second pass
					for (float left = LightStyle_Scale(sl.style); left > 0.001f; left -= 1.0f)
					{
						const float c = std::min(1.0f, left);
						glColor4f(c, c, c, 1);
						glBegin(GL_POLYGON);
						for (size_t i = 0; i < lf->pts.size(); i++)
						{
							glMultiTexCoord2f(GL_TEXTURE0, lf->st[i].x, lf->st[i].y);
							glMultiTexCoord2f(GL_TEXTURE1, sl.lm[i].x, sl.lm[i].y);
							glVertex3fv(&lf->pts[i][0]);
						}
						glEnd();
					}
				}
			}
			glFogfv(GL_FOG_COLOR, fogCol);
		}
		glActiveTexture(GL_TEXTURE1);
		glTexEnvf(GL_TEXTURE_ENV, GL_RGB_SCALE, 1.0f);
		glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
		glBindTexture(GL_TEXTURE_2D, 0);
		glDisable(GL_TEXTURE_2D);
		glActiveTexture(GL_TEXTURE0);
		glPopAttrib();

		staleFaces = stale;
		if (stale > 0 && !staleSince)
			staleSince = GetTickCount();
		else if (stale == 0)
			staleSince = 0;
		static int shown = -1;
		if (stale != lastStale)
		{
			lastStale = stale;
			if (stale > 0 || shown > 0)
			{
				WndMain_Status(stale > 0 ? (std::string(".LIT Preview: stale, ") + std::to_string(stale) + " edited faces use the normal lighting (F10 to recompile)").c_str() : ".LIT Preview: up to date", 0);
				shown = stale;
			}
		}
	}
}
