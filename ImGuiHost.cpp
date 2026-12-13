//==============================
//	ImGuiHost.cpp
//==============================

#include "pre.h"
#include "qe3.h"
#include "Theme.h"
#include "ImGuiHost.h"
#include "WndMain.h"
#include "imgui/imgui.h"
#include "imgui/imgui_internal.h"	// ShadeVertsLinearColorGradientKeepAlpha
#include "imgui/imgui_impl_win32.h"
#include "imgui/imgui_impl_opengl3.h"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

static std::vector<ImGuiHost*> s_hosts;

static ImVec4 Col(COLORREF c, float a = 1.0f)
{
	return ImVec4(GetRValue(c) / 255.0f, GetGValue(c) / 255.0f, GetBValue(c) / 255.0f, a);
}

ImGuiHost::ImGuiHost()
{
	s_hosts.push_back(this);
}

ImGuiHost::~ImGuiHost()
{
	s_hosts.erase(std::remove(s_hosts.begin(), s_hosts.end(), this), s_hosts.end());
}

/*
==================
ImGuiHost::OnCreate
==================
*/
int ImGuiHost::OnCreate()
{
	WindowGL::OnCreate();	// GL context (shares with the others), left current

	ImGuiContext *prev = ImGui::GetCurrentContext();
	ctx = ImGui::CreateContext();
	ImGui::SetCurrentContext(ctx);
	ImGuiIO &io = ImGui::GetIO();
	io.IniFilename = nullptr;		// panels keep no imgui.ini (yet)
	io.LogFilename = nullptr;

	// Source Sans Pro, built into the exe (win_qe3.rc, id 5001), so it matches the rest of the UI
	ImFontConfig cfg;
	cfg.FontDataOwnedByAtlas = false;
	cfg.PixelSnapH = true;		// glyphs on whole pixels, no sub-pixel smear: crisper small text
	cfg.OversampleH = 1;
	cfg.OversampleV = 1;
	cfg.RasterizerMultiply = 1.15f;	// a touch heavier, closer to the GDI ClearType text around it
	// every panel: the UI font 2 px over the Win32 size (ImGui counts the whole line height), info text 2 px smaller (SmallPx)
	const float uiPx = (float)(Theme::uiFontSize + 2);
	ImFont *ui = nullptr;
	if (HRSRC res = FindResourceA(g_qeglobals.d_hInstance, MAKEINTRESOURCEA(5001), (LPCSTR)RT_RCDATA))
		if (void *data = LockResource(LoadResource(g_qeglobals.d_hInstance, res)))
			ui = io.Fonts->AddFontFromMemoryTTF(data, (int)SizeofResource(g_qeglobals.d_hInstance, res), uiPx, &cfg);
	if (!ui)
		ui = io.Fonts->AddFontDefault();

	char path[MAX_PATH];
	GetWindowsDirectoryA(path, MAX_PATH);
	strncat(path, "\\Fonts\\consola.ttf", MAX_PATH - strlen(path) - 1);
	monoFont = (GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES) ? io.Fonts->AddFontFromFileTTF(path, uiPx - 1) : nullptr;
	if (!monoFont)
		monoFont = ui;

	ApplyTheme();
	ImGui_ImplWin32_InitForOpenGL(wHwnd);
	ImGui_ImplOpenGL3_Init("#version 130");

	if (prev)
		ImGui::SetCurrentContext(prev);
	return 0;
}

/*
==================
ImGuiHost::OnDestroy
==================
*/
int ImGuiHost::OnDestroy()
{
	if (ctx)
	{
		wglMakeCurrent(wHDC, wHGLRC);
		ImGui::SetCurrentContext(ctx);
		ImGui_ImplOpenGL3_Shutdown();
		ImGui_ImplWin32_Shutdown();
		ImGui::DestroyContext(ctx);
		ctx = nullptr;
	}
	return WindowGL::OnDestroy();
}

