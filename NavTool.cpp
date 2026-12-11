//==============================
//	NavTool.cpp
//==============================

#include "pre.h"
#include "qe3.h"
#include "NavTool.h"
#include "WndCamera.h"
#include "WndGrid.h"
#include "WndZChecker.h"
#include "WndTexture.h"
#include "WndGrid.h"
#include "CameraView.h"
#include "GridView.h"
#include "ZView.h"
#include "TextureView.h"
#include "select.h"

NavTool::NavTool() : hotMButton(0), Tool("Navigation", false)	// always on (not modal)
{
}


NavTool::~NavTool()
{
}

bool NavTool::Input3D(UINT uMsg, WPARAM wParam, LPARAM lParam, CameraView &v, WndCamera &vWnd)
{
	int		xPos, yPos;
	int mbtn = MouseButtonForMessage(uMsg);

	switch (uMsg)
	{
	case WM_KEYDOWN:
		if (hot)
		{
			if (wParam == VK_NEXT || wParam == VK_PRIOR)
				return false;
			//MsgToXY(lParam, vWnd, xPos, yPos);
			//if (wParam == VK_SHIFT)
			//	v.SetOrbit();	// TODO: what
			return true;
		}
		if (QE_KeyDown(wParam, lParam))
			return true;
		return false;

	/*case WM_KEYUP:
		if (QE_KeyUp(wParam))
			return 0;
		else
			return DefWindowProc(w_hwnd, uMsg, wParam, lParam);*/

	case WM_REALTIME:
		vWnd.RealtimeControl(g_deltaTime);
		return false;

	case WM_MOUSEWHEEL:
		//Focus();
		//if (hotMButton) return false;	// allow mwheel forward/backward/etc while rmb-aiming
		vWnd.GetMsgXY(lParam, xPos, yPos);
		vWnd.MouseWheel(xPos, yPos, (short)HIWORD(wParam) > 0, wParam);
		WndMain_UpdateWindows(W_SCENE);
		return true;

	case WM_MBUTTONDOWN:
	case WM_RBUTTONDOWN:
	case WM_LBUTTONDOWN:
		if (hotMButton) return false;
		hotMButton = mbtn;
		hot = true;
		SetCapture(vWnd.wHwnd);
		vWnd.GetMsgXY(lParam, xPos, yPos);
		vWnd.MouseDown(xPos, yPos, mbtn, wParam);
		return true;

	case WM_MBUTTONUP:
	case WM_RBUTTONUP:
	case WM_LBUTTONUP:
		if (mbtn != hotMButton) return false;
		vWnd.GetMsgXY(lParam, xPos, yPos);
		vWnd.MouseUp(xPos, yPos, mbtn, wParam);
		//if (!(wParam & (MK_LBUTTON | MK_RBUTTON | MK_MBUTTON)))
		if (!(wParam & hotMButton))
			ReleaseCapture();
		hotMButton = 0;
		hot = false;
		return false;

	case WM_MOUSEMOVE:
		vWnd.GetMsgXY(lParam, xPos, yPos);
		WPARAM mBtnFilter = wParam & ((MK_LBUTTON | MK_RBUTTON | MK_MBUTTON) - hotMButton);
		vWnd.MouseMoved(xPos, yPos, wParam - mBtnFilter); // filter buttons we aren't responding to
		return hot;
	}
	return hot;
}

