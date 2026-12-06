//==============================
//	v_tex.h
//==============================
#ifndef __TEXTUREVIEW_H__
#define __TEXTUREVIEW_H__

#include "textures.h"
#include "DisplayView.h"
#include <vector>
#include <string>
#include <map>

#define	FONT_HEIGHT	12
#define MARGIN_X 8
#define TEXBAR_FULL 28		// filter bar fixed at the bottom of the window
extern int g_texBarHeight;	// 0 in the Textures tab, where the strip on top has the controls
#define TEXBAR_HEIGHT g_texBarHeight
#define TEXBTN_WIDTH 56
#define TEXBTN_STEP 60		// button i is at MARGIN_X + i * TEXBTN_STEP
enum { TEXBTN_USAGE, TEXBTN_GROUP, TEXBTN_USED, TEXBTN_COUNT };	// off = sorted by name
#define TEXSEARCH_X (MARGIN_X + TEXBTN_COUNT * TEXBTN_STEP)

class TextureView : public DisplayView
{
public:
	TextureView();
	~TextureView();

	// VIEW:
public:
	void	Arrange();
	void	Refresh();

	// filters
	void	SetSearch(const char *text);
	void	SetSortByUsage(bool on);
	void	ToggleGrouped();
	bool	SortByUsage() const { return sortByUsage; }
	bool	Grouped() const { return grouped; }
	void	LoadFilters();
	void	Resize(const int w, const int h);

	Texture *TexAtCursorPos(const int cx, const int cy);
	TextureGroup *TexGroupAtCursorPos(const int cx, const int cy);
	bool	FoldTextureGroup(const int cx, const int cy);

	void	SetScale(float inscale);
	void	SetSize(float inscale);		// from the size slider: keeps the scroll in proportion
	float	GetScale() const { return scale; }
	void	SetFixedSize(bool on);	// every preview fits the same square
	bool	FixedSize() const { return fixedSize; }
	void	SetOnlyGroup(const std::string &name);	// empty shows every group
	const std::string &OnlyGroup() const { return onlyGroup; }
	void	Scale(float inscale);
	void	Scroll(int dist, bool fast);
	void	ResetScroll();
	inline int GetScroll() { return scroll; }
	inline int ContentHeight() const { return layoutLength; }
	int		extraWidth = 0;		// window to the right of the view (under the scrollbar)

protected:
	friend class TexBrowserRenderer;
	struct texWndItem_t {
		texWndItem_t(int _x, int _y, float _w, float _h, Texture* _tex) : x(_x), y(_y), w(_w), h(_h), tex(_tex) {};
		int x, y;
		float w, h;
		Texture* tex;
	};
	struct texWndGroup_t {
		std::vector<texWndItem_t> layout;
		int height, top;
		bool folded;
		TextureGroup *tg;
		int tgID;
	};
	std::vector<texWndGroup_t> layoutGroups;

private:
	float	scale;
	int		scroll, layoutLength;	// height of layout in pixels
	bool	stale;	// layout is old and should be rebuilt before drawing

	bool	sortByUsage = false, grouped = true, fixedSize = false;
	std::string search;		// lowercase
	std::string onlyGroup;	// the group picked in the Textures tab list, empty for all
	void	SaveFilters();
	void	CollectGroup(TextureGroup &txGrp, std::vector<Texture*> &out);
	void	ArrangeGroup(TextureGroup &txGrp, std::vector<Texture*> &textures);
	void	VertAlignGroups();
	bool	FoldTextureGroup(texWndGroup_t *grp);
	void	UpdateStatus(TexDef* texdef);

	Texture* TexAtPos(int x, int y);
	texWndItem_t* GetItemForTexture(const Texture *tex);
	TextureView::texWndGroup_t *LayoutGroupAtCursorPos(const int cx, const int cy);
	TextureView::texWndGroup_t *LayoutGroupAtPos(int x, int y);

	// TOOL:
public:
	void	ChooseTexture(TexDef *texdef);
	void	ChooseFirstTexture();	// make 'getfirsttexture'
};


//========================================================================

extern TextureView g_vTexture;


#endif