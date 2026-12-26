//==============================
//	KeysPanel.cpp
//==============================

#include "pre.h"
#include "qe3.h"
#include "KeysPanel.h"
#include "Theme.h"
#include "ImGuiHost.h"
#include "imgui/imgui.h"
#include "imgui/imgui_internal.h"	// ScrollToItem
#include <algorithm>

static ImU32 KpCol(COLORREF c, int a = 255) { return IM_COL32(GetRValue(c), GetGValue(c), GetBValue(c), a); }

static std::string KpLower(std::string s)
{
	for (char &c : s)
		c = (char)tolower((unsigned char)c);
	return s;
}

#define KP_MAXKEYS	3	// for one command: what the column has room for

class KeysListPanel : public ImGuiHost
{
public:
	Keys::Edits	edits;

	KeysListPanel() { name = "KeysPanel"; vbits = 0; minWidth = minHeight = 1; }

	void Initialize(HWND dlg_, bool *changed_)
	{
		dlg = dlg_;
		changed = changed_;
		edits = Keys::Current();
		for (const Keys::Command &c : Keys::Commands())
		{
			item_t it;
			it.id = c.id;
			it.name = c.name;
			while (!it.name.empty() && it.name.back() == '.')
				it.name.pop_back();
			const size_t at = c.path.find(" > ");
			it.group = c.path.substr(0, at);
			it.sub = at == std::string::npos ? "" : c.path.substr(at + 3);
			it.search = KpLower(it.name + " " + c.path + " ");
			items.push_back(it);
		}
		Create();
		ShowWindow(wHwnd, SW_HIDE);	// Create may have shown it; taking WS_VISIBLE off the style alone leaves its paint pending
		SetWindowLong(wHwnd, GWL_EXSTYLE, 0);
		SetWindowLong(wHwnd, GWL_STYLE, WS_CHILD | WS_CLIPSIBLINGS | WS_CLIPCHILDREN | WS_TABSTOP);
		SetParent(wHwnd, dlg);
		SetPropA(wHwnd, "EqdNoTheme", (HANDLE)1);
	}

	void Shown()
	{
		Stop();
		focusSearch = true;
		SetFocus(wHwnd);
		Redraw(3);
	}

	// OK or Apply with "Replace?" still open: the list already shows the new key, so that is a yes
	const Keys::Edits &Final()
	{
		if (ask.cmd)
		{
			Answer(true);
			Redraw();
		}
		return edits;
	}

	void RestoreDefaults()
	{
		Stop();
		if (!edits.empty())
			Change({});
		Redraw();
	}

protected:
	struct item_t { int id; std::string name, group, sub, search; };
	std::vector<item_t> items;
	HWND	dlg = NULL;
	bool	*changed = nullptr;
	char	filter[64] = "";
	bool	onlyChanged = false, focusSearch = false;

	int		capCmd = 0, capAt = 0;		// the command waiting for a key press, and which of its keys (past the last: one more)
	bool	eatChar = false;			// the character of a key press that was taken here
	std::string	note;					// the line under the list
	bool	noteWarn = false, showBar = false;	// a warning shows as a bar under its row; showBar: scroll to it

	// a change that takes keys from other commands waits for an answer
	struct { int cmd = 0; Keys::Edits after; } ask;

	void Stop()
	{
		capCmd = 0;
		ask.cmd = 0;
		note.clear();
	}

	void Note(const std::string &s, bool warn = false)
	{
		note = s;
		noteWarn = warn;
		showBar = warn;
	}

	void Change(const Keys::Edits &e)
	{
		edits = e;
		if (changed)
			*changed = true;
	}

	std::string NameOf(int cmd) const
	{
		for (const item_t &it : items)
			if (it.id == cmd)
				return (it.sub.empty() ? "" : it.sub + " > ") + it.name;
		return "another command";
	}

