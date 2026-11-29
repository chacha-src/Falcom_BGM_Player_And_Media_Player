#include "stdafx.h"
#include "OmakeTacticsAudio.h"
#include "OmakeTacticsData.h"
#include "resource.h"
#include "oggDlg.h"
#include "Soft3DTexRes.h"
#include <vorbis/vorbisfile.h>
#ifndef FLAC__NO_DLL
#define FLAC__NO_DLL
#endif
#include "flac/stream_decoder.h"
#include <dsound.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// 効果音は短い MML（最大3パート）を YM2203 相当の 4op FM と SSG で鳴らす。Ogg は使わない。
// 音色は場面ごと。ベル・金管・打撃・属性・斬撃を分け、同じ上昇アルペジオを使い回さない。

extern COggDlg* og;
extern int plf;
extern int ps;

enum { TAC_RATE_CD = 44100, TAC_RATE_OGG = 48000, TAC_RATE_HI = 96000, TAC_VOICES = 12, MIX_MAX = TAC_RATE_HI * 4 };
// 効果音を焼く標本化。迷路・レースの YmMmlRender は呼ぶあいだだけ 44100 に戻す。
static int s_renderHz = TAC_RATE_CD;
static int TacRenderHz() { return s_renderHz >= 8000 ? s_renderHz : TAC_RATE_CD; }
#define TAC_RATE TacRenderHz()

// 効果音の波形は起動時に一度切る。曲ごとに malloc しない。終了で巻き戻す。
// 96kHz で焼き直しても収まるよう、44.1kHz のときより広く取る。
static unsigned char g_pcm[96 * 1024 * 1024];
static size_t g_pcmUsed = 0;
static float g_mixL[MIX_MAX];
static float g_mixR[MIX_MAX];
static void* PcmBump(size_t n)
{
	size_t o = (g_pcmUsed + 15) & ~(size_t)15;
	if (n > sizeof(g_pcm) || o > sizeof(g_pcm) - n) return NULL;
	g_pcmUsed = o + n;
	return g_pcm + o;
}
static void PcmRewind() { g_pcmUsed = 0; }

struct TacMem {
	const unsigned char* p;
	size_t n, o;
};
struct TacClip {
	short* pcm;
	int n;
	int rate;
	short* play;
	int playN;
};
struct TacVoice {
	LPDIRECTSOUNDBUFFER buf;
	int frames;
};

static LPDIRECTSOUND8 s_ds;
static LPDIRECTSOUNDBUFFER s_buf;
static DWORD s_bytes;
static DWORD s_write;
static int s_started;
static TacClip s_clip[TS_N];
static TacVoice s_voice[TAC_VOICES];
static OggVorbis_File s_vf;
static int s_bgm;
static int s_bgmCh;
static int s_bgmRate;
static ogg_int64_t s_loopA;
static ogg_int64_t s_loopB;
static short s_bpcm[8192];
static int s_bhave;
static int s_bpos;
static int s_bCurL, s_bCurR, s_bNextL, s_bNextR;
static float s_bFrac;
static int s_bPrimed;
static int s_pausedMain;
static DWORD s_cursorAt;
static DWORD s_hoverAt;
static int s_bgmPct = 6;
static int s_sePct = 8;
static wchar_t s_bgmPath[MAX_PATH];
static int s_bgmScene = -1;
static int s_bgmFade;
static float s_tempo = 1.f;
static float s_tempoGoal = 1.f;
static int s_bgmOut = 0;
static int s_bgmOutTotal = 0;
static CRITICAL_SECTION s_cs;
static LONG s_csInit;
static HANDLE s_th;
static volatile LONG s_run;
static int s_sfxHz = TAC_RATE_CD;
static int s_builtHz = 0;
static int s_outHz = TAC_RATE_OGG;
static int s_outBits = 16;
static int s_frameBytes = 4;
static HWND s_hwnd = NULL;
static FILE* s_ff = NULL;
static FLAC__StreamDecoder* s_fdec = NULL;
static int s_flacOn = 0;
static int s_fxor = 0;
static int s_fch = 2;
static int s_fbits = 16;
static long long s_fTotal = 0;
static __int64 s_fEndByte = -1;
static int s_fHasLoopTag = 0;
static int s_fpcm[65536 * 2];
static int s_fhave = 0;
static int s_fpos = 0;
static long long s_fAt = 0;

static void TacCsInit()
{
	if (s_csInit == 2) return;
	if (InterlockedCompareExchange(&s_csInit, 1, 0) == 0) {
		InitializeCriticalSection(&s_cs);
		InterlockedExchange(&s_csInit, 2);
	} else {
		while (s_csInit != 2) Sleep(0);
	}
}

struct TacLock {
	TacLock() { TacCsInit(); EnterCriticalSection(&s_cs); }
	~TacLock() { LeaveCriticalSection(&s_cs); }
};

static int SeDb(int pct)
{
	if (pct <= 0) return -10000;
	if (pct >= 10) return 0;
	int db = (int)(4000.f * log10f(pct / 10.f));
	if (db < -10000) db = -10000;
	return db;
}

void TacAudioSetVol(int bgm, int se)
{
	TacLock lk;
	if (bgm < 0) bgm = 0;
	if (bgm > 10) bgm = 10;
	if (se < 0) se = 0;
	if (se > 10) se = 10;
	s_bgmPct = bgm;
	s_sePct = se;
	int db = SeDb(se);
	for (int i = 0; i < TAC_VOICES; i++) if (s_voice[i].buf) s_voice[i].buf->SetVolume(db);
}

static const float kGain[TS_N] = {
	0.42f, 0.37f, 0.33f, 0.23f, 0.36f,
	0.48f, 0.49f, 0.18f, 0.31f, 0.39f,
	0.46f, 1.05f, 1.08f, 0.20f, 0.51f,
	0.40f, 0.61f, 0.64f, 0.58f, 0.81f,
	0.32f, 0.50f, 0.50f, 0.31f, 0.60f,
	0.43f, 0.54f, 0.40f, 0.31f, 0.72f,
	0.36f, 1.11f,
	0.59f, 0.58f, 0.47f, 0.62f, 0.48f, 0.39f, 0.55f, 0.49f,
	0.47f, 0.49f, 0.49f,
	0.32f, 0.44f, 0.26f, 0.18f, 0.56f,
	0.62f,
	0.85f, 0.98f, 0.97f, 0.83f, 0.73f, 0.89f, 0.73f, 0.82f,
	0.77f, 0.70f, 0.95f,
	0.88f, 0.99f,
	0.45f, 0.21f,
	0.63f, 0.60f, 0.42f, 0.44f, 1.03f, 1.10f, 0.42f,
	0.68f, 0.64f, 0.58f,
	0.62f, 0.73f, 0.39f, 0.35f, 0.57f,
	0.60f,
	0.34f,
	0.30f, 0.32f, 0.30f,
	0.86f, 0.80f, 0.90f, 0.88f, 0.78f, 0.88f, 0.82f, 0.84f, 0.76f, 0.92f, 0.68f, 0.74f,
	1.06f, 0.98f, 1.10f, 1.02f, 0.92f, 1.04f, 0.96f, 1.00f, 0.90f, 1.08f, 0.76f, 0.86f,
	0.80f, 0.76f, 0.84f, 0.80f, 0.74f, 0.82f, 0.78f, 0.80f, 0.72f, 0.84f, 0.64f, 0.70f
};

static size_t TacRead(void* dst, size_t sz, size_t nm, void* h)
{
	TacMem* m = (TacMem*)h;
	size_t want = sz * nm;
	size_t left = m->n > m->o ? m->n - m->o : 0;
	if (want > left) want = left;
	if (want) memcpy(dst, m->p + m->o, want);
	m->o += want;
	return sz ? want / sz : 0;
}
static int TacSeek(void* h, ogg_int64_t off, int whence)
{
	TacMem* m = (TacMem*)h;
	ogg_int64_t n = (ogg_int64_t)m->o;
	if (whence == SEEK_CUR) n += off;
	else if (whence == SEEK_END) n = (ogg_int64_t)m->n + off;
	else n = off;
	if (n < 0 || n >(ogg_int64_t)m->n) return -1;
	m->o = (size_t)n;
	return 0;
}
static int TacCloseMem(void*) { return 0; }
static long TacTell(void* h) { return (long)((TacMem*)h)->o; }

static ov_callbacks TacMemCb()
{
	ov_callbacks c;
	c.read_func = TacRead;
	c.seek_func = TacSeek;
	c.close_func = TacCloseMem;
	c.tell_func = TacTell;
	return c;
}

static int TacDecodeMem(const unsigned char* p, size_t n, TacClip& out)
{
	out.pcm = NULL; out.n = 0; out.rate = TAC_RATE;
	if (!p || n < 16) return 0;
	TacMem mem = { p, n, 0 };
	OggVorbis_File vf;
	ov_callbacks cb = TacMemCb();
	if (ov_open_callbacks(&mem, &vf, NULL, 0, cb) < 0) return 0;
	vorbis_info* vi = ov_info(&vf, -1);
	int ch = vi ? vi->channels : 1;
	int rate = vi ? (int)vi->rate : TAC_RATE;
	if (ch < 1) ch = 1;
	if (rate < 8000) rate = TAC_RATE;
	ogg_int64_t tot = ov_pcm_total(&vf, -1);
	if (tot < 1 || tot > TAC_RATE * 30) { ov_clear(&vf); return 0; }
	int frames = (int)tot;
	short* buf = (short*)PcmBump((size_t)frames * (size_t)ch * sizeof(short));
	if (!buf) { ov_clear(&vf); return 0; }
	int got = 0;
	int bs = 0;
	int cap = frames * ch;
	while (got < cap) {
		long r = ov_read(&vf, (char*)(buf + got), (cap - got) * (int)sizeof(short), 0, 2, 1, &bs);
		if (r <= 0) break;
		got += (int)(r / (int)sizeof(short));
	}
	ov_clear(&vf);
	if (got < 1) return 0;
	if (ch > 1) {
		int n = got / ch;
		for (int i = 0; i < n; i++) {
			int s = 0;
			for (int c = 0; c < ch; c++) s += buf[i * ch + c];
			buf[i] = (short)(s / ch);
		}
		got = n;
	}
	out.pcm = buf;
	out.n = got;
	out.rate = rate;
	return 1;
}

static void TacBake(int id);

