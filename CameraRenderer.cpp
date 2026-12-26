//==============================
//	CameraRenderer.cpp
//==============================

#include <functional>
#include "pre.h"
#include "Scatter.h"
#include "BspView.h"
#include "PortalView.h"
#include "qe3.h"
#include "CameraRenderer.h"
#include "CameraView.h"
#include "map.h"
#include "points.h"
#include "select.h"
#include "Tool.h"
#include "SelectTool.h"
#include "ManipTool.h"
#include "Pivot.h"
#include "winding.h"
#include "Texture.h"
#include "Layers.h"
#include "Groups.h"
#include "WndEntity.h"
#include "WndMain.h"
#include "QuickLight.h"
#include "Sky.h"
#include "TexImages.h"
#include "LightStyle.h"
#include "SunLight.h"
#include "Terrain.h"
#include "Notes.h"
#include "Curves.h"
#include "Models.h"
#include "GhostFx.h"

#include <glm/gtc/matrix_transform.hpp>
#include <unordered_map>


// a renderer is bound to one view for its entire lifetime
CameraRenderer::CameraRenderer(CameraView &view) : cv(view) {}
CameraRenderer::~CameraRenderer() {}



/*
==============
CameraRenderer::DrawAxis

small Blender-style axis gizmo in the lower left corner, turning with the camera:
a coloured ball with its letter on each positive end, a plain dimmer ball on each
negative end, nearest drawn last
==============
*/
static void Axis_Disc(float cx, float cy, float r, const float fill[3], const float ring[3])
{
	const int n = 20;
	glColor3fv(fill);
	glBegin(GL_TRIANGLE_FAN);
	glVertex2f(cx, cy);
	for (int i = 0; i <= n; i++)
		glVertex2f(cx + r * cosf(i * 6.2831853f / n), cy + r * sinf(i * 6.2831853f / n));
	glEnd();
	glColor3fv(ring);	// a smoothed rim hides the jagged polygon edge
	glBegin(GL_LINE_LOOP);
	for (int i = 0; i < n; i++)
		glVertex2f(cx + r * cosf(i * 6.2831853f / n), cy + r * sinf(i * 6.2831853f / n));
	glEnd();
}

static void Axis_Letter(int axis, float cx, float cy)
{	// X, Y, Z as line glyphs, 5 px tall, so they sit centred in the small balls
	const float h = 2.5f, w = 2.2f;
	glBegin(GL_LINES);
	if (axis == 0)
	{
		glVertex2f(cx - w, cy - h); glVertex2f(cx + w, cy + h);
		glVertex2f(cx - w, cy + h); glVertex2f(cx + w, cy - h);
	}
	else if (axis == 1)
	{
		glVertex2f(cx - w, cy + h); glVertex2f(cx, cy);
		glVertex2f(cx + w, cy + h); glVertex2f(cx, cy);
		glVertex2f(cx, cy); glVertex2f(cx, cy - h);
	}
	else
	{
		glVertex2f(cx - w, cy + h); glVertex2f(cx + w, cy + h);
		glVertex2f(cx + w, cy + h); glVertex2f(cx - w, cy - h);
		glVertex2f(cx - w, cy - h); glVertex2f(cx + w, cy - h);
	}
	glEnd();
}

// rot takes world axes into screen space: x right, y up, z towards the viewer.
// the 2D views pass flat ones: an axis pointing at the viewer is left out there
void AxisGizmo_Draw(const glm::mat4 &rot)
{
	const float size = 64, c = size * 0.5f, arm = 21, rPos = 6.5f, rNeg = 5.0f;
	static const float col[3][3] = { { 0.93f, 0.30f, 0.38f }, { 0.55f, 0.80f, 0.22f }, { 0.25f, 0.56f, 0.96f } };

	struct End { float x, y, z; int axis; bool pos; } ends[6];
	int n = 0;
	for (int i = 0; i < 6; i++)
	{
		glm::vec4 a(0, 0, 0, 0);
		a[i % 3] = i < 3 ? 1.0f : -1.0f;
		const glm::vec4 e = rot * a;
		if (fabs(e.x) + fabs(e.y) < 0.001f)
			continue;	// end-on in a 2D view
		ends[n++] = { c + e.x * arm, c + e.y * arm, e.z, i % 3, i < 3 };
	}
	std::sort(ends, ends + n, [](const End &a, const End &b) { return a.z < b.z; });	// far first

	glPushAttrib(GL_ENABLE_BIT | GL_CURRENT_BIT | GL_LINE_BIT | GL_COLOR_BUFFER_BIT | GL_VIEWPORT_BIT | GL_TRANSFORM_BIT | GL_POLYGON_BIT);
	glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
	glDisable(GL_POLYGON_SMOOTH);
	glDisable(GL_TEXTURE_1D);
	glDisable(GL_TEXTURE_2D);
	glDisable(GL_DEPTH_TEST);
	glDisable(GL_LIGHTING);
	glDisable(GL_FOG);
	glDisable(GL_CULL_FACE);
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	glEnable(GL_LINE_SMOOTH);
	glHint(GL_LINE_SMOOTH_HINT, GL_NICEST);
	glViewport(4, 4, (GLsizei)size, (GLsizei)size);
	glMatrixMode(GL_PROJECTION);
	glPushMatrix();
	glLoadIdentity();
	glOrtho(0, size, 0, size, -1, 1);
	glMatrixMode(GL_MODELVIEW);
	glPushMatrix();
	glLoadIdentity();

	for (int i = 0; i < n; i++)
	{
		const End &e = ends[i];
		const float *k = col[e.axis];
		if (e.pos)
		{	// stem from the centre, then the ball with its letter
			glLineWidth(2.0f);
			glColor3fv(k);
			glBegin(GL_LINES);
			glVertex2f(c, c);
			glVertex2f(e.x, e.y);
			glEnd();
			glLineWidth(1.0f);
			Axis_Disc(e.x, e.y, rPos, k, k);
			glLineWidth(1.4f);
			glColor3f(0.08f, 0.08f, 0.09f);
			Axis_Letter(e.axis, e.x, e.y);
		}
		else
		{	// negative end: a dim ball with a brighter rim, no stem or letter
			const float fill[3] = { k[0] * 0.38f + 0.06f, k[1] * 0.38f + 0.06f, k[2] * 0.38f + 0.06f };
			const float ring[3] = { k[0] * 0.8f, k[1] * 0.8f, k[2] * 0.8f };
			glLineWidth(1.2f);
			Axis_Disc(e.x, e.y, rNeg, fill, ring);
		}
	}

	glPopMatrix();
	glMatrixMode(GL_PROJECTION);
	glPopMatrix();
	glPopAttrib();
}

void CameraRenderer::DrawAxis()
{
	if (g_cfgUI.ShowAxis)
		AxisGizmo_Draw(RotateMatrix(glm::mat4(1.0f), cv.GetAngles()[0], cv.GetAngles()[1]));
}

/*
==============
CameraRenderer::DrawGrid
==============
*/
void CameraRenderer::DrawGrid()
{
	if (!g_cfgUI.ShowCameraGrid)
		return;

	int x, y, i;

	i = g_cfgEditor.MapSize / 2;

	glColor3fv(&g_colors.camGrid.r);
	//	glLineWidth(1);
	glBegin(GL_LINES);
	for (x = -i; x <= i; x += 256)
	{
		glVertex2i(x, -i);
		glVertex2i(x, i);
	}
	for (y = -i; y <= i; y += 256)
	{
		glVertex2i(-i, y);
		glVertex2i(i, y);
	}
	glEnd();
}

/*
==============
CameraRenderer::DrawBoundary
==============
*/
void CameraRenderer::DrawBoundary()
{
	if (!g_cfgUI.ShowMapBoundary) return;

	int bound = g_cfgEditor.MapSize / 2;
	glColor3fv(&g_colors.camGrid.r);
	glBegin(GL_LINE_LOOP);
	glVertex3f(-bound, -bound, -bound);
	glVertex3f(bound, -bound, -bound);
	glVertex3f(bound, bound, -bound);
	glVertex3f(-bound, bound, -bound);
	glEnd();

	glBegin(GL_LINE_LOOP);
	glVertex3f(-bound, -bound, bound);
	glVertex3f(bound, -bound, bound);
	glVertex3f(bound, bound, bound);
	glVertex3f(-bound, bound, bound);
	glEnd();

	glBegin(GL_LINES);
	glVertex3f(-bound, -bound, -bound);
	glVertex3f(-bound, -bound, bound);
	glVertex3f(bound, -bound, -bound);
	glVertex3f(bound, -bound, bound);
	glVertex3f(-bound, bound, -bound);
	glVertex3f(-bound, bound, bound);
	glVertex3f(bound, bound, -bound);
	glVertex3f(bound, bound, bound);
	glEnd();
}

/*
==============
CameraRenderer::DrawActive

draw active (unselected) brushes, sorting out the transparent ones for a separate draw
==============
*/
// frozen layers: a dark film laid over their faces, at the same depth
bool Brush_GrayTool(Brush *b);	// brush.cpp

static void DrawFrozenShade(const std::vector<Brush*> &frozen)
{
	if (frozen.empty() || g_cfgUI.DrawMode == CD_WIRE)
		return;
	glPushAttrib(GL_ENABLE_BIT | GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_CURRENT_BIT);
	glDisable(GL_TEXTURE_2D);
	glDisable(GL_CULL_FACE);
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	glEnable(GL_DEPTH_TEST);
	glDepthFunc(GL_LEQUAL);
	glDepthMask(GL_FALSE);
	glColor4f(0.05f, 0.05f, 0.06f, 0.6f);
	for (Brush *b : frozen)
	{
		for (Face *f = b->faces; f; f = f->fnext)
		{
			Winding &w = f->GetWinding();
			if (w.Count() < 3 || FACE_FILTERED(f->texdef.Tex()))
				continue;
			glBegin(GL_POLYGON);
			for (int i = 0; i < w.Count(); i++)
				glVertex3f(w[i]->point[0], w[i]->point[1], w[i]->point[2]);
			glEnd();
		}
	}
	glPopAttrib();
}

void CameraRenderer::DrawActive()
{
	transBrushes.clear();
	std::vector<Brush*> frozen;
	bool anyFrozen = Layers::AnyFrozen();

	for (Brush *brush = g_map.brActive.Next(); brush != &g_map.brActive; brush = brush->Next())
	{
		if (brush->IsFiltered())
			continue;
		if (cv.CullBrush(brush))
			continue;
		if (anyFrozen && !brush->owner->IsPoint() && Layers::IsFrozen(brush->layer))
			frozen.push_back(brush);
		//assert(brush->faces->texdef.tex);
		// TODO: Make toggle via Preferences Option. 
		if ((brush->showFlags & BFL_TRANS) || Brush_GrayTool(brush))	// graybox: tool brushes are see-through too
			transBrushes.push_back(brush);
		else
		{
			brush->Draw();
		}
	}

	// draw the transparent brushes
	//glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
	glEnable(GL_BLEND);
	//glEnable(GL_TEXTURE_2D);
	//glDepthFunc(GL_LESS);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	//glDepthMask(GL_FALSE);
	for (auto tbIt = transBrushes.begin(); tbIt != transBrushes.end(); ++tbIt)
		(*tbIt)->Draw();
	//glDepthMask(GL_TRUE);
	glDisable(GL_BLEND);

	DrawFrozenShade(frozen);
}

/*
==============
CameraRenderer::DrawLightPass

the light preview: every light entity adds its _color to nearby faces, drawn on top
of the normal shading with additive blending. the same falloff the compiler uses
(light - distance * wait), scaled by the angle to the face. no shadows. the light
at each face corner is kept on the face until the lights or the face change
==============
*/
static int s_lightPassLights = 0;	// lights (and suns, sky) the light pass found this frame: the slow-GPU check only counts lit frames

