//==============================
//	brush.cpp
//==============================

#include "pre.h"
#include "AnimClock.h"
#include "qe3.h"
#include "parse.h"
#include "winding.h"
#include "map.h"
#include "Models.h"
#include "Layers.h"
#include "select.h"
#include "LightStyle.h"
#include "Notes.h"
#include "GhostFx.h"
#include "Sky.h"

bool g_bBoxEntities = false;	// View > Toggle > Show Entities as Boxes (GrayBox always does)
bool g_bAnimModels = false;	// View > Toggle > Animate Models
bool g_bSpinDrawn = false;	// a spinning pickup was drawn last frame: redraw faster
bool g_bAnimModelsDrawn = false;	// an animated model was drawn last frame: keep redrawing
bool g_bModelDrawn = false;		// the last Brush::Draw drew a model, not a box (CameraRenderer::DrawSelected tints the model then)
bool g_bGameView = false;
bool g_bGameViewNow = false;
bool g_bShowLights = true;		// View > Toggle > Show Lights (the diamond markers)
bool g_bShowLightModels = true;	// View > Toggle > Show Light Models (lights drawn as a 3D model)
#include <iostream>

/*
=============
Brush::Brush
=============
*/
Brush::Brush() :
	prev(this), next(this), oprev(this), onext(this),
	owner(nullptr), showFlags(0), layer(Layers_ActiveId()), group(0),
	faces(nullptr), mins(99999), maxs(-99999)
{}

/*
=============
Brush::~Brush

Frees the brush with all of its faces and display list.
Unlinks the brush from whichever chain it is in.
=============
*/
Brush::~Brush()
{
	// free faces
	ClearFaces();

	// unlink from active/selected list
	if (next != this)
		RemoveFromList();

	// unlink from entity list
	if (onext != this)
		Entity::UnlinkBrush(this);
}

/*
==================
Brush::NumFaces
==================
*/
int Brush::NumFaces() const
{
	int sum = 0;
	Face* f;
	for (f = faces; f; f = f->fnext)
		if (f->HasWinding())
			sum++;
	return sum;
}

/*
=================
Brush::IsConvex
=================
*/
bool Brush::IsConvex() const
{
	Face	*face1, *face2;

	for (face1 = faces; face1; face1 = face1->fnext)
	{
		if (!face1->HasWinding())
			continue;
		for (face2 = faces; face2; face2 = face2->fnext)
		{
			if (face1 == face2)
				continue;
			if (!face2->HasWinding())
				continue;

			if (face1->ConcaveTo(*face2))
				return false;
		}
	}
	return true;
}

/*
=================
Brush::IsFiltered
=================
*/
bool Brush::IsFiltered() const
{
	if (!owner)
		return true;		// during construction

	if (VIEWFILTER_NOW & showFlags)
		return true;

	if (Layers::IsHidden(layer))
		return true;

	{	// Lights filtered, but their 3D models stay (Prefs > Display)
		const unsigned f = owner->showflags | owner->eclass->showFlags;
		if (g_cfgUI.KeepLightModels && owner->IsPoint() && (f & EFL_LIGHT) && (VIEWFILTER_NOW & f) == (VIEWFILTER_NOW & EFL_LIGHT)
			&& (VIEWFILTER_NOW & EFL_LIGHT))
			return false;
	}
	{	// lights that are not drawn must not be selectable either
		if (owner->IsPoint() && (owner->eclass->showFlags & EFL_LIGHT))
		{
			std::string mname;
			int mframe, mskin;
			const bool hasModel = Models::Resolve(owner->eclass->name, owner->GetKeyValueInt("spawnflags"),
				g_map.world->GetKeyValueInt("worldtype"), mname, mframe, mskin);
			if (hasModel ? (!g_bShowLightModels && g_bGameViewNow) : (!g_bShowLights || g_bGameViewNow))
				return true;
		}
	}
	return owner->IsFiltered();
}


//=========================================================================


/*
=============
Brush::Create

Create new rectilinear brush
The brush is NOT linked to any list
=============
*/
Brush *Brush::Create(const vec3 inMins, const vec3 inMaxs, TexDef *texdef)
{
	Brush	   *b;

	for (int i = 0; i < 3; i++)
	{
		if (inMaxs[i] <= inMins[i])
			Error("Brush_InitSolid: Backwards.");
	}

	b = new Brush();

	b->Recreate(inMins, inMaxs, texdef);
	return b;
}

void Brush::Recreate(const vec3 inMins, const vec3 inMaxs, TexDef *inTexDef)
{
	vec3	pts[4][2];
	int		i, j;
	Face	*f;

	// with no wads loaded, a brush created has to summon a broken texture
	// from somewhere - putting it here prevents a pink garbage texture added 
	// to the list until actually needed
	/*
	if (inTexDef->tex == nullptr)
	{
		if (inTexDef->name[0])
			inTexDef->Set(inTexDef->name);
		else
			inTexDef->Set("none");
	}*/

	// reuse old faces - chances are they're already contiguous in memory, and
	// deleting/reallocating them might get us fragments all over instead.
	i = 0;
	for (f = faces; f; f = f->fnext)	// ensure we have six first though
		++i;
	while (i < 6)
	{
		f = new Face(this);
		++i;
	}
	while (i > 6)
	{
		f = faces->fnext;
		delete faces;
		faces = f;
		--i;
	}

	mins = inMins;
	maxs = inMaxs;

	pts[0][0][0] = inMins[0];
	pts[0][0][1] = inMins[1];

	pts[1][0][0] = inMins[0];
	pts[1][0][1] = inMaxs[1];

	pts[2][0][0] = inMaxs[0];
	pts[2][0][1] = inMaxs[1];

	pts[3][0][0] = inMaxs[0];
	pts[3][0][1] = inMins[1];

	for (i = 0; i < 4; i++)
	{
		pts[i][0][2] = inMins[2];
		pts[i][1][0] = pts[i][0][0];
		pts[i][1][1] = pts[i][0][1];
		pts[i][1][2] = inMaxs[2];
	}

	f = faces;
	for (i = 0; i < 4; i++)
	{
		f->texdef = *inTexDef;
		j = (i + 1) % 4;
		f->plane.FromPoints(pts[j][1], pts[i][1], pts[i][0]);
		f = f->fnext;
	}

	f->texdef = *inTexDef;
	f->plane.FromPoints(pts[0][1], pts[1][1], pts[2][1]);
	f = f->fnext;

	f->texdef = *inTexDef;
	f->plane.FromPoints(pts[2][0], pts[1][0], pts[0][0]);
}