bool NavTool::Input2D(UINT uMsg, WPARAM wParam, LPARAM lParam, GridView &v, WndGrid &vWnd)
{
	int		xPos, yPos;
	vec3	coord;
	int mbtn = MouseButtonForMessage(uMsg);

	switch (uMsg)
	{
	case WM_KEYDOWN:
		return (QE_KeyDown(wParam, lParam) || hot);
	//case WM_KEYUP:
	//	return QE_KeyUp(wParam);

	case WM_MOUSEWHEEL:
		if (hotMButton) return false;
		vWnd.GetMsgXY(lParam, xPos, yPos);
		v.ScreenToWorld(xPos, yPos, coord);
		if (wParam & MK_CONTROL)
		{	// cycle through the brushes under the mouse
			vec3 rayDir;
			coord[v.GetAxis()] = g_cfgEditor.MapSize / 2;
			rayDir[v.GetAxis()] = -1;
			Selection::Drill(coord, rayDir, (short)HIWORD(wParam) > 0);
			WndMain_UpdateWindows(W_SCENE | W_ENTITY);
			return true;
		}
		if ((short)HIWORD(wParam) < 0)
			v.ZoomOut(coord);
		else
			v.ZoomIn(coord);
		WndMain_UpdateWindows(W_XY);
		return true;

	case WM_MBUTTONDOWN:
	case WM_RBUTTONDOWN:
	case WM_LBUTTONDOWN:
		if (hotMButton) return false;
		hotMButton = mbtn;
		hot = true;
		SetCapture(vWnd.wHwnd);
		vWnd.GetMsgXY(lParam, xPos, yPos);
		vWnd.MouseDown(xPos, yPos, mbtn, wParam);
		return true;

	case WM_MBUTTONUP:
	case WM_RBUTTONUP:
	case WM_LBUTTONUP:
		if (mbtn != hotMButton) return false;
		vWnd.GetMsgXY(lParam, xPos, yPos);
		vWnd.MouseUp(xPos, yPos, mbtn, wParam);
		//if (!(wParam & (MK_LBUTTON | MK_RBUTTON | MK_MBUTTON)))
		if (!(wParam & hotMButton))
			ReleaseCapture();
		hotMButton = 0;
		hot = false;
		return false;

	case WM_MOUSEMOVE:
		vWnd.GetMsgXY(lParam, xPos, yPos);
		WPARAM mBtnFilter = wParam & ((MK_LBUTTON | MK_RBUTTON | MK_MBUTTON) - hotMButton);
		vWnd.MouseMoved(xPos, yPos, wParam - mBtnFilter); // filter buttons we aren't responding to
		return false;
	}
	return false;
}

bool NavTool::Input1D(UINT uMsg, WPARAM wParam, LPARAM lParam, ZView &v, WndZChecker &vWnd)
{
	int		xPos, yPos;
	int mbtn = MouseButtonForMessage(uMsg);

	switch (uMsg)
	{
	case WM_KEYDOWN:
		return (QE_KeyDown(wParam, lParam) || hot);
	/*case WM_KEYUP:
		return QE_KeyUp(wParam);*/

	case WM_MOUSEWHEEL:
		if (hotMButton) return false;
		if (wParam & MK_CONTROL)
		{
			if ((short)HIWORD(wParam) < 0)
				v.ScaleDown();
			else
				v.ScaleUp();
		}
		else
		{
			float fwd = 64;
			if ((short)HIWORD(wParam) < 0) fwd *= -1;
			if (wParam & MK_SHIFT) fwd *= 4;
			v.Scroll(fwd);
		}
		WndMain_UpdateWindows(W_Z);
		return true;

	case WM_MBUTTONDOWN:
	case WM_RBUTTONDOWN:
	case WM_LBUTTONDOWN:
		if (hotMButton) return false;
		hotMButton = mbtn;
		SetCapture(g_hwndZ);
		MsgToXY(lParam, vWnd, xPos, yPos);
		vWnd.MouseDown(xPos, yPos, mbtn, wParam);
		WndMain_UpdateWindows(W_Z);
		return true;

	case WM_MBUTTONUP:
	case WM_RBUTTONUP:
	case WM_LBUTTONUP:
		if (mbtn != hotMButton) return false;
		MsgToXY(lParam, vWnd, xPos, yPos);
		vWnd.MouseUp(xPos, yPos, mbtn, wParam);
		WndMain_UpdateWindows(W_Z);
		//if (!(wParam & (MK_LBUTTON | MK_RBUTTON | MK_MBUTTON)))
		if (!(wParam & hotMButton))
			ReleaseCapture();
		hotMButton = 0;
		return false;

	case WM_MOUSEMOVE:
		MsgToXY(lParam, vWnd, xPos, yPos);
		WPARAM mBtnFilter = wParam & ((MK_LBUTTON | MK_RBUTTON | MK_MBUTTON) - hotMButton);
		vWnd.MouseMoved(xPos, yPos, wParam - mBtnFilter); // filter buttons we aren't responding to
		WndMain_UpdateWindows(W_Z);
		return false;
	}
	return hot;
}

