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
	const unsigned long AccentColor = 0x0A8DFF;	// the theme orange (Theme::Accent): headers
	const unsigned long DimColor = 0x8C8C8C;		// gray: detail lines

	const unsigned long SkipColor = 0xDA78E6;		// the skip icon's purple

	void Print(const char* msg);
	void PrintColor(const char* msg, unsigned long color);
	void Warning(const char* msg);

	// should only be called when exceptions are handled - use global Error() to throw
	void Error(const char* err);
};
