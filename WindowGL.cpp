//==============================
//	WindowGL.cpp
//==============================

#include "pre.h"
#include "qe3.h"
#include "WindowGL.h"
#include "Renderer.h"
#include "View.h"

// WGL_ARB_pixel_format / WGL_ARB_multisample, spelled out so no wglext header is needed
#define EQ_WGL_DRAW_TO_WINDOW_ARB		0x2001
#define EQ_WGL_ACCELERATION_ARB			0x2003
#define EQ_WGL_SUPPORT_OPENGL_ARB		0x2010
#define EQ_WGL_DOUBLE_BUFFER_ARB		0x2011
#define EQ_WGL_PIXEL_TYPE_ARB			0x2013
#define EQ_WGL_COLOR_BITS_ARB			0x2014
#define EQ_WGL_DEPTH_BITS_ARB			0x2022
#define EQ_WGL_FULL_ACCELERATION_ARB	0x2027
#define EQ_WGL_TYPE_RGBA_ARB			0x202B
#define EQ_WGL_SAMPLE_BUFFERS_ARB		0x2041
#define EQ_WGL_SAMPLES_ARB				0x2042
typedef BOOL (WINAPI *eqChoosePixelFormatARB_t)(HDC, const int *, const FLOAT *, UINT, int *, UINT *);

static int s_samples = -1;	// decided once, at the first GL window: changes need a restart

int		WindowGL::nFontList = -1;
HDC		WindowGL::wBaseHDC = 0;
HGLRC	WindowGL::wBaseHGLRC = 0;

WindowGL::WindowGL() : wHDC(nullptr), wHGLRC(nullptr), r(nullptr)
{
}

WindowGL::~WindowGL()
{
}


/*
==================
WindowGL::MakeFont

TODO: this is a horrible way to draw text now
==================
*/
void WindowGL::MakeFont()
{
	HFONT	hfont;

	// create GL font
	// Tahoma is hinted to stay clean without smoothing, which these bitmap lists can't do
	hfont = CreateFont(-11, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
		OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, NONANTIALIASED_QUALITY, DEFAULT_PITCH, "Tahoma");

	if (!hfont)
		Error("Could not create font.");

	SelectObject(WindowGL::wBaseHDC, hfont);

	if ((nFontList = glGenLists(256)) == 0)
		Error("Could not create font dlists.");

	// create the bitmap display lists
	// we're making images of glyphs 0 thru 255
	if (!wglUseFontBitmaps(WindowGL::wBaseHDC, 0, 256, nFontList))
		Error("WCam_WndProc: wglUseFontBitmaps failed.");
}

/*
==================
WindowGL::SetFormat

the multisampled formats can only be asked for through an extension, which needs a
context to load: a throwaway window and context are made once to get at it
==================
*/
static eqChoosePixelFormatARB_t WindowGL_LoadChooser()
{
	static bool tried = false;
	static eqChoosePixelFormatARB_t chooser = nullptr;
	if (tried)
		return chooser;
	tried = true;

	WNDCLASSA wc = {};
	wc.lpfnWndProc = DefWindowProcA;
	wc.hInstance = GetModuleHandle(NULL);
	wc.lpszClassName = "eqGLProbe";
	RegisterClassA(&wc);
	HWND wnd = CreateWindowA("eqGLProbe", "", WS_POPUP, 0, 0, 8, 8, NULL, NULL, wc.hInstance, NULL);
	if (!wnd)
		return nullptr;
	HDC dc = GetDC(wnd);
	PIXELFORMATDESCRIPTOR pfd = { sizeof(pfd), 1, PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER,
		PFD_TYPE_RGBA, 24, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 24, 0, 0, PFD_MAIN_PLANE, 0, 0, 0, 0 };
	int fmt = ChoosePixelFormat(dc, &pfd);
	if (fmt && SetPixelFormat(dc, fmt, &pfd))
	{
		HGLRC rc = wglCreateContext(dc);
		if (rc)
		{
			HDC prevDC = wglGetCurrentDC();
			HGLRC prevRC = wglGetCurrentContext();
			if (wglMakeCurrent(dc, rc))
				chooser = (eqChoosePixelFormatARB_t)wglGetProcAddress("wglChoosePixelFormatARB");
			wglMakeCurrent(prevDC, prevRC);
			wglDeleteContext(rc);
		}
	}
	ReleaseDC(wnd, dc);
	DestroyWindow(wnd);
	return chooser;
}

int WindowGL::Samples() { return s_samples > 0 ? s_samples : 0; }

bool WindowGL::SetFormat(HDC hDC)
{
	if (s_samples < 0)
	{
		int want = g_cfgUI.Antialiasing;
		s_samples = (want == 2 || want == 4 || want == 8) ? want : 0;
	}

	PIXELFORMATDESCRIPTOR pfd = { sizeof(pfd), 1, PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER,
		PFD_TYPE_RGBA, 24, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 32, 0, 0, PFD_MAIN_PLANE, 0, 0, 0, 0 };
	int fmt = 0;

	if (s_samples > 0)
	{
		eqChoosePixelFormatARB_t choose = WindowGL_LoadChooser();
		// ask for the samples wanted, then fewer, so a card that can't do 8x still gets 4x
		for (int samples = s_samples; choose && samples >= 2 && !fmt; samples /= 2)
		{
			const int attribs[] = {
				EQ_WGL_DRAW_TO_WINDOW_ARB, 1, EQ_WGL_SUPPORT_OPENGL_ARB, 1, EQ_WGL_DOUBLE_BUFFER_ARB, 1,
				EQ_WGL_ACCELERATION_ARB, EQ_WGL_FULL_ACCELERATION_ARB, EQ_WGL_PIXEL_TYPE_ARB, EQ_WGL_TYPE_RGBA_ARB,
				EQ_WGL_COLOR_BITS_ARB, 24, EQ_WGL_DEPTH_BITS_ARB, 24,
				EQ_WGL_SAMPLE_BUFFERS_ARB, 1, EQ_WGL_SAMPLES_ARB, samples, 0 };
			int found = 0;
			UINT count = 0;
			if (choose(hDC, attribs, NULL, 1, &found, &count) && count > 0 && found > 0)
			{
				fmt = found;
				s_samples = samples;
			}
		}
		if (!fmt)
			s_samples = 0;	// none to be had: plain windows, and every later one matches
		else
			DescribePixelFormat(hDC, fmt, sizeof(pfd), &pfd);
	}

	if (!fmt)
		fmt = ChoosePixelFormat(hDC, &pfd);
	if (!fmt)
		return false;
	return SetPixelFormat(hDC, fmt, &pfd) != FALSE;
}

