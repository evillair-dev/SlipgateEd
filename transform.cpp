//==============================
//	transform.cpp
//==============================

#include "pre.h"
#include "qe3.h"
#include "select.h"
#include "transform.h"
#include "Pivot.h"
#include "Repeat.h"
#include "CmdClone.h"
#include "CmdCompound.h"
#include "CmdRotate.h"
#include "CmdScale.h"
#include <glm/gtc/matrix_transform.hpp>

/*
================
Transform_Move

non command based - only used by Clone right now
================
*/
void Transform_Move(const vec3 delta)
{
	mat4 mat = glm::translate(mat4(1), delta);

	for (Brush *b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = b->Next())
	{
		if (b->owner->IsPoint())
			b->owner->Transform(mat);
		else
			b->Transform(mat, g_qeglobals.d_bTextureLock);
	}
}

/*
===============
Transform_FlipAxis
===============
*/
void Transform_FlipAxis(int axis)
{
	vec3 scx(0);
	scx[axis] = 1;
	Transform_FlipAxis(scx);
}

void Transform_FlipAxis(vec3 axis)
{
	vec3 scx(1);
	scx -= glm::abs(axis) * 2.0f;
	scx = glm::round(scx);

	CmdScale *cmdS = new CmdScale();
	cmdS->UseBrushes(&g_brSelectedBrushes);
	cmdS->TextureLock(g_qeglobals.d_bTextureLock);
	cmdS->Scale(Selection::GetMid(), scx);

	g_cmdQueue.Complete(cmdS);
}

/*
===============
Transform_RotateAxis
===============
*/
void Transform_RotateAxis(int axis, float deg, bool bMouse)
{
	vec3 rx;

	while (deg >= 360)
		deg -= 360;
	while (deg < 0)
		deg += 360;

	if (deg == 0 || Selection::IsEmpty())
		return;

	// point entities only have a yaw: always turn them around Z. One entity turns in place;
	// several orbit their true center (the grid-snapped mid can sit far off a small box).
	// a working pivot takes the place of both
	const vec3 pivot = Pivot::Center();
	bool entsOnly = Selection::OnlyPointEntities();
	if (entsOnly)
		axis = 2;

	rx[axis] = -1;

	CmdRotate *cmdR = new CmdRotate();
	cmdR->UseBrushes(&g_brSelectedBrushes);
	cmdR->TextureLock(g_qeglobals.d_bTextureLock);
	cmdR->EntitiesInPlace(entsOnly && Selection::NumBrushes() == 1 && !Pivot::Active());
	cmdR->Rotate(deg, pivot, rx);

	g_cmdQueue.Complete(cmdR);
	Repeat::Note(cmdR);
}

/*
===========
Transform_Scale
===========
*/
void Transform_Scale(float x, float y, float z)
{
	if (x == 0 || y == 0 || z == 0)
		return;

	CmdScale *cmdS = new CmdScale();
	cmdS->UseBrushes(&g_brSelectedBrushes);
	cmdS->TextureLock(g_qeglobals.d_bTextureLock);
	cmdS->Scale(Pivot::Active() ? Pivot::pos : Selection::GetMid(), vec3(x, y, z));
	g_cmdQueue.Complete(cmdS);
}
