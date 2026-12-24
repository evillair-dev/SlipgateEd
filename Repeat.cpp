//==============================
//	Repeat.cpp
//==============================

#include "pre.h"
#include "qe3.h"
#include "Repeat.h"
#include "Command.h"
#include "CmdClone.h"
#include "CmdCompound.h"
#include "CmdRotate.h"
#include "CmdTranslate.h"
#include "Pivot.h"
#include "map.h"
#include "select.h"
#include "Log.h"
#include <algorithm>
#include <vector>
#include <glm/gtc/matrix_transform.hpp>

namespace
{
	typedef glm::dmat4 dmat4;

	struct Move
	{
		unsigned id = 0;		// the command it came from, 0 = always counts
		bool clone = false;		// starts with a copy
		dmat4 mat = dmat4(1);	// what it did, in world space
		float yaw = 0;			// ... to angle keys
		// turns only
		bool turn = false;
		bool pivoted = false;	// about the working pivot
		vec3 center = vec3(0);	// what it turned about
		vec3 axis = vec3(0);
		float deg = 0;
	};

	struct Made { unsigned id; std::vector<unsigned> sel; };

	struct State
	{
		std::vector<Move> moves;		// the step: a clone and what followed it, or a single move or turn
		std::vector<unsigned> sel;		// what was selected after it

		// repeating a clone: copy n is made from the first one by n steps at once,
		// so rounding to the grid never adds up along a long spiral
		bool running = false;
		Move step;
		std::vector<Brush*> base;
		std::vector<unsigned> baseSel;
		unsigned baseId = 0;			// the last command when it began
		std::vector<Made> made;
	};

	State &S()
	{
		static State *s = new State;	// never destroyed: the queue may outlive any static
		return *s;
	}

	std::vector<unsigned> SelectedIds()
	{
		std::vector<unsigned> v;
		for (Brush *b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = b->Next())
			v.push_back(b->uid);
		std::sort(v.begin(), v.end());
		return v;
	}

	unsigned LastId()
	{
		Command *c = g_cmdQueue.LastUndo();
		return c ? c->id : 0;
	}

	bool ReadMove(Command *cmd, Move &m)
	{
		if (CmdTranslate *t = dynamic_cast<CmdTranslate*>(cmd))
		{
			m.mat = glm::translate(dmat4(1), dvec3(t->trans));
			return true;
		}
		if (CmdRotate *r = dynamic_cast<CmdRotate*>(cmd))
		{
			m.turn = true;
			m.deg = r->Degrees();
			m.axis = r->Axis();
			m.center = r->Pivot();
			m.pivoted = Pivot::Active();
			if (r->InPlace() && Selection::HasBrushes())	// a lone entity spins on its own origin
				m.center = g_brSelectedBrushes.Next()->owner->GetOrigin();
			m.yaw = r->Yaw();
			const dvec3 c(m.center);
			m.mat = glm::translate(dmat4(1), c) * glm::rotate(dmat4(1), glm::radians((double)m.deg), dvec3(m.axis)) * glm::translate(dmat4(1), -c);
			return true;
		}
		if (CmdClone *c = dynamic_cast<CmdClone*>(cmd))
		{
			if (!c->IsSingle())
				return false;	// Clone Array, Random Scatter
			m.clone = true;
			m.mat = dmat4(c->Offset());
			return true;
		}
		return false;
	}

	// a whole step as one move
	Move Total(const std::vector<Move> &moves)
	{
		Move t;
		for (const Move &m : moves)
		{
			if (m.turn && !t.turn)
			{	// the centre as it was before the step moved it along
				t.turn = true;
				t.pivoted = m.pivoted;
				t.center = m.pivoted ? m.center : vec3(glm::inverse(t.mat) * glm::dvec4(dvec3(m.center), 1.0));
				t.axis = m.axis;
				t.deg = m.deg;
			}
			t.clone = t.clone || m.clone;
			t.mat = m.mat * t.mat;
			t.yaw += m.yaw;
		}
		return t;
	}

	// the same step for something else: its turn goes about that thing's own centre,
	// or about the working pivot if there is one
	void Recenter(Move &m)
	{
		if (!m.turn || (m.pivoted && !Pivot::Active()))
			return;
		const vec3 to = Pivot::Center();
		const dvec3 d = dvec3(to) - dvec3(m.center);
		m.mat = glm::translate(dmat4(1), d) * m.mat * glm::translate(dmat4(1), -d);
		m.center = to;
	}

	bool Moves(const Move &m)
	{
		for (int c = 0; c < 4; c++)
			for (int r = 0; r < 4; r++)
				if (fabs(m.mat[c][r] - (c == r ? 1.0 : 0.0)) > 0.0001)
					return true;
		return false;
	}

	std::vector<Move> LiveMoves()
	{
		std::vector<Move> v;
		for (const Move &m : S().moves)
			if (!m.id || g_cmdQueue.IsDone(m.id))
				v.push_back(m);
		return v;
	}

	void Nothing(const char *why)
	{
		Log::Print(why);
		Sys_Beep();
	}

	// is this one of the copies the running repeat made?
	bool IsMade(const std::vector<unsigned> &sel)
	{
		if (S().running)
			for (const Made &m : S().made)
				if (m.sel == sel)
					return true;
		return false;
	}

