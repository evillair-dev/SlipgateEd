//==============================
//	v_tex.cpp
//==============================

#include "pre.h"
#include "qe3.h"
#include "TextureGroup.h"
#include "TextureView.h"
#include "Tool.h"
#include "map.h"
#include "select.h"
#include <algorithm>


TextureView g_vTexture;
int g_texBarHeight = TEXBAR_FULL;

// "Recent" row at the top of the browser: the last textures picked, newest first.
// Kept by name, since wads can be reloaded under it; shown when grouped, with no search
static TextureGroup g_recentGroup;
static std::vector<std::string> g_recentNames;
static const size_t RECENT_MAX = 12;

static bool IsRecentGroup(const TextureGroup *tg) { return tg == &g_recentGroup; }

static void Recent_Add(const std::string &name)
{
	if (name.empty() || name == "none" || name[0] == '#')
		return;
	auto it = std::find(g_recentNames.begin(), g_recentNames.end(), name);
	if (it == g_recentNames.begin())
		return;	// already first
	if (it != g_recentNames.end())
		g_recentNames.erase(it);
	g_recentNames.insert(g_recentNames.begin(), name);
	if (g_recentNames.size() > RECENT_MAX)
		g_recentNames.resize(RECENT_MAX);
}

TextureView::TextureView() : 
	stale(true), scale(0.5f), 	// 50% until a map says otherwise
	scroll(0), layoutLength(0)
{
}

TextureView::~TextureView()
{
}

void TextureView::ResetScroll()
{
	scroll = 0;
}

void TextureView::Scroll(int dist, bool fast)
{
	float lscale = fast ? 4 : 1;

	scroll += dist * lscale;
	if (scroll < -layoutLength + height)
		scroll = -layoutLength + height;
	if (scroll > 0)
		scroll = 0;
}



/*
============================================================================

TEXTURE LAYOUT

cache texture window layout instead of rebuilding it every frame

	* top of the window is y=0, down is -y *

============================================================================
*/


static std::string Lower(std::string s)
{
	for (char &c : s)
		c = (char)tolower((unsigned char)c);
	return s;
}

void TextureView::SetSearch(const char *text)
{
	search = Lower(text);
	scroll = 0;
	stale = true;
}

void TextureView::SetOnlyGroup(const std::string &name)
{
	if (name == onlyGroup)
		return;
	onlyGroup = name;
	scroll = 0;
	stale = true;
}

void TextureView::SetSortByUsage(bool on)
{
	sortByUsage = on;
	scroll = 0;
	stale = true;
	SaveFilters();
}

void TextureView::ToggleGrouped()
{
	grouped = !grouped;
	scroll = 0;
	stale = true;
	SaveFilters();
}

void TextureView::SaveFilters()
{
	int flags = (sortByUsage ? 1 : 0) | (grouped ? 2 : 0) | (fixedSize ? 4 : 0);
	Sys_RegistrySaveInfo("TextureFilters", &flags, sizeof(flags));
}

void TextureView::LoadFilters()
{
	int flags;
	long size = sizeof(flags);
	if (!Sys_RegistryLoadInfo("TextureFilters", &flags, &size))
		return;
	sortByUsage = (flags & 1) != 0;
	grouped = (flags & 2) != 0;
	fixedSize = (flags & 4) != 0;
}

void TextureView::SetFixedSize(bool on)
{
	if (fixedSize == on)
		return;
	fixedSize = on;
	SaveFilters();
	stale = true;
}

/*
============
TextureView::CollectGroup

add a group's textures which pass the filters
============
*/
void TextureView::CollectGroup(TextureGroup &txGrp, std::vector<Texture*> &out)
{
	for (Texture *q = txGrp.first; q; q = q->next)
	{
		// skip stomped textures
		if (Textures::texMap[q->name] != q)
			continue;
		// don't bother with the blank broken texture
		if (q->name == "none")
			continue;
		if (g_cfgUI.HideUnusedTextures && !q->used)
			continue;
		if (!search.empty() && Lower(q->name).find(search) == std::string::npos)
			continue;
		out.push_back(q);
	}
}

// how many faces in the map wear each texture
static void CountUsage(Brush &list, std::map<const Texture*, int> &count)
{
	for (Brush *b = list.Next(); b && b != &list; b = b->Next())
		for (Face *f = b->faces; f; f = f->fnext)
			count[f->texdef.Tex()]++;
}

