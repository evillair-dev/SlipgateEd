//==============================
//	CmdPlaneBrush.cpp
//==============================

#include "pre.h"
#include "qe3.h"
#include "select.h"
#include "CmdPlaneBrush.h"

CmdPlaneBrush::CmdPlaneBrush(const char *nameIn) : target(nullptr), Command(nameIn) {}
CmdPlaneBrush::~CmdPlaneBrush() {}

void CmdPlaneBrush::UseBrush(Brush *br)
{
	if (br->owner->IsPoint())
		CmdError("Can't make a primitive out of a point entity");
	target = br;
	state = LIVE;
}

void CmdPlaneBrush::AddPlane(const vec3 normal, const vec3 point)
{
	normals.push_back(normal);
	points.push_back(point);
}

//==============================

void CmdPlaneBrush::Do_Impl()
{
	if (normals.size() < 4)
		CmdError("Couldn't create the brush: too few planes");

	TexDef td = target->faces->texdef;
	cmdBM.ModifyBrush(target);
	target->ClearFaces();

	for (size_t i = 0; i < normals.size(); i++)
	{
		dvec3 n = glm::normalize(dvec3(normals[i]));
		// two axes along the plane, u x v = n, so FromPoints gets the points in the order that faces outward
		dvec3 ref = fabs(n.z) < 0.9 ? dvec3(0, 0, 1) : dvec3(1, 0, 0);
		dvec3 u = glm::normalize(glm::cross(ref, n));
		dvec3 v = glm::cross(n, u);
		const double s = 64;
		dvec3 c = dvec3(points[i]);
		vec3 p0 = vec3(c + u * s), p1 = vec3(c), p2 = vec3(c + v * s);

		Face *f = new Face(target);
		f->texdef = td;
		f->plane.FromPoints(p0, p1, p2);
		if (glm::dot(dvec3(f->plane.normal), n) < 0)
			f->plane.FromPoints(p2, p1, p0);
	}

	target->Build();
	cmdBM.Do();	// does nothing, but make sure cmdBM's state is set to DONE
}

void CmdPlaneBrush::Undo_Impl()
{
	cmdBM.Undo();
}

void CmdPlaneBrush::Redo_Impl()
{
	cmdBM.Redo();
}

void CmdPlaneBrush::Sel_Impl()
{
	Selection::SelectBrush(target);
}