/*
==================
ImGuiHost::ApplyTheme

dark and tight, from the same colors as the Win32 panels
==================
*/
static void Style_Default(ImGuiStyle &s)
{
	s = ImGuiStyle();
	ImGui::StyleColorsDark(&s);

	s.WindowPadding = ImVec2(6, 4);
	s.FramePadding = ImVec2(5, 2);
	s.ItemSpacing = ImVec2(6, 3);
	s.ItemInnerSpacing = ImVec2(4, 3);
	s.CellPadding = ImVec2(4, 2);
	s.IndentSpacing = 14;
	s.ScrollbarSize = 10;
	s.GrabMinSize = 8;
	s.WindowBorderSize = 0;
	s.ChildBorderSize = 1;
	s.PopupBorderSize = 1;
	s.FrameBorderSize = 0;
	s.WindowRounding = 4;
	s.ChildRounding = 3;
	s.FrameRounding = 3;
	s.PopupRounding = 3;
	s.ScrollbarRounding = 3;
	s.GrabRounding = 3;
	s.TabRounding = 3;

	ImVec4 *c = s.Colors;
	c[ImGuiCol_Text]					= Col(Theme::Text);
	c[ImGuiCol_TextDisabled]			= Col(RGB(128, 128, 128));
	c[ImGuiCol_WindowBg]				= Col(Theme::Panel);
	c[ImGuiCol_ChildBg]					= Col(Theme::Panel, 0.0f);
	c[ImGuiCol_PopupBg]					= Col(Theme::Field);
	c[ImGuiCol_Border]					= Col(Theme::Edge);
	c[ImGuiCol_BorderShadow]			= Col(0, 0.0f);
	c[ImGuiCol_FrameBg]					= Col(Theme::Field);
	c[ImGuiCol_FrameBgHovered]			= Col(Theme::Button);
	c[ImGuiCol_FrameBgActive]			= Col(Theme::Hot);
	c[ImGuiCol_TitleBg]					= Col(Theme::Edge);
	c[ImGuiCol_TitleBgActive]			= Col(Theme::Panel);
	c[ImGuiCol_TitleBgCollapsed]		= Col(Theme::Edge);
	c[ImGuiCol_MenuBarBg]				= Col(Theme::Panel);
	c[ImGuiCol_ScrollbarBg]				= Col(0, 0.0f);
	c[ImGuiCol_ScrollbarGrab]			= Col(Theme::Button);
	c[ImGuiCol_ScrollbarGrabHovered]	= Col(Theme::Hot);
	c[ImGuiCol_ScrollbarGrabActive]		= Col(RGB(110, 112, 114));
	c[ImGuiCol_CheckMark]				= Col(Theme::Accent);
	c[ImGuiCol_SliderGrab]				= Col(Theme::Hot);
	c[ImGuiCol_SliderGrabActive]		= Col(Theme::Accent);
	c[ImGuiCol_Button]					= Col(Theme::Button);
	c[ImGuiCol_ButtonHovered]			= Col(Theme::Hot);
	c[ImGuiCol_ButtonActive]			= Col(RGB(110, 112, 114));
	c[ImGuiCol_Header]					= Col(Theme::Button);
	c[ImGuiCol_HeaderHovered]			= Col(Theme::Hot);
	c[ImGuiCol_HeaderActive]			= Col(RGB(110, 112, 114));
	c[ImGuiCol_Separator]				= Col(Theme::Edge);
	c[ImGuiCol_SeparatorHovered]		= Col(Theme::Hot);
	c[ImGuiCol_SeparatorActive]			= Col(Theme::Accent);
	c[ImGuiCol_ResizeGrip]				= Col(0, 0.0f);
	c[ImGuiCol_ResizeGripHovered]		= Col(Theme::Hot);
	c[ImGuiCol_ResizeGripActive]		= Col(Theme::Accent);
	c[ImGuiCol_Tab]						= Col(Theme::Edge);
	c[ImGuiCol_TabHovered]				= Col(Theme::Hot);
	c[ImGuiCol_TabSelected]				= Col(Theme::Panel);
	c[ImGuiCol_TabSelectedOverline]		= Col(Theme::Accent);
	c[ImGuiCol_TabDimmed]				= Col(Theme::Edge);
	c[ImGuiCol_TabDimmedSelected]		= Col(Theme::Panel);
	c[ImGuiCol_DockingPreview]			= Col(Theme::Accent, 0.5f);
	c[ImGuiCol_TextSelectedBg]			= Col(Theme::Accent, 0.35f);
	c[ImGuiCol_NavCursor]				= Col(Theme::Accent);
}

/*
==================
shared style

every ImGui panel draws with one style. the Style Editor (Window menu) changes it
live and saves it next to the exe in sge_imgui_style.ini, read back at startup
==================
*/
static ImGuiStyle	s_style;
static int			s_styleGen;		// 0 until made; each edit bumps it

struct styleVar_t { const char *name; size_t offset; int count; };
#define SV(f, n) { #f, offsetof(ImGuiStyle, f), n }
static const styleVar_t s_styleVars[] = {
	SV(Alpha, 1), SV(DisabledAlpha, 1), SV(WindowPadding, 2), SV(WindowRounding, 1), SV(WindowBorderSize, 1),
	SV(ChildRounding, 1), SV(ChildBorderSize, 1), SV(PopupRounding, 1), SV(PopupBorderSize, 1),
	SV(FramePadding, 2), SV(FrameRounding, 1), SV(FrameBorderSize, 1), SV(ItemSpacing, 2), SV(ItemInnerSpacing, 2),
	SV(CellPadding, 2), SV(IndentSpacing, 1), SV(ScrollbarSize, 1), SV(ScrollbarRounding, 1),
	SV(GrabMinSize, 1), SV(GrabRounding, 1), SV(TabRounding, 1), SV(TabBorderSize, 1),
	SV(ButtonTextAlign, 2), SV(SelectableTextAlign, 2), SV(SeparatorTextBorderSize, 1),
};
#undef SV

static std::string Style_Path()
{
	char path[MAX_PATH];
	GetModuleFileNameA(NULL, path, MAX_PATH);
	if (char *slash = strrchr(path, '\\'))
		slash[1] = 0;
	return std::string(path) + "sge_imgui_style.ini";
}

static bool Style_Save(const ImGuiStyle &s)
{
	FILE *f = fopen(Style_Path().c_str(), "w");
	if (!f)
		return false;
	fprintf(f, "; SlipgateEd ImGui style, written by the Style Editor (Window menu)\n");
	for (const styleVar_t &v : s_styleVars)
	{
		const float *p = (const float *)((const char *)&s + v.offset);
		fprintf(f, "var %s", v.name);
		for (int i = 0; i < v.count; i++)
			fprintf(f, " %g", p[i]);
		fprintf(f, "\n");
	}
	for (int i = 0; i < ImGuiCol_COUNT; i++)
	{
		const ImVec4 &c = s.Colors[i];
		fprintf(f, "color %s %g %g %g %g\n", ImGui::GetStyleColorName(i), c.x, c.y, c.z, c.w);
	}
	fclose(f);
	return true;
}

// "var Name v [v]" and "color Name r g b a" lines, as Style_Save writes them
static void Style_ParseLine(ImGuiStyle &s, const char *line)
{
	char kind[16], name[64];
	float a[4] = {};
	int got = sscanf(line, "%15s %63s %f %f %f %f", kind, name, &a[0], &a[1], &a[2], &a[3]);
	if (got < 3)
		return;
	if (!strcmp(kind, "var"))
	{
		for (const styleVar_t &v : s_styleVars)
			if (!strcmp(v.name, name) && got - 2 >= v.count)
				memcpy((char *)&s + v.offset, a, sizeof(float) * v.count);
	}
	else if (!strcmp(kind, "color") && got == 6)
	{
		for (int i = 0; i < ImGuiCol_COUNT; i++)
			if (!strcmp(ImGui::GetStyleColorName(i), name))
				s.Colors[i] = ImVec4(a[0], a[1], a[2], a[3]);
	}
}

