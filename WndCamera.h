//==============================
//	WndCamera.h
//==============================

#ifndef __WND_CAMERA_H__
#define __WND_CAMERA_H__

#include "WindowGL.h"

extern HWND g_hwndCamera;
class EntClass;
void WndCamera_DropEntity(EntClass *ec, int x, int y);	// dragged from the Entities tab; y from the bottom
bool WndCamera_DropOrigin(const EntClass *ec, int x, int y, vec3 &origin);	// where that drop would put it
class CameraView;
class CameraRenderer;

class WndCamera : public WindowGL
{
public:
	WndCamera();
	~WndCamera();

	CameraView *cv;

	void Initialize();
	int OnMessage(UINT uMsg, WPARAM wParam, LPARAM lParam);

	void	MouseDown(const int x, const int y, const int btndown, const int buttons);
	void	MouseUp(const int x, const int y, const int btnup, const int buttons);
	void	MouseMoved(const int x, const int y, const int buttons);
	void	MouseWheel(const int x, const int y, bool up, const int buttons);
	void	RealtimeControl(float dtime);
	void	DoPopupMenu(int x, int y);
private:
	CameraRenderer *cr;
	void Render();
	int OnResized();
	int nCamButtonState;
	int buttonX, buttonY;
	bool orbiting = false;	// the orbit pivot has been picked for this shift-drag
	void StartOrbit();
	bool rClick = false;	// right button went down and hasn't dragged yet
	DWORD rDownTick = 0;
	int rTravel = 0;
};

#endif