bool NavTool::InputTex(UINT uMsg, WPARAM wParam, LPARAM lParam, TextureView &v, WndTexture &vWnd)
{
	int xPos, yPos;
	int mbtn = MouseButtonForMessage(uMsg);

	switch (uMsg)
	{
	case WM_KEYDOWN:
		return (QE_KeyDown(wParam, lParam) || hot);
	//case WM_KEYUP:
	//	return QE_KeyUp(wParam);

	case WM_MOUSEWHEEL:
		if (hotMButton) return false;
		if (wParam & MK_CONTROL)
		{
			if ((short)HIWORD(wParam) < 0)
				v.Scale(0.8f);
			else
				v.Scale(1.25f);
		}
		else
		{
			v.Scroll(((short)HIWORD(wParam) < 0) ? -64.0f : 64.0f, (wParam & MK_SHIFT) > 0);
		}
		WndMain_UpdateWindows(W_TEXTURE);
		return true;

	case WM_MBUTTONDOWN:
	case WM_RBUTTONDOWN:
	case WM_LBUTTONDOWN:
		if (hotMButton) return false;
		hotMButton = mbtn;
		SetCapture(vWnd.wHwnd);
		xPos = (short)LOWORD(lParam);  // horizontal position of cursor 
		yPos = (short)HIWORD(lParam);  // vertical position of cursor 

		vWnd.MouseDown(xPos, yPos, mbtn, wParam);
		return true;

	case WM_MBUTTONUP:
	case WM_RBUTTONUP:
	case WM_LBUTTONUP:
		if (mbtn != hotMButton) return false;
		xPos = (short)LOWORD(lParam);  // horizontal position of cursor 
		yPos = (short)HIWORD(lParam);  // vertical position of cursor 

		vWnd.MouseUp(xPos, yPos, mbtn, wParam);
		//if (!(wParam & (MK_LBUTTON | MK_RBUTTON | MK_MBUTTON)))
		if (!(wParam & hotMButton))
			ReleaseCapture();
		hotMButton = 0;

		return false;

	case WM_MOUSEMOVE:
		xPos = (short)LOWORD(lParam);  // horizontal position of cursor 
		yPos = (short)HIWORD(lParam);  // vertical position of cursor 

		WPARAM mBtnFilter = wParam & ((MK_LBUTTON | MK_RBUTTON | MK_MBUTTON) - hotMButton);
		vWnd.MouseMoved(xPos, yPos, wParam - mBtnFilter); // filter buttons we aren't responding to

		return false;
	}
	return false;
}

bool NavTool::Input(UINT uMsg, WPARAM wParam, LPARAM lParam)
{
	return false;
}

int NavTool::MouseButtonForMessage(UINT msg)
{
	switch (msg) {
	case WM_MBUTTONUP:
	case WM_MBUTTONDOWN:
		return MK_MBUTTON;
	case WM_LBUTTONUP:
	case WM_LBUTTONDOWN:
		return MK_LBUTTON;
	case WM_RBUTTONUP:
	case WM_RBUTTONDOWN:
		return MK_RBUTTON;
	default:
		return 0;
	}
	return 0;
}

WPARAM NavTool::FilterWParam(const WPARAM wpIn, const int mbtn)
{
	int filt = (VK_LBUTTON | VK_MBUTTON | VK_RBUTTON) - mbtn;
	return wpIn - (wpIn & filt);
}

//==============================
//	MeasureTool
//
//	Radiant-style ruler: Shift + right-drag in a 2D view draws a line from the
//	press point (snapped to the grid) with its length and per-axis deltas. Nothing
//	is added to the map; the ruler goes on release and the result is printed to
//	the console. Always on (not modal), created last so it sees the drag first.
//==============================

#include "GridViewRenderer.h"
#include "WndMain.h"

class MeasureTool : public Tool
{
public:
	MeasureTool() : Tool("Measure", false) {}