/*
============
TextureView::ArrangeGroup
============
*/
void TextureView::ArrangeGroup(TextureGroup &txGrp, std::vector<Texture*> &textures)
{
	if (textures.empty())
		return;		// nothing displayed, hide it

	if (sortByUsage && !IsRecentGroup(&txGrp))
	{
		std::map<const Texture*, int> count;
		CountUsage(g_map.brActive, count);
		CountUsage(g_brSelectedBrushes, count);
		std::stable_sort(textures.begin(), textures.end(),
			[&count](Texture *a, Texture *b) { return count[a] > count[b]; });
	}

	int		curX, curY, curRowHeight;

	layoutGroups.emplace_back();
	texWndGroup_t &twGrp = layoutGroups.back();
	twGrp.layout.reserve(textures.size());
	twGrp.tg = &txGrp;
	twGrp.tgID = txGrp.id;

	// title bar
	curX = MARGIN_X;
	curY = 0 - FONT_HEIGHT - 8;
	curRowHeight = 0;
	if (!grouped)
		curY = 0;	// no header

	for (Texture *q : textures)
	{
		// fixed size: the longest side fits a 128 square (times the size slider)
		float tw = q->width * scale, th = q->height * scale;
		if (fixedSize && q->width > 0 && q->height > 0)
		{
			float fit = 128 * scale / max(q->width, q->height);
			tw = q->width * fit;
			th = q->height * fit;
		}
		// go to the next row unless the texture is the first on the row
		if (curRowHeight)
		{
			if (curX + tw > width - MARGIN_X)
			{
				curX = MARGIN_X;
				curY -= curRowHeight + FONT_HEIGHT + 4;
				curRowHeight = 0;
			}
		}
		twGrp.layout.emplace_back(curX, curY, tw, th, q);

		// Is our texture larger than the row? If so, grow the row height to match it
		if (curRowHeight < th)	// sikk - Mouse Zoom Texture Window
			curRowHeight = th;	// sikk - Mouse Zoom Texture Window

		// never go less than 64, or the names get all crunched up
		curX += tw < 64 ? 64 : tw;	// sikk - Mouse Zoom Texture Window
		curX += MARGIN_X;
	}

	// new row
	twGrp.height = curRowHeight + FONT_HEIGHT + 12 - curY;
}

/*
============
TextureView::ArrangeGroup
============
*/
void TextureView::VertAlignGroups()
{
	int curY = -4;

	// a lone wad has nothing to collapse
	if (layoutGroups.size() == 1)
		layoutGroups.front().folded = false;

	for (auto twgIt = layoutGroups.begin(); twgIt != layoutGroups.end(); ++twgIt)
	{
		twgIt->top = curY;
		curY -= twgIt->folded ? FONT_HEIGHT * 2 : twgIt->height;
	}

	layoutLength = -curY + TEXBAR_HEIGHT;
}


/*
============
TextureView::Arrange
============
*/
void TextureView::Arrange()
{
	if (!stale) return;

	// remember which layoutgroups are folded
	std::vector<int> foldedGroups;

	if (layoutGroups.size() > 0)
	{
		foldedGroups.resize(layoutGroups.size());

		for (auto twgIt = layoutGroups.begin(); twgIt != layoutGroups.end(); ++twgIt)
		{
			if (!twgIt->folded) continue;
			// id is required to provide a soft (ie not pointer-based) link between layout and 
			// texturegroup. texturegroups can have been flushed & deleted by the time we get to
			// this point, so no twg->tg dereference is safe.
			// TODO: reevaluate now that flushing is gone
			foldedGroups.push_back(twgIt->tgID);
		}
	}

	layoutGroups.clear();
	std::vector<Texture*> textures;
	TextureGroup *first = nullptr;

	if (grouped && onlyGroup.empty() && search.empty() && !g_recentNames.empty())
	{
		g_recentGroup.name = "Recent";
		g_recentGroup.id = -2;	// keeps its fold state like a wad
		for (const std::string &n : g_recentNames)
		{
			auto tm = Textures::texMap.find(n);
			if (tm != Textures::texMap.end() && tm->second)
				textures.push_back(tm->second);
		}
		ArrangeGroup(g_recentGroup, textures);
		textures.clear();
	}
	for (auto tgIt = Textures::groups.begin(); tgIt != Textures::groups.end(); tgIt++)
	{
		if (!onlyGroup.empty() && (*tgIt)->name != onlyGroup)
			continue;
		if (grouped)
			textures.clear();
		CollectGroup(**tgIt, textures);
		if (grouped)
			ArrangeGroup(**tgIt, textures);
		else if (!first && !textures.empty())
			first = &**tgIt;
	}
	if (grouped)
		textures.clear();
	if (onlyGroup.empty())
		CollectGroup(Textures::group_unknown, textures);
	ArrangeGroup((grouped || !first) ? Textures::group_unknown : *first, textures);

	if (foldedGroups.size() > 0)
	{
		for (auto fgIt = foldedGroups.begin(); fgIt != foldedGroups.end(); ++fgIt)
		{
			for (auto twgIt = layoutGroups.begin(); twgIt != layoutGroups.end(); ++twgIt)
			{
				if (grouped && twgIt->tg->id == *fgIt)
					twgIt->folded = true;
			}
		}
	}

	VertAlignGroups();

	Scroll(0, false);	// snap back to bounds
	stale = false;
}