static void Style_Load(ImGuiStyle &s)
{
	FILE *f = fopen(Style_Path().c_str(), "r");
	if (!f)
		return;
	char line[256];
	while (fgets(line, sizeof(line), f))
		Style_ParseLine(s, line);
	fclose(f);
}

// Yves's theme (2026-12-12), built in: what "eQuakEd default" and a missing ini give
static const char *s_builtinStyle = R"STYLE(
var Alpha 1
var DisabledAlpha 0.6
var WindowPadding 7 0
var WindowRounding 8
var WindowBorderSize 1
var ChildRounding 6
var ChildBorderSize 1
var PopupRounding 3
var PopupBorderSize 1
var FramePadding 5 2
var FrameRounding 6
var FrameBorderSize 1
var ItemSpacing 5 3
var ItemInnerSpacing 4 3
var CellPadding 6 3
var IndentSpacing 15
var ScrollbarSize 13
var ScrollbarRounding 9
var GrabMinSize 8
var GrabRounding 6
var TabRounding 3
var TabBorderSize 1
var ButtonTextAlign 0.5 0.5
var SelectableTextAlign 0 0
var SeparatorTextBorderSize 3
color Text 0.726368 0.726368 0.726368 1
color TextDisabled 0.41791 0.41791 0.41791 1
color WindowBg 0.218905 0.218905 0.218905 1
color ChildBg 0.162304 0.162304 0.162304 1
color PopupBg 0.14 0.14 0.14 0.94
color Border 0.109453 0.109453 0.109453 0.5
color BorderShadow 0 0 0 0
color FrameBg 0.164179 0.164179 0.164179 1
color FrameBgHovered 0.328358 0.328358 0.328358 1
color FrameBgActive 0.343284 0.343284 0.343284 1
color TitleBg 0.129353 0.129353 0.129353 1
color TitleBgActive 0.154229 0.154229 0.154229 1
color TitleBgCollapsed 0.0895522 0.0895522 0.0895522 0.51
color MenuBarBg 0.14 0.14 0.14 1
color ScrollbarBg 0.0995025 0.0995025 0.0995025 0.53
color ScrollbarGrab 0.31 0.31 0.31 1
color ScrollbarGrabHovered 0.41 0.41 0.41 1
color ScrollbarGrabActive 0.51 0.51 0.51 1
color CheckMark 0.517413 0.517413 0.517413 1
color CheckboxSelectedBg 0.114428 0.114428 0.114428 1
color SliderGrab 0.39801 0.39801 0.39801 1
color SliderGrabActive 0.41791 0.41791 0.41791 1
color Button 0.387435 0.387435 0.387435 0.4
color ButtonHovered 0.387435 0.387435 0.387435 1
color ButtonActive 0.253731 0.253731 0.253731 1
color Header 0.240838 0.240838 0.240838 0.973822
color HeaderHovered 0.228856 0.228856 0.228856 0.8
color HeaderActive 0.373134 0.373134 0.373134 1
color Separator 0.167539 0.167539 0.167539 0.5
color SeparatorHovered 0.55 0.55 0.55 1
color SeparatorActive 0.65 0.65 0.65 1
color ResizeGrip 0.26 0.59 0.98 0.2
color ResizeGripHovered 0.26 0.59 0.98 0.67
color ResizeGripActive 0.26 0.59 0.98 0.95
color InputTextCursor 1 1 1 1
color TabHovered 0.340314 0.340314 0.340314 0.8
color Tab 0.183246 0.183246 0.183246 0.862
color TabSelected 0.288557 0.288557 0.288557 1
color TabSelectedOverline 0.27935 0.281289 0.283582 1
color TabDimmed 0.114428 0.114428 0.114428 0.9724
color TabDimmedSelected 0.208955 0.208955 0.208955 1
color TabDimmedSelectedOverline 0.5 0.5 0.5 0
color DockingPreview 0.368159 0.368159 0.368159 0.7
color DockingEmptyBg 0.1 0.1 0.1 1
color PlotLines 0.61 0.61 0.61 1
color PlotLinesHovered 1 0.43 0.35 1
color PlotHistogram 0.722513 0.423336 0.0340451 1
color PlotHistogramHovered 1 0.6 0 1
color TableHeaderBg 0.28 0.28 0.29 1
color TableBorderStrong 0.19403 0.19403 0.19403 1
color TableBorderLight 0.258706 0.258706 0.258706 1
color TableRowBg 0.0471204 0.0471204 0.0471204 0.120419
color TableRowBgAlt 0.120419 0.120419 0.120419 0.335079
color TextLink 0.961326 0.640923 0.0106224 1
color TextSelectedBg 0.26 0.59 0.98 0.35
color TreeLines 0.43 0.43 0.5 0.5
color DragDropTarget 1 1 0 0.9
color DragDropTargetBg 0.0696517 0.0696517 0.0696517 0
color UnsavedMarker 1 1 1 1
color NavCursor 0.26 0.59 0.98 1
color NavWindowingHighlight 1 1 1 0.7
color NavWindowingDimBg 0.8 0.8 0.8 0.2
color ModalWindowDimBg 0.8 0.8 0.8 0.35
)STYLE";

static void Style_Builtin(ImGuiStyle &s)
{
	Style_Default(s);	// everything the theme doesn't name
	const char *c = s_builtinStyle;
	char line[256];
	while (*c)
	{
		int n = 0;
		while (c[n] && c[n] != '\n' && n < 255)
			n++;
		memcpy(line, c, n);
		line[n] = 0;
		Style_ParseLine(s, line);
		c += n;
		if (*c == '\n')
			c++;
	}
}

