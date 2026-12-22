//==============================
//	Outliner.h
//	every entity of the map in one panel: search, type filters, hide/show, keys (F3)
//==============================

#ifndef __OUTLINER_H__
#define __OUTLINER_H__

#include "Window.h"

extern Window *g_wndOutliner;

void Outliner_Create();		// with the other views at startup, hidden

#endif
