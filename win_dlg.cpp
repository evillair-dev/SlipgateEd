//==============================
//	win_dlg.c
//==============================

#include "pre.h"
#include "qe3.h"
#include "win_dlg.h"
#include "select.h"
#include "map.h"
#include "CameraView.h"
#include "GridView.h"
#include "ZView.h"
#include "CmdImportMap.h"
#include "WndEntity.h"
#include "modify.h"
#include "transform.h"
#include "strlib.h"
#include "Theme.h"
#include "Window.h"

#pragma warning(disable: 4800)	// 'LRESULT': forcing value to bool 'true' or 'false' (performance warning)

HWND g_hwndSetKeyvalsDlg;


std::string GetDialogText(HWND hDlg, int dlgItem)
{
	char buf[1024];
	GetDlgItemText(hDlg, dlgItem, buf, 1024);
	return std::string(buf);
}
int GetDialogInt(HWND hDlg, int dlgItem)
{
	char buf[64];
	GetDlgItemText(hDlg, dlgItem, buf, 64);
	return atoi(buf);
}
double GetDialogFloat(HWND hDlg, int dlgItem)
{
	char buf[128];
	GetDlgItemText(hDlg, dlgItem, buf, 128);
	return atof(buf);
}

BOOL SetDialogText(HWND hDlg, int dlgItem, const std::string& str)
{
	return SetDlgItemText(hDlg, dlgItem, str.data());
}
BOOL SetDialogInt(HWND hDlg, int dlgItem, int i)
{
	char buf[64];
	sprintf_s(buf, "%i", i);
	return SetDlgItemText(hDlg, dlgItem, buf);
}
BOOL SetDialogFloat(HWND hDlg, int dlgItem, double f)
{
	std::string buf = strlib::DoubleToStringNice(f);
	return SetDialogText(hDlg, dlgItem, buf);
}

/*
=====================================================================

	COLOR

=====================================================================
*/

vec3 g_lastColor;

/*
============
DoColorSelect
============
*/
bool DoColorSelect(vec3 &rgbOut)
{
	return DoColorSelect(g_lastColor, rgbOut);
}

bool DoColorSelect(const vec3 rgbIn, vec3 &rgbOut)
{
	CHOOSECOLOR		cc;
	static COLORREF	custom[16];

	cc.lStructSize = sizeof(cc);
	cc.hwndOwner = g_hwndMain;
	cc.lpCustColors = custom;
	cc.Flags = CC_FULLOPEN | CC_RGBINIT;

	cc.rgbResult = (int)(rgbIn.r * 255) +
		(((int)(rgbIn.g * 255)) << 8) +
		(((int)(rgbIn.b * 255)) << 16);

	if (!ChooseColor(&cc))
		return false;

	rgbOut.r = (cc.rgbResult & 255);
	rgbOut.g = ((cc.rgbResult >> 8) & 255);
	rgbOut.b = ((cc.rgbResult >> 16) & 255);
	rgbOut /= 255.0f;
	g_lastColor = rgbOut;
	return true;
}


/*
=====================================================================

	ABOUT

=====================================================================
*/

/*
============
AboutDlgProc
============
*/
INT_PTR CALLBACK AboutDlgProc( 
    HWND	hwndDlg,// handle to dialog box
    UINT	uMsg,	// message
    WPARAM	wParam,	// first message parameter
    LPARAM	lParam 	// second message parameter
   )
{
	INT_PTR themed;
	if (Theme::DialogMessage(hwndDlg, uMsg, wParam, lParam, themed))
		return themed;
	if (uMsg == WM_INITDIALOG)
	{
		Theme::DarkDialog(hwndDlg);
		Window::DarkTitleBar(hwndDlg);
	}

	switch (uMsg)
    {
	case WM_INITDIALOG:
	{
		char	szTemp[1024];
		char	szExtensions[16384];	// lunaran: was 4096, this should work for another few years
		char	szExtensionscopy[16384];
		char	*psz;

		SetDialogText(hwndDlg, IDC_ABOUT_APPNAME, g_qeAppName);

		sprintf(szTemp, "Renderer:\t%s", glGetString(GL_RENDERER));
		SetDlgItemText(hwndDlg, IDC_ABOUT_GLRENDERER, szTemp);

		sprintf(szTemp, "Version:\t\t%s", glGetString(GL_VERSION));
		SetDlgItemText(hwndDlg, IDC_ABOUT_GLVERSION, szTemp);

		sprintf(szTemp, "Vendor:\t\t%s", glGetString(GL_VENDOR));
		SetDlgItemText(hwndDlg, IDC_ABOUT_GLVENDOR, szTemp);

		strncpy(szExtensions, (char*)glGetString(GL_EXTENSIONS), 8192);
		szExtensionscopy[0] = 0;

		for (psz = strtok(szExtensions, " \n\t"); psz; psz = strtok(NULL, " \n"))
		{
			strcat(szExtensionscopy, psz);
			strcat(szExtensionscopy, "\r\n");
		}

		SetDlgItemText(hwndDlg, IDC_ABOUT_GLEXTENSIONS, szExtensionscopy);
		return TRUE;
	}
	case WM_CLOSE:
		EndDialog(hwndDlg, 0);
		return 0;

	case WM_COMMAND:
		switch (LOWORD(wParam))
		{
		case IDOK:
			EndDialog(hwndDlg, 1);
			break;
		case IDCANCEL:
			EndDialog(hwndDlg, 0);
			break;
		}
		return 0;
	}
	return FALSE;
}

/*
============
DoAbout
============
*/
void DoAbout ()
{
	DialogBox(g_qeglobals.d_hInstance, MAKEINTRESOURCE(IDD_ABOUT), g_hwndMain, AboutDlgProc);
}


/*
=====================================================================

	FIND BRUSH

=====================================================================
*/

/*
============
FindBrush
============
*/
void FindBrush (int entitynum, int brushnum)
{
	Brush	   *b;
	Entity   *e;

	if (entitynum == 0)
		e = g_map.world;
	else
	{
		e = g_map.entities.Next();
		while (--entitynum)
		{
			e = e->Next();
			if (e == &g_map.entities)
			{
				Log::Warning("No such entity.");
				return;
			}
		}
	}

	b = e->brushes.ENext();
	if (b == &e->brushes)
	{
		Log::Warning("No such brush.");
		return;
	}

	while (brushnum--)
	{
		b = b->ENext();
		if (b == &e->brushes)
		{
			Log::Warning("No such brush.");
			return;
		}
	}

	Selection::SelectBrush(b);

	g_vGrid[0].Center((b->mins + b->maxs) * 0.5f);

	Log::Print("Selected.\n");
}

/*
=================
GetSelectionIndex
=================
*/
void GetSelectionIndex (int *entity, int *brush)
{
	Brush		*b, *b2;
	Entity	*e;

	*entity = *brush = 0;

	b = g_brSelectedBrushes.Next();
	if (b == &g_brSelectedBrushes)
		return;

	// find entity
	if (!b->owner->IsWorld())
	{
		(*entity)++;
		for (e = g_map.entities.Next(); e != &g_map.entities; e = e->Next(), (*entity)++)
			;
	}

	// find brush
	for (b2 = b->owner->brushes.ENext(); (b2 != b) && (b2 != &b->owner->brushes); b2 = b2->ENext(), (*brush)++)
		;
}

/*
============
FindBrushDlgProc
============
*/
INT_PTR CALLBACK FindBrushDlgProc (
    HWND	hwndDlg,// handle to dialog box
    UINT	uMsg,	// message
    WPARAM	wParam,	// first message parameter
    LPARAM	lParam 	// second message parameter
   )
{
	char	szEntity[256], szBrush[256];
	int		nEntity, nBrush;

	INT_PTR themed;
	if (Theme::Dialog(hwndDlg, uMsg, wParam, lParam, themed))
		return themed;

	switch (uMsg)
    {
	case WM_INITDIALOG:
		// set entity and brush number
		GetSelectionIndex(&nEntity, &nBrush);
		sprintf(szEntity, "%d", nEntity);
		sprintf(szBrush, "%d", nBrush);
		SetDlgItemText(hwndDlg, IDC_EDIT_FINDENTITY, szEntity);
		SetDlgItemText(hwndDlg, IDC_EDIT_FINDBRUSH, szBrush);

		SetFocus(GetDlgItem(hwndDlg, IDC_EDIT_FINDBRUSH));
		return FALSE;

	case WM_COMMAND: 
		switch (LOWORD(wParam)) 
		{ 
		case IDOK:
			GetDlgItemText(hwndDlg, IDC_EDIT_FINDENTITY, szEntity, 255);
			GetDlgItemText(hwndDlg, IDC_EDIT_FINDBRUSH, szBrush, 255);
			FindBrush(atoi(szEntity), atoi(szBrush));
			EndDialog(hwndDlg, 1);
			return TRUE;

		case IDCANCEL:
			EndDialog(hwndDlg, 0);
			return TRUE;
		}
		return 0;
	}
	return FALSE;
}

/*
============
DoFindBrush
============
*/
void DoFindBrush ()
{
	DialogBox(g_qeglobals.d_hInstance, MAKEINTRESOURCE(IDD_FINDBRUSH), g_hwndMain, FindBrushDlgProc);
}	


/*
=====================================================================

	ARBITRARY ROTATE

=====================================================================
*/