void CameraRenderer::DrawLightPass(Brush *pList)
{
	struct light_t { vec3 org, color; float light, wait; vec3 dir; bool oneSided; float off; bool spot = false; vec3 spotDir = vec3(0, 0, -1); float cosOut = -1, cosIn = -1; int style = 0; };
	static std::vector<light_t> lights;
	static std::vector<Brush *> occluders;	// solid world brushes that block light
	static std::vector<std::pair<std::string, light_t>> surfaceLights;	// lights with a _surface key: texture name, the light
	static SunLight::Tracer sunTracer;	// worldspawn sunlight keys, with shadows (needs the shadows on)
	static unsigned sunSig = 0;
	static float minlight = 0;
	static vec3 skyAmbient(0);
	static int budget = 0;
	static double frameStart = 0;	// time spent working out light this frame is capped, so a big map stays responsive
	static int facesThisFrame = 0;	// a few faces are always worked out, so it never stalls
	const int shadowMode = g_cfgUI.LightShadows;
	static unsigned stamp = 1, lastSig = 0;
	static bool first = true;

	// gather the lights from both lists once per frame (the selected one's pass reuses them)
	if (pList == &g_map.brActive)
	{
		lights.clear();
		surfaceLights.clear();
		occluders.clear();
		std::vector<SunLight::Sun> suns;
		minlight = 0;
		skyAmbient = vec3(0);
		budget = 4000;	// light points that may be worked out this frame
		frameStart = Sys_DoubleTime();
		unsigned sig = 2166136261u;
		auto mix = [&](float f) { unsigned u; memcpy(&u, &f, 4); sig = (sig ^ u) * 16777619u; };
		Brush *lists[2] = { &g_map.brActive, &g_brSelectedBrushes };
		std::unordered_map<std::string, vec3> named;	// targetname -> origin, for spotlights aimed with "target" (filled on first use)
		bool namedFilled = false;
		for (Brush *l : lists)
			for (Brush *br = l->Next(); br != l; br = br->Next())
			{
				Entity *e = br->owner;
				if (!e || !e->IsPoint() || !(e->eclass->showFlags & EFL_LIGHT))
					continue;
				light_t lt;
				lt.light = e->GetKeyValueFloat("light");
				if (lt.light == 0)
					lt.light = 300;
				if (lt.light < 0)
					continue;
				lt.style = e->GetKeyValueInt("style");
				if (lt.style < 1 || lt.style > 11)
					lt.style = 0;
				lt.wait = e->GetKeyValueFloat("wait");
				if (lt.wait <= 0)
					lt.wait = 1;
				lt.org = (br->mins + br->maxs) * 0.5f;
				lt.color = vec3(1);
				bool hasColor = false;
				if (e->GetKeyValueVector("_color", lt.color))
				{
					float mag = max(lt.color.x, max(lt.color.y, lt.color.z));
					lt.color = mag > 0 ? lt.color / mag : vec3(1);
					hasColor = mag > 0;
				}
				lt.dir = vec3(0, 0, 1);
				lt.oneSided = false;
				lt.off = hasColor ? 0 : -1;	// surface lights: -1 = no _color, take the texture's own colour
				{	// spotlight (ericw-tools): "target" (aims at that entity) or "mangle" (yaw pitch roll) gives the direction,
					// "angle" the cone (default 40), "_softangle" the inner cone at full strength (0 = hard edge)
					std::string tgt = e->GetKeyValue("target");
					vec3 m;
					if (!tgt.empty())
					{
						if (!namedFilled)
						{
							namedFilled = true;
							for (Entity *te = g_map.entities.Next(); te != &g_map.entities; te = te->Next())
							{
								std::string tn = te->GetKeyValue("targetname");
								if (!tn.empty())
									named[tn] = te->GetOrigin();
							}
						}
						auto it = named.find(tgt);
						if (it != named.end() && glm::length(it->second - lt.org) > 0.01f)
						{
							lt.spot = true;
							lt.spotDir = glm::normalize(it->second - lt.org);
						}
					}
					if (!lt.spot && e->GetKeyValueVector("mangle", m))
					{
						const float yaw = glm::radians(m.x), pit = glm::radians(m.y);
						lt.spot = true;
						lt.spotDir = vec3(cosf(yaw) * cosf(pit), sinf(yaw) * cosf(pit), sinf(pit));
					}
					if (lt.spot)
					{
						float ang = e->GetKeyValueFloat("angle");
						if (ang <= 0)
							ang = 40;
						float soft = e->GetKeyValueFloat("_softangle");
						if (soft <= 0 || soft > ang)
							soft = max(1.0f, ang - 3.0f);	// hard edge: a 1.5 degree feather, like the lightmap's own blur
						lt.cosOut = cosf(glm::radians(ang * 0.5f));
						lt.cosIn = cosf(glm::radians(soft * 0.5f));
					}
				}
				std::string surf = e->GetKeyValue("_surface");
				if (!surf.empty())
				{	// a surface light: not a point itself, every face with that texture emits it instead
					surfaceLights.push_back({ surf, lt });
					continue;
				}
				if (e->GetKeyValueInt("spawnflags") & 1)
					lt.color *= 0.25f;	// Start Off: shown dim
				lights.push_back(lt);
				mix(lt.org.x); mix(lt.org.y); mix(lt.org.z);
				mix(lt.light); mix(lt.wait); mix(lt.color.x); mix(lt.color.y); mix(lt.color.z); mix((float)lt.style);
				if (lt.spot)
				{
					mix(lt.spotDir.x); mix(lt.spotDir.y); mix(lt.spotDir.z); mix(lt.cosOut); mix(lt.cosIn);
				}
			}
		if (!surfaceLights.empty())
		{	// sample points on the faces that carry the texture, each one a light pushing out of the face
			size_t emitters = 0;
			for (Brush *l : lists)
				for (Brush *br = l->Next(); br != l && emitters < 400; br = br->Next())
				{
					if (!br->owner || br->owner->IsPoint() || (br->showFlags & BFL_HIDDEN))
						continue;
					for (Face *f = br->faces; f; f = f->fnext)
					{
						Texture *ft = f->texdef.Tex();
						if (!ft || !f->HasWinding())
							continue;
						for (auto &sl : surfaceLights)
						{
							if (_stricmp(ft->name.c_str(), sl.first.c_str()))
								continue;
							Winding &w = f->GetWinding();
							const int cnt = w.Count();
							if (cnt < 3)
								continue;
							const vec3 n = f->plane.normal;
							vec3 ua = glm::cross(n, fabsf(n.z) < 0.9f ? vec3(0, 0, 1) : vec3(1, 0, 0));
							ua = glm::normalize(ua);
							const vec3 va = glm::cross(n, ua);
							float u0 = 1e9f, u1 = -1e9f, v0 = 1e9f, v1 = -1e9f;
							vec3 centre(0);
							for (int i = 0; i < cnt; i++)
							{
								const vec3 p = w[i]->point;
								const float u = glm::dot(p, ua), v = glm::dot(p, va);
								u0 = min(u0, u); u1 = max(u1, u); v0 = min(v0, v); v1 = max(v1, v);
								centre += p;
							}
							centre /= (float)cnt;
							const int nu = min(max(1, (int)ceilf((u1 - u0) / 64.0f)), 3), nv = min(max(1, (int)ceilf((v1 - v0) / 64.0f)), 3);
							std::vector<vec3> pts;
							for (int a = 0; a < nu; a++)
								for (int b = 0; b < nv; b++)
								{
									const float u = u0 + (u1 - u0) * (a + 0.5f) / nu, v = v0 + (v1 - v0) * (b + 0.5f) / nv;
									const vec3 p = centre + ua * (u - glm::dot(centre, ua)) + va * (v - glm::dot(centre, va));
									bool inside = true;	// the face is convex: inside when on the inner side of every edge
									for (int i = 0; i < cnt && inside; i++)
									{
										const vec3 e0 = w[i]->point, e1 = w[(i + 1) % cnt]->point;
										if (glm::dot(glm::cross(e1 - e0, p - e0), n) < -0.01f)
											inside = false;
									}
									if (inside)
										pts.push_back(p);
								}
							if (pts.empty())
								pts.push_back(centre);
							const float share = 1.0f / powf((float)pts.size(), 0.3f);	// a big face isn't a hundred bulbs
							for (const vec3 &p : pts)
							{
								light_t lt = sl.second;
								if (lt.off < 0)
								{	// no _color: emit the texture's average colour, pushed to full strength
									lt.color = ft->color;
									const float mag = max(lt.color.x, max(lt.color.y, lt.color.z));
									lt.color = mag > 0.01f ? lt.color / mag : vec3(1);
								}
								lt.org = p + n * 20.0f;	// sits a little off the face like a real light would: the floor, ceiling and side walls get a broad pool instead of a grazing sliver
								lt.dir = n;
								lt.oneSided = true;
								lt.off = 20.0f;
								lt.light *= share;
								lights.push_back(lt);
								emitters++;
								mix(lt.org.x); mix(lt.org.y); mix(lt.org.z);
								mix(lt.light); mix(lt.wait); mix(lt.color.x); mix(lt.color.y); mix(lt.color.z);
							}
						}
					}
				}
		}
		if (g_map.world)
		{	// the map's own skylight keys (as the ericw-style compilers read them)
			Entity *wd = g_map.world;
			minlight = max(0.0f, wd->GetKeyValueFloat("_minlight"));
			struct dome_t { vec3 color; float light; bool below; };
			std::vector<dome_t> domes;
			auto addSun = [&](const char *key, const char *colKey, int dome)	// 0 the sun, 1 the sky's dome, -1 the one below
			{
				const float lv = wd->GetKeyValueFloat(key);
				if (lv <= 0)
					return;
				SunLight::Sun sn;
				sn.light = lv;
				sn.color = vec3(1);
				if (wd->GetKeyValueVector(colKey, sn.color))
				{
					const float mag = max(sn.color.x, max(sn.color.y, sn.color.z));
					sn.color = mag > 0 ? sn.color / mag : vec3(1);
				}
				sn.toSun = vec3(0, 0, 1);
				if (!dome)
				{	// mangle = yaw pitch roll of the direction the light travels; default straight down
					vec3 m(0, -90, 0);
					if (!wd->GetKeyValueVector("_sunlight_mangle", m))
						if (!wd->GetKeyValueVector("_sun_mangle", m))
							m = vec3(0, -90, 0);
					const float yaw = glm::radians(m.x), pit = glm::radians(m.y);
					sn.toSun = -vec3(cosf(yaw) * cosf(pit), sinf(yaw) * cosf(pit), sinf(pit));
				}
				if (dome)
					domes.push_back({ sn.color, sn.light, dome < 0 });
				else
					suns.push_back(sn);
				if (shadowMode == 0)	// no rays without the shadows: a flat stand-in
					skyAmbient += sn.color * (sn.light / 255.0f * 0.08f);
				mix(sn.toSun.x); mix(sn.toSun.y); mix(sn.toSun.z); mix(sn.light);
				mix(sn.color.x); mix(sn.color.y); mix(sn.color.z);
			};
			addSun("_sunlight", "_sunlight_color", 0);
			addSun("_sunlight2", "_sunlight2_color", 1);
			addSun("_sunlight3", "_sunlight3_color", -1);
			mix(minlight);
			// capped, then scaled by the Sky Ambient pref (30% = as computed)
			skyAmbient = glm::min(skyAmbient, vec3(0.15f));
			SunLight::Tracer next;
			if (shadowMode > 0)
			{
				next.suns = suns;
				for (const dome_t &d : domes)
					next.AddDome(d.color, d.light, d.below, shadowMode > 1 ? 3 : 2);
			}
			suns = next.suns;
		}
		if (shadowMode > 0 && (!lights.empty() || !suns.empty()))
		{
			// the selected brushes cast no shadow: while one is moved the shadows are baked in batches,
			// and a stale one was left behind as a dark ghost. It casts its shadow again once deselected
			for (Brush *l : { &g_map.brActive })
				for (Brush *br = l->Next(); br != l; br = br->Next())
				{
					if (!br->owner || br->owner->IsPoint() || (br->showFlags & (BFL_TRANS | BFL_HIDDEN)))
						continue;
					const std::string &cn = br->owner->eclass->name;
					if (!_strnicmp(cn.c_str(), "trigger", 7) || !_strnicmp(cn.c_str(), "func_illusionary", 16) || !_stricmp(cn.c_str(), "func_detail_illusionary"))
						continue;
					occluders.push_back(br);
					mix(br->mins.x); mix(br->mins.y); mix(br->mins.z);
					mix(br->maxs.x); mix(br->maxs.y); mix(br->maxs.z);
				}
		}
		{	// the sunlight is kept as long as the suns and the brushes stay the same, whatever the other lights do
			unsigned was = sig;
			sig = 2166136261u;
			for (const SunLight::Sun &sn : suns)
			{
				mix(sn.toSun.x); mix(sn.toSun.y); mix(sn.toSun.z); mix(sn.light); mix(sn.color.x); mix(sn.color.y); mix(sn.color.z);
			}
			if (!suns.empty())
				for (Brush *br : occluders)
				{
					mix(br->mins.x); mix(br->mins.y); mix(br->mins.z); mix(br->maxs.x); mix(br->maxs.y); mix(br->maxs.z);
					for (Face *f = br->faces; f; f = f->fnext)
					{
						mix((float)f->plane.normal.x + (float)f->plane.normal.y * 3 + (float)f->plane.normal.z * 7); mix((float)f->plane.dist);
						mix((br->showFlags & BFL_SKY) && f->texdef.Tex() && (f->texdef.Tex()->showflags & BFL_SKY) ? 1.0f : 0.0f);
					}
				}
			std::swap(sig, was);
			if (was != sunSig)
			{
				sunSig = was;
				sunTracer.Clear();
				sunTracer.suns = suns;
				std::vector<SunLight::Solid> solids;
				if (!suns.empty())
					for (Brush *br : occluders)
					{
						SunLight::Solid so;
						so.mins = br->mins;
						so.maxs = br->maxs;
						for (Face *f = br->faces; f; f = f->fnext)
							so.planes.push_back({ vec3(f->plane.normal), (float)f->plane.dist, f->texdef.Tex() && (f->texdef.Tex()->showflags & BFL_SKY) });
						solids.push_back(std::move(so));
					}
				sunTracer.Build(std::move(solids));
			}
			sig = (sig ^ sunSig) * 16777619u;
		}
		mix((float)shadowMode);
		if (first || sig != lastSig)
			stamp++;
		first = false;
		lastSig = sig;
		s_lightPassLights = (int)(lights.size() + suns.size()) + (skyAmbient.x + skyAmbient.y + skyAmbient.z + minlight > 0 ? 1 : 0);
	}
	const bool sunny = !sunTracer.suns.empty();
	if (lights.empty() && !sunny && skyAmbient.x + skyAmbient.y + skyAmbient.z + minlight <= 0)
		return;
	if (pList == &g_map.brActive)
	{	// the ~12 ms cap counts the face work only: gathering the lights (surface lights, shadow casters) can take
		// most of it on its own, and then no face was ever worked out until the camera moved
		frameStart = Sys_DoubleTime();
		facesThisFrame = 0;
	}

	// is the straight line a -> b blocked by any solid brush?
	auto blocked = [&](const light_t &lt, const vec3 &a)
	{
		const vec3 b = lt.org;
		const vec3 lo = glm::min(a, b), hi = glm::max(a, b);
		for (Brush *br : occluders)
		{
			if (br->mins.x > hi.x || br->maxs.x < lo.x || br->mins.y > hi.y || br->maxs.y < lo.y || br->mins.z > hi.z || br->maxs.z < lo.z)
				continue;
			float t0 = 0, t1 = 1;
			bool miss = false;
			for (Face *f = br->faces; f; f = f->fnext)
			{
				const float d0 = (float)(glm::dot(vec3(f->plane.normal), a) - f->plane.dist);
				const float d1 = (float)(glm::dot(vec3(f->plane.normal), b) - f->plane.dist);
				if (d0 > 0 && d1 > 0) { miss = true; break; }
				if (d0 <= 0 && d1 <= 0) continue;
				const float t = d0 / (d0 - d1);
				if (d0 > 0) { if (t > t0) t0 = t; }
				else { if (t < t1) t1 = t; }
				if (t0 >= t1) { miss = true; break; }
			}
			if (!miss && t1 - t0 > 0.002f)
				return true;
		}
		return false;
	};

	const float strength = g_cfgUI.LightPreview * 0.01f;
	const float contrast = g_cfgUI.Contrast * 0.01f;
	const bool fogOn = glIsEnabled(GL_FOG) != 0;
	const vec3 eye = cv.GetOrigin();
	const bool textured = g_cfgUI.DrawMode == CD_TEXTURED;

	glPushAttrib(GL_ENABLE_BIT | GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_CURRENT_BIT);
	glDisable(GL_CULL_FACE);
	glEnable(GL_BLEND);
	glBlendFunc(GL_ONE, GL_ONE);
	glEnable(GL_DEPTH_TEST);
	glDepthFunc(GL_LEQUAL);
	glDepthMask(GL_FALSE);
	glEnable(GL_POLYGON_OFFSET_FILL);
	glPolygonOffset(-1.0f, -2.0f);	// pull the overlay toward the eye so it never z-fights the base faces
	glShadeModel(GL_SMOOTH);
	glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
	if (!textured)
		glDisable(GL_TEXTURE_2D);
	else
		glEnable(GL_TEXTURE_2D);
	Texture *bound = nullptr;

	for (Brush *brush = pList->Next(); brush != pList; brush = brush->Next())
	{
		if (brush->IsFiltered() || brush->owner->IsPoint() || (brush->showFlags & BFL_TRANS) || cv.CullBrush(brush))
			continue;
		for (Face *face = brush->faces; face; face = face->fnext)
		{
			Winding &w = face->GetWinding();
			const int count = w.Count();
			if (count < 3 || FACE_FILTERED(face->texdef.Tex()) || (face->texdef.Tex() && !_strnicmp(face->texdef.Tex()->name.c_str(), "sky", 3)))
				continue;
			const vec3 n = face->plane.normal;
			if (glm::dot(n, eye - w[0]->point) <= 0)
				continue;	// facing away

			// the face is cut into small triangles; the light (and its shadow) is worked out at each
			// point, again only when something changed. smooth edges instead of one hard patch per face
			unsigned sig = (unsigned)count;
			for (int i = 0; i < count; i++)
			{
				unsigned u;
				float f = w[i]->point.x + w[i]->point.y * 3 + w[i]->point.z * 7;
				memcpy(&u, &f, 4);
				sig = (sig ^ u) * 16777619u;
			}
			const bool stale = face->litStamp != stamp || face->litSig != sig || face->litPts.empty();
			if (stale && facesThisFrame >= (sunny ? 2 : 16) && ((shadowMode > 0 && face->litStamp != stamp && budget <= 0) || Sys_DoubleTime() - frameStart > 0.012))
				WndMain_UpdateWindows(W_CAMERA);	// over this frame's budget (points or ~12 ms): work it out next frame
			else if (stale)
			{
				facesThisFrame++;
				face->litStamp = stamp;
				face->litSig = sig;
				face->litPts.clear();
				face->litST.clear();
				face->litCols.clear();
				face->litStyle.clear();
				face->lit = false;

				vec3 centre(0), cst(0);
				for (int i = 0; i < count; i++)
				{
					centre += vec3(w[i]->point);
					cst += vec3(w[i]->s, w[i]->t, 0);
				}
				centre /= (float)count;
				cst /= (float)count;
				float rad = 0;
				for (int i = 0; i < count; i++)
					rad = max(rad, glm::length(vec3(w[i]->point) - centre));

				// only the lights that can reach this face
				std::vector<const light_t *> nearLights;
				bool spotNear = false;
				for (const light_t &lt : lights)
				{
					if (glm::length(lt.org - centre) - rad > lt.light / lt.wait)
						continue;
					if (glm::dot(n, lt.org) - face->plane.dist < -0.5f)	// behind the face's plane
						continue;
					if (lt.spot)
					{	// whole face outside the cone: skip it
						const vec3 tc = centre - lt.org;
						const float tl = glm::length(tc);
						if (tl > rad + 1.0f && glm::dot(lt.spotDir, tc / tl) < cosf(min(3.14159f, acosf(max(-1.0f, min(1.0f, lt.cosOut))) + asinf(min(1.0f, rad / tl)))))
							continue;
						spotNear = true;
					}
					nearLights.push_back(&lt);
				}
				float maxEdge = shadowMode == 0 ? 1e9f : (shadowMode == 1 ? 96.0f : 40.0f);
				if (spotNear)
					maxEdge = min(maxEdge, 32.0f);	// a cone's edge needs points close enough to show its shape
				struct pv { vec3 p, st; };
				std::function<void(const pv &, const pv &, const pv &, int)> sub = [&](const pv &a, const pv &b, const pv &c, int depth)
				{
					const float e = max(glm::length(a.p - b.p), max(glm::length(b.p - c.p), glm::length(c.p - a.p)));
					bool edgeCut = false;	// a spot cone's edge crosses this triangle: cut finer there only
					if (spotNear && e > 3.0f && depth < 11)
						for (const light_t *pl : nearLights)
						{
							if (!pl->spot)
								continue;
							int inOut = 0, inIn = 0;
							for (const pv *v : { &a, &b, &c })
							{
								const vec3 dv = v->p - pl->org;
								const float dl = glm::length(dv);
								const float f = dl > 0.01f ? glm::dot(pl->spotDir, dv / dl) : 1.0f;
								inOut += f > pl->cosOut;
								inIn += f >= pl->cosIn;
							}
							if ((inOut != 0 && inOut != 3) || (inIn != 0 && inIn != 3))
							{
								edgeCut = true;
								break;
							}
						}
					if ((e > maxEdge && depth < 5) || edgeCut)
					{
						const pv ab = { (a.p + b.p) * 0.5f, (a.st + b.st) * 0.5f }, bc = { (b.p + c.p) * 0.5f, (b.st + c.st) * 0.5f }, ca = { (c.p + a.p) * 0.5f, (c.st + a.st) * 0.5f };
						sub(a, ab, ca, depth + 1);
						sub(ab, b, bc, depth + 1);
						sub(ca, bc, c, depth + 1);
						sub(ab, bc, ca, depth + 1);
						return;
					}
					for (const pv *v : { &a, &b, &c })
					{
						face->litPts.push_back(v->p);
						face->litST.push_back(v->st);
					}
				};
				const pv cpv = { centre, cst };
				for (int i = 0; i < count; i++)
				{
					const int j = (i + 1) % count;
					const pv a = { vec3(w[i]->point), vec3(w[i]->s, w[i]->t, 0) }, b = { vec3(w[j]->point), vec3(w[j]->s, w[j]->t, 0) };
					sub(cpv, a, b, 0);
				}
				face->litCols.assign(face->litPts.size(), vec3(0));
				bool anyStyled = false;
				if (shadowMode > 0)
					budget -= (int)face->litPts.size();

				if (!nearLights.empty() || sunny || skyAmbient.x + skyAmbient.y + skyAmbient.z + minlight > 0)
					for (size_t i = 0; i < face->litPts.size(); i++)
					{
						const vec3 p = face->litPts[i];
						face->litCols[i] += skyAmbient;	// flat, no ray tests
						if (sunny)
							face->litCols[i] += sunTracer.At(p, n) * 0.5f;	// the light is added over the shaded face: half of it comes out as bright as the compiled map
						for (const light_t *pl : nearLights)
						{
							const light_t &lt = *pl;
							vec3 d = lt.org - p;
							const float dist = glm::length(d);
							const float val = lt.light - dist * lt.wait;
							if (val <= 0 || dist < 0.01f)
								continue;
							const float c = glm::dot(n, d / dist);
							if (c <= 0)
								continue;
							float spotK = 1.0f;
							if (lt.spot)
							{	// outside the cone: nothing; between the soft and outer cone: fades out (as ericw-tools does)
								const float f = glm::dot(lt.spotDir, -d / dist);
								if (f <= lt.cosOut)
									continue;
								if (f < lt.cosIn)
									spotK = (f - lt.cosOut) / (lt.cosIn - lt.cosOut);
							}
							if (lt.oneSided && glm::dot(lt.dir, p - lt.org) + lt.off < -0.5f)	// nothing behind the emitting face (the point sits "off" units out from it)
								continue;
							if (shadowMode > 0 && !occluders.empty() && blocked(lt, p + n * 1.5f))
								continue;
							if (lt.style)
							{	// an animated style: kept apart, so the brightness can change without working the light out again
								if (face->litStyle.empty())
									face->litStyle.resize(12);
								if (face->litStyle[lt.style].empty())
									face->litStyle[lt.style].assign(face->litPts.size(), vec3(0));
								face->litStyle[lt.style][i] += lt.color * (val * spotK / 255.0f * (0.5f + 0.5f * c));
								anyStyled = true;
							}
							else
								face->litCols[i] += lt.color * (val * spotK / 255.0f * (0.5f + 0.5f * c));
						}
					}
				if (minlight > 0)	// the least light anywhere, not added to the rest
					for (vec3 &c : face->litCols)
						c = glm::max(c, vec3(minlight / 255.0f * 0.5f));
				for (const vec3 &c : face->litCols)
					if (c.x + c.y + c.z > 0.004f)
						face->lit = true;
				if (anyStyled)
					face->lit = true;
			}
			const int npts = (int)face->litPts.size();
			const std::vector<vec3> *colsp = &face->litCols;
			if (!face->litStyle.empty() && (int)face->litCols.size() == npts)
			{	// the animated styles at their brightness right now
				static std::vector<vec3> eff;
				eff = face->litCols;
				for (int s = 1; s <= 11; s++)
					if ((int)face->litStyle[s].size() == npts)
						for (int i = 0; i < npts; i++)
							eff[i] += face->litStyle[s][i] * LightStyle_Scale(s);
				colsp = &eff;
				extern bool g_bAnimModelsDrawn;
				g_bAnimModelsDrawn = true;
			}
			const std::vector<vec3> &cols = *colsp;
			if (contrast > 0 && npts > 0 && (int)face->litCols.size() == npts)
			{	// darken what the light doesn't reach: the face is multiplied down, less where it is lit
				glDisable(GL_TEXTURE_2D);
				if (fogOn)
					glDisable(GL_FOG);
				glBlendFunc(GL_ZERO, GL_SRC_COLOR);
				glBegin(GL_TRIANGLES);
				for (int i = 0; i < npts; i++)
				{
					const vec3 c = cols[i] * strength;
					const float lum = min(1.0f, max(c.x, max(c.y, c.z)));
					// per channel, so a coloured light leaves its own colour standing and darkens the rest
					const float ct = contrast;
					glColor3f(1.0f - ct * (1.0f - (lum * 0.3f + min(1.0f, c.x) * 0.7f)),
						1.0f - ct * (1.0f - (lum * 0.3f + min(1.0f, c.y) * 0.7f)),
						1.0f - ct * (1.0f - (lum * 0.3f + min(1.0f, c.z) * 0.7f)));
					glVertex3fv(&face->litPts[i][0]);
				}
				glEnd();
				glBlendFunc(GL_ONE, GL_ONE);
				if (fogOn)
					glEnable(GL_FOG);
				if (textured)
					glEnable(GL_TEXTURE_2D);
			}
			if (!face->lit || npts == 0 || (int)face->litCols.size() != npts)
				continue;

			Texture *tex = face->texdef.Tex();
			vec3 tint(1);
			if (textured)
			{
				if (tex != bound)
				{
					Textures::Frame(tex)->Bind();
					bound = tex;
				}
			}
			else
				tint = tex->color;

			glBegin(GL_TRIANGLES);
			for (int i = 0; i < npts; i++)
			{
				const vec3 c = cols[i] * strength * tint;
				glColor3f(min(c.x, 1.0f), min(c.y, 1.0f), min(c.z, 1.0f));
				if (textured)
				{
					float st[2];
					Textures::WarpST(tex, face->litPts[i], &face->litST[i][0], st);
					glTexCoord2fv(st);
				}
				glVertex3fv(&face->litPts[i][0]);
			}
			glEnd();
		}
	}
	glBindTexture(GL_TEXTURE_2D, 0);
	glPopAttrib();
}

