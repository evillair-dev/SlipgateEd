//==============================
//	WndSurf.c
//==============================

#include "pre.h"
#include "qe3.h"
#include "win_dlg.h"
#include "WndSurf.h"
#include "TextureTool.h"
#include "select.h"
#include "surface.h"
#include "strlib.h"
#include "Theme.h"
#include "Window.h"
#include "CmdTextureMod.h"


/*
=====================================================================

SURFACE INSPECTOR

=====================================================================
*/

HWND		g_hwndSurfaceDlg;
static bool	g_bSurfDocked;
float		g_fTexFitW = 1.0f, g_fTexFitH = 1.0f;

// spinner steps
static int		g_nStepShift = 8;
static float	g_fStepScale = 0.05f;
static float	g_fStepAngle = 15.0f;

// the controls are made and laid out in code, so they can follow the panel width
enum
{
	SI_TEXTURE = 1400, SI_SIZE,
	SI_SHIFTX, SI_SHIFTY, SI_SCALEX, SI_SCALEY, SI_ANGLE,		// number fields
	SI_SPINSHIFTX, SI_SPINSHIFTY, SI_SPINSCALEX, SI_SPINSCALEY, SI_SPINANGLE,
	SI_STEPSHIFT, SI_STEPSCALE, SI_STEPANGLE,
	SI_FLIPH, SI_FLIPV, SI_ROTLEFT, SI_ROTRIGHT, SI_RESET, SI_MATCHGRID,
	SI_LEFT, SI_RIGHT, SI_TOP, SI_BOTTOM, SI_CENTER,
	SI_FIT, SI_FITW, SI_FITH, SI_SPINFITW, SI_SPINFITH,
	SI_AXIAL, SI_FACE,
	SI_LABEL			// first of the plain labels
};
enum { LB_TEXTURE, LB_SHIFTX, LB_SHIFTY, LB_SCALEX, LB_SCALEY, LB_ANGLE,
	LB_STEP, LB_STEPSHIFT, LB_STEPSCALE, LB_STEPANGLE, LB_JUSTIFY, LB_WIDTH, LB_HEIGHT, LB_PROJECT, NUM_LABELS };
#define SURF_WIDTH	380		// floating client size
#define SURF_HEIGHT	284

TexDef		g_texdefEdit;
unsigned	g_nEditSurfMixed;

/*
==============
WndSurf_ClearEditTexdef
===============
*/
void WndSurf_ClearEditTexdef()
{
	g_texdefEdit.Reset();
	g_nEditSurfMixed = 0;
}

/*
==============
WndSurf_AddToEditTexdef
===============
*/
void WndSurf_AddToEditTexdef(Face* f)
{
	// it either matches the value we already have, or it's a mixed field and thus blank
	if (!(g_nEditSurfMixed & SFI_NAME) && (f->texdef.Name() != g_texdefEdit.Name()))
		g_nEditSurfMixed |= SFI_NAME;

	if (!(g_nEditSurfMixed & SFI_SHIFTX) && f->texdef.shift[0] != g_texdefEdit.shift[0])
		g_nEditSurfMixed |= SFI_SHIFTX;
	if (!(g_nEditSurfMixed & SFI_SHIFTY) && f->texdef.shift[1] != g_texdefEdit.shift[1])
		g_nEditSurfMixed |= SFI_SHIFTY;

	if (!(g_nEditSurfMixed & SFI_SCALEX) && f->texdef.scale[0] != g_texdefEdit.scale[0])
		g_nEditSurfMixed |= SFI_SCALEX;
	if (!(g_nEditSurfMixed & SFI_SCALEY) && f->texdef.scale[1] != g_texdefEdit.scale[1])
		g_nEditSurfMixed |= SFI_SCALEY;

	if (!(g_nEditSurfMixed & SFI_ROTATE) && f->texdef.rotate != g_texdefEdit.rotate)
		g_nEditSurfMixed |= SFI_ROTATE;
}