/*
============
Brush::Clone

Does NOT add the new brush to any lists
============
*/
Brush *Brush::Clone() const
{
	Brush	*n;
	Face	*f, *nf;

	n = new Brush();
	n->owner = owner;
	n->layer = layer;
	n->group = group;

	n->mins = mins;
	n->maxs = maxs;
	for (f = faces; f; f = f->fnext)
	{
		nf = f->Clone();
		nf->fnext = n->faces;
		n->faces = nf;
	}

	return n;
}

/*
============
Brush::ClearFaces
============
*/
void Brush::ClearFaces()
{
	Face::ClearChain(&faces);
}

/*
==================
Brush::Transform
==================
*/
void Brush::Transform(const mat4 mat, const bool textureLock)
{
	//if (!owner->IsBrush())
	//	return;
	bool tlock = textureLock & owner->IsBrush();

	for (Face *f = faces; f; f = f->fnext)
		f->Transform(mat, textureLock);

	// detect reflection and flip all the planes
	if (glm::determinant(glm::mat3(mat)) < 0)
	{
		for (Face *f = faces; f; f = f->fnext)
			f->plane.Flip();
	}

	Build();
}

/*
==================
Brush::RefreshFlags

union of the showflags of all textures on the brush
==================
*/
void Brush::RefreshFlags()
{
	showFlags = showFlags & (BFL_HIDDEN | BFL_ISOLATED);	// preserve these, they're brush-level flags
	bool allSkip = true;
	for (Face *f = faces; f; f = f->fnext)
	{
		showFlags |= f->texdef.Tex()->showflags;
		allSkip = allSkip && (f->texdef.Tex()->showflags & BFL_SKIP);
	}
	// water etc often has some skip faces, so only filter brushes that are all skip
	if (!allSkip)
		showFlags &= ~BFL_SKIP;
}

/*
==================
Brush::FreeWindings
==================
*/
void Brush::FreeWindings()
{
	for (Face* f = faces; f; f = f->fnext)
		f->FreeWinding();
}

/*
==================
Brush::FullBuild

Certifies the texture pointer for the texture name on every face before Build()ing
for map load/import operations
==================
*/
bool Brush::FullBuild()
{
	RefreshTexdefs();
	return Build();
}

/*
==================
Brush::Build

Builds a brush rendering data and also sets the min/max bounds
==================
*/
bool Brush::Build()
{
	Face		*face;
	int			i;

	ClearBounds(mins, maxs);
	SnapPlanePoints();
	MakeFacePlanes();	// planes should be made by now but snapping makes it necessary

	for (face = faces; face; face = face->fnext)
	{
		face->owner = this;
		
		if (!face->MakeWinding())
			continue;

		// add to bounding box
		face->AddBounds(mins, maxs);

		// setup s and t vectors, and set color
		face->ColorAndTexture();
	}

	// check that brush planes didn't completely clip each other away
	for (i = 0; i < 3; i++)
	{
		if (mins[i] >= maxs[i])
			return false;
	}

	RefreshFlags();
	//g_map.modified = true;	// mark the map as changed

	return true;
}


/*
==================
Brush::MakeFacePlanes
==================
*/
void Brush::MakeFacePlanes()
{
	for (Face *f = faces; f; f = f->fnext)
		f->plane.Make();
}

/*
==================
Brush::SnapPlanePoints
==================
*/
void Brush::SnapPlanePoints()
{
	if (!g_qeglobals.bGridSnap)
		return;
	if (g_cfgEditor.BrushPrecision)	// "Save plane points as decimals": decimal brushes (pasted Quarry bends, say) keep their exact planes
		return;

	for (Face *f = faces; f; f = f->fnext)
		f->plane.Snap(g_fineGeometry ? 0.125f : 1.0f);
}

/*
==================
DetectFineGeometry

a map keeps its corners on whole units until something in it sits on an eighth: the grid is
set below 1, or a loaded or pasted brush has such corners. then eighths are kept and saved
==================
*/
void DetectFineGeometry(Brush &list)
{
	for (Brush *b = list.Next(); b != &list && !g_fineGeometry; b = b->Next())
	{
		// (just parsed for a paste or import, the owner has no class yet)
		if (b->owner && b->owner->GetEntClass() && b->owner->IsPoint())
			continue;
		for (Face *f = b->faces; f; f = f->fnext)
			for (int i = 0; i < 3; i++)
				for (int k = 0; k < 3; k++)
				{
					const double v = f->plane.pts[i][k], e = v * 8;
					if (fabs(v - floor(v + 0.5)) > 0.1 && fabs(e - floor(e + 0.5)) < 0.002)
						g_fineGeometry = true;
				}
	}
}

/*
==================
Brush::RemoveEmptyFaces

lunaran FIXME: this changes the face pointer makeup of a brush, so it must only
be used in the context of a CmdBrushMod
==================
*/
void Brush::RemoveEmptyFaces()
{
	Face	*f, *fnext;

	f = faces;
	faces = NULL;

	for (; f; f = fnext)
	{
		fnext = f->fnext;

		if (!f->HasWinding())
			delete f;
		else
		{
			f->fnext = faces;
			faces = f;
		}
	}
}


/*
=================
Brush::FitTexture
=================
*/
void Brush::FitTexture(int nHeight, int nWidth)
{
	for (Face *face = faces; face; face = face->fnext)
		face->FitTexture(nHeight, nWidth);
	Build();
}

/*
=================
Brush::SetTexture
=================
*/
void Brush::SetTexture(TexDef *texdef, unsigned flags)
{
	for (Face *f = faces; f; f = f->fnext)
		f->SetTexture(texdef, flags);

	Build();
}

/*
=================
Brush::RefreshTexdefs
=================
*/
void Brush::RefreshTexdefs()
{
	for (Face* face = faces; face; face = face->fnext)
		face->texdef.Set(face->texdef.Name());
	RefreshFlags();
}