// YM2203 相当。FM は 4 オペレータ、SSG は矩形とノイズ。コーラスと残響は足さない。
// kind: 0=FM 1=矩形 2=ノイズ 3=矩形+ノイズ。sweep は音の長さで動く半音。下げは頭で速く落ちる。
// 減衰は指数。FM は dec 秒で頭の約 2% まで落ち、離した後は rel で消える。
// mdec は変調の時間変化（秒）。正は明るさが引き、負は立ち上がる。mfl はその下限。
// SSG の sus<0 は山なりの包絡（風切り用）。SSG の dec>=0.015 は減衰の時定数。ノイズの粗さは音程に従う。
// @0 ベル @1 エレピ @2 笛 @3 打撃 @4 金管 @5 金属 @6 矩形 @7 ノイズ
// @8 木琴 @9 ハープ @10 炎 @11 氷 @12 雷 @13 聖 @14 闇 @15 地 @16 毒
// @17 斬 @18 突 @19 殴 @20 弓 @21 硬貨 @22 盾 @23 細矩形
// @24 低い衝撃 @25 パッド @26 鉄琴 @27 風切りノイズ @28 持続ノイズ
// @29 撥弦 @30 合唱 @31 太鼓 @32 鈴 @33 弦楽 @34 木の打音 @35 クリック
// 起動時に全音を焼くので sinf は表引きに替える。4096 点の線形補間で FM の濁りは聞こえない。
static float FmSin(float cyc)
{
	static float tab[4097];
	static int ready = 0;
	if (!ready) {
		for (int i = 0; i <= 4096; i++) tab[i] = sinf((float)i * (6.2831853f / 4096.f));
		ready = 1;
	}
	float x = cyc - (float)(int)cyc;
	if (x < 0.f) x += 1.f;
	float f = x * 4096.f;
	int i = (int)f;
	if (i > 4095) i = 4095;
	float w = f - (float)i;
	return tab[i] + (tab[i + 1] - tab[i]) * w;
}
struct FmVoice {
	float mul[4];
	float lvl[4];
	int alg;
	float fb;
	float atk, dec, sus, rel;
	int kind;
	float duty;
	float sweep;
	float nz;
	int nper;
	float mdec;
	float mfl;
};
static const FmVoice kFmVoice[] = {
	{ { 1.4f, 1.f, 2.f, 3.f }, { 0.60f, 0.80f, 0.25f, 0.12f }, 3, 0.04f, 0.001f, 0.40f, 0.f, 0.70f, 0, 0.50f, 0.f, 0.f, 0, 0.20f, 0.20f },
	{ { 1.f, 1.f, 14.f, 1.f }, { 0.28f, 0.85f, 0.12f, 0.65f }, 1, 0.05f, 0.002f, 0.60f, 0.10f, 0.30f, 0, 0.50f, 0.f, 0.f, 0, 0.05f, 0.25f },
	{ { 1.f, 1.f, 2.f, 1.f }, { 0.08f, 0.80f, 0.05f, 0.35f }, 1, 0.f, 0.025f, 0.20f, 0.75f, 0.12f, 0, 0.50f, 0.f, 0.12f, 2, -0.06f, 0.40f },
	{ { 0.5f, 1.f, 1.f, 1.f }, { 0.55f, 0.50f, 0.15f, 0.90f }, 0, 0.30f, 0.001f, 0.16f, 0.f, 0.14f, 0, 0.50f, -7.f, 0.30f, 8, 0.02f, 0.10f },
	{ { 1.f, 1.f, 1.f, 1.006f }, { 0.45f, 0.85f, 0.30f, 0.80f }, 1, 0.30f, 0.018f, 0.25f, 0.75f, 0.09f, 0, 0.50f, 0.f, 0.f, 0, -0.035f, 0.30f },
	{ { 7.1f, 1.f, 2.4f, 3.97f }, { 0.55f, 0.60f, 0.35f, 0.30f }, 3, 0.20f, 0.001f, 0.30f, 0.f, 0.35f, 0, 0.50f, 0.f, 0.10f, 2, 0.05f, 0.25f },
	{ { 1.f, 1.f, 1.f, 1.f }, { 0.f, 0.f, 0.f, 0.f }, 0, 0.f, 0.001f, 0.02f, 0.85f, 0.03f, 1, 0.50f, 0.f, 0.f, 0, 0.f, 0.f },
	{ { 1.f, 1.f, 1.f, 1.f }, { 0.f, 0.f, 0.f, 0.f }, 0, 0.f, 0.001f, 0.04f, 0.08f, 0.03f, 2, 0.50f, 0.f, 0.f, 16, 0.f, 0.f },
	{ { 3.5f, 1.f, 1.f, 4.f }, { 0.40f, 0.90f, 0.f, 0.10f }, 1, 0.f, 0.001f, 0.22f, 0.f, 0.18f, 0, 0.50f, 0.f, 0.f, 0, 0.015f, 0.05f },
	{ { 1.f, 1.f, 2.f, 1.003f }, { 0.22f, 0.90f, 0.08f, 0.45f }, 1, 0.04f, 0.002f, 0.70f, 0.f, 0.35f, 0, 0.50f, 0.f, 0.f, 0, 0.05f, 0.10f },
	{ { 1.f, 1.f, 2.f, 3.f }, { 0.75f, 0.55f, 0.40f, 0.60f }, 3, 0.85f, 0.006f, 0.30f, 0.30f, 0.14f, 0, 0.50f, 3.f, 0.50f, 3, 0.20f, 0.45f },
	{ { 6.99f, 1.f, 3.01f, 5.03f }, { 0.32f, 0.70f, 0.30f, 0.25f }, 3, 0.02f, 0.001f, 0.45f, 0.f, 0.35f, 0, 0.50f, 0.f, 0.f, 0, 0.10f, 0.35f },
	{ { 1.f, 1.f, 1.f, 1.f }, { 0.f, 0.f, 0.f, 0.f }, 0, 0.f, 0.001f, 0.06f, 0.10f, 0.04f, 3, 0.28f, -10.f, 0.f, 2, 0.f, 0.f },
	{ { 2.f, 1.f, 1.f, 1.006f }, { 0.20f, 0.75f, 0.08f, 0.60f }, 1, 0.03f, 0.030f, 0.35f, 0.60f, 0.35f, 0, 0.50f, 0.f, 0.f, 0, -0.08f, 0.45f },
	{ { 1.5f, 1.f, 0.5f, 1.f }, { 0.45f, 0.65f, 0.30f, 0.60f }, 0, 0.45f, 0.010f, 0.30f, 0.45f, 0.20f, 0, 0.50f, -5.f, 0.10f, 12, 0.20f, 0.55f },
	{ { 0.5f, 1.f, 1.f, 1.f }, { 0.75f, 0.85f, 0.20f, 0.45f }, 0, 0.25f, 0.001f, 0.30f, 0.10f, 0.16f, 0, 0.50f, -9.f, 0.45f, 14, 0.05f, 0.20f },
	{ { 1.f, 1.f, 2.02f, 1.f }, { 0.18f, 0.80f, 0.35f, 0.55f }, 1, 0.10f, 0.004f, 0.10f, 0.30f, 0.06f, 0, 0.50f, 5.f, 0.04f, 18, 0.03f, 0.30f },
	{ { 1.f, 1.f, 2.f, 1.f }, { 0.40f, 0.50f, 0.25f, 0.60f }, 1, 0.45f, 0.001f, 0.09f, 0.f, 0.10f, 0, 0.50f, -12.f, 0.45f, 3, 0.02f, 0.20f },
	{ { 3.f, 1.f, 1.f, 1.f }, { 0.45f, 0.80f, 0.10f, 0.30f }, 0, 0.10f, 0.001f, 0.06f, 0.f, 0.07f, 0, 0.50f, 3.f, 0.30f, 2, 0.015f, 0.10f },
	{ { 0.5f, 1.f, 1.f, 1.f }, { 0.80f, 0.90f, 0.15f, 0.30f }, 0, 0.35f, 0.001f, 0.09f, 0.f, 0.12f, 0, 0.50f, -6.f, 0.40f, 7, 0.015f, 0.10f },
	{ { 1.f, 1.f, 3.f, 1.f }, { 0.20f, 0.85f, 0.22f, 0.40f }, 1, 0.08f, 0.001f, 0.20f, 0.f, 0.16f, 0, 0.50f, -3.f, 0.05f, 1, 0.03f, 0.10f },
	{ { 5.f, 1.f, 2.f, 3.f }, { 0.30f, 0.80f, 0.22f, 0.22f }, 3, 0.05f, 0.001f, 0.30f, 0.f, 0.25f, 0, 0.50f, 0.f, 0.f, 0, 0.05f, 0.20f },
	{ { 1.f, 1.f, 2.76f, 5.4f }, { 0.65f, 0.70f, 0.40f, 0.30f }, 3, 0.20f, 0.001f, 0.25f, 0.f, 0.25f, 0, 0.50f, 0.f, 0.22f, 2, 0.04f, 0.20f },
	{ { 1.f, 1.f, 1.f, 1.f }, { 0.f, 0.f, 0.f, 0.f }, 0, 0.f, 0.001f, 0.05f, 0.25f, 0.03f, 1, 0.22f, 0.f, 0.f, 0, 0.f, 0.f },
	{ { 1.f, 1.f, 1.f, 1.f }, { 0.30f, 0.40f, 0.25f, 1.00f }, 0, 0.12f, 0.001f, 0.40f, 0.f, 0.32f, 0, 0.50f, -14.f, 0.30f, 10, 0.03f, 0.10f },
	{ { 1.f, 1.f, 2.f, 1.004f }, { 0.12f, 0.62f, 0.10f, 0.55f }, 1, 0.04f, 0.060f, 0.40f, 0.70f, 0.35f, 0, 0.50f, 0.f, 0.f, 0, 0.f, 0.f },
	{ { 3.5f, 1.f, 2.76f, 5.4f }, { 0.18f, 0.75f, 0.20f, 0.10f }, 3, 0.02f, 0.001f, 0.80f, 0.f, 0.50f, 0, 0.50f, 0.f, 0.f, 0, 0.15f, 0.20f },
	{ { 1.f, 1.f, 1.f, 1.f }, { 0.f, 0.f, 0.f, 0.f }, 0, 0.f, 0.001f, 0.02f, -1.f, 0.02f, 2, 0.50f, 0.f, 0.f, 6, 0.f, 0.f },
	{ { 1.f, 1.f, 1.f, 1.f }, { 0.f, 0.f, 0.f, 0.f }, 0, 0.f, 0.001f, 0.02f, 0.90f, 0.10f, 2, 0.50f, 0.f, 0.f, 12, 0.f, 0.f },
	{ { 1.f, 1.f, 3.f, 1.f }, { 0.35f, 0.90f, 0.15f, 0.30f }, 1, 0.10f, 0.001f, 0.35f, 0.f, 0.15f, 0, 0.50f, 0.f, 0.f, 0, 0.025f, 0.05f },
	{ { 1.f, 1.006f, 2.f, 3.02f }, { 0.55f, 0.50f, 0.25f, 0.12f }, 2, 0.f, 0.080f, 0.30f, 0.80f, 0.35f, 0, 0.50f, 0.f, 0.f, 0, 0.f, 0.f },
	{ { 0.5f, 1.f, 1.f, 1.f }, { 0.50f, 0.60f, 0.20f, 1.00f }, 0, 0.15f, 0.001f, 0.28f, 0.f, 0.25f, 0, 0.50f, -5.f, 0.22f, 12, 0.02f, 0.10f },
	{ { 8.f, 1.f, 6.3f, 9.7f }, { 0.45f, 0.55f, 0.35f, 0.30f }, 3, 0.10f, 0.001f, 0.15f, 0.f, 0.10f, 0, 0.50f, 0.f, 0.12f, 1, 0.03f, 0.20f },
	{ { 1.f, 1.f, 1.f, 1.004f }, { 0.35f, 0.80f, 0.25f, 0.70f }, 1, 0.55f, 0.090f, 0.30f, 0.85f, 0.30f, 0, 0.50f, 0.f, 0.f, 0, -0.10f, 0.50f },
	{ { 1.5f, 1.f, 3.2f, 1.f }, { 0.30f, 0.85f, 0.20f, 0.40f }, 1, 0.10f, 0.001f, 0.05f, 0.f, 0.06f, 0, 0.50f, -2.f, 0.08f, 2, 0.01f, 0.10f },
	{ { 4.f, 1.f, 1.f, 2.f }, { 0.25f, 0.80f, 0.f, 0.20f }, 1, 0.f, 0.0005f, 0.02f, 0.f, 0.015f, 0, 0.50f, 0.f, 0.f, 0, 0.005f, 0.10f },
};
enum { TAC_FM_N = (int)(sizeof(kFmVoice) / sizeof(kFmVoice[0])) };
struct MmlEv { int t0; int n; float hz; int voice; float vol; int pan; int ssg; int bend; float sweep; };