/*
==================
WindowGL::SetupPixelFormat
==================
*/
int WindowGL::SetupPixelFormat(HDC hDC, bool zbuffer)
{
	if (SetFormat(hDC))
		return 1;

	static PIXELFORMATDESCRIPTOR pfd =
	{
		sizeof(PIXELFORMATDESCRIPTOR),	// size of this pfd
		1,								// version number
		PFD_DRAW_TO_WINDOW |			// support window
		PFD_SUPPORT_OPENGL |			// support OpenGL
		PFD_DOUBLEBUFFER,				// double buffered
		PFD_TYPE_RGBA,					// RGBA type
		24,								// 24-bit color depth
		0, 0, 0, 0, 0, 0,				// color bits ignored
		0,								// no alpha buffer
		0,								// shift bit ignored
		0,								// no accumulation buffer
		0, 0, 0, 0,						// accum bits ignored
		32,							    // depth bits
		0,								// no stencil buffer
		0,								// no auxiliary buffer
		PFD_MAIN_PLANE,					// main layer
		0,								// reserved
		0, 0, 0							// layer masks ignored
	};
	int pixelformat = 0;

	zbuffer = true;	// ?
	if (!zbuffer)
		pfd.cDepthBits = 0;

	if ((pixelformat = ChoosePixelFormat(hDC, &pfd)) == 0)
	{
		Error(_S("ChoosePixelFormat: Failed (error %d)") << (int)GetLastError());
	}

	if (!SetPixelFormat(hDC, pixelformat, &pfd))
		Error("SetPixelFormat: Failed");

	return pixelformat;
}

/*
==================
WindowGL::OnCreate
==================
*/
int WindowGL::OnCreate()
{
	wHDC = GetDC(wHwnd);

	SetupPixelFormat(wHDC, false);

	if ((wHGLRC = wglCreateContext(wHDC)) == 0)
		Error("wglCreateContext failed.");

	if (!wglMakeCurrent(wHDC, wHGLRC))
		Error("wglMakeCurrent failed.");

	// treat first created drawing context as base for sharing font display list
	if (!WindowGL::wBaseHDC || !WindowGL::wBaseHGLRC)
	{
		WindowGL::wBaseHDC = wHDC;
		WindowGL::wBaseHGLRC = wHGLRC;

		MakeFont();
		Textures::SetTextureMode(g_cfgUI.TextureMode);

		// report OpenGL information
		Log::Print(_S("GL_VENDOR: %s\n") << (const char*)glGetString(GL_VENDOR));
		Log::Print(_S("GL_RENDERER: %s\n") << (const char*)glGetString(GL_RENDERER));
		Log::Print(_S("GL_VERSION: %s\n") << (const char*)glGetString(GL_VERSION));
		if (Samples())
			Log::Print(_S("Antialiasing: %ix\n") << Samples());
		else if (g_cfgUI.Antialiasing > 0)
			Log::Print("Antialiasing: not available, using plain windows\n");
#ifdef _DEBUG
		Log::Print(_S("GL_EXTENSIONS: %s\n") << (const char*)glGetString(GL_EXTENSIONS));
#endif

		//glPolygonStipple((GLubyte *)s_stipple);
		glLineStipple(3, 0xaaaa);
	}
	else if (!wglShareLists(WindowGL::wBaseHGLRC, wHGLRC))
		Error("wglShareLists failed.");

	return 0;
}

/*
==================
WindowGL::OnDestroy
==================
*/
int WindowGL::OnDestroy()
{
	wglMakeCurrent(NULL, NULL);
	wglDeleteContext(wHGLRC);
	ReleaseDC(wHwnd, wHDC);
	return 0;
}

/*
==================
WindowGL::OnPaint
==================
*/
int WindowGL::OnPaint()
{
	if (!wHDC || !wHGLRC)
		Error("WindowGL not initialized properly\n");
	if (!wglMakeCurrent(wHDC, wHGLRC))
		Error("wglMakeCurrent: Failed.");
	PAINTSTRUCT	ps;
	if (!BeginPaint(wHwnd, &ps))
		return 1;

	// don't wait for vsync: several views swapping in turn would each wait a frame
	typedef BOOL (WINAPI *swapInterval_t)(int);
	static swapInterval_t swapInterval = (swapInterval_t)wglGetProcAddress("wglSwapIntervalEXT");
	if (swapInterval)
		swapInterval(0);

	// the glyph lists are shared, but the list base is per context
	glListBase(nFontList);

	QE_CheckOpenGLForErrors();
	Render();
	QE_CheckOpenGLForErrors();

	EndPaint(wHwnd, &ps);
	SwapBuffers(wHDC);
	return 0;
}

/*
==================
WindowGL::Render
==================
*/
void WindowGL::Render()
{
	r->Draw();
}
