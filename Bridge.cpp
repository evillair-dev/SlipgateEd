//==============================
//	Bridge.cpp
//==============================

#include "pre.h"
#include "qe3.h"
#include "map.h"
#include "select.h"
#include "face.h"
#include "brush.h"
#include "Command.h"
#include "CmdAddRemove.h"
#include "Groups.h"
#include "Theme.h"
#include "Window.h"
#include "Log.h"
#include "Bridge.h"
#include "BridgeMath.h"
#include <commctrl.h>
#include <algorithm>
#include <set>
#include <map>
#include <array>

bool Bridge::active = false;
std::vector<std::vector<vec3>> Bridge::rings;
std::vector<std::vector<vec3>> Bridge::fill;

namespace
{
	const int MAX_CUTS = 64;
	bool straight = false;		// Generate > Bridge (a plain loft) instead of Arch Bridge
	int MinCuts() { return straight ? 0 : 1; }
	const char *Name() { return straight ? "Bridge" : "Arch Bridge"; }
	enum { ID_CUTS = 4301, ID_GROUP, ID_SKIP, ID_FLOW, ID_WARN, ID_FILL, ID_SPIN = 4320, ID_INFO };

	HWND g_dlg = NULL;
	int cuts = 6;
	bool flowTex = true;		// textures carry on from one segment to the next
	bool ready = false;			// the panel's checkboxes exist (the spinner fires change messages while it is built)
	bool skipInside = true;		// the faces between segments (and against the picked faces) get "skip"
	bool fillOn = false;		// Fill: brushes above the arch out to a rectangle
	bool canFill = false;		// the faces look the same way (a round arch), so there is a rectangle to fill

	// the two picked faces, copied at the start so nothing dangles if the map changes
	std::vector<vec3> fa, fb;
	vec3 na, nb;
	Face *texSrc = nullptr;		// a copy of face A: the new brushes take its texture

	typedef BridgeMath::iv iv;

	std::string warnText;		// shown in the panel: why the arch may look wrong, or why it is refused
	bool refused = false;

	// how well the two faces line up; sets warnText / refused
	void CheckFaces()
	{
		warnText.clear();
		refused = false;
		const int n = (int)fa.size();
		if (n < 3 || (int)fb.size() != n)
			return;
		vec3 ca(0), cb(0);
		for (int i = 0; i < n; i++) { ca += fa[i]; cb += fb[i]; }
		ca /= (float)n; cb /= (float)n;
		const vec3 d = cb - ca;
		const float k = glm::length(d);
		if (k < 1.0f)
		{
			warnText = "Faces overlap.";
			refused = true;
			return;
		}
		const vec3 nA = glm::normalize(na), nB = glm::normalize(nb);
		const float nd = glm::dot(nA, nB);
		if (straight)
		{
			if (glm::dot(nA, d) <= 0 && glm::dot(nB, -d) <= 0)
			{
				warnText = "Faces look away from each other.";
				refused = true;
			}
			else if (glm::dot(nA, d) <= 0 || glm::dot(nB, -d) <= 0 || nd > 0.5f)
				warnText = "Faces not facing: may look wrong";
			return;
		}
		if (nd < 0.7f && glm::dot(nA, d) <= 0 && glm::dot(nB, -d) <= 0)
		{
			warnText = "Faces look away from each other.";
			refused = true;
			return;
		}
		if (nd > 0.7f)
		{
			vec3 dp = d - nA * glm::dot(d, nA);
			if (glm::length(dp) < 0.1f * k)
			{
				warnText = "No gap between the faces.";
				refused = true;
				return;
			}
		}
		std::vector<std::string> w;
		if (nd > 0.7f ? nd < 0.99f : (nd < -0.7f ? nd > -0.99f : true))
			w.push_back(nd > 0.7f || nd < -0.7f ? "the faces are not parallel" : "the faces are at an angle");
		// are the face edges lined up with the way across the gap?
		auto edgesAligned = [&](const std::vector<vec3> &f, const vec3 &nn) {
			vec3 dp = d - nn * glm::dot(d, nn);
			if (glm::length(dp) < 1e-3f) return true;
			dp = glm::normalize(dp);
			for (size_t i = 0; i < f.size(); i++)
			{
				vec3 e = f[(i + 1) % f.size()] - f[i];
				e -= nn * glm::dot(e, nn);
				if (glm::length(e) < 1e-3f) continue;
				float c = std::fabs(glm::dot(glm::normalize(e), dp));
				if (c > 0.99f || c < 0.14f) return true;		// within about 8 degrees of parallel or square
			}
			return false;
		};
		if (!edgesAligned(fa, nA) || !edgesAligned(fb, nB))
			w.push_back("the faces are offset sideways or turned");
		auto perim = [](const std::vector<vec3> &f) { float p = 0; for (size_t i = 0; i < f.size(); i++) p += glm::length(f[(i + 1) % f.size()] - f[i]); return p; };
		float pa = perim(fa), pb = perim(fb);
		if (pa > 0 && pb > 0 && (pb / pa < 0.8f || pb / pa > 1.25f))
			w.push_back("the faces differ in size");
		if (!w.empty())
			warnText = "Faces not aligned: may look wrong";
	}

