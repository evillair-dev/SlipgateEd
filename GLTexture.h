#pragma once

#include <vector>

class GLTexture
{
public:
	GLTexture() {}
	~GLTexture();

	void Make(int w, int h, const char* texData);
	void SetMode(const int mode);

	void Bind();
	void Unbind();
	inline unsigned int TexNum() { return n; }
	bool alpha = false;	// keep the alpha channel ('{' fence textures); set before Make

private:
	unsigned int n = -1;

	// project setup can create textures (entity colours) before the GL context and
	// glew exist: then the pixels wait here and are uploaded the first time it's bound
	std::vector<char> pending;
	int pendW = 0, pendH = 0;
	bool wantUpload = false;
	static bool Ready();
	void Upload(int w, int h, const char* texData);
};