	std::vector<Keys::Key> KeysOf(int cmd) const	// the ones that can be changed
	{
		std::vector<Keys::Key> out;
		for (const Keys::Bind &b : Keys::Of(cmd, edits))
			if (!Keys::Fixed(b))
				out.push_back({ b.vk, b.mods });
		return out;
	}

	// gives the command these keys; asks first if that takes one from another command
	void Give(int cmd, const std::vector<Keys::Key> &keys)
	{
		Keys::Edits e = edits;
		std::string who;
		const std::vector<Keys::Key> had = KeysOf(cmd);
		for (const Keys::Key &k : keys)
		{
			if (std::find(had.begin(), had.end(), k) != had.end())
				continue;
			for (int other : Keys::Users(k, cmd, edits))
			{
				std::vector<Keys::Key> left;
				for (const Keys::Bind &b : Keys::Of(other, e))
					if (!Keys::Fixed(b) && !(b.vk == k.vk && b.mods == k.mods))
						left.push_back({ b.vk, b.mods });
				Keys::Set(e, other, left);
				who += (who.empty() ? Keys::Text(k) + " is used by " : ", ") + NameOf(other);
			}
		}
		Keys::Set(e, cmd, keys);
		capCmd = 0;
		if (!who.empty())
		{
			ask.cmd = cmd;
			ask.after = e;
			if (changed)
				*changed = true;	// so OK applies it
			Note(who, true);
			return;
		}
		note.clear();
		if (std::find_if(keys.begin(), keys.end(), [](const Keys::Key &k) { return k.vk == 'J' && !k.mods; }) != keys.end())
			Note("While the clip tool is on, J still makes an inward bevel");
		if (e != edits)
			Change(e);
	}

	void Answer(bool yes)
	{
		if (yes)
			Change(ask.after);
		Stop();
	}

	// a key press while a key is waited for
	void Pressed(WORD vk)
	{
		if (vk == VK_ESCAPE)
		{
			Stop();
			return;
		}
		const BYTE mods = (GetKeyState(VK_SHIFT) < 0 ? FSHIFT : 0) | (GetKeyState(VK_CONTROL) < 0 ? FCONTROL : 0) | (GetKeyState(VK_MENU) < 0 ? FALT : 0);
		const Keys::Key k = { vk, mods };
		if (const char *why = Keys::Refuse(k))
		{
			Note(why, true);
			return;		// goes on waiting
		}
		std::vector<Keys::Key> keys = KeysOf(capCmd);
		const auto same = std::find(keys.begin(), keys.end(), k);
		if (same != keys.end())
		{	// it has this one already
			Stop();
			return;
		}
		if (capAt < (int)keys.size())
			keys[capAt] = k;
		else
			keys.push_back(k);
		Give(capCmd, keys);
	}

	int WindowProcedure(UINT uMsg, WPARAM wParam, LPARAM lParam) override
	{
		switch (uMsg)
		{
		case WM_GETDLGCODE:
			return DLGC_WANTALLKEYS | DLGC_WANTCHARS | DLGC_WANTARROWS | DLGC_WANTTAB;
		case WM_KEYDOWN:
		case WM_SYSKEYDOWN:
			eatChar = false;
			if (capCmd || ask.cmd)
			{
				eatChar = true;
				Redraw();
				const WORD vk = (WORD)wParam;
				if (vk == VK_SHIFT || vk == VK_CONTROL || vk == VK_MENU || (vk >= VK_LSHIFT && vk <= VK_RMENU)
					|| vk == VK_LWIN || vk == VK_RWIN || vk == VK_CAPITAL || vk == VK_NUMLOCK || vk == VK_SCROLL || vk == VK_PROCESSKEY || (lParam & (1 << 30)))
					return 0;
				if (capCmd)
					Pressed(vk);
				else if (vk == VK_RETURN || vk == VK_ESCAPE)
					Answer(vk == VK_RETURN);
				return 0;
			}
			if (wParam == VK_ESCAPE && !filter[0])
			{
				PostMessage(dlg, WM_COMMAND, IDCANCEL, 0);
				return 0;
			}
			if (wParam == VK_TAB)
			{
				PostMessage(dlg, WM_NEXTDLGCTL, GetKeyState(VK_SHIFT) < 0, FALSE);
				return 0;
			}
			break;
		case WM_CHAR:
		case WM_SYSCHAR:
			if (eatChar)
				return 0;	// SYSCHAR: Alt+letter would beep
			break;
		case WM_SYSKEYUP:
			Redraw();
			return 0;		// Alt or F10 alone would open the window menu
		case WM_KILLFOCUS:
			capCmd = 0;
			break;
		}
		return ImGuiHost::WindowProcedure(uMsg, wParam, lParam);
	}