/*
============
RotateDlgProc
============
*/
INT_PTR CALLBACK RotateDlgProc (
    HWND	hwndDlg,// handle to dialog box
    UINT	uMsg,	// message
    WPARAM	wParam,	// first message parameter
    LPARAM	lParam 	// second message parameter
   )
{
	int		nRotX, nRotY, nRotZ;	// sikk - Spinners
	float	f;
	char	sz[4], szCheck[8];

	INT_PTR themed;
	if (Theme::Dialog(hwndDlg, uMsg, wParam, lParam, themed))
		return themed;

	switch (uMsg)
    {
	case WM_INITDIALOG:
		SetFocus(GetDlgItem(hwndDlg, IDC_EDIT_ROTX));
// sikk--->	For more precise rotation
		if (g_qeglobals.bGridSnap)
		{
			g_qeglobals.bGridSnap = false;
			g_bSnapCheck = true;
		}
// <---sikk
		return FALSE;

	case WM_COMMAND: 
		switch (LOWORD(wParam)) 
		{ 
		case IDOK:
			GetDlgItemText(hwndDlg, IDCANCEL, szCheck, 8);
			if (strncmp(szCheck, "Close", 5))
			{
				// lunaran TODO: rotate once instead of issuing multiple commands for a rotate on more than one axis
				GetDlgItemText(hwndDlg, IDC_EDIT_ROTX, sz, 255);
				f = atof(sz);
				if (f)
					Transform_RotateAxis(0, f, false);

				GetDlgItemText(hwndDlg, IDC_EDIT_ROTY, sz, 255);
				f = atof(sz);
				if (f)
					Transform_RotateAxis(1, f, false);

				GetDlgItemText(hwndDlg, IDC_EDIT_ROTZ, sz, 255);
				f = atof(sz);
				if (f)
					Transform_RotateAxis(2, f, false);
			}

// sikk--->	For more precise rotation
			if (g_bSnapCheck)
			{
				g_qeglobals.bGridSnap = true;
				g_bSnapCheck = false;
			}
// <---sikk
			EndDialog(hwndDlg, 1);
			return TRUE;

// sikk---> Added Apply Button
		case IDAPPLY:
			GetDlgItemText(hwndDlg, IDC_EDIT_ROTX, sz, 255);
			f = atof(sz);
			if (f)
				Transform_RotateAxis(0, f, false);

			GetDlgItemText(hwndDlg, IDC_EDIT_ROTY, sz, 255);
			f = atof(sz);
			if (f)
				Transform_RotateAxis(1, f, false);

			GetDlgItemText(hwndDlg, IDC_EDIT_ROTZ, sz, 255);
			f = atof(sz);
			if (f)
				Transform_RotateAxis(2, f, false);

			SetDlgItemText(hwndDlg, IDCANCEL, "Close");
			
			WndMain_ForceUpdateWindows(W_SCENE);

			return TRUE;
// <---sikk

		case IDCANCEL:
// sikk--->	For more precise rotation
			if (g_bSnapCheck)
			{
				g_qeglobals.bGridSnap = true;
				g_bSnapCheck = false;
			}
// <---sikk
			EndDialog(hwndDlg, 0);
			return TRUE;
		}	
		return 0;

// sikk---> Spinners
	case WM_NOTIFY:
		switch (((LPNMHDR)lParam)->code) 
        {
		case UDN_DELTAPOS:
			switch ((int)wParam)
			{
			case IDC_SPIN_ROTX:
				if (((LPNMUPDOWN)lParam)->iDelta < 0) 
				{
					GetDlgItemText(hwndDlg, IDC_EDIT_ROTX, sz, 255);
					nRotX = atoi(sz);
					if (GetKeyState(VK_SHIFT) < 0)
						nRotX += 90;
					else if (GetKeyState(VK_CONTROL) < 0)
						nRotX += 1;
					else
						nRotX += 15;
					if (nRotX >= 360)
						nRotX -= 360;
					sprintf(sz, "%d", nRotX);
					SetDlgItemText(hwndDlg, IDC_EDIT_ROTX, sz);
				}
				else
				{
					GetDlgItemText(hwndDlg, IDC_EDIT_ROTX, sz, 255);
					nRotX = atoi(sz);
					if (GetKeyState(VK_SHIFT) < 0)
						nRotX -= 90;
					else if (GetKeyState(VK_CONTROL) < 0)
						nRotX -= 1;
					else
						nRotX -= 15;
					if (nRotX < 0)
						nRotX += 360;
					sprintf(sz, "%d", nRotX);
					SetDlgItemText(hwndDlg, IDC_EDIT_ROTX, sz);
				}
				break;

			case IDC_SPIN_ROTY:
				if (((LPNMUPDOWN)lParam)->iDelta < 0) 
				{
					GetDlgItemText(hwndDlg, IDC_EDIT_ROTY, sz, 255);
					nRotY = atoi(sz);
					if (GetKeyState(VK_SHIFT) < 0)
						nRotY += 90;
					else if (GetKeyState(VK_CONTROL) < 0)
						nRotY += 1;
					else
						nRotY += 15;
					if (nRotY >= 360)
						nRotY -= 360;
					sprintf(sz, "%d", nRotY);
					SetDlgItemText(hwndDlg, IDC_EDIT_ROTY, sz);
				}
				else
				{
					GetDlgItemText(hwndDlg, IDC_EDIT_ROTY, sz, 255);
					nRotY = atoi(sz);
					if (GetKeyState(VK_SHIFT) < 0)
						nRotY -= 90;
					else if (GetKeyState(VK_CONTROL) < 0)
						nRotY -= 1;
					else
						nRotY -= 15;
					if (nRotY < 0)
						nRotY += 360;
					sprintf(sz, "%d", nRotY);
					SetDlgItemText(hwndDlg, IDC_EDIT_ROTY, sz);
				}
				break;

			case IDC_SPIN_ROTZ:
				if (((LPNMUPDOWN)lParam)->iDelta < 0) 
				{
					GetDlgItemText(hwndDlg, IDC_EDIT_ROTZ, sz, 255);
					nRotZ = atoi(sz);
					if (GetKeyState(VK_SHIFT) < 0)
						nRotZ += 90;
					else if (GetKeyState(VK_CONTROL) < 0)
						nRotZ += 1;
					else
						nRotZ += 15;
					if (nRotZ >= 360)
						nRotZ -= 360;
					sprintf(sz, "%d", nRotZ);
					SetDlgItemText(hwndDlg, IDC_EDIT_ROTZ, sz);
				}
				else
				{
					GetDlgItemText(hwndDlg, IDC_EDIT_ROTZ, sz, 255);
					nRotZ = atoi(sz);
					if (GetKeyState(VK_SHIFT) < 0)
						nRotZ -= 90;
					else if (GetKeyState(VK_CONTROL) < 0)
						nRotZ -= 1;
					else
						nRotZ -= 15;
					if (nRotZ < 0)
						nRotZ += 360;
					sprintf(sz, "%d", nRotZ);
					SetDlgItemText(hwndDlg, IDC_EDIT_ROTZ, sz);
				}
				break;
			}
			return 0;
		}
		return 0;
// <---sikk 
	}

	return FALSE;
}

/*
============
DoRotate
============
*/
void DoRotate ()
{
	DialogBox(g_qeglobals.d_hInstance, MAKEINTRESOURCE(IDD_ROTATE), g_hwndMain, RotateDlgProc);
}

		
/*
=====================================================================

	ARBITRARY SIDES

=====================================================================
*/

int	g_nType = 0;	// sikk - Brush Primitives

/*
============
SidesDlgProc
============
*/
INT_PTR CALLBACK SidesDlgProc (
    HWND	hwndDlg,// handle to dialog box
    UINT	uMsg,	// message
    WPARAM	wParam,	// first message parameter
    LPARAM	lParam 	// second message parameter
   )
{
	HWND	h;
	char	sz[3];
	int		nSides;	// sikk - Spinner

	INT_PTR themed;
	if (Theme::Dialog(hwndDlg, uMsg, wParam, lParam, themed))
		return themed;

	switch (uMsg)
    {
	case WM_INITDIALOG:
		if (g_nType == 1)
			SetWindowText(hwndDlg, "Arbitrary Sided Cone");
		if (g_nType == 2)
			SetWindowText(hwndDlg, "Arbitrary Sided Sphere");
		h = GetDlgItem(hwndDlg, IDC_EDIT_SIDES);
		SetFocus (h);
// sikk--->	Spinners
		nSides = 3;
		sprintf(sz, "%d", nSides);
		SetDlgItemText(hwndDlg, IDC_EDIT_SIDES, sz);
// <---sikk
// sikk--->	For more precision
		if (g_qeglobals.bGridSnap)
		{
			g_qeglobals.bGridSnap = false;
			g_bSnapCheck = true;
		}
// <---sikk
		return FALSE;

	case WM_COMMAND: 
		switch (LOWORD(wParam)) 
		{ 
		
		case IDOK:
			GetDlgItemText(hwndDlg, IDC_EDIT_SIDES, sz, 255);

// sikk---> Brush Primitives
			switch (g_nType)
			{
			case (1):
				Modify::MakeSidedCone(atoi(sz));
				break;
			case (2):
				Modify::MakeSidedSphere(atoi(sz));
				break;
//			case (3):
//				Brush_MakeSidedTorus(atoi(sz));
//				break;
			default:
				Modify::MakeSided(atoi(sz));
			}
// <---sikk
// sikk--->	For more precision
			if (g_bSnapCheck)
			{
				g_qeglobals.bGridSnap = true;
				g_bSnapCheck = false;
			}
// <---sikk

			EndDialog(hwndDlg, 1);
			break;

		case IDCANCEL:
// sikk--->	For more precision
			if (g_bSnapCheck)
			{
				g_qeglobals.bGridSnap = true;
				g_bSnapCheck = false;
			}
// <---sikk
			EndDialog(hwndDlg, 0);
			break;
		}
		return 0;

// sikk---> Spinners	
	case WM_NOTIFY:
		switch (((LPNMHDR)lParam)->code) 
        {
		case UDN_DELTAPOS:
			if (((LPNMUPDOWN)lParam)->iDelta < 0)
			{
				GetDlgItemText(hwndDlg, IDC_EDIT_SIDES, sz, 255);
				nSides = atoi(sz);
				nSides += 1;
				sprintf(sz, "%d", nSides);
				SetDlgItemText(hwndDlg, IDC_EDIT_SIDES, sz);
			}
			else
			{
				GetDlgItemText(hwndDlg, IDC_EDIT_SIDES, sz, 255);
				nSides = atoi(sz);
				if (nSides > 3)
					nSides -= 1;
				else
					nSides = 3;
				sprintf(sz, "%d", nSides);
				SetDlgItemText(hwndDlg, IDC_EDIT_SIDES, sz);
			}
			return 0;
		}
		return 0;
// <---sikk	

	default:
		return FALSE;
	}
}