static void Style_Ensure()
{
	if (s_styleGen)
		return;
	Style_Builtin(s_style);
	Style_Load(s_style);
	s_styleGen = 1;
}

void ImGuiHost::ApplyTheme()
{
	Style_Ensure();
	ImGui::GetStyle() = s_style;
	styleGen = s_styleGen;
}

/*
==================
ImGuiHost::Redraw
==================
*/
void ImGuiHost::Redraw(int frames)
{
	if (frames > framesLeft)
		framesLeft = frames;
	if (wHwnd)
		InvalidateRect(wHwnd, NULL, FALSE);
}

// the UI Font Size preference changed: every panel draws again at the new size
void ImGuiHost::UIFontChanged()
{
	for (ImGuiHost *h : s_hosts)
		h->Redraw();
}

// the Win32 side takes its colors from the same style, so dialogs match the panels.
// colors with alpha are blended over what they sit on, as ImGui draws them
// a read-only text box of a dialog, shown by ImGui (Theme::TextViewHook). the hidden edit keeps the text;
// tabs line up on the edit's tab stops (90 dialog units, as the Key and Mouse Commands set them)
class TextViewPanel : public ImGuiHost
{
public:
	HWND edit = NULL;
	float tabPx = 120;
	TextViewPanel() { name = "TextViewPanel"; vbits = 0; minWidth = minHeight = 1; }
	void Initialize(HWND editWnd)
	{
		edit = editWnd;
		HWND dlg = GetParent(edit);
		RECT t = { 0, 0, 90, 0 };
		MapDialogRect(dlg, &t);
		tabPx = (float)max(20, (int)t.right);
		RECT r;
		GetWindowRect(edit, &r);
		MapWindowPoints(NULL, dlg, (POINT*)&r, 2);
		Create();
		SetWindowLong(wHwnd, GWL_EXSTYLE, 0);
		SetWindowLong(wHwnd, GWL_STYLE, WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_TABSTOP);
		SetParent(wHwnd, dlg);
		SetPropA(wHwnd, "EqdNoTheme", (HANDLE)1);
		SetWindowPos(wHwnd, edit, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOACTIVATE | SWP_FRAMECHANGED);
	}
protected:
	std::string text, shown;
	void Draw() override
	{
		int len = GetWindowTextLengthA(edit);
		text.resize(len + 1);
		GetWindowTextA(edit, &text[0], len + 1);
		text.resize(len);
		if (text != shown)
		{	// new text (set after the view was made, like the About box's): draw a few more frames so it settles
			shown = text;
			if (framesLeft < 2)
				framesLeft = 2;
		}

		const ImVec2 full = ImGui::GetIO().DisplaySize;
		ImGui::SetNextWindowPos(ImVec2(0, 0));
		ImGui::SetNextWindowSize(full);
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
		ImGui::Begin("##textview", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoMove
			| ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus);
		ImGui::PopStyleVar();
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(6, 4));
		ImGui::BeginChild("##text", full, ImGuiChildFlags_FrameStyle | ImGuiChildFlags_AlwaysUseWindowPadding);
		ImGui::PopStyleVar();
		const float x0 = ImGui::GetCursorPosX();
		const char *p = text.c_str(), *end = p + text.size();
		while (p <= end)
		{
			const char *eol = p;
			while (eol < end && *eol != '\n')
				eol++;
			const char *lineEnd = (eol > p && eol[-1] == '\r') ? eol - 1 : eol;
			// the line, cell by cell between tabs
			float x = x0;
			const char *cell = p;
			bool first = true;
			for (const char *c = p; ; c++)
			{
				if (c == lineEnd || *c == '\t')
				{
					if (!first)
						ImGui::SameLine(0, 0);
					ImGui::SetCursorPosX(x);
					ImGui::TextUnformatted(cell, c);
					first = false;
					if (c == lineEnd)
						break;
					float w = ImGui::CalcTextSize(cell, c).x;
					x = x0 + (floorf((x - x0 + w) / tabPx) + 1) * tabPx;
					cell = c + 1;
				}
			}
			if (eol >= end)
				break;
			p = eol + 1;
		}
		ImGui::EndChild();
		ImGui::End();
	}
};
static HWND TextView_Create(HWND edit)
{
	TextViewPanel *view = new TextViewPanel();
	view->Initialize(edit);
	return view->wHwnd;
}

void ImGuiHost::ThemeFromStyle()
{
	Theme::TextViewHook = TextView_Create;
	Style_Ensure();
	const ImVec4 *c = s_style.Colors;
	auto over = [](const ImVec4 &top, const ImVec4 &under) {
		return ImVec4(top.x * top.w + under.x * (1 - top.w), top.y * top.w + under.y * (1 - top.w), top.z * top.w + under.z * (1 - top.w), 1);
	};
	auto rgb = [](const ImVec4 &v) {
		auto ch = [](float f) { return (int)((f < 0 ? 0 : f > 1 ? 1 : f) * 255 + 0.5f); };
		return RGB(ch(v.x), ch(v.y), ch(v.z));
	};
	const ImVec4 bg = c[ImGuiCol_WindowBg];
	Theme::Panel = rgb(bg);
	Theme::Field = rgb(over(c[ImGuiCol_FrameBg], bg));
	Theme::Button = rgb(over(c[ImGuiCol_Button], bg));
	Theme::Hot = rgb(over(c[ImGuiCol_ButtonHovered], bg));
	Theme::Edge = rgb(over(c[ImGuiCol_Border], over(c[ImGuiCol_FrameBg], bg)));
	Theme::Text = rgb(c[ImGuiCol_Text]);
	Theme::Check = rgb(c[ImGuiCol_CheckMark]);
	const ImVec4 field = over(c[ImGuiCol_FrameBg], bg);
	Theme::ScrollTrack = rgb(over(c[ImGuiCol_ScrollbarBg], field));
	Theme::ScrollGrab = rgb(over(c[ImGuiCol_ScrollbarGrab], field));
	Theme::ScrollGrabHot = rgb(over(c[ImGuiCol_ScrollbarGrabHovered], field));
	Theme::Select = rgb(over(c[ImGuiCol_Header], field));
	Theme::Rounding = (int)(s_style.FrameRounding + 0.5f);
}