static void FmNoise(unsigned& noise, int& clk, int per)
{
	if (per < 1) per = 1;
	if (++clk < per) return;
	clk = 0;
	unsigned bit = ((noise >> 0) ^ (noise >> 3)) & 1u;
	noise = (noise >> 1) | (bit << 16);
}
static void FmAdd(float* L, float* R, int total, const MmlEv& ev, unsigned& noise)
{
	int vi = ev.voice;
	if (vi < 0 || vi >= TAC_FM_N) vi = 0;
	const FmVoice& v = kFmVoice[vi];
	float rel = v.rel > 0.01f ? v.rel : 0.04f;
	int n = ev.n + (int)(rel * (float)TAC_RATE);
	if (ev.t0 >= total) return;
	if (ev.t0 + n > total) n = total - ev.t0;
	float g = ev.vol;
	// 2パート目は左、3パート目は右。1パートの音は中央のまま。
	float bend = (float)ev.pan * 0.08f;
	if (bend > 0.40f) bend = 0.40f;
	if (bend < -0.40f) bend = -0.40f;
	float gL = g * (1.f - (bend > 0.f ? bend : 0.f));
	float gR = g * (1.f + (bend < 0.f ? bend : 0.f));
	float dur = (float)ev.n / (float)TAC_RATE;
	if (dur < 0.01f) dur = 0.01f;
	float sweep = ev.bend ? ev.sweep : v.sweep;
	if (v.kind != 0) {
		float sq = 0.f;
		int nclk = 0;
		float duty = v.duty;
		if (duty < 0.08f) duty = 0.08f;
		if (duty > 0.5f) duty = 0.5f;
		float tau = v.dec >= 0.015f ? v.dec : dur * 0.38f;
		if (tau < 0.010f) tau = 0.010f;
		int nDur = ev.n > 0 ? ev.n : 1;
		int nRel = (int)(rel * (float)TAC_RATE);
		if (nRel < 1) nRel = 1;
		int nAtk = (int)(0.002f * (float)TAC_RATE);
		if (nAtk < 1) nAtk = 1;
		const float tauK = expf(-1.f / (tau * (float)TAC_RATE));
		const float relK = expf(-3.f / (float)nRel);
		float tauEnv = 1.f;
		float relEnv = 1.f;
		float curHz = ev.hz;
		float hzMul = 1.f, hzAcc = 1.f;
		if (sweep != 0.f) {
			const double c = (double)sweep / 12.0;
			const double invN = 1.0 / (double)nDur;
			if (sweep > 0.f) {
				hzMul = (float)pow(2.0, c * invN);
			} else {
				const double invN2 = invN * invN;
				hzMul = (float)pow(2.0, c * (2.0 * (double)nDur - 1.0) * invN2);
				hzAcc = (float)pow(2.0, -2.0 * c * invN2);
			}
		}
		for (int i = 0; i < n; i++) {
			float hz = curHz;
			if (i < nDur && sweep != 0.f) {
				curHz *= hzMul;
				hzMul *= hzAcc;
			}
			float env;
			if (v.sus < 0.f) {
				float u = (float)i / (float)nDur;
				env = i < nDur ? FmSin(0.5f * sqrtf(u > 1.f ? 1.f : u)) : 0.f;
			} else if (v.sus >= 0.45f) {
				env = i < nAtk ? (float)i / (float)nAtk : 1.f;
			} else if (i < nAtk) {
				env = (float)i / (float)nAtk;
			} else {
				env = tauEnv;
				if (i < nDur) tauEnv *= tauK;
			}
			if (i >= nDur + nRel) env = 0.f;
			else if (i >= nDur) {
				float r = (float)(i - nDur) / (float)nRel;
				env *= relEnv * (1.f - r);
				relEnv *= relK;
			}
			if (env <= 0.001f) continue;
			float s = 0.f;
			if (v.kind == 1 || v.kind == 3) {
				sq += hz / (float)TAC_RATE;
				if (sq >= 1.f) sq -= 1.f;
				s += (sq < duty ? 0.48f : -0.48f);
			}
			if (v.kind == 2 || v.kind == 3) {
				float fp = (float)(v.nper > 0 ? v.nper : 8) * 261.63f / (hz > 1.f ? hz : 1.f);
				int per = (int)(fp + 0.5f);
				if (per < 1) per = 1;
				if (per > 96) per = 96;
				FmNoise(noise, nclk, per);
				s += (noise & 1u) ? 0.32f : -0.32f;
			}
			s *= env;
			L[ev.t0 + i] += s * gL;
			R[ev.t0 + i] += s * gR;
		}
		return;
	}
	float ph[4] = { 0, 0, 0, 0 };
	float fb = 0.f;
	int nclk = 0;
	// 包絡は毎サンプル掛け算で進める。起動時に全部焼くので expf を回さない。
	int nDur = ev.n;
	int nAt = (int)(v.atk * (float)TAC_RATE);
	if (nAt > nDur) nAt = nDur;
	int nRel = (int)(rel * (float)TAC_RATE);
	if (nRel < 1) nRel = 1;
	float dk = expf(-4.f / ((v.dec > 0.001f ? v.dec : 0.01f) * (float)TAC_RATE));
	float rk = expf(-3.f / (float)nRel);
	float mk = v.mdec != 0.f ? expf(-1.f / (fabsf(v.mdec) * (float)TAC_RATE)) : 1.f;
	float nk = expf(-1.f / ((0.012f + v.dec * 0.3f) * (float)TAC_RATE));
	float dx = 1.f, rx = 1.f, mx = 1.f, nx = 1.f, last = 0.f;
	float curHz = ev.hz;
	float hzMul = 1.f, hzAcc = 1.f;
	if (sweep != 0.f && nDur > 0) {
		const double c = (double)sweep / 12.0;
		const double invN = 1.0 / (double)nDur;
		if (sweep > 0.f) {
			hzMul = (float)pow(2.0, c * invN);
		} else {
			const double invN2 = invN * invN;
			hzMul = (float)pow(2.0, c * (2.0 * (double)nDur - 1.0) * invN2);
			hzAcc = (float)pow(2.0, -2.0 * c * invN2);
		}
	}
	for (int i = 0; i < n; i++) {
		float env;
		if (i < nAt) { env = (float)i / (float)nAt; last = env; }
		else if (i < nDur) { env = v.sus + (1.f - v.sus) * dx; dx *= dk; last = env; }
		else {
			env = last * rx * (1.f - (float)(i - nDur) / (float)nRel);
			rx *= rk;
		}
		float m = v.mdec > 0.f ? v.mfl + (1.f - v.mfl) * mx : (v.mdec < 0.f ? v.mfl + (1.f - v.mfl) * (1.f - mx) : 1.f);
		mx *= mk;
		float hz = curHz;
		if (i < nDur && sweep != 0.f) {
			curHz *= hzMul;
			hzMul *= hzAcc;
		}
		if (env <= 0.f) continue;
		float o0 = FmSin(ph[0] + fb * v.fb) * v.lvl[0];
		float o1, o2, o3, a;
		if (v.alg == 2) {
			o1 = FmSin(ph[1]) * v.lvl[1];
			o2 = FmSin(ph[2]) * v.lvl[2];
			o3 = FmSin(ph[3]) * v.lvl[3];
			a = (o0 + o1 + o2 + o3) * 0.30f;
		} else if (v.alg == 3) {
			float om = o0 * m;
			o1 = FmSin(ph[1] + om) * v.lvl[1];
			o2 = FmSin(ph[2] + om) * v.lvl[2];
			o3 = FmSin(ph[3] + om * 0.65f) * v.lvl[3];
			a = (o1 + o2 + o3) * 0.42f;
		} else if (v.alg == 1) {
			o1 = FmSin(ph[1] + o0 * m) * v.lvl[1];
			o2 = FmSin(ph[2]) * v.lvl[2];
			o3 = FmSin(ph[3] + o2 * m) * v.lvl[3];
			a = (o1 + o3) * 0.50f;
		} else {
			o1 = FmSin(ph[1] + o0 * m) * v.lvl[1];
			o2 = FmSin(ph[2] + o1 * m) * v.lvl[2];
			o3 = FmSin(ph[3] + o2 * m) * v.lvl[3];
			a = o3 * 0.92f;
		}
		ph[0] += hz * v.mul[0] / (float)TAC_RATE;
		ph[1] += hz * v.mul[1] / (float)TAC_RATE;
		ph[2] += hz * v.mul[2] / (float)TAC_RATE;
		ph[3] += hz * v.mul[3] / (float)TAC_RATE;
		fb = o0;
		if (v.nz > 0.001f) {
			int per = v.nper > 0 ? v.nper : 4;
			FmNoise(noise, nclk, per);
			a += ((noise & 1u) ? 0.36f : -0.36f) * v.nz * nx;
			nx *= nk;
		}
		float s = a * env;
		L[ev.t0 + i] += s * gL;
		R[ev.t0 + i] += s * gR;
	}
}
static int MmlSemi(char n)
{
	switch (n) {
	case 'c': return 0;
	case 'd': return 2;
	case 'e': return 4;
	case 'f': return 5;
	case 'g': return 7;
	case 'a': return 9;
	case 'b': return 11;
	default: return -1;
	}
}
static int MmlNum(const char* s, int& i, int fb)
{
	if (s[i] < '0' || s[i] > '9') return fb;
	int v = 0;
	while (s[i] >= '0' && s[i] <= '9') { v = v * 10 + (s[i] - '0'); i++; }
	return v > 0 ? v : fb;
}
static int MmlSamples(int tempo, int len, int dotted)
{
	if (len < 1) len = 8;
	if (tempo < 40) tempo = 40;
	double sec = (4.0 / (double)len) * (60.0 / (double)tempo);
	if (dotted) sec *= 1.5;
	int n = (int)(sec * (double)TAC_RATE);
	return n < 1 ? 1 : n;
}
static int MmlTrack(const char* s, int track, MmlEv* ev, int nEv, int cap)
{
	int tempo = 150, len = 16, oct = 4, voice = 1;
	int bend = 0;
	float sweep = 0.f;
	float vol = 0.55f;
	int cursor = 0;
	int chord = 0, chordAt = 0, chordEnd = 0;
	int pan = track == 1 ? -5 : (track == 2 ? 5 : 0);
	for (int i = 0; s[i];) {
		char c = s[i];
		if (c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '&') { i++; continue; }
		if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
		if (c == '[') { chord = 1; chordAt = cursor; chordEnd = cursor; i++; continue; }
		if (c == ']') {
			i++;
			int had = (s[i] >= '0' && s[i] <= '9');
			int ln = MmlNum(s, i, len);
			int dot = 0;
			if (s[i] == '.') { dot = 1; i++; }
			if (had) {
				int dur = MmlSamples(tempo, ln, dot);
				for (int k = nEv; k-- > 0;) {
					if (ev[k].t0 != chordAt) break;
					ev[k].n = dur;
				}
				cursor = chordAt + dur;
			} else cursor = chordEnd;
			chord = 0;
			continue;
		}
		if (c == 't') { i++; tempo = MmlNum(s, i, tempo); continue; }
		if (c == 'l') { i++; len = MmlNum(s, i, len); continue; }
		if (c == 'o') { i++; oct = MmlNum(s, i, oct); if (oct < 1) oct = 1; if (oct > 7) oct = 7; continue; }
		if (c == 'v') { i++; vol = (float)MmlNum(s, i, 12) / 15.f; if (vol > 1.f) vol = 1.f; continue; }
		if (c == '@') { i++; voice = MmlNum(s, i, voice); bend = 0; continue; }
		if (c == 's') {
			i++;
			int neg = 0;
			if (s[i] == '-') { neg = 1; i++; }
			int v = 0;
			while (s[i] >= '0' && s[i] <= '9') { v = v * 10 + (s[i] - '0'); i++; }
			sweep = (float)(neg ? -v : v);
			bend = 1;
			continue;
		}
		if (c == '>') { if (oct < 7) oct++; i++; continue; }
		if (c == '<') { if (oct > 1) oct--; i++; continue; }
		if (c == 'r' || c == 'p') {
			i++;
			int ln = MmlNum(s, i, len);
			int dot = 0;
			if (s[i] == '.') { dot = 1; i++; }
			int dur = MmlSamples(tempo, ln, dot);
			if (!chord) cursor += dur;
			continue;
		}
		int semi = MmlSemi(c);
		if (semi < 0) { i++; continue; }
		i++;
		if (s[i] == '+' || s[i] == '#') { semi++; i++; }
		else if (s[i] == '-') { semi--; i++; }
		int ln = MmlNum(s, i, len);
		int dot = 0;
		if (s[i] == '.') { dot = 1; i++; }
		int dur = MmlSamples(tempo, ln, dot);
		if (nEv < cap) {
			MmlEv& e = ev[nEv++];
			e.t0 = chord ? chordAt : cursor;
			e.n = dur;
			int midi = (oct + 1) * 12 + semi;
			e.hz = 440.f * powf(2.f, (midi - 69) / 12.f);
			if (voice < 0) voice = 0;
			if (voice >= TAC_FM_N) voice = TAC_FM_N - 1;
			e.voice = voice;
			e.vol = vol;
			e.pan = pan;
			e.ssg = kFmVoice[voice].kind;
			e.bend = bend;
			e.sweep = sweep;
		}
		if (chord) {
			int end = chordAt + dur;
			if (end > chordEnd) chordEnd = end;
		} else cursor += dur;
	}
	return nEv;
}
static short* MmlMix(const char* src, int& frames, float gain)
{
	MmlEv ev[64];
	int nEv = 0;
	int track = 0;
	const char* p = src ? src : "";
	while (*p && track < 3) {
		const char* bar = strchr(p, '|');
		int len = bar ? (int)(bar - p) : (int)strlen(p);
		char buf[320];
		if (len > 318) len = 318;
		memcpy(buf, p, (size_t)len);
		buf[len] = 0;
		nEv = MmlTrack(buf, track, ev, nEv, 64);
		if (!bar) break;
		p = bar + 1;
		track++;
	}
	int total = (int)(0.04f * TAC_RATE);
	for (int i = 0; i < nEv; i++) {
		float rel = kFmVoice[ev[i].voice].rel;
		int end = ev[i].t0 + ev[i].n + (int)((rel > 0.04f ? rel : 0.04f) * TAC_RATE) + 64;
		if (end > total) total = end;
	}
	if (total > MIX_MAX) total = MIX_MAX;
	if (total < 8) total = 8;
	memset(g_mixL, 0, (size_t)total * sizeof(float));
	memset(g_mixR, 0, (size_t)total * sizeof(float));
	short* dst = (short*)PcmBump((size_t)total * 2 * sizeof(short));
	if (!dst) { frames = 0; return NULL; }
	float* L = g_mixL;
	float* R = g_mixR;
	unsigned noise = 0x1FFFFu;
	for (int i = 0; i < nEv; i++) FmAdd(L, R, total, ev[i], noise);
	float pk = 0.05f;
	for (int i = 0; i < total; i++) {
		float a = fabsf(L[i]);
		float b = fabsf(R[i]);
		if (a > pk) pk = a;
		if (b > pk) pk = b;
	}
	if (gain < 0.22f) gain = 0.22f;
	if (gain > 1.60f) gain = 1.60f;
	float sc = (gain * 19000.f) / pk;
	// 打撃は尖りが強く、頭を揃えると中身が痩せる。12000 を超える分だけ柔らかく潰して 15500 に収める。
	const float knee = 12000.f, top = 15500.f;
	for (int i = 0; i < total; i++) {
		float l = L[i] * sc;
		float r = R[i] * sc;
		if (gain > 0.70f) {
			if (l > knee) l = knee + (top - knee) * tanhf((l - knee) / (top - knee));
			else if (l < -knee) l = -knee - (top - knee) * tanhf((-l - knee) / (top - knee));
			if (r > knee) r = knee + (top - knee) * tanhf((r - knee) / (top - knee));
			else if (r < -knee) r = -knee - (top - knee) * tanhf((-r - knee) / (top - knee));
		}
		if (l > 32767.f) l = 32767.f;
		if (l < -32768.f) l = -32768.f;
		if (r > 32767.f) r = 32767.f;
		if (r < -32768.f) r = -32768.f;
		dst[i * 2] = (short)l;
		dst[i * 2 + 1] = (short)r;
	}
	frames = total;
	return dst;
}
int YmMmlRender(const char* src, short* dst, int capFrames, float gain)
{
	int keep = s_renderHz;
	s_renderHz = TAC_RATE_CD;
	int frames = 0;
	short* p = MmlMix(src, frames, gain);
	s_renderHz = keep;
	if (!p || frames < 1 || !dst || capFrames < 1) return 0;
	if (frames > capFrames) frames = capFrames;
	memcpy(dst, p, (size_t)frames * 2 * sizeof(short));
	return frames;
}
static const char* const kMml[TS_N] = {
	// UI。カーソルは小さなクリック、決定は上がる二音、取消は下がる二音。どれも戦闘の音より奥に置く。
	"t240 l64 o5 v10 @35 a | t240 l64 o6 v4 @34 e",
	"t220 l32 o5 v10 @8 g >d16 | t220 l32 o6 v5 @32 r32 d16",
	"t220 l32 o5 v10 @8 d <a16 | t220 l32 o4 v5 @34 r32 a16",
	"t200 l32 o3 v10 @23 e- r64 e-16 | t200 l32 o2 v8 @6 a r64 a16",
	"t240 l32 o5 v6 @27 s12 c16 | t220 l32 o5 v9 @9 r64 c g >c",
	// 手番。味方は上がる四度、敵は同じ形を半音でずらして沈める。
	"t160 l16 o4 v12 @4 g8 >c4 | t160 l16 o4 v9 @4 e8 g4 | t160 l16 o3 v10 @31 c8 c4",
	"t150 l16 o3 v12 @4 d-8 c4 | t150 l16 o3 v9 @33 g8 g-4 | t150 l16 o2 v12 @31 g8 g4",
	"t240 l64 o3 v10 @31 s-4 a | t240 l64 o5 v4 @7 c",
	"t180 l16 o4 v11 @27 s14 a | t180 l32 o3 v6 @27 r64 s-6 a",
	"t220 l32 o3 v12 @20 b- | t200 l16 o5 v7 @27 r64 s-10 c",
	"t200 l32 o5 v9 @26 c e g >c | t140 l8 o4 v7 @25 s12 c4",
	"t200 l32 o3 v14 @19 c16 | t200 l32 o2 v12 @24 g16 | t240 l64 o5 v8 @7 c32",
	"t160 l16 o3 v14 @24 c8 | t200 l32 o3 v12 @17 g @5 >>c8 | t240 l64 o5 v10 @7 c r64 c16",
	"t200 l16 o5 v9 @27 s-14 c | t200 l32 o4 v5 @27 r32 s-8 c",
	"t180 l32 o5 v10 @9 c e g >c e | t140 l8 o5 v6 @25 [ce]4 | t200 l32 o5 v6 @32 r16 g >c",
	"t200 l32 o4 v10 @4 g >c e g8 | t200 l32 o6 v6 @26 r16 c e g | t160 l16 o4 v5 @33 [ce]4",
	// 撃破。打撃のあとに破裂ノイズが沈み、霧散する光が上へ抜ける。
	"t160 l16 o3 v14 @24 c8 | t160 l16 o4 v10 @28 s-12 c8 | t220 l32 o5 v7 r16 @26 g >c e g >c",
	// 勝利。勝利の曲がすぐ続くので、短い独自の句で締める。
	"t150 l16 o4 v12 @4 c8 g8 >c8 e8. d16 e4 | t150 l16 o3 v8 @33 [eg]4. [a>c]8. <[gb]16 [g>ce]4 | t150 l16 o2 v11 @31 c8 c8 c8 r8. g16 >c4",
	// 敗北。下がる笛に暗い和音を添え、二秒ほどで消える。
	"t120 l8 o4 v11 @2 e d c <b a4. | t120 l8 o3 v8 @33 [ace]4. [<b>eg+]8 [ace]4. | t120 l8 o2 v9 @31 a4. e8 a4.",
	"t220 l32 o5 v11 @26 c e g >c e g >c8 | t220 l32 o4 v8 @4 r16 c8 e8 g8 | t220 l32 o5 v7 @32 r8 r16 c e g",
	// 場面ごとの決定音
	"t220 l32 o5 v10 @9 g >d16 | t220 l32 o6 v4 @26 r32 d16",
	"t220 l32 o6 v11 @21 b >e8 | t220 l32 o5 v5 @32 r32 e8",
	"t220 l32 o5 v11 @34 c g16 | t240 l64 o6 v5 @5 c",
	"t200 l32 o5 v10 @1 c e g16 | t200 l32 o4 v6 @25 c8",
	"t200 l32 o4 v12 @22 g | t240 l64 o5 v7 @5 c r64 g",
	"t240 l64 o6 v11 @21 e r64 b r32 >e | t240 l64 o6 v7 @21 r32 g+ r64 b",
	"t200 l32 o4 v11 @5 c r32 c16 | t220 l32 o5 v7 @32 r16 c g",
	"t200 l16 o3 v8 @27 s6 c | t220 l32 o5 v9 @9 r32 c g >c",
	"t240 l64 o5 v9 @8 e a",
	"t160 l16 o3 v10 @34 s3 g | t200 l32 o5 v11 @26 r16 c e g >c8 | t200 l32 o6 v7 @21 r16 r32 e r32 b",
	"t140 l8 o2 v11 @31 s-3 g | t160 l8 o3 v5 @27 s5 g4 | t200 l32 o3 v10 @34 r8 r16 c",
	"t220 l32 o3 v14 @19 c16 | t200 l32 o4 v9 @23 s-7 e16 | t240 l64 o4 v7 @7 c",
	// 属性ごとの詠唱
	"t160 l8 o3 v11 @10 s9 c4 | t160 l8 o4 v7 @28 s12 c4 | t220 l32 o4 v6 @7 r16 c r32 c r16 c",
	"t240 l32 o5 v9 @11 c g e b >c | t160 l8 o5 v6 @32 r16 e4 | t200 l8 o6 v4 @27 s-6 c4",
	"t240 l64 o4 v10 @12 c r64 c r32 c r64 c r32 c | t140 l8 o3 v7 @23 s24 c4 | t200 l16 o5 v6 @28 s12 c4",
	"t150 l8 o4 v9 @30 [ceg]4 | t220 l32 o6 v8 @26 g >c e g >c | t150 l8 o5 v5 @32 r8 c4",
	"t130 l8 o2 v12 @14 s-5 c4 | t130 l8 o3 v8 @33 [cg-]4 | t180 l16 o5 v5 @23 s-7 e-8",
	"t180 l16 o4 v10 @27 s14 c8 s-10 g8 | t220 l32 o6 v5 @2 s5 c e g",
	"t140 l8 o2 v12 @15 s-3 c4 | t160 l8 o3 v7 @28 s-5 c4 | t200 l16 o2 v9 @31 r8 c",
	"t220 l32 o4 v10 @16 c e- c f c g- | t160 l16 o3 v6 @25 s-3 c4",
	"t180 l32 o5 v9 @9 c e g >c | t130 l8 o4 v6 @30 [eg]4 | t200 l32 o5 v5 @32 r16 c e",
	"t200 l32 o4 v10 @4 c e g >c | t160 l16 o5 v6 @26 r16 c8 | t200 l16 o4 v5 @27 s12 c8",
	"t110 l8 o4 v9 @30 [ce]4 [gb]4 | t200 l32 o5 v8 @26 c e g >c e g >c | t110 l8 o3 v6 @33 c2",
	// 型ごとの振り
	"t160 l16 o3 v12 @27 s-10 g | t180 l32 o3 v6 @27 r64 s8 c",
	"t240 l32 o5 v10 @27 s18 c | t240 l64 o6 v5 @5 r64 c",
	"t240 l32 o4 v10 @27 s10 g",
	"t200 l32 o4 v8 @27 s12 c s-12 g s12 c s-12 g",
	"t200 l32 o2 v10 @14 s-4 b- | t240 l64 o4 v11 @34 r32 c r64 g",
	"t200 l32 o5 v9 @5 c g >c | t180 l16 o4 v9 @27 s16 c8 | t200 l32 o4 v8 @4 r32 g >c",
	// 属性・型ごとの命中。低い衝撃を芯にして、属性の色を上に重ねる。
	"t180 l16 o3 v13 @24 c | t180 l16 o4 v10 @28 s-12 g8 | t200 l32 o4 v9 @10 s-5 c16",
	"t240 l64 o5 v11 @11 c g e >c <a | t220 l32 o5 v8 @7 c | t200 l32 o3 v9 @24 c",
	"t240 l64 o5 v12 @12 c c | t180 l16 o3 v12 @24 s-18 c8 | t240 l32 o6 v7 @28 s-20 c16",
	"t220 l32 o6 v10 @26 c e g >c | t200 l32 o3 v10 @24 c | t200 l32 o5 v7 @13 [ceg]16",
	"t160 l16 o2 v13 @14 c8 | t160 l16 o3 v8 @33 s-7 [cg-]8 | t220 l32 o3 v9 @24 c",
	"t220 l32 o5 v11 @27 s-14 c c | t220 l32 o4 v9 @17 r32 g | t240 l64 o5 v6 @7 r32 c",
	"t160 l16 o3 v13 @15 c | t180 l16 o3 v9 @28 s-8 c8 | t200 l32 o2 v10 @31 r32 c",
	"t220 l32 o3 v12 @19 c | t220 l32 o4 v9 @16 e- g- e- c | t220 l32 o2 v9 @24 c",
	"t240 l64 o4 v12 @18 g | t220 l32 o3 v12 @19 c16 | t220 l32 o2 v10 @24 a16",
	"t240 l64 o5 v12 @18 c | t220 l32 o3 v10 @17 g | t220 l32 o3 v10 @24 c",
	"t220 l32 o3 v13 @19 c | t240 l64 o2 v11 @24 g | t240 l64 o4 v7 @7 c",
	"t180 l16 o3 v14 @24 c8 | t200 l32 o5 v10 @5 c g >c | t200 l32 o4 v10 @17 g r32 @28 s-12 c8",
	"t140 l8 o3 v14 @24 c4 r16 c4 | t160 l16 o4 v11 @4 c g >c4 | t200 l32 o4 v9 @28 s-14 c8 r16 @26 >>c e g >c",
	"t220 l32 o5 v9 @11 s-12 g e c | t200 l16 o5 v6 @27 s-8 c",
	"t220 l16 o6 v9 @27 s-14 c | t240 l64 o4 v6 @34 r16 c",
	// 状態
	"t140 l8 o5 v10 @26 [ceg]4 | t140 l8 o4 v8 @30 [cg]2 | t220 l32 o5 v8 @9 c e g >c e",
	"t220 l32 o6 v10 @26 g e c e g >c | t160 l16 o5 v6 @25 c8 | t200 l16 o5 v5 @27 s12 c8",
	"t200 l32 o3 v11 @16 c r32 c- | t180 l16 o4 v7 @23 s-4 e-8",
	"t110 l16 o5 v9 @9 g e c | t110 l8 o4 v6 @25 s-3 e4",
	"t200 l32 o3 v11 @19 c | t240 l32 o5 v8 @32 c g c g c g",
	"t200 l32 o4 v13 @22 g | t220 l32 o6 v9 @5 c | t240 l64 o5 v6 @7 c",
	"t240 l64 o4 v10 @23 s24 c c c c | t200 l16 o5 v7 @26 r16 c8 | t200 l8 o5 v6 @27 s14 c",
	"t180 l32 o5 v10 @26 g >c e g8 | t180 l16 o4 v7 @25 r16 [ce]4",
	"t130 l16 o4 v12 @4 c g >c4 e4 | t130 l16 o3 v10 @4 g >e g4 >c4 | t200 l32 o6 v8 @26 r8 c e g >c",
	"t200 l32 o5 v11 @26 a >c+ e a8 | t200 l32 o6 v7 @21 r32 e",
	"t120 l8 o3 v12 @4 c4 g2 | t120 l8 o3 v11 @31 c r c c | t120 l8 o3 v9 @4 g4 >d2",
	"t160 l16 o3 v13 @24 c r32 c | t160 l16 o4 v11 @4 r8 [c+g]8 | t200 l32 o5 v7 @26 r8 c+ g",
	"t180 l32 o5 v9 @23 s-6 c s6 c s-6 c s6 c | t180 l16 o4 v6 @9 f+ c f+",
	"t160 l16 o5 v10 @1 s-12 c8 | t160 l16 o4 v6 @25 s-12 g8",
	"t200 l32 o4 v11 @22 s-5 c | t200 l32 o5 v8 @5 r32 g e c",
	"t160 l16 o3 v12 @19 c | t120 l8 o4 v9 @2 s-12 e4 | t120 l8 o3 v7 @33 [ca-]4",
	// 翼で移動。一度だけ。羽ばたき二回の風と鈍い打ちに、浮く和音が短く残る。
	"t150 l8 o3 v10 @27 s-4 c4 c4 | t150 l8 o2 v8 @31 s-3 c4 c4 | t100 l4 o4 v5 @25 r8 s4 [eg]4",
	// 項目に乗ったとき。拠点は木のクリック、店は硬貨、戦闘は乾いた低い打鍵。どれも決定音より短い。
	"t240 l64 o6 v8 @35 e | t240 l64 o5 v4 @9 b",
	"t260 l64 o6 v9 @21 b >e | t260 l64 o7 v3 @32 r64 e",
	"t200 l64 o4 v9 @34 c | t200 l64 o5 v4 @5 g",
	// 召喚の登場。炎は下から膨らみ、氷は柱、雷は雨のあと、地は割れ、風は渦、水は寄せ、光は和音、闇は沈み、毒は泡、咆哮は踏み、眠は笛、糸は爪弾き。
	"t118 l8 o2 v13 @10 s9 c4 e-8 g4 >c8 e-8 g4 c8 | t140 l16 o3 v7 @28 c r c r32 c r c r c r16 c r c r c | t118 l8 o3 v8 @4 r4 s7 g8 >c e- g e-8 c4",
	"t108 l8 o5 v10 @11 c8 e g >c e g4 e8 c4 | t96 l8 o5 v7 @26 r8 c e g >c e4 | t170 l16 o6 v5 @32 c r8 c r c r8 c r c r8 c",
	"t108 l8 o3 v12 @12 r8 s16 c c g >c8 e g >c4 | t150 l16 o4 v7 @27 c r c r c r c r c r8 c r c | t190 l32 o6 v7 @5 r4 c r32 c r16 c r32 c r16 c",
	"t100 l8 o2 v13 @15 s-5 c4. g8 c4 g8 >c4 | t124 l16 o3 v9 @31 c8 c r c r16 c r8 c r c | t112 l8 o3 v7 @34 r8 c g c e- c g4",
	"t116 l8 o4 v10 @27 s12 c e g >c e g4 e c <g4 | t128 l8 o5 v6 @2 r8 e g a >c e4 | t136 l16 o3 v7 @28 r4 c r c r c r c r8 c4",
	"t100 l8 o2 v13 @31 c8 c r8 c4 @25 s5 g4 >c4. | t112 l8 o3 v8 @28 s-3 c4. c8 c4 >c4 | t120 l16 o4 v7 @11 r2 c e g >c e g4",
	"t108 l8 o4 v10 @13 s4 c e g >c4 e g >c4 | t100 l8 o4 v8 @30 r4 [ceg]4 [gbd]4 [ceg]2 | t136 l16 o6 v7 @26 r8 c e g >c e g >c8",
	"t104 l8 o2 v13 @14 s-6 c4 f-8 a-4 c4 g-8 c4 | t100 l8 o3 v8 @33 r4 e-8 g- a- >c- e-4 | t126 l16 o2 v9 @31 c8 c r8 c r c r16 c r c",
	"t108 l8 o3 v11 @16 c e- c f c g-4 c8 f4 | t92 l4 o3 v8 @25 r4 s-3 [ce-g-]2 | t156 l16 o4 v7 @7 c r8 c r c r8 c r c r16 c",
	"t100 l8 o2 v14 @31 c8 c c4 @4 s8 g >c4 e-4 | t104 l8 o3 v10 @4 r8 c8 e g >c e g4 | t118 l16 o3 v7 @28 r8 c r c r c r c r8 c4",
	"t116 l8 o4 v9 @2 e4. d8 c4 g e c4 | t96 l8 o5 v7 @32 r4 e g c e g4 | t100 l4 o3 v6 @25 r4 [egc]2",
	"t120 l8 o4 v10 @29 c e- c g c a-4 e- c4 | t156 l32 o5 v7 @23 c r c r c r c r c r c r16 c | t100 l8 o2 v8 @31 r4 c r8 c r c4",
	// 召喚の攻撃。衝撃を先に置き、その属性の色を重ねる。
	"t136 l8 o2 v14 @24 c8 @10 s-12 >e-4 g8 >c4 | t176 l32 o4 v9 @7 c c r c c r c c r16 c | t132 l8 o4 v10 @28 s-10 c4. e-8 g4",
	"t148 l16 o5 v12 @11 c g e c <a g >c8 | t128 l8 o3 v13 @24 c @11 s-6 >e g4 c4 | t176 l32 o6 v8 @7 c c r c c r16 c c",
	"t150 l16 o2 v14 @24 c8 @12 s-10 >c c g >c e-8 g4 | t168 l32 o5 v10 @7 c c c r c c r c c | t148 l8 o4 v9 @28 s20 c8 c4",
	"t140 l8 o2 v14 @24 c @15 s-8 >e- c g4 c4 | t148 l16 o3 v11 @31 c8 c r c c r8 c4 | t156 l32 o4 v8 @34 c c r c c r c r16 c",
	"t158 l16 o5 v12 @27 s-18 c e g c g e c4 | t140 l8 o3 v11 @17 s14 c8 >g e c4 | t172 l32 o6 v8 @28 c r c r c r c r c c",
	"t132 l8 o2 v14 @24 c8 @28 s-10 >e-4 g4 | t146 l16 o4 v10 @11 c e g >c e g c4 | t154 l32 o3 v9 @7 c c c r c c r16 c8",
	"t146 l16 o5 v13 @13 c e g >c e g >c4 | t118 l8 o4 v11 @30 [ceg]4 [dfa]4 | t158 l32 o6 v9 @26 c e g >c r16 c4",
	"t138 l8 o2 v14 @24 c @14 s-10 >e-4 c4 | t128 l16 o3 v10 @33 e- g- a- >c- g- e- c4 | t156 l32 o4 v8 @7 c r c r c r16 c c",
	"t144 l8 o3 v13 @16 s-8 c e- g-4 c4 | t148 l16 o4 v9 @23 c e- c f c g- c4 | t150 l32 o3 v8 @7 c c r c c r c r16 c",
	"t130 l8 o2 v14 @24 c @4 s-5 >c4. g8 c4 | t136 l16 o3 v11 @4 c e g >c g e c g4 | t146 l8 o3 v8 @28 s-12 c c4",
	"t118 l8 o5 v10 @9 c e g >c4 e4 | t110 l8 o4 v8 @2 s-4 e g c4 | t128 l16 o6 v6 @32 c e g c g e c4",
	"t148 l16 o4 v12 @29 c g e- c <a- g >c4 | t138 l8 o3 v11 @17 s-8 c g4 | t158 l32 o5 v8 @23 c c r c c r c4",
	// 召喚の退場。頭の休符のあと、炎は吸い込まれ、氷は落ち、雷は昇り、地は閉じ、風は抜け、水は引き、光は昇り、闇は沈み、毒は薄れ、咆哮は落ち、眠は霧へ、糸は締まる。
	"t112 l8 o3 v11 @10 r4 s-12 >c4 g8 e-4 c2 | t112 l16 o4 v6 @28 r4 c r c r c r c r c | t112 l8 o4 v7 @4 r4 s8 g8 e- c <g4",
	"t104 l8 o5 v9 @11 r4 >c4 g e c <g4 | t100 l8 o4 v7 @26 r4 c e g4 | t116 l16 o6 v6 @32 r4 c r c r8 c r c r8 c",
	"t118 l8 o4 v10 @12 r4 s12 c8 e g >c e g >c4 | t136 l16 o6 v6 @5 r4 c r c r c r8 c r c | t108 l4 o3 v7 @25 r2 s6 [cg]4",
	"t104 l8 o3 v10 @15 r4 s-8 >c4 g e- c <g4 | t104 l8 o2 v9 @31 r4 c r8 c4 | t108 l16 o3 v6 @34 r4 c r c r8 c r c r c",
	"t120 l8 o4 v9 @27 r4 s10 c e g >c e g >c2 | t126 l8 o5 v6 @2 r2 e g >c4 | t132 l16 o6 v5 @7 r4 c r c r c r8 c r c",
	"t104 l8 o3 v11 @25 r4 s-6 >c4 g8 e c <g4. | t108 l16 o4 v6 @11 r4 c g e c <g e c4 | t100 l8 o3 v7 @28 r4 s-4 c4 c c2",
	"t116 l8 o4 v9 @13 r4 s8 c e g >c e g >c4 | t100 l4 o5 v7 @30 r2 [gb>d]2 | t128 l16 o6 v6 @32 r4 c e g >c g e c4",
	"t104 l8 o3 v11 @14 r4 s-8 >c4 g- e- c <a-4 | t100 l8 o3 v7 @33 r4 e- g- a- >c-4 | t108 l16 o2 v8 @31 r4 c r8 c r c r16 c",
	"t102 l8 o4 v9 @16 r4 s-6 c e- g- e- c <g-4 | t96 l4 o3 v7 @25 r4 s-4 [ce-g-]2 | t128 l16 o5 v5 @7 r4 c r c r c r8 c",
	"t108 l8 o3 v11 @4 r4 s-8 >c4 g e c <g4 | t100 l8 o2 v9 @31 r4 c r8 c4 | t110 l16 o3 v6 @28 r4 c r c r c r8 c r c",
	"t104 l8 o4 v8 @2 r4 s6 e g >c e g >c4 | t100 l8 o5 v6 @32 r4 e g c e4 | t96 l4 o4 v5 @25 r2 [egb]2",
	"t112 l8 o4 v9 @29 r4 s-8 c e- g c e- g4 | t118 l16 o5 v6 @23 r4 c r c r c r8 c | t100 l8 o2 v7 @31 r4 c4 c2",
};
static void TacSynthAll()
{
	s_renderHz = s_sfxHz >= 8000 ? s_sfxHz : TAC_RATE_CD;
	for (int id = 0; id < TS_N; id++) {
		int frames = 0;
		short* pcm = MmlMix(kMml[id], frames, kGain[id]);
		if (!pcm) continue;
		TacClip& c = s_clip[id];
		c.pcm = NULL;
		c.play = pcm;
		c.playN = frames;
		c.n = frames;
		c.rate = TAC_RATE;
	}
}
static int CastId(int element)
{
	switch (element) {
	case otac::EL_FIRE: return TS_CAST_FIRE;
	case otac::EL_ICE: return TS_CAST_ICE;
	case otac::EL_THUNDER: return TS_CAST_THUNDER;
	case otac::EL_HOLY: return TS_CAST_HOLY;
	case otac::EL_DARK: return TS_CAST_DARK;
	case otac::EL_WIND: return TS_CAST_WIND;
	case otac::EL_EARTH: return TS_CAST_EARTH;
	case otac::EL_POISON: return TS_CAST_POISON;
	case otac::EL_RANGE: return TS_BOW;
	case otac::EL_MELEE: case otac::EL_PHYS: return TS_SWING;
	default: return TS_CAST;
	}
}
static int HitId(int element, int style)
{
	switch (element) {
	case otac::EL_FIRE: return TS_HIT_FIRE;
	case otac::EL_ICE: return TS_HIT_ICE;
	case otac::EL_THUNDER: return TS_HIT_THUNDER;
	case otac::EL_HOLY: return TS_HIT_HOLY;
	case otac::EL_DARK: return TS_HIT_DARK;
	case otac::EL_WIND: return TS_HIT_WIND;
	case otac::EL_EARTH: return TS_HIT_EARTH;
	case otac::EL_POISON: return TS_HIT_POISON;
	default: break;
	}
	if (style == otac::AS_SHOOT || style == otac::AS_SHOOT1) return TS_HIT_RANGE;
	if (style == otac::AS_STAB) return TS_HIT_STAB;
	if (style == otac::AS_PUNCH) return TS_HIT_PUNCH;
	return TS_HIT;
}