/*
============
DoSides
============
*/
void DoSides (int nType)	// sikk - Brush Primitives (previously took no arguments)
{
	g_nType = nType;	// sikk - Brush Primitives
	DialogBox(g_qeglobals.d_hInstance, MAKEINTRESOURCE(IDD_SIDES), g_hwndMain, SidesDlgProc);
}		



/*
=====================================================================

	KEYLIST/MOUSELIST

=====================================================================
*/

/*
============
KeylistDlgProc
============
*/
INT_PTR CALLBACK MouselistDlgProc(
	HWND	hwndDlg,// handle to dialog box
	UINT	uMsg,	// message
	WPARAM	wParam,	// first message parameter
	LPARAM	lParam 	// second message parameter
)
{
	INT_PTR themed;
	if (Theme::DialogMessage(hwndDlg, uMsg, wParam, lParam, themed))
		return themed;
	if (uMsg == WM_INITDIALOG)
	{
		Theme::DarkDialog(hwndDlg);
		Window::DarkTitleBar(hwndDlg);
	}

	switch (uMsg)
	{
	case WM_INITDIALOG:
		{
		DWORD tab = 90;	// dialog units
		SendDlgItemMessage(hwndDlg, IDC_EDIT_MOUSELIST, EM_SETTABSTOPS, 1, (LPARAM)&tab);
		SetDlgItemText(hwndDlg, IDC_EDIT_MOUSELIST,
			"All Views\r\n"
			"============\r\n"
			"Drag divider\tResize panes\r\n"
			"\t(clip and brush tools, V/E modes\r\n"
			"\tchange what LMB does, see below)\r\n"
			"\r\n"
			"Grid Views\r\n"
			"============\r\n"
			"LMB\tSelect (replaces selection)\r\n"
			"LMB+Ctrl\tAdd / remove from selection\r\n"
			"LMB drag\tMove selection\r\n"
			"\tDrag outside it: move side\r\n"
			"\tNothing selected: create brush\r\n"
			"LMB+Ctrl drag\tShear\r\n"
			"LMB+Ctrl+Alt\tJump selection to cursor\r\n"
			"LMB+Shift\tToggle select, drag to paint\r\n"
			"LMB+Shift+Alt\tCycle through brushes\r\n"
			"Shift+DblClick\tSelect whole entity\r\n"
			"RMB drag\tPan\r\n"
			"RMB click\tContext menu\r\n"
			"RMB+Ctrl\tZoom\r\n"
			"MMB\tAim camera\r\n"
			"MMB+Ctrl / Alt\tPlace camera\r\n"
			"MMB+Shift\tMove Z checker\r\n"
			"Wheel\tZoom\r\n"
			"Wheel+Ctrl\tCycle selection under mouse\r\n"
			"\r\n"
			"Camera View\r\n"
			"============\r\n"
			"LMB\tSelect (replaces selection)\r\n"
			"LMB+Ctrl\tAdd / remove from selection\r\n"
			"LMB drag\tMove selection\r\n"
			"LMB+Alt drag\tMove selection vertically\r\n"
			"LMB+Ctrl drag\tShear\r\n"
			"LMB+Shift\tToggle select, drag to paint\r\n"
			"Shift+drag face\tMove that face (selected brush)\r\n"
			"Ctrl+Shift+drag\tPull new brush from face\r\n"
			"LMB+Shift+Alt\tCycle through brushes\r\n"
			"LMB+Ctrl+Shift\tSelect faces\r\n"
			"Ctrl+Shift+Alt\tSelect a single face\r\n"
			"Shift+DblClick\tSelect whole entity / all faces\r\n"
			"RMB drag\tLook around\r\n"
			"RMB + W A S D\tFly\r\n"
			"RMB+Shift\tOrbit\r\n"
			"RMB+Ctrl\tStrafe\r\n"
			"\t(classic camera style: RMB drives)\r\n"
			"MMB\tPick texture, apply to selection\r\n"
			"MMB+Shift\tApply texture to face\r\n"
			"MMB+Ctrl\tApply texture + alignment to brush\r\n"
			"MMB+Ctrl+Shift\tApply texture + alignment to face\r\n"
			"MMB+Alt drag\tWrap texture across faces\r\n"
			"Wheel\tMove forward / back\r\n"
			"Wheel+Ctrl\tCycle selection under mouse\r\n"
			"Wheel+Alt\tUp / down a floor\r\n"
			"\r\n"
			"Z View\r\n"
			"============\r\n"
			"LMB drag\tMove selection or its sides\r\n"
			"LMB+Shift\tSelect\r\n"
			"RMB drag\tScroll\r\n"
			"RMB+Ctrl\tZoom\r\n"
			"MMB+Ctrl\tMove camera\r\n"
			"Wheel\tScroll\r\n"
			"Wheel+Shift\tScroll faster\r\n"
			"Wheel+Ctrl\tZoom\r\n"
			"\r\n"
			"Clip Tool (X)\r\n"
			"============\r\n"
			"LMB\tPlace / drag clip point\r\n"
			"LMB+Alt drag\tQuick clip (or hold X)\r\n"
			"+Shift on release\tSplit instead\r\n"
			"Wheel over brush\tRound the cut (down = more)\r\n"
			"\r\n"
			"Draw Brushes Tool (B)\r\n"
			"============\r\n"
			"LMB\tPlace / drag point (grid views)\r\n"
			"LMB+Shift\tAdd at other end\r\n"
			"DblClick\tCreate brush\r\n"
			"\r\n"
			"Vertex / Edge Mode (V / E)\r\n"
			"============\r\n"
			"LMB\tSelect handle\r\n"
			"LMB+Ctrl\tAdd / remove handle\r\n"
			"LMB drag\tMove handles\r\n"
			"+Alt\tChange drag axis\r\n"
			"Drag empty space\tBox select (Ctrl adds)\r\n"
			"\r\n"
			"Textures\r\n"
			"============\r\n"
			"LMB\tApply, reset alignment\r\n"
			"MMB\tApply, keep alignment\r\n"
			"RMB drag\tScroll\r\n"
			"RMB+Ctrl drag\tScale thumbnails\r\n"
			"RMB click\tContext menu\r\n"
			"Wheel\tScroll\r\n"
			"Wheel+Shift\tScroll faster\r\n"
			"Wheel+Ctrl\tScale thumbnails\r\n"
			"\r\n"
			"Entities\r\n"
			"============\r\n"
			"DblClick class\tCreate entity / change class\r\n"
			"\r\n"
		);
		}
		return TRUE;

	case WM_CLOSE:
		EndDialog(hwndDlg, 0);
		return 0;

	case WM_COMMAND:
		switch (LOWORD(wParam))
		{
		case IDCLOSE:
			EndDialog(hwndDlg, 1);
			break;
		}
		return 0;
	}
	return FALSE;
}

void DoMouselist()
{
	DialogBox(g_qeglobals.d_hInstance, MAKEINTRESOURCE(IDD_MOUSELIST), g_hwndMain, MouselistDlgProc);
}

