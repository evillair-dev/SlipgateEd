//==============================
//	UpdateCheck.cpp
//==============================
#include "pre.h"
#include "qe3.h"
#include "UpdateCheck.h"
#include "Theme.h"
#include "Log.h"
#include <winhttp.h>
#include <shellapi.h>
#include <atomic>
#include <thread>
#include <vector>

#pragma comment(lib, "winhttp.lib")

#define UPD_HOST	L"evillair.net"
#define UPD_PATH	L"/SlipgateEd/versions/latest.txt"
#define UPD_PAGE	"http://evillair.net/SlipgateEd/versions/"
#define WM_UPD_DONE	(WM_APP + 31)

std::string g_updateSeen;

namespace
{
	struct Result
	{
		bool manual = false;
		bool ok = false;
		std::string text;
	};

	std::atomic<bool> g_busy(false);
	HWND g_wnd = NULL;

	// "0.9.b6.5" -> numbers {0,9}, beta {6,5} ; "1.0 RC1" -> {1,0}, release candidate {1} ; "1.0" -> {1,0}, release
	enum { BETA, RC, RELEASE };
	struct Ver { std::vector<int> n, b; int stage = RELEASE; };

	Ver Parse(const std::string &s)
	{
		Ver v;
		size_t i = 0;
		while (i < s.size())
		{
			if (isdigit((unsigned char)s[i]))
			{
				int x = 0;
				while (i < s.size() && isdigit((unsigned char)s[i]))
					x = x * 10 + (s[i++] - '0');
				if (v.stage != RELEASE)
					v.b.push_back(x);
				else
					v.n.push_back(x);
			}
			else
			{
				if (s[i] == 'b' || s[i] == 'B')
					v.stage = BETA;
				else if (s[i] == 'r' || s[i] == 'R')
					v.stage = RC;
				i++;
			}
		}
		return v;
	}

	// >0 when a is newer than b
	int Compare(const Ver &a, const Ver &b)
	{
		size_t m = a.n.size() > b.n.size() ? a.n.size() : b.n.size();
		for (size_t i = 0; i < m; i++)
		{
			int x = i < a.n.size() ? a.n[i] : 0, y = i < b.n.size() ? b.n[i] : 0;
			if (x != y)
				return x > y ? 1 : -1;
		}
		if (a.stage != b.stage)
			return a.stage > b.stage ? 1 : -1;	// same number: beta < RC < release
		return a.b == b.b ? 0 : (a.b > b.b ? 1 : -1);	// {6} < {6,5} < {7}
	}

	std::string Trim(std::string s)
	{
		while (!s.empty() && isspace((unsigned char)s.back())) s.pop_back();
		size_t k = 0;
		while (k < s.size() && isspace((unsigned char)s[k])) k++;
		return s.substr(k);
	}

	// sortable key YYYYMMDDHHMM
	long long StampKey(const std::string &s)
	{
		int y = 0, mo = 0, d = 0, h = 0, mi = 0;
		if (sscanf(s.c_str(), "%d-%d-%d %d:%d", &y, &mo, &d, &h, &mi) < 3 || y < 2000)
			return 0;
		return (((y * 100LL + mo) * 100 + d) * 100 + h) * 100 + mi;
	}

	long long BuildKey()	// when this exe was compiled
	{
		static const char *mon[] = { "Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec" };
		char m[4] = {}; int d = 0, y = 0, h = 0, mi = 0, se = 0, mo = 0;
		sscanf(__DATE__, "%3s %d %d", m, &d, &y);
		sscanf(__TIME__, "%d:%d:%d", &h, &mi, &se);
		for (int i = 0; i < 12; i++)
			if (!strncmp(m, mon[i], 3)) mo = i + 1;
		return (((y * 100LL + mo) * 100 + d) * 100 + h) * 100 + mi;
	}

