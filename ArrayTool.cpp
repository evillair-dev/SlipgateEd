//==============================
//	ArrayTool.cpp
//==============================

#include "pre.h"
#include "qe3.h"
#include "map.h"
#include "select.h"
#include "CmdClone.h"
#include "Command.h"
#include "Groups.h"
#include "Theme.h"
#include "Window.h"
#include "ArrayTool.h"
#include <commctrl.h>

bool ArrayTool::active = false;
int ArrayTool::count = 2;
vec3 ArrayTool::offset(0, -32, 16);	// a first stair; later runs start from the last values

namespace
{
	const int MAX_COPIES = 256;
	enum { ID_COUNT = 4201, ID_X, ID_Y, ID_Z, ID_GROUP, ID_SPIN = 4220 };	// ID_SPIN + n steps the field n

	HWND g_dlg = NULL;
	bool loading = false;

	void ReadFields(HWND dlg)
	{
		char buf[64];
		GetDlgItemTextA(dlg, ID_COUNT, buf, sizeof(buf));
		ArrayTool::count = std::max(1, std::min(MAX_COPIES, atoi(buf)));
		const int ids[3] = { ID_X, ID_Y, ID_Z };
		for (int i = 0; i < 3; i++)
		{
			GetDlgItemTextA(dlg, ids[i], buf, sizeof(buf));
			ArrayTool::offset[i] = (float)atof(buf);
		}
	}

	// one step of a field: 1 for the count, the grid size for the offsets
	void StepField(HWND dlg, int n, int dir)
	{
		char buf[64];
		GetDlgItemTextA(dlg, ID_COUNT + n, buf, sizeof(buf));
		double v = atof(buf) + dir * (n == 0 ? 1.0 : (double)std::max(1, g_qeglobals.d_nGridSize));
		if (n == 0)
			v = std::max(1.0, std::min((double)MAX_COPIES, v));
		snprintf(buf, sizeof(buf), "%g", v);
		SetDlgItemTextA(dlg, ID_COUNT + n, buf);	// the change message updates the ghosts
	}

	void Build(HWND dlg)
	{
		ReadFields(dlg);
		if (Selection::g_selMode != sel_brush || !Selection::HasBrushes() || ArrayTool::offset == vec3(0))
		{
			MessageBeep(MB_ICONEXCLAMATION);	// nothing selected, or every copy would sit on the original
			return;
		}
		const bool group = SendDlgItemMessage(dlg, ID_GROUP, BM_GETCHECK, 0, 0) == BST_CHECKED;
		CmdClone *cmd = new CmdClone(&g_brSelectedBrushes, ArrayTool::offset, ArrayTool::count);
		g_cmdQueue.Complete(cmd);	// the originals and the copies end up selected
		if (group)
			Groups::GroupSelected(false);
		ArrayTool::Close();
	}

	// Enter builds, Esc closes, from any of the number fields
	LRESULT CALLBACK FieldProc(HWND wnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR, DWORD_PTR)
	{
		if (msg == WM_KEYDOWN && (wParam == VK_RETURN || wParam == VK_ESCAPE))
		{
			PostMessage(GetParent(wnd), WM_COMMAND, wParam == VK_RETURN ? IDOK : IDCANCEL, 0);
			return 0;
		}
		if (msg == WM_CHAR && (wParam == VK_RETURN || wParam == VK_ESCAPE))
			return 0;
		if (msg == WM_MOUSEWHEEL)
		{
			StepField(GetParent(wnd), GetDlgCtrlID(wnd) - ID_COUNT, (short)HIWORD(wParam) > 0 ? 1 : -1);
			return 0;
		}
		return DefSubclassProc(wnd, msg, wParam, lParam);
	}