/*
============
KeylistDlgProc
============
*/
INT_PTR CALLBACK KeylistDlgProc ( 
    HWND	hwndDlg,// handle to dialog box
    UINT	uMsg,	// message
    WPARAM	wParam,	// first message parameter
    LPARAM	lParam 	// second message parameter
   )
{
	INT_PTR themed;
	if (Theme::DialogMessage(hwndDlg, uMsg, wParam, lParam, themed))
		return themed;
	if (uMsg == WM_INITDIALOG)
	{
		Theme::DarkDialog(hwndDlg);
		Window::DarkTitleBar(hwndDlg);
	}

	switch (uMsg)
    {
	case WM_INITDIALOG:
		{
		DWORD tab = 90;	// dialog units
		SendDlgItemMessage(hwndDlg, IDC_EDIT_KEYLIST, EM_SETTABSTOPS, 1, (LPARAM)&tab);
		SetDlgItemText(hwndDlg, IDC_EDIT_KEYLIST,
			"File\r\n"
			"============\r\n"
			"Ctrl+N\tNew map\r\n"
			"Ctrl+O\tOpen\r\n"
			"Ctrl+S\tSave\r\n"
			"Ctrl+Shift+S\tSave as\r\n"
			"Ctrl+L\tLoad project\r\n"
			"Ctrl+Shift+N\tNew project\r\n"
			"Ctrl+Shift+M\tExport selection\r\n"
			"Ctrl+F\tFind brush or entity\r\n"
			"F9\tBuild and run\r\n"
			"Shift+F9\tBuild settings\r\n"
			"\r\n"
			"Panels and Info\r\n"
			"============\r\n"
			"N\tEntities\r\n"
			"T\tTextures\r\n"
			"S\tSurfaces\r\n"
			"O\tConsole\r\n"
			"Alt+1 / 2 / 3\tTop / Front / Side view\r\n"
			"Alt+4\tZ view\r\n"
			"F2\tMap info\r\n"
			"F3\tEntity info\r\n"
			"F4\tPreferences\r\n"
			"Q\tToggle size info\r\n"
			"\r\n"
			"Views\r\n"
			"============\r\n"
			"Tab\tCycle view under mouse\r\n"
			"Shift+Tab\tSwap grid and camera\r\n"
			"F\tFrame selection or map (2D, Z)\r\n"
			"\\\tCenter views on selection\r\n"
			"End\tLevel camera\r\n"
			"Home\tGrid zoom 100%\r\n"
			"Insert / Delete\tGrid zoom in / out\r\n"
			"Ctrl+Home\tZ zoom 100%\r\n"
			"Ctrl+Ins / Del\tZ zoom in / out\r\n"
			"Ctrl+\\\tCubic clipping\r\n"
			"Ctrl+[ / ]\tClip range nearer / farther\r\n"
			"\r\n"
			"Camera\r\n"
			"============\r\n"
			"Up / Down\tForward / back\r\n"
			"Left / Right\tTurn\r\n"
			"A / Z\tLook up / down\r\n"
			"D / C\tMove up / down\r\n"
			", / .\tStrafe left / right\r\n"
			"PgUp / PgDn\tFloor above / below\r\n"
			"\r\n"
			"Grid\r\n"
			"============\r\n"
			"1-9\tGrid size 1-256\r\n"
			"- / +\tGrid smaller / larger\r\n"
			"0\tShow grid\r\n"
			"\r\n"
			"Editing\r\n"
			"============\r\n"
			"Ctrl+Z / Ctrl+Y\tUndo / redo\r\n"
			"Ctrl+X / C / V\tCut / copy / paste\r\n"
			"Space + drag\tClone (see Preferences)\r\n"
			"Backspace\tDelete\r\n"
			"Alt+arrows\tNudge by grid\r\n"
			"Shift+D\tDrop to floor\r\n"
			"Ctrl+Shift+D\tDrop lift (func_plat) to floor\r\n"
			"Wheel on Value\tStep an entity number\r\n"
			"Shift+F\tFlip (view under mouse)\r\n"
			"R\tRotate (view under mouse)\r\n"
			"Ctrl+Shift+R\tArbitrary rotation\r\n"
			"\r\n"
			"Brushes and Entities\r\n"
			"============\r\n"
			"B\tDraw brushes tool\r\n"
			"X\tClip tool\r\n"
			"Enter\tClip / create drawn brush\r\n"
			"Shift+Enter\tSplit\r\n"
			"Ctrl+Enter\tFlip clip side\r\n"
			"V\tVertex mode\r\n"
			"E\tEdge mode\r\n"
			"Ctrl+3-9\t3-9 sided cylinder\r\n"
			"Ctrl+B\tCone\r\n"
			"Ctrl+Shift+B\tSphere\r\n"
			"M  or  Alt+M\tCSG merge\r\n"
			"Alt+H\tCSG hollow\r\n"
			"Alt+S\tCSG subtract\r\n"
			"Ctrl+K\tConnect entities\r\n"
			"Ctrl+I\tMove brush into entity\r\n"
			"Ctrl+U\tMove brush to world\r\n"
			"K\tEntity color\r\n"
			"\r\n"
			"Selection and Visibility\r\n"
			"============\r\n"
			"Esc\tCancel / deselect\r\n"
			"I\tInvert\r\n"
			"Ctrl+A\tSelect all\r\n"
			"Ctrl+Shift+A\tSelect all of type\r\n"
			"Ctrl+Tab\tNext brush in entity\r\n"
			"Ctrl+T\tMatching texture\r\n"
			"Ctrl+E\tMatching key/value\r\n"
			"Alt+C\tComplete tall\r\n"
			"Alt+P\tPartial tall\r\n"
			"Alt+T\tTouching\r\n"
			"Alt+I\tInside\r\n"
			"H\tHide selected\r\n"
			"Shift+H\tHide unselected\r\n"
			"Ctrl+H\tShow hidden\r\n"
			"/\tIsolate selection\r\n"
			"\r\n"
			"Region\r\n"
			"============\r\n"
			"Alt+O\tRegion off\r\n"
			"Alt+B\tRegion from brush\r\n"
			"Alt+X / Y / Z\tRegion from XY / YZ / XZ\r\n"
			"\r\n"
			"Texturing\r\n"
			"============\r\n"
			"L\tTexture lock\r\n"
			"U\tHide unused textures\r\n"
			"Shift+arrows\tShift texture\r\n"
			"Ctrl+arrows\tScale texture\r\n"
			"Ctrl+Shift+Up/Dn\tRotate 1\r\n"
			"Ctrl+Shift+Lt/Rt\tRotate 15\r\n"
			"Ctrl+R\tFind / replace textures\r\n"
			"\r\n"
			"Leaks\r\n"
			"============\r\n"
			"Ctrl+. / Ctrl+,\tNext / previous leak point\r\n"
			"\r\n"
		);
		}
		return TRUE;

	case WM_CLOSE:
		EndDialog(hwndDlg, 0);
		return 0;

	case WM_COMMAND:
		switch (LOWORD(wParam))
		{
		case IDCLOSE:
			EndDialog(hwndDlg, 1);
			break;
		}
		return 0;
	}
	return FALSE;
}

/*
============
DoKeylist
============
*/
void DoKeylist ()
{
	DialogBox(g_qeglobals.d_hInstance, MAKEINTRESOURCE(IDD_KEYLIST), g_hwndMain, KeylistDlgProc );
}
// <---sikk





// sikk---> Create Entity Dialog (*ripped from QE5)
/*
=====================================================================

	CREATE ENTITY

=====================================================================
*/

bool g_bPointBased, g_bBrushBased, g_bFromSelection;

/*
============
FillEntityListbox
============
*/
void FillEntityListbox (HWND hwnd, bool bPointbased, bool bBrushbased)
{
	EntClass   *pec;
	int			index;

	SendMessage(hwnd, LB_RESETCONTENT, 0, 0);

	for (auto ecIt = EntClass::cbegin(); ecIt != EntClass::cend(); ecIt++)
	{
		pec = *ecIt;
		if (pec->IsPointClass())
		{
			if (bPointbased)
			{
				index = SendMessage(hwnd, LB_ADDSTRING, 0, (LPARAM)pec->name.data());
				SendMessage(hwnd, LB_SETITEMDATA, index, (LPARAM)pec);
			}
		}
		else
		{
			if (bBrushbased)
			{
				index = SendMessage(hwnd, LB_ADDSTRING, 0, (LPARAM)pec->name.data());
				SendMessage(hwnd, LB_SETITEMDATA, index, (LPARAM)pec);
			}
		}
	}	
	SendMessage(hwnd, LB_SETCURSEL, (WPARAM)0, (LPARAM)0);
}

/*
============
ConfirmClassnameHack
============
*/
bool ConfirmClassnameHack(EntClass *desired)
{
	char	text[768];

	if (desired->IsPointClass())
		sprintf(text, "%s is a point entity. Are you sure you want to\ncreate one out of the selected brushes?", desired->name.c_str());
	else
		sprintf(text, "%s is a brush-based entity. Are you sure you want to create one with no brushes?", desired->name.c_str());

	return (Theme::Message(g_hwndMain, text, "eQuaked: Confirm Entity Creation", MB_OKCANCEL | MB_ICONQUESTION) == IDOK);
}

/*
============
CreateEntityDlg_Make
============
*/
bool CreateEntityDlg_Make (HWND h)
{
	int			index;
	EntClass	*pec;

	index = SendMessage(h, LB_GETCURSEL, 0, 0);
	pec = (EntClass *)SendMessage(h, LB_GETITEMDATA, index, 0);

	return Entity::Create(pec);
}

/*
============
CreateEntityDlgProc
============
*/
INT_PTR CALLBACK CreateEntityDlgProc (
    HWND	hwndDlg,// handle to dialog box
    UINT	uMsg,	// message
    WPARAM	wParam,	// first message parameter
    LPARAM	lParam 	// second message parameter
   )
{
	static HWND	h;

	INT_PTR themed;
	if (Theme::Dialog(hwndDlg, uMsg, wParam, lParam, themed))
		return themed;

	switch (uMsg)
    {
	case WM_INITDIALOG:
		h = GetDlgItem(hwndDlg, IDC_LIST_CREATEENTITY);
		FillEntityListbox(h, g_bPointBased, g_bBrushBased);
		SetFocus(h);
		return FALSE;

	case WM_COMMAND: 
		switch (LOWORD(wParam)) 
		{
		case IDOK:
			if (CreateEntityDlg_Make(h))
				EndDialog(hwndDlg, 1);
			else
				SetFocus(hwndDlg);
			return TRUE;
			
		case IDCANCEL:
			EndDialog(hwndDlg, 0);
			return TRUE;
			
		case IDC_LIST_CREATEENTITY:
			switch (HIWORD(wParam))
			{
			case LBN_DBLCLK:
				if (CreateEntityDlg_Make(h))
					EndDialog(hwndDlg, 1);
				else
					SetFocus(hwndDlg);
				break;
			}
			break;
		}
		return 0;
	}
	return FALSE;
}

/*
============
DoCreateEntity
============
*/
void DoCreateEntity (bool bPointbased, bool bBrushbased, bool bSel, const vec3 origin)
{
	g_bPointBased = bPointbased;
	g_bBrushBased = bBrushbased;
	g_bFromSelection = bSel;
	//if (!bSel)
		g_brSelectedBrushes.mins = origin;

	DialogBox(g_qeglobals.d_hInstance, MAKEINTRESOURCE(IDD_CREATEENTITY), g_hwndMain, CreateEntityDlgProc);
}
// <---sikk


// sikk---> Map Info Dialog
/*
=====================================================================

	MAP INFO

=====================================================================
*/

