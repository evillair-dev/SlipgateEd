//==============================
//	WndSurf.c
//==============================

#include "pre.h"
#include "qe3.h"
#include "win_dlg.h"
#include "WndSurf.h"
#include "TextureTool.h"
#include "select.h"
#include "map.h"
#include "Log.h"
#include "surface.h"
#include "strlib.h"
#include "Theme.h"
#include "Window.h"
#include "CmdTextureMod.h"
#include "WindowGL.h"
#include "ImGuiHost.h"
#include "UVStrip.h"
#include "imgui/imgui.h"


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
	SI_UVVIEW,
	SI_LABEL			// first of the plain labels
};
enum { LB_TEXTURE, LB_OFFSET, LB_SCALE, LB_ANGLE,
	LB_STEPSHIFT, LB_STEPSCALE, LB_STEPANGLE, LB_JUSTIFY, LB_WIDTH, LB_HEIGHT, LB_PROJECT, NUM_LABELS };
#define SURF_WIDTH	380		// floating client size
#define SURF_FIELDS	300		// height of the controls under the UV view
#define SURF_HEIGHT	(SURF_FIELDS + 260)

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

static bool WndSurf_Strip();

// unwrapped faces: the texture's place on the whole layout, instead of a different one per face
static void WndSurf_StripToEditTexdef()
{
	if (!WndSurf_Strip())
		return;
	const UVStrip::Params &p = UVStrip::Get();
	Texture *tex = (g_nEditSurfMixed & SFI_NAME) ? nullptr : g_texdefEdit.Tex();
	const double off[2] = { p.ou, p.ov };
	for (int i = 0; i < 2; i++)
	{
		const int size = tex ? (i ? tex->height : tex->width) : 0;
		double v = size > 0 ? off[i] - floor(off[i] / size) * size : off[i];
		if (size > 0 && size - v < 0.0005)
			v = 0;
		g_texdefEdit.shift[i] = (float)(floor(v * 1000 + 0.5) / 1000);
	}
	g_texdefEdit.scale[0] = (float)p.su;
	g_texdefEdit.scale[1] = (float)p.sv;
	g_texdefEdit.rotate = (float)p.ang;
	g_nEditSurfMixed &= SFI_NAME;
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
		WndSurf_StripToEditTexdef();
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
static void WndSurf_PanelRedraw();
static void WndSurf_SetField(int id, const std::string &text)
{
	WndSurf_PanelRedraw();	// the ImGui panel shows these fields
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

static glm::dvec2 WndSurf_StripPivot();		// what numbers typed for unwrapped faces turn and scale about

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
	if (field != SFI_NAME && WndSurf_Strip())
	{
		UVStrip::Params p = UVStrip::Get();
		switch (field)
		{
		case SFI_SHIFTX:	p.ou = value; break;
		case SFI_SHIFTY:	p.ov = value; break;
		case SFI_SCALEX:	p.su = value; break;
		case SFI_SCALEY:	p.sv = value; break;
		case SFI_ROTATE:	p.ang = UVStrip::Wrap(value); break;
		}
		if (field == SFI_ROTATE || field == SFI_SCALEX || field == SFI_SCALEY)
			p = UVStrip::KeepAt(p, UVStrip::Get(), WndSurf_StripPivot());
		UVStrip::Apply(p);
		WndSurf_Redraw();
		return;
	}
	if (field == SFI_ROTATE && (Selection::NumFaces() || Selection::HasBrushes()))
	{	// turn about each face's middle, like the buttons and spinner
		CmdTextureMod *cmd = new CmdTextureMod();
		if (Selection::HasBrushes())
			cmd->UseBrushes(&g_brSelectedBrushes);
		else
			cmd->UseFaces(Selection::faces);
		cmd->Rotate(value, true);
		g_cmdQueue.Complete(cmd);
		WndSurf_Redraw();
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

static void WndSurf_UVTexel(Face *f, const TexDef &td, const dvec3 &p, double &u, double &v);

// mirror the texture about the middle of the face, so it stays where it was.
// texel = projection / scale + shift: negating the scale alone mirrors about
// texel 0, far off the face, which shifted the pattern
static void WndSurf_FlipFace(Face *f, int axis)
{
	double lo = 1e30, hi = -1e30;
	if (f->HasWinding())
	{
		Winding &w = f->GetWinding();
		for (int i = 0; i < w.Count(); i++)
		{
			double uv[2];
			WndSurf_UVTexel(f, f->texdef, dvec3(w[i]->point), uv[0], uv[1]);
			lo = (std::min)(lo, uv[axis]);
			hi = (std::max)(hi, uv[axis]);
		}
	}
	f->texdef.scale[axis] = -f->texdef.scale[axis];
	if (lo <= hi)
	{	// keep the middle texel in place: shift' = 2 * middle - shift
		double mid = (lo + hi) * 0.5;
		f->texdef.shift[axis] = (float)(2 * mid - f->texdef.shift[axis]);
		Texture *tex = f->texdef.Tex();
		int size = tex ? (axis ? tex->height : tex->width) : 0;
		if (size > 0)	// keep the number small
			f->texdef.shift[axis] = fmodf(f->texdef.shift[axis], (float)size);
		float r = roundf(f->texdef.shift[axis]);
		if (fabsf(f->texdef.shift[axis] - r) < 0.01f)	// no float creep on whole texels
			f->texdef.shift[axis] = r;
	}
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

	if (id >= SI_SPINSHIFTX && id <= SI_SPINANGLE && WndSurf_Strip())
	{	// unwrapped faces go together
		UVStrip::Params p = UVStrip::Get();
		auto step = [&](double v) { v += dir * g_fStepScale * mod; return fabs(v) < 0.0005 ? (double)(dir * g_fStepScale * mod) : v; };
		switch (id)
		{
		case SI_SPINSHIFTX:	p.ou += dir * shift; break;
		case SI_SPINSHIFTY:	p.ov += dir * shift; break;
		case SI_SPINSCALEX:	p.su = step(p.su); break;
		case SI_SPINSCALEY:	p.sv = step(p.sv); break;
		case SI_SPINANGLE:	p.ang = UVStrip::Wrap(p.ang + dir * g_fStepAngle * mod); break;
		}
		if (id >= SI_SPINSCALEX)
			p = UVStrip::KeepAt(p, UVStrip::Get(), WndSurf_StripPivot());
		UVStrip::Apply(p);
		WndSurf_Redraw();
		return;
	}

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

// the buttons on unwrapped faces: the whole layout is treated as one face
static bool WndSurf_StripButton(int id)
{
	switch (id)
	{
	case SI_FLIPH: case SI_FLIPV: case SI_ROTLEFT: case SI_ROTRIGHT: case SI_FIT:
	case SI_LEFT: case SI_RIGHT: case SI_TOP: case SI_BOTTOM: case SI_CENTER:
		break;
	default:
		return false;	// Reset too: that puts every face back on its own
	}
	if (!WndSurf_Strip())
		return false;

	const UVStrip::Params was = UVStrip::Get();
	UVStrip::Params p = was;
	const glm::dvec2 size = UVStrip::Size(), mid = size * 0.5;
	Texture *tex = Selection::faces.front()->texdef.Tex();
	const double tile[2] = { (double)(std::max)(1, tex ? tex->width : 1), (double)(std::max)(1, tex ? tex->height : 1) };
	switch (id)
	{
	case SI_FLIPH:		p.su = -p.su; p = UVStrip::KeepAt(p, was, mid); break;
	case SI_FLIPV:		p.sv = -p.sv; p = UVStrip::KeepAt(p, was, mid); break;
	case SI_ROTLEFT:	p.ang = UVStrip::Wrap(p.ang - 90); p = UVStrip::KeepAt(p, was, mid); break;
	case SI_ROTRIGHT:	p.ang = UVStrip::Wrap(p.ang + 90); p = UVStrip::KeepAt(p, was, mid); break;

	case SI_FIT:
	{
		// W and H count the repeats of the texture. One single copy stretched along a whole curve is no
		// use, so 1 along the long side means as many as keep the texture's proportions
		WndSurf_ReadSettings();
		p.ang = UVStrip::Wrap(floor(p.ang / 90 + 0.5) * 90);
		const int odd = (int)floor(fabs(p.ang) / 90 + 0.5) % 2;	// turned: the texture's X runs down the layout
		const double len[2] = { (std::max)(1.0, odd ? size.y : size.x), (std::max)(1.0, odd ? size.x : size.y) };
		double count[2] = { g_fTexFitW, g_fTexFitH };
		const int along = len[1] > len[0];
		if (count[along] == 1)
		{
			const double sc = len[!along] / (count[!along] * tile[!along]);
			count[along] = (std::max)(1.0, floor(len[along] / (sc * tile[along]) + 0.5));
		}
		p.su = (p.su < 0 ? -1 : 1) * len[0] / (count[0] * tile[0]);
		p.sv = (p.sv < 0 ? -1 : 1) * len[1] / (count[1] * tile[1]);
		p.ou = p.ov = 0;
		break;
	}

	default:
	{	// justify
		glm::dvec2 lo(1e30), hi(-1e30);
		for (int i = 0; i < 4; i++)
		{
			const glm::dvec2 t = UVStrip::Texel(p, glm::dvec2(i & 1 ? size.x : 0, i & 2 ? size.y : 0));
			lo = glm::min(lo, t);
			hi = glm::max(hi, t);
		}
		auto onto = [](double at, double t) { return floor(at / t + 0.5) * t - at; };
		if (id == SI_LEFT)			p.ou += onto(lo.x, tile[0]);
		else if (id == SI_RIGHT)	p.ou += onto(hi.x, tile[0]);
		else if (id == SI_TOP)		p.ov += onto(lo.y, tile[1]);
		else if (id == SI_BOTTOM)	p.ov += onto(hi.y, tile[1]);
		else
		{
			const glm::dvec2 m = (lo + hi) * 0.5;
			p.ou += (floor(m.x / tile[0]) + 0.5) * tile[0] - m.x;
			p.ov += (floor(m.y / tile[1]) + 0.5) * tile[1] - m.y;
		}
	}
	}
	UVStrip::Apply(p);
	WndSurf_Redraw();
	return true;
}

/*
=================
WndSurf_Button
=================
*/
static void WndSurf_Button(int id)
{
	if (WndSurf_StripButton(id))
		return;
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
	static const char *labels[NUM_LABELS] = { "Texture", "Offset", "Scale", "Angle",
		"step", "step", "step", "Justify", "W", "H", "Projection" };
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
=====================================================================

UV VIEW

The selected face seen straight on, with its texture tiled across the
whole view, like TrenchBroom's. The face stays still and upright; the
texture moves, turns and stretches around it.
Wheel zooms, right or middle drag pans, double-click or the fit button in
the top right corner fits the face again. A hint line along the bottom says
what a drag on the thing under the mouse does. Other selected faces are drawn
where they sit on the texture.
Unwrap (top right, with two or more faces selected) lays the faces out flat, a
curve as a straight strip, with one texture across them. From then on the view
shows that layout, and everything here works on it as if it were one face.
Left drag shifts the texture; its edges snap to the face's corners, and
Ctrl drags freely (still whole texels).
The square is the pivot: drag it to move it (it snaps to corners, edge
middles and the center). Drag the ring around it to turn the texture about
the pivot, in 15 degree steps or lined up with a face edge; Ctrl turns freely.
The pivot starts on the lower left corner of the texture tile under the
face's center.
Inside the ring is the scale widget: drag the X or Y knob to stretch that
way, or the corner knob for both, about the pivot. Scales snap to 0.05 steps
(Ctrl: free), and Shift keeps the X/Y ratio.

=====================================================================
*/

#define SURF_UVCLASS	"SurfUVView"
#define SURF_UVMIN		110		// the view never gets shorter than this

static struct
{
	HWND	wnd = NULL;
	HDC		dc = NULL;
	HGLRC	rc = NULL;
	Face	*face = nullptr;	// the face the view was last fitted to
	float	zoom = 1;			// screen pixels per world unit
	float	panX = 0, panY = 0;	// view center, from the face's center
	bool	panning = false;
	POINT	last = {};
	bool	strip = false;		// the selected faces are unwrapped: the view shows their layout (see UVStrip.h)
	UVStrip::Params	strip0;		// the texture on it when the drag began
	std::vector<Face*> shown;	// what the view was last fitted to
	bool	shownStrip = false;

	// the pivot, on the face, and the screen layout it was last drawn with
	glm::dvec2	pivot;
	double	cx = 0, cy = 0;			// view center on the face
	int		w = 0, h = 0;
	glm::dvec2	uDir = glm::dvec2(1, 0);	// the texture's X direction on screen
	int		hover = 0;				// UVHIT_*, to light up what the mouse is over

	// left drag: move the pivot
	bool	pivoting = false;
	glm::dvec2	pivotGrab;			// pivot minus the cursor, on the face
	std::vector<glm::dvec2> snaps;	// corners, edge middles, center

	// left drag on the ring: turn the texture
	bool	rotating = false;
	double	angle0 = 0, uAngle0 = 0, angleNow = 0;	// screen degrees
	float	rot0 = 0, rotApplied = 0;
	int		rotSign = 1;
	std::vector<double> edgeAngles;
	std::vector<std::pair<Face*, TexDef>> origTex;
	dvec3	pivotWorld;

	// left drag on a scale knob: stretch the texture
	bool	scaling = false;
	int		scaleAxis = 0;			// 0 X, 1 Y, 2 both
	glm::dvec2	scaleU, scaleV;		// the texture's X and Y on screen when the drag began
	double	grab[2] = { 1, 1 };		// the cursor in those terms when the drag began
	float	scaleRatio[2] = { 1, 1 };
	glm::dvec2	vDir = glm::dvec2(0, 1);	// the texture's Y direction on screen

	// left drag on an edge grip: skew the texture along that edge
	bool	skewing = false;
	int		skewEdge = 0;
	dvec3	skewE, skewN, skewQ;		// edge direction, inward normal, a point on the fixed far line (world)
	glm::dvec2	skewE2, skewGrab;		// edge direction and the cursor at the start, on the face
	glm::dvec2	skewM2;					// pivot out to the grip at the start, on the face
	double	skewD = 1, skewK = 0;		// face depth across the edge, and the skew applied (shear per unit)

	// left drag: shift the texture
	bool	shifting = false;
	POINT	start = {};
	CmdTextureMod *cmd = nullptr;	// one undo step for the whole drag
	int		appliedU = 0, appliedV = 0;	// texels shifted so far
	double	grad[2][2] = {};			// texels per world unit, from the face's x and y
	std::vector<glm::dvec2> startTex;	// the face's corners in texels when the drag began
	int		tileW = 1, tileH = 1;
} g_uv;

// face plane coordinates: x to the right, y down, both in world units
struct SurfUVBasis
{
	dvec3	origin, ex, ey;
	// texels from plane coordinates: u = a[0][0] x + a[0][1] y + a[0][2], v likewise
	double	a[2][3];
	double	inv[2][3];	// and back
	bool	ok;
};

// texture position of a world point, in texels, the same math as Winding::TextureCoordinates
static void WndSurf_UVTexel(Face *f, const TexDef &td, const dvec3 &p, double &u, double &v)
{
	double s, t;
	if (td.valve)
	{
		s = glm::dot(p, td.axis[0]);
		t = glm::dot(p, td.axis[1]);
	}
	else
	{
		dvec3 vecs[2];
		f->plane.GetTextureAxis(vecs[0], vecs[1]);
		double ss = glm::dot(p, vecs[0]), tt = glm::dot(p, vecs[1]);
		double ang = td.rotate / 180.0 * Q_PI;
		s = cos(ang) * ss - sin(ang) * tt;
		t = sin(ang) * ss + cos(ang) * tt;
	}
	u = s / (td.scale[0] ? td.scale[0] : 1) + td.shift[0];
	v = t / (td.scale[1] ? td.scale[1] : 1) + td.shift[1];
}

static void WndSurf_UVTexel(Face *f, const dvec3 &p, double &u, double &v)
{
	WndSurf_UVTexel(f, f->texdef, p, u, v);
}

static SurfUVBasis WndSurf_UVBasis(Face *f, const TexDef &td)
{
	SurfUVBasis b = {};
	dvec3 n = f->plane.normal, xv, yv;
	f->plane.GetTextureAxis(xv, yv);
	// the natural axes laid flat on the face, so an unrotated texture looks upright
	b.ex = xv - n * glm::dot(xv, n);
	if (glm::length(b.ex) < 0.001)
		b.ex = glm::cross(yv, n);
	b.ex = glm::normalize(b.ex);
	b.ey = yv - n * glm::dot(yv, n);
	b.ey = b.ey - b.ex * glm::dot(b.ey, b.ex);
	if (glm::length(b.ey) < 0.001)
		b.ey = glm::cross(n, b.ex);
	b.ey = glm::normalize(b.ey);
	b.origin = n * f->plane.dist;

	double u0, v0, ux, vx, uy, vy;
	WndSurf_UVTexel(f, td, b.origin, u0, v0);
	WndSurf_UVTexel(f, td, b.origin + b.ex, ux, vx);
	WndSurf_UVTexel(f, td, b.origin + b.ey, uy, vy);
	b.a[0][0] = ux - u0; b.a[0][1] = uy - u0; b.a[0][2] = u0;
	b.a[1][0] = vx - v0; b.a[1][1] = vy - v0; b.a[1][2] = v0;

	double det = b.a[0][0] * b.a[1][1] - b.a[0][1] * b.a[1][0];
	b.ok = fabs(det) > 1e-9;
	if (b.ok)
	{
		b.inv[0][0] = b.a[1][1] / det;  b.inv[0][1] = -b.a[0][1] / det;
		b.inv[1][0] = -b.a[1][0] / det; b.inv[1][1] = b.a[0][0] / det;
		b.inv[0][2] = -(b.inv[0][0] * u0 + b.inv[0][1] * v0);
		b.inv[1][2] = -(b.inv[1][0] * u0 + b.inv[1][1] * v0);
	}
	return b;
}

// is the view on a layout? fixed while something is dragged
static bool WndSurf_Strip()
{
	if (!(g_uv.shifting || g_uv.pivoting || g_uv.rotating || g_uv.scaling || g_uv.skewing))
		g_uv.strip = UVStrip::On();
	return g_uv.strip;
}

// the same for a layout: there the "plane" coordinates are the places on it
static SurfUVBasis WndSurf_StripBasis(const UVStrip::Params &p)
{
	SurfUVBasis b = {};
	const glm::dvec2 o = UVStrip::Texel(p, glm::dvec2(0)), x = UVStrip::Texel(p, glm::dvec2(1, 0)) - o, y = UVStrip::Texel(p, glm::dvec2(0, 1)) - o;
	b.a[0][0] = x.x; b.a[0][1] = y.x; b.a[0][2] = o.x;
	b.a[1][0] = x.y; b.a[1][1] = y.y; b.a[1][2] = o.y;
	const double det = x.x * y.y - y.x * x.y;
	b.ok = fabs(det) > 1e-9;
	if (b.ok)
	{
		b.inv[0][0] = y.y / det;  b.inv[0][1] = -y.x / det;
		b.inv[1][0] = -x.y / det; b.inv[1][1] = x.x / det;
		b.inv[0][2] = -(b.inv[0][0] * o.x + b.inv[0][1] * o.y);
		b.inv[1][2] = -(b.inv[1][0] * o.x + b.inv[1][1] * o.y);
	}
	return b;
}

static SurfUVBasis WndSurf_UVBasis(Face *f)
{
	return WndSurf_Strip() ? WndSurf_StripBasis(UVStrip::Get()) : WndSurf_UVBasis(f, f->texdef);
}

// the outlines in the view: every face of a layout, or just the one face
static std::vector<std::vector<glm::dvec2>> WndSurf_UVOutlines(Face *f, const SurfUVBasis &b)
{
	if (WndSurf_Strip())
		return UVStrip::Flat();
	std::vector<std::vector<glm::dvec2>> out(1);
	Winding &w = f->GetWinding();
	for (int i = 0; i < w.Count(); i++)
	{
		const dvec3 d = dvec3(w[i]->point) - b.origin;
		out[0].push_back(glm::dvec2(glm::dot(d, b.ex), glm::dot(d, b.ey)));
	}
	return out;
}

// the other selected faces, by where they are on the texture: each face shows the part of it that it has in the map
static std::vector<std::vector<glm::dvec2>> WndSurf_UVOthers(Face *f, const SurfUVBasis &b, glm::dvec2 center)
{
	std::vector<std::vector<glm::dvec2>> out;
	Texture *tex = f->texdef.Tex();
	if (WndSurf_Strip() || Selection::NumFaces() > 512 || !tex)
		return out;
	const glm::dvec2 tile((std::max)(1, (int)tex->width), (std::max)(1, (int)tex->height));
	const glm::dvec2 at(b.a[0][0] * center.x + b.a[0][1] * center.y + b.a[0][2], b.a[1][0] * center.x + b.a[1][1] * center.y + b.a[1][2]);
	for (Face *o : Selection::faces)
	{
		if (o == f || !o || !o->HasWinding() || !o->texdef.Tex())
			continue;
		const glm::dvec2 size((std::max)(1, (int)o->texdef.Tex()->width), (std::max)(1, (int)o->texdef.Tex()->height));
		Winding &w = o->GetWinding();
		std::vector<glm::dvec2> p(w.Count());
		glm::dvec2 mid(0);
		bool same = glm::dot(o->plane.normal, f->plane.normal) > 0.999;		// one wall, one projection: leave it in its place
		for (int i = 0; i < w.Count(); i++)
		{
			double u, v, fu, fv;
			WndSurf_UVTexel(o, dvec3(w[i]->point), u, v);
			WndSurf_UVTexel(f, dvec3(w[i]->point), fu, fv);
			p[i] = glm::dvec2(u, v) / size * tile;
			same = same && fabs(p[i].x - fu) < 0.5 && fabs(p[i].y - fv) < 0.5;
			mid += p[i] / (double)w.Count();
		}
		// otherwise the tile next to the first face: the texture repeats, so they are all alike
		const glm::dvec2 move = same ? glm::dvec2(0) : glm::floor((at - mid) / tile + 0.5) * tile;
		for (glm::dvec2 &q : p)
		{
			q += move;
			q = glm::dvec2(b.inv[0][0] * q.x + b.inv[0][1] * q.y + b.inv[0][2], b.inv[1][0] * q.x + b.inv[1][1] * q.y + b.inv[1][2]);
		}
		out.push_back(p);
	}
	return out;
}

// which way the texture's X runs on the face, in face coordinates
static glm::dvec2 WndSurf_UVDir(const SurfUVBasis &b)
{
	glm::dvec2 d(b.inv[0][0], b.inv[1][0]);
	return glm::length(d) > 1e-12 ? glm::normalize(d) : glm::dvec2(1, 0);
}

static double WndSurf_UVAngle(glm::dvec2 d)
{
	return atan2(d.y, d.x) * 180.0 / Q_PI;
}

// into -180..180
static double WndSurf_UVWrap(double a)
{
	a = fmod(a, 360.0);
	if (a > 180) a -= 360;
	if (a <= -180) a += 360;
	return a;
}

enum { UVHIT_NONE, UVHIT_FACE, UVHIT_PIVOT, UVHIT_RING, UVHIT_SCALEX, UVHIT_SCALEY, UVHIT_SCALEXY, UVHIT_FIT, UVHIT_UNWRAP, UVHIT_EDGE };	// UVHIT_EDGE + n: the skew grip on edge n
#define SURF_UVHINT		18		// hint line height, in pixels

// the fit button, top right, in pixels
static RECT WndSurf_UVFitRect()
{
	RECT r = { g_uv.w - 26, 4, g_uv.w - 4, 26 };
	return r;
}

// Unwrap, beside it
static RECT WndSurf_UVUnwrapRect()
{
	RECT r = { g_uv.w - 82, 4, g_uv.w - 30, 26 };
	return r;
}
#define SURF_UVRING		44		// ring radius, in pixels
#define SURF_UVSCALE	58		// scale knobs, from the pivot: outside the ring

// the texture's Y on screen, from the basis
static glm::dvec2 WndSurf_UVDirV(const SurfUVBasis &b)
{
	glm::dvec2 d(b.inv[0][1], b.inv[1][1]);
	return glm::length(d) > 1e-12 ? glm::normalize(d) : glm::dvec2(0, 1);
}

// scale knob positions on screen: X, Y, corner
static glm::dvec2 WndSurf_UVScaleKnob(glm::dvec2 pivot, int which)
{
	glm::dvec2 x = g_uv.uDir * (double)SURF_UVSCALE, y = g_uv.vDir * (double)SURF_UVSCALE;
	return pivot + (which == 0 ? x : which == 1 ? y : x + y);
}

static glm::dvec2 WndSurf_UVToScreen(glm::dvec2 p)
{
	return glm::dvec2(g_uv.w * 0.5 + (p.x - g_uv.cx) * g_uv.zoom, g_uv.h * 0.5 + (p.y - g_uv.cy) * g_uv.zoom);
}

static glm::dvec2 WndSurf_UVFromScreen(POINT p)
{
	return glm::dvec2(g_uv.cx + (p.x - g_uv.w * 0.5) / g_uv.zoom, g_uv.cy + (p.y - g_uv.h * 0.5) / g_uv.zoom);
}

// the skew squares sit on the ring, opposite the scale bars so they follow the texture's
// turn: 2 is against the texture's Y (shears along X), 3 against its X (shears along Y).
// m points from the pivot out to the square (screen = face axes); the texture shears along e.
// While a grip is dragged it keeps the directions it started with
static glm::dvec2 WndSurf_UVCompass(int i, glm::dvec2 *m = nullptr, glm::dvec2 *e = nullptr)
{
	static const glm::dvec2 dirs[4] = { glm::dvec2(0, -1), glm::dvec2(1, 0), glm::dvec2(0, 1), glm::dvec2(-1, 0) };
	glm::dvec2 mm = dirs[i], ee(fabs(dirs[i].y), fabs(dirs[i].x));
	if (g_uv.skewing && i == g_uv.skewEdge)
		mm = g_uv.skewM2, ee = g_uv.skewE2;
	else if (i == 2)
		mm = -g_uv.vDir, ee = g_uv.uDir;
	else if (i == 3)
		mm = -g_uv.uDir, ee = g_uv.vDir;
	if (m) *m = mm;
	if (e) *e = ee;
	return glm::floor(WndSurf_UVToScreen(g_uv.pivot) + mm * (double)SURF_UVRING) + 0.5;
}

static int WndSurf_UVHit(POINT p)
{
	if (!g_uv.face)
		return UVHIT_NONE;
	RECT fit = WndSurf_UVFitRect();
	if (PtInRect(&fit, p))
		return UVHIT_FIT;
	RECT unwrap = WndSurf_UVUnwrapRect();
	if (Selection::NumFaces() > 1 && PtInRect(&unwrap, p))
		return UVHIT_UNWRAP;
	glm::dvec2 s = WndSurf_UVToScreen(g_uv.pivot);
	double dx = p.x - s.x, dy = p.y - s.y;
	if (fabs(dx) <= 7 && fabs(dy) <= 7)
		return UVHIT_PIVOT;
	for (int i = 0; i < 3; i++)
	{
		glm::dvec2 k = WndSurf_UVScaleKnob(s, i);
		if (fabs(p.x - k.x) <= 6 && fabs(p.y - k.y) <= 6)
			return UVHIT_SCALEX + i;
	}
	for (int i = 2; i < 4 && !g_uv.strip; i++)	// bottom and left only; on a Standard face the first drag offers Valve220
		{
			glm::dvec2 k = WndSurf_UVCompass(i);
			if (fabs(p.x - k.x) <= 6 && fabs(p.y - k.y) <= 6)
				return UVHIT_EDGE + i;
		}
	double r = sqrt(dx * dx + dy * dy);
	if (fabs(r - SURF_UVRING) <= 6)
		return UVHIT_RING;
	return UVHIT_FACE;
}

static Face *WndSurf_UVFace()
{
	if (!Selection::NumFaces())
		return nullptr;
	Face *f = Selection::faces.front();
	return (f && f->HasWinding() && f->owner) ? f : nullptr;
}

static void WndSurf_UVColor(COLORREF c, float bright = 1, float alpha = 1)
{
	glColor4f(GetRValue(c) / 255.0f * bright, GetGValue(c) / 255.0f * bright, GetBValue(c) / 255.0f * bright, alpha);
}

static void WndSurf_UVCircle(glm::dvec2 c, double r, GLenum mode, double from = 0, double to = 360)
{
	int steps = (std::max)(2, (int)(fabs(to - from) / 6));
	glBegin(mode);
	if (mode == GL_TRIANGLE_FAN)
		glVertex2d(c.x, c.y);
	for (int i = 0; i <= steps; i++)
	{
		double a = (from + (to - from) * i / steps) * Q_PI / 180.0;
		glVertex2d(c.x + cos(a) * r, c.y + sin(a) * r);
	}
	glEnd();
}

static void WndSurf_UVText(int x, int y, const char *text)
{
	if (WindowGL::nFontList <= 0)
		return;
	glRasterPos2i(x, y);
	glListBase(WindowGL::nFontList);
	glCallLists((GLsizei)strlen(text), GL_UNSIGNED_BYTE, text);
}

// a small label on a dark plate, kept inside the view
static void WndSurf_UVReadout(glm::dvec2 at, const char *text, int w, int h)
{
	int tw = (int)strlen(text) * 6 + 8;
	int x = (int)at.x - tw / 2, y = (int)at.y - 8;
	x = (std::max)(2, (std::min)(x, w - tw - 2));
	y = (std::max)(2, (std::min)(y, h - 18));
	WndSurf_UVColor(Theme::Field, 1, 0.85f);
	glBegin(GL_QUADS);
	glVertex2i(x, y); glVertex2i(x + tw, y); glVertex2i(x + tw, y + 16); glVertex2i(x, y + 16);
	glEnd();
	WndSurf_UVColor(Theme::Accent);
	WndSurf_UVText(x + 4, y + 12, text);
}

static void WndSurf_UVSquare(glm::dvec2 c, double r, COLORREF fill, COLORREF line)
{
	WndSurf_UVColor(fill);
	glBegin(GL_QUADS);
	glVertex2d(c.x - r, c.y - r); glVertex2d(c.x + r, c.y - r);
	glVertex2d(c.x + r, c.y + r); glVertex2d(c.x - r, c.y + r);
	glEnd();
	WndSurf_UVColor(line);
	glBegin(GL_LINE_LOOP);
	glVertex2d(c.x - r, c.y - r); glVertex2d(c.x + r, c.y - r);
	glVertex2d(c.x + r, c.y + r); glVertex2d(c.x - r, c.y + r);
	glEnd();
}

// fit button: a frame with corner brackets, lit when the mouse is over it
static void WndSurf_UVDrawFit()
{
	RECT r = WndSurf_UVFitRect();
	bool lit = g_uv.hover == UVHIT_FIT && !g_uv.shifting && !g_uv.pivoting && !g_uv.rotating && !g_uv.scaling;
	WndSurf_UVColor(lit ? Theme::Accent : Theme::Field, 1, lit ? 1.0f : 0.85f);
	glBegin(GL_QUADS);
	glVertex2i(r.left, r.top); glVertex2i(r.right, r.top);
	glVertex2i(r.right, r.bottom); glVertex2i(r.left, r.bottom);
	glEnd();
	WndSurf_UVColor(lit ? Theme::Field : Theme::Accent);
	double x0 = r.left + 5.5, y0 = r.top + 5.5, x1 = r.right - 5.5, y1 = r.bottom - 5.5, k = 4;
	glBegin(GL_LINES);
	glVertex2d(x0, y0); glVertex2d(x0 + k, y0); glVertex2d(x0, y0); glVertex2d(x0, y0 + k);
	glVertex2d(x1, y0); glVertex2d(x1 - k, y0); glVertex2d(x1, y0); glVertex2d(x1, y0 + k);
	glVertex2d(x0, y1); glVertex2d(x0 + k, y1); glVertex2d(x0, y1); glVertex2d(x0, y1 - k);
	glVertex2d(x1, y1); glVertex2d(x1 - k, y1); glVertex2d(x1, y1); glVertex2d(x1, y1 - k);
	glEnd();
	glBegin(GL_LINE_LOOP);	// the face, small, in the middle
	glVertex2d(x0 + 3, y0 + 3); glVertex2d(x1 - 3, y0 + 3);
	glVertex2d(x1 - 3, y1 - 3); glVertex2d(x0 + 3, y1 - 3);
	glEnd();
}

// lit while the faces are unwrapped
static void WndSurf_UVDrawUnwrap()
{
	if (Selection::NumFaces() < 2)
		return;
	RECT r = WndSurf_UVUnwrapRect();
	const bool hot = g_uv.hover == UVHIT_UNWRAP && !g_uv.shifting && !g_uv.pivoting && !g_uv.rotating && !g_uv.scaling && !g_uv.skewing;
	WndSurf_UVColor(hot ? Theme::Accent : Theme::Field, 1, hot ? 1.0f : 0.85f);
	glBegin(GL_QUADS);
	glVertex2i(r.left, r.top); glVertex2i(r.right, r.top);
	glVertex2i(r.right, r.bottom); glVertex2i(r.left, r.bottom);
	glEnd();
	if (g_uv.strip)
	{
		WndSurf_UVColor(Theme::Accent);
		glBegin(GL_LINE_LOOP);
		glVertex2d(r.left + 0.5, r.top + 0.5); glVertex2d(r.right - 0.5, r.top + 0.5);
		glVertex2d(r.right - 0.5, r.bottom - 0.5); glVertex2d(r.left + 0.5, r.bottom - 0.5);
		glEnd();
	}
	WndSurf_UVColor(hot ? Theme::Field : g_uv.strip ? Theme::Accent : Theme::Text);
	WndSurf_UVText(r.left + 8, r.top + 15, "Unwrap");
}

// one line along the bottom: what a drag on the thing under the mouse does
static void WndSurf_UVDrawHint(int w, int h)
{
	int hit = g_uv.pivoting ? UVHIT_PIVOT : g_uv.rotating ? UVHIT_RING : g_uv.shifting ? UVHIT_FACE
		: g_uv.scaling ? UVHIT_SCALEX + g_uv.scaleAxis : g_uv.skewing ? UVHIT_EDGE : g_uv.hover;
	if (hit > UVHIT_EDGE)
		hit = UVHIT_EDGE;
	const char *text;
	switch (hit)
	{
	case UVHIT_PIVOT:	text = "Drag: move the pivot (snaps to corners, edges, center)"; break;
	case UVHIT_RING:	text = "Drag: rotate about the pivot   Ctrl: free"; break;
	case UVHIT_SCALEX:	text = "Drag: scale X   Ctrl: free   Shift: keep ratio"; break;
	case UVHIT_SCALEY:	text = "Drag: scale Y   Ctrl: free   Shift: keep ratio"; break;
	case UVHIT_SCALEXY:	text = "Drag: scale X and Y   Ctrl: free   Shift: keep ratio"; break;
	case UVHIT_EDGE:	text = "Drag: skew the texture   Ctrl: free"; break;
	case UVHIT_FIT:		text = "Click: fit the faces in the view"; break;
	case UVHIT_UNWRAP:	text = "Click: lay the selected faces out flat"; break;
	default:			text = "Drag: shift   Ctrl: free   Wheel: zoom   Right drag: pan"; break;
	}
	WndSurf_UVColor(Theme::Field, 1, 0.85f);
	glBegin(GL_QUADS);
	glVertex2i(1, h - SURF_UVHINT); glVertex2i(w - 1, h - SURF_UVHINT);
	glVertex2i(w - 1, h - 1); glVertex2i(1, h - 1);
	glEnd();
	WndSurf_UVColor(Theme::Text, 1, 0.8f);
	WndSurf_UVText(6, h - 5, text);
}

// pivot square, rotation ring and knob, scale widget, in pixels
static void WndSurf_UVDrawHandles(int w, int h)
{
	glMatrixMode(GL_PROJECTION);
	glPushMatrix();
	glLoadIdentity();
	glOrtho(0, w, h, 0, -1, 1);
	glMatrixMode(GL_MODELVIEW);
	glPushMatrix();
	glLoadIdentity();

	glm::dvec2 s = WndSurf_UVToScreen(g_uv.pivot);
	s = glm::floor(s) + 0.5;	// crisp lines
	bool ringLit = g_uv.rotating || (!g_uv.pivoting && !g_uv.shifting && !g_uv.scaling && g_uv.hover == UVHIT_RING);
	bool pivotLit = g_uv.pivoting || (!g_uv.rotating && !g_uv.shifting && !g_uv.scaling && g_uv.hover == UVHIT_PIVOT);

	// the turn so far, as a wedge
	if (g_uv.rotating)
	{
		WndSurf_UVColor(Theme::Accent, 1, 0.18f);
		WndSurf_UVCircle(s, SURF_UVRING, GL_TRIANGLE_FAN, g_uv.uAngle0, g_uv.uAngle0 + WndSurf_UVWrap(g_uv.angleNow - g_uv.uAngle0));
	}

	// ring: dark under light, so it shows on any texture
	glLineWidth(3);
	WndSurf_UVColor(Theme::Field, 1, 0.5f);
	WndSurf_UVCircle(s, SURF_UVRING, GL_LINE_STRIP);
	glLineWidth(ringLit ? 2.0f : 1.0f);
	WndSurf_UVColor(RGB(255, 255, 255), 1, ringLit ? 1.0f : 0.8f);
	WndSurf_UVCircle(s, SURF_UVRING, GL_LINE_STRIP);
	glLineWidth(1);

	// scale widget: X and Y knobs on the texture's axes, a corner knob for both,
	// joined into a small box. The squares scale, the ring turns
	bool busy = g_uv.pivoting || g_uv.rotating || g_uv.shifting;
	glm::dvec2 kx = glm::floor(WndSurf_UVScaleKnob(s, 0)) + 0.5;
	glm::dvec2 ky = glm::floor(WndSurf_UVScaleKnob(s, 1)) + 0.5;
	glm::dvec2 kxy = glm::floor(WndSurf_UVScaleKnob(s, 2)) + 0.5;
	glEnable(GL_LINE_STIPPLE);
	glLineStipple(1, 0xCCCC);
	WndSurf_UVColor(Theme::Text, 1, 0.6f);
	glBegin(GL_LINE_STRIP);
	glVertex2d(kx.x, kx.y);
	glVertex2d(kxy.x, kxy.y);
	glVertex2d(ky.x, ky.y);
	glEnd();
	glDisable(GL_LINE_STIPPLE);
	const COLORREF axisX = RGB(230, 70, 60), axisY = RGB(90, 200, 70);
	glLineWidth(2);
	glBegin(GL_LINES);
	WndSurf_UVColor(axisX);
	glVertex2d(s.x, s.y); glVertex2d(kx.x, kx.y);
	WndSurf_UVColor(axisY);
	glVertex2d(s.x, s.y); glVertex2d(ky.x, ky.y);
	glEnd();
	glLineWidth(1);
	const glm::dvec2 knobs[3] = { kx, ky, kxy };
	for (int i = 0; i < 3; i++)
	{
		bool lit = (g_uv.scaling && (g_uv.scaleAxis == i || g_uv.scaleAxis == 2))
			|| (!busy && !g_uv.scaling && g_uv.hover == UVHIT_SCALEX + i);
		// X red, Y green, both orange
		COLORREF fill = i == 0 ? axisX : i == 1 ? axisY : Theme::Accent;
		COLORREF line = lit ? RGB(255, 255, 255) : Theme::Field;
		WndSurf_UVSquare(knobs[i], lit ? 4.5 : 3.5, fill, line);
	}

	// skew squares on the ring, opposite the scale bars; the arcs between them rotate
	if (!g_uv.rotating && !g_uv.scaling && !g_uv.pivoting && !g_uv.shifting && g_uv.face && !g_uv.strip)
		for (int i = 2; i < 4; i++)
		{
			bool lit = (g_uv.skewing && g_uv.skewEdge == i) || (!g_uv.skewing && g_uv.hover == UVHIT_EDGE + i);
			WndSurf_UVSquare(WndSurf_UVCompass(i), lit ? 5.0 : 4.0, lit ? Theme::Accent : RGB(255, 255, 255), Theme::Field);
		}

	// pivot square
	const double p = pivotLit ? 6 : 5;
	WndSurf_UVColor(pivotLit ? Theme::Accent : Theme::Field);
	glBegin(GL_QUADS);
	glVertex2d(s.x - p, s.y - p); glVertex2d(s.x + p, s.y - p);
	glVertex2d(s.x + p, s.y + p); glVertex2d(s.x - p, s.y + p);
	glEnd();
	WndSurf_UVColor(pivotLit ? Theme::Field : Theme::Accent);
	glBegin(GL_LINE_LOOP);
	glVertex2d(s.x - p, s.y - p); glVertex2d(s.x + p, s.y - p);
	glVertex2d(s.x + p, s.y + p); glVertex2d(s.x - p, s.y + p);
	glEnd();

	// readouts while dragging
	if (g_uv.rotating && g_uv.face)
	{
		char text[32];
		sprintf(text, "%g\xB0", g_uv.strip ? floor(UVStrip::Get().ang * 1000 + 0.5) / 1000 : (double)g_uv.face->texdef.rotate);
		WndSurf_UVReadout(s + g_uv.uDir * (SURF_UVRING + 16.0), text, w, h);
	}
	if (g_uv.scaling && g_uv.face)
	{
		char text[48];
		if (g_uv.strip)
			sprintf(text, "%.4g x %.4g", UVStrip::Get().su, UVStrip::Get().sv);
		else
			sprintf(text, "%g x %g", (double)g_uv.face->texdef.scale[0], (double)g_uv.face->texdef.scale[1]);
		WndSurf_UVReadout(s - (g_uv.uDir + g_uv.vDir) * (double)(SURF_UVRING * 0.75), text, w, h);
	}

	WndSurf_UVDrawFit();
	WndSurf_UVDrawUnwrap();
	WndSurf_UVDrawHint(w, h);

	glMatrixMode(GL_PROJECTION);
	glPopMatrix();
	glMatrixMode(GL_MODELVIEW);
	glPopMatrix();
}

static void WndSurf_UVRender(int w, int h)
{
	glViewport(0, 0, w, h);
	WndSurf_UVColor(Theme::Field);
	glClearColor(GetRValue(Theme::Field) / 255.0f, GetGValue(Theme::Field) / 255.0f, GetBValue(Theme::Field) / 255.0f, 1);
	glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
	glDisable(GL_DEPTH_TEST);
	glDisable(GL_CULL_FACE);
	glDisable(GL_LIGHTING);

	Face *f = WndSurf_UVFace();
	Texture *tex = f ? f->texdef.Tex() : nullptr;
	SurfUVBasis b;
	if (f && tex && tex->width > 0 && tex->height > 0 && (b = WndSurf_UVBasis(f)).ok)
	{
		const bool strip = WndSurf_Strip();
		const std::vector<std::vector<glm::dvec2>> shapes = WndSurf_UVOutlines(f, b);
		glm::dvec2 mins(1e30), maxs(-1e30);
		for (auto &pts : shapes)
			for (auto &q : pts)
			{
				mins = glm::min(mins, q);
				maxs = glm::max(maxs, q);
			}
		glm::dvec2 center = (mins + maxs) * 0.5;
		const std::vector<std::vector<glm::dvec2>> others = WndSurf_UVOthers(f, b, center);

		const bool dragging = g_uv.shifting || g_uv.pivoting || g_uv.rotating || g_uv.scaling || g_uv.skewing;
		if (f != g_uv.face || (!dragging && (strip != g_uv.shownStrip || g_uv.shown != Selection::faces)))
		{	// other faces: fit them, with some texture around them
			g_uv.face = f;
			g_uv.shown = Selection::faces;
			g_uv.shownStrip = strip;
			glm::dvec2 lo = mins, hi = maxs;
			for (auto &o : others)
				for (auto &q : o)
				{
					lo = glm::min(lo, q);
					hi = glm::max(hi, q);
				}
			g_uv.panX = (float)((lo.x + hi.x) * 0.5 - center.x);
			g_uv.panY = (float)((lo.y + hi.y) * 0.5 - center.y);
			Log::Print(f->texdef.valve ? "UV view: Valve220 face\n" : g_map.valve220 ? "UV view: face without Valve220 axes in a Valve220 map\n" : "UV view: Standard face (skew offers Valve220)\n");
			// pivot on the lower left corner of the tile under the face's center
			double uc = b.a[0][0] * center.x + b.a[0][1] * center.y + b.a[0][2];
			double vc = b.a[1][0] * center.x + b.a[1][1] * center.y + b.a[1][2];
			double u = floor(uc / tex->width) * tex->width;
			double v = (floor(vc / tex->height) + 1) * tex->height;
			g_uv.pivot = glm::dvec2(b.inv[0][0] * u + b.inv[0][1] * v + b.inv[0][2],
				b.inv[1][0] * u + b.inv[1][1] * v + b.inv[1][2]);
			if (strip)
				g_uv.pivot = glm::dvec2(0);	// where unwrapping puts the texture's corner
			double fw = (std::max)(hi.x - lo.x, 1.0), fh = (std::max)(hi.y - lo.y, 1.0);
			g_uv.zoom = (float)(std::min)(w / (fw * (strip ? 1.3 : 1.4)), (h - SURF_UVHINT) / (fh * 1.4));
			g_uv.zoom = (std::max)(1 / 64.0f, (std::min)(g_uv.zoom, 64.0f));
		}

		double cx = center.x + g_uv.panX, cy = center.y + g_uv.panY;
		double hw = w * 0.5 / g_uv.zoom, hh = h * 0.5 / g_uv.zoom;
		g_uv.cx = cx;
		g_uv.cy = cy;
		g_uv.w = w;
		g_uv.h = h;
		g_uv.uDir = WndSurf_UVDir(b);
		g_uv.vDir = WndSurf_UVDirV(b);
		glMatrixMode(GL_PROJECTION);
		glLoadIdentity();
		glOrtho(cx - hw, cx + hw, cy + hh, cy - hh, -1, 1);	// y down
		glMatrixMode(GL_MODELVIEW);
		glLoadIdentity();

		auto texel = [&](double x, double y, double &u, double &v) {
			u = b.a[0][0] * x + b.a[0][1] * y + b.a[0][2];
			v = b.a[1][0] * x + b.a[1][1] * y + b.a[1][2];
		};

		// the texture tiled over the whole view, dimmed, then the face at full brightness
		glEnable(GL_TEXTURE_2D);
		tex->glTex.Bind();
		glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
		const double corner[4][2] = { { cx - hw, cy - hh }, { cx + hw, cy - hh }, { cx + hw, cy + hh }, { cx - hw, cy + hh } };
		double umin = 1e30, umax = -1e30, vmin = 1e30, vmax = -1e30;
		glColor3f(0.6f, 0.6f, 0.6f);
		glBegin(GL_QUADS);
		for (int i = 0; i < 4; i++)
		{
			double u, v;
			texel(corner[i][0], corner[i][1], u, v);
			umin = (std::min)(umin, u); umax = (std::max)(umax, u);
			vmin = (std::min)(vmin, v); vmax = (std::max)(vmax, v);
			glTexCoord2d(u / tex->width, v / tex->height);
			glVertex2d(corner[i][0], corner[i][1]);
		}
		glEnd();
		glColor3f(1, 1, 1);
		for (auto *list : { &others, &shapes })
			for (auto &pts : *list)
			{
				glBegin(GL_POLYGON);
				for (auto &q : pts)
				{
					double u, v;
					texel(q.x, q.y, u, v);
					glTexCoord2d(u / tex->width, v / tex->height);
					glVertex2d(q.x, q.y);
				}
				glEnd();
			}
		tex->glTex.Unbind();
		glDisable(GL_TEXTURE_2D);

		glEnable(GL_BLEND);
		glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

		// texture edges, drawn in texel space: these turn and stretch with the texture
		double tileU = tex->width, tileV = tex->height;
		double pxPerTileU = tileU * g_uv.zoom / (std::max)(1e-6, sqrt(b.a[0][0] * b.a[0][0] + b.a[0][1] * b.a[0][1]));
		double pxPerTileV = tileV * g_uv.zoom / (std::max)(1e-6, sqrt(b.a[1][0] * b.a[1][0] + b.a[1][1] * b.a[1][1]));
		if (pxPerTileU > 6 && pxPerTileV > 6)
		{
			const GLdouble toPlane[16] = {
				b.inv[0][0], b.inv[1][0], 0, 0,
				b.inv[0][1], b.inv[1][1], 0, 0,
				0, 0, 1, 0,
				b.inv[0][2], b.inv[1][2], 0, 1 };
			glPushMatrix();
			glMultMatrixd(toPlane);
			WndSurf_UVColor(Theme::Text, 1, 0.3f);
			glBegin(GL_LINES);
			for (double u = floor(umin / tileU) * tileU; u <= umax; u += tileU)
			{
				glVertex2d(u, vmin);
				glVertex2d(u, vmax);
			}
			for (double v = floor(vmin / tileV) * tileV; v <= vmax; v += tileV)
			{
				glVertex2d(umin, v);
				glVertex2d(umax, v);
			}
			glEnd();
			glPopMatrix();
		}

		// face outlines: thin white, the other selected faces fainter
		glLineWidth(1);
		for (auto *list : { &others, &shapes })
		{
			WndSurf_UVColor(RGB(255, 255, 255), 1, list == &others ? 0.55f : 1.0f);
			for (auto &pts : *list)
			{
				glBegin(GL_LINE_LOOP);
				for (auto &q : pts)
					glVertex2d(q.x, q.y);
				glEnd();
			}
		}

		WndSurf_UVDrawHandles(w, h);
		glDisable(GL_BLEND);
	}
	else
	{
		g_uv.face = nullptr;
		g_uv.shown.clear();
	}

	// border, in pixels
	glMatrixMode(GL_PROJECTION);
	glLoadIdentity();
	glOrtho(0, w, h, 0, -1, 1);
	glMatrixMode(GL_MODELVIEW);
	glLoadIdentity();
	WndSurf_UVColor(Theme::Edge);
	glBegin(GL_LINE_LOOP);
	glVertex2f(0.5f, 0.5f);
	glVertex2f(w - 0.5f, 0.5f);
	glVertex2f(w - 0.5f, h - 0.5f);
	glVertex2f(0.5f, h - 0.5f);
	glEnd();
}

static void WndSurf_UVPaint()
{
	RECT r;
	GetClientRect(g_uv.wnd, &r);
	if (r.right <= 0 || r.bottom <= 0)
		return;

	// the textures live in the main views' context, so wait until it exists
	if (!g_uv.rc)
	{
		if (!WindowGL::wBaseHGLRC)
		{
			FillRect(g_uv.dc, &r, Theme::Brush(Theme::Field));
			return;
		}
		g_uv.rc = wglCreateContext(g_uv.dc);
		if (!g_uv.rc)
			return;
		if (!wglShareLists(WindowGL::wBaseHGLRC, g_uv.rc))
		{
			wglDeleteContext(g_uv.rc);
			g_uv.rc = NULL;
			return;
		}
	}

	HDC prevDC = wglGetCurrentDC();
	HGLRC prevRC = wglGetCurrentContext();
	if (!wglMakeCurrent(g_uv.dc, g_uv.rc))
		return;
	WndSurf_UVRender(r.right, r.bottom);
	SwapBuffers(g_uv.dc);
	// hand back a main view context: the editor makes GL calls (texture loads)
	// outside painting and expects one of its own contexts to be current
	if (prevRC)
		wglMakeCurrent(prevDC, prevRC);
	else if (WindowGL::wBaseHGLRC)
		wglMakeCurrent(WindowGL::wBaseHDC, WindowGL::wBaseHGLRC);
}

// zoom about the point under the cursor, in view client coordinates
static void WndSurf_UVZoom(int x, int y, int delta)
{
	if (!g_uv.face)
		return;
	RECT r;
	GetClientRect(g_uv.wnd, &r);
	float old = g_uv.zoom;
	g_uv.zoom = (std::max)(1 / 64.0f, (std::min)(old * powf(1.25f, delta / (float)WHEEL_DELTA), 64.0f));
	float dx = x - r.right * 0.5f, dy = y - r.bottom * 0.5f;
	g_uv.panX += dx / old - dx / g_uv.zoom;
	g_uv.panY += dy / old - dy / g_uv.zoom;
	InvalidateRect(g_uv.wnd, NULL, FALSE);
}

static void WndSurf_UVShiftBegin(POINT p);
static void WndSurf_UVShiftMove(POINT p);
static void WndSurf_UVShiftEnd();
static void WndSurf_UVPivotBegin(POINT p);
static void WndSurf_UVPivotMove(POINT p);
static void WndSurf_UVRotateBegin(POINT p);
static void WndSurf_UVRotateMove(POINT p);
static void WndSurf_UVDragEnd();
static void WndSurf_UVScaleBegin(POINT p, int axis);
static void WndSurf_UVScaleMove(POINT p);
static void WndSurf_UVSkewBegin(POINT p, int edge);
static void WndSurf_UVSkewMove(POINT p);

// a curved double arrow, built once: the rotate cursor
static HCURSOR WndSurf_UVRotateCursor()
{
	static HCURSOR cur;
	if (cur)
		return cur;
	const int S = 32;
	const double R = 9.5, PI = 3.14159265358979;
	const double a0 = -55 * PI / 180, a1 = 235 * PI / 180;	// the arc; the gap is at the top
	BITMAPV5HEADER bi = {};
	bi.bV5Size = sizeof(bi);
	bi.bV5Width = S;
	bi.bV5Height = -S;
	bi.bV5Planes = 1;
	bi.bV5BitCount = 32;
	bi.bV5Compression = BI_BITFIELDS;
	bi.bV5RedMask = 0x00FF0000;
	bi.bV5GreenMask = 0x0000FF00;
	bi.bV5BlueMask = 0x000000FF;
	bi.bV5AlphaMask = 0xFF000000;
	DWORD *px = NULL;
	HDC dc = GetDC(NULL);
	HBITMAP color = CreateDIBSection(dc, (BITMAPINFO*)&bi, DIB_RGB_COLORS, (void**)&px, NULL, 0);
	ReleaseDC(NULL, dc);
	HBITMAP mask = CreateBitmap(S, S, 1, 1, NULL);
	if (!color || !px || !mask)
		return cur = LoadCursor(NULL, IDC_SIZEALL);

	struct V { double x, y; };
	const V c = { 16, 16 };
	auto onArc = [&](double x, double y, double w) {
		double dx = x - c.x, dy = y - c.y, r = sqrt(dx * dx + dy * dy);
		if (fabs(r - R) > w) return false;
		double a = atan2(dy, dx);
		if (a < a0) a += 2 * PI;
		return a >= a0 && a <= a1;
	};
	auto inTri = [](double px_, double py_, V a, V b, V d) {
		auto sg = [](double x1, double y1, V p2, V p3) { return (x1 - p3.x) * (p2.y - p3.y) - (p2.x - p3.x) * (y1 - p3.y); };
		double d1 = sg(px_, py_, a, b), d2 = sg(px_, py_, b, d), d3 = sg(px_, py_, d, a);
		bool neg = d1 < 0 || d2 < 0 || d3 < 0, pos = d1 > 0 || d2 > 0 || d3 > 0;
		return !(neg && pos);
	};
	// arrowheads at both ends, pointing along the arc, grown by 'g' for the outline
	auto head = [&](double x, double y, double g) {
		for (int e = 0; e < 2; e++)
		{
			double th = e ? a1 : a0, dir = e ? 1 : -1;
			V E = { c.x + R * cos(th), c.y + R * sin(th) };
			V t = { -sin(th) * dir, cos(th) * dir }, n = { cos(th), sin(th) };
			V tip = { E.x + t.x * (6 + g), E.y + t.y * (6 + g) };
			V b1 = { E.x + n.x * (4.5 + g) - t.x * g, E.y + n.y * (4.5 + g) - t.y * g };
			V b2 = { E.x - n.x * (4.5 + g) - t.x * g, E.y - n.y * (4.5 + g) - t.y * g };
			if (inTri(x, y, tip, b1, b2))
				return true;
		}
		return false;
	};
	for (int y = 0; y < S; y++)
		for (int x = 0; x < S; x++)
		{
			double fx = x + 0.5, fy = y + 0.5;
			DWORD col = 0;
			if (onArc(fx, fy, 1.0) || head(fx, fy, 0))
				col = 0xFFFFFFFF;
			else if (onArc(fx, fy, 2.4) || head(fx, fy, 1.6))
				col = 0xFF000000;
			px[y * S + x] = col;
		}
	ICONINFO ii = { FALSE, 16, 16, mask, color };
	cur = CreateIconIndirect(&ii);
	DeleteObject(color);
	DeleteObject(mask);
	if (!cur)
		cur = LoadCursor(NULL, IDC_SIZEALL);
	return cur;
}

// the pointer for what a drag on this part does; knob arrows follow the knob's direction on screen
static HCURSOR WndSurf_UVCursorFor(int hit)
{
	auto along = [](glm::dvec2 d) {
		double a = atan2(d.y, d.x) * 180.0 / 3.14159265358979;
		a = fmod(a + 360.0, 180.0);	// a line, not a ray
		if (a < 22.5 || a >= 157.5) return IDC_SIZEWE;
		if (a < 67.5) return IDC_SIZENWSE;
		if (a < 112.5) return IDC_SIZENS;
		return IDC_SIZENESW;
	};
	switch (hit)
	{
	case UVHIT_PIVOT:	return LoadCursor(NULL, IDC_SIZEALL);
	case UVHIT_FACE:	return LoadCursor(NULL, IDC_SIZEALL);
	case UVHIT_RING:	return WndSurf_UVRotateCursor();
	case UVHIT_SCALEX:	return LoadCursor(NULL, along(g_uv.uDir));
	case UVHIT_SCALEY:	return LoadCursor(NULL, along(g_uv.vDir));
	case UVHIT_SCALEXY:	return LoadCursor(NULL, along(g_uv.uDir + g_uv.vDir));
	case UVHIT_FIT:
	case UVHIT_UNWRAP:	return LoadCursor(NULL, IDC_HAND);
	case UVHIT_EDGE + 2:
	case UVHIT_EDGE + 3:
	{
		glm::dvec2 e;
		WndSurf_UVCompass(hit - UVHIT_EDGE, nullptr, &e);
		return LoadCursor(NULL, along(e));
	}
	}
	return LoadCursor(NULL, IDC_ARROW);
}

static LRESULT CALLBACK WndSurf_UVProc(HWND wnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
	switch (msg)
	{
	case WM_CREATE:
	{
		// the same pixel format as the other views, so the contexts can share textures
		g_uv.dc = GetDC(wnd);
		if (!WindowGL::SetFormat(g_uv.dc))
			return -1;
		return 0;
	}

	case WM_DESTROY:
		WndSurf_UVDragEnd();
		if (g_uv.rc)
		{
			if (wglGetCurrentContext() == g_uv.rc)
			{	// never leave the editor without a current context
				if (!WindowGL::wBaseHGLRC || !wglMakeCurrent(WindowGL::wBaseHDC, WindowGL::wBaseHGLRC))
					wglMakeCurrent(NULL, NULL);
			}
			wglDeleteContext(g_uv.rc);
		}
		if (g_uv.dc)
			ReleaseDC(wnd, g_uv.dc);
		g_uv.rc = NULL;
		g_uv.dc = NULL;
		g_uv.wnd = NULL;
		g_uv.face = nullptr;
		g_uv.shown.clear();
		return 0;

	case WM_ERASEBKGND:
		return 1;

	case WM_PAINT:
	{
		PAINTSTRUCT ps;
		BeginPaint(wnd, &ps);
		WndSurf_UVPaint();
		EndPaint(wnd, &ps);
		return 0;
	}

	case WM_SIZE:
	{
		// a smaller view draws the face smaller, rather than cutting it off
		static int oldW, oldH;
		int nw = LOWORD(lParam), nh = HIWORD(lParam);
		if (oldW > 0 && oldH > 0 && nw > 0 && nh > 0 && g_uv.face)
		{
			float k = (float)(std::min)(nw, nh) / (float)(std::min)(oldW, oldH);
			g_uv.zoom = (std::max)(1 / 64.0f, (std::min)(g_uv.zoom * k, 64.0f));
		}
		if (nw > 0 && nh > 0)
		{
			oldW = nw;
			oldH = nh;
		}
		InvalidateRect(wnd, NULL, FALSE);
		return 0;
	}

	case WM_LBUTTONDOWN:
		if (!g_uv.panning)
		{
			POINT p = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
			switch (WndSurf_UVHit(p))
			{
			case UVHIT_PIVOT:	WndSurf_UVPivotBegin(p); break;
			case UVHIT_RING:	WndSurf_UVRotateBegin(p); break;
			case UVHIT_SCALEX:	WndSurf_UVScaleBegin(p, 0); break;
			case UVHIT_SCALEY:	WndSurf_UVScaleBegin(p, 1); break;
			case UVHIT_SCALEXY:	WndSurf_UVScaleBegin(p, 2); break;
			case UVHIT_FACE:	WndSurf_UVShiftBegin(p); break;
			default:
				if (WndSurf_UVHit(p) >= UVHIT_EDGE)
					WndSurf_UVSkewBegin(p, WndSurf_UVHit(p) - UVHIT_EDGE);
				break;
			case UVHIT_FIT:
				g_uv.face = nullptr;	// fit again
				InvalidateRect(wnd, NULL, FALSE);
				break;
			case UVHIT_UNWRAP:
				UVStrip::Unwrap();
				g_uv.face = nullptr;
				InvalidateRect(wnd, NULL, FALSE);
				break;
			}
		}
		return 0;

	case WM_LBUTTONUP:
		if ((g_uv.shifting || g_uv.pivoting || g_uv.rotating || g_uv.scaling || g_uv.skewing) && GetCapture() == wnd)
			ReleaseCapture();
		return 0;

	case WM_SETCURSOR:
		if (LOWORD(lParam) == HTCLIENT)
		{
			POINT p;
			GetCursorPos(&p);
			ScreenToClient(wnd, &p);
			int hit = g_uv.pivoting ? UVHIT_PIVOT : g_uv.rotating ? UVHIT_RING : g_uv.shifting ? UVHIT_FACE
				: g_uv.scaling ? UVHIT_SCALEX + g_uv.scaleAxis : g_uv.skewing ? UVHIT_EDGE + g_uv.skewEdge : WndSurf_UVHit(p);
			SetCursor(WndSurf_UVCursorFor(hit));
			return TRUE;
		}
		break;

	case WM_RBUTTONDOWN:
	case WM_MBUTTONDOWN:
		if (g_uv.shifting || g_uv.pivoting || g_uv.rotating || g_uv.scaling || g_uv.skewing)
			return 0;
		g_uv.panning = true;
		g_uv.last = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
		SetCapture(wnd);
		return 0;

	case WM_MOUSEMOVE:
		if (GetCapture() != wnd)
		{	// light up what's under the mouse
			int hit = WndSurf_UVHit({ (short)LOWORD(lParam), (short)HIWORD(lParam) });
			if (hit != g_uv.hover)
			{
				g_uv.hover = hit;
				InvalidateRect(wnd, NULL, FALSE);
				TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, wnd, 0 };
				TrackMouseEvent(&tme);
			}
		}
		if (g_uv.shifting && GetCapture() == wnd)
			WndSurf_UVShiftMove({ (short)LOWORD(lParam), (short)HIWORD(lParam) });
		else if (g_uv.pivoting && GetCapture() == wnd)
			WndSurf_UVPivotMove({ (short)LOWORD(lParam), (short)HIWORD(lParam) });
		else if (g_uv.rotating && GetCapture() == wnd)
			WndSurf_UVRotateMove({ (short)LOWORD(lParam), (short)HIWORD(lParam) });
		else if (g_uv.skewing && GetCapture() == wnd)
			WndSurf_UVSkewMove({ (short)LOWORD(lParam), (short)HIWORD(lParam) });
		else if (g_uv.scaling && GetCapture() == wnd)
			WndSurf_UVScaleMove({ (short)LOWORD(lParam), (short)HIWORD(lParam) });
		else if (g_uv.panning && GetCapture() == wnd)
		{
			POINT p = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
			g_uv.panX -= (p.x - g_uv.last.x) / g_uv.zoom;
			g_uv.panY -= (p.y - g_uv.last.y) / g_uv.zoom;
			g_uv.last = p;
			InvalidateRect(wnd, NULL, FALSE);
			UpdateWindow(wnd);
		}
		return 0;

	case WM_RBUTTONUP:
	case WM_MBUTTONUP:
		if (g_uv.panning && GetCapture() == wnd)
			ReleaseCapture();
		return 0;

	case WM_MOUSELEAVE:
		if (g_uv.hover)
		{
			g_uv.hover = UVHIT_NONE;
			InvalidateRect(wnd, NULL, FALSE);
		}
		return 0;

	case WM_CAPTURECHANGED:
		g_uv.panning = false;
		WndSurf_UVDragEnd();
		return 0;

	case WM_LBUTTONDBLCLK:
		g_uv.face = nullptr;	// fit again
		InvalidateRect(wnd, NULL, FALSE);
		return 0;

	case WM_MOUSEWHEEL:
	{
		POINT p = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
		ScreenToClient(wnd, &p);
		WndSurf_UVZoom(p.x, p.y, (short)HIWORD(wParam));
		return 0;
	}
	}
	return DefWindowProc(wnd, msg, wParam, lParam);
}

// the pivot, if the view shows the layout; its middle otherwise
static glm::dvec2 WndSurf_StripPivot()
{
	return g_uv.face && g_uv.shownStrip ? g_uv.pivot : UVStrip::Size() * 0.5;
}

/*
=================
WndSurf_UVShift

left drag: the texture follows the cursor
=================
*/
static void WndSurf_UVShiftBegin(POINT p)
{
	Face *f = WndSurf_UVFace();
	Texture *tex = f ? f->texdef.Tex() : nullptr;
	if (!f || f != g_uv.face || !tex)
		return;
	SurfUVBasis b = WndSurf_UVBasis(f);
	if (!b.ok)
		return;

	g_uv.startTex.clear();
	for (auto &pts : WndSurf_UVOutlines(f, b))
		for (auto &q : pts)
			g_uv.startTex.push_back(glm::dvec2(b.a[0][0] * q.x + b.a[0][1] * q.y + b.a[0][2], b.a[1][0] * q.x + b.a[1][1] * q.y + b.a[1][2]));
	g_uv.strip0 = UVStrip::Get();
	g_uv.grad[0][0] = b.a[0][0]; g_uv.grad[0][1] = b.a[0][1];
	g_uv.grad[1][0] = b.a[1][0]; g_uv.grad[1][1] = b.a[1][1];
	g_uv.tileW = (std::max)(1, tex->width);
	g_uv.tileH = (std::max)(1, tex->height);
	g_uv.start = p;
	g_uv.appliedU = g_uv.appliedV = 0;
	g_uv.cmd = nullptr;
	g_uv.shifting = true;
	SetCapture(g_uv.wnd);
}

// move a texture edge onto a face corner when it comes within a few pixels
static double WndSurf_UVSnap(double delta, int axis, int tile, double pxPerTexel)
{
	const double reach = 6;
	double best = 0, bestPx = reach;
	for (auto &t : g_uv.startTex)
	{
		double at = t[axis] + delta;
		double diff = floor(at / tile + 0.5) * tile - at;
		double px = fabs(diff) * pxPerTexel;
		if (px < bestPx)
		{
			bestPx = px;
			best = diff;
		}
	}
	return delta + best;
}

static void WndSurf_UVShiftMove(POINT p)
{
	// cursor movement on the face, in world units
	double dx = (p.x - g_uv.start.x) / g_uv.zoom;
	double dy = (p.y - g_uv.start.y) / g_uv.zoom;

	// moving the texture by d means each point now shows what was at p - d
	double du = -(g_uv.grad[0][0] * dx + g_uv.grad[0][1] * dy);
	double dv = -(g_uv.grad[1][0] * dx + g_uv.grad[1][1] * dy);

	if (GetKeyState(VK_CONTROL) >= 0)
	{
		double lu = sqrt(g_uv.grad[0][0] * g_uv.grad[0][0] + g_uv.grad[0][1] * g_uv.grad[0][1]);
		double lv = sqrt(g_uv.grad[1][0] * g_uv.grad[1][0] + g_uv.grad[1][1] * g_uv.grad[1][1]);
		if (lu > 1e-9)
			du = WndSurf_UVSnap(du, 0, g_uv.tileW, g_uv.zoom / lu);
		if (lv > 1e-9)
			dv = WndSurf_UVSnap(dv, 1, g_uv.tileH, g_uv.zoom / lv);
	}

	int u = (int)floor(du + 0.5), v = (int)floor(dv + 0.5);
	if (u == g_uv.appliedU && v == g_uv.appliedV)
		return;
	if (!g_uv.cmd)
	{
		if (!Selection::NumFaces())
			return;
		g_uv.cmd = new CmdTextureMod();
		g_uv.cmd->UseFaces(Selection::faces);
	}
	if (g_uv.strip)
	{
		UVStrip::Params to = g_uv.strip0;
		to.ou += u;
		to.ov += v;
		UVStrip::Write(g_uv.cmd, to);
	}
	else
		g_uv.cmd->Shift(u - g_uv.appliedU, v - g_uv.appliedV);
	g_uv.appliedU = u;
	g_uv.appliedV = v;

	WndSurf_RefreshEditTexdef();
	WndSurf_FromEditTexdef();
	WndMain_UpdateWindows(W_CAMERA);
	InvalidateRect(g_uv.wnd, NULL, FALSE);
	UpdateWindow(g_uv.wnd);
}

static void WndSurf_UVShiftEnd()
{
	if (!g_uv.shifting)
		return;
	g_uv.shifting = false;
	if (g_uv.cmd)
	{
		g_cmdQueue.Complete(g_uv.cmd);
		g_uv.cmd = nullptr;
		WndSurf_Redraw();
	}
}

/*
=================
WndSurf_UVPivot

left drag on the square: move the point the texture turns about
=================
*/
static void WndSurf_UVPivotBegin(POINT p)
{
	Face *f = WndSurf_UVFace();
	if (!f || f != g_uv.face)
		return;
	SurfUVBasis b = WndSurf_UVBasis(f);
	glm::dvec2 mins(1e30), maxs(-1e30);
	g_uv.snaps.clear();
	for (auto &pts : WndSurf_UVOutlines(f, b))
		for (size_t i = 0; i < pts.size(); i++)
		{
			mins = glm::min(mins, pts[i]);
			maxs = glm::max(maxs, pts[i]);
			g_uv.snaps.push_back(pts[i]);
			g_uv.snaps.push_back((pts[i] + pts[(i + 1) % pts.size()]) * 0.5);
		}
	g_uv.snaps.push_back((mins + maxs) * 0.5);

	g_uv.pivotGrab = g_uv.pivot - WndSurf_UVFromScreen(p);
	g_uv.pivoting = true;
	SetCapture(g_uv.wnd);
}

static void WndSurf_UVPivotMove(POINT p)
{
	glm::dvec2 at = WndSurf_UVFromScreen(p) + g_uv.pivotGrab;
	if (GetKeyState(VK_CONTROL) >= 0)
	{
		double best = 8 / g_uv.zoom;	// 8 pixels
		glm::dvec2 snapped = at;
		for (auto &s : g_uv.snaps)
		{
			double d = glm::length(s - at);
			if (d < best)
			{
				best = d;
				snapped = s;
			}
		}
		at = snapped;
	}
	g_uv.pivot = at;
	InvalidateRect(g_uv.wnd, NULL, FALSE);
	UpdateWindow(g_uv.wnd);
}

/*
=================
WndSurf_UVRotate

left drag on the ring: turn the texture about the pivot
=================
*/
static void WndSurf_UVRotateFace(Face *f, int)
{
	for (auto &o : g_uv.origTex)
	{
		if (o.first != f)
			continue;
		// keep whatever texel is under the pivot where it is
		double u0, v0, u1, v1;
		WndSurf_UVTexel(f, o.second, g_uv.pivotWorld, u0, v0);
		f->texdef = o.second;
		f->texdef.SetRotation((float)WndSurf_UVWrap(o.second.rotate + g_uv.rotApplied));
		WndSurf_UVTexel(f, f->texdef, g_uv.pivotWorld, u1, v1);
		f->texdef.shift[0] = roundf((float)(f->texdef.shift[0] + u0 - u1) * 1000) / 1000;
		f->texdef.shift[1] = roundf((float)(f->texdef.shift[1] + v0 - v1) * 1000) / 1000;
		return;
	}
}

static void WndSurf_UVRotateBegin(POINT p)
{
	Face *f = WndSurf_UVFace();
	if (!f || f != g_uv.face || !Selection::NumFaces())
		return;
	SurfUVBasis b = WndSurf_UVBasis(f);
	if (!b.ok)
		return;

	glm::dvec2 s = WndSurf_UVToScreen(g_uv.pivot);
	g_uv.angle0 = WndSurf_UVAngle(glm::dvec2(p.x - s.x, p.y - s.y));
	g_uv.uAngle0 = WndSurf_UVAngle(WndSurf_UVDir(b));
	g_uv.angleNow = g_uv.uAngle0;
	g_uv.strip0 = UVStrip::Get();
	g_uv.rot0 = g_uv.strip ? (float)g_uv.strip0.ang : f->texdef.rotate;
	g_uv.rotApplied = 0;
	g_uv.pivotWorld = b.origin + b.ex * g_uv.pivot.x + b.ey * g_uv.pivot.y;

	// which way a bigger angle turns it on screen (mirrored textures turn backwards)
	SurfUVBasis tb;
	if (g_uv.strip)
	{
		UVStrip::Params test = g_uv.strip0;
		test.ang += 10;
		tb = WndSurf_StripBasis(test);
	}
	else
	{
		TexDef test = f->texdef;
		test.SetRotation(test.rotate + 10);
		tb = WndSurf_UVBasis(f, test);
	}
	g_uv.rotSign = (tb.ok && WndSurf_UVWrap(WndSurf_UVAngle(WndSurf_UVDir(tb)) - g_uv.uAngle0) < 0) ? -1 : 1;

	// the face's edges, to line the texture up with
	g_uv.edgeAngles.clear();
	const std::vector<glm::dvec2> pts = WndSurf_UVOutlines(f, b)[0];
	for (size_t i = 0; i < pts.size(); i++)
	{
		const glm::dvec2 d = pts[(i + 1) % pts.size()] - pts[i];
		if (glm::dot(d, d) > 1e-6)
			g_uv.edgeAngles.push_back(atan2(d.y, d.x) * 180.0 / Q_PI);
	}

	g_uv.origTex.clear();
	for (Face *sf : Selection::faces)
		g_uv.origTex.push_back(std::make_pair(sf, sf->texdef));
	g_uv.cmd = nullptr;
	g_uv.rotating = true;
	SetCapture(g_uv.wnd);
	InvalidateRect(g_uv.wnd, NULL, FALSE);
}

static void WndSurf_UVRotateMove(POINT p)
{
	glm::dvec2 s = WndSurf_UVToScreen(g_uv.pivot);
	if (fabs(p.x - s.x) + fabs(p.y - s.y) < 3)
		return;		// too close to the middle to tell an angle
	double turn = WndSurf_UVWrap(WndSurf_UVAngle(glm::dvec2(p.x - s.x, p.y - s.y)) - g_uv.angle0);
	double target = g_uv.uAngle0 + turn;	// where the texture's X should point
	bool free = GetKeyState(VK_CONTROL) < 0;

	bool lined = false;
	if (!free)
	{
		// line up with a face edge, any quarter turn of it
		for (double e : g_uv.edgeAngles)
		{
			double d = fmod(target - e, 90.0);
			if (d >= 45) d -= 90;
			if (d < -45) d += 90;
			if (fabs(d) < 4)
			{
				target -= d;
				lined = true;
				break;
			}
		}
	}

	double rot = g_uv.rot0 + g_uv.rotSign * WndSurf_UVWrap(target - g_uv.uAngle0);
	if (!lined)
		rot = free ? floor(rot * 10 + 0.5) / 10 : floor(rot / 15 + 0.5) * 15;
	float delta = (float)WndSurf_UVWrap(rot - g_uv.rot0);
	if (lined)
		delta = roundf(delta * 1000) / 1000;
	if (delta == g_uv.rotApplied && g_uv.cmd)
		return;

	if (!g_uv.cmd)
	{
		if (delta == 0)
			return;
		g_uv.cmd = new CmdTextureMod();
		g_uv.cmd->UseFaces(Selection::faces);
	}
	g_uv.rotApplied = delta;
	if (g_uv.strip)
	{
		UVStrip::Params to = g_uv.strip0;
		to.ang = UVStrip::Wrap(to.ang + delta);
		UVStrip::Write(g_uv.cmd, UVStrip::KeepAt(to, g_uv.strip0, g_uv.pivot));
	}
	else
		g_uv.cmd->Modify(WndSurf_UVRotateFace, 0);

	Face *f = WndSurf_UVFace();
	if (f)
	{
		SurfUVBasis b = WndSurf_UVBasis(f);
		if (b.ok)
			g_uv.angleNow = WndSurf_UVAngle(WndSurf_UVDir(b));
	}
	WndSurf_RefreshEditTexdef();
	WndSurf_FromEditTexdef();
	WndMain_UpdateWindows(W_CAMERA);
	InvalidateRect(g_uv.wnd, NULL, FALSE);
	UpdateWindow(g_uv.wnd);
}

/*
=================
WndSurf_UVScale

left drag on a scale knob: stretch the texture about the pivot
=================
*/
// v in terms of the texture's screen axes, which needn't be square to each other
static void WndSurf_UVInAxes(glm::dvec2 v, double &a, double &b)
{
	glm::dvec2 x = g_uv.scaleU, y = g_uv.scaleV;
	double det = x.x * y.y - x.y * y.x;
	if (fabs(det) < 1e-9)
	{
		a = glm::dot(v, x);
		b = glm::dot(v, y);
		return;
	}
	a = (v.x * y.y - v.y * y.x) / det;
	b = (x.x * v.y - x.y * v.x) / det;
}

static void WndSurf_UVScaleFace(Face *f, int)
{
	for (auto &o : g_uv.origTex)
	{
		if (o.first != f)
			continue;
		double u0, v0, u1, v1;
		WndSurf_UVTexel(f, o.second, g_uv.pivotWorld, u0, v0);
		f->texdef = o.second;
		for (int i = 0; i < 2; i++)
			f->texdef.scale[i] = o.second.scale[i] * g_uv.scaleRatio[i];
		WndSurf_UVTexel(f, f->texdef, g_uv.pivotWorld, u1, v1);
		f->texdef.shift[0] = roundf((float)(f->texdef.shift[0] + u0 - u1) * 1000) / 1000;
		f->texdef.shift[1] = roundf((float)(f->texdef.shift[1] + v0 - v1) * 1000) / 1000;
		return;
	}
}

static void WndSurf_UVScaleBegin(POINT p, int axis)
{
	Face *f = WndSurf_UVFace();
	if (!f || f != g_uv.face || !Selection::NumFaces())
		return;
	SurfUVBasis b = WndSurf_UVBasis(f);
	if (!b.ok)
		return;

	g_uv.strip0 = UVStrip::Get();
	g_uv.scaleU = g_uv.uDir;
	g_uv.scaleV = g_uv.vDir;
	glm::dvec2 s = WndSurf_UVToScreen(g_uv.pivot);
	WndSurf_UVInAxes(glm::dvec2(p.x - s.x, p.y - s.y), g_uv.grab[0], g_uv.grab[1]);
	for (int i = 0; i < 2; i++)
		if (fabs(g_uv.grab[i]) < 4)
			g_uv.grab[i] = SURF_UVSCALE;	// grabbed off the knob's axis: measure from the knob
	g_uv.scaleAxis = axis;
	g_uv.scaleRatio[0] = g_uv.scaleRatio[1] = 1;
	g_uv.pivotWorld = b.origin + b.ex * g_uv.pivot.x + b.ey * g_uv.pivot.y;
	g_uv.origTex.clear();
	for (Face *sf : Selection::faces)
		g_uv.origTex.push_back(std::make_pair(sf, sf->texdef));
	g_uv.cmd = nullptr;
	g_uv.scaling = true;
	SetCapture(g_uv.wnd);
	InvalidateRect(g_uv.wnd, NULL, FALSE);
}

static void WndSurf_UVScaleMove(POINT p)
{
	if (g_uv.origTex.empty())
		return;
	glm::dvec2 s = WndSurf_UVToScreen(g_uv.pivot);
	double a, b;
	WndSurf_UVInAxes(glm::dvec2(p.x - s.x, p.y - s.y), a, b);

	// how far out the cursor is, against where it took hold; no flipping through the pivot
	double r[2] = { a / g_uv.grab[0], b / g_uv.grab[1] };
	for (int i = 0; i < 2; i++)
		r[i] = (std::max)(0.02, r[i]);
	if (g_uv.scaleAxis == 0)
		r[1] = 1;
	else if (g_uv.scaleAxis == 1)
		r[0] = 1;

	if (GetKeyState(VK_SHIFT) < 0)
	{	// keep the ratio: both follow the knob being dragged
		double k = g_uv.scaleAxis == 0 ? r[0] : g_uv.scaleAxis == 1 ? r[1] : (r[0] + r[1]) * 0.5;
		r[0] = r[1] = k;
	}

	// snap the first face's resulting scales, and use the same ratios for the rest
	const TexDef &td = g_uv.origTex.front().second;
	const double first[2] = { g_uv.strip ? g_uv.strip0.su : td.scale[0], g_uv.strip ? g_uv.strip0.sv : td.scale[1] };
	bool free = GetKeyState(VK_CONTROL) < 0;
	float ratio[2];
	for (int i = 0; i < 2; i++)
	{
		double o = first[i] ? first[i] : 1;
		double want = fabs(o) * r[i];
		want = free ? floor(want * 1000 + 0.5) / 1000 : floor(want / 0.05 + 0.5) * 0.05;
		want = (std::max)(free ? 0.001 : 0.05, want);
		ratio[i] = (float)(want / fabs(o));
	}
	if (GetKeyState(VK_SHIFT) < 0 && fabs(first[0]) == fabs(first[1]))
		ratio[1] = ratio[0];	// rounding mustn't pull them apart

	if (g_uv.cmd && ratio[0] == g_uv.scaleRatio[0] && ratio[1] == g_uv.scaleRatio[1])
		return;
	if (!g_uv.cmd)
	{
		if (ratio[0] == 1 && ratio[1] == 1)
			return;
		g_uv.cmd = new CmdTextureMod();
		g_uv.cmd->UseFaces(Selection::faces);
	}
	g_uv.scaleRatio[0] = ratio[0];
	g_uv.scaleRatio[1] = ratio[1];
	if (g_uv.strip)
	{
		UVStrip::Params to = g_uv.strip0;
		to.su = floor(to.su * ratio[0] * 100000 + 0.5) / 100000;
		to.sv = floor(to.sv * ratio[1] * 100000 + 0.5) / 100000;
		UVStrip::Write(g_uv.cmd, UVStrip::KeepAt(to, g_uv.strip0, g_uv.pivot));
	}
	else
		g_uv.cmd->Modify(WndSurf_UVScaleFace, 0);

	WndSurf_RefreshEditTexdef();
	WndSurf_FromEditTexdef();
	WndMain_UpdateWindows(W_CAMERA);
	InvalidateRect(g_uv.wnd, NULL, FALSE);
	UpdateWindow(g_uv.wnd);
}

static void WndSurf_UVSkewFace(Face *f, int)
{
	for (auto &o : g_uv.origTex)
	{
		if (o.first != f)
			continue;
		f->texdef = o.second;
		if (f != g_uv.face || !f->texdef.valve)
			return;
		for (int i = 0; i < 2; i++)
		{
			double ea = glm::dot(g_uv.skewE, f->texdef.axis[i]);
			double sc = o.second.scale[i] ? o.second.scale[i] : 1;
			f->texdef.axis[i] = o.second.axis[i] + g_uv.skewK * ea * g_uv.skewN;
			f->texdef.shift[i] = roundf((float)(o.second.shift[i] - g_uv.skewK * ea * glm::dot(g_uv.skewQ, g_uv.skewN) / sc) * 1000) / 1000;
		}
		return;
	}
}

static void WndSurf_UVSkewBegin(POINT p, int edge)
{
	Face *f = WndSurf_UVFace();
	if (!f || f != g_uv.face || !Selection::NumFaces())
		return;
	if (!f->texdef.valve)
	{	// skewing needs Valve220 axes: a Standard map is offered the (exact) conversion,
		// a face without axes in a Valve220 map just gets them. The button came up during
		// the message box, so the drag starts again on the next click
		if (!g_map.valve220)
		{
			if (Theme::Message(g_hwndMain, "Skewing needs Valve220 texture axes, which Standard maps don't have.\n\nConvert this map to Valve220? Textures stay exactly as they are.",
					"Skew Texture", MB_YESNO | MB_ICONQUESTION) != IDYES || !g_map.SetFormat(true))
				return;
			Log::Print("Map converted to Valve220: drag the grip again to skew\n");
		}
		else
			f->NormalizeProjection();
		InvalidateRect(g_uv.wnd, NULL, FALSE);
		if (!f->texdef.valve || GetAsyncKeyState(GetSystemMetrics(SM_SWAPBUTTON) ? VK_RBUTTON : VK_LBUTTON) >= 0)
			return;
	}
	SurfUVBasis b = WndSurf_UVBasis(f);
	glm::dvec2 m, e;
	if (!b.ok || edge < 2 || edge > 3)
		return;
	WndSurf_UVCompass(edge, &m, &e);
	// the shear moves along e, so it grows across e: the grip's depth is m's part across e
	glm::dvec2 across = m - glm::dot(m, e) * e;
	if (glm::length(across) < 1e-3)
		return;
	across = glm::normalize(across);
	g_uv.skewEdge = edge;
	g_uv.skewE2 = e;
	g_uv.skewM2 = m;
	g_uv.skewE = b.ex * e.x + b.ey * e.y;
	g_uv.skewN = -(b.ex * across.x + b.ey * across.y);
	g_uv.skewQ = b.origin + b.ex * g_uv.pivot.x + b.ey * g_uv.pivot.y;
	g_uv.skewD = SURF_UVRING * glm::dot(m, across) / (double)g_uv.zoom;
	g_uv.skewK = 0;
	g_uv.skewGrab = WndSurf_UVFromScreen(p);
	g_uv.origTex.clear();
	for (Face *sf : Selection::faces)
		g_uv.origTex.push_back(std::make_pair(sf, sf->texdef));
	g_uv.cmd = nullptr;
	g_uv.skewing = true;
	SetCapture(g_uv.wnd);
	InvalidateRect(g_uv.wnd, NULL, FALSE);
}

static void WndSurf_UVSkewMove(POINT p)
{
	if (g_uv.origTex.empty())
		return;
	double d = glm::dot(WndSurf_UVFromScreen(p) - g_uv.skewGrab, g_uv.skewE2);
	if (GetKeyState(VK_CONTROL) >= 0)
		d = floor(d + 0.5);	// whole units
	double k = d / g_uv.skewD;
	if (k == g_uv.skewK)
		return;
	if (!g_uv.cmd)
	{
		g_uv.cmd = new CmdTextureMod();
		g_uv.cmd->UseFaces(Selection::faces);
	}
	g_uv.skewK = k;
	g_uv.cmd->Modify(WndSurf_UVSkewFace, 0);

	WndSurf_RefreshEditTexdef();
	WndSurf_FromEditTexdef();
	WndMain_UpdateWindows(W_CAMERA);
	InvalidateRect(g_uv.wnd, NULL, FALSE);
	UpdateWindow(g_uv.wnd);
}

static void WndSurf_UVDragEnd()
{
	WndSurf_UVShiftEnd();
	if (g_uv.skewing)
	{
		g_uv.skewing = false;
		g_uv.origTex.clear();
		if (g_uv.cmd)
		{
			g_cmdQueue.Complete(g_uv.cmd);
			g_uv.cmd = nullptr;
			WndSurf_Redraw();
		}
		if (g_uv.wnd)
			InvalidateRect(g_uv.wnd, NULL, FALSE);
	}
	if (g_uv.scaling)
	{
		g_uv.scaling = false;
		g_uv.origTex.clear();
		if (g_uv.cmd)
		{
			g_cmdQueue.Complete(g_uv.cmd);
			g_uv.cmd = nullptr;
			WndSurf_Redraw();
		}
		if (g_uv.wnd)
			InvalidateRect(g_uv.wnd, NULL, FALSE);
	}
	if (g_uv.pivoting)
	{
		g_uv.pivoting = false;
		if (g_uv.wnd)
			InvalidateRect(g_uv.wnd, NULL, FALSE);
	}
	if (g_uv.rotating)
	{
		g_uv.rotating = false;
		g_uv.origTex.clear();
		if (g_uv.cmd)
		{
			g_cmdQueue.Complete(g_uv.cmd);
			g_uv.cmd = nullptr;
			WndSurf_Redraw();
		}
		if (g_uv.wnd)
			InvalidateRect(g_uv.wnd, NULL, FALSE);
	}
}

static void WndSurf_CreateUVView(HWND dlg)
{
	static bool registered;
	if (!registered)
	{
		WNDCLASSA wc = {};
		wc.style = CS_OWNDC | CS_DBLCLKS;
		wc.lpfnWndProc = WndSurf_UVProc;
		wc.hInstance = g_qeglobals.d_hInstance;
		wc.hCursor = LoadCursor(NULL, IDC_ARROW);
		wc.lpszClassName = SURF_UVCLASS;
		registered = RegisterClassA(&wc) != 0;
	}
	SetWindowLong(dlg, GWL_STYLE, GetWindowLong(dlg, GWL_STYLE) | WS_CLIPCHILDREN);
	g_uv.wnd = CreateWindowA(SURF_UVCLASS, "", WS_CHILD | WS_CLIPSIBLINGS | WS_BORDER,	// thin frame like the Entities boxes
		0, 0, 10, 10, dlg, (HMENU)SI_UVVIEW, g_qeglobals.d_hInstance, NULL);
	Theme::DarkBorder(g_uv.wnd);	// dark, like the views' frames
}

/*
==============================================================================

SurfPanel

the Surface Inspector's fields and buttons, drawn by Dear ImGui in one GL child
under the UV view, so resizing the panel redraws in one go instead of control by
control. the old Win32 controls still exist, hidden: they hold the values, and all
the code that reads and applies them (WndSurf_ApplyField, _Spin, _Button) is unchanged

==============================================================================
*/
class SurfPanel : public ImGuiHost
{
public:
	SurfPanel() { name = "SurfPanel"; vbits = 0; minWidth = minHeight = 1; }
	void Initialize(HWND dlg)
	{
		Create();
		SetWindowLong(wHwnd, GWL_EXSTYLE, 0);
		SetWindowLong(wHwnd, GWL_STYLE, WS_CHILD | WS_CLIPSIBLINGS | WS_CLIPCHILDREN | WS_TABSTOP);
		SetParent(wHwnd, dlg);
		SetWindowPos(wHwnd, HWND_TOP, 0, 0, 10, 10, SWP_NOACTIVATE | SWP_FRAMECHANGED | SWP_SHOWWINDOW);
	}

protected:
	char	buf[64][96] = {};	// each text field, by id - SI_TEXTURE
	int		editing = -1;		// the field being typed in: not refreshed from the hidden control

	void Draw() override;
	int WindowProcedure(UINT uMsg, WPARAM wParam, LPARAM lParam) override
	{
		if (uMsg == WM_GETDLGCODE)
			return DLGC_WANTALLKEYS | DLGC_WANTCHARS | DLGC_WANTARROWS | DLGC_WANTTAB;	// the dialog keeps none of our keys
		return ImGuiHost::WindowProcedure(uMsg, wParam, lParam);
	}

	void Label(const char *text, float x, float y, float h, bool right = false, float w = 0);
	void Field(int id, float x, float y, float w, float h);
	void Spinner(int spin, int field, float x, float y, float w, float h);
	bool Push(const char *text, int id, float x, float y, float w, float h);
	bool PushIcon(int icon, const char *tip, int id, float x, float y, float w, float h);
};
static SurfPanel *s_panel;

static void WndSurf_PanelRedraw()
{
	if (s_panel)
		s_panel->Redraw();
}

void SurfPanel::Label(const char *text, float x, float y, float h, bool right, float w)
{
	ImVec2 sz = ImGui::CalcTextSize(text);
	ImGui::SetCursorPos(ImVec2(right ? x + w - sz.x : x, y + floorf((h - sz.y) * 0.5f)));
	ImGui::TextUnformatted(text);
}

// a text field mirroring a hidden edit control; typing applies on Enter or on leaving it
void SurfPanel::Field(int id, float x, float y, float w, float h)
{
	char *b = buf[(id - SI_TEXTURE) & 63];
	if (editing != id)
		strncpy(b, GetDialogText(g_hwndSurfaceDlg, id).c_str(), 95);
	ImGui::SetCursorPos(ImVec2(x, y));
	ImGui::SetNextItemWidth(max(1.0f, w));
	ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(ImGui::GetStyle().FramePadding.x, max(0.0f, floorf((h - ImGui::GetFontSize()) * 0.5f))));
	ImGui::PushID(id);
	ImGui::InputText("##f", b, 96);
	ImGui::PopID();
	ImGui::PopStyleVar();
	if (ImGui::IsItemActive())
		editing = id;
	else if (editing == id)
		editing = -1;
	if (ImGui::IsItemDeactivatedAfterEdit())
	{
		SetDialogText(g_hwndSurfaceDlg, id, b);
		SendDlgItemMessage(g_hwndSurfaceDlg, id, EM_SETMODIFY, TRUE, 0);
		WndSurf_ApplyField(id);	// values; the step and fit boxes are read when used
		editing = -1;
	}
}

// up and down halves beside a number field; the wheel over the field steps it too
void SurfPanel::Spinner(int spin, int field, float x, float y, float w, float h)
{
	bool fieldHovered = ImGui::IsItemHovered();	// the field just drawn
	ImDrawList *dl = ImGui::GetWindowDrawList();
	const ImVec2 o = ImGui::GetWindowPos();
	for (int half = 0; half < 2; half++)
	{
		float top = y + half * floorf(h * 0.5f), bot = half ? y + h : y + floorf(h * 0.5f);
		ImGui::SetCursorPos(ImVec2(x, top));
		ImGui::PushID(spin * 2 + half);
		ImGui::PushItemFlag(ImGuiItemFlags_ButtonRepeat, true);
		bool hit = ImGui::InvisibleButton("##spin", ImVec2(w, max(1.0f, bot - top)));
		ImGui::PopItemFlag();
		ImGui::PopID();
		ImU32 bg = ImGui::GetColorU32(ImGui::IsItemActive() ? ImGuiCol_ButtonActive : ImGui::IsItemHovered() ? ImGuiCol_ButtonHovered : ImGuiCol_Button);
		ImVec2 a(o.x + x, o.y + top), c(o.x + x + w, o.y + bot);
		dl->AddRectFilled(a, c, bg, ImGui::GetStyle().FrameRounding, half ? ImDrawFlags_RoundCornersBottomRight : ImDrawFlags_RoundCornersTopRight);
		float cx = floorf((a.x + c.x) * 0.5f), cy = floorf((a.y + c.y) * 0.5f);
		ImU32 tc = ImGui::GetColorU32(ImGuiCol_Text);
		if (half)
			dl->AddTriangleFilled(ImVec2(cx - 3, cy - 1), ImVec2(cx + 4, cy - 1), ImVec2(cx + 0.5f, cy + 2.5f), tc);
		else
			dl->AddTriangleFilled(ImVec2(cx - 3, cy + 2), ImVec2(cx + 4, cy + 2), ImVec2(cx + 0.5f, cy - 1.5f), tc);
		if (hit)
			WndSurf_Spin(spin, half ? 1 : -1);	// up raises the value (an up-down control's delta is reversed)
	}
	float wheel = ImGui::GetIO().MouseWheel;
	if (fieldHovered && wheel != 0 && editing != field)
		WndSurf_Spin(spin, wheel > 0 ? -1 : 1);
}

// the icons of the buttons that used to be text
enum SurfIcon { SICON_ROTL, SICON_ROTR, SICON_FLIPH, SICON_FLIPV, SICON_RESET, SICON_MATCHGRID,
	SICON_JLEFT, SICON_JRIGHT, SICON_JTOP, SICON_JBOTTOM, SICON_JCENTER, SICON_FIT };

// an arc of radius r from angle a0 to a1 (screen angles, y down, so growing turns clockwise)
// with an arrow head at the end
static void SurfArcArrow(ImDrawList *dl, ImVec2 c, float r, float a0, float a1, ImU32 col, float thick = 1.4f, float head = 1.0f, float headW = 1.0f)
{
	dl->PathArcTo(c, r, a0, a1, 24);
	dl->PathStroke(col, 0, thick);
	const float dir = a1 > a0 ? 1.0f : -1.0f;
	const ImVec2 e(c.x + cosf(a1) * r, c.y + sinf(a1) * r);
	const ImVec2 t(-sinf(a1) * dir, cosf(a1) * dir);	// the way it is heading
	const ImVec2 n(cosf(a1), sinf(a1));					// outward
	dl->AddTriangleFilled(ImVec2(e.x + t.x * 3.5f * head, e.y + t.y * 3.5f * head),
		ImVec2(e.x + n.x * 3.0f * headW, e.y + n.y * 3.0f * headW), ImVec2(e.x - n.x * 3.0f * headW, e.y - n.y * 3.0f * headW), col);
}

// a 16 px icon centred on c
static void SurfDrawIcon(ImDrawList *dl, int kind, ImVec2 c, ImU32 col)
{
	const float cx = floorf(c.x) + 0.5f, cy = floorf(c.y) + 0.5f;
	const float pi = 3.14159265f;
	auto line = [&](float x0, float y0, float x1, float y1) { dl->AddLine(ImVec2(x0, y0), ImVec2(x1, y1), col, 1.0f); };
	auto box = [&](float x0, float y0, float x1, float y1, bool fill) {
		if (fill)
			dl->AddRectFilled(ImVec2(x0, y0), ImVec2(x1, y1), col);
		else
			dl->AddRect(ImVec2(x0, y0), ImVec2(x1, y1), col);
	};
	switch (kind)
	{
	case SICON_ROTL:	// quarter turn, counter-clockwise
		SurfArcArrow(dl, ImVec2(cx, cy), 5.5f, -0.2f * pi, -1.5f * pi + 0.0f, col);
		dl->AddCircleFilled(ImVec2(cx, cy), 1.0f, col);
		break;
	case SICON_ROTR:	// quarter turn, clockwise
		SurfArcArrow(dl, ImVec2(cx, cy), 5.5f, -0.8f * pi, 0.5f * pi + 0.0f, col);
		dl->AddCircleFilled(ImVec2(cx, cy), 1.0f, col);
		break;
	case SICON_FLIPH:	// a shape and its mirror image across a dashed line
		for (float yy = cy - 6; yy < cy + 6; yy += 3)
			line(cx, yy, cx, yy + 1.5f);
		dl->AddTriangleFilled(ImVec2(cx - 2, cy - 5), ImVec2(cx - 2, cy + 5), ImVec2(cx - 7, cy + 5), col);
		dl->AddTriangle(ImVec2(cx + 2.5f, cy - 5), ImVec2(cx + 2.5f, cy + 5), ImVec2(cx + 7.5f, cy + 5), col);
		break;
	case SICON_FLIPV:
		for (float xx = cx - 6; xx < cx + 6; xx += 3)
			line(xx, cy, xx + 1.5f, cy);
		dl->AddTriangleFilled(ImVec2(cx - 5, cy - 2), ImVec2(cx + 5, cy - 2), ImVec2(cx + 5, cy - 7), col);
		dl->AddTriangle(ImVec2(cx - 5, cy + 2.5f), ImVec2(cx + 5, cy + 2.5f), ImVec2(cx + 5, cy + 7.5f), col);
		break;
	case SICON_RESET:	// two arrows chasing round a circle
		SurfArcArrow(dl, ImVec2(cx, cy), 7.0f, 1.12f * pi, 1.75f * pi, col, 2.6f, 1.4f, 1.3f);
		SurfArcArrow(dl, ImVec2(cx, cy), 7.0f, 0.12f * pi, 0.75f * pi, col, 2.6f, 1.4f, 1.3f);
		break;
	case SICON_MATCHGRID:	// a grid with one crossing picked
		box(cx - 6, cy - 6, cx + 6, cy + 6, false);
		line(cx - 2, cy - 6, cx - 2, cy + 6);
		line(cx + 2, cy - 6, cx + 2, cy + 6);
		line(cx - 6, cy - 2, cx + 6, cy - 2);
		line(cx - 6, cy + 2, cx + 6, cy + 2);
		dl->AddCircleFilled(ImVec2(cx + 2, cy + 2), 2.2f, col);
		break;
	case SICON_JLEFT:	// an edge, and the texture snug against it
		box(cx - 7, cy - 6, cx - 6, cy + 6, true);
		box(cx - 4, cy - 4, cx + 6, cy + 4, true);
		break;
	case SICON_JRIGHT:
		box(cx + 6, cy - 6, cx + 7, cy + 6, true);
		box(cx - 6, cy - 4, cx + 4, cy + 4, true);
		break;
	case SICON_JTOP:
		box(cx - 6, cy - 7, cx + 6, cy - 6, true);
		box(cx - 4, cy - 4, cx + 4, cy + 6, true);
		break;
	case SICON_JBOTTOM:
		box(cx - 6, cy + 6, cx + 6, cy + 7, true);
		box(cx - 4, cy - 6, cx + 4, cy + 4, true);
		break;
	case SICON_JCENTER:
		line(cx, cy - 7, cx, cy + 7);
		line(cx - 7, cy, cx + 7, cy);
		box(cx - 4, cy - 4, cx + 5, cy + 5, true);
		break;
	case SICON_FIT:		// corner brackets round a filled panel
		for (int sx = -1; sx <= 1; sx += 2)
			for (int sy = -1; sy <= 1; sy += 2)
			{
				line(cx + sx * 7, cy + sy * 7, cx + sx * 7, cy + sy * 3);
				line(cx + sx * 7, cy + sy * 7, cx + sx * 3, cy + sy * 7);
			}
		box(cx - 3, cy - 3, cx + 4, cy + 4, true);
		break;
	}
}

// an icon button: the same actions as the text ones, with the old label as its tooltip
bool SurfPanel::PushIcon(int icon, const char *tip, int id, float x, float y, float w, float h)
{
	ImGui::SetCursorPos(ImVec2(x, y));
	ImGui::PushID(id);
	bool hit = ImGui::Button("##i", ImVec2(max(1.0f, w), h));
	ImGui::PopID();
	const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
	const bool hot = ImGui::IsItemHovered();
	SurfDrawIcon(ImGui::GetWindowDrawList(), icon, ImVec2((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f),
		ImGui::GetColorU32(hot ? ImVec4(1, 1, 1, 1) : ImGui::GetStyleColorVec4(ImGuiCol_Text)));
	if (hot && ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip))
		ImGui::SetTooltip("%s", tip);
	if (hit)
		WndSurf_Button(id);
	return hit;
}

bool SurfPanel::Push(const char *text, int id, float x, float y, float w, float h)
{
	ImGui::SetCursorPos(ImVec2(x, y));
	ImGui::PushID(id);
	bool hit = ImGui::Button(text, ImVec2(max(1.0f, w), h));
	ImGui::PopID();
	if (hit)
		WndSurf_Button(id);
	return hit;
}

/*
==================
SurfPanel::Draw

the same rows, sizes and gaps WndSurf_Layout gave the Win32 controls
==================
*/
void SurfPanel::Draw()
{
	const ImVec2 full = ImGui::GetIO().DisplaySize;
	ImGui::SetNextWindowPos(ImVec2(0, 0));
	ImGui::SetNextWindowSize(full);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
	ImGui::Begin("##surf", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoMove
		| ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBringToFrontOnFocus);
	ImGui::PopStyleVar();

	const float m = 10, label = 54, lgap = 8, H = 24, P = 30, gap = 6, groupGap = 12;
	float w = max(280.0f, min(560.0f, full.x)) - m * 2;
	float x = max(m, floorf((full.x - w) / 2));
	float y = 6;
	float fx = x + label + lgap, fw = w - label - lgap;

	// Texture  [name ...........]  64 x 64
	Label("Texture", x, y, H);
	Field(SI_TEXTURE, fx, y, fw - 80 - gap, H);
	Label(GetDialogText(g_hwndSurfaceDlg, SI_SIZE).c_str(), x + w - 80, y, H, true, 80);
	y += P + groupGap;

	// Offset / Scale / Angle rows: [value(s)]  step [n]
	const float stepW = 48, stepL = 34;
	float valW = fw - gap * 2 - stepL - stepW;
	float half = floorf((valW - gap) / 2);
	float stepX = x + w - stepW;
	static const char *rows[3] = { "Offset", "Scale", "Angle" };
	for (int row = 0; row < 3; row++)
	{
		Label(rows[row], x, y, H);
		if (row < 2)
		{
			int e = SI_SHIFTX + row * 2;
			Field(e, fx, y, half - 17, H);
			Spinner(e - SI_SHIFTX + SI_SPINSHIFTX, e, fx + half - 17, y, 17, H);
			Field(e + 1, fx + half + gap, y, half - 17, H);
			Spinner(e + 1 - SI_SHIFTX + SI_SPINSHIFTX, e + 1, fx + half + gap + half - 17, y, 17, H);
		}
		else
		{	// Angle [value]
			Field(SI_ANGLE, fx, y, half - 17, H);
			Spinner(SI_SPINANGLE, SI_ANGLE, fx + half - 17, y, 17, H);
		}
		Label("step", stepX - gap - stepL, y, H);
		Field(SI_STEPSHIFT + row, stepX, y, stepW, H);
		y += P;
	}
	y += groupGap;

	// flip, reset and match grid, then Justify's row: icon buttons side by side, 4 apart
	const float iconW = 30;
	auto row = [&](const int *icons, const char *const *names, const int *ids, int count, float rx) {
		for (int i = 0; i < count; i++)
			PushIcon(icons[i], names[i], ids[i], rx + (iconW + 4) * i, y, iconW, H);
	};
	// Adjust: flip, the quarter turns and match grid line up with Justify's icons;
	// Reset is a tall button at the right edge across both rows
	static const int flipX[] = { SICON_FLIPH, SICON_FLIPV, SICON_ROTL, SICON_ROTR, SICON_MATCHGRID };
	static const char *flipN[] = { "Flip H", "Flip V", "-90\xC2\xB0", "+90\xC2\xB0", "Match Grid" };
	static const int flipI[] = { SI_FLIPH, SI_FLIPV, SI_ROTLEFT, SI_ROTRIGHT, SI_MATCHGRID };
	Label("Adjust", x, y, H);
	row(flipX, flipN, flipI, 5, fx);
	float resetW = max(30.0f, min(44.0f, x + w - (fx + (iconW + 4) * 5 + 2)));
	PushIcon(SICON_RESET, "Reset", SI_RESET, x + w - resetW, y, resetW, H + P);
	y += P;
	static const int justX[] = { SICON_JLEFT, SICON_JRIGHT, SICON_JTOP, SICON_JBOTTOM, SICON_JCENTER };
	static const char *justN[] = { "Justify left", "Justify right", "Justify top", "Justify bottom", "Justify center" };
	static const int justI[] = { SI_LEFT, SI_RIGHT, SI_TOP, SI_BOTTOM, SI_CENTER };
	Label("Justify", x, y, H);
	row(justX, justN, justI, 5, fx);
	y += P + groupGap;

	// [Fit]  W [n]  H [n]
	const float fitB = 30, wl = 18;
	float num = max(50.0f, floorf((w - fitB - gap * 3 - wl * 2) / 2));
	float cx = x;
	PushIcon(SICON_FIT, "Fit", SI_FIT, cx, y, fitB, H);			cx += fitB + gap * 2;
	Label("W", cx, y, H);							cx += wl;
	Field(SI_FITW, cx, y, num - 17, H);
	Spinner(SI_SPINFITW, SI_FITW, cx + num - 17, y, 17, H);	cx += num + gap;
	Label("H", cx, y, H);							cx += wl;
	float hw = max(40.0f, x + w - cx);
	Field(SI_FITH, cx, y, hw - 17, H);
	Spinner(SI_SPINFITH, SI_FITH, cx + hw - 17, y, 17, H);
	y += P;

	// Projection  (o) Axial  (o) Face
	Label("Projection", x, y, H);
	int proj = g_cfgEditor.TexProjectionMode == TEX_PROJECT_FACE ? 1 : 0;
	ImGui::SetCursorPos(ImVec2(fx + 24, y + floorf((H - ImGui::GetFrameHeight()) * 0.5f)));
	if (ImGui::RadioButton("Axial", proj == 0))
		WndSurf_Button(SI_AXIAL);
	ImGui::SetCursorPos(ImVec2(fx + 24 + 76 + gap * 2, y + floorf((H - ImGui::GetFrameHeight()) * 0.5f)));
	if (ImGui::RadioButton("Face", proj == 1))
		WndSurf_Button(SI_FACE);

	ImGui::End();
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

static void WndSurf_PlaceNumber(int edit, int spin, int x, int y, int w, int h = 24)
{
	WndSurf_Place(edit, x, y, w - 17, h);
	WndSurf_Place(spin, x + w - 17, y, 17, h);
}

// a row of equal width buttons
static void WndSurf_PlaceRow(const int *ids, int count, int x, int y, int w, int h = 26)
{
	for (int i = 0; i < count; i++)
	{
		int l = x + (w + 4) * i / count, r = x + (w + 4) * (i + 1) / count - 4;
		WndSurf_Place(ids[i], l, y, r - l, h);
	}
}

static void WndSurf_Layout()
{
	RECT rc;
	GetClientRect(g_hwndSurfaceDlg, &rc);

	// rows of 24 px with room around them, in groups: texture; offset, scale
	// and angle (each with its spinner step at the end); flip and justify
	// buttons; fit size; projection. labels keep a gap before their fields
	const int m = 10, label = 54, lgap = 8, H = 24, P = 30, gap = 6, groupGap = 12;
	int w = max(280, min(560, (int)rc.right)) - m * 2;	// fits the 300 px panel minimum
	int x = max(m, ((int)rc.right - w) / 2);
	int y = 6;
	int fx = x + label + lgap;		// where fields start after a label
	int fw = w - label - lgap;		// and how much room they have

	// the UV view gets whatever height the controls don't need, but always some
	if (g_uv.wnd)
	{
		int viewH = max(SURF_UVMIN, (int)rc.bottom - SURF_FIELDS - 8);
		MoveWindow(g_uv.wnd, 4, 4, max(0, (int)rc.right - 8), viewH, TRUE);
		ShowWindow(g_uv.wnd, SW_SHOWNA);
		y = 4 + viewH + 10;
	}
	if (s_panel && s_panel->wHwnd)
	{	// the ImGui panel draws every field and button under the UV view
		int top = y - 6;	// its first row sits 6 down, where the old first row was
		MoveWindow(s_panel->wHwnd, 0, top, (int)rc.right, max(1, (int)rc.bottom - top), TRUE);
		RedrawWindow(g_hwndSurfaceDlg, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_NOCHILDREN);
		s_panel->Redraw();
		return;
	}

	// Texture  [name ...........]  64 x 64
	WndSurf_Place(SI_LABEL + LB_TEXTURE, x, y, label, H);
	WndSurf_Place(SI_TEXTURE, fx, y, fw - 80 - gap, H);
	WndSurf_Place(SI_SIZE, x + w - 80, y, 80, H);
	y += P + groupGap;

	// Offset / Scale / Angle rows: [value(s)]  step [n]
	const int stepW = 48, stepL = 34;
	int valW = fw - gap * 2 - stepL - stepW;		// room for the values
	int half = (valW - gap) / 2;
	int stepX = x + w - stepW;
	for (int row = 0; row < 3; row++)
	{
		WndSurf_Place(SI_LABEL + LB_OFFSET + row, x, y, label, H);
		if (row < 2)
		{
			int e = SI_SHIFTX + row * 2;
			WndSurf_PlaceNumber(e, e - SI_SHIFTX + SI_SPINSHIFTX, fx, y, half, H);
			WndSurf_PlaceNumber(e + 1, e + 1 - SI_SHIFTX + SI_SPINSHIFTX, fx + half + gap, y, half, H);
		}
		else
		{	// Angle [value] [-90][+90]
			WndSurf_PlaceNumber(SI_ANGLE, SI_SPINANGLE, fx, y, half, H);
			int bw = (half - gap) / 2;
			WndSurf_Place(SI_ROTLEFT, fx + half + gap, y, bw, H);
			WndSurf_Place(SI_ROTRIGHT, fx + half + gap * 2 + bw, y, half - bw - gap, H);
		}
		WndSurf_Place(SI_LABEL + LB_STEPSHIFT + row, stepX - gap - stepL, y, stepL, H);
		WndSurf_Place(SI_STEPSHIFT + row, stepX, y, stepW, H);
		y += P;
	}
	y += groupGap;

	// [Flip H][Flip V][Reset][Match Grid]
	static const int flips[] = { SI_FLIPH, SI_FLIPV, SI_RESET, SI_MATCHGRID };
	WndSurf_PlaceRow(flips, 4, x, y, w, H);
	y += P;

	// Justify  [Left][Right][Top][Bottom][Center]
	static const int justify[] = { SI_LEFT, SI_RIGHT, SI_TOP, SI_BOTTOM, SI_CENTER };
	WndSurf_Place(SI_LABEL + LB_JUSTIFY, x, y, label, H);
	WndSurf_PlaceRow(justify, 5, fx, y, fw, H);
	y += P + groupGap;

	// [Fit]  W [n]  H [n]
	const int fitB = 44, wl = 18;
	int num = max(50, (w - fitB - gap * 3 - wl * 2) / 2);
	int cx = x;
	WndSurf_Place(SI_FIT, cx, y, fitB, H);				cx += fitB + gap * 2;
	WndSurf_Place(SI_LABEL + LB_WIDTH, cx, y, wl, H);	cx += wl;
	WndSurf_PlaceNumber(SI_FITW, SI_SPINFITW, cx, y, num, H);	cx += num + gap;
	WndSurf_Place(SI_LABEL + LB_HEIGHT, cx, y, wl, H);	cx += wl;
	WndSurf_PlaceNumber(SI_FITH, SI_SPINFITH, cx, y, max(40, x + w - cx), H);
	y += P;

	// Projection  (o) Axial  (o) Face
	WndSurf_Place(SI_LABEL + LB_PROJECT, x, y, label + 24, H);
	WndSurf_Place(SI_AXIAL, fx + 24, y, 76, H);
	WndSurf_Place(SI_FACE, fx + 24 + 76 + gap * 2, y, 76, H);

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
		WndSurf_CreateUVView(hwndDlg);	// after theming, which would give it a border
		{	// the fields and buttons: one ImGui panel. the Win32 controls stay, hidden, holding the values
			for (HWND c = GetWindow(hwndDlg, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT))
				if (c != g_uv.wnd)
					ShowWindow(c, SW_HIDE);
			s_panel = new SurfPanel();
			s_panel->Initialize(hwndDlg);
		}
		SetWindowLong(hwndDlg, GWL_EXSTYLE, GetWindowLong(hwndDlg, GWL_EXSTYLE) | QE3_FLOAT_EXSTYLE);	// thin title bar like the other floating panels
		SetWindowLong(hwndDlg, GWL_STYLE, (GetWindowLong(hwndDlg, GWL_STYLE) & ~(WS_SYSMENU | WS_CAPTION | DS_MODALFRAME)) | WS_THICKFRAME);	// our own header, and it sizes
		Window::DarkTitleBar(hwndDlg);
		{
			RECT r = { 0, 0, SURF_WIDTH, SURF_HEIGHT };
			r.left -= 1; r.right += 1; r.bottom += 1;
			r.top -= 1 + QE3_FLOAT_HEADER;	// our own frame, see Window::FloatChrome
			SetWindowPos(hwndDlg, NULL, 0, 0, r.right - r.left, r.bottom - r.top, SWP_NOMOVE | SWP_NOZORDER | SWP_FRAMECHANGED);
		}
		WndSurf_Layout();
		WndSurf_UpdateUI();
		return TRUE;

	case WM_SIZE:
	{
		static HWND laidOut;
		static int width, height;
		if (g_hwndSurfaceDlg == hwndDlg && (laidOut != hwndDlg || width != LOWORD(lParam) || height != HIWORD(lParam)))
		{
			laidOut = hwndDlg;
			width = LOWORD(lParam);
			height = HIWORD(lParam);
			// the controls move when the UV view grows: draw them once, in their new places
			bool shown = IsWindowVisible(hwndDlg) != 0;
			if (shown)
				SendMessage(hwndDlg, WM_SETREDRAW, FALSE, 0);
			WndSurf_Layout();
			if (shown)
			{
				SendMessage(hwndDlg, WM_SETREDRAW, TRUE, 0);
				RedrawWindow(hwndDlg, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
			}
		}
	}
		return TRUE;

	case WM_MOUSEWHEEL:
		if (g_uv.wnd && IsWindowVisible(g_uv.wnd))
		{
			// the message loop hands the wheel to the dialog, in its client coordinates
			POINT p = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
			MapWindowPoints(hwndDlg, g_uv.wnd, &p, 1);
			RECT r;
			GetClientRect(g_uv.wnd, &r);
			if (PtInRect(&r, p))
				WndSurf_UVZoom(p.x, p.y, (short)HIWORD(wParam));
		}
		return TRUE;

	case WM_CLOSE:
		WndSurf_Close();
		return TRUE;

	case WM_DESTROY:
		if (s_panel)
		{	// the dialog goes (it's remade when opened again): its ImGui panel with it
			SurfPanel *p = s_panel;
			s_panel = nullptr;
			if (p->wHwnd)
				DestroyWindow(p->wHwnd);
			delete p;
		}
		return FALSE;

	case WM_MOVING:
	case WM_SIZING:
		if (!g_bSurfDocked && !(GetWindowLong(hwndDlg, GWL_STYLE) & WS_CHILD))
			WndMain_SnapFloating(hwndDlg, (RECT*)lParam, uMsg == WM_SIZING ? (int)wParam : 0);
		return TRUE;

	case WM_NCRBUTTONUP:
		if (WndMain_CaptionMenu(hwndDlg, wParam, lParam))
			return TRUE;
		break;

	case WM_CONTEXTMENU:
		if (!g_bSurfDocked && WndMain_FrameContextMenu(hwndDlg, lParam))
			return TRUE;
		break;

	case WM_NCHITTEST:
		if (int hit = g_bSurfDocked ? 0 : WndMain_FloatHitTest(hwndDlg, lParam))
		{
			SetWindowLongPtr(hwndDlg, DWLP_MSGRESULT, hit);
			return TRUE;
		}
		break;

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
	if (g_uv.wnd)
		InvalidateRect(g_uv.wnd, NULL, FALSE);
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

int WndSurf_Width()
{
	return SURF_WIDTH;
}

int WndSurf_MinHeight()
{
	return 4 + SURF_UVMIN + 8 + SURF_FIELDS - 8;	// smallest UV view, then every control
}

/*
============
WndSurf_Create
============
*/
static void WndSurf_Make()
{
	if (!g_hwndSurfaceDlg)	// lunaran: modeless surface editor
		CreateDialog(g_qeglobals.d_hInstance, MAKEINTRESOURCE(IDD_SURFACE), g_hwndMain, SurfaceDlgProc);
}

void WndSurf_Create()
{
	if (g_bSurfDocked)
	{
		WndSurf_Make();
		if (g_hwndSurfaceDlg)
			SetFocus(g_hwndSurfaceDlg);
		return;
	}

	// floating (4-view layouts): S toggles it
	if (g_hwndSurfaceDlg && IsWindowVisible(g_hwndSurfaceDlg))
	{
		WndSurf_Close();
		return;
	}

	// open it without taking the keyboard: the Texture field would grab and select
	// its text, and S / Esc could no longer close a window opened by mistake
	HWND focus = GetFocus();
	WndSurf_Make();
	if (!g_hwndSurfaceDlg)
		return;
	// IDD_SURFACE has no WS_VISIBLE (docking needs it hidden), so show it here
	ShowWindow(g_hwndSurfaceDlg, SW_SHOWNA);
	WndSurf_UpdateUI();
	HWND now = GetFocus();
	if (now && (now == g_hwndSurfaceDlg || IsChild(g_hwndSurfaceDlg, now)))
	{
		SendMessage(now, EM_SETSEL, 0, 0);	// no selected text if it did get there
		SetFocus(focus && IsWindow(focus) && focus != g_hwndSurfaceDlg && !IsChild(g_hwndSurfaceDlg, focus) ? focus : g_hwndMain);
	}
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
	WndSurf_Make();		// hidden until the Surfaces tab places it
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
