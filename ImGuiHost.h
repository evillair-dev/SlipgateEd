//==============================
//	ImGuiHost.h
//	a panel drawn by Dear ImGui inside its own GL child window.
//	each host has its own ImGui context, so panels can move over one at a time
//==============================

#ifndef __IMGUI_HOST_H__
#define __IMGUI_HOST_H__

#include "WindowGL.h"

struct ImGuiContext;
struct ImFont;

class ImGuiHost : public WindowGL
{
public:
	ImGuiHost();
	virtual ~ImGuiHost();

	void Redraw(int frames = 2);			// draw again (a few frames, so hover/click states settle)
	bool WantsTyping() const;				// an ImGui text box in this panel has the keyboard
	static ImGuiHost *Focused();			// the host with the keyboard focus, or null
	static bool FocusedWantsTyping();		// for the main loop: skip shortcuts while typing in a panel
	static void ThemeFromStyle();			// Theme.h's colors from the ImGui style (call once, early)
	static void UIFontChanged();			// after Theme::uiFontSize changed

protected:
	ImGuiContext *ctx = nullptr;
	ImFont *monoFont = nullptr;				// Consolas when there is one, else the UI font
	static float SmallPx();					// info text, small labels: PushFont(nullptr, SmallPx())
	int framesLeft = 0;
	int styleGen = -1;						// which edit of the shared style this panel has

	virtual void Draw() = 0;				// build the panel: called between NewFrame and Render
	virtual void ApplyTheme();				// eQuakEd's dark, tight style (Theme.h colors)

	int OnCreate() override;
	int OnDestroy() override;
	int OnPaint();
	void Render() override;
	int WindowProcedure(UINT uMsg, WPARAM wParam, LPARAM lParam) override;
};

// the dock area's chrome: pane cards, raised headers, tabs and splitter grips.
// sits under the panels; the clicks go on to the main window, which still runs the layout
class ImGuiShell : public ImGuiHost
{
public:
	ImGuiShell();
	void Initialize();
	void SetEditing(bool on);				// the Style Editor: over the panels, takes the mouse and keys
	bool Editing() const { return editing; }

protected:
	bool editing = false;
	void Draw() override;
	void DrawStyleEditor();
	int WindowProcedure(UINT uMsg, WPARAM wParam, LPARAM lParam) override;
};

#endif
