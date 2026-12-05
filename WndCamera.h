//==============================
//	WndCamera.h
//==============================

#ifndef __WND_CAMERA_H__
#define __WND_CAMERA_H__

#include "WindowGL.h"

extern HWND g_hwndCamera;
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