	void UpdateWarn(HWND dlg)
	{
		if (!dlg)
			return;
		SetDlgItemTextA(dlg, ID_WARN, warnText.c_str());
		EnableWindow(GetDlgItem(dlg, IDOK), !refused);
	}

	/*
	Fill: the space between the arch's outside and the rectangle around it (the outer sides of the
	legs, up to the top of the arch). One brush per arch segment: the segment's outer edge at the
	bottom, and its two ring lines carried on outward from the arch's centre to the rectangle, with
	the rectangle's corner where they reach different sides. Each is the region between two rays
	from the centre, so it is convex and the pieces meet edge to edge
	*/
	void ComputeFill()
	{
		Bridge::fill.clear();
		canFill = false;
		const auto &R = Bridge::rings;
		const int n = (int)fa.size();
		if (straight || R.size() < 3 || n < 3 || glm::dot(glm::normalize(na), glm::normalize(nb)) < 0.99f)
			return;
		vec3 ca(0), cb(0);
		for (int i = 0; i < n; i++) { ca += fa[i]; cb += fb[i]; }
		ca /= (float)n; cb /= (float)n;
		const vec3 up = glm::normalize(na), d = cb - ca, dp = d - up * glm::dot(d, up);
		if (glm::length(dp) < 1.0f)
			return;
		const vec3 hx = glm::normalize(dp), wz = glm::cross(hx, up), O = ca + dp * 0.5f;
		canFill = true;
		if (!fillOn)
			return;
		// each ring's outermost corner, in the arch's plane (x across, y up from the springing)
		std::vector<glm::vec2> outer;
		float zmin = 1e30f, zmax = -1e30f;
		for (auto &r : R)
		{
			glm::vec2 best(0);
			float bd = -1;
			for (auto &p : r)
			{
				const vec3 q = p - O;
				const glm::vec2 v(glm::dot(q, hx), glm::dot(q, up));
				zmin = std::min(zmin, glm::dot(q, wz));
				zmax = std::max(zmax, glm::dot(q, wz));
				if (glm::dot(v, v) > bd) { bd = glm::dot(v, v); best = v; }
			}
			outer.push_back(best);
		}
		if (zmax - zmin < 1)
			return;
		const float L = outer.front().x, Rr = outer.back().x;
		float T = 0;
		for (auto &o : outer) T = std::max(T, o.y);
		if (Rr - L < 2 || T < 1)
			return;
		// where each ring line, carried on from the centre, meets the rectangle (and which side: 0 left, 1 top, 2 right)
		std::vector<glm::vec2> hit;
		std::vector<int> side;
		for (auto &o : outer)
		{
			glm::vec2 dir = glm::length(o) > 1e-3f ? glm::normalize(o) : glm::vec2(0, 1);
			float t = 1e30f;
			int sd = 1;
			if (dir.y > 1e-4f) { float k = (T - o.y) / dir.y; if (k < t) { t = k; sd = 1; } }
			if (dir.x < -1e-4f) { float k = (L - o.x) / dir.x; if (k < t) { t = k; sd = 0; } }
			if (dir.x > 1e-4f) { float k = (Rr - o.x) / dir.x; if (k < t) { t = k; sd = 2; } }
			if (t > 1e29f) t = 0;
			t = std::max(0.0f, t);
			hit.push_back(o + dir * t);
			side.push_back(sd);
		}
		auto to3 = [&](const glm::vec2 &v, float z) {
			const vec3 p = O + hx * v.x + up * v.y + wz * z;
			return vec3(std::round(p.x), std::round(p.y), std::round(p.z));
		};
		for (size_t j = 0; j + 1 < outer.size(); j++)
		{
			std::vector<glm::vec2> poly = { outer[j], outer[j + 1], hit[j + 1] };
			if (side[j] != side[j + 1] && std::abs(side[j] - side[j + 1]) == 1)
				poly.push_back(glm::vec2(std::min(side[j], side[j + 1]) == 0 ? L : Rr, T));
			poly.push_back(hit[j]);
			float area = 0;
			for (size_t i = 0; i < poly.size(); i++)
			{
				const glm::vec2 &a = poly[i], &b = poly[(i + 1) % poly.size()];
				area += a.x * b.y - b.x * a.y;
			}
			if (std::fabs(area) < 8)
				continue;	// the crown: nothing above it
			std::vector<vec3> prism;
			for (auto &v : poly) prism.push_back(to3(v, zmin));
			for (auto &v : poly) prism.push_back(to3(v, zmax));
			Bridge::fill.push_back(prism);
		}
	}