	bool Input2D(UINT uMsg, WPARAM wParam, LPARAM lParam, GridView &v, WndGrid &vWnd) override
	{
		int x, y;
		switch (uMsg)
		{
		case WM_RBUTTONDOWN:
			if (hot || !(wParam & MK_SHIFT) || (wParam & (MK_LBUTTON | MK_MBUTTON | MK_CONTROL)))
				return false;
			vWnd.GetMsgXY(lParam, x, y);
			v.ScreenToWorldSnapped(x, y, start);
			end = start;
			view = &v;
			hot = true;
			SetCapture(vWnd.wHwnd);
			Report();
			return true;

		case WM_MOUSEMOVE:
			if (!hot || view != &v)
				return false;
			vWnd.GetMsgXY(lParam, x, y);
			v.ScreenToWorldSnapped(x, y, end);
			Report();
			WndMain_UpdateWindows(W_XY);
			return true;

		case WM_RBUTTONUP:
			if (!hot)
				return false;
			if (end != start)
			{
				char label[96];
				Label(label, sizeof(label));
				Log::Print(_S("Measure: %s\n") << label);
			}
			Finish();
			if (!(wParam & (MK_LBUTTON | MK_MBUTTON)))
				ReleaseCapture();
			return true;	// no context menu after a measure

		case WM_KEYDOWN:
			if (hot && wParam == VK_ESCAPE)
			{
				Finish();
				ReleaseCapture();
				return true;
			}
			return hot;

		case WM_LBUTTONDOWN:
		case WM_MBUTTONDOWN:
			return hot;	// swallow other buttons mid-measure
		}
		return false;
	}

	bool Draw2D(GridViewRenderer &gr) override
	{
		if (!hot || !view || gr.GetDisplayView() != (DisplayView*)view)
			return false;

		const int u = view->DimU(), w = view->DimV();
		const float px = 1.0f / view->GetScale();	// one screen pixel in map units

		glPushAttrib(GL_ENABLE_BIT | GL_LINE_BIT | GL_CURRENT_BIT);
		glDisable(GL_DEPTH_TEST);
		glDisable(GL_TEXTURE_2D);
		glColor3f(1.0f, 0.85f, 0.2f);	// stands out from selection red and tool blue
		glLineWidth(1.0f);

		vec3 dir = end - start;
		vec3 side(0.0f);
		float len2 = dir[u] * dir[u] + dir[w] * dir[w];
		if (len2 > 0)
		{
			float l = sqrtf(len2);
			side[u] = -dir[w] / l * 5.0f * px;
			side[w] = dir[u] / l * 5.0f * px;
		}

		glBegin(GL_LINES);
		glVertex3fv(&start.x);	glVertex3fv(&end.x);
		vec3 a = start + side, b = start - side, c = end + side, d = end - side;
		glVertex3fv(&a.x);	glVertex3fv(&b.x);
		glVertex3fv(&c.x);	glVertex3fv(&d.x);
		glEnd();

		char label[96];
		Label(label, sizeof(label));
		vec3 mid = (start + end) * 0.5f;
		mid[u] += 8.0f * px;
		mid[w] += 8.0f * px;
		glRasterPos3fv(&mid.x);
		glCallLists((GLsizei)strlen(label), GL_UNSIGNED_BYTE, label);

		glPopAttrib();
		return false;	// the selection still draws
	}

private:
	vec3 start, end;
	GridView *view = nullptr;

	void Label(char *buf, size_t n)
	{
		static const char axisName[3] = { 'x', 'y', 'z' };
		const int u = view->DimU(), w = view->DimV();
		float du = fabsf(end[u] - start[u]), dw = fabsf(end[w] - start[w]);
		snprintf(buf, n, "%g  (%c %g, %c %g)", sqrtf(du * du + dw * dw), axisName[u], du, axisName[w], dw);
	}

	void Report()
	{
		char label[96], msg[128];
		Label(label, sizeof(label));
		snprintf(msg, sizeof(msg), "Measure: %s", label);
		WndMain_Status(msg, 0);
	}

	void Finish()
	{
		hot = false;
		view = nullptr;
		WndMain_UpdateWindows(W_XY);
	}
};

void MeasureTool_Create()
{
	new MeasureTool();
}

//==============================
//	LightDragTool
//
//	NetRadiant-style light power drag: with one light selected and Show Light
//	Radius on, the rim of its reach in a 2D view is a handle. Left-drag it to
//	set the "light" key (radius x wait, steps of 5; hold Shift for steps of 1).
//	One undo step per drag. Everything off the rim is left to the other tools.
//==============================

#include "CmdSetKeyvalue.h"

class LightDragTool : public Tool
{
public:
	LightDragTool() : Tool("Light Drag", false) {}