/*
==============
CameraRenderer::DrawLightRadii

two see-through discs facing the camera around each light (Radiant's look), as far as its light reaches (the "light"
key, 300 if unset, divided by "wait" like the 2D circles), in its _color.
selected lights only (View > Show Light Radius no longer adds the rest). parts
behind walls are drawn faint
==============
*/
void CameraRenderer::DrawLightRadii()
{
	if (g_bGameViewNow)
		return;
	struct light_t { vec3 org, color; float radius; bool sel; };
	std::vector<light_t> lights;

	Brush *lists[2] = { &g_brSelectedBrushes, &g_map.brActive };
	for (int l = 0; l < 1; l++)	// selected lights only: all of them at once clutter the view
	{
		for (Brush *br = lists[l]->Next(); br != lists[l]; br = br->Next())
		{
			Entity *e = br->owner;
			if (!e || !e->IsPoint() || !(e->eclass->showFlags & EFL_LIGHT) || br->IsFiltered() || !e->GetKeyValue("_surface").empty())
				continue;
			light_t lt;
			lt.radius = e->GetKeyValueFloat("light");
			if (lt.radius <= 0)
				lt.radius = 300;
			float wait = e->GetKeyValueFloat("wait");
			if (wait > 0)
				lt.radius /= wait;
			lt.org = (br->mins + br->maxs) * 0.5f;
			lt.color = vec3(1);
			if (e->GetKeyValueVector("_color", lt.color))
			{
				float mag = max(lt.color.x, max(lt.color.y, lt.color.z));
				lt.color = mag > 0 ? lt.color / mag : vec3(1);
			}
			lt.color *= LightStyle_Brightness(e);
			lt.sel = (l == 0);
			lights.push_back(lt);
		}
	}
	if (lights.empty())
		return;


	{	// a drag that is applied on release (texture lock): the lights are drawn moved meanwhile
		vec3 ofs(0);
		for (Tool *t : Tool::stack)
			if (ManipTool *mt = dynamic_cast<ManipTool*>(t))
				mt->PendingOffset(ofs);
		if (ofs != vec3(0))
			for (auto &lt : lights)
				lt.org += ofs;
	}

	vec3 right = cv.GetViewRight(), up = cv.GetViewUp();
	const int segs = 64;
	const float step = 2 * (float)Q_PI / segs;

	glPushAttrib(GL_ENABLE_BIT | GL_CURRENT_BIT | GL_COLOR_BUFFER_BIT | GL_LINE_BIT | GL_DEPTH_BUFFER_BIT | GL_POLYGON_BIT | GL_LIGHTING_BIT);
	glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);	// filled, whatever the view left set
	glDisable(GL_POLYGON_SMOOTH);	// smoothed polygons blend a seam along every triangle edge
	glDisable(GL_POLYGON_OFFSET_FILL);
	glShadeModel(GL_SMOOTH);		// the gradient runs across each triangle
	glDisable(GL_TEXTURE_1D);
	glDisable(GL_TEXTURE_2D);
	glDisable(GL_LINE_STIPPLE);
	glDisable(GL_CULL_FACE);
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	glEnable(GL_LINE_SMOOTH);
	glEnable(GL_DEPTH_TEST);
	glDepthMask(GL_FALSE);

	// Radiant-style: two flat see-through discs facing the camera, one at full reach and
	// one at half (where they overlap it reads brighter). no outlines, no gradient. the
	// light's colour, washed toward white.
	// pass 0: the parts hidden behind something, faint. pass 1: the visible parts
	for (int pass = 0; pass < 2; pass++)
	{
		glDepthFunc(pass ? GL_LEQUAL : GL_GREATER);
		for (const light_t &lt : lights)
		{
			const vec3 c = lt.color * 0.4f + vec3(0.6f);
			glColor4f(c.x, c.y, c.z, pass ? 0.14f : 0.05f);
			for (int d = 0; d < 2; d++)
			{
				const float rr = d ? lt.radius * 0.5f : lt.radius;
				glBegin(GL_TRIANGLE_FAN);
				glVertex3fv(&lt.org.x);
				for (int i = 0; i <= segs; i++)
				{
					const float a = i * step;
					const vec3 p = lt.org + (right * cosf(a) + up * sinf(a)) * rr;
					glVertex3fv(&p.x);
				}
				glEnd();
			}
		}
	}

	glDepthFunc(GL_LEQUAL);
	glPopAttrib();
}