	// the cross sections (see BridgeMath.h)
	void Compute()
	{
		CheckFaces();
		UpdateWarn(g_dlg);
		if (refused)
		{
			Bridge::rings.clear();
			Bridge::fill.clear();
			return;
		}
		if (straight)
			BridgeMath::Loft(fa, fb, cuts, Bridge::rings);
		else
			BridgeMath::Rings(fa, fb, na, nb, cuts, Bridge::rings);
		ComputeFill();
		// debug: what the math was given and what it made
		Log::Print(_S("Bridge debug: cuts %i, nA (%g %g %g), nB (%g %g %g)") << cuts << na.x << na.y << na.z << nb.x << nb.y << nb.z);
		for (int w = 0; w < 2; w++)
		{
			const std::vector<vec3> &f = w ? fb : fa;
			for (size_t i = 0; i < f.size(); i++)
				Log::Print(_S("  face %s corner %i: (%g %g %g)") << (w ? "B" : "A") << (int)i << f[i].x << f[i].y << f[i].z);
		}
		for (size_t j = 0; j < Bridge::rings.size(); j++)
		{
			std::string line;
			for (auto &p : Bridge::rings[j])
			{
				char b[96];
				snprintf(b, sizeof b, " (%g %g %g)", p.x, p.y, p.z);
				line += b;
			}
			Log::Print(_S("  ring %i:%s") << (int)j << line.c_str());
		}
	}

	// one convex brush around two neighboring rings: the hull of their corners, found with whole
	// number math so coplanar corners really do share a plane
	Brush *MakeSegment(const std::vector<vec3> &r0, const std::vector<vec3> &r1, bool ringSkip = true)
	{
		std::vector<BridgeMath::plane_t> planes = BridgeMath::Hull(r0, r1);
		if (planes.empty())
			return nullptr;

		Texture *skipTex = nullptr;
		if (skipInside && ringSkip)
		{
			auto it = Textures::texMap.find("skip");
			if (it != Textures::texMap.end())
				skipTex = it->second;
		}
		std::set<iv> ringA, ringB;
		for (auto &p : r0) ringA.insert(BridgeMath::ToI(p));
		for (auto &p : r1) ringB.insert(BridgeMath::ToI(p));
		auto inRing = [](const std::set<iv> &r, const iv &a, const iv &b, const iv &c) { return r.count(a) && r.count(b) && r.count(c); };

		Brush *b = new Brush();
		b->owner = g_map.world;
		for (auto &pl : planes)
		{
			// Plane::FromPoints takes cross(p0 - p1, p2 - p1) as the normal: make that the outward one
			iv p0 = pl.p0, p1 = pl.p1, p2 = pl.p2;
			if (BridgeMath::Dot(BridgeMath::Cross(BridgeMath::Sub(p0, p1), BridgeMath::Sub(p2, p1)), pl.n) < 0)
				std::swap(p0, p2);
			Face *f = new Face(b, texSrc);
			if (skipTex && (inRing(ringA, pl.p0, pl.p1, pl.p2) || inRing(ringB, pl.p0, pl.p1, pl.p2)))
				f->texdef.Set(skipTex);
			f->plane.FromPoints(vec3((float)p0[0], (float)p0[1], (float)p0[2]),
				vec3((float)p1[0], (float)p1[1], (float)p1[2]),
				vec3((float)p2[0], (float)p2[1], (float)p2[2]));
		}
		if (!b->Build())
		{
			delete b;
			return nullptr;
		}
		return b;
	}

