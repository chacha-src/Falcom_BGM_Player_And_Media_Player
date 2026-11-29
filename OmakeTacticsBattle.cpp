#include "stdafx.h"
#include "OmakeTacticsGame.h"
#include "OmakeTacticsAudio.h"
extern void OmakeTacticsPumpInput();
#include "DatArchive.h"
#include "simd_kernels.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <stddef.h>
#include <immintrin.h>

namespace otac {
void VeilInvalidate();

static const float PI = 3.14159265f;

static float FitLo(float v, float lo, float hi)
{
	if (hi < lo) hi = lo;
	return v < lo ? lo : (v > hi ? hi : v);
}

static int WeatherTx(int w);
static int HourTx(int h);
static const int kItemThrow = 3;
static int VaultKind(const GoodDef* g);
static BOOL ItemThrowFrom(const GoodDef* g, const Unit& src, int sx, int sz, const Unit& t);
static BOOL ItemThrowOk(const GoodDef* g, const Unit& src, const Unit& t);
static BOOL ItemPays(const Battle& b, const GoodDef* g, const Unit& t);
static BOOL ItemHelps(const Battle& b, const GoodDef* g, const Unit& src, const Unit& t);
static int CorpseAt(const Battle& b, int x, int z);
static void FormatBuffCallout(int effect, int turns, wchar_t* out, int cap, DWORD* colOut = NULL);

enum {
	ID_BT_NOMOVE = 448,
	ID_BT_ATTACK = 500, ID_BT_SKILL, ID_BT_WAIT, ID_BT_UNDO, ID_BT_BACK, ID_BT_LVOK, ID_BT_SHOVE, ID_BT_DOOR, ID_BT_ITEM, ID_BT_CLIMB,
	ID_BT_SKPREV = 510, ID_BT_SKNEXT,
	ID_BT_SKTAB = 480,
	ID_BT_SHAPE0 = 1100, ID_BT_SHAPE1, ID_BT_SHAPE2, ID_BT_SHAPE3,
	ID_BT_EL0 = 1110,
	ID_BT_FORM0 = 430,
	ID_BT_STAT = 515, ID_BT_LOOK, ID_BT_SUMMON = 517,
	ID_BT_SUM0 = 1160, ID_BT_SUM1,
	ID_BT_SK0 = 520,
	ID_BT_CRAFT0 = 800, ID_BT_CRAFT1, ID_BT_CRAFT2, ID_BT_CRAFT3,
	ID_BT_M_RESUME = 900, ID_BT_M_HELP, ID_BT_M_RETREAT, ID_BT_M_YES, ID_BT_M_NO, ID_BT_MENU, ID_BT_M_SAVE = 906, ID_BT_M_OPT, ID_BT_M_ZOOM, ID_BT_M_SLOT = 910, ID_BT_M_GAME = 911,
	ID_BT_OPT_Q = 920, ID_BT_OPT_ANIM, ID_BT_OPT_GRID, ID_BT_OPT_THREAT, ID_BT_OPT_AI, ID_BT_OPT_SYNC, ID_BT_OPT_WIN, ID_BT_OPT_FPS,
	ID_BT_OPT_PACE = 928, ID_BT_OPT_CUT,
	ID_BT_IT0 = 960, ID_BT_ITT0 = 980,
	ID_BT_PROMO0 = 740, ID_BT_PROMO_LATER = 748,
	ID_BT_EQ0 = 750, ID_BT_EQNONE = 754, ID_BT_EQROW = 755, ID_BT_PAS0 = 762, ID_BT_PAS1, ID_BT_EQPREV = 764, ID_BT_EQNEXT = 765, ID_BT_BEAD2 = 766, ID_BT_BEAD3,
	ID_BT_ACC0 = 768, ID_BT_ACC1, ID_BT_EQSUM0, ID_BT_EQSUM1
};

static float AngLerp(float a, float b, float t)
{
	float d = WrapAngle(b - a);
	return a + d * t;
}

// 死亡中・倒れ終わり。待機や被弾に替えると一度起きてから、蘇生の先頭（倒れた姿勢）でもう一度倒れる。
// shownHp を渡すと（カットシーン中の m_dispHp）予測解決後の u.hp=0 で先に倒れモーションにしない。
static BOOL PoseGround(const Actor& a, const Unit& u, float dieT, float shownHp = -1.f)
{
	if (a.clip == CL_DEATH) return TRUE;
	if (dieT >= 0.f) return TRUE;
	if (!u.alive && shownHp < 0.f) return TRUE;
	float hp = shownHp >= 0.f ? shownHp : (float)u.hp;
	if (hp <= 0.5f) return TRUE;
	return FALSE;
}

// 起き上がりの途中も切らない。蘇生クリップの先頭は倒れた姿勢なので、途中で待機に戻すと落ちてからまた起きる。
static BOOL PoseKeep(const Actor& a, const Unit& u, float dieT, float shownHp = -1.f)
{
	if (a.clip == CL_SPAWN) return TRUE;
	return PoseGround(a, u, dieT, shownHp);
}

// 既に倒れている体は、落下をもう一度再生せず終わりの姿勢で止める。
static V3 AilmentPos(const Actor& a, V3 p)
{
	if (a.poseHold == 1) p.y -= a.height * 0.28f;
	else if (a.poseHold == 2) p.y -= a.height * 0.42f;
	return p;
}
static void HoldCorpse(Actor& a)
{
	ActorPlay(a, CL_DEATH, 0, 0.f);
	a.t = 8.f;
	a.blend = 1.f;
	a.animSpeed = 1.f;
	if (a.wings > 0) a.wingTear = 1.f;
}

// 手番の選択中だけ足下と輪郭を光らせる。移動・攻撃が始まったら消す。
static BOOL TurnGlowOn(Phase phase, int cur, int i, const Unit& u)
{
	if (i != cur || !u.alive) return FALSE;
	switch (phase) {
	case PH_P_MOVE:
	case PH_P_CMD:
	case PH_P_SKILLS:
	case PH_P_TARGET:
	case PH_P_SKILLTARGET:
	case PH_P_SHOVE:
	case PH_P_ITEM:
	case PH_P_SUMMON:
	case PH_E_SHOW:
	case PH_MENU:
		return TRUE;
	default:
		return FALSE;
	}
}

static DWORD ElemColor(int el)
{
	switch (el) {
	case EL_FIRE: return RGBA8(255, 120, 40);
	case EL_ICE: return RGBA8(120, 200, 255);
	case EL_THUNDER: return RGBA8(255, 236, 90);
	case EL_HOLY: return RGBA8(255, 240, 180);
	case EL_DARK: return RGBA8(170, 80, 230);
	case EL_WIND: return RGBA8(120, 240, 160);
	case EL_EARTH: return RGBA8(200, 150, 90);
	case EL_POISON: return RGBA8(170, 230, 80);
	}
	return RGBA8(255, 255, 255);
}

V3 Game::CellCenter(int x, int z) const
{
	const Map& m = m_b.map;
	return v3(x + .5f, m.StandY(x, z), z + .5f);
}

V3 Game::UnitGroundPos(const Unit& u) const
{
	int s = UnitSpan(u);
	auto footY = [&](int x, int z, int deck, float px, float pz) -> float {
		if (!Map::In(x, z)) return 0.f;
		const Cell& c = m_b.map.At(x, z);
		int L = LayerOn(c, deck) ? deck : 0;
		float y = m_b.map.WalkY(x, z, L);
		int n = CellLayN(c);
		for (int i = 0; i < n; i++) {
			float yi = m_b.map.WalkY(x, z, i);
			if (yi > y + 0.02f && yi < y + 0.78f) { y = yi; L = i; }
		}
		int kind = 0, ly = 0;
		if (L > 0) { kind = 2; ly = L; }
		else {
			int t = LayerTr(c, 0);
			if (t == T_WATER || t == T_LAVA) { kind = 1; ly = t; }
		}
		float vis = TacVisY(m_b.map, x, z, px, pz, kind, ly);
		if (vis > y) y = vis;
		return y;
	};
	if (s <= 1) {
		V3 p = CellCenter(u.x, u.z);
		p.y = footY(u.x, u.z, u.deck, p.x, p.z);
		const Cell& c = m_b.map.At(u.x, u.z);
		if (UnitMoveType(u) == MV_FLY) {
			if (c.t == T_CHASM) p.y = 0;
			if (!BridgeFloor(c) || u.deck > 0)
				p.y = max(p.y, m_b.map.TopY(u.x, u.z));
		}
		return p;
	}
	float y = -100.f;
	BOOL chasm = FALSE;
	float px = (float)u.x + s * 0.5f, pz = (float)u.z + s * 0.5f;
	int originL = 0, refH = 0;
	if (Map::In(u.x, u.z)) {
		const Cell& oc = m_b.map.At(u.x, u.z);
		originL = LayerOn(oc, u.deck) ? u.deck : 0;
		refH = LayerHt(oc, originL);
	}
	float base = footY(u.x, u.z, originL, px, pz);
	y = base;
	for (int dz = 0; dz < s; dz++) for (int dx = 0; dx < s; dx++) {
		int x = u.x + dx, z = u.z + dz;
		if (!Map::In(x, z)) continue;
		const Cell& c = m_b.map.At(x, z);
		if (c.t == T_CHASM) chasm = TRUE;
		int L = originL;
		int nLay = CellLayN(c), best = -1, bestDh = 99999;
		for (int i = 0; i < nLay; i++) {
			int tr = LayerTr(c, i);
			if (tr == T_VOID || tr == T_CHASM) continue;
			if (TerrainInfo(tr).costFoot >= 99 && !TerrainInfo(tr).flyOk) continue;
			int dh = abs(LayerHt(c, i) - refH);
			if (dh < bestDh) { bestDh = dh; best = i; }
		}
		if (best < 0 || abs(LayerHt(c, best) - refH) > 2) continue;
		L = best;
		float yi = footY(x, z, L, px, pz);
		if (yi > base + 1.2f) continue;
		if (yi > y) y = yi;
	}
	if (y < -50.f) y = 0;
	V3 p = v3(px, y, pz);
	if (UnitMoveType(u) == MV_FLY) {
		if (chasm) p.y = 0;
		for (int dz = 0; dz < s; dz++) for (int dx = 0; dx < s; dx++) {
			int x = u.x + dx, z = u.z + dz;
			if (!Map::In(x, z)) continue;
			const Cell& c = m_b.map.At(x, z);
			if (!BridgeFloor(c) || originL > 0)
				p.y = max(p.y, m_b.map.TopY(x, z));
		}
	}
	return p;
}

void Game::LoadBattleCast()
{
	int ids[256];
	int n = 0;
	for (int i = 0; i < m_b.nUnits; i++) {
		const Unit& u = m_b.u[i];
		if (u.team == TEAM_PLAYER || u.monster < 0) continue;
		const MonsterDef& md = MonsterInfo(u.monster);
		if (md.look != LK_MESH || md.model < 0) continue;
		int have = 0;
		for (int k = 0; k < n; k++) if (ids[k] == md.model) { have = 1; break; }
		if (have) continue;
		if (n >= 256) break;
		ids[n++] = md.model;
	}
	for (int i = 0; i < m_b.nUnits; i++) {
		const Unit& u = m_b.u[i];
		if (!UnitIsHumanFoe(u)) continue;
		m_r.EnsureBody(HumBodyName(u.ch.gender == 1, CharModel(u.ch)));
	}
	m_r.EnsureBody("HumF1");
	for (int i = 0; i < m_b.nUnits && n < 256; i++) {
		const Unit& u = m_b.u[i];
		if (u.team != TEAM_PLAYER) continue;
		for (int slot = 0; slot < 2 && n < 256; slot++) {
			int sid = EquippedSummonId(u.ch, slot);
			if (sid <= 0) continue;
			int mesh = SummonMesh(sid - 1);
			if (mesh < 0) continue;
			int have = 0;
			for (int k = 0; k < n; k++) if (ids[k] == mesh) { have = 1; break; }
			if (!have) ids[n++] = mesh;
		}
	}
	SyncPinnedMeshes();
	m_r.LoadBattleCreatures(ids, n);
}

void Game::BindImportedActors()
{
	BOOL missing = FALSE, need = FALSE;
	for (int i = 0; i < m_b.nUnits; i++) {
		const Unit& u = m_b.u[i];
		if (u.team == TEAM_PLAYER || UnitIsHumanFoe(u) || u.monster < 0) continue;
		const MonsterDef& md = MonsterInfo(u.monster);
		if (md.look != LK_MESH || md.model < 0) continue;
		int mi = m_r.CreatureModel(md.model);
		if (mi < 0) missing = TRUE;
		else if (m_act[i].proc != 3 || m_act[i].model != mi) need = TRUE;
	}
	if (missing && !m_importBind) {
		m_importBind = 1;
		LoadBattleCast();
		need = TRUE;
	}
	if (!need) return;
	for (int i = 0; i < m_b.nUnits; i++) {
		const Unit& u = m_b.u[i];
		if (u.team == TEAM_PLAYER || UnitIsHumanFoe(u) || u.monster < 0) continue;
		const MonsterDef& md = MonsterInfo(u.monster);
		if (md.look != LK_MESH || md.model < 0) continue;
		int mi = m_r.CreatureModel(md.model);
		if (mi < 0) continue;
		if (m_act[i].proc == 3 && m_act[i].model == mi) continue;
		ActorForUnit(i);
		if (u.alive && u.hp > 0 && u.rush && m_b.stampedeShow) ActorPlay(m_act[i], CL_SPAWN, 0, .05f);
	}
	InvalidatePortraits();
}

static float CrouchUnderCeiling(float clearY, float bodyH);

void Game::ActorForUnit(int i)
{
	Unit& u = m_b.u[i];
	if (u.team == TEAM_PLAYER) ActorFromChar(m_act[i], m_lib, m_r, u.ch);
	else if (UnitIsHumanFoe(u)) {
		ActorFromChar(m_act[i], m_lib, m_r, u.ch);
		m_act[i].wings = 0;
		m_act[i].hover = 0;
		m_act[i].legOk = 0;
		if (u.span > 1) {
			float g = MonsterInfo(u.monster).scale;
			if (g > 1.05f) {
				m_act[i].htScale = g;
				float sc = m_act[i].scale > 0.02f ? m_act[i].scale : 1.f;
				m_act[i].height = 1.75f * sc * g;
			}
		}
	} else ActorFromMonster(m_act[i], m_lib, m_r, u.monster, u.boss);
	{
		float foot0 = m_b.map.WalkY(u.x, u.z, u.deck);
		float off0 = (UnitSpan(u) - 1) * 0.5f;
		float clr0 = MapOverheadClearance(m_b.map, (float)u.x + 0.5f + off0, (float)u.z + 0.5f + off0, u.deck, UnitSpan(u), foot0, 0);
		float duck0 = (u.alive && u.hp > 0) ? CrouchUnderCeiling(clr0, m_act[i].height) : 0.f;
		if (!UnitIsHumanFoe(u) && UnitMoveType(u) == MV_FLY && m_act[i].hover < .2f && duck0 <= 0.02f)
			m_act[i].hover = .35f;
		else if (duck0 > 0.02f)
			m_act[i].hover = 0.f;
		m_act[i].underRoof = duck0 > 0.02f ? 1.f : 0.f;
		m_act[i].crouch = duck0;
	}
	if (!u.alive || u.hp <= 0) HoldCorpse(m_act[i]);
	else {
		ActorPlay(m_act[i], CL_IDLE, 1, 0);
		m_act[i].t = m_rng.F(0, 2);
	}
}

// 0 巡航 1 カメラ前で手を振る 2 突進 3 攻撃後の溜め 4 飛び去り
static int FairyPose(float u, int cut)
{
	if (cut) {
		if (u < 0.36f) return 0;
		if (u < 0.52f) return 1;
		if (u < 0.66f) return 2;
		if (u < 0.81f) return 3;
		return 4;
	}
	if (u < 0.50f) return 0;
	if (u < 0.66f) return 2;
	if (u < 0.81f) return 3;
	return 4;
}

static void FairySample(float u, int cut, V3 from, V3 thru, V3 past, V3& pos, V3& vel)
{
	u = Clampf(u, 0.f, 1.f);
	V3 g0, g1;
	if (cut) {
		g0 = thru + v3(-1.7f, 0.95f, -6.5f);
		g1 = thru + v3(1.55f, 0.72f, -3.85f);
	} else {
		g0 = Lerp(from, thru, 0.62f);
		g0.y += 0.55f;
		g1 = g0;
	}
	const float k0 = cut ? 0.36f : 0.50f;
	const float k1 = cut ? 0.52f : 0.50f;
	const float k2 = 0.66f;
	const float k3 = 0.81f;
	auto seg = [&](float a, float b, V3 p0, V3 p1) {
		float t = Smooth01((u - a) / max(0.001f, b - a));
		pos = Lerp(p0, p1, t);
		vel = p1 - p0;
	};
	if (u < k0) seg(0.f, k0, from, g0);
	else if (u < k1) seg(k0, k1, g0, g1);
	else if (u < k2) seg(k1, k2, g1, thru);
	else if (u < k3) { pos = thru; vel = thru - g1; }
	else seg(k3, 1.f, thru, past);
}

void Game::EnsureFairyGhost()
{
	CharData c;
	memset(&c, 0, sizeof(c));
	c.used = 1;
	c.gender = 1;
	c.cls = C_MAGE;
	CharSetKind(c, CHAR_KIND_HUM);
	CharSetModel(c, 1);
	CharSetAvatar(c, 21);
	CharSetFace(c, 1);
	CharSetHt(c, 2);
	CharSetFig(c, 1);
	CharSetBust(c, 2);
	CharSetOutfit(c, 3);
	CharSetAvaCol(c, 2);
	CharSetBody(c, B_MAGE);
	c.hair = 2;
	c.hairColor = 3;
	c.hat = 0;
	c.cape = 0;
	m_r.EnsureBody("HumF1");
	ActorFromChar(m_fairyAct, m_lib, m_r, c);
	m_fairyAct.wings = 1;
	m_fairyAct.hover = 0.46f;
	m_fairyAct.flap = 1.f;
	m_fairyAct.gait = GAIT_FLY;
	m_fairyAct.legOk = 0;
	ActorPlay(m_fairyAct, CL_IDLE, 1, 0.f);
	m_fairyAct.animSpeed = 1.f;
}

void Game::TickFairyGhost(float dt)
{
	if (!m_fairyGhost) return;
	m_fairyGhostT += dt;
	float dur = m_fairyGhostDur > 0.05f ? m_fairyGhostDur : 3.35f;
	float u = Clampf(m_fairyGhostT / dur, 0.f, 1.f);
	int cut = (m_seqCut && m_cutStage >= 1 && m_cutStage <= 3) ? 1 : 0;
	int pose = FairyPose(u, cut);
	if (pose == 1) {
		if (m_fairyAct.clip != CL_CHEER) ActorPlay(m_fairyAct, CL_CHEER, 0, 0.08f);
	} else if (pose == 2) {
		if (m_fairyAct.clip != CL_1H_SLICE) ActorPlay(m_fairyAct, CL_1H_SLICE, 0, 0.04f);
	} else if (pose == 0 || pose == 4) {
		if (m_fairyAct.clip != CL_IDLE) ActorPlay(m_fairyAct, CL_IDLE, 1, 0.1f);
	}
	m_fairyAct.wings = 1;
	m_fairyAct.hover = 0.46f;
	m_fairyAct.gait = GAIT_FLY;
	m_fairyAct.flap = (pose == 1 || pose == 3) ? 0.12f : 1.f;
	m_fairyAct.animSpeed = (pose == 2) ? 1.25f : 1.f;
	ActorUpdate(m_fairyAct, dt);
	if (m_fairyGhostT >= dur) {
		m_fairyGhost = 0;
		m_fairyGhostT = 0;
	}
}

void Game::DrawFairyGhost()
{
	if (!m_fairyGhost) return;
	float dur = m_fairyGhostDur > 0.05f ? m_fairyGhostDur : 3.35f;
	float u = Clampf(m_fairyGhostT / dur, 0.f, 1.f);
	int cut = (m_seqCut && m_cutStage >= 1 && m_cutStage <= 3) ? 1 : 0;
	V3 p, vel;
	FairySample(u, cut, m_fairyGhostFrom, m_fairyGhostThru, m_fairyGhostPast, p, vel);
	int pose = FairyPose(u, cut);
	float yaw;
	if (pose == 1) yaw = atan2f(-p.x, -2.2f - p.z);
	else {
		if (Len(v3(vel.x, 0, vel.z)) < 0.04f) vel = m_fairyGhostPast - p;
		if (Len(v3(vel.x, 0, vel.z)) < 0.04f) vel = v3(0, 0, 1);
		yaw = atan2f(vel.x, vel.z);
	}
	float fadeIn = Smooth01(u / 0.07f);
	float fadeOut = u < 0.86f ? 1.f : (1.f - Smooth01((u - 0.86f) / 0.14f));
	float fade = fadeIn * fadeOut;
	int al = (int)(fade * 176.f);
	if (al < 18) al = 18;
	DrawParams dp;
	dp.tint = RGBA8(232, 186, 224, al);
	dp.emissive = 0.16f;
	dp.flash = 0.04f;
	dp.rim = 0.55f;
	dp.dissolve = fade > 0.94f ? 0.f : (1.f - fade) * 0.72f;
	dp.outline = 0.012f;
	dp.outlineColor = RGBA8(186, 140, 210, al);
	dp.noTess = 1;
	ActorPose(m_fairyAct, m_lib, m_r);
	BOOL cutActors = m_r.CutActors();
	m_r.SetCutActors(FALSE);
	ActorDraw(m_r, m_lib, m_fairyAct, ActorWorld(m_fairyAct, p, yaw), dp, m_time);
	m_r.SetCutActors(cutActors);
}

static const DWORD kSnapMagic = 0x31504153u;

struct TacSnap {
	DWORD magic;
	int version;
	int kind;
	int stage;
	DWORD rng;
	int cur, turnOpen, phase, moved, x0, z0, deck0, cx, cz;
	float face0;
	float camYaw, camPitch, camDist, camX, camY, camZ;
	int itemN[8];
	int resultN, resultLv0[MAX_PARTY], resultExp[MAX_PARTY], resultRoster[MAX_PARTY];
	int expGain[MAX_UNITS];
	int bossDown;
	AiPlan ai;
	Battle b;
	int extra[256];
};

static CRITICAL_SECTION g_snapCs;
static volatile LONG g_snapCsOk = 0;
// 中断データは Battle ごと大きい。new/delete を重ねるとヒープが割れて戦闘が遅くなる。
// 書き出し中と待ち行列で同時に要るのは中間と自動の2本ずつまで。
enum { SNAP_N = 4 };
static TacSnap g_snapPool[SNAP_N];
static TacSnap g_snapLoad;

// ラッキーフラグを足す前のユニット。途中セーブ／オートセーブの持ち上げ用。
struct UnitPreLucky {
	int alive;
	int team;
	int rosterIdx;
	int monster;
	int boss;
	CharData ch;
	int hp, mp;
	int x, z;
	int span;
	int ct;
	float face;
	int buffDef, buffAgi, buffAtk, poison, slow, defDown;
	int sleep, confuse, stun;
	int freeze, burn, bleed, blind, silence;
	int mulTurns;
	int alert;
	int rush;
	int deck;
	int grp;
	int expGained;
	int levelsGained;
	int skillLearned[4];
	int nLearned;
	int killed;
	int cp;
	int craftEq[4];
	int accEq[2];
	int pasEq[2];
	int pasUsed;
	float px, py, pz;
	float hpShow;
	float dissolve;
	float flash;
	float hover;
};
static_assert(sizeof(Unit) == sizeof(UnitPreLucky) + sizeof(int), "lucky added after boss");
static_assert(offsetof(Unit, boss) == offsetof(UnitPreLucky, boss), "unit prefix matches");
static_assert(offsetof(Unit, ch) == offsetof(UnitPreLucky, ch) + sizeof(int), "lucky sits before ch");

// 層を足す前の中断。マスは6バイト、占有は1層。ユニットはラッキー追加前。
struct Cell6 {
	BYTE t, h, prop, var, gimm, gparam;
};
struct Map6 {
	int theme;
	int stage;
	DWORD seed;
	Cell6 c[MAPN][MAPN];
	int pStartX[15], pStartZ[15];
	int eStartX[10], eStartZ[10];
	int nP, nE;
	MapGroup grp[MAX_GROUPS];
	int nGrp;
};
struct Battle6 {
	Map6 map;
	UnitPreLucky u[MAX_UNITS];
	int nUnits;
	int stage;
	int turnCount;
	int occ[MAPN][MAPN];
	int weather;
	int stampede;
	int stampedeLeft;
	int stampedeLine;
	int stampedeShow;
	int bgmWin;
	int sweep;
};
struct TacSnap6 {
	DWORD magic;
	int version;
	int kind;
	int stage;
	DWORD rng;
	int cur, turnOpen, phase, moved, x0, z0, deck0, cx, cz;
	float face0;
	float camYaw, camPitch, camDist, camX, camY, camZ;
	int itemN[8];
	int resultN, resultLv0[MAX_PARTY], resultExp[MAX_PARTY], resultRoster[MAX_PARTY];
	int expGain[MAX_UNITS];
	int bossDown;
	AiPlan ai;
	Battle6 b;
};
// 15バイト Cell（高さ段が BYTE だった頃の地図）。既存の中断セーブ・インポート互換用。
struct Cell15 {
	BYTE t, h, prop, var, gimm, gparam, nLay, t1, h1, t2, h2, t3, h3, t4, h4;
};
struct Map15 {
	int theme;
	int stage;
	DWORD seed;
	Cell15 c[MAPN][MAPN];
	int pStartX[15], pStartZ[15];
	int eStartX[10], eStartZ[10];
	int nP, nE;
	MapGroup grp[MAX_GROUPS];
	int nGrp;
};
// 15バイト Cell の地図＋ラッキー追加前ユニット。
struct BattlePreLucky {
	Map15 map;
	UnitPreLucky u[MAX_UNITS];
	int nUnits;
	int stage;
	int turnCount;
	int occ[LAY_OLD][MAPN][MAPN];
	int weather;
	int stampede;
	int stampedeLeft;
	int stampedeLine;
	int stampedeShow;
	int bgmWin;
	int sweep;
	int lastActTeam;
};
struct TacSnapPreLucky {
	DWORD magic;
	int version;
	int kind;
	int stage;
	DWORD rng;
	int cur, turnOpen, phase, moved, x0, z0, deck0, cx, cz;
	float face0;
	float camYaw, camPitch, camDist, camX, camY, camZ;
	int itemN[8];
	int resultN, resultLv0[MAX_PARTY], resultExp[MAX_PARTY], resultRoster[MAX_PARTY];
	int expGain[MAX_UNITS];
	int bossDown;
	AiPlan ai;
	BattlePreLucky b;
};
// 15バイト Cell の地図＋現行ユニット（999レイヤー拡張前の中断セーブ）。
struct Battle15 {
	Map15 map;
	Unit u[MAX_UNITS];
	int nUnits;
	int stage;
	int turnCount;
	int occ[LAY_OLD][MAPN][MAPN];
	int weather;
	int stampede;
	int stampedeLeft;
	int stampedeLine;
	int stampedeShow;
	int bgmWin;
	int sweep;
	int lastActTeam;
};
struct TacSnap15 {
	DWORD magic;
	int version;
	int kind;
	int stage;
	DWORD rng;
	int cur, turnOpen, phase, moved, x0, z0, deck0, cx, cz;
	float face0;
	float camYaw, camPitch, camDist, camX, camY, camZ;
	int itemN[8];
	int resultN, resultLv0[MAX_PARTY], resultExp[MAX_PARTY], resultRoster[MAX_PARTY];
	int expGain[MAX_UNITS];
	int bossDown;
	AiPlan ai;
	Battle15 b;
};
// 20バイト Cell（同時5デッキ・高さ WORD）の中断。LAY_N 拡張前。
#pragma pack(push, 1)
struct Cell20 {
	BYTE t;
	WORD h;
	BYTE prop, var, gimm, gparam, nLay, t1;
	WORD h1;
	BYTE t2;
	WORD h2;
	BYTE t3;
	WORD h3;
	BYTE t4;
	WORD h4;
};
#pragma pack(pop)
struct Map20 {
	int theme;
	int stage;
	DWORD seed;
	Cell20 c[MAPN][MAPN];
	int pStartX[15], pStartZ[15];
	int eStartX[10], eStartZ[10];
	int nP, nE;
	MapGroup grp[MAX_GROUPS];
	int nGrp;
};
struct Battle20 {
	Map20 map;
	Unit u[MAX_UNITS];
	int nUnits;
	int stage;
	int turnCount;
	int occ[LAY_OLD][MAPN][MAPN];
	int weather;
	int stampede;
	int stampedeLeft;
	int stampedeLine;
	int stampedeShow;
	int bgmWin;
	int sweep;
	int lastActTeam;
};
struct TacSnap20 {
	DWORD magic;
	int version;
	int kind;
	int stage;
	DWORD rng;
	int cur, turnOpen, phase, moved, x0, z0, deck0, cx, cz;
	float face0;
	float camYaw, camPitch, camDist, camX, camY, camZ;
	int itemN[8];
	int resultN, resultLv0[MAX_PARTY], resultExp[MAX_PARTY], resultRoster[MAX_PARTY];
	int expGain[MAX_UNITS];
	int bossDown;
	AiPlan ai;
	Battle20 b;
};
static TacSnap6 g_snapOld;
static TacSnapPreLucky g_snapMid;
static TacSnap15 g_snap15;
static TacSnap20 g_snap20;
static_assert(sizeof(Cell15) == 15, "old cell is 15 bytes");
static_assert(sizeof(Cell20) == 20, "cell is 20 bytes");
static_assert(sizeof(Map6) % 4 == 0, "old map stays aligned");
static_assert(sizeof(Battle15) == sizeof(BattlePreLucky) + MAX_UNITS * sizeof(int), "battle15 grew by lucky");
static_assert(sizeof(TacSnap15) == sizeof(TacSnapPreLucky) + MAX_UNITS * sizeof(int), "snap15 grew by lucky");
static_assert(sizeof(TacSnap15) == sizeof(TacSnap6) + 9 * MAPN * MAPN + (LAY_OLD - 1) * MAPN * MAPN * sizeof(int) + sizeof(int) + MAX_UNITS * sizeof(int), "snap15 grew by cells, layers, lastActTeam, lucky");
static_assert(sizeof(TacSnap20) == sizeof(TacSnap15) + 5 * MAPN * MAPN, "snap grew by 16-bit layer heights");
static_assert(sizeof(TacSnap) == sizeof(TacSnap20) + (sizeof(Cell) - 20) * MAPN * MAPN + (LAY_N - LAY_OLD) * MAPN * MAPN * sizeof(int) + 256 * sizeof(int), "snap grew by 64 decks and extra");
static_assert(offsetof(TacSnap, b) == offsetof(TacSnapPreLucky, b), "snap header matches");
static_assert(offsetof(TacSnap, b) == offsetof(TacSnap15, b), "snap15 header matches");
static_assert(offsetof(TacSnap, b) == offsetof(TacSnap20, b), "snap20 header matches");
static_assert(offsetof(TacSnap, b) == offsetof(TacSnap6, b), "old snap header matches");
static int g_snapUse[SNAP_N];
static TacSnap* g_qMid = NULL;
static TacSnap* g_qAuto = NULL;
static HANDLE g_snapTh = NULL;
static HANDLE g_snapEv = NULL;
static volatile LONG g_snapBusy = 0;
static volatile LONG g_snapStop = 0;

static void SnapLock()
{
	if (!g_snapCsOk) { InitializeCriticalSection(&g_snapCs); g_snapCsOk = 1; }
	EnterCriticalSection(&g_snapCs);
}
static void SnapUnlock() { LeaveCriticalSection(&g_snapCs); }

static TacSnap* SnapTake()
{
	for (int i = 0; i < SNAP_N; i++) {
		if (g_snapUse[i]) continue;
		g_snapUse[i] = 1;
		return &g_snapPool[i];
	}
	return NULL;
}
static void SnapGive(TacSnap* s)
{
	if (!s) return;
	int i = (int)(s - g_snapPool);
	if (i < 0 || i >= SNAP_N) return;
	g_snapUse[i] = 0;
}

static void SnapWrite(TacSnap* job)
{
	if (!job) return;
	TCHAR leaf[96];
	_tcscpy_s(leaf, job->kind == 1 ? TacLeafMid() : TacLeafAuto());
	CString path = DatArc_Path(leaf);
	FILE* fp = NULL;
	if (_tfopen_s(&fp, path, _T("wb")) == 0 && fp) {
		fwrite(job, 1, sizeof(*job), fp);
		fclose(fp);
		DatArc_Commit(leaf);
	}
	SnapLock();
	SnapGive(job);
	SnapUnlock();
}

static DWORD WINAPI SnapThread(void*)
{
	for (;;) {
		WaitForSingleObject(g_snapEv, INFINITE);
		if (g_snapStop) break;
		for (;;) {
			SnapLock();
			TacSnap* mid = g_qMid; g_qMid = NULL;
			TacSnap* aut = g_qAuto; g_qAuto = NULL;
			if (mid || aut) g_snapBusy = 1;
			SnapUnlock();
			if (!mid && !aut) { g_snapBusy = 0; break; }
			SnapWrite(mid);
			SnapWrite(aut);
			g_snapBusy = 0;
		}
	}
	return 0;
}

static void SnapKick()
{
	if (!g_snapTh) {
		g_snapEv = CreateEvent(NULL, FALSE, FALSE, NULL);
		g_snapTh = CreateThread(NULL, 0, SnapThread, NULL, 0, NULL);
	}
	if (g_snapEv) SetEvent(g_snapEv);
}

void Game::WaitSuspend()
{
	for (;;) {
		SnapLock();
		int pending = g_qMid || g_qAuto || g_snapBusy;
		SnapUnlock();
		if (!pending) break;
		Sleep(10);
	}
}

// 終了時だけ。書き出しが戻らなくても UI を止めない。スレッドは停止フラグで抜ける。
void Game::ShutdownSnap()
{
	InterlockedExchange(&g_snapStop, 1);
	if (g_snapEv) SetEvent(g_snapEv);
	const DWORD t0 = GetTickCount();
	for (;;) {
		SnapLock();
		int pending = g_qMid || g_qAuto || g_snapBusy;
		SnapUnlock();
		if (!pending) break;
		if (GetTickCount() - t0 > 2000) break;
		Sleep(10);
	}
	if (g_snapTh && WaitForSingleObject(g_snapTh, 500) == WAIT_OBJECT_0) {
		CloseHandle(g_snapTh);
		g_snapTh = NULL;
	}
}

static int ProbeLeaf(const TCHAR* leaf)
{
	if (!DatArc_Exists(leaf)) return 0;
	CString path = DatArc_Path(leaf);
	FILE* fp = NULL;
	if (_tfopen_s(&fp, path, _T("rb")) != 0 || !fp) return 0;
	fseek(fp, 0, SEEK_END);
	long sz = ftell(fp);
	fseek(fp, 0, SEEK_SET);
	DWORD magic = 0; int ver = 0, kind = 0, stage = 0;
	size_t n = fread(&magic, 1, sizeof(magic), fp);
	n += fread(&ver, 1, sizeof(ver), fp);
	n += fread(&kind, 1, sizeof(kind), fp);
	n += fread(&stage, 1, sizeof(stage), fp);
	fclose(fp);
	if (n < sizeof(magic) + sizeof(ver) * 3 || magic != kSnapMagic || ver != 1) return 0;
	if (sz != (long)sizeof(TacSnap) && sz != (long)sizeof(TacSnap20) && sz != (long)sizeof(TacSnap15) && sz != (long)sizeof(TacSnapPreLucky) && sz != (long)sizeof(TacSnap6)) return 0;
	return stage > 0 ? stage : 0;
}

static void LiftUnit(Unit& d, const UnitPreLucky& s)
{
	memset(&d, 0, sizeof(d));
	memcpy(&d, &s, offsetof(Unit, lucky));
	d.lucky = 0;
	memcpy(&d.ch, &s.ch, sizeof(UnitPreLucky) - offsetof(UnitPreLucky, ch));
}

static void SnapLift(TacSnap& d, const TacSnap6& s)
{
	memset(&d, 0, sizeof(d));
	d.magic = s.magic;
	d.version = s.version;
	d.kind = s.kind;
	d.stage = s.stage;
	d.rng = s.rng;
	d.cur = s.cur;
	d.turnOpen = s.turnOpen;
	d.phase = s.phase;
	d.moved = s.moved;
	d.x0 = s.x0; d.z0 = s.z0; d.deck0 = s.deck0; d.cx = s.cx; d.cz = s.cz;
	d.face0 = s.face0;
	d.camYaw = s.camYaw; d.camPitch = s.camPitch; d.camDist = s.camDist;
	d.camX = s.camX; d.camY = s.camY; d.camZ = s.camZ;
	for (int i = 0; i < 8; i++) d.itemN[i] = s.itemN[i];
	d.resultN = s.resultN;
	for (int i = 0; i < MAX_PARTY; i++) {
		d.resultLv0[i] = s.resultLv0[i];
		d.resultExp[i] = s.resultExp[i];
		d.resultRoster[i] = s.resultRoster[i];
	}
	for (int i = 0; i < MAX_UNITS; i++) d.expGain[i] = s.expGain[i];
	d.bossDown = s.bossDown;
	d.ai = s.ai;
	d.b.map.theme = s.b.map.theme;
	d.b.map.stage = s.b.map.stage;
	d.b.map.seed = s.b.map.seed;
	for (int z = 0; z < MAPN; z++) for (int x = 0; x < MAPN; x++) {
		const Cell6& c = s.b.map.c[z][x];
		Cell& o = d.b.map.c[z][x];
		o.t = c.t; o.h = c.h; o.prop = c.prop; o.var = c.var; o.gimm = c.gimm; o.gparam = c.gparam;
		o.nLay = 0;
		memset(o.tLay, 0, sizeof(o.tLay));
		memset(o.hLay, 0, sizeof(o.hLay));
	}
	memcpy(d.b.map.pStartX, s.b.map.pStartX, sizeof(d.b.map.pStartX));
	memcpy(d.b.map.pStartZ, s.b.map.pStartZ, sizeof(d.b.map.pStartZ));
	memcpy(d.b.map.eStartX, s.b.map.eStartX, sizeof(d.b.map.eStartX));
	memcpy(d.b.map.eStartZ, s.b.map.eStartZ, sizeof(d.b.map.eStartZ));
	d.b.map.nP = s.b.map.nP;
	d.b.map.nE = s.b.map.nE;
	memcpy(d.b.map.grp, s.b.map.grp, sizeof(d.b.map.grp));
	d.b.map.nGrp = s.b.map.nGrp;
	for (int i = 0; i < MAX_UNITS; i++) LiftUnit(d.b.u[i], s.b.u[i]);
	d.b.nUnits = s.b.nUnits;
	d.b.stage = s.b.stage;
	d.b.turnCount = s.b.turnCount;
	d.b.weather = s.b.weather;
	d.b.stampede = s.b.stampede;
	d.b.stampedeLeft = s.b.stampedeLeft;
	d.b.stampedeLine = s.b.stampedeLine;
	d.b.stampedeShow = s.b.stampedeShow;
	d.b.bgmWin = s.b.bgmWin;
	d.b.sweep = s.b.sweep;
	d.b.lastActTeam = -1;
	d.b.RebuildOcc();
}

static void FillOldDecks(Cell& o, int nLay, int t1, int h1, int t2, int h2, int t3, int h3, int t4, int h4)
{
	memset(o.tLay, 0, sizeof(o.tLay));
	memset(o.hLay, 0, sizeof(o.hLay));
	int n = nLay;
	if (n < 0) n = 0;
	if (n > LAY_OLD) n = LAY_OLD;
	if (n < 1 && o.t != T_VOID) n = 1;
	if (n >= 2) { o.tLay[0] = (BYTE)t1; o.hLay[0] = (WORD)h1; }
	if (n >= 3) { o.tLay[1] = (BYTE)t2; o.hLay[1] = (WORD)h2; }
	if (n >= 4) { o.tLay[2] = (BYTE)t3; o.hLay[2] = (WORD)h3; }
	if (n >= 5) { o.tLay[3] = (BYTE)t4; o.hLay[3] = (WORD)h4; }
	o.nLay = (BYTE)n;
}

static void LiftMap15(Map& d, const Map15& s)
{
	d.theme = s.theme;
	d.stage = s.stage;
	d.seed = s.seed;
	for (int z = 0; z < MAPN; z++) for (int x = 0; x < MAPN; x++) {
		const Cell15& c = s.c[z][x];
		Cell& o = d.c[z][x];
		o.t = c.t; o.h = c.h; o.prop = c.prop; o.var = c.var; o.gimm = c.gimm; o.gparam = c.gparam;
		FillOldDecks(o, c.nLay, c.t1, c.h1, c.t2, c.h2, c.t3, c.h3, c.t4, c.h4);
	}
	memcpy(d.pStartX, s.pStartX, sizeof(d.pStartX));
	memcpy(d.pStartZ, s.pStartZ, sizeof(d.pStartZ));
	memcpy(d.eStartX, s.eStartX, sizeof(d.eStartX));
	memcpy(d.eStartZ, s.eStartZ, sizeof(d.eStartZ));
	d.nP = s.nP;
	d.nE = s.nE;
	memcpy(d.grp, s.grp, sizeof(d.grp));
	d.nGrp = s.nGrp;
}

static void SnapLiftPreLucky(TacSnap& d, const TacSnapPreLucky& s)
{
	memset(&d, 0, sizeof(d));
	memcpy(&d, &s, offsetof(TacSnap, b));
	LiftMap15(d.b.map, s.b.map);
	for (int i = 0; i < MAX_UNITS; i++) LiftUnit(d.b.u[i], s.b.u[i]);
	d.b.nUnits = s.b.nUnits;
	d.b.stage = s.b.stage;
	d.b.turnCount = s.b.turnCount;
	d.b.weather = s.b.weather;
	d.b.stampede = s.b.stampede;
	d.b.stampedeLeft = s.b.stampedeLeft;
	d.b.stampedeLine = s.b.stampedeLine;
	d.b.stampedeShow = s.b.stampedeShow;
	d.b.bgmWin = s.b.bgmWin;
	d.b.sweep = s.b.sweep;
	d.b.lastActTeam = s.b.lastActTeam;
	d.b.RebuildOcc();
}

static void SnapLift15(TacSnap& d, const TacSnap15& s)
{
	memset(&d, 0, sizeof(d));
	memcpy(&d, &s, offsetof(TacSnap, b));
	LiftMap15(d.b.map, s.b.map);
	memcpy(d.b.u, s.b.u, sizeof(d.b.u));
	d.b.nUnits = s.b.nUnits;
	d.b.stage = s.b.stage;
	d.b.turnCount = s.b.turnCount;
	d.b.weather = s.b.weather;
	d.b.stampede = s.b.stampede;
	d.b.stampedeLeft = s.b.stampedeLeft;
	d.b.stampedeLine = s.b.stampedeLine;
	d.b.stampedeShow = s.b.stampedeShow;
	d.b.bgmWin = s.b.bgmWin;
	d.b.sweep = s.b.sweep;
	d.b.lastActTeam = s.b.lastActTeam;
	d.b.RebuildOcc();
}

static void LiftMap20(Map& d, const Map20& s)
{
	d.theme = s.theme;
	d.stage = s.stage;
	d.seed = s.seed;
	for (int z = 0; z < MAPN; z++) for (int x = 0; x < MAPN; x++) {
		const Cell20& c = s.c[z][x];
		Cell& o = d.c[z][x];
		o.t = c.t; o.h = c.h; o.prop = c.prop; o.var = c.var; o.gimm = c.gimm; o.gparam = c.gparam;
		FillOldDecks(o, c.nLay, c.t1, c.h1, c.t2, c.h2, c.t3, c.h3, c.t4, c.h4);
	}
	memcpy(d.pStartX, s.pStartX, sizeof(d.pStartX));
	memcpy(d.pStartZ, s.pStartZ, sizeof(d.pStartZ));
	memcpy(d.eStartX, s.eStartX, sizeof(d.eStartX));
	memcpy(d.eStartZ, s.eStartZ, sizeof(d.eStartZ));
	d.nP = s.nP;
	d.nE = s.nE;
	memcpy(d.grp, s.grp, sizeof(d.grp));
	d.nGrp = s.nGrp;
}

static void SnapLift20(TacSnap& d, const TacSnap20& s)
{
	memset(&d, 0, sizeof(d));
	memcpy(&d, &s, offsetof(TacSnap, b));
	LiftMap20(d.b.map, s.b.map);
	memcpy(d.b.u, s.b.u, sizeof(d.b.u));
	d.b.nUnits = s.b.nUnits;
	d.b.stage = s.b.stage;
	d.b.turnCount = s.b.turnCount;
	d.b.weather = s.b.weather;
	d.b.stampede = s.b.stampede;
	d.b.stampedeLeft = s.b.stampedeLeft;
	d.b.stampedeLine = s.b.stampedeLine;
	d.b.stampedeShow = s.b.stampedeShow;
	d.b.bgmWin = s.b.bgmWin;
	d.b.sweep = s.b.sweep;
	d.b.lastActTeam = s.b.lastActTeam;
	d.b.RebuildOcc();
}

void Game::ProbeSuspend()
{
	SnapLock();
	const BOOL pending = g_qMid || g_qAuto || g_snapBusy;
	SnapUnlock();
	if (pending) return;
	m_midStage = ProbeLeaf(TacLeafMid());
	m_autoStage = ProbeLeaf(TacLeafAuto());
}

void Game::DropSuspend(int kind)
{
	// 書き出しスレッドが戻らないと、勝利表示のまま本編が止まる。待っても中断削除だけは続ける。
	const DWORD t0 = GetTickCount();
	for (;;) {
		SnapLock();
		int pending = g_qMid || g_qAuto || g_snapBusy;
		SnapUnlock();
		if (!pending) break;
		if (GetTickCount() - t0 > 2000) break;
		OmakeTacticsPumpInput();
		Sleep(10);
	}
	DatArc_FlushSuspend(TRUE);
	if (kind == 0 || kind == 1) { DatArc_Delete(TacLeafMid()); m_midStage = 0; }
	if (kind == 0 || kind == 2) { DatArc_Delete(TacLeafAuto()); m_autoStage = 0; }
	DatArc_FlushSuspend(FALSE);
}

// extra[256] の先頭。0 のままだと古い中断（範囲タブ等を書いていない）。版も大きさも変えない。
enum {
	kSnapUiTag = 1,
	kSxTag = 0,
	kSxSkillTab, kSxSkillShape, kSxSkillEl, kSxSkillPage,
	kSxCmdSkill, kSxTarget, kSxCmdFaced, kSxFaceBits,
	kSxLayer, kSxLayerLock, kSxNav, kSxFocus,
	kSxStatOpen, kSxStatWho, kSxStatEq, kSxStatEqPage,
	kSxItemAim, kSxItemPage, kSxAimPage, kSxStash, kSxCursor,
	kSxMemo = 32
};
static_assert(kSxMemo + MAX_ROSTER <= 256, "battle ui fits snap extra");

void Game::SnapUiStore(int* ex) const
{
	if (!ex) return;
	ex[kSxTag] = kSnapUiTag;
	ex[kSxSkillTab] = m_skillTab;
	ex[kSxSkillShape] = m_skillShape;
	ex[kSxSkillEl] = m_skillEl;
	ex[kSxSkillPage] = m_skillPage;
	ex[kSxCmdSkill] = m_cmdSkill;
	ex[kSxTarget] = m_target;
	ex[kSxCmdFaced] = m_cmdFaced;
	int faceBits = 0;
	memcpy(&faceBits, &m_cmdFace0, sizeof(faceBits));
	ex[kSxFaceBits] = faceBits;
	ex[kSxLayer] = m_cLayer;
	ex[kSxLayerLock] = m_layerLock;
	ex[kSxNav] = m_navMode ? 1 : 0;
	ex[kSxFocus] = m_focusId;
	ex[kSxStatOpen] = m_statOpen;
	ex[kSxStatWho] = m_statWho;
	ex[kSxStatEq] = m_statEq;
	ex[kSxStatEqPage] = m_statEqPage;
	ex[kSxItemAim] = m_itemAim;
	ex[kSxItemPage] = m_itemPage;
	ex[kSxAimPage] = m_aimPage;
	ex[kSxStash] = m_stashFull;
	ex[kSxCursor] = m_cursorValid ? 1 : 0;
	Phase skPh = m_phase == PH_MENU ? m_phaseBeforeMenu : m_phase;
	int liveRi = (skPh == PH_P_SKILLS && m_cur >= 0 && m_cur < m_b.nUnits) ? m_b.u[m_cur].rosterIdx : -1;
	for (int i = 0; i < MAX_ROSTER; i++) {
		int tab = m_skMemoTab[i];
		int page = m_skMemoPage[i];
		if (i == liveRi) {
			tab = m_skillTab;
			page = m_skillPage;
		}
		if (tab < 0) tab = 0;
		if (tab > 3) tab = 3;
		if (page < 0) page = 0;
		if (page > 255) page = 255;
		ex[kSxMemo + i] = tab | (page << 8);
	}
}

void Game::SnapUiLoad(const int* ex)
{
	if (!ex || ex[kSxTag] != kSnapUiTag) return;
	m_skillTab = ex[kSxSkillTab];
	m_skillShape = ex[kSxSkillShape];
	m_skillEl = ex[kSxSkillEl];
	m_skillPage = ex[kSxSkillPage];
	if (m_skillTab < 0 || m_skillTab > 3) m_skillTab = 0;
	if (m_skillShape < 0 || m_skillShape > 5) m_skillShape = 0;
	if (m_skillEl < 0) m_skillEl = 0;
	if (m_skillPage < 0) m_skillPage = 0;
	m_cmdSkill = ex[kSxCmdSkill];
	m_target = ex[kSxTarget];
	m_cmdFaced = ex[kSxCmdFaced] ? 1 : 0;
	int faceBits = ex[kSxFaceBits];
	memcpy(&m_cmdFace0, &faceBits, sizeof(m_cmdFace0));
	m_cLayer = ex[kSxLayer];
	if (m_cLayer < 0 || m_cLayer >= LAY_N) m_cLayer = 0;
	m_layerLock = ex[kSxLayerLock] ? 1 : 0;
	m_navMode = ex[kSxNav] ? TRUE : FALSE;
	m_focusId = ex[kSxFocus];
	m_statOpen = ex[kSxStatOpen] ? 1 : 0;
	m_statWho = ex[kSxStatWho];
	m_statEq = ex[kSxStatEq];
	m_statEqPage = ex[kSxStatEqPage];
	if (m_statEq < 0) m_statEq = 0;
	if (m_statEqPage < 0) m_statEqPage = 0;
	m_itemAim = ex[kSxItemAim];
	m_itemPage = ex[kSxItemPage];
	m_aimPage = ex[kSxAimPage];
	if (m_itemPage < 0) m_itemPage = 0;
	if (m_aimPage < 0) m_aimPage = 0;
	m_stashFull = ex[kSxStash] ? 1 : 0;
	m_cursorValid = ex[kSxCursor] ? TRUE : FALSE;
	for (int i = 0; i < MAX_ROSTER; i++) {
		int p = ex[kSxMemo + i];
		int tab = p & 255;
		int page = (p >> 8) & 255;
		if (tab < 0 || tab > 3) tab = 0;
		if (page < 0) page = 0;
		m_skMemoTab[i] = tab;
		m_skMemoPage[i] = page;
	}
	if (m_phase == PH_P_SKILLTARGET && m_cmdSkill < 0) m_phase = PH_P_SKILLS;
	if (m_phase == PH_P_ITEM && m_itemAim < -1) { m_itemAim = -1; m_phase = PH_P_CMD; }
}

void Game::QueueSuspend(int kind)
{
	if (m_demo) return;
	if (m_screen != SC_BATTLE || m_b.nUnits < 1) return;
	SnapLock();
	TacSnap* s = (kind == 1) ? g_qMid : g_qAuto;
	if (s) {
		if (kind == 1) g_qMid = NULL;
		else g_qAuto = NULL;
	} else s = SnapTake();
	SnapUnlock();
	if (!s) return;
	memset(s, 0, sizeof(*s));
	s->magic = kSnapMagic;
	s->version = 1;
	s->kind = kind;
	s->stage = m_battleStage;
	s->rng = m_rng.s;
	s->cur = m_cur;
	s->turnOpen = m_turnOpen ? 1 : 0;
	s->phase = (m_phase == PH_MENU) ? (int)m_phaseBeforeMenu : (int)m_phase;
	if (s->phase != PH_P_MOVE && s->phase != PH_P_CMD && s->phase != PH_P_SKILLS && s->phase != PH_P_TARGET
		&& s->phase != PH_P_SKILLTARGET && s->phase != PH_P_SHOVE && s->phase != PH_E_SHOW && s->phase != PH_P_SUMMON
		&& s->phase != PH_P_ITEM)
		s->phase = PH_P_MOVE;
	s->moved = m_moved;
	s->x0 = m_curX0; s->z0 = m_curZ0; s->deck0 = m_curDeck0; s->face0 = m_curFace0;
	s->cx = m_cx; s->cz = m_cz;
	s->camYaw = m_camYawGoal; s->camPitch = m_camPitch; s->camDist = m_camDistGoal;
	s->camX = m_camGoal.x; s->camY = m_camGoal.y; s->camZ = m_camGoal.z;
	for (int i = 0; i < 8; i++) s->itemN[i] = m_save.itemN[i];
	s->resultN = m_resultN;
	for (int i = 0; i < MAX_PARTY; i++) {
		s->resultLv0[i] = m_resultLv0[i];
		s->resultExp[i] = m_resultExp[i];
		s->resultRoster[i] = m_resultRoster[i];
	}
	for (int i = 0; i < MAX_UNITS; i++) s->expGain[i] = m_expGain[i];
	s->bossDown = m_bossDown;
	s->ai = m_ai;
	s->b = m_b;
	SnapUiStore(s->extra);
	SnapLock();
	if (kind == 1) { g_qMid = s; m_midStage = m_battleStage; }
	else { g_qAuto = s; m_autoStage = m_battleStage; }
	SnapUnlock();
	SnapKick();
}

void Game::ResumeBattle(int kind)
{
	WaitSuspend();
	const TCHAR* leaf = kind == 1 ? TacLeafMid() : TacLeafAuto();
	TacSnap* s = &g_snapLoad;
	memset(s, 0, sizeof(*s));
	CString path = DatArc_Path(leaf);
	FILE* fp = NULL;
	int ok = 0;
	if (_tfopen_s(&fp, path, _T("rb")) == 0 && fp) {
		fseek(fp, 0, SEEK_END);
		long sz = ftell(fp);
		fseek(fp, 0, SEEK_SET);
		if (sz == (long)sizeof(TacSnap))
			ok = fread(s, 1, sizeof(*s), fp) == sizeof(*s);
		else if (sz == (long)sizeof(TacSnap20)) {
			ok = fread(&g_snap20, 1, sizeof(g_snap20), fp) == sizeof(g_snap20);
			if (ok) SnapLift20(*s, g_snap20);
		}
		else if (sz == (long)sizeof(TacSnap15)) {
			ok = fread(&g_snap15, 1, sizeof(g_snap15), fp) == sizeof(g_snap15);
			if (ok) SnapLift15(*s, g_snap15);
		}
		else if (sz == (long)sizeof(TacSnapPreLucky)) {
			ok = fread(&g_snapMid, 1, sizeof(g_snapMid), fp) == sizeof(g_snapMid);
			if (ok) SnapLiftPreLucky(*s, g_snapMid);
		}
		else if (sz == (long)sizeof(TacSnap6)) {
			ok = fread(&g_snapOld, 1, sizeof(g_snapOld), fp) == sizeof(g_snapOld);
			if (ok) SnapLift(*s, g_snapOld);
		}
		fclose(fp);
		if (ok) ok = s->magic == kSnapMagic && s->version == 1 && s->stage == m_save.stageSel;
	}
	if (!ok) { StartBattle(m_save.stageSel); return; }
	BeginStageLoad(m_save.stageSel, kind);
}

void Game::ApplyStageResume()
{
	TacSnap* s = &g_snapLoad;
	m_b = s->b;
	MapSpiralForget();
	m_b.RebuildOcc();
	memset(m_seen, 0, sizeof(m_seen));
	VeilInvalidate();
	m_fieldClock = 0.f;
	m_wave = 0.f;
	m_faultPulse = 0.f;
	m_waveStr = m_waveH = m_waveHit = m_waveDir = 0;
	m_warpOn = 0; m_warpT = 0.f;
	TacFrostReset();
	if (TacHasVar(m_b, TAC_VAR_FROST)) {
		Rng fr(m_b.map.seed ^ 0xF2057u);
		int iceN = 16 + m_b.turnCount * 3;
		if (iceN > 200) iceN = 200;
		TacFrostSeed(m_b, fr, iceN);
	}
	TacApplyFieldRules(m_b);
	m_rng.s = s->rng ? s->rng : 1;
	m_battleStage = s->stage;
	for (int i = 0; i < 8; i++) m_save.itemN[i] = s->itemN[i];
	m_resultN = s->resultN;
	for (int i = 0; i < MAX_PARTY; i++) {
		m_resultLv0[i] = s->resultLv0[i];
		m_resultExp[i] = s->resultExp[i];
		m_resultRoster[i] = s->resultRoster[i];
	}
	for (int i = 0; i < MAX_UNITS; i++) m_expGain[i] = s->expGain[i];
	m_bossDown = s->bossDown;
	m_ai = s->ai;
	memset(m_visAil, 0, sizeof(m_visAil));
	memset(m_ailBlend, 0, sizeof(m_ailBlend));
	memset(m_ailBlendEl, 0, sizeof(m_ailBlendEl));
	m_ordSnapN = 0;
	m_ordLeave = -1;
	m_importBind = 0;
	memset(m_act, 0, sizeof(m_act));
	for (int i = 0; i < MAX_UNITS; i++) m_act[i].model = -1;
	for (int i = 0; i < m_b.nUnits; i++) {
		Unit& u = m_b.u[i];
		if (u.team == TEAM_PLAYER) CharGrantReached(u.ch);
		V3 p = UnitGroundPos(u);
		u.px = p.x; u.py = p.y; u.pz = p.z;
		u.hover = 0;
		if (u.alive || u.team == TEAM_PLAYER) u.dissolve = 0;
		u.flash = 0;
		m_faceShow[i] = u.face;
		m_dispHp[i] = (float)u.hp;
		u.hpShow = (float)u.hp;
		m_dieT[i] = u.alive ? -1.f : 99.f;
		m_lunge[i] = 0;
	}
	for (int s2 = 0; s2 < Renderer::PORTRAIT_N; s2++) { m_portraitWant[s2] = 0; m_ptSlotUnit[s2] = -1; }
	for (int i = 0; i < MAX_UNITS; i++) m_ptForUnit[i] = -1;
	InvalidatePortraits();
	m_cur = s->cur;
	m_turnOpen = s->turnOpen ? TRUE : FALSE;
	m_moved = s->moved;
	m_curX0 = s->x0; m_curZ0 = s->z0; m_curDeck0 = s->deck0; m_curFace0 = s->face0;
	m_cx = s->cx; m_cz = s->cz; m_cLayer = 0; m_cursorValid = TRUE;
	m_camYaw = m_camYawGoal = s->camYaw;
	m_camPitch = s->camPitch;
	m_zoomHold = FALSE;
	m_wheelSign = 0;
	m_camDist = m_camDistGoal = m_zoomDist = s->camDist > 1.f ? s->camDist : 18.f;
	m_camTarget = m_camGoal = v3(s->camX, s->camY, s->camZ);
	m_camPan = v3(0, 0, 0);
	m_surveyN = 0;
	m_parts.clear(); m_popups.clear(); m_banners.clear(); m_deferPopups.clear();
	ClearRipples();
	memset(m_cover, 0, sizeof(m_cover));
	m_wxMesh = 0;
	m_wxEventT = m_rng.F(4.f, 9.f);
	m_wxShiftT = m_rng.F(26.f, 42.f);
	m_boltT = 0; m_boltMag = 0;
	m_quakeT = 0; m_quakeMag = 0; m_quakeAcc = 0;
	m_hailBurstT = 0; m_hailAcc = 0;
	m_wxFlash = 0;
	m_seqCut = FALSE; m_cutStage = 0; m_victory = 0; m_hoverUnit = -1;
	ResetGroundMarks(FALSE);
	memset(m_debris, 0, sizeof(m_debris));
	m_aeolAcc = 0;
	memset(m_hurtT, 0, sizeof(m_hurtT));
	memset(m_lungeY, 0, sizeof(m_lungeY));
	m_hitScreenT = m_critScreenT = m_fairyScreenT = m_fairyFxT = 0.f;
	m_fairyGhost = 0;
	m_fairyGhostT = m_fairyGhostDur = 0;
	m_bgmTick = 1;
	m_bgmWatch = -1;
	m_lvqN = m_lvqCur = 0; m_promoAsk = 0; m_menuConfirm = 0; m_proj.active = 0;
	m_screen = SC_BATTLE;
	m_phase = (Phase)s->phase;
	m_phaseT = 0;
	SnapUiLoad(s->extra);
	m_phaseBeforeMenu = m_phase;
	memset(m_ovMove, 0, sizeof(m_ovMove));
	memset(m_ovAtk, 0, sizeof(m_ovAtk));
	memset(m_ovThreat, 0, sizeof(m_ovThreat));
	if (m_cur >= 0 && m_cur < m_b.nUnits && m_b.u[m_cur].alive && m_b.u[m_cur].team == TEAM_PLAYER)
		ComputeReach(m_b, m_cur, m_reach);
	ComputeOverlays();
	UpdateHover();
	int loadedKind = m_stageLoadKind;
	DropSuspend(loadedKind);
	wchar_t t[64];
	StageCaption(m_battleStage, t, 64);
	AddBanner(t, TT(loadedKind == 1 ? TX_SV_FROMMID : TX_SV_FROMAUTO), RGBA8(255, 226, 150), 0, 2.f, MSG_FACE);
}

int Game::BattlePortrait(int unit) const
{
	if (m_screen != SC_BATTLE) return unit;
	if (unit < 0 || unit >= MAX_UNITS) return -1;
	return m_ptForUnit[unit];
}

void Game::AssignBattlePortraits()
{
	BYTE need[MAX_UNITS];
	memset(need, 0, sizeof(need));
	for (int i = 0; i < m_b.nUnits; i++) if (m_b.u[i].alive && m_b.u[i].team == TEAM_PLAYER) need[i] = 1;
	if (m_cur >= 0 && m_cur < m_b.nUnits) need[m_cur] = 1;
	if (m_hoverUnit >= 0 && m_hoverUnit < m_b.nUnits) need[m_hoverUnit] = 1;
	int order[12];
	int acting = (m_turnOpen && m_cur >= 0 && m_cur < m_b.nUnits && m_b.u[m_cur].alive) ? m_cur : -1;
	unsigned oh = (unsigned)acting * 10007u ^ (unsigned)m_b.nUnits;
	for (int i = 0; i < m_b.nUnits; i++) {
		const Unit& u = m_b.u[i];
		oh = oh * 16777619u ^ (unsigned)u.ct;
		oh ^= ((unsigned)u.alive << 16) ^ ((unsigned)u.alert << 18) ^ ((unsigned)u.team << 20) ^ ((unsigned)u.slow << 8);
		oh ^= (unsigned)u.ch.stat[S_AGI];
	}
	static unsigned s_ordHash = 0;
	static int s_ordN = 0, s_ord[8];
	int n;
	if (s_ordHash == oh && s_ordN >= 0) {
		n = s_ordN;
		for (int i = 0; i < n && i < 8; i++) order[i] = s_ord[i];
	} else {
		n = m_b.PredictOrder(order, 8, acting, 1000, NULL);
		s_ordN = n;
		s_ordHash = oh;
		for (int i = 0; i < n && i < 8; i++) s_ord[i] = order[i];
	}
	for (int i = 0; i < n; i++) if (order[i] >= 0 && order[i] < m_b.nUnits) need[order[i]] = 1;
	if (m_lvqCur >= 0 && m_lvqCur < m_lvqN) {
		int u = m_lvq[m_lvqCur].unit;
		if (u >= 0 && u < m_b.nUnits) need[u] = 1;
	}
	// 道具の対象一覧は敵や戦闘不能も含む。枠が無いと顔が黒いままになる。
	if (m_phase == PH_P_ITEM && m_itemAim >= 0 && m_cur >= 0 && m_cur < m_b.nUnits) {
		const GoodDef* gd = GoodAt(m_itemAim);
		const Unit& src = m_b.u[m_cur];
		for (int i = 0; i < m_b.nUnits; i++) if (ItemThrowOk(gd, src, m_b.u[i])) need[i] = 1;
	}
	for (int s = 0; s < Renderer::PORTRAIT_N; s++) {
		int u = m_ptSlotUnit[s];
		if (u < 0 || u >= m_b.nUnits || !need[u]) {
			if (u >= 0 && u < MAX_UNITS) m_ptForUnit[u] = -1;
			m_ptSlotUnit[s] = -1;
			m_portraitWant[s] = 0;
		} else {
			m_ptForUnit[u] = s;
			need[u] = 2;
			int want = 100 + u;
			if (m_portraitWant[s] != want) m_portraitWant[s] = want;
		}
	}
	for (int u = 0; u < m_b.nUnits; u++) {
		if (need[u] != 1) continue;
		int slot = -1;
		for (int s = 0; s < Renderer::PORTRAIT_N; s++) if (m_ptSlotUnit[s] < 0) { slot = s; break; }
		if (slot < 0) break;
		m_ptSlotUnit[slot] = u;
		m_ptForUnit[u] = slot;
		m_portraitWant[slot] = 100 + u;
	}
}

// ============================================================ 開始・終了
void Game::StartBattle(int stage)
{
	BeginStageLoad(stage, 0);
}

void Game::BeginStageLoad(int stage, int kind)
{
	if (m_stageGate) return;
	if (kind == 0) {
		int n = 0;
		int cap = PartyCap();
		for (int i = 0; i < cap; i++) {
			int r = m_save.party[i];
			if (r >= 0 && r < MAX_ROSTER && m_save.roster[r].used) n++;
		}
		if (!n) return;
	}
	m_stageLoadKind = kind;
	m_stageLoadStage = Clampi(stage, 1, TAC_STAGE_ABS);
	m_stageGate = 1;
	m_stageGateT = 0;
	m_stageLoadStep = 0;
	m_stageLoadI = 0;
	m_stageLoadHave = 0;
	m_stageLoadNeed = 8;
	m_stageBodyN = 0;
	m_stageMeshN = 0;
	m_stageAvaN = 0;
	m_stageAvaPass = 0;
	m_click = FALSE;
	m_activateId = -1;
}

void Game::CollectStageCast()
{
	m_stageBodyN = 0;
	m_stageMeshN = 0;
	auto addBody = [&](const char* nm) {
		if (!nm || !nm[0]) return;
		for (int k = 0; k < m_stageBodyN; k++) if (!strcmp(m_stageBody[k], nm)) return;
		if (m_stageBodyN >= 24) return;
		sprintf_s(m_stageBody[m_stageBodyN], "%s", nm);
		m_stageBodyN++;
	};
	auto addMesh = [&](int id) {
		if (id < 0) return;
		for (int k = 0; k < m_stageMeshN; k++) if (m_stageMesh[k] == id) return;
		if (m_stageMeshN >= 256) return;
		m_stageMesh[m_stageMeshN++] = id;
	};
	for (int i = 0; i < m_b.nUnits; i++) {
		const Unit& u = m_b.u[i];
		if (u.team == TEAM_PLAYER || UnitIsHumanFoe(u)) {
			if (CharKindOf(u.ch) == CHAR_KIND_HUM)
				addBody(HumBodyName(u.ch.gender == 1, CharModel(u.ch)));
		}
		if (u.team == TEAM_PLAYER || u.monster < 0) continue;
		if (UnitIsHumanFoe(u)) continue;
		const MonsterDef& md = MonsterInfo(u.monster);
		if (md.look == LK_MESH && md.model >= 0) addMesh(md.model);
	}
	addBody("HumF1");
	for (int i = 0; i < m_b.nUnits; i++) {
		const Unit& u = m_b.u[i];
		if (u.team != TEAM_PLAYER) continue;
		for (int slot = 0; slot < 2; slot++) {
			int sid = EquippedSummonId(u.ch, slot);
			if (sid <= 0) continue;
			int mesh = SummonMesh(sid - 1);
			if (mesh >= 0) addMesh(mesh);
		}
	}
	m_stageLoadNeed = 2 + m_stageBodyN + 1 + 1 + m_b.nUnits + 4;
	if (m_stageLoadNeed < 6) m_stageLoadNeed = 6;
}

void Game::TickStageLoad(float dt)
{
	if (!m_stageGate) return;
	if (dt < 0.f) dt = 0.f;
	if (dt > 0.1f) dt = 0.1f;
	if (m_stageGate == 1) {
		m_stageGateT += dt;
		if (m_stageGateT >= 0.52f) {
			m_stageGate = 2;
			m_stageGateT = 0;
		}
		return;
	}
	if (m_stageGate == 2) {
		PumpStageLoad();
		return;
	}
	if (m_stageGate == 3) {
		m_stageGateT += dt;
		if (m_stageGateT >= 0.62f) m_stageGate = 0;
	}
}

void Game::PumpStageLoad()
{
	OmakeTacticsPumpInput();
	auto bump = [&]() {
		m_stageLoadHave++;
		if (m_stageLoadHave > m_stageLoadNeed) m_stageLoadNeed = m_stageLoadHave;
	};
	if (m_stageLoadStep == 0) {
		if (m_stageLoadKind == 0) ApplyStageStart(m_stageLoadStage);
		else ApplyStageResume();
		CollectStageCast();
		m_stageLoadStep = 1;
		m_stageLoadI = 0;
		bump();
		return;
	}
	if (m_stageLoadStep == 1) {
		if (m_showBuilt) m_r.ParkHomeLand(m_showStage, m_showTheme, m_mapSeed);
		m_r.BuildTerrain(m_b.map);
		m_showBuilt = FALSE;
		m_stageLoadStep = 2;
		m_stageLoadI = 0;
		bump();
		return;
	}
	if (m_stageLoadStep == 2) {
		if (m_stageLoadI < m_stageBodyN) {
			m_r.EnsureBody(m_stageBody[m_stageLoadI]);
			m_stageLoadI++;
			bump();
			return;
		}
		m_r.EnsureBody("HumF1");
		m_stageLoadStep = 3;
		m_stageLoadI = 0;
		bump();
		return;
	}
	if (m_stageLoadStep == 3) {
		SyncPinnedMeshes();
		m_importBind = 0;
		m_r.LoadBattleCreatures(m_stageMesh, m_stageMeshN);
		m_importBind = 1;
		m_stageLoadStep = 4;
		m_stageLoadI = 0;
		bump();
		return;
	}
	if (m_stageLoadStep == 4) {
		if (m_stageLoadI < m_b.nUnits) {
			int i = m_stageLoadI++;
			Unit& u = m_b.u[i];
			ActorForUnit(i);
			if (m_stageLoadKind != 0 && u.alive && u.hp > 0 && u.rush && m_b.stampedeShow)
				ActorPlay(m_act[i], CL_SPAWN, 0, .05f);
			V3 p = UnitGroundPos(u);
			u.px = p.x; u.py = p.y; u.pz = p.z;
			u.hover = m_act[i].hover;
			m_faceShow[i] = u.face;
			bump();
			return;
		}
		m_stageAvaN = 0;
		for (int i = 0; i < m_b.nUnits && m_stageAvaN < MAX_UNITS; i++) {
			const Actor& a = m_act[i];
			if (a.avatar <= 0 || a.model < 0) continue;
			int seen = 0;
			for (int k = 0; k < m_stageAvaN; k++) {
				const Actor& b = m_act[m_stageAvaUnit[k]];
				if (b.model == a.model && b.avatar == a.avatar && b.bust == a.bust) { seen = 1; break; }
			}
			if (!seen) m_stageAvaUnit[m_stageAvaN++] = i;
		}
		m_stageLoadNeed = m_stageLoadHave + m_stageAvaN + 2;
		m_stageLoadStep = 5;
		m_stageLoadI = 0;
		m_stageAvaPass = 0;
		bump();
		return;
	}
	if (m_stageLoadStep == 5) {
		DrawParams dp = {};
		M4 ident = MIdent();
		auto drawOne = [&](int ui) {
			if (ui < 0 || ui >= m_b.nUnits) return;
			Actor& a = m_act[ui];
			if (a.avatar <= 0 || a.model < 0) return;
			if (!a.poseValid || a.poseFrame != m_r.m_frame) ActorPose(a, m_lib, m_r);
			m_r.DrawAvatar(a.model, a.avatar, a.bust, a.pose, ident, dp, NULL);
		};
		if (m_stageAvaPass == 0) {
			for (int k = 0; k < m_stageAvaN; k++) drawOne(m_stageAvaUnit[k]);
			m_stageAvaPass = 1;
			m_stageLoadI = 0;
			bump();
			return;
		}
		if (m_stageLoadI < m_stageAvaN) {
			int ui = m_stageAvaUnit[m_stageLoadI++];
			int model[1] = { m_act[ui].model };
			int ava[1] = { m_act[ui].avatar };
			int cup[1] = { m_act[ui].bust };
			int pend = m_r.CountPendingAvatars(1, model, ava, cup);
			m_r.BeginAvaBatch(pend > 0 ? pend : 1);
			m_r.SetAvaBuildOnly(TRUE);
			drawOne(ui);
			m_r.SetAvaBuildOnly(FALSE);
			bump();
			return;
		}
		{
			int model[MAX_UNITS], ava[MAX_UNITS], cup[MAX_UNITS], n = 0;
			for (int k = 0; k < m_stageAvaN && n < MAX_UNITS; k++) {
				const Actor& a = m_act[m_stageAvaUnit[k]];
				model[n] = a.model; ava[n] = a.avatar; cup[n] = a.bust; n++;
			}
			int pend = n > 0 ? m_r.CountPendingAvatars(n, model, ava, cup) : 0;
			if (pend > 0 && m_stageAvaPass < 12) {
				m_stageAvaPass++;
				m_stageLoadI = 0;
				return;
			}
		}
		m_r.m_avaLoading = 0;
		InvalidatePortraits();
		m_stageLoadHave = m_stageLoadNeed;
		m_stageGate = 3;
		m_stageGateT = 0;
		TacSfx(TS_START);
		return;
	}
}

void Game::ApplyStageStart(int stage)
{
	CharData chars[MAX_PARTY];
	int idx[MAX_PARTY];
	int n = 0;
	int cap = PartyCap();
	m_ordSnapN = 0;
	m_ordLeave = -1;
	for (int i = 0; i < cap; i++) {
		int r = m_save.party[i];
		if (r < 0 || !m_save.roster[r].used) continue;
		chars[n] = m_save.roster[r];
		idx[n] = r;
		n++;
	}
	if (!n) return;
	stage = Clampi(stage, 1, TAC_STAGE_ABS);
	RollMapSeed(stage, FALSE);
	DWORD seed = m_mapSeed;
	SetupBattle(m_b, stage, seed, chars, idx, n, m_themeSel);
	memset(m_seen, 0, sizeof(m_seen));
	VeilInvalidate();
	m_fieldClock = 0.f;
	m_wave = 0.f;
	m_faultPulse = 0.f;
	m_waveStr = m_waveH = m_waveHit = m_waveDir = 0;
	m_warpOn = 0; m_warpT = 0.f;
	if (!TacHasVar(m_b, TAC_VAR_MIST) && !TacHasVar(m_b, TAC_VAR_RAID) && (m_homeWx >= 0 || m_homeHr >= 0)) {
		int wx = m_homeWx >= 0 ? m_homeWx : TacWx(m_b.weather);
		int hr = m_homeHr >= 0 ? m_homeHr : TacHour(m_b.weather);
		m_b.weather = TacPackSky(wx, hr);
	}
	m_importBind = 0;
	memset(m_act, 0, sizeof(m_act));
	for (int i = 0; i < MAX_UNITS; i++) m_act[i].model = -1;
	memset(m_gust, 0, sizeof(m_gust));
	memset(m_debris, 0, sizeof(m_debris));
	m_aeolAcc = 0;
	memset(m_hurtT, 0, sizeof(m_hurtT));
	memset(m_lungeY, 0, sizeof(m_lungeY));
	m_hitScreenT = m_critScreenT = m_fairyScreenT = m_fairyFxT = 0.f;
	m_fairyGhost = 0;
	m_fairyGhostT = m_fairyGhostDur = 0;
	ResetGroundMarks(FALSE);
	m_gustHN = 0;
	m_gustCool = 2.5f;
	m_battleStage = stage;
	m_logN = 0;
	for (int i = 0; i < m_b.nUnits; i++) {
		Unit& u = m_b.u[i];
		V3 p = UnitGroundPos(u);
		u.px = p.x; u.py = p.y; u.pz = p.z;
		u.hpShow = (float)u.hp;
		u.dissolve = 0; u.flash = 0; u.hover = 0;
		m_faceShow[i] = u.face;
		m_dispHp[i] = (float)u.hp;
		m_dieT[i] = -1;
		m_expGain[i] = 0;
		m_lunge[i] = 0;
	}
	for (int s = 0; s < Renderer::PORTRAIT_N; s++) { m_portraitWant[s] = 0; m_ptSlotUnit[s] = -1; }
	for (int i = 0; i < MAX_UNITS; i++) m_ptForUnit[i] = -1;
	InvalidatePortraits();
	m_resultN = n;
	for (int i = 0; i < n; i++) { m_resultRoster[i] = idx[i]; m_resultLv0[i] = chars[i].lv; m_resultExp[i] = 0; }
	// カメラ: 自軍の背後から敵方向を見る（斜め 45 度へ寄せる）
	float px = 0, pz = 0, ex = 0, ez = 0;
	for (int i = 0; i < m_b.map.nP && i < 5; i++) { px += m_b.map.pStartX[i]; pz += m_b.map.pStartZ[i]; }
	px /= max(1, min(5, m_b.map.nP)); pz /= max(1, min(5, m_b.map.nP));
	if (m_b.map.nE > 0) { ex = (float)m_b.map.eStartX[0]; ez = (float)m_b.map.eStartZ[0]; }
	else { ex = px; ez = pz; }
	float yaw = atan2f(px - ex, pz - ez);
	yaw = floorf((yaw - PI * .25f) / (PI * .5f) + .5f) * (PI * .5f) + PI * .25f;
	m_camYaw = yaw - PI * .5f;
	m_camYawGoal = yaw;
	m_camPitch = .92f;
	m_zoomHold = FALSE;
	m_wheelSign = 0;
	m_camDist = 42.f;
	m_camDistGoal = 42.f;
	m_zoomDist = 18.f;
	m_camGoal = v3(px + .5f, m_b.map.StandY((int)px, (int)pz), pz + .5f);
	// 自軍から一番遠い敵拠点を起点に、引いたまま自軍まで滑らせる。
	{
		m_surveyN = 0;
		float best = 0.f;
		int bx = (int)px, bz = (int)pz;
		for (int g = 0; g < m_b.map.nGrp; g++) {
			float dx = m_b.map.grp[g].ax + .5f - px, dz = m_b.map.grp[g].az + .5f - pz;
			float d = dx * dx + dz * dz;
			if (d > best) { best = d; bx = m_b.map.grp[g].ax; bz = m_b.map.grp[g].az; }
		}
		if (best < 16.f) {
			for (int i = 0; i < m_b.nUnits; i++) {
				const Unit& eu = m_b.u[i];
				if (!eu.alive || eu.team != TEAM_ENEMY) continue;
				float dx = eu.px - px, dz = eu.pz - pz;
				float d = dx * dx + dz * dz;
				if (d > best) { best = d; bx = eu.x; bz = eu.z; }
			}
		}
		if (best >= 16.f && Map::In(bx, bz)) {
			m_surveyPt[0] = v3(bx + .5f, m_b.map.StandY(bx, bz), bz + .5f);
			m_surveyPt[1] = m_camGoal;
			m_surveyN = 2;
		}
	}
	m_camTarget = m_surveyN > 0 ? m_surveyPt[0] : m_camGoal;
	m_camPan = v3(0, 0, 0);
	m_parts.clear();
	m_popups.clear();
	m_banners.clear();
	m_deferPopups.clear();
	ClearRipples();
	memset(m_cover, 0, sizeof(m_cover));
	m_wxMesh = 0;
	m_wxEventT = m_rng.F(4.f, 9.f);
	m_wxShiftT = m_rng.F(26.f, 42.f);
	m_boltT = 0; m_boltMag = 0;
	m_quakeT = 0; m_quakeMag = 0; m_quakeAcc = 0;
	m_hailBurstT = 0; m_hailAcc = 0;
	m_wxFlash = 0;
	m_seqCut = FALSE;
	m_cutStage = 0;
	m_bossDown = 0;
	m_victory = 0;
	m_bgmTick = 0;
	m_bgmWatch = -1;
	m_bgmHoldWin = 0;
	m_bgmHoldDanger = 0;
	m_cur = -1;
	m_curDeck0 = 0;
	m_cLayer = 0;
	m_turnOpen = FALSE;
	m_lastTeam = -1;
	m_hoverUnit = -1;
	m_lvqN = m_lvqCur = 0;
	m_promoAsk = 0;
	m_menuConfirm = 0;
	m_proj.active = 0;
	m_screen = SC_BATTLE;
	m_phase = PH_INTRO;
	m_phaseT = 0;
	memset(m_ovMove, 0, sizeof(m_ovMove));
	memset(m_ovAtk, 0, sizeof(m_ovAtk));
	memset(m_ovThreat, 0, sizeof(m_ovThreat));
	wchar_t t[96], sub[160], mixName[80];
	int title = 0;
	DWORD titleCol = RGBA8(255, 226, 150);
	mixName[0] = 0;
	int mixOn = TacSweepBits(m_b.sweep) > 1;
	if (mixOn) {
		int mask = TacSweepMask(m_b.sweep);
		for (int k = 1; k < TAC_VAR_COUNT; k++) {
			if ((mask & (1 << k)) == 0) continue;
			int id = 0;
			switch (k) {
			case TAC_VAR_SWEEP: id = TX_BT_SWEEP; break;
			case TAC_VAR_REMNANT: id = TX_BT_REMNANT; break;
			case TAC_VAR_BOSS: id = TX_BT_BOSSMAP; break;
			case TAC_VAR_SCAR: id = TX_BT_SCAR; break;
			case TAC_VAR_MIST: id = TX_BT_MIST; break;
			case TAC_VAR_RAID: id = TX_BT_RAID; break;
			case TAC_VAR_AMBUSH: id = TX_BT_AMBUSH; break;
			case TAC_VAR_TWIN: id = TX_BT_TWIN; break;
			case TAC_VAR_VAULT: id = TX_BT_VAULT; break;
			case TAC_VAR_BLESS: id = TX_BT_BLESS; break;
			case TAC_VAR_RAGE: id = TX_BT_RAGE; break;
			case TAC_VAR_RING: id = TX_BT_RING; break;
			case TAC_VAR_FALL: id = TX_BT_FALL; break;
			case TAC_VAR_FLOOD: id = TX_BT_FLOOD; break;
			case TAC_VAR_WAVE: id = TX_BT_WAVE; break;
			case TAC_VAR_VEIL: id = TX_BT_VEIL; break;
			case TAC_VAR_DUST: id = TX_BT_DUST; break;
			case TAC_VAR_FAULT: id = TX_BT_FAULT; break;
			case TAC_VAR_FROST: id = TX_BT_FROST; break;
			case TAC_VAR_GRAV: id = TX_BT_GRAV; break;
			case TAC_VAR_RECOIL: id = TX_BT_RECOIL; break;
			}
			if (!id) continue;
			wchar_t sh[24];
			wcsncpy_s(sh, TT(id), _TRUNCATE);
			wchar_t* cut = wcsstr(sh, L"ステージ");
			if (cut) *cut = 0;
			if (mixName[0]) wcscat_s(mixName, L"＋");
			wcscat_s(mixName, sh);
		}
		wcscat_s(mixName, L"マップ");
		title = TX_BT_MIX_HELP;
		titleCol = RGBA8(230, 210, 150);
	} else if (TacHasVar(m_b, TAC_VAR_SWEEP)) { title = TX_BT_SWEEP; titleCol = RGBA8(150, 220, 170); }
	else if (TacHasVar(m_b, TAC_VAR_REMNANT)) { title = TX_BT_REMNANT; titleCol = RGBA8(220, 190, 120); }
	else if (TacHasVar(m_b, TAC_VAR_BOSS)) { title = TX_BT_BOSSMAP; titleCol = RGBA8(255, 170, 90); }
	else if (TacHasVar(m_b, TAC_VAR_SCAR)) { title = TX_BT_SCAR; titleCol = RGBA8(220, 140, 140); }
	else if (TacHasVar(m_b, TAC_VAR_MIST)) { title = TX_BT_MIST; titleCol = RGBA8(180, 200, 220); }
	else if (TacHasVar(m_b, TAC_VAR_RAID)) { title = TX_BT_RAID; titleCol = RGBA8(160, 170, 230); }
	else if (TacHasVar(m_b, TAC_VAR_AMBUSH)) { title = TX_BT_AMBUSH; titleCol = RGBA8(230, 160, 90); }
	else if (TacHasVar(m_b, TAC_VAR_TWIN)) { title = TX_BT_TWIN; titleCol = RGBA8(230, 120, 160); }
	else if (TacHasVar(m_b, TAC_VAR_VAULT)) { title = TX_BT_VAULT; titleCol = RGBA8(230, 200, 90); }
	else if (TacHasVar(m_b, TAC_VAR_BLESS)) { title = TX_BT_BLESS; titleCol = RGBA8(160, 220, 190); }
	else if (TacHasVar(m_b, TAC_VAR_RAGE)) { title = TX_BT_RAGE; titleCol = RGBA8(255, 90, 50); }
	else if (TacHasVar(m_b, TAC_VAR_RING)) { title = TX_BT_RING; titleCol = RGBA8(255, 170, 70); }
	else if (TacHasVar(m_b, TAC_VAR_FALL)) { title = TX_BT_FALL; titleCol = RGBA8(180, 140, 110); }
	else if (TacHasVar(m_b, TAC_VAR_FLOOD)) { title = TX_BT_FLOOD; titleCol = RGBA8(80, 160, 230); }
	else if (TacHasVar(m_b, TAC_VAR_WAVE)) { title = TX_BT_WAVE; titleCol = RGBA8(60, 140, 220); }
	else if (TacHasVar(m_b, TAC_VAR_VEIL)) { title = TX_BT_VEIL; titleCol = RGBA8(210, 180, 130); }
	else if (TacHasVar(m_b, TAC_VAR_DUST)) { title = TX_BT_DUST; titleCol = RGBA8(190, 160, 100); }
	else if (TacHasVar(m_b, TAC_VAR_FAULT)) { title = TX_BT_FAULT; titleCol = RGBA8(210, 170, 110); }
	else if (TacHasVar(m_b, TAC_VAR_FROST)) { title = TX_BT_FROST; titleCol = RGBA8(170, 220, 255); }
	else if (TacHasVar(m_b, TAC_VAR_GRAV)) { title = TX_BT_GRAV; titleCol = RGBA8(160, 140, 190); }
	else if (TacHasVar(m_b, TAC_VAR_RECOIL)) { title = TX_BT_RECOIL; titleCol = RGBA8(230, 180, 90); }
	else if (m_b.stampede) { title = TX_BT_STAMPEDE; titleCol = RGBA8(255, 150, 70); }
	else if (MapIsSpiral(m_b.map)) { title = TX_BT_SPIRAL; titleCol = RGBA8(140, 210, 230); }
	if (title) {
		if (mixOn) wcsncpy_s(t, mixName, _TRUNCATE);
		else swprintf_s(t, L"%s", TT(title));
		wchar_t sn[48];
		StageCaption(stage, sn, 48);
		wchar_t extra[96] = L"";
		if (m_b.stampede && title != TX_BT_STAMPEDE) wcscpy_s(extra, TT(TX_BT_STAMPEDE));
		if (MapIsSpiral(m_b.map) && title != TX_BT_SPIRAL) {
			if (extra[0]) wcscat_s(extra, L"  —  ");
			wcscat_s(extra, TT(TX_BT_SPIRAL));
		}
		if (extra[0])
			swprintf_s(sub, L"%s  —  %s  —  %s", sn, TT(ThemeNameTx(m_b.map.theme)), extra);
		else
			swprintf_s(sub, L"%s  —  %s", sn, TT(ThemeNameTx(m_b.map.theme)));
	} else {
		StageCaption(stage, t, 64);
		swprintf_s(sub, L"%s  —  %s", TT(ThemeNameTx(m_b.map.theme)), TT(TX_BT_GOAL));
	}
	AddBanner(t, sub, titleCol, 0, title ? 6.2f : 2.4f, MSG_DEPTH);
}

static int NextJobGate(int lv)
{
	for (int t = 1; t < 12; t++) {
		int g = PromoteLevel(t);
		if (g > lv) return g;
	}
	return TAC_LV_MAX;
}

// 次の転職レベル（15、35、…）までを1枚にまとめる。経験値が尽きれば途中で止まる。
static void BurstToGate(Unit& u, int unitIndex, Rng& rng, long long& pool, LevelUpInfo* q, int& qn, int qcap)
{
	int guard = 0;
	while (pool >= ExpToNext(u.ch.lv) && u.ch.lv < TAC_LV_MAX && guard < TAC_LV_MAX) {
		int gate = NextJobGate(u.ch.lv);
		if (gate <= u.ch.lv) break;
		LevelUpInfo* Lp = NULL;
		if (q && qn < qcap) {
			Lp = &q[qn++];
			memset(Lp, 0, sizeof(*Lp));
			Lp->unit = unitIndex;
			Lp->oldLv = u.ch.lv;
			Lp->newLv = u.ch.lv;
		}
		int stepped = 0;
		while (pool >= ExpToNext(u.ch.lv) && u.ch.lv < gate && u.ch.lv < TAC_LV_MAX && guard < TAC_LV_MAX) {
			pool -= ExpToNext(u.ch.lv);
			int gains[S_COUNT];
			memset(gains, 0, sizeof(gains));
			int learned[4];
			int nLearn = CharLevelUp(u.ch, rng, gains, learned, 4);
			if (Lp) {
				for (int s = 0; s < S_COUNT; s++) Lp->gains[s] += gains[s];
				for (int k = 0; k < nLearn && Lp->nLearned < 4; k++) Lp->learned[Lp->nLearned++] = learned[k];
				Lp->newLv = u.ch.lv;
			}
			u.hp = min(u.ch.stat[S_HP], u.hp + gains[S_HP]);
			u.mp = min(u.ch.stat[S_MP], u.mp + gains[S_MP]);
			u.levelsGained++;
			stepped++;
			guard++;
		}
		if (!stepped) break;
	}
	if (u.ch.lv < TAC_LV_MAX || pool <= 0) return;
	unsigned __int64 past = CharTrueLv(u.ch);
	int extra = 0;
	while (extra < 8 && past < ~0ull) {
		unsigned __int64 need = ExpToNextU(past);
		if (need < 1ull || (unsigned __int64)pool < need) break;
		pool -= (long long)need;
		past++;
		extra++;
	}
	if (past > (unsigned __int64)TAC_LV_MAX) CharSetTrueLv(u.ch, past);
}

void Game::EndBattle(int victory)
{
	TacClearFieldRules();
	TacFrostReset();
	for (int i = 0; i < m_b.nUnits; i++) {
		Unit& u = m_b.u[i];
		if (u.team != TEAM_PLAYER) continue;
		if (u.rosterIdx < 0 || u.rosterIdx >= MAX_ROSTER) continue;
		if (victory) {
			unsigned __int64 stNeed = ExpRewardBaseU((unsigned __int64)max(1, m_battleStage <= TAC_STAGE_EX ? m_battleStage : TAC_STAGE_EX));
			long long dynBonus = (long long)(stNeed * 26ull / 100ull);
			long long floorBonus = (long long)m_battleStage * 50LL;
			long long bonus64 = dynBonus > floorBonus ? dynBonus : floorBonus;
			if (bonus64 > 2000000000LL) bonus64 = 2000000000LL;
			int bonus = (int)bonus64;
			if (bonus > 0) {
				long long pool = (long long)u.ch.exp + bonus;
				BurstToGate(u, i, m_rng, pool, m_lvq, m_lvqN, MAX_PARTY * 4);
				if (pool > 2147483647LL) pool = 2147483647LL;
				u.ch.exp = (int)pool;
				long long acc = (long long)m_expGain[i] + bonus;
				if (acc > 2147483647LL) acc = 2147483647LL;
				m_expGain[i] = (int)acc;
			}
		}
		CharData c = u.ch;
		CharGrantReached(c);
		c.used = 1;
		c.battles++;
		m_save.roster[u.rosterIdx] = c;
		CraftSaveUnit(u);
		for (int k = 0; k < m_resultN; k++) if (m_resultRoster[k] == u.rosterIdx) m_resultExp[k] = m_expGain[i];
	}
	if (victory) {
		m_save.stageCleared = max(m_save.stageCleared, m_battleStage);
		m_save.stageSel = Clampi(m_battleStage + 1, 1, StagePlayMax(m_save.stageCleared));
		// 選んだ地図での開始はその戦闘だけ。クリアしたら地形・天候・時刻の固定を外し、次はランダムに戻す。
		m_themeSel = -1;
		m_homeWx = -1;
		m_homeHr = -1;
		m_save.spare[6] = 0;
		m_save.spare[7] = 0;
		m_save.spare[8] = 0;
		m_mapSeed = 0;
		m_mapSeedStage = -1;
		DropSuspend(0);
	}
	Persist();
	m_victory = victory;
	m_seqCut = FALSE;
	m_showBuilt = FALSE;
	BuildShowcase();
	for (int s = 0; s < Renderer::PORTRAIT_N; s++) m_portraitWant[s] = s < MAX_ROSTER ? s + 1 : 0;
	InvalidatePortraits();
	m_parts.clear();
	m_popups.clear();
	m_banners.clear();
	m_screen = SC_RESULT;
	m_focusId = victory ? 700 : 701;
	m_zoomHold = FALSE;
	m_wheelSign = 0;
	m_camDistGoal = m_camDist = m_zoomDist = 9.f;
	m_camPitch = .5f;
}

static unsigned char s_veilShow[MAPN][MAPN];
static int s_veilSerial = 1;
static int s_veilBuilt = 0;
void VeilInvalidate() { s_veilSerial++; }

BOOL Game::VeilShows(int x, int z) const
{
	if (!TacHasVar(m_b, TAC_VAR_VEIL)) return TRUE;
	if (!Map::In(x, z)) return FALSE;
	if (s_veilBuilt != s_veilSerial) {
		float front = (m_fieldClock - 3.f) * 1.7f;
		static const int dd[4][2] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } };
		for (int zz = 0; zz < MAPN; zz++) for (int xx = 0; xx < MAPN; xx++) {
			int show = 0;
			if (m_seen[zz][xx] || m_ovMove[zz][xx] || m_ovAtk[zz][xx]) show = 1;
			else {
				for (int k = 0; k < 4; k++) {
					int nx = xx + dd[k][0], nz = zz + dd[k][1];
					if (Map::In(nx, nz) && (m_ovMove[nz][nx] || m_ovAtk[nz][nx])) { show = 1; break; }
				}
			}
			if (!show) {
				if (front <= 0.f) show = 1;
				else {
					int rim = min(min(xx, MAPN - 1 - xx), min(zz, MAPN - 1 - zz));
					show = ((float)rim > front) ? 1 : 0;
				}
			}
			s_veilShow[zz][xx] = (unsigned char)show;
		}
		for (int i = 0; i < m_b.nUnits; i++) {
			const Unit& p = m_b.u[i];
			if (!p.alive || p.team != TEAM_PLAYER) continue;
			int s = UnitSpan(p);
			if (s < 1) s = 1;
			for (int dz = 0; dz < s; dz++) for (int dx = 0; dx < s; dx++) {
				int px = p.x + dx, pz = p.z + dz;
				if (Map::In(px, pz)) s_veilShow[pz][px] = 1;
			}
		}
		s_veilBuilt = s_veilSerial;
	}
	return s_veilShow[z][x] != 0;
}

BOOL Game::FieldHides(int ui) const
{
	if (ui < 0 || ui >= m_b.nUnits) return FALSE;
	const Unit& u = m_b.u[ui];
	if (!u.alive || u.hp <= 0 || u.team != TEAM_ENEMY) return FALSE;
	if (TacHasVar(m_b, TAC_VAR_VEIL)) return !VeilShows(u.x, u.z);
	if (!TacHasVar(m_b, TAC_VAR_DUST)) return FALSE;
	int best = 99;
	int s = UnitSpan(u);
	if (s < 1) s = 1;
	for (int i = 0; i < m_b.nUnits; i++) {
		const Unit& p = m_b.u[i];
		if (!p.alive || p.team != TEAM_PLAYER) continue;
		int sp = UnitSpan(p);
		if (sp < 1) sp = 1;
		for (int dz = 0; dz < s; dz++) for (int dx = 0; dx < s; dx++)
			for (int pz = 0; pz < sp; pz++) for (int px = 0; px < sp; px++) {
				int d = max(abs((u.x + dx) - (p.x + px)), abs((u.z + dz) - (p.z + pz)));
				if (d < best) best = d;
			}
	}
	return best > 4;
}

void Game::CommitCollapse()
{
	if (!TacHasVar(m_b, TAC_VAR_FALL)) return;
	if (m_phase == PH_MOVING || m_phase == PH_E_MOVE) return;
	static unsigned char keep[MAPN][MAPN];
	memset(keep, 0, sizeof(keep));
	for (int i = 0; i < m_b.nUnits; i++) {
		const Unit& u = m_b.u[i];
		if (!u.alive) continue;
		int s = UnitSpan(u);
		if (s < 1) s = 1;
		for (int dz = 0; dz < s; dz++) for (int dx = 0; dx < s; dx++) {
			int x = u.x + dx, z = u.z + dz;
			if (Map::In(x, z)) keep[z][x] = 1;
		}
	}
	auto stepOk = [&](int x, int z) -> int {
		if (!Map::In(x, z)) return 0;
		const Cell& c = m_b.map.At(x, z);
		int n = CellLayN(c);
		for (int L = 0; L < n; L++) {
			int tr = LayerTr(c, L);
			if (tr == T_VOID || tr == T_CHASM || tr == T_WATER || tr == T_LAVA) continue;
			if (TerrainInfo(tr).costFoot >= 99) continue;
			return 1;
		}
		return 0;
	};
	int boss = -1, bossD = 9999;
	for (int i = 0; i < m_b.nUnits; i++) {
		const Unit& u = m_b.u[i];
		if (!u.alive || u.team != TEAM_ENEMY || !u.boss) continue;
		int d = 0;
		for (int p = 0; p < m_b.nUnits; p++) if (m_b.u[p].alive && m_b.u[p].team == TEAM_PLAYER)
			d += abs(m_b.u[p].x - u.x) + abs(m_b.u[p].z - u.z);
		if (d < bossD) { bossD = d; boss = i; }
	}
	if (boss >= 0) {
		static int q[MAPN * MAPN], par[MAPN * MAPN];
		memset(par, 0xFF, sizeof(par));
		int qh = 0, qt = 0;
		for (int i = 0; i < m_b.nUnits; i++) {
			const Unit& u = m_b.u[i];
			if (!u.alive || u.team != TEAM_PLAYER) continue;
			if (!stepOk(u.x, u.z)) continue;
			int id = u.z * MAPN + u.x;
			if (par[id] != -2 && par[id] < 0) {
				par[id] = -2;
				if (qt < MAPN * MAPN) q[qt++] = id;
			}
		}
		int hit = -1;
		static const int dx[4] = { 1, -1, 0, 0 }, dz[4] = { 0, 0, 1, -1 };
		while (qh < qt) {
			int id = q[qh++];
			int x = id % MAPN, z = id / MAPN;
			if (x >= m_b.u[boss].x && z >= m_b.u[boss].z && x < m_b.u[boss].x + UnitSpan(m_b.u[boss]) && z < m_b.u[boss].z + UnitSpan(m_b.u[boss])) {
				hit = id;
				break;
			}
			for (int k = 0; k < 4; k++) {
				int nx = x + dx[k], nz = z + dz[k];
				if (!stepOk(nx, nz)) continue;
				int nid = nz * MAPN + nx;
				if (par[nid] != -1) continue;
				par[nid] = id;
				if (qt < MAPN * MAPN) q[qt++] = nid;
			}
		}
		while (hit >= 0) {
			keep[hit / MAPN][hit % MAPN] = 1;
			if (par[hit] < 0) break;
			hit = par[hit];
		}
	}
	int cx[160], cz[160], nc = 0, seen = 0;
	for (int z = 1; z < MAPN - 1; z++) for (int x = 1; x < MAPN - 1; x++) {
		if (keep[z][x] || !stepOk(x, z)) continue;
		const Cell& c = m_b.map.At(x, z);
		if (c.gimm || c.t == T_DOOR) continue;
		seen++;
		if (nc < 160) { cx[nc] = x; cz[nc] = z; nc++; }
		else if (m_rng.Range(0, seen) == 0) {
			int k = m_rng.Range(0, nc - 1);
			cx[k] = x; cz[k] = z;
		}
	}
	int want = 5;
	int fell = 0;
	for (int n = 0; n < nc && fell < want; n++) {
		int j = m_rng.Range(n, nc - 1);
		int tx = cx[j], tz = cz[j];
		cx[j] = cx[n]; cz[j] = cz[n];
		Cell& c = m_b.map.At(tx, tz);
		int top = CellLayN(c) - 1;
		if (top < 0) continue;
		float y0 = m_b.map.WalkY(tx, tz, top);
		float sink = -40.f;
		if (c.nLay > 1 && top > 0) {
			int lowTr = LayerTr(c, top - 1);
			if (lowTr != T_VOID && lowTr != T_CHASM) sink = m_b.map.WalkY(tx, tz, top - 1);
			c.nLay = (BYTE)(c.nLay - 1);
		} else {
			c.t = T_VOID;
			c.prop = 0;
		}
		SpawnSlab(tx + 0.5f, y0 + 0.04f, tz + 0.5f, sink);
		StampGroundRing(tx + 0.5f, tz + 0.5f, 0.58f, 0.75f, 0, FALSE);
		SpawnDebris(v3(tx + 0.5f, y0 + 0.12f, tz + 0.5f), v3(0, 2.2f, 0), 0, 5, 0.22f, RGBA8(146, 128, 102));
		Burst(v3(tx + 0.5f, y0 + 0.2f, tz + 0.5f), 12, 1.4f, 0.06f, 0.52f, 0.65f, 0.57f, 0.46f, 0, 1, 2.5f, 0.3f, 0.9f);
		fell++;
	}
	if (fell > 0) {
		TacSfx(TS_FALL);
		m_r.BuildTerrain(m_b.map);
		MapSpiralForget();
		m_shake = max(m_shake, 0.68f);
		m_quakeT = max(m_quakeT, 0.52f);
		m_quakeMag = max(m_quakeMag, 0.45f);
	}
}

void Game::CommitFault()
{
	if (!TacHasVar(m_b, TAC_VAR_FAULT)) return;
	if (m_phase == PH_MOVING || m_phase == PH_E_MOVE) return;
	int ox = 0, oz = 0;
	if (TacCommitFault(m_b, m_rng, &ox, &oz) < 2) return;
	for (int i = 0; i < m_b.nUnits; i++) {
		Unit& u = m_b.u[i];
		if (!u.alive) continue;
		if (!LayerOn(m_b.map.At(u.x, u.z), u.deck)) u.deck = 0;
		V3 p = UnitGroundPos(u);
		u.px = p.x; u.py = p.y; u.pz = p.z;
	}
	m_r.BuildTerrain(m_b.map);
	MapSpiralForget();
	m_shake = max(m_shake, 0.72f);
	m_quakeT = max(m_quakeT, 0.48f);
	m_quakeMag = max(m_quakeMag, 0.4f);
	m_faultPulse = 1.f;
	float y = Map::In(ox, oz) ? m_b.map.WalkY(ox, oz, 0) : 0.f;
	Burst(v3((float)ox + 0.5f, y + 0.4f, (float)oz + 0.5f), 16, 2.2f, 0.08f, 0.5f, 0.72f, 0.58f, 0.4f, 0, 1, 2.2f, 0.4f, 0.8f);
	SpawnDebris(v3((float)ox + 0.5f, y + 0.2f, (float)oz + 0.5f), v3(0, 1.6f, 0), 0, 6, 0.2f, RGBA8(150, 130, 100));
	AddBanner(TT(TX_BT_FAULT), NULL, RGBA8(220, 180, 120), 1, 1.1f, MSG_BLUR);
}

static int FloodCeiling(const Map& m);
float TacFloodSurfaceY(const Battle& b);

void Game::TickField(float dt)
{
	m_fieldClock += dt;
	if (m_faultPulse > 0.f) m_faultPulse = max(0.f, m_faultPulse - dt * 0.85f);
	if (TacHasVar(m_b, TAC_VAR_VEIL)) {
		for (int i = 0; i < m_b.nUnits; i++) {
			const Unit& u = m_b.u[i];
			if (!u.alive || u.team != TEAM_PLAYER) continue;
			int s = UnitSpan(u);
			if (s < 1) s = 1;
			for (int dz = 0; dz < s; dz++) for (int dx = 0; dx < s; dx++) {
				int x = u.x + dx, z = u.z + dz;
				if (Map::In(x, z)) m_seen[z][x] = 1;
			}
		}
		BOOL mine = m_cur >= 0 && m_cur < m_b.nUnits && m_b.u[m_cur].team == TEAM_PLAYER;
		if (mine && (m_phase == PH_MOVING || m_phase == PH_P_MOVE)) {
			for (int i = 0; i < m_pathN; i++) {
				int x = PackX(m_path[i]), z = PackZ(m_path[i]);
				if (Map::In(x, z)) m_seen[z][x] = 1;
			}
		}
		if (mine && m_phase == PH_ACTION) {
			for (int z = 0; z < MAPN; z++) for (int x = 0; x < MAPN; x++) if (m_ovAtk[z][x]) m_seen[z][x] = 1;
		}
		VeilInvalidate();
		FillHideGreen();
	}
	const BOOL inCut = (m_seqCut && m_cutStage >= 1 && m_cutStage <= 3);
	const V3 focus = inCut ? v3(0.f, 0.4f, 0.f) : m_camTarget;
	if (m_wave > 0.f) {
		float prev = m_wave;
		m_wave = max(0.f, m_wave - dt);
		float prog = Clampf((1.65f - m_wave) / 1.65f, 0.f, 1.f);
		m_wxFlash = max(m_wxFlash, sinf(prog * 3.1415926f) * 0.45f);
		m_wxFlashCol[0] = 0.62f; m_wxFlashCol[1] = 0.82f; m_wxFlashCol[2] = 1.f;
		m_shake = max(m_shake, 0.38f);
		if (m_parts.size() < 3400 && ((int)(m_wave * 30.f) != (int)(prev * 30.f))) {
			if (inCut) {
				for (int k = 0; k < 5; k++) {
					V3 sp = v3(m_rng.F(-4.5f, 4.5f), m_rng.F(0.4f, 2.2f), m_rng.F(-4.5f, 4.5f));
					Burst(sp, 4, 3.2f, 0.09f, 0.55f, 0.82f, 0.94f, 1.f, 0, 1, 5.f, 0.9f, 1.3f);
				}
			} else {
				float front = -8.f + prog * (MAPN + 16.f);
				int dir = m_waveDir & 3;
				for (int k = 0; k < 7; k++) {
					float lat = m_camTarget.x + m_rng.F(-16.f, 16.f);
					if (dir < 2) lat = m_camTarget.z + m_rng.F(-16.f, 16.f);
					V3 sp = (dir == 0) ? v3(front, m_camTarget.y + 1.5f, lat)
						: (dir == 1 ? v3(MAPN - front, m_camTarget.y + 1.5f, lat)
						: (dir == 2 ? v3(lat, m_camTarget.y + 1.5f, front) : v3(lat, m_camTarget.y + 1.5f, MAPN - front)));
					Burst(sp, 4, 3.2f, 0.10f, 0.60f, 0.80f, 0.94f, 1.f, 0, 1, 5.2f, 0.9f, 1.4f);
				}
			}
		}
		if (m_waveHit == 0 && prev > 0.82f && m_wave <= 0.82f) {
			m_waveHit = 1;
			int rad = m_waveStr;
			if (m_waveStr <= 3) rad = (m_waveStr <= 1) ? 1 : 2;
			else if (m_waveStr >= 8) rad = 80;
			for (int i = 0; i < m_b.nUnits; i++) {
				Unit& u = m_b.u[i];
				if (!u.alive) continue;
				if (MapIsSpiral(m_b.map) && Map::In(u.x, u.z)) {
					const Cell& c = m_b.map.At(u.x, u.z);
					int L = u.deck;
					if (!LayerOn(c, L)) L = 0;
					if (LayerHt(c, L) > m_waveH) continue;
				}
				int ox = u.x, oz = u.z;
				int nx = ox, nz = oz, found = 0;
				for (int t = 0; t < 48 && !found; t++) {
					int x = (rad >= 80) ? m_rng.Range(1, MAPN - 2) : ox + m_rng.Range(-rad, rad);
					int z = (rad >= 80) ? m_rng.Range(1, MAPN - 2) : oz + m_rng.Range(-rad, rad);
					if (!Map::In(x, z)) continue;
					if (rad < 80 && max(abs(x - ox), abs(z - oz)) < 1) continue;
					int s = UnitSpan(u);
					if (s < 1) s = 1;
					int ok = 1;
					int mt = UnitMoveType(u);
					for (int dz = 0; dz < s && ok; dz++) for (int dx = 0; dx < s && ok; dx++) {
						int xx = x + dx, zz = z + dz;
						if (!Map::In(xx, zz)) { ok = 0; break; }
						for (int p = 0; p < m_b.nUnits; p++) {
							if (p == i || !m_b.u[p].alive) continue;
							int sp = UnitSpan(m_b.u[p]);
							if (sp < 1) sp = 1;
							if (xx >= m_b.u[p].x && zz >= m_b.u[p].z && xx < m_b.u[p].x + sp && zz < m_b.u[p].z + sp) ok = 0;
						}
						const Cell& c = m_b.map.At(xx, zz);
						int L = u.deck;
						if (!LayerOn(c, L)) L = 0;
						int tr = LayerTr(c, L);
						if (tr == T_VOID || tr == T_CHASM) ok = 0;
						else if (mt == MV_FLY) { if (!TerrainInfo(tr).flyOk) ok = 0; }
						else if (TerrainInfo(tr).costFoot >= 99) ok = 0;
					}
					if (ok) { nx = x; nz = z; found = 1; }
				}
				if (!found) continue;
				u.x = nx; u.z = nz;
				if (Map::In(nx, nz)) {
					const Cell& c = m_b.map.At(nx, nz);
					if (!LayerOn(c, u.deck)) u.deck = 0;
				}
				V3 np = UnitGroundPos(u);
				u.px = np.x; u.py = np.y; u.pz = np.z;
				Burst(v3(ox + 0.5f, u.py + 0.4f, oz + 0.5f), 12, 2.4f, 0.08f, 0.6f, 0.55f, 0.78f, 1.f, 0, 1, 4.f, 0.6f, 1.4f);
				Burst(v3(np.x, np.y + 0.35f, np.z), 10, 2.0f, 0.08f, 0.55f, 0.72f, 0.90f, 1.f, 1, 1, 3.5f, 0.8f, 1.0f);
			}
			m_b.RebuildOcc();
			m_ovDirty = TRUE;
			m_shake = max(m_shake, 1.15f);
		}
	}
	if (m_parts.size() > 3400) return;
	float camx = focus.x, camz = focus.z;
	const int tick8 = (int)(m_fieldClock * 8.f);
	const int prev8 = (int)((m_fieldClock - dt) * 8.f);
	const BOOL pulse8 = (tick8 != prev8);
	// 水没ステージ: 水中の味方・敵全員から浮力で揺れ昇る3D気泡ストリーム＋海中マリンスノー（バトル＆カットシーン共通）
	if (TacHasVar(m_b, TAC_VAR_FLOOD) && m_b.stampedeLine > 0 && pulse8) {
		const float surfWorld = TacFloodSurfaceY(m_b);
		const float surfLocal = inCut ? (surfWorld - m_cutAnchor.y) : surfWorld;
		for (int i = 0; i < m_b.nUnits; i++) {
			const Unit& u = m_b.u[i];
			if (!u.alive) continue;
			if (inCut && !CutFind(i, NULL, NULL)) continue;
			V3 upos = inCut ? ActorPos(i) : v3(u.px, u.py, u.pz);
			if (!inCut) {
				float dx = upos.x - camx, dz = upos.z - camz;
				if (dx * dx + dz * dz > 26.f * 26.f) continue;
			}
			float hh = m_act[i].height > 0.4f ? m_act[i].height : 1.3f;
			if (inCut && m_act[i].proc != 3 && hh > 1.32f) hh = 1.32f;
			float mouthY = upos.y + hh * 0.72f;
			if (mouthY >= surfLocal - 0.12f) continue;
			BOOL active = inCut || ((m_phase == PH_MOVING || m_phase == PH_E_MOVE) && m_moveUnit == i);
			if (!active && ((i + tick8) % 3) != 0) continue;
			int nb = active ? 2 : 1;
			for (int b = 0; b < nb && m_parts.size() < 3400; b++) {
				Particle q = {};
				q.p = v3(upos.x + m_rng.F(-0.22f, 0.22f), mouthY + m_rng.F(-0.15f, 0.12f), upos.z + m_rng.F(-0.22f, 0.22f));
				q.v = v3(m_rng.F(-0.18f, 0.18f), m_rng.F(0.65f, 1.25f), m_rng.F(-0.18f, 0.18f));
				float riseDist = max(0.35f, surfLocal - q.p.y);
				q.life = q.max = min(2.4f, riseDist / max(0.75f, q.v.y));
				q.size = m_rng.F(0.032f, 0.058f);
				q.size1 = q.size * 1.45f;
				q.r = 0.74f; q.g = 0.94f; q.b = 1.f; q.a = 0.88f;
				q.shape = 1; q.add = 1; q.grav = -0.85f; q.drag = 0.65f;
				q.wxHit = 0;
				m_parts.push_back(q);
			}
		}
		// 水中の浮遊プランクトン・光の粒
		for (int m = 0; m < 2 && m_parts.size() < 3400; m++) {
			float rx = inCut ? m_rng.F(-4.5f, 4.5f) : (camx + m_rng.F(-12.f, 12.f));
			float rz = inCut ? m_rng.F(-4.5f, 4.5f) : (camz + m_rng.F(-12.f, 12.f));
			float baseY = focus.y;
			if (!inCut && Map::In((int)rx, (int)rz)) baseY = m_b.map.WalkY((int)rx, (int)rz, 0);
			float ry = baseY + m_rng.F(0.25f, max(0.6f, min(3.2f, surfLocal - baseY - 0.15f)));
			if (ry < surfLocal - 0.08f)
				Burst(v3(rx, ry, rz), 1, 0.18f, 0.034f, 1.35f, 0.56f, 0.90f, 1.f, 0, 1, -0.12f, 0.f, 0.2f, 0.02f);
		}
	}
	if (TacHasVar(m_b, TAC_VAR_RAGE) && pulse8) {
		for (int i = 0; i < m_b.nUnits; i++) {
			const Unit& u = m_b.u[i];
			if (!u.alive || u.team != TEAM_ENEMY) continue;
			if (inCut && !CutFind(i, NULL, NULL)) continue;
			if (!inCut && ((i + tick8) % 2) != 0) continue;
			V3 upos = inCut ? ActorPos(i) : v3(u.px, u.py, u.pz);
			if (!inCut && ((upos.x - camx) * (upos.x - camx) + (upos.z - camz) * (upos.z - camz) > 26.f * 26.f)) continue;
			Burst(v3(upos.x, upos.y + m_act[i].height * 0.45f, upos.z), 3, 0.85f, 0.085f, 0.48f, 1.f, 0.26f, 0.08f, 5, 1, -0.9f, 0.8f, 1.2f);
		}
	}
	if ((TacHasVar(m_b, TAC_VAR_DUST) || TacHasVar(m_b, TAC_VAR_VEIL)) && pulse8) {
		float span = inCut ? 5.2f : 9.5f;
		float y = focus.y + m_rng.F(0.2f, 1.6f);
		Burst(v3(camx + m_rng.F(-span, span), y, camz + m_rng.F(-span, span)), 3, 1.55f, 0.068f, 0.85f, 0.86f, 0.74f, 0.48f, 0, 1, 0.15f, 1.7f, 0.25f);
	}
	if (TacHasVar(m_b, TAC_VAR_SCAR) && pulse8) {
		float span = inCut ? 4.2f : 11.f;
		float sx = camx + m_rng.F(-span, span), sz = camz + m_rng.F(-span, span);
		float sy = focus.y + 0.08f;
		if (!inCut && Map::In((int)sx, (int)sz) && m_b.map.At((int)sx, (int)sz).t != T_VOID)
			sy = m_b.map.WalkY((int)sx, (int)sz, 0) + 0.08f;
		Burst(v3(sx, sy, sz), 2, 0.65f, 0.048f, 0.85f, 1.f, 0.44f, 0.12f, 5, 1, -0.95f, 0.7f, 1.2f);
	}
	if (TacHasVar(m_b, TAC_VAR_BLESS) && pulse8) {
		float span = inCut ? 4.0f : 11.f;
		float sx = camx + m_rng.F(-span, span), sz = camz + m_rng.F(-span, span);
		float sy = focus.y + 0.35f;
		if (!inCut && Map::In((int)sx, (int)sz) && m_b.map.At((int)sx, (int)sz).t != T_VOID)
			sy = m_b.map.WalkY((int)sx, (int)sz, 0) + 0.35f;
		Burst(v3(sx, sy, sz), 2, 0.32f, 0.055f, 1.25f, 1.f, 0.94f, 0.68f, 2, 1, -0.45f, 0.f, 0.5f);
	}
	if (TacHasVar(m_b, TAC_VAR_FROST) && pulse8) {
		float span = inCut ? 4.2f : 10.5f;
		float sx = camx + m_rng.F(-span, span), sz = camz + m_rng.F(-span, span);
		float sy = focus.y + m_rng.F(0.3f, 1.8f);
		if (!inCut && Map::In((int)sx, (int)sz) && m_b.map.At((int)sx, (int)sz).t != T_VOID)
			sy = m_b.map.WalkY((int)sx, (int)sz, 0) + m_rng.F(0.25f, 1.6f);
		Burst(v3(sx, sy, sz), 2, 0.38f, 0.046f, 1.05f, 0.82f, 0.95f, 1.f, 7, 1, 0.35f, 0.f, -0.2f);
	}
	if (TacHasVar(m_b, TAC_VAR_GRAV) && pulse8) {
		float span = inCut ? 4.0f : 10.f;
		float sx = camx + m_rng.F(-span, span), sz = camz + m_rng.F(-span, span);
		float sy = focus.y + 2.4f;
		if (!inCut && Map::In((int)sx, (int)sz) && m_b.map.At((int)sx, (int)sz).t != T_VOID)
			sy = m_b.map.WalkY((int)sx, (int)sz, 0) + 2.4f;
		Burst(v3(sx, sy, sz), 2, 0.45f, 0.042f, 0.52f, 0.56f, 0.62f, 1.f, 0, 1, 16.f, 1.6f, -1.5f);
	}
	if (TacHasVar(m_b, TAC_VAR_RECOIL) && pulse8) {
		float span = inCut ? 4.0f : 10.f;
		float sx = camx + m_rng.F(-span, span), sz = camz + m_rng.F(-span, span);
		float sy = focus.y + m_rng.F(0.25f, 1.4f);
		if (!inCut && Map::In((int)sx, (int)sz) && m_b.map.At((int)sx, (int)sz).t != T_VOID)
			sy = m_b.map.WalkY((int)sx, (int)sz, 0) + m_rng.F(0.25f, 1.4f);
		Burst(v3(sx, sy, sz), 2, 0.22f, 0.045f, 1.15f, 1.f, 0.90f, 0.64f, 1, 1, -0.08f, 0.f, 0.1f);
	}
	if ((TacHasVar(m_b, TAC_VAR_RAID) || TacHasVar(m_b, TAC_VAR_AMBUSH)) && pulse8) {
		float span = inCut ? 4.2f : 11.f;
		float sx = camx + m_rng.F(-span, span), sz = camz + m_rng.F(-span, span);
		float sy = focus.y + 0.25f;
		if (!inCut && Map::In((int)sx, (int)sz) && m_b.map.At((int)sx, (int)sz).t != T_VOID)
			sy = m_b.map.WalkY((int)sx, (int)sz, 0) + 0.25f;
		Burst(v3(sx, sy, sz), 2, 0.45f, 0.055f, 0.95f, 0.44f, 0.56f, 0.92f, 0, 1, -0.25f, 0.8f, 0.2f);
	}
	if ((TacHasVar(m_b, TAC_VAR_FALL) || (m_b.stampede && !TacHasVar(m_b, TAC_VAR_FLOOD))) && !inCut && pulse8) {
		// 崩壊・スタンピード予兆: 外縁の崩れ際から小石と砂煙が噴き上がる
		int line = max(0, m_b.stampedeLine);
		int pickSide = tick8 & 3;
		int ex = (pickSide < 2) ? (pickSide == 0 ? line : (MAPN - 1 - line)) : m_rng.Range(line, max(line, MAPN - 1 - line));
		int ez = (pickSide >= 2) ? (pickSide == 2 ? line : (MAPN - 1 - line)) : m_rng.Range(line, max(line, MAPN - 1 - line));
		if (Map::In(ex, ez) && m_b.map.At(ex, ez).t != T_VOID) {
			float ey = m_b.map.WalkY(ex, ez, 0);
			Burst(v3(ex + 0.5f, ey + 0.12f, ez + 0.5f), 4, 1.35f, 0.065f, 0.72f, 0.88f, 0.62f, 0.36f, 0, 0, 7.5f, 0.3f, 1.1f);
		}
	}
	if (TacHasVar(m_b, TAC_VAR_FAULT) && m_faultPulse > 0.08f && pulse8) {
		float span = inCut ? 3.8f : 9.f;
		Burst(v3(camx + m_rng.F(-span, span), focus.y + 0.12f, camz + m_rng.F(-span, span)),
			5, 1.8f, 0.06f, 0.65f, 0.92f, 0.74f, 0.48f, 0, 0, 8.5f, 0.5f, 1.2f);
	}
	if ((TacHasVar(m_b, TAC_VAR_SWEEP) || TacHasVar(m_b, TAC_VAR_REMNANT)) && pulse8) {
		float span = inCut ? 4.0f : 11.f;
		float sx = camx + m_rng.F(-span, span), sz = camz + m_rng.F(-span, span);
		float sy = focus.y + 0.18f;
		if (!inCut && Map::In((int)sx, (int)sz) && m_b.map.At((int)sx, (int)sz).t != T_VOID)
			sy = m_b.map.WalkY((int)sx, (int)sz, 0) + 0.18f;
		Burst(v3(sx, sy, sz), 1, 0.5f, 0.042f, 1.0f, 1.f, 0.66f, 0.28f, 0, 1, -0.55f, 0.5f, 0.8f);
	}
	if (inCut || (m_fieldClock - floorf(m_fieldClock)) > 0.08f) return;
	unsigned char wn[256];
	unsigned char ax0[256], az0[256], ax1[256], az1[256];
	memset(wn, 0, sizeof(wn));
	for (int z = 0; z < MAPN; z++) for (int x = 0; x < MAPN; x++) {
		const Cell& c = m_b.map.At(x, z);
		if (c.gimm != GM_WARP) continue;
		int id = c.gparam;
		if (!wn[id]) { ax0[id] = (unsigned char)x; az0[id] = (unsigned char)z; wn[id] = 1; }
		else if (wn[id] == 1) { ax1[id] = (unsigned char)x; az1[id] = (unsigned char)z; wn[id] = 2; }
	}
	int sparks = 0;
	for (int z = 0; z < MAPN && sparks < 24; z++) for (int x = 0; x < MAPN && sparks < 24; x++) {
		const Cell& c = m_b.map.At(x, z);
		if (!c.gimm) continue;
		float dx = (x + 0.5f) - camx, dz = (z + 0.5f) - camz;
		if (dx * dx + dz * dz > 18.f * 18.f) continue;
		float y = m_b.map.WalkY(x, z, 0) + 0.08f;
		V3 p = v3(x + 0.5f, y, z + 0.5f);
		if (c.gimm == GM_WARP) {
			int id = c.gparam;
			int src = (wn[id] < 2) || (x == ax0[id] && z == az0[id]);
			if (src) Burst(p, 3, 0.55f, 0.035f, 0.55f, 0.75f, 0.9f, 1.f, 0, 1, -1.2f, 2.4f, 1.6f);
			else Burst(v3(p.x, p.y + 1.1f, p.z), 3, 0.45f, 0.035f, 0.5f, 0.65f, 0.8f, 1.f, 0, 1, 2.2f, 2.2f, -0.4f);
		} else if (c.gimm == GM_HEAL) Burst(p, 2, 0.35f, 0.04f, 0.5f, 0.35f, 1.f, 0.55f, 0, 1, -0.8f, 0.4f, 1.2f);
		else if (c.gimm == GM_MIGHT) Burst(p, 2, 0.4f, 0.04f, 0.45f, 1.f, 0.82f, 0.25f, 0, 1, -0.3f, 0.2f, 1.f);
		else if (c.gimm == GM_CHEST) Burst(p, 2, 0.25f, 0.03f, 0.4f, 1.f, 0.9f, 0.4f, 0, 1, -0.2f, 0.1f, 0.8f);
		else if (c.gimm == GM_LEVER) Burst(p, 2, 0.3f, 0.03f, 0.4f, 0.3f, 0.95f, 0.95f, 0, 1, -0.4f, 0.6f, 0.6f);
		else if (c.gimm == GM_DROP) Burst(p, 2, 0.5f, 0.04f, 0.35f, 1.f, 0.45f, 0.12f, 0, 1, 1.5f, 0.2f, 0.2f);
		else if (c.gimm == GM_FENCE) Burst(p, 1, 0.2f, 0.03f, 0.35f, 0.72f, 0.62f, 0.4f, 0, 0, 1.2f, 0.f, 0.2f);
		sparks++;
	}
}

// 盤面の一番高い床。螺旋の味方手番4回満水と通常マップ満水の水位基準に使う。
static int FloodCeiling(const Map& m)
{
	static DWORD seed = 0xFFFFFFFFu;
	static int theme = -1;
	static int spir = -1;
	static int cap = 1;
	int spNow = MapIsSpiral(m) ? 1 : 0;
	if (seed == m.seed && theme == (int)m.theme && spir == spNow && cap > 0) return cap;
	int mx = 1;
	for (int z = 0; z < MAPN; z++) for (int x = 0; x < MAPN; x++) {
		const Cell& c = m.At(x, z);
		int n = CellLayN(c);
		for (int L = 0; L < n; L++) {
			int tr = LayerTr(c, L);
			if (tr == T_VOID || tr == T_CHASM) continue;
			int h = LayerHt(c, L);
			if (h > mx) mx = h;
		}
	}
	seed = m.seed;
	theme = (int)m.theme;
	spir = spNow;
	cap = mx;
	return cap;
}
float TacFloodSurfaceY(const Battle& b)
{
	if (!TacHasVar(b, TAC_VAR_FLOOD) || b.stampedeLine <= 0) return 0.f;
	const int ceilH = FloodCeiling(b.map);
	if (!MapIsSpiral(b.map)) {
		float topY = TacHToY(ceilH) + 3.05f;
		return topY < 4.6f ? 4.6f : topY;
	}
	if (b.stampedeLine >= ceilH)
		return TacHToY(ceilH) + 2.65f;
	return TacHToY(b.stampedeLine) + 0.52f;
}
static int FloodStep(int cap)
{
	int step = (cap - 1 + 3) / 4;
	if (step < 4) step = 4;
	return step;
}
static int FloodTurnsLeft(int line, int cap, int step)
{
	if (line >= cap || step < 1) return 0;
	return (cap - line + step - 1) / step;
}

// ============================================================ 手番
void Game::BeginTurn()
{
	if (CheckBattleOver()) return;
	// 前の手番で気づいた敵を、次の行動者を決める前に順へ入れる。未発見（alert 0）は入れない。
	for (int i = 0; i < m_b.nUnits; i++)
		if (m_b.u[i].alive && m_b.u[i].team == TEAM_ENEMY && m_b.u[i].alert == 2) {
			m_b.u[i].alert = 1;
			JoinTurnClock(m_b, i);
		}
	int ui = m_b.NextActor();
	if (ui < 0) {
		if (m_demo) { DemoLeave(); return; }
		m_victory = 0; m_phase = PH_OVER; m_overT = 0; TacSfx(TS_LOSE); return;
	}
	m_cur = ui;
	m_turnOpen = TRUE;
	Unit& u = m_b.u[ui];
	// すでに倒れている者は再生させず、手番を閉じる。ここで回復すると HP だけ戻って行動不能になる。
	if (!UnitInFight(u)) {
		UnitSealDead(u);
		m_dispHp[ui] = 0.f;
		u.hpShow = 0.f;
		if (m_act[ui].clip != CL_DEATH) ActorPlay(m_act[ui], CL_DEATH, 0, .08f);
		if (m_dieT[ui] < 0.f) m_dieT[ui] = 0.f;
		if (CheckBattleOver()) return;
		FinishUnitTurn(1);
		return;
	}
	int heal = 0, poison = 0, burn = 0, bleed = 0;
	TurnStartEffects(m_b, ui, &heal, &poison, &burn, &bleed);
	V3 hp = v3(u.px, u.py + m_act[ui].height + .2f, u.pz);
	wchar_t s[48];
	// 状態異常の DoT と同時の自然回復が「緑の+」に見えて異常が回復しているように誤解されるのを防ぐ。
	// DoT があるターンは回復ポップを抑え、被害側を先に見せる。
	int dotSum = poison + burn + bleed;
	int showHeal = heal;
	if (dotSum > 0) {
		showHeal = heal - dotSum;
		if (showHeal < 0) showHeal = 0;
	}
	if (poison > 0) {
		swprintf_s(s, L"-%s %s", TacNum(poison), EffectWord(EF_POISON));
		AddPopup(hp, s, RGBA8(190, 120, 255), 1, MSG_BURST, 0, 0, 2);
		{ wchar_t nm[40], lg[96]; UnitTitle(u, nm, 40); swprintf_s(lg, L"%s  %s", nm, s); AddLog(lg, RGBA8(190, 120, 255)); }
		Burst(v3(u.px, u.py + .4f, u.pz), 14, 1.2f, .14f, 1.f, .6f, .3f, .9f, 0, 1, -1.f, 0, .8f);
		TacSfx(TS_POISON);
	}
	if (burn > 0) {
		swprintf_s(s, L"-%s %s", TacNum(burn), EffectWord(EF_BURN));
		AddPopup(hp, s, RGBA8(255, 120, 40), 1, MSG_BURST, 0, 0, 3);
		{ wchar_t nm[40], lg[96]; UnitTitle(u, nm, 40); swprintf_s(lg, L"%s  %s", nm, s); AddLog(lg, RGBA8(255, 120, 40)); }
		Burst(v3(u.px, u.py + .5f, u.pz), 10, 1.4f, .12f, .8f, 1.f, .35f, .05f, 0, 1, -0.4f, 0, 1.1f);
	}
	if (bleed > 0) {
		swprintf_s(s, L"-%s %s", TacNum(bleed), EffectWord(EF_BLEED));
		AddPopup(hp, s, RGBA8(220, 40, 50), 1, MSG_BURST, 0, 0, 4);
		{ wchar_t nm[40], lg[96]; UnitTitle(u, nm, 40); swprintf_s(lg, L"%s  %s", nm, s); AddLog(lg, RGBA8(220, 40, 50)); }
		Burst(v3(u.px, u.py + .3f, u.pz), 8, .6f, .08f, .7f, .75f, .05f, .05f, 0, 0, 1.2f, 0, .2f);
	}
	if (showHeal > 0) {
		swprintf_s(s, L"+%s", TacNum(showHeal));
		AddPopup(hp, s, RGBA8(120, 255, 140), 0, MSG_RISE, dotSum > 0 ? .2f : 0.f);
		wchar_t nm[40], lg[96]; UnitTitle(u, nm, 40); swprintf_s(lg, L"%s  %s", nm, s); AddLog(lg, RGBA8(120, 255, 140));
		TacSfx(TS_HEAL);
	}
	if (dotSum > 0 || heal > 0) m_bgmTick++;
	m_dispHp[ui] = (float)u.hp;
	if (!u.alive || u.hp <= 0) {
		u.hp = 0; u.alive = 0; u.killed = 1;
		u.poison = u.burn = u.bleed = u.freeze = u.sleep = u.stun = u.confuse = u.slow = u.defDown = u.blind = u.silence = 0;
		if (m_act[ui].clip != CL_DEATH) ActorPlay(m_act[ui], CL_DEATH, 0, .08f);
		if (m_dieT[ui] < 0) m_dieT[ui] = 0;
		if (u.team == TEAM_ENEMY && u.boss) {
			int otherBoss = 0;
			for (int j = 0; j < m_b.nUnits; j++) {
				if (j == ui) continue;
				const Unit& o = m_b.u[j];
				if (o.alive && o.hp > 0 && o.team == TEAM_ENEMY && o.boss) otherBoss = 1;
			}
			if (!otherBoss) m_bossDown = 1;
		}
		// 状態異常での敵の死は撃破報酬は出す。経験値は攻撃側の行動にしか乗らない。
		if (u.team == TEAM_ENEMY) { GrantFoeLoot(ui, 0); TacSfx(TS_GET); }
		wchar_t nm[64], dead[96];
		UnitTitle(u, nm, 64);
		swprintf_s(dead, L"%s  %s", nm, TT(u.team == TEAM_PLAYER ? TX_RS_KO : TX_BT_DEFEATED));
		AddLog(dead, u.team == TEAM_PLAYER ? RGBA8(255, 150, 140) : RGBA8(255, 226, 150));
		AddBanner(dead, NULL, u.team == TEAM_PLAYER ? RGBA8(255, 150, 140) : RGBA8(255, 226, 150), 2, 1.6f, u.team == TEAM_PLAYER ? MSG_DROP : MSG_BLUR);
		if (CheckBattleOver()) return;
		FinishUnitTurn(1);
		return;
	}
	m_curX0 = u.x; m_curZ0 = u.z; m_curDeck0 = u.deck; m_curFace0 = u.face;
	m_moved = 0;
	m_cmdSkill = -1;
	m_cmdFaced = 0;
	m_target = -1;
	m_pathN = 0;
	TacApplyFieldRules(m_b);
	if (u.team == TEAM_PLAYER && TacHasVar(m_b, TAC_VAR_FAULT)) CommitFault();
	if (u.team == TEAM_PLAYER && TacHasVar(m_b, TAC_VAR_FROST)) TacFrostGrow(m_b, m_rng);
	if (u.team == TEAM_PLAYER && TacHasVar(m_b, TAC_VAR_FLOOD) && MapIsSpiral(m_b.map)) {
		int cap = FloodCeiling(m_b.map);
		int step = FloodStep(cap);
		if (m_b.stampedeLine < cap) {
			m_b.stampedeLine += step;
			if (m_b.stampedeLine > cap) m_b.stampedeLine = cap;
			wchar_t msg[64];
			int left = FloodTurnsLeft(m_b.stampedeLine, cap, step);
			if (left <= 0) swprintf_s(msg, L"%s", TT(TX_BT_FLOOD_FULL));
			else swprintf_s(msg, TT(TX_BT_FLOOD_LEFT), TacNum(left));
			const wchar_t* show = msg;
			while (*show == L' ') show++;
			AddLog(show, RGBA8(140, 210, 255));
			AddBanner(show, NULL, RGBA8(140, 210, 255), 1, 1.3f, MSG_BLUR);
		}
	}
	if (u.team == TEAM_PLAYER && TacHasVar(m_b, TAC_VAR_FALL)) CommitCollapse();
	if (u.team == TEAM_PLAYER && TacHasVar(m_b, TAC_VAR_WAVE) && m_wave <= 0.f) {
		if (m_b.stampedeLeft > 0) m_b.stampedeLeft--;
		if (m_b.stampedeLeft <= 0) {
			m_wave = 1.65f;
			m_waveStr = m_rng.Range(1, 10);
			m_waveH = m_rng.Range(1, 10);
			m_waveHit = 0;
			m_waveDir = m_rng.Range(0, 3);
			m_b.stampedeLeft = m_rng.Range(2, 4);
			TacSfx(TS_SUM_IN + 5);
		}
	}
	ComputeReach(m_b, ui, m_reach);
	m_camPan = v3(0, 0, 0);
	wchar_t nm[64];
	UnitTitle(u, nm, 64);
	wchar_t b[128];
	swprintf_s(b, L"%s  %s", TT(u.team == TEAM_PLAYER ? TX_BT_TURN_PLAYER : TX_BT_TURN_ENEMY), nm);
	AddLog(b, u.team == TEAM_PLAYER ? RGBA8(140, 200, 255) : RGBA8(255, 140, 130));
	AddBanner(b, NULL, u.team == TEAM_PLAYER ? RGBA8(140, 200, 255) : RGBA8(255, 140, 130), 2, 1.3f, MSG_FACE);
	m_lastTeam = u.team;
	if (u.team == TEAM_PLAYER) {
		int warned = WakeNearPlayers(m_b, TAC_NOTICE_STEPS);
		if (warned) { AddLog(TT(TX_BT_REIN), RGBA8(255, 210, 120)); AddBanner(TT(TX_BT_REIN), NULL, RGBA8(255, 210, 120), 1, 1.4f, MSG_DEPTH); }
	}
	TacSfx(u.team == TEAM_PLAYER ? TS_TURN_P : TS_TURN_E);
	if (u.freeze > 0 || u.sleep > 0 || u.stun > 0) {
		const wchar_t* word = u.freeze > 0 ? EffectWord(EF_FREEZE) : (u.sleep > 0 ? TT(TX_BT_ASLEEP) : TT(TX_BT_STUN));
		DWORD col = u.freeze > 0 ? RGBA8(150, 210, 255) : (u.sleep > 0 ? RGBA8(170, 210, 255) : RGBA8(255, 220, 90));
		AddPopup(hp, word, col, 1, MSG_ORBIT, 0, 0, 2);
		{ wchar_t lg[96]; swprintf_s(lg, L"%s  %s", nm, word); AddLog(lg, col); }
		TacSfx(u.sleep > 0 ? TS_SLEEP : TS_STUN);
		if (u.freeze > 0) u.freeze--;
		else if (u.sleep > 0) u.sleep = 0;
		else u.stun = 0;
		m_moved = 1;
		m_phaseT = 0;
		QueueSuspend(2);
		FinishUnitTurn(1);
		return;
	}
	if (u.confuse > 0) {
		ConfusePlan(m_b, ui, m_ai, m_rng);
		FieldNudgeAi(m_b, ui, m_ai, m_rng);
		if (u.confuse > 0) u.confuse--;
		AddPopup(hp, TT(TX_BT_CONFUSE), RGBA8(255, 150, 220), 1, MSG_ORBIT, 0, 0, 2);
		{ wchar_t lg[96]; swprintf_s(lg, L"%s  %s", nm, TT(TX_BT_CONFUSE)); AddLog(lg, RGBA8(255, 150, 220)); }
		TacSfx(TS_CONFUSE);
		m_phase = PH_E_SHOW;
	} else if (u.team == TEAM_PLAYER) {
		m_phase = PH_P_MOVE;
		m_cx = u.x; m_cz = u.z; m_cLayer = u.deck;
		m_cursorValid = TRUE;
		// デモ中はマウスの下へカーソルを吸い寄せない。盤の枠だけ後で進める。
		m_navMode = m_demo ? TRUE : FALSE;
		m_ai.wild = 0;
	} else {
		AiDecide(m_b, ui, m_ai, m_rng, TacAi(m_save));
		FieldNudgeAi(m_b, ui, m_ai, m_rng);
		m_phase = PH_E_SHOW;
	}
	m_phaseT = 0;
	ComputeOverlays();
	UpdateHover();
	QueueSuspend(2);
}

BOOL Game::DemoEnding() const
{
	// ステージはランダムのまま。終わりは勝利目前の曲（SyncBgm）か、操作開始から2分。
	return (m_demo == 2 && m_demoT >= 120.f) ? TRUE : FALSE;
}

BOOL Game::CheckBattleOver()
{
	if (m_demo) {
		if (m_demo == 3) return TRUE;
		if (DemoEnding()) { DemoLeave(); return TRUE; }
		return FALSE;
	}
	if (m_phase == PH_OVER) return TRUE;
	int win = -1;
	if (m_bossDown || m_b.AliveCount(TEAM_ENEMY) == 0) win = 1;
	else if (m_b.AliveCount(TEAM_PLAYER) == 0) win = 0;
	if (win < 0) return FALSE;
	m_victory = win;
	m_phase = PH_OVER;
	m_overT = 0;
	AddBanner(TT(win ? TX_BT_VICTORY : TX_BT_DEFEAT), win && m_bossDown ? TT(TX_BT_BOSS) : NULL, win ? RGBA8(255, 226, 120) : RGBA8(190, 160, 220), 1, 2.8f, win ? MSG_DEPTH : MSG_DROP);
	TacSfx(win ? TS_WIN : TS_LOSE);
	if (win) {
		for (int i = 0; i < m_b.nUnits; i++) if (m_b.u[i].alive && m_b.u[i].hp > 0 && !PoseKeep(m_act[i], m_b.u[i], m_dieT[i], m_dispHp[i])) ActorPlay(m_act[i], CL_CHEER, 1, .2f);
		for (int i = 0; i < m_b.nUnits; i++) {
			Unit& u = m_b.u[i];
			if (!u.alive || u.team != TEAM_PLAYER) continue;
			Burst(v3(u.px, u.py + .6f, u.pz), 20, 2.f, .14f, 1.4f, 1.f, .9f, .5f, 2, 1, -1.f, 0, 1.2f);
		}
	}
	return TRUE;
}

void Game::DemoDrive(float dt)
{
	// マウスは動かさない。盤の選択枠と、メニューのハイライトだけを進める。
	if (m_demo != 2 || m_cur < 0 || m_cur >= m_b.nUnits) return;
	if (m_phase != m_demoPh) {
		m_demoPh = (int)m_phase;
		m_demoTick = 0;
		m_demoStep = 0;
		if (m_phase == PH_P_MOVE) m_demoAct = 0;
	}
	if (m_phase == PH_LEVELUP) {
		m_lvqN = 0;
		m_lvqCur = 0;
		m_promoAsk = 0;
		FinishUnitTurn(1);
		return;
	}
	if (m_phase == PH_MOVING || m_phase == PH_ACTION || m_phase == PH_E_MOVE || m_phase == PH_E_SHOW || m_phase == PH_INTRO)
		return;
	Unit& u = m_b.u[m_cur];
	if (u.team != TEAM_PLAYER) return;
	m_navMode = TRUE;
	if (m_phase == PH_P_MOVE) {
		if (m_demoAct == 0) {
			AiDecide(m_b, m_cur, m_ai, m_rng, 2, 1);
			FieldNudgeAi(m_b, m_cur, m_ai, m_rng);
			m_demoAct = 1;
			m_cx = u.x; m_cz = u.z; m_cLayer = u.deck; m_cursorValid = TRUE;
		}
		m_demoStep += dt;
		if (m_demoStep < 0.16f) return;
		m_demoStep = 0;
		int gx = m_ai.moveX, gz = m_ai.moveZ;
		if (!Map::In(gx, gz)) { gx = u.x; gz = u.z; }
		// 開始レイヤーにコストが残っているだけだと、止まれない段を選んで移動が消える。止まれる段を優先する。
		int wantL = m_ai.moveL;
		if (wantL < 0 || wantL >= LAY_N || !ReachCanStopLayer(m_reach, gx, gz, wantL)) {
			wantL = -1;
			int bestH = 999, best = 99999;
			for (int L = 0; L < LAY_N; L++) {
				if (!ReachCanStopLayer(m_reach, gx, gz, L)) continue;
				int c = ReachCostAt(m_reach, L, gx, gz);
				int h = ReachMinHopsAt(m_reach, L, gx, gz);
				if (c >= 0 && (h < bestH || (h == bestH && c < best))) { bestH = h; best = c; wantL = L; }
			}
		}
		int prefer = wantL >= 0 ? wantL : u.deck;
		int n = ReachPath(m_reach, u.x, u.z, gx, gz, m_path, MAPN * 4, prefer);
		auto arrive = [&]() {
			if (wantL >= 0) m_cLayer = wantL;
			else if (!ReachCanStopLayer(m_reach, m_cx, m_cz, m_cLayer)) {
				int bH = 999, bC = 99999, bL = -1;
				for (int L = 0; L < LAY_N; L++) {
					if (!ReachCanStopLayer(m_reach, m_cx, m_cz, L)) continue;
					int c = ReachCostAt(m_reach, L, m_cx, m_cz);
					int h = ReachMinHopsAt(m_reach, L, m_cx, m_cz);
					if (c >= 0 && (h < bH || (h == bH && c < bC))) { bH = h; bC = c; bL = L; }
				}
				if (bL >= 0) m_cLayer = bL;
			}
			BOOL moved = (m_cx != u.x || m_cz != u.z || m_cLayer != u.deck);
			if (moved && ReachCanStopLayer(m_reach, m_cx, m_cz, m_cLayer)) {
				m_moved = 1;
				StartMove(m_cur, m_cx, m_cz, PH_P_CMD);
			} else OpenCommand();
			m_demoAct = 2;
		};
		if (n <= 1) {
			if (wantL >= 0) { m_cx = gx; m_cz = gz; m_cLayer = wantL; }
			arrive();
			return;
		}
		if (m_cx == gx && m_cz == gz && (wantL < 0 || m_cLayer == wantL)) { arrive(); return; }
		int at = -1;
		for (int i = 0; i < n; i++) if (PackX(m_path[i]) == m_cx && PackZ(m_path[i]) == m_cz && PackDeck(m_path[i]) == m_cLayer) { at = i; break; }
		if (at < 0) for (int i = 0; i < n; i++) if (PackX(m_path[i]) == m_cx && PackZ(m_path[i]) == m_cz) { at = i; break; }
		int nxt = at >= 0 ? at + 1 : 1;
		if (nxt >= n) { arrive(); return; }
		m_cx = PackX(m_path[nxt]);
		m_cz = PackZ(m_path[nxt]);
		m_cLayer = PackDeck(m_path[nxt]);
		m_cursorValid = TRUE;
		TacSfx(TS_CURSOR);
		UpdateHover();
		V3 cp = CellCenter(m_cx, m_cz);
		V3 d = cp - v3(u.px, u.py, u.pz);
		float L = Len(v3(d.x, 0, d.z));
		if (L > 4.f) m_camPan = v3(d.x, 0, d.z) * ((L - 4.f) / L);
		else m_camPan = v3(0, 0, 0);
		return;
	}
	if (m_phase == PH_P_CMD) {
		// メニューが押せない技は開かない。届く通常攻撃があるのに道具へ差し替えない。
		BOOL skillPlan = m_ai.skill >= 0 && !IsSummonId(m_ai.skill) && SkillWorth(m_b, m_cur, m_ai.skill);
		BOOL atkPlan = FALSE;
		if (m_ai.target == -2) atkPlan = TRUE;
		else if (m_ai.target >= 0 && m_ai.target < m_b.nUnits && m_ai.skill < 0 && CanTarget(m_cur, m_ai.target, -1)) atkPlan = TRUE;
		else if (m_ai.skill < 0 && m_ai.target != -3 && m_ai.target != -4 && HasAttackTarget(m_cur)) atkPlan = TRUE;
		int itemGood = -1, itemTg = -1;
		if (!skillPlan && !atkPlan && m_ai.skill != -2 && m_ai.target != -3 && m_ai.target != -4) {
			int nGood = GoodCount();
			for (int g = 0; g < nGood && itemGood < 0; g++) {
				if (GoodHave(m_save, g) <= 0) continue;
				const GoodDef* gd = GoodAt(g);
				if (!gd) continue;
				BOOL raise = gd->item == IT_RAISE || gd->extra == 106 || gd->extra == 116 || VaultKind(gd) == 2;
				for (int i = 0; i < m_b.nUnits; i++) {
					if (!ItemHelps(m_b, gd, u, m_b.u[i])) continue;
					if (raise && !RaisePlaceable(m_b, m_b.u[i])) continue;
					itemGood = g; itemTg = i; break;
				}
			}
		}
		int choice = 2;
		if (m_ai.target == -2) choice = 0;
		else if (m_ai.target == -3) choice = 7;
		else if (m_ai.target == -4) choice = 8;
		else if (m_ai.skill == -2) choice = 6;
		else if (m_ai.skill >= 0 && IsSummonId(m_ai.skill) && SkillWorth(m_b, m_cur, m_ai.skill)) choice = 5;
		else if (skillPlan) choice = 1;
		else if (atkPlan) choice = 0;
		else if (itemGood >= 0) {
			choice = 4;
			m_ai.skill = -3;
			m_ai.target = itemTg;
			m_ai.castX = itemGood;
		}
		// 光が当たったボタンだけを押す。攻撃やスキルを経由して別の決定をしない。
		if (choice == 0) m_focusId = ID_BT_ATTACK;
		else if (choice == 1) m_focusId = ID_BT_SKILL;
		else if (choice == 4) m_focusId = ID_BT_ITEM;
		else if (choice == 5) m_focusId = ID_BT_SUMMON;
		else if (choice == 6) m_focusId = ID_BT_SHOVE;
		else if (choice == 7) m_focusId = ID_BT_DOOR;
		else if (choice == 8) m_focusId = ID_BT_CLIMB;
		else m_focusId = ID_BT_WAIT;
		m_demoStep += dt;
		if (m_demoStep < 0.42f) return;
		m_demoStep = 0;
		if (choice == 1) {
			int sk = m_ai.skill;
			m_skillShape = 0;
			m_skillEl = 0;
			int before = 0;
			if (IsCraftId(sk)) {
				m_skillTab = 2;
				for (int i = 0; i < CRAFT_SLOT_N; i++) {
					if (u.craftEq[i] < CRAFT_BASE) continue;
					if (u.craftEq[i] == sk) break;
					before++;
				}
			} else if (IsFormSkill(sk)) {
				m_skillTab = 3;
				before = sk - SKL_FORM0;
				if (before < 0) before = 0;
			} else {
				const SkillDef& sd = SkillInfo(sk);
				m_skillTab = (sd.kind == SK_HEAL || sd.kind == SK_BUFF) ? 1 : 0;
				for (int s = 0; s < sk; s++) {
					if (IsFormSkill(s) || !UnitHasSkill(u, s)) continue;
					const SkillDef& od = SkillInfo(s);
					if (od.kind == SK_PASSIVE) continue;
					if (m_skillTab == 0 && od.kind != SK_PHYS && od.kind != SK_MAGIC) continue;
					if (m_skillTab == 1 && od.kind != SK_HEAL && od.kind != SK_BUFF) continue;
					before++;
				}
			}
			int per = 8;
			float bh = min(U(40.f), max(18.f, (float)m_h * 0.055f));
			int fit = (int)(((float)m_h - U(220.f)) / (bh + U(4.f)));
			if (fit < per) per = max(3, fit);
			if (per < 1) per = 1;
			m_skillPage = before / per;
			m_phase = PH_P_SKILLS;
			m_navMode = TRUE;
			m_focusId = ID_BT_SKTAB + m_skillTab;
			return;
		}
		if (choice == 0) {
			int t = m_ai.target;
			if (t < 0 || t >= m_b.nUnits || !CanTarget(m_cur, t, -1)) {
				t = -1;
				for (int i = 0; i < m_b.nUnits; i++) if (CanTarget(m_cur, i, -1)) { t = i; break; }
			}
			if (t >= 0) {
				m_ai.target = t;
				m_phase = PH_P_TARGET;
				m_target = t;
				m_navMode = TRUE;
				ComputeOverlays();
				m_cx = u.x; m_cz = u.z; m_cLayer = u.deck; m_cursorValid = TRUE;
				return;
			}
			int rmin = UnitRangeMin(u), rmax = max(1, UnitRangeMax(u));
			for (int dz = -rmax; dz <= rmax; dz++) for (int dx = -rmax; dx <= rmax; dx++) {
				int x = u.x + dx, z = u.z + dz;
				if (!ChestInRange(m_cur, x, z)) continue;
				m_ai.target = -2;
				m_ai.castX = x; m_ai.castZ = z;
				m_phase = PH_P_TARGET;
				m_target = -1;
				m_navMode = TRUE;
				ComputeOverlays();
				m_cx = u.x; m_cz = u.z; m_cLayer = u.deck; m_cursorValid = TRUE;
				return;
			}
		}
		if (choice == 4) {
			m_phase = PH_P_ITEM; m_itemAim = -1; m_itemPage = 0; m_navMode = TRUE; m_focusId = ID_BT_IT0;
			return;
		}
		if (choice == 5) {
			m_phase = PH_P_SUMMON; m_navMode = TRUE; m_focusId = ID_BT_SUM0;
			return;
		}
		if (choice == 6) {
			m_phase = PH_P_SHOVE; m_navMode = FALSE;
			if (m_ai.target >= 0 && m_ai.target < m_b.nUnits) {
				m_cx = m_b.u[m_ai.target].x; m_cz = m_b.u[m_ai.target].z; m_cursorValid = TRUE;
			}
			return;
		}
		if (choice == 7) {
			int ox = 0, oz = 0;
			if (AdjDoor(m_b, m_cur, &ox, &oz) > 0) {
				BOOL brk = m_b.map.At(ox, oz).gimm == GM_FENCE;
				OpenDoor(m_b, ox, oz);
				AddPopup(CellCenter(ox, oz) + v3(0, .6f, 0), TT(brk ? TX_BT_FENCE : TX_BT_DOOR), RGBA8(220, 200, 140), 1, MSG_SLAB);
				{ wchar_t nm[40], lg[96]; UnitTitle(m_b.u[m_cur], nm, 40); swprintf_s(lg, L"%s  %s", nm, TT(brk ? TX_BT_FENCE : TX_BT_DOOR)); AddLog(lg, RGBA8(220, 200, 140)); }
				TacSfx(TS_DOOR);
				m_r.BuildTerrain(m_b.map);
				FinishUnitTurn(1);
				return;
			}
		}
		if (choice == 8) {
			int tx = -1, tz = -1;
			static const int cdx[4] = { 1, -1, 0, 0 }, cdz[4] = { 0, 0, 1, -1 };
			for (int k = 0; k < 4; k++) if (CanTerrace(m_b, m_cur, u.x + cdx[k], u.z + cdz[k])) { tx = u.x + cdx[k]; tz = u.z + cdz[k]; break; }
			if (tx >= 0) { ApplyTerrace(tx, tz); return; }
		}
		if (!m_moved && u.buffDef < 1) u.buffDef = 1;
		if (!m_moved) {
			AddPopup(v3(u.px, u.py + 1.f, u.pz), TT(TX_BT_GUARD), RGBA8(180, 210, 255), 1, MSG_FACE);
			AddLog(TT(TX_BT_GUARD), RGBA8(180, 210, 255));
		}
		FinishUnitTurn(0);
		return;
	}
	if (m_phase == PH_P_SKILLS) {
		int sk = m_ai.skill;
		int bid = ID_BT_SK0 + sk;
		if (IsCraftId(sk)) {
			int slot = 0;
			for (int i = 0; i < CRAFT_SLOT_N; i++) if (u.craftEq[i] == sk) slot = i;
			bid = ID_BT_CRAFT0 + slot;
		} else if (IsFormSkill(sk)) bid = ID_BT_FORM0 + (sk - SKL_FORM0);
		m_focusId = bid;
		m_demoStep += dt;
		if (m_demoStep < 0.42f) return;
		m_demoStep = 0;
		m_cmdSkill = sk;
		m_phase = PH_P_SKILLTARGET;
		m_navMode = TRUE;
		if (IsFormSkill(sk) && !m_cmdFaced) { m_cmdFace0 = u.face; m_cmdFaced = 1; }
		ComputeOverlays();
		PickSkillCursor(sk);
		AimFormFace();
		{
			const SkillDef& sd = SkillInfo(sk);
			auto cellOk = [&](int x, int z) -> BOOL {
				if (!Map::In(x, z)) return FALSE;
				if (sd.area > 0 && m_ovAtk[z][x] && SkillAimHelps(m_b, m_cur, sk, x, z)) return TRUE;
				int who = m_b.UnitAt(x, z);
				return who >= 0 && CanTarget(m_cur, who, sk);
			};
			if (!m_cursorValid || !cellOk(m_cx, m_cz)) {
				m_cursorValid = FALSE;
				for (int i = 0; i < m_b.nUnits && !m_cursorValid; i++) if (CanTarget(m_cur, i, sk)) {
					m_cx = m_b.u[i].x; m_cz = m_b.u[i].z; m_cLayer = m_b.u[i].deck; m_cursorValid = TRUE;
				}
				if (!m_cursorValid && sd.area > 0) {
					for (int z = 0; z < MAPN && !m_cursorValid; z++) for (int x = 0; x < MAPN; x++) {
						if (!m_ovAtk[z][x] || !SkillAimHelps(m_b, m_cur, sk, x, z)) continue;
						m_cx = x; m_cz = z; m_cursorValid = TRUE; break;
					}
				}
			}
		}
		m_ai.castX = m_cx;
		m_ai.castZ = m_cz;
		m_cx = u.x; m_cz = u.z; m_cursorValid = TRUE;
		return;
	}
	if (m_phase == PH_P_TARGET || m_phase == PH_P_SKILLTARGET) {
		auto layerOf = [&](int x, int z) -> int {
			if (!Map::In(x, z)) return m_cLayer;
			for (int L = 0; L < LAY_N; L++) if (m_b.UnitAt(x, z, L) >= 0) return L;
			unsigned long long lay = m_ovAtkLay[z][x];
			if (lay) for (int L = 0; L < LAY_N && L < 64; L++) if (lay & (1ull << L)) return L;
			return m_cLayer;
		};
		// BattleConfirmCursor が BeginAttack する条件と同じ。満たさないマスで待つとここで止まる。
		auto skillGo = [&](int x, int z, int L) -> BOOL {
			if (m_cmdSkill < 0 || !Map::In(x, z)) return FALSE;
			const SkillDef& sd = SkillInfo(m_cmdSkill);
			if (sd.rMax == 0) return SkillAimHelps(m_b, m_cur, m_cmdSkill, u.x, u.z);
			if (sd.area > 0 && m_ovAtk[z][x]) return SkillAimHelps(m_b, m_cur, m_cmdSkill, x, z);
			int t = m_b.UnitAt(x, z, L);
			if (sd.effect == EF_RAISE && (t < 0 || m_b.u[t].alive)) {
				int c = CorpseAt(m_b, x, z);
				if (c >= 0) t = c;
			}
			return CanTarget(m_cur, t, m_cmdSkill);
		};
		auto atkGo = [&](int x, int z, int L) -> BOOL {
			if (!Map::In(x, z)) return FALSE;
			int t = m_b.UnitAt(x, z, L);
			return CanTarget(m_cur, t, -1) || ChestInRange(m_cur, x, z);
		};
		auto giveUp = [&]() {
			if (!m_moved && u.buffDef < 1) u.buffDef = 1;
			if (!m_moved) {
				AddPopup(v3(u.px, u.py + 1.f, u.pz), TT(TX_BT_GUARD), RGBA8(180, 210, 255), 1, MSG_FACE);
				AddLog(TT(TX_BT_GUARD), RGBA8(180, 210, 255));
			}
			FinishUnitTurn(0);
		};
		auto takeAttack = [&]() -> BOOL {
			int t = -1;
			for (int i = 0; i < m_b.nUnits; i++) if (CanTarget(m_cur, i, -1)) { t = i; break; }
			if (t < 0) return FALSE;
			m_ai.target = t;
			m_ai.skill = -1;
			m_cmdSkill = -1;
			m_target = t;
			m_phase = PH_P_TARGET;
			m_navMode = TRUE;
			ComputeOverlays();
			return TRUE;
		};
		auto findSkill = [&](int& ox, int& oz) -> BOOL {
			ox = -1; oz = -1;
			if (m_cmdSkill < 0) return FALSE;
			const SkillDef& sd = SkillInfo(m_cmdSkill);
			if (sd.rMax == 0) { ox = u.x; oz = u.z; return skillGo(ox, oz, u.deck); }
			for (int i = 0; i < m_b.nUnits; i++) {
				if (!CanTarget(m_cur, i, m_cmdSkill)) continue;
				int x = m_b.u[i].x, z = m_b.u[i].z, L = m_b.u[i].deck;
				if (!skillGo(x, z, L)) continue;
				ox = x; oz = z; return TRUE;
			}
			if (sd.area > 0) {
				for (int z = 0; z < MAPN; z++) for (int x = 0; x < MAPN; x++) {
					if (!m_ovAtk[z][x] || !SkillAimHelps(m_b, m_cur, m_cmdSkill, x, z)) continue;
					ox = x; oz = z; return TRUE;
				}
			}
			return FALSE;
		};
		if (m_phase == PH_P_SKILLTARGET && m_cmdSkill >= 0 && SkillInfo(m_cmdSkill).rMax == 0) {
			m_demoStep += dt;
			if (m_demoStep < 0.28f) return;
			int ph = (int)m_phase;
			if (SkillAimHelps(m_b, m_cur, m_cmdSkill, u.x, u.z)) BattleConfirmCursor();
			if ((int)m_phase == ph) { if (!takeAttack()) giveUp(); }
			return;
		}
		int tx = m_ai.castX, tz = m_ai.castZ;
		if (m_phase == PH_P_TARGET && m_ai.target >= 0 && m_ai.target < m_b.nUnits) {
			tx = m_b.u[m_ai.target].x;
			tz = m_b.u[m_ai.target].z;
		}
		if (m_phase == PH_P_SKILLTARGET && !skillGo(tx, tz, layerOf(tx, tz))) {
			int nx = -1, nz = -1;
			if (findSkill(nx, nz)) { m_ai.castX = nx; m_ai.castZ = nz; tx = nx; tz = nz; }
			else { if (!takeAttack()) giveUp(); return; }
		} else if (m_phase == PH_P_TARGET && !atkGo(tx, tz, layerOf(tx, tz))) {
			int t = -1;
			for (int i = 0; i < m_b.nUnits; i++) if (i != m_ai.target && CanTarget(m_cur, i, -1)) { t = i; break; }
			if (t >= 0) {
				m_ai.target = t; m_target = t;
				tx = m_b.u[t].x; tz = m_b.u[t].z;
			} else {
				int rmin = UnitRangeMin(u), rmax = max(1, UnitRangeMax(u));
				BOOL chest = FALSE;
				for (int dz = -rmax; dz <= rmax && !chest; dz++) for (int dx = -rmax; dx <= rmax; dx++) {
					int x = u.x + dx, z = u.z + dz;
					if (!ChestInRange(m_cur, x, z)) continue;
					m_ai.target = -2; m_ai.castX = x; m_ai.castZ = z; tx = x; tz = z; chest = TRUE; break;
				}
				if (!chest) { giveUp(); return; }
			}
		}
		if (!Map::In(tx, tz)) { tx = m_cx; tz = m_cz; }
		m_demoStep += dt;
		if (m_demoStep < 0.12f) return;
		m_demoStep = 0;
		if (m_cx == tx && m_cz == tz) {
			m_cLayer = layerOf(m_cx, m_cz);
			BOOL go = (m_phase == PH_P_TARGET) ? atkGo(m_cx, m_cz, m_cLayer) : skillGo(m_cx, m_cz, m_cLayer);
			int ph = (int)m_phase;
			if (go) BattleConfirmCursor();
			if ((int)m_phase == ph) {
				if (m_phase == PH_P_SKILLTARGET) { if (!takeAttack()) giveUp(); }
				else giveUp();
			}
			return;
		}
		if (m_cx < tx) m_cx++;
		else if (m_cx > tx) m_cx--;
		else if (m_cz < tz) m_cz++;
		else if (m_cz > tz) m_cz--;
		m_cursorValid = TRUE;
		TacSfx(TS_CURSOR);
		UpdateHover();
		return;
	}
	if (m_phase == PH_P_ITEM) {
		int good = m_ai.castX;
		int tg = m_ai.target;
		const GoodDef* gd = (good >= 0) ? GoodAt(good) : NULL;
		BOOL raise = gd && (gd->item == IT_RAISE || gd->extra == 106 || gd->extra == 116 || VaultKind(gd) == 2);
		BOOL ok = gd && GoodHave(m_save, good) > 0 && tg >= 0 && tg < m_b.nUnits && ItemHelps(m_b, gd, u, m_b.u[tg]);
		if (ok && raise && !RaisePlaceable(m_b, m_b.u[tg])) ok = FALSE;
		auto leaveItem = [&]() {
			int t = -1;
			for (int i = 0; i < m_b.nUnits; i++) if (CanTarget(m_cur, i, -1)) { t = i; break; }
			if (t >= 0) {
				m_ai.target = t;
				m_ai.skill = -1;
				m_itemAim = -1;
				m_target = t;
				m_phase = PH_P_TARGET;
				m_navMode = TRUE;
				ComputeOverlays();
				return;
			}
			if (!m_moved && u.buffDef < 1) u.buffDef = 1;
			if (!m_moved) {
				AddPopup(v3(u.px, u.py + 1.f, u.pz), TT(TX_BT_GUARD), RGBA8(180, 210, 255), 1, MSG_FACE);
				AddLog(TT(TX_BT_GUARD), RGBA8(180, 210, 255));
			}
			FinishUnitTurn(0);
		};
		if (!ok) { leaveItem(); return; }
		if (m_itemAim != good) {
			int ln = 0, row = -1;
			int nGood = GoodCount();
			if (nGood > 64) nGood = 64;
			for (int i = 0; i < nGood; i++) if (GoodHave(m_save, i) > 0) {
				if (i == good) row = ln;
				ln++;
			}
			float bh = min(U(40.f), max(18.f, (float)m_h * 0.055f));
			float gap = U(6), margin = U(10), descH = U(64);
			float avail = (float)m_h - margin * 2.f - U(16) - descH - gap - (bh + gap);
			int per = (int)((avail + gap) / (bh + gap));
			if (per < 1) per = 1;
			if (per > 20) per = 20;
			if (ln > per) {
				avail = (float)m_h - margin * 2.f - U(16) - descH - gap - (bh + gap) * 2.f;
				per = (int)((avail + gap) / (bh + gap));
				if (per < 1) per = 1;
				if (per > 20) per = 20;
			}
			if (row >= 0) {
				m_itemPage = row / per;
				m_focusId = ID_BT_IT0 + (row % per);
			}
			m_navMode = TRUE;
			m_demoStep += dt;
			if (m_demoStep < 0.28f) return;
			m_demoStep = 0;
			m_itemAim = good;
			m_aimPage = 0;
			return;
		}
		int tn = 0, row = -1;
		for (int i = 0; i < m_b.nUnits; i++) {
			if (!ItemThrowOk(gd, u, m_b.u[i])) continue;
			if (i == tg) row = tn;
			tn++;
		}
		if (row < 0) { leaveItem(); return; }
		float rowH = U(58), gap = U(6), margin = U(10), descH = U(64);
		float avail = (float)m_h - margin * 2.f - U(16) - descH;
		int fit = (int)((avail + gap) / (rowH + gap));
		int per = fit - 2;
		if (per < 1) per = 1;
		if (per > 16) per = 16;
		if (tn > per) {
			per = fit - 3;
			if (per < 1) per = 1;
			if (per > 16) per = 16;
		}
		m_aimPage = row / per;
		m_focusId = ID_BT_ITT0 + (row % per);
		m_navMode = TRUE;
		m_demoStep += dt;
		if (m_demoStep < 0.28f) return;
		m_demoStep = 0;
		int ph = (int)m_phase;
		UseConsumable(good, tg);
		if ((int)m_phase == ph) leaveItem();
		return;
	}
	if (m_phase == PH_P_SUMMON) {
		m_demoStep += dt;
		if (m_demoStep < 0.34f) return;
		int sk = m_ai.skill;
		int slot = 0;
		for (int s = 0; s < 2; s++) {
			int id = EquippedSummonId(u.ch, s);
			if (id > 0 && SUMMON_BASE + id - 1 == sk) slot = s;
		}
		m_focusId = ID_BT_SUM0 + slot;
		m_cmdSkill = sk;
		m_phase = PH_P_SKILLTARGET;
		m_navMode = FALSE;
		ComputeOverlays();
		PickSkillCursor(sk);
		m_ai.castX = m_cx;
		m_ai.castZ = m_cz;
		return;
	}
	if (m_phase == PH_P_SHOVE) {
		int tx = u.x, tz = u.z;
		if (m_ai.target >= 0 && m_ai.target < m_b.nUnits) {
			tx = m_b.u[m_ai.target].x;
			tz = m_b.u[m_ai.target].z;
		}
		m_demoStep += dt;
		if (m_demoStep < 0.12f) return;
		m_demoStep = 0;
		if (m_cx == tx && m_cz == tz) {
			if (Map::In(m_cx, m_cz)) {
				for (int L = 0; L < LAY_N; L++) {
					int t = m_b.UnitAt(m_cx, m_cz, L);
					if (t >= 0) { m_cLayer = L; break; }
				}
			}
			if (CanShove(m_b, m_cur, m_b.UnitAt(m_cx, m_cz, m_cLayer), NULL, NULL)) BattleConfirmCursor();
			if (m_phase == PH_P_SHOVE) {
				int t = -1;
				for (int i = 0; i < m_b.nUnits; i++) if (CanTarget(m_cur, i, -1)) { t = i; break; }
				if (t >= 0) {
					m_ai.target = t;
					m_ai.skill = -1;
					m_target = t;
					m_phase = PH_P_TARGET;
					m_navMode = TRUE;
					ComputeOverlays();
				} else {
					if (!m_moved && u.buffDef < 1) u.buffDef = 1;
					if (!m_moved) {
						AddPopup(v3(u.px, u.py + 1.f, u.pz), TT(TX_BT_GUARD), RGBA8(180, 210, 255), 1, MSG_FACE);
						AddLog(TT(TX_BT_GUARD), RGBA8(180, 210, 255));
					}
					FinishUnitTurn(0);
				}
			}
			return;
		}
		if (m_cx < tx) m_cx++;
		else if (m_cx > tx) m_cx--;
		else if (m_cz < tz) m_cz++;
		else if (m_cz > tz) m_cz--;
		m_cursorValid = TRUE;
		TacSfx(TS_CURSOR);
		UpdateHover();
		return;
	}
	m_demoStep += dt;
	if (m_demoStep > 1.2f) FinishUnitTurn(1);
}

void Game::ConfuseSelf(int ui)
{
	if (ui < 0 || ui >= m_b.nUnits) { FinishUnitTurn(1); return; }
	Unit& u = m_b.u[ui];
	int dmg = max(1, (UnitStat(u, S_STR) + UnitWeaponPow(u)) / 4);
	u.hp -= dmg;
	m_bgmTick++;
	u.sleep = 0;
	wchar_t s[32];
	swprintf_s(s, L"-%s", TacNum(dmg));
	AddPopup(v3(u.px, u.py + m_act[ui].height, u.pz), s, RGBA8(255, 160, 120), 1, MSG_BURST);
	wchar_t nm[40], line[80];
	UnitTitle(u, nm, 40);
	swprintf_s(line, L"%s  %s  -%s", nm, EffectWord(EF_CONFUSE), TacNum(dmg));
	AddLog(line, RGBA8(255, 160, 180));
	TacSfx(u.team == TEAM_PLAYER ? TS_HURT : TS_HIT);
	if (u.hp <= 0) {
		u.hp = 0;
		u.confuse = 0;
		u.stun = 0;
		TacSfx(u.team == TEAM_PLAYER ? TS_FALL : TS_DEATH);
		m_strkN = 0;
		FinishSeq();
		return;
	}
	ActorPlay(m_act[ui], CL_HIT_A, 0, .06f);
	FinishUnitTurn(1);
}

void Game::FinishUnitTurn(int acted)
{
	// 溶岩は移動し終えて手番を閉じた位置で焼く。味方にも敵にも同じ。
	if (m_cur >= 0 && m_cur < m_b.nUnits && m_b.u[m_cur].alive && m_b.u[m_cur].hp > 0) {
		int ui = m_cur;
		Unit& u = m_b.u[ui];
		int lava = LavaHurt(m_b, ui);
		if (lava > 0) {
			m_bgmTick++;
			V3 hp = v3(u.px, u.py + m_act[ui].height + .2f, u.pz);
			wchar_t s[48];
			swprintf_s(s, L"-%s %s", TacNum(lava), TT(TX_TER_LAVA));
			AddPopup(hp, s, RGBA8(255, 120, 40), 1, MSG_BURST);
			{ wchar_t nm[40], lg[96]; UnitTitle(u, nm, 40); swprintf_s(lg, L"%s  %s", nm, s); AddLog(lg, RGBA8(255, 120, 40)); }
			m_dispHp[ui] = (float)u.hp;
			if (!u.alive || u.hp <= 0) {
				u.hp = 0; u.alive = 0; u.killed = 1;
				if (m_act[ui].clip != CL_DEATH) ActorPlay(m_act[ui], CL_DEATH, 0, .08f);
				if (m_dieT[ui] < 0) m_dieT[ui] = 0;
				TacSfx(TS_FALL);
			} else TacSfx(TS_HURT);
		}
	}
	if (m_cur >= 0) FinishAction(m_b, m_cur, m_moved, acted);
	m_turnOpen = FALSE;
	if (CheckBattleOver()) return;
	RaiseStampede();
	m_phase = PH_END;
	m_phaseT = 0;
}

void Game::RaiseStampede()
{
	int watch = -1;
	float watchD = 1.0e9f;
	for (int i = 0; i < m_b.nUnits; i++) {
		const Unit& a = m_b.u[i];
		if (!a.alive || a.team != TEAM_PLAYER) continue;
		float dx = a.px - m_camTarget.x, dz = a.pz - m_camTarget.z;
		float d = dx * dx + dz * dz;
		if (d < watchD) { watchD = d; watch = i; }
	}
	int idx[8];
	int n = SpawnStampede(m_b, m_rng, watch, idx, 8);
	if (n <= 0) return;
	m_importBind = 0;
	LoadBattleCast();
	m_importBind = 1;
	for (int i = 0; i < n; i++) {
		int ui = idx[i];
		Unit& u = m_b.u[ui];
		ActorForUnit(ui);
		ActorPlay(m_act[ui], CL_SPAWN, 0, .05f);
		V3 p = UnitGroundPos(u);
		u.px = p.x; u.py = p.y; u.pz = p.z;
		u.hpShow = (float)u.hp;
		u.dissolve = 0;
		u.flash = 1.f;
		u.hover = m_act[ui].hover;
		m_faceShow[ui] = u.face;
		m_dispHp[ui] = (float)u.hp;
		m_dieT[ui] = -1.f;
		m_expGain[ui] = 0;
		m_lunge[ui] = 0;
		Burst(p + v3(0, .15f, 0), 18, 2.4f, .13f, .9f, .9f, .45f, .16f, 0, 1, -.6f, 0, .7f);
	}
	m_cur = idx[0];
	AddBanner(TT(TX_BT_STAMPEDE_GO), NULL, RGBA8(255, 140, 60), 1, 2.2f, MSG_BLUR);
	AddLog(TT(TX_BT_STAMPEDE_GO), RGBA8(255, 170, 90));
	TacSfx(TS_START);
	ComputeOverlays();
}

// ============================================================ 範囲表示
static int CorpseAt(const Battle& b, int x, int z);

// 地図の外は奈落で、どのユニットも止まれない。射程の色は置かない。
static BOOL TacOffMap(const Cell& c)
{
	return c.t == T_VOID;
}
static unsigned long long TacLayBit(int L)
{
	if (L < 0 || L >= 64) return 0;
	return 1ull << L;
}

// そのマスで、基準の床に一番近い通行層。地面が奈落でも上の床は残す。
static int OverlayFloor(const Map& m, int x, int z, int preferL, float preferY)
{
	if (!Map::In(x, z)) return -1;
	const Cell& c = m.At(x, z);
	int n = CellLayN(c);
	int best = -1;
	float bestDy = 1e9f;
	for (int L = 0; L < n; L++) {
		if (!LayerOn(c, L)) continue;
		int tr = LayerTr(c, L);
		if (tr == T_VOID || tr == T_CHASM) continue;
		float y = m.WalkY(x, z, L);
		float dy = fabsf(y - preferY);
		if (L == preferL) dy -= 0.35f;
		if (best < 0 || dy < bestDy) { best = L; bestDy = dy; }
	}
	return best;
}

void Game::ComputeOverlays()
{
	memset(m_ovMove, 0, sizeof(m_ovMove));
	memset(m_ovAtk, 0, sizeof(m_ovAtk));
	memset(m_ovAtkLay, 0, sizeof(m_ovAtkLay));
	memset(m_ovThreat, 0, sizeof(m_ovThreat));
	m_ovDirty = TRUE;
	if (m_cur < 0) return;
	const Unit& u = m_b.u[m_cur];
	if (m_phase == PH_P_MOVE || m_phase == PH_E_SHOW) {
		int rmin = UnitRangeMin(u), rmax = UnitRangeMax(u);
		for (int z = 0; z < MAPN; z++) for (int x = 0; x < MAPN; x++) {
			if (!ReachCanStop(m_reach, x, z)) continue;
			m_ovMove[z][x] = 1;
		}
		for (int z = 0; z < MAPN; z++) for (int x = 0; x < MAPN; x++) {
			int nS = CellLayN(m_b.map.At(x, z));
			for (int Ls = 0; Ls < nS; Ls++) {
				if (!ReachCanStopLayer(m_reach, x, z, Ls)) continue;
				for (int dz = -rmax; dz <= rmax; dz++) for (int dx = -rmax; dx <= rmax; dx++) {
					int d = abs(dx) + abs(dz);
					if (d < rmin || d > rmax) continue;
					int tx = x + dx, tz = z + dz;
					if (!Map::In(tx, tz) || TacOffMap(m_b.map.At(tx, tz))) continue;
					int nT = CellLayN(m_b.map.At(tx, tz));
					for (int Lt = 0; Lt < nT; Lt++) {
						if (ReachCanStopLayer(m_reach, tx, tz, Lt)) continue;
						if (!AttackReachLayer(m_b, x, z, Ls, rmin, rmax, tx, tz, Lt, false)) continue;
						if (LayerTr(m_b.map.At(tx, tz), Lt) == T_CHASM) continue;
						m_ovAtkLay[tz][tx] |= TacLayBit(Lt);
						if (!m_ovAtk[tz][tx]) m_ovAtk[tz][tx] = 1;
					}
				}
			}
		}
		if (m_phase == PH_P_MOVE && u.team == TEAM_PLAYER) {
			static const int cdx[4] = { 1, -1, 0, 0 }, cdz[4] = { 0, 0, 1, -1 };
			for (int k = 0; k < 4; k++) {
				int tx = u.x + cdx[k], tz = u.z + cdz[k];
				if (CanTerrace(m_b, m_cur, tx, tz)) m_ovAtk[tz][tx] = 5;
			}
			for (int i = 0; i < m_b.nUnits; i++) {
				if (!CanTarget(m_cur, i, -1)) continue;
				const Unit& e = m_b.u[i];
				int sp = UnitSpan(e);
				if (sp < 1) sp = 1;
				int L = e.deck;
				if (L < 0 || L >= LAY_N || !LayerOn(m_b.map.At(e.x, e.z), L)) L = 0;
				for (int dz = 0; dz < sp; dz++) for (int dx = 0; dx < sp; dx++) {
					int tx = e.x + dx, tz = e.z + dz;
					if (!Map::In(tx, tz) || TacOffMap(m_b.map.At(tx, tz))) continue;
					m_ovAtkLay[tz][tx] |= TacLayBit(L);
					m_ovAtk[tz][tx] = 7;
				}
			}
		}
	} else if (m_phase == PH_P_TARGET || m_phase == PH_P_CMD) {
		int rmin = UnitRangeMin(u), rmax = UnitRangeMax(u);
		int aL = LayerOn(m_b.map.At(u.x, u.z), u.deck) ? u.deck : 0;
		for (int dz = -rmax; dz <= rmax; dz++) for (int dx = -rmax; dx <= rmax; dx++) {
			int tx = u.x + dx, tz = u.z + dz;
			if (!Map::In(tx, tz) || TacOffMap(m_b.map.At(tx, tz))) continue;
			unsigned long long bits = 0;
			int nL = CellLayN(m_b.map.At(tx, tz));
			for (int L = 0; L < nL; L++)
				if (AttackReachLayer(m_b, u.x, u.z, aL, rmin, rmax, tx, tz, L, true)) bits |= TacLayBit(L);
			if (!bits) continue;
			m_ovAtkLay[tz][tx] |= bits;
			m_ovAtk[tz][tx] = m_phase == PH_P_CMD ? 2 : 1;
		}
	} else if (m_phase == PH_P_SKILLTARGET && m_cmdSkill >= 0) {
		const SkillDef& sd = SkillInfo(m_cmdSkill);
		int rmin = SkillCastRangeMin(u, m_cmdSkill), rmax = SkillCastRangeMax(u, m_cmdSkill);
		int aL = LayerOn(m_b.map.At(u.x, u.z), u.deck) ? u.deck : 0;
		if (sd.rMax == 0) {
			int ar = SkillAreaOf(u, m_cmdSkill);
			float preferY = m_b.map.WalkY(u.x, u.z, aL);
			for (int dz = -ar; dz <= ar; dz++) for (int dx = -ar; dx <= ar; dx++) {
				if (abs(dx) + abs(dz) > ar) continue;
				int tx = u.x + dx, tz = u.z + dz;
				int L = OverlayFloor(m_b.map, tx, tz, aL, preferY);
				if (L < 0) continue;
				m_ovAtkLay[tz][tx] |= TacLayBit(L);
				m_ovAtk[tz][tx] = 3;
			}
		} else {
			BOOL friendly = sd.kind == SK_HEAL || sd.kind == SK_BUFF;
			for (int dz = -rmax; dz <= rmax; dz++) for (int dx = -rmax; dx <= rmax; dx++) {
				int tx = u.x + dx, tz = u.z + dz;
				if (!Map::In(tx, tz) || TacOffMap(m_b.map.At(tx, tz))) continue;
				if (IsFormSkill(m_cmdSkill) && !FormFits(m_b, m_cur, m_cmdSkill, tx, tz)) continue;
				unsigned long long bits = 0;
				int nL = CellLayN(m_b.map.At(tx, tz));
				for (int L = 0; L < nL; L++)
					if (AttackReachLayer(m_b, u.x, u.z, aL, rmin, rmax, tx, tz, L, friendly ? false : true)) bits |= TacLayBit(L);
				if (!bits) continue;
				m_ovAtkLay[tz][tx] |= bits;
				m_ovAtk[tz][tx] = friendly ? 4 : 1;
			}
			if (sd.effect == EF_RAISE) {
				int sp = UnitSpan(u);
				for (int dz = 0; dz < sp; dz++) for (int dx = 0; dx < sp; dx++) {
					int tx = u.x + dx, tz = u.z + dz;
					int c = Map::In(tx, tz) ? CorpseAt(m_b, tx, tz) : -1;
					if (c >= 0 && CanTarget(m_cur, c, m_cmdSkill)) m_ovAtk[tz][tx] = 4;
				}
			}
		}
	}
	if (u.team == TEAM_PLAYER && (m_phase == PH_P_MOVE || m_phase == PH_P_TARGET || m_phase == PH_P_CMD)) {
		int rmin = UnitRangeMin(u), rmax = UnitRangeMax(u);
		for (int dz = -rmax; dz <= rmax; dz++) for (int dx = -rmax; dx <= rmax; dx++) {
			int tx = u.x + dx, tz = u.z + dz;
			if (ChestInRange(m_cur, tx, tz)) m_ovAtk[tz][tx] = 6;
		}
	}
	memset(m_ovThreat, 0, sizeof(m_ovThreat));
	if (TacThreatOn(m_save)) {
		static Reach tr;
		for (int i = 0; i < m_b.nUnits; i++) {
			const Unit& e = m_b.u[i];
			if (!e.alive || e.team != TEAM_ENEMY || e.alert != 1) continue;
			ComputeReach(m_b, i, tr);
			int rmin = UnitRangeMin(e), rmax = UnitRangeMax(e);
			if (rmax < rmin) continue;
			for (int z = 0; z < MAPN; z++) for (int x = 0; x < MAPN; x++) {
				int nFrom = CellLayN(m_b.map.At(x, z));
				for (int L = 0; L < nFrom; L++) {
					if (!ReachCanStopLayer(tr, x, z, L)) continue;
					for (int dz = -rmax; dz <= rmax; dz++) for (int dx = -rmax; dx <= rmax; dx++) {
						int d = abs(dx) + abs(dz);
						if (d < rmin || d > rmax) continue;
						int tx = x + dx, tz = z + dz;
						if (!Map::In(tx, tz) || TacOffMap(m_b.map.At(tx, tz))) continue;
						int nTo = CellLayN(m_b.map.At(tx, tz));
						for (int tL = 0; tL < nTo; tL++) {
							if (!AttackReachLayer(m_b, x, z, L, rmin, rmax, tx, tz, tL, true)) continue;
							m_ovThreat[tz][tx] = 1;
						}
					}
				}
			}
		}
	}
}

static void AvxCopy(void* dst, const void* src, size_t n)
{
	SimdKernels::Get().Copy(dst, src, n);
}

struct OvWork {
	void (*fn)(void*);
	void* arg;
	HANDLE go, done;
	volatile LONG quit;
};
static OvWork g_ovW[2];
static int g_ovUp = 0;
static DWORD WINAPI OvThread(LPVOID p)
{
	OvWork* w = (OvWork*)p;
	for (;;) {
		WaitForSingleObject(w->go, INFINITE);
		if (w->quit) break;
		if (w->fn) w->fn(w->arg);
		SetEvent(w->done);
	}
	return 0;
}
static void OvEnsure()
{
	if (g_ovUp) return;
	for (int i = 0; i < 2; i++) {
		g_ovW[i].fn = NULL;
		g_ovW[i].arg = NULL;
		g_ovW[i].quit = 0;
		g_ovW[i].go = CreateEvent(NULL, FALSE, FALSE, NULL);
		g_ovW[i].done = CreateEvent(NULL, FALSE, FALSE, NULL);
		HANDLE th = CreateThread(NULL, 0, OvThread, &g_ovW[i], 0, NULL);
		if (th) {
			SetThreadPriority(th, THREAD_PRIORITY_ABOVE_NORMAL);
			CloseHandle(th);
		}
	}
	g_ovUp = 1;
}
static void OvRun2(void (*a)(void*), void* aa, void (*b)(void*), void* bb)
{
	OvEnsure();
	g_ovW[0].fn = a; g_ovW[0].arg = aa;
	g_ovW[1].fn = b; g_ovW[1].arg = bb;
	SetEvent(g_ovW[0].go);
	SetEvent(g_ovW[1].go);
	HANDLE hs[2] = { g_ovW[0].done, g_ovW[1].done };
	WaitForMultipleObjects(2, hs, TRUE, INFINITE);
}

int Game::AppendOverlayQuad(VtxS* dst, int n, int cap, int x, int z, DWORD c, float lift, float yAbs, int layer, int segs) const
{
	if (!dst || n >= cap) return n;
	const Map& m = m_b.map;
	const Cell& cc = m.At(x, z);
	int kind = 0, ly = 0;
	if (layer > 0) { kind = 2; ly = layer; }
	else if (yAbs < -900.f && (cc.t == T_WATER || cc.t == T_LAVA)) { kind = 1; ly = (int)cc.t; }
	float mid = TacVisY(m, x, z, x + 0.5f, z + 0.5f, kind, ly);
	float base = yAbs > -900.f ? yAbs : mid;
	if (kind == 1 && yAbs < -900.f) base = m.StandY(x, z) - 0.25f;
	auto hy = [&](float px, float pz) {
		float y = base + (TacVisY(m, x, z, px, pz, kind, ly) - mid) + lift + 0.04f;
		float top = m_r.SolidTop(px, pz);
		// 同じ床の厚みだけ乗せる。上の層まで吸い上げると、下を選んでも黄色の移動先が上に出る。
		if (top > y && top < y + 0.28f) y = top + 0.03f;
		return y;
	};
	if (segs < 1) segs = 1;
	if (segs > 8) segs = 8;
	float in = 0.012f;
	if (segs > 1) {
		float y0 = hy((float)x + in, (float)z + in);
		float y1 = hy((float)x + 1.f - in, (float)z + in);
		float y2 = hy((float)x + 1.f - in, (float)z + 1.f - in);
		float y3 = hy((float)x + in, (float)z + 1.f - in);
		float lo = y0, hi = y0;
		if (y1 < lo) lo = y1; if (y1 > hi) hi = y1;
		if (y2 < lo) lo = y2; if (y2 > hi) hi = y2;
		if (y3 < lo) lo = y3; if (y3 > hi) hi = y3;
		float span = hi - lo;
	if (span < 0.02f) segs = 1;
	else if (span < 0.08f && segs > 4) segs = 4;
	}
	if (m_r.SolidBumpy(x, z, base) && segs < 6) segs = 6;
	for (int j = 0; j < segs; j++) for (int i = 0; i < segs; i++) {
		if (n + 4 > cap) return n;
		float u0 = (float)i / (float)segs, u1 = (float)(i + 1) / (float)segs;
		float v0 = (float)j / (float)segs, v1 = (float)(j + 1) / (float)segs;
		float px0 = (float)x + in + u0 * (1.f - in * 2.f);
		float px1 = (float)x + in + u1 * (1.f - in * 2.f);
		float pz0 = (float)z + in + v0 * (1.f - in * 2.f);
		float pz1 = (float)z + in + v1 * (1.f - in * 2.f);
		float xy[4] = { px0, px0, px1, px1 };
		float zy[4] = { pz0, pz1, pz1, pz0 };
		float uvx[4] = { u0, u0, u1, u1 };
		float uvy[4] = { v0, v1, v1, v0 };
		for (int k = 0; k < 4; k++) {
			VtxS& vt = dst[n++];
			vt.p[0] = xy[k]; vt.p[1] = hy(xy[k], zy[k]); vt.p[2] = zy[k];
			vt.n[0] = 0; vt.n[1] = 1; vt.n[2] = 0;
			vt.uv[0] = uvx[k]; vt.uv[1] = uvy[k];
			vt.c = c;
		}
	}
	return n;
}

int Game::BuildRangeBand(int z0, int z1, const BYTE* block, VtxS* dst, int cap) const
{
	if (!dst || !block || m_cur < 0 || m_cur >= m_b.nUnits) return 0;
	const Map& m = m_b.map;
	const Unit& u = m_b.u[m_cur];
	BOOL showMove = m_phase == PH_P_MOVE || m_phase == PH_E_SHOW || m_phase == PH_E_MOVE;
	if (z0 < 0) z0 = 0;
	if (z1 > MAPN) z1 = MAPN;
	int n = 0;
	for (int z = z0; z < z1; z++) for (int x = 0; x < MAPN; x++) {
		if (showMove) {
			int nL = CellLayN(m.At(x, z));
			for (int L = 0; L < nL; L++) {
				if (ReachCostAt(m_reach, L, x, z) < 0 || !LayerOn(m.At(x, z), L) || TacOffMap(m.At(x, z))) continue;
				int a = (L == m_cLayer) ? 188 : 110;
				int blocked = block[((L * MAPN + z) * MAPN) + x];
				DWORD moveCol = blocked ? RGBA8(220, 36, 36, a)
					: (u.team == TEAM_PLAYER ? RGBA8(70, 150, 255, a) : RGBA8(255, 90, 150, a));
				n = AppendOverlayQuad(dst, n, cap, x, z, moveCol, .03f, m.WalkY(x, z, L), L, 6);
			}
		}
		if (showMove && m_ovAtk[z][x] == 7 && !TacOffMap(m.At(x, z))) {
			unsigned long long bits = m_ovAtkLay[z][x];
			DWORD col = RGBA8(255, 78, 36, 210);
			int nL = CellLayN(m.At(x, z));
			if (!bits) {
				float y = (m_cLayer > 0 && Map::In(x, z) && LayerOn(m.At(x, z), m_cLayer)) ? m.WalkY(x, z, m_cLayer) : -999.f;
				n = AppendOverlayQuad(dst, n, cap, x, z, col, .05f, y, y > -900.f ? m_cLayer : -1, 6);
			} else for (int L = 0; L < nL; L++) {
				if (!(bits & TacLayBit(L)) || !LayerOn(m.At(x, z), L)) continue;
				n = AppendOverlayQuad(dst, n, cap, x, z, col, .05f, m.WalkY(x, z, L), L, 6);
			}
		}
		if (!TacOffMap(m.At(x, z)) && m_ovAtk[z][x] == 6) {
			unsigned long long bits = m_ovAtkLay[z][x];
			int nL = CellLayN(m.At(x, z));
			if (!bits) {
				float y = (m_cLayer > 0 && Map::In(x, z) && LayerOn(m.At(x, z), m_cLayer)) ? m.WalkY(x, z, m_cLayer) : -999.f;
				n = AppendOverlayQuad(dst, n, cap, x, z, RGBA8(255, 210, 80, 210), .05f, y, y > -900.f ? m_cLayer : -1, 4);
			} else for (int L = 0; L < nL; L++) {
				if (!(bits & TacLayBit(L)) || !LayerOn(m.At(x, z), L)) continue;
				n = AppendOverlayQuad(dst, n, cap, x, z, RGBA8(255, 210, 80, 210), .05f, m.WalkY(x, z, L), L, 4);
			}
		} else if (!showMove && m_ovAtk[z][x] && !TacOffMap(m.At(x, z))) {
			DWORD col;
			switch (m_ovAtk[z][x]) {
			case 2: col = RGBA8(255, 90, 60, 70); break;
			case 3: col = RGBA8(255, 200, 60, 150); break;
			case 4: col = RGBA8(90, 255, 150, 130); break;
			case 5: col = RGBA8(255, 228, 170, 170); break;
			default: col = RGBA8(255, 80, 60, 125); break;
			}
			if (showMove && u.team != TEAM_PLAYER) col = RGBA8(255, 120, 60, 90);
			unsigned long long bits = m_ovAtkLay[z][x];
			int nL = CellLayN(m.At(x, z));
			if (!bits) {
				float y = (m_cLayer > 0 && Map::In(x, z) && LayerOn(m.At(x, z), m_cLayer)) ? m.WalkY(x, z, m_cLayer) : -999.f;
				n = AppendOverlayQuad(dst, n, cap, x, z, col, .033f, y, y > -900.f ? m_cLayer : -1, 4);
			} else for (int L = 0; L < nL; L++) {
				if (!(bits & TacLayBit(L)) || !LayerOn(m.At(x, z), L)) continue;
				n = AppendOverlayQuad(dst, n, cap, x, z, col, .033f, m.WalkY(x, z, L), L, 4);
			}
		}
	}
	return n;
}

struct RangeArg { Game* g; int z0, z1; const BYTE* block; VtxS* dst; int cap; int n; };
static void RangeGo(void* p)
{
	RangeArg* a = (RangeArg*)p;
	a->n = a->g->BuildRangeBand(a->z0, a->z1, a->block, a->dst, a->cap);
}

void Game::BuildOverlayQuads()
{
	const Map& m = m_b.map;
	auto quad = [&](int x, int z, DWORD c, float lift, float yAbs = -999.f, int layer = -1, int segs = 1) {
		int n0 = m_ovQuads.size();
		int room = 65536 - n0;
		if (room <= 0) return;
		int n = AppendOverlayQuad(m_ovQuads.data() + n0, 0, room, x, z, c, lift, yAbs, layer, segs);
		m_ovQuads.resize(n0 + n);
	};
	static const DWORD kWarp[8] = {
		RGBA8(255, 80, 80, 170), RGBA8(80, 160, 255, 170), RGBA8(255, 210, 60, 170), RGBA8(80, 230, 120, 170),
		RGBA8(200, 80, 255, 170), RGBA8(80, 230, 230, 170), RGBA8(255, 140, 40, 170), RGBA8(255, 120, 180, 170)
	};
	int hotWarp = -1;
	if (m_cursorValid && Map::In(m_cx, m_cz) && m.At(m_cx, m_cz).gimm == GM_WARP) hotWarp = m.At(m_cx, m_cz).gparam;
	auto mix = [](unsigned h, unsigned x) -> unsigned {
		h ^= x + 0x9e3779b9u + (h << 6) + (h >> 2);
		return h;
	};
	unsigned keyS = mix(0, (unsigned)m_phase);
	keyS = mix(keyS, (unsigned)m_cur);
	keyS = mix(keyS, (unsigned)m_cLayer);
	keyS = mix(keyS, (unsigned)m_cmdSkill);
	keyS = mix(keyS, (unsigned)TacThreatOn(m_save));
	keyS = mix(keyS, (unsigned)TacWx(m_b.weather));
	{
		int wxc = TacWx(m_b.weather);
		if (wxc != WX_CLEAR && wxc != WX_FOG && wxc != WX_HEAT) {
			keyS = mix(keyS, (unsigned)((int)m_camTarget.x));
			keyS = mix(keyS, (unsigned)((int)m_camTarget.z));
		}
	}
	keyS = mix(keyS, (unsigned)hotWarp);
	keyS = mix(keyS, (unsigned)m_b.nUnits);
	for (int i = 0; i < m_b.nUnits; i++) {
		const Unit& uu = m_b.u[i];
		keyS = mix(keyS, (unsigned)uu.x | ((unsigned)uu.z << 8) | ((unsigned)uu.deck << 16)
			| ((unsigned)uu.alive << 20) | ((unsigned)uu.alert << 22) | ((unsigned)UnitSpan(uu) << 24));
	}
	unsigned keyD = mix(keyS, (unsigned)m_cx);
	keyD = mix(keyD, (unsigned)m_cz);
	keyD = mix(keyD, (unsigned)m_cursorValid);
	keyD = mix(keyD, (unsigned)m_pathN);
	keyD = mix(keyD, (unsigned)m_skillPreview);
	keyD = mix(keyD, (unsigned)TacGridOn(m_save));
	for (int i = 0; i < m_pathN; i++) keyD = mix(keyD, (unsigned)m_path[i]);
	static unsigned s_keyS = 0, s_keyD = 0;
	static int s_stableN = -1;
	static int s_have = 0, s_pulseN = 0;
	static int s_pa[256], s_pb[256];
	static BYTE s_pk[256];
	static BYTE s_block[LAY_N][MAPN][MAPN];
	auto patchPulse = [&]() {
		int dropA = (int)(110.f + 70.f * sinf(m_time * 5.f));
		if (dropA < 70) dropA = 70;
		if (dropA > 210) dropA = 210;
		int alertA = (int)(90.f + 50.f * sinf(m_time * 4.f));
		if (alertA < 48) alertA = 48;
		for (int i = 0; i < s_pulseN; i++) {
			DWORD c = s_pk[i] ? RGBA8(255, 150, 40, alertA) : RGBA8(255, 140, 40, dropA);
			int a = s_pa[i], b = s_pb[i];
			if (a < 0) a = 0;
			if (b > m_ovQuads.size()) b = m_ovQuads.size();
			for (int v = a; v < b; v++) m_ovQuads[v].c = c;
		}
	};
	BOOL dynOnly = FALSE;
	if (!m_ovDirty && s_have && keyS == s_keyS && keyD == s_keyD) {
		patchPulse();
		return;
	}
	dynOnly = !m_ovDirty && s_have && keyS == s_keyS && s_stableN >= 0;
	if (dynOnly) m_ovQuads.resize(s_stableN);
	else {
		m_ovQuads.clear();
		s_pulseN = 0;
	}
	if (!dynOnly) {
	memset(s_block, 0, sizeof(s_block));
	for (int ui = 0; ui < m_b.nUnits; ui++) {
		if (ui == m_cur) continue;
		const Unit& o = m_b.u[ui];
		if (!o.alive) continue;
		int sp = UnitSpan(o);
		if (sp < 1) sp = 1;
		int od = o.deck;
		if (od < 0 || od >= LAY_N) od = 0;
		float yb = m.WalkY(o.x, o.z, od);
		for (int dz = 0; dz < sp; dz++) for (int dx = 0; dx < sp; dx++) {
			int x = o.x + dx, z = o.z + dz;
			if (!Map::In(x, z)) continue;
			s_block[od][z][x] = 1;
			int nL = CellLayN(m.At(x, z));
			for (int L = 0; L < nL; L++) {
				if (L == od) continue;
				if (fabsf(m.WalkY(x, z, L) - yb) <= 0.9f) s_block[L][z][x] = 1;
			}
		}
	}
	auto markPulse = [&](int kind, int begin) {
		if (s_pulseN >= 256) return;
		s_pa[s_pulseN] = begin;
		s_pb[s_pulseN] = m_ovQuads.size();
		s_pk[s_pulseN] = (BYTE)kind;
		s_pulseN++;
	};
	for (int z = 0; z < MAPN; z++) for (int x = 0; x < MAPN; x++) {
		const Cell& cc = m.At(x, z);
		if (!cc.gimm) continue;
		DWORD c = RGBA8(120, 255, 160, 150);
		if (cc.gimm == GM_MIGHT) c = RGBA8(255, 210, 80, 160);
		if (cc.gimm == GM_WARP) c = kWarp[cc.gparam & 7];
		if (cc.gimm == GM_CHEST) c = RGBA8(220, 170, 60, 180);
		if (cc.gimm == GM_LEVER) c = RGBA8(80, 220, 200, 190);
		if (cc.gimm == GM_FENCE) c = RGBA8(186, 148, 72, 200);
		int drop0 = -1;
		if (cc.gimm == GM_DROP) {
			int a = (int)(110.f + 70.f * sinf(m_time * 5.f));
			if (a < 70) a = 70;
			if (a > 210) a = 210;
			c = RGBA8(255, 140, 40, a);
			drop0 = m_ovQuads.size();
		}
		if (cc.gimm == GM_WARP && hotWarp == (int)cc.gparam) c = (c & 0x00FFFFFF) | 0xFF000000;
		quad(x, z, c, .028f);
		if (drop0 >= 0) markPulse(0, drop0);
	}
	for (int z = 0; z < MAPN; z++) for (int x = 0; x < MAPN; x++) {
		if (m.At(x, z).t == T_DOOR && m.At(x, z).gimm != GM_FENCE) quad(x, z, RGBA8(120, 80, 40, 200), .04f);
	}
	if (TacThreatOn(m_save)) {
		for (int z = 0; z < MAPN; z++) for (int x = 0; x < MAPN; x++)
			if (m_ovThreat[z][x]) quad(x, z, RGBA8(160, 36, 36, 58), .02f);
	}
	{
		int pulse = (int)(90.f + 50.f * sinf(m_time * 4.f));
		if (pulse < 48) pulse = 48;
		for (int i = 0; i < m_b.nUnits; i++) {
			const Unit& eu = m_b.u[i];
			if (!eu.alive || eu.alert != 2) continue;
			int sp = UnitSpan(eu);
			for (int dz = 0; dz < sp; dz++) for (int dx = 0; dx < sp; dx++)
				if (Map::In(eu.x + dx, eu.z + dz)) {
					float ay = eu.deck > 0 ? m.WalkY(eu.x + dx, eu.z + dz, eu.deck) : -999.f;
					int p0 = m_ovQuads.size();
					quad(eu.x + dx, eu.z + dz, RGBA8(255, 150, 40, pulse), .045f, ay, eu.deck > 0 ? eu.deck : -1);
					markPulse(1, p0);
				}
		}
	}
	}
	if (m_cur < 0) {
		if (!dynOnly) { s_stableN = m_ovQuads.size(); s_keyS = keyS; }
		s_keyD = keyD;
		s_have = 1;
		m_ovDirty = FALSE;
		return;
	}
	const Unit& u = m_b.u[m_cur];
	auto layY = [&](int x, int z) -> float {
		if (m_cLayer <= 0 || !Map::In(x, z) || !LayerOn(m.At(x, z), m_cLayer)) return -999.f;
		return m.WalkY(x, z, m_cLayer);
	};
	int wantL = 0;
	float wantY = 0.f;
	if (m_cur >= 0 && Map::In(u.x, u.z)) {
		wantL = LayerOn(m.At(u.x, u.z), u.deck) ? u.deck : 0;
		wantY = m.WalkY(u.x, u.z, wantL);
	}
	if (m_cursorValid && Map::In(m_cx, m_cz) && LayerOn(m.At(m_cx, m_cz), m_cLayer)) {
		wantL = m_cLayer;
		wantY = m.WalkY(m_cx, m_cz, m_cLayer);
	}
	auto paintOpen = [&](int x, int z, DWORD c, float lift) {
		if (!Map::In(x, z)) return;
		int L = OverlayFloor(m, x, z, wantL, wantY);
		if (L < 0) return;
		quad(x, z, c, lift, m.WalkY(x, z, L), L, 4);
	};
	if (!dynOnly) {
		enum { BANDV = 65536 };
		static VtxS bandV[3][BANDV];
		int zA = MAPN / 3, zB = (MAPN * 2) / 3;
		RangeArg a1 = { this, zA, zB, &s_block[0][0][0], bandV[1], BANDV, 0 };
		RangeArg a2 = { this, zB, MAPN, &s_block[0][0][0], bandV[2], BANDV, 0 };
		OvRun2(RangeGo, &a1, RangeGo, &a2);
		int n0 = BuildRangeBand(0, zA, &s_block[0][0][0], bandV[0], BANDV);
		auto take = [&](VtxS* src, int nv) {
			if (nv <= 0) return;
			int room = 65536 - m_ovQuads.size();
			if (nv > room) nv = room;
			if (nv <= 0) return;
			int at = m_ovQuads.size();
			m_ovQuads.resize(at + nv);
			AvxCopy(m_ovQuads.data() + at, src, (size_t)nv * sizeof(VtxS));
		};
		take(bandV[0], n0);
		take(bandV[1], a1.n);
		take(bandV[2], a2.n);
		{
			// 青や攻撃範囲の下に沈む宝箱・ワープは、その床の上へ枠と芯を重ねる。
			BOOL showMove = (m_phase == PH_P_MOVE || m_phase == PH_E_SHOW || m_phase == PH_E_MOVE);
			auto stamp = [&](int x, int z, float u0, float v0, float u1, float v1, DWORD col, float y) {
				if (m_ovQuads.size() + 4 > 65536) return;
				int at = (int)m_ovQuads.size();
				m_ovQuads.resize(at + 4);
				float px[4] = { (float)x + u0, (float)x + u0, (float)x + u1, (float)x + u1 };
				float pz[4] = { (float)z + v0, (float)z + v1, (float)z + v1, (float)z + v0 };
				float uvx[4] = { u0, u0, u1, u1 };
				float uvy[4] = { v0, v1, v1, v0 };
				for (int k = 0; k < 4; k++) {
					VtxS& vt = m_ovQuads[at + k];
					vt.p[0] = px[k]; vt.p[1] = y; vt.p[2] = pz[k];
					vt.n[0] = 0; vt.n[1] = 1; vt.n[2] = 0;
					vt.uv[0] = uvx[k]; vt.uv[1] = uvy[k];
					vt.c = col;
				}
			};
			for (int z = 0; z < MAPN; z++) for (int x = 0; x < MAPN; x++) {
				const Cell& cc = m.At(x, z);
				if (!cc.gimm) continue;
				float bestY = -1e9f;
				int covered = 0;
				int nL = CellLayN(cc);
				for (int L = 0; L < nL; L++) {
					int move = showMove && ReachCostAt(m_reach, L, x, z) >= 0;
					unsigned long long bits = m_ovAtkLay[z][x];
					int atk = m_ovAtk[z][x] && (!bits || (bits & TacLayBit(L))) && LayerOn(cc, L);
					if (!move && !atk) continue;
					covered = 1;
					float wy = m.WalkY(x, z, L);
					if (wy > bestY) bestY = wy;
				}
				if (!covered) continue;
				DWORD c = RGBA8(120, 255, 160, 255);
				if (cc.gimm == GM_MIGHT) c = RGBA8(255, 210, 80, 255);
				if (cc.gimm == GM_WARP) c = kWarp[cc.gparam & 7] | 0xFF000000;
				if (cc.gimm == GM_CHEST) c = RGBA8(255, 196, 64, 255);
				if (cc.gimm == GM_LEVER) c = RGBA8(80, 230, 210, 255);
				if (cc.gimm == GM_FENCE) c = RGBA8(210, 168, 84, 255);
				if (cc.gimm == GM_DROP) c = RGBA8(255, 150, 48, 255);
				if (cc.gimm == GM_HEAL) c = RGBA8(130, 255, 170, 255);
				float y = bestY + 0.26f;
				const float mgn = 0.12f, th = 0.07f;
				stamp(x, z, mgn, mgn, 1.f - mgn, mgn + th, c, y);
				stamp(x, z, mgn, 1.f - mgn - th, 1.f - mgn, 1.f - mgn, c, y);
				stamp(x, z, mgn, mgn, mgn + th, 1.f - mgn, c, y);
				stamp(x, z, 1.f - mgn - th, mgn, 1.f - mgn, 1.f - mgn, c, y);
				stamp(x, z, 0.36f, 0.36f, 0.64f, 0.64f, c, y + 0.012f);
			}
		}
		{
			int wxc = TacWx(m_b.weather);
			if (wxc != WX_CLEAR && wxc != WX_FOG && wxc != WX_HEAT) {
				int cx = (int)m_camTarget.x, cz = (int)m_camTarget.z;
				int drawn = 0;
				for (int z = cz - 12; z <= cz + 12 && drawn < 420; z++) for (int x = cx - 12; x <= cx + 12 && drawn < 420; x++) {
					if (!Map::In(x, z)) continue;
					int d = m_cover[z * MAPN + x];
					if (d < 8) continue;
					const Cell& cc = m.At(x, z);
					if (cc.t == T_VOID || cc.t == T_CHASM || cc.t == T_WATER || cc.t == T_LAVA) continue;
					float y = m.StandY(x, z) + 0.025f + d * 0.00115f;
					DWORD col = RGBA8(230, 238, 246, 50 + d / 2);
					if (wxc == WX_RAIN || wxc == WX_STORM) col = RGBA8(70, 130, 180, 30 + d / 3);
					else if (wxc == WX_ASH) col = RGBA8(70, 52, 46, 40 + d / 3);
					else if (wxc == WX_SAND) col = RGBA8(196, 164, 96, 40 + d / 3);
					else if (wxc == WX_HAIL) col = RGBA8(220, 230, 240, 36 + d / 3);
					else if (wxc == WX_PETAL) col = RGBA8(230, 150, 170, 30 + d / 4);
					if (m_ovQuads.size() > 10000) break;
					quad(x, z, col, 0, y);
					drawn++;
				}
			}
		}
		s_stableN = m_ovQuads.size();
		s_keyS = keyS;
	}
	// 経路
	if (m_phase == PH_P_MOVE && m_pathN > 1) {
		for (int i = 1; i < m_pathN; i++) {
			int p = m_path[i];
			int px = PackX(p), pz = PackZ(p);
			quad(px, pz, RGBA8(255, 240, 140, 200), .04f, m.WalkY(px, pz, PackDeck(p)), PackDeck(p), 4);
		}
	}
	if (m_phase == PH_P_SKILLS && m_skillPreview >= 0) {
		const SkillDef& sd = SkillInfo(m_skillPreview);
		int rmin = SkillCastRangeMin(u, m_skillPreview), rmax = SkillCastRangeMax(u, m_skillPreview);
		BOOL friendly = sd.kind == SK_HEAL || sd.kind == SK_BUFF;
		DWORD aim = friendly ? RGBA8(90, 255, 150, 110) : RGBA8(255, 80, 60, 100);
		if (sd.rMax == 0) {
			int ar = SkillAreaOf(u, m_skillPreview);
			for (int z = 0; z < MAPN; z++) for (int x = 0; x < MAPN; x++)
				if (Dist(x, z, u.x, u.z) <= ar) paintOpen(x, z, RGBA8(255, 210, 70, 160), .04f);
		} else {
			for (int dz = -rmax; dz <= rmax; dz++) for (int dx = -rmax; dx <= rmax; dx++) {
				int d = abs(dx) + abs(dz);
				if (d < rmin || d > rmax) continue;
				int tx = u.x + dx, tz = u.z + dz;
				if (!Map::In(tx, tz)) continue;
				if (!friendly) {
					int aL = LayerOn(m.At(u.x, u.z), u.deck) ? u.deck : 0;
					BOOL ok = FALSE;
					for (int L = 0; L < LAY_N; L++) if (AttackReachLayer(m_b, u.x, u.z, aL, rmin, rmax, tx, tz, L, true)) ok = TRUE;
					if (!ok) continue;
				}
				paintOpen(tx, tz, aim, .033f);
			}
			int ax = u.x, az = u.z;
			if (m_cursorValid) {
				int d = abs(m_cx - u.x) + abs(m_cz - u.z);
				if (d >= rmin && d <= rmax && Map::In(m_cx, m_cz)) { ax = m_cx; az = m_cz; }
			}
			int len = SkillAreaOf(u, m_skillPreview);
			if (len <= 0 && sd.shape != SH_RADIUS) len = 1;
			if (len > 0 || sd.shape != SH_RADIUS) {
				for (int z = 0; z < MAPN; z++) for (int x = 0; x < MAPN; x++)
					if (ShapeCell(sd.shape, len, u.x, u.z, ax, az, x, z)) paintOpen(x, z, RGBA8(255, 210, 70, 170), .045f);
			}
		}
	}
	// スキル効果範囲
	if (m_phase == PH_P_SKILLTARGET && m_cmdSkill >= 0 && m_cursorValid) {
		const SkillDef& sd = SkillInfo(m_cmdSkill);
		if ((sd.area > 0 || sd.shape != SH_RADIUS) && sd.rMax > 0 && m_ovAtk[m_cz][m_cx]) {
			int len = SkillAreaOf(u, m_cmdSkill);
			if (len <= 0) len = 1;
			for (int z = 0; z < MAPN; z++) for (int x = 0; x < MAPN; x++) {
				if (!ShapeCell(sd.shape, len, u.x, u.z, m_cx, m_cz, x, z)) continue;
				paintOpen(x, z, RGBA8(255, 210, 70, 170), .045f);
			}
		}
	}
	if (m_phase == PH_P_SKILLTARGET && m_cmdSkill >= 0 && IsFormSkill(m_cmdSkill)) {
		int tx = u.x, tz = u.z;
		if (m_cursorValid) { tx = m_cx; tz = m_cz; }
		FormMark mk[12];
		int nm = FormMarks(FormOf(m_cmdSkill), mk, 12);
		for (int i = 0; i < nm; i++) {
			if (mk[i].foe) continue;
			if (mk[i].onFoe && tx == u.x && tz == u.z) continue;
			int ox, oz;
			FormMarkPos(u, tx, tz, mk[i], ox, oz);
			if (!Map::In(ox, oz) || (ox == u.x && oz == u.z)) continue;
			int who = m_b.UnitAt(ox, oz);
			BOOL filled = who >= 0 && who != m_cur && m_b.u[who].alive && m_b.u[who].team == u.team;
			paintOpen(ox, oz, filled ? RGBA8(70, 210, 110, 200) : RGBA8(240, 190, 50, 170), .055f);
		}
	}
	// グリッド（カーソル周辺）
	if (TacGridOn(m_save) && m_cursorValid && (m_phase == PH_P_MOVE || m_phase == PH_P_TARGET || m_phase == PH_P_SKILLTARGET)) {
		for (int dz = -4; dz <= 4; dz++) for (int dx = -4; dx <= 4; dx++) {
			int tx = m_cx + dx, tz = m_cz + dz;
			if (!Map::In(tx, tz) || TacOffMap(m.At(tx, tz)) || m_ovMove[tz][tx] || m_ovAtk[tz][tx]) continue;
			int a = 50 - (abs(dx) + abs(dz)) * 6;
			if (a > 0) quad(tx, tz, RGBA8(255, 255, 255, a), .03f, layY(tx, tz), layY(tx, tz) > -900.f ? m_cLayer : -1, 6);
		}
	}
	s_keyD = keyD;
	s_have = 1;
	m_ovDirty = FALSE;
}

// ============================================================ 入力（戦闘）
static bool RaySlab(const V3& org, const V3& dir, float x0, float y0, float z0, float x1, float y1, float z1, float& tHit)
{
	float tmin = 0.02f, tmax = 1e9f;
	float b0[3] = { x0, y0, z0 }, b1[3] = { x1, y1, z1 };
	float o[3] = { org.x, org.y, org.z }, d[3] = { dir.x, dir.y, dir.z };
	for (int a = 0; a < 3; a++) {
		if (fabsf(d[a]) < 1e-8f) {
			if (o[a] < b0[a] || o[a] > b1[a]) return false;
		} else {
			float inv = 1.f / d[a];
			float ta = (b0[a] - o[a]) * inv, tb = (b1[a] - o[a]) * inv;
			if (ta > tb) { float s = ta; ta = tb; tb = s; }
			if (ta > tmin) tmin = ta;
			if (tb < tmax) tmax = tb;
			if (tmin > tmax) return false;
		}
	}
	tHit = tmin;
	return true;
}

enum { kMoveLayerMargin = 2 };

static int CellInMoveField(const Reach& r, int x, int z)
{
	if (!Map::In(x, z)) return 0;
	return ReachBestCost(r, x, z) >= 0 ? 1 : 0;
}

static int MoveFieldNear(const Reach& r, int x, int z, int margin)
{
	if (CellInMoveField(r, x, z)) return 1;
	for (int dz = -margin; dz <= margin; dz++) for (int dx = -margin; dx <= margin; dx++) {
		if (!dx && !dz) continue;
		if (max(abs(dx), abs(dz)) > margin) continue;
		if (CellInMoveField(r, x + dx, z + dz)) return 1;
	}
	return 0;
}

// 青マスが一つの層だけなら、いまの階を優先する。同じ高さで届くなら上の床へ吸い上げない。
static int MoveRangeLayer(const Reach& r, const Map& m, int x, int z, int unitL, float unitY)
{
	if (!Map::In(x, z)) return -1;
	const Cell& c = m.At(x, z);
	int n = CellLayN(c), best = -1, bestSc = -1;
	for (int L = 0; L < n; L++) {
		if (ReachCostAt(r, L, x, z) < 0) continue;
		float y = m.WalkY(x, z, L);
		int sc = 4;
		if (ReachCanStopLayer(r, x, z, L)) sc += 4;
		if (unitY > -1e8f && fabsf(y - unitY) <= 0.95f) sc += 12;
		else if (L == unitL && (unitY <= -1e8f || fabsf(y - unitY) <= 1.8f)) sc += 8;
		if (sc > bestSc) { bestSc = sc; best = L; }
	}
	if (best >= 0) return best;
	if (!MoveFieldNear(r, x, z, kMoveLayerMargin)) return -1;
	for (int L = 0; L < n; L++) {
		int tr = LayerTr(c, L);
		if (TerrainInfo(tr).costFoot >= 99 && !TerrainInfo(tr).flyOk) continue;
		float y = m.WalkY(x, z, L);
		int sc = 0;
		if (unitY > -1e8f && fabsf(y - unitY) <= 0.95f) sc += 6;
		else if (L == unitL && (unitY <= -1e8f || fabsf(y - unitY) <= 1.8f)) sc += 4;
		if (sc > bestSc) { bestSc = sc; best = L; }
	}
	return (bestSc >= 4) ? best : -1;
}

// 青マスのうち、指定の高さに一番近い層。
static int BlueLayerNearY(const Reach& r, const Map& m, int x, int z, float wantY, float band, int& outL, float& outDy)
{
	if (!Map::In(x, z)) return 0;
	const Cell& c = m.At(x, z);
	int n = CellLayN(c);
	int best = -1;
	float bestDy = band, bestY = -1e9f;
	for (int L = 0; L < n; L++) {
		if (ReachCostAt(r, L, x, z) < 0) continue;
		float y = m.WalkY(x, z, L);
		float dy = fabsf(y - wantY);
		if (dy > band) continue;
		if (best < 0 || dy < bestDy - 0.02f || (fabsf(dy - bestDy) <= 0.02f && y > bestY)) {
			best = L;
			bestDy = dy;
			bestY = y;
		}
	}
	if (best < 0) return 0;
	outL = best;
	outDy = bestDy;
	return 1;
}

// 下の床に当たった視線を、上の青マスの高さで引き直す。層だけ替えると、斜めから見たマスがずれる。
static int RepickUpperBlue(const Reach& r, const Map& m, const V3& org, const V3& dir, int& bx, int& bz, int& bl)
{
	if (!Map::In(bx, bz) || fabsf(dir.y) < 1e-4f) return 0;
	for (int guard = 0; guard < 3; guard++) {
		if (!Map::In(bx, bz)) return guard > 0 ? 1 : 0;
		const Cell& c = m.At(bx, bz);
		int n = CellLayN(c);
		int nBlue = 0, top = -1;
		float topY = -1e9f;
		for (int L = 0; L < n; L++) {
			if (ReachCostAt(r, L, bx, bz) < 0) continue;
			nBlue++;
			float y = m.WalkY(bx, bz, L);
			if (top < 0 || y > topY + 0.02f || (fabsf(y - topY) <= 0.02f && L > top)) {
				topY = y;
				top = L;
			}
		}
		if (nBlue < 2 || top < 0) return guard > 0 ? 1 : 0;
		float hitY = m.WalkY(bx, bz, bl);
		// 下の床に当たっているときは上へ持ち上げない。上の青マス範囲の外は下レイヤーのまま。
		if (fabsf(hitY - topY) > 0.20f) return guard > 0 ? 1 : 0;
		float tPlane = (topY - org.y) / dir.y;
		if (!(tPlane > 0.05f && tPlane < 280.f)) { bl = top; return 1; }
		V3 p = org + dir * tPlane;
		int ix = (int)floorf(p.x), iz = (int)floorf(p.z);
		int shift = abs(ix - bx) + abs(iz - bz);
		int lift = fabsf(hitY - topY) > 0.20f;
		if (shift < 2 && !(lift && shift >= 1)) { bl = top; return 1; }
		int hx = -1, hz = -1, hL = -1;
		int cand = -1;
		float dy = 0.f;
		if (BlueLayerNearY(r, m, ix, iz, topY, 1.35f, cand, dy)) {
			hx = ix; hz = iz; hL = cand;
		} else {
			float bestD = 1e9f;
			for (int dz = -1; dz <= 1; dz++) for (int dx = -1; dx <= 1; dx++) {
				if (!dx && !dz) continue;
				int sx = ix + dx, sz = iz + dz;
				cand = -1;
				if (!BlueLayerNearY(r, m, sx, sz, topY, 1.35f, cand, dy)) continue;
				float ddx = (sx + 0.5f) - p.x, ddz = (sz + 0.5f) - p.z;
				float d = ddx * ddx + ddz * ddz;
				if (hx < 0 || d < bestD) { hx = sx; hz = sz; hL = cand; bestD = d; }
			}
		}
		if (hx < 0) { bl = top; return 1; }
		bx = hx; bz = hz; bl = hL;
		int top2 = -1, nBlue2 = 0;
		float top2Y = -1e9f;
		const Cell& c2 = m.At(bx, bz);
		int n2 = CellLayN(c2);
		for (int L = 0; L < n2; L++) {
			if (ReachCostAt(r, L, bx, bz) < 0) continue;
			nBlue2++;
			float y = m.WalkY(bx, bz, L);
			if (top2 < 0 || y > top2Y + 0.02f || (fabsf(y - top2Y) <= 0.02f && L > top2)) {
				top2Y = y;
				top2 = L;
			}
		}
		if (top2 < 0) return 1;
		if (nBlue2 < 2 || top2Y <= topY + 1.35f) { bl = top2; return 1; }
		bl = top2;
	}
	return 1;
}

BOOL Game::PickCell(float sx, float sy, int& cx, int& cz, int* outLayer) const
{
	V3 org, dir;
	m_r.ScreenRay(sx, sy, org, dir);
	const Map& m = m_b.map;
	int maxH = MAXH;
	for (int z = 0; z < MAPN; z++) for (int x = 0; x < MAPN; x++) {
		const Cell& c = m.At(x, z);
		if (c.t == T_VOID && c.nLay < 2) continue;
		int n = CellLayN(c);
		for (int L = 0; L < n; L++) {
			int h = LayerHt(c, L);
			if (h > maxH) maxH = h;
		}
	}
	float top = TacHToY(maxH + 6) + 2.f;
	float t0 = 0.f, t1 = 380.f;
	if (!RaySlab(org, dir, -1.f, -4.f, -1.f, (float)MAPN + 1.f, top, (float)MAPN + 1.f, t0)) return FALSE;
	float hlen = sqrtf(dir.x * dir.x + dir.z * dir.z);
	float dt = hlen > 0.15f ? (0.16f / hlen) : 0.16f;
	if (dt > 0.20f) dt = 0.20f;
	t1 = t0 + 380.f;
	float bestT = 1e9f, bestY = -1e9f;
	int bx = -1, bz = -1, bl = 0;
	int prevX = -9999, prevZ = -9999;
	float prefY = (m_cursorValid && Map::In(m_cx, m_cz)) ? m.WalkY(m_cx, m_cz, m_cLayer) : -1e9f;
	int prefL = m_cLayer;
	float unitY = (m_cur >= 0 && m_cur < m_b.nUnits) ? m_b.u[m_cur].py : prefY;
	int unitL = (m_cur >= 0 && m_cur < m_b.nUnits) ? m_b.u[m_cur].deck : prefL;
	BOOL targeting = (m_phase == PH_P_TARGET || m_phase == PH_P_SKILLTARGET || m_phase == PH_P_SHOVE);
	BOOL moving = (m_phase == PH_P_MOVE);
	int bestSc = -1;
	int bestReach = 0;
	float nearT = 1e9f;
	int nx = -1, nz = -1, nL = -1;
	for (float t = t0; t < t1; t += dt) {
		V3 p = org + dir * t;
		if (p.y < -4.f && dir.y <= 0.f) break;
		int ix = (int)floorf(p.x), iz = (int)floorf(p.z);
		if (!Map::In(ix, iz)) { prevX = prevZ = -9999; continue; }
		if (ix == prevX && iz == prevZ) continue;
		prevX = ix; prevZ = iz;
		const Cell& c = m.At(ix, iz);
		if (c.t == T_VOID && CellLayN(c) < 2) continue;
		int n = CellLayN(c);
		for (int L = 0; L < n; L++) {
			int tr = LayerTr(c, L);
			if (TerrainInfo(tr).costFoot >= 99 && !TerrainInfo(tr).flyOk) continue;
			float y = m.WalkY(ix, iz, L);
			float y0 = (L == 0 && c.h <= MAXH) ? y - 0.16f : y - 0.56f;
			float th = 0;
			if (moving && ReachCostAt(m_reach, L, ix, iz) >= 0) {
				float thTop = 0;
				// 床の面だけを見る。下側の厚い判定だと、横から下の青マスを狙っても上の床に吸われる。
				if (RaySlab(org, dir, (float)ix, y - 0.12f, (float)iz, (float)ix + 1.f, y + 0.08f, (float)iz + 1.f, thTop) && thTop < nearT) {
					nearT = thTop; nx = ix; nz = iz; nL = L;
				}
			}
			if (!RaySlab(org, dir, (float)ix, y0, (float)iz, (float)ix + 1.f, y + 0.06f, (float)iz + 1.f, th)) continue;
			int sc = 0;
			int reach = 0;
			BOOL sameUnitFloor = (unitY > -1e8f && fabsf(y - unitY) <= 0.95f);
			BOOL samePrefFloor = (prefY > -1e8f && fabsf(y - prefY) <= 0.95f);
			if (sameUnitFloor) sc += 4;
			if (samePrefFloor) sc += 1;
			if (targeting && (m_ovAtkLay[iz][ix] & TacLayBit(L))) sc += 6;
			if (moving && ReachCostAt(m_reach, L, ix, iz) >= 0) {
				reach = 1;
				sc += 12;
				if (ReachCanStopLayer(m_reach, ix, iz, L)) sc += 4;
			} else if (moving && MoveFieldNear(m_reach, ix, iz, kMoveLayerMargin) && sameUnitFloor) {
				reach = 1;
				sc += 10;
			}
			BOOL better = FALSE;
			if (reach != bestReach) better = reach ? TRUE : FALSE;
			else if (sc > bestSc) better = TRUE;
			else if (sc == bestSc && sameUnitFloor && th <= bestT + 0.18f) better = TRUE;
			else if (sc == bestSc && th < bestT - 0.08f) better = TRUE;
			if (!better) continue;
			bestSc = sc; bestT = th; bestY = y; bx = ix; bz = iz; bl = L; bestReach = reach;
		}
	}
	// 青マスの面に当たった層をそのまま使う。同じマスに上下とも届くとき、今の階へ吸い寄せるとカメラを横にしても上しか選べない。
	BOOL sawBlue = FALSE;
	if (outLayer && moving && nx >= 0) {
		bx = nx; bz = nz; bl = nL;
		sawBlue = TRUE;
	}
	if (bx < 0) return FALSE;
	if (outLayer && moving && !sawBlue) {
		int ml = MoveRangeLayer(m_reach, m, bx, bz, unitL, unitY);
		if (ml >= 0) bl = ml;
	}
	cx = bx; cz = bz;
	if (outLayer) *outLayer = bl;
	return TRUE;
}

// 死者は占有マスに残さない。蘇生対象は味方だけ。敵の遺体は拾わない。
static int CorpseAt(const Battle& b, int x, int z)
{
	if (!Map::In(x, z)) return -1;
	for (int i = 0; i < b.nUnits; i++) {
		const Unit& u = b.u[i];
		if (u.alive || !u.killed || u.team != TEAM_PLAYER) continue;
		int s = UnitSpan(u);
		if (x < u.x || z < u.z || x >= u.x + s || z >= u.z + s) continue;
		return i;
	}
	return -1;
}

static int ClosestLayerToHt(const Cell& c, int refH, int fallbackL)
{
	int n = CellLayN(c);
	if (n <= 1) return 0;
	int bestL = -1, bestDh = 999999;
	for (int L = 0; L < n; L++) {
		int t = LayerTr(c, L);
		if (TerrainInfo(t).costFoot >= 99 && !TerrainInfo(t).flyOk) continue;
		int dh = abs(LayerHt(c, L) - refH);
		if (dh < bestDh) { bestDh = dh; bestL = L; }
	}
	if (bestL >= 0) return bestL;
	return Clampi(fallbackL, 0, n - 1);
}

void Game::SyncCursorLayer()
{
	if (!Map::In(m_cx, m_cz)) { m_cLayer = 0; return; }
	const Cell& c = m_b.map.At(m_cx, m_cz);
	if (m_cLayer < 0 || m_cLayer >= LAY_N) m_cLayer = 0;
	if (m_phase == PH_P_MOVE && !m_layerLock) {
		if (ReachCostAt(m_reach, m_cLayer, m_cx, m_cz) >= 0) return;
		int unitL = (m_cur >= 0 && m_cur < m_b.nUnits) ? m_b.u[m_cur].deck : m_cLayer;
		float unitY = (m_cur >= 0 && m_cur < m_b.nUnits) ? m_b.u[m_cur].py : 0.f;
		int ml = MoveRangeLayer(m_reach, m_b.map, m_cx, m_cz, unitL, unitY);
		if (ml >= 0) { m_cLayer = ml; return; }
	}
	if (LayerOn(c, m_cLayer)) {
		int t = LayerTr(c, m_cLayer);
		if (TerrainInfo(t).costFoot < 99 || TerrainInfo(t).flyOk) return;
	}
	int refH = LayerHt(c, 0);
	if (m_cur >= 0 && m_cur < m_b.nUnits && Map::In(m_b.u[m_cur].x, m_b.u[m_cur].z))
		refH = LayerHt(m_b.map.At(m_b.u[m_cur].x, m_b.u[m_cur].z), m_b.u[m_cur].deck);
	m_cLayer = ClosestLayerToHt(c, refH, 0);
}

void Game::CycleLayer(int dir)
{
	if (m_screen == SC_BASE && m_mapLook) {
		int lx = 32, lz = 32;
		if (m_showMap.nP > 0) { lx = m_showMap.pStartX[0]; lz = m_showMap.pStartZ[0]; }
		lx = Clampi((int)floorf(lx + 0.5f + m_camPan.x), 0, MAPN - 1);
		lz = Clampi((int)floorf(lz + 0.5f + m_camPan.z), 0, MAPN - 1);
		const Cell& c = m_showMap.At(lx, lz);
		int n = CellLayN(c);
		if (n < 2) n = m_r.MinimapLayers();
		if (n < 2) return;
		m_cLayer = (m_cLayer + (dir < 0 ? n - 1 : 1)) % n;
		int useL = LayerOn(c, m_cLayer) ? m_cLayer : (CellLayN(c) - 1);
		m_camPan.y = m_showMap.WalkY(lx, lz, max(0, useL)) - m_showMap.StandY(m_showMap.pStartX[0], m_showMap.pStartZ[0]);
		TacSfx(TS_CURSOR);
		return;
	}
	if (!Map::In(m_cx, m_cz)) return;
	const Cell& c = m_b.map.At(m_cx, m_cz);
	int n = CellLayN(c);
	if (n < 2) return;
	for (int k = 0; k < n; k++) {
		m_cLayer = (m_cLayer + (dir < 0 ? n - 1 : 1)) % n;
		int t = LayerTr(c, m_cLayer);
		if (TerrainInfo(t).costFoot < 99 || TerrainInfo(t).flyOk) break;
	}
	m_layerLock = 1;
	if (m_cur >= 0 && m_cur < m_b.nUnits) {
		float y = m_b.map.WalkY(m_cx, m_cz, m_cLayer);
		float dy = y - m_b.u[m_cur].py;
		if (fabsf(dy) <= 0.55f) {
			m_camPan.x = 0.f;
			m_camPan.y = 0.f;
			m_camPan.z = 0.f;
		} else {
			m_camPan.x = (float)m_cx + 0.5f - m_b.u[m_cur].px;
			m_camPan.y = dy;
			m_camPan.z = (float)m_cz + 0.5f - m_b.u[m_cur].pz;
		}
	}
	UpdateHover();
}

void Game::UpdateHover()
{
	if (m_screen != SC_BATTLE) return;
	BOOL menuLook = (m_phase == PH_P_CMD || m_phase == PH_P_SKILLS || m_phase == PH_P_ITEM || m_phase == PH_P_SUMMON);
	BOOL mouseMiss = FALSE;
	if (m_dragPan && menuLook) {
		mouseMiss = FALSE;
	} else if (m_mouseSeen && !m_seqCut && !m_demo && (!m_navMode || menuLook)) {
		BOOL overUi = FALSE;
		for (auto& b : m_btnsPrev) if (m_mx >= b.x && m_my >= b.y && m_mx < b.x + b.w && m_my < b.y + b.h) overUi = TRUE;
		int prevX = m_cx, prevZ = m_cz, prevL = m_cLayer;
		int prevH = (m_cursorValid && Map::In(prevX, prevZ)) ? LayerHt(m_b.map.At(prevX, prevZ), prevL) : -1;
		int cx, cz, lay = m_cLayer;
		if (!overUi && PickCell((float)m_mx, (float)m_my, cx, cz, &lay)) {
			BOOL moved = !m_cursorValid || cx != m_cx || cz != m_cz;
			if (m_cursorValid && moved
				&& (m_phase == PH_P_MOVE || m_phase == PH_P_TARGET || m_phase == PH_P_SKILLTARGET))
				TacSfx(TS_CURSOR);
			BOOL layBlue = (m_phase == PH_P_MOVE && ReachCostAt(m_reach, lay, cx, cz) >= 0);
			if (!layBlue && moved && prevH >= 0 && abs(cx - prevX) + abs(cz - prevZ) <= 2) {
				int unitL = (m_cur >= 0 && m_cur < m_b.nUnits) ? m_b.u[m_cur].deck : m_cLayer;
				float unitY = (m_cur >= 0 && m_cur < m_b.nUnits) ? m_b.u[m_cur].py : 0.f;
				int ml = (m_phase == PH_P_MOVE) ? MoveRangeLayer(m_reach, m_b.map, cx, cz, unitL, unitY) : -1;
				if (ml >= 0)
					lay = ml;
				else {
					const Cell& nc = m_b.map.At(cx, cz);
					float pickY = m_b.map.WalkY(cx, cz, lay);
					BOOL home = (m_cur >= 0 && m_cur < m_b.nUnits && fabsf(pickY - m_b.u[m_cur].py) <= 0.95f);
					if (!home) {
						int nearL = ClosestLayerToHt(nc, prevH, lay);
						if (abs(LayerHt(nc, nearL) - prevH) <= 4 && abs(LayerHt(nc, lay) - prevH) > 8)
							lay = nearL;
					}
				}
			}
			m_cx = cx; m_cz = cz; m_cursorValid = TRUE;
			if (moved) m_layerLock = 0;
			if (!m_layerLock && (moved || lay != m_cLayer)) m_cLayer = lay;
		} else if (!overUi) {
			mouseMiss = TRUE;
		}
	}
	SyncCursorLayer();
	if (m_phase == PH_P_MOVE && !m_layerLock && m_cur >= 0 && m_cur < m_b.nUnits && m_cursorValid && Map::In(m_cx, m_cz)) {
		const Unit& cu = m_b.u[m_cur];
		if (ReachCostAt(m_reach, m_cLayer, m_cx, m_cz) < 0) {
			int ml = MoveRangeLayer(m_reach, m_b.map, m_cx, m_cz, cu.deck, cu.py);
			if (ml >= 0) m_cLayer = ml;
		}
		float cy = m_b.map.WalkY(m_cx, m_cz, m_cLayer);
		if (ReachCostAt(m_reach, m_cLayer, m_cx, m_cz) >= 0 || ReachBestCost(m_reach, m_cx, m_cz) >= 0 || fabsf(cy - cu.py) <= 0.55f)
			m_camPan.y = 0.f;
	}
	if (mouseMiss) {
		m_hoverUnit = -1;
	} else {
		m_hoverUnit = m_cursorValid ? m_b.UnitAt(m_cx, m_cz, m_cLayer) : -1;
		if (m_hoverUnit < 0 && m_cursorValid && Map::In(m_cx, m_cz))
			m_hoverUnit = m_b.UnitAt(m_cx, m_cz);
		if (m_hoverUnit >= 0 && !m_b.u[m_hoverUnit].alive && m_b.u[m_hoverUnit].team != TEAM_PLAYER) m_hoverUnit = -1;
		if (m_hoverUnit >= 0 && FieldHides(m_hoverUnit)) m_hoverUnit = -1;
		if (m_hoverUnit >= 0 && m_cursorValid && Map::In(m_cx, m_cz)) {
			const Unit& hu = m_b.u[m_hoverUnit];
			int s = UnitSpan(hu);
			if (m_cx < hu.x || m_cz < hu.z || m_cx >= hu.x + s || m_cz >= hu.z + s)
				m_hoverUnit = -1;
		}
		if (m_hoverUnit < 0 && m_cursorValid && m_phase == PH_P_SKILLTARGET)
			m_hoverUnit = CorpseAt(m_b, m_cx, m_cz);
	}
	if (m_phase == PH_P_SKILLTARGET) AimFormFace();
	{
		static int s_px = -999, s_pz = -999, s_pl = -1, s_pu = -1, s_ph = -1, s_pn = 0;
		int same = (m_phase == s_ph && m_cur == s_pu && m_cx == s_px && m_cz == s_pz && m_cLayer == s_pl);
		if (!same) m_pathN = 0;
		if (m_phase == PH_P_MOVE && m_cur >= 0 && m_cursorValid) {
			if (same) m_pathN = s_pn;
			else {
				const Unit& u = m_b.u[m_cur];
				int tx = m_cx, tz = m_cz, tPreferL = m_cLayer;
				if (!ReachCanStopLayer(m_reach, tx, tz, m_cLayer)) {
					int t = m_b.UnitAt(tx, tz, m_cLayer);
					if (t < 0) t = m_b.UnitAt(tx, tz);
					if (t >= 0 && m_b.u[t].team != u.team && m_ovAtk[tz][tx]) {
						int best = -1, bestL = u.deck, bestH = 999, bc = 999999;
						int rmin = UnitRangeMin(u), rmax = UnitRangeMax(u), foeL = m_b.u[t].deck;
						for (int z = 0; z < MAPN; z++) for (int x = 0; x < MAPN; x++) {
							if (!m_ovMove[z][x]) continue;
							int nLay = CellLayN(m_b.map.At(x, z));
							for (int L = 0; L < nLay; L++) {
								if (!ReachCanStopLayer(m_reach, x, z, L)) continue;
								if (!AttackReachLayer(m_b, x, z, L, rmin, rmax, tx, tz, foeL, true)) continue;
								int h = ReachMinHopsAt(m_reach, L, x, z);
								int c = ReachCostAt(m_reach, L, x, z) * 4 + Dist(x, z, tx, tz);
								if (h < bestH || (h == bestH && c < bc)) {
									bestH = h; bc = c; best = z * MAPN + x; bestL = L;
								}
							}
						}
						if (best >= 0) { tx = best % MAPN; tz = best / MAPN; tPreferL = bestL; }
						else { s_ph = m_phase; s_pu = m_cur; s_px = m_cx; s_pz = m_cz; s_pl = m_cLayer; s_pn = 0; return; }
					} else { s_ph = m_phase; s_pu = m_cur; s_px = m_cx; s_pz = m_cz; s_pl = m_cLayer; s_pn = 0; return; }
				}
				m_pathN = ReachPath(m_reach, u.x, u.z, tx, tz, m_path, MAPN * 4, tPreferL);
				s_ph = m_phase; s_pu = m_cur; s_px = m_cx; s_pz = m_cz; s_pl = m_cLayer; s_pn = m_pathN;
			}
		} else {
			s_ph = m_phase; s_pu = m_cur; s_px = m_cx; s_pz = m_cz; s_pl = m_cLayer; s_pn = m_pathN;
		}
	}
}

void Game::MoveCursor(int dx, int dz)
{
	V3 right = v3(-cosf(m_camYaw), 0, sinf(m_camYaw));
	V3 fwd = v3(-sinf(m_camYaw), 0, -cosf(m_camYaw));
	V3 w = right * (float)dx + fwd * (float)dz;
	int sx = 0, sz = 0;
	if (fabsf(w.x) >= fabsf(w.z) - .01f) sx = w.x > 0 ? 1 : -1;
	else sz = w.z > 0 ? 1 : -1;
	if (!m_cursorValid && m_cur >= 0) { m_cx = m_b.u[m_cur].x; m_cz = m_b.u[m_cur].z; m_cLayer = m_b.u[m_cur].deck; }
	int refH = Map::In(m_cx, m_cz) ? LayerHt(m_b.map.At(m_cx, m_cz), m_cLayer) : 0;
	m_cx = Clampi(m_cx + sx, 0, MAPN - 1);
	m_cz = Clampi(m_cz + sz, 0, MAPN - 1);
	m_cursorValid = TRUE;
	m_layerLock = 0;
	if (Map::In(m_cx, m_cz)) {
		const Cell& c = m_b.map.At(m_cx, m_cz);
		int n = CellLayN(c);
		int best = -1, bestDh = 9999, nBlue = 0, only = -1;
		if (m_phase == PH_P_MOVE) {
			for (int L = 0; L < n; L++) {
				if (ReachCostAt(m_reach, L, m_cx, m_cz) < 0) continue;
				nBlue++;
				only = L;
				int dh = abs(LayerHt(c, L) - refH);
				if (dh < bestDh) { bestDh = dh; best = L; }
			}
		}
		if (nBlue == 1) m_cLayer = only;
		else if (best >= 0) m_cLayer = best;
		else {
			int walk = 0, walkDh = 9999;
			for (int L = 0; L < n; L++) {
				int tr = LayerTr(c, L);
				if (TerrainInfo(tr).costFoot >= 99 && !TerrainInfo(tr).flyOk) continue;
				int dh = abs(LayerHt(c, L) - refH);
				if (dh < walkDh) { walkDh = dh; walk = L; }
			}
			m_cLayer = walk;
		}
	}
	m_mouseSeen = FALSE;
	m_navMode = FALSE;
	if (m_cur >= 0) {
		V3 up = v3(m_b.u[m_cur].px, m_b.u[m_cur].py, m_b.u[m_cur].pz);
		V3 cp = CellCenter(m_cx, m_cz);
		V3 d = cp - up;
		float L = Len(v3(d.x, 0, d.z));
		if (L > 3.f) m_camPan = v3(d.x, 0, d.z) * ((L - 3.f) / L);
		else m_camPan = v3(0, 0, 0);
	}
	UpdateHover();
}

BOOL Game::ChestInRange(int ui, int x, int z) const
{
	if (ui < 0 || ui >= m_b.nUnits || !Map::In(x, z)) return FALSE;
	if (m_b.map.At(x, z).gimm != GM_CHEST) return FALSE;
	const Unit& u = m_b.u[ui];
	if (!u.alive || u.team != TEAM_PLAYER) return FALSE;
	return InAttackRange(m_b, u.x, u.z, UnitRangeMin(u), UnitRangeMax(u), x, z, true) ? TRUE : FALSE;
}

int Game::GrantChestExp(int ui, BOOL queueCard)
{
	if (ui < 0 || ui >= m_b.nUnits) return 0;
	Unit& u = m_b.u[ui];
	if (u.team != TEAM_PLAYER || !u.alive) return 0;
	long long g = (long long)ExpForChest(u, m_battleStage);
	if (UnitHasPas(u, PAS_EXP2)) g = g * (100 + 40 * (PasMag(u, PAS_EXP2) < 100 ? 100 : PasMag(u, PAS_EXP2)) / 100) / 100;
	else if (UnitHasPas(u, PAS_EXP)) g = g * (100 + 20 * (PasMag(u, PAS_EXP) < 100 ? 100 : PasMag(u, PAS_EXP)) / 100) / 100;
	int topLv = 1;
	for (int i = 0; i < m_b.nUnits; i++)
		if (m_b.u[i].team == TEAM_PLAYER && m_b.u[i].ch.lv > topLv) topLv = m_b.u[i].ch.lv;
	int gap = topLv - u.ch.lv;
	if (gap > 0) {
		int pct = 100 + gap * 10;
		if (pct > 400) pct = 400;
		long long boosted = g * (long long)pct / 100;
		if (boosted > g) g = boosted;
	}
	if (g < 1) g = 1;
	if (g > 2000000000LL) g = 2000000000LL;
	long long acc = (long long)m_expGain[ui] + g;
	if (acc > 2147483647LL) acc = 2147483647LL;
	m_expGain[ui] = (int)acc;
	unsigned __int64 fromTrue = CharTrueLv(u.ch);
	long long pool = (long long)u.ch.exp + g;
	LevelUpInfo localQ[8];
	int localQN = 0;
	if (queueCard && !m_demo) {
		m_lvqN = 0;
		m_promoAsk = 0;
		BurstToGate(u, ui, m_rng, pool, m_lvq, m_lvqN, MAX_PARTY * 4);
		for (int q = 0; q < m_lvqN; q++) {
			for (int lk = 0; lk < m_lvq[q].nLearned; lk++) {
				wchar_t nm[40], lvline[120];
				UnitTitle(u, nm, 40);
				swprintf_s(lvline, L"%s  %s: %s", nm, TT(TX_BT_LEARNED), SkillLabel(m_lvq[q].learned[lk]));
				AddLog(lvline, RGBA8(255, 226, 150));
			}
		}
	} else {
		BurstToGate(u, ui, m_rng, pool, localQ, localQN, 8);
		for (int q = 0; q < localQN; q++) {
			for (int lk = 0; lk < localQ[q].nLearned; lk++) {
				wchar_t nm[40], lvline[120];
				UnitTitle(u, nm, 40);
				swprintf_s(lvline, L"%s  %s: %s", nm, TT(TX_BT_LEARNED), SkillLabel(localQ[q].learned[lk]));
				AddLog(lvline, RGBA8(255, 226, 150));
			}
		}
	}
	if (CharTrueLv(u.ch) >= ~0ull) pool = 0;
	if (pool < 0) pool = 0;
	if (pool > 2000000000LL) pool = 2000000000LL;
	u.ch.exp = (int)pool;
	u.hpShow = (float)u.hp;
	m_dispHp[ui] = (float)u.hp;
	unsigned __int64 nowTrue = CharTrueLv(u.ch);
	if (nowTrue != fromTrue) {
		wchar_t nm[40], lvline[180];
		UnitTitle(u, nm, 40);
		swprintf_s(lvline, L"%s  %s  %s%s → %s%s", nm, TT(TX_BT_LEVELUP), TT(TX_MISC_LV), TacNumU64(fromTrue), TT(TX_MISC_LV), TacNumU64(nowTrue));
		AddLog(lvline, RGBA8(140, 255, 150));
		if (!queueCard && !m_demo) {
			TacSfx(TS_LEVEL);
			AddBanner(TT(TX_BT_LEVELUP), lvline, RGBA8(140, 255, 150), 1, 1.8f, MSG_RISE);
		}
	}
	return (int)g;
}

BOOL Game::OpenChestAt(int ui, int x, int z)
{
	if (!ChestInRange(ui, x, z)) return FALSE;
	Unit& u = m_b.u[ui];
	Cell& c = m_b.map.At(x, z);
	int gp = c.gparam;
	int it = -1;
	if (gp == 0) it = IT_HERB;
	else if (gp == 1) it = IT_ORE;
	else if (gp == 2) it = IT_CRYSTAL;
	else if (gp >= 3) it = IT_SHARD;
	int cashed = (it >= 0 && it < IT_COUNT) ? GainItemN(m_save, it, 1) : 0;
	BOOL opener = CanOpenDoor(u);
	int add = max(1, u.ch.stat[S_HP] * (opener ? 45 : 30) / 100);
	u.hp = min(u.ch.stat[S_HP], u.hp + add);
	int addMp = max(1, u.ch.stat[S_MP] * (opener ? 40 : 25) / 100);
	u.mp = min(u.ch.stat[S_MP], u.mp + addMp);
	u.hpShow = (float)u.hp;
	if (opener || gp == 2) u.mulTurns = max(u.mulTurns, 3);
	c.gimm = GM_NONE;
	c.prop = PK_NONE;
	int xp = GrantChestExp(ui, TRUE);
	const wchar_t* in = L"";
	if (it == IT_HERB) in = TT(TX_IT_HERB);
	else if (it == IT_ORE) in = TT(TX_IT_ORE);
	else if (it == IT_CRYSTAL) in = TT(TX_IT_CRYSTAL);
	else if (it == IT_SHARD) in = TT(TX_IT_SHARD);
	wchar_t cash[32];
	if (cashed > 0) swprintf_s(cash, L"+%sG", TacNum(cashed));
	const wchar_t* shown = cashed > 0 ? cash : in;
	wchar_t msg[200];
	if (it >= 0)
		swprintf_s(msg, L"%s  %s  %s+%s  %s +%s", TT(TX_GM_CHEST), shown, TT(TX_ST_HP), TacNum(add), TT(TX_MISC_EXP), TacNum(xp));
	else
		swprintf_s(msg, L"%s  %s+%s  %s +%s", TT(TX_GM_CHEST), TT(TX_ST_HP), TacNum(add), TT(TX_MISC_EXP), TacNum(xp));
	V3 p = CellCenter(x, z);
	AddPopup(p + v3(0, 1.1f, 0), msg, RGBA8(255, 224, 110), 1, MSG_RISE, 0, 3.8f);
	AddLog(msg, RGBA8(255, 224, 110));
	FaceTowards(ui, x, z);
	TacSfx(TS_CHEST);
	m_r.BuildTerrain(m_b.map);
	return TRUE;
}

BOOL Game::HasAttackTarget(int ui) const
{
	for (int i = 0; i < m_b.nUnits; i++) if (CanTarget(ui, i, -1)) return TRUE;
	if (ui < 0 || ui >= m_b.nUnits) return FALSE;
	const Unit& u = m_b.u[ui];
	int rmin = UnitRangeMin(u), rmax = UnitRangeMax(u);
	for (int dz = -rmax; dz <= rmax; dz++) for (int dx = -rmax; dx <= rmax; dx++) {
		int x = u.x + dx, z = u.z + dz;
		if (ChestInRange(ui, x, z)) return TRUE;
	}
	return FALSE;
}

BOOL Game::CursorInAttackRange() const
{
	if (!m_cursorValid || m_cur < 0 || !Map::In(m_cx, m_cz)) return FALSE;
	if (m_phase != PH_P_TARGET && m_phase != PH_P_SKILLTARGET) return FALSE;
	int v = m_ovAtk[m_cz][m_cx];
	if (v != 1 && v != 3 && v != 4 && v != 7) return FALSE;
	int L = m_cLayer;
	if (L < 0 || L >= LAY_N) L = 0;
	unsigned long long lay = m_ovAtkLay[m_cz][m_cx];
	if (!lay) return TRUE;
	return (lay & TacLayBit(L)) != 0;
}

BOOL Game::CanTarget(int ui, int t, int skill) const
{
	if (t < 0 || t >= m_b.nUnits) return FALSE;
	const Unit& u = m_b.u[ui];
	const Unit& d = m_b.u[t];
	if (skill >= 0 && SkillInfo(skill).effect == EF_RAISE) {
		if (d.team != u.team) return FALSE;
		if (d.alive) {
			if (d.hp >= d.ch.stat[S_HP]) return FALSE;
		} else {
			if (!d.killed || !RaisePlaceable(m_b, d)) return FALSE;
		}
		int dist = 9999;
		int s = UnitSpan(d);
		int sa = UnitSpan(u);
		for (int az = 0; az < sa; az++) for (int ax = 0; ax < sa; ax++)
			for (int dz = 0; dz < s; dz++) for (int dx = 0; dx < s; dx++)
				dist = min(dist, abs((u.x + ax) - (d.x + dx)) + abs((u.z + az) - (d.z + dz)));
		if (dist <= 0) return TRUE;
		int add = StandRangeAdd(m_b.map, u.x, u.z, u.deck, d.x, d.z, d.deck);
		if (add < 0) return FALSE;
		int rmin = SkillCastRangeMin(u, skill), rmax = SkillCastRangeMax(u, skill);
		return dist + add >= rmin && dist + add <= rmax;
	}
	if (!d.alive) return FALSE;
	if (u.team == TEAM_PLAYER && d.team == TEAM_ENEMY && FieldHides(t)) return FALSE;
	if (skill < 0) {
		if (d.team == u.team) return FALSE;
		return InRangeOfUnit(m_b, u, u.x, u.z, UnitRangeMin(u), UnitRangeMax(u), d, true);
	}
	const SkillDef& sd = SkillInfo(skill);
	BOOL friendly = sd.kind == SK_HEAL || sd.kind == SK_BUFF;
	if (friendly != (d.team == u.team)) return FALSE;
	if (sd.effect == EF_REACT && (t == ui || d.ct >= 1000)) return FALSE;
	int rmin = SkillCastRangeMin(u, skill), rmax = SkillCastRangeMax(u, skill);
	if (friendly) {
		int add = StandRangeAdd(m_b.map, u.x, u.z, u.deck, d.x, d.z, d.deck);
		if (add < 0) return FALSE;
		int dist = 9999, sa = UnitSpan(u), sdn = UnitSpan(d);
		for (int az = 0; az < sa; az++) for (int ax = 0; ax < sa; ax++)
			for (int dz = 0; dz < sdn; dz++) for (int dx = 0; dx < sdn; dx++)
				dist = min(dist, abs((u.x + ax) - (d.x + dx)) + abs((u.z + az) - (d.z + dz)));
		if (dist + add < rmin || dist + add > rmax) return FALSE;
	} else if (!InRangeOfUnit(m_b, u, u.x, u.z, rmin, rmax, d, true)) return FALSE;
	if (IsFormSkill(skill) && !FormFits(m_b, ui, skill, d.x, d.z)) return FALSE;
	return SkillTargetHelps(m_b, ui, skill, t) ? TRUE : FALSE;
}

void Game::OpenCommand()
{
	m_phase = PH_P_CMD;
	m_phaseT = 0;
	m_statOpen = 0;
	m_statEq = 0;
	TacSfx(TS_OPEN);
	m_navMode = TRUE;
	m_focusId = HasAttackTarget(m_cur) ? ID_BT_ATTACK : ID_BT_WAIT;
	ComputeOverlays();
}

static const wchar_t* RaiseNoRoomWord();

void Game::BattleConfirmCursor()
{
	if (m_cur < 0 || !m_cursorValid) return;
	Unit& u = m_b.u[m_cur];
	if (m_phase == PH_P_MOVE) {
		if (m_b.map.At(m_cx, m_cz).t == T_DOOR && Dist(u.x, u.z, m_cx, m_cz) == 1) {
			BOOL fence = m_b.map.At(m_cx, m_cz).gimm == GM_FENCE;
			if (fence || CanOpenDoor(u)) {
				OpenDoor(m_b, m_cx, m_cz);
				AddPopup(CellCenter(m_cx, m_cz) + v3(0, .6f, 0), TT(fence ? TX_BT_FENCE : TX_BT_DOOR), RGBA8(220, 200, 140), 1, MSG_SLAB);
				{ wchar_t nm[40], lg[96]; UnitTitle(u, nm, 40); swprintf_s(lg, L"%s  %s", nm, TT(fence ? TX_BT_FENCE : TX_BT_DOOR)); AddLog(lg, RGBA8(220, 200, 140)); }
				TacSfx(TS_DOOR);
				m_r.BuildTerrain(m_b.map);
				FinishUnitTurn(1);
				return;
			}
		}
		if (CanTerrace(m_b, m_cur, m_cx, m_cz)) { ApplyTerrace(m_cx, m_cz); return; }
		if (m_cx == u.x && m_cz == u.z && m_cLayer == u.deck) { OpenCommand(); return; }
		if (ChestInRange(m_cur, m_cx, m_cz)) {
			if (OpenChestAt(m_cur, m_cx, m_cz)) {
				if (!m_demo && m_lvqN > 0) { m_phase = PH_LEVELUP; m_lvqCur = 0; m_lvT = 0; m_navMode = TRUE; m_focusId = ID_BT_LVOK; TacSfx(TS_LEVEL); }
				else FinishUnitTurn(1);
				return;
			}
		}
		if (ReachCanStopLayer(m_reach, m_cx, m_cz, m_cLayer)) {
			m_moved = 1;
			StartMove(m_cur, m_cx, m_cz, PH_P_CMD);
			return;
		}
		int t = m_b.UnitAt(m_cx, m_cz, m_cLayer);
		if (t >= 0 && m_b.u[t].team != u.team) {
			if (CanTarget(m_cur, t, -1)) {
				m_target = t;
				m_phase = PH_P_TARGET;
				ComputeOverlays();
				return;
			}
			if (m_pathN > 1) {
				int dst = m_path[m_pathN - 1];
				m_target = t;
				m_moved = 1;
				m_cLayer = PackDeck(dst);
				StartMove(m_cur, PackX(dst), PackZ(dst), PH_P_TARGET);
				return;
			}
		}
		AddPopup(CellCenter(m_cx, m_cz) + v3(0, .5f, 0), L"×", RGBA8(255, 120, 110), 1, MSG_DROP);
		TacSfx(TS_ERROR);
		return;
	}
	if (m_phase == PH_P_SHOVE) {
		int t = m_b.UnitAt(m_cx, m_cz, m_cLayer);
		if (CanShove(m_b, m_cur, t, NULL, NULL)) {
			int nx, nz;
			CanShove(m_b, m_cur, t, &nx, &nz);
			Unit& d = m_b.u[t];
			int hp0 = d.hp;
			DoShove(m_b, m_cur, t);
			V3 p = UnitGroundPos(d);
			d.px = p.x; d.py = p.y; d.pz = p.z;
			AddPopup(p + v3(0, m_act[t].height, 0), TT(TX_BT_SHOVE), RGBA8(255, 220, 140), 1, MSG_SLAB);
			{ wchar_t an[40], dn[40], lg[96]; UnitTitle(m_b.u[m_cur], an, 40); UnitTitle(d, dn, 40); swprintf_s(lg, L"%s  %s  %s", an, TT(TX_BT_SHOVE), dn); AddLog(lg, RGBA8(255, 220, 140)); }
			if (WakeNearPlayers(m_b, TAC_NOTICE_STEPS)) { AddLog(TT(TX_BT_REIN), RGBA8(255, 210, 120)); AddBanner(TT(TX_BT_REIN), NULL, RGBA8(255, 210, 120), 1, 1.4f, MSG_DEPTH); }
			if (d.hp >= hp0) {
				TacSfx(d.team == TEAM_PLAYER ? TS_HURT : TS_HIT);
				FinishUnitTurn(1);
				return;
			}
			// 奈落・溶岩へ落とした分は通常の命中と同じく撃破処理・報酬・経験値を通す。
			wchar_t s[24];
			swprintf_s(s, L"%d", hp0 - d.hp);
			AddPopup(p + v3(0, m_act[t].height + .3f, 0), s, RGBA8(255, 255, 255), 0, MSG_BURST, .15f);
			Strike& sk = m_strk[0];
			memset(&sk, 0, sizeof(sk));
			sk.attacker = m_cur; sk.defender = t; sk.skill = -1;
			sk.dmg = hp0 - d.hp; sk.hit = 1; sk.kill = d.hp <= 0;
			m_strkN = 1;
			d.flash = 1.f;
			if (d.hp <= 0) {
				d.alive = 1;
				d.killed = 0;
				TacSfx(d.team == TEAM_PLAYER ? TS_FALL : TS_DEATH);
			} else {
				TacSfx(d.team == TEAM_PLAYER ? TS_HURT : TS_HIT);
				ActorPlay(m_act[t], CL_HIT_A, 0, .06f);
			}
			FinishSeq();
		} else TacSfx(TS_ERROR);
		return;
	}
	if (m_phase == PH_P_TARGET) {
		int t = m_b.UnitAt(m_cx, m_cz, m_cLayer);
		if (CanTarget(m_cur, t, -1)) BeginAttack(m_cur, t, -1, m_cx, m_cz);
		else if (ChestInRange(m_cur, m_cx, m_cz) && OpenChestAt(m_cur, m_cx, m_cz)) {
			if (!m_demo && m_lvqN > 0) { m_phase = PH_LEVELUP; m_lvqCur = 0; m_lvT = 0; m_navMode = TRUE; m_focusId = ID_BT_LVOK; TacSfx(TS_LEVEL); }
			else FinishUnitTurn(1);
		}
		return;
	}
	if (m_phase == PH_P_SKILLTARGET && m_cmdSkill >= 0) {
		const SkillDef& sd = SkillInfo(m_cmdSkill);
		if (sd.rMax == 0) {
			if (!SkillAimHelps(m_b, m_cur, m_cmdSkill, u.x, u.z)) {
				int c = sd.effect == EF_RAISE ? CorpseAt(m_b, u.x, u.z) : -1;
				if (c >= 0 && !RaisePlaceable(m_b, m_b.u[c])) AddBanner(RaiseNoRoomWord(), NULL, RGBA8(255, 180, 160), 2, 1.8f, MSG_DROP);
				else AddBanner(TT(TX_BT_NOTARGET), NULL, RGBA8(255, 180, 160), 2, 1.4f, MSG_DROP);
				TacSfx(TS_ERROR);
				return;
			}
			BeginAttack(m_cur, m_cur, m_cmdSkill, u.x, u.z);
			return;
		}
		if (sd.area > 0 && m_cursorValid && m_ovAtk[m_cz][m_cx]) {
			if (!SkillAimHelps(m_b, m_cur, m_cmdSkill, m_cx, m_cz)) {
				BOOL blocked = FALSE;
				if (sd.effect == EF_RAISE) {
					for (int i = 0; i < m_b.nUnits && !blocked; i++) {
						const Unit& c = m_b.u[i];
						if (c.alive || !c.killed || c.team != u.team) continue;
						int dist = 9999, sp = UnitSpan(c);
						for (int dz = 0; dz < sp; dz++) for (int dx = 0; dx < sp; dx++)
							dist = min(dist, abs(m_cx - (c.x + dx)) + abs(m_cz - (c.z + dz)));
						if (dist <= max(0, sd.area)) blocked = !RaisePlaceable(m_b, c);
					}
				}
				if (blocked) AddBanner(RaiseNoRoomWord(), NULL, RGBA8(255, 180, 160), 2, 1.8f, MSG_DROP);
				else AddPopup(CellCenter(m_cx, m_cz) + v3(0, .5f, 0), L"×", RGBA8(255, 120, 110), 1, MSG_DROP);
				TacSfx(TS_ERROR);
				return;
			}
			int t = m_b.UnitAt(m_cx, m_cz, m_cLayer);
			if (t < 0) t = m_cur;
			BeginAttack(m_cur, t, m_cmdSkill, m_cx, m_cz);
			return;
		}
		int t = m_b.UnitAt(m_cx, m_cz, m_cLayer);
		if (sd.effect == EF_RAISE && (t < 0 || m_b.u[t].alive)) {
			int c = CorpseAt(m_b, m_cx, m_cz);
			if (c >= 0) t = c;
		}
		if (CanTarget(m_cur, t, m_cmdSkill)) BeginAttack(m_cur, t, m_cmdSkill, m_cx, m_cz);
		else if (sd.effect == EF_RAISE && t >= 0 && !m_b.u[t].alive && m_b.u[t].team == u.team && !RaisePlaceable(m_b, m_b.u[t])) {
			AddBanner(RaiseNoRoomWord(), NULL, RGBA8(255, 180, 160), 2, 1.8f, MSG_DROP);
			TacSfx(TS_ERROR);
		} else { AddPopup(CellCenter(m_cx, m_cz) + v3(0, .5f, 0), L"×", RGBA8(255, 120, 110), 1, MSG_DROP); TacSfx(TS_ERROR); }
	}
}

void Game::ApplyTerrace(int tx, int tz)
{
	if (m_cur < 0 || !CanTerrace(m_b, m_cur, tx, tz)) { TacSfx(TS_ERROR); return; }
	int chip = DoTerrace(m_b, m_cur, tx, tz);
	m_r.BuildTerrain(m_b.map);
	const Cell& c = m_b.map.At(tx, tz);
	wchar_t s[48];
	if (chip > 0) swprintf_s(s, L"%s %d", TerraceLabel(0, 1), chip);
	else if (chip < 0) swprintf_s(s, L"%s", TerraceLabel(0, 1));
	else swprintf_s(s, L"%s  H%d", TT(TX_BT_CLIMB), (int)c.h);
	AddPopup(CellCenter(tx, tz) + v3(0, .8f, 0), s, RGBA8(230, 210, 160), 1, MSG_SLAB);
	TacSfx(TS_OK_BATTLE);
	ComputeOverlays();
	FinishUnitTurn(1);
}

void Game::BattleClick(int x, int y)
{
	for (int i = 0; i < m_miniHitN && i < 3; i++) {
		if (x < m_miniX[i] || y < m_miniY[i] || x >= m_miniX[i] + m_miniS[i] || y >= m_miniY[i] + m_miniS[i]) continue;
		int nMap = m_r.MinimapLayers();
		if (nMap < 1) nMap = 1;
		if (nMap > LAY_N) nMap = LAY_N;
		int baseL = 0;
		if (nMap > 3) {
			baseL = Clampi(m_cLayer - 1, 0, nMap - 3);
		}
		int targetL = baseL + i;
		if (m_cursorValid && Map::In(m_cx, m_cz)) {
			const Cell& cc = m_b.map.At(m_cx, m_cz);
			m_cLayer = LayerOn(cc, targetL) ? targetL : max(0, CellLayN(cc) - 1);
			m_layerLock = 1;
			if (m_cur >= 0 && m_cur < m_b.nUnits) {
				float dy = m_b.map.WalkY(m_cx, m_cz, m_cLayer) - m_b.u[m_cur].py;
				if (fabsf(dy) <= 0.55f || m_cLayer == m_b.u[m_cur].deck)
					m_camPan = v3(0, 0, 0);
				else
					m_camPan = v3((float)m_cx + 0.5f - m_b.u[m_cur].px, dy, (float)m_cz + 0.5f - m_b.u[m_cur].pz);
			}
			UpdateHover();
			TacSfx(TS_CURSOR);
		}
		return;
	}
	if (m_statOpen) return;
	if (m_phase == PH_INTRO) { m_phaseT = max(m_phaseT, (m_surveyN >= 2 ? kIntroSweep : 0.35f) * TacPaceTime(m_save)); return; }
	if (m_phase != PH_P_MOVE && m_phase != PH_P_TARGET && m_phase != PH_P_SKILLTARGET && m_phase != PH_P_SHOVE) return;
	// ログも手番欄も、その下の移動先をクリックできるようにする。ボタンは先にクリックを消費する。
	int prevX = m_cx, prevZ = m_cz, prevL = m_cLayer;
	int prevH = (m_cursorValid && Map::In(prevX, prevZ)) ? LayerHt(m_b.map.At(prevX, prevZ), prevL) : -1;
	int cx, cz;
	int lay = m_cLayer;
	if (!PickCell((float)x, (float)y, cx, cz, &lay)) return;
	const Cell& pickedC = m_b.map.At(cx, cz);
	BOOL targeting = (m_phase == PH_P_TARGET || m_phase == PH_P_SKILLTARGET || m_phase == PH_P_SHOVE);
	if (targeting) {
		if (m_cursorValid && cx == prevX && cz == prevZ) lay = prevL;
		m_layerLock = 0;
		m_cx = cx; m_cz = cz; m_cLayer = lay; m_cursorValid = TRUE;
		UpdateHover();
		BattleConfirmCursor();
		return;
	}
	if (m_cursorValid && cx == prevX && cz == prevZ && CellLayN(pickedC) >= 2 && !ReachCanStopLayer(m_reach, cx, cz, prevL) && m_b.UnitAt(cx, cz, prevL) < 0) {
		// 移動中だけ。同じ多層セルをクリックしたときは近い別レイヤーへ上下切り替え。
		int nL = CellLayN(pickedC);
		int nextL = (prevL + 1) % nL;
		m_cLayer = nextL;
		m_layerLock = 1;
		float refX = m_cur >= 0 ? m_b.u[m_cur].px : m_camGoal.x;
		float refY = m_cur >= 0 ? m_b.u[m_cur].py : m_camGoal.y;
		float refZ = m_cur >= 0 ? m_b.u[m_cur].pz : m_camGoal.z;
		float dy = m_b.map.WalkY(cx, cz, nextL) - refY;
		if (fabsf(dy) <= 0.55f) m_camPan = v3(0, 0, 0);
		else m_camPan = v3(cx + 0.5f - refX, dy, cz + 0.5f - refZ);
		UpdateHover();
		TacSfx(TS_CURSOR);
		return;
	}
	{
		int unitL = (m_cur >= 0 && m_cur < m_b.nUnits) ? m_b.u[m_cur].deck : lay;
		float unitY = (m_cur >= 0 && m_cur < m_b.nUnits) ? m_b.u[m_cur].py : m_b.map.WalkY(cx, cz, lay);
		int ml = (m_phase == PH_P_MOVE && ReachCostAt(m_reach, lay, cx, cz) < 0) ? MoveRangeLayer(m_reach, m_b.map, cx, cz, unitL, unitY) : -1;
		if (ml >= 0)
			lay = ml;
		else if (m_phase != PH_P_MOVE || ReachCostAt(m_reach, lay, cx, cz) < 0) {
			float pickY = m_b.map.WalkY(cx, cz, lay);
			BOOL home = (m_cur >= 0 && fabsf(pickY - unitY) <= 0.95f);
			if (!home && prevH >= 0 && !ReachCanStopLayer(m_reach, cx, cz, lay) && m_b.UnitAt(cx, cz, lay) < 0 && CellLayN(pickedC) >= 2)
				lay = ClosestLayerToHt(pickedC, prevH, lay);
		}
	}
	m_layerLock = 0;
	m_cx = cx; m_cz = cz; m_cLayer = lay; m_cursorValid = TRUE;
	{
		float refX = m_cur >= 0 ? m_b.u[m_cur].px : m_camGoal.x;
		float refY = m_cur >= 0 ? m_b.u[m_cur].py : m_camGoal.y;
		float refZ = m_cur >= 0 ? m_b.u[m_cur].pz : m_camGoal.z;
		float dy = m_b.map.WalkY(cx, cz, m_cLayer) - refY;
		BOOL home = (m_cur >= 0 && fabsf(dy) <= 0.95f);
		BOOL onBlue = (m_phase == PH_P_MOVE && ReachCostAt(m_reach, m_cLayer, cx, cz) >= 0);
		if (home || onBlue)
			m_camPan = v3(0, 0, 0);
		else if (!ReachCanStopLayer(m_reach, cx, cz, lay) && m_b.UnitAt(cx, cz, lay) < 0 && (m_cur < 0 || cx != m_b.u[m_cur].x || cz != m_b.u[m_cur].z)) {
			m_camPan = v3(cx + 0.5f - refX, dy, cz + 0.5f - refZ);
			UpdateHover();
			TacSfx(TS_CURSOR);
			return;
		}
	}
	UpdateHover();
	BattleConfirmCursor();
}

void Game::BattleCancel()
{
	if (m_statOpen) {
		if (m_statEq) m_statEq = 0;
		else { m_statOpen = 0; m_statEq = 0; }
		TacSfx(TS_CANCEL);
		return;
	}
	int sounded = 0;
	switch (m_phase) {
	case PH_P_MOVE:
		if (m_cur >= 0 && (m_cx != m_b.u[m_cur].x || m_cz != m_b.u[m_cur].z)) {
			m_cx = m_b.u[m_cur].x; m_cz = m_b.u[m_cur].z; m_cLayer = m_b.u[m_cur].deck; m_camPan = v3(0, 0, 0); UpdateHover();
		} else { m_phaseBeforeMenu = m_phase; m_phase = PH_MENU; m_menuConfirm = 0; m_navMode = TRUE; m_focusId = ID_BT_M_RESUME; }
		sounded = 1;
		break;
	case PH_P_CMD:
		if (m_moved && m_cur >= 0) {
			Unit& u = m_b.u[m_cur];
			u.x = m_curX0; u.z = m_curZ0; u.deck = m_curDeck0; u.face = m_curFace0;
			V3 p = UnitGroundPos(u);
			u.px = p.x; u.py = p.y; u.pz = p.z;
			m_b.RebuildOcc();
			ComputeReach(m_b, m_cur, m_reach);
			m_moved = 0;
		}
		m_phase = PH_P_MOVE;
		if (m_cur >= 0) { m_cx = m_b.u[m_cur].x; m_cz = m_b.u[m_cur].z; m_cLayer = m_b.u[m_cur].deck; }
		ComputeOverlays();
		m_navMode = FALSE;
		sounded = 1;
		break;
	case PH_P_SKILLS:
		m_phase = PH_P_CMD; m_focusId = ID_BT_SKILL; m_navMode = TRUE; m_skillPreview = -1;
		sounded = 1;
		break;
	case PH_P_ITEM:
		if (m_itemAim >= 0) m_itemAim = -1;
		else { m_phase = PH_P_CMD; m_focusId = ID_BT_ITEM; m_navMode = TRUE; }
		sounded = 1;
		break;
	case PH_P_SHOVE:
		m_phase = PH_P_CMD; m_focusId = ID_BT_SHOVE; m_navMode = TRUE;
		sounded = 1;
		break;
	case PH_P_SUMMON:
		m_phase = PH_P_CMD; m_focusId = ID_BT_SUMMON; m_navMode = TRUE;
		sounded = 1;
		break;
	case PH_P_TARGET:
		if (m_target >= 0 && !m_moved) { m_target = -1; m_phase = PH_P_MOVE; ComputeOverlays(); sounded = 1; break; }
		OpenCommand();
		sounded = 1;
		break;
	case PH_P_SKILLTARGET:
		if (m_cmdFaced && m_cur >= 0) m_b.u[m_cur].face = m_cmdFace0;
		m_cmdFaced = 0;
		if (IsSummonId(m_cmdSkill)) { m_phase = PH_P_SUMMON; m_navMode = TRUE; m_focusId = ID_BT_SUM0; ComputeOverlays(); sounded = 1; break; }
		m_phase = PH_P_SKILLS; m_navMode = TRUE; m_focusId = ID_BT_SK0 + max(0, m_cmdSkill);
		if (IsCraftId(m_cmdSkill)) {
			int slot = 0;
			for (int i = 0; i < CRAFT_SLOT_N; i++) if (m_b.u[m_cur].craftEq[i] == m_cmdSkill) slot = i;
			m_focusId = ID_BT_CRAFT0 + slot;
		} else if (IsFormSkill(m_cmdSkill)) m_focusId = ID_BT_FORM0 + (m_cmdSkill - SKL_FORM0);
		ComputeOverlays();
		sounded = 1;
		break;
	case PH_MENU:
		if (m_menuConfirm) m_menuConfirm = 0;
		else m_phase = m_phaseBeforeMenu;
		sounded = 1;
		break;
	case PH_LEVELUP:
		if (!m_promoAsk && m_lvqCur == 0 && m_lvT < 2.6f * TacPaceTime(m_save)) break;
		AdvanceLevelUp();
		sounded = 1;
		break;
	default: break;
	}
	if (sounded) TacSfx(TS_CANCEL);
}

// ============================================================ 移動
// 上レイヤーがあっても、歩く身長より上なら屈まない。頭が届くときだけ 1。
static float CrouchUnderCeiling(float clearY, float bodyH)
{
	float h = bodyH > 0.4f ? bodyH : 1.75f;
	if (!(clearY < h + 0.22f)) return 0.f;
	float crouchTop = h * 0.58f + 0.10f;
	float denom = (h + 0.22f) - crouchTop;
	if (denom < 0.30f) denom = 0.30f;
	return Clampf((h + 0.22f - clearY) / denom, 0.f, 1.f);
}

static BOOL MoveNowBetweenLayers(const Map& m, const Unit& u, const int* pts, int nPts, float moveT, float bodyH)
{
	if (!pts || nPts <= 1) return FALSE;
	int seg = Clampi((int)moveT, 0, nPts - 2);
	float f = Clampf(moveT - (float)seg, 0.f, 1.f);
	int a = pts[seg], b = pts[seg + 1];
	if (PackDeck(a) != PackDeck(b)) return FALSE;
	int ax = PackX(a), az = PackZ(a), bx = PackX(b), bz = PackZ(b);
	int deck = PackDeck(a);
	float ya = m.WalkY(ax, az, deck);
	float yb = m.WalkY(bx, bz, deck);
	if (fabsf(yb - ya) > 0.95f) return FALSE;
	float off = (float)(UnitSpan(u) - 1) * 0.5f;
	float wx = Lerpf((float)ax + 0.5f + off, (float)bx + 0.5f + off, f);
	float wz = Lerpf((float)az + 0.5f + off, (float)bz + 0.5f + off, f);
	float wy = Lerpf(ya, yb, f);
	float clr = MapOverheadClearance(m, wx, wz, deck, UnitSpan(u), wy, 0);
	return CrouchUnderCeiling(clr, bodyH) > 0.02f ? TRUE : FALSE;
}

void Game::StartMove(int ui, int tx, int tz, int next)
{
	Unit& u = m_b.u[ui];
	int prefer = u.deck;
	if (u.team == TEAM_PLAYER && m_cLayer >= 0 && m_cLayer < LAY_N && ReachCostAt(m_reach, m_cLayer, tx, tz) >= 0)
		prefer = m_cLayer;
	else if (u.team != TEAM_PLAYER && m_ai.moveL >= 0 && m_ai.moveL < LAY_N && ReachCostAt(m_reach, m_ai.moveL, tx, tz) >= 0)
		prefer = m_ai.moveL;
	m_moveN = ReachPath(m_reach, u.x, u.z, tx, tz, m_movePts, MAPN * 4, prefer);
	if (m_moveN < 1) { m_movePts[0] = PackCell(u.x, u.z, u.deck); m_moveN = 1; }
	if (TacHasVar(m_b, TAC_VAR_FROST) && m_moveN >= 2) {
		int guard = 0;
		while (m_moveN < MAPN * 4 - 1 && guard++ < MAPN) {
			int last = m_movePts[m_moveN - 1];
			int x = PackX(last), z = PackZ(last);
			if (!TacFrostAt(x, z)) break;
			int prev = m_movePts[m_moveN - 2];
			int dx = x - PackX(prev), dz = z - PackZ(prev);
			if (dx > 1) dx = 1; else if (dx < -1) dx = -1;
			if (dz > 1) dz = 1; else if (dz < -1) dz = -1;
			if (dx != 0 && dz != 0) {
				if (abs(x - PackX(prev)) >= abs(z - PackZ(prev))) dz = 0;
				else dx = 0;
			}
			if (dx == 0 && dz == 0) break;
			int nx = x + dx, nz = z + dz;
			if (!Map::In(nx, nz)) break;
			int occ = m_b.UnitAt(nx, nz);
			if (occ >= 0 && occ != ui) break;
			const Cell& c = m_b.map.At(nx, nz);
			int deck = PackDeck(last);
			if (!LayerOn(c, deck)) deck = 0;
			int tr = LayerOn(c, deck) ? LayerTr(c, deck) : c.t;
			if (tr == T_VOID) break;
			m_movePts[m_moveN++] = PackCell(nx, nz, deck);
			if (tr == T_CHASM || tr == T_LAVA) break;
		}
	}
	m_moveUnit = ui;
	m_moveT = 0;
	m_moveNext = next;
	m_phase = u.team == TEAM_PLAYER ? PH_MOVING : PH_E_MOVE;
	m_phaseT = 0;
	m_pathN = 0;
	m_camPan = v3(0, 0, 0);
	m_act[ui].flap = 0.f;
	if (m_moveN > 1 && !PoseGround(m_act[ui], u, m_dieT[ui])) {
		BOOL flyCap = UnitMoveType(u) == MV_FLY && (m_act[ui].wings > 0 || u.team == TEAM_PLAYER);
		BOOL footUnder = flyCap && MoveNowBetweenLayers(m_b.map, u, m_movePts, m_moveN, 0.f, m_act[ui].height);
		BOOL fly = flyCap && !footUnder;
		if (fly) {
			if (m_act[ui].wings == 0) m_act[ui].wings = 1;
			if (m_act[ui].hover < .2f) m_act[ui].hover = .35f;
			m_act[ui].flap = 1.f;
			ActorPlay(m_act[ui], CL_IDLE, 1, .12f);
			m_act[ui].animSpeed = 1.2f;
		} else {
			int clip = m_moveN > 3 ? CL_RUN : CL_WALK;
			ActorPlay(m_act[ui], clip, 1, .1f);
			m_act[ui].animSpeed = clip == CL_RUN ? 1.15f : 1.f;
		}
	}
}

void Game::FinishAfterMove(int ui, int next)
{
	Unit& u = m_b.u[ui];
	if (u.team == TEAM_PLAYER && WakeNearPlayers(m_b, TAC_NOTICE_STEPS))
		AddBanner(TT(TX_BT_REIN), NULL, RGBA8(255, 210, 120), 1, 1.4f, MSG_DEPTH);
	m_act[ui].animSpeed = 1.f;
	m_act[ui].flap = 0.f;
	if (!PoseKeep(m_act[ui], u, m_dieT[ui])) ActorPlay(m_act[ui], CL_IDLE, 1, .15f);
	if (u.team == TEAM_PLAYER && m_ai.wild == 0) {
		if (next == PH_P_TARGET && m_target >= 0) {
			m_phase = PH_P_TARGET;
			FaceTowards(ui, m_b.u[m_target].x, m_b.u[m_target].z);
			ComputeOverlays();
			m_cx = m_b.u[m_target].x; m_cz = m_b.u[m_target].z; m_cLayer = m_b.u[m_target].deck;
			m_cursorValid = TRUE;
		} else OpenCommand();
	} else {
		if (m_ai.wild == 2) { ConfuseSelf(ui); return; }
		if (m_ai.target >= 0 && m_b.u[m_ai.target].alive) {
			const SkillDef* sd = m_ai.skill >= 0 ? &SkillInfo(m_ai.skill) : NULL;
			BOOL ok = sd ? (sd->rMax == 0 || CanTarget(ui, m_ai.target, m_ai.skill)) : CanTarget(ui, m_ai.target, -1);
			if (!ok && m_ai.wild && m_ai.skill < 0 && m_ai.target != ui) {
				const Unit& t = m_b.u[m_ai.target];
				ok = t.alive && InRangeOfUnit(m_b, u, u.x, u.z, UnitRangeMin(u), UnitRangeMax(u), t, true);
			}
			if (ok) { BeginAttack(ui, m_ai.target, m_ai.skill, m_ai.castX, m_ai.castZ); return; }
		}
		FinishUnitTurn(m_ai.wild ? 1 : 0);
	}
}

void Game::UpdateWarp(float dt)
{
	if (!m_warpOn || m_warpUi < 0 || m_warpUi >= m_b.nUnits) { m_warpOn = 0; return; }
	Unit& u = m_b.u[m_warpUi];
	float pace = TacPaceTime(m_save);
	if (pace < 0.12f) pace = 0.12f;
	float prev = m_warpT;
	m_warpT += dt / pace;
	static const DWORD kWarpCol[8] = {
		RGBA8(255, 95, 95), RGBA8(95, 175, 255), RGBA8(255, 220, 75), RGBA8(95, 240, 140),
		RGBA8(210, 100, 255), RGBA8(95, 240, 240), RGBA8(255, 155, 60), RGBA8(255, 135, 195)
	};
	DWORD wc = kWarpCol[m_warpColor & 7];
	float wr = (wc & 255) / 255.f, wg = ((wc >> 8) & 255) / 255.f, wb = ((wc >> 16) & 255) / 255.f;
	m_faceShow[m_warpUi] += dt * 26.f / pace;
	if (m_warpT < 0.46f) {
		float f = Clampf(m_warpT / 0.46f, 0.f, 1.f);
		float ease = f * f;
		float rad = (1.f - f) * 0.36f;
		float ang = m_warpT * 24.f;
		u.px = m_warpSrc.x + cosf(ang) * rad;
		u.pz = m_warpSrc.z + sinf(ang) * rad;
		u.py = m_warpSrc.y + ease * 2.15f;
		if ((int)(m_warpT * 40.f) != (int)(prev * 40.f) && m_parts.size() < 3600) {
			for (int k = 0; k < 3; k++) {
				float a = ang + k * 2.094f;
				float rr = 0.85f * (1.f - f * 0.55f);
				Particle q = {};
				q.p = v3(m_warpSrc.x + cosf(a) * rr, m_warpSrc.y + f * 1.4f, m_warpSrc.z + sinf(a) * rr);
				q.v = v3(-cosf(a) * 2.4f - sinf(a) * 2.8f, 3.6f, -sinf(a) * 2.4f + cosf(a) * 2.8f);
				q.life = q.max = 0.38f;
				q.size = 0.09f; q.size1 = 0.02f;
				q.r = wr * 0.65f + 0.35f; q.g = wg * 0.65f + 0.35f; q.b = wb * 0.65f + 0.35f; q.a = 0.95f;
				q.shape = 2; q.add = 1; q.grav = -1.5f; q.stretch = 1.8f; q.drag = 1.4f;
				m_parts.push_back(q);
			}
		}
	} else if (m_warpT < 0.66f) {
		float f = Clampf((m_warpT - 0.46f) / 0.20f, 0.f, 1.f);
		V3 mid = Lerp(m_warpSrc, m_warpDst, Smooth01(f));
		u.px = mid.x; u.pz = mid.z; u.py = mid.y + 2.2f;
		if (prev < 0.46f) {
			Burst(m_warpSrc + v3(0, 1.4f, 0), 18, 2.8f, 0.08f, 0.45f, wr * 0.7f + 0.3f, wg * 0.7f + 0.3f, wb * 0.7f + 0.3f, 2, 1, -2.f, 1.6f, 1.4f);
			StampGroundRing(m_warpSrc.x, m_warpSrc.z, 0.62f, 0.65f, 1, FALSE);
		}
	} else if (m_warpT < 1.08f) {
		float f = Clampf((m_warpT - 0.66f) / 0.42f, 0.f, 1.f);
		if (prev < 0.66f) {
			TacSfx(TS_WARP);
			Burst(m_warpDst + v3(0, 1.8f, 0), 22, 3.2f, 0.09f, 0.5f, wr * 0.6f + 0.4f, wg * 0.6f + 0.4f, wb * 0.6f + 0.4f, 2, 1, 2.5f, 1.8f, -0.6f);
		}
		float inv = 1.f - f;
		float rad = inv * 0.32f;
		float ang = m_warpT * 22.f;
		u.px = m_warpDst.x + cosf(ang) * rad;
		u.pz = m_warpDst.z + sinf(ang) * rad;
		u.py = m_warpDst.y + inv * inv * 2.15f;
	} else {
		u.px = m_warpDst.x; u.py = m_warpDst.y; u.pz = m_warpDst.z;
		m_warpOn = 0;
		StampGroundRing(m_warpDst.x, m_warpDst.z, 0.68f, 0.75f, 1, FALSE);
		Burst(m_warpDst + v3(0, 0.18f, 0), 20, 2.6f, 0.08f, 0.48f, wr * 0.65f + 0.35f, wg * 0.65f + 0.35f, wb * 0.65f + 0.35f, 1, 1, 1.2f, 1.4f, 0.4f);
		AddPopup(m_warpDst + v3(0, m_act[m_warpUi].height, 0), TT(TX_GM_WARP), RGBA8((int)(wr * 180 + 75), (int)(wg * 180 + 75), (int)(wb * 180 + 75)), 1, MSG_ORBIT);
		m_shake = max(m_shake, 0.22f);
		FinishAfterMove(m_warpUi, m_warpNext);
	}
}

void Game::UpdateMove(float dt)
{
	if (m_warpOn) { UpdateWarp(dt); return; }
	int ui = m_moveUnit;
	Unit& u = m_b.u[ui];
	BOOL flyCap = UnitMoveType(u) == MV_FLY;
	BOOL footUnder = flyCap && m_moveN > 1 && MoveNowBetweenLayers(m_b.map, u, m_movePts, m_moveN, m_moveT, m_act[ui].height);
	BOOL fly = flyCap && !footUnder;
	if (flyCap && m_moveN > 1 && !PoseGround(m_act[ui], u, m_dieT[ui])) {
		if (footUnder) {
			m_act[ui].flap = 0.f;
			int clip = m_moveN > 3 ? CL_RUN : CL_WALK;
			if (m_act[ui].clip != clip) {
				ActorPlay(m_act[ui], clip, 1, .12f);
				m_act[ui].animSpeed = clip == CL_RUN ? 1.15f : 1.f;
			}
		} else if (m_act[ui].wings > 0 || u.team == TEAM_PLAYER) {
			if (m_act[ui].wings == 0) m_act[ui].wings = 1;
			if (m_act[ui].hover < .2f) m_act[ui].hover = .35f;
			m_act[ui].flap = 1.f;
			if (m_act[ui].clip != CL_IDLE) {
				ActorPlay(m_act[ui], CL_IDLE, 1, .12f);
				m_act[ui].animSpeed = 1.2f;
			}
		}
	}
	float pace = TacPaceTime(m_save);
	if (pace < 0.05f) pace = 0.05f;
	float speed = 2.6f * 1.5f / pace;
	// 徒歩はそのまま。飛行は無印 1.3、改 2、聖 3、女神 4。上レイヤー下を歩行/走行するときは地上速度。
	if (fly) {
		int g = m_act[ui].wingGrade;
		if (g < 0) g = 0;
		if (g > 3) g = 3;
		static const float kFlySp[4] = { 1.3f, 2.f, 3.f, 4.f };
		speed *= kFlySp[g];
	} else speed *= UnitMoveMul(u) / 100.f;
	m_moveT += dt * speed;
	int seg = (int)m_moveT;
	{
		static int stepSeg = -999;
		BOOL wing = fly && u.team == TEAM_PLAYER && m_act[ui].wings > 0;
		if (seg != stepSeg) {
			if (stepSeg >= 0 && seg > stepSeg && stepSeg < m_moveN - 1) {
				int left = m_movePts[stepSeg];
				int lx = PackX(left), lz = PackZ(left);
				if (TacFrostMelt(lx, lz)) {
					float y = m_b.map.WalkY(lx, lz, PackDeck(left)) + 0.16f;
					Burst(v3((float)lx + 0.5f, y, (float)lz + 0.5f), 10, 0.7f, 0.04f, 0.85f, 0.82f, 0.92f, 1.f, 0, 1, 3.2f, 1.6f, 0.2f);
					m_shake = max(m_shake, 0.12f);
				}
			}
			if (stepSeg >= 0 && seg > stepSeg && !fly && seg >= 0 && seg < m_moveN)
				WeatherTread(u, PackX(m_movePts[seg]), PackZ(m_movePts[seg]));
			if (stepSeg < 0 && wing && m_moveN > 1) TacSfx(TS_FLY);
			else if (stepSeg >= 0 && seg > stepSeg && !fly) TacSfx(TS_STEP);
			stepSeg = seg;
		}
		if (seg >= m_moveN - 1) stepSeg = -999;
	}
	if (seg >= m_moveN - 1) {
		int last = m_movePts[m_moveN - 1];
		u.x = PackX(last); u.z = PackZ(last);
		u.deck = PackDeck(last);
		if (!LayerOn(m_b.map.At(u.x, u.z), u.deck)) u.deck = 0;
		m_b.RebuildOcc();
		V3 prePos = UnitGroundPos(u);
		int gp = m_b.map.At(u.x, u.z).gparam;
		{
			int sp = UnitSpan(u);
			for (int dz = 0; dz < sp; dz++) for (int dx = 0; dx < sp; dx++) {
				if (Map::In(u.x + dx, u.z + dz) && m_b.map.At(u.x + dx, u.z + dz).gimm != GM_NONE) {
					gp = m_b.map.At(u.x + dx, u.z + dz).gparam;
					dx = sp; dz = sp;
				}
			}
		}
		int tile = ApplyTile(m_b, ui);
		int chestItem = -1, chestCash = 0;
		if (tile == GM_CHEST && u.team == TEAM_PLAYER) {
			int it = -1;
			if (gp == 0) it = IT_HERB;
			else if (gp == 1) it = IT_ORE;
			else if (gp == 2) it = IT_CRYSTAL;
			else if (gp >= 3) it = IT_SHARD;
			chestItem = it;
			if (it >= 0 && it < IT_COUNT) chestCash = GainItemN(m_save, it, 1);
		}
		V3 p = UnitGroundPos(u);
		u.px = p.x; u.py = p.y; u.pz = p.z;
		u.hpShow = (float)u.hp;
		if (TacHasVar(m_b, TAC_VAR_FROST)) {
			int tr = LayerOn(m_b.map.At(u.x, u.z), u.deck) ? LayerTr(m_b.map.At(u.x, u.z), u.deck) : m_b.map.At(u.x, u.z).t;
			if (tr == T_CHASM || tr == T_LAVA || tr == T_VOID) {
				int dmg = max(1, u.ch.stat[S_HP] * 28 / 100);
				u.hp = max(0, u.hp - dmg);
				u.hpShow = (float)u.hp;
				wchar_t fs[32];
				swprintf_s(fs, L"-%s", TacNum(dmg));
				AddPopup(p + v3(0, m_act[ui].height, 0), fs, RGBA8(180, 210, 255), 1, MSG_DROP);
				{ wchar_t nm[40], lg[96]; UnitTitle(u, nm, 40); swprintf_s(lg, L"%s  %s", nm, fs); AddLog(lg, RGBA8(180, 210, 255)); }
				if (u.hp <= 0) {
					u.hp = 0; u.alive = 0; u.killed = 1;
					if (m_act[ui].clip != CL_DEATH) ActorPlay(m_act[ui], CL_DEATH, 0, .08f);
					if (m_dieT[ui] < 0) m_dieT[ui] = 0;
					TacSfx(TS_FALL);
					if (CheckBattleOver()) return;
					FinishUnitTurn(1);
					return;
				}
				if (m_moveN >= 2) {
					int back = m_movePts[m_moveN - 2];
					u.x = PackX(back); u.z = PackZ(back); u.deck = PackDeck(back);
					m_b.RebuildOcc();
					p = UnitGroundPos(u);
					u.px = p.x; u.py = p.y; u.pz = p.z;
				}
				TacSfx(TS_FALL);
			}
		}
		if (tile == GM_HEAL) {
			AddPopup(p + v3(0, m_act[ui].height, 0), TT(TX_GM_HEAL), RGBA8(120, 255, 160), 0, MSG_RISE);
			{ wchar_t nm[40], lg[96]; UnitTitle(u, nm, 40); swprintf_s(lg, L"%s  %s", nm, TT(TX_GM_HEAL)); AddLog(lg, RGBA8(120, 255, 160)); }
			TacSfx(TS_HEAL);
		} else if (tile == GM_MIGHT) {
			wchar_t bmsg[96];
			DWORD bcol = RGBA8(255, 224, 100);
			FormatBuffCallout(-2, u.mulTurns > 0 ? u.mulTurns : 3, bmsg, 96, &bcol);
			AddPopup(p + v3(0, m_act[ui].height, 0), bmsg, bcol, 1, MSG_FACE);
			AddLog(bmsg, bcol);
			TacSfx(TS_BUFF);
		} else if (tile == GM_WARP) {
			TacSfx(TS_WARP);
			{ wchar_t nm[40], lg[96]; UnitTitle(u, nm, 40); swprintf_s(lg, L"%s  %s", nm, TT(TX_GM_WARP)); AddLog(lg, RGBA8(180, 140, 255)); }
			if (!m_demo) {
				m_warpOn = 1;
				m_warpUi = ui;
				m_warpNext = m_moveNext;
				m_warpColor = gp & 7;
				m_warpT = 0.f;
				m_warpSrc = prePos;
				m_warpDst = p;
				u.px = prePos.x; u.py = prePos.y; u.pz = prePos.z;
				return;
			}
			AddPopup(p + v3(0, m_act[ui].height, 0), TT(TX_GM_WARP), RGBA8(180, 140, 255), 1, MSG_ORBIT);
		} else if (tile == GM_CHEST) {
			const wchar_t* in = L"";
			if (chestItem == IT_HERB) in = TT(TX_IT_HERB);
			else if (chestItem == IT_ORE) in = TT(TX_IT_ORE);
			else if (chestItem == IT_CRYSTAL) in = TT(TX_IT_CRYSTAL);
			else if (chestItem == IT_SHARD) in = TT(TX_IT_SHARD);
			BOOL opener = CanOpenDoor(u);
			int add = max(1, u.ch.stat[S_HP] * (opener ? 45 : 30) / 100);
			int xp = (u.team == TEAM_PLAYER) ? GrantChestExp(ui, FALSE) : 0;
			wchar_t cash[32];
			if (chestCash > 0) swprintf_s(cash, L"+%sG", TacNum(chestCash));
			const wchar_t* shown = chestCash > 0 ? cash : in;
			wchar_t msg[200];
			if (chestItem >= 0 && xp > 0)
				swprintf_s(msg, L"%s  %s  %s+%s  %s +%s", TT(TX_GM_CHEST), shown, TT(TX_ST_HP), TacNum(add), TT(TX_MISC_EXP), TacNum(xp));
			else if (xp > 0)
				swprintf_s(msg, L"%s  %s+%s  %s +%s", TT(TX_GM_CHEST), TT(TX_ST_HP), TacNum(add), TT(TX_MISC_EXP), TacNum(xp));
			else if (chestItem >= 0)
				swprintf_s(msg, L"%s  %s  %s+%s", TT(TX_GM_CHEST), shown, TT(TX_ST_HP), TacNum(add));
			else
				swprintf_s(msg, L"%s  %s+%s", TT(TX_GM_CHEST), TT(TX_ST_HP), TacNum(add));
			AddPopup(p + v3(0, m_act[ui].height, 0), msg, RGBA8(255, 224, 110), 1, MSG_RISE, 0, 3.8f);
			AddLog(msg, RGBA8(255, 224, 110));
			TacSfx(TS_CHEST);
			m_r.BuildTerrain(m_b.map);
		} else if (tile == GM_LEVER) {
			AddPopup(p + v3(0, m_act[ui].height, 0), TT(TX_GM_LEVER), RGBA8(120, 230, 210), 1, MSG_SLAB);
			{ wchar_t nm[40], lg[96]; UnitTitle(u, nm, 40); swprintf_s(lg, L"%s  %s", nm, TT(TX_GM_LEVER)); AddLog(lg, RGBA8(120, 230, 210)); }
			TacSfx(TS_DOOR);
			m_r.BuildTerrain(m_b.map);
		} else if (tile == GM_DROP) {
			AddPopup(p + v3(0, m_act[ui].height, 0), TT(TX_GM_DROP), RGBA8(255, 150, 60), 1, MSG_DROP);
			{ wchar_t nm[40], lg[96]; UnitTitle(u, nm, 40); swprintf_s(lg, L"%s  %s", nm, TT(TX_GM_DROP)); AddLog(lg, RGBA8(255, 150, 60)); }
			TacSfx(u.alive ? TS_HURT : TS_FALL);
			m_r.BuildTerrain(m_b.map);
			if (!u.alive || u.hp <= 0) {
				u.hp = 0; u.alive = 0; u.killed = 1;
				if (m_act[ui].clip != CL_DEATH) ActorPlay(m_act[ui], CL_DEATH, 0, .08f);
				if (m_dieT[ui] < 0) m_dieT[ui] = 0;
				if (CheckBattleOver()) return;
				FinishUnitTurn(1);
				return;
			}
		}
		FinishAfterMove(ui, m_moveNext);
		return;
	}
	float f = m_moveT - seg;
	int a = m_movePts[seg], b = m_movePts[seg + 1];
	int ax = PackX(a), az = PackZ(a), bx = PackX(b), bz = PackZ(b);
	V3 pa = CellCenter(ax, az), pb = CellCenter(bx, bz);
	pa.y = m_b.map.WalkY(ax, az, PackDeck(a));
	pb.y = m_b.map.WalkY(bx, bz, PackDeck(b));
	float off = (UnitSpan(u) - 1) * 0.5f;
	pa.x += off; pa.z += off; pb.x += off; pb.z += off;
	V3 p = Lerp(pa, pb, Smooth01(f) * .3f + f * .7f);
	float dh = pb.y - pa.y;
	if (!fly && fabsf(dh) > .05f) {
		float hop = .2f + fabsf(dh) * .55f;
		float yl = Lerpf(pa.y, pb.y, f);
		if (dh > 0) yl = Lerpf(pa.y, pb.y, Smooth01(min(1.f, f * 1.6f)));
		p.y = yl + sinf(f * PI) * hop;
	} else if (fly) {
		p.y = Lerpf(pa.y, pb.y, Smooth01(f)) + sinf(f * 6.2831853f * 2.f) * 0.045f;
	}
	if (!fly && PackDeck(a) == PackDeck(b)) {
		int deck = PackDeck(a);
		int kind = 0, ly = 0;
		if (deck > 0) { kind = 2; ly = deck; }
		else {
			int ta = m_b.map.At(ax, az).t, tnb = m_b.map.At(bx, bz).t;
			if ((ta == T_WATER || ta == T_LAVA) && ta == tnb) { kind = 1; ly = ta; }
		}
		float gy = TacVisY(m_b.map, ax, az, p.x, p.z, kind, ly);
		if (p.y < gy + 0.02f) p.y = gy + 0.02f;
	}
	u.px = p.x; u.py = p.y; u.pz = p.z;
	u.face = atan2f((float)(bx - ax), (float)(bz - az));
	if (u.team != TEAM_PLAYER) {
		m_cLayer = PackDeck(a);
		if (f > 0.5f) m_cLayer = PackDeck(b);
		m_cx = Clampi((int)lroundf(p.x), 0, MAPN - 1);
		m_cz = Clampi((int)lroundf(p.z), 0, MAPN - 1);
		m_cursorValid = TRUE;
	}
	if (!fly && ((seg * 7 + (int)(f * 2)) % 2) == 0 && f > .45f && f < .55f) {
		Burst(v3(p.x, p.y + .02f, p.z), 2, .5f, .1f, .5f, .8f, .75f, .65f, 0, 0, -.2f, 0, .4f, .25f);
	}
}

void Game::FaceTowards(int ui, int tx, int tz)
{
	Unit& u = m_b.u[ui];
	if (tx == u.x && tz == u.z) return;
	u.face = atan2f((float)(tx - u.x), (float)(tz - u.z));
}

void Game::AimFormFace()
{
	if (m_cur < 0 || m_cmdSkill < 0 || !IsFormSkill(m_cmdSkill)) return;
	int form = FormOf(m_cmdSkill);
	if (form == FM_NONE || form == FM_CIRCLE || form == FM_SQUARE || form == FM_PAIR) return;
	Unit& u = m_b.u[m_cur];
	int fx, fz;
	if (m_cursorValid && (m_cx != u.x || m_cz != u.z) && FormFits(m_b, m_cur, m_cmdSkill, m_cx, m_cz)) {
		FormDir(m_cx - u.x, m_cz - u.z, fx, fz);
		u.face = atan2f((float)fx, (float)fz);
		return;
	}
	if (FormPickAim(m_b, m_cur, m_cmdSkill, fx, fz))
		u.face = atan2f((float)fx, (float)fz);
}

void Game::PickSkillCursor(int skill)
{
	if (m_cur < 0) return;
	const Unit& u = m_b.u[m_cur];
	const SkillDef& sd = SkillInfo(skill);
	m_cursorValid = FALSE;
	int wantX = 0, wantZ = 1;
	BOOL want = IsFormSkill(skill) && FormPickAim(m_b, m_cur, skill, wantX, wantZ);
	if (sd.rMax != 0) {
		if (want) {
			for (int i = 0; i < m_b.nUnits; i++) {
				if (!CanTarget(m_cur, i, skill)) continue;
				int ax, az;
				FormDir(m_b.u[i].x - u.x, m_b.u[i].z - u.z, ax, az);
				if (ax != wantX || az != wantZ) continue;
				m_cx = m_b.u[i].x; m_cz = m_b.u[i].z; m_cLayer = m_b.u[i].deck; m_cursorValid = TRUE; break;
			}
		}
		if (!m_cursorValid) {
			for (int i = 0; i < m_b.nUnits; i++) if (CanTarget(m_cur, i, skill)) { m_cx = m_b.u[i].x; m_cz = m_b.u[i].z; m_cLayer = m_b.u[i].deck; m_cursorValid = TRUE; break; }
		}
		if (!m_cursorValid && sd.area > 0) {
			if (want) {
				for (int z = 0; z < MAPN && !m_cursorValid; z++) for (int x = 0; x < MAPN; x++) {
					if (!m_ovAtk[z][x]) continue;
					int ax, az;
					FormDir(x - u.x, z - u.z, ax, az);
					if (ax != wantX || az != wantZ) continue;
					m_cx = x; m_cz = z; m_cursorValid = TRUE; break;
				}
			}
			if (!m_cursorValid) {
				for (int z = 0; z < MAPN && !m_cursorValid; z++) for (int x = 0; x < MAPN; x++)
					if (m_ovAtk[z][x]) { m_cx = x; m_cz = z; m_cursorValid = TRUE; break; }
			}
		}
	} else { m_cx = u.x; m_cz = u.z; m_cLayer = u.deck; m_cursorValid = TRUE; }
}

static void MarkJoiners(const Battle& b, int cur, int skill, int cx, int cz, int layer, BYTE* link);

// ============================================================ アクション
static int CutPatFor(const Unit& u, int skill);
static int CutClipFor(const Unit& u, int skill, int variant);
void Game::BeginAttack(int ui, int target, int skill, int cx, int cz)
{
	Unit& a = m_b.u[ui];
	m_cmdFaced = 0;
	if (Map::In(cx, cz) && (cx != a.x || cz != a.z)) FaceTowards(ui, cx, cz);
	else if (target != ui) FaceTowards(ui, m_b.u[target].x, m_b.u[target].z);
	if (IsFormSkill(skill)) {
		int fx, fz;
		if (Map::In(cx, cz) && (cx != a.x || cz != a.z)) FormDir(cx - a.x, cz - a.z, fx, fz);
		else if (!FormPickAim(m_b, ui, skill, fx, fz)) FormDir(0, 1, fx, fz);
		a.face = atan2f((float)fx, (float)fz);
	}
	for (int i = 0; i < m_b.nUnits; i++) {
		m_preHp[i] = m_b.u[i].hp;
		m_dispHp[i] = (float)m_b.u[i].hp;
		const Unit& vu = m_b.u[i];
		VisAil& va = m_visAil[i];
		va.poison = vu.poison; va.slow = vu.slow; va.defDown = vu.defDown;
		va.sleep = vu.sleep; va.confuse = vu.confuse; va.stun = vu.stun; va.freeze = vu.freeze;
		va.burn = vu.burn; va.bleed = vu.bleed; va.blind = vu.blind; va.silence = vu.silence;
	}
	if (target >= 0 && target < m_b.nUnits && m_b.u[ui].team == TEAM_PLAYER && m_b.u[target].team == TEAM_ENEMY) {
		if (WakeStruck(m_b, ui, target) > 0)
			AddBanner(TT(TX_BT_REIN), NULL, RGBA8(255, 210, 120), 1, 1.4f, MSG_DEPTH);
	}
	m_strkN = ResolveAttack(m_b, ui, target, skill, m_rng, m_strk, 96, cx, cz);
	if (skill >= 0 && SkillInfo(skill).effect == EF_WARP && ui >= 0 && ui < m_b.nUnits) {
		Unit& w = m_b.u[ui];
		V3 p = UnitGroundPos(w);
		w.px = p.x; w.py = p.y; w.pz = p.z;
		AddPopup(p + v3(0, m_act[ui].height + .3f, 0), SkillLabel(skill), RGBA8(180, 140, 255), 1, MSG_ORBIT);
		TacSfx(TS_WARP);
	}
	m_strkN = AppendAssists(m_b, m_rng, m_strk, m_strkN, 96, cx, cz);
	m_cutAimX = cx;
	m_cutAimZ = cz;
	m_seqN = 0;
	for (int i = 0; i < m_strkN && m_seqN < 24; i++) {
		const Strike& s = m_strk[i];
		// 同じ段だけまとめる。段が違うときは振り直しなので、1対1でも段の数だけ当たる。
		if (m_seqN > 0 && s.attacker == m_seq[m_seqN - 1].attacker && s.counter == m_seq[m_seqN - 1].counter
			&& s.skill == m_seq[m_seqN - 1].skill && m_seq[m_seqN - 1].nHits > 0 && m_seq[m_seqN - 1].nHits < MAX_UNITS
			&& m_seq[m_seqN - 1].hits[0].volley == s.volley) {
			SeqStep& p = m_seq[m_seqN - 1];
			p.hits[p.nHits++] = s;
			continue;
		}
		SeqStep& st = m_seq[m_seqN++];
		st.attacker = s.attacker; st.defender = s.defender; st.skill = s.skill; st.counter = s.counter;
		st.nHits = 1; st.hits[0] = s;
	}
	if (m_seqN == 0) {
		SeqStep& st = m_seq[m_seqN++];
		memset(&st, 0, sizeof(st));
		st.attacker = ui; st.defender = target; st.skill = skill; st.nHits = 0;
	}
	BOOL anyCrit = FALSE, anyFairy = FALSE;
	for (int i = 0; i < m_strkN; i++) {
		if (m_strk[i].crit && m_strk[i].hit) anyCrit = TRUE;
		if (m_strk[i].counter == 2 && m_strk[i].hit) anyFairy = TRUE;
	}
	m_seqCaster = ui;
	m_seqPrimary = m_strkN > 0 ? m_strk[0].defender : target;
	m_seqSkill = skill;
	m_seqCur = 0;
	m_seqT = 0;
	m_seqImpact = 0;
	m_ult = IsUltimateSkill(skill) || (anyCrit && skill >= 0) || anyFairy;
	m_cutKind = IsSummonId(skill) ? 3 : (IsCraftId(skill) ? 1 : (IsFormSkill(skill) ? 2 : 0));
	m_cutPat = CutPatFor(m_b.u[ui], skill);
	m_sumOn = 0;
	m_sumHit = 0;
	m_seqCut = m_ult || m_cutKind != 0 || (!m_save.battleAnim && (skill >= 0 || anyCrit));
	if (m_ult) m_flashWhite = IsCraftSuper(skill) ? 1.f : 0.35f;
	if (skill == SKL_TRANSMUTE && m_save.itemN[IT_ORE] > 0) m_save.itemN[IT_ORE]--;
	m_deferPopups.clear();
	if (m_seqCut) {
		m_cutStage = 0;
		m_cutStageT = 0;
		m_cutFxN = 0;
		m_cutShotMark = 0;
		m_cutRainEnd = 0;
		m_cutA = ui;
		m_cutD = (m_seqPrimary == ui) ? -1 : m_seqPrimary;
		GatherCut();
		int side = 0, idx = 0;
		m_cutPosA = CutFind(m_cutA, &side, &idx) ? CutStand(side, idx) : v3(0, 0, 0);
		m_cutPosD = (m_cutD >= 0 && CutFind(m_cutD, &side, &idx)) ? CutStand(side, idx) : v3(1.25f, 0, 0);
	} else {
		m_cutKind = 0;
		m_cutPat = 0;
		m_cutAllyN = m_cutFoeN = 0;
		if (skill >= 0)
			AddBanner(IsCraftId(skill) ? CraftName(skill) : SkillLabel(skill), NULL, ElemColor(SkillInfo(skill).element), 2, 1.4f, MSG_SLAB);
	}
	m_phase = PH_ACTION;
	m_phaseT = 0;
	m_proj.active = 0;
	m_ovDirty = TRUE;
	memset(m_ovMove, 0, sizeof(m_ovMove));
	memset(m_ovAtk, 0, sizeof(m_ovAtk));
	memset(m_ovThreat, 0, sizeof(m_ovThreat));
}

static int CutPatFor(const Unit& u, int skill)
{
	if (skill < 0) return (u.monster >= 0) ? 13 : 0;
	if (IsSummonId(skill) || IsCraftId(skill) || IsFormSkill(skill)) {
		if (u.monster >= 0) return 13;
	}
	const SkillDef& sd = SkillInfo(skill);
	if (sd.kind == SK_HEAL) {
		if (sd.effect == EF_RAISE || sd.area >= 3 || sd.shape == SH_FAN) return 11;
		return 10;
	}
	if (sd.kind == SK_BUFF) return 12;
	if (sd.kind == SK_MAGIC) {
		if (sd.element == EL_ICE || sd.element == EL_HOLY) return 6;
		if (sd.element == EL_THUNDER || sd.element == EL_POISON) return 7;
		if (sd.element == EL_DARK) return 8;
		if (sd.element == EL_WIND || sd.element == EL_EARTH) return 9;
		return 5;
	}
	int st = UnitMotionStyle(u, skill);
	if (st == AS_SHOOT || st == AS_SHOOT1) return 4;
	if (u.monster >= 0) return 13;
	if (sd.shape == SH_LINE || st == AS_STAB) return 3;
	if (sd.shape == SH_FAN || st == AS_SPIN) return 2;
	if (sd.power >= 150 || st == AS_CHOP2) return 1;
	return 0;
}

BOOL Game::CutFind(int ui, int* side, int* idx) const
{
	for (int i = 0; i < m_cutAllyN; i++) if (m_cutAlly[i] == ui) { if (side) *side = 0; if (idx) *idx = i; return TRUE; }
	for (int i = 0; i < m_cutFoeN; i++) if (m_cutFoe[i] == ui) { if (side) *side = 1; if (idx) *idx = i; return TRUE; }
	return FALSE;
}

V3 Game::CutStand(int side, int idx) const
{
	if (side == 0 && idx >= 0 && idx < m_cutAllyN) return m_cutAllyPos[idx];
	if (side == 1 && idx >= 0 && idx < m_cutFoeN) return m_cutFoePos[idx];
	return v3(0, 0, 0);
}

static BOOL CutCellGround(const Map& m, int ix, int iz, int prefDeck, float refY, float& outY)
{
	if (!Map::In(ix, iz)) return FALSE;
	const Cell& c = m.At(ix, iz);
	if (c.t == T_VOID || c.t == T_CHASM || c.prop == PK_MOUNT) return FALSE;
	int nL = CellLayN(c);
	BOOL ok = FALSE;
	float bestD = 1e9f;
	for (int L = 0; L < nL; L++) {
		if (!LayerOn(c, L)) continue;
		int tr = LayerTr(c, L);
		if (tr == T_VOID || tr == T_CHASM || TerrainInfo(tr).costFoot >= 99) continue;
		float y = m.WalkY(ix, iz, L);
		float d = fabsf(y - refY) + (L == prefDeck ? 0.f : 0.35f);
		if (!ok || d < bestD) { bestD = d; outY = y; ok = TRUE; }
	}
	return ok;
}

void Game::GatherCut()
{
	m_cutAllyN = m_cutFoeN = 0;
	memset(m_cutAllyPlinth, 0, sizeof(m_cutAllyPlinth));
	memset(m_cutFoePlinth, 0, sizeof(m_cutFoePlinth));
	auto add = [&](int id) {
		if (id < 0 || id >= m_b.nUnits) return;
		int* arr = m_b.u[id].team == TEAM_PLAYER ? m_cutAlly : m_cutFoe;
		int& n = m_b.u[id].team == TEAM_PLAYER ? m_cutAllyN : m_cutFoeN;
		int cap = m_b.u[id].team == TEAM_PLAYER ? CUT_ALLY_MAX : CUT_FOE_MAX;
		if (n >= cap) return;
		for (int i = 0; i < n; i++) if (arr[i] == id) return;
		arr[n++] = id;
	};
	add(m_cutA);
	if (m_cutD >= 0) add(m_cutD);
	for (int k = 0; k < m_strkN; k++) { add(m_strk[k].attacker); add(m_strk[k].defender); }
	if (m_cutKind == 2 && m_seqSkill >= 0 && m_cutA >= 0) {
		int ax = m_b.u[m_cutA].x, az = m_b.u[m_cutA].z;
		if (SkillInfo(m_seqSkill).rMax != 0 && Map::In(m_cutAimX, m_cutAimZ)) { ax = m_cutAimX; az = m_cutAimZ; }
		int mem[8];
		int nm = FormMembers(m_b, m_cutA, m_seqSkill, ax, az, mem, 8);
		for (int i = 0; i < nm; i++) add(mem[i]);
	}
	if (m_cutA >= 0 && m_cutA < m_b.nUnits && m_b.u[m_cutA].team == TEAM_PLAYER) {
		BYTE link[MAX_UNITS];
		int layer = m_b.u[m_cutA].deck;
		if (m_cutD >= 0 && m_cutD < m_b.nUnits) layer = m_b.u[m_cutD].deck;
		MarkJoiners(m_b, m_cutA, m_seqSkill, m_cutAimX, m_cutAimZ, layer, link);
		for (int i = 0; i < m_b.nUnits; i++) if (link[i]) add(i);
	}
	// カットシーン舞台の原点を必ず実在する地面上に置く
	float ax = 0.f, az = 0.f, ay = 0.f;
	int an = 0;
	if (m_cutA >= 0 && m_cutA < m_b.nUnits) { ax += m_b.u[m_cutA].px; az += m_b.u[m_cutA].pz; an++; }
	if (m_cutD >= 0 && m_cutD < m_b.nUnits) { ax += m_b.u[m_cutD].px; az += m_b.u[m_cutD].pz; an++; }
	if (an > 0) { ax /= (float)an; az /= (float)an; }
	int prefDeck = (m_cutA >= 0 && m_cutA < m_b.nUnits) ? m_b.u[m_cutA].deck : 0;
	float refY = (m_cutA >= 0 && m_cutA < m_b.nUnits) ? m_b.u[m_cutA].py : 0.f;
	if (!CutCellGround(m_b.map, (int)floorf(ax), (int)floorf(az), prefDeck, refY, ay)) {
		BOOL found = FALSE;
		if (m_cutA >= 0 && m_cutA < m_b.nUnits) {
			float cy = 0.f;
			if (CutCellGround(m_b.map, m_b.u[m_cutA].x, m_b.u[m_cutA].z, prefDeck, refY, cy)) {
				ax = m_b.u[m_cutA].px; az = m_b.u[m_cutA].pz; ay = cy; found = TRUE;
			}
		}
		if (!found && m_cutD >= 0 && m_cutD < m_b.nUnits) {
			float cy = 0.f;
			if (CutCellGround(m_b.map, m_b.u[m_cutD].x, m_b.u[m_cutD].z, m_b.u[m_cutD].deck, refY, cy)) {
				ax = m_b.u[m_cutD].px; az = m_b.u[m_cutD].pz; ay = cy; found = TRUE;
			}
		}
		if (!found) {
			int bx = Clampi((int)floorf(ax), 0, MAPN - 1), bz = Clampi((int)floorf(az), 0, MAPN - 1);
			for (int r = 1; r <= 8 && !found; r++) {
				for (int dz = -r; dz <= r && !found; dz++) for (int dx = -r; dx <= r && !found; dx++) {
					if (abs(dx) != r && abs(dz) != r) continue;
					float cy = 0.f;
					if (CutCellGround(m_b.map, bx + dx, bz + dz, prefDeck, refY, cy)) {
						ax = bx + dx + 0.5f; az = bz + dz + 0.5f; ay = cy; found = TRUE;
					}
				}
			}
		}
		if (!found) ay = refY;
	}
	float face = 0.f;
	if (m_cutA >= 0 && m_cutA < m_b.nUnits && m_cutD >= 0 && m_cutD < m_b.nUnits) {
		float dx = m_b.u[m_cutD].px - m_b.u[m_cutA].px;
		float dz = m_b.u[m_cutD].pz - m_b.u[m_cutA].pz;
		face = (dx * dx + dz * dz > 0.04f) ? atan2f(dx, dz) : m_b.u[m_cutA].face;
	} else if (m_cutA >= 0 && m_cutA < m_b.nUnits) face = m_b.u[m_cutA].face;
	m_cutAnchor = v3(ax, ay, az);
	m_cutYaw = face;
	LayoutSpecialCut();
}

static void FormHome(int form, int ord, int n, float& f, float& s, float& ef, float& es)
{
	f = 0.f; s = 0.f; ef = -2.7f; es = 0.f;
	if (ord <= 0) return;
	int k = ord - 1;
	int m = n - 1;
	if (m < 1) m = 1;
	switch (form) {
	case FM_WING:
	case FM_CROSS:
		s = (k & 1) ? -1.35f : 1.35f;
		f = -0.12f;
		ef = -0.35f; es = s * 1.7f;
		break;
	case FM_WALL:
		s = (k & 1) ? -1.28f : 1.28f;
		ef = -2.5f;
		break;
	case FM_BACK:
	case FM_CHAIN:
		f = -1.18f * (float)(k + 1);
		ef = -2.3f;
		break;
	case FM_TRI:
		f = -1.05f;
		s = (k & 1) ? -1.08f : 1.08f;
		ef = -1.7f; es = s;
		break;
	case FM_DIA:
		f = 0.82f;
		s = (k & 1) ? -1.05f : 1.05f;
		ef = -1.3f; es = s * 1.35f;
		break;
	case FM_SQUARE:
	case FM_PAIR: {
		static const float sf[4] = { 0.f, 0.f, 1.15f, -1.15f };
		static const float ss[4] = { 1.22f, -1.22f, 0.f, 0.f };
		int i = k & 3;
		f = sf[i]; s = ss[i];
		ef = -1.7f; es = s;
		break;
	}
	case FM_ECHELON:
		f = -0.55f * (float)(k / 2 + 1);
		s = (k & 1) ? 1.45f : -1.45f;
		ef = -1.6f; es = s * 0.6f;
		break;
	case FM_CIRCLE: {
		float ang = (float)k * 6.2831853f / (float)m;
		f = sinf(ang) * 1.38f;
		s = cosf(ang) * 1.38f;
		ef = sinf(ang) * 1.9f;
		es = cosf(ang) * 1.9f;
		break;
	}
	case FM_PINCER:
		f = 2.65f;
		s = (k & 1) ? -1.75f : 1.75f;
		ef = 0.35f;
		es = s * 1.55f;
		break;
	default:
		f = -0.35f;
		s = (k & 1) ? -1.1f : 1.1f;
		ef = -2.2f;
		break;
	}
}

static int FormOrd(const int* ids, int n, int idx, int caster)
{
	int at = -1;
	for (int i = 0; i < n; i++) if (ids[i] == caster) at = i;
	if (idx == at || at < 0) return 0;
	int k = 1;
	for (int i = 0; i < idx; i++) if (i != at) k++;
	return k;
}

void Game::LayoutSpecialCut()
{
	auto defPos = [&](int side, int idx) -> V3 {
		if (m_cutFoeN <= 0) {
			float n = (float)max(1, m_cutAllyN);
			float x = (idx - (n - 1.f) * .5f) * .9f;
			return v3(x, 0, (idx % 2) ? .22f : -.22f);
		}
		if (side == 1 && m_cutFoeN > 6) {
			int cols = m_cutFoeN > 12 ? 6 : 4;
			int col = idx % cols;
			int row = idx / cols;
			return v3(1.15f + row * .7f, 0, (col - (cols - 1) * .5f) * .48f);
		}
		if (side == 0 && m_cutAllyN > 6) {
			int col = idx % 3;
			int row = idx / 3;
			return v3(-1.15f - row * .7f, 0, (col - 1) * .55f);
		}
		float x = (side == 0 ? -1.15f : 1.15f) + (side == 0 ? -1.f : 1.f) * idx * .82f;
		float z = (idx % 2) ? .3f : -.14f;
		return v3(x, 0, side == 0 ? z : -z);
	};
	if (m_cutKind == 0 && (m_cutPat < 5 || m_cutPat > 12)) {
		for (int i = 0; i < m_cutAllyN; i++) m_cutAllyPos[i] = defPos(0, i);
		for (int i = 0; i < m_cutFoeN; i++) m_cutFoePos[i] = defPos(1, i);
	} else if (m_cutKind == 0) {
		for (int i = 0; i < m_cutAllyN; i++) {
			float z = (i & 1) ? .42f : -.22f;
			m_cutAllyPos[i] = v3(-1.85f - i * .38f, 0, z);
		}
		for (int i = 0; i < m_cutFoeN; i++) {
			int cols = m_cutFoeN > 6 ? 4 : 3;
			int col = i % cols;
			int row = i / cols;
			m_cutFoePos[i] = v3(.72f + row * .62f, 0, (col - (cols - 1) * .5f) * .5f);
		}
	} else {
		for (int i = 0; i < m_cutFoeN; i++) {
			int cols = m_cutFoeN > 12 ? 6 : (m_cutFoeN > 6 ? 4 : 3);
			int col = i % cols;
			int row = i / cols;
			float z = (col - (cols - 1) * .5f) * .52f;
			float x = 1.45f + row * .72f;
			if (m_cutKind == 1) x += .35f;
			m_cutFoePos[i] = v3(x, 0, z);
		}
		if (m_cutKind == 1) {
			for (int i = 0; i < m_cutAllyN; i++) {
				float z = (i == 0) ? 0.f : ((i & 1) ? .78f : -.78f);
				float x = (i == 0) ? -.42f : -1.45f - (i - 1) * .2f;
				m_cutAllyPos[i] = v3(x, 0, z);
			}
		} else if (m_cutKind == 2 && m_seqSkill >= 0 && m_cutA >= 0 && m_cutA < m_b.nUnits) {
			BOOL playerCast = m_b.u[m_cutA].team == TEAM_PLAYER;
			V3* formPos = playerCast ? m_cutAllyPos : m_cutFoePos;
			int* formId = playerCast ? m_cutAlly : m_cutFoe;
			int formN = playerCast ? m_cutAllyN : m_cutFoeN;
			V3 fwd = playerCast ? v3(1.f, 0, 0) : v3(-1.f, 0, 0);
			V3 right = playerCast ? v3(0, 0, -1.f) : v3(0, 0, 1.f);
			V3 origin = playerCast ? v3(-1.25f, 0, 0) : v3(1.35f, 0, 0);
			int form = FormOf(m_seqSkill);
			int ord[96];
			int nOrd = 0;
			int at = -1;
			for (int i = 0; i < formN; i++) if (formId[i] == m_cutA) at = i;
			if (at >= 0) ord[nOrd++] = at;
			for (int i = 0; i < formN && nOrd < 96; i++) if (i != at) ord[nOrd++] = i;
			for (int k = 0; k < nOrd; k++) {
				float f, s, ef, es;
				FormHome(form, k, nOrd, f, s, ef, es);
				(void)ef; (void)es;
				formPos[ord[k]] = origin + fwd * f + right * s;
			}
			auto rankLine = [&](V3* pos, int n, float x0, float xSign) {
				int cols = n > 12 ? 6 : (n > 6 ? 4 : 3);
				if (cols < 1) cols = 1;
				for (int i = 0; i < n; i++) {
					int col = i % cols;
					int row = i / cols;
					pos[i] = v3(x0 + xSign * (float)row * 0.68f, 0, ((float)col - (cols - 1) * 0.5f) * 0.52f);
				}
			};
			if (playerCast) rankLine(m_cutFoePos, m_cutFoeN, 1.85f, 1.f);
			else rankLine(m_cutAllyPos, m_cutAllyN, -1.7f, -1.f);
		} else if (m_cutA >= 0 && m_cutA < m_b.nUnits) {
			const Unit& u = m_b.u[m_cutA];
			BOOL spread = (u.team == TEAM_PLAYER);
			if (spread) {
				for (int i = 0; i < m_cutAllyN; i++) {
					int col = i % 3;
					int row = i / 3;
					m_cutAllyPos[i] = v3(-0.85f - (float)row * 0.72f, 0.f, ((float)col - 1.f) * 0.62f);
				}
			} else {
				float ex = sinf(u.face), ez = cosf(u.face);
				if (m_cutD >= 0) {
					ex = (float)(m_b.u[m_cutD].x - u.x);
					ez = (float)(m_b.u[m_cutD].z - u.z);
				}
				float elen = sqrtf(ex * ex + ez * ez);
				if (elen < .01f) { ex = 1.f; ez = 0.f; }
				else { ex /= elen; ez /= elen; }
				for (int i = 0; i < m_cutAllyN; i++) {
					int id = m_cutAlly[i];
					float dx = (float)(m_b.u[id].x - u.x);
					float dz = (float)(m_b.u[id].z - u.z);
					float fwd = dx * ex + dz * ez;
					float lat = dx * ez - dz * ex;
					m_cutAllyPos[i] = v3(Clampf(-1.2f + fwd * .92f, -3.2f, .45f), 0, Clampf(lat * .92f, -1.7f, 1.7f));
				}
			}
		}
	}
	// 各参加者の足元に地面がなければ近くの地面へ寄せ、地面の高さへ合わせる（空中で立たせない）
	M4 inv = MInverse(CutSceneXform());
	int prefDeck = (m_cutA >= 0 && m_cutA < m_b.nUnits) ? m_b.u[m_cutA].deck : 0;
	auto snapUnit = [&](V3& cp, int ui, int side, unsigned char& plinth) {
		plinth = 0;
		if (ui < 0 || ui >= m_b.nUnits) return;
		const Unit& u = m_b.u[ui];
		BOOL fly = (UnitMoveType(u) == MV_FLY);
		auto testAt = [&](float cx, float cz, float& outDy) -> BOOL {
			V3 wp = MXformPt(inv, v3(cx, 0.f, cz));
			int ix = (int)floorf(wp.x), iz = (int)floorf(wp.z);
			float gy = 0.f;
			if (!CutCellGround(m_b.map, ix, iz, prefDeck, m_cutAnchor.y, gy)) return FALSE;
			if (fabsf(gy - m_cutAnchor.y) > 2.2f) return FALSE;
			outDy = gy - m_cutAnchor.y;
			return TRUE;
		};
		float dy = 0.f;
		if (testAt(cp.x, cp.z, dy)) { cp.y = dy; return; }
		if (fly) { cp.y = 0.f; return; }
		float bestX = cp.x, bestZ = cp.z, bestY = 0.f, bestD = 1e9f;
		BOOL ok = FALSE;
		for (int ring = 1; ring <= 8 && !ok; ring++) {
			float rad = ring * 0.5f;
			for (int a = 0; a < 16; a++) {
				float ang = a * (6.2831853f / 16.f);
				float tx = cp.x + cosf(ang) * rad;
				float tz = cp.z + sinf(ang) * rad;
				if (m_cutFoeN > 0) {
					if (side == 0 && tx > 0.3f) continue;
					if (side == 1 && tx < -0.3f) continue;
				}
				float tdy = 0.f;
				if (!testAt(tx, tz, tdy)) continue;
				float d2 = (tx - cp.x) * (tx - cp.x) + (tz - cp.z) * (tz - cp.z);
				if (d2 < bestD) { bestD = d2; bestX = tx; bestZ = tz; bestY = tdy; ok = TRUE; }
			}
		}
		if (ok) { cp.x = bestX; cp.z = bestZ; cp.y = bestY; }
		else { cp.y = 0.f; plinth = 1; }
	};
	for (int i = 0; i < m_cutAllyN; i++) snapUnit(m_cutAllyPos[i], m_cutAlly[i], 0, m_cutAllyPlinth[i]);
	for (int i = 0; i < m_cutFoeN; i++) snapUnit(m_cutFoePos[i], m_cutFoe[i], 1, m_cutFoePlinth[i]);
}

float Game::CutIntroLen() const
{
	if (m_cutKind == 1) return IsCraftSuper(m_seqSkill) ? 6.8f : 3.8f;
	if (m_cutKind == 2) return 3.4f;
	if (m_cutKind == 3) {
		int rank = SummonCutRank();
		if (rank >= 2) return 7.6f;
		if (rank >= 1) return 6.4f;
		return 5.4f;
	}
	if (m_ult) return 3.6f;
	switch (m_cutPat) {
	case 1: return 1.55f;
	case 2: return 1.45f;
	case 3: return 1.15f;
	case 4: return 1.35f;
	case 5: case 6: case 7: case 8: case 9: return 2.15f;
	case 10: return 2.4f;
	case 11: return 3.1f;
	case 12: return 2.2f;
	case 13: return 1.65f;
	default: return m_seqSkill >= 0 ? 1.05f : .45f;
	}
}

float Game::CutExitSpan() const
{
	if (m_cutKind == 3 && m_sumOn) return SummonDepartNeed();
	if (m_cutKind == 1) return IsCraftSuper(m_seqSkill) ? 2.6f : 1.7f;
	if (m_ult) return 1.35f;
	return 0.62f;
}

void Game::PoseFormAllies()
{
	if (m_cutKind != 2 || m_seqSkill < 0 || m_cutA < 0) return;
	int form = FormOf(m_seqSkill);
	int strike = m_cutStage >= 2;
	int allyClip = CL_RUN;
	if (strike) {
		allyClip = CL_1H_SLICE;
		switch (form) {
		case FM_CROSS: case FM_WALL: case FM_SQUARE: allyClip = CL_2H_SPIN; break;
		case FM_BACK: case FM_CHAIN: allyClip = CL_1H_STAB; break;
		case FM_TRI: allyClip = CL_2H_CHOP; break;
		case FM_DIA: allyClip = CL_1H_CHOP; break;
		case FM_ECHELON: allyClip = CL_1H_SHOOT; break;
		case FM_PINCER: allyClip = CL_2H_CHOP; break;
		case FM_WING: allyClip = CL_2H_SPIN; break;
		case FM_CIRCLE: allyClip = CL_CAST_LONG; break;
		case FM_PAIR: allyClip = CL_CAST_RAISE; break;
		default: break;
		}
	}
	auto poseOne = [&](int id) {
		if (id < 0 || id >= m_b.nUnits) return;
		if (!strike && id == m_cutA) return;
		if (PoseKeep(m_act[id], m_b.u[id], m_dieT[id], m_dispHp[id])) return;
		Actor& ac = m_act[id];
		ActorPlay(ac, allyClip, strike ? 0 : 1, .12f);
		ac.skillPose = strike ? m_seqSkill : -1;
		if (strike) {
			float wind = ActorClipLen(ac, m_lib, m_r, allyClip) * ActorWindup(ac, m_r, allyClip);
			ac.animSpeed = Clampf(wind / 0.72f, 0.12f, 1.15f);
		} else ac.animSpeed = 1.15f;
		m_b.u[id].flash = 1.f;
	};
	BOOL playerCast = m_cutA < m_b.nUnits && m_b.u[m_cutA].team == TEAM_PLAYER;
	if (playerCast) {
		for (int i = 0; i < m_cutAllyN; i++) poseOne(m_cutAlly[i]);
	} else {
		for (int i = 0; i < m_cutFoeN; i++) poseOne(m_cutFoe[i]);
	}
}

void Game::PoseLinkAllies()
{
	if (m_cutKind == 2 || m_cutA < 0) return;
	BOOL playerCast = (m_cutA < m_b.nUnits && m_b.u[m_cutA].team == TEAM_PLAYER);
	if (m_cutKind == 1) {
		BOOL ougi = IsCraftSuper(m_seqSkill);
		int clip = (m_cutStage >= 2) ? CL_CAST_SHOOT : (ougi ? CL_CHEER : CL_TAUNT);
		for (int i = 0; i < m_cutAllyN; i++) {
			int id = m_cutAlly[i];
			if (id == m_cutA || id < 0 || !playerCast) continue;
			if (PoseKeep(m_act[id], m_b.u[id], m_dieT[id], m_dispHp[id])) continue;
			Actor& ac = m_act[id];
			ActorPlay(ac, clip, m_cutStage >= 2 ? 0 : 1, .12f);
			ac.skillPose = -1;
			ac.animSpeed = m_cutStage >= 2 ? 0.85f : 1.f;
			m_b.u[id].flash = 1.f;
		}
		return;
	}
	for (int i = 0; i < m_cutAllyN; i++) {
		int id = m_cutAlly[i];
		if (id == m_cutA || id < 0 || PoseKeep(m_act[id], m_b.u[id], m_dieT[id], m_dispHp[id])) continue;
		BOOL join = playerCast;
		if (!join) {
			for (int k = 0; k < m_strkN; k++) if (m_strk[k].attacker == id && m_strk[k].counter == 0) { join = TRUE; break; }
		}
		if (!join) continue;
		int clip = CutClipFor(m_b.u[id], -1, i & 1);
		Actor& ac = m_act[id];
		ActorPlay(ac, clip, 0, .12f);
		ac.skillPose = -1;
		float wind = ActorClipLen(ac, m_lib, m_r, clip) * ActorWindup(ac, m_r, clip);
		ac.animSpeed = Clampf(wind / max(0.25f, CutIntroLen()), 0.12f, 1.15f);
		m_b.u[id].flash = 1.f;
	}
}

void Game::CutDressFx()
{
	if (m_cutA < 0) return;
	if (m_cutStage != 1 && m_cutStage != 2 && !(m_cutKind == 1 && m_cutStage == 3)) return;
	const SkillDef* sd = m_seqSkill >= 0 ? &SkillInfo(m_seqSkill) : NULL;
	DWORD ec = sd ? ElemColor(sd->element) : RGBA8(170, 210, 255);
	float r = (ec & 255) / 255.f, g = ((ec >> 8) & 255) / 255.f, b = ((ec >> 16) & 255) / 255.f;
	if (m_cutKind == 0) {
		V3 a = m_cutPosA + v3(0, .15f, 0);
		V3 d = (m_cutD >= 0 ? m_cutPosD : v3(1.2f, 0, 0)) + v3(0, .5f, 0);
		float u = fmodf(m_cutStageT * 2.2f, 1.f);
		switch (m_cutPat) {
		case 1:
			if (m_cutStage == 2) Burst(Lerp(a + v3(0, .55f, 0), d, u), 3, .55f, .1f, .2f, r, g, b, 3, 1, .2f, .05f, .1f);
			break;
		case 2: {
			float ang = m_time * 8.f;
			Burst(a + v3(cosf(ang) * .85f, .42f, sinf(ang) * .85f), 2, .35f, .1f, .2f, r, g, b, 6, 1, 0, 0, .2f);
			break;
		}
		case 3:
			if (m_cutStage == 2) Burst(Lerp(a + v3(0, .7f, 0), d, fmodf(m_cutStageT * 3.2f, 1.f)), 2, .2f, .07f, .14f, r, g, b, 3, 1, 0, .06f, 0);
			break;
		case 4:
			Burst(Lerp(a + v3(0, .85f, 0), d, fmodf(m_cutStageT * 3.4f, 1.f)), 1, 0, .07f, .12f, r, g, b, 0, 1, 0, .08f, 0);
			break;
		case 5:
			Burst(a + v3(0, .2f, 0), 3, .85f, .14f, .35f, 1.f, .42f, .12f, 5, 1, -1.2f, 0, .6f);
			break;
		case 6:
			Burst(a + v3(0, .9f, 0), 2, .22f, .12f, .4f, .7f, .9f, 1.f, 2, 1, .2f, 0, .1f);
			break;
		case 7:
			Burst(Lerp(a + v3(0, 1.1f, 0), d, fmodf(m_cutStageT * 4.2f, 1.f)), 2, 2.2f, .06f, .1f, 1.f, 1.f, .55f, 3, 1, 0, .12f, 0);
			break;
		case 8:
			Burst(a + v3(0, .08f, 0), 2, .4f, .16f, .45f, .32f, .1f, .48f, 0, 0, .15f, 0, .2f);
			break;
		case 9:
			Burst(a + v3(0, .5f, 0), 2, 1.7f, .1f, .28f, .72f, 1.f, .82f, 2, 1, 0, .05f, .4f);
			break;
		case 10: {
			V3 w = (m_cutD >= 0 ? m_cutPosD : m_cutPosA);
			Burst(w + v3(0, .08f, 0), 3, .35f, .14f, .55f, .45f, 1.f, .62f, 1, 1, -.8f, 0, .7f);
			float ang = m_time * 2.4f;
			for (int k = 0; k < 4; k++) {
				float a0 = ang + k * 1.5708f;
				Burst(w + v3(cosf(a0) * .7f, .35f + k * .12f, sinf(a0) * .7f), 1, .15f, .08f, .4f, .7f, 1.f, .8f, 2, 1, -.3f, 0, .25f);
			}
			break;
		}
		case 11: {
			V3 w = (m_cutD >= 0 ? m_cutPosD : m_cutPosA);
			float rise = Smooth01(fmodf(m_cutStageT * 0.45f, 1.f));
			Burst(w + v3(0, rise * 1.6f, 0), 4, .2f, .12f, .6f, 1.f, .95f, .55f, 2, 1, -1.6f, 0, .9f);
			Burst(w + v3(0, .05f, 0), 2, .8f, .16f, .4f, .85f, .9f, 1.f, 1, 1, .2f, 0, .3f);
			break;
		}
		case 12: {
			float ang = m_time * 1.8f;
			Burst(a + v3(cosf(ang) * .9f, .2f, sinf(ang) * .9f), 2, .25f, .12f, .45f, 1.f, .92f, .55f, 6, 1, .15f, 0, .35f);
			Burst(a + v3(0, .05f, 0), 1, .2f, .14f, .5f, .7f, .85f, 1.f, 1, 1, .1f, 0, .25f);
			break;
		}
		case 13:
			Burst(a + v3(0, .05f, 0), 2, .6f, .1f, .25f, r, g, b, 2, 1, .3f, 0, .4f);
			break;
		default:
			if (m_cutStage == 2) Burst(Lerp(a + v3(0, .7f, 0), d, u), 2, .4f, .08f, .18f, r, g, b, 3, 1, 0, .04f, 0);
			break;
		}
		if (m_ult) {
			float ang = m_time * 1.7f;
			for (int k = 0; k < 6; k++) {
				float a0 = ang + k * 1.0472f;
				Burst(a + v3(cosf(a0) * 1.2f, .3f + (k & 1) * .45f, sinf(a0) * 1.2f), 1, .25f, .1f, .42f, r, g, b, 2, 1, -.25f, 0, .35f);
			}
			Burst(a + v3(0, .2f + fmodf(m_cutStageT * .5f, 1.4f), 0), 2, .15f, .12f, .5f, 1.f, .95f, .7f, 1, 1, -.2f, 0, .6f);
			if (m_cutStage == 2)
				Burst(Lerp(a + v3(0, 1.3f, 0), d, fmodf(m_cutStageT * .9f, 1.f)), 3, .7f, .14f, .3f, r, g, b, 3, 1, 0, .08f, .25f);
		}
		return;
	}
	if (m_cutKind == 1) {
		BOOL ougi = IsCraftSuper(m_seqSkill);
		int kind = sd ? sd->kind : SK_PHYS;
		int el = sd ? sd->element : EL_NONE;
		int shape = sd ? sd->shape : 0;
		int area = sd ? sd->area : 0;
		V3 a = m_cutPosA;
		int n = ougi ? 8 : 5;
		float spin = m_time * (ougi ? 1.35f : 1.05f);
		float rad0 = ougi ? 1.55f : 1.05f;
		for (int k = 0; k < n; k++) {
			float ang = spin + k * 6.2831853f / (float)n;
			float y = .18f + sinf(m_time * 2.f + k) * .12f;
			Burst(a + v3(cosf(ang) * rad0, y, sinf(ang) * rad0 * .72f), 1, .2f, .1f, .38f, r, g, b, 6, 1, .15f, 0, .25f);
		}
		if (kind == SK_HEAL || kind == SK_BUFF) {
			V3 w = (kind == SK_HEAL && m_cutD >= 0) ? m_cutPosD : a;
			float rise = fmodf(m_time * (kind == SK_HEAL ? .7f : 1.1f), 1.f);
			Burst(w + v3(0, rise * 1.7f, 0), 2, .15f, .12f, .55f, r, g, b, 2, 1, -1.1f, 0, .7f);
			for (int k = 0; k < 4; k++) {
				float ang = -spin * .6f + k * 1.5708f;
				float rad = kind == SK_BUFF ? 1.15f : .75f;
				Burst(w + v3(cosf(ang) * rad, .35f + k * .08f, sinf(ang) * rad), 1, .1f, .08f, .45f, r, g, b, 6, 1, -.2f, 0, .2f);
			}
		} else if (el == EL_FIRE) {
			Burst(a + v3(0, .08f, 0), 2, .55f, .12f, .4f, 1.f, .4f, .08f, 2, 1, -.7f, .1f, .8f);
			Burst(a + v3(sinf(spin) * .8f, .15f + fmodf(m_time, 1.f) * .9f, cosf(spin) * .5f), 1, .3f, .08f, .35f, 1.f, .55f, .1f, 2, 1, -.4f, 0, .4f);
		} else if (el == EL_ICE) {
			for (int k = 0; k < 3; k++) {
				float ang = k * 2.094f + spin * .3f;
				float h = fmodf(m_time * .45f + k * .2f, 1.f);
				Burst(a + v3(cosf(ang) * 1.1f, h * 1.8f, sinf(ang) * 1.1f), 1, .1f, .1f, .5f, .75f, .92f, 1.f, 3, 1, -1.4f, .05f, .2f);
			}
			Burst(a + v3(0, 2.2f, 0), 1, .2f, .06f, .4f, .85f, .95f, 1.f, 3, 1, 2.4f, .2f, 0);
		} else if (el == EL_THUNDER) {
			float ang = spin * 2.f;
			Burst(a + v3(cosf(ang) * 1.4f, 3.2f, sinf(ang) * 1.4f), 1, 2.2f, .06f, .22f, .8f, .9f, 1.f, 3, 1, 6.f, .4f, 0);
			Burst(a + v3(0, .1f, 0), 1, .4f, .1f, .25f, 1.f, 1.f, .7f, 2, 1, .2f, 0, .15f);
		} else if (el == EL_HOLY) {
			Burst(a + v3(0, fmodf(m_time * .55f, 1.f) * 2.4f, 0), 2, .12f, .1f, .5f, 1.f, .94f, .6f, 2, 1, -1.5f, 0, .8f);
			Burst(a + v3(cosf(spin) * .6f, 1.2f, sinf(spin) * .6f), 1, .1f, .08f, .45f, 1.f, .95f, .75f, 6, 1, -.2f, 0, .2f);
		} else if (el == EL_DARK) {
			float rr = 1.8f - fmodf(m_time * .4f, 1.f) * 1.2f;
			Burst(a + v3(cosf(spin) * rr, .3f, sinf(spin) * rr), 2, .25f, .1f, .4f, .4f, .12f, .65f, 1, 1, .15f, 0, .1f);
		} else if (el == EL_WIND) {
			Burst(a + v3(cosf(spin * 1.8f) * 1.5f, .7f + sinf(spin) * .25f, sinf(spin * 1.8f) * 1.5f), 1, 1.1f, .08f, .3f, .7f, .95f, .85f, 6, 1, -.05f, .2f, .1f);
		} else if (el == EL_EARTH) {
			float ang = fmodf(m_time * .8f, 6.2831853f);
			Burst(a + v3(cosf(ang) * (0.4f + fmodf(m_time, 1.2f)), .05f, sinf(ang) * (0.4f + fmodf(m_time, 1.2f))), 2, .6f, .1f, .3f, .5f, .38f, .22f, 3, 0, 1.2f, 0, .35f);
		} else if (el == EL_POISON) {
			Burst(a + v3(sinf(spin) * .9f, .2f + fmodf(m_time * .35f, 1.f) * 1.1f, cosf(spin * .7f) * .9f), 1, .12f, .12f, .6f, .4f, .85f, .25f, 1, 1, -.15f, 0, .3f);
		} else {
			float swing = sinf(m_time * 2.4f);
			Burst(a + v3(.35f + swing * .15f, .95f, swing * .9f), 2, .8f, .08f, .22f, r, g, b, 1, 1, 0, .15f, 0);
			Burst(a + v3(.35f, .7f, -swing * .7f), 1, .5f, .07f, .2f, 1.f, .92f, .7f, 1, 1, 0, .1f, 0);
		}
		if (shape == SH_LINE) {
			float u = fmodf(m_time * 1.4f, 1.f);
			Burst(a + v3(u * 2.4f, .85f, 0), 2, 1.2f, .08f, .2f, r, g, b, 1, 1, 0, .12f, 0);
		} else if (shape == SH_FAN) {
			for (int k = -2; k <= 2; k++) {
				float yaw = k * .35f;
				Burst(a + v3(cosf(yaw) * 1.3f, .8f, sinf(yaw) * 1.3f), 1, .3f, .08f, .28f, r, g, b, 1, 1, 0, .05f, .1f);
			}
		} else if (area >= 2) {
			float grow = fmodf(m_time * .5f, 1.f);
			float ang = spin;
			Burst(a + v3(cosf(ang) * grow * 2.2f, .08f, sinf(ang) * grow * 2.2f), 2, .2f, .12f, .35f, r, g, b, 2, 1, .1f, 0, .15f);
		}
		if (ougi) {
			Burst(a + v3(0, fmodf(m_time * .4f, 1.f) * 3.2f, 0), 2, .1f, .14f, .55f, 1.f, .95f, .72f, 2, 1, -1.2f, 0, 1.f);
			float ang = -spin * 1.4f;
			Burst(a + v3(cosf(ang) * 2.1f, .4f, sinf(ang) * 1.5f), 2, .35f, .12f, .4f, r, g, b, 6, 1, .2f, 0, .4f);
		}
		if (m_cutStage == 2 && m_cutFoeN > 0 && kind != SK_HEAL && kind != SK_BUFF) {
			int slot = (int)(m_cutStageT * 2.2f) % m_cutFoeN;
			V3 to = m_cutFoePos[slot] + v3(0, .7f, 0);
			float u = fmodf(m_cutStageT * 1.5f, 1.f);
			Burst(Lerp(a + v3(0, 1.05f, 0), to, u), ougi ? 3 : 2, .6f, .14f, .24f, r, g, b, 3, 1, 0, .08f, .1f);
			if (ougi && el == EL_THUNDER)
				Burst(to + v3(0, 2.4f, 0), 1, 3.f, .06f, .2f, .85f, .92f, 1.f, 3, 1, 5.f, .3f, 0);
			if (ougi && el == EL_FIRE)
				Burst(to, 2, .8f, .16f, .3f, 1.f, .4f, .08f, 2, 1, -.3f, .1f, .4f);
		}
		if (m_cutStage == 3) {
			float fade = 1.f - Smooth01(m_cutStageT / (ougi ? 2.6f : 1.7f));
			if (fade > 0.05f)
				Burst(a + v3(sinf(spin) * rad0, .4f + fade, cosf(spin) * rad0 * .6f), 1, .15f, .08f, .35f * fade + .05f, r, g, b, 2, 1, .25f, 0, .15f);
		}
		return;
	}
	if (m_cutKind != 2) {
		V3 home = m_cutAllyN > 0 ? m_cutAllyPos[0] : m_cutPosA;
		Burst(home + v3(0, .05f, 0), 1, .2f, .1f, .28f, .55f, .82f, 1.f, 2, 1, .3f, 0, .4f);
		for (int i = 1; i < m_cutAllyN; i++) {
			float u = fmodf(m_time * .65f + i * .21f, 1.f);
			V3 p = Lerp(home, m_cutAllyPos[i], u) + v3(0, .12f, 0);
			Burst(p, 1, 0, .11f, .22f, .45f, .78f, 1.f, 2, 1, 0, 0, .15f);
			Burst(m_cutAllyPos[i] + v3(0, .04f, 0), 1, .1f, .08f, .25f, 1.f, .86f, .45f, 1, 1, .2f, 0, .3f);
		}
		return;
	}
	BOOL playerCast = m_cutA < m_b.nUnits && m_b.u[m_cutA].team == TEAM_PLAYER;
	const V3* fp = playerCast ? m_cutAllyPos : m_cutFoePos;
	int fn = playerCast ? m_cutAllyN : m_cutFoeN;
	const V3* tp = playerCast ? m_cutFoePos : m_cutAllyPos;
	int tn = playerCast ? m_cutFoeN : m_cutAllyN;
	if (fn <= 0) return;
	int form = m_seqSkill >= 0 ? FormOf(m_seqSkill) : 0;
	V3 home = fp[0];
	for (int i = 1; i < fn; i++) {
		float u = fmodf(m_time * .55f + i * .17f, 1.f);
		Burst(Lerp(home, fp[i], u) + v3(0, .16f, 0), 1, 0, .1f, .28f, .45f, .78f, 1.f, 2, 1, 0, 0, .12f);
		Burst(fp[i] + v3(0, .05f, 0), 1, .08f, .08f, .3f, 1.f, .86f, .45f, 1, 1, .15f, 0, .2f);
	}
	if (form == FM_CIRCLE && fn > 1) {
		V3 c = v3(0, 0, 0);
		for (int i = 0; i < fn; i++) c = c + fp[i];
		c = c * (1.f / fn);
		float ang = m_time * 1.4f;
		Burst(c + v3(cosf(ang) * 1.35f, .12f, sinf(ang) * 1.35f), 2, .2f, .1f, .35f, .55f, .85f, 1.f, 6, 1, 0, 0, .2f);
	}
	if (m_cutStage != 2 || tn <= 0) return;
	float atk = fmodf(m_cutStageT * .85f, 1.f);
	if (form == FM_WALL) {
		V3 a0 = home + v3(0, .7f, 0);
		V3 b0 = tp[0] + v3(0, .6f, 0);
		for (int k = 0; k < 4; k++) {
			float u = fmodf(atk + k * .18f, 1.f);
			Burst(Lerp(a0, b0, u) + v3(0, 0, (k - 1.5f) * .35f), 2, .4f, .12f, .22f, r, g, b, 1, 1, 0, .05f, 0);
		}
	} else if (form == FM_PINCER) {
		for (int i = 1; i < fn; i++) {
			V3 to = tp[min(i, tn - 1)] + v3(0, .55f, 0);
			float u = fmodf(atk + i * .2f, 1.f);
			Burst(Lerp(fp[i] + v3(0, .7f, 0), to, u), 2, .3f, .12f, .2f, 1.f, .55f, .25f, 1, 1, 0, .04f, 0);
		}
	} else if (form == FM_CHAIN || form == FM_BACK) {
		int slot = (int)(m_cutStageT * 1.6f) % fn;
		V3 to = tp[min(slot, tn - 1)] + v3(0, .6f, 0);
		float u = fmodf(m_cutStageT * 2.2f, 1.f);
		Burst(Lerp(fp[slot] + v3(0, .8f, 0), to, u), 2, .5f, .12f, .24f, r, g, b, 3, 1, 0, .06f, 0);
	} else if (form == FM_CIRCLE) {
		V3 c = v3(0, 0, 0);
		for (int i = 0; i < fn; i++) c = c + fp[i];
		c = c * (1.f / fn);
		V3 to = tp[0] + v3(0, .55f, 0);
		float u = Smooth01(fmodf(m_cutStageT * .45f, 1.f));
		Burst(Lerp(c + v3(0, 1.1f, 0), to, u), 3, .6f, .16f, .3f, .7f, .9f, 1.f, 2, 1, 0, .08f, .2f);
	} else {
		for (int i = 0; i < fn; i++) {
			V3 to = tp[min(i, tn - 1)] + v3(0, .65f, 0);
			float u = fmodf(atk + i * .13f, 1.f);
			Burst(Lerp(fp[i] + v3(0, .85f, 0), to, u), 1, 0, .13f, .16f, r, g, b, 6, 1, 0, .05f, 0);
		}
	}
}

M4 Game::CutSceneXform() const
{
	return MMul(MTrans(-m_cutAnchor.x, -m_cutAnchor.y, -m_cutAnchor.z), MRotY(PI * 0.5f - m_cutYaw));
}

V3 Game::ActorPos(int ui) const
{
	float kb = m_act[ui].recoil * .42f;
	if (m_seqCut && m_cutStage >= 1 && m_cutStage <= 3) {
		int side = 0, idx = 0;
		if (CutFind(ui, &side, &idx)) {
			V3 p = CutStand(side, idx);
			float lx = m_lunge[ui];
			p.x += side == 0 ? (lx - kb) : (kb - lx);
			p.y += m_b.u[ui].hover + m_lungeY[ui];
			if (m_cutKind == 2 && m_cutStage == 1 && m_seqSkill >= 0 && m_cutA >= 0 && m_cutA < m_b.nUnits) {
				BOOL playerCast = m_b.u[m_cutA].team == TEAM_PLAYER;
				int formSide = playerCast ? 0 : 1;
				if (side == formSide) {
					const int* ids = formSide == 0 ? m_cutAlly : m_cutFoe;
					int n = formSide == 0 ? m_cutAllyN : m_cutFoeN;
					float f, s, ef, es;
					FormHome(FormOf(m_seqSkill), FormOrd(ids, n, idx, m_cutA), n, f, s, ef, es);
					(void)f; (void)s;
					float u = Smooth01(m_cutStageT / max(0.4f, CutIntroLen()));
					V3 fwd = playerCast ? v3(1.f, 0, 0) : v3(-1.f, 0, 0);
					V3 right = playerCast ? v3(0, 0, -1.f) : v3(0, 0, 1.f);
					p = p + fwd * (ef * (1.f - u)) + right * (es * (1.f - u));
				}
			}
			if (m_cutStage == 3) {
				const Unit& u = m_b.u[ui];
				V3 mapP = UnitGroundPos(u);
				mapP.y += u.hover;
				V3 onStage = MXformPt(CutSceneXform(), mapP);
				float uBlend = Smooth01(m_cutStageT / 0.3f);
				p = Lerp(p, onStage, uBlend);
			}
			return p;
		}
	}
	const Unit& u = m_b.u[ui];
	const Actor& a = m_act[ui];
	float f = m_faceShow[ui];
	return v3(u.px + sinf(f) * m_lunge[ui] + a.recoilX * kb, u.py + u.hover + m_lungeY[ui], u.pz + cosf(f) * m_lunge[ui] + a.recoilZ * kb);
}

float Game::ActorFace(int ui) const
{
	if (m_seqCut && m_cutStage >= 1 && m_cutStage <= 3) {
		int side = 0, idx = 0;
		if (CutFind(ui, &side, &idx)) {
			if (m_cutFoeN <= 0) return PI - .45f;
			if (m_cutKind == 2 && m_seqSkill >= 0 && FormOf(m_seqSkill) == FM_PINCER && m_cutA >= 0 && m_cutA < m_b.nUnits) {
				BOOL playerCast = m_b.u[m_cutA].team == TEAM_PLAYER;
				int formSide = playerCast ? 0 : 1;
				if (side == formSide) {
					const int* ids = formSide == 0 ? m_cutAlly : m_cutFoe;
					int n = formSide == 0 ? m_cutAllyN : m_cutFoeN;
					if (FormOrd(ids, n, idx, m_cutA) > 0)
						return formSide == 0 ? -PI * .5f : PI * .5f;
				}
			}
			const V3* mine = side == 0 ? m_cutAllyPos : m_cutFoePos;
			const V3* theirs = side == 0 ? m_cutFoePos : m_cutAllyPos;
			int mineN = side == 0 ? m_cutAllyN : m_cutFoeN;
			int tn = side == 0 ? m_cutFoeN : m_cutAllyN;
			if (idx < 0 || idx >= mineN || tn <= 0) return side == 0 ? PI * .5f : -PI * .5f;
			V3 me = mine[idx];
			V3 them = v3(0, 0, 0);
			for (int i = 0; i < tn; i++) them = them + theirs[i];
			them = them * (1.f / (float)tn);
			float dx = them.x - me.x, dz = them.z - me.z;
			if (dx * dx + dz * dz < 0.04f) return side == 0 ? PI * .5f : -PI * .5f;
			return atan2f(dx, dz);
		}
	}
	return m_faceShow[ui];
}

BOOL Game::UnitInArena(int ui) const
{
	return CutFind(ui, NULL, NULL);
}

void Game::SeqImpact(const SeqStep& st, int volley)
{
	BOOL cutView = m_seqCut && m_cutStage >= 1 && m_cutStage <= 3;
	int music = 0;
	const SkillDef* sd = st.skill >= 0 ? &SkillInfo(st.skill) : NULL;
	int el = sd ? sd->element : EL_NONE;
	int kind = sd ? sd->kind : SK_PHYS;
	// 範囲技で同じ音を的の数だけ重ねると割れるので、一度の着弾では種類ごとに一回だけ鳴らす。
	int heard = 0;
	auto sfxOnce = [&](int bit) { if (heard & bit) return FALSE; heard |= bit; return TRUE; };
	for (int k = 0; k < st.nHits; k++) {
		const Strike& h = st.hits[k];
		if (h.volley != volley) continue;
		int d = h.defender;
		Unit& du = m_b.u[d];
		BOOL visible = !cutView || UnitInArena(d);
		float visH = m_act[d].height;
		if (cutView && visH > 1.32f) visH = 1.32f;
		float zPop = cutView ? -.48f : 0.f;
		V3 head = ActorPos(d) + v3(0, visH * .9f + .12f, zPop);
		V3 mid = ActorPos(d) + v3(0, visH * .5f, cutView ? -.22f : 0.f);
		if (!cutView || !visible) {
			V3 mp = v3(du.px, du.py + du.hover, du.pz);
			head = mp + v3(0, m_act[d].height * .9f + .1f, 0);
			mid = mp + v3(0, m_act[d].height * .5f, 0);
		}
		if (h.volley > 0) {
			int slot = h.volley % 4;
			head.y += 0.06f + slot * 0.04f;
			head.x += (slot & 1) ? 0.32f : -0.32f;
			head.z += (slot >= 2) ? 0.14f : -0.10f;
		}
		wchar_t s[48];
		auto pop = [&](const wchar_t* txt, DWORD col, int style, int pat, float delay, int lane = 0) {
			if (visible) AddPopup(head, txt, col, style, pat, delay, 0, lane);
			else {
				Popup pp = {};
				pp.p = head; wcsncpy_s(pp.s, txt, _TRUNCATE); pp.col = col; pp.style = style; pp.pat = pat;
				pp.life = style == 2 ? 1.6f : 1.25f; pp.size = style == 2 ? 1.35f : 1.f; pp.delay = delay;
				pp.lane = lane;
				m_deferPopups.push_back(pp);
			}
		};
		if (kind == SK_HEAL) {
			music = 1;
			m_dispHp[d] = min((float)du.ch.stat[S_HP], m_dispHp[d] - h.dmg);
			swprintf_s(s, L"+%s", TacNum(-h.dmg));
			pop(s, RGBA8(120, 255, 150), 0, MSG_RISE, 0);
			if (sd && sd->effect == EF_RAISE && h.hit && m_dieT[d] >= 0.f) {
				m_dieT[d] = -1;
				du.dissolve = 0;
				du.flash = 1.f;
				ActorPlay(m_act[d], CL_SPAWN, 0, .8f);
				pop(sd ? SkillLabel(st.skill) : TT(TX_SK_RAISE), RGBA8(255, 236, 170), 1, MSG_RISE, .12f);
				Burst(mid, 22, 2.4f, .1f, 1.1f, 1.f, .92f, .55f, 2, 1, -1.2f, 0, .9f);
			}
			if (sd && sd->effect == EF_CLEANSE && h.landed) pop(EffectWord(EF_CLEANSE), RGBA8(180, 230, 255), 1, MSG_FACE, .2f);
			{
				wchar_t an[40], dn[40], line[96];
				UnitTitle(m_b.u[h.attacker], an, 40);
				UnitTitle(du, dn, 40);
				swprintf_s(line, L"%s  %s  +%s", an, dn, TacNum(-h.dmg));
				AddLog(line, RGBA8(120, 255, 160));
			}
			if (sfxOnce(1)) TacSfxHit(st.skill, kind, el, UnitMotionStyle(m_b.u[h.attacker], st.skill), 0);
			if (sd && sd->effect == EF_CLEANSE && h.landed && sfxOnce(2)) TacSfxStatus(EF_CLEANSE, 0);
			if (visible || !cutView) ElementFx(EL_NONE, SK_HEAL, mid, mid, FALSE);
			continue;
		}
		if (kind == SK_BUFF) {
			wchar_t bmsg[96];
			DWORD bcol = RGBA8(150, 210, 255);
			int turns = 3;
			if (sd && sd->effect == EF_BUFF_ATK) turns = du.buffAtk > 0 ? du.buffAtk : 3;
			else if (sd && sd->effect == EF_BUFF_DEF) turns = du.buffDef > 0 ? du.buffDef : 3;
			else if (sd && sd->effect == EF_BUFF_AGI) turns = du.buffAgi > 0 ? du.buffAgi : 3;
			FormatBuffCallout(sd ? sd->effect : 0, turns, bmsg, 96, &bcol);
			pop(bmsg, bcol, 1, MSG_FACE, 0);
			{
				wchar_t an[40], dn[40], line[140];
				UnitTitle(m_b.u[h.attacker], an, 40);
				UnitTitle(du, dn, 40);
				swprintf_s(line, L"%s  %s  %s", an, dn, bmsg);
				AddLog(line, bcol);
			}
			if (sfxOnce(1)) TacSfx(TS_BUFF);
			if (visible || !cutView) ElementFx(EL_NONE, SK_BUFF, mid, mid, FALSE);
			continue;
		}
		if (!h.hit) {
			BOOL landed = FALSE;
			for (int q = 0; q < st.nHits; q++) if (st.hits[q].defender == d && st.hits[q].hit) landed = TRUE;
			if (!landed && !PoseGround(m_act[d], du, m_dieT[d], m_dispHp[d])) {
				m_act[d].recoil = 0.f;
				ActorPlay(m_act[d], CL_DODGE, 0, .06f);
			}
			pop(TT(TX_BT_MISS), RGBA8(200, 220, 255), 1, MSG_DROP, 0);
			{
				wchar_t an[40], dn[40], line[96];
				UnitTitle(m_b.u[h.attacker], an, 40);
				UnitTitle(du, dn, 40);
				swprintf_s(line, L"%s  %s  %s", an, dn, TT(TX_BT_MISS));
				AddLog(line, RGBA8(180, 200, 230));
			}
			if (sfxOnce(4)) TacSfxMiss(kind, UnitMotionStyle(m_b.u[h.attacker], st.skill));
			continue;
		}
		music = 1;
		m_dispHp[d] = max(0.f, m_dispHp[d] - h.dmg);
		if (h.guts) m_dispHp[d] = max(1.f, m_dispHp[d]);
		// 解決後の残りより下には落とさない。表示だけ 0 になると、HP が残った体が死亡姿勢で固まる。
		if (du.alive && du.hp > 0 && m_dispHp[d] < (float)du.hp) m_dispHp[d] = (float)du.hp;
		if (h.drain > 0) {
			m_dispHp[h.attacker] = min((float)m_b.u[h.attacker].ch.stat[S_HP], m_dispHp[h.attacker] + h.drain);
			swprintf_s(s, L"+%s", TacNum(h.drain));
			AddPopup(ActorPos(h.attacker) + v3(0, min(m_act[h.attacker].height, cutView ? 1.32f : m_act[h.attacker].height) + .1f, cutView ? -.4f : 0.f), s, RGBA8(120, 255, 150), 0, MSG_RISE, .25f);
			{ wchar_t an[40], lg[96]; UnitTitle(m_b.u[h.attacker], an, 40); swprintf_s(lg, L"%s  %s", an, s); AddLog(lg, RGBA8(120, 255, 150)); }
		}
		swprintf_s(s, L"%s", TacNum(h.dmg));
		BOOL followDead = h.overkill && !h.kill && du.hp <= 0;
		if (h.counter == 2) {
			pop(TT(TX_BT_FAIRY), RGBA8(255, 186, 255), 2, MSG_BLUR, 0, 1);
			if (sfxOnce(8)) TacSfx(TS_CRIT);
			pop(s, RGBA8(255, 210, 255), 2, MSG_BURST, .12f, 0);
			Shake(.78f);
			m_hitScreenT = m_hitScreenMax = 0.42f;
			m_fairyScreenT = m_fairyScreenMax = 0.42f;
			m_fairyFxT = max(m_fairyFxT, 2.05f);
			m_fairyPosA = ActorPos(h.attacker);
			m_fairyPosD = mid;
			if (visible || !cutView) {
				Burst(mid, 34, 6.2f, .14f, .95f, 1.f, .62f, .96f, 2, 1, -1.2f, 0, .5f);
				Burst(mid, 24, 5.0f, .12f, .85f, .56f, .96f, 1.f, 8, 1, -0.4f, 5.f, .8f, .1f);
				Burst(mid, 3, .1f, 1.15f, .62f, 1.f, .86f, .52f, 1, 1, 0, 0, 0, 2.2f);
				SpawnDebris(mid, v3(0, 2.6f, 0), 3, 10, 0.085f, RGBA8(255, 196, 255));
			}
			m_flashWhite = max(m_flashWhite, cutView ? 0.16f : 0.08f);
		} else if (h.crit) {
			pop(TT(TX_BT_CRITICAL), RGBA8(255, 230, 80), 2, MSG_BLUR, 0, 1);
			if (sfxOnce(8)) TacSfx(TS_CRIT);
			pop(s, RGBA8(255, 220, 60), 2, MSG_BLUR, .12f, 0);
			Shake(.65f);
			m_critScreenT = m_critScreenMax = 0.54f;
			m_hitScreenT = m_hitScreenMax = 0.38f;
			m_flashWhite = max(m_flashWhite, cutView ? 0.78f : 0.42f);
		} else {
			pop(s, kind == SK_MAGIC ? RGBA8(200, 170, 255) : RGBA8(255, 255, 255), 0, MSG_BURST, 0);
			Shake(.22f);
			m_hitScreenT = m_hitScreenMax = cutView ? 0.26f : 0.16f;
			BOOL ally = du.team == TEAM_PLAYER;
			if (sfxOnce(ally && kind != SK_MAGIC ? 16 : 32)) TacSfxHit(st.skill, kind, el, UnitMotionStyle(m_b.u[h.attacker], st.skill), ally);
		}
		if (visible || !cutView) {
			int playEl = el;
			if (playEl == EL_NONE && h.attacker >= 0 && h.attacker < m_b.nUnits) {
				const GearDef* w = GearOf(m_b.u[h.attacker].ch.reserved[6]);
				if (w && w->kind == 0 && w->elem >= EL_FIRE && w->elem <= EL_POISON) playEl = w->elem;
			}
			StrikeFx(st.skill, playEl, kind, UnitMotionStyle(m_b.u[h.attacker], st.skill), ActorPos(h.attacker), mid, h.crit || cutView);
			if (h.react && h.react != playEl)
				ElementFx(h.react, SK_MAGIC, mid, mid, TRUE);
			if (h.crit) Burst(mid, 30, 7.f, .09f, .5f, 1.f, .95f, .6f, 3, 1, 3.f, .06f, .2f);
		}
		if (h.hit) {
			// 属性入れ替え（炎→氷など）は直前の属性を残して滑らかにクロスフェードする。
			if (h.reactFrom > 0) { m_ailBlend[d] = 1.05f; m_ailBlendEl[d] = h.reactFrom; }
			// 食らったこの瞬間に初めて見た目の異常を更新（予測解決の段階では動かさない）。
			VisAil& va = m_visAil[d];
			va.poison = du.poison; va.slow = du.slow; va.defDown = du.defDown;
			va.sleep = du.sleep; va.confuse = du.confuse; va.stun = du.stun; va.freeze = du.freeze;
			va.burn = du.burn; va.bleed = du.bleed; va.blind = du.blind; va.silence = du.silence;
		}
		{
			wchar_t an[40], dn[40], line[160];
			UnitTitle(m_b.u[h.attacker], an, 40);
			UnitTitle(du, dn, 40);
			const wchar_t* sk = sd ? (IsCraftId(st.skill) ? CraftName(st.skill) : SkillLabel(st.skill)) : TT(TX_BT_ATTACK);
			swprintf_s(line, L"%s  %s  %s  %s%s", an, sk, dn, TacNum(h.dmg), h.crit ? L" !" : L"");
			if (h.overkill) { wcscat_s(line, L"  "); wcscat_s(line, TT(TX_BT_OVERKILL)); }
			if (h.guts) { wcscat_s(line, L"  "); wcscat_s(line, TT(TX_BT_GUTS)); }
			if (h.counter == 2) { wcscat_s(line, L"  "); wcscat_s(line, TT(TX_BT_FAIRY)); }
			AddLog(line, h.guts ? RGBA8(255, 210, 120) : (h.overkill ? RGBA8(255, 170, 80) : (h.crit ? RGBA8(255, 220, 80) : RGBA8(235, 235, 240))));
		}
		if (h.overkill) pop(TT(TX_BT_OVERKILL), RGBA8(255, 170, 80), 1, MSG_BLUR, h.crit ? .28f : .14f, 4);
		if (h.guts) { pop(TT(TX_BT_GUTS), RGBA8(255, 196, 96), 1, MSG_FACE, .22f, 3); if (sfxOnce(64)) TacSfx(TS_GUTS); }
		if (!followDead) {
		du.flash = 1.f;
		{
			float dx = du.px - m_b.u[h.attacker].px, dz = du.pz - m_b.u[h.attacker].pz;
			float len = sqrtf(dx * dx + dz * dz);
			if (len < .05f) { dx = -sinf(du.face); dz = -cosf(du.face); len = 1.f; }
			m_act[d].recoilX = dx / len;
			m_act[d].recoilZ = dz / len;
			m_act[d].recoil = h.crit ? 1.f : .75f;
		}
		if (h.kill) {
			if (du.team == TEAM_PLAYER) { if (sfxOnce(128)) TacSfx(TS_FALL); }
			else if (sfxOnce(256)) TacSfx(TS_DEATH);
			if (m_act[d].clip != CL_DEATH) ActorPlay(m_act[d], CL_DEATH, 0, .08f);
			if (m_dieT[d] < 0) m_dieT[d] = 0;
		} else if (!PoseGround(m_act[d], du, m_dieT[d], m_dispHp[d])) {
			int guard = !h.crit && kind != SK_MAGIC && UnitFacing(m_b.u[h.attacker], du) == 0;
			ActorPlay(m_act[d], guard ? CL_BLOCK : (h.crit ? CL_HIT_B : CL_HIT_A), 0, .06f);
		}
		}
		if (!followDead && sd && sd->effect != EF_NONE && sd->effect != EF_DRAIN && sd->effect != EF_IGNDEF
			&& sd->effect != EF_BUFF_ATK && sd->effect != EF_BUFF_DEF && sd->effect != EF_BUFF_AGI
			&& sd->effect != EF_RAISE && sd->effect != EF_REACT && sd->effect != EF_WARP && sd->effect != EF_CLEANSE) {
			int fx = sd->effect;
			int elShow = EL_NONE;
			if (fx == EF_BURN) elShow = EL_FIRE;
			else if (fx == EF_FREEZE) elShow = EL_ICE;
			else if (fx == EF_POISON) elShow = EL_POISON;
			else if (fx == EF_BLEED || fx == EF_BLIND || fx == EF_SILENCE) elShow = EL_DARK;
			else if (fx == EF_SLEEP || fx == EF_STUN) elShow = EL_HOLY;
			else if (fx == EF_SLOW) elShow = EL_WIND;
			else if (fx == EF_CONFUSE) elShow = EL_THUNDER;
			else if (fx == EF_DEFDOWN) elShow = EL_EARTH;
			BOOL blocked = UnitResistsEffect(m_b.u[d], fx);
			if (!blocked && !h.kill) {
				VisAil& va = m_visAil[d];
				if (fx == EF_BURN && va.burn <= 0) va.burn = 2;
				else if (fx == EF_FREEZE && va.freeze <= 0) va.freeze = 2;
				else if (fx == EF_POISON && va.poison <= 0) va.poison = 2;
				else if (fx == EF_BLEED && va.bleed <= 0) va.bleed = 2;
				else if (fx == EF_SLEEP && va.sleep <= 0) va.sleep = 1;
				else if (fx == EF_STUN && va.stun <= 0) va.stun = 1;
				else if (fx == EF_SLOW && va.slow <= 0) va.slow = 2;
				else if (fx == EF_BLIND && va.blind <= 0) va.blind = 2;
				else if (fx == EF_SILENCE && va.silence <= 0) va.silence = 2;
				else if (fx == EF_CONFUSE && va.confuse <= 0) va.confuse = 2;
				else if (fx == EF_DEFDOWN && va.defDown <= 0) va.defDown = 2;
			}
			if (!blocked && elShow != EL_NONE && (visible || !cutView))
				ElementFx(elShow, SK_MAGIC, mid, mid, TRUE);
			int tx = -1;
			if (fx == EF_POISON) tx = TX_BT_POISON;
			else if (fx == EF_SLOW) tx = TX_BT_SLOWED;
			else if (fx == EF_DEFDOWN) tx = TX_ST_DEF;
			const wchar_t* ail = EffectWord(fx);
			if (blocked || tx >= 0 || ail) {
				wchar_t e[48];
				if (blocked) swprintf_s(e, L"%s", LangPick14(L"無効", L"Blocked", L"Bloqué", L"Annullato", L"Anulado", L"무효", L"无效", L"مُبطل", L"Блок", L"Geblockt", L"Anulado", L"Geblokkeerd", L"Zablokowane", L"Geçersiz"));
				else if (ail) swprintf_s(e, L"%s", ail);
				else swprintf_s(e, L"%s%s", TT(tx), fx == EF_DEFDOWN ? L"↓" : L"");
				pop(e, blocked ? RGBA8(180, 220, 255) : RGBA8(220, 160, 255), 1, blocked ? MSG_DROP : MSG_ORBIT, 0.06f, 2 + (h.volley % 3));
				{ wchar_t who[40], lg[96]; UnitTitle(du, who, 40); swprintf_s(lg, L"%s  %s", who, e); AddLog(lg, blocked ? RGBA8(180, 220, 255) : RGBA8(220, 160, 255)); }
				if (sfxOnce(blocked ? 512 : 1024)) TacSfxStatus(fx, blocked ? 1 : 0);
			}
		}
	}
	if (TacHasVar(m_b, TAC_VAR_RECOIL) && kind != SK_HEAL && kind != SK_BUFF) {
		int steps[MAX_UNITS];
		int rdx[MAX_UNITS], rdz[MAX_UNITS];
		memset(steps, 0, sizeof(steps));
		int atk = st.attacker;
		int bestDef = -1, bestN = 0, adx = 0, adz = 0;
		for (int k = 0; k < st.nHits; k++) {
			const Strike& h = st.hits[k];
			if (h.volley != volley || !h.hit || h.dmg <= 0) continue;
			int d = h.defender;
			if (d < 0 || d >= m_b.nUnits || d == atk) continue;
			if (steps[d] == 0 && atk >= 0 && atk < m_b.nUnits) {
				rdx[d] = m_b.u[d].x - m_b.u[atk].x;
				rdz[d] = m_b.u[d].z - m_b.u[atk].z;
			}
			steps[d]++;
			if (steps[d] > bestN) {
				bestN = steps[d]; bestDef = d;
				adx = -rdx[d]; adz = -rdz[d];
			}
		}
		for (int d = 0; d < m_b.nUnits; d++) {
			if (steps[d] <= 0) continue;
			Unit& du = m_b.u[d];
			int moved = TacRecoilStep(m_b, d, rdx[d], rdz[d], steps[d]);
			if (moved > 0) {
				V3 p = UnitGroundPos(du);
				du.px = p.x; du.py = p.y; du.pz = p.z;
			}
		}
		if (bestN > 0 && atk >= 0 && atk < m_b.nUnits && bestDef >= 0) {
			Unit& a = m_b.u[atk];
			int moved = TacRecoilStep(m_b, atk, adx, adz, bestN);
			if (moved > 0) {
				V3 p = UnitGroundPos(a);
				a.px = p.x; a.py = p.y; a.pz = p.z;
			}
		}
	}
	if (music) m_bgmTick++;
}

// 弓を装備していれば弦を引く。既定の弩は両手で構えて撃つ。
static int UnitAttackClip(const Unit& u, int variant, int skill)
{
	return AttackClipFor(UnitMotionStyle(u, skill), variant, skill);
}

static int CutClipFor(const Unit& u, int skill, int variant)
{
	if (IsSummonId(skill)) {
		int fx = skill >= 0 ? ((skill * 11) % 12) : 0;
		if (fx == SUM_FX_FIRE || fx == SUM_FX_BOLT || fx == SUM_FX_WIND) return CL_CAST_LONG;
		if (fx == SUM_FX_ICE || fx == SUM_FX_HOLY) return CL_CAST_RAISE;
		if (fx == SUM_FX_DARK || fx == SUM_FX_MIASMA) return CL_TAUNT;
		if (fx == SUM_FX_SPIKE || fx == SUM_FX_WEB) return CL_SPAWN;
		return CL_CAST_SHOOT;
	}
	if (IsCraftId(skill)) {
		if (IsCraftSuper(skill)) return variant ? CL_CAST_LONG : CL_TAUNT;
		int line = (skill - CRAFT_BASE) / CRAFT_PER_LINE;
		if (line == 0 || line == 3) return CL_CAST_RAISE;
		if (line == 1 || line == 4) return CL_INTERACT;
		if (line == 2 || line == 5) return CL_USE;
		return variant ? CL_CAST_SHOOT : CL_CAST_LONG;
	}
	const SkillDef* sd = skill >= 0 ? &SkillInfo(skill) : NULL;
	if (sd && IsFormSkill(skill)) {
		switch (FormOf(skill)) {
		case FM_CIRCLE: return CL_CAST_LONG;
		case FM_PAIR: return CL_CAST_RAISE;
		case FM_CROSS: case FM_WALL: case FM_SQUARE: return CL_2H_SPIN;
		case FM_BACK: case FM_CHAIN: return CL_1H_STAB;
		case FM_TRI: return CL_2H_CHOP;
		case FM_DIA: return CL_1H_CHOP;
		case FM_ECHELON: return CL_1H_SHOOT;
		case FM_PINCER: return CL_2H_CHOP;
		case FM_WING: return CL_2H_SPIN;
		default: return CL_1H_SLICE;
		}
	}
	if (sd && sd->kind != SK_PHYS) return CastClipFor(sd->kind, skill);
	if (u.monster >= 0) {
		int st = UnitMotionStyle(u, skill);
		if (st != AS_SHOOT && st != AS_SHOOT1 && st != AS_CAST) {
			int pat = (u.monster * 3 + variant + (skill >= 0 ? skill : 0)) % 6;
			switch (pat) {
			case 0: return CL_PUNCH;
			case 1: return CL_1H_STAB;
			case 2: return CL_2H_CHOP;
			case 3: return CL_2H_SPIN;
			case 4: return CL_TAUNT;
			default: return CL_1H_SLICE;
			}
		}
	}
	return UnitAttackClip(u, variant, skill);
}

// 0=一撃 1=連打（振りを繋ぐ） 2=詠唱を保ったまま弾だけ続ける（メテオ、雷、矢の雨）
static int SkillActKind(int skill)
{
	if (skill < 0) return 1;
	const SkillDef& sd = SkillInfo(skill);
	if (sd.kind == SK_HEAL || sd.kind == SK_BUFF || sd.kind == SK_PASSIVE) return 0;
	if (sd.kind == SK_MAGIC) return (sd.hits > 1 || sd.area >= 2) ? 2 : 0;
	BOOL rain = (sd.rMin >= 2 && sd.hits > 1) || sd.shape == SH_LINE;
	if (sd.kind == SK_PHYS && rain && sd.hits > 1) return 2;
	if (sd.hits > 1) return 1;
	return 0;
}

static int ComboClip(const Unit& u, int skill, int volley)
{
	int style = UnitMotionStyle(u, skill);
	if (u.monster >= 0 && style != AS_SHOOT && style != AS_SHOOT1 && style != AS_CAST) {
		const int t[4] = { CL_PUNCH, CL_1H_STAB, CL_2H_CHOP, CL_1H_SLICE };
		return t[volley & 3];
	}
	if (style == AS_CHOP2 || style == AS_SPIN) {
		const int t[4] = { CL_2H_CHOP, CL_2H_SPIN, CL_1H_CHOP, CL_2H_CHOP };
		return t[volley & 3];
	}
	if (style == AS_STAB) {
		const int t[3] = { CL_1H_STAB, CL_1H_SLICE, CL_1H_CHOP };
		return t[volley % 3];
	}
	if (style == AS_PUNCH || style == AS_BITE) return (volley & 1) ? CL_PUNCH : CL_1H_STAB;
	const int t[4] = { CL_1H_SLICE, CL_1H_CHOP, CL_1H_STAB, CL_2H_CHOP };
	return t[volley & 3];
}

static BOOL FoeAlreadyDown(const SeqStep* seq, int n, int attacker, int skill, int defender, int volley)
{
	for (int i = 0; i < n; i++) {
		const SeqStep& s = seq[i];
		if (s.attacker != attacker || s.counter || s.skill != skill) continue;
		for (int k = 0; k < s.nHits; k++) {
			const Strike& h = s.hits[k];
			if (h.defender == defender && h.volley < volley && (h.kill || h.overkill)) return TRUE;
		}
	}
	return FALSE;
}

static void KillCutParts(Fix<Particle, 4096>& parts)
{
	for (int i = 0; i < parts.size();) {
		const Particle& p = parts[i];
		if (p.wxHit == 0 && p.p.x * p.p.x + p.p.z * p.p.z < 64.f && p.p.y > -2.f && p.p.y < 10.f) {
			parts[i] = parts.back();
			parts.pop_back();
			continue;
		}
		i++;
	}
}

void Game::UpdateSeq(float dt)
{
	{
		float mul = m_seqCut ? TacCutTime(m_save) : TacPaceTime(m_save);
		if (mul < 0.05f) mul = 0.05f;
		dt /= mul;
	}
	TickFairyGhost(dt);
	if (m_seqCut) {
		m_cutStageT += dt;
		if (m_cutStage == 0) {
			if (m_cutStageT >= .35f) {
				m_cutStage = 1; m_cutStageT = 0;
				m_lunge[m_cutA] = 0;
				if (m_cutD >= 0) m_lunge[m_cutD] = 0;
				{
					int sk0 = (m_seqN > 0) ? m_seq[0].skill : -1;
					int clip = CutClipFor(m_b.u[m_cutA], sk0, sk0 >= 0 ? ((sk0 * 3 + m_cutPat) & 1) : 0);
					if (m_cutKind == 2) clip = CL_RUN;
					Actor& ca = m_act[m_cutA];
					ActorPlay(ca, clip, m_cutKind == 2 ? 1 : 0, .06f);
					ca.skillPose = m_cutKind == 2 ? -1 : sk0;
					float full = ActorClipLen(ca, m_lib, m_r, clip);
					float need = CutIntroLen();
					float wind = full * ActorWindup(ca, m_r, clip);
					ca.animSpeed = m_cutKind == 2 ? 1.15f : Clampf(wind / max(0.25f, need), 0.12f, 1.15f);
				}
				if (m_cutD >= 0 && !PoseKeep(m_act[m_cutD], m_b.u[m_cutD], m_dieT[m_cutD], m_dispHp[m_cutD])) ActorPlay(m_act[m_cutD], CL_IDLE, 1, .15f);
				PoseFormAllies();
				PoseLinkAllies();
				if (m_cutKind == 3) BindSummonCut();
				if (m_seqSkill >= 0) {
					const SkillDef& sd = SkillInfo(m_seqSkill);
					float cr = (ElemColor(sd.element) & 255) / 255.f, cg = ((ElemColor(sd.element) >> 8) & 255) / 255.f, cb = ((ElemColor(sd.element) >> 16) & 255) / 255.f;
					Burst(m_cutPosA + v3(0, .1f, 0), 48, 2.4f, .16f, 1.4f, cr, cg, cb, 2, 1, -2.5f, 0, 1.5f);
					Burst(m_cutPosA + v3(0, .05f, 0), 4, 0, .9f, 1.2f, 1.f, 1.f, 1.f, 1, 1, 0, 0, 0, 1.8f);
					Burst(m_cutPosA + v3(0, 1.1f, 0), 22, 1.6f, .08f, 1.1f, cr, cg, cb, 3, 1, -0.4f, 0.05f, 0.8f);
					if (m_cutD >= 0) Burst(m_cutPosD + v3(0, .6f, 0), 16, 1.2f, .1f, 1.f, cr, cg, cb, 2, 1, 0.2f, 0, 0.7f);
					if (m_cutKind == 3 && IsSummonId(m_seqSkill)) {
						int rk = SummonRank(m_seqSkill - SUMMON_BASE);
						if (rk >= 1) {
							DWORD col = ElemColor(sd.element);
							float cr = (col & 255) / 255.f;
							float cg = ((col >> 8) & 255) / 255.f;
							float cb = ((col >> 16) & 255) / 255.f;
							int n = rk >= 2 ? 36 : 18;
							Burst(m_cutPosA + v3(0, rk >= 2 ? 2.8f : 1.2f, 0), n, rk >= 2 ? 3.4f : 2.2f, rk >= 2 ? 0.2f : 0.12f, 1.3f, cr, cg, cb, 2, 1, rk >= 2 ? -1.8f : -0.8f, 0.2f, 1.8f);
							if (rk >= 2) {
								Burst(m_cutPosA + v3(0, 0.08f, 0), 16, 1.2f, 0.55f, 1.f, 1.f, 0.92f, 0.65f, 1, 1, 0.1f, 0.f, 0.4f);
								m_flashWhite = max(m_flashWhite, 0.45f);
							} else m_flashWhite = max(m_flashWhite, 0.16f);
						}
					}
				}
				{
					// 技名の間は詠唱か技の閃きだけ。振りの音は攻防で振り下ろすときに鳴らす。
					int sk = m_seqSkill;
					int style = UnitMotionStyle(m_b.u[m_cutA], sk);
					const SkillDef* sd = sk >= 0 ? &SkillInfo(sk) : NULL;
					if (sd && sd->kind != SK_PHYS) TacSfxMotion(sk, sd->kind, sd->element, style);
					else if (sk >= 0) TacSfx(TS_CRAFT_SW);
				}
			}
			return;
		}
		if (m_cutStage == 1) {
			float need = CutIntroLen();
			CutDressFx();
			if (m_cutKind == 1 || (m_ult && m_seqSkill >= 0)) {
				const SkillDef& sd = SkillInfo(m_seqSkill);
				if (((int)(m_cutStageT * 8.f) & 1) == 0)
					Burst(m_cutPosA + v3(0, 1.1f, 0), 4, 3.f, .2f, .4f, (ElemColor(sd.element) & 255) / 255.f, ((ElemColor(sd.element) >> 8) & 255) / 255.f, ((ElemColor(sd.element) >> 16) & 255) / 255.f, 3, 1, -1.f, 0, .6f);
			}
			if (m_cutKind == 3 && m_sumOn) SummonArrive(dt);
			if (m_cutStageT >= need) {
				m_cutStage = 2; m_cutStageT = 0; m_seqT = 0; m_seqCur = 0; m_seqImpact = 0;
				m_cutShotMark = 0;
				m_cutRainEnd = 0;
				Shake(m_cutKind == 1 ? .7f : .45f);
				if (m_cutKind == 1) {
					m_flashWhite = IsCraftSuper(m_seqSkill) ? 1.f : .55f;
					PoseLinkAllies();
					if (IsCraftSuper(m_seqSkill))
						Burst(m_cutPosA + v3(0, 1.6f, 0), 18, 1.2f, .16f, .8f, 1.f, .95f, .7f, 2, 1, -.4f, 0, 1.2f);
				}
				Burst(m_cutPosA + v3(0, .05f, 0), m_cutKind == 1 ? 36 : 22, 3.4f, .2f, .9f, 1.f, .92f, .7f, 2, 1, .4f, 0, 1.4f);
				if (m_cutKind == 1) Burst(m_cutPosA + v3(0, .2f, 0), 3, 0, 1.4f, .7f, 1.f, .85f, .4f, 1, 1, 0, 0, 0, 2.2f);
				if (m_cutKind == 2) {
					PoseFormAllies();
					BOOL playerCast = m_cutA >= 0 && m_cutA < m_b.nUnits && m_b.u[m_cutA].team == TEAM_PLAYER;
					const V3* fp = playerCast ? m_cutAllyPos : m_cutFoePos;
					int fn = playerCast ? m_cutAllyN : m_cutFoeN;
					for (int i = 0; i < fn; i++) Burst(fp[i] + v3(0, .08f, 0), 8, 1.6f, .12f, .6f, .5f, .8f, 1.f, 2, 1, .3f, 0, .8f);
				}
				if (m_cutD >= 0) {
					DWORD ec = m_seqSkill >= 0 ? ElemColor(SkillInfo(m_seqSkill).element) : RGBA8(255, 230, 180);
					Burst(m_cutPosD + v3(0, .8f, 0), 14, 2.2f, .12f, .55f, (ec & 255) / 255.f, ((ec >> 8) & 255) / 255.f, ((ec >> 16) & 255) / 255.f, 3, 1, 1.2f, 0, .5f);
				}
			}
			return;
		}
		if (m_cutStage == 3) {
			if (m_cutKind == 3 && m_sumOn) SummonLeave(dt);
			if (m_cutKind == 1) CutDressFx();
			float leave = CutExitSpan();
			if (m_cutStageT >= leave) {
				m_cutStage = 4; m_cutStageT = 0;
				KillCutParts(m_parts);
				m_popups.clear();
				for (auto& p : m_deferPopups) m_popups.push_back(p);
				m_deferPopups.clear();
				for (int i = 0; i < m_b.nUnits; i++) { m_lunge[i] = 0; m_lungeY[i] = 0; }
				for (int i = 0; i < m_b.nUnits; i++) {
					m_act[i].animSpeed = 1.f;
					if (PoseKeep(m_act[i], m_b.u[i], m_dieT[i], m_dispHp[i])) continue;
					ActorPlay(m_act[i], CL_IDLE, 1, .1f);
				}
			}
			return;
		}
		if (m_cutStage == 4) {
			if (m_cutStageT >= .3f) { m_seqCut = FALSE; m_cutKind = 0; m_cutStage = 0; m_sumOn = 0; FinishSeq(); }
			return;
		}
	}
	if (m_seqCut && m_cutStage == 2 && m_cutKind == 3 && m_sumOn) {
		if (!m_sumHit) SummonStrike(dt);
		else SummonLeave(dt);
	}
	// 攻防の再生（マップ・カットイン共通）
	if (m_seqCut && m_cutStage == 2) { CutDressFx(); CutSkillWorld(); }
	if (m_seqCur >= m_seqN) {
		m_seqT += dt;
		float tail = .35f;
		if (m_seqCut && m_cutKind == 1) tail = IsCraftSuper(m_seqSkill) ? 2.4f : 1.35f;
		else if (m_seqCut && m_ult && m_cutKind == 0) tail = 1.1f;
		if (m_seqT >= tail) {
			// 浴びせた瞬間から退場を進めている。他の的のダメージと並行なので、ここで退場を巻き戻さない。
			if (m_seqCut && m_cutKind == 3 && m_sumOn) {
				if (!m_sumHit || m_cutStageT < SummonStrikeNeed()) return;
				m_cutStage = 4; m_cutStageT = 0;
				KillCutParts(m_parts);
				m_popups.clear();
				for (auto& p : m_deferPopups) m_popups.push_back(p);
				m_deferPopups.clear();
				for (int i = 0; i < m_b.nUnits; i++) { m_lunge[i] = 0; m_lungeY[i] = 0; }
				for (int i = 0; i < m_b.nUnits; i++) {
					m_act[i].animSpeed = 1.f;
					if (PoseKeep(m_act[i], m_b.u[i], m_dieT[i], m_dispHp[i])) continue;
					ActorPlay(m_act[i], CL_IDLE, 1, .1f);
				}
				return;
			}
			if (m_seqCut) {
				if (m_fairyGhost && m_fairyGhostT < m_fairyGhostDur) return;
				if (m_fairyScreenT > 0.12f) return;
				m_cutStage = 3; m_cutStageT = 0;
			} else FinishSeq();
		}
		return;
	}
	const SeqStep& st = m_seq[m_seqCur];
	int A = st.attacker;
	int D = st.nHits > 0 ? st.hits[0].defender : st.defender;
	Actor& aa = m_act[A];
	const Unit& au = m_b.u[A];
	const SkillDef* sd = st.skill >= 0 ? &SkillInfo(st.skill) : NULL;
	BOOL cast = sd && sd->kind != SK_PHYS;
	int style = UnitMotionStyle(au, st.skill);
	BOOL ranged = !cast && (style == AS_SHOOT || style == AS_SHOOT1 || (Dist(au.x, au.z, m_b.u[D].x, m_b.u[D].z) > 1 && style != AS_CAST));
	BOOL magicNormal = !sd && style == AS_CAST;
	int minV = 0, maxV = 0;
	BOOL seenV = FALSE;
	for (int k = 0; k < st.nHits; k++) {
		int v = st.hits[k].volley;
		if (!seenV || v < minV) minV = v;
		if (!seenV || v > maxV) maxV = v;
		seenV = TRUE;
	}
	int span = maxV - minV;
	BOOL follow = seenV && minV > 0 && span == 0 && !st.counter;
	int actKind = SkillActKind(st.skill);
	BOOL channel = follow && actKind == 2;
	BOOL flurry = follow && actKind == 1;
	if (m_seqT == 0) {
		int clip = CutClipFor(au, st.skill, sd ? ((st.skill + m_cutPat) & 1) : (m_seqCur & 1));
		if (flurry) clip = ComboClip(au, st.skill, minV);
		if (sd && IsFormSkill(st.skill)) {
			if (FormOf(st.skill) == FM_CIRCLE) clip = CL_CAST_LONG;
			else if (FormOf(st.skill) == FM_PAIR) clip = CL_CAST_RAISE;
			int mem[8];
			int ax = au.x, az = au.z;
			if (D != A) { ax = m_b.u[D].x; az = m_b.u[D].z; }
			int nm = FormMembers(m_b, A, st.skill, ax, az, mem, 8);
			int allyClip = CL_1H_SLICE;
			switch (FormOf(st.skill)) {
			case FM_CROSS: case FM_WALL: case FM_SQUARE: allyClip = CL_2H_SPIN; break;
			case FM_BACK: case FM_CHAIN: allyClip = CL_1H_STAB; break;
			case FM_TRI: allyClip = CL_2H_CHOP; break;
			case FM_DIA: allyClip = CL_1H_CHOP; break;
			case FM_ECHELON: allyClip = CL_1H_SHOOT; break;
			case FM_PINCER: allyClip = CL_2H_CHOP; break;
			case FM_WING: allyClip = CL_2H_SPIN; break;
			case FM_CIRCLE: allyClip = CL_CAST_LONG; break;
			case FM_PAIR: allyClip = CL_CAST_RAISE; break;
			default: break;
			}
			for (int i = 0; i < nm; i++) {
				if (mem[i] == A || PoseKeep(m_act[mem[i]], m_b.u[mem[i]], m_dieT[mem[i]], m_dispHp[mem[i]])) continue;
				Actor& ma = m_act[mem[i]];
				BOOL posed = m_seqCut && m_cutStage == 2 && ma.clip == allyClip && ma.t > 0.05f;
				if (posed) ma.t = ActorClipLen(ma, m_lib, m_r, allyClip) * ActorWindup(ma, m_r, allyClip);
				else ActorPlay(ma, allyClip, 0, .1f);
				ma.animSpeed = 1.05f;
				ma.skillPose = st.skill;
				m_b.u[mem[i]].flash = 1.f;
			}
		}
		BOOL held = m_seqCut && m_cutStage == 2 && aa.clip == clip && aa.t > 0.05f && !follow && !channel;
		if (channel) {
			if (aa.t < 0.05f && !PoseGround(aa, au, m_dieT[A], m_dispHp[A])) ActorPlay(aa, clip, 0, .08f);
		} else if (!held && !PoseGround(aa, au, m_dieT[A], m_dispHp[A])) ActorPlay(aa, clip, 0, flurry ? .05f : (follow ? .04f : .08f));
		aa.skillPose = st.skill;
		aa.animSpeed = channel ? 0.16f : (flurry ? 1.28f : (cast ? 1.0f : 1.05f));
		m_stepL = ActorClipLen(aa, m_lib, m_r, channel ? aa.clip : clip) / max(0.05f, aa.animSpeed);
		m_stepTi = m_stepL * (cast || magicNormal ? .5f : .42f);
		if (channel) { m_stepL = 0.5f; m_stepTi = 0.22f; }
		if (ranged || cast || magicNormal) {
			m_proj.active = 1;
			m_proj.t = 0;
			m_proj.launch = m_stepTi * .75f;
			m_proj.dur = .28f;
			m_proj.el = sd ? sd->element : (magicNormal ? EL_HOLY : EL_NONE);
			m_proj.kind = sd ? sd->kind : (magicNormal ? SK_MAGIC : SK_PHYS);
			m_proj.arrow = !cast && !magicNormal;
			m_proj.skill = st.skill;
			m_proj.style = m_proj.arrow ? 1 : 0;
			if (m_proj.arrow && style == AS_SHOOT1) {
				int wl = au.monster >= 0 ? MonsterInfo(au.monster).weaponLook : 0;
				m_proj.style = (wl == 3) ? 6 : 5;
			}
			if (!m_proj.arrow) {
				int el = m_proj.el;
				if (el == EL_THUNDER || st.skill == SKL_THUNDER || st.skill == SKL_SMITE) m_proj.style = 2;
				else if (st.skill == SKL_METEOR || st.skill == SKL_APOC || st.skill == SKL_STORM || el == EL_EARTH) m_proj.style = 3;
				else if (el == EL_FIRE) m_proj.style = 4;
				else if (el == EL_ICE) m_proj.style = 3;
				else if (el == EL_WIND) m_proj.style = 1;
				else if (el == EL_HOLY) m_proj.style = 2;
				else if (el == EL_DARK || el == EL_POISON) m_proj.style = 4;
			}
			if (st.skill == SKL_ARROWRAIN || st.skill == SKL_SHOWER || st.skill == SKL_SHINE || st.skill == SKL_DAGGERRAIN) {
				m_proj.arrow = 0;
				m_proj.style = 3;
			}
			if (m_proj.style == 2) m_proj.dur = .22f;
			else if (m_proj.style == 3) m_proj.dur = .42f;
			m_proj.self = (D == A) || (sd && sd->rMax == 0);
			m_stepTi = m_proj.launch + (m_proj.self ? .15f : m_proj.dur);
		} else m_proj.active = 0;
		m_seqImpact = 0;
		if (cast && !channel) {
			DWORD c = ElemColor(sd->element);
			Burst(ActorPos(A) + v3(0, .05f, 0), 1, 0, .5f, .9f, (c & 255) / 255.f, ((c >> 8) & 255) / 255.f, ((c >> 16) & 255) / 255.f, 1, 1, 0, 0, 0, 1.3f);
		}
		if (channel) {
			int holdClip = aa.clip;
			float len = ActorClipLen(aa, m_lib, m_r, holdClip);
			float wind = ActorWindup(aa, m_r, holdClip);
			aa.t = len * max(0.78f, wind);
			aa.animSpeed = 0.16f;
			m_seqT = 0.02f;
			if (m_proj.active) {
				m_proj.t = 0;
				m_proj.launch = 0.03f;
				m_proj.dur = (m_proj.style == 3) ? 0.4f : 0.2f;
				m_stepTi = m_proj.launch + (m_proj.self ? 0.1f : m_proj.dur);
			}
		} else if (held || follow) {
			float wind = ActorWindup(aa, m_r, clip) * (flurry ? 0.72f : (follow ? 0.55f : 1.f));
			aa.t = ActorClipLen(aa, m_lib, m_r, clip) * wind;
			m_seqT = aa.t / max(0.05f, aa.animSpeed);
			if (follow && m_proj.active) m_proj.t = m_seqT;
		}
		if (!channel && !(held && cast && m_seqCur == 0)) {
			if (!cast && IsCraftId(st.skill)) TacSfxMotion(-1, SK_PHYS, EL_NONE, style);
			else TacSfxMotion(st.skill, sd ? sd->kind : SK_PHYS, sd ? sd->element : EL_NONE, style);
		}
		if (st.counter == 2) {
			m_proj.active = 0;
			if (!PoseGround(aa, au, m_dieT[A], m_dispHp[A])) ActorPlay(aa, CL_CAST_RAISE, 0, 0.08f);
			EnsureFairyGhost();
			m_fairyGhost = 1;
			m_fairyGhostT = 0;
			m_fairyGhostDur = 3.35f;
			V3 foe = ActorPos(D) + v3(0, m_act[D].height * 0.55f, 0);
			m_fairyGhostThru = foe;
			if (m_seqCut) {
				m_fairyGhostFrom = foe + v3(-8.2f, 2.35f, -18.f);
				m_fairyGhostPast = foe + v3(7.4f, 2.8f, 12.f);
			} else {
				float camYaw = m_camYaw;
				V3 look = v3(sinf(camYaw), 0.f, cosf(camYaw));
				float ll = Len(look);
				if (ll < 0.01f) look = v3(0.f, 0.f, 1.f);
				else look = look * (1.f / ll);
				V3 side = v3(-look.z, 0.f, look.x);
				m_fairyGhostFrom = foe - look * 2.4f + side * 16.f + v3(0, 2.15f, 0);
				m_fairyGhostPast = foe + look * 14.f + v3(0, 2.7f, 0);
			}
			m_stepTi = m_fairyGhostDur * 0.66f;
			m_stepL = m_fairyGhostDur;
			m_fairyFxT = 0.55f;
			m_fairyPosA = ActorPos(A);
			m_fairyPosD = foe;
			m_fairyScreenT = m_fairyScreenMax = 0.45f;
			TacSfx(TS_LEARN);
			Burst(m_fairyGhostFrom, 10, 1.6f, .08f, .55f, .85f, .55f, .95f, 8, 1, -0.4f, 2.f, .25f);
		}
		if (m_seqCut && m_cutStage == 2 && m_cutKind == 0 && st.counter == 0 && m_seqCur == 0 && !follow) {
			float hold = CutShotHold();
			if (hold > m_stepTi) m_stepTi = hold;
		}
	}
	m_seqT += dt;
	if (st.counter == 2 && m_fairyGhost) {
		m_fairyPosA = ActorPos(A);
		m_fairyPosD = m_fairyGhostThru;
		float fu = Clampf(m_fairyGhostT / max(0.05f, m_fairyGhostDur), 0.f, 1.f);
		if (fu < 0.92f) {
			V3 fp, fv;
			FairySample(fu, m_seqCut ? 1 : 0, m_fairyGhostFrom, m_fairyGhostThru, m_fairyGhostPast, fp, fv);
			Burst(fp + v3(0, -0.15f, 0), 1, 0.55f, .05f, .22f, .72f, .48f, .92f, 8, 1, -.12f, 1.6f, .12f, .03f);
		}
	}
	// 召喚は息や一撃が乗るまで着弾しない。浴びせた瞬間にダメージを出す。
	if (m_seqCut && m_cutKind == 3 && m_sumOn && m_cutStage == 2 && m_stepTi > 0.05f) {
		if (!m_sumHit) {
			float holdAt = m_stepTi - 0.04f;
			if (holdAt < 0.02f) holdAt = 0.02f;
			if (m_seqT > holdAt) m_seqT = holdAt;
		} else if (m_seqCur == 0 && m_seqImpact == 0 && m_seqT < m_stepTi) {
			m_seqT = m_stepTi;
		}
	}
	BOOL melee = !ranged && !cast && !magicNormal;
	float maxL = .32f;
	if (m_seqCut && m_cutStage == 2) {
		int sa = 0, ia = 0, sdf = 0, idf = 0;
		maxL = 0.f;
		if (A != D && CutFind(A, &sa, &ia) && CutFind(D, &sdf, &idf) && sa != sdf)
			maxL = Clampf(fabsf(CutStand(sa, ia).x - CutStand(sdf, idf).x) - .8f, 0.f, 4.f);
	}
	if (melee && A != D) {
		float u0 = m_stepTi * .35f, u1 = m_stepTi;
		float l = 0;
		if (m_seqT < u0) l = 0;
		else if (m_seqT < u1) l = Smooth01((m_seqT - u0) / max(.01f, u1 - u0));
		else l = 1.f - Smooth01((m_seqT - u1 - .15f) / .35f);
		m_lunge[A] = maxL * Clampf(l, 0, 1);
		BOOL jumpSkill = (style == AS_CHOP2 || style == AS_SPIN || st.skill == SKL_COLOSSMASH || st.skill == SKL_GRANDSLASH || st.skill == SKL_WHIRL || st.skill == SKL_CLEAVE);
		m_lungeY[A] = (jumpSkill && l > 0.01f) ? sinf(Clampf(l, 0.f, 1.f) * PI) * 0.36f : 0.f;
		if (st.counter == 2) { m_lunge[A] = 0; m_lungeY[A] = 0; }
		if (m_cutKind == 2 && m_seqCut && m_cutStage == 2) {
			for (int i = 0; i < m_cutAllyN; i++) {
				int id = m_cutAlly[i];
				if (id != A && !PoseKeep(m_act[id], m_b.u[id], m_dieT[id], m_dispHp[id])) m_lunge[id] = m_lunge[A] * .8f;
				else if (id != A) m_lunge[id] = 0;
			}
		} else if (m_seqCut && m_cutStage == 2 && A == m_cutA) {
			BOOL playerCast = (m_cutA >= 0 && m_cutA < m_b.nUnits && m_b.u[m_cutA].team == TEAM_PLAYER);
			for (int i = 0; i < m_cutAllyN; i++) {
				int id = m_cutAlly[i];
				if (id == A) continue;
				BOOL join = playerCast;
				if (!join) {
					for (int k = 0; k < m_strkN; k++) if (m_strk[k].attacker == id && m_strk[k].counter == 0) { join = TRUE; break; }
				}
				if (join && !PoseKeep(m_act[id], m_b.u[id], m_dieT[id], m_dispHp[id])) m_lunge[id] = m_lunge[A] * .8f;
				else m_lunge[id] = 0;
			}
		} else if (m_seqCut && m_cutStage == 2) {
			for (int i = 0; i < m_cutAllyN; i++) if (m_cutAlly[i] != A) m_lunge[m_cutAlly[i]] = 0;
		}
	}
	if (m_proj.active) {
		m_proj.t += dt;
		if (m_proj.t >= m_proj.launch && !m_proj.self) {
			float u = Clampf((m_proj.t - m_proj.launch) / m_proj.dur, 0, 1);
			V3 a = ActorPos(A) + v3(0, m_act[A].height * .6f, 0);
			V3 b = ActorPos(D) + v3(0, m_act[D].height * .5f, 0);
			V3 p;
			if (m_proj.style == 2) p = Lerp(b + v3(0, 6.f, 0), b, u);
			else if (m_proj.style == 3) {
				float ox = sinf(m_proj.skill * 1.7f + m_seqCur * 2.3f) * .85f;
				float oz = cosf(m_proj.skill * 1.3f + m_seqCur * 1.9f) * .85f;
				p = Lerp(b + v3(ox, 6.2f, oz), b, u * u);
			}
			else {
				p = Lerp(a, b, u);
				p.y += sinf(u * PI) * (m_proj.style == 5 ? 1.15f : (m_proj.style == 4 ? .7f : (m_proj.style == 6 ? .2f : (m_proj.arrow ? .25f : .35f))));
			}
			if (u < 1.f) {
				DWORD c = m_proj.arrow ? RGBA8(255, 250, 230) : ElemColor(m_proj.el);
				float r = (c & 255) / 255.f, g = ((c >> 8) & 255) / 255.f, bb = ((c >> 16) & 255) / 255.f;
				Particle q = {};
				q.p = p; q.a = 1; q.add = 1; q.r = r; q.g = g; q.b = bb;
				if (m_proj.style == 2) {
					q.v = v3(m_rng.F(-.4f, .4f), -8.f, m_rng.F(-.4f, .4f));
					q.life = q.max = .12f; q.size = .2f; q.size1 = .06f; q.shape = 6; q.stretch = .03f;
					if (m_proj.el == EL_THUNDER || m_proj.skill == SKL_THUNDER || m_proj.skill == SKL_SMITE) { q.r = .8f; q.g = .9f; q.b = 1.f; }
				} else if (m_proj.style == 4) {
					q.v = v3(0, 1.2f, 0);
					q.life = q.max = .28f; q.size = .22f; q.size1 = .05f; q.shape = 5; q.grav = -0.3f;
				} else if (m_proj.style == 3) {
					BOOL skyArrow = (m_proj.skill == SKL_ARROWRAIN || m_proj.skill == SKL_SHOWER || m_proj.skill == SKL_SHINE || m_proj.skill == SKL_DAGGERRAIN);
					BOOL rock = !skyArrow && (m_proj.skill == SKL_METEOR || m_proj.skill == SKL_APOC || m_proj.skill == SKL_STORM || m_proj.skill == SKL_GRAVITY || m_proj.el == EL_EARTH);
					q.v = v3(0, rock ? -3.5f : -2.f, 0);
					q.life = q.max = rock ? .28f : .16f;
					q.size = rock ? .62f : (skyArrow ? .08f : .18f); q.size1 = rock ? .22f : .04f;
					q.shape = rock ? 0 : (skyArrow ? 3 : ((m_proj.el == EL_ICE) ? 7 : 5));
					q.add = rock ? 0 : 1;
					if (rock) { q.r = .42f; q.g = .28f; q.b = .18f; }
					if (skyArrow) { q.r = .9f; q.g = .86f; q.b = .62f; q.stretch = .05f; }
				} else if (m_proj.style == 6) {
					q.v = Norm(b - a) * 16.f; q.life = q.max = .08f; q.size = .08f; q.size1 = .05f; q.shape = 3; q.stretch = .05f;
					q.r = .62f; q.g = .38f; q.b = .16f;
				} else if (m_proj.style == 5) {
					q.v = v3(0, 2.2f, 0); q.life = q.max = .22f; q.size = .18f; q.size1 = .1f; q.shape = 0; q.grav = 3.f;
					q.r = .55f; q.g = .48f; q.b = .36f;
				} else if (m_proj.arrow || m_proj.style == 1) {
					q.v = Norm(b - a) * 14.f; q.life = q.max = .07f; q.size = .05f; q.size1 = .04f; q.shape = 3; q.stretch = .02f;
				} else {
					q.v = v3(0, .4f, 0); q.life = q.max = .16f; q.size = .16f; q.size1 = .05f; q.shape = 0;
				}
				m_parts.push_back(q);
				// 多層トレイル（螺旋スパーク・風・岩破片）
				if (m_parts.size() < 3800) {
					float sw = m_time * 18.f;
					Particle tq = q;
					tq.p = p + v3(cosf(sw) * 0.14f, sinf(sw) * 0.14f, sinf(sw * 0.7f) * 0.14f);
					tq.v = v3(m_rng.F(-0.6f, 0.6f), m_rng.F(-0.2f, 0.8f), m_rng.F(-0.6f, 0.6f));
					tq.size = q.size * 0.55f; tq.size1 = 0.02f; tq.life = tq.max = 0.20f;
					tq.shape = 2; tq.add = 1;
					m_parts.push_back(tq);
					if (m_proj.style == 3 && (m_proj.skill == SKL_METEOR || m_proj.skill == SKL_APOC || m_proj.el == EL_EARTH) && m_rng.Range(0, 3) == 0) {
						V3 mp = (m_seqCut && m_cutStage >= 1 && m_cutStage <= 3) ? MXformPt(MInverse(CutSceneXform()), p) : p;
						SpawnDebris(mp, v3(m_rng.F(-1.f, 1.f), -3.f, m_rng.F(-1.f, 1.f)), 0, 1, 0.07f, RGBA8(130, 112, 95));
					}
				}
			}
		}
	}
	const float kGap = 0.42f;
	if (m_seqT >= m_stepTi) {
		int due = min(span, (int)((m_seqT - m_stepTi) / kGap));
		int budget = span + 1;
		if (budget < 1) budget = 1;
		if (budget > 128) budget = 128;
		while (m_seqImpact <= due && budget-- > 0) {
			int v = minV + m_seqImpact;
			BOOL stop = TRUE, any = FALSE;
			int nHits = st.nHits;
			if (nHits < 0) nHits = 0;
			if (nHits > MAX_UNITS) nHits = MAX_UNITS;
			for (int k = 0; k < nHits; k++) {
				if (st.hits[k].volley != v) continue;
				any = TRUE;
				if (!FoeAlreadyDown(m_seq, m_seqN, A, st.skill, st.hits[k].defender, v)) stop = FALSE;
			}
			if (any && stop) break;
			if (any) SeqImpact(st, v);
			m_seqImpact++;
		}
	}
	BOOL kill = FALSE;
	int nKill = st.nHits;
	if (nKill < 0) nKill = 0;
	if (nKill > MAX_UNITS) nKill = MAX_UNITS;
	for (int k = 0; k < nKill; k++) if (st.hits[k].kill) kill = TRUE;
	float endT = channel
		? (m_stepTi + 0.18f + (kill ? .4f : 0.f))
		: follow
		? (m_stepTi + 0.34f + (kill ? .55f : 0.f))
		: (max(m_stepL * .9f, m_stepTi + .5f + span * kGap) + (kill ? .55f : .1f));
	if (st.counter == 2) endT = max(endT, max(m_stepTi + 1.85f, m_fairyGhostDur));
	if (m_seqT >= endT) {
		aa.animSpeed = 1.f;
		BOOL chain = FALSE;
		if (m_seqCur + 1 < m_seqN) {
			const SeqStep& nx = m_seq[m_seqCur + 1];
			chain = nx.attacker == A && nx.skill == st.skill && !nx.counter && nx.nHits > 0 && nx.hits[0].volley > 0;
		}
		if (!chain && !PoseKeep(aa, m_b.u[A], m_dieT[A], m_dispHp[A])) ActorPlay(aa, CL_IDLE, 1, .15f);
		m_lunge[A] = 0; m_lungeY[A] = 0;
		BOOL ended = FALSE;
		for (int k = 0; k < st.nHits; k++) if (st.hits[k].kill || st.hits[k].overkill) ended = TRUE;
		if (ended) {
			while (m_seqCur + 1 < m_seqN) {
				const SeqStep& nx = m_seq[m_seqCur + 1];
				BOOL extra = nx.attacker == A && nx.skill == st.skill && !nx.counter && nx.nHits > 0 && nx.hits[0].volley > 0;
				if (!extra) break;
				BOOL keep = FALSE;
				for (int k = 0; k < nx.nHits; k++)
					if (!FoeAlreadyDown(m_seq, m_seqN, A, st.skill, nx.hits[k].defender, nx.hits[k].volley)) keep = TRUE;
				if (keep) break;
				m_seqCur++;
			}
		}
		m_seqCur++;
		m_seqT = 0;
		m_seqImpact = 0;
		m_proj.active = 0;
		if (m_seqCur >= m_seqN) m_seqT = 0;
	}
}

static int PlayerCoop(const Battle& b, const Strike* s, int n, int defender)
{
	int who[8], nw = 0;
	for (int k = 0; k < n; k++) {
		if (s[k].defender != defender || !s[k].hit) continue;
		int a = s[k].attacker;
		if (a < 0 || a >= b.nUnits || b.u[a].team != TEAM_PLAYER) continue;
		BOOL have = FALSE;
		for (int i = 0; i < nw; i++) if (who[i] == a) have = TRUE;
		if (!have && nw < 8) who[nw++] = a;
	}
	return nw;
}

void Game::GrantFoeLoot(int ui, int coop)
{
	if (ui < 0 || ui >= m_b.nUnits) return;
	Unit& u = m_b.u[ui];
	if (u.team != TEAM_ENEMY) return;
	FoeNoteKill(u.monster);
	int pay = 5 + u.ch.lv / 2 + (u.boss ? 28 : 0);
	m_save.gold += pay;
	wchar_t coin[32];
	swprintf_s(coin, L"+%s G", TacNum(pay));
	AddPopup(v3(u.px, u.py + .8f, u.pz), coin, RGBA8(255, 220, 90), 0, MSG_RISE, 0, 3.6f);
	AddLog(coin, RGBA8(255, 220, 90));
	int rolls = m_rng.Chance(coop >= 2 ? 80 : 40) ? 2 : 1;
	int chance = u.boss ? 70 : 28;
	if (coop >= 2) chance += 34;
	if (chance > 92) chance = 92;
	for (int r = 0; r < rolls; r++) {
		if (!m_rng.Chance(chance)) continue;
		int beforeN = m_save.gearN;
		int gid = GearTryDrop(m_save, u.ch.lv, u.monster, m_rng);
		if (!m_demo && m_save.gearN >= GEAR_STASH && (gid > 0 || beforeN >= GEAR_STASH)) m_stashFull = 1;
		if (gid > 0) {
			AddPopup(v3(u.px, u.py + 1.3f + r * .35f, u.pz), GearName(gid), RGBA8(180, 255, 190), 1, MSG_RISE, .12f * r, 3.6f);
			AddLog(GearName(gid), RGBA8(180, 255, 190));
		}
	}
	int goods = (m_rng.Chance(u.boss ? 78 : (coop >= 2 ? 62 : 40)) ? 1 : 0) + ((coop >= 2 && m_rng.Chance(50)) ? 1 : 0);
	for (int g = 0; g < goods; g++) {
		wchar_t cn[96];
		if (!DropConsumable(m_save, u.monster, m_rng, cn, 96)) continue;
		AddPopup(v3(u.px, u.py + 1.55f + g * .32f, u.pz), cn, RGBA8(255, 210, 140), 1, MSG_RISE, .15f, 3.6f);
		AddLog(cn, RGBA8(255, 210, 140));
	}
	if (m_rng.Chance(coop >= 2 ? 45 : 22)) {
		int it = m_rng.Chance(50) ? IT_ORE : IT_HERB;
		int cashed = GainItemN(m_save, it, 1);
		wchar_t shown[64];
		if (cashed > 0) swprintf_s(shown, L"+%sG", TacNum(cashed));
		else wcsncpy_s(shown, TT(it == IT_ORE ? TX_IT_ORE : TX_IT_HERB), _TRUNCATE);
		AddPopup(v3(u.px, u.py + 1.9f, u.pz), shown, RGBA8(180, 220, 160), 1, MSG_RISE, .2f, 3.6f);
		AddLog(shown, RGBA8(180, 220, 160));
	}
	int trophyN = (u.boss || coop >= 2 || m_rng.Chance(45)) ? 2 : 1;
	for (int di = 0; di < trophyN; di++) {
		wchar_t part[80];
		int sold = 0;
		if (!DropTrophy(u.monster, u.boss, m_rng, part, 80, &sold)) continue;
		wchar_t line[96];
		if (sold > 0) swprintf_s(line, L"%s +%sG", part, TacNum(sold));
		else swprintf_s(line, L"%s", part);
		AddPopup(v3(u.px, u.py + 2.2f + di * .35f, u.pz), line, RGBA8(255, 186, 96), 1, MSG_RISE, .1f * di, 3.6f);
		AddLog(line, RGBA8(255, 186, 96));
	}
	wchar_t loot[80];
	if (DropCraftLoot(m_save, u.monster, u.boss, m_battleStage, m_rng, loot, 80)) {
		AddPopup(v3(u.px, u.py + 2.9f, u.pz), loot, RGBA8(190, 170, 255), 1, MSG_RISE, .2f, 3.6f);
		AddLog(loot, RGBA8(190, 170, 255));
	}
	int extraRolls = u.boss ? 2 : 1;
	for (int ex = 0; ex < extraRolls; ex++) {
		int chance = u.boss ? (ex == 0 ? 80 : 45) : 28;
		if (!m_rng.Chance(chance)) continue;
		wchar_t extra[96];
		if (!DropExtraLoot(m_save, m_battleStage, u.boss, m_rng, extra, 96)) continue;
		AddPopup(v3(u.px, u.py + 3.25f + ex * .32f, u.pz), extra, RGBA8(255, 196, 140), 1, MSG_RISE, .18f + ex * .08f, 3.6f);
		AddLog(extra, RGBA8(255, 196, 140));
	}
}

void Game::FinishSeq()
{
	m_sumOn = 0;
	int lootSfx = 0;
	for (int i = 0; i < m_b.nUnits; i++) {
		Unit& u = m_b.u[i];
		if (UnitInFight(u) && (m_dieT[i] >= 0.f || m_act[i].clip == CL_DEATH)) {
			m_dieT[i] = -1;
			u.dissolve = 0;
			if (m_act[i].clip != CL_SPAWN) ActorPlay(m_act[i], CL_SPAWN, 0, .35f);
		}
		if (u.alive && u.hp <= 0) {
			u.alive = 0;
			u.killed = 1;
			if (m_dieT[i] < 0) { m_dieT[i] = 0; ActorPlay(m_act[i], CL_DEATH, 0, .1f); }
			if (u.team == TEAM_ENEMY && u.boss) {
				int otherBoss = 0;
				for (int j = 0; j < m_b.nUnits; j++) {
					if (j == i) continue;
					const Unit& o = m_b.u[j];
					if (o.alive && o.hp > 0 && o.team == TEAM_ENEMY && o.boss) otherBoss = 1;
				}
				if (!otherBoss) m_bossDown = 1;
			}
			if (u.team == TEAM_ENEMY) {
				lootSfx = 1;
				GrantFoeLoot(i, PlayerCoop(m_b, m_strk, m_strkN, i));
			}
			for (int k = 0; k < m_strkN; k++) {
				if (m_strk[k].defender == i && m_strk[k].kill) {
					Unit& killer = m_b.u[m_strk[k].attacker];
					if (killer.team == TEAM_PLAYER) killer.ch.kills++;
				}
			}
			wchar_t nm[64], s[96];
			UnitTitle(u, nm, 64);
			swprintf_s(s, L"%s  %s", nm, TT(u.team == TEAM_PLAYER ? TX_RS_KO : TX_BT_DEFEATED));
			AddBanner(s, NULL, u.team == TEAM_PLAYER ? RGBA8(255, 150, 140) : RGBA8(255, 226, 150), 2, 1.6f, u.team == TEAM_PLAYER ? MSG_DROP : MSG_BLUR);
		}
		m_dispHp[i] = (float)u.hp;
	}
	if (lootSfx) TacSfx(TS_GET);
	m_b.RebuildOcc();
	AwardExp();
	// デモは経験値のカードも転職の確認も出さない。数値は既に入っているので、手番だけ閉じる。
	if (m_demo) { m_lvqN = 0; m_lvqCur = 0; m_promoAsk = 0; FinishUnitTurn(1); }
	else if (m_lvqN > 0) { m_phase = PH_LEVELUP; m_lvqCur = 0; m_lvT = 0; m_navMode = TRUE; m_focusId = ID_BT_LVOK; }
	else FinishUnitTurn(1);
}

void Game::AwardExp()
{
	m_lvqN = 0;
	m_promoAsk = 0;
	long long gain[MAX_UNITS] = {};
	int coopHit[MAX_UNITS] = {};
	unsigned char luckyHit[MAX_UNITS] = {};
	unsigned char humanHit[MAX_UNITS] = {};
	long long linkPool = 0;
	int linkOn = 0;
	unsigned char anyLucky = 0;
	unsigned char anyHuman = 0;
	int anyCoop = 0;
	int aoeN[MAX_UNITS] = {};
	unsigned char aoeSeen[MAX_PARTY][(MAX_UNITS + 7) / 8] = {};
	int aoeMap[MAX_UNITS];
	int aoePn = 0;
	for (int i = 0; i < MAX_UNITS; i++) aoeMap[i] = -1;
	int topLv = 1;
	for (int i = 0; i < m_b.nUnits; i++) {
		if (m_b.u[i].team == TEAM_PLAYER && m_b.u[i].ch.lv > topLv)
			topLv = m_b.u[i].ch.lv;
	}
	for (int k = 0; k < m_strkN; k++) {
		const Strike& s = m_strk[k];
		const Unit& a = m_b.u[s.attacker];
		if (a.team != TEAM_PLAYER) continue;
		if (s.attacker >= 0 && s.attacker < MAX_UNITS && s.defender >= 0 && s.defender < MAX_UNITS) {
			int pi = aoeMap[s.attacker];
			if (pi < 0 && aoePn < MAX_PARTY) {
				pi = aoePn++;
				aoeMap[s.attacker] = pi;
			}
			if (pi >= 0) {
				int b = s.defender >> 3;
				unsigned char m = (unsigned char)(1u << (s.defender & 7));
				if (!(aoeSeen[pi][b] & m)) {
					aoeSeen[pi][b] |= m;
					aoeN[s.attacker]++;
				}
			}
		}
		const Unit& d = m_b.u[s.defender];
		long long e;
		if (s.skill >= 0 && SkillInfo(s.skill).kind == SK_HEAL) {
			int healed = -s.dmg;
			e = ExpForHeal(a, d, healed, m_battleStage);
		} else if (s.skill >= 0 && SkillInfo(s.skill).kind == SK_BUFF) e = ExpForSupport(m_battleStage);
		else if (!s.hit) e = 1;
		else {
			e = ExpForAction(a, d, s.dmg, m_battleStage);
			if (s.overkill && e > 1) e *= 2;
			e /= 2;
			if (e < 1) e = 1;
			// ☆ラッキーはここで明示的に3倍（表示の「☆×3」と一致させる）。人型は5倍。
			if (UnitIsLucky(d)) {
				e *= 3;
				luckyHit[s.attacker] = 1;
			} else if (UnitIsHumanFoe(d) && !d.boss) {
				e *= 5;
				humanHit[s.attacker] = 1;
			}
		}
		if (s.hit && e > 1 && d.team == TEAM_ENEMY) {
			int coop = PlayerCoop(m_b, m_strk, m_strkN, s.defender);
			if (coop >= 2) {
				// 2人で約1.14倍、8人で2倍。人数がそれ以上でも2倍で止める。
				int extraPct = (coop - 1) * 100 / 7;
				if (extraPct > 100) extraPct = 100;
				if (extraPct < 1) extraPct = 1;
				long long extra = e * (long long)extraPct / 100;
				if (extra < 1) extra = 1;
				e += extra;
				coopHit[s.attacker] = 1;
			}
		}
		int share = 0;
		if (!s.counter || s.counter == 2) {
			if (s.skill < 0 || s.counter == 2) share = 1;
			else {
				int kind = SkillInfo(s.skill).kind;
				if (kind != SK_HEAL && kind != SK_BUFF && kind != SK_PASSIVE) share = 1;
			}
		}
		if (share) {
			linkPool += e;
			linkOn = 1;
			if (luckyHit[s.attacker]) anyLucky = 1;
			if (humanHit[s.attacker]) anyHuman = 1;
			if (coopHit[s.attacker]) anyCoop = 1;
		} else gain[s.attacker] += e;
	}
	if (linkOn && linkPool > 0) {
		int who[MAX_PARTY];
		int nShare = 0;
		auto takeShare = [&](int i) {
			if (i < 0 || i >= m_b.nUnits || nShare >= MAX_PARTY) return;
			for (int k = 0; k < nShare; k++) if (who[k] == i) return;
			const Unit& u = m_b.u[i];
			if (u.team != TEAM_PLAYER || !u.alive || u.hp <= 0) return;
			if (u.sleep > 0 || u.stun > 0) return;
			who[nShare++] = i;
		};
		int actor = m_cutA;
		if (actor < 0) {
			for (int k = 0; k < m_strkN; k++) {
				if (m_strk[k].counter) continue;
				if (m_strk[k].attacker >= 0 && m_b.u[m_strk[k].attacker].team == TEAM_PLAYER) { actor = m_strk[k].attacker; break; }
			}
		}
		takeShare(actor);
		if (actor >= 0 && actor < m_b.nUnits) {
			BYTE link[MAX_UNITS];
			int layer = m_b.u[actor].deck;
			if (m_cutD >= 0 && m_cutD < m_b.nUnits) layer = m_b.u[m_cutD].deck;
			MarkJoiners(m_b, actor, m_seqSkill, m_cutAimX, m_cutAimZ, layer, link);
			for (int i = 0; i < m_b.nUnits; i++) if (link[i]) takeShare(i);
		}
		// 1人ならそのまま。2人以上は人数倍して 1.05 を掛け、人数で割る。2人なら 100*2*1.05/2 = 105。
		long long each = linkPool;
		if (nShare >= 2) {
			each = linkPool * (long long)nShare * 105 / 100 / nShare;
			if (each < 1) each = 1;
		}
		for (int k = 0; k < nShare; k++) {
			int i = who[k];
			gain[i] += each;
			if (anyLucky) luckyHit[i] = 1;
			if (anyHuman) humanHit[i] = 1;
			if (anyCoop) coopHit[i] = 1;
		}
	}
	for (int i = 0; i < m_b.nUnits; i++) {
		Unit& u = m_b.u[i];
		if (u.team != TEAM_PLAYER || !gain[i]) continue;
		long long g = linkOn ? gain[i] : ExpShareAoe(gain[i], aoeN[i]);
		if (UnitHasPas(u, PAS_EXP2)) g = g * (100 + 40 * (PasMag(u, PAS_EXP2) < 100 ? 100 : PasMag(u, PAS_EXP2)) / 100) / 100;
		else if (UnitHasPas(u, PAS_EXP)) g = g * (100 + 20 * (PasMag(u, PAS_EXP) < 100 ? 100 : PasMag(u, PAS_EXP)) / 100) / 100;
		if (g < 1) g = 1;
		/* 出撃中の最高レベルはそのまま。低いほど多く、10差で2倍、30差以上は4倍。 */
		{
			int gap = topLv - u.ch.lv;
			if (gap > 0) {
				int pct = 100 + gap * 10;
				if (pct > 400) pct = 400;
				long long boosted = g * (long long)pct / 100;
				if (boosted > g) g = boosted;
			}
		}
		{
			long long acc = (long long)m_expGain[i] + g;
			if (acc > 2147483647LL) acc = 2147483647LL;
			m_expGain[i] = (int)acc;
		}
		unsigned __int64 fromTrue = CharTrueLv(u.ch);
		long long pool = (long long)u.ch.exp + g;
		int q0 = m_lvqN;
		BurstToGate(u, i, m_rng, pool, m_lvq, m_lvqN, MAX_PARTY * 4);
		for (int q = q0; q < m_lvqN; q++) {
			for (int lk = 0; lk < m_lvq[q].nLearned; lk++) {
				wchar_t nm[40], lvline[120];
				UnitTitle(u, nm, 40);
				swprintf_s(lvline, L"%s  %s: %s", nm, TT(TX_BT_LEARNED), SkillLabel(m_lvq[q].learned[lk]));
				AddLog(lvline, RGBA8(255, 226, 150));
			}
		}
		if (CharTrueLv(u.ch) >= ~0ull) pool = 0;
		if (pool < 0) pool = 0;
		if (pool > 2000000000LL) pool = 2000000000LL;
		u.ch.exp = (int)pool;
		{
			unsigned __int64 nowTrue = CharTrueLv(u.ch);
			if (nowTrue != fromTrue) {
				wchar_t nm[40], lvline[180];
				UnitTitle(u, nm, 40);
				swprintf_s(lvline, L"%s  %s  %s%s → %s%s", nm, TT(TX_BT_LEVELUP), TT(TX_MISC_LV), TacNumU64(fromTrue), TT(TX_MISC_LV), TacNumU64(nowTrue));
				AddLog(lvline, RGBA8(140, 255, 150));
			}
		}
		{
			wchar_t s[160];
			unsigned __int64 needU = ExpToNextU(CharTrueLv(u.ch));
			long long left64 = (long long)needU - pool;
			if (left64 < 0) left64 = 0;
			if (left64 > 2000000000LL) left64 = 2000000000LL;
			int left = (int)left64;
			long long show = g > 2000000000LL ? 2000000000LL : g;
			if (luckyHit[i])
				swprintf_s(s, L"%s +%s  ☆×3  %s %s", TT(TX_MISC_EXP), TacNum((int)show), TT(TX_EXP_LEFT), TacNum(left));
			else if (humanHit[i])
				swprintf_s(s, L"%s +%s  ✡×5  %s %s", TT(TX_MISC_EXP), TacNum((int)show), TT(TX_EXP_LEFT), TacNum(left));
			else if (coopHit[i])
				swprintf_s(s, L"%s +%s %s  %s %s", TT(TX_MISC_EXP), TacNum((int)show), TT(TX_BT_COOP), TT(TX_EXP_LEFT), TacNum(left));
			else
				swprintf_s(s, L"%s +%s  %s %s", TT(TX_MISC_EXP), TacNum((int)show), TT(TX_EXP_LEFT), TacNum(left));
			AddPopup(v3(u.px, u.py + m_act[i].height + .45f, u.pz), s, RGBA8(150, 210, 255), 1, MSG_RISE, .3f, 3.6f);
			wchar_t nm[40], line[120];
			UnitTitle(u, nm, 40);
			swprintf_s(line, L"%s  %s", nm, s);
			AddLog(line, RGBA8(150, 210, 255));
		}
		m_dispHp[i] = (float)u.hp;
	}
}

// ============================================================ 毎フレーム
void Game::UpdateUnitsVisual(float dt)
{
	if (m_phase != PH_ACTION) TickFairyGhost(dt);
	for (int i = 0; i < m_b.nUnits; i++) {
		Unit& u = m_b.u[i];
		Actor& a = m_act[i];
		BOOL movingEarly = (m_phase == PH_MOVING || m_phase == PH_E_MOVE) && m_moveUnit == i;
		bool hasUpperNow = false;
		{
			int visDeck = u.deck;
			if (movingEarly && m_moveN > 1) {
				int cs = Clampi((int)m_moveT, 0, m_moveN - 2);
				float cf = m_moveT - (float)cs;
				visDeck = PackDeck(m_movePts[cf > 0.5f ? cs + 1 : cs]);
			}
			float clearY = MapOverheadClearance(m_b.map, u.px, u.pz, visDeck, UnitSpan(u), u.py, &hasUpperNow);
			float crouchGoal = 0.f;
			if (u.alive && m_dieT[i] < 0.f && !PoseGround(a, u, m_dieT[i]) && a.poseHold == 0)
				crouchGoal = CrouchUnderCeiling(clearY, a.height);
			if (!UnitIsHumanFoe(u) && u.alive && m_dieT[i] < 0.f
				&& a.clip != CL_DEATH && a.clip != CL_SPAWN && a.wingHop <= 0.f
				&& !PoseGround(a, u, m_dieT[i])
				&& (UnitMoveType(u) == MV_FLY || a.wings > 0)) {
				BOOL wantGround = crouchGoal > 0.02f;
				float hoverGoal = wantGround ? 0.f : ((UnitMoveType(u) == MV_FLY && (a.wings > 0 || u.team == TEAM_PLAYER)) ? 0.35f : 0.f);
				a.hover = Lerpf(a.hover, hoverGoal, Clampf(dt * 12.f, 0.f, 1.f));
				if (a.hover < 0.005f) a.hover = 0.f;
			}
			float roofGoal = crouchGoal > 0.02f ? 1.f : 0.f;
			a.underRoof = Lerpf(a.underRoof, roofGoal, Clampf(dt * 14.f, 0.f, 1.f));
			if (a.underRoof < 0.003f) a.underRoof = 0.f;
			a.crouch = Lerpf(a.crouch, crouchGoal, Clampf(dt * 16.f, 0.f, 1.f));
			if (a.crouch < 0.003f) a.crouch = 0.f;
			hasUpperNow = crouchGoal > 0.02f;
		}
		ActorUpdate(a, dt);
		if (m_seqCut && m_cutStage >= 1 && m_cutStage <= 3 && UnitMoveType(u) != MV_FLY && a.wings == 0) {
			a.flap = 0.f;
			a.flyLean = 0.f;
		}
		if (UnitIsHumanFoe(u)) {
			a.wings = 0;
			a.hover = 0;
			a.legOk = 0;
			a.flyLean = 0;
			a.flap = 0;
			if (a.gait == GAIT_FLY) a.gait = GAIT_BIPED;
			u.hover = 0;
		}
		if (a.wings > 0 && a.clip == CL_DEATH && a.t < 4.f) {
			if (a.wingTear < 0.03f) {
				ShedFeathers(a, ActorPos(i), ActorFace(i), TRUE);
				a.wingTear = 0.03f;
				a.hover = 0.f;
				a.flap = 0.f;
			}
			a.wingTear = min(1.f, a.wingTear + dt * 1.35f);
		} else if (a.wings > 0 && a.clip == CL_SPAWN) {
			a.wingTear = 1.f;
			a.hover = 0.f;
			a.flap = 0.f;
			a.wingHop = 0.f;
		} else if (a.wingHop > 0.f) {
			float dur = 0.72f;
			float uHop = 1.f - a.wingHop / dur;
			if (uHop < 0.f) uHop = 0.f;
			if (uHop > 1.f) uHop = 1.f;
			float arc = sinf(uHop * 3.14159265f);
			a.hover = hasUpperNow ? 0.f : (arc * 0.9f);
			a.wingTear = 1.f - Clampf((uHop - 0.12f) / 0.5f, 0.f, 1.f);
			if (uHop > 0.28f && !hasUpperNow) {
				a.flap = 1.f;
				a.wingPh += dt * 11.f;
			}
			a.wingHop -= dt;
			if (a.wingHop <= 0.f) {
				a.wingHop = 0.f;
				a.wingTear = 0.f;
				a.hover = hasUpperNow ? 0.f : 0.35f;
				if (a.clip != CL_WALK && a.clip != CL_RUN) a.flap = 0.f;
			}
		} else if (a.wings > 0 && a.wingGrade > 0 && u.alive && a.wingTear <= 0.001f) {
			float sp = a.flap > 0.5f ? 11.f : (a.hover > 0.f ? 5.2f : 2.2f);
			float prev = sinf(a.wingPh);
			a.wingPh += dt * sp;
			float now = sinf(a.wingPh);
			if (prev > 0.55f && now <= 0.55f)
				ShedFeathers(a, ActorPos(i), ActorFace(i), a.flap > 0.5f);
		}
		if (i == 0 && m_sumOn) ActorUpdate(m_sumAct, dt);
		BOOL moving = (m_phase == PH_MOVING || m_phase == PH_E_MOVE) && m_moveUnit == i;
		BOOL loco = a.clip == CL_IDLE || a.clip == CL_WALK || a.clip == CL_RUN || a.clip == CL_2H_IDLE
			|| (a.clip >= CL_IDLE_GLANCE_L && a.clip <= CL_IDLE_CROSS);
		VisAil av = m_visAil[i];
		if (m_phase != PH_ACTION) {
			av.poison = u.poison; av.slow = u.slow; av.defDown = u.defDown;
			av.sleep = u.sleep; av.confuse = u.confuse; av.stun = u.stun; av.freeze = u.freeze;
			av.burn = u.burn; av.bleed = u.bleed; av.blind = u.blind; av.silence = u.silence;
		}
		if (m_ailBlend[i] > 0.f) m_ailBlend[i] = max(0.f, m_ailBlend[i] - dt);
		if (TacFieldGrav()) { a.hover = 0.f; a.flap = 0.f; }
		BOOL bodyUp = u.alive && ((m_phase == PH_ACTION) ? (m_dispHp[i] > 0.5f) : (u.hp > 0));
		BOOL hum = FALSE;
		if (a.proc == 3 && a.model >= 0 && a.model < (int)m_r.models.size()) {
			const char* nm = m_r.models[a.model].name;
			hum = nm && strncmp(nm, "Hum", 3) == 0 && nm[3] >= 'A' && nm[3] <= 'Z';
		}
		if (bodyUp && !moving && a.clip != CL_DEATH && a.clip != CL_SPAWN && a.clip != CL_HIT_A && a.clip != CL_HIT_B) {
			BOOL ailClip = a.clip == CL_STUN || a.clip == CL_CONFUSE;
			if (hum && av.freeze <= 0 && av.sleep <= 0 && av.stun > 0) {
				a.poseHold = 0;
				a.animSpeed = 0.85f;
				if (a.blinkSave >= 0.f) { a.blinkSeed = a.blinkSave; a.blinkSave = -1.f; }
				if (a.clip != CL_STUN) ActorPlay(a, CL_STUN, 1, .16f);
			} else if (hum && av.freeze <= 0 && av.sleep <= 0 && av.confuse > 0 && (loco || ailClip)) {
				a.poseHold = 0;
				a.animSpeed = 1.05f;
				if (a.blinkSave >= 0.f) { a.blinkSeed = a.blinkSave; a.blinkSave = -1.f; }
				if (a.clip != CL_CONFUSE) ActorPlay(a, CL_CONFUSE, 1, .18f);
			} else if (hum && ailClip) {
				int idleClip = (UnitMotionStyle(u, -1) == AS_CHOP2) ? CL_2H_IDLE : CL_IDLE;
				ActorPlay(a, idleClip, 1, .2f);
				a.poseHold = 0;
				a.animSpeed = av.slow > 0 ? 0.55f : 1.f;
			} else {
			int hold = 0;
			if (av.freeze > 0) hold = 3;
			else if (av.sleep > 0) hold = 2;
			else if (av.stun > 0) hold = 1;
			if (hold == 3) {
				a.poseHold = 3;
				a.animSpeed = 0.f;
				if (a.blinkSave < 0.f) { a.blinkSave = a.blinkSeed; a.blinkSeed = 0.f; }
			} else if (hold && (loco || a.poseHold)) {
				a.poseHold = hold;
				a.animSpeed = hold == 2 ? 0.22f : 0.4f;
				if (a.blinkSave >= 0.f) { a.blinkSeed = a.blinkSave; a.blinkSave = -1.f; }
				int idleClip = (UnitMotionStyle(u, -1) == AS_CHOP2) ? CL_2H_IDLE : CL_IDLE;
				if (a.clip != CL_IDLE && a.clip != CL_2H_IDLE) ActorPlay(a, idleClip, 1, .18f);
			} else if (!hold && (loco || a.poseHold)) {
				int idleClip = (UnitMotionStyle(u, -1) == AS_CHOP2) ? CL_2H_IDLE : CL_IDLE;
				if (a.poseHold) ActorPlay(a, idleClip, 1, .2f);
				a.poseHold = 0;
				if (a.blinkSave >= 0.f) { a.blinkSeed = a.blinkSave; a.blinkSave = -1.f; }
				if (av.slow > 0) a.animSpeed = 0.55f;
				else if (av.confuse > 0) a.animSpeed = 1.35f;
				else a.animSpeed = 1.f;
			}
			}
		}
		if (bodyUp && m_parts.size() < 2600) {
			float h = a.height > 0.35f ? a.height : 1.1f;
			float rad = max(0.42f, h * 0.42f);
			int span = UnitSpan(u);
			if (span > 1) rad *= (float)span * 0.65f;
			// カットシーン中も ActorPos（演壇側）に異常パーティクルを出す。マップ座標だと画面外で消える。
			V3 ap = ActorPos(i);
			auto mote = [&](float y, float ang, float out, int shape, float r, float g, float b, float up, float grav, float life, float sz, int add) {
				if ((int)m_parts.size() >= 2800) return;
				Particle q = {};
				q.p = v3(ap.x + cosf(ang) * rad * out, ap.y + y, ap.z + sinf(ang) * rad * out);
				q.v = v3(cosf(ang) * 0.12f, up, sinf(ang) * 0.12f);
				q.life = q.max = life;
				q.size = sz;
				q.size1 = sz * 0.35f;
				q.r = r; q.g = g; q.b = b; q.a = 1.f;
				q.shape = shape; q.add = add; q.grav = grav; q.drag = 1.1f;
				m_parts.push_back(q);
			};
			float tm = m_time + i * 0.37f;
			float flame = 0.18f + h * 0.16f;
			int extra = (m_ailBlend[i] > 0.f) ? m_ailBlendEl[i] : 0;
			if (av.burn > 0 || extra == EL_FIRE) {
				for (int k = 0; k < 8; k++) {
					float ang = tm * 2.1f + k * 0.785f;
					float y = fmodf(tm * 0.9f + k * 0.13f, 1.f) * h * 0.95f;
					mote(y, ang, 0.9f, 5, 1.f, 0.28f + (k & 1) * 0.35f, 0.04f, 1.35f, -0.55f, 0.42f, flame, 1);
				}
			}
			if (av.poison > 0 || extra == EL_POISON) {
				for (int k = 0; k < 5; k++)
					mote(fmodf(tm * 0.45f + k * 0.2f, 1.f) * h, -tm * 1.1f + k * 1.256f, 0.95f, 0, 0.25f, 0.95f, 0.2f, 0.55f, -0.2f, 0.7f, flame * 0.85f, 1);
			}
			if (av.bleed > 0) {
				for (int k = 0; k < 5; k++)
					mote(h * (0.3f + (k % 3) * 0.2f), k * 1.25f, 0.5f, 0, 0.9f, 0.03f, 0.04f, 0.02f, 2.6f, 0.4f, 0.08f + h * 0.03f, 0);
			}
			if (av.blind > 0) {
				for (int k = 0; k < 4; k++)
					mote(h * 0.84f, tm * 0.6f + k * 1.57f, 0.75f, 0, 0.04f, 0.04f, 0.06f, 0.04f, 0.f, 0.5f, flame, 0);
			}
			if (av.silence > 0 || extra == EL_DARK) {
				for (int k = 0; k < 4; k++)
					mote(h * 0.55f, tm * 1.4f + k * 1.57f, 1.05f, 7, 0.55f, 0.22f, 1.f, 0.12f, 0.f, 0.55f, flame * 0.65f, 1);
			}
			if (av.slow > 0) {
				for (int k = 0; k < 3; k++)
					mote(0.06f, tm * 0.35f + k * 2.1f, 0.85f, 0, 0.42f, 0.3f, 0.1f, 0.06f, 0.5f, 0.6f, flame * 0.75f, 0);
			}
			if (av.confuse > 0 || extra == EL_EARTH) {
				for (int k = 0; k < 4; k++)
					mote(h * 0.92f, tm * 3.f + k * 1.57f, 0.8f, 2, 0.9f, 0.15f, 0.95f, 0.18f, 0.f, 0.4f, flame * 0.5f, 1);
			}
			if (av.stun > 0 || extra == EL_THUNDER) {
				for (int k = 0; k < 3; k++)
					mote(h * 0.95f, tm * 2.4f + k * 2.09f, 0.65f, 2, 1.f, 0.85f, 0.2f, 0.25f, 0.f, 0.35f, flame * 0.4f, 1);
			}
			if (av.sleep > 0) {
				for (int k = 0; k < 3; k++)
					mote(0.12f + k * 0.08f, tm * 0.5f + k * 2.1f, 0.7f, 0, 0.55f, 0.7f, 1.f, 0.12f, 0.f, 0.8f, flame * 0.7f, 1);
			}
			if (av.freeze > 0 || extra == EL_ICE) {
				for (int k = 0; k < 4; k++)
					mote(h * (0.15f + k * 0.22f), k * 1.57f + 0.4f, 1.2f, 6, 0.9f, 0.97f, 1.f, 0.f, 0.f, 0.8f, 0.07f + h * 0.03f, 1);
			}
		}
		if (!moving) {
			V3 g = UnitGroundPos(u);
			float k = Clampf(dt * 12.f, 0, 1);
			u.px = Lerpf(u.px, g.x, k); u.py = Lerpf(u.py, g.y, k); u.pz = Lerpf(u.pz, g.z, k);
		}
		float baseHover = a.hover;
		u.hover = baseHover > 0 ? baseHover + sinf(m_time * 2.2f + i) * .06f : 0;
		if (a.poseHold == 1 || a.poseHold == 2) u.hover = 0;
		m_faceShow[i] = AngLerp(m_faceShow[i], u.face, Clampf(dt * 10.f, 0, 1));
		float targetHp = (m_phase == PH_ACTION) ? m_dispHp[i] : (float)u.hp;
		u.hpShow = Lerpf(u.hpShow, targetHp, Clampf(dt * 5.f, 0, 1));
		if (fabsf(u.hpShow - targetHp) < .05f) u.hpShow = targetHp;
		u.flash = max(0.f, u.flash - dt * 3.f);
		if (m_phase != PH_ACTION && !UnitInFight(u)) {
			if (u.alive || u.hp != 0 || !u.killed) {
				UnitSealDead(u);
				m_dispHp[i] = 0.f;
				u.hpShow = 0.f;
			}
		} else if (m_phase != PH_ACTION && UnitInFight(u) && (a.clip == CL_DEATH || (m_dieT[i] >= 0.f && a.clip != CL_SPAWN))) {
			m_dieT[i] = -1.f;
			u.dissolve = 0.f;
			if (a.clip != CL_SPAWN) ActorPlay(a, CL_SPAWN, 0, .35f);
		}
		if (!u.alive && m_dieT[i] < 0) m_dieT[i] = 0;
		BOOL holdRecoil = m_seqCut && m_cutStage >= 1 && m_cutStage <= 3 && !UnitInArena(i);
		if (a.recoil > 0 && !holdRecoil) a.recoil = max(0.f, a.recoil - dt * (a.recoil > .55f ? 1.15f : 2.5f));
		if (m_dieT[i] >= 0) {
			m_dieT[i] += dt;
			if (u.team == TEAM_PLAYER) u.dissolve = 0.f;
			else if (!u.alive && m_dieT[i] > 1.15f) u.dissolve = 1.f;
			else if (m_dieT[i] > .9f) u.dissolve = min(1.f, u.dissolve + dt * .9f);
		}
		BOOL shownDead = !UnitInFight(u) && (m_phase != PH_ACTION || m_dispHp[i] <= 0.5f);
		if (shownDead && a.clip != CL_DEATH && a.clip != CL_SPAWN) HoldCorpse(a);
		else if (!a.loop && a.clip != CL_DEATH && ActorClipDone(a, m_lib, m_r) && !(m_phase == PH_ACTION && i == (m_seqCur < m_seqN ? m_seq[m_seqCur].attacker : -1))) {
			if (u.alive && u.hp > 0 && (m_dieT[i] < 0 || a.clip == CL_SPAWN)) {
				BOOL wasRise = a.clip == CL_SPAWN && a.wings > 0;
				a.animSpeed = 1.f;
				ActorPlay(a, (m_phase == PH_OVER && m_victory && u.team == TEAM_PLAYER && m_dieT[i] < 0) ? CL_CHEER : CL_IDLE, 1, .2f);
				if (wasRise && (UnitMoveType(u) == MV_FLY || a.wingGrade > 0)) {
					a.wingHop = 0.72f;
					a.wingTear = 1.f;
					a.hover = 0.f;
					a.flap = 0.f;
				}
			}
		}
	}
}

void Game::UpdateCamera(float dt)
{
	V3 focus = m_camGoal;
	BOOL blindFollow = (m_cur >= 0 && m_cur < m_b.nUnits && m_b.u[m_cur].team == TEAM_ENEMY
		&& (TacHasVar(m_b, TAC_VAR_VEIL) || TacHasVar(m_b, TAC_VAR_DUST)));
	if (blindFollow) focus = m_camTarget;
	else if (m_warpOn && m_warpUi >= 0 && m_warpUi < m_b.nUnits) {
		if (m_warpT < 0.46f) focus = m_warpSrc;
		else if (m_warpT < 0.66f) focus = Lerp(m_warpSrc, m_warpDst, Smooth01((m_warpT - 0.46f) / 0.20f));
		else focus = m_warpDst;
	} else if (m_cur >= 0 && m_phase != PH_INTRO) {
		const Unit& u = m_b.u[m_cur];
		focus = v3(u.px, u.py, u.pz);
		if (m_phase == PH_ACTION && m_seqPrimary >= 0 && m_seqPrimary != m_cur) {
			const Unit& d = m_b.u[m_seqPrimary];
			focus = Lerp(focus, v3(d.px, d.py, d.pz), .5f);
		}
	}
	if (m_phase == PH_INTRO && m_surveyN >= 2) {
		float f = Smooth01(Clampf(m_phaseT / (kIntroSweep * TacPaceTime(m_save)), 0, 1));
		focus = Lerp(m_surveyPt[0], m_surveyPt[1], f);
		m_camDistGoal = Lerpf(42.f, 18.f, f);
	}
	BOOL playerSel = m_phase == PH_P_MOVE || m_phase == PH_P_TARGET || m_phase == PH_P_SKILLTARGET || m_phase == PH_P_SHOVE || m_phase == PH_P_CMD || m_phase == PH_P_SKILLS || m_phase == PH_P_ITEM || m_phase == PH_P_SUMMON || m_phase == PH_MENU;
	if (!playerSel) m_camPan = m_camPan * expf(-dt * 4.f);
	float baseX = focus.x, baseY = focus.y, baseZ = focus.z;
	focus.x = Clampf(baseX + m_camPan.x, 0, (float)MAPN);
	focus.z = Clampf(baseZ + m_camPan.z, 0, (float)MAPN);
	if (playerSel && (fabsf(m_camPan.x) > 0.25f || fabsf(m_camPan.z) > 0.25f || fabsf(m_camPan.y) > 0.1f)) {
		float curY = (m_cursorValid && Map::In(m_cx, m_cz)) ? m_b.map.WalkY(m_cx, m_cz, m_cLayer) : baseY;
		BOOL onBlue = FALSE;
		if (m_phase == PH_P_MOVE && m_cursorValid && Map::In(m_cx, m_cz) && m_cur >= 0 && m_cur < m_b.nUnits) {
			int ml = MoveRangeLayer(m_reach, m_b.map, m_cx, m_cz, m_b.u[m_cur].deck, m_b.u[m_cur].py);
			onBlue = (ml >= 0 || ReachBestCost(m_reach, m_cx, m_cz) >= 0) ? TRUE : FALSE;
		}
		if (onBlue || fabsf(curY - baseY) <= 0.55f)
			m_camPan.y = Lerpf(m_camPan.y, 0.f, Clampf(dt * 14.f, 0.f, 1.f));
		else if (m_layerLock || m_phase != PH_P_MOVE) {
			int px = Clampi((int)floorf(focus.x), 0, MAPN - 1);
			int pz = Clampi((int)floorf(focus.z), 0, MAPN - 1);
			const Cell& pc = m_b.map.At(px, pz);
			if (pc.t != T_VOID) {
				int refH = LayerHt(m_b.map.At(m_cx, m_cz), m_cLayer);
				int nearL = ClosestLayerToHt(pc, refH, m_cLayer);
				float wantY = m_b.map.WalkY(px, pz, nearL);
				m_camPan.y = Lerpf(m_camPan.y, wantY - baseY, Clampf(dt * 8.f, 0.f, 1.f));
			}
		} else
			m_camPan.y = Lerpf(m_camPan.y, 0.f, Clampf(dt * 10.f, 0.f, 1.f));
	}
	focus.y = baseY + m_camPan.y;
	float sp = m_save.camSpeed <= 0 ? .55f : (m_save.camSpeed >= 2 ? 1.75f : 1.f);
	float camPace = 1.f;
	if (m_phase == PH_MOVING || m_phase == PH_E_MOVE || m_phase == PH_E_SHOW) camPace = TacPaceTime(m_save);
	else if (m_phase == PH_ACTION) camPace = m_seqCut ? TacCutTime(m_save) : TacPaceTime(m_save);
	if (camPace < 0.05f) camPace = 0.05f;
	if (m_demo == 2 && m_phase != PH_INTRO) {
		m_camYawGoal += dt * 0.052f;
		m_camPitch = Lerpf(m_camPitch, 0.52f + 0.06f * sinf(m_time * 0.16f), Clampf(dt * 1.4f, 0.f, 1.f));
	}
	float k = (m_phase == PH_INTRO) ? 1.f : Clampf(dt * 4.5f * sp / camPace, 0, 1);
	m_camTarget = Lerp(m_camTarget, focus, k);
	m_camYaw = AngLerp(m_camYaw, m_camYawGoal, Clampf(dt * 6.f * sp / camPace, 0, 1));
	if (m_zoomHold) ApplyZoomHold(dt);
	else m_camDist = Lerpf(m_camDist, m_camDistGoal, Clampf(dt * (m_phase == PH_INTRO ? 6.f : 5.f) / camPace, 0, 1));
}

void Game::UpdateBattle(float dt)
{
	TacApplyFieldRules(m_b);
	if (m_demo == 3) return;
	if (TacHasVar(m_b, TAC_VAR_VEIL)) VeilInvalidate();
	// 装備の確認や売却はデモでは出さない。セーブは戻すので、ここで選ばせない。
	if (m_demo && (m_stashFull || m_shopFit)) { m_stashFull = 0; m_shopFit = 0; }
	if (m_stashFull) { UpdateUnitsVisual(dt); return; }
	m_phaseT += dt;
	{
		float vis = dt;
		float mul = 1.f;
		if (m_phase == PH_ACTION) mul = m_seqCut ? TacCutTime(m_save) : TacPaceTime(m_save);
		else if (m_phase == PH_MOVING || m_phase == PH_E_MOVE) mul = TacPaceTime(m_save);
		if (mul < 0.05f) mul = 0.05f;
		if (mul != 1.f) vis = dt / mul;
		UpdateUnitsVisual(vis);
	}
	// 手番待ちの相手が戦闘不能なら、入力を待たずに手番を閉じる。
	if (m_turnOpen && m_phase != PH_ACTION && m_phase != PH_INTRO && m_phase != PH_OVER && m_phase != PH_END && m_phase != PH_NEXT && m_phase != PH_LEVELUP
		&& m_cur >= 0 && m_cur < m_b.nUnits && !UnitInFight(m_b.u[m_cur])) {
		Unit& dead = m_b.u[m_cur];
		UnitSealDead(dead);
		m_dispHp[m_cur] = 0.f;
		dead.hpShow = 0.f;
		if (m_dieT[m_cur] < 0.f) m_dieT[m_cur] = 0.f;
		if (m_act[m_cur].clip != CL_DEATH) ActorPlay(m_act[m_cur], CL_DEATH, 0, .08f);
		if (!CheckBattleOver()) FinishUnitTurn(1);
	}
	switch (m_phase) {
	case PH_INTRO:
		if (m_phaseT > (m_surveyN >= 2 ? kIntroSweep + 0.7f : 0.35f) * TacPaceTime(m_save)) { m_phase = PH_NEXT; m_phaseT = 0; }
		break;
	case PH_NEXT: BeginTurn(); break;
	case PH_MOVING: case PH_E_MOVE: UpdateMove(dt); break;
	case PH_ACTION: UpdateSeq(dt); break;
	case PH_E_SHOW: {
		float wait = 0.85f * TacPaceTime(m_save);
		if (wait < 0.04f) wait = 0.04f;
		BOOL blind = (TacHasVar(m_b, TAC_VAR_VEIL) || TacHasVar(m_b, TAC_VAR_DUST));
		if (m_cur >= 0 && m_cur < m_b.nUnits && !blind) {
			const Unit& u = m_b.u[m_cur];
			float f = Clampf(m_phaseT / max(0.05f, wait), 0.f, 1.f);
			float e = f * f * (3.f - 2.f * f);
			float wob = (1.f - f) * sinf(m_phaseT * 9.f) * (TacAi(m_save) <= 1 ? 1.6f : 0.45f);
			float x = u.x + ((float)m_ai.moveX - u.x) * e + wob;
			float z = u.z + ((float)m_ai.moveZ - u.z) * e + wob * 0.6f;
			if (f > 0.55f && m_ai.target >= 0 && m_ai.target < m_b.nUnits && m_b.u[m_ai.target].alive) {
				float g = (f - 0.55f) / 0.45f;
				const Unit& t = m_b.u[m_ai.target];
				x = x + ((float)t.x - x) * g;
				z = z + ((float)t.z - z) * g;
			}
			m_cx = Clampi((int)lroundf(x), 0, MAPN - 1);
			m_cz = Clampi((int)lroundf(z), 0, MAPN - 1);
			m_cLayer = u.deck;
			if (m_cLayer < 0 || m_cLayer >= LAY_N || !LayerOn(m_b.map.At(u.x, u.z), m_cLayer)) m_cLayer = 0;
			m_cursorValid = TRUE;
		}
		if (m_phaseT >= wait) {
			const Unit& u = m_b.u[m_cur];
			if (m_ai.moveX != u.x || m_ai.moveZ != u.z) { m_moved = 1; StartMove(m_cur, m_ai.moveX, m_ai.moveZ, PH_NONE); }
			else if (m_ai.wild == 2) ConfuseSelf(m_cur);
			else if (m_ai.target >= 0) {
				const SkillDef* sd = m_ai.skill >= 0 ? &SkillInfo(m_ai.skill) : NULL;
				BOOL ok = sd ? (sd->rMax == 0 || CanTarget(m_cur, m_ai.target, m_ai.skill)) : CanTarget(m_cur, m_ai.target, -1);
				if (!ok && m_ai.wild && m_ai.skill < 0 && m_ai.target != m_cur && m_b.u[m_ai.target].alive) {
					const Unit& t = m_b.u[m_ai.target];
					ok = InRangeOfUnit(m_b, u, u.x, u.z, UnitRangeMin(u), UnitRangeMax(u), t, true);
				}
				if (ok) BeginAttack(m_cur, m_ai.target, m_ai.skill, m_ai.castX, m_ai.castZ);
				else FinishUnitTurn(m_ai.wild ? 1 : 0);
			} else FinishUnitTurn(m_ai.wild ? 1 : 0);
		}
	} break;
	case PH_END:
		if (m_phaseT > (m_b.stampedeShow ? 1.25f : .22f) * TacPaceTime(m_save)) {
			m_b.stampedeShow = 0;
			m_phase = PH_NEXT;
			m_phaseT = 0;
		}
		break;
	case PH_LEVELUP:
		m_lvT += dt;
		if (!m_promoAsk && m_lvqCur == 0 && m_lvqN > 0 && m_lvT - dt < 2.6f * TacPaceTime(m_save) && m_lvT >= 2.6f * TacPaceTime(m_save)) {
			TacSfx(TS_LEVEL);
			if (m_lvq[0].nLearned > 0) TacSfx(TS_LEARN);
		}
		break;
	case PH_OVER:
		m_overT += dt;
		if (m_overT > 3.f * TacPaceTime(m_save)) EndBattle(m_victory);
		break;
	default: break;
	}
	if (m_screen != SC_BATTLE) return;
	TickField(dt);
	if (m_demo == 2) DemoDrive(dt);
	UpdateCamera(dt);
	if (m_mouseSeen && !m_navMode && !m_demo) UpdateHover();
	if (m_flashWhite > 0) m_flashWhite = max(0.f, m_flashWhite - dt * 3.f);
}

// 画面に床・水面・壁のどれかがある。奈落だけのときは反射を描かない。
BOOL Game::ViewShowsGround() const
{
	if (m_r.GroundChunkVisible()) return TRUE;
	const Map& map = m_b.map;
	for (int z = 0; z < MAPN; z++) {
		for (int x = 0; x < MAPN; x++) {
			if (map.At(x, z).t == T_VOID) continue;
			float y = map.StandY(x, z);
			if (m_r.InView(v3((float)x + 0.5f, y + 0.4f, (float)z + 0.5f), 2.4f)) return TRUE;
		}
	}
	return FALSE;
}

// ============================================================ 描画（マップ）
void Game::ClearRipples()
{
	memset(m_rip, 0, sizeof(m_rip));
	m_ripHead = 0;
	for (int i = 0; i < MAX_UNITS; i++) {
		m_ripSeen[i][0] = m_ripSeen[i][1] = 0.f;
		m_ripSeenT[i] = -100.f;
	}
}

// 黄色い効果マスに乗っている味方だけ「連」。赤い照準範囲では付けない。
static void MarkJoiners(const Battle& b, int cur, int skill, int cx, int cz, int layer, BYTE* link)
{
	(void)layer;
	memset(link, 0, MAX_UNITS);
	if (cur < 0 || cur >= b.nUnits || skill < 0) return;
	for (int i = 0; i < b.nUnits; i++) {
		if (i == cur) continue;
		if (!TacOnYellow(b, i, cur, skill, cx, cz)) continue;
		link[i] = 1;
	}
}

static V3 HourLightDir(V3 base, int hr)
{
	V3 d = base;
	if (hr == HR_DAWN) d = v3(base.x * 1.25f + 0.35f, max(0.32f, base.y * 0.50f), base.z * 0.9f);
	else if (hr == HR_MORNING) d = v3(base.x * 1.1f + 0.12f, max(0.55f, base.y * 0.82f), base.z);
	else if (hr == HR_DUSK) d = v3(-base.x * 1.25f - 0.35f, max(0.28f, base.y * 0.44f), base.z * 0.85f);
	else if (hr == HR_NIGHT || hr == HR_DEEP || hr == HR_STAR || hr == HR_MOON)
		d = v3(-base.x * 0.72f, max(0.58f, base.y * 0.86f), -base.z * 0.65f + 0.25f);
	else if (hr == HR_ECLIPSE) d = v3(base.x * 0.55f, max(0.68f, base.y * 0.95f), base.z * 0.65f);
	return Norm(d);
}

void Game::DrawBattle3D()
{
	m_r.SetTheme(m_b.map.theme);
	m_r.SetStageId(m_b.stage);
	m_r.SetSceneShift(MIdent());
	{
		float gh[8];
		for (int i = 0; i < 8; i++) gh[i] = 99999.f;
		for (int i = 0; i < m_gustHN && i < GUST_HIDE; i++) {
			gh[i * 2] = m_gustHx[i] + 0.5f;
			gh[i * 2 + 1] = m_gustHz[i] + 0.5f;
		}
		m_r.SetGustHide(gh);
	}
	m_r.SetCutDeck(-1);
	m_r.SetCamNear(0.f, 0.f, 0.f);
	m_r.ClearCoverGhost();
	Env e;
	ThemeEnv(m_b.map.theme, e);
	V3 stable = m_camTarget + v3(0, .4f, 0);
	V3 target = stable;
	if (m_shake > 0) target = target + v3(m_rng.F(-1, 1), m_rng.F(-1, 1) * .5f, m_rng.F(-1, 1)) * (m_shake * .08f);
	ApplyZoomHold();
	{
		V3 dir = v3(sinf(m_camYaw) * cosf(m_camPitch), sinf(m_camPitch), cosf(m_camYaw) * cosf(m_camPitch));
		V3 eye = stable + dir * m_camDist;
		m_r.SetMenuCamera(MLookAtLH(eye, stable, v3(0, 1, 0)), MPerspLH(.62f, (float)m_w / max(1, m_h), .1f, 400.f));
	}
	float battleFov = .62f, battleDist = m_camDist;
	V3 battleTarget = target;
	if (m_seqCut && m_cutStage == 0) {
		float cu = Smooth01(m_cutStageT / 0.35f);
		battleDist = Lerpf(m_camDist, max(6.5f, m_camDist * 0.56f), cu);
		battleFov = Lerpf(.62f, .52f, cu);
		if (m_cutA >= 0 && m_cutA < m_b.nUnits)
			battleTarget = Lerp(target, v3(m_b.u[m_cutA].px, m_b.u[m_cutA].py + 0.8f, m_b.u[m_cutA].pz), cu * 0.72f);
	} else if (m_seqCut && m_cutStage == 4) {
		float cu = 1.f - Smooth01(m_cutStageT / 0.3f);
		battleDist = Lerpf(m_camDist, max(7.5f, m_camDist * 0.68f), cu);
		battleFov = Lerpf(.62f, .55f, cu);
	}
	SetupCamera(battleTarget, m_camYaw, m_camPitch, battleDist, battleFov);
	const BOOL floodOn = TacHasVar(m_b, TAC_VAR_FLOOD) && m_b.stampedeLine > 0;
	const float floodSurfY = floodOn ? TacFloodSurfaceY(m_b) : 0.f;
	if (floodOn) m_r.SetFloodPlane(floodSurfY, 1, 1.f);
	else m_r.SetFloodPlane(0.f, 0, 0.f);
	m_r.SetFieldGrade(TacHasVar(m_b, TAC_VAR_GRAV) ? 1.f : 0.f, TacHasVar(m_b, TAC_VAR_RECOIL) ? 1.f : 0.f, Clampf(m_faultPulse, 0.f, 1.f), TacHasVar(m_b, TAC_VAR_FROST) ? 0.7f : 0.f);
	V3 camDir = v3(sinf(m_camYaw) * cosf(m_camPitch), sinf(m_camPitch), cosf(m_camYaw) * cosf(m_camPitch));
	V3 camFwd = v3(-camDir.x, -camDir.y, -camDir.z);
	V3 camEye = stable + camDir * m_camDist;
	m_r.SetCamFwd(camFwd.x, camFwd.y, camFwd.z);
	float ghostAx = target.x, ghostAy = target.y, ghostAz = target.z, ghostFocusY = target.y;
	int ghostFocusL = m_cLayer;
	int ghostActor = -1;
	BOOL enemyAct = (m_phase == PH_E_SHOW || m_phase == PH_E_MOVE);
	if (m_phase == PH_ACTION && m_cur >= 0 && m_cur < m_b.nUnits && m_b.u[m_cur].team != TEAM_PLAYER) enemyAct = TRUE;
	if (enemyAct) {
		ghostActor = m_cur;
		if (m_phase == PH_E_MOVE && m_moveUnit >= 0 && m_moveUnit < m_b.nUnits) ghostActor = m_moveUnit;
	}
	if (ghostActor >= 0 && ghostActor < m_b.nUnits) {
		const Unit& fu = m_b.u[ghostActor];
		ghostAx = fu.px; ghostAy = fu.py; ghostAz = fu.pz;
		ghostFocusY = fu.py;
		ghostFocusL = fu.deck;
		if (m_phase == PH_E_MOVE && m_moveN > 0 && ghostActor == m_moveUnit) {
			int seg = (int)m_moveT;
			if (seg < 0) seg = 0;
			if (seg >= m_moveN) seg = m_moveN - 1;
			ghostFocusL = PackDeck(m_movePts[seg]);
			ghostFocusY = fu.py;
		}
		if (ghostFocusL < 0 || ghostFocusL >= LAY_N) ghostFocusL = 0;
	} else if (m_cur >= 0 && m_cur < m_b.nUnits) {
		ghostAx = m_b.u[m_cur].px; ghostAy = m_b.u[m_cur].py; ghostAz = m_b.u[m_cur].pz;
		ghostFocusY = ghostAy;
		ghostFocusL = m_b.u[m_cur].deck;
	}
	if (ghostActor < 0 && m_cur >= 0 && m_cur < m_b.nUnits)
		ghostFocusY = m_b.u[m_cur].py;
	float ghostCx = ghostAx, ghostCy = ghostAy, ghostCz = ghostAz;
	int ghostHaveC = 0;
	if (enemyAct && ghostActor >= 0) {
		ghostCx = ghostAx; ghostCy = ghostAy; ghostCz = ghostAz;
		ghostHaveC = 1;
	} else if (m_cursorValid && Map::In(m_cx, m_cz)) {
		ghostCx = (float)m_cx + 0.5f;
		ghostCz = (float)m_cz + 0.5f;
		ghostCy = m_b.map.WalkY(m_cx, m_cz, m_cLayer);
		ghostHaveC = 1;
	}
	const float kBand = 0.55f;
	float opaqueLo = ghostFocusY;
	float opaqueHi = ghostFocusY;
	auto accY = [&](float y) {
		if (y < opaqueLo) opaqueLo = y;
		if (y > opaqueHi) opaqueHi = y;
	};
	if (m_cur >= 0 && m_cur < m_b.nUnits) accY(m_b.u[m_cur].py);
	if (ghostActor >= 0 && ghostActor < m_b.nUnits) accY(m_b.u[ghostActor].py);
	for (int i = 0; i < m_b.nUnits; i++) {
		const Unit& u = m_b.u[i];
		if (!u.alive && u.team != TEAM_PLAYER) continue;
		if (fabsf(u.py - ghostFocusY) <= kBand + 0.35f)
			accY(u.py);
	}
	if (m_cursorValid && Map::In(m_cx, m_cz)) {
		float cy = m_b.map.WalkY(m_cx, m_cz, m_cLayer);
		if (fabsf(cy - ghostFocusY) <= 1.2f) accY(cy);
	}
	BOOL useReach = (m_phase == PH_P_MOVE || m_phase == PH_E_SHOW || m_phase == PH_E_MOVE || m_phase == PH_MOVING);
	if (useReach && (m_phase == PH_MOVING || m_phase == PH_E_MOVE)) {
		for (int i = 0; i < m_moveN; i++) {
			int px = PackX(m_movePts[i]), pz = PackZ(m_movePts[i]), pL = PackDeck(m_movePts[i]);
			if (Map::In(px, pz)) accY(m_b.map.WalkY(px, pz, pL));
		}
		if (m_moveUnit >= 0 && m_moveUnit < m_b.nUnits) accY(m_b.u[m_moveUnit].py);
	} else if (useReach) {
		int ax = 0, az = 0;
		if (m_cur >= 0 && m_cur < m_b.nUnits) { ax = m_b.u[m_cur].x; az = m_b.u[m_cur].z; }
		else if (ghostActor >= 0 && ghostActor < m_b.nUnits) { ax = m_b.u[ghostActor].x; az = m_b.u[ghostActor].z; }
		const int span = 14;
		int z0 = az - span; if (z0 < 0) z0 = 0;
		int z1 = az + span; if (z1 > MAPN - 1) z1 = MAPN - 1;
		int x0 = ax - span; if (x0 < 0) x0 = 0;
		int x1 = ax + span; if (x1 > MAPN - 1) x1 = MAPN - 1;
		for (int z = z0; z <= z1; z++) for (int x = x0; x <= x1; x++) {
			if (!m_ovMove[z][x] && !ReachCanStop(m_reach, x, z)) continue;
			int nL = CellLayN(m_b.map.At(x, z));
			for (int L = 0; L < nL; L++) {
				if (!ReachCanStopLayer(m_reach, x, z, L)) continue;
				accY(m_b.map.WalkY(x, z, L));
			}
		}
	}
	opaqueLo -= kBand;
	opaqueHi += kBand;
	m_r.SetCoverGhost(ghostAx, ghostAy, ghostAz, ghostCx, ghostCy, ghostCz, ghostHaveC, 0.f, ghostFocusY, 1, opaqueLo, opaqueHi);
	{
		m_r.SetFog(m_camDist * 1.4f, m_camDist * 4.2f + 18.f, .35f, e.fog);
		float amb = e.amb;
		int hr = TacHour(m_b.weather);
		if (hr == HR_NIGHT || hr == HR_MOON || hr == HR_STAR) amb *= 0.92f;
		else if (hr == HR_DEEP) amb *= 0.88f;
		else if (hr == HR_ECLIPSE) amb *= 0.94f;
		else if (hr == HR_DUSK || hr == HR_DAWN) amb *= 0.97f;
		m_r.SetAmbient(e.ambSky, e.ambGnd, amb, e.hard);
		float sightXz[MAX_PARTY * 2];
		int sightN = 0;
		for (int i = 0; i < m_b.nUnits && sightN < MAX_PARTY; i++) {
			const Unit& u = m_b.u[i];
			if (!u.alive || u.team != TEAM_PLAYER) continue;
			sightXz[sightN * 2] = u.px;
			sightXz[sightN * 2 + 1] = u.pz;
			sightN++;
		}
		m_r.SetSight(sightXz, sightN, (float)TacSightTiles(m_b.weather));
		if (TacHasVar(m_b, TAC_VAR_VEIL)) m_r.SetVeilMask(1);
	}
	m_r.SetLight(HourLightDir(e.light, TacHour(m_b.weather)), m_camTarget, min(30.f, m_camDist * 1.35f + 6.f));
	int fadeAbove = -1, fadeX = -1, fadeZ = -1;
	{
		int fx = m_cx, fz = m_cz, fL = m_cLayer;
		if (enemyAct && ghostActor >= 0 && ghostActor < m_b.nUnits) {
			fx = (int)floorf(m_b.u[ghostActor].px);
			fz = (int)floorf(m_b.u[ghostActor].pz);
			fL = ghostFocusL;
		}
		if (Map::In(fx, fz)) {
			const Cell& cc = m_b.map.At(fx, fz);
			int n = CellLayN(cc);
			float y0 = m_b.map.WalkY(fx, fz, fL);
			for (int L = 0; L < n; L++) {
				if (L <= fL || !LayerOn(cc, L)) continue;
				if (m_b.map.WalkY(fx, fz, L) > y0 + 0.7f) {
					fadeAbove = fL; fadeX = fx; fadeZ = fz;
					break;
				}
			}
		}
	}
	float fadeY = -999.f;
	if (fadeAbove >= 0 && Map::In(fadeX, fadeZ)) fadeY = m_b.map.WalkY(fadeX, fadeZ, fadeAbove);
	m_r.SetFadeAbove(fadeAbove, fadeX, fadeZ, fadeY);
	auto nearCam = [&](const Unit& u) -> BOOL {
		int ui = (int)(&u - m_b.u);
		if (ui >= 0 && ui < m_b.nUnits && (ui == m_cur || ui == m_hoverUnit)) return TRUE;
		int sp = UnitSpan(u);
		if (sp < 1) sp = 1;
		if (sp > 4) sp = 4;
		return m_r.InView(v3(u.px, u.py + .7f * (float)sp, u.pz), 2.4f * (float)sp);
	};
	auto foeGone = [&](int i) -> BOOL {
		if (FieldHides(i)) return TRUE;
		const Unit& u = m_b.u[i];
		if (u.alive || u.team == TEAM_PLAYER) return FALSE;
		return m_dieT[i] < 0.f || m_dieT[i] > 1.15f;
	};
	// 上の階のキャラだけ半透明。下の階は床ごと残し、キャラも透かさない。
	auto offLayer = [&](int i) -> BOOL {
		const Unit& u = m_b.u[i];
		if (i == m_cur) return FALSE;
		if (m_phase == PH_ACTION || m_phase == PH_INTRO || m_phase == PH_OVER) return FALSE;
		if (u.py <= opaqueHi + 0.08f) return FALSE;
		float fx = ghostHaveC ? ghostCx : ghostAx;
		float fy = ghostHaveC ? ghostCy : ghostAy;
		float fz = ghostHaveC ? ghostCz : ghostAz;
		float dx = u.px - fx, dz = u.pz - fz;
		BOOL nearXZ = dx * dx + dz * dz <= 18.f * 18.f;
		if (nearXZ) return TRUE;
		float dU = (u.px - camEye.x) * camFwd.x + (u.py - camEye.y) * camFwd.y + (u.pz - camEye.z) * camFwd.z;
		float dF = (fx - camEye.x) * camFwd.x + (fy - camEye.y) * camFwd.y + (fz - camEye.z) * camFwd.z;
		if (dU >= dF - 0.12f) return FALSE;
		float ox = camEye.x + camFwd.x * dU - u.px;
		float oy = camEye.y + camFwd.y * dU - u.py;
		float oz = camEye.z + camFwd.z * dU - u.pz;
		if (ox * ox + oy * oy + oz * oz > 3.8f * 3.8f) return FALSE;
		return TRUE;
	};
	for (int i = 0; i < m_b.nUnits; i++) {
		if (foeGone(i) || (m_b.u[i].team != TEAM_PLAYER && m_b.u[i].dissolve >= 1.f) || !nearCam(m_b.u[i])) continue;
		ActorPose(m_act[i], m_lib, m_r);
	}
	float shR = min(30.f, m_camDist * 1.35f + 6.f);
	auto inLight = [&](const Unit& u) -> BOOL {
		int sp = UnitSpan(u);
		if (sp < 1) sp = 1;
		float dx = u.px - m_camTarget.x, dz = u.pz - m_camTarget.z;
		float lim = shR + (float)sp + 3.f;
		return dx * dx + dz * dz <= lim * lim;
	};
	BOOL seeGround = ViewShowsGround();
	if (seeGround) {
	m_r.BeginShadowPass();
	m_r.DrawTerrain();
	{
		int model[MAX_UNITS], ava[MAX_UNITS], cup[MAX_UNITS], n = 0;
		for (int i = 0; i < m_b.nUnits && n < MAX_UNITS; i++) {
			if (foeGone(i) || (m_b.u[i].team != TEAM_PLAYER && m_b.u[i].dissolve >= .5f) || !nearCam(m_b.u[i]) || !inLight(m_b.u[i])) continue;
			const Actor& a = m_act[i];
			if (a.avatar <= 0 || a.model < 0) continue;
			model[n] = a.model; ava[n] = a.avatar; cup[n] = a.bust; n++;
		}
		int pend = m_r.CountPendingAvatars(n, model, ava, cup);
		m_r.BeginAvaBatch(pend > 0 ? pend : 1);
	}
	m_r.BeginInstBatch();
	{
		int fed = 0;
		for (int i = 0; i < m_b.nUnits; i++) {
			const Unit& u = m_b.u[i];
			if (foeGone(i) || (u.team != TEAM_PLAYER && u.dissolve >= .5f) || !nearCam(u) || !inLight(u)) continue;
			if (m_warpOn && i == m_warpUi && m_warpT >= 0.46f && m_warpT < 0.66f) continue;
			DrawParams dp;
			if (offLayer(i)) dp.tint = 0x55FFFFFF;
			V3 sp = AilmentPos(m_act[i], ActorPos(i));
			M4 uw = ActorWorld(m_act[i], sp, ActorFace(i));
			if (m_warpOn && i == m_warpUi) {
				float u01 = (m_warpT < 0.46f) ? Clampf(m_warpT / 0.46f, 0.f, 1.f) : (1.f - Clampf((m_warpT - 0.66f) / 0.42f, 0.f, 1.f));
				float sx = max(0.08f, 1.f - 0.90f * u01), sy = 1.f + 0.72f * u01;
				uw = MMul(uw, MMul(MMul(MTrans(-sp.x, -sp.y, -sp.z), MScale(sx, sy, sx)), MTrans(sp.x, sp.y, sp.z)));
			}
			ActorDraw(m_r, m_lib, m_act[i], uw, dp, m_act[i].poseHold == 3 ? 0.f : m_time);
			// 影は深度だけ。数人ずつ出すと、残りをCPUが組むあいだGPUが影を描ける。絵は同じ。
			if ((++fed & 3) == 0) m_r.FeedInst();
		}
	}
	m_r.EndInstBatch();
	}
	{
		V3 look = m_camTarget + v3(0, .4f, 0);
		float refY = (floodOn && m_eye.y > floodSurfY + 0.25f) ? floodSurfY : m_camTarget.y;
		// 奈落だけを見ているときは、床も水面も反射をサンプルしない。水没時は海面全体を映す。
		if ((seeGround || floodOn) && m_r.BeginReflectPass(refY, look)) {
			m_r.DrawTerrain();
			m_r.DrawSky(e.skyTop, e.skyBot, 0, 0);
			m_r.DrawWater();
			m_r.BeginInstBatch();
			{
				int fed = 0;
				for (int i = 0; i < m_b.nUnits; i++) {
					const Unit& u = m_b.u[i];
					if (foeGone(i) || (u.team != TEAM_PLAYER && u.dissolve >= 1.f) || !nearCam(u)) continue;
					if (m_warpOn && i == m_warpUi && m_warpT >= 0.46f && m_warpT < 0.66f) continue;
					DrawParams dp;
					dp.rim = u.team == TEAM_PLAYER ? .35f : .45f;
					dp.dissolve = (u.team == TEAM_PLAYER) ? 0.f : u.dissolve;
					V3 drawPos = AilmentPos(m_act[i], ActorPos(i));
					M4 uw = ActorWorld(m_act[i], drawPos, ActorFace(i));
					if (m_warpOn && i == m_warpUi) {
						float u01 = (m_warpT < 0.46f) ? Clampf(m_warpT / 0.46f, 0.f, 1.f) : (1.f - Clampf((m_warpT - 0.66f) / 0.42f, 0.f, 1.f));
						float sx = max(0.08f, 1.f - 0.90f * u01), sy = 1.f + 0.72f * u01;
						uw = MMul(uw, MMul(MMul(MTrans(-drawPos.x, -drawPos.y, -drawPos.z), MScale(sx, sy, sx)), MTrans(drawPos.x, drawPos.y, drawPos.z)));
					}
					ActorDraw(m_r, m_lib, m_act[i], uw, dp, m_act[i].poseHold == 3 ? 0.f : m_time);
					// 反射の不透明だけ先に出す。半透明は列に残る。
					if ((++fed & 3) == 0) m_r.FeedInst();
				}
			}
			m_r.EndInstBatch();
			m_r.EndReflectPass();
		}
	}
	m_r.BeginMainPass();
	{
		for (int i = 0; i < m_b.nUnits; i++) {
			const Unit& u = m_b.u[i];
			if (!u.alive && u.team != TEAM_PLAYER && u.dissolve > 0.2f) continue;
			int x = (int)floorf(u.px), z = (int)floorf(u.pz);
			if (!Map::In(x, z)) continue;
			int tt = m_b.map.At(x, z).t;
			BOOL floodWet = TacFloodWet(m_b, x, z, u.deck);
			if (tt != T_WATER && tt != T_LAVA && !floodWet) { m_ripSeenT[i] = -100.f; continue; }
			float dx = u.px - m_ripSeen[i][0], dz = u.pz - m_ripSeen[i][1];
			float since = m_time - m_ripSeenT[i];
			BOOL walk = (m_phase == PH_MOVING || m_phase == PH_E_MOVE) && m_moveUnit == i;
			float need = walk ? 0.16f : 0.34f;
			float gap = walk ? 0.09f : 0.42f;
			if (m_ripSeenT[i] < -50.f || dx * dx + dz * dz > need * need || since > gap) {
				int s = m_ripHead % TAC_RIPN;
				m_ripHead++;
				m_rip[s][0] = u.px;
				m_rip[s][1] = m_time;
				m_rip[s][2] = u.pz;
				m_rip[s][3] = walk ? 1.35f : (tt == T_LAVA ? 0.75f : 0.7f);
				m_ripSeen[i][0] = u.px;
				m_ripSeen[i][1] = u.pz;
				m_ripSeenT[i] = m_time;
			}
		}
		m_r.SetLiquidRipples(&m_rip[0][0], TAC_RIPN);
	}
	if (seeGround) m_r.DrawTerrain();
	m_r.DrawSky(e.skyTop, e.skyBot, 0, 0);
	if (seeGround) m_r.DrawWater();
	if (seeGround) m_r.DrawTerrainGhost();
	BuildOverlayQuads();
	m_r.DrawOverlayQuads(m_ovQuads.data(), m_ovQuads.size(), 0);
	// カーソル
	BOOL showCursor = m_cursorValid && (m_phase == PH_P_MOVE || m_phase == PH_P_TARGET || m_phase == PH_P_SKILLTARGET || m_phase == PH_P_SHOVE);
	if (showCursor) {
		DWORD cc = RGBA8(255, 255, 255, 230);
		if (m_phase == PH_P_MOVE) {
			BOOL ok = ReachCanStopLayer(m_reach, m_cx, m_cz, m_cLayer) || m_pathN > 1 || (m_cur >= 0 && m_cx == m_b.u[m_cur].x && m_cz == m_b.u[m_cur].z && m_cLayer == m_b.u[m_cur].deck);
			int t = m_b.UnitAt(m_cx, m_cz, m_cLayer);
			if (m_cur >= 0 && ChestInRange(m_cur, m_cx, m_cz)) cc = RGBA8(255, 210, 70, 255);
			else if (t >= 0 && m_cur >= 0 && m_b.u[t].team != m_b.u[m_cur].team && (m_pathN > 1 || CanTarget(m_cur, t, -1))) cc = RGBA8(255, 200, 80, 255);
			else if (!ok) cc = RGBA8(255, 70, 60, 230);
			else cc = RGBA8(140, 230, 255, 255);
		} else {
			int t = m_b.UnitAt(m_cx, m_cz, m_cLayer);
			if (t < 0 && m_phase == PH_P_SKILLTARGET && m_cmdSkill >= 0 && SkillInfo(m_cmdSkill).effect == EF_RAISE)
				t = CorpseAt(m_b, m_cx, m_cz);
			BOOL ok = m_cur >= 0 && (m_phase == PH_P_TARGET ? CanTarget(m_cur, t, -1) : (m_cmdSkill >= 0 && (SkillInfo(m_cmdSkill).rMax == 0 || CanTarget(m_cur, t, m_cmdSkill))));
			cc = ok ? RGBA8(255, 210, 80, 255) : RGBA8(255, 70, 60, 230);
		}
		VtxS cq[96];
		int cqn = 0;
		const Map& m = m_b.map;
		const Cell& c = m.At(m_cx, m_cz);
		int ly = m_cLayer;
		int kind = ly > 0 ? 2 : 0;
		if (kind == 0 && (c.t == T_WATER || c.t == T_LAVA)) { kind = 1; ly = (int)c.t; }
		float mid = TacVisY(m, m_cx, m_cz, m_cx + 0.5f, m_cz + 0.5f, kind, ly);
		float base = m.WalkY(m_cx, m_cz, m_cLayer);
		float grow = .04f * sinf(m_time * 6.f);
		float x0 = m_cx - grow, x1 = m_cx + 1.f + grow, z0 = m_cz - grow, z1 = m_cz + 1.f + grow;
		const int N = 4;
		static const int ord[6] = { 0, 1, 2, 0, 2, 3 };
		for (int j = 0; j < N; j++) for (int i = 0; i < N; i++) {
			float u0 = (float)i / N, u1 = (float)(i + 1) / N;
			float v0 = (float)j / N, v1 = (float)(j + 1) / N;
			float xa[4] = { x0 + (x1 - x0) * u0, x0 + (x1 - x0) * u0, x0 + (x1 - x0) * u1, x0 + (x1 - x0) * u1 };
			float za[4] = { z0 + (z1 - z0) * v0, z0 + (z1 - z0) * v1, z0 + (z1 - z0) * v1, z0 + (z1 - z0) * v0 };
			float uvx[4] = { u0, u0, u1, u1 };
			float uvy[4] = { v0, v1, v1, v0 };
			for (int k = 0; k < 6; k++) {
				int s = ord[k];
				VtxS v;
				v.p[0] = xa[s];
				v.p[1] = base + (TacVisY(m, m_cx, m_cz, xa[s], za[s], kind, ly) - mid) + 0.04f;
				{
					float top = m_r.SolidTop(xa[s], za[s]);
					if (top > v.p[1] && top < v.p[1] + 0.28f) v.p[1] = top + 0.03f;
				}
				v.p[2] = za[s];
				v.n[0] = 0; v.n[1] = 1; v.n[2] = 0;
				v.uv[0] = uvx[s]; v.uv[1] = uvy[s];
				v.c = cc;
				cq[cqn++] = v;
			}
		}
		m_r.DrawOverlayQuads(cq, cqn, 1);
	}
	auto hueCycle = [](float t) -> DWORD {
		float h = t - floorf(t);
		float x = h * 6.f;
		int k = (int)x;
		if (k < 0) k = 0;
		if (k > 5) k = 5;
		float f = x - (float)k;
		float r = 1.f, g = 0.f, b = 0.f;
		switch (k) {
		case 0: r = 1.f; g = f; b = 0.f; break;
		case 1: r = 1.f - f; g = 1.f; b = 0.f; break;
		case 2: r = 0.f; g = 1.f; b = f; break;
		case 3: r = 0.f; g = 1.f - f; b = 1.f; break;
		case 4: r = f; g = 0.f; b = 1.f; break;
		default: r = 1.f; g = 0.f; b = 1.f - f; break;
		}
		float w = 0.22f + 0.18f * sinf(t * 4.2f);
		r = r + (1.f - r) * w;
		g = g + (1.f - g) * w;
		b = b + (1.f - b) * w;
		return RGBA8((int)(r * 255.f), (int)(g * 255.f), (int)(b * 255.f), 255);
	};
	BYTE mark[MAX_UNITS];
	BYTE link[MAX_UNITS];
	memset(mark, 0, sizeof(mark));
	memset(link, 0, sizeof(link));
	if ((m_phase == PH_P_TARGET || m_phase == PH_P_SKILLTARGET) && m_cur >= 0 && m_cur < m_b.nUnits && CursorInAttackRange()) {
		if (m_phase == PH_P_SKILLTARGET && m_cmdSkill >= 0) {
			int tg[MAX_UNITS];
			int ax = m_cx, az = m_cz;
			if (SkillInfo(m_cmdSkill).rMax == 0) { ax = m_b.u[m_cur].x; az = m_b.u[m_cur].z; }
			int n = SkillTargets(m_b, m_cur, m_cmdSkill, ax, az, tg, MAX_UNITS);
			for (int k = 0; k < n; k++) if (tg[k] >= 0 && tg[k] < MAX_UNITS) mark[tg[k]] = 1;
			MarkJoiners(m_b, m_cur, m_cmdSkill, ax, az, m_cLayer, link);
		} else {
			int t = m_b.UnitAt(m_cx, m_cz, m_cLayer);
			if (t >= 0 && CanTarget(m_cur, t, -1)) mark[t] = 1;
			if (t >= 0) MarkJoiners(m_b, m_cur, -1, m_cx, m_cz, m_cLayer, link);
		}
	}
	// 足元リング。敵は未発見でも出す。今見ている床と違う階は半透明で、床に隠さない。
	m_r.BeginInstBatch();
	for (int i = 0; i < m_b.nUnits; i++) {
		const Unit& u = m_b.u[i];
		if (!u.alive && u.team != TEAM_PLAYER) continue;
		if (u.team != TEAM_PLAYER && u.dissolve >= 1.f) continue;
		int sp = UnitSpan(u);
		if (sp < 1) sp = 1;
		if (sp > 5) sp = 5;
		BOOL onScreen = (i == m_cur || i == m_hoverUnit)
			|| m_r.InView(v3(u.px, u.py + 0.15f, u.pz), 4.f * (float)sp)
			|| nearCam(u);
		if (!onScreen) continue;
		BOOL turnMark = TurnGlowOn(m_phase, m_cur, i, u);
		DrawParams rp;
		rp.noTess = 1;
		rp.emissive = turnMark ? 2.2f : .6f;
		rp.rim = 0;
		float pulse = turnMark ? .88f + .12f * sinf(m_time * 6.f) : .5f;
		DWORD tc = u.team == TEAM_PLAYER ? RGBA8(90, 170, 255, (int)(255 * pulse * (turnMark ? 1.f : .55f))) : RGBA8(255, 80, 70, (int)(255 * pulse * (turnMark ? 1.f : .55f)));
		if (u.boss) tc = RGBA8(255, 200, 60, (int)(255 * pulse * (turnMark ? 1.f : .7f)));
		else if (UnitIsHumanFoe(u)) tc = RGBA8(210, 90, 255, (int)(255 * pulse * (turnMark ? 1.f : .7f)));
		else if (UnitIsLucky(u)) tc = RGBA8(70, 220, 255, (int)(255 * pulse * (turnMark ? 1.f : .7f)));
		if (!u.alive) {
			float k = 0.62f + 0.22f * (0.5f + 0.5f * sinf(m_time * 2.3f + (float)i));
			tc = RGBA8(70, 140, 230, (int)(210 * k));
			pulse = k;
			rp.emissive = 1.05f;
		}
		if (mark[i]) {
			tc = hueCycle(m_time * 0.42f + (float)i * 0.07f);
			pulse = 1.f;
			rp.emissive = 2.8f;
		}
		float focusY = ghostHaveC ? ghostCy : ghostFocusY;
		BOOL otherFloor = FALSE;
		if (u.alive && m_phase != PH_ACTION && m_phase != PH_INTRO && m_phase != PH_OVER)
			otherFloor = fabsf(u.py - focusY) > 1.05f;
		if (otherFloor) {
			int a = ((tc >> 24) & 255) * 50 / 100;
			if (a < 96) a = 96;
			tc = (tc & 0x00FFFFFF) | ((DWORD)a << 24);
			rp.emissive = max(rp.emissive, 0.85f);
			m_r.SetDepthWant(FALSE);
		}
		rp.tint = tc;
		rp.mode = 9.f;
		float s = turnMark ? 1.14f + .08f * sinf(m_time * 6.f) : (!u.alive ? 0.98f : .85f);
		float sc = s * (float)sp * 0.92f;
		V3 g = v3(u.px, u.py + .05f, u.pz);
		m_r.DrawStatic(m_lib.ring, MMul(MMul(MScale(sc, 1, sc), MRotY(m_time * (turnMark ? 1.8f : .3f))), MTrans(g.x, g.y, g.z)), rp);
		if (turnMark) {
			DrawParams hp = rp;
			hp.emissive = 1.15f;
			int ha = (int)(90 + 40 * (0.5f + 0.5f * sinf(m_time * 6.f)));
			if (otherFloor && ha > 120) ha = 120;
			hp.tint = (tc & 0x00FFFFFF) | ((DWORD)ha << 24);
			float hs = sc * 1.28f;
			m_r.DrawStatic(m_lib.ring, MMul(MMul(MScale(hs, 1, hs), MRotY(-m_time * 1.1f)), MTrans(g.x, g.y + 0.01f, g.z)), hp);
		}
		if (otherFloor) m_r.SetDepthWant(TRUE);
	}
	m_r.EndInstBatch();
	if (m_lib.pyr.vb) {
		m_r.BeginInstBatch();
		for (int i = 0; i < m_b.nUnits; i++) {
			const Unit& u = m_b.u[i];
			int mine = (i == m_cur && u.alive && u.team == TEAM_PLAYER);
			int join = link[i] && !mine;
			int show = mine || mark[i] || join;
			if (!show) continue;
			if (u.team != TEAM_PLAYER && u.dissolve >= 1.f) continue;
			int sp = UnitSpan(u);
			if (sp < 1) sp = 1;
			BOOL onScreen = (i == m_cur || i == m_hoverUnit)
				|| m_r.InView(v3(u.px, u.py + 0.8f, u.pz), 4.f * (float)sp)
				|| nearCam(u);
			if (!onScreen) continue;
			float hh = m_act[i].height > 0.4f ? m_act[i].height : 1.3f;
			float bob = sinf(m_time * 4.2f + (float)i * 0.7f) * 0.06f;
			float spin = m_time * (join ? 1.15f : (mine ? 1.7f : 2.6f));
			float sc = (join ? 0.46f : (mine ? 0.5f : 0.62f)) * (0.92f + 0.08f * sinf(m_time * 6.f + (float)i));
			DrawParams mp;
			mp.noTess = 1;
			mp.twoSided = 1;
			mp.rim = 0;
			mp.emissive = join ? 2.4f : (mine ? 2.6f : 3.2f);
			if (join) {
				float p = 0.5f + 0.5f * sinf(m_time * 5.f + (float)i);
				mp.tint = RGBA8((int)(150.f + 40.f * p), 255, (int)(210.f + 40.f * p), 255);
			} else if (!mine) mp.tint = hueCycle(m_time * 0.42f + (float)i * 0.07f);
			else {
				float p = 0.5f + 0.5f * sinf(m_time * 6.f + (float)i);
				mp.tint = RGBA8(255, (int)(168.f + 70.f * p), (int)(40.f + 190.f * p), 255);
			}
			float focusY = ghostHaveC ? ghostCy : ghostFocusY;
			BOOL otherFloor = FALSE;
			if (u.alive && m_phase != PH_ACTION && m_phase != PH_INTRO && m_phase != PH_OVER)
				otherFloor = fabsf(u.py - focusY) > 1.05f;
			if (otherFloor) m_r.SetDepthWant(FALSE);
			V3 g = v3(u.px, u.py + hh + 0.06f + bob, u.pz);
			const GpuMesh& shape = (join && m_lib.sq.vb) ? m_lib.sq : m_lib.pyr;
			m_r.DrawStatic(shape, MMul(MMul(MScale(sc, join ? sc * 0.55f : sc * 0.85f, sc), MRotY(spin)), MTrans(g.x, g.y, g.z)), mp);
			if (otherFloor) m_r.SetDepthWant(TRUE);
		}
		m_r.EndInstBatch();
	}
	for (int pass = 0; pass < 2; pass++) {
		if (pass == 1) m_r.BeginInstBatch();
		int fed = 0;
		for (int i = 0; i < m_b.nUnits; i++) {
			const Unit& u = m_b.u[i];
			BOOL ghost = offLayer(i);
			if ((pass == 0) != ghost) continue;
			if (foeGone(i) || (u.team != TEAM_PLAYER && u.dissolve >= 1.f) || !nearCam(u)) continue;
			DrawParams dp;
			dp.outline = .013f;
			if (u.team == TEAM_ENEMY && u.alert == 2) dp.tint = RGBA8(255, 176, 72);
			else if (!u.alert && u.team == TEAM_ENEMY) dp.tint = RGBA8(150, 160, 190);
			dp.dissolve = (u.team == TEAM_PLAYER) ? 0.f : u.dissolve;
			dp.flash = u.flash;
			dp.rim = u.team == TEAM_PLAYER ? .35f : .45f;
			if (floodOn && u.py < floodSurfY - 0.1f) dp.rim += .24f;
			if (TacHasVar(m_b, TAC_VAR_RAGE) && u.team == TEAM_ENEMY && u.alive) {
				float p = 0.5f + 0.5f * sinf(m_time * 6.f + (float)i);
				dp.tint = RGBA8(255, (int)(58 + 48 * p), 32);
				dp.rim = 1.35f;
				dp.emissive = 0.95f + 0.50f * p;
				dp.outline = max(dp.outline, 0.022f);
				dp.outlineColor = RGBA8(255, 48, 24);
			}
			if (!u.alive && u.team == TEAM_PLAYER) {
				dp.tint = RGBA8(176, 196, 222);
				dp.rim = .22f;
				dp.emissive = .08f;
			}
			if (m_hoverUnit == i && m_phase != PH_ACTION) dp.rim = .9f;
			if ((m_phase == PH_P_TARGET || m_phase == PH_P_SKILLTARGET) && m_cur >= 0 && CanTarget(m_cur, i, m_phase == PH_P_TARGET ? -1 : m_cmdSkill))
				dp.flash = max(dp.flash, .25f + .2f * sinf(m_time * 7.f));
			// カットシーン中は予測解決済みの u.* ではなく、着弾まで据え置く m_visAil を使う。
			// （入った瞬間に死亡／凍結モーションになるのを防ぐ。着弾で SeqImpact が更新する）
			VisAil vt = (m_phase == PH_ACTION) ? m_visAil[i] : VisAil{};
			if (m_phase != PH_ACTION) {
				vt.poison = u.poison; vt.slow = u.slow; vt.defDown = u.defDown;
				vt.sleep = u.sleep; vt.confuse = u.confuse; vt.stun = u.stun; vt.freeze = u.freeze;
				vt.burn = u.burn; vt.bleed = u.bleed; vt.blind = u.blind; vt.silence = u.silence;
			}
			int blendEl = (m_ailBlend[i] > 0.f) ? m_ailBlendEl[i] : 0;
			float blendK = Clampf(m_ailBlend[i] / 1.05f, 0.f, 1.f);
			if (u.alive && (m_phase != PH_ACTION || m_dispHp[i] > 0.5f)) {
				auto applyAilTint = [&](int freeze, int burn, int poison, int bleed, int silence, int blind, int slow, int confuse) {
					if (freeze > 0) {
						dp.tint = RGBA8(225, 242, 255);
						dp.flash = 0.84f;
						dp.emissive = 0.65f;
						dp.rim = 0.15f;
					} else if (burn > 0) {
						dp.tint = RGBA8(255, 110, 28);
						dp.emissive = 1.25f;
						dp.flash = max(dp.flash, 0.12f + 0.08f * sinf(m_time * 14.f));
						dp.rim = 1.f;
					} else if (poison > 0) {
						dp.tint = RGBA8(150, 255, 90);
						dp.emissive = 0.45f;
						dp.rim = 0.7f;
					} else if (bleed > 0) {
						dp.tint = RGBA8(255, 70, 70);
						dp.emissive = 0.35f;
					} else if (silence > 0) {
						dp.tint = RGBA8(190, 140, 255);
						dp.emissive = 0.4f;
					} else if (blind > 0) {
						dp.tint = RGBA8(70, 70, 80);
						dp.emissive = 0.05f;
					} else if (slow > 0) {
						dp.tint = RGBA8(170, 140, 90);
					} else if (confuse > 0) {
						dp.tint = RGBA8(230, 140, 255);
						dp.emissive = 0.25f;
					}
				};
				applyAilTint(vt.freeze, vt.burn, vt.poison, vt.bleed, vt.silence, vt.blind, vt.slow, vt.confuse);
				// 炎↔氷などの入れ替え中は旧属性の色を残してクロスフェード。
				if (blendK > 0.02f && blendEl > 0) {
					DWORD keep = dp.tint;
					float em = dp.emissive, fl = dp.flash, rm = dp.rim;
					if (blendEl == EL_FIRE) { dp.tint = RGBA8(255, 110, 28); dp.emissive = 1.25f; dp.rim = 1.f; }
					else if (blendEl == EL_ICE) { dp.tint = RGBA8(225, 242, 255); dp.emissive = 0.65f; dp.flash = 0.84f; dp.rim = 0.15f; }
					else if (blendEl == EL_POISON) { dp.tint = RGBA8(150, 255, 90); dp.emissive = 0.45f; }
					else if (blendEl == EL_THUNDER) { dp.tint = RGBA8(255, 236, 120); dp.emissive = 0.8f; }
					else if (blendEl == EL_DARK) { dp.tint = RGBA8(190, 140, 255); dp.emissive = 0.4f; }
					else if (blendEl == EL_EARTH) { dp.tint = RGBA8(230, 140, 255); dp.emissive = 0.25f; }
					auto lerpB = [](DWORD a, DWORD b, float t) -> DWORD {
						int ar = (a >> 0) & 255, ag = (a >> 8) & 255, ab = (a >> 16) & 255, aa = (a >> 24) & 255;
						int br = (b >> 0) & 255, bg = (b >> 8) & 255, bb = (b >> 16) & 255, ba = (b >> 24) & 255;
						int r = (int)(br + (ar - br) * t), g = (int)(bg + (ag - bg) * t), bl = (int)(bb + (ab - bb) * t), al = (int)(ba + (aa - ba) * t);
						return RGBA8(r, g, bl, al);
					};
					dp.tint = lerpB(keep, dp.tint, blendK);
					dp.emissive = em + (dp.emissive - em) * (1.f - blendK);
					dp.flash = fl + (dp.flash - fl) * (1.f - blendK);
					dp.rim = rm + (dp.rim - rm) * (1.f - blendK);
				}
			}
			if (TurnGlowOn(m_phase, m_cur, i, u)) {
				float glow = 0.5f + 0.5f * sinf(m_time * 4.4f);
				dp.rim = max(dp.rim, 0.95f + 0.35f * glow);
				dp.emissive = max(dp.emissive, 0.32f + 0.22f * glow);
				dp.flash = max(dp.flash, 0.07f + 0.06f * glow);
				dp.outline = max(dp.outline, 0.022f);
				dp.outlineColor = u.team == TEAM_PLAYER ? RGBA8(130, 210, 255) : (u.boss ? RGBA8(255, 220, 120) : RGBA8(255, 150, 130));
			}
			V3 drawPos = AilmentPos(m_act[i], ActorPos(i));
			if (m_seqCut && m_cutStage == 2 && u.flash > 0.4f && m_seqSkill >= 0 && SkillInfo(m_seqSkill).element == EL_THUNDER) {
				float j = sinf(m_time * 52.f + i * 2.1f);
				drawPos.x += j * 0.07f * u.flash;
				drawPos.z += cosf(m_time * 47.f + i) * 0.05f * u.flash;
				dp.tint = RGBA8(255, 244, 160);
				dp.emissive = max(dp.emissive, 0.9f);
				dp.flash = 1.f;
			}
			if (!ghost && u.deck > 0) drawPos.y += 0.04f;
			if (m_warpOn && i == m_warpUi && m_warpT >= 0.46f && m_warpT < 0.66f) continue;
			M4 uWorld = ActorWorld(m_act[i], drawPos, ActorFace(i));
			if (m_warpOn && i == m_warpUi) {
				float u01 = (m_warpT < 0.46f) ? Clampf(m_warpT / 0.46f, 0.f, 1.f) : (1.f - Clampf((m_warpT - 0.66f) / 0.42f, 0.f, 1.f));
				float sx = max(0.08f, 1.f - 0.90f * u01), sy = 1.f + 0.72f * u01;
				uWorld = MMul(uWorld, MMul(MMul(MTrans(-drawPos.x, -drawPos.y, -drawPos.z), MScale(sx, sy, sx)), MTrans(drawPos.x, drawPos.y, drawPos.z)));
				dp.emissive = max(dp.emissive, 0.45f + 0.85f * u01);
				dp.flash = max(dp.flash, 0.35f * u01);
			}
			if (ghost) {
				dp.tint = (dp.tint & 0x00FFFFFF) | 0x60000000;
				m_r.SetDepthTest(FALSE);
			}
			ActorDraw(m_r, m_lib, m_act[i], uWorld, dp, m_act[i].poseHold == 3 ? 0.f : m_time);
			BOOL showIce = (m_phase == PH_ACTION ? vt.freeze > 0 : u.freeze > 0) && (m_phase != PH_ACTION || m_dispHp[i] > 0.5f);
			if (u.alive && showIce && m_lib.ice.vb) {
				DrawParams ip;
				ip.noTess = 1;
				ip.tint = RGBA8(236, 248, 255, 210);
				ip.emissive = 0.75f;
				ip.twoSided = 1;
				ip.outline = 0.02f;
				ip.outlineColor = RGBA8(255, 255, 255);
				float h = m_act[i].height > 0.4f ? m_act[i].height : 1.3f;
				int spn = UnitSpan(u);
				float wide = max(h * 0.95f, (float)spn * 0.9f);
				m_r.DrawStatic(m_lib.ice, MMul(MMul(MScale(wide, h * 1.15f, wide), MRotY(i * 0.35f)), MTrans(drawPos.x, drawPos.y, drawPos.z)), ip);
			}
			if (u.boss && u.alive) {
				DrawParams cp;
				cp.noTess = 1;
				cp.emissive = .6f;
				cp.outline = .008f;
				if (ghost) cp.tint = 0x60FFFFFF;
				V3 hp = drawPos + v3(0, m_act[i].height + .22f + sinf(m_time * 2.f) * .04f, 0);
				m_r.DrawStatic(m_lib.crown, MMul(MMul(MScale(.9f, .9f, .9f), MRotY(m_time)), MTrans(hp.x, hp.y, hp.z)), cp);
			} else if (UnitIsHumanFoe(u) && u.alive) {
				DrawParams lp;
				lp.noTess = 1;
				lp.emissive = 1.2f;
				lp.outline = .006f;
				lp.tint = ghost ? RGBA8(210, 90, 255, 160) : RGBA8(210, 90, 255);
				V3 hp = drawPos + v3(0, m_act[i].height + .18f + sinf(m_time * 3.f) * .04f, 0);
				m_r.DrawStatic(m_lib.orb, MMul(MMul(MScale(.2f, .2f, .2f), MRotY(m_time * 2.4f)), MTrans(hp.x, hp.y, hp.z)), lp);
			} else if (UnitIsLucky(u) && u.alive) {
				DrawParams lp;
				lp.noTess = 1;
				lp.emissive = 1.15f;
				lp.outline = .006f;
				lp.tint = ghost ? RGBA8(80, 230, 255, 160) : RGBA8(80, 230, 255);
				V3 hp = drawPos + v3(0, m_act[i].height + .18f + sinf(m_time * 3.f) * .04f, 0);
				m_r.DrawStatic(m_lib.orb, MMul(MMul(MScale(.2f, .2f, .2f), MRotY(m_time * 2.4f)), MTrans(hp.x, hp.y, hp.z)), lp);
			}
			if (ghost) m_r.SetDepthTest(TRUE);
			// 本体は先に出す。輪郭と半透明は列に残り、最後に今まで通りまとめて描く。
			if (pass == 1 && (++fed & 3) == 0) m_r.FeedInst();
		}
	}
	m_r.EndInstBatch();
	DrawDebris();
	DrawSpecialStage3D();
	DrawGimmickEffects();
	DrawFairyGhost();
	m_r.DrawParticles(m_parts.data(), m_parts.size());
	DrawCc0Props(m_parts.data(), m_parts.size(), NULL, 0);
	DrawGust();
	m_r.DrawWxGpu();
}

static void PushRibQuad(Buf<VtxP>& out, V3 a0, V3 a1, V3 b0, V3 b1, float r, float g, float b, float al0, float al1)
{
	if ((int)out.size() + 6 > 40960) return;
	VtxP v[4];
	v[0].p[0] = a0.x; v[0].p[1] = a0.y; v[0].p[2] = a0.z; v[0].u = 0.f; v[0].v = 0.5f; v[0].shape = 3.f;
	v[0].c[0] = r; v[0].c[1] = g; v[0].c[2] = b; v[0].c[3] = al0;
	v[1].p[0] = a1.x; v[1].p[1] = a1.y; v[1].p[2] = a1.z; v[1].u = 1.f; v[1].v = 0.5f; v[1].shape = 3.f;
	v[1].c[0] = r; v[1].c[1] = g; v[1].c[2] = b; v[1].c[3] = al0;
	v[2].p[0] = b1.x; v[2].p[1] = b1.y; v[2].p[2] = b1.z; v[2].u = 1.f; v[2].v = 0.5f; v[2].shape = 3.f;
	v[2].c[0] = r; v[2].c[1] = g; v[2].c[2] = b; v[2].c[3] = al1;
	v[3].p[0] = b0.x; v[3].p[1] = b0.y; v[3].p[2] = b0.z; v[3].u = 0.f; v[3].v = 0.5f; v[3].shape = 3.f;
	v[3].c[0] = r; v[3].c[1] = g; v[3].c[2] = b; v[3].c[3] = al1;
	out.push_back(v[0]); out.push_back(v[1]); out.push_back(v[2]);
	out.push_back(v[0]); out.push_back(v[2]); out.push_back(v[3]);
}

static void PushWaterQuad(Buf<VtxS>& out, V3 a, V3 b, V3 c, V3 d, V3 nrm, float u0, float v0, float u1, float v1, DWORD col)
{
	if ((int)out.size() + 6 > 262144) return;
	VtxS v[4];
	V3 pts[4] = { a, b, c, d };
	float us[4] = { u0, u0, u1, u1 }, vs[4] = { v0, v1, v1, v0 };
	for (int k = 0; k < 4; k++) {
		v[k].p[0] = pts[k].x; v[k].p[1] = pts[k].y; v[k].p[2] = pts[k].z;
		v[k].n[0] = nrm.x; v[k].n[1] = nrm.y; v[k].n[2] = nrm.z;
		v[k].uv[0] = us[k]; v[k].uv[1] = vs[k];
		v[k].c = col;
	}
	out.push_back(v[0]); out.push_back(v[1]); out.push_back(v[2]);
	out.push_back(v[0]); out.push_back(v[2]); out.push_back(v[3]);
}

void Game::DrawGimmickEffects()
{
	m_fxRib.clear();
	const Map& m = m_b.map;
	static const DWORD kWarpCol[8] = {
		RGBA8(255, 95, 95), RGBA8(95, 175, 255), RGBA8(255, 220, 75), RGBA8(95, 240, 140),
		RGBA8(210, 100, 255), RGBA8(95, 240, 240), RGBA8(255, 155, 60), RGBA8(255, 135, 195)
	};
	int hotWarp = -1;
	if (m_cursorValid && Map::In(m_cx, m_cz) && m.At(m_cx, m_cz).gimm == GM_WARP)
		hotWarp = m.At(m_cx, m_cz).gparam;
	if (m_warpOn) hotWarp = m_warpColor;

	float cx = m_camTarget.x, cz = m_camTarget.z;
	float maxR2 = (m_camDist * 1.65f + 12.f);
	maxR2 = min(38.f, maxR2);
	maxR2 *= maxR2;

	DrawParams rdp = {};
	rdp.noTess = 1;
	rdp.twoSided = 1;
	rdp.mode = 9.f;

	for (int z = 0; z < MAPN; z++) for (int x = 0; x < MAPN; x++) {
		const Cell& c = m.At(x, z);
		if (!c.gimm) continue;
		if (TacHasVar(m_b, TAC_VAR_VEIL) && !VeilShows(x, z)) continue;
		float px = x + 0.5f, pz = z + 0.5f;
		float dx = px - cx, dz = pz - cz;
		if (dx * dx + dz * dz > maxR2) continue;
		float py = m.WalkY(x, z, 0);

		if (c.gimm == GM_WARP) {
			int id = c.gparam & 7;
			DWORD wc = kWarpCol[id];
			float wr = (wc & 255) / 255.f, wg = ((wc >> 8) & 255) / 255.f, wb = ((wc >> 16) & 255) / 255.f;
			BOOL active = (hotWarp == (int)c.gparam);
			float boost = active ? 1.48f : 1.f;
			float spin = m_time * (active ? 8.2f : 4.8f) + id * 1.1f;
			float topH = (active ? 2.55f : 1.78f) + 0.12f * sinf(m_time * 3.4f + x + z);

			// 3本の半透明らせん竜巻リボン（下端は細く吸い込み、上端はロート状に広がる）
			for (int s = 0; s < 3; s++) {
				float baseAng = spin + s * 2.094395f;
				const int SEG = 11;
				V3 prev0 = v3(0, 0, 0), prev1 = v3(0, 0, 0);
				float prevA = 0.f;
				for (int k = 0; k <= SEG; k++) {
					float t = (float)k / (float)SEG;
					float rad = (0.12f + 0.46f * powf(t, 1.25f)) * (active ? 1.15f : 1.f);
					float ang = baseAng + t * 8.4f;
					float y = py + 0.04f + t * topH;
					float hw = (0.045f + 0.065f * sinf(t * 3.14159f)) * boost;
					V3 cen = v3(px + cosf(ang) * rad, y, pz + sinf(ang) * rad);
					V3 outDir = v3(cosf(ang) * 0.55f, 0.82f, sinf(ang) * 0.55f);
					V3 p0 = cen - outDir * hw;
					V3 p1 = cen + outDir * hw;
					float al = sinf(t * 3.14159f) * (active ? 0.62f : 0.42f);
					if (k > 0) PushRibQuad(m_fxRib, prev0, prev1, p0, p1, wr * 0.68f + 0.32f, wg * 0.68f + 0.32f, wb * 0.68f + 0.32f, prevA, al);
					prev0 = p0; prev1 = p1; prevA = al;
				}
			}
			// 地表の吸い込み気流（外周から中心へ渦巻きながら吸い込まれる4本のリボン）
			for (int s = 0; s < 4; s++) {
				float ph = fmodf(m_time * (active ? 2.2f : 1.35f) + s * 0.25f, 1.f);
				const int SEG = 6;
				V3 prev0 = v3(0, 0, 0), prev1 = v3(0, 0, 0);
				float prevA = 0.f;
				for (int k = 0; k <= SEG; k++) {
					float u = Clampf(ph - k * 0.085f, 0.f, 1.f);
					float r = 0.52f * (1.f - u) + 0.06f;
					float a = spin * 0.8f + s * 1.5708f + u * 3.6f;
					V3 cen = v3(px + cosf(a) * r, py + 0.045f + u * 0.16f, pz + sinf(a) * r);
					V3 side = v3(-sinf(a), 0.25f, cosf(a)) * 0.038f;
					float al = sinf(u * 3.14159f) * (active ? 0.55f : 0.36f);
					if (k > 0) PushRibQuad(m_fxRib, prev0, prev1, cen - side, cen + side, wr * 0.5f + 0.5f, wg * 0.5f + 0.5f, wb * 0.5f + 0.5f, prevA, al);
					prev0 = cen - side; prev1 = cen + side; prevA = al;
				}
			}
			if (m_lib.ring.vb) {
				for (int r = 0; r < 2; r++) {
					float ry = fmodf(m_time * (active ? 1.45f : 0.85f) + r * 0.5f, 1.f);
					float rsc = (0.22f + ry * 0.44f) * (active ? 1.15f : 1.f);
					rdp.emissive = 1.25f;
					rdp.tint = RGBA8((int)(wr * 180 + 75), (int)(wg * 180 + 75), (int)(wb * 180 + 75), (int)((1.f - ry) * (active ? 210 : 155)));
					m_r.DrawStatic(m_lib.ring, MMul(MMul(MScale(rsc, 0.035f, rsc), MRotY(spin * (r ? -1.2f : 1.2f))), MTrans(px, py + 0.06f + ry * topH * 0.78f, pz)), rdp);
				}
			}
		} else if (c.gimm == GM_HEAL) {
			float spin = m_time * 2.4f + (x + z) * 0.7f;
			for (int s = 0; s < 2; s++) {
				float baseAng = spin + s * 3.14159f;
				V3 prev0 = v3(0, 0, 0), prev1 = v3(0, 0, 0);
				float prevA = 0.f;
				for (int k = 0; k <= 8; k++) {
					float t = k / 8.f;
					float rad = 0.36f - t * 0.08f;
					float ang = baseAng + t * 4.2f;
					V3 cen = v3(px + cosf(ang) * rad, py + 0.05f + t * 1.15f, pz + sinf(ang) * rad);
					V3 up = v3(0, 0.048f, 0);
					float al = sinf(t * 3.14159f) * 0.42f;
					if (k > 0) PushRibQuad(m_fxRib, prev0, prev1, cen - up, cen + up, 0.38f, 1.f, 0.65f, prevA, al);
					prev0 = cen - up; prev1 = cen + up; prevA = al;
				}
			}
			if (m_lib.ring.vb) {
				float pulse = 0.36f + 0.05f * sinf(m_time * 3.2f + x);
				rdp.emissive = 1.1f;
				rdp.tint = RGBA8(110, 255, 175, 175);
				m_r.DrawStatic(m_lib.ring, MMul(MMul(MScale(pulse, 0.03f, pulse), MRotY(spin * 0.6f)), MTrans(px, py + 0.05f, pz)), rdp);
			}
		} else if (c.gimm == GM_MIGHT) {
			float spin = m_time * 3.6f + x * 0.5f;
			for (int s = 0; s < 4; s++) {
				float ang = spin + s * 1.5708f;
				float wave = 0.5f + 0.5f * sinf(m_time * 6.5f + s * 1.7f);
				V3 b0 = v3(px + cosf(ang - 0.16f) * 0.36f, py + 0.04f, pz + sinf(ang - 0.16f) * 0.36f);
				V3 b1 = v3(px + cosf(ang + 0.16f) * 0.36f, py + 0.04f, pz + sinf(ang + 0.16f) * 0.36f);
				V3 t0 = v3(px + cosf(ang - 0.05f) * 0.42f, py + 0.62f + wave * 0.48f, pz + sinf(ang - 0.05f) * 0.42f);
				V3 t1 = v3(px + cosf(ang + 0.05f) * 0.42f, py + 0.62f + wave * 0.48f, pz + sinf(ang + 0.05f) * 0.42f);
				PushRibQuad(m_fxRib, b0, b1, t0, t1, 1.f, 0.72f, 0.22f, 0.52f, 0.f);
			}
			if (m_lib.ring.vb) {
				rdp.emissive = 1.25f;
				rdp.tint = RGBA8(255, 195, 70, 190);
				m_r.DrawStatic(m_lib.ring, MMul(MMul(MScale(0.40f, 0.035f, 0.40f), MRotY(-spin)), MTrans(px, py + 0.055f, pz)), rdp);
			}
		} else if (c.gimm == GM_CHEST) {
			float pulse = 0.5f + 0.5f * sinf(m_time * 4.2f + x + z);
			for (int s = 0; s < 2; s++) {
				float ang = m_time * 1.4f + s * 1.5708f;
				V3 d0 = v3(cosf(ang) * 0.18f, 0, sinf(ang) * 0.18f);
				PushRibQuad(m_fxRib, v3(px, py + 0.18f, pz) - d0, v3(px, py + 0.18f, pz) + d0,
					v3(px, py + 1.05f + pulse * 0.22f, pz) - d0 * 0.45f, v3(px, py + 1.05f + pulse * 0.22f, pz) + d0 * 0.45f,
					1.f, 0.88f, 0.42f, 0.34f, 0.f);
			}
			if (m_lib.ring.vb) {
				rdp.emissive = 1.15f;
				rdp.tint = RGBA8(255, 215, 90, (int)(135 + 60 * pulse));
				m_r.DrawStatic(m_lib.ring, MMul(MMul(MScale(0.35f, 0.03f, 0.35f), MRotY(m_time * 1.8f)), MTrans(px, py + 0.05f, pz)), rdp);
			}
		} else if (c.gimm == GM_LEVER) {
			float pulse = fmodf(m_time * 1.1f + (x + z) * 0.13f, 1.f);
			if (m_lib.ring.vb) {
				rdp.emissive = 1.2f;
				rdp.tint = RGBA8(90, 240, 225, (int)((1.f - pulse) * 190));
				float sc = 0.20f + pulse * 0.28f;
				m_r.DrawStatic(m_lib.ring, MMul(MScale(sc, 0.03f, sc), MTrans(px, py + 0.06f + pulse * 0.35f, pz)), rdp);
			}
		} else if (c.gimm == GM_DROP) {
			float sh = sinf(m_time * 22.f + x * 3.f + z * 5.f) * 0.015f;
			for (int s = 0; s < 2; s++) {
				float ang = s * 1.5708f + 0.55f;
				V3 dir = v3(cosf(ang) * 0.42f, 0, sinf(ang) * 0.42f);
				V3 perp = v3(-sinf(ang) * 0.032f, 0, cosf(ang) * 0.032f);
				V3 c0 = v3(px + sh, py + 0.042f, pz - sh);
				PushRibQuad(m_fxRib, c0 - dir - perp, c0 - dir + perp, c0 + dir - perp, c0 + dir + perp, 1.f, 0.45f, 0.12f, 0.65f, 0.65f);
			}
		}
	}
	if (!m_fxRib.empty()) m_r.DrawRibbon(m_fxRib);
}

void Game::DrawSpecialStage3D()
{
	if (TacHasVar(m_b, TAC_VAR_VEIL)) VeilInvalidate();
	m_floodV.clear();
	m_fxRib.clear();
	const Map& m = m_b.map;
	const int inCut = (m_seqCut && m_cutStage >= 1 && m_cutStage <= 3);
	const M4 invScene = inCut ? MInverse(CutSceneXform()) : MIdent();
	const float cx = inCut ? m_cutAnchor.x : m_camTarget.x;
	const float cz = inCut ? m_cutAnchor.z : m_camTarget.z;
	float maxR = min(40.f, m_camDist * 1.75f + 14.f);
	if (inCut && maxR < 30.f) maxR = 30.f;
	const float maxR2 = maxR * maxR;
	auto unitMapPos = [&](int ui) -> V3 {
		if (inCut && CutFind(ui, NULL, NULL))
			return MXformPt(invScene, ActorPos(ui));
		return v3(m_b.u[ui].px, m_b.u[ui].py, m_b.u[ui].pz);
	};
	auto unitStagePos = [&](int ui) -> V3 {
		if (inCut && CutFind(ui, NULL, NULL))
			return ActorPos(ui);
		return v3(m_b.u[ui].px, m_b.u[ui].py, m_b.u[ui].pz);
	};

	// 1) 水没ステージ (TAC_VAR_FLOOD): 盤面全体を沈め、さらに水平線の彼方まで連続する大海原メッシュを GPU に保持して描く。
	if (TacHasVar(m_b, TAC_VAR_FLOOD) && m_b.stampedeLine > 0) {
		const BOOL spiral = MapIsSpiral(m);
		const float wy = TacFloodSurfaceY(m_b);
		unsigned key = m_b.map.seed ^ ((unsigned)m_b.stampedeLine * 0x9E3779B9u) ^ (spiral ? 0x85EBCA6Bu : 0x27D4EB2Fu);
		for (int z = 0; z < MAPN; z++) for (int x = 0; x < MAPN; x++) {
			const Cell& c = m.At(x, z);
			key = key * 16777619u ^ (unsigned)c.t ^ ((unsigned)c.h << 8) ^ ((unsigned)c.nLay << 24);
		}
		if (!m_r.FloodMeshReady(key)) {
			// α=132 は盤面上の透き通る戦術水面、α=255 は奈落・外洋の水平線へ続く深い海原（PSWater で滑らかに遷移）
			const DWORD clearCol = RGBA8(135, 195, 235, 132);
			const DWORD edgeCol = RGBA8(130, 190, 232, 232);
			const DWORD oceanCol = RGBA8(126, 186, 230, 255);
			m_floodV.clear();
			auto pushSea = [&](float x0, float x1, float z0, float z1, DWORD c00, DWORD c01, DWORD c11, DWORD c10) {
				V3 p00 = v3(x0, wy, z0), p01 = v3(x0, wy, z1), p11 = v3(x1, wy, z1), p10 = v3(x1, wy, z0);
				float u0 = x0 * 0.22f, v0 = z0 * 0.22f, u1 = x1 * 0.22f, v1 = z1 * 0.22f;
				VtxS vt[6];
				const V3 vp[6] = { p00, p01, p11, p00, p11, p10 };
				const float uu[6] = { u0, u0, u1, u0, u1, u1 };
				const float vv[6] = { v0, v1, v1, v0, v1, v0 };
				const DWORD cc[6] = { c00, c01, c11, c00, c11, c10 };
				for (int k = 0; k < 6; k++) {
					vt[k].p[0] = vp[k].x; vt[k].p[1] = vp[k].y; vt[k].p[2] = vp[k].z;
					vt[k].n[0] = 0.f; vt[k].n[1] = 1.f; vt[k].n[2] = 0.f;
					vt[k].uv[0] = uu[k]; vt[k].uv[1] = vv[k];
					vt[k].c = cc[k];
					m_floodV.push_back(vt[k]);
				}
			};
			auto cellClear = [&](int gx, int gz) -> DWORD {
				if (!Map::In(gx, gz)) return oceanCol;
				const Cell& c = m.At(gx, gz);
				if (c.t == T_VOID || c.t == T_CHASM) return edgeCol;
				return clearCol;
			};
			for (int z = 0; z < MAPN; z += 2) {
				for (int x = 0; x < MAPN; x += 2) {
					float x0 = (float)x, x1 = (float)(x + 2), z0 = (float)z, z1 = (float)(z + 2);
					DWORD c00 = cellClear(x, z);
					DWORD c01 = cellClear(x, min(MAPN - 1, z + 1));
					DWORD c11 = cellClear(min(MAPN - 1, x + 1), min(MAPN - 1, z + 1));
					DWORD c10 = cellClear(min(MAPN - 1, x + 1), z);
					pushSea(x0, x1, z0, z1, c00, c01, c11, c10);
				}
			}
			// 盤面の外側から水平線の向こう(-680..+744m)まで隙間なく広がる同心リング海原
			static const float ringIn[4] = { 0.f, -24.f, -96.f, -280.f };
			static const float ringOut[4] = { 24.f, 96.f, 280.f, 680.f };
			static const int ringSub[4] = { 16, 12, 8, 6 };
			for (int r = 0; r < 4; r++) {
				float ia = ringIn[r] <= 0.f ? ringIn[r] : -ringIn[r];
				(void)ia;
				float ax0 = (r == 0) ? 0.f : -ringOut[r - 1];
				float ax1 = (r == 0) ? (float)MAPN : ((float)MAPN + ringOut[r - 1]);
				float bx0 = -ringOut[r];
				float bx1 = (float)MAPN + ringOut[r];
				int sub = ringSub[r];
				DWORD inC = (r == 0) ? edgeCol : oceanCol;
				// 北帯(bx0..ax0) と 南帯(ax1..bx1)
				for (int s = 0; s < sub; s++) {
					float u0 = (float)s / (float)sub, u1 = (float)(s + 1) / (float)sub;
					float sx0 = bx0 + (bx1 - bx0) * u0, sx1 = bx0 + (bx1 - bx0) * u1;
					DWORD nIn0 = (sx0 >= 0.f && sx0 <= (float)MAPN) ? inC : oceanCol;
					DWORD nIn1 = (sx1 >= 0.f && sx1 <= (float)MAPN) ? inC : oceanCol;
					pushSea(sx0, sx1, bx0, ax0, oceanCol, nIn0, nIn1, oceanCol);
					pushSea(sx0, sx1, ax1, bx1, nIn0, oceanCol, oceanCol, nIn1);
				}
				// 西帯(bx0..ax0, z in ax0..ax1) と 東帯(ax1..bx1, z in ax0..ax1)
				for (int s = 0; s < sub; s++) {
					float v0 = (float)s / (float)sub, v1 = (float)(s + 1) / (float)sub;
					float sz0 = ax0 + (ax1 - ax0) * v0, sz1 = ax0 + (ax1 - ax0) * v1;
					pushSea(bx0, ax0, sz0, sz1, oceanCol, oceanCol, inC, inC);
					pushSea(ax1, bx1, sz0, sz1, inC, inC, oceanCol, oceanCol);
				}
			}
			m_r.UploadFloodMesh(key, m_floodV.data(), (int)m_floodV.size());
			m_floodV.clear();
		}
		m_r.DrawFloodMesh(RGBA8(52, 138, 205));
		// 水中に差し込む揺らめく光のカーテン（視界を遮らない淡いコースティクス筋）
		for (int b = 0; b < 8; b++) {
			float bx = cx + sinf(b * 2.399f + m_time * 0.08f) * 8.5f;
			float bz = cz + cosf(b * 1.732f - m_time * 0.06f) * 8.5f;
			float botY = Map::In((int)bx, (int)bz) ? m.WalkY((int)bx, (int)bz, 0) : (wy - 3.2f);
			if (botY >= wy - 0.5f) continue;
			float w = 0.45f + 0.14f * sinf(m_time * 1.5f + (float)b);
			PushRibQuad(m_fxRib, v3(bx - w, botY + 0.08f, bz), v3(bx + w, botY + 0.08f, bz),
				v3(bx - w * 1.4f + 0.5f, wy - 0.05f, bz - 0.3f), v3(bx + w * 1.4f + 0.5f, wy - 0.05f, bz - 0.3f),
				0.42f, 0.86f, 1.f, 0.04f, 0.14f);
		}
	} else m_r.DropFloodMesh();

	// 2) 津波ステージ (TAC_VAR_WAVE): 水平線の端から端まで迫り上がるカール構造の大津波ウォール＋白波泡シート
	if (m_wave > 0.f) {
		float prog = Clampf((1.65f - m_wave) / 1.65f, 0.f, 1.f);
		float front = -12.f + prog * (MAPN + 24.f);
		float wallH = 2.35f + m_waveH * 0.46f;
		float baseY = inCut ? m_cutAnchor.y : (m_camTarget.y - 1.2f);
		if (MapIsSpiral(m)) baseY = min(baseY, TacHToY(max(0, m_waveH - 2)));
		DWORD waveCol = RGBA8(95, 198, 255, 238);
		DWORD lipCol = RGBA8(168, 232, 255, 245);
		DWORD backCol = RGBA8(56, 138, 214, 216);
		int dir = m_waveDir & 3;
		auto mkPt = [&](float lat, float along, float y) -> V3 {
			if (dir == 0) return v3(along, y, lat);
			if (dir == 1) return v3(MAPN - along, y, lat);
			if (dir == 2) return v3(lat, y, along);
			return v3(lat, y, MAPN - along);
		};
		V3 fNrm = (dir == 0) ? v3(1, 0.25f, 0) : (dir == 1 ? v3(-1, 0.25f, 0) : (dir == 2 ? v3(0, 0.25f, 1) : v3(0, 0.25f, -1)));
		for (int s = -88; s < MAPN + 88; s += 4) {
			float s0 = (float)s, s1 = (float)(s + 4);
			float c0 = sinf(s0 * 0.22f + m_time * 6.4f) * 0.42f;
			float c1 = sinf(s1 * 0.22f + m_time * 6.4f) * 0.42f;
			V3 fBot0 = mkPt(s0, front + 1.9f + c0, baseY);
			V3 fBot1 = mkPt(s1, front + 1.9f + c1, baseY);
			V3 belly0 = mkPt(s0, front + 0.55f + c0, baseY + wallH * 0.62f);
			V3 belly1 = mkPt(s1, front + 0.55f + c1, baseY + wallH * 0.62f);
			V3 crest0 = mkPt(s0, front + 1.25f + c0, baseY + wallH);
			V3 crest1 = mkPt(s1, front + 1.25f + c1, baseY + wallH);
			V3 tail0 = mkPt(s0, front - 8.5f, baseY + wallH * 0.22f);
			V3 tail1 = mkPt(s1, front - 8.5f, baseY + wallH * 0.22f);
			PushWaterQuad(m_floodV, belly0, fBot0, fBot1, belly1, fNrm, 0.f, 0.f, 1.f, 0.6f, waveCol);
			PushWaterQuad(m_floodV, crest0, belly0, belly1, crest1, fNrm, 0.f, 0.6f, 1.f, 1.f, lipCol);
			PushWaterQuad(m_floodV, tail0, crest0, crest1, tail1, v3(0, 1, 0), s0 * 0.18f, 0.f, s1 * 0.18f, 1.f, backCol);
			PushRibQuad(m_fxRib, crest0 - v3(0, 0.22f, 0), crest0 + v3(0, 0.36f, 0), crest1 - v3(0, 0.22f, 0), crest1 + v3(0, 0.36f, 0),
				0.94f, 0.99f, 1.f, 0.85f, 0.85f);
		}
	}
	if (!m_floodV.empty()) {
		m_r.DrawWaterTris(m_floodV.data(), (int)m_floodV.size(), RGBA8(52, 138, 205));
		m_floodV.clear();
	}

	// 3) 凍土ステージ (TAC_VAR_FROST): 結晶氷床シート＋氷面を這う冷気ミスト帯
	if (TacHasVar(m_b, TAC_VAR_FROST)) {
		int sheets = 0;
		DWORD iceCol = RGBA8(236, 248, 255, 220);
		for (int z = 0; z < MAPN && sheets < 640; z++) for (int x = 0; x < MAPN && sheets < 640; x++) {
			if (!TacFrostAt(x, z)) continue;
			const Cell& c = m.At(x, z);
			int nL = CellLayN(c);
			int drawn = 0;
			float x0 = (float)x, x1 = (float)x + 1.f, z0 = (float)z, z1 = (float)z + 1.f;
			for (int L = 0; L < nL && drawn < 3 && sheets < 640; L++) {
				int tr = LayerTr(c, L);
				if (tr == T_VOID || tr == T_CHASM || tr == T_LAVA) continue;
				float y = m.WalkY(x, z, L) + 0.065f;
				PushWaterQuad(m_floodV, v3(x0, y, z0), v3(x0, y, z1), v3(x1, y, z1), v3(x1, y, z0),
					v3(0, 1, 0), x0 * 0.5f, z0 * 0.5f, x1 * 0.5f, z1 * 0.5f, iceCol);
				if (((x * 7 + z * 13) & 7) == 0 && ((x - cx) * (x - cx) + (z - cz) * (z - cz) <= maxR2)) {
					float drift = sinf(m_time * 1.1f + x * 0.7f + z * 0.5f) * 0.35f;
					PushRibQuad(m_fxRib, v3(x0 - 0.2f + drift, y + 0.03f, z0 + 0.5f), v3(x0 - 0.2f + drift, y + 0.34f, z0 + 0.5f),
						v3(x1 + 0.2f + drift, y + 0.03f, z0 + 0.5f), v3(x1 + 0.2f + drift, y + 0.34f, z0 + 0.5f),
						0.84f, 0.94f, 1.f, 0.18f, 0.04f);
				}
				drawn++;
				sheets++;
			}
		}
		if (!m_floodV.empty()) {
			m_r.DrawWaterTris(m_floodV.data(), (int)m_floodV.size(), iceCol);
			m_floodV.clear();
		}
	}

	// 4) 砂塵ステージ (TAC_VAR_DUST): 味方視界(4マス)外周を渦巻く多層砂嵐ウォール（視界内はクリアに保ち見やすさ両立）
	if (TacHasVar(m_b, TAC_VAR_DUST)) {
		for (int i = 0; i < m_b.nUnits; i++) {
			const Unit& u = m_b.u[i];
			if (!u.alive || u.team != TEAM_PLAYER) continue;
			V3 up = unitMapPos(i);
			if ((up.x - cx) * (up.x - cx) + (up.z - cz) * (up.z - cz) > maxR2) continue;
			for (int b = 0; b < 4; b++) {
				float baseA = m_time * (0.95f + b * 0.24f) + i * 1.7f + b * 1.5708f;
				V3 prev0 = v3(0, 0, 0), prev1 = v3(0, 0, 0);
				float prevAl = 0.f;
				for (int k = 0; k <= 12; k++) {
					float t = k / 12.f;
					float ang = baseA + t * 2.35f;
					float rad = 4.65f + b * 0.52f + sinf(ang * 3.f + m_time * 2.2f) * 0.28f;
					float wx = up.x + cosf(ang) * rad, wz = up.z + sinf(ang) * rad;
					float wy = Map::In((int)wx, (int)wz) ? m.WalkY((int)wx, (int)wz, 0) : up.y;
					V3 p0 = v3(wx, wy + 0.04f, wz);
					V3 p1 = v3(wx, wy + 1.75f + b * 0.38f, wz);
					float al = sinf(t * 3.14159f) * 0.24f;
					if (k > 0) PushRibQuad(m_fxRib, prev0, prev1, p0, p1, 0.88f, 0.73f, 0.46f, prevAl, al);
					prev0 = p0; prev1 = p1; prevAl = al;
				}
			}
		}
	}

	// 5) 幻覚ステージ (TAC_VAR_VEIL): 浸食境界に沿って揺らめく黄金蜃気楼カーテン
	if (TacHasVar(m_b, TAC_VAR_VEIL)) {
		for (int z = 1; z < MAPN - 1; z++) for (int x = 1; x < MAPN - 1; x++) {
			if (!VeilShows(x, z)) continue;
			float px = x + 0.5f, pz = z + 0.5f;
			if ((px - cx) * (px - cx) + (pz - cz) * (pz - cz) > maxR2) continue;
			BOOL border = !VeilShows(x - 1, z) || !VeilShows(x + 1, z) || !VeilShows(x, z - 1) || !VeilShows(x, z + 1);
			if (!border) continue;
			float py = m.WalkY(x, z, 0);
			float wv = 0.5f + 0.5f * sinf(m_time * 3.8f + x * 0.9f + z * 1.1f);
			PushRibQuad(m_fxRib, v3(x + 0.08f, py + 0.04f, pz), v3(x + 0.08f, py + 0.88f + wv * 0.52f, pz),
				v3(x + 0.92f, py + 0.04f, pz), v3(x + 0.92f, py + 0.88f + wv * 0.52f, pz),
				1.f, 0.84f, 0.44f, 0.36f, 0.06f);
		}
	}

	// 6) 憤怒(RAGE) / 包囲(RING) / ボス(BOSS) / 双頭(TWIN) — 複合マップでも排他せずすべて同時描画・カットシーン対応
	if (TacHasVar(m_b, TAC_VAR_RAGE) || TacHasVar(m_b, TAC_VAR_RING) || TacHasVar(m_b, TAC_VAR_BOSS) || TacHasVar(m_b, TAC_VAR_TWIN)) {
		DrawParams bdp = {};
		bdp.noTess = 1; bdp.twoSided = 1; bdp.mode = 9.f; bdp.emissive = 1.35f;
		int twinBoss[4], nTwin = 0;
		for (int i = 0; i < m_b.nUnits; i++) {
			const Unit& u = m_b.u[i];
			if (!u.alive || u.team != TEAM_ENEMY) continue;
			if (inCut && !CutFind(i, NULL, NULL)) continue;
			V3 mp = unitMapPos(i);
			if (!inCut && ((mp.x - cx) * (mp.x - cx) + (mp.z - cz) * (mp.z - cz) > maxR2)) continue;
			float spn = (float)max(1, UnitSpan(u));
			float uh = m_act[i].height > 0.4f ? m_act[i].height : 1.3f;
			if (TacHasVar(m_b, TAC_VAR_RAGE)) {
				for (int s = 0; s < 3; s++) {
					float a = m_time * 5.2f + i * 1.3f + s * 2.094f;
					float r = 0.38f * spn;
					V3 b0 = v3(mp.x + cosf(a - 0.18f) * r, mp.y + 0.05f, mp.z + sinf(a - 0.18f) * r);
					V3 b1 = v3(mp.x + cosf(a + 0.18f) * r, mp.y + 0.05f, mp.z + sinf(a + 0.18f) * r);
					V3 t0 = v3(mp.x + cosf(a + 0.35f) * r * 0.65f, mp.y + uh * 0.95f, mp.z + sinf(a + 0.35f) * r * 0.65f);
					PushRibQuad(m_fxRib, b0, b1, t0, t0 + v3(0, 0.08f, 0), 1.f, 0.24f, 0.08f, 0.50f, 0.f);
				}
			}
			if (u.boss && m_lib.ring.vb && (TacHasVar(m_b, TAC_VAR_RING) || TacHasVar(m_b, TAC_VAR_BOSS) || TacHasVar(m_b, TAC_VAR_TWIN))) {
				V3 stp = unitStagePos(i);
				float pulse = 0.62f * spn + 0.07f * sinf(m_time * 4.f + (float)i);
				bdp.tint = TacHasVar(m_b, TAC_VAR_TWIN) ? RGBA8(220, 120, 255, 200) : RGBA8(255, 172, 60, 195);
				m_r.DrawStatic(m_lib.ring, MMul(MMul(MScale(pulse, 0.04f, pulse), MRotY(m_time * 2.2f + (float)i)), MTrans(stp.x, stp.y + 0.05f, stp.z)), bdp);
				if (TacHasVar(m_b, TAC_VAR_TWIN) && nTwin < 4) twinBoss[nTwin++] = i;
			}
		}
		// 双頭(TWIN): 生存する双頭ボス同士を結ぶ共鳴アーク
		if (TacHasVar(m_b, TAC_VAR_TWIN) && nTwin >= 2) {
			V3 pA = unitMapPos(twinBoss[0]) + v3(0, 0.85f, 0);
			V3 pB = unitMapPos(twinBoss[1]) + v3(0, 0.85f, 0);
			if (Len(pB - pA) < 36.f) {
				V3 prev = pA;
				for (int s = 1; s <= 10; s++) {
					float u01 = s / 10.f;
					float arc = sinf(u01 * 3.14159f) * (0.65f + 0.18f * sinf(m_time * 4.5f));
					V3 cur = Lerp(pA, pB, u01) + v3(0, arc, 0);
					PushRibQuad(m_fxRib, prev - v3(0, 0.05f, 0), prev + v3(0, 0.05f, 0), cur - v3(0, 0.05f, 0), cur + v3(0, 0.05f, 0),
						0.86f, 0.48f, 1.f, 0.34f, 0.34f);
					prev = cur;
				}
			}
		}
	}

	// 7) 霧海(MIST): 谷間や外周を流れる多層雲海バンク（注視点・操作キャラ周囲は自動で晴らして視認性を確保）
	if (TacHasVar(m_b, TAC_VAR_MIST)) {
		for (int b = 0; b < 24; b++) {
			float rad = 5.5f + (b % 4) * 3.4f;
			float ang = b * 2.39996f + m_time * (0.055f + (b & 1) * 0.025f);
			float bx = cx + cosf(ang) * rad;
			float bz = cz + sinf(ang) * rad;
			int ix = (int)bx, iz = (int)bz;
			float by = (Map::In(ix, iz) && m.At(ix, iz).t != T_VOID) ? (m.WalkY(ix, iz, 0) + 0.18f) : (m_camTarget.y - 0.6f);
			float clearNear = Clampf((rad - 4.2f) / 4.5f, 0.05f, 1.f);
			V3 d = v3(-sinf(ang) * 2.9f, 0.f, cosf(ang) * 2.9f);
			float hBand = 0.48f + (b % 3) * 0.22f;
			float al = 0.15f * clearNear;
			PushRibQuad(m_fxRib, v3(bx, by, bz) - d, v3(bx, by + hBand, bz) - d, v3(bx, by, bz) + d, v3(bx, by + hBand, bz) + d,
				0.80f, 0.88f, 0.96f, al, al * 0.25f);
		}
	}

	// 8) 祝福(BLESS): 天空から降り注ぐ聖域の光の柱
	if (TacHasVar(m_b, TAC_VAR_BLESS)) {
		for (int b = 0; b < 12; b++) {
			float bx = fmodf(b * 13.7f + 9.f, (float)(MAPN - 8)) + 4.f;
			float bz = fmodf(b * 19.3f + 7.f, (float)(MAPN - 8)) + 4.f;
			if (inCut) { bx = cx + sinf(b * 1.9f) * 4.8f; bz = cz + cosf(b * 1.9f) * 4.8f; }
			if ((bx - cx) * (bx - cx) + (bz - cz) * (bz - cz) > maxR2) continue;
			int ix = (int)bx, iz = (int)bz;
			if (!inCut && (!Map::In(ix, iz) || m.At(ix, iz).t == T_VOID)) continue;
			float by = Map::In(ix, iz) ? m.WalkY(ix, iz, 0) : m_cutAnchor.y;
			float w = 0.44f + 0.12f * sinf(m_time * 1.8f + (float)b);
			PushRibQuad(m_fxRib, v3(bx - w, by + 0.05f, bz), v3(bx + w, by + 0.05f, bz),
				v3(bx - w * 1.8f + 0.9f, by + 6.8f, bz - 0.5f), v3(bx + w * 1.8f + 0.9f, by + 6.8f, bz - 0.5f),
				1.f, 0.96f, 0.76f, 0.20f, 0.f);
		}
	}

	// 9) 爪痕(SCAR) / 断層(FAULT) / 崩壊(FALL・スタンピード) / 宝庫(VAULT) / 夜襲・伏兵(RAID・AMBUSH) / 高重力(GRAV) / 低反発(RECOIL)
	if (TacHasVar(m_b, TAC_VAR_SCAR)) {
		for (int b = 0; b < 14; b++) {
			float bx = cx + sinf(b * 2.1f + 0.7f) * (3.5f + (b % 4) * 2.6f);
			float bz = cz + cosf(b * 2.7f + 1.3f) * (3.5f + (b % 4) * 2.6f);
			int ix = (int)bx, iz = (int)bz;
			if (!Map::In(ix, iz) || m.At(ix, iz).t == T_VOID) continue;
			float by = m.WalkY(ix, iz, 0) + 0.04f;
			float glow = 0.55f + 0.45f * sinf(m_time * 2.8f + (float)b);
			V3 dir = v3(cosf(b * 1.3f) * 0.75f, 0.f, sinf(b * 1.3f) * 0.75f);
			V3 nrm = v3(-sinf(b * 1.3f) * 0.06f, 0.f, cosf(b * 1.3f) * 0.06f);
			PushRibQuad(m_fxRib, v3(bx, by, bz) - dir - nrm, v3(bx, by, bz) - dir + nrm,
				v3(bx, by, bz) + dir - nrm, v3(bx, by, bz) + dir + nrm,
				1.f, 0.36f, 0.08f, 0.42f * glow, 0.42f * glow);
		}
	}
	if (TacHasVar(m_b, TAC_VAR_VAULT)) {
		for (int z = 0; z < MAPN; z++) for (int x = 0; x < MAPN; x++) {
			if (m.At(x, z).gimm != GM_CHEST) continue;
			float px = x + 0.5f, pz = z + 0.5f;
			if ((px - cx) * (px - cx) + (pz - cz) * (pz - cz) > maxR2) continue;
			float py = m.WalkY(x, z, 0);
			float w = 0.24f + 0.06f * sinf(m_time * 3.2f + (float)(x + z));
			PushRibQuad(m_fxRib, v3(px - w, py + 0.06f, pz), v3(px + w, py + 0.06f, pz),
				v3(px - w * 0.5f, py + 2.4f, pz), v3(px + w * 0.5f, py + 2.4f, pz),
				1.f, 0.88f, 0.36f, 0.32f, 0.f);
		}
	}
	if ((TacHasVar(m_b, TAC_VAR_FALL) || (m_b.stampede && !TacHasVar(m_b, TAC_VAR_FLOOD))) && !MapIsSpiral(m)) {
		// 次に崩落する外周ラインを赤橙の地割れ予兆ラインで可視化（見やすさ＆臨場感）
		int line = Clampi(m_b.stampedeLine, 0, MAPN / 2 - 2);
		float pulse = 0.5f + 0.5f * sinf(m_time * 5.5f);
		for (int s = line; s <= MAPN - 1 - line; s += 2) {
			int coords[4][2] = { { s, line }, { s, MAPN - 1 - line }, { line, s }, { MAPN - 1 - line, s } };
			for (int k = 0; k < 4; k++) {
				int gx = coords[k][0], gz = coords[k][1];
				if (!Map::In(gx, gz) || m.At(gx, gz).t == T_VOID) continue;
				float px = gx + 0.5f, pz = gz + 0.5f;
				if ((px - cx) * (px - cx) + (pz - cz) * (pz - cz) > maxR2) continue;
				float py = m.WalkY(gx, gz, 0) + 0.04f;
				PushRibQuad(m_fxRib, v3(gx + 0.1f, py, pz), v3(gx + 0.1f, py + 0.38f + pulse * 0.25f, pz),
					v3(gx + 0.9f, py, pz), v3(gx + 0.9f, py + 0.38f + pulse * 0.25f, pz),
					1.f, 0.38f, 0.12f, 0.36f * pulse + 0.10f, 0.f);
			}
		}
	}
	if (TacHasVar(m_b, TAC_VAR_GRAV)) {
		for (int b = 0; b < 16; b++) {
			float bx = cx + sinf(b * 2.399f) * (2.5f + (b % 5) * 2.2f);
			float bz = cz + cosf(b * 1.913f) * (2.5f + (b % 5) * 2.2f);
			float fall = fmodf(m_time * 2.6f + b * 0.37f, 1.f);
			float baseY = Map::In((int)bx, (int)bz) ? m.WalkY((int)bx, (int)bz, 0) : m_camTarget.y;
			float yTop = baseY + 3.2f - fall * 2.6f;
			PushRibQuad(m_fxRib, v3(bx - 0.025f, max(baseY + 0.05f, yTop - 0.85f), bz), v3(bx + 0.025f, max(baseY + 0.05f, yTop - 0.85f), bz),
				v3(bx - 0.025f, yTop, bz), v3(bx + 0.025f, yTop, bz),
				0.52f, 0.58f, 1.f, 0.26f * (1.f - fall), 0.f);
		}
	}
	if (TacHasVar(m_b, TAC_VAR_RECOIL)) {
		for (int b = 0; b < 10; b++) {
			float bx = cx + cosf(b * 2.199f + m_time * 0.15f) * (3.2f + (b % 4) * 2.4f);
			float bz = cz + sinf(b * 1.618f + m_time * 0.12f) * (3.2f + (b % 4) * 2.4f);
			int ix = (int)bx, iz = (int)bz;
			if (!Map::In(ix, iz) || m.At(ix, iz).t == T_VOID) continue;
			float by = m.WalkY(ix, iz, 0) + 0.06f + 0.14f * (0.5f + 0.5f * sinf(m_time * 2.2f + (float)b));
			PushRibQuad(m_fxRib, v3(bx - 0.32f, by, bz), v3(bx - 0.32f, by + 0.05f, bz),
				v3(bx + 0.32f, by, bz), v3(bx + 0.32f, by + 0.05f, bz),
				1.f, 0.90f, 0.62f, 0.22f, 0.22f);
		}
	}
	if (TacHasVar(m_b, TAC_VAR_RAID) || TacHasVar(m_b, TAC_VAR_AMBUSH)) {
		for (int b = 0; b < 12; b++) {
			float ang = b * 2.094f + m_time * 0.14f;
			float rad = 4.5f + (b % 3) * 3.0f;
			float bx = cx + cosf(ang) * rad, bz = cz + sinf(ang) * rad;
			int ix = (int)bx, iz = (int)bz;
			if (!Map::In(ix, iz) || m.At(ix, iz).t == T_VOID) continue;
			float by = m.WalkY(ix, iz, 0) + 0.08f;
			V3 d = v3(-sinf(ang) * 1.6f, 0.f, cosf(ang) * 1.6f);
			PushRibQuad(m_fxRib, v3(bx, by, bz) - d, v3(bx, by + 0.36f, bz) - d,
				v3(bx, by, bz) + d, v3(bx, by + 0.36f, bz) + d,
				0.36f, 0.44f, 0.78f, 0.16f, 0.02f);
		}
	}

	if (!m_fxRib.empty()) m_r.DrawRibbon(m_fxRib);
}

// 召喚の拍。媒質が生まれて広がり、獣が出て、溜めて撃ち、出口の媒質に入り、媒質が消える。
// 攻撃の型だけ獣ごとに変える。入り口と退場は属性（炎・津波・地割れ・雨など）で分かれる。
// 0息 1突進 2叩き 3急降下 4飛びかかり 5咆哮 6薙ぎ 7跳躍 8周回 9突進の溜め
// 召喚の攻撃の型。表を SUMMON_N に合わせて伸ばさなくてよい。

static const float kSumTau = 6.2831853f;
static const float kSumPi = 3.14159265f;

static int SumAtOf(int skill)
{
	int i = skill - SUMMON_BASE;
	if (i < 0 || i >= SUMMON_N) i = 0;
	return (i * 3 + i / 5) % 10;
}
static int SumIndexOf(int skill)
{
	int i = skill - SUMMON_BASE;
	if (i < 0 || i >= SUMMON_N) i = 0;
	return i;
}
static int SumTheater(int fx)
{
	switch (fx) {
	case SUM_FX_FIRE: return 0;
	case SUM_FX_ICE: return 1;
	case SUM_FX_BOLT: return 2;
	case SUM_FX_SPIKE: return 3;
	case SUM_FX_WIND: return 4;
	case SUM_FX_WAVE: return 5;
	case SUM_FX_HOLY: return 6;
	case SUM_FX_DARK: return 7;
	case SUM_FX_MIASMA: return 8;
	case SUM_FX_ROAR: return 9;
	case SUM_FX_SLEEP: return 10;
	default: return 11;
	}
}
static float SumAmp(int phase, float u)
{
	if (u < 0.f) u = 0.f;
	if (phase <= 0) {
		if (u < 0.28f) return 0.08f + 0.42f * (u / 0.28f);
		if (u < 0.58f) return 0.50f + 0.90f * ((u - 0.28f) / 0.30f);
		return 1.40f;
	}
	if (phase == 1) return 0.72f;
	float appear = u < 0.25f ? (u / 0.25f) : 1.f;
	float shrink = u < 0.70f ? 1.f : (1.f - (u - 0.70f) / 0.30f);
	if (shrink < 0.f) shrink = 0.f;
	return (0.15f + 1.15f * appear) * shrink;
}
static V3 SumFwd(const V3& a, const V3& b)
{
	V3 d = v3(b.x - a.x, 0, b.z - a.z);
	float L = sqrtf(d.x * d.x + d.z * d.z);
	if (L < 0.05f) return v3(0, 0, 1);
	return v3(d.x / L, 0, d.z / L);
}
static V3 SumRight(const V3& f) { return v3(-f.z, 0, f.x); }
static void SummonClip(Actor& a, int clip, int loop, float speed)
{
	if (a.clip != clip || (loop && !a.loop) || (!loop && a.loop))
		ActorPlay(a, clip, loop, .08f);
	a.animSpeed = speed;
}
int Game::SummonCutRank() const
{
	if (IsSummonId(m_seqSkill)) return SummonRank(m_seqSkill - SUMMON_BASE);
	if (m_sumOn) return m_sumRank;
	return 0;
}
float Game::SummonStrikeSpan() const
{
	int rank = SummonCutRank();
	if (rank >= 2) return 3.6f;
	if (rank >= 1) return 3.1f;
	return 2.6f;
}
float Game::SummonDepartSpan() const
{
	int rank = SummonCutRank();
	if (rank >= 2) return 4.4f;
	if (rank >= 1) return 3.8f;
	return 3.3f;
}

static void SumPose(int th, int at, int index, int phase, float u,
	const V3& from, const V3& to, V3& pos, float& yaw, float& dissolve, int& hidden)
{
	if (u < 0.f) u = 0.f;
	V3 fwd = SumFwd(from, to);
	V3 right = SumRight(fwd);
	float sgn = (index & 1) ? 1.f : -1.f;
	float hover = (at == 0) ? 1.15f : 0.f;
	if (th == 0 && index == 24) hover = 2.35f;
	if (th == 0 && index == 27) hover = 1.65f;
	if (th == 2 && index != 35) hover = 1.2f;
	if (th == 4) hover = 0.95f;
	if (th == 5) hover = 0.32f;
	if (th == 6 && at == 0) hover = 0.75f;
	if (th == 7 && index == 8) hover = 1.45f;
	if (th == 8 && index == 20) hover = 1.15f;
	if (th == 10) hover = 1.1f;
	V3 home = from + v3(0, hover, 0);
	if (th == 0 && index == 27) home = from + right * (sgn * 0.35f) + v3(0, hover, 0);
	V3 start = home;
	if (th == 0) start = from + v3(0, -0.15f, 0);
	else if (th == 1 || th == 3 || th == 9 || th == 11) start = from + v3(0, -1.45f, 0);
	else if (th == 2 || th == 6) start = from + v3(0, 5.4f, 0);
	else if (th == 4) start = from + right * 2.4f + v3(0, 2.6f, 0);
	else if (th == 5) start = from - fwd * 5.4f + v3(0, 0.2f, 0);
	else if (th == 7 || th == 8) start = from + v3(0, -0.85f, 0);
	else if (th == 10) start = from + v3(0, 2.9f, 0);
	if (th == 0 && index == 27) start = from + right * (sgn * 2.5f) + v3(0, 2.8f, 0);
	if (th == 0 && at == 4) { start = from + v3(0, -0.7f, 0); home.y = 0.f; }
	V3 hit = home + fwd * 0.35f;
	if (at == 1 || at == 2 || at == 3 || at == 4 || at == 6 || at == 7 || at == 9) hit = to;
	else if (at == 5) hit = Lerp(home, to, 0.42f);
	else if (at == 8) hit = to + right * 0.45f;
	if (th == 5 && at != 0) hit = to + v3(0, 0.2f, 0);
	V3 exitP = hit;
	if (th == 0) {
		float top = home.y > hit.y ? home.y : hit.y;
		exitP = (at == 0) ? v3(home.x, home.y + 1.55f, home.z) : v3(hit.x, top + 1.7f, hit.z);
	} else if (th == 1 || th == 3 || th == 9 || th == 11) exitP = v3(hit.x, -1.5f, hit.z);
	else if (th == 2 || th == 6) exitP = v3(hit.x, 5.6f, hit.z);
	else if (th == 4 || th == 10) exitP = hit + v3(0, 3.3f, 0);
	else if (th == 5) exitP = (from - fwd * 4.2f) + v3(0, -0.55f, 0);
	else if (th == 7) exitP = (index == 8) ? hit + v3(0, 3.2f, 0) : v3(hit.x, -1.2f, hit.z);
	else if (th == 8) exitP = (index == 20) ? hit + v3(0, 2.8f, 0) : v3(hit.x, -1.15f, hit.z);
	float em = Smooth01((u - 0.58f) / 0.42f);
	if (phase <= 0) {
		pos = Lerp(start, home, em);
		if (th == 4) {
			float spin = Smooth01((u - 0.40f) / 0.60f);
			float ang = u * kSumTau * 1.35f;
			float rad = Lerpf(2.7f, 0.15f, spin);
			pos = from + right * (sinf(ang) * rad) + fwd * (cosf(ang) * rad) + v3(0, Lerpf(2.5f, home.y, spin), 0);
		} else if (th == 5) {
			pos = Lerp(start, home, Smooth01(u / 0.92f));
			pos.y = 0.22f + sinf(u * kSumPi) * 0.18f;
		}
	} else if (phase == 1) {
		float uu = u > 1.f ? 1.f : u;
		float rel = (at == 2) ? Smooth01((uu - 0.62f) / 0.38f) : Smooth01((uu - 0.38f) / 0.62f);
		pos = Lerp(home, hit, rel);
		if (at == 3) pos.y = Lerpf(home.y, 0.f, rel) + sinf(rel * kSumPi) * 1.45f;
		else if (at == 4 || at == 7) pos.y += sinf(rel * kSumPi) * 1.15f;
		else if (at == 2) pos.y += sinf(rel * kSumPi) * 0.8f;
		else if (at == 8) pos = pos + right * sinf(rel * kSumTau) * Lerpf(1.5f, 0.15f, rel);
		else if (at == 6) pos = pos + right * sinf(rel * kSumPi) * 1.1f;
	} else {
		float en = Smooth01((u - 0.25f) / 0.47f);
		pos = Lerp(hit, exitP, en);
		if (th == 4) pos = pos + right * sinf(u * kSumTau) * (1.f - en) * 0.9f;
	}
	yaw = atan2f(fwd.x, fwd.z);
	if (th == 4 && phase <= 0) yaw += u * 1.4f;
	dissolve = 0.f;
	if (th == 0) {
		if (phase <= 0) dissolve = 1.f - Smooth01((u - 0.52f) / 0.38f);
		else if (phase >= 2) dissolve = Smooth01((u - 0.28f) / 0.46f);
	}
	hidden = 0;
	if (th == 0) hidden = dissolve > 0.96f ? 1 : 0;
	else if (phase <= 0) {
		if (th == 5) hidden = u < 0.20f ? 1 : 0;
		else if (th == 4) hidden = u < 0.42f ? 1 : 0;
		else if (th == 2 || th == 6 || th == 10) hidden = em < 0.08f ? 1 : 0;
		else hidden = (em < 0.12f || pos.y < -0.9f) ? 1 : 0;
	} else if (phase >= 2) hidden = u > 0.78f ? 1 : 0;
}
void Game::BindSummonCut()
{
	m_sumOn = 0;
	m_sumRank = 0;
	if (!IsSummonId(m_seqSkill)) return;
	m_sumRank = SummonRank(m_seqSkill - SUMMON_BASE);
	int index = m_seqSkill - SUMMON_BASE;
	memset(&m_sumAct, 0, sizeof(m_sumAct));
	m_sumAct.model = -1;
	m_sumAct.scale = 1.f;
	m_sumAct.htScale = 1.f;
	m_sumAct.tint = 0xFFFFFFFF;
	m_sumAct.height = 1.6f;
	m_sumAct.clip = CL_IDLE;
	m_sumAct.prev = CL_IDLE;
	m_sumAct.loop = m_sumAct.ploop = 1;
	m_sumAct.blend = 1.f;
	m_sumAct.blendDur = .12f;
	m_sumAct.animSpeed = 1.f;
	m_sumAct.skillPose = m_sumAct.prevSkill = -1;
	m_sumAct.gripClip = -1;
	int mesh = SummonMesh(index);
	int mi = m_r.CreatureModel(mesh);
	if (mi >= 0 && mi < (int)m_r.models.size()) {
		m_sumAct.proc = 3;
		m_sumAct.model = mi;
		m_sumAct.rig = m_r.models[mi].rig;
		m_sumAct.mods.Reset(m_r.models[mi].nJ);
		float cx = 0, cy = 0, cz = 0, rad = 0;
		float fit = 1.f;
		if (m_r.CreatureExtent(mi, cx, cy, cz, rad) && rad > 0.05f) fit = 1.35f / rad;
		if (m_sumRank >= 2) fit *= 1.42f;
		else if (m_sumRank >= 1) fit *= 1.18f;
		float fitHi = m_sumRank >= 2 ? 3.1f : m_sumRank >= 1 ? 2.6f : 2.2f;
		if (fit < 0.45f) fit = 0.45f;
		if (fit > fitHi) fit = fitHi;
		m_sumAct.scale = fit;
		m_sumAct.height = max(0.8f, (cy > 0.05f ? cy : 1.2f) * fit);
		if (m_sumRank >= 2) m_sumAct.tint = RGBA8(255, 244, 214);
		else if (m_sumRank >= 1) m_sumAct.tint = RGBA8(255, 250, 236);
	} else {
		m_sumAct.proc = 1;
		m_sumAct.look = LK_GOLEM;
		m_sumAct.model = m_lib.procModel[LK_GOLEM];
		m_sumAct.rig = -1;
		m_sumAct.scale = m_sumRank >= 2 ? 1.55f : m_sumRank >= 1 ? 1.32f : 1.15f;
		m_sumAct.height = 1.75f * m_sumAct.scale;
		if (m_sumRank >= 2) m_sumAct.tint = RGBA8(255, 244, 214);
		else if (m_sumRank >= 1) m_sumAct.tint = RGBA8(255, 250, 236);
		if (m_sumAct.model >= 0 && m_sumAct.model < (int)m_r.models.size()) m_sumAct.mods.Reset(m_r.models[m_sumAct.model].nJ);
	}
	V3 foe = m_cutFoeN > 0 ? m_cutFoePos[0] : v3(1.4f, 0, 0);
	float dx = foe.x - m_cutPosA.x;
	float dz = foe.z - m_cutPosA.z;
	float len = sqrtf(dx * dx + dz * dz);
	if (len < 0.05f) { dx = 1.f; dz = 0.f; len = 1.f; }
	dx /= len; dz /= len;
	m_sumFrom = m_cutPosA + v3(dx * 0.85f, 0, dz * 0.85f);
	m_sumTo = foe + v3(-dx * 0.55f, 0, -dz * 0.55f);
	m_sumFrom.y = 0;
	m_sumTo.y = 0;
	m_sumFx = SummonFx(index);
	m_sumHit = 0;
	m_sumU = 0;
	m_sumOn = 1;
	{
		float yaw = 0, dis = 1;
		int hide = 1;
		SumPose(SumTheater(m_sumFx), SumAtOf(m_seqSkill), index, 0, 0.f, m_sumFrom, m_sumTo, m_sumPos, yaw, dis, hide);
		m_sumYaw = yaw;
		m_sumFade = dis;
		m_sumHide = hide;
		ActorPlay(m_sumAct, CL_IDLE, 1, 0);
	}
	TacSfxSummon(0, m_sumFx);
}

float Game::SummonStrikeNeed() const
{
	return SummonStrikeSpan() + SummonDepartSpan();
}

float Game::SummonDepartNeed() const
{
	return SummonDepartSpan();
}

void Game::SummonApply(int phase, float u)
{
	float yaw = 0, dis = 0;
	int hide = 0;
	V3 pos = m_sumPos;
	SumPose(SumTheater(m_sumFx), SumAtOf(m_seqSkill), SumIndexOf(m_seqSkill), phase, u,
		m_sumFrom, m_sumTo, pos, yaw, dis, hide);
	m_sumPos = pos;
	m_sumYaw = yaw;
	m_sumFade = dis;
	m_sumHide = hide;
	m_sumU = u;
}

void Game::SummonArrive(float dt)
{
	(void)dt;
	float prev = m_sumU;
	float u = m_cutStageT / max(0.2f, CutIntroLen());
	if (u > 1.f) u = 1.f;
	SummonApply(0, u);
	SummonClip(m_sumAct, CL_IDLE, 1, 1.f);
	SummonMedium(0, u);
	if (prev < 0.9f && u >= 0.9f) Shake(.28f);
}

void Game::SummonStrike(float dt)
{
	(void)dt;
	float u = m_cutStageT / SummonStrikeSpan();
	int at = SumAtOf(m_seqSkill);
	if (!m_sumHit) {
		SummonApply(1, u > 1.f ? 1.f : u);
		if (u < 0.12f) SummonClip(m_sumAct, CL_IDLE, 1, 1.f);
		else {
			int clip = CL_1H_CHOP;
			if (at == 0) clip = CL_CAST_LONG;
			else if (at == 1 || at == 9) clip = CL_1H_STAB;
			else if (at == 2 || at == 3 || at == 4 || at == 7) clip = CL_2H_CHOP;
			else if (at == 5) clip = CL_TAUNT;
			else if (at == 6 || at == 8) clip = CL_2H_SPIN;
			if (m_sumAct.clip != clip) ActorPlay(m_sumAct, clip, 0, .06f);
			m_sumAct.animSpeed = u < 0.38f ? 0.38f : 1.05f;
		}
		SummonMedium(1, u > 1.f ? 1.f : u);
		if (u >= 1.f) {
			m_sumHit = 1;
			SummonImpactFx();
			{
				float sh = (at == 2 || at == 3 || at == 5) ? 1.05f : .8f;
				if (m_sumRank >= 2) sh = 1.45f;
				else if (m_sumRank >= 1) sh = max(sh, 1.15f);
				Shake(sh);
			}
			TacSfxSummon(2, m_sumFx);
			SummonLeave(dt);
		}
	} else {
		SummonLeave(dt);
	}
}

void Game::SummonLeave(float dt)
{
	(void)dt;
	float t = m_cutStageT;
	if (m_cutStage < 3) t -= SummonStrikeSpan();
	if (t < 0.f) t = 0.f;
	float u = t / SummonDepartSpan();
	if (u > 1.f) u = 1.f;
	SummonApply(2, u);
	SummonClip(m_sumAct, CL_IDLE, 1, 0.85f);
	SummonMedium(2, u);
}

static void SumFxRgb(int fx, float& r, float& g, float& b)
{
	r = 0.9f; g = 0.85f; b = 1.f;
	switch (fx) {
	case SUM_FX_FIRE: r = 1.f; g = 0.35f; b = 0.08f; break;
	case SUM_FX_ICE: r = 0.7f; g = 0.9f; b = 1.f; break;
	case SUM_FX_BOLT: r = 0.75f; g = 0.85f; b = 1.f; break;
	case SUM_FX_SPIKE: r = 0.55f; g = 0.42f; b = 0.28f; break;
	case SUM_FX_WIND: r = 0.7f; g = 0.95f; b = 0.8f; break;
	case SUM_FX_WAVE: r = 0.25f; g = 0.55f; b = 1.f; break;
	case SUM_FX_HOLY: r = 1.f; g = 0.92f; b = 0.55f; break;
	case SUM_FX_DARK: r = 0.45f; g = 0.15f; b = 0.7f; break;
	case SUM_FX_MIASMA: r = 0.45f; g = 0.85f; b = 0.25f; break;
	default: break;
	}
}

void Game::SummonTierFx(int phase, float u)
{
	if (m_sumRank < 1) return;
	int supreme = m_sumRank >= 2;
	float cr, cg, cb;
	SumFxRgb(m_sumFx, cr, cg, cb);
	V3 c = (phase <= 0) ? m_sumFrom : m_sumPos;
	float h = m_sumAct.height;
	if (h < 0.6f) h = 1.2f;
	float spin = m_time * (supreme ? 3.1f : 1.8f);
	int rings = supreme ? 2 : 1;
	for (int ring = 0; ring < rings; ring++) {
		float rad = (supreme ? 1.15f : 0.78f) + ring * 0.72f;
		float ang = spin * (ring ? -0.65f : 1.f) + ring * 0.7f;
		float y = h * (0.35f + ring * 0.22f) + sinf(m_time * 4.f + ring) * 0.12f;
		Burst(c + v3(cosf(ang) * rad, y, sinf(ang) * rad), supreme ? 2 : 1, 0.35f, supreme ? 0.11f : 0.07f, 0.45f, cr, cg, cb, 2, 1, 0.15f, 0.05f, 0.2f);
		ang += 3.14159265f;
		Burst(c + v3(cosf(ang) * rad, h * 0.42f, sinf(ang) * rad), 1, 0.3f, 0.06f, 0.4f, cr, cg, cb, 2, 1, 0.1f, 0.02f, 0.15f);
	}
	float gAng = -spin * 0.5f;
	float gr = supreme ? 1.7f : 1.05f;
	Burst(c + v3(cosf(gAng) * gr, 0.05f, sinf(gAng) * gr), 1, 0.2f, supreme ? 0.14f : 0.09f, 0.35f, cr, cg, cb, 3, 0, 0.4f, 0.02f, 0.1f);
	if (supreme) {
		Burst(c + v3(0, h * 0.85f, 0), 1, 1.6f, 0.07f, 0.28f, 1.f, 0.92f, 0.7f, 3, 1, 2.2f, 0.4f, 0.05f);
		float o = gAng + 1.2f;
		Burst(c + v3(cosf(o) * 2.35f, 0.04f, sinf(o) * 2.35f), 1, 0.15f, 0.1f, 0.3f, 1.f, 0.86f, 0.45f, 2, 1, 0.2f, 0.f, 0.05f);
	}
	if (phase == 0 && u < 0.45f) {
		float rise = u / 0.45f;
		int n = supreme ? 3 : 2;
		for (int i = 0; i < n; i++) {
			float a = m_time * 2.f + i * 2.1f;
			float rad = 0.4f + rise * (supreme ? 2.2f : 1.3f);
			Burst(m_sumFrom + v3(cosf(a) * rad, rise * (supreme ? 3.2f : 1.8f), sinf(a) * rad), 1, 0.8f, 0.1f, 0.5f, cr, cg, cb, 2, 1, 1.2f, 0.2f, 0.3f);
		}
	}
}

void Game::SummonMedium(int phase, float u)
{
	if (m_sumRank >= 1) SummonTierFx(phase, u);
	float amp = SumAmp(phase, u);
	if (amp < 0.04f) return;
	int th = SumTheater(m_sumFx);
	V3 fwd = SumFwd(m_sumFrom, m_sumTo);
	V3 right = SumRight(fwd);
	V3 gate = m_sumFrom;
	float sz = 0.12f + amp * 0.22f;
	if (th == 0) {
		Burst(gate + v3(0, 0.15f + amp * 0.35f, 0), 2, 0.7f + amp, sz, 0.45f + amp * 0.2f, 1.f, 0.38f, 0.08f, 2, 1, -0.6f, 0.22f, 1.4f);
		if (phase >= 2) Burst(m_sumPos, 2, 0.5f, sz * 1.1f, 0.4f, 1.f, 0.45f, 0.1f, 2, 1, -0.3f, 0.15f, 1.1f);
	} else if (th == 1) {
		Burst(gate + v3(0, amp * 0.8f, 0), 2, 0.5f, sz, 0.6f, 0.75f, 0.9f, 1.f, 3, 1, -1.1f, 0.1f, 0.8f);
		Burst(gate + v3(sinf(m_time * 4.f) * 1.4f, 3.2f, cosf(m_time * 3.f) * 1.1f), 1, 0.2f, 0.06f, 0.7f, 0.85f, 0.95f, 1.f, 3, 1, 7.f, 0.4f, 0.f);
	} else if (th == 2) {
		Burst(gate + v3(0, 3.4f, 0), 1, 2.2f, 0.08f, 0.35f, 0.75f, 0.88f, 1.f, 3, 1, 6.f, 0.8f, 0.f);
		Burst(gate + v3(sinf(m_time * 5.f) * 2.2f, 3.6f, cosf(m_time * 4.f) * 1.6f), 2, 0.15f, 0.05f, 0.55f, 0.7f, 0.8f, 0.95f, 3, 1, 8.f, 0.35f, 0.f);
	} else if (th == 3 || th == 11) {
		for (int i = -2; i <= 2; i++) {
			V3 p = gate + right * (i * 0.42f * amp) + fwd * ((i & 1) ? 0.35f : -0.2f) * amp;
			Burst(p + v3(0, 0.05f, 0), 1, 0.8f, 0.1f + amp * 0.06f, 0.4f, 0.45f, 0.32f, 0.18f, 3, 0, 1.4f, 0.05f, 0.6f);
		}
	} else if (th == 4) {
		float ang = m_time * 3.2f;
		V3 p = gate + right * sinf(ang) * (0.6f + amp) + fwd * cosf(ang) * (0.6f + amp) + v3(0, 0.4f + amp * 0.5f, 0);
		Burst(p, 2, 1.4f, sz, 0.45f, 0.75f, 0.95f, 0.85f, 6, 1, -0.2f, 0.3f, 0.4f);
	} else if (th == 5) {
		float ride = phase <= 0 ? Smooth01(u / 0.92f) : (phase == 1 ? Smooth01((u - 0.38f) / 0.62f) : Smooth01((u - 0.2f) / 0.6f));
		V3 a = phase <= 0 ? (gate - fwd * 5.2f) : (phase == 1 ? gate : m_sumTo);
		V3 b = phase <= 0 ? gate : (phase == 1 ? m_sumTo : (gate - fwd * 4.f));
		V3 c = Lerp(a, b, ride);
		for (int i = -1; i <= 2; i++)
			Burst(c + right * (i * 0.7f) + v3(0, 0.25f + amp * 0.65f, 0), 1, 1.1f, 0.16f + amp * 0.1f, 0.4f, 0.2f, 0.5f, 1.f, 1, 1, 1.6f, 0.15f, 0.3f);
	} else if (th == 6) {
		Burst(gate + v3(0, amp * 1.1f, 0), 2, 0.6f, sz, 0.55f, 1.f, 0.92f, 0.55f, 2, 1, -1.4f, 0.1f, 1.2f);
	} else if (th == 7) {
		Burst(gate + v3(0, 0.2f, 0), 2, 0.5f, sz, 0.6f, 0.28f, 0.08f, 0.45f, 1, 1, 0.3f, 0.1f, 0.2f);
	} else if (th == 8) {
		Burst(gate + v3(0, 0.35f + amp * 0.4f, 0), 2, 0.35f, sz * 1.2f, 0.7f, 0.4f, 0.85f, 0.22f, 1, 1, -0.15f, 0.05f, 0.35f);
	} else if (th == 9) {
		float rad = 0.4f + amp * 1.3f;
		Burst(gate + right * sinf(m_time * 2.f) * rad + fwd * cosf(m_time * 2.f) * rad + v3(0, 0.12f, 0), 2, 1.6f, 0.12f, 0.4f, 0.85f, 0.7f, 0.35f, 2, 1, 0.8f, 0.1f, 0.2f);
	} else {
		Burst(gate + v3(0, 0.8f + amp * 0.4f, 0), 2, 0.3f, sz, 0.8f, 0.7f, 0.6f, 1.f, 6, 1, -0.25f, 0.05f, 0.3f);
	}
	{
		int nRing = 6;
		for (int i = 0; i < nRing; i++) {
			float ang = m_time * (0.65f + th * 0.12f) + i * 6.2831853f / (float)nRing;
			float rad = 0.85f + amp * (1.05f + (th & 1) * 0.35f);
			V3 p = gate + right * sinf(ang) * rad + fwd * cosf(ang) * rad;
			if (th == 0) {
				p.y += 0.22f + (i & 1) * 0.4f;
				Burst(p, 1, .45f, .08f, .32f, 1.f, .32f, .06f, 2, 1, -.45f, .12f, .35f);
			} else if (th == 1) {
				p.y += 0.35f + i * 0.48f;
				Burst(p, 1, .12f, .07f, .5f, .72f, .9f, 1.f, 3, 1, -1.3f, .04f, .25f);
			} else if (th == 2) {
				p = gate + v3(sinf(ang) * rad, 2.1f + i * 0.32f, cosf(ang) * rad * 0.55f);
				Burst(p, 1, 1.6f, .05f, .22f, .78f, .9f, 1.f, 3, 1, 4.2f, .28f, 0);
			} else if (th == 3) {
				p.y = 0.04f;
				Burst(p, 1, .55f, .08f, .28f, .48f, .36f, .2f, 3, 0, 1.3f, 0, .45f);
			} else if (th == 4) {
				p.y += 0.45f + sinf(ang * 2.f) * 0.28f;
				Burst(p, 1, 1.15f, .07f, .28f, .68f, .95f, .82f, 6, 1, -.12f, .18f, .12f);
			} else if (th == 5) {
				float ride = fmodf(m_time * 0.35f + i * 0.16f, 1.f);
				p = Lerp(gate - fwd * 3.2f, gate + fwd * (0.6f + amp), ride) + right * ((i - 2.5f) * 0.42f);
				p.y = 0.22f + amp * 0.35f;
				Burst(p, 1, .75f, .1f, .32f, .22f, .5f, 1.f, 1, 1, .55f, .1f, .22f);
			} else if (th == 6) {
				p = gate + v3(0, 0.18f + i * 0.55f * (0.4f + amp), 0) + right * sinf(ang) * 0.28f;
				Burst(p, 1, .18f, .08f, .42f, 1.f, .92f, .52f, 2, 1, -1.6f, .04f, .45f);
			} else if (th == 7) {
				float rr = 1.9f - amp * 0.7f;
				p = gate + right * sinf(ang) * rr + fwd * cosf(ang) * rr;
				p.y = 0.22f;
				Burst(p, 1, .28f, .09f, .38f, .38f, .1f, .62f, 1, 1, .18f, 0, .1f);
			} else if (th == 8) {
				p.y += 0.12f + i * 0.2f;
				Burst(p, 1, .22f, .12f, .5f, .38f, .82f, .2f, 1, 1, -.12f, 0, .28f);
			} else if (th == 9) {
				float rr = 0.45f + amp * 1.7f;
				p = gate + right * sinf(ang) * rr + fwd * cosf(ang) * rr;
				p.y = 0.1f;
				Burst(p, 2, 1.35f, .1f, .26f, 1.f, .72f, .28f, 2, 1, .35f, .04f, .08f);
			} else if (th == 10) {
				p.y += 0.75f + sinf(m_time * 0.55f + i) * 0.22f;
				Burst(p, 1, .12f, .08f, .65f, .72f, .62f, 1.f, 6, 1, -.18f, 0, .08f);
			} else {
				p.y += 0.55f;
				Burst(p, 1, .2f, .07f, .38f, .78f, .72f, 1.f, 6, 1, -.18f, 0, .12f);
			}
		}
	}
	if (phase == 1 && u > 0.2f) {
		V3 mouth = m_sumPos + v3(0, m_sumAct.height * 0.52f, 0);
		int nFoe = m_cutFoeN > 0 ? m_cutFoeN : 1;
		int gathering = u < 0.38f;
		for (int i = 0; i < nFoe; i++) {
			V3 foe = (m_cutFoeN > 0 ? m_cutFoePos[i] : m_sumTo) + v3(0, 0.45f, 0);
			float f = gathering ? 0.08f : (0.25f + 0.65f * fmodf(m_time * 1.6f + i * 0.37f, 1.f));
			V3 p = Lerp(mouth, foe, f);
			if (th == 0) Burst(p, 2, gathering ? 0.3f : 1.6f, gathering ? 0.1f : 0.2f, 0.35f, 1.f, 0.4f, 0.08f, 2, 1, -0.15f, 0.35f, 0.4f);
			else if (th == 1) Burst(p, 1, 1.2f, 0.12f, 0.4f, 0.8f, 0.92f, 1.f, 3, 1, -0.4f, 0.2f, 0.3f);
			else if (th == 2) Burst(p, 1, 2.4f, 0.07f, 0.25f, 0.8f, 0.9f, 1.f, 3, 1, 2.f, 0.6f, 0.f);
			else if (th == 5) Burst(foe, 1, 0.8f, 0.16f, 0.35f, 0.25f, 0.55f, 1.f, 1, 1, 0.4f, 0.1f, 0.2f);
			else if (th == 3) Burst(foe + v3(0, 0.05f, 0), 1, 1.f, 0.1f, 0.3f, 0.5f, 0.36f, 0.2f, 3, 0, -0.2f, 0.05f, 1.2f);
			else if (th == 8 || th == 10 || th == 11) Burst(p, 1, 0.5f, 0.14f, 0.5f, 0.55f, 0.8f, 0.45f, 1, 1, -0.1f, 0.05f, 0.2f);
			else if (!gathering) Burst(p, 1, 1.f, 0.1f, 0.3f, 1.f, 0.9f, 0.6f, 2, 1, 0.1f, 0.1f, 0.2f);
		}
	}
}

void Game::SummonImpactFx()
{
	if (m_seqSkill < 0) return;
	DWORD ec = ElemColor(SkillInfo(m_seqSkill).element);
	float r = (ec & 255) / 255.f;
	float g = ((ec >> 8) & 255) / 255.f;
	float b = ((ec >> 16) & 255) / 255.f;
	int fx = m_sumFx;
	TacSfxSummon(1, fx);
	int nFoe = m_cutFoeN > 0 ? m_cutFoeN : 1;
	for (int i = 0; i < nFoe; i++) {
		V3 p = (m_cutFoeN > 0 ? m_cutFoePos[i] : m_sumTo) + v3(0, .25f, 0);
		switch (fx) {
		case SUM_FX_FIRE:
			Burst(p, 52, 3.4f, .48f, 1.2f, r, g * .7f, b * .3f, 2, 1, -.35f, .25f, 2.1f, 1.05f);
			Burst(p, 16, 1.2f, .72f, .85f, 1.f, .45f, .12f, 1, 1, .15f, 0, .5f);
			break;
		case SUM_FX_ICE:
			Burst(p, 30, 1.1f, .18f, 1.15f, .72f, .9f, 1.f, 3, 1, -2.6f, 1.8f, 2.4f);
			Burst(p, 10, .25f, .55f, .9f, .82f, .94f, 1.f, 1, 1, 0, 0, 0);
			break;
		case SUM_FX_BOLT:
			Burst(p + v3(0, 2.4f, 0), 22, 6.f, .12f, .55f, .85f, .92f, 1.f, 3, 1, 4.5f, 2.2f, -1.f);
			Burst(p, 18, 2.2f, .22f, .6f, 1.f, 1.f, .7f, 2, 1, .2f, 0, .4f);
			break;
		case SUM_FX_SPIKE:
			Burst(p, 24, 1.6f, .22f, .9f, .55f, .42f, .28f, 3, 0, -1.8f, 1.4f, 1.6f);
			Burst(p, 14, 2.f, .16f, .7f, .4f, .32f, .22f, 2, 0, .8f, 0, .3f);
			break;
		case SUM_FX_WIND:
			Burst(p, 36, 4.2f, .14f, .7f, .75f, .95f, .85f, 6, 1, .1f, .4f, .2f);
			break;
		case SUM_FX_WAVE:
			Burst(p, 40, 2.4f, .28f, 1.f, .25f, .55f, 1.f, 1, 1, .35f, .15f, .8f, .7f);
			Burst(p + v3(0, .1f, 0), 12, 1.f, .5f, .8f, .4f, .7f, 1.f, 1, 1, 0, 0, .2f);
			break;
		case SUM_FX_HOLY:
			Burst(p, 26, .8f, .16f, 1.2f, 1.f, .92f, .55f, 3, 1, -2.2f, 1.5f, 2.f);
			Burst(p, 16, 1.4f, .2f, .8f, 1.f, 1.f, .75f, 2, 1, -.3f, 0, 1.2f);
			break;
		case SUM_FX_DARK:
			Burst(p + v3(0, 1.2f, 0), 34, 2.8f, .2f, 1.f, .35f, .12f, .55f, 2, 1, 1.2f, .3f, -.4f);
			Burst(p, 10, .4f, .6f, .9f, .15f, .05f, .2f, 1, 1, 0, 0, 0);
			break;
		case SUM_FX_MIASMA:
			Burst(p + v3(0, .4f, 0), 32, .7f, .34f, 1.3f, .45f, .85f, .25f, 1, 1, -.15f, 0, .35f, .8f);
			break;
		case SUM_FX_ROAR:
			Burst(p, 28, 3.6f, .18f, .75f, 1.f, .82f, .4f, 2, 1, .2f, 0, .6f);
			Burst(m_sumPos + v3(0, m_sumAct.height * .6f, 0), 16, 2.2f, .16f, .6f, 1.f, .7f, .3f, 1, 1, 0, 0, .2f);
			break;
		case SUM_FX_SLEEP:
			Burst(p + v3(0, 1.1f, 0), 22, .6f, .16f, 1.4f, .85f, .75f, 1.f, 6, 1, -.25f, 0, .15f);
			break;
		default:
			Burst(p, 20, 1.8f, .12f, .8f, .8f, .8f, .85f, 3, 1, .4f, .8f, .1f);
			break;
		}
		if (m_sumRank >= 1) {
			float cr, cg, cb;
			SumFxRgb(m_sumFx, cr, cg, cb);
			int supreme = m_sumRank >= 2;
			Burst(p, supreme ? 28 : 14, supreme ? 4.2f : 2.4f, supreme ? 0.22f : 0.14f, 1.1f, cr, cg, cb, 2, 1, 0.2f, 0.15f, 1.6f);
			if (supreme) {
				Burst(p + v3(0, 2.8f, 0), 16, 5.5f, 0.1f, 0.7f, 1.f, 0.95f, 0.75f, 3, 1, 6.f, 1.2f, 0.2f);
				Burst(p, 10, 0.4f, 0.7f, 0.9f, cr, cg, cb, 1, 1, 0.f, 0.f, 0.f);
			}
		}
	}
	if (m_sumRank >= 2) m_flashWhite = max(m_flashWhite, 0.72f);
	else if (m_sumRank >= 1) m_flashWhite = max(m_flashWhite, 0.28f);
}

void Game::DrawSummonGate()
{
	if (!m_sumOn || m_cutStage >= 4) return;
	int leaving = m_sumHit && (m_cutStage >= 3 || m_cutStageT >= SummonStrikeSpan());
	int phase = leaving ? 2 : (m_cutStage == 2 ? 1 : 0);
	float u = 0.f;
	if (phase == 0) u = m_cutStageT / max(0.2f, CutIntroLen());
	else if (phase == 1) u = m_cutStageT / SummonStrikeSpan();
	else {
		float t = m_cutStage >= 3 ? m_cutStageT : (m_cutStageT - SummonStrikeSpan());
		if (t < 0.f) t = 0.f;
		u = t / SummonDepartSpan();
	}
	if (u < 0.f) u = 0.f;
	if (u > 1.f) u = 1.f;
	float amp = SumAmp(phase, u);
	if (amp < 0.03f) return;
	int th = SumTheater(m_sumFx);
	V3 fwd = SumFwd(m_sumFrom, m_sumTo);
	float yaw = atan2f(fwd.x, fwd.z);
	V3 at = m_sumFrom + v3(0, 0.25f, 0);
	float sx = 0.55f * amp, sy = 0.7f * amp, sz = 0.55f * amp;
	DWORD tint = RGBA8(255, 140, 40);
	if (phase >= 2 && th == 0) {
		float face = 0, dis = 0;
		int hide = 0;
		SumPose(th, SumAtOf(m_seqSkill), SumIndexOf(m_seqSkill), 2, 1.f, m_sumFrom, m_sumTo, at, face, dis, hide);
	}
	switch (th) {
	case 0:
		sx = sz = 0.62f * amp;
		sy = 0.85f * amp;
		if (phase < 2) at = m_sumFrom + v3(0, 0.2f + amp * 0.25f, 0);
		tint = RGBA8(255, 110, 24);
		break;
	case 1:
		sx = sz = 0.28f * amp;
		sy = 1.55f * amp;
		at = m_sumFrom + v3(0, sy * 0.45f, 0);
		tint = RGBA8(186, 224, 255);
		break;
	case 2:
		sx = sz = 0.2f * amp;
		sy = 2.3f * amp;
		at = m_sumFrom + v3(0, 1.5f, 0);
		tint = RGBA8(170, 205, 255);
		break;
	case 3:
	case 11:
		sx = 1.7f * amp;
		sy = 0.045f;
		sz = 0.26f * amp;
		at = v3((phase >= 2 ? m_sumPos.x : m_sumFrom.x), 0.04f, (phase >= 2 ? m_sumPos.z : m_sumFrom.z));
		tint = RGBA8(42, 30, 18);
		break;
	case 4:
		sx = sy = sz = 0.75f * amp;
		at = m_sumPos + v3(0, 0.55f, 0);
		tint = RGBA8(190, 235, 215);
		break;
	case 5: {
		float ride = phase <= 0 ? Smooth01(u / 0.92f) : (phase == 1 ? Smooth01((u - 0.38f) / 0.62f) : Smooth01((u - 0.2f) / 0.6f));
		V3 a = phase <= 0 ? (m_sumFrom - fwd * 5.2f) : (phase == 1 ? m_sumFrom : m_sumTo);
		V3 b = phase <= 0 ? m_sumFrom : (phase == 1 ? m_sumTo : (m_sumFrom - fwd * 4.f));
		at = Lerp(a, b, ride) + v3(0, 0.3f * amp, 0);
		sx = 2.5f * amp;
		sy = 0.75f * amp;
		sz = 0.42f * amp;
		tint = RGBA8(36, 108, 230);
		break;
	}
	case 6:
		sx = sz = 0.38f * amp;
		sy = 2.1f * amp;
		at = m_sumFrom + v3(0, 1.15f, 0);
		tint = RGBA8(255, 228, 150);
		break;
	case 7:
		sx = sz = 1.05f * amp;
		sy = 0.16f * amp;
		at = m_sumFrom + v3(0, 0.08f, 0);
		tint = RGBA8(28, 10, 48);
		break;
	case 8:
		sx = sy = sz = 0.85f * amp;
		at = m_sumFrom + v3(0, 0.45f, 0);
		tint = RGBA8(78, 168, 48);
		break;
	case 9:
		sx = sz = 1.35f * amp;
		sy = 0.07f;
		at = m_sumFrom + v3(0, 0.05f, 0);
		tint = RGBA8(150, 118, 72);
		break;
	default:
		sx = sy = sz = 0.6f * amp;
		at = m_sumFrom + v3(0, 0.85f, 0);
		tint = RGBA8(168, 146, 235);
		break;
	}
	if (m_sumRank >= 2) { sx *= 1.55f; sy *= 1.45f; sz *= 1.55f; }
	else if (m_sumRank >= 1) { sx *= 1.22f; sy *= 1.18f; sz *= 1.22f; }
	DrawParams sig = {};
	sig.emissive = 1.f;
	sig.flash = .8f;
	sig.rim = 1.f;
	sig.tint = tint;
	M4 w = MMul(MMul(MScale(sx, sy, sz), MRotY(yaw)), MTrans(at.x, at.y, at.z));
	m_r.DrawStatic(m_lib.orb, w, sig);
	if (m_sumRank >= 1) {
		float k = m_sumRank >= 2 ? 2.1f : 1.45f;
		M4 w2 = MMul(MMul(MScale(sx * k, sy * 0.28f, sz * k), MRotY(yaw + m_time * (m_sumRank >= 2 ? 1.4f : 0.8f))), MTrans(at.x, 0.06f, at.z));
		DrawParams ring = sig;
		ring.tint = m_sumRank >= 2 ? RGBA8(255, 236, 170) : tint;
		m_r.DrawStatic(m_lib.orb, w2, ring);
	}
	if (m_sumRank >= 2) {
		M4 w3 = MMul(MMul(MScale(sx * 0.28f, sy * 2.4f, sz * 0.28f), MRotY(yaw)), MTrans(at.x, at.y + sy, at.z));
		DrawParams beam = sig;
		beam.tint = RGBA8(255, 250, 220);
		m_r.DrawStatic(m_lib.orb, w3, beam);
	}
}

// 0攻撃 1射撃 2魔法 3回復 4補助 5戦技 6陣形 7召喚
static int CutFamily(int kind, int skill, int pat)
{
	if (kind == 1) return 5;
	if (kind == 2) return 6;
	if (kind == 3) return 7;
	if (skill >= 0) {
		const SkillDef& sd = SkillInfo(skill);
		if (sd.kind == SK_HEAL) return 3;
		if (sd.kind == SK_BUFF) return 4;
		if (sd.kind == SK_MAGIC) return 2;
	}
	if (pat == 4) return 1;
	return 0;
}

// 攻撃者の真後ろ（軸上で横が足りない）と、受け手が画角の外に出る向きを横からの三者構図に戻す。
static void CutSeeBoth(V3 a, V3 d, float h, int strike, V3& look, V3& eye)
{
	V3 chestA = a + v3(0, h * 0.52f, 0);
	V3 chestD = d + v3(0, 0.66f, 0);
	V3 axis = chestD - chestA;
	axis.y = 0;
	float span = Len(axis);
	if (span < 0.35f) {
		axis = v3(1.f, 0, 0);
		span = 2.3f;
		chestD = chestA + axis * span;
	} else axis = axis * (1.f / span);
	V3 flank = v3(-axis.z, 0, axis.x);
	V3 fromA = eye - chestA;
	if (Dot(fromA, flank) < 0.f) flank = flank * -1.f;
	float along = Dot(fromA, axis);
	float lateral = fabsf(Dot(fromA, flank));
	float rear = Clampf((-along - 0.05f) / 1.15f, 0.f, 1.f);
	float occlude = Clampf((1.85f - lateral) / 1.85f, 0.f, 1.f);
	float fix = rear * occlude;
	V3 fwd = look - eye;
	float flen = Len(fwd);
	float foeAng = 0.f;
	if (flen > 0.2f) {
		fwd = fwd * (1.f / flen);
		V3 toF = chestD - eye;
		float tl = Len(toF);
		if (tl > 0.05f) {
			float c = Dot(toF, fwd) / tl;
			if (c < 0.2f) fix = max(fix, Clampf((0.2f - c) / 0.55f, 0.f, 1.f));
			else if (c < 0.55f) fix = max(fix, Clampf((0.55f - c) / 1.6f, 0.f, 0.28f));
			foeAng = acosf(Clampf(c, -1.f, 1.f));
		}
	} else fix = 1.f;
	if (strike && foeAng > 0.85f)
		fix = max(fix, Clampf((foeAng - 0.85f) / 0.7f, 0.f, 0.65f));
	float dist = span * 0.34f + 3.2f;
	if (dist < 3.4f) dist = 3.4f;
	if (dist > 7.6f) dist = 7.6f;
	V3 wantL = Lerp(chestA, chestD, 0.48f);
	V3 wantE = wantL + flank * (dist * 1.05f) + axis * (dist * 0.08f);
	float elev = eye.y - look.y;
	if (elev < 0.45f) elev = 0.55f;
	if (elev > 2.8f) elev = 2.8f;
	wantE.y = wantL.y + elev;
	if (fix > 0.001f) {
		look = Lerp(look, wantL, fix * 0.55f);
		eye = Lerp(eye, wantE, fix);
	}
	V3 sep = eye - look;
	float sl = Len(sep);
	if (sl < 1.7f) {
		if (sl < 0.05f) eye = wantE;
		else eye = look + sep * (1.7f / sl);
	}
}

// 今の画角に体が収まらないときだけ、同じ側から引いて頭から足までを入れる。
// 隣の小さいキャラも枠に残るので、巨体との差がそのまま見える。
static void CutPullToFit(V3& look, V3& eye, const V3* pt, int nPt, float fovy, float aspect)
{
	if (!pt || nPt <= 0) return;
	if (fovy < 0.2f) fovy = 0.2f;
	if (aspect < 0.3f) aspect = 0.3f;
	V3 back = eye - look;
	float dist0 = Len(back);
	if (dist0 < 0.25f) {
		back = v3(0.f, 0.42f, -1.f);
		dist0 = 3.4f;
	}
	back = back * (1.f / dist0);
	auto inside = [&](const V3& e, const V3& l) -> int {
		V3 fwd = l - e;
		float fl = Len(fwd);
		if (fl < 0.05f) return 0;
		fwd = fwd * (1.f / fl);
		V3 right = Cross(v3(0.f, 1.f, 0.f), fwd);
		float rl = Len(right);
		if (rl < 0.001f) right = v3(1.f, 0.f, 0.f);
		else right = right * (1.f / rl);
		V3 up = Cross(fwd, right);
		float tanV = tanf(fovy * 0.5f) * 0.84f;
		float tanH = tanV * aspect;
		for (int i = 0; i < nPt; i++) {
			V3 to = pt[i] - e;
			float along = Dot(to, fwd);
			if (along < 0.25f) return 0;
			if (fabsf(Dot(to, right)) > along * tanH) return 0;
			if (fabsf(Dot(to, up)) > along * tanV) return 0;
		}
		return 1;
	};
	if (inside(eye, look)) return;
	float minX = pt[0].x, maxX = pt[0].x;
	float minY = pt[0].y, maxY = pt[0].y;
	float minZ = pt[0].z, maxZ = pt[0].z;
	for (int i = 1; i < nPt; i++) {
		if (pt[i].x < minX) minX = pt[i].x;
		if (pt[i].x > maxX) maxX = pt[i].x;
		if (pt[i].y < minY) minY = pt[i].y;
		if (pt[i].y > maxY) maxY = pt[i].y;
		if (pt[i].z < minZ) minZ = pt[i].z;
		if (pt[i].z > maxZ) maxZ = pt[i].z;
	}
	V3 center = v3((minX + maxX) * 0.5f, (minY + maxY) * 0.5f, (minZ + maxZ) * 0.5f);
	float lo = 1.4f;
	float hi = dist0 > 1.4f ? dist0 : 1.4f;
	if (!inside(center + back * hi, center)) {
		for (int step = 0; step < 10; step++) {
			if (hi >= 24.f) { hi = 24.f; break; }
			hi *= 1.38f;
			if (inside(center + back * hi, center)) break;
		}
		if (hi > 24.f) hi = 24.f;
	}
	for (int i = 0; i < 12; i++) {
		float mid = (lo + hi) * 0.5f;
		if (inside(center + back * mid, center)) hi = mid;
		else lo = mid;
	}
	look = center;
	eye = center + back * hi;
}

static void CutLeaveCam(int fam, float u, V3 focus, float h, V3 posA, V3 posD, V3& look, V3& eye)
{
	if (u < 0.f) u = 0.f;
	if (u > 1.f) u = 1.f;
	float e = u * u * (3.f - 2.f * u);
	look = focus + v3(0, h * .45f, 0);
	if (fam == 1) {
		look = Lerp(posD + v3(0, .55f, 0), focus + v3(0, h * .5f, 0), e);
		eye = look + v3(Lerpf(1.15f, 3.4f, e), Lerpf(.35f, 1.7f, e), Lerpf(-1.7f, -.35f, e));
	} else if (fam == 2) {
		float ang = sinf(e * 2.1f) * 1.05f;
		float rad = Lerpf(1.7f, 3.8f, e);
		look = focus + v3(0, Lerpf(h * .4f, h * .9f, e), 0);
		eye = look + v3(cosf(ang) * rad, Lerpf(.6f, 2.8f, e), sinf(ang) * rad);
	} else if (fam == 3) {
		look = focus + v3(0, Lerpf(h * .35f, h * .85f, e), 0);
		eye = look + v3(Lerpf(.35f, .9f, e), Lerpf(.55f, 2.4f, e), Lerpf(-1.7f, -2.9f, e));
	} else if (fam == 4) {
		float ang = 0.45f + sinf(e * 1.4f) * 0.55f;
		float rad = Lerpf(2.1f, 4.2f, e);
		eye = look + v3(cosf(ang) * rad, Lerpf(1.05f, 2.7f, e), sinf(ang) * rad);
	} else if (fam == 5) {
		look = Lerp(posA + v3(0, h * .5f, 0), focus + v3(0, h * .7f, 0), e);
		eye = look + v3(Lerpf(.8f, 3.5f, e * e), Lerpf(.45f, 2.3f, e), Lerpf(-1.15f, -2.7f, e));
	} else if (fam == 6) {
		look = focus + v3(0, Lerpf(.6f, .2f, e), 0);
		eye = look + v3(Lerpf(2.3f, .35f, e), Lerpf(1.6f, 6.4f, e), Lerpf(-2.5f, -.5f, e));
	} else {
		float ang = -0.25f + sinf(e * 1.6f) * 0.55f;
		float rad = Lerpf(2.5f, 4.6f, e);
		eye = look + v3(sinf(ang) * rad, Lerpf(.85f, 1.9f, e), -cosf(ang) * rad);
	}
}

void Game::DrawCc0Props(const Particle* ps, int nPart, const CutFxPt* fx, int nfx)
{
	if (!m_lib.cutCc0[0].vb && !m_lib.cutCc0[3].vb) return;
	int drawn = 0;
	auto put = [&](int slot, V3 p, float sx, float sy, float sz, float spin, DWORD tint, float emi, int two) {
		if (drawn >= 56) return;
		if (slot < 0 || slot >= 8 || !m_lib.cutCc0[slot].vb) return;
		drawn++;
		DrawParams dp;
		dp.noTess = 1;
		dp.tint = tint;
		dp.emissive = emi;
		dp.rim = 0.4f;
		dp.twoSided = two;
		M4 w = MMul(MMul(MScale(sx, sy, sz), MMul(MRotX(spin * 0.73f), MRotY(spin))), MTrans(p.x, p.y, p.z));
		m_r.DrawStatic(m_lib.cutCc0[slot], w, dp);
	};
	auto rgb = [](float r, float g, float b, float a) -> DWORD {
		int ir = (int)(r * 255.f + 0.5f), ig = (int)(g * 255.f + 0.5f), ib = (int)(b * 255.f + 0.5f);
		int ia = (int)(a * 255.f + 0.5f);
		if (ir < 0) ir = 0; if (ir > 255) ir = 255;
		if (ig < 0) ig = 0; if (ig > 255) ig = 255;
		if (ib < 0) ib = 0; if (ib > 255) ib = 255;
		if (ia < 0) ia = 0; if (ia > 255) ia = 255;
		return (DWORD)(ir | (ig << 8) | (ib << 16) | (ia << 24));
	};
	if (fx && nfx > 0) {
		int n = nfx > 160 ? 160 : nfx;
		for (int i = 0; i < n; i++) {
			int k = (int)(fx[i].sz[1] + 0.5f);
			float s = fx[i].sz[0];
			if (s < 0.04f) continue;
			V3 p = v3(fx[i].p[0], fx[i].p[1], fx[i].p[2]);
			float spin = fx[i].sz[2] + i * 0.7f;
			DWORD col = rgb(fx[i].c[0], fx[i].c[1], fx[i].c[2], fx[i].c[3]);
			float heat = fx[i].sz[3];
			if (k == CFX_ROCK) put(i % 3, p, s * 0.9f, s * 0.75f, s * 0.9f, spin, col, heat * 0.35f, 0);
			else if (k == CFX_ICE) put(3, p, s * 0.55f, s * 1.15f, s * 0.55f, spin, col, 0.15f, 0);
			else if (k == CFX_HEAL) put(4, p, s * 0.9f, s * 0.22f, s * 0.55f, spin, col, 0.25f, 1);
			else if (k == CFX_DUST) put(6, p, s * 0.7f, s * 0.45f, s * 0.7f, spin, col, 0.f, 0);
			else if (k == CFX_SLASH || k == CFX_ARROW) put(5, p, s * 1.15f, s * 0.12f, s * 0.28f, spin, col, 0.2f, 1);
			else if (k == CFX_PILLAR) put(7, p, s * 0.42f, s * 1.35f, s * 0.42f, spin * 0.2f, col, 0.35f, 0);
			else if (k == CFX_CRACK) put(6, p, s * 0.35f, s * 0.22f, s * 0.35f, spin, col, 0.05f, 0);
		}
	}
	if (ps && nPart > 0) {
		int n = nPart > 4096 ? 4096 : nPart;
		for (int i = 0; i < n; i++) {
			const Particle& q = ps[i];
			if (q.life <= 0.f || q.wxHit != 0 || q.add != 0) continue;
			if (q.shape != 0 && q.shape != 3) continue;
			if (q.size < 0.16f) continue;
			V3 p = q.p;
			DWORD col = rgb(q.r, q.g, q.b, q.a);
			float spin = q.spin + i * 0.4f;
			if (q.shape == 3) put(3, p, q.size * 0.8f, q.size * 1.3f, q.size * 0.8f, spin, col, 0.1f, 0);
			else put(i % 3, p, q.size * 1.05f, q.size * 0.85f, q.size * 1.05f, spin, col, 0.05f, 0);
		}
	}
	if (m_seqCut && m_cutKind == 2) {
		BOOL playerCast = m_cutA >= 0 && m_cutA < m_b.nUnits && m_b.u[m_cutA].team == TEAM_PLAYER;
		const V3* fp = playerCast ? m_cutAllyPos : m_cutFoePos;
		int fn = playerCast ? m_cutAllyN : m_cutFoeN;
		for (int i = 0; i < fn && i < 8; i++)
			put(5, fp[i] + v3(0, 0.04f, 0), 0.28f, 0.06f, 0.16f, m_time * 0.4f + i, RGBA8(220, 210, 190), 0.15f, 1);
	} else if (m_seqCut && m_cutKind == 1 && m_seqSkill >= 0) {
		const SkillDef& sd = SkillInfo(m_seqSkill);
		V3 a = m_cutPosA;
		if (sd.kind == SK_HEAL || sd.effect == EF_RAISE) {
			for (int i = 0; i < 5; i++) {
				float ang = m_time * 0.8f + i * 1.2566f;
				put(4, a + v3(cosf(ang) * 0.7f, 0.35f + i * 0.12f, sinf(ang) * 0.7f), 0.34f, 0.08f, 0.2f, ang, RGBA8(255, 236, 210), 0.2f, 1);
			}
			if (sd.effect == EF_RAISE) put(7, (m_cutD >= 0 ? m_cutPosD : a) + v3(0, 0.2f, 0), 0.28f, 1.4f, 0.28f, 0.2f, RGBA8(255, 244, 210), 0.45f, 0);
		} else if (IsCraftSuper(m_seqSkill)) {
			put(7, a + v3(0, 0.15f, 0), 0.34f, 1.8f, 0.34f, m_time * 0.25f, RGBA8(255, 236, 200), 0.4f, 0);
			for (int i = 0; i < 4; i++) {
				float ang = m_time * 1.1f + i * 1.5708f;
				put(5, a + v3(cosf(ang) * 1.15f, 0.7f, sinf(ang) * 1.15f), 0.42f, 0.08f, 0.16f, ang, RGBA8(230, 220, 200), 0.25f, 1);
			}
		} else if (sd.kind == SK_PHYS) {
			for (int i = 0; i < 3; i++) {
				float ang = m_time * 1.4f + i * 2.094f;
				put(5, a + v3(0.4f, 0.85f, sinf(ang) * 0.55f), 0.36f, 0.07f, 0.14f, ang, RGBA8(210, 205, 190), 0.12f, 1);
			}
		}
	}
}

void Game::DrawCutIn3D()
{
	m_r.SetTheme(m_b.map.theme);
	m_r.SetStageId(m_b.stage);
	Env e;
	ThemeEnv(m_b.map.theme, e);
	DWORD ec = m_seqSkill >= 0 ? ElemColor(SkillInfo(m_seqSkill).element) : RGBA8(255, 240, 200);
	V3 look, eye;
	float t = m_time;
	auto centerOf = [&](const V3* p, int n) {
		V3 c = v3(0, .7f, 0);
		if (n <= 0) return c;
		c = v3(0, 0, 0);
		for (int i = 0; i < n; i++) c = c + p[i];
		c = c * (1.f / n);
		c.y += .72f;
		return c;
	};
	if (m_cutKind == 1) {
		V3 a = m_cutPosA;
		float h = m_cutA >= 0 ? m_act[m_cutA].height : 1.f;
		if (h > 1.32f && !(m_cutA >= 0 && m_act[m_cutA].proc == 3)) h = 1.32f;
		look = a + v3(0, h * .55f, 0);
		if (m_cutStage == 3) {
			BOOL ougi = IsCraftSuper(m_seqSkill);
			CutLeaveCam(5, m_cutStageT / (ougi ? 2.6f : 1.7f), look, h, m_cutPosA, m_cutPosD, look, eye);
		} else if (m_cutStage == 1) {
			float u = Smooth01(m_cutStageT / max(.4f, CutIntroLen()));
			BOOL ougi = IsCraftSuper(m_seqSkill);
			float ang = sinf(t * (ougi ? 0.32f : 0.5f)) * (ougi ? 0.95f : 0.7f);
			float rad = ougi ? Lerpf(4.8f, 2.5f, u) : Lerpf(3.4f, 2.0f, u);
			float elev = ougi ? Lerpf(2.9f, 1.25f, u) : Lerpf(0.55f, 1.45f, u);
			eye = look + v3(sinf(ang) * (ougi ? 1.6f : 0.85f), elev, -rad);
		} else if (m_cutStage == 2) {
			BOOL ougi = IsCraftSuper(m_seqSkill);
			float u = Smooth01(min(1.f, m_cutStageT / (ougi ? 2.6f : 1.6f)));
			float ang = -0.4f - sinf(u * 1.2f) * (ougi ? 0.7f : 0.4f);
			float dist = Lerpf(ougi ? 5.6f : 4.2f, ougi ? 2.6f : 2.3f, u);
			look = Lerp(a + v3(0, h * .5f, 0), (m_cutFoeN > 0 ? m_cutFoePos[0] : v3(.8f, 0, 0)) + v3(0, .7f, 0), u * .55f);
			eye = v3(sinf(ang) * dist, Lerpf(ougi ? 3.1f : 2.2f, ougi ? 1.15f : .9f, u), -cosf(ang) * dist);
			if (m_shake > .3f) eye = Lerp(eye, look, .16f);
		} else {
			look = a + v3(0, h * .4f, 0);
			eye = look + v3(1.8f, .35f, -1.4f);
		}
	} else if (m_cutKind == 2) {
		look = centerOf(m_cutAllyPos, m_cutAllyN);
		if (m_cutFoeN > 0) look = Lerp(look, centerOf(m_cutFoePos, m_cutFoeN), .28f);
		if (m_cutStage == 3) {
			CutLeaveCam(6, m_cutStageT / 0.62f, look, 1.f, m_cutPosA, m_cutPosD, look, eye);
		} else if (m_cutStage == 1) {
			float u = Smooth01(m_cutStageT / max(.4f, CutIntroLen()));
			eye = look + v3(Lerpf(-3.2f, 1.5f, u), Lerpf(1.2f, 2.5f, u), Lerpf(-0.35f, -3.2f, u));
		} else if (m_cutStage == 2) {
			float u = Smooth01(min(1.f, m_cutStageT / 1.8f));
			int form = m_seqSkill >= 0 ? FormOf(m_seqSkill) : 0;
			float flank = (form == FM_PINCER || form == FM_WING || form == FM_CROSS || form == FM_CIRCLE) ? 3.8f : 2.1f;
			eye = look + v3(Lerpf(2.6f, 0.35f, u), Lerpf(1.45f, 2.7f, u), Lerpf(-flank, -1.35f, u));
			if (m_shake > .3f) eye = Lerp(eye, look, .08f);
		} else {
			eye = look + v3(.4f, 5.4f, -1.2f);
		}
	} else if (m_cutKind == 3) {
		int leaving = m_cutStage >= 3 || (m_sumHit && m_cutStageT >= SummonStrikeSpan());
		int th = SumTheater(m_sumFx);
		V3 beast = m_sumOn ? m_sumPos : m_cutPosA;
		float bh = m_sumOn ? m_sumAct.height : .8f;
		look = beast + v3(0, min(bh * .42f, 1.1f), 0);
		V3 foeC = (m_cutFoeN > 0 ? centerOf(m_cutFoePos, m_cutFoeN) : m_sumTo) + v3(0, .4f, 0);
		V3 fwd = m_sumOn ? SumFwd(m_sumFrom, m_sumTo) : v3(0, 0, 1);
		if (m_cutStage == 1 && m_sumU < 0.62f) {
			V3 gate = (th == 5) ? (m_sumFrom - fwd * 2.6f) : m_sumFrom;
			look = Lerp(gate + v3(0, 0.65f, 0), look, Smooth01((m_sumU - 0.4f) / 0.22f));
		} else if (!leaving && m_cutFoeN > 0)
			look = Lerp(look, foeC, m_sumHit ? .3f : .14f);
		float ang = atan2f(fwd.x, fwd.z);
		float high = (th == 0 || th == 2 || th == 4 || th == 6) ? 1.7f : 1.2f;
		if (leaving) {
			float t = m_cutStage >= 3 ? m_cutStageT : (m_cutStageT - SummonStrikeSpan());
			if (t < 0.f) t = 0.f;
			float u = t / max(0.2f, SummonDepartNeed());
			if (u > 1.f) u = 1.f;
			V3 who = m_sumFrom + v3(0, 0.95f, 0);
			look = Lerp(look, who, Smooth01(min(1.f, u * 1.6f)));
			eye = who + v3(sinf(ang + 0.9f) * 3.2f, 1.45f, cosf(ang + 0.9f) * 3.2f);
		} else if (m_cutStage == 1) {
			float u = m_cutStageT / max(.4f, CutIntroLen());
			float rad = Lerpf(3.2f, 2.2f, u);
			eye = look + v3(sinf(ang + 0.6f) * rad, Lerpf(high + 0.8f, high, u), cosf(ang + 0.6f) * rad);
		} else if (m_cutStage == 2) {
			float spin = sinf(m_cutStageT * (th == 0 || th == 2 ? 0.7f : 0.45f)) * 0.62f;
			float dist = Lerpf(5.4f, 2.5f, Smooth01(min(1.f, m_cutStageT / max(0.4f, SummonStrikeSpan() * 0.55f))));
			eye = look + v3(sinf(ang + 0.35f + spin) * dist, high + 0.45f, cosf(ang + 0.35f + spin) * dist);
			if (m_sumHit && m_cutFoeN > 0) {
				look = Lerp(look, foeC, 0.62f);
				V3 ax = foeC - beast;
				ax.y = 0;
				if (Len(ax) < 0.2f) ax = fwd;
				else ax = Norm(ax);
				V3 fl = v3(-ax.z, 0, ax.x);
				eye = Lerp(eye, foeC - ax * 1.15f + fl * 2.5f + v3(0, 1.15f, 0), 0.4f);
			}
			if (m_shake > .3f) eye = Lerp(eye, look, .12f);
		} else {
			eye = look + v3(2.2f, 1.15f, -2.4f);
		}
		{
			int rk = SummonCutRank();
			if (rk >= 1) {
				float pull = rk >= 2 ? 1.28f : 1.12f;
				float lift = rk >= 2 ? 0.85f : 0.32f;
				eye = look + (eye - look) * pull + v3(0, lift, 0);
				if (rk >= 2 && m_cutStage == 1) {
					float su = m_cutStageT / max(0.4f, CutIntroLen());
					eye = eye + v3(0, Lerpf(2.4f, 0.f, Smooth01(su)), 0);
				}
			}
		}
	} else if (m_cutStage == 1 && m_seqSkill >= 0) {
		float u = Smooth01(m_cutStageT / max(.4f, CutIntroLen()));
		V3 a = m_cutPosA;
		float h = m_act[m_cutA].height;
		if (h > 1.32f && m_act[m_cutA].proc != 3) h = 1.32f;
		look = a + v3(0, h * .6f, 0);
		int pat = m_cutPat;
		if (pat == 1) eye = look + v3(Lerpf(0.9f, 0.45f, u), Lerpf(-.05f, .45f, u), Lerpf(-1.8f, -1.3f, u));
		else if (pat == 2) {
			float ang = sinf(u * 1.3f) * 0.55f;
			eye = look + v3(0.4f + sinf(ang) * 0.35f, .35f, -1.7f);
		} else if (pat == 3) eye = look + v3(Lerpf(.4f, .15f, u), Lerpf(.55f, .35f, u), Lerpf(-2.1f, -1.4f, u));
		else if (pat == 4) {
			eye = look + v3(Lerpf(-.2f, .3f, u), Lerpf(.4f, .55f, u), Lerpf(-2.0f, -1.5f, u));
			look = Lerp(look, m_cutPosD + v3(0, .5f, 0), u * .35f);
		} else if (pat == 5) eye = look + v3(Lerpf(0.8f, 0.4f, u), Lerpf(.05f, .85f, u), Lerpf(-1.7f, -1.3f, u));
		else if (pat == 6) eye = look + v3(Lerpf(.2f, 1.5f, u), Lerpf(2.4f, 1.1f, u), Lerpf(-1.8f, -1.2f, u));
		else if (pat == 7) eye = look + v3(Lerpf(0.45f, 1.35f, u), Lerpf(1.6f, .7f, u), Lerpf(-1.5f, -1.1f, u));
		else if (pat == 8) eye = look + v3(Lerpf(1.2f, .8f, u), Lerpf(-.15f, .25f, u), Lerpf(-1.5f, -.8f, u));
		else if (pat == 9) eye = look + v3(Lerpf(0.35f, 1.6f, u), Lerpf(.9f, .45f, u), Lerpf(-1.6f, -1.2f, u));
		else if (pat == 10) eye = look + v3(Lerpf(1.4f, .35f, u), Lerpf(2.15f, .55f, u), Lerpf(-2.15f, -.9f, u));
		else if (pat == 11) {
			look = v3(0, .8f, 0);
			eye = look + v3(Lerpf(.3f, 1.6f, u), Lerpf(3.2f, 1.8f, u), Lerpf(-.4f, -2.2f, u));
		} else if (pat == 12) {
			float ang = sinf(u * 1.1f) * 0.5f;
			eye = look + v3(0.45f + sinf(ang) * 0.3f, .55f + u * .3f, -1.75f);
		} else if (pat == 13) eye = look + v3(Lerpf(0.5f, 0.9f, u), Lerpf(.15f, .7f, u), Lerpf(-1.8f, -1.25f, u));
		else eye = look + v3(Lerpf(0.7f, 0.4f, u), Lerpf(.1f, .25f, u), Lerpf(-1.5f, -1.15f, u));
	} else if (m_cutStage == 3) {
		V3 focus = v3(0, .72f, 0);
		float h = (m_cutA >= 0) ? m_act[m_cutA].height : 1.f;
		if (h > 1.32f && !(m_cutA >= 0 && m_act[m_cutA].proc == 3)) h = 1.32f;
		CutLeaveCam(CutFamily(0, m_seqSkill, m_cutPat), m_cutStageT / 0.62f, focus, h, m_cutPosA, m_cutPosD, look, eye);
	} else if (m_cutStage == 2 && CutSkillCam(m_cutStageT, look, eye)) {
		if (m_shake > .3f) eye = Lerp(eye, look, .1f);
	} else if (m_cutStage == 2) {
		float u = m_cutStageT;
		int spread = max(m_cutAllyN, m_cutFoeN);
		float baseY = (m_cutPosA.y + (m_cutD >= 0 ? m_cutPosD.y : m_cutPosA.y)) * 0.5f;
		look = v3(0, baseY + .72f, 0);
		float extra = max(0, spread - 1) * .55f;
		if (m_cutFoeN > 6) {
			int cols = m_cutFoeN > 12 ? 6 : 4;
			int rows = (m_cutFoeN + cols - 1) / cols;
			extra = 2.8f + rows * .5f;
		}
		float dist = (m_cutFoeN <= 0 ? 2.6f : 3.35f) + extra;
		dist = Lerpf(dist + .45f, dist, Smooth01(min(1.f, u * 1.4f)));
		float ang = -0.32f - sinf(u * 0.7f) * 0.28f;
		float elev = 1.15f + sinf(u * 1.7f) * .06f;
		int pat = m_cutPat;
		float h = (m_cutA >= 0) ? m_act[m_cutA].height : 1.f;
		if (h > 1.32f && !(m_cutA >= 0 && m_act[m_cutA].proc == 3)) h = 1.32f;
		if (pat == 1) { ang = -0.62f - sinf(u * 0.55f) * 0.16f; elev = 0.85f; dist *= 1.08f; }
		else if (pat == 2) { ang = 0.38f + sinf(u * 0.75f) * 0.26f; elev = 1.35f; }
		else if (pat == 3) { ang = -0.15f; elev = 0.55f; dist = Lerpf(2.6f, 2.15f, Smooth01(min(1.f, u))); look = Lerp(m_cutPosA, m_cutPosD, 0.62f) + v3(0, .55f, 0); }
		else if (pat == 4) { ang = 0.68f; elev = 0.95f; look = Lerp(m_cutPosA, m_cutPosD, .55f) + v3(0, .6f, 0); }
		else if (pat == 5) { ang = -0.72f - sinf(u * 0.5f) * 0.1f; elev = 0.55f; dist *= 1.15f; }
		else if (pat == 6) { ang = -0.2f; elev = 2.1f; dist *= 1.1f; }
		else if (pat == 7) { ang = -0.58f + sinf(u * 0.45f) * 0.18f; elev = 1.55f; }
		else if (pat == 8) { ang = 0.46f + sinf(u * 0.5f) * 0.2f; elev = 0.35f; }
		else if (pat == 9) { ang = -0.28f - sinf(u * 0.6f) * 0.3f; elev = 1.25f; dist *= 1.2f; }
		else if (pat == 10) { ang = -0.22f; elev = 0.7f; dist *= 0.88f; look = Lerp(m_cutPosA, m_cutPosD, 0.62f) + v3(0, .6f, 0); }
		else if (pat == 11) { ang = -0.36f - sinf(u * 0.4f) * 0.12f; elev = 2.4f; dist *= 1.25f; }
		else if (pat == 12) { ang = sinf(t * 0.35f) * 0.58f; elev = 1.1f; }
		else if (pat == 13) { ang = -0.42f - sinf(u * 0.55f) * 0.18f; elev = 0.95f; look = Lerp(m_cutPosA, m_cutPosD, 0.58f) + v3(0, h * .45f, 0); }
		eye = v3(sinf(ang) * dist, elev, -cosf(ang) * dist);
		if (m_shake > .3f) eye = Lerp(eye, look, .1f);
	} else {
		int spread = max(m_cutAllyN, m_cutFoeN);
		look = v3(0, .55f, 0);
		float sw = sinf(t * .4f) * .35f;
		float extra = max(0, spread - 1) * .75f;
		if (m_cutFoeN > 6) {
			int cols = m_cutFoeN > 12 ? 6 : 4;
			int rows = (m_cutFoeN + cols - 1) / cols;
			extra = 3.4f + rows * .55f;
		}
		float dist = (m_cutFoeN <= 0 ? 2.8f : 3.8f) + extra;
		float yaw = .3f + sw + (m_cutPat % 5) * .12f;
		float elev = 1.05f + (m_cutPat == 6 || m_cutPat == 11 ? .55f : 0.f);
		eye = v3(yaw, elev, -dist);
		if (m_shake > .3f) { eye = Lerp(eye, look, .12f); }
	}
	if (m_shake > 0) look = look + v3(m_rng.F(-1, 1), m_rng.F(-1, 1), 0) * (m_shake * .03f);
	// 飛行は足元が浮く。カメラは地上の立ち位置のままなので、その分だけ頭が上に切れる。
	{
		float lift = 0.f;
		auto take = [&](int id) {
			if (id < 0 || id >= m_b.nUnits) return;
			float h = m_b.u[id].hover;
			if (h > lift) lift = h;
		};
		for (int i = 0; i < m_cutAllyN; i++) take(m_cutAlly[i]);
		for (int i = 0; i < m_cutFoeN; i++) take(m_cutFoe[i]);
		take(m_cutA);
		if (m_cutD >= 0) take(m_cutD);
		if (lift > 1.2f) lift = 1.2f;
		look.y += lift;
		eye.y += lift;
	}
	{
		V3 camA = m_cutPosA;
		V3 camD = m_cutPosD;
		int haveD = (m_cutD >= 0) ? 1 : 0;
		if (m_cutKind == 3 && m_sumOn) camA = m_sumPos;
		if (m_cutFoeN > 0) {
			camD = v3(0, 0, 0);
			for (int i = 0; i < m_cutFoeN; i++) camD = camD + m_cutFoePos[i];
			camD = camD * (1.f / (float)m_cutFoeN);
			haveD = 1;
		}
		if (haveD) {
			float ch = 1.6f;
			if (m_cutA >= 0 && m_cutA < m_b.nUnits) ch = m_act[m_cutA].height;
			if (ch < 0.8f) ch = 0.8f;
			if (m_cutKind == 3 && m_sumOn && m_sumAct.height > 0.4f) ch = m_sumAct.height;
			CutSeeBoth(camA, camD, ch, m_cutStage == 2, look, eye);
		}
	}
	{
		enum { FIT_N = 512 };
		V3 fitPt[FIT_N];
		int fitN = 0;
		auto shownH = [&](const Actor& ac) -> float {
			float h = ac.height;
			if (h < 0.4f) h = 0.9f;
			if (ac.proc != 3 && h > 1.32f && h <= 2.05f) h = 1.32f;
			if (h > 12.f) h = 12.f;
			return h;
		};
		float tallest = 0.f;
		auto pushBody = [&](V3 feet, float h) {
			if (h > tallest) tallest = h;
			if (fitN > FIT_N - 4) return;
			float hw = h * 0.22f;
			if (hw < 0.32f) hw = 0.32f;
			fitPt[fitN++] = feet + v3(0, -0.04f, 0);
			fitPt[fitN++] = feet + v3(0, h + 0.16f, 0);
			fitPt[fitN++] = feet + v3(hw, h * 0.55f, 0);
			fitPt[fitN++] = feet + v3(-hw, h * 0.55f, 0);
		};
		for (int i = 0; i < m_cutAllyN; i++) {
			int id = m_cutAlly[i];
			if (id < 0 || id >= m_b.nUnits) continue;
			pushBody(ActorPos(id), shownH(m_act[id]));
		}
		for (int i = 0; i < m_cutFoeN; i++) {
			int id = m_cutFoe[i];
			if (id < 0 || id >= m_b.nUnits) continue;
			pushBody(ActorPos(id), shownH(m_act[id]));
		}
		if (fitN == 0 && m_cutA >= 0 && m_cutA < m_b.nUnits)
			pushBody(ActorPos(m_cutA), shownH(m_act[m_cutA]));
		if (m_sumOn && !m_sumHide) {
			float sh = m_sumAct.height > 0.4f ? m_sumAct.height : 1.6f;
			if (sh > 12.f) sh = 12.f;
			pushBody(m_sumPos, sh);
		}
		{
			float aspect = (float)m_w / (float)(m_h > 1 ? m_h : 1);
			CutPullToFit(look, eye, fitPt, fitN, 0.72f, aspect);
			float orbit = sinf(m_time * 0.45f) * 0.04f;
			V3 rel = eye - look;
			float cs = cosf(orbit), sn = sinf(orbit);
			eye = look + v3(rel.x * cs - rel.z * sn, rel.y, rel.x * sn + rel.z * cs);
		}
		if (m_fairyGhost && m_cutStage == 2) {
			float dur = m_fairyGhostDur > 0.05f ? m_fairyGhostDur : 3.35f;
			float u = Clampf(m_fairyGhostT / dur, 0.f, 1.f);
			V3 fp, fv;
			FairySample(u, 1, m_fairyGhostFrom, m_fairyGhostThru, m_fairyGhostPast, fp, fv);
			V3 homeEye = v3(0.15f, 1.38f, -2.15f);
			if (u < 0.52f) {
				look = fp + v3(0, 0.12f, 0);
				eye = homeEye;
			} else if (u < 0.81f) {
				V3 strike = m_fairyGhostThru + v3(0, 0.18f, 0);
				float t = Smooth01((u - 0.52f) / 0.16f);
				look = Lerp(fp + v3(0, 0.1f, 0), strike, t);
				eye = Lerp(homeEye, strike + v3(-1.7f, 0.9f, -3.5f), t);
			} else {
				look = fp + v3(0, 0.08f, 0);
				eye = fp + v3(-2.3f, 1.05f, -4.1f);
			}
		}
	}
	// カットシーン視認性保護: 段差や低アングルでレンズが床下へ潜り込んで前景が塞がるのを防ぐ
	{
		float floorRef = min(m_cutPosA.y, (m_cutD >= 0) ? m_cutPosD.y : m_cutPosA.y);
		if (eye.y < floorRef + 0.24f) eye.y = floorRef + 0.24f;
	}
	M4 view = MLookAtLH(eye, look, v3(0, 1, 0));
	float cutFov = 0.75f;
	if (!m_fairyGhost) {
		float hitPulse = (m_hitScreenMax > 0.01f && m_hitScreenT > 0.f) ? Clampf(m_hitScreenT / m_hitScreenMax, 0.f, 1.f) : 0.f;
		float stageTight = (m_cutStage == 1) ? -0.04f : ((m_cutStage == 2) ? -0.02f : 0.02f);
		cutFov = Clampf(0.75f + stageTight - hitPulse * 0.065f - min(m_shake, 1.f) * 0.02f, 0.64f, 0.80f);
	}
	M4 proj = MPerspLH(cutFov, (float)m_w / max(1, m_h), .05f, 680.f);
	m_r.SetCamera(view, proj, eye, m_time);
	// 敵が立つ +X へ、マップ上の相手の方向を回す。床は戦闘地点の高さ。
	M4 scene = CutSceneXform();
	m_r.SetSceneShift(scene);
	// 視点も地形も戦闘地点を原点にずらしてある。通常マップ・螺旋マップともに水面の高さだけ同じだけ下げる。
	const BOOL cutFloodOn = TacHasVar(m_b, TAC_VAR_FLOOD) && m_b.stampedeLine > 0;
	const float cutFloodY = cutFloodOn ? (TacFloodSurfaceY(m_b) - m_cutAnchor.y) : 0.f;
	if (cutFloodOn) m_r.SetFloodPlane(cutFloodY, 1, 1.f);
	else m_r.SetFloodPlane(0.f, 0, 0.f);
	m_r.SetFieldGrade(TacHasVar(m_b, TAC_VAR_GRAV) ? 1.f : 0.f, TacHasVar(m_b, TAC_VAR_RECOIL) ? 1.f : 0.f, Clampf(m_faultPulse, 0.f, 1.f), TacHasVar(m_b, TAC_VAR_FROST) ? 0.7f : 0.f);
	float sightXz[32];
	int sightN = 0;
	auto addSight = [&](int id) {
		if (id < 0 || id >= m_b.nUnits || sightN >= 16) return;
		V3 sp = ActorPos(id);
		sightXz[sightN * 2] = sp.x;
		sightXz[sightN * 2 + 1] = sp.z;
		sightN++;
	};
	for (int i = 0; i < m_cutAllyN; i++) addSight(m_cutAlly[i]);
	for (int i = 0; i < m_cutFoeN; i++) addSight(m_cutFoe[i]);
	if (m_sumOn && sightN < 16) {
		sightXz[sightN * 2] = m_sumPos.x;
		sightXz[sightN * 2 + 1] = m_sumPos.z;
		sightN++;
	}
	if (sightN <= 0) { sightXz[0] = 0.f; sightXz[1] = 0.f; sightN = 1; }
	m_r.SetSight(sightXz, sightN, 72.f);
	float cutHide = 0.f, cutSolid = 0.f;
	int fadeAbove = -1, fadeX = -1, fadeZ = -1;
	if (m_cutA >= 0 && m_cutA < m_b.nUnits && Map::In(m_b.u[m_cutA].x, m_b.u[m_cutA].z)) {
		const Unit& au = m_b.u[m_cutA];
		if ((int)m_b.map.At(au.x, au.z).nLay > au.deck + 1) { fadeAbove = au.deck; fadeX = au.x; fadeZ = au.z; }
	}
	float cutFadeY = -999.f;
	if (m_cutA >= 0 && m_cutA < m_b.nUnits) cutFadeY = m_b.u[m_cutA].py;
	else if (fadeAbove >= 0 && Map::In(fadeX, fadeZ)) cutFadeY = m_b.map.WalkY(fadeX, fadeZ, fadeAbove);
	m_r.SetFadeAbove(fadeAbove, fadeX, fadeZ, cutFadeY);
	float fogNear = 20.f, fogFar = cutFloodOn ? 220.f : 150.f;
	if (max(m_cutAllyN, m_cutFoeN) > 6) { fogNear = 24.f; fogFar = max(fogFar, 170.f); }
	{
		float camD = Len(eye - look);
		if (fogNear < camD + 10.f) fogNear = camD + 10.f;
		if (fogFar < fogNear + 90.f) fogFar = fogNear + 90.f;
	}
	m_r.SetFog(fogNear, fogFar, 0.18f, e.fog);
	float amb = e.amb;
	int hr = TacHour(m_b.weather);
	if (hr == HR_NIGHT || hr == HR_MOON || hr == HR_STAR) amb *= 0.92f;
	else if (hr == HR_DEEP) amb *= 0.88f;
	else if (hr == HR_ECLIPSE) amb *= 0.94f;
	else if (hr == HR_DUSK || hr == HR_DAWN) amb *= 0.97f;
	m_r.SetAmbient(e.ambSky, e.ambGnd, amb, e.hard);
	m_r.SetLight(HourLightDir(e.light, hr), look, 56.f);
	{
		// 他層の床も残す。視線の手前は焦点のキャラより前だけ半透明にする。
		m_r.SetCutDeck(-1);
		V3 fwd = Norm(look - eye);
		if (Len(fwd) < 0.01f) fwd = v3(0, 0, 1);
		float nearSub = Dot(look - eye, fwd);
		auto takeId = [&](int id) {
			if (id < 0 || id >= m_b.nUnits) return;
			V3 p = ActorPos(id);
			float h = m_act[id].height;
			if (h < 0.4f) h = 0.9f;
			if (m_act[id].proc != 3 && h > 1.32f) h = 1.32f;
			// 胸と裾の近い方。スカートは軸より前に出るので、境界は軸のすぐ奥に置く。
			float dC = Dot(p + v3(0, h * 0.45f, 0) - eye, fwd);
			float dH = Dot(p + v3(0, h * 0.08f, 0) - eye, fwd);
			float d = dC < dH ? dC : dH;
			if (d > 0.35f && d < nearSub) nearSub = d;
		};
		takeId(m_cutA);
		takeId(m_cutD);
		if (m_sumOn && !m_sumHide) {
			float h = m_sumAct.height > 0.4f ? m_sumAct.height : 1.2f;
			float dC = Dot(m_sumPos + v3(0, h * 0.45f, 0) - eye, fwd);
			float dH = Dot(m_sumPos + v3(0, h * 0.08f, 0) - eye, fwd);
			float d = dC < dH ? dC : dH;
			if (d > 0.35f && d < nearSub) nearSub = d;
		}
		if (nearSub < 0.6f) nearSub = Len(look - eye);
		// 手前の地形は切らず、長い帯で半透明にする。
		float solid = nearSub + 0.10f;
		float hide = solid - 3.2f;
		if (hide < 0.08f) hide = 0.08f;
		if (solid < hide + 0.35f) solid = hide + 0.35f;
		cutHide = hide;
		cutSolid = solid;
		m_r.SetCamNear(hide, solid, 1.f);
		m_r.SetCamFwd(fwd.x, fwd.y, fwd.z);
		{
			V3 ap = look;
			if (m_cutA >= 0 && m_cutA < m_b.nUnits) ap = ActorPos(m_cutA);
			m_r.SetCoverGhost(ap.x, ap.y, ap.z, ap.x, ap.y, ap.z, 0, 7.2f, ap.y, 1);
		}
	}
	int ids[CUT_ALLY_MAX + CUT_FOE_MAX];
	int nId = 0;
	int idCap = CUT_ALLY_MAX + CUT_FOE_MAX;
	for (int i = 0; i < m_cutAllyN && nId < idCap; i++) ids[nId++] = m_cutAlly[i];
	for (int i = 0; i < m_cutFoeN && nId < idCap; i++) ids[nId++] = m_cutFoe[i];
	if (nId == 0 && m_cutA >= 0) ids[nId++] = m_cutA;
	auto cutWorld = [&](int id) {
		const Actor& ac = m_act[id];
		V3 p = ActorPos(id);
		float face = ActorFace(id);
		// 人の背丈はそのまま。それより少し大きいだけの巨体は、これまで通り枠に収めて寄る。
		// 明らかに大きい体は実寸のまま出し、カメラを引いて隣のキャラとの差を見せる。
		if (ac.proc != 3 && ac.height > 1.32f && ac.height <= 2.05f) {
			float sc = ac.scale * 1.32f / ac.height;
			return MMul(MMul(MScale(sc, sc, sc), MRotY(face + PI)), MTrans(p.x, p.y, p.z));
		}
		return ActorWorld(ac, p, face);
	};
	for (int k = 0; k < nId; k++) if (ids[k] >= 0) ActorPose(m_act[ids[k]], m_lib, m_r);
	if (m_sumOn) ActorPose(m_sumAct, m_lib, m_r);
	auto sumWorld = [&]() {
		return ActorWorld(m_sumAct, m_sumPos, m_sumYaw);
	};
	m_r.SetCutActors(TRUE);
	m_r.BeginShadowPass();
	m_r.DrawTerrain();
	m_r.ResetActorPipe();
	m_r.BeginInstBatch();
	for (int k = 0; k < nId; k++) {
		if (ids[k] < 0) continue;
		DrawParams dp;
		ActorDraw(m_r, m_lib, m_act[ids[k]], cutWorld(ids[k]), dp, m_time);
	}
	if (m_sumOn && !m_sumHide) {
		DrawParams dp;
		dp.dissolve = m_sumFade;
		ActorDraw(m_r, m_lib, m_sumAct, sumWorld(), dp, m_time);
	}
	m_r.EndInstBatch();
	float cutRefY = (cutFloodOn && eye.y > cutFloodY + 0.25f) ? cutFloodY : 0.f;
	if (m_r.BeginReflectPass(cutRefY, look)) {
		m_r.DrawTerrain();
		m_r.DrawSky(e.skyTop, e.skyBot, 0, 0);
		m_r.DrawWater();
		m_r.ResetActorPipe();
		m_r.BeginInstBatch();
		for (int k = 0; k < nId; k++) {
			if (ids[k] < 0) continue;
			DrawParams dp;
			dp.rim = .55f;
			dp.dissolve = m_b.u[ids[k]].dissolve;
			ActorDraw(m_r, m_lib, m_act[ids[k]], cutWorld(ids[k]), dp, m_time);
		}
		if (m_sumOn && !m_sumHide) {
			DrawParams dp;
			dp.rim = .7f;
			dp.dissolve = m_sumFade;
			ActorDraw(m_r, m_lib, m_sumAct, sumWorld(), dp, m_time);
		}
		m_r.EndInstBatch();
		m_r.EndReflectPass();
	}
	m_r.BeginMainPass();
	{
		float rip[TAC_RIPN * 4];
		float ax = 0.f, az = 0.f;
		int an = 0;
		auto addRip = [&](int id) {
			if (id < 0 || id >= m_b.nUnits) return;
			ax += m_b.u[id].px;
			az += m_b.u[id].pz;
			an++;
		};
		addRip(m_cutA);
		if (m_cutD >= 0) addRip(m_cutD);
		if (an > 0) { ax /= (float)an; az /= (float)an; }
		float c = scene.m[0], s = scene.m[8];
		for (int i = 0; i < TAC_RIPN; i++) {
			float rx = m_rip[i][0] - ax, rz = m_rip[i][2] - az;
			rip[i * 4] = rx * c + rz * s;
			rip[i * 4 + 1] = m_rip[i][1];
			rip[i * 4 + 2] = -rx * s + rz * c;
			rip[i * 4 + 3] = m_rip[i][3];
		}
		m_r.SetLiquidRipples(rip, TAC_RIPN);
	}
	m_r.DrawTerrain();
	m_r.DrawSky(e.skyTop, e.skyBot, 0, 0);
	m_r.DrawWater();
	m_r.DrawTerrainGhost();
	// 地形と水面はフェード済み。ここから人・モンスターは欠かさず描く。
	m_r.SetCamNear(0.f, 0.f, 0.f);
	m_r.CommitFrame();
	m_r.ResetActorPipe();
	m_r.BeginInstBatch();
	for (int k = 0; k < nId; k++) {
		if (ids[k] < 0) continue;
		const Unit& u = m_b.u[ids[k]];
		DrawParams dp;
		dp.outline = .014f;
		dp.flash = u.flash;
		dp.dissolve = (u.team == TEAM_PLAYER) ? 0.f : u.dissolve;
		dp.rim = cutFloodOn ? 1.06f : .82f;
		ActorDraw(m_r, m_lib, m_act[ids[k]], cutWorld(ids[k]), dp, m_time);
	}
	if (m_sumOn && !m_sumHide) {
		DrawParams dp;
		dp.outline = .016f;
		dp.rim = .7f;
		dp.dissolve = m_sumFade;
		ActorDraw(m_r, m_lib, m_sumAct, sumWorld(), dp, m_time);
	}
	m_r.EndInstBatch();
	DrawSpecialStage3D();
	DrawGimmickEffects();
	m_r.SetCamNear(cutHide, cutSolid, 1.f);
	m_r.CommitFrame();
	if (m_sumOn) DrawSummonGate();
	if (m_sumOn && m_sumHit && (m_cutStageT - SummonStrikeSpan()) < 0.55f && (m_sumFx == SUM_FX_ICE || m_sumFx == SUM_FX_HOLY)) {
		DrawParams sig = {};
		sig.emissive = 1.f;
		sig.flash = .9f;
		sig.rim = 1.f;
		sig.tint = m_sumFx == SUM_FX_ICE ? RGBA8(170, 220, 255) : RGBA8(255, 230, 150);
		int nCol = m_cutFoeN > 0 ? m_cutFoeN : 1;
		for (int i = 0; i < nCol; i++) {
			V3 p = m_cutFoeN > 0 ? m_cutFoePos[i] : m_sumTo;
			M4 w = MMul(MScale(.38f, 2.35f, .38f), MTrans(p.x, 1.15f, p.z));
			m_r.DrawStatic(m_lib.orb, w, sig);
		}
	}
	if (m_cutKind == 1 && m_cutA >= 0) {
		BOOL ougi = IsCraftSuper(m_seqSkill);
		const SkillDef* csd = m_seqSkill >= 0 ? &SkillInfo(m_seqSkill) : NULL;
		int ckind = csd ? csd->kind : SK_PHYS;
		int cel = csd ? csd->element : EL_NONE;
		float spin = m_time * (ougi ? 0.9f : 0.7f);
		float rad = ougi ? 1.55f : 1.05f;
		int nOrb = ougi ? 12 : 7;
		DrawParams sig = {};
		sig.emissive = 1.f;
		sig.flash = .85f;
		sig.rim = 1.f;
		sig.tint = ec;
		float discR = (ckind == SK_HEAL) ? rad * 0.72f : rad * 1.15f;
		m_r.DrawStatic(m_lib.orb, MMul(MScale(discR, .02f, discR * .82f), MTrans(m_cutPosA.x, .04f, m_cutPosA.z)), sig);
		if (ougi) {
			m_r.DrawStatic(m_lib.ring, MMul(MMul(MScale(rad * 1.6f, .04f, rad * 1.15f), MRotY(-m_time * 1.4f)), MTrans(m_cutPosA.x, .9f, m_cutPosA.z)), sig);
			m_r.DrawStatic(m_lib.ring, MMul(MMul(MScale(rad * 0.7f, .04f, rad * 0.5f), MRotY(m_time * 2.1f)), MTrans(m_cutPosA.x, 1.8f, m_cutPosA.z)), sig);
		}
		for (int i = 0; i < nOrb; i++) {
			float a = spin + i * 6.28318f / nOrb;
			float y = .28f + sinf(m_time * 1.6f + i) * .16f;
			if (ckind == SK_HEAL || cel == EL_HOLY) y += (i & 1) ? .55f : .2f;
			if (cel == EL_EARTH) y = .08f;
			if (cel == EL_THUNDER) y = 1.6f + (i & 3) * .35f;
			V3 p = m_cutPosA + v3(cosf(a) * rad, y, sinf(a) * rad * .72f);
			float s = (i & 1) ? (ougi ? .13f : .1f) : .06f;
			if (ckind == SK_PHYS && cel == EL_NONE) {
				float swing = sinf(m_time * 2.2f);
				p = m_cutPosA + v3(.4f, .85f + (i & 1) * .2f, swing * (0.3f + i * .08f));
				s = .05f;
			}
			sig.tint = (i & 1) ? RGBA8(255, 220, 140) : ec;
			m_r.DrawStatic(m_lib.orb, MMul(MScale(s, s, s), MTrans(p.x, p.y, p.z)), sig);
		}
		if (ougi) {
			sig.tint = RGBA8(255, 236, 180);
			for (int i = 0; i < 6; i++) {
				float y = .25f + i * .42f;
				float s = .07f;
				m_r.DrawStatic(m_lib.orb, MMul(MScale(s, s * 1.8f, s), MTrans(m_cutPosA.x, y, m_cutPosA.z)), sig);
			}
		}
	} else if (m_cutKind == 2 && (m_cutAllyN > 0 || m_cutFoeN > 0)) {
		DrawParams sig = {};
		sig.emissive = 1.f;
		sig.flash = .7f;
		sig.rim = 1.f;
		BOOL playerCast = m_cutA >= 0 && m_cutA < m_b.nUnits && m_b.u[m_cutA].team == TEAM_PLAYER;
		const V3* fp = playerCast ? m_cutAllyPos : m_cutFoePos;
		int fn = playerCast ? m_cutAllyN : m_cutFoeN;
		int form = m_seqSkill >= 0 ? FormOf(m_seqSkill) : 0;
		if (fn > 0) {
			V3 home = fp[0];
			sig.tint = RGBA8(255, 214, 120);
			m_r.DrawStatic(m_lib.orb, MMul(MScale(.16f, .05f, .16f), MTrans(home.x, .06f, home.z)), sig);
			for (int i = 1; i < fn; i++) {
				sig.tint = RGBA8(90, 180, 255);
				V3 p = fp[i];
				m_r.DrawStatic(m_lib.orb, MMul(MScale(.1f, .035f, .1f), MTrans(p.x, .06f, p.z)), sig);
				int steps = (form == FM_CIRCLE) ? 3 : 5;
				for (int s = 1; s < steps; s++) {
					float u = (float)s / (float)steps;
					V3 q = Lerp(home, p, u);
					float sc = .045f;
					sig.tint = RGBA8(140, 200, 255);
					m_r.DrawStatic(m_lib.orb, MMul(MScale(sc, sc * .4f, sc), MTrans(q.x, .05f, q.z)), sig);
				}
			}
			if (form == FM_CIRCLE && fn > 2) {
				V3 c = v3(0, 0, 0);
				for (int i = 0; i < fn; i++) c = c + fp[i];
				c = c * (1.f / fn);
				sig.tint = RGBA8(180, 220, 255);
				for (int i = 0; i < 18; i++) {
					float a = m_time * 0.4f + i * 6.2831853f / 18.f;
					V3 q = c + v3(cosf(a) * 1.4f, .07f, sinf(a) * 1.4f);
					m_r.DrawStatic(m_lib.orb, MMul(MScale(.05f, .02f, .05f), MTrans(q.x, q.y, q.z)), sig);
				}
			} else if (form == FM_WALL && fn > 1) {
				V3 a = fp[1], b = fn > 2 ? fp[2] : fp[1];
				V3 mid = (a + b) * 0.5f;
				V3 span = b - a;
				float len = Len(span);
				if (len < 0.4f) len = 2.4f;
				sig.tint = RGBA8(120, 190, 255);
				m_r.DrawStatic(m_lib.orb, MMul(MScale(0.08f, 0.02f, len * 0.55f), MTrans(mid.x, .04f, mid.z)), sig);
			}
		}
	}
	for (int i = 0; i < m_cutAllyN; i++) {
		if (!m_cutAllyPlinth[i]) continue;
		V3 p = m_cutAllyPos[i];
		DrawParams pl = {}; pl.noTess = 1; pl.twoSided = 1; pl.emissive = 0.55f; pl.rim = 0.8f; pl.tint = RGBA8(130, 190, 255);
		m_r.DrawStatic(m_lib.sq, MMul(MScale(0.75f, 0.08f, 0.75f), MTrans(p.x, p.y - 0.05f, p.z)), pl);
	}
	for (int i = 0; i < m_cutFoeN; i++) {
		if (!m_cutFoePlinth[i]) continue;
		int fid = m_cutFoe[i];
		if (fid >= 0 && fid < m_b.nUnits && (m_dieT[fid] >= 0.f || m_dispHp[fid] <= 0.5f)) continue;
		V3 p = m_cutFoePos[i];
		DrawParams pl = {}; pl.noTess = 1; pl.twoSided = 1; pl.emissive = 0.55f; pl.rim = 0.8f; pl.tint = RGBA8(255, 160, 140);
		m_r.DrawStatic(m_lib.sq, MMul(MScale(0.75f, 0.08f, 0.75f), MTrans(p.x, p.y - 0.05f, p.z)), pl);
	}
	if (m_seqSkill >= 0 && (m_cutStage == 1 || (m_cutStage == 2 && m_seqT < m_stepTi))) {
		const SkillDef& sd = SkillInfo(m_seqSkill);
		if (sd.kind != SK_PHYS || m_cutKind == 1) {
			DrawParams rp = {}; rp.noTess = 1; rp.twoSided = 1; rp.emissive = 1.15f; rp.flash = 0.65f; rp.rim = 1.f; rp.tint = ec;
			float rsc = 0.9f + 0.12f * sinf(m_time * 8.f);
			m_r.DrawStatic(m_lib.ring, MMul(MMul(MScale(rsc, 0.06f, rsc), MRotY(m_time * 3.5f)), MTrans(m_cutPosA.x, m_cutPosA.y + 0.08f, m_cutPosA.z)), rp);
		}
	}
	DrawFairyGhost();
	// 人型同士でも敵だと分かるよう、種類ごとの輪を足元と胴に置く。毎フレーム同じ位相なので点滅しない。
	for (int k = 0; k < nId; k++) {
		int id = ids[k];
		if (id < 0 || id >= m_b.nUnits) continue;
		const Unit& u = m_b.u[id];
		if (u.team != TEAM_ENEMY) continue;
		if (m_dieT[id] >= 0.f || m_dispHp[id] <= 0.5f) continue;
		float ar = 1.f, ag = 0.28f, ab = 0.22f;
		if (u.boss) { ar = 1.f; ag = 0.82f; ab = 0.28f; }
		else if (UnitIsHumanFoe(u)) {
			static const float hum[8][3] = {
				{ 0.86f, 0.28f, 1.f }, { 1.f, 0.38f, 0.16f }, { 0.22f, 0.86f, 1.f }, { 1.f, 0.84f, 0.22f },
				{ 0.28f, 1.f, 0.48f }, { 1.f, 0.42f, 0.72f }, { 0.55f, 0.42f, 1.f }, { 1.f, 0.95f, 0.72f }
			};
			int hi = (u.lucky - 2) & 7;
			ar = hum[hi][0]; ag = hum[hi][1]; ab = hum[hi][2];
		} else if (UnitIsLucky(u)) { ar = 0.28f; ag = 0.9f; ab = 1.f; }
		else if (u.monster >= 0) {
			switch (MonsterInfo(u.monster).look) {
			case LK_SLIME: ar = 0.35f; ag = 1.f; ab = 0.42f; break;
			case LK_BAT: ar = 0.72f; ag = 0.32f; ab = 1.f; break;
			case LK_WYVERN: ar = 1.f; ag = 0.36f; ab = 0.14f; break;
			case LK_GOLEM: ar = 0.78f; ag = 0.7f; ab = 0.52f; break;
			default: break;
			}
		}
		V3 p = ActorPos(id);
		float hh = m_act[id].height;
		if (hh < 0.4f) hh = 0.9f;
		if (m_act[id].proc != 3 && hh > 1.32f) hh = 1.32f;
		float pulse = 0.86f + 0.14f * sinf(m_time * 2.1f + (float)id);
		DrawParams ap = {};
		ap.noTess = 1; ap.twoSided = 1; ap.emissive = 1.35f; ap.rim = 1.f; ap.flash = 0.35f;
		ap.tint = RGBA8((int)(ar * 255.f), (int)(ag * 255.f), (int)(ab * 255.f));
		float foot = 0.95f * pulse * (u.boss ? 1.25f : 1.f);
		m_r.DrawStatic(m_lib.ring, MMul(MMul(MScale(foot, 0.05f, foot), MRotY(m_time * 1.4f + id)), MTrans(p.x, p.y + 0.06f, p.z)), ap);
		float mid = 0.62f * pulse;
		ap.emissive = 1.05f;
		m_r.DrawStatic(m_lib.ring, MMul(MMul(MScale(mid, 0.04f, mid), MRotY(-m_time * 1.8f + id)), MTrans(p.x, p.y + hh * 0.48f, p.z)), ap);
		ap.emissive = 1.6f; ap.flash = 0.7f;
		for (int o = 0; o < 3; o++) {
			float ang = m_time * 1.6f + id * 0.7f + o * 2.0943951f;
			float rad = 0.58f + (u.boss ? 0.18f : 0.f);
			float oy = hh * (0.28f + 0.22f * sinf(m_time * 1.7f + o + id));
			float os = 0.11f + 0.03f * sinf(m_time * 3.f + o);
			m_r.DrawStatic(m_lib.orb, MMul(MScale(os, os, os), MTrans(p.x + cosf(ang) * rad, p.y + oy, p.z + sinf(ang) * rad)), ap);
		}
	}
	DrawDebris(&scene);
	m_r.DrawParticles(m_parts.data(), (int)m_parts.size(), &scene);
	DrawCc0Props(m_parts.data(), m_parts.size(), m_cutFx, m_cutFxN);
	if (m_cutFxN > 0) m_r.DrawCutFx(m_cutFx, m_cutFxN);
	m_r.DrawWxGpu();
	m_r.SetCutActors(FALSE);
	m_r.SetSceneShift(MIdent());
	m_r.SetCutDeck(-1);
}

// 職歴の行数に合わせたカードの高さ。room を超えない。戻り値の高さと行数は描画側と同じ式。
static int WrapHeldLines(Renderer& r, const wchar_t* src, float maxW, float px, wchar_t lines[][120], int maxLines);
static float FitCardH(Renderer& r, const Unit* u, float w, BOOL big, float portrait, float textPad, float base, float linePx, float room, int* outLines)
{
	float tw = w - portrait - textPad;
	if (tw < 48.f) tw = 48.f;
	float lineH = linePx + 4.f;
	int maxLines = big ? 6 : 5;
	if (outLines) *outLines = 0;
	if (!u) return room > 0.f && base > room ? room : base;
	if (u->team != TEAM_PLAYER) {
		wchar_t held[480];
		held[0] = 0;
		UnitHeldText(*u, held, 480);
		wchar_t sk[8][120];
		int nSk = WrapHeldLines(r, held, tw, linePx, sk, 8);
		float need = base;
		if (nSk > 0) need += 8.f + nSk * (linePx + 6.f);
		float minH = portrait + 24.f;
		if (need < minH) need = minH;
		if (room > 0.f && need > room) need = room;
		return need;
	}
	for (int lines = maxLines; lines >= 0; --lines) {
		wchar_t buf[8][120];
		int n = lines > 0 ? SplitJobPath(r, u->ch, tw, linePx, lines, buf) : 0;
		float need = base + n * lineH + 10.f;
		if (need <= room + 0.5f || lines == 0) {
			if (outLines) *outLines = n;
			if (room > 0.f && need > room) need = room;
			return need;
		}
	}
	return room > 0.f && base > room ? room : base;
}

// 区切り（" · " と技能欄の空き）で折り返す。1行の高さは px に少し足す。
static int WrapHeldLines(Renderer& r, const wchar_t* src, float maxW, float px, wchar_t lines[][120], int maxLines)
{
	if (!src || !src[0] || maxLines < 1 || maxW < 8.f) return 0;
	int nLine = 0;
	int sepBefore = 0;
	BOOL more = FALSE;
	wchar_t cur[120];
	cur[0] = 0;
	const wchar_t* p = src;
	while (*p && nLine < maxLines) {
		const wchar_t* dot = wcsstr(p, L" · ");
		const wchar_t* gap = wcsstr(p, L"    ");
		const wchar_t* br = NULL;
		int seplen = 0;
		if (dot && (!gap || dot <= gap)) { br = dot; seplen = 3; }
		else if (gap) { br = gap; seplen = 4; }
		size_t n = br ? (size_t)(br - p) : wcslen(p);
		wchar_t tok[120];
		if (n > 118) n = 118;
		memcpy(tok, p, n * sizeof(wchar_t));
		tok[n] = 0;
		wchar_t trial[120];
		if (!cur[0]) wcscpy_s(trial, tok);
		else swprintf_s(trial, L"%s%s%s", cur, sepBefore == 4 ? L"  " : L" · ", tok);
		if (cur[0] && r.TextWidth(trial, px, 0) > maxW) {
			wcscpy_s(lines[nLine++], cur);
			if (nLine >= maxLines) { cur[0] = 0; more = TRUE; break; }
			wcscpy_s(cur, tok);
		} else wcscpy_s(cur, trial);
		if (!br) { p = L""; break; }
		sepBefore = seplen;
		p = br + seplen;
	}
	if (cur[0] && nLine < maxLines) wcscpy_s(lines[nLine++], cur);
	else if (nLine > 0 && (cur[0] || more || (p && *p))) {
		size_t len = wcslen(lines[nLine - 1]);
		if (len + 1 < 119) wcscat_s(lines[nLine - 1], L"…");
	}
	return nLine;
}

// 空白・改行でのみ折る。単語の途中では切らない。入り切らなければ末尾に…。
static int WrapSpaceLines(Renderer& r, const wchar_t* src, float maxW, float px, wchar_t lines[][180], int maxLines)
{
	if (!src || !src[0] || maxLines < 1) return 0;
	int nLine = 0;
	int dropped = 0;
	wchar_t cur[180];
	cur[0] = 0;
	const wchar_t* p = src;
	while (*p && nLine < maxLines) {
		while (*p == L' ' || *p == L'\t' || *p == 0x3000 || *p == L'\r') p++;
		if (!*p) break;
		if (*p == L'\n') {
			if (cur[0]) {
				wcscpy_s(lines[nLine++], cur);
				cur[0] = 0;
			}
			p++;
			continue;
		}
		const wchar_t* e = p;
		while (*e && *e != L' ' && *e != L'\t' && *e != 0x3000 && *e != L'\n' && *e != L'\r') e++;
		size_t n = (size_t)(e - p);
		if (n > 178) n = 178;
		wchar_t tok[180];
		memcpy(tok, p, n * sizeof(wchar_t));
		tok[n] = 0;
		wchar_t trial[180];
		if (!cur[0]) wcscpy_s(trial, tok);
		else swprintf_s(trial, L"%s %s", cur, tok);
		if (cur[0] && maxW > 8.f && r.TextWidth(trial, px, 0) > maxW) {
			wcscpy_s(lines[nLine++], cur);
			if (nLine >= maxLines) { dropped = 1; cur[0] = 0; break; }
			wcscpy_s(cur, tok);
		} else wcscpy_s(cur, trial);
		p = e;
	}
	if (*p) dropped = 1;
	if (cur[0] && nLine < maxLines) wcscpy_s(lines[nLine++], cur);
	else if (cur[0]) dropped = 1;
	if (dropped && nLine > 0) {
		size_t len = wcslen(lines[nLine - 1]);
		if (len + 1 < 178) wcscat_s(lines[nLine - 1], L"…");
	}
	return nLine;
}

static DWORD FoeInk(const Unit& u)
{
	if (UnitIsHumanFoe(u)) return RGBA8(210, 90, 255);
	if (UnitIsLucky(u)) return RGBA8(70, 220, 255);
	if (u.boss) return RGBA8(255, 200, 60);
	return RGBA8(255, 100, 90);
}
static DWORD FoeBarCol(const Unit& u)
{
	if (UnitIsHumanFoe(u)) return RGBA8(200, 80, 255);
	if (UnitIsLucky(u)) return RGBA8(50, 220, 255);
	if (u.boss) return RGBA8(255, 200, 70);
	return RGBA8(240, 70, 60);
}
static DWORD HpFillCol(const Unit& u, float frac)
{
	if (UnitIsHumanFoe(u)) {
		if (frac > .5f) return RGBA8(220, 110, 255);
		if (frac > .25f) return RGBA8(170, 70, 210);
		return RGBA8(90, 30, 140);
	}
	if (UnitIsLucky(u)) {
		if (frac > .5f) return RGBA8(80, 235, 255);
		if (frac > .25f) return RGBA8(70, 170, 230);
		return RGBA8(40, 90, 190);
	}
	if (frac > .5f) return RGBA8(120, 240, 120);
	if (frac > .25f) return RGBA8(240, 210, 80);
	return RGBA8(255, 90, 70);
}
static DWORD HpBackCol(const Unit& u)
{
	if (UnitIsHumanFoe(u)) return RGBA8(48, 16, 64);
	return UnitIsLucky(u) ? RGBA8(16, 48, 72) : RGBA8(40, 120, 50);
}

// ============================================================ 強化表示（LL14対応）
static const wchar_t* BuffTurnSuffix()
{
	return LangPick14(L"T", L"T", L"T", L"T", L"T", L"턴", L"回合", L"د", L"х", L"R", L"T", L"B", L"T", L"T");
}

static const wchar_t* BuffShortTag(int kind)
{
	switch (kind) {
	case 0: return LangPick14(L"全×2", L"ALL×2", L"TOUT×2", L"TUT×2", L"TOD×2", L"전×2", L"全×2", L"كل×2", L"ВСЕ×2", L"ALL×2", L"TUD×2", L"ALL×2", L"WSZ×2", L"TÜM×2");
	case 1: return LangPick14(L"攻↑", L"ATK↑", L"ATQ↑", L"ATT↑", L"ATQ↑", L"공↑", L"攻↑", L"هجم↑", L"АТК↑", L"ANG↑", L"ATQ↑", L"AAN↑", L"ATK↑", L"SLD↑");
	case 2: return LangPick14(L"防↑", L"DEF↑", L"DÉF↑", L"DIF↑", L"DEF↑", L"방↑", L"防↑", L"دفع↑", L"ЗАЩ↑", L"ABW↑", L"DEF↑", L"VER↑", L"OBR↑", L"SVN↑");
	default: return LangPick14(L"速↑", L"SPD↑", L"VIT↑", L"VEL↑", L"VEL↑", L"속↑", L"速↑", L"سرع↑", L"СКР↑", L"TEM↑", L"VEL↑", L"SNL↑", L"SZB↑", L"HIZ↑");
	}
}

static void FormatBuffCallout(int effect, int turns, wchar_t* out, int cap, DWORD* colOut)
{
	if (!out || cap < 2) return;
	out[0] = 0;
	const wchar_t* tSuf = BuffTurnSuffix();
	if (effect == EF_BUFF_ATK) {
		const wchar_t* lbl = LangPick14(
			L"攻撃・魔力 +25%", L"ATK & MAG +25%", L"ATQ & MAG +25 %", L"ATT & MAG +25%", L"ATQ y MAG +25%",
			L"공격·마력 +25%", L"攻击·魔力 +25%", L"الهجوم والسحر +25%", L"АТК и МАГ +25%", L"ANG & MAG +25 %",
			L"ATQ e MAG +25%", L"AAN & MAG +25%", L"ATK i MAG +25%", L"SLD ve BÜY +25%");
		if (turns > 0) swprintf_s(out, (size_t)cap, L"%s (%d%s)", lbl, turns, tSuf);
		else wcsncpy_s(out, (size_t)cap, lbl, _TRUNCATE);
		if (colOut) *colOut = RGBA8(255, 196, 110);
	} else if (effect == EF_BUFF_DEF) {
		const wchar_t* lbl = LangPick14(
			L"守備・魔防 +30%", L"DEF & RES +30%", L"DÉF & RÉS +30 %", L"DIF & RES +30%", L"DEF y RES +30%",
			L"방어·마방 +30%", L"防御·魔防 +30%", L"الدفاع والمقاومة +30%", L"ЗАЩ и СТОЙ +30%", L"ABW & RES +30 %",
			L"DEF e RES +30%", L"VER & WRS +30%", L"OBR i ODP +30%", L"SVN ve DİR +30%");
		if (turns > 0) swprintf_s(out, (size_t)cap, L"%s (%d%s)", lbl, turns, tSuf);
		else wcsncpy_s(out, (size_t)cap, lbl, _TRUNCATE);
		if (colOut) *colOut = RGBA8(130, 224, 255);
	} else if (effect == EF_BUFF_AGI) {
		const wchar_t* lbl = LangPick14(
			L"素早さ +30%", L"SPD +30%", L"Vitesse +30 %", L"Velocità +30%", L"Velocidad +30%",
			L"민첩 +30%", L"速度 +30%", L"السرعة +30%", L"Скорость +30%", L"Tempo +30 %",
			L"Velocidade +30%", L"Snelheid +30%", L"Szybkość +30%", L"Hız +30%");
		if (turns > 0) swprintf_s(out, (size_t)cap, L"%s (%d%s)", lbl, turns, tSuf);
		else wcsncpy_s(out, (size_t)cap, lbl, _TRUNCATE);
		if (colOut) *colOut = RGBA8(130, 255, 186);
	} else if (effect == EF_REACT) {
		const wchar_t* lbl = LangPick14(
			L"即時再行動！", L"Instant Extra Turn!", L"Tour immédiat !", L"Turno immediato!", L"¡Turno inmediato!",
			L"즉시 재행동!", L"立即再行动！", L"دور فوري!", L"Мгновенный ход!", L"Sofortzug!",
			L"Turno imediato!", L"Directe beurt!", L"Natychmiastowy ruch!", L"Anında hamle!");
		wcsncpy_s(out, (size_t)cap, lbl, _TRUNCATE);
		if (colOut) *colOut = RGBA8(255, 236, 150);
	} else if (effect == -2) {
		const wchar_t* lbl = LangPick14(
			L"全能力 2倍", L"All Stats ×2", L"Toutes stats ×2", L"Tutte stat ×2", L"Todas hab. ×2",
			L"전 능력 2배", L"全能力 2倍", L"كل القدرات ×2", L"Все хар-ки ×2", L"Alle Werte ×2",
			L"Todos atrib. ×2", L"Alle stats ×2", L"Wszystkie cechy ×2", L"Tüm nitelikler ×2");
		if (turns > 0) swprintf_s(out, (size_t)cap, L"%s (%d%s)", lbl, turns, tSuf);
		else wcsncpy_s(out, (size_t)cap, lbl, _TRUNCATE);
		if (colOut) *colOut = RGBA8(255, 224, 100);
	} else if (effect == -3) {
		const wchar_t* lbl = LangPick14(
			L"攻・防・速 強化", L"ATK/DEF/SPD Up", L"ATQ/DÉF/VIT +", L"ATT/DIF/VEL +", L"ATQ/DEF/VEL +",
			L"공·방·속 강화", L"攻·防·速 强化", L"رفع الهجوم والدفاع والسرعة", L"АТК/ЗАЩ/СКР ↑", L"ANG/ABW/TEM +",
			L"ATQ/DEF/VEL +", L"AAN/VER/SNL +", L"ATK/OBR/SZB +", L"SLD/SVN/HIZ +");
		if (turns > 0) swprintf_s(out, (size_t)cap, L"%s (%d%s)", lbl, turns, tSuf);
		else wcsncpy_s(out, (size_t)cap, lbl, _TRUNCATE);
		if (colOut) *colOut = RGBA8(255, 230, 140);
	} else {
		wcsncpy_s(out, (size_t)cap, TT(TX_BT_BUFF), _TRUNCATE);
		if (colOut) *colOut = RGBA8(150, 210, 255);
	}
}

static void AppendUnitBuffsText(const Unit& u, wchar_t* st, size_t cap)
{
	wchar_t bit[48];
	const wchar_t* tSuf = BuffTurnSuffix();
	if (u.mulTurns > 0) { swprintf_s(bit, L"%s:%d%s ", BuffShortTag(0), u.mulTurns, tSuf); wcscat_s(st, cap, bit); }
	if (u.buffAtk > 0)  { swprintf_s(bit, L"%s%d%s ",  BuffShortTag(1), u.buffAtk, tSuf);  wcscat_s(st, cap, bit); }
	if (u.buffDef > 0)  { swprintf_s(bit, L"%s%d%s ",  BuffShortTag(2), u.buffDef, tSuf);  wcscat_s(st, cap, bit); }
	if (u.buffAgi > 0)  { swprintf_s(bit, L"%s%d%s ",  BuffShortTag(3), u.buffAgi, tSuf);  wcscat_s(st, cap, bit); }
}

void Game::DrawPortraitBuffs(const Unit& u, float px, float py, float ps)
{
	if (!u.alive || ps < 18.f) return;
	if (m_seqCut && m_cutStage == 0) return;
	struct Pill { wchar_t txt[24]; DWORD bg; DWORD fg; };
	Pill pills[4];
	int np = 0;
	if (u.mulTurns > 0) {
		swprintf_s(pills[np].txt, L"%s%d", BuffShortTag(0), u.mulTurns);
		pills[np].bg = RGBA8(68, 46, 6, 228);
		pills[np].fg = RGBA8(255, 228, 105);
		np++;
	}
	if (u.buffAtk > 0) {
		swprintf_s(pills[np].txt, L"%s%d", BuffShortTag(1), u.buffAtk);
		pills[np].bg = RGBA8(72, 22, 12, 226);
		pills[np].fg = RGBA8(255, 186, 120);
		np++;
	}
	if (u.buffDef > 0) {
		swprintf_s(pills[np].txt, L"%s%d", BuffShortTag(2), u.buffDef);
		pills[np].bg = RGBA8(10, 42, 68, 226);
		pills[np].fg = RGBA8(135, 226, 255);
		np++;
	}
	if (u.buffAgi > 0) {
		swprintf_s(pills[np].txt, L"%s%d", BuffShortTag(3), u.buffAgi);
		pills[np].bg = RGBA8(10, 56, 36, 226);
		pills[np].fg = RGBA8(135, 255, 188);
		np++;
	}
	if (np <= 0) return;
	bool tiny = ps < U(54.f);
	float ph = tiny ? max(9.f, min(U(12.f), ps * 0.34f)) : max(U(13.f), min(U(16.f), ps * 0.17f));
	float fs = ph * 0.76f;
	if (tiny) {
		int show = min(np, 2);
		float bx = px + 1.f;
		float by = py + ps - ph - 1.f;
		float cellW = (ps - 2.f) / (float)show;
		for (int i = 0; i < show; i++) {
			float x0 = bx + i * cellW;
			float w0 = cellW - (i + 1 < show ? 1.f : 0.f);
			m_r.HudRect(x0, by, w0, ph, pills[i].bg);
			m_r.HudFrame(x0, by, w0, ph, 1.f, pills[i].fg);
			m_r.HudText(pills[i].txt, x0 + w0 * 0.5f, by + ph * 0.52f, FitTextPx(pills[i].txt, max(4.f, w0 - 2.f), fs, 1), pills[i].fg, 1, 1);
		}
		return;
	}
	int cols = np >= 3 ? 2 : np;
	int rows = (np + cols - 1) / cols;
	float gap = 2.f;
	float cellW = (ps - 4.f - gap * (cols - 1)) / (float)cols;
	float yBase = py + ps - 2.f - rows * ph - (rows - 1) * gap;
	for (int i = 0; i < np; i++) {
		int r = i / cols;
		int c = i % cols;
		float x0 = px + 2.f + c * (cellW + gap);
		float y0 = yBase + r * (ph + gap);
		m_r.HudRect(x0, y0, cellW, ph, pills[i].bg);
		m_r.HudFrame(x0, y0, cellW, ph, 1.f, pills[i].fg);
		m_r.HudText(pills[i].txt, x0 + cellW * 0.5f, y0 + ph * 0.52f, FitTextPx(pills[i].txt, max(6.f, cellW - 4.f), fs, 1), pills[i].fg, 1, 1);
	}
}

// ============================================================ HUD（戦闘）
void Game::DrawUnitPanel(const Unit& u, float x, float y, float w, BOOL big, float* rx, float* ry, float* rw, float* rh)
{
	auto note = [&](float px, float py, float pw, float ph) {
		if (rx) *rx = px;
		if (ry) *ry = py;
		if (rw) *rw = pw;
		if (rh) *rh = ph;
	};
	int ui = (int)(&u - m_b.u);
	if (u.team == TEAM_ENEMY) {
		wchar_t held[480];
		held[0] = 0;
		UnitHeldText(u, held, 480);
		float ps = big ? U(118.f) : U(90.f);
		float tx = x + ps + U(16);
		float tw = w - ps - U(28);
		if (tw < U(72)) tw = U(72);
		float linePx = U(11);
		wchar_t skLine[8][120];
		int nSk = WrapHeldLines(m_r, held, tw, linePx, skLine, 8);
		wchar_t nm[96], lv[128], wk[240], st[160];
		UnitTitle(u, nm, 64);
		if (!u.alive) {
			wchar_t ko[112];
			swprintf_s(ko, L"%s  %s", nm, TT(TX_RS_KO));
			wcscpy_s(nm, ko);
		}
		swprintf_s(lv, L"%s%d  %s%s", TT(TX_MISC_LV), u.ch.lv, UnitClassOrRaceLabel(u), UnitMoveType(u) == MV_FLY ? L"  ✈" : L"");
		UnitWeakText(u, wk, 240);
		st[0] = 0;
		if (big && !(m_seqCut && m_cutStage == 0)) {
			wchar_t bit[40];
			if (u.poison > 0) { swprintf_s(bit, L"%s%d ", TT(TX_BT_POISON), u.poison); wcscat_s(st, bit); }
			if (u.slow > 0) { swprintf_s(bit, L"%s%d ", EffectWord(EF_SLOW), u.slow); wcscat_s(st, bit); }
			if (u.defDown > 0) { swprintf_s(bit, L"%s%d ", EffectWord(EF_DEFDOWN), u.defDown); wcscat_s(st, bit); }
			if (u.sleep > 0) { swprintf_s(bit, L"%s ", EffectWord(EF_SLEEP)); wcscat_s(st, bit); }
			if (u.confuse > 0) { swprintf_s(bit, L"%s%d ", EffectWord(EF_CONFUSE), u.confuse); wcscat_s(st, bit); }
			if (u.stun > 0) { swprintf_s(bit, L"%s ", EffectWord(EF_STUN)); wcscat_s(st, bit); }
			if (u.freeze > 0) { swprintf_s(bit, L"%s%d ", EffectWord(EF_FREEZE), u.freeze); wcscat_s(st, bit); }
			if (u.burn > 0) { swprintf_s(bit, L"%s%d ", EffectWord(EF_BURN), u.burn); wcscat_s(st, bit); }
			if (u.bleed > 0) { swprintf_s(bit, L"%s%d ", EffectWord(EF_BLEED), u.bleed); wcscat_s(st, bit); }
			if (u.blind > 0) { swprintf_s(bit, L"%s%d ", EffectWord(EF_BLIND), u.blind); wcscat_s(st, bit); }
			if (u.silence > 0) { swprintf_s(bit, L"%s%d ", EffectWord(EF_SILENCE), u.silence); wcscat_s(st, bit); }
			AppendUnitBuffsText(u, st, _countof(st));
			if (!u.alert) { wcscat_s(st, TT(TX_BT_ASLEEP)); wcscat_s(st, L" "); }
		}
		float gapN = U(big ? 20.f : 18.f);
		float gapRow = U(16);
		float gapLucky = (UnitIsLucky(u) || UnitIsHumanFoe(u)) ? gapRow : 0;
		float gapHp = U(big ? 20.f : 22.f);
		float gapMp = (!big && u.ch.stat[S_MP] > 0) ? U(20) : 0;
		float gapStat = big ? U(18) : 0;
		float gapSt = (big && st[0]) ? U(16) : 0;
		float gapSk = nSk > 0 ? (U(6) + nSk * U(15)) : 0;
		float span = U(12) + gapN + gapRow + gapRow + gapLucky + gapHp + gapMp + gapStat + gapSt + gapSk + U(12);
		float h = max(ps + U(16), span);
		if (big) {
			float limitBot = (float)m_h - m_hud.margin;
			float avail = limitBot - y;
			if (avail < U(72)) avail = U(72);
			if (h > avail) h = avail;
		} else {
			float bottom = y + U(112.f);
			y = bottom - h;
			if (y < U(8)) y = U(8);
		}
		float pad = U(8);
		if (ps > h - pad * 2.f) ps = max(U(40), h - pad * 2.f);
		tx = x + ps + pad + U(8);
		tw = w - (tx - x) - pad;
		if (tw < U(72)) tw = U(72);
		note(x, y, w, h);
		Panel(x, y, w, h);
		DWORD fc = FoeInk(u);
		DrawPortrait(BattlePortrait(ui), x + pad, y + pad, ps, fc);
		DrawPortraitBuffs(u, x + pad, y + pad, ps);
		float cy = y + U(12);
		float textLim = y + h - U(6);
		m_r.HudText(nm, tx, cy, U(big ? 17.f : 15.f), u.alive ? (UnitIsHumanFoe(u) ? RGBA8(230, 190, 255) : (UnitIsLucky(u) ? RGBA8(180, 240, 255) : RGBA8(255, 255, 255))) : RGBA8(255, 176, 168), 0, 1);
		cy += gapN;
		m_r.HudText(lv, tx, cy, FitTextPx(lv, tw, U(13), 0), RGBA8(255, 226, 150), 0, 0);
		cy += gapRow;
		float wfs = U(12);
		if (m_r.TextWidth(wk, wfs, 0) > tw) wfs = U(10);
		m_r.HudText(wk, tx, cy, wfs, RGBA8(255, 186, 120), 0, 0);
		cy += gapRow;
		if (UnitIsLucky(u)) {
			const wchar_t* luck = TT(TX_BT_LUCKY_HELP);
			m_r.HudText(luck, tx, cy, FitTextPx(luck, tw, U(12), 0), RGBA8(140, 230, 255), 0, 0);
			cy += gapLucky;
		} else if (UnitIsHumanFoe(u)) {
			const wchar_t* hum = TT(TX_BT_HUMAN_HELP);
			m_r.HudText(hum, tx, cy, FitTextPx(hum, tw, U(12), 0), RGBA8(214, 160, 255), 0, 0);
			cy += gapLucky;
		}
		if (big) {
			wchar_t hp[48], mp[48], cp[32];
			swprintf_s(hp, L"%s %s/%s", TT(TX_ST_HP), TacNum((int)(u.hpShow + .5f)), TacNum(u.ch.stat[S_HP]));
			mp[0] = 0;
			if (u.ch.stat[S_MP] > 0) swprintf_s(mp, L"%s %s/%s", TT(TX_ST_MP), TacNum(u.mp), TacNum(u.ch.stat[S_MP]));
			swprintf_s(cp, L"%s %s", TT(TX_CP), TacNum(u.cp));
			float fs = U(12);
			float gap = U(12);
			float need = m_r.TextWidth(hp, fs, 0) + gap + m_r.TextWidth(cp, fs, 0);
			if (mp[0]) need += gap + m_r.TextWidth(mp, fs, 0);
			if (need > tw && need > 1.f) fs *= tw / need;
			float hx = tx;
			m_r.HudText(hp, hx, cy, fs, RGBA8(230, 230, 230), 0, 0);
			hx += m_r.TextWidth(hp, fs, 0) + gap;
			if (mp[0]) {
				m_r.HudText(mp, hx, cy, fs, RGBA8(190, 210, 255), 0, 0);
				hx += m_r.TextWidth(mp, fs, 0) + gap;
			}
			m_r.HudText(cp, hx, cy, fs, u.cp >= 100 ? RGBA8(255, 214, 80) : RGBA8(210, 170, 70), 0, 0);
			cy += gapHp;
			wchar_t sl[160];
			swprintf_s(sl, L"%s%s %s%s %s%s %s%s %s%s %s%s", TT(TX_ST_STR), TacNum(UnitStat(u, S_STR)), TT(TX_ST_MAG), TacNum(UnitStat(u, S_MAG)), TT(TX_ST_DEF), TacNum(UnitStat(u, S_DEF)),
				TT(TX_ST_RES), TacNum(UnitStat(u, S_RES)), TT(TX_ST_AGI), TacNum(UnitStat(u, S_AGI)), TT(TX_ST_MOV), TacNum(UnitStat(u, S_MOV)));
			float sfs = U(11);
			float sw = m_r.TextWidth(sl, sfs, 0);
			if (sw > tw && sw > 1.f) sfs *= tw / sw;
			if (cy < textLim) m_r.HudText(sl, tx, cy, sfs, RGBA8(210, 210, 220), 0, 0);
			cy += gapStat;
			if (st[0] && cy < textLim) {
				m_r.HudText(st, tx, cy, U(11), RGBA8(200, 230, 255), 0, 0);
				cy += gapSt;
			}
		} else {
			float bw = tw * .36f;
			wchar_t hp[64];
			swprintf_s(hp, L"%s %s/%s", TT(TX_ST_HP), TacNum((int)(u.hpShow + .5f)), TacNum(u.ch.stat[S_HP]));
			float hpFs = U(12);
			if (m_r.TextWidth(hp, hpFs, 0) > tw - bw - U(40)) hpFs = U(10);
			m_r.HudText(hp, tx, cy, hpFs, RGBA8(230, 230, 230), 0, 0);
			wchar_t cp[32];
			swprintf_s(cp, L"%s %s", TT(TX_CP), TacNum(u.cp));
			m_r.HudText(cp, tx + tw - bw - U(8), cy, U(12), u.cp >= 100 ? RGBA8(255, 214, 80) : RGBA8(210, 170, 70), 2, 0);
			float frac = u.hpShow / max(1, u.ch.stat[S_HP]);
			Bar(tx + tw - bw, cy + U(2), bw, U(8), frac, HpFillCol(u, frac), HpBackCol(u));
			cy += gapHp;
			if (u.ch.stat[S_MP] > 0) {
			swprintf_s(hp, L"%s %s/%s", TT(TX_ST_MP), TacNum(u.mp), TacNum(u.ch.stat[S_MP]));
			m_r.HudText(hp, tx, cy, FitTextPx(hp, tw - bw - U(8), U(12), 0), RGBA8(220, 220, 240), 0, 0);
				Bar(tx + tw - bw, cy + U(2), bw, U(7), (float)u.mp / max(1, u.ch.stat[S_MP]), RGBA8(110, 170, 255), RGBA8(40, 70, 170));
				cy += gapMp;
			}
		}
		if (nSk > 0 && cy < textLim) {
			cy += U(6);
			for (int i = 0; i < nSk; i++) {
				if (cy > textLim) break;
				float fs = linePx;
				float lw = m_r.TextWidth(skLine[i], fs, 0);
				if (lw > tw && lw > 1.f) fs *= tw / lw;
				m_r.HudText(skLine[i], tx, cy, fs, RGBA8(186, 214, 255), 0, 0);
				cy += U(15);
			}
		}
		return;
	}
	float ps = big ? U(96.f) : U(78.f);
	float linePx = U(12);
	float baseH = big ? U(156.f) : U(132.f);
	float gapLim = max(6.f, U(12.f));
	float limitBot = big ? ((float)m_h - m_hud.margin) : (m_hud.logTop - gapLim);
	float room = limitBot - y;
	if (room < U(80)) room = U(80);
	int pathLines = 0;
	float h = FitCardH(m_r, &u, w, big, ps, U(30), baseH, linePx, room, &pathLines);
	if (y + h > limitBot) h = max(U(72), limitBot - y);
	if (ps > h - U(16)) ps = max(U(40), h - U(16));
	note(x, y, w, h);
	Panel(x, y, w, h);
	DWORD fc = u.team == TEAM_PLAYER ? RGBA8(110, 170, 255) : FoeInk(u);
		DrawPortrait(BattlePortrait(ui), x + U(10), y + U(10), ps, fc);
		DrawPortraitBuffs(u, x + U(10), y + U(10), ps);
	float tx = x + ps + U(20), tw = w - ps - U(30);
	if (tw < U(48)) tw = U(48);
	wchar_t nm[96];
	UnitTitle(u, nm, 64);
	if (!u.alive) {
		wchar_t ko[112];
		swprintf_s(ko, L"%s  %s", nm, TT(TX_RS_KO));
		wcscpy_s(nm, ko);
	}
	m_r.HudText(nm, tx, y + U(16), U(big ? 17.f : 15.f), u.alive ? RGBA8(255, 255, 255) : RGBA8(255, 176, 168), 0, 1);
	wchar_t l[128];
	float cy = y + U(34);
	if (u.team == TEAM_PLAYER) {
		unsigned __int64 tlv; int showExp, showNeed, leftExp;
		CharExpView(u.ch, tlv, showExp, showNeed, leftExp);
		(void)leftExp;
		swprintf_s(l, L"%s%s  %s%s", TT(TX_MISC_LV), TacNumU64(tlv), ClassName(u.ch.cls), UnitMoveType(u) == MV_FLY ? L"  ✈" : L"");
		m_r.HudText(l, tx, cy, FitTextPx(l, tw, U(12), 0), RGBA8(255, 226, 150), 0, 0);
		cy += U(16);
		if (pathLines > 0 && cy + U(14) < y + h - U(28)) {
			cy += DrawJobPath(m_r, u.ch, tx, cy - U(6), tw, linePx, RGBA8(210, 220, 235), pathLines) + U(2);
		}
		if (cy + U(12) < y + h - U(8)) {
			swprintf_s(l, L"%s %s/%s", TT(TX_MISC_EXP), TacNum(showExp), TacNum(showNeed));
			m_r.HudText(l, tx, cy, FitTextPx(l, tw, U(12), 0), RGBA8(180, 220, 255), 0, 0);
			cy += U(14);
		}
		if (cy + U(6) < y + h - U(8)) {
			float expF = (showNeed <= 0) ? 1.f : (float)showExp / (float)showNeed;
			if (expF < 0.f) expF = 0.f;
			if (expF > 1.f) expF = 1.f;
			Bar(tx, cy + U(1), tw, U(4), expF, RGBA8(120, 210, 255), RGBA8(36, 64, 110));
			cy += U(10);
		}
	} else {
		swprintf_s(l, L"%s%s  %s%s", TT(TX_MISC_LV), TacNum(u.ch.lv), UnitClassOrRaceLabel(u), UnitMoveType(u) == MV_FLY ? L"  ✈" : L"");
		m_r.HudText(l, tx, y + U(36), FitTextPx(l, tw, U(13), 0), RGBA8(255, 226, 150), 0, 0);
		wchar_t wk[240];
		UnitWeakText(u, wk, 240);
		float wfs = U(12);
		if (m_r.TextWidth(wk, wfs, 0) > tw && m_r.TextWidth(wk, wfs, 0) > 1.f) wfs = U(10);
		m_r.HudText(wk, tx, y + U(50), wfs, RGBA8(255, 186, 120), 0, 0);
	}
	float by = u.team == TEAM_PLAYER ? cy : (y + U(66));
	if (big) {
		// 左下の欄は数値だけ。バーはログ側へ食い込むので置かない。
		wchar_t hp[48], mp[48], cp[32];
		swprintf_s(hp, L"%s %s/%s", TT(TX_ST_HP), TacNum((int)(u.hpShow + .5f)), TacNum(u.ch.stat[S_HP]));
		mp[0] = 0;
		if (u.ch.stat[S_MP] > 0) swprintf_s(mp, L"%s %s/%s", TT(TX_ST_MP), TacNum(u.mp), TacNum(u.ch.stat[S_MP]));
		swprintf_s(cp, L"%s %s", TT(TX_CP), TacNum(u.cp));
		float fs = U(12);
		float gap = U(12);
		float need = m_r.TextWidth(hp, fs, 0) + gap + m_r.TextWidth(cp, fs, 0);
		if (mp[0]) need += gap + m_r.TextWidth(mp, fs, 0);
		if (need > tw && need > 1.f) fs *= tw / need;
		float hx = tx;
		m_r.HudText(hp, hx, by + U(2), fs, RGBA8(230, 230, 230), 0, 0);
		hx += m_r.TextWidth(hp, fs, 0) + gap;
		if (mp[0]) {
			m_r.HudText(mp, hx, by + U(2), fs, RGBA8(190, 210, 255), 0, 0);
			hx += m_r.TextWidth(mp, fs, 0) + gap;
		}
		m_r.HudText(cp, hx, by + U(2), fs, u.cp >= 100 ? RGBA8(255, 214, 80) : RGBA8(210, 170, 70), 0, 0);
	} else {
		float bw = tw * .36f;
		swprintf_s(l, L"%s %s/%s", TT(TX_ST_HP), TacNum((int)(u.hpShow + .5f)), TacNum(u.ch.stat[S_HP]));
		m_r.HudText(l, tx, by + U(2), FitTextPx(l, tw - bw - U(8), U(12), 0), RGBA8(230, 230, 230), 0, 0);
		{
			wchar_t cp[32];
			swprintf_s(cp, L"%s %s", TT(TX_CP), TacNum(u.cp));
			m_r.HudText(cp, tx + tw - bw - U(8), by + U(2), U(12), u.cp >= 100 ? RGBA8(255, 214, 80) : RGBA8(210, 170, 70), 2, 0);
		}
		float frac = u.hpShow / max(1, u.ch.stat[S_HP]);
		Bar(tx + tw - bw, by + U(4), bw, U(8), frac, HpFillCol(u, frac), HpBackCol(u));
		by += U(20);
		if (u.ch.stat[S_MP] > 0) {
			swprintf_s(l, L"%s %s/%s", TT(TX_ST_MP), TacNum(u.mp), TacNum(u.ch.stat[S_MP]));
			m_r.HudText(l, tx, by + U(2), FitTextPx(l, tw - bw - U(8), U(12), 0), RGBA8(220, 220, 240), 0, 0);
			Bar(tx + tw - bw, by + U(4), bw, U(7), (float)u.mp / max(1, u.ch.stat[S_MP]), RGBA8(110, 170, 255), RGBA8(40, 70, 170));
		}
	}
	if (big && by + U(14) < y + h - U(4)) {
		by += U(16);
		swprintf_s(l, L"%s%s %s%s %s%s %s%s %s%s %s%s", TT(TX_ST_STR), TacNum(UnitStat(u, S_STR)), TT(TX_ST_MAG), TacNum(UnitStat(u, S_MAG)), TT(TX_ST_DEF), TacNum(UnitStat(u, S_DEF)),
			TT(TX_ST_RES), TacNum(UnitStat(u, S_RES)), TT(TX_ST_AGI), TacNum(UnitStat(u, S_AGI)), TT(TX_ST_MOV), TacNum(UnitStat(u, S_MOV)));
		float sfs = U(11);
		float sw = m_r.TextWidth(l, sfs, 0);
		if (sw > tw && sw > 1.f) sfs *= tw / sw;
		if (by + U(8) < y + h - U(2)) m_r.HudText(l, tx, by + U(6), sfs, RGBA8(210, 210, 220), 0, 0);
		by += U(16);
		wchar_t st[160] = L"";
		if (!(m_seqCut && m_cutStage == 0)) {
		wchar_t bit[40];
		if (u.poison > 0) { swprintf_s(bit, L"%s%d ", TT(TX_BT_POISON), u.poison); wcscat_s(st, bit); }
		if (u.slow > 0) { swprintf_s(bit, L"%s%d ", EffectWord(EF_SLOW), u.slow); wcscat_s(st, bit); }
		if (u.defDown > 0) { swprintf_s(bit, L"%s%d ", EffectWord(EF_DEFDOWN), u.defDown); wcscat_s(st, bit); }
		if (u.sleep > 0) { swprintf_s(bit, L"%s ", EffectWord(EF_SLEEP)); wcscat_s(st, bit); }
		if (u.confuse > 0) { swprintf_s(bit, L"%s%d ", EffectWord(EF_CONFUSE), u.confuse); wcscat_s(st, bit); }
		if (u.stun > 0) { swprintf_s(bit, L"%s ", EffectWord(EF_STUN)); wcscat_s(st, bit); }
		if (u.freeze > 0) { swprintf_s(bit, L"%s%d ", EffectWord(EF_FREEZE), u.freeze); wcscat_s(st, bit); }
		if (u.burn > 0) { swprintf_s(bit, L"%s%d ", EffectWord(EF_BURN), u.burn); wcscat_s(st, bit); }
		if (u.bleed > 0) { swprintf_s(bit, L"%s%d ", EffectWord(EF_BLEED), u.bleed); wcscat_s(st, bit); }
		if (u.blind > 0) { swprintf_s(bit, L"%s%d ", EffectWord(EF_BLIND), u.blind); wcscat_s(st, bit); }
		if (u.silence > 0) { swprintf_s(bit, L"%s%d ", EffectWord(EF_SILENCE), u.silence); wcscat_s(st, bit); }
		AppendUnitBuffsText(u, st, _countof(st));
		if (u.team == TEAM_ENEMY && !u.alert) { wcscat_s(st, TT(TX_BT_ASLEEP)); wcscat_s(st, L" "); }
		}
		if (st[0] && by + U(8) < y + h - U(2)) m_r.HudText(st, tx, by + U(6), U(11), RGBA8(200, 230, 255), 0, 0);
	}
}

void Game::DrawTurnOrder()
{
	int order[12];
	const int acting = (m_turnOpen && m_cur >= 0 && m_b.u[m_cur].alive) ? m_cur : -1;
	int cost = 1000;
	if (acting >= 0) {
		/* 道具の予告は遅れ10。実使用は 0〜20 で手番がすぐ戻る。 */
		if (m_phase == PH_P_ITEM || (m_phase == PH_P_CMD && m_focusId == ID_BT_ITEM))
			cost = max(0, m_b.u[acting].ct - (1000 - 10));
		else if (m_phase == PH_P_TARGET || m_phase == PH_P_SKILLTARGET || m_phase == PH_P_SHOVE) cost = 1000;
		else if (m_phase == PH_P_CMD || m_phase == PH_P_SKILLS || m_phase == PH_P_SUMMON) cost = (m_focusId == ID_BT_WAIT || m_focusId == ID_BT_DOOR) ? 600 : 1000;
		else if (m_phase == PH_P_MOVE && m_cursorValid) {
			int t = m_b.UnitAt(m_cx, m_cz, m_cLayer);
			BOOL atk = t >= 0 && m_b.u[t].alive && m_b.u[t].team != m_b.u[m_cur].team && (m_pathN > 1 || CanTarget(m_cur, t, -1));
			cost = atk ? 1000 : (m_pathN > 1 || m_moved ? 800 : 600);
		} else if (m_moved) cost = 800;
		else cost = 600;
	}
	int insertAt = -1;
	int n = m_b.PredictOrder(order, 8, acting, cost, acting >= 0 ? &insertAt : NULL);
	if (n > 8) n = 8;
	BOOL diff = (n != m_ordSnapN);
	if (!diff) for (int i = 0; i < n; i++) if (order[i] != m_ordSnap[i]) diff = TRUE;
	if (diff) {
		int oldN = m_ordSnapN;
		int old[8];
		for (int i = 0; i < oldN && i < 8; i++) old[i] = m_ordSnap[i];
		m_ordLeave = -1;
		for (int j = 0; j < oldN && j < 8; j++) {
			BOOL still = FALSE;
			for (int i = 0; i < n; i++) if (order[i] == old[j]) still = TRUE;
			if (!still) m_ordLeave = old[j];
		}
		for (int i = 0; i < n; i++) {
			m_ordFrom[i] = -1;
			for (int j = 0; j < oldN && j < 8; j++) if (old[j] == order[i]) m_ordFrom[i] = j;
		}
		for (int i = 0; i < n; i++) m_ordSnap[i] = order[i];
		m_ordSnapN = n;
		m_ordAnimT = m_time;
	}
	float slide = 1.f - Smooth01(Clampf((m_time - m_ordAnimT) / .34f, 0, 1));
	int aimTg[MAX_UNITS];
	int aimN = 0;
	unsigned char aimOn[MAX_UNITS];
	memset(aimOn, 0, sizeof(aimOn));
	if ((m_phase == PH_P_TARGET || m_phase == PH_P_SKILLTARGET) && m_cur >= 0 && m_cursorValid && CursorInAttackRange()) {
		if (m_phase == PH_P_SKILLTARGET && m_cmdSkill >= 0)
			aimN = SkillTargets(m_b, m_cur, m_cmdSkill, m_cx, m_cz, aimTg, MAX_UNITS);
		else {
			int t = m_b.UnitAt(m_cx, m_cz, m_cLayer);
			if (t >= 0 && CanTarget(m_cur, t, -1)) aimTg[aimN++] = t;
		}
		for (int k = 0; k < aimN; k++) if (aimTg[k] >= 0 && aimTg[k] < MAX_UNITS) aimOn[aimTg[k]] = 1;
	}
	float w = m_hud.orderW > 8.f ? m_hud.orderW : min(U(188.f), (float)m_w * 0.4f);
	float x = m_hud.orderW > 8.f ? m_hud.orderX : (float)m_w - w - 8.f;
	float y = max(4.f, m_hud.margin > 0.f ? m_hud.margin : U(14));
	float maxB = m_hud.orderMaxB > y + 20.f ? m_hud.orderMaxB : (float)m_h * 0.55f;
	int arrows = insertAt >= 0 ? 1 : 0;
	int rows = n + ((m_cur >= 0 && m_b.u[m_cur].alive) ? 1 : 0);
	if (rows < 1) rows = 1;
	float maxH = max(24.f, maxB - y);
	float head = min(U(30.f), maxH * 0.22f);
	if (head < 12.f) head = 12.f;
	float gap = min(U(18.f), maxH * 0.08f);
	float rh = U(40);
	float chrome = head + gap * arrows;
	if (chrome + rh * rows > maxH) {
		rh = (maxH - chrome) / (float)rows;
		while (rh < 12.f && n > 2) { n--; rows--; rh = (maxH - chrome) / (float)rows; }
		if (rh < 10.f) rh = 10.f;
	}
	float panelH = chrome + rh * rows;
	if (y + panelH > maxB) panelH = maxB - y;
	m_orderBottom = y + panelH;
	Panel(x, y, w, panelH);
	m_r.HudText(TT(TX_BT_ORDER), x + w * .5f, y + head * .55f, min(U(14.f), head * .7f), RGBA8(255, 226, 150), 1, 1);
	if (m_ordLeave >= 0 && slide > 0.05f)
		m_r.HudText(L"▼", x + w - U(16), y + U(16), U(14), RGBA8(255, 140, 110), 2, 1);
	float ry = y + head;
	auto row = [&](int ui, float y0, float xoff, BOOL now, BOOL ghost, const wchar_t* arrow) {
		const Unit& u = m_b.u[ui];
		DWORD fc = u.team == TEAM_PLAYER ? RGBA8(110, 170, 255) : FoeInk(u);
		if (ghost) fc = RGBA8(255, 210, 90);
		if (now) m_r.HudRect(x + U(4), y0, w - U(8), rh - U(4), RGBA8(255, 220, 120, 60));
		if (ghost) m_r.HudRect(x + U(4), y0, w - U(8), rh - U(4), RGBA8(255, 190, 60, 50));
		float ps = max(4.f, rh * 0.72f);
		float py = y0 + max(1.f, (rh - ps) * .35f);
		DrawPortrait(BattlePortrait(ui), x + U(4) + xoff, py, ps, fc);
		DrawPortraitBuffs(u, x + U(4) + xoff, py, ps);
		if (ui >= 0 && ui < MAX_UNITS && aimOn[ui] && aimN > 0 && ps >= 12.f) {
			wchar_t nb[8];
			swprintf_s(nb, L"%d", aimN);
			float bs = max(11.f, min(U(16.f), ps * 0.5f));
			float bx = x + U(4) + xoff + ps - bs * 0.72f;
			float by = py - bs * 0.12f;
			m_r.HudRect(bx, by, bs, bs, RGBA8(28, 16, 6, 235));
			m_r.HudFrame(bx, by, bs, bs, 1.f, RGBA8(255, 214, 90));
			m_r.HudText(nb, bx + bs * .5f, by + bs * .5f, min(U(12.f), bs * 0.7f), RGBA8(255, 236, 160), 1, 1);
		}
		wchar_t nm[64];
		UnitTitle(u, nm, 64);
		float nameMax = max(8.f, w - ps - U(28));
		m_r.HudText(nm, x + ps + U(8) + xoff, y0 + rh * .32f, FitTextPx(nm, nameMax, min(U(12.f), rh * 0.34f), now || ghost), ghost ? RGBA8(255, 230, 150) : (now ? RGBA8(255, 240, 180) : RGBA8(240, 240, 240)), 0, now || ghost);
		if (ghost) m_r.HudText(TT(TX_BT_REJOIN), x + w - U(22), y0 + rh * .32f, U(11), RGBA8(255, 210, 90), 2, 1);
		if (arrow) m_r.HudText(arrow, x + w - U(8), y0 + rh * .28f, U(13), RGBA8(255, 210, 90), 2, 1);
		float frac = u.hpShow / max(1, u.ch.stat[S_HP]);
		Bar(x + ps + U(8), y0 + rh * .64f, max(8.f, w - ps - U(20)), max(2.f, rh * 0.14f), frac, fc, fc);
	};
	if (m_cur >= 0 && m_b.u[m_cur].alive) row(m_cur, ry, 0, TRUE, FALSE, NULL);
	if (m_cur >= 0 && m_b.u[m_cur].alive) ry += rh;
	for (int i = 0; i < n; i++) {
		if (i == insertAt) {
			float bob = sinf(m_time * 7.f) * U(3);
			m_r.HudText(L"▼", x + U(16), ry + gap * .45f + bob, U(16), RGBA8(255, 210, 80), 1, 1);
			m_r.HudRect(x + U(28), ry + gap * .42f, w - U(40), U(2), RGBA8(255, 200, 70, 220));
			ry += gap;
		}
		int from = m_ordFrom[i];
		float y0 = ry;
		float xoff = 0;
		const wchar_t* arrow = NULL;
		if (slide > 0.02f) {
			if (from < 0) { xoff = U(26) * slide; arrow = L"▶"; }
			else if (from != i) y0 = ry + (from - i) * rh * slide;
			if (from >= 0 && from < i) arrow = L"▼";
			else if (from > i) arrow = L"▲";
		}
		row(order[i], y0, xoff, FALSE, order[i] == acting, arrow);
		ry += rh;
	}
}

void Game::DrawShowMinimap(float x, float y, float s)
{
	if (!m_showBuilt || !m_r.MinimapSrv()) return;
	m_r.HudRect(x - U(4), y - U(4), s + U(8), s + U(8), RGBA8(8, 10, 16, 210));
	const Map& map = m_showMap;
	int x0 = MAPN, z0 = MAPN, x1 = 0, z1 = 0;
	for (int z = 0; z < MAPN; z++) for (int xx = 0; xx < MAPN; xx++) {
		if (map.At(xx, z).t == T_VOID) continue;
		if (xx < x0) x0 = xx;
		if (z < z0) z0 = z;
		if (xx > x1) x1 = xx;
		if (z > z1) z1 = z;
	}
	if (x0 > x1) { x0 = 0; z0 = 0; x1 = MAPN - 1; z1 = MAPN - 1; }
	const float yaw = m_showYaw;
	const float rx = -cosf(yaw), rz = sinf(yaw);
	const float fx = -sinf(yaw), fz = -cosf(yaw);
	const float wx0 = (float)x0, wz0 = (float)z0, wx1 = (float)(x1 + 1), wz1 = (float)(z1 + 1);
	float cu[4], cv[4];
	auto proj = [&](float wx, float wz, float& u, float& v) {
		u = wx * rx + wz * rz;
		v = wx * fx + wz * fz;
	};
	proj(wx0, wz0, cu[0], cv[0]);
	proj(wx1, wz0, cu[1], cv[1]);
	proj(wx1, wz1, cu[2], cv[2]);
	proj(wx0, wz1, cu[3], cv[3]);
	float umin = cu[0], umax = cu[0], vmin = cv[0], vmax = cv[0];
	for (int i = 1; i < 4; i++) {
		if (cu[i] < umin) umin = cu[i];
		if (cu[i] > umax) umax = cu[i];
		if (cv[i] < vmin) vmin = cv[i];
		if (cv[i] > vmax) vmax = cv[i];
	}
	float span = max(umax - umin, vmax - vmin);
	if (span < 1.f) span = 1.f;
	const float cs = s / span;
	const float tw = (umax - umin) * cs, th = (vmax - vmin) * cs;
	const float ox = x + (s - tw) * .5f, oy = y + (s - th) * .5f;
	auto toScreen = [&](float wx, float wz, float& sx, float& sy) {
		float u, v;
		proj(wx, wz, u, v);
		sx = ox + (u - umin) * cs;
		sy = oy + (vmax - v) * cs;
	};
	int showL = (m_r.MinimapLayers() > 1 && m_cLayer >= 0 && m_cLayer < m_r.MinimapLayers()) ? m_cLayer : (m_r.MinimapLayers() > 1 ? 1 : 0);
	if (m_r.MinimapSrv(showL)) {
		float xy[8], uv[8];
		const float corn[4][2] = { { wx0, wz0 }, { wx1, wz0 }, { wx1, wz1 }, { wx0, wz1 } };
		const float uvs[4][2] = { { wx0 / MAPN, wz0 / MAPN }, { wx1 / MAPN, wz0 / MAPN }, { wx1 / MAPN, wz1 / MAPN }, { wx0 / MAPN, wz1 / MAPN } };
		for (int i = 0; i < 4; i++) {
			toScreen(corn[i][0], corn[i][1], xy[i * 2], xy[i * 2 + 1]);
			uv[i * 2] = uvs[i][0]; uv[i * 2] = uvs[i][0]; uv[i * 2 + 1] = uvs[i][1];
		}
		m_r.HudQuad(m_r.MinimapSrv(showL), xy, uv, 0xFFFFFFFF);
	}
	for (int g = 0; g < map.nGrp; g++) {
		const MapGroup& grp = map.grp[g];
		if (grp.n <= 0) continue;
		float sx, sy;
		toScreen(grp.ax + .5f, grp.az + .5f, sx, sy);
		float d = max(cs * (grp.boss ? .85f : .65f), U(grp.boss ? 6.f : 4.5f));
		m_r.HudRect(sx - d * .5f, sy - d * .5f, d, d, grp.boss ? RGBA8(255, 220, 70) : RGBA8(230, 80, 70));
	}
	for (int i = 0; i < map.nP; i++) {
		float sx, sy;
		toScreen(map.pStartX[i] + .5f, map.pStartZ[i] + .5f, sx, sy);
		float d = max(cs * .7f, U(5));
		m_r.HudRect(sx - d * .5f, sy - d * .5f, d, d, RGBA8(90, 190, 255));
	}
	{
		int band = MapSpiralBand(map);
		int tx = band == 0 ? TX_MAP_NORM : (band == 1 ? TX_MAP_SP_S : (band == 2 ? TX_MAP_SP_M : TX_MAP_SP_L));
		m_r.HudRect(x, y + s - U(16), s, U(16), RGBA8(8, 10, 16, 210));
		m_r.HudText(TT(tx), x + s * .5f, y + s - U(8), FitTextPx(TT(tx), s - U(4), U(11), 1), RGBA8(220, 232, 255), 1, 1);
	}
}

void Game::DrawMinimap(float x, float y, float s, int layer)
{
	if (layer < 0) layer = 0;
	if (layer >= LAY_N) layer = LAY_N - 1;
	m_r.HudRect(x - U(6), y - U(6), s + U(12), s + U(12), RGBA8(8, 10, 16, 230));
	int x0 = MAPN, z0 = MAPN, x1 = 0, z1 = 0;
	for (int z = 0; z < MAPN; z++) for (int xx = 0; xx < MAPN; xx++) {
		if (m_b.map.At(xx, z).t == T_VOID) continue;
		if (xx < x0) x0 = xx;
		if (z < z0) z0 = z;
		if (xx > x1) x1 = xx;
		if (z > z1) z1 = z;
	}
	if (x0 > x1) { x0 = 0; z0 = 0; x1 = MAPN - 1; z1 = MAPN - 1; }
	x0 = max(0, x0 - 1); z0 = max(0, z0 - 1);
	x1 = min(MAPN - 1, x1 + 1); z1 = min(MAPN - 1, z1 + 1);
	// 画面右 = ミニマップ右、画面奥 = ミニマップ上。ワールド +X を右に置くとカメラ向きで左右が反転する。
	const float yaw = m_camYaw;
	const float rx = -cosf(yaw), rz = sinf(yaw);
	const float fx = -sinf(yaw), fz = -cosf(yaw);
	auto proj = [&](float wx, float wz, float& u, float& v) {
		u = wx * rx + wz * rz;
		v = wx * fx + wz * fz;
	};
	const float wx0 = (float)x0, wz0 = (float)z0, wx1 = (float)(x1 + 1), wz1 = (float)(z1 + 1);
	float cu[4], cv[4];
	proj(wx0, wz0, cu[0], cv[0]);
	proj(wx1, wz0, cu[1], cv[1]);
	proj(wx1, wz1, cu[2], cv[2]);
	proj(wx0, wz1, cu[3], cv[3]);
	float umin = cu[0], umax = cu[0], vmin = cv[0], vmax = cv[0];
	for (int i = 1; i < 4; i++) {
		if (cu[i] < umin) umin = cu[i];
		if (cu[i] > umax) umax = cu[i];
		if (cv[i] < vmin) vmin = cv[i];
		if (cv[i] > vmax) vmax = cv[i];
	}
	float span = max(umax - umin, vmax - vmin);
	if (span < 1.f) span = 1.f;
	const float cs = s / span;
	const float tw = (umax - umin) * cs, th = (vmax - vmin) * cs;
	const float ox = x + (s - tw) * .5f, oy = y + (s - th) * .5f;
	auto toScreen = [&](float wx, float wz, float& sx, float& sy) {
		float u, v;
		proj(wx, wz, u, v);
		sx = ox + (u - umin) * cs;
		sy = oy + (vmax - v) * cs;
	};
	if (m_r.MinimapSrv(layer)) {
		float xy[8], uv[8];
		const float corn[4][2] = { { wx0, wz0 }, { wx1, wz0 }, { wx1, wz1 }, { wx0, wz1 } };
		const float usu[4] = { wx0 / (float)MAPN, wx1 / (float)MAPN, wx1 / (float)MAPN, wx0 / (float)MAPN };
		const float usv[4] = { wz0 / (float)MAPN, wz0 / (float)MAPN, wz1 / (float)MAPN, wz1 / (float)MAPN };
		for (int i = 0; i < 4; i++) {
			toScreen(corn[i][0], corn[i][1], xy[i * 2], xy[i * 2 + 1]);
			uv[i * 2] = usu[i];
			uv[i * 2 + 1] = usv[i];
		}
		m_r.HudQuad(m_r.MinimapSrv(layer), xy, uv, 0xFFFFFFFF);
	}
	for (int z = z0; z <= z1; z++) for (int xx = x0; xx <= x1; xx++) {
		const Cell& c = m_b.map.At(xx, z);
		if (!LayerOn(c, layer) || LayerTr(c, layer) != T_WATER) continue;
		float sx, sy;
		toScreen(xx + .5f, z + .5f, sx, sy);
		if (sx < x || sy < y || sx > x + s || sy > y + s) continue;
		float ph = 0.5f + 0.5f * sinf(m_time * 3.2f + xx * 0.7f + z * 0.4f);
		float d = max(2.f, cs * 0.28f);
		m_r.HudRect(sx - d * .5f, sy - d * ph * .4f, d, max(1.f, d * 0.35f), RGBA8(230, 248, 255, (int)(50 + 90 * ph)));
	}
	DWORD frame = layer == m_cLayer ? RGBA8(255, 220, 140) : RGBA8(120, 110, 90);
	m_r.HudFrame(x - U(6), y - U(6), s + U(12), s + U(12), U(2.5f), frame);
	DWORD lc = layer == 0 ? RGBA8(140, 210, 255) : (layer == 1 ? RGBA8(255, 220, 120) : (layer == 2 ? RGBA8(255, 150, 190) : (layer == 3 ? RGBA8(140, 240, 190) : RGBA8(195, 165, 255))));
	wchar_t lab[24];
	if (m_cursorValid && Map::In(m_cx, m_cz) && LayerOn(m_b.map.At(m_cx, m_cz), layer) && LayerHt(m_b.map.At(m_cx, m_cz), layer) > MAXH)
		swprintf_s(lab, L"%d (H%d)", layer + 1, LayerHt(m_b.map.At(m_cx, m_cz), layer));
	else
		swprintf_s(lab, L"%d", layer + 1);
	m_r.HudText(lab, x + U(22), y + U(16), U(15), lc, 1, 1);
	auto dots = [&](float xA, float yA, float xB, float yB, int steps, float th, DWORD col) {
		const float L = x, T = y, R = x + s, B = y + s;
		auto code = [&](float px, float py) {
			int c = 0;
			if (px < L) c |= 1;
			if (px > R) c |= 2;
			if (py < T) c |= 4;
			if (py > B) c |= 8;
			return c;
		};
		int c0 = code(xA, yA), c1 = code(xB, yB);
		for (int guard = 0; guard < 8; guard++) {
			if (!(c0 | c1)) break;
			if (c0 & c1) return;
			int c = c0 ? c0 : c1;
			float nx, ny;
			if (c & 3) {
				float dx = xB - xA;
				if (fabsf(dx) < 1e-4f) return;
				float edge = (c & 1) ? L : R;
				ny = yA + (yB - yA) * (edge - xA) / dx;
				nx = edge;
			} else {
				float dy = yB - yA;
				if (fabsf(dy) < 1e-4f) return;
				float edge = (c & 4) ? T : B;
				nx = xA + (xB - xA) * (edge - yA) / dy;
				ny = edge;
			}
			if (c == c0) { xA = nx; yA = ny; c0 = code(xA, yA); }
			else { xB = nx; yB = ny; c1 = code(xB, yB); }
		}
		if (c0 | c1) return;
		if (steps < 1) steps = 1;
		for (int i = 0; i <= steps; i++) {
			float t = i / (float)steps;
			float px = xA + (xB - xA) * t, py = yA + (yB - yA) * t;
			if (px < L || px > R || py < T || py > B) continue;
			m_r.HudRect(px - th, py - th, th * 2.f, th * 2.f, col);
		}
	};
	for (int g = ((x0 + 3) / 4) * 4; g <= x1; g += 4) {
		float ax, ay, bx, by;
		toScreen((float)g, wz0, ax, ay);
		toScreen((float)g, wz1, bx, by);
		dots(ax, ay, bx, by, 16, 0.7f, RGBA8(255, 255, 255, 28));
	}
	for (int g = ((z0 + 3) / 4) * 4; g <= z1; g += 4) {
		float ax, ay, bx, by;
		toScreen(wx0, (float)g, ax, ay);
		toScreen(wx1, (float)g, bx, by);
		dots(ax, ay, bx, by, 16, 0.7f, RGBA8(255, 255, 255, 28));
	}
	{
		float gy = m_camTarget.y;
		float sxv[4] = { 0, (float)m_w, (float)m_w, 0 };
		float syv[4] = { 0, 0, (float)m_h, (float)m_h };
		float sxp[4], syp[4];
		BOOL ok = TRUE;
		for (int i = 0; i < 4; i++) {
			V3 org, dir;
			m_r.ScreenRay(sxv[i], syv[i], org, dir);
			if (fabsf(dir.y) < 1e-4f) { ok = FALSE; break; }
			float t = (gy - org.y) / dir.y;
			if (t < 0.02f) { ok = FALSE; break; }
			toScreen(org.x + dir.x * t, org.z + dir.z * t, sxp[i], syp[i]);
		}
		if (ok) {
			dots(sxp[0], syp[0], sxp[1], syp[1], 18, 1.f, RGBA8(255, 255, 255, 210));
			dots(sxp[1], syp[1], sxp[2], syp[2], 18, 1.f, RGBA8(255, 255, 255, 210));
			dots(sxp[2], syp[2], sxp[3], syp[3], 18, 1.f, RGBA8(255, 255, 255, 210));
			dots(sxp[3], syp[3], sxp[0], syp[0], 18, 1.f, RGBA8(255, 255, 255, 210));
		}
	}
	int sightMap = TacSightTiles(m_b.weather);
	auto seenCell = [&](int x, int z) -> BOOL {
		if (sightMap <= 0) return TRUE;
		for (int p = 0; p < m_b.nUnits; p++) {
			if (!m_b.u[p].alive || m_b.u[p].team != TEAM_PLAYER) continue;
			if (Dist(x, z, m_b.u[p].x, m_b.u[p].z) <= sightMap) return TRUE;
		}
		return FALSE;
	};
	if (sightMap > 0) {
		for (int z = z0; z <= z1; z++) for (int xx = x0; xx <= x1; xx++) {
			if (seenCell(xx, z)) continue;
			float sx, sy;
			toScreen(xx + .5f, z + .5f, sx, sy);
			if (sx < x - cs || sy < y - cs || sx > x + s + cs || sy > y + s + cs) continue;
			float d = max(cs * 1.05f, 2.f);
			m_r.HudRect(sx - d * .5f, sy - d * .5f, d, d, RGBA8(8, 10, 18, 214));
		}
	}
	if (TacHasVar(m_b, TAC_VAR_VEIL)) {
		for (int z = z0; z <= z1; z++) for (int xx = x0; xx <= x1; xx++) {
			if (VeilShows(xx, z)) continue;
			float sx, sy;
			toScreen(xx + .5f, z + .5f, sx, sy);
			if (sx < x - cs || sy < y - cs || sx > x + s + cs || sy > y + s + cs) continue;
			float d = max(cs * 1.05f, 2.f);
			m_r.HudRect(sx - d * .5f, sy - d * .5f, d, d, RGBA8(40, 32, 18, 180));
		}
	}
	for (int i = 0; i < m_b.nUnits; i++) {
		const Unit& u = m_b.u[i];
		if (!u.alive) continue;
		if (u.team == TEAM_ENEMY && (FieldHides(i) || (!u.alert && !seenCell(u.x, u.z)))) continue;
		int deck = u.deck;
		if (deck < 0 || deck >= LAY_N || !LayerOn(m_b.map.At(u.x, u.z), deck)) deck = 0;
		if (deck != layer) continue;
		DWORD c = u.team == TEAM_PLAYER ? RGBA8(90, 190, 255) : (UnitIsHumanFoe(u) ? RGBA8(210, 90, 255) : (UnitIsLucky(u) ? RGBA8(70, 220, 255) : (u.boss ? RGBA8(255, 220, 70) : (u.alert == 2 ? RGBA8(255, 170, 60) : (u.alert ? RGBA8(255, 70, 60) : RGBA8(140, 50, 50))))));
		float d = max(cs * .72f, i == m_cur ? cs * .95f : cs * .78f);
		float sx, sy;
		toScreen(u.px, u.pz, sx, sy);
		m_r.HudRect(sx - d * .5f - U(1), sy - d * .5f - U(1), d + U(2), d + U(2), RGBA8(10, 10, 14, 220));
		m_r.HudRect(sx - d * .5f, sy - d * .5f, d, d, c);
	}
	if (m_cursorValid) {
		float cxy[8];
		toScreen((float)m_cx, (float)m_cz, cxy[0], cxy[1]);
		toScreen((float)(m_cx + 1), (float)m_cz, cxy[2], cxy[3]);
		toScreen((float)(m_cx + 1), (float)(m_cz + 1), cxy[4], cxy[5]);
		toScreen((float)m_cx, (float)(m_cz + 1), cxy[6], cxy[7]);
		float th = max(1.f, cs * .12f);
		dots(cxy[0], cxy[1], cxy[2], cxy[3], 6, th, RGBA8(255, 255, 255));
		dots(cxy[2], cxy[3], cxy[4], cxy[5], 6, th, RGBA8(255, 255, 255));
		dots(cxy[4], cxy[5], cxy[6], cxy[7], 6, th, RGBA8(255, 255, 255));
		dots(cxy[6], cxy[7], cxy[0], cxy[1], 6, th, RGBA8(255, 255, 255));
	}
	static const DWORD kWc[8] = {
		RGBA8(255, 80, 80), RGBA8(80, 160, 255), RGBA8(255, 210, 60), RGBA8(80, 230, 120),
		RGBA8(200, 80, 255), RGBA8(80, 230, 230), RGBA8(255, 140, 40), RGBA8(255, 120, 180)
	};
	for (int id = 0; id < 8; id++) {
		int ax = -1, az = -1, bx = -1, bz = -1;
		for (int z = 0; z < MAPN; z++) for (int xx = 0; xx < MAPN; xx++) {
			const Cell& c = m_b.map.At(xx, z);
			if (c.gimm != GM_WARP || (int)c.gparam != id) continue;
			if (ax < 0) { ax = xx; az = z; }
			else { bx = xx; bz = z; }
		}
		if (ax < 0 || bx < 0) continue;
		float xA, yA, xB, yB;
		toScreen(ax + .5f, az + .5f, xA, yA);
		toScreen(bx + .5f, bz + .5f, xB, yB);
		dots(xA, yA, xB, yB, 8, 1.5f, kWc[id]);
	}
}

static long long ApplyExpMods(const Battle& b, const Unit& u, long long g)
{
	if (g <= 0) return 0;
	if (UnitHasPas(u, PAS_EXP2)) g = g * (100 + 40 * (PasMag(u, PAS_EXP2) < 100 ? 100 : PasMag(u, PAS_EXP2)) / 100) / 100;
	else if (UnitHasPas(u, PAS_EXP)) g = g * (100 + 20 * (PasMag(u, PAS_EXP) < 100 ? 100 : PasMag(u, PAS_EXP)) / 100) / 100;
	if (g < 1) g = 1;
	int topLv = u.ch.lv;
	for (int i = 0; i < b.nUnits; i++) {
		if (b.u[i].team == TEAM_PLAYER && b.u[i].ch.lv > topLv)
			topLv = b.u[i].ch.lv;
	}
	int gap = topLv - u.ch.lv;
	if (gap > 0) {
		int pct = 100 + gap * 10;
		if (pct > 400) pct = 400;
		long long boosted = g * (long long)pct / 100;
		if (boosted > g) g = boosted;
	}
	if (g > 2147483647LL) g = 2147483647LL;
	return g;
}

static float AimPanelH(float baseH, float contentFloor, float expBlock, float compactPad, BOOL combat)
{
	if (combat) {
		float h = baseH;
		float want = contentFloor + expBlock;
		if (expBlock > 0.f && want > h) h = want;
		return h;
	}
	if (expBlock <= 0.f) return 0.f;
	return expBlock + compactPad;
}

void Game::PreviewBattleExp(long long& opt, long long& pes, int& showLv, int& nTg, BOOL& combat) const
{
	opt = 0;
	pes = 0;
	showLv = 0;
	nTg = 0;
	combat = FALSE;
	if (m_cur < 0 || m_cur >= m_b.nUnits || !m_cursorValid) return;
	if (!Map::In(m_cx, m_cz)) return;
	const Unit& a = m_b.u[m_cur];
	if (a.team != TEAM_PLAYER || a.hp <= 0) return;
	if ((m_phase == PH_P_TARGET || m_phase == PH_P_SKILLTARGET) && !CursorInAttackRange()) return;
	int skill = m_phase == PH_P_SKILLTARGET ? m_cmdSkill : -1;
	int ids[MAX_UNITS];
	int n = 0;
	int ax = m_cx, az = m_cz;
	BOOL single = FALSE;
	if (skill < 0) {
		int t = m_b.UnitAt(m_cx, m_cz, m_cLayer);
		if (CanTarget(m_cur, t, -1)) ids[n++] = t;
		single = TRUE;
	} else {
		const SkillDef& sd = SkillInfo(skill);
		if (sd.kind == SK_PASSIVE) return;
		BOOL areaCast = sd.rMax == 0 || sd.area > 0 || sd.kind == SK_HEAL || sd.kind == SK_BUFF;
		if (sd.rMax == 0) { ax = a.x; az = a.z; }
		if (areaCast) {
			if (sd.rMax == 0 || m_ovAtk[m_cz][m_cx])
				n = SkillTargets(m_b, m_cur, skill, ax, az, ids, MAX_UNITS);
		} else {
			int t = m_b.UnitAt(m_cx, m_cz, m_cLayer);
			if (CanTarget(m_cur, t, skill)) ids[n++] = t;
			single = TRUE;
		}
	}
	long long rawOpt = 0, rawPes = 0;
	BOOL canMiss = FALSE;
	int counted = 0;
	for (int i = 0; i < n; i++) {
		if (ids[i] < 0 || ids[i] >= m_b.nUnits) continue;
		const Unit& d = m_b.u[ids[i]];
		if (skill >= 0 && SkillInfo(skill).kind == SK_HEAL) {
			const SkillDef& sd = SkillInfo(skill);
			int healed = 0;
			if (sd.effect == EF_RAISE) healed = max(1, d.ch.stat[S_HP] * 45 / 100);
			else {
				int amt = PreviewHealAmount(a, d, skill);
				amt = (int)((long long)amt * FormBoostPct(m_b, m_cur, skill, ax, az) / 100);
				int room = d.ch.stat[S_HP] - d.hp;
				if (room < 0) room = 0;
				healed = amt < room ? amt : room;
			}
			long long e = ExpForHeal(a, d, healed, m_battleStage);
			rawOpt += e;
			rawPes += e;
			counted++;
		} else if (skill >= 0 && SkillInfo(skill).kind == SK_BUFF) {
			long long e = ExpForSupport(m_battleStage);
			if (e < 1) e = 1;
			rawOpt += e;
			rawPes += e;
			counted++;
		} else {
			if (!d.alive || d.hp <= 0) continue;
			Forecast f;
			CalcForecast(m_b, m_cur, ids[i], skill, f);
			int hits = f.hits > 0 ? f.hits : 1;
			int dmg = f.dmg;
			if (skill >= 0) dmg = (int)((long long)dmg * FormBoostPct(m_b, m_cur, skill, ax, az) / 100);
			if (dmg < 1) dmg = 1;
			long long swingOpt = 0;
			if (f.hit <= 0) {
				swingOpt = hits;
				canMiss = TRUE;
			} else {
				int hp = d.hp;
				for (int s = 0; s < hits; s++) {
					BOOL over = FALSE;
					if (hp <= 0 || (long long)dmg >= (long long)hp * 2) over = TRUE;
					long long e = ExpForAction(a, d, dmg, m_battleStage);
					if (over && e > 1) e *= 2;
					e /= 2;
					if (e < 1) e = 1;
					if (UnitIsLucky(d)) e *= 3;
					else if (UnitIsHumanFoe(d) && !d.boss) e *= 5;
					swingOpt += e;
					if (hp > 0) {
						hp -= dmg;
						if (hp < 0) hp = 0;
					}
				}
			}
			rawOpt += swingOpt;
			if (f.hit >= 100) rawPes += swingOpt;
			else {
				rawPes += hits;
				canMiss = TRUE;
			}
			counted++;
		}
	}
	(void)counted;
	BOOL shareExp = TRUE;
	if (skill >= 0) {
		int k = SkillInfo(skill).kind;
		if (k == SK_HEAL || k == SK_BUFF || k == SK_PASSIVE) shareExp = FALSE;
	}
	if (shareExp) {
		BYTE link[MAX_UNITS];
		MarkJoiners(m_b, m_cur, skill, ax, az, m_cLayer, link);
		int nShare = 1;
		for (int i = 0; i < m_b.nUnits; i++) if (link[i]) nShare++;
		if (nShare >= 2) {
			rawOpt = rawOpt * (long long)nShare * 105 / 100 / nShare;
			rawPes = rawPes * (long long)nShare * 105 / 100 / nShare;
		}
	}
	opt = ApplyExpMods(m_b, a, rawOpt);
	pes = ApplyExpMods(m_b, a, rawPes);
	nTg = single && counted > 0 ? 1 : counted;
	if (opt > 0 && CharTrueLv(a.ch) < ~0ull) {
		long long need = (long long)ExpToNextU(CharTrueLv(a.ch)) - (long long)a.ch.exp;
		if (need < 0) need = 0;
		if (pes >= need) showLv = 2;
		else if (opt >= need && canMiss) showLv = 1;
		else if (opt >= need) showLv = 2;
	}
	int aim = m_b.UnitAt(m_cx, m_cz, m_cLayer);
	if (aim >= 0 && CanTarget(m_cur, aim, skill)) {
		if (skill < 0) combat = TRUE;
		else {
			int k = SkillInfo(skill).kind;
			if (k != SK_HEAL && k != SK_BUFF) combat = TRUE;
		}
	}
}

void Game::DrawForecast(float* ox, float* oy, float* ow, float* oh)
{
	if (ox) *ox = 0;
	if (oy) *oy = 0;
	if (ow) *ow = 0;
	if (oh) *oh = 0;
	auto markBox = [&](float bx, float by, float bw, float bh) {
		if (ox) *ox = bx;
		if (oy) *oy = by;
		if (ow) *ow = bw;
		if (oh) *oh = bh;
	};
	long long opt = 0, pes = 0;
	int showLv = 0, nTg = 0;
	BOOL combat = FALSE;
	PreviewBattleExp(opt, pes, showLv, nTg, combat);
	(void)pes;
	if (!combat) {
		if (opt <= 0) return;
	} else {
		int t = m_b.UnitAt(m_cx, m_cz, m_cLayer);
		int skill = m_phase == PH_P_SKILLTARGET ? m_cmdSkill : -1;
		if (!CanTarget(m_cur, t, skill)) return;
	}
	int skill = m_phase == PH_P_SKILLTARGET ? m_cmdSkill : -1;
	int t = m_b.UnitAt(m_cx, m_cz, m_cLayer);
	float expBlock = opt > 0 ? (showLv ? U(44.f) : U(24.f)) : 0.f;
	float w = min(U(520.f), (float)m_w - U(16));
	float baseH = min(U(204.f), max(U(148.f), (float)m_h * .42f));
	float h = AimPanelH(baseH, U(208.f), expBlock, U(12.f), combat);
	float x = ((float)m_w - w) * .5f, y = U(8);
	{
		float left = 8.f, right = (float)m_w - 8.f, top = 8.f;
		if (m_hud.col > 40.f) right = m_hud.col - 8.f;
		float side = m_hud.stageR + 8.f;
		if (right - side >= 150.f) left = side;
		else if (m_hud.stageB > top) top = m_hud.stageB + 6.f;
		if (m_hud.partyR + 8.f > left && right - (m_hud.partyR + 8.f) >= 150.f && top < m_hud.partyB)
			left = m_hud.partyR + 8.f;
		w = min(w, max(90.f, right - left));
		x = left + max(0.f, (right - left - w) * .5f);
		float bot = m_hud.panelTop > 40.f ? m_hud.panelTop - 6.f : (float)m_h - 8.f;
		if (top + h > bot) h = max(64.f, bot - top);
		y = FitLo(y, top, max(top, bot - h));
	}
	auto drawExp = [&](float ex, float ey, float ew) {
		if (opt <= 0) return;
		wchar_t line[160];
		if (nTg > 1)
			swprintf_s(line, L"%s %s +%s   %s %d", TT(TX_BT_EXP), TT(TX_BT_EXPEST), TacNum((int)opt), TT(TX_BT_AOEN), nTg);
		else
			swprintf_s(line, L"%s %s +%s", TT(TX_BT_EXP), TT(TX_BT_EXPEST), TacNum((int)opt));
		float px = FitTextPx(line, ew - U(16), U(14), 1);
		float ty = showLv ? ey + U(11) : ey + expBlock * .5f;
		m_r.HudText(line, ex + ew * .5f, ty, px, RGBA8(186, 230, 255), 1, 1);
		if (showLv) {
			const wchar_t* lv = showLv == 2 ? TT(TX_BT_LEVELUP) : TT(TX_BT_LVMAY);
			float px2 = FitTextPx(lv, ew - U(16), U(13), 0);
			m_r.HudText(lv, ex + ew * .5f, ey + U(30), px2, showLv == 2 ? RGBA8(255, 220, 110) : RGBA8(255, 206, 140), 1, 1);
		}
	};
	if (!combat) {
		Panel(x, y, w, h, .42f);
		markBox(x, y, w, h);
		drawExp(x, y + U(6), w);
		return;
	}
	Forecast f;
	CalcForecast(m_b, m_cur, t, skill, f);
	const Unit& a = m_b.u[m_cur];
	const Unit& d = m_b.u[t];
	Panel(x, y, w, h, .42f);
	markBox(x, y, w, h);
	auto rowH = [](float px) { return px * 1.75f + 6.f; };
	float room = h - expBlock - U(8);
	float title0 = U(14), body0 = U(15), small0 = U(13), tiny0 = U(12);
	float need = rowH(title0) + rowH(body0) * 2.f + rowH(small0) * 4.f + rowH(tiny0) * 2.f;
	float sc = (room > 8.f && need > room) ? room / need : 1.f;
	if (sc < 0.68f) sc = 0.68f;
	float titlePx = title0 * sc, bodyPx = body0 * sc, smallPx = small0 * sc, tinyPx = tiny0 * sc;
	float cy = y + U(4);
	float bot = y + h - expBlock - U(2);
	{
		wchar_t ft[96];
		int wx = WeatherTx(TacWx(m_b.weather));
		int hx = HourTx(TacHour(m_b.weather));
		if (wx && hx) swprintf_s(ft, L"%s  %s  %s", TT(TX_BT_FORECAST), TT(wx), TT(hx));
		else if (wx) swprintf_s(ft, L"%s  %s", TT(TX_BT_FORECAST), TT(wx));
		else if (hx) swprintf_s(ft, L"%s  %s", TT(TX_BT_FORECAST), TT(hx));
		else wcscpy_s(ft, TT(TX_BT_FORECAST));
		m_r.HudText(ft, x + w * .5f, cy + rowH(titlePx) * .5f, FitTextPx(ft, w - U(16), titlePx, 0), RGBA8(255, 226, 150), 1, 1);
		cy += rowH(titlePx);
	}
	wchar_t nmA[64], nmD[64];
	UnitTitle(a, nmA, 64);
	UnitTitle(d, nmD, 64);
	auto pair = [&](const wchar_t* L, const wchar_t* R, float px, DWORD cL, DWORD cR, int bold) {
		if (cy + rowH(px) > bot) return;
		float yy = cy + rowH(px) * .5f;
		float col = w * .42f;
		if (L && L[0]) m_r.HudText(L, x + w * .25f, yy, FitTextPx(L, col, px, bold), cL, 1, bold);
		if (R && R[0]) m_r.HudText(R, x + w * .75f, yy, FitTextPx(R, col, px, bold), cR, 1, bold);
		cy += rowH(px);
	};
	pair(nmA, nmD, bodyPx, RGBA8(255, 255, 255), RGBA8(255, 255, 255), 1);
	wchar_t hpA[64], hpD[64];
	swprintf_s(hpA, L"%s %s", TT(TX_ST_HP), TacNum(a.hp));
	swprintf_s(hpD, L"%s %s", TT(TX_ST_HP), TacNum(d.hp));
	pair(hpA, hpD, smallPx, RGBA8(220, 220, 220), RGBA8(220, 220, 220), 0);
	wchar_t dmgA[80], dmgD[80];
	if (f.hits > 1) swprintf_s(dmgA, L"%s %s ×%d", TT(TX_BT_DMG), TacNum(f.dmg), f.hits);
	else swprintf_s(dmgA, L"%s %s", TT(TX_BT_DMG), TacNum(f.dmg));
	int el = skill >= 0 ? SkillInfo(skill).element : EL_NONE;
	BOOL weak2 = AilmentBreak(d, el) > 1.5f;
	if (!f.canCounter) wcscpy_s(dmgD, TT(TX_BT_NOCOUNTER));
	else if (f.chits > 1) swprintf_s(dmgD, L"%s %s ×%d%s", TT(TX_BT_DMG), TacNum(f.cdmg), f.chits, weak2 ? L"  ×2" : L"");
	else swprintf_s(dmgD, L"%s %s%s", TT(TX_BT_DMG), TacNum(f.cdmg), weak2 ? L"  ×2" : L"");
	pair(dmgA, dmgD, bodyPx, RGBA8(255, 200, 160), f.canCounter ? RGBA8(255, 200, 160) : RGBA8(170, 170, 180), 1);
	wchar_t hitA[64], hitD[64];
	swprintf_s(hitA, L"%s %d%%   %s %d%%", TT(TX_BT_HIT), f.hit, TT(TX_BT_CRIT), f.crit);
	if (f.canCounter) swprintf_s(hitD, L"%s %d%%   %s %d%%", TT(TX_BT_HIT), f.chit, TT(TX_BT_CRIT), f.ccrit);
	else hitD[0] = 0;
	pair(hitA, hitD, smallPx, RGBA8(220, 230, 255), RGBA8(220, 230, 255), 0);
	int after = max(0, d.hp - f.dmg * f.hits);
	int aAfter = f.canCounter ? max(0, a.hp - f.cdmg * f.chits) : a.hp;
	wchar_t aftA[64], aftD[64];
	swprintf_s(aftA, L"%s → %s", TacNum(a.hp), TacNum(aAfter));
	swprintf_s(aftD, L"%s → %s", TacNum(d.hp), TacNum(after));
	pair(aftA, aftD, smallPx, aAfter == 0 ? RGBA8(255, 120, 100) : RGBA8(200, 200, 200), after == 0 ? RGBA8(255, 120, 100) : RGBA8(200, 200, 200), 1);
	if (a.team == TEAM_PLAYER && d.team == TEAM_ENEMY) {
		int pct = FoeMasteryPct(FoeKills(d.monster));
		if (pct > 0 && cy + rowH(tinyPx) <= bot) {
			wchar_t ms[64];
			swprintf_s(ms, L"%s +%d%%", FoeMasteryWord(), pct);
			m_r.HudText(ms, x + w * .5f, cy + rowH(tinyPx) * .5f, FitTextPx(ms, w - U(16), tinyPx, 0), RGBA8(255, 214, 120), 1, 0);
			cy += rowH(tinyPx);
		}
	}
	if (cy + rowH(smallPx) <= bot) {
		wchar_t faceL[96];
		int fp = f.face == 2 ? 25 : (f.face == 1 ? 10 : -10);
		int hs = BattleHeightSteps(m_b, a.x, a.z, d.x, d.z);
		const wchar_t* face = TT(f.face == 2 ? TX_BT_FACE_BACK : (f.face == 1 ? TX_BT_FACE_SIDE : TX_BT_FACE_FRONT));
		if (hs > 0) swprintf_s(faceL, L"%s %+d%%  %s", face, fp, TT(TX_HIGH));
		else if (hs < 0) swprintf_s(faceL, L"%s %+d%%  %s", face, fp, TT(TX_LOW));
		else swprintf_s(faceL, L"%s %+d%%", face, fp);
		m_r.HudText(faceL, x + w * .5f, cy + rowH(smallPx) * .5f, FitTextPx(faceL, w - U(16), smallPx, 0), RGBA8(255, 230, 170), 1, 0);
		cy += rowH(smallPx);
	}
	if (cy + rowH(tinyPx) <= bot) {
		const TerrainDef& td = TerrainInfo(m_b.map.At(d.x, d.z).t);
		if (td.defPct || td.avoPct) {
			wchar_t ter[96];
			swprintf_s(ter, L"%s  %s+%d%%  AVO+%d%%", TT(td.nameTx), TT(TX_ST_DEF), td.defPct, td.avoPct);
			m_r.HudText(ter, x + w * .5f, cy + rowH(tinyPx) * .5f, FitTextPx(ter, w - U(16), tinyPx, 0), RGBA8(200, 220, 200), 1, 0);
		}
	}
	if (opt > 0) drawExp(x, y + h - expBlock, w);
}

static int VaultKind(const GoodDef* g)
{
	if (!g || g->extra < 200) return -1;
	return (g->extra - 200) % 8;
}
static BOOL ItemHarms(const GoodDef* g)
{
	return g && (g->item == IT_DELAY || g->extra == IX_SLOW || g->extra == IX_VENOM || g->extra == 107 || g->extra == 108 || g->extra == 117 || VaultKind(g) == 3);
}

static int ItemCheb(const Unit& src, int sx, int sz, const Unit& t)
{
	int dist = 9999;
	int sa = UnitSpan(src), st = UnitSpan(t);
	if (sa < 1) sa = 1;
	if (st < 1) st = 1;
	for (int az = 0; az < sa; az++) for (int ax = 0; ax < sa; ax++)
		for (int dz = 0; dz < st; dz++) for (int dx = 0; dx < st; dx++) {
			int d = max(abs((sx + ax) - (t.x + dx)), abs((sz + az) - (t.z + dz)));
			if (d < dist) dist = d;
		}
	return dist;
}

static BOOL ItemThrowFrom(const GoodDef* g, const Unit& src, int sx, int sz, const Unit& t)
{
	if (!g || !Map::In(sx, sz)) return FALSE;
	int dist = ItemCheb(src, sx, sz, t);
	if (dist > kItemThrow) return FALSE;
	if (g->item == IT_RAISE || g->extra == 106 || g->extra == 116 || VaultKind(g) == 2)
		return t.team == src.team && !t.alive && t.hp <= 0;
	if (ItemHarms(g))
		return t.team != src.team && t.alive && dist >= 1;
	return t.team == src.team && t.alive;
}

static BOOL ItemThrowOk(const GoodDef* g, const Unit& src, const Unit& t)
{
	return ItemThrowFrom(g, src, src.x, src.z, t);
}

static BOOL ItemPays(const Battle& b, const GoodDef* g, const Unit& t)
{
	if (!g) return FALSE;
	if (g->item == IT_RAISE || g->extra == 106 || g->extra == 116 || VaultKind(g) == 2) return TRUE;
	BOOL hurt = t.alive && t.hp < t.ch.stat[S_HP];
	BOOL mana = t.alive && t.mp < t.ch.stat[S_MP];
	BOOL ail = t.poison > 0 || t.slow > 0 || t.sleep > 0 || t.stun > 0 || t.confuse > 0 || t.defDown > 0
		|| t.freeze > 0 || t.burn > 0 || t.bleed > 0 || t.blind > 0 || t.silence > 0;
	if (g->item == IT_ELIXIR) return hurt;
	if (g->extra == IX_FULL) return hurt;
	if (g->extra == IX_CURE || g->extra == 109) return hurt || t.poison > 0;
	if (g->extra == IX_ETHER || g->extra == 104) return mana;
	if (g->extra == 100) return t.sleep > 0 || hurt;
	if (g->extra == 101) return t.confuse > 0;
	if (g->extra == 102) return t.stun > 0;
	if (g->extra == 103) return ail || hurt;
	if (g->extra == 105) return hurt || mana;
	BOOL noSlow = UnitHasPas(t, PAS_NOSLOW) || UnitAilmentHeld(t);
	BOOL noPoi = UnitHasPas(t, PAS_NOPOISON);
	if (g->item == IT_MIGHT) return t.mulTurns < 3;
	if (g->item == IT_DELAY) return !noSlow && t.ct > 0;
	if (g->extra == IX_ATK) return t.buffAtk < 6;
	if (g->extra == IX_DEF) return t.buffDef < 6;
	if (g->extra == IX_AGI) return t.buffAgi < 6;
	if (g->extra == IX_SLOW) return !noSlow && (t.ct > 0 || t.slow < 3);
	if (g->extra == IX_VENOM || g->extra == 107) return !noPoi && t.poison <= 0;
	if (g->extra == 108) return !noSlow && (t.ct > 0 || t.slow < 4);
	if (g->extra == 110) return t.buffDef < 5;
	if (g->extra == 111) return t.buffAgi < 5 || t.ct < 980;
	if (g->extra == 112) return t.burn > 0;
	if (g->extra == 113) return t.freeze > 0;
	if (g->extra == 114) return hurt || mana || ail;
	if (g->extra == 115) return t.buffAtk < 6 || t.buffDef < 6 || t.buffAgi < 6;
	if (g->extra == 117) return (!noPoi && t.poison <= 0) || (!noSlow && (t.ct > 0 || t.slow < 4));
	if (g->extra == 118) return hurt || ail || t.buffDef < 6;
	if (g->extra == 119) return mana || t.buffAgi < 6 || t.ct < 900;
	int vk = VaultKind(g);
	if (vk == 0) return hurt || mana || ail;
	if (vk == 1) return t.buffAtk < 6 || t.buffDef < 6 || t.buffAgi < 6;
	if (vk == 3) return (!noPoi && t.poison <= 0) || (!noSlow && (t.ct > 0 || t.slow < 4));
	if (vk == 4) return hurt || t.buffDef < 6;
	if (vk == 5) return t.buffAgi < 6 || t.ct < 900;
	if (vk == 6) return hurt || mana;
	if (vk == 7) return ail;
	return FALSE;
}

static BOOL ItemHelps(const Battle& b, const GoodDef* g, const Unit& src, const Unit& t)
{
	if (!ItemThrowOk(g, src, t)) return FALSE;
	return ItemPays(b, g, t);
}

static const wchar_t* RaiseNoRoomWord()
{
	return LangPick14(
		L"蘇生できる場所がないので蘇生できない",
		L"Nowhere to put them, so they cannot be raised.",
		L"Aucune case libre, donc impossible de les relever.",
		L"Nessuno spazio, quindi non si possono rialzare.",
		L"No hay sitio, así que no se les puede levantar.",
		L"일으킬 자리가 없어 소생할 수 없다.",
		L"没有可站的格子，所以无法复苏。",
		L"لا مكان لإيقافهم، لذا لا يمكن إحياؤهم.",
		L"Нет клетки, поэтому поднять нельзя.",
		L"Kein Feld frei, darum kein Beleben.",
		L"Sem casa livre, então não dá para erguer.",
		L"Geen vak vrij, dus niet op te wekken.",
		L"Brak pola, więc nie da się wskrzesić.",
		L"Yer yok, bu yüzden kaldırılamaz.");
}

void Game::UseConsumable(int good, int target)
{
	const GoodDef* g = GoodAt(good);
	if (!g || m_cur < 0) return;
	if (target < 0 || target >= m_b.nUnits) return;
	Unit& self = m_b.u[m_cur];
	if (!ItemThrowOk(g, self, m_b.u[target])) return;
	if ((g->item == IT_RAISE || g->extra == 106 || g->extra == 116 || VaultKind(g) == 2) && !RaisePlaceable(m_b, m_b.u[target])) {
		AddBanner(RaiseNoRoomWord(), NULL, RGBA8(255, 180, 160), 2, 1.8f, MSG_DROP);
		return;
	}
	if (!GoodTake(m_save, good)) return;
	Unit* dst = &m_b.u[target];
	int hpBefore = dst->hp;
	int aliveBefore = dst->alive;
	int mulBefore = dst->mulTurns, atkBefore = dst->buffAtk, defBefore = dst->buffDef, agiBefore = dst->buffAgi;
	if (g->item == IT_ELIXIR) {
		dst->hp = min(dst->ch.stat[S_HP], dst->hp + max(1, dst->ch.stat[S_HP] / 2));
	} else if (g->item == IT_MIGHT) {
		dst->mulTurns = max(dst->mulTurns, 3);
	} else if (g->item == IT_DELAY) {
		if (!UnitHasPas(*dst, PAS_NOSLOW) && !UnitAilmentHeld(*dst)) dst->ct = max(0, dst->ct - 800);
	} else if (g->item == IT_RAISE || g->extra == 106 || g->extra == 116 || VaultKind(g) == 2) {
		if (SettleRaised(m_b, *dst)) {
			dst->alive = 1;
			dst->killed = 0;
			dst->hp = max(1, dst->ch.stat[S_HP] * (g->extra == 116 || VaultKind(g) == 2 ? 100 : g->extra == 106 ? 80 : 45) / 100);
			dst->dissolve = 0;
			dst->ct = max(dst->ct, g->extra == 116 || VaultKind(g) == 2 ? 400 : 200);
			if (g->extra == 116 || VaultKind(g) == 2) {
				dst->poison = dst->slow = dst->sleep = dst->stun = dst->confuse = dst->defDown = 0;
				dst->freeze = dst->burn = dst->bleed = dst->blind = dst->silence = 0;
			}
			dst->flash = 1.f;
			if (target >= 0) {
				m_dieT[target] = -1;
				m_dispHp[target] = (float)dst->hp;
				ActorPlay(m_act[target], CL_SPAWN, 0, .8f);
				Burst(v3(dst->px, dst->py + .5f, dst->pz), 22, 2.4f, .1f, 1.1f, 1.f, .92f, .55f, 2, 1, -1.2f, 0, .9f);
			}
		}
	} else if (g->extra == IX_FULL) {
		dst->hp = dst->ch.stat[S_HP];
	} else if (g->extra == IX_ATK) { dst->buffAtk += 3; if (dst->buffAtk > 6) dst->buffAtk = 6; }
	else if (g->extra == IX_DEF) { dst->buffDef += 3; if (dst->buffDef > 6) dst->buffDef = 6; }
	else if (g->extra == IX_AGI) { dst->buffAgi += 3; if (dst->buffAgi > 6) dst->buffAgi = 6; }
	else if (g->extra == IX_SLOW) {
		if (!UnitHasPas(*dst, PAS_NOSLOW) && !UnitAilmentHeld(*dst)) {
			dst->ct = max(0, dst->ct - 500);
			dst->slow = m_rng.Range(1, 3);
		}
	} else if (g->extra == IX_VENOM) {
		if (!UnitHasPas(*dst, PAS_NOPOISON) && dst->poison <= 0) dst->poison = m_rng.Range(1, 3);
	}
	else if (g->extra == IX_CURE) {
		dst->poison = 0;
		dst->hp = min(dst->ch.stat[S_HP], dst->hp + max(1, dst->ch.stat[S_HP] / 4));
	} else if (g->extra == IX_ETHER) {
		dst->mp = min(dst->ch.stat[S_MP], dst->mp + max(1, dst->ch.stat[S_MP] / 2));
	} else if (g->extra == 100) {
		dst->sleep = 0;
		dst->hp = min(dst->ch.stat[S_HP], dst->hp + max(1, dst->ch.stat[S_HP] * 15 / 100));
	} else if (g->extra == 101) {
		dst->confuse = 0;
	} else if (g->extra == 102) {
		dst->stun = 0;
	} else if (g->extra == 103) {
		dst->poison = 0;
		dst->slow = 0;
		dst->sleep = 0;
		dst->stun = 0;
		dst->confuse = 0;
		dst->defDown = 0;
		dst->freeze = 0;
		dst->burn = 0;
		dst->bleed = 0;
		dst->blind = 0;
		dst->silence = 0;
		dst->hp = min(dst->ch.stat[S_HP], dst->hp + max(1, dst->ch.stat[S_HP] / 5));
	} else if (g->extra == 104) {
		dst->mp = dst->ch.stat[S_MP];
	} else if (g->extra == 105) {
		dst->hp = min(dst->ch.stat[S_HP], dst->hp + max(1, dst->ch.stat[S_HP] * 30 / 100));
		dst->mp = min(dst->ch.stat[S_MP], dst->mp + max(1, dst->ch.stat[S_MP] * 30 / 100));
	} else if (g->extra == 107) {
		if (!UnitHasPas(*dst, PAS_NOPOISON) && dst->poison <= 0) dst->poison = 5;
	} else if (g->extra == 108) {
		if (!UnitHasPas(*dst, PAS_NOSLOW) && !UnitAilmentHeld(*dst)) {
			dst->ct = max(0, dst->ct - 700);
			dst->slow = 4;
		}
	} else if (g->extra == 109) {
		dst->poison = 0;
		dst->hp = min(dst->ch.stat[S_HP], dst->hp + max(1, dst->ch.stat[S_HP] * 35 / 100));
	} else if (g->extra == 110) {
		dst->buffDef = max(dst->buffDef, 5);
	} else if (g->extra == 111) {
		dst->buffAgi = max(dst->buffAgi, 5);
		dst->ct += 200;
	} else if (g->extra == 112) {
		dst->burn = 0;
		dst->hp = min(dst->ch.stat[S_HP], dst->hp + max(1, dst->ch.stat[S_HP] * 15 / 100));
	} else if (g->extra == 113) {
		dst->freeze = 0;
	} else if (g->extra == 114 || g->extra == 118) {
		dst->hp = dst->ch.stat[S_HP];
		dst->poison = dst->slow = dst->sleep = dst->stun = dst->confuse = dst->defDown = 0;
		dst->freeze = dst->burn = dst->bleed = dst->blind = dst->silence = 0;
		if (g->extra == 114) dst->mp = dst->ch.stat[S_MP];
		if (g->extra == 118) dst->buffDef = 6;
	} else if (g->extra == 115) {
		dst->buffAtk = 6;
		dst->buffDef = 6;
		dst->buffAgi = 6;
	} else if (g->extra == 117) {
		if (!UnitHasPas(*dst, PAS_NOPOISON) && dst->poison <= 0) dst->poison = 5;
		if (!UnitHasPas(*dst, PAS_NOSLOW) && !UnitAilmentHeld(*dst)) {
			dst->ct = max(0, dst->ct - 700);
			dst->slow = 4;
		}
	} else if (g->extra == 119) {
		dst->mp = dst->ch.stat[S_MP];
		dst->buffAgi = 6;
		dst->ct += 280;
	} else if (g->extra >= 200) {
		int vk = VaultKind(g);
		if (vk == 0 || vk == 7) {
			dst->poison = dst->slow = dst->sleep = dst->stun = dst->confuse = dst->defDown = 0;
			dst->freeze = dst->burn = dst->bleed = dst->blind = dst->silence = 0;
		}
		if (vk == 0) { dst->hp = dst->ch.stat[S_HP]; dst->mp = dst->ch.stat[S_MP]; }
		else if (vk == 1) { dst->buffAtk = 6; dst->buffDef = 6; dst->buffAgi = 6; }
		else if (vk == 3) {
			if (!UnitHasPas(*dst, PAS_NOPOISON) && dst->poison <= 0) dst->poison = 5;
			if (!UnitHasPas(*dst, PAS_NOSLOW) && !UnitAilmentHeld(*dst)) { dst->ct = max(0, dst->ct - 700); dst->slow = 4; }
		} else if (vk == 4) { dst->hp = dst->ch.stat[S_HP]; dst->buffDef = 6; }
		else if (vk == 5) { dst->buffAgi = 6; dst->ct += 280; }
		else if (vk == 6) {
			dst->hp = min(dst->ch.stat[S_HP], dst->hp + max(1, dst->ch.stat[S_HP] / 2));
			dst->mp = min(dst->ch.stat[S_MP], dst->mp + max(1, dst->ch.stat[S_MP] / 2));
		}
	}
	if (dst->hp != hpBefore || dst->alive != aliveBefore) m_bgmTick++;
	dst->flash = 1.f;
	{
		wchar_t popTxt[160];
		DWORD popCol = RGBA8(140, 230, 170);
		wchar_t btxt[96] = L"";
		if (dst->mulTurns > mulBefore) FormatBuffCallout(-2, dst->mulTurns, btxt, 96, &popCol);
		else if (dst->buffAtk > atkBefore && dst->buffDef > defBefore && dst->buffAgi > agiBefore) FormatBuffCallout(-3, dst->buffAtk, btxt, 96, &popCol);
		else if (dst->buffAtk > atkBefore) FormatBuffCallout(EF_BUFF_ATK, dst->buffAtk, btxt, 96, &popCol);
		else if (dst->buffDef > defBefore) FormatBuffCallout(EF_BUFF_DEF, dst->buffDef, btxt, 96, &popCol);
		else if (dst->buffAgi > agiBefore) FormatBuffCallout(EF_BUFF_AGI, dst->buffAgi, btxt, 96, &popCol);
		if (btxt[0]) swprintf_s(popTxt, L"%s  %s", GoodFace(good), btxt);
		else wcsncpy_s(popTxt, GoodFace(good), _TRUNCATE);
		AddPopup(v3(dst->px, dst->py + 1.f, dst->pz), popTxt, popCol, 1, MSG_FACE);
		AddLog(popTxt, popCol);
	}
	if (g->item == IT_RAISE || g->extra == 106 || g->extra == 116 || VaultKind(g) == 2) TacSfx(TS_RAISE);
	else if (g->item == IT_ELIXIR) TacSfx(TS_HEAL);
	else if (g->item == IT_MIGHT) TacSfx(TS_BUFF);
	else if (g->item == IT_DELAY || g->extra == IX_SLOW || g->extra == 108 || g->extra == 117) TacSfx(TS_SLOW);
	else if (g->extra == IX_VENOM || g->extra == 107) TacSfx(TS_POISON);
	else if (g->extra == IX_CURE || (g->extra >= 100 && g->extra <= 103) || g->extra == 109 || g->extra == 112 || g->extra == 113 || g->extra == 114 || g->extra == 118) TacSfx(TS_CLEANSE);
	else if (g->extra == IX_FULL || g->extra == IX_ETHER || g->extra == 104 || g->extra == 105 || g->extra == 119) TacSfx(TS_HEAL);
	else TacSfx(TS_BUFF);
	m_b.RebuildOcc();
	m_itemAim = -1;
	int who = m_cur;
	FinishUnitTurn(1);
	/* 道具は消費が重い代わりに、次かその次に手番が戻る（遅れ 0〜20）。 */
	if (who >= 0 && who < m_b.nUnits && m_b.u[who].alive)
		m_b.u[who].ct = 1000 - m_rng.Range(0, 20);
}

void Game::DrawBattleStatus(BOOL edit)
{
	int who = m_statWho;
	if (who < 0 || who >= m_b.nUnits) who = m_cur;
	if (who < 0 || who >= m_b.nUnits) {
		if (edit) { m_statOpen = 0; m_statEq = 0; m_statWho = -1; }
		return;
	}
	Unit& u = m_b.u[who];
	float pw = min(U(640.f), (float)m_w - U(40));
	float pathRoom = 0.f;
	if (u.team == TEAM_PLAYER) {
		wchar_t jlines[8][120];
		int jn = SplitJobPath(m_r, u.ch, pw - U(32), U(13), 6, jlines);
		pathRoom = jn * (U(13) + 4.f);
	}
	float ph = min(U(520.f) + pathRoom, (float)m_h - U(24));
	float px = ((float)m_w - pw) * .5f, py = ((float)m_h - ph) * .5f;
	if (edit) {
		m_r.HudRect(0, 0, (float)m_w, (float)m_h, RGBA8(0, 0, 0, 120));
		if (m_click && !Hit(px, py, pw, ph)) {
			m_click = FALSE;
			if (m_statEq) m_statEq = 0;
			else { m_statOpen = 0; m_statEq = 0; }
			TacSfx(TS_CANCEL);
			return;
		}
	}
	Panel(px, py, pw, ph);
	wchar_t nm[80];
	UnitTitle(u, nm, 64);
	if (!u.alive) {
		wchar_t ko[96];
		swprintf_s(ko, L"%s  %s", nm, TT(TX_RS_KO));
		wcscpy_s(nm, ko);
	}
	m_r.HudText(nm, px + U(16), py + U(22), U(18), u.alive ? RGBA8(255, 255, 255) : RGBA8(255, 170, 160), 0, 1);
	m_r.HudText(TT(TX_BT_STATUS), px + pw - U(16), py + U(22), U(16), RGBA8(255, 226, 150), 2, 1);
	auto syncCraft = [&]() {
		int cp = u.cp;
		for (int k = 0; k < CRAFT_SLOT_N; k++) {
			int b = EquippedBeadId(u.ch, k);
			u.craftEq[k] = b >= 1 ? CRAFT_BASE + b - 1 : 0;
		}
		u.cp = cp;
	};
	auto syncGear = [&]() {
		if (u.rosterIdx >= 0 && u.rosterIdx < MAX_ROSTER) {
			m_save.roster[u.rosterIdx].reserved[6] = u.ch.reserved[6];
			m_save.roster[u.rosterIdx].reserved[7] = u.ch.reserved[7];
		}
		float t = m_act[who].t;
		ActorForUnit(who);
		if (u.alive) m_act[who].t = t;
		else { ActorPlay(m_act[who], CL_DEATH, 0, 0.f); m_act[who].t = 8.f; }
	};
	if (edit && (m_statEq == 5 || m_statEq == 6)) {
		int slot = m_statEq - 5;
		m_r.HudText(TT(TX_PAS), px + pw * .5f, py + U(48), U(16), RGBA8(255, 226, 150), 1, 1);
		int ids[2048], n = 0;
		int other = EquippedPasId(u.ch, slot ^ 1);
		int cur = EquippedPasId(u.ch, slot);
		for (int i = 0; i < PasCount() && n < 2048; i++) {
			if (i + 1 == other) continue;
			if (PasSpare(u.ch, slot, i) > 0 || cur == i + 1) ids[n++] = i + 1;
		}
		const int per = 6;
		int pages = max(1, (n + per - 1) / per);
		if (m_statEqPage >= pages) m_statEqPage = pages - 1;
		if (m_statEqPage < 0) m_statEqPage = 0;
		float yy = py + U(70);
		auto syncPas = [&]() {
			for (int k = 0; k < 2; k++) u.pasEq[k] = EquippedPasId(u.ch, k);
			float t = m_act[who].t;
			ActorForUnit(who);
			if (u.alive) m_act[who].t = t;
			else { ActorPlay(m_act[who], CL_DEATH, 0, 0.f); m_act[who].t = 8.f; }
		};
		if (Btn(ID_BT_EQNONE, px + U(16), yy, pw - U(32), U(32), TT(TX_PT_NONE))) {
			EquipPasId(u.ch, slot, 0);
			syncPas();
			Persist();
			return;
		}
		yy += U(36);
		int a = m_statEqPage * per;
		int b = min(n, a + per);
		for (int s = 0; s < b - a; s++) {
			int id = ids[a + s];
			wchar_t row[160];
			swprintf_s(row, L"%s", PasName(id));
			m_btnSfx = -2;
			if (Btn(ID_BT_EQROW + s, px + U(16), yy, pw - U(32), U(32), row, TRUE, id == cur, U(13))) {
				if (!EquipPasId(u.ch, slot, id)) { TacSfx(TS_ERROR); return; }
				syncPas();
				Persist();
				TacSfx(TS_OK_EQUIP);
				return;
			}
			yy += U(36);
		}
		if (cur > 0) m_r.HudTextBox(PasDesc(cur), px + U(16), py + ph - U(96), pw - U(32), U(40), U(12), RGBA8(210, 220, 235));
		if (pages > 1) {
			wchar_t pg[32];
			swprintf_s(pg, L"%d / %d", m_statEqPage + 1, pages);
			if (Btn(ID_BT_EQPREV, px + U(16), py + ph - U(46), U(64), U(32), L"◀")) m_statEqPage = (m_statEqPage + pages - 1) % pages;
			m_r.HudText(pg, px + U(120), py + ph - U(30), U(14), RGBA8(220, 220, 230), 0, 1);
			if (Btn(ID_BT_EQNEXT, px + U(168), py + ph - U(46), U(64), U(32), L"▶")) m_statEqPage = (m_statEqPage + 1) % pages;
		}
		if (Btn(ID_BT_BACK, px + pw - U(170), py + ph - U(46), U(150), U(32), TT(TX_CR_BACK))) m_statEq = 0;
		return;
	}
	if (edit && m_statEq >= 9 && m_statEq <= 12) {
		BOOL summon = m_statEq >= 11;
		int slot = summon ? m_statEq - 11 : m_statEq - 9;
		m_r.HudText(summon ? SummonWord() : TT(TX_ACC), px + pw * .5f, py + U(48), U(16), RGBA8(255, 226, 150), 1, 1);
		int ids[2048], n = 0;
		int cur = summon ? EquippedSummonId(u.ch, slot) : EquippedAccId(u.ch, slot);
		int capN = summon ? SummonCount() : AccCount();
		for (int i = 0; i < capN && n < 2048; i++) {
			int spare = summon ? SummonSpare(u.ch, slot, i) : AccSpare(u.ch, slot, i);
			if (spare > 0 || cur == i + 1) ids[n++] = i + 1;
		}
		const int per = 6;
		int pages = max(1, (n + per - 1) / per);
		if (m_statEqPage >= pages) m_statEqPage = pages - 1;
		if (m_statEqPage < 0) m_statEqPage = 0;
		float yy = py + U(70);
		auto syncAcc = [&]() {
			for (int k = 0; k < 2; k++) u.accEq[k] = EquippedAccId(u.ch, k);
			int hpMax = max(1, UnitStat(u, S_HP));
			int mpMax = max(0, UnitStat(u, S_MP));
			if (u.hp > hpMax) u.hp = hpMax;
			if (u.mp > mpMax) u.mp = mpMax;
			m_dispHp[who] = (float)u.hp;
			if (who == m_cur && m_phase == PH_P_MOVE) { ComputeReach(m_b, who, m_reach); ComputeOverlays(); }
		};
		if (Btn(ID_BT_EQNONE, px + U(16), yy, pw - U(32), U(32), TT(TX_PT_NONE))) {
			BOOL ok = summon ? EquipSummonId(u.ch, slot, 0) : EquipAccId(u.ch, slot, 0);
			if (!ok) { TacSfx(TS_ERROR); return; }
			if (summon) LoadBattleCast();
			else syncAcc();
			Persist();
			return;
		}
		yy += U(36);
		int a = m_statEqPage * per;
		int b = min(n, a + per);
		int hov = cur;
		for (int s = 0; s < b - a; s++) {
			int id = ids[a + s];
			wchar_t row[180];
			if (summon) {
				int spare = SummonSpare(u.ch, slot, id - 1) + (id == cur ? 1 : 0);
				swprintf_s(row, L"%s  x%d  %sG", SummonName(id), max(1, spare), TacNum(SummonPrice(id - 1)));
			} else {
				wchar_t st[96];
				st[0] = 0;
				for (int stat = S_HP; stat < S_COUNT; stat++) {
					int v = AccStat(id, stat);
					if (!v) continue;
					wchar_t bit[24];
					swprintf_s(bit, L" %s%+d", TT(StatNameTx(stat)), v);
					if (wcslen(st) + wcslen(bit) < 90) wcscat_s(st, bit);
				}
				swprintf_s(row, L"%s  x%d%s", AccName(id), max(1, AccSpare(u.ch, slot, id - 1)), st);
			}
			if (Hit(px + U(16), yy, pw - U(32), U(32)) || (m_navMode && m_focusId == ID_BT_EQROW + s)) hov = id;
			m_btnSfx = -2;
			if (Btn(ID_BT_EQROW + s, px + U(16), yy, pw - U(32), U(32), row, TRUE, id == cur, U(13))) {
				BOOL ok = summon ? EquipSummonId(u.ch, slot, id) : EquipAccId(u.ch, slot, id);
				if (!ok) { TacSfx(TS_ERROR); return; }
				if (summon) LoadBattleCast();
				else syncAcc();
				Persist();
				TacSfx(TS_OK_EQUIP);
				return;
			}
			yy += U(36);
		}
		if (summon && hov > 0) {
			wchar_t est[160];
			float by = py + ph - U(96);
			if (EstimateText(u, SUMMON_BASE + hov - 1, est, 160, m_battleStage)) {
				m_r.HudText(est, px + U(16), by - U(4), FitTextPx(est, pw - U(32), U(13), 0), RGBA8(255, 214, 140), 0, 0);
			}
			m_r.HudTextBox(SummonDesc(hov), px + U(16), by, pw - U(32), U(40), U(12), RGBA8(210, 220, 235));
		}
		if (pages > 1) {
			wchar_t pg[32];
			swprintf_s(pg, L"%d / %d", m_statEqPage + 1, pages);
			if (Btn(ID_BT_EQPREV, px + U(16), py + ph - U(46), U(64), U(32), L"◀")) m_statEqPage = (m_statEqPage + pages - 1) % pages;
			m_r.HudText(pg, px + U(120), py + ph - U(30), U(14), RGBA8(220, 220, 230), 0, 1);
			if (Btn(ID_BT_EQNEXT, px + U(168), py + ph - U(46), U(64), U(32), L"▶")) m_statEqPage = (m_statEqPage + 1) % pages;
		}
		if (Btn(ID_BT_BACK, px + pw - U(170), py + ph - U(46), U(150), U(32), TT(TX_CR_BACK))) m_statEq = 0;
		return;
	}
	int beadSlot = m_statEq == 3 ? 0 : m_statEq == 4 ? 1 : m_statEq == 7 ? 2 : m_statEq == 8 ? 3 : -1;
	if (edit && (m_statEq == 1 || m_statEq == 2 || beadSlot >= 0)) {
		int gearKind = (m_statEq == 1 || m_statEq == 2) ? (m_statEq == 1 ? 0 : 1) : -1;
		const wchar_t* title = gearKind >= 0 ? TT(gearKind ? TX_GEAR_ARM : TX_GEAR_WPN) : (beadSlot == 3 ? TT(TX_OUGI) : TT(TX_BEAD));
		m_r.HudText(title, px + pw * .5f, py + U(48), U(16), RGBA8(255, 226, 150), 1, 1);
		int ids[2048], n = 0;
		if (gearKind >= 0) {
			for (int i = 0; i < m_save.gearN && n < 2048; i++) {
				const GearDef* g = GearOf(m_save.gearId[i]);
				if (!g || g->kind != gearKind || !GearCanWear(u.ch.cls, g)) continue;
				ids[n++] = i;
			}
		} else {
			int cur = EquippedBeadId(u.ch, beadSlot);
			for (int i = 0; i < CRAFT_N && n < 2048; i++) {
				if (BeadSpare(u.ch, beadSlot, i) > 0 || cur == i + 1) ids[n++] = i + 1;
			}
		}
		const int per = 6;
		int pages = max(1, (n + per - 1) / per);
		if (m_statEqPage >= pages) m_statEqPage = pages - 1;
		if (m_statEqPage < 0) m_statEqPage = 0;
		float yy = py + U(70);
		if (Btn(ID_BT_EQNONE, px + U(16), yy, pw - U(32), U(32), TT(TX_PT_NONE))) {
			if (gearKind >= 0) {
				int sl = gearKind ? 7 : 6;
				if (u.ch.reserved[sl] <= 0) return;
				if (!StashAdd(m_save, u.ch.reserved[sl])) { TacSfx(TS_ERROR); return; }
				u.ch.reserved[sl] = 0;
				syncGear();
			} else {
				EquipBeadId(u.ch, beadSlot, 0);
				syncCraft();
			}
			Persist();
			return;
		}
		yy += U(36);
		int a = m_statEqPage * per;
		int b = min(n, a + per);
		wchar_t rowTip[480];
		rowTip[0] = 0;
		float rtx = 0, rty = 0;
		BOOL rowHot = FALSE;
		for (int s = 0; s < b - a; s++) {
			int ix = a + s;
			wchar_t row[180];
			if (gearKind >= 0) swprintf_s(row, L"%s", GearName(m_save.gearId[ids[ix]]));
			else {
				const SkillDef& sd = SkillInfo(CRAFT_BASE + ids[ix] - 1);
				wchar_t cp[24];
				CraftCostText(ids[ix] - 1, cp, 24);
				swprintf_s(row, L"%s  %s  %s%s", CraftName(ids[ix] - 1), CraftShapeName(sd.area, sd.shape), cp, IsCraftSuper(CRAFT_BASE + ids[ix] - 1) ? L" ★" : L"");
			}
			if (m_mouseSeen && Hit(px + U(16), yy, pw - U(32), U(32))) {
				if (gearKind >= 0) {
					const GearDef* gg = GearOf(m_save.gearId[ids[ix]]);
					wchar_t body[360];
					body[0] = 0;
					if (gg) GearTipText(gg, body, 360, m_save.gearId[ids[ix]]);
					swprintf_s(rowTip, L"%s%s%s", row, body[0] ? L"\n" : L"", body);
				} else wcsncpy_s(rowTip, CraftDesc(ids[ix] - 1), _TRUNCATE);
				rowHot = rowTip[0] != 0;
				rtx = px + U(16); rty = yy;
			}
			m_btnSfx = -2;
			if (Btn(ID_BT_EQROW + s, px + U(16), yy, pw - U(32), U(32), row, TRUE, FALSE, U(13))) {
				if (gearKind >= 0) { GearEquip(u.ch, m_save, ids[ix]); syncGear(); }
				else if (!EquipBeadId(u.ch, beadSlot, ids[ix])) { TacSfx(TS_ERROR); return; }
				else syncCraft();
				Persist();
				TacSfx(TS_OK_EQUIP);
				return;
			}
			yy += U(36);
		}
		if (rowHot) DrawHoverNote(m_r, rtx, rty, pw - U(32), U(32), m_ui, m_w, m_h, rowTip);
		if (pages > 1) {
			wchar_t pg[32];
			swprintf_s(pg, L"%d / %d", m_statEqPage + 1, pages);
			if (Btn(ID_BT_EQPREV, px + U(16), py + ph - U(46), U(64), U(32), L"◀")) m_statEqPage = (m_statEqPage + pages - 1) % pages;
			m_r.HudText(pg, px + U(120), py + ph - U(30), U(14), RGBA8(220, 220, 230), 0, 1);
			if (Btn(ID_BT_EQNEXT, px + U(168), py + ph - U(46), U(64), U(32), L"▶")) m_statEqPage = (m_statEqPage + 1) % pages;
		}
		if (Btn(ID_BT_BACK, px + pw - U(170), py + ph - U(46), U(150), U(32), TT(TX_CR_BACK))) m_statEq = 0;
		return;
	}
	int fightPlus[S_COUNT];
	for (int s = 0; s < S_COUNT; s++) fightPlus[s] = UnitStat(u, s) - u.ch.stat[s];
	float yy = py + ph - U(276);
	float statY = py + U(44);
	if (u.team == TEAM_PLAYER) {
		float lineH = U(13) + 4.f;
		float statH = U(20) * 5.f + U(8);
		float budget = yy - U(8) - statY - statH;
		int maxLines = (int)(budget / lineH);
		if (maxLines < 0) maxLines = 0;
		if (maxLines > 6) maxLines = 6;
		if (maxLines > 0) {
			float pathH = DrawJobPath(m_r, u.ch, px + U(16), statY, pw - U(32), U(13), RGBA8(210, 220, 235), maxLines);
			if (pathH > 0) statY += pathH + U(4);
		}
	}
	if (statY + U(20) < yy - U(4))
		DrawStatLines(u.ch, px + U(16), statY, pw - U(32), fightPlus, u.hp, u.mp);
	const GearDef* wpn = GearOf(u.ch.reserved[6]);
	const GearDef* arm = GearOf(u.ch.reserved[7]);
	wchar_t gl[96];
	wchar_t slotBuf[520];
	const wchar_t* slotTip = NULL;
	float slotAx = 0, slotAy = 0, slotAw = 0;
	auto slot = [&](int id, float sx, float sy, float sw, const wchar_t* s, int eq) {
		if (m_mouseSeen && Hit(sx, sy, sw, U(32))) {
			slotBuf[0] = 0;
			if (eq == 1 && wpn) {
				wchar_t body[360];
				GearTipText(wpn, body, 360, u.ch.reserved[6]);
				swprintf_s(slotBuf, L"%s%s%s", GearName(u.ch.reserved[6]), body[0] ? L"\n" : L"", body);
			} else if (eq == 2 && arm) {
				wchar_t body[360];
				GearTipText(arm, body, 360, u.ch.reserved[7]);
				swprintf_s(slotBuf, L"%s%s%s", GearName(u.ch.reserved[7]), body[0] ? L"\n" : L"", body);
			} else if (eq == 9 || eq == 10) AccTipText(EquippedAccId(u.ch, eq == 9 ? 0 : 1), slotBuf, 520);
			else if (eq == 3 || eq == 4 || eq == 7 || eq == 8) {
				int beadSlot = eq == 3 ? 0 : eq == 4 ? 1 : eq == 7 ? 2 : 3;
				int bead = EquippedBeadId(u.ch, beadSlot);
				if (bead > 0) {
					swprintf_s(slotBuf, L"%s\n%s", CraftName(bead - 1), CraftDesc(bead - 1));
				}
			} else if (eq == 5 || eq == 6) {
				int pas = EquippedPasId(u.ch, eq == 5 ? 0 : 1);
				if (pas > 0) swprintf_s(slotBuf, L"%s\n%s", PasName(pas), PasDesc(pas));
			} else if (eq == 11 || eq == 12) {
				int sm = EquippedSummonId(u.ch, eq == 11 ? 0 : 1);
				if (sm > 0) swprintf_s(slotBuf, L"%s\n%s", SummonName(sm), SummonDesc(sm));
			}
			if (!slotBuf[0]) wcsncpy_s(slotBuf, TT(TX_PT_NONE), _TRUNCATE);
			slotTip = slotBuf;
			slotAx = sx; slotAy = sy; slotAw = sw;
		}
		if (!edit) {
			m_r.HudGlass(sx, sy, sw, U(32), RGBA8(44, 48, 72, 230), RGBA8(120, 108, 78), 1.f);
			m_r.HudText(s, sx + sw * .5f, sy + U(16), FitTextPx(s, sw - U(12), U(12), 0), RGBA8(236, 232, 220), 1, 1);
			return;
		}
		if (Btn(id, sx, sy, sw, U(32), s, TRUE, FALSE, U(12))) { m_statEq = eq; m_statEqPage = 0; }
	};
	swprintf_s(gl, L"%s: %s", TT(TX_GEAR_WPN), wpn ? GearName(u.ch.reserved[6]) : TT(TX_PT_NONE));
	slot(ID_BT_EQ0, px + U(16), yy, pw * .48f, gl, 1);
	swprintf_s(gl, L"%s: %s", TT(TX_GEAR_ARM), arm ? GearName(u.ch.reserved[7]) : TT(TX_PT_NONE));
	slot(ID_BT_EQ0 + 1, px + pw * .52f, yy, pw * .44f, gl, 2);
	yy += U(36);
	swprintf_s(gl, L"%s1: %s", TT(TX_ACC), EquippedAccName(u.ch, 0));
	slot(ID_BT_ACC0, px + U(16), yy, pw * .48f, gl, 9);
	swprintf_s(gl, L"%s2: %s", TT(TX_ACC), EquippedAccName(u.ch, 1));
	slot(ID_BT_ACC1, px + pw * .52f, yy, pw * .44f, gl, 10);
	yy += U(36);
	swprintf_s(gl, L"%s1: %s", TT(TX_CRAFT), EquippedBeadName(u.ch, 0));
	slot(ID_BT_EQ0 + 2, px + U(16), yy, pw * .48f, gl, 3);
	swprintf_s(gl, L"%s2: %s", TT(TX_CRAFT), EquippedBeadName(u.ch, 1));
	slot(ID_BT_EQ0 + 3, px + pw * .52f, yy, pw * .44f, gl, 4);
	yy += U(36);
	swprintf_s(gl, L"%s3: %s", TT(TX_CRAFT), EquippedBeadName(u.ch, 2));
	slot(ID_BT_BEAD2, px + U(16), yy, pw * .48f, gl, 7);
	swprintf_s(gl, L"%s: %s", TT(TX_OUGI), EquippedBeadName(u.ch, 3));
	slot(ID_BT_BEAD3, px + pw * .52f, yy, pw * .44f, gl, 8);
	yy += U(36);
	swprintf_s(gl, L"%s1: %s", TT(TX_PAS), EquippedPasName(u.ch, 0));
	slot(ID_BT_PAS0, px + U(16), yy, pw * .48f, gl, 5);
	swprintf_s(gl, L"%s2: %s", TT(TX_PAS), EquippedPasName(u.ch, 1));
	slot(ID_BT_PAS1, px + pw * .52f, yy, pw * .44f, gl, 6);
	yy += U(36);
	swprintf_s(gl, L"%s1: %s", SummonWord(), EquippedSummonName(u.ch, 0));
	slot(ID_BT_EQSUM0, px + U(16), yy, pw * .48f, gl, 11);
	swprintf_s(gl, L"%s2: %s", SummonWord(), EquippedSummonName(u.ch, 1));
	slot(ID_BT_EQSUM1, px + pw * .52f, yy, pw * .44f, gl, 12);
	if (slotTip && slotTip[0])
		DrawHoverNote(m_r, slotAx, slotAy, slotAw, U(32), m_ui, m_w, m_h, slotTip);
	if (edit && Btn(ID_BT_BACK, px + pw - U(170), py + ph - U(46), U(150), U(32), TT(TX_CR_BACK))) { m_statOpen = 0; m_statEq = 0; }
}

static const wchar_t* FormRuleText(int form)
{
	switch (form) {
	case FM_WING: return LangPick14(L"向いている左右の、どちらかに味方がいれば使える。", L"An ally on either side of where you face.", L"Un allié d'un côté ou de l'autre, dans le sens du regard.", L"Un alleato su uno dei due lati, nel verso in cui guardi.", L"Un aliado a un lado u otro, hacia donde miras.", L"바라보는 좌우 어느 쪽에 아군이 있으면 쓸 수 있다.", L"面朝方向的左右任一侧有同伴即可使用。", L"حليف على أحد الجانبين في اتجاه نظرك.", L"Союзник слева или справа от взгляда.", L"Ein Verbündeter auf einer Seite deiner Blickrichtung.", L"Um aliado num dos lados, para onde olhas.", L"Een bondgenoot aan een van beide zijden van je blik.", L"Sojusznik po lewej lub prawej stronie spojrzenia.", L"Baktığın yönün iki yanından birinde yoldaş varsa kullanılır.");
	case FM_CROSS: return LangPick14(L"向いている左右の、両方に味方がいると使える。", L"Allies on both sides of where you face.", L"Des alliés des deux côtés, dans le sens du regard.", L"Alleati su entrambi i lati, nel verso in cui guardi.", L"Aliados a ambos lados, hacia donde miras.", L"바라보는 좌우 양쪽에 아군이 있으면 쓸 수 있다.", L"面朝方向的左右两侧都有同伴才能使用。", L"حليفان على الجانبين في اتجاه نظرك.", L"Союзники по обе стороны взгляда.", L"Verbündete auf beiden Seiten deiner Blickrichtung.", L"Aliados nos dois lados, para onde olhas.", L"Bondgenoten aan beide zijden van je blik.", L"Sojusznicy po obu stronach spojrzenia.", L"Baktığın yönün iki yanında da yoldaş varsa kullanılır.");
	case FM_WALL: return LangPick14(L"向いている左右の、両方に味方がいると使える。", L"Allies on both sides of where you face.", L"Des alliés des deux côtés, dans le sens du regard.", L"Alleati su entrambi i lati, nel verso in cui guardi.", L"Aliados a ambos lados, hacia donde miras.", L"바라보는 좌우 양쪽에 아군이 있으면 쓸 수 있다.", L"面朝方向的左右两侧都有同伴才能使用。", L"حليفان على الجانبين في اتجاه نظرك.", L"Союзники по обе стороны взгляда.", L"Verbündete auf beiden Seiten deiner Blickrichtung.", L"Aliados nos dois lados, para onde olhas.", L"Bondgenoten aan beide zijden van je blik.", L"Sojusznicy po obu stronach spojrzenia.", L"Baktığın yönün iki yanında da yoldaş varsa kullanılır.");
	case FM_BACK: return LangPick14(L"向いている真後ろに味方がいれば使える。", L"An ally directly behind where you face.", L"Un allié juste derrière, dans le sens du regard.", L"Un alleato proprio dietro, nel verso in cui guardi.", L"Un aliado justo detrás, hacia donde miras.", L"바라보는 바로 뒤에 아군이 있으면 쓸 수 있다.", L"面朝方向的正后方有同伴即可使用。", L"حليف خلفك مباشرة في اتجاه نظرك.", L"Союзник прямо за спиной по взгляду.", L"Ein Verbündeter direkt hinter deiner Blickrichtung.", L"Um aliado logo atrás, para onde olhas.", L"Een bondgenoot recht achter je blik.", L"Sojusznik tuż za plecami, w stronę spojrzenia.", L"Baktığın yönün tam arkasında yoldaş varsa kullanılır.");
	case FM_TRI: return LangPick14(L"真後ろの左右、両方に味方がいると使える。", L"Allies on both rear diagonals.", L"Des alliés sur les deux diagonales arrière.", L"Alleati sulle due diagonali dietro.", L"Aliados en las dos diagonales traseras.", L"바로 뒤의 좌우 양쪽에 아군이 있으면 쓸 수 있다.", L"正后方的左右两侧都有同伴才能使用。", L"حليفان على قطري الخلف.", L"Союзники на обеих задних диагоналях.", L"Verbündete auf beiden hinteren Diagonalen.", L"Aliados nas duas diagonais de trás.", L"Bondgenoten op beide schuine vakken achter je.", L"Sojusznicy na obu tylnych skosach.", L"Tam arkanın iki çaprazında da yoldaş varsa kullanılır.");
	case FM_CHAIN: return LangPick14(L"真後ろに味方が2人、縦に並ぶと使える。", L"Two allies in a column directly behind you.", L"Deux alliés en colonne juste derrière.", L"Due alleati in colonna proprio dietro.", L"Dos aliados en columna justo detrás.", L"바로 뒤에 아군 2명이 세로로 서면 쓸 수 있다.", L"正后方有两名同伴排成一列才能使用。", L"حليفان في عمود خلفك مباشرة.", L"Два союзника колонной прямо за спиной.", L"Zwei Verbündete in einer Kolonne direkt hinter dir.", L"Dois aliados em coluna logo atrás.", L"Twee bondgenoten in een rij recht achter je.", L"Dwóch sojuszników w kolumnie tuż za plecami.", L"Tam arkanda iki yoldaş alt alta durursa kullanılır.");
	case FM_DIA: return LangPick14(L"前方の左右、両方に味方がいると使える。", L"Allies on both front diagonals.", L"Des alliés sur les deux diagonales avant.", L"Alleati sulle due diagonali davanti.", L"Aliados en las dos diagonales delanteras.", L"전방 좌우 양쪽에 아군이 있으면 쓸 수 있다.", L"前方左右两侧都有同伴才能使用。", L"حليفان على قطري الأمام.", L"Союзники на обеих передних диагоналях.", L"Verbündete auf beiden vorderen Diagonalen.", L"Aliados nas duas diagonais da frente.", L"Bondgenoten op beide schuine vakken voor je.", L"Sojusznicy na obu przednich skosach.", L"Ön çaprazların ikisinde de yoldaş varsa kullanılır.");
	case FM_SQUARE: return LangPick14(L"上下左右の4方向のうち、3方向に味方がいると使える。", L"Allies on three of the four sides around you.", L"Des alliés sur trois des quatre côtés.", L"Alleati su tre dei quattro lati.", L"Aliados en tres de los cuatro lados.", L"상하좌우 네 방향 중 세 방향에 아군이 있으면 쓸 수 있다.", L"上下左右四个方向中有三个方向有同伴才能使用。", L"حلفاء على ثلاثة من الجوانب الأربعة.", L"Союзники с трёх из четырёх сторон.", L"Verbündete auf drei der vier Seiten.", L"Aliados em três dos quatro lados.", L"Bondgenoten aan drie van de vier zijden.", L"Sojusznicy z trzech z czterech stron.", L"Dört yönden üçünde yoldaş varsa kullanılır.");
	case FM_ECHELON: return LangPick14(L"左右どちらかで、隣とその斜め後ろに味方がいると使える。黄と水色は別の組。", L"One side: the neighbor and the ally diagonally behind. Gold and cyan are different pairs.", L"Un côté : le voisin et l'allié en diagonale derrière. Or et cyan sont deux paires.", L"Un lato: il vicino e l'alleato in diagonale dietro. Oro e ciano sono due coppie.", L"Un lado: el vecino y el aliado en diagonal detrás. Oro y cian son dos pares.", L"좌우 한쪽에서 옆과 그 대각선 뒤에 아군이 있으면 쓸 수 있다. 노랑과 청록은 다른 조.", L"左右任一侧，旁边和斜后方都有同伴才能使用。黄与青是两组。", L"جانب واحد: المجاور ومن خلفه بقطر. الذهبي والأزرق زوجان.", L"Одна сторона: сосед и союзник по диагонали сзади. Золото и циан — разные пары.", L"Eine Seite: der Nachbar und der Verbündete schräg dahinter. Gold und Cyan sind zwei Paare.", L"Um lado: o vizinho e o aliado na diagonal atrás. Ouro e ciano são pares diferentes.", L"Eén kant: de buur en de bondgenoot schuin erachter. Goud en cyaan zijn twee paren.", L"Jedna strona: sąsiad i sojusznik po skosie z tyłu. Złoty i cyjan to dwie pary.", L"Bir yanda komşu ve onun çapraz arkasında yoldaş varsa kullanılır. Sarı ve camgöbeği ayrı çifttir.");
	case FM_CIRCLE: return LangPick14(L"周囲8マスのうち、3マス以上に味方がいると使える。", L"Allies on at least three of the eight tiles around you.", L"Des alliés sur au moins trois des huit cases autour.", L"Alleati su almeno tre delle otto caselle intorno.", L"Aliados en al menos tres de las ocho casillas de alrededor.", L"주위 8칸 중 3칸 이상에 아군이 있으면 쓸 수 있다.", L"周围8格中至少3格有同伴才能使用。", L"حلفاء في ثلاث من المربعات الثمانية حولك على الأقل.", L"Союзники хотя бы на трёх из восьми клеток вокруг.", L"Verbündete auf mindestens drei der acht Felder um dich.", L"Aliados em pelo menos três das oito casas à volta.", L"Bondgenoten op minstens drie van de acht vakken om je heen.", L"Sojusznicy na co najmniej trzech z ośmiu pól wokół.", L"Çevrendeki sekiz kareden en az üçünde yoldaş varsa kullanılır.");
	case FM_PAIR: return LangPick14(L"上下左右のどこかに味方がいれば使える。", L"An ally on any of the four sides.", L"Un allié sur l'un des quatre côtés.", L"Un alleato su uno dei quattro lati.", L"Un aliado en cualquiera de los cuatro lados.", L"상하좌우 어디에든 아군이 있으면 쓸 수 있다.", L"上下左右任一方向有同伴即可使用。", L"حليف على أي جانب من الأربعة.", L"Союзник с любой из четырёх сторон.", L"Ein Verbündeter auf einer der vier Seiten.", L"Um aliado em qualquer um dos quatro lados.", L"Een bondgenoot aan een van de vier zijden.", L"Sojusznik przy dowolnym z czterech boków.", L"Dört yönden herhangi birinde yoldaş varsa kullanılır.");
	case FM_PINCER: return LangPick14(L"狙った敵の左右、両方に味方がいると使える。", L"Allies on both sides of the foe you aim at.", L"Des alliés des deux côtés de l'ennemi visé.", L"Alleati ai due lati del nemico mirato.", L"Aliados a ambos lados del enemigo apuntado.", L"노린 적의 좌우 양쪽에 아군이 있으면 쓸 수 있다.", L"瞄准的敌人左右两侧都有同伴才能使用。", L"حليفان على جانبي العدو المستهدف.", L"Союзники с обеих сторон цели.", L"Verbündete auf beiden Seiten des anvisierten Gegners.", L"Aliados nos dois lados do inimigo mirado.", L"Bondgenoten aan beide zijden van de gekozen vijand.", L"Sojusznicy po obu stronach wskazanego wroga.", L"Nişan aldığın düşmanın iki yanında da yoldaş varsa kullanılır.");
	default: return L"";
	}
}

void Game::DrawFormGuide(int skill, int tx, int tz, float avoidX, float avoidY, float avoidW, float avoidH)
{
	if (m_cur < 0 || !IsFormSkill(skill)) return;
	const Unit& u = m_b.u[m_cur];
	int form = FormOf(skill);
	FormMark mk[12];
	int nm = FormMarks(form, mk, 12);
	int fwdHi = 1, fwdLo = -1, absolute = 1;
	for (int i = 0; i < nm; i++) {
		if (mk[i].fwd > fwdHi) fwdHi = mk[i].fwd;
		if (mk[i].fwd < fwdLo) fwdLo = mk[i].fwd;
		if (!mk[i].absolute) absolute = 0;
	}
	int nRow = fwdHi - fwdLo + 1;
	if (nRow < 3) nRow = 3;
	const float cs = U(34), gap = U(4);
	float gridW = cs * 3 + gap * 2;
	float gridH = cs * nRow + gap * (nRow - 1);
	float pw = U(340);
	float top = absolute ? U(82) : U(98);
	float ph = top + gridH + U(58);
	float px = ((float)m_w - pw) * .5f;
	float py = (float)m_h - ph - U(28);
	if (avoidW > 1.f) {
		float ax1 = avoidX + avoidW, ay1 = avoidY + avoidH;
		BOOL hit = px < ax1 && px + pw > avoidX && py < ay1 && py + ph > avoidY;
		if (hit) {
			if (avoidX > (float)m_w * .5f) px = U(16);
			else px = (float)m_w - pw - U(16);
		}
	}
	if (px < 8.f) px = 8.f;
	if (py < 8.f) py = 8.f;
	{
		float right = m_hud.col > 40.f ? m_hud.col - 8.f : (float)m_w - 8.f;
		float bot = m_hud.panelTop > 40.f ? m_hud.panelTop - 8.f : (float)m_h - 8.f;
		pw = min(pw, max(100.f, right - 8.f));
		px = FitLo(px, 8.f, max(8.f, right - pw));
		if (py + ph > bot) py = bot - ph;
		if (py < 8.f) py = 8.f;
		if (py + ph > (float)m_h - 8.f) ph = max(80.f, (float)m_h - py - 8.f);
	}
	Panel(px, py, pw, ph, .94f);
	m_r.HudText(SkillLabel(skill), px + pw * .5f, py + U(18), U(16), RGBA8(255, 226, 150), 1, 1);
	m_r.HudTextBox(FormRuleText(form), px + U(12), py + U(32), pw - U(24), U(40), U(12), RGBA8(220, 226, 236));
	if (!absolute) m_r.HudText(LangPick14(L"▲ 前", L"▲ Front", L"▲ Avant", L"▲ Avanti", L"▲ Frente", L"▲ 앞", L"▲ 前", L"▲ أمام", L"▲ Вперёд", L"▲ Vorn", L"▲ Frente", L"▲ Voor", L"▲ Przód", L"▲ Ön"), px + pw * .5f, py + U(80), U(13), RGBA8(255, 220, 140), 1, 1);
	float gx = px + (pw - gridW) * .5f;
	float gy = py + top;
	BOOL aimed = (tx != u.x || tz != u.z);
	Unit view = u;
	if (!absolute && !aimed) {
		int fx, fz;
		if (FormPickAim(m_b, m_cur, skill, fx, fz)) view.face = atan2f((float)fx, (float)fz);
	}
	for (int row = 0; row < nRow; row++) {
		for (int col = 0; col < 3; col++) {
			float cx = gx + col * (cs + gap);
			float cy = gy + row * (cs + gap);
			int side = col - 1;
			int fwd = fwdHi - row;
			int mark = -1;
			for (int i = 0; i < nm; i++) if (mk[i].side == side && mk[i].fwd == fwd) { mark = i; break; }
			BOOL self = (side == 0 && fwd == 0);
			DWORD fill = RGBA8(18, 22, 34, 180);
			DWORD frame = RGBA8(70, 74, 90);
			const wchar_t* lab = L"";
			DWORD tc = RGBA8(230, 230, 236);
			if (self) {
				fill = RGBA8(46, 96, 170, 230);
				frame = RGBA8(180, 210, 255);
				lab = LangPick14(L"自", L"You", L"Soi", L"Te", L"Tú", L"나", L"自", L"أنت", L"Вы", L"Du", L"Você", L"Jij", L"Ty", L"Sen");
			} else if (mark >= 0) {
				BOOL foe = mk[mark].foe;
				BOOL filled = FALSE;
				if (!foe && !(mk[mark].onFoe && !aimed)) {
					int ox, oz;
					FormMarkPos(view, tx, tz, mk[mark], ox, oz);
					int who = Map::In(ox, oz) ? m_b.UnitAt(ox, oz) : -1;
					filled = who >= 0 && who != m_cur && m_b.u[who].alive && m_b.u[who].team == u.team;
				}
				if (foe && aimed) {
					int who = Map::In(tx, tz) ? m_b.UnitAt(tx, tz) : -1;
					filled = who >= 0 && m_b.u[who].alive && m_b.u[who].team != u.team;
				}
				if (foe) {
					fill = filled ? RGBA8(170, 56, 52, 235) : RGBA8(90, 32, 32, 220);
					frame = RGBA8(255, 140, 130);
					lab = LangPick14(L"敵", L"Foe", L"Enn.", L"Nem.", L"Enem.", L"적", L"敌", L"عدو", L"Враг", L"Feind", L"Inim.", L"Vijand", L"Wróg", L"Düşman");
				} else if (filled) {
					fill = RGBA8(42, 140, 74, 235);
					frame = RGBA8(160, 240, 180);
					lab = LangPick14(L"味", L"Ally", L"Allié", L"All.", L"Aliado", L"아군", L"友", L"حليف", L"Союз", L"Freund", L"Aliado", L"Bondg.", L"Sojusz", L"Yoldaş");
				} else {
					fill = RGBA8(48, 40, 18, 220);
					frame = mk[mark].group == 1 ? RGBA8(90, 210, 220) : RGBA8(240, 196, 70);
					lab = L"";
				}
			}
			m_r.HudRect(cx, cy, cs, cs, fill);
			m_r.HudFrame(cx, cy, cs, cs, U(2), frame);
			if (lab[0]) m_r.HudText(lab, cx + cs * .5f, cy + cs * .5f, U(13), tc, 1, 1);
		}
	}
	BOOL any = SkillUsable(m_b, m_cur, skill);
	BOOL here = FALSE;
	if (form == FM_PINCER) here = aimed ? FormFits(m_b, m_cur, skill, tx, tz) : any;
	else if (!aimed && !absolute) here = any;
	else here = FormFits(m_b, m_cur, skill, tx, tz);
	const wchar_t* st;
	DWORD sc;
	if (u.mp < SkillMpCost(u.ch.stat[S_MP], skill)) {
		st = TT(TX_BT_NOMP); sc = RGBA8(255, 150, 140);
	} else if (here) {
		int pct = FormBoostPct(m_b, m_cur, skill, tx, tz);
		st = pct > 100
			? LangPick14(L"陣形は揃っている。味方が多いほど強い。", L"Formation ready. More allies raise the power.", L"Formation prête. Plus d'alliés, plus de puissance.", L"Formazione pronta. Più alleati, più potenza.", L"Formación lista. Más aliados, más poder.", L"진형이 갖춰졌다. 아군이 많을수록 강하다.", L"阵形已齐。同伴越多越强。", L"التشكيل جاهز. مزيد من الحلفاء يرفع القوة.", L"Строй собран. Больше союзников — выше сила.", L"Formation steht. Mehr Verbündete erhöhen die Kraft.", L"Formação pronta. Mais aliados, mais poder.", L"Formatie klaar. Meer bondgenoten verhogen de kracht.", L"Szyk gotowy. Więcej sojuszników zwiększa siłę.", L"Düzen tamam. Yoldaş arttıkça güç artar.")
			: LangPick14(L"陣形は揃っている。", L"Formation ready.", L"Formation prête.", L"Formazione pronta.", L"Formación lista.", L"진형이 갖춰졌다.", L"阵形已齐。", L"التشكيل جاهز.", L"Строй собран.", L"Formation steht.", L"Formação pronta.", L"Formatie klaar.", L"Szyk gotowy.", L"Düzen tamam.");
		sc = RGBA8(140, 230, 160);
	} else if (any && form == FM_PINCER) {
		st = LangPick14(L"別の敵なら挟める。", L"Another foe can be pinched.", L"Un autre ennemi peut être pris en tenaille.", L"Un altro nemico può essere preso.", L"Otro enemigo se puede pinzar.", L"다른 적이야 끼울 수 있다.", L"换个敌人就能夹击。", L"عدو آخر يمكن قصّه.", L"Другого врага можно зажать.", L"Ein anderer Gegner lässt sich klemmen.", L"Outro inimigo pode ser pinçado.", L"Een andere vijand kan worden geklemd.", L"Innego wroga da się ścisnąć.", L"Başka düşman kıskaca alınır.");
		sc = RGBA8(255, 214, 120);
	} else if (any && !absolute) {
		st = LangPick14(L"別のマスを狙えば使える。発動時にその向きを向く。", L"Aim another tile. It turns that way when used.", L"Visez une autre case. Ça tourne à l'activation.", L"Mira un'altra casella. Si gira all'uso.", L"Apunta otra casilla. Gira al usarse.", L"다른 칸을 노리면 쓸 수 있다. 쓸 때 그 방향을 본다.", L"瞄准其他格子即可。发动时会转向。", L"صوّب خانة أخرى. يستدير عند الاستخدام.", L"Целиться в другую клетку. Повернётся при использовании.", L"Ein anderes Feld anvisieren. Dreht sich beim Einsatz.", L"Mira outra casa. Vira ao usar.", L"Richt op een ander vak. Draait bij gebruik.", L"Wskaż inne pole. Obraca się przy użyciu.", L"Başka kareye nişan al. Kullanınca o yöne döner.");
		sc = RGBA8(255, 214, 120);
	} else {
		st = TT(TX_FORM_NEED); sc = RGBA8(255, 160, 140);
	}
	m_r.HudTextBox(st, px + U(12), py + ph - U(52), pw - U(24), U(40), U(13), sc);
}

void Game::DrawCommandMenu()
{
	if (m_statOpen) return;
	if (m_cur < 0) return;
	const Unit& u = m_b.u[m_cur];
	float w = min(U(220.f), max(72.f, (float)m_w - 16.f));
	float bh = min(U(40.f), max(18.f, (float)m_h * 0.055f));
	// 画面に固定。カメラやユニット投影には追従しない。上端固定なのでタブがページで跳ねない。
	float pinY = max(m_hud.margin + U(10), U(64.f));
	auto pinX = [&](float mw) {
		float x0 = m_hud.orderX - mw - U(12);
		if (x0 < m_hud.margin) x0 = m_hud.margin;
		if (x0 + mw > (float)m_w - U(8)) x0 = max(m_hud.margin, (float)m_w - mw - U(8));
		return x0;
	};
	float menuSee = (m_dragPan && (m_phase == PH_P_CMD || m_phase == PH_P_SKILLS || m_phase == PH_P_ITEM || m_phase == PH_P_SUMMON)) ? 0.30f : 1.f;
	float x = pinX(w), y = pinY;
	if (m_phase == PH_P_ITEM) {
		float iw = min(U(380.f), (float)m_w - U(24));
		float gap = U(6), margin = U(10);
		float descH = U(64);
		auto place = [&](int rows) {
			float ph = bh * rows + gap * max(0, rows - 1) + U(16) + descH + gap;
			y = pinY;
			x = pinX(iw);
			Panel(x - U(8), y - U(8), iw + U(16), ph, menuSee);
		};
		if (m_itemAim < 0) {
			int list[64], ln = 0;
			int nGood = GoodCount();
			if (nGood > 64) nGood = 64;
			for (int i = 0; i < nGood; i++) if (GoodHave(m_save, i) > 0) list[ln++] = i;
			const int idBudget = ID_BT_ITT0 - ID_BT_IT0;
			auto fitRows = [&](int chrome) {
				float avail = (float)m_h - margin * 2.f - U(16) - descH - gap - (bh + gap) * (float)chrome;
				int nfit = (int)((avail + gap) / (bh + gap));
				if (nfit < 1) nfit = 1;
				if (nfit > idBudget) nfit = idBudget;
				if (ln > 0 && nfit > ln) nfit = ln;
				if (ln < 1) nfit = 0;
				return nfit;
			};
			int per = fitRows(1);
			int pages = ln < 1 ? 1 : max(1, (ln + max(1, per) - 1) / max(1, per));
			if (pages > 1) {
				per = fitRows(2);
				if (per < 1) per = 1;
				pages = max(1, (ln + per - 1) / per);
			}
			if (m_itemPage >= pages) m_itemPage = pages - 1;
			if (m_itemPage < 0) m_itemPage = 0;
			int a = m_itemPage * per, b = min(ln, a + per);
			int shown = b - a;
			place(shown + 1 + (pages > 1 ? 1 : 0));
			float yy = y;
			int hovGood = -1;
			for (int k = a; k < b; k++) {
				const GoodDef* gd = GoodAt(list[k]);
				wchar_t lb[80];
				swprintf_s(lb, L"%s  x%d", GoodFace(list[k]), GoodHave(m_save, list[k]));
				BOOL hot = (m_navMode && m_focusId == ID_BT_IT0 + (k - a)) || (!m_navMode && m_mouseSeen && Hit(x, yy, iw, bh));
				if (hot) hovGood = list[k];
				BOOL useful = FALSE;
				for (int i = 0; i < m_b.nUnits && !useful; i++) if (ItemHelps(m_b, gd, u, m_b.u[i])) useful = TRUE;
				if (Btn(ID_BT_IT0 + (k - a), x, yy, iw, bh, lb, useful, hot, U(14))) {
					m_itemAim = list[k]; m_aimPage = 0;
					return;
				}
				yy += bh + gap;
			}
			if (hovGood < 0 && shown > 0) hovGood = list[a];
			m_r.HudTextBox(hovGood >= 0 ? GoodDesc(hovGood) : L"", x, yy, iw, descH, U(12), RGBA8(214, 222, 234));
			yy += descH + gap;
			if (pages > 1) {
				wchar_t pg[32];
				swprintf_s(pg, L"%d / %d", m_itemPage + 1, pages);
				if (Btn(ID_BT_SKPREV, x, yy, U(64), bh, L"◀")) m_itemPage = (m_itemPage + pages - 1) % pages;
				m_r.HudText(pg, x + iw * .5f, yy + bh * .5f, U(14), RGBA8(230, 230, 240), 1, 1);
				if (Btn(ID_BT_SKNEXT, x + iw - U(64), yy, U(64), bh, L"▶")) m_itemPage = (m_itemPage + 1) % pages;
				yy += bh + gap;
			}
			m_btnSfx = -2;
			if (Btn(ID_BT_BACK, x, yy, iw, bh, TT(TX_CR_BACK))) BattleCancel();
			return;
		}
		const GoodDef* gd = GoodAt(m_itemAim);
		int tg[64], tn = 0;
		for (int i = 0; i < m_b.nUnits && tn < 64; i++) {
				if (gd && ItemThrowOk(gd, u, m_b.u[i])) {
					tg[tn++] = i;
			}
		}
		iw = min(U(460.f), (float)m_w - U(24));
		float rowH = U(58);
		auto rowsFitTall = [&](int want, int chrome) {
			float avail = (float)m_h - margin * 2 - U(16) - descH;
			int fit = (int)((avail + gap) / (rowH + gap));
			if (fit < chrome + 1) fit = chrome + 1;
			int nfit = fit - chrome;
			if (nfit > want) nfit = want;
			if (nfit < 1) nfit = 1;
			if (nfit > 16) nfit = 16;
			return nfit;
		};
		const int aimBudget = 16;
		int per = rowsFitTall(max(1, tn), 2);
		if (per > aimBudget) per = aimBudget;
		int pages = max(1, (max(1, tn) + per - 1) / per);
		if (pages > 1) per = rowsFitTall(tn, 3);
		if (per > aimBudget) per = aimBudget;
		if (per < 1) per = 1;
		pages = tn < 1 ? 1 : max(1, (tn + per - 1) / per);
		if (m_aimPage >= pages) m_aimPage = pages - 1;
		if (m_aimPage < 0) m_aimPage = 0;
		int a = m_aimPage * per, b = min(tn, a + per);
		int shown = max(0, b - a);
		{
			float ph = rowH * (shown + 2 + (pages > 1 ? 1 : 0) + (tn < 1 ? 1 : 0)) + gap * max(0, shown) + U(16) + descH;
			y = pinY;
			x = pinX(iw);
			Panel(x - U(8), y - U(8), iw + U(16), ph, menuSee);
		}
		m_r.HudText(gd ? GoodFace(m_itemAim) : L"?", x + U(8), y + U(14), U(15), RGBA8(255, 226, 150), 0, 1);
		m_r.HudTextBox(gd ? GoodDesc(m_itemAim) : L"", x + U(8), y + U(30), iw - U(16), descH, U(12), RGBA8(214, 222, 234));
		float yy = y + U(30) + descH + gap;
		for (int k = a; k < b; k++) {
			const Unit& tgU = m_b.u[tg[k]];
			wchar_t nm[64], sub[128];
			UnitTitle(tgU, nm, 64);
			int mx = max(1, tgU.ch.stat[S_HP]);
			swprintf_s(sub, L"%s  %s%s  HP %s/%s", ClassName(tgU.ch.cls), TT(TX_MISC_LV), TacNumU64(CharTrueLv(tgU.ch)), TacNum(tgU.hp), TacNum(mx));
			BOOL help = gd && ItemHelps(m_b, gd, u, tgU);
			if (Btn(ID_BT_ITT0 + (k - a), x, yy, iw, rowH, L"", help, FALSE, U(14))) { UseConsumable(m_itemAim, tg[k]); return; }
			float ps = rowH - U(10);
			DrawPortrait(BattlePortrait(tg[k]), x + U(4), yy + U(5), ps, tgU.team == TEAM_PLAYER ? RGBA8(120, 170, 255) : RGBA8(255, 120, 100));
			DrawPortraitBuffs(tgU, x + U(4), yy + U(5), ps);
			DWORD nameC = help ? RGBA8(248, 244, 236) : RGBA8(140, 140, 150);
			DWORD subC = help ? RGBA8(196, 206, 224) : RGBA8(120, 120, 128);
			m_r.HudText(nm, x + ps + U(14), yy + U(16), U(15), nameC, 0, 1);
			m_r.HudText(sub, x + ps + U(14), yy + U(36), FitTextPx(sub, iw - ps - U(24), U(12), 0), subC, 0, 0);
			float barW = min(U(120.f), iw - ps - U(28));
			float bx = x + iw - barW - U(10);
			float by = yy + U(34);
			m_r.HudRect(bx, by, barW, U(8), RGBA8(40, 24, 24, 220));
			float frac = (float)tgU.hp / (float)mx;
			if (frac < 0.f) frac = 0.f;
			if (frac > 1.f) frac = 1.f;
			if (frac > 0.f) m_r.HudRect(bx, by, barW * frac, U(8), frac < 0.25f ? RGBA8(220, 70, 60) : RGBA8(70, 190, 90));
			yy += rowH + gap;
		}
		if (tn < 1) { m_r.HudText(TT(TX_BT_NOTARGET), x + U(8), yy, U(14), RGBA8(255, 180, 160), 0, 1); yy += bh; }
		if (pages > 1) {
			wchar_t pg[32];
			swprintf_s(pg, L"%d / %d", m_aimPage + 1, pages);
			if (Btn(ID_BT_SKPREV, x, yy, U(64), bh, L"◀")) m_aimPage = (m_aimPage + pages - 1) % pages;
			m_r.HudText(pg, x + iw * .5f, yy + bh * .5f, U(14), RGBA8(230, 230, 240), 1, 1);
			if (Btn(ID_BT_SKNEXT, x + iw - U(64), yy, U(64), bh, L"▶")) m_aimPage = (m_aimPage + 1) % pages;
			yy += bh + gap;
		}
		if (Btn(ID_BT_BACK, x, yy, iw, bh, TT(TX_CR_BACK))) { m_itemAim = -1; return; }
		return;
	}
	if (m_phase == PH_P_SUMMON) {
		float sw = min(U(520.f), (float)m_w - U(24));
		float gap = U(6);
		int rows = 3;
		float ph = bh * rows + gap * 2 + U(112);
		x = pinX(sw);
		y = pinY;
		Panel(x - U(8), y - U(8), sw + U(16), ph, .5f * menuSee);
		m_r.HudText(SummonWord(), x + sw * .5f, y + U(16), U(18), RGBA8(255, 210, 140), 1, 1);
		float yy = y + U(36);
		int hov = -1;
		for (int slot = 0; slot < 2; slot++) {
			int id = EquippedSummonId(u.ch, slot);
			int sk = id > 0 ? SUMMON_BASE + id - 1 : -1;
			wchar_t row[160];
			BOOL ok = FALSE;
			if (id <= 0) wcscpy_s(row, TT(TX_PT_NONE));
			else {
				const SkillDef& sd = SkillInfo(sk);
				int hp = SummonHpCost(u, sk);
				swprintf_s(row, L"%s   MP%d  HP%d  CP%d  %s%d", SummonName(id), SkillMpCost(u.ch.stat[S_MP], sk), hp, SummonCpCost(u, sk), TT(TX_SHAPE_WIDE), sd.area);
				ok = SkillWorth(m_b, m_cur, sk);
			}
			if ((m_navMode && m_focusId == ID_BT_SUM0 + slot) || (!m_navMode && m_mouseSeen && Hit(x, yy, sw, bh))) hov = id;
			if (Btn(ID_BT_SUM0 + slot, x, yy, sw, bh, row, ok, FALSE, U(14), RGBA8(120, 64, 28, 235))) {
				m_cmdSkill = sk;
				m_phase = PH_P_SKILLTARGET;
				m_navMode = FALSE;
				ComputeOverlays();
				PickSkillCursor(sk);
				return;
			}
			yy += bh + gap;
		}
		m_btnSfx = -2;
		if (Btn(ID_BT_BACK, x, yy, sw, bh, TT(TX_CR_BACK))) { BattleCancel(); return; }
		if (hov > 0) {
			wchar_t est[160];
			int sk = SUMMON_BASE + hov - 1;
			float boxY = yy + bh + U(8);
			if (EstimateText(u, sk, est, 160, m_battleStage)) {
				m_r.HudText(est, x, boxY + U(8), FitTextPx(est, sw, U(13), 0), RGBA8(255, 214, 140), 0, 0);
				boxY += U(18);
			}
			m_r.HudTextBox(SummonDesc(hov), x, boxY, sw, U(56), U(12), RGBA8(230, 230, 236));
		}
		return;
	}
	if (m_phase == PH_P_CMD) {
		int dx = 0, dz = 0;
		BOOL canShove = FALSE;
		for (int i = 0; i < m_b.nUnits; i++) if (CanShove(m_b, m_cur, i, &dx, &dz)) canShove = TRUE;
		int doorX = 0, doorZ = 0;
		BOOL doorAdj = AdjDoor(m_b, m_cur, &doorX, &doorZ) > 0;
		BOOL fence = doorAdj && m_b.map.At(doorX, doorZ).gimm == GM_FENCE;
		BOOL canDoor = doorAdj && (fence || CanOpenDoor(u));
		BOOL canClimb = FALSE;
		int seeCliff = 0, seeRock = 0;
		{
			static const int cdx[4] = { 1, -1, 0, 0 }, cdz[4] = { 0, 0, 1, -1 };
			for (int k = 0; k < 4; k++) {
				int kind = TerraceKind(m_b, m_cur, u.x + cdx[k], u.z + cdz[k]);
				if (kind == 1) seeCliff = 1;
				if (kind == 2) seeRock = 1;
			}
			canClimb = (seeCliff || seeRock) ? TRUE : FALSE;
		}
		int haveItem = ConsumableCount(m_save);
		BOOL stuckMove = FALSE;
		if (!m_moved) {
			stuckMove = TRUE;
			for (int mz = 0; mz < MAPN && stuckMove; mz++) for (int mx = 0; mx < MAPN && stuckMove; mx++) {
				if (mx == u.x && mz == u.z) continue;
				for (int L = 0; L < LAY_N; L++) if (ReachCanStopLayer(m_reach, mx, mz, L)) stuckMove = FALSE;
			}
		}
		int n = 4 + (m_moved ? 1 : 0) + (stuckMove ? 1 : 0) + (canShove ? 1 : 0) + (canDoor ? 1 : 0) + (canClimb ? 1 : 0) + (haveItem > 0 ? 1 : 0);
		float cw = min(U(320.f), max(80.f, (float)m_w - 16.f));
		float gapc = U(6);
		float extra = min(U(108.f), (float)m_h * 0.16f);
		float edge = 6.f;
		float avail = (float)m_h - edge * 2.f;
		float need = bh * n + gapc * max(0, n - 1) + extra;
		if (need > avail && n > 0) {
			extra = max(16.f, min(extra, avail * 0.14f));
			bh = (avail - extra - gapc * max(0, n - 1)) / n;
			if (bh < 8.f) bh = 8.f;
			need = bh * n + gapc * max(0, n - 1) + extra;
			if (need > avail) {
				float scale = avail / need;
				bh *= scale;
				extra *= scale;
				gapc *= scale;
				need = avail;
			}
		}
		y = pinY;
		x = pinX(cw);
		Panel(x - U(8), y - U(8), cw + U(16), bh * n + gapc * max(0, n - 1) + extra, .55f * menuSee);
		BOOL hasSkill = FALSE, skillLive = FALSE;
		for (int s = 0; s < SKL_COUNT; s++) {
			if (IsFormSkill(s)) {
				if (UnitHasSkill(u, s)) hasSkill = TRUE;
				if (SkillWorth(m_b, m_cur, s)) skillLive = TRUE;
				continue;
			}
			if (!UnitHasSkill(u, s) || SkillInfo(s).kind == SK_PASSIVE) continue;
			hasSkill = TRUE;
			if (SkillWorth(m_b, m_cur, s)) skillLive = TRUE;
		}
		BOOL hasCraft = FALSE;
		for (int i = 0; i < CRAFT_SLOT_N; i++) if (u.craftEq[i] >= CRAFT_BASE) {
			hasCraft = TRUE;
			if (SkillWorth(m_b, m_cur, u.craftEq[i])) skillLive = TRUE;
		}
		BOOL sumLive = FALSE;
		for (int slot = 0; slot < 2 && !sumLive; slot++) {
			int id = EquippedSummonId(u.ch, slot);
			if (id > 0 && SkillWorth(m_b, m_cur, SUMMON_BASE + id - 1)) sumLive = TRUE;
		}
		BOOL itemLive = FALSE;
		if (haveItem > 0) {
			for (int g = 0; g < GoodCount() && !itemLive; g++) if (GoodHave(m_save, g) > 0) {
				const GoodDef* gd = GoodAt(g);
				for (int i = 0; i < m_b.nUnits && !itemLive; i++) if (ItemHelps(m_b, gd, u, m_b.u[i])) itemLive = TRUE;
			}
		}
		BOOL canAtk = HasAttackTarget(m_cur);
		BOOL chest = FALSE;
		{
			int rmax = UnitRangeMax(u);
			for (int dz = -rmax; dz <= rmax && !chest; dz++) for (int dx = -rmax; dx <= rmax; dx++)
				if (ChestInRange(m_cur, u.x + dx, u.z + dz)) chest = TRUE;
		}
		if (chest) canAtk = TRUE;
		const wchar_t* atkLb = chest
			? LangPick14(L"攻撃/宝箱回収", L"Attack/Chest", L"Attaque/Coffre", L"Attacco/Forziere", L"Ataque/Cofre", L"공격/보물회수", L"攻击/宝箱回收", L"هجوم/صندوق", L"Атака/Сундук", L"Angriff/Truhe", L"Ataque/Baú", L"Aanval/Kist", L"Atak/Skrzynia", L"Saldırı/Sandık")
			: TT(TX_BT_ATTACK);
		float yy = y;
		if (stuckMove) {
			m_btnSfx = -2;
			Btn(ID_BT_NOMOVE, x, yy, cw, bh, TT(TX_BT_MOVE), FALSE);
			yy += bh + U(6);
		}
		int desc = -1;
		const wchar_t* descW = NULL;
		BOOL hasSum = EquippedSummonId(u.ch, 0) > 0 || EquippedSummonId(u.ch, 1) > 0;
		auto mark = [&](int id, float by, int tx) {
			if ((m_navMode && m_focusId == id) || (!m_navMode && m_mouseSeen && Hit(x, by, cw, bh))) desc = tx;
		};
		{
			BOOL atkHov = (m_navMode && m_focusId == ID_BT_ATTACK) || (!m_navMode && m_mouseSeen && Hit(x, yy, cw, bh));
			if (atkHov && chest)
				descW = LangPick14(
					L"射程内の敵を攻撃するか、宝箱を回収します。",
					L"Attack an enemy in range, or take a chest.",
					L"Attaque un ennemi à portée, ou prend un coffre.",
					L"Attacca un nemico nel raggio, o prendi un forziere.",
					L"Ataca a un enemigo a alcance, o recoge un cofre.",
					L"사거리 안의 적을 공격하거나 보물상자를 회수합니다.",
					L"攻击射程内的敌人，或回收宝箱。",
					L"هاجم عدوًا ضمن المدى، أو خذ الصندوق.",
					L"Атака по врагу в зоне, или забрать сундук.",
					L"Greif einen Feind in Reichweite an, oder nimm eine Truhe.",
					L"Ataque um inimigo no alcance, ou recolha um baú.",
					L"Val een vijand binnen bereik aan, of neem een kist.",
					L"Atakuj wroga w zasięgu albo zbierz skrzynię.",
					L"Menzildeki düşmana saldır, ya da sandığı topla.");
			else if (atkHov) desc = TX_BTD_ATTACK;
		}
		if (Btn(ID_BT_ATTACK, x, yy, cw, bh, atkLb, canAtk)) {
			m_phase = PH_P_TARGET; m_target = -1; ComputeOverlays(); m_navMode = FALSE;
			m_cursorValid = FALSE;
			for (int i = 0; i < m_b.nUnits; i++) if (CanTarget(m_cur, i, -1)) { m_cx = m_b.u[i].x; m_cz = m_b.u[i].z; m_cursorValid = TRUE; break; }
			if (!m_cursorValid) {
				int rmin = UnitRangeMin(u), rmax = UnitRangeMax(u);
				for (int dz = -rmax; dz <= rmax && !m_cursorValid; dz++) for (int dx = -rmax; dx <= rmax; dx++) {
					int tx = u.x + dx, tz = u.z + dz;
					if (!ChestInRange(m_cur, tx, tz)) continue;
					m_cx = tx; m_cz = tz; m_cursorValid = TRUE; break;
				}
			}
		}
		yy += bh + U(6);
		mark(ID_BT_SKILL, yy, TX_BTD_SKILL);
		if (Btn(ID_BT_SKILL, x, yy, cw, bh, TT(TX_BT_SKILL), skillLive)) {
			int ri = u.rosterIdx;
			if (ri >= 0 && ri < MAX_ROSTER) { m_skillTab = m_skMemoTab[ri]; m_skillPage = m_skMemoPage[ri]; }
			if (hasCraft && !hasSkill) m_skillTab = 2;
			else if (m_skillTab == 2 && !hasCraft) m_skillTab = 0;
			if (m_skillTab < 0 || m_skillTab > 3) m_skillTab = 0;
			m_phase = PH_P_SKILLS; m_navMode = TRUE; m_focusId = ID_BT_SKTAB + m_skillTab;
		}
		yy += bh + U(6);
		if ((m_navMode && m_focusId == ID_BT_SUMMON) || (!m_navMode && m_mouseSeen && Hit(x, yy, cw, bh)))
			descW = hasSum
				? LangPick14(L"装備した召喚獣を広い範囲に放つ。MPとHPを使う。", L"Loose an equipped summon over a wide area. It spends MP and HP.", L"Lance une invocation équipée sur une large zone. Coûte des PM et des PV.", L"Scatena un'evocazione equipaggiata su un'area ampia. Costa PM e PV.", L"Suelta una invocación equipada en un área amplia. Gasta PM y PV.", L"장착한 소환수를 넓은 범위에 낸다. MP와 HP를 쓴다.", L"放出装备的召唤兽，范围很广。消耗MP和HP。", L"أطلق مستدعى مجهزا على مدى واسع. يستهلك MP وHP.", L"Выпустить надетого призванного по широкой области. Тратит MP и HP.", L"Einen ausgerüsteten Beschworenen über ein weites Feld loslassen. Kostet MP und HP.", L"Solta um invocado equipado numa área larga. Gasta MP e HP.", L"Laat een uitgeruste oproeping over een breed gebied los. Kost MP en HP.", L"Wypuść wyposażone przyzwanie na szeroki obszar. Kosztuje MP i HP.", L"Kuşanılmış çağrıyı geniş alana sal. MP ve HP harcar.")
				: LangPick14(L"店で買い、編成か戦闘中のステータスの召喚枠に付けると使えます。", L"Buy one in the shop, then set it in the summon slots on the party screen or in battle status.", L"Achetez-en une, puis placez-la dans les cases d'invocation de la formation ou du statut en combat.", L"Comprane una, poi mettila negli slot evocazione della formazione o dello stato in battaglia.", L"Cómprala en la tienda y ponla en las ranuras de invocación de la formación o del estado en combate.", L"상점에서 사서 편성이나 전투 중 스테이터스의 소환 칸에 장착하면 쓸 수 있다.", L"在商店购买后，装到编成或战斗中状态的召唤栏即可使用。", L"اشترها من المتجر ثم ضعها في خانات الاستدعاء في التشكيل أو في حالة القتال.", L"Купите в лавке и поставьте в слоты призыва в отряде или в статусе боя.", L"Im Laden kaufen und in die Beschwörungsplätze der Aufstellung oder des Kampfstatus legen.", L"Compre na loja e ponha nas vagas de invocação da formação ou do estado em batalha.", L"Koop er een en zet die in de oproepvakken van de formatie of de gevechtsstatus.", L"Kup w sklepie i włóż w pola przyzwania w składzie albo w statusie walki.", L"Dükkandan alıp kadro veya savaş durumundaki çağırma yuvalarına takınca kullanılır.");
		if (Btn(ID_BT_SUMMON, x, yy, cw, bh, SummonWord(), hasSum && sumLive, FALSE, U(15), RGBA8(120, 64, 28, 235))) {
			m_phase = PH_P_SUMMON; m_navMode = TRUE; m_focusId = ID_BT_SUM0;
			return;
		}
		yy += bh + U(6);
		{
			const BOOL canGuard = !m_moved;
			mark(ID_BT_WAIT, yy, canGuard ? TX_BTD_WAIT : TX_BTD_NOGUARD);
			// 防御は構えた盾の音だけ。決定音と重ねない。
			if (canGuard) m_btnSfx = TS_BLOCK;
			if (Btn(ID_BT_WAIT, x, yy, cw, bh, canGuard ? TT(TX_BT_GUARD) : TT(TX_BT_WAIT))) {
				if (canGuard && m_cur >= 0 && m_cur < m_b.nUnits) {
					Unit& gu = m_b.u[m_cur];
					if (gu.buffDef < 1) gu.buffDef = 1;
					AddPopup(v3(gu.px, gu.py + 1.f, gu.pz), TT(TX_BT_GUARD), RGBA8(180, 210, 255), 1, MSG_FACE);
					{ wchar_t nm[40], lg[80]; UnitTitle(gu, nm, 40); swprintf_s(lg, L"%s  %s", nm, TT(TX_BT_GUARD)); AddLog(lg, RGBA8(180, 210, 255)); }
				}
				FinishUnitTurn(0);
				return;
			}
		}
		yy += bh + U(6);
		{
			int have = ConsumableCount(m_save);
			wchar_t lb[64];
			swprintf_s(lb, L"%s %d", TT(TX_BT_ITEM), have);
			if (have > 0) mark(ID_BT_ITEM, yy, TX_BTD_ITEM);
			if (have > 0 && Btn(ID_BT_ITEM, x, yy, cw, bh, lb, itemLive)) {
				m_phase = PH_P_ITEM; m_itemAim = -1; m_itemPage = 0; m_navMode = TRUE; m_focusId = ID_BT_IT0;
				return;
			}
			if (have > 0) yy += bh + U(6);
		}
		if (canShove) mark(ID_BT_SHOVE, yy, TX_BTD_SHOVE);
		if (canShove && Btn(ID_BT_SHOVE, x, yy, cw, bh, TT(TX_BT_SHOVE))) {
			m_phase = PH_P_SHOVE; m_navMode = FALSE;
			for (int i = 0; i < m_b.nUnits; i++) if (CanShove(m_b, m_cur, i, NULL, NULL)) { m_cx = m_b.u[i].x; m_cz = m_b.u[i].z; m_cursorValid = TRUE; break; }
			return;
		}
		if (canShove) yy += bh + U(6);
		if (canDoor) mark(ID_BT_DOOR, yy, fence ? TX_BTD_FENCE : TX_BTD_DOOR);
		if (canDoor) m_btnSfx = -2;
		if (canDoor && Btn(ID_BT_DOOR, x, yy, cw, bh, TT(fence ? TX_BT_FENCE : TX_BT_DOOR))) {
			int ox, oz;
			if (AdjDoor(m_b, m_cur, &ox, &oz) > 0) {
				BOOL brk = m_b.map.At(ox, oz).gimm == GM_FENCE;
				OpenDoor(m_b, ox, oz);
				AddPopup(CellCenter(ox, oz) + v3(0, .6f, 0), TT(brk ? TX_BT_FENCE : TX_BT_DOOR), RGBA8(220, 200, 140), 1, MSG_SLAB);
				{ wchar_t nm[40], lg[96]; UnitTitle(m_b.u[m_cur], nm, 40); swprintf_s(lg, L"%s  %s", nm, TT(brk ? TX_BT_FENCE : TX_BT_DOOR)); AddLog(lg, RGBA8(220, 200, 140)); }
				TacSfx(TS_DOOR);
				m_r.BuildTerrain(m_b.map);
				FinishUnitTurn(1);
			}
			return;
		}
		if (canDoor) yy += bh + U(6);
		if (canClimb) {
			mark(ID_BT_CLIMB, yy, TX_BTD_CLIMB);
			if ((m_navMode && m_focusId == ID_BT_CLIMB) || (!m_navMode && m_mouseSeen && Hit(x, yy, cw, bh)))
				descW = TerraceHelp(seeCliff, seeRock);
		}
		if (canClimb && Btn(ID_BT_CLIMB, x, yy, cw, bh, TerraceLabel(seeCliff, seeRock))) {
			int tx = -1, tz = -1;
			if (m_cursorValid && CanTerrace(m_b, m_cur, m_cx, m_cz)) { tx = m_cx; tz = m_cz; }
			else {
				static const int cdx[4] = { 1, -1, 0, 0 }, cdz[4] = { 0, 0, 1, -1 };
				for (int k = 0; k < 4; k++) if (CanTerrace(m_b, m_cur, u.x + cdx[k], u.z + cdz[k])) { tx = u.x + cdx[k]; tz = u.z + cdz[k]; break; }
			}
			if (tx >= 0) ApplyTerrace(tx, tz);
			return;
		}
		if (canClimb) yy += bh + U(6);
		if (m_moved) mark(ID_BT_UNDO, yy, TX_BTD_UNDO);
		if (m_moved) m_btnSfx = -2;
		if (m_moved && Btn(ID_BT_UNDO, x, yy, cw, bh, TT(TX_BT_UNDO))) BattleCancel();
		float boxTop = (m_moved ? yy + bh : yy - U(6)) + U(8);
		const wchar_t* body = descW ? descW : (desc >= 0 ? TT(desc) : NULL);
		float used = 0;
		if (body && body[0]) {
			wchar_t ls[4][180];
			float px = U(13);
			int n = WrapSpaceLines(m_r, body, cw - U(4), px, ls, 4);
			float lh = px * 1.6f + 4.f;
			float maxH = max(lh, extra - U(8));
			for (int i = 0; i < n && used + lh <= maxH + 0.5f; i++) {
				m_r.HudText(ls[i], x + U(4), boxTop + used + lh * .5f, FitTextPx(ls[i], cw - U(8), px, 0), RGBA8(230, 230, 236), 0, 0);
				used += lh;
			}
		}
		if (desc == TX_BTD_ATTACK) {
			wchar_t est[160];
			if (EstimateText(u, -1, est, 160, m_battleStage))
				m_r.HudText(est, x + U(4), boxTop + used + U(8), FitTextPx(est, cw - U(8), U(13), 0), RGBA8(255, 214, 140), 0, 0);
		}
		return;
	}
	if (m_phase == PH_P_SKILLS) {
		if (m_skillTab < 0 || m_skillTab > 3) m_skillTab = 0;
		auto keepSkill = [&]() {
			int ri = u.rosterIdx;
			if (ri < 0 || ri >= MAX_ROSTER) return;
			m_skMemoTab[ri] = m_skillTab;
			m_skMemoPage[ri] = m_skillPage;
		};
		int crafts[CRAFT_SLOT_N], nc = 0;
		if (m_skillTab == 2)
			for (int i = 0; i < CRAFT_SLOT_N; i++) if (u.craftEq[i] >= CRAFT_BASE) crafts[nc++] = i;
		static const int kSkillEl[8] = { EL_FIRE, EL_ICE, EL_THUNDER, EL_HOLY, EL_DARK, EL_WIND, EL_EARTH, EL_POISON };
		int shapeOk[6] = { 1, 0, 0, 0, 0, 0 };
		int elOk[9] = { 1, 0, 0, 0, 0, 0, 0, 0, 0 };
		auto atkShape = [](const SkillDef& sd) -> int {
			if (sd.shape == SH_LINE) return 4;
			if (sd.shape == SH_FAN) return 5;
			if (sd.area >= 6) return 3;
			if (sd.area <= 0) return 1;
			return 2;
		};
		auto tabKind = [&](const SkillDef& sd) -> BOOL {
			if (m_skillTab == 0) return sd.kind == SK_PHYS || sd.kind == SK_MAGIC;
			if (m_skillTab == 1) return sd.kind == SK_HEAL || sd.kind == SK_BUFF;
			return FALSE;
		};
		if (m_skillTab == 0 || m_skillTab == 1) {
			int shapeHave[6] = {};
			int elHave[9] = {};
			for (int s = 0; s < SKL_COUNT; s++) {
				if (IsFormSkill(s) || !UnitHasSkill(u, s) || SkillInfo(s).kind == SK_PASSIVE) continue;
				const SkillDef& sd = SkillInfo(s);
				if (!tabKind(sd)) continue;
				int sh = atkShape(sd);
				if (sh >= 1 && sh <= 5) shapeHave[sh]++;
				for (int e = 0; e < 8; e++) if (kSkillEl[e] == sd.element) elHave[e + 1]++;
			}
			if (m_skillShape < 0 || m_skillShape > 5 || (m_skillShape && !shapeHave[m_skillShape])) {
				m_skillShape = 0;
				m_skillPage = 0;
			}
			int curEl = 0;
			for (int e = 0; e < 8; e++) if (kSkillEl[e] == m_skillEl) curEl = e + 1;
			if (m_skillEl && !elHave[curEl]) {
				m_skillEl = 0;
				curEl = 0;
				m_skillPage = 0;
			}
			if (m_skillShape && m_skillEl) {
				int both = 0;
				for (int s = 0; s < SKL_COUNT; s++) {
					if (IsFormSkill(s) || !UnitHasSkill(u, s) || SkillInfo(s).kind == SK_PASSIVE) continue;
					const SkillDef& sd = SkillInfo(s);
					if (!tabKind(sd)) continue;
					if (atkShape(sd) == m_skillShape && sd.element == m_skillEl) both++;
				}
				if (!both) { m_skillEl = 0; m_skillPage = 0; }
			}
			for (int s = 0; s < SKL_COUNT; s++) {
				if (IsFormSkill(s) || !UnitHasSkill(u, s) || SkillInfo(s).kind == SK_PASSIVE) continue;
				const SkillDef& sd = SkillInfo(s);
				if (!tabKind(sd)) continue;
				int sh = atkShape(sd);
				if ((!m_skillEl || sd.element == m_skillEl) && sh >= 1 && sh <= 5) shapeOk[sh] = 1;
				if (!m_skillShape || sh == m_skillShape) {
					for (int e = 0; e < 8; e++) if (kSkillEl[e] == sd.element) elOk[e + 1] = 1;
				}
			}
			if (m_focusId >= ID_BT_SHAPE1 && m_focusId <= ID_BT_SHAPE0 + 5 && !shapeOk[m_focusId - ID_BT_SHAPE0]) m_focusId = ID_BT_SHAPE0;
			if (m_focusId > ID_BT_EL0 && m_focusId <= ID_BT_EL0 + 8 && !elOk[m_focusId - ID_BT_EL0]) m_focusId = ID_BT_EL0;
		}
		int list[SKL_COUNT];
		int n = 0;
		if (m_skillTab == 3) {
			for (int s = SKL_FORM0; s < SKL_FORMN; s++) list[n++] = s;
		} else if (m_skillTab != 2) {
			for (int s = 0; s < SKL_COUNT; s++) {
				if (IsFormSkill(s) || !UnitHasSkill(u, s)) continue;
				const SkillDef& sd = SkillInfo(s);
				if (sd.kind == SK_PASSIVE) continue;
				if (m_skillTab == 0 && sd.kind != SK_PHYS && sd.kind != SK_MAGIC) continue;
				if (m_skillTab == 1 && sd.kind != SK_HEAL && sd.kind != SK_BUFF) continue;
				if ((m_skillTab == 0 || m_skillTab == 1) && m_skillShape && atkShape(sd) != m_skillShape) continue;
				if ((m_skillTab == 0 || m_skillTab == 1) && m_skillEl > 0 && sd.element != m_skillEl) continue;
				int dup = -1;
				for (int i = 0; i < n; i++) if (SkillSameMenu(list[i], s)) { dup = i; break; }
				if (dup >= 0) {
					if (sd.power > SkillInfo(list[dup]).power) list[dup] = s;
					continue;
				}
				list[n++] = s;
			}
		}
		float gap = U(4);
		float tabH = max(U(26.f), min(U(32.f), bh));
		float subH = U(22);
		int subN = (m_skillTab == 0 || m_skillTab == 1) ? 2 : 0;
		float extra = subN * (subH + gap);
		float sw = min(U(460.f), max(U(220.f), (float)m_w - U(24)));
		// 範囲行・属性見出し・説明枠。同じ高さに描くと重なるので、この分をパネルに取る。
		float descBlock = U(16) + U(16) + U(18) + U(44) + U(14);
		float chrome = tabH + gap + extra + (bh + gap) * 2.f + descBlock + U(24);
		int per = 8;
		int fit = (int)(((float)m_h - chrome) / (bh + gap));
		if (fit < 3) { bh = max(U(22.f), ((float)m_h - chrome) / 5.f - gap); fit = 3; }
		if (fit < per) per = max(3, fit);
		int pages = max(1, (n + per - 1) / per);
		if (m_skillPage < 0) m_skillPage = 0;
		if (m_skillPage >= pages) m_skillPage = pages - 1;
		int a = m_skillPage * per, b = min(n, a + per);
		int shown = b - a;
		float rows = (float)(shown + nc + 1 + (pages > 1 ? 1 : 0));
		float ph = tabH + gap + extra + (bh + gap) * rows + descBlock;
		x = pinX(sw);
		y = pinY;
		if (y < U(8)) y = U(8);
		Panel(x - U(8), y - U(8), sw + U(16), ph, .48f * menuSee);
		float tw = (sw - gap * 3.f) / 4.f;
		const int tabTx[4] = { TX_SK_TAB_ATK, TX_SK_TAB_HEAL, TX_SK_TAB_CRAFT, TX_SK_TAB_FORM };
		for (int t = 0; t < 4; t++) {
			DWORD col = (m_skillTab == t) ? RGBA8(110, 78, 28, 190) : RGBA8(28, 32, 48, 120);
			if (Btn(ID_BT_SKTAB + t, x + (tw + gap) * t, y, tw, tabH, TT(tabTx[t]), TRUE, m_skillTab == t, U(13), col)) {
				m_skillTab = t;
				m_skillPage = 0;
				keepSkill();
				return;
			}
		}
		float yy = y + tabH + gap;
		if (m_skillTab == 0 || m_skillTab == 1) {
			const wchar_t* shapeL[6] = {
				LangPick14(L"全", L"All", L"Tous", L"Tutti", L"Todo", L"전체", L"全部", L"الكل", L"Все", L"Alle", L"Tudo", L"Alles", L"Wszystko", L"Tümü"),
				TT(TX_SHAPE_ONE), TT(TX_MISC_AREA), TT(TX_SHAPE_WIDE), TT(TX_SHAPE_LINE), TT(TX_SHAPE_FAN)
			};
			float bw6 = (sw - gap * 5.f) / 6.f;
			for (int t = 0; t < 6; t++) {
				if (Btn(ID_BT_SHAPE0 + t, x + (bw6 + gap) * t, yy, bw6, subH, shapeL[t], t == 0 || shapeOk[t], m_skillShape == t, U(11))) {
					m_skillShape = t;
					m_skillPage = 0;
					return;
				}
			}
			yy += subH + gap;
			const wchar_t* elL[9] = {
				shapeL[0],
				LangPick14(L"火", L"Fi", L"Fe", L"Fu", L"Fu", L"화", L"火", L"ن", L"Ог", L"Fe", L"Fo", L"Vu", L"Og", L"At"),
				LangPick14(L"氷", L"Ic", L"Gl", L"Gh", L"Hi", L"빙", L"冰", L"ج", L"Лд", L"Ei", L"Ge", L"IJs", L"Ló", L"Bu"),
				LangPick14(L"雷", L"Th", L"To", L"Tu", L"Tr", L"뢰", L"雷", L"ر", L"Гр", L"Do", L"Tr", L"Do", L"Gr", L"Yı"),
				LangPick14(L"聖", L"Ho", L"Sa", L"Sa", L"Sa", L"성", L"圣", L"م", L"Св", L"He", L"Sa", L"He", L"Św", L"Ku"),
				LangPick14(L"闇", L"Da", L"Té", L"Os", L"Os", L"암", L"暗", L"ظ", L"Ть", L"Du", L"Tr", L"Do", L"Mr", L"Ka"),
				LangPick14(L"風", L"Wi", L"Ve", L"Ve", L"Vi", L"풍", L"风", L"ر", L"Ве", L"Wi", L"Ve", L"Wi", L"Wi", L"Rü"),
				LangPick14(L"地", L"Ea", L"Te", L"Te", L"Ti", L"지", L"地", L"أ", L"Зе", L"Er", L"Te", L"Aa", L"Zi", L"To"),
				LangPick14(L"毒", L"Po", L"Po", L"Ve", L"Ve", L"독", L"毒", L"س", L"Яд", L"Gi", L"Ve", L"Gi", L"Tr", L"Ze")
			};
			float bw9 = (sw - gap * 8.f) / 9.f;
			for (int t = 0; t < 9; t++) {
				int on = t == 0 ? m_skillEl == 0 : m_skillEl == kSkillEl[t - 1];
				if (Btn(ID_BT_EL0 + t, x + (bw9 + gap) * t, yy, bw9, subH, elL[t], t == 0 || elOk[t], on, U(11))) {
					m_skillEl = t == 0 ? 0 : kSkillEl[t - 1];
					m_skillPage = 0;
					return;
				}
			}
			yy += subH + gap;
		}
		int hov = -1;
		int hovCraft = -1;
		for (int k = 0; k < nc; k++) {
			int slot = crafts[k];
			int s = u.craftEq[slot];
			const SkillDef& sd = SkillInfo(s);
			BOOL ougi = IsCraftSuper(s);
			wchar_t l[96];
			wchar_t cp[24];
			CraftCostText(s - CRAFT_BASE, cp, 24);
			swprintf_s(l, L"%s  %s  %s%s", CraftName(s), CraftShapeName(sd.area, sd.shape), cp, ougi ? L" ★" : L"");
			BOOL ok = SkillWorth(m_b, m_cur, s);
			if ((m_navMode && m_focusId == ID_BT_CRAFT0 + slot) || (!m_navMode && Hit(x, yy, sw, bh))) hovCraft = s;
			DWORD col = ougi ? RGBA8(130, 90, 24, 240) : (sd.kind == SK_HEAL || sd.kind == SK_BUFF ? RGBA8(40, 100, 70, 240) : RGBA8(92, 68, 28, 235));
			if (Btn(ID_BT_CRAFT0 + slot, x, yy, sw, bh, l, ok, FALSE, U(15), col)) {
				m_cmdSkill = s;
				m_phase = PH_P_SKILLTARGET;
				m_navMode = FALSE;
				ComputeOverlays();
				PickSkillCursor(s);
				return;
			}
			yy += bh + U(4);
		}
		for (int k = a; k < b; k++) {
			int s = list[k];
			const SkillDef& sd = SkillInfo(s);
			wchar_t l[96];
			int mpc = SkillMpCost(m_b.u[m_cur].ch.stat[S_MP], s);
			if (sd.shape == SH_LINE || sd.shape == SH_FAN) swprintf_s(l, L"%s  MP%d  %s%d", SkillLabel(s), mpc, CraftShapeName(sd.area, sd.shape), sd.area);
			else if (sd.area > 0) swprintf_s(l, L"%s  MP%d  %s%d", SkillLabel(s), mpc, TT(TX_MISC_AREA), sd.area);
			else swprintf_s(l, L"%s   MP %d", SkillLabel(s), mpc);
			BOOL ok = SkillWorth(m_b, m_cur, s);
			int bid = IsFormSkill(s) ? ID_BT_FORM0 + (s - SKL_FORM0) : ID_BT_SK0 + s;
			if ((m_navMode && m_focusId == bid) || (!m_navMode && Hit(x, yy, sw, bh))) hov = s;
			DWORD scol = IsFormSkill(s) ? RGBA8(36, 72, 118, 235) : (sd.kind == SK_MAGIC ? RGBA8(70, 50, 120, 240) : (sd.kind == SK_HEAL ? RGBA8(40, 100, 70, 240) : 0));
			if (Btn(bid, x, yy, sw, bh, l, ok, FALSE, U(15), scol)) {
				m_cmdSkill = s;
				m_phase = PH_P_SKILLTARGET;
				m_navMode = FALSE;
				if (IsFormSkill(s) && !m_cmdFaced) { m_cmdFace0 = u.face; m_cmdFaced = 1; }
				ComputeOverlays();
				PickSkillCursor(s);
				AimFormFace();
				return;
			}
			yy += bh + U(4);
		}
		if (pages > 1) {
			wchar_t pg[32];
			swprintf_s(pg, L"%d / %d", m_skillPage + 1, pages);
			if (Btn(ID_BT_SKPREV, x, yy, U(64), bh, L"◀")) m_skillPage = (m_skillPage + pages - 1) % pages;
			m_r.HudText(pg, x + sw * .5f, yy + bh * .5f, U(14), RGBA8(230, 230, 240), 1, 1);
			if (Btn(ID_BT_SKNEXT, x + sw - U(64), yy, U(64), bh, L"▶")) m_skillPage = (m_skillPage + 1) % pages;
			yy += bh + U(4);
		}
		const wchar_t* backWord = TT(TX_CR_BACK);
		m_btnSfx = -2;
		if (Btn(ID_BT_BACK, x, yy, sw, bh, backWord)) BattleCancel();
		yy += bh + U(6);
		auto footLine = [&](const wchar_t* s, DWORD col, float& ly) {
			m_r.HudText(s, x, ly + U(8), FitTextPx(s, sw, U(12), 0), col, 0, 0);
			ly += U(16);
		};
		if (hovCraft >= 0) {
			const SkillDef& sd = SkillInfo(hovCraft);
			wchar_t l[96];
			int r0 = sd.rMax < 0 ? UnitRangeMin(u) : sd.rMin;
			int r1 = sd.rMax < 0 ? UnitRangeMax(u) : sd.rMax;
			wchar_t cp[24];
			CraftCostText(hovCraft - CRAFT_BASE, cp, 24);
			swprintf_s(l, L"%s %d-%d  %s  %s", TT(TX_MISC_RANGE), r0, r1, CraftShapeName(sd.area, sd.shape), cp);
			float ly = yy + U(4);
			footLine(l, RGBA8(255, 210, 120), ly);
			{
				wchar_t est[160];
				if (EstimateText(u, hovCraft, est, 160, m_battleStage)) footLine(est, RGBA8(255, 214, 140), ly);
			}
			m_r.HudTextBox(CraftDesc(hovCraft), x, ly + U(2), sw, U(40), U(12), RGBA8(230, 230, 236));
		} else if (hov >= 0) {
			const SkillDef& sd = SkillInfo(hov);
			wchar_t l[96];
			const wchar_t* lack = u.mp < SkillMpCost(u.ch.stat[S_MP], hov) ? TT(TX_BT_NOMP) : (IsFormSkill(hov) && !SkillUsable(m_b, m_cur, hov) ? TT(TX_FORM_NEED) : L"");
			swprintf_s(l, L"%s %d-%d  %s%d  %s", TT(TX_MISC_RANGE), sd.rMax < 0 ? UnitRangeMin(u) : sd.rMin, sd.rMax < 0 ? UnitRangeMax(u) : sd.rMax, TT(TX_MISC_AREA), sd.area, lack);
			wchar_t attr[120];
			SkillAttrText(sd, attr, 120);
			float ly = yy + U(4);
			footLine(l, RGBA8(255, 226, 150), ly);
			if (attr[0]) footLine(attr, RGBA8(255, 214, 140), ly);
			{
				wchar_t est[160];
				if (EstimateText(u, hov, est, 160, m_battleStage)) footLine(est, RGBA8(186, 230, 255), ly);
			}
			m_r.HudTextBox(SkillBlurb(hov), x, ly + U(2), sw, U(40), U(12), RGBA8(230, 230, 236));
			if (IsFormSkill(hov)) DrawFormGuide(hov, u.x, u.z, x - U(8), y - U(8), sw + U(16), ph);
		}
		m_skillPreview = hov >= 0 ? hov : hovCraft;
		keepSkill();
	}
}

void Game::DrawPromoteOffer()
{
	if (m_lvqCur < 0 || m_lvqCur >= m_lvqN) return;
	const LevelUpInfo& L = m_lvq[m_lvqCur];
	if (L.unit < 0 || L.unit >= m_b.nUnits) return;
	Unit& u = m_b.u[L.unit];
	BOOL grace = m_promoAsk == 2 && u.ch.trialFrom >= 0;
	int tgt[5];
	int nt = 0;
	int stayCls = (grace && u.ch.cls >= 0) ? u.ch.cls : -1;
	EvoOption opt[4];
	int no = EvoOptions(grace ? u.ch.trialFrom : u.ch.cls, opt, 1);
	for (int k = 0; k < no && nt < 4; k++) {
		if (grace && opt[k].target == u.ch.cls) continue;
		tgt[nt++] = opt[k].target;
	}
	float wPre = min(U(760.f), (float)m_w - U(24));
	wchar_t jlines[8][120];
	int jn = SplitJobPath(m_r, u.ch, wPre - U(36), U(13), 8, jlines);
	float histH = jn > 0 ? jn * (U(13) + 4.f) + U(8) : 0.f;
	int rows = nt + (stayCls >= 0 ? 1 : 0);
	float w = min(U(760.f), (float)m_w - U(24));
	float briefPx = U(13);
	float briefLine = briefPx * 1.55f + 4.f;
	wchar_t briefs[4][4][180];
	int briefC[4];
	int briefN = 1;
	for (int k = 0; k < nt && k < 4; k++) {
		wchar_t brief[1024];
		EvoBrief(tgt[k], brief, 1024);
		briefC[k] = WrapSpaceLines(m_r, brief, w - U(56), briefPx, briefs[k], 4);
		if (briefC[k] > briefN) briefN = briefC[k];
	}
	float chrome = U(110) + histH + U(48);
	int showN = briefN;
	while (showN > 1 && rows > 0 && chrome + rows * (U(40) + showN * briefLine + U(8)) > (float)m_h - U(16))
		showN--;
	float row = U(40) + showN * briefLine + U(8);
	float h = chrome + rows * row;
	if (h > (float)m_h - U(16)) h = (float)m_h - U(16);
	float x = (m_w - w) * .5f, y = max(U(8), (m_h - h) * .5f);
	Panel(x, y, w, h, .92f);
	BOOL hidT = FALSE;
	for (int k = 0; k < nt; k++) if (TacHidClass(tgt[k])) hidT = TRUE;
	m_r.HudText(grace ? TT(TX_EV_TRIAL) : (hidT ? TT(TX_HID_TITLE) : TT(TX_EV_JOB)), x + w * .5f, y + U(28), U(26), RGBA8(255, 226, 150), 1, 1);
	wchar_t who[192];
	if (grace) swprintf_s(who, L"%s  %s  %s%s  Lv%d", u.ch.name, ClassName(u.ch.cls), TT(TX_MISC_LV), TacNumU64(CharTrueLv(u.ch)), u.ch.trialLv + 3);
	else swprintf_s(who, L"%s  %s  %s%s", u.ch.name, ClassName(u.ch.cls), TT(TX_MISC_LV), TacNumU64(CharTrueLv(u.ch)));
	m_r.HudText(who, x + w * .5f, y + U(54), FitTextPx(who, w - U(24), U(15), 0), RGBA8(230, 230, 240), 1, 0);
	m_r.HudText(TT(TX_EV_GRACE), x + w * .5f, y + U(74), U(13), RGBA8(170, 220, 170), 1, 0);
	float ty = y + U(96);
	if (jn > 0) {
		ty += DrawJobPath(m_r, u.ch, x + U(18), ty, w - U(36), U(13), RGBA8(210, 220, 235), 8) + U(6);
	}
	auto take = [&](int pick) {
		int oldHp = u.ch.stat[S_HP], oldMp = u.ch.stat[S_MP];
		if (grace) EvoRetrain(u.ch, pick);
		else EvoApply(u.ch, pick, NULL, 0);
		u.hp = min(u.ch.stat[S_HP], u.hp + max(0, u.ch.stat[S_HP] - oldHp));
		u.mp = min(u.ch.stat[S_MP], u.mp + max(0, u.ch.stat[S_MP] - oldMp));
		float t = m_act[L.unit].t;
		ActorForUnit(L.unit);
		m_act[L.unit].t = t;
		m_dispHp[L.unit] = (float)u.hp;
		InvalidatePortraits();
		m_evFlash = 1.15f;
		m_flashWhite = 1.f;
		Burst(v3(u.px, u.py + .2f, u.pz), 36, 4.f, .16f, 1.1f, 1.f, .9f, .45f, 2, 1, 2.f, 0, 1.2f);
		AddBanner(TacHidClass(pick) ? TT(TX_HID_DONE) : TT(TX_EV_DONE), ClassName(u.ch.cls), RGBA8(255, 226, 120), 1, 2.8f, MSG_DEPTH);
		TacSfx(TS_PROMOTE);
		AdvanceLevelUp();
	};
	int step = JobPathCount(u.ch);
	if (step < 1) step = max(1, ClassInfo(u.ch.cls).tier);
	static const int gtx[G_COUNT] = { TX_G_MELEE, TX_G_SWIFT, TX_G_MAGIC, TX_G_HOLY };
	for (int k = 0; k < nt; k++) {
		m_btnSfx = -2;
		const ClassDef& cd = ClassInfo(tgt[k]);
		wchar_t nth[96], lab[160];
		// 次職番号は対象の職段(tier)を正とする。JobPathCount は履歴が伸びると過大になり誤った段数を表示する。
		int nthNo = cd.tier >= 1 ? cd.tier : step + 1;
		swprintf_s(nth, TT(TX_JOB_NTH), nthNo, ClassName(tgt[k]));
		swprintf_s(lab, L"%s   %s", nth, TT(gtx[Clampi(cd.group, 0, G_COUNT - 1)]));
		if (Btn(ID_BT_PROMO0 + k, x + U(16), ty, w - U(32), U(34), lab, TRUE, FALSE, U(16))) {
			take(tgt[k]);
			return;
		}
		float ly = ty + U(38);
		int nDraw = k < 4 ? briefC[k] : 0;
		if (nDraw > showN) nDraw = showN;
		for (int i = 0; i < nDraw; i++) {
			if (ly + briefLine > ty + row - U(2)) break;
			m_r.HudText(briefs[k][i], x + U(20), ly + briefLine * .5f, FitTextPx(briefs[k][i], w - U(40), briefPx, 0), RGBA8(210, 220, 235), 0, 0);
			ly += briefLine;
		}
		ty += row;
	}
	if (stayCls >= 0) {
		m_btnSfx = -2;
		wchar_t stayLb[96];
		swprintf_s(stayLb, L"%s(%s)", TT(TX_EV_REVERT), ClassName(u.ch.cls));
		if (Btn(ID_BT_PROMO0 + 4, x + U(16), ty, w - U(32), U(34), stayLb, TRUE, FALSE, U(16))) {
			// 文言どおり今の職を確定する。trialFrom に戻すと1次職へ落ちる。
			u.ch.trialFrom = -1;
			u.ch.trialLv = 0;
			TacSfx(TS_GET);
			AdvanceLevelUp();
			return;
		}
	}
	if (Btn(ID_BT_PROMO_LATER, x + w * .5f - U(110), y + h - U(50), U(220), U(36), TT(TX_EV_LATER))) AdvanceLevelUp();
}

void Game::DrawLevelUp()
{
	if (m_promoAsk) { DrawPromoteOffer(); return; }
	if (m_lvqCur >= m_lvqN) return;
	float shown = m_lvT;
	if (m_lvqCur == 0) {
		if (m_lvT < 2.6f * TacPaceTime(m_save)) return;
		shown = m_lvT - 2.6f * TacPaceTime(m_save);
	}
	const LevelUpInfo& L = m_lvq[m_lvqCur];
	const Unit& u = m_b.u[L.unit];
	float w = min(U(460.f), (float)m_w - U(16));
	int cols = (w - U(28)) >= U(340) ? 4 : 2;
	float statH = U(cols == 4 ? 20.f : 18.f) * (float)((S_COUNT + cols - 1) / cols);
	float titlePx = U(22);
	float namePx = U(16);
	float lvPx = U(15);
	float port = U(58);
	float headH = max(port, namePx + lvPx + U(14));
	float learnLine = U(20);
	float learnH = L.nLearned > 0 ? L.nLearned * learnLine + U(4) : 0;
	float btnH = U(34);
	float pad = U(10);
	float h = pad + titlePx + U(8) + headH + U(8) + statH + learnH + U(8) + btnH + pad;
	float maxH = (float)m_h - U(12);
	if (h > maxH) h = maxH;
	float x = (m_w - w) * .5f, y = max(U(6), (m_h - h) * .5f);
	float in = Smooth01(shown / .25f);
	y += (1.f - in) * U(24);
	Panel(x, y, w, h, in);
	float cy = y + pad;
	m_r.HudText(TT(TX_BT_LEVELUP), x + w * .5f, cy + titlePx * .5f, titlePx, RGBA8(255, 230, 100), 1, 1, 1, in);
	cy += titlePx + U(6);
	DrawPortrait(BattlePortrait(L.unit), x + pad, cy, port, RGBA8(110, 170, 255));
	float tx = x + pad + port + U(10);
	float tw = w - (tx - x) - pad;
	if (tw < U(80)) tw = U(80);
	m_r.HudText(u.ch.name, tx, cy + namePx * .55f, FitTextPx(u.ch.name, tw, namePx, 1), RGBA8(255, 255, 255), 0, 1);
	wchar_t l[96];
	swprintf_s(l, L"%s %s → %s", TT(TX_MISC_LV), TacNum(L.oldLv), TacNum(L.newLv));
	m_r.HudText(l, tx, cy + namePx + U(6) + lvPx * .5f, FitTextPx(l, tw, lvPx, 1), RGBA8(140, 255, 150), 0, 1);
	cy += headH + U(6);
	float got = DrawStatLines(u.ch, x + pad, cy, w - pad * 2, L.gains, -1, -1);
	cy += got + U(4);
	float lim = y + h - pad - btnH - U(4);
	for (int k = 0; k < L.nLearned && cy + learnLine <= lim; k++) {
		swprintf_s(l, L"%s: %s", TT(TX_BT_LEARNED), SkillLabel(L.learned[k]));
		m_r.HudText(l, x + w * .5f, cy + learnLine * .5f, FitTextPx(l, w - pad * 2, U(14), 1), RGBA8(255, 226, 150), 1, 1);
		cy += learnLine;
	}
	if (Btn(ID_BT_LVOK, x + w * .5f - U(60), y + h - pad - btnH, U(120), btnH, L"OK")) AdvanceLevelUp();
}

void Game::AdvanceLevelUp()
{
	if (m_promoAsk) {
		m_promoAsk = 0;
	} else if (m_lvqCur >= 0 && m_lvqCur < m_lvqN) {
		const LevelUpInfo& L = m_lvq[m_lvqCur];
		if (L.unit >= 0 && L.unit < m_b.nUnits) {
			const CharData& c = m_b.u[L.unit].ch;
			int gate = PromoteLevel(ClassInfo(c.cls).tier);
			EvoOption opt[4];
			if (L.oldLv < gate && L.newLv >= gate && EvoOptions(c.cls, opt, 1) > 0) {
				m_promoAsk = 1;
				m_navMode = TRUE;
				m_focusId = ID_BT_PROMO0;
				return;
			}
			if (c.trialLv > 0 && c.trialFrom >= 0 && c.cls != c.trialFrom && L.newLv == c.trialLv + 3) {
				m_promoAsk = 2;
				m_navMode = TRUE;
				m_focusId = ID_BT_PROMO0;
				return;
			}
		}
	}
	m_lvqCur++;
	m_lvT = 0;
	if (m_lvqCur >= m_lvqN) {
		m_lvqN = 0;
		m_promoAsk = 0;
		FinishUnitTurn(1);
	} else {
		TacSfx(TS_LEVEL);
		if (m_lvq[m_lvqCur].nLearned > 0) TacSfx(TS_LEARN);
	}
}

static void DrawCombatScreenFx(Renderer& r, int w, int h, float t, float critT, float critMax, float fairyT, float fairyMax)
{
	if (critT > 0.f && critMax > 0.01f) {
		float u = Clampf(critT / critMax, 0.f, 1.f);
		float pulse = sinf(u * PI);
		float edge = (float)min(w, h) * (0.045f + 0.025f * pulse);
		DWORD gc = RGBA8(255, 224, 96, (int)(135.f * u));
		DWORD tc = RGBA8(255, 240, 150, 0);
		r.HudRectGrad(0, 0, (float)w, edge, gc, tc);
		r.HudRectGrad(0, (float)h - edge, (float)w, edge, tc, gc);
		// 対角の斬光フラッシュ
		float sw = (float)w * (0.35f + (1.f - u) * 0.75f);
		float sy = (float)h * 0.48f - (1.f - u) * (float)h * 0.06f;
		r.HudRectGrad(((float)w - sw) * 0.5f, sy, sw, max(2.f, (float)h * 0.012f * u), RGBA8(255, 250, 200, (int)(210.f * u)), RGBA8(255, 200, 70, (int)(80.f * u)));
	}
	if (fairyT > 0.f && fairyMax > 0.01f) {
		float u = Clampf(fairyT / fairyMax, 0.f, 1.f);
		float env = sinf(Clampf(u, 0.f, 1.f) * PI);
		float band = (float)min(w, h) * 0.11f;
		DWORD fc0 = RGBA8(255, 166, 248, (int)(155.f * env));
		DWORD fc1 = RGBA8(130, 236, 255, 0);
		r.HudRectGrad(0, 0, (float)w, band, fc0, fc1);
		r.HudRectGrad(0, (float)h - band, (float)w, band, fc1, RGBA8(150, 230, 255, (int)(155.f * env)));
		// 画面を舞う妖精の星粒
		for (int i = 0; i < 14; i++) {
			float ph = t * (0.65f + (i % 4) * 0.18f) + i * 0.73f;
			float fx = fmodf(0.11f * i + sinf(ph * 0.7f) * 0.08f + (1.f - u) * (i & 1 ? 0.14f : -0.14f) + 2.f, 1.f) * (float)w;
			float fy = fmodf(0.09f * i + (1.f - u) * 0.25f + cosf(ph) * 0.05f + 2.f, 1.f) * (float)h;
			float sz = max(4.f, (float)min(w, h) * (0.008f + 0.006f * sinf(ph * 3.f))) * env;
			DWORD sc = (i % 3 == 0) ? RGBA8(255, 186, 250, (int)(230.f * env)) : ((i % 3 == 1) ? RGBA8(160, 244, 255, (int)(230.f * env)) : RGBA8(255, 240, 150, (int)(230.f * env)));
			r.HudRect(fx - sz * 2.2f, fy - sz * 0.35f, sz * 4.4f, sz * 0.7f, sc);
			r.HudRect(fx - sz * 0.35f, fy - sz * 2.2f, sz * 0.7f, sz * 4.4f, sc);
		}
	}
}

void Game::DrawCutInUi()
{
	float cover = 0;
	switch (m_cutStage) {
	case 0: cover = Smooth01(m_cutStageT / .35f); break;
	case 1: case 2: cover = 1.f - Smooth01((m_cutStage == 1 ? m_cutStageT : 1.f) / .3f); break;
	case 3: {
		float exitAt = CutExitSpan() - 0.62f;
		if (exitAt < 0.f) exitAt = 0.f;
		cover = Smooth01((m_cutStageT - exitAt) / 0.62f);
		break;
	}
	case 4: cover = 1.f - Smooth01(m_cutStageT / .3f); break;
	}
	BOOL arena = m_cutStage >= 1 && m_cutStage <= 3;
	int fam = CutFamily(m_cutKind, m_seqSkill, m_cutPat);
	if (arena) {
		float bar = m_cutKind == 1 ? U(84) : (m_cutKind == 2 ? U(70) : U(56));
		if (fam == 3) bar = U(42);
		else if (fam == 2) bar = U(68);
		else if (fam == 4) bar = U(48);
		else if (fam == 1) bar = U(50);
		float exitAt = 0.f;
		if (m_cutStage == 3) {
			exitAt = CutExitSpan() - 0.62f;
			if (exitAt < 0.f) exitAt = 0.f;
		}
		float barIn = m_cutStage == 1 ? Smooth01(m_cutStageT / .18f) : (m_cutStage == 3 ? (1.f - Smooth01(max(0.f, m_cutStageT - exitAt - 0.38f) / 0.24f)) : 1.f);
		bar *= barIn;
		DWORD edge = m_cutKind == 2 ? RGBA8(120, 196, 255) : (m_seqSkill >= 0 ? ElemColor(SkillInfo(m_seqSkill).element) : RGBA8(255, 220, 140));
		if (fam == 3) edge = RGBA8(255, 214, 150);
		else if (fam == 4) edge = RGBA8(160, 210, 255);
		else if (fam == 1) edge = RGBA8(210, 226, 255);
		m_r.HudRect(0, 0, (float)m_w, bar, RGBA8(0, 0, 0, m_cutKind ? 230 : 200));
		m_r.HudRect(0, (float)m_h - bar, (float)m_w, bar, RGBA8(0, 0, 0, m_cutKind ? 230 : 200));
		if (m_cutKind || fam == 1 || fam == 2 || fam == 3 || fam == 4) {
			m_r.HudRect(0, bar - U(4), (float)m_w, U(4), edge);
			m_r.HudRect(0, (float)m_h - bar, (float)m_w, U(4), edge);
		}
		auto hpBox = [&](int ui, float x, int align, float y, float row) {
			if (ui < 0) return;
			const Unit& u = m_b.u[ui];
			float w = U(280);
			float bx = align ? x - w : x;
			wchar_t nm[64], sub[96], lv[32], expLine[128] = L"";
			UnitTitle(u, nm, 64);
			unsigned __int64 tlv; int showExp = 0, showNeed = 1, leftExp = 0;
			CharExpView(u.ch, tlv, showExp, showNeed, leftExp);
			swprintf_s(lv, L"%s%s", TT(TX_MISC_LV), TacNumU64(tlv));
			const wchar_t* job = UnitClassOrRaceLabel(u);
			if (!job) job = L"";
			wchar_t btag[96] = L"";
			AppendUnitBuffsText(u, btag, _countof(btag));
			if (btag[0]) swprintf_s(sub, L"%s  %s  %s", job, lv, btag);
			else swprintf_s(sub, L"%s  %s", job, lv);
			BOOL showExpRow = (u.team == TEAM_PLAYER);
			if (showExpRow)
				swprintf_s(expLine, L"%s %s/%s  %s%s", TT(TX_MISC_EXP), TacNum(showExp), TacNum(showNeed), TT(TX_EXP_LEFT), TacNum(leftExp));
			DWORD fc = u.team == TEAM_PLAYER ? RGBA8(110, 170, 255) : FoeInk(u);
			float nameFs = U(13.5f);
			float subFs = U(11);
			float bh = U(5.5f);
			float expFs = showExpRow ? U(10.5f) : 0.f;
			float ebh = showExpRow ? U(3.5f) : 0.f;
			float gap = U(1.5f);
			float need = nameFs + subFs + bh + gap * 2.f + (showExpRow ? (expFs + ebh + gap * 2.f) : 0.f);
			if (row + 0.5f < need && need > 1.f) {
				float s = row / need;
				nameFs *= s;
				subFs *= s;
				bh *= s;
				expFs *= s;
				ebh *= s;
				gap *= s;
			}
			if (bh < 1.f) bh = 1.f;
			if (showExpRow && ebh < 1.f) ebh = 1.f;
			float tx = align ? bx + w : bx;
			int al = align ? 2 : 0;
			float cy = y;
			m_r.HudText(nm, tx, cy, FitTextPx(nm, w, nameFs, 1), fc, al, 1);
			cy += nameFs + gap;
			m_r.HudText(sub, tx, cy, FitTextPx(sub, w, subFs, 0), RGBA8(255, 228, 170), al, 0);
			cy += subFs + gap;
			float frac = u.hpShow / max(1, u.ch.stat[S_HP]);
			Bar(bx, cy, w, bh, frac, HpFillCol(u, frac), HpBackCol(u));
			if (showExpRow) {
				cy += bh + gap;
				m_r.HudText(expLine, tx, cy, FitTextPx(expLine, w, expFs, 0), RGBA8(180, 232, 255), al, 0);
				cy += expFs + gap;
				float ef = (showNeed <= 0) ? 1.f : Clampf((float)showExp / (float)showNeed, 0.f, 1.f);
				Bar(bx, cy, w, ebh, ef, RGBA8(110, 210, 255), RGBA8(22, 34, 54));
			}
		};
		auto col = [&](const int* id, int n, int align) {
			if (n < 1) return;
			float top = bar + U(4);
			float bot = (float)m_h - bar - U(4);
			float avail = max(U(12.f), bot - top);
			float row = avail / (float)n;
			BOOL hasPlayer = FALSE;
			for (int i = 0; i < n; i++) if (id[i] >= 0 && id[i] < m_b.nUnits && m_b.u[id[i]].team == TEAM_PLAYER) { hasPlayer = TRUE; break; }
			float rowCap = hasPlayer ? U(54) : U(38);
			if (row > rowCap) row = rowCap;
			float y0 = top + (avail - n * row) * .5f;
			for (int i = 0; i < n; i++)
				hpBox(id[i], align ? (float)m_w - U(16) : U(16), align, y0 + i * row, row);
		};
		col(m_cutAlly, m_cutAllyN, 0);
		col(m_cutFoe, m_cutFoeN, 1);
		float skillBanY0 = -1.f, skillBanY1 = -1.f;
		if (m_seqSkill >= 0) {
			const SkillDef& sd = SkillInfo(m_seqSkill);
			DWORD ec = m_cutKind == 2 ? RGBA8(150, 214, 255) : ElemColor(sd.element);
			float hold = m_cutKind == 1 ? (IsCraftSuper(m_seqSkill) ? 3.4f : 2.2f) : (m_cutKind == 2 ? 1.8f : (m_cutKind == 3 ? 2.4f : (m_ult ? 1.6f : .8f)));
			float u = m_cutStage == 1 ? Smooth01(m_cutStageT / .25f) : 1.f;
			float out = m_cutStage == 1 ? 1.f - Smooth01((m_cutStageT - hold) / .3f) : 0.f;
			float a = u * (m_cutStage == 1 ? out : 0.f);
			if (m_cutStage == 2) a = 0;
			if (m_cutStage == 1) {
				BOOL ougi = IsCraftSuper(m_seqSkill);
				BOOL craft = m_cutKind == 1;
				BOOL form = m_cutKind == 2;
				BOOL sum = m_cutKind == 3;
				const wchar_t* title = craft ? CraftName(m_seqSkill) : SkillLabel(m_seqSkill);
				float by = m_h * (ougi || form || sum ? .32f : (craft || m_ult ? .4f : .6f));
				if (fam == 3) by = m_h * .72f;
				else if (fam == 2) by = m_h * .22f;
				else if (fam == 4) by = m_h * .48f;
				float bh2 = ougi ? U(168) : (form || sum ? U(150) : (craft ? U(132) : (m_ult ? U(120) : U(84))));
				if (fam == 3) bh2 = U(72);
				float travel = (1.f - u) * m_w;
				float slideX = (fam == 1 || fam == 3) ? -travel : travel;
				float slideY = 0.f;
				if (fam == 2) { slideX = 0.f; slideY = -travel * .28f; }
				else if (fam == 3) { slideX = 0.f; slideY = travel * .22f; }
				else if (fam == 4) { slideX = 0.f; slideY = 0.f; }
				skillBanY0 = by + slideY;
				skillBanY1 = skillBanY0 + bh2;
				m_r.HudRectGrad(-slideX, by + slideY, (float)m_w, bh2, RGBA8(0, 0, 0, (int)(210 * a)), RGBA8((ec & 255) / 3, ((ec >> 8) & 255) / 3, ((ec >> 16) & 255) / 3, (int)(230 * a)));
				float edgeH = (ougi || form || craft) ? U(7) : U(3);
				m_r.HudRect(-slideX, by + slideY, (float)m_w, edgeH, RGBA8(ec & 255, (ec >> 8) & 255, (ec >> 16) & 255, (int)(255 * a)));
				m_r.HudRect(slideX, by + slideY + bh2 - edgeH, (float)m_w, edgeH, RGBA8(255, 220, 120, (int)(255 * a)));
				if (craft || form || sum) {
					float pulse = .5f + .5f * sinf(m_time * 6.f);
					m_r.HudRect(m_w * .08f - slideX, by + slideY + U(10), U(8), bh2 - U(20), RGBA8(255, 230, 160, (int)(180 * a * pulse)));
					m_r.HudRect(m_w * .92f + slideX, by + slideY + U(10), U(8), bh2 - U(20), RGBA8(255, 230, 160, (int)(180 * a * pulse)));
				}
				float titlePx = ougi ? U(72) : (form || sum ? U(56) : (craft ? U(58) : (m_ult ? U(64) : U(44))));
				float titleCap = bh2 * 0.36f;
				if (titlePx > titleCap) titlePx = titleCap;
				m_r.HudText(title, m_w * .5f, by + slideY + bh2 * .40f, titlePx, ec, 1, 1, 1, a);
				const wchar_t* kind = ougi ? TT(TX_OUGI) : (craft ? TT(TX_CRAFT) : (form ? TT(TX_SK_TAB_FORM) : (sum ? SummonRankWord(m_sumRank) : (m_ult ? TT(TX_BT_ULT) : NULL))));
				if (kind) m_r.HudText(kind, m_w * .5f, by + slideY + U(22), form || ougi ? U(24) : U(18), form ? RGBA8(255, 220, 130) : RGBA8(255, 226, 150), 1, 1, 1, a);
				wchar_t nm[64];
				UnitTitle(m_b.u[m_cutA], nm, 64);
				m_r.HudText(nm, m_w * .5f, by + slideY + bh2 * .86f, U(15), RGBA8(255, 255, 255), 1, 0, 1, a);
				if (sd.kind == SK_BUFF) {
					wchar_t bmsg[96];
					DWORD bcol = RGBA8(150, 210, 255);
					int turns = 3;
					int pIdx = m_seqPrimary >= 0 && m_seqPrimary < m_b.nUnits ? m_seqPrimary : m_cutA;
					const Unit& pu = m_b.u[pIdx];
					if (sd.effect == EF_BUFF_ATK && pu.buffAtk > 0) turns = pu.buffAtk;
					else if (sd.effect == EF_BUFF_DEF && pu.buffDef > 0) turns = pu.buffDef;
					else if (sd.effect == EF_BUFF_AGI && pu.buffAgi > 0) turns = pu.buffAgi;
					FormatBuffCallout(sd.effect, turns, bmsg, 96, &bcol);
					float cw = max(U(320.f), m_r.TextWidth(bmsg, U(22), 1) + U(56.f));
					float ch = U(38.f);
					float cx0 = m_w * .5f - cw * .5f;
					float cy0 = by + slideY + bh2 + U(10.f);
					if (cy0 + ch > (float)m_h - bar - U(8.f)) cy0 = by + slideY - ch - U(10.f);
					m_r.HudRect(cx0, cy0, cw, ch, RGBA8(8, 16, 28, (int)(225 * a)));
					m_r.HudFrame(cx0, cy0, cw, ch, 1.5f, RGBA8(bcol & 255, (bcol >> 8) & 255, (bcol >> 16) & 255, (int)(245 * a)));
					m_r.HudText(bmsg, m_w * .5f, cy0 + ch * .52f, U(20), bcol, 1, 1, 1, a);
				}
			}
			if (m_cutStage == 2) {
				const wchar_t* title = m_cutKind == 1 ? CraftName(m_seqSkill) : SkillLabel(m_seqSkill);
				const wchar_t* kind = m_cutKind == 1 ? (IsCraftSuper(m_seqSkill) ? TT(TX_OUGI) : TT(TX_CRAFT)) : (m_cutKind == 2 ? TT(TX_SK_TAB_FORM) : (m_cutKind == 3 ? SummonRankWord(m_sumRank) : NULL));
				if (kind) m_r.HudText(kind, U(24), U(22), U(14), RGBA8(255, 220, 140), 0, 1);
				m_r.HudText(title, U(24), kind ? U(42) : U(28), U(22), ec, 0, 1);
				if (sd.kind == SK_BUFF) {
					wchar_t bmsg[96];
					DWORD bcol = RGBA8(150, 210, 255);
					int turns = 3;
					int pIdx = m_seqPrimary >= 0 && m_seqPrimary < m_b.nUnits ? m_seqPrimary : m_cutA;
					const Unit& pu = m_b.u[pIdx];
					if (sd.effect == EF_BUFF_ATK && pu.buffAtk > 0) turns = pu.buffAtk;
					else if (sd.effect == EF_BUFF_DEF && pu.buffDef > 0) turns = pu.buffDef;
					else if (sd.effect == EF_BUFF_AGI && pu.buffAgi > 0) turns = pu.buffAgi;
					FormatBuffCallout(sd.effect, turns, bmsg, 96, &bcol);
					float pulse = 0.85f + 0.15f * sinf(m_time * 9.f);
					float cw = max(U(300.f), m_r.TextWidth(bmsg, U(20), 1) + U(48.f));
					float ch = U(36.f);
					float cx0 = m_w * .5f - cw * .5f;
					float cy0 = bar + U(12.f);
					m_r.HudRect(cx0, cy0, cw, ch, RGBA8(8, 18, 32, 215));
					m_r.HudFrame(cx0, cy0, cw, ch, 1.5f, bcol);
					m_r.HudText(bmsg, m_w * .5f, cy0 + ch * .52f, U(19) * pulse, bcol, 1, 1, 1, 1.f);
				}
			}
		}
		// 頭上に名前・職業・Lv。体が画面外なら出さない。はみ出す札だけ画面内へ寄せる。
		auto cutTag = [&](int ui) {
			if (ui < 0 || ui >= m_b.nUnits) return;
			if (m_dieT[ui] >= 0.f || m_dispHp[ui] <= 0.5f) return;
			const Unit& u = m_b.u[ui];
			float hh = m_act[ui].height;
			if (hh < 0.45f) hh = 0.9f;
			if (m_act[ui].proc != 3 && hh > 1.32f) hh = 1.32f;
			V3 chest = ActorPos(ui) + v3(0, hh * 0.55f, 0);
			float cx, cy;
			if (!m_r.ProjectToScreen(chest, cx, cy)) return;
			float playT = bar + 2.f;
			float playB = (float)m_h - bar - 2.f;
			if (playB < playT + 8.f) return;
			if (cx < 0.f || cy < playT || cx > (float)m_w || cy > playB) return;
			V3 head = ActorPos(ui) + v3(0, hh + 0.18f, 0);
			float sx, sy;
			if (!m_r.ProjectToScreen(head, sx, sy)) { sx = cx; sy = cy - U(28); }
			wchar_t nm[64], sub[96], lv[32];
			UnitTitle(u, nm, 64);
			unsigned __int64 tlv = CharTrueLv(u.ch);
			swprintf_s(lv, L"%s%s", TT(TX_MISC_LV), TacNumU64(tlv));
			const wchar_t* job = UnitClassOrRaceLabel(u);
			if (!job) job = L"";
			swprintf_s(sub, L"%s  %s", job, lv);
			float labelW = min(U(360.f), max(U(120.f), (float)m_w * 0.52f));
			float half = labelW * 0.5f;
			float edge = U(8);
			float x0 = edge + half;
			float x1 = (float)m_w - edge - half;
			if (x1 < x0) x0 = x1 = (float)m_w * 0.5f;
			if (sx < x0) sx = x0;
			if (sx > x1) sx = x1;
			float line1 = U(16);
			float line2 = U(13);
			float block = line1 + line2 + U(2);
			float y0 = playT + U(2);
			float y1 = playB - block - U(2);
			if (y1 < y0) y0 = y1 = (playT + playB - block) * 0.5f;
			if (sy < y0) sy = y0;
			if (sy > y1) sy = y1;
			if (m_cutStage == 1 && skillBanY0 >= 0.f && sy + block > skillBanY0 && sy < skillBanY1 && sx > (float)m_w * 0.06f && sx < (float)m_w * 0.94f)
				return;
			DWORD nc = u.team == TEAM_PLAYER ? RGBA8(186, 220, 255) : FoeInk(u);
			m_r.HudText(nm, sx, sy, FitTextPx(nm, labelW, line1, 1), nc, 1, 1, 1);
			m_r.HudText(sub, sx, sy + line1, FitTextPx(sub, labelW, line2, 1), RGBA8(255, 228, 170), 1, 0, 1);
		};
		for (int i = 0; i < m_cutAllyN; i++) cutTag(m_cutAlly[i]);
		for (int i = 0; i < m_cutFoeN; i++) cutTag(m_cutFoe[i]);
		if (m_cutAllyN <= 0 && m_cutA >= 0) cutTag(m_cutA);
		if (m_cutFoeN <= 0 && m_cutD >= 0) cutTag(m_cutD);
	}
	if (cover > 0) {
		int rows = 9;
		float rh = (float)m_h / rows + 1;
		BOOL out = m_cutStage >= 3;
		DWORD edge = RGBA8(255, 230, 160, 200);
		if (fam == 2 && m_seqSkill >= 0) {
			DWORD ec = ElemColor(SkillInfo(m_seqSkill).element);
			edge = RGBA8(ec & 255, (ec >> 8) & 255, (ec >> 16) & 255, 210);
		} else if (fam == 3) edge = RGBA8(255, 210, 140, 210);
		else if (fam == 4) edge = RGBA8(160, 210, 255, 210);
		else if (fam == 1) edge = RGBA8(200, 220, 255, 210);
		for (int i = 0; i < rows; i++) {
			int ord = out ? (rows - 1 - i) : i;
			float lag = ord * .05f;
			float c = Clampf(cover * (1.f + rows * .05f) - lag, 0, 1);
			float y = i * ((float)m_h / rows);
			DWORD darkA = RGBA8(8, 10, 20, 255);
			DWORD darkB = RGBA8((edge & 255) / 8, ((edge >> 8) & 255) / 8, ((edge >> 16) & 255) / 8, 255);
			if (fam == 2) {
				float hh = rh * c;
				float yy = out ? (y + rh - hh) : y;
				m_r.HudRectGrad(0, yy, (float)m_w, hh, darkA, darkB);
				if (c > 0.f && c < 1.f) m_r.HudRect(0, out ? yy : (yy + hh - U(5)), (float)m_w, U(5), edge);
			} else if (fam == 3) {
				float w = c * (float)m_w;
				float x = ((float)m_w - w) * .5f;
				m_r.HudRectGrad(x, y, w, rh, RGBA8(28, 18, 10, 255), RGBA8(46, 28, 16, 255));
				if (c > 0.f && c < 1.f) {
					m_r.HudRect(x, y, U(5), rh, edge);
					m_r.HudRect(x + w - U(5), y, U(5), rh, edge);
				}
			} else if (fam == 4) {
				float w = c * (float)m_w * .5f;
				m_r.HudRectGrad(0, y, w, rh, darkA, darkB);
				m_r.HudRectGrad((float)m_w - w, y, w, rh, darkB, darkA);
				if (c > 0.f && c < 1.f) {
					m_r.HudRect(w, y, U(5), rh, edge);
					m_r.HudRect((float)m_w - w - U(5), y, U(5), rh, edge);
				}
			} else {
				BOOL fromRight = out ? ((i & 1) == 0) : ((i & 1) != 0);
				if (fam == 1) fromRight = out ? FALSE : TRUE;
				float w = c * (float)m_w;
				if (fromRight) m_r.HudRectGrad((float)m_w - w, y, w, rh, darkB, darkA);
				else m_r.HudRectGrad(0, y, w, rh, darkA, darkB);
				if (c > 0.f && c < 1.f) {
					float ex = fromRight ? ((float)m_w - w - U(8)) : w;
					m_r.HudRect(ex, y, U(8), rh, edge);
					m_r.HudRect(ex + U(2), y, U(3), rh, RGBA8(255, 255, 255, 230));
				}
			}
		}
		if (cover > 0.02f)
			m_r.HudRect(0, 0, (float)m_w, (float)m_h, RGBA8(4, 6, 12, (int)(90.f * cover)));
		// 切り替え頂点のフラッシュ帯と紋章フレア
		float peak = powf(cover, 3.0f);
		if (peak > 0.04f) {
			float flareH = max(U(4), U(28) * peak);
			m_r.HudRectGrad(0, (float)m_h * 0.5f - flareH, (float)m_w, flareH * 2.f,
				RGBA8(edge & 255, (edge >> 8) & 255, (edge >> 16) & 255, (int)(160 * peak)),
				RGBA8(255, 255, 255, (int)(210 * peak)));
		}
	}
	DrawCombatScreenFx(m_r, m_w, m_h, m_time, m_critScreenT, m_critScreenMax, m_fairyScreenT, m_fairyScreenMax);
	if (m_flashWhite > 0) m_r.HudRect(0, 0, (float)m_w, (float)m_h, RGBA8(255, 255, 255, (int)(m_flashWhite * 180)));
	// 稲妻の閃光。寒色で、見づらくならないよう強さは控えめに。
	if (m_wxFlash > 0) {
		int fa = (int)(min(1.f, m_wxFlash) * 118.f);
		m_r.HudRect(0, 0, (float)m_w, (float)m_h,
			RGBA8((int)(m_wxFlashCol[0] * 255), (int)(m_wxFlashCol[1] * 255), (int)(m_wxFlashCol[2] * 255), fa));
	}
}

void Game::PlaceBattleHud()
{
	float sw = (float)max(8, m_w);
	float sh = (float)max(8, m_h);
	float m = max(4.f, min(U(12), min(sw, sh) * 0.015f));
	m_hud.margin = m;
	int nMap = m_r.MinimapLayers();
	if (nMap < 1) nMap = 1;
	if (nMap > 3) nMap = 3;
	float availH = sh - m * 2.f;
	if (availH < 32.f) availH = max(16.f, sh - 2.f);
	float orderW = min(U(188.f), sw * 0.40f);
	float restNeed = min(sw * 0.42f, 120.f);
	if (sw - orderW - m * 2.f < restNeed) orderW = max(56.f, sw - restNeed - m * 2.f);
	if (orderW > sw - m * 2.f) orderW = max(40.f, sw - m * 2.f);
	m_hud.orderW = orderW;
	m_hud.orderX = sw - m - orderW;
	m_hud.col = m_hud.orderX;
	float head = min(U(30.f), availH * 0.08f);
	if (head < 12.f) head = 12.f;
	float arrow = min(U(16.f), availH * 0.04f);
	float orderWant = head + U(40.f) * 9.f + arrow;
	float mapGap = max(3.f, min(U(8.f), availH * 0.015f));
	float preferMs = U(nMap >= 3 ? 112.f : (nMap == 2 ? 148.f : 200.f));
	if (preferMs > orderW) preferMs = orderW;
	float mapWant = nMap * preferMs + (nMap - 1) * mapGap;
	float split = max(6.f, min(U(10.f), availH * 0.02f));
	float mapFloor = nMap * 20.f + (nMap - 1) * mapGap;
	if (orderWant + mapWant + split > availH) {
		float over = orderWant + mapWant + split - availH;
		float give = mapWant - mapFloor;
		if (give < 0) give = 0;
		float take = min(over, give);
		mapWant -= take;
		over -= take;
		if (over > 0) orderWant -= over;
	}
	float minOrder = head + 36.f;
	if (orderWant < minOrder) orderWant = minOrder;
	if (orderWant > availH - mapFloor - split) orderWant = max(minOrder * 0.55f, availH - mapFloor - split);
	m_hud.orderMaxB = m + orderWant;
	float panelH = min(U(148.f), sh * 0.30f);
	float midMin = min(64.f, sh * 0.16f);
	if (panelH > sh - m * 2.f - midMin) panelH = max(28.f, sh - m * 2.f - midMin);
	m_hud.panelH = panelH;
	m_hud.panelTop = sh - m - panelH;
	m_hud.logH = min(U(132.f), panelH * 0.92f);
	if (m_hud.logH < 24.f) m_hud.logH = min(24.f, panelH);
	m_hud.logTop = sh - m - m_hud.logH;
	m_hud.stageR = m;
	m_hud.stageB = m + min(U(70.f), sh * 0.12f);
	m_hud.partyT = m_hud.stageB + 4.f;
	m_hud.partyR = m;
	m_hud.partyB = m_hud.partyT;
}

static void DrawAilment(Renderer& r, int kind, float x, float y, float s, float t)
{
	float plate = s * 1.25f;
	r.HudRect(x - plate * .5f, y - plate * .5f, plate, plate, RGBA8(248, 248, 252, 214));
	if (kind == 0) {
		for (int i = 0; i < 3; i++) {
			float ph = fmodf(t * 0.62f + i * 0.33f, 1.f);
			float a = sinf(ph * 3.14159265f);
			int al = (int)(a * 235.f);
			if (al < 12) continue;
			float fs = s * (0.38f + i * 0.14f + ph * 0.18f);
			r.HudText(L"Z", x + (i - 1) * s * 0.28f, y + s * 0.22f - ph * s * 1.15f, fs, RGBA8(60, 110, 200, al), 1, 1);
		}
	} else if (kind == 1) {
		for (int i = 0; i < 6; i++) {
			float a = t * 2.6f + i * 1.047f;
			float px = x + cosf(a) * s * 0.34f;
			float py = y + sinf(a) * s * 0.2f;
			float d = s * 0.07f;
			r.HudRect(px - d, py - d, d * 2.f, d * 2.f, RGBA8(190, 60, 180));
		}
		r.HudText(L"?", x + sinf(t * 5.f) * s * 0.08f, y, s * 0.55f, RGBA8(150, 40, 150), 1, 1);
	} else if (kind == 2) {
		r.HudRect(x - s * .42f, y - s * .42f, s * .84f, s * .84f, RGBA8(40, 28, 8, 230));
		for (int i = 0; i < 3; i++) {
			float a = t * 4.2f + i * 2.094f;
			float px = x + cosf(a) * s * 0.22f;
			float py = y + sinf(a) * s * 0.12f;
			float arm = s * 0.22f;
			float th = max(2.f, s * 0.11f);
			r.HudRect(px - arm, py - th * .5f, arm * 2.f, th, RGBA8(255, 220, 40));
			r.HudRect(px - th * .5f, py - arm, th, arm * 2.f, RGBA8(255, 180, 20));
		}
		r.HudText(L"!", x, y, s * 0.42f, RGBA8(255, 244, 180), 1, 1);
	} else if (kind == 3) {
		for (int i = 0; i < 4; i++) {
			float ph = fmodf(t * 0.9f + i * 0.25f, 1.f);
			float bx = x + sinf(t * 2.1f + i * 1.7f) * s * 0.26f;
			float by = y + s * 0.28f - ph * s * 1.05f;
			float d = s * (0.07f + ph * 0.12f);
			int al = (int)((1.f - ph) * 220.f);
			r.HudRect(bx - d, by - d, d * 2.f, d * 2.f, RGBA8(70, 170, 50, al));
			r.HudRect(bx - d * .4f, by - d * .4f, d * .7f, d * .7f, RGBA8(170, 240, 90, al));
		}
	} else if (kind == 4) {
		r.HudFrame(x - s * .28f, y - s * .28f, s * .56f, s * .56f, max(1.f, s * .06f), RGBA8(40, 70, 150));
		float a = t * 2.4f;
		r.HudRect(x + cosf(a) * s * 0.16f - s * .05f, y + sinf(a) * s * 0.16f - s * .05f, s * .1f, s * .1f, RGBA8(30, 60, 140));
	} else if (kind == 5) {
		float p = 0.7f + 0.3f * sinf(t * 4.f);
		r.HudRect(x - s * .06f, y - s * .28f * p, s * .12f, s * .36f * p, RGBA8(180, 90, 40));
		r.HudRect(x - s * .16f, y + s * .08f, s * .32f, s * .1f, RGBA8(180, 90, 40));
	} else if (kind == 6) {
		r.HudRect(x - s * .28f, y - s * .28f, s * .56f, s * .56f, RGBA8(170, 220, 255, 230));
		r.HudFrame(x - s * .28f, y - s * .28f, s * .56f, s * .56f, max(1.f, s * .06f), RGBA8(230, 250, 255));
		r.HudRect(x - s * .06f, y - s * .18f, s * .12f, s * .36f, RGBA8(255, 255, 255, 180));
	} else if (kind == 7) {
		for (int i = 0; i < 3; i++) {
			float ph = fmodf(t * 1.4f + i * 0.33f, 1.f);
			float fy = y + s * 0.2f - ph * s * 0.7f;
			float fw = s * (0.16f + i * 0.05f);
			r.HudRect(x - fw * .5f, fy, fw, s * 0.22f, RGBA8(255, (int)(80 + ph * 120), 20, (int)(220 * (1.f - ph))));
		}
	} else if (kind == 8) {
		for (int i = 0; i < 3; i++) {
			float ph = fmodf(t * 1.1f + i * 0.37f, 1.f);
			float dy = y - s * 0.1f + ph * s * 0.45f;
			float d = s * (0.08f + (1.f - ph) * 0.06f);
			r.HudRect(x + (i - 1) * s * 0.16f - d, dy, d * 2.f, d * 2.4f, RGBA8(190, 20, 30, (int)(230 * (1.f - ph * 0.4f))));
		}
	} else if (kind == 9) {
		r.HudRect(x - s * .3f, y - s * .12f, s * .6f, s * .24f, RGBA8(20, 20, 28, 230));
		r.HudRect(x - s * .22f, y - s * .08f, s * .16f, s * .16f, RGBA8(80, 80, 90));
		r.HudRect(x + s * .06f, y - s * .08f, s * .16f, s * .16f, RGBA8(80, 80, 90));
	} else {
		r.HudRect(x - s * .26f, y - s * .18f, s * .52f, s * .36f, RGBA8(40, 28, 70, 230));
		r.HudRect(x - s * .16f, y - s * .04f, s * .32f, s * .08f, RGBA8(220, 210, 255));
	}
}

static int WeatherTx(int w)
{
	switch (w) {
	case WX_RAIN: return TX_WX_RAIN;
	case WX_SNOW: return TX_WX_SNOW;
	case WX_ASH: return TX_WX_ASH;
	case WX_FOG: return TX_WX_FOG;
	case WX_STORM: return TX_WX_STORM;
	case WX_SAND: return TX_WX_SAND;
	case WX_HAIL: return TX_WX_HAIL;
	case WX_PETAL: return TX_WX_PETAL;
	case WX_HEAT: return TX_WX_HEAT;
	default: return TX_WX_CLEAR;
	}
}

static int HourTx(int h)
{
	switch (h) {
	case HR_NOON: return TX_HR_NOON;
	case HR_DAWN: return TX_HR_DAWN;
	case HR_MORNING: return TX_HR_MORNING;
	case HR_DUSK: return TX_HR_DUSK;
	case HR_NIGHT: return TX_HR_NIGHT;
	case HR_DEEP: return TX_HR_DEEP;
	case HR_ECLIPSE: return TX_HR_ECLIPSE;
	case HR_DREAM: return TX_HR_DREAM;
	case HR_STAR: return TX_HR_STAR;
	case HR_MOON: return TX_HR_MOON;
	default: return 0;
	}
}

void Game::DrawBattleUi()
{
	int partyLook = -1;
	if (m_stashFull) {
		if (m_demo) { m_stashFull = 0; m_shopFit = 0; }
		else {
			m_shopFit = 5;
			DrawShopFit();
			if (m_shopFit != 5) m_stashFull = 0;
			m_click = FALSE;
			return;
		}
	}
	if (m_slotUi) { DrawSlotUi(); return; }
	if (m_seqCut && m_cutStage >= 1 && m_cutStage <= 3) {
		DrawCutInUi();
		return;
	}
	PlaceBattleHud();
	BOOL stampHov = FALSE, varHov = FALSE, spirHov = FALSE;
	float stampX = 0.f, stampW = 0.f, varX = 0.f, varW = 0.f, spirX = 0.f, spirW = 0.f;
	// 左上: ステージ情報。スタンピードはその段のあいだ出し続ける。
	{
		wchar_t l[96], th[128], info[220];
		StageCaption(m_battleStage, l, 96);
		int wx = WeatherTx(TacWx(m_b.weather));
		int hx = HourTx(TacHour(m_b.weather));
		if (wx && hx) swprintf_s(th, L"%s  %s  %s", TT(ThemeNameTx(m_b.map.theme)), TT(wx), TT(hx));
		else if (wx) swprintf_s(th, L"%s  %s", TT(ThemeNameTx(m_b.map.theme)), TT(wx));
		else if (hx) swprintf_s(th, L"%s  %s", TT(ThemeNameTx(m_b.map.theme)), TT(hx));
		else wcscpy_s(th, TT(ThemeNameTx(m_b.map.theme)));
		swprintf_s(info, L"%s %s   %s %s / %s %s   %s %s", TT(TX_BT_ENDTURN), TacNum(m_b.turnCount + 1), TT(TX_BT_ALLY), TacNum(m_b.AliveCount(TEAM_PLAYER)), TT(TX_BT_ENEMY), TacNum(m_b.AliveCount(TEAM_ENEMY)), TT(TX_GOLD), TacNum(m_save.gold));
		if (TacHasVar(m_b, TAC_VAR_FLOOD)) {
			wchar_t bit[48];
			if (!MapIsSpiral(m_b.map)) swprintf_s(bit, L"   %s", TT(TX_BT_FLOOD_FULL));
			else {
				int cap = FloodCeiling(m_b.map);
				int left = FloodTurnsLeft(m_b.stampedeLine, cap, FloodStep(cap));
				if (left <= 0) swprintf_s(bit, L"   %s", TT(TX_BT_FLOOD_FULL));
				else swprintf_s(bit, TT(TX_BT_FLOOD_LEFT), TacNum(left));
			}
			wcscat_s(info, bit);
		}
		const wchar_t* sp = m_b.stampede ? TT(TX_BT_STAMPEDE) : NULL;
		const wchar_t* spi = MapIsSpiral(m_b.map) ? TT(TX_BT_SPIRAL) : NULL;
		int varTx = 0;
		DWORD varCol = RGBA8(220, 220, 230), varHot = RGBA8(255, 255, 255);
		if (TacHasVar(m_b, TAC_VAR_SWEEP)) { varTx = TX_BT_SWEEP; varCol = RGBA8(150, 220, 170); varHot = RGBA8(210, 255, 220); }
		else if (TacHasVar(m_b, TAC_VAR_REMNANT)) { varTx = TX_BT_REMNANT; varCol = RGBA8(210, 180, 110); varHot = RGBA8(240, 220, 160); }
		else if (TacHasVar(m_b, TAC_VAR_BOSS)) { varTx = TX_BT_BOSSMAP; varCol = RGBA8(255, 160, 80); varHot = RGBA8(255, 210, 150); }
		else if (TacHasVar(m_b, TAC_VAR_SCAR)) { varTx = TX_BT_SCAR; varCol = RGBA8(220, 130, 130); varHot = RGBA8(255, 190, 180); }
		else if (TacHasVar(m_b, TAC_VAR_MIST)) { varTx = TX_BT_MIST; varCol = RGBA8(170, 190, 210); varHot = RGBA8(220, 235, 245); }
		else if (TacHasVar(m_b, TAC_VAR_RAID)) { varTx = TX_BT_RAID; varCol = RGBA8(150, 160, 220); varHot = RGBA8(200, 210, 255); }
		else if (TacHasVar(m_b, TAC_VAR_AMBUSH)) { varTx = TX_BT_AMBUSH; varCol = RGBA8(220, 150, 80); varHot = RGBA8(255, 200, 140); }
		else if (TacHasVar(m_b, TAC_VAR_TWIN)) { varTx = TX_BT_TWIN; varCol = RGBA8(220, 110, 150); varHot = RGBA8(255, 180, 200); }
		else if (TacHasVar(m_b, TAC_VAR_VAULT)) { varTx = TX_BT_VAULT; varCol = RGBA8(220, 190, 80); varHot = RGBA8(255, 230, 150); }
		else if (TacHasVar(m_b, TAC_VAR_BLESS)) { varTx = TX_BT_BLESS; varCol = RGBA8(140, 210, 180); varHot = RGBA8(200, 245, 220); }
		else if (TacHasVar(m_b, TAC_VAR_RAGE)) { varTx = TX_BT_RAGE; varCol = RGBA8(255, 90, 50); varHot = RGBA8(255, 180, 140); }
		else if (TacHasVar(m_b, TAC_VAR_RING)) { varTx = TX_BT_RING; varCol = RGBA8(255, 160, 70); varHot = RGBA8(255, 210, 150); }
		else if (TacHasVar(m_b, TAC_VAR_FALL)) { varTx = TX_BT_FALL; varCol = RGBA8(180, 140, 100); varHot = RGBA8(230, 200, 160); }
		else if (TacHasVar(m_b, TAC_VAR_FLOOD)) { varTx = TX_BT_FLOOD; varCol = RGBA8(80, 150, 220); varHot = RGBA8(170, 210, 255); }
		else if (TacHasVar(m_b, TAC_VAR_WAVE)) { varTx = TX_BT_WAVE; varCol = RGBA8(60, 130, 210); varHot = RGBA8(160, 200, 255); }
		else if (TacHasVar(m_b, TAC_VAR_VEIL)) { varTx = TX_BT_VEIL; varCol = RGBA8(200, 170, 120); varHot = RGBA8(240, 220, 180); }
		else if (TacHasVar(m_b, TAC_VAR_DUST)) { varTx = TX_BT_DUST; varCol = RGBA8(180, 150, 90); varHot = RGBA8(230, 200, 150); }
		else if (TacHasVar(m_b, TAC_VAR_FAULT)) { varTx = TX_BT_FAULT; varCol = RGBA8(210, 170, 110); varHot = RGBA8(245, 220, 170); }
		else if (TacHasVar(m_b, TAC_VAR_FROST)) { varTx = TX_BT_FROST; varCol = RGBA8(170, 220, 255); varHot = RGBA8(220, 240, 255); }
		else if (TacHasVar(m_b, TAC_VAR_GRAV)) { varTx = TX_BT_GRAV; varCol = RGBA8(160, 140, 190); varHot = RGBA8(210, 200, 235); }
		else if (TacHasVar(m_b, TAC_VAR_RECOIL)) { varTx = TX_BT_RECOIL; varCol = RGBA8(230, 180, 90); varHot = RGBA8(255, 220, 160); }
		wchar_t mixChip[80];
		mixChip[0] = 0;
		if (TacSweepBits(m_b.sweep) > 1) {
			int mask = TacSweepMask(m_b.sweep);
			for (int k = 1; k < TAC_VAR_COUNT && wcslen(mixChip) < 48; k++) {
				if ((mask & (1 << k)) == 0) continue;
				int id = 0;
				switch (k) {
				case TAC_VAR_SWEEP: id = TX_BT_SWEEP; break;
				case TAC_VAR_REMNANT: id = TX_BT_REMNANT; break;
				case TAC_VAR_BOSS: id = TX_BT_BOSSMAP; break;
				case TAC_VAR_SCAR: id = TX_BT_SCAR; break;
				case TAC_VAR_MIST: id = TX_BT_MIST; break;
				case TAC_VAR_RAID: id = TX_BT_RAID; break;
				case TAC_VAR_AMBUSH: id = TX_BT_AMBUSH; break;
				case TAC_VAR_TWIN: id = TX_BT_TWIN; break;
				case TAC_VAR_VAULT: id = TX_BT_VAULT; break;
				case TAC_VAR_BLESS: id = TX_BT_BLESS; break;
				case TAC_VAR_RAGE: id = TX_BT_RAGE; break;
				case TAC_VAR_RING: id = TX_BT_RING; break;
				case TAC_VAR_FALL: id = TX_BT_FALL; break;
				case TAC_VAR_FLOOD: id = TX_BT_FLOOD; break;
				case TAC_VAR_WAVE: id = TX_BT_WAVE; break;
				case TAC_VAR_VEIL: id = TX_BT_VEIL; break;
				case TAC_VAR_DUST: id = TX_BT_DUST; break;
				case TAC_VAR_FAULT: id = TX_BT_FAULT; break;
				case TAC_VAR_FROST: id = TX_BT_FROST; break;
				case TAC_VAR_GRAV: id = TX_BT_GRAV; break;
				case TAC_VAR_RECOIL: id = TX_BT_RECOIL; break;
				}
				if (!id) continue;
				wchar_t sh[24];
				wcsncpy_s(sh, TT(id), _TRUNCATE);
				wchar_t* cut = wcsstr(sh, L"ステージ");
				if (cut) *cut = 0;
				if (mixChip[0]) wcscat_s(mixChip, L"＋");
				wcscat_s(mixChip, sh);
			}
			wcscat_s(mixChip, L"マップ");
			varCol = RGBA8(230, 210, 150);
			varHot = RGBA8(255, 240, 200);
		}
		const wchar_t* swp = mixChip[0] ? mixChip : (varTx ? TT(varTx) : NULL);
		float fs = U(17), sfs = U(13), ifs = U(12);
		float need = U(42) + m_r.TextWidth(l, fs, 0) + U(18) + m_r.TextWidth(th, sfs, 0);
		float infoNeed = m_r.TextWidth(info, ifs, 0) + U(28);
		if (need < infoNeed) need = infoNeed;
		if (sp) need += U(14) + m_r.TextWidth(sp, sfs, 0);
		if (spi) need += U(14) + m_r.TextWidth(spi, sfs, 0);
		if (swp) need += U(14) + m_r.TextWidth(swp, sfs, 0);
		float lookW = (!m_statOpen && m_cur >= 0 && m_phase == PH_P_CMD) ? (U(90) + U(8)) : 0.f;
		float btnW = U(76) + U(8) + lookW;
		float maxW = m_hud.col - U(14) - btnW - U(8);
		BOOL buttonsBelow = FALSE;
		if (maxW < U(150)) { buttonsBelow = TRUE; maxW = m_hud.col - U(14) - U(8); }
		float w = min(max(U(250.f), need), max(72.f, maxW));
		float h = U(58);
		Panel(U(14), U(14), w, h);
		float titleMax = max(48.f, w * 0.42f);
		float titlePx = FitTextPx(l, titleMax, fs, 0);
		m_r.HudText(l, U(28), U(32), titlePx, RGBA8(255, 226, 150), 0, 1);
		float tagX = U(28) + m_r.TextWidth(l, titlePx, 0);
		if (sp) {
			stampX = tagX + U(12);
			stampW = m_r.TextWidth(sp, sfs, 0);
			stampHov = !m_navMode && !m_statOpen && Hit(stampX - U(6), U(16), stampW + U(12), U(32));
			m_r.HudText(sp, stampX, U(32), sfs, stampHov ? RGBA8(255, 220, 160) : RGBA8(255, 150, 70), 0, 1);
			tagX = stampX + stampW;
		}
		if (spi) {
			spirX = tagX + U(12);
			spirW = m_r.TextWidth(spi, sfs, 0);
			spirHov = !m_navMode && !m_statOpen && Hit(spirX - U(6), U(16), spirW + U(12), U(32));
			m_r.HudText(spi, spirX, U(32), sfs, spirHov ? RGBA8(200, 245, 255) : RGBA8(120, 210, 230), 0, 1);
			tagX = spirX + spirW;
		}
		float themeRight = U(14) + w - U(14);
		if (swp) {
			varX = tagX + U(12);
			float swpMax = max(U(32.f), themeRight - U(72) - varX);
			float swpPx = FitTextPx(swp, swpMax, sfs, 1);
			varW = m_r.TextWidth(swp, swpPx, 1);
			varHov = !m_navMode && !m_statOpen && Hit(varX - U(6), U(16), varW + U(12), U(32));
			m_r.HudText(swp, varX, U(32), swpPx, varHov ? varHot : varCol, 0, 1);
			tagX = varX + varW;
		}
		float themeMax = themeRight - tagX - U(12);
		if (themeMax < 16.f) themeMax = 16.f;
		m_r.HudText(th, themeRight, U(32), FitTextPx(th, themeMax, sfs, 0), RGBA8(220, 220, 230), 2, 0);
		float infoInner = w - U(28);
		if (infoInner < 8.f) infoInner = 8.f;
		m_r.HudText(info, U(28), U(54), FitTextPx(info, infoInner, ifs, 0), RGBA8(210, 210, 220), 0, 0);
		float mx = buttonsBelow ? U(14) : (U(14) + w + U(8));
		float my = buttonsBelow ? (U(14) + h + U(4)) : U(14);
		BOOL turn = m_phase == PH_P_MOVE || m_phase == PH_P_CMD;
		if (!m_statOpen && Btn(ID_BT_MENU, mx, my, U(76), U(30), TT(TX_BT_MENU), turn, FALSE, U(13))) {
			m_phaseBeforeMenu = m_phase; m_phase = PH_MENU; m_menuConfirm = 0; m_focusId = ID_BT_M_RESUME;
		}
		if (!m_statOpen && m_cur >= 0 && m_phase == PH_P_CMD && Btn(ID_BT_LOOK, mx + U(84), my, U(90), U(30), TT(TX_BT_STATUS), TRUE, FALSE, U(13))) {
			m_statWho = m_cur; m_statOpen = 1; m_navMode = TRUE; m_focusId = ID_BT_BACK;
		}
		float panelBottom = U(14) + h;
		float btnBottom = my + U(30);
		m_hud.stageB = panelBottom > btnBottom ? panelBottom : btnBottom;
		m_hud.stageR = mx + U(76) + (lookW > 0.f ? U(98) : 0.f);
		if (m_hud.stageR > m_hud.col - 4.f) m_hud.stageR = m_hud.col - 4.f;
		m_hud.partyT = m_hud.stageB + 6.f;
	}
	float partyRight = m_hud.margin;
	float partyBottom = m_hud.partyT;
	BYTE linkMark[MAX_UNITS];
	memset(linkMark, 0, sizeof(linkMark));
	if ((m_phase == PH_P_TARGET || m_phase == PH_P_SKILLTARGET) && m_cur >= 0 && m_cur < m_b.nUnits && CursorInAttackRange()) {
		if (m_phase == PH_P_SKILLTARGET && m_cmdSkill >= 0) {
			int ax = m_cx, az = m_cz;
			if (SkillInfo(m_cmdSkill).rMax == 0) { ax = m_b.u[m_cur].x; az = m_b.u[m_cur].z; }
			MarkJoiners(m_b, m_cur, m_cmdSkill, ax, az, m_cLayer, linkMark);
		} else MarkJoiners(m_b, m_cur, -1, m_cx, m_cz, m_cLayer, linkMark);
	}
	{
		int ids[MAX_PARTY];
		int nP = 0;
		for (int i = 0; i < m_b.nUnits && nP < MAX_PARTY; i++) if (m_b.u[i].team == TEAM_PLAYER) ids[nP++] = i;
		float x0 = U(10);
		float top = m_hud.partyT;
		{
			float gap0 = max(6.f, U(12));
			float panelX0 = m_hud.margin;
			float room0 = m_hud.col - gap0 - panelX0;
			if (room0 < 48.f) room0 = max(32.f, m_hud.col - panelX0 - 4.f);
			float panelW0 = min(U(460.f), max(min(U(220.f), room0), room0 * .46f));
			if (panelW0 > room0) panelW0 = room0;
			int nFit = 0;
			for (int i = 0; i < m_b.nUnits; i++) if (m_b.u[i].team == TEAM_PLAYER) nFit++;
			float minRow = max(16.f, U(18));
			float listNeed = nFit * minRow;
			float roomCard = (float)m_h - m_hud.margin - (top + listNeed);
			if (roomCard < U(120)) roomCard = U(120);
			const Unit* curU = (m_cur >= 0 && m_cur < m_b.nUnits) ? &m_b.u[m_cur] : NULL;
			float cardPort = (curU && curU->team != TEAM_PLAYER) ? U(118.f) : U(96.f);
			float cardH = FitCardH(m_r, curU, panelW0, TRUE, cardPort, U(30), U(156), U(12), roomCard, NULL);
			float topLim = (float)m_h - m_hud.margin - cardH;
			if (topLim < top + 8.f) topLim = top + 8.f;
			m_hud.panelH = (float)m_h - m_hud.margin - topLim;
			m_hud.panelTop = topLim;
		}
		float bot = m_hud.panelTop - 4.f;
		if (bot < top + 16.f) bot = top + 16.f;
		float limit = m_hud.col - U(8);
		float colW = min(U(292.f), max(96.f, limit - x0));
		if (nP > 0 && colW >= 72.f && top + 8.f < bot) {
			float avail = bot - top;
			if (avail < 8.f) avail = 8.f;
			float row = avail / (float)nP;
			float rowCap = U(50.f);
			if (row > rowCap) row = rowCap;
			float listH = row * (float)nP;
			m_r.HudRect(x0, top, colW, listH, RGBA8(10, 14, 24, 176));
			m_r.HudFrame(x0, top, colW, listH, 1.f, RGBA8(150, 128, 86, 180));
			partyRight = x0 + colW;
			partyBottom = top + listH;
			for (int k = 0; k < nP; k++) {
				const Unit& u = m_b.u[ids[k]];
				float ay = top + k * row;
				float rh = row;
				wchar_t nm[48], showNm[64], lv[48], job[64], fr[96];
				UnitTitle(u, nm, 48);
				unsigned __int64 tlv; int showExp, showNeed, leftExp;
				CharExpView(u.ch, tlv, showExp, showNeed, leftExp);
				BOOL linked = ids[k] >= 0 && ids[k] < MAX_UNITS && linkMark[ids[k]];
				swprintf_s(lv, L"%s%s", TT(TX_MISC_LV), TacNumU64(tlv));
				wcscpy_s(job, ClassName(u.ch.cls));
				if (linked) swprintf_s(fr, L"%s/%s %s%s", TacNum(showExp), TacNum(showNeed), TT(TX_EXP_LEFT), TacNum(leftExp));
				else swprintf_s(fr, L"%s %s/%s", TT(TX_MISC_EXP), TacNum(showExp), TacNum(showNeed));
				if (linked) swprintf_s(showNm, L"%s %s", TT(TX_MK_LINK), nm);
				else wcscpy_s(showNm, nm);
				if (linked) m_r.HudRect(x0, ay, colW, max(1.f, rh - 1.f), RGBA8(16, 88, 82, 210));
				BOOL rowHit = Hit(x0, ay, colW, rh);
				if (rowHit) m_r.HudRect(x0, ay, colW, max(1.f, rh - 1.f), u.alive ? RGBA8(255, 255, 255, 28) : RGBA8(255, 160, 140, 46));
				BOOL lookOk = m_phase != PH_P_MOVE && m_phase != PH_P_TARGET && m_phase != PH_P_SKILLTARGET
					&& m_phase != PH_P_SKILLS && m_phase != PH_P_SUMMON && m_phase != PH_P_SHOVE && m_phase != PH_P_ITEM
					&& m_phase != PH_ACTION && m_phase != PH_MOVING && m_phase != PH_E_MOVE
					&& m_phase != PH_INTRO && m_phase != PH_OVER && m_phase != PH_LEVELUP && m_phase != PH_MENU;
				if (lookOk && !m_statOpen && m_mouseSeen && rowHit) partyLook = ids[k];
				if (!m_statOpen && m_click && rowHit && m_phase != PH_ACTION && m_phase != PH_MOVING && m_phase != PH_E_MOVE && m_phase != PH_INTRO && m_phase != PH_OVER && m_phase != PH_LEVELUP
					&& m_phase != PH_P_MOVE && m_phase != PH_P_TARGET && m_phase != PH_P_SKILLTARGET && m_phase != PH_P_SHOVE) {
					m_statWho = ids[k];
					m_statEq = 0;
					m_statOpen = 1;
					m_navMode = TRUE;
					m_focusId = ID_BT_BACK;
					m_click = FALSE;
					TacSfx(TS_OPEN);
				}
				DWORD nc = u.alive ? RGBA8(230, 240, 255) : RGBA8(160, 160, 170);
				DWORD ic = u.alive ? RGBA8(255, 226, 150) : RGBA8(150, 140, 110);
				float pad = U(4);
				float inner = colW - pad * 2.f;
				float padY = max(1.f, rh * 0.06f);
				float gapIn = max(1.f, rh * 0.04f);
				BOOL showBars = rh >= 20.f;
				BOOL showExpBar = rh >= 22.f;
				float barH = showBars ? min(U(3.5f), max(2.f, rh * 0.09f)) : 0.f;
				float expBarH = showExpBar ? min(U(3.f), max(2.f, rh * 0.07f)) : 0.f;
				float textBlock = rh - padY * 2.f - (showBars ? barH + gapIn : 0.f) - (showExpBar ? expBarH + gapIn : 0.f);
				if (textBlock < 6.f) textBlock = 6.f;
				float line = textBlock * 0.5f;
				float fs = min(U(13.f), line * 0.62f);
				float fs2 = min(U(11.f), line * 0.58f);
				float y1 = ay + padY + line * 0.5f;
				float y2 = y1 + line;
				float lvMax = min(inner * 0.34f, U(78.f));
				float nameMax = inner - lvMax - U(4);
				if (nameMax < 12.f) nameMax = 12.f;
				m_r.HudText(showNm, x0 + pad, y1, FitTextPx(showNm, nameMax, fs, 0), linked ? RGBA8(170, 255, 230) : nc, 0, 0);
				m_r.HudText(lv, x0 + colW - pad, y1, FitTextPx(lv, lvMax, fs, 0), ic, 2, 0);
				float jobMax = linked ? inner * 0.34f : inner * 0.42f;
				float expMax = inner - jobMax - U(4);
				if (expMax < 16.f) { expMax = inner * 0.62f; jobMax = inner - expMax - U(4); }
				if (jobMax < 12.f) jobMax = 12.f;
				m_r.HudText(job, x0 + pad, y2, FitTextPx(job, jobMax, fs2, 0), ic, 0, 0);
				m_r.HudText(fr, x0 + colW - pad, y2, FitTextPx(fr, expMax, fs2, 0), ic, 2, 0);
				if (showExpBar) {
					float ey = ay + rh - padY - (showBars ? barH + gapIn : 0.f) - expBarH;
					float expF = (showNeed <= 0) ? 1.f : (float)showExp / (float)showNeed;
					if (expF < 0.f) expF = 0.f;
					if (expF > 1.f) expF = 1.f;
					Bar(x0 + pad, ey, inner, expBarH, expF, u.alive ? RGBA8(120, 210, 255) : RGBA8(90, 110, 130), RGBA8(24, 36, 56));
				}
				if (!showBars) continue;
				int bars = 1 + (u.ch.stat[S_MP] > 0 ? 1 : 0) + 1;
				float gapb = max(1.f, U(2));
				float bw = (inner - gapb * (float)(bars - 1)) / (float)bars;
				if (bw < 4.f) bw = 4.f;
				float by = ay + rh - padY - barH;
				float bx = x0 + pad;
				float hpF = u.alive ? u.hpShow / max(1, u.ch.stat[S_HP]) : 0.f;
				Bar(bx, by, bw, barH, hpF, u.alive ? RGBA8(90, 210, 120) : RGBA8(90, 90, 100), RGBA8(20, 24, 32));
				bx += bw + gapb;
				if (u.ch.stat[S_MP] > 0) {
					float mf = u.alive ? (float)u.mp / max(1, u.ch.stat[S_MP]) : 0.f;
					Bar(bx, by, bw, barH, mf, u.alive ? RGBA8(90, 150, 255) : RGBA8(90, 100, 120), RGBA8(20, 28, 48));
					bx += bw + gapb;
				}
				float cf = (float)u.cp / (float)CP_MAX;
				Bar(bx, by, bw, barH, cf, u.cp >= 100 ? RGBA8(255, 210, 70) : RGBA8(210, 160, 50), RGBA8(36, 28, 12));
			}
		}
	}
	m_hud.partyR = partyRight;
	m_hud.partyB = partyBottom;
	int aimMark[MAX_UNITS];
	int aimTotal = 0;
	memset(aimMark, 0, sizeof(aimMark));
	wchar_t aimCount[48];
	wchar_t aimTag[2][160];
	aimCount[0] = aimTag[0][0] = aimTag[1][0] = 0;
	int aimTagN = 0;
	float aimSx = 0, aimSy = 0;
	int aimHold = 0;
	if ((m_phase == PH_P_TARGET || m_phase == PH_P_SKILLTARGET) && m_cur >= 0 && m_cursorValid && CursorInAttackRange()) {
		int tg[MAX_UNITS];
		int n = 0;
		if (m_phase == PH_P_SKILLTARGET && m_cmdSkill >= 0) {
			int ax = m_cx, az = m_cz;
			if (SkillInfo(m_cmdSkill).rMax == 0) { ax = m_b.u[m_cur].x; az = m_b.u[m_cur].z; }
			n = SkillTargets(m_b, m_cur, m_cmdSkill, ax, az, tg, MAX_UNITS);
		}
		else {
			int t = m_b.UnitAt(m_cx, m_cz, m_cLayer);
			if (t >= 0 && CanTarget(m_cur, t, -1)) tg[n++] = t;
		}
		aimTotal = n;
		for (int k = 0; k < n; k++) if (tg[k] >= 0 && tg[k] < MAX_UNITS) aimMark[tg[k]] = k + 1;
	}
	float usedSx[MAX_UNITS], usedSy[MAX_UNITS], usedTop[MAX_UNITS], usedBot[MAX_UNITS];
	int usedN = 0;
	float barBx[48], barBy[48], barBw[48], barBh[48];
	int barBn = 0;
	if (m_cur >= 0 && m_cur < m_b.nUnits && m_b.u[m_cur].alive)
		FillRibbonSteps(m_b, m_cur, 400);
	else {
		int seed = -1;
		for (int i = 0; i < m_b.nUnits; i++) if (m_b.u[i].alive && m_b.u[i].team == TEAM_PLAYER) { seed = i; break; }
		if (seed >= 0) FillRibbonSteps(m_b, seed, 400);
		else FillWalkStepsFromTeam(m_b, TEAM_PLAYER);
	}
	for (int i = 0; i < m_b.nUnits; i++) {
		const Unit& u = m_b.u[i];
		if (u.team == TEAM_ENEMY && (FieldHides(i) || !u.alive || u.dissolve >= 1.f || !u.alert)) continue;
		float dx = u.px - m_camTarget.x, dz = u.pz - m_camTarget.z;
		float barFar = (u.team == TEAM_ENEMY && u.alert) ? 48.f : 28.f;
		if (u.team != TEAM_PLAYER && dx * dx + dz * dz > barFar * barFar) continue;
		float sx, sy;
		if (!m_r.ProjectToScreen(v3(u.px, u.py + m_act[i].height + .12f, u.pz), sx, sy)) continue;
		if (i == m_cur && m_phase == PH_P_MOVE && !m_moved && u.team == TEAM_PLAYER && u.alive && !m_statOpen && !m_demo) {
			float bw = U(72), bh = U(24);
			float bx = sx + U(28);
			float by = sy - bh * 0.5f;
			if (bx < m_hud.partyR + U(4)) bx = m_hud.partyR + U(6);
			if (bx + bw > m_hud.orderX - U(6)) bx = sx - bw - U(10);
			if (by < U(8)) by = U(8);
			if (by + bh > (float)m_h - U(8)) by = (float)m_h - bh - U(8);
			m_btnSfx = TS_BLOCK;
			if (Btn(ID_BT_WAIT, bx, by, bw, bh, TT(TX_BT_GUARD), TRUE, FALSE, U(12))) {
				Unit& gu = m_b.u[m_cur];
				if (gu.buffDef < 1) gu.buffDef = 1;
				AddPopup(v3(gu.px, gu.py + 1.f, gu.pz), TT(TX_BT_GUARD), RGBA8(180, 210, 255), 1, MSG_FACE);
				wchar_t gnm[40], glg[80];
				UnitTitle(gu, gnm, 40);
				swprintf_s(glg, L"%s  %s", gnm, TT(TX_BT_GUARD));
				AddLog(glg, RGBA8(180, 210, 255));
				FinishUnitTurn(0);
				break;
			}
		}
		float bw = U(36);
		BOOL off = (sx < 0.f || sy < 0.f || sx > (float)m_w || sy > (float)m_h);
		// 左のパーティ一覧やステージ見出しの裏に隠れたユニットの頭上バー・距離表示が文字へ被らないよう抑止
		if (!off) {
			if (sx < partyRight + bw * .5f + U(4) && sy >= m_hud.partyT - U(12) && sy <= partyBottom + U(12)) continue;
			if (sx < m_hud.stageR + bw * .5f + U(4) && sy <= m_hud.stageB + U(12)) continue;
		}
		int cells = 0;
		int noPath = 0;
		if (u.team == TEAM_ENEMY) {
			cells = WalkStepsAt(u.x, u.z, u.deck);
			if (cells >= 30000) { cells = 0; noPath = 1; }
		}
		float fade = 1.f;
		if (u.team == TEAM_ENEMY) {
			int fadeFar = MapIsSpiral(m_b.map) ? 48 : 28;
			if (noPath || cells >= fadeFar) fade = 0.22f;
			else if (cells <= 4) fade = 1.f;
			else fade = 1.f - (cells - 4) * (0.78f / (float)(fadeFar - 4));
			if (fade < 0.22f) fade = 0.22f;
		}
		auto fadeA = [&](DWORD c) -> DWORD {
			int a = (int)(((c >> 24) & 255) * fade + 0.5f);
			if (a < 1) a = 1;
			if (a > 255) a = 255;
			return (c & 0x00ffffff) | ((DWORD)a << 24);
		};
		BOOL showLinkTag = (linkMark[i] && i != m_cur);
		BOOL showDist = (u.team == TEAM_ENEMY && cells > 0 && (off || cells >= 4));
		float myTop = showLinkTag ? U(20) : (showDist ? U(14) : U(3));
		float myBot = (u.ch.stat[S_MP] > 0) ? U(16) : U(11);
		float xMin = max(bw * .5f + U(4), partyRight + bw * .5f + U(8));
		float xMax = m_hud.orderX - U(8) - bw * .5f;
		if (xMax < xMin) xMax = xMin;
		float yMin = U(10) + myTop;
		float yMax = (float)m_h - U(10) - myBot;
		if (yMax < yMin) yMax = yMin;
		if (sx < xMin) sx = xMin;
		if (sx > xMax) sx = xMax;
		if (sy < yMin) sy = yMin;
		if (sy > yMax) sy = yMax;
		for (int pass = 0; pass < 6; pass++) {
			BOOL moved = FALSE;
			for (int uix = 0; uix < usedN; uix++) {
				float needW = bw + U(10);
				if (fabsf(sx - usedSx[uix]) < needW && (sy - myTop) < (usedSy[uix] + usedBot[uix] + U(2)) && (sy + myBot) > (usedSy[uix] - usedTop[uix] - U(2))) {
					float upY = usedSy[uix] - usedTop[uix] - myBot - U(3);
					if (upY >= yMin) sy = upY;
					else sx += (sx <= usedSx[uix]) ? -(needW - fabsf(sx - usedSx[uix]) + U(2)) : (needW - fabsf(sx - usedSx[uix]) + U(2));
					if (sx < xMin) sx = xMin;
					if (sx > xMax) sx = xMax;
					if (sy < yMin) sy = yMin;
					if (sy > yMax) sy = yMax;
					moved = TRUE;
				}
			}
			if (!moved) break;
		}
		if (usedN < MAX_UNITS) { usedSx[usedN] = sx; usedSy[usedN] = sy; usedTop[usedN] = myTop; usedBot[usedN] = myBot; usedN++; }
		if (barBn < 48) {
			barBx[barBn] = sx - bw * .5f - U(20);
			barBy[barBn] = sy - myTop - U(4);
			barBw[barBn] = bw + U(40);
			barBh[barBn] = myTop + myBot + U(8);
			barBn++;
		}
		if (showLinkTag) {
			const wchar_t* ltxt = TT(TX_MK_LINK);
			float lfs = U(12);
			float lpw = max(U(20), m_r.TextWidth(ltxt, lfs, 1) + U(8));
			float lph = U(16);
			float lpy = sy - lph - U(3);
			m_r.HudRect(sx - lpw * .5f, lpy, lpw, lph, RGBA8(8, 36, 34, 224));
			m_r.HudFrame(sx - lpw * .5f, lpy, lpw, lph, 1.f, RGBA8(110, 235, 210, 220));
			m_r.HudText(ltxt, sx, lpy + lph * .5f, lfs, RGBA8(175, 255, 232), 1, 1);
		}
		float frac = u.hpShow / max(1, u.ch.stat[S_HP]);
		DWORD col = !u.alive ? RGBA8(150, 150, 160) : (u.team == TEAM_PLAYER ? RGBA8(80, 220, 120) : FoeBarCol(u));
		m_r.HudRect(sx - bw * .5f - 1, sy - 1, bw + 2, U(6), fadeA(RGBA8(8, 8, 12, 200)));
		m_r.HudRect(sx - bw * .5f, sy, bw * Clampf(frac, 0, 1), U(4), fadeA(col));
		if (UnitIsLucky(u) && u.alive)
			m_r.HudText(L"☆", sx - bw * .5f - U(2), sy - U(1), U(11), fadeA(RGBA8(80, 235, 255)), 2, 0, 1, fade);
		else if (UnitIsHumanFoe(u) && u.alive)
			m_r.HudText(UnitFoeMark(u), sx - bw * .5f - U(2), sy - U(1), U(11), fadeA(RGBA8(220, 140, 255)), 2, 0, 1, fade);
		if (showDist) {
			wchar_t dlab[24];
			swprintf_s(dlab, L"%d%s", cells, LangPick14(L"マス", L"", L"", L"", L"", L"", L"", L"", L"", L"", L"", L"", L"", L""));
			m_r.HudText(dlab, sx, sy - U(8), U(9), RGBA8(255, 236, 200), 1, 0, 1, fade);
		}
		if (i >= 0 && i < MAX_UNITS && aimMark[i] && aimTotal > 0) {
			wchar_t nb[8];
			swprintf_s(nb, L"%d", aimTotal);
			float bs = U(16);
			float bx = sx + bw * .5f + U(3);
			if (bx + bs > m_hud.orderX - U(2)) bx = sx - bw * .5f - bs - U(3);
			m_r.HudRect(bx, sy - U(2), bs, bs, fadeA(RGBA8(28, 16, 6, 235)));
			m_r.HudFrame(bx, sy - U(2), bs, bs, 1.f, fadeA(RGBA8(255, 214, 90)));
			m_r.HudText(nb, bx + bs * .5f, sy - U(2) + bs * .5f, U(11), fadeA(RGBA8(255, 236, 160)), 1, 1, 1, fade);
		}
		if (u.ch.stat[S_MP] > 0) {
			float mf = (float)u.mp / max(1, u.ch.stat[S_MP]);
			m_r.HudRect(sx - bw * .5f - 1, sy + U(5), bw + 2, U(4), fadeA(RGBA8(8, 8, 12, 200)));
			m_r.HudRect(sx - bw * .5f, sy + U(6), bw * Clampf(mf, 0, 1), U(3), fadeA(u.alive ? RGBA8(80, 150, 255) : RGBA8(90, 100, 120)));
		}
		{
			float cf = (float)u.cp / (float)CP_MAX;
			float cy = sy + (u.ch.stat[S_MP] > 0 ? U(10) : U(5));
			m_r.HudRect(sx - bw * .5f - 1, cy, bw + 2, U(4), fadeA(RGBA8(8, 8, 12, 200)));
			m_r.HudRect(sx - bw * .5f, cy + 1, bw * Clampf(cf, 0, 1), U(3), fadeA(u.cp >= 100 ? RGBA8(255, 210, 70) : RGBA8(210, 160, 50)));
		}
		// カットシーンでも異常アイコンは出す。行動中は着弾前の m_visAil（予測で先に変わらない）。
		{
			VisAil vi = (m_phase == PH_ACTION) ? m_visAil[i] : VisAil{};
			if (m_phase != PH_ACTION) {
				vi.poison = u.poison; vi.slow = u.slow; vi.defDown = u.defDown;
				vi.sleep = u.sleep; vi.confuse = u.confuse; vi.stun = u.stun; vi.freeze = u.freeze;
				vi.burn = u.burn; vi.bleed = u.bleed; vi.blind = u.blind; vi.silence = u.silence;
			}
		if (u.alive && (vi.sleep > 0 || vi.confuse > 0 || vi.stun > 0 || vi.poison > 0 || vi.slow > 0 || vi.defDown > 0 || vi.freeze > 0 || vi.burn > 0 || vi.bleed > 0 || vi.blind > 0 || vi.silence > 0)) {
			int kinds[12], efs[12], nk = 0;
			if (vi.sleep > 0) { kinds[nk] = 0; efs[nk++] = EF_SLEEP; }
			if (vi.confuse > 0) { kinds[nk] = 1; efs[nk++] = EF_CONFUSE; }
			if (vi.stun > 0) { kinds[nk] = 2; efs[nk++] = EF_STUN; }
			if (vi.poison > 0) { kinds[nk] = 3; efs[nk++] = EF_POISON; }
			if (vi.slow > 0) { kinds[nk] = 4; efs[nk++] = EF_SLOW; }
			if (vi.defDown > 0) { kinds[nk] = 5; efs[nk++] = EF_DEFDOWN; }
			if (vi.freeze > 0) { kinds[nk] = 6; efs[nk++] = EF_FREEZE; }
			if (vi.burn > 0) { kinds[nk] = 7; efs[nk++] = EF_BURN; }
			if (vi.bleed > 0) { kinds[nk] = 8; efs[nk++] = EF_BLEED; }
			if (vi.blind > 0) { kinds[nk] = 9; efs[nk++] = EF_BLIND; }
			if (vi.silence > 0) { kinds[nk] = 10; efs[nk++] = EF_SILENCE; }
			float s = U(26);
			float gap = s + U(4);
			float x0 = sx - (nk - 1) * gap * .5f;
			float y0 = sy - U(42);
			for (int k = 0; k < nk; k++) {
				float ix = x0 + k * gap;
				DrawAilment(m_r, kinds[k], ix, y0, s, m_time + i * 0.13f + k);
				float plate = s * 1.25f;
				if (m_mouseSeen && Hit(ix - plate * .5f, y0 - plate * .5f, plate, plate))
					m_r.HudText(EffectWord(efs[k]), ix, y0 - s * 0.95f, U(12), RGBA8(255, 255, 255), 1, 1);
			}
		}
		} // vis ail block
	}
	if (m_phase == PH_P_SKILLTARGET && m_cmdSkill >= 0 && m_cursorValid && m_cur >= 0) {
		const SkillDef& sd = SkillInfo(m_cmdSkill);
		const Unit& atk = m_b.u[m_cur];
		wchar_t count[48] = L"";
		BOOL inRange = CursorInAttackRange();
		BOOL showCount = inRange && sd.area > 0;
		if (showCount) {
			int tg[MAX_UNITS];
			int nt = SkillTargets(m_b, m_cur, m_cmdSkill, m_cx, m_cz, tg, MAX_UNITS);
			swprintf_s(count, L"%s %d", TT(TX_BT_AOEN), nt);
		}
		wchar_t tags[10][48];
		int nt = 0;
		int def = m_b.UnitAt(m_cx, m_cz, m_cLayer);
		BOOL hostile = def >= 0 && m_b.u[def].alive && m_b.u[def].team != atk.team && sd.kind != SK_HEAL && sd.kind != SK_BUFF;
		if (hostile && CanTarget(m_cur, def, m_cmdSkill)) {
			Forecast f;
			CalcForecast(m_b, m_cur, def, m_cmdSkill, f);
			const Unit& d = m_b.u[def];
			swprintf_s(tags[nt++], L"%s %+d%%", TT(f.face == 2 ? TX_BT_FACE_BACK : (f.face == 1 ? TX_BT_FACE_SIDE : TX_BT_FACE_FRONT)), f.face == 2 ? 25 : (f.face == 1 ? 10 : -10));
			if (f.tri > 0) wcscpy_s(tags[nt++], TT(TX_BT_TRI_ADV));
			if (f.tri < 0) wcscpy_s(tags[nt++], TT(TX_BT_TRI_DIS));
			if (f.bowFly) wcscpy_s(tags[nt++], TT(TX_BT_BOWFLY));
			if (f.weak > 0) {
				swprintf_s(tags[nt], L"%s ×%d", WeakLabel(), f.weak >= 2 ? 4 : 2);
				nt++;
			}
			int hs = BattleHeightSteps(m_b, atk.x, atk.z, d.x, d.z);
			if (hs > 0) wcscpy_s(tags[nt++], TT(TX_HIGH));
			else if (hs < 0) wcscpy_s(tags[nt++], TT(TX_LOW));
			{
				const wchar_t* ew = EffectWord(sd.effect);
				if (ew && nt < 10) {
					if (UnitResistsEffect(d, sd.effect))
						wcscpy_s(tags[nt++], LangPick14(L"無効", L"Blocked", L"Bloqué", L"Annullato", L"Anulado", L"무효", L"无效", L"مُبطل", L"Блок", L"Geblockt", L"Anulado", L"Geblokkeerd", L"Zablokowane", L"Geçersiz"));
					else wcscpy_s(tags[nt++], ew);
				}
			}
			if (f.follow > 0 && nt < 10) {
				swprintf_s(tags[nt], L"%s ×%d", TT(TX_BT_FOLLOW), f.follow);
				nt++;
			}
			if (nt < 10 && d.hp > 0 && ((long long)f.dmg >= (long long)d.hp * 2 || (f.hits > 1 && f.dmg >= d.hp)))
				wcscpy_s(tags[nt++], TT(TX_BT_OVERKILL));
		}
		wchar_t lines[2][160];
		lines[0][0] = lines[1][0] = 0;
		int nLine = 0;
		float tagPx = U(13);
		float maxW = U(340);
		for (int i = 0; i < nt; i++) {
			wchar_t trial[160];
			if (nLine == 0 && !lines[0][0]) wcscpy_s(trial, tags[i]);
			else swprintf_s(trial, L"%s  %s", lines[nLine], tags[i]);
			if (lines[nLine][0] && m_r.TextWidth(trial, tagPx, 0) > maxW && nLine < 1) {
				nLine = 1;
				wcscpy_s(lines[1], tags[i]);
			} else wcscpy_s(lines[nLine], trial);
		}
		if (lines[0][0]) nLine++;
		if (inRange && (showCount || nLine > 0)) {
			aimHold = 1;
			wcscpy_s(aimCount, count);
			aimTagN = 0;
			if (nLine > 0 && lines[0][0]) { wcscpy_s(aimTag[0], lines[0]); aimTagN = 1; }
			if (nLine > 1 && lines[1][0]) { wcscpy_s(aimTag[1], lines[1]); aimTagN = 2; }
			V3 tagP = v3(m_cx + .5f, m_b.map.WalkY(m_cx, m_cz, m_cLayer) + 0.15f, m_cz + .5f);
			if (!m_r.ProjectToScreen(tagP, aimSx, aimSy)) { aimSx = m_w * .5f; aimSy = m_h * .45f; }
		}
	}
	if (m_b.nUnits > 0) DrawTurnOrder();
	else m_orderBottom = U(14);
	int totalL = m_r.MinimapLayers();
	if (totalL < 1) totalL = 1;
	if (totalL > LAY_N) totalL = LAY_N;
	// 同時表示は既存通り最大 3 レイヤー。4〜5 レイヤーある立体スパイラルマップでは現在の m_cLayer を中心に 3 層をスライド表示する。
	int nMap = totalL > 3 ? 3 : totalL;
	int baseL = (totalL > 3) ? Clampi(m_cLayer - 1, 0, totalL - 3) : 0;
	float mapGap = max(3.f, U(8));
	float mapTop = m_orderBottom + max(6.f, U(8));
	float mapBot = (float)m_h - m_hud.margin;
	float mapRoom = mapBot - mapTop;
	float ms = min(m_hud.orderW, U(nMap >= 3 ? 112.f : (nMap == 2 ? 150.f : 220.f)));
	if (nMap * ms + (nMap - 1) * mapGap > mapRoom)
		ms = (mapRoom - (nMap - 1) * mapGap) / (float)nMap;
	if (ms < 4.f) ms = 4.f;
	if (ms > m_hud.orderW) ms = m_hud.orderW;
	float miniStep = ms + mapGap;
	float stack = nMap * ms + (nMap - 1) * mapGap;
	float miniTop = mapBot - stack;
	if (miniTop < mapTop) miniTop = mapTop;
	float miniLeft = m_hud.orderX + max(0.f, (m_hud.orderW - ms) * .5f);
	m_miniHitN = nMap;
	for (int i = 0; i < nMap; i++) {
		float my = miniTop + (nMap - 1 - i) * miniStep;
		m_miniX[i] = miniLeft - U(6);
		m_miniY[i] = my - U(6);
		m_miniS[i] = ms + U(12);
		DrawMinimap(miniLeft, my, ms, baseL + i);
	}
	{
		int band = MapSpiralBand(m_b.map);
		int tx = band == 0 ? TX_MAP_NORM : (band == 1 ? TX_MAP_SP_S : (band == 2 ? TX_MAP_SP_M : TX_MAP_SP_L));
		float ly = miniTop - U(16);
		if (ly < mapTop) ly = miniTop + U(2);
		m_r.HudText(TT(tx), miniLeft + ms * .5f, ly + U(7), FitTextPx(TT(tx), ms, U(12), 1), RGBA8(220, 232, 255), 1, 1);
	}
	float gap = max(6.f, U(12));
	float panelX = m_hud.margin;
	float panelTop = m_hud.panelTop;
	float room = m_hud.col - gap - panelX;
	if (room < 48.f) room = max(32.f, m_hud.col - panelX - 4.f);
	float panelW = min(U(460.f), max(min(U(220.f), room), room * .46f));
	if (panelW > room - gap) panelW = max(40.f, room - gap);
	if (panelW > room) panelW = room;
	float logX = panelX + panelW + gap;
	float logW = m_hud.col - gap - logX;
	if (logW < 48.f) {
		panelW = max(40.f, room * 0.55f);
		logX = panelX + panelW + gap;
		logW = max(32.f, m_hud.col - gap - logX);
	}
	float logTop = m_hud.logTop;
	float logH = m_hud.logH;
	float cardX = 0, cardY = 0, cardW = 0, cardH = 0;
	float hovX = 0, hovY = 0, hovW = 0, hovH = 0;
	if (m_cur >= 0 && m_phase != PH_OVER && m_phase != PH_INTRO && (m_b.u[m_cur].alive || m_b.u[m_cur].team == TEAM_PLAYER)) DrawUnitPanel(m_b.u[m_cur], panelX, panelTop, panelW, TRUE, &cardX, &cardY, &cardW, &cardH);
	float hoverTop = -1.f;
	if (m_hoverUnit >= 0 && m_hoverUnit != m_cur && m_phase != PH_ACTION && (m_b.u[m_hoverUnit].alive || m_b.u[m_hoverUnit].team == TEAM_PLAYER)) {
		float hw = min(U(360.f), max(U(220.f), logW));
		float roomH = logTop - gap - (m_hud.stageB + 4.f);
		if (roomH < U(80)) roomH = U(80);
		float hh = FitCardH(m_r, &m_b.u[m_hoverUnit], hw, FALSE, U(78), U(30), U(132), U(12), roomH, NULL);
		float hy = logTop - gap - hh;
		float hx = logX;
		BOOL besideParty = FALSE;
		if (hy < m_hud.partyB && hx < m_hud.partyR) {
			float alt = m_hud.partyR + gap;
			if (alt + hw <= m_hud.col - 4.f) { hx = alt; besideParty = TRUE; }
		}
		if (!besideParty && hy < m_hud.partyB) {
			float top = m_hud.partyB + 4.f;
			float bot = logTop - gap;
			if (bot - top >= U(88)) hy = top;
		}
		if (hy < m_hud.stageB + 4.f && hx < m_hud.stageR) hy = m_hud.stageB + 4.f;
		if (hy + U(80) > logTop - gap) hy = logTop - gap - U(80);
		if (hy < 4.f) hy = 4.f;
		hoverTop = hy;
		DrawUnitPanel(m_b.u[m_hoverUnit], hx, hy, hw, FALSE, &hovX, &hovY, &hovW, &hovH);
	}
	DrawBattleLog(logX, logTop, logW, logH);
	if (m_seqCut && m_cutStage == 4) DrawCutInUi();
	// 地形情報
	float terrX = 0, terrY = 0, terrW = 0, terrH = 0;
	if (m_cursorValid && (m_phase == PH_P_MOVE || m_phase == PH_P_TARGET || m_phase == PH_P_SKILLTARGET)) {
		const Cell& c = m_b.map.At(m_cx, m_cz);
		int useL = (m_cLayer >= 0 && LayerOn(c, m_cLayer)) ? m_cLayer : 0;
		int curTr = LayerTr(c, useL);
		int curHt = LayerHt(c, useL);
		const TerrainDef& td = TerrainInfo(curTr);
		wchar_t l[128];
		const wchar_t* gm = L"";
		if (c.gimm == GM_HEAL) gm = TT(TX_GM_HEAL);
		else if (c.gimm == GM_MIGHT) gm = TT(TX_GM_MIGHT);
		else if (c.gimm == GM_WARP) gm = TT(TX_GM_WARP);
		else if (c.gimm == GM_CHEST) gm = TT(TX_GM_CHEST);
		else if (c.gimm == GM_LEVER) gm = TT(TX_GM_LEVER);
		else if (c.gimm == GM_FENCE) gm = TT(TX_GM_FENCE);
		else if (c.gimm == GM_DROP) gm = TT(TX_GM_DROP);
		if (c.gimm == GM_WARP)
			swprintf_s(l, L"%s  %s  %s %d", TT(TX_BT_TERRAIN), TT(td.nameTx), gm, (int)c.gparam + 1);
		else if (c.gimm)
			swprintf_s(l, L"%s  %s  %s", TT(TX_BT_TERRAIN), TT(td.nameTx), gm);
		else if (m_cur >= 0 && CanTerrace(m_b, m_cur, m_cx, m_cz)) {
			int kind = TerraceKind(m_b, m_cur, m_cx, m_cz);
			swprintf_s(l, L"%s  %s  H%d   %s", TT(TX_BT_TERRAIN), TT(td.nameTx), curHt, TerraceLabel(kind == 1, kind == 2));
		}
		else if (curTr == T_WATER && c.gimm == GM_NONE && c.gparam > 0 && c.gparam <= 4)
			swprintf_s(l, L"%s  %s  %s %d  H%d", TT(TX_BT_TERRAIN), TT(td.nameTx), TT(TX_BT_DEPTH), (int)c.gparam, curHt);
		else if (c.prop == PK_MOUNT && (c.gparam & 15) >= 1 && (c.gparam & 15) <= 3)
			swprintf_s(l, L"%s  %s  %dx%d  H%d", TT(TX_BT_TERRAIN), TT(td.nameTx), (int)(c.gparam & 15), (int)((c.gparam >> 4) & 15), curHt);
		else if (curTr == T_LAVA)
			swprintf_s(l, L"%s  %s  %s%d  HP-12%%  H%d", TT(TX_BT_TERRAIN), TT(td.nameTx), TT(StatNameTx(S_MOV)), td.costFoot, curHt);
		else if (td.costFoot < 99)
			swprintf_s(l, L"%s  %s  %s+%d%%  AVO+%d%%  H%d  %s%d", TT(TX_BT_TERRAIN), TT(td.nameTx), TT(TX_ST_DEF), td.defPct, td.avoPct, curHt, TT(StatNameTx(S_MOV)), td.costFoot);
		else
			swprintf_s(l, L"%s  %s  %s+%d%%  AVO+%d%%  H%d", TT(TX_BT_TERRAIN), TT(td.nameTx), TT(TX_ST_DEF), td.defPct, td.avoPct, curHt);
		float tw = m_r.TextWidth(l, U(13), 0) + U(24);
		float ty = logTop - U(34);
		if (hoverTop >= 0.f) ty = hoverTop - U(34);
		if (ty < 4.f) ty = 4.f;
		if (hoverTop >= 0.f && ty + U(32) > hoverTop - 2.f) ty = -1.f;
		float tx = m_hud.col - gap - tw;
		if (tx < panelX + panelW + 4.f && ty + U(32) > panelTop) tx = panelX + panelW + 4.f;
		if (tx < panelX) { tx = panelX; tw = max(40.f, m_hud.col - gap - tx); }
		if (ty >= 0.f && tx + 40.f < m_hud.col) {
			if (tx + tw > m_hud.col - 4.f) tw = m_hud.col - 4.f - tx;
			terrX = tx; terrY = ty; terrW = tw; terrH = U(30);
			m_r.HudPanel(tx, ty, tw, U(30), RGBA8(16, 20, 36, 210), RGBA8(150, 128, 86));
			m_r.HudText(l, tx + U(12), ty + U(15), FitTextPx(l, tw - U(20), U(13), 0), RGBA8(236, 236, 240), 0, 0);
		}
	}
	if (partyLook >= 0 && !m_statOpen) {
		float pw = min(U(640.f), (float)m_w - U(40));
		float ph = min(U(520.f), (float)m_h - U(40));
		float px = ((float)m_w - pw) * .5f, py = ((float)m_h - ph) * .5f;
		if (m_click && m_clickX >= px && m_clickY >= py && m_clickX < px + pw && m_clickY < py + ph) m_click = FALSE;
	}
	float fx = 0, fy = 0, fw = 0, fh = 0;
	if (m_phase == PH_P_TARGET || m_phase == PH_P_SKILLTARGET) DrawForecast(&fx, &fy, &fw, &fh);
	if (m_phase == PH_P_CMD || m_phase == PH_P_SKILLS || m_phase == PH_P_ITEM || m_phase == PH_P_SUMMON) DrawCommandMenu();
	if (m_phase == PH_P_SKILLTARGET && m_cur >= 0 && IsFormSkill(m_cmdSkill)) {
		int tx = m_b.u[m_cur].x, tz = m_b.u[m_cur].z;
		if (m_cursorValid) { tx = m_cx; tz = m_cz; }
		DrawFormGuide(m_cmdSkill, tx, tz, 0, 0, 0, 0);
	}
	if (m_statOpen && m_phase != PH_ACTION && m_phase != PH_MOVING && m_phase != PH_E_MOVE && m_phase != PH_INTRO && m_phase != PH_OVER && m_phase != PH_LEVELUP) DrawBattleStatus(TRUE);
	if (m_phase == PH_LEVELUP) DrawLevelUp();
	// ヒント。枠に収まる行数だけ描き、単語の途中では切らない。
	float hintX = 0, hintY = 0, hintW = 0, hintH = 0;
	{
		int tx = -1;
		switch (m_phase) {
		case PH_P_MOVE: tx = TX_BT_HINT_MOVE; break;
		case PH_P_CMD: case PH_P_SKILLS: case PH_P_SUMMON: tx = TX_BT_HINT_CMD; break;
		case PH_P_TARGET: tx = TX_BT_HINT_TARGET; break;
		case PH_P_SHOVE: tx = TX_BT_SHOVE; break;
		case PH_P_SKILLTARGET: tx = TX_BT_HINT_SKILL; break;
		case PH_E_SHOW: case PH_E_MOVE: tx = TX_BT_HINT_ENEMY; break;
		case PH_ACTION: if (m_cur >= 0 && m_b.u[m_cur].team == TEAM_ENEMY) tx = TX_BT_HINT_ENEMY; break;
		default: break;
		}
		if (tx >= 0) {
			const wchar_t* hs = TT(tx);
			BOOL keys = (m_phase == PH_P_MOVE || m_phase == PH_P_TARGET || m_phase == PH_P_SKILLTARGET || m_phase == PH_P_SHOVE);
			float leftBound = partyRight + U(16);
			float rightBound = m_hud.col - U(8);
			float y = m_hud.stageB + U(8);
			if (fh > 1.f) {
				float leftRoom = fx - U(8) - leftBound;
				float rightRoom = rightBound - (fx + fw + U(8));
				if (rightRoom >= leftRoom && rightRoom > U(180)) leftBound = fx + fw + U(8);
				else if (leftRoom > U(180)) rightBound = fx - U(8);
				else y = max(y, fy + fh + U(8));
			}
			float room = max(U(160.f), rightBound - leftBound);
			float want = m_r.TextWidth(hs, U(16), 1) + U(36);
			if (keys) want = max(want, min(U(720.f), room));
			float tw = min(want, room);
			float tx0 = leftBound + max(0.f, (room - tw) * .5f);
			float unitTop = m_hud.panelTop;
			if (room < U(280) && partyBottom + U(80) < unitTop) {
				tw = min(want, max(U(240.f), (float)m_w - partyRight - U(36)));
				tx0 = partyRight + U(16);
				y = max(y, partyBottom + U(8));
			}
			float inner = tw - U(24);
			if (inner < 40.f) inner = 40.f;
			float limitB = unitTop - U(6);
			if (m_hud.logTop > 8.f && m_hud.logTop - U(6) < limitB) limitB = m_hud.logTop - U(6);
			float pxT = U(15);
			float pxK = U(12);
			wchar_t titleL[6][180], keyL[8][180];
			int nT = 0, nK = 0;
			float textH = 0, keysH = 0, th = 0, top = 0;
			for (int attempt = 0; attempt < 4; attempt++) {
				nT = WrapSpaceLines(m_r, hs, inner, pxT, titleL, 6);
				nK = keys ? WrapSpaceLines(m_r, TT(TX_BT_HINT_KEYS), inner, pxK, keyL, 8) : 0;
				if (nT < 1) nT = 1;
				float tLine = pxT * 1.7f + 4.f;
				float kLine = pxK * 1.7f + 4.f;
				textH = nT * tLine;
				keysH = nK > 0 ? nK * kLine + U(4) : 0;
				top = y;
				th = textH + keysH + U(12);
				if (top + th <= limitB || (pxT <= U(11) && pxK <= U(9))) break;
				pxT *= 0.88f;
				pxK *= 0.88f;
			}
			if (top + th > limitB) th = max(U(28), limitB - top);
			m_r.HudPanel(tx0, top, tw, th, RGBA8(16, 20, 36, 200), RGBA8(150, 128, 86));
			hintX = tx0; hintY = top; hintW = tw; hintH = th;
			float tLine = pxT * 1.7f + 4.f;
			float kLine = pxK * 1.7f + 4.f;
			float ly = top + U(4);
			for (int i = 0; i < nT; i++) {
				if (ly + tLine > top + th - U(2)) break;
				const wchar_t* ln = titleL[i][0] ? titleL[i] : hs;
				m_r.HudText(ln, tx0 + U(12), ly + tLine * .5f, FitTextPx(ln, inner, pxT, 1), RGBA8(255, 255, 255), 0, 1);
				ly += tLine;
			}
			if (nK > 0) ly += U(2);
			for (int i = 0; i < nK; i++) {
				if (ly + kLine > top + th - U(2)) break;
				m_r.HudText(keyL[i], tx0 + U(12), ly + kLine * .5f, FitTextPx(keyL[i], inner, pxK, 0), RGBA8(210, 210, 220), 0, 0);
				ly += kLine;
			}
		}
	}
	// 連携パネルはヒント帯・予測・カード・ログ・地形バーを避けて配置し、一切の文字被りを防ぐ
	float linkX = 0, linkY = 0, linkW = 0, linkH = 0;
	{
		int lk[MAX_PARTY];
		int ln = 0;
		for (int i = 0; i < m_b.nUnits && ln < MAX_PARTY; i++)
			if (i < MAX_UNITS && linkMark[i] && m_b.u[i].team == TEAM_PLAYER && m_b.u[i].alive) lk[ln++] = i;
		for (int a = 1; a < ln; a++) {
			int v = lk[a];
			unsigned __int64 lv = CharTrueLv(m_b.u[v].ch);
			int b = a;
			while (b > 0 && CharTrueLv(m_b.u[lk[b - 1]].ch) > lv) { lk[b] = lk[b - 1]; b--; }
			lk[b] = v;
		}
		if (ln > 0) {
			float minX = partyRight + U(8);
			float maxX = m_hud.col - U(8);
			float availW = maxX - minX;
			if (availW >= U(150)) {
				auto xHits = [](float ax, float aw, float bx, float bw) -> BOOL {
					return bw > 1.f && ax < bx + bw + 2.f && ax + aw > bx - 2.f;
				};
				auto calcSlot = [&](float cx, float cw, float& outY, float& outBot) {
					float y0 = m_hud.partyT;
					if (hintH > 1.f && xHits(cx, cw, hintX, hintW)) y0 = max(y0, hintY + hintH + U(6));
					if (fh > 1.f && xHits(cx, cw, fx, fw)) y0 = max(y0, fy + fh + U(6));
					float b0 = (float)m_h - U(8);
					if (cardH > 1.f && xHits(cx, cw, cardX, cardW)) b0 = min(b0, cardY - U(6));
					if (hovH > 1.f && xHits(cx, cw, hovX, hovW)) b0 = min(b0, hovY - U(6));
					if (logH > 1.f && xHits(cx, cw, logX, logW)) b0 = min(b0, logTop - U(6));
					if (terrH > 1.f && xHits(cx, cw, terrX, terrW)) b0 = min(b0, terrY - U(6));
					outY = y0;
					outBot = b0;
				};
				float wantH = U(20) + U(18) * (float)ln + U(4);
				float bestX = minX, bestW = min(U(300.f), availW), bestY = m_hud.partyT, bestRoom = -1.f;
				auto trySlot = [&](float cx, float cw) {
					if (cw < U(150)) return;
					if (cx < minX) cx = minX;
					if (cx + cw > maxX) cw = maxX - cx;
					if (cw < U(150)) return;
					float y0, b0;
					calcSlot(cx, cw, y0, b0);
					float rm = b0 - y0;
					if (bestRoom < 0.f || (bestRoom < wantH && rm > bestRoom + 1.f)) {
						bestRoom = rm; bestX = cx; bestW = cw; bestY = y0;
					}
				};
				// 候補1: 左寄り（パーティ欄のすぐ右・ヒント帯の下）
				trySlot(minX, min(U(300.f), availW));
				// 候補2: 予測パネルの左側または右側
				if (fh > 1.f) {
					float leftRoomW = fx - U(8) - minX;
					if (leftRoomW >= U(160)) trySlot(minX, min(U(300.f), leftRoomW));
					float rightX = fx + fw + U(8);
					if (maxX - rightX >= U(160)) trySlot(rightX, min(U(300.f), maxX - rightX));
				}
				// 候補3: 右寄り（ホバーカードと干渉しにくい側）
				if (availW >= U(220)) {
					float rw = min(U(300.f), availW);
					trySlot(maxX - rw, rw);
				}
				float lx = bestX, lw = bestW, ly = bestY;
				float maxH = bestRoom;
				if (maxH >= U(38)) {
					float headH = U(20);
					float rh = U(18);
					float needH = headH + rh * (float)ln + U(4);
					if (needH > maxH) {
						float shrink = (maxH - headH - U(4)) / (float)ln;
						rh = Clampf(shrink, U(13.5f), U(18.f));
					}
					int fit = (int)((maxH - headH - U(2)) / rh);
					if (fit > ln) fit = ln;
					if (fit < 1) fit = 1;
					float lh = min(maxH, headH + rh * (float)fit + U(4));
					linkX = lx; linkY = ly; linkW = lw; linkH = lh;
					m_r.HudRect(lx, ly, lw, lh, RGBA8(8, 28, 28, 224));
					m_r.HudFrame(lx, ly, lw, lh, 1.f, RGBA8(120, 220, 200, 220));
					const wchar_t* hd = LangPick14(L"連携", L"Link", L"Lien", L"Legame", L"Enlace", L"연계", L"连携", L"ربط", L"Связь", L"Verbund", L"Elo", L"Schakel", L"Więź", L"Bağ");
					m_r.HudText(hd, lx + U(6), ly + headH * .5f, U(12), RGBA8(170, 255, 230), 0, 1);
					float lineFs = min(U(12.f), rh * 0.72f);
					for (int k = 0; k < fit; k++) {
						const Unit& lu = m_b.u[lk[k]];
						wchar_t nm[40], line[128];
						UnitTitle(lu, nm, 40);
						unsigned __int64 tlv; int showExp, showNeed, leftExp;
						CharExpView(lu.ch, tlv, showExp, showNeed, leftExp);
						swprintf_s(line, L"%s  %s%s  %s/%s  %s%s", nm, TT(TX_MISC_LV), TacNumU64(tlv), TacNum(showExp), TacNum(showNeed), TT(TX_EXP_LEFT), TacNum(leftExp));
						m_r.HudText(line, lx + U(6), ly + headH + k * rh + rh * 0.5f, FitTextPx(line, lw - U(12), lineFs, 0), RGBA8(220, 245, 240), 0, 0);
					}
				}
			}
		}
	}
	if (aimHold && (aimCount[0] || aimTagN > 0)) {
		float pxC = U(14), pxG = U(12);
		float lineC = pxC * 1.7f + 4.f;
		float lineG = pxG * 1.7f + 4.f;
		float chipW = aimCount[0] ? m_r.TextWidth(aimCount, pxC, 1) + U(28) : U(40);
		for (int i = 0; i < aimTagN; i++) {
			float lw = m_r.TextWidth(aimTag[i], pxG, 0) + U(28);
			if (lw > chipW) chipW = lw;
		}
		if (chipW > U(360)) chipW = U(360);
		float chipH = U(8) + (aimCount[0] ? lineC : 0) + aimTagN * lineG;
		struct Box { float x, y, w, h; };
		Box blk[64];
		int nb = 0;
		auto addB = [&](float x, float y, float w, float h) {
			if (w > 2.f && h > 2.f && nb < 64) blk[nb++] = { x, y, w, h };
		};
		addB(m_hud.orderX, m_hud.margin, m_hud.orderW, max(0.f, m_orderBottom - m_hud.margin));
		addB(0, 0, m_hud.stageR, m_hud.stageB);
		addB(m_hud.margin, m_hud.partyT, max(0.f, m_hud.partyR - m_hud.margin), max(0.f, m_hud.partyB - m_hud.partyT));
		addB(panelX, panelTop, panelW, max(0.f, (float)m_h - panelTop));
		addB(cardX - U(6), cardY - U(6), cardW + U(12), cardH + U(12));
		addB(hovX - U(6), hovY - U(6), hovW + U(12), hovH + U(12));
		addB(logX, logTop, logW, logH);
		addB(fx, fy, fw, fh);
		addB(hintX, hintY, hintW, hintH);
		addB(linkX, linkY, linkW, linkH);
		addB(terrX, terrY, terrW, terrH);
		addB(miniLeft, miniTop, ms, (float)nMap * miniStep);
		addB(aimSx - U(22), aimSy - U(22), U(44), U(44));
		for (int i = 0; i < barBn; i++) addB(barBx[i], barBy[i], barBw[i], barBh[i]);
		auto hitArea = [&](float x, float y, float w, float h) -> float {
			float a = 0.f;
			if (x < 2.f) a += (2.f - x) * h;
			if (y < 2.f) a += (2.f - y) * w;
			if (x + w > (float)m_w - 2.f) a += (x + w - ((float)m_w - 2.f)) * h;
			if (y + h > (float)m_h - 2.f) a += (y + h - ((float)m_h - 2.f)) * w;
			for (int i = 0; i < nb; i++) {
				float x0 = x > blk[i].x ? x : blk[i].x;
				float y0 = y > blk[i].y ? y : blk[i].y;
				float x1 = x + w < blk[i].x + blk[i].w ? x + w : blk[i].x + blk[i].w;
				float y1 = y + h < blk[i].y + blk[i].h ? y + h : blk[i].y + blk[i].h;
				if (x1 > x0 && y1 > y0) a += (x1 - x0) * (y1 - y0);
			}
			return a;
		};
		float gap = U(14);
		auto fits = [&](float x, float y) -> BOOL {
			if (x < 2.f || y < 2.f || x + chipW > (float)m_w - 2.f || y + chipH > (float)m_h - 2.f) return FALSE;
			return hitArea(x, y, chipW, chipH) <= 0.5f;
		};
		BOOL found = FALSE;
		float px = 2.f, py = 2.f;
		float bestD = 1e12f;
		auto consider = [&](float x, float y) {
			if (!fits(x, y)) return;
			float dx = (x + chipW * .5f) - aimSx;
			float dy = (y + chipH * .5f) - aimSy;
			float d = dx * dx + dy * dy;
			if (d < bestD) { bestD = d; px = x; py = y; found = TRUE; }
		};
		for (int ring = 1; ring <= 18; ring++) {
			float dist = gap + U(18.f) * (float)ring;
			for (int k = 0; k < 8; k++) {
				float ang = (float)k * 0.78539816f;
				float cx = aimSx + cosf(ang) * dist - chipW * .5f;
				float cy = aimSy + sinf(ang) * dist - chipH * .5f;
				consider(cx, cy);
			}
			if (found) break;
		}
		if (!found) {
			float step = max(10.f, U(14));
			for (float y = 2.f; y + chipH < (float)m_h - 2.f; y += step)
				for (float x = 2.f; x + chipW < (float)m_w - 2.f; x += step)
					consider(x, y);
		}
		if (!found) { px = 2.f; py = 2.f; }
		m_r.HudPanel(px, py, chipW, chipH, RGBA8(16, 18, 28, 220), RGBA8(255, 200, 90));
		float ly = py + U(3);
		if (aimCount[0]) {
			int nShown = 0;
			const wchar_t* p = aimCount;
			while (*p && (*p < L'0' || *p > L'9')) p++;
			nShown = _wtoi(p);
			m_r.HudText(aimCount, px + chipW * .5f, ly + lineC * .5f, FitTextPx(aimCount, chipW - U(12), pxC, 1), nShown > 0 ? RGBA8(255, 230, 120) : RGBA8(255, 150, 130), 1, 1);
			ly += lineC;
		}
		for (int i = 0; i < aimTagN; i++) {
			m_r.HudText(aimTag[i], px + chipW * .5f, ly + lineG * .5f, FitTextPx(aimTag[i], chipW - U(12), pxG, 0), RGBA8(255, 230, 170), 1, 0);
			ly += lineG;
		}
	}
	if (m_phase == PH_INTRO && m_surveyN >= 2 && m_phaseT < kIntroSweep * TacPaceTime(m_save)) {
		wchar_t hs[160];
		swprintf_s(hs, TT(TX_BT_SURVEY), m_b.AliveCount(TEAM_ENEMY));
		float tw = m_r.TextWidth(hs, U(16), 1) + U(48);
		float tx0 = ((float)m_w - tw) * .5f, top = (float)m_h - U(96);
		m_r.HudPanel(tx0, top, tw, U(50), RGBA8(16, 20, 36, 150), RGBA8(150, 128, 86));
		m_r.HudText(hs, tx0 + tw * .5f, top + U(17), U(16), RGBA8(255, 255, 255), 1, 1);
		Bar(tx0 + U(16), top + U(34), tw - U(32), U(6), m_phaseT / (kIntroSweep * TacPaceTime(m_save)), RGBA8(255, 200, 110), RGBA8(255, 236, 170));
	}
	if (m_phase == PH_MENU) {
		m_r.HudRect(0, 0, (float)m_w, (float)m_h, RGBA8(0, 0, 0, 120));
		float w = m_menuConfirm == 2 ? U(420) : (m_menuConfirm == 3 ? U(480) : U(320));
		float h = (m_menuConfirm == 1 || m_menuConfirm == 3) ? U(220) : (m_menuConfirm == 2 ? U(600) : U(460));
		float x = (m_w - w) * .5f, y = (m_h - h) * .5f;
		Panel(x, y, w, h);
		m_r.HudText(TT(TX_BT_MENU), x + w * .5f, y + U(26), U(20), RGBA8(255, 226, 150), 1, 1);
		float bx = x + U(30), bw = w - U(60), bh = U(40);
		if (!m_menuConfirm) {
			BOOL quiet = m_phaseBeforeMenu == PH_P_MOVE || m_phaseBeforeMenu == PH_P_CMD || m_phaseBeforeMenu == PH_P_SKILLS
				|| m_phaseBeforeMenu == PH_P_TARGET || m_phaseBeforeMenu == PH_P_SKILLTARGET || m_phaseBeforeMenu == PH_P_SHOVE
				|| m_phaseBeforeMenu == PH_E_SHOW;
			if (Btn(ID_BT_M_RESUME, bx, y + U(48), bw, bh, TT(TX_BT_RESUME))) m_phase = m_phaseBeforeMenu;
			if (Btn(ID_BT_M_SAVE, bx, y + U(94), bw, bh, TT(TX_SV_MID), quiet)) {
				QueueSuspend(1);
				AddBanner(TT(TX_SV_SAVED), NULL, RGBA8(255, 226, 150), 0, 1.6f, MSG_FACE);
				m_phase = m_phaseBeforeMenu;
			}
			if (Btn(ID_BT_M_SLOT, bx, y + U(140), bw, bh, TT(TX_SLOT))) OpenSlotPanel();
			if (Btn(ID_BT_M_OPT, bx, y + U(186), bw, bh, TT(TX_SET_OPEN))) { m_menuConfirm = 2; m_focusId = ID_BT_OPT_Q; }
			if (Btn(ID_BT_M_HELP, bx, y + U(232), bw, bh, TT(TX_BT_HELP))) m_showHelp = TRUE;
			if (Btn(ID_BT_M_ZOOM, bx, y + U(278), bw, bh, TT(TX_BT_ZOOMRESET))) ResetCamDist();
			if (Btn(ID_BT_M_GAME, bx, y + U(324), bw, bh, TT(TX_BT_TOGAME), TRUE, FALSE, 0, RGBA8(36, 64, 110, 240))) { m_menuConfirm = 3; m_focusId = ID_BT_M_NO; }
			if (Btn(ID_BT_M_RETREAT, bx, y + U(370), bw, bh, TT(TX_BT_RETREAT), TRUE, FALSE, 0, RGBA8(140, 50, 40, 240))) { m_menuConfirm = 1; m_focusId = ID_BT_M_NO; }
		} else if (m_menuConfirm == 2) {
			float oy = y + U(48);
			wchar_t qv[72];
			if (m_save.quality == TAC_Q_AUTO)
				swprintf_s(qv, L"%s  %s", TT(TX_SET_Q_AUTO), TT(TacQualityTx(QualityNow())));
			else wcscpy_s(qv, TT(TacQualityTx(m_save.quality)));
			if (int q = Sel(ID_BT_OPT_Q, bx, oy, bw, U(32), TT(TX_SET_QUALITY), qv)) {
				PickQuality(q);
			}
			oy += U(34);
			if (Sel(ID_BT_OPT_ANIM, bx, oy, bw, U(32), TT(TX_SET_ANIM), TT(m_save.battleAnim ? TX_SET_ANIM_SHORT : TX_SET_ANIM_FULL))) m_save.battleAnim = !m_save.battleAnim;
			oy += U(34);
			{
				static const int paceTx[6] = { TX_PACE0, TX_PACE1, TX_PACE2, TX_PACE3, TX_PACE4, TX_PACE5 };
				if (int d = Sel(ID_BT_OPT_PACE, bx, oy, bw, U(32), TT(TX_SET_PACE), TT(paceTx[TacPace(m_save)]))) TacSetPace(m_save, TacPace(m_save) + d);
			}
			oy += U(34);
			{
				static const int paceTx[6] = { TX_PACE0, TX_PACE1, TX_PACE2, TX_PACE3, TX_PACE4, TX_PACE5 };
				if (int d = Sel(ID_BT_OPT_CUT, bx, oy, bw, U(32), TT(TX_SET_CUTSPD), TT(paceTx[TacCutPace(m_save)]), m_save.battleAnim ? 0 : 1)) TacSetCutPace(m_save, TacCutPace(m_save) + d);
			}
			oy += U(34);
			if (Sel(ID_BT_OPT_GRID, bx, oy, bw, U(32), TT(TX_SET_GRID), TT(TacGridOn(m_save) ? TX_CR_ON : TX_CR_OFF))) m_save.showGrid ^= 1;
			oy += U(34);
			if (Sel(ID_BT_OPT_THREAT, bx, oy, bw, U(32), TT(TX_SET_THREAT), TT(TacThreatOn(m_save) ? TX_CR_ON : TX_CR_OFF))) {
				m_save.showGrid ^= 2;
				ComputeOverlays();
			}
			oy += U(34);
			if (int d = Sel(ID_BT_OPT_AI, bx, oy, bw, U(32), TT(TX_SET_AI), TT(TacAiTx(TacAi(m_save))))) TacSetAi(m_save, TacAi(m_save) + d);
			oy += U(34);
			{
				BOOL autoQ = m_save.quality == TAC_Q_AUTO;
				wchar_t vs[32];
				if (autoQ) swprintf_s(vs, L"%s  1/%d", TT(TX_SET_Q_AUTO), PaceHz());
				else swprintf_s(vs, L"1/%d", TacVsyncHz(m_save));
				if (int d = Sel(ID_BT_OPT_SYNC, bx, oy, bw, U(32), TT(TX_SET_SYNC), vs, autoQ ? 0 : 1)) {
					TacSetVsync(m_save, TacVsync(m_save) + d);
					m_syncRun = -1;
					m_syncArmN = 0;
				}
			}
			oy += U(34);
			if (Sel(ID_BT_OPT_WIN, bx, oy, bw, U(32), TT(TX_SET_WIN), TT(TacWinTx(TacWinMode(m_save))))) TacSetWinMode(m_save, TacWinMode(m_save) + 1);
			oy += U(34);
			if (Sel(ID_BT_OPT_FPS, bx, oy, bw, U(32), TT(TX_SET_FPS), TT(TacFpsOn(m_save) ? TX_CR_ON : TX_CR_OFF))) TacSetFps(m_save, !TacFpsOn(m_save));
			oy += U(36);
			oy = DrawSoundOpts(bx, oy, bw, 1.f);
			if (Btn(ID_BT_M_RESUME, bx, oy + U(6), bw, bh, TT(TX_CR_BACK))) m_menuConfirm = 0;
		} else if (m_menuConfirm == 3) {
			m_r.HudTextBox(TT(TX_BT_TOGAME_Q), bx, y + U(50), bw, U(72), U(14), RGBA8(220, 230, 245));
			if (Btn(ID_BT_M_YES, bx, y + U(140), bw * .47f, bh, TT(TX_PT_YES), TRUE, FALSE, 0, RGBA8(36, 64, 110, 240))) {
				m_goHome = TRUE;
				return;
			}
			if (Btn(ID_BT_M_NO, bx + bw * .53f, y + U(140), bw * .47f, bh, TT(TX_PT_NO))) m_menuConfirm = 0;
		} else {
			m_r.HudTextBox(TT(TX_BT_RETREAT_Q), bx, y + U(50), bw, U(60), U(14), RGBA8(255, 220, 210));
			if (Btn(ID_BT_M_YES, bx, y + U(140), bw * .47f, bh, TT(TX_PT_YES), TRUE, FALSE, 0, RGBA8(140, 50, 40, 240))) { TacSfx(TS_LOSE); EndBattle(0); return; }
			if (Btn(ID_BT_M_NO, bx + bw * .53f, y + U(140), bw * .47f, bh, TT(TX_PT_NO))) m_menuConfirm = 0;
		}
	}
	if (stampHov) {
		float tw = min(U(520.f), max(U(300.f), (float)m_w * .46f));
		float tx = stampX;
		if (tx + tw > (float)m_w - U(16)) tx = max(U(12.f), (float)m_w - U(16) - tw);
		float ty = U(78), thb = U(168);
		m_r.HudPanel(tx, ty, tw, thb, RGBA8(18, 14, 10, 236), RGBA8(255, 160, 70));
		m_r.HudTextBox(TT(TX_BT_STAMPEDE_HELP), tx + U(14), ty + U(12), tw - U(28), thb - U(22), U(14), RGBA8(255, 236, 214));
	}
	if (spirHov) {
		float tw = min(U(520.f), max(U(300.f), (float)m_w * .46f));
		float tx = spirX;
		if (tx + tw > (float)m_w - U(16)) tx = max(U(12.f), (float)m_w - U(16) - tw);
		float ty = U(78), thb = U(132);
		m_r.HudPanel(tx, ty, tw, thb, RGBA8(10, 16, 20, 236), RGBA8(120, 210, 230));
		m_r.HudTextBox(TT(TX_BT_SPIRAL_HELP), tx + U(14), ty + U(12), tw - U(28), thb - U(22), U(14), RGBA8(220, 240, 250));
	}
	if (varHov) {
		int help = TX_BT_SWEEP_HELP;
		DWORD edge = RGBA8(140, 210, 160), ink = RGBA8(220, 245, 226);
		if (TacSweepBits(m_b.sweep) > 1) { help = TX_BT_MIX_HELP; edge = RGBA8(190, 160, 90); ink = RGBA8(245, 230, 200); }
		else if (TacHasVar(m_b, TAC_VAR_REMNANT)) { help = TX_BT_REMNANT_HELP; edge = RGBA8(190, 160, 80); ink = RGBA8(245, 230, 190); }
		else if (TacHasVar(m_b, TAC_VAR_BOSS)) { help = TX_BT_BOSSMAP_HELP; edge = RGBA8(210, 120, 50); ink = RGBA8(255, 220, 180); }
		else if (TacHasVar(m_b, TAC_VAR_SCAR)) { help = TX_BT_SCAR_HELP; edge = RGBA8(180, 80, 80); ink = RGBA8(255, 210, 200); }
		else if (TacHasVar(m_b, TAC_VAR_MIST)) { help = TX_BT_MIST_HELP; edge = RGBA8(140, 170, 190); ink = RGBA8(220, 235, 245); }
		else if (TacHasVar(m_b, TAC_VAR_RAID)) { help = TX_BT_RAID_HELP; edge = RGBA8(110, 120, 190); ink = RGBA8(210, 215, 245); }
		else if (TacHasVar(m_b, TAC_VAR_AMBUSH)) { help = TX_BT_AMBUSH_HELP; edge = RGBA8(190, 120, 50); ink = RGBA8(255, 220, 180); }
		else if (TacHasVar(m_b, TAC_VAR_TWIN)) { help = TX_BT_TWIN_HELP; edge = RGBA8(180, 70, 110); ink = RGBA8(255, 210, 220); }
		else if (TacHasVar(m_b, TAC_VAR_VAULT)) { help = TX_BT_VAULT_HELP; edge = RGBA8(180, 150, 50); ink = RGBA8(255, 235, 190); }
		else if (TacHasVar(m_b, TAC_VAR_BLESS)) { help = TX_BT_BLESS_HELP; edge = RGBA8(80, 170, 140); ink = RGBA8(210, 245, 225); }
		else if (TacHasVar(m_b, TAC_VAR_RAGE)) { help = TX_BT_RAGE_HELP; edge = RGBA8(200, 70, 40); ink = RGBA8(255, 210, 180); }
		else if (TacHasVar(m_b, TAC_VAR_RING)) { help = TX_BT_RING_HELP; edge = RGBA8(200, 120, 40); ink = RGBA8(255, 220, 180); }
		else if (TacHasVar(m_b, TAC_VAR_FALL)) { help = TX_BT_FALL_HELP; edge = RGBA8(140, 100, 70); ink = RGBA8(240, 220, 190); }
		else if (TacHasVar(m_b, TAC_VAR_FLOOD)) { help = TX_BT_FLOOD_HELP; edge = RGBA8(50, 110, 180); ink = RGBA8(200, 225, 255); }
		else if (TacHasVar(m_b, TAC_VAR_WAVE)) { help = TX_BT_WAVE_HELP; edge = RGBA8(40, 100, 170); ink = RGBA8(190, 220, 255); }
		else if (TacHasVar(m_b, TAC_VAR_VEIL)) { help = TX_BT_VEIL_HELP; edge = RGBA8(160, 130, 80); ink = RGBA8(245, 230, 200); }
		else if (TacHasVar(m_b, TAC_VAR_DUST)) { help = TX_BT_DUST_HELP; edge = RGBA8(150, 120, 60); ink = RGBA8(240, 220, 180); }
		else if (TacHasVar(m_b, TAC_VAR_FAULT)) { help = TX_BT_FAULT_HELP; edge = RGBA8(170, 130, 70); ink = RGBA8(245, 225, 190); }
		else if (TacHasVar(m_b, TAC_VAR_FROST)) { help = TX_BT_FROST_HELP; edge = RGBA8(80, 150, 190); ink = RGBA8(220, 240, 255); }
		else if (TacHasVar(m_b, TAC_VAR_GRAV)) { help = TX_BT_GRAV_HELP; edge = RGBA8(110, 90, 150); ink = RGBA8(230, 220, 250); }
		else if (TacHasVar(m_b, TAC_VAR_RECOIL)) { help = TX_BT_RECOIL_HELP; edge = RGBA8(180, 140, 50); ink = RGBA8(255, 230, 190); }
		float tw = min(U(520.f), max(U(300.f), (float)m_w * .46f));
		float tx = varX;
		if (tx + tw > (float)m_w - U(16)) tx = max(U(12.f), (float)m_w - U(16) - tw);
		float ty = U(78), thb = (m_b.sweep >= TAC_VAR_RAGE) ? U(220) : U(150);
		m_r.HudPanel(tx, ty, tw, thb, RGBA8(12, 16, 18, 236), edge);
		m_r.HudTextBox(TT(help), tx + U(14), ty + U(12), tw - U(28), thb - U(22), U(14), ink);
	}
	if (m_seqCut) DrawCutInUi();
	else {
		DrawCombatScreenFx(m_r, m_w, m_h, m_time, m_critScreenT, m_critScreenMax, m_fairyScreenT, m_fairyScreenMax);
		if (m_flashWhite > 0) m_r.HudRect(0, 0, (float)m_w, (float)m_h, RGBA8(255, 255, 255, (int)(m_flashWhite * 140)));
		if (m_wave > 0.f) {
			float a = sinf(Clampf((1.65f - m_wave) / 1.65f, 0.f, 1.f) * 3.1415926f);
			if (a < 0.f) a = 0.f;
			m_r.HudRect(0, 0, (float)m_w, (float)m_h, RGBA8(130, 195, 255, (int)(a * 48.f)));
		}
	}
	if (m_fastFwd && (m_phase == PH_E_SHOW || m_phase == PH_E_MOVE || m_phase == PH_ACTION)) m_r.HudText(L"▶▶", (float)m_w - U(210), U(30), U(20), RGBA8(255, 226, 150), 1, 1);
	if (partyLook >= 0 && !m_statOpen) {
		int prevWho = m_statWho;
		m_statWho = partyLook;
		DrawBattleStatus(FALSE);
		m_statWho = prevWho;
	}
}

} // namespace otac
