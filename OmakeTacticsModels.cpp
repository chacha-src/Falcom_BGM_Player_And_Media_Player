#include "stdafx.h"
#include "OmakeTacticsModels.h"
#include "OmakeTacticsData.h"
#include <math.h>

namespace otac {

static const float PI = 3.14159265f;

static const char* const kClipNames[CL_COUNT] = {
	"Idle", "Walking_A", "Running_A", "1H_Melee_Attack_Chop", "1H_Melee_Attack_Slice_Diagonal", "1H_Melee_Attack_Stab",
	"2H_Melee_Attack_Chop", "2H_Melee_Attack_Spin", "1H_Ranged_Shoot", "2H_Ranged_Shoot",
	"Spellcast_Shoot", "Spellcast_Raise", "Spellcast_Long", "Hit_A", "Hit_B", "Death_A", "Cheer", "Block", "Dodge_Backward", "2H_Melee_Idle",
	"Throw", "Unarmed_Melee_Attack_Punch_A", "Jump_Full_Short", "Interact", "Taunt", "Spawn_Ground", "Use_Item",
	"Idle_GlanceL", "Idle_GlanceR", "Idle_Look", "Idle_Stretch", "Idle_Shift", "Idle_Cross",
	"Stun_Loop", "Confuse_Loop"
};

static int Pal(int row, int col) { return row * 16 + col; }

// ============================================================ ジオメトリ組立
struct Geo {
	Buf<V3> p, n;
	Buf<int> pal, b0, b1;
	Buf<float> w1;
	Buf<DWORD> col;
	Buf<WORD> idx;
	int curBone, curBone2;
	float curW2;
	int curPal;
	DWORD curCol;
	Geo() : curBone(0), curBone2(-1), curW2(0), curPal(Pal(0, 15)), curCol(0xFFFFFFFF) {}
	void Clear() {
		p.clear(); n.clear(); pal.clear(); b0.clear(); b1.clear(); w1.clear(); col.clear(); idx.clear();
		curBone = 0; curBone2 = -1; curW2 = 0; curPal = Pal(0, 15); curCol = 0xFFFFFFFF;
	}