bool g_bShowFaceGrid = true;	// Window > Show Grid on Faces
bool g_bFenceAlpha = true;		// View > See-through Fence Textures: '{' textures cut out index 255
bool g_bGrayLight = false;		// View > Gray Box: Enhanced Lighting: sun + sky light and darker wall bases
bool g_bGraySelTex = true;		// View > Gray Box: Texture on Selection: a selected brush/face shows its real texture

// the face grid shader, worked out per pixel like TrenchBroom and QBE: thin anti-aliased
// lines a pixel wide at any distance (fwidth), a minor line every grid step and a major
// one every 8, each thinned out as its lines crowd together (which also fades them at
// grazing angles), and the whole grid fading with distance
static GLuint g_faceGridProg = 0;
static GLint g_faceGridEye = -1, g_faceGridFar = -1;
static bool g_faceGridFailed = false;
static GLuint FaceGrid_Compile(GLenum type, const char *src)
{
	GLuint sh = glCreateShader(type);
	glShaderSource(sh, 1, &src, nullptr);
	glCompileShader(sh);
	GLint ok = 0;
	glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
	if (!ok)
	{
		char log[1024] = "";
		glGetShaderInfoLog(sh, sizeof(log), nullptr, log);
		Log::Print(_S("Face grid shader: %s\n") << log);
		glDeleteShader(sh);
		return 0;
	}
	return sh;
}
static bool FaceGrid_MakeProgram()
{
	if (g_faceGridProg)
		return true;
	if (g_faceGridFailed || !wglGetCurrentContext() || !glCreateShader)
		return false;	// (the first frames can come before glewInit)
	static const char *vs =
		"#version 120\n"
		"varying vec2 vGrid;\n"
		"varying vec3 vWorld;\n"
		"void main() {\n"
		"	vGrid = gl_MultiTexCoord0.xy;\n"
		"	vWorld = gl_Vertex.xyz;\n"
		"	gl_FrontColor = gl_Color;\n"
		"	gl_Position = ftransform();\n"
		"}\n";
	static const char *fs =
		"#version 120\n"
		"varying vec2 vGrid;\n"	// position in grid steps
		"varying vec3 vWorld;\n"
		"uniform vec3 uEye;\n"
		"uniform float uFar;\n"
		// each direction thins out on its own spacing: lines across the view stay when the ones
		// running into the distance crowd, and the fade is long so nothing drops out at once
		"float lines(vec2 p, float w) {\n"
		"	vec2 d = max(fwidth(p), vec2(1e-6));\n"
		"	vec2 l = (1.0 - min(abs(fract(p - 0.5) - 0.5) / d / w, 1.0)) * (1.0 - smoothstep(0.08, 0.5, d));\n"
		"	return max(l.x, l.y);\n"
		"}\n"
		"void main() {\n"
		"	float g = max(lines(vGrid, 1.0) * 0.30, lines(vGrid / 8.0, 1.0) * 0.42);\n"
		"	g *= 1.0 - smoothstep(uFar * 0.375, uFar, length(vWorld - uEye));\n"
		"	if (g <= 0.003) discard;\n"
		"	gl_FragColor = vec4(gl_Color.rgb, g * gl_Color.a);\n"
		"}\n";
	GLuint v = FaceGrid_Compile(GL_VERTEX_SHADER, vs), f = FaceGrid_Compile(GL_FRAGMENT_SHADER, fs);
	if (v && f)
	{
		GLuint prog = glCreateProgram();
		glAttachShader(prog, v);
		glAttachShader(prog, f);
		glLinkProgram(prog);
		GLint ok = 0;
		glGetProgramiv(prog, GL_LINK_STATUS, &ok);
		if (ok)
		{
			g_faceGridProg = prog;
			g_faceGridEye = glGetUniformLocation(prog, "uEye");
			g_faceGridFar = glGetUniformLocation(prog, "uFar");
		}
		else
		{
			Log::Print("Face grid shader: link failed\n");
			glDeleteProgram(prog);
		}
	}
	if (v) glDeleteShader(v);
	if (f) glDeleteShader(f);
	g_faceGridFailed = !g_faceGridProg;	// don't try again every frame
	return g_faceGridProg != 0;
}

/*
==============
CameraRenderer::DrawFaceGrid

grid lines lying on the faces, TrenchBroom style. each visible face is drawn once more
through the grid shader, projected along its main axis, pulled a little toward the eye.
light lines, or dark ones on bright faces. (it used to build every line piece by piece,
each frame, which cost most of the frame on a big map)
==============
*/
void CameraRenderer::DrawFaceGrid(Brush *pList)
{
	if (!g_bShowFaceGrid || g_cfgUI.DrawMode == CD_WIRE || g_cfgUI.DrawMode == CD_GRAYBOX)
		return;
	if (!FaceGrid_MakeProgram())
		return;

	const vec3 eye = cv.GetOrigin();
	const float step = g_qeglobals.d_nGridSize;
	// the grid fades out gradually from 768 units and is gone at 2048
	const float farthest = 2048.0f;

	glPushAttrib(GL_ENABLE_BIT | GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_CURRENT_BIT | GL_POLYGON_BIT);
	glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);	// an earlier pass can leave GL_LINE
	glDisable(GL_CULL_FACE);	// facing is checked below
	glDisable(GL_TEXTURE_1D);
	glDisable(GL_TEXTURE_2D);
	glDisable(GL_ALPHA_TEST);
	glDisable(GL_LIGHTING);
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	glEnable(GL_DEPTH_TEST);
	glDepthFunc(GL_LEQUAL);
	glDepthMask(GL_FALSE);
	glEnable(GL_POLYGON_OFFSET_FILL);
	glPolygonOffset(-1.0f, -2.0f);	// sits on the faces without z-fighting them
	glUseProgram(g_faceGridProg);
	glUniform3f(g_faceGridEye, eye.x, eye.y, eye.z);
	glUniform1f(g_faceGridFar, farthest);
	glBegin(GL_TRIANGLES);

	for (Brush *brush = pList->Next(); brush != pList; brush = brush->Next())
	{
		if (brush->IsFiltered() || brush->owner->IsPoint() || cv.CullBrush(brush))
			continue;
		if (glm::length(eye - glm::clamp(eye, brush->mins, brush->maxs)) >= farthest)
			continue;	// the whole brush is past the fade

		for (Face *face = brush->faces; face; face = face->fnext)
		{
			Winding &w = face->GetWinding();
			const int count = w.Count();
			if (count < 3 || FACE_FILTERED(face->texdef.Tex()))
				continue;

			const vec3 normal = face->plane.normal;
			if (glm::dot(normal, eye - vec3(w[0]->point)) <= 0)
				continue;	// facing away

			// skip faces wholly past the fade
			vec3 centre(0);
			for (int i = 0; i < count; i++)
				centre += vec3(w[i]->point);
			centre /= (float)count;
			float radius = 0;
			for (int i = 0; i < count; i++)
				radius = std::max(radius, glm::length(vec3(w[i]->point) - centre));
			if (glm::length(centre - eye) - radius >= farthest)
				continue;

			// how bright is the face as drawn? light lines, dark ones on bright faces
			vec3 col = face->d_color;
			if (g_cfgUI.DrawMode == CD_TEXTURED)
				col *= face->texdef.Tex()->color;	// the texture's average color
			const bool bright = (col.r * 0.299f + col.g * 0.587f + col.b * 0.114f) > 0.55f;
			if (bright)
				glColor4f(0, 0, 0, 0.8f);
			else
				glColor4f(1, 1, 1, 1);

			// the axis the face points along; the grid runs along the other two
			int k = 0;
			if (fabs(normal[1]) > fabs(normal[k])) k = 1;
			if (fabs(normal[2]) > fabs(normal[k])) k = 2;
			const int u = (k + 1) % 3, v = (k + 2) % 3;
			// whole blocks of 8 steps taken off, so big coordinates keep their precision
			const float u0 = 8 * floor((float)w[0]->point[u] / (step * 8)), v0 = 8 * floor((float)w[0]->point[v] / (step * 8));

			auto vert = [&](int i) {
				const vec3 p = w[i]->point;
				glTexCoord2f(p[u] / step - u0, p[v] / step - v0);
				glVertex3f(p.x, p.y, p.z);
			};
			for (int i = 1; i + 1 < count; i++)
			{
				vert(0);
				vert(i);
				vert(i + 1);
			}
		}
	}

	glEnd();
	glUseProgram(0);
	glPopAttrib();
}