static void TacLoadPack()
{
	memset(s_clip, 0, sizeof(s_clip));
	BYTE* owned = NULL;
	DWORD ownedN = 0;
	const unsigned char* p = NULL;
	DWORD sz = 0;
	if (BonusImageRead(IDR_TAC_SFX, &owned, &ownedN)) { p = owned; sz = ownedN; }
	else {
		HMODULE mod = GetModuleHandle(NULL);
		HRSRC hr = FindResource(mod, MAKEINTRESOURCE(IDR_TAC_SFX), RT_RCDATA);
		if (!hr) return;
		HGLOBAL hg = LoadResource(mod, hr);
		if (!hg) return;
		p = (const unsigned char*)LockResource(hg);
		sz = SizeofResource(mod, hr);
	}
	if (!p || sz < 16) { free(owned); return; }
	if (memcmp(p, "TSFX", 4) != 0) { free(owned); return; }
	unsigned n = *(const unsigned*)(p + 4);
	if (n > 64 || 8 + n * 8 > sz) { free(owned); return; }
	unsigned use = n < (unsigned)TS_N ? n : (unsigned)TS_N;
	for (unsigned i = 0; i < use; i++) {
		unsigned off = *(const unsigned*)(p + 8 + i * 8);
		unsigned len = *(const unsigned*)(p + 12 + i * 8);
		if (off >= sz || len > sz - off) continue;
		TacDecodeMem(p + off, len, s_clip[i]);
		TacBake((int)i);
	}
	free(owned);
}

