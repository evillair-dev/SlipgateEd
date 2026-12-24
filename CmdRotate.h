//==============================
//	CmdRotate.h
//==============================

#ifndef __COMMAND_ROTATE_H__
#define __COMMAND_ROTATE_H__

#include "Command.h"
#include "CmdFaceMod.h"

class CmdRotate : public Command
{
public:
	CmdRotate();
	~CmdRotate();

	void UseBrush(Brush *br);
	void UseBrushes(Brush *brList);

	void Rotate(const float degrees, const vec3 pivot, const vec3 axis);
	void TextureLock(bool lock) { textureLock = lock; }
	void EntitiesInPlace(bool b) { entInPlace = b; }	// point entities only turn, they don't orbit the pivot

	float Degrees() const { return deg; }
	vec3 Pivot() const { return center; }
	vec3 Axis() const { return turnAxis; }
	float Yaw() const { return entAngMod; }
	bool InPlace() const { return entInPlace; }

private:
	bool textureLock;
	bool entInPlace;
	float entAngMod;
	float deg = 0;	// what Rotate() was told, for Repeat Transform
	vec3 center = vec3(0), turnAxis = vec3(0);

	mat4 mat;
	std::vector<Brush*> brMoved;
	std::vector<Entity*> entMoved;
	std::vector<Entity*> entAngled;	// brush entities with an angle key (doors, buttons): angle turns with the brushes

	void TurnEntity(Entity *e, const mat4 &m, float angMod);

	CmdFaceMod cmdFM;

	void Do_Impl();
	void Undo_Impl();
	void Redo_Impl();
	void Sel_Impl();

};

#endif	// __COMMAND_ROTATE_H__