	bool Fits(const item_t &it, const std::vector<std::string> &words) const
	{
		if (BarAt(it))
			return true;
		if (onlyChanged && !edits.count(it.id))
			return false;
		if (words.empty())
			return true;
		std::string s = it.search;
		for (const Keys::Bind &b : Keys::Of(it.id, edits))
			s += KpLower(Keys::Text(b)) + " ";
		for (const std::string &w : words)
			if (s.find(w) == std::string::npos)
				return false;
		return true;
	}

	void Draw() override;
	void DrawRow(const item_t &it, float w, float rh);
	void DrawBar(float w);
	bool BarAt(const item_t &it) const { return ask.cmd == it.id || (capCmd == it.id && noteWarn && !note.empty()); }
	bool Pill(const char *id, const std::string &text, float h, int kind, bool *remove);
};

enum { PILL_KEY, PILL_FIXED, PILL_ADD, PILL_WAIT };

// one key of a command. true when clicked; *remove when its x was
bool KeysListPanel::Pill(const char *id, const std::string &text, float h, int kind, bool *remove)
{
	const float pad = kind == PILL_ADD ? 6.0f : 11.0f;
	const float w = ImGui::CalcTextSize(text.c_str()).x + 2 * pad;
	const ImVec2 p = ImGui::GetCursorScreenPos();
	const bool hit = ImGui::InvisibleButton(id, ImVec2(w, h));
	const bool hov = ImGui::IsItemHovered() && kind != PILL_FIXED;
	ImDrawList *dl = ImGui::GetWindowDrawList();
	const ImVec2 q(p.x + w, p.y + h);
	if (kind == PILL_KEY)
		dl->AddRectFilled(p, q, KpCol(hov ? Theme::Hot : Theme::Button), 3);
	else if (kind == PILL_FIXED)
		dl->AddRect(p, q, KpCol(Theme::Edge), 3);
	else if (kind == PILL_WAIT)
		dl->AddRect(p, q, KpCol(Theme::Accent), 3);
	else if (hov)
		dl->AddRectFilled(p, q, KpCol(Theme::Hot), 3);
	const ImU32 ink = kind == PILL_WAIT ? KpCol(Theme::Accent) : kind == PILL_KEY || hov ? KpCol(Theme::Text) : ImGui::GetColorU32(ImGuiCol_TextDisabled);
	dl->AddText(ImVec2(p.x + pad, p.y + floorf((h - ImGui::GetFontSize()) * 0.5f)), ink, text.c_str());

	bool onX = false;
	if (hov && remove)
	{
		const ImVec2 c(floorf(q.x - 6) + 0.5f, floorf(p.y + h * 0.5f) + 0.5f);
		onX = ImGui::GetIO().MousePos.x >= q.x - 11;
		const ImU32 x = onX ? KpCol(Theme::Accent) : ImGui::GetColorU32(ImGuiCol_TextDisabled);
		dl->AddLine(ImVec2(c.x - 2.5f, c.y - 2.5f), ImVec2(c.x + 2.5f, c.y + 2.5f), x, 1.3f);
		dl->AddLine(ImVec2(c.x + 2.5f, c.y - 2.5f), ImVec2(c.x - 2.5f, c.y + 2.5f), x, 1.3f);
	}
	if (hov && kind != PILL_WAIT)
		ImGui::SetItemTooltip("%s", onX ? "Remove this key" : kind == PILL_ADD ? "Add a key" : "Change this key");
	if (hit && onX)
	{
		*remove = true;
		return false;
	}
	return hit && kind != PILL_FIXED && kind != PILL_WAIT;
}