float ImGuiHost::SmallPx()
{
	return (float)Theme::uiFontSize;	// 2 px under the panels' text
}

bool ImGuiHost::WantsTyping() const
{
	if (!ctx) return false;
	ImGuiContext *prev = ImGui::GetCurrentContext();
	ImGui::SetCurrentContext(ctx);
	bool typing = ImGui::GetIO().WantTextInput;
	ImGui::SetCurrentContext(prev);
	return typing;
}

ImGuiHost *ImGuiHost::Focused()
{
	HWND f = GetFocus();
	for (ImGuiHost *h : s_hosts)
		if (h->wHwnd && h->wHwnd == f)
			return h;
	return nullptr;
}

bool ImGuiHost::FocusedWantsTyping()
{
	ImGuiHost *h = Focused();
	return h && h->WantsTyping();
}

/*
==================
ImGuiHost::OnPaint

ImGui draws whole frames, so the panel is only drawn when something changed
(input, new content), plus a frame or two after so hover and click states settle
==================
*/
int ImGuiHost::OnPaint()
{
	int r = WindowGL::OnPaint();
	if (framesLeft > 0)
	{
		framesLeft--;
		InvalidateRect(wHwnd, NULL, FALSE);
	}
	return r;
}

/*
==================
ImGuiHost::Render
==================
*/
void ImGuiHost::Render()
{
	if (!ctx)
		return;
	ImGuiContext *prev = ImGui::GetCurrentContext();
	ImGui::SetCurrentContext(ctx);

	if (styleGen != s_styleGen)
		ApplyTheme();	// the Style Editor changed it
	ImGui::GetStyle().FontSizeBase = (float)(Theme::uiFontSize + 2);	// follows the UI Font Size preference, live
	ImGui_ImplOpenGL3_NewFrame();
	ImGui_ImplWin32_NewFrame();
	ImGui::NewFrame();
	Draw();
	ImGui::Render();

	ImGuiIO &io = ImGui::GetIO();
	glViewport(0, 0, (int)io.DisplaySize.x, (int)io.DisplaySize.y);
	glClearColor(GetRValue(Theme::Panel) / 255.0f, GetGValue(Theme::Panel) / 255.0f, GetBValue(Theme::Panel) / 255.0f, 1.0f);
	glClear(GL_COLOR_BUFFER_BIT);
	ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

	ImGui::SetCurrentContext(prev);
}

/*
==================
ImGuiHost::WindowProcedure
==================
*/
int ImGuiHost::WindowProcedure(UINT uMsg, WPARAM wParam, LPARAM lParam)
{
	if (ctx)
	{
		ImGuiContext *prev = ImGui::GetCurrentContext();
		ImGui::SetCurrentContext(ctx);
		LRESULT handled = ImGui_ImplWin32_WndProcHandler(wHwnd, uMsg, wParam, lParam);
		ImGui::SetCurrentContext(prev);
		if (handled)
			return TRUE;	// WM_SETCURSOR: ImGui picked the cursor

		switch (uMsg)
		{
		case WM_LBUTTONDOWN:
		case WM_RBUTTONDOWN:
		case WM_MBUTTONDOWN:
			if (GetFocus() != wHwnd)
				SetFocus(wHwnd);	// keys (and Ctrl+C) come here after a click, like the old panel
			// fall through
		case WM_MOUSEMOVE:
		case WM_MOUSELEAVE:
		case WM_MOUSEWHEEL:
		case WM_MOUSEHWHEEL:
		case WM_LBUTTONUP:
		case WM_RBUTTONUP:
		case WM_MBUTTONUP:
		case WM_LBUTTONDBLCLK:
		case WM_RBUTTONDBLCLK:
		case WM_KEYDOWN:
		case WM_KEYUP:
		case WM_SYSKEYDOWN:
		case WM_SYSKEYUP:
		case WM_CHAR:
		case WM_SETFOCUS:
		case WM_KILLFOCUS:
			Redraw();
			break;
		}
	}
	return WindowGL::WindowProcedure(uMsg, wParam, lParam);
}

/*
==============================================================================

ImGuiShell

==============================================================================
*/

ImGuiShell::ImGuiShell()
{
	name = "ImGuiShell";
	vbits = 0;
	minWidth = minHeight = 1;
}

void ImGuiShell::Initialize()
{
	Create();
	ImGuiContext *prev = ImGui::GetCurrentContext();
	ImGui::SetCurrentContext(ctx);
	ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;	// the main window picks the cursor (splitters)
	ImGui::SetCurrentContext(prev);
	SetWindowLong(wHwnd, GWL_STYLE, WS_CHILD | WS_CLIPSIBLINGS | WS_CLIPCHILDREN);	// no border, hidden until placed
	SetWindowPos(wHwnd, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_FRAMECHANGED | SWP_HIDEWINDOW);
}

static ImU32 ShellCol(COLORREF c, int a = 255)
{
	return IM_COL32(GetRValue(c), GetGValue(c), GetBValue(c), a);
}

