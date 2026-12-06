#include "stdafx.h"
#include "CPromptAnalyze.h"
#include "CPromptEngine.h"
#include "CMediaPlayerDlg.h"
#include "oggDlg.h"
#include "PlayList.h"
#include <cmath>

extern COggDlg* og;
extern CPlayList* pl;
extern CMediaPlayerDlg* mp;
extern int plcnt;
extern int plf;
extern save savedata;

volatile LONG g_mpPromptAnalyzeOnly = 0;

namespace {

const double kHopSec = 0.05;       // 50ms
const int    kMaxFrames = 12000;   // ~10分
const int    kMaxOutChars = 14000; // 4分×200-400コマンド想定
const int    kMaxPending = 512 * 1024;
const int    kFftN = 2048;
const int    kMaxOnset = 60000;    // 10ms。テンポ用
const int    kHopMonoCap = 16384;

struct AnaState {
	float rms[kMaxFrames];
	float bass[kMaxFrames];   // 20–250Hz のエネルギー比
	float mid[kMaxFrames];    // 250–2000Hz
	float tre[kMaxFrames];    // 2–16kHz
	float cen[kMaxFrames];    // スペクトル重心 Hz
	float flux[kMaxFrames];
	float flat[kMaxFrames];   // スペクトル平坦度 0..1
	float wide[kMaxFrames];   // サイド / (ミッド+サイド)
	float vocal[kMaxFrames];  // 中域が倍音的な度合い
	double chroma[12];
	double chromaLo[12];
	int nFrames = 0;
	int rate = 44100;
	int ch = 2;
	int bits = 16;
	uint8_t pending[kMaxPending];
	int pendingN = 0;
	double pendingSamples = 0;
	BOOL active = FALSE;
};

AnaState g_ana;
float g_pctTmp[kMaxFrames];
int g_anaMode = MP_ANA_BALANCED;
double g_anaExpectSec = 0;
MpPromptAnalyzeProgressCb g_anaProgCb = nullptr;
void* g_anaProgUser = nullptr;
int g_anaLastPct = -1;

static void ReportProgress(int pct, LPCTSTR status)
{
	if (pct < 0) pct = 0;
	if (pct > 100) pct = 100;
	// 描画負荷を抑えるため 2% 刻み(完了・開始は常に通知)
	if (pct != 0 && pct != 100 && pct == g_anaLastPct) return;
	if (pct != 0 && pct != 100 && g_anaLastPct >= 0 && pct < g_anaLastPct + 2 && (status == nullptr || !*status))
		return;
	g_anaLastPct = pct;
	if (g_anaProgCb)
		g_anaProgCb(pct, status ? status : _T(""), g_anaProgUser);
}

static float g_fftRe[kFftN];
static float g_fftIm[kFftN];
static float g_prevMag[kFftN / 2];
static int g_fftRev[kFftN];
static int g_fftRevN = 0;
static float g_hopMono[kHopMonoCap];
static float g_onset[kMaxOnset];
static int g_onsetN = 0;

static void AnaClear()
{
	g_ana.nFrames = 0;
	g_ana.pendingN = 0;
	g_ana.pendingSamples = 0;
	g_ana.rate = 44100;
	g_ana.ch = 2;
	g_ana.bits = 16;
	for (int i = 0; i < 12; ++i) {
		g_ana.chroma[i] = 0;
		g_ana.chromaLo[i] = 0;
	}
	memset(g_prevMag, 0, sizeof(g_prevMag));
	g_onsetN = 0;
}

static float Log2f(float x)
{
	return logf(x) * 1.44269504f;
}

static void EnsureFftRev()
{
	if (g_fftRevN == kFftN) return;
	g_fftRevN = kFftN;
	int bits = 0;
	for (int t = kFftN; t > 1; t >>= 1) ++bits;
	for (int i = 0; i < kFftN; ++i) {
		int r = 0, x = i;
		for (int b = 0; b < bits; ++b) {
			r = (r << 1) | (x & 1);
			x >>= 1;
		}
		g_fftRev[i] = r;
	}
}

static void FftForward2048(float* re, float* im)
{
	EnsureFftRev();
	for (int i = 0; i < kFftN; ++i) {
		const int j = g_fftRev[i];
		if (j <= i) continue;
		const float tr = re[i]; re[i] = re[j]; re[j] = tr;
		const float ti = im[i]; im[i] = im[j]; im[j] = ti;
	}
	for (int len = 2; len <= kFftN; len <<= 1) {
		const float ang = -6.2831853f / (float)len;
		const float wlenRe = cosf(ang);
		const float wlenIm = sinf(ang);
		const int half = len >> 1;
		for (int i = 0; i < kFftN; i += len) {
			float wr = 1.f, wi = 0.f;
			for (int j = 0; j < half; ++j) {
				const int a = i + j;
				const int b = a + half;
				const float tr = wr * re[b] - wi * im[b];
				const float ti = wr * im[b] + wi * re[b];
				re[b] = re[a] - tr;
				im[b] = im[a] - ti;
				re[a] += tr;
				im[a] += ti;
				const float nwr = wr * wlenRe - wi * wlenIm;
				wi = wr * wlenIm + wi * wlenRe;
				wr = nwr;
			}
		}
	}
}

static int BytesPerSample(int bits)
{
	if (bits == 24) return 3;
	if (bits == 32) return 4;
	return 2;
}

static float SampleAt(const uint8_t* p, int bits)
{
	if (bits == 32) {
		const float* f = (const float*)p;
		float v = *f;
		if (v < -1.f) v = -1.f;
		if (v > 1.f) v = 1.f;
		return v;
	}
	if (bits == 24) {
		int v = (int)((unsigned)p[0] | ((unsigned)p[1] << 8) | ((unsigned)p[2] << 16));
		if (v & 0x800000) v |= ~0xFFFFFF;
		return (float)v / 8388608.f;
	}
	const short* s = (const short*)p;
	return (float)(*s) / 32768.f;
}

static void AnaPushFrame(float rms, float bass, float mid, float tre, float cen, float flux, float flat, float wide, float vocal)
{
	if (g_ana.nFrames >= kMaxFrames) return;
	const int i = g_ana.nFrames;
	g_ana.rms[i] = rms;
	g_ana.bass[i] = bass;
	g_ana.mid[i] = mid;
	g_ana.tre[i] = tre;
	g_ana.cen[i] = cen;
	g_ana.flux[i] = flux;
	g_ana.flat[i] = flat;
	g_ana.wide[i] = wide;
	g_ana.vocal[i] = vocal;
	g_ana.nFrames++;
	const double done = g_ana.nFrames * kHopSec;
	int pct = 5;
	if (g_anaExpectSec > 0.5) {
		double r = done / g_anaExpectSec;
		if (r > 1.0) r = 1.0;
		pct = 5 + (int)(r * 90.0 + 0.5);
	}
	else {
		double p2 = g_ana.nFrames / 20.0;
		if (p2 > 90.0) p2 = 90.0;
		pct = 5 + (int)(p2 + 0.5);
	}
	ReportProgress(pct, LL14(L"解析中…", L"Analyzing...", L"Analyse...", L"Analisi...", L"Analizando...", L"분석 중…", L"分析中…", L"Analyzing...", L"Анализ...", L"Analysiere...", L"Analisando...", L"Bezig met analyse...", L"Analiza...", L"Analiz..."));
}

static void AnaProcessBytes(const uint8_t* data, int nbytes)
{
	if (!data || nbytes <= 0) return;
	const int bps = BytesPerSample(g_ana.bits);
	const int chn = (g_ana.ch < 1) ? 1 : g_ana.ch;
	const int frameBytes = bps * chn;
	if (frameBytes <= 0) return;
	int hopSamples = (int)(g_ana.rate * kHopSec + 0.5);
	if (hopSamples < 1) hopSamples = 1;

	int copy = nbytes;
	if (g_ana.pendingN + copy > kMaxPending)
		copy = kMaxPending - g_ana.pendingN;
	if (copy > 0) {
		memcpy(g_ana.pending + g_ana.pendingN, data, copy);
		g_ana.pendingN += copy;
	}

	while (g_ana.pendingN >= hopSamples * frameBytes
		&& g_ana.nFrames < kMaxFrames) {
		double sumSq = 0;
		double midE = 0, sideE = 0;
		const uint8_t* base = g_ana.pending;
		const int monoN = (hopSamples < kHopMonoCap) ? hopSamples : kHopMonoCap;
		const int monoStride = (hopSamples + monoN - 1) / monoN;
		int monoW = 0;
		for (int i = 0; i < hopSamples; ++i) {
			const uint8_t* fr = base + i * frameBytes;
			float mono;
			if (chn >= 2) {
				const float L = SampleAt(fr, g_ana.bits);
				const float R = SampleAt(fr + bps, g_ana.bits);
				const float mid = 0.5f * (L + R);
				const float side = 0.5f * (L - R);
				midE += (double)mid * (double)mid;
				sideE += (double)side * (double)side;
				mono = mid;
			} else {
				mono = SampleAt(fr, g_ana.bits);
			}
			sumSq += (double)mono * (double)mono;
			if ((i % monoStride) == 0 && monoW < kHopMonoCap)
				g_hopMono[monoW++] = mono;
		}
		const float rms = (float)sqrt(sumSq / (double)hopSamples);
		float wide = 0.f;
		if (midE + sideE > 1e-12)
			wide = (float)(sideE / (midE + sideE));

		const int subN = 5;
		if (monoW > 1) {
			for (int s = 0; s < subN && g_onsetN < kMaxOnset; ++s) {
				int a = s * monoW / subN;
				int b = (s + 1) * monoW / subN;
				if (b <= a) b = a + 1;
				if (b > monoW) b = monoW;
				double e = 0;
				float prev = g_hopMono[a];
				for (int k = a; k < b; ++k) {
					const float d = g_hopMono[k] - prev;
					e += (double)d * (double)d;
					prev = g_hopMono[k];
				}
				g_onset[g_onsetN++] = (float)sqrt(e / (double)(b - a));
			}
		}

		for (int i = 0; i < kFftN; ++i) {
			g_fftIm[i] = 0.f;
			if (monoW < 8) { g_fftRe[i] = 0.f; continue; }
			const int si = (monoW >= kFftN) ? (int)((double)i * (monoW - 1) / (double)(kFftN - 1)) : i;
			float s = (si < monoW) ? g_hopMono[si] : 0.f;
			const float w = 0.5f * (1.f - cosf(6.2831853f * (float)i / (float)(kFftN - 1)));
			g_fftRe[i] = s * w;
		}
		// N 点が hop 全体に広がるときはビン幅 = 1/hop。短い hop のゼロ詰めは元のサンプルレート。
		const float binHz = (monoW >= kFftN)
			? (float)g_ana.rate / (float)hopSamples
			: (float)g_ana.rate / (float)kFftN;
		FftForward2048(g_fftRe, g_fftIm);

		double eLo = 0, eMid = 0, eHi = 0, eAll = 0;
		double cNum = 0, cDen = 0;
		double logSum = 0, linSum = 0;
		double fluxAcc = 0;
		int nBin = 0;
		const int nMag = kFftN / 2;
		for (int bin = 1; bin < nMag; ++bin) {
			const float mag = sqrtf(g_fftRe[bin] * g_fftRe[bin] + g_fftIm[bin] * g_fftIm[bin]);
			const float hz = (float)bin * binHz;
			const float dmag = mag - g_prevMag[bin];
			if (dmag > 0.f) fluxAcc += dmag;
			g_prevMag[bin] = mag;
			if (hz < 20.f || hz > 16000.f) continue;
			eAll += mag;
			cNum += (double)hz * (double)mag;
			cDen += mag;
			linSum += mag;
			logSum += log((double)mag + 1e-12);
			++nBin;
			if (hz < 250.f) eLo += mag;
			else if (hz < 2000.f) eMid += mag;
			else eHi += mag;
			if (hz >= 55.f && hz <= 5000.f && rms > 0.004f) {
				int pc = (int)floorf(69.f + 12.f * Log2f(hz / 440.f) + 0.5f);
				pc %= 12;
				if (pc < 0) pc += 12;
				const double wgt = (double)mag * (double)rms;
				g_ana.chroma[pc] += wgt;
				if (hz < 180.f) g_ana.chromaLo[pc] += wgt;
			}
		}
		float loF = 0, midF = 0, hiF = 0, cen = 0, flat = 1, flux = 0;
		if (eAll > 1e-8) {
			loF = (float)(eLo / eAll);
			midF = (float)(eMid / eAll);
			hiF = (float)(eHi / eAll);
		}
		if (cDen > 1e-8) cen = (float)(cNum / cDen);
		if (nBin > 8 && linSum > 1e-8) {
			flat = (float)(exp(logSum / (double)nBin) / (linSum / (double)nBin));
			if (flat < 0.f) flat = 0.f;
			if (flat > 1.f) flat = 1.f;
			flux = (float)(fluxAcc / (double)nBin);
		}
		float vocal = midF * (1.f - flat);
		if (cen < 350.f || cen > 4200.f) vocal *= 0.45f;
		AnaPushFrame(rms, loF, midF, hiF, cen, flux, flat, wide, vocal);
		const int drop = hopSamples * frameBytes;
		const int rest = g_ana.pendingN - drop;
		if (rest > 0)
			memmove(g_ana.pending, g_ana.pending + drop, rest);
		g_ana.pendingN = rest;
	}
}

static CString FmtTime(double sec)
{
	if (sec < 0) sec = 0;
	const int s = (int)(sec + 0.5);
	CString t;
	if (s >= 60)
		t.Format(L"%d:%02d", s / 60, s % 60);
	else
		t.Format(L"%d", s);
	return t;
}

static CString CmdAt(LPCTSTR letters, double t0, double t1, int v0, int v1, BOOL hasVal, double periodSec = 0.0)
{
	CString s;
	if (periodSec > 0.001) {
		CString per = FmtTime(periodSec);
		CString o0 = FmtTime(t0);
		CString o1 = FmtTime(t1);
		if (!hasVal) {
			if (fabs(t1 - t0) < 0.25)
				s.Format(L"%%%s%s<%s>", letters, (LPCTSTR)per, (LPCTSTR)o0);
			else
				s.Format(L"%%%s%s<%s-%s>", letters, (LPCTSTR)per, (LPCTSTR)o0, (LPCTSTR)o1);
			return s;
		}
		if (fabs(t1 - t0) < 0.25)
			s.Format(L"%%%s%s<%s>[%d]", letters, (LPCTSTR)per, (LPCTSTR)o0, v0);
		else if (v0 == v1)
			s.Format(L"%%%s%s<%s-%s>[%d]", letters, (LPCTSTR)per, (LPCTSTR)o0, (LPCTSTR)o1, v0);
		else
			s.Format(L"%%%s%s<%s-%s>[%d-%d]", letters, (LPCTSTR)per, (LPCTSTR)o0, (LPCTSTR)o1, v0, v1);
		return s;
	}
	if (!hasVal) {
		if (fabs(t1 - t0) < 0.25)
			s.Format(L"@%s%s", letters, (LPCTSTR)FmtTime(t0));
		else
			s.Format(L"@%s%s-%s", letters, (LPCTSTR)FmtTime(t0), (LPCTSTR)FmtTime(t1));
		return s;
	}
	if (fabs(t1 - t0) < 0.25) {
		s.Format(L"@%s%s[%d]", letters, (LPCTSTR)FmtTime(t0), v0);
	}
	else if (v0 == v1) {
		s.Format(L"@%s%s-%s[%d]", letters, (LPCTSTR)FmtTime(t0), (LPCTSTR)FmtTime(t1), v0);
	}
	else {
		s.Format(L"@%s%s-%s[%d-%d]", letters, (LPCTSTR)FmtTime(t0), (LPCTSTR)FmtTime(t1), v0, v1);
	}
	return s;
}

// 解析時点の DS 音量(%)。パターン内の d 値は「この値=100」相対で書く。
// 例: 基準40%なら rel115 → 絶対46%（いきなり90%等に飛ばない）
static int g_dsBasePct = 100;

static int CurrentDsPercent()
{
	int ds = savedata.dsvol;
	if (og && ::IsWindow(og->m_dsval.GetSafeHwnd()))
		ds = og->m_dsval.GetPos();
	if (ds == 0) ds = 1;
	int pct = (int)(((double)ds + 499.0) * 2.0 / 10.0 + 0.5);
	if (pct < 1) pct = 1;
	if (pct > 100) pct = 100;
	return pct;
}

// rel: 100=現在のDS基準、115≈+15%（基準40なら約46）。絶対0..100に丸め。
static int ScaleDsRel(int rel)
{
	int v = (int)((double)g_dsBasePct * (double)rel / 100.0 + 0.5);
	if (v < 0) v = 0;
	if (v > 100) v = 100;
	return v;
}

static CString CmdDs(double t0, double t1, int rel0, int rel1)
{
	return CmdAt(L"d", t0, t1, ScaleDsRel(rel0), ScaleDsRel(rel1), TRUE, 0.0);
}

static BOOL AppendCmd(CString& out, const CString& cmd)
{
	if (cmd.IsEmpty()) return TRUE;
	const int add = cmd.GetLength() + (out.IsEmpty() ? 0 : 1);
	if (out.GetLength() + add > kMaxOutChars)
		return FALSE;
	if (!out.IsEmpty()) out += L' ';
	out += cmd;
	return TRUE;
}

static float MeanRange(const float* v, int n, int a, int b)
{
	if (!v || n <= 0) return 0;
	if (a < 0) a = 0;
	if (b >= n) b = n - 1;
	if (b < a) return 0;
	double s = 0;
	for (int i = a; i <= b; ++i) s += v[i];
	return (float)(s / (double)(b - a + 1));
}

static float Percentile(const float* src, int n, float p)
{
	if (!src || n <= 0) return 0;
	for (int i = 0; i < n; ++i) g_pctTmp[i] = src[i];
	// 簡易クイックソート風: 選択法で十分速い (n<=12000)
	for (int a = 0; a < n - 1; ++a) {
		int m = a;
		for (int b = a + 1; b < n; ++b)
			if (g_pctTmp[b] < g_pctTmp[m]) m = b;
		if (m != a) {
			float tmp = g_pctTmp[a];
			g_pctTmp[a] = g_pctTmp[m];
			g_pctTmp[m] = tmp;
		}
		// 百分位に必要な位置まで来たら打ち切り
		const int need = (int)((n - 1) * p + 0.5f);
		if (a >= need) break;
	}
	int i = (int)((n - 1) * p + 0.5f);
	if (i < 0) i = 0;
	if (i >= n) i = n - 1;
	return g_pctTmp[i];
}

static BOOL IsHealMode(int mode)
{
	return mode == MP_ANA_HEALING || mode == MP_ANA_RELAX
		|| mode == MP_ANA_SLEEP || mode == MP_ANA_YASURAGI
		|| mode == MP_ANA_AMBIENT;
}

// ---- 密な自動アレンジ生成 (4分で概ね200-400コマンド) ----
// DS: CmdDs（現在DS=100相対）
// EQ帯/拡張(N/K/I/S等): 100=中立
// FX r/c/y (oggDlg_ds / StdAfx コメント準拠):
//   0=オフ / 1-100=モードA(通常) / 101-200=モードB(別アルゴリズム)
//   r:A=リバーブ B=パンリバーブ
//   c:A=コーラス B=コーラスディストーション
//   y:A=ディレイ B=マルチディレイ(ピンポン)
// 環境 E/F: 空間プリセットは音色を大きく変えるので区間を絞って使う(常用しない)

static int ClampI(int v, int lo, int hi)
{
	if (v < lo) return lo;
	if (v > hi) return hi;
	return v;
}

static int ModeBias(int mode, int base, int comedy, int serious, int romantic, int intense, int chill, int electro, int orch, int retro, int cine)
{
	switch (mode) {
	case MP_ANA_COMEDY: return base + comedy;
	case MP_ANA_SERIOUS: return base + serious;
	case MP_ANA_ROMANTIC: return base + romantic;
	case MP_ANA_INTENSE: return base + intense;
	case MP_ANA_CHILL: return base + chill;
	case MP_ANA_ELECTRO: return base + electro;
	case MP_ANA_ORCHESTRAL: return base + orch;
	case MP_ANA_RETRO: return base + retro;
	case MP_ANA_CINEMATIC: return base + cine;
	case MP_ANA_ACOUSTIC: return base + (chill + serious) / 3;
	case MP_ANA_VOCAL: return base + romantic / 2;
	case MP_ANA_CLUB: return base + (intense + electro) / 2;
	case MP_ANA_AMBIENT: return base + chill;
	case MP_ANA_LIVE: return base + (orch + intense) / 3;
	case MP_ANA_SOFTPOP: return base + romantic / 3;
	case MP_ANA_HEALING: return base + chill / 2 - 2;
	case MP_ANA_RELAX: return base + chill / 2 - 1;
	case MP_ANA_SLEEP: return base + chill - 4;
	case MP_ANA_YASURAGI: return base + (chill + serious) / 4 - 2;
	default: return base; // BALANCED
	}
}

// FX モードA: 1-100 (0=オフ)。strengthPct=0..100
static int FxA(int strengthPct)
{
	if (strengthPct <= 0) return 0;
	return ClampI(strengthPct, 1, 100);
}
// FX モードB: 101-200。strengthPct=1..100 → 101..200
static int FxB(int strengthPct)
{
	if (strengthPct <= 0) return 0;
	return 100 + ClampI(strengthPct, 1, 100);
}

// 同じ系統(両方A / 両方B / 片方0)なら補間OK。A↔B跨ぎは瞬時切替。
static BOOL FxSameFamily(int a, int b)
{
	if (a == 0 || b == 0) return TRUE;
	const BOOL aB = (a > 100);
	const BOOL bB = (b > 100);
	return aB == bB;
}

struct ModeFxPref {
	int envId;       // E: 0=使わない
	int envAmt;      // F: かかり UIスケール 0-200 (内部は /2)
	int revA;        // 静かな所の通常リバーブ目安
	int revB;        // 特殊区間のパンリバーブ強さ(0=使わない)
	int choA;
	int choB;        // コーラスディスト
	int dlyA;
	int dlyB;        // マルチディレイ
	int clarity;     // N オフセット
	int density;     // I
	int spatial;     // S
	int balHi;       // K (100中立、大=高域寄り)
};

static ModeFxPref ModePrefs(int mode)
{
	// 環境番号は oggDlg_ds.cpp の環境音響コメントに合わせる
	// revB/choB/dlyB>0 → 101-200系(パンリバーブ/コーラスディスト/マルチディレイ)を多用
	ModeFxPref p = {};
	switch (mode) {
	case MP_ANA_COMEDY:
		p = { 33, 90, 30, 20, 40, 30, 40, 55, 8, 4, 8, 6 };
		break;
	case MP_ANA_SERIOUS:
		p = { 3, 130, 60, 45, 18, 0, 12, 0, 0, 8, 6, -6 };
		break;
	case MP_ANA_ROMANTIC:
		p = { 32, 110, 55, 30, 50, 20, 20, 15, 6, 4, 12, 4 };
		break;
	case MP_ANA_INTENSE:
		p = { 6, 100, 25, 35, 30, 50, 35, 50, 12, 10, 10, 8 };
		break;
	case MP_ANA_CHILL:
		p = { 7, 100, 50, 25, 35, 0, 12, 10, 0, 2, 8, -4 };
		break;
	case MP_ANA_ELECTRO:
		p = { 81, 120, 20, 40, 25, 55, 30, 65, 10, 6, 14, 8 };
		break;
	case MP_ANA_ORCHESTRAL:
		p = { 31, 140, 70, 50, 12, 0, 10, 15, 2, 10, 14, 0 };
		break;
	case MP_ANA_RETRO:
		p = { 62, 100, 40, 20, 55, 40, 25, 20, 0, 4, 6, -2 };
		break;
	case MP_ANA_CINEMATIC:
		p = { 34, 130, 50, 55, 25, 15, 20, 35, 4, 8, 12, 2 };
		break;
	case MP_ANA_ACOUSTIC:
		p = { 7, 80, 45, 20, 20, 0, 10, 0, 4, 4, 8, -4 };
		break;
	case MP_ANA_VOCAL:
		p = { 32, 70, 40, 15, 30, 15, 15, 10, 12, 2, 6, 4 };
		break;
	case MP_ANA_CLUB:
		p = { 81, 100, 18, 35, 25, 45, 35, 60, 10, 8, 12, 6 };
		break;
	case MP_ANA_AMBIENT:
		p = { 7, 120, 60, 30, 25, 0, 8, 15, -2, 4, 10, -6 };
		break;
	case MP_ANA_LIVE:
		p = { 6, 110, 45, 40, 25, 20, 20, 25, 6, 6, 12, 4 };
		break;
	case MP_ANA_SOFTPOP:
		p = { 32, 80, 40, 15, 35, 20, 15, 10, 4, 4, 8, 2 };
		break;
	case MP_ANA_HEALING:
		p = { 7, 110, 55, 0, 25, 0, 6, 0, 0, 4, 6, -4 };
		break;
	case MP_ANA_RELAX:
		p = { 7, 90, 50, 0, 18, 0, 5, 0, 0, 2, 4, -2 };
		break;
	case MP_ANA_SLEEP:
		p = { 3, 100, 60, 0, 12, 0, 0, 0, -4, 2, 2, -6 };
		break;
	case MP_ANA_YASURAGI:
		p = { 7, 100, 55, 0, 20, 0, 5, 0, 0, 4, 6, -4 };
		break;
	default: // BALANCED: FX B は控えめだがゼロにはしない
		p = { 7, 50, 35, 15, 25, 10, 20, 12, 2, 2, 4, 0 };
		break;
	}
	return p;
}

struct SongPortrait {
	float bpm;
	int keyRoot;
	int minor;
	float keyConf;
	float bright;
	float bassW;
	float midW;
	float airW;
	float harm;
	float groove;
	float width;
	float dyn;
	float vocalish;
	int inferred;
};

static const wchar_t* kPcName[12] = {
	L"C", L"C#", L"D", L"D#", L"E", L"F", L"F#", L"G", L"G#", L"A", L"A#", L"B"
};

static float Corr12(const double* a, const float* b)
{
	double ma = 0, mb = 0;
	for (int i = 0; i < 12; ++i) { ma += a[i]; mb += (double)b[i]; }
	ma /= 12.0; mb /= 12.0;
	double num = 0, da = 0, db = 0;
	for (int i = 0; i < 12; ++i) {
		const double x = a[i] - ma;
		const double y = (double)b[i] - mb;
		num += x * y;
		da += x * x;
		db += y * y;
	}
	if (da < 1e-12 || db < 1e-12) return 0.f;
	return (float)(num / sqrt(da * db));
}

static float OnsetCorr(const float* env, int n, int lag)
{
	if (!env || lag < 1 || lag >= n - 4) return 0.f;
	const int stride = (n > 8000) ? 2 : 1;
	double mean = 0;
	int cnt = 0;
	for (int i = 0; i < n; i += stride) { mean += env[i]; ++cnt; }
	if (cnt < 1) return 0.f;
	mean /= (double)cnt;
	double num = 0, d0 = 0, d1 = 0;
	for (int i = 0; i + lag < n; i += stride) {
		const double a = (double)env[i] - mean;
		const double b = (double)env[i + lag] - mean;
		num += a * b;
		d0 += a * a;
		d1 += b * b;
	}
	if (d0 < 1e-12 || d1 < 1e-12) return 0.f;
	return (float)(num / sqrt(d0 * d1));
}

static float EstimateBpm()
{
	const float* env = nullptr;
	int n = 0;
	double step = kHopSec;
	if (g_onsetN > 400) { env = g_onset; n = g_onsetN; step = 0.01; }
	else if (g_ana.nFrames > 80) { env = g_ana.flux; n = g_ana.nFrames; step = kHopSec; }
	else return 0.f;
	const int lagMin = (int)(60.0 / 180.0 / step + 0.5);
	const int lagMax = (int)(60.0 / 60.0 / step + 0.5);
	float best = 0.f;
	int bestLag = 0;
	for (int lag = lagMin; lag <= lagMax && lag < n / 2; ++lag) {
		const float score = OnsetCorr(env, n, lag) + 0.35f * OnsetCorr(env, n, lag * 2);
		if (score > best) { best = score; bestLag = lag; }
	}
	if (bestLag <= 0 || best < 0.12f) return 0.f;
	return (float)(60.0 / ((double)bestLag * step));
}

static void ReadKey(int& root, int& minor, float& conf)
{
	static const float kMaj[12] = { 6.35f, 2.23f, 3.48f, 2.33f, 4.38f, 4.09f, 2.52f, 5.19f, 2.39f, 3.66f, 2.29f, 2.88f };
	static const float kMin[12] = { 6.33f, 2.68f, 3.52f, 5.38f, 2.60f, 3.53f, 2.54f, 4.75f, 3.98f, 2.69f, 3.34f, 3.17f };
	double mix[12];
	double sum = 0;
	for (int i = 0; i < 12; ++i) {
		mix[i] = g_ana.chroma[i] + 0.45 * g_ana.chromaLo[i];
		sum += mix[i];
	}
	root = 0;
	minor = 0;
	conf = 0.f;
	if (sum < 1e-6) return;
	float best = -2.f, second = -2.f;
	for (int r = 0; r < 12; ++r) {
		double rot[12];
		for (int i = 0; i < 12; ++i) rot[i] = mix[(i + r) % 12];
		const float cMaj = Corr12(rot, kMaj);
		const float cMin = Corr12(rot, kMin);
		const float c = (cMaj >= cMin) ? cMaj : cMin;
		const int isMin = (cMin > cMaj) ? 1 : 0;
		if (c > best) { second = best; best = c; root = r; minor = isMin; }
		else if (c > second) second = c;
	}
	conf = best - second;
	if (conf < 0.f) conf = 0.f;
	if (best < 0.12f) conf = 0.f;
}

static int InferMode(const SongPortrait& s)
{
	if (s.bpm >= 118.f && s.bassW >= 0.26f && s.groove >= 2.2f) return MP_ANA_CLUB;
	if (s.bpm >= 120.f && s.airW >= 0.16f && s.groove >= 2.4f && s.harm < 0.55f) return MP_ANA_ELECTRO;
	if (s.vocalish >= 0.22f && s.midW >= 0.28f && s.groove < 3.5f) return MP_ANA_VOCAL;
	if (s.harm >= 0.62f && s.dyn >= 2.4f && s.groove < 1.8f)
		return s.minor ? MP_ANA_CINEMATIC : MP_ANA_ORCHESTRAL;
	if (s.groove < 1.15f && s.bright < 1700.f && s.harm >= 0.5f)
		return s.minor ? MP_ANA_AMBIENT : MP_ANA_CHILL;
	if (s.harm >= 0.58f && s.bassW < 0.22f && s.bright < 2800.f && s.groove < 2.2f) return MP_ANA_ACOUSTIC;
	if (!s.minor && s.bpm >= 96.f && s.bpm <= 128.f && s.bright > 1800.f) return MP_ANA_SOFTPOP;
	if (s.minor && s.dyn >= 2.0f) return MP_ANA_SERIOUS;
	if (s.bpm >= 132.f && s.groove >= 2.8f) return MP_ANA_INTENSE;
	return MP_ANA_BALANCED;
}

static SongPortrait ReadSong(int n, float med, float p90)
{
	SongPortrait s = {};
	s.bpm = EstimateBpm();
	ReadKey(s.keyRoot, s.minor, s.keyConf);
	double b = 0, md = 0, a = 0, c = 0, fl = 0, w = 0, v = 0;
	for (int i = 0; i < n; ++i) {
		b += g_ana.bass[i];
		md += g_ana.mid[i];
		a += g_ana.tre[i];
		c += g_ana.cen[i];
		fl += g_ana.flat[i];
		w += g_ana.wide[i];
		v += g_ana.vocal[i];
	}
	const double inv = (n > 0) ? (1.0 / (double)n) : 0;
	s.bassW = (float)(b * inv);
	s.midW = (float)(md * inv);
	s.airW = (float)(a * inv);
	s.bright = (float)(c * inv);
	s.harm = 1.f - (float)(fl * inv);
	if (s.harm < 0.f) s.harm = 0.f;
	if (s.harm > 1.f) s.harm = 1.f;
	s.width = (float)(w * inv);
	s.vocalish = (float)(v * inv);
	s.dyn = (med > 1e-4f) ? (p90 / med) : 1.f;
	const float thr = Percentile(g_ana.flux, n, 0.75f);
	int peaks = 0;
	for (int i = 1; i + 1 < n; ++i) {
		if (g_ana.flux[i] > thr && g_ana.flux[i] >= g_ana.flux[i - 1] && g_ana.flux[i] >= g_ana.flux[i + 1])
			++peaks;
	}
	const double sec = (double)n * kHopSec;
	s.groove = (sec > 0.5) ? (float)((double)peaks / sec) : 0.f;
	s.inferred = InferMode(s);
	return s;
}

static CString BuildFromPatterns(int mode)
{
	CString out;
	if (g_ana.nFrames < 10) return out;

	const int n = g_ana.nFrames;
	const double dur = n * kHopSec;
	const float med = Percentile(g_ana.rms, n, 0.5f);
	const float p75 = Percentile(g_ana.rms, n, 0.75f);
	const float p90 = Percentile(g_ana.rms, n, 0.90f);
	const float medBass = Percentile(g_ana.bass, n, 0.5f);
	const float medTre = Percentile(g_ana.tre, n, 0.5f);
	const float medFlux = Percentile(g_ana.flux, n, 0.5f);
	const SongPortrait song = ReadSong(n, med, p90);
	g_dsBasePct = CurrentDsPercent();
	ModeFxPref pref = ModePrefs(mode);
	if (mode == MP_ANA_BALANCED && song.inferred != MP_ANA_BALANCED)
		pref = ModePrefs(song.inferred);
	const BOOL heal = IsHealMode(mode);

	// RMS 自己相関風の簡易周期推定 (30〜90秒帯)
	double breathPeriod = 0.0;
	{
		const int lagMin = (int)(30.0 / kHopSec);
		const int lagMax = (int)(90.0 / kHopSec);
		if (n > lagMax + 20 && lagMin < lagMax) {
			double bestCorr = 0.0;
			int bestLag = 0;
			const int step = (n > 4000) ? 4 : 2;
			for (int lag = lagMin; lag <= lagMax && lag < n; lag += step) {
				double num = 0, d0 = 0, d1 = 0;
				const int lim = n - lag;
				const int stride = (lim > 800) ? 3 : 1;
				for (int i = 0; i < lim; i += stride) {
					const double a = (double)g_ana.rms[i] - (double)med;
					const double b = (double)g_ana.rms[i + lag] - (double)med;
					num += a * b;
					d0 += a * a;
					d1 += b * b;
				}
				if (d0 > 1e-12 && d1 > 1e-12) {
					const double c = num / sqrt(d0 * d1);
					if (c > bestCorr) { bestCorr = c; bestLag = lag; }
				}
			}
			if (bestCorr > 0.18 && bestLag > 0)
				breathPeriod = bestLag * kHopSec;
		}
		if (song.bpm >= 60.f && song.bpm <= 190.f) {
			const double bar = 60.0 / (double)song.bpm * 4.0;
			double per = bar * (heal ? 8.0 : 4.0);
			if (per < 8.0) per *= 2.0;
			if (per > 36.0) per = bar * ((bar * 4.0 <= 36.0) ? 4.0 : 2.0);
			if (per < 6.0) per = 8.0;
			if (per > 36.0) per = 32.0;
			breathPeriod = per;
		}
		else if (heal && breathPeriod < 45.0)
			breathPeriod = 60.0;
		else if (!heal && breathPeriod > 0.0 && breathPeriod < 30.0)
			breathPeriod = 0.0;
	}
	const BOOL hasPct = (breathPeriod >= 6.0);

	{
		const wchar_t* key = (song.keyConf >= 0.04f && song.keyRoot >= 0 && song.keyRoot < 12) ? kPcName[song.keyRoot] : L"?";
		const wchar_t* qual = (song.keyConf >= 0.04f && song.minor) ? L"m" : L"";
		CString note;
		note.Format(L"# 読取 bpm=%.0f キー=%s%s 信頼=%.2f 中心=%.0fHz 低=%.0f%% 中=%.0f%% 高=%.0f%% 倍音=%.0f 広=%.0f 拍=%.1f/s mode=%d\r\n",
			song.bpm, key, qual, song.keyConf, song.bright,
			song.bassW * 100.f, song.midW * 100.f, song.airW * 100.f,
			song.harm * 100.f, song.width * 100.f, song.groove, mode);
		out = note;
	}

	double stepSec = 0.75;
	if (dur > 30.0) {
		double targetSeg = dur * 1.15;
		if (targetSeg < 180.0) targetSeg = 180.0;
		if (targetSeg > 380.0) targetSeg = 380.0;
		stepSec = dur / targetSeg;
		if (stepSec < 0.55) stepSec = 0.55;
		if (stepSec > 1.05) stepSec = 1.05;
	}
	int hop = (int)(stepSec / kHopSec + 0.5);
	if (hop < 6) hop = 6;

	// イントロ/アウトロ (DSのみ)
	{
		int head = n / 8;
		const int headMax = (int)(4.0 / kHopSec);
		if (head > headMax) head = headMax;
		if (head > 4 && MeanRange(g_ana.rms, n, 0, head) < med * 0.7f)
			AppendCmd(out, CmdDs(0, head * kHopSec, heal ? 75 : 60, 100));
		int tail = n / 6;
		const int tailMax = (int)(8.0 / kHopSec);
		if (tail > tailMax) tail = tailMax;
		if (tail > 4 && MeanRange(g_ana.rms, n, n - tail, n - 1) < med * 0.75f)
			AppendCmd(out, CmdDs((n - tail) * kHopSec, (n - 1) * kHopSec, 100, heal ? 70 : 50));
	}

	// セクション演出 + 環境
	{
		const int q1 = n / 4, mid = n / 2, q3 = n * 3 / 4;
		LPCTSTR loudP = L"br";
		LPCTSTR quietP = L"gn";
		if (heal) {
			loudP = L"wm";
			quietP = (song.bpm > 0.f && song.bpm < 92.f) ? L"sl" : L"gn";
		}
		else if (mode == MP_ANA_INTENSE || mode == MP_ANA_ELECTRO || mode == MP_ANA_CLUB) {
			loudP = (song.bpm >= 100.f || song.bpm <= 0.f) ? L"fa" : L"pw";
			quietP = L"wi";
		}
		else if (mode == MP_ANA_COMEDY || mode == MP_ANA_RETRO) {
			loudP = L"pw";
			quietP = L"cd";
		}
		else if (mode == MP_ANA_VOCAL || mode == MP_ANA_SOFTPOP || mode == MP_ANA_ROMANTIC) {
			loudP = L"br";
			quietP = L"nr";
		}
		else if (mode == MP_ANA_ORCHESTRAL || mode == MP_ANA_CINEMATIC || mode == MP_ANA_AMBIENT) {
			loudP = song.minor ? L"dr" : L"wm";
			quietP = L"dp";
		}
		else {
			if (song.bpm >= 124.f && song.groove >= 2.2f) loudP = L"fa";
			else if (song.bassW >= 0.32f && song.bpm >= 108.f) loudP = L"pw";
			else if (song.minor && song.dyn >= 2.3f) loudP = L"dr";
			else if (song.harm >= 0.60f && song.bright < 2000.f) loudP = L"wm";
			if (song.minor && song.bright < 1700.f) quietP = L"sb";
			else if (song.bpm > 0.f && song.bpm < 92.f) quietP = L"sl";
			else if (song.harm >= 0.58f && song.airW < 0.14f) quietP = L"dp";
			else if (song.width < 0.16f) quietP = L"nr";
		}
		int loudI = mid, quietI = q1;
		{
			const int win = (hop > 8) ? hop : 8;
			int from = n / 12;
			int to = n - n / 12;
			if (to < from + win) { from = 0; to = n - 1; }
			float loudV = -1.f, quietV = 1e9f;
			for (int s = from; s + win < to; s += win) {
				const float v = MeanRange(g_ana.rms, n, s, s + win);
				if (v > loudV) { loudV = v; loudI = s; }
				if (v < quietV) { quietV = v; quietI = s; }
			}
			if (abs(loudI - quietI) < win * 2)
				quietI = (loudI > n / 2) ? n / 5 : (n * 4 / 5);
		}
		AppendCmd(out, CmdAt(quietP, quietI * kHopSec, quietI * kHopSec, 0, 0, FALSE));
		AppendCmd(out, CmdAt(loudP, loudI * kHopSec, loudI * kHopSec, 0, 0, FALSE));

		if (pref.envId > 0 && pref.envAmt > 0) {
			// 複数区間で環境を動かす (導入→中盤ピーク→終盤フェード)
			const double te0 = (n / 8) * kHopSec;
			const double teM = mid * kHopSec;
			const double te1 = q3 * kHopSec;
			const double teEnd = ((n * 7) / 8) * kHopSec;
			const int amtHi = ClampI(pref.envAmt, 40, 200);
			const int amtLo = ClampI(pref.envAmt / 3, 10, 80);
			AppendCmd(out, CmdAt(L"E", te0, te0, pref.envId, pref.envId, TRUE));
			AppendCmd(out, CmdAt(L"F", te0, te0 + 2.5, 0, amtLo, TRUE));
			AppendCmd(out, CmdAt(L"F", teM - 1.5, teM + 1.5, amtLo, amtHi, TRUE));
			if (!heal && pref.envId > 1) {
				// 中盤で別環境へ一瞬寄せる（主環境と異なる番号）
				int env2 = 7;
				if (mode == MP_ANA_ELECTRO || mode == MP_ANA_CLUB) env2 = 6;
				else if (mode == MP_ANA_ORCHESTRAL) env2 = 34;
				else if (mode == MP_ANA_CINEMATIC) env2 = 31;
				else if (mode == MP_ANA_SERIOUS || mode == MP_ANA_SLEEP) env2 = 7;
				else if (mode == MP_ANA_COMEDY) env2 = 6;
				else if (mode == MP_ANA_ROMANTIC || mode == MP_ANA_VOCAL || mode == MP_ANA_SOFTPOP) env2 = 7;
				else if (pref.envId == 7) env2 = 32;
				if (env2 != pref.envId) {
					AppendCmd(out, CmdAt(L"E", teM, teM, env2, env2, TRUE));
					AppendCmd(out, CmdAt(L"F", teM, teM + 1.0, amtHi, amtHi, TRUE));
					AppendCmd(out, CmdAt(L"E", teM + 4.0, teM + 4.0, pref.envId, pref.envId, TRUE));
				}
			}
			AppendCmd(out, CmdAt(L"F", te1 - 2.0, te1, amtHi, amtLo, TRUE));
			AppendCmd(out, CmdAt(L"F", teEnd - 2.0, teEnd, amtLo, 0, TRUE));
			AppendCmd(out, CmdAt(L"E", teEnd, teEnd, 0, 0, TRUE));
		}
	}

	// 周期呼吸 % (振れ幅を広めに)
	if (hasPct && out.GetLength() < kMaxOutChars - 200) {
		const double per = breathPeriod;
		double o0 = per * 0.25;
		double o1 = per * 0.60;
		if (heal) { o0 = per * 0.25; o1 = per * 0.55; }
		int n0 = 100 + pref.clarity - (heal ? 2 : 8);
		int n1 = 100 + pref.clarity + (heal ? 6 : 16);
		int s0 = 100 + pref.spatial - (heal ? 2 : 10);
		int s1 = 100 + pref.spatial + (heal ? 6 : 20);
		n0 = ClampI(n0, heal ? 90 : 78, 120);
		n1 = ClampI(n1, 95, heal ? 120 : 145);
		s0 = ClampI(s0, heal ? 92 : 75, 120);
		s1 = ClampI(s1, 98, heal ? 122 : 155);
		AppendCmd(out, CmdAt(L"N", o0, o1, n0, n1, TRUE, per));
		AppendCmd(out, CmdAt(L"S", o0 + 2.0, o1, s0, s1, TRUE, per));
		if (!heal && pref.dlyB > 0)
			AppendCmd(out, CmdAt(L"y", o0, o0 + 4.0, 0, FxB(ClampI(pref.dlyB / 2, 15, 50)), TRUE, per));
		else if (!heal && pref.dlyA > 0)
			AppendCmd(out, CmdAt(L"y", o0, o0 + 3.0, 0, FxA(ClampI(pref.dlyA / 2, 10, 45)), TRUE, per));
		if (!heal && pref.revB > 0)
			AppendCmd(out, CmdAt(L"r", o0 + 5.0, o1, FxA(20), FxB(ClampI(pref.revB, 15, 55)), TRUE, per));
		if (heal && pref.envAmt > 20)
			AppendCmd(out, CmdAt(L"F", o0, o1, ClampI(pref.envAmt / 3, 10, 60),
				ClampI(pref.envAmt * 2 / 3, 20, 100), TRUE, per));
	}

	int prevN = 100, prevK = 100, prevI = 100, prevS = 100;
	int prevR = 0, prevC = 0, prevY = 0;
	int prevA = 100, prevO = 100, prevG = 100, prevIi = 100, prevL = 100;
	int prevB = 100, prevE = 100, prevFf = 100, prevH = 100, prevJ = 100, prevKband = 100, prevM = 100;
	int prevT = 100, prevP = 100;
	int prevD = 100;
	double tLaneN = 0, tLaneK = 0, tLaneI = 0, tLaneS = 0;
	double tLaneR = 0, tLaneC = 0, tLaneY = 0;
	double tLaneA = 0, tLaneO = 0, tLaneG = 0, tLaneIi = 0, tLaneL = 0;
	double tLaneB = 0, tLaneE = 0, tLaneFf = 0, tLaneH = 0, tLaneJ = 0, tLaneKband = 0, tLaneM = 0;
	double tLaneT = 0, tLaneP = 0, tLaneD = 0;
	int punchBudget = (int)(dur / 7.0);
	if (punchBudget < 8) punchBudget = 8;
	if (heal) punchBudget = 1;
	else if (mode == MP_ANA_SLEEP) punchBudget = 0;
	int fxBBudget = heal ? 0 : (int)(dur / 8.0);
	if (fxBBudget < 4) fxBBudget = 4;

	auto flushEq = [&](LPCTSTR letter, double& t0, int& lastV, double t1, int newV) {
		if (newV == lastV) return;
		if (t1 <= t0 + 0.15) { lastV = newV; return; }
		AppendCmd(out, CmdAt(letter, t0, t1, lastV, newV, TRUE));
		t0 = t1;
		lastV = newV;
	};
	auto flushFx = [&](LPCTSTR letter, double& t0, int& lastV, double t1, int newV) {
		if (newV == lastV) return;
		if (t1 <= t0 + 0.12) {
			AppendCmd(out, CmdAt(letter, t1, t1, newV, newV, TRUE));
			t0 = t1;
			lastV = newV;
			return;
		}
		if (!FxSameFamily(lastV, newV)) {
			AppendCmd(out, CmdAt(letter, t1, t1, newV, newV, TRUE));
			t0 = t1;
			lastV = newV;
			return;
		}
		AppendCmd(out, CmdAt(letter, t0, t1, lastV, newV, TRUE));
		t0 = t1;
		lastV = newV;
	};
	auto flushDs = [&](double& t0, int& lastV, double t1, int newV) {
		if (newV == lastV) return;
		if (t1 <= t0 + 0.2) { lastV = newV; return; }
		AppendCmd(out, CmdDs(t0, t1, lastV, newV));
		t0 = t1;
		lastV = newV;
	};

	for (int i = 0; i + hop <= n; i += hop) {
		if (out.GetLength() > kMaxOutChars - 100) break;
		int i1 = i + hop - 1;
		if (i1 > n - 1) i1 = n - 1;
		const double t0 = i * kHopSec;
		const double t1 = (i1 + 1) * kHopSec;
		const float m = MeanRange(g_ana.rms, n, i, i1);
		const float b = MeanRange(g_ana.bass, n, i, i1);
		const float tr = MeanRange(g_ana.tre, n, i, i1);
		const int seg = i / hop;
		const BOOL quiet = (m < med * 0.7f);
		const BOOL loud = (m > p75);
		const BOOL peak = (m > p90 && p90 > 0.01f);
		float env = 0.f;
		if (p90 > med + 1e-5f) env = (m - med) / (p90 - med);
		if (env > 1.4f) env = 1.4f;
		if (env < -1.f) env = -1.f;
		const int wave = (int)(env * (heal ? 2.f : 4.f));

		int wantN = 100 + pref.clarity + wave * (heal ? 1 : 3);
		int wantK = 100 + pref.balHi - wave;
		int wantI = 100 + pref.density + (wave / 2);
		int wantS = 100 + pref.spatial + wave * (heal ? 1 : 4);
		int wantA = 100, wantO = 100, wantG = 100, wantIi = 100, wantL = 100;
		int wantBb = 100, wantEe = 100, wantFband = 100, wantHh = 100, wantJj = 100, wantKk = 100, wantMm = 100;
		int wantT = 100, wantP = 100, wantD = 100;
		int wantR = 0, wantC = 0, wantY = 0;

		if (quiet) {
			wantN = ClampI(wantN - (heal ? 4 : 10), 75, 125);
			wantI = ClampI(wantI + (heal ? 2 : 8), 85, 140);
			wantS = ClampI(wantS - 4, 70, 130);
			wantR = FxA(ModeBias(mode, pref.revA, -10, 10, 8, -8, 6, -10, 12, 0, 8));
			wantC = FxA(ModeBias(mode, pref.choA, 0, -5, 10, -5, 4, -5, -8, 8, 0));
			if (!heal && pref.revB > 0 && (seg % 3 == 0 || mode == MP_ANA_ORCHESTRAL || mode == MP_ANA_CINEMATIC || mode == MP_ANA_SERIOUS || mode == MP_ANA_AMBIENT || mode == MP_ANA_LIVE))
				wantR = FxB(ClampI(pref.revB - 5, 12, 55));
		} else if (loud) {
			wantN = ClampI(wantN + (heal ? 4 : 14), 85, 150);
			wantS = ClampI(wantS + (heal ? 4 : 16), 90, 160);
			wantI = ClampI(wantI + (heal ? 2 : 8), 90, 145);
			wantY = heal ? 0 : FxA(ModeBias(mode, pref.dlyA + 12, 8, -5, -5, 10, -8, 12, -5, 0, 0));
			wantC = FxA(ModeBias(mode, pref.choA / 2 + 12, 5, 0, 8, 5, 0, 5, 0, 10, 0));
			if (!heal && fxBBudget > 0 && pref.choB > 0 && (seg % 2 == 0)) {
				wantC = FxB(ClampI(pref.choB, 18, 60));
				--fxBBudget;
			}
			if (!heal && fxBBudget > 0 && pref.dlyB > 0 && (peak || seg % 3 == 1)) {
				wantY = FxB(ClampI(pref.dlyB, 20, 70));
				--fxBBudget;
			}
			if (!heal && fxBBudget > 0 && pref.revB > 0 && (peak || seg % 4 == 2)) {
				wantR = FxB(ClampI(pref.revB, 18, 60));
				--fxBBudget;
			}
			else if (!peak)
				wantR = FxA(ModeBias(mode, pref.revA / 2 + 5, 0, 5, 5, 0, 5, 0, 8, 0, 5));
		} else {
			wantR = FxA(ClampI(pref.revA / 2 + 5, 0, 55));
			wantC = FxA(ClampI(pref.choA / 2 + 5, 0, 50));
			wantN = ClampI(wantN + wave * 2, 80, 135);
			wantS = ClampI(wantS + wave * 3, 80, 145);
			if (!heal && fxBBudget > 0 && pref.revB > 0 && seg % 5 == 0) {
				wantR = FxB(ClampI(pref.revB / 2, 12, 40));
				--fxBBudget;
			}
			if (!heal && fxBBudget > 0 && pref.choB > 0 && seg % 6 == 3) {
				wantC = FxB(ClampI(pref.choB / 2, 12, 40));
				--fxBBudget;
			}
		}

		if (b > medBass * 1.08f) {
			const int lift = (b > 0.42f || song.bassW > 0.38f) ? (heal ? 0 : -3) : (heal ? 5 : 8);
			wantA = ClampI(100 + lift, 92, heal ? 112 : 118);
			wantBb = ClampI(100 + lift, 94, 124);
			wantEe = ClampI(100 + (lift * 2 / 3), 96, 122);
			wantG = ClampI(100 + (lift / 2), 96, 120);
			if (lift > 0)
				wantK = ClampI(wantK - (heal ? 2 : 4), 82, 120);
		} else if (b + 0.06f < medBass) {
			wantA = ClampI(96, 92, 104);
			wantBb = ClampI(97, 94, 104);
		}
		if (tr > medTre * 1.08f) {
			const float fla = MeanRange(g_ana.flat, n, i, i1);
			const BOOL harsh = (tr > 0.28f && fla > 0.42f);
			if (harsh) {
				wantO = ClampI(heal ? 98 : 94, 90, 104);
				wantL = ClampI(96, 92, 108);
				wantMm = ClampI(96, 92, 108);
				wantN = ClampI(wantN + (heal ? 2 : 6), 90, 140);
			} else {
				const int lift = heal ? 4 : 7;
				wantO = ClampI(100 + lift / 2, 96, heal ? 112 : 116);
				wantKk = ClampI(100 + lift, 96, 128);
				wantL = ClampI(100 + lift, 96, 130);
				wantIi = ClampI(100 + lift / 2, 96, 124);
				wantN = ClampI(wantN + (heal ? 1 : 4), 90, 140);
			}
		} else if (tr + 0.05f < medTre) {
			wantO = ClampI(97, 92, 104);
			wantMm = ClampI(97, 92, 106);
			wantG = ClampI(wantG + (heal ? 2 : 4), 96, 124);
			wantHh = ClampI(wantHh + (heal ? 2 : 3), 96, 122);
		}
		{
			const float flx = MeanRange(g_ana.flux, n, i, i1);
			const float voc = MeanRange(g_ana.vocal, n, i, i1);
			const float wid = MeanRange(g_ana.wide, n, i, i1);
			const float cen = MeanRange(g_ana.cen, n, i, i1);
			if (voc > song.vocalish + 0.04f && flx < medFlux * 1.35f) {
				wantIi = ClampI(wantIi + (heal ? 3 : 6), 98, heal ? 120 : 132);
				wantJj = ClampI(wantJj + (heal ? 2 : 5), 98, heal ? 118 : 130);
				wantN = ClampI(wantN + (heal ? 2 : 5), 92, 142);
				if (wantC > 100) wantC = FxA(ClampI(wantC - 100, 8, 28));
			}
			if (!heal && flx < medFlux * 0.72f && song.harm > 0.5f && wantR > 0 && wantR <= 100)
				wantR = FxA(ClampI(wantR + 8, 12, 70));
			if (!heal && song.bpm >= 112.f && flx > medFlux * 1.45f && wantR > 0 && wantR <= 100)
				wantR = FxA(ClampI(wantR, 8, 32));
			if (wid > 0.34f)
				wantS = ClampI(wantS - 6, heal ? 90 : 80, heal ? 118 : 130);
			else if (wid < 0.12f && loud)
				wantS = ClampI(wantS + (heal ? 3 : 6), 90, heal ? 124 : 150);
			if (cen + 500.f < song.bright) {
				wantO = ClampI(wantO - 2, 92, 120);
				wantHh = ClampI(wantHh + 2, 96, 124);
			}
		}

		if (loud && seg > 1) {
			wantT = ModeBias(mode, heal ? 98 : 110, 6, -8, 0, 14, -10, 12, -2, 4, 6);
			wantP = ModeBias(mode, heal ? 100 : 108, 8, -4, 4, 6, 0, 4, 0, -4, 4);
		} else if (quiet) {
			wantT = ModeBias(mode, heal ? 92 : 94, 0, -6, -4, 0, -8, 0, -4, 0, -4);
		}

		if (peak && !heal)
			wantD = ModeBias(mode, 115, 4, -4, 0, 12, -6, 8, 0, 4, 2);
		else if (quiet)
			wantD = ModeBias(mode, heal ? 94 : 88, 0, -4, -4, 0, -8, 0, 0, 0, -4);

		if (mode == MP_ANA_BALANCED) {
			wantN = ClampI(100 + (wantN - 100) * 2 / 3, 88, 122);
			wantK = ClampI(100 + (wantK - 100) * 2 / 3, 88, 118);
			wantI = ClampI(100 + (wantI - 100) * 2 / 3, 90, 122);
			wantS = ClampI(100 + (wantS - 100) * 2 / 3, 90, 128);
			if (wantR > 100 && seg % 7 != 0) wantR = FxA(ClampI(wantR - 100, 15, 40));
			if (wantC > 100 && seg % 7 != 1) wantC = FxA(ClampI(wantC - 100, 12, 35));
			if (wantY > 100 && seg % 7 != 2) wantY = FxA(ClampI(wantY - 100, 12, 35));
		}
		if (heal) {
			wantN = ClampI(wantN, 88, 118);
			wantK = ClampI(wantK, 88, 112);
			wantI = ClampI(wantI, 90, 118);
			wantS = ClampI(wantS, 90, 120);
			wantT = ClampI(wantT, 88, 100);
			wantP = ClampI(wantP, 94, 106);
			wantD = ClampI(wantD, 82, 108);
			wantO = ClampI(wantO, 98, 114);
			wantL = ClampI(wantL, 98, 114);
			if (wantR > 100) wantR = FxA(45);
			if (wantC > 100) wantC = FxA(25);
			wantY = 0;
			wantR = ClampI(wantR, 0, 70);
			wantC = ClampI(wantC, 0, 35);
		}
		if (mode == MP_ANA_SLEEP) {
			wantT = ClampI(wantT, 88, 96);
			wantO = ClampI(wantO, 98, 108);
			wantN = ClampI(wantN, 90, 110);
			wantS = ClampI(wantS, 92, 112);
		}
		if (mode == MP_ANA_VOCAL) {
			wantN = ClampI(wantN + 8, 95, 145);
			wantIi = ClampI(wantIi + 8, 100, 145);
			wantJj = ClampI(wantJj + 6, 100, 140);
		}
		if (mode == MP_ANA_RELAX) {
			wantS = ClampI(wantS, 90, 118);
			wantC = ClampI(wantC > 100 ? FxA(22) : wantC, 0, 28);
			wantD = ClampI(100 + (wantD - 100) / 2, 88, 108);
		}
		if (mode == MP_ANA_ELECTRO || mode == MP_ANA_CLUB) {
			wantS = ClampI(wantS + 6, 95, 165);
			wantEe = ClampI(wantEe + 6, 100, 140);
		}
		if (mode == MP_ANA_ORCHESTRAL || mode == MP_ANA_CINEMATIC) {
			wantS = ClampI(wantS + 8, 95, 160);
			if (wantR > 0 && wantR <= 100)
				wantR = FxA(ClampI(wantR + 10, 20, 80));
		}

		wantN = ClampI(wantN, heal ? 88 : 75, heal ? 122 : 150);
		wantK = ClampI(wantK, heal ? 88 : 75, heal ? 115 : 135);
		wantI = ClampI(wantI, heal ? 88 : 78, heal ? 122 : 148);
		wantS = ClampI(wantS, heal ? 90 : 70, heal ? 125 : 165);
		wantA = ClampI(wantA, 90, heal ? 118 : 140);
		wantO = ClampI(wantO, 95, heal ? 118 : 145);
		wantG = ClampI(wantG, 95, heal ? 118 : 135);
		wantIi = ClampI(wantIi, 95, heal ? 120 : 145);
		wantL = ClampI(wantL, 95, heal ? 118 : 148);
		wantBb = ClampI(wantBb, 95, 140);
		wantEe = ClampI(wantEe, 95, 138);
		wantFband = ClampI(wantFband, 95, 132);
		wantHh = ClampI(wantHh, 95, 135);
		wantJj = ClampI(wantJj, 95, 142);
		wantKk = ClampI(wantKk, 95, 138);
		wantMm = ClampI(wantMm, 95, 138);
		if (song.bpm >= 60.f) {
			int songT = 100;
			if (loud) songT = (song.bpm >= 138.f) ? 101 : (song.bpm >= 100.f ? 104 : 102);
			else if (quiet) songT = (song.bpm <= 84.f) ? 99 : (heal ? 94 : 97);
			wantT = (songT * 7 + wantT * 3) / 10;
		}
		{
			int songP = 100;
			if (song.keyConf >= 0.04f && song.minor && quiet) songP = heal ? 97 : 98;
			else if (song.keyConf >= 0.04f && !song.minor && peak && !heal) songP = 101;
			wantP = (songP * 8 + wantP * 2) / 10;
		}
		{
			float rel = 0.f;
			if (p90 > med + 1e-5f) rel = (m - med) / (p90 - med);
			if (rel > 1.4f) rel = 1.4f;
			if (rel < -1.f) rel = -1.f;
			const int songD = 100 + (int)(rel * (heal ? 6.f : 9.f));
			wantD = (songD * 6 + wantD * 4) / 10;
		}
		wantT = ClampI(wantT, 85, heal ? 102 : 122);
		wantP = ClampI(wantP, 88, heal ? 108 : 118);
		wantD = ClampI(wantD, 70, 120);
		wantR = ClampI(wantR, 0, 200);
		wantC = ClampI(wantC, 0, 200);
		wantY = ClampI(wantY, 0, 200);

		const int phase = seg % 10;
		if (phase == 0 || abs(wantN - prevN) >= 3)
			flushEq(L"N", tLaneN, prevN, t1, wantN);
		if (phase == 1 || abs(wantK - prevK) >= 3)
			flushEq(L"K", tLaneK, prevK, t1, wantK);
		if (phase == 2 || abs(wantI - prevI) >= 3)
			flushEq(L"I", tLaneI, prevI, t1, wantI);
		if (phase == 3 || abs(wantS - prevS) >= 3)
			flushEq(L"S", tLaneS, prevS, t1, wantS);
		if (abs(wantR - prevR) >= 5)
			flushFx(L"r", tLaneR, prevR, t1, wantR);
		if (abs(wantC - prevC) >= 5)
			flushFx(L"c", tLaneC, prevC, t1, wantC);
		if (abs(wantY - prevY) >= 5)
			flushFx(L"y", tLaneY, prevY, t1, wantY);
		if (abs(wantA - prevA) >= 3)
			flushEq(L"a", tLaneA, prevA, t1, wantA);
		if (abs(wantO - prevO) >= 3)
			flushEq(L"o", tLaneO, prevO, t1, wantO);
		if (phase == 4 || abs(wantG - prevG) >= 3)
			flushEq(L"g", tLaneG, prevG, t1, wantG);
		if (phase == 5 || abs(wantIi - prevIi) >= 3)
			flushEq(L"i", tLaneIi, prevIi, t1, wantIi);
		if (phase == 6 || abs(wantL - prevL) >= 3)
			flushEq(L"l", tLaneL, prevL, t1, wantL);
		if (phase == 7 || abs(wantBb - prevB) >= 3)
			flushEq(L"b", tLaneB, prevB, t1, wantBb);
		if (phase == 8 || abs(wantEe - prevE) >= 3)
			flushEq(L"e", tLaneE, prevE, t1, wantEe);
		if (phase == 9 || abs(wantFband - prevFf) >= 3)
			flushEq(L"f", tLaneFf, prevFf, t1, wantFband);
		if (abs(wantHh - prevH) >= 4)
			flushEq(L"h", tLaneH, prevH, t1, wantHh);
		if (abs(wantJj - prevJ) >= 4)
			flushEq(L"j", tLaneJ, prevJ, t1, wantJj);
		if (abs(wantKk - prevKband) >= 4)
			flushEq(L"k", tLaneKband, prevKband, t1, wantKk);
		if (abs(wantMm - prevM) >= 4)
			flushEq(L"m", tLaneM, prevM, t1, wantMm);
		if (abs(wantT - prevT) >= 2)
			flushEq(L"t", tLaneT, prevT, t1, wantT);
		if (abs(wantP - prevP) >= 2)
			flushEq(L"p", tLaneP, prevP, t1, wantP);
		if (abs(wantD - prevD) >= 3)
			flushDs(tLaneD, prevD, t1, wantD);

		if (punchBudget > 0 && i > 2 && i + 2 < n) {
			const float thr = med + (p90 - med) * 0.45f;
			if (g_ana.rms[i] > thr && g_ana.rms[i] > g_ana.rms[i - 1] * 1.15f) {
				int yPunch = 0;
				if (mode == MP_ANA_ELECTRO || mode == MP_ANA_INTENSE || mode == MP_ANA_COMEDY || mode == MP_ANA_CLUB || mode == MP_ANA_CINEMATIC)
					yPunch = FxB(ModeBias(mode, 42, 12, 0, 0, 18, 0, 22, 5, 8, 10));
				else if (!heal)
					yPunch = FxA(ModeBias(mode, 50, 10, 0, 0, 15, -8, 12, 0, 5, 0));
				if (yPunch > 0) {
					AppendCmd(out, CmdAt(L"y", t0, t0 + 0.5, 0, yPunch, TRUE));
					AppendCmd(out, CmdAt(L"y", t0 + 0.5, t0 + 1.2, yPunch, 0, TRUE));
					prevY = 0;
					tLaneY = t0 + 1.2;
					--punchBudget;
				}
			}
		}

		if (hop >= 8 && !heal) {
			const float a0 = MeanRange(g_ana.rms, n, i, i + hop / 3);
			const float a1 = MeanRange(g_ana.rms, n, i + hop * 2 / 3, i1);
			if (a0 > 0.008f && a1 > a0 * 1.3f && a1 > med) {
				int liftT = 104;
				if (song.bpm >= 140.f) liftT = 101;
				else if (song.bpm >= 110.f) liftT = 103;
				else if (song.bpm > 0.f && song.bpm < 90.f) liftT = 102;
				AppendCmd(out, CmdAt(L"t", t0, t1, 100, liftT, TRUE));
				AppendCmd(out, CmdAt(L"N", t0, t1, 100, ClampI(106 + (song.vocalish > 0.2f ? 4 : 0), 100, 118), TRUE));
				const int liftS = (song.width > 0.34f) ? 104 : 112;
				AppendCmd(out, CmdAt(L"S", t0, t1, 100, liftS, TRUE));
			}
		}
	}

	const double tend = (n - 1) * kHopSec;
	flushEq(L"N", tLaneN, prevN, tend, 100);
	flushEq(L"K", tLaneK, prevK, tend, 100);
	flushEq(L"I", tLaneI, prevI, tend, 100);
	flushEq(L"S", tLaneS, prevS, tend, 100);
	flushFx(L"r", tLaneR, prevR, tend, 0);
	flushFx(L"c", tLaneC, prevC, tend, 0);
	flushFx(L"y", tLaneY, prevY, tend, 0);
	flushEq(L"a", tLaneA, prevA, tend, 100);
	flushEq(L"o", tLaneO, prevO, tend, 100);
	flushEq(L"g", tLaneG, prevG, tend, 100);
	flushEq(L"i", tLaneIi, prevIi, tend, 100);
	flushEq(L"l", tLaneL, prevL, tend, 100);
	flushEq(L"b", tLaneB, prevB, tend, 100);
	flushEq(L"e", tLaneE, prevE, tend, 100);
	flushEq(L"f", tLaneFf, prevFf, tend, 100);
	flushEq(L"h", tLaneH, prevH, tend, 100);
	flushEq(L"j", tLaneJ, prevJ, tend, 100);
	flushEq(L"k", tLaneKband, prevKband, tend, 100);
	flushEq(L"m", tLaneM, prevM, tend, 100);
	flushEq(L"t", tLaneT, prevT, tend, 100);
	flushEq(L"p", tLaneP, prevP, tend, 100);
	flushDs(tLaneD, prevD, tend, 100);

	out.Trim();
	return out;
}

} // namespace