void TextureView::Refresh()
{
	stale = true;
}

/*
============
TextureView::Resize
============
*/
void TextureView::Resize(const int w, const int h)
{
	width = w;
	height = h;
	stale = true;
}


/*
==============
TextureView::SetScale
==============
*/
void TextureView::SetSize(float inscale)
{
	inscale = max(0.25f, min(8.0f, inscale));
	if (inscale == scale)
		return;
	scroll = (int)(scroll * inscale / scale);
	scale = inscale;
	stale = true;
}

void TextureView::Scale(float inscale)
{
	SetScale(scale * inscale);
}

void TextureView::SetScale(float inscale)
{
	char	texscalestring[128];
	Texture	*firsttexture;

	if (inscale > 8)
		inscale = 8;
	if (inscale < 0.25)
		inscale = 0.25f;

	// Find first visible texture with old scale and determine the y origin
	// that will place it at the top with the new scale
	texWndGroup_t *twg = nullptr;
	for (auto twgIt = layoutGroups.begin(); twgIt != layoutGroups.end(); ++twgIt)
	{
		for (auto twpIt = twgIt->layout.begin(); twpIt != twgIt->layout.end(); ++twpIt)
		{
			firsttexture = twpIt->tex;

			if (scale < inscale)
			{
				if ((twpIt->y - twpIt->h < scroll) && (twpIt->y > scroll - 64))
				{
					twg = &(*twgIt);
					break;
				}
			}
			else
			{
				if ((twpIt->y - twpIt->h - FONT_HEIGHT < scroll) && (twpIt->y > scroll - 64))
				{
					twg = &(*twgIt);
					break;
				}
			}
		}
		if (twg)
			break;
	}

	if (twg)
	{
		scale = inscale;
		stale = true;
		Arrange();

		for (auto twpIt = twg->layout.begin(); twpIt != twg->layout.end(); ++twpIt)
		{
			if (twpIt->tex == firsttexture)
			{
				scroll = twg->top + twpIt->y;
				break;
			}
		}
	}
	sprintf(texscalestring, "Texture scale: %3.0f%%", scale * 100.0f);
	WndMain_Status(texscalestring, 0);

	stale = true;
	Arrange();
}


/*
==============
TextureView::TexAtPos

gets the texture under the x y window position
==============
*/
Texture* TextureView::TexAtPos(int x, int y)
{
	Arrange();
	y += scroll;
	int cy;

	for (auto twgIt = layoutGroups.begin(); twgIt != layoutGroups.end(); ++twgIt)
	{
		if (twgIt->top - twgIt->height > y) continue;
		cy = y - twgIt->top + 4;
		if (twgIt->folded) continue;
		for (auto twpIt = twgIt->layout.begin(); twpIt != twgIt->layout.end(); ++twpIt)
		{
			if (x > twpIt->x && x - twpIt->x < twpIt->w	&&
				cy < twpIt->y && twpIt->y - cy < twpIt->h + FONT_HEIGHT)
			{
				return twpIt->tex;
			}
		}
	}
	return nullptr;
}


/*
==============
TextureView::FoldTextureGroup
==============
*/
bool TextureView::FoldTextureGroup(texWndGroup_t* grp)
{
	if (!grp) return false;

	grp->folded = !grp->folded;
	VertAlignGroups();
	Scroll(0, false);	// snap back to bounds

	WndMain_UpdateWindows(W_TEXTURE);
	return true;
}

bool TextureView::FoldTextureGroup(const int cx, const int cy)
{
	Arrange();
	texWndGroup_t* grp = LayoutGroupAtCursorPos(cx, cy);
	if (!grp || !grouped || layoutGroups.size() < 2) return false;

	return FoldTextureGroup(grp);
}


/*
==============
TextureView::LayoutGroupAtPos

gets the wad header under the x y window position
==============
*/
TextureView::texWndGroup_t* TextureView::LayoutGroupAtPos(int x, int y)
{
	Arrange();
	y += scroll;

	for (auto twgIt = layoutGroups.begin(); twgIt != layoutGroups.end(); ++twgIt)
	{
		if (y < twgIt->top && y > twgIt->top - 2 * FONT_HEIGHT)
			return &(*twgIt);
	}
	return nullptr;
}


/*
==============
TextureView::TexAtCursorPos

gets the texture currently under the cursor
==============
*/
Texture* TextureView::TexAtCursorPos(const int cx, const int cy)
{
	if (cy >= height - TEXBAR_HEIGHT) return nullptr;	// covered by the filter bar
	return TexAtPos(cx, -1 - cy);
}