/*
==============
WndSurf_RefreshEditTexdef

Union the texdefs of every face in the selection
===============
*/
void WndSurf_RefreshEditTexdef()
{
	if (!g_hwndSurfaceDlg)
		return;

	WndSurf_ClearEditTexdef();
	g_texdefEdit = g_qeglobals.d_workTexDef;

	if (Selection::NumFaces())
	{
		for (auto fIt = Selection::faces.begin(); fIt != Selection::faces.end(); ++fIt)
		{
			if (fIt == Selection::faces.begin())
				g_texdefEdit = (*fIt)->texdef;
			else
				WndSurf_AddToEditTexdef((*fIt));
		}
		return;
	}

	if (Selection::HasBrushes())
	{
		bool first = true;
		for (Brush *b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = b->Next())
		{
			if (b->owner->IsPoint())
				continue;
			for (Face *f = b->faces; f; f = f->fnext)
			{
				if (first)
				{
					g_texdefEdit = f->texdef;
					first = false;
					continue;
				}
				WndSurf_AddToEditTexdef(f);
			}
		}
		return;
	}
}


/*
==============
WndSurf_SetField

only touch a field that is really changing, to keep the window from flickering
==============
*/
static void WndSurf_SetField(int id, const std::string &text)
{
	if (GetDialogText(g_hwndSurfaceDlg, id) != text)
		SetDialogText(g_hwndSurfaceDlg, id, text);
	SendDlgItemMessage(g_hwndSurfaceDlg, id, EM_SETMODIFY, FALSE, 0);
}

static std::string WndSurf_Number(float f, unsigned mixed)
{
	if (g_nEditSurfMixed & mixed)
		return "";		// the faces disagree
	return strlib::DoubleToStringNice(f);
}

/*
==============
WndSurf_FromEditTexdef

Set the window fields to mirror the edit texdef
===============
*/
void WndSurf_FromEditTexdef()
{
	TexDef &td = g_texdefEdit;
	char size[32] = "";

	// looking a texture up loads it, which crashes during startup before GL is
	// ready. with something selected, its textures are loaded already
	if ((Selection::NumFaces() || Selection::HasBrushes()) && !(g_nEditSurfMixed & SFI_NAME) && td.Tex())
		sprintf(size, "%i x %i", (int)td.Tex()->width, (int)td.Tex()->height);

	WndSurf_SetField(SI_TEXTURE, (g_nEditSurfMixed & SFI_NAME) ? std::string() : td.Name());
	WndSurf_SetField(SI_SIZE, size);
	WndSurf_SetField(SI_SHIFTX, WndSurf_Number(td.shift[0], SFI_SHIFTX));
	WndSurf_SetField(SI_SHIFTY, WndSurf_Number(td.shift[1], SFI_SHIFTY));
	WndSurf_SetField(SI_SCALEX, WndSurf_Number(td.scale[0], SFI_SCALEX));
	WndSurf_SetField(SI_SCALEY, WndSurf_Number(td.scale[1], SFI_SCALEY));
	WndSurf_SetField(SI_ANGLE, WndSurf_Number(td.rotate, SFI_ROTATE));
}

static void WndSurf_Redraw()
{
	WndMain_UpdateWindows(W_CAMERA | W_SURF);
}

/*
==============
WndSurf_ApplyField

a value was typed: change just that one on the selection
===============
*/
static void WndSurf_ApplyField(int id)
{
	if (!SendDlgItemMessage(g_hwndSurfaceDlg, id, EM_GETMODIFY, 0, 0))
		return;
	SendDlgItemMessage(g_hwndSurfaceDlg, id, EM_SETMODIFY, FALSE, 0);

	std::string text = GetDialogText(g_hwndSurfaceDlg, id);
	if (text.empty() || text[0] <= ' ')
		return;

	TexDef td;
	unsigned field;
	float value = (float)atof(text.c_str());

	switch (id)
	{
	case SI_TEXTURE:	td.Set(text);			field = SFI_NAME;	break;
	case SI_SHIFTX:		td.shift[0] = value;	field = SFI_SHIFTX;	break;
	case SI_SHIFTY:		td.shift[1] = value;	field = SFI_SHIFTY;	break;
	case SI_SCALEX:		td.scale[0] = value;	field = SFI_SCALEX;	break;
	case SI_SCALEY:		td.scale[1] = value;	field = SFI_SCALEY;	break;
	case SI_ANGLE:		td.rotate = value;		field = SFI_ROTATE;	break;
	default: return;
	}
	if ((field == SFI_SCALEX || field == SFI_SCALEY) && value == 0)
	{
		WndSurf_UpdateUI();		// put the old value back
		return;
	}

	Surface::SetTexdef(td, SFI_ALL & ~field);
	WndSurf_Redraw();
}

