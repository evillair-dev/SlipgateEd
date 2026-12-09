#include <GL/glew.h>

#include "pre.h"
#include "cfgvars.h"
#include "GLTexture.h"

const int g_textureModes[] =
{
	GL_NEAREST,
	GL_NEAREST_MIPMAP_NEAREST,
	GL_NEAREST_MIPMAP_LINEAR,
	GL_LINEAR,
	GL_LINEAR_MIPMAP_NEAREST,
	GL_LINEAR_MIPMAP_LINEAR
};


// GL entry points past 1.1 are null until glewInit(), and without a current context nothing works
bool GLTexture::Ready()
{
	return glGenerateMipmap != nullptr && wglGetCurrentContext() != NULL;
}

void GLTexture::Make(int w, int h, const char* texData)
{
	if (!Ready())
	{
		pendW = w;
		pendH = h;
		pending.clear();
		if (texData)
			pending.assign(texData, texData + (size_t)w * h * 4);
		wantUpload = true;
		return;
	}
	Upload(w, h, texData);
}

void GLTexture::Upload(int w, int h, const char* texData)
{
	glGenTextures(1, &n);

	Bind();

	SetMode(g_cfgUI.TextureMode);

	glTexImage2D(GL_TEXTURE_2D, 0, alpha ? GL_RGBA : 3, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, texData);
	glGenerateMipmap(GL_TEXTURE_2D);

	Unbind();
}

void GLTexture::SetMode(const int mode)
{
	if (!Ready())
		return;	// the mode is applied when the pixels are uploaded
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, g_textureModes[mode]);

	switch (g_textureModes[mode])
	{
		case GL_NEAREST:
		case GL_NEAREST_MIPMAP_NEAREST:
		case GL_NEAREST_MIPMAP_LINEAR:
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
			break;
		case GL_LINEAR:
		case GL_LINEAR_MIPMAP_NEAREST:
		case GL_LINEAR_MIPMAP_LINEAR:
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
			break;
	}

	// anisotropic filtering keeps surfaces seen at a grazing angle sharp
	if (GLEW_EXT_texture_filter_anisotropic)
	{
		GLfloat most = 1;
		glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT, &most);
		GLfloat want = (GLfloat)(g_cfgUI.Anisotropy < 1 ? 1 : g_cfgUI.Anisotropy);
		if (g_textureModes[mode] == GL_NEAREST_MIPMAP_NEAREST || g_textureModes[mode] == GL_NEAREST || g_textureModes[mode] == GL_LINEAR)
			want = 1;	// retro keeps its hard mip steps; the others have no mips to sharpen
		glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, want < most ? want : most);
	}
}

GLTexture::~GLTexture()
{
	if (n != (unsigned)-1 && n && Ready())
		glDeleteTextures(1, &n);
}

void GLTexture::Bind()
{
	if (wantUpload)
	{
		if (!Ready())
			return;
		wantUpload = false;
		Upload(pendW, pendH, pending.empty() ? nullptr : pending.data());
		pending.clear();
		pending.shrink_to_fit();
	}
	if (n != (unsigned)-1 && Ready())
		glBindTexture(GL_TEXTURE_2D, n);
}

void GLTexture::Unbind()
{
	if (Ready())
		glBindTexture(GL_TEXTURE_2D, 0);
}