	int V(V3 pos, V3 nrm)
	{
		p.push_back(pos); n.push_back(Norm(nrm));
		pal.push_back(curPal); b0.push_back(curBone); b1.push_back(curBone2); w1.push_back(curW2);
		col.push_back(curCol);
		return (int)p.size() - 1;
	}
	void T(int a, int b, int c)
	{
		V3 fn = Cross(p[b] - p[a], p[c] - p[a]);
		V3 avg = n[a] + n[b] + n[c];
		if (Dot(fn, avg) >= 0) { idx.push_back((WORD)a); idx.push_back((WORD)b); idx.push_back((WORD)c); }
		else { idx.push_back((WORD)a); idx.push_back((WORD)c); idx.push_back((WORD)b); }
	}
	// 単位球を r でスケールし xf で配置。keep(d) で部分球
	template <class F>
	void Ellipsoid(const M4& xf, V3 r, int seg, int rings, F keep)
	{
		if (seg > 62) seg = 62;
		if (rings > 62) rings = 62;
		int base = (int)p.size();
		unsigned char ok[64 * 64];
		for (int i = 0; i <= rings; i++) {
			float th = PI * i / rings;
			for (int j = 0; j <= seg; j++) {
				float ph = 2 * PI * j / seg;
				V3 d = v3(sinf(th) * cosf(ph), cosf(th), sinf(th) * sinf(ph));
				V3 lp = v3(d.x * r.x, d.y * r.y, d.z * r.z);
				V3 ln = v3(d.x / max(1e-4f, r.x), d.y / max(1e-4f, r.y), d.z / max(1e-4f, r.z));
				V(MXformPt(xf, lp), MXformDir(xf, ln));
				ok[i * (seg + 1) + j] = keep(d) ? 1 : 0;
			}
		}
		for (int i = 0; i < rings; i++) for (int j = 0; j < seg; j++) {
			int a = i * (seg + 1) + j, b = a + 1, c = a + seg + 1, d = c + 1;
			if (!(ok[a] && ok[b] && ok[c] && ok[d])) continue;
			if (i > 0) T(base + a, base + c, base + b);
			if (i < rings - 1) T(base + b, base + c, base + d);
		}
	}
	void Ellipsoid(const M4& xf, V3 r, int seg = 12, int rings = 8)
	{
		Ellipsoid(xf, r, seg, rings, [](V3) { return true; });
	}
	void Sphere(V3 c, V3 r, int seg = 12, int rings = 8) { Ellipsoid(MTrans(c.x, c.y, c.z), r, seg, rings); }
	// 背中に沿う髪の束。center は長さ方向、halfW は左右の半幅、thick は厚み。+Z が外側。
	void Lock(const V3* center, int rows, const float* halfW, float thick)
	{
		const int cols = 5;
		if (!center || !halfW || rows < 2) return;
		int base = (int)p.size();
			for (int i = 0; i < rows; i++) {
				for (int layer = 0; layer < 2; layer++) {
					// 内側は中心線（頭と服の外）、外側だけ +Z へ厚みを足す。中にめり込まない。
					float s = layer ? thick : 0.f;
					V3 nrm = layer ? v3(0, 0, 1) : v3(0, 0, -1);
				for (int j = 0; j < cols; j++) {
					float u = (j / (float)(cols - 1)) * 2.f - 1.f;
					V(center[i] + v3(u * halfW[i], 0, s), nrm);
				}
			}
		}
		for (int i = 0; i < rows - 1; i++) for (int layer = 0; layer < 2; layer++) for (int j = 0; j < cols - 1; j++) {
			int a = base + (i * 2 + layer) * cols + j;
			int b = a + 1;
			int c = base + ((i + 1) * 2 + layer) * cols + j;
			int d = c + 1;
			if (layer) { T(a, c, b); T(b, c, d); }
			else { T(a, b, c); T(b, d, c); }
		}
	}
	// a→b に沿った楕円体
	void Limb(V3 a, V3 b, float ra, float rb = -1)
	{
		if (rb < 0) rb = ra;
		V3 d = b - a;
		float L = Len(d);
		if (L < 1e-4f) return;
		V3 y = d * (1.f / L);
		V3 x = Norm(Cross(fabsf(y.y) > .9f ? v3(1, 0, 0) : v3(0, 1, 0), y));
		V3 z = Cross(x, y);
		V3 c = (a + b) * .5f;
		float rr = (ra + rb) * .5f;
		M4 m = MIdent();
		m.m[0] = x.x; m.m[1] = x.y; m.m[2] = x.z;
		m.m[4] = y.x; m.m[5] = y.y; m.m[6] = y.z;
		m.m[8] = z.x; m.m[9] = z.y; m.m[10] = z.z;
		m.m[12] = c.x; m.m[13] = c.y; m.m[14] = c.z;
		Ellipsoid(m, v3(rr, L * .5f + rr * .3f, rr), 10, 6);
	}
	// 底面中心 a から先端 b への円錐
	void Cone(V3 a, V3 b, float r, int seg = 8)
	{
		V3 d = b - a;
		float L = Len(d);
		if (L < 1e-4f) return;
		V3 y = d * (1.f / L);
		V3 x = Norm(Cross(fabsf(y.y) > .9f ? v3(1, 0, 0) : v3(0, 1, 0), y));
		V3 z = Cross(x, y);
		int base = (int)p.size();
		for (int j = 0; j < seg; j++) {
			float ph = 2 * PI * j / seg;
			V3 rd = x * cosf(ph) + z * sinf(ph);
			V(a + rd * r, rd * L + y * r);
		}
		for (int j = 0; j < seg; j++) {
			float ph = 2 * PI * (j + .5f) / seg;
			V3 rd = x * cosf(ph) + z * sinf(ph);
			V(b, rd * L + y * r);
		}
		int ca = V(a, y * -1.f);
		for (int j = 0; j < seg; j++) {
			int j1 = (j + 1) % seg;
			T(base + j, base + j1, base + seg + j);
			int q0 = V(p[base + j], y * -1.f), q1 = V(p[base + j1], y * -1.f);
			T(ca, q1, q0);
		}
	}
	void Box(V3 c, V3 h, const M4* rot = NULL)
	{
		static const int F[6][4] = { { 1, 3, 7, 5 }, { 0, 4, 6, 2 }, { 2, 6, 7, 3 }, { 0, 1, 5, 4 }, { 4, 5, 7, 6 }, { 0, 2, 3, 1 } };
		static const float N[6][3] = { { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 }, { 0, 0, 1 }, { 0, 0, -1 } };
		V3 cn[8];
		for (int i = 0; i < 8; i++) {
			V3 o = v3((i & 1) ? h.x : -h.x, (i & 2) ? h.y : -h.y, (i & 4) ? h.z : -h.z);
			if (rot) o = MXformDir(*rot, o);
			cn[i] = c + o;
		}
		for (int f = 0; f < 6; f++) {
			V3 nn = v3(N[f][0], N[f][1], N[f][2]);
			if (rot) nn = MXformDir(*rot, nn);
			int a = V(cn[F[f][0]], nn), b = V(cn[F[f][1]], nn), cc = V(cn[F[f][2]], nn), d = V(cn[F[f][3]], nn);
			T(a, b, cc); T(a, cc, d);
		}
	}
	// 両面の三角形
	void Tri2(V3 a, V3 b, V3 c)
	{
		V3 fn = Norm(Cross(b - a, c - a));
		V3 off = fn * .006f;
		int i0 = V(a + off, fn), i1 = V(b + off, fn), i2 = V(c + off, fn);
		T(i0, i1, i2);
		V3 bn = fn * -1.f;
		int j0 = V(a - off, bn), j1 = V(b - off, bn), j2 = V(c - off, bn);
		T(j0, j1, j2);
	}
	void Transform(const M4& m, int from = 0)
	{
		for (size_t i = from; i < p.size(); i++) { p[i] = MXformPt(m, p[i]); n[i] = Norm(MXformDir(m, n[i])); }
	}
	void MirrorX()
	{
		for (size_t i = 0; i < p.size(); i++) { p[i].x = -p[i].x; n[i].x = -n[i].x; }
		for (size_t i = 0; i + 2 < idx.size(); i += 3) std::swap(idx[i + 1], idx[i + 2]);
	}
	void ToSkinned(Buf<VtxK>& out) const
	{
		out.resize(p.size());
		for (size_t i = 0; i < p.size(); i++) {
			VtxK& v = out[i];
			v.p[0] = p[i].x; v.p[1] = p[i].y; v.p[2] = p[i].z;
			v.n[0] = n[i].x; v.n[1] = n[i].y; v.n[2] = n[i].z;
			Renderer::PaletteUV(pal[i], v.uv[0], v.uv[1]);
			memset(v.j, 0, 4); memset(v.w, 0, 4);
			v.j[0] = (BYTE)b0[i];
			if (b1[i] >= 0 && w1[i] > 0) {
				int w = Clampi((int)(w1[i] * 255.f + .5f), 0, 255);
				v.j[1] = (BYTE)b1[i]; v.w[1] = (BYTE)w; v.w[0] = (BYTE)(255 - w);
			} else v.w[0] = 255;
		}
	}
	void ToStatic(Buf<VtxS>& out) const
	{
		out.resize(p.size());
		for (size_t i = 0; i < p.size(); i++) {
			VtxS& v = out[i];
			v.p[0] = p[i].x; v.p[1] = p[i].y; v.p[2] = p[i].z;
			v.n[0] = n[i].x; v.n[1] = n[i].y; v.n[2] = n[i].z;
			v.uv[0] = v.uv[1] = .5f;
			v.c = col[i];
			if ((v.c >> 24) == 0) v.c |= 0xFF000000;
		}
	}
};

static Buf<VtxS> g_geoStaticV;
static int g_fbHairModel = -2;
static GpuMesh g_fbHairMesh[HAIR_STYLES];
static Buf<VtxS> g_fbHairV[HAIR_STYLES];
static V3 g_fbHairP[HAIR_STYLES];
static Buf<VtxS> g_hairDrawBuf;

static BOOL GeoToStatic(Renderer& r, const Geo& g, GpuMesh& out)
{
	if (g.p.empty() || g.idx.empty() || g.p.size() > 65535) return FALSE;
	g.ToStatic(g_geoStaticV);
	if (!r.MakeMesh(out, g_geoStaticV.data(), sizeof(VtxS), (UINT)g_geoStaticV.size(), g.idx.data(), (UINT)g.idx.size())) return FALSE;
	out.tex = r.TexWhite();
	return TRUE;
}

// ============================================================ 手続きモンスター
struct ProcJoint { const char* name; int parent; float x, y, z; };

static int BuildProcRig(Model& m, const char* name, const ProcJoint* js, int n)
{
	memset(m.name, 0, sizeof(m.name));
	strncpy_s(m.name, name, _TRUNCATE);
	m.rig = -1;
	m.tex = -1;
	m.nJ = n;
	m.top = MIdent();
	for (int i = 0; i < n; i++) {
		m.parent[i] = js[i].parent;
		V3 wp = v3(js[i].x, js[i].y, js[i].z);
		V3 pp = js[i].parent >= 0 ? v3(js[js[i].parent].x, js[js[i].parent].y, js[js[i].parent].z) : v3(0, 0, 0);
		m.restT[i] = wp - pp;
		m.restR[i] = Q4{ 0, 0, 0, 1 };
		m.restS[i] = v3(1, 1, 1);
		m.invBind[i] = MTrans(-wp.x, -wp.y, -wp.z);
	}
	m.headJ = m.chestJ = m.handR = m.handL = m.hipsJ = -1;
	m.headMin[0] = -.3f; m.headMin[1] = 0; m.headMin[2] = -.3f;
	m.headMax[0] = .3f; m.headMax[1] = .5f; m.headMax[2] = .3f;
	return n;
}

enum { SJ_ROOT, SJ_BODY, SJ_TOP, SJ_N };
static const ProcJoint kSlimeJ[SJ_N] = { { "root", -1, 0, 0, 0 }, { "body", 0, 0, .02f, 0 }, { "top", 1, 0, .45f, 0 } };

enum { BJ_ROOT, BJ_BODY, BJ_HEAD, BJ_WL, BJ_WL2, BJ_WR, BJ_WR2, BJ_N };
static const ProcJoint kBatJ[BJ_N] = {
	{ "root", -1, 0, 0, 0 }, { "body", 0, 0, .95f, 0 }, { "head", 1, 0, 1.12f, -.08f },
	{ "wingL", 1, .1f, 1.0f, 0 }, { "wingL2", 3, .42f, 1.06f, .02f },
	{ "wingR", 1, -.1f, 1.0f, 0 }, { "wingR2", 5, -.42f, 1.06f, .02f },
};

enum { WJ_ROOT, WJ_BODY, WJ_NECK, WJ_HEAD, WJ_JAW, WJ_WL, WJ_WL2, WJ_WR, WJ_WR2, WJ_T1, WJ_T2, WJ_LL, WJ_LR, WJ_N };
static const ProcJoint kWyvJ[WJ_N] = {
	{ "root", -1, 0, 0, 0 }, { "body", 0, 0, .95f, .05f }, { "neck", 1, 0, 1.1f, -.32f }, { "head", 2, 0, 1.42f, -.6f },
	{ "jaw", 3, 0, 1.36f, -.66f },
	{ "wingL", 1, .2f, 1.12f, 0 }, { "wingL2", 5, .85f, 1.3f, .08f },
	{ "wingR", 1, -.2f, 1.12f, 0 }, { "wingR2", 7, -.85f, 1.3f, .08f },
	{ "tail1", 1, 0, .9f, .45f }, { "tail2", 9, 0, .82f, .95f },
	{ "legL", 1, .2f, .78f, .12f }, { "legR", 1, -.2f, .78f, .12f },
};

enum { GJ_ROOT, GJ_HIPS, GJ_TORSO, GJ_HEAD, GJ_AL, GJ_FL, GJ_AR, GJ_FR, GJ_LL, GJ_LR, GJ_N };
static const ProcJoint kGolJ[GJ_N] = {
	{ "root", -1, 0, 0, 0 }, { "hips", 0, 0, .55f, 0 }, { "torso", 1, 0, .85f, 0 }, { "head", 2, 0, 1.38f, -.06f },
	{ "armL", 2, .52f, 1.18f, 0 }, { "foreL", 4, .6f, .78f, -.02f },
	{ "armR", 2, -.52f, 1.18f, 0 }, { "foreR", 6, -.6f, .78f, -.02f },
	{ "legL", 1, .24f, .5f, 0 }, { "legR", 1, -.24f, .5f, 0 },
};

static Geo g_procGeo;
static Buf<VtxK> g_procVtx;

static int MakeSlime(Renderer& r)
{
	Model m;
	BuildProcRig(m, "proc_slime", kSlimeJ, SJ_N);
	m.headJ = SJ_TOP;
	Geo& g = g_procGeo;
	g.Clear();
	g.curPal = Pal(13, 5);
	// 体（下を潰した雫型）: body と top を高さで混合
	int base = (int)g.p.size();
	g.Ellipsoid(MTrans(0, .3f, 0), v3(.42f, .32f, .42f), 16, 10);
	for (size_t i = base; i < g.p.size(); i++) {
		V3& q = g.p[i];
		if (q.y < .1f) { q.y = .1f - (.1f - q.y) * .35f; }
		q.y += max(0.f, q.y - .4f) * .5f;
		float t = Clampf((q.y - .1f) / .5f, 0, 1);
		g.b0[i] = SJ_BODY; g.b1[i] = SJ_TOP; g.w1[i] = t * t;
	}
	g.curBone = SJ_TOP; g.curBone2 = -1;
	g.curPal = Pal(0, 1);
	g.Sphere(v3(.14f, .42f, -.33f), v3(.07f, .1f, .05f), 8, 6);
	g.Sphere(v3(-.14f, .42f, -.33f), v3(.07f, .1f, .05f), 8, 6);
	g.curPal = Pal(0, 15);
	g.Sphere(v3(.12f, .46f, -.375f), v3(.025f, .03f, .015f), 6, 4);
	g.Sphere(v3(-.16f, .46f, -.375f), v3(.025f, .03f, .015f), 6, 4);
	g.curPal = Pal(14, 5);
	g.Sphere(v3(.18f, .52f, -.2f), v3(.06f, .04f, .04f), 6, 4);
	g.curPal = Pal(13, 2);
	g.Sphere(v3(0, .2f, -.3f), v3(.09f, .03f, .04f), 8, 4);
	g.curPal = Pal(14, 8);
	g.Sphere(v3(.24f, .32f, -.08f), v3(.05f, .04f, .04f), 6, 4);
	g.Sphere(v3(-.2f, .28f, .1f), v3(.045f, .035f, .04f), 6, 4);
	g.Sphere(v3(.08f, .48f, .16f), v3(.04f, .03f, .035f), 6, 4);
	g.ToSkinned(g_procVtx);
	return r.AddProcModel(m, g_procVtx, g.idx);
}

static int MakeBat(Renderer& r)
{
	Model m;
	BuildProcRig(m, "proc_bat", kBatJ, BJ_N);
	m.headJ = BJ_HEAD;
	Geo& g = g_procGeo;
	g.Clear();
	g.curBone = BJ_BODY; g.curPal = Pal(0, 4);
	g.Sphere(v3(0, .95f, 0), v3(.17f, .2f, .16f), 12, 8);
	g.curBone = BJ_HEAD;
	g.Sphere(v3(0, 1.15f, -.08f), v3(.14f, .13f, .13f), 12, 8);
	g.curPal = Pal(0, 3);
	g.Cone(v3(.08f, 1.24f, -.06f), v3(.14f, 1.42f, -.04f), .05f);
	g.Cone(v3(-.08f, 1.24f, -.06f), v3(-.14f, 1.42f, -.04f), .05f);
	g.curPal = Pal(4, 0);
	g.Sphere(v3(.06f, 1.17f, -.2f), v3(.035f, .03f, .02f), 6, 4);
	g.Sphere(v3(-.06f, 1.17f, -.2f), v3(.035f, .03f, .02f), 6, 4);
	g.curPal = Pal(0, 15);
	g.Cone(v3(.03f, 1.08f, -.2f), v3(.03f, 1.02f, -.21f), .012f, 5);
	g.Cone(v3(-.03f, 1.08f, -.2f), v3(-.03f, 1.02f, -.21f), .012f, 5);
	// 翼（左 +X）
	for (int side = 0; side < 2; side++) {
		float s = side == 0 ? 1.f : -1.f;
		int j1 = side == 0 ? BJ_WL : BJ_WR, j2 = side == 0 ? BJ_WL2 : BJ_WR2;
		g.curPal = Pal(0, 2);
		g.curBone = j1;
		g.Limb(v3(s * .1f, 1.f, 0), v3(s * .42f, 1.06f, .02f), .025f);
		g.curBone = j2;
		g.Limb(v3(s * .42f, 1.06f, .02f), v3(s * .78f, 1.02f, .05f), .02f);
		g.curPal = Pal(5, 13);
		V3 sh = v3(s * .1f, 1.f, 0), el = v3(s * .42f, 1.06f, .02f), tip = v3(s * .8f, 1.02f, .05f);
		V3 f1 = v3(s * .62f, .8f, .05f), f2 = v3(s * .36f, .78f, .04f), f3 = v3(s * .14f, .84f, .02f);
		g.curBone = j1;
		g.Tri2(sh, el, f3);
		g.Tri2(el, f2, f3);
		g.curBone = j2;
		g.Tri2(el, tip, f1);
		g.Tri2(el, f1, f2);
	}
	g.curBone = BJ_BODY; g.curPal = Pal(0, 3);
	g.Cone(v3(.06f, .8f, 0), v3(.07f, .7f, -.02f), .03f, 5);
	g.Cone(v3(-.06f, .8f, 0), v3(-.07f, .7f, -.02f), .03f, 5);
	g.ToSkinned(g_procVtx);
	return r.AddProcModel(m, g_procVtx, g.idx);
}

static int MakeWyvern(Renderer& r)
{
	Model m;
	BuildProcRig(m, "proc_wyvern", kWyvJ, WJ_N);
	m.headJ = WJ_HEAD;
	Geo& g = g_procGeo;
	g.Clear();
	const int body = Pal(0, 12), belly = Pal(13, 2), horn = Pal(14, 2), memb = Pal(0, 8), eye = Pal(4, 3);
	g.curBone = WJ_BODY; g.curPal = body;
	g.Ellipsoid(MMul(MRotX(-.15f), MTrans(0, .95f, .08f)), v3(.3f, .28f, .5f), 14, 9);
	g.curPal = belly;
	g.Ellipsoid(MMul(MRotX(-.15f), MTrans(0, .86f, .02f)), v3(.22f, .2f, .4f), 12, 8);
	// 首
	g.curBone = WJ_NECK; g.curPal = body;
	g.Limb(v3(0, 1.05f, -.25f), v3(0, 1.38f, -.55f), .14f, .11f);
	// 頭
	g.curBone = WJ_HEAD;
	g.Ellipsoid(MMul(MRotX(.2f), MTrans(0, 1.46f, -.66f)), v3(.15f, .13f, .22f), 12, 8);
	g.Ellipsoid(MMul(MRotX(.1f), MTrans(0, 1.43f, -.86f)), v3(.1f, .07f, .12f), 10, 6);
	g.curPal = horn;
	g.Cone(v3(.08f, 1.55f, -.62f), v3(.14f, 1.7f, -.38f), .04f);
	g.Cone(v3(-.08f, 1.55f, -.62f), v3(-.14f, 1.7f, -.38f), .04f);
	g.curPal = eye;
	g.Sphere(v3(.1f, 1.52f, -.76f), v3(.035f, .03f, .03f), 6, 4);
	g.Sphere(v3(-.1f, 1.52f, -.76f), v3(.035f, .03f, .03f), 6, 4);
	g.curBone = WJ_JAW; g.curPal = belly;
	g.Ellipsoid(MMul(MRotX(.15f), MTrans(0, 1.35f, -.8f)), v3(.09f, .045f, .15f), 10, 6);
	g.curPal = Pal(0, 15);
	g.Cone(v3(.05f, 1.4f, -.92f), v3(.05f, 1.36f, -.93f), .015f, 4);
	g.Cone(v3(-.05f, 1.4f, -.92f), v3(-.05f, 1.36f, -.93f), .015f, 4);
	// 背びれ
	g.curBone = WJ_BODY; g.curPal = horn;
	for (int k = 0; k < 4; k++) {
		float z = -.25f + k * .17f;
		g.Cone(v3(0, 1.18f - k * .02f, z), v3(0, 1.32f - k * .03f, z + .08f), .04f, 5);
	}
	// 尾
	g.curBone = WJ_T1; g.curPal = body;
	g.Limb(v3(0, .9f, .4f), v3(0, .84f, .95f), .13f, .08f);
	g.curBone = WJ_T2;
	g.Limb(v3(0, .84f, .95f), v3(0, .78f, 1.45f), .08f, .03f);
	g.curPal = horn;
	g.Cone(v3(0, .78f, 1.4f), v3(0, .8f, 1.62f), .07f, 4);
	g.Cone(v3(.04f, .82f, 1.48f), v3(.1f, .9f, 1.58f), .03f, 4);
	g.Cone(v3(-.04f, .82f, 1.48f), v3(-.1f, .9f, 1.58f), .03f, 4);
	// 脚
	for (int side = 0; side < 2; side++) {
		float s = side == 0 ? 1.f : -1.f;
		g.curBone = side == 0 ? WJ_LL : WJ_LR; g.curPal = body;
		g.Limb(v3(s * .2f, .82f, .12f), v3(s * .24f, .45f, .05f), .09f, .06f);
		g.Limb(v3(s * .24f, .45f, .05f), v3(s * .24f, .1f, .1f), .06f, .05f);
		g.curPal = horn;
		g.Cone(v3(s * .24f, .06f, .04f), v3(s * .24f, .03f, -.12f), .04f, 4);
	}
	// 翼
	for (int side = 0; side < 2; side++) {
		float s = side == 0 ? 1.f : -1.f;
		int j1 = side == 0 ? WJ_WL : WJ_WR, j2 = side == 0 ? WJ_WL2 : WJ_WR2;
		V3 sh = v3(s * .2f, 1.12f, 0), el = v3(s * .85f, 1.3f, .08f), tip = v3(s * 1.6f, 1.15f, .25f);
		V3 f1 = v3(s * 1.3f, .7f, .5f), f2 = v3(s * .85f, .62f, .55f), f3 = v3(s * .3f, .8f, .5f);
		g.curPal = body;
		g.curBone = j1;
		g.Limb(sh, el, .05f, .04f);
		g.curBone = j2;
		g.Limb(el, tip, .04f, .02f);
		g.Limb(el, f1, .025f, .015f);
		g.curPal = memb;
		g.curBone = j1;
		g.Tri2(sh, el, f3);
		g.Tri2(el, f2, f3);
		g.curBone = j2;
		g.Tri2(el, tip, f1);
		g.Tri2(el, f1, f2);
	}
	g.ToSkinned(g_procVtx);
	return r.AddProcModel(m, g_procVtx, g.idx);
}

static int MakeGolem(Renderer& r)
{
	Model m;
	BuildProcRig(m, "proc_golem", kGolJ, GJ_N);
	m.headJ = GJ_HEAD;
	Geo& g = g_procGeo;
	g.Clear();
	const int stone = Pal(0, 9), dark = Pal(0, 6), moss = Pal(6, 5), eye = Pal(4, 8), crack = Pal(1, 4);
	g.curBone = GJ_HIPS; g.curPal = dark;
	g.Sphere(v3(0, .40f, 0), v3(.32f, .16f, .26f), 12, 8);
	g.curPal = stone;
	g.Sphere(v3(-.18f, .26f, .04f), v3(.14f, .10f, .12f), 10, 6);
	g.Sphere(v3(.16f, .24f, -.02f), v3(.13f, .09f, .12f), 10, 6);
	g.curBone = GJ_TORSO; g.curPal = stone;
	g.Sphere(v3(0, .92f, .02f), v3(.40f, .30f, .28f), 14, 10);
	g.Sphere(v3(.06f, 1.16f, .06f), v3(.26f, .18f, .20f), 12, 8);
	g.curPal = moss;
	g.Sphere(v3(-.14f, 1.24f, .10f), v3(.10f, .05f, .08f), 8, 5);
	g.curPal = crack;
	g.Sphere(v3(.22f, .82f, -.16f), v3(.07f, .09f, .05f), 8, 5);
	g.curPal = stone;
	g.Sphere(v3(-.34f, 1.18f, .04f), v3(.12f, .1f, .12f), 8, 6);
	g.Sphere(v3(.36f, 1.14f, -.02f), v3(.11f, .09f, .11f), 8, 6);
	g.curPal = eye;
	g.Sphere(v3(0, .96f, -.24f), v3(.05f, .07f, .035f), 8, 5);
	g.curBone = GJ_HEAD; g.curPal = stone;
	g.Sphere(v3(0, 1.50f, -.02f), v3(.20f, .16f, .18f), 12, 8);
	g.Sphere(v3(.04f, 1.66f, .04f), v3(.10f, .07f, .10f), 8, 6);
	g.curPal = dark;
	g.Sphere(v3(0, 1.44f, -.16f), v3(.05f, .025f, .04f), 6, 4);
	g.curPal = eye;
	g.Sphere(v3(.07f, 1.52f, -.16f), v3(.04f, .03f, .025f), 6, 4);
	g.Sphere(v3(-.07f, 1.52f, -.16f), v3(.04f, .03f, .025f), 6, 4);
	for (int side = 0; side < 2; side++) {
		float s = side == 0 ? 1.f : -1.f;
		g.curBone = side == 0 ? GJ_AL : GJ_AR; g.curPal = stone;
		g.Sphere(v3(s * .52f, 1.10f, 0), v3(.18f, .14f, .16f), 10, 7);
		g.curPal = moss;
		g.Sphere(v3(s * .58f, 1.20f, .06f), v3(.05f, .035f, .04f), 6, 4);
		g.curBone = side == 0 ? GJ_FL : GJ_FR; g.curPal = stone;
		g.Sphere(v3(s * .62f, .70f, -.02f), v3(.15f, .18f, .15f), 10, 7);
		g.curPal = dark;
		g.Sphere(v3(s * .74f, .58f, -.10f), v3(.09f, .07f, .07f), 8, 5);
		g.curBone = side == 0 ? GJ_LL : GJ_LR; g.curPal = stone;
		g.Sphere(v3(s * .20f, .26f, 0), v3(.15f, .20f, .15f), 10, 7);
		g.curPal = dark;
		g.Sphere(v3(s * .22f, .05f, .04f), v3(.16f, .05f, .20f), 8, 5);
	}
	g.ToSkinned(g_procVtx);
	return r.AddProcModel(m, g_procVtx, g.idx);
}

// 手続きアニメ（clip 種別ごと）
enum { PK_IDLE, PK_MOVE, PK_ATTACK, PK_CAST, PK_HIT, PK_DEATH, PK_CHEER, PK_RISE };
static int ProcKind(int clip)
{
	switch (clip) {
	case CL_WALK: case CL_RUN: case CL_JUMP: return PK_MOVE;
	case CL_1H_CHOP: case CL_1H_SLICE: case CL_1H_STAB: case CL_2H_CHOP: case CL_2H_SPIN: case CL_1H_SHOOT: case CL_2H_SHOOT:
	case CL_THROW: case CL_PUNCH: return PK_ATTACK;
	case CL_CAST_SHOOT: case CL_CAST_RAISE: case CL_CAST_LONG: return PK_CAST;
	case CL_HIT_A: case CL_HIT_B: case CL_DODGE: return PK_HIT;
	case CL_DEATH: return PK_DEATH;
	case CL_SPAWN: return PK_RISE;
	case CL_CHEER: case CL_TAUNT: case CL_INTERACT: case CL_USE: return PK_CHEER;
	}
	return PK_IDLE;
}
static float ProcLen(int kind)
{
	static const float L[] = { 2.f, .6f, .9f, 1.2f, .5f, 1.2f, 1.4f, 1.05f };
	return L[kind];
}
static int ProcLoops(int kind) { return kind == PK_IDLE || kind == PK_MOVE; }

static Q4 QX(float a) { return QAxis(v3(1, 0, 0), a); }
static Q4 QY(float a) { return QAxis(v3(0, 1, 0), a); }
static Q4 QZ(float a) { return QAxis(v3(0, 0, 1), a); }

// 攻撃カーブ: 溜め→突き→戻り（0..1）
static float AtkCurve(float u)
{
	if (u < .35f) return -Smooth01(u / .35f) * .5f;
	if (u < .5f) return -.5f + Smooth01((u - .35f) / .15f) * 1.5f;
	return 1.f - Smooth01((u - .5f) / .5f);
}

static void ProcAnim(int look, int clip, float t, Q4* rot, V3* tr, PoseMods& mods, int nJ)
{
	for (int i = 0; i < nJ; i++) { rot[i] = Q4{ 0, 0, 0, 1 }; tr[i] = v3(0, 0, 0); }
	mods.Reset(nJ);
	int kind = ProcKind(clip);
	float L = ProcLen(kind);
	float u = ProcLoops(kind) ? 0 : Clampf(t / L, 0, 1);
	if (look == LK_SLIME) {
		float sq = 1.f, lift = 0, fwd = 0, shake = 0;
		switch (kind) {
		case PK_IDLE: sq = 1.f + .07f * sinf(t * 4.f); break;
		case PK_MOVE: { float ph = fmodf(t / .42f, 1.f); lift = sinf(ph * PI) * .42f; sq = ph < .2f ? 1.f - .4f * sinf(ph / .2f * PI) : 1.f + .22f * sinf(ph * PI); } break;
		case PK_ATTACK: { float a = AtkCurve(u); sq = 1.f - a * .25f; fwd = max(0.f, a) * .45f; lift = max(0.f, a) * .15f; } break;
		case PK_CAST: sq = 1.f + .2f * sinf(u * PI * 3.f) * (1 - u); break;
		case PK_HIT: sq = 1.f - .3f * sinf(u * PI); shake = sinf(u * 40.f) * .05f * (1 - u); break;
		case PK_DEATH: sq = Lerpf(1.f, .12f, Smooth01(u)); break;
		case PK_CHEER: { float ph = fmodf(u * 3.f, 1.f); lift = sinf(ph * PI) * .3f; sq = 1.f + .15f * sinf(ph * PI); } break;
		case PK_RISE: { float k = 1.f - Smooth01(u); sq = Lerpf(1.f, .12f, k); lift = sinf(Smooth01(u) * PI) * .28f; } break;
		}
		float xz = 1.f / sqrtf(max(.1f, sq));
		if (kind == PK_DEATH) xz = Lerpf(1.f, 1.6f, Smooth01(u));
		if (kind == PK_RISE) xz = Lerpf(1.f, 1.6f, 1.f - Smooth01(u));
		mods.scale[SJ_BODY] = v3(xz, sq, xz);
		mods.any = 1;
		tr[SJ_ROOT] = v3(shake, lift, -fwd);
		float wob = sinf(t * 3.2f);
		rot[SJ_BODY] = QX(wob * .06f + (kind == PK_ATTACK ? max(0.f, AtkCurve(u)) * .35f : 0.f));
		tr[SJ_TOP] = v3(sinf(t * 5.1f) * .03f, wob * .04f, cosf(t * 4.2f) * .02f);
		if (kind == PK_CAST) tr[SJ_TOP].y += sinf(u * PI * 4.f) * .08f;
		if (kind == PK_HIT) rot[SJ_BODY] = QZ(sinf(u * PI) * .4f);
		if (kind == PK_DEATH) rot[SJ_BODY] = QX(Smooth01(u) * .8f);
		return;
	}
	if (look == LK_BAT) {
		float flapSp = kind == PK_ATTACK ? 22.f : 15.f;
		float flap = sinf(t * flapSp);
		float bob = sinf(t * flapSp) * .05f;
		Q4 wl = QZ(flap * .75f), wr = QZ(-flap * .75f);
		rot[BJ_WL] = wl; rot[BJ_WR] = wr;
		rot[BJ_WL2] = QZ(flap * .35f); rot[BJ_WR2] = QZ(-flap * .35f);
		V3 root = v3(0, bob, 0);
		if (kind == PK_MOVE) {
			float ph = t * 12.f;
			rot[BJ_BODY] = QX(-.4f + sinf(ph) * .18f);
			root.y += fabsf(sinf(ph)) * .1f;
		}
		if (kind == PK_ATTACK) {
			float a = AtkCurve(u);
			root.z = -max(0.f, a) * .7f; root.y -= max(0.f, a) * .28f;
			rot[BJ_BODY] = QX(-a * .7f); rot[BJ_HEAD] = QX(-a * .45f);
			rot[BJ_WL] = QZ(Lerpf(flap * .75f, 1.1f, max(0.f, a)));
			rot[BJ_WR] = QZ(Lerpf(-flap * .75f, -1.1f, max(0.f, a)));
		}
		rot[BJ_HEAD] = QMul(rot[BJ_HEAD], QY(sinf(t * 2.4f) * .12f));
		if (kind == PK_CAST) rot[BJ_HEAD] = QX(-sinf(u * PI) * .4f);
		if (kind == PK_HIT) { root.z = sinf(u * PI) * .25f; rot[BJ_BODY] = QX(sinf(u * PI) * .5f); }
		if (kind == PK_DEATH) { root.y -= Smooth01(u) * .85f; rot[BJ_BODY] = QX(Smooth01(u) * 1.5f); rot[BJ_WL] = QZ(-.4f); rot[BJ_WR] = QZ(.4f); }
		if (kind == PK_RISE) {
			float k = 1.f - Smooth01(u);
			root.y = -k * .85f + sinf(Smooth01(u) * PI) * .16f;
			rot[BJ_BODY] = QX(k * 1.5f);
			rot[BJ_WL] = QZ(Lerpf(flap * .75f, -.4f, k));
			rot[BJ_WR] = QZ(Lerpf(-flap * .75f, .4f, k));
		}
		if (kind == PK_CHEER) root.y += sinf(u * PI * 2.f) * .15f;
		tr[BJ_ROOT] = root;
		return;
	}
	if (look == LK_WYVERN) {
		float flapSp = kind == PK_MOVE ? 7.f : 4.5f;
		float flap = sinf(t * flapSp);
		rot[WJ_WL] = QMul(QY(.15f), QZ(flap * .55f + .1f)); rot[WJ_WR] = QMul(QY(-.15f), QZ(-flap * .55f - .1f));
		rot[WJ_WL2] = QZ(flap * .3f); rot[WJ_WR2] = QZ(-flap * .3f);
		rot[WJ_T1] = QY(sinf(t * 1.7f) * .32f); rot[WJ_T2] = QMul(QY(sinf(t * 1.7f - .9f) * .55f), QX(sinf(t * 2.3f) * .12f));
		rot[WJ_NECK] = QX(sinf(t * 2.f) * .05f);
		V3 root = v3(0, -flap * .06f, 0);
		rot[WJ_LL] = QX(.3f); rot[WJ_LR] = QX(.3f);
		if (kind == PK_MOVE) {
			float ph = t * 9.f;
			rot[WJ_LL] = QX(.25f + sinf(ph) * .4f);
			rot[WJ_LR] = QX(.25f - sinf(ph) * .4f);
			root.y += fabsf(sinf(ph)) * .1f;
			rot[WJ_BODY] = QX(sinf(ph) * .08f);
		}
		if (kind == PK_ATTACK) {
			float a = AtkCurve(u);
			rot[WJ_NECK] = QX(-a * .8f); rot[WJ_HEAD] = QX(-a * .4f);
			rot[WJ_JAW] = QX(max(0.f, a) * .9f + (u < .4f ? Smooth01(u / .4f) * .5f : 0));
			rot[WJ_WL] = QMul(rot[WJ_WL], QZ(max(0.f, a) * .4f));
			rot[WJ_WR] = QMul(rot[WJ_WR], QZ(-max(0.f, a) * .4f));
			root.z = -max(0.f, a) * .5f;
			root.y += max(0.f, -a) * .12f;
		}
		if (kind == PK_CAST) {
			float k = sinf(u * PI);
			rot[WJ_NECK] = QX(k * .4f - Smooth01(u) * .5f); rot[WJ_JAW] = QX(k * .7f);
		}
		if (kind == PK_HIT) { rot[WJ_BODY] = QX(sinf(u * PI) * .3f); root.z = sinf(u * PI) * .2f; }
		if (kind == PK_DEATH) { float k = Smooth01(u); rot[WJ_BODY] = QZ(k * 1.1f); root.y -= k * .6f; rot[WJ_WL] = QZ(-.6f * k); rot[WJ_WR] = QZ(.2f); }
		if (kind == PK_RISE) {
			float k = 1.f - Smooth01(u);
			rot[WJ_BODY] = QZ(k * 1.1f);
			root.y = -k * .6f + sinf(Smooth01(u) * PI) * .12f;
			rot[WJ_WL] = QMul(QY(.15f * (1.f - k)), QZ(-.6f * k));
			rot[WJ_WR] = QMul(QY(-.15f * (1.f - k)), QZ(.2f * k));
		}
		if (kind == PK_CHEER) { rot[WJ_NECK] = QX(-sinf(u * PI) * .6f); rot[WJ_JAW] = QX(sinf(u * PI) * .6f); }
		tr[WJ_ROOT] = root;
		return;
	}
	if (look == LK_GOLEM) {
		V3 root = v3(0, 0, 0);
		float br = sinf(t * 1.6f);
		rot[GJ_TORSO] = QX(br * .03f);
		rot[GJ_AL] = QZ(.08f + br * .03f); rot[GJ_AR] = QZ(-.08f - br * .03f);
		if (kind == PK_MOVE) {
			float ph = t * 6.2f;
			float step = sinf(ph);
			rot[GJ_LL] = QX(step * .95f); rot[GJ_LR] = QX(-step * .95f);
			rot[GJ_AL] = QX(-step * .55f); rot[GJ_AR] = QX(step * .55f);
			rot[GJ_FL] = QX(max(0.f, -step) * .6f); rot[GJ_FR] = QX(max(0.f, step) * .6f);
			rot[GJ_TORSO] = QMul(QZ(step * .06f), QY(step * .05f));
			rot[GJ_HIPS] = QY(-step * .08f);
			rot[GJ_HEAD] = QX(-step * .06f);
			root.y = fabsf(cosf(ph)) * .05f;
		}
		if (kind == PK_ATTACK) {
			float a = AtkCurve(u);
			float wind = max(0.f, -a);
			float hit = max(0.f, a);
			rot[GJ_AR] = QX(-2.2f * wind - 1.6f * hit);
			rot[GJ_FR] = QX(-hit * .9f);
			rot[GJ_AL] = QX(-wind * .4f);
			rot[GJ_TORSO] = QMul(QY(-a * .5f), QX(-hit * .4f + wind * .3f));
			rot[GJ_HEAD] = QX(wind * .3f - hit * .2f);
			root.z = -hit * .28f;
			root.y = wind * .06f;
		}
		if (kind == PK_CAST) {
			float k = sinf(u * PI);
			rot[GJ_AL] = QX(-k * 2.4f); rot[GJ_AR] = QX(-k * 2.4f);
			root.y = k * .15f - (u > .6f ? sinf((u - .6f) / .4f * PI) * .1f : 0);
		}
		if (kind == PK_HIT) { rot[GJ_TORSO] = QX(sinf(u * PI) * .3f); root.z = sinf(u * PI) * .12f; }
		if (kind == PK_DEATH) { float k = Smooth01(u); rot[GJ_HIPS] = QX(-k * 1.35f); root.y = -k * .3f; root.z = -k * .3f; }
		if (kind == PK_RISE) {
			float k = 1.f - Smooth01(u);
			rot[GJ_HIPS] = QX(-k * 1.35f);
			rot[GJ_TORSO] = QX((1.f - k) * .08f);
			root.y = -k * .3f + sinf(Smooth01(u) * PI) * .08f;
			root.z = -k * .3f;
		}
		if (kind == PK_CHEER) { float k = sinf(u * PI); rot[GJ_AL] = QX(-k * 2.6f); rot[GJ_AR] = QX(-k * 2.6f); }
		tr[GJ_ROOT] = root;
	}
}

// ============================================================ 髪・翼など
static const DWORD kHairCol[HAIR_COLORS] = {
	0x1C1A1E, 0x3A2618, 0x6A4224, 0x8E3E1E, 0xE0C060, 0xE8E4DA, 0xC0302A, 0xF090B8, 0x3E68D0, 0x48A060
};
DWORD HairColor(int i) { DWORD c = kHairCol[Clampi(i, 0, HAIR_COLORS - 1)]; return RGBA8((c >> 16) & 255, (c >> 8) & 255, c & 255); }
float OutfitHue(int i) { return Clampi(i, 0, OUTFIT_COLORS - 1) * (2.f * PI / OUTFIT_COLORS); }

static void BuildHair(Renderer& r, const Model& m, int style, GpuMesh& out, float drop = 1.f, Buf<VtxS>* cpu = NULL, V3* pivot = NULL)
{
	if (style <= 0 || m.headJ < 0) return;
	M4 bind = MInverse(m.invBind[m.headJ]);
	V3 o = v3(bind.m[12], bind.m[13], bind.m[14]);
	V3 mn = v3(m.headMin[0], m.headMin[1], m.headMin[2]), mx = v3(m.headMax[0], m.headMax[1], m.headMax[2]);
	const bool humHair = drop > 1.01f;
	V3 c = o + (mn + mx) * .5f;
	V3 rr = (mx - mn) * .5f;
	if (!humHair) {
		rr.z = min(rr.z, rr.x);
		rr.y = min(rr.y, rr.x * 1.05f);
	}
	Geo& g = g_procGeo;
	g.Clear();
	g.curCol = 0xFFFFFFFF;
	V3 capR = v3(rr.x * 1.08f, rr.y * 1.02f, rr.z * 1.15f);
	V3 cc = c;
	// 人間は頭蓋の大きさで髪型を作り分ける。顔は -Z。目の前は開けておく。
	if (humHair && rr.x < 0.16f && rr.y < 0.22f) {
		const float rx = rr.x, ry = rr.y, rz = rr.z;
		auto capKeep = [](V3 d) { return !(d.z < -0.05f && d.y < 0.42f); };
		if (style == 1) {
			g.Ellipsoid(MTrans(c.x, c.y, c.z), capR, 18, 12, capKeep);
			for (int k = 0; k < 5; k++) {
				float a = -0.4f + k * 0.2f;
				V3 d = Norm(v3(sinf(a), 0.82f, 0.25f));
				V3 b = c + v3(d.x * capR.x, d.y * capR.y, d.z * capR.z) * 0.95f;
				g.Sphere(b + v3(0, ry * 0.22f, 0), v3(rx * 0.16f, ry * 0.22f, rz * 0.16f), 6, 4);
			}
		} else if (style == 5) {
			g.Ellipsoid(MTrans(c.x, c.y - ry * 0.05f, c.z + rz * 0.15f), v3(rx * 1.25f, ry * 0.95f, rz * 1.35f), 16, 10, [](V3 d) { return d.z > -0.25f; });
		} else if (style == 8) {
			g.Ellipsoid(MTrans(c.x, c.y + ry * 0.06f, c.z), v3(rx * 1.55f, ry * 1.32f, rz * 1.45f), 16, 12, capKeep);
		} else if (style == 9) {
			g.Ellipsoid(MTrans(c.x, c.y + ry * 0.05f, c.z + rz * 0.08f), capR, 16, 10, capKeep);
			g.Sphere(c + v3(0, ry * 1.12f, rz * 0.02f), v3(rx * 0.52f, ry * 0.46f, rz * 0.52f), 10, 8);
			g.curCol = 0xFFC8A060;
			g.Sphere(c + v3(rx * 0.22f, ry * 0.62f, rz * 0.42f), v3(rx * 0.10f, rx * 0.08f, rx * 0.10f), 6, 4);
			g.curCol = 0xFFFFFFFF;
		} else if (style == 10) {
			g.Ellipsoid(MTrans(c.x, c.y + ry * 0.02f, c.z + rz * 0.06f), capR, 16, 10, capKeep);
			g.Sphere(c + v3(0, ry * 0.12f, rz * 1.18f), v3(rx * 0.46f, ry * 0.40f, rz * 0.46f), 10, 8);
			g.curCol = 0xFFC8A060;
			g.Sphere(c + v3(0, ry * 0.05f, rz * 0.72f), v3(rx * 0.12f, rx * 0.08f, rx * 0.08f), 6, 4);
			g.curCol = 0xFFFFFFFF;
		} else if (style == 11) {
			g.Ellipsoid(MTrans(c.x, c.y + ry * 0.02f, c.z + rz * 0.04f), v3(rx * 0.92f, ry * 0.88f, rz * 1.05f), 14, 10, capKeep);
		} else {
			g.Ellipsoid(MTrans(c.x, c.y + ry * 0.05f, c.z + rz * 0.08f), capR, 16, 10, capKeep);
		}
		// 束の中心は後頭の外。描画時に、着ている服の背面よりさらに後ろへ出す。
		auto addHang = [&](float hang, int nLock, float xSpread, float width) {
			const int rows = 16;
			for (int s = 0; s < nLock; s++) {
				float u = nLock <= 1 ? 0.f : ((s + 0.5f) / (float)nLock) * 2.f - 1.f;
				V3 line[16];
				float hw[16];
				for (int i = 0; i < rows; i++) {
					float t = i / (float)(rows - 1);
					float y = c.y - t * hang;
					// 付け根は頭蓋の後ろ。下へ行くほど服の背面に合わせ、描画側で足りない分を出す。
					float z = c.z + rr.z * 1.05f + t * 0.03f;
					float x = c.x + u * xSpread * (1.f + t * 0.12f);
					line[i] = v3(x, y, z);
					hw[i] = width * (1.f - t * 0.22f);
				}
				g.Lock(line, rows, hw, 0.018f);
			}
		};
		if (style == 2) addHang(0.40f, 3, rx * 0.90f, rx * 0.34f);
		if (style == 3) addHang(0.50f, 1, 0.f, rx * 0.42f);
		if (style == 4) addHang(0.48f, 2, rx * 1.35f, rx * 0.30f);
		if (style == 6) addHang(0.54f, 4, rx * 1.05f, rx * 0.32f);
		if (style == 7) addHang(0.64f, 5, rx * 1.15f, rx * 0.30f);
		if (style == 9 || style == 10) {
			g.curCol = 0xFFC8A060;
			addHang(0.20f, 2, rx * 0.42f, rx * 0.14f);
			g.curCol = 0xFFFFFFFF;
		}
		if (style == 11) {
			for (int k = 0; k < 5; k++) {
				float t = k / 4.f;
				V3 p = c + v3(rx * 1.20f, ry * (0.35f - t * 1.15f), rz * 0.15f);
				float sz = rx * Lerpf(0.16f, 0.07f, t);
				g.Sphere(p, v3(sz, sz * 1.8f, sz), 8, 5);
			}
		}
	} else {
	// KayKit など、頭の箱に被せる殻。
	float capS = style == 1 ? 1.06f : 1.08f;
	capR = v3(rr.x * capS, rr.y * capS, rr.z * capS);
	cc = c + v3(0, rr.y * .05f, rr.z * .04f);
	float lowBack = style == 5 ? -.72f : (style == 2 ? -.45f : -.3f);
	g.Ellipsoid(MTrans(cc.x, cc.y, cc.z), capR, 20, 14, [lowBack, humHair](V3 d) {
		// true の面を残す。人間は額の生え際より下の顔だけ抜く。
		if (humHair) return !(d.z < -0.35f && d.y < 0.30f);
		if (d.z < -.3f) return d.y > .26f;
		if (d.z < 0.f) return d.y > Lerpf(.26f, lowBack + .2f, (d.z + .3f) / .3f);
		return d.y > lowBack;
	});
	if (style == 1) {
		for (int k = 0; k < 7; k++) {
			float a = k * 2.f * PI / 7.f;
			V3 d = Norm(v3(cosf(a) * .7f, .75f, sinf(a) * .7f + .15f));
			if (humHair && d.z < 0.f) continue;
			V3 b = cc + v3(d.x * capR.x, d.y * capR.y, d.z * capR.z) * .92f;
			g.Cone(b, b + d * (rr.x * .35f), rr.x * .18f, 6);
		}
	}
	if (style == 2) {
		g.Ellipsoid(MTrans(c.x, c.y - rr.y * .5f, c.z + rr.z * .62f), v3(rr.x * .92f, rr.y * 1.05f, rr.z * .42f), 16, 10);
		g.Ellipsoid(MTrans(c.x, c.y - rr.y * 1.3f, c.z + rr.z * .7f), v3(rr.x * .78f, rr.y * .62f, rr.z * .3f), 14, 8);
		for (int side = 0; side < 2; side++) {
			float s = side == 0 ? 1.f : -1.f;
			g.Ellipsoid(MTrans(c.x + s * rr.x * .9f, c.y - rr.y * .5f, c.z - rr.z * .12f), v3(rr.x * .17f, rr.y * .72f, rr.z * .32f), 10, 8);
		}
	}
	if (style == 3) {
		for (int k = 0; k < 5; k++) {
			float t = k / 4.f;
			V3 p = c + v3(0, rr.y * (.55f - t * 1.25f), rr.z * (1.05f + .25f * sinf(t * PI)));
			float s = Lerpf(.3f, .14f, t) * rr.x;
			g.Sphere(p, v3(s, s * 1.3f, s), 10, 6);
		}
		g.curCol = 0xFF3040D0;
		g.Sphere(c + v3(0, rr.y * .6f, rr.z * 1.0f), v3(rr.x * .16f, rr.x * .1f, rr.x * .12f), 8, 5);
	}
	if (style == 4) {
		for (int side = 0; side < 2; side++) {
			float s = side == 0 ? 1.f : -1.f;
			for (int k = 0; k < 5; k++) {
				float t = k / 4.f;
				V3 p = c + v3(s * rr.x * (1.02f + .1f * sinf(t * PI)), rr.y * (.35f - t * 1.2f), rr.z * .25f);
				float sz = Lerpf(.24f, .12f, t) * rr.x;
				g.Sphere(p, v3(sz, sz * 1.35f, sz), 10, 6);
			}
		}
		g.curCol = 0xFF3040D0;
		g.Sphere(c + v3(rr.x * .98f, rr.y * .4f, rr.z * .25f), v3(rr.x * .1f, rr.x * .12f, rr.x * .12f), 8, 5);
		g.Sphere(c + v3(-rr.x * .98f, rr.y * .4f, rr.z * .25f), v3(rr.x * .1f, rr.x * .12f, rr.x * .12f), 8, 5);
	}
	if (style == 5) {
		g.Ellipsoid(MTrans(c.x, c.y - rr.y * .35f, c.z + rr.z * .18f), v3(rr.x * 1.1f, rr.y * .55f, rr.z * 1.0f), 18, 10, [](V3 d) { return d.z > -.35f; });
	}
	if (style == 6 || style == 7) {
		float hang = style == 7 ? rr.y * 3.4f : rr.y * 2.6f;
		float w0 = style == 7 ? rr.x * 1.05f : rr.x * 0.82f;
		int layers = style == 7 ? 8 : 6;
		for (int k = 0; k < layers; k++) {
			float t = k / (layers - 1.f);
			V3 p = c + v3(0, -t * hang * .85f, rr.z * (.55f + t * .35f));
			float w = Lerpf(w0, w0 * .55f, t);
			g.Ellipsoid(MTrans(p.x, p.y, p.z), v3(w, hang * .18f, rr.z * Lerpf(.42f, .28f, t)), 14, 8);
		}
	}
	if (style == 8)
		g.Ellipsoid(MTrans(cc.x, cc.y + rr.y * .08f, cc.z), v3(capR.x * 1.28f, capR.y * 1.18f, capR.z * 1.22f), 16, 12);
	if (style == 9) {
		g.Sphere(cc + v3(0, capR.y * .95f, rr.z * .05f), v3(rr.x * .42f, rr.y * .38f, rr.z * .42f), 10, 8);
		g.curCol = 0xFFC8A060;
		g.Sphere(cc + v3(rr.x * .2f, capR.y * .35f, rr.z * .55f), v3(rr.x * .1f, rr.x * .08f, rr.x * .08f), 6, 4);
		g.curCol = 0xFFFFFFFF;
	}
	if (style == 10) {
		g.Sphere(c + v3(0, rr.y * .05f, rr.z * 1.05f), v3(rr.x * .4f, rr.y * .36f, rr.z * .4f), 10, 8);
		g.curCol = 0xFFC8A060;
		g.Sphere(c + v3(0, -rr.y * .05f, rr.z * .62f), v3(rr.x * .1f, rr.x * .08f, rr.x * .08f), 6, 4);
		g.curCol = 0xFFFFFFFF;
	}
	if (style == 11) {
		for (int k = 0; k < 5; k++) {
			float t = k / 4.f;
			V3 p = c + v3(rr.x * 1.05f, rr.y * (.3f - t * 1.15f), rr.z * .2f);
			float sz = Lerpf(.18f, .08f, t) * rr.x;
			g.Sphere(p, v3(sz, sz * 1.6f, sz), 8, 5);
		}
	}
	}
	if (drop > 1.01f && !humHair) {
		float crown = cc.y;
		for (size_t i = 0; i < g.p.size(); i++) {
			float dy = crown - g.p[i].y;
			if (dy > 0.02f) g.p[i].y -= dy * (drop - 1.f);
		}
	}
	{
		// 頭蓋を覆う殻は頭に固定し、頭より下へ垂れた髪だけがシェーダの揺れを受ける。αが小さいほど大きく靡く。
		float root = humHair ? cc.y - capR.y * .55f : cc.y;
		float hem = root;
		for (size_t i = 0; i < g.p.size(); i++) if (g.p[i].y < hem) hem = g.p[i].y;
		float span = max(0.05f, root - hem);
		for (size_t i = 0; i < g.p.size(); i++) {
			float t = Clampf((root - g.p[i].y) / span, 0.f, 1.f);
			int a = 255 - (int)(t * t * 170.f);
			g.col[i] = (g.col[i] & 0x00FFFFFFu) | ((DWORD)a << 24);
		}
		if (pivot) *pivot = MXformPt(m.invBind[m.headJ], c);
	}
	// CPU 側は頭蓋中心からの差分（モデル軸）。頭ボーンのローカル軸はモデルと揃っていない。
	if (cpu) {
		cpu->clear();
		g.ToStatic(*cpu);
		for (size_t i = 0; i < cpu->size(); i++) {
			(*cpu)[i].p[0] -= c.x;
			(*cpu)[i].p[1] -= c.y;
			(*cpu)[i].p[2] -= c.z;
		}
	}
	g.Transform(m.invBind[m.headJ]);
	GeoToStatic(r, g, out);
	out.tex = r.TexWhite();
}

// 背中に生やす翼。原点は肩、+X が翼端。羽軸・次列風切・初列風切・雨覆。
static void BuildWing(Renderer& r, int dragon, int left, GpuMesh& out)
{
	Geo& g = g_procGeo;
	g.Clear();
	if (!dragon) {
		auto feather = [&](V3 st, float ang, float len, float wide, DWORD col) {
			V3 d = v3(cosf(ang), sinf(ang), 0);
			V3 c = st + d * (len * .5f);
			M4 rm = MRotZ(ang);
			rm.m[12] = c.x; rm.m[13] = c.y; rm.m[14] = c.z;
			g.curCol = col;
			g.Ellipsoid(rm, v3(len * .5f, wide, wide * .28f), 8, 4);
		};
		g.curCol = RGBA8(214, 198, 164);
		g.Sphere(v3(0, 0, 0), v3(.08f, .07f, .06f), 8, 6);
		V3 elbow = v3(.40f, .12f, .03f), wrist = v3(.82f, .02f, .06f);
		g.Limb(v3(0, 0, 0), elbow, .058f, .040f);
		g.Limb(elbow, wrist, .038f, .022f);
		for (int k = 0; k < 7; k++) {
			float t = k / 6.f;
			V3 st = v3(0.10f + t * .62f, 0.08f - t * .04f, 0.02f + t * .03f);
			float ang = -0.20f - t * 0.95f;
			float L = 0.48f + (1.f - t) * 0.22f;
			DWORD col = k < 3 ? RGBA8(248, 244, 236) : RGBA8(232, 226, 214);
			feather(st, ang, L, 0.058f, col);
		}
		for (int k = 0; k < 8; k++) {
			float ang = 0.62f - k * 0.16f;
			float L = 0.98f - fabsf(k - 5.f) * 0.07f;
			V3 st = wrist + v3(-0.04f + k * 0.015f, 0.02f, 0.01f);
			DWORD col = k < 5 ? RGBA8(255, 252, 246) : RGBA8(198, 208, 220);
			feather(st, ang, L, 0.050f - k * 0.002f, col);
		}
		for (int k = 0; k < 6; k++) {
			float t = k / 5.f;
			V3 st = v3(0.16f + t * .58f, 0.12f - t * .02f, 0.045f);
			feather(st, 0.28f - t * 0.55f, 0.30f - t * 0.04f, 0.040f, RGBA8(255, 255, 250));
		}
	} else {
		V3 sh = v3(0, 0, 0), el = v3(.6f, .25f, .02f), tip = v3(1.25f, .05f, .1f);
		V3 f1 = v3(1.0f, -.45f, .12f), f2 = v3(.6f, -.55f, .1f), f3 = v3(.15f, -.35f, .05f);
		g.curCol = RGBA8(70, 30, 30);
		g.Limb(sh, el, .045f, .035f);
		g.Limb(el, tip, .035f, .015f);
		g.Limb(el, f1, .02f, .012f);
		g.Limb(el, f2, .02f, .012f);
		g.curCol = RGBA8(150, 40, 36);
		g.Tri2(sh, el, f3);
		g.Tri2(el, f2, f3);
		g.Tri2(el, f1, f2);
		g.Tri2(el, tip, f1);
		g.curCol = RGBA8(230, 210, 170);
		g.Cone(el, el + v3(.04f, .14f, 0), .03f, 5);
	}
	if (!left) g.MirrorX();
	GeoToStatic(r, g, out);
}

static void BuildCrown(Renderer& r, GpuMesh& out)
{
	Geo& g = g_procGeo;
	g.Clear();
	g.curCol = RGBA8(255, 205, 60);
	const int N = 16;
	for (int i = 0; i < N; i++) {
		float a0 = 2 * PI * i / N, a1 = 2 * PI * (i + 1) / N;
		V3 p0 = v3(cosf(a0) * .18f, 0, sinf(a0) * .18f), p1 = v3(cosf(a1) * .18f, 0, sinf(a1) * .18f);
		V3 q0 = p0 + v3(0, .08f, 0), q1 = p1 + v3(0, .08f, 0);
		V3 n0 = Norm(v3(p0.x, 0, p0.z)), n1 = Norm(v3(p1.x, 0, p1.z));
		int a = g.V(p0, n0), b = g.V(p1, n1), c = g.V(q1, n1), d = g.V(q0, n0);
		g.T(a, b, c); g.T(a, c, d);
		int a2 = g.V(p0, n0 * -1.f), b2 = g.V(p1, n1 * -1.f), c2 = g.V(q1, n1 * -1.f), d2 = g.V(q0, n0 * -1.f);
		g.T(a2, c2, b2); g.T(a2, d2, c2);
	}
	for (int i = 0; i < 6; i++) {
		float a = 2 * PI * i / 6;
		V3 b = v3(cosf(a) * .18f, .06f, sinf(a) * .18f);
		g.Cone(b, b + v3(cosf(a) * .02f, .14f, sinf(a) * .02f), .045f, 6);
	}
	g.curCol = RGBA8(220, 40, 70);
	for (int i = 0; i < 6; i++) {
		float a = 2 * PI * (i + .5f) / 6;
		g.Sphere(v3(cosf(a) * .19f, .04f, sinf(a) * .19f), v3(.025f, .025f, .025f), 6, 4);
	}
	GeoToStatic(r, g, out);
}

static void BuildRing(Renderer& r, GpuMesh& out)
{
	Geo& g = g_procGeo;
	g.Clear();
	g.curCol = 0xFFFFFFFF;
	const int N = 40;
	for (int i = 0; i < N; i++) {
		float a0 = 2 * PI * i / N, a1 = 2 * PI * (i + 1) / N;
		V3 up = v3(0, 1, 0);
		V3 i0 = v3(cosf(a0) * .36f, 0, sinf(a0) * .36f), i1 = v3(cosf(a1) * .36f, 0, sinf(a1) * .36f);
		V3 o0 = v3(cosf(a0) * .46f, 0, sinf(a0) * .46f), o1 = v3(cosf(a1) * .46f, 0, sinf(a1) * .46f);
		int a = g.V(i0, up), b = g.V(o0, up), c = g.V(o1, up), d = g.V(i1, up);
		g.T(a, b, c); g.T(a, c, d);
	}
	GeoToStatic(r, g, out);
}

static void BuildPyr(Renderer& r, GpuMesh& out)
{
	Geo& g = g_procGeo;
	g.Clear();
	g.curCol = 0xFFFFFFFF;
	V3 apex = v3(0, 0, 0);
	V3 b0 = v3(0.62f, 1.15f, 0);
	V3 b1 = v3(-0.31f, 1.15f, 0.54f);
	V3 b2 = v3(-0.31f, 1.15f, -0.54f);
	V3 tri[4][3] = { { apex, b0, b1 }, { apex, b1, b2 }, { apex, b2, b0 }, { b0, b2, b1 } };
	for (int f = 0; f < 4; f++) {
		V3 n = Norm(Cross(tri[f][1] - tri[f][0], tri[f][2] - tri[f][0]));
		int ia = g.V(tri[f][0], n), ib = g.V(tri[f][1], n), ic = g.V(tri[f][2], n);
		g.T(ia, ib, ic);
		int ja = g.V(tri[f][0], v3(-n.x, -n.y, -n.z)), jb = g.V(tri[f][2], v3(-n.x, -n.y, -n.z)), jc = g.V(tri[f][1], v3(-n.x, -n.y, -n.z));
		g.T(ja, jb, jc);
	}
	GeoToStatic(r, g, out);
}

static void BuildSq(Renderer& r, GpuMesh& out)
{
	Geo& g = g_procGeo;
	g.Clear();
	g.curCol = 0xFFFFFFFF;
	g.Box(v3(0, 0.42f, 0), v3(0.48f, 0.07f, 0.48f));
	GeoToStatic(r, g, out);
}

static void BuildOrb(Renderer& r, GpuMesh& out)
{
	Geo& g = g_procGeo;
	g.Clear();
	g.curCol = 0xFFFFFFFF;
	g.Sphere(v3(0, 0, 0), v3(1, 1, 1), 16, 10);
	GeoToStatic(r, g, out);
}

static void BuildIce(Renderer& r, GpuMesh& out)
{
	Geo& g = g_procGeo;
	g.Clear();
	g.curCol = RGBA8(255, 255, 255);
	const float phi = 1.6180339887f;
	V3 rv[12] = {
		v3(-1, phi, 0), v3(1, phi, 0), v3(-1, -phi, 0), v3(1, -phi, 0),
		v3(0, -1, phi), v3(0, 1, phi), v3(0, -1, -phi), v3(0, 1, -phi),
		v3(phi, 0, -1), v3(phi, 0, 1), v3(-phi, 0, -1), v3(-phi, 0, 1)
	};
	V3 v[12];
	for (int i = 0; i < 12; i++) {
		V3 n = Norm(rv[i]);
		v[i] = v3(n.x * 0.72f, n.y * 0.62f + 0.55f, n.z * 0.72f);
	}
	static const int f[20][3] = {
		{ 0, 11, 5 }, { 0, 5, 1 }, { 0, 1, 7 }, { 0, 7, 10 }, { 0, 10, 11 },
		{ 1, 5, 9 }, { 5, 11, 4 }, { 11, 10, 2 }, { 10, 7, 6 }, { 7, 1, 8 },
		{ 3, 9, 4 }, { 3, 4, 2 }, { 3, 2, 6 }, { 3, 6, 8 }, { 3, 8, 9 },
		{ 4, 9, 5 }, { 2, 4, 11 }, { 6, 2, 10 }, { 8, 6, 7 }, { 9, 8, 1 }
	};
	for (int i = 0; i < 20; i++) {
		V3 a = v[f[i][0]], b = v[f[i][1]], c = v[f[i][2]];
		V3 n = Norm(Cross(b - a, c - a));
		int ia = g.V(a, n), ib = g.V(b, n), ic = g.V(c, n);
		g.T(ia, ib, ic);
		if ((i % 3) == 0) {
			V3 mid = (a + b + c) * (1.f / 3.f);
			V3 tip = mid + n * 0.22f;
			g.Cone(mid, tip, 0.07f, 4);
		}
	}
	GeoToStatic(r, g, out);
}

static void LoadCutCc0(Renderer& r, Library& lib)
{
	for (int i = 0; i < 8; i++) lib.cutCc0[i].tex = -1;
	wchar_t dir[MAX_PATH];
	GetModuleFileNameW(NULL, dir, MAX_PATH);
	wchar_t* sl = wcsrchr(dir, L'\\');
	if (sl) *sl = 0;
	wchar_t path[MAX_PATH];
	swprintf_s(path, L"%s\\tacticsbgm\\resource\\tactics\\cut_cc0.bin", dir);
	HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if (h == INVALID_HANDLE_VALUE) return;
	DWORD sz = GetFileSize(h, NULL);
	if (sz < 16 || sz > 256u * 1024u * 1024u) { CloseHandle(h); return; }
	HANDLE hm = CreateFileMappingW(h, NULL, PAGE_READONLY, 0, 0, NULL);
	const BYTE* b = hm ? (const BYTE*)MapViewOfFile(hm, FILE_MAP_READ, 0, 0, 0) : NULL;
	if (!b || memcmp(b, "CUTC", 4) != 0) {
		if (b) UnmapViewOfFile(b);
		if (hm) CloseHandle(hm);
		CloseHandle(h);
		return;
	}
	const BYTE* p = b + 4;
	const BYTE* end = b + sz;
	UINT ver = 0, ntex = 0, nmesh = 0;
	if (p + 12 > end) { UnmapViewOfFile(b); CloseHandle(hm); CloseHandle(h); return; }
	memcpy(&ver, p, 4); p += 4;
	memcpy(&ntex, p, 4); p += 4;
	memcpy(&nmesh, p, 4); p += 4;
	if (ver != 1 || ntex > 8 || nmesh > 8) { UnmapViewOfFile(b); CloseHandle(hm); CloseHandle(h); return; }
	int slotOf[8];
	for (int i = 0; i < 8; i++) slotOf[i] = -1;
	for (UINT i = 0; i < ntex; i++) {
		if (p + 36 > end) break;
		char name[32];
		memcpy(name, p, 32); p += 32;
		name[31] = 0;
		UINT nb = 0;
		memcpy(&nb, p, 4); p += 4;
		if (p + nb > end) break;
		int slot = -1;
		if (strcmp(name, "rock") == 0) slot = 0;
		else if (strcmp(name, "ice") == 0) slot = 1;
		else if (strcmp(name, "leaf") == 0) slot = 2;
		else if (strcmp(name, "metal") == 0) slot = 3;
		else if (strcmp(name, "dust") == 0) slot = 4;
		if (slot >= 0 && r.LoadPngTex(p, nb, slot)) slotOf[i] = slot;
		p += nb;
	}
	for (UINT i = 0; i < nmesh && i < 8; i++) {
		if (p + 44 > end) break;
		char name[32];
		memcpy(name, p, 32); p += 32;
		name[31] = 0;
		UINT ti = 0, nv = 0, ni = 0;
		memcpy(&ti, p, 4); p += 4;
		memcpy(&nv, p, 4); p += 4;
		memcpy(&ni, p, 4); p += 4;
		size_t vb = (size_t)nv * 36u;
		size_t ib = ((size_t)ni * 2u + 3u) & ~3u;
		if (!nv || ni < 3 || nv > 20000 || ni > 60000 || p + vb + ib > end) break;
		int slot = 0;
		if (strcmp(name, "rock1") == 0) slot = 1;
		else if (strcmp(name, "rock2") == 0) slot = 2;
		else if (strcmp(name, "ice") == 0) slot = 3;
		else if (strcmp(name, "leaf") == 0) slot = 4;
		else if (strcmp(name, "metal") == 0) slot = 5;
		else if (strcmp(name, "dust") == 0) slot = 6;
		else if (strcmp(name, "pillar") == 0) slot = 7;
		if (r.MakeMesh(lib.cutCc0[slot], p, 36, nv, (const WORD*)(p + vb), ni)) {
			int ts = (ti < ntex) ? slotOf[ti] : -1;
			lib.cutCc0[slot].tex = ts;
		}
		p += vb + ib;
	}
	UnmapViewOfFile(b);
	CloseHandle(hm);
	CloseHandle(h);
}

BOOL BuildLibrary(Renderer& r, Library& lib)
{
	ReleaseLibrary(lib);
	int stepN = 12;
	int stepI = 0;
	auto step = [&]() {
		stepI++;
		r.LoadPulse(stepI, stepN < stepI ? stepI : stepN);
	};
	static const char* const bodies[B_COUNT] = { "Knight", "Barbarian", "Mage", "Rogue", "Rogue_Hooded" };
	static const char* const skels[4] = { "Skeleton_Warrior", "Skeleton_Minion", "Skeleton_Rogue", "Skeleton_Mage" };
	for (int i = 0; i < B_COUNT; i++) lib.bodyModel[i] = r.FindModel(bodies[i]);
	for (int i = 0; i < 4; i++) lib.skelModel[i] = r.FindModel(skels[i]);
	for (int b = 0; b < B_COUNT; b++) if (lib.bodyModel[b] < 0) return FALSE;
	for (int g = 0; g < 4; g++) {
		for (int c = 0; c < CL_COUNT; c++) {
			lib.clipMap[g][c] = -1;
			if (g < (int)r.rigs.size()) lib.clipMap[g][c] = r.rigs[g].FindClip(kClipNames[c]);
		}
		if (g < (int)r.rigs.size())
			for (int c = 0; c < CL_COUNT; c++) if (lib.clipMap[g][c] < 0) lib.clipMap[g][c] = lib.clipMap[g][CL_IDLE];
	}
	lib.procModel[0] = -1;
	lib.procModel[LK_SLIME] = MakeSlime(r); step();
	lib.procModel[LK_BAT] = MakeBat(r); step();
	lib.procModel[LK_WYVERN] = MakeWyvern(r); step();
	lib.procModel[LK_GOLEM] = MakeGolem(r); step();
	// 素体の髪型は、その髪型を描くときだけ作る。起動では焼かない。
	lib.humHairN = 0;
	// 人間の髪型は、着ているものだけ後で作る。起動で全髪型を焼かない。
	for (int d = 0; d < 2; d++) for (int l = 0; l < 2; l++) { BuildWing(r, d, l, lib.wing[d][l]); step(); }
	BuildCrown(r, lib.crown); step();
	BuildRing(r, lib.ring); step();
	BuildPyr(r, lib.pyr); step();
	BuildSq(r, lib.sq); step();
	BuildOrb(r, lib.orb); step();
	BuildIce(r, lib.ice); step();
	LoadCutCc0(r, lib);
	// ステージ入場でモンスターをこの印の直後へ読み直す。手続き4体は印より前に残す。
	// 印の位置だと骨を差し替えられ、メッシュだけがタイルの赤丸から外れて巨大になる。
	r.m_keepModels = (int)r.models.size();
	lib.ready = 1;
	return TRUE;
}

void ReleaseLibrary(Library& lib)
{
	g_procGeo.Clear();
	g_procVtx.clear();
	g_geoStaticV.clear();
	g_hairDrawBuf.clear();
	g_fbHairModel = -2;
	for (int s = 0; s < HAIR_STYLES; s++) { g_fbHairMesh[s].Release(); g_fbHairV[s].clear(); }
	for (int b = 0; b < B_COUNT; b++) for (int s = 0; s < HAIR_STYLES; s++) lib.hair[b][s].Release();
	for (int i = 0; i < HUM_HAIR_N; i++) for (int s = 0; s < HAIR_STYLES; s++) { lib.humHair[i][s].Release(); lib.humHairV[i][s].clear(); }
	lib.humHairN = 0;
	for (int d = 0; d < 2; d++) for (int l = 0; l < 2; l++) lib.wing[d][l].Release();
	lib.crown.Release();
	lib.ring.Release();
	lib.pyr.Release();
	lib.sq.Release();
	lib.orb.Release();
	lib.ice.Release();
	for (int i = 0; i < 8; i++) lib.cutCc0[i].Release();
	lib.ready = 0;
}

// ============================================================ アクター
static void AddAtt(Actor& a, const Renderer& r, const char* name)
{
	if (a.nAtt >= 6) return;
	int i = r.FindAttach(name);
	if (i < 0) return;
	const Model& m = r.models[a.model];
	int j = -1;
	if (m.rig >= 0 && m.rig < (int)r.rigs.size()) {
		const char* jn = r.attaches[i].joint;
		j = r.rigs[m.rig].Find(jn);
		if (j < 0 && jn) {
			if (strstr(jn, "head") || strstr(jn, "Head")) j = r.rigs[m.rig].Find("Head");
			else if (strstr(jn, "chest") || strstr(jn, "Chest")) j = r.rigs[m.rig].Find("Chest");
			if (j < 0) {
				bool left = strstr(jn, ".l") || strstr(jn, "_l") || strstr(jn, "Left");
				j = r.rigs[m.rig].Find(left ? "Hand.L" : "Hand.R");
			}
		}
	}
	if (j < 0) return;
	a.att[a.nAtt] = i; a.attJ[a.nAtt] = j; a.nAtt++;
}

static void ActorInit(Actor& a)
{
	memset(&a, 0, sizeof(a));
	static unsigned seq = 1;
	seq = seq * 1664525u + 1013904223u;
	a.idleSeed = ((seq >> 8) & 0xffffff) / 16777216.f;
	if (a.idleSeed < 0.05f) a.idleSeed = 0.05f;
	a.idleOfs = a.idleSeed * 1.6f;
	a.model = -1;
	a.hair = 0;
	a.scale = 1;
	a.htScale = 1.f;
	a.girth = 1.f;
	a.tint = 0xFFFFFFFF;
	a.height = 1.f;
	a.clip = CL_IDLE; a.prev = CL_IDLE;
	a.loop = a.ploop = 1;
	a.blend = 1; a.blendDur = .15f;
	a.animSpeed = 1;
	a.skillPose = a.prevSkill = -1;
	a.gripClip = -1;
	a.poseHold = 0;
	a.blinkSave = -1.f;
	a.frameClip = -1;
	a.frameModel = -1;
}

static void AddWeapons(Actor& a, const Renderer& r, int wl)
{
	switch (wl) {
	case WL_SWORD_SHIELD: AddAtt(a, r, "1H_Sword"); AddAtt(a, r, "Round_Shield"); break;
	case WL_AXE2: AddAtt(a, r, "2H_Axe"); break;
	case WL_CROSSBOW2: AddAtt(a, r, "2H_Crossbow"); break;
	case WL_KNIVES: AddAtt(a, r, "Knife"); AddAtt(a, r, "Knife_Offhand"); break;
	case WL_STAFF: AddAtt(a, r, "2H_Staff"); break;
	case WL_WAND_BOOK: AddAtt(a, r, "1H_Wand"); AddAtt(a, r, "Spellbook"); break;
	case WL_SWORD_BADGE: AddAtt(a, r, "1H_Sword"); AddAtt(a, r, "Badge_Shield"); break;
	case WL_SWORD_BOOK: AddAtt(a, r, "1H_Sword"); AddAtt(a, r, "Spellbook_open"); break;
	case WL_AXES: AddAtt(a, r, "1H_Axe"); AddAtt(a, r, "1H_Axe_Offhand"); break;
	case WL_SWORD2: AddAtt(a, r, "2H_Sword"); break;
	case WL_CROSS_KNIFE: AddAtt(a, r, "1H_Crossbow"); AddAtt(a, r, "Knife_Offhand"); break;
	case WL_SWORD_SPIKE: AddAtt(a, r, "1H_Sword"); AddAtt(a, r, "Spike_Shield"); break;
	}
}

static void EnsureHumHair(Library& lib, Renderer& r, int model, int style)
{
	if (style <= 0 || style >= HAIR_STYLES) return;
	if (model < 0 || model >= (int)r.models.size() || r.models[model].headJ < 0) return;
	int slot = -1;
	for (int s = 0; s < lib.humHairN; s++) if (lib.humHairModel[s] == model) { slot = s; break; }
	if (slot < 0) {
		if (lib.humHairN >= HUM_HAIR_N) return;
		slot = lib.humHairN++;
		lib.humHairModel[slot] = model;
	}
	if (lib.humHair[slot][style].vb && !lib.humHairV[slot][style].empty()) return;
	BuildHair(r, r.models[model], style, lib.humHair[slot][style], 2.2f, &lib.humHairV[slot][style], &lib.humHairPivot[slot][style]);
}

void ActorFromChar(Actor& a, Library& lib, Renderer& r, const CharData& c)
{
	ActorInit(a);
	a.gait = GAIT_BIPED;
	a.body = CharBody(c);
	a.female = c.gender == 1;
	a.scale = a.female ? .40f : .43f;
	const int kind = CharKindOf(c);
	BOOL meshOk = FALSE;
	if (kind == CHAR_KIND_MESH) {
		int pack = CharMesh(c);
		r.EnsureMesh(pack);
		int mi = r.CreatureModel(pack);
		if (mi >= 0 && mi < (int)r.models.size() && r.models[mi].live) {
			int mon = M_COUNT + pack;
			MonsterPrepareScale(mon);
			const MonsterDef& md = MonsterInfo(mon);
			a.gait = MonsterGait(mon);
			a.look = LK_MESH;
			a.proc = 3;
			a.model = mi;
			a.rig = r.models[mi].rig;
			a.avatar = 0;
			float sc = md.scale > 0.02f ? md.scale : 1.f;
			a.scale = sc;
			{
				float bodyw = TacMonsterWide(pack);
				float foot = TacMonsterFoot(pack);
				if (bodyw < foot) bodyw = foot;
				if (bodyw > 0.02f && bodyw * a.scale > 2.5f)
					a.scale = 2.5f / bodyw;
			}
			a.height = 1.7f * a.scale;
			if (md.footSpan >= 1 && md.footSpan <= 5) {
				float tall = TacMonsterTall(pack);
				if (tall > 0.02f) a.height = tall * a.scale;
				if (a.height < 0.55f) a.height = 0.55f;
			}
			a.hover = md.moveType == MV_FLY ? .4f : 0;
			a.mods.Reset(r.models[mi].nJ);
			meshOk = TRUE;
		}
	}
	if (!meshOk) {
		if (kind == CHAR_KIND_SKEL) {
			int si = Clampi(a.body, 0, 3);
			if (lib.skelModel[si] < 0) {
				si = 0;
				for (int i = 0; i < 4; i++) if (lib.skelModel[i] >= 0) { si = i; break; }
			}
			a.body = si;
			a.model = lib.skelModel[si];
		} else {
			a.model = lib.bodyModel[a.body];
		}
		if (a.model < 0) return;
		a.rig = r.models[a.model].rig;
		if (kind == CHAR_KIND_HUM) {
			const char* humName = HumBodyName(a.female, CharModel(c));
			r.EnsureBody(humName);
			int hi = r.FindModel(humName);
			if (hi < 0) {
				const char* old = a.female ? ((a.body == B_MAGE) ? "HumWitch" : "HumMedieval") : ((a.body == B_KNIGHT) ? "HumKing" : "HumAdventurer");
				r.EnsureBody(old);
				hi = r.FindModel(old);
			}
			if (hi >= 0 && r.models[hi].nJ > 8) {
				a.proc = 3;
				a.model = hi;
				a.rig = r.models[hi].rig;
				a.scale = .92f;
				a.mods.Reset(r.models[hi].nJ);
			}
		} else {
			a.proc = 0;
			a.avatar = 0;
		}
	}
	if (kind != CHAR_KIND_MESH && a.proc == 3 && a.model >= 0 && a.model < (int)r.models.size() && r.models[a.model].headJ >= 0) {
		const char* mn = r.models[a.model].name;
		const BOOL digit = (!strncmp(mn, "HumF", 4) || !strncmp(mn, "HumM", 4)) && mn[4] >= '0' && mn[4] <= '9';
		if (!digit) EnsureHumHair(lib, r, a.model, Clampi(c.hair, 0, HAIR_STYLES - 1));
	}
	{
		int tier = ClassInfo(c.cls).tier;
		if (tier > 1) a.scale *= 1.f + (tier - 1) * .02f;
		if (tier >= 5) a.hue += .04f * (tier - 4);
	}
	a.hue = OutfitHue(CharOutfit(c));
	a.face = CharFace(c);
	a.blinkSeed = (kind == CHAR_KIND_HUM) ? HumanBlinkSeed(CharModel(c), a.face, c.gender, CharBust(c)) : 0;
	a.avatar = CharAvatar(c);
	if (kind == CHAR_KIND_MESH || a.proc != 3) a.avatar = 0;
	else {
		if (a.avatar < 1) a.avatar = 1;
		int nAva = r.AvatarCount(a.female ? 1 : 0);
		if (nAva > 0 && a.avatar > nAva) a.avatar = 1;
	}
	// 男性は胸板の厚み（筋肉の量）。保存の値は女性と同じ欄で、未設定は 2。
	a.bust = CharBust(c);
	a.hairCol = HairColor(c.hairColor);
	a.hair = Clampi(c.hair, 0, HAIR_STYLES - 1);
	if (kind == CHAR_KIND_SKEL || kind == CHAR_KIND_MESH) a.hair = 0;
	if (!a.avatar) {
		if (a.body == B_ROGUE_HOOD) a.hair = 0;
		if (c.hat && a.body == B_KNIGHT) a.hair = 0;
	}
	const ClassDef& cd = ClassInfo(c.cls);
	const GearDef* gw = GearOf(c.reserved[6]);
	const GearDef* ga = GearOf(c.reserved[7]);
	auto gearMeshOk = [&](int m) { return m >= 0 && m < r.GearCount(); };
	auto addGearMesh = [&](int mesh, int jointKind) {
		if (!gearMeshOk(mesh) || a.nGear >= 4 || a.rig < 0) return;
		int j = -1;
		if (jointKind == 2) j = r.models[a.model].headJ;
		else if (jointKind == 3) j = r.models[a.model].chestJ;
		else j = r.rigs[a.rig].Find(jointKind == 1 ? "handslot.l" : "handslot.r");
		if (j < 0 && jointKind <= 1) j = r.rigs[a.rig].Find(jointKind == 1 ? "Hand.L" : "Hand.R");
		if (j < 0 && jointKind == 3) j = r.rigs[a.rig].Find("chest");
		if (j < 0 && jointKind == 2) j = r.rigs[a.rig].Find("head");
		if (j < 0) return;
		a.gearM[a.nGear] = mesh;
		a.gearJ[a.nGear] = j;
		a.nGear++;
	};
	auto addGearPiece = [&](const GearDef* g, int slot, int id) {
		if (!g) return;
		const char* att = slot ? g->att1 : g->att0;
		int mesh = slot ? g->mesh1 : g->mesh0;
		int joint = slot ? g->joint1 : g->joint0;
		int vis = GearVisual(g, id, slot);
		if (gearMeshOk(vis)) {
			joint = g->kind == 1 ? (slot ? 2 : 3) : (slot ? 1 : 0);
			addGearMesh(vis, joint);
			return;
		}
		if (att && att[0]) AddAtt(a, r, att);
		else addGearMesh(mesh, joint);
	};
	const char* humName = (a.proc == 3 && a.model >= 0 && a.model < (int)r.models.size()) ? r.models[a.model].name : "";
	BOOL builtInHat = strncmp(humName, "HumWitch", 8) == 0 || strncmp(humName, "HumKing", 7) == 0;
	auto isHeadGear = [](const char* att, int joint) {
		if (joint == 2) return true;
		return att && (strstr(att, "Helmet") || strstr(att, "Hat") || strstr(att, "Crown"));
	};
	bool customWep = gw && (gw->att0 || gw->att1 || gearMeshOk(gw->mesh0) || gearMeshOk(gw->mesh1));
	if (customWep) { addGearPiece(gw, 0, c.reserved[6]); addGearPiece(gw, 1, c.reserved[6]); }
	else AddWeapons(a, r, cd.weaponLook);
	bool namedHead = ga && ga->att1 && (strstr(ga->att1, "Helmet") || strstr(ga->att1, "Hat") || strstr(ga->att1, "Crown"));
	bool helm = namedHead || (ga && ga->joint1 == 2 && gearMeshOk(ga->mesh1));
	bool capeOn = ga && ga->att1 && strstr(ga->att1, "Cape");
	if (kind == CHAR_KIND_MESH) {
	} else if (kind == CHAR_KIND_SKEL) {
		int si = Clampi(a.body, 0, 3);
		if (c.hat && !helm) {
			static const char* const hats[4] = { "Skeleton_Warrior_Helmet", NULL, "Skeleton_Rogue_Hood", "Skeleton_Mage_Hat" };
			if (hats[si]) AddAtt(a, r, hats[si]);
		}
		if (c.cape && !capeOn && si == 2) AddAtt(a, r, "Skeleton_Rogue_Cape");
	} else {
		// アバターの頭は実寸の頭蓋。KayKit の兜を頭骨へ乗せると殻が潰れて地毛が禿げて見える。
		if (c.hat && !helm && !builtInHat && !a.avatar) {
			static const char* const hats[B_COUNT] = { "Knight_Helmet", "Barbarian_Hat", "Mage_Hat", NULL, NULL };
			if (hats[a.body]) AddAtt(a, r, hats[a.body]);
		}
		if (c.cape && !capeOn && !a.avatar) {
			static const char* const capes[B_COUNT] = { "Knight_Cape", "Barbarian_Cape", "Mage_Cape", "Rogue_Cape", "Rogue_Cape" };
			AddAtt(a, r, capes[a.body]);
		}
	}
	a.wepAtt = a.nAtt;
	a.wepGear = a.nGear;
	// アバターの服を着ているあいだは、兜・鎧・体型マントを重ねない。帽子とマントの切替は残す。
	if (ga && !a.avatar) {
		if (!(builtInHat && isHeadGear(ga->att0, ga->joint0))) addGearPiece(ga, 0, c.reserved[7]);
		if (!(builtInHat && isHeadGear(ga->att1, ga->joint1))) addGearPiece(ga, 1, c.reserved[7]);
	}
	if (cd.moveType == MV_FLY || CharHasPas(c, PAS_FLY) || c.cls == C_SKYKNIGHT) a.wings = 1;
	if (c.cls == C_DRAGONLORD) a.wings = 2;
	a.wingGrade = PasWingGrade(c);
	if (cd.tier >= 3) a.scale *= 1.06f;
	const Model& m = r.models[a.model];
	a.mods.Reset(m.nJ);
	if (a.female && m.rig >= 0 && kind != CHAR_KIND_SKEL && kind != CHAR_KIND_MESH) {
		const Rig& g = r.rigs[m.rig];
		static const struct { const char* n; float x, y, z; } kOwn[] = {
			{ "chest", .82f, 1.f, .86f }, { "spine", .8f, 1.f, .86f }, { "hips", 1.16f, 1.f, 1.08f },
			{ "upperarm.l", .78f, 1.f, .78f }, { "upperarm.r", .78f, 1.f, .78f },
			{ "lowerarm.l", .8f, 1.f, .8f }, { "lowerarm.r", .8f, 1.f, .8f },
			{ "upperleg.l", .96f, 1.f, .96f }, { "upperleg.r", .96f, 1.f, .96f },
			{ "lowerleg.l", .86f, 1.f, .86f }, { "lowerleg.r", .86f, 1.f, .86f },
		};
		for (int k = 0; k < (int)(sizeof(kOwn) / sizeof(kOwn[0])) && !a.avatar; k++) {
			int j = g.Find(kOwn[k].n);
			if (j >= 0 && j < MAXJ) a.mods.own[j] = v3(kOwn[k].x, kOwn[k].y, kOwn[k].z);
		}
		int hd = g.Find("head");
		if (hd >= 0 && hd < MAXJ) a.mods.scale[hd] = v3(1.06f, 1.06f, 1.06f);
		a.mods.any = 1;
	}
	{
		static const float kHt[HT_N] = { .86f, .93f, 1.f, 1.08f, 1.16f };
		a.htScale = kHt[CharHt(c)];
		a.avaTint = AvaClothTint(CharAvaCol(c));
		// 人間は CS が身長を掛ける。手続きメッシュはワールド倍率のまま。
		if (a.proc != 3) a.scale *= a.htScale;
	}
	if (kind != CHAR_KIND_MESH && m.rig >= 0 && m.rig < (int)r.rigs.size()) {
		const Rig& g = r.rigs[m.rig];
		auto mulOwn = [&](const char* n, float x, float y, float z) {
			int j = g.Find(n);
			if (j < 0 || j >= MAXJ) return;
			a.mods.own[j].x *= x; a.mods.own[j].y *= y; a.mods.own[j].z *= z;
			a.mods.any = 1;
		};
		int fig = CharFig(c);
		const int woman = a.female ? 1 : 0;
		static const float kBody[2][FIG_N] = {
			{ 0.90f, 0.98f, 1.08f, 1.18f, 1.30f },
			{ 0.86f, 0.94f, 1.04f, 1.14f, 1.24f },
		};
		static const float kWaist[2][FIG_N] = {
			{ 0.92f, 0.98f, 1.06f, 1.14f, 1.22f },
			{ 0.70f, 0.80f, 0.92f, 1.04f, 1.16f },
		};
		static const float kArm[2][FIG_N] = {
			{ 0.84f, 0.94f, 1.08f, 1.18f, 1.32f },
			{ 0.76f, 0.86f, 0.96f, 1.06f, 1.14f },
		};
		static const float kLeg[2][FIG_N] = {
			{ 0.90f, 0.98f, 1.06f, 1.12f, 1.18f },
			{ 0.80f, 0.88f, 0.98f, 1.06f, 1.14f },
		};
		float bd = kBody[woman][fig], ws = kWaist[woman][fig], lm = kArm[woman][fig], lg = kLeg[woman][fig];
		float chest = woman ? bd * 0.98f : bd * 1.06f;
		mulOwn("Hips", bd, 1.f, bd * (woman ? 1.04f : 1.f)); mulOwn("hips", bd, 1.f, bd * (woman ? 1.04f : 1.f));
		mulOwn("Chest", chest, 1.f, bd); mulOwn("chest", chest, 1.f, bd);
		mulOwn("Abdomen", ws, 1.f, ws * 0.96f); mulOwn("abdomen", ws, 1.f, ws * 0.96f);
		// 胸の下半分は Torso の重みが約半分混ざる。Torso を腹（ws）と同じだけ奥へ絞ると乳房の下だけ急にくびれて服が潰れるので、胸と腹の中間にする。
		const float tx = 0.5f * (ws + chest), tz = 0.35f * ws + 0.65f * bd;
		mulOwn("Torso", tx, 1.f, tz); mulOwn("torso", tx, 1.f, tz);
		mulOwn("Spine", ws, 1.f, ws * 0.94f); mulOwn("spine", ws, 1.f, ws * 0.94f);
		mulOwn("UpperLeg.L", lg, 1.f, lg); mulOwn("upperleg.l", lg, 1.f, lg);
		mulOwn("UpperLeg.R", lg, 1.f, lg); mulOwn("upperleg.r", lg, 1.f, lg);
		mulOwn("LowerLeg.L", lg, 1.f, lg); mulOwn("lowerleg.l", lg, 1.f, lg);
		mulOwn("LowerLeg.R", lg, 1.f, lg); mulOwn("lowerleg.r", lg, 1.f, lg);
		mulOwn("UpperArm.L", lm, 1.f, lm); mulOwn("upperarm.l", lm, 1.f, lm);
		mulOwn("UpperArm.R", lm, 1.f, lm); mulOwn("upperarm.r", lm, 1.f, lm);
		mulOwn("LowerArm.L", lm, 1.f, lm); mulOwn("lowerarm.l", lm, 1.f, lm);
		mulOwn("LowerArm.R", lm, 1.f, lm); mulOwn("lowerarm.r", lm, 1.f, lm);
		// 肉付きは首・手・足先にも少し出る（鎖骨の骨は局所 Z が縦向きなので拡縮するとデコルテが歪むため触らない）。未設定の体型（1）で 1。
		{
			const float nk = 1.f + (bd / kBody[woman][1] - 1.f) * 0.55f;
			const float hd = 1.f + (lm / kArm[woman][1] - 1.f) * 0.35f;
			const float ft = 1.f + (lg / kLeg[woman][1] - 1.f) * 0.25f;
			mulOwn("Neck", nk, 1.f, nk); mulOwn("neck", nk, 1.f, nk);
			mulOwn("Hand.L", hd, 1.f, hd); mulOwn("hand.l", hd, 1.f, hd);
			mulOwn("Hand.R", hd, 1.f, hd); mulOwn("hand.r", hd, 1.f, hd);
			mulOwn("Foot.L", ft, 1.f, ft); mulOwn("foot.l", ft, 1.f, ft);
			mulOwn("Foot.R", ft, 1.f, ft); mulOwn("foot.r", ft, 1.f, ft);
			a.girth = bd / kBody[woman][1];
		}
		if (a.female && !a.avatar) {
			// A〜H。旧 5 段の値は A・B・C・E・G に残し、間を埋める。
			static const float kBx[BUST_N] = { .94f, .98f, 1.04f, 1.07f, 1.10f, 1.13f, 1.16f, 1.19f };
			static const float kBy[BUST_N] = { .98f, 1.01f, 1.04f, 1.055f, 1.07f, 1.085f, 1.10f, 1.115f };
			static const float kBz[BUST_N] = { .96f, 1.00f, 1.06f, 1.09f, 1.12f, 1.16f, 1.20f, 1.24f };
			int b = CharBust(c);
			mulOwn("Chest", kBx[b], kBy[b], kBz[b]);
			mulOwn("chest", kBx[b], kBy[b], kBz[b]);
		}
	}
	if (kind == CHAR_KIND_MESH) {
		if (a.htScale > 0.05f) a.height *= a.htScale;
		if (a.wings && a.hover < 0.2f) a.hover = .35f;
	} else {
		a.height = (a.proc == 3 ? 1.75f : 2.35f) * a.scale * (a.proc == 3 && a.htScale > 0.05f ? a.htScale : 1.f);
		a.hover = a.wings ? .35f : 0;
	}
	if (a.proc == 3 && a.rig >= 0 && a.rig < (int)r.rigs.size()) {
		int hj = r.rigs[a.rig].Find("Hair");
		if (hj >= 0 && hj < MAXJ) {
			static const float kHair[HAIR_STYLES][3] = {
				{ 1.00f, 0.14f, 1.00f },
				{ 0.96f, 0.12f, 0.96f },
				{ 1.02f, 0.88f, 1.02f },
				{ 0.72f, 0.92f, 1.08f },
				{ 1.32f, 0.70f, 0.86f },
				{ 1.08f, 0.16f, 1.04f },
				{ 1.00f, 0.95f, 1.00f },
				{ 1.04f, 1.08f, 1.04f },
				{ 1.28f, 0.92f, 1.28f },
				{ 0.86f, 1.22f, 0.90f },
				{ 0.92f, 0.78f, 1.12f },
				{ 0.72f, 0.88f, 1.18f },
			};
			int s = Clampi(a.hair, 0, HAIR_STYLES - 1);
			a.mods.scale[hj] = v3(kHair[s][0], kHair[s][1], kHair[s][2]);
			a.mods.any = 1;
		}
	}
	// 持ち物のある手は、指を物の形に合わせた握り（Grip クリップのコマ）にする。手の骨か、その下の持ち手の骨に付いた物だけ。
	if (a.proc == 3 && a.rig >= 0 && a.rig < (int)r.rigs.size()) {
		const Rig& g = r.rigs[a.rig];
		a.gripClip = g.FindClip("Grip");
		for (int i = 0; i < a.nAtt + a.nGear && a.gripClip >= 0; i++) {
			int j = i < a.nAtt ? a.attJ[i] : a.gearJ[i - a.nAtt];
			int side = -1;
			for (int p = j; p >= 0 && p < g.nJ && side < 0; p = g.parent[p]) {
				if (p == m.handR) side = 0;
				else if (p == m.handL) side = 1;
			}
			if (side < 0) continue;
			int k = GRIP_NONE;
			if (i < a.nAtt) {
				const char* nm = r.attaches[a.att[i]].name;
				if (strstr(nm, "Crossbow")) k = GRIP_TRIGGER;
				else if (strstr(nm, "Bow")) k = GRIP_BOW;
				else if (strstr(nm, "book") || strstr(nm, "Book")) k = GRIP_BOOK;
				else if (strstr(nm, "Shield")) k = GRIP_SHIELD;
				else if (strstr(nm, "Wand")) k = GRIP_WAND;
				else if (strstr(nm, "Staff") || strstr(nm, "Spear")) k = GRIP_STAFF;
				else if (strstr(nm, "Arrow") || strstr(nm, "Dart")) k = GRIP_PINCH;
				else k = GRIP_FIST;
			} else k = r.GearGrip(a.gearM[i - a.nAtt]);
			// 盾と本は持ち手の補助、武器の握りを優先する。
			if (k != GRIP_NONE && (a.grip[side] == GRIP_NONE || a.grip[side] == GRIP_SHIELD || a.grip[side] == GRIP_BOOK)) a.grip[side] = k;
		}
		for (int s = 0; s < 2; s++) {
			if (!a.grip[s]) continue;
			for (int j = 0; j < g.nJ && j < 64; j++) {
				const char* nm = g.names[j];
				size_t n = strlen(nm);
				if (n < 3 || nm[n - 2] != '.' || nm[n - 1] != (s ? 'L' : 'R')) continue;
				if (!strncmp(nm, "Index", 5) || !strncmp(nm, "Middle", 6) || !strncmp(nm, "Ring", 4) || !strncmp(nm, "Pinky", 5) || !strncmp(nm, "Thumb", 5))
					a.gripMask[s] |= 1ull << j;
			}
		}
	}
}

void ActorFromMonster(Actor& a, const Library& lib, const Renderer& r, int monster, int boss)
{
	ActorInit(a);
	MonsterPrepareScale(monster);
	a.gait = MonsterGait(monster);
	const MonsterDef& md = MonsterInfo(monster);
	a.look = md.look;
	DWORD t = md.tint;
	a.tint = RGBA8((t >> 16) & 255, (t >> 8) & 255, t & 255);
	float bs = boss ? 1.15f : 1.f;
	if (md.look == LK_MESH) {
		int mi = r.CreatureModel(md.model);
		a.model = md.model;
		float sc = md.scale > 0.02f ? md.scale : 1.f;
		a.scale = sc * bs;
		{
			float body = TacMonsterWide(md.model);
			float foot = TacMonsterFoot(md.model);
			if (body < foot) body = foot;
			if (body > 0.02f && body * a.scale > 2.5f)
				a.scale = 2.5f / body;
		}
		a.height = 1.7f * a.scale;
		if (md.footSpan >= 1 && md.footSpan <= 5) {
			float tall = TacMonsterTall(md.model);
			if (tall > 0.02f) a.height = tall * a.scale;
			if (a.height < 0.55f) a.height = 0.55f;
		}
		a.hover = md.moveType == MV_FLY ? .4f : 0;
		if (mi >= 0) {
			a.proc = 3;
			a.model = mi;
			a.rig = r.models[mi].rig;
			a.mods.Reset(r.models[mi].nJ);
			const char* nm = r.models[mi].name;
			if (nm && strncmp(nm, "Hum", 3) == 0)
				a.blinkSeed = HumanBlinkSeed(mi, 0, 0, 0);
		} else {
			a.proc = 2;
			a.model = -1;
			a.rig = -1;
		}
		return;
	}
	if (md.look == LK_KAYKIT) {
		int mi = md.model;
		int body = -1;
		if (mi >= 100 && mi < 104) mi = lib.skelModel[mi - 100];
		else if (mi >= 104 && mi < 104 + B_COUNT) { body = mi - 104; mi = lib.bodyModel[body]; }
		a.model = (mi >= 0 && mi < (int)r.models.size()) ? mi : lib.skelModel[1];
		a.rig = r.models[a.model].rig;
		a.scale = .43f * md.scale * bs;
		if (body >= 0) {
			AddWeapons(a, r, md.weaponLook);
			if (md.moveType == MV_FLY) { a.wings = 1; a.hover = .35f; }
		} else switch (md.weaponLook) {
		case 1: AddAtt(a, r, "Skeleton_Blade"); break;
		case 2: AddAtt(a, r, "Skeleton_Axe"); AddAtt(a, r, "Skeleton_Shield_Small_A"); break;
		case 3: AddAtt(a, r, "Skeleton_Crossbow"); AddAtt(a, r, "Skeleton_Rogue_Hood"); AddAtt(a, r, "Skeleton_Rogue_Cape"); break;
		case 4: AddAtt(a, r, "Skeleton_Staff"); AddAtt(a, r, "Skeleton_Mage_Hat"); break;
		case 5: AddAtt(a, r, "Skeleton_Blade"); AddAtt(a, r, "Skeleton_Shield_Large_A"); AddAtt(a, r, "Skeleton_Warrior_Helmet"); break;
		}
		a.height = 2.3f * a.scale;
		a.mods.Reset(r.models[a.model].nJ);
	} else {
		a.proc = 1;
		a.model = lib.procModel[md.look];
		a.rig = -1;
		a.scale = md.scale * bs;
		static const float H[5] = { 1, .62f, 1.45f, 1.75f, 1.65f };
		a.height = H[md.look] * a.scale;
		if (a.model >= 0) a.mods.Reset(r.models[a.model].nJ);
	}
}

static Q4 QFromRot(const M4& m)
{
	V3 x = v3(m.m[0], m.m[1], m.m[2]);
	V3 y = v3(m.m[4], m.m[5], m.m[6]);
	V3 z = v3(m.m[8], m.m[9], m.m[10]);
	float lx = Len(x), ly = Len(y), lz = Len(z);
	if (lx > 1e-8f) x = x * (1.f / lx);
	if (ly > 1e-8f) y = y * (1.f / ly);
	if (lz > 1e-8f) z = z * (1.f / lz);
	float tr = x.x + y.y + z.z;
	Q4 q;
	if (tr > 0.f) {
		float s = sqrtf(tr + 1.f) * 2.f;
		q.w = 0.25f * s;
		q.x = (y.z - z.y) / s;
		q.y = (z.x - x.z) / s;
		q.z = (x.y - y.x) / s;
	} else if (x.x > y.y && x.x > z.z) {
		float s = sqrtf(1.f + x.x - y.y - z.z) * 2.f;
		q.w = (y.z - z.y) / s;
		q.x = 0.25f * s;
		q.y = (x.y + y.x) / s;
		q.z = (x.z + z.x) / s;
	} else if (y.y > z.z) {
		float s = sqrtf(1.f + y.y - x.x - z.z) * 2.f;
		q.w = (z.x - x.z) / s;
		q.x = (x.y + y.x) / s;
		q.y = 0.25f * s;
		q.z = (y.z + z.y) / s;
	} else {
		float s = sqrtf(1.f + z.z - x.x - y.y) * 2.f;
		q.w = (x.y - y.x) / s;
		q.x = (x.z + z.x) / s;
		q.y = (y.z + z.y) / s;
		q.z = 0.25f * s;
	}
	float l = sqrtf(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
	if (l > 1e-8f) { q.x /= l; q.y /= l; q.z /= l; q.w /= l; }
	else { q.x = q.y = q.z = 0.f; q.w = 1.f; }
	return q;
}

void ActorPlay(Actor& a, int clip, int loop, float blendTime)
{
	if (clip == a.clip && loop && a.loop) return;
	a.holdN = 0;
	if (blendTime > 0.f && a.poseValid && a.pose.nJ > 0) {
		int n = a.pose.nJ;
		if (n > MAXJ) n = MAXJ;
		for (int j = 0; j < n; j++) {
			const M4& L = a.pose.local[j];
			a.holdP[j] = v3(L.m[12], L.m[13], L.m[14]);
			a.holdQ[j] = QFromRot(L);
		}
		a.holdN = n;
		if (blendTime < 0.16f) blendTime = 0.16f;
	}
	static unsigned roll = 1;
	roll = roll * 1664525u + 1013904223u;
	a.motPick = 1 + (int)(roll % 8);
	if (clip == CL_DEATH) {
		if (a.fallKind <= 0) a.fallKind = 1 + (int)(roll % 5);
	} else if (clip == CL_SPAWN) {
		a.riseKind = 1 + (int)(roll % 4);
	} else a.fallKind = 0;
	a.prev = a.clip; a.pt = a.t; a.ploop = a.loop; a.prevSkill = a.skillPose;
	a.clip = clip; a.t = 0; a.loop = loop;
	a.blendDur = max(.001f, blendTime);
	a.blend = blendTime <= 0 ? 1.f : 0.f;
	if (loop && clip == CL_IDLE && a.proc == 3) a.t = a.idleOfs;
}

void ActorPreview(Actor& a, const Library& lib, const Renderer& r, int kind, int style, int idleClip, BOOL fly, BOOL giveWings, BOOL restart)
{
	if (kind < 0 || kind > 6) kind = 0;
	a.animSpeed = kind == 2 ? 1.15f : 1.f;
	a.skillPose = -1;
	a.flap = 0.f;
	if (fly && giveWings && a.wings <= 0 && kind != 6) {
		a.wings = 1;
		if (a.hover < 0.2f) a.hover = 0.35f;
	}
	int clip = idleClip;
	int loop = 1;
	float blend = .12f;
	BOOL hold = FALSE;
	if (kind == 1 || kind == 2) {
		clip = kind == 2 ? CL_RUN : CL_WALK;
		if (fly) a.flap = 1.f;
	} else if (kind == 6) {
		clip = CL_DEATH;
		loop = 0;
		blend = .10f;
		a.hover = 0.f;
		a.legOk = 0;
		a.flyLean = 0.f;
		if (a.clip == CL_DEATH && restart) a.fallKind = (a.fallKind % 5) + 1;
		else if (a.clip != CL_DEATH || a.fallKind <= 0) a.fallKind = 1;
	} else if (kind >= 3) {
		clip = AttackClipFor(style, kind == 5 ? 1 : 0);
		if (kind == 3) { loop = 0; blend = .05f; hold = TRUE; }
		else blend = .1f;
	}
	if (restart && loop) a.loop = 0;
	ActorPlay(a, clip, loop, blend);
	if (hold) {
		a.t = ActorClipLen(a, lib, r, clip) * ActorWindup(a, r, clip);
		a.animSpeed = 0.f;
	}
}

float HumanBlinkSeed(int model, int face, int gender, int bust)
{
	return (float)(model * 13 + face * 5 + gender * 29 + bust * 3 + 1) * 0.0137f;
}

float HumanBlink(float time, float seed)
{
	if (seed <= 0.f) return 0.f;
	float cycle = 11.f;
	float t = fmodf(time + seed * 9.4f, cycle);
	if (t < 0.f) t += cycle;
	unsigned s = (unsigned)(seed * 4096.f + 19.f);
	if (!s) s = 1u;
	float cursor = 0.4f + (s % 90) * 0.004f;
	for (int i = 0; i < 8; i++) {
		s = s * 1664525u + 1013904223u;
		float gap = 1.7f + (s % 1000) * (1.8f / 1000.f);
		cursor += gap;
		if (cursor >= cycle) break;
		float dt = t - cursor;
		if (dt < 0.f || dt > 0.38f) {
			if ((s & 3u) != 0u) continue;
			dt = t - (cursor + 0.42f);
			if (dt < 0.f || dt > 0.22f) continue;
		}
		if (dt < 0.06f) return dt / 0.06f;
		if (dt < 0.20f) return 1.f;
		float u = (dt - 0.20f) / 0.18f;
		if (u > 1.f) u = 1.f;
		return 1.f - u;
	}
	return 0.f;
}

void ActorUpdate(Actor& a, float dt)
{
	a.t += dt * a.animSpeed;
	a.pt += dt * a.animSpeed;
	if (a.blend < 1.f) a.blend = min(1.f, a.blend + dt / a.blendDur);
	float goal = a.flap > 0.5f ? 1.f : 0.f;
	float k = 1.f - expf(-dt * 8.f);
	a.flyLean += (goal - a.flyLean) * k;
	if (a.flyLean < 0.001f) a.flyLean = 0.f;
	else if (a.flyLean > 0.999f) a.flyLean = 1.f;
	// 浮いている人の脚。移動中はばた足、待機は重さで垂れてぶらぶら。角度は骨の X（前後）まわり、負で後ろ。
	// 目標へ減衰の弱いばねで寄せるので、動き出しや止まりで脚が遅れて振れ、少し揺れ返してから落ち着く。
	if (a.proc != 3 || a.hover < 0.05f) { a.legOk = 0; return; }
	const float st = Clampf(dt, 0.f, 1.f / 15.f);
	a.legT += st;
	const float mv = a.flyLean;
	float tg[7];
	for (int s = 0; s < 2; s++) {
		const float ph = a.legT * 6.2831853f * 1.6f + s * 3.14159265f;
		const float sw = a.legT * 6.2831853f * 0.37f + s * 1.9f + a.idleSeed * 6.f;
		// 腰に対して太ももを前後に振ると、腰に付いた裾や後ろの裾から太ももと脛が抜ける。後ろへ流すのは腰の前傾で、ばた足は膝の曲げ伸ばしにする。
		const float hipM = 0.03f + 0.04f * sinf(ph);
		const float kneeM = -0.18f - 0.14f * (0.5f + 0.5f * sinf(ph - 1.2f));
		// 垂れた脚は重さで脛がほぼ真下を向く（膝の曲げ ≒ 股の前への曲げ）。脛が後ろへ振れないので長い裾から抜けない。
		// 股を前へ大きく曲げると、脚に付く前の裾と腰に付く後ろの裾が割れて、脇から脛が見える。
		const float hipI = (s ? 0.07f : 0.03f) + 0.025f * sinf(sw);
		const float kneeI = -hipI - 0.03f - 0.025f * sinf(sw + 0.8f);
		tg[s * 3 + 0] = hipI + (hipM - hipI) * mv;
		tg[s * 3 + 1] = kneeI + (kneeM - kneeI) * mv;
		// 足首は負でつま先が下。垂れた足は力が抜けて下を向き、ばた足では脛の線に沿って伸びる。
		tg[s * 3 + 2] = -0.50f - 0.25f * mv - 0.10f * sinf(ph + 0.6f) * mv - 0.05f * sinf(sw) * (1.f - mv);
	}
	tg[6] = -0.30f * mv;
	if (!a.legOk) {
		for (int i = 0; i < 7; i++) { a.legQ[i] = tg[i]; a.legV[i] = 0.f; }
		a.legOk = 1;
		return;
	}
	// 1/120 秒刻み。固有 1.5Hz・減衰比 0.35。腰の前傾は重いので遅く。
	for (float left = st; left > 1e-5f; left -= 1.f / 120.f) {
		const float h = left < 1.f / 120.f ? left : 1.f / 120.f;
		for (int i = 0; i < 7; i++) {
			const float w0 = i == 6 ? 6.f : 9.4f;
			const float acc = (tg[i] - a.legQ[i]) * w0 * w0 - a.legV[i] * 2.f * 0.35f * w0;
			a.legV[i] += acc * h;
			a.legQ[i] += a.legV[i] * h;
		}
	}
}

static const char* MotN(const char* const* n, int count, int pick)
{
	if (!n || count <= 0) return NULL;
	int i = pick > 0 ? (pick - 1) % count : 0;
	return n[i];
}

static int MonsterClip(const Renderer& r, const Model& m, int clip, int skill, int fallKind, int riseKind, int motPick)
{
	if (m.rig < 0 || m.rig >= (int)r.rigs.size()) return -1;
	const Rig& g = r.rigs[m.rig];
	// 人体はモーションキャプチャで全部の型を持つので名前どおりに引き、スキルの範囲・効果・威力・属性で別の型に替える。
	if (strncmp(m.name, "Hum", 3) == 0 && m.name[3] >= 'A' && m.name[3] <= 'Z' && clip >= 0 && clip < CL_COUNT) {
		const char* alt = NULL;
		BOOL melee = clip == CL_1H_SLICE || clip == CL_1H_STAB || clip == CL_1H_CHOP || clip == CL_2H_CHOP || clip == CL_2H_SPIN || clip == CL_PUNCH;
		if (clip == CL_DEATH) {
			const char* n[] = { "Death_A", "Death_Tumble", "Death_Collapse", "Death_Slide", "Death_Kneel" };
			alt = MotN(n, 5, fallKind);
		} else if (clip == CL_SPAWN) {
			const char* n[] = { "Spawn_Ground", "Spawn_Lay", "Spawn_Side", "Spawn_Roll" };
			alt = MotN(n, 4, riseKind);
		} else if (clip == CL_DODGE) {
			const char* n[] = { "Dodge_Backward", "Dodge_Roll", "Dodge_Hop", "Dodge_Slide" };
			alt = MotN(n, 4, motPick);
		} else if (clip == CL_BLOCK) {
			const char* n[] = { "Block", "Block_Shield", "Block_Break" };
			alt = MotN(n, 3, motPick);
		} else if (clip == CL_HIT_A || clip == CL_HIT_B) {
			const char* n[] = { "Hit_A", "Hit_B", "Hit_Knock" };
			alt = MotN(n, 3, motPick + (clip == CL_HIT_B ? 1 : 0));
		} else if (clip == CL_TAUNT) {
			const char* n[] = { "Taunt", "Taunt_Dance", "Taunt_Call" };
			alt = MotN(n, 3, motPick);
		} else if (clip == CL_STUN) {
			alt = (motPick & 1) ? "Stun_Crouch" : "Stun_Loop";
		} else if (clip == CL_CONFUSE) {
			alt = (motPick & 1) ? "Confuse_Shamble" : "Confuse_Loop";
		} else if (clip == CL_RUN && (motPick & 1)) alt = "Running_Sprint";
		else if (clip == CL_WALK && (motPick % 3) == 0) alt = "Walking_Formal";
		else if (clip == CL_JUMP && (motPick & 1)) alt = "Jump_Ninja";
		else if (clip == CL_INTERACT && (motPick & 1)) alt = "Interact_Pickup";
		else if (skill >= 0 && (skill < SKL_COUNT || IsCraftId(skill) || IsSummonId(skill))) {
			const SkillDef& sd = SkillInfo(skill);
			BOOL cast = clip == CL_CAST_SHOOT || clip == CL_CAST_RAISE || clip == CL_CAST_LONG || clip == CL_THROW || clip == CL_TAUNT || clip == CL_USE;
			if (sd.kind == SK_PHYS && melee) {
				if (sd.shape == SH_LINE) {
					const char* n[] = { "Skill_Dash", "Skill_Combo", "Atk_Upper", "Skill_Jab" };
					alt = MotN(n, 4, skill + motPick);
				} else if (sd.shape == SH_FAN) alt = (motPick & 1) ? "2H_Melee_Attack_Spin" : "Atk_ComboB";
				else if (sd.effect == EF_STUN || sd.effect == EF_SLOW || sd.effect == EF_DEFDOWN || sd.effect == EF_IGNDEF)
					alt = (motPick & 1) ? "Skill_Bash" : "Skill_Hook";
				else if (sd.power >= 150 || sd.hits >= 3) {
					const char* n[] = { "Skill_Heavy", "Atk_HeavyB", "Atk_Chop" };
					alt = MotN(n, 3, skill + motPick);
				} else {
					const char* n[] = { NULL, "Skill_Hook", "Skill_Jab", "Skill_Combo", "Atk_Chop", "Atk_Push", "Atk_Upper", "Atk_ComboB" };
					alt = MotN(n, 8, skill + motPick + clip);
				}
			} else if (sd.kind == SK_MAGIC && cast) {
				if (sd.element == EL_FIRE) alt = (motPick & 1) ? "Cast_Throw" : "Cast_Point";
				else if (sd.element == EL_EARTH) alt = (motPick & 1) ? "Cast_Kneel" : "Cast_Ground";
				else if (sd.element == EL_ICE) alt = (motPick & 1) ? "Cast_Chant" : "Cast_Ground";
				else if (sd.element == EL_THUNDER) alt = "Cast_Point";
				else if (sd.element == EL_DARK || sd.element == EL_POISON) alt = (motPick & 1) ? "Cast_Claw" : "Cast_Chant";
				else if (sd.element == EL_HOLY) alt = (motPick & 1) ? "Cast_Chant" : "Cast_Heal";
				else if (sd.element == EL_WIND) alt = "Spellcast_Long";
			} else if (sd.kind == SK_HEAL && cast) {
				if (sd.effect == EF_RAISE) alt = (motPick & 1) ? "Cast_Chant" : "Cast_Heal";
				else if (sd.area >= 3 || sd.shape == SH_FAN) alt = "Spellcast_Long";
				else alt = (motPick & 1) ? "Cast_Kneel" : "Cast_Heal";
			} else if (sd.kind == SK_BUFF && cast) {
				if (sd.effect == EF_CLEANSE) alt = "Use_Item";
				else if (sd.area >= 2) alt = (motPick & 1) ? "Cast_Chant" : "Spellcast_Long";
				else alt = (motPick & 1) ? "Spellcast_Raise" : "Cast_Heal";
			}
		} else if (melee) {
			const char* n[] = { NULL, "Skill_Hook", "Skill_Jab", "Atk_Upper", "Atk_Chop", "Atk_Push", "Skill_Combo", "Atk_HeavyB" };
			alt = MotN(n, 8, motPick + clip);
		}
		int c = alt ? g.FindClip(alt) : -1;
		if (c < 0) c = g.FindClip(kClipNames[clip]);
		if (c >= 0) return c;
	}
	int want = clip;
	if (want == CL_HIT_B) want = CL_HIT_A;
	if (want == CL_THROW) want = CL_1H_SHOOT;
	if (want == CL_PUNCH) want = CL_1H_STAB;
	if (want == CL_CAST_LONG) want = CL_CAST_SHOOT;
	int c = (want >= 0 && want < CL_COUNT) ? g.FindClip(kClipNames[want]) : -1;
	if (c >= 0) return c;
	switch (want) {
	case CL_WALK: case CL_RUN: c = g.FindClip("Walking_A"); break;
	case CL_1H_CHOP: case CL_1H_SLICE: case CL_1H_STAB: case CL_2H_CHOP: case CL_2H_SPIN:
	case CL_1H_SHOOT: case CL_2H_SHOOT: case CL_CAST_SHOOT: case CL_CAST_RAISE: case CL_CAST_LONG:
		c = g.FindClip("1H_Melee_Attack_Slice_Diagonal");
		if (c < 0) c = g.FindClip("1H_Melee_Attack_Chop");
		break;
	default: c = g.FindClip("Idle"); break;
	}
	if (c < 0) c = g.FindClip("Idle");
	return c;
}

// 人体の物理スキルの型（突進・盾・大技）は 0.24 で構え、回転は 0.16。魔法の型は元の型と同じ時刻に作ってある。
float ActorWindup(const Actor& a, const Renderer& r, int clip)
{
	if (a.proc == 3 && a.skillPose >= 0 && a.model >= 0 && a.model < (int)r.models.size()) {
		const Model& m = r.models[a.model];
		int ci = MonsterClip(r, m, clip, a.skillPose, a.fallKind, a.riseKind, a.motPick);
		if (ci >= 0) {
			const char* nm = r.rigs[m.rig].clips[ci].name;
			if (strncmp(nm, "Skill_", 6) == 0) return 0.24f;
			if (strcmp(nm, kClipNames[CL_2H_SPIN]) == 0) return 0.16f;
		}
	}
	switch (clip) {
	case CL_2H_SHOOT: case CL_1H_SHOOT: case CL_THROW: return 0.26f;
	case CL_CAST_SHOOT: case CL_CAST_LONG: return 0.36f;
	case CL_CAST_RAISE: return 0.32f;
	case CL_2H_CHOP: case CL_1H_CHOP: return 0.30f;
	case CL_2H_SPIN: return 0.16f;
	default: return 0.22f;
	}
}

float ActorClipLen(const Actor& a, const Library& lib, const Renderer& r, int clip)
{
	if (a.proc == 3) {
		if (a.model < 0 || a.model >= (int)r.models.size()) return 1.f;
		int ci = MonsterClip(r, r.models[a.model], clip, a.skillPose, a.fallKind, a.riseKind, a.motPick);
		if (ci < 0) return 1.f;
		return r.rigs[r.models[a.model].rig].clips[ci].Duration();
	}
	if (a.proc) return ProcLen(ProcKind(clip));
	if (a.rig < 0 || a.rig >= (int)r.rigs.size()) return 1.f;
	int ci = lib.clipMap[a.rig][clip];
	if (ci < 0) return 1.f;
	return r.rigs[a.rig].clips[ci].Duration();
}

BOOL ActorClipDone(const Actor& a, const Library& lib, const Renderer& r)
{
	return !a.loop && a.t >= ActorClipLen(a, lib, r, a.clip);
}

static void SpinJointBack(const Model& m, Pose& pose, int j, float pitch);
static int HumanJoint(const Renderer& r, const Model& m, const char* a, const char* b);
// スタンは膝を折って座らせ、睡眠は腰を倒して寝かせる。凍結は姿勢を変えず動きだけ止める。
static void UpdateJointGlobal(const Model& m, Pose& pose, int j)
{
	if (j < 0 || j >= m.nJ || j >= pose.nJ) return;
	int pa = m.parent[j];
	pose.global[j] = MMul(pose.local[j], pa >= 0 ? pose.global[pa] : m.top);
}

static void ApplyDownPose(Actor& a, const Renderer& r)
{
	if (!a.poseValid || (a.poseHold != 1 && a.poseHold != 2)) return;
	if (a.model < 0 || a.model >= (int)r.models.size()) return;
	const Model& m = r.models[a.model];
	int ul = HumanJoint(r, m, "UpperLeg.L", "upperleg.l");
	int ur = HumanJoint(r, m, "UpperLeg.R", "upperleg.r");
	if (ul < 0 || ur < 0) return;
	if (a.poseHold == 1) {
		SpinJointBack(m, a.pose, ul, 1.15f);
		SpinJointBack(m, a.pose, ur, 1.15f);
		UpdateJointGlobal(m, a.pose, ul);
		UpdateJointGlobal(m, a.pose, ur);
		int ll = HumanJoint(r, m, "LowerLeg.L", "lowerleg.l");
		int lr = HumanJoint(r, m, "LowerLeg.R", "lowerleg.r");
		UpdateJointGlobal(m, a.pose, ll);
		UpdateJointGlobal(m, a.pose, lr);
		SpinJointBack(m, a.pose, ll, -1.35f);
		SpinJointBack(m, a.pose, lr, -1.35f);
		UpdateJointGlobal(m, a.pose, ll);
		UpdateJointGlobal(m, a.pose, lr);
		int fl = HumanJoint(r, m, "Foot.L", "foot.l");
		int fr = HumanJoint(r, m, "Foot.R", "foot.r");
		UpdateJointGlobal(m, a.pose, fl);
		UpdateJointGlobal(m, a.pose, fr);
		SpinJointBack(m, a.pose, fl, 0.55f);
		SpinJointBack(m, a.pose, fr, 0.55f);
		int chest = HumanJoint(r, m, "Chest", "chest");
		SpinJointBack(m, a.pose, chest, 0.22f);
		r.FinishPose(m, a.pose, &a.mods);
	} else {
		int hips = HumanJoint(r, m, "Hips", "hips");
		SpinJointBack(m, a.pose, hips, -1.2f);
		r.FinishPose(m, a.pose, &a.mods);
		SpinJointBack(m, a.pose, ul, 0.4f);
		SpinJointBack(m, a.pose, ur, 0.4f);
		UpdateJointGlobal(m, a.pose, ul);
		UpdateJointGlobal(m, a.pose, ur);
		int ll = HumanJoint(r, m, "LowerLeg.L", "lowerleg.l");
		int lr = HumanJoint(r, m, "LowerLeg.R", "lowerleg.r");
		UpdateJointGlobal(m, a.pose, ll);
		UpdateJointGlobal(m, a.pose, lr);
		SpinJointBack(m, a.pose, ll, -0.5f);
		SpinJointBack(m, a.pose, lr, -0.5f);
		r.FinishPose(m, a.pose, &a.mods);
	}
}

// 翼で飛んでいるあいだ、腰から下だけをモデルの +Z（背中）へ倒す。上半身のクリップはそのまま。
// 回転は関節の原点まわり。左右で骨のローカル軸が鏡でも、同じ向きに流れる。
static void SpinJointBack(const Model& m, Pose& pose, int j, float pitch)
{
	if (pitch == 0.f || j < 0 || j >= m.nJ || j >= pose.nJ) return;
	int pa = m.parent[j];
	if (pa < 0 || pa >= pose.nJ) return;
	const M4& G = pose.global[j];
	M4 lin = G;
	lin.m[12] = lin.m[13] = lin.m[14] = 0.f;
	lin.m[15] = 1.f;
	M4 G2 = MMul(lin, MRotX(pitch));
	G2.m[12] = G.m[12];
	G2.m[13] = G.m[13];
	G2.m[14] = G.m[14];
	G2.m[15] = 1.f;
	pose.local[j] = MMul(G2, MInverse(pose.global[pa]));
}

static int HumanJoint(const Renderer& r, const Model& m, const char* a, const char* b)
{
	if (m.rig < 0 || m.rig >= (int)r.rigs.size()) return -1;
	int j = r.rigs[m.rig].Find(a);
	if (j < 0 && b) j = r.rigs[m.rig].Find(b);
	if (j < 0 || j >= m.nJ) return -1;
	return j;
}

static void ApplyCrouchPose(Actor& a, const Renderer& r)
{
	a.crouchRig = 0;
	float cr = a.crouch;
	if (!a.poseValid || cr <= 0.005f || a.poseHold != 0) return;
	if (a.clip == CL_DEATH || a.clip == CL_STUN || a.clip == CL_SPAWN) return;
	if (a.proc == 1 || a.proc == 2) return;
	if (a.model < 0 || a.model >= (int)r.models.size()) return;
	const Model& m = r.models[a.model];
	int ul = HumanJoint(r, m, "UpperLeg.L", "upperleg.l");
	int ur = HumanJoint(r, m, "UpperLeg.R", "upperleg.r");
	int ll = HumanJoint(r, m, "LowerLeg.L", "lowerleg.l");
	int lr = HumanJoint(r, m, "LowerLeg.R", "lowerleg.r");
	int fl = HumanJoint(r, m, "Foot.L", "foot.l");
	int fr = HumanJoint(r, m, "Foot.R", "foot.r");
	int hips = HumanJoint(r, m, "Hips", "hips");
	if (ul < 0 || ur < 0 || ll < 0 || lr < 0 || hips < 0) return;

	auto syncGlobal = [&]() {
		for (int j = 0; j < m.nJ && j < a.pose.nJ; j++) {
			int pa = m.parent[j];
			a.pose.global[j] = MMul(a.pose.local[j], pa >= 0 ? a.pose.global[pa] : m.top);
		}
	};
	BOOL hasFoot = (fl >= 0 && fr >= 0 && fl < a.pose.nJ && fr < a.pose.nJ);
	float footBefore = hasFoot
		? min(a.pose.global[fl].m[13], a.pose.global[fr].m[13])
		: min(a.pose.global[ll].m[13], a.pose.global[lr].m[13]);

	// 歩行・走行クリップの脚運びを維持したまま、股・膝・足首を曲げて腰を落とす
	SpinJointBack(m, a.pose, ul, 0.78f * cr);
	SpinJointBack(m, a.pose, ur, 0.78f * cr);
	syncGlobal();
	SpinJointBack(m, a.pose, ll, -1.42f * cr);
	SpinJointBack(m, a.pose, lr, -1.42f * cr);
	syncGlobal();
	if (hasFoot) {
		SpinJointBack(m, a.pose, fl, 0.64f * cr);
		SpinJointBack(m, a.pose, fr, 0.64f * cr);
		syncGlobal();
	}

	// 胴と胸を前傾させて頭が上レイヤーに当たらないよう屈め、視線だけやや前へ戻す
	int abd = HumanJoint(r, m, "Abdomen", "spine_01");
	if (abd < 0) abd = HumanJoint(r, m, "Spine", "spine");
	int chest = HumanJoint(r, m, "Chest", "chest");
	int neck = HumanJoint(r, m, "Neck", "neck");
	int head = HumanJoint(r, m, "Head", "head");
	if (abd >= 0) {
		SpinJointBack(m, a.pose, abd, -0.44f * cr);
		syncGlobal();
	}
	if (chest >= 0) {
		SpinJointBack(m, a.pose, chest, -0.48f * cr);
		syncGlobal();
	}
	if (neck >= 0) {
		SpinJointBack(m, a.pose, neck, 0.16f * cr);
		syncGlobal();
	}
	if (head >= 0) {
		SpinJointBack(m, a.pose, head, 0.24f * cr);
		syncGlobal();
	}

	// 接地足裏の高さが浮かないよう、膝曲げによる上昇分だけ骨盤の Y を下げる
	float footAfter = hasFoot
		? min(a.pose.global[fl].m[13], a.pose.global[fr].m[13])
		: min(a.pose.global[ll].m[13], a.pose.global[lr].m[13]);
	float dy = footBefore - footAfter;
	if (fabsf(dy) > 1e-5f) {
		M4 G = a.pose.global[hips];
		G.m[13] += dy;
		int pa = m.parent[hips];
		const M4& P = (pa >= 0 && pa < a.pose.nJ) ? a.pose.global[pa] : m.top;
		a.pose.local[hips] = MMul(G, MInverse(P));
	}
	r.FinishPose(m, a.pose, &a.mods);
	a.crouchRig = 1;
}
// 歩きの脚を残したまま後ろへ倒すと、太ももが水平まで上がって長い裾を突き破る。
static void ApplyFlyTrail(Actor& a, const Renderer& r)
{
	if (!a.legOk || a.proc != 3 || !a.poseValid || a.poseHold) return;
	if (a.clip == CL_DEATH || a.clip == CL_BLOCK || a.clip == CL_DODGE || a.clip == CL_STUN || a.clip == CL_CONFUSE) return;
	if (a.model < 0 || a.model >= (int)r.models.size()) return;
	const Model& m = r.models[a.model];
	if (strncmp(m.name, "Hum", 3) != 0) return;
	int jt[2][3] = {
		{ HumanJoint(r, m, "UpperLeg.L", "upperleg.l"), HumanJoint(r, m, "LowerLeg.L", "lowerleg.l"), HumanJoint(r, m, "Foot.L", "foot.l") },
		{ HumanJoint(r, m, "UpperLeg.R", "upperleg.r"), HumanJoint(r, m, "LowerLeg.R", "lowerleg.r"), HumanJoint(r, m, "Foot.R", "foot.r") } };
	if (jt[0][0] < 0 || jt[1][0] < 0) return;
	// 脚の下の骨（つま先など）もクリップの歩きを持つので休みへ戻す。
	for (int j = 0; j < m.nJ && j < a.pose.nJ; j++) {
		BOOL leg = FALSE;
		for (int p = j; p >= 0 && !leg; p = m.parent[p]) leg = p == jt[0][0] || p == jt[1][0];
		if (!leg) continue;
		V3 s = m.restS[j];
		if (a.mods.any) { s.x *= a.mods.scale[j].x; s.y *= a.mods.scale[j].y; s.z *= a.mods.scale[j].z; }
		a.pose.local[j] = MTRS(m.restT[j], m.restR[j], s);
	}
	int hips = HumanJoint(r, m, "Hips", "hips");
	if (hips >= 0) {
		const float bobW = a.legT * (a.flap > 0.5f ? 10.5f : 4.8f);
		const float bobY = (a.flap > 0.5f ? 0.032f : 0.014f) * sinf(bobW);
		const float bobZ = (a.flap > 0.5f ? 0.014f : 0.006f) * cosf(bobW * 0.5f);
		a.pose.local[hips].m[13] += bobY;
		a.pose.local[hips].m[14] += bobZ;
		if (fabsf(a.legQ[6]) > 1e-4f) SpinJointBack(m, a.pose, hips, a.legQ[6]);
	}
	// 腰と脚の global だけを親子順に更新し、最後に 1 回だけ FinishPose で palette を確定する。
	for (int j = 0; j < m.nJ && j < a.pose.nJ; j++) {
		int pa = m.parent[j];
		a.pose.global[j] = MMul(a.pose.local[j], pa >= 0 ? a.pose.global[pa] : m.top);
	}
	for (int k = 0; k < 3; k++) {
		for (int s = 0; s < 2; s++) {
			int jj = jt[s][k];
			if (jj < 0 || jj >= m.nJ) continue;
			if (k > 0) {
				int pa = m.parent[jj];
				a.pose.global[jj] = MMul(a.pose.local[jj], pa >= 0 ? a.pose.global[pa] : m.top);
			}
			SpinJointBack(m, a.pose, jj, a.legQ[s * 3 + k]);
			int pa = m.parent[jj];
			a.pose.global[jj] = MMul(a.pose.local[jj], pa >= 0 ? a.pose.global[pa] : m.top);
		}
	}
	r.FinishPose(m, a.pose, &a.mods);
}

void ActorPose(Actor& a, const Library& lib, const Renderer& r)
{
	a.poseValid = 0;
	if (a.proc == 3 && a.loop && a.flap < 0.5f && a.model >= 0 && (a.clip == CL_IDLE || (a.clip >= CL_IDLE_GLANCE_L && a.clip <= CL_IDLE_CROSS))) {
		float len = ActorClipLen(a, lib, r, a.clip);
		if (len > 0.05f && a.t >= len) {
			int next = CL_IDLE;
			if (a.clip == CL_IDLE) {
				a.idleSeed = fmodf(a.idleSeed * 12.9898f + 0.173f, 1.f);
				if (a.idleSeed < 0.f) a.idleSeed += 1.f;
				float s = a.idleSeed;
				if (s < 0.55f) next = CL_IDLE;
				else if (s < 0.64f) next = CL_IDLE_GLANCE_L;
				else if (s < 0.73f) next = CL_IDLE_GLANCE_R;
				else if (s < 0.82f) next = CL_IDLE_LOOK;
				else if (s < 0.90f) next = CL_IDLE_STRETCH;
				else if (s < 0.96f) next = CL_IDLE_SHIFT;
				else next = CL_IDLE_CROSS;
			}
			if (next == a.clip) a.t = fmodf(a.t, len);
			else ActorPlay(a, next, 1, .35f);
		}
	}
	if (a.proc == 3) {
		if (a.model < 0 || a.model >= (int)r.models.size()) return;
		const Model& m = r.models[a.model];
		a.modelPtr = &m;
		int ca = MonsterClip(r, m, a.clip, a.skillPose, a.fallKind, a.riseKind, a.motPick);
		int cb = MonsterClip(r, m, a.prev, a.prevSkill, a.fallKind, a.riseKind, a.motPick);
		r.EvalPose(m, ca, a.t, a.loop, cb, a.pt, a.ploop, a.blend, &a.mods, a.pose, a.blend < 1.f ? a.holdQ : NULL, a.blend < 1.f ? a.holdP : NULL, a.blend < 1.f ? a.holdN : 0);
		// 持ち物のある手の指だけ握りの型に替える。素手の指はクリップに捕った動きのまま。
		if (a.gripClip >= 0 && m.rig >= 0 && m.rig < (int)r.rigs.size() && a.gripClip < (int)r.rigs[m.rig].clips.size() && (a.grip[0] || a.grip[1])) {
			const Clip& gc = r.rigs[m.rig].clips[a.gripClip];
			for (int s = 0; s < 2; s++) {
				if (!a.grip[s] || a.grip[s] > gc.nFrames) continue;
				const Q4* gq = &gc.q[(size_t)(a.grip[s] - 1) * m.nJ];
				for (int j = 0; j < m.nJ && j < 64; j++) {
					if (!(a.gripMask[s] >> j & 1)) continue;
					V3 sc = m.restS[j];
					if (a.mods.any) { sc.x *= a.mods.scale[j].x; sc.y *= a.mods.scale[j].y; sc.z *= a.mods.scale[j].z; }
					a.pose.local[j] = MTRS(m.restT[j], gq[j], sc);
				}
			}
			r.FinishPose(m, a.pose, &a.mods);
		}
		a.poseValid = 1;
		a.poseFrame = r.m_frame;
	} else if (a.proc == 2) {
		a.crouchRig = 0;
		a.poseValid = 1;
		a.poseFrame = r.m_frame;
		return;
	} else {
		if (a.model < 0 || a.model >= (int)r.models.size()) return;
		const Model& m = r.models[a.model];
		a.modelPtr = &m;
		if (a.proc) {
			Q4 rot[MAXJ], rotB[MAXJ];
			V3 tr[MAXJ], trB[MAXJ];
			PoseMods pm, pmB;
			ProcAnim(a.look, a.clip, a.t, rot, tr, pm, m.nJ);
			if (a.blend < 1.f && a.holdN > 0) {
				int n = m.nJ;
				if (n > a.holdN) n = a.holdN;
				for (int j = 0; j < n; j++) {
					rot[j] = QNlerp(a.holdQ[j], rot[j], a.blend);
					tr[j] = Lerp(a.holdP[j], tr[j], a.blend);
				}
			} else if (a.blend < 1.f) {
				ProcAnim(a.look, a.prev, a.pt, rotB, trB, pmB, m.nJ);
				for (int j = 0; j < m.nJ; j++) {
					rot[j] = QNlerp(rotB[j], rot[j], a.blend);
					tr[j] = Lerp(trB[j], tr[j], a.blend);
					pm.scale[j] = Lerp(pmB.scale[j], pm.scale[j], a.blend);
				}
				pm.any |= pmB.any;
			}
			r.EvalPoseLocal(m, rot, tr, &pm, a.pose);
		} else {
			if (a.rig < 0 || a.rig >= 4) return;
			int ca = lib.clipMap[a.rig][a.clip], cb = lib.clipMap[a.rig][a.prev];
			r.EvalPose(m, ca, a.t, a.loop, cb, a.pt, a.ploop, a.blend, &a.mods, a.pose, a.blend < 1.f ? a.holdQ : NULL, a.blend < 1.f ? a.holdP : NULL, a.blend < 1.f ? a.holdN : 0);
		}
		a.poseValid = 1;
		a.poseFrame = r.m_frame;
	}
	ApplyFlyTrail(a, r);
	ApplyDownPose(a, r);
	ApplyCrouchPose(a, r);
	if (a.poseValid && (a.clip == CL_DODGE || a.clip == CL_BLOCK) && a.proc == 3 && a.model >= 0 && a.model < (int)r.models.size()) {
		const Model& rm = r.models[a.model];
		if (strncmp(rm.name, "Hum", 3) == 0) {
			float e = a.t / 0.42f;
			if (e < 0.f) e = 0.f;
			if (e > 1.f) e = 1.f;
			float w = sinf(e * 3.14159265f);
			if (w > 0.02f) {
				if (a.clip == CL_DODGE) {
					int abd = HumanJoint(r, rm, "Abdomen", "spine_01");
					int chest = HumanJoint(r, rm, "Chest", "chest");
					SpinJointBack(rm, a.pose, abd, -0.35f * w);
					r.FinishPose(rm, a.pose, &a.mods);
					SpinJointBack(rm, a.pose, chest, -0.55f * w);
					r.FinishPose(rm, a.pose, &a.mods);
				} else {
					int chest = HumanJoint(r, rm, "Chest", "chest");
					int al = HumanJoint(r, rm, "UpperArm.L", "upperarm_l");
					int arj = HumanJoint(r, rm, "UpperArm.R", "upperarm_r");
					SpinJointBack(rm, a.pose, chest, 0.22f * w);
					SpinJointBack(rm, a.pose, al, -1.15f * w);
					SpinJointBack(rm, a.pose, arj, -1.15f * w);
					r.FinishPose(rm, a.pose, &a.mods);
				}
			}
		}
	}
	// スキルごとに腕の軌道を作る。数種のクリップを使い回すと、詠唱も斬りも同じに見える。
	// 人体はモーションキャプチャのスキル別の型を引くので、腕を作り直すと捕った動きが消える。
	BOOL combat = a.clip == CL_1H_CHOP || a.clip == CL_1H_SLICE || a.clip == CL_1H_STAB || a.clip == CL_2H_CHOP || a.clip == CL_2H_SPIN
		|| a.clip == CL_1H_SHOOT || a.clip == CL_2H_SHOOT || a.clip == CL_CAST_SHOOT || a.clip == CL_CAST_RAISE || a.clip == CL_CAST_LONG
		|| a.clip == CL_THROW || a.clip == CL_PUNCH;
	if (!a.poseValid || a.skillPose < 0 || !combat || a.model < 0 || a.model >= (int)r.models.size()) return;
	const Model& sm = r.models[a.model];
	if (sm.rig < 0 || sm.rig >= (int)r.rigs.size() || sm.nJ <= 0) return;
	if (strncmp(sm.name, "Hum", 3) == 0 && sm.name[3] >= 'A' && sm.name[3] <= 'Z') return;
	const Rig& rg = r.rigs[sm.rig];
	const SkillDef& sd = SkillInfo(a.skillPose);
	float len = ActorClipLen(a, lib, r, a.clip);
	if (len < 0.05f) len = 0.05f;
	float u = a.t / len;
	if (u < 0.f) u = 0.f;
	if (u > 1.f) u = 1.f;
	int id = a.skillPose;
	int el = sd.element;
	if (el < 0) el = 0;
	int kind = sd.kind;
	int shape = sd.shape;
	int ef = sd.effect;
	if (ef < 0) ef = 0;
	int pw = sd.power;
	if (pw < 0) pw = 0;
	int magic = kind != SK_PHYS;
	int heal = kind == SK_HEAL || kind == SK_BUFF;
	int hits = sd.hits;
	if (hits < 1) hits = 1;
	if (hits > 6) hits = 6;
	int shoot = a.clip == CL_1H_SHOOT || a.clip == CL_2H_SHOOT;
	// ダメージの瞬間は戦闘側の割合に合わせる。射撃は矢を放つ時刻、魔法は詠唱が解ける時刻。
	float hitU = shoot ? 0.32f : (magic ? 0.40f : 0.42f);
	float wind = hitU * (0.38f + 0.22f * (float)((id * 3 + el + hits) % 7) / 6.f);
	if (wind < 0.08f) wind = 0.08f;
	if (hitU - wind < 0.06f) wind = hitU - 0.06f;
	float env;
	if (u < wind) env = -Smooth01(u / wind);
	else if (u < hitU) env = -1.f + 2.f * Smooth01((u - wind) / (hitU - wind));
	else env = 1.f - Smooth01((u - hitU) / (1.f - hitU));
	if (hits > 1 && u > hitU) {
		float gap = 0.36f;
		int n = (int)((u - hitU) / gap);
		if (n < hits - 1) {
			float local = (u - hitU - n * gap) / gap;
			float pulse = local < 0.42f ? -Smooth01(local / 0.42f) : Smooth01((local - 0.42f) / 0.58f);
			env = env * 0.35f + pulse * 0.65f;
		}
	}
	// 同じクリップでも、スキルの番号・属性・範囲・効果・威力で腕の軌道が別になる。
	auto vary = [&](int salt, float lo, float hi) -> float {
		unsigned h = (unsigned)(id * 131 + el * 17 + kind * 7 + shape * 11 + ef * 13 + (pw & 255) * 3 + hits * 19 + salt * 97);
		h ^= h >> 13; h *= 0x5bd1e995u; h ^= h >> 15;
		return lo + (hi - lo) * ((h & 1023u) / 1023.f);
	};
	float xRc, zRc, eRc, tRc, wRc, xRs, zRs, eRs, tRs, wRs;
	float xLc, zLc, eLc, xLs, zLs, eLs;
	if (heal) {
		xRc = vary(1, 0.35f, 0.7f); zRc = vary(2, 0.02f, 0.2f); eRc = vary(3, 1.7f, 2.2f); tRc = vary(4, 0.4f, 1.1f); wRc = vary(5, -0.2f, 0.2f);
		xRs = vary(6, 2.1f, 2.6f); zRs = vary(7, 0.35f, 0.7f); eRs = vary(8, 0.05f, 0.35f); tRs = vary(9, 0.0f, 0.4f); wRs = vary(10, -0.15f, 0.3f);
		xLc = xRc; zLc = zRc; eLc = eRc; xLs = xRs; zLs = zRs; eLs = eRs;
	} else if (magic) {
		xRc = vary(1, 0.75f, 1.55f); zRc = vary(2, -0.15f, 0.45f); eRc = vary(3, 1.15f, 1.9f); tRc = vary(4, 0.2f, 0.9f); wRc = vary(5, -0.3f, 0.35f);
		xRs = vary(6, 0.9f, 1.7f); zRs = vary(7, -0.2f, 0.55f); eRs = vary(8, 0.35f, 1.15f); tRs = vary(9, -0.2f, 0.5f); wRs = vary(10, -0.4f, 0.45f);
		xLc = xRc + vary(11, -0.15f, 0.15f); zLc = zRc; eLc = eRc + vary(12, -0.1f, 0.1f);
		xLs = xRs + vary(13, -0.2f, 0.2f); zLs = zRs; eLs = eRs;
	} else if (shape == SH_LINE) {
		xRc = vary(1, 1.15f, 1.7f); zRc = vary(2, -0.15f, 0.25f); eRc = vary(3, 0.55f, 1.15f); tRc = vary(4, -0.2f, 0.35f); wRc = vary(5, -0.45f, 0.15f);
		xRs = vary(6, 1.25f, 1.75f); zRs = vary(7, -0.12f, 0.12f); eRs = vary(8, 0.02f, 0.28f); tRs = vary(9, -0.15f, 0.25f); wRs = vary(10, -0.2f, 0.35f);
		xLc = vary(14, 0.25f, 0.7f); zLc = vary(15, 0.15f, 0.55f); eLc = vary(16, 0.7f, 1.3f);
		xLs = vary(17, 0.15f, 0.55f); zLs = vary(18, 0.05f, 0.4f); eLs = vary(19, 0.45f, 0.95f);
	} else if (shape == SH_FAN) {
		xRc = vary(1, 2.2f, 2.9f); zRc = vary(2, 0.7f, 1.5f); eRc = vary(3, 0.7f, 1.45f); tRc = vary(4, 0.1f, 0.7f); wRc = vary(5, -0.5f, 0.2f);
		xRs = vary(6, 0.45f, 1.15f); zRs = vary(7, -1.35f, -0.35f); eRs = vary(8, 0.05f, 0.4f); tRs = vary(9, -0.3f, 0.3f); wRs = vary(10, -0.35f, 0.4f);
		xLc = vary(14, 1.4f, 2.4f); zLc = vary(15, 0.4f, 1.2f); eLc = vary(16, 0.5f, 1.2f);
		xLs = vary(17, 0.5f, 1.3f); zLs = vary(18, -0.8f, 0.2f); eLs = vary(19, 0.15f, 0.7f);
	} else {
		xRc = vary(1, 1.6f, 2.85f); zRc = vary(2, -0.35f, 1.25f); eRc = vary(3, 0.45f, 1.5f); tRc = vary(4, -0.25f, 0.8f); wRc = vary(5, -0.55f, 0.45f);
		xRs = vary(6, 0.25f, 1.45f); zRs = vary(7, -1.15f, 0.35f); eRs = vary(8, 0.02f, 0.5f); tRs = vary(9, -0.35f, 0.4f); wRs = vary(10, -0.4f, 0.5f);
		xLc = vary(14, 0.2f, 1.1f); zLc = vary(15, 0.05f, 0.8f); eLc = vary(16, 0.4f, 1.25f);
		xLs = vary(17, 0.1f, 0.9f); zLs = vary(18, -0.3f, 0.45f); eLs = vary(19, 0.2f, 0.9f);
	}
	float wob = sinf(u * 3.14159265f * (1.f + (float)((id + hits) % 4)));
	xRc += wob * vary(20, -0.08f, 0.08f);
	zRs += wob * vary(21, -0.06f, 0.06f);
	auto mix = [&](float chamber, float strike) {
		if (env < 0.f) return chamber * (-env);
		return strike * env;
	};
	float fade = Smooth01(a.blend);
	auto putArm = [&](int j, float pitch, float yaw, float roll) {
		if (j < 0 || j >= sm.nJ || j >= a.pose.nJ) return;
		M4 rest = MTRS(v3(0, 0, 0), sm.restR[j], sm.restS[j]);
		M4 sp = MMul(MMul(MRotY(yaw), MRotX(pitch)), MRotZ(roll));
		M4 S = MMul(rest, sp);
		S.m[12] = sm.restT[j].x; S.m[13] = sm.restT[j].y; S.m[14] = sm.restT[j].z;
		M4 C = a.pose.local[j];
		if (fade < 0.999f) {
			for (int k = 0; k < 16; k++) S.m[k] = C.m[k] + (S.m[k] - C.m[k]) * fade;
		}
		a.pose.local[j] = S;
	};
	auto addBone = [&](int j, float pitch, float yaw) {
		if (j < 0 || j >= a.pose.nJ) return;
		M4 L = a.pose.local[j];
		float tx = L.m[12], ty = L.m[13], tz = L.m[14];
		L.m[12] = L.m[13] = L.m[14] = 0.f;
		L = MMul(L, MMul(MRotY(yaw * fade), MRotX(pitch * fade)));
		L.m[12] = tx; L.m[13] = ty; L.m[14] = tz;
		a.pose.local[j] = L;
	};
	float xR = mix(xRc, xRs), zR = mix(zRc, zRs), eR = mix(eRc, eRs), tR = mix(tRc, tRs), wR = mix(wRc, wRs);
	float xL = mix(xLc, xLs), zL = mix(zLc, zLs), eL = mix(eLc, eLs);
	if (eR < 0.f) eR = 0.f;
	if (eL < 0.f) eL = 0.f;
	int uR = rg.Find("UpperArm.R"), uL = rg.Find("UpperArm.L");
	int fR = rg.Find("LowerArm.R"), fL = rg.Find("LowerArm.L");
	int hR = rg.Find("Hand.R"), hL = rg.Find("Hand.L");
	int sR = rg.Find("Shoulder.R"), sL = rg.Find("Shoulder.L");
	if (uR >= 0) putArm(uR, xR, tR * -1.f, zR);
	if (fR >= 0) putArm(fR, eR, 0.f, 0.f);
	if (hR >= 0) putArm(hR, wR, 0.f, 0.f);
	if (uL >= 0) putArm(uL, xL, tR, -zL);
	if (fL >= 0) putArm(fL, eL, 0.f, 0.f);
	if (hL >= 0) putArm(hL, wR * 0.6f, 0.f, 0.f);
	float shR = 0.22f * (xR > 1.5f ? xR - 1.5f : 0.f);
	float shL = 0.22f * (xL > 1.5f ? xL - 1.5f : 0.f);
	if (sR >= 0) putArm(sR, shR, 0.f, 0.22f * (zR > 1.2f ? zR - 1.2f : 0.f));
	if (sL >= 0) putArm(sL, shL, 0.f, -0.22f * (zL > 1.2f ? zL - 1.2f : 0.f));
	addBone(rg.Find("Chest"), mix(heal ? -0.12f : (magic ? 0.08f : 0.24f), heal ? 0.22f : (magic ? -0.22f : -0.38f)) + vary(22, -0.06f, 0.06f), mix(vary(23, -0.18f, 0.18f), zR * 0.22f));
	addBone(rg.Find("Head"), mix(heal ? -0.4f : (magic ? 0.16f : 0.1f), heal ? 0.28f : (magic ? -0.08f : -0.16f)) + vary(24, -0.05f, 0.05f), mix(vary(25, -0.12f, 0.12f), -zR * 0.12f));
	r.FinishPose(sm, a.pose, &a.mods);
}

M4 ActorWorld(const Actor& a, V3 pos, float face)
{
	float lean = -a.recoil * .72f;
	float sx = a.scale, sy = a.scale, sz = a.scale;
	if (a.crouch > 0.005f && !a.crouchRig && a.poseHold == 0) {
		sy *= (1.f - 0.36f * a.crouch);
		float w = 1.f + 0.08f * a.crouch;
		sx *= w;
		sz *= w;
	}
	return MMul(MMul(MMul(MScale(sx, sy, sz), MRotX(lean)), MRotY(face + PI)), MTrans(pos.x, pos.y, pos.z));
}

V3 ActorJointWorld(const Actor& a, const M4& world, int which)
{
	float hl = a.height / max(.01f, a.scale);
	V3 fallback = MXformPt(world, v3(0, hl * (which == 0 ? .85f : .55f), 0));
	if (!a.poseValid || a.model < 0) return fallback;
	int j = -1;
	if (a.proc == 3 && a.modelPtr) {
		const Model& hm = *(const Model*)a.modelPtr;
		j = which == 0 ? hm.headJ : (which == 1 ? hm.handR : hm.chestJ);
	} else if (a.proc) {
		static const int J[5][3] = { { 0, 0, 0 }, { SJ_TOP, SJ_TOP, SJ_BODY }, { BJ_HEAD, BJ_HEAD, BJ_BODY }, { WJ_HEAD, WJ_JAW, WJ_BODY }, { GJ_HEAD, GJ_FR, GJ_TORSO } };
		j = J[Clampi(a.look, 0, 4)][Clampi(which, 0, 2)];
	} else {
		const Model& m = *(const Model*)a.modelPtr;
		j = which == 0 ? m.headJ : (which == 1 ? m.handR : m.chestJ);
	}
	if (j < 0 || j >= a.pose.nJ) return fallback;
	M4 g = MMul(a.pose.global[j], world);
	V3 p = v3(g.m[12], g.m[13], g.m[14]);
	if (which == 0) p.y += a.height * (a.proc == 3 ? .04f : .18f);
	return p;
}

int AttackClipFor(int style, int variant, int skill)
{
	int clip = CL_1H_SLICE;
	switch (style) {
	case AS_SLASH: clip = variant ? CL_1H_CHOP : CL_1H_SLICE; break;
	case AS_CHOP2: clip = variant ? CL_2H_SPIN : CL_2H_CHOP; break;
	case AS_STAB: clip = variant ? CL_1H_SLICE : CL_1H_STAB; break;
	case AS_SHOOT: clip = CL_2H_SHOOT; break;
	case AS_SHOOT1: clip = variant ? CL_THROW : CL_1H_SHOOT; break;
	case AS_CAST: clip = CL_CAST_SHOOT; break;
	case AS_SPIN: clip = CL_2H_SPIN; break;
	case AS_PUNCH: clip = CL_PUNCH; break;
	case AS_BITE: clip = CL_1H_STAB; break;
	default: break;
	}
	if (skill < 0) return clip;
	if (style == AS_SHOOT || style == AS_SHOOT1 || style == AS_CAST) return clip;
	const SkillDef& sd = SkillInfo(skill);
	if (sd.kind != SK_PHYS) return clip;
	if (sd.shape == SH_LINE) return variant ? CL_1H_STAB : CL_2H_SPIN;
	if (sd.shape == SH_FAN) return CL_2H_SPIN;
	if (sd.effect == EF_STUN || sd.effect == EF_SLOW || sd.effect == EF_DEFDOWN || sd.effect == EF_IGNDEF) return CL_2H_CHOP;
	if (sd.power >= 150) return variant ? CL_2H_CHOP : CL_1H_CHOP;
	if (sd.hits >= 3) return CL_2H_SPIN;
	if (sd.area >= 3) return variant ? CL_2H_SPIN : CL_2H_CHOP;
	int pat = (skill * 7 + variant * 3) & 3;
	if (style == AS_SLASH) {
		const int t[4] = { CL_1H_SLICE, CL_1H_CHOP, CL_2H_CHOP, CL_1H_STAB };
		return t[pat];
	}
	if (style == AS_PUNCH || style == AS_BITE) {
		const int t[4] = { CL_PUNCH, CL_1H_STAB, CL_2H_CHOP, CL_TAUNT };
		return t[pat];
	}
	return clip;
}

int CastClipFor(int kind, int skill)
{
	if (skill >= 0) {
		const SkillDef& sd = SkillInfo(skill);
		kind = sd.kind;
		if (kind == SK_HEAL) {
			if (sd.effect == EF_RAISE) return CL_CAST_RAISE;
			if (sd.area >= 3 || sd.shape == SH_FAN) return CL_CAST_LONG;
			if (sd.shape == SH_LINE) return CL_CAST_SHOOT;
			int pat = (skill * 5) % 3;
			if (pat == 0) return CL_CAST_RAISE;
			if (pat == 1) return CL_CAST_LONG;
			return CL_CAST_SHOOT;
		}
		if (kind == SK_BUFF) {
			if (sd.effect == EF_CLEANSE) return CL_USE;
			if (sd.area >= 2) return CL_CAST_LONG;
			return (skill & 1) ? CL_CAST_RAISE : CL_CAST_LONG;
		}
		if (kind == SK_MAGIC) {
			if (skill == SKL_METEOR || skill == SKL_APOC || skill == SKL_STORM || skill == SKL_GRAVITY
				|| skill == SKL_NOVA || skill == SKL_FROSTFIELD || skill == SKL_THUNDERFIELD
				|| skill == SKL_BLIZZARD || skill == SKL_RUIN)
				return CL_CAST_LONG;
			if (sd.shape == SH_LINE) return CL_CAST_SHOOT;
			if (sd.element == EL_FIRE) return CL_CAST_SHOOT;
			if (sd.element == EL_ICE || sd.element == EL_HOLY) return CL_CAST_RAISE;
			if (sd.element == EL_THUNDER || sd.element == EL_POISON) return CL_CAST_SHOOT;
			if (sd.element == EL_DARK) return CL_TAUNT;
			if (sd.element == EL_WIND || sd.element == EL_EARTH) return CL_CAST_LONG;
			if (sd.shape == SH_LINE) return CL_CAST_SHOOT;
			if (sd.shape == SH_FAN || sd.power >= 140) return CL_CAST_LONG;
		}
	}
	if (kind == SK_HEAL || kind == SK_BUFF) return CL_CAST_RAISE;
	return CL_CAST_SHOOT;
}

static M4 LocoXform(const Actor& a, float time)
{
	BOOL moving = a.clip == CL_WALK || a.clip == CL_RUN;
	float clk = moving ? a.t : time * .35f;
	if (!moving) {
		float bob = sinf(time * 2.2f) * (a.hover > 0.f || a.gait == GAIT_FLY ? .08f : .02f);
		return MTrans(0, bob, 0);
	}
	switch (a.gait) {
	case GAIT_TROT: {
		float s = sinf(clk * 14.f);
		return MMul(MRotX(s * .22f), MTrans(0, fabsf(s) * .16f, 0));
	}
	case GAIT_BOUNCE: {
		float s = sinf(clk * 7.f);
		float ysc = 1.f + (s > 0.f ? s * .2f : s * .34f);
		float xz = 1.f / sqrtf(max(.25f, ysc));
		return MMul(MScale(xz, ysc, xz), MTrans(0, max(0.f, s) * .34f, 0));
	}
	case GAIT_FLY: {
		float s = sinf(clk * 12.f);
		return MMul(MRotX(s * .16f), MTrans(0, s * .1f, 0));
	}
	case GAIT_SCUTTLE: {
		float s = sinf(clk * 18.f);
		return MMul(MRotZ(s * .1f), MTrans(s * .05f, fabsf(s) * .06f, 0));
	}
	case GAIT_SLITHER: {
		float s = sinf(clk * 8.f);
		return MMul(MRotY(s * .28f), MTrans(s * .14f, fabsf(cosf(clk * 8.f)) * .04f, 0));
	}
	case GAIT_WADDLE: {
		float s = sinf(clk * 10.f);
		return MMul(MRotZ(s * .18f), MTrans(0, fabsf(s) * .1f, 0));
	}
	case GAIT_STOMP: {
		float s = sinf(clk * 6.f);
		float step = max(0.f, s);
		return MMul(MRotX(step * .14f), MTrans(0, step * .12f, 0));
	}
	case GAIT_FISH: {
		float s = sinf(clk * 11.f);
		return MMul(MRotY(s * .24f), MTrans(s * .07f, sinf(clk * 5.f) * .05f, 0));
	}
	default: {
		float s = sinf(clk * 10.f);
		return MMul(MRotZ(s * .03f), MTrans(0, fabsf(s) * .03f, 0));
	}
	}
}

static BOOL NameHas(const char* n, const char* k) { return n && k && strstr(n, k) != NULL; }

static M4 MBasis(V3 x, V3 y, V3 z, V3 t)
{
	M4 r = MIdent();
	r.m[0] = x.x; r.m[1] = x.y; r.m[2] = x.z;
	r.m[4] = y.x; r.m[5] = y.y; r.m[6] = y.z;
	r.m[8] = z.x; r.m[9] = z.y; r.m[10] = z.z;
	r.m[12] = t.x; r.m[13] = t.y; r.m[14] = t.z;
	return r;
}

static void MakeBasis(V3 y, V3 z, V3& x, V3& oy, V3& oz)
{
	oy = Norm(y);
	oz = Norm(z);
	x = Norm(Cross(oy, oz));
	if (Len(x) < 1e-4f) x = Norm(Cross(oy, v3(1, 0, 0)));
	oz = Norm(Cross(x, oy));
}

// 装備を関節ローカルではなく、顔・上・手のひら基準で置く。
static M4 FitWorld(const M4& g, V3 y, V3 z, V3 at, float sx, float sy, float sz)
{
	V3 x, oy, oz;
	MakeBasis(y, z, x, oy, oz);
	return MMul(MScale(sx, sy, sz), MMul(MBasis(x, oy, oz, at), MInverse(g)));
}

static M4 HumanGearFit(const Pose& pose, int joint, const char* name, const char* jointName, const M4& bindG, const M4* armorD = NULL, BOOL bowMesh = FALSE, const V3* gripLocal = NULL, BOOL neo = FALSE, const V3* axisLocal = NULL)
{
	if (joint < 0 || joint >= pose.nJ) return MScale(0.4f, 0.4f, 0.4f);
	const M4& g = pose.global[joint];
	V3 pos = v3(g.m[12], g.m[13], g.m[14]);
	V3 up = v3(0, 1, 0);
	V3 face = v3(0, 0, -1);
	V3 back = v3(0, 0, 1);
	BOOL hat = NameHas(name, "Hat") || NameHas(name, "Helmet");
	BOOL crown = NameHas(name, "Crown") || (!name && (NameHas(jointName, "Head") || NameHas(jointName, "head")));
	BOOL cape = NameHas(name, "Cape");
	BOOL armor = NameHas(name, "Armor") || NameHas(name, "Armour");
	BOOL shield = NameHas(name, "Shield");
	BOOL book = NameHas(name, "Book") || NameHas(name, "book");
	BOOL head = NameHas(jointName, "Head") || NameHas(jointName, "head");
	BOOL chest = NameHas(jointName, "Chest") || NameHas(jointName, "chest");
	BOOL hand = NameHas(jointName, "Hand") || NameHas(jointName, "hand");
	if (hat || crown || (head && !hand)) {
		float sc = hat ? 0.20f : 0.30f;
		float lift = hat ? 0.10f : 0.08f;
		// 新しい頭は小さく、王冠の底が関節より 19cm 上に作ってある。頭頂は関節の約 20cm 上。
		if (neo) { sc = hat ? 0.10f : 0.18f; lift = hat ? 0.02f : 0.f; }
		M4 place = FitWorld(g, up, back, pos + up * lift, sc, sc, sc);
		if (neo && crown && !hat) return MMul(MRotX(-1.5707963f), place);
		return place;
	}
	// バインド姿勢のモデル空間へ置いてから、関節の動きだけ乗せる。
	auto onBind = [&](const M4& modelSpace) { return MMul(modelSpace, MInverse(bindG)); };
	if (cape) {
		// 読込が Z を反転する。マントは幅 ±0.49、上端 y=0.26、布は z=0.04〜0.39（+Z＝背中）。
		// 回すと腹の前に出る。肩幅へ縮め、上端を首、体の直後へ。
		const float s = 0.50f;
		M4 D = MMul(MScale(s, s, s), MTrans(0.f, 1.09f, 0.07f));
		return onBind(D);
	}
	if (armor || (chest && !hand)) {
		// 鎧は立った向きのまま（胸が -Z、首穴が +Y、腕穴が ±X）。体の骨から胴の箱を作って収める。
		if (armorD) return onBind(*armorD);
		M4 D = MMul(MScale(0.20f, 0.36f, 0.36f), MTrans(0.f, 1.10f, -0.05f));
		return onBind(D);
	}
	V3 out = v3(bindG.m[12], 0, bindG.m[14]);
	if (Len(out) < 1e-4f) out = v3(bindG.m[12] >= 0.f ? 1.f : -1.f, 0, 0);
	out = Norm(out);
	V3 along = Norm(v3(g.m[4], g.m[5], g.m[6]));   // 手首から指先
	V3 dorsal = Norm(v3(g.m[8], g.m[9], g.m[10])); // +Z は手の甲
	// 甲の上ではなく、曲がった指の中（掌側）に柄を通す。拳の大きさは体型で違うので中指の関節から取る。
	V3 grip = gripLocal ? MXformPt(g, *gripLocal) - dorsal * 0.01f : pos + along * 0.135f - dorsal * 0.045f;
	V3 palm = pos + along * 0.07f;
	// 静止姿勢での向きを手の骨に乗せて運ぶ。振りかぶれば刃も手首と一緒に回る。
	const V3 bx = Norm(v3(bindG.m[0], bindG.m[1], bindG.m[2])), by = Norm(v3(bindG.m[4], bindG.m[5], bindG.m[6])), bz = Norm(v3(bindG.m[8], bindG.m[9], bindG.m[10]));
	const V3 cx = Norm(v3(g.m[0], g.m[1], g.m[2])), cy = along, cz = dorsal;
	auto carry = [&](V3 w) { return cx * Dot(bx, w) + cy * Dot(by, w) + cz * Dot(bz, w); };
	if (shield) return FitWorld(g, carry(up), carry(back), palm + carry(out) * 0.05f, 0.28f, 0.28f, 0.28f);
	if (book) {
		if (neo) {
			// 底が原点。指の方向へ背を立て、厚みは掌側。向きは静止の手で決め、振りは関節が運ぶ。
			// 今の手の軸で毎フレーム向け直すと、待機で本が腰の横へ寝て板になる。
			const float sc = 0.15f;
			V3 bpos = v3(bindG.m[12], bindG.m[13], bindG.m[14]);
			V3 balong = Norm(v3(bindG.m[4], bindG.m[5], bindG.m[6]));
			V3 bdorsal = Norm(v3(bindG.m[8], bindG.m[9], bindG.m[10]));
			V3 hold = gripLocal ? MXformPt(bindG, *gripLocal) - bdorsal * 0.012f : bpos + balong * 0.02f - bdorsal * 0.012f;
			return FitWorld(bindG, balong, bdorsal * -1.f, hold, sc * 0.75f, sc, sc * 0.42f);
		}
		return FitWorld(g, carry(up), carry(face), palm, 0.40f, 0.40f, 0.40f);
	}
	if (neo && NameHas(name, "Wand")) {
		V3 bpos = v3(bindG.m[12], bindG.m[13], bindG.m[14]);
		V3 balong = Norm(v3(bindG.m[4], bindG.m[5], bindG.m[6]));
		V3 bdorsal = Norm(v3(bindG.m[8], bindG.m[9], bindG.m[10]));
		if (axisLocal && Len(*axisLocal) > 1e-4f) balong = Norm(MXformDir(bindG, *axisLocal));
		V3 hold = gripLocal ? MXformPt(bindG, *gripLocal) : bpos + balong * 0.04f - bdorsal * 0.015f;
		return FitWorld(bindG, balong, up, hold, 0.22f, 0.22f, 0.22f);
	}
	if (bowMesh) {
		// 弓は握りの線（拳の指の付け根の並び）に沿って立て、弦（メッシュ +X）を射手側へ。握りは弓の中央。
		V3 y = Norm(carry(face)), x = Norm(carry(up));
		return FitWorld(g, y, Cross(x, y), grip - y * 0.09f, 0.36f, 0.36f, 0.36f);
	}
	if (NameHas(name, "Crossbow")) {
		// 弩は銃床を前腕に沿わせる。拳のメッシュを貫く軸があれば、それに乗せる。
		if (axisLocal && Len(*axisLocal) > 1e-4f)
			return FitWorld(g, Norm(MXformDir(g, *axisLocal)), dorsal, grip, 0.36f, 0.36f, 0.36f);
		V3 down = Norm(by - face * Dot(by, face));
		return FitWorld(g, carry(down), carry(face), grip, 0.36f, 0.36f, 0.36f);
	}
	// 柄は拳の中を、肘から指先へ抜ける。骨の中指平均はメッシュの拳から外れる。
	if (axisLocal && Len(*axisLocal) > 1e-4f)
		return FitWorld(g, Norm(MXformDir(g, *axisLocal)), dorsal, grip, 0.36f, 0.36f, 0.36f);
	return FitWorld(g, Norm(carry(Norm(face + v3(0, -0.6f, 0)))), carry(up), grip, 0.36f, 0.36f, 0.36f);
}

static M4 WingTear(const M4& local, int side, float tear)
{
	if (tear <= 0.001f) return local;
	float s = side == 0 ? 1.f : -1.f;
	M4 off = MMul(MRotX(tear * 1.25f), MMul(MRotZ(s * tear * -0.85f), MTrans(s * tear * 0.48f, -tear * tear * 1.45f, tear * 0.22f)));
	return MMul(local, off);
}

// 翼の根は胸ボーンの直後。服の背面を使うが、裾やマントで骨から 16cm 以上離れた点には付けない。
static M4 CachedBind(const Model& m, int j);

static void WingMount(Renderer& r, const Actor& a, const Model& m, int cj, BOOL human, float& y, float& z, float& x, float& yaw)
{
	y = human ? 1.32f : 1.12f;
	z = human ? 0.10f : 0.32f;
	x = human ? 0.10f : 0.18f;
	yaw = human ? -0.40f : -0.55f;
	if (!human || cj < 0 || cj >= m.nJ) return;
	M4 bind = CachedBind(m, cj);
	float by = bind.m[13], bz = bind.m[14];
	if (by > 0.90f && by < 1.60f) y = by;
	int ava = a.avatar;
	if (ava <= 0) {
		const BOOL mal = strncmp(m.name, "HumM", 4) == 0 || !strcmp(m.name, "HumAdventurer") || !strcmp(m.name, "HumKing");
		const BOOL fem = strncmp(m.name, "HumF", 4) == 0 || !strcmp(m.name, "HumMedieval") || !strcmp(m.name, "HumWitch");
		if (mal) ava = 9;
		else if (fem) ava = 12;
	}
	float back = ava > 0 ? r.AvatarClothBack(a.model, ava, y) : -1e9f;
	if (back < -10.f && ava > 0) back = r.AvatarClothBack(a.model, ava, y - 0.08f);
	float zc = (back > -10.f) ? back - 0.02f : bz + 0.05f;
	if (zc > bz + 0.16f) zc = bz + 0.10f;
	if (zc < bz + 0.01f) zc = bz + 0.05f;
	z = zc;
}

static void DrawActorWings(Renderer& r, const Library& lib, Actor& a, const M4& world, const DrawParams& dp, float time, BOOL human)
{
	if (!a.wings || !a.poseValid) return;
	float tear = a.wingTear;
	if (tear < 0.f) tear = 0.f;
	if (tear > 1.f) tear = 1.f;
	if (tear >= 0.97f && a.wingHop <= 0.f) return;
	if (a.model < 0 || a.model >= (int)r.models.size()) return;
	const Model& m = r.models[a.model];
	int cj = m.chestJ;
	if (cj < 0 || cj >= m.nJ || cj >= a.pose.nJ) return;
	int dr = a.wings == 2 ? 1 : 0;
	float flapSp = a.flap > 0.5f ? 11.f : (a.hover > 0.f ? 5.2f : 2.2f);
	float ph = (a.wingGrade > 0) ? sinf(a.wingPh) : sinf(time * flapSp);
	float amp = a.flap > 0.5f ? 0.82f : (dr ? 0.38f : 0.52f);
	float tuck = a.underRoof * 0.72f > a.crouch ? a.underRoof * 0.72f : a.crouch;
	if (tuck > 1.f) tuck = 1.f;
	amp *= (1.f - 0.78f * tuck);
	float flap = (ph >= 0.f ? ph : ph * 0.35f) * amp;
	float y, z, x, yaw;
	WingMount(r, a, m, cj, human, y, z, x, yaw);
	float rest = (human ? 0.20f : 0.35f) - 0.32f * tuck;
	yaw += 0.28f * tuck;
	for (int side = 0; side < 2; side++) {
		float s = side == 0 ? 1.f : -1.f;
		M4 fl = MRotZ(s * flap);
		M4 base = MMul(MMul(MRotY(s * yaw), MRotZ(s * rest)), MTrans(s * x, y, z));
		M4 ex = MMul(MMul(fl, base), m.invBind[cj]);
		M4 l = MMul(ex, a.pose.global[cj]);
		DrawParams dw = dp;
		dw.hue = 0;
		dw.twoSided = 1;
		dw.noTess = 1;
		dw.mode = 0.f;
		dw.sway = 0.f;
		if (a.wingGrade == 1) { dw.tint = RGBA8(255, 228, 170, 255); dw.hue = 0.08f; }
		else if (a.wingGrade == 2) { dw.tint = RGBA8(255, 248, 220, 255); dw.hue = 0.16f; dw.emissive += 0.12f; }
		else if (a.wingGrade >= 3) { dw.tint = RGBA8(255, 198, 228, 255); dw.hue = 0.58f; dw.emissive += 0.28f; }
		// 0 番は羽根が -X へ伸びる右翼。side 0 は +X の肩なので、同じ側へ伸びる翼を付ける。
		r.DrawStatic(lib.wing[dr][1 - side], MMul(WingTear(l, side, tear), world), dw);
	}
}

BOOL WingSpanPoint(Renderer& r, const Actor& a, const M4& world, int side, float along, V3& pos, V3& outDir, float phase)
{
	if (!a.wings || !a.poseValid || !a.modelPtr) return FALSE;
	if (side < 0 || side > 1) return FALSE;
	const Model& m = *(const Model*)a.modelPtr;
	int cj = m.chestJ;
	if (cj < 0 || cj >= m.nJ || cj >= a.pose.nJ) return FALSE;
	int dr = a.wings == 2 ? 1 : 0;
	float use = phase > 1e8f ? a.wingPh : phase;
	BOOL human = a.proc == 3 && strncmp(m.name, "Hum", 3) == 0;
	float ph = (a.wingGrade > 0) ? sinf(use) : 0.f;
	float amp = a.flap > 0.5f ? 0.82f : (dr ? 0.38f : 0.52f);
	float tuck = a.underRoof * 0.72f > a.crouch ? a.underRoof * 0.72f : a.crouch;
	if (tuck > 1.f) tuck = 1.f;
	amp *= (1.f - 0.78f * tuck);
	float flap = (ph >= 0.f ? ph : ph * 0.35f) * amp;
	float y, z, x, yaw;
	WingMount(r, a, m, cj, human, y, z, x, yaw);
	float rest = (human ? 0.20f : 0.35f) - 0.32f * tuck;
	yaw += 0.28f * tuck;
	float sgn = side == 0 ? 1.f : -1.f;
	M4 fl = MRotZ(sgn * flap);
	M4 base = MMul(MMul(MRotY(sgn * yaw), MRotZ(sgn * rest)), MTrans(sgn * x, y, z));
	M4 ex = MMul(MMul(fl, base), m.invBind[cj]);
	M4 l = MMul(ex, a.pose.global[cj]);
	M4 wm = MMul(l, world);
	if (along < 0.f) along = 0.f;
	if (along > 1.f) along = 1.f;
	float span = 0.42f + along * (dr ? 0.95f : 1.28f);
	V3 local = side == 0 ? v3(span, 0.05f, 0.04f) : v3(-span, 0.05f, 0.04f);
	V3 root = side == 0 ? v3(0.12f, 0.02f, 0.02f) : v3(-0.12f, 0.02f, 0.02f);
	pos = MXformPt(wm, local);
	outDir = pos - MXformPt(wm, root);
	float ln = Len(outDir);
	if (ln < 1e-4f) return FALSE;
	outDir = outDir * (1.f / ln);
	return TRUE;
}

BOOL WingSweepDir(Renderer& r, const Actor& a, const M4& world, int side, float along, V3& pos, V3& outDir, V3& sweep)
{
	if (!WingSpanPoint(r, a, world, side, along, pos, outDir, a.wingPh)) return FALSE;
	const float back = 0.16f;
	V3 prev, prevOut;
	if (!WingSpanPoint(r, a, world, side, along, prev, prevOut, a.wingPh - back)) {
		sweep = v3(0.f, -1.4f, 0.f);
		return TRUE;
	}
	float sp = a.flap > 0.5f ? 11.f : (a.hover > 0.f ? 5.2f : 2.2f);
	sweep = (pos - prev) * (sp / back);
	return TRUE;
}

static M4 CachedBind(const Model& m, int j)
{
	struct Slot { const Model* m; M4 inv[MAXJ]; int nJ; };
	static Slot tab[64];
	static int n = 0;
	if (j < 0) j = 0;
	if (j >= MAXJ) j = MAXJ - 1;
	for (int i = 0; i < n; i++) if (tab[i].m == &m) return tab[i].inv[j];
	if (n >= 64) n = 63;
	Slot& s = tab[n++];
	s.m = &m;
	s.nJ = m.nJ < MAXJ ? m.nJ : MAXJ;
	for (int k = 0; k < s.nJ; k++) s.inv[k] = MInverse(m.invBind[k]);
	for (int k = s.nJ; k < MAXJ; k++) s.inv[k] = MIdent();
	return s.inv[j];
}

void PortraitVisFill(const Renderer& r, const Actor& a, float time, DrawParams& d)
{
	BOOL hum = a.model >= 0 && a.model < (int)r.models.size() && strncmp(r.models[a.model].name, "Hum", 3) == 0;
	if (!hum) return;
	d.face = a.face;
	d.clothHue = a.hue;
	float blinkSeed = a.blinkSeed;
	if (blinkSeed <= 0.f && a.poseHold == 0) blinkSeed = 0.31f + a.idleSeed;
	d.blink = HumanBlink(time, blinkSeed);
	if (a.recoil > 0.08f) d.blink = max(d.blink, Clampf(a.recoil * 1.45f, 0.f, 0.94f));
	float mouth = 0.f, brow = 0.f, squint = 0.f;
	int c = a.clip;
	BOOL cast = c == CL_CAST_SHOOT || c == CL_CAST_RAISE || c == CL_CAST_LONG || c == CL_THROW || c == CL_USE;
	BOOL bow = c == CL_1H_SHOOT || c == CL_2H_SHOOT;
	BOOL melee = c == CL_1H_CHOP || c == CL_1H_SLICE || c == CL_1H_STAB || c == CL_2H_CHOP || c == CL_2H_SPIN || c == CL_PUNCH;
	BOOL heal = c == CL_CAST_RAISE;
	if (a.skillPose >= 0) {
		const SkillDef& sd = SkillInfo(a.skillPose);
		if (sd.kind == SK_HEAL) heal = TRUE;
		if (sd.kind == SK_MAGIC || sd.kind == SK_BUFF) cast = TRUE;
	}
	if (c == CL_DEATH || a.poseHold == 2) {
		d.blink = max(d.blink, 0.96f);
		mouth = 0.42f; brow = -0.25f;
	} else if (a.poseHold == 3) {
		d.blink = max(d.blink, 0.92f);
	} else if (c == CL_HIT_A || c == CL_HIT_B) {
		d.blink = max(d.blink, 0.55f);
		squint = 0.8f; mouth = -0.2f; brow = -0.75f;
	} else if (c == CL_STUN || c == CL_CONFUSE) {
		squint = 0.4f; mouth = 0.28f; brow = 0.1f;
	} else if (c == CL_TAUNT || c == CL_CHEER) {
		mouth = 0.5f + 0.28f * sinf(a.t * 7.5f);
		brow = 0.42f;
	} else if (bow) {
		squint = 0.78f; brow = -0.62f; mouth = -0.18f;
	} else if (cast) {
		float talk = 0.5f + 0.5f * sinf(time * 10.5f + a.idleSeed * 5.f);
		float word = 0.5f + 0.5f * sinf(time * 6.2f + 1.3f);
		mouth = 0.12f + talk * word * (heal ? 0.42f : 0.62f);
		squint = heal ? 0.12f : (c == CL_CAST_SHOOT ? 0.48f : 0.28f);
		brow = heal ? 0.38f : (c == CL_CAST_LONG ? 0.22f : -0.08f);
	} else if (melee) {
		float swing = sinf(a.t * 7.f);
		mouth = swing > 0.15f ? 0.5f : -0.06f;
		brow = -0.7f; squint = 0.3f;
	} else if (c == CL_BLOCK) {
		brow = -0.45f; squint = 0.4f; mouth = -0.12f;
	} else if (c == CL_DODGE || c == CL_JUMP || a.wingHop > 0.05f) {
		brow = 0.18f; mouth = 0.22f; squint = 0.12f;
	} else if (c == CL_WALK || c == CL_RUN) {
		brow = -0.12f; squint = 0.1f;
		mouth = 0.05f * sinf(time * 2.2f + a.idleSeed);
	} else {
		mouth = 0.035f * sinf(time * 1.6f + a.idleSeed * 3.f);
		if (c == CL_IDLE_LOOK || c == CL_IDLE_GLANCE_L || c == CL_IDLE_GLANCE_R) brow = 0.22f;
	}
	d.mouth = mouth; d.brow = brow; d.squint = squint;
	d.sex = a.female ? 2 : 1;
	const Model* humM = &r.models[a.model];
	BOOL digitBody = (strncmp(humM->name, "HumF", 4) == 0 || strncmp(humM->name, "HumM", 4) == 0) && humM->name[4] >= '0' && humM->name[4] <= '9';
	d.skinTone = 0;
	if (digitBody) {
		int ix = humM->name[4] - '0';
		if (ix >= 0 && ix < MODEL_ETH_N) d.skinTone = ix + 1;
	} else if (!strcmp(humM->name, "HumAdventurer") || !strcmp(humM->name, "HumKing")) d.skinTone = 4;
	else if (!strcmp(humM->name, "HumMedieval")) d.skinTone = 5;
	else if (!strcmp(humM->name, "HumWitch")) d.skinTone = 6;
	d.hideMeshHair = a.hair > 0 ? 1 : 0;
	int avaId = a.avatar;
	if (avaId <= 0) {
		const BOOL mal = strncmp(humM->name, "HumM", 4) == 0 || !strcmp(humM->name, "HumAdventurer") || !strcmp(humM->name, "HumKing");
		const BOOL fem = strncmp(humM->name, "HumF", 4) == 0 || !strcmp(humM->name, "HumMedieval") || !strcmp(humM->name, "HumWitch");
		if (mal) avaId = 9;
		else if (fem) avaId = 12;
	}
	d.clothTint = avaId > 0 ? a.avaTint : 0;
}

BOOL ActorDraw(Renderer& r, const Library& lib, Actor& a, const M4& world, const DrawParams& dpIn, float time)
{
	if (a.model < 0) return FALSE;
	DrawParams dp = dpIn;
	{
		// 個体ごとの安定した濡れ乱数シード（idleSeed は待機アニメ更新で書き換わるためアドレス由来の固定値を使う）
		const float stableWetSeed = 1.0f + fmodf((float)(((uintptr_t)&a >> 4) & 0xFFFFu) * 0.0317f, 7.0f);
		if (!r.InPortrait()) {
			unsigned curF = r.CurFrame();
			if (curF == 0) curF = 1;
			if (a.wetFrame != curF) {
				bool firstWet = (a.wetFrame == 0);
				float dt = firstWet ? (1.f / 60.f) : (time - a.wetLastT);
				if (dt < 0.f) dt = 1.f / 60.f;
				else if (dt > 1.8f) dt = 1.8f;
				a.wetFrame = curF;
				a.wetLastT = time;
				int wx = r.CurWeather();
				int theme = r.CurTheme();
				int hour = r.CurHour();
				const TacClimate& clim = TacClimateRead();
				float solar = clim.live ? clim.solar : TacHourSolar(hour);
				float tempC = clim.live ? clim.tempC : (20.f + (wx == WX_HEAT ? 12.f : (wx == WX_SNOW ? -22.f : (wx == WX_HAIL ? -10.f : 0.f))) - (1.f - solar) * 8.f);
				float humid = clim.live ? clim.humid : ((wx == WX_RAIN || wx == WX_STORM || wx == WX_FOG) ? 0.94f : 0.45f);
				float windSpd = clim.live ? clim.speed : ((wx == WX_STORM || wx == WX_SAND) ? 13.5f : ((wx == WX_RAIN) ? 7.2f : 3.4f));
				// 晴れ(WX_CLEAR)では一切雨粒を受けない。雨(WX_RAIN)でしっかり濡れ、豪雨/雷雨(WX_STORM)で一気にずぶ濡れへ進行
				float rainRate = (wx == WX_STORM) ? 2.35f : ((wx == WX_RAIN) ? 1.42f : ((wx == WX_HAIL) ? 0.42f : 0.f));
				float shelter = 1.f - Clampf(a.underRoof, 0.f, 1.f) * 0.82f;
				float exert = 0.f;
				if (a.clip == CL_RUN) exert += 0.36f;
				else if (a.clip == CL_WALK) exert += 0.16f;
				if (a.flap > 0.45f) exert += 0.24f;
				if (a.skillPose >= 0 || (a.clip >= CL_1H_CHOP && a.clip <= CL_CAST_LONG)) exert += 0.30f;
				float moveBoost = 1.f + exert;
				float flux = rainRate * shelter * moveBoost;

				// 1) 雨・豪雨の「濡れ濡れ」浸潤 ⇔ 晴天・日差し・風・体温による上から下への段階的乾燥シミュレーション
				float sunHeat = Clampf((wx == WX_CLEAR ? 0.48f : (wx == WX_HEAT ? 0.96f : 0.12f)) * solar + Clampf((tempC - 14.f) / 24.f, -0.08f, 0.65f), 0.f, 1.30f);
				float windAir = (0.78f + Clampf(windSpd / 13.f, 0.f, 0.68f)) * moveBoost * (1.16f - 0.52f * humid);
				float evapRate = Clampf((0.048f + 0.078f * sunHeat) * windAir, 0.020f, 0.28f);
				if (flux > 0.02f) {
					if (firstWet && a.wetHit < 0.38f && a.wetSoak < 0.10f) {
						a.wetHit = (wx == WX_STORM) ? 0.62f : 0.42f;
						a.wetSoak = (wx == WX_STORM) ? 0.22f : 0.12f;
					}
					float hitGoal = Clampf(wx == WX_STORM ? 1.f : flux * 0.92f, 0.f, 1.f);
					a.wetHit += (hitGoal - a.wetHit) * (1.f - expf(-dt * (1.85f + flux * 1.05f)));
					float soakGain = flux * (0.24f + 0.30f * a.wetHit);
					a.wetSoak += (1.f - a.wetSoak) * (1.f - expf(-dt * soakGain));
					a.dryTop *= expf(-dt * (2.8f + flux * 1.6f));
				} else {
					// 晴れ・雨上がり：直撃水飛沫は即座に収まり、頭・肩・日向から下へ向かって乾いていく（dryTop: 0→1）
					a.wetHit *= expf(-dt * (1.75f + evapRate * 7.2f));
					if (a.wetSoak > 0.008f || a.wetHem > 0.008f)
						a.dryTop = Clampf(a.dryTop + (1.f - a.dryTop) * (1.f - expf(-dt * evapRate * 2.55f)), 0.f, 1.f);
					else
						a.dryTop *= expf(-dt * 2.4f);
					a.wetSoak = max(0.f, a.wetSoak - dt * evapRate * (0.40f + 0.72f * a.wetSoak));
				}
				float drainIn = max(0.f, a.wetSoak - 0.04f) * (0.36f + 0.26f * flux);
				float dripLoss = (flux > 0.02f)
					? (0.022f * a.wetHem)
					: ((0.040f + evapRate * 0.62f) * (0.28f + 0.72f * a.wetHem));
				a.wetHem = Clampf(a.wetHem + (drainIn * (1.f - a.wetHem * 0.78f) - dripLoss) * dt, 0.f, 1.f);

				// 2) 雪・雹の積雪付着と、晴天・暖気・雨への移行時の「雪解け → 濡れ」相変化シミュレーション
				float snowIn = (wx == WX_SNOW) ? 1.0f : ((wx == WX_HAIL) ? 0.56f : 0.f);
				if (snowIn > 0.01f) {
					if (firstWet && a.climSnow < 0.08f) a.climSnow = 0.08f * snowIn;
					float snowGoal = Clampf(snowIn * shelter * (1.06f - exert * 0.26f), 0.f, 1.f);
					a.climSnow += (snowGoal - a.climSnow) * (1.f - expf(-dt * (0.20f + snowIn * 0.14f)));
				} else if (a.climSnow > 0.001f) {
					float meltSpd = 0.068f + max(0.f, tempC) * 0.012f + solar * 0.088f + flux * 0.55f + exert * 0.08f;
					float melted = min(a.climSnow, a.climSnow * (1.f - expf(-dt * meltSpd)) + dt * 0.016f * meltSpd);
					a.climSnow = max(0.f, a.climSnow - melted);
					a.wetSoak = Clampf(a.wetSoak + melted * 0.68f, 0.f, 1.f);
					a.wetHem = Clampf(a.wetHem + melted * 0.42f, 0.f, 1.f);
				}

				// 3) 寒冷反応（頬・鼻先・耳・肩・指先・膝が寒さで赤らむ＋濡れ風冷え＋白い吐息）
				float coldEnv = (wx == WX_SNOW) ? 0.92f : ((wx == WX_HAIL) ? 0.76f : 0.f);
				if (theme == TH_SNOW) coldEnv = max(coldEnv, 0.82f);
				else if (theme == TH_ORBIT) coldEnv = max(coldEnv, 0.88f);
				coldEnv = max(coldEnv, Clampf((9.f - tempC) / 18.f, 0.f, 1.f));
				coldEnv = Clampf(coldEnv + a.wetSoak * 0.34f * Clampf((17.f - tempC) / 16.f, 0.f, 1.f) * (1.f + windSpd * 0.035f) - exert * 0.12f, 0.f, 1.f);
				if (firstWet && coldEnv > 0.25f && a.climChill < 0.18f) a.climChill = coldEnv * 0.35f;
				float chillRate = (coldEnv > a.climChill) ? (0.22f + coldEnv * 0.16f) : (0.14f + max(0.f, tempC - 12.f) * 0.012f + solar * 0.08f);
				a.climChill += (coldEnv - a.climChill) * (1.f - expf(-dt * chillRate));

				// 4) 猛暑・火照り・発汗反応（上気した紅潮＋汗の艶・玉の汗＋衣装の汗じみ、雨や涼風でクールダウン）
				float heatEnv = (wx == WX_HEAT) ? 0.96f : 0.f;
				if (theme == TH_VOLCANO) heatEnv = max(heatEnv, 0.86f);
				else if (theme == TH_DESERT) heatEnv = max(heatEnv, 0.28f + 0.58f * solar);
				else if (theme == TH_CANYON) heatEnv = max(heatEnv, 0.20f + 0.48f * solar);
				heatEnv = max(heatEnv, Clampf((tempC - 25.f) / 16.f, 0.f, 1.f));
				heatEnv = Clampf(heatEnv + exert * 0.45f * Clampf((tempC - 14.f) / 18.f, 0.f, 1.f) - flux * 0.68f - coldEnv * 0.75f, 0.f, 1.f);
				if (firstWet && heatEnv > 0.25f && a.climHeat < 0.18f) a.climHeat = heatEnv * 0.35f;
				float heatRate = (heatEnv > a.climHeat) ? (0.20f + heatEnv * 0.16f + exert * 0.15f) : (0.15f + flux * 0.45f + windSpd * 0.012f);
				a.climHeat += (heatEnv - a.climHeat) * (1.f - expf(-dt * heatRate));

				// 5) 降灰の煤・黒ずみ付着 ＆ 砂嵐の黄土砂塵付着（風や移動で払われ、雨が降ると泥水筋となって洗い流される）
				float ashIn = (wx == WX_ASH) ? 1.0f : ((theme == TH_VOLCANO && wx != WX_RAIN && wx != WX_STORM) ? 0.30f : 0.f);
				float sandIn = (wx == WX_SAND) ? 1.0f : (((theme == TH_DESERT || theme == TH_CANYON) && windSpd > 8.5f && wx != WX_RAIN && wx != WX_STORM) ? 0.26f : 0.f);
				float washSpd = flux * 0.48f;
				float brushSpd = 0.042f + exert * 0.085f + Clampf(windSpd / 20.f, 0.f, 0.05f);
				if (ashIn > 0.01f && flux <= 0.02f) {
					if (firstWet && a.climAsh < 0.08f) a.climAsh = 0.08f * ashIn;
					a.climAsh += (Clampf(ashIn * shelter, 0.f, 1.f) - a.climAsh) * (1.f - expf(-dt * (0.18f + ashIn * 0.14f)));
				} else {
					a.climAsh = max(0.f, a.climAsh * expf(-dt * (brushSpd + washSpd)) - dt * 0.012f * (1.f + washSpd * 6.f));
				}
				if (sandIn > 0.01f && flux <= 0.02f) {
					if (firstWet && a.climSand < 0.08f) a.climSand = 0.08f * sandIn;
					a.climSand += (Clampf(sandIn * shelter, 0.f, 1.f) - a.climSand) * (1.f - expf(-dt * (0.19f + sandIn * 0.14f)));
				} else {
					a.climSand = max(0.f, a.climSand * expf(-dt * (brushSpd + washSpd)) - dt * 0.012f * (1.f + washSpd * 6.f));
				}
				float mudGoal = (flux > 0.03f) ? Clampf((a.climAsh * 1.15f + a.climSand * 0.85f) * Clampf(flux * 1.25f, 0.f, 1.f), 0.f, 1.f) : 0.f;
				a.mudWash += (mudGoal - a.mudWash) * (1.f - expf(-dt * (mudGoal > a.mudWash ? 2.8f : 1.1f)));

				// 6) 濃霧・水辺の微細朝露・結露
				float mistIn = (wx == WX_FOG) ? 0.92f : ((wx == WX_PETAL) ? 0.22f : (((theme == TH_SWAMP || theme == TH_FALLS) && humid > 0.82f && flux <= 0.02f) ? 0.34f : 0.f));
				float mistRate = (mistIn > a.climMist) ? 0.20f : (0.18f + solar * 0.22f + windSpd * 0.02f + flux * 0.5f);
				a.climMist += (mistIn - a.climMist) * (1.f - expf(-dt * mistRate));

				float surfY = 0.f;
				if (r.CurFlood(surfY)) {
					float footY = world.m[13];
					if (surfY > footY + 0.06f) {
						float sub = Clampf((surfY - footY) / max(a.height, 0.8f), 0.f, 1.f);
						a.wetHem = max(a.wetHem, Clampf(sub * 1.35f, 0.f, 1.f));
						a.wetSoak = max(a.wetSoak, Clampf(sub * 0.96f, 0.f, 1.f));
						a.dryTop *= (1.f - sub * 0.85f);
						a.climAsh *= (1.f - sub * 0.55f);
						a.climSand *= (1.f - sub * 0.55f);
						a.climSnow *= (1.f - sub * 0.75f);
						a.climHeat *= (1.f - sub * 0.45f);
					}
				}
				a.wetHit = Clampf(a.wetHit, 0.f, 1.f);
				a.wetSoak = Clampf(a.wetSoak, 0.f, 1.f);
				a.climChill = Clampf(a.climChill, 0.f, 1.f);
				a.climHeat = Clampf(a.climHeat, 0.f, 1.f);
				a.climAsh = Clampf(a.climAsh, 0.f, 1.f);
				a.climSand = Clampf(a.climSand, 0.f, 1.f);
				a.climSnow = Clampf(a.climSnow, 0.f, 1.f);
				a.climMist = Clampf(a.climMist, 0.f, 1.f);
				a.dryTop = Clampf(a.dryTop, 0.f, 1.f);
				a.mudWash = Clampf(a.mudWash, 0.f, 1.f);
			}
			dp.wetHit = a.wetHit;
			dp.wetSoak = a.wetSoak;
			dp.wetHem = a.wetHem;
			dp.wetSeed = stableWetSeed;
			dp.climChill = a.climChill;
			dp.climHeat = a.climHeat;
			dp.climAsh = a.climAsh;
			dp.climSand = a.climSand;
			dp.climSnow = a.climSnow;
			dp.climMist = a.climMist;
			dp.dryTop = a.dryTop;
			dp.mudWash = a.mudWash;
		} else {
			dp.wetHit = a.wetHit * 0.45f;
			dp.wetSoak = a.wetSoak * 0.65f;
			dp.wetHem = a.wetHem * 0.45f;
			dp.wetSeed = stableWetSeed;
			dp.climChill = a.climChill * 0.80f;
			dp.climHeat = a.climHeat * 0.75f;
			dp.climAsh = a.climAsh * 0.65f;
			dp.climSand = a.climSand * 0.60f;
			dp.climSnow = a.climSnow * 0.70f;
			dp.climMist = a.climMist * 0.65f;
			dp.dryTop = a.dryTop;
			dp.mudWash = a.mudWash * 0.55f;
		}
	}
	if (a.proc == 3) {
		if (!a.poseValid) ActorPose(a, lib, r);
		if (!a.poseValid) return TRUE;
	DrawParams d = dp;
	// 戦闘・カット・拠点。作成プレビューと顔枠は、今の布の見え方のまま。
	if (r.StageWind() && d.sway < 1.f) d.sway = 1.f;
	// 見本は足が地面に付いたままなので、移動の速度は出ない。歩き・走り・飛行の羽根で向かい風を足す。
		d.gait = 0.f;
		if (a.clip == CL_RUN) d.gait = 0.72f;
		else if (a.clip == CL_WALK) d.gait = 0.46f;
		if (a.flap > 0.45f) d.gait = d.gait > 0.3f ? 1.05f : 0.95f;
		BOOL hum = a.model >= 0 && a.model < (int)r.models.size() && strncmp(r.models[a.model].name, "Hum", 3) == 0;
		if (hum) {
			d.outline = 0;
			d.rim = 0.04f;
			// 服の色は染め色の頂点だけ。シェーダの色相回転は肌まで回すので使わない。
			d.hue = 0;
			PortraitVisFill(r, a, time, d);
			// 唇の合わせ目と耳の内側は片面だと抜けて見える。
			d.twoSided = 1;
			d.noTess = 1;
			d.fly = (a.hover > 0.05f && a.legOk) ? 1.f : 0.f;
		}
		float hs = a.htScale > 0.05f ? a.htScale : 1.f;
		d.bodyScale = hs;
		// アバター色は着ている衣装だけ。素体へ渡すと肌まで染まる。
		d.clothTint = 0;
		// 体の頂点は CS が掛ける。武具と髪は同じ倍率をモデル原点から掛ける。
		M4 wGear = world;
		if (hs < 0.999f || hs > 1.001f) wGear = MMul(MScale(hs, hs, hs), world);
		const Model* humM = (hum && a.model >= 0 && a.model < (int)r.models.size()) ? &r.models[a.model] : NULL;
		BOOL digitBody = FALSE;
		if (humM && (strncmp(humM->name, "HumF", 4) == 0 || strncmp(humM->name, "HumM", 4) == 0) && humM->name[4] >= '0' && humM->name[4] <= '9') digitBody = TRUE;
		if (digitBody) {
			int ix = humM->name[4] - '0';
			if (ix >= 0 && ix < MODEL_ETH_N) d.skinTone = ix + 1;
		}
		// 区間行列を持たない素体も、名前で肌色を決めて同じ服を着せる。
		if (humM && !digitBody) {
			if (!strcmp(humM->name, "HumAdventurer") || !strcmp(humM->name, "HumKing")) d.skinTone = 4;
			else if (!strcmp(humM->name, "HumMedieval")) d.skinTone = 5;
			else if (!strcmp(humM->name, "HumWitch")) d.skinTone = 6;
		}
		d.hideMeshHair = (hum && a.hair > 0) ? 1 : 0;
		BOOL ava = FALSE;
		int avaId = a.avatar;
		BOOL bareBase = FALSE;
		if (hum && avaId <= 0) avaId = 1;
		if (hum && avaId > 0) {
			d.clothTint = a.avaTint;
			ava = r.DrawAvatar(a.model, avaId, a.bust, a.pose, world, d, &a);
			if (!ava && avaId != 1 && !r.AvatarHide())
				ava = r.DrawAvatar(a.model, 1, a.bust, a.pose, world, d, &a);
			// 衣装ができるまで体を出さない。裸が一瞬見えるのを避ける。
			if (!ava && r.AvatarHide()) return FALSE;
		}
		if (!ava) {
			d.clothTint = 0;
			if (!hum) d.twoSided = 1;
			r.DrawSkinnedCreature(a.model, a.pose, world, d, &a);
		}
		const int nAtt = (ava && !bareBase) ? a.wepAtt : a.nAtt, nGear = (ava && !bareBase) ? a.wepGear : a.nGear;
		DrawParams da = dp;
		if (r.StageWind()) da.sway = 1.f;
		da.noTess = 1;
		if (hum) da.rim = 0.06f;
		auto bindOf = [&](int j) -> M4 {
			if (humM && j >= 0 && j < humM->nJ) return CachedBind(*humM, j);
			return a.pose.global[j];
		};
		// 握りの中心は拳のメッシュ。中指の関節は指の付け根から先に並び、柄の通る掌の中からは外れる。
		auto gripOf = [&](int j, const char* jn, V3& out, V3& axis) -> BOOL {
			axis = v3(0, 1, 0);
			if (humM && j >= 0 && (j == humM->handR || j == humM->handL)) {
				int bit = j == humM->handR ? 1 : 2;
				if (humM->palmOk & bit) {
					const float* p = j == humM->handR ? humM->palmR : humM->palmL;
					const float* ax = j == humM->handR ? humM->axisR : humM->axisL;
					out = v3(p[0], p[1], p[2]);
					axis = v3(ax[0], ax[1], ax[2]);
					if (Len(axis) < 1e-4f) axis = v3(0, 1, 0);
					return TRUE;
				}
			}
			if (!humM || !jn || j < 0 || j >= humM->nJ || a.rig < 0 || a.rig >= (int)r.rigs.size()) return FALSE;
			const char* dot = strrchr(jn, '.');
			if (!dot || !(NameHas(jn, "Hand") || NameHas(jn, "hand"))) return FALSE;
			const Rig& rg = r.rigs[a.rig];
			V3 s = v3(0, 0, 0);
			int n = 0;
			for (int k = 1; k <= 4; k++) {
				char nm[24];
				sprintf_s(nm, "Middle%d%s", k, dot);
				int mj = rg.Find(nm);
				if (mj < 0 || mj >= humM->nJ) continue;
				M4 b = CachedBind(*humM, mj);
				s = s + v3(b.m[12], b.m[13], b.m[14]);
				n++;
			}
			if (n < 2) return FALSE;
			out = MXformPt(humM->invBind[j], s * (1.f / n));
			return TRUE;
		};
		auto bindPt = [&](const char* nm, V3& out) -> BOOL {
			if (!humM || a.rig < 0 || a.rig >= (int)r.rigs.size()) return FALSE;
			const Rig& rg = r.rigs[a.rig];
			for (int j = 0; j < rg.nJ && j < humM->nJ; j++) if (!strcmp(rg.names[j], nm)) {
				M4 b = CachedBind(*humM, j);
				out = v3(b.m[12], b.m[13], b.m[14]);
				return TRUE;
			}
			return FALSE;
		};
		struct GItem { int kind, idx, twoSided; M4 l; };
		struct GBag { const Actor* a; unsigned frame; GItem it[16]; int n, ready; };
		static GBag gbagTab[128];
		GBag* gbag = NULL;
		int gfree = -1;
		for (int gi = 0; gi < 128; gi++) {
			if (gbagTab[gi].a == &a) { gbag = &gbagTab[gi]; break; }
			if (gfree < 0 && gbagTab[gi].a == NULL) gfree = gi;
		}
		if (!gbag) {
			if (gfree < 0) gfree = (int)(r.m_frame % 128u);
			gbag = &gbagTab[gfree];
			gbag->a = &a;
			gbag->ready = 0;
		}
		BOOL greplay = gbag->ready && gbag->frame == a.poseFrame;
		auto gnote = [&](int kind, int idx, const M4& l, int two) {
			if (gbag->n >= 16) return;
			GItem& it = gbag->it[gbag->n++];
			it.kind = kind; it.idx = idx; it.twoSided = two; it.l = l;
		};
		if (greplay) {
			for (int gi = 0; gi < gbag->n; gi++) {
				DrawParams d = da;
				d.twoSided = gbag->it[gi].twoSided;
				M4 gw = MMul(gbag->it[gi].l, wGear);
				if (gbag->it[gi].kind == 0) r.DrawGear(gbag->it[gi].idx, gw, d);
				else if (gbag->it[gi].idx >= 0 && gbag->it[gi].idx < (int)r.attaches.size())
					r.DrawStatic(r.attaches[gbag->it[gi].idx].mesh, gw, d);
			}
		} else {
			gbag->n = 0;
			gbag->frame = a.poseFrame;
		for (int i = 0; i < nAtt; i++) {
			const char* nm = r.attaches[a.att[i]].name;
			const char* jn = (hum && a.rig >= 0 && a.attJ[i] >= 0 && a.attJ[i] < r.rigs[a.rig].nJ) ? r.rigs[a.rig].names[a.attJ[i]] : NULL;
			if (hum) {
				V3 gl, ax;
				BOOL hasGrip = gripOf(a.attJ[i], jn, gl, ax);
				M4 fit = HumanGearFit(a.pose, a.attJ[i], nm, jn, bindOf(a.attJ[i]), NULL, FALSE, hasGrip ? &gl : NULL, digitBody, hasGrip ? &ax : NULL);
				if (digitBody && nm && NameHas(nm, "Cape")) {
					V3 nk;
					if (bindPt("Neck", nk)) {
						// 布の上端 y=0.26 を首の高さへ。+Z が背中。
						const float s = 0.38f;
						M4 D = MMul(MScale(s, s, s), MTrans(0.f, nk.y - 0.26f * s, nk.z + 0.05f));
						fit = MMul(D, MInverse(bindOf(a.attJ[i])));
					}
				}
				DrawParams dc = da;
				if (NameHas(nm, "Cape")) dc.twoSided = 1;
				r.DrawAttach(r.attaches[a.att[i]], a.pose, a.attJ[i], wGear, dc, &fit);
				if (a.attJ[i] >= 0 && a.attJ[i] < a.pose.nJ)
					gnote(1, a.att[i], MMul(fit, a.pose.global[a.attJ[i]]), dc.twoSided);
			} else {
				r.DrawAttach(r.attaches[a.att[i]], a.pose, a.attJ[i], wGear, da);
				if (a.attJ[i] >= 0 && a.attJ[i] < a.pose.nJ)
					gnote(1, a.att[i], a.pose.global[a.attJ[i]], da.twoSided);
			}
		}
		for (int i = 0; i < nGear; i++) if (a.gearJ[i] >= 0 && a.gearJ[i] < a.pose.nJ) {
			const char* jn = (hum && a.rig >= 0 && a.gearJ[i] < r.rigs[a.rig].nJ) ? r.rigs[a.rig].names[a.gearJ[i]] : NULL;
			if (hum) {
				M4 armorD;
				const M4* pd = NULL;
				V3 nk, ab, ua, ch;
				BOOL neoB = digitBody;
				if (jn && NameHas(jn, "Chest") && bindPt("Neck", nk) && bindPt("Abdomen", ab) && bindPt("UpperArm.R", ua) && bindPt("Chest", ch)) {
					// 襟は首の付け根、裾は腹、肩当ては上腕の外、胸板は胸骨の前。
					// メッシュは胴の柱が高さ 1・中心が原点。幅 1.52・奥行 0.81 の金属鎧を基準に、各鎧の形はそのまま。
					float top = nk.y + 0.025f, bot = ab.y;
					float sy = top - bot;
					float sx = 2.f * (fabsf(ua.x) + 0.13f) / 1.52f;
					float sz = 0.29f / 0.81f;
					if (a.female) {
						// 胸当ては胸の大きさに合わせて前へ張り出す（体の Chest 拡大と同じ段階）。
						static const float kArmZ[BUST_N] = { .92f, .97f, 1.06f, 1.14f, 1.22f, 1.31f, 1.40f, 1.49f };
						static const float kArmX[BUST_N] = { .97f, .99f, 1.02f, 1.04f, 1.06f, 1.08f, 1.10f, 1.12f };
						int b = Clampi(a.bust, 0, BUST_N - 1);
						sz *= kArmZ[b];
						sx *= kArmX[b];
					}
					// 新しい体は胸の厚みが半分ほど。肩の外側と胸の前に浮く分を胴へ戻す。
					if (neoB) {
						sx = 2.f * (fabsf(ua.x) + 0.02f) / 1.52f;
						sz = 0.20f / 0.81f;
						// 胸の骨より 11cm 前だと、鎧の殻が胴を包まず胸の前に立つ。
						armorD = MMul(MScale(sx, sy, sz), MTrans(0.f, (top + bot) * .5f, ch.z - 0.03f));
					} else armorD = MMul(MScale(sx, sy, sz), MTrans(0.f, (top + bot) * .5f, ch.z - 0.05f));
					pd = &armorD;
				}
				V3 gl, ax;
				BOOL hasGrip = gripOf(a.gearJ[i], jn, gl, ax);
				M4 fit = HumanGearFit(a.pose, a.gearJ[i], NULL, jn, bindOf(a.gearJ[i]), pd, r.GearIsBow(a.gearM[i]), hasGrip ? &gl : NULL, neoB, hasGrip ? &ax : NULL);
				M4 gloc = MMul(fit, a.pose.global[a.gearJ[i]]);
				r.DrawGear(a.gearM[i], MMul(gloc, wGear), da);
				gnote(0, a.gearM[i], gloc, da.twoSided);
			} else {
				M4 gloc = a.pose.global[a.gearJ[i]];
				r.DrawGear(a.gearM[i], MMul(gloc, wGear), da);
				gnote(0, a.gearM[i], gloc, da.twoSided);
			}
		}
		gbag->ready = 1;
		}
		const BOOL whiteBase = digitBody && humM && humM->name[4] == '0';
		// 標準(0)は地毛。白人だけでなく、地毛の無いアジア・黒人の頭にも同じ笠を被せる。
		if (hum && humM && humM->headJ >= 0 && (a.hair > 0 || digitBody)) {
			DrawParams dh0 = dp;
			dh0.rim = 0.04f;
			dh0.hue = 0;
			dh0.outline = 0;
			dh0.twoSided = 1;
			dh0.noTess = 1;
			dh0.sway = d.sway;
			dh0.emissive = 0.f;
			{
				int al = (dp.tint >> 24) & 255;
				auto lit = [](int c) { int v = (int)(c / 1.42f); return v < 0 ? 0 : (v > 255 ? 255 : v); };
				int hr = lit((a.hairCol & 255) * (dp.tint & 255) / 255);
				int hg = lit(((a.hairCol >> 8) & 255) * ((dp.tint >> 8) & 255) / 255);
				int hb = lit(((a.hairCol >> 16) & 255) * ((dp.tint >> 16) & 255) / 255);
				dh0.tint = RGBA8(hr, hg, hb, al);
			}
			// 髪型「標準」(0) は髪色の地毛。どの頭も同じ。
			int hairStyle = a.hair > 0 ? Clampi(a.hair, 1, HAIR_STYLES - 1) : 0;
			dh0.cape = 0;
			dh0.girth = a.girth;
			for (int ci = 0; ci < a.nAtt; ci++) {
				int ai = a.att[ci];
				if (ai < 0 || ai >= (int)r.attaches.size()) continue;
				if (NameHas(r.attaches[ai].name, "Cape")) { dh0.cape = 1; break; }
			}
			if (!r.DrawHumanHair(a.model, hairStyle, humM->headJ, a.pose, wGear, dh0, a.avatar, &a) && a.hair > 0 && !digitBody) {
			int style = Clampi(a.hair, 1, HAIR_STYLES - 1);
			int slot = -1;
			for (int s = 0; s < lib.humHairN; s++) if (lib.humHairModel[s] == a.model) { slot = s; break; }
			const GpuMesh* mesh = (slot >= 0) ? &lib.humHair[slot][style] : NULL;
			const Buf<VtxS>* hv = (slot >= 0) ? &lib.humHairV[slot][style] : NULL;
			V3 piv = (slot >= 0) ? lib.humHairPivot[slot][style] : v3(0, 0, 0);
			// 起動時の枠に入らなかった体でも、今のモデルで作り直して同じ経路で描く。
			if (!mesh || !mesh->vb || !hv || hv->empty()) {
				if (g_fbHairModel != a.model) {
					for (int s = 1; s < HAIR_STYLES; s++) { g_fbHairMesh[s].Release(); g_fbHairV[s].clear(); }
					g_fbHairModel = a.model;
				}
				if (!g_fbHairMesh[style].vb || g_fbHairV[style].empty())
					BuildHair(r, *humM, style, g_fbHairMesh[style], 2.2f, &g_fbHairV[style], &g_fbHairP[style]);
				if (g_fbHairMesh[style].vb && !g_fbHairV[style].empty()) {
					mesh = &g_fbHairMesh[style];
					hv = &g_fbHairV[style];
					piv = g_fbHairP[style];
				}
			}
			if (mesh && mesh->vb && hv && !hv->empty()) {
				DrawParams dh = dp;
				dh.rim = 0.04f;
				dh.hue = 0;
				dh.outline = 0;
				dh.twoSided = 1;
				dh.sway = 0.f;
				dh.emissive = 0.f;
				int al = (dp.tint >> 24) & 255;
				auto lit = [](int c) { int v = (int)(c / 1.42f); return v < 0 ? 0 : (v > 255 ? 255 : v); };
				int hr = lit((a.hairCol & 255) * (dp.tint & 255) / 255);
				int hg = lit(((a.hairCol >> 8) & 255) * ((dp.tint >> 8) & 255) / 255);
				int hb = lit(((a.hairCol >> 16) & 255) * ((dp.tint >> 16) & 255) / 255);
				dh.tint = RGBA8(hr, hg, hb, al);
				// 差分はモデルの右・上・後ろ。頭ボーンの軸は横を向いているので、姿勢からモデル軸を戻して載せる。
				const M4& H = a.pose.global[humM->headJ];
				const M4& IB = humM->invBind[humM->headJ];
				V3 up = Norm(MXformDir(H, MXformDir(IB, v3(0, 1, 0))));
				V3 back = Norm(MXformDir(H, MXformDir(IB, v3(0, 0, 1))));
				back = Norm(back - up * Dot(back, up));
				V3 right = Norm(Cross(up, back));
				V3 skull = MXformPt(H, piv);
				Buf<VtxS>& buf = g_hairDrawBuf;
				buf.resize(hv->size());
				float y0 = 1e9f, y1 = -1e9f;
				for (size_t k = 0; k < hv->size(); k++) {
					const VtxS& s = (*hv)[k];
					VtxS& d = buf[k];
					d = s;
					V3 o = v3(s.p[0], s.p[1], s.p[2]);
					V3 p = skull + right * o.x + up * o.y + back * o.z;
					V3 n = Norm(right * s.n[0] + up * s.n[1] + back * s.n[2]);
					d.p[0] = p.x; d.p[1] = p.y; d.p[2] = p.z;
					d.n[0] = n.x; d.n[1] = n.y; d.n[2] = n.z;
					d.c = (s.c & 0xFF000000u) | 0x00FFFFFFu;
					if (p.y < y0) y0 = p.y;
					if (p.y > y1) y1 = p.y;
				}
				// 束ごと後ろへずらす。内側の頂点が服の背面より 2cm 外に出るまで、その高さの断面をまとめて動かす。
				if (a.avatar > 0 && y1 > y0 + 0.02f) {
					const int NB = 24;
					float push[24];
					int hit[24];
					for (int i = 0; i < NB; i++) { push[i] = 0.f; hit[i] = 0; }
					float dy = (y1 - y0) / (float)(NB - 1);
					for (size_t k = 0; k < buf.size(); k++) {
						float surf = r.AvatarClothBack(a.model, a.avatar, buf[k].p[1]);
						if (surf < -10.f) continue;
						float need = surf + 0.020f - buf[k].p[2];
						int b = (int)((buf[k].p[1] - y0) / dy + 0.5f);
						if (b < 0) b = 0;
						if (b >= NB) b = NB - 1;
						hit[b] = 1;
						if (need > push[b]) push[b] = need;
					}
					for (int i = 1; i < NB - 1; i++) if (hit[i]) {
						float m = push[i - 1] > push[i + 1] ? push[i - 1] : push[i + 1];
						if (push[i] < m - 0.01f) push[i] = m - 0.01f;
					}
					for (size_t k = 0; k < buf.size(); k++) {
						int b = (int)((buf[k].p[1] - y0) / dy + 0.5f);
						if (b < 0) b = 0;
						if (b >= NB) b = NB - 1;
						buf[k].p[2] += push[b];
					}
				}
				for (size_t k = 0; k < buf.size(); k++) if (buf[k].n[2] > 0.f) {
					buf[k].p[0] += buf[k].n[0] * 0.004f;
					buf[k].p[1] += buf[k].n[1] * 0.004f;
					buf[k].p[2] += buf[k].n[2] * 0.004f;
				}
				r.DrawStaticVerts(*mesh, buf.data(), (UINT)buf.size(), wGear, dh);
			}
			}
		}
		DrawActorWings(r, lib, a, wGear, dp, time, TRUE);
		return TRUE;
	}
	if (a.proc == 2) {
		M4 w = MMul(LocoXform(a, time), world);
	DrawParams d = dp;
	d.tint = dp.tint;
	d.noTess = 1;
	r.DrawCreature(a.model, w, d);
		return TRUE;
	}
	if (a.model < 0 || a.model >= (int)r.models.size()) return TRUE;
	if (!a.poseValid) ActorPose(a, lib, r);
	if (!a.poseValid) return TRUE;
	const Model& m = r.models[a.model];
	M4 drawW = world;
	if ((a.clip == CL_WALK || a.clip == CL_RUN) && (a.rig < 0 || a.rig >= 4 || lib.clipMap[a.rig][a.clip] < 0 || lib.clipMap[a.rig][a.clip] == lib.clipMap[a.rig][CL_IDLE]))
		drawW = MMul(LocoXform(a, time), world);
	DrawParams d = dp;
	d.tint = dp.tint;
	if (a.tint != 0xFFFFFFFF) {
		int rr = ((a.tint & 255) * (dp.tint & 255)) / 255, gg = (((a.tint >> 8) & 255) * ((dp.tint >> 8) & 255)) / 255;
		int bb = (((a.tint >> 16) & 255) * ((dp.tint >> 16) & 255)) / 255;
		d.tint = RGBA8(rr, gg, bb, (dp.tint >> 24) & 255);
	}
	d.hue = dp.hue + a.hue;
	r.DrawSkinned(m, a.pose, drawW, d);
	DrawParams da = d;
	da.hue = (a.proc || a.rig == 1) ? dp.hue : dp.hue + a.hue * .5f;
	for (int i = 0; i < a.nAtt; i++)
		r.DrawAttach(r.attaches[a.att[i]], a.pose, a.attJ[i], drawW, da);
	for (int i = 0; i < a.nGear; i++) if (a.gearJ[i] >= 0 && a.gearJ[i] < a.pose.nJ)
		r.DrawGear(a.gearM[i], MMul(a.pose.global[a.gearJ[i]], drawW), da);
	if (!a.proc && a.hair > 0 && m.headJ >= 0) {
	if (!a.proc && a.hair > 0 && m.headJ >= 0 && a.body >= 0 && a.body < B_COUNT) {
		GpuMesh& h = const_cast<Library&>(lib).hair[a.body][a.hair];
		if (!h.vb) BuildHair(r, m, a.hair, h);
			DrawParams dh = dp;
			int al = (dp.tint >> 24) & 255;
			dh.noTess = 1;
			dh.mode = 0.f;
			int hr = (a.hairCol & 255) * (dp.tint & 255) / 255, hg = ((a.hairCol >> 8) & 255) * ((dp.tint >> 8) & 255) / 255;
			int hb = ((a.hairCol >> 16) & 255) * ((dp.tint >> 16) & 255) / 255;
			dh.tint = RGBA8(hr, hg, hb, al);
			dh.hue = 0;
			r.DrawStatic(h, MMul(a.pose.global[m.headJ], drawW), dh);
		}
	}
	DrawActorWings(r, lib, a, drawW, dp, time, FALSE);
	return TRUE;
}

} // namespace otac
