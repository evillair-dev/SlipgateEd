//==============================
//	Renderer.cpp
//==============================

#include "pre.h"
#include "qe3.h"
#include "Renderer.h"
#include "map.h"
#include "select.h"


Renderer::Renderer() : timing(false)
{
}

Renderer::~Renderer()
{
}

void Renderer::Draw()
{
	glClearColor((float)rand() / RAND_MAX, (float)rand() / RAND_MAX, (float)rand() / RAND_MAX, 1);
	glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
}


/*
==================
Renderer::DrawPathLines

Draws connections between entities.
Called for both camera view and xy view.
TODO: TargetGraphRenderer
==================
*/
void Renderer::DrawPathLines()
{
	if (!g_cfgUI.PathlineMode)
		return;

	TargetGraph::edgeGeo line;
	while (g_map.targetGraph.YieldEdge(line))
	{
		vec3 dir = line.end - line.start;
		vec3 right = CrossProduct(dir, vec3(0, 0, 1));
		float len = VectorNormalize(dir);
		if (VectorNormalize(right) < EQUAL_EPSILON)
			right = vec3(1, 0, 0);
		glColor3fv(&line.color.r);

		glBegin(GL_LINES);
		glVertex3fv(&line.start.x);
		glVertex3fv(&line.end.x);

		int arrows = (int)(len / 256) + 1;
		for (int i = 0; i < arrows; i++)
		{
			vec3 a, b, c;
			float f = len * (i + 0.5f) / arrows;
			b = line.start + f * dir;

			a = b + 5.0f * right - 8.0f * dir;
			glVertex3fv(&a.x);
			glVertex3fv(&b.x);

			c = b - 5.0f * right - 8.0f * dir;
			glVertex3fv(&b.x);
			glVertex3fv(&c.x);

		}
		glEnd();
	}
}

/*
==================
Renderer::DrawLifts

a func_plat is built at the top of its travel: show the column it moves through
and an outline where it waits at the bottom. selected lifts are drawn brighter
==================
*/
void Renderer::DrawLifts(bool fill)
{
	std::vector<Entity*> done;

	glPushAttrib(GL_ENABLE_BIT | GL_CURRENT_BIT | GL_DEPTH_BUFFER_BIT | GL_COLOR_BUFFER_BIT | GL_POLYGON_BIT);
	glDisable(GL_TEXTURE_1D);
	glDisable(GL_TEXTURE_2D);
	glDisable(GL_CULL_FACE);
	glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

	// selected ones first, so a lift with any brush selected counts as selected
	Brush *lists[2] = { &g_brSelectedBrushes, &g_map.brActive };
	for (int l = 0; l < 2; l++)
	{
		for (Brush *br = lists[l]->Next(); br != lists[l]; br = br->Next())
		{
			Entity *e = br->owner;
			if (!e || br->IsFiltered() || e->GetKeyValue("classname") != "func_plat")
				continue;
			if (std::find(done.begin(), done.end(), e) != done.end())
				continue;
			done.push_back(e);

			vec3 mins, maxs;
			ClearBounds(mins, maxs);
			for (Brush *b = e->brushes.ENext(); b != &e->brushes; b = b->ENext())
			{
				mins = glm::min(mins, b->mins);
				maxs = glm::max(maxs, b->maxs);
			}

			// as the game works it out: the "height" key, or its own height less 8
			float travel = e->GetKeyValueFloat("height");
			if (!travel)
				travel = maxs.z - mins.z - 8;
			if (!travel)
				continue;

			// corners 0-3 at one end, 4-7 the same ones at the other
			auto corner = [](const vec3 &lo, const vec3 &hi, int i, float z) {
				return vec3((i == 1 || i == 2) ? hi.x : lo.x, (i >= 2) ? hi.y : lo.y, z);
			};
			const vec3 low(mins.x, mins.y, mins.z - travel);
			const float top = maxs.z, bottom = maxs.z - travel;	// travel of the walking surface

			const float alpha = (l == 0) ? 1.0f : 0.45f;

			if (fill)
			{
				// see-through sides, behind everything solid but hiding nothing
				glDepthMask(GL_FALSE);
				glColor4f(1.0f, 0.55f, 0.1f, 0.18f * alpha);
				glBegin(GL_QUADS);
				for (int i = 0; i < 4; i++)
				{
					const int j = (i + 1) % 4;
					const vec3 a = corner(mins, maxs, i, mins.z), b = corner(mins, maxs, j, mins.z);
					const vec3 c = corner(mins, maxs, j, low.z), d = corner(mins, maxs, i, low.z);
					glVertex3fv(&a.x);
					glVertex3fv(&b.x);
					glVertex3fv(&c.x);
					glVertex3fv(&d.x);
				}
				glEnd();
				glDepthMask(GL_TRUE);
			}

			glColor4f(1.0f, 0.55f, 0.1f, alpha);
			glBegin(GL_LINES);
			for (int i = 0; i < 4; i++)
			{
				const int j = (i + 1) % 4;
				// the platform where it waits at the bottom
				for (float z : { low.z, maxs.z - travel })
				{
					const vec3 a = corner(mins, maxs, i, z), b = corner(mins, maxs, j, z);
					glVertex3fv(&a.x);
					glVertex3fv(&b.x);
				}
				const vec3 up = corner(mins, maxs, i, std::max(top, bottom));
				const vec3 down = corner(mins, maxs, i, std::min(low.z, mins.z));
				glVertex3fv(&up.x);
				glVertex3fv(&down.x);
			}
			glEnd();
		}
	}

	glPopAttrib();
}

