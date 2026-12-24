//==============================
//	win_main.c
//==============================

#include "pre.h"
#include "QuickLight.h"
#include "qe3.h"
#include "ArrayTool.h"
#include "Scatter.h"
#include "BspView.h"
#include "Bridge.h"
#include "Terrain.h"
#include "Curves.h"
#include "SelSets.h"
#include "WndTexture.h"
#include "select.h"
#include "TextureTool.h"
#include "WndMain.h"
#include "ImGuiHost.h"
#include "PerfProfile.h"
#include "UpdateCheck.h"
#include "Theme.h"

// laptops with two GPUs: ask the NVIDIA / AMD drivers to run the editor on the fast GPU, not the integrated one
extern "C" {
	__declspec(dllexport) DWORD NvOptimusEnablement = 1;
	__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}
#include "WndCamera.h"
#include "CameraRenderer.h"
#include "WndConsole.h"
#include "WndSurf.h"
#include "win_dlg.h"
#include "IO.h"
#include "BuildDlg.h"
#include "WndEntity.h"
#include "ExtCmd.h"

std::string g_qeAppName;
std::string g_qePath;

/*
==============
SetWindowRect
=============
*/
void SetWindowRect(HWND hwnd, RECT *rc)
{
	MoveWindow(hwnd, rc->left, rc->top, rc->right - rc->left, rc->bottom - rc->top, TRUE);
}


/*
==============================================================================

	MAIN BUSINESS

==============================================================================
*/



/*
============
Main_WheelNumber

the wheel over a box holding a number steps it, in every window: a box with a spinner
takes one spinner click per notch (so its own steps and Shift/Ctrl apply); a plain one
steps by 1, or 10 with Shift. The entity value box keeps its own steps (grid for height
and lip, 15 for angle, 10 for speed). true if the wheel was used up here
============
*/
struct WheelSpinFind { HWND edit, spin; RECT er; };

static BOOL CALLBACK Main_WheelSpinEnum(HWND w, LPARAM lp)
{
	WheelSpinFind *f = (WheelSpinFind*)lp;
	char cls[32];
	if (!GetClassNameA(w, cls, sizeof(cls)) || _stricmp(cls, UPDOWN_CLASSA) || !IsWindowVisible(w))
		return TRUE;
	if ((HWND)SendMessage(w, UDM_GETBUDDY, 0, 0) == f->edit)
	{
		f->spin = w;
		return FALSE;
	}
	// no buddy set: a spinner sitting just right of the box, level with it
	RECT r;
	GetWindowRect(w, &r);
	if (!f->spin && r.left >= f->er.right - 2 && r.left <= f->er.right + 6 &&
		r.top < f->er.bottom && r.bottom > f->er.top)
		f->spin = w;
	return TRUE;
}