/*
==============
Brush::RayTest

Intersects a ray with a brush
Returns the face hit and the distance along the ray the intersection occured at
Returns NULL and 0 if not hit at all
==============
*/
Face *Brush::RayTest(const vec3 origin, const vec3 dir, float *dist)
{
	int		i;
	float	frac, d1, d2;
	vec3	p1, p2;
	Face* f, * firstface = NULL;

	p1 = origin;

	for (i = 0; i < 3; i++)
		p2[i] = p1[i] + dir[i] * (g_cfgEditor.MapSize * 2);// 16384;

	for (f = faces; f; f = f->fnext)
	{
		d1 = DotProduct(p1, vec3(f->plane.normal)) - f->plane.dist;
		d2 = DotProduct(p2, vec3(f->plane.normal)) - f->plane.dist;

		if (d1 >= 0 && d2 >= 0)
		{
			*dist = 0;
			return NULL;	// ray is on front side of face
		}

		if (d1 <= 0 && d2 <= 0)
			continue;

		// clip the ray to the plane
		frac = d1 / (d1 - d2);

		if (d1 > 0)
		{
			firstface = f;
			for (i = 0; i < 3; i++)
				p1[i] = p1[i] + frac * (p2[i] - p1[i]);
		}
		else
			for (i = 0; i < 3; i++)
				p2[i] = p1[i] + frac * (p2[i] - p1[i]);
	}

	// find distance p1 is along dir
	p1 = p1 - origin;
	d1 = DotProduct(p1, dir);

	*dist = firstface ? d1 : 0;

	return firstface;
}



/*
=================
Brush::PointTest

simply test if a point is inside the volume of the brush
=================
*/
bool Brush::PointTest(const vec3 origin)
{
	float d;
	for (Face *f = faces; f; f = f->fnext)
	{
		d = DotProduct(origin, vec3(f->plane.normal)) - f->plane.dist;

		if (d >= 0)
			return false;	// point is on front side of face
	}
	return true;
}


//=========================================================================

/*
=================
Brush::IsLinked
=================
*/
bool Brush::IsLinked() const
{
	assert((next == this) == (prev == this));
	return (next != this);
}

/*
=================
Brush::IsOnList
expensive
=================
*/
bool Brush::IsOnList(Brush& list) const
{
	Brush* b;

	for (b = list.Next(); (b != nullptr) && (b != &list); b = b->Next())
		if (b == this)
			return true;

	return false;
}

/*
=================
Brush::AddToList
=================
*/
void Brush::AddToList (Brush &list)
{
	assert((next == this) == (prev == this));
	if (next != this)
		Error("Brush::AddToList: Already linked!\n");

	next = list.next;
	prev = &list;
	next->prev = this;
	prev->next = this;
}

/*
=================
Brush::AddToList
=================
*/
void Brush::AddToListTail(Brush &list)
{
	assert((next == this) == (prev == this));
	if (next != this)
		Error("Brush::AddToList: Already linked!\n");

	next = &list;
	prev = list.prev;
	next->prev = this;
	prev->next = this;
}

/*
=================
Brush::RemoveFromList
=================
*/
void Brush::RemoveFromList()
{
	if (!IsLinked())
	{
		Error("Brush::RemoveFromList: Already unlinked.");
		return;
	}

	next->prev = prev;
	prev->next = next;
	next = prev = this;
}

/*
=================
Brush::MergeListIntoList
=================
*/
void Brush::MergeListIntoList(Brush &dest, bool tail)
{
	if (!IsLinked())
	{
//		Error("Tried to merge an empty list.");
		return;
	}
	if (tail)
	{
		// merge at tail of list
		dest.prev->next = next;
		next->prev = dest.prev;
		dest.prev = prev;
		prev->next = &dest;
	}
	else
	{
		// merge at head of list
		next->prev = &dest;
		prev->next = dest.next;
		dest.next->prev = prev;
		dest.next = next;
	}

	prev = next = this;
}

/*
==================
Brush::FreeList
==================
*/
void Brush::FreeList(Brush *pList)
{
	Brush *pBrush;
	Brush *pNext;

	pBrush = pList->next;

	while (pBrush != nullptr && pBrush != pList)
	{
		pNext = pBrush->next;
		delete pBrush;
		pBrush = pNext;
	}
}




//=========================================================================



// graybox faces: the texture's alpha picks between the face colour (alpha 1) and the grid line colour as it is (alpha 0)
static void Brush_GrayEnv(bool on)
{
	if (!wglGetCurrentContext())
		return;
	if (!on)
	{
		glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
		return;
	}
	glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_COMBINE);
	glTexEnvi(GL_TEXTURE_ENV, GL_COMBINE_RGB, GL_INTERPOLATE);
	glTexEnvi(GL_TEXTURE_ENV, GL_SOURCE0_RGB, GL_PRIMARY_COLOR);
	glTexEnvi(GL_TEXTURE_ENV, GL_OPERAND0_RGB, GL_SRC_COLOR);
	glTexEnvi(GL_TEXTURE_ENV, GL_SOURCE1_RGB, GL_TEXTURE);
	glTexEnvi(GL_TEXTURE_ENV, GL_OPERAND1_RGB, GL_SRC_COLOR);
	glTexEnvi(GL_TEXTURE_ENV, GL_SOURCE2_RGB, GL_TEXTURE);
	glTexEnvi(GL_TEXTURE_ENV, GL_OPERAND2_RGB, GL_SRC_ALPHA);
	glTexEnvi(GL_TEXTURE_ENV, GL_COMBINE_ALPHA, GL_REPLACE);
	glTexEnvi(GL_TEXTURE_ENV, GL_SOURCE0_ALPHA, GL_PRIMARY_COLOR);
}

// Prefs > Tool Brush Opacity: how solid clip, hint, trigger and skip brushes draw in the 3D view
static float Brush_ToolAlpha()
{
	return std::min(1.0f, std::max(0.05f, g_cfgUI.ToolOpacity * 0.01f));
}

