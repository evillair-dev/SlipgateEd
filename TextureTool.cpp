//==============================
//	TextureTool.cpp
//==============================

#include "pre.h"
#include "qe3.h"
#include "TextureTool.h"
#include "select.h"
#include "Command.h"
#include "CmdCompound.h"
#include "CmdTextureApply.h"
#include "CmdTextureFit.h"
#include "CmdTextureMod.h"
#include "CmdSetKeyvalue.h"
#include "CameraView.h"
#include "TextureView.h"
#include "WndTexture.h"
#include "texdef.h"
#include "surface.h"
#include "map.h"
#include "Theme.h"
#include "WndCamera.h"
#include "win_dlg.h"
#include "WndFiles.h"
#include "WindowGL.h"
#include "TextureGroup.h"
#include "strlib.h"

TextureTool* g_texTool;

TextureTool::TextureTool() : 
	lastTexMod(nullptr), lastWrap(nullptr), lastWrap2(nullptr), cmdCmp(nullptr),
	hwndReplaceDlg(NULL), sampleState(TTSS_NONE),
	Tool("Texturing", false)	// always on (not modal)
{
	g_texTool = this;
}

TextureTool::~TextureTool()
{
	g_texTool = nullptr;
}

// ----------------------------------------------------------------


bool TextureTool::Input3D(UINT uMsg, WPARAM wParam, LPARAM lParam, CameraView &v, WndCamera &vWnd)
{
	vec3 ray;
	trace_t t;
	int x, y;

	if (sampleState && hwndReplaceDlg)
	{
		if (uMsg == WM_MBUTTONDOWN || uMsg == WM_LBUTTONDOWN)
		{
			vWnd.GetMsgXY(lParam, x, y);
			v.PointToRay(x, y, ray);
			t = Selection::TestRay(v.GetOrigin(), ray, SF_NOFIXEDSIZE | SF_CAMERA);
			if (!t.brush)
				return false;

			if (sampleState == TTSS_FIND)
				SendDlgItemMessage(hwndReplaceDlg, IDC_COMBO_TEXFIND, WM_SETTEXT, 0, (LPARAM)t.face->texdef.Name().data());
			else if (sampleState == TTSS_REPLACE)
				SendDlgItemMessage(hwndReplaceDlg, IDC_COMBO_TEXREPLACE, WM_SETTEXT, 0, (LPARAM)t.face->texdef.Name().data());

			//Crosshair(false);
			hot = false;
			sampleState = TTSS_NONE;
		}
		return true;
	}

	switch (uMsg)
	{
	case WM_MBUTTONDOWN:
		{
			//hot = true;
			//SetCapture(vWnd.w_hwnd);
			vWnd.GetMsgXY(lParam, x, y);
			v.PointToRay(x, y, ray);
			t = Selection::TestRay(v.GetOrigin(), ray, SF_NOFIXEDSIZE | SF_CAMERA);
			if (!t.brush)
				return true;

			if (AltDown())
			{
				hot = true;
				SetCapture(vWnd.wHwnd);
				lastWrap2 = lastWrap;
				lastWrap = t.face;
			}
			else
			{
				CmdTextureApply *cmdTA = new CmdTextureApply();
				if (wParam & MK_CONTROL && wParam & MK_SHIFT)
				{
					// ctrl shift mmb = apply texture and alignment to hit face
					cmdTA->UseFace(t.face);
					cmdTA->Apply(g_qeglobals.d_workTexDef);
				}
				else if (wParam & MK_SHIFT)
				{
					// shift mmb = apply texture to hit face, not alignment
					cmdTA->UseFace(t.face);
					cmdTA->Apply(g_qeglobals.d_workTexDef, SFI_ALL - SFI_NAME);
				}
				else if (wParam & MK_CONTROL)
				{
					// ctrl mmb = apply texture and alignment to entire hit brush
					cmdTA->UseBrush(t.brush);
					cmdTA->Apply(g_qeglobals.d_workTexDef);
				}
				else
				{
					// mmb = sample hit face, apply texture and alignment to to selection
					QE_UpdateWorkzone(t.brush);
					g_vTexture.ChooseTexture(&t.face->texdef);
					if (Selection::NumFaces())
						cmdTA->UseFaces(Selection::faces);
					else if (Selection::HasBrushes())
						cmdTA->UseBrushes(&g_brSelectedBrushes);

					cmdTA->Apply(g_qeglobals.d_workTexDef);
				}
				g_cmdQueue.Complete(cmdTA);
			}
			return true;
		}
		return false;

	case WM_MOUSEMOVE:
		if (!hot)
			return false;
		vWnd.GetMsgXY(lParam, x, y);
		v.PointToRay(x, y, ray);
		t = Selection::TestRay(v.GetOrigin(), ray, SF_NOFIXEDSIZE | SF_CAMERA);
		if (!t.brush)
			return false;
		if (!lastWrap)
			return false;
		if (t.face != lastWrap)
		{
			if (t.face != lastWrap2)	// don't wrap back to where we just wrapped from
			{
				if (!cmdCmp)
					cmdCmp = new CmdCompound("Wrap Texture");
				TexDef td = lastWrap->texdef;
				Surface::WrapProjection(lastWrap, t.face, td);
				CmdTextureApply *cmdTA = new CmdTextureApply();
				cmdTA->UseFace(t.face);
				cmdTA->Apply(td);
				cmdCmp->Complete(cmdTA);
				WndMain_UpdateWindows(W_CAMERA);
			}
			lastWrap2 = lastWrap;
			lastWrap = t.face;
			return true;
		}
		return false;

	case WM_MBUTTONUP:
		if (!hot) return false;
		hot = false;
		lastWrap = nullptr;
		lastWrap2 = nullptr;
		if (cmdCmp)
		{
			g_cmdQueue.Complete(cmdCmp);
			cmdCmp = nullptr;
		}
		if (!(wParam & (MK_LBUTTON | MK_RBUTTON | MK_MBUTTON)))
			ReleaseCapture();
		return true;

	}
	return false;
}