static bool Main_WheelNumber(MSG &msg)
{
	POINT sp = { (short)LOWORD(msg.lParam), (short)HIWORD(msg.lParam) };
	HWND hit = WindowFromPoint(sp);
	DWORD pid = 0;
	if (!hit || !GetWindowThreadProcessId(hit, &pid) || pid != GetCurrentProcessId())
		return false;
	char cls[32];
	if (!GetClassNameA(hit, cls, sizeof(cls)) || _stricmp(cls, "Edit") || !IsWindowEnabled(hit))
		return false;
	if (GetWindowLong(hit, GWL_STYLE) & ES_READONLY)
		return false;

	char text[64];
	GetWindowTextA(hit, text, sizeof(text));
	char *end;
	const double now = strtod(text, &end);
	while (*end == ' ')
		end++;
	if (end == text || *end)
		return false;

	// the entity value box handles the wheel itself (its subclass knows the key)
	if (g_wndEntity && g_wndEntity->wHwnd && IsChild(g_wndEntity->wHwnd, hit))
	{
		msg.hwnd = hit;
		return true;
	}

	static int carry = 0;	// fine-grained wheels send less than a notch at a time
	carry += GET_WHEEL_DELTA_WPARAM(msg.wParam);
	const int notches = carry / WHEEL_DELTA;
	carry -= notches * WHEEL_DELTA;
	msg.message = WM_NULL;
	if (!notches)
		return true;

	HWND parent = GetParent(hit);
	WheelSpinFind f = { hit, NULL };
	GetWindowRect(hit, &f.er);
	if (parent)
		EnumChildWindows(parent, Main_WheelSpinEnum, (LPARAM)&f);

	if (f.spin && GetParent(f.spin) == parent)
	{
		// as if its arrow was clicked: the default range runs high to low, so up is -1 there
		int lo = 0, hi = 0;
		SendMessage(f.spin, UDM_GETRANGE32, (WPARAM)&lo, (LPARAM)&hi);
		const int up = lo > hi ? -1 : 1;
		for (int i = 0; i < abs(notches); i++)
		{
			NMUPDOWN nm = {};
			nm.hdr.hwndFrom = f.spin;
			nm.hdr.idFrom = GetDlgCtrlID(f.spin);
			nm.hdr.code = UDN_DELTAPOS;
			nm.iPos = (int)SendMessage(f.spin, UDM_GETPOS32, 0, 0);
			nm.iDelta = notches > 0 ? up : -up;
			if (!SendMessage(parent, WM_NOTIFY, nm.hdr.idFrom, (LPARAM)&nm) &&
				(GetWindowLong(f.spin, GWL_STYLE) & UDS_SETBUDDYINT))
			{	// nobody stopped it: the spinner moves and writes its buddy, as a click would
				SendMessage(f.spin, UDM_SETPOS32, 0, nm.iPos + nm.iDelta);
				SendMessage(parent, (GetWindowLong(f.spin, GWL_STYLE) & UDS_HORZ) ? WM_HSCROLL : WM_VSCROLL,
					MAKEWPARAM(SB_THUMBPOSITION, nm.iPos + nm.iDelta), (LPARAM)f.spin);
			}
		}
		return true;
	}

	// a plain box: change the text (EN_CHANGE), with focus so a box that applies when
	// left still applies
	if (GetFocus() != hit)
		SetFocus(hit);
	const double step = GetKeyState(VK_SHIFT) < 0 ? 10 : 1;
	snprintf(text, sizeof(text), "%g", now + notches * step);
	SetWindowTextA(hit, text);
	SendMessage(hit, EM_SETSEL, 0, -1);
	return true;
}

/*
============
Main_HandleMWheel
============
*/
void Main_HandleMWheel(MSG &msg)
{
	if (msg.message != WM_MOUSEWHEEL) return;
	if (Main_WheelNumber(msg)) return;

	POINT p;
	p.x = (short)LOWORD(msg.lParam);
	p.y = (short)HIWORD(msg.lParam);

	// the Terrain panel's height map zooms itself
	if (Terrain::WheelTarget(p, msg.hwnd))
		return;

	// an ImGui panel under the mouse (Entity, Surface, texture search...) takes the wheel itself, so its
	// number fields step and its lists scroll. docked, its frame is the main window's child and would get it
	if (HWND real = WindowFromPoint(p))
		for (Window *w : Window::windex)
			if (w->wHwnd == real && dynamic_cast<ImGuiHost*>(w) && !dynamic_cast<ImGuiShell*>(w))
			{
				msg.hwnd = real;	// screen coordinates, as Windows sends it
				return;
			}

	msg.hwnd = WndMain_WindowForPoint(p);
	// mouse message coords are client-area relative, except for the mousewheel which
	// is screen-relative, just to make win32 programming a fun adventure
	ScreenToClient(msg.hwnd, &p);
//#define LOWORD(l)		((WORD)(((DWORD_PTR)(l)) & 0xffff))
//#define HIWORD(l)		((WORD)((((DWORD_PTR)(l)) >> 16) & 0xffff))
	p.x = p.x & 0xffff;
	p.y = (p.y & 0xffff) << 16;
	msg.lParam = p.x + p.y;
}

/*
==================
Main_MigrateOldFiles

settings files from before the SlipgateEd rename are copied once to their new names,
next to the exe and in the working folder. The old files are left where they are.
==================
*/
static void Main_MigrateOldFiles()
{
	static const char *names[][2] = {
		{ "eqd.cfg", "sge.cfg" }, { "eqd_debug.cfg", "sge_debug.cfg" },
		{ "equaked_build.ini", "sge_build.ini" }, { "eqd_maps.cfg", "sge_maps.cfg" },
		{ "eqd_imgui_style.ini", "sge_imgui_style.ini" },
	};
	char exe[MAX_PATH];
	GetModuleFileNameA(NULL, exe, MAX_PATH);
	std::string exeDir(exe);
	exeDir = exeDir.substr(0, exeDir.find_last_of('\\'));
	for (const std::string &dir : { g_qePath, exeDir })
		for (auto &n : names)
			CopyFileA((dir + "\\" + n[0]).c_str(), (dir + "\\" + n[1]).c_str(), TRUE);	// TRUE: never overwrite a new file
}

