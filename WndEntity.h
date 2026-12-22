//==============================
//	WndEntity.h
//==============================

#ifndef __WND_ENTITY_H__
#define __WND_ENTITY_H__

#include "Window.h"
#include <map>

class EntityView;

extern HWND g_hwndEntity;
extern WndEntity *g_wndEntity;

bool EntKey_Locked(const char *key);	// the selection keeps this key in step by itself (jump pad speed)

// while an entity class is dragged from the tab: a faded stand-in where it would land
void EntGhost_Draw3D();
void EntGhost_Draw2D(int axis);

// the Add Entity dialog (2D views' Create menus): class list + preview; make(class) creates it, false keeps the dialog open
class EntClass;
bool EntAddDlg_Run(bool point, bool brush, bool (*make)(EntClass *));

class WndEntity : public Window
{
	friend class EntPanel;		// the ImGui panel drawing the window (WndEntity.cpp)
public:
	WndEntity();
	~WndEntity();

	EntityView *ev;

	void Initialize();
	void SelectEntityColor(const char *key = "_color");
	void ForceUpdate();
	bool TryCut();
	bool TryCopy();
	bool TryPaste();

	void FillClassList();
	// per map: category, previewed class and its animation, divider positions
	void GetMapState(std::map<std::string, std::string> &kv);
	void SetMapState(const std::map<std::string, std::string> &kv);
	HWND w_hwndWads = nullptr;	// the Wad Files section, shown while worldspawn's "wad" row is selected
	bool wadsShown = false;
	void UpdateWadsShown();
	int WindowProcedure(UINT uMsg, WPARAM wParam, LPARAM lParam);
	HWND w_hwndEntDialog;
	HWND w_hwndFilter = nullptr;	// name filter above the class list
	HWND w_hwndCategory = nullptr;	// class prefix dropdown beside it
	BOOL CALLBACK EntityDlgProc(UINT uMsg, WPARAM wParam, LPARAM lParam);
	BOOL CALLBACK FieldProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam);
	BOOL CALLBACK EntityListProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam);
	LRESULT PropsProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam);
	LRESULT FilterProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam);

private:
	const char* mixedKVLabel = "[multiple values]";
	enum entWndID_t {
		ENT_CLASSLIST = 0,
		ENT_COMMENT = 1,
		ENT_CHECK1, ENT_CHECK2, ENT_CHECK3, ENT_CHECK4, ENT_CHECK5, ENT_CHECK6, ENT_CHECK7, ENT_CHECK8,
		ENT_CHECK9, ENT_CHECK10, ENT_CHECK11, ENT_CHECK12, ENT_CHECK13, ENT_CHECK14, ENT_CHECK15, ENT_CHECK16,
		ENT_DIR0, ENT_DIR45, ENT_DIR90, ENT_DIR135, ENT_DIR180, ENT_DIR225, ENT_DIR270, ENT_DIR315, ENT_DIRUP, ENT_DIRDOWN,
		ENT_PROPS, ENT_ADDPROP, ENT_DELPROP,
		ENT_CREATE,
		ENT_KEYLABEL, ENT_KEYFIELD, ENT_VALUELABEL, ENT_VALUEFIELD,
		ENT_COLOR,
		ENT_LAST
	};

	HWND w_hwndCtrls[ENT_LAST];
	HWND w_hwndDefaults = nullptr;

	// draggable gaps under the class list and the description
	int listPct = 6400, commentPct = 1300;	// in 1/10000ths of the height
	int availH = 0;
	int dragBar = -1, dragY = 0, dragList = 0, dragComment = 0;
	int classPct = 5500, availW = 0, dragX = 0, dragClass = 0;	// class list's share of the width, 1/10000ths
	HWND w_hwndSplit[3] = {};	// under the list, under the description, between list and preview
	void CreateSplitters();
public:
	LRESULT SplitterProc(HWND wnd, UINT uMsg, WPARAM wParam, LPARAM lParam);
private:

	LRESULT(CALLBACK* DefaultFieldProc) (HWND, UINT, WPARAM, LPARAM);
	LRESULT(CALLBACK* DefaultEntityListProc) (HWND, UINT, WPARAM, LPARAM);
	LRESULT(CALLBACK* DefaultPropsProc) (HWND, UINT, WPARAM, LPARAM);
	LRESULT(CALLBACK* DefaultFilterProc) (HWND, UINT, WPARAM, LPARAM) = nullptr;
	void SelectCurrentClass();
	RECT WndEntRect(int left, int top, int right, int bottom);
	int OnResized();
	void ResizeControls();
	void CreateControls();

	int OnMessage(UINT uMsg, WPARAM wParam, LPARAM lParam);
	void UpdateListSel();
	void UpdateUI();
	bool TryFieldCNP(int tryMsg);

	void ApplyAngle(int ang);
	void FlagChecked(int flag);
	void SetKeyValue(const char * key, const char * value);
	void SetKeyValue();
	void RemoveKeyValue();
	bool WheelValue(bool up);
	void UpdateKeyHelp();
	void UpdateColorSwatch();
	void ChoicePopup();
	void TargetPopup(const char *key, const char *value);
	void EditKeyValue();
	void CreateEntity();
	void RefreshKeyValues();
	void FlagsFromEnt();

};

#endif
