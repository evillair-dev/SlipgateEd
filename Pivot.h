//==============================
//	Pivot.h
//==============================
#pragma once

#include <windows.h>

class CameraView;
class GridView;

// working pivot: a temporary point that rotate, scale and Clone Array turn about
// instead of the selection's middle. P drops it on the corner, face centre or
// entity origin under the mouse, P on it again (or Esc) takes it away
namespace Pivot
{
	extern vec3 pos;

	bool Active();
	void Set(const vec3 &p);
	void Clear();
	void DropAtCursor();
	void Move(const vec3 &delta);	// the move gizmo sits on it, so it travels with the drag
	vec3 Center();					// the pivot, or else the selection's middle

	void Draw3D(CameraView &v);
	void Draw2D(GridView &v);
}
