//==============================
//	WndTexture.h
//==============================

#ifndef __WND_TEXTURE_H__
#define __WND_TEXTURE_H__

#include "WindowGL.h"
extern HWND g_hwndTexture;
extern WndTexture	*g_wndTexture;
class TextureView;
class TexBrowserRenderer;

class WndTexture : public WindowGL
{
public:
	WndTexture();
	~WndTexture();

	TextureView *texv;

	void	Initialize();

	void	DoPopupMenu(int x, int y);
	void	UpdateTitle();
	HWND	w_hwndSearch = NULL;
	HWND	w_hwndScroll = NULL;
	void	UpdateScrollbar();
	LRESULT	ScrollbarProc(HWND wnd, UINT uMsg, WPARAM wParam, LPARAM lParam);
	HWND	w_hwndButtons[4] = {};
	void	RefreshButtons();
	void	ShowBar(bool on);	// the bottom filter bar: off in the Textures tab, whose strip has the controls
	int		OnMessage(UINT uMsg, WPARAM wParam, LPARAM lParam);
	void	MouseDown(const int x, const int y, const int btndown, const int buttons);
	void	MouseUp(const int x, const int y, const int btnup, const int buttons);
	void	MouseMoved(const int x, const int y, const int buttons);
	void	MouseOver(const int x, const int y);
private:
	void	OnShow();
	TexBrowserRenderer* tbr;
	int		OnResized();
	void	Render();
	int	mDownX, mDownY;
	bool rMoved;
};

// search-box autocomplete: first texture name (alphabetical) that starts with the typed text
bool TexNameSuggest(const std::string &typed, std::string &full);

#endif
