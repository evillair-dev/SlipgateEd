//==============================
//	TextureTool.h
//==============================

#ifndef __TEXTURE_TOOL_H__
#define __TEXTURE_TOOL_H__

#include "Tool.h"
class CmdTextureMod;
class CmdCompound;

class TextureTool :	public Tool
{
public:
	TextureTool();
	~TextureTool();
	HWND hwndReplaceDlg;

	bool Input3D(UINT uMsg, WPARAM wParam, LPARAM lParam, CameraView &v, WndCamera &vWnd);
	bool InputTex(UINT uMsg, WPARAM wParam, LPARAM lParam, TextureView &v, WndTexture &vWnd);
	bool Input(UINT uMsg, WPARAM wParam, LPARAM lParam);

	void SelectionChanged();

	bool InputReplaceDlg(HWND hwndDlg, UINT uMsg, WPARAM wParam, LPARAM lParam);
	void FindTextureDialog(Texture* f = nullptr);

	void FitTexture(float x, float y);
	void ShiftTexture(int x, int y);
	void ScaleTexture(float x, float y);
	void RotateTexture(float r);

	// the map's wads (worldspawn "wad" key)
	std::vector<std::string> MapWads();
	void AddWads();
	void RemoveWad(const std::string& name);
private:
	CmdTextureMod *lastTexMod;
	CmdCompound *cmdCmp;
	clock_t lastTexModTime;
	Face *lastWrap, *lastWrap2;
	Texture *dragTex;		// browser texture pressed with the left button: a click applies it, a drag drops it on a 3D face
	POINT dragStart;
	bool dragActive;
	void DragMove();
	void DragEnd(bool drop);

	std::vector<std::string> findHistory, replaceHistory;
	enum sampleState_e {
		TTSS_NONE = 0,
		TTSS_FIND,
		TTSS_REPLACE
	} sampleState;
	int		frTarget;	// Find/Replace field a 3D face click fills: the last one focused

	void GetTexModCommand(texModType_t tm);
	void UpdateFindReplaceHistories();
	bool SelectWadDlg(std::string& outstr);
	void DoAddWad();
};

extern TextureTool* g_texTool;

// the foldable Wad Files section in the entity window
HWND	WadPanel_Create(HWND parent);
int		WadPanel_Height();	// smallest useful height
extern HWND g_hwndTexPick;	// the Find/Replace texture picker, while open

#endif