TextureGroup * TextureView::TexGroupAtCursorPos(const int cx, const int cy)
{
	texWndGroup_t* lgap = LayoutGroupAtPos(cx, -1 - cy);
	if (!lgap) return nullptr;
	return lgap->tg;
}

/*
==============
TextureView::LayoutGroupAtCursorPos

gets the texture currently under the cursor
==============
*/
TextureView::texWndGroup_t* TextureView::LayoutGroupAtCursorPos(const int cx, const int cy)
{
	if (!grouped || cy >= height - TEXBAR_HEIGHT) return nullptr;
	return LayoutGroupAtPos(cx, -1 - cy);
}

/*
============
TextureView::UpdateStatus
============
*/
void TextureView::UpdateStatus(TexDef* texdef)
{
	WndMain_Status(_S("Selected texture: %s (%dx%d)") << texdef->Name()<<texdef->Tex()->width <<texdef->Tex()->height, 3);
}


TextureView::texWndItem_t* TextureView::GetItemForTexture(const Texture* tex)
{
	for (auto twgIt = layoutGroups.begin(); twgIt != layoutGroups.end(); ++twgIt)
	{
		for (auto twpIt = twgIt->layout.begin(); twpIt != twgIt->layout.end(); ++twpIt)
		{
			if (twpIt->tex == tex)
			{
				return &(*twpIt);
			}
		}
	}
	return nullptr;
}

/*
============
TextureView::ChooseFirstTexture
============
*/
void TextureView::ChooseFirstTexture()
{
	Arrange();
	Texture* tex = nullptr;
	for (auto twgIt = layoutGroups.begin(); twgIt != layoutGroups.end(); ++twgIt)
	{
		if (twgIt->tg == &Textures::group_unknown || IsRecentGroup(twgIt->tg)) continue;
		
		tex = twgIt->tg->first;// layout.front().tex;
		break;
	}
	if (!tex) return;

	g_qeglobals.d_workTexDef.Set(tex);
	ChooseTexture(&g_qeglobals.d_workTexDef);
}

/*
============
TextureView::ChooseTexture
============
*/
void TextureView::ChooseTexture(TexDef *texdef)
{
	if (texdef->Name()[0] == '#')
	{
		Log::Warning("Cannot select an entity texture.");
		return;
	}
	g_qeglobals.d_workTexDef = *texdef;
	WndMain_UpdateWindows(W_TEXTURE | W_SURF);

	// scroll origin so the texture is completely on screen
	Texture* tx = texdef->Tex();
	Recent_Add(texdef->Name());
	stale = true;	// the Recent row changed
	Arrange();
	texWndItem_t* twi;

	// already on screen somewhere (its wad or the Recent row): leave the scroll alone
	for (auto twgIt = layoutGroups.begin(); twgIt != layoutGroups.end(); ++twgIt)
	{
		if (twgIt->folded)
			continue;
		for (auto twpIt = twgIt->layout.begin(); twpIt != twgIt->layout.end(); ++twpIt)
		{
			if (twpIt->tex != tx)
				continue;
			int top = twpIt->y + twgIt->top, bottom = top - (int)twpIt->h - 2 * FONT_HEIGHT;
			if (top <= scroll && bottom >= scroll - height + TEXBAR_HEIGHT)
			{
				UpdateStatus(texdef);
				return;
			}
		}
	}
	
	for (auto twgIt = layoutGroups.begin(); twgIt != layoutGroups.end(); ++twgIt)
	{
		if (IsRecentGroup(twgIt->tg))
			continue;	// scroll to the texture's own wad
		for (auto twpIt = twgIt->layout.begin(); twpIt != twgIt->layout.end(); ++twpIt)
		{
			if (twpIt->tex == tx)
			{
				twi = &(*twpIt);

				// unfurl it if it's folded up
				if (twgIt->folded) FoldTextureGroup(&(*twgIt));

				if (twi->y + twgIt->top > scroll)
				{
					scroll = twi->y + twgIt->top;
					WndMain_UpdateWindows(W_TEXTURE);
				}
				else if (twi->y + twgIt->top - twi->h - 2 * FONT_HEIGHT < scroll - height + TEXBAR_HEIGHT)
				{
					scroll = twi->y + twgIt->top - twi->h - 2 * FONT_HEIGHT + height - TEXBAR_HEIGHT;
					WndMain_UpdateWindows(W_TEXTURE);
				}
				UpdateStatus(texdef);
				return;
			}
		}
	}
	UpdateStatus(texdef);
	return;
}

/*
==============
texcmp
==============
*/
int texcmp(Texture* a, Texture* b)
{
	return (a->name < b->name);
}

