//==============================
//	SelectTool.h
//==============================

#ifndef __SELECT_TOOL_H__
#define __SELECT_TOOL_H__

#include "Tool.h"

class CmdPlaneShift;

class SelectTool : public Tool
{
public:
	SelectTool();
	~SelectTool();

	bool Input3D(UINT uMsg, WPARAM wParam, LPARAM lParam, CameraView &v, WndCamera &vWnd);
	bool Input2D(UINT uMsg, WPARAM wParam, LPARAM lParam, GridView &v, WndGrid &vWnd);
	bool Input1D(UINT uMsg, WPARAM wParam, LPARAM lParam, ZView &v, WndZChecker &vWnd);
	bool Input(UINT uMsg, WPARAM wParam, LPARAM lParam);

	static void DrawFaceDrag();		// camera view highlight and new brush preview
	static void DrawFaceDrag2D();	// 2D views: the same preview plus the distance

private:
	int xDown, yDown;
	bool selecting;	// vs deselecting, obvs
	int selFlags;
	bool TrySelect(int buttons, const vec3 origin, const vec3 dir, int &flags);
	bool InputCommand(WPARAM w);

	// Shift+drag a face to move it, Ctrl+Shift+drag to pull a new brush out of it.
	// without a drag it's still an ordinary selection click
	enum { FD_NONE, FD_PENDING, FD_MOVE, FD_NEW } faceDrag = FD_NONE;
	bool dragMakesBrush = false;
	Face *dragFace = nullptr;
	Brush *newBrush = nullptr;
	float sliceDepth = 0;	// Ctrl+Shift+drag inward: how far in the cut goes, 0 = none
	float BrushDepthAlong(Brush *b, const vec3 &n, const vec3 &p0);	// how far the brush reaches behind p0 against n
	void SliceBrush();
	CmdPlaneShift *cmdShift = nullptr;
	vec3 grab, grabNormal, clickOrg, clickRay;

	void Hover(int x, int y, CameraView &v);
	Face *PickDragFace(int x, int y, CameraView &v, vec3 &grabPoint);
	void DragFace(const vec3 org, const vec3 ray);
	void DragFaceDist(float dist);
	Face *PickDragFace2D(int x, int y, GridView &v, vec3 &grabPoint);
	bool drag2D = false;
	bool multi = false;	// Ctrl+Shift+drag with faces selected: all of them at once
	float multiSlice = 0;	// multi-face drag inward: the depth the brushes are cut at, 0 = none
	std::vector<Brush*> coreBrushes, coreOrig;	// inward multi-face drag: what is left of each brush, and the brush it replaces
	std::vector<Brush*> newBrushes;
	std::vector<Brush*> ExtrudeFaces(float d);
	void FinishFaceDrag();
	Brush *Extrude(const vec3 &move);
};

#endif