	void RepeatClone(const Move &total)
	{
		State &s = S();
		const std::vector<unsigned> now = SelectedIds();
		const unsigned last = LastId();

		// carry on where the last repeat, or an undo of some of them, left off
		int done = -1;
		if (s.running)
		{
			if (last == s.baseId && (now.empty() || now == s.baseSel))
				done = 0;
			for (size_t i = 0; i < s.made.size() && done < 0; i++)
				if (last == s.made[i].id && (now.empty() || now == s.made[i].sel))
					done = (int)i + 1;
		}
		if (done < 0)
		{
			if (now.empty())
			{
				Nothing("Repeat Transform: select something first.\n");
				return;
			}
			// on from a copy made before: the same step in the world, so it keeps circling.
			// anything else: the same step about its own centre
			const bool same = now == s.sel || IsMade(now);
			Move step = same && s.running && g_cmdQueue.IsDone(s.baseId) ? s.step : total;
			if (!same)
				Recenter(step);
			s.running = true;
			s.step = step;
			s.base.clear();
			for (Brush *b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = b->Next())
				s.base.push_back(b);
			s.baseSel = now;
			s.baseId = last;
			s.made.clear();
			done = 0;
		}
		s.made.resize(done);

		// a path_corner links to the one before it, so each copy comes from the last
		if (s.base.size() == 1 && s.base[0]->owner->GetKeyValue("classname") == "path_corner" && done > 0)
		{
			if (now.empty())
			{
				Nothing("Repeat Transform: select something first.\n");
				return;
			}
			s.base.assign(1, g_brSelectedBrushes.Next());
			s.baseSel = now;
			s.baseId = last;
			s.made.clear();
			done = 0;
		}

		dmat4 m(1);
		for (int i = 0; i <= done; i++)
			m = s.step.mat * m;
		CmdClone *cmd = new CmdClone(s.base, mat4(m), s.step.yaw * (done + 1));
		Selection::DeselectAll();
		if (!g_cmdQueue.Complete(cmd))
			return;
		s.made.push_back({ LastId(), SelectedIds() });
	}
}

void Repeat::Reset()
{
	S() = State();
}

void Repeat::Note(Command *cmd)
{
	if (!cmd || g_cmdQueue.LastUndo() != cmd)
		return;		// it did nothing and is gone already

	std::vector<Move> got;
	if (CmdCompound *c = dynamic_cast<CmdCompound*>(cmd))
	{
		for (Command *part : c->Series())
		{
			Move m;
			if (!ReadMove(part, m))
				return;
			got.push_back(m);
		}
	}
	else
	{
		Move m;
		if (!ReadMove(cmd, m))
			return;
		got.push_back(m);
	}
	if (got.empty())
		return;
	Move n = Total(got);
	n.id = cmd->id;

	State &s = S();
	const std::vector<unsigned> now = SelectedIds();
	if (!s.running && !s.moves.empty() && s.moves.back().id == n.id)
		s.moves.back() = n;		// a nudge that grew
	else
	{
		std::vector<Move> moves = LiveMoves();
		if (IsMade(now) && !n.clone)
		{	// a repeated copy was adjusted: the step that leads to it is the new step
			Move step = s.step;
			step.id = 0;
			moves.assign(1, step);
		}
		else if (now != s.sel)
			moves.clear();
		if (n.clone || moves.empty() || !moves[0].clone)
			moves.clear();		// only a fresh copy collects its moves
		moves.push_back(n);
		s.moves = moves;
	}
	s.sel = now;
	s.running = false;
	s.base.clear();
	s.made.clear();
}

bool Repeat::Can()
{
	return Selection::g_selMode == sel_brush && !S().moves.empty();
}

void Repeat::Again()
{
	State &s = S();
	if (Selection::g_selMode != sel_brush || s.moves.empty())
	{
		Nothing("Repeat Transform: move, rotate or clone something first.\n");
		return;
	}
	std::vector<Move> moves = LiveMoves();
	if (moves.empty())
		moves = s.moves;	// all of it was undone: still the last thing that was done
	const Move total = Total(moves);
	if (!Moves(total))
	{
		Nothing("Repeat Transform: move or rotate the copy first.\n");
		return;
	}
	if (total.clone)
	{
		RepeatClone(total);
		return;
	}

	if (!Selection::HasBrushes())
	{
		Nothing("Repeat Transform: select something first.\n");
		return;
	}
	if (total.turn)
	{
		Move t = total;
		if (SelectedIds() != s.sel)
			Recenter(t);
		CmdRotate *cmd = new CmdRotate();
		cmd->UseBrushes(&g_brSelectedBrushes);
		cmd->TextureLock(g_qeglobals.d_bTextureLock);
		const bool entsOnly = Selection::OnlyPointEntities();
		cmd->EntitiesInPlace(entsOnly && Selection::NumBrushes() == 1 && !Pivot::Active() && !t.pivoted);
		cmd->Rotate(t.deg, t.center, t.axis);
		g_cmdQueue.Complete(cmd);
	}
	else
	{
		CmdTranslate *cmd = new CmdTranslate();
		cmd->UseBrushes(&g_brSelectedBrushes);
		cmd->TextureLock(g_qeglobals.d_bTextureLock);
		cmd->Translate(vec3(total.mat[3]), true);
		g_cmdQueue.Complete(cmd);
	}
	WndMain_UpdateWindows(W_SCENE | W_ENTITY);
}
