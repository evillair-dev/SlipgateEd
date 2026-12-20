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
#include "IO.h"

TextureTool* g_texTool;

TextureTool::TextureTool() : 
	lastTexMod(nullptr), lastWrap(nullptr), lastWrap2(nullptr), cmdCmp(nullptr), dragTex(nullptr), dragActive(false),
	hwndReplaceDlg(NULL), sampleState(TTSS_NONE), frTarget(IDC_COMBO_TEXFIND),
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

	// with Find/Replace open, a face clicked in 3D puts its texture in the last
	// field that had focus. the click still selects as usual
	if (hwndReplaceDlg && uMsg == WM_LBUTTONDOWN)
	{
		vWnd.GetMsgXY(lParam, x, y);
		v.PointToRay(x, y, ray);
		t = Selection::TestRay(v.GetOrigin(), ray, SF_NOFIXEDSIZE | SF_CAMERA);
		if (t.brush && t.face)
			SetDlgItemTextA(hwndReplaceDlg, frTarget, t.face->texdef.Name().c_str());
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
					// ctrl shift mmb = apply texture name only to hit face
					cmdTA->UseFace(t.face);
					cmdTA->Apply(g_qeglobals.d_workTexDef, SFI_ALL - SFI_NAME);
				}
				else if (wParam & MK_SHIFT)
				{
					// shift mmb = apply texture and alignment (scale, shift, rotation) to hit face
					cmdTA->UseFace(t.face);
					cmdTA->Apply(g_qeglobals.d_workTexDef);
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

// ----------------------------------------------------------------
// dragging a browser texture onto the 3D view

Face  *g_texDropFace = nullptr;		// what a drop would hit, outlined by the 3D renderer
Brush *g_texDropBrush = nullptr;	// Shift: the whole brush
static HWND g_texGhost = NULL;
static std::string g_texGhostText;

static LRESULT CALLBACK TexGhost_Proc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp)
{
	if (msg == WM_PAINT)
	{
		PAINTSTRUCT ps;
		HDC dc = BeginPaint(wnd, &ps);
		RECT r;
		GetClientRect(wnd, &r);
		Theme::Fill(dc, r, Theme::Field);
		HBRUSH edge = CreateSolidBrush(Theme::Accent);
		FrameRect(dc, &r, edge);
		DeleteObject(edge);
		SetBkMode(dc, TRANSPARENT);
		SetTextColor(dc, Theme::Text);
		HGDIOBJ old = SelectObject(dc, GetStockObject(DEFAULT_GUI_FONT));
		DrawTextA(dc, g_texGhostText.c_str(), -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
		SelectObject(dc, old);
		EndPaint(wnd, &ps);
		return 0;
	}
	if (msg == WM_ERASEBKGND)
		return 1;
	return DefWindowProc(wnd, msg, wp, lp);
}

static void TexGhost_Show(const std::string &text, POINT p)
{
	if (!g_texGhost)
	{
		WNDCLASSA wc = {};
		wc.lpfnWndProc = TexGhost_Proc;
		wc.hInstance = GetModuleHandle(NULL);
		wc.lpszClassName = "SGETexDragGhost";
		RegisterClassA(&wc);
		g_texGhost = CreateWindowExA(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT | WS_EX_LAYERED,
			wc.lpszClassName, "", WS_POPUP, p.x + 16, p.y + 16, 100, 18, NULL, NULL, wc.hInstance, NULL);
		if (g_texGhost)
			SetLayeredWindowAttributes(g_texGhost, 0, 225, LWA_ALPHA);
	}
	if (!g_texGhost)
		return;
	if (g_texGhostText != text)
	{
		g_texGhostText = text;
		InvalidateRect(g_texGhost, NULL, FALSE);
	}
	int w = 14 + 7 * (int)text.size();
	SetWindowPos(g_texGhost, HWND_TOPMOST, p.x + 16, p.y + 16, w, 18, SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

static void TexGhost_Hide()
{
	if (g_texGhost)
		ShowWindow(g_texGhost, SW_HIDE);
}

// the face (or brush, with Shift) of the 3D view under the screen point, if the camera is there
static trace_t TexDrop_Hit(POINT screen)
{
	trace_t t;
	if (!g_hwndCamera || !g_wndCamera || WindowFromPoint(screen) != g_hwndCamera)
		return t;
	POINT c = screen;
	ScreenToClient(g_hwndCamera, &c);
	int x, y;
	g_wndCamera->GetMsgXY(MAKELPARAM((short)c.x, (short)c.y), x, y);
	vec3 ray;
	g_wndCamera->cv->PointToRay(x, y, ray);
	return Selection::TestRay(g_wndCamera->cv->GetOrigin(), ray, SF_NOFIXEDSIZE | SF_CAMERA);
}

void TextureTool::DragMove()
{
	POINT p;
	GetCursorPos(&p);
	if (!dragActive)
	{
		if (abs(p.x - dragStart.x) < GetSystemMetrics(SM_CXDRAG) * 2 &&
			abs(p.y - dragStart.y) < GetSystemMetrics(SM_CYDRAG) * 2)
			return;
		dragActive = true;
	}
	trace_t t = TexDrop_Hit(p);
	bool whole = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
	Face *f = t.brush && !whole ? t.face : nullptr;
	Brush *b = t.brush && whole ? t.brush : nullptr;
	SetCursor(LoadCursor(NULL, t.brush ? IDC_HAND : IDC_NO));
	TexGhost_Show(dragTex ? dragTex->name : std::string(), p);
	if (f != g_texDropFace || b != g_texDropBrush)
	{
		g_texDropFace = f;
		g_texDropBrush = b;
		WndMain_UpdateWindows(W_CAMERA);
	}
}

// button up (drop) or lost: a plain click puts the texture on the selection, a drag applies it to what's under the cursor
void TextureTool::DragEnd(bool drop)
{
	Texture *tw = dragTex;
	bool dragged = dragActive;
	POINT p;
	GetCursorPos(&p);
	dragTex = nullptr;
	dragActive = false;
	hot = false;
	ReleaseCapture();
	TexGhost_Hide();
	bool hadOutline = g_texDropFace || g_texDropBrush;
	g_texDropFace = nullptr;
	g_texDropBrush = nullptr;
	if (!tw || !drop)
	{
		if (hadOutline)
			WndMain_UpdateWindows(W_CAMERA);
		return;
	}

	TexDef texdef;
	texdef.Set(tw);
	if (!dragged)
	{
		Surface::SetTexdef(texdef, 0);
		return;
	}

	trace_t t = TexDrop_Hit(p);
	if (t.brush)
	{
		// drop = texture name only on the face (keeps its alignment); Shift = the whole brush; Ctrl = alignment too
		bool whole = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
		bool align = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
		CmdTextureApply *cmdTA = new CmdTextureApply();
		if (whole || !t.face)
			cmdTA->UseBrush(t.brush);
		else
			cmdTA->UseFace(t.face);
		cmdTA->Apply(texdef, align ? 0 : SFI_ALL - SFI_NAME);
		g_cmdQueue.Complete(cmdTA);
	}
	WndMain_UpdateWindows(W_SCENE | W_CAMERA | W_SURF | W_TEXTURE);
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

			// with Find/Replace open, a left click fills the field last clicked into
			// instead of putting the texture on the selection
			if (hwndReplaceDlg && uMsg == WM_LBUTTONDOWN)
			{
				SetDlgItemTextA(hwndReplaceDlg, frTarget, tw->name.c_str());
				return true;
			}

			texdef.Set(tw);
			v.ChooseTexture(&texdef);
			if (uMsg == WM_MBUTTONDOWN)
				Surface::SetTexdef(texdef, SFI_ALL - SFI_NAME);
			else
			{
				// left: applied on release, unless the texture is dragged out onto a 3D face
				dragTex = tw;
				GetCursorPos(&dragStart);
				dragActive = false;
				hot = true;
				SetCapture(vWnd.wHwnd);
			}
			return true;
		}
		return false;

	case WM_MOUSEMOVE:
		if (!hot || !dragTex)
			return false;
		if (!(fwKeys & MK_LBUTTON))
		{
			DragEnd(false);
			return true;
		}
		DragMove();
		return true;

	case WM_LBUTTONUP:
		if (!hot || !dragTex)
			return false;
		DragEnd(true);
		return true;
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
			g_vTexture.SetScale(0.5f);	// the default size, 50%
			WndMain_UpdateWindows(W_TEXTURE);
			break;

		case ID_TEXTURES_LOCK:
			g_qeglobals.d_bTextureLock ^= true;
			g_cfgUI.TextureLock = g_qeglobals.d_bTextureLock;
			WndMain_UpdateWindows(W_CAMERA);
			WndMain_UpdateGridStatusBar();
			break;
		case ID_TEXTURES_VERTEXLOCK:	// textures follow vertex and edge drags (CmdGeoMod)
			g_cfgUI.TextureVertexLock ^= true;
			break;
		case ID_TEXTURES_DEFAULTSCALE:	// sikk - Default Texture Scale Dialog
			DoDefaultTexScale();
			break;
		case ID_TEXTURES_ADDWAD:
			DoAddWad();
			break;
		case ID_TOOLS_EXTRACTWAD:
			Textures::MenuExtractWad();
			break;
		case ID_TEXTURES_LOADBSP:
			Textures::MenuLoadBsp();
			WndMain_SetInspectorMode(W_TEXTURE);
			WndMain_UpdateWindows(W_SCENE | W_TEXTURE | W_SURF);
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
		// else leave the base context current: the editor expects one to be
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
	Theme::SearchBox(g_pick.search, L"Search textures...", TexNameSuggest);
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
		frTarget = IDC_COMBO_TEXFIND;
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
			else if (HIWORD(wParam) == EN_SETFOCUS)
				frTarget = LOWORD(wParam);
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

// ================================================================

/*
========================

WADs

the map's wads live in the worldspawn "wad" key, separated by ;
new entries are written as full paths with forward slashes, like the key
already uses; relative names in old maps still load (see Textures::LoadWad)
========================
*/

// a picked file as it goes in the wad key: the full path with forward slashes
// (E:/QuakeDev/id1/QBE.wad), the form qbsp and other editors read without
// needing to know our wad folder
static std::string Wad_KeyName(const std::string& picked)
{
	std::string file = picked;
	std::replace(file.begin(), file.end(), '\\', '/');
	for (size_t i; (i = file.find("//")) != std::string::npos; )
		file.erase(i, 1);
	return file;
}

std::vector<std::string> TextureTool::MapWads()
{
	std::vector<std::string> out;
	if (!g_map.world)
		return out;
	std::string key = g_map.world->GetKeyValue("wad");
	size_t start = 0;
	while (start <= key.size())
	{
		size_t end = key.find(';', start);
		if (end == std::string::npos)
			end = key.size();
		std::string w = key.substr(start, end - start);
		while (!w.empty() && isspace((unsigned char)w.front())) w.erase(0, 1);
		while (!w.empty() && isspace((unsigned char)w.back())) w.pop_back();
		if (!w.empty())
			out.push_back(w);
		start = end + 1;
	}
	return out;
}

static void Wad_SetKey(const std::vector<std::string>& wads)
{
	std::string key;
	for (size_t i = 0; i < wads.size(); i++)
	{
		if (i)
			key.push_back(';');
		key.append(wads[i]);
	}
	CmdSetKeyvalue* cmdKV = new CmdSetKeyvalue("wad", key);
	cmdKV->AddEntity(g_map.world);
	g_cmdQueue.Complete(cmdKV);
}

// ---- path type ----

// a relative path from folder 'from' to file 'to' (both full, / separated), or "" if they're on different drives
static std::string Wad_Relative(const std::string& fromDir, const std::string& to)
{
	auto split = [](const std::string& s) {
		std::vector<std::string> parts;
		size_t start = 0;
		while (start <= s.size())
		{
			size_t end = s.find('/', start);
			if (end == std::string::npos) end = s.size();
			if (end > start)
				parts.push_back(s.substr(start, end - start));
			start = end + 1;
		}
		return parts;
	};
	std::string f = fromDir, t = to;
	std::replace(f.begin(), f.end(), '\\', '/');
	std::replace(t.begin(), t.end(), '\\', '/');
	std::vector<std::string> a = split(f), b = split(t);
	if (a.empty() || b.empty() || _stricmp(a[0].c_str(), b[0].c_str()))
		return "";
	size_t common = 0;
	while (common < a.size() && common < b.size() - 1 && !_stricmp(a[common].c_str(), b[common].c_str()))
		common++;
	std::string out;
	for (size_t i = common; i < a.size(); i++)
		out += "../";
	for (size_t i = common; i < b.size(); i++)
	{
		out += b[i];
		if (i + 1 < b.size())
			out += "/";
	}
	return out;
}

enum { WPT_ABSOLUTE, WPT_MAP, WPT_QUAKE, WPT_COUNT };
enum { WPT_RADIO = 6300, WPT_PATH = 6310, WPT_HEAD = 6320, WPT_TEXT };
static int wptChoice = -1;	// remembered between adds (and runs)

// what one file becomes in each path type; "" where that type can't be used
static void Wad_PathForms(const std::string& absPath, std::string forms[WPT_COUNT])
{
	forms[WPT_ABSOLUTE] = absPath;
	forms[WPT_MAP] = forms[WPT_QUAKE] = "";
	if (!g_map.name.empty() && IO::IsPathAbsolute(g_map.name))
	{
		std::string dir = g_map.name;
		size_t slash = dir.find_last_of("/\\");
		if (slash != std::string::npos)
			forms[WPT_MAP] = Wad_Relative(dir.substr(0, slash), absPath);
	}
	if (!g_cfgEditor.QuakePath.empty())
		forms[WPT_QUAKE] = Wad_Relative(g_cfgEditor.QuakePath, absPath);
}

struct wptDlg_t { std::string forms[WPT_COUNT]; int files; int choice; };

static INT_PTR CALLBACK Wad_PathTypeProc(HWND dlg, UINT msg, WPARAM wParam, LPARAM lParam)
{
	wptDlg_t* d = (wptDlg_t*)GetWindowLongPtr(dlg, DWLP_USER);
	switch (msg)
	{
	case WM_INITDIALOG:
	{
		d = (wptDlg_t*)lParam;
		SetWindowLongPtr(dlg, DWLP_USER, (LONG_PTR)d);
		SetWindowTextA(dlg, "Path Type");
		const int W = 480, pad = 20;
		HINSTANCE inst = g_qeglobals.d_hInstance;
		auto make = [&](const char* cls, const char* text, DWORD style, int id, int x, int y, int w, int h) {
			HWND c = CreateWindowExA(0, cls, text, WS_CHILD | WS_VISIBLE | style, x, y, w, h, dlg, (HMENU)(INT_PTR)id, inst, NULL);
			SendMessage(c, WM_SETFONT, (WPARAM)(id == WPT_HEAD ? FR_BoldFont() : Theme::UIFont()), FALSE);
			return c;
		};
		int y = 16;
		make("STATIC", "Choose Path Type", SS_LEFT, WPT_HEAD, pad, y, W - 2 * pad, 24);
		y += 30;
		std::string text = "Absolute paths always work on this computer. Paths relative to the map file or the Quake folder make it easier to share a map.";
		if (d->files > 1)
			text += (_S(" Applies to all %i files.") << d->files).Emit();
		make("STATIC", text.c_str(), SS_LEFT, WPT_TEXT, pad, y, W - 2 * pad, 40);
		y += 50;
		static const char* labels[WPT_COUNT] = { "Absolute", "Relative to map file", "Relative to Quake folder" };
		static const char* missing[WPT_COUNT] = { "", "(save the map first, on the same drive)", "(set the Quake path in Preferences, on the same drive)" };
		for (int i = 0; i < WPT_COUNT; i++)
		{
			bool ok = !d->forms[i].empty();
			HWND r = make("BUTTON", labels[i], BS_AUTORADIOBUTTON | WS_TABSTOP | (i == 0 ? WS_GROUP : 0), WPT_RADIO + i, pad, y, W - 2 * pad, 22);
			EnableWindow(r, ok);
			make("STATIC", ok ? d->forms[i].c_str() : missing[i], SS_LEFT | SS_NOPREFIX | SS_PATHELLIPSIS, WPT_PATH + i, pad + 22, y + 22, W - 2 * pad - 22, 18);
			y += 48;
		}
		int choice = d->choice >= 0 && d->choice < WPT_COUNT && !d->forms[d->choice].empty() ? d->choice : WPT_ABSOLUTE;
		CheckRadioButton(dlg, WPT_RADIO, WPT_RADIO + WPT_COUNT - 1, WPT_RADIO + choice);
		y += 8;
		make("BUTTON", "OK", BS_DEFPUSHBUTTON | WS_TABSTOP, IDOK, W - pad - 2 * 88 - 8, y, 88, 28);
		make("BUTTON", "Cancel", BS_PUSHBUTTON | WS_TABSTOP, IDCANCEL, W - pad - 88, y, 88, 28);
		y += 28 + 16;

		RECT wr = { 0, 0, W, y };
		AdjustWindowRectEx(&wr, GetWindowLong(dlg, GWL_STYLE), FALSE, GetWindowLong(dlg, GWL_EXSTYLE));
		RECT owner;
		GetWindowRect(g_hwndMain, &owner);
		int w = wr.right - wr.left, h = wr.bottom - wr.top;
		SetWindowPos(dlg, NULL, (owner.left + owner.right - w) / 2, (owner.top + owner.bottom - h) / 2, w, h, SWP_NOZORDER);
		Theme::DarkDialog(dlg);
		Window::DarkTitleBar(dlg);
		SetFocus(GetDlgItem(dlg, WPT_RADIO + choice));
		return FALSE;
	}
	case WM_CTLCOLORSTATIC:
	{
		int id = GetDlgCtrlID((HWND)lParam);
		if (id >= WPT_PATH && id < WPT_PATH + WPT_COUNT)
		{
			SetTextColor((HDC)wParam, RGB(130, 133, 137));
			SetBkColor((HDC)wParam, Theme::Panel);
			return (INT_PTR)Theme::Brush(Theme::Panel);
		}
		break;
	}
	case WM_COMMAND:
		if (LOWORD(wParam) == IDOK)
		{
			for (int i = 0; i < WPT_COUNT; i++)
				if (IsDlgButtonChecked(dlg, WPT_RADIO + i) == BST_CHECKED)
					d->choice = i;
			EndDialog(dlg, IDOK);
			return TRUE;
		}
		if (LOWORD(wParam) == IDCANCEL)
		{
			EndDialog(dlg, IDCANCEL);
			return TRUE;
		}
		break;
	}
	INT_PTR result = 0;
	if (Theme::DialogMessage(dlg, msg, wParam, lParam, result))
		return result;
	return FALSE;
}

// ask how the picked wads go in the key; -1 if cancelled
static int Wad_ChoosePathType(const std::string& example, int files, std::string forms[WPT_COUNT])
{
	if (wptChoice < 0)
	{
		long size = sizeof(wptChoice);
		int saved;
		wptChoice = Sys_RegistryLoadInfo("WadPathType", &saved, &size) ? saved : WPT_ABSOLUTE;
	}
	wptDlg_t d;
	Wad_PathForms(example, d.forms);
	for (int i = 0; i < WPT_COUNT; i++)
		forms[i] = d.forms[i];
	d.files = files;
	d.choice = wptChoice;

	struct alignas(4) { DLGTEMPLATE t; WORD menu, cls, title, pad; } tpl = {};
	tpl.t.style = WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME | WS_CLIPCHILDREN;
	tpl.t.dwExtendedStyle = WS_EX_DLGMODALFRAME;
	if (DialogBoxIndirectParamA(g_qeglobals.d_hInstance, &tpl.t, g_hwndMain, Wad_PathTypeProc, (LPARAM)&d) != IDOK)
		return -1;
	wptChoice = d.choice;
	Sys_RegistrySaveInfo("WadPathType", &wptChoice, sizeof(wptChoice));
	return wptChoice;
}

// pick one or more wads, load them and add them to the map in one undo step
void TextureTool::AddWads()
{
	if (!g_map.world)
		return;
	static char files[8192];
	files[0] = 0;
	std::string dir = g_project.wadPath;
	std::replace(dir.begin(), dir.end(), '/', '\\');
	while (dir.size() > 3 && dir.back() == '\\')
		dir.pop_back();	// windows wants no trailing slash here

	OPENFILENAMEA ofn = {};
	ofn.lStructSize = sizeof(ofn);
	ofn.hwndOwner = g_hwndMain;
	ofn.lpstrFilter = "Quake Texture Wad (*.wad)\0*.wad\0All Files (*.*)\0*.*\0";
	ofn.lpstrFile = files;
	ofn.nMaxFile = sizeof(files);
	ofn.lpstrInitialDir = dir.c_str();
	ofn.lpstrTitle = "Add WAD(s) to Map";
	ofn.Flags = OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST | OFN_LONGNAMES | OFN_EXPLORER | OFN_ALLOWMULTISELECT | OFN_NOCHANGEDIR;
	if (!GetOpenFileNameA(&ofn))
		return;

	// one file: the full path. several: the folder, then each name, all 0-separated
	std::vector<std::string> picked;
	const char* p = files + strlen(files) + 1;
	if (!*p)
		picked.push_back(files);
	else
	{
		for (; *p; p += strlen(p) + 1)
			picked.push_back(std::string(files) + "\\" + p);
	}

	// absolute, or relative to the map or the Quake folder
	std::string forms[WPT_COUNT];
	int type = Wad_ChoosePathType(Wad_KeyName(picked[0]), (int)picked.size(), forms);
	if (type < 0)
		return;

	std::vector<std::string> wads = MapWads();
	int added = 0;
	Sys_BeginWait();
	for (auto& file : picked)
	{
		std::string name = Wad_KeyName(file);
		if (type != WPT_ABSOLUTE)
		{
			std::string f[WPT_COUNT];
			Wad_PathForms(name, f);
			if (!f[type].empty())
				name = f[type];
		}
		bool have = false;
		for (auto& w : wads)
			have = have || !_stricmp(w.c_str(), name.c_str());
		Textures::LoadWad(name);	// (re)loads it either way
		if (!have)
		{
			wads.push_back(name);
			added++;
		}
	}
	if (added)
		Wad_SetKey(wads);
	Textures::LibraryChanged();
	g_map.BuildBrushData();		// faces that were missing these textures find them now
	Sys_EndWait();
	WndMain_UpdateWindows(W_SCENE | W_TEXTURE | W_SURF | W_ENTITY);
}

// take a wad out of the map's key and the texture browser
void TextureTool::RemoveWad(const std::string& name)
{
	if (!g_map.world)
		return;
	int used = Textures::WadTexturesInUse(name);
	if (used > 0)
	{
		std::string text = _S("%i texture(s) from %s are used in this map.\n\nRemove it anyway? Those faces will show as missing the next time the map is opened.") << used << name;
		if (Theme::Message(g_hwndMain, text.c_str(), "SlipgateEd: Remove WAD", MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES)
			return;
	}
	std::vector<std::string> wads = MapWads(), keep;
	for (auto& w : wads)
		if (w != name)
			keep.push_back(w);
	if (keep.size() != wads.size())
		Wad_SetKey(keep);
	Textures::UnloadWad(name);
	WndMain_UpdateWindows(W_SCENE | W_TEXTURE | W_SURF | W_ENTITY);
}

/*
========================

Wad Files panel, in the entity window: a foldable header, the map's wads in
key order (full paths), and a slim bar of icon buttons: add, remove, up,
down, reload
========================
*/

enum { WP_LIST = 6200, WP_ADD, WP_REMOVE, WP_UP, WP_DOWN, WP_RELOAD };
#define WP_HEADER	24
#define WP_ROW		20
#define WP_BUTTONS	28
#define WP_SEP		8	// a plain divider under the section, like the tab's splitters but fixed

static HWND wpWnd, wpList;
static bool wpFolded;
static std::string wpKey = "\x01";	// the wad key the list was filled from
static std::vector<std::string> wpWads;

// the least it can be squeezed to: header, two rows, the button bar
int WadPanel_Height()
{
	return WP_HEADER + 2 * WP_ROW + 4 + WP_BUTTONS + WP_SEP;
}

static void WadPanel_Layout()
{
	RECT r;
	GetClientRect(wpWnd, &r);
	int show = wpFolded ? SW_HIDE : SW_SHOW;
	SetWindowPos(wpList, NULL, 0, WP_HEADER, r.right, r.bottom - WP_HEADER - WP_BUTTONS - WP_SEP, SWP_NOZORDER | SWP_NOACTIVATE);
	ShowWindow(wpList, show);
	// small square icon buttons, a gap between the edit pair and the order pair
	static const int gapAfter[5] = { 0, 10, 0, 10, 0 };
	int x = 4, y = r.bottom - WP_SEP - WP_BUTTONS + 3;
	for (int i = 0; i < 5; i++)
	{
		HWND b = GetDlgItem(wpWnd, WP_ADD + i);
		SetWindowPos(b, NULL, x, y, 22, 22, SWP_NOZORDER | SWP_NOACTIVATE);
		ShowWindow(b, show);
		x += 24 + gapAfter[i];
	}
}

static void WadPanel_UpdateButtons()
{
	int sel = (int)SendMessage(wpList, LB_GETCURSEL, 0, 0);
	bool any = sel != LB_ERR;
	EnableWindow(GetDlgItem(wpWnd, WP_REMOVE), any);
	EnableWindow(GetDlgItem(wpWnd, WP_UP), any && sel > 0);
	EnableWindow(GetDlgItem(wpWnd, WP_DOWN), any && sel < (int)wpWads.size() - 1);
	EnableWindow(GetDlgItem(wpWnd, WP_RELOAD), any);
	for (int id = WP_ADD; id <= WP_RELOAD; id++)
		InvalidateRect(GetDlgItem(wpWnd, id), NULL, FALSE);
}

// refill from the wad key when it changed (add/remove here, undo, typing in the entity panel, a new map)
static void WadPanel_Sync(bool force = false)
{
	if (!wpWnd)
		return;
	std::string key = g_map.world ? g_map.world->GetKeyValue("wad") : "";
	if (!force && key == wpKey)
		return;
	std::string selName;
	int sel = (int)SendMessage(wpList, LB_GETCURSEL, 0, 0);
	if (sel != LB_ERR && sel < (int)wpWads.size())
		selName = wpWads[sel];

	wpKey = key;
	wpWads = g_texTool->MapWads();
	SendMessage(wpList, LB_RESETCONTENT, 0, 0);
	for (size_t i = 0; i < wpWads.size(); i++)
	{
		SendMessageA(wpList, LB_ADDSTRING, 0, (LPARAM)wpWads[i].c_str());
		if (wpWads[i] == selName)
			SendMessage(wpList, LB_SETCURSEL, i, 0);
	}
	WadPanel_UpdateButtons();
	InvalidateRect(wpWnd, NULL, FALSE);
}

static void WadPanel_Select(int i)
{
	SendMessage(wpList, LB_SETCURSEL, i, 0);
	WadPanel_UpdateButtons();
}

static void WadPanel_Move(int dir)
{
	int sel = (int)SendMessage(wpList, LB_GETCURSEL, 0, 0);
	int to = sel + dir;
	if (sel == LB_ERR || to < 0 || to >= (int)wpWads.size())
		return;
	std::vector<std::string> wads = wpWads;
	std::swap(wads[sel], wads[to]);
	Wad_SetKey(wads);
	// later wads win when two have the same texture name, so load again in the new order
	Sys_BeginWait();
	for (auto& w : wads)
		Textures::LoadWad(w);
	Textures::LibraryChanged();
	g_map.BuildBrushData();
	Sys_EndWait();
	WadPanel_Sync();
	WadPanel_Select(to);
	WndMain_UpdateWindows(W_SCENE | W_TEXTURE | W_SURF | W_ENTITY);
}

static void WadPanel_DrawGlyph(HDC dc, RECT r, int id, COLORREF ink)
{
	int cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
	HBRUSH brush = CreateSolidBrush(ink);
	HPEN pen = CreatePen(PS_SOLID, 2, ink);
	HGDIOBJ oldPen = SelectObject(dc, pen), oldBrush = SelectObject(dc, brush);
	switch (id)
	{
	case WP_ADD:
	{
		RECT h = { cx - 5, cy - 1, cx + 6, cy + 1 }, v = { cx - 1, cy - 5, cx + 1, cy + 6 };
		FillRect(dc, &h, brush);
		FillRect(dc, &v, brush);
		break;
	}
	case WP_REMOVE:
	{
		RECT h = { cx - 5, cy - 1, cx + 6, cy + 1 };
		FillRect(dc, &h, brush);
		break;
	}
	case WP_UP:
	{
		SelectObject(dc, GetStockObject(NULL_PEN));
		POINT t[3] = { { cx - 5, cy + 3 }, { cx + 6, cy + 3 }, { cx, cy - 3 } };
		Polygon(dc, t, 3);
		break;
	}
	case WP_DOWN:
	{
		SelectObject(dc, GetStockObject(NULL_PEN));
		POINT t[3] = { { cx - 5, cy - 2 }, { cx + 6, cy - 2 }, { cx, cy + 4 } };
		Polygon(dc, t, 3);
		break;
	}
	case WP_RELOAD:
	{
		// a circle with a gap at the top right, arrowhead on the gap
		SelectObject(dc, GetStockObject(NULL_BRUSH));
		Arc(dc, cx - 6, cy - 6, cx + 6, cy + 6, cx + 6, cy - 2, cx + 2, cy - 6);
		SelectObject(dc, brush);
		SelectObject(dc, GetStockObject(NULL_PEN));
		POINT t[3] = { { cx + 2, cy - 6 }, { cx + 8, cy - 7 }, { cx + 6, cy - 1 } };
		Polygon(dc, t, 3);
		break;
	}
	}
	SelectObject(dc, oldPen);
	SelectObject(dc, oldBrush);
	DeleteObject(pen);
	DeleteObject(brush);
}

static void WadPanel_PaintHeader(HWND wnd, HDC dc)
{
	RECT r;
	GetClientRect(wnd, &r);
	RECT head = { 0, 0, r.right, WP_HEADER };
	Theme::Fill(dc, head, Theme::Panel);

	SetBkMode(dc, TRANSPARENT);
	HGDIOBJ oldFont = SelectObject(dc, FR_BoldFont());
	SetTextColor(dc, Theme::Text);
	RECT t = { 2, 0, r.right - 8, WP_HEADER };
	DrawTextA(dc, "Wad Files", -1, &t, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
	SIZE sz;
	GetTextExtentPoint32A(dc, "Wad Files", 9, &sz);
	SelectObject(dc, Theme::UIFont());
	SetTextColor(dc, RGB(140, 143, 147));
	t.left += sz.cx + 8;
	char count[16];
	sprintf(count, "%d", (int)wpWads.size());
	DrawTextA(dc, count, -1, &t, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
	SelectObject(dc, oldFont);

	if (!wpFolded)
	{
		RECT bar = { 0, r.bottom - WP_SEP - WP_BUTTONS, r.right, r.bottom - WP_SEP };
		Theme::Fill(dc, bar, Theme::Field);
		RECT sep = { 0, r.bottom - WP_SEP, r.right, r.bottom };
		Theme::Fill(dc, sep, Theme::Edge);
	}
}

// one row: the file name, then its folder dimmed; missing files in red
static void WadPanel_DrawRow(DRAWITEMSTRUCT* dis)
{
	if (dis->itemID == (UINT)-1 || dis->itemID >= wpWads.size())
	{
		Theme::Fill(dis->hDC, dis->rcItem, Theme::Field);
		return;
	}
	const std::string& w = wpWads[dis->itemID];
	bool sel = (dis->itemState & ODS_SELECTED) != 0;
	Theme::Fill(dis->hDC, dis->rcItem, sel ? Theme::Hot : Theme::Field);
	if (sel)
	{
		RECT bar = { dis->rcItem.left, dis->rcItem.top, dis->rcItem.left + 2, dis->rcItem.bottom };
		Theme::Fill(dis->hDC, bar, Theme::Accent);
	}
	bool loaded = Textures::WadTexturesInUse(w) >= 0;

	HGDIOBJ oldFont = SelectObject(dis->hDC, Theme::UIFont());
	SetBkMode(dis->hDC, TRANSPARENT);
	RECT t = dis->rcItem;
	t.left += 8;
	t.right -= 4;
	SetTextColor(dis->hDC, loaded ? Theme::Text : RGB(230, 90, 80));
	std::string text = loaded ? w : w + "  (not found)";
	DrawTextA(dis->hDC, text.c_str(), -1, &t, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_PATH_ELLIPSIS);
	SelectObject(dis->hDC, oldFont);
}

static LRESULT CALLBACK WadPanel_Proc(HWND wnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
	switch (msg)
	{
	case WM_CREATE:
	{
		wpWnd = wnd;
		HINSTANCE inst = g_qeglobals.d_hInstance;
		wpList = CreateWindowExA(0, "LISTBOX", "", WS_CHILD | WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | LBS_OWNERDRAWFIXED | LBS_HASSTRINGS,
			0, 0, 10, 10, wnd, (HMENU)WP_LIST, inst, NULL);
		SetWindowTheme(wpList, L"DarkMode_Explorer", NULL);
		const char* tips[5] = { "Add WAD...", "Remove from map", "Move up", "Move down", "Reload" };
		HWND tt = CreateWindowExA(WS_EX_TOPMOST, TOOLTIPS_CLASSA, NULL, WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX,
			0, 0, 0, 0, wnd, NULL, inst, NULL);
		for (int i = 0; i < 5; i++)
		{
			HWND b = CreateWindowExA(0, "BUTTON", "", WS_CHILD | BS_OWNERDRAW, 0, 0, 10, 10, wnd, (HMENU)(INT_PTR)(WP_ADD + i), inst, NULL);
			Theme::NoErase(b);
			TOOLINFOA ti = { sizeof(ti) };
			ti.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
			ti.hwnd = wnd;
			ti.uId = (UINT_PTR)b;
			ti.lpszText = (LPSTR)tips[i];
			SendMessageA(tt, TTM_ADDTOOLA, 0, (LPARAM)&ti);
		}
		WadPanel_Sync(true);
		SetTimer(wnd, 1, 500, NULL);	// catches key changes made anywhere else
		return 0;
	}
	case WM_TIMER:
		if (IsWindowVisible(wnd))
			WadPanel_Sync();
		return 0;
	case WM_SIZE:
		WadPanel_Layout();
		return 0;
	case WM_ERASEBKGND:
		return 1;
	case WM_PAINT:
	{
		PAINTSTRUCT ps;
		HDC dc = BeginPaint(wnd, &ps);
		WadPanel_PaintHeader(wnd, dc);
		EndPaint(wnd, &ps);
		return 0;
	}
	case WM_MEASUREITEM:
		((MEASUREITEMSTRUCT*)lParam)->itemHeight = WP_ROW;
		return TRUE;
	case WM_DRAWITEM:
	{
		DRAWITEMSTRUCT* dis = (DRAWITEMSTRUCT*)lParam;
		if (dis->CtlID == WP_LIST)
		{
			WadPanel_DrawRow(dis);
			return TRUE;
		}
		// icon buttons: flat on the bar, lit while pressed, dim when they don't apply
		bool off = !IsWindowEnabled(dis->hwndItem);
		Theme::Fill(dis->hDC, dis->rcItem, (dis->itemState & ODS_SELECTED) ? Theme::Hot : Theme::Field);
		WadPanel_DrawGlyph(dis->hDC, dis->rcItem, dis->CtlID, off ? RGB(95, 97, 100) : Theme::Text);
		return TRUE;
	}
	case WM_CTLCOLORLISTBOX:
		SetBkColor((HDC)wParam, Theme::Field);
		SetTextColor((HDC)wParam, Theme::Text);
		return (LRESULT)Theme::Brush(Theme::Field);
	case WM_COMMAND:
	{
		int id = LOWORD(wParam), sel = (int)SendMessage(wpList, LB_GETCURSEL, 0, 0);
		std::string name = sel != LB_ERR && sel < (int)wpWads.size() ? wpWads[sel] : "";
		switch (id)
		{
		case WP_LIST:
			if (HIWORD(wParam) == LBN_SELCHANGE)
				WadPanel_UpdateButtons();
			break;
		case WP_ADD:
			g_texTool->AddWads();
			WadPanel_Sync();
			break;
		case WP_REMOVE:
			if (!name.empty())
			{
				g_texTool->RemoveWad(name);
				WadPanel_Sync();
				if (!wpWads.empty())
					WadPanel_Select(sel < (int)wpWads.size() ? sel : (int)wpWads.size() - 1);
			}
			break;
		case WP_UP:
			WadPanel_Move(-1);
			break;
		case WP_DOWN:
			WadPanel_Move(1);
			break;
		case WP_RELOAD:
			if (!name.empty())
			{
				Sys_BeginWait();
				Textures::LoadWad(name);
				Textures::LibraryChanged();
				g_map.BuildBrushData();
				Sys_EndWait();
				InvalidateRect(wpList, NULL, FALSE);
				WndMain_UpdateWindows(W_SCENE | W_TEXTURE | W_SURF);
			}
			break;
		}
		if (id != WP_LIST)
			SetFocus(g_hwndMain);	// keep the editor hotkeys working (not from the list: it would drop the click)
		return 0;
	}
	}
	return DefWindowProc(wnd, msg, wParam, lParam);
}

HWND WadPanel_Create(HWND parent)
{
	if (wpWnd)
		return wpWnd;
	WNDCLASSA wc = {};
	wc.lpfnWndProc = WadPanel_Proc;
	wc.hInstance = g_qeglobals.d_hInstance;
	wc.hCursor = LoadCursor(NULL, IDC_ARROW);
	wc.lpszClassName = "eqWadPanel";
	RegisterClassA(&wc);
	return CreateWindowExA(0, "eqWadPanel", "", WS_CHILD | WS_CLIPCHILDREN, 0, 0, 10, 10, parent, NULL, g_qeglobals.d_hInstance, NULL);
}

void TextureTool::DoAddWad()
{
	AddWads();
}