	// the texture on each leg unrolls along the arch: on every face of every segment the texture's
	// u runs along the path and v across it, and the shifts pick up where the segment before
	// stopped (read at the middle of the edge the two faces share)
	struct EdgeTex { double c[2]; };
	const int ALONG = 1, ACROSS = 0;	// which texdef axis runs along the arch (tested: the first one came out across)

	void AxesFor(Face *f, float rot, vec3 ax[2])
	{
		f->plane.GetTextureAxis(ax[0], ax[1]);
		if (rot != 0.0f)
		{
			vec3 n = CrossProduct(ax[0], ax[1]);
			n = n * -rot;
			VectorRotate(ax[0], n, ax[0]);
			VectorRotate(ax[1], n, ax[1]);
		}
	}

	void FaceAxes(Face *f, vec3 ax[2])
	{
		if (f->texdef.valve)
		{
			ax[0] = vec3(f->texdef.axis[0]);
			ax[1] = vec3(f->texdef.axis[1]);
			return;
		}
		AxesFor(f, f->texdef.rotate, ax);
	}

	void FlowTextures(const std::vector<std::pair<int, Brush*>> &segs)
	{
		typedef std::pair<iv, iv> Key;
		std::map<Key, EdgeTex> prev;
		int prevIdx = -10;
		auto centerOf = [](const std::vector<vec3> &r) { vec3 c(0); for (auto &p : r) c += p; return c / (float)r.size(); };
		for (auto &sg : segs)
		{
			const int j = sg.first;
			std::set<iv> r0, r1;
			for (auto &p : Bridge::rings[j]) r0.insert(BridgeMath::ToI(p));
			for (auto &p : Bridge::rings[j + 1]) r1.insert(BridgeMath::ToI(p));
			vec3 path = centerOf(Bridge::rings[j + 1]) - centerOf(Bridge::rings[j]);
			if (glm::length(path) < 1e-4f)
				continue;
			path = glm::normalize(path);
			std::map<Key, EdgeTex> cur;
			const bool follow = prevIdx == j - 1;
			for (Face *f = sg.second->faces; f; f = f->fnext)
			{
				if (!f->HasWinding() || !f->texdef.Tex())
					continue;
				std::vector<iv> h0, h1;
				for (int i = 0; i < f->GetWinding().Count(); i++)
				{
					iv p = BridgeMath::ToI(f->GetWinding().Vertex(i)->point);
					if (r0.count(p)) h0.push_back(p);
					if (r1.count(p)) h1.push_back(p);
				}
				if (h0.size() != 2 || h1.size() != 2)
					continue;		// a cap or a triangle: no edge to carry across
				auto key = [](iv a, iv b) { return a < b ? Key(a, b) : Key(b, a); };
				auto mid = [](const iv &a, const iv &b) { return vec3((float)(a[0] + b[0]) * 0.5f, (float)(a[1] + b[1]) * 0.5f, (float)(a[2] + b[2]) * 0.5f); };

				// where the texture is now at the start edge (kept for the first segment)
				const vec3 m0 = mid(h0[0], h0[1]), m1 = mid(h1[0], h1[1]);
				double c0[2];
				vec3 ax[2];
				FaceAxes(f, ax);
				for (int k = 0; k < 2; k++)
				{
					float sc = f->texdef.scale[k] ? f->texdef.scale[k] : 1.0f;
					c0[k] = (double)glm::dot(m0, ax[k]) / sc + f->texdef.shift[k];
				}
				const vec3 n = glm::normalize(vec3(f->plane.normal));
				vec3 tp = path - n * glm::dot(path, n);
				if (glm::length(tp) < 1e-3f)
					continue;
				tp = glm::normalize(tp);
				vec3 ac = glm::cross(n, tp);
				const float s0 = std::fabs(f->texdef.scale[0]) > 0 ? std::fabs(f->texdef.scale[0]) : 1.0f;
				const float s1 = std::fabs(f->texdef.scale[1]) > 0 ? std::fabs(f->texdef.scale[1]) : 1.0f;
				const float sg1 = f->texdef.scale[1] < 0 ? -1.0f : 1.0f;

				if (f->texdef.valve)
				{
					if (glm::dot(ac, ax[0]) < 0) ac = -ac;
					f->texdef.axis[ALONG] = dvec3(tp);
					f->texdef.axis[ACROSS] = dvec3(ac);
					f->texdef.scale[ALONG] = s1;
					f->texdef.scale[ACROSS] = s0 * sg1;
					ax[ALONG] = tp; ax[ACROSS] = ac;
				}
				else
				{	// turn the projection about the face's own axis until u points along the path
					float bestRot = 0, bestDot = -2;
					for (int step = 0; step < 720; step++)
					{
						float rot = step * 0.5f;
						vec3 t[2];
						AxesFor(f, rot, t);
						vec3 ap = t[ALONG] - n * glm::dot(t[ALONG], n);
						float l = glm::length(ap);
						if (l < 1e-4f) continue;
						float d = glm::dot(ap / l, tp);
						if (d > bestDot + 1e-6f) { bestDot = d; bestRot = rot; }
					}
					AxesFor(f, bestRot, ax);
					vec3 ap = ax[ALONG] - n * glm::dot(ax[ALONG], n), bp = ax[ACROSS] - n * glm::dot(ax[ACROSS], n);
					if (glm::dot(bp, ac) < 0) ac = -ac;
					float g0 = glm::dot(ap, tp), g1 = glm::dot(bp, ac);
					if (std::fabs(g0) < 0.05f || std::fabs(g1) < 0.05f)
						continue;		// the projection is nearly edge-on to this face: leave it
					f->texdef.rotate = bestRot;
					f->texdef.scale[ALONG] = g0 * s1;
					f->texdef.scale[ACROSS] = g1 * s0 * sg1;
				}

				double want[2] = { c0[0], c0[1] };
				if (follow)
				{
					auto it = prev.find(key(h0[0], h0[1]));
					if (it != prev.end()) { want[0] = it->second.c[0]; want[1] = it->second.c[1]; }
				}
				EdgeTex e;
				for (int k = 0; k < 2; k++)
				{
					float sc = f->texdef.scale[k] ? f->texdef.scale[k] : 1.0f;
					f->texdef.shift[k] = (float)(want[k] - (double)glm::dot(m0, ax[k]) / sc);
					e.c[k] = (double)glm::dot(m1, ax[k]) / sc + f->texdef.shift[k];
				}
				cur[key(h1[0], h1[1])] = e;
			}
			prev.swap(cur);
			prevIdx = j;
		}
	}