	bool Input2D(UINT uMsg, WPARAM wParam, LPARAM lParam, GridView &v, WndGrid &vWnd) override
	{
		int x, y;
		switch (uMsg)
		{
		case WM_MOUSEMOVE:
			vWnd.GetMsgXY(lParam, x, y);
			if (hot)
			{
				SetRadius(v, x, y, !!(wParam & MK_SHIFT));
				return true;
			}
			if (!(wParam & (MK_LBUTTON | MK_RBUTTON | MK_MBUTTON)) && OnRim(v, x, y))
				SetCursor(LoadCursor(NULL, IDC_SIZEALL));	// a hint that the rim can be grabbed
			return false;

		case WM_LBUTTONDOWN:
			if (hot || (wParam & (MK_SHIFT | MK_CONTROL)) || AltDown())
				return false;
			vWnd.GetMsgXY(lParam, x, y);
			if (!OnRim(v, x, y))
				return false;
			ent = TheLight();
			oldValue = ent->GetKeyValue("light");
			view = &v;
			hot = true;
			SetCapture(vWnd.wHwnd);
			SetCursor(LoadCursor(NULL, IDC_SIZEALL));
			return true;

		case WM_LBUTTONUP:
			if (!hot)
				return false;
			Finish(true);
			if (!(wParam & (MK_RBUTTON | MK_MBUTTON)))
				ReleaseCapture();
			return true;

		case WM_KEYDOWN:
			if (hot && wParam == VK_ESCAPE)
			{
				Finish(false);
				ReleaseCapture();
				return true;
			}
			return hot;

		case WM_RBUTTONDOWN:
			if (hot)
			{	// right-click cancels, like other drags
				Finish(false);
				ReleaseCapture();
				return true;
			}
			return false;
		}
		return false;
	}

private:
	Entity *ent = nullptr;
	std::string oldValue;
	GridView *view = nullptr;

	// the one selected light whose reach is drawn, or null
	static Entity* TheLight()
	{
		if (!g_cfgUI.ShowLightRadius || !Selection::HasBrushes())
			return nullptr;
		Brush *b = g_brSelectedBrushes.Next();
		if (b->Next() != &g_brSelectedBrushes)
			return nullptr;	// more than one thing selected
		Entity *e = b->owner;
		if (!e->IsPoint() || !(e->eclass->showFlags & EFL_LIGHT) || !e->GetKeyValue("_surface").empty())
			return nullptr;
		return e;
	}

	static float Wait(Entity *e)
	{
		float w = e->GetKeyValueFloat("wait");
		return w > 0 ? w : 1.0f;
	}

	static float Reach(Entity *e)
	{
		float r = e->GetKeyValueFloat("light");
		if (!r)
			r = 300;
		return r / Wait(e);
	}

	static vec3 Center(Entity *e)
	{
		Brush *b = e->brushes.ENext();
		return (b->mins + b->maxs) * 0.5f;	// where the 2D reach is drawn from
	}

	bool OnRim(GridView &v, int x, int y)
	{
		Entity *e = TheLight();
		if (!e)
			return false;
		vec3 p;
		v.ScreenToWorld(x, y, p);
		vec3 c = Center(e);
		int u = v.DimU(), w = v.DimV();
		float d = sqrtf((p[u] - c[u]) * (p[u] - c[u]) + (p[w] - c[w]) * (p[w] - c[w]));
		return fabsf(d - Reach(e)) * v.GetScale() <= 5.0f;	// within 5 pixels of the rim
	}

	void SetRadius(GridView &v, int x, int y, bool fine)
	{
		if (!ent || view != &v)
			return;
		vec3 p;
		v.ScreenToWorld(x, y, p);
		vec3 c = Center(ent);
		int u = v.DimU(), w = v.DimV();
		float d = sqrtf((p[u] - c[u]) * (p[u] - c[u]) + (p[w] - c[w]) * (p[w] - c[w]));
		int step = fine ? 1 : 5;
		int value = (int)(floorf(d * Wait(ent) / step + 0.5f) * step);
		if (value < 10)
			value = 10;
		ent->SetKeyValue("light", value);	// live, made official on release
		char msg[64];
		sprintf(msg, "light %d", value);
		WndMain_Status(msg, 0);
		WndMain_UpdateWindows(W_SCENE | W_ENTITY);
	}

