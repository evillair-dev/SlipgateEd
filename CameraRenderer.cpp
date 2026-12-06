//==============================
//	CameraRenderer.cpp
//==============================

#include "pre.h"
#include "qe3.h"
#include "CameraRenderer.h"
#include "CameraView.h"
#include "map.h"
#include "points.h"
#include "select.h"
#include "Tool.h"
#include "SelectTool.h"
#include "winding.h"
#include "Texture.h"
#include "Layers.h"
#include "WndEntity.h"

#include <glm/gtc/matrix_transform.hpp>


// a renderer is bound to one view for its entire lifetime
CameraRenderer::CameraRenderer(CameraView &view) : cv(view) {}
CameraRenderer::~CameraRenderer() {}



/*
==============
CameraRenderer::DrawActive

Display Axis in lower left corner of window and rotate with camera orientation
==============
*/
void CameraRenderer::DrawAxis()
{
	if (!g_cfgUI.ShowAxis)
		return;

	glDisable(GL_DEPTH_TEST);

	glViewport(0, 0, 80, 80);
	glm::mat4 proj = glm::perspective(0.75f, 1.0f, 1.0f, 256.0f);
	proj = RotateMatrix(proj, cv.GetAngles()[0], cv.GetAngles()[1]);
	proj = glm::translate(proj, cv.GetViewDir() * 64.0f);
	glLoadMatrixf(&proj[0][0]);

	glLineWidth(3.0);
	glColor3f(1.0, 0.0, 0.0);
	glBegin(GL_LINES);
	glVertex3f(0, 0, 0);
	glVertex3f(16, 0, 0);
	glEnd();

	glColor3f(0.0, 1.0, 0.0);
	glBegin(GL_LINES);
	glVertex3f(0, 0, 0);
	glVertex3f(0, 16, 0);
	glEnd();

	glColor3f(0.0f, 0.3f, 1.0f);
	glBegin(GL_LINES);
	glVertex3f(0, 0, 0);
	glVertex3f(0, 0, 16);
	glEnd();

	glLineWidth(1);

	// draw an indicator on the axis showing which two axes are mapped to the view plane
	vec3 vaxis = cv.GetPlanarUp() + cv.GetPlanarRight();
	if (vaxis[0] == 0)
	{
		// y and z
		glColor3f(0.0f, 0.3f, 1.0f);
		glBegin(GL_LINES);
		glVertex3f(0, 0, 8);
		glVertex3f(0, 8, 8);
		glEnd();

		glColor3f(0.0, 1.0, 0.0);
		glBegin(GL_LINES);
		glVertex3f(0, 8, 0);
		glVertex3f(0, 8, 8);
		glEnd();
	}
	else if (vaxis[1] == 0)
	{
		// x and z
		glColor3f(0.0f, 0.3f, 1.0f);
		glBegin(GL_LINES);
		glVertex3f(0, 0, 8);
		glVertex3f(8, 0, 8);
		glEnd();

		glColor3f(1.0, 0.0, 0.0);
		glBegin(GL_LINES);
		glVertex3f(8, 0, 0);
		glVertex3f(8, 0, 8);
		glEnd();
	}
	else
	{
		// x and y
		glColor3f(0.0, 1.0, 0.0);
		glBegin(GL_LINES);
		glVertex3f(0, 8, 0);
		glVertex3f(8, 8, 0);
		glEnd();

		glColor3f(1.0, 0.0, 0.0);
		glBegin(GL_LINES);
		glVertex3f(8, 0, 0);
		glVertex3f(8, 8, 0);
		glEnd();
	}

	glEnable(GL_DEPTH_TEST);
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
			if (w.Count() < 3 || (g_cfgUI.ViewFilter & f->texdef.Tex()->showflags & BFL_SKIP))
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
		if (brush->showFlags & BFL_TRANS)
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
CameraRenderer::DrawLightRadii

a wire sphere around each light, as far as its light reaches (the "light"
key, 300 if unset, divided by "wait" like the 2D circles), in its _color.
selected lights always; all lights with View > Show Light Radius. parts
behind walls are drawn faint
==============
*/
void CameraRenderer::DrawLightRadii()
{
	struct light_t { vec3 org, color; float radius; bool sel; };
	std::vector<light_t> lights;

	Brush *lists[2] = { &g_brSelectedBrushes, &g_map.brActive };
	for (int l = 0; l < 2; l++)
	{
		if (l == 1 && !g_cfgUI.ShowLightRadius)
			break;
		for (Brush *br = lists[l]->Next(); br != lists[l]; br = br->Next())
		{
			Entity *e = br->owner;
			if (!e || !e->IsPoint() || !(e->eclass->showFlags & EFL_LIGHT) || br->IsFiltered())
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
			lt.sel = (l == 0);
			lights.push_back(lt);
		}
	}
	if (lights.empty())
		return;

	vec3 right = cv.GetViewRight(), up = cv.GetViewUp();
	const int segs = 64;
	const float step = 2 * (float)Q_PI / segs;

	glPushAttrib(GL_ENABLE_BIT | GL_CURRENT_BIT | GL_COLOR_BUFFER_BIT | GL_LINE_BIT | GL_DEPTH_BUFFER_BIT);
	glDisable(GL_TEXTURE_1D);
	glDisable(GL_TEXTURE_2D);
	glDisable(GL_LINE_STIPPLE);
	glDisable(GL_CULL_FACE);
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	glEnable(GL_DEPTH_TEST);
	glDepthMask(GL_FALSE);

	// pass 0: the parts hidden behind something, faint. pass 1: the visible parts
	for (int pass = 0; pass < 2; pass++)
	{
		glDepthFunc(pass ? GL_LEQUAL : GL_GREATER);
		for (const light_t &lt : lights)
		{
			float alpha = (lt.sel ? 0.9f : 0.45f) * (pass ? 1.0f : 0.3f);
			glColor4f(lt.color.x, lt.color.y, lt.color.z, alpha);
			glLineWidth(lt.sel && pass ? 2.0f : 1.0f);

			// three rings around the axes
			for (int axis = 0; axis < 3; axis++)
			{
				glBegin(GL_LINE_LOOP);
				for (int i = 0; i < segs; i++)
				{
					float a = i * step, c = cosf(a) * lt.radius, s = sinf(a) * lt.radius;
					vec3 p = lt.org;
					if (axis == 0)		{ p.x += c; p.y += s; }
					else if (axis == 1)	{ p.x += c; p.z += s; }
					else				{ p.y += c; p.z += s; }
					glVertex3fv(&p.x);
				}
				glEnd();
			}

			// outline facing the camera, so it reads as a ball from any side
			glBegin(GL_LINE_LOOP);
			for (int i = 0; i < segs; i++)
			{
				float a = i * step;
				vec3 p = lt.org + right * (cosf(a) * lt.radius) + up * (sinf(a) * lt.radius);
				glVertex3fv(&p.x);
			}
			glEnd();
		}
	}

	glDepthFunc(GL_LEQUAL);
	glPopAttrib();
}

bool g_bShowFaceGrid = true;	// Window > Show Grid on Faces

/*
==============
CameraRenderer::DrawFaceGrid

grid lines lying on the faces: every grid step, stronger every 8 steps. light lines
on dark faces and dark lines on light ones. the faces are drawn with a polygon
offset, so the lines can sit exactly on them
==============
*/
void CameraRenderer::DrawFaceGrid(Brush *pList)
{
	if (!g_bShowFaceGrid || g_cfgUI.DrawMode == CD_WIRE)
		return;

	const vec3 eye = cv.GetOrigin();
	const int step = g_qeglobals.d_nGridSize;
	// pixels covered by one unit at a distance of one unit (matches the view's fov)
	const float focal = cv.GetHeight() * 0.5f / tan(cv.VerticalFov() * 0.5f);

	glPushAttrib(GL_ENABLE_BIT | GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_CURRENT_BIT | GL_LINE_BIT);
	glDisable(GL_TEXTURE_2D);
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	glDepthMask(GL_FALSE);
	glShadeModel(GL_SMOOTH);	// lines fade with distance
	glLineWidth(1);
	glBegin(GL_LINES);

	for (Brush *brush = pList->Next(); brush != pList; brush = brush->Next())
	{
		if (brush->IsFiltered() || brush->owner->IsPoint() || cv.CullBrush(brush))
			continue;

		for (Face *face = brush->faces; face; face = face->fnext)
		{
			Winding &w = face->GetWinding();
			const int count = w.Count();
			if (!count || (g_cfgUI.ViewFilter & face->texdef.Tex()->showflags & BFL_SKIP))
				continue;

			const vec3 normal = face->plane.normal;
			if (glm::dot(normal, eye - w[0]->point) <= 0)
				continue;	// facing away

			// how bright is the face as drawn?
			vec3 col = face->d_color;
			if (g_cfgUI.DrawMode == CD_TEXTURED)
				col *= face->texdef.Tex()->color;	// the texture's average color
			const float ink = (col.r * 0.299f + col.g * 0.587f + col.b * 0.114f) > 0.27f ? 0.0f : 1.0f;

			// the axis the face points along; the grid runs along the other two
			int k = 0;
			if (fabs(normal[1]) > fabs(normal[k])) k = 1;
			if (fabs(normal[2]) > fabs(normal[k])) k = 2;

			for (int d = 1; d <= 2; d++)
			{
				const int u = (k + d) % 3;			// lines of constant u...
				const int v = (k + 3 - d) % 3;		// ...running along v

				float lo = w[0]->point[u], hi = lo;
				for (int i = 1; i < count; i++)
				{
					lo = std::min(lo, (float)w[i]->point[u]);
					hi = std::max(hi, (float)w[i]->point[u]);
				}

				for (int c = (int)ceil(lo / step) * step; c <= hi; c += step)
				{
					const bool major = (c % (step * 8)) == 0;

					// where the line crosses the outline
					vec3 a, b;
					bool found = false;
					for (int i = 0; i < count; i++)
					{
						const vec3 p = w[i]->point, q = w[(i + 1) % count]->point;
						if ((p[u] - c) * (q[u] - c) > 0 || p[u] == q[u])
							continue;
						const vec3 x = p + (q - p) * ((c - p[u]) / (q[u] - p[u]));
						if (!found) { a = b = x; found = true; }
						else if (x[v] < a[v]) a = x;
						else if (x[v] > b[v]) b = x;
					}
					if (!found || a == b)
						continue;

					// thin out lines that would crowd together on screen
					const float spacing = focal * step * (major ? 8 : 1);
					const float strength = major ? 0.32f : 0.18f;
					auto alpha = [&](const vec3 &p) {
						const float pixels = spacing / std::max(glm::length(p - eye), 1.0f);
						return strength * glm::clamp((pixels - 4.0f) / 6.0f, 0.0f, 1.0f);
					};

					// drawn a hair toward the eye, so the face doesn't hide them. (moving
					// the faces back instead lets hidden ones bleed through at edges)
					auto nudge = [&](const vec3 &p) { return p + (eye - p) * 0.002f; };

					// long lines are cut up so the fade follows the distance
					const int pieces = glm::clamp((int)(glm::length(b - a) / 128.0f) + 1, 1, 64);
					vec3 from = a;
					float fromAlpha = alpha(a);
					for (int i = 1; i <= pieces; i++)
					{
						const vec3 to = a + (b - a) * ((float)i / pieces);
						const float toAlpha = alpha(to);
						if (fromAlpha > 0 || toAlpha > 0)
						{
							glColor4f(ink, ink, ink, fromAlpha);
							const vec3 p0 = nudge(from), p1 = nudge(to);
							glVertex3f(p0.x, p0.y, p0.z);
							glColor4f(ink, ink, ink, toAlpha);
							glVertex3f(p1.x, p1.y, p1.z);
						}
						from = to;
						fromAlpha = toAlpha;
					}
				}
			}
		}
	}

	glEnd();
	glPopAttrib();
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

	// draw brushes first normally
	for (brush = pList->Next(); brush != pList; brush = brush->Next())
		brush->Draw();

	// redraw tint on top
	glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
	glEnable(GL_BLEND);

	// lunaran: brighten & clarify selection tint, use selection color preference
	//glColor4f(selColor[0], selColor[1], selColor[2], 0.3f);
	GLSelectionColorAlpha(0.3f);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE);
	glDisable(GL_TEXTURE_2D);

	// fully selected brushes, then loose faces
	for (brush = pList->Next(); brush != pList; brush = brush->Next())
		for (face = brush->faces; face; face = face->fnext)
			face->Draw();

	for (auto fIt = Selection::faces.begin(); fIt != Selection::faces.end(); ++fIt)
		(*fIt)->Draw();

	glDisable(GL_BLEND);
	glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
	DrawFaceGrid(pList);

	// non-zbuffered outline
	glDisable(GL_DEPTH_TEST);
	glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
	glColor3f(1, 1, 1);

	for (brush = pList->Next(); brush != pList; brush = brush->Next())
		for (face = brush->faces; face; face = face->fnext)
			face->Draw();

	glEnable(GL_DEPTH_TEST);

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

void CameraRenderer::DrawMode(int mode)
{
	switch (mode)
	{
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

/*
==============
CameraRenderer::Draw
==============
*/
void CameraRenderer::Draw()
{
	double	start, end;

	//if (!g_map.brActive.next)
	//	return;	// not valid yet

	if (timing)
		start = Sys_DoubleTime();

	glViewport(0, 0, cv.GetWidth(), cv.GetHeight());
	//glScissor(0, 0, cv.width, cv.height);
	glClearColor(g_colors.camBackground[0],
		g_colors.camBackground[1],
		g_colors.camBackground[2],
		0);
	glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

	// set up viewpoint
	glMatrixMode(GL_PROJECTION);
	glLoadIdentity();

	matProj = cv.GetProjection();
	glLoadMatrixf(&matProj[0][0]);

	DrawMode(g_cfgUI.DrawMode);

	// sikk---> Camera Grid/Axis/Map Boundary Box
	DrawGrid();
	DrawBoundary();
	// <---sikk

	DrawActive();
	DrawFaceGrid(&g_map.brActive);
	if (!DrawTools())
		DrawSelected(&g_brSelectedBrushes, g_colors.selection);
	SelectTool::DrawFaceDrag();

	glEnable(GL_DEPTH_TEST);
	DrawPathLines();
	DrawLifts(true);
	DrawPushArcs();
	DrawLightRadii();
	EntGhost_Draw3D();
	if (g_qeglobals.d_nPointfileDisplayList)
		Pointfile_Draw();
	DrawAxis();

	glBindTexture(GL_TEXTURE_2D, 0);
	glFinish();
	if (timing)
	{
		end = Sys_DoubleTime();
		Log::Print(_S("Camera: %d ms\n") << (int)(1000 * (end - start)));
	}
}