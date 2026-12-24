//==============================
//	CmdRotate.cpp
//==============================

#include "pre.h"
#include "qe3.h"
#include "CmdRotate.h"
#include "select.h"
#include <glm/gtc/matrix_transform.hpp>


CmdRotate::CmdRotate() : Command("Rotate"), textureLock(false), entInPlace(false), entAngMod(0) {}
CmdRotate::~CmdRotate() {}

void CmdRotate::UseBrush(Brush *br)
{
	if (std::find(brMoved.begin(), brMoved.end(), br) != brMoved.end())
		return;

	if (br->owner->IsBrush())
	{
		brMoved.push_back(br);
		Entity *e = br->owner;
		if (!e->IsWorld() && (e->eclass->form & EntClass::ECF_ANGLE) &&
			std::find(entAngled.begin(), entAngled.end(), e) == entAngled.end())
			entAngled.push_back(e);
	}
	else
		entMoved.push_back(br->owner);

	state = LIVE;
}

void CmdRotate::UseBrushes(Brush *brList)
{
	for (Brush* b = brList->Next(); b != brList; b = b->Next())
		UseBrush(b);
}

void CmdRotate::Rotate(const float degrees, const vec3 pivot, const vec3 axis)
{
	if (degrees == 0)
		return;

	deg = degrees;
	center = pivot;
	turnAxis = axis;

	float radians;
	mat4 tr1, rot, tr2;

	radians = degrees * Q_DEG2RAD;
	tr1 = glm::translate(mat4(1), pivot);
	rot = glm::rotate(mat4(1), radians, axis);
	tr2 = glm::translate(mat4(1), -pivot);

	mat = (tr1 * rot) * tr2;

	// remember angle difference on z for changing entity angles (0 when the axis isn't vertical)
	entAngMod = DotProduct(axis, vec3(0, 0, 1)) * degrees;
}

// move (unless in place) and turn one entity; angMod is the yaw change in degrees
void CmdRotate::TurnEntity(Entity *e, const mat4 &m, float angMod)
{
	if (e->IsPoint() && !entInPlace)
		e->Transform(m);
	if (!(e->eclass->form & EntClass::ECF_ANGLE) || fabs(angMod) < 0.001f)
		return;
	float ang = e->GetKeyValueFloat("angle");
	if (ang < 0)	// -1 up, -2 down: not a yaw
		return;
	int a = qround(ang + angMod, 1) % 360;
	if (a < 0) a += 360;
	e->SetKeyValue("angle", a);
}

//==============================

void CmdRotate::Do_Impl()
{
	if (mat == mat4(1))	// identity
	{
		state = NOOP;
		return;
	}

	for (auto brIt = brMoved.begin(); brIt != brMoved.end(); ++brIt)
	{
		cmdFM.ModifyFaces((*brIt)->faces);
		(*brIt)->Transform(mat, textureLock);
	}
	for (auto eIt = entMoved.begin(); eIt != entMoved.end(); ++eIt)
		TurnEntity(*eIt, mat, entAngMod);
	for (auto eIt = entAngled.begin(); eIt != entAngled.end(); ++eIt)
		TurnEntity(*eIt, mat, entAngMod);

	if (brMoved.size())
		cmdFM.Do();
}

void CmdRotate::Undo_Impl()
{
	mat4 matinv = glm::inverse(mat);
	for (auto eIt = entMoved.begin(); eIt != entMoved.end(); ++eIt)
		TurnEntity(*eIt, matinv, -entAngMod);
	for (auto eIt = entAngled.begin(); eIt != entAngled.end(); ++eIt)
		TurnEntity(*eIt, matinv, -entAngMod);

	if (brMoved.size())
		cmdFM.Undo();
}

void CmdRotate::Redo_Impl()
{
	for (auto eIt = entMoved.begin(); eIt != entMoved.end(); ++eIt)
		TurnEntity(*eIt, mat, entAngMod);
	for (auto eIt = entAngled.begin(); eIt != entAngled.end(); ++eIt)
		TurnEntity(*eIt, mat, entAngMod);

	if (brMoved.size())
		cmdFM.Redo();
}

void CmdRotate::Sel_Impl()
{
	for (auto brIt = brMoved.begin(); brIt != brMoved.end(); ++brIt)
		Selection::SelectBrush((*brIt));
	for (auto eIt = entMoved.begin(); eIt != entMoved.end(); ++eIt)
		Selection::SelectBrush((*eIt)->brushes.ENext());
}