	void Finish(bool keep)
	{
		hot = false;
		Entity *e = ent;
		ent = nullptr;
		view = nullptr;
		if (!e)
			return;
		std::string newValue = e->GetKeyValue("light");
		// put the old value back, then let a command make the change so it can be undone
		if (oldValue.empty())
			e->DeleteKeyValue("light");
		else
			e->SetKeyValue("light", oldValue);
		if (keep && newValue != oldValue)
		{
			try
			{
				CmdSetKeyvalue *cmd = new CmdSetKeyvalue("light", newValue);
				cmd->AddEntity(e);
				g_cmdQueue.Complete(cmd);
			}
			catch (...) {}
		}
		WndMain_UpdateWindows(W_SCENE | W_ENTITY);
	}
};

void LightDragTool_Create()
{
	new LightDragTool();
}

#include "map.h"

//==============================
//	JumpPeakTool
//
//	With one trigger_push selected, its target (the info_notnull at the peak of
//	the arc) is a handle: left-drag it without selecting it first. 2D: it follows
//	the cursor in the view's plane (side views set the height). 3D: it slides
//	level, at its height. Shift: no grid snap. One undo step; Esc or right-click
//	cancels. Without this, a drag off the selected trigger resizes the trigger.
//==============================

class JumpPeakTool : public Tool
{
public:
	JumpPeakTool() : Tool("Jump Peak Drag", false) {}

	bool Input2D(UINT uMsg, WPARAM wParam, LPARAM lParam, GridView &v, WndGrid &vWnd) override
	{
		int x, y;
		vec3 p;
		switch (uMsg)
		{
		case WM_MOUSEMOVE:
			vWnd.GetMsgXY(lParam, x, y);
			if (hot)
			{
				if (view2D == &v)
				{
					v.ScreenToWorld(x, y, p);
					vec3 o = ent->GetOrigin();
					o[v.DimU()] = Snap(p[v.DimU()], !(wParam & MK_SHIFT));
					o[v.DimV()] = Snap(p[v.DimV()], !(wParam & MK_SHIFT));
					MoveTo(o);
				}
				return true;
			}
			if (!(wParam & (MK_LBUTTON | MK_RBUTTON | MK_MBUTTON)) && On2D(v, x, y))
				SetCursor(LoadCursor(NULL, IDC_SIZEALL));
			return false;

		case WM_LBUTTONDOWN:
			if (hot || (wParam & (MK_SHIFT | MK_CONTROL)) || AltDown())
				return false;
			vWnd.GetMsgXY(lParam, x, y);
			if (!On2D(v, x, y))
				return false;
			view2D = &v;
			Begin(vWnd.wHwnd);
			return true;
		}
		return Common(uMsg, wParam);
	}

	bool Input3D(UINT uMsg, WPARAM wParam, LPARAM lParam, CameraView &v, WndCamera &vWnd) override
	{
		int x, y;
		switch (uMsg)
		{
		case WM_MOUSEMOVE:
			vWnd.GetMsgXY(lParam, x, y);
			if (hot)
			{
				vec3 ray, o = ent->GetOrigin(), org = v.GetOrigin();
				v.PointToRay(x, y, ray);
				if (in3D && fabs(ray.z) > 1e-4f)
				{	// level with the peak, where the cursor's ray crosses its height
					const float t = (o.z - org.z) / ray.z;
					if (t > 0)
					{
						const vec3 h = org + ray * t;
						const bool snap = !(wParam & MK_SHIFT);
						MoveTo(vec3(Snap(h.x, snap), Snap(h.y, snap), o.z));
					}
				}
				return true;
			}
			if (!(wParam & (MK_LBUTTON | MK_RBUTTON | MK_MBUTTON)) && On3D(v, x, y))
				SetCursor(LoadCursor(NULL, IDC_SIZEALL));
			return false;

		case WM_LBUTTONDOWN:
			if (hot || (wParam & (MK_SHIFT | MK_CONTROL)) || AltDown())
				return false;
			vWnd.GetMsgXY(lParam, x, y);
			if (!On3D(v, x, y))
				return false;
			in3D = true;
			Begin(vWnd.wHwnd);
			return true;
		}
		return Common(uMsg, wParam);
	}

private:
	Entity *ent = nullptr;
	vec3 oldOrg = vec3(0);
	GridView *view2D = nullptr;
	bool in3D = false;