/*
============
MapInfoDlgProc
============
*/
INT_PTR CALLBACK MapInfoDlgProc (
    HWND	hwndDlg,// handle to dialog box
    UINT	uMsg,	// message
    WPARAM	wParam,	// first message parameter
    LPARAM	lParam 	// second message parameter
   )
{
	static HWND	hList;
	int			nTotalBrushes = 0, 
				nTotalPointEnts = 0, 
				nTotalBrushEnts = 0, 
				nTotalFaces = 0,
				nCount = 0,
				nSkyBrushes = 0,
				nWaterBrushes = 0,
				nClipBrushes = 0;
	Brush    *pBrush;
	Face	   *pFace;
	Entity   *pEntity;
	EntClass   *pEClass;
	char		sz[256];
	int			nTabs[] = {128};

	INT_PTR themed;
	if (Theme::Dialog(hwndDlg, uMsg, wParam, lParam, themed))
		return themed;

	switch (uMsg)
    {
	case WM_INITDIALOG:
		hList = GetDlgItem(hwndDlg, IDC_LIST_ENTITYBREAKDOWN);
		SendMessage(hList, LB_SETTABSTOPS, (WPARAM)1, (LPARAM)(LPINT)nTabs);

		for (pBrush = g_map.brActive.Next(); pBrush != &g_map.brActive; pBrush = pBrush->Next())
		{
			if (pBrush->owner->IsWorld())
			{
				// we don't want to count point entity faces 
				for (pFace = pBrush->faces; pFace; pFace = pFace->fnext)
					nTotalFaces++;
				nTotalBrushes++;
			}
			else if (pBrush->owner->IsPoint())
				nTotalPointEnts++;
			else
				nTotalBrushEnts++;

			std::string texname = pBrush->faces->texdef.Name();
			if (texname._Starts_with("sky"))
				nSkyBrushes++;
			if (texname._Starts_with("*"))
				nWaterBrushes++;
			if (texname._Starts_with("clip"))
				nClipBrushes++;
		}

		for (auto ecIt = EntClass::cbegin(); ecIt != EntClass::cend(); ecIt++) 
		{
			pEClass = *ecIt;
			for (pEntity = g_map.entities.Next(); pEntity != &g_map.entities; pEntity = pEntity->Next())
				if (pEntity->eclass->name == pEClass->name)
					nCount++;

			if (nCount)
			{
				sprintf(sz, "%s\t%d", pEClass->name.c_str(), nCount);
				SendMessage(hList, LB_ADDSTRING, 0, (LPARAM)(LPCTSTR)sz);
				nCount = 0;
			}
		}	
	
		SetDialogInt(hwndDlg, IDC_EDIT_TOTALBRUSHES, nTotalBrushes);
		SetDialogInt(hwndDlg, IDC_EDIT_TOTALBRUSHENTS, nTotalBrushEnts);
		SetDialogInt(hwndDlg, IDC_EDIT_TOTALPOINTENTS, nTotalPointEnts);
		SetDialogInt(hwndDlg, IDC_EDIT_TOTALFACES, nTotalFaces);
		SetDialogInt(hwndDlg, IDC_EDIT_TOTALTEXTURES, g_map.numTextures);
		SetDialogInt(hwndDlg, IDC_EDIT_SKYBRUSHES, nSkyBrushes);
		SetDialogInt(hwndDlg, IDC_EDIT_WATERBRUSHES, nWaterBrushes);
		SetDialogInt(hwndDlg, IDC_EDIT_CLIPBRUSHES, nClipBrushes);
		return TRUE;

	case WM_CLOSE:
		EndDialog(hwndDlg, 0);
		return 0;

	case WM_COMMAND: 
		switch (LOWORD(wParam)) 
		{ 
		case IDOK:
			EndDialog(hwndDlg, 1);
			return TRUE;
		case IDCANCEL:
			EndDialog(hwndDlg, 0);
			break;
		}
		return 0;
	}
	return FALSE;
}

/*
============
DoMapInfo
============
*/
void DoMapInfo ()
{
	DialogBox(g_qeglobals.d_hInstance, MAKEINTRESOURCE(IDD_MAPINFO), g_hwndMain, MapInfoDlgProc);
}
// <---sikk


// sikk---> Entity Info Dialog
/*
=====================================================================

	ENTITY INFO

FIXME: EntityInfo TreeView does not update  entities deleted from main
		app until map is saved/autosaved. Radiant's works the same way. 
=====================================================================
*/

/*
============
AddOneItem

This function fills in the TV_ITEM and TV_INSERTSTRUCT structures 
and adds the item to the tree view.
============
*/
HTREEITEM AddOneItem (HWND hWnd, HTREEITEM hParent, HTREEITEM hInsAfter,
					  LPSTR szText, Entity *pEntity)
{
	HTREEITEM		hItem;
	TVITEM			tvI;
	TVINSERTSTRUCT	tvIns;

	// The .pszText, .cchTextMax, and .lParam are filled in.
	tvI.mask = TVIF_TEXT | TVIF_PARAM;
	tvI.pszText = szText;
	tvI.cchTextMax = lstrlen(szText);
	tvI.lParam = (LPARAM)pEntity;

	tvIns.item = tvI;
	tvIns.hInsertAfter = hInsAfter;
	tvIns.hParent = hParent;
  
	// Insert the item into the tree.
	hItem = TreeView_InsertItem(hWnd, &tvIns);

	return (hItem);
}

/*
============
AddTreeViewItems
============
*/
void AddTreeViewItems (HWND hWnd, Entity *pEntArray[], int nCount)
{
	HTREEITEM hTRoot;
	int	i;


	// add root item
	hTRoot = AddOneItem(hWnd, TVI_ROOT, (HTREEITEM)TVI_ROOT, pEntArray[0]->eclass->name.data(), pEntArray[0]);
	
	// then add all valid array elements as subitems
	for (i = 0; i < nCount; i++)
		AddOneItem(hWnd, hTRoot, (HTREEITEM)TVI_LAST, pEntArray[i]->eclass->name.data(), pEntArray[i]);
}

/*
============
OnSelectionChange
============
*/
void OnSelectionChange (HWND hTree, HWND hList)
{
	HTREEITEM		hItem = TreeView_GetSelection(hTree);
	TVITEM			tvI;
	LVITEM			lvItem;
	Entity       *pEntity;
	EPair        *pEpair;
	std::string temp;

	// If root item is selected, clear List Control and return
	if (TreeView_GetChild(hTree, hItem))
	{
		ListView_DeleteAllItems(hList);
		return;
	}

	tvI.hItem = hItem;
	tvI.mask = TVIF_PARAM;

	ListView_DeleteAllItems(hList);
	lvItem.mask = LVIF_TEXT;

	if (hItem)
	{
		TreeView_GetItem(hTree, &tvI);
			
		pEntity = (Entity *)tvI.lParam;
					
		for (pEpair = pEntity->epairs; pEpair; pEpair = pEpair->next)
		{
			lvItem.iItem = 0;
			lvItem.iSubItem = 0;
			temp = pEpair->GetKey();
			lvItem.pszText = temp.data();
			ListView_InsertItem(hList, &lvItem);

			lvItem.iItem = 0;
			lvItem.iSubItem = 1;
			temp = pEpair->GetValue();
			lvItem.pszText = temp.data();
			ListView_SetItem(hList, &lvItem);
		}
	}
}

/*
============
OnSelect
============
*/
void OnSelect (HWND hTree)
{
	HTREEITEM hItem = TreeView_GetSelection(hTree);
	TVITEM tvI;

	// If root item is selected, do nothing and return
	if (TreeView_GetChild(hTree, hItem))
		return;

	tvI.hItem = hItem;
	tvI.mask = TVIF_PARAM;
	TreeView_GetItem(hTree, &tvI);

	if (hItem)
	{
		Entity *pEntity = (Entity *)tvI.lParam;
		if (pEntity)
		{
			Selection::DeselectAll();
			Selection::HandleBrush(pEntity->brushes.ENext(), true);
		}
	}

	// Center on selected entity and update the windows
	for (int i = 0; i < 4; i++)
		g_vGrid[i].PositionView();
	g_vCamera.PositionCenter();
	g_vZ.PositionCenter();
	WndMain_ForceUpdateWindows(W_SCENE);
}

/*
============
OnDelete
============
*/
void OnDelete (HWND hTree, HWND hList)
{
	HTREEITEM	hItem = TreeView_GetSelection(hTree);
	TVITEM		tvI;

	// If root item is selected, do nothing and return
	if (TreeView_GetChild(hTree, hItem))
		return;

	tvI.hItem = hItem;
	tvI.mask = 	TVIF_TEXT;
	TreeView_GetItem(hTree, &tvI);
	// If worldspawn is selected, do nothing and return
	// I guess is selects the last brush made but it is 
	// unnecessary to delete brushes this way
	if (!strcmp(tvI.pszText, "worldspawn"))
		return;

	if (hItem)
	{
		OnSelect(hTree);
		Modify::Delete();
		TreeView_DeleteItem(hTree, hItem);
		ListView_DeleteAllItems(hList);
	}

	WndMain_ForceUpdateWindows(W_SCENE); 
}

