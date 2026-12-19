#pragma once
// safe map saving: write to a temp file, keep rolling backups, swap in place;
// autosave side files and their recovery prompt
#include <string>
#include <filesystem>
#include <ctime>
#include <sys/stat.h>

namespace SafeSave
{
	inline std::string BackupName(const std::string &f, int i) { return f + ".bak" + std::to_string(i); }

	// file.bak1 is the newest; the oldest beyond n falls off
	inline void RotateBackups(const std::string &f, int n)
	{
		std::error_code ec;
		if (n <= 0 || !std::filesystem::exists(f, ec))
			return;
		std::filesystem::remove(BackupName(f, n), ec);
		for (int i = n - 1; i >= 1; i--)
			if (std::filesystem::exists(BackupName(f, i), ec))
				std::filesystem::rename(BackupName(f, i), BackupName(f, i + 1), ec);
		std::filesystem::copy_file(f, BackupName(f, 1), std::filesystem::copy_options::overwrite_existing, ec);
	}

	inline bool Replace(const std::string &tmp, const std::string &dest)
	{
		return MoveFileExA(tmp.c_str(), dest.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
	}

	inline void Remove(const std::string &f)
	{
		std::error_code ec;
		if (!f.empty())
			std::filesystem::remove(f, ec);
	}

	// where the autosave of a map goes: beside the map, or the project's file for an unnamed one
	inline std::string AutosavePath(bool hasName, const std::string &name, const std::string &projectFile)
	{
		return hasName ? name + ".autosave" : projectFile;
	}

	inline time_t MTime(const std::string &f)
	{
		struct stat st;
		if (stat(f.c_str(), &st) != 0)
			return 0;
		return st.st_mtime;
	}

	inline std::string TimeText(time_t t)
	{
		char buf[32] = "";
		struct tm *lt = localtime(&t);
		if (lt)
			strftime(buf, sizeof(buf), "%H:%M", lt);
		return buf;
	}
}