void Renderer::GLSelectionColor()
{
	if (GetKeyState(VK_SPACE) < 0 && g_cfgEditor.CloneStyle == CLONE_DRAG)
		glColor4f(g_colors.tool[0],
			g_colors.tool[1],
			g_colors.tool[2],
			1.0f);
	else
		glColor4f(g_colors.selection[0],
			g_colors.selection[1],
			g_colors.selection[2],
			1.0f);
}

void Renderer::GLSelectionColorAlpha(float alpha)
{
	if (GetKeyState(VK_SPACE) < 0 && g_cfgEditor.CloneStyle == CLONE_DRAG)
		glColor4f(g_colors.tool[0],
			g_colors.tool[1],
			g_colors.tool[2],
			alpha);
	else
		glColor4f(g_colors.selection[0],
			g_colors.selection[1],
			g_colors.selection[2],
			alpha);
}

void Renderer::Text(const char *str, int x, int y)
{
	glRasterPos2f(x,y);
	glCallLists(strlen(str), GL_UNSIGNED_BYTE, str);
}

/*
==============
DrawViewLabel
==============
*/
void DrawViewLabel(const char *name, int width, int height, bool lowerRight)
{
	glPushAttrib(GL_ENABLE_BIT | GL_CURRENT_BIT | GL_TRANSFORM_BIT);
	glDisable(GL_TEXTURE_1D);
	glDisable(GL_TEXTURE_2D);
	glDisable(GL_DEPTH_TEST);
	glDisable(GL_LIGHTING);
	glDisable(GL_BLEND);
	glMatrixMode(GL_PROJECTION);
	glPushMatrix();
	glLoadIdentity();
	glOrtho(0, width, 0, height, -1, 1);
	glMatrixMode(GL_MODELVIEW);
	glPushMatrix();
	glLoadIdentity();

	// clear of the grid coordinates along the top and left edges
	glColor3f(1.0f, 1.0f, 1.0f);
	GLsizei len = (GLsizei)strlen(name);
	if (lowerRight)
	{
		// draw once invisibly to measure how far the text moves the raster position
		GLfloat end[4];
		glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
		glRasterPos2i(0, 10);
		glCallLists(len, GL_UNSIGNED_BYTE, name);
		glGetFloatv(GL_CURRENT_RASTER_POSITION, end);
		glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
		glRasterPos2i(width - (int)end[0] - 10, 10);
	}
	else
		glRasterPos2i(40, height - 28);
	glCallLists(len, GL_UNSIGNED_BYTE, name);

	glPopMatrix();
	glMatrixMode(GL_PROJECTION);
	glPopMatrix();
	glPopAttrib();
}
