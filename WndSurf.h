//==============================
//	WndSurf.h
//==============================

#ifndef __WND_SURFACE_H__
#define __WND_SURFACE_H__

extern HWND g_hwndSurfaceDlg;

void WndSurf_UpdateUI();
void WndSurf_Close();
void WndSurf_Create();
int  WndSurf_Height();		// client height the controls need
int  WndSurf_Width();		// the controls' width, the smallest it gets
int  WndSurf_MinHeight();	// smallest UV view plus all the controls
void WndSurf_Dock();		// put it inside the main window, hidden
void WndSurf_Undock();

#endif