void KeysListPanel::DrawRow(const item_t &it, float w, float rh)
{
	const ImVec2 p = ImGui::GetCursorScreenPos();
	const ImVec2 at = ImGui::GetCursorPos();
	const float textY = p.y + floorf((rh - ImGui::GetFontSize()) * 0.5f);
	const float cols = ImGui::GetWindowWidth() - ImGui::GetStyle().ScrollbarSize;	// the same with and without the scroll bar
	const float subX = floorf(cols * 0.42f), keyX = floorf(cols * 0.58f), resetX = w - 24;
	ImDrawList *dl = ImGui::GetWindowDrawList();
	const bool active = capCmd == it.id || ask.cmd == it.id;
	const bool hov = ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) && ImGui::IsMouseHoveringRect(p, ImVec2(p.x + w, p.y + rh));
	const bool mine = edits.count(it.id) != 0;
	if (hov || active)
		dl->AddRectFilled(p, ImVec2(p.x + w, p.y + rh), ImGui::GetColorU32(active ? ImGuiCol_Header : ImGuiCol_HeaderHovered, active ? 1.0f : 0.45f));
	if (mine)
		dl->AddRectFilled(ImVec2(p.x, p.y + 3), ImVec2(p.x + 3, p.y + rh - 3), KpCol(Theme::Accent));

	dl->PushClipRect(p, ImVec2(p.x + subX - 8, p.y + rh), true);
	dl->AddText(ImVec2(p.x + 12, textY), KpCol(Theme::Text), it.name.c_str());
	dl->PopClipRect();
	dl->PushClipRect(p, ImVec2(p.x + keyX - 8, p.y + rh), true);
	dl->AddText(ImVec2(p.x + subX, textY), ImGui::GetColorU32(ImGuiCol_TextDisabled), it.sub.c_str());
	dl->PopClipRect();

	ImGui::PushID(it.id);
	const float ph = rh - 4;
	ImGui::SetCursorPos(ImVec2(at.x + keyX, at.y + 2));
	const bool asking = ask.cmd == it.id;
	const std::vector<Keys::Bind> all = Keys::Of(it.id, asking ? ask.after : edits);
	const std::vector<Keys::Key> had = asking ? KeysOf(it.id) : std::vector<Keys::Key>();
	int n = 0;		// the ones that can be changed
	auto wait = [&]() {
		std::string held = GetKeyState(VK_CONTROL) < 0 ? "Ctrl+" : "";
		held += GetKeyState(VK_MENU) < 0 ? "Alt+" : "";
		held += GetKeyState(VK_SHIFT) < 0 ? "Shift+" : "";
		Pill("##wait", held.empty() ? "Press a key" : held + "...", ph, PILL_WAIT, nullptr);
		ImGui::SameLine(0, 4);
	};
	for (size_t i = 0; i < all.size(); i++)
	{
		if (Keys::Fixed(all[i]))
		{
			ImGui::PushID(1000 + (int)i);
			Pill("##key", Keys::Text(all[i]), ph, PILL_FIXED, nullptr);
			ImGui::SetItemTooltip("This key can't be changed");
			ImGui::PopID();
			ImGui::SameLine(0, 4);
			continue;
		}
		const int k = n++;
		if (capCmd == it.id && capAt == k)
		{
			wait();
			continue;
		}
		ImGui::PushID(k);
		if (asking)
		{	// as it will be, the new key marked
			const bool fresh = std::find(had.begin(), had.end(), Keys::Key{ all[i].vk, all[i].mods }) == had.end();
			Pill("##key", Keys::Text(all[i]), ph, fresh ? PILL_WAIT : PILL_FIXED, nullptr);
			ImGui::PopID();
			ImGui::SameLine(0, 4);
			continue;
		}
		bool remove = false;
		if (Pill("##key", Keys::Text(all[i]), ph, PILL_KEY, &remove))
		{
			Stop();
			capCmd = it.id;
			capAt = k;
		}
		if (remove)
		{
			Stop();
			std::vector<Keys::Key> keys = KeysOf(it.id);
			keys.erase(keys.begin() + k);
			Give(it.id, keys);
		}
		ImGui::PopID();
		ImGui::SameLine(0, 4);
	}
	if (capCmd == it.id && capAt >= n)
		wait();
	else if (hov && !capCmd && !asking && (int)all.size() < KP_MAXKEYS)
	{
		if (Pill("##add", "+", ph, PILL_ADD, nullptr))
		{
			Stop();
			capCmd = it.id;
			capAt = n;
		}
	}

	if (mine)
	{	// back to the table's keys
		ImGui::SetCursorPos(ImVec2(at.x + resetX, at.y + 2));
		const ImVec2 b = ImGui::GetCursorScreenPos();
		const bool hit = ImGui::InvisibleButton("##reset", ImVec2(20, ph));
		const bool over = ImGui::IsItemHovered();
		const ImU32 ink = over ? KpCol(Theme::Text) : ImGui::GetColorU32(ImGuiCol_TextDisabled);
		const ImVec2 c(b.x + 10.5f, b.y + floorf(ph * 0.5f) + 0.5f);
		dl->PathArcTo(c, 4.5f, -2.2f, 3.1f, 16);
		dl->PathStroke(ink, 0, 1.4f);
		const ImVec2 t(c.x + 4.5f * cosf(-2.2f), c.y + 4.5f * sinf(-2.2f));	// the arrow's head, where the arc starts
		dl->AddTriangleFilled(ImVec2(t.x - 2.6f, t.y - 2.2f), ImVec2(t.x + 2.6f, t.y - 1.6f), ImVec2(t.x - 1.6f, t.y + 3.0f), ink);
		std::string was;
		for (const Keys::Bind &d : Keys::Of(it.id, Keys::Edits()))
			was += (was.empty() ? "" : " / ") + Keys::Text(d);
		if (over)
			ImGui::SetTooltip("Back to %s", was.empty() ? "no key" : was.c_str());
		if (hit)
		{
			Stop();
			std::vector<Keys::Key> keys;
			for (const Keys::Bind &d : Keys::Of(it.id, Keys::Edits()))
				if (!Keys::Fixed(d))
					keys.push_back({ d.vk, d.mods });
			Give(it.id, keys);
		}
	}
	ImGui::PopID();
	ImGui::SetCursorPos(at);
	ImGui::Dummy(ImVec2(w, rh));
}