/*
============
EntityInfoDlgProc
============
*/
INT_PTR CALLBACK EntityInfoDlgProc (
    HWND	hwndDlg,// handle to dialog box
    UINT	uMsg,	// message
    WPARAM	wParam,	// first message parameter
    LPARAM	lParam 	// second message parameter
   )
{
	static HWND	hTree, hList;
	Entity   *pEntity;
	Entity   *pEntArray[1024];
	EntClass   *pEClass;
	int			nCount = 0;
	HTREEITEM	hTRoot;


    LVCOLUMN	lvC;
	RECT rect;

	INT_PTR themed;
	if (Theme::Dialog(hwndDlg, uMsg, wParam, lParam, themed))
		return themed;

	switch (uMsg)
    {
	case WM_INITDIALOG:
		hTree = GetDlgItem(hwndDlg, IDC_TREE_ENTITY);
		hList = GetDlgItem(hwndDlg, IDC_LIST_ENTITY);

		GetClientRect(hList, &rect);

		lvC.mask = LVCF_FMT | LVCF_WIDTH | LVCF_TEXT | LVCF_SUBITEM;
		lvC.fmt = LVCFMT_LEFT;		// left align the column
		lvC.cx = rect.right / 2;	// width of the column, in pixels

		lvC.pszText = "Key";
		lvC.iSubItem = 1;
		ListView_InsertColumn(hList, 0, &lvC);

		lvC.pszText = "Value";
		ListView_InsertColumn(hList, 1, &lvC);
		ListView_DeleteColumn(hList, 2);
		Theme::Paint(ListView_GetHeader(hList), Theme::PaintHeader);

		// add worldspawn entity first
		hTRoot = AddOneItem(hTree, TVI_ROOT, (HTREEITEM)TVI_ROOT, g_map.world->eclass->name.data(), g_map.world);
		AddOneItem(hTree, hTRoot, (HTREEITEM)TVI_LAST, g_map.world->eclass->name.data(), g_map.world);

		// Nested for loop to group entites. Take each avalible entity class
		// and check them with all active entites, pulling matches into an array.
		for (auto ecIt = EntClass::cbegin(); ecIt != EntClass::cend(); ecIt++)
		{
			pEClass = *ecIt;
			for (pEntity = g_map.entities.Next(); pEntity != &g_map.entities; pEntity = pEntity->Next())
			{
				if (pEntity->eclass->name == pEClass->name)
				{
					pEntArray[nCount] = pEntity;
					nCount++;
				}
			}

			if (nCount)
			{
				AddTreeViewItems(hTree, pEntArray, nCount);
				nCount = 0;
			}
		}
		return TRUE;

	case WM_CLOSE:
		EndDialog(hwndDlg, 0);
		return 0;

	case WM_COMMAND: 
		switch (LOWORD(wParam)) 
		{ 
		case IDOK:
			EndDialog(hwndDlg, 1);
			return TRUE;
		case IDCANCEL:
			EndDialog(hwndDlg, 0);
			break;
		case IDC_BUTTON_SELECT:
			OnSelect(hTree);
			return TRUE;
		case IDC_BUTTON_DELETE:
			OnDelete(hTree, hList);	// FIXME: crashes
			return TRUE;
		}
		return 0;

	case WM_NOTIFY:
		switch (((LPNMHDR)lParam)->code)
		{
		case TVN_SELCHANGED:
			OnSelectionChange(hTree, hList);
			break;

		case NM_DBLCLK:
			OnSelect(hTree);
			break;
		}
		return 0;
	}
	return FALSE;
}

/*
============
DoEntityInfo
============
*/
void DoEntityInfo ()
{
	DialogBox(g_qeglobals.d_hInstance, MAKEINTRESOURCE(IDD_ENTITYINFO), g_hwndMain, EntityInfoDlgProc);
}
// <---sikk



// sikk---> Brush Scaling Dialog
/*
=====================================================================

	SCALE BRUSH

=====================================================================
*/

/*
============
ScaleDlgProc
============
*/
INT_PTR CALLBACK ScaleDlgProc (
    HWND	hwndDlg,// handle to dialog box
    UINT	uMsg,	// message
    WPARAM	wParam,	// first message parameter
    LPARAM	lParam 	// second message parameter
   )
{
	float	fScaleX, fScaleY, fScaleZ;	// sikk - Spinners
	float	x, y, z;
	char	sz[4], szCheck[8];

	INT_PTR themed;
	if (Theme::Dialog(hwndDlg, uMsg, wParam, lParam, themed))
		return themed;

	switch (uMsg)
    {
	case WM_INITDIALOG:
		SetFocus(GetDlgItem(hwndDlg, IDC_EDIT_SCALEX));
		// For more precise scaling
		if (g_qeglobals.bGridSnap)
		{
			g_qeglobals.bGridSnap = false;
			g_bSnapCheck = true;
		}

		SetDlgItemText(hwndDlg, IDC_EDIT_SCALEX, "1.00");
		SetDlgItemText(hwndDlg, IDC_EDIT_SCALEY, "1.00");
		SetDlgItemText(hwndDlg, IDC_EDIT_SCALEZ, "1.00");
		return FALSE;

	case WM_COMMAND: 
		switch (LOWORD(wParam)) 
		{ 
		case IDOK:
			GetDlgItemText(hwndDlg, IDCANCEL, szCheck, 8);
			if (strncmp(szCheck, "Close", 5))
			{
				GetDlgItemText(hwndDlg, IDC_EDIT_SCALEX, sz, 255);
				x = atof(sz);
				GetDlgItemText(hwndDlg, IDC_EDIT_SCALEY, sz, 255);
				y = atof(sz);
				GetDlgItemText(hwndDlg, IDC_EDIT_SCALEZ, sz, 255);
				z = atof(sz);

				Transform_Scale(x, y, z);
			}

			// For more precise scaling
			if (g_bSnapCheck)
			{
				g_qeglobals.bGridSnap = true;
				g_bSnapCheck = false;
			}
			EndDialog(hwndDlg, 1);
			WndMain_UpdateWindows(W_XY | W_Z | W_CAMERA);
			return TRUE;

		case IDAPPLY:
			GetDlgItemText(hwndDlg, IDC_EDIT_SCALEX, sz, 255);
			x = atof(sz);
			GetDlgItemText(hwndDlg, IDC_EDIT_SCALEY, sz, 255);
			y = atof(sz);
			GetDlgItemText(hwndDlg, IDC_EDIT_SCALEZ, sz, 255);
			z = atof(sz);

			Transform_Scale(x, y, z);

			SetDlgItemText(hwndDlg, IDCANCEL, "Close");
			WndMain_ForceUpdateWindows(W_SCENE);			
			return TRUE;

		case IDCANCEL:
			// For more precise scaling
			if (g_bSnapCheck)
			{
				g_qeglobals.bGridSnap = true;
				g_bSnapCheck = false;
			}

			EndDialog(hwndDlg, 0);
			return TRUE;
		}	
		return 0;

	case WM_NOTIFY:
		switch (((LPNMHDR)lParam)->code) 
        {
		case UDN_DELTAPOS:
			switch ((int)wParam)
			{
			case IDC_SPIN_SCALEX:
				if (((LPNMUPDOWN)lParam)->iDelta < 0) 
				{
					GetDlgItemText(hwndDlg, IDC_EDIT_SCALEX, sz, 255);
					fScaleX = atof(sz);
					if (GetKeyState(VK_SHIFT) < 0)
						fScaleX += 0.10f;
					else if (GetKeyState(VK_CONTROL) < 0)
						fScaleX += 0.01f;
					else
						fScaleX += 1.00f;
					sprintf(sz, "%1.2f", fScaleX);
					SetDlgItemText(hwndDlg, IDC_EDIT_SCALEX, sz);
				}
				else
				{
					GetDlgItemText(hwndDlg, IDC_EDIT_SCALEX, sz, 255);
					fScaleX = atof(sz);
					if (GetKeyState(VK_SHIFT) < 0)
						fScaleX -= 0.10f;
					else if (GetKeyState(VK_CONTROL) < 0)
						fScaleX -= 0.01f;
					else
						fScaleX -= 1.00f;
					if (fScaleX <= 0)
						fScaleX = 0.01f;
					sprintf(sz, "%1.2f", fScaleX);
					SetDlgItemText(hwndDlg, IDC_EDIT_SCALEX, sz);
				}
				break;

			case IDC_SPIN_SCALEY:
				if (((LPNMUPDOWN)lParam)->iDelta < 0) 
				{
					GetDlgItemText(hwndDlg, IDC_EDIT_SCALEY, sz, 255);
					fScaleY = atof(sz);
					if (GetKeyState(VK_SHIFT) < 0)
						fScaleY += 0.10f;
					else if (GetKeyState(VK_CONTROL) < 0)
						fScaleY += 0.01f;
					else
						fScaleY += 1.00f;
					sprintf(sz, "%1.2f", fScaleY);
					SetDlgItemText(hwndDlg, IDC_EDIT_SCALEY, sz);
				}
				else
				{
					GetDlgItemText(hwndDlg, IDC_EDIT_SCALEY, sz, 255);
					fScaleY = atof(sz);
					if (GetKeyState(VK_SHIFT) < 0)
						fScaleY -= 0.10f;
					else if (GetKeyState(VK_CONTROL) < 0)
						fScaleY -= 0.01f;
					else
						fScaleY -= 1.00f;
					if (fScaleY <= 0)
						fScaleY = 0.01f;
					sprintf(sz, "%1.2f", fScaleY);
					SetDlgItemText(hwndDlg, IDC_EDIT_SCALEY, sz);
				}
				break;

			case IDC_SPIN_SCALEZ:
				if (((LPNMUPDOWN)lParam)->iDelta < 0) 
				{
					GetDlgItemText(hwndDlg, IDC_EDIT_SCALEZ, sz, 255);
					fScaleZ = atof(sz);
					if (GetKeyState(VK_SHIFT) < 0)
						fScaleZ += 0.10f;
					else if (GetKeyState(VK_CONTROL) < 0)
						fScaleZ += 0.01f;
					else
						fScaleZ += 1.00f;
					sprintf(sz, "%1.2f", fScaleZ);
					SetDlgItemText(hwndDlg, IDC_EDIT_SCALEZ, sz);
				}
				else
				{
					GetDlgItemText(hwndDlg, IDC_EDIT_SCALEZ, sz, 255);
					fScaleZ = atof(sz);
					if (GetKeyState(VK_SHIFT) < 0)
						fScaleZ -= 0.10f;
					else if (GetKeyState(VK_CONTROL) < 0)
						fScaleZ -= 0.01f;
					else
						fScaleZ -= 1.00f;
					if (fScaleZ <= 0)
						fScaleZ = 0.01f;
					sprintf(sz, "%1.2f", fScaleZ);
					SetDlgItemText(hwndDlg, IDC_EDIT_SCALEZ, sz);
				}
				break;
			}
			return 0;
		}
		return 0;
	}

	return FALSE;
}