bool TextureTool::InputTex(UINT uMsg, WPARAM wParam, LPARAM lParam, TextureView &v, WndTexture &vWnd)
{
	int xPos, yPos, fwKeys;
	fwKeys = wParam;
	xPos = (short)LOWORD(lParam);  // horizontal position of cursor 
	yPos = (short)HIWORD(lParam);  // vertical position of cursor 

	switch (uMsg)
	{
	case WM_LBUTTONDOWN:
	case WM_MBUTTONDOWN:
		{
			TexDef texdef;
			Texture* tw = v.TexAtCursorPos(xPos, yPos);

			if (!tw) return false;

			// are we currently sampling for the F&R dialog?
			if (tw && sampleState && hwndReplaceDlg)
			{
				if (sampleState == TTSS_FIND)
				{
					SendDlgItemMessage(hwndReplaceDlg, IDC_COMBO_TEXFIND, WM_SETTEXT, 0, (LPARAM)tw->name.data());
				}
				else if (sampleState == TTSS_REPLACE)
				{
					SendDlgItemMessage(hwndReplaceDlg, IDC_COMBO_TEXREPLACE, WM_SETTEXT, 0, (LPARAM)tw->name.data());
				}
				//Crosshair(false); // only works in MOUSEMOVE messages
				hot = false;
				sampleState = TTSS_NONE;
				return true;
			}

			texdef.Set(tw);
			v.ChooseTexture(&texdef);
			if (uMsg == WM_MBUTTONDOWN)
				Surface::SetTexdef(texdef, SFI_ALL - SFI_NAME);
			else
				Surface::SetTexdef(texdef, 0);
			return true;
		}
		return false;
	}

	return false;
}

bool TextureTool::Input(UINT uMsg, WPARAM wParam, LPARAM lParam)
{
	if (uMsg == WM_COMMAND)
	{
		switch (LOWORD(wParam))
		{
		case ID_TEXTURES_HIDEUNUSED:
			//Textures::RefreshUsedStatus();
			g_cfgUI.HideUnusedTextures = !g_cfgUI.HideUnusedTextures;
			g_vTexture.Refresh();
			g_wndTexture->RefreshButtons();
			WndMain_SetInspectorMode(W_TEXTURE);
			WndMain_UpdateWindows(W_TEXTURE);
			return true;
		case ID_TEXTURES_REPLACEALL:
			FindTextureDialog();
			return true;
		case ID_TEXTURES_RELOAD:
			Sys_BeginWait();
			Textures::MenuReloadAll();
			WndMain_SetInspectorMode(W_TEXTURE);
			WndMain_UpdateWindows(W_TEXTURE);
			break;

		case ID_TEXTURES_RESETSCALE:	// sikk - Reset Texture View Scale
			g_vTexture.SetScale(1.0f);
			WndMain_UpdateWindows(W_TEXTURE);
			break;

		case ID_TEXTURES_LOCK:
			g_qeglobals.d_bTextureLock ^= true;
			g_cfgUI.TextureLock = g_qeglobals.d_bTextureLock;
			WndMain_UpdateWindows(W_CAMERA);
			WndMain_UpdateGridStatusBar();
			break;
		case ID_TEXTURES_DEFAULTSCALE:	// sikk - Default Texture Scale Dialog
			DoDefaultTexScale();
			break;
		case ID_TEXTURES_ADDWAD:
			DoAddWad();
			break;
		}
	}
	return false;
}

void TextureTool::SelectionChanged()
{
	lastTexMod = nullptr;
	lastTexModTime = 0;
}


// ----------------------------------------------------------------

/*
========================

Find & Replace Dialog

========================
*/

/*
	The dialog is built in code: two cards (Find, Replace with), each with a
	thumbnail, the texture name, Browse (a searchable picker of thumbnails)
	and Pick (click a face or the texture browser). The name boxes keep the
	old combo IDs, so sampling from the views still fills them.
*/

HWND g_hwndTexPick;		// the picker popup, while it's open

enum
{
	FR_THUMBFIND = 6100, FR_THUMBREPLACE,
	FR_BROWSEFIND, FR_BROWSEREPLACE,
	FR_STATUS, FR_CAPFIND, FR_CAPREPLACE, FR_ARROW,
	FR_INFOFIND, FR_INFOREPLACE
};

static HFONT FR_SmallFont()
{
	static HFONT font = CreateFontA(-12, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
		OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, "Source Sans Pro");
	return font;
}

static HFONT FR_BoldFont()
{
	static HFONT font;
	if (!font)
	{
		LOGFONT lf;
		GetObject(Theme::UIFont(), sizeof(lf), &lf);
		lf.lfWeight = FW_BOLD;
		font = CreateFontIndirect(&lf);
	}
	return font;
}

// a texture by exact name, without making a placeholder for a name that isn't loaded
static Texture *FR_Lookup(const std::string &name)
{
	if (name.empty() || name[0] <= ' ' || name[0] == '#')
		return nullptr;
	std::string lc = name;
	strlib::ToLower(lc);
	auto it = Textures::texMap.find(lc);
	return it == Textures::texMap.end() ? nullptr : it->second;
}

static std::string FR_Field(HWND dlg, int id)
{
	char text[64] = "";
	GetDlgItemTextA(dlg, id, text, sizeof(text));
	std::string s(text);
	while (!s.empty() && s.back() == ' ')
		s.pop_back();
	return s;
}

/*
========================
thumbnails: read each texture back from GL once into a bitmap GDI can draw
========================
*/
static std::map<Texture*, HBITMAP> g_frThumbs;

static void FR_FlushThumbs()
{
	for (auto &t : g_frThumbs)
		if (t.second)
			DeleteObject(t.second);
	g_frThumbs.clear();
}

static HBITMAP FR_Thumb(Texture *tex)
{
	if (!tex)
		return NULL;
	auto found = g_frThumbs.find(tex);
	if (found != g_frThumbs.end())
		return found->second;

	HBITMAP bmp = NULL;
	HDC prevDC = wglGetCurrentDC();
	HGLRC prevRC = wglGetCurrentContext();
	if (tex->glTex.TexNum() != (unsigned)-1 && WindowGL::wBaseHGLRC && wglMakeCurrent(WindowGL::wBaseHDC, WindowGL::wBaseHGLRC))
	{
		GLint w = 0, h = 0;
		tex->glTex.Bind();
		glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &w);
		glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &h);
		if (w > 0 && h > 0 && w <= 4096 && h <= 4096)
		{
			std::vector<unsigned char> px((size_t)w * h * 4);
			glPixelStorei(GL_PACK_ALIGNMENT, 1);
			glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, px.data());

			BITMAPINFO bi = {};
			bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
			bi.bmiHeader.biWidth = w;
			bi.bmiHeader.biHeight = -h;		// top down, like the texture
			bi.bmiHeader.biPlanes = 1;
			bi.bmiHeader.biBitCount = 32;
			bi.bmiHeader.biCompression = BI_RGB;
			void *bits = nullptr;
			bmp = CreateDIBSection(NULL, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
			if (bmp && bits)
			{
				unsigned char *d = (unsigned char*)bits;
				for (size_t i = 0; i < (size_t)w * h; i++)
				{
					d[i * 4 + 0] = px[i * 4 + 2];
					d[i * 4 + 1] = px[i * 4 + 1];
					d[i * 4 + 2] = px[i * 4 + 0];
					d[i * 4 + 3] = 255;
				}
			}
		}
		tex->glTex.Unbind();
		if (prevRC)
			wglMakeCurrent(prevDC, prevRC);
		else
			wglMakeCurrent(NULL, NULL);
	}
	g_frThumbs[tex] = bmp;
	return bmp;
}

