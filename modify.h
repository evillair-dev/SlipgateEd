//==============================
//	modify.h
//==============================
#ifndef __MODIFY_H__
#define __MODIFY_H__

// miscellaneous operations, mostly wrappers around Cmd execution

namespace Modify  {

void	Delete();
void	Clone();
void	SnapToGrid();
void	PasteAtPointer();	// Ctrl+Shift+V: on the surface under the 3D cursor, or under the mouse in a 2D view	// Radiant-style: move the selected brushes' vertices onto the current grid

void	Ungroup();
void	InsertBrush();
void	HideSelected();
void	HideUnselected();
void	ShowHidden();
void	ToggleIsolate();
void FrameViews();

void	ConnectEntities();
void	SetKeyValue(const char *key, const char *value);
void	SetKeyValueSeries(const char *key, const char *value, const char *firstSuffix);
	void InsertJumppad();	// a trigger_push pad, where the camera looks
	void InsertTeleporter();	// a framed teleporter and its destination, where the camera looks
	void InsertDoor();			// prewired prefabs, placed like the teleporter: sliding double door
	void InsertButtonDoor();	// a door opened by a wired button
	void InsertSecretDoor();	// a func_door_secret panel in a bit of wall
	void InsertLift();			// a func_plat and a ledge
	void InsertMovingPlatform();	// a func_train looping between two path_corners
void	SetKeyValueSeriesAlpha(const char *key, const char *value, const char *firstSuffix);
void	SetKeyValueSeriesNum(const char *key, const char *value, const int firstSuffix);
void	SetColor(const vec3 color);

void	MakeCzgCylinder(int degree);
void	MakeSided(int sides);
void	MakeSidedCone(int sides);	// sikk - Brush Primitves
void	MakeSidedSphere(int sides);	// sikk - Brush Primitves

}

#endif