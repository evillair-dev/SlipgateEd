#pragma once
// Quake's light styles for the editor preview: the brightness a light entity has right now.
// "style" 0 is steady, 1-11 are the stock animated patterns (10 steps a second, as in game);
// Start Off (spawnflag 1) shows dim. Returns 0.12 .. 1.
#include "AnimClock.h"
#include <string>
#include <windows.h>
#include "entity.h"

inline float LightStyle_Scale(int s)
{
	static const char *pat[12] = {
		"m", "mmnmmommommnonmmonqnmmo", "abcdefghijklmnopqrstuvwxyzyxwvutsrqponmlkjihgfedcba",
		"mmmmmaaaaammmmmaaaaaabcdefgabcdefg", "mamamamamama", "jklmnopqrstuvwxyzyxwvutsrqponmlkj",
		"nmonqnmomnmomomno", "mmmaaaabcdefgmmmmaaaammmaamm", "mmmaaammmaaammmabcdefaaaammmmabcdefmmmaaaa",
		"aaaaaaaazzzzzzzz", "mmamammmmammamamaaamammma", "abcdefghijklmnopqrrqponmlkjihgfedcba" };
	if (s <= 0 || s > 11)
		return 1.0f;
	const char *p = pat[s];
	const int n = (int)strlen(p);
	return (p[(AnimTick() / 100) % n] - 'a') / 12.0f;	// 'a' dark, 'm' normal, 'z' double
}

inline float LightStyle_Brightness(Entity *e)
{
	if (e->GetKeyValueInt("spawnflags") & 1)
		return 0.25f;
	int s = e->GetKeyValueInt("style");
	if (s <= 0 || s > 11)
		return 1.0f;
	extern bool g_bAnimModelsDrawn;
	g_bAnimModelsDrawn = true;	// keeps the 10 Hz redraw timer repainting the camera
	float v = LightStyle_Scale(s);
	if (v > 1) v = 1;
	return 0.12f + 0.88f * v;
}