// the warning, right under the row it is about: a taken key with its question, or why a key can't be used
void KeysListPanel::DrawBar(float w)
{
	const float fh = ImGui::GetFrameHeight(), h = fh + 10;
	const ImVec2 p = ImGui::GetCursorScreenPos(), at = ImGui::GetCursorPos();
	const ImVec2 q(p.x + w, p.y + h);
	ImDrawList *dl = ImGui::GetWindowDrawList();
	dl->AddRectFilled(p, q, KpCol(Theme::Accent, 48));
	dl->AddRectFilled(p, ImVec2(p.x + 3, q.y), KpCol(Theme::Accent));
	dl->AddRect(p, q, KpCol(Theme::Accent));

	// a ! in a triangle
	const ImVec2 c(p.x + 21, floorf(p.y + h * 0.5f));
	dl->AddTriangleFilled(ImVec2(c.x, c.y - 7), ImVec2(c.x + 8, c.y + 7), ImVec2(c.x - 8, c.y + 7), KpCol(Theme::Accent));
	dl->AddRectFilled(ImVec2(c.x - 1, c.y - 2), ImVec2(c.x + 1, c.y + 3), IM_COL32(20, 20, 20, 255));
	dl->AddRectFilled(ImVec2(c.x - 1, c.y + 4), ImVec2(c.x + 1, c.y + 6), IM_COL32(20, 20, 20, 255));

	const float bw = 70, gap = 6, bx = w - 8 - 2 * bw - gap;
	dl->PushClipRect(p, ImVec2(ask.cmd ? p.x + bx - 8 : q.x, q.y), true);
	dl->AddText(ImVec2(p.x + 38, p.y + floorf((h - ImGui::GetFontSize()) * 0.5f)), IM_COL32(255, 255, 255, 255), note.c_str());
	dl->PopClipRect();
	if (ask.cmd)
	{
		ImGui::SetCursorPos(ImVec2(at.x + bx, at.y + 5));
		ImGui::PushStyleColor(ImGuiCol_Button, KpCol(Theme::Accent));
		ImGui::PushStyleColor(ImGuiCol_ButtonHovered, KpCol(Theme::Accent, 215));
		ImGui::PushStyleColor(ImGuiCol_ButtonActive, KpCol(Theme::Accent, 180));
		ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(20, 20, 20, 255));
		const bool yes = ImGui::Button("Replace", ImVec2(bw, 0));
		ImGui::PopStyleColor(4);
		ImGui::SetCursorPos(ImVec2(at.x + bx + bw + gap, at.y + 5));
		const bool no = ImGui::Button("Cancel", ImVec2(bw, 0));
		if (yes || no)
			Answer(yes);
	}
	ImGui::SetCursorPos(at);
	ImGui::Dummy(ImVec2(w, h));
	if (showBar)
	{
		showBar = false;
		ImGui::ScrollToItem(ImGuiScrollFlags_KeepVisibleEdgeY);
		Redraw();
	}
}

