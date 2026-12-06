//==============================
//	mru.h
//
//	recent files in the File menu, kept in the registry as File1..File9
//==============================
#ifndef __MRU_H__
#define __MRU_H__

#define IDMRU		8000	// separator; the files are IDMRU+1 .. IDMRU+MRU_STORED
#define MRU_SHOWN	6		// listed in the menu
#define MRU_STORED	9		// remembered

namespace Mru
{
	void	Load(const char *regKey);
	void	Save(const char *regKey);
	void	Add(const std::string &path);		// to the top, or moved there
	bool	Get(int n, std::string &path);		// n counts from 1
	void	Remove(int n);
	void	PlaceInMenu(HMENU menu, UINT beforeId);
}

#endif
