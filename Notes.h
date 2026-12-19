//==============================
//	Notes.h
//==============================
#pragma once

class Entity;

// editor_text: a note in the map. A point entity whose "message" is drawn in the 3D view as text on
// a plane (outlined glyphs cut from a font atlas, in a yellow frame). It is saved in the map like any
// entity and left out of what the compilers get. View > Toggle > Show Notes hides it
namespace Notes
{
	extern const char *ClassName;
	extern const char *FgdText;		// built-in definition, used when the loaded .fgd has none

	bool IsNote(const Entity *e);
	void Draw3D();					// all notes, in the camera view
}