	bool Fetch(std::string &out)
	{
		bool ok = false;
		HINTERNET ses = WinHttpOpen(L"SlipgateEd", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, NULL, NULL, 0);
		if (!ses)
			return false;
		WinHttpSetTimeouts(ses, 5000, 5000, 5000, 8000);
		HINTERNET con = WinHttpConnect(ses, UPD_HOST, INTERNET_DEFAULT_HTTP_PORT, 0);
		HINTERNET req = con ? WinHttpOpenRequest(con, L"GET", UPD_PATH, NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, 0) : NULL;
		if (req && WinHttpSendRequest(req, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0)
			&& WinHttpReceiveResponse(req, NULL))
		{
			DWORD code = 0, sz = sizeof(code);
			WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &code, &sz, WINHTTP_NO_HEADER_INDEX);
			if (code == 200)
			{
				char buf[1024];
				DWORD got = 0;
				while (out.size() < 8192 && WinHttpReadData(req, buf, sizeof(buf), &got) && got)
					out.append(buf, got);
				ok = true;
			}
		}
		if (req) WinHttpCloseHandle(req);
		if (con) WinHttpCloseHandle(con);
		WinHttpCloseHandle(ses);
		return ok;
	}

	void Show(Result *r)
	{
		std::vector<std::string> lines;
		{
			std::string cur;
			for (char c : r->text)
			{
				if (c == '\n') { lines.push_back(Trim(cur)); cur.clear(); }
				else cur += c;
			}
			lines.push_back(Trim(cur));
		}
		std::string latest = lines.empty() ? "" : lines[0];
		if (!r->ok || latest.empty() || !isdigit((unsigned char)latest[0]))
		{
			if (r->manual)
				Theme::Message(g_hwndMain, "Could not check for updates.\nCheck the internet connection and try again.", "SlipgateEd", MB_OK | MB_ICONINFORMATION);
			return;
		}
		// same version number, but the zip was re-uploaded with fixes: line 2 holds its build date (YYYY-MM-DD [HH:MM])
		std::string stamp = lines.size() > 1 ? lines[1] : "";
		int cmp = Compare(Parse(latest), Parse(QE_VERSION_STRING));
		if (cmp == 0 && StampKey(stamp) > BuildKey())
			cmp = 1;
		if (cmp <= 0)
		{
			if (r->manual)
				Theme::Message(g_hwndMain, (std::string("SlipgateEd is up to date (") + QE_VERSION_STRING + ").").c_str(), "SlipgateEd", MB_OK | MB_ICONINFORMATION);
			return;
		}
		std::string url = lines.size() > 2 ? lines[2] : "";
		if (url.compare(0, 7, "http://") != 0 && url.compare(0, 8, "https://") != 0)
			url = UPD_PAGE;
		std::string what = latest;	// same version number: name it by its build date
		if (Compare(Parse(latest), Parse(QE_VERSION_STRING)) == 0)
			what += " (new build " + stamp + ")";
		Log::Print((std::string("Update available: ") + what + ", this is " QE_VERSION_STRING "\n" + url + "\n").c_str());
		std::string key = latest + "|" + stamp;
		if (!r->manual && g_updateSeen == key)
			return;		// told about this one already: console line only
		g_updateSeen = key;
		std::string msg = "Update available: " + what + "\nThis is " QE_VERSION_STRING ".";
		std::string notes;
		for (size_t i = 3; i < lines.size() && i < 13; i++)
			if (!lines[i].empty())
				notes += "\n" + lines[i];
		if (!notes.empty())
			msg += "\n" + notes;
		msg += "\n\nOpen the download page?";
		if (Theme::Message(g_hwndMain, msg.c_str(), "SlipgateEd update", MB_YESNO | MB_ICONINFORMATION) == IDYES)
			ShellExecuteA(NULL, "open", url.c_str(), NULL, NULL, SW_SHOWNORMAL);
	}

	LRESULT CALLBACK Proc(HWND h, UINT m, WPARAM w, LPARAM l)
	{
		if (m == WM_UPD_DONE)
		{
			Result *r = (Result*)l;
			g_busy = false;
			if (r)
			{
				Show(r);
				delete r;
			}
			return 0;
		}
		return DefWindowProc(h, m, w, l);
	}
}

void UpdateCheck::Run(bool manual)
{
	if (g_busy.exchange(true))
		return;
	if (!g_wnd)
	{
		WNDCLASSA wc = {};
		wc.lpfnWndProc = Proc;
		wc.hInstance = GetModuleHandle(NULL);
		wc.lpszClassName = "SGE_UpdateMsg";
		RegisterClassA(&wc);
		g_wnd = CreateWindowExA(0, wc.lpszClassName, "", 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, wc.hInstance, NULL);
	}
	if (!g_wnd)
	{
		g_busy = false;
		return;
	}
	HWND wnd = g_wnd;
	std::thread([wnd, manual]() {
		Result *r = new Result;
		r->manual = manual;
		r->ok = Fetch(r->text);
		PostMessage(wnd, WM_UPD_DONE, 0, (LPARAM)r);
	}).detach();
}

void UpdateCheck::Startup()
{
	if (g_cfgUI.UpdateCheck)
		Run(false);
}