	INT_PTR CALLBACK ArrayProc(HWND dlg, UINT msg, WPARAM wParam, LPARAM lParam)
	{
		const int pad = 16, rowH = 28, rowGap = 8, labelW = 70, fieldW = 90, btnW = 88, btnH = 28, btnGap = 8, footerH = btnH + 24, clientW = 256;

		switch (msg)
		{
		case WM_INITDIALOG:
		{
			SetWindowTextA(dlg, "Array");
			const int rows = 5;
			int clientH = pad + rows * (rowH + rowGap) + footerH - rowGap + 4;
			RECT wr = { 0, 0, clientW, clientH };
			AdjustWindowRectEx(&wr, GetWindowLong(dlg, GWL_STYLE), FALSE, GetWindowLong(dlg, GWL_EXSTYLE));
			int w = wr.right - wr.left, h = wr.bottom - wr.top;
			RECT around;
			GetWindowRect(g_hwndMain, &around);
			SetWindowPos(dlg, HWND_TOP, (around.left + around.right - w) / 2, (around.top + around.bottom - h) / 2, w, h, SWP_NOACTIVATE);	// centered over the main window

			HINSTANCE inst = GetModuleHandle(NULL);
			const char *labels[4] = { "Count", "Offset X", "Offset Y", "Offset Z" };
			const int ids[4] = { ID_COUNT, ID_X, ID_Y, ID_Z };
			char val[32];
			for (int i = 0; i < 4; i++)
			{
				int y = pad + i * (rowH + rowGap);
				HWND l = CreateWindowExA(0, "STATIC", labels[i], WS_CHILD | WS_VISIBLE | SS_CENTERIMAGE, pad, y, labelW, rowH, dlg, (HMENU)(INT_PTR)-1, inst, NULL);
				float v = i == 0 ? (float)ArrayTool::count : ArrayTool::offset[i - 1];
				snprintf(val, sizeof(val), "%g", v);
				HWND f = CreateWindowExA(0, "EDIT", val, WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL | WS_BORDER,
					pad + labelW, y, fieldW, rowH, dlg, (HMENU)(INT_PTR)ids[i], inst, NULL);
				SendMessage(f, EM_SETLIMITTEXT, 12, 0);
				HWND sp = CreateWindowExA(0, UPDOWN_CLASSA, "", WS_CHILD | WS_VISIBLE | UDS_ARROWKEYS | UDS_NOTHOUSANDS,
					pad + labelW + fieldW + 2, y, 20, rowH, dlg, (HMENU)(INT_PTR)(ID_SPIN + i), inst, NULL);
				SendMessage(sp, UDM_SETBUDDY, (WPARAM)f, 0);
				SendMessage(sp, UDM_SETRANGE32, -1000000, 1000000);
				SetWindowSubclass(f, FieldProc, 1, 0);
				SendMessage(l, WM_SETFONT, (WPARAM)Theme::UIFont(), FALSE);
				SendMessage(f, WM_SETFONT, (WPARAM)Theme::UIFont(), FALSE);
			}
			int y = pad + 4 * (rowH + rowGap);
			HWND g = CreateWindowExA(0, "BUTTON", "Group the result", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
				pad, y, clientW - 2 * pad, rowH, dlg, (HMENU)(INT_PTR)ID_GROUP, inst, NULL);
			SendMessage(g, WM_SETFONT, (WPARAM)Theme::UIFont(), FALSE);

			int bx = clientW - pad - 2 * btnW - btnGap, by = clientH - footerH + (footerH - btnH) / 2;
			HWND ok = CreateWindowExA(0, "BUTTON", "Build", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
				bx, by, btnW, btnH, dlg, (HMENU)(INT_PTR)IDOK, inst, NULL);
			HWND cancel = CreateWindowExA(0, "BUTTON", "Cancel", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
				bx + btnW + btnGap, by, btnW, btnH, dlg, (HMENU)(INT_PTR)IDCANCEL, inst, NULL);
			SendMessage(ok, WM_SETFONT, (WPARAM)Theme::UIFont(), FALSE);
			SendMessage(cancel, WM_SETFONT, (WPARAM)Theme::UIFont(), FALSE);
			Theme::DarkDialog(dlg);
			Window::DarkTitleBar(dlg);
			return TRUE;
		}
		case WM_PAINT:
		{
			PAINTSTRUCT ps;
			HDC dc = BeginPaint(dlg, &ps);
			RECT r, footer;
			GetClientRect(dlg, &r);
			footer = r;
			footer.top = r.bottom - footerH;
			Theme::Fill(dc, footer, Theme::Panel);	// no darker band under the buttons: like the ImGui panels
			EndPaint(dlg, &ps);
			return TRUE;
		}
		case WM_COMMAND:
			if (HIWORD(wParam) == EN_CHANGE)
			{	// ghosts follow the numbers as they are typed
				if (!loading)
				{
					ReadFields(dlg);
					WndMain_UpdateWindows(W_SCENE);
				}
				return TRUE;
			}
			if (HIWORD(wParam) != BN_CLICKED)
				break;
			if (LOWORD(wParam) == IDOK)
			{
				Build(dlg);
				return TRUE;
			}
			if (LOWORD(wParam) == IDCANCEL)
			{
				ArrayTool::Close();
				return TRUE;
			}
			return TRUE;
		case WM_NOTIFY:
		{
			NMHDR *nm = (NMHDR*)lParam;
			if (nm->code == UDN_DELTAPOS && nm->idFrom >= ID_SPIN && nm->idFrom < ID_SPIN + 4)
			{	// iDelta > 0 is the up arrow (the range here runs low to high)
				StepField(dlg, (int)nm->idFrom - ID_SPIN, ((NMUPDOWN*)lParam)->iDelta > 0 ? 1 : -1);
				SetWindowLongPtr(dlg, DWLP_MSGRESULT, TRUE);	// the field holds the value, not the spinner
				return TRUE;
			}
			break;
		}
		case WM_CLOSE:
			ArrayTool::Close();
			return TRUE;
		}
		INT_PTR result = 0;
		if (Theme::DialogMessage(dlg, msg, wParam, lParam, result))
			return result;
		return FALSE;
	}
}

void ArrayTool::Open()
{
	if (g_dlg)
	{
		SetForegroundWindow(g_dlg);
		return;
	}
	struct alignas(4) { DLGTEMPLATE t; WORD menu, cls, title, pad; } tpl = {};
	tpl.t.style = WS_POPUP | WS_CAPTION | WS_CLIPCHILDREN | WS_SYSMENU | WS_VISIBLE | DS_SETFOREGROUND;
	loading = true;
	g_dlg = CreateDialogIndirectParamA(GetModuleHandle(NULL), &tpl.t, g_hwndMain, ArrayProc, 0);
	loading = false;
	active = g_dlg != NULL;
	if (g_dlg)
	{
		SetFocus(GetDlgItem(g_dlg, ID_X));
		WndMain_UpdateWindows(W_SCENE);
	}
}

bool ArrayTool::Message(MSG *msg)
{
	return g_dlg && IsDialogMessage(g_dlg, msg);
}

void ArrayTool::Close()
{
	active = false;
	if (g_dlg)
	{
		HWND d = g_dlg;
		g_dlg = NULL;
		DestroyWindow(d);
	}
	WndMain_UpdateWindows(W_SCENE);
}