void KeysListPanel::Draw()
{
	const ImVec2 full = ImGui::GetIO().DisplaySize;
	const float m = 16, top = 12, gap = 8;
	ImGui::SetNextWindowPos(ImVec2(0, 0));
	ImGui::SetNextWindowSize(full);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
	ImGui::Begin("##keyspanel", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoMove
		| ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBringToFrontOnFocus);
	ImGui::PopStyleVar();
	const float fh = ImGui::GetFrameHeight();

	// search, and only what was changed
	ImGui::SetCursorPos(ImVec2(m, top));
	ImGui::SetNextItemWidth(300);
	if (focusSearch)
	{
		ImGui::SetKeyboardFocusHere();
		focusSearch = false;
	}
	ImGui::InputTextWithHint("##search", "Search a command or a key", filter, sizeof(filter), ImGuiInputTextFlags_EscapeClearsAll);
	const std::string label = "Changed only (" + std::to_string(edits.size()) + ")###changed";
	ImGui::SameLine(0, 14);
	ImGui::Checkbox(label.c_str(), &onlyChanged);

	std::vector<std::string> words;
	std::string word;
	for (char c : KpLower(filter) + " ")
		if (c != ' ')
			word += c;
		else if (!word.empty())
		{
			words.push_back(word);
			word.clear();
		}

	// the list
	const float listY = top + fh + gap, noteY = full.y - fh - 6;
	const float rh = ImGui::GetFontSize() + 7;
	ImGui::SetCursorPos(ImVec2(m, listY));
	ImGui::PushStyleColor(ImGuiCol_ChildBg, ImGui::GetStyleColorVec4(ImGuiCol_FrameBg));
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(1, 1));
	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
	if (ImGui::BeginChild("##list", ImVec2(full.x - 2 * m, max(40.0f, noteY - 6 - listY)), ImGuiChildFlags_Borders))
	{
		if (capCmd && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
			capCmd = 0;	// a click elsewhere; one on a key starts again below
		const float w = ImGui::GetContentRegionAvail().x;
		std::string group;
		bool any = false;
		for (const item_t &it : items)
		{
			if (!Fits(it, words))
				continue;
			if (!any || it.group != group)
			{
				group = it.group;
				const ImVec2 p = ImGui::GetCursorScreenPos();
				const float y = p.y + (any ? 8.0f : 4.0f);
				ImGui::GetWindowDrawList()->AddText(ImVec2(p.x + 6, y), KpCol(Theme::Accent), group.c_str());
				const float tw = ImGui::CalcTextSize(group.c_str()).x, ly = floorf(y + ImGui::GetFontSize() * 0.5f) + 0.5f;
				ImGui::GetWindowDrawList()->AddLine(ImVec2(p.x + 14 + tw, ly), ImVec2(p.x + w - 6, ly), KpCol(Theme::Edge));
				ImGui::Dummy(ImVec2(w, ImGui::GetFontSize() + (any ? 11.0f : 7.0f)));
			}
			any = true;
			if (ImGui::IsRectVisible(ImVec2(w, rh)))
				DrawRow(it, w, rh);
			else
				ImGui::Dummy(ImVec2(w, rh));
			if (BarAt(it))
				DrawBar(w);
		}
		if (!any)
		{
			ImGui::SetCursorPos(ImVec2(12, 8));
			ImGui::TextDisabled("%s", onlyChanged && words.empty() ? "No shortcut was changed" : "Nothing matches");
		}
	}
	ImGui::EndChild();
	ImGui::PopStyleVar(2);
	ImGui::PopStyleColor();

	// what is going on
	ImGui::SetCursorPos(ImVec2(m, noteY));
	ImGui::AlignTextToFramePadding();
	if (!note.empty() && !noteWarn)
		ImGui::TextDisabled("%s", note.c_str());
	else
		ImGui::TextDisabled("%s", ask.cmd ? "Enter replaces, Esc cancels." : capCmd ? "Press the new key, with Ctrl, Alt or Shift if you like. Esc cancels." : "Click a key to change it, + to add one, x to remove it.");
	ImGui::End();
}