static ImU32 ShellShade(COLORREF c, int d)	// lighter (+) or darker (-)
{
	auto ch = [d](int v) { return (ImU32)max(0, min(255, v + d)); };
	return IM_COL32(ch(GetRValue(c)), ch(GetGValue(c)), ch(GetBValue(c)), 255);
}

/*
==================
ImGuiShell::Draw
==================
*/
void ImGuiShell::Draw()
{
	if (editing)
	{
		DrawStyleEditor();
		return;
	}
	std::vector<shellPane_t> panes;
	std::vector<shellGap_t> gaps;
	RECT area;
	if (!WndMain_ShellPanes(panes, gaps, area))
		return;

	// the same pixels WndMain_PaintCustom draws with GDI (flat, square), drawn here
	// in one GL frame so nothing shows half painted while the splitters are dragged
	ImDrawList *dl = ImGui::GetBackgroundDrawList();
	auto Fill = [&](LONG l, LONG t, LONG r, LONG b, ImU32 c) {
		if (r > l && b > t)
			dl->AddRectFilled(ImVec2((float)(l - area.left), (float)(t - area.top)), ImVec2((float)(r - area.left), (float)(b - area.top)), c);
	};
	auto FillR = [&](const RECT &r, ImU32 c) { Fill(r.left, r.top, r.right, r.bottom, c); };
	auto Frame = [&](const RECT &r, ImU32 c) {
		Fill(r.left, r.top, r.right, r.top + 1, c);
		Fill(r.left, r.bottom - 1, r.right, r.bottom, c);
		Fill(r.left, r.top, r.left + 1, r.bottom, c);
		Fill(r.right - 1, r.top, r.right, r.bottom, c);
	};
	ImFont *font = ImGui::GetFont();
	const float fs = ImGui::GetFontSize();

	POINT mouse = { -10000, -10000 };
	if (mouseWithin)
	{
		GetCursorPos(&mouse);
		ScreenToClient(g_hwndMain, &mouse);
	}

	// Blender style: rounded panes on a darker background, the thin gaps between them are the splitters (no grips)
	const float PANE_ROUND = 5.0f;
	dl->AddRectFilled(ImVec2(0, 0), ImGui::GetIO().DisplaySize, IM_COL32(26, 26, 27, 255));

	const ImU32 panel = ShellCol(Theme::Panel), edge = ShellCol(Theme::Edge), hotc = ShellCol(Theme::Hot);
	const ImU32 tabHot = IM_COL32((GetRValue(Theme::Edge) + GetRValue(Theme::Panel)) / 2, (GetGValue(Theme::Edge) + GetGValue(Theme::Panel)) / 2,
		(GetBValue(Theme::Edge) + GetBValue(Theme::Panel)) / 2, 255);	// a dark tab under the mouse: halfway to the pane color
	// a gap being dragged stays as it is: the panes moving show the drag

	for (const shellPane_t &p : panes)
	{
		const RECT &r = p.box;
		const int n = p.ntabs;
		// one tab: the whole pane rounded. several: the body rounded at the bottom, and each tab its own
		// shape rounded on top, the strip behind them left dark like the gaps
		dl->AddRectFilled(ImVec2((float)(r.left - area.left), (float)((n > 1 ? p.header.bottom : r.top) - area.top)),
			ImVec2((float)(r.right - area.left), (float)(r.bottom - area.top)), panel, PANE_ROUND,
			n > 1 ? ImDrawFlags_RoundCornersBottom : ImDrawFlags_RoundCornersAll);

		for (int i = 0; i < n; i++)
		{
			const shellTab_t &t = p.tabs[i];
			RECT tr = t.r;
			const bool onX = PtInRect(&t.x, mouse) != FALSE;
			bool hot = !t.on && !onX && PtInRect(&t.r, mouse) != FALSE;
			if (n > 1)
			{	// the shown tab is the pane's color and runs on into it, the others dark; the outer ones reach the pane's sides
				RECT d = tr;
				d.top = r.top;
				if (i == 0)
					d.left = r.left;
				if (i == n - 1)
					d.right = r.right;
				hot = !t.on && !onX && PtInRect(&d, mouse) != FALSE;	// the whole tab, up to the pane's sides
				dl->AddRectFilled(ImVec2((float)(d.left - area.left), (float)(d.top - area.top)),
					ImVec2((float)(d.right - area.left), (float)(d.bottom - area.top)), t.on ? panel : hot ? tabHot : edge, PANE_ROUND, ImDrawFlags_RoundCornersTop);
			}
			ImU32 tc = t.on ? ShellCol(Theme::Text) : hot ? IM_COL32(170, 170, 170, 255) : IM_COL32(112, 112, 112, 255);
			ImVec2 sz = font->CalcTextSizeA(fs, FLT_MAX, 0.0f, t.title);
			float l = (float)(tr.left - area.left), rr = (float)(tr.right - area.left);
			float tt = (float)(tr.top - area.top), bb = (float)(tr.bottom - area.top);
			float x = n > 1 ? (l + rr - sz.x) * 0.5f : l + 9;
			float y = (tt + bb - sz.y) * 0.5f;
			if (n > 1 && x + sz.x > (float)(t.x.left - area.left))
				x = max(l + 4, (float)(t.x.left - area.left) - sz.x - 2);	// a narrow tab: the title keeps clear of its X
			ImVec4 clip(l + 2, tt, (float)(t.x.left - area.left), bb);
			dl->AddText(font, fs, ImVec2(floorf(x), floorf(y)), tc, t.title, nullptr, 0.0f, &clip);

			// its X: gray (dimmer on a hidden tab), lit with a soft square under the mouse
			const RECT &c = t.x;
			if (c.right > c.left && c.bottom > c.top && c.left > tr.left + 24)
			{
				const bool hotX = onX;
				const float cx = floorf((c.left + c.right) * 0.5f - area.left) + 0.5f, cy = floorf((c.top + c.bottom) * 0.5f - area.top) + 0.5f;
				if (hotX)
					dl->AddRectFilled(ImVec2(cx - 8, cy - 8), ImVec2(cx + 8, cy + 8), tabHot, 3.0f);
				const ImU32 xc = hotX ? IM_COL32(230, 230, 230, 255) : t.on || hot ? IM_COL32(140, 140, 140, 255) : IM_COL32(96, 96, 96, 255);
				const float h = 3.5f;
				dl->AddLine(ImVec2(cx - h, cy - h), ImVec2(cx + h, cy + h), xc, 1.3f);
				dl->AddLine(ImVec2(cx - h, cy + h), ImVec2(cx + h, cy - h), xc, 1.3f);
			}
		}

		// no frame around the window inside: flat, Blender style. optionally (Preferences > UI) a thin
		// orange one round the 3D/2D view last clicked, in the pane's border just outside the view
		if (g_cfgUI.ActiveViewFrame && p.active && !p.panel)
		{
			const RECT &v = p.view;
			if (v.right > v.left && v.bottom > v.top)
			{
				const ImU32 acc = ShellCol(Theme::Accent);
				Fill(v.left - 1, v.top - 1, v.right + 1, v.top, acc);
				Fill(v.left - 1, v.bottom, v.right + 1, v.bottom + 1, acc);
				Fill(v.left - 1, v.top, v.left, v.bottom, acc);
				Fill(v.right, v.top, v.right + 1, v.bottom, acc);
			}
		}
	}
}