static void TacBake(int id)
{
	TacClip& c = s_clip[id];
	if (!c.pcm || c.n < 1 || id < 0 || id >= TS_N) return;
	int frames = (int)((long long)c.n * TAC_RATE / (c.rate > 0 ? c.rate : TAC_RATE));
	if (frames < 1) frames = 1;
	short* dst = (short*)PcmBump((size_t)frames * 2 * sizeof(short));
	if (!dst) return;
	float g = kGain[id];
	for (int f = 0; f < frames; f++) {
		float pos = (float)f * (float)c.rate / (float)TAC_RATE;
		int i0 = (int)pos;
		if (i0 < 0) i0 = 0;
		if (i0 >= c.n) i0 = c.n - 1;
		int i1 = i0 + 1 < c.n ? i0 + 1 : i0;
		float fr = pos - (float)(int)pos;
		if (fr < 0) fr = 0;
		float s = ((float)c.pcm[i0] + ((float)c.pcm[i1] - (float)c.pcm[i0]) * fr) * g;
		if (s > 32767.f) s = 32767.f;
		if (s < -32768.f) s = -32768.f;
		dst[f * 2] = dst[f * 2 + 1] = (short)s;
	}
	c.play = dst;
	c.playN = frames;
	c.pcm = NULL;
}

static size_t BgmRead(void* dst, size_t sz, size_t nm, void* h)
{
	return fread(dst, sz, nm, (FILE*)h);
}
static int BgmSeek(void* h, ogg_int64_t off, int whence)
{
	return _fseeki64((FILE*)h, off, whence);
}
static int BgmClose(void* h)
{
	if (h) fclose((FILE*)h);
	return 0;
}
static long BgmTell(void* h)
{
	return ftell((FILE*)h);
}

static void TacReadLoop(OggVorbis_File& vf)
{
	s_loopA = 0;
	s_loopB = ov_pcm_total(&vf, -1);
	if (s_loopB < 1) s_loopB = 1;
	vorbis_comment* vc = ov_comment(&vf, -1);
	if (!vc || !vc->user_comments) return;
	ogg_int64_t a = 0, len = 0, end = 0;
	int hasA = 0, hasL = 0, hasE = 0;
	for (int i = 0; i < vc->comments; i++) {
		const char* c = vc->user_comments[i];
		if (!c) continue;
		if (_strnicmp(c, "LOOPSTART=", 10) == 0) { a = _atoi64(c + 10); hasA = 1; }
		else if (_strnicmp(c, "LOOPLENGTH=", 11) == 0) { len = _atoi64(c + 11); hasL = 1; }
		else if (_strnicmp(c, "LOOPEND=", 8) == 0) { end = _atoi64(c + 8); hasE = 1; }
	}
	if (hasA) s_loopA = a;
	if (hasE && end > s_loopA) s_loopB = end;
	else if (hasL && len > 0) s_loopB = s_loopA + len;
	if (s_loopA < 0) s_loopA = 0;
	if (s_loopB <= s_loopA) s_loopB = ov_pcm_total(&vf, -1);
}

static int TacOggOk(const wchar_t* path)
{
	if (!path || !path[0]) return 0;
	WIN32_FILE_ATTRIBUTE_DATA a;
	if (!GetFileAttributesExW(path, GetFileExInfoStandard, &a)) return 0;
	if (a.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) return 0;
	ULONGLONG sz = ((ULONGLONG)a.nFileSizeHigh << 32) | a.nFileSizeLow;
	if (sz < 256) return 0;
	FILE* fp = _wfopen(path, L"rb");
	if (!fp) return 0;
	unsigned char m[4] = {};
	size_t n = fread(m, 1, 4, fp);
	fclose(fp);
	return n == 4 && m[0] == 'O' && m[1] == 'g' && m[2] == 'g' && m[3] == 'S';
}

// exe\tacticsbgm を作り、旧 exe 直下の tactics.ogg があればここへ移す。
static int TacBgmDir(wchar_t* dir, int cch)
{
	wchar_t exe[MAX_PATH];
	if (!GetModuleFileNameW(NULL, exe, MAX_PATH)) return 0;
	wchar_t* sl = wcsrchr(exe, L'\\');
	if (!sl) return 0;
	*sl = 0;
	if (swprintf_s(dir, cch, L"%s\\tacticsbgm", exe) < 0) return 0;
	CreateDirectoryW(dir, NULL);
	wchar_t oldp[MAX_PATH], neu[MAX_PATH];
	swprintf_s(oldp, L"%s\\tactics.ogg", exe);
	swprintf_s(neu, L"%s\\tactics.ogg", dir);
	if (!TacOggOk(neu) && TacOggOk(oldp)) {
		DeleteFileW(neu);
		if (!MoveFileW(oldp, neu)) {
			if (CopyFileW(oldp, neu, FALSE))
				DeleteFileW(oldp);
		}
	}
	wchar_t hi[MAX_PATH];
	swprintf_s(hi, L"%s\\hires", dir);
	CreateDirectoryW(hi, NULL);
	return 1;
}

static const wchar_t* TacBgmFile(int scene)
{
	switch (scene) {
	case TAC_BGM_GAME: return L"tacticsgame.ogg";
	case TAC_BGM_WIN: return L"tacticsgamewin.ogg";
	case TAC_BGM_SHOP: return L"tacticsshop.ogg";
	case TAC_BGM_MAKE: return L"tacticsmake.ogg";
	case TAC_BGM_PLAINS: return L"tacticsgameplains.ogg";
	case TAC_BGM_CANYON: return L"tacticsgamecanyon.ogg";
	case TAC_BGM_FOREST: return L"tacticsgameforest.ogg";
	case TAC_BGM_SNOW: return L"tacticsgamesnow.ogg";
	case TAC_BGM_DESERT: return L"tacticsgamedesert.ogg";
	case TAC_BGM_VOLCANO: return L"tacticsgamevolcano.ogg";
	case TAC_BGM_SWAMP: return L"tacticsgameswamp.ogg";
	case TAC_BGM_RUINS: return L"tacticsgameruins.ogg";
	case TAC_BGM_SEABED: return L"tacticsgameseabed.ogg";
	case TAC_BGM_FALLS: return L"tacticsgamewaterfall.ogg";
	case TAC_BGM_ORBIT: return L"tacticsgameorbit.ogg";
	case TAC_BGM_STATION: return L"tacticsgamestation.ogg";
	case TAC_BGM_CITADEL: return L"tacticsgamecitadel.ogg";
	case TAC_BGM_LANTERN: return L"tacticsgamelantern.ogg";
	case TAC_BGM_MIRROR: return L"tacticsgamemirror.ogg";
	case TAC_BGM_HEAVEN: return L"tacticsgameheaven.ogg";
	case TAC_BGM_MARCHEN: return L"tacticsgamemarchen.ogg";
	case TAC_BGM_DANGER: return L"tacticsgamedanger.ogg";
	case TAC_BGM_CLEAR: return L"tacticsgameclear.ogg";
	default: return L"tactics.ogg";
	}
}

static int TacQullOk(const wchar_t* path)
{
	if (!path || !path[0]) return 0;
	WIN32_FILE_ATTRIBUTE_DATA a;
	if (!GetFileAttributesExW(path, GetFileExInfoStandard, &a)) return 0;
	if (a.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) return 0;
	ULONGLONG sz = ((ULONGLONG)a.nFileSizeHigh << 32) | a.nFileSizeLow;
	if (sz < 1024) return 0;
	FILE* fp = _wfopen(path, L"rb");
	if (!fp) return 0;
	unsigned char m[4] = {};
	size_t n = fread(m, 1, 4, fp);
	fclose(fp);
	if (n < 1) return 0;
	if (m[0] == 0xBF) return 1;
	return n == 4 && m[0] == 'f' && m[1] == 'L' && m[2] == 'a' && m[3] == 'C';
}

static void TacQullName(const wchar_t* ogg, wchar_t* out, int cch)
{
	if (!ogg || !out || cch < 8) { if (out && cch > 0) out[0] = 0; return; }
	wcscpy_s(out, cch, ogg);
	wchar_t* dot = wcsrchr(out, L'.');
	if (!dot) dot = out + wcslen(out);
	wcscpy_s(dot, (size_t)(cch - (dot - out)), L".Hires");
}

static int TacTryQull(const wchar_t* dir, const wchar_t* ogg, wchar_t* out, int cch)
{
	wchar_t name[64];
	TacQullName(ogg, name, 64);
	if (swprintf_s(out, cch, L"%s\\hires\\%s", dir, name) >= 0 && TacQullOk(out))
		return 1;
	if (swprintf_s(out, cch, L"%s\\%s", dir, name) >= 0 && TacQullOk(out))
		return 1;
	return 0;
}

static int TacTryOgg(const wchar_t* dir, const wchar_t* ogg, wchar_t* out, int cch)
{
	if (swprintf_s(out, cch, L"%s\\%s", dir, ogg) < 0) return 0;
	return TacOggOk(out);
}

static int TacPickPath(int scene, wchar_t* out, int cch)
{
	wchar_t dir[MAX_PATH];
	if (!out || cch < 8 || !TacBgmDir(dir, MAX_PATH)) return 0;
	const wchar_t* file = TacBgmFile(scene);
	const int theme = scene >= TAC_BGM_PLAINS && scene <= TAC_BGM_MARCHEN;
	if (savedata.tacBgmHires) {
		if (TacTryQull(dir, file, out, cch)) return 1;
		if (scene != TAC_BGM_HUB) {
			if (theme && TacTryQull(dir, L"tacticsgame.ogg", out, cch)) return 1;
			if (TacTryQull(dir, L"tactics.ogg", out, cch)) return 1;
		}
	}
	if (TacTryOgg(dir, file, out, cch)) return 1;
	if (scene != TAC_BGM_HUB) {
		if (theme && TacTryOgg(dir, L"tacticsgame.ogg", out, cch)) return 1;
		if (TacTryOgg(dir, L"tactics.ogg", out, cch)) return 1;
	}
	out[0] = 0;
	return 0;
}

int TacBgmHas(int scene)
{
	if (scene < 0 || scene >= TAC_BGM_N) return 0;
	wchar_t path[MAX_PATH];
	return TacPickPath(scene, path, MAX_PATH);
}

static const unsigned char kQullKey[7] = { 0xd9, 0x3F, 0x86, 0x7B, 0xC7, 0x61, 0xaa };

