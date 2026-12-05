//==============================
//	CmdTextureMod.cpp
//==============================

#include "pre.h"
#include "qe3.h"
#include "CmdTextureMod.h"

CmdTextureMod::CmdTextureMod() : action(TM_NOTSET), Command("Modify Texture")
{
	// 
}

CmdTextureMod::~CmdTextureMod()
{
	
}

void CmdTextureMod::UseFace(Face *f)
{
	assert(action == TM_NOTSET);
	faceList.push_back(f);
	cmdFM.ModifyFace(f);
	state = LIVE;
}

void CmdTextureMod::UseFaces(std::vector<Face*> &fList)
{
	assert(action == TM_NOTSET);
	faceList.insert(faceList.end(), fList.begin(), fList.end());
	cmdFM.ModifyFaces(fList);
	state = LIVE;
}

void CmdTextureMod::UseBrushes(Brush *brList)
{
	assert(action == TM_NOTSET);

	std::vector<Face*> fq;

	for (Brush* b = brList->Next(); b != brList; b = b->Next())
	{
		for (Face* f = b->faces; f; f = f->fnext)
			fq.push_back(f);
	}
	UseFaces(fq);
}

void CmdTextureMod::Shift(int x, int y)
{
	assert(!faceList.empty());
	assert(action == TM_NOTSET || action == TM_SHIFT);

	for (auto flIt = faceList.begin(); flIt != faceList.end(); ++flIt)
	{
		(*flIt)->texdef.shift[0] += x;
		(*flIt)->texdef.shift[1] += y;
	}

	cmdFM.RebuildAll();
	action = TM_SHIFT;
}

void CmdTextureMod::Scale(float x, float y)
{
	assert(!faceList.empty());
	assert(action == TM_NOTSET || action == TM_SCALE);

	for (auto flIt = faceList.begin(); flIt != faceList.end(); ++flIt)
	{
		(*flIt)->texdef.scale[0] += x;
		(*flIt)->texdef.scale[1] += y;
	}

	cmdFM.RebuildAll();
	action = TM_SCALE;
}

// texel position of a world point, the same math as Winding::TextureCoordinates
static void TexMod_Texel(Face *f, const TexDef &td, const dvec3 &p, double &u, double &v)
{
	double s, t;
	if (td.valve)
	{
		s = glm::dot(p, td.axis[0]);
		t = glm::dot(p, td.axis[1]);
	}
	else
	{
		dvec3 vecs[2];
		f->plane.GetTextureAxis(vecs[0], vecs[1]);
		double ss = glm::dot(p, vecs[0]), tt = glm::dot(p, vecs[1]);
		double ang = td.rotate / 180.0 * Q_PI;
		s = cos(ang) * ss - sin(ang) * tt;
		t = sin(ang) * ss + cos(ang) * tt;
	}
	u = s / (td.scale[0] ? td.scale[0] : 1) + td.shift[0];
	v = t / (td.scale[1] ? td.scale[1] : 1) + td.shift[1];
}

/*
turn the texture about the middle of the face, so an aligned texture stays
aligned: changing the angle alone turns it about the world origin, which
slides the pattern across faces that are away from it
*/
void CmdTextureMod::Rotate(float r, bool absolute)
{
	assert(!faceList.empty());
	assert(action == TM_NOTSET || action == TM_ROTATE);

	for (auto flIt = faceList.begin(); flIt != faceList.end(); ++flIt)
	{
		Face *f = *flIt;
		dvec3 mid(0);
		bool haveMid = f->HasWinding() && f->GetWinding().Count() > 0;
		if (haveMid)
		{
			Winding &w = f->GetWinding();
			dvec3 lo(1e30), hi(-1e30);
			for (int i = 0; i < w.Count(); i++)
			{
				lo = glm::min(lo, dvec3(w[i]->point));
				hi = glm::max(hi, dvec3(w[i]->point));
			}
			mid = (lo + hi) * 0.5;
		}
		double u0 = 0, v0 = 0, u1, v1;
		if (haveMid)
			TexMod_Texel(f, f->texdef, mid, u0, v0);

		float to = absolute ? r : f->texdef.rotate + r;
		while (to > 180)
			to -= 360;
		while (to <= -180)
			to += 360;
		f->texdef.SetRotation(to);

		if (haveMid)
		{	// put the texel that was in the middle back there
			TexMod_Texel(f, f->texdef, mid, u1, v1);
			float sh[2] = { (float)(f->texdef.shift[0] + u0 - u1), (float)(f->texdef.shift[1] + v0 - v1) };
			Texture *tex = f->texdef.Tex();
			for (int i = 0; i < 2; i++)
			{
				int size = tex ? (i ? tex->height : tex->width) : 0;
				if (size > 0)
					sh[i] = fmodf(sh[i], (float)size);
				float rd = roundf(sh[i]);
				if (fabsf(sh[i] - rd) < 0.01f)	// no float creep on whole texels
					sh[i] = rd;
				f->texdef.shift[i] = sh[i];
			}
		}
	}

	cmdFM.RebuildAll();
	action = TM_ROTATE;
}


void CmdTextureMod::Modify(void (*change)(Face*, int), int arg)
{
	assert(!faceList.empty());

	for (auto flIt = faceList.begin(); flIt != faceList.end(); ++flIt)
		change(*flIt, arg);

	cmdFM.RebuildAll();
}

//==============================

void CmdTextureMod::Do_Impl() { cmdFM.Do(); }
void CmdTextureMod::Undo_Impl() { cmdFM.Undo(); }
void CmdTextureMod::Redo_Impl() { cmdFM.Redo(); }