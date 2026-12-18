#pragma once

#include <functional>
#include <string>

class TextureGroup;

class WadReader
{
public:
	WadReader() {};
	~WadReader() {};

	TextureGroup* Read(const std::string& filename);
	// the textures inside a compiled map (BSP29 / BSP2 / 2PSB); want(lowercase name) picks which
	TextureGroup* ReadBsp(const std::string& filename, const std::function<bool(const std::string&)>& want, int& total, int& noPixels, std::string& why);
};