	class CmdBridge : public Command
	{
	public:
		CmdBridge(std::vector<Brush*> &made) : Command("Bridge")
		{
			selectOnDo = true;
			modifiesSelection = true;
			for (Brush *b : made)
				cmdAR.AddedBrush(b);
			state = LIVE;
		}
	private:
		CmdAddRemove cmdAR;
		void Do_Impl() { cmdAR.Do(); }
		void Undo_Impl() { cmdAR.Undo(); }
		void Redo_Impl() { cmdAR.Redo(); }
		void Sel_Impl() { if (state == DONE) cmdAR.Select(); }
	};

	void ReadFields(HWND dlg)
	{
		char buf[32];
		GetDlgItemTextA(dlg, ID_CUTS, buf, sizeof(buf));
		cuts = std::max(MinCuts(), std::min(MAX_CUTS, atoi(buf)));
		if (ready)
		{
			flowTex = SendDlgItemMessage(dlg, ID_FLOW, BM_GETCHECK, 0, 0) == BST_CHECKED;
			fillOn = SendDlgItemMessage(dlg, ID_FILL, BM_GETCHECK, 0, 0) == BST_CHECKED;
			skipInside = SendDlgItemMessage(dlg, ID_SKIP, BM_GETCHECK, 0, 0) == BST_CHECKED;
		}
	}

	void StepCuts(HWND dlg, int dir)
	{
		char buf[32];
		GetDlgItemTextA(dlg, ID_CUTS, buf, sizeof(buf));
		int v = std::max(MinCuts(), std::min(MAX_CUTS, atoi(buf) + dir));
		snprintf(buf, sizeof(buf), "%d", v);
		SetDlgItemTextA(dlg, ID_CUTS, buf);
	}

