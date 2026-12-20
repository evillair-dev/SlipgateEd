#ifndef __R_CAMERA_H__
#define __R_CAMERA_H__
//==============================
//	CameraRenderer.h
//==============================

#include "Renderer.h"

class CameraView;
class DisplayView;

class CameraRenderer : public Renderer
{
public:
	CameraRenderer(CameraView &view);
	~CameraRenderer();

	glm::mat4 matProj;
	bool outlineDepth = false;	// DrawSelected: depth-test the outline, so lines behind a surface stay hidden
	void Draw();
	void DrawSelected(Brush	*pList, vec3 selColor);
	void DrawGrayBoxSelection(Brush *pList);
	void DrawModelOutline(const std::vector<Brush*> &modeled);
	void DrawFaceSelectionOutline();

	DisplayView* GetDisplayView() { return (DisplayView*)&cv; }

private:
	CameraView &cv;
	std::vector<Brush*> transBrushes;
	void DrawMode(int mode);
	void DrawActive();
	void DrawGrid();
	void DrawBoundary();
	void DrawAxis();
	bool DrawTools();
	void DrawFaceGrid(Brush *pList);
	void DrawLightRadii();
	void DrawGroups();
	void DrawQuickToast();
	void DrawGroupLabels();
	void DrawLightPass(Brush *pList);

};

// startup: a software OpenGL renderer switches Enhanced 3D Lighting off (Prefs "Turn off if too slow")
void CameraRenderer_CheckRenderer(const char *renderer);

#endif