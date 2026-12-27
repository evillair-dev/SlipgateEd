//==============================
//	points.c
//==============================

#include "pre.h"
#include "qe3.h"
#include "points.h"
#include "map.h"
#include "CameraView.h"
#include "GridView.h"
#include "Theme.h"
#include <string>
#include <vector>


static vec3		s_pointvecs[MAX_POINTFILE];
static int		s_num_points, s_check_point;
static bool		s_shown;	// the line came from Pointfile_Show

/*
==================
Pointfile_Delete
==================
*/
void Pointfile_Delete ()
{
	char name[1024];

	strcpy(name, g_map.name.c_str());
	StripExtension(name);
	strcat(name, ".pts");

	remove(name);
}

/*
==================
Pointfile_Jump

advance camera to point
==================
*/
void Pointfile_Jump()
{
	g_vCamera.SetOrigin(s_pointvecs[s_check_point]);
	g_vCamera.PointAt(s_pointvecs[s_check_point + 1]);
	for (int i = 0; i < 4; i++)
		g_vGrid[i].Center(s_pointvecs[s_check_point]);
	WndMain_UpdateWindows(W_SCENE);
}
/*
==================
Pointfile_Next

advance camera to next point
==================
*/
void Pointfile_Next ()
{
	if (s_check_point >= s_num_points - 2)
	{
		Log::Print("End of pointfile.\n");
		return;
	}
	s_check_point++;
	Pointfile_Jump();
}

/*
==================
Pointfile_Prev

advance camera to previous point
==================
*/
void Pointfile_Prev ()
{
	if (s_check_point == 0)
	{
		Log::Print("Beginning of pointfile.\n");
		return;
	}
	s_check_point--;
	Pointfile_Jump();
}

/*
==================
Pointfile_Check

load the leak line the compiler wrote. it sits next to the .bsp (the maps folder the
last compile used), named after the map or after the "_compile" copy of it
==================
*/
std::string g_buildMapsDir;

static FILE *OpenPointfile (std::string &found, std::string &tried)
{
	std::string path = g_map.name;
	std::string stem = path.substr(0, path.find_last_of('.') == std::string::npos ? path.size() : path.find_last_of('.'));
	size_t slash = stem.find_last_of("\\/");
	std::string base = slash == std::string::npos ? stem : stem.substr(slash + 1);
	std::vector<std::string> dirs;
	if (slash != std::string::npos)
		dirs.push_back(stem.substr(0, slash));
	if (!g_buildMapsDir.empty())
		dirs.push_back(g_buildMapsDir);
	if (!g_project.mapPath.empty())
		dirs.push_back(g_project.mapPath);

	FILE *f = nullptr;
	for (const std::string &d : dirs)
		for (const char *suffix : { ".pts", "_compile.pts" })
		{
			std::string name = d + "\\" + base + suffix;
			tried += "  " + name + "\n";
			if (!f && (f = fopen(name.c_str(), "r")))
				found = name;
		}
	return f;
}

// true when the compiler left a .pts for this map (a leak was found by the last compile)
bool Pointfile_Exists ()
{
	std::string found, tried;
	FILE *f = OpenPointfile(found, tried);
	if (f) fclose(f);
	return f != nullptr;
}

bool Pointfile_Check ()
{
	std::string found, tried;
	FILE *f = OpenPointfile(found, tried);
	if (!f)
	{
		Log::Print(_S("No pointfile found. Looked for:\n%s") << tried);
		Theme::Message(g_hwndMain, "No pointfile found.\n\nThe compiler writes a .pts file next to the .bsp only when the map leaks. Compile the map first.", "Slipgate: Pointfile", MB_OK | MB_ICONINFORMATION);
		return false;
	}

	Log::Print(_S("Reading pointfile %s\n") << found);

	s_num_points = 0;
	vec3 v;
	while (fscanf(f, "%f %f %f\n", &v[0], &v[1], &v[2]) == 3)
		if (s_num_points < MAX_POINTFILE)
			s_pointvecs[s_num_points++] = v;
	fclose(f);

	if (s_num_points < 2)
	{
		s_num_points = 0;
		Log::Print("The pointfile is empty.\n");
		return false;
	}
	s_shown = false;
	g_qeglobals.d_nPointfileDisplayList = 1;	// only says "a line is loaded": it is drawn point by point, so every view can
	s_check_point = 0;
	Pointfile_Next();
	return true;
}

/*
==================
Pointfile_Draw
==================
*/
void Pointfile_Draw ()
{
	int i;

	glColor3f(1.0f, 0.0f, 0.0f);
	glDisable(GL_TEXTURE_2D);
	glDisable(GL_TEXTURE_1D);
	glLineWidth(4);
	glBegin(GL_LINE_STRIP);

	for (i = 0; i < s_num_points; i++)
		glVertex3fv(&s_pointvecs[i].x);

	glEnd();
	glLineWidth(1);
}

/*
==================
Pointfile_Clear
==================
*/
void Pointfile_Clear ()
{
	if (!g_qeglobals.d_nPointfileDisplayList)
		return;

	g_qeglobals.d_nPointfileDisplayList = 0;
	s_num_points = 0;

	WndMain_UpdateWindows(W_SCENE);
}

/*
==================
Pointfile_Show
==================
*/
void Pointfile_Show (const std::vector<dvec3> &line)
{
	if (line.size() < 2)
	{
		if (s_shown)
			Pointfile_Clear();
		return;
	}
	s_num_points = 0;
	for (const dvec3 &p : line)
		if (s_num_points < MAX_POINTFILE)
			s_pointvecs[s_num_points++] = vec3(p);
	s_check_point = 0;
	s_shown = true;
	g_qeglobals.d_nPointfileDisplayList = 1;
	WndMain_UpdateWindows(W_SCENE);
}