// graybox: tool brushes (trigger, clip, hint, skip) get a flat translucent colour instead of the grid
// shade: trigger yellow, clip red, hint green, skip purple. false for any other face
static bool Brush_GrayToolColor(Face *f, const Entity *owner, float c[3])
{
	const std::string &n = f->texdef.Tex()->name;
	auto is = [&](const char *p) { return !_strnicmp(n.c_str(), p, strlen(p)); };
	if (is("clip"))					{ c[0] = 0.86f; c[1] = 0.30f; c[2] = 0.28f; }
	else if (is("hint"))			{ c[0] = 0.36f; c[1] = 0.78f; c[2] = 0.40f; }
	else if (is("skip") || is("caulk"))	{ c[0] = 0.66f; c[1] = 0.32f; c[2] = 0.82f; }
	else if (is("trigger") || (owner && (owner->eclass->showFlags & EFL_TRIGGER)))
									{ c[0] = 0.90f; c[1] = 0.78f; c[2] = 0.26f; }
	else
		return false;
	return true;
}

// graybox: does the brush hold a tool face, so it goes in the blended pass (CameraRenderer::DrawActive)
bool Brush_GrayTool(Brush *b)
{
	if (g_cfgUI.DrawMode != CD_GRAYBOX || b->owner->IsPoint())
		return false;
	float c[3];
	for (Face *f = b->faces; f; f = f->fnext)
		if (Brush_GrayToolColor(f, b->owner, c))
			return true;
	return false;
}

// CameraRenderer::DrawSelected's tint pass: models drawn untextured in the caller's colour
void Brush_ModelFlat(bool on)
{
	Models::flat = on;
}

// teleport destinations: a purple ring on the floor, so they don't pass for player starts
static const vec3 c_teleDestColor(0.62f, 0.38f, 0.95f);
static bool Brush_IsTeleDest(const Entity *e)
{
	return e && e->eclass && (e->eclass->name == "info_teleport_destination" || e->eclass->name == "misc_teleporter_dest");
}
// where the model's feet are: its lowest point, which can be below the entity box (a player's origin is above its feet)
float Brush_ModelFeetZ(const Brush *b)
{
	float bot = 0;
	if (b->owner && b->owner->IsPoint() && b->owner->eclass &&
		Models::BotZ(g_project.basePath, b->owner->eclass->name, b->owner->GetKeyValueInt("spawnflags"), g_map.world->GetKeyValueInt("worldtype"), bot))
		return std::min(b->mins.z, b->mins.z - b->owner->eclass->mins.z + bot);
	return b->mins.z;
}

static void Brush_DrawTeleRing(const vec3 &mins, const vec3 &maxs)
{
	const GLboolean tex = glIsEnabled(GL_TEXTURE_2D);
	glDisable(GL_TEXTURE_2D);
	const vec3 mid((mins.x + maxs.x) * 0.5f, (mins.y + maxs.y) * 0.5f, mins.z + 1.0f);
	const float rad = std::max(maxs.x - mins.x, maxs.y - mins.y) * 0.75f;
	glPushAttrib(GL_COLOR_BUFFER_BIT | GL_LINE_BIT | GL_POLYGON_BIT | GL_ENABLE_BIT | GL_DEPTH_BUFFER_BIT);
	GhostFx::Solid(true);
	glDisable(GL_CULL_FACE);
	glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	if (GhostFx::Animated())
	{	// a soft band breathing out from the middle, so it reads as an exit
		g_bAnimModelsDrawn = true;
		const float f = GhostFx::Frac(GhostFx::Now() * 0.7f);
		GhostFx::Annulus(mid, rad * (0.3f + 0.7f * f), 1.5f, c_teleDestColor, 0.7f * (1.0f - f));
	}
	GhostFx::Annulus(mid, rad, 1.8f, c_teleDestColor, 0.9f);
	GhostFx::Annulus(mid, rad * 0.6f, 1.2f, c_teleDestColor, 0.6f);
	glPopAttrib();
	if (tex)
		glEnable(GL_TEXTURE_2D);
}