// a texture fitted into r, keeping its shape, pixels kept sharp
static void FR_DrawThumb(HDC dc, RECT r, Texture *tex)
{
	HBITMAP bmp = FR_Thumb(tex);
	if (!bmp || tex->width <= 0 || tex->height <= 0)
		return;
	int rw = r.right - r.left, rh = r.bottom - r.top;
	float k = (std::min)((float)rw / tex->width, (float)rh / tex->height);
	if (k > 1)
		k = floorf(k);	// whole pixels when enlarging
	int w = (std::max)(1, (int)(tex->width * k)), h = (std::max)(1, (int)(tex->height * k));
	int x = r.left + (rw - w) / 2, y = r.top + (rh - h) / 2;

	BITMAP info;
	GetObject(bmp, sizeof(info), &info);
	HDC mem = CreateCompatibleDC(dc);
	HGDIOBJ old = SelectObject(mem, bmp);
	if (k < 1)
	{	// shrinking: blend, so thin details don't flicker away
		SetStretchBltMode(dc, HALFTONE);
		SetBrushOrgEx(dc, 0, 0, NULL);
	}
	else
		SetStretchBltMode(dc, COLORONCOLOR);
	StretchBlt(dc, x, y, w, h, mem, 0, 0, info.bmWidth, info.bmHeight, SRCCOPY);
	SelectObject(mem, old);
	DeleteDC(mem);
}

/*
========================
face counts, for the status line
========================
*/
static int FR_CountFaces(Texture *tex, bool selectedOnly)
{
	if (!tex)
		return 0;
	int n = 0;
	if (selectedOnly)
	{
		for (Brush *b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = b->Next())
			for (Face *f = b->faces; f; f = f->fnext)
				if (f->texdef.Tex() == tex)
					n++;
		for (Face *f : Selection::faces)
			if (f->texdef.Tex() == tex)
				n++;
		return n;
	}
	for (Brush *b = g_map.brActive.Next(); b != &g_map.brActive; b = b->Next())
	{
		if (b->IsFiltered())
			continue;
		for (Face *f = b->faces; f; f = f->fnext)
			if (f->texdef.Tex() == tex)
				n++;
	}
	return n;
}

static void FR_Refresh(HWND dlg)
{
	bool selectedOnly = SendDlgItemMessage(dlg, IDC_CHECK_SELECTED, BM_GETCHECK, 0, 0) == BST_CHECKED;
	const int names[2] = { IDC_COMBO_TEXFIND, IDC_COMBO_TEXREPLACE };
	const int infos[2] = { FR_INFOFIND, FR_INFOREPLACE };
	Texture *tex[2];
	for (int i = 0; i < 2; i++)
	{
		std::string name = FR_Field(dlg, names[i]);
		tex[i] = FR_Lookup(name);
		char info[64] = "";
		if (tex[i])
			sprintf(info, "%i x %i", tex[i]->width, tex[i]->height);
		else if (!name.empty())
			strcpy(info, "not loaded");
		SetDlgItemTextA(dlg, infos[i], info);
		InvalidateRect(GetDlgItem(dlg, i ? FR_THUMBREPLACE : FR_THUMBFIND), NULL, FALSE);
	}

	char status[128];
	if (!tex[0])
		strcpy(status, FR_Field(dlg, IDC_COMBO_TEXFIND).empty() ? "Choose a texture to find." : "That texture isn't loaded.");
	else
	{
		int n = FR_CountFaces(tex[0], selectedOnly);
		if (n == 0)
			sprintf(status, selectedOnly ? "No selected faces use %s." : "No faces use %s.", tex[0]->name.c_str());
		else
			sprintf(status, "%i %s%s use %s.", n, selectedOnly ? "selected " : "", n == 1 ? "face" : "faces", tex[0]->name.c_str());
	}
	SetDlgItemTextA(dlg, FR_STATUS, status);
}

/*
========================
the picker popup
========================
*/
#define FR_PICKCLASS	"TexPickPopup"
#define FR_PICKHEAD		40		// search box and filter
#define FR_CELLW		88
#define FR_CELLH		100
#define FR_PICKSEARCH	6200
#define FR_PICKUSED		6201

static struct
{
	HWND	search = NULL, used = NULL;
	HWND	dlg = NULL;
	int		field = 0;			// the name box it fills
	std::vector<Texture*> items;
	int		scroll = 0, hover = -1;
	LRESULT(CALLBACK *searchProc)(HWND, UINT, WPARAM, LPARAM) = nullptr;
} g_pick;

static RECT FR_PickGrid()
{
	RECT r;
	GetClientRect(g_hwndTexPick, &r);
	r.top += FR_PICKHEAD;
	InflateRect(&r, -6, 0);
	r.bottom -= 4;
	return r;
}

static int FR_PickCols()
{
	RECT g = FR_PickGrid();
	return (std::max)(1, (int)(g.right - g.left) / FR_CELLW);
}

static void FR_PickClampScroll()
{
	RECT g = FR_PickGrid();
	int rows = ((int)g_pick.items.size() + FR_PickCols() - 1) / FR_PickCols();
	int most = (std::max)(0, rows * FR_CELLH - (int)(g.bottom - g.top));
	g_pick.scroll = (std::max)(0, (std::min)(g_pick.scroll, most));
}