// change each selected face on its own, as one undo step
static void WndSurf_ModifyFaces(void (*change)(Face*, int), int arg)
{
	if (!Selection::NumFaces() && !Selection::HasBrushes())
		return;

	CmdTextureMod *cmd = new CmdTextureMod();
	if (Selection::HasBrushes())
		cmd->UseBrushes(&g_brSelectedBrushes);
	else
		cmd->UseFaces(Selection::faces);
	cmd->Modify(change, arg);
	g_cmdQueue.Complete(cmd);
	WndSurf_Redraw();
}

static void WndSurf_FlipFace(Face *f, int axis)
{
	f->texdef.scale[axis] = -f->texdef.scale[axis];
}

static void WndSurf_ResetFace(Face *f, int)
{
	f->texdef.shift[0] = f->texdef.shift[1] = 0;
	f->texdef.scale[0] = f->texdef.scale[1] = g_qeglobals.d_fDefaultTexScale;
	f->texdef.rotate = 0;
	f->texdef.valve = false;	// a Valve220 map gets fresh axes on rebuild
}

// line an edge (or the middle) of the texture up with the face
static void WndSurf_JustifyFace(Face *f, int how)
{
	Winding &w = f->GetWinding();
	if (!w.Count())
		return;

	float smin = w[0]->s, smax = smin, tmin = w[0]->t, tmax = tmin;
	for (int i = 1; i < w.Count(); i++)
	{
		smin = min(smin, w[i]->s);
		smax = max(smax, w[i]->s);
		tmin = min(tmin, w[i]->t);
		tmax = max(tmax, w[i]->t);
	}

	// s and t count whole textures, shift counts texels
	float s = 0, t = 0;
	switch (how)
	{
	case SI_LEFT:	s = roundf(smin) - smin; break;
	case SI_RIGHT:	s = roundf(smax) - smax; break;
	case SI_TOP:	t = roundf(tmin) - tmin; break;
	case SI_BOTTOM:	t = roundf(tmax) - tmax; break;
	case SI_CENTER:
		s = floorf((smin + smax) / 2) + 0.5f - (smin + smax) / 2;
		t = floorf((tmin + tmax) / 2) + 0.5f - (tmin + tmax) / 2;
		break;
	}
	f->texdef.shift[0] += s * f->texdef.Tex()->width;
	f->texdef.shift[1] += t * f->texdef.Tex()->height;
}

/*
=================
WndSurf_ReadSteps
=================
*/
static float WndSurf_ReadStep(int id, float fallback)
{
	float f = (float)fabs(atof(GetDialogText(g_hwndSurfaceDlg, id).c_str()));
	return f > 0 ? f : fallback;
}

static void WndSurf_ReadSettings()
{
	g_nStepShift = max(1, (int)WndSurf_ReadStep(SI_STEPSHIFT, (float)g_nStepShift));
	g_fStepScale = WndSurf_ReadStep(SI_STEPSCALE, g_fStepScale);
	g_fStepAngle = WndSurf_ReadStep(SI_STEPANGLE, g_fStepAngle);
	g_fTexFitW = WndSurf_ReadStep(SI_FITW, g_fTexFitW);
	g_fTexFitH = WndSurf_ReadStep(SI_FITH, g_fTexFitH);
}