/*
============
DoScale
============
*/
void DoScale ()
{
	DialogBox(g_qeglobals.d_hInstance, MAKEINTRESOURCE(IDD_SCALE), g_hwndMain, ScaleDlgProc);
}
// <---sikk 


// sikk---> Camera Speed Dialog
/*
=====================================================================

	CAMERA SPEED

=====================================================================
*/

/*
============
camera speed popup

a small flat slider under the toolbar button, the same steps as Camera Speed in
Preferences (10% to 400% of the old default) and the same setting, applied live.
closes with Esc, Enter, or a click anywhere else
============
*/
#define CAMSPD_W	260
#define CAMSPD_H	62
#define CAMSPD_100	1024	// CameraSpeed at 100%
#define CAMSPD_MAX	40		// steps of 10%

static DWORD g_camSpeedClosed;	// when the popup last closed

static int CamSpeed_Pos() { return min(max(1, (int)lroundf(g_cfgEditor.CameraSpeed * 10.0f / CAMSPD_100)), CAMSPD_MAX); }

static RECT CamSpeed_Track(HWND wnd)
{
	RECT c;
	GetClientRect(wnd, &c);
	RECT t = { c.left + 18, 38, c.right - 18, 42 };
	return t;
}

static int CamSpeed_X(HWND wnd, int pos)
{
	RECT t = CamSpeed_Track(wnd);
	return t.left + (t.right - t.left) * (pos - 1) / (CAMSPD_MAX - 1);
}

static void CamSpeed_Set(HWND wnd, int pos)
{
	pos = min(max(1, pos), CAMSPD_MAX);
	if (pos == CamSpeed_Pos())
		return;
	g_cfgEditor.CameraSpeed = pos * CAMSPD_100 / 10;
	InvalidateRect(wnd, NULL, FALSE);
}

static void CamSpeed_SetFromX(HWND wnd, int x)
{
	RECT t = CamSpeed_Track(wnd);
	CamSpeed_Set(wnd, 1 + (int)lroundf((x - t.left) * (CAMSPD_MAX - 1) / (float)max(1, (int)(t.right - t.left))));
}