/*
==================
ImGuiShell::WindowProcedure

no ImGui input here: the main window runs tab clicks, tab dragging, the
right click menu and splitter drags, so the mouse goes on to it
==================
*/
int ImGuiShell::WindowProcedure(UINT uMsg, WPARAM wParam, LPARAM lParam)
{
	if (editing)
		return ImGuiHost::WindowProcedure(uMsg, wParam, lParam);	// the editor takes the input
	switch (uMsg)
	{
	case WM_MOUSEMOVE:
		if (!mouseWithin)
		{
			mouseWithin = true;
			TRACKMOUSEEVENT tm = { sizeof(tm), TME_LEAVE, wHwnd, 0 };
			TrackMouseEvent(&tm);
		}
		Redraw(1);	// tab hover
		// fall through
	case WM_LBUTTONDOWN:
	case WM_LBUTTONDBLCLK:
	case WM_LBUTTONUP:
	case WM_RBUTTONDOWN:
	case WM_RBUTTONUP:
	{
		POINT p = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
		MapWindowPoints(wHwnd, g_hwndMain, &p, 1);
		SendMessage(g_hwndMain, uMsg == WM_LBUTTONDBLCLK ? WM_LBUTTONDOWN : uMsg, wParam, MAKELPARAM(p.x, p.y));
		return 0;
	}
	case WM_MOUSELEAVE:
		mouseWithin = false;
		Redraw(1);
		return 0;
	case WM_SETCURSOR:
		if (LOWORD(lParam) == HTCLIENT && SendMessage(g_hwndMain, WM_SETCURSOR, (WPARAM)g_hwndMain, lParam))
			return TRUE;	// splitter arrows
		SetCursor(LoadCursor(NULL, IDC_ARROW));
		return TRUE;
	}
	return WindowGL::WindowProcedure(uMsg, wParam, lParam);
}

