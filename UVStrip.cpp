//==============================
//	UVStrip.cpp
//==============================

#include "pre.h"
#include "qe3.h"
#include "UVStrip.h"
#include "UVStripMath.h"
#include "CmdTextureMod.h"
#include "Command.h"
#include "Log.h"
#include "map.h"
#include "select.h"
#include "surface.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace
{
	using UVStrip::Params;
	const size_t MAX_SELECTED = 512;

	std::vector<Face*> faces;	// by uid, so the picking order doesn't matter
	UVStripMath::Layout layout;
	Params cur;
	bool aligned = false;		// every face shows cur
	uint64_t geoSig = 0, texSig = 0;
	std::unordered_map<uint64_t, Params> known;	// what was set here before: undo and picking the faces again bring it back

	double Rad(double deg) { return deg * 3.14159265358979323846 / 180.0; }
	double Round3(double v) { return floor(v * 1000 + 0.5) / 1000; }

	// same math as Winding::TextureCoordinates
	glm::dvec2 FaceTexel(Face *f, const TexDef &td, const dvec3 &p)
	{
		double s, t;
		if (td.valve)
		{
			s = glm::dot(p, td.axis[0]);
			t = glm::dot(p, td.axis[1]);
		}
		else
		{
			dvec3 ax[2];
			f->plane.GetTextureAxis(ax[0], ax[1]);
			const double ss = glm::dot(p, ax[0]), tt = glm::dot(p, ax[1]);
			const double c = cos(Rad(td.rotate)), n = sin(Rad(td.rotate));
			s = c * ss - n * tt;
			t = n * ss + c * tt;
		}
		return glm::dvec2(s / (td.scale[0] ? td.scale[0] : 1) + td.shift[0], t / (td.scale[1] ? td.scale[1] : 1) + td.shift[1]);
	}

	// a face's texture settings that show p at the face's place on the layout
	TexDef Make(Face *f, const UVStripMath::Frame &fr, const Params &p)
	{
		TexDef td = f->texdef;
		Texture *tex = td.Tex();
		const double size[2] = { (double)(std::max)(1, tex ? tex->width : 1), (double)(std::max)(1, tex ? tex->height : 1) };
		const double c = cos(Rad(p.ang)), n = sin(Rad(p.ang));
		if (g_map.valve220)
		{
			const dvec3 dir[2] = { fr.GS * c - fr.GT * n, fr.GS * n + fr.GT * c };
			const double scale[2] = { p.su, p.sv };
			const glm::dvec2 mid = UVStrip::Texel(p, fr.at);
			td.valve = true;
			for (int i = 0; i < 2; i++)
			{	// unit axes: a face that is stretched to fit its place gets that in its scale
				double k = glm::length(dir[i]);
				if (fabs(k - 1) < 1e-5)
					k = 1;
				td.axis[i] = dir[i] / glm::length(dir[i]);
				const double sc = scale[i] / k;
				td.scale[i] = (float)sc;
				td.shift[i] = (float)fmod(mid[i] - glm::dot(fr.o, td.axis[i]) / sc, size[i]);
			}
			td.rotate = (float)UVStrip::Wrap(p.ang);
		}
		else
		{	// as near as the axis projection gets: no skew, three texels, back onto the plane
			const double ls = glm::length(fr.WS);
			const dvec3 S = fr.WS / ls, up = fr.WT - S * glm::dot(fr.WT, S);
			auto world = [&](double u, double v) {
				const double a = (u - p.ou) * p.su, b = (v - p.ov) * p.sv;
				return fr.o + fr.WS * (a * c + b * n - fr.at.x) + up * (-a * n + b * c - fr.at.y);
			};
			dvec3 p1 = world(0, 0), p2 = world(1, 0), p3 = world(0, 1);
			Surface::AbsoluteToLocal(f->plane, td, p1, p2, p3);
			// it rounds the scale, which slides the texture on faces far from the map's origin: pin the middle
			const glm::dvec2 d = UVStrip::Texel(p, fr.at) - FaceTexel(f, td, fr.o);
			for (int i = 0; i < 2; i++)
			{
				const double sh = fmod(td.shift[i] + d[i], size[i]), whole = floor(sh + 0.5);
				td.shift[i] = (float)(fabs(sh - whole) < 0.01 ? whole : sh);
			}
		}
		return td;
	}

	void Mix(uint64_t &h, const void *data, size_t n)
	{
		const unsigned char *b = (const unsigned char*)data;
		for (size_t i = 0; i < n; i++)
			h = (h ^ b[i]) * 1099511628211ull;
	}

	void Signatures(const std::vector<Face*> &v, uint64_t &geo, uint64_t &tex)
	{
		geo = tex = 14695981039346656037ull;
		Mix(geo, &g_map.valve220, sizeof(g_map.valve220));
		for (Face *f : v)
		{
			Mix(geo, &f->uid, sizeof(f->uid));
			Winding &w = f->GetWinding();
			for (int i = 0; i < w.Count(); i++)
				Mix(geo, &w[i]->point[0], 3 * sizeof(float));
			const TexDef &td = f->texdef;
			Mix(tex, td.shift, sizeof(td.shift));
			Mix(tex, td.scale, sizeof(td.scale));
			Mix(tex, &td.rotate, sizeof(td.rotate));
			if (td.valve)
				Mix(tex, &td.axis[0][0], 3 * sizeof(double)), Mix(tex, &td.axis[1][0], 3 * sizeof(double));
			const std::string &name = f->texdef.Name();
			Mix(tex, name.c_str(), name.size() + 1);
		}
	}

	uint64_t Key() { return geoSig ^ (texSig * 31 + 7); }

	void DoLayout()
	{
		std::vector<UVStripMath::Poly> polys(faces.size());
		for (size_t i = 0; i < faces.size(); i++)
		{
			Winding &w = faces[i]->GetWinding();
			for (int k = 0; k < w.Count(); k++)
				polys[i].p.push_back(dvec3(w[k]->point));
			polys[i].n = dvec3(faces[i]->plane.normal);
		}
		layout = UVStripMath::Unwrap(polys, g_map.valve220);
	}

	// what the first face shows now, in the layout's terms
	Params Read()
	{
		Params p;
		Face *f = faces[0];
		const UVStripMath::Frame &fr = layout.frames[0];
		const glm::dvec2 at = FaceTexel(f, f->texdef, fr.o), ds = FaceTexel(f, f->texdef, fr.o + fr.WS) - at, dt = FaceTexel(f, f->texdef, fr.o + fr.WT) - at;
		const double lu = sqrt(ds.x * ds.x + dt.x * dt.x), lv = sqrt(ds.y * ds.y + dt.y * dt.y);
		if (lu > 1e-6 && lv > 1e-6)
		{
			// a mirrored texture keeps its sign: on X or on Y, whichever leaves the smaller angle
			const bool mirror = ds.x * dt.y - dt.x * ds.y < 0;
			p.su = 1 / lu;
			p.sv = (mirror ? -1 : 1) / lv;
			p.ang = UVStrip::Wrap(atan2(-dt.x, ds.x) * 180.0 / 3.14159265358979323846);
			if (mirror && fabs(p.ang) > 90)
			{
				p.su = -p.su;
				p.sv = -p.sv;
				p.ang = UVStrip::Wrap(p.ang + 180);
			}
			// float dust
			if (fabs(p.ang - floor(p.ang + 0.5)) < 0.002)
				p.ang = floor(p.ang + 0.5);
			if (fabs(p.su - Round3(p.su)) < 0.00002)
				p.su = Round3(p.su);
			if (fabs(p.sv - Round3(p.sv)) < 0.00002)
				p.sv = Round3(p.sv);
			if (!p.su) p.su = 1;
			if (!p.sv) p.sv = 1;
		}
		const glm::dvec2 d = at - UVStrip::Texel(p, fr.at);
		p.ou = d.x;
		p.ov = d.y;
		return p;
	}

	// does every face show what 'want' says, give or take whole tiles
	template <class Fn> bool Matches(Fn want)
	{
		const double reach = g_map.valve220 ? 0.3 : 1.5;	// texels: the standard format rounds its scales
		for (size_t i = 0; i < faces.size(); i++)
		{
			Face *f = faces[i];
			Texture *tex = f->texdef.Tex();
			const glm::dvec2 size((std::max)(1, tex ? tex->width : 1), (std::max)(1, tex ? tex->height : 1));
			Winding &w = f->GetWinding();
			glm::dvec2 first(0);
			for (int k = 0; k < w.Count(); k++)
			{
				const dvec3 p(w[k]->point);
				glm::dvec2 d = FaceTexel(f, f->texdef, p) - want(i, p);
				if (k == 0)
					first = glm::floor(d / size + 0.5) * size;
				d -= first;
				if (fabs(d.x) > reach || fabs(d.y) > reach)
					return false;
			}
		}
		return true;
	}

	bool Shows(const Params &p)
	{
		std::vector<TexDef> defs;
		for (size_t i = 0; i < faces.size(); i++)
			defs.push_back(Make(faces[i], layout.frames[i], p));
		return Matches([&](size_t i, const dvec3 &q) { return FaceTexel(faces[i], defs[i], q); });
	}

	// faces on one plane with one projection: a plain wall, which joins up without any unwrapping
	bool Plain()
	{
		for (Face *f : faces)
			if (glm::dot(f->plane.normal, faces[0]->plane.normal) < 0.9999)
				return false;
		return Matches([&](size_t, const dvec3 &q) { return FaceTexel(faces[0], faces[0]->texdef, q); });
	}

	// follow the selection and whatever else changed the faces. The stored pointers are
	// only good right after this: always called first
	bool Sync()
	{
		std::vector<Face*> now;
		if (Selection::NumFaces() <= (int)MAX_SELECTED)
			for (Face *f : Selection::faces)
				if (f && f->owner && f->HasWinding() && f->GetWinding().Count() > 2)
					now.push_back(f);
		std::sort(now.begin(), now.end(), [](Face *a, Face *b) { return a->uid < b->uid; });
		if (now.size() < 2)
		{
			faces.clear();
			aligned = false;
			return false;
		}
		uint64_t geo, tex;
		Signatures(now, geo, tex);
		if (now == faces && geo == geoSig && tex == texSig)
			return true;

		const bool sameShape = now == faces && geo == geoSig;
		faces = now;
		geoSig = geo;
		texSig = tex;
		if (!sameShape)
			DoLayout();
		auto it = known.find(Key());
		if (it != known.end())
		{
			cur = it->second;
			aligned = true;
		}
		else
		{
			cur = Read();
			aligned = Shows(cur) && !Plain();
		}
		return true;
	}

	std::unordered_map<Face*, TexDef> todo;
	void Change(Face *f, int)
	{
		auto it = todo.find(f);
		if (it != todo.end())
			f->texdef = it->second;
	}
}

