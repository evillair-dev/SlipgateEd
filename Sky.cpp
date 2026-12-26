//==============================
//	Sky.cpp
//==============================

#include "pre.h"
#include "AnimClock.h"
#include "qe3.h"
#include "map.h"
#include "entity.h"
#include "cfgvars.h"
#include "Texture.h"
#include "textures.h"
#include "Models.h"
#include "Log.h"
#include "QuickLight.h"
#include "Sky.h"

#include <algorithm>
#include <string>
#include <vector>

namespace Sky
{
	namespace
	{
		struct Image { int w = 0, h = 0; std::vector<unsigned char> rgb; };	// top row first

		// the engines' side names, in the order of the cube map's faces. The shader looks up (-y, z, x),
		// which puts every side the right way round without turning its pixels
		const char *const s_sides[6] = { "ft", "bk", "up", "dn", "rt", "lf" };

		bool active = false;			// inside a 3D view frame that shows the .LIT Preview
		glm::vec3 ray0, rayX, rayY;		// the view direction at the middle of the view, and its change to the right and top edge
		int viewW = 1, viewH = 1;
		glm::vec4 fog(0);				// colour and strength

		bool reload = true;
		std::string boxName, boxBase;	// what cube was made from
		GLuint cube = 0;				// 0 = no skybox: clouds

		struct Program { GLuint id = 0; bool failed = false; GLint ray0, rayX, rayY, view, fog, scroll; } boxProg, cloudProg;

		// uncompressed and RLE, true colour, grey and paletted
		bool ReadTga(const std::vector<char> &file, Image &img)
		{
			const unsigned char *d = (const unsigned char*)file.data();
			const size_t size = file.size();
			if (size < 18)
				return false;
			const int type = d[2] & 7, bpp = d[16], mapLen = d[5] | d[6] << 8, mapBpp = d[7];
			const bool rle = (d[2] & 8) != 0;
			const int w = d[12] | d[13] << 8, h = d[14] | d[15] << 8;
			if (w < 1 || h < 1 || w > 8192 || h > 8192 || type < 1 || type > 3)
				return false;
			if (type == 2 ? (bpp != 15 && bpp != 16 && bpp != 24 && bpp != 32) : bpp != 8)
				return false;
			size_t pos = 18 + (size_t)d[0];
			const size_t map = pos;
			const int mapFirst = d[3] | d[4] << 8;
			if (d[1])
				pos += (size_t)mapLen * ((mapBpp + 7) / 8);
			if (type == 1 && (!d[1] || (mapBpp != 24 && mapBpp != 32)))
				return false;
			if (pos > size)
				return false;

			auto colour = [&](const unsigned char *p, unsigned char *out) -> bool
			{
				if (type == 3)
					out[0] = out[1] = out[2] = p[0];
				else if (type == 1)
				{
					const int i = p[0] - mapFirst;
					if (i < 0 || i >= mapLen)
						return false;
					const unsigned char *c = d + map + (size_t)i * (mapBpp / 8);
					out[0] = c[2]; out[1] = c[1]; out[2] = c[0];
				}
				else if (bpp <= 16)
				{
					const int v = p[0] | p[1] << 8;
					out[0] = (unsigned char)((v >> 10 & 31) * 255 / 31);
					out[1] = (unsigned char)((v >> 5 & 31) * 255 / 31);
					out[2] = (unsigned char)((v & 31) * 255 / 31);
				}
				else
				{
					out[0] = p[2]; out[1] = p[1]; out[2] = p[0];
				}
				return true;
			};

			const size_t step = (bpp + 7) / 8, count = (size_t)w * h;
			const bool topFirst = (d[17] & 0x20) != 0, rightFirst = (d[17] & 0x10) != 0;
			img.w = w;
			img.h = h;
			img.rgb.assign(count * 3, 0);
			auto put = [&](size_t i, const unsigned char *c)
			{
				const size_t x = i % w, y = i / w;
				memcpy(&img.rgb[((topFirst ? y : h - 1 - y) * w + (rightFirst ? w - 1 - x : x)) * 3], c, 3);
			};
			unsigned char c[3] = { 0, 0, 0 };
			for (size_t i = 0; i < count; )
			{
				size_t run = 1;
				bool same = false;
				if (rle)
				{
					if (pos >= size)
						return false;
					same = (d[pos] & 0x80) != 0;
					run = (d[pos++] & 0x7f) + 1;
				}
				for (size_t k = 0; k < run && i < count; k++, i++)
				{
					if (!same || k == 0)
					{
						if (step > size - pos || !colour(d + pos, c))
							return false;
						pos += step;
					}
					put(i, c);
				}
			}
			return true;
		}

