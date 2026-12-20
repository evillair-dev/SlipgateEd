//==============================
//	ManipTool.h
//==============================

#ifndef __MANIP_TOOL_H__
#define __MANIP_TOOL_H__

#include "Tool.h"

// General Manipulation Tool
// translates, plane slides, new brush draws, quick skews

class CmdGeoMod;
class CmdPlaneShift;
class CmdTranslate;
class CmdRotate;
class CmdCompound;
class CmdClone;
struct mouseContext_t;

class ManipTool : public Tool
{
public:
	ManipTool();
	~ManipTool();

	bool Input3D(UINT uMsg, WPARAM wParam, LPARAM lParam, CameraView &v, WndCamera &vWnd);
	bool Input2D(UINT uMsg, WPARAM wParam, LPARAM lParam, GridView &v, WndGrid &vWnd);
	bool Input1D(UINT uMsg, WPARAM wParam, LPARAM lParam, ZView &v, WndZChecker &vWnd);
	bool Input(UINT uMsg, WPARAM wParam, LPARAM lParam);

	void SelectionChanged();

    void Flip3D(CameraView& v);
    void Flip2D(GridView& v);
	void Rotate3D(CameraView& v);
	void Rotate2D(GridView& v);

	bool Draw3D(CameraRenderer &rc);
	bool IsTranslating() const { return cmdTr != nullptr; }
	bool PendingOffset(vec3 &t) const;	// a drag drawn moved but applied on release (texture lock): how far so far	// a translate drag is under way: the selection is drawn moved, but not moved yet
	bool Draw2D(GridViewRenderer &gv);
	bool Draw1D(ZViewRenderer &zv);

private:
	enum {
		MT_OFF,
		MT_NEW,
		MT_TRANSLATE,
		MT_CLONE,
		MT_PLANESHIFT,
		MT_SHEAR,
		MT_SCALEBOX
	} state;
	// 3D view translate: along the ground, or vertically with Alt
	bool drag3D = false, dragVertical = false, dragAnchored = false;
	vec3 dragBase, dragHit, dragTotal;
	bool DragPlaneHit(const mouseContext_t &mc, bool vertical, vec3 &hit);
	void DragMove3D(const mouseContext_t &mc);
	// 3D view new brush: a footprint on the clicked surface, pushed out along its normal
	bool new3D = false, newHeightMode = false;	// newHeightMode: base done, mouse sets the depth
	bool newGrabbed = false, swallowRUp = false;
	int newAxis = 2, newSign = 1;
	float newBase = 0, newHeight = 0, newHeightStart = 0;
	vec3 newCorner, newHeightGrab;
	bool NewStart3D(const mouseContext_t &mc);
	void NewMove3D(const mouseContext_t &mc);
	bool NewHeightHit(const mouseContext_t &mc, vec3 &hit);
	void NewRebuild3D();
	void NewCancel3D(WndCamera &vWnd);
public:
	static bool swallowAltMenu;	// releasing Alt after a drag must not open the menu