/*
=================
WndSurf_Spin

Shift is a coarser step and Ctrl a finer one
=================
*/
static void WndSurf_Spin(int id, int delta)
{
	int dir = delta > 0 ? -1 : 1;
	float mod = GetKeyState(VK_SHIFT) < 0 ? 4.0f : GetKeyState(VK_CONTROL) < 0 ? 0.2f : 1.0f;

	WndSurf_ReadSettings();
	int shift = GetKeyState(VK_CONTROL) < 0 ? 1 : (int)(g_nStepShift * mod);

	switch (id)
	{
	case SI_SPINSHIFTX:	g_texTool->ShiftTexture(dir * shift, 0); break;
	case SI_SPINSHIFTY:	g_texTool->ShiftTexture(0, dir * shift); break;
	case SI_SPINSCALEX:	g_texTool->ScaleTexture(dir * g_fStepScale * mod, 0); break;
	case SI_SPINSCALEY:	g_texTool->ScaleTexture(0, dir * g_fStepScale * mod); break;
	case SI_SPINANGLE:	g_texTool->RotateTexture(dir * g_fStepAngle * mod); break;
	case SI_SPINFITW:
	case SI_SPINFITH:
		{
			int edit = id == SI_SPINFITW ? SI_FITW : SI_FITH;
			float f = WndSurf_ReadStep(edit, 1) + dir * (mod < 1 ? 0.01f : mod > 1 ? 1.0f : 0.25f);
			WndSurf_SetField(edit, strlib::DoubleToStringNice(max(0.01f, f)));
		}
		return;
	default: return;
	}
	WndSurf_Redraw();
}

/*
=================
WndSurf_Button
=================
*/
static void WndSurf_Button(int id)
{
	switch (id)
	{
	case SI_FLIPH:		WndSurf_ModifyFaces(WndSurf_FlipFace, 0); break;
	case SI_FLIPV:		WndSurf_ModifyFaces(WndSurf_FlipFace, 1); break;
	case SI_RESET:		WndSurf_ModifyFaces(WndSurf_ResetFace, 0); break;
	case SI_ROTLEFT:	g_texTool->RotateTexture(-90); WndSurf_Redraw(); break;
	case SI_ROTRIGHT:	g_texTool->RotateTexture(90); WndSurf_Redraw(); break;
	case SI_MATCHGRID:
		g_nStepShift = max(1, (int)g_qeglobals.d_nGridSize);
		WndSurf_SetField(SI_STEPSHIFT, strlib::DoubleToStringNice((float)g_nStepShift));
		break;
	case SI_LEFT: case SI_RIGHT: case SI_TOP: case SI_BOTTOM: case SI_CENTER:
		WndSurf_ModifyFaces(WndSurf_JustifyFace, id);
		break;
	case SI_FIT:
		if (Selection::NumFaces() || Selection::HasBrushes())
		{
			WndSurf_ReadSettings();
			g_texTool->FitTexture(g_fTexFitH, g_fTexFitW);
			WndSurf_Redraw();
		}
		break;
	case SI_AXIAL:	g_cfgEditor.TexProjectionMode = TEX_PROJECT_AXIAL; break;
	case SI_FACE:	g_cfgEditor.TexProjectionMode = TEX_PROJECT_FACE; break;
	}
}

// ========================================================

static HWND WndSurf_Control(HWND dlg, const char *cls, const char *text, DWORD style, int id)
{
	HWND w = CreateWindowExA(0, cls, text, WS_CHILD | WS_VISIBLE | style, 0, 0, 10, 10,
		dlg, (HMENU)(INT_PTR)id, g_qeglobals.d_hInstance, NULL);
	SendMessage(w, WM_SETFONT, (WPARAM)Theme::UIFont(), FALSE);
	return w;
}

