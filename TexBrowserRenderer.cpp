//==============================
//	TexBrowserRenderer.cpp
//==============================
#include "pre.h"
#include "qe3.h"
#include "TextureGroup.h"
#include "TexBrowserRenderer.h"
#include "TextureView.h"
#include "Theme.h"

static void Color(COLORREF c) { glColor3ub(GetRValue(c), GetGValue(c), GetBValue(c)); }

// docked in the Textures tab the browser has a thin frame. drawn here rather than as a
// Windows border, which is painted apart from the GL picture and lags when the panes move
bool g_texBrowserFrame;

// a renderer is bound to one view for its entire lifetime
TexBrowserRenderer::TexBrowserRenderer(TextureView &view) : tv(view) {}
TexBrowserRenderer::~TexBrowserRenderer() {}


void TexBrowserRenderer::Draw()
{
	char	*name;
	vec3	txavg;
	int		yTop, tvw, tvh;

	txavg = 0.5f * (g_colors.texBackground + g_colors.texText);
	tvw = tv.GetWidth();
	tvh = tv.GetHeight();

	tv.Arrange();

	glClearColor(g_colors.texBackground[0],
		g_colors.texBackground[1],
		g_colors.texBackground[2],
		0);

	int full = tvw + tv.extraWidth;
	glViewport(0, 0, full, tvh);
	glClear(GL_COLOR_BUFFER_BIT);
	glDisable(GL_DEPTH_TEST);
	glMatrixMode(GL_PROJECTION);
	glLoadIdentity();
	glOrtho(0, full, tv.GetScroll() - tvh, tv.GetScroll(), -100, 100);
	glEnable(GL_TEXTURE_2D);

	glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);

	for (auto thumbGroup = tv.layoutGroups.begin(); thumbGroup != tv.layoutGroups.end(); ++thumbGroup)
	{
		// is this wad visible?
		if (thumbGroup->top < tv.GetScroll() - tvh)
			break;

		glLineWidth(1);

	  if (tv.Grouped())
	  {
		// draw the wad header: a bar, a collapse arrow if there's more than one wad, the file name
		float top = thumbGroup->top;
		glDisable(GL_TEXTURE_2D);
		Color(Theme::Panel);
		glRectf(MARGIN_X, top - FONT_HEIGHT - 7, tvw - MARGIN_X, top + 4);

		Color(Theme::Text);
		float textX = MARGIN_X + 6;
		if (tv.layoutGroups.size() > 1)
		{
			float cx = MARGIN_X + 10, cy = top - 6;
			glBegin(GL_TRIANGLES);
			if (thumbGroup->folded)
			{
				glVertex2f(cx - 2, cy + 4);
				glVertex2f(cx - 2, cy - 4);
				glVertex2f(cx + 3, cy);
			}
			else
			{
				glVertex2f(cx - 4, cy + 2);
				glVertex2f(cx, cy - 3);
				glVertex2f(cx + 4, cy + 2);
			}
			glEnd();
			textX += 14;
		}

		const std::string &path = thumbGroup->tg->name;
		size_t slash = path.find_last_of("/\\");
		std::string file = slash == std::string::npos ? path : path.substr(slash + 1);
		glRasterPos2f(textX, top - FONT_HEIGHT);
		glCallLists((GLsizei)file.length(), GL_UNSIGNED_BYTE, file.c_str());
	  }
		glEnable(GL_TEXTURE_2D);

		if (thumbGroup->folded) continue;

		for (auto thumb = thumbGroup->layout.begin(); thumb != thumbGroup->layout.end(); ++thumb)
		{
			// Is this texture visible?
			if (thumbGroup->top + thumb->y < tv.GetScroll() - tvh)
				break;
			if (thumbGroup->top + thumb->y - thumb->h - FONT_HEIGHT > tv.GetScroll())
				continue;

			yTop = thumbGroup->top + thumb->y;

			// if in use, draw a background
			if (thumb->tex->used)
			{
				glColor3fv(&txavg.r);
				glDisable(GL_TEXTURE_2D);

				glBegin(GL_LINE_LOOP);
				glVertex2f(thumb->x - 1, yTop + 1 - FONT_HEIGHT);
				glVertex2f(thumb->x - 1, yTop - thumb->h - 1 - FONT_HEIGHT);	// sikk - Mouse Zoom Texture Window
				glVertex2f(thumb->x + 1 + thumb->w, yTop - thumb->h - 1 - FONT_HEIGHT);	// sikk - Mouse Zoom Texture Window
				glVertex2f(thumb->x + 1 + thumb->w, yTop + 1 - FONT_HEIGHT);		// sikk - Mouse Zoom Texture Window
				glEnd();

				glEnable(GL_TEXTURE_2D);
			}

			// Draw the texture
			glColor3f(1, 1, 1);
			Textures::Frame(thumb->tex, true)->glTex.Bind();
			extern bool g_bFenceAlpha;	// View > Show Alpha Transparency, same cutout as the 3D view
			const bool fence = g_bFenceAlpha && !thumb->tex->name.empty() && thumb->tex->name[0] == '{';
			if (fence)
			{
				glAlphaFunc(GL_GREATER, 0.5f);
				glEnable(GL_ALPHA_TEST);
			}
			glBegin(GL_QUADS);
			glTexCoord2f(0, 0);
			glVertex2f(thumb->x, yTop - FONT_HEIGHT);
			glTexCoord2f(1, 0);
			glVertex2f(thumb->x + thumb->w, yTop - FONT_HEIGHT);	// sikk - Mouse Zoom Texture Window
			glTexCoord2f(1, 1);
			glVertex2f(thumb->x + thumb->w, yTop - FONT_HEIGHT - thumb->h);	// sikk - Mouse Zoom Texture Window
			glTexCoord2f(0, 1);
			glVertex2f(thumb->x, yTop - FONT_HEIGHT - thumb->h);
			glEnd();
			if (fence)
				glDisable(GL_ALPHA_TEST);

			// draw the selection border
			if (g_qeglobals.d_workTexDef.Tex() == thumb->tex)
			{
				glLineWidth(1);	// thin, 2 px out from the thumbnail
				glColor3fv(&g_colors.selection.r);
				glDisable(GL_TEXTURE_2D);

				glBegin(GL_LINE_LOOP);
				glVertex2f(thumb->x - 2, yTop - FONT_HEIGHT + 2);
				glVertex2f(thumb->x - 2, yTop - FONT_HEIGHT - thumb->h - 2);	// sikk - Mouse Zoom Texture Window
				glVertex2f(thumb->x + 2 + thumb->w, yTop - FONT_HEIGHT - thumb->h - 2);	// sikk - Mouse Zoom Texture Window
				glVertex2f(thumb->x + 2 + thumb->w, yTop - FONT_HEIGHT + 2);		// sikk - Mouse Zoom Texture Window
				glEnd();

				glEnable(GL_TEXTURE_2D);
				glLineWidth(1);
			}

			// draw the texture name
			glColor3fv(&g_colors.texText.r);
			glDisable(GL_TEXTURE_2D);

			// don't draw the directory name
			for (name = thumb->tex->name.data(); *name && *name != '/' && *name != '\\'; name++)
				;
			if (!*name)
				name = thumb->tex->name.data();
			else
				name++;

			glRasterPos2f(thumb->x, yTop - FONT_HEIGHT + 2);
			glCallLists(strlen(name), GL_UNSIGNED_BYTE, name);
			glEnable(GL_TEXTURE_2D);
		}
	}

	// filter bar, drawn last so thumbnails scroll underneath it
	float bottom = (float)(tv.GetScroll() - tvh);
	glDisable(GL_TEXTURE_2D);
	Color(Theme::Panel);
	glRectf(0, bottom, (float)full, bottom + TEXBAR_HEIGHT);

	// the buttons and search box on top of it are Windows controls (WndTexture)

	if (g_texBrowserFrame)
	{	// 1 px all round, the color Windows gave the border (the scrollbar sits inside it)
		glMatrixMode(GL_PROJECTION);
		glLoadIdentity();
		glOrtho(0, full, 0, tvh, -100, 100);
		glMatrixMode(GL_MODELVIEW);
		glPushMatrix();
		glLoadIdentity();
		Color(RGB(100, 100, 100));
		glRectf(0, 0, (float)full, 1);
		glRectf(0, (float)tvh - 1, (float)full, (float)tvh);
		glRectf(0, 0, 1, (float)tvh);
		glRectf((float)full - 1, 0, (float)full, (float)tvh);
		glPopMatrix();
		glMatrixMode(GL_PROJECTION);
	}

	// reset the current texture
	glBindTexture(GL_TEXTURE_2D, 0);
	glFinish();
}