CString MpPromptAnalyzeModeName(int mode)
{
	mode = MpPromptAnalyzeModeClamp(mode);
	switch (mode) {
	case MP_ANA_COMEDY: return LL14(L"お笑い系", L"Comedy", L"Comédie", L"Commedia", L"Comedia", L"코미디", L"喜剧风", L"كوميديا", L"Комедия", L"Komödie", L"Comédia", L"Komedie", L"Komedia", L"Komedi");
	case MP_ANA_SERIOUS: return LL14(L"シリアス系", L"Serious", L"Sérieux", L"Serio", L"Serio", L"시리어스", L"严肃风", L"جادّ", L"Серьёзный", L"Ernst", L"Sério", L"Serieus", L"Poważny", L"Ciddi");
	case MP_ANA_ROMANTIC: return LL14(L"ロマンチック", L"Romantic", L"Romantique", L"Romantico", L"Romántico", L"로맨틱", L"浪漫", L"رومانسي", L"Романтика", L"Romantisch", L"Romântico", L"Romantisch", L"Romantyczny", L"Romantik");
	case MP_ANA_INTENSE: return LL14(L"激しめ", L"Intense", L"Intense", L"Intenso", L"Intenso", L"강렬", L"激烈", L"كثيف", L"Интенсив", L"Intensiv", L"Intenso", L"Intens", L"Intensywny", L"Yoğun");
	case MP_ANA_CHILL: return LL14(L"チル", L"Chill", L"Chill", L"Chill", L"Chill", L"칠", L"放松", L"تشيل", L"Чилл", L"Chill", L"Chill", L"Chill", L"Chill", L"Chill");
	case MP_ANA_ELECTRO: return LL14(L"エレクトロ", L"Electro", L"Électro", L"Electro", L"Electro", L"일렉트로", L"电子", L"إلكترو", L"Электро", L"Electro", L"Electro", L"Electro", L"Electro", L"Elektro");
	case MP_ANA_ORCHESTRAL: return LL14(L"オーケストラ風", L"Orchestral", L"Orchestral", L"Orchestrale", L"Orquestal", L"오케스트라", L"管弦乐风", L"أوركسترالي", L"Оркестр", L"Orchester", L"Orquestral", L"Orkestraal", L"Orkiestrowy", L"Orkestral");
	case MP_ANA_RETRO: return LL14(L"レトロ", L"Retro", L"Rétro", L"Retro", L"Retro", L"레트로", L"复古", L"ريترو", L"Ретро", L"Retro", L"Retrô", L"Retro", L"Retro", L"Retro");
	case MP_ANA_CINEMATIC: return LL14(L"シネマティック", L"Cinematic", L"Cinématique", L"Cinematografico", L"Cinematográfico", L"시네마틱", L"电影感", L"سينمائي", L"Кино", L"Filmisch", L"Cinematográfico", L"Cinematisch", L"Filmowy", L"Sinematik");
	case MP_ANA_ACOUSTIC: return LL14(L"アコースティック", L"Acoustic", L"Acoustique", L"Acustico", L"Acústico", L"어쿠스틱", L"原声", L"أكوستيك", L"Акустика", L"Akustisch", L"Acústico", L"Akoestisch", L"Akustyczny", L"Akustik");
	case MP_ANA_VOCAL: return LL14(L"ボーカルフォーカス", L"Vocal Focus", L"Focus vocal", L"Focus vocale", L"Enfoque vocal", L"보컬 포커스", L"人声焦点", L"تركيز صوتي", L"Вокальный фокус", L"Gesangsfokus", L"Foco vocal", L"Vocale focus", L"Focus wokalny", L"Vokal odak");
	case MP_ANA_CLUB: return LL14(L"クラブ/ダンス", L"Club/Dance", L"Club/Danse", L"Club/Dance", L"Club/Baile", L"클럽/댄스", L"俱乐部/舞曲", L"نادي/رقص", L"Клуб/Дэнс", L"Club/Dance", L"Club/Dance", L"Club/Dance", L"Klub/Dance", L"Kulüp/Dans");
	case MP_ANA_AMBIENT: return LL14(L"アンビエント", L"Ambient", L"Ambiant", L"Ambient", L"Ambient", L"앰비언트", L"氛围", L"أمبينت", L"Эмбиент", L"Ambient", L"Ambiente", L"Ambient", L"Ambient", L"Ambient");
	case MP_ANA_LIVE: return LL14(L"ライブステージ", L"Live Stage", L"Scène live", L"Palco live", L"Escenario en vivo", L"라이브 스테이지", L"现场舞台", L"منصة حية", L"Живая сцена", L"Live-Bühne", L"Palco ao vivo", L"Live-podium", L"Scena na żywo", L"Canlı sahne");
	case MP_ANA_SOFTPOP: return LL14(L"ソフトポップ", L"Soft Pop", L"Pop doux", L"Pop morbido", L"Pop suave", L"소프트 팝", L"柔和流行", L"بوب ناعم", L"Софт-поп", L"Soft-Pop", L"Pop suave", L"Zachte pop", L"Łagodny pop", L"Yumuşak pop");
	case MP_ANA_HEALING: return LL14(L"ヒーリング", L"Healing", L"Guérison", L"Guarigione", L"Sanación", L"힐링", L"疗愈", L"شفاء", L"Исцеление", L"Heilung", L"Cura", L"Heling", L"Uzdrawianie", L"İyileştirme");
	case MP_ANA_RELAX: return LL14(L"リラックス", L"Relax", L"Détente", L"Relax", L"Relax", L"릴랙스", L"放松", L"استرخاء", L"Релакс", L"Entspannen", L"Relaxar", L"Ontspannen", L"Relaks", L"Rahatla");
	case MP_ANA_SLEEP: return LL14(L"スリープ", L"Sleep", L"Sommeil", L"Sonno", L"Sueño", L"슬립", L"助眠", L"نوم", L"Сон", L"Schlaf", L"Sono", L"Slaap", L"Sen", L"Uyku");
	case MP_ANA_YASURAGI: return LL14(L"やすらぎ", L"Serenity", L"Sérénité", L"Serenità", L"Serenidad", L"평온", L"安详", L"سكينة", L"Спокойствие", L"Gelassenheit", L"Serenidade", L"Sereniteit", L"Spokój", L"Huzur");
	default: return LL14(L"バランス", L"Balanced", L"Équilibré", L"Bilanciato", L"Equilibrado", L"밸런스", L"均衡", L"متوازن", L"Баланс", L"Ausgewogen", L"Equilibrado", L"Gebalanceerd", L"Zrównoważony", L"Dengeli");
	}
}