/*
==================
ImGuiShell::SetEditing / DrawStyleEditor

the Style Editor covers the dock area: Dear ImGui's own editor on the left, a
sample of the widgets the panels use on the right, so a change shows at once.
Save keeps it for the next start; Export (in the Colors tab) copies the colors as code
==================
*/
void ImGuiShell::SetEditing(bool on)
{
	editing = on;
	if (ctx)
	{	// the editor picks its own cursors; as the shell the main window does (splitters)
		ImGuiContext *prev = ImGui::GetCurrentContext();
		ImGui::SetCurrentContext(ctx);
		if (on)
			ImGui::GetIO().ConfigFlags &= ~ImGuiConfigFlags_NoMouseCursorChange;
		else
			ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
		ImGui::SetCurrentContext(prev);
	}
	if (!wHwnd)
		return;
	SetWindowPos(wHwnd, on ? HWND_TOP : HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
	if (on)
		SetFocus(wHwnd);
	else if (GetFocus() == wHwnd)
		SetFocus(g_hwndMain);
	Redraw();
}

void ImGuiShell::DrawStyleEditor()
{
	static char status[96] = "";
	const ImVec2 full = ImGui::GetIO().DisplaySize;
	const float leftW = floorf(min(520.0f, full.x * 0.55f));

	ImGui::SetNextWindowPos(ImVec2(0, 0));
	ImGui::SetNextWindowSize(ImVec2(leftW, full.y));
	ImGui::Begin("Style Editor", nullptr, ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse);
	if (ImGui::Button("Save"))
		snprintf(status, sizeof(status), Style_Save(ImGui::GetStyle()) ? "Saved to sge_imgui_style.ini" : "Couldn't write sge_imgui_style.ini");
	ImGui::SameLine();
	if (ImGui::Button("SlipgateEd default"))
	{
		Style_Builtin(ImGui::GetStyle());
		status[0] = 0;
	}
	ImGui::SameLine();
	if (ImGui::Button("Close"))
		WndMain_ToggleStyleEditor();
	if (status[0])
	{
		ImGui::SameLine();
		ImGui::TextDisabled("%s", status);
	}
	ImGui::Separator();
	ImGui::ShowStyleEditor(&s_style);	// "Revert" goes back to the last saved/shared style
	ImGui::End();

	// the shared style follows the edits, so every ImGui panel shows them
	if (memcmp(&ImGui::GetStyle(), &s_style, sizeof(ImGuiStyle)))
	{
		s_style = ImGui::GetStyle();
		s_styleGen++;
		styleGen = s_styleGen;
	}

	ImGui::SetNextWindowPos(ImVec2(leftW, 0));
	ImGui::SetNextWindowSize(ImVec2(full.x - leftW, full.y));
	ImGui::Begin("Preview", nullptr, ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse);
	static char tex[64] = "*lava1", filter[64] = "";
	static float shift[2] = { 0, 0 }, scale[2] = { 1, 1 }, angle = 0;
	static int cat = 7, proj = 0, sel = 4;
	static bool flags[4] = { false, true, false, false }, defaults = false;
	ImGui::SeparatorText("Surface");
	ImGui::InputText("Texture", tex, sizeof(tex));
	ImGui::DragFloat2("Offset", shift, 1.0f);
	ImGui::DragFloat2("Scale", scale, 0.01f);
	ImGui::DragFloat("Angle", &angle, 1.0f);
	if (ImGui::Button("Flip H")) {}
	ImGui::SameLine();
	if (ImGui::Button("Flip V")) {}
	ImGui::SameLine();
	if (ImGui::Button("Reset")) {}
	ImGui::RadioButton("Axial", &proj, 0);
	ImGui::SameLine();
	ImGui::RadioButton("Face", &proj, 1);
	ImGui::SeparatorText("Entity");
	ImGui::SetNextItemWidth(-120);
	ImGui::InputTextWithHint("##filter", "Search...", filter, sizeof(filter));
	ImGui::SameLine();
	const char *cats[] = { "all", "func", "info", "item", "light", "misc", "trigger", "monster", "weapon" };
	ImGui::SetNextItemWidth(-1);
	ImGui::Combo("##cat", &cat, cats, IM_ARRAYSIZE(cats));
	const char *classes[] = { "monster_army", "monster_boss", "monster_demon1", "monster_dog", "monster_fish", "monster_knight", "monster_ogre" };
	if (ImGui::BeginListBox("##classes", ImVec2(-1, 7 * ImGui::GetTextLineHeightWithSpacing())))
	{
		for (int i = 0; i < IM_ARRAYSIZE(classes); i++)
			if (ImGui::Selectable(classes[i], sel == i))
				sel = i;
		ImGui::EndListBox();
	}
	if (ImGui::BeginTable("##props", 2, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg))
	{
		const char *kv[][2] = { { "classname", "monster_fish" }, { "origin", "128 64 -32" }, { "spawnflags", "2" } };
		for (auto &r : kv)
		{
			ImGui::TableNextRow();
			ImGui::TableNextColumn();
			ImGui::TextUnformatted(r[0]);
			ImGui::TableNextColumn();
			ImGui::TextUnformatted(r[1]);
		}
		ImGui::EndTable();
	}
	ImGui::Checkbox("Show default properties", &defaults);
	const char *fl[] = { "Ambush", "!Easy", "!Medium", "!Hard" };
	for (int i = 0; i < 4; i++)
	{
		if (i % 2)
			ImGui::SameLine(ImGui::GetContentRegionAvail().x * 0.5f + ImGui::GetStyle().WindowPadding.x);
		ImGui::Checkbox(fl[i], &flags[i]);
	}
	if (ImGui::Button("Create Entity", ImVec2(-1, 0))) {}

	ImGui::SeparatorText("More");
	static float slide = 0.4f;
	static int tab = 0, pick = 0;
	ImGui::SliderFloat("Slider", &slide, 0.0f, 1.0f);
	ImGui::ProgressBar(slide, ImVec2(-1, 0));
	if (ImGui::BeginTabBar("##tabs"))
	{
		if (ImGui::BeginTabItem("Surface")) { tab = 0; ImGui::EndTabItem(); }
		if (ImGui::BeginTabItem("Entity")) { tab = 1; ImGui::EndTabItem(); }
		if (ImGui::BeginTabItem("Textures")) { tab = 2; ImGui::EndTabItem(); }
		ImGui::EndTabBar();
	}
	// a drag bar between two boxes, like the panels' inner splitters
	ImGui::BeginChild("##scrolly", ImVec2(-1, 80), ImGuiChildFlags_Borders);
	for (int i = 0; i < 20; i++)
		ImGui::Text("scrolling line %d", i);
	ImGui::EndChild();
	ImGui::InvisibleButton("##dragbar", ImVec2(-1, 8));
	{	// the panels' drag bars: 7 dots like every other splitter. dots TextDisabled,
		// hovered SeparatorHovered, dragged SeparatorActive
		ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
		ImU32 col = ImGui::GetColorU32(ImGui::IsItemActive() ? ImGuiCol_SeparatorActive : ImGui::IsItemHovered() ? ImGuiCol_SeparatorHovered : ImGuiCol_TextDisabled);
		float cx = floorf((a.x + b.x) * 0.5f), cy = floorf((a.y + b.y) * 0.5f);
		for (int k = 0; k < 7; k++)
		{
			float x = cx + (k - 3) * 4.0f - 1;
			ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(x, cy - 1), ImVec2(x + 2, cy + 1), col);
		}
		if (ImGui::IsItemHovered() || ImGui::IsItemActive())
			ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
	}
	ImGui::BeginChild("##below", ImVec2(-1, 40), ImGuiChildFlags_Borders);
	ImGui::TextDisabled("drag bar above: TextDisabled / SeparatorHovered / SeparatorActive");
	ImGui::EndChild();
	const char *items[] = { "Axial", "Face", "Valve 220" };
	ImGui::Combo("Popup", &pick, items, IM_ARRAYSIZE(items));
	ImGui::Button("Hover for a tooltip");
	if (ImGui::IsItemHovered())
		ImGui::SetTooltip("Tooltip (PopupBg)");
	ImGui::TextLinkOpenURL("A link");
	ImGui::End();
}