static FLAC__StreamDecoderReadStatus TacFlacRead(const FLAC__StreamDecoder*, FLAC__byte buffer[], size_t* bytes, void*)
{
	if (!s_ff || !bytes || *bytes == 0) return FLAC__STREAM_DECODER_READ_STATUS_ABORT;
	const __int64 pos = _ftelli64(s_ff);
	if (pos < 0) return FLAC__STREAM_DECODER_READ_STATUS_ABORT;
	size_t want = *bytes;
	if (s_fEndByte > 0) {
		if (pos >= s_fEndByte) {
			*bytes = 0;
			return FLAC__STREAM_DECODER_READ_STATUS_END_OF_STREAM;
		}
		if ((__int64)want > s_fEndByte - pos)
			want = (size_t)(s_fEndByte - pos);
	}
	const size_t n = fread(buffer, 1, want, s_ff);
	*bytes = n;
	if (s_fxor && n > 0 && pos >= 0) {
		int k = (int)(pos % 7);
		for (size_t i = 0; i < n; i++) {
			buffer[i] = (FLAC__byte)(buffer[i] ^ kQullKey[k]);
			if (++k == 7) k = 0;
		}
	}
	if (n > 0) return FLAC__STREAM_DECODER_READ_STATUS_CONTINUE;
	return FLAC__STREAM_DECODER_READ_STATUS_END_OF_STREAM;
}
static FLAC__StreamDecoderSeekStatus TacFlacSeek(const FLAC__StreamDecoder*, FLAC__uint64 absolute_byte_offset, void*)
{
	if (!s_ff) return FLAC__STREAM_DECODER_SEEK_STATUS_ERROR;
	if (_fseeki64(s_ff, (__int64)absolute_byte_offset, SEEK_SET) != 0) return FLAC__STREAM_DECODER_SEEK_STATUS_ERROR;
	return FLAC__STREAM_DECODER_SEEK_STATUS_OK;
}
static FLAC__StreamDecoderTellStatus TacFlacTell(const FLAC__StreamDecoder*, FLAC__uint64* absolute_byte_offset, void*)
{
	if (!s_ff || !absolute_byte_offset) return FLAC__STREAM_DECODER_TELL_STATUS_ERROR;
	const __int64 pos = _ftelli64(s_ff);
	if (pos < 0) return FLAC__STREAM_DECODER_TELL_STATUS_ERROR;
	*absolute_byte_offset = (FLAC__uint64)pos;
	return FLAC__STREAM_DECODER_TELL_STATUS_OK;
}
static FLAC__StreamDecoderLengthStatus TacFlacLength(const FLAC__StreamDecoder*, FLAC__uint64* stream_length, void*)
{
	if (!s_ff || !stream_length) return FLAC__STREAM_DECODER_LENGTH_STATUS_ERROR;
	if (s_fEndByte > 0) {
		*stream_length = (FLAC__uint64)s_fEndByte;
		return FLAC__STREAM_DECODER_LENGTH_STATUS_OK;
	}
	const __int64 cur = _ftelli64(s_ff);
	if (_fseeki64(s_ff, 0, SEEK_END) != 0) return FLAC__STREAM_DECODER_LENGTH_STATUS_ERROR;
	const __int64 end = _ftelli64(s_ff);
	if (cur >= 0) _fseeki64(s_ff, cur, SEEK_SET);
	if (end < 0) return FLAC__STREAM_DECODER_LENGTH_STATUS_ERROR;
	*stream_length = (FLAC__uint64)end;
	return FLAC__STREAM_DECODER_LENGTH_STATUS_OK;
}
static FLAC__bool TacFlacEof(const FLAC__StreamDecoder*, void*)
{
	if (!s_ff) return 1;
	if (s_fEndByte > 0) {
		const __int64 pos = _ftelli64(s_ff);
		if (pos >= s_fEndByte) return 1;
	}
	return feof(s_ff) ? 1 : 0;
}
static FLAC__StreamDecoderWriteStatus TacFlacWrite(const FLAC__StreamDecoder*, const FLAC__Frame* frame, const FLAC__int32* const buffer[], void*)
{
	if (!frame || !buffer) return FLAC__STREAM_DECODER_WRITE_STATUS_ABORT;
	const int ch = (int)frame->header.channels;
	const int n = (int)frame->header.blocksize;
	if (ch < 1 || n < 1) return FLAC__STREAM_DECODER_WRITE_STATUS_CONTINUE;
	const int useCh = ch > 2 ? 2 : ch;
	int bits = s_fbits;
	if (bits < 8 || bits > 32) bits = 16;
	int o = 0;
	for (int i = 0; i < n && o + useCh < 65536 * 2; i++) {
		for (int c = 0; c < useCh; c++) {
			int s = (int)buffer[c][i];
			if (bits < 24) s <<= (24 - bits);
			else if (bits > 24) s >>= (bits - 24);
			s_fpcm[o++] = s;
		}
	}
	s_fhave = o;
	s_fpos = 0;
	s_fch = useCh;
	return FLAC__STREAM_DECODER_WRITE_STATUS_CONTINUE;
}
static void TacFlacMeta(const FLAC__StreamDecoder*, const FLAC__StreamMetadata* metadata, void*)
{
	if (!metadata) return;
	if (metadata->type == FLAC__METADATA_TYPE_STREAMINFO) {
		const FLAC__StreamMetadata_StreamInfo& si = metadata->data.stream_info;
		s_fch = si.channels > 0 ? (int)si.channels : 2;
		if (s_fch > 2) s_fch = 2;
		s_fbits = si.bits_per_sample > 0 ? (int)si.bits_per_sample : 16;
		s_bgmRate = si.sample_rate >= 8000 ? (int)si.sample_rate : TAC_RATE_HI;
		s_fTotal = (long long)si.total_samples;
		if (!s_fHasLoopTag) {
			s_loopA = 0;
			s_loopB = s_fTotal > 0 ? s_fTotal : 1;
		}
	} else if (metadata->type == FLAC__METADATA_TYPE_VORBIS_COMMENT) {
		const FLAC__StreamMetadata_VorbisComment& vc = metadata->data.vorbis_comment;
		long long a = 0, len = 0, end = 0;
		int hasA = 0, hasL = 0, hasE = 0;
		for (FLAC__uint32 i = 0; i < vc.num_comments; i++) {
			const char* c = vc.comments ? (const char*)vc.comments[i].entry : NULL;
			if (!c) continue;
			if (_strnicmp(c, "LOOPSTART=", 10) == 0) { a = _atoi64(c + 10); hasA = 1; }
			else if (_strnicmp(c, "LOOPLENGTH=", 11) == 0) { len = _atoi64(c + 11); hasL = 1; }
			else if (_strnicmp(c, "LOOPEND=", 8) == 0) { end = _atoi64(c + 8); hasE = 1; }
		}
		if (hasA || hasL || hasE) {
			s_fHasLoopTag = 1;
			if (hasA) s_loopA = a;
			if (hasE && end > s_loopA) s_loopB = end;
			else if (hasL && len > 0) s_loopB = s_loopA + len;
			if (s_loopA < 0) s_loopA = 0;
			if (s_loopB <= s_loopA) s_loopB = s_fTotal > s_loopA ? s_fTotal : s_loopA + 1;
		}
	}
}
static void TacFlacErr(const FLAC__StreamDecoder*, FLAC__StreamDecoderErrorStatus, void*) {}

static void TacFlacFree()
{
	if (s_fdec) {
		FLAC__stream_decoder_finish(s_fdec);
		FLAC__stream_decoder_delete(s_fdec);
		s_fdec = NULL;
	}
	if (s_ff) { fclose(s_ff); s_ff = NULL; }
	s_flacOn = 0;
	s_fxor = 0;
	s_fEndByte = -1;
	s_fHasLoopTag = 0;
	s_fhave = s_fpos = 0;
	s_fAt = 0;
}

static int TacFlacSeekLoop()
{
	if (!s_fdec) return 0;
	const FLAC__uint64 target = (FLAC__uint64)(s_loopA > 0 ? s_loopA : 0);
	s_fhave = 0;
	s_fpos = 0;
	if (!FLAC__stream_decoder_seek_absolute(s_fdec, target)) {
		FLAC__stream_decoder_flush(s_fdec);
		if (!FLAC__stream_decoder_seek_absolute(s_fdec, target)) {
			FLAC__stream_decoder_reset(s_fdec);
			if (!FLAC__stream_decoder_process_until_end_of_metadata(s_fdec)
				|| !FLAC__stream_decoder_seek_absolute(s_fdec, target))
				return 0;
		}
	}
	s_fAt = (long long)target;
	// libFLAC の seek_absolute は内部で write コールバックを即時呼び出し target 位置からの部分ブロックを返す。
	// ここで無条件に process_single を重ねると先頭ブロックが上書き消失してループ継ぎ目が飛ぶため、未出力時のみ呼ぶ。
	if (s_fhave < 1) {
		if (!FLAC__stream_decoder_process_single(s_fdec)) return 0;
	}
	return s_fhave > 0;
}

static int TacFlacFill()
{
	if (!s_fdec) return 0;
	s_fhave = 0;
	s_fpos = 0;
	FLAC__StreamDecoderState st = FLAC__stream_decoder_get_state(s_fdec);
	if (st == FLAC__STREAM_DECODER_END_OF_STREAM || st == FLAC__STREAM_DECODER_ABORTED || s_fAt >= s_loopB) {
		if (!TacFlacSeekLoop()) return 0;
	} else {
		if (!FLAC__stream_decoder_process_single(s_fdec) || s_fhave < 1) {
			if (!TacFlacSeekLoop()) return 0;
		}
	}
	const int ch = s_fch > 0 ? s_fch : 1;
	int frames = s_fhave / ch;
	if (s_fAt + frames > s_loopB) {
		int keep = (int)(s_loopB - s_fAt);
		if (keep < 0) keep = 0;
		s_fhave = keep * ch;
		s_fAt = s_loopB;
	} else {
		s_fAt += frames;
	}
	return s_fhave > 0;
}

// .Hires にループトレイラが無い曲（tacticsmake.Hires 等）向けに、対になる .ogg の LOOPSTART/LOOPLENGTH を標本化比で換算する
static int TacReadSiblingOggLoop(const wchar_t* hiPath, int hiRate, ogg_int64_t& outA, ogg_int64_t& outB)
{
	if (!hiPath || !hiPath[0] || hiRate < 8000) return 0;
	wchar_t dir[MAX_PATH];
	if (!TacBgmDir(dir, MAX_PATH)) return 0;
	const wchar_t* slash = wcsrchr(hiPath, L'\\');
	const wchar_t* base = slash ? (slash + 1) : hiPath;
	wchar_t stem[64];
	wcsncpy_s(stem, base, _TRUNCATE);
	wchar_t* dot = wcsrchr(stem, L'.');
	if (dot) *dot = 0;
	if (!stem[0]) return 0;
	wchar_t oggPath[MAX_PATH];
	if (swprintf_s(oggPath, L"%s\\%s.ogg", dir, stem) < 0) return 0;
	if (!TacOggOk(oggPath)) return 0;
	FILE* fp = _wfopen(oggPath, L"rb");
	if (!fp) return 0;
	ov_callbacks cb;
	cb.read_func = BgmRead;
	cb.seek_func = BgmSeek;
	cb.close_func = BgmClose;
	cb.tell_func = BgmTell;
	OggVorbis_File vf = {};
	if (ov_open_callbacks(fp, &vf, NULL, 0, cb) < 0) {
		fclose(fp);
		return 0;
	}
	vorbis_info* vi = ov_info(&vf, -1);
	const int oggRate = (vi && vi->rate >= 8000) ? (int)vi->rate : TAC_RATE_OGG;
	const ogg_int64_t oggTotal = ov_pcm_total(&vf, -1);
	vorbis_comment* vc = ov_comment(&vf, -1);
	ogg_int64_t a = 0, len = 0, end = 0;
	int hasA = 0, hasL = 0, hasE = 0;
	if (vc && vc->user_comments) {
		for (int i = 0; i < vc->comments; i++) {
			const char* c = vc->user_comments[i];
			if (!c) continue;
			if (_strnicmp(c, "LOOPSTART=", 10) == 0) { a = _atoi64(c + 10); hasA = 1; }
			else if (_strnicmp(c, "LOOPLENGTH=", 11) == 0) { len = _atoi64(c + 11); hasL = 1; }
			else if (_strnicmp(c, "LOOPEND=", 8) == 0) { end = _atoi64(c + 8); hasE = 1; }
		}
	}
	ov_clear(&vf);
	if (!hasA && !hasL && !hasE) return 0;
	ogg_int64_t loopA = hasA ? a : 0;
	ogg_int64_t loopB = oggTotal > 0 ? oggTotal : 1;
	if (hasE && end > loopA) loopB = end;
	else if (hasL && len > 0) loopB = loopA + len;
	if (loopA < 0) loopA = 0;
	if (loopB <= loopA) return 0;
	const double scale = (double)hiRate / (double)oggRate;
	outA = (ogg_int64_t)((double)loopA * scale + 0.5);
	outB = (ogg_int64_t)((double)loopB * scale + 0.5);
	return outB > outA ? 1 : 0;
}

static int TacOpenFlac(const wchar_t* path)
{
	TacFlacFree();
	s_bgm = 0;
	s_bhave = s_bpos = 0;
	s_ff = _wfopen(path, L"rb");
	if (!s_ff) return 0;
	if (_fseeki64(s_ff, 0, SEEK_END) != 0) { TacFlacFree(); return 0; }
	const __int64 fileBytes = _ftelli64(s_ff);
	if (fileBytes < 32) { TacFlacFree(); return 0; }
	s_fEndByte = fileBytes;
	_fseeki64(s_ff, 0, SEEK_SET);
	unsigned char b0 = 0;
	if (fread(&b0, 1, 1, s_ff) == 1) s_fxor = (b0 == 0xBF) ? 1 : 0;
	int tailL1 = 0, tailL2 = 0, haveTail = 0;
	if (s_fxor && fileBytes > 24 && _fseeki64(s_ff, fileBytes - 8, SEEK_SET) == 0) {
		int tr[2] = { 0, 0 };
		if (fread(tr, sizeof(int), 2, s_ff) == 2) {
			tailL1 = tr[0];
			tailL2 = tr[1];
			haveTail = 1;
		}
	}
	_fseeki64(s_ff, 0, SEEK_SET);
	s_fdec = FLAC__stream_decoder_new();
	if (!s_fdec) { TacFlacFree(); return 0; }
	FLAC__stream_decoder_set_metadata_respond(s_fdec, FLAC__METADATA_TYPE_VORBIS_COMMENT);
	s_loopA = 0;
	s_loopB = 1;
	s_fTotal = 0;
	s_fHasLoopTag = 0;
	s_bgmRate = TAC_RATE_HI;
	if (FLAC__stream_decoder_init_stream(s_fdec, TacFlacRead, TacFlacSeek, TacFlacTell, TacFlacLength, TacFlacEof, TacFlacWrite, TacFlacMeta, TacFlacErr, NULL) != FLAC__STREAM_DECODER_INIT_STATUS_OK) {
		FLAC__stream_decoder_delete(s_fdec);
		s_fdec = NULL;
		TacFlacFree();
		return 0;
	}
	if (!FLAC__stream_decoder_process_until_end_of_metadata(s_fdec)) {
		TacFlacFree();
		return 0;
	}
	if (s_bgmRate < 8000) s_bgmRate = TAC_RATE_HI;
	// 0xBF 暗号化 FLAC（.Hires / .qull3h）の末尾8バイト（loop1=開始サンプル, loop2=ループ長サンプル）を反映する
	if (!s_fHasLoopTag && haveTail && tailL1 >= 0 && tailL2 > 0
		&& (s_fTotal <= 0 || (long long)tailL1 + (long long)tailL2 <= s_fTotal + 64)) {
		s_loopA = (ogg_int64_t)tailL1;
		s_loopB = (ogg_int64_t)tailL1 + (ogg_int64_t)tailL2;
		s_fEndByte = fileBytes - 8;
		s_fHasLoopTag = 1;
	}
	if (!s_fHasLoopTag) {
		ogg_int64_t sibA = 0, sibB = 0;
		if (TacReadSiblingOggLoop(path, s_bgmRate, sibA, sibB)) {
			s_loopA = sibA;
			s_loopB = sibB;
			s_fHasLoopTag = 1;
		}
	}
	if (s_fTotal > 0 && s_loopB > s_fTotal) s_loopB = s_fTotal;
	if (s_loopA < 0 || (s_fTotal > 0 && s_loopA >= s_fTotal)) s_loopA = 0;
	if (s_loopB <= s_loopA) s_loopB = s_fTotal > s_loopA ? s_fTotal : s_loopA + 1;
	s_bgmCh = s_fch > 0 ? s_fch : 2;
	s_bPrimed = 0;
	s_bFrac = 0;
	s_fAt = 0;
	s_flacOn = 1;
	s_bgm = 1;
	return 1;
}

