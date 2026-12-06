//==============================
//	view.cpp
//==============================

#include "pre.h"
#include "qe3.h"
#include "View.h"
#include "map.h"

/*
ViewOld::ViewOld() : origin(0), scale(1), timing(false)
{
}


ViewOld::~ViewOld()
{
}


void ViewOld::Draw()
{
	glClearColor((float)rand() / RAND_MAX, (float)rand() / RAND_MAX, (float)rand() / RAND_MAX, 1);
	glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
}
*/
/*
==================
ViewOld::DrawPathLines

Draws connections between entities.
Needs to consider all entities, not just ones on screen,
because the lines can be visible when neither end is.
Called for both camera view and xy view.
==================
*/

/*
void ViewOld::GLSelectionColor()
{
	glColor4f(g_colors.selection[0],
			g_colors.selection[1],
			g_colors.selection[2],
			1.0f);
}

void ViewOld::GLSelectionColorAlpha(float alpha)
{
	glColor4f(g_colors.selection[0],
			g_colors.selection[1],
			g_colors.selection[2],
			alpha);
}



// returns false if the selection hasn't been drawn in a special way by a tool
bool ViewOld::DrawTools()
{
	return false;
}
*/