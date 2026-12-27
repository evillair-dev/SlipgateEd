//==============================
//	ExtCmd_Debug.cpp
//==============================
// Tools > Dump Selection to Console (Ctrl+Alt+Shift+D): prints the editor state
// useful for a bug report (version, map, selection, keyvalues, camera) to the
// console AND the clipboard. Also the example of using Ext::Reg.

#include "pre.h"
#include "qe3.h"
#include "ExtCmd.h"
#include "map.h"
#include "select.h"
#include "entity.h"
#include "brush.h"
#include "EPair.h"
#include "Command.h"
#include "CameraView.h"
#include "Log.h"
#include <string>
#include <cstdio>

static void CopyText(const std::string &text)
{
	if (!OpenClipboard(g_hwndMain))
		return;
	EmptyClipboard();
	HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, text.size() + 1);
	if (mem)
	{
		memcpy(GlobalLock(mem), text.c_str(), text.size() + 1);
		GlobalUnlock(mem);
		SetClipboardData(CF_TEXT, mem);
	}
	CloseClipboard();
}

static std::string V3(const vec3 &v)
{
	char b[96];
	snprintf(b, sizeof(b), "%g %g %g", v[0], v[1], v[2]);
	return b;
}

static void DumpEntity(std::string &out, Entity *e)
{
	out += "  entity " + e->GetKeyValue("classname") + (e->IsWorld() ? " (world)" : e->IsPoint() ? " (point)" : " (brush)") + "\n";
	for (EPair *ep = e->GetFirstEPair(); ep; ep = ep->next)
		out += "    \"" + ep->GetKey() + "\" \"" + ep->GetValue() + "\"\n";
}

static void DumpSelection()
{
	std::string out;
	char b[256];

	out += std::string("Slipgate ") + QE_VERSION_STRING + "\n";
	out += "map: " + (g_map.name.empty() ? std::string("(unnamed)") : g_map.name)
		+ (g_map.valve220 ? " [valve220]" : " [quake]") + "\n";
	snprintf(b, sizeof(b), "brushes %d, entities %d, textures %d, grid %g, undo %s, redo %s\n",
		g_map.numBrushes, g_map.numEntities, g_map.CountTextures(), g_qeglobals.d_nGridSize,
		g_cmdQueue.CanUndo() ? "yes" : "no", g_cmdQueue.CanRedo() ? "yes" : "no");
	out += b;
	out += "camera: origin " + V3(g_vCamera.GetOrigin()) + ", angles " + V3(g_vCamera.GetAngles()) + "\n";

	const char *mode = Selection::g_selMode == sel_face ? "face" : Selection::g_selMode == sel_component ? "component" : "brush";
	snprintf(b, sizeof(b), "selection: mode %s, %d brushes, %d faces\n", mode, Selection::NumBrushes(), Selection::NumFaces());
	out += b;

	Entity *lastOwner = nullptr;
	int shown = 0;
	const int maxShown = 24;	// keep the report readable
	for (Brush *br = g_brSelectedBrushes.Next(); br != &g_brSelectedBrushes; br = br->Next())
	{
		if (++shown > maxShown)
			continue;
		snprintf(b, sizeof(b), "  brush: %d faces, mins %s maxs %s, layer %d, group %d, owner %s\n",
			br->NumFaces(), V3(br->mins).c_str(), V3(br->maxs).c_str(), br->layer, br->group,
			br->owner ? br->owner->GetKeyValue("classname").c_str() : "none");
		out += b;
		if (br->owner && br->owner != lastOwner)
		{
			DumpEntity(out, br->owner);
			lastOwner = br->owner;
		}
	}
	if (shown > maxShown)
	{
		snprintf(b, sizeof(b), "  ... and %d more brushes\n", shown - maxShown);
		out += b;
	}
	if (Selection::IsEmpty())
		out += "  (nothing selected)\n";

	Log::Print((out + "\n").c_str());
	CopyText(out);
	Log::Print("(copied to clipboard)\n");
}

static Ext::Reg s_dump({ "Tools", "Dump Selection to Console", "Ctrl+Alt+Shift+D", DumpSelection, nullptr });
