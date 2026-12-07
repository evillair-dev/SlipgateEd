//==============================
//	EntFilter.h
//	View > Filter: one toggle per entity category (the class name up to the first underscore: func, info,
//	item, monster...), worked out from the loaded entity definitions. Small categories fold into "Others"
//==============================
#pragma once
#include <windows.h>

namespace EntFilter
{
	const int FIRST_ID = 53000;		// menu command ids of the category toggles
	const int MAX_CATS = 40;
	void Apply();					// after the defs are loaded or a toggle changed: marks the hidden classes
	void FillMenu(HMENU menu);		// (re)builds the category items where the placeholder / old items are
	bool Command(int id);			// a category toggle was picked; false if id isn't one
}