static void WndSurf_CreateControls(HWND dlg)
{
	static const char *labels[NUM_LABELS] = { "Texture", "Offset X", "Offset Y", "Scale X", "Scale Y", "Angle",
		"Step", "offset", "scale", "angle", "Justify", "Width", "Height", "Project" };
	for (int i = 0; i < NUM_LABELS; i++)
		WndSurf_Control(dlg, "STATIC", labels[i], SS_CENTERIMAGE, SI_LABEL + i);
	WndSurf_Control(dlg, "STATIC", "", SS_CENTERIMAGE | SS_RIGHT, SI_SIZE);

	// created in tab order
	const DWORD edit = ES_AUTOHSCROLL | WS_TABSTOP;
	const DWORD button = BS_PUSHBUTTON | WS_TABSTOP;
	WndSurf_Control(dlg, "EDIT", "", edit, SI_TEXTURE);
	for (int id = SI_SHIFTX; id <= SI_ANGLE; id++)
	{
		WndSurf_Control(dlg, "EDIT", "", edit, id);
		WndSurf_Control(dlg, UPDOWN_CLASSA, "", UDS_ARROWKEYS, id - SI_SHIFTX + SI_SPINSHIFTX);
	}
	for (int id = SI_STEPSHIFT; id <= SI_STEPANGLE; id++)
		WndSurf_Control(dlg, "EDIT", "", edit, id);

	static const struct { int id; const char *text; } buttons[] = {
		{ SI_FLIPH, "Flip H" }, { SI_FLIPV, "Flip V" }, { SI_ROTLEFT, "-90\xB0" }, { SI_ROTRIGHT, "+90\xB0" },
		{ SI_RESET, "Reset" }, { SI_MATCHGRID, "Match Grid" },
		{ SI_LEFT, "Left" }, { SI_RIGHT, "Right" }, { SI_TOP, "Top" }, { SI_BOTTOM, "Bottom" }, { SI_CENTER, "Center" },
		{ SI_FIT, "Fit" } };
	for (auto &b : buttons)
		WndSurf_Control(dlg, "BUTTON", b.text, button, b.id);

	WndSurf_Control(dlg, "EDIT", "", edit, SI_FITW);
	WndSurf_Control(dlg, UPDOWN_CLASSA, "", UDS_ARROWKEYS, SI_SPINFITW);
	WndSurf_Control(dlg, "EDIT", "", edit, SI_FITH);
	WndSurf_Control(dlg, UPDOWN_CLASSA, "", UDS_ARROWKEYS, SI_SPINFITH);
	WndSurf_Control(dlg, "BUTTON", "Axial", BS_AUTORADIOBUTTON | WS_GROUP | WS_TABSTOP, SI_AXIAL);
	WndSurf_Control(dlg, "BUTTON", "Face", BS_AUTORADIOBUTTON, SI_FACE);

	WndSurf_SetField(SI_STEPSHIFT, strlib::DoubleToStringNice((float)g_nStepShift));
	WndSurf_SetField(SI_STEPSCALE, strlib::DoubleToStringNice(g_fStepScale));
	WndSurf_SetField(SI_STEPANGLE, strlib::DoubleToStringNice(g_fStepAngle));
	WndSurf_SetField(SI_FITW, strlib::DoubleToStringNice(g_fTexFitW));
	WndSurf_SetField(SI_FITH, strlib::DoubleToStringNice(g_fTexFitH));
}

/*
=================
WndSurf_Layout
=================
*/
static void WndSurf_Place(int id, int x, int y, int w, int h = 24)
{
	MoveWindow(GetDlgItem(g_hwndSurfaceDlg, id), x, y, max(0, w), h, TRUE);
}

static void WndSurf_PlaceNumber(int edit, int spin, int x, int y, int w)
{
	WndSurf_Place(edit, x, y, w - 17);
	WndSurf_Place(spin, x + w - 17, y, 17);
}

// a row of equal width buttons
static void WndSurf_PlaceRow(const int *ids, int count, int x, int y, int w)
{
	for (int i = 0; i < count; i++)
	{
		int l = x + (w + 4) * i / count, r = x + (w + 4) * (i + 1) / count - 4;
		WndSurf_Place(ids[i], l, y, r - l, 26);
	}
}