bool UVStrip::Can() { return Sync(); }
bool UVStrip::On() { return Sync() && aligned; }
const UVStrip::Params &UVStrip::Get() { return cur; }
const std::vector<std::vector<glm::dvec2>> &UVStrip::Flat() { return layout.flat; }
glm::dvec2 UVStrip::Size() { return layout.size; }

double UVStrip::Wrap(double a)
{
	a = fmod(a, 360.0);
	return a > 180 ? a - 360 : a <= -180 ? a + 360 : a;
}

glm::dvec2 UVStrip::Texel(const Params &p, const glm::dvec2 &at)
{
	const double c = cos(Rad(p.ang)), n = sin(Rad(p.ang));
	return glm::dvec2((at.x * c - at.y * n) / p.su + p.ou, (at.x * n + at.y * c) / p.sv + p.ov);
}

UVStrip::Params UVStrip::KeepAt(Params p, const Params &was, const glm::dvec2 &at)
{
	const glm::dvec2 d = Texel(was, at) - Texel(p, at);
	p.ou += d.x;
	p.ov += d.y;
	return p;
}

void UVStrip::Write(CmdTextureMod *cmd, const Params &p)
{
	todo.clear();
	for (size_t i = 0; i < faces.size(); i++)
		todo.emplace(faces[i], Make(faces[i], layout.frames[i], p));
	cmd->Modify(Change, 0);
	todo.clear();
	cur = p;
	aligned = true;
	Signatures(faces, geoSig, texSig);	// our own change: nothing to read back
	if (known.size() > 4096)
		known.clear();
	known[Key()] = p;
}

void UVStrip::Apply(const Params &p)
{
	if (!Sync())
		return;
	CmdTextureMod *cmd = new CmdTextureMod();
	cmd->UseFaces(faces);
	Write(cmd, p);
	g_cmdQueue.Complete(cmd);
}

void UVStrip::Unwrap()
{
	if (!Sync())
		return;
	// the size the texture has now, level and from the top left corner
	Params p;
	const TexDef &td = Selection::faces.front()->texdef;
	p.su = fabs(aligned ? cur.su : td.scale[0] ? td.scale[0] : 1);
	p.sv = fabs(aligned ? cur.sv : td.scale[1] ? td.scale[1] : 1);
	Apply(p);
	{
		std::string corners;
		for (Face *f : faces)
			corners += std::to_string(f->GetWinding().Count()) + " ";
		char buf[160];
		snprintf(buf, sizeof(buf), "Unwrap: %d faces, %d piece(s), %d grid, %d strip, %.0f x %.0f units. Corners per face: ", (int)faces.size(), layout.parts, layout.grids, layout.strips, layout.size.x, layout.size.y);
		Log::Print((std::string(buf) + corners.substr(0, 200) + "\n").c_str());
	}
	WndMain_UpdateWindows(W_SCENE | W_SURF);
}
