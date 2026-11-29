#include "stdafx.h"
#include "OmakeTacticsGame.h"
#include "OmakeTacticsAudio.h"
#include "UpdateCheck.h"
extern void OmakeTacticsPumpInput();
#include <afxdlgs.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

namespace otac {

void VeilInvalidate();

static const float PI = 3.14159265f;
// 拍の判定は直近30フレーム。160 だと別の場面が残り、1枚の ms と平均が噛み合わず段が往復する。
enum { TAC_FPS_WIN = 30 };

static float TacRingMedian(const float* s, int cap, int n, int at)
{
	float tmp[32];
	if (!s || cap <= 0 || n <= 0) return 0.f;
	if (n > cap) n = cap;
	if (n > 32) n = 32;
	int idx = at;
	for (int k = 0; k < n; ++k) {
		idx = idx - 1;
		if (idx < 0) idx = cap - 1;
		tmp[k] = s[idx];
	}
	for (int a = 1; a < n; ++a) {
		float v = tmp[a];
		int b = a;
		while (b > 0 && tmp[b - 1] > v) {
			tmp[b] = tmp[b - 1];
			--b;
		}
		tmp[b] = v;
	}
	return tmp[n / 2];
}

// UI ID
enum {
	ID_BASE_SORTIE = 100, ID_BASE_CREATE, ID_BASE_PARTY, ID_BASE_EVOLVE, ID_BASE_CLOSE, ID_BASE_STAGE, ID_BASE_QUALITY, ID_BASE_ANIM, ID_BASE_CODEX,
	ID_CDX_PREV = 180, ID_CDX_NEXT, ID_CDX_GROW, ID_CDX_ALCH, ID_CDX_SKILL, ID_CDX_REC0,
	ID_BASE_GRID, ID_BASE_HELP, ID_BASE_SLOT0 = 120,
	ID_SORTIE_START = 160, ID_SORTIE_MID, ID_SORTIE_AUTO, ID_SORTIE_CANCEL,
	ID_CDX_JOB = 164, ID_CDX_SORT,
	ID_CDX_FAM = 168, ID_CDX_SHAPE0 = 1720, ID_CDX_EL0 = 1730, ID_CDX_JP0 = 1740, ID_CDX_JPREV = 1750, ID_CDX_JNEXT,
	ID_OPT_QUAL = 189, ID_OPT_BGM = 190, ID_OPT_SE, ID_OPT_CAM, ID_MON_TAB,
	ID_MON_FIND = 1760, ID_MON_CLEAR, ID_MON_LVPREV, ID_MON_LVNEXT, ID_MON_SEEN,
	ID_BASE_SHOP = 210, ID_SHOP_CLOSE, ID_SHOP_BUY0 = 220, ID_SHOP_SELL0 = 250,
	ID_SHOP_PREV = 270, ID_SHOP_NEXT, ID_SHOP_LINE0 = 272, ID_SHOP_KIND0 = 278,
	ID_SHOP_TIER0 = 1120,
	ID_SHOP_BAND0 = 1140, ID_SHOP_BAND1, ID_SHOP_BAND2, ID_SHOP_BAND3,
	ID_SHOP_FIND = 1144, ID_SHOP_FINDX, ID_SHOP_ALL, ID_SHOP_STAT0 = 1160,
	ID_SHOP_SER0 = 1180, ID_SHOP_SER1, ID_SHOP_SER2,
	ID_PT_SHOP = 362,
	ID_SHOP_FREE = 1890, ID_SHOP_SELLALL, ID_SHOP_FIT_NO, ID_SHOP_FIT_PREV, ID_SHOP_FIT_NEXT, ID_SHOP_FIT0,
	ID_SHOP_SELLJUNK = 1920, ID_SHOP_ARM0 = 1930, ID_SHOP_ARM_SELL = 1948, ID_SHOP_ARM_NO = 1949,
	ID_SHOP_ASK_YES = 1950, ID_SHOP_ASK_NO, ID_SHOP_FIT_KEEP, ID_SHOP_TO_PARTY, ID_SHOP_DET0 = 1960,
	ID_SELL_M10 = 1972, ID_SELL_M1, ID_SELL_P1, ID_SELL_P10, ID_SELL_MAX, ID_SELL_OK, ID_SELL_NO,
	ID_BASE_AI = 1870, ID_BASE_SYNC, ID_BASE_WIN, ID_BASE_FPS,
	ID_SHOP_SLOT0 = 1984, ID_SHOP_SLOT1, ID_SHOP_SLOT2, ID_SHOP_SLOT_NO,
	ID_PT_BEAD2 = 1988, ID_PT_BEAD3, ID_SHOP_ART, ID_SHOP_OUGI, ID_PT_SUM0, ID_PT_SUM1,
	ID_BASE_SET = 945, ID_BASE_THREAT = 949, ID_PT_EVO = 363,
	ID_PT_WPN = 348, ID_PT_ARM,
	ID_CR_NAME = 200, ID_CR_RANDOM, ID_CR_GENDER, ID_CR_LINEAGE, ID_CR_CLASS, ID_CR_BODY, ID_CR_HAIR, ID_CR_HAIRCOL, ID_CR_OUTFIT,
	ID_CR_HAT, ID_CR_CAPE, ID_CR_OK, ID_CR_BACK, ID_CR_HEIGHT, ID_CR_BUST, ID_CR_FIG, ID_CR_FACE, ID_CR_AVATAR, ID_CR_AVACOL, ID_CR_MODEL, ID_CR_WING, ID_CR_GROUND,
	ID_CR_KIND = 1574, ID_CR_MESH = 1573,
	ID_PT_CARD0 = 300, ID_PT_DEPLOY = 340, ID_PT_EDIT, ID_PT_DELETE, ID_PT_YES, ID_PT_NO, ID_PT_BACK, ID_PT_NEW,
	ID_PT_PAGE_PREV = 360, ID_PT_PAGE_NEXT,
	ID_PT_ACC0 = 366, ID_PT_ACC1, ID_PT_BEAD0, ID_PT_BEAD1, ID_PT_PAS0 = 370, ID_PT_PAS1,
	ID_PT_SKPREV = 380, ID_PT_SKNEXT,
	ID_EQ_NONE = 1860, ID_EQ_ROW0, ID_EQ_PREV = 1880, ID_EQ_NEXT, ID_EQ_CLOSE,
	ID_EV_MAIN0 = 1000, ID_EV_TGT0 = 1200, ID_EV_PART0 = 1300, ID_EV_DO = 1500, ID_EV_BACK,
	ID_EV_PART_PREV = 1510, ID_EV_PART_NEXT, ID_EV_MAIN_PREV, ID_EV_MAIN_NEXT,
	ID_CR_MOT0 = 1550, ID_MON_MOT0 = 1560,
	ID_CR_NIGHT = 1570, ID_CR_WIND, ID_CR_RAIN,
	ID_RS_NEXT = 700, ID_RS_RETRY, ID_RS_BASE, ID_RS_LOOP,
	ID_HELP_CLOSE = 900,
	ID_BASE_REROLL = 940, ID_BASE_THEME, ID_BASE_LOOK = 942, ID_BASE_LOOK_BACK,
	ID_BASE_WX = 946, ID_BASE_HR = 948,
	ID_BASE_SAVESLOT = 947,
	ID_SLOT_ROW0 = 981, ID_SLOT_USE = 991, ID_SLOT_REN, ID_SLOT_COPY, ID_SLOT_DEL, ID_SLOT_BACK, ID_SLOT_YES, ID_SLOT_NO,
	ID_SLOT_OUT = 998, ID_SLOT_IN,
	ID_JOB_GO = 2200, ID_JOB_SKIP, ID_JOB_YES, ID_JOB_NO, ID_JOB_BACK, ID_JOB_NEXT, ID_JOB_OPT0 = 2210,
	ID_GROW_ROOT0 = 2300, ID_GROW_NODE0 = 2320, ID_GROW_BACK = 2396,
	ID_CDX_BRANCH = 2400,
	ID_BASE_PACE = 3100, ID_BASE_CUT
};

enum { kShopSerSlots = 34, kShopSerRev = 48 };
static unsigned char s_shopSer[kShopSerSlots];
static int s_shopRevSlot[kShopSerRev];
static int s_shopRevRoot[kShopSerRev];
static int s_shopRevN = 0;
static int s_shopSerPend = 0;
static int s_shopSerPendSlot = 0;
static int s_shopSerPendRoot = 0;
static int s_shopSerJump = 0;
static int s_shopSerAim = -2;
static void ShopSerHide();
static void ShopSerReveal(int slot, int root);

void ThemeEnv(int th, Env& e)
{
	struct T { BYTE top[3], bot[3], fog[3], sky[3], gnd[3]; float lx, ly, lz, amb, hard; BYTE ground[3]; };
	static const T k[TH_COUNT] = {
		{ { 84, 146, 228 }, { 206, 228, 246 }, { 196, 220, 242 }, { 160, 190, 230 }, { 120, 108, 84 }, .45f, .82f, .35f, .55f, .6f, { 110, 170, 80 } },
		{ { 112, 146, 214 }, { 246, 206, 164 }, { 236, 200, 166 }, { 190, 180, 200 }, { 140, 100, 70 }, .55f, .7f, .3f, .55f, .62f, { 170, 120, 80 } },
		{ { 66, 128, 172 }, { 176, 214, 194 }, { 150, 192, 172 }, { 140, 180, 170 }, { 80, 96, 60 }, .35f, .85f, .4f, .5f, .55f, { 70, 120, 60 } },
		{ { 128, 160, 214 }, { 232, 238, 248 }, { 222, 230, 242 }, { 200, 214, 240 }, { 150, 160, 180 }, .4f, .7f, .5f, .62f, .5f, { 230, 236, 246 } },
		{ { 98, 162, 232 }, { 252, 228, 176 }, { 244, 218, 176 }, { 200, 196, 190 }, { 170, 140, 90 }, .5f, .85f, .2f, .58f, .7f, { 220, 194, 140 } },
		{ { 40, 24, 34 }, { 170, 66, 40 }, { 120, 52, 40 }, { 120, 70, 80 }, { 140, 60, 30 }, .3f, .75f, .55f, .48f, .65f, { 80, 70, 68 } },
		{ { 70, 92, 82 }, { 156, 166, 132 }, { 124, 136, 112 }, { 120, 140, 120 }, { 80, 80, 50 }, .35f, .8f, .45f, .5f, .5f, { 80, 96, 60 } },
		{ { 58, 56, 120 }, { 206, 170, 204 }, { 166, 144, 176 }, { 150, 140, 190 }, { 110, 90, 90 }, .6f, .6f, .35f, .52f, .6f, { 160, 156, 140 } },
		{ { 36, 110, 150 }, { 140, 206, 214 }, { 90, 168, 186 }, { 110, 186, 200 }, { 40, 80, 90 }, .4f, .62f, .28f, .55f, .4f, { 48, 110, 100 } },
		{ { 150, 188, 214 }, { 226, 232, 236 }, { 200, 214, 220 }, { 170, 190, 200 }, { 80, 100, 80 }, .4f, .8f, .3f, .58f, .55f, { 90, 140, 80 } },
		{ { 18, 24, 58 }, { 48, 62, 110 }, { 28, 36, 70 }, { 80, 95, 140 }, { 36, 40, 58 }, .25f, .45f, .85f, .46f, .7f, { 70, 80, 108 } },
		{ { 18, 22, 36 }, { 70, 90, 110 }, { 40, 50, 70 }, { 80, 100, 120 }, { 40, 44, 52 }, .55f, .7f, .25f, .42f, .7f, { 90, 98, 108 } },
		{ { 48, 32, 72 }, { 140, 110, 150 }, { 90, 70, 110 }, { 130, 100, 150 }, { 70, 55, 78 }, .4f, .62f, .65f, .52f, .52f, { 168, 158, 176 } },
		{ { 40, 48, 90 }, { 210, 200, 230 }, { 160, 170, 200 }, { 180, 190, 220 }, { 90, 90, 110 }, .25f, .8f, .4f, .5f, .45f, { 186, 190, 210 } },
		{ { 150, 170, 200 }, { 220, 228, 236 }, { 190, 200, 214 }, { 180, 190, 210 }, { 140, 150, 160 }, .4f, .9f, .25f, .7f, .35f, { 176, 186, 198 } },
		{ { 86, 72, 138 }, { 196, 158, 108 }, { 150, 124, 92 }, { 176, 146, 104 }, { 112, 88, 64 }, .42f, .7f, .34f, .46f, .58f, { 168, 146, 108 } },
		{ { 96, 54, 118 }, { 142, 176, 204 }, { 150, 108, 140 }, { 168, 112, 142 }, { 108, 64, 88 }, .4f, .66f, .34f, .44f, .56f, { 158, 88, 118 } },
	};
	const T& t = k[Clampi(th, 0, TH_COUNT - 1)];
	e.skyTop = RGBA8(t.top[0], t.top[1], t.top[2]);
	e.skyBot = RGBA8(t.bot[0], t.bot[1], t.bot[2]);
	e.fog = RGBA8(t.fog[0], t.fog[1], t.fog[2]);
	e.ambSky = RGBA8(t.sky[0], t.sky[1], t.sky[2]);
	e.ambGnd = RGBA8(t.gnd[0], t.gnd[1], t.gnd[2]);
	e.ground = RGBA8(t.ground[0], t.ground[1], t.ground[2]);
	e.light = Norm(v3(t.lx, t.ly, t.lz));
	e.amb = t.amb;
	e.hard = t.hard;
}

Game::Game()
{
	memset(&m_hud, 0, sizeof(m_hud));
	m_hwnd = NULL;
	m_w = m_h = 8;
	m_ui = 1;
	m_time = 0;
	m_screen = SC_LOADING;
	m_wantClose = FALSE;
	m_goHome = FALSE;
	m_loaded = FALSE;
	m_loadFrames = 0;
	m_loadPm = 0;
	m_loadShown = -1;
	m_loadPaint = 0;
	m_loadA = m_loadB = 0;
	m_loadLive = FALSE;
	m_loadUnits = m_avaLoadUnits = m_loadHave = m_sliceBase = m_sliceUnits = 0;
	m_stageGate = 0;
	m_stageGateT = 0;
	m_stageLoadKind = m_stageLoadStage = 0;
	m_stageLoadStep = m_stageLoadI = 0;
	m_stageLoadHave = m_stageLoadNeed = 0;
	m_stageBodyN = m_stageMeshN = m_stageAvaN = m_stageAvaPass = 0;
	m_renderDt = 1.f / 60.f;
	m_lastRenderTime = 0;
	m_qApply = -1;
	m_qHold = -1;
	m_qMissN = 0;
	m_qOkN = 0;
	m_qCoolT = 0;
	m_qHz = 0;
	m_qSlots = 0;
	m_qFine = TacTierNotch(1);
	m_syncArm = -1;
	m_syncArmN = 0;
	m_syncRun = -1;
	m_qDrew = FALSE;
	m_syncLock = 0;
	m_fps = 0;
	m_workAvg = 0;
	m_msUpd = m_msSh = m_msRef = m_msMain = m_msPort = m_msHud = m_msPr = m_msAud = 0;
	m_msPre = m_msTail = m_msScene = m_msBook = 0;
	ZeroMemory(m_split, sizeof(m_split));
	ZeroMemory(m_fpsSpan, sizeof(m_fpsSpan));
	ZeroMemory(m_workSpan, sizeof(m_workSpan));
	m_fpsN = 0;
	m_fpsI = 0;
	m_fpsBoot = 0;
	m_paceFg = TRUE;
	m_paceWait = FALSE;
	m_recovering = FALSE;
	ZeroMemory(m_gpuSpan, sizeof(m_gpuSpan));
	m_gpuN = 0;
	m_gpuI = 0;
	m_fpsWin = 0;
	m_fpsAt.QuadPart = 0;
	m_afterPr.QuadPart = 0;
	m_vsyncDue.QuadPart = 0;
	m_recoverTries = 0;
	m_mx = m_my = 0;
	m_mouseSeen = FALSE;
	m_lDown = m_rDown = m_mDown = FALSE;
	m_downUi = FALSE;
	m_downX = m_downY = 0;
	m_click = m_rclick = FALSE;
	m_clickX = m_clickY = 0;
	m_dragRot = m_dragPan = FALSE;
	m_rOnUi = FALSE;
	m_dragLastX = m_dragLastY = 0;
	m_dragDist = 0;
	m_focusId = -1; m_activateId = -1;
	m_navMode = FALSE;
	m_selDelta = 0;
	m_textFocus = 0;
	m_textCaret = 0;
	m_textReload = 0;
	m_imeComp[0] = 0;
	m_textBox[0] = m_textBox[1] = m_textBox[2] = m_textBox[3] = 0;
	m_textPx = 16.f;
	m_textPad = 0;
	m_keyShift = FALSE;
	memset(&m_padPrev, 0, sizeof(m_padPrev));
	m_padRepeat = 0; m_padDirPrev = -1; m_padTrig = 0;
	m_fastFwd = FALSE;
	m_showHelp = FALSE;
	m_codex = 0;
	m_codexPage = 0;
	m_monSel = 0;
	m_monBand = 0;
	m_monSeenOnly = 0;
	m_monFind[0] = 0;
	m_monYaw = 0;
	m_monShown = -2;
	m_monMot = 0;
	m_monDrag = FALSE;
	m_codexJob = 0;
	m_codexFam = 0;
	m_codexJobPage = 0;
	m_codexShape = 0;
	m_codexEl = 0;
	m_codexSort = 0;
	m_growPath[0] = C_SOLDIER;
	for (int gi = 1; gi < 20; gi++) m_growPath[gi] = -1;
	m_growN = 1;
	m_growScroll = 0.f;
	m_growSeen = 0;
	m_skillPage = 0;
	m_skillTab = 0;
	m_skillShape = 0;
	m_skillEl = 0;
	m_skillPreview = -1;
	memset(m_skMemoTab, 0, sizeof(m_skMemoTab));
	memset(m_skMemoPage, 0, sizeof(m_skMemoPage));
	m_stashFull = 0;
	m_sortieAsk = 0;
	m_midStage = 0;
	m_autoStage = 0;
	m_shop = 0;
	m_btnSfx = -1;
	m_uiHover = m_uiHoverCand = -1;
	m_uiHoverHit = 0;
	m_uiHoverScreen = -1;
	m_uiHoverShop = 0;
	m_shopLine = 0;
	m_shopTier = 0;
	m_shopBand = 0;
	m_shopPage = 0;
	m_shopSellPage = 0;
	m_shopKind = 0;
	m_shopFind[0] = 0;
	m_shopStat = 0;
	m_shopSuper = 0;
	m_shopBack = 0;
	m_shopFit = 0;
	m_shopFitId = 0;
	m_shopFitPage = 0;
	m_shopHold = 0;
	m_sellAsk = 0; m_sellKind = 0; m_sellId = 0; m_sellN = 1; m_sellMax = 1; m_sellFresh = 1; m_sellGo = 0;
	m_shopWho = -1;
	m_sumOn = 0;
	m_sumFx = 0;
	m_sumRank = 0;
	m_sumHit = 0;
	m_sumU = 0;
	m_partyBack = 0;
	m_baseOpt = 0;
	m_slotUi = 0;
	m_slotPick = 0;
	m_slotDest = -1;
	m_slotEdit[0] = 0;
	m_slotJob = 0;
	m_slotBusy = 0;
	m_impPath[0] = 0;
	for (int si = 0; si < TAC_SLOT_N; si++) m_slotClear[si] = -1;
	m_createFromParty = 0;
	m_evFromParty = 0;
	m_evJump = 0;
	m_statEq = 0;
	m_statEqPage = 0;
	m_itemAim = -1;
	m_itemPage = 0;
	m_aimPage = 0;
	m_statTip = -1;
	m_skillTip = -1;
	m_skillTipId = 0;
	m_statOpen = 0;
	m_statWho = -1;
	m_rosterPage = 0;
	m_mapSeed = 0;
	m_mapSeedStage = -1;
	m_ordSnapN = 0;
	m_ordLeave = -1;
	m_ordAnimT = 0;
	for (int i = 0; i < Renderer::PORTRAIT_N; i++) m_ptSlotUnit[i] = -1;
	for (int i = 0; i < MAX_UNITS; i++) m_ptForUnit[i] = -1;
	m_ult = FALSE;
	m_confirmDelete = 0;
	m_camTarget = m_camGoal = v3(32, 0, 32);
	m_surveyN = 0;
	m_camYaw = m_camYawGoal = PI * .25f;
	m_camPitch = .9f;
	m_camDist = m_camDistGoal = 18.f;
	m_zoomHold = FALSE;
	m_zoomDist = 18.f;
	m_wheelSign = 0;
	m_wheelTime = -1.f;
	m_camPan = v3(0, 0, 0);
	m_shake = 0;
	m_sceneAcc = 0;
	m_wxAcc = 0;
	m_wxSplashAcc = 0;
	m_wxMeshWait = 0;
	m_wxMesh = 0;
	m_wxEventT = 6.f;
	m_wxShiftT = 32.f;
	m_boltT = 0; m_boltMag = 0;
	m_quakeT = 0; m_quakeMag = 0; m_quakeAcc = 0;
	m_hailBurstT = 0; m_hailAcc = 0;
	memset(m_gust, 0, sizeof(m_gust));
	memset(m_debris, 0, sizeof(m_debris));
	memset(m_gustHx, 0, sizeof(m_gustHx));
	memset(m_gustHz, 0, sizeof(m_gustHz));
	m_gustHN = 0;
	m_gustCool = 2.5f;
	m_aeolAcc = 0;
	m_wxFlash = 0;
	m_wxFlashCol[0] = 0.82f; m_wxFlashCol[1] = 0.88f; m_wxFlashCol[2] = 1.f;
	m_wetGlobal = 0;
	memset(m_hurtT, 0, sizeof(m_hurtT));
	memset(m_showHurtT, 0, sizeof(m_showHurtT));
	memset(m_lungeY, 0, sizeof(m_lungeY));
	memset(m_cover, 0, sizeof(m_cover));
	m_eye = v3(0, 10, 0);
	for (int i = 0; i < Renderer::PORTRAIT_N; i++) {
		m_portraitKey[i] = -1;
		m_portraitWant[i] = 0;
		m_ptCacheWant[i] = -1;
		m_ptCacheLook[i] = 0;
	}
	memset(&m_ptActor, 0, sizeof(m_ptActor));
	memset(m_ptCache, 0, sizeof(m_ptCache));
	memset(&m_showMap, 0, sizeof(m_showMap));
	m_showBuilt = FALSE;
	m_showStage = 0;
	m_showTheme = -2;
	m_themeSel = -1;
	m_homeWx = -1;
	m_homeHr = -1;
	m_showN = 0;
	m_showYaw = 0;
	m_mapLook = 0;
	m_homeUi = 1;
	memset(&m_edit, 0, sizeof(m_edit));
	m_editIdx = -1;
	m_previewYaw = 0;
	m_previewPitch = .18f;
	m_previewZoom = 1.f;
	m_previewPan = v3(0, 0, 0);
	m_lineage = 0;
	m_previewDrag = FALSE;
	m_previewPanDrag = FALSE;
	m_previewMot = 0;
	m_previewHold = 0;
	m_previewRiseTo = -1;
	m_previewWing = TRUE;
	m_previewGround = FALSE;
	m_previewNight = FALSE;
	m_previewWind = FALSE;
	m_previewRain = FALSE;
	m_partySel = -1;
	m_eqPick = 0;
	m_eqPage = 0;
	m_partySkPage = 0;
	m_partySkPages = 1;
	m_partySkX = m_partySkY = m_partySkW = m_partySkH = 0;
	m_evMain = m_evTarget = -1;
	m_evPartner[0] = m_evPartner[1] = -1;
	m_evPick = 0;
	m_evMainPage = 0; m_evMainPages = 1;
	m_evPartPage = 0; m_evPartPages = 1;
	m_evFlash = 0;
	m_evoCut = 0;
	m_evoT = 0;
	m_evoRoster = m_evoFrom = m_evoTo = -1;
	m_jobRedo = 0;
	m_jobForce = 0;
	m_jobForceAt = 0;
	m_jobWho = m_jobStep = m_jobN = m_jobSkipAll = 0;
	m_jobSel = -1;
	for (int i = 0; i < 12; i++) m_jobPath[i] = -1;
	memset(&m_b, 0, sizeof(m_b));
	m_phase = m_phaseBeforeMenu = PH_NONE;
	m_phaseT = 0;
	m_cur = -1;
	m_cmdFaced = 0;
	m_hoverUnit = -1;
	m_cursorValid = FALSE;
	m_cx = m_cz = 0;
	m_cLayer = 0;
	m_layerLock = 0;
	m_miniHitN = 0;
	for (int i = 0; i < 3; i++) { m_miniX[i] = m_miniY[i] = m_miniS[i] = 0; }
	m_ovDirty = TRUE;
	m_pathN = 0;
	m_moveN = 0;
	m_seqN = m_seqCur = 0;
	m_seqCut = FALSE;
	m_cutStage = 0;
	m_lvqN = m_lvqCur = 0;
	m_promoAsk = 0;
	m_victory = 0;
	m_bgmTick = 0;
	m_bgmWatch = -1;
	m_bgmHoldWin = 0;
	m_bgmHoldDanger = 0;
	m_resultN = 0;
	m_menuConfirm = 0;
	m_enemyWait = 0;
	m_demo = 0;
	m_demoT = 0;
	m_idleT = 0;
	m_demoAct = 0;
	m_demoTick = 0;
	m_demoStep = 0;
	m_demoStage = 1;
	m_demoPh = -1;
	m_flashWhite = 0;
	m_hitScreenT = m_hitScreenMax = 0;
	m_critScreenT = m_critScreenMax = 0;
	m_fairyScreenT = m_fairyScreenMax = 0;
	m_fairyGhost = 0;
	m_fairyGhostT = m_fairyGhostDur = 0;
	m_fairyGhostFrom = m_fairyGhostThru = m_fairyGhostPast = v3(0, 0, 0);
	m_fairyFxT = 0;
	m_fairyPosA = m_fairyPosD = v3(0, 0, 0);
	m_cutAnchor = v3(0, 0, 0);
	m_cutYaw = 0;
	memset(m_cutAllyPlinth, 0, sizeof(m_cutAllyPlinth));
	memset(m_cutFoePlinth, 0, sizeof(m_cutFoePlinth));
	m_strkN = 0;
	m_turnOpen = FALSE;
	m_stepL = m_stepTi = 0;
	memset(&m_proj, 0, sizeof(m_proj));
	m_cutStageT = 0;
	m_cutA = m_cutD = -1;
	m_cutAllyN = m_cutFoeN = 0;
	m_cutKind = 0;
	m_cutPat = 0;
	m_cutShotMark = 0;
	m_cutRainEnd = 0;
	m_cutFxN = 0;
	m_seqCaster = m_seqPrimary = -1;
	m_seqSkill = -1;
	m_battleStage = 1;
	m_importBind = 0;
	m_logN = 0;
	m_orderBottom = 0;
	m_overT = 0;
	m_moveUnit = -1;
	m_wave = 0.f;
	m_waveStr = m_waveH = m_waveHit = m_waveDir = 0;
	m_warpOn = m_warpUi = m_warpNext = m_warpColor = 0;
	m_warpT = 0.f;
	m_warpSrc = m_warpDst = v3(0, 0, 0);
	SaveDefaults(m_save);
}

Game::~Game() { Shutdown(); }

BOOL Game::Init(HWND view, int w, int h)
{
	m_hwnd = view;
	m_w = max(8, w); m_h = max(8, h);
	if (m_save.magic != 0x54414331u) SaveLoad(m_save);
	m_homeWx = (m_save.spare[6] >= 1 && m_save.spare[6] <= 10) ? (m_save.spare[6] - 1) : -1;
	m_homeHr = (m_save.spare[7] >= 1 && m_save.spare[7] <= 10) ? (m_save.spare[7] - 1) : -1;
	m_themeSel = (m_save.spare[8] >= 1 && m_save.spare[8] <= TH_COUNT) ? (m_save.spare[8] - 1) : -1;
	ApplyAudio();
	m_rng = Rng(GetTickCount() ^ 0x5EED1234u);
	m_screen = SC_LOADING;
	m_loadFrames = 0;
	m_ui = Clampf(min(m_w / 1280.f, m_h / 720.f), .62f, 2.2f);
	m_qApply = TacQualityWanted(m_save);
	if (m_save.quality == TAC_Q_AUTO) { m_save.spare[2] = 6; m_qApply = 6; m_qFine = TacTierNotch(6); m_syncRun = TacHzIndexOf(60); }
	m_qCoolT = 0.8f;
	if (!m_r.Init(view, m_qApply)) { m_screen = SC_FAIL; return FALSE; }
	return TRUE;
}

void Game::LoadPulseCb(int cur, int n, void* user)
{
	Game* g = (Game*)user;
	if (!g || n < 1) return;
	if (cur < 0) cur = 0;
	if (cur > n) cur = n;
	int a = g->m_loadA, b = g->m_loadB;
	if (b < a) b = a;
	OmakeTacticsPumpInput();
	g->NoteLoad(a + (int)((long long)(b - a) * cur / n));
}

void Game::BeginLoadSpan(int a, int b)
{
	if (a < 0) a = 0;
	if (b > 1000) b = 1000;
	if (b < a) b = a;
	m_loadA = a;
	m_loadB = b;
	m_r.SetLoadPulse(&Game::LoadPulseCb, this);
	NoteLoad(a);
}

void Game::DrawLoadHud(int permille)
{
	int pct = (permille >= 0 ? permille : m_loadPm) / 10;
	if (pct < 0) pct = 0;
	if (pct > 100) pct = 100;
	float titlePx = FitTextPx(TT(TX_TITLE), (float)m_w * .86f, U(40), 1);
	m_r.HudText(TT(TX_TITLE), m_w * .5f, m_h * .38f, titlePx, RGBA8(255, 230, 160), 1, 1);
	wchar_t line[80];
	swprintf_s(line, L"%s  %d%%/100%%", TT(TX_MISC_LOADING), pct);
	m_r.HudText(line, m_w * .5f, m_h * .50f, U(20), RGBA8(230, 230, 240), 1, 0);
	float bw = min(U(520.f), (float)m_w * .62f);
	float bh = U(22);
	float bx = ((float)m_w - bw) * .5f;
	float by = m_h * .56f;
	Bar(bx, by, bw, bh, pct / 100.f, RGBA8(255, 214, 120), RGBA8(196, 120, 48));
}

BOOL Game::PaintLoadScreen()
{
	if (!m_r.Ready() || !m_r.FrameReady()) return FALSE;
	if (!m_r.LoadSkyReady()) {
		SetupCamera(v3(0, 0, 0), 0, .3f, 10, .8f);
		m_r.BeginMainPass();
		m_r.DrawSky(RGBA8(30, 34, 70), RGBA8(90, 70, 110), 0, 0);
		m_r.BeginHud();
		m_r.RememberLoadSky();
	} else m_r.ShowLoadSky();
	DrawLoadHud();
	m_r.EndHud();
	m_r.Present();
	m_r.EndFrameTextGc();
	return TRUE;
}

void Game::NoteLoad(int permille)
{
	if (!m_loadLive) return;
	if (permille < m_loadPm) permille = m_loadPm;
	if (permille > 1000) permille = 1000;
	m_loadPm = permille;
	OmakeTacticsPumpInput();
	// 起動の読み込み画面以外で全面を Present すると、その絵のまま戻らず落ちる。
	if (m_screen != SC_LOADING) return;
	int pct = m_loadPm / 10;
	unsigned now = GetTickCount();
	if (pct == m_loadShown && permille < 1000) return;
	if (permille < 1000 && m_loadShown >= 0 && now - m_loadPaint < 80) return;
	if (!PaintLoadScreen()) return;
	m_loadShown = pct;
	m_loadPaint = now;
}

int Game::MeasureLoadUnits(int& showUnits)
{
	int nBody = 0;
	char seen[MAX_PARTY][16];
	int nShow = 0;
	for (int i = 0; i < MAX_PARTY; i++) {
		int ri = m_save.party[i];
		if (ri < 0 || ri >= MAX_ROSTER || !m_save.roster[ri].used) continue;
		nShow++;
		const CharData& c = m_save.roster[ri];
		char nm[16];
		sprintf_s(nm, "%s", HumBodyName(c.gender == 1, CharModel(c)));
		int have = 0;
		for (int k = 0; k < nBody; k++) if (!strcmp(seen[k], nm)) have = 1;
		if (!have && nBody < MAX_PARTY) { sprintf_s(seen[nBody], "%s", nm); nBody++; }
	}
	showUnits = 16 + nShow * 4;
	int avatarUnits = 0;
	{
		int keyM[MAX_PARTY], keyA[MAX_PARTY], keyC[MAX_PARTY], nk = 0;
		for (int i = 0; i < MAX_PARTY; i++) {
			int ri = m_save.party[i];
			if (ri < 0 || ri >= MAX_ROSTER || !m_save.roster[ri].used) continue;
			const CharData& c = m_save.roster[ri];
			int av = CharAvatar(c);
			if (av <= 0) continue;
			int md = (c.gender == 1 ? 100 : 0) + CharModel(c);
			int cup = CharBust(c);
			int seen = 0;
			for (int k = 0; k < nk; k++) if (keyM[k] == md && keyA[k] == av && keyC[k] == cup) seen = 1;
			if (seen) continue;
			if (nk < MAX_PARTY) { keyM[nk] = md; keyA[nk] = av; keyC[nk] = cup; nk++; }
			avatarUnits += 64;
		}
	}
	m_avaLoadUnits = avatarUnits;
	int n = m_r.CountAssetPulses() + 12 + nBody * 48 + m_r.CountGearMeshes() + 8 + 24 + 4 + showUnits + avatarUnits;
	return n > 0 ? n : 1;
}

void Game::OpenLoadSlice(int units)
{
	if (units < 1) units = 1;
	if (m_loadUnits < 1) m_loadUnits = 1;
	if (m_loadHave < 0) m_loadHave = 0;
	if (m_loadHave > m_loadUnits) m_loadHave = m_loadUnits;
	m_sliceBase = m_loadHave;
	m_sliceUnits = units;
	int a = (int)((long long)m_sliceBase * 1000 / m_loadUnits);
	int b = (int)((long long)(m_sliceBase + units) * 1000 / m_loadUnits);
	if (b > 1000) b = 1000;
	if (b < a) b = a;
	BeginLoadSpan(a, b);
}

void Game::CloseLoadSlice()
{
	m_loadHave = m_sliceBase + m_sliceUnits;
	if (m_loadHave > m_loadUnits) m_loadHave = m_loadUnits;
	if (m_loadUnits < 1) m_loadUnits = 1;
	NoteLoad((int)((long long)m_loadHave * 1000 / m_loadUnits));
	m_sliceUnits = 0;
}

BOOL Game::LoadEverything()
{
	static int s_loadDepth = 0;
	if (s_loadDepth) return FALSE;
	struct LoadDepth {
		int& d;
		LoadDepth(int& d) : d(d) { d++; }
		~LoadDepth() { d--; }
	} depth(s_loadDepth);
	m_loadLive = TRUE;
	m_loadPm = 0;
	m_loadShown = -1;
	m_loadPaint = 0;
	m_loadHave = 0;
	m_sliceBase = m_sliceUnits = 0;
	OmakeTacticsPumpInput();
	NoteLoad(0);
	int showUnits = 0;
	m_loadUnits = MeasureLoadUnits(showUnits);
	int assetN = m_r.CountAssetPulses();
	int gearN = m_r.CountGearMeshes();
	int bodyUnits = m_loadUnits - (assetN + 12 + gearN + 8 + 24 + 4 + showUnits + m_avaLoadUnits);
	if (bodyUnits < 0) bodyUnits = 0;
	OpenLoadSlice(assetN);
	if (!m_r.LoadAssets()) { m_r.SetLoadPulse(NULL, NULL); m_loadLive = FALSE; return FALSE; }
	CloseLoadSlice();
	OpenLoadSlice(12);
	if (!BuildLibrary(m_r, m_lib)) { m_r.SetLoadPulse(NULL, NULL); m_loadLive = FALSE; return FALSE; }
	CloseLoadSlice();
	{
		char seen[MAX_PARTY][16];
		int nSeen = 0;
		for (int i = 0; i < MAX_PARTY; i++) {
			int ri = m_save.party[i];
			if (ri < 0 || ri >= MAX_ROSTER || !m_save.roster[ri].used) continue;
			const CharData& c = m_save.roster[ri];
			char nm[16];
			sprintf_s(nm, "%s", HumBodyName(c.gender == 1, CharModel(c)));
			int have = 0;
			for (int k = 0; k < nSeen; k++) if (!strcmp(seen[k], nm)) have = 1;
			if (have) continue;
			if (nSeen < MAX_PARTY) sprintf_s(seen[nSeen++], "%s", nm);
			OpenLoadSlice(48);
			m_r.EnsureBody(nm);
			CloseLoadSlice();
		}
		if (bodyUnits > nSeen * 48) {
			OpenLoadSlice(bodyUnits - nSeen * 48);
			CloseLoadSlice();
		}
	}
	OpenLoadSlice(gearN);
	m_r.LoadGearPack();
	CloseLoadSlice();
	OpenLoadSlice(8);
	m_r.LoadFacePack();
	CloseLoadSlice();
	OpenLoadSlice(24);
	m_r.LoadAvatarPack();
	CloseLoadSlice();
	OpenLoadSlice(4);
	m_r.LoadHairPack();
	CloseLoadSlice();
	m_loaded = TRUE;
	m_loadLive = FALSE;
	return TRUE;
}

void Game::Shutdown()
{
	ShutdownSnap();
	ReleaseLibrary(m_lib);
	m_r.Release();
	m_loaded = FALSE;
}

BOOL Game::Recover()
{
	if (m_recovering) return FALSE;
	if (m_recoverTries > 5) return FALSE;
	m_recovering = TRUE;
	m_recoverTries++;
	ReleaseLibrary(m_lib);
	m_r.Release();
	m_loaded = FALSE;
	m_qApply = TacQualityWanted(m_save);
	if (m_save.quality == TAC_Q_AUTO) { m_save.spare[2] = 6; m_qApply = 6; m_syncRun = TacHzIndexOf(60); }
	else m_syncRun = -1;
	m_syncArmN = 0;
	if (!m_r.Init(m_hwnd, m_qApply)) { m_recovering = FALSE; return FALSE; }
	if (!LoadEverything()) { m_recovering = FALSE; return FALSE; }
	InvalidatePortraits();
	if (m_screen == SC_BATTLE || m_screen == SC_RESULT) {
		m_importBind = 0;
		LoadBattleCast();
		m_importBind = 1;
		m_r.BuildTerrain(m_b.map);
		for (int i = 0; i < m_b.nUnits; i++) ActorForUnit(i);
		m_showBuilt = FALSE;
	} else {
		m_showBuilt = FALSE;
		BuildShowcase();
	}
	if (m_screen == SC_CREATE) RefreshPreview();
	m_recovering = FALSE;
	m_vsyncDue.QuadPart = 0;
	m_paceWait = FALSE;
	return TRUE;
}

void Game::Resize(int w, int h)
{
	m_w = max(8, w); m_h = max(8, h);
	m_ui = Clampf(min(m_w / 1280.f, m_h / 720.f), .62f, 2.2f);
	if (m_r.Ready()) m_r.Resize(m_w, m_h);
}

void Game::RefreshSurface()
{
	if (m_r.Ready()) m_r.RefreshSurface();
}

void Game::Persist()
{
	// デモ中のゴールドやドロップはセーブへ残さない。幕が開いて拠点に戻ったあとだけ書く。
	if (m_demo == 1 || m_demo == 2 || (m_demo == 3 && m_screen == SC_BATTLE)) return;
	SaveWrite(m_save);
}

void Game::ApplyAudio()
{
	TacAudioSetVol(m_save.bgmVol, m_save.seVol);
}

float Game::DrawSoundOpts(float x, float y, float w, float k, int* tip, float* tipY, float* tipX, float* tipW, float* tipH)
{
	if (k < .08f) k = .08f;
	float rh = U(32) * k, step = U(34) * k;
	auto mark = [&](int id, int tx, float rowY) {
		if (!tip) return;
		BOOL on = (m_mouseSeen && !m_navMode && Hit(x, rowY, w, rh)) || (m_navMode && m_focusId == id);
		if (on) {
			*tip = tx;
			if (tipY) *tipY = rowY;
			if (tipX) *tipX = x;
			if (tipW) *tipW = w;
			if (tipH) *tipH = rh;
		}
	};
	wchar_t v[16];
	swprintf_s(v, L"%d", m_save.bgmVol * 10);
	mark(ID_OPT_BGM, TX_BSH_BGM, y);
	if (int d = Sel(ID_OPT_BGM, x, y, w, rh, TT(TX_SET_BGM), v)) {
		m_save.bgmVol = Clampi(m_save.bgmVol + d, 0, 10);
		ApplyAudio();
	}
	y += step;
	swprintf_s(v, L"%d", m_save.seVol * 10);
	mark(ID_OPT_SE, TX_BSH_SE, y);
	if (int d = Sel(ID_OPT_SE, x, y, w, rh, TT(TX_SET_SE), v)) {
		m_save.seVol = Clampi(m_save.seVol + d, 0, 10);
		ApplyAudio();
		TacSfx(TS_OK_MENU);
	}
	y += step;
	static const int camTx[3] = { TX_SET_SLOW, TX_SET_Q_STD, TX_SET_FAST };
	int c = Clampi(m_save.camSpeed, 0, 2);
	mark(ID_OPT_CAM, TX_BSH_CAM, y);
	if (int d = Sel(ID_OPT_CAM, x, y, w, rh, TT(TX_SET_CAM), TT(camTx[c])))
		m_save.camSpeed = (c + d + 3) % 3;
	y += step;
	mark(ID_OPT_QUAL, TX_BSH_QUAL, y);
	if (Sel(ID_OPT_QUAL, x, y, w, rh, TT(TX_SET_QUAL), TT(savedata.tacBgmHires ? TX_QUAL_HI : TX_QUAL_OGG)))
		TacBgmQualitySet(savedata.tacBgmHires ? 0 : 1);
	return y + step;
}

int Game::PartyCap() const
{
	int c = m_save.partyCap;
	if (c < 5) c = 5;
	if (c > MAX_PARTY) c = MAX_PARTY;
	return c;
}
int Game::RosterCap() const
{
	int c = m_save.rosterCap;
	if (c < 20) c = 20;
	if (c > MAX_ROSTER) c = MAX_ROSTER;
	c -= c % 20;
	if (c < 20) c = 20;
	return c;
}
int Game::PartyCount() const
{
	int n = 0, cap = PartyCap();
	for (int i = 0; i < cap; i++) if (m_save.party[i] >= 0) n++;
	return n;
}
int Game::RosterCount() const
{
	int n = 0;
	for (int i = 0; i < MAX_ROSTER; i++) if (m_save.roster[i].used) n++;
	return n;
}

const wchar_t* Game::ClassName(int cls) const
{
	if (const wchar_t* t = ClassTitle(cls)) return t;
	return TT(ClassInfo(cls).nameTx);
}
float Game::FitTextPx(const wchar_t* s, float maxW, float px, int bold)
{
	if (!s || !s[0] || px <= 0.f || maxW <= 1.f) return px;
	enum { FIT_N = 512 };
	struct FitSlot { UINT h; int mw, pxq, b; float res; };
	static FitSlot s_fit[FIT_N];
	const int mwI = (int)(maxW * 4.f + 0.5f);
	const int pxI = (int)(px * 4.f + 0.5f);
	const int bI = bold ? 1 : 0;
	UINT hv = 2166136261u ^ (UINT)mwI ^ ((UINT)pxI << 12) ^ ((UINT)bI << 24);
	for (const wchar_t* p = s; *p; p++) { hv ^= (UINT)*p; hv *= 16777619u; }
	if (!hv) hv = 1;
	FitSlot& sl = s_fit[hv & (FIT_N - 1)];
	if (sl.h == hv && sl.mw == mwI && sl.pxq == pxI && sl.b == bI) return sl.res;
	float w = m_r.TextWidth(s, px, bold);
	if (w <= maxW) {
		sl.h = hv; sl.mw = mwI; sl.pxq = pxI; sl.b = bI; sl.res = px;
		return px;
	}
	float n = px * maxW / w;
	if (n > px) n = px;
	float floorPx = min(px, U(6.f));
	if (n < floorPx) n = floorPx;
	float w2 = m_r.TextWidth(s, n, bold);
	if (w2 > maxW && w2 > 1.f) {
		float n2 = n * maxW / w2;
		if (n2 < floorPx) n2 = floorPx;
		if (n2 < n) n = n2;
	}
	sl.h = hv; sl.mw = mwI; sl.pxq = pxI; sl.b = bI; sl.res = n;
	return n;
}

void Game::UnitTitle(const Unit& u, wchar_t* out, int n) const
{
	if (u.team == TEAM_PLAYER) swprintf_s(out, n, L"%s", u.ch.name);
	else {
		const MonsterDef& md = MonsterInfo(u.monster);
		const wchar_t* mark = UnitFoeMark(u);
		if (MonsterIsGiant(u.monster)) swprintf_s(out, n, L"%s%s", mark, MonsterLabel(u.monster));
		else if (UnitIsHumanFoe(u)) swprintf_s(out, n, L"%s%s", mark, HumFoeTitle(u));
		else if (md.look == LK_MESH) swprintf_s(out, n, L"%s%s", mark, MonsterLabel(u.monster));
		else if (md.nameB >= 0) swprintf_s(out, n, L"%s%s %s", mark, TT(md.nameTx), TT(md.nameB));
		else swprintf_s(out, n, L"%s%s", mark, TT(md.nameTx));
	}
}

// ============================================================ メインループ
int Game::QualityNow() const
{
	if (m_qApply >= 0) return m_qApply;
	return TacQualityWanted(m_save);
}

int Game::SyncNow() const
{
	if (m_syncRun == -2) return -2;
	if (m_syncRun >= 0) return Clampi(m_syncRun, 0, TAC_HZ_N - 1);
	if (m_save.quality == TAC_Q_AUTO) return TacHzIndexOf(60);
	return Clampi(TacVsync(m_save), 0, TAC_HZ_N - 1);
}

int Game::PaceHz() const
{
	if (m_syncRun == -2) return 15;
	return TacHzAt(SyncNow());
}

void Game::ApplyQualityNow(int q)
{
	q = Clampi(q, 0, 6);
	if (q == m_qApply) {
		m_r.SetQuality(q);
		return;
	}
	m_qApply = q;
	BOOL rebuilt = m_r.SetQuality(q);
	m_qCoolT = rebuilt ? 0.45f : 0.20f;
	m_qMissN = 0;
	m_qOkN = 0;
}

void Game::PickQuality(int delta)
{
	int q = TacQualityAt(TacQualitySlot(m_save.quality) + delta);
	m_qHold = -1;
	m_qMissN = 0;
	m_qOkN = 0;
	// 設定を変えたら細段は選んだ段の無印から始める。あとは性能に合わせて + / - へ滑らかに動く。
	if (q == TAC_Q_AUTO) {
		m_save.quality = TAC_Q_AUTO;
		m_save.spare[0] = 1;
		m_save.spare[1] = 0;
		m_save.spare[2] = 6;
		TacQualityEnsureAutoDefault(m_save);
		m_save.spare[2] = 6;
		m_syncRun = TacHzIndexOf(60);
		m_syncArm = 0;
		m_syncArmN = 0;
		m_qFine = TacTierNotch(6);
		m_qSlots = 0;
		m_r.SetQualityPlus(0);
		ApplyQualityNow(6);
	} else {
		m_save.quality = q;
		TacQualityUserLock(m_save);
		m_syncRun = -1;
		m_qFine = TacTierNotch(q);
		m_qSlots = 0;
		m_r.SetQualityPlus(0);
		ApplyQualityNow(q);
	}
	InvalidatePortraits();
}

void Game::PulseQuality(float work, float span)
{
	(void)work;
	if (m_screen == SC_LOADING || !m_loaded || !m_r.Ready()) return;
	int hz = (m_syncRun == -2) ? 15 : TacHzAt(SyncNow());
	if (hz < 15) hz = 15;
	if (m_qHz != hz) {
		m_qHz = hz;
		m_qMissN = 0;
		m_qOkN = 0;
		m_syncArmN = 0;
	}
	if (m_qCoolT > 0) return;
	if (m_fpsN < 8 || span <= 0.f) return;
	if (m_syncLock > 0) return;
	// 限界突破+0 を数フレームだけ入れて、次の拍へ上がれるかを見る。
	static int s_jab = 0, s_jabHz = 0, s_jabAge = 0, s_jabCool = 0, s_jabBack = 0, s_jabWait = 0, s_jabScreen = -1;
	static int s_jabGuard = 0, s_jabGuardHz = 0, s_jabGn = 0;
	static float s_jabG[8];
	if (m_qHold < 0) {
		s_jab = 0; s_jabAge = 0; s_jabCool = 0; s_jabWait = 0; s_jabGuard = 0; s_jabGn = 0;
	}
	// 実測が今の拍の9割に届かないときは1段だけ下げる。240の次は165。
	// 240のままだと合格が216fpsになり、170fps台でも最軽量から上がれない。
	// ジャブの数フレームと、上げた直後の猶予では古い平均で拍を落とさない。
	if (s_jab != 1 && s_jabGuard <= 0) {
		static int s_paceDn = 0;
		int lower = 0;
		// 表示 fps が拍の9割に届かない、では下げない。待ちで頭を押さえているあいだは届かないのが普通。
		// 描画そのものが今の拍に入らないときだけ、1段下げる。
		float paceMs = m_workAvg * 1000.f;
		float periodMs = 1000.f / (float)(hz > 0 ? hz : 60);
		if (hz > 60 && paceMs > 0.20f && paceMs > periodMs * 1.08f) {
			static const int kStep[] = { 60, 72, 90, 120, 144, 165, 240 };
			for (int s = 0; s < 7; ++s)
				if (kStep[s] < hz && kStep[s] > lower) lower = kStep[s];
		}
		if (lower >= 60) {
			if (++s_paceDn >= 8) {
				int idx = TacHzIndexOf(lower);
				m_syncRun = idx;
				m_qHz = TacHzAt(idx);
				m_qOkN = 0;
				m_qMissN = 0;
				if (m_qCoolT < 0.20f) m_qCoolT = 0.20f;
				s_paceDn = 0;
			}
			return;
		}
		s_paceDn = 0;
	}
	if (s_jabGuard > 0) {
		s_jabGuard--;
		int nowHz = (m_syncRun == -2) ? 15 : TacHzAt(SyncNow());
		if (s_jabGuardHz > 0 && nowHz < s_jabGuardHz && s_jabBack > TAC_NOTCH_LIMIT && m_qFine <= TAC_NOTCH_LIMIT) {
			m_qFine = s_jabBack;
			int q, plus;
			TacNotchSplit(m_qFine, q, plus);
			m_r.SetQualityPlus(plus);
			ApplyQualityNow(q);
			s_jabGuard = 0;
		}
	}
	BOOL autoOn = (m_save.quality == TAC_Q_AUTO);
	int wantedQ = TacQualityWanted(m_save);
	// 画質と拍を一緒に探る。自動は代表 Hz の天井まで。手動の限界突破は、指定した Hz が天井。
	// 限界突破までは画質を上げ、そこから +N を足す。+N のままでは次の拍の9割に届かず昇格が始まれない。
	// たまに限界突破+0を数フレームだけ入れて、GPU の ms が次の拍に入るなら拍を上げる。入らなければ +N を戻す。
	// 上げた拍が直後に落ちたときも +N を戻す。余白があるときだけ、以前の + を一度に戻す。
	// 戻した先では +N を上下して収める。無印まで落ちたときだけ拍を 1 段下げる。
	// 1/60 だけ特別で、標準、軽量、1/30 と行き来する。1/30 で標準に届いたら 1/60 へ戻す。
	if (autoOn || wantedQ == 6) {
		static const int kRep[] = { 30, 60, 72, 90, 120, 144, 165, 240 };
		const int nRep = (int)(sizeof(kRep) / sizeof(kRep[0]));
		const int kTiny = 0;                 // 最軽量（超軽量）
		const int kLight = TacTierNotch(0);  // 軽量
		const int kStd = TacTierNotch(1);    // 標準
		int capHz = 240;
		if (!autoOn) capHz = TacVsyncHz(m_save);
		if (capHz < 30) capHz = 30;
		auto nextUp = [&](int curHz) {
			int best = 0;
			for (int c = 0; c < nRep; ++c) {
				int h = kRep[c];
				if (h > curHz && h <= capHz && (best == 0 || h < best)) best = h;
			}
			if (capHz > curHz && capHz <= 540 && TacHzAt(TacHzIndexOf(capHz)) == capHz && (best == 0 || capHz < best))
				best = capHz;
			return best;
		};
		auto nextDn = [&](int curHz) {
			int best = 0;
			for (int c = 0; c < nRep; ++c) {
				int h = kRep[c];
				if (h >= 60 && h < curHz && h > best) best = h;
			}
			return best;
		};
		auto applyHz = [&](int nhz) {
			if (nhz < 15) nhz = 15;
			if (nhz > capHz) nhz = capHz;
			if (nhz <= 15) {
				m_syncRun = -2;
				m_qHz = 15;
			} else {
				int idx = TacHzIndexOf(nhz);
				m_syncRun = idx;
				m_qHz = TacHzAt(idx);
			}
			if (m_qCoolT < 0.20f) m_qCoolT = 0.20f;
			// 拍を変えた直後の平均は前の拍のままなので、次の判定に使わない。
			m_fpsN = 0;
			m_fpsI = 0;
			m_fpsWin = 0;
			m_workAvg = 0.f;
			m_fpsAt.QuadPart = 0;
			m_gpuN = 0;
			m_gpuI = 0;
		};
		auto applyNotch = [&](int next) {
			if (next < kTiny) next = kTiny;
			if (next > TAC_NOTCH_OPEN) next = TAC_NOTCH_OPEN;
			if (next == m_qFine) return;
			m_qFine = next;
			int q, plus;
			TacNotchSplit(next, q, plus);
			m_r.SetQualityPlus(plus);
			ApplyQualityNow(q);
		};
		if (m_syncRun == -1) {
			m_syncRun = TacHzIndexOf(autoOn ? 60 : capHz);
			m_syncArm = 0;
			m_qHold = 0;
		}
		// ノートなど、1/240 のまま 8fps のように全く届かないときは 1 段ずつ落とさず一気に下げる。
		// 1/60 標準 → まだ 30fps 前後なら 1/30 軽量 → まだ 8fps なら 1/15 標準。
		// 60fps 付近で届いている機械はここを通さず、これまでの細かい上げ下げのまま。
		if (autoOn && s_jab != 1) {
			float fpsNow = m_fps;
			if (fpsNow < 1.f && span > 0.001f && span < 0.40f) fpsNow = 1.f / span;
			float workMs = m_workAvg * 1000.f;
			static int s_bad = 0, s_up = 0;
			auto dive = [&](int hzTo, int notchTo) {
				applyHz(hzTo);
				applyNotch(notchTo);
				m_qHold = 0;
				m_qOkN = 0;
				m_qMissN = 0;
				m_syncArm = 0;
				m_syncArmN = 0;
				m_qSlots = 0;
				if (m_qCoolT < 0.45f) m_qCoolT = 0.45f;
				s_bad = 0;
				s_up = 0;
			};
			int curHz = (m_syncRun == -2) ? 15 : TacHzAt(m_syncRun);
			if (fpsNow > 0.f && curHz <= 15) {
				if (workMs > 0.f && workMs <= 20.f && fpsNow >= 13.f) {
					if (++s_up >= 8) dive(30, kLight);
				} else s_up = 0;
				return;
			}
			if (fpsNow > 0.f && curHz >= 72 && fpsNow < 22.f) {
				if (++s_bad >= 3) dive(60, kStd);
				return;
			}
			if (curHz >= 50 && curHz <= 70 && m_qFine >= kStd && m_qFine < TAC_NOTCH_LIMIT) {
				float gNow = m_r.GpuMs();
				if (gNow > 22.f && workMs > 22.f) {
					if (++s_bad >= 4) dive(30, kLight);
					return;
				}
			}
			if (fpsNow > 0.f && curHz <= 30 && fpsNow < 14.f) {
				if (++s_bad >= 4) dive(15, kStd);
				return;
			}
			s_bad = 0;
		}
		if (autoOn && m_syncRun == -2) return;
		float g = m_r.GpuMs();
		if (s_jab == 1 && m_screen != s_jabScreen) {
			s_jab = 0;
			s_jabAge = 0;
			s_jabGn = 0;
			s_jabCool = 180;
			if (s_jabBack > TAC_NOTCH_LIMIT) applyNotch(s_jabBack);
			return;
		}
		// GPU の印がまだ無いだけで戻ると、描画が 1ms でも拍が 1/120 のままになる。印が無くても描画 ms で上げる。
		// 表示の ms は 1 枚のまま。段の上げ下げだけ、直近の中央値を見る。1枚の 4.9 と 17.5 では動かさない。
		const bool gReady = m_gpuN >= 8;
		const float gUse = gReady ? TacRingMedian(m_gpuSpan, TAC_FPS_WIN, m_gpuN, m_gpuI) : g;
		int cur = (m_syncRun == -2) ? 15 : TacHzAt(m_syncRun);
		if (cur > capHz) {
			int fit = 30;
			for (int c = 0; c < nRep; ++c) if (kRep[c] <= capHz && kRep[c] > fit) fit = kRep[c];
			if (TacHzAt(TacHzIndexOf(capHz)) == capHz) fit = capHz;
			applyHz(fit);
			m_qOkN = 0;
			m_qMissN = 0;
			m_qHold = 0;
			return;
		}
		if (cur < 15) cur = 15;
		float period = 1000.f / (float)cur;
		if (s_jab == 1) {
			if (g > 0.05f && s_jabGn < 8) s_jabG[s_jabGn++] = g;
			if (g <= 0.05f) {
				if (++s_jabAge < 12) return;
				s_jab = 0;
				s_jabAge = 0;
				s_jabGn = 0;
				s_jabCool = 180;
				if (s_jabBack > TAC_NOTCH_LIMIT) applyNotch(s_jabBack);
				return;
			}
			if (++s_jabAge < 8) return;
			// +0 の 8 枚の中央値に入り、かつ今の平均 fps がその拍の 9 割に届くときだけ上げる。
			// 1 枚の短い ms だけで 120 にすると、次の拍で落ちて往復する。
			float jabG = (s_jabGn >= 4) ? TacRingMedian(s_jabG, 8, s_jabGn, s_jabGn) : 0.f;
			s_jabGn = 0;
			float drawMs = m_workAvg * 1000.f;
			int best = 0;
			for (int c = 0; c < nRep; ++c) {
				int h = kRep[c];
				if (h <= cur || h > capHz) continue;
				float room = 1000.f / (float)h;
				if (jabG > 0.5f && jabG <= room * 1.02f && drawMs > 0.05f && drawMs <= room * 0.92f && h > best) best = h;
			}
			if (capHz > cur && capHz <= 540 && TacHzAt(TacHzIndexOf(capHz)) == capHz) {
				float room = 1000.f / (float)capHz;
				if (jabG > 0.5f && jabG <= room * 1.02f && drawMs > 0.05f && drawMs <= room * 0.92f && capHz > best) best = capHz;
			}
			int back = s_jabBack;
			s_jab = 0;
			s_jabAge = 0;
			if (best <= cur) {
				if (back > TAC_NOTCH_LIMIT) applyNotch(back);
				s_jabCool = 220;
				m_qOkN = 0;
				m_qMissN = 0;
				return;
			}
			applyHz(best);
			s_jabGuard = 50;
			s_jabGuardHz = best;
			s_jabCool = 150;
			s_jabWait = 0;
			m_qHold = 0;
			m_qOkN = 0;
			m_qMissN = 0;
			m_syncArmN = 0;
			return;
		}
		int up = nextUp(cur);
		int dn = nextDn(cur);
		(void)up;
		float cpuMs = m_workAvg * 1000.f;
		const bool gpuOver = gReady && gUse > period * 1.02f;
		// GPU が余裕なのに CPU 側だけ長いのは待ち。画質を落とすと段が往復する。
		const bool cpuOver = gReady && cur > 30 && cpuMs > period * 1.15f && gUse > period * 0.85f;
		const bool over = gpuOver || cpuOver;
		const bool drawFits60 = g <= 13.33f && (cpuMs <= 0.05f || cpuMs <= 16.f);
		int notch = m_qFine;
		if (notch > TAC_NOTCH_OPEN) notch = TAC_NOTCH_OPEN;
		if (m_qHold < 0) m_qHold = 0;
		if (notch >= TAC_NOTCH_LIMIT) {
			if (m_qSlots < notch) m_qSlots = notch;
			if (m_qSlots < TAC_NOTCH_LIMIT) m_qSlots = TAC_NOTCH_LIMIT;
			if (m_qSlots > TAC_NOTCH_OPEN) m_qSlots = TAC_NOTCH_OPEN;
		} else m_qSlots = 0;
		const int held = (notch >= TAC_NOTCH_LIMIT) ? m_qSlots : 0;
		(void)drawFits60;
		// 描画 ms が収まるいちばん速い拍へ。8.3ms なら 1/120。待ちで潰した fps も GPU 印も見ない。
		if (cpuMs > 0.05f && cur >= 30 && cur < capHz) {
			int best = cur;
			for (int c = 0; c < nRep; ++c) {
				int h = kRep[c];
				if (h <= cur || h > capHz) continue;
				float room = 1000.f / (float)h;
				if (cpuMs <= room + 0.25f && h > best) best = h;
			}
			if (best > cur) {
				applyHz(best);
				return;
			}
		}
		const bool overNow = over && !(cpuMs > 0.05f && cpuMs <= period);
		float slackLine = 0.90f;
		const bool slack = gReady && gUse <= period * slackLine;
		if (m_qHold == 4) {
			if (!overNow) m_syncArmN++;
			else m_syncArmN = 0;
			if (m_syncArmN >= 90) {
				m_qHold = 0;
				m_syncArm = 0;
				m_syncArmN = 0;
			}
		} else if (m_qHold == 0 && notch >= TAC_NOTCH_LIMIT && !overNow)
			m_syncArmN++;
		int wantHz = 0;
		if (notch >= TAC_NOTCH_LIMIT && cur > 30 && m_qHold == 0 && m_syncArmN >= 90) {
			int h = nextUp(cur);
			float room = (h > 0) ? (1000.f / (float)h) : 0.f;
			if (h > cur && h <= capHz && h != m_syncArm && cpuMs > 0.05f && cpuMs <= room * 0.92f
				&& (!gReady || gUse <= room))
				wantHz = h;
		}
		if (s_jabCool > 0) s_jabCool--;
		if (s_jab == 0 && s_jabCool == 0 && wantHz == 0 && m_qHold == 0 && notch > TAC_NOTCH_LIMIT && cur > 30 && cur < capHz) {
			int h = nextUp(cur);
			if (h > cur && h <= capHz && h != m_syncArm) {
				float room = 1000.f / (float)h;
				if (cpuMs > room * 0.92f || (gReady && gUse > room)) {
					if (++s_jabWait >= 90) {
						s_jabWait = 0;
						s_jab = 1;
						s_jabHz = h;
						s_jabAge = 0;
						s_jabGn = 0;
						s_jabScreen = m_screen;
						s_jabBack = notch;
						applyNotch(TAC_NOTCH_LIMIT);
						m_qOkN = 0;
						m_qMissN = 0;
						return;
					}
				} else s_jabWait = 0;
			}
		} else if (wantHz > 0) s_jabWait = 0;
		if (notch < kTiny) {
			applyNotch(kTiny);
			m_qOkN = 0;
			m_qMissN = 0;
			m_qHold = 0;
			return;
		}
		int nextN = notch;
		int nextH = cur;
		int holdOut = m_qHold;
		if (m_qHold == 1) {
			if (overNow) { m_qMissN++; m_qOkN = 0; }
			else { m_qOkN++; m_qMissN = 0; }
			int needM = (gUse > period * 1.20f) ? 2 : 4;
			if (cpuOver && !gpuOver) needM = (cur >= 72) ? 1 : 2;
			if (overNow && m_qMissN >= needM) {
				if (dn > 0) nextH = dn;
				else if (cur > 60) nextH = 60;
				nextN = held > 0 ? held : TAC_NOTCH_LIMIT;
				m_syncArm = cur;
				holdOut = 4;
				m_syncArmN = 0;
			} else if (!overNow && m_qOkN >= 8) {
				// 昇格先が +0 で収まっても、以前の + を全部戻すと拍が落ちる。余白があるときだけ戻す。
				nextN = TAC_NOTCH_LIMIT;
				if (held > TAC_NOTCH_LIMIT && gReady && gUse <= period * 0.72f && (cpuMs <= 0.05f || cpuMs <= period * 0.72f))
					nextN = held;
				holdOut = 0;
			} else return;
		} else if (overNow) {
			m_qMissN++;
			m_qOkN = 0;
			int needM = (gUse > period * 1.20f) ? 3 : 6;
			if (cur >= 90 && (gUse > period * 1.05f || cpuMs > period * 1.08f)) needM = 1;
			if (cpuOver && !gpuOver) needM = (cur >= 72) ? 1 : 2;
			if (m_qMissN < needM) return;
			if (notch >= TAC_NOTCH_LIMIT && cur > 60 && dn > 0) {
				m_syncArm = cur;
				nextH = dn;
				nextN = held > 0 ? held : notch;
				holdOut = 4;
				m_syncArmN = 0;
			} else if (notch > TAC_NOTCH_LIMIT && cur <= 60) {
				nextN = notch - 1;
				holdOut = 0;
			} else if (cur > 60 && dn > 0) {
				m_syncArm = cur;
				nextH = dn;
				holdOut = 0;
			} else if (cur > 30) {
				// GPU が拍に収まっているときは段を限界突破より下へ落とさない。CPU の待ちで最高へ落ちていた。
				if (notch > TAC_NOTCH_LIMIT) { nextN = notch - 1; holdOut = 0; }
				else if (gpuOver && notch > kLight) { nextN = notch - 1; holdOut = 0; }
				else if (gpuOver) { nextH = 30; nextN = kLight; holdOut = 0; }
				else { m_qMissN = 0; return; }
			} else if (notch > kTiny) {
				nextN = notch - 1;
				holdOut = 0;
			} else { m_qMissN = 0; return; }
		} else {
			int leave = 60;
			if (leave > capHz) leave = capHz;
			const bool holdStd30 = (cur > 15 && cur <= 30 && notch >= kStd && leave > 30);
			if (!slack && !holdStd30 && !(wantHz && m_qHold == 0 && notch >= TAC_NOTCH_LIMIT)) {
				m_qOkN = 0;
				m_qMissN = 0;
				return;
			}
			m_qOkN++;
			m_qMissN = 0;
			int need = (gReady && gUse <= 8.5f) ? 3 : 10;
			const float fit60 = (1000.f / 60.f) * 0.80f;
			if (holdStd30) {
				need = (gReady && gUse <= fit60) ? 4 : 10;
				nextH = leave;
				holdOut = 0;
			} else if (cur <= 30) {
				if (slack && gUse <= fit60 && leave >= 60) {
					nextH = 60;
					holdOut = 0;
					need = 4;
				} else if (notch < kStd && slack) {
					nextN = notch + 1;
					holdOut = 0;
				} else { m_qOkN = 0; return; }
			} else if (notch < TAC_NOTCH_LIMIT && slack) {
				nextN = notch + 1;
				holdOut = 0;
			} else if (wantHz && m_qHold == 0 && notch >= TAC_NOTCH_LIMIT) {
				need = 4;
				nextN = TAC_NOTCH_LIMIT;
				nextH = wantHz;
				holdOut = 1;
				m_syncArmN = 0;
			} else if (slack && cpuMs <= period && notch >= TAC_NOTCH_LIMIT && notch < TAC_NOTCH_OPEN) {
				// 実時間が今の拍を超えているあいだは足さない。GPU の ms だけ見るとテッセだけ増える。
				need = 8;
				nextN = notch + 1;
				holdOut = 0;
			} else {
				m_qOkN = 0;
				return;
			}
			if (m_qOkN < need) return;
		}
		if (nextN != notch) applyNotch(nextN);
		if (nextH != cur) applyHz(nextH);
		if (nextN >= TAC_NOTCH_LIMIT && m_qSlots < nextN) m_qSlots = nextN;
		m_qHold = holdOut;
		m_qOkN = 0;
		m_qMissN = 0;
		return;
	}
	// 保存の拍に実測が届いていないあいだは、上で下げた段を残す。毎フレーム -1 に戻すと 1/240 に張り付く。
	if (!(m_fps > 1.f && TacVsyncHz(m_save) > 60 && m_fps < (float)TacVsyncHz(m_save) * 0.90f))
		m_syncRun = -1;

	// 限界突破以外の手動段。届いているときの拍は保存のまま、細分だけを上下する。
	int ceilQ = TacQualityWanted(m_save);
	int ceilNotch = TacTierCeilNotch(ceilQ);
	int floorNotch = TAC_NOTCH_FLOOR;
	int notch = m_qFine;
	if (notch < floorNotch) notch = floorNotch;
	if (notch > ceilNotch) notch = ceilNotch;

	float period = 1.f / (float)hz;
	float okLine = (float)hz * 0.90f;
	if (m_fps >= okLine || span <= period * 1.15f) { m_qOkN++; m_qMissN = 0; }
	else if (m_fps < (float)hz * 0.78f && span > period * 1.28f) { m_qMissN++; m_qOkN = 0; }

	// 上げは慎重、下げは素早く。往復を避ける。上位段ほど上げに時間をかける（上位は重い）。
	int needMiss = 12;
	int needOk = (notch >= TAC_NOTCH_LIMIT) ? 40 : (notch >= 16 ? 30 : 22);
	int next = notch;
	if (m_qMissN >= needMiss) { if (notch > floorNotch) next = notch - 1; m_qMissN = 0; }
	else if (m_qOkN >= needOk) { if (notch < ceilNotch) next = notch + 1; m_qOkN = 0; }
	if (next < floorNotch) next = floorNotch;
	if (next > ceilNotch) next = ceilNotch;
	if (next != m_qFine) {
		m_qFine = next;
		int q, plus;
		TacNotchSplit(next, q, plus);
		m_r.SetQualityPlus(plus);
		ApplyQualityNow(q);   // 粗段が変わるときだけ作り直すが、footprint は同形なので実際は軽い。
	}
}

void Game::Tick(float dt)
{
	m_textPad = 0;
	SanitizeTextFocus();
	if (m_slotBusy) return;
	if (m_slotJob) {
		int job = m_slotJob;
		m_slotJob = 0;
		m_slotBusy = 1;
		RunSlotFile(job);
		m_slotBusy = 0;
	}
	dt = Clampf(dt, 0, .1f);
	m_time += dt;
	if (!m_demo) {
		// 拠点でカーソルもボタンも止まっていれば、10秒でデモへ。戦闘の途中からは始めない。
		BOOL idleHome = m_screen == SC_BASE && !m_shop && !m_codex && !m_slotUi && !m_showHelp
			&& !m_mapLook && !m_sortieAsk && !m_sellAsk && !m_textFocus && !m_baseOpt && !m_confirmDelete
			&& m_jobRedo != 1 && m_jobRedo != 3;
		if (idleHome) {
			m_idleT += dt;
			if (m_idleT >= 10.f) DemoBegin();
		} else m_idleT = 0;
	}
	if (m_demo) TickDemo(dt);
	if (m_stageGate) TickStageLoad(dt);
	if (m_qCoolT > 0) m_qCoolT -= dt;
	if (m_syncLock > 0) m_syncLock -= dt;
	BOOL holdGame = FALSE;
	if (m_screen == SC_LOADING) {
		// 起動時は窓表示直後の BootGraphics で既にロード絵を出しているので、1 拍で資産読込へ入る
		if (m_loadFrames++ >= 1) {
			if (!LoadEverything()) { m_r.DropLoadSky(); m_screen = SC_FAIL; m_loadLive = FALSE; }
			else {
				m_loadLive = TRUE;
				int ava = m_avaLoadUnits;
				if (ava < 0) ava = 0;
				int left = m_loadUnits - m_loadHave - ava;
				if (left < 1) left = 1;
				OpenLoadSlice(left);
				EnterBase();
				m_screen = SC_LOADING;
				CloseLoadSlice();
				WarmHomeAvatars();
				NoteLoad(1000);
				m_r.DropLoadSky();
				m_screen = m_jobForce ? SC_EVOLVE : SC_BASE;
				// 起動直後の平均は 0 のままだと、測る前に冷えている扱いで段を落とす。
				// ホームの最初の3フレームは品質を動かさず全開で描き、その平均でリングを埋める。
				if (m_screen == SC_BASE) {
					m_fpsBoot = 3;
					m_fpsN = 0;
					m_fpsI = 0;
					m_fpsWin = 0;
					m_fps = 0;
					m_workAvg = 0;
					m_gpuN = 0;
					m_gpuI = 0;
					m_fpsAt.QuadPart = 0;
				}
				m_r.SetLoadPulse(NULL, NULL);
				m_loadLive = FALSE;
				if (m_qCoolT < 0.8f) m_qCoolT = 0.8f;
				OmakeTacticsPumpInput();
				PrepareMenuPortraits();
				RenderPortraits();
				holdGame = FALSE;
			}
		}
	}
	if (m_r.Ready() && m_r.DeviceLost()) {
		if (m_recovering) return;
		if (!Recover()) { m_screen = SC_FAIL; return; }
	}
	float gdt = dt * ((m_fastFwd && !m_demo) ? 3.f : 1.f);
	if (m_stageGate == 1 || m_stageGate == 2) {
		// 包みと読込のあいだは進行しない。描画は止めない。
	} else switch (m_screen) {
	case SC_BASE: case SC_PARTY: case SC_EVOLVE: case SC_CREATE: UpdateBase(dt); break;
	case SC_BATTLE: UpdateBattle(m_showHelp ? 0 : gdt); break;
	case SC_RESULT: UpdateBase(dt); break;
	default: break;
	}
	float wdt = (m_screen == SC_BATTLE) ? gdt : dt;
	TickClimate(wdt);
	UpdateParticles(wdt);
	TickAeolian(wdt);
	UpdateDebris(wdt);
	if (m_hitScreenT > 0.f) m_hitScreenT = max(0.f, m_hitScreenT - dt);
	if (m_critScreenT > 0.f) m_critScreenT = max(0.f, m_critScreenT - dt);
	if (m_fairyScreenT > 0.f) m_fairyScreenT = max(0.f, m_fairyScreenT - dt);
	if (m_fairyFxT > 0.f) m_fairyFxT = max(0.f, m_fairyFxT - (m_screen == SC_BATTLE ? gdt : dt));
	for (int hi = 0; hi < MAX_UNITS; hi++) if (m_hurtT[hi] > 0.f) m_hurtT[hi] = max(0.f, m_hurtT[hi] - dt);
	for (int hi = 0; hi < MAX_PARTY; hi++) if (m_showHurtT[hi] > 0.f) m_showHurtT[hi] = max(0.f, m_showHurtT[hi] - dt);
	if (m_evFlash > 0) m_evFlash = max(0.f, m_evFlash - dt);
	if (m_evoCut) {
		float prev = m_evoT;
		m_evoT += dt;
		if (prev < 1.4f && m_evoT >= 1.4f) TacSfx(TS_PROMOTE);
		if (m_evoT >= 6.4f) m_evoCut = 0;
	}
	SyncBgm();
	if (m_wantClose) return;
	if (!m_r.Ready()) return;
	if (holdGame) return;
	if (!m_r.FrameReady()) return;
	LARGE_INTEGER t0, t1, freq;
	QueryPerformanceFrequency(&freq);
	QueryPerformanceCounter(&t0);
	int paceHz = PaceHz();
	if (paceHz < 15) paceHz = 15;
	RenderFrame();
	LARGE_INTEGER tPr;
	QueryPerformanceCounter(&tPr);
	if (!m_r.ConsumeAvaFlash()) m_r.Present(1, paceHz);
	if (m_goHome) {
		m_goHome = FALSE;
		if (m_demo) DemoLeave();
		else GoHomeFromBattle();
	}
	LARGE_INTEGER tPost;
	QueryPerformanceCounter(&tPost);
	QueryPerformanceFrequency(&freq);
	m_r.EndFrameTextGc();
	// Present の終わりから次の Present の終わりが fps。戻った直後は非同期なので描画だけの時間。
	// キューが満杯で Present だけ止まったときは、その待ちを描画に数えない。
	double freqD = freq.QuadPart ? (double)freq.QuadPart : 1.0;
	double submit = (double)(tPr.QuadPart - t0.QuadPart) / freqD;
	double post = (double)(tPost.QuadPart - t0.QuadPart) / freqD;
	double shown = (post - submit > 0.002) ? submit : post;
	if (shown < 0) shown = 0;
	float work = (float)shown;
	float span = 0.f;
	float busy = (float)shown;
	if (m_fpsAt.QuadPart && freq.QuadPart) {
		span = (float)((double)(tPost.QuadPart - m_fpsAt.QuadPart) / freqD);
		// 来た間隔は長さで捨てない。リングに入っている本数で割ったものが平均。
		// 起動の3フレームは全開のまま測り、平均が揃ってからリング全体へ広げる。それまでは段を動かさない。
		if (span > 0.f && m_fpsBoot > 0) {
			int slot = 3 - m_fpsBoot;
			if (slot >= 0 && slot < 3) {
				m_fpsSpan[slot] = span;
				m_workSpan[slot] = busy > 0.f ? busy : 0.f;
			}
			m_fpsBoot--;
			if (m_fpsBoot == 0) {
				float sum = m_fpsSpan[0] + m_fpsSpan[1] + m_fpsSpan[2];
				float wsum = m_workSpan[0] + m_workSpan[1] + m_workSpan[2];
				float mean = sum / 3.f;
				float wmean = wsum / 3.f;
				for (int i = 0; i < TAC_FPS_WIN; ++i) {
					m_fpsSpan[i] = mean;
					m_workSpan[i] = wmean;
				}
				m_fpsN = TAC_FPS_WIN;
				m_fpsI = 0;
				m_fpsWin = mean * (float)TAC_FPS_WIN;
				m_workAvg = wmean;
				if (mean > 0.f) m_fps = 1.f / mean;
				span = mean;
				m_fpsBoot = -1;
			}
		} else if (span > 0.f) {
			m_fpsSpan[m_fpsI] = span;
			m_workSpan[m_fpsI] = busy > 0.f ? busy : 0.f;
			m_fpsI = (m_fpsI + 1) % TAC_FPS_WIN;
			if (m_fpsN < TAC_FPS_WIN) m_fpsN++;
			float gNow = m_r.GpuMs();
			if (gNow > 0.05f) {
				m_gpuSpan[m_gpuI] = gNow;
				m_gpuI = (m_gpuI + 1) % TAC_FPS_WIN;
				if (m_gpuN < TAC_FPS_WIN) m_gpuN++;
			}
			float sum = 0.f, wsum = 0.f;
			int idx = m_fpsI;
			for (int k = 0; k < m_fpsN; ++k) {
				idx = (idx + TAC_FPS_WIN - 1) % TAC_FPS_WIN;
				sum += m_fpsSpan[idx];
				wsum += m_workSpan[idx];
			}
			float mean = sum / (float)m_fpsN;
			m_workAvg = wsum / (float)m_fpsN;
			if (mean > 0.f) m_fps = 1.f / mean;
			m_fpsWin = sum;
			span = mean;
		}
	}
	m_fpsAt = tPost;
	// Present(0) は待たない。平均の m_fpsAt とは別の、この周だけの時計で残りを見る。
	// 起点から一拍を超えていたら待たない。超えた周に、もう一拍足すと GPU が半分か空く。
	{
		int waitHz = m_paceFg ? paceHz : 30;
		if (waitHz < 15) waitHz = 15;
		LONGLONG per = (LONGLONG)((1.0 / (double)waitHz) * freqD);
		if (per < 1) per = 1;
		LONGLONG origin = m_vsyncDue.QuadPart;
		m_paceWait = FALSE;
		if (freq.QuadPart && origin && tPost.QuadPart > origin) {
			LONGLONG used = tPost.QuadPart - origin;
			if (used < per) {
				m_vsyncDue.QuadPart = origin + per;
				if (m_vsyncDue.QuadPart > tPost.QuadPart)
					m_paceWait = TRUE;
			}
		}
	}
	if (m_fpsBoot > 0) return;
	if (!m_r.PresentBusy())
		PulseQuality(work, span);
}

void Game::BeginPaceLoop()
{
	QueryPerformanceCounter(&m_vsyncDue);
	m_paceWait = FALSE;
}

BOOL Game::TakePaceDue(LARGE_INTEGER& due)
{
	if (!m_paceWait) return FALSE;
	m_paceWait = FALSE;
	due = m_vsyncDue;
	return due.QuadPart > 0;
}

	static_assert(TAC_BGM_MARCHEN - TAC_BGM_PLAINS + 1 == TH_COUNT, "地形BGM");
// 拠点=tactics.ogg。戦闘は地形ごとの tacticsgame*.ogg、無ければ tacticsgame.ogg。
// 勝利目前は二つのうちどちらか。両方は要らない。距離も匹数も見ない。開幕の体力では切り替えない。
// ボスが1体なら、その残りHPが最大の60%未満。2体以上いるあいだは、生存ボスの合計が最大合計の50%未満。
// または、全敵（ボスを含む）の今のHP合計が、全敵の最大HP合計の30%以下。倒した敵の最大HPは分母に残す。
// 着弾の見た目HPで切り、ダメージを与えた瞬間に組み直す。敗北寸前は与えた時と受けた時。
// 敗北寸前は味方の残りHPが最大の33%未満、または死者が人数の半数以上。条件を外れた着弾で戻す。
// 解決済みの実HPでは切り替えない。カットシーンに入る前や、多段の次の段の前には曲を変えない。
// 段ごとに着弾した見た目HPで、勝利目前と勝利をその都度判定する。
// 勝利確定とリザルトは tacticsgameclear。店=tacticsshop、作成・編成・進化=tacticsmake。テンポは変えない。
void Game::SyncBgm()
{
	if (m_screen == SC_BATTLE && m_phase == PH_OVER && !m_victory) {
		TacBgmFadeOut();
		return;
	}
	if (m_screen != SC_BATTLE && !(m_screen == SC_RESULT && m_victory)) {
		m_bgmWatch = -1;
		m_bgmHoldWin = 0;
		m_bgmHoldDanger = 0;
	}
	int scene = TAC_BGM_HUB;
	if (m_screen == SC_BATTLE || (m_screen == SC_RESULT && m_victory)) {
		int alive = m_b.AliveCount(TEAM_ENEMY);
		int players = m_b.AliveCount(TEAM_PLAYER);
		int all = 0;
		int hp = 0, mx = 0, partyN = 0, deadN = 0;
		long long eHp = 0, eMx = 0, bHp = 0, bMx = 0;
		int bossN = 0;
		for (int i = 0; i < m_b.nUnits; i++) {
			const Unit& u = m_b.u[i];
			if (u.team == TEAM_ENEMY) {
				all++;
				int em = max(1, u.ch.stat[S_HP]);
				eMx += em;
				float shown = (m_phase == PH_ACTION) ? m_dispHp[i] : (float)((u.alive && u.hp > 0) ? u.hp : 0);
				if (shown < 0.f) shown = 0.f;
				long long cur = (long long)(shown + 0.5f);
				if (cur < 0) cur = 0;
				if (cur > em) cur = em;
				eHp += cur;
				if (u.boss && cur > 0) { bossN++; bHp += cur; bMx += em; }
			}
			if (u.team != TEAM_PLAYER) continue;
			partyN++;
			mx += max(1, u.ch.stat[S_HP]);
			if (u.alive && u.hp > 0) hp += u.hp;
			else deadN++;
		}
		int bosses = 0, bossesUp = 0;
		int visFoe = 0, visBoss = 0, visAny = 0;
		for (int i = 0; i < m_b.nUnits; i++) {
			const Unit& u = m_b.u[i];
			if (u.team != TEAM_ENEMY || !u.boss) continue;
			bosses++;
			if (u.alive && u.hp > 0) bossesUp++;
		}
		if (m_phase == PH_ACTION) {
			for (int i = 0; i < m_b.nUnits; i++) {
				const Unit& u = m_b.u[i];
				if (u.team != TEAM_ENEMY) continue;
				visAny = 1;
				if (m_dispHp[i] <= 0.5f) continue;
				visFoe = 1;
				if (u.boss) visBoss = 1;
			}
		}
		// 攻撃の再生中は、まだ画面に残っているHPだけで勝敗を見る。実HPは段の最初に全部減っている。
		if (m_phase != PH_ACTION && bosses > 0 && bossesUp == 0 && players > 0) m_bossDown = 1;
		int fightWon = (m_victory == 1) || (m_screen == SC_RESULT) || (m_phase != PH_ACTION && m_bossDown && players > 0) || (m_phase != PH_ACTION && alive == 0 && all > 0 && players > 0);
		int killCut = 0;
		if (m_phase == PH_ACTION && visAny && ((bosses > 0 && !visBoss) || (bosses == 0 && !visFoe))) killCut = 1;
		int nearWin = 0;
		if (m_screen == SC_BATTLE && !fightWon) {
			int bossLow = 0;
			if (bossN >= 2) bossLow = (bHp * 2 < bMx) ? 1 : 0;
			else if (bossN == 1) bossLow = (bHp * 5 < bMx * 3) ? 1 : 0;
			int poolLow = (eMx > 0 && eHp * 10 <= eMx * 3) ? 1 : 0;
			nearWin = (bossLow || poolLow || killCut) ? 1 : 0;
		}
		if (killCut && players > 0) fightWon = 1;
		const int lowHp = mx > 0 && (long long)hp * 100 < (long long)mx * 33;
		const int halfDown = partyN > 0 && deadN * 2 >= partyN;
		int dangerNow = 0;
		if (fightWon || players <= 0 || m_phase == PH_OVER) dangerNow = 0;
		else if (m_screen == SC_BATTLE) dangerNow = (lowHp || halfDown) ? 1 : 0;
		if (m_bgmWatch < 0 && m_bgmTick == 0) {
			m_bgmWatch = 0;
		} else if (m_bgmTick != m_bgmWatch) {
			m_bgmWatch = m_bgmTick;
			m_bgmHoldWin = nearWin;
			m_bgmHoldDanger = dangerNow;
		}
		if (fightWon) {
			m_bgmHoldDanger = 0;
			m_bgmHoldWin = 1;
			m_bgmWatch = m_bgmTick;
		}
		m_b.bgmWin = m_bgmHoldWin;
		const int fewLeft = m_bgmHoldWin != 0;
		int th = Clampi(m_b.map.theme, 0, TH_COUNT - 1);
		scene = TAC_BGM_PLAINS + th;
		if (fewLeft) scene = TAC_BGM_WIN;
		if (fightWon) scene = TacBgmHas(TAC_BGM_CLEAR) ? TAC_BGM_CLEAR : TAC_BGM_WIN;
		if (m_bgmHoldDanger && m_screen == SC_BATTLE && m_phase != PH_OVER && !fightWon && TacBgmHas(TAC_BGM_DANGER))
			scene = TAC_BGM_DANGER;
	} else if (m_shop) {
		scene = TAC_BGM_SHOP;
	} else if (m_screen == SC_CREATE || m_screen == SC_PARTY || m_screen == SC_EVOLVE) {
		scene = TAC_BGM_MAKE;
	}
	static int lastScene = -999;
	if (scene != lastScene) {
		TacBgmScene(scene);
		lastScene = scene;
		// デモは勝利目前の曲へ切り替わった瞬間に切る。危険曲へ上書きされたフレームでは切らない。
		if (m_demo == 2 && (scene == TAC_BGM_WIN || scene == TAC_BGM_CLEAR)) DemoLeave();
	}
	TacBgmTempo(1.f);
}

float TacFloodSurfaceY(const Battle& b);

static V3 GameHourLightDir(V3 base, int hr)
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

static V3 PickScenicStageSpot(const Map& m)
{
	static DWORD s_seed = 0;
	static int s_theme = -999, s_px = -999, s_pz = -999;
	static V3 s_cached = { 32.5f, 0.f, 32.5f };
	int px0 = Clampi(m.pStartX[0], 4, MAPN - 5);
	int pz0 = Clampi(m.pStartZ[0], 4, MAPN - 5);
	if (s_seed == m.seed && s_theme == m.theme && s_px == px0 && s_pz == pz0)
		return s_cached;
	int bestX = px0, bestZ = pz0;
	float bestScore = -1e9f;
	for (int pass = 0; pass < 2; pass++) {
		int x0 = (pass == 0) ? 7 : 4, x1 = (pass == 0) ? (MAPN - 8) : (MAPN - 5);
		int z0 = (pass == 0) ? 8 : 4, z1 = (pass == 0) ? (MAPN - 12) : (MAPN - 5);
		for (int z = z0; z <= z1; z++) {
			for (int x = x0; x <= x1; x++) {
				const Cell& c = m.At(x, z);
				if (c.t == T_VOID || c.t == T_CHASM || c.t == T_LAVA) continue;
				if (TerrainInfo(c.t).costFoot >= 99 && c.t != T_WATER) continue;
				if (pass == 0 && (c.prop != 0 || c.t == T_FOREST || CellLayN(c) > 1)) continue;
				float y = m.StandY(x, z);
				float dStart2 = (float)((x - px0) * (x - px0) + (z - pz0) * (z - pz0));
				float sc = 120.f - min(dStart2, 480.f) * 0.045f;
				if (c.prop != 0) sc -= 260.f;
				if (c.t == T_FOREST) sc -= 95.f;
				else if (c.t == T_WATER) sc -= (m.theme == TH_SEABED || m.theme == TH_FALLS) ? 18.f : 52.f;
				else if (c.t == T_SWAMP) sc -= 22.f;
				else if (c.t == T_ROAD || c.t == T_PLAIN || c.t == T_SNOW || c.t == T_SAND) sc += 22.f;
				else if (c.t == T_HILL || c.t == T_RUINS || c.t == T_BRIDGE) sc += 16.f;
				if (CellLayN(c) > 1) sc -= 70.f;
				// 足元周囲3x3: 平坦でプロップ・樹木・上層屋根が無く足場が見やすい場所を優先
				for (int nz = -1; nz <= 1; nz++) for (int nx = -1; nx <= 1; nx++) {
					if (!nx && !nz) continue;
					const Cell& nc = m.At(x + nx, z + nz);
					if (nc.t == T_VOID || nc.t == T_CHASM) sc -= 14.f;
					else if (nc.t == T_FOREST) sc -= 18.f;
					if (nc.prop != 0) sc -= 28.f;
					if (CellLayN(nc) > 1) sc -= 20.f;
					float ny = m.TopY(x + nx, z + nz);
					float dy = fabsf(ny - y);
					if (dy > 0.35f) sc -= dy * (ny > y ? 16.f : 6.f);
				}
				// カメラ側(-Z方向): 手前の壁・段差・木・テント等が一切被らない見通しを確保
				for (int dz = 1; dz <= 7; dz++) {
					int span = (dz <= 3) ? 1 : 2;
					for (int dx = -span; dx <= span; dx++) {
						int cx = x + dx, cz = z - dz;
						if (!Map::In(cx, cz)) continue;
						const Cell& fc = m.At(cx, cz);
						float w = (dx == 0) ? 1.f : 0.45f;
						if (fc.t == T_FOREST) sc -= ((dz <= 3) ? 28.f : 12.f) * w;
						if (fc.prop != 0) sc -= ((dz <= 3) ? 32.f : 12.f) * w;
						if (CellLayN(fc) > 1) sc -= 18.f * w;
						float fy = m.TopY(cx, cz);
						if (fy > y + 0.25f) sc -= (fy - y) * ((dz <= 3) ? 30.f : 14.f) * w;
					}
				}
				// 左右方向: 回転確認や敵一覧の周回でも壁や大木に埋まらない開放感
				for (int sgn = -1; sgn <= 1; sgn += 2) {
					for (int k = 1; k <= 4; k++) {
						int cx = x + sgn * k;
						if (!Map::In(cx, z)) continue;
						const Cell& scCell = m.At(cx, z);
						if (scCell.t == T_FOREST || scCell.prop != 0) sc -= (k <= 2) ? 10.f : 4.f;
						float sy = m.TopY(cx, z);
						if (sy > y + 0.65f) sc -= (sy - y) * ((k <= 2) ? 14.f : 5.f);
					}
				}
				// 背景側(+Z方向): 直後の高い壁を避けつつ、中遠景に地形と世界が広がる高台・見晴らしを選ぶ
				float vistaY = 0.f;
				int vistaN = 0, vistaVariety = 0;
				for (int dz = 1; dz <= 18; dz++) {
					int cz = z + dz;
					if (!Map::In(x, cz)) break;
					const Cell& bc = m.At(x, cz);
					float by = m.TopY(x, cz);
					if (dz <= 5) {
						if (bc.t == T_FOREST || bc.prop != 0) sc -= (dz <= 2) ? 18.f : 7.f;
						if (CellLayN(bc) > 1) sc -= 14.f;
						if (by > y + 0.7f) sc -= (by - y) * ((dz <= 2) ? 26.f : 12.f);
					} else if (bc.t != T_VOID) {
						vistaY += by;
						vistaN++;
						if (bc.t == T_WATER || bc.t == T_LAVA || bc.t == T_RUINS || bc.t == T_MOUNTAIN || bc.t == T_HILL)
							vistaVariety++;
					}
				}
				if (vistaN >= 4) {
					float avgY = vistaY / (float)vistaN;
					sc += Clampf(y - avgY, -0.6f, 2.8f) * 7.5f;
					sc += min(vistaN, 12) * 1.4f + min(vistaVariety, 6) * 2.2f;
				} else {
					sc -= 24.f;
				}
				if (sc > bestScore) { bestScore = sc; bestX = x; bestZ = z; }
			}
		}
		if (bestScore > -1e8f) break;
	}
	s_seed = m.seed; s_theme = m.theme; s_px = px0; s_pz = pz0;
	s_cached = v3(bestX + 0.5f, m.StandY(bestX, bestZ), bestZ + 0.5f);
	return s_cached;
}

void Game::SetupCamera(V3 target, float yaw, float pitch, float dist, float fov)
{
	V3 dir = v3(sinf(yaw) * cosf(pitch), sinf(pitch), cosf(yaw) * cosf(pitch));
	V3 eye = target + dir * dist;
	m_eye = eye;
	M4 view = MLookAtLH(eye, target, v3(0, 1, 0));
	M4 proj = MPerspLH(fov, (float)m_w / max(1, m_h), .1f, max(860.f, dist * 6.f));
	m_r.SetCamera(view, proj, eye, m_time);
}

void Game::RenderFrame()
{
	OmakeTacticsPumpInput();
	int mark = m_save.stageCleared;
	if (m_save.stageSel > mark) mark = m_save.stageSel;
	if (m_screen == SC_BATTLE && m_battleStage > mark) mark = m_battleStage;
	unsigned __int64 bestLv = 1;
	for (int i = 0; i < MAX_ROSTER; i++) {
		if (!m_save.roster[i].used) continue;
		unsigned __int64 t = CharTrueLv(m_save.roster[i]);
		if (t > bestLv) bestLv = t;
	}
	int lvMark = bestLv >= 9999ull ? 9999 : (int)bestLv;
	if (lvMark > mark) mark = lvMark;
	int tier = 0;
	if (mark >= 9999) tier = 4;
	else if (mark >= 6000) tier = 3;
	else if (mark >= 3000) tier = 2;
	else if (mark >= 1000) tier = 1;
	m_r.SetChrome(tier);
	m_renderDt = Clampf(m_time - m_lastRenderTime, 0, .1f);
	m_lastRenderTime = m_time;
	if (m_screen == SC_BATTLE && m_fastFwd) m_renderDt *= 2.f;
	int skyWx = WX_CLEAR, skyHr = HR_NOON;
	if (m_screen == SC_BATTLE) {
		skyWx = TacWx(m_b.weather);
		skyHr = TacHour(m_b.weather);
	} else if (m_screen == SC_CREATE) {
		int st = Clampi(m_save.stageSel, 1, TAC_STAGE_ABS);
		if (!m_showBuilt || m_showStage != st) BuildShowcase();
		HomeSky(skyWx, skyHr);
		if (!m_previewRain && (skyWx == WX_RAIN || skyWx == WX_STORM))
			skyWx = WX_CLEAR;
		if (m_previewRain) skyWx = (m_previewWind || skyWx == WX_STORM) ? WX_STORM : WX_RAIN;
		if (m_previewNight) skyHr = HR_NIGHT;
		else if (skyHr == HR_NIGHT || skyHr == HR_DEEP || skyHr == HR_STAR || skyHr == HR_MOON) skyHr = HR_MORNING;
	} else if (m_screen == SC_BASE || m_screen == SC_PARTY || m_screen == SC_EVOLVE || m_screen == SC_RESULT) {
		HomeSky(skyWx, skyHr);
	}
	m_r.SetSky(skyWx, skyHr);
	{
		BOOL wetNow = (skyWx == WX_RAIN || skyWx == WX_STORM);
		float stormGain = (skyWx == WX_STORM) ? 0.22f : 0.14f;
		m_wetGlobal = Clampf(m_wetGlobal + (wetNow ? stormGain : -0.045f) * m_renderDt, 0.f, 1.f);
		float crit01 = (m_critScreenT > 0.f && m_critScreenMax > 0.01f) ? Clampf(m_critScreenT / m_critScreenMax, 0.f, 1.f) : 0.f;
		float fairy01 = (m_fairyScreenT > 0.f && m_fairyScreenMax > 0.01f) ? Clampf(m_fairyScreenT / m_fairyScreenMax, 0.f, 1.f) : 0.f;
		float hit01 = (m_hitScreenT > 0.f && m_hitScreenMax > 0.01f) ? Clampf(m_hitScreenT / m_hitScreenMax, 0.f, 1.f) : 0.f;
		float quake01 = (m_quakeT > 0.f) ? Clampf(m_quakeMag, 0.f, 1.f) : 0.f;
		BOOL inCut = (m_screen == SC_BATTLE && m_seqCut && m_cutStage >= 1 && m_cutStage <= 3);
		BOOL isPreviewStage = (m_screen == SC_CREATE) || (m_screen == SC_BASE && m_codex == 4);
		BOOL hasMarks = !isPreviewStage && ((m_screen == SC_BATTLE) || ((m_screen == SC_BASE || m_screen == SC_PARTY || m_screen == SC_EVOLVE || m_screen == SC_RESULT) && m_showBuilt));
		if (hasMarks) SyncGroundMarks(m_screen != SC_BATTLE, m_renderDt);
		m_r.SetScreenFx(crit01, fairy01, Clampf(m_wxFlash, 0.f, 1.f), quake01, m_wetGlobal, inCut, hasMarks, hit01);
	}
	m_r.SetAvaLoadFull(m_screen != SC_CREATE && m_screen != SC_BATTLE);
	m_r.BeginFrame();
	if (m_screen != SC_BATTLE && m_screen != SC_BASE) m_r.SetSight(0, 0, 0.f);
	if (m_screen == SC_BATTLE && m_stageGate != 2) {
		AssignBattlePortraits();
		BindImportedActors();
	} else if (m_loaded && m_stageGate != 2) PrepareMenuPortraits();
	switch (m_screen) {
	case SC_BASE: case SC_PARTY: case SC_EVOLVE: case SC_RESULT:
		DrawShowcase3D();
		break;
	case SC_CREATE:
		DrawCreate3D();
		break;
	case SC_BATTLE:
		if (m_stageGate == 2) {
			SetupCamera(v3(0, 0, 0), 0, .3f, 10, .8f);
			m_r.BeginMainPass();
			m_r.DrawSky(RGBA8(12, 16, 36), RGBA8(28, 22, 48), 0, 0);
		} else if (m_seqCut && m_cutStage >= 1 && m_cutStage <= 3) DrawCutIn3D();
		else DrawBattle3D();
		break;
	default: {
		SetupCamera(v3(0, 0, 0), 0, .3f, 10, .8f);
		m_r.BeginMainPass();
		m_r.DrawSky(RGBA8(30, 34, 70), RGBA8(90, 70, 110), 0, 0);
	} break;
	}
	StepPortraitFeathers();
	if (m_loaded && m_stageGate != 2) RenderPortraits();
	const BOOL avaWait = m_r.AvatarLoading() && m_screen != SC_BATTLE && m_screen != SC_LOADING && m_screen != SC_FAIL;
	const BOOL avaFull = avaWait && !m_loaded && m_screen != SC_CREATE;
	if (avaFull) {
		SetupCamera(v3(0, 0, 0), 0, .3f, 10, .8f);
		m_r.BeginMainPass();
		m_r.DrawSky(RGBA8(30, 34, 70), RGBA8(90, 70, 110), 0, 0);
	}
	{
		float crit01 = (m_critScreenT > 0.f && m_critScreenMax > 0.01f) ? Clampf(m_critScreenT / m_critScreenMax, 0.f, 1.f) : 0.f;
		float fairy01 = (m_fairyScreenT > 0.f && m_fairyScreenMax > 0.01f) ? Clampf(m_fairyScreenT / m_fairyScreenMax, 0.f, 1.f) : 0.f;
		float hit01 = (m_hitScreenT > 0.f && m_hitScreenMax > 0.01f) ? Clampf(m_hitScreenT / m_hitScreenMax, 0.f, 1.f) : 0.f;
		float quake01 = (m_quakeT > 0.f) ? Clampf(m_quakeMag, 0.f, 1.f) : 0.f;
		BOOL inCut = (m_screen == SC_BATTLE && m_seqCut && m_cutStage >= 1 && m_cutStage <= 3);
		BOOL hasMarks = (m_screen == SC_BATTLE) || ((m_screen == SC_BASE || m_screen == SC_PARTY || m_screen == SC_EVOLVE || m_screen == SC_RESULT) && m_showBuilt);
		m_r.SetScreenFx(crit01, fairy01, Clampf(m_wxFlash, 0.f, 1.f), quake01, m_wetGlobal, inCut, hasMarks, hit01);
	}
	m_r.BeginHud();
	if (m_stageGate) { m_click = FALSE; m_rclick = FALSE; m_activateId = -1; }
	if (m_screen == SC_CREATE && avaWait) m_r.GrabAvaPlate();
	m_btns.clear();
	if (m_uiHoverScreen != m_screen || m_uiHoverShop != (m_shop != 0)) {
		m_uiHover = -1;
		m_uiHoverScreen = m_screen;
		m_uiHoverShop = m_shop != 0;
	}
	m_uiHoverHit = 0;
	m_statTip = -1;
	m_skillTip = -1;
	if (avaFull) {
		DrawLoadHud(m_r.AvatarLoadPct() * 10);
	} else switch (m_screen) {
	case SC_LOADING:
		DrawLoadHud();
		break;
	case SC_FAIL: {
		const wchar_t* msg = m_r.Ready() ? TT(TX_MISC_ASSETFAIL) : TT(TX_MISC_DXFAIL);
		m_r.HudText(TT(TX_TITLE), m_w * .5f, m_h * .4f, FitTextPx(TT(TX_TITLE), (float)m_w * .86f, U(34), 1), RGBA8(255, 230, 160), 1, 1);
		m_r.HudText(msg, m_w * .5f, m_h * .52f, U(18), RGBA8(255, 160, 150), 1, 0);
		wchar_t hr[64];
		swprintf_s(hr, L"0x%08X / %d", (unsigned)m_r.LastError(), m_r.FailStage());
		m_r.HudText(hr, m_w * .5f, m_h * .58f, U(14), RGBA8(200, 200, 210), 1, 0);
		if (Btn(ID_BASE_CLOSE, m_w * .5f - U(90), m_h * .66f, U(180), U(40), TT(TX_BASE_CLOSE))) m_wantClose = TRUE;
	} break;
	case SC_BASE: DrawBaseUi(); break;
	case SC_CREATE: DrawCreateUi(); break;
	case SC_PARTY: DrawPartyUi(); break;
	case SC_EVOLVE: DrawEvolveUi(); break;
	case SC_BATTLE: if (m_stageGate != 2) DrawBattleUi(); break;
	case SC_RESULT: DrawResultUi(); break;
	}
	if (avaWait && !avaFull) {
		int pct = m_r.AvatarLoadPct();
		if (pct < 0) pct = 0;
		if (pct > 100) pct = 100;
		wchar_t wait[80];
		swprintf_s(wait, L"%s  %d%%/100%%", TT(TX_MISC_LOADING), pct);
		float bw = min(U(320.f), (float)m_w * .36f);
		float bx = (float)m_w - bw - U(16);
		float by = (float)m_h - U(40);
		m_r.HudText(wait, bx, by - U(22), U(15), RGBA8(255, 255, 255), 0, 0);
		Bar(bx, by, bw, U(16), pct / 100.f, RGBA8(255, 214, 120), RGBA8(40, 28, 18));
	}
	BOOL homeBare = m_screen == SC_BASE && !m_homeUi && !m_mapLook && !m_shop && !m_codex && !m_slotUi
		&& m_jobRedo != 1 && m_jobRedo != 3 && !m_showHelp;
	if (!avaFull && !homeBare) {
		DrawPopups(0);
		DrawBanners(0);
	}
	if (!avaFull && m_showHelp) DrawHelpOverlay();
	else if (!avaFull && m_statTip >= 0) DrawStatTip();
	else if (!avaFull && m_skillTip >= 0) DrawSkillTip();
	if (!avaFull) DrawPerfHud();
	if (!avaFull && m_evFlash > 0) m_r.HudRect(0, 0, (float)m_w, (float)m_h, RGBA8(255, 255, 255, (int)(m_evFlash * 200)));
	if (m_demo || m_stageGate) m_click = FALSE;
	else if (m_screen == SC_BATTLE && m_click && !m_showHelp && !m_slotUi) {
		m_click = FALSE;
		BattleClick(m_clickX, m_clickY);
	}
	if (m_screen == SC_BASE && m_wxFlash > 0) {
		int fa = (int)(min(1.f, m_wxFlash) * 118.f);
		m_r.HudRect(0, 0, (float)m_w, (float)m_h,
			RGBA8((int)(m_wxFlashCol[0] * 255), (int)(m_wxFlashCol[1] * 255), (int)(m_wxFlashCol[2] * 255), fa));
	}
	if (m_demo) DrawDemoCurtain();
	if (m_stageGate) DrawStageGate();
	m_r.EndHud();
	m_btnsPrev = m_btns;
	if (m_uiHoverHit) {
		if (m_uiHoverCand != m_uiHover && !m_click && m_activateId < 0)
			TacSfx(UiHoverId());
		m_uiHover = m_uiHoverCand;
	} else m_uiHover = -1;
	m_click = FALSE;
	m_rclick = FALSE;
	m_activateId = -1;
	m_selDelta = 0;
}

// 作成プレビューのカメラ。yaw は固定で、傾きだけが動く。right/up は MLookAtLH と同じ基底。
static float PreviewBodyH(const Actor& a)
{
	float ht = a.htScale > 0.05f ? a.htScale : 1.f;
	return a.height / ht + a.hover;
}

static void PreviewCamAxes(float pitch, V3& right, V3& up)
{
	V3 dir = v3(sinf(PI) * cosf(pitch), sinf(pitch), cosf(PI) * cosf(pitch));
	V3 fwd = dir * -1.f;
	right = Norm(Cross(v3(0, 1, 0), fwd));
	up = Cross(fwd, right);
	float l = Len(up);
	up = l > 1e-8f ? up * (1.f / l) : v3(0, 1, 0);
}

static void ClampPreviewPan(V3& pan, float h)
{
	float lim = max(h, .4f) * 1.6f;
	float l = Len(pan);
	if (l > lim) pan = pan * (lim / l);
}

// ============================================================ 入力
void Game::OnMouseMove(int x, int y)
{
	// デモは盤の枠だけ動かす。OS のカーソルも、ここでの視点ドラッグも動かさない。
	if (m_demo) { m_mx = x; m_my = y; return; }
	if (x != m_mx || y != m_my) m_idleT = 0;
	if (m_lDown && m_screen == SC_CREATE && m_previewDrag) {
		m_previewYaw += (x - m_mx) * .012f;
		m_previewPitch = Clampf(m_previewPitch + (y - m_my) * .005f, -1.05f, 1.15f);
	}
	if (m_mDown && m_screen == SC_CREATE && m_previewPanDrag) {
		float dx = (float)(x - m_mx), dy = (float)(y - m_my);
		float h = PreviewBodyH(m_preview);
		float dist = h * 2.9f * m_previewZoom;
		float worldPerPx = 2.f * dist * tanf(.55f * .5f) / (float)max(1, m_h);
		V3 right, up;
		PreviewCamAxes(Clampf(m_previewPitch, -1.05f, 1.15f), right, up);
		// 掴んで動かす。マウスを上げるとキャラが上がり、右へ動かすと右へ寄る。
		m_previewPan = m_previewPan - right * (dx * worldPerPx) + up * (dy * worldPerPx);
		ClampPreviewPan(m_previewPan, h);
	}
	if (m_lDown && m_monDrag) m_monYaw += (x - m_mx) * .012f;
	BOOL menuPhase = (m_phase == PH_P_CMD || m_phase == PH_P_SKILLS || m_phase == PH_P_ITEM || m_phase == PH_P_SUMMON);
	BOOL scout = m_lDown && (!m_downUi || menuPhase) && m_screen == SC_BATTLE && (m_phase == PH_P_MOVE || m_phase == PH_P_TARGET || m_phase == PH_P_SKILLTARGET || m_phase == PH_P_SHOVE || menuPhase);
	BOOL lookPan = m_lDown && !m_downUi && m_screen == SC_BASE && m_mapLook;
	if (m_rDown || m_mDown || scout || lookPan) {
		int dx = x - m_dragLastX, dy = y - m_dragLastY;
		m_dragDist += fabsf((float)dx) + fabsf((float)dy);
		if (m_rDown && !m_rOnUi && m_dragDist > 6) {
			m_dragRot = TRUE;
			m_camYawGoal += dx * .008f;
			m_camYaw = m_camYawGoal;
			float pLo = .45f;
			float pHi = 1.35f;
			m_camPitch = Clampf(m_camPitch + dy * .004f, pLo, pHi);
		}
		if ((m_mDown && m_screen != SC_CREATE && m_dragDist > 6) || ((scout || lookPan) && m_dragDist > 6)) {
			m_dragPan = TRUE;
			float s = m_camDist * .0022f;
			V3 right = v3(-cosf(m_camYaw), 0, sinf(m_camYaw));
			V3 fwd = v3(-sinf(m_camYaw), 0, -cosf(m_camYaw));
			m_camPan = m_camPan - right * (dx * s) + fwd * (dy * s);
		}
		m_dragLastX = x; m_dragLastY = y;
	}
	if (x != m_mx || y != m_my) { m_navMode = FALSE; m_mouseSeen = TRUE; }
	m_mx = x; m_my = y;
}

static void CreateInfoRect(float ui, int sw, float& x, float& y, float& w, float& h)
{
	w = 268.f * ui;
	h = 188.f * ui;
	x = (float)sw - w - 14.f * ui;
	y = 14.f * ui;
}


void Game::OnMouseDown(int btn, int x, int y)
{
	if (m_demo) { m_mx = x; m_my = y; DemoLeave(); return; }
	m_idleT = 0;
	m_mx = x; m_my = y; m_mouseSeen = TRUE; m_navMode = FALSE;
	if (btn == 0) {
		m_lDown = TRUE; m_downX = x; m_downY = y;
		m_dragLastX = x; m_dragLastY = y; m_dragDist = 0; m_dragPan = FALSE;
		m_downUi = FALSE;
		for (auto& b : m_btnsPrev) if (x >= b.x && y >= b.y && x < b.x + b.w && y < b.y + b.h) m_downUi = TRUE;
		float ix, iy, iw, ih;
		CreateInfoRect(m_ui, m_w, ix, iy, iw, ih);
		BOOL onInfo = m_screen == SC_CREATE && x >= ix && x < ix + iw && y >= iy && y < iy + ih;
		m_previewDrag = (m_screen == SC_CREATE && !onInfo && x > m_w * .46f && x < m_w * .78f);
		m_monDrag = (m_screen == SC_BASE && m_codex == 4 && !m_downUi && x > m_w * .48f);
	}
	if (btn == 1) {
		m_rDown = TRUE; m_dragRot = FALSE; m_dragDist = 0; m_dragLastX = x; m_dragLastY = y;
		m_rOnUi = RightClosesUi();
		if (!m_rOnUi) {
			for (auto& b : m_btnsPrev) if (x >= b.x && y >= b.y && x < b.x + b.w && y < b.y + b.h) { m_rOnUi = TRUE; break; }
		}
	}
	if (btn == 2) {
		m_mDown = TRUE; m_dragPan = FALSE; m_dragDist = 0; m_dragLastX = x; m_dragLastY = y;
		float ix, iy, iw, ih;
		CreateInfoRect(m_ui, m_w, ix, iy, iw, ih);
		BOOL onInfo = m_screen == SC_CREATE && x >= ix && x < ix + iw && y >= iy && y < iy + ih;
		m_previewPanDrag = (m_screen == SC_CREATE && !onInfo && x >= m_w * .40f);
	}
}

void Game::OnMouseUp(int btn, int x, int y)
{
	if (m_demo) {
		m_lDown = m_rDown = m_mDown = FALSE;
		m_click = FALSE;
		m_mx = x; m_my = y;
		return;
	}
	m_mx = x; m_my = y;
	if (btn == 0 && m_lDown) {
		m_lDown = FALSE;
		m_previewDrag = FALSE;
		m_monDrag = FALSE;
		if (!m_dragPan && abs(x - m_downX) < 12 && abs(y - m_downY) < 12) {
			m_click = TRUE; m_clickX = x; m_clickY = y;
			if (m_textFocus == 1
				&& m_textBox[2] > 1.f && m_textBox[3] > 1.f
				&& !Hit(m_textBox[0], m_textBox[1], m_textBox[2], m_textBox[3])) {
				const BOOL began = m_downX >= m_textBox[0] && m_downY >= m_textBox[1]
					&& m_downX < m_textBox[0] + m_textBox[2] && m_downY < m_textBox[1] + m_textBox[3];
				if (!began) {
					m_textFocus = 0;
					m_imeComp[0] = 0;
				}
			}
		}
	}
	if (btn == 1 && m_rDown) {
		m_rDown = FALSE;
		if (!m_dragRot) {
			BOOL plainHome = m_screen == SC_BASE && !m_mapLook && !m_sortieAsk && !m_codex && !m_shop && !m_slotUi
				&& m_jobRedo != 1 && m_jobRedo != 3 && !m_baseOpt && !m_showHelp;
			if (plainHome) { m_homeUi = !m_homeUi; TacSfx(m_homeUi ? TS_OPEN : TS_CANCEL); }
			else { m_rclick = TRUE; NavBack(); }
		}
		m_dragRot = FALSE;
		m_rOnUi = FALSE;
	}
	if (btn == 2) {
		BOOL tap = m_mDown && m_dragDist <= 6.f;
		m_mDown = FALSE; m_dragPan = FALSE; m_previewPanDrag = FALSE;
		BOOL battleMap = m_screen == SC_BATTLE && !m_showHelp
			&& (m_phase == PH_P_MOVE || m_phase == PH_P_TARGET || m_phase == PH_P_SKILLTARGET || m_phase == PH_P_SHOVE);
		BOOL lookMap = m_screen == SC_BASE && m_mapLook && !m_showHelp;
		if (tap && (battleMap || lookMap)) {
			BOOL overUi = FALSE;
			for (auto& b : m_btnsPrev) if (x >= b.x && y >= b.y && x < b.x + b.w && y < b.y + b.h) overUi = TRUE;
			if (!overUi) CycleLayer(1);
		}
	}
}

void Game::ApplyZoomHold(float dt)
{
	if (!m_zoomHold) return;
	m_camDistGoal = m_zoomDist;
	if (dt <= 0.f) return;
	float k = 1.f - expf(-dt * 9.f);
	m_camDist = Lerpf(m_camDist, m_zoomDist, k);
}

void Game::ZoomCam(float mul)
{
	if (mul <= 0.f) return;
	if (!m_zoomHold) {
		m_zoomHold = TRUE;
		m_zoomDist = m_camDist;
	}
	float maxDist = ((m_screen == SC_BATTLE && MapIsSpiral(m_b.map)) || (m_screen == SC_BASE && MapIsSpiral(m_showMap))) ? 115.f : 72.f;
	m_zoomDist = Clampf(m_zoomDist * mul, 5.f, maxDist);
	m_camDistGoal = m_zoomDist;
}

void Game::ResetCamDist()
{
	m_zoomHold = FALSE;
	m_wheelSign = 0;
	float d = (m_screen == SC_BASE) ? 12.f : 18.f;
	m_camDist = m_camDistGoal = m_zoomDist = d;
}

void Game::OnWheel(int delta)
{
	if (m_demo) { DemoLeave(); return; }
	m_idleT = 0;
	if (m_screen == SC_CREATE) {
		if (delta == 0 || m_mx < m_w * .40f) return;
		int sign = delta > 0 ? 1 : -1;
		if (m_wheelSign && sign != m_wheelSign && (m_time - m_wheelTime) < .35f) return;
		m_wheelSign = sign;
		m_wheelTime = m_time;
		m_previewZoom = Clampf(m_previewZoom * powf(.88f, (float)delta / 120.f), .38f, 2.6f);
		return;
	}
	if (m_screen == SC_BATTLE || m_screen == SC_BASE) {
		if (delta == 0) return;
		if (m_screen == SC_BASE && m_codex == 5) {
			m_growScroll -= (float)delta * 0.45f;
			return;
		}
		int sign = delta > 0 ? 1 : -1;
		// ホイール直後に逆符号が届くと、今の倍率が打ち消されて元へ戻る。
		if (m_wheelSign && sign != m_wheelSign && (m_time - m_wheelTime) < .35f)
			return;
		m_wheelSign = sign;
		m_wheelTime = m_time;
		ZoomCam(powf(.88f, (float)delta / 120.f));
		return;
	}
	if (m_screen == SC_PARTY && !m_eqPick && m_partySkPages > 1 && delta != 0
		&& Hit(m_partySkX, m_partySkY, m_partySkW, m_partySkH)) {
		int pages = m_partySkPages;
		m_partySkPage = delta > 0 ? (m_partySkPage + pages - 1) % pages : (m_partySkPage + 1) % pages;
		TacSfx(TS_CURSOR);
		return;
	}
	if (m_screen == SC_EVOLVE) {
		float colW = ((float)m_w - U(40) - U(60)) / 3.f;
		float c0 = U(40);
		float c2 = c0 + 2.f * (colW + U(10));
		int* page = NULL;
		int pages = 1;
		if (m_mx >= c2 && m_evPartPages > 1) { page = &m_evPartPage; pages = m_evPartPages; }
		else if (m_mx < c0 + colW && m_evMainPages > 1) { page = &m_evMainPage; pages = m_evMainPages; }
		if (page) {
			*page = delta > 0 ? (*page + pages - 1) % pages : (*page + 1) % pages;
			TacSfx(TS_CURSOR);
		}
	}
}

static int TacWLen(const wchar_t* s) { return s ? (int)wcslen(s) : 0; }

static void TacCaretStr(wchar_t* dst, int dstN, const wchar_t* s, int caret, const wchar_t* comp, BOOL blink)
{
	if (!dst || dstN < 2) return;
	if (!s) s = L"";
	if (!comp) comp = L"";
	int n = TacWLen(s);
	if (caret < 0 || caret > n) caret = n;
	int o = 0;
	auto put = [&](wchar_t ch) { if (o + 1 < dstN) dst[o++] = ch; };
	for (int i = 0; i < caret; i++) put(s[i]);
	for (int i = 0; comp[i]; i++) put(comp[i]);
	if (blink) put(L'|');
	for (int i = caret; s[i]; i++) put(s[i]);
	dst[o] = 0;
}

static void TacInsertAt(wchar_t* s, int maxLen, int& caret, wchar_t ch)
{
	if (!s || maxLen < 2 || ch < 32) return;
	int n = TacWLen(s);
	if (n + 1 >= maxLen) return;
	if (caret < 0 || caret > n) caret = n;
	memmove(s + caret + 1, s + caret, (size_t)(n - caret + 1) * sizeof(wchar_t));
	s[caret++] = ch;
}

static void TacDeleteAt(wchar_t* s, int& caret, BOOL back)
{
	if (!s) return;
	int n = TacWLen(s);
	if (caret < 0 || caret > n) caret = n;
	if (back) {
		if (caret <= 0) return;
		memmove(s + caret - 1, s + caret, (size_t)(n - caret + 1) * sizeof(wchar_t));
		caret--;
	} else {
		if (caret >= n) return;
		memmove(s + caret, s + caret + 1, (size_t)(n - caret) * sizeof(wchar_t));
	}
}

static void TacMarkBox(float* box, float x, float y, float w, float h)
{
	if (!box) return;
	box[0] = x; box[1] = y; box[2] = w; box[3] = h;
}

void Game::ClearTextFocus()
{
	m_textFocus = 0;
	m_imeComp[0] = 0;
}

void Game::SanitizeTextFocus()
{
	int f = m_textFocus;
	if (f == 1 && m_screen != SC_CREATE) f = 0;
	else if (f == 2 && !m_slotUi) f = 0;
	else if (f == 3 && !m_sellAsk) f = 0;
	else if (f == 4 && (m_screen != SC_BASE || m_codex != 4)) f = 0;
	if (f != m_textFocus) {
		m_textFocus = 0;
		m_imeComp[0] = 0;
	}
}

BOOL Game::TextLive(wchar_t*& buf, int& maxLen)
{
	buf = NULL;
	maxLen = 0;
	if (m_textFocus == 1 && m_screen == SC_CREATE) { buf = m_edit.name; maxLen = NAME_LEN; return TRUE; }
	if (m_textFocus == 2 && m_slotUi) { buf = m_slotEdit; maxLen = TAC_SLOT_NAME; return TRUE; }
	if (m_textFocus == 4 && m_screen == SC_BASE && m_codex == 4) { buf = m_monFind; maxLen = 24; return TRUE; }
	if (m_textFocus == 5 && m_shop) { buf = m_shopFind; maxLen = 32; return TRUE; }
	return FALSE;
}

void Game::SetTextCaret(int caret)
{
	wchar_t* buf = NULL;
	int maxLen = 0;
	int n = 0;
	if (TextLive(buf, maxLen) && buf) n = TacWLen(buf);
	if (caret < 0) caret = 0;
	if (caret > n) caret = n;
	m_textCaret = caret;
}

void Game::SetImeComp(const wchar_t* s)
{
	if (!s || !s[0]) { m_imeComp[0] = 0; return; }
	wcsncpy_s(m_imeComp, s, _TRUNCATE);
}

void Game::TextBoxRect(RECT& rc) const
{
	rc.left = (LONG)m_textBox[0];
	rc.top = (LONG)m_textBox[1];
	rc.right = (LONG)(m_textBox[0] + m_textBox[2]);
	rc.bottom = (LONG)(m_textBox[1] + m_textBox[3]);
}

void Game::SetSellFromText(const wchar_t* s)
{
	int v = 0;
	if (s) {
		for (int i = 0; s[i]; i++) {
			if (s[i] < L'0' || s[i] > L'9') continue;
			v = v * 10 + (int)(s[i] - L'0');
			if (v > m_sellMax) { v = m_sellMax; break; }
		}
	}
	if (v < 1) v = m_sellFresh ? 1 : 1;
	if (v < 1) v = 1;
	if (v > m_sellMax) v = m_sellMax;
	m_sellN = v;
	m_sellFresh = 0;
}

void Game::SellToText(wchar_t* s, int n) const
{
	if (!s || n < 2) return;
	swprintf_s(s, n, L"%d", m_sellN < 1 ? 1 : m_sellN);
}

void Game::NotifyFindChanged()
{
	if (m_textFocus == 5) m_shopPage = 0;
	else m_codexPage = 0;
}

void Game::ArmFoeFind()
{
	if (m_screen != SC_BASE || m_codex != 4) return;
	if (m_textFocus == 4) return;
	m_textFocus = 4;
	m_textCaret = TacWLen(m_monFind);
	m_imeComp[0] = 0;
	m_textReload = 1;
}

void Game::CommitMonFind(const wchar_t* s)
{
	if (m_screen != SC_BASE || m_codex != 4) return;
	if (!s) s = L"";
	wchar_t prev[24];
	wcsncpy_s(prev, m_monFind, _TRUNCATE);
	wcsncpy_s(m_monFind, s, _TRUNCATE);
	if (wcscmp(prev, m_monFind) != 0) m_codexPage = 0;
}

float Game::TextCaretPx()
{
	const wchar_t* s = L"";
	if (m_textFocus == 1) s = m_edit.name;
	else if (m_textFocus == 2) s = m_slotEdit;
	else if (m_textFocus == 4) s = m_monFind;
	else if (m_textFocus == 5) s = m_shopFind;
	int n = TacWLen(s);
	int caret = m_textCaret;
	if (caret < 0 || caret > n) caret = n;
	wchar_t pre[96];
	int o = 0;
	for (int i = 0; i < caret && o + 1 < 96; i++) pre[o++] = s[i];
	for (int i = 0; m_imeComp[i] && o + 1 < 96; i++) pre[o++] = m_imeComp[i];
	pre[o] = 0;
	float px = m_textPx > 1.f ? m_textPx : 16.f;
	return m_r.TextWidth(pre, px, 1) + m_textPad;
}

void Game::OnChar(wchar_t ch)
{
	if (ch == 127) ch = 8;
	if (m_textFocus == 3 && m_sellAsk) {
		if (ch == 8) { m_sellN /= 10; if (m_sellN < 1) m_sellN = 1; m_sellFresh = 0; return; }
		if (ch >= L'0' && ch <= L'9') {
			int d = (int)(ch - L'0');
			int v = m_sellFresh ? d : m_sellN * 10 + d;
			m_sellFresh = 0;
			if (v < 1) v = 1;
			if (v > m_sellMax) v = m_sellMax;
			m_sellN = v;
		}
		return;
	}
	if (ch == 13 || ch == 27 || ch == 9) {
		if (m_textFocus == 2 && ch == 13) CommitSlotName();
		else if (!((m_textFocus == 4 || m_textFocus == 5) && ch == 13)) {
			m_textFocus = 0;
			m_imeComp[0] = 0;
		}
		return;
	}
	wchar_t* buf = NULL;
	int maxLen = 0;
	if (!TextLive(buf, maxLen) || !buf) return;
	if (ch == 8) { TacDeleteAt(buf, m_textCaret, TRUE); if (m_textFocus == 4) m_codexPage = 0; if (m_textFocus == 5) m_shopPage = 0; return; }
	if (ch < 32) return;
	TacInsertAt(buf, maxLen, m_textCaret, ch);
	if (m_textFocus == 4) m_codexPage = 0;
	if (m_textFocus == 5) m_shopPage = 0;
}

void Game::OnBecameActive()
{
	m_qMissN = 0;
	m_qOkN = 0;
	if (m_qCoolT < 0.6f) m_qCoolT = 0.6f;
	m_fpsAt.QuadPart = 0;
	m_afterPr.QuadPart = 0;
	m_fpsN = 0;
	m_fpsI = 0;
	m_fpsWin = 0;
	m_gpuN = 0;
	m_gpuI = 0;
	if (m_fpsBoot > 0) m_fpsBoot = 3;
}

void Game::ReleaseInput()
{
	m_lDown = FALSE;
	m_rDown = FALSE;
	m_mDown = FALSE;
	m_dragRot = FALSE;
	m_dragPan = FALSE;
	m_downUi = FALSE;
	m_previewDrag = FALSE;
	m_previewPanDrag = FALSE;
	m_monDrag = FALSE;
	m_click = FALSE;
	m_rclick = FALSE;
	m_keyShift = FALSE;
	m_fastFwd = FALSE;
	m_padRepeat = 0;
	m_padDirPrev = -1;
	m_padTrig = 0;
	memset(&m_padPrev, 0, sizeof(m_padPrev));
}

void Game::OnKey(int vk, BOOL down)
{
	if (m_demo) {
		if (down && vk != VK_PROCESSKEY) DemoLeave();
		return;
	}
	m_idleT = 0;
	if (vk == VK_SHIFT) { m_keyShift = down; m_fastFwd = down; }
	if (!down) return;
	if (vk == VK_PROCESSKEY) return;
	if (m_textFocus == 3 && m_sellAsk) {
		if (vk == VK_ESCAPE) { m_sellAsk = 0; m_textFocus = 0; m_imeComp[0] = 0; TacSfx(TS_CANCEL); }
		else if (vk == VK_RETURN) m_sellGo = 1;
		else if (vk == VK_BACK || vk == VK_DELETE) { m_sellN /= 10; if (m_sellN < 1) m_sellN = 1; m_sellFresh = 0; }
		return;
	}
	if (m_textFocus == 1 || m_textFocus == 2 || m_textFocus == 4 || m_textFocus == 5) {
		wchar_t* buf = NULL;
		int maxLen = 0;
		TextLive(buf, maxLen);
		int n = buf ? TacWLen(buf) : 0;
		if (m_textCaret < 0 || m_textCaret > n) m_textCaret = n;
		if (vk == VK_RETURN) {
			if (m_textFocus == 2) CommitSlotName();
			else if (m_textFocus != 4 && m_textFocus != 5) { m_textFocus = 0; m_imeComp[0] = 0; }
			return;
		}
		if (vk == VK_ESCAPE || vk == VK_TAB) { m_textFocus = 0; m_imeComp[0] = 0; if (vk == VK_ESCAPE) TacSfx(TS_CANCEL); return; }
		if (vk == VK_BACK) { if (buf) TacDeleteAt(buf, m_textCaret, TRUE); if (m_textFocus == 4) m_codexPage = 0; if (m_textFocus == 5) m_shopPage = 0; return; }
		if (vk == VK_DELETE) { if (buf) TacDeleteAt(buf, m_textCaret, FALSE); if (m_textFocus == 4) m_codexPage = 0; if (m_textFocus == 5) m_shopPage = 0; return; }
		if (vk == VK_LEFT) { if (m_textCaret > 0) m_textCaret--; return; }
		if (vk == VK_RIGHT) { if (m_textCaret < n) m_textCaret++; return; }
		if (vk == VK_HOME) { m_textCaret = 0; return; }
		if (vk == VK_END) { m_textCaret = n; return; }
		return;
	}
	if (m_showHelp) {
		if (vk == VK_ESCAPE || vk == VK_RETURN || vk == VK_F1 || vk == 'H' || vk == VK_SPACE) { m_showHelp = FALSE; TacSfx(TS_CANCEL); }
		if (m_codex && (vk == VK_ESCAPE || vk == VK_RETURN || vk == VK_SPACE)) { m_codex = 0; return; }
		return;
	}
	if (vk == VK_F1 || vk == 'H') { m_showHelp = TRUE; TacSfx(TS_OPEN); return; }
	if (m_slotUi) {
		switch (vk) {
		case VK_LEFT: case 'A': NavMove(-1, 0); break;
		case VK_RIGHT: case 'D': NavMove(1, 0); break;
		case VK_UP: case 'W': NavMove(0, -1); break;
		case VK_DOWN: case 'S': NavMove(0, 1); break;
		case VK_RETURN: case VK_SPACE: case 'Z': NavConfirm(); break;
		case VK_ESCAPE: case VK_BACK: case 'X': NavBack(); break;
		default: break;
		}
		return;
	}
	if (m_screen == SC_BATTLE && m_phase == PH_INTRO && (vk == VK_RETURN || vk == VK_SPACE || vk == 'Z' || vk == VK_ESCAPE || vk == VK_BACK || vk == 'X')) {
		m_phaseT = max(m_phaseT, (m_surveyN >= 2 ? kIntroSweep : 0.35f) * TacPaceTime(m_save));
		return;
	}
	BOOL battleMap = m_screen == SC_BATTLE && (m_phase == PH_P_MOVE || m_phase == PH_P_TARGET || m_phase == PH_P_SKILLTARGET || m_phase == PH_P_SHOVE);
	switch (vk) {
	case VK_LEFT: case 'A': if (battleMap) MoveCursor(-1, 0); else NavMove(-1, 0); break;
	case VK_RIGHT: case 'D': if (battleMap) MoveCursor(1, 0); else NavMove(1, 0); break;
	case VK_UP: case 'W': if (battleMap) MoveCursor(0, 1); else NavMove(0, -1); break;
	case VK_DOWN: case 'S': if (battleMap) MoveCursor(0, -1); else NavMove(0, 1); break;
	case VK_RETURN: case VK_SPACE: case 'Z':
		if (battleMap && !m_navMode) BattleConfirmCursor(); else NavConfirm();
		break;
	case VK_ESCAPE: case VK_BACK: case 'X': NavBack(); break;
	case 'Q': m_camYawGoal -= PI * .5f; break;
	case 'E': m_camYawGoal += PI * .5f; break;
	case VK_PRIOR: case VK_ADD: case VK_OEM_PLUS: ZoomCam(.88f); break;
	case VK_NEXT: case VK_SUBTRACT: case VK_OEM_MINUS: ZoomCam(1.14f); break;
	case 'R': m_camPan = v3(0, 0, 0); break;
	case 'C': if (battleMap || (m_screen == SC_BASE && m_mapLook)) CycleLayer(m_keyShift ? -1 : 1); break;
	case VK_TAB:
		if (m_screen == SC_BATTLE && m_b.nUnits > 0) {
			int start = m_hoverUnit >= 0 ? m_hoverUnit : m_cur;
			for (int k = 1; k <= m_b.nUnits; k++) {
				int i = (start + k + m_b.nUnits) % m_b.nUnits;
				if (m_b.u[i].alive) { m_cx = m_b.u[i].x; m_cz = m_b.u[i].z; m_cursorValid = TRUE; m_navMode = FALSE; UpdateHover(); break; }
			}
		}
		break;
	}
}

void Game::OnPad(const PadState& p, float dt)
{
	if (!p.connected) { memset(&m_padPrev, 0, sizeof(m_padPrev)); return; }
	if (m_textFocus) { m_padPrev = p; return; }
	auto pressed = [&](int bit) { return (p.buttons & (1 << bit)) && !(m_padPrev.buttons & (1 << bit)); };
	if (m_demo) {
		BOOL any = FALSE;
		for (int b = 0; b < 8; b++) if (pressed(b)) any = TRUE;
		m_padPrev = p;
		if (any) DemoLeave();
		return;
	}
	{
		BOOL any = FALSE;
		for (int b = 0; b < 8; b++) if (pressed(b)) any = TRUE;
		if (any) m_idleT = 0;
	}
	int dir = -1;
	float ax = p.lx, ay = p.ly;
	if (p.hat >= 0) { static const int hx[8] = { 0, 1, 1, 1, 0, -1, -1, -1 }, hy[8] = { -1, -1, 0, 1, 1, 1, 0, -1 }; ax = (float)hx[p.hat]; ay = (float)hy[p.hat]; }
	if (fabsf(ax) > .55f || fabsf(ay) > .55f) dir = fabsf(ax) > fabsf(ay) ? (ax > 0 ? 1 : 3) : (ay > 0 ? 2 : 0);
	if (dir >= 0) m_idleT = 0;
	BOOL battleMap = m_slotUi == 0 && m_screen == SC_BATTLE && (m_phase == PH_P_MOVE || m_phase == PH_P_TARGET || m_phase == PH_P_SKILLTARGET || m_phase == PH_P_SHOVE) && !m_showHelp;
	if (dir >= 0) {
		BOOL fire = FALSE;
		if (dir != m_padDirPrev) { fire = TRUE; m_padRepeat = .32f; }
		else { m_padRepeat -= dt; if (m_padRepeat <= 0) { fire = TRUE; m_padRepeat = .09f; } }
		if (fire) {
			static const int dx[4] = { 0, 1, 0, -1 }, dy[4] = { -1, 0, 1, 0 };
			if (battleMap) MoveCursor(dx[dir], -dy[dir]);
			else NavMove(dx[dir], dy[dir]);
		}
	}
	m_padDirPrev = dir;
	if (m_screen == SC_BATTLE && m_phase == PH_INTRO && !m_showHelp && (pressed(0) || pressed(1))) m_phaseT = max(m_phaseT, (m_surveyN >= 2 ? kIntroSweep : 0.35f) * TacPaceTime(m_save));
	else {
		if (pressed(0)) {
			if (m_showHelp) { m_showHelp = FALSE; TacSfx(TS_CANCEL); }
			else if (battleMap && !m_navMode) BattleConfirmCursor();
			else NavConfirm();
		}
		if (pressed(1)) { if (m_showHelp) { m_showHelp = FALSE; TacSfx(TS_CANCEL); } else NavBack(); }
	}
	if (pressed(4)) m_camYawGoal -= PI * .5f;
	if (pressed(5)) m_camYawGoal += PI * .5f;
	if (pressed(6)) { m_showHelp = !m_showHelp; TacSfx(m_showHelp ? TS_OPEN : TS_CANCEL); }
	if (pressed(7) && m_screen == SC_BATTLE) NavBack();
	if (pressed(3) && m_screen == SC_BATTLE && m_cur >= 0) { m_cx = m_b.u[m_cur].x; m_cz = m_b.u[m_cur].z; m_camPan = v3(0, 0, 0); UpdateHover(); }
	m_fastFwd = m_keyShift || (p.buttons & 4) != 0;
	if (fabsf(p.rx) > .2f) m_camYawGoal += p.rx * dt * 2.2f;
	if (fabsf(p.ry) > .2f) m_camPitch = Clampf(m_camPitch + p.ry * dt * 1.2f, .45f, 1.35f);
	if (p.lt < .25f && p.rt < .25f) m_padTrig = 1;
	if (m_padTrig) {
		if (p.lt > .3f) ZoomCam(1.f + dt * 1.5f * p.lt);
		if (p.rt > .3f) ZoomCam(1.f - dt * 1.5f * p.rt);
	}
	m_padPrev = p;
}

// ============================================================ UI 部品
BOOL Game::Hit(float x, float y, float w, float h) const
{
	return m_mx >= x && m_my >= y && m_mx < x + w && m_my < y + h;
}

BOOL Game::ClickIn(float x, float y, float w, float h)
{
	if (!m_click) return FALSE;
	if (m_clickX >= x && m_clickY >= y && m_clickX < x + w && m_clickY < y + h &&
		m_downX >= x && m_downY >= y && m_downX < x + w && m_downY < y + h) {
		m_click = FALSE;
		return TRUE;
	}
	return FALSE;
}

void Game::Panel(float x, float y, float w, float h, float alpha)
{
	alpha = Clampf(alpha, 0.f, 1.f);
	m_r.HudGlass(x, y, w, h, RGBA8(22, 26, 48, (int)(206.f * alpha)), RGBA8(196, 168, 108, (int)(230.f * alpha)), alpha);
}

void Game::Bar(float x, float y, float w, float h, float frac, DWORD c0, DWORD c1, float ghost)
{
	m_r.HudRect(x, y, w, h, RGBA8(10, 10, 16, 220));
	frac = Clampf(frac, 0, 1);
	if (ghost > frac) m_r.HudRect(x + 1, y + 1, (w - 2) * Clampf(ghost, 0, 1), h - 2, RGBA8(255, 240, 200, 200));
	m_r.HudRectGrad(x + 1, y + 1, (w - 2) * frac, h - 2, c0, c1);
	m_r.HudFrame(x, y, w, h, 1, RGBA8(0, 0, 0, 200));
}

int Game::UiHoverId() const
{
	if (m_screen == SC_BATTLE) return TS_HOVER_GAME;
	if (m_shop) return TS_HOVER_SHOP;
	return TS_HOVER_BASE;
}

void Game::UiOk()
{
	int id = TS_OK_BASE;
	if (m_screen == SC_BATTLE) id = TS_OK_BATTLE;
	else if (m_screen == SC_CREATE || m_screen == SC_PARTY || m_screen == SC_EVOLVE) id = TS_OK_MAKE;
	else if (m_screen == SC_RESULT) id = TS_OK_BASE;
	else if (m_shop) id = TS_CONFIRM;
	TacSfx(id);
}

static void UiRoleRgb(int id, int& r, int& g, int& b)
{
	r = 58; g = 78; b = 128;
	auto set = [&](int rr, int gg, int bb) { r = rr; g = gg; b = bb; };
	if (id == ID_PT_DELETE || id == ID_SLOT_DEL || id == ID_SHOP_SELLALL || id == ID_SHOP_SELLJUNK || id == ID_SHOP_ARM_SELL)
		set(156, 58, 52);
	else if (id == ID_BASE_CLOSE || id == ID_HELP_CLOSE || id == ID_CR_BACK || id == ID_PT_NO || id == ID_PT_BACK || id == ID_EV_BACK
		|| id == ID_SORTIE_CANCEL || id == ID_SHOP_CLOSE || id == ID_EQ_CLOSE || id == ID_SLOT_BACK || id == ID_SLOT_NO
		|| id == ID_JOB_NO || id == ID_JOB_BACK || id == ID_JOB_SKIP || id == ID_GROW_BACK || id == ID_SHOP_ASK_NO || id == ID_SHOP_FIT_NO
		|| id == ID_SHOP_SLOT_NO || id == ID_SELL_NO || id == ID_EQ_NONE || id == ID_RS_BASE || id == ID_SHOP_ARM_NO)
		set(118, 90, 62);
	else if (id == ID_CR_OK || id == ID_PT_YES || id == ID_PT_DEPLOY || id == ID_SORTIE_START || id == ID_EV_DO || id == ID_JOB_GO
		|| id == ID_JOB_YES || id == ID_SLOT_YES || id == ID_SELL_OK || id == ID_RS_NEXT || id == ID_SHOP_ASK_YES)
		set(42, 124, 78);
	else if (id == ID_RS_RETRY || id == ID_BASE_REROLL)
		set(168, 112, 42);
	else if (id == ID_BASE_SORTIE) set(32, 118, 138);
	else if (id == ID_BASE_CREATE || id == ID_PT_NEW) set(168, 116, 46);
	else if (id == ID_BASE_PARTY) set(58, 96, 176);
	else if (id == ID_BASE_EVOLVE || id == ID_PT_EVO) set(118, 72, 158);
	else if (id == ID_BASE_SHOP || id == ID_PT_SHOP) set(158, 122, 40);
	else if (id == ID_BASE_CODEX || id == ID_CDX_GROW || id == ID_CDX_ALCH || id == ID_CDX_SKILL || id == ID_CDX_BRANCH || id == ID_MON_TAB)
		set(72, 78, 158);
	else if (id == ID_BASE_HELP) set(48, 112, 124);
}

BOOL Game::Btn(int id, float x, float y, float w, float h, const wchar_t* label, BOOL en, BOOL sel, float px, DWORD tint)
{
	int sfx = m_btnSfx;
	m_btnSfx = -1;
	UiBtn b = { id, x, y, w, h, en ? 1 : 0, 0 };
	m_btns.push_back(b);
	BOOL hov = !m_navMode && m_mouseSeen && Hit(x, y, w, h);
	BOOL foc = m_navMode && m_focusId == id;
	if (hov && en) { m_uiHoverHit = 1; m_uiHoverCand = id; }
	BOOL fire = FALSE;
	if (en && ClickIn(x, y, w, h)) fire = TRUE;
	else if (!en && ClickIn(x, y, w, h)) TacSfx(TS_ERROR);
	if (en && m_activateId == id) { fire = TRUE; m_activateId = -1; }
	if (fire) {
		// 戻る・閉じる・いいえは場面の決定音ではなく取消音にする。
		if (sfx >= 0) TacSfx(sfx);
		else if (sfx != -2) {
			if (label == TT(TX_CR_BACK) || label == TT(TX_BASE_CLOSE) || label == TT(TX_PT_NO)) TacSfx(TS_CANCEL);
			else UiOk();
		}
	}
	DWORD top, bot;
	if (tint) {
		int r = tint & 255, g = (tint >> 8) & 255, b = (tint >> 16) & 255;
		if (!en) { r /= 2; g /= 2; b /= 2; }
		else if (hov || foc) { r = min(255, r + 48); g = min(255, g + 42); b = min(255, b + 28); }
		top = RGBA8(r, g, b, en ? 238 : 210);
		bot = RGBA8(r / 2, g / 2, b / 2, en ? 235 : 210);
	} else if (!en) { top = RGBA8(58, 58, 66, 210); bot = RGBA8(38, 38, 46, 210); }
	else if (sel) { top = RGBA8(240, 200, 100); bot = RGBA8(176, 122, 40); }
	else {
		int r, g, b;
		UiRoleRgb(id, r, g, b);
		if (hov || foc) { r = min(255, r + 36); g = min(255, g + 32); b = min(255, b + 18); }
		top = RGBA8(r, g, b, 238);
		bot = RGBA8(r * 45 / 100, g * 45 / 100, b * 45 / 100, 235);
	}
	float wash = 1.f;
	if (m_dragPan && m_screen == SC_BATTLE && (m_phase == PH_P_CMD || m_phase == PH_P_SKILLS || m_phase == PH_P_ITEM || m_phase == PH_P_SUMMON))
		wash = 0.30f;
	DWORD fill = RGBA8(
		((top & 255) + (bot & 255)) / 2,
		(((top >> 8) & 255) + ((bot >> 8) & 255)) / 2,
		(((top >> 16) & 255) + ((bot >> 16) & 255)) / 2,
		(int)(((top >> 24) & 255) * wash));
	m_r.HudGlass(x, y, w, h, fill, (hov || foc) ? RGBA8(255, 232, 150) : RGBA8(150, 128, 86), wash);
	if (foc) {
		float pulse = .5f + .5f * sinf(m_time * 6.f);
		m_r.HudFrame(x - U(3), y - U(3), w + U(6), h + U(6), U(2), RGBA8(255, 220, 120, (int)(120 + 120 * pulse)));
	}
	DWORD tc = !en ? RGBA8(140, 140, 150) : (sel ? RGBA8(40, 24, 8) : RGBA8(246, 242, 232));
	float usePx = px > 0 ? px : U(17);
	int bold = sel ? 0 : 1;
	usePx = FitTextPx(label, w - U(8), usePx, bold);
	m_r.HudText(label, x + w * .5f, y + h * .5f, usePx, tc, 1, 1, sel ? 0 : 1, wash);
	return fire;
}

int Game::Sel(int id, float x, float y, float w, float h, const wchar_t* label, const wchar_t* value, int on)
{
	UiBtn b = { id, x, y, w, h, on ? 1 : 0, on ? 1 : 0 };
	m_btns.push_back(b);
	BOOL hov = !m_navMode && m_mouseSeen && Hit(x, y, w, h);
	BOOL foc = on && m_navMode && m_focusId == id;
	if (hov) { m_uiHoverHit = 1; m_uiHoverCand = id; }
	int d = 0;
	float vx = x + w * .4f, vw = w * .6f;
	float kh = Clampf(h / max(1.f, U(30.f)), 0.58f, 1.f);
	float labFs = U(15) * kh, valFs = U(16) * kh, arrFs = U(14) * kh;
	float labReserve = (id == ID_CR_AVACOL || id == ID_CR_HAIRCOL) ? U(24) : 0.f;
	float labMaxW = max(U(24.f), w * .36f - labReserve);
	if (!on) {
		if (m_click && m_clickX >= x && m_clickX < x + w && m_clickY >= y && m_clickY < y + h) {
			m_click = FALSE;
			TacSfx(TS_ERROR);
		}
		if (m_activateId == id) m_activateId = -1;
		m_r.HudGlass(x, y, w, h, RGBA8(26, 26, 32, 220), RGBA8(78, 78, 86), 1.f);
		m_r.HudText(label, x + U(10), y + h * .5f, FitTextPx(label, labMaxW, labFs, 0), RGBA8(128, 128, 136), 0, 0);
		m_r.HudText(value, vx + vw * .5f, y + h * .5f, FitTextPx(value, vw - U(28), valFs, 1), RGBA8(150, 150, 158), 1, 1);
		return 0;
	}
	if (m_click && m_clickX >= vx && m_clickX < x + w && m_clickY >= y && m_clickY < y + h) {
		d = m_clickX < vx + vw * .5f ? -1 : 1;
		m_click = FALSE;
	} else if (m_click && m_clickX >= x && m_clickX < vx && m_clickY >= y && m_clickY < y + h) {
		d = 1;
		m_click = FALSE;
	}
	if (foc && m_selDelta) { d = m_selDelta; m_selDelta = 0; }
	if (m_activateId == id) { d = 1; m_activateId = -1; }
	if (d) TacSfx(TS_CURSOR);
	m_r.HudGlass(x, y, w, h, (hov || foc) ? RGBA8(64, 78, 130, 236) : RGBA8(34, 40, 70, 230), (hov || foc) ? RGBA8(255, 232, 150) : RGBA8(120, 104, 74), 1.f);
	if (foc) m_r.HudFrame(x - U(2), y - U(2), w + U(4), h + U(4), U(2), RGBA8(255, 220, 120, 180));
	m_r.HudText(label, x + U(10), y + h * .5f, FitTextPx(label, labMaxW, labFs, 0), RGBA8(220, 210, 180), 0, 0);
	BOOL hl = hov && m_mx < vx + vw * .5f, hr = hov && m_mx >= vx + vw * .5f;
	m_r.HudText(L"◀", vx + U(12), y + h * .5f, arrFs, hl ? RGBA8(255, 230, 140) : RGBA8(170, 160, 140), 1, 1);
	m_r.HudText(L"▶", x + w - U(12), y + h * .5f, arrFs, hr ? RGBA8(255, 230, 140) : RGBA8(170, 160, 140), 1, 1);
	m_r.HudText(value, vx + vw * .5f, y + h * .5f, FitTextPx(value, vw - U(28), valFs, 1), RGBA8(255, 255, 255), 1, 1);
	return d;
}

void Game::NavMove(int dx, int dy)
{
	if (m_btnsPrev.empty()) return;
	const UiBtn* cur = NULL;
	for (auto& b : m_btnsPrev) if (b.id == m_focusId) cur = &b;
	if (!m_navMode || !cur) {
		m_navMode = TRUE;
		if (!cur) for (auto& b : m_btnsPrev) if (b.enabled) { m_focusId = b.id; break; }
		return;
	}
	if (cur->sel && dx != 0) { m_selDelta = dx; return; }
	float cx = cur->x + cur->w * .5f, cy = cur->y + cur->h * .5f;
	float best = 1e9f;
	int bestId = -1;
	for (auto& b : m_btnsPrev) {
		if (b.id == cur->id || !b.enabled) continue;
		float bx = b.x + b.w * .5f, by = b.y + b.h * .5f;
		float vx = bx - cx, vy = by - cy;
		float along = vx * dx + vy * dy;
		if (along <= 2) continue;
		float ortho = fabsf(vx * dy - vy * dx);
		float sc = along + ortho * 2.2f;
		if (sc < best) { best = sc; bestId = b.id; }
	}
	if (bestId >= 0 && bestId != m_focusId) { m_focusId = bestId; m_uiHover = bestId; TacSfx(UiHoverId()); }
}

void Game::NavConfirm()
{
	if (!m_navMode) {
		m_navMode = TRUE;
		BOOL found = FALSE;
		for (auto& b : m_btnsPrev) if (b.id == m_focusId && b.enabled) found = TRUE;
		if (!found) for (auto& b : m_btnsPrev) if (b.enabled) { m_focusId = b.id; break; }
		return;
	}
	m_activateId = m_focusId;
}

BOOL Game::RightClosesUi() const
{
	// 閉じる／戻ると同じ扱いにする画面。ここが偽だと右ドラッグが視点回転になり、タップが閉じに届かない。
	if (m_showHelp || m_slotUi || m_sortieAsk || m_stashFull || m_jobRedo) return TRUE;
	if (m_screen == SC_PARTY || m_screen == SC_CREATE || m_screen == SC_EVOLVE || m_screen == SC_RESULT || m_screen == SC_FAIL)
		return TRUE;
	if (m_screen == SC_BASE) {
		if (m_shop || m_baseOpt) return TRUE;
		if (m_codex && m_codex != 4) return TRUE;
		if (m_codex == 4) {
			float x = U(24), y = U(24), w = min(U(520.f), (float)m_w * .46f), h = (float)m_h - U(108);
			if (m_mx >= x && m_my >= y && m_mx < x + w && m_my < y + h) return TRUE;
			if (m_my >= (float)m_h - U(34) - U(10)) return TRUE;
		}
	}
	if (m_screen == SC_BATTLE) {
		if (m_statOpen) return TRUE;
		if (m_phase == PH_LEVELUP || m_phase == PH_MENU || m_phase == PH_P_CMD
			|| m_phase == PH_P_SKILLS || m_phase == PH_P_ITEM || m_phase == PH_P_SUMMON)
			return TRUE;
	}
	return FALSE;
}

void Game::NavBack()
{
	if (m_showHelp) { m_showHelp = FALSE; TacSfx(TS_CANCEL); return; }
	if (m_jobRedo == 3) {
		m_jobRedo = m_jobSkipAll && m_screen != SC_EVOLVE ? 1 : (m_screen == SC_EVOLVE ? 2 : 1);
		TacSfx(TS_CANCEL);
		return;
	}
	if (m_jobRedo == 2) {
		if (m_jobForce && m_jobStep <= m_jobForceAt) { TacSfx(TS_CANCEL); return; }
		if (m_jobStep > 0) {
			m_jobStep--;
			m_jobSel = m_jobPath[m_jobStep];
			for (int i = m_jobStep; i < 12; i++) m_jobPath[i] = -1;
		} else {
			m_jobRedo = 1;
			m_screen = SC_BASE;
		}
		TacSfx(TS_CANCEL);
		return;
	}
	if (m_jobRedo == 1) {
		if (m_jobForce) { TacSfx(TS_CANCEL); return; }
		m_jobRedo = 0; TacSfx(TS_CANCEL); return;
	}
	if (m_slotUi) {
		if (m_textFocus) { m_textFocus = 0; TacSfx(TS_CANCEL); return; }
		if (m_slotUi == 5) m_slotUi = 4;
		else if (m_slotUi == 6) m_slotUi = 8;
		else if (m_slotUi > 1) m_slotUi = 1;
		else m_slotUi = 0;
		TacSfx(TS_CANCEL);
		return;
	}
	switch (m_screen) {
	case SC_CREATE:
		if (m_textFocus) m_textFocus = 0;
		else if (m_createFromParty) { m_createFromParty = 0; EnterParty(); }
		else EnterBase();
		TacSfx(TS_CANCEL);
		break;
	case SC_PARTY:
		if (m_eqPick) m_eqPick = 0;
		else if (m_confirmDelete) m_confirmDelete = 0;
		else if (m_partyBack && m_shop) { m_partyBack = 0; m_screen = SC_BASE; }
		else EnterBase();
		TacSfx(TS_CANCEL);
		break;
	case SC_EVOLVE:
		if (m_evoCut) { m_evoCut = 0; TacSfx(TS_CANCEL); break; }
		if (m_evPick > 0) { m_evPick--; if (m_evPick == 0) m_evTarget = -1; m_evPartner[0] = m_evPartner[1] = -1; }
		else if (m_evFromParty) { m_evFromParty = 0; EnterParty(); }
		else EnterBase();
		TacSfx(TS_CANCEL);
		break;
	case SC_BATTLE:
		if (m_stashFull) { m_stashFull = 0; m_shopFit = 0; TacSfx(TS_CANCEL); break; }
		BattleCancel();
		break;
	case SC_RESULT:
		EnterBase();
		TacSfx(TS_CANCEL);
		break;
	case SC_FAIL:
		m_wantClose = TRUE;
		break;
	case SC_BASE:
		if (m_sortieAsk) { m_sortieAsk = 0; TacSfx(TS_CANCEL); }
		else if (m_mapLook) { m_mapLook = 0; m_showYaw = m_camYaw; TacSfx(TS_CANCEL); }
		else if (!m_homeUi && !m_codex && !m_shop && !m_slotUi && m_jobRedo != 1 && m_jobRedo != 3 && !m_baseOpt) { m_homeUi = 1; TacSfx(TS_OPEN); }
		else if (m_codex) {
			// 閉じるボタンと同じく、技能・成長・錬金・ジョブツリー・敵図鑑をまとめて閉じる。
			m_textFocus = 0;
			m_imeComp[0] = 0;
			m_codex = 0;
			TacSfx(TS_CANCEL);
		}
		else if (m_shop && m_sellAsk) { m_sellAsk = 0; m_textFocus = 0; TacSfx(TS_CANCEL); }
		else if (m_shop && m_shopFit == 13) { m_shopFit = 4; TacSfx(TS_CANCEL); }
		else if (m_shop && (m_shopHold || m_shopFit)) { m_shopHold = 0; m_shopFit = 0; m_shopWho = -1; TacSfx(TS_CANCEL); }
		else if (m_shop && m_shopBand) { m_shopBand = 0; m_shopPage = 0; TacSfx(TS_CANCEL); }
		else if (m_shop && m_shopTier) { m_shopTier = 0; m_shopPage = 0; TacSfx(TS_CANCEL); }
		else if (m_shop && m_shopStat) { m_shopStat = 0; m_shopPage = 0; TacSfx(TS_CANCEL); }
		else if (m_shop && m_shopFind[0]) {
			m_shopFind[0] = 0; m_shopPage = 0;
			if (m_textFocus == 5) { m_textCaret = 0; m_imeComp[0] = 0; m_textReload = 1; }
			TacSfx(TS_CANCEL);
		}
		else if (m_shop) {
			if (m_textFocus == 5) { m_textFocus = 0; m_imeComp[0] = 0; }
			m_shop = 0; m_shopHold = 0; m_shopFit = 0; m_shopTier = 0; m_shopBand = 0; m_partyBack = 0; m_shopWho = -1;
			ShopSerHide();
			if (m_shopBack) { m_shopBack = 0; EnterParty(); }
			TacSfx(TS_CANCEL);
		} else if (m_baseOpt) { m_baseOpt = 0; TacSfx(TS_CANCEL); }
		break;
	default: break;
	}
}

// ============================================================ 通知
static void DrawMsgLine(Renderer& r, const wchar_t* s, float x, float y, float px, DWORD col, int pat, float u, float seed, int bold)
{
	if (!s || !s[0] || px < 1.f) return;
	if (pat < 0) pat = 0;
	pat %= 8;
	u = Clampf(u, 0.f, 1.f);
	float inn = Smooth01(u / 0.22f);
	float out = u < 0.62f ? 0.f : Smooth01((u - 0.62f) / 0.38f);
	int n = (int)wcslen(s);
	if (n > 96) n = 96;
	float widths[96], home[96];
	float total = 0.f;
	for (int i = 0; i < n; i++) {
		wchar_t g[2] = { s[i], 0 };
		widths[i] = r.TextWidth(g, px, bold);
		if (widths[i] < 0.5f) widths[i] = px * 0.35f;
		total += widths[i];
	}
	float cursor = x - total * 0.5f;
	for (int i = 0; i < n; i++) {
		home[i] = cursor + widths[i] * 0.5f;
		cursor += widths[i];
	}
	auto glyph = [&](int i, float gx, float gy, float sc, float a) {
		if (a < 0.03f || sc < 0.08f) return;
		wchar_t g[2] = { s[i], 0 };
		int sh = (a > 0.82f && sc > 0.9f) ? 1 : 0;
		r.HudText(g, gx, gy, px * sc, col, 1, bold, sh, a);
	};
	auto whole = [&](float gx, float gy, float sc, float a) {
		if (a < 0.03f || sc < 0.08f) return;
		int sh = (a > 0.82f && sc > 0.9f) ? 1 : 0;
		r.HudText(s, gx, gy, px * sc, col, 1, bold, sh, a);
	};
	if (pat == 0) {
		float spread = (1.f - inn) * px * 0.62f;
		if (spread > 0.8f) {
			for (int k = 0; k < 6; k++) {
				float ang = k * 1.047f + seed;
				whole(x + cosf(ang) * spread, y + sinf(ang) * spread * 0.65f, 1.f, 0.16f * inn + 0.05f);
			}
		}
		if (out < 0.04f) whole(x, y, Lerpf(1.12f, 1.f, inn), inn);
		else {
			for (int i = 0; i < n; i++) {
				float ang = seed + i * 1.71f;
				float dist = out * px * (2.2f + (i % 3) * 0.85f);
				glyph(i, home[i] + cosf(ang) * dist, y + sinf(ang) * dist * 0.75f - out * px * 0.4f, 1.f - out * 0.55f, 1.f - out);
			}
		}
	} else if (pat == 1) {
		float sc = u < 0.22f ? Lerpf(0.22f, 1.18f, inn) : (out > 0.f ? Lerpf(1.f, 0.18f, out) : Lerpf(1.18f, 1.f, Smooth01((u - 0.22f) / 0.16f)));
		float dy = (1.f - inn) * px * 1.6f - out * px * 2.2f;
		whole(x, y + dy, sc, (u < 0.22f ? inn : 1.f - out));
	} else if (pat == 2) {
		for (int i = 0; i < n; i++) {
			float base = seed + i * (6.28318f / max(1, n));
			float radIn = (1.f - inn) * px * 3.1f;
			float radOut = out * px * 4.2f;
			float ang = base + (1.f - inn) * 2.4f + out * 1.6f;
			float gx = Lerpf(x + cosf(ang) * radIn, home[i], inn) + cosf(ang) * radOut;
			float gy = y + sinf(ang) * (radIn + radOut) * 0.72f;
			glyph(i, gx, gy, 1.f - out * 0.45f, inn * (1.f - out));
		}
	} else if (pat == 3) {
		float gap = (1.f - inn) * px * 1.7f + out * px * 2.4f;
		float a = inn * (1.f - out);
		whole(x, y - gap, 1.f, a * 0.45f);
		whole(x, y, 1.f, a);
		whole(x, y + gap, 1.f, a * 0.45f);
	} else if (pat == 4) {
		float face = u < 0.22f ? inn : (out > 0.f ? 1.f - out : 1.f);
		float lift = sinf(face * 3.14159f) * px * 0.22f;
		for (int i = 0; i < n; i++)
			glyph(i, x + (home[i] - x) * face, y - lift, 0.82f + 0.18f * face, 0.2f + 0.8f * face);
	} else if (pat == 5) {
		float sc = u < 0.22f ? Lerpf(0.45f, 1.22f, inn) : (out > 0.f ? Lerpf(1.f, 0.35f, out) : Lerpf(1.22f, 1.f, Smooth01((u - 0.22f) / 0.14f)));
		float dy = (1.f - inn) * px * 1.35f - out * px * 3.1f;
		whole(x, y + dy, sc, inn * (1.f - out));
	} else if (pat == 6) {
		for (int i = 0; i < n; i++) {
			float ang = seed * 1.3f + i * 1.9f;
			float gather = 1.f - inn;
			float burst = out * px * (2.6f + (i % 4) * 0.7f);
			float gx = home[i] + (x - home[i]) * gather + cosf(ang) * burst;
			float gy = y + sinf(ang) * burst * 0.8f - out * px * 0.3f;
			float sc = Lerpf(1.7f, 1.f, inn) * (1.f - out * 0.4f);
			glyph(i, gx, gy, sc, inn * (1.f - out));
		}
	} else {
		float fall = out * out * px * 3.4f;
		float sc = 1.f - out * 0.55f;
		float a = inn * (1.f - out);
		int trails = 4;
		for (int k = trails; k >= 1; k--)
			whole(x - k * px * 0.12f, y + k * px * 0.2f + fall * (1.f + k * 0.15f), sc * (1.f - k * 0.04f), a * (0.18f / k));
		whole(x, y + fall, sc, a);
	}
}

void Game::AddBanner(const wchar_t* s, const wchar_t* sub, DWORD col, int style, float life, int pat)
{
	Banner b = {};
	wcsncpy_s(b.s, s ? s : L"", _TRUNCATE);
	wcsncpy_s(b.sub, sub ? sub : L"", _TRUNCATE);
	b.col = col; b.style = style; b.life = life; b.t = 0;
	b.pat = pat < 0 ? MSG_FACE : (pat > MSG_DROP ? MSG_DROP : pat);
	if (style == 0) for (auto& o : m_banners) if (o.style == 0) o.t = max(o.t, o.life - .2f);
	m_banners.push_back(b);
}

void Game::AddLog(const wchar_t* s, DWORD col)
{
	if (!s || !s[0]) return;
	if (m_logN >= 64) {
		memmove(&m_log[0], &m_log[1], sizeof(m_log[0]) * 63);
		m_logN = 63;
	}
	TacLog& L = m_log[m_logN++];
	wcsncpy_s(L.s, s, _TRUNCATE);
	L.col = col;
}
void Game::DrawBattleLog(float lx, float top, float lw, float lh)
{
	if (lw < U(80) || lh < U(40)) return;
	m_r.HudRect(lx, top, lw, lh, RGBA8(6, 10, 18, 150));
	m_r.HudFrame(lx, top, lw, lh, U(1.5f), RGBA8(220, 190, 120, 180));
	m_r.HudText(TT(TX_BT_LOG), lx + U(12), top + U(14), U(13), RGBA8(255, 226, 150), 0, 1);
	int cols = 1;
	if (lw >= U(520)) cols = 3;
	else if (lw >= U(280)) cols = 2;
	float gap = U(6);
	float inner = lw - gap * (float)(cols + 1);
	float colW = inner / (float)cols;
	if (colW < U(96) && cols > 1) { cols = 1; colW = lw - gap * 2.f; }
	float row = U(16);
	float body = lh - U(28);
	int fit = (int)(body / row);
	if (fit < 1) fit = 1;
	int n = m_logN;
	int show = fit * cols;
	int first = n > show ? n - show : 0;
	for (int c = 0; c < cols; c++) {
		float x = lx + gap + c * (colW + gap);
		if (c > 0) m_r.HudRect(x - gap * 0.5f, top + U(24), 1.f, lh - U(30), RGBA8(220, 190, 120, 90));
		for (int r = 0; r < fit; r++) {
			int i = first + c * fit + r;
			if (i < 0 || i >= n) break;
			int age = n - 1 - i;
			int a = age == 0 ? 255 : (age < 6 ? 220 : 160);
			DWORD cc = m_log[i].col;
			DWORD col = RGBA8(cc & 255, (cc >> 8) & 255, (cc >> 16) & 255, a);
			float y = top + U(26) + r * row;
			m_r.HudText(m_log[i].s, x, y + row * 0.5f, FitTextPx(m_log[i].s, colW - U(4), U(12), 0), col, 0, 0);
		}
	}
}
void Game::AddPopup(V3 p, const wchar_t* s, DWORD col, int style, int pat, float delay, float life, int lane)
{
	Popup q = {};
	q.p = p;
	wcsncpy_s(q.s, s, _TRUNCATE);
	q.col = col; q.style = style; q.life = life > 0 ? life : (style == 2 ? 1.6f : 1.25f); q.delay = delay;
	q.size = style == 2 ? 1.35f : 1.f;
	q.pat = pat < 0 ? MSG_BURST : (pat > MSG_DROP ? MSG_DROP : pat);
	q.lane = lane < 0 ? 0 : (lane > 4 ? 4 : lane);
	m_popups.push_back(q);
}

void Game::DrawPopups(float)
{
	float dt = m_renderDt;
	for (size_t i = 0; i < m_popups.size();) {
		Popup& p = m_popups[i];
		if (p.delay > 0) { p.delay -= dt; ++i; continue; }
		p.t += dt;
		if (p.t >= p.life) { m_popups.eraseAt((int)i); continue; }
		float sx, sy;
		if (m_r.ProjectToScreen(p.p, sx, sy)) {
			float u = p.t / p.life;
			float px = (p.style == 1 ? U(17) : U(26)) * p.size;
			float step = U(34) * p.size;
			float ox = 0.f, oy = 0.f;
			if (p.lane == 1) oy = -step * 0.42f;
			else if (p.lane == 2) { ox = U(72); oy = step * 0.15f; }
			else if (p.lane == 3) { ox = -U(68); oy = step * 0.15f; }
			else if (p.lane == 4) oy = -step * 0.85f;
			float yDraw = sy + oy;
			float top = (float)m_h * 0.09f;
			float bot = (float)m_h * 0.82f;
			if (yDraw < top) yDraw = top + (float)(p.lane % 3) * step * 0.42f;
			if (yDraw > bot) yDraw = bot;
			DrawMsgLine(m_r, p.s, sx + ox, yDraw, px, p.col, p.pat, u, p.t * 0.7f + p.pat, 1);
		}
		++i;
	}
}

static float BannerShine(float t, float start, float span)
{
	float p = (t - start) / max(0.08f, span);
	if (p < 0.f || p > 1.f) return -1.f;
	return p;
}

static void DrawSpecialMapBanner(Renderer& r, float screenW, const Banner& b, float y, float px, float pad)
{
	float fadeIn = Smooth01(b.t / 0.38f);
	float fadeOut = b.t < b.life - 2.05f ? 1.f : 1.f - Smooth01((b.t - (b.life - 2.05f)) / 2.05f);
	float vis = fadeIn * fadeOut;
	if (vis < 0.02f) return;

	float subPx = px * 0.48f;
	int n = (int)wcslen(b.s);
	if (n > 96) n = 96;
	float widths[96], home[96];
	float total = 0.f;
	for (int i = 0; i < n; i++) {
		wchar_t g[2] = { b.s[i], 0 };
		widths[i] = r.TextWidth(g, px, 1);
		if (widths[i] < 0.5f) widths[i] = px * 0.35f;
		total += widths[i];
	}
	float cx = screenW * 0.5f;
	float cursor = cx - total * 0.5f;
	for (int i = 0; i < n; i++) {
		home[i] = cursor + widths[i] * 0.5f;
		cursor += widths[i];
	}
	float sw = b.sub[0] ? r.TextWidth(b.sub, subPx, 0) : 0.f;
	float bw = max(total, sw) + pad * 2.2f;
	float bh = px * 1.15f + (b.sub[0] ? subPx * 1.7f : px * 0.35f);
	float bx = cx - bw * 0.5f;
	float by = y - px * 0.72f;
	int cr = b.col & 255, cg = (b.col >> 8) & 255, cb = (b.col >> 16) & 255;
	int pulse = 170 + (int)(50.f * sinf(b.t * 2.6f));
	r.HudRectGrad(bx, by, bw, bh,
		RGBA8(16, 20, 36, Clampi((int)(198.f * vis + 0.5f), 0, 255)),
		RGBA8(6, 8, 16, Clampi((int)(176.f * vis + 0.5f), 0, 255)));
	r.HudFrame(bx, by, bw, bh, pad * 0.12f, RGBA8(cr, cg, cb, Clampi((int)(pulse * vis + 0.5f), 0, 255)));
	r.HudFrame(bx + pad * 0.24f, by + pad * 0.24f, bw - pad * 0.48f, bh - pad * 0.48f, pad * 0.05f,
		RGBA8(255, 236, 214, Clampi((int)(150.f * vis + 0.5f), 0, 255)));

	auto sweepBar = [&](float start) {
		float p = BannerShine(b.t, start, 0.62f);
		if (p < 0.f) return;
		float barW = bw * 0.20f;
		float barX = bx - barW + p * (bw + barW * 2.f);
		float x0 = max(barX, bx);
		float x1 = min(barX + barW, bx + bw);
		if (x1 <= x0) return;
		float peak = 1.f - fabsf(p - 0.5f) * 1.1f;
		if (peak < 0.f) peak = 0.f;
		int a = Clampi((int)(118.f * vis * peak + 0.5f), 0, 180);
		r.HudRectGrad(x0, by + 2.f, x1 - x0, bh - 4.f,
			RGBA8(255, 252, 238, a),
			RGBA8(255, 210, 140, a / 3));
	};
	sweepBar(0.42f);
	sweepBar(1.85f);

	for (int i = 0; i < n; i++) {
		float tIn = b.t - i * 0.055f;
		float slide = Smooth01(tIn / 0.48f);
		if (slide < 0.02f) continue;
		float gx = Lerpf(home[i] - screenW * 0.92f, home[i], slide);
		float a = vis * slide;
		wchar_t g[2] = { b.s[i], 0 };
		r.HudText(g, gx, y, px, b.col, 1, 1, 1, a);
		float gRel = total > 1.f ? (home[i] - (cx - total * 0.5f)) / total : 0.5f;
		auto glyphShine = [&](float start) {
			float p = BannerShine(b.t, start, 0.55f);
			if (p < 0.f) return;
			float band = 1.f - Clampf(fabsf(gRel - p) / 0.13f, 0.f, 1.f);
			band *= band;
			if (band > 0.06f)
				r.HudText(g, gx, y, px, RGBA8(255, 255, 255), 1, 1, 0, a * band);
		};
		glyphShine(0.42f);
		glyphShine(1.85f);
	}
	if (b.sub[0]) {
		float tSub = b.t - 0.18f;
		float slide = Smooth01(tSub / 0.52f);
		if (slide > 0.02f) {
			float sx = Lerpf(cx + screenW * 0.92f, cx, slide);
			r.HudText(b.sub, sx, y + px * 0.85f, subPx, RGBA8(235, 235, 240), 1, 0, 1, vis * slide);
		}
	}
}

void Game::DrawBanners(float)
{
	float dt = m_renderDt;
	float stackY = m_h * .2f;
	for (size_t i = 0; i < m_banners.size();) {
		Banner& b = m_banners[i];
		b.t += dt;
		if (b.t >= b.life) { m_banners.eraseAt((int)i); continue; }
		float u = b.t / max(0.05f, b.life);
		float y = m_h * .38f;
		float px = U(30);
		if (b.style == 1) { y = m_h * .4f; px = U(52); }
		else if (b.style == 2) { y = stackY + U(16); px = U(16); stackY += U(46); }
		if (b.style == 0 && b.life >= 4.f) {
			DrawSpecialMapBanner(m_r, (float)m_w, b, y, px, U(29));
			++i;
			continue;
		}
		DrawMsgLine(m_r, b.s, m_w * .5f, y, px, b.col, b.pat, u, b.pat * 1.3f, 1);
		if (b.sub[0]) DrawMsgLine(m_r, b.sub, m_w * .5f, y + px * 0.85f, px * 0.48f, RGBA8(235, 235, 240), b.pat, u, b.pat * 1.3f + 0.4f, 0);
		++i;
	}
}

void Game::DrawHelpOverlay()
{
	m_r.HudRect(0, 0, (float)m_w, (float)m_h, RGBA8(0, 0, 0, 150));
	float margin = max(8.f, min(U(24), m_h * .04f));
	float w = min((float)m_w - margin * 2.f, U(820));
	float h = min((float)m_h - margin * 2.f, U(560));
	if (w < 120.f) w = (float)m_w - 8.f;
	if (h < 100.f) h = (float)m_h - 8.f;
	float x = ((float)m_w - w) * .5f, y = ((float)m_h - h) * .5f;
	Panel(x, y, w, h);
	float title = min(U(24), h * .06f);
	float btnH = min(U(38), max(22.f, h * .1f));
	float btnW = min(U(160), w * .46f);
	float btnY = y + h - btnH - max(6.f, h * .03f);
	m_r.HudText(TT(TX_BT_HELP), x + w * .5f, y + title + 6.f, title, RGBA8(255, 226, 150), 1, 1);
	float boxY = y + title * 2.f + 10.f;
	float boxH = btnY - boxY - 8.f;
	if (boxH < 24.f) boxH = 24.f;
	m_r.HudTextBox(TT(TX_HELP_TEXT), x + max(8.f, w * .04f), boxY, w - max(16.f, w * .08f), boxH, min(U(15), h * .035f), RGBA8(236, 236, 240));
	if (Btn(ID_HELP_CLOSE, x + w * .5f - btnW * .5f, btnY, btnW, btnH, TT(TX_BASE_CLOSE))) m_showHelp = FALSE;
}

static_assert(TX_SD_PEN - TX_SD_HP + 1 == S_COUNT, "能力の説明は能力の数と一致");
void Game::DrawStatTip()
{
	if (m_statTip < 0 || m_statTip >= S_COUNT) return;
	float tw = min(U(420), (float)m_w - U(16));
	float th = U(88);
	float tx = (float)m_mx + U(14);
	float ty = (float)m_my + U(16);
	if (tx + tw > (float)m_w - U(6)) tx = (float)m_mx - tw - U(10);
	if (ty + th > (float)m_h - U(6)) ty = (float)m_my - th - U(8);
	if (tx < U(4)) tx = U(4);
	if (ty < U(4)) ty = U(4);
	Panel(tx, ty, tw, th);
	m_r.HudText(TT(StatNameTx(m_statTip)), tx + U(10), ty + U(16), U(14), RGBA8(255, 226, 150), 0, 1);
	m_r.HudTextBox(TT(TX_SD_HP + m_statTip), tx + U(10), ty + U(32), tw - U(20), U(48), U(13), RGBA8(230, 230, 236));
}

void Game::DrawSkillTip()
{
	if (m_skillTip < 0) return;
	wchar_t title[96], body[768], extra[160];
	title[0] = body[0] = extra[0] = 0;
	if (m_skillTip == 0) {
		const SkillDef& sd = SkillInfo(m_skillTipId);
		wcscpy_s(title, SkillLabel(m_skillTipId));
		wcscpy_s(body, SkillBlurb(m_skillTipId));
		if (sd.kind != SK_PASSIVE) {
			wchar_t tag[32];
			if (sd.shape == SH_LINE || sd.shape == SH_FAN) swprintf_s(tag, L"%s%d", CraftShapeName(sd.area, sd.shape), sd.area);
			else if (sd.area <= 0) wcscpy_s(tag, TT(TX_SHAPE_ONE));
			else if (sd.area == 1) wcscpy_s(tag, TT(TX_MISC_AREA));
			else swprintf_s(tag, L"%s%d", TT(TX_SHAPE_WIDE), sd.area);
			if (sd.effect == EF_WARP) swprintf_s(extra, L"MP 70%%   %s", tag);
			else swprintf_s(extra, L"MP %d   %s", SkillMpCost(1, m_skillTipId), tag);
		}
	} else if (m_skillTip == 1) {
		const SkillDef& sd = SkillInfo(m_skillTipId);
		wcscpy_s(title, CraftName(m_skillTipId));
		wcscpy_s(body, CraftDesc(m_skillTipId));
		wchar_t cp[24];
		CraftCostText(m_skillTipId - CRAFT_BASE, cp, 24);
		swprintf_s(extra, L"%s  %s", CraftShapeName(sd.area, sd.shape), cp);
	} else if (m_skillTip == 2) {
		wcscpy_s(title, PasName(m_skillTipId));
		wcscpy_s(body, PasDesc(m_skillTipId));
	} else {
		wcscpy_s(title, SummonName(m_skillTipId - SUMMON_BASE + 1));
		wcscpy_s(body, SummonDesc(m_skillTipId - SUMMON_BASE + 1));
	}
	wchar_t est[160];
	est[0] = 0;
	if (m_skillTip != 2 && m_partySel >= 0 && m_partySel < MAX_ROSTER && m_save.roster[m_partySel].used) {
		Unit eu{};
		eu.monster = -1;
		eu.alive = 1;
		eu.ch = m_save.roster[m_partySel];
		CraftBindUnit(eu);
		EstimateText(eu, m_skillTipId, est, 160, m_save.stageSel);
	}
	float tw = min(U(460), (float)m_w - U(16));
	float th = (extra[0] ? U(128) : U(108)) + (est[0] ? U(18) : 0);
	float tx = (float)m_mx + U(14);
	float ty = (float)m_my + U(16);
	if (tx + tw > (float)m_w - U(6)) tx = (float)m_mx - tw - U(10);
	if (ty + th > (float)m_h - U(6)) ty = (float)m_my - th - U(8);
	if (tx < U(4)) tx = U(4);
	if (ty < U(4)) ty = U(4);
	Panel(tx, ty, tw, th);
	m_r.HudText(title, tx + U(10), ty + U(16), U(14), RGBA8(255, 226, 150), 0, 1);
	float by = ty + U(30);
	if (extra[0]) {
		m_r.HudText(extra, tx + U(10), by, U(12), RGBA8(255, 210, 140), 0, 0);
		by += U(16);
	}
	if (est[0]) {
		m_r.HudText(est, tx + U(10), by, FitTextPx(est, tw - U(20), U(13), 0), RGBA8(186, 230, 255), 0, 0);
		by += U(16);
	}
	m_r.HudTextBox(body, tx + U(10), by, tw - U(20), th - (by - ty) - U(8), U(13), RGBA8(230, 230, 236));
}

float Game::DrawStatLines(const CharData& c, float x, float y, float w, const int* gains, int hpCur, int mpCur)
{
	int cols = w >= U(340) ? 4 : 2;
	float lh = U(cols == 4 ? 20.f : 18.f);
	float maxNeed = 0.f;
	for (int s = 0; s < S_COUNT; s++) {
		int bonus = gains ? gains[s] : 0;
		int total = c.stat[s] + bonus;
		wchar_t lab[32], v[48], gbuf[24];
		wcscpy_s(lab, TT(StatNameTx(s)));
		if (s == S_HP && hpCur >= 0) swprintf_s(v, L"%s/%s", TacNum(hpCur), TacNum(total));
		else if (s == S_MP && mpCur >= 0) swprintf_s(v, L"%s/%s", TacNum(mpCur), TacNum(total));
		else swprintf_s(v, L"%s", TacNum(c.stat[s]));
		gbuf[0] = 0;
		if (bonus > 0) swprintf_s(gbuf, L"+%s", TacNum(bonus));
		else if (bonus < 0) swprintf_s(gbuf, L"%s", TacNum(bonus));
		float need = m_r.TextWidth(lab, U(13), 0) + U(3) + m_r.TextWidth(v, U(14), 1);
		if (gbuf[0]) need += U(3) + m_r.TextWidth(gbuf, U(12), 1);
		if (need > maxNeed) maxNeed = need;
	}
	float cwCap = w / (float)cols;
	float cw = maxNeed + U(8);
	if (cw > cwCap) cw = cwCap;
	if (cw < U(64) && cwCap > cw) cw = min(cwCap, U(88));
	float block = cw * (float)cols;
	float x0 = x + max(0.f, (w - block) * .5f);
	for (int s = 0; s < S_COUNT; s++) {
		float col = (float)(s % cols), row = (float)(s / cols);
		float sx = x0 + col * cw, sy = y + row * lh;
		float cell = cw - U(3);
		BOOL hov = m_mouseSeen && Hit(sx, sy, cell, lh);
		if (hov) {
			m_statTip = s;
			m_r.HudRect(sx, sy, cell, lh, RGBA8(255, 220, 140, 36));
		}
		int bonus = gains ? gains[s] : 0;
		int total = c.stat[s] + bonus;
		wchar_t lab[32];
		wcscpy_s(lab, TT(StatNameTx(s)));
		wchar_t v[48], gbuf[24];
		if (s == S_HP && hpCur >= 0) swprintf_s(v, L"%s/%s", TacNum(hpCur), TacNum(total));
		else if (s == S_MP && mpCur >= 0) swprintf_s(v, L"%s/%s", TacNum(mpCur), TacNum(total));
		else swprintf_s(v, L"%s", TacNum(c.stat[s]));
		gbuf[0] = 0;
		if (bonus > 0) swprintf_s(gbuf, L"+%s", TacNum(bonus));
		else if (bonus < 0) swprintf_s(gbuf, L"%s", TacNum(bonus));
		float pxLab = U(13), pxNum = U(14), pxG = U(12);
		float gap = U(3);
		float labW = m_r.TextWidth(lab, pxLab, 0);
		float numW = m_r.TextWidth(v, pxNum, 1);
		float gW = gbuf[0] ? m_r.TextWidth(gbuf, pxG, 1) : 0.f;
		float need = labW + gap + numW + (gW > 0.f ? gap + gW : 0.f);
		if (need > cell && need > 1.f) {
			float sc = cell / need;
			if (sc < 0.55f) sc = 0.55f;
			pxLab *= sc; pxNum *= sc; pxG *= sc;
			labW = m_r.TextWidth(lab, pxLab, 0);
			numW = m_r.TextWidth(v, pxNum, 1);
			gW = gbuf[0] ? m_r.TextWidth(gbuf, pxG, 1) : 0.f;
		}
		float cx = sx + U(1);
		m_r.HudText(lab, cx, sy + lh * .5f, pxLab, hov ? RGBA8(255, 236, 180) : RGBA8(200, 190, 160), 0, 0);
		cx += labW + gap;
		m_r.HudText(v, cx, sy + lh * .5f, pxNum, RGBA8(250, 250, 250), 0, 1);
		if (gbuf[0]) m_r.HudText(gbuf, cx + numW + gap, sy + lh * .5f, pxG, bonus > 0 ? RGBA8(120, 255, 140) : RGBA8(255, 120, 110), 0, 1);
	}
	return lh * (float)((S_COUNT + cols - 1) / cols);
}

// ============================================================ ポートレート
void Game::InvalidatePortraits()
{
	for (int i = 0; i < Renderer::PORTRAIT_N; i++) {
		m_portraitKey[i] = -1;
		m_ptCacheWant[i] = -1;
	}
	m_r.PortraitHoldReset();
}

static void PortraitFeathers(Renderer& r, Actor& a, const M4& world, int slot, BOOL live, float dt)
{
	struct Bit { V3 p, v; float life, max, spin, stretch, size; float cr, cg, cb; int on; int add; };
	static Bit mote[Renderer::PORTRAIT_N][16];
	static float held[Renderer::PORTRAIT_N];
	static unsigned frame[Renderer::PORTRAIT_N];
	static int who[Renderer::PORTRAIT_N];
	if (slot < 0 || slot >= Renderer::PORTRAIT_N) return;
	if (a.wings <= 0 || a.wingGrade <= 0) return;
	int id = a.model * 17 + a.wingGrade * 3 + a.wings + (live ? 100000 : 0);
	if (who[slot] != id) {
		who[slot] = id;
		held[slot] = a.wingPh;
		for (int i = 0; i < 16; i++) mote[slot][i].on = 0;
	}
	if (frame[slot] != r.m_frame) {
		frame[slot] = r.m_frame;
		if (dt < 0.f) dt = 0.f;
		if (dt > 0.05f) dt = 0.05f;
		if (!live) {
			float sp = a.flap > 0.5f ? 11.f : (a.hover > 0.f ? 5.2f : 2.2f);
			a.wingPh += dt * sp;
		}
		float prev = sinf(held[slot]);
		float now = sinf(a.wingPh);
		held[slot] = a.wingPh;
		if (a.wingTear < 0.2f && prev > 0.55f && now <= 0.55f) {
			int per = a.flap > 0.5f ? 4 : 3;
			for (int side = 0; side < 2; side++) {
				float sgn = side ? -1.f : 1.f;
				const float mid = 0.62f;
				V3 pos0, out, sweep;
				if (!WingSweepDir(r, a, world, side, mid, pos0, out, sweep)) {
					pos0 = v3(sgn * (0.35f + mid * 0.7f), a.height * 0.62f, -0.05f);
					out = v3(sgn, 0.f, 0.f);
					sweep = v3(0.f, -1.5f, 0.f);
				}
				for (int k = 0; k < per; k++) {
				float along = 0.4f + (float)k * 0.18f;
				V3 pos = pos0 + out * ((along - mid) * 1.35f);
				int slotB = -1;
				for (int i = 0; i < 16; i++) if (!mote[slot][i].on) { slotB = i; break; }
				if (slotB < 0) slotB = (side * per + k) % 16;
				Bit& b = mote[slot][slotB];
				b.on = 1;
				b.p = pos + out * 0.1f;
				b.v = sweep + out * 0.2f;
				if (b.v.y > 0.05f) b.v.y = -0.4f;
				b.max = 1.8f;
				b.life = 1.45f;
				b.size = 0.26f + along * 0.12f;
				b.spin = along * 4.f;
				b.stretch = side ? 5.f : -5.f;
				b.add = a.wingGrade >= 2 ? 1 : 0;
				if (a.wingGrade >= 3) { b.cr = 0.98f; b.cg = 0.7f; b.cb = 0.86f; }
				else if (a.wingGrade == 2) { b.cr = 1.f; b.cg = 0.94f; b.cb = 0.76f; }
				else { b.cr = 0.96f; b.cg = 0.8f; b.cb = 0.52f; }
				}
			}
		}
		for (int i = 0; i < 16; i++) {
			Bit& b = mote[slot][i];
			if (!b.on) continue;
			b.life -= dt;
			if (b.life <= 0.f) { b.on = 0; continue; }
			b.v.y -= 4.6f * dt;
			float drag = 1.f - 0.4f * dt;
			b.v.x *= drag; b.v.y *= drag; b.v.z *= drag;
			b.p = b.p + b.v * dt;
			b.spin += b.stretch * dt;
		}
	}
	Particle ps[16];
	int n = 0;
	for (int i = 0; i < 16; i++) {
		const Bit& b = mote[slot][i];
		if (!b.on) continue;
		Particle& q = ps[n++];
		memset(&q, 0, sizeof(q));
		q.p = b.p; q.v = b.v;
		q.life = b.life; q.max = b.max;
		q.size = b.size; q.size1 = b.size * 0.75f;
		q.r = b.cr; q.g = b.cg; q.b = b.cb; q.a = 1.f;
		q.shape = 8; q.spin = b.spin; q.stretch = b.stretch; q.add = b.add;
	}
	if (n > 0) r.PortraitFeatherAdd(slot, ps, n);
}

static unsigned PortraitExtra(const Actor& a)
{
	unsigned h = (unsigned)a.model * 0x9E3779B1u;
	h ^= (unsigned)a.avatar * 0x85EBCA6Bu;
	h ^= (unsigned)a.hair * 0xC2B2AE35u;
	h ^= a.hairCol;
	h ^= (unsigned)a.bust * 0x27D4EB2Fu;
	h ^= (unsigned)a.wings * 17u;
	h ^= (unsigned)a.wingGrade * 131u;
	h ^= a.flap > 0.5f ? 0x100u : 0u;
	h ^= (unsigned)(int)(a.hover * 20.f) << 16;
	h ^= (unsigned)(int)(a.wingTear * 8.f) << 4;
	h ^= (unsigned)a.female << 1;
	h ^= (unsigned)a.clip * 0xC2B2AE35u;
	h ^= (unsigned)a.poseHold * 13u;
	h ^= (unsigned)a.skillPose * 19u;
	h ^= (unsigned)a.legOk << 3;
	h ^= (unsigned)(int)(a.recoil * 8.f) << 8;
	h ^= (unsigned)a.nGear * 3u;
	h ^= (unsigned)a.nAtt * 5u;
	for (int i = 0; i < a.nGear && i < 4; i++) h = h * 16777619u ^ (unsigned)a.gearM[i];
	for (int i = 0; i < a.nAtt && i < 6; i++) h = h * 16777619u ^ (unsigned)a.att[i];
	unsigned u = 0;
	float hs = a.htScale > 0.05f ? a.htScale : 1.f;
	memcpy(&u, &hs, 4);
	h ^= u;
	memcpy(&u, &a.hue, 4);
	h ^= u * 0x9E3779B1u;
	memcpy(&u, &a.girth, 4);
	h ^= u * 0x85EBCA6Bu;
	memcpy(&u, &a.scale, 4);
	h ^= u;
	h ^= a.tint;
	return h ? h : 1u;
}

static void PortraitPrep(Actor& a, const Library& lib, Renderer& r, float time, BOOL live, int slot)
{
	if (!live && a.poseFrame != r.m_frame) {
		if (a.clip != CL_IDLE) ActorPlay(a, CL_IDLE, 1, 0);
		float len = ActorClipLen(a, lib, r, CL_IDLE);
		if (len < 0.25f) len = 1.6f;
		a.t = fmodf(time * 0.9f + slot * 0.41f, len);
	}
	if (!live || !a.poseValid || a.poseFrame != r.m_frame)
		ActorPose(a, lib, r);
}

static BOOL PortraitSame(Renderer& r, const Actor& a, int slot, float time)
{
	if (a.proc != 3 || !a.poseValid || a.model < 0 || a.model >= (int)r.models.size()) return FALSE;
	if (a.poseFrame != r.m_frame) return FALSE;
	const char* nm = r.models[a.model].name;
	if (!nm || strncmp(nm, "Hum", 3) != 0) return FALSE;
	DrawParams vis = {};
	PortraitVisFill(r, a, time, vis);
	return r.PortraitCanSkip(slot, r.PortraitVisKey(a.pose, vis), PortraitExtra(a));
}

BOOL Game::RenderActorPortrait(int slot, Actor& a, DWORD bg0, DWORD bg1, int fitBody, BOOL live)
{
	M4 world, view, proj;
	V3 eye;
	PortraitPrep(a, m_lib, m_r, m_time, live, slot);
	world = ActorWorld(a, v3(0, 0, 0), PI);
	V3 look;
	float d;
	BOOL body = FALSE;
	float midY = a.height * .5f;
	float rad = a.height * 1.05f;
	look = v3(0, midY, 0);
	if (fitBody) {
		float cx = 0, cy = 0, cz = 0, cr = 0;
		float posedR = 0.f;
		BOOL posed = FALSE;
		float hs = (a.proc == 3 && a.htScale > 1.001f) ? a.htScale : 1.f;
		if (a.proc == 3 && a.poseValid) {
			if (a.frameModel == a.model && a.frameClip == a.clip && a.frameR > 0.15f) {
				cx = a.frameC[0]; cy = a.frameC[1]; cz = a.frameC[2]; cr = a.frameR; posed = TRUE;
			} else if (m_r.CreaturePosedExtent(a.model, a.pose, cx, cy, cz, cr)) {
				a.frameC[0] = cx; a.frameC[1] = cy; a.frameC[2] = cz; a.frameR = cr;
				a.frameClip = a.clip; a.frameModel = a.model; posed = TRUE;
			}
		}
		float h = a.height > 0.25f ? a.height : 1.2f;
		if (posed) posedR = cr * fabsf(a.scale) * hs;
		// 測った半径が身長と合うときだけ使う。バインドの数センチや、髪の倍率前の頭だと足しか映らない。
		// 翼の広いドラゴン等は半径が身長の 2〜5 倍になるため上限を広げて中心を見失わないようにする。
		if (posed && posedR > h * 0.20f && posedR < h * 6.0f) {
			look = MXformPt(world, v3(cx * hs, cy * hs, cz * hs));
			rad = min(posedR * 1.08f, h * 3.5f);
			body = TRUE;
		} else {
			look = v3(0, midY, 0);
			rad = h * 0.62f;
			body = TRUE;
		}
	}
	if (body) {
		d = rad * 1.36f / tanf(.3f);
		eye = look + v3(d * .12f, d * .04f, -d);
	} else if (a.proc == 3) {
		look = ActorJointWorld(a, world, 0);
		V3 chest = ActorJointWorld(a, world, 2);
		float ht = a.htScale > 0.05f ? a.htScale : 1.f;
		look.x *= ht; look.y *= ht; look.z *= ht;
		chest.x *= ht; chest.y *= ht; chest.z *= ht;
		if (!isfinite(look.x) || !isfinite(look.y) || !isfinite(look.z) || !isfinite(chest.y)) {
			look = v3(0, a.height * 0.85f, 0);
			chest = v3(0, a.height * 0.65f, 0);
		}
		look.y = Lerpf(look.y, chest.y, a.wings > 0 ? .12f : .06f);
		d = (a.height / ht) * (a.wings > 0 ? .46f : .34f);
		eye = look + v3(d * .06f, d * .02f, -d);
	} else if (!a.proc) {
		look = ActorJointWorld(a, world, 0);
		d = a.height * .95f;
		eye = look + v3(d * .3f, d * .12f, -d);
	} else {
		look = ActorJointWorld(a, world, 0);
		look.y = Lerpf(look.y, a.height * .55f, .5f);
		d = a.height * 1.35f;
		eye = look + v3(d * .3f, d * .12f, -d);
	}
	if (!isfinite(look.x) || !isfinite(look.y) || !isfinite(look.z) || !isfinite(eye.x) || !isfinite(eye.y) || !isfinite(eye.z) || !isfinite(d) || d < 0.1f) {
		look = v3(0, midY, 0);
		d = max(0.6f, a.height * 0.9f);
		eye = look + v3(d * .06f, d * .02f, -d);
	}
	view = MLookAtLH(eye, look, v3(0, 1, 0));
	float zn = d * 0.04f;
	if (zn < 0.02f) zn = 0.02f;
	if (zn > 0.25f) zn = 0.25f;
	proj = MPerspLH(.6f, 1.f, zn, max(50.f, d * 6.f));
	if (!m_r.BeginPortrait(slot)) return FALSE;
	m_r.SetCamera(view, proj, eye, m_time);
	DrawParams dp;
	dp.outline = 0;
	dp.rim = .22f;
	{
		int r = ((bg0 & 255) + (bg1 & 255)) / 2;
		int g = (((bg0 >> 8) & 255) + ((bg1 >> 8) & 255)) / 2;
		int b = (((bg0 >> 16) & 255) + ((bg1 >> 16) & 255)) / 2;
		m_r.SetPortraitBg(RGBA8(r, g, b));
	}
	m_r.BeginMainPass();
	BOOL drew = ActorDraw(m_r, m_lib, a, world, dp, m_time);
	if (drew) m_r.PortraitFeatherDraw(slot);
	else m_r.PortraitHoldClear(slot);
	m_r.EndPortrait();
	if (drew && a.proc == 3 && a.poseValid && a.model >= 0 && a.model < (int)m_r.models.size()) {
		const char* nm = m_r.models[a.model].name;
		if (nm && strncmp(nm, "Hum", 3) == 0) {
			DrawParams vis;
			PortraitVisFill(m_r, a, m_time, vis);
			m_r.PortraitDidDraw(slot, m_r.PortraitVisKey(a.pose, vis), PortraitExtra(a));
		}
	}
	return drew;
}

static void PortraitJobBg(int cls, DWORD& bg0, DWORD& bg1)
{
	int line = JobLineOf(cls);
	if (line < 0 || line > 5) line = 0;
	int tier = 1;
	if (cls >= 0) {
		int t = ClassInfo(cls).tier;
		if (t >= 1 && t <= 20) tier = t;
	}
	static const int k[6][3] = {
		{ 86, 118, 176 },
		{ 184, 82, 66 },
		{ 62, 138, 88 },
		{ 124, 82, 164 },
		{ 78, 90, 188 },
		{ 184, 152, 70 }
	};
	float u = (tier - 1) / 19.f;
	int r = (int)(k[line][0] * (0.78f + u * 0.34f) + u * 18.f);
	int g = (int)(k[line][1] * (0.78f + u * 0.30f) + u * 12.f);
	int b = (int)(k[line][2] * (0.80f + u * 0.24f) + (1.f - u) * 8.f);
	if (r < 28) r = 28; if (r > 214) r = 214;
	if (g < 24) g = 24; if (g > 200) g = 200;
	if (b < 24) b = 24; if (b > 206) b = 206;
	bg0 = RGBA8(r, g, b);
	bg1 = RGBA8(r, g, b);
}

static unsigned g_portDone = 0xFFFFFFFFu;

void Game::StepPortraitFeathers()
{
	int nWant = 0;
	for (int s = 0; s < Renderer::PORTRAIT_N; s++) if (m_portraitWant[s] > 0) nWant++;
	m_r.PortraitFeatherReset();
	for (int s = 0; s < Renderer::PORTRAIT_N; s++) {
		int want = m_portraitWant[s];
		if (want <= 0) continue;
		if (nWant > 8 && s > 0 && m_portraitKey[s] == want && ((unsigned)s & 1u) != (m_r.m_frame & 1u)) continue;
		Actor* a = NULL;
		BOOL live = TRUE;
		if (want >= 100 && want < 100 + MAX_UNITS) {
			int ui = want - 100;
			if (ui < 0 || ui >= MAX_UNITS) continue;
			if (m_act[ui].model >= 0) a = &m_act[ui];
			else if (m_ptCacheWant[s] == want && m_ptCache[s].model >= 0) { a = &m_ptCache[s]; live = FALSE; }
			else continue;
		} else if (want >= 1 && want <= MAX_ROSTER) {
			const CharData& c = m_save.roster[want - 1];
			if (!c.used) continue;
			int idx = 0;
			for (int i = 0; i < MAX_PARTY && idx < m_showN; i++) {
				int r = m_save.party[i];
				if (r < 0 || r >= MAX_ROSTER || !m_save.roster[r].used) continue;
				if (r == want - 1) { a = &m_showAct[idx]; break; }
				idx++;
			}
			if (!a && m_ptCacheWant[s] == want && m_ptCache[s].model >= 0) { a = &m_ptCache[s]; live = FALSE; }
		}
		if (!a || a->model < 0 || a->wings <= 0 || a->wingGrade <= 0) continue;
		PortraitFeathers(m_r, *a, ActorWorld(*a, v3(0, 0, 0), PI), s, live, m_renderDt);
	}
	m_r.PortraitFeatherUpload();
}

void Game::RenderPortraits()
{
	if (g_portDone == m_r.m_frame) return;
	int nWant = 0;
	for (int s = 0; s < Renderer::PORTRAIT_N; s++) {
		if (m_portraitWant[s] > 0) nWant++;
		else m_portraitKey[s] = m_portraitWant[s];
	}
	if (nWant <= 0) return;
	g_portDone = m_r.m_frame;
	M4 camView = m_r.m_view, camProj = m_r.m_proj;
	V3 camEye = m_r.m_eye;
	float camT = m_r.m_time;
	auto look = [](const CharData& c) -> unsigned {
		unsigned h = (unsigned)c.gender;
		h = h * 16777619u ^ (unsigned)c.cls;
		h = h * 16777619u ^ (unsigned)c.body;
		h = h * 16777619u ^ (unsigned)c.hair;
		h = h * 16777619u ^ (unsigned)c.hairColor;
		h = h * 16777619u ^ (unsigned)c.outfit;
		h = h * 16777619u ^ (unsigned)c.hat;
		h = h * 16777619u ^ (unsigned)c.cape;
		h = h * 16777619u ^ (unsigned)c.lv;
		h = h * 16777619u ^ (unsigned)c.reserved[6];
		h = h * 16777619u ^ (unsigned)c.reserved[7];
		return h;
	};
	auto showOf = [&](int roster) -> Actor* {
		int idx = 0;
		for (int i = 0; i < MAX_PARTY && idx < m_showN; i++) {
			int r = m_save.party[i];
			if (r < 0 || r >= MAX_ROSTER || !m_save.roster[r].used) continue;
			if (r == roster) return &m_showAct[idx];
			idx++;
		}
		return NULL;
	};
	auto fillChar = [&](int s, int want, const CharData& c) {
		unsigned lk = look(c);
		if (m_ptCacheWant[s] != want || m_ptCacheLook[s] != (int)lk) {
			ActorFromChar(m_ptCache[s], m_lib, m_r, c);
			m_ptCacheWant[s] = want;
			m_ptCacheLook[s] = (int)lk;
		}
	};
	auto paint = [&](int s, int want) -> BOOL {
		if (want >= 100 && want < 100 + MAX_UNITS) {
			int ui = want - 100;
			const Unit& u = m_b.u[ui];
			if (ui >= 0 && ui < MAX_UNITS && m_act[ui].model >= 0) {
				DWORD bg0, bg1;
				if (u.team == TEAM_PLAYER) PortraitJobBg(u.ch.cls, bg0, bg1);
				else {
					bg0 = UnitIsHumanFoe(u) ? RGBA8(160, 70, 200) : (UnitIsLucky(u) ? RGBA8(30, 130, 180) : (u.boss ? RGBA8(200, 140, 40) : RGBA8(180, 60, 60)));
					bg1 = UnitIsHumanFoe(u) ? RGBA8(48, 16, 64) : (UnitIsLucky(u) ? RGBA8(8, 36, 64) : RGBA8(50, 14, 20));
				}
				return RenderActorPortrait(s, m_act[ui], bg0, bg1, u.team != TEAM_PLAYER, TRUE);
			}
			if (u.team == TEAM_PLAYER) {
				fillChar(s, want, u.ch);
				DWORD bg0, bg1;
				PortraitJobBg(u.ch.cls, bg0, bg1);
				return RenderActorPortrait(s, m_ptCache[s], bg0, bg1, 0, FALSE);
			}
			const MonsterDef& md = MonsterInfo(u.monster);
			if (UnitIsHumanFoe(u)) {
				if (m_ptCacheWant[s] != want || m_ptCacheLook[s] != -u.lucky) {
					ActorFromChar(m_ptCache[s], m_lib, m_r, u.ch);
					m_ptCache[s].wings = 0;
					m_ptCache[s].hover = 0;
					m_ptCache[s].legOk = 0;
					m_ptCacheWant[s] = want;
					m_ptCacheLook[s] = -u.lucky;
				}
				return RenderActorPortrait(s, m_ptCache[s], RGBA8(160, 70, 200), RGBA8(48, 16, 64), 1, FALSE);
			}
			if (m_ptCacheWant[s] != want || m_ptCacheLook[s] != u.monster) {
				ActorFromMonster(m_ptCache[s], m_lib, m_r, u.monster, u.boss);
				m_ptCacheWant[s] = want;
				m_ptCacheLook[s] = u.monster;
			}
			if (md.look == LK_MESH && m_ptCache[s].proc != 3) return FALSE;
			return RenderActorPortrait(s, m_ptCache[s], UnitIsLucky(u) ? RGBA8(30, 130, 180) : (u.boss ? RGBA8(200, 140, 40) : RGBA8(180, 60, 60)), UnitIsLucky(u) ? RGBA8(8, 36, 64) : RGBA8(50, 14, 20), 1, FALSE);
		}
		if (want >= 1 && want <= MAX_ROSTER) {
			const CharData& c = m_save.roster[want - 1];
			if (!c.used) return FALSE;
			Actor* sh = showOf(want - 1);
			DWORD bg0, bg1;
			PortraitJobBg(c.cls, bg0, bg1);
			if (sh && sh->model >= 0 && sh->poseValid) {
				return RenderActorPortrait(s, *sh, bg0, bg1, 0, TRUE);
			}
			fillChar(s, want, c);
			return RenderActorPortrait(s, m_ptCache[s], bg0, bg1, 0, FALSE);
		}
		return FALSE;
	};
	auto heldNow = [&](int s, int want) -> BOOL {
		if (m_portraitKey[s] != want) return FALSE;
		BOOL live = TRUE;
		Actor* a = NULL;
		if (want >= 100 && want < 100 + MAX_UNITS) {
			int ui = want - 100;
			if (ui < 0 || ui >= MAX_UNITS) return FALSE;
			if (m_act[ui].model >= 0) a = &m_act[ui];
			else if (m_ptCacheWant[s] == want && m_ptCache[s].model >= 0) { a = &m_ptCache[s]; live = FALSE; }
			else return FALSE;
		} else if (want >= 1 && want <= MAX_ROSTER) {
			if (!m_save.roster[want - 1].used) return FALSE;
			Actor* sh = showOf(want - 1);
			if (sh && sh->model >= 0 && sh->poseValid) a = sh;
			else if (m_ptCacheWant[s] == want && m_ptCache[s].model >= 0) { a = &m_ptCache[s]; live = FALSE; }
			else return FALSE;
		} else return FALSE;
		if (!a) return FALSE;
		PortraitPrep(*a, m_lib, m_r, m_time, live, s);
		return PortraitSame(m_r, *a, s, m_time);
	};
	int due = 0, held = 0;
	for (int s = 0; s < Renderer::PORTRAIT_N; s++) {
		int want = m_portraitWant[s];
		if (want <= 0) continue;
		if (nWant > 8 && s > 0 && m_portraitKey[s] == want && ((unsigned)s & 1u) != (m_r.m_frame & 1u)) continue;
		due++;
		if (heldNow(s, want)) held++;
	}
	// 全員が直前と同じ絵なら、アトラスも GPU も触らない。
	// 一部だけ変わるときは、変わらない枠の絵を写して残し、変わった枠だけ描く。
	// 全員が変わるときは写さず、その面を消してから描く。前の HUD がまだ読んでいる面を待たない。
	if (due > 0 && held == due) return;
	BOOL anyReady = FALSE;
	for (int s = 0; s < Renderer::PORTRAIT_N; s++) {
		if (m_portraitWant[s] > 0 && m_portraitKey[s] == m_portraitWant[s]) { anyReady = TRUE; break; }
	}
	const BOOL keepOld = (nWant > 8) || held > 0 || anyReady;
	m_r.SetPortraitPreserve(keepOld ? TRUE : FALSE);
	auto paintSlot = [&](int s, int want) {
		OmakeTacticsPumpInput();
		if (!paint(s, want)) {
			m_portraitKey[s] = -1;
			m_r.PortraitHoldClear(s);
			return;
		}
		m_portraitKey[s] = want;
	};
	// 動いている先頭枠が毎フレーム予算を使うと、未描画の枠が一生空のままになる。
	// まだ絵が無い枠を先に塗り、揃ったフレームから今までどおり動く顔を更新する。
	int filled = 0;
	for (int s = 0; s < Renderer::PORTRAIT_N; s++) {
		int want = m_portraitWant[s];
		if (want <= 0) { m_portraitKey[s] = want; continue; }
		if (m_portraitKey[s] == want) continue;
		paintSlot(s, want);
		filled++;
	}
	if (filled <= 0) {
		for (int s = 0; s < Renderer::PORTRAIT_N; s++) {
			int want = m_portraitWant[s];
			if (want <= 0) continue;
			if (nWant > 8 && s > 0 && m_portraitKey[s] == want && ((unsigned)s & 1u) != (m_r.m_frame & 1u)) continue;
			if (keepOld && heldNow(s, want)) continue;
			paintSlot(s, want);
		}
	}
	m_r.FinishPortraits();
	m_r.SetCamera(camView, camProj, camEye, camT);
}

int Game::RosterPortrait(int roster) const
{
	if (roster < 0) return -1;
	int want = roster + 1;
	for (int s = 0; s < Renderer::PORTRAIT_N; s++) if (m_portraitWant[s] == want) return s;
	return -1;
}

void Game::PrepareMenuPortraits()
{
	int idx[Renderer::PORTRAIT_N];
	int n = 0;
	auto add = [&](int r) {
		if (r < 0 || r >= MAX_ROSTER || n >= Renderer::PORTRAIT_N) return;
		if (!m_save.roster[r].used) return;
		for (int i = 0; i < n; i++) if (idx[i] == r) return;
		idx[n++] = r;
	};
	if (m_screen == SC_BASE) {
		if (m_homeUi && !m_mapLook && !m_shop && !m_codex && !m_slotUi && m_jobRedo != 1 && m_jobRedo != 3) {
			int cap = PartyCap();
			for (int i = 0; i < cap; i++) add(m_save.party[i]);
		}
	} else if (m_screen == SC_PARTY) {
		add(m_partySel);
		int begin = m_rosterPage * 20;
		int cap = RosterCap();
		for (int i = 0; i < 20 && begin + i < cap; i++) add(begin + i);
	} else if (m_screen == SC_EVOLVE) {
		if (m_jobRedo == 2 || m_jobRedo == 3) {
			add(m_jobWho);
		} else if (m_evoCut) {
			add(m_evoRoster);
		} else {
			add(m_evMain);
			add(m_evPartner[0]);
			add(m_evPartner[1]);
			int cap = RosterCap();
			for (int i = 0; i < cap; i++) add(i);
		}
	} else if (m_screen == SC_RESULT) {
		for (int i = 0; i < m_resultN; i++) add(m_resultRoster[i]);
	}
	for (int s = 0; s < Renderer::PORTRAIT_N; s++)
		m_portraitWant[s] = s < n ? idx[s] + 1 : 0;
}

void Game::DrawPortrait(int slot, float x, float y, float s, DWORD frame)
{
	if (slot < 0 || slot >= Renderer::PORTRAIT_N || m_portraitKey[slot] <= 0) {
		m_r.HudRect(x, y, s, s, RGBA8(30, 34, 50, 220));
	} else {
		float u0 = (slot % 6) / 6.f, v0 = (slot / 6) / 4.f;
		m_r.HudRectGrad(x, y, s, s, RGBA8(16, 22, 40, 220), RGBA8(42, 54, 86, 220));
		m_r.HudImage(m_r.PortraitSrv(), x, y, s, s, u0, v0, u0 + 1.f / 6.f, v0 + .25f, 0xFFFFFFFF);
		m_r.HudRectGrad(x + 1.f, y + 1.f, max(1.f, s - 2.f), max(1.f, s * 0.16f), RGBA8(255, 255, 255, 26), RGBA8(255, 255, 255, 0));
	}
	m_r.HudFrame(x, y, s, s, max(1.f, U(2)), frame);
}

// ============================================================ 粒子
void Game::Burst(V3 p, int n, float spd, float size, float life, float r, float g, float b, int shape, int add, float grav, float stretch, float upBias, float size1)
{
	for (int i = 0; i < n; i++) {
		Particle q = {};
		V3 d = Norm(v3(m_rng.F(-1, 1), m_rng.F(-1, 1) + upBias, m_rng.F(-1, 1)));
		q.p = p;
		q.v = d * (spd * m_rng.F(.4f, 1.f));
		q.life = q.max = life * m_rng.F(.7f, 1.2f);
		q.size = size * m_rng.F(.7f, 1.2f);
		q.size1 = size1 >= 0 ? size1 : q.size * .2f;
		q.r = r; q.g = g; q.b = b; q.a = 1;
		q.shape = shape; q.add = add; q.grav = grav; q.stretch = stretch;
		q.drag = 1.6f;
		m_parts.push_back(q);
	}
}

static BOOL WingDownbeat(float prev, float now)
{
	return prev > 0.55f && now <= 0.55f;
}

void Game::ShedFeathers(Actor& a, V3 origin, float face, BOOL hard)
{
	if (m_parts.size() > 4800) return;
	if (!a.poseValid || a.poseFrame != m_r.m_frame) ActorPose(a, m_lib, m_r);
	M4 world = ActorWorld(a, origin, face);
	if (a.proc == 3) {
		float hs = a.htScale > 0.05f ? a.htScale : 1.f;
		if (hs < 0.999f || hs > 1.001f) world = MMul(MScale(hs, hs, hs), world);
	}
	const BOOL inCreate = (m_screen == SC_CREATE);
	int per = inCreate ? (hard ? 5 : 3) : (hard ? 8 : 5);
	float fx = sinf(face), fz = cosf(face);
	float rx = fz, rz = -fx;
	for (int side = 0; side < 2; side++) {
		float s = side ? -1.f : 1.f;
		for (int i = 0; i < per; i++) {
			float along = m_rng.F(inCreate ? 0.52f : 0.42f, 1.f);
			V3 pos, out, sweep;
			if (!WingSweepDir(m_r, a, world, side, along, pos, out, sweep)) {
				float span = m_rng.F(0.35f, 1.05f);
				pos = v3(origin.x + rx * s * span, origin.y + a.height * 0.62f, origin.z + rz * s * span);
				out = v3(rx * s, 0.f, rz * s);
				sweep = v3(0.f, -1.6f, 0.f);
			}
			Particle q = {};
			q.p = pos + out * 0.1f;
			if (inCreate) {
				q.p.x -= fx * 0.14f;
				q.p.z -= fz * 0.14f;
			}
			// 初速は翼がその瞬間に動いている向き。上には足さない。
			V3 v = sweep + out * (hard ? 0.85f : 0.22f);
			if (inCreate) {
				v.x -= fx * 0.24f;
				v.z -= fz * 0.24f;
			}
			if (hard) v.y -= 1.3f;
			if (v.y > 0.05f) v.y = -0.35f;
			q.v = v * m_rng.F(0.88f, 1.12f);
			q.v.x += m_rng.F(-0.12f, 0.12f);
			q.v.z += m_rng.F(-0.12f, 0.12f);
			if (!inCreate || m_previewWind) {
				const TacClimate& clim = TacClimateRead();
				q.v.x += clim.windX * 0.62f;
				q.v.z += clim.windZ * 0.62f;
				q.v.y += clim.lift * 0.16f;
			}
			q.max = m_rng.F(hard ? 1.8f : 1.6f, hard ? 3.1f : 2.6f);
			q.life = q.max * 0.82f;
			q.size = m_rng.F(hard ? 0.28f : 0.22f, hard ? 0.52f : 0.40f) * (inCreate ? 0.74f : 1.f);
			q.size1 = q.size * 0.72f;
			if (a.wingGrade >= 3) { q.r = 0.98f; q.g = m_rng.F(0.62f, 0.78f); q.b = m_rng.F(0.78f, 0.92f); }
			else if (a.wingGrade == 2) { q.r = 1.f; q.g = m_rng.F(0.9f, 0.98f); q.b = m_rng.F(0.7f, 0.84f); }
			else { q.r = m_rng.F(0.9f, 1.f); q.g = m_rng.F(0.74f, 0.86f); q.b = m_rng.F(0.46f, 0.6f); }
			q.a = 1.f;
			q.shape = 8;
			q.add = a.wingGrade >= 2 ? 1 : 0;
			q.grav = m_rng.F(4.2f, 5.4f);
			q.stretch = m_rng.F(-7.5f, 7.5f);
			q.spin = m_rng.F(0.f, 6.2832f);
			q.drag = m_rng.F(0.28f, 0.48f);
			q.wxHit = 9;
			q.nHit = 0;
			m_parts.push_back(q);
		}
	}
}

static BOOL UnitPoseUp(const Actor& a, const Unit& u, float dieT, float shownHp)
{
	if (a.clip == CL_DEATH || dieT >= 0.f || (!u.alive && shownHp < 0.f)) return FALSE;
	float hp = shownHp >= 0.f ? shownHp : (float)u.hp;
	return hp > 0.5f;
}

// 引きずり跡・焦げ・踏み荒らし・凍結跡（256x256 RGBA8）。戦闘と拠点で別保持。
enum { MARKS_N = 256 };
static BYTE s_battleMarks[MARKS_N * MARKS_N * 4];
static BYTE s_homeMarks[MARKS_N * MARKS_N * 4];
static BOOL s_battleMarksDirty = FALSE;
static BOOL s_homeMarksDirty = FALSE;
static int s_marksBoundKind = -1; // 0=battle 1=home

void Game::ResetGroundMarks(BOOL home)
{
	BYTE* dst = home ? s_homeMarks : s_battleMarks;
	memset(dst, 0, MARKS_N * MARKS_N * 4);
	if (home) s_homeMarksDirty = TRUE;
	else s_battleMarksDirty = TRUE;
	s_marksBoundKind = -1;
}

static inline void StampTexelMax(BYTE* buf, int tx, int tz, int ch, int val)
{
	if (tx < 0 || tz < 0 || tx >= MARKS_N || tz >= MARKS_N || ch < 0 || ch > 3) return;
	int idx = (tz * MARKS_N + tx) * 4 + ch;
	int nv = val > 255 ? 255 : val;
	if (nv > buf[idx]) buf[idx] = (BYTE)nv;
}

void Game::StampGroundRing(float cx, float cz, float rad, float strength, int kind, BOOL home)
{
	if (rad <= 0.02f || strength <= 0.01f) return;
	BYTE* buf = home ? s_homeMarks : s_battleMarks;
	int ch = Clampi(kind, 0, 3);
	float scale = (float)MARKS_N / (float)MAPN;
	float gx = cx * scale, gz = cz * scale, gr = rad * scale;
	int x0 = max(0, (int)floorf(gx - gr)), x1 = min(MARKS_N - 1, (int)ceilf(gx + gr));
	int z0 = max(0, (int)floorf(gz - gr)), z1 = min(MARKS_N - 1, (int)ceilf(gz + gr));
	float invR = 1.f / max(0.5f, gr);
	for (int tz = z0; tz <= z1; tz++) for (int tx = x0; tx <= x1; tx++) {
		float dx = (tx + 0.5f - gx) * invR;
		float dz = (tz + 0.5f - gz) * invR;
		float d2 = dx * dx + dz * dz;
		if (d2 >= 1.f) continue;
		float fall = 1.f - sqrtf(d2);
		int v = (int)(fall * strength * 255.f);
		if (v > 0) StampTexelMax(buf, tx, tz, ch, v);
	}
	if (home) s_homeMarksDirty = TRUE;
	else s_battleMarksDirty = TRUE;
}

void Game::StampGroundDrag(float x0, float z0, float x1, float z1, float width, float strength, int kind, BOOL home)
{
	float dx = x1 - x0, dz = z1 - z0;
	float len = sqrtf(dx * dx + dz * dz);
	int steps = Clampi((int)ceilf(len * 4.5f) + 1, 1, 24);
	for (int i = 0; i <= steps; i++) {
		float t = (float)i / (float)steps;
		StampGroundRing(x0 + dx * t, z0 + dz * t, width, strength, kind, home);
	}
}

void Game::SyncGroundMarks(BOOL home, float dt)
{
	(void)dt;
	int want = home ? 1 : 0;
	BOOL& dirty = home ? s_homeMarksDirty : s_battleMarksDirty;
	if (dirty || s_marksBoundKind != want) {
		m_r.UploadGroundMarks(home ? s_homeMarks : s_battleMarks);
		dirty = FALSE;
		s_marksBoundKind = want;
	}
}

// 欠け・破砕した 3D 破片（岩・木片・氷晶・魔法片）
void Game::SpawnDebris(V3 p, V3 vel, int kind, int n, float sc, DWORD tint)
{
	for (int k = 0; k < n; k++) {
		int slot = -1;
		float bestLife = 1e9f;
		for (int i = 0; i < DEBRIS_N; i++) {
			if (!m_debris[i].on) { slot = i; break; }
			if (m_debris[i].life < bestLife) { bestLife = m_debris[i].life; slot = i; }
		}
		if (slot < 0) return;
		DebrisBit& d = m_debris[slot];
		memset(&d, 0, sizeof(d));
		d.on = 1;
		d.kind = kind; // 0岩 1木片 2氷晶 3光晶
		d.x = p.x + m_rng.F(-0.18f, 0.18f);
		d.y = p.y + m_rng.F(0.02f, 0.22f);
		d.z = p.z + m_rng.F(-0.18f, 0.18f);
		float ang = m_rng.F(0.f, 6.2831853f);
		float sp = m_rng.F(0.9f, 3.4f);
		d.vx = vel.x * 0.45f + cosf(ang) * sp;
		d.vy = vel.y * 0.35f + m_rng.F(1.8f, 4.6f);
		d.vz = vel.z * 0.45f + sinf(ang) * sp;
		d.rx = m_rng.F(0.f, 6.283f);
		d.ry = m_rng.F(0.f, 6.283f);
		d.rz = m_rng.F(0.f, 6.283f);
		d.srx = m_rng.F(-9.f, 9.f);
		d.sry = m_rng.F(-9.f, 9.f);
		d.srz = m_rng.F(-9.f, 9.f);
		d.sc = sc * m_rng.F(0.65f, 1.35f);
		d.life = d.maxLife = m_rng.F(0.85f, 1.85f);
		d.tint = tint;
	}
}

void Game::SpawnSlab(float x, float y, float z, float sink)
{
	int slot = -1;
	float bestLife = 1e9f;
	for (int i = 0; i < DEBRIS_N; i++) {
		if (!m_debris[i].on) { slot = i; break; }
		if (m_debris[i].life < bestLife) { bestLife = m_debris[i].life; slot = i; }
	}
	if (slot < 0) return;
	DebrisBit& d = m_debris[slot];
	memset(&d, 0, sizeof(d));
	d.on = 1;
	d.kind = 4;
	d.x = d.ox = x;
	d.y = d.ry = y;
	d.z = d.oz = z;
	d.sink = sink;
	d.sc = 0.96f;
	d.life = d.maxLife = 2.8f;
	d.tint = RGBA8(152, 134, 108);
	d.srx = m_rng.F(-1.6f, 1.6f);
	d.sry = m_rng.F(-0.9f, 0.9f);
	d.srz = m_rng.F(-1.4f, 1.4f);
}

void Game::FillHideGreen()
{
	if (m_screen != SC_BATTLE || !TacHasVar(m_b, TAC_VAR_VEIL)) return;
	float scale = (float)MARKS_N / (float)MAPN;
	int step = (int)scale;
	if (step < 1) step = 1;
	BOOL changed = FALSE;
	for (int z = 0; z < MAPN; z++) for (int x = 0; x < MAPN; x++) {
		int v = VeilShows(x, z) ? 0 : 220;
		int tx0 = (int)(x * scale);
		int tz0 = (int)(z * scale);
		for (int dz = 0; dz < step; dz++) for (int dx = 0; dx < step; dx++) {
			int tx = tx0 + dx, tz = tz0 + dz;
			if (tx < 0 || tz < 0 || tx >= MARKS_N || tz >= MARKS_N) continue;
			BYTE& px = s_battleMarks[(tz * MARKS_N + tx) * 4 + 1];
			if (px == (BYTE)v) continue;
			px = (BYTE)v;
			changed = TRUE;
		}
	}
	if (changed) s_battleMarksDirty = TRUE;
}

void Game::UpdateDebris(float dt)
{
	if (dt <= 0.f) return;
	if (dt > 0.05f) dt = 0.05f;
	const BOOL home = (m_screen != SC_BATTLE && m_showBuilt);
	const BOOL cutView = (m_screen == SC_BATTLE && m_seqCut && m_cutStage >= 1 && m_cutStage <= 3);
	const Map& gm = (m_screen == SC_BATTLE) ? m_b.map : m_showMap;
	const BOOL haveMap = (m_screen == SC_BATTLE || m_showBuilt);
	for (int i = 0; i < DEBRIS_N; i++) {
		DebrisBit& d = m_debris[i];
		if (!d.on) continue;
		d.life -= dt;
		if (d.life <= 0.f) { d.on = 0; continue; }
		if (d.kind == 4) {
			float age = d.maxLife - d.life;
			if (age < 0.48f) {
				d.x = d.ox + sinf(age * 34.f) * 0.08f;
				d.z = d.oz + cosf(age * 27.f) * 0.06f;
				d.y = d.ry + sinf(age * 46.f) * 0.045f;
				d.vy = 0.f;
				d.rx += d.srx * dt;
				continue;
			}
		}
		float px0 = d.x, pz0 = d.z, py0 = d.y;
		const BOOL floodActive = (m_screen == SC_BATTLE && TacHasVar(m_b, TAC_VAR_FLOOD) && m_b.stampedeLine > 0);
		const float floodY = floodActive ? (cutView ? (TacFloodSurfaceY(m_b) - m_cutAnchor.y) : TacFloodSurfaceY(m_b)) : -9999.f;
		const BOOL submerged = (floodActive && d.y < floodY) || (haveMap && gm.theme == TH_SEABED);
		const BOOL hiGrav = (m_screen == SC_BATTLE && TacHasVar(m_b, TAC_VAR_GRAV));
		const BOOL recoilOn = (m_screen == SC_BATTLE && TacHasVar(m_b, TAC_VAR_RECOIL));
		{
			const TacClimate& clim = TacClimateRead();
			float couple = 0.1f;
			if (d.kind == 1) couple = 0.5f;
			else if (d.kind == 2) couple = 0.25f;
			else if (d.kind == 3) couple = 0.15f;
			if (d.wind) couple = (d.kind == 0) ? 0.9f : 1.3f;
			if (submerged) couple *= 0.22f;
			float rel = couple * dt;
			if (rel > 0.42f) rel = 0.42f;
			d.vx += (clim.windX - d.vx) * rel;
			d.vz += (clim.windZ - d.vz) * rel;
			float grav = 14.5f;
			if (d.wind) {
				grav = (d.kind == 2) ? 1.5f : 3.2f;
				d.vy += clim.lift * 0.22f * dt;
			}
			if (haveMap && gm.theme == TH_ORBIT) grav *= 0.42f;
			else if (haveMap && gm.theme == TH_HEAVEN) grav *= 0.78f;
			if (hiGrav) grav *= 1.85f;
			if (submerged) {
				grav *= 0.28f;
				d.vx += sinf(m_time * 1.45f + d.z * 0.35f) * 0.65f * dt;
				d.vz += cosf(m_time * 1.18f + d.x * 0.35f) * 0.55f * dt;
			}
			d.vy -= grav * dt;
		}
		float drag = expf(-(submerged ? 2.85f : 0.45f) * dt);
		d.vx *= drag; d.vz *= drag;
		if (submerged) d.vy *= expf(-1.65f * dt);
		d.x += d.vx * dt;
		d.y += d.vy * dt;
		d.z += d.vz * dt;
		if (floodActive && !cutView && py0 >= floodY && d.y < floodY && d.vy < -0.5f) {
			int s = m_ripHead % TAC_RIPN;
			m_rip[s][0] = d.x; m_rip[s][1] = m_time; m_rip[s][2] = d.z; m_rip[s][3] = 0.72f;
			m_ripHead++;
		}
		d.rx += d.srx * dt;
		d.ry += d.sry * dt;
		d.rz += d.srz * dt;
		if (cutView) {
			if (d.y <= 0.04f && d.vy < 0.f) {
				d.y = 0.04f;
				float rest = (d.kind == 1 ? 0.35f : 0.48f) * (recoilOn ? 1.32f : 1.f);
				d.vy = fabsf(d.vy) * rest;
				d.vx *= 0.62f; d.vz *= 0.62f;
				d.srx *= 0.6f; d.sry *= 0.6f; d.srz *= 0.6f;
				if (d.vy < 0.45f) { d.vy = 0.f; d.srx = d.sry = d.srz = 0.f; }
			}
			continue;
		}
		if (d.kind == 4) {
			if (d.sink > -8.f && d.y <= d.sink && d.vy < 0.f) {
				float ix = d.x, iy = d.sink, iz = d.z;
				d.on = 0;
				TacSfx(TS_FALL);
				m_shake = max(m_shake, 0.52f);
				StampGroundRing(ix, iz, 0.72f, 0.85f, 0, home);
				SpawnDebris(v3(ix, iy + 0.06f, iz), v3(0, 3.8f, 0), 0, 14, 0.30f, RGBA8(168, 146, 118));
				Burst(v3(ix, iy + 0.10f, iz), 22, 2.8f, 0.09f, 0.62f, 0.72f, 0.64f, 0.52f, 0, 1, 6.f, 0.4f, 1.2f);
				Burst(v3(ix, iy + 0.06f, iz), 10, 3.2f, 0.12f, 0.45f, 0.85f, 0.76f, 0.62f, 1, 1, 1.5f, 1.2f, 0.2f);
				continue;
			}
			if (d.y < -28.f) d.on = 0;
			continue;
		}
		if (haveMap) {
			int ix = (int)floorf(d.x), iz = (int)floorf(d.z);
			if (Map::In(ix, iz)) {
				const Cell& c = gm.At(ix, iz);
				if (c.t != T_VOID && c.t != T_CHASM) {
					float gy = gm.TopY(ix, iz);
					if (py0 >= gy - 0.1f && d.y <= gy + 0.04f && d.vy < 0.f) {
						if (c.t == T_WATER || c.t == T_LAVA) {
							int s = m_ripHead % TAC_RIPN;
							m_rip[s][0] = d.x; m_rip[s][1] = m_time; m_rip[s][2] = d.z; m_rip[s][3] = 0.85f;
							m_ripHead++;
							Burst(v3(d.x, gy + 0.05f, d.z), 4, 1.8f, 0.04f, 0.35f, 0.8f, 0.9f, 1.f, 0, 1, 10.f);
							d.on = 0; continue;
						}
						d.y = gy + 0.04f;
						if (d.bounces < 2 && (fabsf(d.vx) + fabsf(d.vz)) > 0.4f)
							StampGroundDrag(px0, pz0, d.x, d.z, 0.22f, 0.55f, 0, home);
						d.bounces++;
						d.vy = fabsf(d.vy) * (d.kind == 1 ? 0.32f : 0.46f) * (recoilOn ? 1.32f : 1.f);
						d.vx *= 0.58f; d.vz *= 0.58f;
						d.srx *= 0.55f; d.sry *= 0.55f; d.srz *= 0.55f;
						if (d.vy < 0.4f || d.bounces > 3) { d.vy = 0.f; d.vx *= 0.2f; d.vz *= 0.2f; d.srx = d.sry = d.srz = 0.f; }
					}
				}
			}
		}
		if (d.y < -28.f) d.on = 0;
	}
}

void Game::DrawDebris(const M4* mapXform)
{
	for (int i = 0; i < DEBRIS_N; i++) {
		const DebrisBit& d = m_debris[i];
		if (!d.on) continue;
		float fade = Clampf(d.life / max(0.05f, d.maxLife) * 3.5f, 0.f, 1.f);
		float s = d.sc * (0.5f + 0.5f * fade);
		if (d.kind == 4) s = d.sc;
		M4 rot = MMul(MMul(MRotX(d.rx), MRotY(d.ry)), MRotZ(d.rz));
		float sy = (d.kind == 4) ? s * 0.48f : s * (d.kind == 2 ? 1.55f : 0.85f);
		M4 w = MMul(MMul(MScale(s, sy, (d.kind == 4) ? s : s * 1.15f), rot), MTrans(d.x, d.y, d.z));
		if (mapXform) w = MMul(w, *mapXform);
		DrawParams dp = {};
		dp.tint = d.tint;
		dp.noTess = 1;
		dp.twoSided = 1;
		if (d.kind == 3) { dp.emissive = 0.9f; dp.flash = 0.4f; }
		const GpuMesh& mesh = (d.kind == 4 || d.kind == 1) ? m_lib.sq : ((d.kind == 2 || d.kind == 3) ? m_lib.ice : m_lib.pyr);
		m_r.DrawStatic(mesh, w, dp);
	}
}

void Game::WeatherTread(const Unit& u, int x, int z)
{
	if (m_screen != SC_BATTLE || !Map::In(x, z)) return;
	if (UnitMoveType(u) == MV_FLY) return;
	int wx = TacWx(m_b.weather);
	{
		float sp = (float)UnitSpan(u);
		int mkKind = (wx == WX_SNOW || wx == WX_HAIL) ? 3 : ((wx == WX_RAIN || wx == WX_STORM) ? 2 : 0);
		float str = (sp > 1.5f) ? 0.52f : ((wx != WX_CLEAR) ? 0.34f : 0.16f);
		StampGroundRing(x + 0.5f, z + 0.5f, 0.32f * sp, str, mkKind, FALSE);
	}
	if (wx == WX_CLEAR || wx == WX_FOG || wx == WX_HEAT) return;
	int i = z * MAPN + x;
	int d = m_cover[i];
	if (d < 4) {
		if (m_b.map.At(x, z).t != T_WATER) return;
	}
	int vanish = max(1, d / 6);
	int shove = max(0, d / 3);
	if (vanish + shove > d) { vanish = d / 5; shove = d - vanish; }
	m_cover[i] = (unsigned char)(d - vanish - shove);
	float fx = sinf(u.face), fz = cosf(u.face);
	int lx, lz;
	if (fabsf(fx) > fabsf(fz)) { lx = 0; lz = fx >= 0.f ? 1 : -1; }
	else { lz = 0; lx = fz >= 0.f ? -1 : 1; }
	int side[2][2] = { { x + lx, z + lz }, { x - lx, z - lz } };
	for (int s = 0; s < 2; s++) {
		int sx = side[s][0], sz = side[s][1];
		if (!Map::In(sx, sz)) continue;
		int t = m_b.map.At(sx, sz).t;
		if (t == T_VOID || t == T_CHASM) continue;
		int si = sz * MAPN + sx;
		int nd = m_cover[si] + shove / 2;
		if (nd > 220) nd = 220;
		m_cover[si] = (unsigned char)nd;
	}
	if (m_parts.size() > 3600) return;
	float gy = m_b.map.StandY(x, z);
	for (int k = 0; k < 4; k++) {
		float ang = (k + 0.5f) * 1.5708f + u.face;
		Particle q = {};
		q.p = v3(x + 0.5f, gy + 0.08f, z + 0.5f);
		q.v = v3(cosf(ang) * m_rng.F(1.2f, 2.4f), m_rng.F(0.8f, 1.8f), sinf(ang) * m_rng.F(1.2f, 2.4f));
		q.life = q.max = m_rng.F(0.28f, 0.48f);
		q.size = 0.05f; q.size1 = 0.02f; q.a = 1;
		q.grav = (wx == WX_SNOW || wx == WX_PETAL) ? 2.4f : 12.f;
		q.drag = 0.4f; q.add = 1; q.shape = 0; q.wxHit = 0;
		if (wx == WX_SNOW) { q.r = 0.95f; q.g = 0.97f; q.b = 1.f; q.wxHit = 3; }
		else if (wx == WX_ASH) { q.r = 0.55f; q.g = 0.4f; q.b = 0.32f; q.wxHit = 4; }
		else if (wx == WX_SAND) { q.r = 0.9f; q.g = 0.75f; q.b = 0.4f; q.wxHit = 6; }
		else if (wx == WX_HAIL) { q.r = 0.9f; q.g = 0.95f; q.b = 1.f; q.wxHit = 5; }
		else if (wx == WX_PETAL) { q.r = 1.f; q.g = 0.7f; q.b = 0.78f; q.wxHit = 7; }
		else { q.r = 0.7f; q.g = 0.84f; q.b = 1.f; }
		m_parts.push_back(q);
	}
}

void Game::TickClimate(float dt)
{
	int wx = WX_CLEAR, hour = HR_NOON, theme = TH_PLAINS;
	DWORD seed = 1;
	if (m_screen == SC_BATTLE) {
		wx = TacWx(m_b.weather);
		hour = TacHour(m_b.weather);
		theme = m_b.map.theme;
		seed = m_b.map.seed ? m_b.map.seed : 1;
	} else if ((m_screen == SC_BASE || m_screen == SC_RESULT || m_screen == SC_PARTY || m_screen == SC_EVOLVE) && m_showBuilt) {
		HomeSky(wx, hour);
		theme = m_showMap.theme;
		seed = m_showMap.seed ? m_showMap.seed : (m_mapSeed ? m_mapSeed : 1);
	} else if (m_screen == SC_CREATE) {
		if (m_showBuilt) {
			HomeSky(wx, hour);
			theme = m_showMap.theme;
			seed = m_showMap.seed ? m_showMap.seed : 17;
		} else seed = 17;
		if (!m_previewRain && (wx == WX_RAIN || wx == WX_STORM)) wx = WX_CLEAR;
		if (m_previewRain) wx = (m_previewWind || wx == WX_STORM) ? WX_STORM : WX_RAIN;
		if (m_previewNight) hour = HR_NIGHT;
		else if (hour == HR_NIGHT || hour == HR_DEEP || hour == HR_STAR || hour == HR_MOON) hour = HR_MORNING;
	}
	TacClimateTick(dt, m_time, wx, hour, theme, seed);
}

void Game::TickAeolian(float dt)
{
	if (dt <= 0.f) return;
	const BOOL mapOn = (m_screen == SC_BATTLE)
		|| ((m_screen == SC_BASE || m_screen == SC_RESULT || m_screen == SC_PARTY || m_screen == SC_EVOLVE) && m_showBuilt)
		|| (m_screen == SC_CREATE && m_showBuilt && (m_previewWind || m_previewRain));
	if (!mapOn) return;
	if (m_screen == SC_BATTLE && m_seqCut && m_cutStage >= 1 && m_cutStage <= 3) return;
	const TacClimate& c = TacClimateRead();
	if (!c.live) return;
	const Map& map = (m_screen == SC_BATTLE) ? m_b.map : m_showMap;
	int q = QualityNow();
	float rate = 0.3f + c.speed * 0.52f + c.gust * 1.35f;
	if (c.wx == WX_STORM || c.wx == WX_SAND) rate *= 1.35f;
	else if (c.wx == WX_FOG) rate *= 0.4f;
	else if (c.wx == WX_CLEAR && c.speed < 2.2f) rate *= 0.5f;
	if (q <= 0 || q == 4) rate *= 0.55f;
	int cap = 6 + (int)(c.speed * 2.35f + c.gust * 6.f);
	if (c.wx == WX_STORM || c.wx == WX_SAND) cap += 8;
	if (q <= 0 || q == 4) cap = cap * 2 / 3;
	if (cap < 4) cap = 4;
	if (cap > 64) cap = 64;
	m_aeolAcc += dt * rate;
	int guard = 0;
	while (m_aeolAcc >= 1.f && guard < 5) {
		m_aeolAcc -= 1.f;
		guard++;
		int windN = 0, empty = -1, oldW = -1;
		float oldLife = 1e9f;
		for (int i = 0; i < DEBRIS_N; i++) {
			DebrisBit& bit = m_debris[i];
			if (!bit.on) { if (empty < 0) empty = i; continue; }
			if (!bit.wind) continue;
			windN++;
			if (bit.life < oldLife) { oldLife = bit.life; oldW = i; }
		}
		int slot = -1;
		if (windN >= cap) slot = oldW;
		else if (empty >= 0) slot = empty;
		else slot = oldW;
		if (slot < 0) { m_aeolAcc = 0.f; return; }
		float dx = 0.f, dz = -1.f;
		float hsp = sqrtf(c.windX * c.windX + c.windZ * c.windZ);
		if (hsp > 0.08f) { dx = -c.windX / hsp; dz = -c.windZ / hsp; }
		float px = -dz, pz = dx;
		int found = 0;
		float x = 0.f, y = 0.f, z = 0.f;
		for (int t = 0; t < 6 && !found; t++) {
			float side = m_rng.F(-7.5f, 7.5f);
			float back = m_rng.F(9.f, 15.f);
			x = m_camTarget.x + dx * back + px * side;
			z = m_camTarget.z + dz * back + pz * side;
			int ix = (int)floorf(x), iz = (int)floorf(z);
			if (!Map::In(ix, iz)) continue;
			const Cell& cell = map.At(ix, iz);
			if (cell.t == T_VOID || cell.t == T_CHASM) continue;
			y = map.TopY(ix, iz) + m_rng.F(0.35f, 1.6f + c.speed * 0.12f);
			found = 1;
		}
		if (!found) continue;
		int kind = 1;
		DWORD tint = RGBA8(168, 156, 96);
		float sc = 0.038f;
		int theme = c.theme;
		int wx = c.wx;
		if (wx == WX_SNOW || theme == TH_SNOW) { kind = 2; tint = RGBA8(236, 244, 255); sc = 0.04f; }
		else if (wx == WX_HAIL) { kind = 2; tint = RGBA8(214, 230, 255); sc = 0.026f; }
		else if (wx == WX_ASH || theme == TH_VOLCANO) { kind = 0; tint = RGBA8(68, 60, 56); sc = 0.034f; }
		else if (wx == WX_SAND || theme == TH_DESERT || theme == TH_CANYON) { kind = 0; tint = RGBA8(198, 164, 98); sc = 0.028f; }
		else if (wx == WX_PETAL || theme == TH_MARCHEN || theme == TH_HEAVEN) { kind = 1; tint = RGBA8(255, 168, 188); sc = 0.05f; }
		else if (theme == TH_FOREST || theme == TH_SWAMP) { kind = 1; tint = RGBA8(86, 128, 46); sc = 0.046f; }
		else if (wx == WX_STORM || wx == WX_RAIN) { kind = 1; tint = RGBA8(112, 96, 72); sc = 0.04f; }
		DebrisBit& d = m_debris[slot];
		memset(&d, 0, sizeof(d));
		d.on = 1;
		d.wind = 1;
		d.kind = kind;
		d.x = x; d.y = y; d.z = z;
		float jig = m_rng.F(0.82f, 1.08f);
		d.vx = c.windX * jig;
		d.vz = c.windZ * jig;
		d.vy = c.lift * 0.3f + m_rng.F(-0.25f, 0.7f);
		d.rx = m_rng.F(0.f, 6.283f);
		d.ry = m_rng.F(0.f, 6.283f);
		d.rz = m_rng.F(0.f, 6.283f);
		float spin = 2.5f + c.speed * 0.35f;
		d.srx = m_rng.F(-spin, spin);
		d.sry = m_rng.F(-spin, spin);
		d.srz = m_rng.F(-spin, spin);
		d.sc = sc * m_rng.F(0.7f, 1.25f);
		d.life = d.maxLife = m_rng.F(2.4f, 4.2f);
		d.tint = tint;
	}
	if (m_aeolAcc > 3.f) m_aeolAcc = 3.f;
}

// 気候の平均風に、地形の渦だけ足す。木・服と同じ向きへ流す。
static void WindField(float time, float x, float z, float& ox, float& oz, float& lift, int theme)
{
	const TacClimate& c = TacClimateRead();
	float s = sinf(x * 0.41f + time * 0.55f) * cosf(z * 0.33f - time * 0.37f);
	float cr = cosf(x * 0.27f - time * 0.48f) * sinf(z * 0.36f + time * 0.29f);
	float eddy = 0.55f + c.gust * 0.9f;
	ox = c.windX - cr * eddy;
	oz = c.windZ + s * eddy;
	lift = c.lift + s * 0.28f;
	if (theme == TH_VOLCANO) lift += 1.15f;
	else if (theme == TH_SEABED) lift -= 0.35f;
	else if (theme == TH_SWAMP) lift += 0.25f;
	else if (theme == TH_ORBIT) { ox *= 0.45f; oz *= 0.45f; lift = sinf(time * 0.4f + x) * 0.22f; }
	else if (theme == TH_FALLS) lift += 0.55f;
	else if (theme == TH_HEAVEN) lift += 0.85f;
	else if (theme == TH_MARCHEN) lift += 0.2f;
}

void Game::UpdateParticles(float dt)
{
	static float sVX = 1e9f, sVZ = 1e9f;
	if (m_r.SceneryPuffCount() > 0 && m_parts.size() < 2800) {
		m_sceneAcc += dt;
		float step = (QualityNow() == 4) ? 0.3f : 0.12f;
		int ticks = 0;
		int puffTh = 0;
		if (m_screen == SC_BATTLE) puffTh = Clampi(m_b.map.theme, 0, TH_COUNT - 1);
		else puffTh = Clampi(m_showMap.theme, 0, TH_COUNT - 1);
		while (m_sceneAcc >= step && ticks < 3) {
			m_sceneAcc -= step;
			ticks++;
			int pn = m_r.SceneryPuffCount();
			const BOOL pvCleanPuff = (m_screen == SC_CREATE || (m_screen == SC_BASE && m_codex == 4)) && m_showBuilt;
			const V3 pvSpot = pvCleanPuff ? PickScenicStageSpot(m_showMap) : v3(0, 0, 0);
			for (int i = 0; i < pn; i++) {
				Renderer::SceneryPuff s = m_r.SceneryPuffAt(i);
				if (pvCleanPuff) {
					float dx = s.x - pvSpot.x, dz = s.z - pvSpot.z;
					if (dx * dx + dz * dz < 36.f) continue;
				}
				V3 p = v3(s.x, s.y, s.z);
				float pwx = 0.f, pwz = 0.f, plift = 0.f;
				WindField(m_time, s.x, s.z, pwx, pwz, plift, puffTh);
				if (s.kind == 0) {
					Burst(p, 4, 3.4f, 0.14f, 1.35f, 1.f, 0.32f, 0.05f, 2, 1, 7.5f, 0.08f, 2.1f, 0.03f);
					Burst(p, 2, 2.2f, 0.1f, 1.1f, 0.45f, 0.28f, 0.22f, 3, 1, 9.f, 0, 1.6f, 0.04f);
					Burst(p + v3(0, 0.2f, 0), 1, 0.7f, 0.55f, 2.4f, 0.28f, 0.26f, 0.24f, 0, 1, -0.35f, 0.02f, 2.6f, 0.95f);
				} else if (s.kind == 1) {
					Burst(p, 2, 0.4f, 0.7f, 1.8f, 0.9f, 0.96f, 1.f, 0, 1, -0.1f, 0, 1.2f, 1.0f);
					int drops = (QualityNow() == 4) ? 2 : 3;
					for (int k = 0; k < drops && (int)m_parts.size() < 3600; k++) {
						Particle q = {};
						q.p = p + v3(m_rng.F(-0.35f, 0.35f), m_rng.F(-1.8f, 1.6f), m_rng.F(-0.35f, 0.35f));
						q.v = v3(pwx * 0.22f + m_rng.F(-0.25f, 0.25f), m_rng.F(-4.8f, -1.6f), pwz * 0.22f + m_rng.F(-0.25f, 0.25f));
						q.life = q.max = m_rng.F(0.7f, 1.4f);
						q.size = m_rng.F(0.035f, 0.07f); q.size1 = q.size * 0.22f;
						q.r = 0.9f; q.g = 0.96f; q.b = 1.f; q.a = 1;
						q.shape = 1; q.add = 1; q.grav = 11.f; q.drag = 0.28f; q.stretch = 0.055f;
						q.wxHit = 8; q.nHit = 9;
						m_parts.push_back(q);
					}
				} else if (s.kind == 16) {
					Burst(p, 4, 1.6f, 0.06f, 0.55f, 0.92f, 0.97f, 1.f, 1, 1, 14.f, 0.03f, 2.4f, 0.02f);
					Burst(p, 2, 0.7f, 0.45f, 1.1f, 0.88f, 0.94f, 1.f, 0, 0, -0.08f, 0, 1.8f, 0.7f);
					int drops = (QualityNow() == 4) ? 3 : 4;
					for (int k = 0; k < drops && (int)m_parts.size() < 3600; k++) {
						float ang = m_rng.F(0.f, 6.2831853f);
						float sp = m_rng.F(1.1f, 3.2f);
						Particle q = {};
						q.p = p + v3(m_rng.F(-0.15f, 0.15f), m_rng.F(0.02f, 0.12f), m_rng.F(-0.15f, 0.15f));
						q.v = v3(cosf(ang) * sp + pwx * 0.35f, m_rng.F(1.4f, 3.6f) + plift * 0.25f, sinf(ang) * sp + pwz * 0.35f);
						q.life = q.max = m_rng.F(0.35f, 0.75f);
						q.size = m_rng.F(0.03f, 0.055f); q.size1 = q.size * 0.2f;
						q.r = 0.92f; q.g = 0.97f; q.b = 1.f; q.a = 1;
						q.shape = 0; q.add = 1; q.grav = 16.f; q.drag = 0.4f; q.stretch = 0.03f;
						q.wxHit = 8; q.nHit = 16;
						m_parts.push_back(q);
					}
				} else if (s.kind == 2) {
					for (int k = 0; k < 2 && (int)m_parts.size() < 3600; k++) {
						Particle q = {};
						q.p = p + v3(m_rng.F(-0.08f, 0.08f), m_rng.F(0.02f, 0.18f), m_rng.F(-0.08f, 0.08f));
						q.v = v3(pwx * 0.12f + m_rng.F(-0.08f, 0.08f), m_rng.F(0.18f, 0.45f) + plift * 0.08f, pwz * 0.12f + m_rng.F(-0.08f, 0.08f));
						q.life = q.max = m_rng.F(2.0f, 3.2f);
						q.size = 0.022f; q.size1 = 0.01f;
						q.r = 0.72f; q.g = 0.94f; q.b = 1.f; q.a = 1;
						q.shape = 1; q.add = 1; q.grav = -1.4f; q.drag = 0.7f;
						q.wxHit = 8; q.nHit = 8;
						m_parts.push_back(q);
					}
				} else if (s.kind == 3) {
					Burst(p, 1, 0.22f, 0.55f, 2.6f, 0.62f, 0.82f, 0.48f, 0, 1, -0.15f, 0, 1.2f, 0.9f);
					Burst(p, 1, 0.8f, 0.06f, 1.8f, 0.85f, 1.f, 0.45f, 1, 1, -0.4f, 0, 2.f, 0.02f);
				} else if (s.kind == 4) {
					Burst(p + v3(0, 0.55f, 0), 1, 0.32f, 0.1f, 3.6f, 0.96f, 0.9f, 0.62f, 0, 0, 0.12f, 0, 0.55f, 0.14f);
				} else if (s.kind == 5) {
					Burst(p, 2, 0.9f, 0.42f, 2.4f, 0.72f, 0.58f, 0.38f, 0, 1, -0.25f, 0, 2.8f, 0.7f);
				} else if (s.kind == 6) {
					Burst(p + v3(0, 0.6f, 0), 2, 0.55f, 0.05f, 2.6f, 0.75f, 1.f, 0.45f, 1, 1, -0.2f, 0, 1.6f, 0.02f);
				} else if (s.kind == 7) {
					for (int k = 0; k < 3 && (int)m_parts.size() < 3600; k++) {
						Particle q = {};
						q.p = p + v3(m_rng.F(-1.2f, 1.2f), m_rng.F(6.f, 9.f), m_rng.F(-1.2f, 1.2f));
						q.v = v3(pwx * 0.18f + m_rng.F(-0.3f, 0.3f), m_rng.F(-1.6f, -0.7f), pwz * 0.18f + m_rng.F(-0.2f, 0.2f));
						q.life = q.max = m_rng.F(2.2f, 3.4f);
						q.size = 0.022f; q.size1 = 0.012f;
						q.r = 0.92f; q.g = 0.96f; q.b = 1.f; q.a = 1;
						q.shape = 2; q.add = 1; q.grav = 0.4f; q.drag = 0.3f;
						q.wxHit = 8; q.nHit = 3;
						m_parts.push_back(q);
					}
				} else if (s.kind == 8) {
					Burst(p, 3, 2.8f, 0.035f, 1.3f, 0.86f, 0.72f, 0.42f, 3, 1, 2.4f, 0.1f, 0.25f, 0.02f);
				} else if (s.kind == 9) {
					Burst(p, 1, 0.4f, 0.08f, 2.4f, 0.65f, 0.82f, 1.f, 1, 1, -0.7f, 0, 2.2f, 0.03f);
				} else if (s.kind == 10) {
					for (int k = 0; k < 3 && (int)m_parts.size() < 3600; k++) {
						Particle q = {};
						q.p = p + v3(m_rng.F(-0.35f, 0.35f), m_rng.F(0.05f, 0.55f), m_rng.F(-0.35f, 0.35f));
						q.v = v3(pwx * 0.35f + m_rng.F(-0.12f, 0.12f), m_rng.F(-0.04f, 0.08f) + plift * 0.05f, pwz * 0.35f + m_rng.F(-0.12f, 0.12f));
						q.life = q.max = m_rng.F(2.8f, 4.2f);
						q.size = 0.022f; q.size1 = 0.01f;
						q.r = 0.9f; q.g = 0.94f; q.b = 1.f; q.a = 1;
						q.shape = 1; q.add = 1; q.grav = 0; q.drag = 0.22f;
						q.wxHit = 8; q.nHit = 10;
						m_parts.push_back(q);
					}
				} else if (s.kind == 11) {
					for (int k = 0; k < 2 && (int)m_parts.size() < 3600; k++) {
						Particle q = {};
						q.p = p + v3(m_rng.F(-0.12f, 0.12f), m_rng.F(0.05f, 0.28f), m_rng.F(-0.12f, 0.12f));
						q.v = v3(pwx * 0.2f + m_rng.F(-0.08f, 0.08f), m_rng.F(0.12f, 0.32f), pwz * 0.2f);
						q.life = q.max = m_rng.F(1.8f, 2.6f);
						q.size = 0.02f; q.size1 = 0.01f;
						q.r = 0.7f; q.g = 0.88f; q.b = 1.f; q.a = 1;
						q.shape = 1; q.add = 1; q.grav = -0.4f; q.drag = 0.7f;
						q.wxHit = 8; q.nHit = 11;
						m_parts.push_back(q);
					}
				} else if (s.kind == 12) {
					for (int k = 0; k < 2 && (int)m_parts.size() < 3600; k++) {
						Particle q = {};
						q.p = p + v3(m_rng.F(-0.15f, 0.15f), m_rng.F(0.1f, 0.55f), m_rng.F(-0.15f, 0.15f));
						q.v = v3(pwx * 0.28f + m_rng.F(-0.08f, 0.08f), m_rng.F(0.04f, 0.16f), pwz * 0.28f);
						q.life = q.max = m_rng.F(2.4f, 3.4f);
						q.size = 0.022f; q.size1 = 0.01f;
						q.r = (k & 1) ? 1.f : 0.82f; q.g = (k & 1) ? 0.78f : 0.55f; q.b = (k & 1) ? 0.4f : 1.f; q.a = 1;
						q.shape = 0; q.add = 1; q.grav = -0.08f; q.drag = 0.9f;
						q.wxHit = 8; q.nHit = 12;
						m_parts.push_back(q);
					}
				} else if (s.kind == 13) {
					Burst(p + v3(0, 0.4f, 0), 1, 0.22f, 0.035f, 2.8f, 1.f, 0.82f, 0.42f, 1, 1, -0.08f, 0, 0.6f, 0.85f);
				} else if (s.kind == 14) {
					Burst(p, 3, 1.4f, 0.05f, 1.6f, 0.85f, 0.94f, 1.f, 1, 1, 2.8f, 0.02f, 2.2f, 0.03f);
				}
			}
		}
	}
	{
		float wwx = 0.f, wwz = 0.f, wlift = 0.f;
		int airTh = 0;
		if (m_screen == SC_BATTLE) airTh = Clampi(m_b.map.theme, 0, TH_COUNT - 1);
		else airTh = Clampi(m_showMap.theme, 0, TH_COUNT - 1);
		V3 airFocus = (m_screen == SC_CREATE && m_showBuilt) ? PickScenicStageSpot(m_showMap) : m_camTarget;
		WindField(m_time, airFocus.x, airFocus.z, wwx, wwz, wlift, airTh);
		if (sVX > 1e8f) { sVX = airFocus.x + 5.f; sVZ = airFocus.z; }
		sVX += wwx * dt * 0.18f;
		sVZ += wwz * dt * 0.18f;
		float vdx = sVX - airFocus.x, vdz = sVZ - airFocus.z;
		float vd = sqrtf(vdx * vdx + vdz * vdz);
		if (vd > 16.f) { sVX = airFocus.x + vdx / vd * 7.f; sVZ = airFocus.z + vdz / vd * 7.f; }
		BOOL mapView = m_screen == SC_BATTLE
			|| ((m_screen == SC_BASE || m_screen == SC_RESULT || m_screen == SC_PARTY || m_screen == SC_EVOLVE || m_screen == SC_CREATE) && m_showBuilt);
		if (mapView && m_parts.size() < 3400) {
			static float airAcc = 0.f;
			const Map& map = (m_screen == SC_BATTLE) ? m_b.map : m_showMap;
			int theme = Clampi(map.theme, 0, TH_COUNT - 1);
			int q = QualityNow();
			float step = (q == 4) ? 0.22f : ((q <= 0) ? 0.12f : 0.10f);
			int ambCap = (q == 4) ? 40 : ((q <= 0) ? 80 : 100);
			int amb = 0;
			for (int i = 0; i < m_parts.size(); i++) if (m_parts[i].wxHit == 8) amb++;
			airAcc += dt;
			int ticks = 0;
			while (airAcc >= step && ticks < 2 && amb < ambCap && m_parts.size() < 3400) {
				airAcc -= step;
				ticks++;
				auto born = [&](int mode, V3 p, V3 v, float life, float sz, float r, float g, float b, int shape, float grav, float drag) {
					if ((int)m_parts.size() >= 3600 || amb >= ambCap) return;
					Particle q = {};
					q.p = p; q.v = v; q.life = q.max = life;
					q.size = sz; q.size1 = sz * 0.35f;
					q.r = r; q.g = g; q.b = b; q.a = 1;
					q.shape = shape; q.add = 1; q.grav = grav; q.drag = drag;
					q.wxHit = 8; q.nHit = mode;
					q.add = (mode == 15) ? 0 : 1;
					m_parts.push_back(q);
					amb++;
				};
				V3 camF = airFocus - m_eye;
				float camFl = Len(camF);
				camF = camFl > 0.2f ? camF * (1.f / camFl) : v3(0, 0, 1);
				auto onLand = [&](float rad, float y0, float y1, V3& out) -> BOOL {
					const float minR = (m_screen == SC_CREATE || (m_screen == SC_BASE && m_codex == 4)) ? 6.0f : 3.2f;
					const float maxR = max(rad, minR + 2.5f);
					for (int t = 0; t < 6; t++) {
						float ang = m_rng.F(0.f, 6.2831853f);
						float rr = m_rng.F(minR, maxR);
						float x = airFocus.x + cosf(ang) * rr;
						float z = airFocus.z + sinf(ang) * rr;
						int ix = (int)floorf(x), iz = (int)floorf(z);
						if (!Map::In(ix, iz)) continue;
						const Cell& c = map.At(ix, iz);
						if (c.t == T_VOID || c.t == T_CHASM) continue;
						V3 cand = v3(x, map.TopY(ix, iz) + m_rng.F(y0, y1), z);
						V3 to = cand - m_eye;
						float along = to.x * camF.x + to.y * camF.y + to.z * camF.z;
						float d2 = to.x * to.x + to.y * to.y + to.z * to.z;
						if (d2 < 9.f && along > 0.2f) continue;
						out = cand;
						return TRUE;
					}
					return FALSE;
				};
				V3 at;
				float wx = 0.f, wz = 0.f, lift = 0.f;
				WindField(m_time, m_camTarget.x, m_camTarget.z, wx, wz, lift, theme);
				int sheet = 0;
				if (theme == TH_FOREST) sheet = 2;
				else if (theme == TH_SNOW) sheet = 3;
				else if (theme == TH_DESERT || theme == TH_CANYON) sheet = 4;
				else if (theme == TH_VOLCANO) sheet = 5;
				else if (theme == TH_SWAMP || theme == TH_SEABED) sheet = 6;
				else if (theme == TH_ORBIT) sheet = 10;
				else if (theme == TH_LANTERN) sheet = 13;
				else if (theme == TH_MIRROR) sheet = 10;
				else if (theme == TH_HEAVEN) sheet = 3;
				else if (theme == TH_MARCHEN) sheet = 2;
				else if (theme == TH_FALLS) sheet = 7;
				int nSpawn = (q == 4) ? 1 : 2;
				for (int n = 0; n < nSpawn; n++) {
					if (theme == TH_PLAINS) {
						if ((n & 1) == 0) {
							if (!onLand(16.f, 1.6f, 4.2f, at)) continue;
							born(15, at, v3(wx * 0.28f, m_rng.F(0.08f, 0.28f), wz * 0.28f), 4.6f, 0.09f, 0.96f, 0.9f, 0.58f, 0, 0.12f, 0.55f);
						} else {
							if (!onLand(16.f, 0.08f, 0.32f, at)) continue;
							born(4, at, v3(wx * 0.22f, 0.04f, wz * 0.22f), 2.2f, 0.028f, 0.72f, 0.64f, 0.38f, 3, 4.2f, 0.45f);
						}
					} else if (theme == TH_CANYON || theme == TH_DESERT) {
						if (!onLand(16.f, 0.08f, 0.35f, at)) continue;
						if ((n & 1) == 0) {
							float rr = m_rng.F(0.4f, 2.4f);
							float a = m_rng.F(0.f, 6.2831853f);
							V3 q = v3(sVX + cosf(a) * rr, 0.f, sVZ + sinf(a) * rr);
							int ix = (int)floorf(q.x), iz = (int)floorf(q.z);
							float gy = Map::In(ix, iz) ? map.TopY(ix, iz) : at.y;
							q.y = gy + m_rng.F(0.25f, 3.2f);
							born(1, q, v3(-sinf(a) * 1.4f, 0.4f, cosf(a) * 1.4f), 2.6f, 0.05f, 0.82f, 0.62f, 0.38f, 0, 0.25f, 0.6f);
						} else born(4, at, v3(wx * 0.5f, 0.15f, wz * 0.5f), 1.8f, 0.028f, 0.95f, 0.78f, 0.42f, 3, 6.f, 0.35f);
					} else if (theme == TH_FOREST) {
						if (!onLand(16.f, 0.2f, 0.8f, at)) continue;
						at.y += m_rng.F(2.8f, 6.5f);
						born(2, at, v3(wx * 0.15f, m_rng.F(-0.4f, 0.1f), wz * 0.15f), 3.4f, 0.055f, 0.45f, 0.75f, 0.28f, 2, 1.15f, 1.1f);
					} else if (theme == TH_SNOW) {
						if (!onLand(16.f, 0.2f, 0.8f, at)) continue;
						at.y += m_rng.F(4.2f, 8.5f);
						born(3, at, v3(wx * 0.12f, m_rng.F(-0.6f, -0.2f), wz * 0.12f), 3.6f, 0.022f, 0.96f, 0.98f, 1.f, 2, 0.55f, 1.6f);
					} else if (theme == TH_VOLCANO) {
						if (!onLand(16.f, 0.12f, 0.4f, at)) continue;
						born(5, at, v3(m_rng.F(-0.3f, 0.3f), m_rng.F(1.2f, 2.6f), m_rng.F(-0.3f, 0.3f)), 2.2f, 0.022f, 1.f, m_rng.F(0.25f, 0.5f), 0.05f, 5, -1.5f, 0.45f);
					} else if (theme == TH_SWAMP) {
						if (!onLand(16.f, 0.04f, 0.18f, at)) continue;
						born(6, at, v3(m_rng.F(-0.15f, 0.15f), 0.35f, m_rng.F(-0.1f, 0.1f)), 2.4f, 0.038f, 0.7f, 0.95f, 0.55f, 1, -0.9f, 0.5f);
					} else if (theme == TH_RUINS) {
						if (!onLand(16.f, 1.0f, 3.4f, at)) continue;
						born(0, at, v3(wx * 0.1f, 0.15f, wz * 0.1f), 3.2f, 0.032f, 0.7f, 0.75f, 0.85f, 1, 0.2f, 1.2f);
					} else if (theme == TH_SEABED) {
						if (!onLand(16.f, 0.25f, 2.2f, at)) continue;
						born((n & 1) ? 8 : 6, at, v3(m_rng.F(-0.1f, 0.15f), 0.25f, m_rng.F(-0.1f, 0.1f)), 3.4f, 0.022f, 0.55f, 0.82f, 1.f, 1, (n & 1) ? 0.15f : -0.7f, 0.7f);
					} else if (theme == TH_FALLS) {
						if ((n & 1) == 0) {
							if (!onLand(16.f, 0.08f, 0.28f, at)) continue;
							born(7, at, v3(wx * 0.22f, 0.12f, wz * 0.22f), 2.6f, 0.11f, 0.9f, 0.96f, 1.f, 0, 0.04f, 0.7f);
							if (n == 0 && onLand(14.f, 1.4f, 4.2f, at))
								born(7, at, v3(wx * 0.06f, m_rng.F(0.04f, 0.18f), wz * 0.06f), 3.6f, 0.16f, 0.92f, 0.98f, 1.f, 0, -0.12f, 0.88f);
						} else {
							if (!onLand(16.f, 2.4f, 6.5f, at)) continue;
							born(9, at, v3(wx * 0.18f, m_rng.F(-1.6f, -0.5f), wz * 0.18f), 2.1f, 0.055f, 0.92f, 0.97f, 1.f, 1, 4.6f, 0.32f);
						}
					} else if (theme == TH_ORBIT) {
						if (!onLand(16.f, 0.4f, 1.8f, at)) continue;
						born(10, at, v3(m_rng.F(-0.4f, 0.5f), m_rng.F(-0.1f, 0.15f), m_rng.F(-0.3f, 0.3f)), 4.6f, 0.024f, 0.95f, 0.94f, 1.f, 1, 0.f, 0.22f);
					} else if (theme == TH_STATION) {
						if (!onLand(16.f, 0.5f, 2.2f, at)) continue;
						born(11, at, v3(m_rng.F(-0.1f, 0.2f), 0.4f, m_rng.F(-0.1f, 0.1f)), 2.2f, 0.022f, 0.75f, 0.9f, 1.f, 1, -0.55f, 0.6f);
					} else if (theme == TH_CITADEL) {
						if (!onLand(16.f, 0.6f, 1.8f, at)) continue;
						if ((n & 1) == 0)
							born(12, at, v3(wx * 0.35f, 0.08f, wz * 0.35f), 3.2f, 0.026f, 0.82f, 0.55f, 1.f, 0, 0.12f, 0.45f);
						else
							born(13, at, v3(m_rng.F(-0.15f, 0.15f), 0.22f, m_rng.F(-0.12f, 0.12f)), 2.8f, 0.024f, 1.f, 0.78f, 0.38f, 1, -0.1f, 0.7f);
					} else if (theme == TH_LANTERN) {
						if (!onLand(16.f, 0.9f, 2.6f, at)) continue;
						born(13, at, v3(m_rng.F(-0.2f, 0.2f), 0.25f, m_rng.F(-0.15f, 0.15f)), 2.8f, 0.035f, 1.f, 0.82f, 0.45f, 1, -0.15f, 0.8f);
					} else if (theme == TH_MIRROR) {
						if (!onLand(16.f, 0.6f, 2.2f, at)) continue;
						born(10, at, v3(m_rng.F(-0.15f, 0.15f), 0.35f, m_rng.F(-0.12f, 0.12f)), 2.4f, 0.02f, 0.82f, 0.9f, 1.f, 1, 0.05f, 0.35f);
					} else if (theme == TH_HEAVEN) {
						if (!onLand(16.f, 2.6f, 7.2f, at)) continue;
						born(3, at, v3(wx * 0.12f, m_rng.F(0.08f, 0.28f), wz * 0.12f), 3.2f, 0.026f, 0.78f, 0.64f, 0.38f, 0, -0.08f, 0.4f);
					} else if (theme == TH_MARCHEN) {
						if (!onLand(16.f, 1.6f, 4.2f, at)) continue;
						born(2, at, v3(wx * 0.12f, m_rng.F(-0.08f, 0.12f), wz * 0.12f), 2.8f, 0.03f, 0.68f, 0.34f, 0.5f, 0, 0.22f, 0.55f);
					} else {
						if (!onLand(16.f, 1.8f, 4.f, at)) continue;
						born(0, at, v3(wx * 0.2f, 0.2f, wz * 0.2f), 2.4f, 0.038f, 0.9f, 0.92f, 1.f, 1, 0.3f, 0.8f);
					}
				}
				float burst = TacBurst(m_time);
				static int gustLatched = 0;
				if (burst > 0.55f && !gustLatched) {
					gustLatched = 1;
					int sheetN = (q == 4) ? 6 : 16;
					for (int i = 0; i < sheetN; i++) {
						V3 p;
						if (theme == TH_PLAINS) {
							if (!onLand(18.f, 1.2f, 3.4f, p)) continue;
							born(15, p, v3(wx * 0.38f, 0.18f + burst * 0.22f, wz * 0.38f), 3.8f, 0.12f, 0.96f, 0.9f, 0.58f, 0, 0.1f, 0.5f);
						} else {
							if (!onLand(18.f, 0.08f, 0.9f, p)) continue;
							born(sheet, p, v3(wx * 0.25f, 0.3f + burst, wz * 0.25f), 2.2f, sheet == 4 ? 0.028f : 0.045f, 0.9f, 0.88f, 0.7f, sheet == 2 ? 2 : 1, sheet == 4 ? 5.f : 0.6f, 0.7f);
						}
					}
				} else if (burst < 0.18f) gustLatched = 0;
				{
					int cx = (int)floorf(airFocus.x), cz = (int)floorf(airFocus.z);
					int extra = 0;
					for (int dz = -8; dz <= 8 && extra < 6; dz += 4) for (int dx = -8; dx <= 8 && extra < 6; dx += 4) {
						int x = cx + dx, z = cz + dz;
						if (!Map::In(x, z)) continue;
						int t = map.At(x, z).t;
						float y = map.StandY(x, z);
						V3 ep = v3(x + m_rng.F(0.2f, 0.8f), y + 0.16f, z + m_rng.F(0.2f, 0.8f));
						V3 to = ep - m_eye;
						float along = to.x * camF.x + to.y * camF.y + to.z * camF.z;
						if (along > 0.2f && (to.x * to.x + to.y * to.y + to.z * to.z) < 9.f) continue;
						BOOL abyss = FALSE;
						static const int edx[4] = { 1, -1, 0, 0 }, edz[4] = { 0, 0, 1, -1 };
						for (int k = 0; k < 4; k++) {
							int nx = x + edx[k], nz = z + edz[k];
							if (!Map::In(nx, nz) || map.At(nx, nz).t == T_VOID || map.At(nx, nz).t == T_CHASM) abyss = TRUE;
						}
						if (t == T_WATER && theme != TH_SEABED && (abyss || theme == TH_FALLS || theme == TH_SWAMP)) {
							born(theme == TH_FALLS || abyss ? 9 : 6, ep + v3(0, abyss ? m_rng.F(1.2f, 4.5f) : 0, 0), v3(wx * (abyss ? 0.22f : 0.05f), abyss || theme == TH_FALLS ? m_rng.F(-1.8f, -0.4f) : 0.4f, wz * (abyss ? 0.22f : 0.05f)), 1.8f, abyss ? 0.07f : 0.04f, 0.88f, 0.95f, 1.f, 1, abyss || theme == TH_FALLS ? 4.2f : -0.8f, 0.35f);
							extra++;
						} else if (t == T_LAVA && (abyss || theme == TH_VOLCANO)) {
							born(5, ep + v3(0, abyss ? 0.2f : 0.08f, 0), v3(m_rng.F(-0.12f, 0.12f), abyss ? m_rng.F(-0.55f, -0.12f) : m_rng.F(1.4f, 2.8f), m_rng.F(-0.12f, 0.12f)), 2.4f, abyss ? 0.06f : 0.038f, 1.f, abyss ? 0.45f : 0.35f, 0.05f, 5, abyss ? 1.1f : -1.6f, 0.35f);
							extra++;
						} else if (theme == TH_MIRROR && (t == T_RUINS || t == T_PLAIN || t == T_ROAD)) {
							ep.y += m_rng.F(0.4f, 1.4f);
							born(10, ep, v3(m_rng.F(-0.1f, 0.1f), 0.25f, m_rng.F(-0.1f, 0.1f)), 2.2f, 0.018f, 0.85f, 0.92f, 1.f, 1, 0.04f, 0.4f);
							extra++;
						} else if (theme == TH_HEAVEN && (t == T_PLAIN || t == T_SNOW || t == T_ROAD)) {
							ep.y += m_rng.F(1.4f, 3.6f);
							born(3, ep, v3(wx * 0.12f, m_rng.F(0.1f, 0.4f), wz * 0.12f), 3.4f, 0.035f, 1.f, 0.95f, 0.78f, 1, -0.15f, 0.65f);
							extra++;
						} else if (theme == TH_MARCHEN && (t == T_FOREST || t == T_PLAIN || t == T_ROAD)) {
							ep.y += m_rng.F(0.6f, 2.2f);
							born(2, ep, v3(wx * 0.1f, m_rng.F(-0.1f, 0.15f), wz * 0.1f), 2.8f, 0.04f, 1.f, 0.7f, 0.82f, 2, 0.35f, 0.85f);
							extra++;
						} else if (theme == TH_LANTERN && (t == T_ROAD || t == T_RUINS || t == T_PLAIN)) {
							ep.y += m_rng.F(0.8f, 1.8f);
							born(13, ep, v3(m_rng.F(-0.15f, 0.15f), 0.2f, m_rng.F(-0.15f, 0.15f)), 2.6f, 0.032f, 1.f, 0.8f, 0.4f, 1, -0.12f, 0.75f);
							extra++;
						} else if (theme == TH_FOREST && t == T_FOREST) {
							ep.y += m_rng.F(3.f, 6.f);
							born(2, ep, v3(wx * 0.1f, m_rng.F(-0.3f, 0.05f), wz * 0.1f), 3.f, 0.05f, 0.5f, 0.78f, 0.32f, 2, 1.1f, 1.f);
							extra++;
						} else if (theme == TH_CITADEL && (t == T_RUINS || t == T_ROAD || t == T_PLAIN)) {
							ep.y += m_rng.F(0.6f, 1.6f);
							born(12, ep, v3(wx * 0.2f, 0.12f, wz * 0.2f), 3.f, 0.024f, 0.85f, 0.58f, 1.f, 0, 0.1f, 0.5f);
							extra++;
						}
					}
				}
			}
		}
	}
	if (m_screen == SC_BATTLE) {
		int wx = TacWx(m_b.weather);
		float rate = 0.f;
		if (wx == WX_RAIN) rate = 32.f;
		else if (wx == WX_STORM) rate = 58.f;
		else if (wx == WX_SNOW) rate = 22.f;
		else if (wx == WX_ASH) rate = 18.f;
		else if (wx == WX_HAIL) rate = 20.f;
		else if (wx == WX_SAND) rate = 20.f;
		else if (wx == WX_PETAL) rate = 12.f;
		else if (wx == WX_FOG) rate = 10.f;
		else if (wx == WX_HEAT) rate = 10.f;
		if (QualityNow() <= 0) rate *= 0.45f;
		else if (QualityNow() == 4) rate *= 0.3f;
		BOOL gpuWx = m_r.WxGpuReady();
		if (gpuWx) rate = 0.f;
		// 雨は一定ではない。ゆっくりした強弱と突風で土砂降りと小降りを行き来させる。
		float wetGust = 0.f;
		if (wx == WX_RAIN || wx == WX_STORM) {
			wetGust = TacBurst(m_time);
			float swell = 0.9f + 0.12f * sinf(m_time * 0.11f) + 0.06f * sinf(m_time * 0.037f + 1.7f);
			float f = swell + wetGust * (wx == WX_STORM ? 0.22f : 0.08f);
			if (f < 0.82f) f = 0.82f;
			else if (f > (wx == WX_STORM ? 1.28f : 1.08f)) f = (wx == WX_STORM ? 1.28f : 1.08f);
			rate *= f;
		}
		m_wxAcc += dt * rate;
		V3 eye = m_eye;
		V3 fwd = m_camTarget - eye;
		float fl = Len(fwd);
		fwd = fl > 0.2f ? fwd * (1.f / fl) : v3(0, 0, 1);
		V3 side = Cross(v3(0, 1, 0), fwd);
		if (Len(side) < 0.2f) side = v3(1, 0, 0);
		else side = Norm(side);
		const TacClimate& clim = TacClimateRead();
		V3 wind = v3(clim.windX, 0.f, clim.windZ);
		float jig = 1.f + clim.gust * 0.16f;
		int guard = 0;
		while (m_wxAcc >= 1.f && guard < 8 && m_parts.size() < 3000) {
			m_wxAcc -= 1.f;
			guard++;
			float along = m_rng.F(3.4f, 16.f);
			float lat = m_rng.F(-9.f, 9.f);
			float up = m_rng.F(-1.5f, 6.5f);
			V3 p = eye + fwd * along + side * lat + v3(0, up, 0);
			int ix = (int)floorf(p.x), iz = (int)floorf(p.z);
			float gy = 0.f;
			if (Map::In(ix, iz)) gy = m_b.map.StandY(ix, iz);
			if (p.y < gy + 1.4f) p.y = gy + m_rng.F(3.f, 8.5f);
			Particle q = {};
			q.p = p; q.a = 1; q.add = 1; q.nHit = 0;
			if (wx == WX_RAIN || wx == WX_STORM) {
				float sp = (wx == WX_STORM) ? m_rng.F(14.f, 20.f) : m_rng.F(10.f, 15.f);
				float couple = ((wx == WX_STORM) ? 0.86f : 0.72f) * jig;
				q.v = v3(wind.x * couple + m_rng.F(-0.4f, 0.4f), -sp, wind.z * couple + m_rng.F(-0.4f, 0.4f));
				q.life = q.max = 1.6f;
				q.size = 0.055f; q.size1 = 0.04f;
				q.r = 0.72f; q.g = 0.84f; q.b = 1.f;
				q.shape = 0; q.grav = 16.f; q.drag = 0.15f; q.stretch = 0.055f;
				q.wxHit = (wx == WX_STORM) ? 2 : 1;
			} else if (wx == WX_SNOW) {
				q.v = v3(wind.x * 0.50f * jig + m_rng.F(-0.3f, 0.3f), m_rng.F(-1.8f, -0.8f) + clim.lift * 0.12f, wind.z * 0.50f * jig + m_rng.F(-0.3f, 0.3f));
				q.life = q.max = 4.f;
				q.size = 0.07f; q.size1 = 0.05f;
				q.r = 0.96f; q.g = 0.98f; q.b = 1.f;
				q.shape = 2; q.grav = 0.8f; q.drag = 0.35f; q.stretch = 0;
				q.wxHit = 3;
			} else if (wx == WX_ASH) {
				q.v = v3(wind.x * 0.55f * jig + m_rng.F(-0.25f, 0.25f), m_rng.F(-2.6f, -1.2f) + clim.lift * 0.2f, wind.z * 0.55f * jig + m_rng.F(-0.25f, 0.25f));
				q.life = q.max = 3.2f;
				q.size = 0.05f; q.size1 = 0.03f;
				q.r = 0.85f; q.g = 0.4f; q.b = 0.18f;
				q.shape = 0; q.grav = 1.6f; q.drag = 0.25f; q.stretch = 0.02f;
				q.wxHit = 4;
			} else if (wx == WX_HAIL) {
				q.v = v3(wind.x * 0.22f * jig + m_rng.F(-0.2f, 0.2f), m_rng.F(-18.f, -13.f), wind.z * 0.22f * jig + m_rng.F(-0.2f, 0.2f));
				q.life = q.max = 1.4f;
				q.size = 0.06f; q.size1 = 0.05f;
				q.r = 0.9f; q.g = 0.95f; q.b = 1.f;
				q.shape = 7; q.grav = 22.f; q.drag = 0.05f; q.stretch = 0.02f;
				q.wxHit = 5;
			} else if (wx == WX_SAND) {
				q.v = v3(wind.x * 0.92f * jig, m_rng.F(-2.2f, -0.6f) + clim.lift * 0.1f, wind.z * 0.92f * jig);
				q.life = q.max = 1.8f;
				q.size = 0.04f; q.size1 = 0.025f;
				q.r = 0.92f; q.g = 0.74f; q.b = 0.38f;
				q.shape = 0; q.grav = 3.f; q.drag = 0.2f; q.stretch = 0.04f;
				q.wxHit = 6;
			} else if (wx == WX_PETAL) {
				q.v = v3(wind.x * 0.65f * jig + m_rng.F(-0.3f, 0.3f), m_rng.F(-1.1f, -0.4f) + clim.lift * 0.18f, wind.z * 0.65f * jig + m_rng.F(-0.3f, 0.3f));
				q.life = q.max = 4.5f;
				q.size = 0.08f; q.size1 = 0.05f;
				q.r = 1.f; q.g = 0.72f; q.b = 0.8f;
				q.shape = 2; q.grav = 0.45f; q.drag = 0.3f; q.stretch = 0.01f;
				q.wxHit = 7;
			} else if (wx == WX_FOG) {
				q.v = v3(wind.x * 0.38f * jig + m_rng.F(-0.2f, 0.2f), m_rng.F(-0.15f, 0.2f) + clim.lift * 0.08f, wind.z * 0.38f * jig + m_rng.F(-0.2f, 0.2f));
				q.life = q.max = 3.5f;
				q.size = 0.16f; q.size1 = 0.24f;
				q.r = 0.78f; q.g = 0.82f; q.b = 0.86f; q.a = 0.22f;
				q.shape = 0; q.grav = 0; q.drag = 0.15f; q.stretch = 0; q.wxHit = 0;
			} else {
				q.p.y = gy + m_rng.F(0.1f, 0.6f);
				q.v = v3(m_rng.F(-0.2f, 0.2f), m_rng.F(0.8f, 1.8f), m_rng.F(-0.2f, 0.2f));
				q.life = q.max = 1.6f;
				q.size = 0.06f; q.size1 = 0.1f;
				q.r = 1.f; q.g = 0.7f; q.b = 0.35f; q.a = 0.45f;
				q.shape = 0; q.grav = -0.4f; q.drag = 0.2f; q.stretch = 0.02f; q.wxHit = 0;
			}
			m_parts.push_back(q);
		}
		if (!(gpuWx && (wx == WX_RAIN || wx == WX_STORM))) {
			if ((wx == WX_RAIN || wx == WX_STORM) && m_b.nUnits > 0) {
				float splashRate = (wx == WX_STORM ? 7.5f : 4.2f) * (0.35f + wetGust * 1.1f);
				m_wxSplashAcc += dt * splashRate;
				int guardS = 0;
				while (m_wxSplashAcc >= 1.f && guardS < 4 && (int)m_parts.size() < 3600) {
					m_wxSplashAcc -= 1.f;
					guardS++;
					int ui = m_rng.Range(0, m_b.nUnits - 1);
					if (ui < 0 || ui >= m_b.nUnits) continue;
					const Unit& u = m_b.u[ui];
					if (!u.alive || m_dispHp[ui] <= 1.f) continue;
					V3 ap = ActorPos(ui);
					float ht = m_act[ui].height;
					if (ht < 0.3f) ht = 0.8f;
					if (ht > 1.6f) ht = 1.6f;
					if (!m_r.InView(ap + v3(0, ht * 0.6f, 0), 1.8f)) continue;
					int fromHair = m_rng.F() < 0.45f ? 1 : 0;
					V3 sp = ap + v3(m_rng.F(-0.12f, 0.12f), ht * (fromHair ? m_rng.F(0.78f, 1.02f) : m_rng.F(0.38f, 0.72f)), m_rng.F(-0.12f, 0.12f));
					float shed = ((wx == WX_STORM) ? 0.42f : 0.28f) * (0.85f + wetGust * 0.3f);
					Particle q = {};
					q.p = sp;
					q.v = v3(wind.x * shed + m_rng.F(-0.8f, 0.8f), m_rng.F(0.4f, 2.2f), wind.z * shed + m_rng.F(-0.8f, 0.8f));
					q.life = q.max = m_rng.F(0.28f, 0.55f);
					q.size = 0.028f; q.size1 = 0.01f;
					q.r = 0.78f; q.g = 0.88f; q.b = 1.f; q.a = 0.85f;
					q.shape = 0; q.add = 1; q.grav = 14.f; q.drag = 0.45f; q.stretch = 0.03f;
					q.wxHit = 0; q.nHit = 0;
					m_parts.push_back(q);
				}
			} else m_wxSplashAcc = 0;
		} else m_wxSplashAcc = 0;
		if (wx == WX_SAND || wx == WX_HAIL) {
			int row = ((int)(m_time * 8.f) & 63);
			if (row < 0) row = 0;
			for (int x = 0; x < MAPN; x++) {
				int i = row * MAPN + x;
				int d = m_cover[i];
				if (d <= 0) continue;
				if (wx == WX_HAIL) m_cover[i] = (unsigned char)(d * 5 / 6);
				else if ((x & 3) == (row & 3)) {
					int nx = x + (wind.x >= 0.f ? 1 : -1);
					int nz = row + (wind.z >= 0.f ? 1 : -1);
					if (!Map::In(nx, nz)) { m_cover[i] = (unsigned char)(d * 3 / 4); continue; }
					int t = m_b.map.At(nx, nz).t;
					if (t == T_VOID || t == T_CHASM) { m_cover[i] = (unsigned char)(d * 3 / 4); continue; }
					int mv = max(1, d / 8);
					m_cover[i] = (unsigned char)(d - mv);
					int ni = nz * MAPN + nx;
					int nd = m_cover[ni] + mv;
					if (nd > 180) nd = 180;
					m_cover[ni] = (unsigned char)nd;
				}
			}
		}
	}
	auto soak = [&](int x, int z, int add) {
		if (!Map::In(x, z) || add <= 0) return;
		const Cell& c0 = m_b.map.At(x, z);
		if (c0.t == T_VOID || c0.t == T_CHASM || c0.t == T_LAVA || c0.t == T_DOOR) return;
		int i = z * MAPN + x;
		int d = m_cover[i] + add;
		if (d > 255) d = 255;
		m_cover[i] = (unsigned char)d;
		int wx = TacWx(m_b.weather);
		if ((wx == WX_RAIN || wx == WX_STORM) && d >= 170 && !c0.gimm) {
			int t = c0.t;
			if (t == T_PLAIN || t == T_FOREST || t == T_HILL || t == T_SAND || t == T_SNOW || t == T_SWAMP || t == T_ROAD || t == T_RUINS) {
				m_b.map.At(x, z).t = T_WATER;
				m_cover[i] = 0;
				m_wxMesh = 1;
			}
		}
	};
	auto splash = [&](V3 at, int n, float up, float r, float g, float b) {
		for (int k = 0; k < n && m_parts.size() < 3800; k++) {
			float ang = m_rng.F(0.f, 6.2831853f);
			float sp = m_rng.F(0.8f, 2.6f);
			Particle s = {};
			s.p = at;
			s.v = v3(cosf(ang) * sp, m_rng.F(up * 0.5f, up), sinf(ang) * sp);
			s.life = s.max = m_rng.F(0.16f, 0.32f);
			s.size = 0.045f; s.size1 = 0.015f;
			s.r = r; s.g = g; s.b = b; s.a = 1;
			s.shape = 0; s.add = 1; s.grav = 18.f; s.drag = 0.3f; s.stretch = 0.03f;
			s.wxHit = 0;
			m_parts.push_back(s);
		}
	};
	if (m_r.WxGpuReady() && m_screen == SC_BATTLE) {
		int wxx = TacWx(m_b.weather);
		if (wxx == WX_RAIN || wxx == WX_STORM) {
			for (int k = 0; k < 8; k++) {
				int sx = (int)floorf(m_eye.x + m_rng.F(-10.f, 10.f));
				int sz = (int)floorf(m_eye.z + m_rng.F(-10.f, 10.f));
				soak(sx, sz, wxx == WX_STORM ? 2 : 1);
			}
		}
	}
	int airTh = 0;
	if (m_screen == SC_BATTLE) airTh = Clampi(m_b.map.theme, 0, TH_COUNT - 1);
	else airTh = Clampi(m_showMap.theme, 0, TH_COUNT - 1);
	int curSkyWx = WX_CLEAR;
	if (m_screen == SC_BATTLE) curSkyWx = TacWx(m_b.weather);
	else if (m_showBuilt) { int hw = 0, hh = 0; HomeSky(hw, hh); curSkyWx = hw; }
	for (size_t i = 0; i < m_parts.size();) {
		Particle& p = m_parts[i];
		// 晴れ(WX_CLEAR)になった瞬間は空から降る雨粒(wxHit 1,2,5)を即座に消去し、晴天時に雨が降らない規則を徹底する
		if (curSkyWx == WX_CLEAR && (p.wxHit == 1 || p.wxHit == 2 || p.wxHit == 5)) { m_parts[i] = m_parts.back(); m_parts.pop_back(); continue; }
		p.life -= dt;
		if (p.life <= 0) { m_parts[i] = m_parts.back(); m_parts.pop_back(); continue; }
		if (p.wxHit == 7 || (p.wxHit >= 1 && p.wxHit <= 6)) {
			const TacClimate& clim = TacClimateRead();
			float couple = 0.7f;
			if (p.wxHit == 2) couple = 0.86f;
			else if (p.wxHit == 3) couple = 0.5f;
			else if (p.wxHit == 4) couple = 0.55f;
			else if (p.wxHit == 5) couple = 0.22f;
			else if (p.wxHit == 6) couple = 0.92f;
			else if (p.wxHit == 7) couple = 0.65f;
			float rel = dt * 1.45f;
			if (rel > 0.4f) rel = 0.4f;
			p.v.x += (clim.windX * couple - p.v.x) * rel;
			p.v.z += (clim.windZ * couple - p.v.z) * rel;
			if (p.wxHit == 3 || p.wxHit == 4 || p.wxHit == 7) p.v.y += clim.lift * 0.2f * dt;
			if (p.wxHit == 7) {
				p.v.x += cosf(m_time * 1.4f + p.p.z) * dt * 1.1f;
				p.v.z += sinf(m_time * 1.1f + p.p.x) * dt * 0.8f;
			}
		} else if (p.wxHit == 8) {
			float wx = 0.f, wz = 0.f, lift = 0.f;
			WindField(m_time, p.p.x, p.p.z, wx, wz, lift, airTh);
			if (m_screen == SC_CREATE && !m_previewWind) { wx *= 0.12f; wz *= 0.12f; lift *= 0.25f; }
			float follow = dt * 1.8f;
			p.v.x += (wx - p.v.x) * follow;
			p.v.z += (wz - p.v.z) * follow;
			int mode = p.nHit;
			if (mode == 0) {
				p.v.y += (lift * 0.55f - p.v.y * 0.4f) * dt;
				p.v.x += sinf(m_time * 3.1f + p.p.z * 2.f) * dt * 0.55f;
				p.v.z += cosf(m_time * 2.4f + p.p.x * 1.7f) * dt * 0.45f;
			} else if (mode == 1) {
				float dx = p.p.x - sVX, dz = p.p.z - sVZ;
				float rad = sqrtf(dx * dx + dz * dz) + 0.08f;
				float spin = (3.8f + lift) / rad;
				p.v.x += (-dz * spin - dx * 0.35f) * dt;
				p.v.z += (dx * spin - dz * 0.35f) * dt;
				p.v.y += (1.1f + lift * 0.35f) * dt;
			} else if (mode == 2) {
				p.v.y += sinf(m_time * 9.f + p.p.x * 3.1f) * dt * 2.6f;
				p.v.x += cosf(m_time * 6.f + p.p.z * 2.2f) * dt * 1.4f;
				p.v.z += sinf(m_time * 4.4f + p.p.y) * dt * 0.8f;
			} else if (mode == 3) {
				p.v.x += sinf(m_time * 1.7f + p.p.z) * dt * 0.6f;
				p.v.z += cosf(m_time * 1.3f + p.p.x) * dt * 0.45f;
				p.v.y += sinf(m_time * 2.2f + p.p.x * 0.4f) * dt * 0.2f;
			} else if (mode == 4) {
				p.v.x += wx * dt * 0.55f;
				p.v.z += wz * dt * 0.55f;
			} else if (mode == 5) {
				p.grav += dt * 1.8f;
				if (p.grav > 2.8f) p.grav = 2.8f;
				p.v.x += sinf(m_time * 5.f + p.p.y) * dt * 0.35f;
			} else if (mode == 6) {
				p.v.x += sinf(m_time * 2.2f + p.p.y * 1.5f) * dt * 0.8f;
				p.v.z += cosf(m_time * 1.8f + p.p.y) * dt * 0.5f;
			} else if (mode == 7) {
				p.v.x += wx * dt * 0.95f;
				p.v.z += wz * dt * 0.8f;
				p.v.y += sinf(m_time * 3.1f + p.p.x) * dt * 0.28f;
			} else if (mode == 8) {
				p.v.x += sinf(m_time * 1.1f + p.p.y * 2.f) * dt * 0.35f;
				p.v.y += sinf(m_time * 0.9f + p.p.x) * dt * 0.22f;
			} else if (mode == 9) {
				p.v.x += wx * dt * 1.05f + sinf(m_time * 8.f + p.p.z) * dt * 0.4f;
				p.v.z += wz * dt * 0.9f;
				p.v.y += lift * dt * 0.15f;
			} else if (mode == 16) {
				p.v.x += wx * dt * 1.35f;
				p.v.z += wz * dt * 1.15f;
				p.v.y += lift * dt * 0.45f;
			} else if (mode == 10) {
				p.grav = 0.f;
				p.v.y += sinf(m_time * 0.7f + p.p.x) * dt * 0.25f;
				p.v.x += cosf(m_time * 0.5f + p.p.z) * dt * 0.12f;
			} else if (mode == 11) {
				p.v.y += 0.12f * dt;
				p.v.x += sinf(m_time * 3.f + p.p.z) * dt * 0.22f;
			} else if (mode == 12) {
				p.v.y += 0.08f * dt;
				p.v.x += cosf(m_time * 0.8f + p.p.z) * dt * 0.25f;
			} else if (mode == 13) {
				p.v.x += cosf(m_time * 2.4f + p.p.z) * dt * 0.9f;
				p.v.z += sinf(m_time * 2.1f + p.p.x) * dt * 0.9f;
				p.v.y += sinf(m_time * 3.3f + p.p.x + p.p.z) * dt * 0.35f;
			} else if (mode == 15) {
				p.v.x += (wx * 0.55f - p.v.x) * dt * 0.7f;
				p.v.z += (wz * 0.55f - p.v.z) * dt * 0.7f;
				p.v.y += (0.16f + lift * 0.12f - p.v.y * 0.35f) * dt;
				p.v.x += sinf(m_time * 0.55f + p.p.z * 0.28f) * dt * 0.16f;
			}
		} else if (p.wxHit == 9) {
			{
				float wx = 0.f, wz = 0.f, lift = 0.f;
				WindField(m_time, p.p.x, p.p.z, wx, wz, lift, airTh);
				if (m_screen == SC_CREATE && !m_previewWind) { wx = 0.f; wz = 0.f; lift = 0.f; }
				float follow = dt * 2.4f;
				if (follow > 0.42f) follow = 0.42f;
				p.v.x += (wx * 0.92f - p.v.x) * follow;
				p.v.z += (wz * 0.92f - p.v.z) * follow;
				p.v.y += lift * 0.42f * dt;
			}
			if (p.nHit == 0) {
				float seed = p.size * 47.f + p.p.x;
				p.v.x += sinf(m_time * 6.2f + seed) * dt * 0.55f;
				p.v.z += cosf(m_time * 5.1f + seed * 1.2f) * dt * 0.45f;
				p.v.y += sinf(m_time * 7.4f + seed) * dt * 0.18f;
			}
			p.spin += p.stretch * dt;
			p.stretch *= expf((p.nHit == 0 ? -0.35f : -2.5f) * dt);
		} else {
			TacAir air = TacAirHeld(m_time);
			// そよ風は常時、強風・暴風・上下は同じ周期。速い弾は初速が勝つ。
			p.v.x += (air.bx * 7.5f + air.mx * 5.5f) * dt;
			p.v.z += (air.bz * 6.8f + air.mz * 5.0f) * dt;
			p.v.y += air.y * 4.2f * dt;
		}
		V3 prev = p.p;
		float effGrav = p.grav;
		float effDrag = p.drag;
		const BOOL inCutPt = (m_screen == SC_BATTLE && m_seqCut && m_cutStage >= 1 && m_cutStage <= 3);
		const BOOL floodPt = (m_screen == SC_BATTLE && TacHasVar(m_b, TAC_VAR_FLOOD) && m_b.stampedeLine > 0 && p.p.y > -20.f);
		const float floodYPt = floodPt ? (inCutPt ? (TacFloodSurfaceY(m_b) - m_cutAnchor.y) : TacFloodSurfaceY(m_b)) : -9999.f;
		const BOOL subPt = (floodPt && p.p.y < floodYPt) || (airTh == TH_SEABED && p.p.y > -20.f);
		if (airTh == TH_ORBIT && effGrav > 0.f && p.p.y > -20.f) effGrav *= 0.45f;
		if (m_screen == SC_BATTLE && TacHasVar(m_b, TAC_VAR_GRAV) && effGrav > 0.f && p.p.y > -20.f) effGrav *= 1.75f;
		if (subPt) {
			if (effGrav > 0.f) effGrav *= 0.28f;
			effDrag += 2.35f;
			p.v.x += sinf(m_time * 1.6f + p.p.z * 0.45f + p.p.y * 0.7f) * 0.85f * dt;
			p.v.z += cosf(m_time * 1.35f + p.p.x * 0.45f - p.p.y * 0.6f) * 0.75f * dt;
		}
		p.v.y -= effGrav * dt;
		p.v = p.v * expf(-effDrag * dt);
		p.p = p.p + p.v * dt;
		// 上昇気泡が水没水面に達したら弾けて水面波紋を残す
		if (floodPt && p.shape == 1 && p.grav < -0.2f && prev.y < floodYPt - 0.02f && p.p.y >= floodYPt - 0.02f) {
			if (!inCutPt) {
				int s = m_ripHead % TAC_RIPN;
				m_rip[s][0] = p.p.x; m_rip[s][1] = m_time; m_rip[s][2] = p.p.z; m_rip[s][3] = 0.28f;
				m_ripHead++;
			}
			m_parts[i] = m_parts.back();
			m_parts.pop_back();
			continue;
		}
		if (p.wxHit == 8 && (m_screen == SC_BATTLE || m_showBuilt)) {
			const Map& gm = (m_screen == SC_BATTLE) ? m_b.map : m_showMap;
			int ix = (int)floorf(p.p.x), iz = (int)floorf(p.p.z);
			if (Map::In(ix, iz)) {
				const Cell& c = gm.At(ix, iz);
				if (c.t != T_VOID && c.t != T_CHASM && p.nHit != 10) {
					float gy = gm.TopY(ix, iz);
					if (p.nHit == 7) {
						float want = gy + 0.32f;
						p.p.y += (want - p.p.y) * min(1.f, dt * 3.f);
						p.v.y *= 0.4f;
					} else if (p.nHit == 15) {
						if (p.p.y < gy + 0.18f) p.v.y = max(p.v.y, 0.12f);
					} else if (p.nHit != 6 && p.nHit != 11 && prev.y > gy + 0.02f && p.p.y <= gy + 0.03f) {
						p.p.y = gy + 0.04f;
						float burst = TacBurst(m_time);
						if (p.nHit == 4) p.v.y = 0.85f + burst * 2.2f;
						else if (p.nHit == 1) p.v.y = 0.7f + burst * 1.4f;
						else if (p.nHit == 5 || p.nHit == 9 || p.nHit == 16) p.life = 0.04f;
						else {
							p.v.y = 0.f;
							p.grav = 0.f;
							p.life = min(p.life, p.nHit == 3 ? 0.7f : 0.4f);
						}
					}
				}
			}
		}
		if (p.wxHit == 5 && p.v.y < 0.f && p.nHit == 0) {
			if (m_screen == SC_BATTLE) {
				for (int ui = 0; ui < m_b.nUnits; ui++) {
					const Unit& un = m_b.u[ui];
					if (!un.alive || un.hp <= 0) continue;
					float ht = max(0.75f, m_act[ui].height);
					float dx = p.p.x - un.px, dz = p.p.z - un.pz;
					if (dx * dx + dz * dz > 0.36f) continue;
					if (p.p.y < un.py + 0.15f || p.p.y > un.py + ht + 0.12f) continue;
					p.nHit = 1;
					p.v.y = m_rng.F(1.8f, 3.6f);
					p.v.x += (dx >= 0.f ? 1.f : -1.f) * m_rng.F(1.2f, 2.6f);
					p.v.z += (dz >= 0.f ? 1.f : -1.f) * m_rng.F(1.2f, 2.6f);
					splash(p.p, 3, 1.4f, 0.88f, 0.96f, 1.f);
					if (m_hurtT[ui] <= 0.f && UnitPoseUp(m_act[ui], un, m_dieT[ui], m_dispHp[ui])) {
						m_hurtT[ui] = 0.45f;
						m_act[ui].recoil = max(m_act[ui].recoil, 0.28f);
						m_act[ui].recoilX = dx >= 0.f ? -0.7f : 0.7f;
						m_act[ui].recoilZ = dz >= 0.f ? -0.7f : 0.7f;
						if (m_act[ui].clip == CL_IDLE || m_act[ui].clip == CL_2H_IDLE) ActorPlay(m_act[ui], CL_HIT_A, 0, 0.06f);
					}
					break;
				}
			} else if (m_screen == SC_BASE && m_showBuilt) {
				for (int ui = 0; ui < m_showN; ui++) {
					float ht = max(0.75f, m_showAct[ui].height);
					float dx = p.p.x - m_showPos[ui].x, dz = p.p.z - m_showPos[ui].z;
					if (dx * dx + dz * dz > 0.36f) continue;
					if (p.p.y < m_showPos[ui].y + 0.15f || p.p.y > m_showPos[ui].y + ht + 0.12f) continue;
					p.nHit = 1;
					p.v.y = m_rng.F(1.8f, 3.6f);
					p.v.x += (dx >= 0.f ? 1.f : -1.f) * m_rng.F(1.2f, 2.6f);
					p.v.z += (dz >= 0.f ? 1.f : -1.f) * m_rng.F(1.2f, 2.6f);
					splash(p.p, 3, 1.4f, 0.88f, 0.96f, 1.f);
					if (m_showHurtT[ui] <= 0.f) {
						m_showHurtT[ui] = 0.45f;
						m_showAct[ui].recoil = max(m_showAct[ui].recoil, 0.25f);
						if (m_showAct[ui].clip == CL_IDLE || m_showAct[ui].clip == CL_2H_IDLE) ActorPlay(m_showAct[ui], CL_HIT_A, 0, 0.06f);
					}
					break;
				}
			}
		}
		if (p.wxHit > 0 && p.wxHit < 8 && m_screen == SC_BATTLE && p.v.y < 0.f) {
			int ix = (int)floorf(p.p.x), iz = (int)floorf(p.p.z);
			if (Map::In(ix, iz)) {
				const Cell& c = m_b.map.At(ix, iz);
				if (c.t != T_VOID && c.t != T_CHASM) {
					int lay = CellLayN(c) > 1 ? CellLayN(c) - 1 : 0;
					float gy = m_b.map.WalkY(ix, iz, lay);
					if (prev.y > gy + 0.02f && p.p.y <= gy + 0.02f) {
						p.p.y = gy + 0.03f;
						int kind = p.wxHit;
						if (kind == 1 || kind == 2) {
							soak(ix, iz, kind == 2 ? 5 : 3);
							splash(p.p, kind == 2 ? 6 : 4, kind == 2 ? 2.4f : 1.6f, 0.75f, 0.86f, 1.f);
							m_parts[i] = m_parts.back(); m_parts.pop_back(); continue;
						} else if (kind == 3) {
							soak(ix, iz, 2);
							p.v = v3(0, 0, 0); p.grav = 0; p.stretch = 0;
							p.life = min(p.life, 0.35f);
							p.wxHit = 0;
						} else if (kind == 4) {
							soak(ix, iz, 2);
							splash(p.p, 2, 0.9f, 0.7f, 0.35f, 0.15f);
							m_parts[i] = m_parts.back(); m_parts.pop_back(); continue;
						} else if (kind == 5) {
							soak(ix, iz, 3);
							if (p.nHit < 2) {
								p.nHit++;
								p.v.y = -p.v.y * 0.42f;
								p.v.x *= 0.7f; p.v.z *= 0.7f;
								splash(p.p, 2, 1.1f, 0.9f, 0.95f, 1.f);
							} else {
								splash(p.p, 3, 0.8f, 0.9f, 0.95f, 1.f);
								m_parts[i] = m_parts.back(); m_parts.pop_back(); continue;
							}
						} else if (kind == 6) {
							soak(ix, iz, 2);
							if (p.nHit < 1) {
								p.nHit++;
								p.v.y = 0.9f;
								p.v.x *= 0.8f; p.v.z *= 0.8f;
							} else {
								p.v.y = 0; p.grav = 0; p.p.y = gy + 0.05f;
								p.wxHit = 0; p.life = min(p.life, 0.6f);
							}
						} else if (kind == 7) {
							soak(ix, iz, 1);
							if (p.nHit < 1) {
								p.nHit++;
								p.v.y = 0.55f;
								p.v.x *= 0.5f; p.v.z *= 0.5f;
							} else {
								p.v = v3(0, 0, 0); p.grav = 0; p.wxHit = 0;
								p.life = min(p.life, 0.8f);
							}
						}
					}
				}
			}
		}
		if (p.wxHit == 9 && p.nHit == 0 && p.v.y <= 0.f && p.p.y > -20.f && (m_screen == SC_BATTLE || m_showBuilt)) {
			const Map& gm = (m_screen == SC_BATTLE) ? m_b.map : m_showMap;
			int ix = (int)floorf(p.p.x), iz = (int)floorf(p.p.z);
			if (Map::In(ix, iz)) {
				const Cell& c = gm.At(ix, iz);
				if (c.t != T_VOID && c.t != T_CHASM) {
					float gy = -1e9f;
					int nL = CellLayN(c);
					for (int L = 0; L < nL; L++) {
						if (!LayerOn(c, L)) continue;
						float y = gm.WalkY(ix, iz, L);
						if (y <= prev.y + 0.05f && y > gy) gy = y;
					}
					if (gy > -1e8f && prev.y > gy + 0.02f && p.p.y <= gy + 0.03f) {
						p.p.y = gy + 0.04f;
						p.v.x *= 0.12f; p.v.z *= 0.12f; p.v.y = 0.f;
						p.grav = 0.f;
						p.nHit = 1;
						if (p.life > 0.85f) p.life = 0.85f;
					}
				}
			}
		} 
		if (p.wxHit == 9 && p.nHit == 0 && p.v.y <= 0.f && p.p.y < -20.f && prev.y > -49.98f && p.p.y <= -49.97f) {
			p.p.y = -49.96f;
			p.v.x *= 0.12f; p.v.z *= 0.12f; p.v.y = 0.f;
			p.grav = 0.f;
			p.nHit = 1;
			if (p.life > 0.7f) p.life = 0.7f;
		}
		++i;
	}
	if (m_r.WxGpuReady()) {
		int wxG = WX_CLEAR;
		if (m_screen == SC_BATTLE) wxG = TacWx(m_b.weather);
		else if ((m_screen == SC_BASE || m_screen == SC_RESULT || m_screen == SC_PARTY || m_screen == SC_EVOLVE) && m_showBuilt) {
			int hw = 0, hh = 0;
			HomeSky(hw, hh);
			wxG = hw;
		} else if (m_screen == SC_CREATE && m_showBuilt) {
			int hw = 0, hh = 0;
			HomeSky(hw, hh);
			if (!m_previewRain && (hw == WX_RAIN || hw == WX_STORM)) hw = WX_CLEAR;
			if (m_previewRain) hw = (m_previewWind || hw == WX_STORM) ? WX_STORM : WX_RAIN;
			wxG = hw;
		}
		static float hgt[MAPN * MAPN];
		static int s_hgtMode = -1, s_hgtStage = -1;
		static DWORD s_hgtSeed = 0;
		if (m_screen == SC_BATTLE) {
			if (s_hgtMode != 1 || s_hgtStage != m_b.stage || s_hgtSeed != m_b.map.seed || m_wxMesh) {
				for (int z = 0; z < MAPN; z++) for (int x = 0; x < MAPN; x++)
					hgt[z * MAPN + x] = m_b.map.StandY(x, z);
				s_hgtMode = 1; s_hgtStage = m_b.stage; s_hgtSeed = m_b.map.seed;
			}
		} else if ((m_screen == SC_BASE || m_screen == SC_RESULT || m_screen == SC_PARTY || m_screen == SC_EVOLVE || m_screen == SC_CREATE) && m_showBuilt) {
			if (s_hgtMode != 2 || s_hgtStage != m_showStage || s_hgtSeed != m_showMap.seed) {
				for (int z = 0; z < MAPN; z++) for (int x = 0; x < MAPN; x++)
					hgt[z * MAPN + x] = m_showMap.StandY(x, z);
				s_hgtMode = 2; s_hgtStage = m_showStage; s_hgtSeed = m_showMap.seed;
			}
		} else if (s_hgtMode != 0) {
			memset(hgt, 0, sizeof(hgt));
			s_hgtMode = 0;
		}
		const BOOL inCutWx = (m_screen == SC_BATTLE && m_seqCut && m_cutStage >= 1 && m_cutStage <= 3);
		float act[Renderer::WX_GPU_ACT * 12];
		int nAct = 0;
		struct BodyMem { float x, y, z; unsigned char ok, phase; };
		static BodyMem battleMem[MAX_UNITS];
		static BodyMem homeMem[MAX_PARTY];
		static BodyMem prevMem;
		static BodyMem sumMem;
		auto pushBody = [&](BodyMem& mem, const Actor* ac, V3 ap, float ht, int key, const Map* map) {
			if (nAct >= Renderer::WX_GPU_ACT) return;
			if (ht < 0.3f) ht = 0.8f;
			if (ht > 2.2f) ht = 2.2f;
			float vx = 0.f, vy = 0.f, vz = 0.f;
			float dx = ap.x - mem.x, dy = ap.y - mem.y, dz = ap.z - mem.z;
			float d2 = dx * dx + dy * dy + dz * dz;
			if (mem.ok && d2 < 36.f && dt > 1e-4f) {
				float idt = dt < 0.08f ? (1.f / dt) : 12.5f;
				vx = dx * idt; vy = dy * idt; vz = dz * idt;
				if (vx > 14.f) vx = 14.f; else if (vx < -14.f) vx = -14.f;
				if (vy > 8.f) vy = 8.f; else if (vy < -8.f) vy = -8.f;
				if (vz > 14.f) vz = 14.f; else if (vz < -14.f) vz = -14.f;
			}
			mem.x = ap.x; mem.y = ap.y; mem.z = ap.z; mem.ok = 1;
			float sp = sqrtf(vx * vx + vz * vz);
			float swayX = 0.f, swayZ = 0.f, skirtAmt = 0.25f;
			m_r.QueryBodySway(ac, ap, m_time, key, swayX, swayZ, skirtAmt);
			if (ac && ac->avatar > 0 && skirtAmt < 0.42f) skirtAmt = 0.42f;
			float girth = 1.f;
			if (ac) {
				float g = ac->girth > 0.2f ? ac->girth : 1.f;
				float s = ac->scale > 0.2f ? ac->scale : 1.f;
				girth = Clampf(g * s, 0.65f, 1.85f);
			}
			float actWet = 0.f;
			if (ac) actWet = Clampf(ac->wetHem * 0.62f + ac->wetSoak * 0.38f, 0.f, 1.f);
			else actWet = (wxG == WX_RAIN || wxG == WX_STORM) ? 0.65f : Clampf(m_wetGlobal, 0.f, 1.f);
			int b = nAct * 12;
			act[b] = ap.x; act[b + 1] = ap.y; act[b + 2] = ap.z; act[b + 3] = ht;
			act[b + 4] = vx; act[b + 5] = vy; act[b + 6] = vz; act[b + 7] = girth;
			act[b + 8] = swayX; act[b + 9] = swayZ; act[b + 10] = skirtAmt; act[b + 11] = actWet;
			nAct++;
			mem.phase = (unsigned char)(mem.phase + 1);
			// 雨・嵐および雨上がり直後は、裾や身体に溜まった水（actWet）からポタポタ落ちる雫の着地点に水面波紋を刻む
			const BOOL rainWet = actWet > 0.16f && (wxG == WX_RAIN || wxG == WX_STORM || m_wetGlobal > 0.18f);
			if (rainWet && !inCutWx && (!ac || ac->hover < 0.28f) && ((mem.phase + key * 7) % 24) == 0) {
				float rx = ap.x + swayX * 0.65f + m_rng.F(-0.18f, 0.18f);
				float rz = ap.z + swayZ * 0.65f + m_rng.F(-0.18f, 0.18f);
				int rix = (int)floorf(rx), riz = (int)floorf(rz);
				BOOL onLiq = (m_screen == SC_BATTLE && TacHasVar(m_b, TAC_VAR_FLOOD) && m_b.stampedeLine > 0 && ap.y <= TacFloodSurfaceY(m_b) + 0.35f);
				if (!onLiq && map && Map::In(rix, riz) && map->At(rix, riz).t == T_WATER) onLiq = TRUE;
				if (onLiq) {
					int s = m_ripHead % TAC_RIPN;
					m_rip[s][0] = rx; m_rip[s][1] = m_time; m_rip[s][2] = rz;
					m_rip[s][3] = (wxG == WX_STORM) ? 0.34f : 0.24f;
					m_ripHead++;
				}
			}
			// 寒冷時（雪・雹・極寒地）はキャラの口元から周期的に白い吐息がふわっと立ち昇って風へ流れる
			if (ac && ac->climChill > 0.28f && !inCutWx && (int)m_parts.size() < 3450 && ((mem.phase + key * 29) % 156) == 0) {
				const TacClimate& cBr = TacClimateRead();
				float brK = Clampf((ac->climChill - 0.22f) * 1.35f, 0.2f, 1.f);
				V3 mouth = ap + v3(m_rng.F(-0.04f, 0.04f), ht * 0.85f, m_rng.F(-0.04f, 0.04f));
				for (int bp = 0; bp < 2 && (int)m_parts.size() < 3480; bp++) {
					Particle bq = {};
					bq.p = mouth + v3(m_rng.F(-0.025f, 0.025f), bp * 0.02f, m_rng.F(-0.025f, 0.025f));
					bq.v = v3(cBr.windX * 0.14f + m_rng.F(-0.08f, 0.08f), 0.22f + m_rng.F(0.05f, 0.14f), cBr.windZ * 0.14f + m_rng.F(-0.08f, 0.08f));
					bq.life = bq.max = 0.85f + m_rng.F(0.f, 0.35f);
					bq.size = 0.032f; bq.size1 = 0.125f;
					bq.r = 0.90f; bq.g = 0.95f; bq.b = 1.0f; bq.a = (0.16f + 0.14f * brK) * (bp == 0 ? 1.f : 0.78f);
					bq.shape = 0; bq.add = 0; bq.grav = -0.18f; bq.drag = 1.35f; bq.wxHit = 0;
					m_parts.push_back(bq);
				}
			}
			if ((int)m_parts.size() >= 3300 || sp < 1.15f || (mem.phase % 10) != 0) return;
			int ix = (int)floorf(ap.x), iz = (int)floorf(ap.z);
			int wet = (wxG == WX_RAIN || wxG == WX_STORM || wxG == WX_HAIL) ? 1 : 0;
			int snow = (wxG == WX_SNOW) ? 1 : 0;
			int sand = (wxG == WX_SAND || wxG == WX_ASH) ? 1 : 0;
			int water = 0;
			if (map && Map::In(ix, iz)) {
				int t = map->At(ix, iz).t;
				if (t == T_LAVA || t == T_VOID || t == T_CHASM) return;
				if (t == T_WATER) { wet = 1; water = 1; }
			}
			if (!wet && !snow && !sand && sp < 2.8f) return;
			float inv = 1.f / sp;
			float bx = -vx * inv, bz = -vz * inv;
			int n = water ? 3 : 2;
			for (int k = 0; k < n && (int)m_parts.size() < 3400; k++) {
				Particle q = {};
				q.p = ap + v3(m_rng.F(-0.12f, 0.12f), 0.06f, m_rng.F(-0.12f, 0.12f));
				float kick = water ? 2.4f : 1.5f;
				q.v = v3(bx * kick + m_rng.F(-0.4f, 0.4f), m_rng.F(0.8f, water ? 2.2f : 1.5f), bz * kick + m_rng.F(-0.4f, 0.4f));
				q.life = q.max = m_rng.F(0.18f, 0.36f);
				q.size = water ? 0.05f : 0.035f; q.size1 = q.size * 0.3f;
				q.a = 1; q.shape = 0; q.add = 1; q.grav = 16.f; q.drag = 0.35f; q.stretch = 0.02f;
				if (wet) { q.r = 0.78f; q.g = 0.88f; q.b = 1.f; }
				else if (snow) { q.r = 0.94f; q.g = 0.96f; q.b = 1.f; q.grav = 4.f; }
				else if (sand) { q.r = 0.86f; q.g = 0.7f; q.b = 0.38f; q.grav = 6.f; }
				else { q.r = 0.62f; q.g = 0.52f; q.b = 0.36f; q.grav = 5.f; }
				m_parts.push_back(q);
			}
		};
		if (m_screen == SC_BATTLE) {
			if (inCutWx) {
				auto pushCutId = [&](int id) {
					if (id < 0 || id >= m_b.nUnits || nAct >= Renderer::WX_GPU_ACT) return;
					V3 ap = ActorPos(id);
					float ht = m_act[id].height;
					pushBody(battleMem[id], &m_act[id], ap, ht, id, NULL);
				};
				for (int i = 0; i < m_cutAllyN; i++) pushCutId(m_cutAlly[i]);
				for (int i = 0; i < m_cutFoeN; i++) pushCutId(m_cutFoe[i]);
				if (nAct == 0 && m_cutA >= 0) pushCutId(m_cutA);
				if (m_sumOn && !m_sumHide && nAct < Renderer::WX_GPU_ACT)
					pushBody(sumMem, &m_sumAct, m_sumPos, m_sumAct.height, 77, NULL);
			} else {
				for (int i = 0; i < m_b.nUnits && nAct < Renderer::WX_GPU_ACT; i++) {
					if (!m_b.u[i].alive || m_dispHp[i] <= 1.f) continue;
					V3 ap = ActorPos(i);
					float ht = m_act[i].height;
					if (!m_r.InView(ap + v3(0, (ht > 0.3f ? ht : 0.8f) * 0.6f, 0), 2.2f)) continue;
					pushBody(battleMem[i], &m_act[i], ap, ht, i, &m_b.map);
				}
			}
		} else if ((m_screen == SC_BASE || m_screen == SC_RESULT || m_screen == SC_PARTY || m_screen == SC_EVOLVE) && m_showBuilt) {
			if (m_screen == SC_BASE && m_codex == 4 && m_monShown >= 0 && nAct < Renderer::WX_GPU_ACT) {
				V3 mp = PickScenicStageSpot(m_showMap) + v3(0.f, m_monAct.hover, 0.f);
				pushBody(prevMem, &m_monAct, mp, m_monAct.height, 4, &m_showMap);
			} else {
				int n = m_showN;
				if (n > MAX_PARTY) n = MAX_PARTY;
				for (int i = 0; i < n && nAct < Renderer::WX_GPU_ACT; i++) {
					float ht = m_showAct[i].height;
					V3 ap = m_showPos[i];
					if (!m_r.InView(ap + v3(0, (ht > 0.3f ? ht : 0.8f) * 0.6f, 0), 2.2f)) continue;
					pushBody(homeMem[i], &m_showAct[i], ap, ht, i + 40, &m_showMap);
				}
			}
		} else if (m_screen == SC_CREATE && m_showBuilt && (wxG != WX_CLEAR || m_wetGlobal > 0.08f || m_preview.wetHem > 0.04f || m_preview.climHeat > 0.28f) && nAct < Renderer::WX_GPU_ACT) {
			float ht = m_preview.height;
			V3 ap = PickScenicStageSpot(m_showMap) + v3(0.f, m_preview.hover, 0.f);
			pushBody(prevMem, &m_preview, ap, ht, 3, &m_showMap);
		}
		V3 eye = inCutWx ? m_r.LastEye() : m_eye;
		V3 look = inCutWx ? (eye + m_r.LastCamFwd() * 4.f) : m_camTarget;
		if (m_screen == SC_CREATE && m_showBuilt && (wxG != WX_CLEAR || m_wetGlobal > 0.08f || m_preview.wetHem > 0.04f || m_preview.climHeat > 0.28f)) {
			V3 pos = PickScenicStageSpot(m_showMap);
			float htS = m_preview.htScale > 0.05f ? m_preview.htScale : 1.f;
			float h = m_preview.height / htS + m_preview.hover;
			look = pos + v3(0.f, h * .52f, 0.f) + m_previewPan;
			float dist = h * 2.9f * m_previewZoom;
			float pitch = Clampf(m_previewPitch, -1.05f, 1.15f);
			V3 dir = v3(sinf(PI) * cosf(pitch), sinf(pitch), cosf(PI) * cosf(pitch));
			eye = look + dir * dist;
			V3 right = Cross(v3(0, 1, 0), dir * -1.f);
			right = (Len(right) < 0.01f) ? v3(1, 0, 0) : Norm(right);
			V3 up = Norm(Cross(dir * -1.f, right));
			float asp = (float)m_w / (float)max(1, m_h);
			float tanH = tanf(0.55f * 0.5f);
			float paneL = min(U(440), (float)m_w * 0.45f);
			float ndcX = (((paneL + (float)m_w) * 0.5f) / (float)max(1, m_w)) * 2.f - 1.f;
			const ClassDef& cdW = ClassInfo(m_edit.cls);
			BOOL hasW = (cdW.moveType == MV_FLY || CharHasPas(m_edit, PAS_FLY) || m_edit.cls == C_SKYKNIGHT || m_edit.cls == C_DRAGONLORD);
			float botPx = hasW ? U(152) : U(112);
			float ndcY = (botPx / (float)max(1, m_h)) * 0.42f;
			V3 shift = right * (-ndcX * dist * tanH * asp) - up * (ndcY * dist * tanH);
			eye = eye + shift;
			look = look + shift;
		}
		V3 fwd = look - eye;
		float fl = Len(fwd);
		fwd = fl > 0.2f ? fwd * (1.f / fl) : v3(0, 0, 1);
		V3 side = Cross(v3(0, 1, 0), fwd);
		if (Len(side) < 0.2f) side = v3(1, 0, 0);
		else side = Norm(side);
		const TacClimate& clim = TacClimateRead();
		V3 wind = v3(clim.windX, clim.lift, clim.windZ);
		float gust = clim.gust;
		float heat = 0.f;
		{
			int theme = -1, hour = HR_NOON, wHeat = wxG;
			if (m_screen == SC_BATTLE) { theme = m_b.map.theme; hour = TacHour(m_b.weather); }
			else if (m_screen == SC_BASE && m_showBuilt) {
				int hw = 0, hr = 0;
				HomeSky(hw, hr);
				theme = m_showMap.theme;
				hour = hr;
			}
			float day = 0.f;
			if (hour == HR_NOON) day = 1.f;
			else if (hour == HR_MORNING) day = 0.72f;
			else if (hour == HR_DUSK) day = 0.28f;
			if (theme == TH_CANYON) heat = 0.62f * day;
			else if (theme == TH_DESERT) heat = day;
			else if (theme == TH_VOLCANO) heat = day > 0.75f ? day : 0.75f;
			if (wHeat == WX_HEAT && heat < 0.9f) heat = 0.9f;
			if (wHeat == WX_RAIN) heat *= 0.12f;
			if (wHeat == WX_STORM || wHeat == WX_SNOW || wHeat == WX_HAIL) heat = 0.f;
			if (wHeat != WX_STORM && wHeat != WX_SNOW && wHeat != WX_HAIL && wHeat != WX_FOG) {
				float therm = (clim.tempC - 26.f) / 18.f;
				if (therm < 0.f) therm = 0.f;
				if (therm > 1.f) therm = 1.f;
				if (therm > heat) heat = therm;
			}
		}
		m_r.TickWxGpu(dt, wxG, fwd, side, wind, gust, nAct, act, hgt, heat, fl > 0.2f ? fl : 10.f);
	}
	if (m_wxMesh && m_screen == SC_BATTLE) {
		m_wxMeshWait -= dt;
		if (m_wxMeshWait <= 0.f) {
			m_wxMesh = 0;
			m_wxMeshWait = 0.45f;
			m_r.BuildTerrain(m_b.map);
			for (int gi = 0; gi < GUST_N; gi++) if (m_gust[gi].on && m_gust[gi].phase >= 3) m_gust[gi].on = 0;
		}
	}
	UpdateWeatherEvents(dt);
	if (m_shake > 0) m_shake = max(0.f, m_shake - dt * 2.5f);
	ClingBodies(dt);
}

void Game::ClingBodies(float dt)
{
	if (dt <= 0.f || (int)m_parts.size() > 3000) return;
	static float s_acc = 0.f;
	s_acc += dt;
	if (s_acc < 0.09f) return;
	s_acc = 0.f;
	const TacClimate& clim = TacClimateRead();
	int wx = clim.live ? clim.wx : WX_CLEAR;
	if (!clim.live && m_screen == SC_BATTLE) wx = TacWx(m_b.weather);
	BOOL wet = (wx == WX_RAIN || wx == WX_STORM);
	BOOL snow = (wx == WX_SNOW || wx == WX_HAIL);
	BOOL ash = (wx == WX_ASH || wx == WX_SAND);
	BOOL petal = (wx == WX_PETAL);
	auto mote = [&](V3 p, V3 v, float life, float sz, float r, float g, float b, float grav) {
		if ((int)m_parts.size() >= 3400) return;
		Particle q = {};
		q.p = p; q.v = v;
		q.life = q.max = life;
		q.size = sz; q.size1 = sz * 0.35f;
		q.r = r; q.g = g; q.b = b; q.a = 1;
		q.shape = 0; q.add = 1; q.grav = grav; q.drag = 0.6f;
		m_parts.push_back(q);
	};
	const BOOL gpuDrip = m_r.WxGpuReady();
	auto cling = [&](V3 feet, float h, int seed) {
		if (gpuDrip && (wet || snow || ash)) return;
		if (h < 0.4f) h = 1.2f;
		float u = ((seed * 37) % 100) / 100.f;
		V3 at = feet + v3(((seed % 7) - 3) * 0.07f, h * (0.25f + u * 0.62f), ((seed % 5) - 2) * 0.07f);
		if (wet) mote(at, v3(clim.windX * 0.15f, -1.8f, clim.windZ * 0.15f), 0.45f, 0.035f, 0.82f, 0.9f, 1.f, 9.f);
		else if (snow) mote(at, v3(clim.windX * 0.2f, -0.35f, clim.windZ * 0.2f), 0.9f, 0.05f, 0.94f, 0.96f, 1.f, 1.2f);
		else if (ash) mote(at, v3(clim.windX * 0.25f, 0.15f, clim.windZ * 0.25f), 0.7f, 0.04f, 0.45f, 0.32f, 0.22f, -0.2f);
		else if (petal) mote(at, v3(clim.windX * 0.3f, -0.2f, clim.windZ * 0.3f), 0.8f, 0.055f, 1.f, 0.62f, 0.72f, 0.4f);
	};
	if (m_screen == SC_BATTLE) {
		for (int i = 0; i < m_b.nUnits; i++) {
			const Unit& u = m_b.u[i];
			if (!u.alive || u.hp <= 0) continue;
			if ((int)m_parts.size() > 3300) break;
			V3 feet = v3(u.px, u.py, u.pz);
			float h = m_act[i].height > 0.4f ? m_act[i].height : 1.3f;
			cling(feet, h, i + (int)(m_time * 8.f));
			V3 chest = feet + v3(0, h * 0.55f, 0);
			if (u.poison > 0) mote(chest, v3(0, 0.6f, 0), 0.7f, 0.06f, 0.45f, 0.95f, 0.35f, -0.4f);
			if (u.burn > 0) mote(chest + v3(0, 0.2f, 0), v3(m_rng.F(-0.3f, 0.3f), 1.1f, m_rng.F(-0.3f, 0.3f)), 0.4f, 0.05f, 1.f, 0.4f, 0.08f, -0.2f);
			if (u.bleed > 0) mote(chest, v3(0, -1.4f, 0), 0.45f, 0.04f, 0.85f, 0.08f, 0.08f, 8.f);
			if (u.stun > 0) mote(feet + v3(0, h + 0.15f, 0), v3(m_rng.F(-0.8f, 0.8f), 0.4f, m_rng.F(-0.8f, 0.8f)), 0.25f, 0.045f, 1.f, 0.92f, 0.35f, 0.f);
		}
	} else if ((m_screen == SC_BASE || m_screen == SC_RESULT) && m_showBuilt) {
		int n = m_showN;
		if (n > MAX_PARTY) n = MAX_PARTY;
		for (int i = 0; i < n; i++) {
			float h = m_showAct[i].height > 0.4f ? m_showAct[i].height : 1.3f;
			cling(m_showPos[i], h, i + 40);
		}
	}
}

// 天候に合わせたまれな出来事。雷・にわか雹・地震。エフェクトと盤面を一体で動かす。
void Game::LightningStrike(V3 to, float mag)
{
	// 空から着弾点まで、横に跳ねながら落ちるジグザグの筋。既存の雷（shape 6）と同じ描き方。
	float h = m_rng.F(15.f, 20.f);
	float topx = to.x + m_rng.F(-2.2f, 2.2f);
	float topz = to.z + m_rng.F(-2.2f, 2.2f);
	int segs = 18;
	for (int s = 0; s < segs && (int)m_parts.size() < 3960; s++) {
		float f = (float)s / segs;              // 0=空 1=地面
		float jig = 1.5f * (1.f - f) + 0.12f;
		float cx = to.x + (topx - to.x) * (1.f - f) + m_rng.F(-jig, jig);
		float cz = to.z + (topz - to.z) * (1.f - f) + m_rng.F(-jig, jig);
		float cy = to.y + h * (1.f - f);
		Particle q = {};
		q.p = v3(cx, cy, cz);
		q.v = v3(m_rng.F(-0.5f, 0.5f), -6.5f, m_rng.F(-0.5f, 0.5f));
		q.life = q.max = 0.14f + m_rng.F(0.f, 0.08f);
		q.size = 0.26f * mag; q.size1 = 0.08f;
		q.r = 0.9f; q.g = 0.95f; q.b = 1.f; q.a = 1;
		q.shape = 6; q.add = 1; q.stretch = 0.06f; q.drag = 0.f; q.wxHit = 0;
		m_parts.push_back(q);
		// たまに枝分かれ
		if (s > 5 && (s & 3) == 0 && (int)m_parts.size() < 3960) {
			Particle b = q;
			b.p.x += m_rng.F(-0.9f, 0.9f); b.p.z += m_rng.F(-0.9f, 0.9f);
			b.size *= 0.55f; b.life = b.max = 0.1f;
			m_parts.push_back(b);
		}
	}
	// 着弾の閃光コアと火花
	Burst(to, 2, 0.2f, 1.1f * mag, 0.2f, 0.9f, 0.96f, 1.f, 1, 1, 0, 0, 0, 2.2f * mag);
	Burst(to, 16, 6.5f * mag, 0.07f, 0.4f, 0.95f, 0.98f, 1.f, 3, 1, 1.2f, 0.03f, 0.3f);
	// 盤面への影響。水面なら波紋と飛沫、それ以外は焦げ跡・破片・近くのキャラの怯み。
	const BOOL home = (m_screen != SC_BATTLE && m_showBuilt);
	const Map& gm = home ? m_showMap : m_b.map;
	int ix = (int)floorf(to.x), iz = (int)floorf(to.z);
	if (Map::In(ix, iz)) {
		const Cell& c = gm.At(ix, iz);
		if (c.t == T_WATER) {
			int s = m_ripHead % TAC_RIPN;
			m_ripHead++;
			m_rip[s][0] = to.x; m_rip[s][1] = m_time; m_rip[s][2] = to.z; m_rip[s][3] = 1.6f * mag;
			Burst(to, 10, 3.2f, 0.06f, 0.5f, 0.78f, 0.9f, 1.f, 1, 1, 10.f, 0.03f, 1.6f);
		} else if (c.t != T_VOID && c.t != T_CHASM) {
			StampGroundRing(to.x, to.z, 1.35f * mag, 0.95f, 1, home);
			SpawnDebris(to + v3(0, 0.1f, 0), v3(0, 2.5f, 0), 0, 6, 0.07f, RGBA8(72, 68, 66));
			int wx = home ? WX_RAIN : TacWx(m_b.weather);
			if (!home && (wx == WX_RAIN || wx == WX_STORM)) {
				int i = iz * MAPN + ix;
				int d = m_cover[i] + 40; if (d > 255) d = 255;
				m_cover[i] = (unsigned char)d;
			}
			if (!home) {
				for (int ui = 0; ui < m_b.nUnits; ui++) {
					Unit& un = m_b.u[ui];
					if (!un.alive || un.hp <= 0) continue;
					float dx = un.px - to.x, dz = un.pz - to.z;
					float d2 = dx * dx + dz * dz;
					if (d2 > 4.2f) continue;
					float dl = max(0.1f, sqrtf(d2));
					un.flash = max(un.flash, 0.55f);
					m_hurtT[ui] = max(m_hurtT[ui], 0.55f);
					m_act[ui].recoil = max(m_act[ui].recoil, 0.55f);
					m_act[ui].recoilX = dx / dl;
					m_act[ui].recoilZ = dz / dl;
					if (UnitPoseUp(m_act[ui], un, m_dieT[ui], m_dispHp[ui]) && m_act[ui].clip != CL_DEATH)
						ActorPlay(m_act[ui], CL_HIT_A, 0, 0.06f);
				}
			}
		}
	}
}

// 強風・雨で折れて飛ぶ地形物。水面には生えない。波紋を出して沈み、奈落へ落ちる。
struct GustSpec {
	const char* mesh;
	float sc, rest, mat;
	int prop, a, b;
};
static const GustSpec kGust[TH_COUNT] = {
	{ "tree_single_A", 1.35f, 0.32f, 0.f, PK_TREE, PK_TREE, PK_TREES },
	{ "rock_single_A", 3.2f, 0.55f, 1.f, PK_ROCK, PK_ROCK, -1 },
	{ "tree_single_B", 1.35f, 0.32f, 0.f, PK_TREE, PK_TREE, PK_TREES },
	{ "tree_pine_orange_large", 0.22f, 0.30f, 0.f, PK_PINE, PK_PINE, -1 },
	{ "tree_dead_large", 0.30f, 0.28f, 0.f, PK_DEAD, PK_DEAD, -1 },
	{ "rock_single_C", 2.6f, 0.52f, 1.f, PK_ROCK, PK_ROCK, -1 },
	{ "tree_dead_medium", 0.34f, 0.28f, 0.f, PK_DEAD, PK_DEAD, -1 },
	{ "crate_A_big", 2.6f, 0.42f, 2.f, PK_CRATE, PK_CRATE, PK_BARREL },
	{ "waterlily_A", 3.0f, 0.15f, 8.f, PK_LILY, PK_LILY, -1 },
	{ "tree_single_A", 1.35f, 0.32f, 0.f, PK_TREE, PK_TREE, PK_TREES },
	{ "crate_A_big", 2.4f, 0.40f, 2.f, PK_CRATE, PK_CRATE, -1 },
	{ "crate_A_big", 2.4f, 0.40f, 2.f, PK_CRATE, PK_CRATE, PK_BARREL },
	{ "flag_red", 3.0f, 0.18f, 5.f, PK_FLAG, PK_FLAG, -1 },
	{ "lantern_standing", 0.6f, 0.22f, 6.f, PK_LANTERN, PK_LANTERN, -1 },
	{ "lantern_standing", 0.6f, 0.22f, 6.f, PK_LANTERN, PK_LANTERN, PK_PILLAR },
	{ "flag_red", 3.0f, 0.18f, 5.f, PK_FLAG, PK_FLAG, PK_LANTERN },
	{ "tree_single_A", 1.2f, 0.3f, 0.f, PK_TREE, PK_TREE, PK_LILY },
};

static int GustSolid(const Map& m, float x, float z, float& gy, int& water)
{
	water = 0;
	int ix = (int)floorf(x), iz = (int)floorf(z);
	if (!Map::In(ix, iz)) { gy = -80.f; return 0; }
	const Cell& c = m.At(ix, iz);
	if (c.t == T_VOID || c.t == T_CHASM) { gy = -80.f; return 0; }
	gy = m.TopY(ix, iz);
	water = (c.t == T_WATER || c.t == T_LAVA) ? 1 : 0;
	return 1;
}

static int GustPlantable(const Map& m, int x, int z)
{
	if (!Map::In(x, z)) return 0;
	const Cell& c = m.At(x, z);
	if (c.t == T_VOID || c.t == T_CHASM || c.t == T_WATER || c.t == T_LAVA) return 0;
	if (c.t == T_ROCK || c.t == T_MOUNTAIN || c.t == T_DOOR) return 0;
	if (TerrainInfo(c.t).costFoot >= 99) return 0;
	return c.prop == PK_NONE;
}

void Game::SpawnGust()
{
	const BOOL home = (m_screen == SC_BASE && m_showBuilt);
	if (m_screen != SC_BATTLE && !home) return;
	Map& map = home ? m_showMap : m_b.map;
	int slot = -1;
	for (int i = 0; i < GUST_N; i++) if (!m_gust[i].on) { slot = i; break; }
	if (slot < 0) return;
	int th = Clampi(map.theme, 0, TH_COUNT - 1);
	const GustSpec& sp = kGust[th];
	int fx = 0, fz = 0, found = 0;
	float cx = m_camTarget.x, cz = m_camTarget.z;
	for (int n = 0; n < 32 && !found; n++) {
		int x = (int)floorf(cx) + m_rng.Range(-14, 14);
		int z = (int)floorf(cz) + m_rng.Range(-14, 14);
		if (!Map::In(x, z)) continue;
		int p = map.At(x, z).prop;
		if (p == sp.a || (sp.b >= 0 && p == sp.b)) { found = 1; fx = x; fz = z; }
	}
	int incoming = (!found || m_rng.Range(0, 99) < 48) ? 1 : 0;
	GustBit& g = m_gust[slot];
	memset(&g, 0, sizeof(g));
	g.on = 1;
	g.kind = th;
	g.prop = sp.prop;
	g.plant = 1;
	g.rest = sp.rest;
	g.sc = sp.sc;
	g.yaw = m_rng.F(0.f, 6.28318f);
	g.hx = g.hz = -1;
	if (!incoming) {
		g.phase = 0;
		g.leave = 1;
		g.x = fx + 0.5f;
		g.z = fz + 0.5f;
		g.y = map.TopY(fx, fz);
		g.hx = fx;
		g.hz = fz;
		if (home) {
			g.leave = 0;
			g.plant = 0;
			return;
		}
		map.At(fx, fz).prop = PK_NONE;
		if (m_gustHN < GUST_HIDE) { m_gustHx[m_gustHN] = fx; m_gustHz[m_gustHN] = fz; m_gustHN++; }
		else {
			for (int i = 1; i < GUST_HIDE; i++) { m_gustHx[i - 1] = m_gustHx[i]; m_gustHz[i - 1] = m_gustHz[i]; }
			m_gustHx[GUST_HIDE - 1] = fx;
			m_gustHz[GUST_HIDE - 1] = fz;
		}
		return;
	}
	float wx, wz, lift;
	WindField(m_time, cx, cz, wx, wz, lift, th);
	float mag = sqrtf(wx * wx + wz * wz);
	if (mag < 0.35f) { wx = 1.2f; wz = 0.4f; mag = 1.26f; }
	float side = m_rng.F(-6.f, 6.f);
	g.x = cx - wx / mag * m_rng.F(12.f, 16.f) + (-wz / mag) * side;
	g.z = cz - wz / mag * m_rng.F(12.f, 16.f) + (wx / mag) * side;
	g.vx = wx * 0.72f;
	g.vz = wz * 0.72f;
	g.spin = m_rng.F(-2.4f, 2.4f);
	g.phase = 1;
	float gy = 0.f; int water = 0;
	int solid = GustSolid(map, g.x, g.z, gy, water);
	int mode = m_rng.Range(0, 2);
	if (!solid) { g.y = m_rng.F(2.f, 6.f); g.vy = m_rng.F(-1.2f, 0.4f); g.phase = 5; g.noLand = 1; }
	else if (mode == 0) { g.y = gy - m_rng.F(1.2f, 3.5f); g.vy = m_rng.F(-0.4f, 0.8f); g.phase = 5; g.noLand = 1; }
	else if (mode == 1) { g.y = gy + 0.12f; g.vy = m_rng.F(-0.6f, -0.15f); }
	else { g.y = gy + m_rng.F(3.2f, 7.5f); g.vy = m_rng.F(-2.2f, -0.5f); }
	g.prevY = g.y;
}

void Game::TickGust(float dt)
{
	const BOOL home = (m_screen == SC_BASE && m_showBuilt);
	if ((m_screen != SC_BATTLE && !home) || dt <= 0.f) return;
	if (dt > 0.05f) dt = 0.05f;
	Map& map = home ? m_showMap : m_b.map;
	int wx = 0, hr = 0;
	if (home) HomeSky(wx, hr);
	else wx = TacWx(m_b.weather);
	(void)hr;
	BOOL wet = (wx == WX_RAIN || wx == WX_STORM);
	BOOL storm = (wx == WX_STORM);
	float burst = TacBurst(m_time);
	BOOL strong = burst > 0.35f;
	const TacClimate& clim = TacClimateRead();
	m_gustCool -= dt;
	if (m_gustCool <= 0.f) {
		float spd = clim.speed;
		float cool = 17.5f / (0.5f + spd * 0.105f);
		if (storm) cool *= 0.6f;
		else if (wet) cool *= 0.82f;
		else if (clim.gust > 0.55f || strong) cool *= 0.88f;
		cool *= m_rng.F(0.88f, 1.12f);
		if (cool < 2.2f) cool = 2.2f;
		m_gustCool = cool;
		SpawnGust();
	}
	if (wet || wx == WX_HAIL) {
		static float ripAcc = 0.f;
		ripAcc += dt;
		float every = 0.55f / (0.45f + clim.precip + clim.speed * 0.035f);
		if (every < 0.12f) every = 0.12f;
		if (ripAcc > every) {
			ripAcc = 0.f;
			int nRip = (clim.speed > 10.f) ? 3 : 2;
			for (int n = 0; n < nRip; n++) {
				int x = (int)floorf(m_camTarget.x) + m_rng.Range(-10, 10);
				int z = (int)floorf(m_camTarget.z) + m_rng.Range(-10, 10);
				if (!Map::In(x, z)) continue;
				int t = map.At(x, z).t;
				if (t != T_WATER && t != T_LAVA) continue;
				int s = m_ripHead % TAC_RIPN;
				float amp = (0.42f + clim.precip * 0.5f) * (0.75f + clim.speed * 0.04f);
				if (amp > 1.45f) amp = 1.45f;
				m_rip[s][0] = x + m_rng.F(0.15f, 0.85f);
				m_rip[s][1] = m_time;
				m_rip[s][2] = z + m_rng.F(0.15f, 0.85f);
				m_rip[s][3] = amp;
				m_ripHead++;
			}
		}
	}
	int th = Clampi(map.theme, 0, TH_COUNT - 1);
	for (int i = 0; i < GUST_N; i++) {
		GustBit& g = m_gust[i];
		if (!g.on || g.phase == 6) continue;
		g.t += dt;
		g.prevY = g.y;
		if (g.phase == 0) {
			g.yaw += dt * 0.4f;
			if (g.t < 0.62f) continue;
			float wxv, wzv, lift;
			WindField(m_time, g.x, g.z, wxv, wzv, lift, th);
			g.vx = wxv * 1.15f + m_rng.F(-0.4f, 0.4f);
			g.vz = wzv * 1.15f + m_rng.F(-0.4f, 0.4f);
			g.vy = 3.6f + lift * 0.25f;
			g.spin = m_rng.F(-3.5f, 3.5f);
			g.phase = 1;
			g.t = 0.f;
			continue;
		}
		float wxv, wzv, lift;
		WindField(m_time, g.x, g.z, wxv, wzv, lift, g.kind);
		if (g.phase == 1 || g.phase == 5) {
			g.vx += wxv * dt * 0.55f;
			g.vz += wzv * dt * 0.55f;
			g.vy += (-9.4f + lift * 0.15f) * dt;
		}
		if (g.phase == 4) {
			g.vy = -0.72f;
			g.vx *= (1.f - dt * 1.8f);
			g.vz *= (1.f - dt * 1.8f);
		}
		if (g.phase == 2) {
			g.vx *= (1.f - dt * 1.7f);
			g.vz *= (1.f - dt * 1.7f);
			g.vy = 0.f;
		}
		float prevX = g.x, prevZ = g.z;
		g.x += g.vx * dt;
		g.y += g.vy * dt;
		g.z += g.vz * dt;
		g.yaw += g.spin * dt;
		float dx = g.x - m_camTarget.x, dz = g.z - m_camTarget.z;
		if (g.leave && (dx * dx + dz * dz > 24.f * 24.f || g.y < -6.f)) { g.on = 0; continue; }
		if (g.phase == 5 && g.y < -28.f) { g.on = 0; continue; }
		if (g.phase == 3) {
			g.y = g.prevY;
			if (g.t > 2.3f) g.phase = 6;
			continue;
		}
		if (g.phase == 2) {
			float sp2 = g.vx * g.vx + g.vz * g.vz;
			if (sp2 > 0.08f) {
				float w = (g.prop == PK_ROCK || g.prop == PK_PILLAR || g.prop == PK_GRAVE) ? 0.42f : 0.28f;
				StampGroundDrag(prevX, prevZ, g.x, g.z, w, min(0.88f, 0.32f + sqrtf(sp2) * 0.25f), 0, home);
			}
		}
		const BOOL isRock = (g.prop == PK_ROCK || g.prop == PK_PILLAR || g.prop == PK_GRAVE);
		const BOOL isHard = isRock || (g.prop == PK_CRATE || g.prop == PK_BARREL || g.prop == PK_TREE || g.prop == PK_DEAD || g.prop == PK_PINE);
		auto hitReact = [&](float& ux, float& uz, float uy, float uface, Actor& uact, float* uflash, float* uhurt, BOOL allowHit) {
			float ddx = g.x - ux, ddz = g.z - uz;
			if (ddx * ddx + ddz * ddz > 0.82f) return false;
			if (fabsf(g.y - uy) > 1.6f) return false;
			g.hit = 1;
			float vlen = max(0.2f, sqrtf(g.vx * g.vx + g.vz * g.vz));
			float ix = g.vx / vlen, iz = g.vz / vlen;
			if (allowHit && uact.clip != CL_DEATH) {
				ActorPlay(uact, isRock ? CL_HIT_B : CL_HIT_A, 0, 0.06f);
				uact.recoil = max(uact.recoil, isRock ? 0.88f : (isHard ? 0.56f : 0.28f));
				uact.recoilX = ix;
				uact.recoilZ = iz;
				if (uflash) *uflash = max(*uflash, isRock ? 0.72f : 0.42f);
				if (uhurt) *uhurt = max(*uhurt, isRock ? 0.85f : 0.48f);
			}
			// 岩や木箱が当たったら欠けて破片を飛ばす
			g.chip = min(0.82f, g.chip + (isRock ? 0.36f : 0.22f));
			int debKind = isRock ? 0 : 1;
			DWORD debTint = isRock ? RGBA8(138, 128, 118) : RGBA8(146, 108, 72);
			SpawnDebris(v3(g.x, g.y + 0.35f, g.z), v3(-g.vx * 0.4f, 2.2f, -g.vz * 0.4f), debKind, isRock ? 6 : 4, isRock ? 0.085f : 0.065f, debTint);
			Burst(v3(g.x, g.y + 0.35f, g.z), isRock ? 10 : 6, 2.8f, 0.08f, 0.42f, 0.85f, 0.8f, 0.72f, 0, 0, 6.f);
			if (!home && allowHit) TacSfx(TS_BLOCK);
			float sx = sinf(uface), cz = cosf(uface);
			int bx = (int)floorf(ux), bz = (int)floorf(uz);
			if (fabsf(sx) > fabsf(cz)) bx += (sx > 0.f ? 1 : -1);
			else bz += (cz > 0.f ? 1 : -1);
			float gy = 0.f; int water = 0;
			int solid = GustSolid(map, bx + 0.5f, bz + 0.5f, gy, water);
			g.x = bx + 0.5f; g.z = bz + 0.5f; g.y = solid ? gy + 0.02f : g.y;
			g.vx = -g.vx * 0.25f; g.vz = -g.vz * 0.25f; g.vy = isRock ? 1.4f : 0.6f; g.spin *= 0.45f; g.t = 0.f;
			if (!solid) { g.phase = 5; g.noLand = 1; g.vy = -1.4f; }
			else if (water) g.phase = 4;
			else {
				g.phase = 2;
				StampGroundDrag(ux, uz, g.x, g.z, 0.34f, 0.72f, 0, home);
			}
			return true;
		};
		if (!g.hit && (g.phase == 1 || g.phase == 2 || g.phase == 5)) {
			if (!home) {
				for (int u = 0; u < m_b.nUnits; u++) {
					Unit& un = m_b.u[u];
					if (!un.alive || un.hp <= 0) continue;
					BOOL canH = UnitPoseUp(m_act[u], un, m_dieT[u], m_dispHp[u]);
					if (hitReact(un.px, un.pz, un.py, un.face, m_act[u], &un.flash, &m_hurtT[u], canH)) break;
				}
			} else {
				for (int u = 0; u < m_showN; u++) {
					if (hitReact(m_showPos[u].x, m_showPos[u].z, m_showPos[u].y, 0.f, m_showAct[u], NULL, &m_showHurtT[u], TRUE)) break;
				}
			}
		}
		if (g.phase == 4) {
			if (g.t < 0.15f || fmodf(g.t, 0.22f) < dt) {
				int s = m_ripHead % TAC_RIPN;
				m_rip[s][0] = g.x; m_rip[s][1] = m_time; m_rip[s][2] = g.z; m_rip[s][3] = 1.35f;
				m_ripHead++;
			}
			if (g.t > 1.05f) { g.phase = 5; g.noLand = 1; g.vy = -2.4f; g.vx *= 0.3f; g.vz *= 0.3f; }
			continue;
		}
		if (g.leave || g.noLand || g.phase == 5 || g.phase == 3 || g.phase == 6) continue;
		float gy = 0.f; int water = 0;
		int solid = GustSolid(map, g.x, g.z, gy, water);
		if (!solid) {
			if (g.phase == 2 || g.y < 1.f) { g.phase = 5; g.noLand = 1; if (g.vy > -0.5f) g.vy = -1.6f; }
			continue;
		}
		if (g.phase == 2 && g.y > gy + 0.45f) { g.phase = 1; g.vy = -1.4f; continue; }
		if (g.y > gy + 0.05f) continue;
		g.y = gy + 0.02f;
		if (water) { g.phase = 4; g.t = 0.f; g.vy = -0.55f; g.vx *= 0.35f; g.vz *= 0.35f; continue; }
		if (g.phase == 2) {
			float sp = sqrtf(g.vx * g.vx + g.vz * g.vz);
			if (g.t > 0.85f || sp < 0.18f) {
				int ix = (int)floorf(g.x), iz = (int)floorf(g.z);
				if (!home && g.plant && GustPlantable(map, ix, iz)) {
					map.At(ix, iz).prop = (BYTE)g.prop;
					g.phase = 3; g.t = 0.f; g.x = ix + 0.5f; g.z = iz + 0.5f; g.vx = g.vz = 0.f;
				} else { g.phase = 5; g.noLand = 1; g.vy = -1.8f; }
			}
			continue;
		}
		int fromAbove = (g.prevY > gy + 0.55f) ? 1 : 0;
		if (fromAbove && g.bounces == 0) {
			g.chip = min(0.82f, g.chip + (isRock ? 0.28f : 0.16f));
			StampGroundRing(g.x, g.z, isRock ? 0.55f : 0.38f, 0.72f, 0, home);
			if (isHard) SpawnDebris(v3(g.x, gy + 0.15f, g.z), v3(g.vx * 0.3f, 2.4f, g.vz * 0.3f), isRock ? 0 : 1, isRock ? 5 : 3, 0.07f, isRock ? RGBA8(138, 128, 118) : RGBA8(146, 108, 72));
			g.phase = 2; g.t = 0.f; g.vy = 0.f; g.vx *= 0.42f; g.vz *= 0.42f; g.spin *= 0.5f;
			continue;
		}
		g.bounces++;
		g.chip = min(0.82f, g.chip + (isRock ? 0.2f : 0.12f));
		StampGroundRing(g.x, g.z, 0.36f, 0.52f, 0, home);
		g.vy = fabsf(g.vy) * g.rest;
		if (g.vy < 0.35f) g.vy = 0.35f;
		g.vx *= 0.7f; g.vz *= 0.7f;
		if (g.bounces >= 2) { g.phase = 5; g.noLand = 1; g.vy = -1.5f; g.vx *= 1.15f; g.vz *= 1.15f; }
	}
}

void Game::DrawGust()
{
	if (m_screen != SC_BATTLE && !(m_screen == SC_BASE && m_showBuilt)) return;
	float h[8];
	for (int i = 0; i < 8; i++) h[i] = 99999.f;
	for (int i = 0; i < m_gustHN && i < GUST_HIDE; i++) {
		h[i * 2] = m_gustHx[i] + 0.5f;
		h[i * 2 + 1] = m_gustHz[i] + 0.5f;
	}
	m_r.SetGustHide(h);
	for (int i = 0; i < GUST_N; i++) {
		const GustBit& g = m_gust[i];
		if (!g.on) continue;
		int th = Clampi(g.kind, 0, TH_COUNT - 1);
		const GustSpec& sp = kGust[th];
		float sc = g.sc;
		float lean = 0.f;
		if (g.phase == 0) lean = sinf(g.t * 14.f) * 0.08f + g.t * 0.55f;
		if (g.phase == 3) {
			float u = g.t / 2.3f; if (u > 1.f) u = 1.f;
			sc *= 0.06f + 0.94f * u * u;
		}
		if (g.phase == 4) { float k = 1.f - g.t * 0.22f; if (k < 0.45f) k = 0.45f; sc *= k; }
		M4 w = MMul(MMul(MMul(MScale(sc, sc, sc), MRotX(lean)), MRotY(g.yaw)), MTrans(g.x, g.y, g.z));
		DrawParams dp = {};
		dp.tint = 0xFFFFFFFFu;
		dp.emissive = sp.mat;
		dp.dissolve = g.chip;
		dp.sway = (g.phase == 0 || g.phase == 3 || g.phase == 6) ? 1.f : 0.f;
		dp.twoSided = 1;
		m_r.DrawStaticNamed(sp.mesh, w, dp);
	}
}

void Game::UpdateWeatherEvents(float dt)
{
	const BOOL home = (m_screen == SC_BASE && m_showBuilt);
	if (m_screen != SC_BATTLE && !home) return;
	TickGust(dt);
	Map& map = home ? m_showMap : m_b.map;
	int wx = 0, hr = 0;
	if (home) HomeSky(wx, hr);
	else wx = TacWx(m_b.weather);
	(void)hr;
	int theme = Clampi(map.theme, 0, TH_COUNT - 1);
	// 戦闘ステージ中の自然な天候・気候推移（雨 ⇔ 豪雨/雷雨 ⇔ 晴れ乾燥、雪⇔晴れ雪解け、降灰⇔陽炎⇔雨洗い流し、砂嵐⇔陽炎⇔晴れ等）
	if (!home && !TacHasVar(m_b, TAC_VAR_MIST) && !(m_seqCut && m_cutStage >= 1 && m_cutStage <= 3)
		&& theme != TH_SEABED && theme != TH_ORBIT && theme != TH_STATION) {
		m_wxShiftT -= dt;
		if (m_wxShiftT <= 0.f) {
			m_wxShiftT = m_rng.F(28.f, 48.f);
			float sr = m_rng.F(0.f, 1.f);
			int nextWx = wx;
			if (wx == WX_RAIN) {
				if (sr < 0.46f) nextWx = WX_STORM;
				else if (sr < 0.88f) nextWx = WX_CLEAR;
				else nextWx = WX_FOG;
			} else if (wx == WX_STORM) {
				if (sr < 0.56f) nextWx = WX_RAIN;
				else nextWx = WX_CLEAR;
			} else if (wx == WX_CLEAR) {
				if (theme == TH_SNOW) {
					if (sr < 0.56f) nextWx = WX_SNOW;
					else if (sr < 0.76f) nextWx = WX_HAIL;
				} else if (theme == TH_VOLCANO) {
					if (sr < 0.50f) nextWx = WX_ASH;
					else if (sr < 0.82f) nextWx = WX_HEAT;
					else if (sr < 0.94f) nextWx = WX_RAIN;
				} else if (theme == TH_DESERT || theme == TH_CANYON) {
					if (sr < 0.46f) nextWx = WX_HEAT;
					else if (sr < 0.84f) nextWx = WX_SAND;
				} else if (theme == TH_MARCHEN || theme == TH_HEAVEN) {
					if (sr < 0.50f) nextWx = WX_PETAL;
					else if (sr < 0.80f) nextWx = WX_RAIN;
				} else {
					if (sr < 0.52f) nextWx = WX_RAIN;
					else if (sr < 0.68f) nextWx = WX_STORM;
					else if (sr < 0.80f) nextWx = (theme == TH_FOREST || theme == TH_LANTERN) ? WX_PETAL : WX_FOG;
					else if (sr < 0.88f && TacHour(m_b.weather) == HR_NOON) nextWx = WX_HEAT;
				}
			} else if (wx == WX_SNOW) {
				if (sr < 0.48f) nextWx = WX_CLEAR;
				else if (sr < 0.76f) nextWx = WX_HAIL;
			} else if (wx == WX_HAIL) {
				if (sr < 0.46f) nextWx = (theme == TH_SNOW) ? WX_SNOW : WX_RAIN;
				else if (sr < 0.86f) nextWx = WX_CLEAR;
			} else if (wx == WX_ASH) {
				if (sr < 0.40f) nextWx = WX_HEAT;
				else if (sr < 0.72f) nextWx = WX_CLEAR;
				else nextWx = WX_RAIN;
			} else if (wx == WX_SAND) {
				if (sr < 0.46f) nextWx = WX_HEAT;
				else if (sr < 0.86f) nextWx = WX_CLEAR;
				else nextWx = WX_RAIN;
			} else if (wx == WX_HEAT) {
				if (sr < 0.44f) nextWx = WX_CLEAR;
				else if (sr < 0.74f) nextWx = (theme == TH_VOLCANO) ? WX_ASH : ((theme == TH_DESERT || theme == TH_CANYON) ? WX_SAND : WX_RAIN);
				else if (sr < 0.92f && theme != TH_DESERT) nextWx = WX_STORM;
			} else if (wx == WX_FOG) {
				if (sr < 0.48f) nextWx = WX_RAIN;
				else if (sr < 0.90f) nextWx = WX_CLEAR;
				else nextWx = WX_STORM;
			} else if (wx == WX_PETAL) {
				if (sr < 0.52f) nextWx = WX_CLEAR;
				else if (sr < 0.84f) nextWx = WX_RAIN;
			}
			if (nextWx != wx) {
				m_b.weather = TacPackSky(nextWx, TacHour(m_b.weather));
				wx = nextWx;
				VeilInvalidate();
				if (wx == WX_CLEAR) m_hailBurstT = 0.f;
				if (wx == WX_STORM) m_wxFlash = max(m_wxFlash, 0.34f);
				if (!m_demo) {
					auto wxTxId = [](int w) -> int {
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
					};
					DWORD wxCol = RGBA8(226, 236, 250);
					if (wx == WX_CLEAR) wxCol = RGBA8(255, 236, 168);
					else if (wx == WX_RAIN || wx == WX_STORM) wxCol = RGBA8(168, 214, 255);
					else if (wx == WX_SNOW || wx == WX_HAIL) wxCol = RGBA8(216, 240, 255);
					else if (wx == WX_ASH || wx == WX_HEAT) wxCol = RGBA8(255, 186, 136);
					else if (wx == WX_SAND) wxCol = RGBA8(238, 206, 142);
					wchar_t lg[96];
					swprintf_s(lg, L"%s: %s", TT(TX_HOME_WX), TT(wxTxId(wx)));
					AddLog(lg, wxCol);
				}
			}
		}
	}
	BOOL wet = (wx == WX_RAIN || wx == WX_STORM);
	BOOL storm = (wx == WX_STORM);

	// 稲妻フラッシュの減衰（速く、寒色で、見づらくならない強さに抑える）
	if (m_wxFlash > 0.f) m_wxFlash = max(0.f, m_wxFlash - dt * 3.6f);

	// 落雷から遅れて来る雷鳴（＝揺れ）。近いほど早く・強く。
	if (m_boltT > 0.f) {
		m_boltT -= dt;
		if (m_boltT <= 0.f) m_boltMag = 0.f;
	}

	// 地震。揺れを持続させ、足元から砂塵を巻き上げる。
	if (m_quakeT > 0.f) {
		m_quakeT -= dt;
		m_quakeAcc += dt * 28.f;
		int guard = 0;
		while (m_quakeAcc >= 1.f && guard < 5 && (int)m_parts.size() < 3700) {
			m_quakeAcc -= 1.f; guard++;
			float ang = m_rng.F(0.f, 6.2831853f);
			float rr = m_rng.F(2.f, 15.f);
			float x = m_camTarget.x + cosf(ang) * rr;
			float z = m_camTarget.z + sinf(ang) * rr;
			int ix = (int)floorf(x), iz = (int)floorf(z);
			if (!Map::In(ix, iz)) continue;
			const Cell& c = map.At(ix, iz);
			if (c.t == T_VOID || c.t == T_CHASM) continue;
			float gy = map.TopY(ix, iz);
			if (guard == 1 && m_rng.Range(0, 5) == 0) {
				SpawnDebris(v3(x, gy + 0.1f, z), v3(m_rng.F(-0.4f, 0.4f), m_rng.F(1.2f, 2.8f), m_rng.F(-0.4f, 0.4f)), 0, 2, 0.065f, RGBA8(130, 120, 110));
				StampGroundRing(x, z, 0.45f, 0.48f, 0, home);
			}
			Particle q = {};
			q.p = v3(x, gy + m_rng.F(0.02f, 0.12f), z);
			q.v = v3(m_rng.F(-0.5f, 0.5f), m_rng.F(0.5f, 1.6f), m_rng.F(-0.5f, 0.5f));
			q.life = q.max = m_rng.F(0.7f, 1.5f);
			q.size = m_rng.F(0.05f, 0.1f); q.size1 = q.size * 2.2f;
			if (theme == TH_VOLCANO) { q.r = 0.5f; q.g = 0.32f; q.b = 0.22f; }
			else if (theme == TH_DESERT || theme == TH_CANYON) { q.r = 0.78f; q.g = 0.66f; q.b = 0.42f; }
			else { q.r = 0.62f; q.g = 0.6f; q.b = 0.58f; }
			q.a = 0.5f; q.shape = 0; q.add = 0; q.grav = -0.4f; q.drag = 0.9f; q.wxHit = 0;
			m_parts.push_back(q);
		}
		if (!home && m_quakeMag > 0.38f && m_rng.Range(0, 14) == 0 && m_b.nUnits > 0) {
			int ui = m_rng.Range(0, m_b.nUnits - 1);
			const Unit& un = m_b.u[ui];
			if (un.alive && un.hp > 0 && un.hover <= 0.05f && m_hurtT[ui] <= 0.f && UnitPoseUp(m_act[ui], un, m_dieT[ui], m_dispHp[ui])) {
				m_hurtT[ui] = 0.45f;
				m_act[ui].recoil = max(m_act[ui].recoil, 0.24f);
				m_act[ui].recoilX = m_rng.F(-1.f, 1.f);
				m_act[ui].recoilZ = m_rng.F(-1.f, 1.f);
				if (m_act[ui].clip == CL_IDLE || m_act[ui].clip == CL_2H_IDLE) ActorPlay(m_act[ui], CL_HIT_A, 0, 0.08f);
			}
		}
	}

	// にわか雹。既存の雹の粒を降らせ、跳ねて積もる処理はそのまま使う。
	if (m_hailBurstT > 0.f) {
		m_hailBurstT -= dt;
		float hrate = (QualityNow() == 4) ? 14.f : 34.f;
		m_hailAcc += dt * hrate;
		V3 eye = m_eye;
		V3 fwd = m_camTarget - eye; float fl = Len(fwd);
		fwd = fl > 0.2f ? fwd * (1.f / fl) : v3(0, 0, 1);
		V3 side = Cross(v3(0, 1, 0), fwd);
		side = (Len(side) < 0.2f) ? v3(1, 0, 0) : Norm(side);
		int guard = 0;
		while (m_hailAcc >= 1.f && guard < 6 && (int)m_parts.size() < 3400) {
			m_hailAcc -= 1.f; guard++;
			float along = m_rng.F(3.4f, 15.f), lat = m_rng.F(-9.f, 9.f), up = m_rng.F(1.f, 6.5f);
			V3 p = eye + fwd * along + side * lat + v3(0, up, 0);
			int ix = (int)floorf(p.x), iz = (int)floorf(p.z);
			if (Map::In(ix, iz)) { float gy = map.StandY(ix, iz); if (p.y < gy + 1.4f) p.y = gy + m_rng.F(3.f, 8.5f); }
			Particle q = {};
			q.p = p; q.a = 1; q.add = 1; q.nHit = 0;
			q.v = v3(m_rng.F(-0.2f, 0.2f), m_rng.F(-18.f, -13.f), m_rng.F(-0.2f, 0.2f));
			q.life = q.max = 1.4f;
			q.size = 0.06f; q.size1 = 0.05f;
			q.r = 0.9f; q.g = 0.95f; q.b = 1.f;
			q.shape = 7; q.grav = 22.f; q.drag = 0.05f; q.stretch = 0.02f; q.wxHit = 5;
			m_parts.push_back(q);
		}
	}

	// 次のイベント抽選
	m_wxEventT -= dt;
	if (m_wxEventT > 0.f) return;
	float base = 22.f;
	if (storm) base = 5.5f;
	else if (wx == WX_RAIN) base = 15.f;
	m_wxEventT = m_rng.F(base * 0.6f, base * 1.4f);

	BOOL quakeTheme = (theme == TH_VOLCANO || theme == TH_CANYON || theme == TH_RUINS || theme == TH_CITADEL);
	float r = m_rng.F(0.f, 1.f);

	auto trigBolt = [&]() {
		// 視界の前方・盤上の地点を選ぶ
		V3 eye = m_eye, fwd = m_camTarget - eye; float fl = Len(fwd);
		fwd = fl > 0.2f ? fwd * (1.f / fl) : v3(0, 0, 1);
		V3 side = Cross(v3(0, 1, 0), fwd); side = (Len(side) < 0.2f) ? v3(1, 0, 0) : Norm(side);
		V3 to = m_camTarget; BOOL found = FALSE;
		for (int t = 0; t < 8 && !found; t++) {
			float along = m_rng.F(4.f, 18.f), lat = m_rng.F(-12.f, 12.f);
			V3 p = m_camTarget + fwd * (along - 10.f) + side * lat;
			int ix = (int)floorf(p.x), iz = (int)floorf(p.z);
			if (!Map::In(ix, iz)) continue;
			const Cell& c = map.At(ix, iz);
			if (c.t == T_VOID || c.t == T_CHASM) continue;
			to = v3(ix + 0.5f, map.TopY(ix, iz), iz + 0.5f); found = TRUE;
		}
		float distToEye = Len(to - m_eye);
		float near01 = 1.f - min(1.f, distToEye / 36.f);
		float mag = 0.85f + near01 * 0.6f + (storm ? 0.25f : 0.f);
		LightningStrike(to, mag);
		m_wxFlash = max(m_wxFlash, 0.42f + near01 * 0.3f);
		// 雷鳴は距離に応じて遅れて届く
		m_boltT = 0.08f + distToEye * 0.045f;
		m_boltMag = max(m_boltMag, (0.3f + near01 * 0.55f) * (storm ? 1.1f : 0.85f));
	};
	auto trigHail = [&]() { m_hailBurstT = m_rng.F(2.5f, 5.5f); m_hailAcc = 0.f; };
	auto trigQuake = [&]() {
		m_quakeT = m_rng.F(1.6f, 3.6f);
		m_quakeMag = (theme == TH_VOLCANO) ? m_rng.F(0.5f, 0.75f) : m_rng.F(0.32f, 0.55f);
		m_quakeAcc = 0.f;
	};

	if (storm) {
		if (r < 0.72f) trigBolt();
		else trigHail();
	} else if (wx == WX_RAIN) {
		if (r < 0.42f) trigBolt();
		else if (r < 0.58f) trigHail();
		else if (quakeTheme && r < 0.74f) trigQuake();
	} else {
		if (quakeTheme && r < 0.5f) trigQuake();
	}
}

void Game::ElementFx(int el, int kind, V3 from, V3 to, BOOL big)
{
	float k = big ? 1.6f : 1.f;
	int n = (int)(26 * k);
	auto stampAt = [&](float rad, float strength, int mk) {
		V3 mp = (m_seqCut && m_cutStage >= 1 && m_cutStage <= 3) ? MXformPt(MInverse(CutSceneXform()), to) : to;
		StampGroundRing(mp.x, mp.z, rad, strength, mk, FALSE);
	};
	switch (el) {
	case EL_FIRE:
		for (int i = 0; i < (int)(16 * k); i++) {
			Particle q = {};
			q.p = to + v3(m_rng.F(-.62f, .62f), .05f, m_rng.F(-.62f, .62f));
			q.v = v3(m_rng.F(-.85f, .85f), m_rng.F(1.8f, 4.4f), m_rng.F(-.85f, .85f));
			q.life = q.max = m_rng.F(0.65f, 1.35f);
			q.size = .32f * k; q.size1 = .05f;
			q.r = 1; q.g = m_rng.F(.28f, .68f); q.b = .06f; q.a = 1;
			q.shape = 5; q.add = 1; q.grav = -0.6f; q.drag = .55f;
			m_parts.push_back(q);
		}
		Burst(to, n + 10, 3.6f * k, .14f, .92f, 1.f, .78f, .24f, 3, 1, -1.8f, .035f, 1.25f, .03f);
		Burst(to, (int)(12 * k), 1.8f * k, .26f * k, 1.05f, .18f, .15f, .15f, 0, 0, -1.3f, 0, 1.5f, .48f * k);
		Burst(to + v3(0, .06f, 0), 3, .18f, 1.35f * k, .52f, 1.f, .48f, .10f, 1, 1, 0, 0, 0, 2.25f * k);
		stampAt(0.95f * k, 0.85f, 1);
		break;
	case EL_ICE:
		Burst(to, n + 8, 3.8f * k, .24f * k, 1.0f, .68f, .90f, 1.f, 7, 1, 1.8f, 0, .52f, .05f);
		Burst(to, n / 2 + 8, 6.2f * k, .09f, .72f, .90f, .97f, 1.f, 3, 1, 3.8f, .055f, .55f);
		Burst(to + v3(0, .06f, 0), 3, .16f, 1.1f * k, .58f, .75f, .94f, 1.f, 1, 1, 0, 0, 0, 2.1f * k);
		SpawnDebris(to + v3(0, .2f, 0), v3(0, 2.5f * k, 0), 2, big ? 10 : 6, 0.085f * k, RGBA8(186, 236, 255));
		stampAt(0.95f * k, 0.82f, 3);
		break;
	case EL_THUNDER:
		for (int bolt = 0; bolt < (big ? 5 : 3); bolt++) {
			float ox = m_rng.F(-.82f, .82f), oz = m_rng.F(-.82f, .82f);
			for (int s = 0; s < 9; s++) {
				Particle q = {};
				float y = 6.0f - s * .68f;
				q.p = to + v3(ox + m_rng.F(-.24f, .24f), y, oz + m_rng.F(-.24f, .24f));
				q.v = v3(0, -6.8f, 0);
				q.life = q.max = .20f + s * .02f;
				q.size = .26f; q.size1 = .08f;
				q.r = .86f; q.g = .95f; q.b = 1.f; q.a = 1;
				q.shape = 6; q.add = 1; q.stretch = .045f; q.drag = 0;
				m_parts.push_back(q);
			}
		}
		Burst(to + v3(0, .08f, 0), 4, .14f, 1.6f * k, .28f, .88f, .96f, 1.f, 1, 1, 0, 0, 0, 2.65f * k);
		Burst(to, n + 12, 8.2f * k, .09f, .42f, 1.f, 1.f, .78f, 3, 1, 1.f, .03f, .32f);
		SpawnDebris(to + v3(0, .1f, 0), v3(0, 2.6f, 0), 0, big ? 7 : 4, 0.065f * k, RGBA8(75, 72, 70));
		stampAt(0.9f * k, 0.88f, 1);
		m_flashWhite = max(m_flashWhite, big ? .75f : .4f);
		m_shake = max(m_shake, big ? .7f : .35f);
		break;
	case EL_HOLY:
		Burst(to, n + 10, 2.6f * k, .19f, 1.32f, 1.f, .96f, .74f, 2, 1, -2.6f, 0, 1.15f);
		Burst(to + v3(0, .2f, 0), (int)(14 * k), 2.0f * k, .15f, 1.45f, 1.f, .98f, .88f, 8, 1, -0.45f, 4.f, .95f, .09f);
		for (int i = 0; i < 5; i++) Burst(to + v3(0, i * .36f, 0), 1, 0, .44f, .72f + i * .14f, 1.f, .95f, .66f, 1, 1, 0, 0, 0, 1.75f * k);
		break;
	case EL_DARK:
		Burst(to, n + 8, 3.0f * k, .34f, 1.0f, .54f, .18f, .88f, 0, 1, -1.f, 0, .35f, .02f);
		Burst(to + v3(0, .08f, 0), 4, .1f, 1.7f * k, .65f, .72f, .24f, .98f, 1, 1, 0, 0, 0, .18f);
		Burst(to, (int)(16 * k), 4.2f * k, .12f, .62f, .96f, .38f, .92f, 3, 1, 0.4f, .035f, .25f);
		stampAt(0.85f * k, 0.72f, 1);
		break;
	case EL_WIND:
		for (int w = 0; w < 3; w++) {
			float r0 = (0.48f + w * 0.36f) * k;
			for (int i = 0; i < 12; i++) {
				float a = i * 6.28318f / 12.f + w * 0.45f;
				Particle q = {};
				q.p = to + v3(cosf(a) * r0, 0.16f + w * 0.38f, sinf(a) * r0);
				q.v = v3(-sinf(a) * 5.6f * k, 1.7f + w * 0.75f, cosf(a) * 5.6f * k);
				q.life = q.max = 0.48f; q.size = 0.25f * k; q.size1 = 0.05f;
				q.r = 0.64f; q.g = 1.f; q.b = 0.80f; q.a = 0.92f;
				q.shape = 4; q.add = 1; q.stretch = 0.032f;
				m_parts.push_back(q);
			}
		}
		Burst(to, n + 6, 4.8f * k, .46f, .68f, .68f, 1.f, .80f, 4, 1, 0, 0, .28f);
		stampAt(0.85f * k, 0.55f, 0);
		break;
	case EL_EARTH:
		Burst(to, n + 10, 5.2f * k, .17f, 1.05f, .58f, .44f, .32f, 0, 0, 9.2f, 0, 1.3f);
		Burst(to, n / 2 + 6, 2.0f, .54f, .95f, .64f, .56f, .46f, 0, 0, -.3f, 0, .28f, 1.15f);
		Burst(to + v3(0, .06f, 0), 3, .1f, .95f * k, .48f, .92f, .76f, .48f, 1, 1, 0, 0, 0, 2.15f * k);
		SpawnDebris(to + v3(0, .15f, 0), v3(0, 3.6f * k, 0), 0, big ? 11 : 7, 0.10f * k, RGBA8(136, 114, 92));
		stampAt(1.1f * k, 0.9f, 0);
		break;
	case EL_POISON:
		Burst(to, n + 8, 2.2f * k, .23f, 1.2f, .56f, .95f, .30f, 1, 1, -1.6f, 0, .88f);
		Burst(to, n / 2 + 8, 1.5f * k, .17f, 1.38f, .74f, .32f, .94f, 0, 1, -1.1f, 0, .68f);
		stampAt(0.75f * k, 0.55f, 2);
		break;
	default:
		if (kind == SK_HEAL) {
			Burst(to, n + 10, 1.9f, .17f, 1.3f, .52f, 1.f, .68f, 2, 1, -2.6f, 0, 1.25f);
			for (int i = 0; i < 4; i++) Burst(to + v3(0, i * .28f, 0), 1, 0, .65f, .78f, .52f, 1.f, .76f, 1, 1, 0, 0, 0, 1.45f);
		} else if (kind == SK_BUFF) {
			Burst(to, n + 10, 1.9f, .17f, 1.3f, .52f, .84f, 1.f, 2, 1, -2.1f, 0, 1.25f);
			for (int i = 0; i < 4; i++) Burst(to + v3(0, i * .28f, 0), 1, 0, .54f, .84f, 1.f, .88f, .44f, 1, 1, 0, 0, 0, 1.22f);
		} else {
			Burst(to, n + 8, 5.8f * k, .085f, .42f, 1.f, .96f, .82f, 3, 1, 4.8f, .055f, .35f);
			Burst(to, 3, 0, 1.05f * k, .28f, 1.f, .98f, .92f, 4, 1, 0, 0, 0, 1.65f * k);
			Burst(to + v3(0, .06f, 0), 2, .1f, .75f * k, .32f, 1.f, .90f, .65f, 1, 1, 0, 0, 0, 1.55f * k);
		}
		break;
	}
	if (big && kind != SK_HEAL && kind != SK_BUFF && m_hitScreenT < 0.24f) {
		m_hitScreenT = m_hitScreenMax = 0.24f;
	}
	(void)from;
}

void Game::StrikeFx(int skill, int el, int kind, int atkStyle, V3 from, V3 to, BOOL big)
{
	float k = big ? 1.5f : 1.f;
	auto slash = [&](float yaw) {
		for (int i = 0; i < 7; i++) {
			Particle q = {};
			float a = yaw + (i - 3) * .22f;
			q.p = to + v3(sinf(a) * .15f, .35f + i * .02f, cosf(a) * .15f);
			q.v = v3(sinf(a) * 3.5f, .2f, cosf(a) * 3.5f);
			q.life = q.max = .28f; q.size = .34f * k; q.size1 = .08f;
			q.r = 1; q.g = .95f; q.b = .8f; q.a = 1; q.shape = 4; q.add = 1;
			m_parts.push_back(q);
		}
	};
	if (skill == SKL_THUNDER || skill == SKL_THUNDERFIELD || skill == SKL_SMITE || (el == EL_THUNDER && kind != SK_PHYS)) {
		ElementFx(EL_THUNDER, SK_MAGIC, from, to, big); return;
	}
	if (skill == SKL_METEOR || skill == SKL_APOC || skill == SKL_STORM || skill == SKL_GRAVITY) {
		if (m_seqCut && m_cutStage == 2 && m_cutKind == 0) {
			Burst(to, 6, 2.2f * k, .1f, .35f, 1.f, .5f, .15f, 1, 1, 1.5f, 0, .3f);
			return;
		}
		int rocks = (skill == SKL_STORM || skill == SKL_APOC) ? 4 : 2;
		for (int i = 0; i < rocks; i++) {
			Particle q = {};
			q.p = to + v3(m_rng.F(-1.4f, 1.4f), 5.5f + i * .6f, m_rng.F(-1.4f, 1.4f));
			q.v = v3(m_rng.F(-.3f, .3f), -7.f, m_rng.F(-.3f, .3f));
			q.life = q.max = .55f; q.size = (i == 0 ? .85f : .5f) * k; q.size1 = .2f;
			q.r = .4f; q.g = .28f; q.b = .16f; q.a = 1; q.shape = 0; q.add = 0; q.grav = 8.f;
			m_parts.push_back(q);
		}
		Burst(to, 14, 3.2f * k, .16f, .7f, .45f, .32f, .2f, 0, 0, 7.f, 0, .8f);
		if (skill != SKL_GRAVITY) ElementFx(EL_FIRE, SK_MAGIC, from, to, TRUE);
		else ElementFx(EL_EARTH, SK_PHYS, from, to, TRUE);
		Shake(skill == SKL_GRAVITY ? .35f : .55f);
		return;
	}
	if (skill == SKL_BLIZZARD || skill == SKL_FROSTFIELD || (skill == SKL_GRAVITY && el == EL_ICE)) {
		for (int i = 0; i < 16; i++) {
			Particle q = {};
			q.p = to + v3(m_rng.F(-1.6f, 1.6f), m_rng.F(1.5f, 3.5f), m_rng.F(-1.6f, 1.6f));
			q.v = v3(m_rng.F(-.4f, .4f), -2.5f, m_rng.F(-.4f, .4f));
			q.life = q.max = .8f; q.size = .16f; q.size1 = .04f;
			q.r = .75f; q.g = .9f; q.b = 1; q.a = 1; q.shape = 7; q.add = 1; q.grav = 3.f;
			m_parts.push_back(q);
		}
		ElementFx(EL_ICE, kind, from, to, big); return;
	}
	if (skill == SKL_DAGGERRAIN) {
		for (int i = 0; i < 8; i++) {
			Particle q = {};
			q.p = to + v3(m_rng.F(-1.1f, 1.1f), 3.4f, m_rng.F(-1.1f, 1.1f));
			q.v = v3(0, -9.f, 0);
			q.life = q.max = .32f; q.size = .1f; q.size1 = .04f;
			q.r = .75f; q.g = .8f; q.b = .9f; q.a = 1; q.shape = 3; q.add = 1; q.stretch = .04f;
			m_parts.push_back(q);
		}
		return;
	}
	if (skill == SKL_FIREBEAM || skill == SKL_ICEBEAM || skill == SKL_THUNDERBEAM || skill == SKL_ARROWLINE || skill == SKL_ARROWFAN) {
		V3 dir = to - from;
		float len = Len(dir);
		if (len < .2f) len = .2f;
		dir = dir * (1.f / len);
		int n = skill == SKL_THUNDERBEAM ? 8 : 6;
		for (int i = 0; i < n; i++) {
			Particle q = {};
			q.p = Lerp(from, to, (i + 1.f) / (n + 1.f));
			q.v = dir * (skill == SKL_THUNDERBEAM ? 10.f : 4.f);
			q.life = q.max = .2f; q.size = skill == SKL_THUNDERBEAM ? .2f : .12f; q.size1 = .05f;
			q.r = 1.f; q.g = .85f; q.b = .45f;
			if (skill == SKL_ICEBEAM) { q.r = .7f; q.g = .9f; q.b = 1.f; }
			else if (skill == SKL_THUNDERBEAM) { q.r = .85f; q.g = .92f; q.b = 1.f; }
			else if (skill == SKL_ARROWLINE || skill == SKL_ARROWFAN) { q.r = .9f; q.g = .86f; q.b = .6f; }
			q.a = 1; q.shape = skill == SKL_THUNDERBEAM ? 6 : 3; q.add = 1; q.stretch = .04f;
			m_parts.push_back(q);
		}
		if (skill == SKL_FIREBEAM || skill == SKL_ICEBEAM || skill == SKL_THUNDERBEAM)
			ElementFx(el, SK_MAGIC, from, to, big);
		return;
	}
	if (skill == SKL_RUIN || skill == SKL_DARKNESS) {
		for (int i = 0; i < 5; i++) {
			Particle q = {};
			q.p = to + v3(m_rng.F(-.4f, .4f), 2.8f - i * .35f, m_rng.F(-.4f, .4f));
			q.v = v3(0, -1.5f, 0);
			q.life = q.max = .4f; q.size = .35f; q.size1 = .1f;
			q.r = .35f; q.g = .12f; q.b = .45f; q.a = 1; q.shape = 1; q.add = 1;
			m_parts.push_back(q);
		}
		ElementFx(EL_DARK, SK_MAGIC, from, to, big); return;
	}
	if (skill == SKL_E_BREATH) { ElementFx(EL_FIRE, SK_MAGIC, from, to, TRUE); return; }
	if (skill == SKL_E_QUAKE || skill == SKL_EARTHREND || skill == SKL_COLOSSMASH) {
		ElementFx(EL_EARTH, SK_PHYS, from, to, TRUE); Shake(.4f); return;
	}
	if (skill == SKL_E_VENOM || skill == SKL_E_SPIT || skill == SKL_VENOMEDGE || skill == SKL_MIASMA || el == EL_POISON) {
		ElementFx(EL_POISON, kind, from, to, big); return;
	}
	if (skill == SKL_ARROWRAIN || skill == SKL_SHOWER || skill == SKL_SHINE) {
		for (int i = 0; i < 10; i++) {
			Particle q = {};
			q.p = to + v3(m_rng.F(-1.4f, 1.4f), 3.2f, m_rng.F(-1.4f, 1.4f));
			q.v = v3(0, -8.f, 0);
			q.life = q.max = .35f; q.size = .08f; q.size1 = .04f;
			q.r = .9f; q.g = .85f; q.b = .6f; q.a = 1; q.shape = 3; q.add = 1; q.stretch = .05f;
			m_parts.push_back(q);
		}
		return;
	}
	if (skill == SKL_WHIRL || skill == SKL_CLEAVE || skill == SKL_CRESCENT || skill == SKL_GRANDSLASH || atkStyle == AS_SPIN) {
		Burst(to, 3, .2f, .9f * k, .4f, 1, .95f, .85f, 1, 1, 0, 0, 0, 1.8f * k);
		slash(0); slash(2.1f); return;
	}
	if (skill == SKL_NOVA) { ElementFx(EL_HOLY, SK_MAGIC, from, to, TRUE); return; }
	if (kind == SK_HEAL || skill == SKL_HEAL || skill == SKL_HIGHHEAL || skill == SKL_HEALALL || skill == SKL_RENEW || skill == SKL_RAISE) {
		ElementFx(EL_NONE, SK_HEAL, from, to, big); return;
	}
	if (kind == SK_BUFF) { ElementFx(el == EL_NONE ? EL_HOLY : el, SK_BUFF, from, to, big); return; }
	if (kind == SK_MAGIC || atkStyle == AS_CAST) { ElementFx(el == EL_NONE ? EL_HOLY : el, SK_MAGIC, from, to, big); return; }
	if (atkStyle == AS_CHOP2 || skill == SKL_BASH || skill == SKL_POWER) {
		for (int i = 0; i < 6; i++) {
			Particle q = {};
			q.p = to + v3(m_rng.F(-.2f, .2f), 1.6f - i * .05f, m_rng.F(-.2f, .2f));
			q.v = v3(0, -4.f, 0);
			q.life = q.max = .22f; q.size = .4f; q.size1 = .08f;
			q.r = 1; q.g = .9f; q.b = .7f; q.a = 1; q.shape = 3; q.add = 1; q.stretch = .06f;
			m_parts.push_back(q);
		}
		Burst(to, 8, 3.f, .1f, .3f, .8f, .75f, .65f, 0, 0, 6.f, 0, .4f);
		return;
	}
	if (atkStyle == AS_STAB || skill == SKL_PIERCE || skill == SKL_ASSASSINATE || skill == SKL_STITCH) {
		V3 dir = Norm(to - from);
		for (int i = 0; i < 6; i++) {
			Particle q = {};
			q.p = Lerp(from, to, .3f + i * .1f);
			q.v = dir * 6.f;
			q.life = q.max = .16f; q.size = .12f; q.size1 = .04f;
			q.r = 1; q.g = .95f; q.b = .85f; q.a = 1; q.shape = 3; q.add = 1; q.stretch = .03f;
			m_parts.push_back(q);
		}
		return;
	}
	if (atkStyle == AS_SHOOT || atkStyle == AS_SHOOT1) {
		Burst(to, 12, 3.2f * k, .10f, .30f, 1, .92f, .65f, 3, 1, 1.2f, .04f);
		Burst(to, 2, 0, .65f * k, .24f, 1, .96f, .75f, 1, 1, 0, 0, 0, 1.25f * k);
		if (el != EL_NONE) ElementFx(el, SK_PHYS, from, to, FALSE);
		return;
	}
	if (atkStyle == AS_PUNCH) {
		Burst(to, 3, .15f, .85f * k, .28f, 1, .88f, .6f, 1, 1, 0, 0, 0, 1.65f * k);
		Burst(to, 14, 4.8f * k, .10f, .34f, 1, .82f, .55f, 0, 0, 2.5f, 0, .35f);
		SpawnDebris(to, Norm(to - from) * 2.5f, 0, 3, 0.055f, RGBA8(140, 130, 120));
		return;
	}
	if (atkStyle == AS_BITE) {
		Burst(to, 16, 3.2f * k, .14f, .38f, .95f, .24f, .18f, 0, 1, 1.4f, .02f, .25f);
		slash(atan2f(to.x - from.x, to.z - from.z) + 0.5f);
		slash(atan2f(to.x - from.x, to.z - from.z) - 0.5f);
		return;
	}
	slash(atan2f(to.x - from.x, to.z - from.z));
	Burst(to, 10, 3.6f * k, .09f, .28f, 1, .95f, .85f, 3, 1, 2.2f, .04f);
	if (el != EL_NONE) ElementFx(el, SK_PHYS, from, to, big);
}

// ============================================================ 拠点
void Game::RollMapSeed(int stage, BOOL force)
{
	stage = Clampi(stage, 1, TAC_STAGE_ABS);
	if (!force && m_mapSeed != 0 && m_mapSeedStage == stage) return;
	DWORD s = m_rng.Next() ^ GetTickCount() ^ (DWORD)(stage * 2654435761u) ^ (DWORD)(m_time * 1000.f);
	if (s == 0 || s == m_mapSeed) s ^= 0x9E3779B9u;
	if (s == 0) s = 1;
	m_mapSeed = s;
	m_mapSeedStage = stage;
	m_showBuilt = FALSE;
}

void Game::BuildShowcase()
{
	if (!m_loaded) return;
	int st = Clampi(m_save.stageSel, 1, TAC_STAGE_ABS);
	RollMapSeed(st, FALSE);
	if (m_r.HomeLandParked(st, m_themeSel, m_mapSeed)) {
		m_r.RestoreHomeLand();
		m_showTheme = m_themeSel;
		m_showBuilt = TRUE;
		m_showStage = st;
		if (m_loadLive && m_loadB > m_loadA) NoteLoad(m_loadA + (m_loadB - m_loadA) / 4);
	} else if (!m_showBuilt || m_showStage != st || m_showTheme != m_themeSel) {
		m_r.DropHomeLand();
		GenerateMap(m_showMap, st, m_mapSeed, m_themeSel);
		m_showTheme = m_themeSel;
		m_r.BuildTerrain(m_showMap);
		ResetGroundMarks(TRUE);
		m_showBuilt = TRUE;
		m_showStage = st;
		if (m_loadLive && m_loadB > m_loadA) NoteLoad(m_loadA + (m_loadB - m_loadA) / 4);
	}
	Actor prevEnv[MAX_PARTY] = {};
	BYTE prevEnvOk[MAX_PARTY] = {};
	int prevN = Clampi(m_showN, 0, MAX_PARTY);
	for (int i = 0; i < prevN; i++) {
		if (m_showAct[i].wetFrame != 0) {
			ActorCopyEnvSim(prevEnv[i], m_showAct[i]);
			prevEnvOk[i] = 1;
		}
	}
	m_showN = 0;
	int want = 0;
	for (int i = 0; i < MAX_PARTY; i++) {
		int r = m_save.party[i];
		if (r >= 0 && r < MAX_ROSTER && m_save.roster[r].used) want++;
	}
	int got = 0;
	const int spanA = m_loadA, spanB = m_loadB;
	const BOOL slicing = m_loadLive && spanB > spanA && want > 0;
	BYTE showUsed[MAPN][MAPN] = {};
	for (int i = 0; i < MAX_PARTY; i++) {
		int r = m_save.party[i];
		if (r < 0 || r >= MAX_ROSTER || !m_save.roster[r].used) continue;
		OmakeTacticsPumpInput();
		if (slicing) {
			m_loadA = spanA + (spanB - spanA) * got / want;
			m_loadB = spanA + (spanB - spanA) * (got + 1) / want;
		}
		ActorFromChar(m_showAct[m_showN], m_lib, m_r, m_save.roster[r]);
		if (m_showN < prevN && prevEnvOk[m_showN])
			ActorCopyEnvSim(m_showAct[m_showN], prevEnv[m_showN]);
		if (slicing) NoteLoad(m_loadB);
		got++;
		ActorPlay(m_showAct[m_showN], CL_IDLE, 1, 0);
		m_showAct[m_showN].t = m_rng.F(0, 2);
		int px = m_showMap.pStartX[i], pz = m_showMap.pStartZ[i];
		if (Map::In(px, pz) && showUsed[pz][px]) {
			int found = 0;
			for (int rad = 1; rad < MAPN && !found; rad++) {
				for (int dz = -rad; dz <= rad && !found; dz++) for (int dx = -rad; dx <= rad && !found; dx++) {
					if (max(abs(dx), abs(dz)) != rad) continue;
					int nx = px + dx, nz = pz + dz;
					if (!Map::In(nx, nz) || showUsed[nz][nx]) continue;
					const Cell& nc = m_showMap.At(nx, nz);
					int nL = CellLayN(nc);
					for (int L = 0; L < nL; L++) {
						int tr = LayerTr(nc, L);
						if (tr != T_VOID && tr != T_CHASM && TerrainInfo(tr).costFoot < 99) {
							px = nx; pz = nz; found = 1; break;
						}
					}
				}
			}
		}
		if (Map::In(px, pz)) showUsed[pz][px] = 1;
		m_showPos[m_showN] = v3(px + .5f, m_showMap.StandY(px, pz) + m_showAct[m_showN].hover, pz + .5f);
		m_showN++;
	}
	if (m_screen != SC_BATTLE) {
		V3 sc = v3(32, 0, 32);
		if (m_showN > 0) {
			sc = v3(0, 0, 0);
			for (int i = 0; i < m_showN; i++) sc = sc + m_showPos[i];
			sc = sc * (1.f / m_showN);
		} else {
			int sx = m_showMap.pStartX[0], sz = m_showMap.pStartZ[0];
			sc = v3(sx + .5f, m_showMap.StandY(sx, sz), sz + .5f);
		}
		m_camTarget = sc + v3(0, .8f, 0);
	}
	if (slicing) { m_loadA = spanA; m_loadB = spanB; }
}

void Game::DemoBegin()
{
	int n = 0;
	int cap = PartyCap();
	for (int i = 0; i < cap; i++) {
		int r = m_save.party[i];
		if (r >= 0 && r < MAX_ROSTER && m_save.roster[r].used) n++;
	}
	if (!n) { m_idleT = 0; return; }
	m_demoSave = m_save;
	int hi = StagePlayMax(m_save.stageCleared);
	m_demoStage = m_rng.Range(1, hi);
	m_demo = 1;
	m_demoT = 0;
	memset(m_gust, 0, sizeof(m_gust));
	m_gustHN = 0;
	m_gustCool = 2.5f;
	m_parts.clear();
	ClearRipples();
	memset(m_cover, 0, sizeof(m_cover));
	m_wxFlash = 0;
	m_demoAct = 0;
	m_demoTick = 0;
	m_demoStep = 0;
	m_demoPh = -1;
	m_click = FALSE;
	BeginStageLoad(m_demoStage, 0);
}

void Game::DemoLeave()
{
	if (m_demo == 0 || m_demo == 3) return;
	m_demo = 3;
	m_demoT = 0;
}

void Game::TickDemo(float dt)
{
	if (m_demo == 1) {
		if (m_stageGate) return;
		if (m_screen != SC_BATTLE) {
			m_save = m_demoSave;
			m_demo = 0;
			m_idleT = 0;
			return;
		}
		m_demo = 2;
		m_demoT = 0;
		m_demoAct = 0;
		m_demoPh = -1;
		m_navMode = TRUE;
	} else if (m_demo == 2) {
		m_demoT += dt;
	} else if (m_demo == 3) {
		m_demoT += dt;
		if (m_screen == SC_BATTLE && m_demoT >= 0.55f) {
			m_save = m_demoSave;
			m_click = FALSE;
			m_lDown = m_rDown = m_mDown = FALSE;
			EnterBase();
			m_idleT = 0;
		}
		if (m_demoT >= 1.20f) {
			m_demo = 0;
			m_idleT = 0;
		}
	}
}

void Game::DrawStageGate()
{
	if (!m_stageGate) return;
	float W = (float)m_w, H = (float)m_h;
	float wrapU = 1.f, burst = 0.f;
	if (m_stageGate == 1) wrapU = Smooth01(m_stageGateT / 0.52f);
	else if (m_stageGate == 3) burst = Smooth01(m_stageGateT / 0.62f);
	const int colN = 14, rowN = 8;
	float tw = W / (float)colN, th = H / (float)rowN;
	float cx = W * 0.5f, cy = H * 0.5f;
	float diag = sqrtf(cx * cx + cy * cy);
	if (diag < 1.f) diag = 1.f;
	for (int y = 0; y < rowN; y++) {
		for (int x = 0; x < colN; x++) {
			float ex = (x + 0.5f) * tw;
			float ey = (y + 0.5f) * th;
			float dx = ex - cx, dy = ey - cy;
			float dist = sqrtf(dx * dx + dy * dy);
			float delay = (dist / diag) * 0.42f;
			float k = Smooth01((wrapU - delay) / max(0.08f, 1.f - delay));
			if (k <= 0.01f) continue;
			unsigned h = (unsigned)(x * 197 + y * 913 + 17);
			h ^= h << 13; h *= 1274126177u;
			float jitter = ((h >> 8) & 255) / 255.f;
			float fromS = 2.15f + jitter * 0.35f;
			float px = cx + dx * fromS, py = cy + dy * fromS;
			px = px + (ex - px) * k;
			py = py + (ey - py) * k;
			float ang = atan2f(dy, dx);
			float fly = burst * (1.05f + jitter * 0.55f);
			px += cosf(ang) * fly * (220.f + jitter * 280.f);
			py += sinf(ang) * fly * (180.f + jitter * 240.f);
			float sc = (0.92f + 0.08f * k) * (1.f + fly * 0.45f);
			if (m_stageGate == 2) sc += 0.025f * sinf(m_time * 7.f + x * 0.7f + y * 0.5f);
			float bw = tw * sc + 1.2f, bh = th * sc + 1.2f;
			float x0 = px - bw * 0.5f, y0 = py - bh * 0.5f;
			int a = (int)(255.f * (1.f - Smooth01((burst - 0.12f) / 0.88f)));
			if (a < 8) continue;
			int shade = 10 + (int)(18.f * jitter);
			DWORD c0 = RGBA8(shade + 4, shade + 8, shade + 22, a);
			DWORD c1 = RGBA8(shade + 18, 12 + shade / 2, 40 + shade, a);
			m_r.HudRectGrad(x0, y0, bw, bh, c0, c1);
			int ea = (int)(a * (0.55f + 0.45f * k));
			m_r.HudRect(x0, y0, bw, 2.f, RGBA8(232, 196, 110, ea));
			m_r.HudRect(x0, y0 + bh - 2.f, bw, 2.f, RGBA8(186, 140, 72, ea * 3 / 4));
		}
	}
	if (m_stageGate == 2 || (m_stageGate == 1 && wrapU > 0.72f)) {
		int pct = 0;
		if (m_stageLoadNeed > 0) pct = m_stageLoadHave * 100 / m_stageLoadNeed;
		if (pct < 0) pct = 0;
		if (pct > 100) pct = 100;
		if (m_stageGate == 1) pct = 0;
		float fade = m_stageGate == 1 ? Smooth01((wrapU - 0.72f) / 0.28f) : (1.f - Smooth01(burst * 1.6f));
		int ta = (int)(255.f * fade);
		if (ta > 8) {
			wchar_t cap[64];
			StageCaption(m_stageLoadStage > 0 ? m_stageLoadStage : m_save.stageSel, cap, 64);
			m_r.HudText(cap, W * 0.5f, H * 0.40f, U(28), RGBA8(255, 230, 160, ta), 1, 1);
			wchar_t line[80];
			swprintf_s(line, L"%s  %d%%/100%%", TT(TX_MISC_LOADING), pct);
			m_r.HudText(line, W * 0.5f, H * 0.50f, U(18), RGBA8(230, 230, 240, ta), 1, 0);
			float bw = min(U(480.f), W * 0.56f);
			float bh = U(18);
			float bx = (W - bw) * 0.5f;
			float by = H * 0.56f;
			m_r.HudRect(bx, by, bw, bh, RGBA8(40, 28, 18, ta * 2 / 3));
			float fw = bw * (pct / 100.f);
			if (fw > 1.f) m_r.HudRect(bx, by, fw, bh, RGBA8(255, 214, 120, ta));
			m_r.HudRect(bx, by, bw, 2.f, RGBA8(232, 196, 110, ta * 3 / 4));
		}
	}
}

void Game::DrawDemoCurtain()
{
	if (m_stageGate) return;
	if (m_demo != 1 && m_demo != 3) return;
	float cover;
	BOOL out = m_demo == 3;
	if (!out) {
		float t = m_demoT;
		cover = t < 0.62f ? Smooth01(t / 0.62f) : Smooth01((1.25f - t) / 0.63f);
	} else {
		float t = m_demoT;
		cover = t < 0.55f ? Smooth01(t / 0.55f) : Smooth01((1.20f - t) / 0.65f);
	}
	if (cover <= 0.001f) return;
	float W = (float)m_w, H = (float)m_h;
	if (cover > 0.985f) {
		m_r.HudRect(0, 0, W, H, out ? RGBA8(28, 10, 8) : RGBA8(8, 12, 28));
		return;
	}
	// 入りは縦の刃が中央から閉じる。出は横の板が中央から閉じる。同じフェードにはしない。
	if (!out) {
		const int n = 18;
		float cw = W / (float)n;
		for (int i = 0; i < n; i++) {
			float u = (i + 0.5f) / (float)n;
			float lag = fabsf(u - 0.5f) * 0.55f;
			float k = Smooth01((cover - lag) / (1.f - lag));
			if (k <= 0.f) continue;
			float bh = H * 0.5f * k;
			float x = i * cw;
			m_r.HudRectGrad(x, 0, cw + 1.f, bh, RGBA8(6, 10, 24), RGBA8(36, 44, 82));
			m_r.HudRectGrad(x, H - bh, cw + 1.f, bh + 1.f, RGBA8(36, 44, 82), RGBA8(6, 10, 24));
			m_r.HudRect(x, bh - 2.f, cw + 1.f, 3.f, RGBA8(232, 196, 110));
			m_r.HudRect(x, H - bh - 1.f, cw + 1.f, 3.f, RGBA8(232, 196, 110));
		}
	} else {
		const int n = 12;
		float rh = H / (float)n;
		for (int i = 0; i < n; i++) {
			float u = (i + 0.5f) / (float)n;
			float lag = fabsf(u - 0.5f) * 0.45f;
			float k = Smooth01((cover - lag) / (1.f - lag));
			if (k <= 0.f) continue;
			float bw = W * 0.5f * k;
			float y = i * rh;
			m_r.HudRectGrad(0, y, bw, rh + 1.f, RGBA8(72, 28, 14), RGBA8(18, 8, 8));
			m_r.HudRectGrad(W - bw, y, bw + 1.f, rh + 1.f, RGBA8(18, 8, 8), RGBA8(72, 28, 14));
			m_r.HudRect(bw - 2.f, y, 3.f, rh + 1.f, RGBA8(220, 140, 70));
			m_r.HudRect(W - bw - 1.f, y, 3.f, rh + 1.f, RGBA8(220, 140, 70));
		}
	}
}

void Game::GoHomeFromBattle()
{
	if (m_screen != SC_BATTLE) return;
	QueueSuspend(2);
	Persist();
	m_menuConfirm = 0;
	EnterBase();
}

void Game::SyncPinnedMeshes()
{
	int ids[32];
	int n = 0;
	auto add = [&](const CharData& c, BOOL force) {
		if (!force && !c.used) return;
		if (CharKindOf(c) != CHAR_KIND_MESH) return;
		int p = CharMesh(c);
		for (int i = 0; i < n; i++) if (ids[i] == p) return;
		if (n < 32) ids[n++] = p;
	};
	if (m_screen == SC_CREATE) add(m_edit, TRUE);
	for (int i = 0; i < MAX_PARTY; i++) {
		int ri = m_save.party[i];
		if (ri >= 0 && ri < MAX_ROSTER) add(m_save.roster[ri], FALSE);
	}
	m_r.PinMeshes(ids, n);
}

void Game::EnterBase()
{
	SyncPinnedMeshes();
	m_r.LoadBattleCreatures(NULL, 0);
	m_importBind = 0;
	m_textFocus = 0;
	m_imeComp[0] = 0;
	m_screen = SC_BASE;
	m_mapLook = 0;
	m_homeUi = 1;
	m_shop = 0;
	m_shopFit = 0;
	m_shopHold = 0;
	m_sellAsk = 0; m_sellKind = 0; m_sellId = 0; m_sellN = 1; m_sellMax = 1; m_sellFresh = 1; m_sellGo = 0;
	ShopSerHide();
	m_partyBack = 0;
	m_shopBack = 0;
	m_focusId = ID_BASE_SORTIE;
	m_confirmDelete = 0;
	m_sortieAsk = 0;
	ProbeSuspend();
	for (int i = 0; i < Renderer::PORTRAIT_N; i++) m_portraitWant[i] = (i < MAX_ROSTER) ? i + 1 : 0;
	InvalidatePortraits();
	BuildShowcase();
	memset(m_gust, 0, sizeof(m_gust));
	m_gustHN = 0;
	m_gustCool = 2.5f;
	m_parts.clear();
	ClearRipples();
	memset(m_cover, 0, sizeof(m_cover));
	m_wxFlash = 0;
	m_zoomHold = FALSE;
	m_wheelSign = 0;
	m_camDistGoal = m_camDist = m_zoomDist = 12.f;
	m_camPitch = .5f;
	int young = PromoteLevel(1);
	int ycap = RosterCap();
	int ydirty = 0;
	for (int i = 0; i < ycap; i++) {
		CharData& yc = m_save.roster[i];
		if (yc.used && yc.jobDone == 0 && yc.lv < young) { yc.jobDone = 1; ydirty = 1; }
	}
	if (ydirty) Persist();
	if (BeginJobForce()) return;
	if (NextJobPending(0) < 0) m_jobRedo = 0;
	else if (m_jobRedo != 1) m_jobRedo = 1;
}

void Game::WarmHomeAvatars()
{
	if (m_avaLoadUnits < 1) return;
	int who[MAX_PARTY];
	int model[MAX_PARTY], ava[MAX_PARTY], cup[MAX_PARTY];
	int n = 0;
	for (int i = 0; i < MAX_PARTY && n < MAX_PARTY; i++) {
		int ri = m_save.party[i];
		if (ri < 0 || ri >= MAX_ROSTER || !m_save.roster[ri].used) continue;
		Actor tmp;
		ActorFromChar(tmp, m_lib, m_r, m_save.roster[ri]);
		if (tmp.avatar <= 0 || tmp.model < 0) continue;
		int seen = 0;
		for (int k = 0; k < n; k++) if (model[k] == tmp.model && ava[k] == tmp.avatar && cup[k] == tmp.bust) seen = 1;
		if (seen) continue;
		who[n] = ri;
		model[n] = tmp.model;
		ava[n] = tmp.avatar;
		cup[n] = tmp.bust;
		n++;
	}
	int pend = n > 0 ? m_r.CountPendingAvatars(n, model, ava, cup) : 0;
	OpenLoadSlice(m_avaLoadUnits);
	if (pend > 0) {
		DrawParams dp = {};
		M4 ident = MIdent();
		auto drawOne = [&](int i) {
			Actor tmp;
			ActorFromChar(tmp, m_lib, m_r, m_save.roster[who[i]]);
			if (tmp.avatar <= 0 || tmp.model < 0) return;
			if (!tmp.poseValid || tmp.poseFrame != m_r.m_frame)
				ActorPose(tmp, m_lib, m_r);
			m_r.DrawAvatar(tmp.model, tmp.avatar, tmp.bust, tmp.pose, ident, dp, NULL);
		};
		// 1回目は予約だけ。生成はフレームが進んでから。ここで済ませないと、ホームのあと別画面になる。
		for (int i = 0; i < n; i++) drawOne(i);
		for (int pass = 0; pass < 4; pass++) {
			OmakeTacticsPumpInput();
			pend = m_r.CountPendingAvatars(n, model, ava, cup);
			if (pend <= 0) break;
			m_r.m_frame++;
			m_r.BeginAvaBatch(pend);
			m_r.SetAvaBuildOnly(TRUE);
			for (int i = 0; i < n; i++) drawOne(i);
			m_r.SetAvaBuildOnly(FALSE);
		}
		m_r.m_avaLoading = m_r.CountPendingAvatars(n, model, ava, cup) > 0 ? 1 : 0;
	}
	CloseLoadSlice();
}

void Game::UpdateBase(float dt)
{
	if (m_screen == SC_BASE && m_mapLook) {
		float d = m_camYawGoal - m_camYaw;
		while (d > PI) d -= PI * 2.f;
		while (d < -PI) d += PI * 2.f;
		m_camYaw += d * Clampf(dt * 6.f, 0.f, 1.f);
	} else m_showYaw += dt * .08f;
	if (m_codex == 4) {
		if (m_monShown == -2) {
			for (size_t pi = 0; pi < m_parts.size(); ) {
				if (m_parts[pi].wxHit == 9) { m_parts[pi] = m_parts.back(); m_parts.pop_back(); }
				else ++pi;
			}
			memset(m_gust, 0, sizeof(m_gust));
			m_gustHN = 0;
			for (int di = 0; di < DEBRIS_N; di++) m_debris[di].on = 0;
		}
		float d = m_camYawGoal - m_camYaw;
		const float pi = 3.14159265f;
		while (d > pi) d -= pi * 2.f;
		while (d < -pi) d += pi * 2.f;
		m_camYaw += d * Clampf(dt * 6.f, 0.f, 1.f);
		if (!m_monDrag) m_monYaw += dt * 0.35f;
		EnsureMonPreview();
		if (m_monShown >= 0) ActorUpdate(m_monAct, dt);
	} else if (m_monShown != -2) {
		m_r.LoadBattleCreatures(NULL, 0);
		m_monShown = -2;
	}
	// キャラプレビュー(SC_CREATE)および敵一覧3Dプレビュー(m_codex==4)中は他編成キャラの翼羽ばたき・羽根放出を完全停止する
	if (m_screen != SC_CREATE && !(m_screen == SC_BASE && m_codex == 4)) {
		for (int i = 0; i < m_showN; i++) {
			Actor& a = m_showAct[i];
			ActorUpdate(a, dt);
			if (a.wings <= 0 || a.wingGrade <= 0 || a.wingTear > 0.2f) continue;
			float sp = a.flap > 0.5f ? 11.f : (a.hover > 0.f ? 5.2f : 2.2f);
			float prev = sinf(a.wingPh);
			a.wingPh += dt * sp;
			float now = sinf(a.wingPh);
			if (WingDownbeat(prev, now)) {
				float face = 0.f;
				if (m_showMap.nE > 0)
					face = atan2f((m_showMap.eStartX[0] + .5f) - m_showPos[i].x, (m_showMap.eStartZ[0] + .5f) - m_showPos[i].z);
				ShedFeathers(a, m_showPos[i], face, a.flap > 0.5f);
			}
		}
	}
	if (m_screen == SC_CREATE) {
		int st = Clampi(m_save.stageSel, 1, TAC_STAGE_ABS);
		if (!m_showBuilt || m_showStage != st) BuildShowcase();
		ActorUpdate(m_preview, dt);
		Actor& pv = m_preview;
		if (pv.wings <= 0 || !m_previewWing || m_previewGround) {
			for (size_t pi = 0; pi < m_parts.size(); ) {
				if (m_parts[pi].wxHit == 9) { m_parts[pi] = m_parts.back(); m_parts.pop_back(); }
				else ++pi;
			}
		}
		V3 pvBase = m_showBuilt ? PickScenicStageSpot(m_showMap) : v3(32.5f, 0.f, 32.5f);
		V3 pvPos = pvBase + v3(0.f, pv.hover, 0.f);
		const float pvFace = PI + m_previewYaw;
		if (pv.wings > 0 && m_previewWing && !m_previewGround && pv.clip == CL_DEATH && pv.t < 4.f) {
			if (pv.wingTear < 0.03f) {
				ShedFeathers(pv, pvPos, pvFace, TRUE);
				pv.wingTear = 0.03f;
				pv.hover = 0.f;
				pv.flap = 0.f;
			}
			pv.wingTear = min(1.f, pv.wingTear + dt * 1.35f);
		} else if (pv.wings > 0 && pv.clip == CL_SPAWN) {
			pv.wingTear = 1.f;
			pv.hover = 0.f;
			pv.flap = 0.f;
		} else if (pv.wingHop > 0.f) {
			float dur = 0.72f;
			float uHop = 1.f - pv.wingHop / dur;
			if (uHop < 0.f) uHop = 0.f;
			if (uHop > 1.f) uHop = 1.f;
			pv.hover = sinf(uHop * 3.14159265f) * 0.9f;
			pv.wingTear = 1.f - Clampf((uHop - 0.12f) / 0.5f, 0.f, 1.f);
			if (uHop > 0.28f) {
				pv.flap = 1.f;
				pv.wingPh += dt * 11.f;
			}
			pv.wingHop -= dt;
			if (pv.wingHop <= 0.f) {
				pv.wingHop = 0.f;
				pv.wingTear = 0.f;
				pv.hover = 0.35f;
				if (pv.clip != CL_WALK && pv.clip != CL_RUN) pv.flap = 0.f;
			}
		} else if (pv.wings > 0 && pv.wingGrade > 0 && m_previewWing && pv.wingTear <= 0.001f) {
			float sp = pv.flap > 0.5f ? 11.f : (pv.hover > 0.f ? 5.2f : 2.2f);
			float prev = sinf(pv.wingPh);
			pv.wingPh += dt * sp;
			float now = sinf(pv.wingPh);
			if (WingDownbeat(prev, now))
				ShedFeathers(pv, pvPos, pvFace, pv.flap > 0.5f);
		}
		AdvancePreviewMot();
	}
	if (m_zoomHold) ApplyZoomHold(dt);
	else m_camDist = Lerpf(m_camDist, m_camDistGoal, Clampf(dt * 5.f, 0, 1));
}

void Game::DrawShowcase3D()
{
	if (m_screen == SC_BASE && m_codex == 4) { DrawMonStage(); return; }
	m_r.SetTheme(m_showMap.theme);
	m_r.SetStageId(m_showStage);
	m_r.SetSceneShift(MIdent());
	m_r.SetFloodPlane(0.f, 0, 0.f);
	m_r.SetFieldGrade(0.f, 0.f, 0.f, 0.f);
	if (m_screen != SC_BATTLE && m_screen != SC_RESULT) {
		int st = Clampi(m_save.stageSel, 1, TAC_STAGE_ABS);
		if (!m_showBuilt || m_showStage != st) BuildShowcase();
	}
	Env e;
	ThemeEnv(m_showMap.theme, e);
	V3 c = v3(32, 0, 32);
	if (m_showN > 0) {
		c = v3(0, 0, 0);
		for (int i = 0; i < m_showN; i++) c = c + m_showPos[i];
		c = c * (1.f / m_showN);
	} else {
		int px = m_showMap.pStartX[0], pz = m_showMap.pStartZ[0];
		c = v3(px + .5f, m_showMap.StandY(px, pz), pz + .5f);
	}
	V3 target = c + v3(0, .8f, 0);
	float yaw = m_showYaw;
	if (m_screen == SC_BASE && m_mapLook) {
		yaw = m_camYaw;
		target.x = Clampf(target.x + m_camPan.x, 1.f, (float)MAPN - 2.f);
		target.z = Clampf(target.z + m_camPan.z, 1.f, (float)MAPN - 2.f);
		int lx = Clampi((int)floorf(target.x), 0, MAPN - 1);
		int lz = Clampi((int)floorf(target.z), 0, MAPN - 1);
		const Cell& lc = m_showMap.At(lx, lz);
		if (lc.t != T_VOID) {
			float curY = c.y + m_camPan.y;
			int bestL = 0;
			float bestDy = 1e9f;
			int nL = CellLayN(lc);
			for (int L = 0; L < nL; L++) {
				int tr = LayerTr(lc, L);
				if (TerrainInfo(tr).costFoot >= 99 && !TerrainInfo(tr).flyOk) continue;
				float dy = fabsf(m_showMap.WalkY(lx, lz, L) - curY);
				if (dy < bestDy) { bestDy = dy; bestL = L; }
			}
			m_cLayer = bestL;
			float wantOffY = m_showMap.WalkY(lx, lz, bestL) - c.y;
			m_camPan.y = Lerpf(m_camPan.y, wantOffY, Clampf(m_renderDt * 8.f, 0.f, 1.f));
		}
		target.y = c.y + m_camPan.y + .8f;
	}
	ApplyZoomHold();
	m_camTarget = target;
	SetupCamera(target, yaw, m_camPitch, m_camDist, .7f);
	{
		V3 camDir = v3(sinf(yaw) * cosf(m_camPitch), sinf(m_camPitch), cosf(yaw) * cosf(m_camPitch));
		m_r.SetCamFwd(-camDir.x, -camDir.y, -camDir.z);
		float fy = target.y;
		int lx = Clampi((int)floorf(target.x), 0, MAPN - 1);
		int lz = Clampi((int)floorf(target.z), 0, MAPN - 1);
		if (Map::In(lx, lz)) fy = m_showMap.WalkY(lx, lz, m_cLayer);
		m_r.SetCoverGhost(target.x, fy, target.z, target.x, fy, target.z, 1, 3.35f, fy, 1);
		if (m_screen == SC_BASE)
			m_r.SetFog(m_camDist * 1.4f, m_camDist * 4.2f + 18.f, .35f, e.fog);
		else
			m_r.SetFog(m_camDist * 1.6f, m_camDist * 5.5f, .3f, e.fog);
	}
	int shWx = WX_CLEAR, shHr = HR_NOON;
	HomeSky(shWx, shHr);
	if (m_screen == SC_BASE || m_screen == SC_PARTY || m_screen == SC_EVOLVE || m_screen == SC_RESULT) {
		if (shHr == HR_NIGHT || shHr == HR_MOON || shHr == HR_STAR) e.amb *= 0.92f;
		else if (shHr == HR_DEEP) e.amb *= 0.88f;
		else if (shHr == HR_ECLIPSE) e.amb *= 0.94f;
		else if (shHr == HR_DUSK || shHr == HR_DAWN) e.amb *= 0.97f;
		float sightXz[MAX_PARTY * 2];
		int sightN = 0;
		int sn = m_showN;
		if (sn > MAX_PARTY) sn = MAX_PARTY;
		if (sn < 0) sn = 0;
		for (int i = 0; i < sn && sightN < MAX_PARTY; i++) {
			sightXz[sightN * 2] = m_showPos[i].x;
			sightXz[sightN * 2 + 1] = m_showPos[i].z;
			sightN++;
		}
		if (sightN <= 0) {
			sightXz[0] = target.x;
			sightXz[1] = target.z;
			sightN = 1;
		}
		m_r.SetSight(sightXz, sightN, (float)TacSightTiles(TacPackSky(shWx, shHr)));
		static float s_homeRipT = 0.f;
		if (m_time - s_homeRipT > 0.72f) {
			s_homeRipT = m_time;
			for (int i = 0; i < sn; i++) {
				int ux = (int)floorf(m_showPos[i].x), uz = (int)floorf(m_showPos[i].z);
				if (Map::In(ux, uz) && m_showMap.At(ux, uz).t == T_WATER && m_showAct[i].hover <= 0.08f) {
					int s = m_ripHead % TAC_RIPN;
					m_rip[s][0] = m_showPos[i].x; m_rip[s][1] = m_time; m_rip[s][2] = m_showPos[i].z; m_rip[s][3] = 0.35f;
					m_ripHead++;
				}
			}
		}
	}
	m_r.SetAmbient(e.ambSky, e.ambGnd, e.amb, e.hard);
	m_r.SetLight(GameHourLightDir(e.light, shHr), target, 22.f);
	if (m_screen == SC_BASE && m_mapLook) {
		int lx = Clampi((int)floorf(target.x), 0, MAPN - 1);
		int lz = Clampi((int)floorf(target.z), 0, MAPN - 1);
		int fadeAbove = -1;
		{
			const Cell& cc = m_showMap.At(lx, lz);
			int n = CellLayN(cc);
			float y0 = m_showMap.WalkY(lx, lz, m_cLayer);
			for (int L = 0; L < n; L++) {
				if (L <= m_cLayer || !LayerOn(cc, L)) continue;
				if (m_showMap.WalkY(lx, lz, L) > y0 + 0.7f) { fadeAbove = m_cLayer; break; }
			}
		}
		float lookY = m_showMap.WalkY(lx, lz, m_cLayer);
		m_r.SetFadeAbove(fadeAbove, lx, lz, lookY);
	} else m_r.SetFadeAbove(-1);
	float faceYaw[MAX_PARTY];
	float fx = 32.f, fz = 32.f;
	if (m_showMap.nE > 0) { fx = m_showMap.eStartX[0] + .5f; fz = m_showMap.eStartZ[0] + .5f; }
	int showN = m_showN;
	if (showN > MAX_PARTY) showN = MAX_PARTY;
	if (showN < 0) showN = 0;
	for (int i = 0; i < showN; i++)
		faceYaw[i] = atan2f(fx - m_showPos[i].x, fz - m_showPos[i].z);
	for (int i = 0; i < showN; i++) {
		Actor& a = m_showAct[i];
		if (!a.poseValid || a.poseFrame != m_r.m_frame) ActorPose(a, m_lib, m_r);
	}
	m_r.BeginShadowPass();
	m_r.DrawTerrain();
	DrawParams dp;
	{
		int model[MAX_PARTY], ava[MAX_PARTY], cup[MAX_PARTY], n = 0;
		for (int i = 0; i < showN && n < MAX_PARTY; i++) {
			const Actor& a = m_showAct[i];
			if (a.avatar <= 0 || a.model < 0) continue;
			model[n] = a.model; ava[n] = a.avatar; cup[n] = a.bust; n++;
		}
		int pend = m_r.CountPendingAvatars(n, model, ava, cup);
		m_r.BeginAvaBatch(pend > 0 ? pend : 1);
	}
	M4 showW[MAX_PARTY];
	for (int i = 0; i < showN; i++)
		showW[i] = ActorWorld(m_showAct[i], m_showPos[i], faceYaw[i]);
	m_r.BeginInstBatch();
	for (int i = 0; i < showN; i++) {
		if (!m_r.InLight(m_showPos[i], 3.5f)) continue;
		Actor& a = m_showAct[i];
		if (!a.poseValid || a.poseFrame != m_r.m_frame) ActorPose(a, m_lib, m_r);
		ActorDraw(m_r, m_lib, a, showW[i], dp, m_time);
	}
	m_r.EndInstBatch();
	float refPlaneY = (m_screen == SC_BASE && m_mapLook) ? (c.y + m_camPan.y) : c.y;
	if ((m_screen == SC_BASE || m_screen == SC_PARTY || m_screen == SC_EVOLVE || m_screen == SC_RESULT)
		&& m_r.BeginReflectPass(refPlaneY, target)) {
		m_r.DrawTerrain();
		m_r.DrawSky(e.skyTop, e.skyBot, 0, 0);
		m_r.DrawWater();
		m_r.BeginInstBatch();
		for (int i = 0; i < showN; i++) {
			Actor& a = m_showAct[i];
			if (!a.poseValid || a.poseFrame != m_r.m_frame) ActorPose(a, m_lib, m_r);
			DrawParams rd;
			rd.rim = .35f;
			ActorDraw(m_r, m_lib, a, showW[i], rd, m_time);
		}
		m_r.EndInstBatch();
		m_r.EndReflectPass();
	}
	m_r.BeginMainPass();
	m_r.DrawTerrain();
	m_r.DrawSky(e.skyTop, e.skyBot, 0, 0);
	m_r.SetLiquidRipples(&m_rip[0][0], TAC_RIPN);
	m_r.DrawWater();
	m_r.DrawTerrainGhost();
	m_r.BeginInstBatch();
	for (int i = 0; i < showN; i++) {
		if (!m_r.InView(m_showPos[i], 3.5f)) continue;
		Actor& a = m_showAct[i];
		if (!a.poseValid || a.poseFrame != m_r.m_frame) ActorPose(a, m_lib, m_r);
		DrawParams d = dp;
		d.outline = .014f;
		d.rim = .38f;
		ActorDraw(m_r, m_lib, a, showW[i], d, m_time);
	}
	m_r.EndInstBatch();
	if (m_screen == SC_BATTLE || m_screen == SC_BASE || m_screen == SC_PARTY || m_screen == SC_EVOLVE || m_screen == SC_RESULT) {
		DrawDebris();
		m_r.DrawParticles(m_parts.data(), m_parts.size());
		DrawGust();
		if (shWx != WX_CLEAR || m_wetGlobal > 0.08f) m_r.DrawWxGpu();
	}
}

void Game::HomeSky(int& wx, int& hr) const
{
	int tw = WX_CLEAR, th = HR_NOON;
	if (m_showBuilt) TacRollSky(m_showMap.theme, m_mapSeed ? m_mapSeed : m_showMap.seed, tw, th);
	wx = m_homeWx >= 0 ? m_homeWx : tw;
	hr = m_homeHr >= 0 ? m_homeHr : th;
}

struct CodexHit {
	int skill, lv, mp, key;
	wchar_t how[160];
	wchar_t name[80];
};
static int s_codexSort;
static int CodexAreaCap(const ClassDef& cd)
{
	if (cd.tier < 3) return 0;
	int rad = cd.tier - 1;
	if (rad > 9) rad = 9;
	if (cd.group != G_HOLY && rad > 3) rad = 3;
	return rad;
}
static int CodexJobKey(int cls)
{
	const ClassDef& cd = ClassInfo(cls);
	if (TacHidClass(cls)) {
		int id = cls - (C_JOB0 + JobCount());
		if (id < 0) id = 0;
		if (id > 95) id = 95;
		int tier = cd.tier;
		if (tier < 0) tier = 0;
		if (tier > 30) tier = 30;
		return 9 * 100000 + tier * 1000 + 300 + id;
	}
	int g = cd.group;
	if (g < 0 || g >= G_COUNT) g = 0;
	int tier = cd.tier;
	if (tier < 0) tier = 0;
	if (tier > 12) tier = 12;
	int id = cls < 0 ? 0 : cls;
	if (id > 200) id = 200;
	return g * 100000 + tier * 1000 + id;
}
static int CodexLearnLv(int cls, int skill)
{
	const ClassDef& cd = ClassInfo(cls);
	int lv = 0;
	for (int k = 0; k < LEARN_N; k++)
		if (cd.learn[k].skill == skill && cd.learn[k].lv > 0) lv = cd.learn[k].lv;
	if (lv > 0) return lv;
	if (skill == SKL_RAISE && cd.group == G_HOLY) return 7;
	if (skill >= SKL_ART0 && skill < SKL_ARTN) {
		int g = (skill - SKL_ART0) / 26;
		int alv = (skill - SKL_ART0) % 26 + 7;
		if (cd.group == g && PaceRoleOfLv(alv) >= 0) return alv;
	}
	if (skill >= SKL_AREAHEAL0 && skill < SKL_FORM0) {
		int cap = CodexAreaCap(cd);
		if (cap >= 2 && (skill == SKL_AREAHEAL0 + (cap - 2) || skill == SKL_AREARAISE0 + (cap - 2)))
			return PromoteLevel(cd.tier - 1);
	}
	if (cd.magic && (cd.group == G_HOLY || cd.group == G_MAGIC) && cd.tier >= 2) {
		if (skill == SKL_FIRE || skill == SKL_BLIZZARD || skill == SKL_THUNDER || skill == SKL_HOLY
			|| skill == SKL_DARKNESS || skill == SKL_GRAVITY || skill == SKL_GALE || skill == SKL_MIASMA)
			return PromoteLevel(1);
	}
	if (skill == SKL_GALE && cd.magic && cd.group == G_MAGIC) return 5;
	if (!cd.magic && cd.tier >= 3 && skill >= SKL_ELFIRE && skill <= SKL_ELPOISON)
		return PromoteLevel(2);
	return 0;
}
static int CodexJobList(int* dst, int cap)
{
	struct E { int cls, g, tier; };
	E e[40];
	int n = 0;
	for (int c = 0; c < C_PLAYER_COUNT; c++) {
		if (n >= 40) break;
		const ClassDef& cd = ClassInfo(c);
		e[n].cls = c; e[n].g = cd.group < 0 ? 0 : cd.group; e[n].tier = cd.tier; n++;
	}
	int extra[2] = { C_GLADIATOR, C_SHADOW };
	for (int i = 0; i < 2 && n < 40; i++) {
		const ClassDef& cd = ClassInfo(extra[i]);
		e[n].cls = extra[i]; e[n].g = cd.group < 0 ? 0 : cd.group; e[n].tier = cd.tier; n++;
	}
	for (int i = 1; i < n; i++) {
		E v = e[i];
		int j = i;
		while (j > 0) {
			const E& p = e[j - 1];
			if (!(p.g > v.g || (p.g == v.g && (p.tier > v.tier || (p.tier == v.tier && p.cls > v.cls))))) break;
			e[j] = p;
			j--;
		}
		e[j] = v;
	}
	if (n > cap) n = cap;
	for (int i = 0; i < n; i++) dst[i] = e[i].cls;
	return n;
}
static void CodexFillHow(int skill, wchar_t* how, int howN, int* key, int* lv, const CharData* roster)
{
	how[0] = 0;
	*key = 0;
	*lv = 0;
	for (int c = 0; c < C_PLAYER_COUNT && how[0] == 0; c++) {
		int got = 0;
		const ClassDef& cd = ClassInfo(c);
		for (int k = 0; k < LEARN_N; k++) if (cd.learn[k].skill == skill && cd.learn[k].lv > 0) got = cd.learn[k].lv;
		if (got > 0) {
			swprintf_s(how, howN, L"%s  Lv%d", TT(cd.nameTx), got);
			*key = CodexJobKey(c);
			*lv = got;
		}
	}
	if (how[0] == 0 && skill >= SKL_ELFIRE && skill <= SKL_ELPOISON) {
		swprintf_s(how, howN, L"%s  Lv%d", LangPick14(L"物理職3次", L"Physical tier 3", L"Physique rang 3", L"Fisico grado 3", L"Físico grado 3", L"물리 3차", L"物理三职", L"جسدي رتبة 3", L"Физика 3", L"Physisch Rang 3", L"Físico grau 3", L"Fysiek rang 3", L"Fizyczny stopień 3", L"Fiziksel kademe 3"), PromoteLevel(2));
		*lv = PromoteLevel(2);
		*key = 800000 + skill;
	}
	if (how[0] == 0 && (skill == SKL_GALE || skill == SKL_MIASMA)) {
		swprintf_s(how, howN, L"%s  Lv%d", LangPick14(L"魔法・聖職2次", L"Caster tier 2", L"Lanceur rang 2", L"Lanciatore grado 2", L"Conjurador grado 2", L"마법·성직 2차", L"魔法·圣职二职", L"ساحر رتبة 2", L"Магия 2", L"Zauberer Rang 2", L"Mago grau 2", L"Magie rang 2", L"Mag stopień 2", L"Büyücü kademe 2"), PromoteLevel(1));
		*lv = PromoteLevel(1);
		*key = 700000 + skill;
	}
	if (skill == SKL_RAISE) {
		swprintf_s(how, howN, L"%s  Lv7", TT(TX_G_HOLY));
		*key = G_HOLY * 100000 + 7;
		*lv = 7;
	}
	if (IsFormSkill(skill)) {
		swprintf_s(how, howN, L"%s", TT(TX_SK_TAB_FORM));
		*key = 900000;
		*lv = skill - SKL_FORM0;
	}
	if (skill >= SKL_AREAHEAL0 && skill < SKL_FORM0) {
		int rad = SkillInfo(skill).area;
		int show = -1, showTier = 99;
		for (int c = 0; c <= C_SHADOW; c++) {
			const ClassDef& cd = ClassInfo(c);
			if (cd.group != G_HOLY || cd.tier < 3 || cd.tier - 1 < rad) continue;
			if (cd.tier < showTier) { showTier = cd.tier; show = c; }
		}
		for (int i = 0; i < JobCount(); i++) {
			int c = C_JOB0 + i;
			const ClassDef& cd = ClassInfo(c);
			if (cd.group != G_HOLY || cd.tier < 3 || cd.tier - 1 < rad) continue;
			if (cd.tier < showTier) { showTier = cd.tier; show = c; }
		}
		if (show >= 0) {
			const wchar_t* nm = ClassTitle(show);
			if (!nm) nm = TT(ClassInfo(show).nameTx);
			const wchar_t* more = rad <= 3 ? LangPick14(L"・他職も3まで", L", others to 3", L", autres jusqu'à 3", L", altri fino a 3", L", otros hasta 3", L", 다른 직업도 3까지", L"，其他职到3", L"، غيرهم حتى 3", L", прочие до 3", L", andere bis 3", L", outros até 3", L", anderen tot 3", L", inne do 3", L", diğerleri 3'e") : L"";
			swprintf_s(how, howN, L"%s  Lv%d%s", nm, PromoteLevel(showTier - 1), more);
			*key = CodexJobKey(show);
			*lv = PromoteLevel(showTier - 1);
		}
	}
	if (skill >= SKL_ART0 && skill < SKL_ARTN) {
		int k = skill - SKL_ART0;
		int g = k / 26;
		int alv = (k % 26) + 7;
		if (g < 0 || g >= G_COUNT) g = 0;
		swprintf_s(how, howN, L"%s  Lv%d", TT(TX_G_MELEE + g), alv);
		*key = g * 100000 + 80000 + alv;
		*lv = alv;
	}
	if (how[0] == 0) {
		int extra[2] = { C_GLADIATOR, C_SHADOW };
		for (int e = 0; e < 2 && how[0] == 0; e++) {
			const ClassDef& cd = ClassInfo(extra[e]);
			for (int k = 0; k < LEARN_N; k++) if (cd.learn[k].skill == skill && cd.learn[k].lv > 0) {
				swprintf_s(how, howN, L"%s  Lv%d", TT(cd.nameTx), cd.learn[k].lv);
				*key = CodexJobKey(extra[e]);
				*lv = cd.learn[k].lv;
				break;
			}
		}
	}
	for (int line = 0; line < TAC_RANK_LINES && how[0] == 0; line++) {
		for (int r = 0; r < TAC_RANK_N && how[0] == 0; r++) {
			int cls = C_PLAYER_COUNT + line * TAC_RANK_N + r;
			const ClassDef& cd = ClassInfo(cls);
			for (int k = 0; k < LEARN_N; k++) if (cd.learn[k].skill == skill && cd.learn[k].lv > 0) {
				swprintf_s(how, howN, L"%s  Lv%d", TT(cd.nameTx), cd.learn[k].lv);
				*key = CodexJobKey(cls);
				*lv = cd.learn[k].lv;
				break;
			}
		}
	}
	if (how[0] == 0) {
		int show = -1, showLv = 0, showTier = 99, more = 0;
		for (int i = 0; i < JobCount(); i++) {
			int cls = C_JOB0 + i;
			const ClassDef& cd = ClassInfo(cls);
			int lv = 0;
			for (int k = 0; k < LEARN_N; k++) if (cd.learn[k].skill == skill && cd.learn[k].lv > 0) lv = cd.learn[k].lv;
			if (lv <= 0) continue;
			more++;
			if (cd.tier < showTier || (cd.tier == showTier && (show < 0 || lv < showLv))) {
				showTier = cd.tier; show = cls; showLv = lv;
			}
		}
		if (show >= 0) {
			const wchar_t* nm = ClassTitle(show);
			if (!nm) nm = TT(ClassInfo(show).nameTx);
			const wchar_t* extra = more > 1 ? LangPick14(L"・他", L" +", L" +", L" +", L" +", L" 외", L"·其他", L" +", L" +", L" +", L" +", L" +", L" +", L" +") : L"";
			swprintf_s(how, howN, L"%s  Lv%d%s", nm, showLv, extra);
			*key = CodexJobKey(show);
			*lv = showLv;
		}
	}
	if (how[0] == 0 && roster && skill >= SKL_HID0) {
		int show = -1, showLv = 0, more = 0;
		for (int i = 0; i < TAC_HID_N; i++) {
			int cls = C_JOB0 + JobCount() + i;
			if (!RosterHoldsClass(roster, cls)) continue;
			int lv = CodexLearnLv(cls, skill);
			if (lv <= 0) continue;
			more++;
			if (show < 0 || lv < showLv) { show = cls; showLv = lv; }
		}
		if (show >= 0) {
			const wchar_t* nm = ClassTitle(show);
			if (!nm) nm = TT(ClassInfo(show).nameTx);
			const wchar_t* extra = more > 1 ? LangPick14(L"・他", L" +", L" +", L" +", L" +", L" 외", L"·其他", L" +", L" +", L" +", L" +", L" +", L" +", L" +") : L"";
			swprintf_s(how, howN, L"%s  Lv%d%s", nm, showLv, extra);
			*key = CodexJobKey(show);
			*lv = showLv;
		}
	}
}
static int CmpCodex(const void* pa, const void* pb)
{
	const CodexHit* a = (const CodexHit*)pa;
	const CodexHit* b = (const CodexHit*)pb;
	int c = 0;
	if (s_codexSort == 1) c = wcscmp(a->name, b->name);
	else if (s_codexSort == 2) c = (a->mp > b->mp) - (a->mp < b->mp);
	else if (s_codexSort == 3) c = (a->lv > b->lv) - (a->lv < b->lv);
	else c = (a->key > b->key) - (a->key < b->key);
	if (!c && s_codexSort != 3) c = (a->lv > b->lv) - (a->lv < b->lv);
	if (!c && s_codexSort != 1) c = wcscmp(a->name, b->name);
	if (!c) c = (a->skill > b->skill) - (a->skill < b->skill);
	return c;
}
static const wchar_t* CodexWord(int w)
{
	switch (w) {
	case 0: return LangPick14(L"職", L"Job", L"Classe", L"Classe", L"Clase", L"직업", L"职业", L"الوظيفة", L"Класс", L"Klasse", L"Classe", L"Klasse", L"Klasa", L"Sınıf");
	case 1: return LangPick14(L"すべて", L"All", L"Tous", L"Tutti", L"Todos", L"전체", L"全部", L"الكل", L"Все", L"Alle", L"Todos", L"Alles", L"Wszystkie", L"Tümü");
	case 2: return LangPick14(L"並び", L"Sort", L"Tri", L"Ordine", L"Orden", L"정렬", L"排序", L"الترتيب", L"Порядок", L"Sortierung", L"Ordem", L"Sortering", L"Kolejność", L"Sıra");
	case 3: return LangPick14(L"名前", L"Name", L"Nom", L"Nome", L"Nombre", L"이름", L"名称", L"الاسم", L"Имя", L"Name", L"Nome", L"Naam", L"Nazwa", L"Ad");
	default: return LangPick14(L"習得", L"Learned", L"Acquis", L"Appreso", L"Aprendido", L"습득", L"习得", L"الاكتساب", L"Изучение", L"Erlernt", L"Aprendido", L"Geleerd", L"Nauka", L"Öğrenim");
	}
}
static int SkillShapeBucket(const SkillDef& sd)
{
	if (sd.shape == SH_LINE) return 4;
	if (sd.shape == SH_FAN) return 5;
	if (sd.area >= 6) return 3;
	if (sd.area <= 0) return 1;
	return 2;
}
static int CodexFamJobs(int fam, int* dst, int cap, const CharData* roster)
{
	int n = 0;
	auto push = [&](int c) { if (n < cap) dst[n++] = c; };
	if (fam == 1) {
		for (int c = 0; c < C_PLAYER_COUNT; c++) push(c);
		push(C_GLADIATOR);
		push(C_SHADOW);
	} else if (fam == 2) {
		for (int c = C_PLAYER_COUNT; c < C_PLAYER_COUNT + TAC_RANK_LINES * TAC_RANK_N; c++) push(c);
	} else if (fam >= 3 && fam <= 10) {
		int want = fam - 3;
		for (int i = 0; i < JobCount(); i++) if (JobFamOf(C_JOB0 + i) == want) push(C_JOB0 + i);
		static const int kLine[8] = { 0, 4, 5, 2, 1, 4, 1, 3 };
		if (roster) {
			for (int i = 0; i < TAC_HID_N; i++) {
				int cls = C_JOB0 + JobCount() + i;
				if (JobLineOf(cls) != kLine[want]) continue;
				if (!RosterHoldsClass(roster, cls)) continue;
				push(cls);
			}
		}
	}
	return n;
}

static BOOL PreviewAlt(int style);
static void MonPreviewIn(int id, const Actor& a, int& style, BOOL& fly);

enum { FOE_LIST_MAX = 16384 };

static wchar_t FoldCh(wchar_t c)
{
	if (c >= L'A' && c <= L'Z') return (wchar_t)(c - L'A' + L'a');
	if (c == L'　') return L' ';
	return c;
}

static BOOL TextHas(const wchar_t* hay, const wchar_t* needle)
{
	if (!needle || !needle[0]) return TRUE;
	if (!hay) return FALSE;
	for (const wchar_t* s = hay; *s; s++) {
		const wchar_t* a = s;
		const wchar_t* b = needle;
		while (*a && *b && FoldCh(*a) == FoldCh(*b)) { a++; b++; }
		if (!*b) return TRUE;
	}
	return FALSE;
}

static int DebutLv(int stage)
{
	if (stage < 1) stage = 1;
	long long lv = 1 + ((long long)stage - 1) * 29 / 18;
	if (lv > TAC_ENEMY_LV_MAX) lv = TAC_ENEMY_LV_MAX;
	if (lv < 1) lv = 1;
	return (int)lv;
}

static void MonLvSpan(int id, int viewHi, int& lo, int& hi)
{
	const MonsterDef& md = MonsterInfo(id);
	int start = MonsterDebut(id);
	int end = md.maxStage > 0 ? md.maxStage : TAC_STAGE_MAX;
	if (viewHi < 1) viewHi = 1;
	if (end > viewHi) end = viewHi;
	if (end > TAC_STAGE_MAX) end = TAC_STAGE_MAX;
	if (start > end) start = end;
	lo = DebutLv(start);
	hi = DebutLv(end);
	if (hi < lo) hi = lo;
}

static void FmtMonLv(int id, int viewHi, wchar_t* out, int n)
{
	// 戦闘のレベル曲線はそのまま。一覧に出す数字だけ、今開いているステージ上限で切る。
	// 141–1107 は上限 999 のあいだ 141–999。下限が上限を超えたら範囲は出さない。
	const MonsterDef& md = MonsterInfo(id);
	int start = MonsterDebut(id);
	int end = md.maxStage > 0 ? md.maxStage : TAC_STAGE_MAX;
	if (end > TAC_STAGE_MAX) end = TAC_STAGE_MAX;
	if (start < 1) start = 1;
	int lo = DebutLv(start);
	int hi = DebutLv(end);
	int cap = viewHi > 0 ? viewHi : 1;
	if (lo > cap) {
		swprintf_s(out, n, L"%s", LangPick14(L"不明", L"Unknown", L"Inconnu", L"Sconosciuto", L"Desconocido", L"불명", L"不明", L"غير معروف", L"Неизвестно", L"Unbekannt", L"Desconhecido", L"Onbekend", L"Nieznany", L"Bilinmiyor"));
		return;
	}
	if (hi > cap) hi = cap;
	if (hi < lo) hi = lo;
	if (hi > lo && md.maxStage <= 0 && viewHi >= TAC_STAGE_MAX) swprintf_s(out, n, L"%d+", lo);
	else if (hi > lo) swprintf_s(out, n, L"%d–%d", lo, hi);
	else swprintf_s(out, n, L"%d", lo);
}

static void FmtAppearRange(int id, int cleared, wchar_t* out, int n)
{
	const MonsterDef& md = MonsterInfo(id);
	int lo = MonsterDebut(id);
	int view = StageFoeViewHi(cleared);
	int hi = md.maxStage > 0 ? md.maxStage : TAC_STAGE_MAX;
	if (hi > view) hi = view;
	if (hi > TAC_STAGE_MAX) hi = TAC_STAGE_MAX;
	if (hi < lo) hi = lo;
	wchar_t a[40], b[40];
	StageText(lo, a, 40);
	StageText(hi, b, 40);
	if (cleared >= TAC_STAGE_EX)
		swprintf_s(out, n, L"%s-%s / EX", a, b);
	else if (md.maxStage <= 0 && view >= TAC_STAGE_MAX && hi >= TAC_STAGE_MAX)
		swprintf_s(out, n, L"%s+", a);
	else if (hi <= lo)
		swprintf_s(out, n, L"%s", a);
	else
		swprintf_s(out, n, L"%s-%s", a, b);
}

static BOOL BandHasDebut(int band, int lo)
{
	static const int b0[8] = { 1, 1, 11, 21, 41, 61, 101, 201 };
	static const int b1[8] = { 99999, 10, 20, 40, 60, 100, 200, 99999 };
	if (band < 0) band = 0;
	if (band > 7) band = 7;
	return lo >= b0[band] && lo <= b1[band];
}

int Game::FoeList(int* out, int cap) const
{
	static int cache[FOE_LIST_MAX];
	static int cn = -1;
	static int cStage = -999999, cBand = -1, cSeen = -1, cGen = -1;
	static wchar_t cFind[24];
	int gen = MonsterListGen();
	BOOL same = cn >= 0 && cStage == m_save.stageCleared && cBand == m_monBand && cSeen == (m_monSeenOnly ? 1 : 0) && cGen == gen && wcscmp(cFind, m_monFind) == 0;
	if (!same) {
		int ids[FOE_LIST_MAX];
		int n = MonsterCatalog(ids, FOE_LIST_MAX);
		int w = 0;
		int view = StageFoeViewHi(m_save.stageCleared);
		for (int i = 0; i < n && w < FOE_LIST_MAX; i++) {
			int id = ids[i];
			if (MonsterDebut(id) > view) continue;
			BOOL known = MonsterKnown(id, m_save.stageCleared);
			if (m_monSeenOnly && !known) continue;
			if (m_monFind[0]) {
				if (!known) continue;
				BOOL hit = FALSE;
				for (int lang = 0; lang < 14; lang++) {
					if (TextHas(MonsterLabelAt(id, lang), m_monFind)) { hit = TRUE; break; }
				}
				if (!hit) continue;
			}
			int lo = 1, hi = 1;
			MonLvSpan(id, view, lo, hi);
			(void)hi;
			if (!BandHasDebut(m_monBand, lo)) continue;
			cache[w++] = id;
		}
		cn = w;
		cStage = m_save.stageCleared;
		cBand = m_monBand;
		cSeen = m_monSeenOnly ? 1 : 0;
		cGen = gen;
		wcscpy_s(cFind, m_monFind);
	}
	if (!out || cap <= 0) return cn < 0 ? 0 : cn;
	int w = cn < cap ? cn : cap;
	if (w > 0) memcpy(out, cache, (size_t)w * sizeof(int));
	return w;
}

void Game::EnsureMonPreview()
{
	SyncPinnedMeshes();
	static int ids[FOE_LIST_MAX];
	int n = FoeList(ids, FOE_LIST_MAX);
	if (n <= 0) {
		if (m_monShown != -1) {
			m_r.LoadBattleCreatures(NULL, 0);
			m_monShown = -1;
		}
		return;
	}
	BOOL in = FALSE;
	for (int i = 0; i < n; i++) if (ids[i] == m_monSel) in = TRUE;
	if (!in) m_monSel = ids[0];
	int id = m_monSel;
	if (!MonsterKnown(id, m_save.stageCleared)) {
		if (m_monShown != -1) {
			m_r.LoadBattleCreatures(NULL, 0);
			m_monShown = -1;
		}
		return;
	}
	if (m_monShown == id) return;
	const MonsterDef& md = MonsterInfo(id);
	CharData preview;
	if (MonsterPreviewChar(id, preview)) {
		m_r.LoadBattleCreatures(NULL, 0);
		ActorFromChar(m_monAct, m_lib, m_r, preview);
		m_monAct.wings = 0;
		m_monAct.hover = 0;
		m_monAct.legOk = 0;
		if (md.scale > 1.05f) {
			m_monAct.htScale = md.scale;
			float sc = m_monAct.scale > 0.02f ? m_monAct.scale : 1.f;
			m_monAct.height = 1.75f * sc * md.scale;
		}
	} else {
		if (md.look == LK_MESH && md.model >= 0) {
			int pack[1] = { md.model };
			m_r.LoadBattleCreatures(pack, 1);
		} else m_r.LoadBattleCreatures(NULL, 0);
		ActorFromMonster(m_monAct, m_lib, m_r, id, 0);
	}
	int style = 0;
	BOOL fly = FALSE;
	MonPreviewIn(id, m_monAct, style, fly);
	PlayShown(m_monAct, m_monMot, style, CL_IDLE, fly, FALSE, FALSE);
	m_monShown = id;
}

void Game::DrawMonStage()
{
	int st = Clampi(m_save.stageSel, 1, TAC_STAGE_ABS);
	if (!m_showBuilt || m_showStage != st) BuildShowcase();
	m_r.SetTheme(m_showMap.theme);
	m_r.SetStageId(m_showStage);
	m_r.SetSceneShift(MIdent());
	m_r.SetFloodPlane(0.f, 0, 0.f);
	m_r.SetFieldGrade(0.f, 0.f, 0.f, 0.f);
	EnsureMonPreview();
	Env e;
	ThemeEnv(m_showMap.theme, e);
	int monWx = WX_CLEAR, monHr = HR_NOON;
	HomeSky(monWx, monHr);
	if (monHr == HR_NIGHT || monHr == HR_MOON || monHr == HR_STAR) e.amb *= 0.94f;
	else if (monHr == HR_DEEP) e.amb *= 0.90f;
	else if (monHr == HR_ECLIPSE) e.amb *= 0.95f;
	V3 c = PickScenicStageSpot(m_showMap);
	float ht = m_monShown >= 0 ? m_monAct.height : 1.7f;
	if (ht < 0.4f) ht = 0.4f;
	float hover = (m_monShown >= 0) ? m_monAct.hover : 0.f;
	V3 target = c + v3(0, hover + ht * .46f, 0);
	float dist = Clampf(ht * 3.05f, 4.8f, 28.f);
	if (m_zoomHold) dist = Clampf(m_camDist, 3.2f, 34.f);
	float yaw = m_showYaw * 0.12f + m_camYaw;
	float pitch = Clampf(m_camPitch, 0.16f, 1.18f);
	// 左側の敵一覧UIパネルと被らないよう、画面右側のオープンスペース中央へ自然にフレーミングする
	V3 dir = v3(sinf(yaw) * cosf(pitch), sinf(pitch), cosf(yaw) * cosf(pitch));
	V3 right = Cross(v3(0, 1, 0), dir * -1.f);
	if (Len(right) < 0.01f) right = v3(1, 0, 0);
	else right = Norm(right);
	float asp = (float)m_w / (float)max(1, m_h);
	float tanH = tanf(0.64f * 0.5f);
	float paneL = min((float)m_w * 0.52f, U(24) + min(U(520.f), (float)m_w * .46f));
	float ndcX = (((paneL + (float)m_w) * 0.5f) / (float)max(1, m_w)) * 2.f - 1.f;
	V3 shift = right * (-ndcX * dist * tanH * asp);
	V3 eye = target + dir * dist + shift;
	float eyeGndY = c.y;
	int ex = (int)floorf(eye.x), ez = (int)floorf(eye.z);
	if (Map::In(ex, ez)) eyeGndY = max(eyeGndY, m_showMap.TopY(ex, ez));
	if (eye.y < eyeGndY + 0.34f) eye.y = eyeGndY + 0.34f;
	V3 look = target + shift;
	m_eye = eye;
	m_camTarget = c;
	M4 view = MLookAtLH(eye, look, v3(0, 1, 0));
	M4 proj = MPerspLH(.64f, asp, .1f, max(860.f, dist * 6.f));
	m_r.SetCamera(view, proj, eye, m_time);
	V3 camFwd = Norm(look - eye);
	m_r.SetCamFwd(camFwd.x, camFwd.y, camFwd.z);
	m_r.SetCamNear(max(0.3f, dist * 0.32f), max(0.8f, dist * 0.54f), 0.f);
	m_r.SetCoverGhost(c.x, c.y, c.z, c.x, c.y, c.z, 1, max(4.6f, ht * 1.8f), c.y, 1, c.y - 0.55f, c.y + 0.30f);
	m_r.SetSight(NULL, 0, 0.f);
	m_r.SetFog(max(34.f, dist * 3.8f), max(175.f, dist * 16.f), .11f, e.fog);
	m_r.SetAmbient(e.ambSky, e.ambGnd, max(e.amb, .50f), min(e.hard, .56f));
	V3 keyDir = Norm(v3(sinf(yaw + 0.55f) * 0.58f, 0.80f, cosf(yaw + 0.55f) * 0.58f));
	m_r.SetLight(Norm(Lerp(GameHourLightDir(e.light, monHr), keyDir, 0.62f)), c, max(12.f, ht * 3.8f));
	m_r.SetFadeAbove(-1);
	static float s_monRipT = 0.f;
	if (m_monShown >= 0 && m_time - s_monRipT > 0.65f) {
		s_monRipT = m_time;
		int mx = (int)floorf(c.x), mz = (int)floorf(c.z);
		if (Map::In(mx, mz) && m_showMap.At(mx, mz).t == T_WATER && hover <= 0.1f) {
			int s = m_ripHead % TAC_RIPN;
			m_rip[s][0] = c.x; m_rip[s][1] = m_time; m_rip[s][2] = c.z; m_rip[s][3] = Clampf(ht * 0.28f, 0.32f, 0.92f);
			m_ripHead++;
		}
	}
	DrawParams dp;
	V3 pos = c + v3(0, hover, 0);
	M4 monW = MIdent();
	if (m_monShown >= 0) {
		ActorPose(m_monAct, m_lib, m_r);
		monW = ActorWorld(m_monAct, pos, m_monYaw);
	}
	m_r.BeginShadowPass();
	m_r.DrawTerrain();
	m_r.BeginInstBatch();
	if (m_monShown >= 0) ActorDraw(m_r, m_lib, m_monAct, monW, dp, m_time);
	m_r.EndInstBatch();
	if (m_r.BeginReflectPass(c.y, target)) {
		m_r.DrawTerrain();
		m_r.DrawSky(e.skyTop, e.skyBot, 0, 0);
		m_r.DrawWater();
		m_r.BeginInstBatch();
		if (m_monShown >= 0) {
			DrawParams rd = dp;
			rd.rim = .38f;
			ActorDraw(m_r, m_lib, m_monAct, monW, rd, m_time);
		}
		m_r.EndInstBatch();
		m_r.EndReflectPass();
	}
	m_r.BeginMainPass();
	m_r.DrawTerrain();
	m_r.DrawSky(e.skyTop, e.skyBot, 0, 0);
	m_r.SetLiquidRipples(&m_rip[0][0], TAC_RIPN);
	m_r.DrawWater();
	m_r.BeginInstBatch();
	if (m_monShown >= 0) {
		DrawParams d = dp;
		d.outline = .014f;
		d.rim = .52f;
		ActorDraw(m_r, m_lib, m_monAct, monW, d, m_time);
	}
	m_r.EndInstBatch();
	{
		static Particle monParts[3600];
		int np = 0;
		V3 ray = target - eye;
		float rayLen = Len(ray);
		V3 rayDir = rayLen > 0.1f ? ray * (1.f / rayLen) : v3(0, 0, 1);
		float clearR2 = max(0.85f, ht * 0.65f);
		clearR2 *= clearR2;
		for (size_t i = 0; i < m_parts.size() && np < 3600; i++) {
			const Particle& q = m_parts[i];
			if (q.life <= 0.f || q.p.y < -20.f || q.wxHit == 9) continue;
			V3 rel = q.p - eye;
			float along = rel.x * rayDir.x + rel.y * rayDir.y + rel.z * rayDir.z;
			if (along > 0.f && along < rayLen + 0.45f) {
				V3 perp = rel - rayDir * along;
				if (perp.x * perp.x + perp.y * perp.y + perp.z * perp.z < clearR2) continue;
			}
			monParts[np++] = q;
		}
		if (np > 0) m_r.DrawParticles(monParts, np);
	}
	if (monWx != WX_CLEAR || m_wetGlobal > 0.08f) m_r.DrawWxGpu();
}

void Game::DrawMonCodex()
{
	static int ids[FOE_LIST_MAX];
	int view = StageFoeViewHi(m_save.stageCleared);
	static int nAllCache = -1, nAllView = -1, nAllGen = -1;
	int listGen = MonsterListGen();
	if (nAllView != view || nAllGen != listGen) {
		int nCat = MonsterCatalog(ids, FOE_LIST_MAX);
		int nAll = 0;
		for (int i = 0; i < nCat; i++) if (MonsterDebut(ids[i]) <= view) nAll++;
		nAllCache = nAll;
		nAllView = view;
		nAllGen = listGen;
	}
	int nAll = nAllCache;
	float x = U(24), y = U(24), w = min(U(520.f), (float)m_w * .46f), h = (float)m_h - U(108);
	Panel(x, y, w, h);
	const wchar_t* title = LangPick14(L"敵一覧", L"Foes", L"Ennemis", L"Nemici", L"Enemigos", L"적 목록", L"敌人一览", L"الأعداء", L"Враги", L"Gegner", L"Inimigos", L"Vijanden", L"Wrogowie", L"Düşmanlar");
	m_r.HudText(title, x + U(16), y + U(22), U(20), RGBA8(255, 226, 150), 0, 1);
	float fy = y + U(40);
	float bh = U(28);
	float gap = U(6);
	float clearW = U(36);
	float findW = w - U(32) - clearW - gap;
	float fx = x + U(16);
	BOOL foc = m_textFocus == 4;
	UiBtn findBtn = { ID_MON_FIND, fx, fy, findW, bh, 1, 0 };
	m_btns.push_back(findBtn);
	if (ClickIn(fx, fy, findW, bh) || m_activateId == ID_MON_FIND) {
		if (m_textFocus != 4) {
			m_textFocus = 4;
			m_textCaret = TacWLen(m_monFind);
			m_imeComp[0] = 0;
			m_textReload = 1;
		}
		m_activateId = -1;
	}
	BOOL nf = m_navMode && m_focusId == ID_MON_FIND;
	TacMarkBox(m_textBox, fx, fy, findW, bh);
	m_textPx = U(13);
	m_textPad = U(10);
	m_r.HudRect(fx, fy, findW, bh, foc ? RGBA8(40, 46, 80, 240) : RGBA8(20, 24, 44, 230));
	m_r.HudFrame(fx, fy, findW, bh, U(1.5f), foc || nf ? RGBA8(255, 230, 150) : RGBA8(120, 104, 74));
	wchar_t box[48];
	if (foc) TacCaretStr(box, 48, m_monFind, m_textCaret, m_imeComp, fmodf(m_time, 1.f) < .5f);
	else if (m_monFind[0]) wcsncpy_s(box, m_monFind, _TRUNCATE);
	else wcscpy_s(box, TT(TX_CDX_FIND));
	BOOL emptyHint = !foc && !m_monFind[0];
	m_r.HudText(box, fx + U(10), fy + bh * .5f, U(13), emptyHint ? RGBA8(140, 140, 150) : RGBA8(255, 255, 255), 0, 1);
	if (Btn(ID_MON_CLEAR, x + U(16) + findW + gap, fy, clearW, bh, L"×", m_monFind[0] != 0, FALSE, U(16))) {
		m_monFind[0] = 0;
		m_codexPage = 0;
		m_textFocus = 4;
		m_textCaret = 0;
		m_imeComp[0] = 0;
		m_textReload = 1;
	}
	fy += bh + gap;
	static const wchar_t* bandL[8] = { L"", L"Lv 1–10", L"Lv 11–20", L"Lv 21–40", L"Lv 41–60", L"Lv 61–100", L"Lv 101–200", L"Lv 201+" };
	int band = m_monBand;
	if (band < 0 || band > 7) band = 0;
	const wchar_t* bandName = band == 0
		? LangPick14(L"すべてのLv", L"Any level", L"Tout niveau", L"Ogni livello", L"Cualquier nivel", L"모든 레벨", L"全部等级", L"كل المستويات", L"Любой уровень", L"Jedes Level", L"Qualquer nível", L"Elk level", L"Każdy poziom", L"Tüm seviye")
		: bandL[band];
	float lvW = U(36);
	const wchar_t* seenW = LangPick14(L"見た敵", L"Seen", L"Vus", L"Visti", L"Vistos", L"본 적", L"见过", L"المشاهد", L"Виденные", L"Gesehen", L"Vistos", L"Gezien", L"Widziani", L"Görülen");
	float seenBtnW = min(U(96.f), max(U(64.f), w * 0.24f));
	float seenX = x + w - U(16) - seenBtnW;
	float lvNextX = min(x + U(16) + lvW + U(168), seenX - U(6) - lvW);
	if (lvNextX < x + U(16) + lvW + U(48)) lvNextX = x + U(16) + lvW + U(48);
	float bandSpan = max(U(36.f), lvNextX - (x + U(16) + lvW + U(12)));
	if (Btn(ID_MON_LVPREV, x + U(16), fy, lvW, bh, L"◀")) { m_monBand = (band + 7) % 8; m_codexPage = 0; }
	m_r.HudText(bandName, x + U(16) + lvW + U(6), fy + bh * .5f, FitTextPx(bandName, bandSpan, U(13), 1), RGBA8(255, 226, 150), 0, 1);
	if (Btn(ID_MON_LVNEXT, lvNextX, fy, lvW, bh, L"▶")) { m_monBand = (band + 1) % 8; m_codexPage = 0; }
	if (Btn(ID_MON_SEEN, seenX, fy, seenBtnW, bh, seenW, TRUE, m_monSeenOnly != 0, U(13))) {
		m_monSeenOnly = m_monSeenOnly ? 0 : 1;
		m_codexPage = 0;
	}
	int n = FoeList(ids, FOE_LIST_MAX);
	BOOL inList = FALSE;
	for (int i = 0; i < n; i++) if (ids[i] == m_monSel) inList = TRUE;
	if (!inList && n > 0) m_monSel = ids[0];
	wchar_t sub[64];
	swprintf_s(sub, L"%d / %d", n, nAll);
	m_r.HudText(sub, x + w - U(16), y + U(22), U(13), RGBA8(190, 200, 220), 2, 0);
	float listTop = fy + bh + U(8);
	float listBot = y + h - U(220);
	if (listBot < listTop + U(80)) listBot = listTop + U(80);
	int per = (int)((listBot - listTop) / U(28));
	if (per < 3) per = 3;
	int pages = max(1, (n + per - 1) / per);
	if (m_codexPage < 0) m_codexPage = 0;
	if (m_codexPage >= pages) m_codexPage = pages - 1;
	int a = m_codexPage * per, b = min(n, a + per);
	float yy = listTop;
	if (n < 1) {
		m_r.HudText(LangPick14(L"該当なし", L"No matches", L"Aucun", L"Nessuno", L"Ninguno", L"없음", L"没有符合的", L"لا يوجد", L"Нет совпадений", L"Keine Treffer", L"Nenhum", L"Geen", L"Brak", L"Yok"), x + U(24), yy + U(8), U(14), RGBA8(170, 176, 190), 0, 0);
	}
	for (int i = a; i < b; i++) {
		int id = ids[i];
		BOOL seen = MonsterKnown(id, m_save.stageCleared);
		BOOL on = id == m_monSel;
		if (on) m_r.HudRect(x + U(12), yy - U(4), w - U(24), U(26), RGBA8(70, 78, 120, 180));
		const wchar_t* nm = seen ? MonsterLabel(id) : L"？？？";
		m_r.HudText(nm, x + U(24), yy + U(8), FitTextPx(nm, w - U(150), U(15), 1), on ? RGBA8(255, 226, 150) : (seen ? RGBA8(236, 236, 244) : RGBA8(140, 146, 164)), 0, 1);
		wchar_t lv[24];
		FmtMonLv(id, view, lv, 24);
		m_r.HudText(lv, x + w - U(52), yy + U(8), U(12), seen ? RGBA8(180, 196, 220) : RGBA8(150, 166, 186), 2, 0);
		if (seen) {
			int kn = FoeKills(id);
			wchar_t ks[16];
			swprintf_s(ks, L"%d", kn);
			m_r.HudText(ks, x + w - U(16), yy + U(8), U(13), kn > 0 ? RGBA8(255, 214, 120) : RGBA8(140, 146, 164), 2, 0);
		}
		if (m_click && m_clickY >= listTop - U(2) && m_clickX >= x + U(12) && m_clickX < x + w - U(12) && m_clickY >= yy - U(4) && m_clickY < yy + U(22)) {
			m_monSel = id;
			m_click = FALSE;
		}
		yy += U(28);
	}
	float navY = listBot + U(4);
	float navH = U(30);
	float navW = min(U(88.f), (w - U(36)) * .28f);
	if (navW < U(56)) navW = U(56);
	wchar_t pg[32];
	swprintf_s(pg, L"%d / %d", m_codexPage + 1, pages);
	if (Btn(ID_CDX_PREV, x + U(12), navY, navW, navH, L"◀")) m_codexPage = (m_codexPage + pages - 1) % pages;
	if (Btn(ID_CDX_NEXT, x + w - U(12) - navW, navY, navW, navH, L"▶")) m_codexPage = (m_codexPage + 1) % pages;
	m_r.HudText(pg, x + w * .5f, navY + navH * .5f, U(13), RGBA8(210, 214, 224), 1, 1);
	float sy = navY + navH + U(10);
	float col = (w - U(36)) * .5f;
	if (n > 0 && MonsterKnown(m_monSel, m_save.stageCleared)) {
		int id = m_monSel;
		const MonsterDef& md = MonsterInfo(id);
		int lv = 1, stt[S_COUNT];
		MonsterPreview(id, &lv, stt);
		int lo = MonsterDebut(id);
		wchar_t line[320];
		const wchar_t* stageW = LangPick14(L"出現", L"Appears", L"Apparition", L"Compare", L"Aparece", L"출현", L"出现", L"الظهور", L"Появление", L"Erscheint", L"Aparece", L"Verschijnt", L"Pojawia się", L"Çıkış");
		wchar_t span[80];
		FmtAppearRange(id, m_save.stageCleared, span, 80);
		swprintf_s(line, L"%s %s  Lv%d", stageW, span, lv);
		m_r.HudText(line, x + U(16), sy, FitTextPx(line, w - U(32), U(13), 1), RGBA8(255, 226, 150), 0, 1);
		sy += U(18);
		static const int showS[] = { S_HP, S_MP, S_STR, S_DEF, S_MAG, S_RES, S_AGI, S_DEX, S_MOV, S_JMP };
		static const int showT[] = { TX_ST_HP, TX_ST_MP, TX_ST_STR, TX_ST_DEF, TX_ST_MAG, TX_ST_RES, TX_ST_AGI, TX_ST_DEX, TX_ST_MOV, TX_ST_JMP };
		for (int i = 0; i < 10; i++) {
			swprintf_s(line, L"%s %d", TT(showT[i]), stt[showS[i]]);
			m_r.HudText(line, x + U(16) + (i % 2) * col, sy + (i / 2) * U(16), FitTextPx(line, col - U(6), U(13), 0), RGBA8(230, 232, 240), 0, 0);
		}
		sy += U(16) * 5 + U(2);
		wchar_t wk[240];
		MonsterWeakText(id, wk, 240);
		swprintf_s(line, L"%s  %d-%d", wk, md.rMin, md.rMax);
		m_r.HudText(line, x + U(16), sy, FitTextPx(line, w - U(32), U(13), 0), RGBA8(210, 220, 235), 0, 0);
		sy += U(16);
		int kn = FoeKills(id);
		swprintf_s(line, L"%s %d    %s +%d%%", FoeSlainWord(), kn, FoeMasteryWord(), FoeMasteryPct(kn));
		m_r.HudText(line, x + U(16), sy, FitTextPx(line, w - U(32), U(13), 0), kn > 0 ? RGBA8(255, 214, 120) : RGBA8(170, 176, 190), 0, 0);
		sy += U(18);
		wchar_t held[360];
		MonsterHeldText(id, held, 360);
		if (held[0]) m_r.HudTextBox(held, x + U(16), sy, w - U(32), U(36), U(12), RGBA8(186, 214, 255));
	} else {
		m_r.HudText(L"？？？", x + U(16), sy, U(15), RGBA8(150, 156, 172), 0, 1);
		if (n > 0) {
			wchar_t lv[24];
			FmtMonLv(m_monSel, view, lv, 24);
			wchar_t line[48];
			swprintf_s(line, L"%s %s", TT(TX_MISC_LV), lv);
			m_r.HudText(line, x + U(16), sy + U(22), U(13), RGBA8(180, 196, 220), 0, 1);
		}
	}
	const wchar_t* hint = LangPick14(
		L"ドラッグで回転　右ドラッグ・Q/Eで見回す",
		L"Drag to turn. Right-drag or Q/E to look around.",
		L"Glisser pour tourner. Clic droit ou Q/E pour orbiter.",
		L"Trascina per ruotare. Destro o Q/E per girare.",
		L"Arrastra para girar. Derecho o Q/E para orbitar.",
		L"드래그로 회전. 우클릭·Q/E로 둘러보기.",
		L"拖动旋转。右拖或 Q/E 环视。",
		L"اسحب للدوران. الأيمن أو Q/E للنظر.",
		L"Тяните для вращения. ПКМ или Q/E — обзор.",
		L"Ziehen dreht. Rechts oder Q/E schaut herum.",
		L"Arraste para girar. Direito ou Q/E para orbitar.",
		L"Slepen draait. Rechts of Q/E kijkt rond.",
		L"Przeciągnij, by obrócić. Prawy lub Q/E — ogląd.",
		L"Sürükleyerek döndürün. Sağ veya Q/E ile bakın.");
	float hintX = x + w + ((float)m_w - (x + w)) * .5f;
	m_r.HudText(hint, hintX, U(28), U(13), RGBA8(230, 232, 238), 1, 0);
	if (n > 0 && MonsterKnown(m_monSel, m_save.stageCleared) && m_monShown == m_monSel) {
		int style = 0;
		BOOL fly = FALSE;
		MonPreviewIn(m_monSel, m_monAct, style, fly);
		float rightW = (float)m_w - (x + w);
		float by = (float)m_h - U(84);
		int hit = DrawMotRow(ID_MON_MOT0, hintX, by, rightW - U(24), m_monMot, PreviewAlt(style));
		if (hit >= 0) {
			m_monMot = hit;
			PlayShown(m_monAct, m_monMot, style, CL_IDLE, fly, FALSE, TRUE);
		}
	}
}

void Game::DrawCodexTabs()
{
	const wchar_t* labels[6] = {
		TT(TX_CDX_GROW), TT(TX_CDX_ALCH), TT(TX_CDX_SKILL),
		LangPick14(L"ジョブツリー", L"Job Tree", L"Arbre des classes", L"Albero classi", L"Árbol de clases", L"직업 트리", L"职业树", L"شجرة الوظائف", L"Дерево классов", L"Klassenbaum", L"Árvore de classes", L"Klassenboom", L"Drzewo klas", L"Sınıf ağacı"),
		LangPick14(L"敵", L"Foes", L"Ennemis", L"Nemici", L"Enemigos", L"적", L"敌人", L"أعداء", L"Враги", L"Gegner", L"Inimigos", L"Vijanden", L"Wrogowie", L"Düşman"),
		TT(TX_BASE_CLOSE)
	};
	const int ids[6] = { ID_CDX_GROW, ID_CDX_ALCH, ID_CDX_SKILL, ID_CDX_BRANCH, ID_MON_TAB, ID_BASE_CLOSE };
	float margin = U(16), gap = U(8), bh = U(34);
	float y = (float)m_h - bh - U(10);
	float span = (float)m_w - margin * 2.f;
	float bw = (span - gap * 5.f) / 6.f;
	if (bw < U(52)) bw = U(52);
	if (bw * 6.f + gap * 5.f > span) bw = (span - gap * 5.f) / 6.f;
	float x = margin;
	for (int i = 0; i < 6; i++) {
		BOOL on = (i == 0 && m_codex == 2) || (i == 1 && m_codex == 3) || (i == 2 && m_codex == 1) || (i == 3 && m_codex == 5) || (i == 4 && m_codex == 4);
		if (Btn(ids[i], x, y, bw, bh, labels[i], TRUE, on)) {
			if (i != 4 && m_textFocus == 4) m_textFocus = 0;
			if (i == 0) m_codex = 2;
			else if (i == 1) m_codex = 3;
			else if (i == 2) { m_codex = 1; m_codexPage = 0; }
			else if (i == 3) m_codex = 5;
			else if (i == 4) {
				if (m_codex != 4) m_codexPage = 0;
				m_codex = 4;
				m_textFocus = 4;
				m_textCaret = TacWLen(m_monFind);
				m_imeComp[0] = 0;
				m_textReload = 1;
			}
			else m_codex = 0;
		}
		x += bw + gap;
	}
}

// 11体目以降の編成拡張。そのステージをクリアしてから買える。10体までは従来どおり。
static int PartySlotStage(int cap);

void Game::DrawCodex()
{
	DrawCodexTabs();
	if (m_codex == 4) { DrawMonCodex(); return; }
	float tabTop = (float)m_h - U(34) - U(10);
	float x = U(30), y = U(16), w = (float)m_w - U(60);
	float h = tabTop - U(8) - y;
	if (h < U(80)) h = U(80);
	if (y + h > tabTop - U(6)) h = tabTop - U(6) - y;
	Panel(x, y, w, h);
	const wchar_t* title = m_codex == 5
		? LangPick14(L"ジョブツリー", L"Job Tree", L"Arbre des classes", L"Albero classi", L"Árbol de clases", L"직업 트리", L"职业树", L"شجرة الوظائف", L"Дерево классов", L"Klassenbaum", L"Árvore de classes", L"Klassenboom", L"Drzewo klas", L"Sınıf ağacı")
		: (m_codex == 2 ? TT(TX_CDX_GROW) : (m_codex == 3 ? TT(TX_CDX_ALCH) : TT(TX_CDX_SKILL)));
	m_r.HudText(title, x + w * .5f, y + U(28), U(22), RGBA8(255, 226, 150), 1, 1);
	float yy = y + U(58);
	if (m_codex == 1) {
		if (m_codexFam < 0 || m_codexFam > 10) m_codexFam = 0;
		if (m_codexSort < 0 || m_codexSort > 3) m_codexSort = 0;
		if (m_codexShape < 0 || m_codexShape > 5) m_codexShape = 0;
		int famJobs[240];
		int nFam = CodexFamJobs(m_codexFam, famJobs, 240, m_save.roster);
		if (m_codexFam == 0) {
			if (m_codexJob != 0 && m_codexJob != -1) m_codexJob = 0;
		} else if (m_codexJob > 0) {
			BOOL hit = FALSE;
			for (int i = 0; i < nFam; i++) if (famJobs[i] == m_codexJob) hit = TRUE;
			if (!hit) m_codexJob = 0;
		} else if (m_codexJob != 0) m_codexJob = 0;
		const wchar_t* famName = CodexWord(1);
		if (m_codexFam == 1) famName = LangPick14(L"初期", L"Base", L"Base", L"Base", L"Base", L"초기", L"初期", L"أساس", L"Начало", L"Basis", L"Base", L"Basis", L"Baza", L"Başlangıç");
		else if (m_codexFam == 2) famName = LangPick14(L"上位", L"High", L"Haut", L"Alto", L"Alto", L"상위", L"上位", L"عال", L"Высшие", L"Hoch", L"Alto", L"Hoog", L"Wyższe", L"Üst");
		else if (m_codexFam >= 3) famName = ClassName(LineParent(m_codexFam - 3));
		const wchar_t* sn = m_codexSort == 1 ? CodexWord(3) : (m_codexSort == 2 ? L"MP" : (m_codexSort == 3 ? CodexWord(4) : CodexWord(0)));
		float jw = min(U(460.f), (w - U(48)) * .56f);
		float sw = min(U(280.f), w - U(48) - jw - U(12));
		int df = Sel(ID_CDX_FAM, x + U(24), y + U(46), jw, U(32), LangPick14(L"系統", L"Line", L"Lignée", L"Schiera", L"Linaje", L"계열", L"系统", L"السلالة", L"Линия", L"Linie", L"Linhagem", L"Lijn", L"Linia", L"Soy"), famName);
		int ds = Sel(ID_CDX_SORT, x + U(24) + jw + U(12), y + U(46), sw, U(32), CodexWord(2), sn);
		if (df) { m_codexFam = (m_codexFam + df + 11) % 11; m_codexJob = 0; m_codexJobPage = 0; m_codexPage = 0; m_codexShape = 0; m_codexEl = 0; }
		if (ds) { m_codexSort = (m_codexSort + ds + 4) % 4; m_codexPage = 0; }
		float jy = y + U(82);
		float jh = U(26);
		float gap = U(4);
		int slots = m_codexFam == 0 ? 1 : nFam;
		int perJ = 6;
		int jPages = max(1, (slots + perJ - 1) / perJ);
		if (m_codexJobPage < 0) m_codexJobPage = 0;
		if (m_codexJobPage >= jPages) m_codexJobPage = jPages - 1;
		float arrowW = U(36);
		float allW = U(72);
		float strip = w - U(48) - allW - arrowW * 2.f - gap * 3.f;
		float bwJ = strip / (float)perJ;
		if (Btn(ID_CDX_JP0 + 7, x + U(24), jy, allW, jh, CodexWord(1), TRUE, m_codexJob == 0, U(12))) { m_codexJob = 0; m_codexPage = 0; }
		int ja = m_codexJobPage * perJ;
		for (int t = 0; t < perJ; t++) {
			int ix = ja + t;
			const wchar_t* lab = L"";
			BOOL en = FALSE;
			int pick = 0;
			BOOL on = FALSE;
			if (m_codexFam == 0) {
				if (ix == 0) { lab = TT(TX_SK_TAB_FORM); en = TRUE; pick = -1; on = m_codexJob == -1; }
			} else if (ix < nFam) {
				lab = ClassName(famJobs[ix]); en = TRUE; pick = famJobs[ix]; on = m_codexJob == pick;
			}
			if (!en) continue;
			if (Btn(ID_CDX_JP0 + t, x + U(24) + allW + gap + (bwJ + gap) * t, jy, bwJ, jh, lab, en, on, U(11))) {
				m_codexJob = pick; m_codexPage = 0;
			}
		}
		if (jPages > 1 && Btn(ID_CDX_JPREV, x + w - U(24) - arrowW * 2 - gap, jy, arrowW, jh, L"◀")) m_codexJobPage = (m_codexJobPage + jPages - 1) % jPages;
		if (jPages > 1 && Btn(ID_CDX_JNEXT, x + w - U(24) - arrowW, jy, arrowW, jh, L"▶")) m_codexJobPage = (m_codexJobPage + 1) % jPages;
		int heldHid[TAC_HID_N];
		int nHeld = 0;
		if (m_codexJob <= 0) {
			for (int i = 0; i < TAC_HID_N && nHeld < TAC_HID_N; i++) {
				int cls = C_JOB0 + JobCount() + i;
				if (!RosterHoldsClass(m_save.roster, cls)) continue;
				if (m_codexFam >= 3 && m_codexFam <= 10) {
					BOOL in = FALSE;
					for (int k = 0; k < nFam; k++) if (famJobs[k] == cls) in = TRUE;
					if (!in) continue;
				} else if (m_codexFam != 0) continue;
				heldHid[nHeld++] = cls;
			}
		}
		auto jobHas = [&](int s) -> BOOL {
			if (SkillInfo(s).enemyOnly) return FALSE;
			if (s >= SKL_HID0) {
				if (m_codexJob > 0)
					return TacHidClass(m_codexJob) && RosterHoldsClass(m_save.roster, m_codexJob) && CodexLearnLv(m_codexJob, s) > 0;
				for (int i = 0; i < nHeld; i++) if (CodexLearnLv(heldHid[i], s) > 0) return TRUE;
				return FALSE;
			}
			if (m_codexJob == -1) return IsFormSkill(s);
			if (IsFormSkill(s)) return m_codexFam == 0 && m_codexJob == 0;
			if (m_codexJob > 0) return CodexLearnLv(m_codexJob, s) > 0;
			if (m_codexFam == 0) return TRUE;
			for (int i = 0; i < nFam; i++) if (CodexLearnLv(famJobs[i], s) > 0) return TRUE;
			return FALSE;
		};
		int shapeHave[6] = {};
		int elHave[9] = {};
		static const int kEl[8] = { EL_FIRE, EL_ICE, EL_THUNDER, EL_HOLY, EL_DARK, EL_WIND, EL_EARTH, EL_POISON };
		for (int s = 0; s < SKL_COUNT; s++) {
			if (!jobHas(s) || SkillInfo(s).kind == SK_PASSIVE) continue;
			const SkillDef& sd = SkillInfo(s);
			int sh = SkillShapeBucket(sd);
			if (sh >= 1 && sh <= 5) shapeHave[sh]++;
			for (int e = 0; e < 8; e++) if (kEl[e] == sd.element) elHave[e + 1]++;
		}
		if (m_codexShape && !shapeHave[m_codexShape]) m_codexShape = 0;
		int curEl = 0;
		for (int e = 0; e < 8; e++) if (kEl[e] == m_codexEl) curEl = e + 1;
		if (m_codexEl && !elHave[curEl]) { m_codexEl = 0; curEl = 0; }
		int shapeOk[6] = { 1, 0, 0, 0, 0, 0 };
		int elOk[9] = { 1, 0, 0, 0, 0, 0, 0, 0, 0 };
		for (int s = 0; s < SKL_COUNT; s++) {
			if (!jobHas(s) || SkillInfo(s).kind == SK_PASSIVE) continue;
			const SkillDef& sd = SkillInfo(s);
			int sh = SkillShapeBucket(sd);
			if (!m_codexEl || sd.element == m_codexEl) if (sh >= 1 && sh <= 5) shapeOk[sh] = 1;
			if (!m_codexShape || sh == m_codexShape) for (int e = 0; e < 8; e++) if (kEl[e] == sd.element) elOk[e + 1] = 1;
		}
		const wchar_t* shapeL[6] = { CodexWord(1), TT(TX_SHAPE_ONE), TT(TX_MISC_AREA), TT(TX_SHAPE_WIDE), TT(TX_SHAPE_LINE), TT(TX_SHAPE_FAN) };
		float syy = jy + jh + gap;
		float bwS = (w - U(48) - gap * 5.f) / 6.f;
		for (int t = 0; t < 6; t++) {
			if (Btn(ID_CDX_SHAPE0 + t, x + U(24) + (bwS + gap) * t, syy, bwS, jh, shapeL[t], t == 0 || shapeOk[t], m_codexShape == t, U(12))) {
				m_codexShape = t; m_codexPage = 0;
			}
		}
		syy += jh + gap;
		const wchar_t* elL[9] = {
			CodexWord(1),
			LangPick14(L"火", L"Fi", L"Fe", L"Fu", L"Fu", L"화", L"火", L"ن", L"Ог", L"Fe", L"Fo", L"Vu", L"Og", L"At"),
			LangPick14(L"氷", L"Ic", L"Gl", L"Gh", L"Hi", L"빙", L"冰", L"ج", L"Лд", L"Ei", L"Ge", L"IJs", L"Ló", L"Bu"),
			LangPick14(L"雷", L"Th", L"To", L"Tu", L"Tr", L"뢰", L"雷", L"ر", L"Гр", L"Do", L"Tr", L"Do", L"Gr", L"Yı"),
			LangPick14(L"聖", L"Ho", L"Sa", L"Sa", L"Sa", L"성", L"圣", L"م", L"Св", L"He", L"Sa", L"He", L"Św", L"Ku"),
			LangPick14(L"闇", L"Da", L"Té", L"Os", L"Os", L"암", L"暗", L"ظ", L"Ть", L"Du", L"Tr", L"Do", L"Mr", L"Ka"),
			LangPick14(L"風", L"Wi", L"Ve", L"Ve", L"Vi", L"풍", L"风", L"ر", L"Ве", L"Wi", L"Ve", L"Wi", L"Wi", L"Rü"),
			LangPick14(L"地", L"Ea", L"Te", L"Te", L"Ti", L"지", L"地", L"أ", L"Зе", L"Er", L"Te", L"Aa", L"Zi", L"To"),
			LangPick14(L"毒", L"Po", L"Po", L"Ve", L"Ve", L"독", L"毒", L"س", L"Яд", L"Gi", L"Ve", L"Gi", L"Tr", L"Ze")
		};
		float bwE = (w - U(48) - gap * 8.f) / 9.f;
		for (int t = 0; t < 9; t++) {
			int on = t == 0 ? m_codexEl == 0 : m_codexEl == kEl[t - 1];
			if (Btn(ID_CDX_EL0 + t, x + U(24) + (bwE + gap) * t, syy, bwE, jh, elL[t], t == 0 || elOk[t], on, U(11))) {
				m_codexEl = t == 0 ? 0 : kEl[t - 1]; m_codexPage = 0;
			}
		}
		static CodexHit hits[SKL_COUNT];
		int n = 0;
		for (int s = 0; s < SKL_COUNT && n < SKL_COUNT; s++) {
			if (!jobHas(s)) continue;
			if (s >= SKL_ART0 && s < SKL_ARTN && PaceRoleOfLv((s - SKL_ART0) % 26 + 7) < 0) continue;
			const SkillDef& sd = SkillInfo(s);
			if (sd.kind == SK_PASSIVE) { if (m_codexShape || m_codexEl) continue; }
			else {
				if (m_codexShape && SkillShapeBucket(sd) != m_codexShape) continue;
				if (m_codexEl && sd.element != m_codexEl) continue;
			}
			CodexHit& h = hits[n];
			h.skill = s;
			h.mp = (sd.effect == EF_WARP) ? sd.mp : SkillMpCost(1, s);
			wcscpy_s(h.name, SkillLabel(s));
			if (m_codexJob == -1) {
				swprintf_s(h.how, L"%s", TT(TX_SK_TAB_FORM));
				h.lv = s - SKL_FORM0;
				h.key = 0;
			} else if (m_codexJob > 0) {
				int lv = CodexLearnLv(m_codexJob, s);
				const wchar_t* nm = ClassTitle(m_codexJob);
				if (!nm) nm = TT(ClassInfo(m_codexJob).nameTx);
				swprintf_s(h.how, L"%s  Lv%d", nm, lv);
				h.lv = lv;
				h.key = 0;
			} else {
				CodexFillHow(s, h.how, 160, &h.key, &h.lv, m_save.roster);
			}
			n++;
		}
		s_codexSort = m_codexSort;
		if (n > 1) qsort(hits, n, sizeof(CodexHit), CmpCodex);
		float listTop = syy + jh + U(8);
		float listBot = y + h - U(64);
		float rowH = U(68);
		int per = (int)((listBot - listTop) / rowH);
		if (per < 2) per = 2;
		int pages = max(1, (n + per - 1) / per);
		if (m_codexPage < 0) m_codexPage = 0;
		if (m_codexPage >= pages) m_codexPage = pages - 1;
		int a = m_codexPage * per, b = min(n, a + per);
		yy = listTop;
		if (n == 0) m_r.HudText(TT(TX_PT_NONE), x + U(24), yy, U(16), RGBA8(190, 200, 220), 0, 1);
		float textW = w - U(48);
		for (int i = a; i < b; i++) {
			const SkillDef& sd = SkillInfo(hits[i].skill);
			wchar_t attr[120], row[240];
			SkillAttrText(sd, attr, 120);
			if (attr[0]) m_r.HudText(attr, x + U(24), yy + U(12), FitTextPx(attr, textW, U(13), 1), RGBA8(255, 214, 140), 0, 1);
			swprintf_s(row, L"%s   MP%d   %s", hits[i].name, hits[i].mp, hits[i].how);
			m_r.HudText(row, x + U(24), yy + U(32), FitTextPx(row, textW, U(15), 1), RGBA8(240, 240, 245), 0, 1);
			m_r.HudText(SkillBlurb(hits[i].skill), x + U(36), yy + U(52), FitTextPx(SkillBlurb(hits[i].skill), textW - U(12), U(12), 0), RGBA8(190, 200, 220), 0, 0);
			yy += rowH;
		}
		wchar_t pg[32];
		swprintf_s(pg, L"%d / %d", m_codexPage + 1, pages);
		m_r.HudText(pg, x + w * .5f, y + h - U(46), U(14), RGBA8(220, 220, 220), 1, 0);
		if (Btn(ID_CDX_PREV, x + U(24), y + h - U(40), U(120), U(32), L"◀")) m_codexPage = (m_codexPage + pages - 1) % pages;
		if (Btn(ID_CDX_NEXT, x + U(156), y + h - U(40), U(120), U(32), L"▶")) m_codexPage = (m_codexPage + 1) % pages;
	} else if (m_codex == 2) {
		static const int showLv[] = { 1, 15, 35, 55, 78, 105, 140, 180, 230, 290, 999, 1000, 3000, 6000, 9999 };
		unsigned __int64 bestLv = 1;
		for (int i = 0; i < MAX_ROSTER; i++) {
			if (!m_save.roster[i].used) continue;
			unsigned __int64 t = CharTrueLv(m_save.roster[i]);
			if (t > bestLv) bestLv = t;
		}
		int tableHi = 999;
		if (bestLv >= 1000ull) {
			if (bestLv < 3000ull) tableHi = 3000;
			else if (bestLv < 6000ull) tableHi = 6000;
			else tableHi = 9999;
		}
		int nLvRows = 0;
		for (int i = 0; i < 15; i++) if (showLv[i] <= tableHi) nLvRows++;
		float availG = max(U(180.f), (y + h - U(14)) - yy);
		float needG = U(26) + nLvRows * U(22) + U(8) + U(24) + 9 * U(20);
		float kg = min(1.f, availG / max(1.f, needG));
		float fsH = max(U(11.f), U(16) * kg);
		float fsR = max(U(10.f), U(15) * kg);
		m_r.HudText(TT(TX_CDX_EXP), x + U(24), yy, fsH, RGBA8(255, 226, 150), 0, 1);
		yy += U(26) * kg;
		for (int i = 0; i < 15; i++) {
			int lv = showLv[i];
			if (lv > tableHi) continue;
			wchar_t row[96];
			swprintf_s(row, L"Lv %s    %s %s", TacNum(lv), TT(TX_CDX_NEXT), TacNum(ExpToNext(lv)));
			m_r.HudText(row, x + U(36), yy, fsR, RGBA8(230, 230, 240), 0, 0);
			yy += U(22) * kg;
		}
		yy += U(8) * kg;
		m_r.HudText(TT(TX_CDX_JOB), x + U(24), yy, fsH, RGBA8(255, 226, 150), 0, 1);
		yy += U(24) * kg;
		for (int t = 1; t <= 9; t++) {
			wchar_t row[96];
			swprintf_s(row, L"%d → %d    Lv %d", t, t + 1, PromoteLevel(t));
			m_r.HudText(row, x + U(36), yy, fsR, RGBA8(230, 230, 240), 0, 0);
			yy += U(20) * kg;
		}
		{
			float rx = x + min(U(460.f), w * .46f);
			float rw = x + w - U(24) - rx;
			if (rw < U(160)) rw = U(160);
			float ry = y + U(58);
			wchar_t row[160];
			swprintf_s(row, L"%s   %s %d", TT(TX_TICKET_PT),
				LangPick14(L"最大", L"Max", L"Max", L"Max", L"Máx", L"최대", L"最多", L"الحد", L"Макс.", L"Max", L"Máx", L"Max", L"Maks.", L"En çok"),
				MAX_PARTY);
			m_r.HudText(row, rx, ry, FitTextPx(row, rw, U(16), 1), RGBA8(255, 226, 150), 0, 1);
			ry += U(26);
			int cap = PartyCap();
			swprintf_s(row, L"%s %d / %d",
				LangPick14(L"いま", L"Now", L"Actuel", L"Ora", L"Ahora", L"현재", L"当前", L"الآن", L"Сейчас", L"Jetzt", L"Agora", L"Nu", L"Teraz", L"Şimdi"),
				cap, MAX_PARTY);
			m_r.HudText(row, rx, ry, U(15), RGBA8(230, 230, 240), 0, 0);
			ry += U(24);
			swprintf_s(row, L"6-10  %s",
				LangPick14(L"店だけで増える", L"Shop only", L"Boutique seule", L"Solo negozio", L"Solo tienda", L"상점만", L"仅商店", L"المتجر فقط", L"Только лавка", L"Nur Laden", L"Só loja", L"Alleen winkel", L"Tylko sklep", L"Yalnız dükkan"));
			m_r.HudText(row, rx, ry, FitTextPx(row, rw, U(15), 0), cap >= 10 ? RGBA8(140, 220, 160) : RGBA8(230, 230, 240), 0, 0);
			ry += U(22);
			swprintf_s(row, L"%s",
				LangPick14(L"クリア後に店で買える", L"Buy at the shop after clearing", L"À la boutique après le niveau", L"In negozio dopo il livello", L"En la tienda tras la fase", L"클리어 후 상점에서", L"通关后在商店购买", L"يُشترى من المتجر بعد الإنهاء", L"В лавке после этапа", L"Im Laden nach der Stufe", L"Na loja após a fase", L"In de winkel na het level", L"W sklepie po etapie", L"Bölümden sonra dükkanda"));
			m_r.HudText(row, rx, ry, FitTextPx(row, rw, U(13), 0), RGBA8(190, 200, 220), 0, 0);
			ry += U(22);
			for (int n = 11; n <= MAX_PARTY; n++) {
				int need = PartySlotStage(n - 1);
				swprintf_s(row, L"%d  %s %d", n, TT(TX_BT_STAGE), need);
				DWORD col = cap >= n ? RGBA8(140, 220, 160) : (m_save.stageCleared >= need ? RGBA8(255, 226, 150) : RGBA8(170, 174, 186));
				m_r.HudText(row, rx, ry, U(15), col, 0, 0);
				ry += U(22);
			}
		}
	} else if (m_codex == 5) {
		float rx = x + U(24);
		float rw = w - U(48);
		float ry = yy;
		float viewBot = y + h - U(8);
		if (m_growN > 1 && Btn(ID_GROW_BACK, x + w - U(78), y + U(14), U(48), U(28), L"◀", TRUE, FALSE, U(14)))
			m_growN--;
		static const int kRoot[6] = { C_SOLDIER, C_FIGHTER, C_ARCHER, C_THIEF, C_MAGE, C_CLERIC };
			float gapb = U(4);
			float bw = (rw - gapb * 5.f) / 6.f;
			if (bw < 8.f) bw = 8.f;
			wchar_t growBuf[1200];
			const wchar_t* growTip = NULL;
			float gax = 0, gay = 0, gaw = 0, gah = 0;
			auto armTip = [&](int cls, float hx, float hy, float hw, float hh, int id) {
				BOOL on = (m_mouseSeen && !m_navMode && Hit(hx, hy, hw, hh)) || (m_navMode && m_focusId == id);
				if (!on) return;
				const ClassDef& cd = ClassInfo(cls);
				static const int gx[G_COUNT] = { TX_G_MELEE, TX_G_SWIFT, TX_G_MAGIC, TX_G_HOLY };
				int g = Clampi(cd.group, 0, G_COUNT - 1);
				const wchar_t* bl = ClassBlurb(cls);
				if ((!bl || !bl[0]) && TacHidClass(cls)) bl = TT(TX_HID_LINE);
				swprintf_s(growBuf, L"%s\n%s", TT(gx[g]), bl ? bl : L"");
				growTip = growBuf;
				gax = hx; gay = hy; gaw = hw; gah = hh;
			};
			for (int i = 0; i < 6; i++) {
				float hx = rx + (bw + gapb) * i;
				armTip(kRoot[i], hx, ry, bw, U(26), ID_GROW_ROOT0 + i);
				if (Btn(ID_GROW_ROOT0 + i, hx, ry, bw, U(26), ClassName(kRoot[i]), TRUE, m_growN > 0 && m_growPath[0] == kRoot[i], U(11))) {
					m_growPath[0] = kRoot[i];
					m_growN = 1;
				}
			}
			ry += U(30);
			if (m_growN < 1 || m_growN > 20 || m_growPath[0] < 0) { m_growPath[0] = C_SOLDIER; m_growN = 1; }
			int rootI = 0;
			for (int i = 0; i < 6; i++) if (kRoot[i] == m_growPath[0]) rootI = i;
			float prevCx = rx + (bw + gapb) * rootI + bw * .5f;
			float prevBot = ry - U(4);
			int rowsN = 0;
			int rowOpt[19][4];
			int rowNopt[19];
			int rowPick[19];
			for (int d = 0; d < m_growN && rowsN < 19; d++) {
				EvoOption raw[4];
				int nr = EvoOptions(m_growPath[d], raw, 1);
				int n = 0;
				EvoOption o[4];
				for (int k = 0; k < nr && n < 4; k++) {
					if (raw[k].target < 0) continue;
					if (TacHidClass(raw[k].target) && !RosterHoldsClass(m_save.roster, raw[k].target)) continue;
					if (m_growPath[0] >= 0 && JobLineFar(m_growPath[0], raw[k].target)) continue;
					o[n++] = raw[k];
				}
				if (n <= 0) break;
				rowNopt[rowsN] = n;
				rowPick[rowsN] = -1;
				for (int k = 0; k < n; k++) {
					rowOpt[rowsN][k] = o[k].target;
					if (d + 1 < m_growN && o[k].target == m_growPath[d + 1]) rowPick[rowsN] = k;
				}
				rowsN++;
				if (d + 1 >= m_growN) break;
				if (rowPick[rowsN - 1] < 0) { m_growN = d + 1; break; }
			}
			float viewTop = ry;
			float pitch = U(56);
			float need = rowsN * pitch;
			float avail = viewBot - viewTop;
			if (avail < U(40)) avail = U(40);
			if (m_growSeen != m_growN) {
				m_growScroll = need > avail ? need - avail : 0.f;
				m_growSeen = m_growN;
			}
			if (need <= avail) m_growScroll = 0.f;
			if (m_growScroll < 0.f) m_growScroll = 0.f;
			if (need > avail && m_growScroll > need - avail) m_growScroll = need - avail;
			wchar_t role[180];
			swprintf_s(role, LangPick14(
				L"%sの系統。大きく違う職へは進まない",
				L"%s line. It does not branch into a different role",
				L"Lignée %s. Pas de branche vers un autre rôle",
				L"Linea %s. Non si dirama in un altro ruolo",
				L"Línea %s. No se ramifica a otro rol",
				L"%s 계통. 크게 다른 직업으로는 가지 않는다",
				L"%s的系统。不会转到差别很大的职业",
				L"خط %s. لا يتفرع إلى دور مختلف",
				L"Линия %s. Без ветки в другую роль",
				L"Linie %s. Kein Zweig in eine andere Rolle",
				L"Linha %s. Não ramifica para outro papel",
				L"Lijn %s. Geen tak naar een andere rol",
				L"Linia %s. Bez gałęzi w inną rolę",
				L"%s soyu. Başka bir role dallanmaz"), ClassName(m_growPath[0]));
			m_r.HudText(role, rx, ry, FitTextPx(role, rw - U(120), U(13), 0), RGBA8(180, 196, 220), 0, 0);
			if (need > avail)
				m_r.HudText(LangPick14(L"ホイールで上下", L"Wheel to scroll", L"Molette pour défiler", L"Rotella per scorrere", L"Rueda para desplazar", L"휠로 스크롤", L"滚轮上下", L"العجلة للتمرير", L"Колесо листает", L"Rad zum Scrollen", L"Roda para rolar", L"Wiel om te scrollen", L"Kółko przewija", L"Tekerle kaydır"),
					rx + rw, ry, U(12), RGBA8(160, 170, 190), 2, 0);
			ry += U(20);
			viewTop = ry;
			avail = viewBot - viewTop;
			if (avail < U(40)) avail = U(40);
			need = rowsN * pitch;
			if (need <= avail) m_growScroll = 0.f;
			else if (m_growScroll > need - avail) m_growScroll = need - avail;
			float origin = viewTop - m_growScroll;
			float btnH = pitch - U(20);
			if (btnH < U(26)) btnH = U(26);
			for (int r = 0; r < rowsN; r++) {
				int n = rowNopt[r];
				float yRow = origin + r * pitch;
				float childW = (rw - gapb * (n - 1)) / (float)n;
				if (childW < 8.f) childW = 8.f;
				float rowW = childW * n + gapb * (n - 1);
				float rowX = rx + (rw - rowW) * .5f;
				float barY = yRow + U(6);
				float by = barY + U(8);
				float x0 = rowX + childW * .5f;
				float x1 = rowX + (n - 1) * (childW + gapb) + childW * .5f;
				float left = prevCx < x0 ? prevCx : x0;
				float right = prevCx > x1 ? prevCx : x1;
				if (right < left) { float t = left; left = right; right = t; }
				if (barY >= viewTop && barY <= viewBot)
					m_r.HudRect(left, barY - 1.f, right - left < 2.f ? 2.f : right - left, 2.f, RGBA8(210, 176, 90, 220));
				float stem0 = prevBot < viewTop ? viewTop : prevBot;
				float stem1 = barY > viewBot ? viewBot : barY;
				if (stem1 > stem0)
					m_r.HudRect(prevCx - 1.f, stem0, 2.f, stem1 - stem0, RGBA8(210, 176, 90, 220));
				BOOL show = by >= viewTop - 1.f && by + btnH <= viewBot + 1.f;
				for (int i = 0; i < n; i++) {
					float cx = rowX + i * (childW + gapb);
					float ccx = cx + childW * .5f;
					if (show) {
						float drop0 = barY < viewTop ? viewTop : barY;
						float drop1 = by > viewBot ? viewBot : by;
						if (drop1 > drop0) m_r.HudRect(ccx - 1.f, drop0, 2.f, drop1 - drop0, RGBA8(210, 176, 90, 220));
						BOOL on = rowPick[r] == i;
						armTip(rowOpt[r][i], cx, by, childW, btnH, ID_GROW_NODE0 + r * 4 + i);
						if (Btn(ID_GROW_NODE0 + r * 4 + i, cx, by, childW, btnH, ClassName(rowOpt[r][i]), TRUE, on, U(14))) {
							m_growPath[r + 1] = rowOpt[r][i];
							m_growN = r + 2;
							if (m_growN > 20) m_growN = 20;
						}
					}
				}
				if (rowPick[r] >= 0) prevCx = rowX + rowPick[r] * (childW + gapb) + childW * .5f;
				else prevCx = rowX + childW * .5f;
				prevBot = by + btnH;
			}
			if (growTip) DrawHoverNote(m_r, gax, gay, gaw, gah, m_ui, m_w, m_h, growTip);
	} else {
		struct Rec { int a, an, b, bn, c, cn; int out, on; };
		static const Rec rec[4] = {
			{ IT_ORE, 2, -1, 0, -1, 0, IT_ELIXIR, 1 },
			{ IT_HERB, 2, IT_ORE, 1, -1, 0, IT_MIGHT, 1 },
			{ IT_CRYSTAL, 1, IT_ORE, 2, -1, 0, IT_DELAY, 1 },
			{ IT_SHARD, 1, IT_CRYSTAL, 1, IT_HERB, 1, IT_ELIXIR, 2 },
		};
		static const int nm[IT_COUNT] = { TX_IT_ORE, TX_IT_HERB, TX_IT_CRYSTAL, TX_IT_SHARD, TX_IT_ELIXIR, TX_IT_MIGHT, TX_IT_DELAY };
		for (int i = 0; i < IT_COUNT; i++) {
			wchar_t row[96];
			swprintf_s(row, L"%s  %d", TT(nm[i]), m_save.itemN[i]);
			m_r.HudText(row, x + U(24) + (i % 2) * U(280), yy + (i / 2) * U(24), U(16), RGBA8(230, 230, 240), 0, 0);
		}
		yy += U(100);
		for (int r = 0; r < 4; r++) {
			const Rec& rc = rec[r];
			BOOL ok = m_save.itemN[rc.a] >= rc.an && (rc.b < 0 || m_save.itemN[rc.b] >= rc.bn) && (rc.c < 0 || m_save.itemN[rc.c] >= rc.cn);
			wchar_t row[160];
			swprintf_s(row, L"%s x%d → %s x%d", TT(nm[rc.a]), rc.an, TT(nm[rc.out]), rc.on);
			m_btnSfx = TS_OK_CRAFT;
			if (Btn(ID_CDX_REC0 + r, x + U(24), yy, w - U(48), U(36), row, ok, FALSE, U(15))) {
				m_save.itemN[rc.a] -= rc.an;
				if (rc.b >= 0) m_save.itemN[rc.b] -= rc.bn;
				if (rc.c >= 0) m_save.itemN[rc.c] -= rc.cn;
				GainItemN(m_save, rc.out, rc.on);
				Persist();
			}
			yy += U(42);
		}
	}
}

void Game::DrawShopArm()
{
	m_r.HudRect(0, 0, (float)m_w, (float)m_h, RGBA8(0, 0, 0, 150));
	float pw = min(U(980.f), (float)m_w - U(40));
	float ph = (float)m_h - U(32);
	float px = ((float)m_w - pw) * .5f, py = ((float)m_h - ph) * .5f;
	if (m_click && !Hit(px, py, pw, ph)) { m_shopFit = 0; m_click = FALSE; TacSfx(TS_CANCEL); return; }
	Panel(px, py, pw, ph);
	m_r.HudText(TT(TX_SHOP_ARM_ASK), px + pw * .5f, py + U(22), U(18), RGBA8(255, 226, 150), 1, 1);
	struct Arm { int who, kind, stash, have; };
	Arm row[MAX_ROSTER * 2];
	int n = 0;
	for (int i = 0; i < MAX_ROSTER; i++) if (m_save.roster[i].used) {
		for (int k = 0; k < 2; k++) {
			int st = GearBestUpgrade(m_save, i, k);
			if (st < 0 || n >= MAX_ROSTER * 2) continue;
			int have = 0;
			int id = m_save.roster[i].reserved[k ? 7 : 6];
			if (id > 0) {
				const GearDef* e = GearOf(id);
				if (e) have = (e->kind == 0) ? e->str + e->mag : e->def + e->res;
			}
			row[n].who = i; row[n].kind = k; row[n].stash = st; row[n].have = have;
			n++;
		}
	}
	for (int a = 1; a < n; a++) {
		Arm v = row[a];
		int b = a;
		while (b > 0 && row[b - 1].have > v.have) { row[b] = row[b - 1]; b--; }
		row[b] = v;
	}
	float listTop = py + U(52);
	float listBot = py + ph - U(56);
	int per = (int)((listBot - listTop) / U(40));
	if (per < 3) per = 3;
	if (per > 17) per = 17;
	int pages = max(1, (n + per - 1) / per);
	if (m_shopFitPage >= pages) m_shopFitPage = pages - 1;
	if (m_shopFitPage < 0) m_shopFitPage = 0;
	float yy = listTop;
	int base = m_shopFitPage * per;
	for (int s = 0; s < per && base + s < n; s++) {
		const Arm& ar = row[base + s];
		CharData& c = m_save.roster[ar.who];
		const GearDef* ng = GearOf(m_save.gearId[ar.stash]);
		const wchar_t* cur = TT(TX_PT_NONE);
		if (c.reserved[ar.kind ? 7 : 6] > 0) cur = GearName(c.reserved[ar.kind ? 7 : 6]);
		wchar_t lab[180];
		swprintf_s(lab, L"%s  %s  %s → %s", c.name, ClassName(c.cls), cur, ng ? GearName(m_save.gearId[ar.stash]) : L"?");
		if (Btn(ID_SHOP_ARM0 + s, px + U(16), yy, pw - U(32), U(36), lab, TRUE, FALSE, U(13))) {
			GearEquip(c, m_save, ar.stash);
			Persist();
			InvalidatePortraits();
			return;
		}
		yy += U(40);
	}
	if (pages > 1) {
		wchar_t pg[32];
		swprintf_s(pg, L"%d / %d", m_shopFitPage + 1, pages);
		if (Btn(ID_SHOP_FIT_PREV, px + U(16), py + ph - U(46), U(64), U(32), L"◀")) m_shopFitPage = (m_shopFitPage + pages - 1) % pages;
		m_r.HudText(pg, px + U(120), py + ph - U(30), U(14), RGBA8(220, 220, 230), 0, 1);
		if (Btn(ID_SHOP_FIT_NEXT, px + U(168), py + ph - U(46), U(64), U(32), L"▶")) m_shopFitPage = (m_shopFitPage + 1) % pages;
	}
	BOOL junk = FALSE;
	for (int i = 0; i < m_save.gearN && !junk; i++) if (GearIsSurplus(m_save, m_save.gearId[i])) junk = TRUE;
	if (Btn(ID_SHOP_ARM_SELL, px + pw - U(360), py + ph - U(46), U(170), U(32), TT(TX_SHOP_ARM_SELL), junk, FALSE, U(13))) {
		int sold = GearSellSurplus(m_save);
		if (sold > 0) Persist();
		BOOL still = FALSE;
		for (int i = 0; i < MAX_ROSTER && !still; i++) if (m_save.roster[i].used) {
			if (GearBestUpgrade(m_save, i, 0) >= 0 || GearBestUpgrade(m_save, i, 1) >= 0) still = TRUE;
		}
		if (!still) m_shopFit = 0;
		if (sold <= 0) TacSfx(TS_ERROR);
		return;
	}
	if (Btn(ID_SHOP_ARM_NO, px + pw - U(180), py + ph - U(46), U(160), U(32), TT(TX_EV_LATER))) m_shopFit = 0;
}

// 11体目以降の編成拡張。そのステージをクリアしてから買える。10体までは従来どおり。
static int PartySlotStage(int cap)
{
	static const int kNeed[5] = { 50, 100, 200, 400, 800 };
	if (cap < 10 || cap >= MAX_PARTY) return 0;
	return kNeed[cap - 10];
}

void Game::DrawShopAsk()
{
	if (m_shopFit == 14) {
		m_r.HudRect(0, 0, (float)m_w, (float)m_h, RGBA8(0, 0, 0, 150));
		float pw = min(U(560.f), (float)m_w - U(40));
		float ph = U(230);
		float px = ((float)m_w - pw) * .5f, py = ((float)m_h - ph) * .5f;
		if (m_click && !Hit(px, py, pw, ph)) {
			m_shopHold = 0; m_shopFit = 0; m_click = FALSE; TacSfx(TS_CANCEL); return;
		}
		Panel(px, py, pw, ph);
		const wchar_t* a = LangPick14(
			L"グレードアップ出来る品があります。",
			L"A higher grade of this item is available.",
			L"Une version supérieure de cet objet existe.",
			L"Esiste un grado superiore di questo oggetto.",
			L"Hay un grado superior de este objeto.",
			L"승급할 수 있는 품이 있습니다.",
			L"有可升级的品。",
			L"توجد درجة أعلى لهذا الغرض.",
			L"Есть старший разряд этого предмета.",
			L"Es gibt eine höhere Stufe dieses Gegenstands.",
			L"Há um grau superior deste item.",
			L"Er is een hogere graad van dit voorwerp.",
			L"Jest wyższy stopień tego przedmiotu.",
			L"Bu eşyanın daha yüksek bir derecesi var.");
		const wchar_t* b = LangPick14(
			L"表示しますか",
			L"Show it?",
			L"L'afficher ?",
			L"Mostrarlo?",
			L"¿Mostrarlo?",
			L"표시할까요",
			L"要显示吗",
			L"أتعرضها؟",
			L"Показать?",
			L"Anzeigen?",
			L"Mostrar?",
			L"Tonen?",
			L"Pokazać?",
			L"Gösterilsin mi?");
		m_r.HudText(a, px + pw * .5f, py + U(58), FitTextPx(a, pw - U(28), U(16), 1), RGBA8(240, 240, 245), 1, 1);
		m_r.HudText(b, px + pw * .5f, py + U(96), U(20), RGBA8(255, 226, 150), 1, 1);
		float bw = (pw - U(48)) * .5f;
		m_btnSfx = -2;
		if (Btn(ID_SHOP_ASK_YES, px + U(16), py + ph - U(64), bw, U(40), TT(TX_PT_YES), TRUE, FALSE, U(16))) {
			ShopSerReveal(s_shopSerPendSlot, s_shopSerPendRoot);
			s_shopSerJump = 1;
			m_shopHold = 0;
			m_shopFit = 0;
			TacSfx(TS_OPEN);
			return;
		}
		if (Btn(ID_SHOP_ASK_NO, px + U(24) + bw, py + ph - U(64), bw, U(40), TT(TX_PT_NO))) {
			m_shopHold = 1;
			m_shopFit = s_shopSerPend;
			TacSfx(TS_CANCEL);
			return;
		}
		return;
	}
	m_r.HudRect(0, 0, (float)m_w, (float)m_h, RGBA8(0, 0, 0, 150));
	float pw = min(U(460.f), (float)m_w - U(40));
	float ph = U(210);
	float px = ((float)m_w - pw) * .5f, py = ((float)m_h - ph) * .5f;
	if (m_click && !Hit(px, py, pw, ph)) { m_shopHold = 0; m_shopFit = 0; m_click = FALSE; TacSfx(TS_CANCEL); return; }
	Panel(px, py, pw, ph);
	wchar_t line[160];
	line[0] = 0;
	BOOL ok = FALSE;
	if (m_shopFit == 6) {
		const GoodDef* gd = GoodAt(m_shopFitId);
		if (gd) {
			swprintf_s(line, L"%s  %sG", GoodFace(m_shopFitId), TacNum(gd->price));
			ok = m_save.gold >= gd->price && GoodHave(m_save, m_shopFitId) < GoodHoldMax(m_shopFitId);
		}
	} else if (m_shopFit == 7 || m_shopFit == 8) {
		BOOL partyT = m_shopFit == 7;
		int cap = partyT ? PartyCap() : RosterCap();
		int maxCap = partyT ? MAX_PARTY : MAX_ROSTER;
		int price = 0;
		int need = partyT ? PartySlotStage(cap) : 0;
		if (cap < maxCap) price = partyT ? 800 + (cap - 5) * 350 : 1600 + ((cap - 20) / 20) * 600;
		swprintf_s(line, L"%s  %sG", TT(partyT ? TX_TICKET_PT : TX_TICKET_RS), TacNum(price));
		ok = cap < maxCap && m_save.gold >= price && m_save.stageCleared >= need;
	} else if (m_shopFit == 9) {
		swprintf_s(line, L"%s  250G", TT(TX_STONE));
		ok = m_save.gold >= 250 && StoneCount() < 999;
	}
	m_r.HudText(line, px + pw * .5f, py + U(48), U(16), RGBA8(240, 240, 245), 1, 1);
	m_r.HudText(TT(TX_SHOP_ASK), px + pw * .5f, py + U(84), U(20), RGBA8(255, 226, 150), 1, 1);
	float bw = (pw - U(48)) * .5f;
	m_btnSfx = -2;
	if (Btn(ID_SHOP_ASK_YES, px + U(16), py + ph - U(64), bw, U(40), TT(TX_PT_YES), ok, FALSE, U(16))) {
		BOOL done = FALSE;
		if (m_shopFit == 6) done = GoodBuy(m_save, m_shopFitId);
		else if (m_shopFit == 7 || m_shopFit == 8) {
			BOOL partyT = m_shopFit == 7;
			int cap = partyT ? PartyCap() : RosterCap();
			int maxCap = partyT ? MAX_PARTY : MAX_ROSTER;
			int price = partyT ? 800 + (cap - 5) * 350 : 1600 + ((cap - 20) / 20) * 600;
			int need = partyT ? PartySlotStage(cap) : 0;
			if (cap < maxCap && m_save.gold >= price && m_save.stageCleared >= need) {
				m_save.gold -= price;
				if (partyT) m_save.partyCap = cap + 1;
				else m_save.rosterCap = cap + 20;
				done = TRUE;
			}
		} else if (m_shopFit == 9 && m_save.gold >= 250 && StoneCount() < 999) {
			m_save.gold -= 250;
			StoneAdd(1);
			done = TRUE;
		}
		if (!done) { TacSfx(TS_ERROR); return; }
		TacSfx(TS_OK_SHOP);
		Persist();
		m_shopHold = 0;
	m_sellAsk = 0; m_sellKind = 0; m_sellId = 0; m_sellN = 1; m_sellMax = 1; m_sellFresh = 1; m_sellGo = 0;
		m_shopFit = 0;
		return;
	}
	if (Btn(ID_SHOP_ASK_NO, px + U(24) + bw, py + ph - U(64), bw, U(40), TT(TX_PT_NO))) {
		m_shopHold = 0;
	m_sellAsk = 0; m_sellKind = 0; m_sellId = 0; m_sellN = 1; m_sellMax = 1; m_sellFresh = 1; m_sellGo = 0;
		m_shopFit = 0;
	}
}

void Game::DrawShopFit()
{
	if (m_shopFit == 13) {
		if (m_shopWho < 0 || m_shopWho >= MAX_ROSTER || !m_save.roster[m_shopWho].used) { m_shopFit = 4; return; }
		CharData& c = m_save.roster[m_shopWho];
		m_r.HudRect(0, 0, (float)m_w, (float)m_h, RGBA8(0, 0, 0, 150));
		float pw = min(U(520.f), (float)m_w - U(40));
		float ph = U(280);
		float px = ((float)m_w - pw) * .5f, py = ((float)m_h - ph) * .5f;
		if (m_click && !Hit(px, py, pw, ph)) { m_shopFit = 4; m_click = FALSE; TacSfx(TS_CANCEL); return; }
		Panel(px, py, pw, ph);
		m_r.HudText(CraftName(m_shopFitId), px + pw * .5f, py + U(28), U(18), RGBA8(255, 226, 150), 1, 1);
		m_r.HudText(c.name, px + pw * .5f, py + U(52), U(14), RGBA8(230, 230, 240), 1, 0);
		float bw = pw - U(32);
		float yy = py + U(72);
		for (int slot = 0; slot < 3; slot++) {
			wchar_t row[160];
			swprintf_s(row, L"%s%d: %s", TT(TX_CRAFT), slot + 1, EquippedBeadName(c, slot));
			m_btnSfx = -2;
			if (Btn(ID_SHOP_SLOT0 + slot, px + U(16), yy, bw, U(36), row, TRUE, FALSE, U(14))) {
				int bead = m_shopFitId + 1;
				if (m_shopHold) {
					if (!BeadBuy(m_save, m_shopFitId)) { TacSfx(TS_ERROR); return; }
					m_shopHold = 0;
	m_sellAsk = 0; m_sellKind = 0; m_sellId = 0; m_sellN = 1; m_sellMax = 1; m_sellFresh = 1; m_sellGo = 0;
				}
				if (!EquipBeadId(c, slot, bead)) { TacSfx(TS_ERROR); return; }
				TacSfx(TS_OK_EQUIP);
				Persist();
				InvalidatePortraits();
				m_shopFit = 0;
				m_shopWho = -1;
				return;
			}
			yy += U(42);
		}
		if (Btn(ID_SHOP_SLOT_NO, px + U(16), py + ph - U(48), bw, U(32), LangPick14(L"買わない", L"Don't buy", L"Ne pas acheter", L"Non comprare", L"No comprar", L"사지 않기", L"不买", L"عدم الشراء", L"Не покупать", L"Nicht kaufen", L"Não comprar", L"Niet kopen", L"Nie kupuj", L"Alma"))) { m_shopFit = 4; }
		return;
	}
	if (m_shopFit == 5) { DrawShopArm(); return; }
	if (!((m_shopFit >= 1 && m_shopFit <= 4) || m_shopFit == 11 || m_shopFit == 12)) return;
	m_r.HudRect(0, 0, (float)m_w, (float)m_h, RGBA8(0, 0, 0, 150));
	float pw = min(U(860.f), (float)m_w - U(40));
	float ph = (float)m_h - U(32);
	float px = ((float)m_w - pw) * .5f, py = ((float)m_h - ph) * .5f;
	if (m_click && !Hit(px, py, pw, ph)) { m_shopFit = 0; m_shopHold = 0; m_click = FALSE; TacSfx(TS_CANCEL); return; }
	Panel(px, py, pw, ph);
	m_r.HudText(TT(TX_EQ_ASK), px + pw * .5f, py + U(22), U(18), RGBA8(255, 226, 150), 1, 1);
	wchar_t item[96];
	wcscpy_s(item, TT(TX_PT_NONE));
	const GearDef* fitGear = NULL;
	if (m_shopFit <= 2) {
		if (m_shopHold) {
			fitGear = GearOf(m_shopFitId + 1);
			if (fitGear) wcscpy_s(item, GearName(m_shopFitId + 1));
		} else if (m_shopFitId >= 0 && m_shopFitId < m_save.gearN) {
			wcscpy_s(item, GearName(m_save.gearId[m_shopFitId]));
			fitGear = GearOf(m_save.gearId[m_shopFitId]);
		}
	} else if (m_shopFit == 3) wcscpy_s(item, AccName(m_shopFitId));
	else if (m_shopFit == 11) wcscpy_s(item, PasName(m_shopFitId + 1));
	else if (m_shopFit == 12) wcscpy_s(item, SummonName(m_shopFitId + 1));
	else wcscpy_s(item, CraftName(m_shopFitId));
	m_r.HudText(item, px + pw * .5f, py + U(46), U(14), RGBA8(230, 230, 240), 1, 0);
	int who[MAX_ROSTER], n = 0;
	for (int i = 0; i < MAX_ROSTER && n < MAX_ROSTER; i++) {
		if (!m_save.roster[i].used) continue;
		if (m_shopHold && m_shopFit <= 2 && (!fitGear || !GearCanWear(m_save.roster[i].cls, fitGear))) continue;
		who[n++] = i;
	}
	float listTop = py + U(68);
	float listBot = py + ph - U(56);
	int per = (int)((listBot - listTop) / U(40));
	if (per < 3) per = 3;
	if (per > 24) per = 24;
	int pages = max(1, (n + per - 1) / per);
	if (m_shopFitPage >= pages) m_shopFitPage = pages - 1;
	if (m_shopFitPage < 0) m_shopFitPage = 0;
	float yy = listTop;
	int a = m_shopFitPage * per;
	for (int s = 0; s < per && a + s < n; s++) {
		CharData& c = m_save.roster[who[a + s]];
		BOOL ok = TRUE;
		wchar_t row[180];
		if (m_shopFit <= 2) {
			int slot = (fitGear && fitGear->kind) ? 7 : 6;
			const wchar_t* cur = TT(TX_PT_NONE);
			if (c.reserved[slot] > 0) cur = GearName(c.reserved[slot]);
			if (fitGear && !GearCanWear(c.cls, fitGear)) ok = FALSE;
			swprintf_s(row, L"%s  %s  %s", c.name, ClassName(c.cls), cur);
		} else if (m_shopFit == 3) {
			swprintf_s(row, L"%s  %s  %s / %s", c.name, ClassName(c.cls), EquippedAccName(c, 0), EquippedAccName(c, 1));
		} else if (m_shopFit == 11) {
			int pid = m_shopFitId + 1;
			if (EquippedPasId(c, 0) == pid || EquippedPasId(c, 1) == pid) ok = FALSE;
			swprintf_s(row, L"%s  %s  %s / %s", c.name, ClassName(c.cls), EquippedPasName(c, 0), EquippedPasName(c, 1));
		} else if (m_shopFit == 12) {
			int sid = m_shopFitId + 1;
			int slot = EquippedSummonId(c, 0) > 0 && EquippedSummonId(c, 1) <= 0 ? 1 : 0;
			BOOL owned = EquippedSummonId(c, 0) == sid || EquippedSummonId(c, 1) == sid;
			if (owned && EquippedSummonId(c, 0) == sid && EquippedSummonId(c, 1) == sid) ok = FALSE;
			else if (!m_shopHold && !owned && SummonSpare(c, slot, m_shopFitId) < 1) ok = FALSE;
			else if (m_shopHold && m_save.gold < SummonPrice(m_shopFitId) && SummonSpare(c, slot, m_shopFitId) < 1) ok = FALSE;
			swprintf_s(row, L"%s  %s  %s / %s", c.name, ClassName(c.cls), EquippedSummonName(c, 0), EquippedSummonName(c, 1));
		} else {
			int bead = m_shopFitId + 1;
			BOOL super = IsCraftSuper(CRAFT_BASE + m_shopFitId);
			if (super) {
				if (EquippedBeadId(c, 3) == bead) ok = FALSE;
				swprintf_s(row, L"%s  %s  %s", c.name, ClassName(c.cls), EquippedBeadName(c, 3));
			} else {
				swprintf_s(row, L"%s  %s  %s / %s / %s", c.name, ClassName(c.cls), EquippedBeadName(c, 0), EquippedBeadName(c, 1), EquippedBeadName(c, 2));
			}
		}
		float nameW = pw - U(118);
		m_btnSfx = -2;
		if (Btn(ID_SHOP_FIT0 + s, px + U(16), yy, nameW, U(36), row, ok, FALSE, U(13))) {
			BOOL done = FALSE;
			if (m_shopFit <= 2) {
				if (!ok) { TacSfx(TS_ERROR); return; }
				int stash = m_shopFitId;
				if (m_shopHold) {
					if (!GearBuy(m_save, m_shopFitId)) { TacSfx(TS_ERROR); return; }
					stash = m_save.gearN - 1;
					m_shopHold = 0;
	m_sellAsk = 0; m_sellKind = 0; m_sellId = 0; m_sellN = 1; m_sellMax = 1; m_sellFresh = 1; m_sellGo = 0;
					m_shopFitId = stash;
				}
				GearEquip(c, m_save, stash);
				done = TRUE;
			} else if (m_shopFit == 3) {
				if (m_shopHold) {
					if (!AccBuy(m_save, m_shopFitId - 1)) { TacSfx(TS_ERROR); return; }
					m_shopHold = 0;
	m_sellAsk = 0; m_sellKind = 0; m_sellId = 0; m_sellN = 1; m_sellMax = 1; m_sellFresh = 1; m_sellGo = 0;
				}
				int slot = EquippedAccId(c, 0) > 0 && EquippedAccId(c, 1) <= 0 ? 1 : 0;
				done = EquipAccId(c, slot, m_shopFitId);
			} else if (m_shopFit == 11) {
				if (m_shopHold) {
					if (!PasBuy(m_save, m_shopFitId)) { TacSfx(TS_ERROR); return; }
					m_shopHold = 0;
	m_sellAsk = 0; m_sellKind = 0; m_sellId = 0; m_sellN = 1; m_sellMax = 1; m_sellFresh = 1; m_sellGo = 0;
				}
				int slot = EquippedPasId(c, 0) > 0 && EquippedPasId(c, 1) <= 0 ? 1 : 0;
				done = EquipPasId(c, slot, m_shopFitId + 1);
			} else if (m_shopFit == 12) {
				if (m_shopHold) {
					if (SummonSpare(c, 0, m_shopFitId) < 1 && SummonSpare(c, 1, m_shopFitId) < 1) {
						if (!SummonBuy(m_save, m_shopFitId)) { TacSfx(TS_ERROR); return; }
					}
					m_shopHold = 0;
	m_sellAsk = 0; m_sellKind = 0; m_sellId = 0; m_sellN = 1; m_sellMax = 1; m_sellFresh = 1; m_sellGo = 0;
				}
				int slot = EquippedSummonId(c, 0) > 0 && EquippedSummonId(c, 1) <= 0 ? 1 : 0;
				done = EquipSummonId(c, slot, m_shopFitId + 1);
			} else if (IsCraftSuper(CRAFT_BASE + m_shopFitId)) {
				if (m_shopHold) {
					if (!BeadBuy(m_save, m_shopFitId)) { TacSfx(TS_ERROR); return; }
					m_shopHold = 0;
	m_sellAsk = 0; m_sellKind = 0; m_sellId = 0; m_sellN = 1; m_sellMax = 1; m_sellFresh = 1; m_sellGo = 0;
				}
				done = EquipBeadId(c, 3, m_shopFitId + 1);
			} else {
				m_shopWho = who[a + s];
				m_shopFit = 13;
				return;
			}
			if (!done) { TacSfx(TS_ERROR); return; }
			TacSfx(TS_OK_EQUIP);
			Persist();
			InvalidatePortraits();
			m_shopFit = 0;
			m_shopHold = 0;
	m_sellAsk = 0; m_sellKind = 0; m_sellId = 0; m_sellN = 1; m_sellMax = 1; m_sellFresh = 1; m_sellGo = 0;
			return;
		}
		if (Btn(ID_SHOP_DET0 + s, px + U(22) + nameW, yy, U(78), U(36), TT(TX_SHOP_DETAIL), TRUE, FALSE, U(12))) {
			m_partySel = who[a + s];
			m_partyBack = 1;
			EnterParty();
			return;
		}
		yy += U(40);
	}
	if (n < 1) m_r.HudText(TT(TX_SHOP_NOWEAR), px + pw * .5f, py + U(120), U(16), RGBA8(255, 180, 160), 1, 1);
	BOOL keep = m_shopHold && ((m_shopFit <= 2 && n > 0) || m_shopFit == 11 || m_shopFit == 12);
	if (keep) m_btnSfx = -2;
	if (keep && Btn(ID_SHOP_FIT_KEEP, px + U(16), py + ph - U(86), pw - U(200), U(32), TT(TX_SHOP_KEEP))) {
		BOOL bought = m_shopFit == 12 ? SummonBuy(m_save, m_shopFitId) : (m_shopFit == 11 ? PasBuy(m_save, m_shopFitId) : GearBuy(m_save, m_shopFitId));
		if (!bought) { TacSfx(TS_ERROR); return; }
		TacSfx(TS_OK_SHOP);
		Persist();
		m_shopFit = 0;
		m_shopHold = 0;
	m_sellAsk = 0; m_sellKind = 0; m_sellId = 0; m_sellN = 1; m_sellMax = 1; m_sellFresh = 1; m_sellGo = 0;
		return;
	}
	if (pages > 1) {
		wchar_t pg[32];
		swprintf_s(pg, L"%d / %d", m_shopFitPage + 1, pages);
		if (Btn(ID_SHOP_FIT_PREV, px + U(16), py + ph - U(46), U(64), U(32), L"◀")) m_shopFitPage = (m_shopFitPage + pages - 1) % pages;
		m_r.HudText(pg, px + U(120), py + ph - U(30), U(14), RGBA8(220, 220, 230), 0, 1);
		if (Btn(ID_SHOP_FIT_NEXT, px + U(168), py + ph - U(46), U(64), U(32), L"▶")) m_shopFitPage = (m_shopFitPage + 1) % pages;
	}
	if (Btn(ID_SHOP_FIT_NO, px + pw - U(180), py + ph - U(46), U(160), U(32), TT(TX_EV_LATER))) { m_shopFit = 0; m_shopHold = 0; }
}

static DWORD ShopTierTint(int tier)
{
	if (tier <= 0) return 0;
	if (tier == 1) return RGBA8(42, 118, 96, 238);
	if (tier == 2) return RGBA8(138, 108, 46, 238);
	return RGBA8(124, 62, 108, 238);
}
static void ShopRank(int shopKind, int id, int gearIsId, int* price, int* kind, int* tier)
{
	*price = 0;
	*kind = 0;
	*tier = 0;
	if (shopKind == 6) {
		int root = PasRoot(id);
		*price = PasPrice(root);
		*kind = root;
		*tier = PasTierOf(id);
	} else if (shopKind == 4) {
		int root = AccRoot(id);
		*price = AccPrice(root);
		*kind = root;
		*tier = AccTierOf(id);
	} else if (shopKind == 0 || shopKind == 1) {
		int gid = gearIsId ? id : id + 1;
		int root = GearRootId(gid);
		const GearDef* g = GearOf(root);
		*price = g ? g->price : 0;
		*kind = root;
		*tier = GearTierOf(gid);
	} else if (shopKind == 7) {
		*price = SummonPrice(id);
		*kind = SummonRank(id);
		*tier = SummonFx(id);
	} else if (shopKind == 2) {
		const GoodDef* g = GoodAt(id);
		if (!g) return;
		*price = g->price;
		*kind = g->item;
		*tier = g->extra;
	} else if (shopKind == 5) {
		const SkillDef& sd = SkillInfo(CRAFT_BASE + id);
		*price = CraftStoneCost(id);
		*kind = sd.kind;
		*tier = sd.element;
	} else if (shopKind == 3) {
		// 並び替えは値段だけ使う。名前を8文字に書くと swprintf_s が落ちる。
		int ct = 0, pr = 0;
		TrophyNameOf(id, NULL, 0, &ct, &pr);
		*price = pr;
		*kind = id;
	}
}
static int ShopSortCmp(void* ctx, const void* pa, const void* pb)
{
	const int* c = (const int*)ctx;
	int ia = *(const int*)pa, ib = *(const int*)pb;
	int ap, ak, at, bp, bk, bt;
	ShopRank(c[0], ia, c[1], &ap, &ak, &at);
	ShopRank(c[0], ib, c[1], &bp, &bk, &bt);
	if (ap != bp) return ap < bp ? -1 : 1;
	if (ak != bk) return ak < bk ? -1 : 1;
	if (at != bt) return at < bt ? -1 : 1;
	if (ia != ib) return ia < ib ? -1 : 1;
	return 0;
}
static void ShopSortIds(int* ids, int n, int shopKind, int gearIsId)
{
	if (!ids || n < 2) return;
	int pin = 0;
	if (!gearIsId) while (pin < n && ids[pin] < 0) pin++;
	if (n - pin < 2) return;
	int ctx[2] = { shopKind, gearIsId };
	qsort_s(ids + pin, (size_t)(n - pin), sizeof(int), ShopSortCmp, ctx);
}

static int CommitSell(SaveData& s, int kind, int id, int n)
{
	if (n < 1) return 0;
	int sold = 0;
	for (int k = 0; k < n; k++) {
		BOOL ok = FALSE;
		if (kind == 5) ok = BeadSell(id);
		else if (kind == 6) {
			int back = max(1, PasPrice(id) / 2);
			if (PasSell(id)) { s.gold += back; ok = TRUE; }
		} else if (kind == 7) {
			int back = max(1, SummonPrice(id) / 2);
			if (SummonSell(id)) { s.gold += back; ok = TRUE; }
		} else if (kind == 4) {
			int back = max(1, AccPrice(id) / 2);
			if (AccSell(id)) { s.gold += back; ok = TRUE; }
		} else if (kind == 2) {
			const GoodDef* gd = GoodAt(id);
			if (gd && GoodTake(s, id)) { s.gold += max(1, gd->price / 2); ok = TRUE; }
		} else if (kind == 8) {
			int found = -1;
			for (int i = s.gearN - 1; i >= 0; i--) if (s.gearId[i] == id) { found = i; break; }
			if (found >= 0) ok = GearSellAt(s, found);
		}
		if (!ok) break;
		sold++;
	}
	return sold;
}

static void ShopFightStats(const CharData& c, int gearId, int accSlot, int accId, int out[S_COUNT])
{
	CharData t = c;
	if (gearId > 0) {
		const GearDef* g = GearOf(gearId);
		if (g) t.reserved[g->kind ? 7 : 6] = gearId;
	}
	Unit u{};
	u.monster = -1;
	u.alive = 1;
	u.ch = t;
	CraftBindUnit(u);
	if (accId > 0 && accSlot >= 0 && accSlot < 2) u.accEq[accSlot] = accId;
	for (int s = 0; s < S_COUNT; s++) out[s] = UnitStat(u, s);
}

void Game::DrawShopRosterLayer(int mode, int line, int tier, const GearDef* gear, int accId, float ax, float ay, float aw, float ah)
{
	struct Row { int who, can; int cur[S_COUNT]; int nxt[S_COUNT]; };
	Row row[MAX_ROSTER];
	int n = 0;
	for (int i = 0; i < MAX_ROSTER; i++) {
		const CharData& c = m_save.roster[i];
		if (!c.used) continue;
		int ln = ClassLine(c.cls);
		int can = 0;
		if (mode == 1) can = ln == line;
		else if (mode == 2) can = ln == line && ClassTier(c.cls) >= tier;
		else if (mode == 3) can = gear && GearCanWear(c.cls, gear);
		else can = 1;
		if ((mode == 1 || mode == 2) && ln != line) continue;
		if (!can) continue;
		if (n >= MAX_ROSTER) break;
		row[n].who = i;
		row[n].can = can;
		ShopFightStats(c, 0, -1, 0, row[n].cur);
		if ((mode == 3 && can && gear) || (mode == 4 && accId > 0)) {
			int slot = -1;
			int gid = 0;
			int aid = 0;
			if (mode == 3) gid = 0;
			if (mode == 3) {
				for (int id = 1; id <= GearCount(); id++) if (GearOf(id) == gear) { gid = id; break; }
			} else {
				slot = (EquippedAccId(c, 0) > 0 && EquippedAccId(c, 1) <= 0) ? 1 : 0;
				aid = accId;
			}
			ShopFightStats(c, gid, slot, aid, row[n].nxt);
		} else {
			for (int s = 0; s < S_COUNT; s++) row[n].nxt[s] = row[n].cur[s];
		}
		n++;
	}
	for (int a = 1; a < n; a++) {
		Row v = row[a];
		int b = a;
		int lv = m_save.roster[v.who].lv;
		while (b > 0 && (row[b - 1].can < v.can || (row[b - 1].can == v.can && m_save.roster[row[b - 1].who].lv < lv))) {
			row[b] = row[b - 1];
			b--;
		}
		row[b] = v;
	}
	const wchar_t* head = L"";
	if (mode == 1) head = ClassName(line == 0 ? C_SOLDIER : line == 1 ? C_FIGHTER : line == 2 ? C_ARCHER : line == 3 ? C_THIEF : line == 4 ? C_MAGE : C_CLERIC);
	else if (mode == 2) {
		static const int tierCls[6][3] = {
			{ C_SOLDIER, C_PALADIN, C_HERO },
			{ C_FIGHTER, C_BERSERKER, C_GLADIATOR },
			{ C_ARCHER, C_SNIPER, C_PHANTOM },
			{ C_THIEF, C_ASSASSIN, C_SHADOW },
			{ C_MAGE, C_WIZARD, C_ARCHMAGE },
			{ C_CLERIC, C_BISHOP, C_SAINT }
		};
		static const int rankLine[6] = { 0, 6, 3, 7, 1, 2 };
		int cls = tier <= 3 ? tierCls[line][tier - 1] : C_PLAYER_COUNT + rankLine[line] * TAC_RANK_N + (tier - 4);
		head = ClassName(cls);
	} else if (mode == 3 && gear) head = GearName(0);
	else if (mode == 4) head = AccName(accId);
	wchar_t title[160];
	if (mode == 3 && gear) {
		int gid = 0;
		for (int id = 1; id <= GearCount(); id++) if (GearOf(id) == gear) { gid = id; break; }
		swprintf_s(title, L"%s", gid ? GearName(gid) : L"");
	} else swprintf_s(title, L"%s", head ? head : L"");
	const float px = U(12);
	const float rowH = U(22);
	int capN = (int)((m_h * 0.58f) / rowH);
	if (capN < 4) capN = 4;
	if (capN > 18) capN = 18;
	int shown = n < capN ? n : capN;
	int extra = n - shown;
	float pw = min(U(820.f), (float)m_w - U(16));
	float ph = U(34) + (shown < 1 ? 1 : shown) * rowH + (extra > 0 ? rowH : 0) + U(14);
	const float gap = U(18);
	const float margin = U(8);
	float lx = ax;
	if (lx + pw > (float)m_w - margin) lx = (float)m_w - pw - margin;
	if (lx < margin) lx = margin;
	float below = ay + ah + gap;
	float above = ay - ph - gap;
	BOOL belowOk = below + ph <= (float)m_h - margin;
	BOOL aboveOk = above >= margin;
	float ly;
	if (ay + ah * 0.5f < (float)m_h * 0.45f) {
		if (belowOk) ly = below;
		else if (aboveOk) ly = above;
		else ly = margin;
	} else {
		if (aboveOk) ly = above;
		else if (belowOk) ly = below;
		else ly = (float)m_h - ph - margin;
	}
	if (ly < margin) ly = margin;
	if (ly + ph > (float)m_h - margin) ly = (float)m_h - ph - margin;
	m_r.HudPanel(lx, ly, pw, ph, RGBA8(16, 20, 34, 200), RGBA8(212, 176, 96));
	m_r.HudText(title, lx + U(12), ly + U(16), U(15), RGBA8(255, 226, 150), 0, 1);
	if (mode == 3 || mode == 4) {
		const wchar_t* leg = LangPick14(
			L"⬆上昇  ⬇低下  ➔同じ",
			L"⬆ up   ⬇ down   ➔ same",
			L"⬆ hausse  ⬇ baisse  ➔ égal",
			L"⬆ sale  ⬇ scende  ➔ uguale",
			L"⬆ sube  ⬇ baja  ➔ igual",
			L"⬆ 상승  ⬇ 하락  ➔ 같음",
			L"⬆上升  ⬇下降  ➔不变",
			L"⬆ أعلى  ⬇ أدنى  ➔ نفسه",
			L"⬆ выше  ⬇ ниже  ➔ то же",
			L"⬆ rauf  ⬇ runter  ➔ gleich",
			L"⬆ sobe  ⬇ desce  ➔ igual",
			L"⬆ omhoog  ⬇ omlaag  ➔ gelijk",
			L"⬆ w górę  ⬇ w dół  ➔ bez zmian",
			L"⬆ artar  ⬇ azalır  ➔ aynı");
		m_r.HudText(leg, lx + pw - U(12), ly + U(16), U(12), RGBA8(210, 214, 224), 2, 0);
	}
	if (shown < 1) {
		m_r.HudText(TT(TX_SHOP_NOWEAR), lx + U(12), ly + U(42), U(13), RGBA8(255, 180, 160), 0, 0);
		return;
	}
	static const int kSt[] = { S_HP, S_MP, S_STR, S_MAG, S_DEF, S_RES };
	float yy = ly + U(32);
	for (int i = 0; i < shown; i++) {
		const Row& r = row[i];
		const CharData& c = m_save.roster[r.who];
		DWORD nameC = RGBA8(214, 244, 220);
		DWORD dim = RGBA8(186, 198, 214);
		float x = lx + U(10);
		m_r.HudRect(x, yy - U(8), U(4), U(16), RGBA8(96, 214, 128));
		x += U(10);
		wchar_t mark[8];
		swprintf_s(mark, L"○ ");
		m_r.HudText(mark, x, yy, px, RGBA8(120, 220, 140), 0, 1);
		x += m_r.TextWidth(mark, px, 1);
		float namePx = FitTextPx(c.name, U(108), px, 1);
		m_r.HudText(c.name, x, yy, namePx, nameC, 0, 1);
		x += U(112);
		const wchar_t* cn = ClassName(c.cls);
		float cpx = FitTextPx(cn, U(108), px, 0);
		m_r.HudText(cn, x, yy, cpx, dim, 0, 0);
		x += U(114);
		for (int k = 0; k < 6; k++) {
			int s = kSt[k];
			if (x > lx + pw - U(70)) break;
			int cur = r.cur[s];
			int nxt = r.nxt[s];
			int bonus = cur - c.stat[s];
			wchar_t cell[48];
			DWORD col = dim;
			if (mode == 3 || mode == 4) {
				const wchar_t* ar = L"➔";
				col = RGBA8(176, 182, 194);
				if (r.can && nxt > cur) { ar = L"⬆"; col = RGBA8(96, 220, 130); }
				else if (r.can && nxt < cur) { ar = L"⬇"; col = RGBA8(240, 96, 96); }
				swprintf_s(cell, L"%s%d%s ", TT(StatNameTx(s)), r.can ? nxt : cur, ar);
			} else if (bonus > 0) {
				swprintf_s(cell, L"%s%d(+%d) ", TT(StatNameTx(s)), cur, bonus);
				col = RGBA8(255, 214, 120);
			} else if (bonus < 0) {
				swprintf_s(cell, L"%s%d(%d) ", TT(StatNameTx(s)), cur, bonus);
				col = RGBA8(240, 130, 120);
			} else swprintf_s(cell, L"%s%d ", TT(StatNameTx(s)), cur);
			m_r.HudText(cell, x, yy, px, col, 0, 0);
			x += m_r.TextWidth(cell, px, 0) + U(2);
		}
		yy += rowH;
	}
	if (extra > 0) {
		wchar_t more[64];
		swprintf_s(more, LangPick14(L"ほか %d", L"+%d more", L"+%d", L"+%d", L"+%d", L"외 %d", L"另有 %d", L"+%d", L"ещё %d", L"+%d", L"+%d", L"+%d", L"+%d", L"+%d"), extra);
		m_r.HudText(more, lx + U(12), yy, U(12), RGBA8(180, 186, 200), 0, 0);
	}
}

static BOOL ShopWordChar(wchar_t c)
{
	if ((c >= L'A' && c <= L'Z') || (c >= L'a' && c <= L'z') || (c >= L'0' && c <= L'9')) return TRUE;
	if (c >= 0x3040 && c <= 0x30FF) return TRUE;
	if (c >= 0x4E00 && c <= 0x9FFF) return TRUE;
	if (c >= 0xAC00 && c <= 0xD7AF) return TRUE;
	if (c >= 0x0400 && c <= 0x04FF) return TRUE;
	if (c >= 0x0600 && c <= 0x06FF) return TRUE;
	return FALSE;
}

static BOOL ShopLabelHit(const wchar_t* label, const wchar_t* q)
{
	if (!label || !q || !q[0]) return FALSE;
	const wchar_t* a = label;
	const wchar_t* b = q;
	while (*a && *b && FoldCh(*a) == FoldCh(*b)) { a++; b++; }
	return *b == 0;
}

static BOOL ShopBoundHit(const wchar_t* hay, const wchar_t* q)
{
	if (!hay || !q || !q[0]) return FALSE;
	BOOL qCjk = (q[0] >= 0x3040 && q[0] <= 0x30FF) || (q[0] >= 0x4E00 && q[0] <= 0x9FFF) || (q[0] >= 0xAC00 && q[0] <= 0xD7AF);
	for (const wchar_t* s = hay; *s; s++) {
		const wchar_t* a = s;
		const wchar_t* b = q;
		while (*a && *b && FoldCh(*a) == FoldCh(*b)) { a++; b++; }
		if (*b) continue;
		if (qCjk && s > hay && ShopWordChar(s[-1])) continue;
		return TRUE;
	}
	return FALSE;
}

static const wchar_t* kStatW[20][14] = {
	{ L"HP", L"HP", L"PV", L"PS", L"PV", L"HP", L"HP", L"الصحة", L"ОЗ", L"LP", L"PV", L"LP", L"PŻ", L"CP" },
	{ L"MP", L"MP", L"PM", L"PM", L"PM", L"MP", L"MP", L"المانا", L"ОМ", L"MP", L"PM", L"MP", L"PM", L"MP" },
	{ L"力", L"STR", L"FOR", L"FOR", L"FUE", L"힘", L"力量", L"القوة", L"СИЛ", L"STÄ", L"FOR", L"KRA", L"SIŁ", L"GÜÇ" },
	{ L"守備", L"DEF", L"DÉF", L"DIF", L"DEF", L"수비", L"防御", L"الدفاع", L"ЗАЩ", L"VER", L"DEF", L"VER", L"OBR", L"SAV" },
	{ L"魔力", L"MAG", L"MAG", L"MAG", L"MAG", L"마력", L"魔力", L"السحر", L"МАГ", L"MAG", L"MAG", L"MAG", L"MAG", L"BÜY" },
	{ L"魔防", L"RES", L"RÉS", L"RES", L"RES", L"마방", L"魔防", L"المقاومة", L"СОП", L"WID", L"RES", L"WEE", L"ODP", L"DİR" },
	{ L"素早さ", L"AGI", L"AGI", L"AGI", L"AGI", L"민첩", L"敏捷", L"الرشاقة", L"ЛОВ", L"GEW", L"AGI", L"BEH", L"ZWI", L"ÇEV" },
	{ L"技", L"DEX", L"DEX", L"DES", L"DES", L"기술", L"技巧", L"المهارة", L"ТЕХ", L"GES", L"DES", L"VAA", L"ZRĘ", L"BEC" },
	{ L"運", L"LUK", L"CHA", L"FOR", L"SUE", L"운", L"幸运", L"الحظ", L"УДЧ", L"GLÜ", L"SOR", L"GEL", L"SZC", L"ŞAN" },
	{ L"移動", L"MOV", L"DÉP", L"MOV", L"MOV", L"이동", L"移动", L"الحركة", L"ХОД", L"BEW", L"MOV", L"BEW", L"RUCH", L"HRK" },
	{ L"跳躍", L"JMP", L"SAU", L"SAL", L"SAL", L"도약", L"跳跃", L"القفز", L"ПРЖ", L"SPR", L"PUL", L"SPR", L"SKO", L"ZLP" },
	{ L"命中", L"HIT", L"PRÉ", L"PRE", L"PRE", L"명중", L"命中", L"الإصابة", L"МЕТ", L"TRF", L"ACE", L"TRF", L"CEL", L"İSB" },
	{ L"回避", L"AVO", L"ESQ", L"SCH", L"ESQ", L"회피", L"回避", L"التفادي", L"УКЛ", L"AUS", L"ESQ", L"ONT", L"UNI", L"SAV" },
	{ L"会心", L"CRT", L"CRI", L"CRI", L"CRÍ", L"치명", L"会心", L"حرج", L"КРИ", L"KRI", L"CRÍ", L"KRI", L"KRY", L"KRT" },
	{ L"軽減", L"GRD", L"GAR", L"PAR", L"PAR", L"경감", L"减轻", L"التخفيف", L"СМЯ", L"MIN", L"RED", L"VER", L"RED", L"AZL" },
	{ L"再生", L"RCV", L"RÉG", L"RIG", L"REG", L"재생", L"再生", L"التجدد", L"РЕГ", L"REG", L"REG", L"HER", L"REG", L"YEN" },
	{ L"魔回", L"MPR", L"RM", L"RM", L"RM", L"마회", L"魔回", L"استرداد", L"ВОМ", L"MPR", L"RM", L"MPH", L"OMP", L"MPY" },
	{ L"気合", L"CPL", L"CRI", L"SLN", L"ÁN", L"기합", L"气势", L"الهمة", L"ДУХ", L"KMP", L"ÁN", L"STR", L"DUC", L"GAZ" },
	{ L"射程", L"RNG", L"POR", L"GIT", L"ALC", L"사정", L"射程", L"المدى", L"ДАЛ", L"RCH", L"ALC", L"BER", L"ZAS", L"MNZ" },
	{ L"貫通", L"PEN", L"PÉN", L"PEN", L"PEN", L"관통", L"贯通", L"الاختراق", L"ПРО", L"DRC", L"PEN", L"DOR", L"PRZ", L"DEL" },
};

static BOOL ShopTextHit(int kind, int id, const wchar_t* q)
{
	const wchar_t* name = L"";
	wchar_t own[640];
	own[0] = 0;
	const wchar_t* desc = NULL;
	if (kind == 0 || kind == 1) {
		name = GearName(id + 1);
		const GearDef* g = GearOf(id + 1);
		if (g) { GearTipText(g, own, 640, id + 1); desc = own; }
	} else if (kind == 2 && id >= 0) {
		name = GoodFace(id);
		desc = GoodDesc(id);
	} else if (kind == 2) {
		name = id == -1 ? TT(TX_TICKET_PT) : (id == -2 ? TT(TX_TICKET_RS) : TT(TX_STONE));
	} else if (kind == 3) {
		TrophyNameOf(id, own, 80, NULL, NULL);
		name = own;
	} else if (kind == 4) {
		name = AccName(id + 1);
		AccTipText(id + 1, own, 640);
		desc = own;
	} else if (kind == 5) {
		name = CraftName(id);
		desc = CraftDesc(id);
	} else if (kind == 6) {
		name = PasName(id + 1);
		desc = PasDesc(id + 1);
	} else if (kind == 7) {
		name = SummonName(id + 1);
		desc = SummonDesc(id + 1);
	}
	if (TextHas(name, q)) return TRUE;
	if (desc && ShopBoundHit(desc, q)) return TRUE;
	for (int s = 0; s < S_COUNT; s++) {
		if (!CatalogRaises(kind, id, s)) continue;
		for (int lang = 0; lang < 14; lang++) if (ShopLabelHit(kStatW[s][lang], q)) return TRUE;
	}
	return FALSE;
}

static int ShopSerSlot(int kind, int line, int sup)
{
	if (line < 0) line = 0;
	if (line > 6) line = 6;
	if (kind == 0) return line;
	if (kind == 1) return 7 + line;
	if (kind == 5) return 14 + line * 2 + (sup ? 1 : 0);
	if (kind == 2) return 28;
	if (kind == 3) return 29;
	if (kind == 4) return 30;
	if (kind == 6) return 31;
	if (kind == 7) return 32;
	return 33;
}

static int ShopItemTier(int kind, int id)
{
	if (kind == 6) return PasTierOf(id);
	if (kind == 4) return AccTierOf(id);
	if (kind == 0 || kind == 1) return GearTierOf(id + 1);
	return 0;
}

static int ShopItemRoot(int kind, int id)
{
	if (kind == 6) return PasRoot(id);
	if (kind == 4) return AccRoot(id);
	if (kind == 0 || kind == 1) return GearRootId(id + 1);
	return id;
}

static BOOL ShopSerSeen(int slot, int root)
{
	for (int i = 0; i < s_shopRevN; i++)
		if (s_shopRevSlot[i] == slot && s_shopRevRoot[i] == root) return TRUE;
	return FALSE;
}

static void ShopSerReveal(int slot, int root)
{
	if (slot < 0 || slot >= kShopSerSlots) return;
	if (ShopSerSeen(slot, root)) return;
	if (s_shopRevN >= kShopSerRev) {
		memmove(s_shopRevSlot, s_shopRevSlot + 1, sizeof(int) * (kShopSerRev - 1));
		memmove(s_shopRevRoot, s_shopRevRoot + 1, sizeof(int) * (kShopSerRev - 1));
		s_shopRevN = kShopSerRev - 1;
	}
	s_shopRevSlot[s_shopRevN] = slot;
	s_shopRevRoot[s_shopRevN] = root;
	s_shopRevN++;
}

static BOOL ShopTierOn(int kind, int id, int slot)
{
	int tier = ShopItemTier(kind, id);
	if (tier <= 0) return TRUE;
	if (slot < 0 || slot >= kShopSerSlots) return TRUE;
	if (tier <= 3 && (s_shopSer[slot] & (1u << (tier - 1)))) return TRUE;
	return ShopSerSeen(slot, ShopItemRoot(kind, id));
}

static BOOL ShopSerAsk(int kind, int id, int slot)
{
	if (kind != 0 && kind != 1 && kind != 4 && kind != 6) return FALSE;
	if (ShopItemTier(kind, id) != 0) return FALSE;
	if (slot < 0 || slot >= kShopSerSlots) return FALSE;
	if ((s_shopSer[slot] & 7) == 7) return FALSE;
	if (ShopSerSeen(slot, ShopItemRoot(kind, id))) return FALSE;
	return TRUE;
}

static void ShopSerHide()
{
	s_shopRevN = 0;
	s_shopSerPend = 0;
	s_shopSerPendSlot = 0;
	s_shopSerPendRoot = 0;
	s_shopSerJump = 0;
	s_shopSerAim = -2;
}

void TacShopSerReset()
{
	memset(s_shopSer, 0, sizeof(s_shopSer));
	ShopSerHide();
}

static BOOL ShopShown(int kind, int id, const wchar_t* q, unsigned mask)
{
	if (mask) {
		BOOL any = FALSE;
		for (int s = 0; s < S_COUNT; s++) {
			if ((mask & (1u << s)) && CatalogRaises(kind, id, s)) { any = TRUE; break; }
		}
		if (!any) return FALSE;
	}
	if (!q || !q[0]) return TRUE;
	return ShopTextHit(kind, id, q);
}

void Game::DrawShop()
{
	if (!m_sellAsk && m_textFocus == 3) m_textFocus = 0;
	if (m_sellGo && m_sellAsk) {
		m_sellGo = 0;
		int n = CommitSell(m_save, m_sellKind, m_sellId, m_sellN);
		m_sellAsk = 0;
		m_textFocus = 0;
		if (n > 0) { TacSfx(TS_OK_SELL); Persist(); }
		else TacSfx(TS_ERROR);
		return;
	}
	BOOL ask = m_sellAsk != 0;
	BOOL fit = m_shopFit > 0 || m_shopHold > 0;
	BOOL savedClick = m_click;
	int savedAct = m_activateId;
	if (fit || ask) { m_click = FALSE; m_activateId = -1; }
	if (m_shopFit == 14 && m_focusId != ID_SHOP_ASK_NO) m_focusId = ID_SHOP_ASK_YES;
	float w = min((float)m_w - U(40), U(980)), h = (float)m_h - U(30);
	float x = ((float)m_w - w) * .5f, y = U(16);
	Panel(x, y, w, h);
	wchar_t title[96];
	swprintf_s(title, L"%s    %s %s", TT(TX_SHOP), TT(TX_GOLD), TacNum(m_save.gold));
	m_r.HudText(title, x + w * .5f, y + U(22), FitTextPx(title, w - U(24), U(20), 1), RGBA8(255, 226, 150), 1, 1);
	static const int lineCls[6] = { C_SOLDIER, C_FIGHTER, C_ARCHER, C_THIEF, C_MAGE, C_CLERIC };
	int whoMode = 0, whoLine = 0, whoTier = 0, whoAcc = 0;
	const GearDef* whoGear = NULL;
	float whoAx = 0, whoAy = 0, whoAw = 0, whoAh = 0;
	float tx = x + U(12);
	float step = min(U(108.f), (w - U(24)) / 7.f);
	for (int i = 0; i < 7; i++) {
		const wchar_t* lab = i < 6 ? ClassName(lineCls[i]) : TT(TX_SHOP_FREE);
		int id = i < 6 ? ID_SHOP_LINE0 + i : ID_SHOP_FREE;
		if (Btn(id, tx, y + U(40), step - U(4), U(28), lab, TRUE, m_shopLine == i, U(12))) {
			m_shopLine = i; m_shopTier = 0; m_shopPage = 0; m_shopSellPage = 0;
			if (i == 6) { if (m_shopKind != 4 && m_shopKind != 6 && m_shopKind != 7) m_shopKind = 5; }
			else if (m_shopKind == 2) m_shopKind = 0;
		}
		if (i < 6 && (Hit(tx, y + U(40), step - U(4), U(28)) || (m_navMode && m_focusId == id))) {
			whoMode = 1; whoLine = i; whoAx = tx; whoAy = y + U(40); whoAw = step - U(4); whoAh = U(28);
		}
		tx += step;
	}
	float ky = y + U(74);
	float sellX = x + w * .66f;
	float tab0 = x + U(16);
	float gap = U(6);
	float avail = sellX - tab0 - U(12);
	static const int kindTx[7] = { TX_SHOP_WPN, TX_SHOP_ARM, TX_SHOP_GOODS, TX_SHOP_PART, TX_SHOP_ACC, TX_SHOP_BEAD, TX_SHOP_PAS };
	float bw = (avail - gap * 7.f) / 8.f;
	if (bw < U(8)) bw = U(8);
	float kfs = U(12);
	if (bw < kfs * 4.6f) kfs = max(U(8.f), bw / 4.6f);
	for (int i = 0; i < 8; i++) {
		const wchar_t* klab = i < 7 ? TT(kindTx[i]) : SummonWord();
		if (Btn(ID_SHOP_KIND0 + i, tab0 + (bw + gap) * i, ky, bw, U(28), klab, TRUE, m_shopKind == i, kfs)) {
			m_shopKind = i; m_shopPage = 0; m_shopSellPage = 0;
		}
	}
	const BOOL gearTab = (m_shopKind == 0 || m_shopKind == 1);
	const float rowH = gearTab ? U(50.f) : U(30.f);
	const float rowStep = gearTab ? U(54.f) : U(34.f);
	float listTop = ky + U(36);
	{
		float boxL = x + U(16);
		float boxR = sellX - U(8);
		float bh = U(26);
		float clearW = U(32);
		float gapb = U(4);
		float findW = boxR - boxL - clearW - gapb;
		if (findW < U(80)) findW = U(80);
		BOOL foc = m_textFocus == 5;
		UiBtn findBtn = { ID_SHOP_FIND, boxL, listTop, findW, bh, 1, 0 };
		m_btns.push_back(findBtn);
		if (ClickIn(boxL, listTop, findW, bh) || m_activateId == ID_SHOP_FIND) {
			if (m_textFocus != 5) {
				m_textFocus = 5;
				m_textCaret = TacWLen(m_shopFind);
				m_imeComp[0] = 0;
				m_textReload = 1;
			}
			m_activateId = -1;
		}
		BOOL nf = m_navMode && m_focusId == ID_SHOP_FIND;
		TacMarkBox(m_textBox, boxL, listTop, findW, bh);
		m_textPx = U(13);
		m_textPad = U(8);
		m_r.HudRect(boxL, listTop, findW, bh, foc ? RGBA8(40, 46, 80, 240) : RGBA8(20, 24, 44, 230));
		m_r.HudFrame(boxL, listTop, findW, bh, U(1.5f), foc || nf ? RGBA8(255, 230, 150) : RGBA8(120, 104, 74));
		wchar_t box[64];
		const wchar_t* hint = LangPick14(L"名前・効果", L"Name or effect", L"Nom ou effet", L"Nome o effetto", L"Nombre o efecto", L"이름·효과", L"名字或效果", L"الاسم أو الأثر", L"Имя или эффект", L"Name oder Wirkung", L"Nome ou efeito", L"Naam of effect", L"Nazwa lub efekt", L"Ad veya etki");
		if (foc) TacCaretStr(box, 64, m_shopFind, m_textCaret, m_imeComp, fmodf(m_time, 1.f) < .5f);
		else if (m_shopFind[0]) wcsncpy_s(box, m_shopFind, _TRUNCATE);
		else wcsncpy_s(box, hint, _TRUNCATE);
		m_r.HudText(box, boxL + U(8), listTop + bh * .5f, U(13), (!foc && !m_shopFind[0]) ? RGBA8(140, 140, 150) : RGBA8(255, 255, 255), 0, 1);
		if (Btn(ID_SHOP_FINDX, boxL + findW + gapb, listTop, clearW, bh, L"×", m_shopFind[0] != 0, FALSE, U(16))) {
			m_shopFind[0] = 0;
			m_shopPage = 0;
			m_textFocus = 5;
			m_textCaret = 0;
			m_imeComp[0] = 0;
			m_textReload = 1;
		}
		listTop += bh + gapb;
		float cx = boxL, cy = listTop, ch = U(22), cgap = U(3);
		const wchar_t* allLab = LangPick14(L"全", L"All", L"Tous", L"Tutti", L"Todo", L"전체", L"全部", L"الكل", L"Все", L"Alle", L"Tudo", L"Alles", L"Wszystko", L"Tümü");
		auto place = [&](int id, const wchar_t* lab, BOOL on) -> BOOL {
			float tw = m_r.TextWidth(lab, U(11), 0) + U(14);
			if (tw < U(32)) tw = U(32);
			if (cx > boxL && cx + tw > boxR) { cx = boxL; cy += ch + cgap; }
			BOOL hit = Btn(id, cx, cy, tw, ch, lab, TRUE, on, U(11));
			cx += tw + cgap;
			return hit;
		};
		if (place(ID_SHOP_ALL, allLab, m_shopStat == 0) && m_shopStat) { m_shopStat = 0; m_shopPage = 0; }
		for (int s = 0; s < S_COUNT; s++) {
			BOOL on = (m_shopStat & (1u << s)) != 0;
			if (place(ID_SHOP_STAT0 + s, TT(StatNameTx(s)), on)) {
				m_shopStat ^= (1u << s);
				m_shopPage = 0;
			}
		}
		{
			const wchar_t* serLab[3] = {
				LangPick14(L"改", L"Rev", L"Rév", L"Rev", L"Rev", L"개", L"改", L"تعديل", L"Изм", L"Rev", L"Rev", L"Rev", L"Popr", L"Ek"),
				LangPick14(L"聖", L"Holy", L"Sacré", L"Sacro", L"Santo", L"성", L"圣", L"مقدس", L"Свят", L"Heilig", L"Sacro", L"Heilig", L"Święty", L"Kutsal"),
				LangPick14(L"女神", L"Goddess", L"Déesse", L"Dea", L"Diosa", L"여신", L"女神", L"إلهة", L"Богиня", L"Göttin", L"Deusa", L"Godin", L"Bogini", L"Tanrıça")
			};
			float needW = 0;
			for (int t = 0; t < 3; t++) {
				float tw = m_r.TextWidth(serLab[t], U(11), 0) + U(14);
				if (tw < U(32)) tw = U(32);
				needW += tw + cgap;
			}
			if (cx > boxL && cx + U(18) + needW > boxR + cgap) { cx = boxL; cy += ch + cgap; }
			else if (cx > boxL) cx += U(18);
			int serSlot = ShopSerSlot(m_shopKind, m_shopLine, m_shopSuper);
			for (int t = 0; t < 3; t++) {
				BOOL on = (s_shopSer[serSlot] & (1u << t)) != 0;
				if (place(ID_SHOP_SER0 + t, serLab[t], on)) {
					s_shopSer[serSlot] ^= (unsigned char)(1u << t);
					m_shopPage = 0;
					s_shopSerAim = 0;
				}
			}
		}
		listTop = cy + ch + U(6);
	}
	if (m_shopKind == 5) {
		float fw = U(150);
		if (Btn(ID_SHOP_ART, x + U(16), listTop, fw, U(28), TT(TX_CRAFT), TRUE, m_shopSuper == 0, U(13))) { m_shopSuper = 0; m_shopPage = 0; }
		if (Btn(ID_SHOP_OUGI, x + U(24) + fw, listTop, fw, U(28), TT(TX_OUGI), TRUE, m_shopSuper != 0, U(13))) { m_shopSuper = 1; m_shopPage = 0; }
		listTop += U(34);
	}
	if (gearTab && m_shopLine >= 0 && m_shopLine < 6) {
		static const int tierCls[6][3] = {
			{ C_SOLDIER, C_PALADIN, C_HERO },
			{ C_FIGHTER, C_BERSERKER, C_GLADIATOR },
			{ C_ARCHER, C_SNIPER, C_PHANTOM },
			{ C_THIEF, C_ASSASSIN, C_SHADOW },
			{ C_MAGE, C_WIZARD, C_ARCHMAGE },
			{ C_CLERIC, C_BISHOP, C_SAINT }
		};
		static const int rankLine[6] = { 0, 6, 3, 7, 1, 2 };
		float leftSpan = sellX - (x + U(16)) - U(8);
		float twb = (leftSpan - gap * 9.f) / 10.f;
		if (twb < U(8)) twb = U(8);
		float tfs = U(10);
		if (twb < tfs * 5.2f) tfs = max(U(8.f), twb / 5.4f);
		for (int t = 0; t < 10; t++) {
			int cls = t < 3 ? tierCls[m_shopLine][t] : C_PLAYER_COUNT + rankLine[m_shopLine] * TAC_RANK_N + (t - 3);
			int on = m_shopTier == t + 1;
			float tbx = x + U(16) + (twb + gap) * t;
			if (Btn(ID_SHOP_TIER0 + t, tbx, listTop, twb, U(24), ClassName(cls), TRUE, on, tfs)) {
				m_shopTier = on ? 0 : t + 1;
				m_shopPage = 0;
			}
			if (Hit(tbx, listTop, twb, U(24)) || (m_navMode && m_focusId == ID_SHOP_TIER0 + t)) {
				whoMode = 2; whoLine = m_shopLine; whoTier = t + 1; whoAx = tbx; whoAy = listTop; whoAw = twb; whoAh = U(24);
			}
		}
		listTop += U(28);
	}
	if (m_shopKind == 4) {
		const wchar_t* bandL[4] = {
			LangPick14(L"全", L"All", L"Tous", L"Tutti", L"Todo", L"전체", L"全部", L"الكل", L"Все", L"Alle", L"Tudo", L"Alles", L"Wszystko", L"Tümü"),
			LangPick14(L"千未満", L"Under 1,000", L"Moins de 1 000", L"Sotto 1.000", L"Menos de 1.000", L"1천 미만", L"千以下", L"أقل من 1000", L"До 1 000", L"Unter 1.000", L"Abaixo de 1.000", L"Onder 1.000", L"Poniżej 1 000", L"1.000 altı"),
			LangPick14(L"千〜十万", L"1,000–100,000", L"1 000–100 000", L"1.000–100.000", L"1.000–100.000", L"1천–10만", L"千到十万", L"1000–100000", L"1 000–100 000", L"1.000–100.000", L"1.000–100.000", L"1.000–100.000", L"1 000–100 000", L"1.000–100.000"),
			LangPick14(L"十万以上", L"100,000+", L"100 000+", L"100.000+", L"100.000+", L"10만 이상", L"十万以上", L"100000+", L"100 000+", L"100.000+", L"100.000+", L"100.000+", L"100 000+", L"100.000+")
		};
		float bw4 = (sellX - (x + U(16)) - U(8) - gap * 3.f) / 4.f;
		if (bw4 < U(8)) bw4 = U(8);
		for (int t = 0; t < 4; t++) {
			if (Btn(ID_SHOP_BAND0 + t, x + U(16) + (bw4 + gap) * t, listTop, bw4, U(24), bandL[t], TRUE, m_shopBand == t, U(11))) {
				m_shopBand = t;
				m_shopPage = 0;
			}
		}
		listTop += U(28);
	}
	// 下のボタン列のすぐ上に説明枠を取る。一覧はそこまでで止める。
	const float descH = U(96);
	const float descY = y + h - U(48) - U(8) - descH;
	float listBot = descY - U(6);
	int per = (int)((listBot - listTop) / rowStep);
	if (per > 30) per = 30;
	if (per < 3) per = 3;
	int ids[8192], n = 0;
	if (m_shopKind == 3) {
		n = TrophyList(ids, 512);
	} else if (m_shopKind == 2) {
		ids[n++] = -1;
		ids[n++] = -2;
		ids[n++] = -3;
		for (int i = 0; i < GoodCount() && n < 8192; i++) ids[n++] = i;
	} else if (m_shopKind == 4) {
		for (int i = 0; i < AccCount() && n < 8192; i++) {
			int price = AccPrice(i);
			if (m_shopBand == 1 && price >= 1000) continue;
			if (m_shopBand == 2 && (price < 1000 || price >= 100000)) continue;
			if (m_shopBand == 3 && price < 100000) continue;
			ids[n++] = i;
		}
	} else if (m_shopKind == 5) {
		for (int i = 0; i < CRAFT_N && n < 8192; i++) {
			if (CraftLineOf(CRAFT_BASE + i) != m_shopLine) continue;
			BOOL sup = IsCraftSuper(CRAFT_BASE + i);
			if (sup != (m_shopSuper != 0)) continue;
			ids[n++] = i;
		}
	} else if (m_shopKind == 6) {
		for (int i = 0; i < PasCount() && n < 8192; i++) ids[n++] = i;
	} else if (m_shopKind == 7) {
		for (int i = 0; i < SummonCount() && n < 8192; i++) ids[n++] = i;
	} else {
		for (int i = 0; i < GearCount() && n < 8192; i++) {
			const GearDef* g = GearOf(i + 1);
			if (!g || g->line != m_shopLine || g->kind != m_shopKind) continue;
			int need = g->req > 0 ? g->req : 1;
			if (m_shopTier > 0 && need != m_shopTier) continue;
			ids[n++] = i;
		}
	}
	ShopSortIds(ids, n, m_shopKind, 0);
	if (m_shopFind[0] || m_shopStat) {
		static int cK = -1, cLine, cTier, cBand, cSuper, cMask, cLang, cN;
		static wchar_t cFind[32];
		static int cIds[8192];
		BOOL fresh = cK != m_shopKind || cLine != m_shopLine || cTier != m_shopTier || cBand != m_shopBand
			|| cSuper != m_shopSuper || cMask != (int)m_shopStat || cLang != savedata.lang || wcscmp(cFind, m_shopFind) != 0;
		if (fresh) {
			int w = 0;
			for (int i = 0; i < n && w < 8192; i++) if (ShopShown(m_shopKind, ids[i], m_shopFind, m_shopStat)) cIds[w++] = ids[i];
			cN = w;
			cK = m_shopKind; cLine = m_shopLine; cTier = m_shopTier; cBand = m_shopBand;
			cSuper = m_shopSuper; cMask = (int)m_shopStat; cLang = savedata.lang;
			wcscpy_s(cFind, m_shopFind);
		}
		n = cN;
		for (int i = 0; i < n && i < 8192; i++) ids[i] = cIds[i];
	}
	{
		int serSlot = ShopSerSlot(m_shopKind, m_shopLine, m_shopSuper);
		int w = 0;
		for (int i = 0; i < n; i++) if (ShopTierOn(m_shopKind, ids[i], serSlot)) ids[w++] = ids[i];
		n = w;
		if (s_shopSerJump) {
			int hit = -1;
			for (int i = 0; i < n; i++) {
				if (ShopItemRoot(m_shopKind, ids[i]) != s_shopSerPendRoot) continue;
				if (ShopItemTier(m_shopKind, ids[i]) == 1) { hit = i; break; }
				if (hit < 0 && ShopItemTier(m_shopKind, ids[i]) > 0) hit = i;
			}
			s_shopSerJump = 0;
			if (hit >= 0) {
				m_shopPage = hit / per;
				s_shopSerAim = hit % per;
			}
		}
	}
	int pages = max(1, (n + per - 1) / per);
	if (m_shopPage >= pages) m_shopPage = pages - 1;
	if (m_shopPage < 0) m_shopPage = 0;
	float yy = listTop;
	int a = m_shopPage * per, b = min(n, a + per);
	wchar_t hovHold[520], hovBuf[520];
	hovHold[0] = 0;
	hovBuf[0] = 0;
	const wchar_t* hov = NULL;
	float rowX = x + U(16), rowW = w * .62f;
	auto takeHover = [&](int btn, float hy, const wchar_t* text) {
		if (!text || !text[0]) return;
		if (Hit(rowX, hy, rowW, rowH) || (m_navMode && m_focusId == btn)) {
			wcscpy_s(hovHold, text);
			hov = hovHold;
		}
	};
	if (s_shopSerAim >= 0 && b > a && s_shopSerAim >= b - a) s_shopSerAim = b - a - 1;
	for (int s = 0; s < per; s++) {
		int ix = a + s;
		if (ix >= b) break;
		if (s_shopSerAim == s || (s_shopSerAim == -1 && s == b - a - 1)) {
			m_focusId = ID_SHOP_BUY0 + s;
			s_shopSerAim = -2;
		}
		wchar_t row[180];
		BOOL ok = FALSE;
		DWORD rowTint = 0;
		if (m_shopKind == 6) rowTint = ShopTierTint(PasTierOf(ids[ix]));
		else if (m_shopKind == 4) rowTint = ShopTierTint(AccTierOf(ids[ix]));
		else if (m_shopKind == 0 || m_shopKind == 1) rowTint = ShopTierTint(GearTierOf(ids[ix] + 1));
		// 行は確認窓を開く音か売却音を自前で鳴らすので、ボタン側は黙らせる。
		m_btnSfx = -2;
		if (m_shopKind == 3) {
			wchar_t nm[80];
			int ct = 0, price = 0;
			TrophyNameOf(ids[ix], nm, 80, &ct, &price);
			swprintf_s(row, L"%s  x%d  %sG", nm, ct, TacNum(price));
			if (Btn(ID_SHOP_BUY0 + s, x + U(16), yy, w * .62f, rowH, row, TRUE, FALSE, U(13), rowTint)) {
				if (TrophySell(m_save, ids[ix])) { TacSfx(TS_OK_SELL); Persist(); return; }
			}
		} else if (m_shopKind == 2 && (ids[ix] == -1 || ids[ix] == -2)) {
			BOOL partyT = ids[ix] == -1;
			int cap = partyT ? PartyCap() : RosterCap();
			int maxCap = partyT ? MAX_PARTY : MAX_ROSTER;
			int price = 0;
			int need = partyT ? PartySlotStage(cap) : 0;
			BOOL locked = partyT && need > 0 && m_save.stageCleared < need;
			if (cap < maxCap) price = partyT ? 800 + (cap - 5) * 350 : 1600 + ((cap - 20) / 20) * 600;
			if (cap >= maxCap) swprintf_s(row, L"%s  MAX", TT(partyT ? TX_TICKET_PT : TX_TICKET_RS));
			else if (locked) swprintf_s(row, L"%s  %s %d  (%d→%d)", TT(TX_TICKET_PT), TT(TX_BT_STAGE), need, cap, cap + 1);
			else if (partyT) swprintf_s(row, L"%s  %sG  (%d→%d)", TT(TX_TICKET_PT), TacNum(price), cap, cap + 1);
			else swprintf_s(row, L"%s  %sG  (%d→%d)", TT(TX_TICKET_RS), TacNum(price), cap, cap + 20);
			ok = cap < maxCap && !locked && m_save.gold >= price;
			if (locked) swprintf_s(hovBuf, L"%s  %s %d", TT(TX_ITD_PT), TT(TX_BT_STAGE), need);
			takeHover(ID_SHOP_BUY0 + s, yy, locked ? hovBuf : TT(partyT ? TX_ITD_PT : TX_ITD_RS));
			if (Btn(ID_SHOP_BUY0 + s, x + U(16), yy, w * .62f, rowH, row, ok, FALSE, U(13), rowTint)) {
				m_shopHold = 2; m_shopFit = partyT ? 7 : 8; m_shopFitId = 0;
				TacSfx(TS_OPEN); return;
			}
		} else if (m_shopKind == 2 && ids[ix] == -3) {
			int price = 250;
			swprintf_s(row, L"%s  %sG  x%d", TT(TX_STONE), TacNum(price), StoneCount());
			ok = m_save.gold >= price && StoneCount() < 999;
			takeHover(ID_SHOP_BUY0 + s, yy, TT(TX_ITD_STONE));
			if (Btn(ID_SHOP_BUY0 + s, x + U(16), yy, w * .62f, rowH, row, ok, FALSE, U(13), rowTint)) {
				m_shopHold = 2; m_shopFit = 9; m_shopFitId = 0;
				TacSfx(TS_OPEN); return;
			}
		} else if (m_shopKind == 4) {
			int pay = AccDeal(ids[ix]);
			const wchar_t* up = AccGrading(ids[ix]) ? SeriesUpWord() : L"";
			swprintf_s(row, L"%s  %sG %s  x%d", AccName(ids[ix] + 1), TacNum(pay), up, AccHave(ids[ix]));
			ok = m_save.gold >= pay && AccHave(ids[ix]) < TAC_HOLD_WIDE;
			{
				AccTipText(ids[ix] + 1, hovBuf, 520);
				takeHover(ID_SHOP_BUY0 + s, yy, hovBuf);
				if (Hit(rowX, yy, rowW, rowH) || (m_navMode && m_focusId == ID_SHOP_BUY0 + s)) {
					whoMode = 4; whoAcc = ids[ix] + 1; whoAx = rowX; whoAy = yy; whoAw = rowW; whoAh = rowH;
				}
			}
			if (Btn(ID_SHOP_BUY0 + s, x + U(16), yy, w * .62f, rowH, row, ok, FALSE, U(13), rowTint)) {
				int serSlot = ShopSerSlot(m_shopKind, m_shopLine, m_shopSuper);
				if (ShopSerAsk(m_shopKind, ids[ix], serSlot)) {
					s_shopSerPend = 3; s_shopSerPendSlot = serSlot; s_shopSerPendRoot = ShopItemRoot(m_shopKind, ids[ix]);
					m_shopHold = 2; m_shopFit = 14; m_shopFitId = ids[ix] + 1; m_shopFitPage = 0;
					TacSfx(TS_OPEN); return;
				}
				m_shopHold = 1; m_shopFit = 3; m_shopFitId = ids[ix] + 1; m_shopFitPage = 0;
				TacSfx(TS_OPEN); return;
			}
		} else if (m_shopKind == 5) {
			int cost = CraftStoneCost(ids[ix]);
			int need = CraftSuperNeed(ids[ix]);
			BOOL open = need == 0 || CraftSuperUnlockedBest(m_save) >= need;
			int have = BeadCount(ids[ix]);
			{
				const SkillDef& sd = SkillInfo(CRAFT_BASE + ids[ix]);
				const wchar_t* star = IsCraftSuper(CRAFT_BASE + ids[ix]) ? L" ★" : L"";
				if (!open) swprintf_s(row, L"%s  %s  %s%d  %s%d%s", CraftName(ids[ix]), CraftShapeName(sd.area, sd.shape), TT(TX_STONE), cost, TT(TX_MISC_TIER), need, star);
				else swprintf_s(row, L"%s  %s  %s%d  x%d%s", CraftName(ids[ix]), CraftShapeName(sd.area, sd.shape), TT(TX_STONE), cost, have, star);
			}
			ok = open && StoneCount() >= cost && have < TAC_HOLD_BYTE;
			takeHover(ID_SHOP_BUY0 + s, yy, CraftDesc(ids[ix]));
			if (Btn(ID_SHOP_BUY0 + s, x + U(16), yy, w * .62f, rowH, row, ok, FALSE, U(13), rowTint)) {
				m_shopHold = 1; m_shopFit = 4; m_shopFitId = ids[ix]; m_shopFitPage = 0;
				TacSfx(TS_OPEN); return;
			}
		} else if (m_shopKind == 6) {
			int pay = PasDeal(ids[ix]);
			const wchar_t* up = PasGrading(ids[ix]) ? SeriesUpWord() : L"";
			swprintf_s(row, L"%s  %sG %s  x%d", PasName(ids[ix] + 1), TacNum(pay), up, PasHave(ids[ix]));
			ok = m_save.gold >= pay && PasHave(ids[ix]) < TAC_HOLD_WIDE;
			takeHover(ID_SHOP_BUY0 + s, yy, PasDesc(ids[ix] + 1));
			if (Btn(ID_SHOP_BUY0 + s, x + U(16), yy, w * .62f, rowH, row, ok, FALSE, U(13), rowTint)) {
				int serSlot = ShopSerSlot(m_shopKind, m_shopLine, m_shopSuper);
				if (ShopSerAsk(m_shopKind, ids[ix], serSlot)) {
					s_shopSerPend = 11; s_shopSerPendSlot = serSlot; s_shopSerPendRoot = ShopItemRoot(m_shopKind, ids[ix]);
					m_shopHold = 2; m_shopFit = 14; m_shopFitId = ids[ix]; m_shopFitPage = 0;
					TacSfx(TS_OPEN); return;
				}
				m_shopHold = 1; m_shopFit = 11; m_shopFitId = ids[ix]; m_shopFitPage = 0;
				TacSfx(TS_OPEN); return;
			}
		} else if (m_shopKind == 7) {
			swprintf_s(row, L"%s  %sG  x%d", SummonName(ids[ix] + 1), TacNum(SummonPrice(ids[ix])), SummonHave(ids[ix]));
			ok = m_save.gold >= SummonPrice(ids[ix]) && SummonHave(ids[ix]) < TAC_HOLD_WIDE;
			takeHover(ID_SHOP_BUY0 + s, yy, SummonDesc(ids[ix] + 1));
			if (Btn(ID_SHOP_BUY0 + s, x + U(16), yy, w * .62f, rowH, row, ok, FALSE, U(13), rowTint)) {
				m_shopHold = 1; m_shopFit = 12; m_shopFitId = ids[ix]; m_shopFitPage = 0;
				TacSfx(TS_OPEN); return;
			}
		} else if (m_shopKind == 2) {
			const GoodDef* gd = GoodAt(ids[ix]);
			swprintf_s(row, L"%s  %sG  x%d", GoodFace(ids[ix]), TacNum(gd->price), GoodHave(m_save, ids[ix]));
			ok = m_save.gold >= gd->price && GoodHave(m_save, ids[ix]) < GoodHoldMax(ids[ix]);
			takeHover(ID_SHOP_BUY0 + s, yy, GoodDesc(ids[ix]));
			if (Btn(ID_SHOP_BUY0 + s, x + U(16), yy, w * .62f, rowH, row, ok, FALSE, U(13), rowTint)) {
				m_shopHold = 2; m_shopFit = 6; m_shopFitId = ids[ix];
				TacSfx(TS_OPEN); return;
			}
		} else {
			const GearDef* g = GearOf(ids[ix] + 1);
			int pay = GearDeal(m_save, ids[ix] + 1);
			const wchar_t* up = GearGrading(m_save, ids[ix] + 1) ? SeriesUpWord() : L"";
			swprintf_s(row, L"%s  %sG %s  %s+%s %s+%s %s+%s %s+%s", GearName(ids[ix] + 1), TacNum(pay), up,
				TT(TX_ST_STR), TacNum(g->str), TT(TX_ST_MAG), TacNum(g->mag), TT(TX_ST_DEF), TacNum(g->def), TT(TX_ST_RES), TacNum(g->res));
			ok = g && m_save.gold >= pay && (up[0] || m_save.gearN < GEAR_STASH);
			{
				wchar_t tip[400];
				GearTipText(g, tip, 400, ids[ix] + 1);
				swprintf_s(hovBuf, L"%s%s%s", GearName(ids[ix] + 1), tip[0] ? L"\n" : L"", tip);
				takeHover(ID_SHOP_BUY0 + s, yy, hovBuf);
				if (Hit(rowX, yy, rowW, rowH) || (m_navMode && m_focusId == ID_SHOP_BUY0 + s)) {
					whoMode = 3; whoGear = g; whoAx = rowX; whoAy = yy; whoAw = rowW; whoAh = rowH;
				}
			}
			if (Btn(ID_SHOP_BUY0 + s, x + U(16), yy, w * .62f, rowH, L"", ok, FALSE, U(13), rowTint)) {
				int serSlot = ShopSerSlot(m_shopKind, m_shopLine, m_shopSuper);
				if (ShopSerAsk(m_shopKind, ids[ix], serSlot)) {
					s_shopSerPend = g->kind ? 2 : 1; s_shopSerPendSlot = serSlot; s_shopSerPendRoot = ShopItemRoot(m_shopKind, ids[ix]);
					m_shopHold = 2; m_shopFit = 14; m_shopFitId = ids[ix]; m_shopFitPage = 0;
					TacSfx(TS_OPEN); return;
				}
				m_shopHold = 1; m_shopFit = g->kind ? 2 : 1; m_shopFitId = ids[ix]; m_shopFitPage = 0;
				TacSfx(TS_OPEN); return;
			}
			m_r.HudText(row, x + U(16) + w * .31f, yy + rowH * .34f, FitTextPx(row, w * .62f - U(16), U(13), 1),
				ok ? RGBA8(246, 242, 232) : RGBA8(140, 140, 150), 1, 1);
			wchar_t users[200];
			users[0] = 0;
			auto addUser = [&](int cls) -> bool {
				wchar_t tmp[200];
				wcscpy_s(tmp, users);
				if (tmp[0]) wcscat_s(tmp, L"・");
				wcscat_s(tmp, ClassName(cls));
				if (m_r.TextWidth(tmp, U(11), 0) > w * .62f - U(24)) {
					if (users[0]) wcscat_s(users, L"…");
					return false;
				}
				wcscpy_s(users, tmp);
				return true;
			};
			int whoC[320], whoT[320], nw = 0;
			int need = g->req > 0 ? g->req : 1;
			auto pushWho = [&](int c) {
				if (nw >= 320 || ClassLine(c) != g->line) return;
				int t = ClassTier(c);
				if (t < need) return;
				whoC[nw] = c; whoT[nw] = t; nw++;
			};
			for (int c = 0; c < C_PLAYER_COUNT; c++) pushWho(c);
			for (int c = C_PLAYER_COUNT; c < C_PLAYER_COUNT + TAC_RANK_LINES * TAC_RANK_N; c++) pushWho(c);
			pushWho(C_GLADIATOR);
			pushWho(C_SHADOW);
			for (int i = 0; i < JobCount(); i++) pushWho(C_JOB0 + i);
			auto tierKey = [&](int t) { return t == need ? 0 : t; };
			for (int i = 1; i < nw; i++) {
				int vc = whoC[i], vt = whoT[i], j = i;
				while (j > 0 && (tierKey(whoT[j - 1]) > tierKey(vt) || (tierKey(whoT[j - 1]) == tierKey(vt) && whoC[j - 1] > vc))) {
					whoC[j] = whoC[j - 1]; whoT[j] = whoT[j - 1]; j--;
				}
				whoC[j] = vc; whoT[j] = vt;
			}
			for (int i = 0; i < nw; i++) if (!addUser(whoC[i])) break;
			if (users[0])
				m_r.HudText(users, x + U(16) + w * .31f, yy + rowH * .74f, FitTextPx(users, w * .62f - U(16), U(11), 0), RGBA8(186, 198, 220), 1, 1);
		}
		yy += rowStep;
	}
	wchar_t pg[32];
	swprintf_s(pg, L"%d / %d", m_shopPage + 1, pages);
	if (pages > 1 && Btn(ID_SHOP_PREV, x + U(16), y + h - U(48), U(64), U(32), L"◀")) {
		m_shopPage = (m_shopPage + pages - 1) % pages;
		s_shopSerAim = -1;
	}
	m_r.HudText(pg, x + U(150), y + h - U(32), U(14), RGBA8(220, 220, 230), 0, 1);
	if (pages > 1 && Btn(ID_SHOP_NEXT, x + U(200), y + h - U(48), U(64), U(32), L"▶")) {
		m_shopPage = (m_shopPage + 1) % pages;
		s_shopSerAim = 0;
	}
	float colX = x + w * .66f;
	float colR = x + w - U(16);
	float headY = ky + U(42);
	wchar_t cap[40];
	swprintf_s(cap, TT(TX_SHOP_CAP), m_save.gearN, GEAR_STASH);
	float sellW = m_r.TextWidth(TT(TX_SHOP_SELL), U(14), 1);
	float capW = m_r.TextWidth(cap, U(12), 0);
	BOOL stackCap = colX + sellW + U(10) > colR - capW;
	m_r.HudText(TT(TX_SHOP_SELL), colX, headY, U(14), RGBA8(255, 220, 170), 0, 1);
	m_r.HudText(cap, colR, stackCap ? headY + U(16) : headY, U(12), RGBA8(255, 214, 150), 2, 0);
	float sy = headY + (stackCap ? U(36) : U(22));
	if (gearTab) {
		BOOL need = FALSE;
		for (int i = 0; i < MAX_ROSTER && !need; i++) if (m_save.roster[i].used) {
			if (GearBestUpgrade(m_save, i, 0) >= 0 || GearBestUpgrade(m_save, i, 1) >= 0) need = TRUE;
		}
		BOOL junk = FALSE;
		for (int i = 0; i < m_save.gearN && !junk; i++) if (GearIsSurplus(m_save, m_save.gearId[i])) junk = TRUE;
		BOOL en = need || junk;
		if (Btn(ID_SHOP_SELLJUNK, x + w * .66f, sy, w * .32f, U(28), TT(TX_SHOP_SELLSURP), en, FALSE, U(12))) {
			if (need) { m_shopFit = 5; m_shopFitPage = 0; return; }
			if (GearSellSurplus(m_save) > 0) { Persist(); return; }
			TacSfx(TS_ERROR);
		}
		if (Hit(x + w * .66f, sy, w * .32f, U(28)) || (m_navMode && m_focusId == ID_SHOP_SELLJUNK)) hov = TT(TX_SHOP_SURP_D);
		sy += U(34);
	}
	float sellBot = y + h - U(96);
	// 売却ボタンは 250..265。266 と 267 はページ送り。購入の 270 とは重ならない。
	const int sellIdRows = 16;
	int fitSell = (int)((sellBot - sy) / U(34));
	if (fitSell < 1) fitSell = 1;
	if (fitSell > sellIdRows) fitSell = sellIdRows;
	int sellIds[CRAFT_N];
	int on = 0;
	if (m_shopKind == 5) {
		for (int i = 0; i < CRAFT_N && on < CRAFT_N; i++) if (BeadFree(i) > 0) sellIds[on++] = i;
	} else if (m_shopKind == 6) {
		for (int i = 0; i < PasCount() && on < CRAFT_N; i++) if (PasFree(i) > 0) sellIds[on++] = i;
	} else if (m_shopKind == 7) {
		for (int i = 0; i < SummonCount() && on < CRAFT_N; i++) if (SummonFree(i) > 0) sellIds[on++] = i;
	} else if (m_shopKind == 4) {
		for (int i = 0; i < AccCount() && on < CRAFT_N; i++) if (AccFree(i) > 0) sellIds[on++] = i;
	} else if (m_shopKind == 2) {
		for (int i = 0; i < GoodCount() && on < CRAFT_N; i++) if (GoodHave(m_save, i) > 0) sellIds[on++] = i;
	} else if (m_shopKind == 0 || m_shopKind == 1) {
		int seen[GEAR_STASH], sn = 0;
		for (int i = 0; i < m_save.gearN && i < GEAR_STASH && on < CRAFT_N; i++) {
			int gid = m_save.gearId[i];
			if (!GearOf(gid)) continue;
			int dup = 0;
			for (int k = 0; k < sn; k++) if (seen[k] == gid) dup = 1;
			if (dup) continue;
			if (sn < GEAR_STASH) seen[sn++] = gid;
			sellIds[on++] = gid;
		}
	}
	int sp = fitSell;
	int spages = on < 1 ? 1 : max(1, (on + sp - 1) / sp);
	if (spages > 1 && fitSell > 1) {
		sp = fitSell - 1;
		spages = max(1, (on + sp - 1) / sp);
	}
	if (m_shopSellPage >= spages) m_shopSellPage = spages - 1;
	if (m_shopSellPage < 0) m_shopSellPage = 0;
	ShopSortIds(sellIds, on, m_shopKind, (m_shopKind == 0 || m_shopKind == 1) ? 1 : 0);
	int sa = m_shopSellPage * sp, sb = min(on, sa + sp);
	for (int s = sa; s < sb; s++) {
		int id = sellIds[s];
		wchar_t row[96];
		if (m_shopKind == 5) {
			int back = max(1, CraftStoneCost(id) / 2);
			swprintf_s(row, L"%s x%d  %s%d", CraftName(id), BeadFree(id), TT(TX_STONE), back);
		} else if (m_shopKind == 6) {
			swprintf_s(row, L"%s x%d  %sG", PasName(id + 1), PasFree(id), TacNum(max(1, PasPrice(id) / 2)));
			if (Hit(x + w * .66f, sy, w * .32f, U(30)) || (m_navMode && m_focusId == ID_SHOP_SELL0 + (s - sa))) {
				wcscpy_s(hovHold, PasDesc(id + 1));
				hov = hovHold;
			}
		} else if (m_shopKind == 7) {
			swprintf_s(row, L"%s x%d  %sG", SummonName(id + 1), SummonFree(id), TacNum(max(1, SummonPrice(id) / 2)));
			if (Hit(x + w * .66f, sy, w * .32f, U(30)) || (m_navMode && m_focusId == ID_SHOP_SELL0 + (s - sa))) {
				wcscpy_s(hovHold, SummonDesc(id + 1));
				hov = hovHold;
			}
		} else if (m_shopKind == 2) {
			const GoodDef* gd = GoodAt(id);
			if (!gd) { sy += U(34); continue; }
			swprintf_s(row, L"%s x%d  %sG", GoodFace(id), GoodHave(m_save, id), TacNum(max(1, gd->price / 2)));
			if (Hit(x + w * .66f, sy, w * .32f, U(30)) || (m_navMode && m_focusId == ID_SHOP_SELL0 + (s - sa))) {
				wcscpy_s(hovHold, GoodDesc(id));
				hov = hovHold;
			}
		} else if (m_shopKind == 4) {
			int free = AccFree(id);
			swprintf_s(row, L"%s x%d  %sG", AccName(id + 1), free, TacNum(max(1, AccPrice(id) / 2)));
			if (Hit(x + w * .66f, sy, w * .32f, U(30)) || (m_navMode && m_focusId == ID_SHOP_SELL0 + (s - sa))) {
				AccTipText(id + 1, hovHold, 520);
				hov = hovHold;
			}
		} else {
			const GearDef* g = GearOf(id);
			int ncopy = 0;
			for (int i = 0; i < m_save.gearN; i++) if (m_save.gearId[i] == id) ncopy++;
			swprintf_s(row, L"%s x%d  %sG", GearName(id), ncopy, TacNum(g ? max(1, g->price / 2) : 1));
			if (g && (Hit(x + w * .66f, sy, w * .32f, U(30)) || (m_navMode && m_focusId == ID_SHOP_SELL0 + (s - sa)))) {
				wchar_t tip[360];
				GearTipText(g, tip, 360, id);
				swprintf_s(hovHold, L"%s%s%s", GearName(id), tip[0] ? L"\n" : L"", tip);
				hov = hovHold;
			}
		}
		m_btnSfx = -2;
		int sellTier = 0;
		if (m_shopKind == 6) sellTier = PasTierOf(id);
		else if (m_shopKind == 4) sellTier = AccTierOf(id);
		else if (m_shopKind == 0 || m_shopKind == 1) sellTier = GearTierOf(id);
		if (Btn(ID_SHOP_SELL0 + (s - sa), x + w * .66f, sy, w * .32f, U(30), row, TRUE, FALSE, U(12), ShopTierTint(sellTier))) {
			int sellKind = m_shopKind;
			int maxN = 1;
			if (m_shopKind == 5) maxN = BeadFree(id);
			else if (m_shopKind == 6) maxN = PasFree(id);
			else if (m_shopKind == 7) maxN = SummonFree(id);
			else if (m_shopKind == 4) maxN = AccFree(id);
			else if (m_shopKind == 2) maxN = GoodHave(m_save, id);
			else {
				sellKind = 8;
				maxN = 0;
				for (int i = 0; i < m_save.gearN; i++) if (m_save.gearId[i] == id) maxN++;
			}
			if (maxN < 1) { TacSfx(TS_ERROR); return; }
			if (maxN == 1) {
				if (CommitSell(m_save, sellKind, id, 1) > 0) { TacSfx(TS_OK_SELL); Persist(); return; }
				TacSfx(TS_ERROR);
			} else {
				m_sellAsk = 1;
				m_sellKind = sellKind;
				m_sellId = id;
				m_sellMax = maxN;
				m_sellN = 1;
				m_sellFresh = 1;
				m_textFocus = 3;
				TacSfx(TS_OPEN);
				return;
			}
		}
		sy += U(34);
	}
	if (spages > 1) {
		wchar_t spg[32];
		swprintf_s(spg, L"%d / %d", m_shopSellPage + 1, spages);
		if (Btn(ID_SHOP_SELL0 + 16, x + w * .66f, sy, U(36), U(28), L"◀")) m_shopSellPage = (m_shopSellPage + spages - 1) % spages;
		m_r.HudText(spg, x + w * .66f + U(70), sy + U(14), U(13), RGBA8(230, 230, 236), 0, 1);
		if (Btn(ID_SHOP_SELL0 + 17, x + w * .66f + U(110), sy, U(36), U(28), L"▶")) m_shopSellPage = (m_shopSellPage + 1) % spages;
	}
	if (hov && hov[0]) {
		float dx = x + U(12);
		float dw = x + w * .66f - dx - U(10);
		m_r.HudGlass(dx, descY, dw, descH, RGBA8(14, 18, 34, 216), RGBA8(196, 168, 108, 210), 1.f);
		m_r.HudTextBox(hov, dx + U(10), descY + U(6), dw - U(20), descH - U(12), U(13), RGBA8(232, 236, 244));
	}
	if (m_shopKind == 3) {
		int tmp[512];
		int piles = TrophyList(tmp, 512);
		m_btnSfx = -2;
		if (Btn(ID_SHOP_SELLALL, x + w * .66f, sy, w * .32f, U(32), TT(TX_SHOP_SELLALL), piles > 0, FALSE, U(13))) {
			if (TrophySellAll(m_save)) { TacSfx(TS_OK_SELL); Persist(); return; }
			TacSfx(TS_ERROR);
		}
	}
	if (Btn(ID_SHOP_TO_PARTY, x + w * .42f, y + h - U(48), U(150), U(32), TT(TX_BASE_PARTY), RosterCount() > 0, FALSE, U(13))) {
		m_partyBack = 1;
		EnterParty();
		return;
	}
	if (Btn(ID_SHOP_CLOSE, x + w - U(170), y + h - U(48), U(150), U(32), TT(TX_CR_BACK))) {
		if (m_shopFit == 13) { m_shopFit = 4; return; }
		if (m_shopHold || m_shopFit) { m_shopHold = 0; m_shopFit = 0; m_shopWho = -1; return; }
		if (m_shopBand) { m_shopBand = 0; m_shopPage = 0; return; }
		if (m_shopTier) { m_shopTier = 0; m_shopPage = 0; return; }
		if (m_shopStat) { m_shopStat = 0; m_shopPage = 0; return; }
		if (m_shopFind[0]) {
			m_shopFind[0] = 0; m_shopPage = 0;
			if (m_textFocus == 5) { m_textCaret = 0; m_imeComp[0] = 0; m_textReload = 1; }
			return;
		}
		if (m_textFocus == 5) { m_textFocus = 0; m_imeComp[0] = 0; }
		Persist();
		m_shop = 0;
		ShopSerHide();
		m_shopFit = 0;
		m_shopHold = 0;
	m_sellAsk = 0; m_sellKind = 0; m_sellId = 0; m_sellN = 1; m_sellMax = 1; m_sellFresh = 1; m_sellGo = 0;
		m_shopTier = 0;
		m_shopBand = 0;
		m_partyBack = 0;
		m_shopWho = -1;
		if (m_shopBack) { m_shopBack = 0; EnterParty(); }
	}
	if (whoMode && !fit && !ask)
		DrawShopRosterLayer(whoMode, whoLine, whoTier, whoGear, whoAcc, whoAx, whoAy, whoAw, whoAh);
	if (fit) {
		m_click = savedClick;
		m_activateId = savedAct;
		if (m_shopHold == 2) DrawShopAsk();
		else DrawShopFit();
	} else if (ask) {
		m_click = savedClick;
		m_activateId = savedAct;
		float pw = min(U(460.f), w - U(24));
		float ph = min(U(220.f), h - U(24));
		float px = x + (w - pw) * .5f, py = y + (h - ph) * .5f;
		m_r.HudRect(x, y, w, h, RGBA8(0, 0, 0, 120));
		Panel(px, py, pw, ph);
		const wchar_t* nm = L"";
		if (m_sellKind == 5) nm = CraftName(m_sellId);
		else if (m_sellKind == 6) nm = PasName(m_sellId + 1);
		else if (m_sellKind == 7) nm = SummonName(m_sellId + 1);
		else if (m_sellKind == 4) nm = AccName(m_sellId + 1);
		else if (m_sellKind == 2) { const GoodDef* gd = GoodAt(m_sellId); nm = gd ? GoodFace(m_sellId) : L""; }
		else nm = GearName(m_sellId);
		m_r.HudText(nm, px + pw * .5f, py + U(28), U(16), RGBA8(255, 226, 150), 1, 1);
		wchar_t num[32];
		if (m_textFocus == 3) {
			TacMarkBox(m_textBox, px + U(80), py + U(48), pw - U(160), U(32));
			m_textPx = U(22);
		}
		swprintf_s(num, L"%d / %d", m_sellN, m_sellMax);
		m_r.HudText(num, px + pw * .5f, py + U(64), U(22), RGBA8(255, 255, 255), 1, 1);
		float bw = (pw - U(48)) / 5.f;
		float by = py + U(92);
		auto bump = [&](int d) {
			m_sellN += d;
			if (m_sellN < 1) m_sellN = 1;
			if (m_sellN > m_sellMax) m_sellN = m_sellMax;
			m_sellFresh = 0;
		};
		if (Btn(ID_SELL_M10, px + U(16), by, bw - U(4), U(32), L"-10")) bump(-10);
		if (Btn(ID_SELL_M1, px + U(16) + bw, by, bw - U(4), U(32), L"-1")) bump(-1);
		if (Btn(ID_SELL_P1, px + U(16) + bw * 2, by, bw - U(4), U(32), L"+1")) bump(1);
		if (Btn(ID_SELL_P10, px + U(16) + bw * 3, by, bw - U(4), U(32), L"+10")) bump(10);
		if (Btn(ID_SELL_MAX, px + U(16) + bw * 4, by, bw - U(4), U(32), L"MAX")) { m_sellN = m_sellMax; m_sellFresh = 0; }
		float by2 = py + ph - U(52);
		float bw2 = (pw - U(40)) * .5f;
		if (Btn(ID_SELL_OK, px + U(16), by2, bw2 - U(6), U(36), TT(TX_SHOP_SELL))) {
			int n = CommitSell(m_save, m_sellKind, m_sellId, m_sellN);
			m_sellAsk = 0;
			m_textFocus = 0;
			if (n > 0) { TacSfx(TS_OK_SELL); Persist(); return; }
			TacSfx(TS_ERROR);
			return;
		}
		if (Btn(ID_SELL_NO, px + U(16) + bw2, by2, bw2 - U(6), U(36), TT(TX_CR_BACK))) { m_sellAsk = 0; m_textFocus = 0; }
		if (m_click && !Hit(px, py, pw, ph)) { m_sellAsk = 0; m_textFocus = 0; m_click = FALSE; }
	}
}

static void KeepAppSettings(SaveData& dst, const SaveData& src)
{
	dst.winX = src.winX; dst.winY = src.winY; dst.winW = src.winW; dst.winH = src.winH;
	dst.winSizeVer = src.winSizeVer;
	dst.camSpeed = src.camSpeed;
	dst.quality = src.quality;
	dst.spare[0] = src.spare[0];
	dst.spare[1] = src.spare[1];
	dst.spare[2] = src.spare[2];
	dst.spare[3] = src.spare[3];
	dst.spare[4] = src.spare[4];
	dst.spare[5] = src.spare[5];
	dst.showGrid = src.showGrid;
	dst.battleAnim = src.battleAnim;
	dst.bgmVol = src.bgmVol;
	dst.seVol = src.seVol;
	dst.optInit = src.optInit;
}

void Game::OpenSlotPanel()
{
	m_slotUi = 1;
	m_slotPick = SlotCurrent();
	m_slotDest = -1;
	m_textFocus = 0;
	m_slotEdit[0] = 0;
	RefreshSlotPeek();
	m_focusId = ID_SLOT_ROW0 + m_slotPick;
}

void Game::RefreshSlotPeek()
{
	int cur = SlotCurrent();
	for (int i = 0; i < TAC_SLOT_N; i++)
		m_slotClear[i] = (i == cur) ? m_save.stageCleared : SlotPeekClear(i);
}

void Game::CommitSlotName()
{
	if (m_textFocus != 2) return;
	m_textFocus = 0;
	SlotRename(m_slotPick, m_slotEdit);
}

void Game::FlushCurrentSlot()
{
	if (m_screen == SC_BATTLE) {
		QueueSuspend(1);
		WaitSuspend();
	} else WaitSuspend();
	SaveWrite(m_save);
}

void Game::AdoptActiveSlot(BOOL leaveBattle)
{
	SaveData keep = m_save;
	if (!SaveLoad(m_save)) {
		SaveDefaults(m_save);
		KeepAppSettings(m_save, keep);
		SlotClearRuntime();
	}
	m_homeWx = (m_save.spare[6] >= 1 && m_save.spare[6] <= 10) ? (m_save.spare[6] - 1) : -1;
	m_homeHr = (m_save.spare[7] >= 1 && m_save.spare[7] <= 10) ? (m_save.spare[7] - 1) : -1;
	m_themeSel = (m_save.spare[8] >= 1 && m_save.spare[8] <= TH_COUNT) ? (m_save.spare[8] - 1) : -1;
	ApplyAudio();
	m_qHold = -1;
	m_qFine = TacTierNotch(TacQualityWanted(m_save));
	m_qSlots = 0;
	m_r.SetQualityPlus(0);
	ApplyQualityNow(TacQualityWanted(m_save));
	if (leaveBattle || m_screen == SC_BATTLE || m_screen == SC_RESULT) EnterBase();
	else {
		ProbeSuspend();
		for (int i = 0; i < Renderer::PORTRAIT_N; i++) m_portraitWant[i] = (i < MAX_ROSTER) ? i + 1 : 0;
		InvalidatePortraits();
		BuildShowcase();
		BeginJobForce();
	}
	RefreshSlotPeek();
}

void Game::SwitchToSlot(int to)
{
	if (to < 0 || to >= TAC_SLOT_N || to == SlotCurrent()) return;
	BOOL battle = m_screen == SC_BATTLE;
	FlushCurrentSlot();
	SlotSelect(to);
	AdoptActiveSlot(battle);
	m_slotUi = m_jobForce ? 0 : 1;
	m_slotPick = to;
	m_textFocus = 0;
	wchar_t sn[TAC_SLOT_NAME];
	SlotTitle(to, sn, TAC_SLOT_NAME);
	AddBanner(sn, TT(TX_SLOT), RGBA8(255, 226, 150), 0, 1.6f, MSG_FACE);
}

void Game::DeletePickedSlot()
{
	int slot = m_slotPick;
	if (slot < 0 || slot >= TAC_SLOT_N) { m_slotUi = 1; return; }
	BOOL cur = slot == SlotCurrent();
	WaitSuspend();
	SlotWipe(slot);
	SlotRename(slot, L"");
	if (cur) {
		SaveData keep = m_save;
		SlotClearRuntime();
		SaveDefaults(m_save);
		KeepAppSettings(m_save, keep);
		m_homeWx = -1;
		m_homeHr = -1;
		m_themeSel = -1;
		SaveWrite(m_save);
		if (m_screen == SC_BATTLE || m_screen == SC_RESULT) EnterBase();
		else {
			ProbeSuspend();
			for (int i = 0; i < Renderer::PORTRAIT_N; i++) m_portraitWant[i] = (i < MAX_ROSTER) ? i + 1 : 0;
			InvalidatePortraits();
			BuildShowcase();
		}
	}
	m_slotUi = 1;
	m_textFocus = 0;
	RefreshSlotPeek();
}

void Game::CopyPickedSlot()
{
	int from = m_slotPick;
	int to = m_slotDest;
	if (from < 0 || to < 0 || from >= TAC_SLOT_N || to >= TAC_SLOT_N || from == to) { m_slotUi = 1; return; }
	BOOL battle = m_screen == SC_BATTLE;
	if (from == SlotCurrent()) FlushCurrentSlot();
	else WaitSuspend();
	if (!SlotCopyFiles(from, to)) { TacSfx(TS_ERROR); m_slotUi = 1; return; }
	if (to == SlotCurrent()) AdoptActiveSlot(battle);
	else RefreshSlotPeek();
	m_slotUi = 1;
	m_textFocus = 0;
	m_slotPick = to;
	wchar_t dn[TAC_SLOT_NAME];
	SlotTitle(to, dn, TAC_SLOT_NAME);
	AddBanner(TT(TX_SLOT_COPIED), dn, RGBA8(255, 226, 150), 0, 1.6f, MSG_RISE);
}

static void SlotFileTitle(wchar_t* out, int n, int slot)
{
	wchar_t nm[TAC_SLOT_NAME];
	SlotTitle(slot, nm, TAC_SLOT_NAME);
	for (wchar_t* p = nm; *p; p++)
		if (wcschr(L"\\/:*?\"<>|", *p)) *p = L'_';
	if (!nm[0]) wcsncpy_s(nm, L"slot", _TRUNCATE);
	swprintf_s(out, n, L"%s.tacx", nm);
}

void Game::RunSlotFile(int job)
{
	CWnd* parent = CWnd::FromHandle(::GetForegroundWindow());
	if (job == 1) {
		int slot = m_slotDest;
		if (slot < 0 || slot >= TAC_SLOT_N) return;
		if (slot == SlotCurrent()) FlushCurrentSlot();
		else WaitSuspend();
		wchar_t def[MAX_PATH];
		SlotFileTitle(def, MAX_PATH, slot);
		CFileDialog dlg(FALSE, L"tacx", def, OFN_OVERWRITEPROMPT | OFN_HIDEREADONLY | OFN_EXPLORER,
			L"Tactics (*.tacx)|*.tacx||", parent);
		if (dlg.DoModal() != IDOK) return;
		if (SlotExportTo(slot, dlg.GetPathName())) {
			wchar_t sn[TAC_SLOT_NAME];
			SlotTitle(slot, sn, TAC_SLOT_NAME);
			AddBanner(TT(TX_SLOT_OUT_OK), sn, RGBA8(255, 226, 150), 0, 1.8f, MSG_RISE);
			m_slotUi = 1;
		} else { TacSfx(TS_ERROR); AddBanner(TT(TX_SLOT_IO_BAD), NULL, RGBA8(255, 160, 140), 0, 1.8f, MSG_DROP); }
	} else if (job == 2) {
		CFileDialog dlg(TRUE, L"tacx", NULL, OFN_FILEMUSTEXIST | OFN_HIDEREADONLY | OFN_EXPLORER,
			L"Tactics (*.tacx)|*.tacx||", parent);
		if (dlg.DoModal() != IDOK) return;
		wcsncpy_s(m_impPath, dlg.GetPathName(), _TRUNCATE);
		m_slotUi = 8;
		m_slotDest = -1;
		m_focusId = ID_SLOT_ROW0;
	}
}

void Game::ImportConfirmed()
{
	int slot = m_slotDest;
	if (slot < 0 || slot >= TAC_SLOT_N || !m_impPath[0]) { m_slotUi = 1; return; }
	BOOL battle = m_screen == SC_BATTLE || m_screen == SC_RESULT;
	BOOL cur = slot == SlotCurrent();
	if (cur) WaitSuspend();
	if (!SlotImportFrom(slot, m_impPath)) {
		TacSfx(TS_ERROR);
		AddBanner(TT(TX_SLOT_IO_BAD), NULL, RGBA8(255, 160, 140), 0, 1.8f, MSG_DROP);
		m_slotUi = 8;
		return;
	}
	m_impPath[0] = 0;
	if (cur) AdoptActiveSlot(battle);
	else RefreshSlotPeek();
	m_slotUi = 1;
	m_slotPick = slot;
	m_textFocus = 0;
	wchar_t sn[TAC_SLOT_NAME];
	SlotTitle(slot, sn, TAC_SLOT_NAME);
	AddBanner(TT(TX_SLOT_IN_OK), sn, RGBA8(255, 226, 150), 0, 1.8f, MSG_RISE);
}

void Game::DrawSlotUi()
{
	m_r.HudRect(0, 0, (float)m_w, (float)m_h, RGBA8(0, 0, 0, 150));
	float w = min(U(760.f), (float)m_w - U(24));
	float h = min(U(640.f), (float)m_h - U(24));
	if (w < U(280)) w = (float)m_w - 8.f;
	if (h < U(220)) h = (float)m_h - 8.f;
	float x = ((float)m_w - w) * .5f;
	float y = ((float)m_h - h) * .5f;
	Panel(x, y, w, h);
	float pad = U(18);
	int mode = m_slotUi;
	const wchar_t* title = TT(TX_SLOT);
	if (mode == 4) title = TT(TX_SLOT_COPYTO);
	else if (mode == 7) title = TT(TX_SLOT_OUTTO);
	else if (mode == 8) title = TT(TX_SLOT_INTO);
	m_r.HudText(title, x + w * .5f, y + U(28), U(20), RGBA8(255, 226, 150), 1, 1);
	BOOL picking = mode == 1 || mode == 4 || mode == 7 || mode == 8;
	if (picking) {
		if (mode == 4 || mode == 8) {
			wchar_t sub[120];
			if (mode == 4) {
				wchar_t sn[TAC_SLOT_NAME];
				SlotTitle(m_slotPick, sn, TAC_SLOT_NAME);
				swprintf_s(sub, L"%s  %s", TT(TX_SLOT_COPY), sn);
			} else {
				const wchar_t* slash = wcsrchr(m_impPath, L'\\');
				wchar_t fileCut[72];
				wcsncpy_s(fileCut, slash ? slash + 1 : m_impPath, _TRUNCATE);
				swprintf_s(sub, L"%s  %s", TT(TX_SLOT_IN), fileCut);
			}
			m_r.HudText(sub, x + w * .5f, y + U(52), U(14), RGBA8(220, 220, 230), 1, 0);
		}
		float btnH = U(38);
		float btnY = y + h - pad - btnH;
		float ioH = (mode == 1) ? (btnH + U(6)) : 0.f;
		float top = y + (mode == 1 || mode == 7 ? U(52) : U(70));
		float rowH = (btnY - ioH - U(8) - top) / (float)TAC_SLOT_N;
		if (rowH > U(44)) rowH = U(44);
		if (rowH < U(22)) rowH = U(22);
		for (int i = 0; i < TAC_SLOT_N; i++) {
			wchar_t nm[TAC_SLOT_NAME];
			SlotTitle(i, nm, TAC_SLOT_NAME);
			BOOL editing = m_textFocus == 2 && i == m_slotPick && mode == 1;
			wchar_t info[48];
			if (m_slotClear[i] < 0) wcsncpy_s(info, TT(TX_SLOT_EMPTY), _TRUNCATE);
			else StageCaption(m_slotClear[i], info, 48);
			wchar_t shown[64];
			if (editing) {
				TacMarkBox(m_textBox, x + pad, top + rowH * i, w - pad * 2.f, rowH - U(3));
				m_textPx = U(15);
				TacCaretStr(shown, 64, m_slotEdit, m_textCaret, m_imeComp, fmodf(m_time, 1.f) < .5f);
			} else wcsncpy_s(shown, nm, _TRUNCATE);
			wchar_t line[160];
			swprintf_s(line, L"%d   %s    %s%s%s", i + 1, shown,
				info, (i == SlotCurrent()) ? L"    " : L"", (i == SlotCurrent()) ? TT(TX_SLOT_NOW) : L"");
			BOOL en = !(mode == 4 && i == m_slotPick);
			BOOL sel = (mode == 1) ? (i == m_slotPick) : FALSE;
			if (Btn(ID_SLOT_ROW0 + i, x + pad, top + rowH * i, w - pad * 2.f, rowH - U(3), line, en, sel, U(15))) {
				if (mode == 4) {
					m_slotDest = i;
					m_slotUi = 5;
					m_focusId = ID_SLOT_NO;
				} else if (mode == 7) {
					m_slotDest = i;
					m_slotJob = 1;
				} else if (mode == 8) {
					m_slotDest = i;
					m_slotUi = 6;
					m_focusId = ID_SLOT_NO;
				} else {
					if (m_textFocus == 2 && m_slotPick != i) CommitSlotName();
					m_slotPick = i;
				}
			}
		}
		float gap = U(6);
		float bx = x + pad;
		float bw = w - pad * 2.f;
		if (mode == 4 || mode == 7 || mode == 8) {
			if (Btn(ID_SLOT_BACK, bx, btnY, bw, btnH, TT(TX_CR_BACK))) {
				if (mode == 8) m_impPath[0] = 0;
				m_slotUi = 1;
				m_textFocus = 0;
			}
		} else {
			float ioY = btnY - ioH;
			float ioW = (bw - gap) * .5f;
			int slotTip = -1;
			float slotAx = 0, slotAy = 0, slotAw = 0, slotAh = 0;
			auto slotMark = [&](int id, int tx, float rx, float ry, float rw, float rh) {
				BOOL on = (m_mouseSeen && !m_navMode && Hit(rx, ry, rw, rh)) || (m_navMode && m_focusId == id);
				if (on) { slotTip = tx; slotAx = rx; slotAy = ry; slotAw = rw; slotAh = rh; }
			};
			slotMark(ID_SLOT_OUT, TX_SLH_OUT, bx, ioY, ioW, btnH);
			slotMark(ID_SLOT_IN, TX_SLH_IN, bx + ioW + gap, ioY, ioW, btnH);
			if (Btn(ID_SLOT_OUT, bx, ioY, ioW, btnH, TT(TX_SLOT_OUT), TRUE, FALSE, U(14))) {
				if (m_textFocus == 2) CommitSlotName();
				m_slotUi = 7;
				m_slotDest = -1;
				m_focusId = ID_SLOT_ROW0;
			}
			if (Btn(ID_SLOT_IN, bx + ioW + gap, ioY, ioW, btnH, TT(TX_SLOT_IN), TRUE, FALSE, U(14))) {
				if (m_textFocus == 2) CommitSlotName();
				m_slotJob = 2;
			}
			float bw5 = (bw - gap * 4.f) / 5.f;
			BOOL cur = m_slotPick == SlotCurrent();
			slotMark(ID_SLOT_USE, TX_SLH_USE, bx, btnY, bw5, btnH);
			slotMark(ID_SLOT_REN, TX_SLH_REN, bx + (bw5 + gap), btnY, bw5, btnH);
			slotMark(ID_SLOT_COPY, TX_SLH_COPY, bx + (bw5 + gap) * 2.f, btnY, bw5, btnH);
			slotMark(ID_SLOT_DEL, TX_SLH_DEL, bx + (bw5 + gap) * 3.f, btnY, bw5, btnH);
			if (Btn(ID_SLOT_USE, bx, btnY, bw5, btnH, cur ? TT(TX_SLOT_NOW) : TT(TX_SLOT_USE), !cur, FALSE, U(14))) {
				if (m_textFocus == 2) CommitSlotName();
				SwitchToSlot(m_slotPick);
			}
			if (Btn(ID_SLOT_REN, bx + (bw5 + gap), btnY, bw5, btnH, TT(TX_SLOT_REN), TRUE, m_textFocus == 2, U(14))) {
				SlotTitle(m_slotPick, m_slotEdit, TAC_SLOT_NAME);
				m_textFocus = 2;
				m_textCaret = TacWLen(m_slotEdit);
				m_imeComp[0] = 0;
			}
			if (Btn(ID_SLOT_COPY, bx + (bw5 + gap) * 2.f, btnY, bw5, btnH, TT(TX_SLOT_COPY), TRUE, FALSE, U(14))) {
				if (m_textFocus == 2) CommitSlotName();
				m_slotUi = 4;
				m_slotDest = -1;
				m_focusId = ID_SLOT_ROW0;
			}
			if (Btn(ID_SLOT_DEL, bx + (bw5 + gap) * 3.f, btnY, bw5, btnH, TT(TX_PT_DELETE), TRUE, FALSE, U(14), RGBA8(140, 50, 40, 240))) {
				if (m_textFocus == 2) CommitSlotName();
				m_slotUi = 2;
				m_focusId = ID_SLOT_NO;
			}
			if (Btn(ID_SLOT_BACK, bx + (bw5 + gap) * 4.f, btnY, bw5, btnH, TT(TX_CR_BACK), TRUE, FALSE, U(14))) {
				if (m_textFocus == 2) CommitSlotName();
				m_slotUi = 0;
				m_textFocus = 0;
			}
			if (slotTip >= 0)
				DrawHoverNote(m_r, slotAx, slotAy, slotAw, slotAh, m_ui, m_w, m_h, TT(slotTip));
		}
	} else {
		wchar_t src[TAC_SLOT_NAME], dst[TAC_SLOT_NAME], head[180];
		SlotTitle(m_slotPick, src, TAC_SLOT_NAME);
		if (mode == 5) {
			SlotTitle(m_slotDest, dst, TAC_SLOT_NAME);
			swprintf_s(head, L"%s   →   %s", src, dst);
		} else if (mode == 6) {
			SlotTitle(m_slotDest, src, TAC_SLOT_NAME);
			const wchar_t* slash = wcsrchr(m_impPath, L'\\');
			wchar_t fileCut[72];
			wcsncpy_s(fileCut, slash ? slash + 1 : m_impPath, _TRUNCATE);
			swprintf_s(head, L"%s   ←   %s", src, fileCut);
		} else wcsncpy_s(head, src, _TRUNCATE);
		const wchar_t* body = TT(TX_SLOT_WARN1);
		if (mode == 3) body = TT(TX_SLOT_WARN2);
		else if (mode == 5) body = TT(TX_SLOT_COPYQ);
		else if (mode == 6) body = TT(TX_SLOT_IN_Q);
		m_r.HudText(head, x + w * .5f, y + U(78), U(18), RGBA8(255, 236, 190), 1, 1);
		m_r.HudTextBox(body, x + pad, y + U(110), w - pad * 2.f, U(110), U(16), RGBA8(255, 220, 210));
		float bh = U(40);
		float by = y + h - pad - bh;
		float bw = (w - pad * 2.f - U(10)) * .5f;
		DWORD yesCol = (mode == 3) ? RGBA8(140, 50, 40, 240) : 0;
		if (Btn(ID_SLOT_YES, x + pad, by, bw, bh, TT(TX_PT_YES), TRUE, FALSE, 0, yesCol)) {
			if (mode == 2) { m_slotUi = 3; m_focusId = ID_SLOT_NO; }
			else if (mode == 3) DeletePickedSlot();
			else if (mode == 5) CopyPickedSlot();
			else if (mode == 6) ImportConfirmed();
		}
		if (Btn(ID_SLOT_NO, x + pad + bw + U(10), by, bw, bh, TT(TX_PT_NO))) {
			m_slotUi = (mode == 5) ? 4 : (mode == 6) ? 8 : 1;
			m_focusId = ID_SLOT_BACK;
		}
	}
	m_click = FALSE;
	m_rclick = FALSE;
	m_activateId = -1;
}

void Game::DrawPerfHud()
{
	if (!TacFpsOn(m_save)) return;
	if (m_screen == SC_LOADING || m_screen == SC_FAIL) return;
	if (m_fps < 1.f) return;
	float fps = m_fps;
	if (fps > 999.f) fps = 999.f;
	float ms = m_workAvg * 1000.f;
	if (ms < 0.05f) ms = m_r.GpuMs();
	if (ms < 0.05f && fps > 1.f) ms = 1000.f / fps;
	if (ms > 999.f) ms = 999.f;
	int q = QualityNow();
	int pace = PaceHz();
	int plus = m_r.QualityPlus();
	static int s_fps10 = 0, s_ms10 = 0, s_q = -1, s_pace = -1, s_auto = -1, s_plus = -999;
	static float s_stamp = -10.f, s_homeScale = 1.f;
	if (s_fps10 <= 0 || fabsf(m_time - s_stamp) >= 0.15f || s_q != q || s_pace != pace || s_auto != (int)m_save.quality || s_plus != plus) {
		s_fps10 = (int)(fps * 10.f + 0.5f);
		s_ms10 = (int)(ms * 10.f + 0.5f);
		if (s_fps10 > 9999) s_fps10 = 9999;
		if (s_ms10 > 9999) s_ms10 = 9999;
		s_q = q;
		s_pace = pace;
		s_auto = (int)m_save.quality;
		s_plus = plus;
		s_stamp = m_time;
	}
	int fps10 = s_fps10;
	int ms10 = s_ms10;
	const wchar_t* mode = LangPick14(L"モード", L"mode", L"mode", L"modo", L"modo", L"모드", L"模式", L"وضع", L"режим", L"Modus", L"modo", L"modus", L"tryb", L"mod");
	// 細段の符号は FPS 表示にだけ出す。設定画面の名前は変えない。
	// + は限界突破のみ +4 以上を数字で、ほかは記号 3 つまで。超軽量の下は - / -- / -N。
	wchar_t sign[12];
	sign[0] = 0;
	if (plus > 0) {
		if (q == 6 && plus > 3) swprintf_s(sign, L"+%d", plus);
		else { int n = plus > 3 ? 3 : plus, i = 0; for (; i < n; i++) sign[i] = L'+'; sign[i] = 0; }
	} else if (plus < 0) {
		int mm = -plus;
		if (mm > 2) swprintf_s(sign, L"-%d", mm);
		else { int i = 0; for (; i < mm; i++) sign[i] = L'-'; sign[i] = 0; }
	}
	wchar_t qlabel[48];
	swprintf_s(qlabel, L"%s%s", TT(TacQualityTx(q)), sign);
	wchar_t line[160];
	if (m_save.quality == TAC_Q_AUTO)
		swprintf_s(line, L"%d.%dfps %d.%dms 1/%d%s %s %s", fps10 / 10, fps10 % 10, ms10 / 10, ms10 % 10, pace, mode, TT(TX_SET_Q_AUTO), qlabel);
	else
		swprintf_s(line, L"%d.%dfps %d.%dms 1/%d%s %s", fps10 / 10, fps10 % 10, ms10 / 10, ms10 % 10, pace, mode, qlabel);
	float px = U(13);
	if (px < 11.f) px = 11.f;
	float pad = U(8);
	const BOOL onHome = (m_screen == SC_BASE && m_homeUi && !m_mapLook && !m_shop && !m_codex && !m_slotUi && m_jobRedo != 1 && m_jobRedo != 3);
	if (onHome && s_homeScale < 0.99f) px = max(9.f, px * s_homeScale);
	float tw = m_r.TextWidth(line, px, 0);
	float th = px + (onHome && s_homeScale < 0.99f ? U(6) : U(8));
	float bw = tw + pad * 2.f;
	float x = (float)m_w - bw - U(10);
	float y = U(8);
	if (m_screen == SC_BATTLE && m_hud.col > 80.f) {
		float gapTop = m_orderBottom + U(6);
		float gapBot = (float)m_h - m_hud.margin;
		if (m_miniHitN > 0) {
			float topMini = m_miniY[0];
			for (int i = 1; i < m_miniHitN && i < 3; i++) if (m_miniY[i] < topMini) topMini = m_miniY[i];
			gapBot = topMini - U(4);
		}
		float colX = m_hud.orderX;
		float colW = m_hud.orderW > 8.f ? m_hud.orderW : (m_hud.col > 0.f ? (float)m_w - m_hud.col : bw);
		if (gapBot - gapTop >= th + 2.f && colW >= 48.f) {
			float fit = colW - U(4);
			if (bw > fit && fit > 36.f) {
				px = px * fit / bw;
				if (px < 9.f) px = 9.f;
				tw = m_r.TextWidth(line, px, 0);
				th = px + U(6);
				bw = tw + pad * 2.f;
			}
			x = colX + max(0.f, (colW - bw) * 0.5f);
			y = gapTop;
			if (x + bw > colX + colW - 2.f) x = colX + colW - bw - 2.f;
		} else {
			x = m_hud.margin;
			y = m_hud.panelTop - th - U(6);
			if (y < m_hud.partyB + U(4)) y = m_hud.partyB + U(4);
			float right = m_hud.col - U(8);
			if (x + bw > right) {
				px = max(9.f, px * (right - x) / max(bw, 1.f));
				tw = m_r.TextWidth(line, px, 0);
				th = px + U(6);
				bw = tw + pad * 2.f;
				y = m_hud.panelTop - th - U(6);
				if (y < m_hud.partyB + U(4)) y = m_hud.partyB + U(4);
			}
			if (y + th > m_hud.panelTop - 2.f) {
				x = m_hud.stageR + U(6);
				y = m_hud.margin;
				if (x + bw > m_hud.col - U(4)) x = max(m_hud.margin, m_hud.col - U(4) - bw);
			}
		}
	} else if (onHome) {
		float margin = max(8.f, min(U(20), (float)m_w * .02f));
		float pw = min(U(330), (float)m_w - margin * 2.f);
		float ph = min((float)m_h - margin * 2.f, (float)m_h - 8.f);
		float titleH = min(U(24), ph * .045f);
		float titlePx = FitTextPx(TT(TX_TITLE), pw - U(20), titleH, 1);
		float titleCy = margin + titleH + 8.f;
		float titleW = m_r.TextWidth(TT(TX_TITLE), titlePx, 1);
		float titleR = margin + pw * .5f + titleW * .5f + U(8);
		float right = margin + pw - U(8);
		float free = right - titleR;
		if (free < bw && free > 48.f) {
			float scale = free / bw;
			s_homeScale *= scale;
			if (s_homeScale < 0.45f) s_homeScale = 0.45f;
			px = max(9.f, px * scale);
			tw = m_r.TextWidth(line, px, 0);
			th = px + U(6);
			bw = tw + pad * 2.f;
		} else if (free > bw * 1.18f && s_homeScale < 1.f) {
			s_homeScale = 1.f;
		}
		if (bw <= free) {
			x = right - bw;
			y = titleCy - th * .5f;
		} else {
			x = margin + U(8);
			y = titleCy + titleH * .5f + U(2);
			float btnTop = margin + titleH * 2.f + 14.f;
			if (y + th > btnTop - 2.f) y = max(titleCy + titleH * .5f + 1.f, btnTop - th - 2.f);
		}
	}
	if (x < U(4)) x = U(4);
	if (y < U(4)) y = U(4);
	if (x + bw > (float)m_w - U(4)) x = (float)m_w - U(4) - bw;
	if (y + th > (float)m_h - U(4)) y = (float)m_h - U(4) - th;
	Panel(x, y, bw, th, 0.82f);
	float right = x + pad + tw;
	m_r.HudText(line, right, y + th * 0.5f, px, RGBA8(236, 238, 244), 2, 0);
}

void Game::DrawBaseUi()
{
	if (m_jobRedo == 1 || m_jobRedo == 3) { DrawJobGate(); return; }
	if (m_slotUi) { DrawSlotUi(); return; }
	if (m_codex) { DrawCodex(); return; }
	if (m_shop) { DrawShop(); return; }
	if (m_mapLook) {
		float bw = min(U(160.f), max(72.f, (float)m_w * .22f));
		float bh = min(U(40.f), max(28.f, (float)m_h * .07f));
		float bx = max(12.f, U(16.f));
		float by = (float)m_h - bh - max(12.f, U(16.f));
		if (Btn(ID_BASE_LOOK_BACK, bx, by, bw, bh, TT(TX_CR_BACK))) {
			m_mapLook = 0;
			m_showYaw = m_camYaw;
			return;
		}
		float hx = bx + bw + 12.f;
		float hw = (float)m_w - hx - 16.f;
		if (hw > 80.f)
			m_r.HudTextBox(TT(TX_MAP_LOOK_HINT), hx, by, hw, bh, min(U(14.f), bh * .36f), RGBA8(236, 236, 240));
		{
			float ms = min(U(176.f), min((float)m_w, (float)m_h) * 0.24f);
			float mx = (float)m_w - ms - max(12.f, U(16.f));
			float my = max(12.f, U(16.f));
			DrawShowMinimap(mx, my, ms);
			int nL = m_r.MinimapLayers();
			if (nL > 1) {
				wchar_t ltxt[32];
				swprintf_s(ltxt, L"L%d / %d", Clampi(m_cLayer + 1, 1, nL), nL);
				m_r.HudText(ltxt, mx + U(28), my + U(14), U(14), RGBA8(255, 226, 150), 1, 1);
			}
		}
		if (m_click && !m_dragPan) {
			m_click = FALSE;
			V3 org, dir;
			m_r.ScreenRay((float)m_clickX, (float)m_clickY, org, dir);
			V3 c = v3(32, 0, 32);
			if (m_showN > 0) {
				c = v3(0, 0, 0);
				for (int i = 0; i < m_showN; i++) c = c + m_showPos[i];
				c = c * (1.f / m_showN);
			} else if (m_showMap.nP > 0) {
				int px = m_showMap.pStartX[0], pz = m_showMap.pStartZ[0];
				c = v3(px + .5f, m_showMap.StandY(px, pz), pz + .5f);
			}
			float curX = Clampf(c.x + m_camPan.x, 1.f, (float)MAPN - 2.f);
			float curZ = Clampf(c.z + m_camPan.z, 1.f, (float)MAPN - 2.f);
			int curIx = Clampi((int)floorf(curX), 0, MAPN - 1), curIz = Clampi((int)floorf(curZ), 0, MAPN - 1);
			int curH = LayerHt(m_showMap.At(curIx, curIz), m_cLayer);
			int bx2 = -1, bz2 = -1, bl2 = 0;
			float bestT = 1e9f;
			float hlen = sqrtf(dir.x * dir.x + dir.z * dir.z);
			float dt = hlen > 0.15f ? min(0.28f, 0.24f / hlen) : 0.24f;
			int prevX = -9999, prevZ = -9999;
			for (float t = 0.05f; t < 260.f; t += dt) {
				V3 p = org + dir * t;
				if (p.y < -4.f && dir.y <= 0.f) break;
				int ix = (int)floorf(p.x), iz = (int)floorf(p.z);
				if (!Map::In(ix, iz)) { prevX = prevZ = -9999; continue; }
				if (ix == prevX && iz == prevZ) continue;
				prevX = ix; prevZ = iz;
				const Cell& mc = m_showMap.At(ix, iz);
				if (mc.t == T_VOID) continue;
				int nL = CellLayN(mc);
				for (int L = 0; L < nL; L++) {
					float y = m_showMap.WalkY(ix, iz, L);
					if (p.y <= y + 0.35f && p.y >= y - 0.85f && t < bestT) {
						bestT = t; bx2 = ix; bz2 = iz; bl2 = L;
					}
				}
			}
			if (bx2 >= 0) {
				const Cell& picked = m_showMap.At(bx2, bz2);
				int nL = CellLayN(picked);
				int bestL = bl2;
				if (bx2 == curIx && bz2 == curIz && nL >= 2) {
					bestL = (m_cLayer + 1) % nL;
				} else if (nL >= 2) {
					int bestDh = 99999;
					for (int L = 0; L < nL; L++) {
						int dh = abs(LayerHt(picked, L) - curH);
						if (dh < bestDh) { bestDh = dh; bestL = L; }
					}
				}
				m_cLayer = bestL;
				m_camPan.x = (bx2 + 0.5f) - c.x;
				m_camPan.z = (bz2 + 0.5f) - c.z;
				m_camPan.y = m_showMap.WalkY(bx2, bz2, bestL) - c.y;
				TacSfx(TS_CURSOR);
			}
		}
		return;
	}
	if (!m_homeUi) return;
	// 開始メニューは出撃カードより後に描く。それまでは下のボタンを押させない。
	BOOL modal = m_sortieAsk != 0;
	BOOL savedClick = m_click;
	int savedAct = m_activateId;
	if (modal) { m_click = FALSE; m_activateId = -1; }
	float margin = max(8.f, min(U(20), (float)m_w * .02f));
	float pw = min(U(330), (float)m_w - margin * 2.f);
	float ph = min((float)m_h - margin * 2.f, (float)m_h - 8.f);
	float x = margin, y = margin;
	if (x + pw > m_w) pw = (float)m_w - x - 4.f;
	if (y + ph > m_h) ph = (float)m_h - y - 4.f;
	Panel(x, y, pw, ph);
	float titleH = min(U(24), ph * .045f);
	float titlePx = FitTextPx(TT(TX_TITLE), pw - U(20), titleH, 1);
	m_r.HudText(TT(TX_TITLE), x + pw * .5f, y + titleH + 8.f, titlePx, RGBA8(255, 226, 150), 1, 1);
	float helpH = min(U(40), max(24.f, ph * .07f));
	float helpY = y + ph - helpH - max(6.f, ph * .015f);
	float top = y + titleH * 2.f + 14.f;
	float midRoom = helpY - top - 4.f;
	float midNeed = U(470);
	float k = midNeed > 1.f ? min(1.f, midRoom / midNeed) : 1.f;
	if (k < .5f) k = .5f;
	auto Ku = [&](float px) { return U(px) * k; };
	float by = top;
	float bw = pw - max(16.f, pw * .1f), bh = Ku(44), bx = x + (pw - bw) * .5f;
	int tipTx = -1;
	float tipAx = 0, tipAy = 0, tipAw = 0, tipAh = 0;
	auto mark = [&](int id, int tx, float rowX, float rowY, float rowW, float rowH) {
		BOOL on = (m_mouseSeen && !m_navMode && Hit(rowX, rowY, rowW, rowH)) || (m_navMode && m_focusId == id);
		if (on) { tipTx = tx; tipAx = rowX; tipAy = rowY; tipAw = rowW; tipAh = rowH; }
	};
	wchar_t st[64];
	int shownTh = m_themeSel >= 0 ? m_themeSel : m_showMap.theme;
	{
		wchar_t cur[40], cap[40];
		StageText(m_save.stageSel, cur, 40);
		StageText(StageShownMax(m_save.stageCleared), cap, 40);
		swprintf_s(st, L"%s / %s   %s", cur, cap, TT(ThemeNameTx(shownTh)));
	}
	mark(ID_BASE_STAGE, TX_BSH_STAGE, bx, by, bw, Ku(40));
	int d = Sel(ID_BASE_STAGE, bx, by, bw, Ku(40), TT(TX_BASE_STAGE), st);
	if (d) {
		int step = m_keyShift ? 100 : 10;
		if ((GetKeyState(VK_CONTROL) & 0x8000) == 0 && !m_keyShift) step = 1;
		int prev = m_save.stageSel;
		int mx = StagePlayMax(m_save.stageCleared);
		m_save.stageSel = Clampi(m_save.stageSel + d * step, 1, mx);
		if (m_save.stageSel != prev) {
			m_mapSeed = 0;
			m_mapSeedStage = -1;
			m_showBuilt = FALSE;
		}
	}
	by += Ku(46);
	wchar_t cl[96];
	int sumHp = 0, sumMp = 0, sumLv = 0, sumN = 0;
	int pcap = PartyCap();
	for (int i = 0; i < pcap; i++) {
		int r = m_save.party[i];
		if (r < 0 || r >= MAX_ROSTER || !m_save.roster[r].used) continue;
		const CharData& c = m_save.roster[r];
		sumHp += c.stat[S_HP];
		sumMp += c.stat[S_MP];
		sumLv += c.lv;
		sumN++;
	}
	float statPx = min(U(14), Ku(16));
	float statMax = bw - U(8);
	auto statLine = [&](const wchar_t* s, int tx) {
		float px = FitTextPx(s, statMax, statPx, 0);
		if (m_mouseSeen && Hit(bx, by, bw, Ku(18))) { tipTx = tx; tipAx = bx; tipAy = by; tipAw = bw; tipAh = Ku(18); }
		m_r.HudText(s, bx + U(4), by + px * 0.15f, px, RGBA8(200, 200, 210), 0, 0);
		by += Ku(18);
	};
	{
		wchar_t sn[40];
		StageText(m_save.stageCleared, sn, 40);
		swprintf_s(cl, L"%s: %s", TT(TX_BASE_CLEARED), sn);
	}
	statLine(cl, TX_BSH_CLEAR);
	swprintf_s(cl, L"%s  %s", TT(TX_GOLD), TacNum(m_save.gold));
	statLine(cl, TX_BSH_GOLD);
	swprintf_s(cl, L"%s %s   %s %s", TT(TX_ST_HP), TacNum(sumHp), TT(TX_ST_MP), TacNum(sumMp));
	statLine(cl, TX_BSH_SUM);
	if (sumN > 0) {
		int avg10 = (sumLv * 10 + sumN / 2) / sumN;
		swprintf_s(cl, L"%s  %d.%d", TT(TX_BASE_AVGLV), avg10 / 10, avg10 % 10);
	} else swprintf_s(cl, L"%s  —", TT(TX_BASE_AVGLV));
	statLine(cl, TX_BSH_AVGLV);
	int np = PartyCount();
	mark(ID_BASE_SORTIE, TX_BSH_SORTIE, bx, by, bw, bh + Ku(8));
	if (Btn(ID_BASE_SORTIE, bx, by, bw, bh + Ku(8), TT(TX_BASE_SORTIE), np > 0, FALSE, min(U(22), bh * .5f), RGBA8(170, 60, 50, 240))) {
		ProbeSuspend();
		if (m_midStage == m_save.stageSel || m_autoStage == m_save.stageSel) { m_sortieAsk = 1; m_focusId = ID_SORTIE_START; return; }
		StartBattle(m_save.stageSel);
		return;
	}
	by += bh + Ku(14);
	float gapb = Ku(8);
	float halfW = (bw - gapb) * .5f;
	float hfs = min(U(15), bh * .36f);
	mark(ID_BASE_PARTY, TX_BSH_PARTY, bx, by, halfW, bh);
	mark(ID_BASE_SHOP, TX_BSH_SHOP, bx + halfW + gapb, by, halfW, bh);
	if (Btn(ID_BASE_PARTY, bx, by, halfW, bh, TT(TX_BASE_PARTY), RosterCount() > 0, FALSE, hfs)) { EnterParty(); return; }
	if (Btn(ID_BASE_SHOP, bx + halfW + gapb, by, halfW, bh, TT(TX_SHOP), TRUE, FALSE, hfs)) {
		m_shop = 1; m_shopPage = 0; m_shopSellPage = 0; m_shopKind = 0; m_shopSuper = 0; m_shopHold = 0; m_shopFit = 0; m_partyBack = 0;
		int cap = PartyCap();
		for (int i = 0; i < cap; i++) {
			int r = m_save.party[i];
			if (r >= 0 && m_save.roster[r].used) { m_shopLine = ClassLine(m_save.roster[r].cls); break; }
		}
		return;
	}
	by += bh + Ku(8);
	mark(ID_BASE_CREATE, TX_BSH_CREATE, bx, by, halfW, bh);
	mark(ID_BASE_EVOLVE, TX_BSH_EVOLVE, bx + halfW + gapb, by, halfW, bh);
	if (Btn(ID_BASE_CREATE, bx, by, halfW, bh, TT(TX_BASE_CREATE), RosterCount() < RosterCap(), FALSE, hfs)) { m_createFromParty = 0; EnterCreate(-1); return; }
	if (Btn(ID_BASE_EVOLVE, bx + halfW + gapb, by, halfW, bh, TT(TX_BASE_EVOLVE), RosterCount() > 0, FALSE, hfs)) { m_evFromParty = 0; EnterEvolve(); return; }
	by += bh + Ku(8);
	mark(ID_BASE_CODEX, TX_BSH_CODEX, bx, by, halfW, bh);
	mark(ID_BASE_SET, TX_BSH_SET, bx + halfW + gapb, by, halfW, bh);
	if (Btn(ID_BASE_CODEX, bx, by, halfW, bh, TT(TX_BASE_CODEX), TRUE, FALSE, hfs)) { m_codex = 1; m_codexPage = 0; return; }
	if (Btn(ID_BASE_SET, bx + halfW + gapb, by, halfW, bh, TT(TX_SET_OPEN), TRUE, m_baseOpt != 0, hfs)) m_baseOpt = !m_baseOpt;
	by += bh + Ku(8);
	{
		wchar_t sn[TAC_SLOT_NAME], sb[80];
		SlotTitle(SlotCurrent(), sn, TAC_SLOT_NAME);
		swprintf_s(sb, L"%s  %s", TT(TX_SLOT), sn);
		mark(ID_BASE_SAVESLOT, TX_BSH_SLOT, bx, by, bw, bh);
		if (Btn(ID_BASE_SAVESLOT, bx, by, bw, bh, sb, TRUE, FALSE, hfs)) { OpenSlotPanel(); return; }
	}
	by += bh + Ku(12);
	if (m_baseOpt) {
		const int nOpt = 14;
		float room = helpY - 8.f - by;
		if (room < 8.f) room = 8.f;
		float rowH = room / (float)nOpt;
		float rowCap = Ku(36);
		if (rowH > rowCap) rowH = rowCap;
		float bhOpt = max(14.f, rowH - 3.f);
		auto take = [&]() { float y0 = by; by += rowH; return y0; };
		float oy = take();
		mark(ID_BASE_QUALITY, TX_BSH_QUALITY, bx, oy, bw, bhOpt);
		wchar_t qv[72];
		if (m_save.quality == TAC_Q_AUTO)
			swprintf_s(qv, L"%s  %s", TT(TX_SET_Q_AUTO), TT(TacQualityTx(QualityNow())));
		else wcscpy_s(qv, TT(TacQualityTx(m_save.quality)));
		if (int q = Sel(ID_BASE_QUALITY, bx, oy, bw, bhOpt, TT(TX_SET_QUALITY), qv)) {
			PickQuality(q);
		}
		oy = take();
		mark(ID_BASE_ANIM, TX_BSH_ANIM, bx, oy, bw, bhOpt);
		if (Sel(ID_BASE_ANIM, bx, oy, bw, bhOpt, TT(TX_SET_ANIM), TT(m_save.battleAnim ? TX_SET_ANIM_SHORT : TX_SET_ANIM_FULL))) m_save.battleAnim = !m_save.battleAnim;
		oy = take();
		{
			static const int paceTx[6] = { TX_PACE0, TX_PACE1, TX_PACE2, TX_PACE3, TX_PACE4, TX_PACE5 };
			mark(ID_BASE_PACE, TX_BSH_PACE, bx, oy, bw, bhOpt);
			if (int d = Sel(ID_BASE_PACE, bx, oy, bw, bhOpt, TT(TX_SET_PACE), TT(paceTx[TacPace(m_save)]))) TacSetPace(m_save, TacPace(m_save) + d);
		}
		oy = take();
		{
			static const int paceTx[6] = { TX_PACE0, TX_PACE1, TX_PACE2, TX_PACE3, TX_PACE4, TX_PACE5 };
			mark(ID_BASE_CUT, TX_BSH_CUTSPD, bx, oy, bw, bhOpt);
			if (int d = Sel(ID_BASE_CUT, bx, oy, bw, bhOpt, TT(TX_SET_CUTSPD), TT(paceTx[TacCutPace(m_save)]), m_save.battleAnim ? 0 : 1)) TacSetCutPace(m_save, TacCutPace(m_save) + d);
		}
		oy = take();
		mark(ID_BASE_GRID, TX_BSH_GRID, bx, oy, bw, bhOpt);
		if (Sel(ID_BASE_GRID, bx, oy, bw, bhOpt, TT(TX_SET_GRID), TT(TacGridOn(m_save) ? TX_CR_ON : TX_CR_OFF))) m_save.showGrid ^= 1;
		oy = take();
		mark(ID_BASE_THREAT, TX_BSH_THREAT, bx, oy, bw, bhOpt);
		if (Sel(ID_BASE_THREAT, bx, oy, bw, bhOpt, TT(TX_SET_THREAT), TT(TacThreatOn(m_save) ? TX_CR_ON : TX_CR_OFF))) m_save.showGrid ^= 2;
		oy = take();
		mark(ID_BASE_AI, TX_BSH_AI, bx, oy, bw, bhOpt);
		if (int d = Sel(ID_BASE_AI, bx, oy, bw, bhOpt, TT(TX_SET_AI), TT(TacAiTx(TacAi(m_save))))) TacSetAi(m_save, TacAi(m_save) + d);
		oy = take();
		{
			BOOL autoQ = m_save.quality == TAC_Q_AUTO;
			wchar_t vs[32];
			if (autoQ) swprintf_s(vs, L"%s  1/%d", TT(TX_SET_Q_AUTO), PaceHz());
			else swprintf_s(vs, L"1/%d", TacVsyncHz(m_save));
			mark(ID_BASE_SYNC, TX_BSH_SYNC, bx, oy, bw, bhOpt);
			if (int d = Sel(ID_BASE_SYNC, bx, oy, bw, bhOpt, TT(TX_SET_SYNC), vs, autoQ ? 0 : 1)) {
				TacSetVsync(m_save, TacVsync(m_save) + d);
				m_syncRun = -1;
				m_syncArmN = 0;
			}
		}
		oy = take();
		mark(ID_BASE_WIN, TX_BSH_WIN, bx, oy, bw, bhOpt);
		if (Sel(ID_BASE_WIN, bx, oy, bw, bhOpt, TT(TX_SET_WIN), TT(TacWinTx(TacWinMode(m_save))))) TacSetWinMode(m_save, TacWinMode(m_save) + 1);
		oy = take();
		mark(ID_BASE_FPS, TX_BSH_FPS, bx, oy, bw, bhOpt);
		if (Sel(ID_BASE_FPS, bx, oy, bw, bhOpt, TT(TX_SET_FPS), TT(TacFpsOn(m_save) ? TX_CR_ON : TX_CR_OFF))) TacSetFps(m_save, !TacFpsOn(m_save));
		float kSound = U(34) > 1.f ? rowH / U(34) : k;
		by = DrawSoundOpts(bx, by, bw, kSound, &tipTx, &tipAy, &tipAx, &tipAw, &tipAh);
	}
	if (helpY + helpH > y + ph - 2.f) helpY = y + ph - helpH - 2.f;
	mark(ID_BASE_HELP, TX_BSH_HELP, bx, helpY, bw * .48f, helpH);
	mark(ID_BASE_CLOSE, TX_BSH_CLOSE, bx + bw * .52f, helpY, bw * .48f, helpH);
	if (Btn(ID_BASE_HELP, bx, helpY, bw * .48f, helpH, TT(TX_BT_HELP))) m_showHelp = TRUE;
	if (Btn(ID_BASE_CLOSE, bx + bw * .52f, helpY, bw * .48f, helpH, TT(TX_BASE_CLOSE))) m_wantClose = TRUE;
	const wchar_t* hint = NULL;
	if (RosterCount() == 0) hint = TT(TX_BASE_HINT_NOCHAR);
	else if (np == 0) hint = TT(TX_BASE_HINT_NOPARTY);
	float marginR = max(8.f, min(U(16.f), (float)m_w * .02f));
	float rightX = x + pw + max(8.f, U(10));
	float rightR = (float)m_w - marginR;
	float rightW = rightR - rightX;
	if (rightW < 36.f) { rightX = x + pw + 4.f; rightR = (float)m_w - 4.f; rightW = max(24.f, rightR - rightX); }
	float themeSelH = max(22.f, min(U(34.f), (float)m_h * 0.06f));
	float themeBtnH = max(22.f, min(U(38.f), (float)m_h * 0.07f));
	float themeH = themeSelH + 6.f + themeBtnH + 6.f + themeBtnH + 6.f + themeSelH + 6.f + themeSelH;
	float themeTop = (float)m_h - marginR - themeH;
	float noteH = max(26.f, min(U(64.f), (float)m_h * 0.1f));
	float noteTop = themeTop - 6.f - noteH;
	float areaTop = marginR;
	float areaBot = noteTop - 6.f;
	if (areaBot - areaTop < 48.f) {
		noteH = 22.f;
		themeTop = (float)m_h - 4.f - themeH;
		noteTop = themeTop - 4.f - noteH;
		areaBot = noteTop - 4.f;
		if (areaBot < areaTop + 16.f) areaBot = areaTop + 16.f;
	}
	float areaH = max(16.f, areaBot - areaTop);
	float mapWant = min(U(220.f), min(areaH, rightW) * 0.46f);
	int cap = PartyCap();
	int cols = 5;
	{
		int bestRows = (cap + 4) / 5;
		for (int c = 6; c <= 8 && c <= cap; c++) {
			float cwTry = (rightW - 8.f * (float)(c - 1)) / (float)c;
			if (cwTry < 44.f) continue;
			int rows = (cap + c - 1) / c;
			if (rows < bestRows) { cols = c; bestRows = rows; }
		}
	}
	int rowsN = (cap + cols - 1) / cols;
	BOOL mapBeside = mapWant >= 56.f && (rightW - mapWant - 8.f) / (float)cols >= 44.f;
	float mapS = 0.f, mapX = 0.f, mapY = 0.f;
	float cardX = rightX, cardW = rightW, cardY = areaTop, cardH = areaH;
	if (mapBeside) {
		mapS = mapWant;
		cardW = rightW - mapS - 8.f;
		mapX = rightR - mapS;
		mapY = areaTop;
	} else if (mapWant >= 48.f && areaH > 96.f) {
		mapS = min(mapWant, min(rightW * 0.55f, areaH * 0.34f));
		cardH = areaH - mapS - 6.f;
		mapX = rightR - mapS;
		mapY = cardY + cardH + 6.f;
	}
	float deployTitle = min(U(22.f), max(11.f, cardH * 0.16f));
	float gridTop = cardY + deployTitle + 4.f;
	float gridH = max(8.f, cardY + cardH - gridTop);
	float gap = max(3.f, min(U(10.f), cardW * 0.02f));
	float cw = (cardW - gap * (float)(cols - 1)) / (float)cols;
	float chh = (gridH - gap * (float)(rowsN - 1)) / (float)rowsN;
	if (cw < 6.f) cw = 6.f;
	// 縦いっぱいに引き伸ばさない。余った高さは空いたままにする。
	float chCap = cw * 1.18f;
	if (chCap < 68.f) chCap = 68.f;
	if (chh > chCap) chh = chCap;
	if (chh < 6.f) chh = 6.f;
	float cx0 = cardX;
	float cy = gridTop;
	m_r.HudText(TT(TX_PT_DEPLOY), cx0, cardY + deployTitle * .75f, min(U(16.f), deployTitle), RGBA8(255, 226, 150), 0, 1);
	int hovR = -1;
	float hovX = 0, hovY = 0;
	for (int i = 0; i < cap; i++) {
		int col = i % cols, row = i / cols;
		float cx = cx0 + col * (cw + gap);
		float ry = cy + row * (chh + gap);
		int r = m_save.party[i];
		m_r.HudPanel(cx, ry, cw, chh, RGBA8(16, 20, 36, 200), RGBA8(150, 128, 86));
		if (r >= 0 && m_save.roster[r].used) {
			const CharData& c = m_save.roster[r];
			float ps = min(max(8.f, cw - 8.f), chh * .55f);
			DrawPortrait(RosterPortrait(r), cx + (cw - ps) * .5f, ry + min(U(6), chh * .08f), ps, RGBA8(120, 160, 255));
			if (chh > ps + 14.f) {
				float nfs = min(U(14), max(8.f, chh * .12f));
				m_r.HudText(c.name, cx + cw * .5f, ry + ps + min(U(16), (chh - ps) * .35f), FitTextPx(c.name, cw - 8.f, nfs, 1), RGBA8(255, 255, 255), 1, 1);
			}
			if (chh > ps + 28.f) {
				wchar_t l[80];
				swprintf_s(l, L"%s %s %s", ClassName(c.cls), TT(TX_MISC_LV), TacNumU64(CharTrueLv(c)));
				float lfs = min(U(12), max(8.f, chh * .1f));
				m_r.HudText(l, cx + cw * .5f, ry + ps + min(U(32), (chh - ps) * .7f), FitTextPx(l, cw - 8.f, lfs, 0), RGBA8(210, 210, 200), 1, 0);
			}
		} else {
			m_r.HudText(L"—", cx + cw * .5f, ry + chh * .5f, U(22), RGBA8(120, 120, 130), 1, 0);
			if (m_mouseSeen && Hit(cx, ry, cw, chh)) { tipTx = TX_BSH_EMPTY; tipAx = cx; tipAy = ry; tipAw = cw; tipAh = chh; }
		}
		if (r >= 0 && m_save.roster[r].used && Hit(cx, ry, cw, chh)) { hovR = r; hovX = cx; hovY = ry; }
	}
	if (hovR >= 0) {
			const CharData& c = m_save.roster[hovR];
			float tw = min(U(420.f), max(120.f, rightW * .86f));
			float th = min(U(280.f), max(90.f, noteTop - 12.f));
			float tx = hovX + cw + 8.f;
			if (tx + tw > rightR - 4.f) tx = hovX - tw - 8.f;
			if (tx < x + pw + 4.f) tx = rightX;
			float ty = hovY;
			if (ty + th > noteTop - 4.f) ty = noteTop - 4.f - th;
			if (ty < 8.f) ty = 8.f;
			m_r.HudPanel(tx, ty, tw, th, RGBA8(12, 14, 26, 248), RGBA8(210, 180, 110));
			float ps = min(U(56), th * .28f);
			DrawPortrait(RosterPortrait(hovR), tx + U(8), ty + U(8), ps, RGBA8(120, 160, 255));
			float hx = tx + ps + U(14);
			float hw = tw - ps - U(22);
			m_r.HudText(c.name, hx, ty + U(18), FitTextPx(c.name, hw, U(16), 1), RGBA8(255, 236, 190), 0, 1);
			wchar_t line[96];
			swprintf_s(line, L"%s  %s %s", ClassName(c.cls), TT(TX_MISC_LV), TacNumU64(CharTrueLv(c)));
			m_r.HudText(line, hx, ty + U(38), FitTextPx(line, hw, U(13), 0), RGBA8(210, 214, 230), 0, 0);
			const wchar_t* wpn = (c.reserved[6] > 0) ? GearName(c.reserved[6]) : TT(TX_PT_NONE);
			const wchar_t* arm = (c.reserved[7] > 0) ? GearName(c.reserved[7]) : TT(TX_PT_NONE);
			swprintf_s(line, L"%s  %s", TT(TX_GEAR_WPN), wpn);
			m_r.HudText(line, tx + U(8), ty + ps + U(16), FitTextPx(line, tw - U(16), U(12), 0), RGBA8(230, 226, 210), 0, 0);
			swprintf_s(line, L"%s  %s", TT(TX_GEAR_ARM), arm);
			m_r.HudText(line, tx + U(8), ty + ps + U(32), FitTextPx(line, tw - U(16), U(12), 0), RGBA8(230, 226, 210), 0, 0);
			float statTop = ty + ps + U(48);
			float statBot = ty + th - U(6);
			float pitch = (statBot - statTop) / 10.f;
			if (pitch > U(16)) pitch = U(16);
			if (pitch < 9.f) pitch = 9.f;
			float colW = (tw - U(16)) * .5f;
			for (int st = 0; st < S_COUNT; st++) {
				int row = st / 2, col = st % 2;
				float sy = statTop + row * pitch;
				if (sy + pitch > statBot + 1.f) break;
				swprintf_s(line, L"%s %s", TT(TX_ST_HP + st), TacNum(c.stat[st]));
				float sx = tx + U(8) + col * colW;
				m_r.HudText(line, sx, sy + pitch * .45f, FitTextPx(line, colW - U(6), min(U(12), pitch * .72f), 0), RGBA8(220, 224, 236), 0, 0);
			}
	}
	if (mapS >= 48.f) DrawShowMinimap(mapX, mapY, mapS);
	if (!m_sortieAsk) {
		float bw2 = min(U(220.f), rightW);
		if (bw2 < 48.f) bw2 = rightW;
		float bx2 = rightR - bw2;
		float by2 = themeTop + themeSelH + 6.f;
		int shown = m_themeSel >= 0 ? m_themeSel : m_showMap.theme;
		mark(ID_BASE_THEME, TX_BSH_THEME, bx2, themeTop, bw2, themeSelH);
		mark(ID_BASE_REROLL, TX_BSH_REROLL, bx2, by2, bw2, themeBtnH);
		float lookY = by2 + themeBtnH + 6.f;
		mark(ID_BASE_LOOK, TX_MAP_LOOK_HINT, bx2, lookY, bw2, themeBtnH);
		if (int d = Sel(ID_BASE_THEME, bx2, themeTop, bw2, themeSelH, TT(TX_BT_TERRAIN), TT(ThemeNameTx(shown)))) {
			int cur = shown;
			m_themeSel = (cur + (d > 0 ? 1 : TH_COUNT - 1)) % TH_COUNT;
			m_save.spare[8] = m_themeSel + 1;
			m_mapSeed = 0;
			m_mapSeedStage = -1;
			m_showBuilt = FALSE;
			BuildShowcase();
			Persist();
			TacSfx(TS_OK_MAP);
			return;
		}
		m_btnSfx = TS_OK_MAP;
		if (Btn(ID_BASE_REROLL, bx2, by2, bw2, themeBtnH, TT(TX_MAP_REROLL))) {
			m_mapSeed = 0;
			m_mapSeedStage = -1;
			m_showBuilt = FALSE;
			BuildShowcase();
			return;
		}
		float skyY = lookY + themeBtnH + 6.f;
		int skyWx = WX_CLEAR, skyHr = HR_NOON;
		HomeSky(skyWx, skyHr);
		mark(ID_BASE_WX, TX_HOME_WX, bx2, skyY, bw2, themeSelH);
		mark(ID_BASE_HR, TX_HOME_HR, bx2, skyY + themeSelH + 6.f, bw2, themeSelH);
		if (Btn(ID_BASE_LOOK, bx2, lookY, bw2, themeBtnH, TT(TX_MAP_LOOK))) {
			m_mapLook = 1;
			m_camYaw = m_camYawGoal = m_showYaw;
			m_camPan = v3(0, 0, 0);
			m_cLayer = 0;
			if (m_showMap.nP > 0 && Map::In(m_showMap.pStartX[0], m_showMap.pStartZ[0]))
				m_cLayer = max(0, CellLayN(m_showMap.At(m_showMap.pStartX[0], m_showMap.pStartZ[0])) - 1);
			if (m_camPitch < .2f || m_camPitch > 1.4f) m_camPitch = .55f;
			return;
		}
		auto wxTx = [](int w) {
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
		};
		auto hrTx = [](int h) {
			switch (h) {
			case HR_DAWN: return TX_HR_DAWN;
			case HR_MORNING: return TX_HR_MORNING;
			case HR_DUSK: return TX_HR_DUSK;
			case HR_NIGHT: return TX_HR_NIGHT;
			case HR_DEEP: return TX_HR_DEEP;
			case HR_ECLIPSE: return TX_HR_ECLIPSE;
			case HR_DREAM: return TX_HR_DREAM;
			case HR_STAR: return TX_HR_STAR;
			case HR_MOON: return TX_HR_MOON;
			default: return TX_HR_NOON;
			}
		};
		if (int d = Sel(ID_BASE_WX, bx2, skyY, bw2, themeSelH, TT(TX_HOME_WX), TT(wxTx(skyWx)))) {
			m_homeWx = (skyWx + (d > 0 ? 1 : 9)) % 10;
			m_save.spare[6] = m_homeWx + 1;
			Persist();
			TacSfx(TS_OK_MAP);
			return;
		}
		if (int d = Sel(ID_BASE_HR, bx2, skyY + themeSelH + 6.f, bw2, themeSelH, TT(TX_HOME_HR), TT(hrTx(skyHr)))) {
			m_homeHr = (skyHr + (d > 0 ? 1 : 9)) % 10;
			m_save.spare[7] = m_homeHr + 1;
			Persist();
			TacSfx(TS_OK_MAP);
			return;
		}
	}
	if (modal) {
		m_btns.clear();
		m_click = savedClick;
		m_activateId = savedAct;
		m_r.HudRect(0, 0, (float)m_w, (float)m_h, RGBA8(0, 0, 0, 140));
		float w = min(U(420.f), (float)m_w - 16.f);
		float h = min(U(280.f), (float)m_h - 16.f);
		if (w < 64.f) w = max(32.f, (float)m_w - 8.f);
		if (h < 64.f) h = max(32.f, (float)m_h - 8.f);
		float sx = ((float)m_w - w) * .5f, sy = ((float)m_h - h) * .5f;
		Panel(sx, sy, w, h);
		m_r.HudText(TT(TX_SV_PICK), sx + w * .5f, sy + U(36), U(22), RGBA8(255, 226, 150), 1, 1);
		tipTx = -1;
		float pad = max(8.f, min(U(40.f), w * 0.1f));
		float bh2 = min(U(42.f), max(16.f, (h - min(U(72.f), h * 0.28f)) / 4.6f));
		float bx2 = sx + pad, bw2 = max(24.f, w - pad * 2.f), yy = sy + min(U(64.f), h * 0.22f);
		BOOL mid = m_midStage == m_save.stageSel;
		BOOL aut = m_autoStage == m_save.stageSel;
		mark(ID_SORTIE_START, TX_BSH_START, bx2, yy, bw2, bh2);
		if (Btn(ID_SORTIE_START, bx2, yy, bw2, bh2, TT(TX_SV_FROMSTART))) { m_sortieAsk = 0; StartBattle(m_save.stageSel); return; }
		yy += bh2 + U(8);
		mark(ID_SORTIE_MID, TX_BSH_MID, bx2, yy, bw2, bh2);
		if (Btn(ID_SORTIE_MID, bx2, yy, bw2, bh2, TT(TX_SV_FROMMID), mid)) { m_sortieAsk = 0; ResumeBattle(1); return; }
		yy += bh2 + U(8);
		mark(ID_SORTIE_AUTO, TX_BSH_AUTO, bx2, yy, bw2, bh2);
		if (Btn(ID_SORTIE_AUTO, bx2, yy, bw2, bh2, TT(TX_SV_FROMAUTO), aut)) { m_sortieAsk = 0; ResumeBattle(2); return; }
		yy += bh2 + U(8);
		if (Btn(ID_SORTIE_CANCEL, bx2, yy, bw2, bh2, TT(TX_CR_BACK))) m_sortieAsk = 0;
	}
	if (tipTx >= 0) {
		DrawHoverNote(m_r, tipAx, tipAy, tipAw, tipAh, m_ui, m_w, m_h, TT(tipTx));
	} else if (hint) {
		float hw = min(rightW, max(80.f, U(520.f)));
		float pulse = .75f + .25f * sinf(m_time * 3.f);
		m_r.HudPanel(rightX, noteTop, hw, noteH, RGBA8(20, 20, 40, 220), RGBA8(255, 210, 120, (int)(255 * pulse)));
		m_r.HudTextBox(hint, rightX + 8.f, noteTop + 3.f, hw - 16.f, noteH - 6.f, min(U(16.f), noteH * .42f), RGBA8(255, 236, 190), 1);
	}
}

// ============================================================ キャラクタ作成
int Game::CreateClassList(int* out) const
{
	static const int war[4] = { C_SOLDIER, C_FIGHTER, C_ARCHER, C_THIEF };
	static const int mag[2] = { C_MAGE, C_CLERIC };
	if (m_lineage == 0) { for (int i = 0; i < 4; i++) out[i] = war[i]; return 4; }
	for (int i = 0; i < 2; i++) out[i] = mag[i];
	return 2;
}

void Game::EnterCreate(int editIdx)
{
	m_screen = SC_CREATE;
	m_editIdx = editIdx;
	m_textFocus = 0;
	if (editIdx >= 0) {
		m_edit = m_save.roster[editIdx];
		m_lineage = ClassInfo(m_edit.cls).magic;
	} else {
		memset(&m_edit, 0, sizeof(m_edit));
		m_edit.gender = m_rng.Range(0, 1);
		m_lineage = 0;
		m_edit.cls = C_SOLDIER;
		m_edit.body = B_KNIGHT;
		m_edit.hair = m_edit.gender ? 2 : 1;
		m_edit.hairColor = m_rng.Range(0, HAIR_COLORS - 1);
		m_edit.outfit = 0;
		m_edit.hat = 0;
		m_edit.cape = 1;
		m_edit.lv = 1;
		CharSetAvatar(m_edit, 1);
		RandomName(m_edit.name, m_edit.gender, m_rng);
	}
	m_previewYaw = 0;
	m_previewPitch = .18f;
	m_previewZoom = 1.f;
	m_previewPan = v3(0, 0, 0);
	m_previewPanDrag = FALSE;
	m_previewMot = 0;
	m_previewHold = 0;
	m_previewRiseTo = -1;
	m_previewWing = TRUE;
	m_previewGround = FALSE;
	{
		int hw = WX_CLEAR, hh = HR_NOON;
		if (m_showBuilt) HomeSky(hw, hh);
		m_previewNight = (hh == HR_NIGHT || hh == HR_DEEP || hh == HR_STAR || hh == HR_MOON) ? TRUE : FALSE;
		m_previewWind = (hw == WX_STORM) ? TRUE : FALSE;
		m_previewRain = (hw == WX_RAIN || hw == WX_STORM) ? TRUE : FALSE;
	}
	ActorZeroEnvSim(m_preview);
	if (editIdx >= 0) {
		int si = 0;
		for (int i = 0; i < MAX_PARTY && si < m_showN; i++) {
			int r = m_save.party[i];
			if (r < 0 || r >= MAX_ROSTER || !m_save.roster[r].used) continue;
			if (r == editIdx && m_showAct[si].wetFrame != 0) {
				ActorCopyEnvSim(m_preview, m_showAct[si]);
				break;
			}
			si++;
		}
	}
	m_parts.clear();
	ClearRipples();
	memset(m_gust, 0, sizeof(m_gust));
	m_gustHN = 0;
	for (int i = 0; i < DEBRIS_N; i++) m_debris[i].on = 0;
	m_focusId = ID_CR_NAME;
	RefreshPreview();
}

static BOOL PreviewAlt(int style)
{
	return AttackClipFor(style, 0) != AttackClipFor(style, 1);
}

static BOOL PreviewHasWings(const CharData& c)
{
	const ClassDef& cd = ClassInfo(c.cls);
	return cd.moveType == MV_FLY || CharHasPas(c, PAS_FLY) || c.cls == C_SKYKNIGHT || c.cls == C_DRAGONLORD;
}

// 翼オフは羽根だけ消す。地面は翼も浮きも羽ばたきもやめ、足の着いた動きに戻す。
static void ApplyCreatePreview(Actor& a, BOOL showWing, BOOL ground)
{
	if (a.clip == CL_DEATH || a.clip == CL_SPAWN) {
		a.flap = 0;
		a.hover = 0;
		a.flyLean = 0;
		a.legOk = 0;
	}
	if (ground) {
		a.wings = 0;
		a.flap = 0;
		a.hover = 0;
		a.flyLean = 0;
		a.legOk = 0;
		return;
	}
	if (!showWing) a.wings = 0;
}

static void CharPreviewIn(const CharData& c, const Actor& a, int& style, int& idle, BOOL& fly)
{
	const ClassDef& cd = ClassInfo(c.cls);
	Unit u;
	memset(&u, 0, sizeof(u));
	u.monster = -1;
	u.ch = c;
	style = UnitMotionStyle(u, -1);
	idle = (style == AS_CHOP2 || cd.weaponLook == WL_AXE2 || cd.weaponLook == WL_SWORD2) ? CL_2H_IDLE : CL_IDLE;
	fly = cd.moveType == MV_FLY || a.wings > 0;
}

static void MonPreviewIn(int id, const Actor& a, int& style, BOOL& fly)
{
	const MonsterDef& md = MonsterInfo(id);
	style = md.attackStyle;
	fly = md.moveType == MV_FLY || a.wings > 0;
}

void Game::PlayShown(Actor& a, int& mot, int style, int idleClip, BOOL fly, BOOL giveWings, BOOL restart)
{
	if (mot < 0 || mot > 6) mot = 0;
	if (mot == 5 && !PreviewAlt(style)) mot = 4;
	ActorPreview(a, m_lib, m_r, mot, style, idleClip, fly, giveWings, restart);
}

// 倒れ方に近い起き方。転がりは転がり、横滑りは横、崩れは寝た姿勢から。
static int PreviewRiseKind(int fallKind)
{
	switch (fallKind) {
	case 2: return 4;
	case 3: return 2;
	case 4: return 3;
	default: return 1;
	}
}

static void PlayPreviewRise(Actor& a)
{
	a.animSpeed = 1.f;
	a.skillPose = -1;
	a.flap = 0.f;
	a.hover = 0.f;
	a.legOk = 0;
	a.flyLean = 0.f;
	int kind = PreviewRiseKind(a.fallKind);
	ActorPlay(a, CL_SPAWN, 0, 0.22f);
	a.riseKind = kind;
}

void Game::QueuePreviewRise(int mot)
{
	if (mot < 0 || mot > 5) mot = 0;
	if (mot == 5) {
		int style = 0, idle = CL_IDLE;
		BOOL fly = FALSE;
		CharPreviewIn(m_edit, m_preview, style, idle, fly);
		if (!PreviewAlt(style)) mot = 4;
	}
	m_previewRiseTo = mot;
	// 起き上がりの途中は切らない。倒れきる前なら、倒れてから起きる。
	if (m_preview.clip == CL_SPAWN && !ActorClipDone(m_preview, m_lib, m_r)) return;
	if (m_preview.clip == CL_DEATH && !ActorClipDone(m_preview, m_lib, m_r)) return;
	PlayPreviewRise(m_preview);
	ApplyCreatePreview(m_preview, m_previewWing, m_previewGround);
}

void Game::AdvancePreviewMot()
{
	if (m_previewRiseTo < 0) return;
	Actor& a = m_preview;
	if (a.clip == CL_DEATH) {
		if (!ActorClipDone(a, m_lib, m_r)) return;
		PlayPreviewRise(a);
		ApplyCreatePreview(a, m_previewWing, m_previewGround);
		return;
	}
	if (a.clip != CL_SPAWN || a.t < 0.05f || !ActorClipDone(a, m_lib, m_r)) return;
	int mot = m_previewRiseTo;
	m_previewRiseTo = -1;
	if (mot < 0 || mot > 5) mot = (m_previewHold >= 0 && m_previewHold <= 5) ? m_previewHold : 0;
	m_previewMot = mot;
	int style = 0, idle = CL_IDLE;
	BOOL fly = FALSE;
	CharPreviewIn(m_edit, a, style, idle, fly);
	if (m_previewGround) fly = FALSE;
	PlayShown(a, m_previewMot, style, idle, fly, TRUE, TRUE);
	if (a.blendDur < 0.30f) a.blendDur = 0.30f;
	if (fly && m_previewWing && !m_previewGround && a.wings > 0) {
		a.wingHop = 0.72f;
		a.wingTear = 1.f;
		a.hover = 0.f;
		a.flap = 0.f;
	} else if (fly && m_previewWing && a.hover < 0.2f) a.hover = 0.35f;
	ApplyCreatePreview(a, m_previewWing, m_previewGround);
}

int Game::DrawMotRow(int id0, float cx, float y, float avail, int mot, BOOL alt, BOOL allowFall, BOOL allowRise, BOOL riseEn, float* tipRect, int* tipMot)
{
	static const int tx[8] = { TX_CR_MOT_IDLE, TX_CR_MOT_WALK, TX_CR_MOT_RUN, TX_CR_MOT_READY, TX_CR_MOT_ATK, TX_CR_MOT_ATK2, TX_CR_MOT_FALL, TX_CR_MOT_RISE };
	int idx[8], n = 0;
	for (int i = 0; i < 5; i++) idx[n++] = i;
	if (alt) idx[n++] = 5;
	if (allowFall) idx[n++] = 6;
	if (allowRise) idx[n++] = 7;
	float gap = n >= 7 ? U(4) : U(6);
	float bh = U(32);
	if (avail < U(220)) avail = U(220);
	float bw = (avail - gap * (float)(n - 1)) / (float)n;
	if (bw > U(108)) bw = U(108);
	if (bw < U(36)) bw = U(36);
	float span = bw * (float)n + gap * (float)(n - 1);
	if (span > avail && n > 1) {
		gap = U(3);
		bw = (avail - gap * (float)(n - 1)) / (float)n;
		if (bw < U(28)) bw = U(28);
		span = bw * (float)n + gap * (float)(n - 1);
	}
	float x = cx - span * .5f;
	float px = bw < U(64) ? U(11) : (bw < U(80) ? U(12) : U(14));
	int hit = -1;
	if (tipMot) *tipMot = -1;
	for (int k = 0; k < n; k++) {
		int m = idx[k];
		BOOL en = (m == 7) ? riseEn : TRUE;
		if (Btn(id0 + k, x, y, bw, bh, TT(tx[m]), en, en && mot == m, px)) hit = m;
		if (tipRect && (m == 6 || m == 7)) {
			BOOL on = (m_mouseSeen && !m_navMode && Hit(x, y, bw, bh)) || (m_navMode && m_focusId == id0 + k);
			if (on) {
				tipRect[0] = x; tipRect[1] = y; tipRect[2] = bw; tipRect[3] = bh;
				if (tipMot) *tipMot = m;
			}
		}
		x += bw + gap;
	}
	return hit;
}

void Game::RefreshPreview()
{
	SyncPinnedMeshes();
	int fall = m_preview.fallKind;
	Actor envBackup = {};
	ActorCopyEnvSim(envBackup, m_preview);
	CharData c = m_edit;
	ActorFromChar(m_preview, m_lib, m_r, c);
	ActorCopyEnvSim(m_preview, envBackup);
	int style = 0, idle = CL_IDLE;
	BOOL fly = FALSE;
	CharPreviewIn(c, m_preview, style, idle, fly);
	if (m_previewGround) fly = FALSE;
	if (m_previewMot == 7 || m_previewRiseTo >= 0) {
		m_preview.fallKind = fall;
		if (m_previewRiseTo < 0 || m_previewRiseTo > 5) m_previewRiseTo = (m_previewHold >= 0 && m_previewHold <= 5) ? m_previewHold : 0;
		PlayPreviewRise(m_preview);
	} else {
		PlayShown(m_preview, m_previewMot, style, idle, fly, TRUE, FALSE);
	}
	ApplyCreatePreview(m_preview, m_previewWing, m_previewGround);
}

void Game::DrawCreate3D()
{
	int st = Clampi(m_save.stageSel, 1, TAC_STAGE_ABS);
	if (!m_showBuilt || m_showStage != st) BuildShowcase();
	m_r.SetPreviewPost(TRUE);
	m_r.SetTheme(m_showMap.theme);
	m_r.SetStageId(m_showStage);
	m_r.SetSceneShift(MIdent());
	m_r.SetFloodPlane(0.f, 0, 0.f);
	m_r.SetFieldGrade(0.f, 0.f, 0.f, 0.f);
	V3 pos = PickScenicStageSpot(m_showMap);
	Actor& a = m_preview;
	float ht = a.htScale > 0.05f ? a.htScale : 1.f;
	float h = a.height / ht + a.hover;
	ClampPreviewPan(m_previewPan, h);
	V3 look = pos + v3(0, h * .52f, 0) + m_previewPan;
	float dist = h * 2.9f * m_previewZoom;
	float yaw = PI;
	float pitch = Clampf(m_previewPitch, -1.05f, 1.15f);
	V3 dir = v3(sinf(yaw) * cosf(pitch), sinf(pitch), cosf(yaw) * cosf(pitch));
	V3 eye = look + dir * dist;
	V3 right = Cross(v3(0, 1, 0), dir * -1.f);
	if (Len(right) < 0.01f) right = v3(1, 0, 0);
	else right = Norm(right);
	V3 up = Norm(Cross(dir * -1.f, right));
	float asp = (float)m_w / (float)max(1, m_h);
	float tanH = tanf(0.55f * 0.5f);
	float paneL = min(U(440), (float)m_w * 0.45f);
	float ndcX = (((paneL + (float)m_w) * 0.5f) / (float)max(1, m_w)) * 2.f - 1.f;
	float botPx = PreviewHasWings(m_edit) ? U(152) : U(112);
	float ndcY = (botPx / (float)max(1, m_h)) * 0.42f;
	V3 shift = right * (-ndcX * dist * tanH * asp) - up * (ndcY * dist * tanH);
	V3 camEye = eye + shift;
	V3 camLook = look + shift;
	float eyeGndY = pos.y;
	int ex = (int)floorf(camEye.x), ez = (int)floorf(camEye.z);
	if (Map::In(ex, ez)) eyeGndY = max(eyeGndY, m_showMap.TopY(ex, ez));
	float minEyeY = max(pos.y + 0.18f, eyeGndY + 0.24f);
	if (camEye.y < minEyeY) camEye.y = minEyeY;
	m_eye = camEye;
	m_camTarget = pos;
	M4 view = MLookAtLH(camEye, camLook, v3(0, 1, 0));
	M4 proj = MPerspLH(.55f, asp, .05f, 820.f);
	m_r.SetCamera(view, proj, camEye, m_time);
	V3 camFwd = Norm(camLook - camEye);
	m_r.SetCamFwd(camFwd.x, camFwd.y, camFwd.z);
	m_r.SetCamNear(max(0.25f, dist * 0.34f), max(0.65f, dist * 0.56f), 0.f);
	m_r.SetCoverGhost(pos.x, pos.y, pos.z, pos.x, pos.y, pos.z, 1, 5.2f, pos.y, 1, pos.y - 0.55f, pos.y + 0.28f);
	m_r.SetFadeAbove(-1);
	m_r.SetSight(NULL, 0, 0.f);
	m_r.SetStageWind(m_previewWind ? TRUE : FALSE);
	Env e;
	ThemeEnv(m_showMap.theme, e);
	int pvWx = WX_CLEAR, pvHr = HR_NOON;
	HomeSky(pvWx, pvHr);
	if (!m_previewRain && (pvWx == WX_RAIN || pvWx == WX_STORM)) pvWx = WX_CLEAR;
	if (m_previewRain) pvWx = (m_previewWind || pvWx == WX_STORM) ? WX_STORM : WX_RAIN;
	if (m_previewNight) pvHr = HR_NIGHT;
	else if (pvHr == HR_NIGHT || pvHr == HR_DEEP || pvHr == HR_STAR || pvHr == HR_MOON) pvHr = HR_MORNING;
	m_r.SetFog(max(36.f, dist * 6.0f), max(185.f, dist * 26.f), .10f, e.fog);
	auto mixCol = [](DWORD aC, DWORD bC, float k) -> DWORD {
		int ar = aC & 255, ag = (aC >> 8) & 255, ab = (aC >> 16) & 255;
		int br = bC & 255, bg = (bC >> 8) & 255, bb = (bC >> 16) & 255;
		return RGBA8((int)(ar + (br - ar) * k), (int)(ag + (bg - ag) * k), (int)(ab + (bb - ab) * k));
	};
	if (m_previewNight) {
		m_r.SetAmbient(mixCol(e.ambSky, RGBA8(116, 140, 192), 0.50f), mixCol(e.ambGnd, RGBA8(56, 64, 96), 0.50f), max(e.amb * 0.90f, .44f), .36f);
		m_r.SetLight(Norm(Lerp(GameHourLightDir(e.light, HR_NIGHT), Norm(v3(.28f, .70f, -.54f)), 0.72f)), pos, 9.5f);
	} else {
		m_r.SetAmbient(mixCol(e.ambSky, RGBA8(226, 218, 208), 0.48f), mixCol(e.ambGnd, RGBA8(168, 142, 118), 0.48f), max(e.amb, .62f), .48f);
		m_r.SetLight(Norm(Lerp(GameHourLightDir(e.light, pvHr), Norm(v3(.36f, .76f, -.56f)), 0.72f)), pos, 9.5f);
	}
	static float s_pvRipT = 0.f;
	if (m_time - s_pvRipT > 0.68f) {
		s_pvRipT = m_time;
		int px = (int)floorf(pos.x), pz = (int)floorf(pos.z);
		if (Map::In(px, pz) && m_showMap.At(px, pz).t == T_WATER && a.hover <= 0.08f) {
			int s = m_ripHead % TAC_RIPN;
			m_rip[s][0] = pos.x; m_rip[s][1] = m_time; m_rip[s][2] = pos.z; m_rip[s][3] = 0.36f;
			m_ripHead++;
		}
	}
	m_r.SetShadowEnabled(TRUE);
	ActorPose(a, m_lib, m_r);
	M4 aw = ActorWorld(a, pos + v3(0, a.hover, 0), PI + m_previewYaw);
	DrawParams dp;
	dp.outline = .01f;
	dp.rim = .50f;
	m_r.BeginShadowPass();
	m_r.DrawTerrain();
	m_r.BeginInstBatch();
	ActorDraw(m_r, m_lib, a, aw, dp, m_time);
	m_r.EndInstBatch();
	if (m_r.BeginReflectPass(pos.y, camLook)) {
		m_r.DrawTerrain();
		m_r.DrawSky(e.skyTop, e.skyBot, 0, 0);
		m_r.DrawWater();
		m_r.BeginInstBatch();
		DrawParams rd = dp;
		rd.rim = .38f;
		ActorDraw(m_r, m_lib, a, aw, rd, m_time);
		m_r.EndInstBatch();
		m_r.EndReflectPass();
	}
	m_r.BeginMainPass();
	m_r.DrawTerrain();
	m_r.DrawSky(e.skyTop, e.skyBot, 0, 0);
	m_r.SetLiquidRipples(&m_rip[0][0], TAC_RIPN);
	m_r.DrawWater();
	m_r.BeginInstBatch();
	ActorDraw(m_r, m_lib, a, aw, dp, m_time);
	m_r.EndInstBatch();
	if (m_previewWind || m_previewRain) DrawDebris();
	{
		// ポートレート羽根およびカメラ〜キャラ正面視線上の遮蔽粒子を除外し、キャラ自身と背景世界の視認性を両立する
		static Particle pvParts[3600];
		int np = 0;
		V3 charCenter = pos + v3(0.f, h * 0.52f, 0.f);
		V3 toChar = charCenter - camEye;
		float charDist = Len(toChar);
		V3 rayDir = charDist > 0.1f ? toChar * (1.f / charDist) : v3(0, 0, 1);
		const float clearR2 = 0.56f * 0.56f;
		const BOOL allowWingParts = (a.wings > 0 && m_previewWing && !m_previewGround);
		for (size_t i = 0; i < m_parts.size() && np < 3600; i++) {
			const Particle& q = m_parts[i];
			if (q.life <= 0.f || q.p.y < -20.f) continue;
			if (q.wxHit == 9 && !allowWingParts) continue;
			if (!m_previewRain && q.wxHit >= 8) {
				V3 rel = q.p - camEye;
				float along = rel.x * rayDir.x + rel.y * rayDir.y + rel.z * rayDir.z;
				if (along > 0.f && along < charDist - 0.12f) {
					V3 perp = rel - rayDir * along;
					if (perp.x * perp.x + perp.y * perp.y + perp.z * perp.z < clearR2) continue;
				}
			}
			pvParts[np++] = q;
		}
		if (np > 0) m_r.DrawParticles(pvParts, np);
	}
	if (m_previewWind || m_previewRain) DrawGust();
	if (pvWx != WX_CLEAR || m_wetGlobal > 0.08f || m_preview.wetHem > 0.04f || m_preview.climHeat > 0.28f) m_r.DrawWxGpu();
	m_r.SetStageWind(TRUE);
}

#include "tactics_src/ava_more_nm.inc"
static const wchar_t* AvaMoreName(int female, int ix)
{
	int n = female ? kAvaFMoreN : kAvaMMoreN;
	if (ix < 0 || ix >= n) return L"?";
	int lang = savedata.lang;
	if (lang < 0 || lang > 13) lang = 1;
	return female ? kAvaFMore[ix][lang] : kAvaMMore[ix][lang];
}
void Game::DrawCreateUi()
{
	float pw = U(420), x = U(20), y = U(20), ph = (float)m_h - U(40);
	Panel(x, y, pw, ph);
	float footH = min(U(42.f), max(U(30.f), ph * 0.062f));
	float fy = y + ph - footH - U(10);
	float yy = y + U(50);
	m_r.HudText(TT(m_editIdx >= 0 ? TX_CR_EDIT : TX_CR_TITLE), x + pw * .5f, y + U(26), U(22), RGBA8(255, 226, 150), 1, 1);
	int nRows = 8; // 名前, 性別, 種族, 系統, クラス, 体型・装い/魔物, 服の色, 身長
	{
		const int preKind = CharKindOf(m_edit);
		const BOOL preHum = preKind == CHAR_KIND_HUM;
		const BOOL preSkel = preKind == CHAR_KIND_SKEL;
		const BOOL preMesh = preKind == CHAR_KIND_MESH;
		if (preHum) nRows += 1 + (CharModel(m_edit) < MODEL_ETH_N ? 3 : 0);
		if (!preSkel && !preMesh) nRows += 3; // 髪型, 髪色, 胸/胸板
		if (!preMesh) nRows += 3; // 体型, 帽子・兜, マント
	}
	float nameExtra = U(3);
	float availRowsH = max(U(180.f), fy - U(8) - yy - nameExtra);
	float rowPitch = min(U(33.f), availRowsH / (float)max(1, nRows));
	float gap = Clampf(rowPitch * 0.09f, 1.5f, U(3.f));
	float rh = max(14.f, rowPitch - gap);
	float kRow = Clampf(rh / max(1.f, U(30.f)), 0.60f, 1.f);
	float bx = x + U(18), bw = pw - U(36);
	int tipTx = -1;
	float tipAx = 0, tipAy = 0, tipAw = 0, tipAh = 0;
	auto note = [&](int id, int tx) {
		BOOL on = (m_mouseSeen && !m_navMode && Hit(bx, yy, bw, rh)) || (m_navMode && m_focusId == id);
		if (on) { tipTx = tx; tipAy = yy; tipAx = bx; tipAw = bw; tipAh = rh; }
	};
	// 名前
	{
		float nw = bw - U(110);
		BOOL foc = m_textFocus == 1;
		UiBtn b = { ID_CR_NAME, bx, yy, nw, rh, 1, 0 };
		m_btns.push_back(b);
		if (ClickIn(bx, yy, nw, rh) || m_activateId == ID_CR_NAME) {
			if (m_textFocus != 1) {
				m_textFocus = 1;
				m_textCaret = TacWLen(m_edit.name);
				m_imeComp[0] = 0;
			}
			m_activateId = -1;
		}
		BOOL nf = m_navMode && m_focusId == ID_CR_NAME;
		TacMarkBox(m_textBox, bx + U(70), yy, nw - U(70), rh);
		m_textPx = U(17) * kRow;
		m_r.HudRect(bx, yy, nw, rh, foc ? RGBA8(40, 46, 80, 240) : RGBA8(20, 24, 44, 230));
		m_r.HudFrame(bx, yy, nw, rh, U(1.5f), foc || nf ? RGBA8(255, 230, 150) : RGBA8(120, 104, 74));
		m_r.HudText(TT(TX_CR_NAME), bx + U(8), yy + rh * .5f, U(13) * kRow, RGBA8(200, 190, 160), 0, 0);
		wchar_t nm[NAME_LEN + 48];
		if (foc) TacCaretStr(nm, NAME_LEN + 48, m_edit.name, m_textCaret, m_imeComp, fmodf(m_time, 1.f) < .5f);
		else wcsncpy_s(nm, m_edit.name, _TRUNCATE);
		m_r.HudText(nm[0] ? nm : TT(TX_CR_NAMEHINT), bx + U(70), yy + rh * .5f, FitTextPx(nm[0] ? nm : TT(TX_CR_NAMEHINT), nw - U(76), U(17) * kRow, 1), nm[0] ? RGBA8(255, 255, 255) : RGBA8(140, 140, 150), 0, 1);
		if (Btn(ID_CR_RANDOM, bx + nw + U(8), yy, U(102), rh, TT(TX_CR_RANDOM), TRUE, FALSE, U(14) * kRow)) RandomName(m_edit.name, m_edit.gender, m_rng);
		BOOL onRand = (m_mouseSeen && !m_navMode && Hit(bx + nw + U(8), yy, U(102), rh)) || (m_navMode && m_focusId == ID_CR_RANDOM);
		if (onRand) { tipTx = TX_CRH_RANDOM; tipAx = bx + nw + U(8); tipAy = yy; tipAw = U(102); tipAh = rh; }
	}
	yy += rh + gap + nameExtra;
	BOOL changed = FALSE;
	if (int d = Sel(ID_CR_GENDER, bx, yy, bw, rh, TT(TX_CR_GENDER), TT(m_edit.gender ? TX_CR_FEMALE : TX_CR_MALE))) { (void)d; m_edit.gender = !m_edit.gender; CharSetAvatar(m_edit, 1); changed = TRUE; }
	note(ID_CR_GENDER, TX_CRH_GENDER);
	yy += rh + gap;
	{
		int kinds[CHAR_KIND_N];
		int nk = 0;
		kinds[nk++] = CHAR_KIND_HUM;
		kinds[nk++] = CHAR_KIND_KIT;
		for (int i = 0; i < 4; i++) if (m_lib.skelModel[i] >= 0) { kinds[nk++] = CHAR_KIND_SKEL; break; }
		if (m_r.m_monN > 0 && TacPlayMeshN() > 0) kinds[nk++] = CHAR_KIND_MESH;
		int cur = CharKindOf(m_edit);
		int ci = 0;
		for (int i = 0; i < nk; i++) if (kinds[i] == cur) ci = i;
		static const int kindTx[CHAR_KIND_N] = { TX_KIND_HUM, TX_KIND_KIT, TX_KIND_SKEL, TX_KIND_MESH };
		if (int d = Sel(ID_CR_KIND, bx, yy, bw, rh, TT(TX_CR_KIND), TT(kindTx[kinds[ci]]))) {
			ci = (ci + d + nk) % nk;
			CharSetKind(m_edit, kinds[ci]);
			if (kinds[ci] == CHAR_KIND_HUM) CharSetAvatar(m_edit, CharAvatar(m_edit));
			if (kinds[ci] == CHAR_KIND_SKEL && CharBody(m_edit) > 3) CharSetBody(m_edit, 3);
			if (kinds[ci] == CHAR_KIND_MESH && TacPlayMeshFind(CharMesh(m_edit)) < 0)
				CharSetMesh(m_edit, TacPlayMeshPack(0));
			changed = TRUE;
		}
		note(ID_CR_KIND, TX_CRH_KIND);
		yy += rh + gap;
	}
	const int kind = CharKindOf(m_edit);
	const BOOL isHum = kind == CHAR_KIND_HUM;
	const BOOL isSkel = kind == CHAR_KIND_SKEL;
	const BOOL isMesh = kind == CHAR_KIND_MESH;
	if (isHum) {
		int mx = CharModel(m_edit);
		const wchar_t* mdlLab = TT(TX_MDL_0 + mx);
		if (mx >= MODEL_ETH_N) {
			if (m_edit.gender) mdlLab = TT(mx == MODEL_ETH_N ? TX_MDL_WITCH : TX_MDL_MEDIEVAL);
			else mdlLab = TT(mx == MODEL_ETH_N ? TX_MDL_KING : TX_MDL_ADV);
		}
		if (int d = Sel(ID_CR_MODEL, bx, yy, bw, rh, TT(TX_CR_MODEL), mdlLab)) {
			CharSetModel(m_edit, (mx + d + MODEL_N) % MODEL_N); changed = TRUE;
		}
		note(ID_CR_MODEL, TX_CRH_MODEL);
		yy += rh + gap;
	}
	BOOL isNew = m_editIdx < 0;
	BOOL classLock = !isNew && m_edit.lv >= 2;
	if (Sel(ID_CR_LINEAGE, bx, yy, bw, rh, TT(TX_CR_LINEAGE), TT(m_lineage ? TX_CR_MAGIC : TX_CR_WARRIOR), classLock ? 0 : 1)) {
		m_lineage = !m_lineage;
		int lst[4];
		CreateClassList(lst);
		m_edit.cls = lst[0];
		CharSetBody(m_edit, m_lineage ? B_MAGE : B_KNIGHT);
		changed = TRUE;
	}
	note(ID_CR_LINEAGE, classLock ? TX_CRH_LOCK : TX_CRH_LINEAGE);
	yy += rh + gap;
	{
		int lst[4];
		int n = CreateClassList(lst);
		int ci = 0;
		for (int i = 0; i < n; i++) if (lst[i] == m_edit.cls) ci = i;
		if (!classLock && ci == 0 && lst[0] != m_edit.cls) {
			for (int i = 0; i < n; i++) if (lst[i] == m_edit.cls) ci = i;
		}
		if (int d = Sel(ID_CR_CLASS, bx, yy, bw, rh, TT(TX_CR_CLASS), ClassName(m_edit.cls), classLock ? 0 : 1)) {
			ci = (ci + d + n) % n;
			m_edit.cls = lst[ci];
			static const int bodyFor[6] = { B_KNIGHT, B_BARBARIAN, B_ROGUE, B_ROGUE_HOOD, B_MAGE, B_MAGE };
			if (m_edit.cls < 6) {
				int b = bodyFor[m_edit.cls];
				if (isSkel && b > 3) b = 2;
				CharSetBody(m_edit, b);
			}
			changed = TRUE;
		}
		note(ID_CR_CLASS, classLock ? TX_CRH_LOCK : TX_CRH_CLASS);
		yy += rh + gap;
	}
	static const int bodyTx[B_COUNT] = { TX_BODY_KNIGHT, TX_BODY_BARBARIAN, TX_BODY_MAGE, TX_BODY_ROGUE, TX_BODY_HOODED };
	static const int skelTx[4] = { TX_BODY_SKEL0, TX_BODY_SKEL1, TX_BODY_SKEL2, TX_BODY_SKEL3 };
	if (isMesh) {
		int n = TacPlayMeshN();
		if (n < 1) n = 1;
		int ix = TacPlayMeshFind(CharMesh(m_edit));
		if (ix < 0) ix = 0;
		int pack = TacPlayMeshPack(ix);
		wchar_t lab[72];
		swprintf_s(lab, L"%d/%d  %s", ix + 1, n, TacPlayMeshLabel(pack));
		if (int d = Sel(ID_CR_MESH, bx, yy, bw, rh, TT(TX_CR_MESH), lab)) {
			ix = (ix + d + n) % n;
			CharSetMesh(m_edit, TacPlayMeshPack(ix));
			changed = TRUE;
		}
		note(ID_CR_MESH, TX_CRH_MESH);
		yy += rh + gap;
	} else if (isSkel) {
		int n = 4;
		int b = Clampi(CharBody(m_edit), 0, 3);
		if (int d = Sel(ID_CR_BODY, bx, yy, bw, rh, TT(TX_CR_BODY), TT(skelTx[b]))) { CharSetBody(m_edit, (b + d + n) % n); changed = TRUE; }
		note(ID_CR_BODY, TX_CRH_BODY);
		yy += rh + gap;
	} else {
		if (int d = Sel(ID_CR_BODY, bx, yy, bw, rh, TT(TX_CR_BODY), TT(bodyTx[CharBody(m_edit)]))) {
			CharSetBody(m_edit, (CharBody(m_edit) + d + B_COUNT) % B_COUNT); changed = TRUE;
		}
		note(ID_CR_BODY, TX_CRH_BODY);
		yy += rh + gap;
	}
	if (isHum && CharModel(m_edit) < MODEL_ETH_N) {
		int nf = Clampi(m_r.FaceCount(m_edit.gender ? 1 : 0), 1, 6);
		int fc = CharFace(m_edit) % nf;
		if (int d = Sel(ID_CR_FACE, bx, yy, bw, rh, TT(TX_CR_FACE), TT((m_edit.gender ? TX_FACE_F0 : TX_FACE_M0) + fc))) {
			CharSetFace(m_edit, (fc + d + nf) % nf); changed = TRUE;
		}
		note(ID_CR_FACE, TX_CRH_FACE);
		yy += rh + gap;
		{
			const int g = m_edit.gender ? 1 : 0;
			const int nMax = 63;
			const int named = g ? TX_AVA_F31 - TX_AVA_F0 + 1 : TX_AVA_M18 - TX_AVA_M0 + 1;
			int n = Clampi(m_r.AvatarCount(g), 1, nMax);
			int av = CharAvatar(m_edit);
			if (av < 1) av = 1;
			if (av > n) av = 1;
			const wchar_t* face = TT((g ? TX_AVA_F0 : TX_AVA_M0));
			if (av - 1 < named) face = TT((g ? TX_AVA_F0 : TX_AVA_M0) + av - 1);
			else face = AvaMoreName(g, av - 1 - named);
			if (int d = Sel(ID_CR_AVATAR, bx, yy, bw, rh, TT(TX_CR_AVATAR), face)) {
				int next = av + d;
				if (next < 1) next = n;
				else if (next > n) next = 1;
				CharSetAvatar(m_edit, next); changed = TRUE;
			}
			note(ID_CR_AVATAR, TX_CRH_AVATAR);
		}
		yy += rh + gap;
		{
			int col = CharAvaCol(m_edit);
			if (int d = Sel(ID_CR_AVACOL, bx, yy, bw, rh, TT(TX_CR_AVACOL), TT(TX_AVC_0 + col))) {
				CharSetAvaCol(m_edit, (col + d + 8) % 8); changed = TRUE;
			}
			note(ID_CR_AVACOL, TX_CRH_AVACOL);
			DWORD tc = AvaClothTint(col);
			float swH = max(8.f, rh - U(14));
			if (tc) m_r.HudRect(bx + bw * .4f - U(20), yy + (rh - swH) * .5f, U(14), swH, tc | 0xFF000000);
		}
		yy += rh + gap;
	}
	if (!isSkel && !isMesh) {
		static const int kHairTx[HAIR_STYLES] = {
			TX_HAIR_DEFAULT, TX_HAIR_SHORT, TX_HAIR_LONG, TX_HAIR_PONY, TX_HAIR_TWIN, TX_HAIR_BOB,
			TX_HAIR_STRAIGHT, TX_HAIR_WAIST, TX_HAIR_AFRO, TX_HAIR_UPDO, TX_HAIR_BUN, TX_HAIR_FEATHER
		};
		if (int d = Sel(ID_CR_HAIR, bx, yy, bw, rh, TT(TX_CR_HAIR), TT(kHairTx[Clampi(m_edit.hair, 0, HAIR_STYLES - 1)]))) {
			m_edit.hair = (m_edit.hair + d + HAIR_STYLES) % HAIR_STYLES; changed = TRUE;
		}
		note(ID_CR_HAIR, TX_CRH_HAIR);
		yy += rh + gap;
		{
			wchar_t v[16];
			swprintf_s(v, L"%d", m_edit.hairColor + 1);
			if (int d = Sel(ID_CR_HAIRCOL, bx, yy, bw, rh, TT(TX_CR_HAIRCOLOR), v)) { m_edit.hairColor = (m_edit.hairColor + d + HAIR_COLORS) % HAIR_COLORS; changed = TRUE; }
			note(ID_CR_HAIRCOL, TX_CRH_HAIRCOL);
			DWORD hc = HairColor(m_edit.hairColor);
			float swH = max(8.f, rh - U(14));
			m_r.HudRect(bx + bw * .4f - U(20), yy + (rh - swH) * .5f, U(14), swH, hc | 0xFF000000);
		}
		yy += rh + gap;
	}
	{
		wchar_t v[16];
		swprintf_s(v, L"%d", CharOutfit(m_edit) + 1);
		if (int d = Sel(ID_CR_OUTFIT, bx, yy, bw, rh, TT(TX_CR_OUTFIT), v)) {
			CharSetOutfit(m_edit, (CharOutfit(m_edit) + d + OUTFIT_COLORS) % OUTFIT_COLORS); changed = TRUE;
		}
		note(ID_CR_OUTFIT, TX_CRH_OUTFIT);
	}
	yy += rh + gap;
	if (int d = Sel(ID_CR_HEIGHT, bx, yy, bw, rh, TT(TX_CR_HEIGHT), TT(TX_HT_0 + CharHt(m_edit)))) {
		CharSetHt(m_edit, (CharHt(m_edit) + d + HT_N) % HT_N); changed = TRUE;
	}
	note(ID_CR_HEIGHT, TX_CRH_HEIGHT);
	yy += rh + gap;
	if (!isMesh) {
		if (int d = Sel(ID_CR_FIG, bx, yy, bw, rh, TT(TX_CR_FIG), TT(TX_FIG_0 + CharFig(m_edit)))) {
			CharSetFig(m_edit, (CharFig(m_edit) + d + FIG_N) % FIG_N); changed = TRUE;
		}
		note(ID_CR_FIG, TX_CRH_FIG);
		yy += rh + gap;
	}
	// 女性は胸の大きさ、男性は胸板の厚み。保存は同じ欄。骸骨と魔物は胸の型が無い。
	if (!isSkel && !isMesh) {
		const BOOL fem = m_edit.gender != 0;
		if (int d = Sel(ID_CR_BUST, bx, yy, bw, rh, TT(fem ? TX_CR_BUST : TX_CR_PEC), TT((fem ? TX_BUST_0 : TX_PEC_0) + CharBust(m_edit)))) {
			CharSetBust(m_edit, (CharBust(m_edit) + d + BUST_N) % BUST_N); changed = TRUE;
		}
		note(ID_CR_BUST, fem ? TX_CRH_BUST : TX_CRH_PEC);
		yy += rh + gap;
	}
	if (!isMesh) {
		if (Sel(ID_CR_HAT, bx, yy, bw, rh, TT(TX_CR_HAT), TT(m_edit.hat ? TX_CR_ON : TX_CR_OFF))) { m_edit.hat = !m_edit.hat; changed = TRUE; }
		note(ID_CR_HAT, TX_CRH_HAT);
		yy += rh + gap;
		if (Sel(ID_CR_CAPE, bx, yy, bw, rh, TT(TX_CR_CAPE), TT(m_edit.cape ? TX_CR_ON : TX_CR_OFF))) { m_edit.cape = !m_edit.cape; changed = TRUE; }
		note(ID_CR_CAPE, TX_CRH_CAPE);
		yy += rh + gap + U(6);
	} else {
		yy += U(6);
	}
	if (changed) RefreshPreview();
	{
		float ix, iy, iw, ih;
		CreateInfoRect(m_ui, m_w, ix, iy, iw, ih);
		Panel(ix, iy, iw, ih);
		const ClassDef& cd = ClassInfo(m_edit.cls);
		CharData shown = m_edit;
		if (isNew) { shown.lv = 1; CharRecalcInit(shown); }
		int lv = max(1, shown.lv);
		m_r.HudText(ClassName(m_edit.cls), ix + U(10), iy + U(16), U(15), RGBA8(255, 226, 150), 0, 1);
		wchar_t lvb[24];
		swprintf_s(lvb, L"%s %d", TT(TX_MISC_LV), lv);
		m_r.HudText(lvb, ix + iw - U(10), iy + U(16), U(13), RGBA8(220, 220, 230), 2, 1);
		wchar_t meta[96];
		if (cd.moveType == MV_FLY)
			swprintf_s(meta, L"%s  %s  %s %d-%d", TT(cd.magic ? TX_CR_MAGIC : TX_CR_WARRIOR), TT(TX_MISC_FLY), TT(TX_MISC_RANGE), cd.rMin, cd.rMax);
		else
			swprintf_s(meta, L"%s  %s %d-%d", TT(cd.magic ? TX_CR_MAGIC : TX_CR_WARRIOR), TT(TX_MISC_RANGE), cd.rMin, cd.rMax);
		m_r.HudText(meta, ix + U(10), iy + U(34), U(12), RGBA8(200, 206, 220), 0, 0);
		m_r.HudTextBox(ClassBlurb(m_edit.cls), ix + U(10), iy + U(46), iw - U(20), U(40), U(12), RGBA8(226, 226, 232));
		static const int kL[4] = { S_HP, S_STR, S_DEF, S_AGI };
		static const int kR[4] = { S_MP, S_MAG, S_RES, S_MOV };
		float sy = iy + U(92);
		float colW = (iw - U(16)) * .5f;
		for (int i = 0; i < 4; i++) {
			int pair[2] = { kL[i], kR[i] };
			for (int col = 0; col < 2; col++) {
				int s = pair[col];
				float sx = ix + U(8) + colW * col;
				BOOL hov = m_mouseSeen && Hit(sx, sy, colW - U(4), U(18));
				if (hov) {
					m_statTip = s;
					m_r.HudRect(sx, sy, colW - U(4), U(18), RGBA8(255, 220, 140, 36));
				}
				const wchar_t* lab = TT(StatNameTx(s));
				wchar_t num[24];
				swprintf_s(num, L"%s", TacNum(shown.stat[s]));
				float labPx = FitTextPx(lab, colW * .46f, U(12), 1);
				float numPx = FitTextPx(num, colW * .48f, U(13), 1);
				m_r.HudText(lab, sx + U(2), sy + U(9), labPx, hov ? RGBA8(255, 236, 180) : RGBA8(200, 190, 160), 0, 1);
				m_r.HudText(num, sx + colW - U(8), sy + U(9), numPx, RGBA8(250, 250, 250), 2, 1);
			}
			sy += U(20);
		}
	}
	BOOL nameOk = m_edit.name[0] != 0;
	if (Btn(ID_CR_OK, bx, fy, bw * .58f, footH, TT(isNew ? TX_CR_CREATE : TX_CR_SAVE), nameOk, FALSE, U(19) * (footH / U(42.f)), RGBA8(60, 130, 70, 240))) {
		int savedSlot = m_editIdx;
		if (isNew) {
			int slot = -1;
			for (int i = 0; i < RosterCap(); i++) if (!m_save.roster[i].used) { slot = i; break; }
			if (slot >= 0) {
				CharData c = m_edit;
				c.used = 1;
				c.lv = 1; c.exp = 0;
				c.uid = m_save.uidNext++;
				CharRecalcInit(c);
				m_save.roster[slot] = c;
				if (PartyCount() < PartyCap()) {
					int pcap = PartyCap();
					for (int i = 0; i < pcap; i++) if (m_save.party[i] < 0) { m_save.party[i] = slot; break; }
				}
				Persist();
				m_partySel = slot;
				savedSlot = slot;
			}
		} else {
			CharData& c = m_save.roster[m_editIdx];
			wcsncpy_s(c.name, m_edit.name, _TRUNCATE);
			c.gender = m_edit.gender; c.body = m_edit.body; c.hair = m_edit.hair; c.hairColor = m_edit.hairColor;
			c.outfit = m_edit.outfit; c.hat = m_edit.hat; c.cape = m_edit.cape;
			if (c.lv < 2 && c.cls != m_edit.cls) {
				c.cls = m_edit.cls;
				c.skills = 0;
				c.jobPath[0] = c.cls;
				c.jobDone = 1;
				CharRecalcProgress(c);
				CharGrantReached(c);
			}
			Persist();
		}
		InvalidatePortraits();
		BuildShowcase();
		if (savedSlot >= 0 && m_preview.wetFrame != 0) {
			int si = 0;
			for (int i = 0; i < MAX_PARTY && si < m_showN; i++) {
				int r = m_save.party[i];
				if (r < 0 || r >= MAX_ROSTER || !m_save.roster[r].used) continue;
				if (r == savedSlot) {
					ActorCopyEnvSim(m_showAct[si], m_preview);
					break;
				}
				si++;
			}
		}
		AddBanner(m_edit.name, ClassName(m_edit.cls), RGBA8(255, 226, 150), 2, 2.f, MSG_DEPTH);
		EnterParty();
		return;
	}
	if (Btn(ID_CR_BACK, bx + bw * .62f, fy, bw * .38f, footH, TT(TX_CR_BACK), TRUE, FALSE, U(17) * (footH / U(42.f)))) {
		if (m_createFromParty) { m_createFromParty = 0; EnterParty(); return; }
		EnterBase();
		return;
	}
	{
		int style = 0, idle = CL_IDLE;
		BOOL fly = FALSE;
		CharPreviewIn(m_edit, m_preview, style, idle, fly);
		float paneL = U(440);
		float paneW = (float)m_w - paneL;
		float cx = paneL + paneW * .5f;
		float motTip[4] = {};
		int motTipKind = -1;
		BOOL down = m_preview.clip == CL_DEATH || m_preview.clip == CL_SPAWN || m_previewRiseTo >= 0;
		int hit = DrawMotRow(ID_CR_MOT0, cx, m_h - U(68), paneW - U(24), m_previewMot, PreviewAlt(style), TRUE, TRUE, down, motTip, &motTipKind);
		if (motTip[2] > 0.f) {
			tipTx = motTipKind == 7 ? TX_CRH_RISE : TX_CRH_FALL;
			tipAx = motTip[0]; tipAy = motTip[1]; tipAw = motTip[2]; tipAh = motTip[3];
		}
		if (m_previewGround) fly = FALSE;
		if (hit >= 0) {
			if (hit == 7) {
				int back = m_previewHold;
				if (back < 0 || back > 5) back = 0;
				m_previewMot = 7;
				if (!(m_preview.clip == CL_SPAWN && m_previewRiseTo == back && !ActorClipDone(m_preview, m_lib, m_r)))
					QueuePreviewRise(back);
			} else if (hit == 6) {
				if (m_preview.clip != CL_DEATH && m_preview.clip != CL_SPAWN && m_previewMot >= 0 && m_previewMot <= 5)
					m_previewHold = m_previewMot;
				m_previewRiseTo = -1;
				m_previewMot = 6;
				PlayShown(m_preview, m_previewMot, style, idle, fly, TRUE, TRUE);
				ApplyCreatePreview(m_preview, m_previewWing, m_previewGround);
			} else if (down) {
				m_previewMot = hit;
				if (!(m_preview.clip == CL_SPAWN && m_previewRiseTo == hit && !ActorClipDone(m_preview, m_lib, m_r)))
					QueuePreviewRise(hit);
			} else {
				m_previewRiseTo = -1;
				m_previewMot = hit;
				PlayShown(m_preview, m_previewMot, style, idle, fly, TRUE, TRUE);
				ApplyCreatePreview(m_preview, m_previewWing, m_previewGround);
			}
		}
		if (PreviewHasWings(m_edit)) {
			const BOOL wingOn = m_previewWing && !m_previewGround;
			wchar_t lab[48];
			swprintf_s(lab, L"%s %s", TT(TX_CR_WING), TT(wingOn ? TX_CR_ON : TX_CR_OFF));
			float ww = U(132), wh = U(32), gapb = U(8);
			float span = ww * 2.f + gapb;
			float wx = cx - span * .5f, wy = m_h - U(108);
			if (Btn(ID_CR_WING, wx, wy, ww, wh, lab, TRUE, wingOn, U(15))) {
				if (m_previewGround) { m_previewGround = FALSE; m_previewWing = TRUE; }
				else m_previewWing = !m_previewWing;
				RefreshPreview();
			}
			BOOL onWing = (m_mouseSeen && !m_navMode && Hit(wx, wy, ww, wh)) || (m_navMode && m_focusId == ID_CR_WING);
			if (onWing) { tipTx = TX_CRH_WING; tipAx = wx; tipAy = wy; tipAw = ww; tipAh = wh; }
			float gx = wx + ww + gapb;
			if (Btn(ID_CR_GROUND, gx, wy, ww, wh, TT(TX_CR_GROUND), TRUE, m_previewGround != 0, U(15))) {
				m_previewGround = !m_previewGround;
				RefreshPreview();
			}
			BOOL onGround = (m_mouseSeen && !m_navMode && Hit(gx, wy, ww, wh)) || (m_navMode && m_focusId == ID_CR_GROUND);
			if (onGround) { tipTx = TX_CRH_GROUND; tipAx = gx; tipAy = wy; tipAw = ww; tipAh = wh; }
		}
		{
			struct Tog { int id, tx, tip; BOOL* flag; };
			Tog tog[3] = {
				{ ID_CR_NIGHT, TX_HR_NIGHT, TX_CRH_NIGHT, &m_previewNight },
				{ ID_CR_WIND, TX_CR_WIND, TX_CRH_WIND, &m_previewWind },
				{ ID_CR_RAIN, TX_WX_RAIN, TX_CRH_RAIN, &m_previewRain },
			};
			float bw = U(112), bh = U(32), bg = U(8);
			float span = bw * 3.f + bg * 2.f;
			float x0 = cx - span * .5f;
			float by = m_h - (PreviewHasWings(m_edit) ? U(148) : U(108));
			for (int i = 0; i < 3; i++) {
				float x = x0 + (bw + bg) * (float)i;
				if (Btn(tog[i].id, x, by, bw, bh, TT(tog[i].tx), TRUE, *tog[i].flag != 0, U(15)))
					*tog[i].flag = !*tog[i].flag;
				BOOL on = (m_mouseSeen && !m_navMode && Hit(x, by, bw, bh)) || (m_navMode && m_focusId == tog[i].id);
				if (on) { tipTx = tog[i].tip; tipAx = x; tipAy = by; tipAw = bw; tipAh = bh; }
			}
		}
		m_r.HudText(TT(TX_CR_PREVIEW_HINT), cx, m_h - U(28), U(13), RGBA8(220, 220, 230), 1, 0);
	}
	if (tipTx >= 0 && m_statTip < 0)
		DrawHoverNote(m_r, tipAx, tipAy, tipAw, tipAh, m_ui, m_w, m_h, TT(tipTx));
}

// ============================================================ 編成
void Game::EnterParty()
{
	for (int i = 0; i < MAX_ROSTER; i++)
		if (m_save.roster[i].used) CharGrantReached(m_save.roster[i]);
	ShopSerHide();
	m_screen = SC_PARTY;
	m_confirmDelete = 0;
	m_eqPick = 0;
	m_partySkPage = 0;
	m_textFocus = 0;
	if (m_partySel < 0 || !m_save.roster[m_partySel].used) {
		m_partySel = -1;
		for (int i = 0; i < MAX_ROSTER; i++) if (m_save.roster[i].used) { m_partySel = i; break; }
	}
	if (m_partySel >= 0) m_rosterPage = m_partySel / 20;
	m_focusId = ID_PT_CARD0 + (m_partySel >= 0 ? m_partySel % 20 : 0);
	BuildShowcase();
}

void Game::TogglePartyMember(int idx)
{
	int cap = PartyCap();
	for (int i = 0; i < cap; i++) if (m_save.party[i] == idx) {
		m_save.party[i] = -1;
		int k = 0;
		int tmp[MAX_PARTY];
		for (int j = 0; j < cap; j++) if (m_save.party[j] >= 0) tmp[k++] = m_save.party[j];
		for (int j = 0; j < MAX_PARTY; j++) m_save.party[j] = j < k ? tmp[j] : -1;
		BuildShowcase();
		return;
	}
	if (PartyCount() >= cap) {
		wchar_t hint[180];
		swprintf_s(hint, TT(TX_PT_HINT), cap);
		AddBanner(hint, NULL, RGBA8(255, 200, 150), 2, 2.f, MSG_FACE);
		return;
	}
	for (int i = 0; i < cap; i++) if (m_save.party[i] < 0) { m_save.party[i] = idx; BuildShowcase(); return; }
	wchar_t hint[180];
	swprintf_s(hint, TT(TX_PT_HINT), cap);
	AddBanner(hint, NULL, RGBA8(255, 200, 150), 2, 2.f, MSG_FACE);
}

void Game::DeleteRoster(int idx)
{
	for (int i = 0; i < MAX_PARTY; i++) if (m_save.party[i] == idx) m_save.party[i] = -1;
	memset(&m_save.roster[idx], 0, sizeof(CharData));
	int k = 0, tmp[MAX_PARTY];
	for (int j = 0; j < MAX_PARTY; j++) if (m_save.party[j] >= 0) tmp[k++] = m_save.party[j];
	for (int j = 0; j < MAX_PARTY; j++) m_save.party[j] = j < k ? tmp[j] : -1;
	Persist();
	m_partySel = -1;
	for (int i = 0; i < MAX_ROSTER; i++) if (m_save.roster[i].used) { m_partySel = i; break; }
	InvalidatePortraits();
	BuildShowcase();
}

void Game::DrawEquipLayer()
{
	if (m_eqPick < 1 || m_partySel < 0 || m_partySel >= MAX_ROSTER || !m_save.roster[m_partySel].used) { m_eqPick = 0; return; }
	CharData& c = m_save.roster[m_partySel];
	int kind = m_eqPick;
	m_r.HudRect(0, 0, (float)m_w, (float)m_h, RGBA8(0, 0, 0, 150));
	float pw = min(U(640), (float)m_w - U(40));
	float ph = min(U(540), (float)m_h - U(32));
	float px = ((float)m_w - pw) * .5f, py = ((float)m_h - ph) * .5f;
	if (m_click && !Hit(px, py, pw, ph)) { m_eqPick = 0; m_click = FALSE; TacSfx(TS_CANCEL); return; }
	Panel(px, py, pw, ph);

	const wchar_t* title = TT(TX_GEAR_WPN);
	wchar_t cur[96];
	wcscpy_s(cur, TT(TX_PT_NONE));
	int ids[2048], n = 0, curId = 0;
	BOOL gear = kind <= 2;
	int beadSlot = kind == 5 ? 0 : kind == 6 ? 1 : kind == 9 ? 2 : kind == 10 ? 3 : -1;
	BOOL pasPick = kind == 7 || kind == 8;
	BOOL sumPick = kind == 11 || kind == 12;
	int sumSlot = kind == 12 ? 1 : 0;
	if (kind <= 2) {
		int gk = kind == 1 ? 0 : 1;
		title = TT(gk ? TX_GEAR_ARM : TX_GEAR_WPN);
		int eq = c.reserved[gk ? 7 : 6];
		if (eq > 0) wcscpy_s(cur, GearName(eq));
		for (int i = 0; i < m_save.gearN && n < 2048; i++) {
			const GearDef* g = GearOf(m_save.gearId[i]);
			if (!g || g->kind != gk || !GearCanWear(c.cls, g)) continue;
			ids[n++] = i;
		}
	} else if (kind <= 4) {
		int slot = kind - 3;
		title = TT(TX_ACC);
		curId = EquippedAccId(c, slot);
		if (curId > 0) wcscpy_s(cur, AccName(curId));
		for (int i = 0; i < AccCount() && n < 2048; i++)
			if (AccSpare(c, slot, i) > 0 || i + 1 == curId) ids[n++] = i + 1;
	} else if (pasPick) {
		int slot = kind - 7;
		title = TT(TX_PAS);
		curId = EquippedPasId(c, slot);
		if (curId > 0) wcscpy_s(cur, PasName(curId));
		for (int i = 0; i < PasCount() && n < 2048; i++)
			if (PasSpare(c, slot, i) > 0 || i + 1 == curId) ids[n++] = i + 1;
	} else if (sumPick) {
		title = SummonWord();
		curId = EquippedSummonId(c, sumSlot);
		if (curId > 0) wcscpy_s(cur, SummonName(curId));
		for (int i = 0; i < SummonCount() && n < 2048; i++)
			if (SummonSpare(c, sumSlot, i) > 0 || i + 1 == curId) ids[n++] = i + 1;
	} else if (beadSlot >= 0) {
		title = beadSlot == 3 ? TT(TX_OUGI) : TT(TX_BEAD);
		curId = EquippedBeadId(c, beadSlot);
		if (curId > 0) wcscpy_s(cur, CraftName(curId - 1));
		for (int i = 0; i < CRAFT_N && n < 2048; i++)
			if (BeadSpare(c, beadSlot, i) > 0 || i + 1 == curId) ids[n++] = i + 1;
	}
	m_r.HudText(title, px + pw * .5f, py + U(22), U(20), RGBA8(255, 226, 150), 1, 1);
	m_r.HudText(cur, px + pw * .5f, py + U(46), U(14), RGBA8(220, 220, 230), 1, 0);

	BOOL beadPick = beadSlot >= 0;
	float listTop = py + U(62), listBot = py + ph - U(58) - ((beadPick || pasPick || sumPick) ? U(48) : 0);
	int per = (int)((listBot - listTop) / U(36)) - 1;
	if (per < 3) per = 3;
	if (per > 18) per = 18;
	int pages = max(1, (n + per - 1) / per);
	if (m_eqPage >= pages) m_eqPage = pages - 1;
	if (m_eqPage < 0) m_eqPage = 0;
	float yy = listTop;
	BOOL noneSel = gear ? (c.reserved[kind == 1 ? 6 : 7] <= 0) : (curId <= 0);
	if (Btn(ID_EQ_NONE, px + U(16), yy, pw - U(32), U(32), TT(TX_PT_NONE), TRUE, noneSel, U(14))) {
		BOOL ok = TRUE;
		if (gear) {
			int sl = kind == 1 ? 6 : 7;
			if (c.reserved[sl] > 0) {
				if (!StashAdd(m_save, c.reserved[sl])) ok = FALSE;
				else c.reserved[sl] = 0;
			}
			if (ok) { Persist(); InvalidatePortraits(); BuildShowcase(); }
		} else if (kind <= 4) {
			ok = EquipAccId(c, kind - 3, 0);
			if (ok) Persist();
		} else if (pasPick) {
			ok = EquipPasId(c, kind - 7, 0);
			if (ok) Persist();
		} else if (sumPick) {
			ok = EquipSummonId(c, sumSlot, 0);
			if (ok) Persist();
		} else if (beadSlot >= 0) {
			ok = EquipBeadId(c, beadSlot, 0);
			if (ok) Persist();
		}
		if (ok) m_eqPick = 0;
		else TacSfx(TS_ERROR);
		return;
	}
	yy += U(36);
	int a = m_eqPage * per, b = min(n, a + per);
	int hovBead = -1;
	wchar_t rowTip[480];
	rowTip[0] = 0;
	float rtx = 0, rty = 0, rtw = 0, rth = 0;
	BOOL rowHot = FALSE;
	for (int s = 0; s < per; s++) {
		int ix = a + s;
		if (ix >= b) break;
		wchar_t row[180];
		BOOL sel = FALSE;
		if (gear) {
			const GearDef* g = GearOf(m_save.gearId[ids[ix]]);
			if (!g) continue;
			swprintf_s(row, L"%s   %s+%d %s+%d %s+%d %s+%d", GearName(m_save.gearId[ids[ix]]),
				TT(TX_ST_STR), g->str, TT(TX_ST_MAG), g->mag, TT(TX_ST_DEF), g->def, TT(TX_ST_RES), g->res);
		} else if (kind <= 4) {
			int id = ids[ix];
			sel = id == curId;
			wchar_t st[96];
			st[0] = 0;
			for (int stat = S_STR; stat <= S_LUK; stat++) {
				int v = AccStat(id, stat);
				if (!v) continue;
				wchar_t bit[24];
				swprintf_s(bit, L" %s+%d", TT(StatNameTx(stat)), v);
				wcscat_s(st, bit);
			}
			swprintf_s(row, L"%s  x%d%s", AccName(id), max(1, AccSpare(c, kind - 3, id - 1)), st);
		} else if (pasPick) {
			int id = ids[ix];
			sel = id == curId;
			swprintf_s(row, L"%s  x%d", PasName(id), max(1, PasSpare(c, kind - 7, id - 1)));
			if (Hit(px + U(16), yy, pw - U(32), U(32)) || (m_navMode && m_focusId == ID_EQ_ROW0 + s)) hovBead = id;
		} else if (sumPick) {
			int id = ids[ix];
			sel = id == curId;
			swprintf_s(row, L"%s  x%d  %sG", SummonName(id), max(1, SummonSpare(c, sumSlot, id - 1) + (id == curId ? 1 : 0)), TacNum(SummonPrice(id - 1)));
			if (Hit(px + U(16), yy, pw - U(32), U(32)) || (m_navMode && m_focusId == ID_EQ_ROW0 + s)) hovBead = id;
		} else if (beadSlot >= 0) {
			int id = ids[ix];
			sel = id == curId;
			BOOL ougi = IsCraftSuper(CRAFT_BASE + id - 1);
			{
				const SkillDef& sd = SkillInfo(CRAFT_BASE + id - 1);
				wchar_t cp[24];
				CraftCostText(id - 1, cp, 24);
				swprintf_s(row, L"%s  %s  %s%s  x%d", CraftName(id - 1), CraftShapeName(sd.area, sd.shape), cp, ougi ? L" ★" : L"", max(1, BeadSpare(c, beadSlot, id - 1)));
			}
			if (Hit(px + U(16), yy, pw - U(32), U(32)) || (m_navMode && m_focusId == ID_EQ_ROW0 + s)) hovBead = id;
		}
		if (m_mouseSeen && (Hit(px + U(16), yy, pw - U(32), U(32)) || (m_navMode && m_focusId == ID_EQ_ROW0 + s))) {
			rowTip[0] = 0;
			if (gear) {
				const GearDef* gg = GearOf(m_save.gearId[ids[ix]]);
				if (gg) {
					wchar_t body[360];
					GearTipText(gg, body, 360, m_save.gearId[ids[ix]]);
					swprintf_s(rowTip, L"%s%s%s", GearName(m_save.gearId[ids[ix]]), body[0] ? L"\n" : L"", body);
				}
			} else if (kind <= 4) AccTipText(ids[ix], rowTip, 480);
			else if (pasPick) wcsncpy_s(rowTip, PasDesc(ids[ix]), _TRUNCATE);
			else if (sumPick) wcsncpy_s(rowTip, SummonDesc(ids[ix]), _TRUNCATE);
			else if (beadSlot >= 0) wcsncpy_s(rowTip, CraftDesc(ids[ix] - 1), _TRUNCATE);
			if (rowTip[0]) { rowHot = TRUE; rtx = px + U(16); rty = yy; rtw = pw - U(32); rth = U(32); }
		}
		if (Btn(ID_EQ_ROW0 + s, px + U(16), yy, pw - U(32), U(32), row, TRUE, sel, U(13))) {
			BOOL ok = TRUE;
			if (gear) {
				GearEquip(c, m_save, ids[ix]);
				Persist(); InvalidatePortraits(); BuildShowcase();
			} else if (kind <= 4) {
				ok = EquipAccId(c, kind - 3, ids[ix]);
				if (ok) Persist();
			} else if (pasPick) {
				ok = EquipPasId(c, kind - 7, ids[ix]);
				if (ok) Persist();
			} else if (sumPick) {
				ok = EquipSummonId(c, sumSlot, ids[ix]);
				if (ok) Persist();
			} else if (beadSlot >= 0) {
				ok = EquipBeadId(c, beadSlot, ids[ix]);
				if (ok) Persist();
			}
			if (ok) m_eqPick = 0;
			else TacSfx(TS_ERROR);
			return;
		}
		yy += U(36);
	}
	if (rowHot) DrawHoverNote(m_r, rtx, rty, rtw, rth, m_ui, m_w, m_h, rowTip);
	if (beadPick || pasPick || sumPick) {
		int show = hovBead > 0 ? hovBead : curId;
		if (show > 0) {
			const wchar_t* tip = sumPick ? SummonDesc(show) : (pasPick ? PasDesc(show) : CraftDesc(show - 1));
			m_r.HudTextBox(tip, px + U(16), py + ph - U(96), pw - U(32), U(44), U(12), RGBA8(210, 220, 235));
		}
	}
	wchar_t pg[32];
	swprintf_s(pg, L"%d / %d", m_eqPage + 1, pages);
	if (pages > 1 && Btn(ID_EQ_PREV, px + U(16), py + ph - U(46), U(64), U(32), L"◀")) m_eqPage = (m_eqPage + pages - 1) % pages;
	m_r.HudText(pg, px + U(120), py + ph - U(30), U(14), RGBA8(220, 220, 230), 0, 1);
	if (pages > 1 && Btn(ID_EQ_NEXT, px + U(168), py + ph - U(46), U(64), U(32), L"▶")) m_eqPage = (m_eqPage + 1) % pages;
	if (Btn(ID_EQ_CLOSE, px + pw - U(170), py + ph - U(46), U(150), U(32), TT(TX_BASE_CLOSE))) m_eqPick = 0;
	m_activateId = -1;
}

void Game::DrawPartyUi()
{
	BOOL modal = m_eqPick != 0;
	BOOL savedClick = m_click;
	int savedAct = m_activateId;
	if (modal) { m_click = FALSE; m_activateId = -1; }
	float x = max(8.f, min(U(20), (float)m_w * .02f));
	float y = max(8.f, min(U(20), (float)m_h * .02f));
	float gw = min((float)m_w * .5f, min(U(640), (float)m_w - x - U(440)));
	if (gw < U(340)) gw = min((float)m_w * .58f, (float)m_w - x - U(200));
	float gh = (float)m_h - y * 2.f;
	if (gw < 200.f) gw = min(200.f, (float)m_w - 16.f);
	Panel(x, y, gw, gh);
	int tipTx = -1;
	float tipAx = 0, tipAy = 0, tipAw = 0, tipAh = 0;
	auto mark = [&](int id, int tx, float rowX, float rowY, float rowW, float rowH) {
		BOOL on = (m_mouseSeen && !m_navMode && Hit(rowX, rowY, rowW, rowH)) || (m_navMode && m_focusId == id);
		if (on) { tipTx = tx; tipAx = rowX; tipAy = rowY; tipAw = rowW; tipAh = rowH; }
	};
	m_r.HudText(TT(TX_PT_TITLE), x + U(20), y + U(26), U(22), RGBA8(255, 226, 150), 0, 1);
	int rCap = RosterCap(), pCap = PartyCap();
	int pages = max(1, (rCap + 19) / 20);
	if (m_rosterPage < 0) m_rosterPage = 0;
	if (m_rosterPage >= pages) m_rosterPage = pages - 1;
	int begin = m_rosterPage * 20;
	wchar_t cnt[80];
	swprintf_s(cnt, L"%s %d/%d   %s %d/%d", TT(TX_BASE_ROSTER), RosterCount(), rCap, TT(TX_PT_DEPLOY), PartyCount(), pCap);
	m_r.HudText(cnt, x + gw - U(20), y + U(26), U(14), RGBA8(220, 220, 220), 2, 0);
	int cols = 5;
	float pad = U(14);
	float cw = (gw - pad * 2 - U(8) * (cols - 1)) / cols;
	float ch = min(cw * 1.28f, (gh - U(130)) / 4.f - U(8));
	float ps = min(cw - U(16), ch - U(44));
	for (int local = 0; local < 20; local++) {
		int i = begin + local;
		if (i >= rCap) break;
		float cx = x + pad + (local % cols) * (cw + U(8));
		float cy = y + U(52) + (local / cols) * (ch + U(8));
		const CharData& c = m_save.roster[i];
		if (!c.used) {
			mark(ID_PT_CARD0 + local, TX_PTH_PLUS, cx, cy, cw, ch);
			if (Btn(ID_PT_CARD0 + local, cx, cy, cw, ch, L"+", RosterCount() < rCap, FALSE, U(28), RGBA8(30, 40, 60, 160))) { m_createFromParty = 1; EnterCreate(-1); return; }
			continue;
		}
		BOOL inParty = FALSE;
		for (int p = 0; p < pCap; p++) if (m_save.party[p] == i) inParty = TRUE;
		if (Btn(ID_PT_CARD0 + local, cx, cy, cw, ch, L"", TRUE, m_partySel == i, 0, inParty ? RGBA8(50, 80, 140, 240) : 0)) {
			if (m_partySel != i) m_partySkPage = 0;
			if (m_partySel == i) TogglePartyMember(i);
			m_partySel = i;
			m_confirmDelete = 0;
		}
		DrawPortrait(RosterPortrait(i), cx + (cw - ps) * .5f, cy + U(6), ps, inParty ? RGBA8(120, 180, 255) : RGBA8(110, 100, 80));
		m_r.HudText(c.name, cx + cw * .5f, cy + U(6) + ps + U(12), FitTextPx(c.name, cw - U(8), U(13), 1), m_partySel == i ? RGBA8(40, 24, 8) : RGBA8(255, 255, 255), 1, 1, m_partySel != i);
		wchar_t l[64];
		swprintf_s(l, L"%s%s", TT(TX_MISC_LV), TacNumU64(CharTrueLv(c)));
		m_r.HudText(l, cx + cw * .5f, cy + U(6) + ps + U(28), FitTextPx(l, cw - U(8), U(11), 0), m_partySel == i ? RGBA8(60, 40, 10) : RGBA8(210, 210, 200), 1, 0, m_partySel != i);
		if (inParty) m_r.HudText(L"★", cx + U(12), cy + U(14), U(14), RGBA8(255, 220, 90), 1, 1);
	}
	if (pages > 1) {
		wchar_t pg[32];
		swprintf_s(pg, L"%d / %d", m_rosterPage + 1, pages);
		if (Btn(ID_PT_PAGE_PREV, x + gw * .5f - U(110), y + gh - U(92), U(36), U(28), L"◀")) { m_rosterPage = (m_rosterPage + pages - 1) % pages; InvalidatePortraits(); return; }
		m_r.HudText(pg, x + gw * .5f, y + gh - U(78), U(13), RGBA8(230, 230, 240), 1, 1);
		if (Btn(ID_PT_PAGE_NEXT, x + gw * .5f + U(74), y + gh - U(92), U(36), U(28), L"▶")) { m_rosterPage = (m_rosterPage + 1) % pages; InvalidatePortraits(); return; }
	} else {
		wchar_t hint[180];
		swprintf_s(hint, TT(TX_PT_HINT), pCap);
		m_r.HudText(hint, x + gw * .5f, y + gh - U(64), U(13), RGBA8(210, 210, 220), 1, 0);
	}
	{
		float bAvail = max(U(180.f), gw - U(40));
		float bGap = U(8);
		float kb = min(1.f, (bAvail - bGap * 2.f) / max(1.f, U(460)));
		float wNew = U(160) * kb, wShop = U(140) * kb, wBack = U(160) * kb;
		float xNew = x + U(20), xShop = xNew + wNew + bGap, xBack = x + gw - U(20) - wBack;
		if (xBack < xShop + wShop + bGap) xBack = xShop + wShop + bGap;
		mark(ID_PT_NEW, TX_PTH_NEW, xNew, y + gh - U(46), wNew, U(36));
		mark(ID_PT_SHOP, TX_PTH_SHOP, xShop, y + gh - U(46), wShop, U(36));
		if (Btn(ID_PT_BACK, xBack, y + gh - U(46), wBack, U(36), TT(TX_CR_BACK))) {
			Persist();
			if (m_partyBack && m_shop) { m_partyBack = 0; m_screen = SC_BASE; m_focusId = ID_SHOP_CLOSE; return; }
			EnterBase();
			return;
		}
		if (Btn(ID_PT_NEW, xNew, y + gh - U(46), wNew, U(36), TT(TX_BASE_CREATE), RosterCount() < rCap)) { m_createFromParty = 1; EnterCreate(-1); return; }
		if (Btn(ID_PT_SHOP, xShop, y + gh - U(46), wShop, U(36), TT(TX_SHOP))) {
			if (m_shop) { m_partyBack = 0; m_screen = SC_BASE; m_focusId = ID_SHOP_CLOSE; return; }
			m_shopBack = 1;
			m_shop = 1;
			m_shopPage = 0;
			m_shopSellPage = 0;
			m_shopKind = 0;
			m_shopSuper = 0;
			m_shopFit = 0;
			m_shopHold = 0;
			m_sellAsk = 0; m_sellKind = 0; m_sellId = 0; m_sellN = 1; m_sellMax = 1; m_sellFresh = 1; m_sellGo = 0;
			if (m_partySel >= 0 && m_save.roster[m_partySel].used) m_shopLine = ClassLine(m_save.roster[m_partySel].cls);
			m_screen = SC_BASE;
			return;
		}
	}
	// 詳細
	float dx = x + gw + U(14), dw = (float)m_w - dx - U(20);
	if (dw < U(220) || m_partySel < 0) {
		if (modal) m_eqPick = 0;
		return;
	}
	CharData& c = m_save.roster[m_partySel];
	if (!c.used) return;
	Panel(dx, y, dw, gh);
	float ps2 = min(U(96), dw * .34f);
	DrawPortrait(RosterPortrait(m_partySel), dx + U(14), y + U(14), ps2, RGBA8(200, 170, 110));
	m_r.HudText(c.name, dx + ps2 + U(26), y + U(30), FitTextPx(c.name, dw - ps2 - U(40), U(20), 1), RGBA8(255, 255, 255), 0, 1);
	m_r.HudText(ClassName(c.cls), dx + ps2 + U(26), y + U(56), FitTextPx(ClassName(c.cls), dw - ps2 - U(40), U(15), 1), RGBA8(255, 226, 150), 0, 1);
	float gearH = U(22);
	float gearGap = U(2);
	float gearBlock = gearH * 6.f + gearGap * 5.f;
	float actH = U(36);
	float evoH = U(26);
	float bot = y + gh - U(8);
	float actY = bot - actH;
	float evoY = actY - U(4) - evoH;
	float gearY = evoY - U(6) - gearBlock;
	auto gearRow = [&](int r) { return gearY + r * (gearH + gearGap); };
	float lineH = U(12) + 4.f;
	float expBlock = U(52);
	float statBlock = U(20) * 5.f + U(12);
	float skillMin = U(26) + U(24) * 2.f;
	float histBudget = gearY - U(8) - (y + U(70)) - expBlock - statBlock - skillMin;
	int maxHist = (int)(histBudget / lineH);
	if (maxHist < 0) maxHist = 0;
	if (maxHist > 8) maxHist = 8;
	float infoY = y + U(70);
	float histDrop = DrawJobPath(m_r, c, dx + ps2 + U(26), infoY, dw - ps2 - U(40), U(12), RGBA8(210, 220, 235), maxHist);
	infoY += histDrop + (histDrop > 0 ? U(4) : 0);
	wchar_t l[160];
	unsigned __int64 tlv; int showExp, need, left;
	CharExpView(c, tlv, showExp, need, left);
	swprintf_s(l, L"%s %s   %s %s/%s  %s %s", TT(TX_MISC_LV), TacNumU64(tlv), TT(TX_MISC_EXP), TacNum(showExp), TacNum(need), TT(TX_EXP_LEFT), TacNum(left));
	m_r.HudText(l, dx + ps2 + U(26), infoY, FitTextPx(l, dw - ps2 - U(40), U(14), 0), RGBA8(220, 220, 220), 0, 0);
	Bar(dx + ps2 + U(26), infoY + U(12), dw - ps2 - U(44), U(8), need > 0 ? showExp / (float)need : 1.f, RGBA8(120, 200, 255), RGBA8(60, 120, 220));
	swprintf_s(l, L"%s %s  /  %s %s", TT(TX_BT_DEFEATED), TacNum(c.kills), TT(TX_BT_STAGE), TacNum(c.battles));
	m_r.HudText(l, dx + ps2 + U(26), infoY + U(26), FitTextPx(l, dw - ps2 - U(40), U(12), 0), RGBA8(190, 190, 190), 0, 0);
	int gearBonus[S_COUNT];
	CharFightBonus(c, gearBonus);
	float sy = infoY + U(44);
	float portraitBottom = y + U(14) + ps2 + U(8);
	if (sy < portraitBottom) sy = portraitBottom;
	if (sy > gearY - statBlock - U(8)) sy = gearY - statBlock - U(8);
	if (sy < infoY + U(40)) sy = infoY + U(40);
	sy += DrawStatLines(c, dx + U(14), sy, dw - U(28), gearBonus, -1, -1) + U(8);
	if (sy > gearY - U(8)) sy = gearY - U(8);
	m_r.HudText(TT(TX_PT_SKILLS), dx + U(14), sy + U(12), U(16), RGBA8(255, 226, 150), 0, 1);
	sy += U(26);
	struct SkRow { int kind; int id; DWORD col; };
	SkRow sks[160];
	int ns = 0;
	auto pushSk = [&](int kind, int id, DWORD col) { if (ns < 160) sks[ns++] = { kind, id, col }; };
	for (int s = 0; s < SKL_COUNT; s++) {
		if (!CharHasSkill(c, s)) continue;
		const SkillDef& sd = SkillInfo(s);
		if (sd.enemyOnly) continue;
		int dup = -1;
		for (int i = 0; i < ns; i++) if (sks[i].kind == 0 && SkillSameMenu(sks[i].id, s)) { dup = i; break; }
		if (dup >= 0) {
			if (sd.power > SkillInfo(sks[dup].id).power) sks[dup].id = s;
			continue;
		}
		DWORD col = RGBA8(236, 236, 240);
		if (sd.kind == SK_PHYS) col = RGBA8(255, 214, 160);
		else if (sd.kind == SK_MAGIC) col = RGBA8(214, 198, 255);
		else if (sd.kind == SK_HEAL) col = RGBA8(166, 230, 190);
		else if (sd.kind == SK_BUFF) col = RGBA8(176, 220, 255);
		else if (sd.kind == SK_PASSIVE) col = RGBA8(196, 196, 214);
		pushSk(0, s, col);
	}
	for (int slot = 0; slot < 3; slot++) {
		int id = EquippedBeadId(c, slot);
		if (id > 0) pushSk(1, CRAFT_BASE + id - 1, RGBA8(255, 206, 120));
	}
	{
		int id = EquippedBeadId(c, 3);
		if (id > 0) pushSk(1, CRAFT_BASE + id - 1, RGBA8(255, 176, 110));
	}
	for (int slot = 0; slot < 2; slot++) {
		int id = EquippedPasId(c, slot);
		if (id > 0) pushSk(2, id, RGBA8(150, 214, 255));
	}
	for (int slot = 0; slot < 2; slot++) {
		int id = EquippedSummonId(c, slot);
		if (id > 0) pushSk(3, SUMMON_BASE + id - 1, RGBA8(255, 170, 120));
	}
	float skillTop = sy;
	float skillBot = gearY - U(6);
	if (skillBot < skillTop) skillBot = skillTop;
	m_partySkX = dx + U(6);
	m_partySkY = skillTop - U(24);
	m_partySkW = dw - U(12);
	m_partySkH = skillBot - m_partySkY;
	m_partySkPages = 1;
	if (!ns) {
		m_r.HudText(TT(TX_PT_NONE), dx + U(20), skillTop + U(12), U(14), RGBA8(160, 160, 170), 0, 0);
	} else {
		int buck[10][160];
		int cnt[10] = {};
		auto headOf = [&](int i) -> int {
			if (sks[i].kind == 1) return IsCraftSuper(sks[i].id) ? 7 : 6;
			if (sks[i].kind == 2) return 8;
			if (sks[i].kind == 3) return 9;
			const SkillDef& sd = SkillInfo(sks[i].id);
			if (sd.kind == SK_PASSIVE) return 5;
			int sh = SkillShapeBucket(sd);
			if (sh == 4) return 3;
			if (sh == 5) return 4;
			if (sh == 3) return 2;
			if (sh == 1) return 0;
			return 1;
		};
		for (int i = 0; i < ns; i++) {
			int h = headOf(i);
			if (cnt[h] < 160) buck[h][cnt[h]++] = i;
		}
		const wchar_t* headNm[10] = {
			TT(TX_SHAPE_ONE), TT(TX_MISC_AREA), TT(TX_SHAPE_WIDE), TT(TX_SHAPE_LINE), TT(TX_SHAPE_FAN),
			TT(TX_MISC_PASSIVE), TT(TX_CRAFT), TT(TX_OUGI), TT(TX_PAS), SummonWord()
		};
		int cols = dw >= U(360) ? 2 : 1;
		struct Ln { short head; short n; short si[2]; };
		Ln all[200];
		int nAll = 0;
		for (int h = 0; h < 10 && nAll < 200; h++) {
			if (!cnt[h]) continue;
			all[nAll].head = (short)h;
			all[nAll].n = 0;
			nAll++;
			for (int i = 0; i < cnt[h] && nAll < 200; ) {
				all[nAll].head = -1;
				all[nAll].n = 0;
				for (int k = 0; k < cols && i < cnt[h]; k++, i++) all[nAll].si[all[nAll].n++] = (short)buck[h][i];
				nAll++;
			}
		}
		const float rowH = U(24);
		const float nameFs = U(14);
		int fit = (int)((skillBot - skillTop) / rowH);
		if (fit < 1) fit = 1;
		if (fit > 16) fit = 16;
		enum { SK_PG = 48, SK_LN = 16 };
		Ln page[SK_PG][SK_LN];
		int pageN[SK_PG];
		memset(pageN, 0, sizeof(pageN));
		int pi = 0, ln = 0, curH = -1;
		auto turnPage = [&]() -> bool {
			pageN[pi] = ln;
			if (pi + 1 >= SK_PG) return false;
			pi++;
			ln = 0;
			return true;
		};
		for (int i = 0; i < nAll; i++) {
			int repeat = 0;
			if (all[i].head >= 0) {
				curH = all[i].head;
				if (ln > 0 && ln + 1 >= fit && i + 1 < nAll && !turnPage()) break;
			} else if (ln == 0 && curH >= 0 && fit >= 2) repeat = 1;
			if (ln > 0 && ln + (repeat ? 2 : 1) > fit) {
				if (!turnPage()) break;
				if (all[i].head < 0 && curH >= 0 && fit >= 2) repeat = 1;
			}
			if (repeat && ln < SK_LN) { page[pi][ln].head = (short)curH; page[pi][ln].n = 0; ln++; }
			if (ln < SK_LN) page[pi][ln++] = all[i];
			if (ln >= fit && i + 1 < nAll && !turnPage()) break;
		}
		pageN[pi] = ln;
		int pages = nAll > 0 ? pi + 1 : 1;
		if (m_partySkPage >= pages) m_partySkPage = pages - 1;
		if (m_partySkPage < 0) m_partySkPage = 0;
		m_partySkPages = pages;
		if (pages > 1) {
			wchar_t pg[24];
			swprintf_s(pg, L"%d / %d", m_partySkPage + 1, pages);
			float bw = U(28), bh = U(22);
			float by = skillTop - U(24);
			float nx = dx + dw - U(14) - bw;
			float pxb = nx - U(58) - bw;
			if (Btn(ID_PT_SKPREV, pxb, by, bw, bh, L"◀", TRUE, FALSE, U(13))) { m_partySkPage = (m_partySkPage + pages - 1) % pages; return; }
			m_r.HudText(pg, (pxb + bw + nx) * .5f, by + bh * .5f, U(13), RGBA8(230, 230, 240), 1, 1);
			if (Btn(ID_PT_SKNEXT, nx, by, bw, bh, L"▶", TRUE, FALSE, U(13))) { m_partySkPage = (m_partySkPage + 1) % pages; return; }
		}
		int pg = m_partySkPage;
		m_r.HudRect(dx + U(8), skillTop, dw - U(16), min(skillBot - skillTop, rowH * pageN[pg]), RGBA8(8, 12, 24, 110));
		float colW = (dw - U(20)) / (float)cols;
		float ysk = skillTop;
		for (int li = 0; li < pageN[pg]; li++) {
			const Ln& L = page[pg][li];
			if (L.head >= 0) {
				m_r.HudText(headNm[L.head], dx + U(14), ysk + rowH * .5f, U(14), RGBA8(255, 214, 140), 0, 1);
			} else {
				for (int k = 0; k < L.n; k++) {
					int si = L.si[k];
					float hx = dx + U(10) + k * colW;
					BOOL hov = !modal && m_mouseSeen && Hit(hx, ysk, colW - U(6), rowH);
					if (hov) {
						m_skillTip = sks[si].kind;
						m_skillTipId = sks[si].id;
						m_r.HudRect(hx, ysk, colW - U(6), rowH, RGBA8(255, 220, 140, 48));
					}
					wchar_t nm[96], mp[16];
					nm[0] = mp[0] = 0;
					BOOL showMp = FALSE;
					if (sks[si].kind == 1) {
						BOOL ougi = IsCraftSuper(sks[si].id);
						swprintf_s(nm, L"%s%s", CraftName(sks[si].id), ougi ? L" ★" : L"");
					} else if (sks[si].kind == 2) {
						wcscpy_s(nm, PasName(sks[si].id));
					} else if (sks[si].kind == 3) {
						wcscpy_s(nm, SkillLabel(sks[si].id));
					} else {
						const SkillDef& sd = SkillInfo(sks[si].id);
						wcscpy_s(nm, SkillLabel(sks[si].id));
						if (sd.kind != SK_PASSIVE) {
							swprintf_s(mp, L"MP%d", SkillMpCost(c.stat[S_MP], sks[si].id));
							showMp = TRUE;
						}
					}
					float mpFs = U(12);
					float mpW = showMp ? m_r.TextWidth(mp, mpFs, 0) + U(8) : 0;
					m_r.HudText(nm, hx + U(4), ysk + rowH * .5f, FitTextPx(nm, colW - U(12) - mpW, nameFs, 0), hov ? RGBA8(255, 244, 210) : sks[si].col, 0, 0);
					if (showMp) m_r.HudText(mp, hx + colW - U(8), ysk + rowH * .5f, mpFs, RGBA8(186, 198, 220), 2, 0);
				}
			}
			ysk += rowH;
		}
	}
	// 操作
	{
		float c0 = dx + U(10), c1 = dx + dw * .52f;
		float w0 = dw * .48f - U(4), w1 = dw * .46f;
		const GearDef* wpn = GearOf(c.reserved[6]);
		const GearDef* arm = GearOf(c.reserved[7]);
		wchar_t gl[96];
		swprintf_s(gl, L"%s: %s", TT(TX_GEAR_WPN), wpn ? GearName(c.reserved[6]) : TT(TX_PT_NONE));
		if (Btn(ID_PT_WPN, c0, gearRow(0), w0, gearH, gl, TRUE, FALSE, U(11))) { m_eqPick = 1; m_eqPage = 0; m_focusId = ID_EQ_NONE; }
		swprintf_s(gl, L"%s: %s", TT(TX_GEAR_ARM), arm ? GearName(c.reserved[7]) : TT(TX_PT_NONE));
		if (Btn(ID_PT_ARM, c1, gearRow(0), w1, gearH, gl, TRUE, FALSE, U(11))) { m_eqPick = 2; m_eqPage = 0; m_focusId = ID_EQ_NONE; }
		swprintf_s(gl, L"%s1: %s", TT(TX_ACC), EquippedAccName(c, 0));
		if (Btn(ID_PT_ACC0, c0, gearRow(1), w0, gearH, gl, TRUE, FALSE, U(11))) { m_eqPick = 3; m_eqPage = 0; m_focusId = ID_EQ_NONE; }
		swprintf_s(gl, L"%s2: %s", TT(TX_ACC), EquippedAccName(c, 1));
		if (Btn(ID_PT_ACC1, c1, gearRow(1), w1, gearH, gl, TRUE, FALSE, U(11))) { m_eqPick = 4; m_eqPage = 0; m_focusId = ID_EQ_NONE; }
		swprintf_s(gl, L"%s1: %s", TT(TX_CRAFT), EquippedBeadName(c, 0));
		if (Btn(ID_PT_BEAD0, c0, gearRow(2), w0, gearH, gl, TRUE, FALSE, U(11))) { m_eqPick = 5; m_eqPage = 0; m_focusId = ID_EQ_NONE; }
		swprintf_s(gl, L"%s2: %s", TT(TX_CRAFT), EquippedBeadName(c, 1));
		if (Btn(ID_PT_BEAD1, c1, gearRow(2), w1, gearH, gl, TRUE, FALSE, U(11))) { m_eqPick = 6; m_eqPage = 0; m_focusId = ID_EQ_NONE; }
		swprintf_s(gl, L"%s3: %s", TT(TX_CRAFT), EquippedBeadName(c, 2));
		if (Btn(ID_PT_BEAD2, c0, gearRow(3), w0, gearH, gl, TRUE, FALSE, U(11))) { m_eqPick = 9; m_eqPage = 0; m_focusId = ID_EQ_NONE; }
		swprintf_s(gl, L"%s: %s", TT(TX_OUGI), EquippedBeadName(c, 3));
		if (Btn(ID_PT_BEAD3, c1, gearRow(3), w1, gearH, gl, TRUE, FALSE, U(11))) { m_eqPick = 10; m_eqPage = 0; m_focusId = ID_EQ_NONE; }
		swprintf_s(gl, L"%s1: %s", TT(TX_PAS), EquippedPasName(c, 0));
		if (Btn(ID_PT_PAS0, c0, gearRow(4), w0, gearH, gl, TRUE, FALSE, U(11))) { m_eqPick = 7; m_eqPage = 0; m_focusId = ID_EQ_NONE; }
		swprintf_s(gl, L"%s2: %s", TT(TX_PAS), EquippedPasName(c, 1));
		if (Btn(ID_PT_PAS1, c1, gearRow(4), w1, gearH, gl, TRUE, FALSE, U(11))) { m_eqPick = 8; m_eqPage = 0; m_focusId = ID_EQ_NONE; }
		swprintf_s(gl, L"%s1: %s", SummonWord(), EquippedSummonName(c, 0));
		if (Btn(ID_PT_SUM0, c0, gearRow(5), w0, gearH, gl, TRUE, FALSE, U(11))) { m_eqPick = 11; m_eqPage = 0; m_focusId = ID_EQ_NONE; }
		swprintf_s(gl, L"%s2: %s", SummonWord(), EquippedSummonName(c, 1));
		if (Btn(ID_PT_SUM1, c1, gearRow(5), w1, gearH, gl, TRUE, FALSE, U(11))) { m_eqPick = 12; m_eqPage = 0; m_focusId = ID_EQ_NONE; }
		wchar_t note[520];
		const wchar_t* shown = NULL;
		float noteX = 0, noteY = 0, noteW = 0, noteH = 0;
		auto see = [&](float hx, float hy, float hw, float hh, const wchar_t* text) {
			if (!text || !text[0] || !m_mouseSeen || m_eqPick) return;
			if (!Hit(hx, hy, hw, hh)) return;
			wcsncpy_s(note, text, _TRUNCATE);
			shown = note;
			noteX = hx; noteY = hy; noteW = hw; noteH = hh;
		};
		auto gearSee = [&](const GearDef* g, int gid, float hx, float hy, float hw, float hh) {
			if (!g) { see(hx, hy, hw, hh, TT(TX_PT_NONE)); return; }
			wchar_t body[400], line[520];
			GearTipText(g, body, 400, gid);
			swprintf_s(line, L"%s%s%s", GearName(gid), body[0] ? L"\n" : L"", body);
			see(hx, hy, hw, hh, line);
		};
		auto accSee = [&](int slot, float hx, float hy, float hw, float hh) {
			wchar_t line[400];
			AccTipText(EquippedAccId(c, slot), line, 400);
			see(hx, hy, hw, hh, line);
		};
		gearSee(wpn, c.reserved[6], c0, gearRow(0), w0, gearH);
		gearSee(arm, c.reserved[7], c1, gearRow(0), w1, gearH);
		accSee(0, c0, gearRow(1), w0, gearH);
		accSee(1, c1, gearRow(1), w1, gearH);
		{
			int b0 = EquippedBeadId(c, 0), b1 = EquippedBeadId(c, 1), b2 = EquippedBeadId(c, 2), b3 = EquippedBeadId(c, 3);
			see(c0, gearRow(2), w0, gearH, b0 > 0 ? CraftDesc(b0 - 1) : TT(TX_PT_NONE));
			see(c1, gearRow(2), w1, gearH, b1 > 0 ? CraftDesc(b1 - 1) : TT(TX_PT_NONE));
			see(c0, gearRow(3), w0, gearH, b2 > 0 ? CraftDesc(b2 - 1) : TT(TX_PT_NONE));
			see(c1, gearRow(3), w1, gearH, b3 > 0 ? CraftDesc(b3 - 1) : TT(TX_PT_NONE));
			int p0 = EquippedPasId(c, 0), p1 = EquippedPasId(c, 1);
			see(c0, gearRow(4), w0, gearH, p0 > 0 ? PasDesc(p0) : TT(TX_PT_NONE));
			see(c1, gearRow(4), w1, gearH, p1 > 0 ? PasDesc(p1) : TT(TX_PT_NONE));
			int s0 = EquippedSummonId(c, 0), s1 = EquippedSummonId(c, 1);
			see(c0, gearRow(5), w0, gearH, s0 > 0 ? SummonDesc(s0) : TT(TX_PT_NONE));
			see(c1, gearRow(5), w1, gearH, s1 > 0 ? SummonDesc(s1) : TT(TX_PT_NONE));
		}
		if (shown) DrawHoverNote(m_r, noteX, noteY, noteW, noteH, m_ui, m_w, m_h, shown);
	}
	wchar_t evLab[80];
	const wchar_t* evTxt = TT(TX_BASE_EVOLVE);
	if (EvoTrialOpen(c)) {
		swprintf_s(evLab, L"%s Lv%d", TT(TX_EV_TRIAL), c.trialLv + 3);
		evTxt = evLab;
	}
	if (!m_confirmDelete) mark(ID_PT_EVO, TX_PTH_EVO, dx + U(10), evoY, dw - U(20), evoH);
	if (!m_confirmDelete && Btn(ID_PT_EVO, dx + U(10), evoY, dw - U(20), evoH, evTxt, TRUE, FALSE, U(13))) {
		m_evFromParty = 1;
		int sel = m_partySel;
		EnterEvolve();
		m_evJump = 1;
		if (sel >= 0 && m_save.roster[sel].used && (EvoMainEligible(m_save.roster[sel]) || EvoTrialOpen(m_save.roster[sel]))) {
			m_evMain = sel; m_evPick = 1;
		}
		return;
	}
	BOOL inParty = FALSE;
	for (int p = 0; p < MAX_PARTY; p++) if (m_save.party[p] == m_partySel) inParty = TRUE;
	if (m_confirmDelete) {
		m_r.HudText(TT(TX_PT_DELETE_Q), dx + dw * .5f, evoY + evoH * .5f, U(15), RGBA8(255, 170, 160), 1, 1);
		if (Btn(ID_PT_YES, dx + U(14), actY, dw * .5f - U(20), actH, TT(TX_PT_YES), TRUE, FALSE, 0, RGBA8(170, 50, 40, 240))) { DeleteRoster(m_partySel); m_confirmDelete = 0; m_eqPick = 0; return; }
		if (Btn(ID_PT_NO, dx + dw * .5f + U(6), actY, dw * .5f - U(20), actH, TT(TX_PT_NO))) m_confirmDelete = 0;
	} else {
		float bw3 = (dw - U(28) - U(16)) / 3.f;
		mark(ID_PT_DEPLOY, TX_PTH_DEPLOY, dx + U(14), actY, bw3, actH);
		mark(ID_PT_EDIT, TX_PTH_EDIT, dx + U(14) + bw3 + U(8), actY, bw3, actH);
		mark(ID_PT_DELETE, TX_PTH_DELETE, dx + U(14) + (bw3 + U(8)) * 2, actY, bw3, actH);
		if (Btn(ID_PT_DEPLOY, dx + U(14), actY, bw3, actH, TT(TX_PT_DEPLOY), TRUE, inParty, U(14))) TogglePartyMember(m_partySel);
		if (Btn(ID_PT_EDIT, dx + U(14) + bw3 + U(8), actY, bw3, actH, TT(TX_CR_EDIT), TRUE, FALSE, U(14))) { m_eqPick = 0; m_createFromParty = 1; EnterCreate(m_partySel); return; }
		if (Btn(ID_PT_DELETE, dx + U(14) + (bw3 + U(8)) * 2, actY, bw3, actH, TT(TX_PT_DELETE), TRUE, FALSE, U(14), RGBA8(120, 40, 36, 230))) m_confirmDelete = 1;
	}
	if (!m_eqPick && tipTx >= 0)
		DrawHoverNote(m_r, tipAx, tipAy, tipAw, tipAh, m_ui, m_w, m_h, TT(tipTx));
	if (m_eqPick) {
		if (modal) { m_click = savedClick; m_activateId = savedAct; }
		DrawEquipLayer();
	}
}

// ============================================================ 進化
void Game::EnterEvolve()
{
	m_screen = SC_EVOLVE;
	m_evMain = -1; m_evTarget = -1;
	m_evPartner[0] = m_evPartner[1] = -1;
	m_evPick = 0;
	m_evJump = 0;
	m_evMainPage = 0;
	m_evPartPage = 0;
	for (int i = 0; i < Renderer::PORTRAIT_N; i++) m_portraitWant[i] = (i < MAX_ROSTER) ? i + 1 : 0;
	m_focusId = ID_EV_MAIN0;
	BuildShowcase();
}

void Game::DoEvolve()
{
	if (m_evMain < 0 || m_evTarget < 0) return;
	CharData& mc = m_save.roster[m_evMain];
	int need = EvoPartnersNeeded(mc);
	CharData ps[2];
	int n = 0;
	for (int k = 0; k < need; k++) if (m_evPartner[k] >= 0) ps[n++] = m_save.roster[m_evPartner[k]];
	if (n < need) return;
	int fromCls = mc.cls;
	int roster = m_evMain;
	if (EvoTrialOpen(mc) && m_evTarget == mc.cls) {
		mc.trialFrom = -1;
		mc.trialLv = 0;
		Persist();
		InvalidatePortraits();
		m_evFlash = 0;
		TacSfx(TS_GET);
		m_partySel = m_evMain;
		m_evMain = -1;
		m_evPick = 0;
		m_evTarget = -1;
		m_evPartner[0] = m_evPartner[1] = -1;
		m_evPartPage = 0;
		BuildShowcase();
		return;
	}
	if (EvoTrialOpen(mc)) {
		EvoOption allow[4];
		int na = EvoOptions(mc.trialFrom, allow, 1);
		bool ok = m_evTarget == mc.trialFrom;
		for (int k = 0; k < na; k++) if (allow[k].target == m_evTarget) ok = true;
		if (!ok) return;
		EvoRetrain(mc, m_evTarget);
	} else EvoApply(mc, m_evTarget, ps, n);
	m_evoCut = 1;
	m_evoT = 0;
	m_evoRoster = roster;
	m_evoFrom = fromCls;
	m_evoTo = mc.cls;
	for (int k = 0; k < n; k++) {
		int idx = m_evPartner[k];
		for (int i = 0; i < MAX_PARTY; i++) if (m_save.party[i] == idx) m_save.party[i] = -1;
		memset(&m_save.roster[idx], 0, sizeof(CharData));
	}
	int k2 = 0, tmp[MAX_PARTY];
	for (int j = 0; j < MAX_PARTY; j++) if (m_save.party[j] >= 0) tmp[k2++] = m_save.party[j];
	for (int j = 0; j < MAX_PARTY; j++) m_save.party[j] = j < k2 ? tmp[j] : -1;
	Persist();
	InvalidatePortraits();
	m_evFlash = 0;
	TacSfx(TS_PROMOTE);
	m_partySel = m_evMain;
	m_evMain = -1;
	m_evPick = 0;
	m_evTarget = -1;
	m_evPartner[0] = m_evPartner[1] = -1;
	m_evPartPage = 0;
	BuildShowcase();
}

void Game::DrawEvoCut()
{
	if (m_click || m_activateId >= 0) { m_evoCut = 0; m_click = FALSE; m_activateId = -1; return; }
	float t = m_evoT;
	float W = (float)m_w, H = (float)m_h;
	// 全画面の職進化モーション。暗転→旧職が砕け→光柱→新職名が画面を占める。
	m_r.HudRect(0, 0, W, H, RGBA8(6, 2, 14, 245));
	// 斜めの光帯（背景モーション）
	for (int i = 0; i < 7; i++) {
		float u = fmodf(t * 0.22f + i * 0.14f, 1.f);
		float x = -W * 0.2f + u * W * 1.4f;
		int al = (int)((0.35f + 0.35f * sinf(t * 3.f + i)) * 70);
		m_r.HudRect(x, 0, U(48), H, RGBA8(80, 40, 140, al));
	}
	float iris = 0;
	if (t < 0.7f) iris = 1.f - Smooth01(t / 0.7f);
	else if (t > 5.1f) iris = Smooth01((t - 5.1f) / 0.9f);
	if (iris > 0.01f) {
		int rows = 16;
		float rh = H / rows + 1.f;
		for (int i = 0; i < rows; i++) {
			float lag = i * 0.028f;
			float c = Clampf(iris * 1.55f - lag, 0, 1);
			float w = c * W;
			float y = i * (H / rows);
			if (i & 1) m_r.HudRect(W - w, y, w, rh, RGBA8(4, 2, 10, 255));
			else m_r.HudRect(0, y, w, rh, RGBA8(4, 2, 10, 255));
			if (c > 0.02f && c < 0.98f) {
				DWORD edge = (i & 1) ? RGBA8(255, 210, 120, 240) : RGBA8(190, 150, 255, 240);
				if (i & 1) m_r.HudRect(W - w - U(10), y, U(10), rh, edge);
				else m_r.HudRect(w, y, U(10), rh, edge);
			}
		}
	}
	float cx = W * 0.5f;
	float cy = H * 0.44f;
	const wchar_t* nm = (m_evoRoster >= 0 && m_evoRoster < MAX_ROSTER && m_save.roster[m_evoRoster].used) ? m_save.roster[m_evoRoster].name : L"";
	float fadeLate = t > 5.2f ? 1.f - Smooth01((t - 5.2f) / 0.9f) : 1.f;
	// 旧職名が画面中央から砕けて散る
	if (t < 1.85f && m_evoFrom >= 0) {
		float a = t < 0.35f ? Smooth01(t / 0.35f) : (t > 1.15f ? 1.f - Smooth01((t - 1.15f) / 0.55f) : 1.f);
		float shatter = max(0.f, t - 0.9f);
		for (int i = 0; i < 6; i++) {
			float ang = i * 1.047f + t * 0.6f;
			float dist = shatter * (U(40) + i * U(28));
			float tx = cx + cosf(ang) * dist;
			float ty = cy - U(20) + sinf(ang) * dist * 0.55f - shatter * H * 0.08f;
			float sc = U(34) * (1.f - shatter * 0.35f);
			int al = (int)(a * fadeLate * (1.f - shatter * 0.7f) * 255);
			if (al > 8) m_r.HudText(ClassName(m_evoFrom), tx, ty, sc, RGBA8(160, 150, 180, al), 1, 1);
		}
		if (shatter < 0.05f)
			m_r.HudText(ClassName(m_evoFrom), cx, cy - U(20), U(44), RGBA8(170, 164, 186), 1, 1, 1, a * fadeLate);
	}
	// 肖像が画面の主役になるまで拡大
	float pIn = Smooth01(Clampf((t - 0.15f) / 1.05f, 0, 1));
	float bob = sinf(t * 2.6f) * U(10);
	float spin = sinf(t * 1.7f) * U(6);
	float ps = U(72) + U(280) * pIn;
	if (fadeLate > 0.05f && m_evoRoster >= 0)
		DrawPortrait(RosterPortrait(m_evoRoster), cx - ps * 0.5f + spin, cy - ps * 0.92f + bob, ps, RGBA8(240, 200, 255));
	// 閃光
	if (t > 1.15f && t < 2.05f) {
		float f = 1.f - fabsf((t - 1.45f) / 0.55f);
		if (f > 0) {
			m_r.HudRect(0, 0, W, H, RGBA8(255, 246, 220, (int)(220 * f)));
			m_r.HudRect(cx - U(20), 0, U(40), H, RGBA8(255, 255, 255, (int)(180 * f)));
		}
	}
	// 光の輪が画面いっぱいに広がる
	if (t > 1.35f && fadeLate > 0.02f) {
		float u = t - 1.35f;
		for (int i = 0; i < 8; i++) {
			float life = fmodf(u * 0.38f + i * 0.125f, 1.f);
			float rad = U(28) + life * min(W, H) * 0.62f;
			int al = (int)((1.f - life) * 210.f * fadeLate);
			DWORD col = (i & 1) ? RGBA8(255, 214, 120, al) : RGBA8(180, 140, 255, al);
			float th = U(5) + (1.f - life) * U(3);
			m_r.HudRect(cx - rad, cy - rad, rad * 2.f, th, col);
			m_r.HudRect(cx - rad, cy + rad - th, rad * 2.f, th, col);
			m_r.HudRect(cx - rad, cy - rad, th, rad * 2.f, col);
			m_r.HudRect(cx + rad - th, cy - rad, th, rad * 2.f, col);
		}
		// 縦の光柱
		float beam = Smooth01(Clampf((t - 1.4f) / 0.5f, 0, 1)) * fadeLate;
		if (beam > 0.02f) {
			int al = (int)(beam * 120);
			m_r.HudRect(cx - U(36), 0, U(72), H, RGBA8(255, 230, 160, al));
			m_r.HudRect(cx - U(12), 0, U(24), H, RGBA8(255, 255, 255, al + 40));
		}
	}
	float show = 0;
	if (t > 1.55f) show = Smooth01((t - 1.55f) / 0.4f) * fadeLate;
	if (show > 0.02f && m_evoTo >= 0) {
		float pulse = 1.f + 0.06f * sinf(t * 8.f);
		float titleY = H * 0.12f + sinf(t * 2.2f) * U(4);
		m_r.HudText(TacHidClass(m_evoTo) ? TT(TX_HID_TITLE) : TT(TX_EV_TITLE), cx, titleY, U(36) * pulse, RGBA8(255, 226, 150), 1, 1, 1, show);
		// 新職名を画面中央に超大きく
		float nameSz = min(U(92.f), W * 0.12f) * pulse;
		m_r.HudText(ClassName(m_evoTo), cx, cy + U(48), nameSz, RGBA8(255, 246, 214), 1, 1, 1, show);
		wchar_t line[180];
		swprintf_s(line, L"%s    %s  →  %s", nm, m_evoFrom >= 0 ? ClassName(m_evoFrom) : L"", ClassName(m_evoTo));
		m_r.HudText(line, cx, H * 0.84f, U(24), RGBA8(240, 232, 255), 1, 0, 1, show);
		m_r.HudText(TacHidClass(m_evoTo) ? TT(TX_HID_LINE) : LangPick14(L"職が進化した！", L"Job evolved!", L"Classe évoluée !", L"Classe evoluta!", L"¡Clase evolucionada!", L"직업이 진화했다!", L"职业进化了！", L"تطور الصف!", L"Класс эволюционировал!", L"Beruf entwickelt!", L"Classe evoluiu!", L"Klasse geëvolueerd!", L"Klasa ewoluowała!", L"Sınıf evrildi!"),
			cx, H * 0.90f, U(18), RGBA8(255, 210, 140), 1, 0, 1, show * 0.9f);
	}
}

int Game::NextJobPending(int from) const
{
	int cap = RosterCap();
	if (from < 0) from = 0;
	for (int i = from; i < cap; i++)
		if (m_save.roster[i].used && m_save.roster[i].jobDone == 0 && m_save.roster[i].lv >= PromoteLevel(1)) return i;
	return -1;
}
void Game::BeginJobRedo()
{
	int who = NextJobPending(0);
	if (who < 0) { m_jobRedo = 0; return; }
	m_jobWho = who;
	m_jobStep = 0;
	m_jobN = JobStepsForLevel(m_save.roster[who].lv);
	m_jobSkipAll = 0;
	m_jobSel = -1;
	for (int i = 0; i < 12; i++) m_jobPath[i] = -1;
	m_jobRedo = 2;
	m_screen = SC_EVOLVE;
	m_focusId = ID_JOB_OPT0;
	for (int i = 0; i < Renderer::PORTRAIT_N; i++) m_portraitWant[i] = (i < MAX_ROSTER) ? i + 1 : 0;
}
bool Game::BeginJobForce()
{
	int cap = RosterCap();
	int who = -1, at = -1;
	for (int i = 0; i < cap; i++) {
		int s = JobWrongStep(m_save.roster[i]);
		if (s >= 0) { who = i; at = s; break; }
	}
	if (who < 0) { m_jobForce = 0; m_jobForceAt = 0; return false; }
	const CharData& c = m_save.roster[who];
	m_jobForce = 1;
	m_jobForceAt = at;
	m_jobWho = who;
	m_jobStep = at;
	m_jobN = JobStepsForLevel(c.lv);
	if (m_jobN < at + 1) m_jobN = at + 1;
	if (m_jobN > 12) m_jobN = 12;
	if (m_jobStep >= m_jobN) m_jobStep = m_jobN - 1;
	if (m_jobStep < 0) m_jobStep = 0;
	m_jobSkipAll = 0;
	m_jobSel = -1;
	for (int i = 0; i < 12; i++) m_jobPath[i] = -1;
	for (int i = 0; i < m_jobStep && i < 12; i++) {
		if (c.jobPath[i] < 0) break;
		m_jobPath[i] = c.jobPath[i];
	}
	m_jobRedo = 2;
	m_screen = SC_EVOLVE;
	m_shop = 0;
	ShopSerHide();
	m_codex = 0;
	m_slotUi = 0;
	m_showHelp = FALSE;
	m_focusId = ID_JOB_OPT0;
	for (int i = 0; i < Renderer::PORTRAIT_N; i++) m_portraitWant[i] = (i < MAX_ROSTER) ? i + 1 : 0;
	return true;
}
void Game::FinishJobSkip()
{
	if (m_jobForce) return;
	if (m_jobSkipAll) {
		int cap = RosterCap();
		for (int i = 0; i < cap; i++) if (m_save.roster[i].used && m_save.roster[i].jobDone == 0) m_save.roster[i].jobDone = 1;
		m_jobRedo = 0;
		Persist();
		EnterBase();
		return;
	}
	if (m_jobWho >= 0 && m_jobWho < MAX_ROSTER && m_save.roster[m_jobWho].used) m_save.roster[m_jobWho].jobDone = 1;
	Persist();
	int nxt = NextJobPending(m_jobWho + 1);
	if (nxt < 0) { m_jobRedo = 0; EnterBase(); return; }
	m_jobWho = nxt;
	m_jobStep = 0;
	m_jobN = JobStepsForLevel(m_save.roster[nxt].lv);
	m_jobSel = -1;
	for (int i = 0; i < 12; i++) m_jobPath[i] = -1;
	m_jobRedo = 2;
	m_screen = SC_EVOLVE;
}
void Game::ApplyJobPick(int cls)
{
	if (m_jobWho < 0 || m_jobWho >= MAX_ROSTER) return;
	CharData& c = m_save.roster[m_jobWho];
	if (!c.used || m_jobStep < 0 || m_jobStep >= 12) return;
	if (m_jobStep > 0 && m_jobPath[0] >= 0 && JobLineFar(m_jobPath[0], cls)) return;
	m_jobPath[m_jobStep] = cls;
	for (int i = m_jobStep + 1; i < 12; i++) m_jobPath[i] = -1;
	m_jobSel = -1;
	if (m_jobStep + 1 < m_jobN) { m_jobStep++; return; }
	CommitJobRedo(m_jobStep + 1);
}
void Game::CommitJobRedo(int n)
{
	if (m_jobWho < 0 || m_jobWho >= MAX_ROSTER) return;
	CharData& c = m_save.roster[m_jobWho];
	if (!c.used) return;
	if (n < 1) n = 1;
	if (n > 12) n = 12;
	JobRebook(c, m_jobPath, n);
	JobRefitGear(c, m_save);
	if (m_jobForce) {
		c.trialFrom = -1;
		c.trialLv = 0;
		c.jobDone = 1;
	}
	AddBanner(c.name, ClassName(c.cls), RGBA8(255, 226, 150), 1, 2.2f, MSG_DEPTH);
	Persist();
	if (m_jobForce) {
		m_jobForce = 0;
		m_jobForceAt = 0;
		EnterBase();
		return;
	}
	int nxt = NextJobPending(m_jobWho + 1);
	if (nxt < 0) {
		m_jobRedo = 0;
		AddBanner(TT(TX_JOB_DONE), L"", RGBA8(255, 226, 120), 1, 2.4f, MSG_DEPTH);
		EnterBase();
		return;
	}
	m_jobWho = nxt;
	m_jobStep = 0;
	m_jobN = JobStepsForLevel(m_save.roster[nxt].lv);
	m_jobSel = -1;
	for (int i = 0; i < 12; i++) m_jobPath[i] = -1;
}
void Game::DrawJobGate()
{
	float w = min(U(640.f), (float)m_w - U(40));
	float h = U(280);
	float x = ((float)m_w - w) * .5f;
	float y = ((float)m_h - h) * .5f;
	Panel(x, y, w, h);
	m_r.HudTextBox(TT(TX_JOB_BUG), x + U(24), y + U(28), w - U(48), U(80), U(20), RGBA8(255, 226, 150));
	if (m_jobRedo == 3) {
		m_r.HudTextBox(TT(TX_JOB_SKIP_Q), x + U(24), y + U(120), w - U(48), U(48), U(16), RGBA8(255, 180, 160));
		if (Btn(ID_JOB_YES, x + U(40), y + h - U(64), U(200), U(40), TT(TX_PT_YES), TRUE, FALSE, U(16), RGBA8(150, 48, 40, 240))) { FinishJobSkip(); return; }
		if (Btn(ID_JOB_NO, x + w - U(240), y + h - U(64), U(200), U(40), TT(TX_PT_NO))) { m_jobRedo = 1; return; }
		return;
	}
	if (Btn(ID_JOB_GO, x + U(40), y + h - U(64), U(220), U(40), TT(TX_JOB_GO), TRUE, FALSE, U(16), RGBA8(60, 110, 170, 240))) { BeginJobRedo(); return; }
	if (Btn(ID_JOB_SKIP, x + w - U(260), y + h - U(64), U(220), U(40), TT(TX_JOB_SKIP))) { m_jobSkipAll = 1; m_jobRedo = 3; }
}
void Game::DrawJobRedo()
{
	if (m_jobRedo == 3 && m_jobSkipAll && !m_jobForce) { DrawJobGate(); return; }
	if (m_jobWho < 0 || m_jobWho >= RosterCap() || !m_save.roster[m_jobWho].used
		|| (!m_jobForce && m_save.roster[m_jobWho].jobDone != 0)) {
		if (m_jobForce) {
			if (!BeginJobForce()) { m_jobRedo = 0; EnterBase(); }
			return;
		}
		int nxt = NextJobPending(0);
		if (nxt < 0) { m_jobRedo = 0; EnterBase(); return; }
		m_jobWho = nxt;
		m_jobStep = 0;
		m_jobN = JobStepsForLevel(m_save.roster[nxt].lv);
		m_jobSel = -1;
		for (int i = 0; i < 12; i++) m_jobPath[i] = -1;
	}
	const CharData& c = m_save.roster[m_jobWho];
	int ord = 0, total = 0;
	int cap = RosterCap();
	int jobGate = PromoteLevel(1);
	for (int i = 0; i < cap; i++) {
		BOOL hit = m_jobForce ? (JobWrongStep(m_save.roster[i]) >= 0)
			: (m_save.roster[i].used && m_save.roster[i].jobDone == 0 && m_save.roster[i].lv >= jobGate);
		if (!hit) continue;
		total++;
		if (i <= m_jobWho) ord++;
	}
	float w = min(U(720.f), (float)m_w - U(28));
	float h = min(U(640.f), (float)m_h - U(28));
	float x = ((float)m_w - w) * .5f;
	float y = ((float)m_h - h) * .5f;
	if (m_jobRedo == 3) {
		if (m_jobForce) m_jobRedo = 2;
		else {
		Panel(x, y, w, h);
		m_r.HudTextBox(TT(TX_JOB_SKIP_Q), x + U(28), y + h * .35f, w - U(56), U(64), U(18), RGBA8(255, 190, 170));
		if (Btn(ID_JOB_YES, x + U(48), y + h - U(72), U(220), U(42), TT(TX_PT_YES), TRUE, FALSE, U(16), RGBA8(150, 48, 40, 240))) { FinishJobSkip(); return; }
		if (Btn(ID_JOB_NO, x + w - U(268), y + h - U(72), U(220), U(42), TT(TX_PT_NO))) m_jobRedo = 2;
		return;
		}
	}
	x = U(16);
	y = U(16);
	w = (float)m_w - U(32);
	h = (float)m_h - U(32);
	Panel(x, y, w, h);
	wchar_t head[128];
	swprintf_s(head, L"%s   %d / %d", c.name, ord, total);
	m_r.HudText(head, x + U(88), y + U(28), U(18), RGBA8(255, 255, 255), 0, 1);
	DrawPortrait(RosterPortrait(m_jobWho), x + U(16), y + U(14), U(64), RGBA8(200, 170, 110));
	wchar_t now[128];
	swprintf_s(now, L"%s  %s  Lv%s", TT(TX_JOB_NOW), ClassName(c.cls), TacNumU64(CharTrueLv(c)));
	m_r.HudText(now, x + w - U(20), y + U(26), U(14), RGBA8(220, 210, 170), 2, 0);
	BOOL strUp = c.stat[S_STR] >= c.stat[S_MAG];
	BOOL hpUp = c.stat[S_HP] >= c.stat[S_MP];
	static const int kNowStat[] = { S_STR, S_MAG, S_DEF, S_RES, S_HP, S_MP };
	float kspan = (w - U(120)) / 6.f;
	float ky0 = y + U(50);
	for (int i = 0; i < 6; i++) {
		int st = kNowStat[i];
		wchar_t bit[32];
		swprintf_s(bit, L"%s %d", TT(StatNameTx(st)), c.stat[st]);
		DWORD col = RGBA8(168, 168, 176);
		if (st == S_STR || st == S_DEF) col = strUp ? RGBA8(255, 196, 130) : RGBA8(150, 150, 158);
		else if (st == S_MAG || st == S_RES) col = strUp ? RGBA8(150, 150, 158) : RGBA8(160, 200, 255);
		else if (st == S_HP) col = hpUp ? RGBA8(230, 230, 230) : RGBA8(150, 150, 158);
		else if (st == S_MP) col = hpUp ? RGBA8(150, 150, 158) : RGBA8(170, 210, 230);
		m_r.HudText(bit, x + U(88) + kspan * (float)i, ky0, U(15), col, 0, 1);
	}
	wchar_t ask[360];
	if (m_jobForce) {
		wchar_t stepAsk[180];
		swprintf_s(stepAsk, TT(TX_JOB_FORCE_ASK), m_jobStep + 1);
		swprintf_s(ask, L"%s\n%s", TT(TX_JOB_FORCE), stepAsk);
	} else wcscpy_s(ask, m_jobStep == 0 ? TT(TX_JOB_ASK1) : TT(TX_JOB_ASKN));
	float askH = m_jobForce ? U(72) : U(40);
	m_r.HudTextBox(ask, x + U(20), y + U(78), w - U(40), askH, U(15), RGBA8(255, 226, 150));
	wchar_t chain[320];
	chain[0] = 0;
	for (int i = 0; i < m_jobStep && i < 12; i++) {
		if (m_jobPath[i] < 0) break;
		wchar_t bit[72];
		swprintf_s(bit, TT(TX_JOB_NTH), i + 1, ClassName(m_jobPath[i]));
		if (i) wcscat_s(chain, L" → ");
		wcscat_s(chain, bit);
	}
	float chainY = y + U(82) + askH;
	if (chain[0]) m_r.HudTextBox(chain, x + U(20), chainY, w - U(40), U(32), U(13), RGBA8(210, 220, 230));
	int opt[8], no = 0;
	if (m_jobStep <= 0) {
		static const int base[6] = { C_SOLDIER, C_FIGHTER, C_ARCHER, C_THIEF, C_MAGE, C_CLERIC };
		for (int i = 0; i < 6; i++) opt[no++] = base[i];
	} else {
		EvoOption raw[4];
		int nr = EvoOptions(m_jobPath[m_jobStep - 1], raw);
		int root = m_jobPath[0];
		for (int k = 0; k < nr && no < 8; k++) {
			int t = raw[k].target;
			if (t < 0) continue;
			if (root >= 0 && JobLineFar(root, t)) continue;
			opt[no++] = t;
		}
	}
	BOOL selOk = FALSE;
	for (int k = 0; k < no; k++) if (opt[k] == m_jobSel) selOk = TRUE;
	if (!selOk) m_jobSel = -1;
	float leftW = min(U(860.f), w * .62f);
	float top = chainY + U(40);
	float bot = y + h - U(64);
	float avail = bot - top;
	float rowH = no > 0 ? avail / (float)no : U(72);
	if (rowH > U(92)) rowH = U(92);
	if (rowH < U(52)) rowH = U(52);
	float bw = min(U(210.f), leftW * .28f);
	float ty = top;
	for (int k = 0; k < no; k++) {
		BOOL on = opt[k] == m_jobSel;
		if (Btn(ID_JOB_OPT0 + k, x + U(16), ty, bw, rowH - U(6), ClassName(opt[k]), TRUE, on, U(15))) m_jobSel = opt[k];
		int pth[12], pn = 0;
		for (int i = 0; i < m_jobStep && i < 12; i++) {
			if (m_jobPath[i] < 0) break;
			pth[pn++] = m_jobPath[i];
		}
		if (pn < 12) pth[pn++] = opt[k];
		CharData pv = c;
		JobProject(pv, pth, pn, 1);
		float dx = x + U(24) + bw;
		float dw = leftW - bw - U(36);
		float statH = U(18);
		float descH = rowH - U(8) - statH;
		if (descH < U(18)) { descH = rowH - U(8); statH = 0; }
		m_r.HudTextBox(ClassBlurb(opt[k]), dx, ty + U(2), dw, descH, U(13), on ? RGBA8(255, 236, 210) : RGBA8(214, 216, 222));
		if (statH > 0) {
			wchar_t sa[24], sb[24], sc2[24], sd[24];
			swprintf_s(sa, L"%s %d", TT(TX_ST_STR), pv.stat[S_STR]);
			swprintf_s(sb, L"%s %d", TT(TX_ST_MAG), pv.stat[S_MAG]);
			swprintf_s(sc2, L"%s %d", TT(TX_ST_HP), pv.stat[S_HP]);
			swprintf_s(sd, L"%s %d", TT(TX_ST_MP), pv.stat[S_MP]);
			float kw = max(U(40.f), dw / 4.f);
			float ky = ty + U(4) + descH;
			DWORD scol = pv.stat[S_STR] >= pv.stat[S_MAG] ? RGBA8(255, 186, 120) : RGBA8(170, 170, 180);
			DWORD mcol = pv.stat[S_MAG] > pv.stat[S_STR] ? RGBA8(160, 196, 255) : RGBA8(170, 170, 180);
			m_r.HudText(sa, dx, ky, U(13), scol, 0, 1);
			m_r.HudText(sb, dx + kw, ky, U(13), mcol, 0, 1);
			m_r.HudText(sc2, dx + kw * 2.f, ky, U(13), RGBA8(230, 230, 230), 0, 1);
			m_r.HudText(sd, dx + kw * 3.f, ky, U(13), RGBA8(190, 220, 230), 0, 1);
		}
		ty += rowH;
	}
	float rx = x + leftW + U(8);
	float rw = w - leftW - U(28);
	CharData shown = c;
	CharData arrived = c;
	int have = 0;
	int pre[12];
	for (int i = 0; i < m_jobStep && i < 12; i++) {
		if (m_jobPath[i] < 0) break;
		pre[have++] = m_jobPath[i];
	}
	if (m_jobSel >= 0) {
		int pth[12], pn = have;
		for (int i = 0; i < have; i++) pth[i] = pre[i];
		pth[pn++] = m_jobSel;
		shown = c;
		JobProject(shown, pth, pn, 1);
		if (have > 0) {
			arrived = c;
			JobProject(arrived, pre, have, 1);
		} else {
			arrived = shown;
			const ClassDef& b = ClassInfo(m_jobSel);
			for (int s = 0; s < S_COUNT; s++) arrived.stat[s] = b.base[s];
			if (c.gender == 1) {
				arrived.stat[S_AGI] += 1;
				arrived.stat[S_RES] += 1;
				arrived.stat[S_STR] = max(1, arrived.stat[S_STR] - 1);
			}
		}
	} else if (have > 0) {
		shown = c;
		JobProject(shown, pre, have, 1);
	}
	wchar_t title[128];
	if (m_jobSel >= 0) swprintf_s(title, L"%s  %s  Lv%d", TT(TX_JOB_PRE), ClassName(shown.cls), shown.lv);
	else swprintf_s(title, L"%s  %s  Lv%d", TT(TX_JOB_NOW), ClassName(shown.cls), shown.lv);
	m_r.HudText(title, rx, top, U(15), RGBA8(255, 226, 150), 0, 1);
	int gains[S_COUNT];
	const int* gp = NULL;
	if (m_jobSel >= 0) {
		for (int s = 0; s < S_COUNT; s++) gains[s] = shown.stat[s] - arrived.stat[s];
		gp = gains;
	}
	float used = DrawStatLines(shown, rx, top + U(24), rw, gp, -1, -1);
	float briefTop = top + U(28) + used;
	float briefH = bot - briefTop - U(8);
	if (briefH > U(48) && (m_jobSel >= 0 || have > 0 || m_jobStep == 0)) {
		wchar_t brief[1024];
		EvoBrief(shown.cls, brief, 1024);
		m_r.HudTextBox(brief, rx, briefTop, rw, briefH, U(13), RGBA8(220, 220, 226));
	}
	if (no == 0 && m_jobStep > 0) {
		if (Btn(ID_JOB_GO, x + U(16), ty, leftW - U(24), U(40), TT(TX_JOB_GO), TRUE, FALSE, U(16))) {
			CommitJobRedo(m_jobStep);
			return;
		}
	}
	BOOL canBack = !(m_jobForce && m_jobStep <= m_jobForceAt);
	if (canBack && Btn(ID_JOB_BACK, x + U(16), y + h - U(52), U(150), U(36), TT(TX_CR_BACK))) {
		if (m_jobStep > 0) {
			m_jobStep--;
			m_jobSel = m_jobPath[m_jobStep];
			for (int i = m_jobStep; i < 12; i++) m_jobPath[i] = -1;
		} else { m_jobRedo = 1; m_screen = SC_BASE; }
		return;
	}
	if (Btn(ID_JOB_NEXT, x + w * .5f - U(110), y + h - U(52), U(220), U(40), TT(TX_JOB_NEXT), m_jobSel >= 0, FALSE, U(16), RGBA8(60, 110, 170, 240))) {
		ApplyJobPick(m_jobSel);
		return;
	}
	if (!m_jobForce && Btn(ID_JOB_SKIP, x + w - U(180), y + h - U(52), U(160), U(36), TT(TX_JOB_SKIP))) { m_jobSkipAll = 0; m_jobRedo = 3; }
}

void Game::DrawEvolveUi()
{
	if (m_jobRedo == 2 || m_jobRedo == 3) { DrawJobRedo(); return; }
	if (m_evoCut) { DrawEvoCut(); return; }
	float x = U(20), y = U(20), w = (float)m_w - U(40), h = (float)m_h - U(40);
	Panel(x, y, w, h);
	float colW = (w - U(60)) / 3.f;
	float c0 = x + U(20), c1 = c0 + colW + U(10), c2 = c1 + colW + U(10);
	float top = y + U(56);
	float rowH = U(52);
	if (m_evMain >= 0) {
		const CharData& held = m_save.roster[m_evMain];
		if (!held.used || (!EvoMainEligible(held) && !EvoTrialOpen(held))) {
			m_evMain = -1;
			m_evTarget = -1;
			m_evPartner[0] = m_evPartner[1] = -1;
			m_evPick = 0;
		}
	}
	BOOL hidFace = FALSE;
	if (m_evMain >= 0) {
		const CharData& held = m_save.roster[m_evMain];
		int from = EvoTrialOpen(held) ? held.trialFrom : held.cls;
		hidFace = TacHidClass(held.cls) || TacHidClass(from);
		if (!hidFace) {
			EvoOption peek[4];
			int pn = EvoOptions(from, peek, 1);
			for (int k = 0; k < pn; k++) if (TacHidClass(peek[k].target)) hidFace = TRUE;
		}
	}
	m_r.HudText(hidFace ? TT(TX_HID_TITLE) : TT(TX_EV_TITLE), x + U(20), y + U(26), U(22), RGBA8(255, 226, 150), 0, 1);
	m_r.HudText(TT(TX_EV_HINT_MAIN), x + w - U(20), y + U(26), U(13), RGBA8(210, 210, 220), 2, 0);
	// 1列目: 本体
	m_r.HudText(hidFace ? TT(TX_HID_WHO) : TT(TX_EV_MAIN), c0, top + U(8), U(16), RGBA8(255, 226, 150), 0, 1);
	int mains[MAX_ROSTER];
	int nElig = 0;
	for (int i = 0; i < MAX_ROSTER; i++) {
		const CharData& c = m_save.roster[i];
		if (!c.used || (!EvoMainEligible(c) && !EvoTrialOpen(c))) continue;
		if (!EvoTrialOpen(c)) {
			EvoOption opt[4];
			if (EvoOptions(c.cls, opt, 1) == 0) continue;
		}
		mains[nElig++] = i;
	}
	float listTop = top + U(24);
	float listBot = y + h - U(70);
	int fitMain = (int)((listBot - listTop) / rowH);
	if (fitMain < 1) fitMain = 1;
	int mainPages = nElig > 0 ? (nElig + fitMain - 1) / fitMain : 1;
	if (mainPages > 1) {
		listBot = y + h - U(112);
		fitMain = (int)((listBot - listTop) / rowH);
		if (fitMain < 1) fitMain = 1;
		mainPages = (nElig + fitMain - 1) / fitMain;
		if (mainPages < 1) mainPages = 1;
	}
	if (m_evJump && m_evMain >= 0) {
		int at = -1;
		for (int i = 0; i < nElig; i++) if (mains[i] == m_evMain) at = i;
		if (at >= 0) m_evMainPage = at / fitMain;
		m_evJump = 0;
	}
	if (m_evMainPage >= mainPages) m_evMainPage = mainPages - 1;
	if (m_evMainPage < 0) m_evMainPage = 0;
	m_evMainPages = mainPages;
	float ry = listTop;
	for (int k = m_evMainPage * fitMain; k < nElig && k < (m_evMainPage + 1) * fitMain; k++) {
		int i = mains[k];
		const CharData& c = m_save.roster[i];
		wchar_t l[160];
		swprintf_s(l, L"%s  %s %s%s", c.name, ClassName(c.cls), TT(TX_MISC_LV), TacNumU64(CharTrueLv(c)));
		if (Btn(ID_EV_MAIN0 + i, c0 + rowH, ry, colW - rowH, rowH - U(6), l, TRUE, m_evMain == i, U(14))) {
			m_evMain = i; m_evTarget = -1; m_evPartner[0] = m_evPartner[1] = -1; m_evPick = 1; m_evPartPage = 0;
		}
		DrawPortrait(RosterPortrait(i), c0, ry, rowH - U(6), RGBA8(150, 130, 90));
		ry += rowH;
	}
	if (!nElig) m_r.HudTextBox(TT(TX_EV_NONE_ELIGIBLE), c0, top + U(30), colW, U(80), U(15), RGBA8(200, 200, 200));
	if (mainPages > 1) {
		float pageY = y + h - U(108);
		wchar_t pg[32];
		swprintf_s(pg, L"%d / %d", m_evMainPage + 1, mainPages);
		m_r.HudText(pg, c0 + colW * .5f, pageY + U(16), U(14), RGBA8(230, 230, 236), 1, 1);
		if (Btn(ID_EV_MAIN_PREV, c0, pageY, U(52), U(32), L"◀")) m_evMainPage = (m_evMainPage + mainPages - 1) % mainPages;
		if (Btn(ID_EV_MAIN_NEXT, c0 + colW - U(52), pageY, U(52), U(32), L"▶")) m_evMainPage = (m_evMainPage + 1) % mainPages;
	}
	// 2列目: 進化先
	if (m_evMain >= 0) {
		const CharData& mc = m_save.roster[m_evMain];
		BOOL trial = EvoTrialOpen(mc);
		wchar_t head[96];
		if (trial) swprintf_s(head, L"%s  Lv%d", TT(TX_EV_TRIAL), mc.trialLv + 3);
		else wcscpy_s(head, hidFace ? TT(TX_HID_INTO) : TT(TX_EV_TARGET));
		m_r.HudText(head, c1, top + U(8), U(16), RGBA8(255, 226, 150), 0, 1);
		wchar_t path[640];
		JobPathText(mc, path, 640);
		if (path[0]) wcscat_s(path, L" →");
		float pathH = U(44);
		if (path[0]) m_r.HudTextBox(path, c1, top + U(28), colW, pathH, U(13), RGBA8(210, 220, 235));
		int tgt[5];
		int nt = 0;
		int stayCls = (trial && mc.cls >= 0) ? mc.cls : -1;
		wchar_t stayLb[96];
		stayLb[0] = 0;
		if (stayCls >= 0) swprintf_s(stayLb, L"%s(%s)", TT(TX_EV_REVERT), ClassName(mc.cls));
		EvoOption opt[4];
		int no = EvoOptions(trial ? mc.trialFrom : mc.cls, opt, 1);
		for (int k = 0; k < no && nt < 4; k++) {
			if (trial && opt[k].target == mc.cls) continue;
			tgt[nt++] = opt[k].target;
		}
		if (m_evTarget >= 0) {
			BOOL still = stayCls >= 0 && m_evTarget == stayCls;
			for (int k = 0; k < nt; k++) if (tgt[k] == m_evTarget) still = TRUE;
			if (!still) {
				m_evTarget = -1;
				m_evPartner[0] = m_evPartner[1] = -1;
				m_evPick = 1;
			}
		}
		int need = EvoPartnersNeeded(mc);
		int step = JobPathCount(mc);
		if (step < 1) step = max(1, ClassInfo(mc.cls).tier);
		static const int gtx[G_COUNT] = { TX_G_MELEE, TX_G_SWIFT, TX_G_MAGIC, TX_G_HOLY };
		float ty = top + U(28) + (path[0] ? pathH + U(6) : 0.f);
		float foot = y + h - U(62);
		int nTgtRows = nt + (stayCls >= 0 ? 1 : 0);
		float tgtExtra = (need > 0 && !trial) ? U(18) : 0.f;
		float previewReserve = (m_evTarget >= 0) ? U(190) : U(16);
		float tgtRowH = rowH;
		if (nTgtRows > 0) {
			float maxPer = ((foot - previewReserve - ty) - nt * tgtExtra) / (float)nTgtRows;
			if (maxPer < tgtRowH) tgtRowH = Clampf(maxPer, U(34.f), rowH);
		}
		for (int k = 0; k < nt; k++) {
			const ClassDef& cd = ClassInfo(tgt[k]);
			wchar_t nth[96], l[160];
			// 次職番号は対象の職段(tier)を正とする。JobPathCount は履歴が伸びると過大になり 10次職・12次職 等の誤表示を招く。
			int nthNo = cd.tier >= 1 ? cd.tier : step + 1;
			swprintf_s(nth, TT(TX_JOB_NTH), nthNo, ClassName(tgt[k]));
			swprintf_s(l, L"%s   %s", nth, TT(gtx[Clampi(cd.group, 0, G_COUNT - 1)]));
			if (Btn(ID_EV_TGT0 + k, c1, ty, colW, tgtRowH - U(5), l, TRUE, m_evTarget == tgt[k], min(U(16.f), tgtRowH * 0.34f))) {
				m_evTarget = tgt[k]; m_evPartner[0] = m_evPartner[1] = -1; m_evPick = 2;
			}
			if (m_mouseSeen && Hit(c1, ty, colW, tgtRowH - U(5)) && m_evTarget != tgt[k])
				DrawHoverNote(m_r, c1, ty, colW, tgtRowH - U(5), m_ui, m_w, m_h, ClassBlurb(tgt[k]));
			if (need > 0 && !trial) {
				wchar_t g[96];
				int ng = -1;
				for (int t = 0; t < no; t++) if (opt[t].target == tgt[k]) ng = opt[t].needGroup;
				swprintf_s(g, L"%s: %s", TT(TX_EV_NEED_GROUP), ng < 0 ? TT(TX_EV_ANY) : TT(gtx[ng]));
				m_r.HudText(g, c1 + U(8), ty + tgtRowH, FitTextPx(g, colW - U(16), U(12), 0), RGBA8(200, 200, 210), 0, 0);
				ty += tgtRowH + tgtExtra;
			} else ty += tgtRowH;
		}
		if (stayCls >= 0) {
			if (Btn(ID_EV_TGT0 + 4, c1, ty, colW, tgtRowH - U(5), stayLb, TRUE, m_evTarget == stayCls, min(U(15.f), tgtRowH * 0.32f))) {
				m_evTarget = stayCls; m_evPartner[0] = m_evPartner[1] = -1; m_evPick = 2;
			}
			ty += tgtRowH;
		}
		if (m_evTarget >= 0) {
			wchar_t brief[1024];
			EvoBrief(m_evTarget, brief, 1024);
			const float statNeed = U(22) + U(20) * 5.f + U(6);
			float blurbAvail = foot - statNeed - (ty + U(10));
			float blurbH = Clampf(blurbAvail, U(36.f), U(132.f));
			m_r.HudTextBox(brief, c1, ty + U(4), colW, blurbH, min(U(14.f), max(U(11.f), blurbH * 0.24f)), RGBA8(226, 226, 232));
			ty += blurbH + U(6);
			if (ty + U(60) <= foot + U(4)) {
				m_r.HudText(TT(TX_EV_PREVIEW), c1, ty + U(8), U(14), RGBA8(255, 226, 150), 0, 1);
				CharData pv = mc;
				CharData ps[2];
				int n = 0;
				for (int kk = 0; kk < 2; kk++) if (m_evPartner[kk] >= 0) ps[n++] = m_save.roster[m_evPartner[kk]];
				if (trial && m_evTarget == mc.cls) { /* この職のまま。能力は動かさない */ }
				else if (trial) EvoRetrain(pv, m_evTarget);
				else EvoApply(pv, m_evTarget, ps, n);
				int gains[S_COUNT];
				for (int s = 0; s < S_COUNT; s++) gains[s] = pv.stat[s] - mc.stat[s];
				DrawStatLines(pv, c1, ty + U(22), colW, gains, -1, -1);
			}
		}
		if (m_evTarget >= 0 && EvoPartnersNeeded(mc) <= 0) {
			m_btnSfx = -2;
			const wchar_t* doLb = (stayCls >= 0 && m_evTarget == stayCls && stayLb[0]) ? stayLb : (TacHidClass(m_evTarget) ? TT(TX_HID_DO) : TT(TX_EV_DO));
			if (Btn(ID_EV_DO, c1, y + h - U(56), colW * .72f, U(40), doLb, TRUE, FALSE, U(18), RGBA8(150, 90, 200, 240))) { DoEvolve(); return; }
		}
	}
	// 3列目: 素材（必要なときだけ）
	if (m_evMain >= 0 && m_evTarget >= 0 && EvoPartnersNeeded(m_save.roster[m_evMain]) > 0) {
		const CharData& mc = m_save.roster[m_evMain];
		int need = EvoPartnersNeeded(mc);
		int needGroup = -1;
		EvoOption opt[4];
		int no = EvoOptions(mc.cls, opt, 1);
		for (int k = 0; k < no; k++) if (opt[k].target == m_evTarget) needGroup = opt[k].needGroup;
		int needLv = ClassInfo(mc.cls).tier >= 2 ? 15 : 5;
		wchar_t hdr[96];
		int nRoster = 0;
		for (int i = 0; i < MAX_ROSTER; i++) if (m_save.roster[i].used && i != m_evMain) nRoster++;
		swprintf_s(hdr, L"%s (%d)  %d", TT(TX_EV_PARTNER), need, nRoster);
		m_r.HudText(hdr, c2, top + U(8), U(16), RGBA8(255, 226, 150), 0, 1);
		m_r.HudTextBox(TT(TX_EV_HINT_PARTNER), c2, top + U(22), colW, U(36), U(12), RGBA8(255, 190, 170));
		int parts[MAX_ROSTER];
		BYTE partOk[MAX_ROSTER];
		int nPart = 0;
		for (int pass = 0; pass < 2; pass++) {
			for (int i = 0; i < MAX_ROSTER; i++) {
				const CharData& c = m_save.roster[i];
				if (!c.used || i == m_evMain) continue;
				BOOL okLv = EvoPartnerEligible(mc, c);
				if (pass == 0 && !okLv) continue;
				if (pass == 1 && okLv) continue;
				parts[nPart] = i;
				partOk[nPart] = okLv ? 1 : 0;
				nPart++;
			}
		}
		float py0 = top + U(62);
		float pageY = y + h - U(148);
		float listBot = pageY - U(6);
		int fit = (int)((listBot - py0) / rowH);
		if (fit < 1) fit = 1;
		int pages = nPart > 0 ? (nPart + fit - 1) / fit : 1;
		if (pages < 1) pages = 1;
		if (m_evPartPage >= pages) m_evPartPage = pages - 1;
		if (m_evPartPage < 0) m_evPartPage = 0;
		m_evPartPages = pages;
		float py = py0;
		for (int k = m_evPartPage * fit; k < nPart && k < (m_evPartPage + 1) * fit; k++) {
			int i = parts[k];
			const CharData& c = m_save.roster[i];
			BOOL can = partOk[k] != 0;
			BOOL picked = can && (m_evPartner[0] == i || m_evPartner[1] == i);
			wchar_t l[160];
			if (can) swprintf_s(l, L"%s  %s %s%s", c.name, ClassName(c.cls), TT(TX_MISC_LV), TacNumU64(CharTrueLv(c)));
			else swprintf_s(l, L"%s  %s %s%s  (%s%d)", c.name, ClassName(c.cls), TT(TX_MISC_LV), TacNumU64(CharTrueLv(c)), TT(TX_MISC_LV), needLv);
			if (Btn(ID_EV_PART0 + i, c2 + rowH, py, colW - rowH, rowH - U(6), l, can, picked, U(14))) {
				if (picked) { if (m_evPartner[0] == i) m_evPartner[0] = -1; if (m_evPartner[1] == i) m_evPartner[1] = -1; }
				else {
					if (m_evPartner[0] < 0) m_evPartner[0] = i;
					else if (need > 1 && m_evPartner[1] < 0) m_evPartner[1] = i;
					else m_evPartner[need - 1] = i;
				}
			}
			DrawPortrait(RosterPortrait(i), c2, py, rowH - U(6), can ? RGBA8(150, 130, 90) : RGBA8(80, 80, 88));
			py += rowH;
		}
		{
			wchar_t pg[32];
			swprintf_s(pg, L"%d / %d", m_evPartPage + 1, pages);
			m_r.HudText(pg, c2 + colW * .5f, pageY + U(16), U(14), RGBA8(230, 230, 236), 1, 1);
			if (Btn(ID_EV_PART_PREV, c2, pageY, U(52), U(32), L"◀", pages > 1)) m_evPartPage = (m_evPartPage + pages - 1) % pages;
			if (Btn(ID_EV_PART_NEXT, c2 + colW - U(52), pageY, U(52), U(32), L"▶", pages > 1)) m_evPartPage = (m_evPartPage + 1) % pages;
		}
		CharData ps[2];
		int n = 0;
		for (int k = 0; k < need; k++) if (m_evPartner[k] >= 0) ps[n++] = m_save.roster[m_evPartner[k]];
		BOOL ok = n >= need && EvoGroupSatisfied(needGroup, ps, n);
		if (n >= need && !ok) m_r.HudText(TT(TX_EV_NEED_GROUP), c2 + colW * .5f, y + h - U(72), FitTextPx(TT(TX_EV_NEED_GROUP), colW, U(13), 1), RGBA8(255, 150, 140), 1, 1);
		m_btnSfx = -2;
		float backX = x + w - U(160) - U(20);
		float doW = min(colW * .6f, max(U(92.f), backX - U(10) - c2));
		if (Btn(ID_EV_DO, c2, y + h - U(56), doW, U(40), TacHidClass(m_evTarget) ? TT(TX_HID_DO) : TT(TX_EV_DO), ok, FALSE, U(18), RGBA8(150, 90, 200, 240))) { DoEvolve(); return; }
	} else m_evPartPages = 1;
	if (Btn(ID_EV_BACK, x + w - U(160) - U(20), y + h - U(56), U(160), U(40), TT(TX_CR_BACK))) {
		if (m_evFromParty) { m_evFromParty = 0; EnterParty(); return; }
		EnterBase();
		return;
	}
}

// ============================================================ 結果
void Game::DrawResultUi()
{
	float w = min((float)m_w - U(40), U(900)), h = min((float)m_h - U(40), U(560));
	float x = (m_w - w) * .5f, y = (m_h - h) * .5f;
	Panel(x, y, w, h);
	m_r.HudText(TT(m_victory ? TX_RS_STAGECLEAR : TX_BT_DEFEAT), x + w * .5f, y + U(34), U(30), m_victory ? RGBA8(255, 226, 120) : RGBA8(200, 160, 200), 1, 1);
	wchar_t st[64];
	StageCaption(m_battleStage, st, 64);
	m_r.HudText(st, x + w * .5f, y + U(66), U(15), RGBA8(220, 220, 230), 1, 0);
	float rowH = min(U(76), (h - U(170)) / max(1, m_resultN));
	float ry = y + U(90);
	for (int i = 0; i < m_resultN; i++) {
		int r = m_resultRoster[i];
		if (r < 0 || !m_save.roster[r].used) continue;
		const CharData& c = m_save.roster[r];
		float portSz = max(U(16.f), rowH - U(6));
		DrawPortrait(RosterPortrait(r), x + U(30), ry + (rowH - portSz) * .5f, portSz, RGBA8(120, 160, 255));
		float nmX = x + U(30) + portSz + U(8);
		float nmMaxW = U(156);
		float nmFs = min(U(17.f), max(U(10.f), rowH * 0.34f));
		float clsFs = min(U(13.f), max(U(9.f), rowH * 0.25f));
		m_r.HudText(c.name, nmX, ry + rowH * .27f, FitTextPx(c.name, nmMaxW, nmFs, 1), RGBA8(255, 255, 255), 0, 1);
		m_r.HudText(ClassName(c.cls), nmX, ry + rowH * .68f, FitTextPx(ClassName(c.cls), nmMaxW, clsFs, 0), RGBA8(255, 226, 150), 0, 0);
		wchar_t l[160];
		unsigned __int64 tlv; int showExp, need, left;
		CharExpView(c, tlv, showExp, need, left);
		if (c.lv > m_resultLv0[i]) swprintf_s(l, L"%s %s → %s", TT(TX_MISC_LV), TacNum(m_resultLv0[i]), TacNumU64(tlv));
		else swprintf_s(l, L"%s %s", TT(TX_MISC_LV), TacNumU64(tlv));
		float nameEnd = nmX + nmMaxW + U(6);
		float lvW = max(40.f, x + w * .62f - nameEnd);
		float lvFs = min(U(16.f), max(U(10.f), rowH * 0.32f));
		float expFs = min(U(13.f), max(U(9.f), rowH * 0.25f));
		m_r.HudText(l, nameEnd + lvW * .5f, ry + rowH * .28f, FitTextPx(l, lvW, lvFs, 1), c.lv > m_resultLv0[i] ? RGBA8(140, 255, 150) : RGBA8(230, 230, 230), 1, 1);
		swprintf_s(l, L"%s +%s  %s %s", TT(TX_BT_EXP), TacNum(m_resultExp[i]), TT(TX_EXP_LEFT), TacNum(left));
		m_r.HudText(l, nameEnd + lvW * .5f, ry + rowH * .68f, FitTextPx(l, lvW, expFs, 0), RGBA8(200, 220, 255), 1, 0);
		Bar(x + w * .66f, ry + rowH * .38f, w * .28f, min(U(10.f), max(4.f, rowH * .24f)), need > 0 ? showExp / (float)need : 1.f, RGBA8(120, 200, 255), RGBA8(60, 120, 220));
		ry += rowH;
	}
	float by = y + h - U(60);
	float gap = U(12);
	BOOL canFight = PartyCount() > 0;
	int play = StagePlayMax(m_save.stageCleared);
	int nBtn = 2;
	if (m_victory && m_battleStage < play) nBtn = 3;
	float bw = min(U(200), (w - gap * (float)(nBtn - 1) - U(24)) / (float)nBtn);
	if (bw < U(120)) bw = U(120);
	float bx = x + (w - ((float)nBtn * bw + (float)(nBtn - 1) * gap)) * .5f;
	if (m_victory) {
		if (m_battleStage < play) {
			if (Btn(ID_RS_NEXT, bx, by, bw, U(42), TT(TX_BT_NEXT), canFight, FALSE, U(17), RGBA8(170, 60, 50, 240))) {
				m_save.stageSel = Clampi(m_battleStage + 1, 1, play);
				StartBattle(m_save.stageSel);
				return;
			}
			bx += bw + gap;
		}
		if (Btn(ID_RS_LOOP, bx, by, bw, U(42), TT(TX_BT_LOOP), canFight, FALSE, U(17), RGBA8(170, 60, 50, 240))) {
			m_save.stageSel = m_battleStage;
			StartBattle(m_battleStage);
			return;
		}
		bx += bw + gap;
	} else {
		if (Btn(ID_RS_RETRY, bx, by, bw, U(42), TT(TX_BT_RETRY), canFight, FALSE, U(17), RGBA8(170, 60, 50, 240))) {
			StartBattle(m_battleStage);
			return;
		}
		bx += bw + gap;
	}
	if (Btn(ID_RS_BASE, bx, by, bw, U(42), TT(TX_BT_TOBASE), TRUE, FALSE, U(17))) {
		EnterBase();
		return;
	}
}

} // namespace otac