	// the peak of the one selected trigger_push: its target point entity, or null
	static Entity* Peak()
	{
		Entity *pad = nullptr;
		for (Brush *b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = b->Next())
		{
			if (!b->owner || (pad && b->owner != pad))
				return nullptr;
			pad = b->owner;
		}
		if (!pad || pad->IsPoint() || pad->GetKeyValue("classname") != "trigger_push")
			return nullptr;
		const std::string tname = pad->GetKeyValue("target");
		if (tname.empty())
			return nullptr;
		for (Entity *t = g_map.entities.Next(); t != &g_map.entities; t = t->Next())
			if (t != pad && t->IsPoint() && t->GetKeyValue("targetname") == tname && t->brushes.ENext() != &t->brushes)
				return t;
		return nullptr;
	}

	static float Snap(float f, bool snap)
	{
		const float g = (float)g_qeglobals.d_nGridSize;
		return snap && g > 0 ? floorf(f / g + 0.5f) * g : f;
	}

	bool On2D(GridView &v, int x, int y)
	{
		Entity *e = Peak();
		if (!e)
			return false;
		vec3 p;
		v.ScreenToWorld(x, y, p);
		Brush *b = e->brushes.ENext();
		const float slop = 4.0f / v.GetScale();
		for (int a : { v.DimU(), v.DimV() })
			if (p[a] < b->mins[a] - slop || p[a] > b->maxs[a] + slop)
				return false;
		return true;
	}

	bool On3D(CameraView &v, int x, int y)
	{
		Entity *e = Peak();
		if (!e)
			return false;
		vec3 ray;
		v.PointToRay(x, y, ray);
		Brush *b = e->brushes.ENext();
		const vec3 org = v.GetOrigin(), lo = b->mins - vec3(4), hi = b->maxs + vec3(4);
		float t0 = 0, t1 = 1e9f;	// slab test
		for (int a = 0; a < 3; a++)
		{
			if (fabs(ray[a]) < 1e-6f)
			{
				if (org[a] < lo[a] || org[a] > hi[a])
					return false;
				continue;
			}
			float ta = (lo[a] - org[a]) / ray[a], tb = (hi[a] - org[a]) / ray[a];
			if (ta > tb)
				std::swap(ta, tb);
			t0 = std::max(t0, ta);
			t1 = std::min(t1, tb);
		}
		return t0 <= t1;
	}

	void Begin(HWND wnd)
	{
		ent = Peak();
		oldOrg = ent->GetOrigin();
		hot = true;
		SetCapture(wnd);
		SetCursor(LoadCursor(NULL, IDC_SIZEALL));
	}

	void MoveTo(const vec3 &o)
	{
		if (!ent || o == ent->GetOrigin())
			return;
		ent->SetOrigin(o);	// live; made official on release
		char msg[64];
		sprintf(msg, "peak %d %d %d", (int)o.x, (int)o.y, (int)o.z);
		WndMain_Status(msg, 0);
		WndMain_UpdateWindows(W_SCENE | W_ENTITY);
	}

	bool Common(UINT uMsg, WPARAM wParam)
	{
		switch (uMsg)
		{
		case WM_LBUTTONUP:
			if (!hot)
				return false;
			Finish(true);
			if (!(wParam & (MK_RBUTTON | MK_MBUTTON)))
				ReleaseCapture();
			return true;
		case WM_KEYDOWN:
			if (hot && wParam == VK_ESCAPE)
			{
				Finish(false);
				ReleaseCapture();
				return true;
			}
			return hot;
		case WM_RBUTTONDOWN:
			if (hot)
			{
				Finish(false);
				ReleaseCapture();
				return true;
			}
			return false;
		}
		return false;
	}

	void Finish(bool keep)
	{
		hot = false;
		view2D = nullptr;
		in3D = false;
		Entity *e = ent;
		ent = nullptr;
		if (!e)
			return;
		const vec3 now = e->GetOrigin();
		e->SetOrigin(oldOrg);	// back, then a command moves it so it can be undone
		if (keep && now != oldOrg)
		{
			try
			{
				char val[64];
				sprintf(val, "%d %d %d", (int)floorf(now.x + 0.5f), (int)floorf(now.y + 0.5f), (int)floorf(now.z + 0.5f));
				CmdSetKeyvalue *cmd = new CmdSetKeyvalue("origin", val);
				cmd->AddEntity(e);
				g_cmdQueue.Complete(cmd);
			}
			catch (...) {}
		}
		WndMain_UpdateWindows(W_SCENE | W_ENTITY);
	}
};

void JumpPeakTool_Create()
{
	new JumpPeakTool();
}
