//==============================
//	WndConsole.h
//==============================

#ifndef __WND_CONSOLE_H__
#define __WND_CONSOLE_H__

#include "Window.h"
#include <string>
#include <vector>

extern HWND g_hwndConsole;

class WndConsole : public Window
{
public:
	WndConsole();
	~WndConsole();

	void Initialize();
	void ScrollToEnd();
	static void Clear();	// empties the text (not the log file)
    //int OnPaint();
    int OnResized();
	static void Print(const char* txt, COLORREF col = (COLORREF)-1);	// static so Log::Prints can happen before the window exists; col -1 = normal text
	static const char *(*lineFixLabel)(const std::string& line);	// right click: the fix this line offers, or null
	static bool (*lineFixRun)(const std::string& line);
	static bool (*lineClick)(const std::string& line);	// double click on a console line; return true if handled
	bool TryCopy();
	void ForceUpdate();
private:
	HWND w_hwndCons;
	static std::vector<std::pair<std::string, COLORREF>> chunks;
	void AddText();
	int OnMessage(UINT uMsg, WPARAM wParam, LPARAM lParam);
};

extern WndConsole	*g_wndConsole;

#endif