		// the worldspawn key, by the names the engines know
		std::string MapSky()
		{
			if (g_map.world)
				for (const char *key : { "sky", "_sky", "skyname", "qlsky" })
				{
					const std::string v = g_map.world->GetKeyValue(key);
					if (!v.empty())
						return v;
				}
			return "";
		}

		void LoadBox()
		{
			if (cube)
				glDeleteTextures(1, &cube);
			cube = 0;
			if (boxName.empty())
				return;

			Image side[6];
			std::string missing;
			int found = 0, n = 1;
			for (int i = 0; i < 6; i++)
			{
				std::vector<char> file;
				if (Models::ReadGameFile(boxBase, "gfx/env/" + boxName + s_sides[i] + ".tga", file) && ReadTga(file, side[i]))
				{
					found++;
					n = std::max(n, std::max(side[i].w, side[i].h));
				}
				else
				{
					side[i] = Image();
					missing += std::string(missing.empty() ? "" : ", ") + s_sides[i];
				}
			}
			if (!found)
			{
				Log::Print(("Sky \"" + boxName + "\": no usable gfx\\env\\" + boxName + "*.tga, showing the clouds\n").c_str());
				return;
			}
			if (!missing.empty())
				Log::Print(("Sky \"" + boxName + "\": these sides are missing or unreadable, shown black: " + missing + "\n").c_str());

			// a cube map wants six squares of one size
			GLint most = 1024;
			glGetIntegerv(GL_MAX_CUBE_MAP_TEXTURE_SIZE, &most);
			n = std::min(n, (int)most);
			glGenTextures(1, &cube);
			glBindTexture(GL_TEXTURE_CUBE_MAP, cube);
			glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
			std::vector<unsigned char> scaled;
			for (int i = 0; i < 6; i++)
			{
				const Image &im = side[i];
				const unsigned char *px = im.rgb.data();
				if (im.w != n || im.h != n)
				{
					scaled.assign((size_t)n * n * 3, 0);
					if (im.w)
						for (int y = 0; y < n; y++)
							for (int x = 0; x < n; x++)
								memcpy(&scaled[((size_t)y * n + x) * 3], &im.rgb[((size_t)((long long)y * im.h / n) * im.w + (size_t)((long long)x * im.w / n)) * 3], 3);
					px = scaled.data();
				}
				glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + i, 0, GL_RGB, n, n, 0, GL_RGB, GL_UNSIGNED_BYTE, px);
			}
			glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
			glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
			glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
			glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
			glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
			glGenerateMipmap(GL_TEXTURE_CUBE_MAP);
			glBindTexture(GL_TEXTURE_CUBE_MAP, 0);
		}

		GLuint Compile(GLenum type, const std::string &src)
		{
			const char *s = src.c_str();
			GLuint sh = glCreateShader(type);
			glShaderSource(sh, 1, &s, nullptr);
			glCompileShader(sh);
			GLint ok = 0;
			glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
			if (!ok)
			{
				char log[1024] = "";
				glGetShaderInfoLog(sh, sizeof(log), nullptr, log);
				Log::Print((std::string("Sky shader: ") + log + "\n").c_str());
				glDeleteShader(sh);
				return 0;
			}
			return sh;
		}