float Brush_ModelFeetZ(const Brush *b);

/*
==============
CameraRenderer::DrawModelOutline

a selected entity model keeps its own colours and gets a thin selection-colour outline round its
silhouette, seen through walls. two cheap passes over the model: its shape into the stencil buffer
(no colour, no depth), then its triangle edges as wide lines wherever the stencil is clear, so only
the outer half of the edges that lie on the silhouette shows
==============
*/
void CameraRenderer::DrawModelOutline(const std::vector<Brush*> &modeled)
{
	extern void Brush_ModelFlat(bool on);
	glPushAttrib(GL_ENABLE_BIT | GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT | GL_POLYGON_BIT | GL_LINE_BIT | GL_CURRENT_BIT);
	glDisable(GL_TEXTURE_2D);
	glDisable(GL_CULL_FACE);
	glDisable(GL_DEPTH_TEST);
	glDisable(GL_BLEND);
	glDisable(GL_POLYGON_OFFSET_FILL);
	glDepthMask(GL_FALSE);
	glEnable(GL_STENCIL_TEST);
	glStencilMask(0xFF);
	glClear(GL_STENCIL_BUFFER_BIT);
	glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
	Brush_ModelFlat(true);

	glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
	glStencilFunc(GL_ALWAYS, 1, 0xFF);
	glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
	for (Brush *b : modeled)
		b->Draw();

	glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
	glStencilFunc(GL_NOTEQUAL, 1, 0xFF);
	glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
	glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	glEnable(GL_LINE_SMOOTH);
	glLineWidth(4.0f);
	GLSelectionColorAlpha(1.0f);
	for (Brush *b : modeled)
		b->Draw();

	Brush_ModelFlat(false);

	// a model above the floor: a small filled disk where its box bottom is, so you can tell where it stands
	glDisable(GL_STENCIL_TEST);
	glDisable(GL_LINE_SMOOTH);
	glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
	glEnable(GL_DEPTH_TEST);
	glDepthFunc(GL_LEQUAL);
	glEnable(GL_POLYGON_OFFSET_FILL);
	glPolygonOffset(-1.0f, -2.0f);
	for (Brush *b : modeled)
	{
		const float cx = (b->mins.x + b->maxs.x) * 0.5f, cy = (b->mins.y + b->maxs.y) * 0.5f, bz = Brush_ModelFeetZ(b);	// the model's feet, which can be below its box
		bool onFloor = false;
		for (Brush *w = g_map.brActive.Next(); w != &g_map.brActive && !onFloor; w = w->Next())
			if (!w->owner->IsPoint() && cx >= w->mins.x && cx <= w->maxs.x && cy >= w->mins.y && cy <= w->maxs.y
				&& w->maxs.z >= bz - 2.0f && w->mins.z <= bz + 2.0f)
				onFloor = true;	// something solid under (or round) the base
		if (onFloor)
			continue;
		const float r = std::min(12.0f, 0.5f * std::min(b->maxs.x - b->mins.x, b->maxs.y - b->mins.y));
		GLSelectionColorAlpha(1.0f);
		glBegin(GL_TRIANGLE_FAN);
		glVertex3f(cx, cy, bz + 0.25f);
		for (int k = 0; k <= 24; k++)
			glVertex3f(cx + r * cosf(k * 6.2831853f / 24), cy + r * sinf(k * 6.2831853f / 24), bz + 0.25f);
		glEnd();
	}
	glClear(GL_STENCIL_BUFFER_BIT);	// GhostFx counts its own references up in this buffer: leave it clean
	glPopAttrib();
	glDisable(GL_TEXTURE_2D);
}

/*
==============
CameraRenderer::DrawSelected

draw selected brushes textured, then in red, then in wireframe
==============
*/
void CameraRenderer::DrawSelected(Brush	*pList, vec3 selColor)
{
	Brush	*brush;
	Face	*face;

	// Draw selected brushes
	glMatrixMode(GL_PROJECTION);

	// draw brushes first normally, noting the point entities that drew a model
	extern bool g_bModelDrawn;
	std::vector<Brush*> modeled;
	for (brush = pList->Next(); brush != pList; brush = brush->Next())
	{
		g_bModelDrawn = false;
		brush->Draw();
		if (g_bModelDrawn && brush->owner->IsPoint())
			modeled.push_back(brush);
	}
	auto isModeled = [&](Brush *b) { return std::find(modeled.begin(), modeled.end(), b) != modeled.end(); };

	const bool outlined = !modeled.empty() && g_cfgUI.SelOutline && GhostFx::HasStencil();

	// redraw tint on top
	glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
	glEnable(GL_BLEND);

	// lunaran: brighten & clarify selection tint, use selection color preference
	//glColor4f(selColor[0], selColor[1], selColor[2], 0.3f);
	GLSelectionColorAlpha(0.3f);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE);
	glDisable(GL_TEXTURE_2D);

	// fully selected brushes, then loose faces
	// (the graybox shows a selected brush as its plain texture: no tint)
	if (g_cfgUI.DrawMode != CD_GRAYBOX)
	{
		for (brush = pList->Next(); brush != pList; brush = brush->Next())
			if (!isModeled(brush))	// a model is tinted itself below: its box faces cut through it and fought it
				for (face = brush->faces; face; face = face->fnext)
					face->Draw();

		if (outlined)
			DrawModelOutline(modeled);
		else if (!modeled.empty())
		{	// the same model again in the selection colour, added over the first draw (same triangles, pulled a hair forward)
			glEnable(GL_POLYGON_OFFSET_FILL);
			glPolygonOffset(-1.0f, -1.0f);
			glDepthMask(GL_FALSE);
			extern void Brush_ModelFlat(bool on);
			Brush_ModelFlat(true);
			for (Brush *b : modeled)
			{
				GLSelectionColorAlpha(0.35f);
				b->Draw();
			}
			Brush_ModelFlat(false);
			glDepthMask(GL_TRUE);
			glDisable(GL_POLYGON_OFFSET_FILL);
			glDisable(GL_TEXTURE_2D);
			glBlendFunc(GL_SRC_ALPHA, GL_ONE);
		}
	}

	// loose faces: a softer tint, pulled forward past the Quick Light pass (it draws its
	// lightmaps with a polygon offset, which hid the tint), the outline below carries them
	glEnable(GL_POLYGON_OFFSET_FILL);
	glPolygonOffset(-2.0f, -2.0f);
	GLSelectionColorAlpha(0.18f);
	for (auto fIt = Selection::faces.begin(); fIt != Selection::faces.end(); ++fIt)
		(*fIt)->Draw();
	glDisable(GL_POLYGON_OFFSET_FILL);

	glDisable(GL_BLEND);
	glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
	DrawFaceGrid(pList);
	if (g_cfgUI.DrawMode != CD_GRAYBOX)
		DrawFaceSelectionOutline();

	if (g_cfgUI.DrawMode == CD_GRAYBOX)
	{	// graybox: no tint, so a thin selection wireframe carries it (a colour for brushes, one for loose faces)
		DrawGrayBoxSelection(pList);
		return;
	}

	// non-zbuffered outline (or, in vertex mode with the occlusion option, depth-tested and pulled a hair forward)
	if (outlineDepth)
	{
		glEnable(GL_DEPTH_TEST);
		glDepthFunc(GL_LEQUAL);
		glEnable(GL_POLYGON_OFFSET_LINE);
		glPolygonOffset(-1.0f, -4.0f);
	}
	else
		glDisable(GL_DEPTH_TEST);
	glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
	glColor3f(1, 1, 1);
	const GLboolean culled = glIsEnabled(GL_CULL_FACE);
	glDisable(GL_CULL_FACE);	// an edge between two faces turned away from the camera was missing

	for (brush = pList->Next(); brush != pList; brush = brush->Next())
		if (!(outlined && isModeled(brush)))	// an outlined model has no white box
			for (face = brush->faces; face; face = face->fnext)
				face->Draw();

	if (culled)
		glEnable(GL_CULL_FACE);
	glDisable(GL_POLYGON_OFFSET_LINE);
	glEnable(GL_DEPTH_TEST);

}

/*
==============
CameraRenderer::DrawGrayBoxSelection

Gray Box selection wireframe: thin lines over the selected brushes' edges (Gray Box >
Brush selection colour) and the loose selected faces' edges (Gray Box > Face selection).
the edges in sight are solid, the ones behind other geometry faint, so the shape reads
through walls
==============
*/
void CameraRenderer::DrawGrayBoxSelection(Brush *pList)
{
	glPushAttrib(GL_ENABLE_BIT | GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_CURRENT_BIT | GL_LINE_BIT | GL_POLYGON_BIT);
	glDisable(GL_TEXTURE_2D);
	glDisable(GL_LIGHTING);
	glDisable(GL_CULL_FACE);
	glDisable(GL_FOG);
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	glDepthMask(GL_FALSE);
	glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
	glLineWidth(1.0f);
	glDepthFunc(GL_LEQUAL);

	const vec3 &cb = g_colors.graySelBrush, &cf = g_colors.graySelFace;
	auto edges = [&](float alpha)
	{
		glColor4f(cb.r, cb.g, cb.b, alpha);
		for (Brush *b = pList->Next(); b != pList; b = b->Next())
			for (Face *f = b->faces; f; f = f->fnext)
				if (!FACE_FILTERED(f->texdef.Tex()))
					f->DrawWire();
		glColor4f(cf.r, cf.g, cf.b, alpha);
		for (Face *f : Selection::faces)
			f->DrawWire();
	};

	// hidden part: through everything, faint
	glDisable(GL_DEPTH_TEST);
	edges(0.25f);

	// visible part: depth tested (the graybox faces sit a little back, so the edges on them pass), solid
	glEnable(GL_DEPTH_TEST);
	edges(1.0f);

	glPopAttrib();
}

/*
==============
CameraRenderer::DrawFaceSelectionOutline

a thin outline around every loose selected face (Map Views > Face selection colour), in
every draw mode but Gray Box (it has its own): solid where it's in sight, faint through walls.
drawn as polygons in line mode so the polygon offset lifts it past the Quick Light pass
==============
*/
extern Face *g_texDropFace;		// TextureTool.cpp: where a texture dragged from the browser would land
extern Brush *g_texDropBrush;

void CameraRenderer::DrawFaceSelectionOutline()
{
	if (g_texDropFace || g_texDropBrush)
	{
		glPushAttrib(GL_ENABLE_BIT | GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_CURRENT_BIT | GL_LINE_BIT | GL_POLYGON_BIT);
		glDisable(GL_TEXTURE_2D);
		glDisable(GL_LIGHTING);
		glDisable(GL_CULL_FACE);
		glDisable(GL_FOG);
		glEnable(GL_BLEND);
		glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
		glDepthMask(GL_FALSE);
		glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
		glEnable(GL_POLYGON_OFFSET_LINE);
		glPolygonOffset(-3.0f, -3.0f);
		glLineWidth(2.0f);
		glDepthFunc(GL_LEQUAL);
		glColor4f(1.0f, 0.55f, 0.04f, 1.0f);
		if (g_texDropFace)
			g_texDropFace->Draw();
		else
			for (Face *f = g_texDropBrush->faces; f; f = f->fnext)
				f->Draw();
		glPopAttrib();
	}
	if (Selection::faces.empty())
		return;
	glPushAttrib(GL_ENABLE_BIT | GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_CURRENT_BIT | GL_LINE_BIT | GL_POLYGON_BIT);
	glDisable(GL_TEXTURE_2D);
	glDisable(GL_LIGHTING);
	glDisable(GL_CULL_FACE);
	glDisable(GL_FOG);
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	glDepthMask(GL_FALSE);
	glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
	glEnable(GL_POLYGON_OFFSET_LINE);
	glPolygonOffset(-3.0f, -3.0f);
	glLineWidth(1.0f);
	glDepthFunc(GL_LEQUAL);

	const vec3 &cf = g_colors.faceSelection;
	glDisable(GL_DEPTH_TEST);
	glColor4f(cf.r, cf.g, cf.b, 0.25f);
	for (Face *f : Selection::faces)
		f->Draw();
	glEnable(GL_DEPTH_TEST);
	glColor4f(cf.r, cf.g, cf.b, 1.0f);
	for (Face *f : Selection::faces)
		f->Draw();

	glPopAttrib();
}