static int TacOpenBgmPath(const wchar_t* path)
{
	s_bgm = 0;
	s_flacOn = 0;
	s_bhave = s_bpos = 0;
	FILE* fp = _wfopen(path, L"rb");
	if (!fp) return 0;
	ov_callbacks cb;
	cb.read_func = BgmRead;
	cb.seek_func = BgmSeek;
	cb.close_func = BgmClose;
	cb.tell_func = BgmTell;
	if (ov_open_callbacks(fp, &s_vf, NULL, 0, cb) < 0) {
		fclose(fp);
		return 0;
	}
	vorbis_info* vi = ov_info(&s_vf, -1);
	s_bgmCh = vi && vi->channels > 0 ? vi->channels : 2;
	// 曲の多くは 48kHz。敗北曲など別レートはヘッダの値をそのまま使う。
	s_bgmRate = vi && vi->rate >= 8000 ? (int)vi->rate : TAC_RATE_OGG;
	s_bPrimed = 0;
	s_bFrac = 0;
	TacReadLoop(s_vf);
	s_bgm = 1;
	return 1;
}

static void TacCloseBgm();
static void TacPauseMain(int pause);

static int TacEnsureDs(HWND hwnd)
{
	if (s_ds) return 1;
	if (FAILED(DirectSoundCreate8(NULL, &s_ds, NULL)) || !s_ds) return 0;
	HWND coop = hwnd ? hwnd : (s_hwnd ? s_hwnd : GetDesktopWindow());
	s_ds->SetCooperativeLevel(coop, DSSCL_NORMAL);
	if (hwnd) s_hwnd = hwnd;
	return 1;
}

static int TacCreateBuf(int hz, int bits)
{
	if (!s_ds) return 0;
	if (hz < 8000) hz = TAC_RATE_OGG;
	if (bits != 24) bits = 16;
	WAVEFORMATEX wfx = {};
	wfx.wFormatTag = WAVE_FORMAT_PCM;
	wfx.nChannels = 2;
	wfx.nSamplesPerSec = (DWORD)hz;
	wfx.wBitsPerSample = (WORD)bits;
	wfx.nBlockAlign = (WORD)((bits / 8) * 2);
	wfx.nAvgBytesPerSec = (DWORD)hz * wfx.nBlockAlign;
	DSBUFFERDESC d = {};
	d.dwSize = sizeof(d);
	d.dwFlags = DSBCAPS_CTRLVOLUME | DSBCAPS_GLOBALFOCUS | DSBCAPS_GETCURRENTPOSITION2 | DSBCAPS_LOCSOFTWARE;
	DWORD bytes = (DWORD)hz * (DWORD)wfx.nBlockAlign / 2;
	if (wfx.nBlockAlign > 0) bytes -= bytes % wfx.nBlockAlign;
	if (bytes < (DWORD)wfx.nBlockAlign * 8) bytes = (DWORD)wfx.nBlockAlign * 8;
	d.dwBufferBytes = bytes;
	d.lpwfxFormat = &wfx;
	if (FAILED(s_ds->CreateSoundBuffer(&d, &s_buf, NULL)) || !s_buf) {
		s_buf = NULL;
		return 0;
	}
	s_outHz = hz;
	s_outBits = bits;
	s_frameBytes = wfx.nBlockAlign;
	s_bytes = d.dwBufferBytes;
	void* p1 = NULL; void* p2 = NULL; DWORD n1 = 0, n2 = 0;
	if (SUCCEEDED(s_buf->Lock(0, s_bytes, &p1, &n1, &p2, &n2, 0))) {
		if (p1 && n1) memset(p1, 0, n1);
		if (p2 && n2) memset(p2, 0, n2);
		s_buf->Unlock(p1, n1, p2, n2);
	}
	s_buf->SetVolume(-400);
	s_write = 0;
	s_started = 0;
	return 1;
}

static int TacEnsureBuf(HWND hwnd)
{
	if (s_buf) return 1;
	if (!TacEnsureDs(hwnd)) return 0;
	const int hz = s_outHz >= 8000 ? s_outHz : TAC_RATE_OGG;
	const int bits = s_outBits >= 24 ? 24 : 16;
	if (TacCreateBuf(hz, bits)) return 1;
	if (bits != 16 && TacCreateBuf(hz, 16)) return 1;
	if (hz != TAC_RATE_OGG && TacCreateBuf(TAC_RATE_OGG, 16)) return 1;
	if (hz != TAC_RATE_CD && TacCreateBuf(TAC_RATE_CD, 16)) return 1;
	return 0;
}

static void TacApplyOutClock(int hz, int bits)
{
	if (hz < 8000) hz = TAC_RATE_OGG;
	if (bits != 24) bits = 16;
	if (s_buf && s_outHz == hz && s_outBits == bits) return;
	if (s_buf) {
		s_buf->Stop();
		s_buf->Release();
		s_buf = NULL;
	}
	s_bytes = 0;
	s_started = 0;
	s_write = 0;
	s_outHz = hz;
	s_outBits = bits;
	s_frameBytes = bits == 24 ? 6 : 4;
	if (s_ds) TacEnsureBuf(s_hwnd);
}

static void TacDropQueuedBgm()
{
	if (!s_buf || !s_bytes || !s_started) return;
	const int fb = s_frameBytes >= 4 ? s_frameBytes : 4;
	const int hz = s_outHz >= 8000 ? s_outHz : TAC_RATE_OGG;
	DWORD play = 0, wrt = 0;
	if (FAILED(s_buf->GetCurrentPosition(&play, &wrt))) return;
	play -= play % (DWORD)fb;
	DWORD lead = (DWORD)(hz * fb / 30);
	lead -= lead % (DWORD)fb;
	if (lead < (DWORD)fb || lead >= s_bytes) return;
	void* p1 = NULL; void* p2 = NULL; DWORD n1 = 0, n2 = 0;
	if (SUCCEEDED(s_buf->Lock(play, lead, &p1, &n1, &p2, &n2, 0))) {
		int sample = 0;
		const int total = (int)(lead / (DWORD)fb);
		unsigned char* parts[2] = { (unsigned char*)p1, (unsigned char*)p2 };
		DWORD ns[2] = { n1, n2 };
		for (int part = 0; part < 2; part++) {
			if (!parts[part] || ns[part] < (DWORD)fb) continue;
			int count = (int)(ns[part] / (DWORD)fb);
			for (int i = 0; i < count; i++) {
				float g = total > 1 ? (float)(total - sample) / (float)total : 0.f;
				if (g < 0.f) g = 0.f;
				if (fb == 4) {
					short* s = (short*)(parts[part] + i * 4);
					s[0] = (short)((float)s[0] * g);
					s[1] = (short)((float)s[1] * g);
				} else {
					for (int c = 0; c < 2; c++) {
						unsigned char* q = parts[part] + i * fb + c * 3;
						int v = (int)q[0] | ((int)q[1] << 8) | ((int)q[2] << 16);
						if (v & 0x800000) v |= ~0xFFFFFF;
						v = (int)((float)v * g);
						q[0] = (unsigned char)v;
						q[1] = (unsigned char)(v >> 8);
						q[2] = (unsigned char)(v >> 16);
					}
				}
				sample++;
			}
		}
		s_buf->Unlock(p1, n1, p2, n2);
	}
	DWORD start = (play + lead) % s_bytes;
	DWORD silence = s_bytes - lead;
	silence -= silence % (DWORD)fb;
	p1 = p2 = NULL; n1 = n2 = 0;
	if (silence >= (DWORD)fb && SUCCEEDED(s_buf->Lock(start, silence, &p1, &n1, &p2, &n2, 0))) {
		if (p1 && n1) memset(p1, 0, n1);
		if (p2 && n2) memset(p2, 0, n2);
		s_buf->Unlock(p1, n1, p2, n2);
	}
	s_write = start;
	s_bgmFade = hz / 40;
}

void TacBgmScene(int scene)
{
	int pauseMain = 0;
	{
		TacLock lk;
		if (scene < 0 || scene >= TAC_BGM_N) scene = TAC_BGM_HUB;
		if (scene == s_bgmScene) return;
		wchar_t use[MAX_PATH];
		if (!TacPickPath(scene, use, MAX_PATH)) {
			if (s_bgm) TacCloseBgm();
			s_bgmPath[0] = 0;
			s_bgmScene = scene;
			return;
		}
		if (s_bgm && _wcsicmp(s_bgmPath, use) == 0) {
			s_bgmScene = scene;
			return;
		}
		int had = s_bgm;
		TacCloseBgm();
		const size_t n = wcslen(use);
		const int qull = (n > 6 && _wcsicmp(use + n - 6, L".Hires") == 0) ? 1 : 0;
		const int ok = qull ? TacOpenFlac(use) : TacOpenBgmPath(use);
		if (!ok) {
			s_bgmPath[0] = 0;
			s_bgmScene = scene;
			return;
		}
		wcscpy_s(s_bgmPath, use);
		s_bgmScene = scene;
		s_bgmOut = 0;
		s_bgmOutTotal = 0;
		if (savedata.tacBgmHires)
			TacApplyOutClock(TAC_RATE_HI, 24);
		else
			TacApplyOutClock(s_bgmRate >= 8000 ? s_bgmRate : TAC_RATE_OGG, 16);
		if (had && s_started) TacDropQueuedBgm();
		if (!had && s_started) pauseMain = 1;
	}
	if (pauseMain) TacPauseMain(1);
}

static void TacCloseBgm()
{
	if (s_flacOn) TacFlacFree();
	else if (s_bgm) ov_clear(&s_vf);
	s_bgm = 0;
	s_flacOn = 0;
	s_bhave = s_bpos = 0;
	s_fhave = s_fpos = 0;
	s_bPrimed = 0;
	s_bgmPath[0] = 0;
	s_bgmScene = -1;
}

static void TacPauseMain(int pause)
{
	if (!og || !::IsWindow(og->GetSafeHwnd())) return;
	if (pause) {
		if (plf && !ps) {
			og->OnPause();
			if (ps) s_pausedMain = 1;
		}
	} else if (s_pausedMain) {
		s_pausedMain = 0;
		if (ps) og->OnPause();
	}
}

static int TacPullBgm(int& L, int& R)
{
	if (!s_bgm || s_flacOn) return 0;
	const int ch = s_bgmCh < 1 ? 1 : s_bgmCh;
	if (s_bpos + ch > s_bhave) {
		ogg_int64_t pos = ov_pcm_tell(&s_vf);
		if (pos >= s_loopB || pos < 0)
			ov_pcm_seek(&s_vf, s_loopA);
		int bs = 0;
		long r = ov_read(&s_vf, (char*)s_bpcm, (int)sizeof(s_bpcm), 0, 2, 1, &bs);
		if (r <= 0) {
			ov_pcm_seek(&s_vf, s_loopA);
			r = ov_read(&s_vf, (char*)s_bpcm, (int)sizeof(s_bpcm), 0, 2, 1, &bs);
			if (r <= 0) return 0;
		}
		s_bhave = (int)(r / (int)sizeof(short));
		s_bpos = 0;
		ogg_int64_t now = ov_pcm_tell(&s_vf);
		if (now > s_loopB) {
			int over = (int)(now - s_loopB);
			int frames = s_bhave / ch;
			if (over > 0 && over < frames)
				s_bhave = (frames - over) * ch;
		}
	}
	if (s_bpos + ch > s_bhave) return 0;
	if (ch == 1) {
		L = R = ((int)s_bpcm[s_bpos++]) << 8;
	} else {
		L = ((int)s_bpcm[s_bpos]) << 8;
		R = ((int)s_bpcm[s_bpos + 1]) << 8;
		s_bpos += ch;
	}
	return 1;
}

static int TacPullFlacSample(int& L, int& R)
{
	if (!s_flacOn || !s_fdec) return 0;
	const int ch = s_fch < 1 ? 1 : s_fch;
	if (s_fpos + ch > s_fhave) {
		if (!TacFlacFill()) return 0;
	}
	if (s_fpos + ch > s_fhave) return 0;
	if (ch == 1) {
		L = R = s_fpcm[s_fpos++];
	} else {
		L = s_fpcm[s_fpos];
		R = s_fpcm[s_fpos + 1];
		s_fpos += ch;
	}
	return 1;
}

static int TacPullBgmOut(int& L, int& R)
{
	const int hz = s_outHz >= 8000 ? s_outHz : TAC_RATE_OGG;
	float step = (float)s_bgmRate / (float)hz * s_tempo;
	if (step < 0.05f) step = 1.f;
	if (!s_bPrimed) {
		const int primed = s_flacOn ? TacPullFlacSample(s_bCurL, s_bCurR) : TacPullBgm(s_bCurL, s_bCurR);
		if (!primed) return 0;
		const int nxt = s_flacOn ? TacPullFlacSample(s_bNextL, s_bNextR) : TacPullBgm(s_bNextL, s_bNextR);
		if (!nxt) { s_bNextL = s_bCurL; s_bNextR = s_bCurR; }
		s_bFrac = 0;
		s_bPrimed = 1;
	}
	float a = s_bFrac;
	if (a < 0) a = 0;
	if (a > 1.f) a = 1.f;
	L = (int)((float)s_bCurL + ((float)s_bNextL - (float)s_bCurL) * a);
	R = (int)((float)s_bCurR + ((float)s_bNextR - (float)s_bCurR) * a);
	s_bFrac += step;
	while (s_bFrac >= 1.f) {
		s_bFrac -= 1.f;
		s_bCurL = s_bNextL;
		s_bCurR = s_bNextR;
		const int nxt = s_flacOn ? TacPullFlacSample(s_bNextL, s_bNextR) : TacPullBgm(s_bNextL, s_bNextR);
		if (!nxt) { s_bNextL = s_bCurL; s_bNextR = s_bCurR; }
	}
	return 1;
}

void TacBgmTempo(float goal)
{
	TacLock lk;
	if (goal < 1.f) goal = 1.f;
	if (goal > 2.f) goal = 2.f;
	s_tempoGoal = goal;
}

void TacBgmFadeOut()
{
	TacLock lk;
	if (!s_bgm || s_bgmOutTotal > 0) return;
	s_bgmOutTotal = (s_outHz >= 8000 ? s_outHz : TAC_RATE_OGG) * 2;
	s_bgmOut = s_bgmOutTotal;
}

static void TacPut24(unsigned char* p, int v)
{
	if (v > 8388607) v = 8388607;
	if (v < -8388608) v = -8388608;
	p[0] = (unsigned char)v;
	p[1] = (unsigned char)(v >> 8);
	p[2] = (unsigned char)(v >> 16);
}

static void TacMix(void* dst, int frames)
{
	const int fb = s_frameBytes >= 4 ? s_frameBytes : 4;
	const int hz = s_outHz >= 8000 ? s_outHz : TAC_RATE_OGG;
	memset(dst, 0, (size_t)frames * (size_t)fb);
	if (frames > 0 && s_tempo != s_tempoGoal) {
		float dt = (float)frames / (float)hz;
		float k = 1.f - expf(-dt / 1.35f);
		s_tempo += (s_tempoGoal - s_tempo) * k;
	}
	if (s_bgm) {
		const float g0 = 0.07f * (float)s_bgmPct;
		const int fadeN = hz / 40;
		int holdL = 0, holdR = 0;
		for (int f = 0; f < frames; f++) {
			int L = holdL, R = holdR;
			if (TacPullBgmOut(L, R)) { holdL = L; holdR = R; }
			float g = g0;
			if (s_bgmFade > 0 && fadeN > 0) {
				float in = 1.f - (float)s_bgmFade / (float)fadeN;
				if (in < 0.f) in = 0.f;
				g *= in;
				s_bgmFade--;
			}
			if (s_bgmOutTotal > 0) {
				if (s_bgmOut > 0) {
					g *= (float)s_bgmOut / (float)s_bgmOutTotal;
					s_bgmOut--;
				} else g = 0.f;
			}
			int l = (int)((float)L * g);
			int r = (int)((float)R * g);
			if (fb >= 6) {
				unsigned char* p = (unsigned char*)dst + (size_t)f * 6;
				TacPut24(p, l);
				TacPut24(p + 3, r);
			} else {
				short* s = (short*)dst;
				l >>= 8;
				r >>= 8;
				if (l > 32767) l = 32767; if (l < -32768) l = -32768;
				if (r > 32767) r = 32767; if (r < -32768) r = -32768;
				s[f * 2] = (short)l;
				s[f * 2 + 1] = (short)r;
			}
		}
	}
}

