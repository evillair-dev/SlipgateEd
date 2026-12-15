#include "pre.h"
#include "config.h"
#include "strlib.h"
//#include <cstdarg>
#include <fstream>
#include "WndConsole.h"
#include "qe3.h"
#include "Theme.h"

static std::ofstream g_logFile;
static bool g_warningOrError = false;

void Log::Init()
{
	g_warningOrError = false;

	if (g_cfgEditor.LogConsole)
	{
		std::string logPath;
		logPath = g_qePath + "\\sge.log";	// next to the settings: a relative name followed the working folder, which a file dialog (first-run Preferences) can move

		// keep the last session's log: after a freeze or crash it is the one that tells what happened
		MoveFileExA(logPath.c_str(), (g_qePath + "\\sge_last.log").c_str(), MOVEFILE_REPLACE_EXISTING);
		g_logFile.open(logPath, std::ios::trunc | std::ios::out);

		if (g_logFile.fail())
		{
			g_logFile.open(logPath, std::ios::out);
			if (g_logFile.fail())
			{
				//Dialog::AlertWarning("Failed to create log file.", "Console will not be logged to disk. Check write permissions in your eQuakEd directory.");
				Theme::Message(g_hwndMain, "Failed to create log file. Console will not be logged to disk. Check write permissions in your SlipgateEd directory.", "SlipgateEd", MB_OK | MB_ICONEXCLAMATION);

				return;
			}
		}
	}
	Print("Console Logging: Started...\n");
}

// ================================================================

static void _print(const std::string& str, const char* prefix = nullptr, COLORREF col = (COLORREF)-1)
{
	if (g_logFile.is_open())
	{
		if (prefix) g_logFile << prefix;
		g_logFile << str << std::flush;	// keep this buffer flushed so we have everything after a crash
	}
#ifdef _DEBUG
	if (prefix)
		OutputDebugStringA(prefix);
	OutputDebugStringA(str.c_str());
#endif

	WndConsole::Print(str.c_str(), col);
}

void Log::Print(const char* msg)
{
	_print(msg);
}

void Log::PrintColor(const char* msg, unsigned long color)
{
	_print(msg, nullptr, (COLORREF)color);
}

void Log::Warning(const char* warning)
{
	g_warningOrError = true;
	std::string s(warning);
	if (s.empty() || s.back() != '\n')
		s += "\n";	// a warning is always a line of its own
	_print(s, "Warning:", Log::WarningColor);
}

void Log::Error(const char* error)
{
	g_warningOrError = true;
	std::string s(error);
	if (s.empty() || s.back() != '\n')
		s += "\n";
	_print(s, "ERROR:", Log::ErrorColor);
}

bool Log::CheckWarningOrError()
{
	if (g_warningOrError)
	{
		g_warningOrError = false;
		return true;
	}
	return false;
}