/*
==================
Brush::Draw
==================
*/
void Brush::Draw ()
{
	int			i, order;
	Face	   *face;
    Texture *tprev = 0;
	//winding_t  *w;

//	if (owner->IsPoint() && g_cfgUI.DrawMode == CD_TEXTURED)
//		glDisable (GL_TEXTURE_2D);

	if (owner->IsPoint())
	{
		g_bModelDrawn = false;
		if (Notes::IsNote(owner))
			return;	// drawn as a pyramid by Notes::Draw3D
		const bool teleDest = Brush_IsTeleDest(owner);
		if (teleDest)
		{
			if (g_bGameViewNow)
				return;	// nothing there in game
			if (!Models::flat)
			{
				vec3 feet = mins;
				feet.z = Brush_ModelFeetZ(this);
				Brush_DrawTeleRing(feet, maxs);
			}
		}

		// boxes instead of models: the switch, or GrayBox. Game View shows what the game shows,
		// so there it's models whatever the switch says
		bool useModels = g_bGameViewNow || (!g_bBoxEntities && g_cfgUI.DrawMode != CD_GRAYBOX);
		if (owner->eclass->showFlags & EFL_LIGHT)
		{
			std::string mname;
			int mframe, mskin;
			const bool hasModel = Models::Resolve(owner->eclass->name, owner->GetKeyValueInt("spawnflags"),
				g_map.world->GetKeyValueInt("worldtype"), mname, mframe, mskin);
			if (hasModel)
			{
				if (!g_bShowLightModels)
				{
					if (g_bGameViewNow)
						return;
					useModels = false;	// no model: a box, so you can still see the light is there
				}
			}
			else if (!g_bShowLights || g_bGameViewNow)
				return;
			if ((VIEWFILTER_NOW & EFL_LIGHT) && !(hasModel && g_bShowLightModels))
				return;	// filtered: only a model is kept
			if (VIEWFILTER_NOW & EFL_LIGHT)
				useModels = true;
		}

		const bool lightsFiltered = (owner->eclass->showFlags & EFL_LIGHT) && (VIEWFILTER_NOW & EFL_LIGHT);

		if (useModels)
		{
			struct dimScope { dimScope(float d) { Models::dim = d; } ~dimScope() { Models::dim = 1.0f; } };
			dimScope dimmed(Layers::IsFrozen(layer) ? 0.4f : 1.0f);
			float angle = owner->GetKeyValueFloat("angle");
			const bool modeTextured = g_cfgUI.DrawMode == CD_TEXTURED;	// puts texturing back after the model
			bool textured = modeTextured && !teleDest;	// teleport destinations: a flat purple ghost of the player
			const vec3 modelColor = teleDest ? c_teleDestColor : owner->DisplayColor();
			struct rimScope {
				rimScope(bool on) { if (on) { Models::rim = GhostFx::Animated() ? 1.0f + 0.35f * sinf(GhostFx::Now() * 3.0f) : 1.1f; Models::rimCol = vec3(0.9f, 0.78f, 1.0f); } }
				~rimScope() { Models::rim = 0; }
			} rimmed(teleDest);	// the teleport exit: a ghost with a lavender rim
			// a selected teleport exit: a translucent purple pane the player stands in, like a doorway
			struct paneScope {
				Brush *b = nullptr; float zLo = 0, zHi = 0, ang = 0;
				~paneScope()
				{
					if (!b)
						return;
					const float r = ang * 3.14159265f / 180.0f, hw = 22.0f;
					const vec3 c((b->mins.x + b->maxs.x) * 0.5f, (b->mins.y + b->maxs.y) * 0.5f, 0);
					const vec3 side(-sinf(r) * hw, cosf(r) * hw, 0);	// the pane faces the way the player does
					const vec3 p[4] = { c + side + vec3(0, 0, zLo), c - side + vec3(0, 0, zLo), c - side + vec3(0, 0, zHi), c + side + vec3(0, 0, zHi) };
					glPushAttrib(GL_ENABLE_BIT | GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_CURRENT_BIT | GL_POLYGON_BIT | GL_LINE_BIT);
					glDisable(GL_TEXTURE_2D);
					glDisable(GL_CULL_FACE);
					glEnable(GL_BLEND);
					glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
					glDepthMask(GL_FALSE);
					glColor4f(c_teleDestColor.x, c_teleDestColor.y, c_teleDestColor.z, 0.38f);
					glBegin(GL_QUADS);
					for (const vec3 &v : p)
						glVertex3f(v.x, v.y, v.z);
					glEnd();
					glDepthMask(GL_TRUE);
					glLineWidth(2.0f);
					glColor3f(1.0f, 0.6f, 0.1f);
					glBegin(GL_LINE_LOOP);
					for (const vec3 &v : p)
						glVertex3f(v.x, v.y, v.z);
					glEnd();
					glPopAttrib();
				}
			} pane;
			{
				float topZ = 0, botZ = 0;
				if (teleDest && !Models::flat && Selection::IsBrushSelected(this) &&
					Models::TopZ(g_project.basePath, owner->eclass->name, 0, g_map.world->GetKeyValueInt("worldtype"), topZ) &&
					Models::BotZ(g_project.basePath, owner->eclass->name, 0, g_map.world->GetKeyValueInt("worldtype"), botZ))
				{
					const float zOrg = mins.z - owner->eclass->mins.z;
					pane.b = this;
					pane.zLo = zOrg + botZ - 4.0f;
					pane.zHi = zOrg + topZ + 4.0f;
					pane.ang = angle < 0 ? 0 : angle;
				}
			}
			// position from the box rather than the key, so it follows a drag
			// boxes and the like don't turn with an angle key in game
			if (owner->eclass->name.compare(0, 5, "item_") == 0 && owner->eclass->name != "item_sigil")
				angle = 0;
			// pickups that turn in game (the model's rotate flag): a full turn in 3.6 s, with Animate Models
			if (g_bAnimModels && !g_bBoxEntities && Models::Spins(g_project.basePath, owner->eclass->name,
				owner->GetKeyValueInt("spawnflags"), g_map.world->GetKeyValueInt("worldtype")))
			{
				angle = fmodf(AnimTick() * 0.1f, 360.0f);	// 100 degrees a second, like the game
				g_bAnimModelsDrawn = true;
				g_bSpinDrawn = true;
			}
			// the definitions' model() may read this entity's keys (misc_model's "model", a corpse's "style")
			struct KeyScope {
				KeyScope(Entity *e) { ModelSpecs::keyLookup = [e](const std::string &k) { return e->GetKeyValue(k); }; }
				~KeyScope() { ModelSpecs::keyLookup = nullptr; }
			} keyScope(owner);
			const std::string &cls = owner->eclass->name;
			const bool isPlayer = cls == "info_player_start" || cls == "info_player_start2" || cls == "info_player_deathmatch" ||
				cls == "info_player_coop" || cls == "info_teleport_destination";
			if (g_bAnimModels && !teleDest && !(isPlayer && (g_cfgUI.PlayerAnim.empty() || g_cfgUI.PlayerAnim == "none")))	// teleport exits stay in the still pose
			{
				const Models::animModel_t *am = Models::LoadAnim(g_project.basePath, owner->eclass->name,
					g_map.world->GetKeyValueInt("worldtype"));
				if (am && !am->anims.empty() && !am->frames.empty())
				{
					// stand/idle-like loop at 10 frames a second, blended, each model out of step
					static std::map<const Models::animModel_t *, int> pick;
					auto pit = pick.find(am);
					if (pit == pick.end())
					{
						static const char *idle[] = { "stand", "idle", "hover", "swim", "fly" };
						int p = -1;
						for (const char *want : idle)
							for (int k = 0; k < (int)am->anims.size() && p < 0; k++)
								if (!am->anims[k].name.compare(0, strlen(want), want))
									p = k;
						pit = pick.emplace(am, p < 0 ? 0 : p).first;
					}
					int pi = pit->second;
					if (isPlayer)
						for (int k = 0; k < (int)am->anims.size(); k++)
							if (am->anims[k].name == g_cfgUI.PlayerAnim)
								pi = k;
					const Models::anim_t &a = am->anims[pi];
					if (a.count > 0)
					{
						// the tint pass redraws the same frame, or it would fight the first draw
						static DWORD animTick = 0;
						if (!Models::flat)
							animTick = AnimTick();
						float t = animTick / 100.0f + (float)((((uintptr_t)this) >> 4) % 13);
						int step = (int)t % a.count;
						vec3 org = mins - owner->eclass->mins;
						Models::DrawAnim(*am, a.first + step, a.first + (step + 1) % a.count, t - floorf(t), modelColor, textured, org, angle < 0 ? 0 : angle);
						g_bAnimModelsDrawn = true;
						g_bModelDrawn = true;
						glBindTexture(GL_TEXTURE_2D, 0);
						if (modeTextured)
							glEnable(GL_TEXTURE_2D);
						return;
					}
				}
			}
			if (Models::Draw(g_project.basePath, owner->eclass->name, owner->GetKeyValueInt("spawnflags"),
				g_map.world->GetKeyValueInt("worldtype"), mins - owner->eclass->mins,
				angle < 0 ? 0 : angle, modelColor, textured))
			{
				g_bModelDrawn = true;
				glBindTexture(GL_TEXTURE_2D, 0);
				if (modeTextured)
					glEnable(GL_TEXTURE_2D);
				return;
			}
		}

		if (lightsFiltered)
			return;

		// the facing arrow goes on boxes only: a model shows which way it faces by itself
		if (g_cfgUI.ShowAngles && !g_bGameViewNow && (owner->eclass->form & EntClass::ECF_ANGLE))
			DrawFacingAngle();

		if (g_cfgUI.RadiantLights && (owner->eclass->showFlags & EFL_LIGHT) && owner->GetKeyValue("_surface").empty())
		{
			DrawLight();
			return;
		}

		if (g_bGameViewNow)
			return;	// game view: no box for an entity without a model

		if (g_cfgUI.DrawMode == CD_TEXTURED || g_cfgUI.DrawMode == CD_GRAYBOX)
			glDisable(GL_TEXTURE_2D);
	}

	// graybox: one grid texture for every brush face, bound once per brush
	const bool gray = g_cfgUI.DrawMode == CD_GRAYBOX && !owner->IsPoint();
	// a line per grid step (steps under 8 units would only shimmer, so they stop there)
	const float gridInv = 1.0f / max(g_qeglobals.d_nGridSize, 8.0f);
	if (gray)
	{
		extern unsigned g_grayGridTex;
		glEnable(GL_TEXTURE_2D);
		glBindTexture(GL_TEXTURE_2D, g_grayGridTex);
		Brush_GrayEnv(true);
		glEnable(GL_POLYGON_OFFSET_FILL);	// the faces sit a little back, so their edges can be drawn over them
		glPolygonOffset(1.0f, 1.0f);
	}

	// frozen point entities: darker boxes (frozen brushes get a film over them instead)
	const float dim = owner->IsPoint() && Layers::IsFrozen(layer) ? 0.4f : 1.0f;

	// guarantee the texture will be set first
	tprev = NULL;
	for (face = faces, order = 0; face; face = face->fnext, order++)
	{
		Winding& w = face->GetWinding();
		if (!w.Count())
			continue;	// freed face

		// brushes that are only partly skip stay, but lose those faces
		if (FACE_FILTERED(face->texdef.Tex()))
			continue;

		// graybox: a selected brush or face shows its own texture, lit as in the textured mode
		extern bool g_bGraySelTex;	// View > Gray Box: Texture on Selection
		const bool grayReal = gray && g_bGraySelTex && (Selection::IsBrushSelected(this) || Selection::IsFaceSelected(face));
		const bool grayFace = gray && !grayReal;
		if (gray && grayFace && tprev)
		{	// back to the grid after a textured face
			extern unsigned g_grayGridTex;
			glBindTexture(GL_TEXTURE_2D, g_grayGridTex);
			Brush_GrayEnv(true);
			glDisable(GL_ALPHA_TEST);
			tprev = NULL;
		}
		//assert(face->texdef.tex);
		if (face->texdef.Tex() != tprev && (g_cfgUI.DrawMode == CD_TEXTURED || grayReal))
		{
			// set the texture for this face
			tprev = face->texdef.Tex();
			Textures::Frame(tprev)->Bind();
			extern bool g_bFenceAlpha;
			if (g_bFenceAlpha && !tprev->name.empty() && tprev->name[0] == '{')
			{	// fence texture: cut out the see-through texels
				glAlphaFunc(GL_GREATER, 0.5f);
				glEnable(GL_ALPHA_TEST);
			}
			else
				glDisable(GL_ALPHA_TEST);
			if (grayReal)
				Brush_GrayEnv(false);	// a real texture: modulated as usual
		}

		if (g_cfgUI.DrawMode == CD_TEXTURED && (face->texdef.Tex()->showflags & BFL_SKY))
		{
			std::vector<vec3> pts;
			for (int k = 0; k < w.Count(); k++)
				pts.push_back(vec3(w[k]->point));
			if (!owner->IsPoint() && Sky::DrawFace(face->texdef.Tex(), pts))	// .LIT Preview: the sky as in the game
				continue;
			const double nrm[3] = { face->plane.normal.x, face->plane.normal.y, face->plane.normal.z };
			if (Textures::DrawSky(face->texdef.Tex(), nrm, pts, dim))
				continue;
		}

//		glColor3fv(face->d_color);
		float toolCol[3], aoCol[4];	// aoCol: the face's colour, kept for the Gray Box base darkening
		if (grayReal)
		{
			const float sh = FakeShade(vec3(face->plane.normal)) * dim;
			glColor4f(sh, sh, sh, 0.6f);
		}
		else if (grayFace && Brush_GrayToolColor(face, owner, toolCol))
		{	// tool brush: its colour, shaded, see-through
			const float sh = FakeShade(vec3(face->plane.normal)) * dim;
			aoCol[0] = toolCol[0] * sh; aoCol[1] = toolCol[1] * sh; aoCol[2] = toolCol[2] * sh; aoCol[3] = Brush_ToolAlpha();
			glColor4fv(aoCol);
		}
		else
		{
			aoCol[0] = face->d_color[0] * dim; aoCol[1] = face->d_color[1] * dim; aoCol[2] = face->d_color[2] * dim;
			if (owner->IsPoint() && owner->eclass->name == "item_health")
			{	// health boxes: coloured by type, shaded like the class colour would be
				const vec3 hc = owner->DisplayColor() * FakeShade(vec3(face->plane.normal)) * dim;
				aoCol[0] = hc.r; aoCol[1] = hc.g; aoCol[2] = hc.b;
			}
			aoCol[3] = !(showFlags & BFL_TRANS) ? (gray ? 1.0f : 0.6f)
				: (face->texdef.Tex() && (face->texdef.Tex()->showflags & BFL_LIQUID)) ? 0.6f	// liquids keep their own see-through
				: Brush_ToolAlpha();	// clip, hint, trigger: Prefs > Tool Brush Opacity
			glColor4fv(aoCol);
		}	// lunaran TODO: pref for alpha (graybox: the plain faces of a brush blended for its tool faces stay solid)
		if (g_cfgUI.DrawMode == CD_TEXTURED && g_cfgUI.EnhancedLighting && face->texdef.Tex() && !_strnicmp(face->texdef.Tex()->name.c_str(), "*lava", 5))
		{	// lava glows: a stronger, redder, self-lit look (the game's lava is saturated red-orange)
			const float d = std::max(dim, 0.85f) * 0.5f * (face->d_color[0] + face->d_color[1] + face->d_color[2]) / 1.5f;
			glColor4f(std::min(1.0f, d * 1.5f), d * 0.68f, d * 0.5f, 0.6f);
		}

		// Gray Box enhanced lighting: walls darken towards their base, a cheap contact shadow
		extern bool g_bGrayLight;
		float aoZ = 0;
		const bool ao = grayFace && g_bGrayLight && fabs(face->plane.normal.z) < 0.7;
		if (ao)
		{
			aoZ = w[0]->point[2];
			for (i = 1; i < w.Count(); i++)
				aoZ = std::min(aoZ, (float)w[i]->point[2]);
		}

		// draw the polygon
		glBegin(GL_POLYGON);

	    for (i = 0; i < w.Count(); i++)
		{
			if (grayFace)
			{	// world-aligned from the face's dominant axis, a line every grid step
				const vec3 p(w[i]->point);
				if (ao)
				{	// full light 48 units up from the wall's base, 0.78 at the base
					const float k = 0.78f + 0.22f * std::min(1.0f, (p.z - aoZ) / 48.0f);
					glColor4f(aoCol[0] * k, aoCol[1] * k, aoCol[2] * k, aoCol[3]);
				}
				const double ax = fabs(face->plane.normal.x), ay = fabs(face->plane.normal.y), az = fabs(face->plane.normal.z);
				if (az >= ax && az >= ay)
					glTexCoord2f(p.x * gridInv, p.y * gridInv);
				else if (ax >= ay)
					glTexCoord2f(p.y * gridInv, p.z * gridInv);
				else
					glTexCoord2f(p.x * gridInv, p.z * gridInv);
			}
			else if (g_cfgUI.DrawMode == CD_TEXTURED || grayReal)
			{
				float st[2];
				Textures::WarpST(face->texdef.Tex(), vec3(w[i]->point), &w[i]->s, st);
				glTexCoord2fv(st);
			}
			glVertex3fv(&w[i]->point[0]);
		}
		glEnd();
	}
	glDisable(GL_ALPHA_TEST);

	if (owner->IsPoint() && (g_cfgUI.DrawMode == CD_TEXTURED || g_cfgUI.DrawMode == CD_GRAYBOX))
		glEnable(GL_TEXTURE_2D);

	if (gray)
	{
		glDisable(GL_POLYGON_OFFSET_FILL);
		if (g_cfgUI.GrayEdges)
		{	// graybox: every face's edge in the Face edges colour
			glDisable(GL_TEXTURE_2D);
			glColor3f(g_colors.grayEdge.r, g_colors.grayEdge.g, g_colors.grayEdge.b);
			for (face = faces; face; face = face->fnext)
			{
				Winding &w = face->GetWinding();
				if (!w.Count() || FACE_FILTERED(face->texdef.Tex()))
					continue;
				glBegin(GL_LINE_LOOP);
				for (i = 0; i < w.Count(); i++)
					glVertex3fv(&w[i]->point[0]);
				glEnd();
			}
			glEnable(GL_TEXTURE_2D);
		}
		Brush_GrayEnv(false);
	}
	glBindTexture(GL_TEXTURE_2D, 0);
}

