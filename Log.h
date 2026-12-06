#pragma once

#include "StringFormatter.h"

namespace Log
{
	void Init();
	bool CheckWarningOrError();

	// readable on the dark console
	const unsigned long ErrorColor = 0x7D7DFF;		// light red (BGR)
	const unsigned long WarningColor = 0x66B8FF;	// light orange
	const unsigned long GoodColor = 0x8CDC78;		// light green

	void Print(const char* msg);
	void PrintColor(const char* msg, unsigned long color);
	void Warning(const char* msg);

	// should only be called when exceptions are handled - use global Error() to throw
	void Error(const char* err);
};
