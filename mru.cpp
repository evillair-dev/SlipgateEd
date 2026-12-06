//==============================
//	mru.cpp
//
//	recent files in the File menu
//==============================

#include "pre.h"
#include "mru.h"

static std::vector<std::string> g_mruFiles;	// newest first

void Mru::Load(const char *regKey)
{
	g_mruFiles.clear();
	HKEY key;
	if (RegOpenKeyExA(HKEY_CURRENT_USER, regKey, 0, KEY_READ, &key) != ERROR_SUCCESS)
		return;
	for (int i = 1; i <= MRU_STORED; i++)
	{
		char name[16], buf[MAX_PATH + 1] = {};
		DWORD size = MAX_PATH, type = 0;
		wsprintfA(name, "File%d", i);
		if (RegQueryValueExA(key, name, NULL, &type, (LPBYTE)buf, &size) != ERROR_SUCCESS || type != REG_SZ)
			break;
		buf[size < MAX_PATH ? size : MAX_PATH] = 0;
		if (!buf[0])
			break;
		g_mruFiles.push_back(buf);
	}
	RegCloseKey(key);
}

void Mru::Save(const char *regKey)
{
	HKEY key;
	if (RegCreateKeyExA(HKEY_CURRENT_USER, regKey, 0, NULL, REG_OPTION_NON_VOLATILE, KEY_WRITE, NULL, &key, NULL) != ERROR_SUCCESS)
		return;
	for (int i = 1; i <= MRU_STORED; i++)
	{
		char name[16];
		wsprintfA(name, "File%d", i);
		const std::string s = i <= (int)g_mruFiles.size() ? g_mruFiles[i - 1] : std::string();
		RegSetValueExA(key, name, 0, REG_SZ, (const BYTE*)s.c_str(), (DWORD)s.size() + 1);
	}
	RegCloseKey(key);
}

void Mru::Add(const std::string &path)
{
	if (path.empty())
		return;
	for (auto it = g_mruFiles.begin(); it != g_mruFiles.end(); ++it)
	{
		if (!_stricmp(it->c_str(), path.c_str()))
		{
			g_mruFiles.erase(it);
			break;
		}
	}
	g_mruFiles.insert(g_mruFiles.begin(), path);
	if (g_mruFiles.size() > MRU_STORED)
		g_mruFiles.resize(MRU_STORED);
}

bool Mru::Get(int n, std::string &path)
{
	if (n < 1 || n > (int)g_mruFiles.size())
		return false;
	path = g_mruFiles[n - 1];
	return true;
}

void Mru::Remove(int n)
{
	if (n >= 1 && n <= (int)g_mruFiles.size())
		g_mruFiles.erase(g_mruFiles.begin() + (n - 1));
}

// the files, then a separator, just above beforeId
void Mru::PlaceInMenu(HMENU menu, UINT beforeId)
{
	if (!menu)
		return;
	for (int i = 0; i <= MRU_STORED; i++)
		RemoveMenu(menu, IDMRU + i, MF_BYCOMMAND);
	if (g_mruFiles.empty())
		return;
	InsertMenuA(menu, beforeId, MF_BYCOMMAND | MF_SEPARATOR, IDMRU, NULL);
	int shown = min((int)g_mruFiles.size(), MRU_SHOWN);
	for (int i = 0; i < shown; i++)
	{
		std::string label = "&" + std::to_string(i + 1) + " " + g_mruFiles[i];
		InsertMenuA(menu, IDMRU, MF_BYCOMMAND | MF_STRING, IDMRU + i + 1, label.c_str());
	}
}
