#include "pre.h"
#include "IO.h"
#include <filesystem>

std::string IO::GetAppPath()
{
	std::error_code ec;
	return std::filesystem::current_path(ec).string();
}

bool IO::FileExists(const std::string& f)
{
	std::error_code ec;
	if (std::filesystem::is_directory(f, ec))
		return false;
	return std::filesystem::exists(f, ec);
}

bool IO::FileExists(const std::string& dir, const std::string& f)
{
	auto p = std::filesystem::path(dir) / f;
	std::error_code ec;
	return std::filesystem::exists(p, ec);
}

bool IO::FileWithExtensionExists(const std::string& path)
{
	auto p = std::filesystem::path(path);
	std::string dir = p.parent_path().string();
	std::string ext = p.extension().string();
	return FileWithExtensionExists(dir,ext);
}

bool IO::FileWithExtensionExists(const std::string& dir, const std::string& ext)
{
	// a missing, empty or unreadable directory just has no such file
	if (dir.empty() || ext.empty())
		return false;
	std::string dext = ext[0] != '.' ? "." + ext : ext;

	std::error_code ec;
	std::filesystem::directory_iterator it(std::filesystem::path(dir), ec), end;
	for (; !ec && it != end; it.increment(ec))
	{
		if (it->path().extension().string() == dext)
			return true;
	}
	return false;
}

bool IO::DirExists(const std::string& d)
{
	std::error_code ec;
	if (!std::filesystem::is_directory(d, ec))
		return false;
	return std::filesystem::exists(d, ec);
}

std::string IO::ChangeExtension(const std::string& path, const char* ext)
{
	auto p = std::filesystem::path(path);
	p.replace_extension(ext);
	return p.string();
}

std::string IO::FileName(const std::string& path)
{
	auto p = std::filesystem::path(path);
	return p.filename().string();
}

bool IO::IsPathAbsolute(const std::string& path)
{
	auto p = std::filesystem::path(path);
	return p.is_absolute();
}

int IO::AllWithWildcard(const std::string& path, std::list<std::string>& out)
{
	auto p = std::filesystem::path(path);
	std::string dir = p.parent_path().string();
	std::string ext = p.extension().string();

	return AllWithExtension(dir, ext, out);
}

int IO::AllWithExtension(const std::string_view& dir, const std::string_view& ext, std::list<std::string>& out)
{
	int i = 0;
	if (dir.empty())
		return 0;
	std::error_code ec;
	std::filesystem::directory_iterator it(std::filesystem::path(dir), ec), end;
	for (; !ec && it != end; it.increment(ec))
	{
		if (it->path().extension() == ext)
		{
			out.push_back(it->path().string());
			++i;
		}
	}
	return i;
}

void IO::RenameFile(const std::string& from, const std::string& to)
{
	std::error_code ec;
	if (FileExists(to))
		std::filesystem::remove(to, ec);
	std::filesystem::rename(from, to, ec);
}