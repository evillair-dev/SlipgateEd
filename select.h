//==============================
//	select.h
//==============================
#ifndef __SELECT_H__
#define __SELECT_H__

#define	SF_SELECTED_ONLY	0x0001
#define	SF_ENTITIES_FIRST	0x0002
#define	SF_FACES			0x0004
#define SF_CYCLE			0x0008
#define SF_NOFIXEDSIZE		0x0010	// lunaran - avoid selecting the 'faces' on entity brushes
#define SF_EXCLUSIVE		0x0020	// always deselect all first
#define SF_SELECTED			0x0040
#define SF_UNSELECTED		0x0080
#define SF_CAMERA			0x0200	// 3D view ray: hidden Skip faces can't be hit
#define SF_EXPAND			0x0100	// lunaran - gtkr style doubleclick select

//========================================================================

typedef enum
{
	sel_brush,
	sel_face,
	sel_component
} select_t;

struct trace_t
{
	Brush	*brush;
	Face	*face;
	float	dist;
	bool	selected;
	void clear() { memset(this, 0, sizeof(trace_t)); }
	trace_t() { clear(); }
	trace_t(Brush* b, Face* f, float d, bool s) :
		brush(b), face(f), dist(d), selected(s) {};
};

//========================================================================

extern bool			g_bSelectionChanged;
extern Brush		g_brSelectedBrushes;

//========================================================================

namespace Selection
{
	extern select_t		g_selMode;
	extern std::vector<Face*> faces;
	extern vec3	g_vMins, g_vMaxs;

	void	Changed();
	void	HandleChange();

	bool	HasBrushes();
	bool	IsEmpty();
	bool	OnlyPointEntities();
	bool	OnlyBrushEntities();
	bool	OnlyWorldBrushes();
	bool	OneBrushEntity();
	int		NumBrushes();
	int		NumFaces();

	bool	IsBrushSelected(const Brush *bSel);
	bool	IsEntitySelected(const Entity *eSel);
	void	SelectBrush(Brush *b);
	void	SelectBrushSorted(Brush *b);
	void	HandleBrush(Brush *b, bool bComplete);
	void	DrillGroup(const vec3 origin, const vec3 dir, bool deeper, int flags);

	bool	DeselectAllFaces();
	bool	IsFaceSelected(const Face *face);
	void	SelectFace(Face* f);
	void	SelectFaces(Brush *b);
	bool	DeselectFace(const Face* f);
	void	DeselectFaces(const Brush *b);
	int		NumBrushFacesSelected(const Brush* b);
	void	FacesToBrushes(bool partial);
	void	BrushesToFaces();

	trace_t	TestRay(const vec3 origin, const vec3 dir, int flags);
	int		Ray(const vec3 origin, const vec3 dir, int flags);
	void	DropToFloor();
	void	DropLift();		// set a func_plat's height from the floor under it
	void	Drill(const vec3 origin, const vec3 dir, bool deeper, int flags = 0);
	trace_t	TestPoint(const vec3 origin, int flags);
	void	Point(const vec3 origin, int flags);

	void	SelectAll();	// sikk - Select All
	void	DeselectFiltered();
	void	DeselectAll();
	bool	CalcBounds();
	bool	GetBounds(vec3 &mins, vec3 &maxs);
	vec3	GetTrueMid();
	vec3	GetMid();

	void	MatchingKeyValue(const char *szKey, const char *szValue);	// sikk - Select Matching Key/Value
	void	MatchingTextures(Texture* txfind = nullptr);

	void	Invert();
	void	AllType();	// sikk - Select All Type
	void	Connected();	// Radiant-style: the whole target/targetname chain
	void	ConnectedFaces(bool sameTexture, Face* seed = nullptr);	// the flat surface the selected faces are part of
	void	GrowFaces(bool anyTexture);		// + : add touching faces (same texture unless anyTexture)
	void	ShrinkFaces(bool anyTexture);	// - : undo the last grow, else peel the surface's edge
	void	TouchingSameTexture(Face* seed, bool add);	// Ctrl+Shift+Alt+click: touching faces wearing the seed's texture
	void	SelectSimilar(int mode);	// 0 texture, 1 facing, 2 size, 3 texture + facing: faces like the selected ones

	void	CompleteTall();
	void	PartialTall();
	void	Touching();
	void	Inside();

}


#endif