static DWORD WINAPI TacAudioThread(LPVOID)
{
	SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
	while (InterlockedCompareExchange(&s_run, 0, 0)) {
		{
			TacLock lk;
			TacAudioPump();
		}
		Sleep(4);
	}
	return 0;
}

int TacAudioOnThread()
{
	return s_th != NULL && s_run != 0;
}

static int s_sfxBuilt = 0;

void TacAudioStart(void* hwnd)
{
	TacCsInit();
	s_hwnd = (HWND)hwnd;
	TacEnsureDs(s_hwnd);
	s_sfxHz = savedata.tacBgmHires ? TAC_RATE_HI : TAC_RATE_CD;
	if (s_sfxBuilt && s_builtHz != s_sfxHz) {
		PcmRewind();
		for (int i = 0; i < TS_N; i++) {
			s_clip[i].pcm = NULL;
			s_clip[i].play = NULL;
			s_clip[i].n = s_clip[i].playN = 0;
		}
		for (int i = 0; i < TAC_VOICES; i++) {
			if (s_voice[i].buf) { s_voice[i].buf->Stop(); s_voice[i].buf->Release(); s_voice[i].buf = NULL; }
			s_voice[i].frames = 0;
		}
		s_sfxBuilt = 0;
	}
	if (!s_sfxBuilt) {
		PcmRewind();
		for (int i = 0; i < TS_N; i++) {
			s_clip[i].pcm = NULL;
			s_clip[i].play = NULL;
			s_clip[i].n = s_clip[i].playN = 0;
		}
		TacSynthAll();
		int miss = 0;
		for (int i = 0; i < TS_N; i++) if (!s_clip[i].play) { miss = 1; break; }
		if (miss) {
			TacLoadPack();
			TacSynthAll();
		}
		s_sfxBuilt = 1;
		s_builtHz = s_sfxHz;
	}
	TacBgmScene(TAC_BGM_HUB);
	if (!s_buf) {
		s_outHz = savedata.tacBgmHires ? TAC_RATE_HI : TAC_RATE_OGG;
		s_outBits = savedata.tacBgmHires ? 24 : 16;
		s_frameBytes = savedata.tacBgmHires ? 6 : 4;
	}
	int bgm = s_bgm;
	if (!TacEnsureBuf((HWND)hwnd)) {
		if (bgm) {
			TacLock lk;
			TacCloseBgm();
		}
		return;
	}
	if (!s_th) {
		InterlockedExchange(&s_run, 1);
		s_th = CreateThread(NULL, 0, TacAudioThread, NULL, 0, NULL);
		if (!s_th) InterlockedExchange(&s_run, 0);
	}
	if (bgm) TacPauseMain(1);
}

void TacAudioStop()
{
	InterlockedExchange(&s_run, 0);
	if (s_th) {
		// ポンプがロックを持ったまま戻らないときに、ここで同じロックを取ると
		// UI が死ぬ。窓は先に隠れているので、プロセスだけが exe を掴んで残る。
		if (WaitForSingleObject(s_th, 2000) != WAIT_OBJECT_0) {
			TacPauseMain(0);
			return;
		}
		CloseHandle(s_th);
		s_th = NULL;
	}
	TacPauseMain(0);
	TacLock lk;
	for (int i = 0; i < TAC_VOICES; i++) {
		if (s_voice[i].buf) { s_voice[i].buf->Stop(); s_voice[i].buf->Release(); s_voice[i].buf = NULL; }
	}
	if (s_buf) { s_buf->Stop(); s_buf->Release(); s_buf = NULL; }
	if (s_ds) { s_ds->Release(); s_ds = NULL; }
	s_started = 0;
	TacCloseBgm();
	memset(s_voice, 0, sizeof(s_voice));
}

static int TacSfxBuf(TacVoice& v, int frames)
{
	DWORD bytes = (DWORD)frames * 4;
	if (bytes < 4) bytes = 4;
	if (v.buf && v.frames == frames) return 1;
	if (v.buf) { v.buf->Stop(); v.buf->Release(); v.buf = NULL; }
	WAVEFORMATEX wfx = {};
	wfx.wFormatTag = WAVE_FORMAT_PCM;
	wfx.nChannels = 2;
	const int hz = s_builtHz >= 8000 ? s_builtHz : (s_sfxHz >= 8000 ? s_sfxHz : TAC_RATE_CD);
	wfx.nSamplesPerSec = (DWORD)hz;
	wfx.wBitsPerSample = 16;
	wfx.nBlockAlign = 4;
	wfx.nAvgBytesPerSec = (DWORD)hz * 4;
	DSBUFFERDESC d = {};
	d.dwSize = sizeof(d);
	d.dwFlags = DSBCAPS_CTRLVOLUME | DSBCAPS_GLOBALFOCUS | DSBCAPS_LOCSOFTWARE;
	d.dwBufferBytes = bytes;
	d.lpwfxFormat = &wfx;
	if (FAILED(s_ds->CreateSoundBuffer(&d, &v.buf, NULL)) || !v.buf) return 0;
	v.buf->SetVolume(SeDb(s_sePct));
	v.frames = frames;
	return 1;
}

static void TacSfxPlay(const short* pcm, int frames)
{
	if (!pcm || frames < 1 || !s_ds) return;
	int slot = -1;
	int steal = 0;
	DWORD stealAt = 0;
	for (int i = 0; i < TAC_VOICES; i++) {
		if (!s_voice[i].buf) { slot = i; break; }
		DWORD st = 0, pos = 0;
		s_voice[i].buf->GetStatus(&st);
		if (!(st & DSBSTATUS_PLAYING)) { slot = i; break; }
		s_voice[i].buf->GetCurrentPosition(&pos, NULL);
		if (slot < 0 || pos >= stealAt) { steal = i; stealAt = pos; }
	}
	if (slot < 0) slot = steal;
	TacVoice& v = s_voice[slot];
	if (!TacSfxBuf(v, frames)) return;
	v.buf->Stop();
	void* p1 = NULL; void* p2 = NULL; DWORD n1 = 0, n2 = 0;
	DWORD bytes = (DWORD)frames * 4;
	if (FAILED(v.buf->Lock(0, bytes, &p1, &n1, &p2, &n2, 0))) return;
	if (p1 && n1) memcpy(p1, pcm, n1);
	if (p2 && n2) memcpy(p2, (char*)pcm + n1, n2);
	v.buf->Unlock(p1, n1, p2, n2);
	v.buf->SetCurrentPosition(0);
	v.buf->Play(0, 0, 0);
}

void TacSfx(int id)
{
	TacLock lk;
	if (id < 0 || id >= TS_N || !s_clip[id].play || !s_ds) return;
	if (id == TS_CURSOR) {
		DWORD n = GetTickCount();
		if (s_cursorAt && (DWORD)(n - s_cursorAt) < 40) return;
		s_cursorAt = n;
	}
	if (id == TS_HOVER_BASE || id == TS_HOVER_SHOP || id == TS_HOVER_GAME) {
		DWORD n = GetTickCount();
		if (s_hoverAt && (DWORD)(n - s_hoverAt) < 48) return;
		s_hoverAt = n;
	}
	TacSfxPlay(s_clip[id].play, s_clip[id].playN);
}

void TacSfxSummon(int phase, int fx)
{
	if (phase < 0) phase = 0;
	if (phase > 2) phase = 2;
	if (fx < 0) fx = 0;
	if (fx > 11) fx = 11;
	TacSfx(TS_SUM_IN + phase * 12 + fx);
}

void TacSfxCast(int element)
{
	TacSfx(CastId(element));
}

void TacSfxMotion(int skill, int kind, int element, int style)
{
	// 奥義でも魔法・回復・強化は種類と属性の音で鳴らす。剣の閃きは物理の奥義だけ。
	if (otac::IsCraftId(skill) && kind == otac::SK_PHYS) {
		TacSfx(otac::IsCraftSuper(skill) ? TS_CRAFT_ULT : TS_CRAFT_SW);
		return;
	}
	if (kind == otac::SK_HEAL) {
		if (skill >= 0 && otac::SkillInfo(skill).effect == otac::EF_RAISE) TacSfx(TS_CAST_RAISE);
		else TacSfx(TS_CAST_HEAL);
		return;
	}
	if (kind == otac::SK_BUFF) { TacSfx(TS_CAST_BUFF); return; }
	if (kind == otac::SK_MAGIC) { TacSfxCast(element); return; }
	if (style == otac::AS_SHOOT || style == otac::AS_SHOOT1) { TacSfx(TS_BOW); return; }
	if (style == otac::AS_CHOP2) { TacSfx(TS_SW_CHOP); return; }
	if (style == otac::AS_STAB) { TacSfx(TS_SW_STAB); return; }
	if (style == otac::AS_PUNCH) { TacSfx(TS_SW_PUNCH); return; }
	if (style == otac::AS_SPIN) { TacSfx(TS_SW_SPIN); return; }
	if (style == otac::AS_BITE) { TacSfx(TS_SW_BITE); return; }
	if (style == otac::AS_CAST) { TacSfxCast(element); return; }
	TacSfx(TS_SWING);
}

void TacSfxHit(int skill, int kind, int element, int style, int ally)
{
	if (otac::IsCraftId(skill) && (kind == otac::SK_PHYS || (kind == otac::SK_MAGIC && otac::IsCraftSuper(skill)))) {
		TacSfx(otac::IsCraftSuper(skill) ? TS_CRAFT_ULT : TS_CRAFT_HIT);
		return;
	}
	if (kind == otac::SK_HEAL) {
		if (skill >= 0 && otac::SkillInfo(skill).effect == otac::EF_RAISE) TacSfx(TS_RAISE);
		else TacSfx(TS_HEAL);
		return;
	}
	if (kind == otac::SK_BUFF) { TacSfx(TS_BUFF); return; }
	if (kind == otac::SK_MAGIC) { TacSfx(HitId(element, style)); return; }
	if (ally) { TacSfx(TS_HURT); return; }
	TacSfx(HitId(element, style));
}

void TacSfxMiss(int kind, int style)
{
	if (kind == otac::SK_MAGIC || kind == otac::SK_HEAL || kind == otac::SK_BUFF) { TacSfx(TS_MISS_MAGIC); return; }
	if (style == otac::AS_SHOOT || style == otac::AS_SHOOT1) { TacSfx(TS_MISS_RANGE); return; }
	TacSfx(TS_MISS);
}

void TacSfxStatus(int effect, int blocked)
{
	if (blocked) { TacSfx(TS_BLOCK); return; }
	if (effect == otac::EF_POISON) TacSfx(TS_POISON);
	else if (effect == otac::EF_SLEEP) TacSfx(TS_SLEEP);
	else if (effect == otac::EF_STUN) TacSfx(TS_STUN);
	else if (effect == otac::EF_CONFUSE) TacSfx(TS_CONFUSE);
	else if (effect == otac::EF_SLOW) TacSfx(TS_SLOW);
	else if (effect == otac::EF_DEFDOWN) TacSfx(TS_DEFDOWN);
	else if (effect == otac::EF_CLEANSE) TacSfx(TS_CLEANSE);
}

void TacAudioPump()
{
	if (!s_buf || !s_bytes) return;
	static unsigned char tmp[96000 * 3];
	const int fb = s_frameBytes >= 4 ? s_frameBytes : 4;
	const int hz = s_outHz >= 8000 ? s_outHz : TAC_RATE_OGG;
	const int chunkMax = (int)sizeof(tmp);
	const int target = (int)s_bytes - (hz * fb / 5);
	for (int pass = 0; pass < 4; pass++) {
		DWORD play = 0, wrt = 0;
		if (s_started) {
			if (FAILED(s_buf->GetCurrentPosition(&play, &wrt))) return;
		}
		int queued = (int)s_write - (int)play;
		if (queued < 0) queued += (int)s_bytes;
		// アクティブ切替で再生位置が戻って見える。ここで Stop すると音が飛ぶので、この周は書かない。
		if (s_started && queued > (int)s_bytes - 8192)
			return;
		int need = target - queued;
		if (need < 4096) break;
		if (need > chunkMax) need = chunkMax;
		int freeB = (int)s_bytes - queued - 2048;
		if (need > freeB) need = freeB;
		if (fb > 1) need -= need % fb;
		if (need < fb) break;
		TacMix(tmp, need / fb);
		void* p1 = NULL; void* p2 = NULL; DWORD n1 = 0, n2 = 0;
		if (FAILED(s_buf->Lock(s_write, (DWORD)need, &p1, &n1, &p2, &n2, 0))) break;
		if (p1 && n1) memcpy(p1, tmp, n1);
		if (p2 && n2) memcpy(p2, (char*)tmp + n1, n2);
		s_buf->Unlock(p1, n1, p2, n2);
		s_write = (s_write + (DWORD)need) % s_bytes;
	}
	if (!s_started) {
		s_buf->Play(0, 0, DSBPLAY_LOOPING);
		s_started = 1;
	}
}

void TacAudioReleaseBgmForUpdate()
{
	if (!s_run) return;
	TacLock lk;
	const int savedScene = s_bgmScene;
	TacCloseBgm();
	s_bgmScene = savedScene;
}

void TacAudioApplyQuality()
{
	const int hires = savedata.tacBgmHires ? 1 : 0;
	const int hz = hires ? TAC_RATE_HI : TAC_RATE_CD;
	int scene = TAC_BGM_HUB;
	const int running = s_run ? 1 : 0;
	{
		TacLock lk;
		if (s_bgmScene >= 0) scene = s_bgmScene;
		s_sfxHz = hz;
		if (s_sfxBuilt && s_builtHz != hz) {
			for (int i = 0; i < TAC_VOICES; i++) {
				if (s_voice[i].buf) { s_voice[i].buf->Stop(); s_voice[i].buf->Release(); s_voice[i].buf = NULL; }
				s_voice[i].frames = 0;
			}
			PcmRewind();
			for (int i = 0; i < TS_N; i++) {
				s_clip[i].pcm = NULL;
				s_clip[i].play = NULL;
				s_clip[i].n = s_clip[i].playN = 0;
			}
			TacSynthAll();
			s_sfxBuilt = 1;
			s_builtHz = hz;
		}
		if (running) {
			if (s_buf) { s_buf->Stop(); s_buf->Release(); s_buf = NULL; }
			s_bytes = 0;
			s_started = 0;
			s_write = 0;
			TacCloseBgm();
		}
	}
	if (!running) return;
	TacBgmScene(scene);
	if (!s_buf) {
		s_outHz = hires ? TAC_RATE_HI : TAC_RATE_OGG;
		s_outBits = hires ? 24 : 16;
		s_frameBytes = hires ? 6 : 4;
		TacEnsureBuf(s_hwnd);
	}
}