static void FR_PickFill()
{
	char text[64] = "";
	GetWindowTextA(g_pick.search, text, sizeof(text));
	std::string filter(text);
	strlib::ToLower(filter);
	bool usedOnly = SendMessage(g_pick.used, BM_GETCHECK, 0, 0) == BST_CHECKED;

	g_pick.items.clear();
	for (TextureGroup *g : Textures::groups)
	{
		for (Texture *t = g->first; t; t = t->next)
		{
			if (usedOnly && !t->used)
				continue;
			if (!filter.empty() && t->name.find(filter) == std::string::npos)
				continue;
			g_pick.items.push_back(t);
		}
	}
	std::sort(g_pick.items.begin(), g_pick.items.end(), [](Texture *a, Texture *b) { return a->name < b->name; });
	g_pick.scroll = 0;
	g_pick.hover = -1;
	InvalidateRect(g_hwndTexPick, NULL, FALSE);
}

static int FR_PickAt(POINT p)
{
	RECT g = FR_PickGrid();
	if (!PtInRect(&g, p))
		return -1;
	int col = (p.x - g.left) / FR_CELLW;
	if (col >= FR_PickCols())
		return -1;
	int row = (p.y - g.top + g_pick.scroll) / FR_CELLH;
	int i = row * FR_PickCols() + col;
	return i < (int)g_pick.items.size() ? i : -1;
}

static void FR_PickChoose(int i)
{
	if (i < 0 || i >= (int)g_pick.items.size())
		return;
	HWND dlg = g_pick.dlg;
	int field = g_pick.field;
	std::string name = g_pick.items[i]->name;
	DestroyWindow(g_hwndTexPick);
	if (dlg && IsWindow(dlg))
	{
		SetDlgItemTextA(dlg, field, name.c_str());
		SetFocus(GetDlgItem(dlg, field));
	}
}