/*
=================
Brush::DrawXY
=================
*/
void Brush::DrawXY (int nViewType)
{
	int			i;
	int			order;
	Face		*face;

	if (owner->IsPoint())
	{
		if (g_cfgUI.RadiantLights && (owner->eclass->showFlags & EFL_LIGHT) && owner->GetKeyValue("_surface").empty())
		{
 			vec3	vCorners[4];
			vec3	vTop, vBottom;
			float	fMid;

   			fMid = mins[2] + (maxs[2] - mins[2]) / 2;

			vCorners[0][0] = mins[0];
			vCorners[0][1] = mins[1];
			vCorners[0][2] = fMid;

			vCorners[1][0] = mins[0];
			vCorners[1][1] = maxs[1];
			vCorners[1][2] = fMid;

			vCorners[2][0] = maxs[0];
			vCorners[2][1] = maxs[1];
			vCorners[2][2] = fMid;

			vCorners[3][0] = maxs[0];
			vCorners[3][1] = mins[1];
			vCorners[3][2] = fMid;

			vTop[0] = mins[0] + ((maxs[0] - mins[0]) / 2);
			vTop[1] = mins[1] + ((maxs[1] - mins[1]) / 2);
			vTop[2] = maxs[2];

			vBottom = vTop;
			vBottom[2] = mins[2];
	    
			glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);

			glBegin(GL_TRIANGLE_FAN);
			glVertex3fv(&vTop.x);
			glVertex3fv(&vCorners[0].x);
			glVertex3fv(&vCorners[1].x);
			glVertex3fv(&vCorners[2].x);
			glVertex3fv(&vCorners[3].x);
			glVertex3fv(&vCorners[0].x);
			glEnd();

			glBegin(GL_TRIANGLE_FAN);
			glVertex3fv(&vBottom.x);
			glVertex3fv(&vCorners[0].x);
			glVertex3fv(&vCorners[3].x);
			glVertex3fv(&vCorners[2].x);
			glVertex3fv(&vCorners[1].x);
			glVertex3fv(&vCorners[0].x);
			glEnd();

			DrawEntityName();
			return;
		}
	}

	for (face = faces, order = 0; face; face = face->fnext, order++)
	{
		// only draw polygons facing in a direction we care about
		if (face->plane.normal[nViewType] <= 0)
			continue;

		if (!face->HasWinding())
			continue;

		// draw the polygon
		Winding& w = face->GetWinding();
		glBegin(GL_LINE_LOOP);
	    for (i = 0; i < w.Count(); i++)
			glVertex3fv(&w[i]->point.x);
		glEnd();
	}

	// optionally add a text label
	if (g_cfgUI.ShowNames)
		DrawEntityName();
}