	void Build(HWND dlg)
	{
		ReadFields(dlg);
		Compute();
		std::vector<Brush*> made;
		std::vector<std::pair<int, Brush*>> segs;
		for (size_t j = 0; j + 1 < Bridge::rings.size(); j++)
			if (Brush *b = MakeSegment(Bridge::rings[j], Bridge::rings[j + 1]))
			{
				made.push_back(b);
				segs.push_back({ (int)j, b });
			}
		if (flowTex && !straight)
			FlowTextures(segs);
		int fillMade = 0;
		for (size_t j = 0; j < Bridge::fill.size(); j++)
		{	// the prism's two loops: front and back of the arch
			const auto &pr = Bridge::fill[j];
			const size_t m = pr.size() / 2;
			if (Brush *b = MakeSegment(std::vector<vec3>(pr.begin(), pr.begin() + m), std::vector<vec3>(pr.begin() + m, pr.end()), false))
			{
				made.push_back(b);
				fillMade++;
			}
		}
		if (made.empty())
		{
			MessageBeep(MB_ICONEXCLAMATION);
			Log::Warning(_S("%s: the faces gave no valid brushes.") << Name());
			return;
		}
		const int segMade = (int)made.size() - fillMade;
		if (segMade < (int)Bridge::rings.size() - 1)
			Log::Warning(_S("%s: %i of %i segments were flat and skipped.") << Name() << (int)(Bridge::rings.size() - 1 - segMade) << (int)(Bridge::rings.size() - 1));

		const bool group = SendDlgItemMessage(dlg, ID_GROUP, BM_GETCHECK, 0, 0) == BST_CHECKED;
		Selection::DeselectAll();	// the picked faces
		g_cmdQueue.Complete(new CmdBridge(made));	// the new brushes end up selected
		if (group)
			Groups::GroupSelected(false);
		Bridge::Close();
	}