int MpPromptAnalyzeModeClamp(int mode)
{
	if (mode < 0 || mode >= MP_ANA_MODE_COUNT) return MP_ANA_BALANCED;
	return mode;
}

void MpPromptAnalyzeSetProgressCb(MpPromptAnalyzeProgressCb cb, void* user)
{
	g_anaProgCb = cb;
	g_anaProgUser = user;
}

void MpPromptAnalyzeSetExpectedDurationSec(double sec)
{
	if (sec < 0) sec = 0;
	if (sec > 60 * 30) sec = 60 * 30;
	g_anaExpectSec = sec;
}

BOOL MpPromptAnalyzeIsActive()
{
	return g_ana.active ? TRUE : FALSE;
}

void MpPromptAnalyzeBegin()
{
	AnaClear();
	g_anaLastPct = -1;
	g_ana.active = TRUE;
	InterlockedExchange(&g_mpPromptAnalyzeOnly, 1);
	ReportProgress(1, LL14(L"読込開始…", L"Loading...", L"Chargement...", L"Caricamento...", L"Cargando...", L"로딩…", L"加载中…", L"جارٍ التحميل...", L"Загрузка...", L"Laden...", L"Carregando...", L"Laden...", L"Wczytywanie...", L"Yukleniyor..."));
}