		bool MakeProgram(Program &p, const char *body)
		{
			if (p.id)
				return true;
			if (p.failed)
				return false;
			// the direction comes from the pixel, not the face, so the sky stays put while a brush is dragged
			const GLuint v = Compile(GL_VERTEX_SHADER, "#version 120\nvoid main() { gl_Position = ftransform(); }\n");
			const GLuint f = Compile(GL_FRAGMENT_SHADER, std::string(
				"#version 120\n"
				"uniform vec3 uRay0, uRayX, uRayY;\n"
				"uniform vec2 uView, uScroll;\n"
				"uniform vec4 uFog;\n") + body +
				"void main() {\n"
				"	vec2 p = gl_FragCoord.xy / uView * 2.0 - 1.0;\n"
				"	gl_FragColor = vec4(mix(sky(uRay0 + p.x * uRayX + p.y * uRayY), uFog.rgb, uFog.a), 1.0);\n"
				"}\n");
			if (v && f)
			{
				const GLuint id = glCreateProgram();
				glAttachShader(id, v);
				glAttachShader(id, f);
				glLinkProgram(id);
				GLint ok = 0;
				glGetProgramiv(id, GL_LINK_STATUS, &ok);
				if (ok)
				{
					p.id = id;
					p.ray0 = glGetUniformLocation(id, "uRay0");
					p.rayX = glGetUniformLocation(id, "uRayX");
					p.rayY = glGetUniformLocation(id, "uRayY");
					p.view = glGetUniformLocation(id, "uView");
					p.fog = glGetUniformLocation(id, "uFog");
					p.scroll = glGetUniformLocation(id, "uScroll");
					glUseProgram(id);
					glUniform1i(glGetUniformLocation(id, "uTex"), 0);
					glUniform1i(glGetUniformLocation(id, "uFront"), 1);
					glUseProgram(0);
				}
				else
				{
					Log::Print("Sky shader: link failed\n");
					glDeleteProgram(id);
				}
			}
			if (v) glDeleteShader(v);
			if (f) glDeleteShader(f);
			p.failed = !p.id;	// don't try again every frame
			return p.id != 0;
		}