	INT_PTR CALLBACK BridgeProc(HWND dlg, UINT msg, WPARAM wParam, LPARAM lParam)
	{
		const int pad = 16, rowH = 28, rowGap = 8, labelW = 70, fieldW = 90, btnW = 88, btnH = 28, btnGap = 8, footerH = btnH + 24, clientW = 256;

		switch (msg)
		{
		case WM_INITDIALOG:
		{
			ready = false;
			SetWindowTextA(dlg, Name());
			const int rows = straight ? 3 : 5, warnH = 30;
			int clientH = pad + rows * (rowH + rowGap) + warnH + footerH;	// the message row ends exactly where the footer begins
			RECT wr = { 0, 0, clientW, clientH };
			AdjustWindowRectEx(&wr, GetWindowLong(dlg, GWL_STYLE), FALSE, GetWindowLong(dlg, GWL_EXSTYLE));
			int w = wr.right - wr.left, h = wr.bottom - wr.top;
			RECT around;
			GetWindowRect(g_hwndMain, &around);
			SetWindowPos(dlg, HWND_TOP, (around.left + around.right - w) / 2, (around.top + around.bottom - h) / 2, w, h, SWP_NOACTIVATE);

			HINSTANCE inst = GetModuleHandle(NULL);
			char val[32];
			snprintf(val, sizeof(val), "%d", cuts);
			HWND l = CreateWindowExA(0, "STATIC", "Cuts", WS_CHILD | WS_VISIBLE | SS_CENTERIMAGE, pad, pad, labelW, rowH, dlg, (HMENU)(INT_PTR)-1, inst, NULL);
			HWND f = CreateWindowExA(0, "EDIT", val, WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL | WS_BORDER,
				pad + labelW, pad, fieldW, rowH, dlg, (HMENU)(INT_PTR)ID_CUTS, inst, NULL);
			SendMessage(f, EM_SETLIMITTEXT, 3, 0);
			HWND sp = CreateWindowExA(0, UPDOWN_CLASSA, "", WS_CHILD | WS_VISIBLE | UDS_ARROWKEYS | UDS_NOTHOUSANDS,
				pad + labelW + fieldW + 2, pad, 20, rowH, dlg, (HMENU)(INT_PTR)ID_SPIN, inst, NULL);
			SendMessage(sp, UDM_SETBUDDY, (WPARAM)f, 0);
			SendMessage(sp, UDM_SETRANGE32, -1000000, 1000000);
			int y = pad + (rowH + rowGap);
			HWND g = CreateWindowExA(0, "BUTTON", "Group the result", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
				pad, y, clientW - 2 * pad, rowH, dlg, (HMENU)(INT_PTR)ID_GROUP, inst, NULL);

			HWND sk = CreateWindowExA(0, "BUTTON", "Skip inside faces", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
				pad, y + rowH + rowGap, clientW - 2 * pad, rowH, dlg, (HMENU)(INT_PTR)ID_SKIP, inst, NULL);
			SendMessage(sk, BM_SETCHECK, skipInside ? BST_CHECKED : BST_UNCHECKED, 0);

			HWND fl = straight ? NULL : CreateWindowExA(0, "BUTTON", "Flow textures along the arch", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
				pad, y + 2 * (rowH + rowGap), clientW - 2 * pad, rowH, dlg, (HMENU)(INT_PTR)ID_FLOW, inst, NULL);
			SendMessage(fl, BM_SETCHECK, flowTex ? BST_CHECKED : BST_UNCHECKED, 0);

			HWND fi = straight ? NULL : CreateWindowExA(0, "BUTTON", "Fill to a rectangle", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
				pad, y + 3 * (rowH + rowGap), clientW - 2 * pad, rowH, dlg, (HMENU)(INT_PTR)ID_FILL, inst, NULL);

			HWND wn = CreateWindowExA(0, "STATIC", "", WS_CHILD | WS_VISIBLE,
				pad, y + (rows - 1) * (rowH + rowGap), clientW - 2 * pad, warnH - 4, dlg, (HMENU)(INT_PTR)ID_WARN, inst, NULL);

			int bx = clientW - pad - 2 * btnW - btnGap, by = clientH - footerH + (footerH - btnH) / 2;
			HWND ok = CreateWindowExA(0, "BUTTON", "Build", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
				bx, by, btnW, btnH, dlg, (HMENU)(INT_PTR)IDOK, inst, NULL);
			HWND cancel = CreateWindowExA(0, "BUTTON", "Cancel", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
				bx + btnW + btnGap, by, btnW, btnH, dlg, (HMENU)(INT_PTR)IDCANCEL, inst, NULL);
			for (HWND c : { l, f, g, sk, fl, fi, wn, ok, cancel })
				SendMessage(c, WM_SETFONT, (WPARAM)Theme::UIFont(), FALSE);
			Theme::DarkDialog(dlg);
			Window::DarkTitleBar(dlg);
			// set last, in case the theme pass touched the buttons
			SendDlgItemMessage(dlg, ID_SKIP, BM_SETCHECK, skipInside ? BST_CHECKED : BST_UNCHECKED, 0);
			SendDlgItemMessage(dlg, ID_FLOW, BM_SETCHECK, flowTex ? BST_CHECKED : BST_UNCHECKED, 0);
			SendDlgItemMessage(dlg, ID_FILL, BM_SETCHECK, fillOn ? BST_CHECKED : BST_UNCHECKED, 0);
			EnableWindow(GetDlgItem(dlg, ID_FILL), canFill);
			SendDlgItemMessage(dlg, ID_GROUP, BM_SETCHECK, BST_UNCHECKED, 0);
			ready = true;
			UpdateWarn(dlg);
			return TRUE;
		}
		case WM_PAINT:
		{
			PAINTSTRUCT ps;
			HDC dc = BeginPaint(dlg, &ps);
			RECT r, footer;
			GetClientRect(dlg, &r);
			footer = r;
			footer.top = r.bottom - footerH;
			Theme::Fill(dc, footer, Theme::Panel);	// no darker band under the buttons: like the ImGui panels
			EndPaint(dlg, &ps);
			return TRUE;
		}
		case WM_COMMAND:
			if (HIWORD(wParam) == EN_CHANGE)
			{	// the ghosts follow the number as it is typed
				ReadFields(dlg);
				Compute();
				WndMain_UpdateWindows(W_SCENE);
				return TRUE;
			}
			if (HIWORD(wParam) != BN_CLICKED)
				break;
			if (LOWORD(wParam) == IDOK)
			{
				Build(dlg);
				return TRUE;
			}
			if (LOWORD(wParam) == IDCANCEL)
			{
				Bridge::Close();
				return TRUE;
			}
			if (LOWORD(wParam) == ID_FILL)
			{	// the ghost shows the fill at once
				ReadFields(dlg);
				Compute();
				WndMain_UpdateWindows(W_SCENE);
			}
			return TRUE;
		case WM_MOUSEWHEEL:
			StepCuts(dlg, (short)HIWORD(wParam) > 0 ? 1 : -1);
			return TRUE;
		case WM_NOTIFY:
		{
			NMHDR *nm = (NMHDR*)lParam;
			if (nm->code == UDN_DELTAPOS && nm->idFrom == ID_SPIN)
			{	// iDelta > 0 is the up arrow (the range here runs low to high)
				StepCuts(dlg, ((NMUPDOWN*)lParam)->iDelta > 0 ? 1 : -1);
				SetWindowLongPtr(dlg, DWLP_MSGRESULT, TRUE);
				return TRUE;
			}
			break;
		}
		case WM_CLOSE:
			Bridge::Close();
			return TRUE;
		}
		INT_PTR result = 0;
		if (Theme::DialogMessage(dlg, msg, wParam, lParam, result))
		{
			if (msg == WM_CTLCOLORSTATIC && (HWND)lParam == GetDlgItem(dlg, ID_WARN))
				SetTextColor((HDC)wParam, refused ? RGB(255, 120, 110) : RGB(255, 178, 90));
			return result;
		}
		return FALSE;
	}