static KeysListPanel *s_panel;
static HWND s_dlg;
static RECT s_rect;
static bool *s_changed;

void KeysPanel::Create(HWND dlg, const RECT &r, bool *changed)
{
	Destroy();
	s_dlg = dlg;
	s_rect = r;
	s_changed = changed;
}

void KeysPanel::Place(const RECT &r)
{
	s_rect = r;
	if (s_panel && s_panel->wHwnd)
		SetWindowPos(s_panel->wHwnd, HWND_TOP, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOACTIVATE | SWP_FRAMECHANGED);
}

void KeysPanel::Show(bool on)
{
	if (on && !s_panel && s_dlg)
	{	// made when its tab is first opened: most visits to Preferences don't need it
		s_panel = new KeysListPanel();
		s_panel->Initialize(s_dlg, s_changed);
		Place(s_rect);
	}
	if (!s_panel || !s_panel->wHwnd)
		return;
	ShowWindow(s_panel->wHwnd, on ? SW_SHOW : SW_HIDE);
	if (on)
		s_panel->Shown();
}

void KeysPanel::RestoreDefaults()
{
	if (s_panel)
		s_panel->RestoreDefaults();
}

const Keys::Edits *KeysPanel::Edited()
{
	return s_panel ? &s_panel->Final() : nullptr;
}

void KeysPanel::Destroy()
{
	if (s_panel)
	{
		delete s_panel;
		if (WindowGL::wBaseHGLRC)	// its own GL context went with it, and texture work expects one
			wglMakeCurrent(WindowGL::wBaseHDC, WindowGL::wBaseHGLRC);
	}
	s_panel = nullptr;
	s_dlg = NULL;
}