		const char *const s_boxBody =
			"uniform samplerCube uTex;\n"
			"vec3 sky(vec3 d) { return textureCube(uTex, vec3(-d.y, d.z, d.x)).rgb; }\n";
		// Quake's dome: flattened three times, a layer repeats every 128 units on it. The see-through texels are black,
		// so the filtered front layer is already weighted by its alpha
		const char *const s_cloudBody =
			"uniform sampler2D uTex, uFront;\n"
			"vec3 sky(vec3 d) {\n"
			"	d.z *= 3.0;\n"
			"	vec2 st = d.xy * (378.0 / 128.0 / length(d));\n"
			"	vec4 f = texture2D(uFront, st + uScroll.y);\n"
			"	return texture2D(uTex, st + uScroll.x).rgb * (1.0 - f.a) + f.rgb;\n"
			"}\n";
	}

	void Reload() { reload = true; }

	void BeginFrame(const glm::mat4 &view, const glm::vec3 &eye, int width, int height)
	{
		active = QuickLight::enabled && QuickLight::Loaded() && g_cfgUI.DrawMode == CD_TEXTURED && glCreateShader && glActiveTexture && glGenerateMipmap;
		if (!active)
			return;

		viewW = std::max(1, width);
		viewH = std::max(1, height);
		const glm::dmat4 inv = glm::inverse(glm::dmat4(view));
		auto ray = [&](double x, double y)
		{
			const glm::dvec4 p = inv * glm::dvec4(x, y, 0.5, 1.0);
			return glm::dvec3(p) / p.w - glm::dvec3(eye);
		};
		const glm::dvec3 mid = ray(0, 0);
		const double scale = 1.0 / std::max(1e-9, glm::length(mid));	// near 1, so the shader's floats keep their precision
		ray0 = glm::vec3(mid * scale);
		rayX = glm::vec3((ray(1, 0) - mid) * scale);
		rayY = glm::vec3((ray(0, 1) - mid) * scale);

		// the map's fog lies over the sky at one strength, 0.5 unless the map says otherwise ("skyfog")
		fog = glm::vec4(0);
		if (g_cfgUI.FogOn && g_map.world)
		{
			float dens = 0, r = 0.5f, g = 0.5f, b = 0.5f;
			if (sscanf(g_map.world->GetKeyValue("fog").c_str(), "%f %f %f %f", &dens, &r, &g, &b) >= 1 && dens > 0)
			{
				const std::string k = g_map.world->GetKeyValue("skyfog");
				fog = glm::vec4(r, g, b, k.empty() ? 0.5f : glm::clamp((float)atof(k.c_str()), 0.0f, 1.0f));
			}
		}

		const std::string name = MapSky();
		if (reload || name != boxName || g_project.basePath != boxBase)
		{
			reload = false;
			boxName = name;
			boxBase = g_project.basePath;
			LoadBox();
		}
	}

	void EndFrame() { active = false; }

	bool DrawFace(Texture *t, const std::vector<glm::vec3> &pts)
	{
		if (!active || !t || !(t->showflags & BFL_SKY) || pts.size() < 3)
			return false;
		if (!cube && !t->sky2)
			return false;	// no cloud layers in this texture
		Program &p = cube ? boxProg : cloudProg;
		if (!MakeProgram(p, cube ? s_boxBody : s_cloudBody))
			return false;

		const bool seamless = GLEW_VERSION_3_2 || GLEW_ARB_seamless_cube_map;
		glPushAttrib(GL_ENABLE_BIT);
		glDisable(GL_ALPHA_TEST);
		glDisable(GL_BLEND);
		glUseProgram(p.id);
		glUniform3f(p.ray0, ray0.x, ray0.y, ray0.z);
		glUniform3f(p.rayX, rayX.x, rayX.y, rayX.z);
		glUniform3f(p.rayY, rayY.x, rayY.y, rayY.z);
		glUniform2f(p.view, (float)viewW, (float)viewH);
		glUniform4f(p.fog, fog.r, fog.g, fog.b, fog.a);
		if (cube)
		{
			if (seamless)
				glEnable(GL_TEXTURE_CUBE_MAP_SEAMLESS);
			glBindTexture(GL_TEXTURE_CUBE_MAP, cube);
			glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, g_cfgUI.TextureMode < 3 ? GL_NEAREST : GL_LINEAR);	// as the wad textures
		}
		else
		{
			double tm = 0;
			if (Textures::animate)
			{
				tm = AnimTick() / 1000.0;
				Textures::animDrawn = true;
			}
			glUniform2f(p.scroll, (float)fmod(tm * 8.0 / 128.0, 1.0), (float)fmod(tm * 16.0 / 128.0, 1.0));
			glActiveTexture(GL_TEXTURE1);
			t->skyFront.Bind();
			glActiveTexture(GL_TEXTURE0);
			t->skyBack.Bind();
		}
		glBegin(GL_POLYGON);
		for (const glm::vec3 &v : pts)
			glVertex3f(v.x, v.y, v.z);
		glEnd();
		glUseProgram(0);
		if (cube)
		{
			glBindTexture(GL_TEXTURE_CUBE_MAP, 0);
			if (seamless)
				glDisable(GL_TEXTURE_CUBE_MAP_SEAMLESS);
		}
		else
		{
			glActiveTexture(GL_TEXTURE1);
			glBindTexture(GL_TEXTURE_2D, 0);
			glActiveTexture(GL_TEXTURE0);
		}
		glPopAttrib();
		return true;
	}
}