/*
==================
Main_Init
==================
*/
void Main_Init()
{
	time_t	lTime;

#ifndef _DEBUG
	try
	{
#endif
		Main_MigrateOldFiles();
		g_qeconfig.Load();	// first: Log::Init reads the LogConsole setting
		g_cfgUI.EnhancedLighting = 0;	// Live Lighting always starts off (a weak GPU can freeze on it): F5 or Prefs turns it on for the session
		Log::Init();
		time(&lTime);
		Log::Print(_S("%s\nSession Started: %s\n")<< g_qeAppName<< ctime(&lTime));
		Log::Print(_S("Running in %s\n")<< g_qePath);
		Theme::uiFontSize = 14;	// fixed: panels and dialogs are laid out for it (no longer a preference)
		ImGuiHost::ThemeFromStyle();	// Win32 colors from the ImGui style, before any window exists

		WndMain_Create();

		GLenum glewerr = glewInit();
		if (glewerr != GLEW_OK)
			Error(_S("GLEW init failed! %s") << *glewGetErrorString(glewerr));

		// the panels (ImGui) and the 3D view need OpenGL 3.0. Without a real graphics driver Windows falls back
		// to "GDI Generic" (OpenGL 1.1): the views then stay blank and the editor hangs. Say so instead
		if (!GLEW_VERSION_3_0)
		{
			const char *rend = (const char*)glGetString(GL_RENDERER), *ver = (const char*)glGetString(GL_VERSION);
			std::string msg = std::string("SlipgateEd needs OpenGL 3.0 or newer, but this PC gives it:\n\n")
				+ (rend ? rend : "?") + "\nOpenGL " + (ver ? ver : "?")
				+ "\n\nInstall or update the graphics card driver from NVIDIA, AMD or Intel. On a laptop with two GPUs, "
				"set SlipgateEd.exe to use the high-performance GPU. Remote Desktop and some virtual machines cannot run it.";
			Log::Error(msg.c_str());
			WndSplash_Destroy();
			Theme::Message(g_hwndMain, msg.c_str(), "SlipgateEd: OpenGL too old", MB_OK | MB_ICONWARNING);
		}

		Perf::FirstRun((const char*)glGetString(GL_RENDERER), (const char*)glGetString(GL_VENDOR));	// first run: Low/Medium/High from the GPU
		CameraRenderer_CheckRenderer((const char*)glGetString(GL_RENDERER));	// software OpenGL: Enhanced 3D Lighting off
		QE_Init();
		UpdateCheck::Startup();	// background version check (Help > Check at Startup)
		Sys_DeltaTime();
		WndMain_UpdateWindows(W_SCENE | W_TEXTURE);	// everything draws once with the loaded colours, as after Apply
		WndMain_ForceUpdateWindows(W_SCENE | W_TEXTURE);
#ifndef _DEBUG
	}
	catch (std::exception &ex)
	{
		Terminate(ex.what());
	}
#endif
}