static void CamSpeed_Paint(HWND wnd, HDC dc)
{
	RECT c;
	GetClientRect(wnd, &c);
	Theme::Fill(dc, c, Theme::Panel);
	Theme::Frame(dc, c, Theme::Edge);
	SetBkMode(dc, TRANSPARENT);
	HGDIOBJ oldFont = SelectObject(dc, Theme::UIFont());

	int pos = CamSpeed_Pos();
	char pct[16];
	sprintf(pct, "%d%%", pos * 10);
	RECT label = { c.left + 14, 6, c.right - 14, 28 };
	SetTextColor(dc, Theme::Text);
	DrawTextA(dc, "Camera Speed", -1, &label, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
	SetTextColor(dc, Theme::Accent);
	DrawTextA(dc, pct, -1, &label, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);

	RECT t = CamSpeed_Track(wnd);
	int cy = (t.top + t.bottom) / 2;
	for (int v = 1; v <= CAMSPD_MAX; v++)
	{
		int x = CamSpeed_X(wnd, v);
		RECT tick = { x, cy + 8, x + 1, cy + (v % 5 ? 11 : 13) };
		Theme::Fill(dc, tick, Theme::Hot);
	}
	int tx = CamSpeed_X(wnd, pos);
	Theme::Fill(dc, t, Theme::Field);
	RECT fill = { t.left, t.top, tx, t.bottom };
	Theme::Fill(dc, fill, Theme::Accent);
	RECT knob = { tx - 6, cy - 9, tx + 6, cy + 9 };
	Theme::Fill(dc, knob, RGB(200, 202, 205));
	Theme::Frame(dc, knob, Theme::Accent);

	SelectObject(dc, oldFont);
}

static LRESULT CALLBACK CamSpeed_Proc(HWND wnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
	switch (msg)
	{
	case WM_ERASEBKGND:
		return 1;
	case WM_PAINT:
	{
		PAINTSTRUCT ps;
		HDC dc = BeginPaint(wnd, &ps);
		RECT c;
		GetClientRect(wnd, &c);
		HDC mem = CreateCompatibleDC(dc);
		HBITMAP bmp = CreateCompatibleBitmap(dc, c.right, c.bottom);
		HGDIOBJ oldBmp = SelectObject(mem, bmp);
		CamSpeed_Paint(wnd, mem);
		BitBlt(dc, 0, 0, c.right, c.bottom, mem, 0, 0, SRCCOPY);
		SelectObject(mem, oldBmp);
		DeleteObject(bmp);
		DeleteDC(mem);
		EndPaint(wnd, &ps);
		return 0;
	}
	case WM_LBUTTONDOWN:
		SetCapture(wnd);
		CamSpeed_SetFromX(wnd, (short)LOWORD(lParam));
		return 0;
	case WM_MOUSEMOVE:
		if (GetCapture() == wnd)
			CamSpeed_SetFromX(wnd, (short)LOWORD(lParam));
		return 0;
	case WM_LBUTTONUP:
		if (GetCapture() == wnd)
			ReleaseCapture();
		return 0;
	case WM_MOUSEWHEEL:
		CamSpeed_Set(wnd, CamSpeed_Pos() + (GET_WHEEL_DELTA_WPARAM(wParam) > 0 ? 1 : -1));
		return 0;
	case WM_KEYDOWN:
		switch (wParam)
		{
		case VK_LEFT: case VK_DOWN:		CamSpeed_Set(wnd, CamSpeed_Pos() - 1); break;
		case VK_RIGHT: case VK_UP:		CamSpeed_Set(wnd, CamSpeed_Pos() + 1); break;
		case VK_PRIOR:					CamSpeed_Set(wnd, CamSpeed_Pos() + 5); break;
		case VK_NEXT:					CamSpeed_Set(wnd, CamSpeed_Pos() - 5); break;
		case VK_HOME:					CamSpeed_Set(wnd, 1); break;
		case VK_END:					CamSpeed_Set(wnd, CAMSPD_MAX); break;
		case VK_ESCAPE: case VK_RETURN:	DestroyWindow(wnd); break;
		}
		return 0;
	case WM_ACTIVATE:
		if (LOWORD(wParam) == WA_INACTIVE)
			PostMessage(wnd, WM_CLOSE, 0, 0);	// clicked somewhere else
		return 0;
	case WM_CLOSE:
		DestroyWindow(wnd);
		return 0;
	case WM_DESTROY:
		g_camSpeedClosed = GetTickCount();
		break;
	}
	return DefWindowProc(wnd, msg, wParam, lParam);
}

/*
============
DoCamSpeed
============
*/
void DoCamSpeed ()
{
	static HWND popup;
	if (popup && IsWindow(popup))
	{
		DestroyWindow(popup);	// the button again closes it
		popup = NULL;
		return;
	}
	// clicking the button while it's open already closed it on the way here
	if (GetTickCount() - g_camSpeedClosed < 300)
		return;

	static bool registered;
	if (!registered)
	{
		WNDCLASSA wc = {};
		wc.lpfnWndProc = CamSpeed_Proc;
		wc.hInstance = g_qeglobals.d_hInstance;
		wc.hCursor = LoadCursor(NULL, IDC_ARROW);
		wc.lpszClassName = "EqdCamSpeed";
		registered = RegisterClassA(&wc) != 0;
	}

	// open just below the cursor, kept on the monitor
	POINT p;
	GetCursorPos(&p);
	MONITORINFO mi = { sizeof(mi) };
	GetMonitorInfo(MonitorFromPoint(p, MONITOR_DEFAULTTONEAREST), &mi);
	int x = min(max((int)mi.rcWork.left, (int)p.x - CAMSPD_W / 2), (int)mi.rcWork.right - CAMSPD_W);
	int y = min((int)p.y + 14, (int)mi.rcWork.bottom - CAMSPD_H);

	popup = CreateWindowExA(WS_EX_TOOLWINDOW, "EqdCamSpeed", "Camera Speed", WS_POPUP,
		x, y, CAMSPD_W, CAMSPD_H, g_hwndMain, NULL, g_qeglobals.d_hInstance, NULL);
	ShowWindow(popup, SW_SHOW);
	SetFocus(popup);
}
// <---sikk


// sikk---> Default Texture Scale Dialog
/*
=====================================================================

	DEFAULT TEXTURE SCALE

=====================================================================
*/

/*
============
DefaultTexScaleDlgProc
============
*/
INT_PTR CALLBACK DefaultTexScaleDlgProc (
    HWND	hwndDlg,// handle to dialog box
    UINT	uMsg,	// message
    WPARAM	wParam,	// first message parameter
    LPARAM	lParam 	// second message parameter
   )
{
	HWND	h;
	char	sz[8];
	float	fScale;

	INT_PTR themed;
	if (Theme::Dialog(hwndDlg, uMsg, wParam, lParam, themed))
		return themed;

	switch (uMsg)
    {
	case WM_INITDIALOG:
		h = GetDlgItem(hwndDlg, IDC_EDIT_TEXSCALE);
		SetFocus (h);
		sprintf(sz, "%4.2f", g_qeglobals.d_fDefaultTexScale);
		SetDlgItemText(hwndDlg, IDC_EDIT_TEXSCALE, sz);
		return FALSE;

	case WM_COMMAND: 
		switch (LOWORD(wParam)) 
		{ 
		case IDOK:
			GetDlgItemText(hwndDlg, IDC_EDIT_TEXSCALE, sz, 255);
			g_qeglobals.d_fDefaultTexScale = atof(sz);
			EndDialog(hwndDlg, 1);
			break;

		case IDCANCEL:
			EndDialog(hwndDlg, 0);
			break;
		}
		return 0;

// sikk---> Spinners	
	case WM_NOTIFY:
		switch (((LPNMHDR)lParam)->code) 
        {
		case UDN_DELTAPOS:
			if (((LPNMUPDOWN)lParam)->iDelta < 0)
			{
				GetDlgItemText(hwndDlg, IDC_EDIT_TEXSCALE, sz, 255);
				fScale = atof(sz);
				fScale += 0.25f;
				sprintf(sz, "%4.2f", fScale);
				SetDlgItemText(hwndDlg, IDC_EDIT_TEXSCALE, sz);
			}
			else
			{
				GetDlgItemText(hwndDlg, IDC_EDIT_TEXSCALE, sz, 255);
				fScale = atof(sz);
				if (fScale > 0.25f)
					fScale -= 0.25f;
				else
					fScale = 0.25f;
				sprintf(sz, "%4.2f", fScale);
				SetDlgItemText(hwndDlg, IDC_EDIT_TEXSCALE, sz);
			}
			return 0;
		}
		return 0;
// <---sikk	

	default:
		return FALSE;
	}
}

/*
============
DoDefaultTexScale
============
*/
void DoDefaultTexScale ()
{
	DialogBox(g_qeglobals.d_hInstance, MAKEINTRESOURCE(IDD_TEXTURESCALE), g_hwndMain, DefaultTexScaleDlgProc);
}
// <---sikk


// sikk---> Find Key/Value Dialog
/*
=====================================================================

	FIND KEY/VALUE

=====================================================================
*/

/*
============
FindKeyValueDlgProc
============
*/
INT_PTR CALLBACK FindKeyValueDlgProc (
    HWND	hwndDlg,// handle to dialog box
    UINT	uMsg,	// message
    WPARAM	wParam,	// first message parameter
    LPARAM	lParam 	// second message parameter
   )
{
	char	szKey[256];
	char	szValue[256];

	INT_PTR themed;
	if (Theme::Dialog(hwndDlg, uMsg, wParam, lParam, themed))
		return themed;

	switch (uMsg)
    {
	case WM_INITDIALOG:
	{
		HWND	h;
		h = GetDlgItem(hwndDlg, IDC_EDIT_FINDKEY);

		GetDlgItemText(g_wndEntity->w_hwndEntDialog, IDC_E_KEY_FIELD, szKey, 255);
		GetDlgItemText(g_wndEntity->w_hwndEntDialog, IDC_E_VALUE_FIELD, szValue, 255);
		SetDlgItemText(hwndDlg, IDC_EDIT_FINDKEY, szKey);
		SetDlgItemText(hwndDlg, IDC_EDIT_FINDVALUE, szValue);
		SetFocus(h);
		return FALSE;
	}
	case WM_COMMAND: 
		switch (LOWORD(wParam)) 
		{ 
		
		case IDOK:
			GetDlgItemText(hwndDlg, IDC_EDIT_FINDKEY, szKey, 255);
			GetDlgItemText(hwndDlg, IDC_EDIT_FINDVALUE, szValue, 255);
			Selection::MatchingKeyValue(szKey, szValue);

			EndDialog(hwndDlg, 1);
			return TRUE;

		case IDCANCEL:
			EndDialog(hwndDlg, 0);
			return TRUE;
		}	
	}
	return FALSE;
}

/*
============
DoFindKeyValue
============
*/
void DoFindKeyValue ()
{
	DialogBox(g_qeglobals.d_hInstance, MAKEINTRESOURCE(IDD_FINDKEYVALUE), g_hwndMain, FindKeyValueDlgProc);
}
// <---sikk







/*
=====================================================================

	SET KEY/VALUES

=====================================================================
*/


/*
============
SetKeyvalsDlgProc
============
*/
INT_PTR CALLBACK SetKeyvalsDlgProc(
	HWND	hwndDlg,// handle to dialog box
	UINT	uMsg,	// message
	WPARAM	wParam,	// first message parameter
	LPARAM	lParam 	// second message parameter
)
{
	char	szKey[256];
	char	szValue[256];
	char	szStart[4];
	int		prefix;
	HWND	h;

	INT_PTR themed;
	if (Theme::Dialog(hwndDlg, uMsg, wParam, lParam, themed))
		return themed;

	switch (uMsg)
	{
	case WM_INITDIALOG:
		h = GetDlgItem(hwndDlg, IDC_EDIT_SETKVKEY);
		SetFocus(h);
		return FALSE;

	case WM_COMMAND:
		switch (LOWORD(wParam))
		{

		case IDAPPLY:
			GetDlgItemText(hwndDlg, IDC_EDIT_SETKVKEY, szKey, 256);
			GetDlgItemText(hwndDlg, IDC_EDIT_SETKVVALUE, szValue, 256);
			prefix = SendDlgItemMessage(hwndDlg, IDC_CHECK_SETKVINCR, BM_GETCHECK, 0, 0);
			GetDlgItemText(hwndDlg, IDC_EDIT_SETKVSTART, szStart, 4);

			if (prefix)
			{
				if (!szStart[0])
				{
					Theme::Message(hwndDlg, "No starting number or letter specified", "eQuaked: Error", MB_ICONERROR | MB_OK);
					return TRUE;
				}
				Modify::SetKeyValueSeries(szKey, szValue, szStart);
			}
			else
			{
				Modify::SetKeyValue(szKey, szValue);
			}
			return TRUE;

		case IDCLOSE:
			EndDialog(hwndDlg, 0);
			g_hwndSetKeyvalsDlg = NULL;
			return TRUE;

		case IDC_EDIT_SETKVSTART:
		{
			int farts = HIWORD(wParam);
			if (farts == EN_CHANGE)
			{
				GetDlgItemText(hwndDlg, IDC_EDIT_SETKVSTART, szStart, 4);
				if (szStart[0])
					SendDlgItemMessage(hwndDlg, IDC_CHECK_SETKVINCR, BM_SETCHECK, 1, 0);
			}
			return FALSE;
		}
		}
	}
	return FALSE;
}
/*
============
DoSetKeyValues
============
*/
void DoSetKeyValues()
{
	if (g_hwndSetKeyvalsDlg)
	{
		SetFocus(g_hwndSetKeyvalsDlg);
		return;
	}

	g_hwndSetKeyvalsDlg = CreateDialog(g_qeglobals.d_hInstance, MAKEINTRESOURCE(IDD_SETKEYVALUES), g_hwndMain, SetKeyvalsDlgProc);
	ShowWindow(g_hwndSetKeyvalsDlg, SW_SHOW);
}


// =======================================================

INT_PTR CALLBACK ImportOptionsDlgProc(
	HWND	hwndDlg,// handle to dialog box
	UINT	uMsg,	// message
	WPARAM	wParam,	// first message parameter
	LPARAM	lParam 	// second message parameter
)
{
	int out = 0;

	INT_PTR themed;
	if (Theme::Dialog(hwndDlg, uMsg, wParam, lParam, themed))
		return themed;

	switch (uMsg)
	{
	case WM_INITDIALOG:
		EnableWindow(GetDlgItem(hwndDlg, IDC_RADIO_WKM_ADD), 0);
		EnableWindow(GetDlgItem(hwndDlg, IDC_RADIO_WKM_OVERWRITE), 0);
		SendDlgItemMessage(hwndDlg, IDC_RADIO_WKM_ADD, BM_SETCHECK, 1, 0);
		return TRUE;

	case WM_CLOSE:
		EndDialog(hwndDlg, 0);
		return TRUE;

	case WM_COMMAND:
		if (HIWORD(wParam) == BN_CLICKED)
		{
			switch (LOWORD(wParam))
			{
			case IDC_CHECK_WKV:
			{
				bool on = (SendDlgItemMessage(hwndDlg, IDC_CHECK_WKV, BM_GETCHECK, 0, 0) != 0);
				EnableWindow(GetDlgItem(hwndDlg, IDC_RADIO_WKM_ADD), on);
				EnableWindow(GetDlgItem(hwndDlg, IDC_RADIO_WKM_OVERWRITE), on);
				return TRUE;
			}
			case IDOK:
				if (SendDlgItemMessage(hwndDlg, IDC_CHECK_WKV, BM_GETCHECK, 0, 0) != 0) out += 1;
				if (SendDlgItemMessage(hwndDlg, IDC_CHECK_WAD, BM_GETCHECK, 0, 0) != 0) out += 2;
				if (SendDlgItemMessage(hwndDlg, IDC_CHECK_TARGETS, BM_GETCHECK, 0, 0) != 0) out += 4;
				if (SendDlgItemMessage(hwndDlg, IDC_RADIO_WKM_OVERWRITE, BM_GETCHECK, 0, 0) != 0) out += 8;
				EndDialog(hwndDlg, out);
				return TRUE;
			case IDCANCEL:
				EndDialog(hwndDlg, -1);
				return TRUE;
			}
		}
	}
	return FALSE;
}

bool ImportOptionsDialog(CmdImportMap *cmdIM)
{
	int result = DialogBoxParamA(g_qeglobals.d_hInstance, MAKEINTRESOURCE(IDD_IMPORT), g_hwndMain, ImportOptionsDlgProc, 0L);

	if (result < 0)
		return false;

	if (result & 1)
	{
		if (result & 8)
			cmdIM->MergeWorldKeys(CmdImportMap::KVM_OVERWRITE);
		else
			cmdIM->MergeWorldKeys(CmdImportMap::KVM_ADD);
	}
	if (result & 2)
		cmdIM->MergeWads(true);
	if (result & 4)
		cmdIM->AdjustTargets(true);

	return true;
}