static void FR_PickPaint(HDC dc)
{
	RECT cr;
	GetClientRect(g_hwndTexPick, &cr);
	HDC mem = CreateCompatibleDC(dc);
	HBITMAP bmp = CreateCompatibleBitmap(dc, cr.right, cr.bottom);
	HGDIOBJ oldBmp = SelectObject(mem, bmp);

	Theme::Fill(mem, cr, Theme::Panel);
	RECT g = FR_PickGrid();
	Theme::Fill(mem, g, Theme::Field);

	std::string current;
	if (g_pick.dlg)
		current = FR_Field(g_pick.dlg, g_pick.field);
	strlib::ToLower(current);

	HRGN clip = CreateRectRgn(g.left, g.top, g.right, g.bottom);
	SelectClipRgn(mem, clip);
	HGDIOBJ oldFont = SelectObject(mem, FR_SmallFont());
	SetBkMode(mem, TRANSPARENT);
	int cols = FR_PickCols();
	for (int i = 0; i < (int)g_pick.items.size(); i++)
	{
		int x = g.left + (i % cols) * FR_CELLW, y = g.top + (i / cols) * FR_CELLH - g_pick.scroll;
		if (y + FR_CELLH < g.top || y > g.bottom)
			continue;
		Texture *t = g_pick.items[i];
		RECT cell = { x + 2, y + 2, x + FR_CELLW - 2, y + FR_CELLH - 2 };
		bool chosen = t->name == current;
		if (i == g_pick.hover)
			Theme::Fill(mem, cell, Theme::Hot);
		RECT thumb = { cell.left + 6, cell.top + 6, cell.right - 6, cell.top + 6 + 72 };
		FR_DrawThumb(mem, thumb, t);
		if (chosen || i == g_pick.hover)
			Theme::Frame(mem, cell, chosen ? Theme::Accent : Theme::Edge);
		RECT label = { cell.left + 2, thumb.bottom + 2, cell.right - 2, cell.bottom };
		SetTextColor(mem, chosen ? Theme::Accent : Theme::Text);
		DrawTextA(mem, t->name.c_str(), -1, &label, DT_CENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
	}
	if (g_pick.items.empty())
	{
		SetTextColor(mem, RGB(150, 152, 154));
		DrawTextA(mem, "No textures match.", -1, &g, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
	}
	SelectClipRgn(mem, NULL);
	DeleteObject(clip);

	// thin scroll marker on the right
	int rows = ((int)g_pick.items.size() + cols - 1) / cols;
	int total = rows * FR_CELLH, view = g.bottom - g.top;
	if (total > view && total > 0)
	{
		int top = g.top + g_pick.scroll * view / total, len = (std::max)(20, view * view / total);
		RECT bar = { g.right - 4, top, g.right - 1, (std::min)((int)g.bottom, top + len) };
		Theme::Fill(mem, bar, Theme::Hot);
	}
	Theme::Frame(mem, cr, Theme::Accent);

	SelectObject(mem, oldFont);
	BitBlt(dc, 0, 0, cr.right, cr.bottom, mem, 0, 0, SRCCOPY);
	SelectObject(mem, oldBmp);
	DeleteObject(bmp);
	DeleteDC(mem);
}

// Enter takes the first match, Esc closes, arrows scroll
static LRESULT CALLBACK FR_PickSearchProc(HWND wnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
	if (msg == WM_KEYDOWN)
	{
		if (wParam == VK_RETURN)
		{
			FR_PickChoose(g_pick.hover >= 0 ? g_pick.hover : 0);
			return 0;
		}
		if (wParam == VK_ESCAPE)
		{
			DestroyWindow(g_hwndTexPick);
			return 0;
		}
		if (wParam == VK_DOWN || wParam == VK_UP || wParam == VK_NEXT || wParam == VK_PRIOR)
		{
			int step = (wParam == VK_NEXT || wParam == VK_PRIOR) ? FR_CELLH * 3 : FR_CELLH;
			g_pick.scroll += (wParam == VK_DOWN || wParam == VK_NEXT) ? step : -step;
			FR_PickClampScroll();
			InvalidateRect(g_hwndTexPick, NULL, FALSE);
			return 0;
		}
	}
	if (msg == WM_CHAR && (wParam == VK_RETURN || wParam == VK_ESCAPE))
		return 0;	// no beep
	return CallWindowProc(g_pick.searchProc, wnd, msg, wParam, lParam);
}

static LRESULT CALLBACK FR_PickProc(HWND wnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
	INT_PTR themed;
	if (msg != WM_ERASEBKGND && msg != WM_DRAWITEM && Theme::DialogMessage(wnd, msg, wParam, lParam, themed))
		return themed;

	switch (msg)
	{
	case WM_ERASEBKGND:
		return 1;

	case WM_PAINT:
	{
		PAINTSTRUCT ps;
		HDC dc = BeginPaint(wnd, &ps);
		FR_PickPaint(dc);
		EndPaint(wnd, &ps);
		return 0;
	}

	case WM_COMMAND:
		if (LOWORD(wParam) == FR_PICKSEARCH && HIWORD(wParam) == EN_CHANGE)
			FR_PickFill();
		else if (LOWORD(wParam) == FR_PICKUSED && HIWORD(wParam) == BN_CLICKED)
		{
			FR_PickFill();
			SetFocus(g_pick.search);
		}
		return 0;

	case WM_MOUSEWHEEL:
		g_pick.scroll -= (short)HIWORD(wParam) * FR_CELLH / WHEEL_DELTA;
		FR_PickClampScroll();
		InvalidateRect(wnd, NULL, FALSE);
		return 0;

	case WM_MOUSEMOVE:
	{
		int i = FR_PickAt({ (short)LOWORD(lParam), (short)HIWORD(lParam) });
		if (i != g_pick.hover)
		{
			g_pick.hover = i;
			InvalidateRect(wnd, NULL, FALSE);
			TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, wnd, 0 };
			TrackMouseEvent(&tme);
		}
		return 0;
	}

	case WM_MOUSELEAVE:
		if (g_pick.hover >= 0)
		{
			g_pick.hover = -1;
			InvalidateRect(wnd, NULL, FALSE);
		}
		return 0;

	case WM_LBUTTONDOWN:
		FR_PickChoose(FR_PickAt({ (short)LOWORD(lParam), (short)HIWORD(lParam) }));
		return 0;

	case WM_SIZE:
	{
		int w = LOWORD(lParam);
		MoveWindow(g_pick.search, 8, 8, (std::max)(60, w - 8 - 150), 24, TRUE);
		MoveWindow(g_pick.used, w - 136, 8, 128, 24, TRUE);
		FR_PickClampScroll();
		InvalidateRect(wnd, NULL, FALSE);
		return 0;
	}

	case WM_ACTIVATE:
		if (LOWORD(wParam) == WA_INACTIVE)
			PostMessage(wnd, WM_CLOSE, 0, 0);	// clicking elsewhere closes it
		return 0;

	case WM_CLOSE:
		DestroyWindow(wnd);
		return 0;

	case WM_DESTROY:
		g_hwndTexPick = NULL;
		g_pick.items.clear();
		return 0;
	}
	return DefWindowProc(wnd, msg, wParam, lParam);
}

static void FR_OpenPicker(HWND dlg, int field, HWND under)
{
	if (g_hwndTexPick)
		DestroyWindow(g_hwndTexPick);

	static bool registered;
	if (!registered)
	{
		WNDCLASSA wc = {};
		wc.lpfnWndProc = FR_PickProc;
		wc.hInstance = g_qeglobals.d_hInstance;
		wc.hCursor = LoadCursor(NULL, IDC_ARROW);
		wc.lpszClassName = FR_PICKCLASS;
		registered = RegisterClassA(&wc) != 0;
	}

	// below the button, kept on the monitor
	RECT b;
	GetWindowRect(under, &b);
	const int w = 5 * FR_CELLW + 16, h = 440;	// five columns
	int x = b.left, y = b.bottom + 4;
	MONITORINFO mi = { sizeof(mi) };
	if (GetMonitorInfo(MonitorFromRect(&b, MONITOR_DEFAULTTONEAREST), &mi))
	{
		x = (std::max)((int)mi.rcWork.left, (std::min)(x, (int)mi.rcWork.right - w));
		if (y + h > mi.rcWork.bottom)
			y = (std::max)((int)mi.rcWork.top, (int)b.top - h - 4);
	}

	g_pick.dlg = dlg;
	g_pick.field = field;
	g_hwndTexPick = CreateWindowExA(WS_EX_TOOLWINDOW, FR_PICKCLASS, "", WS_POPUP | WS_CLIPCHILDREN,
		x, y, w, h, dlg, NULL, g_qeglobals.d_hInstance, NULL);
	if (!g_hwndTexPick)
		return;

	g_pick.search = CreateWindowA("EDIT", "", WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
		0, 0, 10, 10, g_hwndTexPick, (HMENU)FR_PICKSEARCH, g_qeglobals.d_hInstance, NULL);
	SendMessage(g_pick.search, WM_SETFONT, (WPARAM)Theme::UIFont(), TRUE);
	SendMessageW(g_pick.search, 0x1501 /*EM_SETCUEBANNER*/, TRUE, (LPARAM)L"Search textures...");
	g_pick.searchProc = (WNDPROC)GetWindowLongPtr(g_pick.search, GWLP_WNDPROC);
	SetWindowLongPtr(g_pick.search, GWLP_WNDPROC, (LONG_PTR)FR_PickSearchProc);

	g_pick.used = CreateWindowA("BUTTON", "Used in map", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
		0, 0, 10, 10, g_hwndTexPick, (HMENU)FR_PICKUSED, g_qeglobals.d_hInstance, NULL);
	SendMessage(g_pick.used, WM_SETFONT, (WPARAM)Theme::UIFont(), TRUE);
	// finding: what the map uses. replacing: anything
	Textures::RefreshUsedStatus();
	SendMessage(g_pick.used, BM_SETCHECK, field == IDC_COMBO_TEXFIND ? BST_CHECKED : BST_UNCHECKED, 0);
	Theme::DarkDialog(g_hwndTexPick);

	RECT cr;
	GetClientRect(g_hwndTexPick, &cr);
	SendMessage(g_hwndTexPick, WM_SIZE, 0, MAKELPARAM(cr.right, cr.bottom));
	FR_PickFill();

	// open on the current texture
	std::string current = FR_Field(dlg, field);
	strlib::ToLower(current);
	for (size_t i = 0; i < g_pick.items.size(); i++)
	{
		if (g_pick.items[i]->name != current)
			continue;
		g_pick.scroll = (int)(i / FR_PickCols()) * FR_CELLH - FR_CELLH;
		FR_PickClampScroll();
		break;
	}
	ShowWindow(g_hwndTexPick, SW_SHOW);
	SetFocus(g_pick.search);
}

/*
========================
the dialog
========================
*/
void TextureTool::UpdateFindReplaceHistories()
{
	// remember the last names used, for next time
	std::string names[2] = { FR_Field(hwndReplaceDlg, IDC_COMBO_TEXFIND), FR_Field(hwndReplaceDlg, IDC_COMBO_TEXREPLACE) };
	std::vector<std::string> *hist[2] = { &findHistory, &replaceHistory };
	for (int i = 0; i < 2; i++)
	{
		if (names[i].empty())
			continue;
		auto &h = *hist[i];
		h.erase(std::remove(h.begin(), h.end(), names[i]), h.end());
		h.push_back(names[i]);
	}
}

static HWND FR_Make(HWND dlg, const char *cls, const char *text, DWORD style, int id)
{
	HWND w = CreateWindowA(cls, text, WS_CHILD | WS_VISIBLE | style, 0, 0, 10, 10, dlg, (HMENU)(INT_PTR)id, g_qeglobals.d_hInstance, NULL);
	SendMessage(w, WM_SETFONT, (WPARAM)Theme::UIFont(), TRUE);
	return w;
}

static void FR_Place(HWND dlg, int id, int x, int y, int w, int h)
{
	MoveWindow(GetDlgItem(dlg, id), x, y, w, h, TRUE);
}

#define FR_W		500		// client size
#define FR_H		330
#define FR_CARDW	210
#define FR_THUMB	128

static void FR_Build(HWND dlg)
{
	// the resource's own controls give way to these
	HWND child;
	while ((child = GetWindow(dlg, GW_CHILD)) != NULL)
		DestroyWindow(child);

	const DWORD edit = WS_TABSTOP | ES_AUTOHSCROLL;
	FR_Make(dlg, "STATIC", "Find", SS_LEFT, FR_CAPFIND);
	FR_Make(dlg, "STATIC", "", SS_OWNERDRAW | SS_NOTIFY, FR_THUMBFIND);
	FR_Make(dlg, "EDIT", "", edit, IDC_COMBO_TEXFIND);
	FR_Make(dlg, "STATIC", "", SS_RIGHT, FR_INFOFIND);
	FR_Make(dlg, "BUTTON", "Browse...", BS_PUSHBUTTON | WS_TABSTOP, FR_BROWSEFIND);
	FR_Make(dlg, "BUTTON", "Pick", BS_PUSHBUTTON | WS_TABSTOP, IDC_TEXFIND_SAMPLE);

	FR_Make(dlg, "STATIC", "", SS_OWNERDRAW, FR_ARROW);

	FR_Make(dlg, "STATIC", "Replace with", SS_LEFT, FR_CAPREPLACE);
	FR_Make(dlg, "STATIC", "", SS_OWNERDRAW | SS_NOTIFY, FR_THUMBREPLACE);
	FR_Make(dlg, "EDIT", "", edit, IDC_COMBO_TEXREPLACE);
	FR_Make(dlg, "STATIC", "", SS_RIGHT, FR_INFOREPLACE);
	FR_Make(dlg, "BUTTON", "Browse...", BS_PUSHBUTTON | WS_TABSTOP, FR_BROWSEREPLACE);
	FR_Make(dlg, "BUTTON", "Pick", BS_PUSHBUTTON | WS_TABSTOP, IDC_TEXREPLACE_SAMPLE);

	FR_Make(dlg, "BUTTON", "Only within selected brushes", BS_AUTOCHECKBOX | WS_TABSTOP, IDC_CHECK_SELECTED);
	FR_Make(dlg, "STATIC", "", SS_LEFT | SS_ENDELLIPSIS, FR_STATUS);
	FR_Make(dlg, "BUTTON", "Replace", BS_DEFPUSHBUTTON | WS_TABSTOP, IDAPPLY);
	FR_Make(dlg, "BUTTON", "Close", BS_PUSHBUTTON | WS_TABSTOP, IDCLOSE);

	SendDlgItemMessage(dlg, FR_CAPFIND, WM_SETFONT, (WPARAM)FR_BoldFont(), TRUE);
	SendDlgItemMessage(dlg, FR_CAPREPLACE, WM_SETFONT, (WPARAM)FR_BoldFont(), TRUE);
	SendDlgItemMessage(dlg, FR_INFOFIND, WM_SETFONT, (WPARAM)FR_SmallFont(), TRUE);
	SendDlgItemMessage(dlg, FR_INFOREPLACE, WM_SETFONT, (WPARAM)FR_SmallFont(), TRUE);
	SendMessageW(GetDlgItem(dlg, IDC_COMBO_TEXFIND), 0x1501 /*EM_SETCUEBANNER*/, TRUE, (LPARAM)L"texture name");
	SendMessageW(GetDlgItem(dlg, IDC_COMBO_TEXREPLACE), 0x1501 /*EM_SETCUEBANNER*/, TRUE, (LPARAM)L"texture name");
	SendDlgItemMessage(dlg, IDC_COMBO_TEXFIND, EM_LIMITTEXT, MAX_TEXNAME - 1, 0);
	SendDlgItemMessage(dlg, IDC_COMBO_TEXREPLACE, EM_LIMITTEXT, MAX_TEXNAME - 1, 0);
	Theme::DarkDialog(dlg);

	// size and lay out: two cards with an arrow between, options and buttons below
	RECT r = { 0, 0, FR_W, FR_H };
	AdjustWindowRectEx(&r, GetWindowLong(dlg, GWL_STYLE), FALSE, GetWindowLong(dlg, GWL_EXSTYLE));
	RECT main;
	GetWindowRect(g_hwndMain, &main);
	int ww = r.right - r.left, wh = r.bottom - r.top;
	SetWindowPos(dlg, NULL, (main.left + main.right - ww) / 2, (main.top + main.bottom - wh) / 2, ww, wh, SWP_NOZORDER);

	const int m = 16, gap = FR_W - 2 * m - 2 * FR_CARDW;
	for (int i = 0; i < 2; i++)
	{
		int x = m + i * (FR_CARDW + gap), y = m;
		FR_Place(dlg, i ? FR_CAPREPLACE : FR_CAPFIND, x, y, FR_CARDW, 20);
		FR_Place(dlg, i ? FR_THUMBREPLACE : FR_THUMBFIND, x, y + 24, FR_CARDW, FR_THUMB + 8);
		FR_Place(dlg, i ? IDC_COMBO_TEXREPLACE : IDC_COMBO_TEXFIND, x, y + 24 + FR_THUMB + 16, FR_CARDW, 24);
		FR_Place(dlg, i ? FR_INFOREPLACE : FR_INFOFIND, x + FR_CARDW - 90, y, 90, 20);
		int half = (FR_CARDW - 6) / 2;
		FR_Place(dlg, i ? FR_BROWSEREPLACE : FR_BROWSEFIND, x, y + 24 + FR_THUMB + 48, half, 26);
		FR_Place(dlg, i ? IDC_TEXREPLACE_SAMPLE : IDC_TEXFIND_SAMPLE, x + half + 6, y + 24 + FR_THUMB + 48, FR_CARDW - half - 6, 26);
	}
	FR_Place(dlg, FR_ARROW, m + FR_CARDW, m + 24, gap, FR_THUMB + 8);

	int y = m + 24 + FR_THUMB + 48 + 26 + 18;
	FR_Place(dlg, IDC_CHECK_SELECTED, m, y, 260, 22);
	FR_Place(dlg, FR_STATUS, m, y + 28, FR_W - 2 * m - 200, 22);
	FR_Place(dlg, IDAPPLY, FR_W - m - 190, y + 24, 92, 28);
	FR_Place(dlg, IDCLOSE, FR_W - m - 92, y + 24, 92, 28);
	SendMessage(dlg, DM_SETDEFID, IDAPPLY, 0);
}

static void FR_DrawItem(HWND dlg, DRAWITEMSTRUCT *dis)
{
	RECT r = dis->rcItem;
	HDC dc = dis->hDC;
	if (dis->CtlID == FR_ARROW)
	{
		Theme::Fill(dc, r, Theme::Panel);
		int cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
		HPEN pen = CreatePen(PS_SOLID, 3, Theme::Accent);
		HGDIOBJ old = SelectObject(dc, pen);
		MoveToEx(dc, cx - 10, cy, NULL);
		LineTo(dc, cx + 8, cy);
		MoveToEx(dc, cx + 1, cy - 7, NULL);
		LineTo(dc, cx + 8, cy);
		LineTo(dc, cx + 1, cy + 7);
		SelectObject(dc, old);
		DeleteObject(pen);
		return;
	}

	// a thumbnail well: dark field, the texture, or a word when there's none
	int field = dis->CtlID == FR_THUMBFIND ? IDC_COMBO_TEXFIND : IDC_COMBO_TEXREPLACE;
	std::string name = FR_Field(dlg, field);
	Texture *tex = FR_Lookup(name);
	Theme::Fill(dc, r, Theme::Field);
	Theme::Frame(dc, r, Theme::Edge);
	RECT in = r;
	InflateRect(&in, -4, -4);
	if (tex)
		FR_DrawThumb(dc, in, tex);
	else
	{
		SetBkMode(dc, TRANSPARENT);
		SetTextColor(dc, RGB(130, 132, 134));
		HGDIOBJ old = SelectObject(dc, FR_SmallFont());
		DrawTextA(dc, name.empty() ? "Browse or pick a texture" : "Not loaded", -1, &in, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
		SelectObject(dc, old);
	}
}

INT_PTR CALLBACK FindTextureDlgProc(HWND hwndDlg, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
	assert(g_texTool);
	if (uMsg == WM_DRAWITEM && ((DRAWITEMSTRUCT*)lParam)->CtlType == ODT_STATIC)
	{
		FR_DrawItem(hwndDlg, (DRAWITEMSTRUCT*)lParam);
		return TRUE;
	}

	// theming here, not in InputReplaceDlg: its bool would turn the color
	// brushes into 1, which is what left the labels and boxes white
	INT_PTR themed;
	if (Theme::Dialog(hwndDlg, uMsg, wParam, lParam, themed))
		return themed;
	return g_texTool->InputReplaceDlg(hwndDlg, uMsg, wParam, lParam);
}

bool TextureTool::InputReplaceDlg(HWND hwndDlg, UINT uMsg, WPARAM wParam, LPARAM lParam)
{

	switch (uMsg)
	{
	case WM_INITDIALOG:
		hwndReplaceDlg = hwndDlg;
		FR_Build(hwndDlg);
		SetDialogText(hwndReplaceDlg, IDC_COMBO_TEXFIND, g_qeglobals.d_workTexDef.Name());
		if (!replaceHistory.empty())
			SetDialogText(hwndReplaceDlg, IDC_COMBO_TEXREPLACE, replaceHistory.back());
		FR_Refresh(hwndDlg);
		SetFocus(GetDlgItem(hwndReplaceDlg, IDC_COMBO_TEXFIND));
		ShowWindow(hwndReplaceDlg, SW_SHOW);
		return FALSE;	// focus is set

	case WM_COMMAND:
		switch (LOWORD(wParam))
		{
		case IDC_COMBO_TEXFIND:
		case IDC_COMBO_TEXREPLACE:
			if (HIWORD(wParam) == EN_CHANGE)
				FR_Refresh(hwndDlg);
			return TRUE;

		case IDC_CHECK_SELECTED:
			FR_Refresh(hwndDlg);
			return TRUE;

		case FR_BROWSEFIND:
		case FR_THUMBFIND:
			FR_OpenPicker(hwndDlg, IDC_COMBO_TEXFIND, GetDlgItem(hwndDlg, FR_BROWSEFIND));
			return TRUE;
		case FR_BROWSEREPLACE:
		case FR_THUMBREPLACE:
			FR_OpenPicker(hwndDlg, IDC_COMBO_TEXREPLACE, GetDlgItem(hwndDlg, FR_BROWSEREPLACE));
			return TRUE;

		case IDC_TEXFIND_SAMPLE:
			sampleState = TTSS_FIND;
			WndMain_Status("Click a face or a texture to use its name", 0);
			hot = true;
			Crosshair(true);
			return TRUE;
		case IDC_TEXREPLACE_SAMPLE:
			sampleState = TTSS_REPLACE;
			WndMain_Status("Click a face or a texture to use its name", 0);
			hot = true;
			Crosshair(true);
			return TRUE;

		case IDOK:		// Enter
		case IDAPPLY:
		{
			std::string find = FR_Field(hwndDlg, IDC_COMBO_TEXFIND), repl = FR_Field(hwndDlg, IDC_COMBO_TEXREPLACE);
			Texture *tf = FR_Lookup(find), *tr = FR_Lookup(repl);
			if (!tf || !tr || tf == tr)
			{
				SetDlgItemTextA(hwndDlg, FR_STATUS, !tf ? "Choose a loaded texture to find." :
					!tr ? "Choose a loaded texture to replace it with." : "Find and replace are the same texture.");
				return TRUE;
			}
			bool selectedOnly = SendDlgItemMessage(hwndDlg, IDC_CHECK_SELECTED, BM_GETCHECK, 0, 0) == BST_CHECKED;
			int n = FR_CountFaces(tf, selectedOnly);
			UpdateFindReplaceHistories();
			std::vector<char> f(find.begin(), find.end()), rp(repl.begin(), repl.end());
			f.push_back(0);
			rp.push_back(0);
			Surface::FindReplace(f.data(), rp.data(), selectedOnly);
			WndMain_UpdateWindows(W_CAMERA | W_SURF);
			FR_Refresh(hwndDlg);
			char status[128];
			sprintf(status, "Replaced %s on %i %s.", tf->name.c_str(), n, n == 1 ? "face" : "faces");
			SetDlgItemTextA(hwndDlg, FR_STATUS, status);
			return TRUE;
		}

		case IDCANCEL:	// Esc
		case IDCLOSE:
			UpdateFindReplaceHistories();
			if (g_hwndTexPick)
				DestroyWindow(g_hwndTexPick);
			sampleState = TTSS_NONE;
			hwndReplaceDlg = NULL;
			DestroyWindow(hwndDlg);
			FR_FlushThumbs();
			return TRUE;
		}
		return FALSE;
	}
	return FALSE;
}

void TextureTool::FindTextureDialog(Texture* f)
{
	if (hwndReplaceDlg)
	{
		SetFocus(hwndReplaceDlg);
		if (f)
			SetDlgItemTextA(hwndReplaceDlg, IDC_COMBO_TEXFIND, f->name.c_str());
		return;
	}

	// lunaran: modeless f&r dialog
	hwndReplaceDlg = CreateDialog(g_qeglobals.d_hInstance, MAKEINTRESOURCE(IDD_FINDREPLACE), g_hwndMain, FindTextureDlgProc);
	ShowWindow(hwndReplaceDlg, SW_SHOW);
	if (f)
		SetDlgItemTextA(hwndReplaceDlg, IDC_COMBO_TEXFIND, f->name.c_str());
}


// ----------------------------------------------------------------

void TextureTool::FitTexture(float x, float y)
{
	CmdTextureFit *cmdTF = new CmdTextureFit();

	if (Selection::HasBrushes())
		cmdTF->UseBrushes(&g_brSelectedBrushes);
	else if (Selection::NumFaces())
		cmdTF->UseFaces(Selection::faces);

	cmdTF->Fit(x, y);
	g_cmdQueue.Complete(cmdTF);
}

// ----------------------------------------------------------------

// the TextureTool will reuse the last TextureMod command on the undo stack if it 
// was used to perform the same action and if less than a short interval has gone
// by. this makes quick repeated texture nudges resolve to one discrete 'event',
// and thus one undo step.
void TextureTool::ShiftTexture(int x, int y)
{
	if (!Selection::NumFaces() && !Selection::HasBrushes())
		return;

	GetTexModCommand(TM_SHIFT);
	lastTexMod->Shift(x, y);

	if (lastTexMod->state == Command::LIVE)
		g_cmdQueue.Complete(lastTexMod);
	lastTexModTime = clock();
}

void TextureTool::ScaleTexture(float x, float y)
{
	if (!Selection::NumFaces() && !Selection::HasBrushes())
		return;

	GetTexModCommand(TM_SCALE);
	lastTexMod->Scale(x, y);

	if (lastTexMod->state == Command::LIVE)
		g_cmdQueue.Complete(lastTexMod);
	lastTexModTime = clock();
}

void TextureTool::RotateTexture(float r)
{
	if (!Selection::NumFaces() && !Selection::HasBrushes())
		return;

	GetTexModCommand(TM_ROTATE);
	lastTexMod->Rotate(r);

	if (lastTexMod->state == Command::LIVE)
		g_cmdQueue.Complete(lastTexMod);
	lastTexModTime = clock();
}

void TextureTool::GetTexModCommand(texModType_t tm)
{
	if (!lastTexMod || !g_cmdQueue.CanUndo() ||
		g_cmdQueue.LastUndo() != lastTexMod ||
		lastTexMod->action != tm ||
		lastTexModTime + CMD_COMBINE_TIME < clock())
	{
		lastTexMod = new CmdTextureMod();

		if (Selection::HasBrushes())
			lastTexMod->UseBrushes(&g_brSelectedBrushes);
		else if (Selection::NumFaces())
			lastTexMod->UseFaces(Selection::faces);
	}
//	else
//		Log::Print("combining texmod\n");
}


// ================================================================


bool TextureTool::SelectWadDlg(std::string& outstr)
{
	std::string wadfile, wadspath;

	// windows requires this path to not end with a trailing slash
	wadspath = g_project.wadPath.substr(0, g_project.wadPath.length() - 1);

	if (!Dlg_FileOpen(wadfile,
		wadspath.data(),
		"Quake Texture Wad (*.wad)\0*.wad\0\0",
		"Select Wad File(s)",
		OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST | OFN_LONGNAMES | OFN_EXPLORER))
		return false;

	if (wadfile.empty())
		return false;

	char *rel, *lastSlash;
	rel = wadfile.data();
	lastSlash = wadfile.data();
	for (unsigned i = 0; i < g_project.wadPath.length(); i++)
	{
		if (*rel == '\\')
			while (*(rel + 1) == '\\')
				rel++;
		if (*rel == '\\')
		//{
		//	*rel = '/';
			lastSlash = rel;
		//}
		if (*rel != g_project.wadPath[i])
			break;
		rel++;
	}
	lastSlash++;

	char outFile[1024];
	char* outc = outFile;
	char* srcc = lastSlash;
	while (*srcc)
	{
		if (*srcc == '\\' || *srcc == '/')
		{
			*outc = '/';
			while (*srcc == '\\' || *srcc == '/')
				srcc++;
			outc++;
			continue;
		}
		*outc++ = *srcc++;
	}
	*outc = 0;
	outstr = outFile;
	return true;
}

void TextureTool::DoAddWad()
{
	std::string wadfile, wadstr;
	if (SelectWadDlg(wadfile))
	{
		Sys_BeginWait();
		Textures::LoadWad(wadfile);

		// TODO: don't ask if wad name is already in the key
		// ask after to add to world wad key
		if (Theme::Message(g_hwndMain, "Add wad to worldspawn key?", "eQuaked", MB_YESNO | MB_ICONQUESTION) == IDYES)
		{
			Textures::MergeWadStrings(g_map.world->GetKeyValue("wad"), wadfile, wadstr);

			CmdSetKeyvalue* cmdKV = new CmdSetKeyvalue("wad", wadstr);
			cmdKV->AddEntity(g_map.world);
			g_cmdQueue.Complete(cmdKV);
		}

		g_map.BuildBrushData();
		Sys_EndWait();
		WndMain_SetInspectorMode(W_TEXTURE);
	}
}