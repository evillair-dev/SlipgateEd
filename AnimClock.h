#ifndef __ANIMCLOCK_H__
#define __ANIMCLOCK_H__
//==============================
//	AnimClock.h
//	the 3D view's animation clock, and the Entity panel's own clock that the pause button freezes
//==============================

inline bool g_animPaused = false;
inline DWORD g_animFrozenAt = 0, g_animOffset = 0;

// the 3D view's clock: always runs. The pause button only stops the Entity panel's previews (PanelTick)
inline DWORD AnimTick()
{
	return GetTickCount();
}

inline DWORD PanelTick()
{
	return (g_animPaused ? g_animFrozenAt : GetTickCount()) - g_animOffset;
}

inline void AnimSetPaused(bool p)
{
	if (p == g_animPaused)
		return;
	if (p)
		g_animFrozenAt = GetTickCount();
	else
		g_animOffset += GetTickCount() - g_animFrozenAt;
	g_animPaused = p;
}

// the pause / play button in the corner of the 3D view (x from the left, y from the top, as the mouse reports)
inline bool AnimButtonRect(int W, int H, int &x0, int &y0, int &x1, int &y1)
{
	x0 = W - 30;
	x1 = W - 8;
	y1 = H - 6;
	y0 = y1 - 16;
	return W > 60 && H > 40;
}
inline bool AnimButtonHit(int W, int H, int x, int y)
{
	int x0, y0, x1, y1;
	return AnimButtonRect(W, H, x0, y0, x1, y1) && x >= x0 && x < x1 && y >= y0 && y < y1;
}
#endif
