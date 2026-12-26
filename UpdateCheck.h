#pragma once
#include <string>

// Version check against a small text file on the web (no personal data is sent).
// latest.txt: line 1 = newest version ("0.9.b6", "1.0 RC1", "1.0"), line 2 = build date of the zip (YYYY-MM-DD, or "-"),
// line 3 = download page URL (optional), further lines = notes shown in the message (optional).
namespace UpdateCheck
{
	void Run(bool manual);		// starts a background check; the result is shown on the main thread
	void Startup();			// the silent startup check (honours the Help menu toggle)
}
extern std::string g_updateSeen;	// newest version the user was already told about (saved in the config)
