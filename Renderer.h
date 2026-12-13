//==============================
//	Renderer.h
//==============================

#ifndef __RENDERER_H__
#define __RENDERER_H__


// "[Top]" style name in the upper left or lower right of a view
void DrawViewLabel(const char *name, int width, int height, bool lowerRight = false);

class Entity;
// a trigger_push aimed at a peak (its "target" names an entity with an origin): the editor
// derives its "angles" and "speed" from the peak, unless "_freespeed" is 1 (pass true to
// ask whether it is aimed at all, free or not)
bool Push_FollowsPeak(const Entity *e, bool evenIfFree = false);

class Renderer
{
public:
	Renderer();
	virtual ~Renderer();

	bool	timing;

	virtual void Draw();
protected:
	void	DrawPathLines();
	void	DrawLifts(bool fill);	// where each func_plat travels to
	void	DrawTrainPaths();		// func_train / path_corner chains
	void	DrawMonsterHulls();		// monster_* hull, facing and sight cone
	void	DrawPushArcs();			// where each trigger_push throws the player
	void	DrawArrayGhosts(bool fill);	// the copies Array > Stairs would make
	void	DrawBridgeGhosts(bool fill);	// the segments Array > Bridge would make
	void	GLSelectionColor();
	void	GLSelectionColorAlpha(float alpha);
	void	Text(const char* str, int x, int y);
};

#endif