static void WndSurf_Layout()
{
	RECT rc;
	GetClientRect(g_hwndSurfaceDlg, &rc);

	const int m = 10, label = 58;
	int w = max(300, min(520, (int)rc.right)) - m * 2;
	int x = max(m, ((int)rc.right - w) / 2);
	int half = (w - 12) / 2;
	int x2 = x + half + 12;
	int y = 8;

	WndSurf_Place(SI_LABEL + LB_TEXTURE, x, y, label);
	WndSurf_Place(SI_TEXTURE, x + label, y, w - label - 84);
	WndSurf_Place(SI_SIZE, x + w - 80, y, 80);
	y += 28;

	for (int i = 0; i < 5; i++)
	{
		// offsets and scales side by side, angle on its own
		int col = (i & 1) ? x2 : x;
		WndSurf_Place(SI_LABEL + LB_SHIFTX + i, col, y, label);
		WndSurf_PlaceNumber(SI_SHIFTX + i, SI_SPINSHIFTX + i, col + label, y, half - label);
		if ((i & 1) || i == 4)
			y += 28;
	}
	WndSurf_Place(SI_MATCHGRID, x2 + label, y - 28, half - label);	// beside the angle
	y += 4;

	int third = (w - 40) / 3;
	WndSurf_Place(SI_LABEL + LB_STEP, x, y, 40);
	for (int i = 0; i < 3; i++)
	{
		int col = x + 40 + third * i;
		WndSurf_Place(SI_LABEL + LB_STEPSHIFT + i, col, y, 40);
		WndSurf_Place(SI_STEPSHIFT + i, col + 42, y, third - 48);
	}
	y += 32;

	static const int flips[] = { SI_FLIPH, SI_FLIPV, SI_ROTLEFT, SI_ROTRIGHT, SI_RESET };
	static const int justify[] = { SI_LEFT, SI_RIGHT, SI_TOP, SI_BOTTOM, SI_CENTER };
	WndSurf_PlaceRow(flips, 5, x, y, w);
	y += 30;

	WndSurf_Place(SI_LABEL + LB_JUSTIFY, x, y, label);
	WndSurf_PlaceRow(justify, 5, x + label, y, w - label);
	y += 32;

	int fit = (w - 66) / 2;
	WndSurf_Place(SI_FIT, x, y, 58, 26);
	WndSurf_Place(SI_LABEL + LB_WIDTH, x + 66, y, 44);
	WndSurf_PlaceNumber(SI_FITW, SI_SPINFITW, x + 110, y, fit - 50);
	WndSurf_Place(SI_LABEL + LB_HEIGHT, x + 66 + fit, y, 46);
	WndSurf_PlaceNumber(SI_FITH, SI_SPINFITH, x + 112 + fit, y, fit - 46);
	y += 32;

	WndSurf_Place(SI_LABEL + LB_PROJECT, x, y, label);
	WndSurf_Place(SI_AXIAL, x + label, y, 70);
	WndSurf_Place(SI_FACE, x + label + 78, y, 70);

	RedrawWindow(g_hwndSurfaceDlg, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
}

/*
============
SurfaceDlgProc
============
*/
INT_PTR CALLBACK SurfaceDlgProc(
	HWND	hwndDlg,// handle to dialog box
	UINT	uMsg,	// message
	WPARAM	wParam,	// first message parameter
	LPARAM	lParam 	// second message parameter
	)
{
	INT_PTR themed;
	if (Theme::DialogMessage(hwndDlg, uMsg, wParam, lParam, themed))
		return themed;

	switch (uMsg)
	{
	case WM_INITDIALOG:
		g_hwndSurfaceDlg = hwndDlg;
		WndSurf_CreateControls(hwndDlg);
		Theme::DarkDialog(hwndDlg);
		Window::DarkTitleBar(hwndDlg);
		{
			RECT r = { 0, 0, SURF_WIDTH, SURF_HEIGHT };
			AdjustWindowRectEx(&r, GetWindowLong(hwndDlg, GWL_STYLE), FALSE, GetWindowLong(hwndDlg, GWL_EXSTYLE));
			SetWindowPos(hwndDlg, NULL, 0, 0, r.right - r.left, r.bottom - r.top, SWP_NOMOVE | SWP_NOZORDER);
		}
		WndSurf_Layout();
		WndSurf_UpdateUI();
		return TRUE;

	case WM_SIZE:
	{
		static HWND laidOut;
		static int width;
		if (g_hwndSurfaceDlg == hwndDlg && (laidOut != hwndDlg || width != LOWORD(lParam)))
		{
			laidOut = hwndDlg;
			width = LOWORD(lParam);
			WndSurf_Layout();
		}
	}
		return TRUE;

	case WM_CLOSE:
		WndSurf_Close();
		return TRUE;

	case WM_COMMAND:
	{
		int id = LOWORD(wParam), code = HIWORD(wParam);

		if (id == IDOK)		// Enter
		{
			HWND focus = GetFocus();
			if (focus && IsChild(hwndDlg, focus))
			{
				int field = GetDlgCtrlID(focus);
				WndSurf_ApplyField(field);
				if (field >= SI_TEXTURE && field <= SI_ANGLE)
					SendMessage(focus, EM_SETSEL, 0, -1);
			}
			return TRUE;
		}
		if (id == IDCANCEL)	// Esc
		{
			if (g_bSurfDocked)
				SetFocus(g_hwndMain);
			else
				WndSurf_Close();
			return TRUE;
		}
		if (code == EN_KILLFOCUS && g_hwndSurfaceDlg)
		{
			WndSurf_ApplyField(id);
			return TRUE;
		}
		if (code == BN_CLICKED && id >= SI_FLIPH && id <= SI_FACE)
		{
			WndSurf_Button(id);
			if (g_bSurfDocked)
				SetFocus(g_hwndMain);	// hotkeys keep working
			return TRUE;
		}
		return 0;
	}

	case WM_NOTIFY:
		if (((LPNMHDR)lParam)->code == UDN_DELTAPOS)
			WndSurf_Spin((int)wParam, ((LPNMUPDOWN)lParam)->iDelta);
		return TRUE;
	}
	return FALSE; // eerie
}


// ========================================================


/*
==============
WndSurf_UpdateUI
===============
*/
void WndSurf_UpdateUI()
{
	if (!g_hwndSurfaceDlg)
		return;

	CheckRadioButton(g_hwndSurfaceDlg, SI_AXIAL, SI_FACE,
		g_cfgEditor.TexProjectionMode == TEX_PROJECT_FACE ? SI_FACE : SI_AXIAL);

	WndSurf_RefreshEditTexdef();
	WndSurf_FromEditTexdef();
}

/*
============
WndSurf_Close
============
*/
void WndSurf_Close()
{
	if (g_bSurfDocked || !g_hwndSurfaceDlg)
		return;		// part of the side panel; Esc doesn't take it away

	WndSurf_ReadSettings();

	HWND dlg = g_hwndSurfaceDlg;
	g_hwndSurfaceDlg = NULL;
	DestroyWindow(dlg);
}

int WndSurf_Height()
{
	return SURF_HEIGHT;
}

/*
============
WndSurf_Create
============
*/
void WndSurf_Create()
{
	if (g_hwndSurfaceDlg)
	{
		SetFocus(g_hwndSurfaceDlg);
		return;
	}

	// lunaran: modeless surface editor
	CreateDialog(g_qeglobals.d_hInstance, MAKEINTRESOURCE(IDD_SURFACE), g_hwndMain, SurfaceDlgProc);
}

/*
============
WndSurf_Dock
============
*/
void WndSurf_Dock()
{
	if (g_bSurfDocked)
		return;
	WndSurf_Close();
	WndSurf_Create();
	if (!g_hwndSurfaceDlg)
		return;

	ShowWindow(g_hwndSurfaceDlg, SW_HIDE);
	RECT rc;
	GetClientRect(g_hwndSurfaceDlg, &rc);
	LONG style = GetWindowLong(g_hwndSurfaceDlg, GWL_STYLE);
	style &= ~(WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME | WS_VISIBLE);
	SetWindowLong(g_hwndSurfaceDlg, GWL_STYLE, style | WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS);
	SetWindowLong(g_hwndSurfaceDlg, GWL_EXSTYLE, WS_EX_CONTROLPARENT);
	SetParent(g_hwndSurfaceDlg, g_hwndMain);
	SetWindowPos(g_hwndSurfaceDlg, NULL, 0, 0, rc.right, rc.bottom, SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
	g_bSurfDocked = true;
}

/*
============
WndSurf_Undock
============
*/
void WndSurf_Undock()
{
	if (!g_bSurfDocked)
		return;
	g_bSurfDocked = false;
	WndSurf_Close();
}