	// transform gizmos (Preferences > Editor): W translate, R rotate, Q skew
	enum { GZ_NONE, GZ_TRANSLATE, GZ_ROTATE, GZ_SKEW };
	static int gizmo;	// the gizmo picked by its key; shown while something is selected
	static void GizmoKey(int mode);	// the key again hides it
	static void DrawGizmo3D(CameraView &v);
	static void DrawGizmo2D(GridView &v);
	// 3D view: the gizmo is ImGuizmo (imgui/ImGuizmo.*), in an ImGui context of the camera window's own
	static void ImgFeed(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam);	// mouse messages, before the tools see them
	static void ImgFrame(CameraView &v);	// before the scene: input, drag, live preview
	static void ImgRender();				// after the scene: draw it
private:
	static ManipTool *inst;
	static int gzHover;	// handle under the mouse, -1 none
	static const void *gzHoverView;	// the view it is hovered in
	int gzDrag = -1;	// handle being dragged
	vec3 gzOrigin;	// gizmo centre at the press
	float gzStart = 0;	// 3D: where the mouse ray met the axis at the press
	vec3 gzStart2D;	// 2D: the world point at the press
	// rotate rings: the drag is previewed by a live CmdRotate, redone as one undo step on release
	bool gzRot = false;	// this drag turns (set at the press)
	float gzStartAng = 0, gzLastAng = 0, rotAccum = 0, rotApplied = 0;
	CmdRotate *cmdRot = nullptr;
	bool imgActive = false;	// a left press went to ImGuizmo; ours until the button is up
	bool imgUsing = false;	// ImGuizmo is dragging a handle
	bool imgHover = false;	// the mouse was over a handle in the last frame
	bool imgDown = false;	// ImGui has been sent a button down
	bool imgShift = false;	// Shift was held at the press: the drag copies (W gizmo only)
	bool gzCopy = false;	// this gizmo drag works on a copy and leaves the original
	CmdClone *rcClone = nullptr;	// copy-rotate: the live copy (done) while the turn is not 0
	std::vector<Brush*> rcOrig;	// ... and the originals it was made from
	void RotCopyStart();
	void RotCopyDrop();
	glm::mat4 imgMat = glm::mat4(1), imgStart = glm::mat4(1);
	bool gzTan = false;	// 3D, ring seen edge-on: turn by the mouse's travel along the ring instead of the plane hit
	vec3 gzLastP;	// where the mouse ray was at the ring's depth, last move
	float gzDepth = 0, gzRingR = 0;
	int GizmoHitRing3D(CameraView &v, const mouseContext_t &mc, float *ang) const;
	int GizmoHitRing2D(GridView &v, const mouseContext_t &mc, float *ang) const;
	CmdRotate *RotMake(float deg) const;
	void RotUndoLive();
	void RotateTo(float ang);
	void RotFinish();
	bool GizmoShown() const;
	vec3 GizmoCenter() const;
	int GizmoHit3D(CameraView &v, const mouseContext_t &mc, float *t) const;
	int GizmoHitArrow3D(CameraView &v, const mouseContext_t &mc, float *t) const;
	int GizmoHitArrow2D(GridView &v, const mouseContext_t &mc) const;
	int GizmoHit2D(GridView &v, const mouseContext_t &mc, float *ang = nullptr) const;
	bool GizmoInput3D(UINT uMsg, WPARAM wParam, LPARAM lParam, CameraView &v, WndCamera &vWnd);
	bool GizmoInput3D_Old(UINT uMsg, WPARAM wParam, LPARAM lParam, CameraView &v, WndCamera &vWnd);	// the hand-drawn gizmo's, unused
	bool GizmoInput2D(UINT uMsg, WPARAM wParam, LPARAM lParam, GridView &v, WndGrid &vWnd);
	// 2D transform box (Prefs > Editor): 8 handles on the selection's bounds, drag to scale
	static int boxHover;	// handle under the mouse, -1 none
	static const void *boxHoverView;
	bool boxDrag = false;
	int boxH = -1, boxAxis = 2;	// handle (0-7) and the drag view's axis
	vec3 boxMn, boxMx, boxCurMn, boxCurMx, boxPivot, boxSc = vec3(1);
	mat4 boxMat = mat4(1);
	bool BoxShown() const;
	bool BoxBounds(vec3 &mn, vec3 &mx) const;
	void BoxHandlePos(int h, const vec3 &mn, const vec3 &mx, int du, int dv, vec3 &p) const;
	bool BoxHandleVisible(int h, const vec3 &mn, const vec3 &mx, int du, int dv, float scale) const;
	int BoxHit2D(GridView &v, const mouseContext_t &mc) const;
	void BoxUpdate(GridView &v, const vec3 &mouse, bool uniform);
	void BoxFinish(bool apply);
	bool BoxInput2D(UINT uMsg, WPARAM wParam, LPARAM lParam, GridView &v, WndGrid &vWnd);
	void DrawBox2D(GridView &v);
	void GizmoMove(const vec3 &delta);
private:
	bool altClick = false;
	// a press is only a drag once the mouse moves; otherwise it's a selection click
	bool pending = false;
	int downX = 0, downY = 0;
	bool PastDragThreshold(int x, int y) const { return abs(x - downX) + abs(y - downY) >= 5; }
	void ClickSelect(const vec3 org, const vec3 ray, int flags);

	Plane mousePlane;	// implied plane for intersecting 3D view mouse events
	vec3 ptDown;
	bool cloneReady;
	clock_t lastNudgeTime;

	Brush *brDragNew;
	CmdGeoMod *cmdGM;
	CmdPlaneShift *cmdPS;
	CmdTranslate *cmdTr, *lastNudge;
	CmdCompound *cmdCmpClone;

	void DragStart3D(const mouseContext_t &mc);
	void DragStart2D(const mouseContext_t &mc, int vDim);
	void DragStart1D(const mouseContext_t &mc);
	void DragMove(const mouseContext_t &mc, vec3 point);
	void DragFinish();
	//void DragFinish(const mouseContext_t &mc);

	void Nudge(int nudge, vec3 right, vec3 up);

	void SetupTranslate();
	void StartTranslate();
	void StartQuickShear(std::vector<Face*>& fSides);
	void StartPlaneShift(std::vector<Face*>& fSides);
	void SideSelectFaces(const vec3 org, const vec3 ray, std::vector<Face*> &fSides);
	void SideSelectShearFaces(const vec3 org, const vec3 ray, std::vector<Face*>& fSides);
	void SideSelectBackFaces(std::vector<Face*>& fSides);
	void FrontSelectShearFaces(const Face * hit, std::vector<Face*>& fSides);
};

#endif