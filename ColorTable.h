#pragma once
// every colour the Prefs > Colors page edits: one line each. the page, the settings file, the presets and
// the reset button all read this table. a new colour = a field in qecfgColors_t (cfgvars.h), a line here,
// and g_colors.<field> where it is drawn.
#include <vector>
#include "cfgvars.h"

struct colorDef_t
{
	int col;				// column on the page, 0-2
	const char *section;	// heading above it (a new section starts a new heading)
	const char *label;
	const char *key;		// name in the settings file (older ones keep their names)
	vec3 qecfgColors_t::*member;
	vec3 def;				// what Reset puts back
	bool faces;				// a change needs the faces' colours worked out again
};

inline const std::vector<colorDef_t> &ColorDefs()
{
	static const std::vector<colorDef_t> defs = {
		{ 0, "Map Views",	"Brushes",			"brush",			&qecfgColors_t::brush,			vec3(0.72f), false },
		{ 0, "Map Views",	"Selection",		"selection",		&qecfgColors_t::selection,		vec3(1.0f, 0.55f, 0.04f), false },
		{ 0, "Map Views",	"Face selection",	"faceSelection",	&qecfgColors_t::faceSelection,	vec3(1.0f, 0.85f, 0.2f), false },
		{ 0, "Map Views",	"Tools",			"tool",				&qecfgColors_t::tool,			vec3(0.35f, 0.7f, 1.0f), false },
		{ 0, "Groups",		"Group wireframe",	"groupWire",		&qecfgColors_t::groupWire,		vec3(0.72f, 0.42f, 1.0f), false },
		{ 0, "Groups",		"Selected group",	"groupSelected",	&qecfgColors_t::groupSelected,	vec3(0.86f, 0.22f, 0.22f), false },
		{ 0, "Camera",		"Background",		"camBackground",	&qecfgColors_t::camBackground,	vec3(0.122f, 0.125f, 0.129f), false },
		{ 0, "Camera",		"Grid",				"camGrid",			&qecfgColors_t::camGrid,		vec3(0.22f), false },

		{ 1, "Grid",		"Background",		"gridBackground",	&qecfgColors_t::gridBackground,	vec3(0.122f, 0.125f, 0.129f), false },
		{ 1, "Grid",		"Minor Lines",		"gridMinor",		&qecfgColors_t::gridMinor,		vec3(0.18f), false },
		{ 1, "Grid",		"Major Lines",		"gridMajor",		&qecfgColors_t::gridMajor,		vec3(0.26f), false },
		{ 1, "Grid",		"Block Lines",		"gridBlock",		&qecfgColors_t::gridBlock,		vec3(0.45f, 0.30f, 0.14f), false },
		{ 1, "Grid",		"Text",				"gridText",			&qecfgColors_t::gridText,		vec3(0.62f), false },
		{ 1, "Textures",	"Background",		"texBackground",	&qecfgColors_t::texBackground,	vec3(0.122f, 0.125f, 0.129f), false },
		{ 1, "Textures",	"Text",				"texText",			&qecfgColors_t::texText,		vec3(0.75f), false },

		{ 2, "Gray Box",	"Base",				"grayBase",			&qecfgColors_t::grayBase,		vec3(73 / 255.0f, 79 / 255.0f, 81 / 255.0f), true },
		{ 2, "Gray Box",	"Face edges",		"grayEdge",			&qecfgColors_t::grayEdge,		vec3(23 / 255.0f), false },
		{ 2, "Gray Box",	"Wireframe",		"grayWire",			&qecfgColors_t::grayWire,		vec3(31 / 255.0f, 34 / 255.0f, 36 / 255.0f), false },
		{ 2, "Gray Box",	"Brush selection",	"graySelBrush",		&qecfgColors_t::graySelBrush,	vec3(1.0f, 0.55f, 0.04f), false },
		{ 2, "Gray Box",	"Face selection",	"graySelFace",		&qecfgColors_t::graySelFace,	vec3(1.0f), false },
		{ 2, "Helpers",		"Door / button travel",	"doorTravel",	&qecfgColors_t::doorTravel,		vec3(0.2f, 0.8f, 1.0f), false },
		{ 2, "Helpers",		"Platform travel",	"platTravel",		&qecfgColors_t::platTravel,		vec3(1.0f, 0.55f, 0.1f), false },
		{ 2, "Helpers",		"Train path",		"trainPath",		&qecfgColors_t::trainPath,		vec3(0.7f, 1.0f, 0.3f), false },
		{ 2, "Helpers",		"Monster hull",		"monsterHull",		&qecfgColors_t::monsterHull,	vec3(1.0f, 0.55f, 0.85f), false },
		{ 2, "Helpers",		"Jump pad arc",		"jumpArc",			&qecfgColors_t::jumpArc,		vec3(0.2f, 0.85f, 1.0f), false },
	};
	return defs;
}