/*
==================
Brush::DrawFacingAngle
==================
*/
void Brush::DrawFacingAngle ()
{
	float	dist;
	vec3	forward, right, up;
	vec3	endpoint, tip1, tip2;
	vec3	start;
	int		angleVal;
	vec3	angles;

	angleVal = this->owner->GetKeyValueInt("angle");

	if (angleVal == -1)
		angles = vec3(270, 0, 0);
	else if (angleVal == -2)
		angles = vec3(90, 0, 0);
	else
		angles = vec3(0, angleVal, 0);

	AngleVectors(angles, forward, right, up);

	start = owner->brushes.ENext()->mins + owner->brushes.ENext()->maxs;
	start = start * 0.5f;
	dist = (maxs[0] - start[0]) * 2.5f;

	endpoint = start + dist * forward;
	dist = (maxs[0] - start[0]) * 0.5f;
	tip1 = endpoint + -dist * forward;
	tip1 = tip1 + -dist * up;
	tip2 = tip1 + 2 * dist * up;

	glColor4f(1, 1, 1, 1);
	glLineWidth(4);
	glBegin(GL_LINES);
	glVertex3fv(&start.x);
	glVertex3fv(&endpoint.x);
	glVertex3fv(&endpoint.x);
	glVertex3fv(&tip1.x);
	glVertex3fv(&endpoint.x);
	glVertex3fv(&tip2.x);
	glEnd();
	glLineWidth(1);
}

