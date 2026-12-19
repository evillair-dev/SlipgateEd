//==============================
//	Notes.cpp
//==============================
// the text comes from a glyph atlas: the printable ASCII characters drawn once with GDI into a
// bitmap (white glyph, dark outline), uploaded as one texture and drawn as a quad per character

#include "pre.h"
#include "qe3.h"
#include "map.h"
#include "brush.h"
#include "entity.h"
#include "entclass.h"
#include "cfgvars.h"
#include "Layers.h"
#include "select.h"
#include "Notes.h"
#include <cmath>
#include <vector>
#include <string>

const char *Notes::ClassName = "editor_text";

const char *Notes::FgdText =
	"@PointClass size(-8 -8 -8, 8 8 8) color(255 220 60) = editor_text : \"Note\\n\\nText shown in the 3D view, for ideas and todos. Left out of the compiled map. Hide with View > Toggle > Show Notes. Use backslash-n for a new line; angle sets the way it faces.\"\n"
	"[\n"
	"\tmessage(string) : \"Entity Message\" : \"Note\" : \"The text. Use backslash-n for a new line\"\n"
	"\ttextsize(integer) : \"Text Size\" : 10 : \"Height of a line of text in units (x2)\"\n"
	"\tspacing(integer) : \"Letter Spacing\" : 8 : \"Extra space between letters, percent of the line height\"\n"
	"\toutline(integer) : \"Outline Thickness\" : 3 : \"0 (none) to 3\"\n"
	"\tangle(integer) : \"Angle\" : 0 : \"Direction the note faces, degrees\"\n"
	"\tcolor(string) : \"Color\" : \"255 255 255\" : \"Text colour, red green blue 0-255\"\n"
	"]\n";

bool Notes::IsNote(const Entity *e)
{
	return e && e->eclass && e->eclass->name == ClassName;
}

namespace
{
	inline void Vtx(const vec3 &v) { glVertex3f(v.x, v.y, v.z); }
	const int CELL_W = 40, CELL_H = 48, COLS = 16, ROWS = 6;	// 96 cells for ASCII 32..127
	const int ATLAS_W = CELL_W * COLS, ATLAS_H = CELL_H * ROWS;
	const int PAD = 4;		// room around a glyph for its outline
	const int FONT_PX = 30;

	const int MAX_OUTLINE = 3;
	GLuint atlasTex[MAX_OUTLINE + 1] = {};	// one atlas per outline thickness, made when first used
	HGLRC atlasCtx[MAX_OUTLINE + 1] = {};
	float advance[96];		// in atlas pixels

	void BuildAtlas(int R)
	{
		// white glyphs on black, grey levels = coverage
		BITMAPINFO bi = {};
		bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
		bi.bmiHeader.biWidth = ATLAS_W;
		bi.bmiHeader.biHeight = -ATLAS_H;
		bi.bmiHeader.biPlanes = 1;
		bi.bmiHeader.biBitCount = 32;
		bi.bmiHeader.biCompression = BI_RGB;
		void *bits = nullptr;
		HDC dc = CreateCompatibleDC(nullptr);
		HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
		HGDIOBJ oldBmp = SelectObject(dc, bmp);
		memset(bits, 0, ATLAS_W * ATLAS_H * 4);
		HFONT font = CreateFontA(-FONT_PX, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, ANSI_CHARSET, OUT_TT_PRECIS,
			CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, FIXED_PITCH | FF_MODERN, "Consolas");
		HGDIOBJ oldFont = SelectObject(dc, font);
		SetBkMode(dc, TRANSPARENT);
		SetTextColor(dc, RGB(255, 255, 255));
		for (int i = 0; i < 96; i++)
		{
			char ch = (char)(32 + i);
			SIZE sz = {};
			GetTextExtentPoint32A(dc, &ch, 1, &sz);
			advance[i] = (float)sz.cx;
			int cx = (i % COLS) * CELL_W, cy = (i / COLS) * CELL_H;
			RECT r = { cx + PAD, cy + PAD, cx + CELL_W, cy + CELL_H };
			DrawTextA(dc, &ch, 1, &r, DT_LEFT | DT_TOP | DT_NOPREFIX | DT_SINGLELINE);
		}
		GdiFlush();
		SelectObject(dc, oldFont);
		DeleteObject(font);

		const unsigned char *src = (const unsigned char *)bits;
		std::vector<unsigned char> out(ATLAS_W * ATLAS_H * 4);
		for (int y = 0; y < ATLAS_H; y++)
			for (int x = 0; x < ATLAS_W; x++)
			{
				int fill = src[(y * ATLAS_W + x) * 4 + 1];
				int dil = fill;
				for (int dy = -R; dy <= R; dy++)
					for (int dx = -R; dx <= R; dx++)
					{
						if (dx * dx + dy * dy > R * R + 1)
							continue;
						int xx = x + dx, yy = y + dy;
						if (xx < 0 || yy < 0 || xx >= ATLAS_W || yy >= ATLAS_H)
							continue;
						int v = src[(yy * ATLAS_W + xx) * 4 + 1];
						if (v > dil)
							dil = v;
					}
				unsigned char *o = &out[(y * ATLAS_W + x) * 4];
				unsigned char lum = dil ? (unsigned char)(fill * 255 / dil) : 0;	// white inside, dark in the outline
				o[0] = o[1] = o[2] = lum;
				o[3] = (unsigned char)dil;
			}
		SelectObject(dc, oldBmp);
		DeleteObject(bmp);
		DeleteDC(dc);

		glGenTextures(1, &atlasTex[R]);
		glBindTexture(GL_TEXTURE_2D, atlasTex[R]);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP);
		glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, ATLAS_W, ATLAS_H, 0, GL_RGBA, GL_UNSIGNED_BYTE, out.data());
		atlasCtx[R] = wglGetCurrentContext();
	}

	std::vector<std::string> Lines(const std::string &msg)
	{
		std::vector<std::string> lines(1);
		for (size_t i = 0; i < msg.size(); i++)
		{
			char c = msg[i];
			if (c == '\\' && i + 1 < msg.size() && msg[i + 1] == 'n')
			{
				lines.emplace_back();
				i++;
			}
			else if (c == '\n')
				lines.emplace_back();
			else if (c == '\r')
				continue;
			else
				lines.back() += (c >= 32 && c < 127) ? c : '?';
		}
		return lines;
	}

	float LineWidth(const std::string &s)
	{
		float w = 0;
		for (char c : s)
			w += advance[c - 32];
		return w;
	}
}