void MpPromptAnalyzeAbort()
{
	g_ana.active = FALSE;
	InterlockedExchange(&g_mpPromptAnalyzeOnly, 0);
	AnaClear();
	g_anaExpectSec = 0;
	ReportProgress(0, _T(""));
}

void MpPromptAnalyzeFeed(const void* p, UINT n, int rate, int ch, int bits)
{
	if (!g_ana.active || !p || n == 0) return;
	if (rate >= 8000) g_ana.rate = rate;
	if (ch >= 1) g_ana.ch = ch;
	if (bits == 16 || bits == 24 || bits == 32) g_ana.bits = bits;
	AnaProcessBytes((const uint8_t*)p, (int)n);
}

BOOL MpPromptAnalyzeSelected(CString& outText, int mode, CString* errMsg)
{
	outText.Empty();
	mode = MpPromptAnalyzeModeClamp(mode);
	g_anaMode = mode;
	if (!og || !::IsWindow(og->GetSafeHwnd())) {
		if (errMsg) *errMsg = LL14(L"再生エンジンがありません。", L"Playback engine missing.", L"Moteur absent.", L"Motore assente.", L"Motor ausente.", L"재생 엔진 없음.", L"缺少播放引擎。", L"لا يوجد محرك.", L"Нет движка.", L"Keine Engine.", L"Sem motor.", L"Geen engine.", L"Brak silnika.", L"Motor yok.");
		return FALSE;
	}
	if (!pl || pl->playcnt <= 0 || !pl->pc) {
		if (errMsg) *errMsg = LL14(L"プレイリストが空です。", L"Playlist is empty.", L"Liste vide.", L"Playlist vuota.", L"Lista vacia.", L"재생목록이 비어 있습니다.", L"播放列表为空。", L"القائمة فارغة.", L"Плейлист пуст.", L"Playlist leer.", L"Lista vazia.", L"Afspeellijst leeg.", L"Pusta playlista.", L"Liste bos.");
		return FALSE;
	}

	int idx = -1;
	if (mp && ::IsWindow(mp->GetSafeHwnd()))
		idx = mp->GetSelectedPcIndex();
	if (idx < 0 || idx >= pl->playcnt) {
		if (pl->pnt >= 0 && pl->pnt < pl->playcnt) idx = pl->pnt;
		else if (plcnt >= 0 && plcnt < pl->playcnt) idx = plcnt;
		else idx = 0;
	}
	playlistdata0* pc = &pl->pc[idx];
	if (!pc || pc->fol[0] == 0) {
		if (errMsg) *errMsg = LL14(L"解析する曲が選べません。", L"No track selected for analysis.", L"Aucun titre.", L"Nessuna traccia.", L"Sin pista.", L"분석할 곡이 없습니다.", L"没有可分析的曲目。", L"لا يوجد مقطع.", L"Нет трека.", L"Kein Titel.", L"Sem faixa.", L"Geen track.", L"Brak utworu.", L"Parça yok.");
		return FALSE;
	}

	double expect = 0;
	if (pc->time > 0) expect = (double)pc->time;
	MpPromptAnalyzeSetExpectedDurationSec(expect > 0 ? expect : 180.0);

	MpPromptAnalyzeBegin();
	const BOOL ok = og->AnalyzeTrackForPrompt(pc);
	g_ana.active = FALSE;
	InterlockedExchange(&g_mpPromptAnalyzeOnly, 0);

	if (!ok || g_ana.nFrames < 8) {
		MpPromptAnalyzeAbort();
		if (errMsg) *errMsg = LL14(L"音声の読込/解析に失敗しました。", L"Failed to load/analyze audio.", L"Échec analyse audio.", L"Analisi audio fallita.", L"Error al analizar audio.", L"오디오 분석 실패.", L"音频分析失败。", L"فشل تحليل الصوت.", L"Ошибка анализа.", L"Analyse fehlgeschlagen.", L"Falha na analise.", L"Analyse mislukt.", L"Błąd analizy.", L"Analiz başarısız.");
		return FALSE;
	}

	ReportProgress(96, LL14(L"周波数と曲調からコマンドを作っています…", L"Building commands from spectrum and key...", L"Commandes depuis spectre et tonalite...", L"Comandi da spettro e tonalita...", L"Comandos desde espectro y tonalidad...", L"스펙트럼과 조성으로 명령을 만드는 중…", L"正在根据频谱和调性生成命令…", L"أوامر من الطيف والمقام…", L"Команды по спектру и тональности…", L"Befehle aus Spektrum und Tonart...", L"Comandos a partir do espectro e do tom...", L"Opdrachten uit spectrum en toonsoort...", L"Komendy ze spektrum i tonacji...", L"Spektrum ve tondan komutlar..."));
	outText = BuildFromPatterns(mode);
	AnaClear();
	g_anaExpectSec = 0;
	ReportProgress(100, LL14(L"完了", L"Done", L"Termine", L"Fatto", L"Hecho", L"완료", L"完成", L"Done", L"Готово", L"Fertig", L"Concluido", L"Klaar", L"Gotowe", L"Bitti"));
	if (outText.IsEmpty()) {
		if (errMsg) *errMsg = LL14(L"有効なパターンが見つかりませんでした。", L"No matching patterns found.", L"Aucun motif.", L"Nessun pattern.", L"Sin patrones.", L"패턴을 찾지 못했습니다.", L"未找到匹配模式。", L"لا توجد أنماط.", L"Нет шаблонов.", L"Keine Muster.", L"Sem padroes.", L"Geen patronen.", L"Brak wzorcow.", L"Desen yok.");
		return FALSE;
	}
	return TRUE;
}