/*
==================
Brush::DrawEntityName
==================
*/
void Brush::DrawEntityName ()
{
	int		i;
	float	a, s, c;
	vec3	mid;

	if (!owner)
		return;	// during contruction

	if (owner->IsWorld())
		return;

	if (this != owner->brushes.ENext())
		return;	// not key brush

	// draw the angle pointer
	a = owner->GetKeyValueFloat("angle");
	if (a)
	{
		s = sin(a / 180 * Q_PI);
		c = cos(a / 180 * Q_PI);
		for (i = 0; i < 3; i++)
			mid[i] = (mins[i] + maxs[i]) * 0.5; 

		glBegin(GL_LINE_STRIP);
		glVertex3fv(&mid.x);
		mid[0] += c * 8;
		mid[1] += s * 8;
		glVertex3fv(&mid.x);
		mid[0] -= c * 4;
		mid[1] -= s * 4;
		mid[0] -= s * 4;
		mid[1] += c * 4;
		glVertex3fv(&mid.x);
		mid[0] += c * 4;
		mid[1] += s * 4;
		mid[0] += s * 4;
		mid[1] -= c * 4;
		glVertex3fv(&mid.x);
		mid[0] -= c * 4;
		mid[1] -= s * 4;
		mid[0] += s * 4;
		mid[1] -= c * 4;
		glVertex3fv(&mid.x);
		glEnd();
	}

	if (g_cfgUI.ShowNames)
	{
		std::string& name = owner->GetKeyValue("classname");
// sikk---> Draw Light Styles
		if (name._Starts_with("light"))
		{
			char sz[128];
			
			if (!owner->GetKeyValue("style").empty())
			{
				snprintf(sz, sizeof(sz), "%s (style: %s)", owner->GetKeyValue("classname").c_str(), owner->GetKeyValue("style").c_str());
				glRasterPos3f(mins[0] + 4, mins[1] + 4, mins[2] + 4);
				glCallLists(strlen(sz), GL_UNSIGNED_BYTE, sz);
			}
			else
			{
				glRasterPos3f(mins[0] + 4, mins[1] + 4, mins[2] + 4);
				glCallLists(name.length(), GL_UNSIGNED_BYTE, name.data());
			}
		}
// <---sikk
		else
		{
			glRasterPos3f(mins[0] + 4, mins[1] + 4, mins[2] + 4);
			glCallLists(name.length(), GL_UNSIGNED_BYTE, name.data());
		}
	}
}

/*
==================
Brush::DrawLight
==================
*/
void Brush::DrawLight()
{
	int		i;
	float	mag;
	float	fMid;
	vec3	color;
	vec3	vCorners[4];
	vec3	vTop, vBottom;
	vec3	vSave;

	color = vec3(1.0f);

	if(owner->GetKeyValueVector("_color", color))
	{
		mag = max(color.x, max(color.y, color.z));
		color /= mag;	// scale to a normalized light color
	}
	color *= LightStyle_Brightness(owner);
	glColor3f(color[0], color[1], color[2]);
  
	fMid = mins[2] + (maxs[2] - mins[2]) / 2;

	vCorners[0][0] = mins[0];
	vCorners[0][1] = mins[1];
	vCorners[0][2] = fMid;

	vCorners[1][0] = mins[0];
	vCorners[1][1] = maxs[1];
	vCorners[1][2] = fMid;

	vCorners[2][0] = maxs[0];
	vCorners[2][1] = maxs[1];
	vCorners[2][2] = fMid;

	vCorners[3][0] = maxs[0];
	vCorners[3][1] = mins[1];
	vCorners[3][2] = fMid;

	vTop[0] = mins[0] + ((maxs[0] - mins[0]) / 2);
	vTop[1] = mins[1] + ((maxs[1] - mins[1]) / 2);
	vTop[2] = maxs[2];

	vBottom = vTop;
	vBottom[2] = mins[2];

	vSave = color;

	glBegin(GL_TRIANGLE_FAN);
	glVertex3fv(&vTop.x);
	for (i = 0; i <= 3; i++)
	{
		color *= 0.95f;
		glColor3f(color[0], color[1], color[2]);
		glVertex3fv(&vCorners[i].x);
	}
	glVertex3fv(&vCorners[0].x);
	glEnd();
  
	color = vSave * 0.95f;

	glBegin(GL_TRIANGLE_FAN);
	glVertex3fv(&vBottom.x);
	glVertex3fv(&vCorners[0].x);
	for (i = 3; i >= 0; i--)
	{
		color *= 0.95f;
		glColor3f(color[0], color[1], color[2]);
		glVertex3fv(&vCorners[i].x);
	}
	glEnd();
}

// the player model's animation names, for Prefs > Display
std::vector<std::string> Brush_PlayerAnimNames()
{
	return Models::AnimNames(g_project.basePath, "info_player_start", 0);
}
