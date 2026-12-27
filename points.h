#ifndef __POINTS_H__
#define __POINTS_H__
//==============================
//	points.h
//==============================

#include <string>

#define	MAX_POINTFILE	8192	// eerie - changed from 4096

extern std::string g_buildMapsDir;	// the maps folder the last compile ran in: the compiler leaves the .pts there

void Pointfile_Delete ();
void Pointfile_Next ();
void Pointfile_Prev ();
bool Pointfile_Exists ();	// quiet: is there a .pts for this map
bool Pointfile_Check ();	// sikk - return value used for Test Map after BSP
void Pointfile_Draw ();
void Pointfile_Clear ();
void Pointfile_Show (const std::vector<dvec3> &line);	// a leak line that isn't from a file (Auto Skip). empty clears the last one
//void Pointfile_Load ();	// unused

#endif