// group colours: purple lines for a group that isn't selected, red for one that is

/*
==============
CameraRenderer::DrawGroups

a purple wireframe over every brush of a group that isn't selected, so groups
can be told from loose brushes
==============
*/
void CameraRenderer::DrawGroups()
{
	if (!g_cfgUI.ShowGroupWire)
		return;
	bool any = false;
	for (Brush *b = g_map.brActive.Next(); b != &g_map.brActive && !any; b = b->Next())
		any = b->group != 0;
	if (!any)
		return;

	glDisable(GL_TEXTURE_2D);
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	glDisable(GL_LIGHTING);
	glEnable(GL_DEPTH_TEST);
	glEnable(GL_POLYGON_OFFSET_LINE);
	glPolygonOffset(-1.0f, -1.0f);
	glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
	glLineWidth(1.0f);
	glColor4f(g_colors.groupWire.r * 0.76f, g_colors.groupWire.g * 0.9f, g_colors.groupWire.b * 0.75f, 0.3f);	// just a hint of membership
	for (Brush *b = g_map.brActive.Next(); b != &g_map.brActive; b = b->Next())
	{
		if (!b->group || b->IsFiltered())
			continue;
		for (Face *f = b->faces; f; f = f->fnext)
			f->Draw();
	}
	glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
	glDisable(GL_POLYGON_OFFSET_LINE);
	glDisable(GL_BLEND);
}

/*
==============
CameraRenderer::DrawGroupLabels

each group's name in a box above it, red when it's selected. done in screen
space: the corner is projected by hand, because the camera keeps its whole
transform in the projection matrix
==============
*/
void CameraRenderer::DrawGroupLabels()
{
	if (!g_cfgUI.ShowGroupNames)
		return;
	std::vector<Groups::Info> groups;
	Groups::Draw(groups);
	if (groups.empty())
		return;

	const int W = cv.GetWidth(), H = cv.GetHeight();
	const float boxH = 20, padX = 6;

	glPushAttrib(GL_ENABLE_BIT | GL_CURRENT_BIT | GL_TRANSFORM_BIT);
	glDisable(GL_TEXTURE_1D);
	glDisable(GL_TEXTURE_2D);
	glDisable(GL_DEPTH_TEST);
	glDisable(GL_LIGHTING);
	glDisable(GL_BLEND);
	glDisable(GL_FOG);
	glMatrixMode(GL_PROJECTION);
	glPushMatrix();
	glLoadIdentity();
	glOrtho(0, W, 0, H, -1, 1);
	glMatrixMode(GL_MODELVIEW);
	glPushMatrix();
	glLoadIdentity();
	glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);

	for (const Groups::Info &g : groups)
	{
		glm::vec4 clip = matProj * glm::vec4((g.mins.x + g.maxs.x) * 0.5f, (g.mins.y + g.maxs.y) * 0.5f, g.maxs.z, 1.0f);
		if (clip.w <= 1.0f)
			continue;	// behind the camera
		float sx = (clip.x / clip.w * 0.5f + 0.5f) * W;
		float sy = (clip.y / clip.w * 0.5f + 0.5f) * H + 8;
		if (sx < -300 || sx > W + 300 || sy < -50 || sy > H + 50)
			continue;

		// how wide the text will be: draw it once unseen and see how far the raster position moves
		GLfloat end[4];
		const char *text = g.name.c_str();
		const GLsizei len = (GLsizei)g.name.size();
		glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
		glRasterPos2i(0, 10);
		glCallLists(len, GL_UNSIGNED_BYTE, text);
		glGetFloatv(GL_CURRENT_RASTER_POSITION, end);
		glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
		const float w = end[0] + 2 * padX;

		const float x0 = floorf(sx - w * 0.5f), y0 = floorf(sy);
		const vec3 &col = g.selected ? g_colors.groupSelected : g_colors.groupWire;
		glColor3f(col.r * (g.selected ? 1.0f : 0.7f), col.g * (g.selected ? 1.0f : 0.7f), col.b * (g.selected ? 1.0f : 0.7f));
		glBegin(GL_QUADS);
		glVertex2f(x0, y0);
		glVertex2f(x0 + w, y0);
		glVertex2f(x0 + w, y0 + boxH);
		glVertex2f(x0, y0 + boxH);
		glEnd();
		glColor3f(1, 1, 1);
		glRasterPos2f(x0 + padX, y0 + 6);
		glCallLists(len, GL_UNSIGNED_BYTE, text);
	}

	glPopMatrix();
	glMatrixMode(GL_PROJECTION);
	glPopMatrix();
	glPopAttrib();
}

/*
==============
CameraRenderer::DrawTools
==============
*/
bool CameraRenderer::DrawTools()
{
	for (auto tIt = Tool::stack.rbegin(); tIt != Tool::stack.rend(); ++tIt)
	{
		if ((*tIt)->Draw3D(*this))
			return true;
	}
	return false;
}

// the graybox grid: white with a darker line along two edges, one cell per grid step.
// the mip levels are built by hand with the line the same 2 texels wide on each, so the
// line keeps about the same width on screen whatever the grid size or distance; the
// smallest levels are averaged, so a far, dense grid fades instead of shimmering
unsigned g_grayGridTex = 0;
static void MakeGrayGridTexture()
{
	if (!wglGetCurrentContext())
		return;
	// the lines carry the Wireframe colour (the faces are modulated by the Base colour), made again when the colours change
	static vec3 madeBase(-1), madeWire(-1);
	if (g_grayGridTex && (madeBase != g_colors.grayBase || madeWire != g_colors.grayWire))
	{
		glDeleteTextures(1, &g_grayGridTex);
		g_grayGridTex = 0;
	}
	if (g_grayGridTex)
		return;
	madeBase = g_colors.grayBase;
	madeWire = g_colors.grayWire;
	unsigned char line[3];
	for (int k = 0; k < 3; k++)
		line[k] = (unsigned char)(255.0f * glm::clamp(g_colors.grayWire[k], 0.0f, 1.0f));	// the colour as picked: the lines are not shaded (alpha 0 = "use this, not the face colour")
	// the first frames can be drawn before glewInit(): the entry points are still null then
	if (!glGenerateMipmap)
		return;
	const int N = 1024;		// big, so a large cell close up is still minified and its line stays thin
	const int sharpMin = 32;	// levels down to this size get the 2-texel line; smaller ones are averaged
	glGenTextures(1, &g_grayGridTex);
	glBindTexture(GL_TEXTURE_2D, g_grayGridTex);
	std::vector<unsigned char> px((size_t)N * N * 4, 255), prev;
	for (int level = 0, n = N; n >= 1; level++, n /= 2)
	{
		px.assign((size_t)n * n * 4, 255);
		for (int y = 0; y < n; y++)
			for (int x = 0; x < n; x++)
			{	// every texel carries the line colour, only the alpha tells line (0) from face (255), so the
				// averaged levels mix the mask alone and never the line colour with white
				unsigned char *p = &px[((size_t)y * n + x) * 4];
				p[0] = line[0]; p[1] = line[1]; p[2] = line[2];
				if (n >= sharpMin)
					p[3] = (x < 2 || y < 2) ? 0 : 255;
				else
				{
					const int m = n * 2;
					const int a = prev[((size_t)(2 * y) * m + 2 * x) * 4 + 3] + prev[((size_t)(2 * y) * m + 2 * x + 1) * 4 + 3]
						+ prev[((size_t)(2 * y + 1) * m + 2 * x) * 4 + 3] + prev[((size_t)(2 * y + 1) * m + 2 * x + 1) * 4 + 3];
					p[3] = (unsigned char)((a + 2) / 4);
				}
			}
		glTexImage2D(GL_TEXTURE_2D, level, GL_RGBA, n, n, 0, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
		prev.swap(px);
	}
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
	if (GLEW_EXT_texture_filter_anisotropic)
		glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, 8.0f);
	glBindTexture(GL_TEXTURE_2D, 0);
}