/*
==================
Main_Loop
==================
*/
void Main_Loop()
{
	MSG		msg;
	HACCEL	accelerators;
	bool	haveQuit = false;

	Log::Print("Entering message loop...\n");

	accelerators = LoadAccelerators(g_qeglobals.d_hInstance, MAKEINTRESOURCE(IDR_ACCELERATOR1));
	if (!accelerators)
		Error("LoadAccelerators: Failed.");

	while (!haveQuit)
	{
		Sys_EndWait();	// remove wait cursor if active

#ifndef _DEBUG
		try {
#endif
			Sys_DeltaTime();
			QuickLight::Poll();
			{	// WM_TIMER is starved while the views keep repainting: check the autosave here too
				static DWORD s_autoTick = 0;
				if (GetTickCount() - s_autoTick > 1000) { s_autoTick = GetTickCount(); QE_CheckAutoSave(); }
			}
			while (PeekMessage(&msg, NULL, 0, 0, PM_REMOVE))
			{
				Main_HandleMWheel(msg);

				// lunaran - send keys to dialogs first before trying accelerators, so we can tab through
				// the surface dialog and such
				if (!Build::Message(&msg) &&
					!ArrayTool::Message(&msg) &&
					!Scatter::Message(&msg) &&
					!BspView::Message(&msg) &&
					!Bridge::Message(&msg) &&
					!Terrain::Message(&msg) &&
					!Curves::Message(&msg) &&
					!IsDialogMessage(g_hwndSurfaceDlg, &msg) &&
					!IsDialogMessage(g_texTool->hwndReplaceDlg, &msg) &&
					!IsDialogMessage(g_hwndSetKeyvalsDlg, &msg)
					)
				{
					// sikk - We don't want QE3 to handle accelerator shortcuts when editing text in the Entity & Console Windows
					bool searching = (g_wndTexture && msg.hwnd == g_wndTexture->w_hwndSearch)
						|| (g_wndEntity && msg.hwnd == g_wndEntity->w_hwndFilter)
						|| (g_hwndTexPick && (msg.hwnd == g_hwndTexPick || IsChild(g_hwndTexPick, msg.hwnd)))
						|| SelSets::Typing(msg.hwnd)	// naming a selection set
						|| ImGuiHost::FocusedWantsTyping();	// typing in an ImGui panel
					if (searching && msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE)
						SetWindowText(msg.hwnd, "");
					if (searching || !(TranslateAccelerator(g_hwndMain, accelerators, &msg) || Ext::Translate(g_hwndMain, &msg, accelerators)))
					{
						try {
							TranslateMessage(&msg);
							DispatchMessage(&msg);
						}
						catch (qe3_exception)
						{
							//ReportError(ex);
						}
					}
				}

				if (msg.message == WM_QUIT)
					haveQuit = true;
			}

			// lunaran - all consequences of selection alteration put in one place for consistent behavior
			Selection::HandleChange();
			// some consequences of texture library changes are also best kept out of the loop
			Textures::HandleChange();
			Textures::SyncMapWads();	// after commands: wads gained or lost a use

			if (Log::CheckWarningOrError())
			{
				WndMain_SetInspectorMode(W_CONSOLE);
				WndMain_Status("There were problems: see console for details", 1);
			}

			//Sys_CheckBspProcess();

			// run time dependent behavior
			SendMessage(g_hwndCamera, WM_REALTIME, 0, 0);

			// Debug builds (or QE_SHOW_FPS 1): keep the camera redrawing while eQuakEd is the active app, so the
			// fps readout gives a real figure standing still (one frame per pass, input first)
			bool fpsLive = false;
#if QE_SHOW_FPS
			{
				DWORD pid = 0;
				GetWindowThreadProcessId(GetForegroundWindow(), &pid);
				fpsLive = pid == GetCurrentProcessId() && g_hwndCamera && IsWindowVisible(g_hwndCamera) && !IsIconic(g_hwndMain);
				if (fpsLive)
					InvalidateRect(g_hwndCamera, NULL, FALSE);
			}
#endif

			// update any windows now
			WndMain_ForceUpdateWindows();

			// if not driving in the camera view, block. Not while a view still has a redraw pending: WaitMessage
			// doesn't wake for a repaint asked for after the queue was read, so a view that asks for another frame
			// (the Enhanced lighting works the map out a slice per frame) was left half done until the mouse moved
			const bool paintPending = HIWORD(GetQueueStatus(QS_PAINT)) != 0;
			if (!Tool::HotTool() && !haveQuit && !fpsLive && !paintPending)
				WaitMessage();
#ifndef _DEBUG
		}
		catch (std::exception &ex)
		{
			// TODO: none of this ever happens if windows decides to snag the exception first
			CrashSave(ex.what());
		}
#endif
	}
}

BOOL Main_Exec()
{
#ifndef _DEBUG
	__try {
#endif
		Main_Loop();
#ifndef _DEBUG
	}
	__except (CrashSave(SEHExceptionString(GetExceptionCode()))) {
		return FALSE;
	}
#endif
	return TRUE;
}

/*
==================
WinMain
==================
*/
int WINAPI WinMain (
	HINSTANCE hInstance, 
	HINSTANCE hPrevInstance,
	LPSTR lpCmdLine, 
	int nCmdShow
	)
{
	g_qeglobals.d_hInstance = hInstance;

	WndSplash_Create();

	InitCommonControls ();

	g_qePath = IO::GetAppPath();

	if (lpCmdLine && strlen(lpCmdLine))
	{
		Log::Print(_S("Command line: %s\n")<< lpCmdLine);
		ParseCommandLine(lpCmdLine);
	}

	// lunaran: can't mix win32 exceptions with c++ exceptions in the same function without
	// compiler flags we don't want to add, so Init and Loop are separated out to allow 
	// catching access violations and stuff at this level only, to try and save work to 
	// disk before finally crashing out
	Main_Init();
	WndSplash_Destroy();

	return Main_Exec();
}
