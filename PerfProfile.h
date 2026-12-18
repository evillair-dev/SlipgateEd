#pragma once
// Prefs > Rendering > Performance: Low / Medium / High set the speed-related 3D settings together.
// The level is not stored: Prefs shows the level the current settings match, or Custom.
// On the first run (no settings file yet) a level is picked from the GPU name.

// include after qe3.h
#include <string>
#include <cctype>

extern bool g_bBoxEntities;	// View > Toggle > Show Entities as Boxes (brush.cpp)
extern bool g_bAnimModels;	// View > Toggle > Animate Models (brush.cpp)
extern bool g_perfFirstRun;	// config.cpp: no settings file was found at startup

namespace Perf
{
	enum { Custom = -1, Low = 0, Medium = 1, High = 2 };

	inline const char *Name(int level)
	{
		static const char *const names[] = { "Low", "Medium", "High" };
		return level >= Low && level <= High ? names[level] : "Custom";
	}

	// the speed-related settings, as one level sets them
	struct values_t
	{
		int enhanced, shadows, msaa, aniso, ghostAnim, autoOff;
		bool animTex, animModels, boxes;
	};

	inline values_t Values(int level)
	{
		switch (level)
		{
		// Low: no lighting, entities as boxes. Medium: lighting and models, nothing animates. High: everything
		case Low:		return { 0, 0, 0, 1, 0, 1, false, false, true };
		case Medium:	return { 1, 1, 2, 4, 0, 1, false, false, false };
		default:		return { 1, 2, 4, 16, 1, 1, true, true, false };
		}
	}

	// the level these settings match, or Custom
	inline int Match(const values_t &v)
	{
		for (int l = Low; l <= High; l++)
		{
			const values_t w = Values(l);
			if ((v.enhanced != 0) == (w.enhanced != 0) && v.shadows == w.shadows && v.msaa == w.msaa
				&& v.aniso == w.aniso && (v.ghostAnim != 0) == (w.ghostAnim != 0) && (v.autoOff != 0) == (w.autoOff != 0)
				&& v.animTex == w.animTex && v.animModels == w.animModels && v.boxes == w.boxes)
				return l;
		}
		return Custom;
	}

	inline void ToUI(qecfgUI_t &ui, int level)
	{
		const values_t v = Values(level);
		ui.EnhancedLighting = v.enhanced;
		if (v.enhanced && ui.LightPreview <= 0)
			ui.LightPreview = 50;	// the preview slider was Off: the lighting would show nothing
		ui.LightShadows = v.shadows;
		ui.Antialiasing = v.msaa;
		ui.Anisotropy = v.aniso;
		ui.GhostAnim = v.ghostAnim;
		ui.LightAutoOff = v.autoOff;
	}

	// the View > Toggle switches kept in the registry
	inline void SetToggles(bool tex, bool models, bool boxes)
	{
		g_bBoxEntities = boxes;
		Sys_RegistrySaveInfo("BoxEntities", &g_bBoxEntities, sizeof(g_bBoxEntities));
		Textures::animate = tex;
		Sys_RegistrySaveInfo("AnimTextures", &Textures::animate, sizeof(Textures::animate));
		g_bAnimModels = models;
		Sys_RegistrySaveInfo("AnimModels", &g_bAnimModels, sizeof(g_bAnimModels));
	}

	// a level for this GPU: software OpenGL Low, integrated graphics Medium, NVIDIA and AMD cards High
	inline int Guess(const char *renderer, const char *vendor)
	{
		std::string r = std::string(renderer ? renderer : "") + " " + (vendor ? vendor : "");
		for (char &c : r)
			c = (char)tolower((unsigned char)c);
		auto has = [&](const char *s) { return r.find(s) != std::string::npos; };
		for (const char *s : { "gdi generic", "llvmpipe", "softpipe", "swiftshader", "basic render", "software" })
			if (has(s))
				return Low;
		// AMD APUs: "AMD Radeon(TM) Graphics", "Radeon Vega 8 Graphics", "Radeon 780M"
		if (has("radeon(tm) graphics") || has("radeon graphics") || has("vega 3") || has("vega 6") || has("vega 8")
			|| has("vega 10") || has("vega 11") || has("680m") || has("760m") || has("780m") || has("890m"))
			return Medium;
		if (has("intel") || has("mali") || has("adreno") || has("qualcomm") || has("powervr"))
			return Medium;
		if (has("nvidia") || has("geforce") || has("quadro") || has("rtx") || has("radeon") || has("amd") || has("ati "))
			return High;
		return Medium;
	}

	// startup, once the GL context exists: on a first run pick the level for this GPU
	inline void FirstRun(const char *renderer, const char *vendor)
	{
		if (!g_perfFirstRun)
			return;
		g_perfFirstRun = false;
		const int level = Guess(renderer, vendor);
		ToUI(g_cfgUI, level);
		const values_t v = Values(level);
		SetToggles(v.animTex, v.animModels, v.boxes);	// Game View is never switched on here
		g_qeconfig.Save();
		Log::Print(_S("Performance: %s (%s). Change it in Preferences > Rendering. Antialiasing applies after a restart.\n")
			<< Name(level) << (renderer ? renderer : "?"));
	}
}