void CameraRenderer::DrawMode(int mode)
{
	switch (mode)
	{
	case CD_GRAYBOX:
		MakeGrayGridTexture();
		glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
		glCullFace(GL_FRONT);
		glShadeModel(GL_FLAT);
		glEnable(GL_CULL_FACE);
		glEnable(GL_TEXTURE_2D);
		glEnable(GL_DEPTH_TEST);
		glDepthFunc(GL_LEQUAL);
		glDisable(GL_BLEND);
		glTexEnvf(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
		break;

	case CD_WIRE:
		glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);

		glDisable(GL_TEXTURE_2D);
		glDisable(GL_TEXTURE_1D);
		glDisable(GL_BLEND);
		glDisable(GL_DEPTH_TEST);

		glColor3f(1.0, 1.0, 1.0);
		//glEnable (GL_LINE_SMOOTH);
		break;

	case CD_FLAT:
		glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
		glCullFace(GL_FRONT);
		glShadeModel(GL_FLAT);
		glEnable(GL_CULL_FACE);
		glEnable(GL_DEPTH_TEST);
		glDepthFunc(GL_LEQUAL);
		glDisable(GL_TEXTURE_2D);
		glDisable(GL_BLEND);
		break;

	case CD_TEXTURED:
		glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
		glCullFace(GL_FRONT);
		glShadeModel(GL_FLAT);
		glEnable(GL_CULL_FACE);
		glEnable(GL_TEXTURE_2D);
		glEnable(GL_DEPTH_TEST);
		glDepthFunc(GL_LEQUAL);
		glDisable(GL_BLEND);
		glTexEnvf(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
		glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
		glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
		break;

		/*
	case cd_blend:
		glCullFace(GL_FRONT);
		glEnable(GL_CULL_FACE);
		glShadeModel(GL_FLAT);
		glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
		glEnable(GL_TEXTURE_2D);
		glTexEnvf(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
		glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
		glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
		glDisable(GL_DEPTH_TEST);
		glEnable(GL_BLEND);
		glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
		break;*/
	}
}

#if QE_SHOW_FPS
// Debug builds (or QE_SHOW_FPS 1): frames per second and frame time at the top left of the 3D view.
// the main loop keeps the camera redrawing while eQuakEd is the active app, so it reads the real rate standing still
static void CameraRenderer_DrawFps(int W, int H)
{
	static double windowStart = 0, lastFrame = 0;
	static int frames = 0;
	static char text[48] = "-- fps";
	const double now = Sys_DoubleTime();
	const double ms = lastFrame > 0 ? (now - lastFrame) * 1000.0 : 0.0;
	lastFrame = now;
	frames++;
	if (windowStart <= 0)
		windowStart = now;
	else if (now - windowStart >= 0.5)
	{
		snprintf(text, sizeof(text), "%.0f fps  %.1f ms", frames / (now - windowStart), ms);
		windowStart = now;
		frames = 0;
	}
	glPushAttrib(GL_ENABLE_BIT | GL_CURRENT_BIT | GL_TRANSFORM_BIT);
	glDisable(GL_TEXTURE_1D);
	glDisable(GL_TEXTURE_2D);
	glDisable(GL_DEPTH_TEST);
	glDisable(GL_LIGHTING);
	glDisable(GL_BLEND);
	glDisable(GL_FOG);
	glMatrixMode(GL_PROJECTION);
	glPushMatrix();
	glLoadIdentity();
	glOrtho(0, W, 0, H, -1, 1);
	glMatrixMode(GL_MODELVIEW);
	glPushMatrix();
	glLoadIdentity();
	// right-aligned at the top right: draw it once unseen to measure its width
	const GLsizei len = (GLsizei)strlen(text);
	GLfloat end[4];
	glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
	glRasterPos2i(0, 10);
	glCallLists(len, GL_UNSIGNED_BYTE, text);
	glGetFloatv(GL_CURRENT_RASTER_POSITION, end);
	glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
	const int x = std::max(4, W - (int)end[0] - 12), y = H - 20;
	glColor3f(0, 0, 0);	// a shadow, so it reads on light and dark faces
	glRasterPos2i(x + 1, y - 1);
	glCallLists(len, GL_UNSIGNED_BYTE, text);
	glColor3f(1.0f, 1.0f, 0.4f);
	glRasterPos2i(x, y);
	glCallLists(len, GL_UNSIGNED_BYTE, text);
	glPopMatrix();
	glMatrixMode(GL_PROJECTION);
	glPopMatrix();
	glPopAttrib();
}
#endif

extern bool g_bBoxEntities;

/*
==============
EntityNames_Draw

View > Show Names in the 3D view: each entity's classname in a small dark tag above it,
tinted with its colour. Tags fade out between 65% and 100% of the Name Distance preference
(the selection fades later), and are depth tested so walls hide them. Nearest 128 only.
==============
*/
static void EntityNames_Draw(CameraView &cv, const glm::mat4 &matProj)
{
	if (!g_cfgUI.ShowNames || g_bGameViewNow)
		return;

	struct tag_t { std::string text; vec3 col; float sx, sy, depth, alpha, dist; };
	std::vector<tag_t> tags;
	const int W = cv.GetWidth(), H = cv.GetHeight();
	const vec3 eye = cv.GetOrigin();
	const float farDist = (float)max(g_cfgEditor.NameDist, 64);

	Brush *lists[2] = { &g_brSelectedBrushes, &g_map.brActive };
	for (int l = 0; l < 2; l++)
	{
		const bool sel = l == 0;
		for (Brush *br = lists[l]->Next(); br != lists[l]; br = br->Next())
		{
			Entity *e = br->owner;
			if (!e || e->IsWorld() || br != e->brushes.ENext() || br->IsFiltered() || e->IsFiltered())
				continue;	// one tag per entity, on its first brush
			vec3 mins = br->mins, maxs = br->maxs;
			for (Brush *b = br->ENext(); b != &e->brushes; b = b->ENext())
			{
				mins = glm::min(mins, b->mins);
				maxs = glm::max(maxs, b->maxs);
			}
			// a point entity wearing a model: the tag sits just over the model, not over its (often taller) box
			float topZ = maxs.z;
			if (e->IsPoint() && e->eclass && !g_bBoxEntities && g_cfgUI.DrawMode != CD_GRAYBOX)
			{
				ModelSpecs::keyLookup = [e](const std::string &k) { return e->GetKeyValue(k); };
				float mt;
				if (Models::TopZ(g_project.basePath, e->eclass->name, e->GetKeyValueInt("spawnflags"),
					g_map.world->GetKeyValueInt("worldtype"), mt))
					topZ = min(maxs.z, mins.z - e->eclass->mins.z + mt);
				ModelSpecs::keyLookup = nullptr;
			}
			const vec3 top((mins.x + maxs.x) * 0.5f, (mins.y + maxs.y) * 0.5f, topZ + 4);
			const float dist = glm::length(top - eye);
			const float fadeEnd = sel ? farDist * 2 : farDist, fadeStart = fadeEnd * 0.65f;
			if (dist >= fadeEnd)
				continue;
			const glm::vec4 clip = matProj * glm::vec4(top.x, top.y, top.z, 1.0f);
			if (clip.w <= 1.0f)
				continue;	// behind the camera
			const float sx = (clip.x / clip.w * 0.5f + 0.5f) * W;
			const float sy = (clip.y / clip.w * 0.5f + 0.5f) * H;
			const float z = clip.z / clip.w * 0.5f + 0.5f;
			if (sx < -200 || sx > W + 200 || sy < -20 || sy > H + 20 || z <= 0 || z >= 1)
				continue;

			tag_t t;
			t.text = e->GetKeyValue("classname");
			if (t.text.compare(0, 5, "light") == 0)
			{
				const std::string style = e->GetKeyValue("style");
				if (!style.empty() && style != "0")
					t.text += " (style " + style + ")";
			}
			if (t.text.empty())
				continue;
			const vec3 c = e->DisplayColor();
			t.col = sel ? vec3(1.0f, 0.75f, 0.35f) : c + (vec3(1) - c) * 0.35f;	// lifted toward white so dark classes read
			t.sx = sx; t.sy = sy; t.depth = z; t.dist = dist;
			t.alpha = dist <= fadeStart ? 1.0f : 1.0f - (dist - fadeStart) / (fadeEnd - fadeStart);
			tags.push_back(t);
		}
	}
	if (tags.empty())
		return;

	// nearest 128, then drawn far to near so near tags lie on top
	std::sort(tags.begin(), tags.end(), [](const tag_t &a, const tag_t &b) { return a.dist < b.dist; });
	if (tags.size() > 128)
		tags.resize(128);
	std::reverse(tags.begin(), tags.end());

	glPushAttrib(GL_ENABLE_BIT | GL_CURRENT_BIT | GL_TRANSFORM_BIT | GL_DEPTH_BUFFER_BIT | GL_COLOR_BUFFER_BIT | GL_POLYGON_BIT);
	glDisable(GL_TEXTURE_1D);
	glDisable(GL_TEXTURE_2D);
	glDisable(GL_LIGHTING);
	glDisable(GL_FOG);
	glDisable(GL_CULL_FACE);
	glDisable(GL_STENCIL_TEST);
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	glEnable(GL_DEPTH_TEST);
	glDepthFunc(GL_LEQUAL);
	glDepthMask(GL_FALSE);
	glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
	glMatrixMode(GL_PROJECTION);
	glPushMatrix();
	glLoadIdentity();
	glOrtho(0, W, 0, H, 0, -1);	// z = window depth, so the tags sit at their entity's depth
	glMatrixMode(GL_MODELVIEW);
	glPushMatrix();
	glLoadIdentity();

	// text widths, measured once per string: draw it unseen and see how far the raster position moves
	static std::unordered_map<std::string, float> widths;
	const float boxH = 14, padX = 4;
	for (const tag_t &t : tags)
	{
		auto it = widths.find(t.text);
		if (it == widths.end())
		{
			GLfloat end[4];
			glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
			glRasterPos3f(0, 10, 0);
			glCallLists((GLsizei)t.text.size(), GL_UNSIGNED_BYTE, t.text.c_str());
			glGetFloatv(GL_CURRENT_RASTER_POSITION, end);
			glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
			if (widths.size() > 512)
				widths.clear();
			it = widths.emplace(t.text, end[0]).first;
		}
		const float w = it->second + 2 * padX;
		const float x0 = floorf(t.sx - w * 0.5f), y0 = floorf(t.sy);
		const float z = t.depth - 0.00002f;	// a hair in front, so the entity's own top doesn't eat it

		glColor4f(0.07f, 0.075f, 0.08f, 0.72f * t.alpha);
		glBegin(GL_QUADS);
		glVertex3f(x0, y0, z);
		glVertex3f(x0 + w, y0, z);
		glVertex3f(x0 + w, y0 + boxH, z);
		glVertex3f(x0, y0 + boxH, z);
		glEnd();

		// a raster position outside the view is invalid and draws nothing: set it inside, then move it
		glColor4f(t.col.x, t.col.y, t.col.z, t.alpha);
		const float tx = x0 + padX, ty = y0 + 4;
		const float cx = min(max(tx, 0.0f), (float)W - 1), cy = min(max(ty, 0.0f), (float)H - 1);
		glRasterPos3f(cx, cy, z);
		if (cx != tx || cy != ty)
			glBitmap(0, 0, 0, 0, tx - cx, ty - cy, NULL);
		glCallLists((GLsizei)t.text.size(), GL_UNSIGNED_BYTE, t.text.c_str());
	}

	glPopMatrix();
	glMatrixMode(GL_PROJECTION);
	glPopMatrix();
	glMatrixMode(GL_MODELVIEW);
	glPopAttrib();
}

extern vec3 SizeInfo_Color(int axis);	// GridViewRenderer.cpp

/*
==============
SizeInfo_Draw

View > Show Size Info in the 3D view: the selection's x, y and z sizes on three edges of its
bounds (the near bottom edges and an upright one at the side). An edge that runs out of the view
is labelled in the middle of what shows
==============
*/
static void SizeInfo_Draw(CameraView &cv, const glm::mat4 &matProj)
{
	if (!g_cfgUI.ShowSizeInfo || Selection::g_selMode == sel_face)
		return;
	vec3 mins, maxs;
	ClearBounds(mins, maxs);
	for (Brush *b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = b->Next())
	{
		if (b->owner->IsPoint())
			return;		// a fixed size: nothing to tell, like the 2D views
		mins = glm::min(mins, b->mins);
		maxs = glm::max(maxs, b->maxs);
	}
	if (mins.x > maxs.x)
		return;
	const vec3 size = maxs - mins;
	for (Tool *t : Tool::stack)
	{	// dragged but not moved yet: the size goes along with what is drawn
		vec3 ofs(0);
		ManipTool *mt = dynamic_cast<ManipTool*>(t);
		if (mt && mt->PendingOffset(ofs))
		{
			mins += ofs;
			maxs += ofs;
		}
	}

	const int W = cv.GetWidth(), H = cv.GetHeight();
	const vec3 eye = cv.GetOrigin(), mid = (mins + maxs) * 0.5f;
	const float nx = eye.x < mid.x ? mins.x : maxs.x, fx = eye.x < mid.x ? maxs.x : mins.x;
	const float ny = eye.y < mid.y ? mins.y : maxs.y, fy = eye.y < mid.y ? maxs.y : mins.y;
	// the upright edge: of the two at the sides, the one further right on screen
	auto clipAt = [&](float x, float y, float z) { return matProj * glm::vec4(x, y, z, 1.0f); };
	const glm::vec4 s1 = clipAt(nx, fy, mid.z), s2 = clipAt(fx, ny, mid.z);
	const bool first = s1.w > 1.0f && (s2.w <= 1.0f || s1.x / s1.w > s2.x / s2.w);
	const float ux = first ? nx : fx, uy = first ? fy : ny;
	const vec3 ends[3][2] = {
		{ vec3(mins.x, ny, mins.z), vec3(maxs.x, ny, mins.z) },
		{ vec3(nx, mins.y, mins.z), vec3(nx, maxs.y, mins.z) },
		{ vec3(ux, uy, mins.z), vec3(ux, uy, maxs.z) } };

	glPushAttrib(GL_ENABLE_BIT | GL_CURRENT_BIT | GL_TRANSFORM_BIT | GL_DEPTH_BUFFER_BIT | GL_COLOR_BUFFER_BIT | GL_POLYGON_BIT | GL_LINE_BIT);
	glDisable(GL_TEXTURE_1D);
	glDisable(GL_TEXTURE_2D);
	glDisable(GL_LIGHTING);
	glDisable(GL_FOG);
	glDisable(GL_CULL_FACE);
	glDisable(GL_STENCIL_TEST);
	glDisable(GL_LINE_STIPPLE);
	glDisable(GL_DEPTH_TEST);
	glDepthMask(GL_FALSE);
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
	glLineWidth(1);
	glMatrixMode(GL_PROJECTION);
	glPushMatrix();
	glLoadIdentity();
	glOrtho(0, W, 0, H, -1, 1);
	glMatrixMode(GL_MODELVIEW);
	glPushMatrix();
	glLoadIdentity();

	for (int i = 0; i < 3; i++)
	{
		const vec3 col = SizeInfo_Color(i);
		// the part of the edge inside the view
		const glm::vec4 a = clipAt(ends[i][0].x, ends[i][0].y, ends[i][0].z), b = clipAt(ends[i][1].x, ends[i][1].y, ends[i][1].z);
		const float da[5] = { a.w - 1.0f, a.w + a.x, a.w - a.x, a.w + a.y, a.w - a.y };
		const float db[5] = { b.w - 1.0f, b.w + b.x, b.w - b.x, b.w + b.y, b.w - b.y };
		float t0 = 0, t1 = 1;
		for (int k = 0; k < 5; k++)
		{
			if (da[k] < 0 && db[k] < 0)
				t1 = -1;
			else if (da[k] < 0)
				t0 = max(t0, da[k] / (da[k] - db[k]));
			else if (db[k] < 0)
				t1 = min(t1, da[k] / (da[k] - db[k]));
		}
		if (t0 >= t1)
			continue;
		const glm::vec4 p = a + (b - a) * t0, q = a + (b - a) * t1;
		const float x0 = (p.x / p.w * 0.5f + 0.5f) * W, y0 = (p.y / p.w * 0.5f + 0.5f) * H;
		const float x1 = (q.x / q.w * 0.5f + 0.5f) * W, y1 = (q.y / q.w * 0.5f + 0.5f) * H;
		glColor4f(col.x, col.y, col.z, 0.9f);
		glBegin(GL_LINES);
		glVertex2f(x0, y0);
		glVertex2f(x1, y1);
		glEnd();
		if (fabsf(x1 - x0) + fabsf(y1 - y0) < 12)
			continue;	// seen end on or far away: no room for a number

		char text[32];
		sprintf(text, "%c:%.f", "xyz"[i], size[i]);
		GLfloat start[4], end[4];
		glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
		glRasterPos2f(0, 0);
		glGetFloatv(GL_CURRENT_RASTER_POSITION, start);
		glCallLists((GLsizei)strlen(text), GL_UNSIGNED_BYTE, text);
		glGetFloatv(GL_CURRENT_RASTER_POSITION, end);
		glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
		const float w = end[0] - start[0] + 8, h = 14;
		const float bx = floorf(min(max((x0 + x1 - w) * 0.5f, 0.0f), max(W - w, 0.0f)));
		const float by = floorf(min(max((y0 + y1 - h) * 0.5f, 0.0f), max(H - h, 0.0f)));
		glColor4f(0.07f, 0.075f, 0.08f, 0.8f);
		glBegin(GL_QUADS);
		glVertex2f(bx, by);
		glVertex2f(bx + w, by);
		glVertex2f(bx + w, by + h);
		glVertex2f(bx, by + h);
		glEnd();
		glColor4f(col.x + (1 - col.x) * 0.35f, col.y + (1 - col.y) * 0.35f, col.z + (1 - col.z) * 0.35f, 1);
		glRasterPos2f(bx + 4, by + 4);
		glCallLists((GLsizei)strlen(text), GL_UNSIGNED_BYTE, text);
	}

	glPopMatrix();
	glMatrixMode(GL_PROJECTION);
	glPopMatrix();
	glMatrixMode(GL_MODELVIEW);
	glPopAttrib();
}

/*
==============
CameraRenderer::Draw
==============
*/
/*
==============
LightProbe

Enhanced 3D Lighting on a weak GPU: once per session the first lit frames are timed
(the draw ends with glFinish, so the GPU's share counts). Too slow and the lighting is
switched off, said once in the console. F5 turns it back on; Prefs > "Turn off if too slow"
stops the check
==============
*/
namespace LightProbe
{
	static bool done = false;
	static int frames = 0, slowRun = 0;
	static double total = 0;
	const int skip = 2;			// the first lit frames bake shadows and upload textures: not counted
	const int count = 30;		// lit frames averaged
	const double avgMs = 60;	// average above this: off (under ~16 fps)
	const double stallMs = 400;	// this many in a row stall the editor: off at once
	const int stallRun = 3;

	static void SwitchOff(const char *why)
	{
		done = true;
		if (!g_cfgUI.EnhancedLighting)
			return;
		g_cfgUI.EnhancedLighting = 0;
		g_qeconfig.Save();
		WndMain_UpdateMenuFilters(GetMenu(g_hwndMain));
		WndMain_UpdateToggleBand();
		WndMain_UpdateWindows(W_CAMERA);
		Log::PrintColor((std::string("Live Lighting turned off: ") + why
			+ ". F5 turns it back on; Prefs > UI > \"Turn off if too slow\" stops this check.\n").c_str(), Log::WarningColor);
	}

	// called at startup with the GL renderer string: software OpenGL can't run the light preview
	void CheckRenderer(const char *renderer)
	{
		if (!renderer || !g_cfgUI.LightAutoOff || !g_cfgUI.EnhancedLighting)
			return;
		std::string r = renderer;
		for (char &c : r)
			c = (char)tolower((unsigned char)c);
		static const char *soft[] = { "gdi generic", "llvmpipe", "softpipe", "swiftshader", "basic render", "software" };
		for (const char *s : soft)
			if (r.find(s) != std::string::npos)
			{
				SwitchOff((std::string("software renderer (") + renderer + ")").c_str());
				return;
			}
	}

	static void Frame(double ms)
	{
		if (done)
			return;
		if (!g_cfgUI.LightAutoOff || !g_cfgUI.EnhancedLighting)
		{	// switched off by hand (or the check is off) before it finished: nothing to decide this session
			if (!g_cfgUI.EnhancedLighting)
				done = true;
			return;
		}
		if (++frames <= skip)
			return;
		slowRun = ms > stallMs ? slowRun + 1 : 0;
		if (slowRun >= stallRun)
		{
			char why[96];
			snprintf(why, sizeof(why), "the 3D view took %.0f ms a frame", ms);
			SwitchOff(why);
			return;
		}
		total += ms;
		if (frames - skip < count)
			return;
		const double avg = total / count;
		done = true;
		if (avg > avgMs)
		{
			char why[96];
			snprintf(why, sizeof(why), "the 3D view averaged %.0f ms a frame (%.0f fps)", avg, 1000.0 / avg);
			SwitchOff(why);
		}
		else
			Log::PrintColor((std::string("Live Lighting: ") + std::to_string((int)(avg + 0.5)) + " ms a frame, OK\n").c_str(), Log::DimColor);
	}
}

void CameraRenderer_CheckRenderer(const char *renderer)
{
	LightProbe::CheckRenderer(renderer);
}

void CameraRenderer::Draw()
{
	double	start, end;
	const double probeStart = Sys_DoubleTime();
	bool litFrame = false;
	struct gameViewScope { gameViewScope() { g_bGameViewNow = g_bGameView; } ~gameViewScope() { g_bGameViewNow = false; } } gameViewOn;
	struct ghostScope { ghostScope() { GhostFx::camera = true; } ~ghostScope() { GhostFx::camera = false; } } ghostOn;	// only the 3D view animates

	//if (!g_map.brActive.next)
	//	return;	// not valid yet

	if (timing)
		start = Sys_DoubleTime();

	if (!g_bGameViewNow)
		ManipTool::ImgFrame(cv);	// the 3D gizmo's input and drag, before the scene is drawn

	glViewport(0, 0, cv.GetWidth(), cv.GetHeight());
	//glScissor(0, 0, cv.width, cv.height);
	glClearColor(g_colors.camBackground[0],
		g_colors.camBackground[1],
		g_colors.camBackground[2],
		0);
	glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
	GhostFx::stencilRef = 1;

	Models::eye = cv.GetOrigin();	// for the ghosts' rim glow
	GhostFx::eye = cv.GetOrigin();

	// set up viewpoint
	glMatrixMode(GL_PROJECTION);
	glLoadIdentity();

	matProj = cv.GetProjection();
	glLoadMatrixf(&matProj[0][0]);

	DrawMode(g_cfgUI.DrawMode);

	// fog: the map's worldspawn "fog" key (density r g b, as the Quake engines read it),
	// else the Fog Distance preference in the background colour
	const bool fog = g_cfgUI.FogOn && g_cfgUI.DrawMode != CD_WIRE;
	if (fog)
	{
		float col[4] = { g_colors.camBackground[0], g_colors.camBackground[1], g_colors.camBackground[2], 1 };
		float endDist = (float)max(g_cfgUI.FogDist, 64);
		if (g_map.world)
		{
			float dens = 0, r = 0.5f, g = 0.5f, b = 0.5f;
			if (sscanf(g_map.world->GetKeyValue("fog").c_str(), "%f %f %f %f", &dens, &r, &g, &b) >= 1 && dens > 0)
			{
				endDist = 1.0f / min(dens, 1.0f);
				col[0] = r; col[1] = g; col[2] = b;
			}
		}
		glFogi(GL_FOG_MODE, GL_LINEAR);
		glFogf(GL_FOG_START, 0.0f);
		glFogf(GL_FOG_END, endDist);
		glFogfv(GL_FOG_COLOR, col);
		glEnable(GL_FOG);
	}
	else
		glDisable(GL_FOG);

	// sikk---> Camera Grid/Axis/Map Boundary Box
	if (!g_bGameViewNow)
	{
		DrawGrid();
		DrawBoundary();
	}
	// <---sikk

	TexImages::Check();
	Sky::BeginFrame(matProj, cv.GetOrigin(), cv.GetWidth(), cv.GetHeight());
	DrawActive();
	QuickLight::BeginFrame();
	if (g_cfgUI.DrawMode == CD_TEXTURED)
	{	// the compiler's lightmaps (File > Quick Light) cover the faces that haven't been edited since
		QuickLight::DrawPass(&g_map.brActive, cv.GetOrigin());
		QuickLight::DrawPass(&g_brSelectedBrushes, cv.GetOrigin());
	}
	if (g_cfgUI.EnhancedLighting && !(QuickLight::enabled && QuickLight::Loaded()) && g_cfgUI.LightPreview > 0 && g_cfgUI.DrawMode == CD_TEXTURED)	// the light prefs only apply to the Textured mode
	{
		const float black[4] = { 0, 0, 0, 1 };	// the light is added on top: fog adds nothing
		GLfloat fogCol[4];
		if (fog)
		{
			glGetFloatv(GL_FOG_COLOR, fogCol);
			glFogfv(GL_FOG_COLOR, black);
		}
		s_lightPassLights = 0;
		DrawLightPass(&g_map.brActive);
		litFrame = s_lightPassLights > 0;
		// (not while the selection is being dragged: it is drawn moved, and its light would be left at the old spot as a dark ghost)
		bool moving = false;
		for (Tool *t : Tool::stack)
			if (ManipTool *mt = dynamic_cast<ManipTool*>(t))
				moving = moving || mt->IsTranslating();
		if (!moving)
			DrawLightPass(&g_brSelectedBrushes);
		if (fog)
			glFogfv(GL_FOG_COLOR, fogCol);
	}
	if (!g_bGameViewNow)
		DrawFaceGrid(&g_map.brActive);
	if (!DrawTools())
		DrawSelected(&g_brSelectedBrushes, g_colors.selection);
	Sky::EndFrame();
	if (!g_bGameViewNow)
		ManipTool::DrawGizmo3D(cv);
	if (!g_bGameViewNow)
		Pivot::Draw3D(cv);
	SelectTool::DrawFaceDrag();

	glDisable(GL_FOG);	// lines, spheres and helpers stay clear
	glEnable(GL_DEPTH_TEST);
	if (!g_bGameViewNow)
	{	// editor overlays: target lines, lift and push outlines, light radii, group outlines
		DrawPathLines();
		DrawLifts(true);
		DrawTrainPaths();
		DrawMonsterHulls();
		DrawPushArcs();
		DrawArrayGhosts(true);
		Scatter::DrawGhost(true);
		DrawBridgeGhosts(true);
		Terrain::DrawGhost(true);
		Curves::DrawGhost(true);
	}
	DrawLightRadii();	// (hides itself in game view)
	DrawQuickToast();
	if (!g_bGameViewNow)
		DrawGroups();
	BspView::Draw3D();
	if (!g_bGameViewNow)
		PortalView::Draw3D();
	EntGhost_Draw3D();
	Notes::Draw3D();
	if (g_qeglobals.d_nPointfileDisplayList)
		Pointfile_Draw();
	if (!g_bGameViewNow)
	{
		DrawAxis();
		EntityNames_Draw(cv, matProj);
		SizeInfo_Draw(cv, matProj);
		DrawGroupLabels();
	}
#if QE_SHOW_FPS
	CameraRenderer_DrawFps(cv.GetWidth(), cv.GetHeight());
#endif
	ManipTool::ImgRender();	// the 3D gizmo, over everything

	glBindTexture(GL_TEXTURE_2D, 0);
	glFinish();
	if (litFrame)
		LightProbe::Frame((Sys_DoubleTime() - probeStart) * 1000.0);
	if (timing)
	{
		end = Sys_DoubleTime();
		Log::Print(_S("Camera: %d ms\n") << (int)(1000 * (end - start)));
	}
}
// "Lightmaps don't match" note at the bottom of the view, shown for a few seconds once edits make faces stale
void CameraRenderer::DrawQuickToast()
{
	if (g_bGameViewNow || !QuickLight::enabled || !QuickLight::Loaded() || QuickLight::staleFaces <= 0 || !QuickLight::staleSince)
		return;
	if (GetTickCount() - QuickLight::staleSince > 8000)
		return;
	const std::string msg = "Lightmaps don't match the map: press F10 to recompile";
	const int W = cv.GetWidth();
	const float boxH = 22, padX = 10;
	glPushAttrib(GL_ENABLE_BIT | GL_CURRENT_BIT | GL_TRANSFORM_BIT | GL_POLYGON_BIT);
	glDisable(GL_TEXTURE_1D);
	glDisable(GL_TEXTURE_2D);
	glDisable(GL_DEPTH_TEST);
	glDisable(GL_LIGHTING);
	glDisable(GL_BLEND);
	glDisable(GL_FOG);
	glMatrixMode(GL_PROJECTION);
	glPushMatrix();
	glLoadIdentity();
	glOrtho(0, W, 0, cv.GetHeight(), -1, 1);
	glMatrixMode(GL_MODELVIEW);
	glPushMatrix();
	glLoadIdentity();
	glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
	glDisable(GL_CULL_FACE);
	GLfloat end[4];
	glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
	glRasterPos2i(0, 10);
	glCallLists((GLsizei)msg.size(), GL_UNSIGNED_BYTE, msg.c_str());
	glGetFloatv(GL_CURRENT_RASTER_POSITION, end);
	glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
	const float w = end[0] + 2 * padX, x0 = floorf((W - w) * 0.5f), y0 = 28;
	glColor3f(0.12f, 0.33f, 0.68f);
	glBegin(GL_QUADS);
	glVertex2f(x0, y0);
	glVertex2f(x0 + w, y0);
	glVertex2f(x0 + w, y0 + boxH);
	glVertex2f(x0, y0 + boxH);
	glEnd();
	glColor3f(1, 1, 1);
	glRasterPos2f(x0 + padX, y0 + 7);
	glCallLists((GLsizei)msg.size(), GL_UNSIGNED_BYTE, msg.c_str());
	glPopMatrix();
	glMatrixMode(GL_PROJECTION);
	glPopMatrix();
	glPopAttrib();
}