	bool PickedFaces(Face *&a, Face *&b)
	{
		if (Selection::g_selMode != sel_face || Selection::faces.size() != 2)
			return false;
		a = Selection::faces[0];
		b = Selection::faces[1];
		return a && b && a != b && a->HasWinding() && b->HasWinding()
			&& a->GetWinding().Count() == b->GetWinding().Count() && a->GetWinding().Count() >= 3;
	}
}

bool Bridge::CanOpen()
{
	Face *a, *b;
	return PickedFaces(a, b);
}

void Bridge::Open(bool plain)
{
	if (g_dlg)
	{
		SetForegroundWindow(g_dlg);
		return;
	}
	Face *a, *b;
	if (!PickedFaces(a, b))
	{
		Log::Warning("Bridge: select two faces with the same number of corners (face mode, Ctrl+click for the second).");
		return;
	}

	fa.clear();
	fb.clear();
	for (int i = 0; i < a->GetWinding().Count(); i++)
		fa.push_back(a->GetWinding().Vertex(i)->point);
	for (int i = 0; i < b->GetWinding().Count(); i++)
		fb.push_back(b->GetWinding().Vertex(i)->point);
	na = vec3((float)a->plane.normal[0], (float)a->plane.normal[1], (float)a->plane.normal[2]);
	nb = vec3((float)b->plane.normal[0], (float)b->plane.normal[1], (float)b->plane.normal[2]);
	delete texSrc;
	texSrc = a->Clone();
	straight = plain;
	cuts = straight ? 0 : 6;
	skipInside = true;		// every panel opens with these
	flowTex = true;
	fillOn = false;
	Compute();

	struct alignas(4) { DLGTEMPLATE t; WORD menu, cls, title, pad; } tpl = {};
	tpl.t.style = WS_POPUP | WS_CAPTION | WS_CLIPCHILDREN | WS_SYSMENU | WS_VISIBLE | DS_SETFOREGROUND;
	g_dlg = CreateDialogIndirectParamA(GetModuleHandle(NULL), &tpl.t, g_hwndMain, BridgeProc, 0);
	active = g_dlg != NULL;
	if (g_dlg)
	{
		SetFocus(GetDlgItem(g_dlg, ID_CUTS));
		WndMain_UpdateWindows(W_SCENE);
	}
}

bool Bridge::Message(MSG *msg)
{
	return g_dlg && IsDialogMessage(g_dlg, msg);
}

void Bridge::Close()
{
	active = false;
	rings.clear();
	fill.clear();
	delete texSrc;
	texSrc = nullptr;
	if (g_dlg)
	{
		HWND d = g_dlg;
		g_dlg = NULL;
		DestroyWindow(d);
	}
	WndMain_UpdateWindows(W_SCENE);
}
