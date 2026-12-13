//==============================
//	CmdPlaneBrush.h
//==============================

#ifndef __COMMAND_PLANE_BRUSH_H__
#define __COMMAND_PLANE_BRUSH_H__

#include "qe3.h"
#include "Command.h"
#include "CmdBrushMod.h"

// rebuilds one brush from a list of planes, each given by its outward normal and a point on it
// (Rock, Icosahedron: the shapes are worked out in Modify, from the brush's bounds)
class CmdPlaneBrush : public Command
{
public:
	CmdPlaneBrush(const char *nameIn);
	~CmdPlaneBrush();

	void UseBrush(Brush *br);
	void AddPlane(const vec3 normal, const vec3 point);
private:
	CmdBrushMod cmdBM;
	Brush *target;
	std::vector<vec3> normals, points;

	void Do_Impl();
	void Undo_Impl();
	void Redo_Impl();
	void Sel_Impl();
};

#endif	// __COMMAND_PLANE_BRUSH_H__