void Notes::Draw3D()
{
	bool any = false;
	for (Entity *e = g_map.entities.Next(); e != &g_map.entities; e = e->Next())
		if (IsNote(e)) { any = true; break; }
	if (!any || !g_cfgUI.ShowNotes || g_bGameViewNow)
		return;
	if (!atlasCtx[MAX_OUTLINE] || atlasCtx[MAX_OUTLINE] != wglGetCurrentContext())
	{	// (first use, or the GL context changed: every atlas is stale)
		for (int i = 0; i <= MAX_OUTLINE; i++)
		{
			atlasTex[i] = 0;
			atlasCtx[i] = nullptr;
		}
		BuildAtlas(MAX_OUTLINE);	// also fills the glyph widths
	}

	glPushAttrib(GL_ENABLE_BIT | GL_CURRENT_BIT | GL_COLOR_BUFFER_BIT | GL_LINE_BIT | GL_DEPTH_BUFFER_BIT | GL_POLYGON_BIT | GL_TEXTURE_BIT);
	glDisable(GL_CULL_FACE);
	glDisable(GL_LIGHTING);
	glDisable(GL_FOG);
	glEnable(GL_DEPTH_TEST);
	glDepthFunc(GL_LEQUAL);
	glDepthMask(GL_FALSE);
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);

	for (Entity *e = g_map.entities.Next(); e != &g_map.entities; e = e->Next())
	{
		if (!IsNote(e) || e->IsFiltered())
			continue;
		if (Layers::IsHidden(Layers::EntityLayer(e)))
			continue;
		Brush *kb = e->brushes.ENext();
		if (kb && kb != &e->brushes && kb->IsHidden())
			continue;

		{	// the marker: an upside-down pyramid, point down at the origin, its base the size of the box top
			const vec3 mn = e->eclass->mins, mx = e->eclass->maxs;
			const vec3 o = e->GetOrigin();
			const vec3 apex = o + vec3((mn.x + mx.x) * 0.5f, (mn.y + mx.y) * 0.5f, mn.z);
			const vec3 c[4] = { o + vec3(mn.x, mn.y, mx.z), o + vec3(mx.x, mn.y, mx.z), o + vec3(mx.x, mx.y, mx.z), o + vec3(mn.x, mx.y, mx.z) };
			const bool sel = kb && Selection::IsBrushSelected(kb);
			vec3 pc = e->eclass->color;
			if (sel)
				pc = glm::mix(pc, vec3(1.0f), 0.5f);
			glDisable(GL_TEXTURE_2D);
			glEnable(GL_CULL_FACE);
			glCullFace(GL_BACK);
			glFrontFace(GL_CCW);
			glDepthMask(GL_TRUE);
			glDisable(GL_BLEND);
			const float shade[5] = { 0.55f, 0.8f, 0.65f, 0.9f, 1.0f };
			glBegin(GL_TRIANGLES);
			for (int i = 0; i < 4; i++)
			{
				glColor3f(pc.r * shade[i], pc.g * shade[i], pc.b * shade[i]);
				Vtx(apex);
				Vtx(c[(i + 1) % 4]);
				Vtx(c[i]);
			}
			glEnd();
			glColor3f(pc.r * shade[4], pc.g * shade[4], pc.b * shade[4]);
			glBegin(GL_QUADS);
			Vtx(c[0]); Vtx(c[1]); Vtx(c[2]); Vtx(c[3]);
			glEnd();
			glDisable(GL_CULL_FACE);
			glDepthMask(GL_FALSE);
			glEnable(GL_BLEND);
		}

		const std::vector<std::string> lines = Lines(e->GetKeyValue("message"));
		float size = e->GetKeyValueFloat("textsize");
		if (size <= 0)
			size = 10;
		int outline = e->GetEPair("outline") ? e->GetKeyValueInt("outline") : MAX_OUTLINE;
		outline = std::max(0, std::min(MAX_OUTLINE, outline));
		if (atlasCtx[outline] != wglGetCurrentContext())
			BuildAtlas(outline);
		const float spacing = (e->GetEPair("spacing") ? e->GetKeyValueFloat("spacing") : 8.0f) * 0.01f * size * 2.0f;	// % of a line
		const float lineH = size * 2.0f;				// world units per line
		const float k = lineH / (float)FONT_PX;		// world units per atlas pixel
		float wpx = 0;
		for (const std::string &l : lines)
			wpx = std::max(wpx, LineWidth(l) * k + spacing * (float)std::max<int>((int)l.size() - 1, 0));
		const float w = wpx, h = lineH * (float)lines.size();

		vec3 col(1.0f);
		{
			float r, g, b;
			if (sscanf(e->GetKeyValue("color").c_str(), "%f %f %f", &r, &g, &b) == 3)
				col = vec3(r, g, b) / (std::max(std::max(r, g), std::max(b, 1.0f)) > 1.0f ? 255.0f : 1.0f);
		}

		const float a = e->GetKeyValueFloat("angle") * (float)Q_PI / 180.0f;
		const vec3 n(cosf(a), sinf(a), 0.0f);
		const vec3 org = e->GetOrigin() + vec3(0, 0, e->eclass->maxs.z + size * 0.7f + h * 0.5f);	// the plane floats above the box

		for (int side = 1; side >= -1; side -= 2)
		{
			const vec3 nn = n * (float)side;
			const vec3 right(-nn.y, nn.x, 0.0f);
			const vec3 up(0, 0, 1);
			const vec3 base = org + nn * 0.2f;

			// frame
			glDisable(GL_TEXTURE_2D);
			glColor4f(1.0f, 0.92f, 0.1f, 1.0f);
			glLineWidth(1.0f);
			const float px = w * 0.5f + size * 0.4f, py = h * 0.5f + size * 0.3f;
			glBegin(GL_LINE_LOOP);
			Vtx(base + right * -px + up * -py);
			Vtx(base + right * px + up * -py);
			Vtx(base + right * px + up * py);
			Vtx(base + right * -px + up * py);
			glEnd();

			// text
			glEnable(GL_CULL_FACE);	// each side only shows from its own side (the other would read mirrored)
			glCullFace(GL_FRONT);	// the quads wind clockwise as seen from their readable side
			glFrontFace(GL_CCW);
			glEnable(GL_TEXTURE_2D);
			glBindTexture(GL_TEXTURE_2D, atlasTex[outline]);
			glColor4f(col.r, col.g, col.b, 1.0f);
			glBegin(GL_QUADS);
			for (size_t li = 0; li < lines.size(); li++)
			{
				const std::string &l = lines[li];
				float x = -(LineWidth(l) * k + spacing * (float)std::max<int>((int)l.size() - 1, 0)) * 0.5f;
				const float top = h * 0.5f - lineH * (float)li;
				for (char c : l)
				{
					const int idx = c - 32;
					if (c != ' ')
					{
						const float u0 = (float)((idx % COLS) * CELL_W) / ATLAS_W, u1 = u0 + (float)CELL_W / ATLAS_W;
						const float v0 = (float)((idx / COLS) * CELL_H) / ATLAS_H, v1 = v0 + (float)CELL_H / ATLAS_H;
						const float x0 = x - PAD * k, x1 = x + (CELL_W - PAD) * k;
						const float y0 = top + PAD * k, y1 = top - (CELL_H - PAD) * k;
						glTexCoord2f(u0, v0); Vtx(base + right * x0 + up * y0);
						glTexCoord2f(u1, v0); Vtx(base + right * x1 + up * y0);
						glTexCoord2f(u1, v1); Vtx(base + right * x1 + up * y1);
						glTexCoord2f(u0, v1); Vtx(base + right * x0 + up * y1);
					}
					x += advance[idx] * k + spacing;
				}
			}
			glEnd();
		}
	}
	glPopAttrib();
	glBindTexture(GL_TEXTURE_2D, 0);
}
