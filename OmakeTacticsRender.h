#pragma once
// おまけタクティクス: DirectX11 描画（アセット・GPU スキニング・地形・粒子・HUD）

#include <d3d11.h>
#include <d3d11_1.h>
#include <dxgi1_2.h>
#include "OmakeTacticsData.h"

namespace otac {

struct VtxS { float p[3], n[3], uv[2]; DWORD c; };
struct VtxK { float p[3], n[3], uv[2]; BYTE j[4]; BYTE w[4]; };
struct VtxH { float x, y, u, v; DWORD c; float p0[4]; DWORD b; };
struct VtxP { float p[3]; float u, v, shape; float c[4]; };

// カット専用。sz.y の番号は shaders/omake_tactics_cut.hlsl の kind と一致させる。
enum CutFxKind {
	CFX_ROCK = 0, CFX_CRACK = 1, CFX_BOLT = 2, CFX_ICE = 3,
	CFX_PILLAR = 4, CFX_RING = 5, CFX_GALE = 6, CFX_DARK = 7,
	CFX_HEAL = 8, CFX_BEAM = 9, CFX_BREATH = 10, CFX_ARROW = 11,
	CFX_SLASH = 12, CFX_SIGIL = 13, CFX_WARP = 14, CFX_DUST = 15
};
struct CutFxPt {
	float p[3];
	float vel[4];
	float sz[4];
	float c[4];
};

inline DWORD RGBA8(int r, int g, int b, int a = 255)
{
	return (DWORD)(Clampi(r, 0, 255) | (Clampi(g, 0, 255) << 8) | (Clampi(b, 0, 255) << 16) | (Clampi(a, 0, 255) << 24));
}
inline DWORD RGBAf(float r, float g, float b, float a = 1.f)
{
	return RGBA8((int)(r * 255.f + .5f), (int)(g * 255.f + .5f), (int)(b * 255.f + .5f), (int)(a * 255.f + .5f));
}

// 数秒に一度の突風だけではなく、そよ風・強風・暴風・上風・下風。周期が違うので同時に当たる。
// マップのシェーダ（GustAmt / AirMain / AirBreeze）と同じ定数。ずらすと木と服が別の風になる。
inline float TacGate(float s, float th)
{
	if (s <= th) return 0.f;
	float u = (s - th) / (1.f - th);
	if (u > 1.f) u = 1.f;
	return u * u * (3.f - 2.f * u);
}

struct TacAir {
	float bx, bz; // そよ風（世界の xz）
	float mx, mz; // 強風と暴風（世界の xz）
	float y;      // 上が正、下が負
	float sway;   // 木や草を曲げる量
};

// 戦闘・拠点で一つだけ進む気候。風・気温・湿度・降水・太陽高度はここから読む。
// 天候の種類そのものはマップのまま（空の色を飛ばさない）。強さは連続で寄せる。
struct TacClimate {
	float tempC, humid, dewC;
	float windX, windZ, lift;
	float gust, speed, precip, cloud, solar;
	float clockH;
	int wx, hour, theme;
	int live;
	DWORD seed;
};

inline TacClimate& TacClimateMut()
{
	static TacClimate c;
	return c;
}
inline const TacClimate& TacClimateRead() { return TacClimateMut(); }

inline float TacHourSolar(int hour)
{
	switch (hour) {
	case HR_DAWN: return 0.34f;
	case HR_MORNING: return 0.72f;
	case HR_DUSK: return 0.30f;
	case HR_NIGHT: return 0.08f;
	case HR_DEEP: return 0.f;
	case HR_ECLIPSE: return 0.12f;
	case HR_DREAM: return 0.42f;
	case HR_STAR: return 0.05f;
	case HR_MOON: return 0.14f;
	default: return 1.f;
	}
}
inline float TacHourClock(int hour)
{
	switch (hour) {
	case HR_DAWN: return 6.2f;
	case HR_MORNING: return 9.0f;
	case HR_DUSK: return 17.4f;
	case HR_NIGHT: return 21.0f;
	case HR_DEEP: return 1.5f;
	case HR_ECLIPSE: return 13.0f;
	case HR_DREAM: return 15.0f;
	case HR_STAR: return 23.2f;
	case HR_MOON: return 22.0f;
	default: return 13.0f;
	}
}

inline void TacClimateTick(float dt, float time, int wx, int hour, int theme, DWORD seed)
{
	if (dt < 0.f) dt = 0.f;
	if (dt > 0.2f) dt = 0.2f;
	if (theme < 0) theme = 0;
	if (theme >= TH_COUNT) theme = TH_COUNT - 1;
	if (wx < 0) wx = WX_CLEAR;
	if (wx > WX_HEAT) wx = WX_CLEAR;
	if (hour < 0) hour = HR_NOON;
	if (hour > HR_MOON) hour = HR_NOON;
	if (!seed) seed = 1;
	// 昼の気温、夜の気温、開けた土地の風の通り。海底と軌道は空気が薄い。
	static const float kDay[TH_COUNT] = { 22.f, 34.f, 18.f, -2.f, 38.f, 46.f, 24.f, 20.f, 8.f, 16.f, -40.f, 18.f, 17.f, 21.f, 14.f, 19.f, 20.f };
	static const float kNight[TH_COUNT] = { 10.f, 16.f, 9.f, -14.f, 18.f, 32.f, 16.f, 11.f, 6.f, 10.f, -60.f, 16.f, 8.f, 14.f, 8.f, 12.f, 11.f };
	static const float kOpen[TH_COUNT] = { 1.12f, 1.48f, 0.52f, 0.68f, 1.48f, 1.22f, 0.78f, 0.85f, 0.32f, 0.82f, 0.18f, 0.40f, 0.70f, 0.55f, 0.28f, 0.95f, 0.60f };
	static const float kHum[TH_COUNT] = { 0.48f, 0.22f, 0.72f, 0.62f, 0.12f, 0.18f, 0.88f, 0.40f, 0.95f, 0.80f, 0.02f, 0.35f, 0.42f, 0.50f, 0.30f, 0.40f, 0.55f };
	// dT, 湿度, 風 m/s, 突風, 降水, 雲, 上昇
	static const float kWx[10][7] = {
		{ 0.f, 0.45f, 3.6f, 0.18f, 0.00f, 0.22f, 0.12f },
		{ -3.f, 0.92f, 7.4f, 0.40f, 0.72f, 0.86f, -0.04f },
		{ -8.f, 0.78f, 4.6f, 0.26f, 0.58f, 0.82f, 0.06f },
		{ 6.f, 0.30f, 6.8f, 0.46f, 0.42f, 0.55f, 0.85f },
		{ -1.f, 0.98f, 1.5f, 0.08f, 0.06f, 0.96f, 0.00f },
		{ -5.f, 0.97f, 15.2f, 0.84f, 1.00f, 0.98f, 0.40f },
		{ 4.f, 0.15f, 13.4f, 0.72f, 0.48f, 0.42f, 0.22f },
		{ -4.f, 0.70f, 9.6f, 0.52f, 0.64f, 0.90f, 0.08f },
		{ 1.f, 0.55f, 3.8f, 0.22f, 0.26f, 0.32f, 0.10f },
		{ 11.f, 0.12f, 2.6f, 0.24f, 0.00f, 0.06f, 1.15f },
	};
	TacClimate& c = TacClimateMut();
	const BOOL snap = !c.live || c.seed != seed || c.theme != theme;
	if (snap) c.clockH = TacHourClock(hour);
	c.clockH += dt * (1.f / 90.f);
	if (c.clockH >= 24.f) c.clockH -= 24.f;
	if (c.clockH < 0.f) c.clockH += 24.f;
	float solar = TacHourSolar(hour);
	float drift = c.clockH - TacHourClock(hour);
	if (drift > 12.f) drift -= 24.f;
	if (drift < -12.f) drift += 24.f;
	solar += drift * 0.035f;
	if (solar < 0.f) solar = 0.f;
	if (solar > 1.f) solar = 1.f;
	const float* w = kWx[wx];
	float dayT = kDay[theme] + w[0];
	float nightT = kNight[theme] + w[0] * 0.45f;
	float tempT = nightT + (dayT - nightT) * solar;
	float humidT = kHum[theme] * 0.35f + w[1] * 0.65f;
	if (humidT < 0.02f) humidT = 0.02f;
	if (humidT > 0.99f) humidT = 0.99f;
	float burst = TacGate(sinf(time * 0.083f + 2.4f), 0.78f);
	float strong = TacGate(sinf(time * 0.17f + 0.6f), 0.55f);
	float gustT = w[3] * (0.42f + 0.58f * burst) + strong * 0.22f;
	float hot = tempT - 26.f;
	if (hot < 0.f) hot = 0.f;
	if (hot > 16.f) hot = 16.f;
	float therm = (hot / 16.f) * solar;
	gustT += therm * 0.12f;
	float dewGap = (1.f - humidT) * 18.f;
	float cloudT = w[5];
	if (dewGap < 3.f) {
		float sat = 1.f - dewGap / 3.f;
		gustT *= 1.f - sat * 0.28f;
		cloudT += (1.f - cloudT) * sat * 0.35f;
	}
	if (gustT < 0.f) gustT = 0.f;
	if (gustT > 1.f) gustT = 1.f;
	if (cloudT > 1.f) cloudT = 1.f;
	float diurnal = 0.76f + 0.30f * solar;
	float spdT = w[2] * kOpen[theme] * diurnal;
	spdT *= 0.88f + 0.12f * sinf(time * 0.11f + (float)(seed & 255) * 0.01f);
	spdT *= 1.f + gustT * 0.22f;
	if (spdT < 0.15f) spdT = 0.15f;
	float ang = (float)(seed % 10007u) * (6.2831853f / 10007.f);
	ang += sinf(time * 0.05f + TacHourClock(hour)) * 0.22f;
	ang += sinf(c.clockH * 0.261799f) * 0.38f;
	ang += w[3] * sinf(time * 0.02f) * 0.40f;
	float windXT = cosf(ang) * spdT;
	float windZT = sinf(ang) * spdT;
	float liftT = w[6] * (0.65f + 0.35f * solar) + therm * 1.35f;
	if (theme == TH_VOLCANO) liftT += 0.55f;
	else if (theme == TH_SEABED) liftT -= 0.25f;
	else if (theme == TH_SWAMP) liftT += 0.12f;
	else if (theme == TH_FALLS) liftT += 0.2f;
	else if (theme == TH_HEAVEN) liftT += 0.28f;
	else if (theme == TH_ORBIT) liftT *= 0.2f;
	float precipT = w[4] * (0.86f + 0.14f * gustT);
	if (precipT < 0.f) precipT = 0.f;
	if (precipT > 1.f) precipT = 1.f;
	if (snap || dt <= 0.f) {
		c.tempC = tempT;
		c.humid = humidT;
		c.windX = windXT;
		c.windZ = windZT;
		c.lift = liftT;
		c.gust = gustT;
		c.precip = precipT;
		c.cloud = cloudT;
	} else {
		float kw = 1.f - expf(-dt / 7.5f);
		float kt = 1.f - expf(-dt / 22.f);
		float kg = 1.f - expf(-dt / 1.35f);
		c.tempC += (tempT - c.tempC) * kt;
		c.humid += (humidT - c.humid) * kt;
		c.windX += (windXT - c.windX) * kw;
		c.windZ += (windZT - c.windZ) * kw;
		c.lift += (liftT - c.lift) * kw;
		c.gust += (gustT - c.gust) * kg;
		c.precip += (precipT - c.precip) * kg;
		c.cloud += (cloudT - c.cloud) * kt;
	}
	c.dewC = c.tempC - (1.f - c.humid) * 18.f;
	float sp = sqrtf(c.windX * c.windX + c.windZ * c.windZ);
	c.speed = sp * (1.f + c.gust * 0.28f);
	c.solar = solar;
	c.wx = wx;
	c.hour = hour;
	c.theme = theme;
	c.seed = seed;
	c.live = 1;
}

// そよ風・突風の式は残し、気候の平均風を足す。木・服・水面が同じ向きになる。
inline void TacClimateMod(float& bx, float& bz, float& mx, float& mz, float& y)
{
	const TacClimate& c = TacClimateRead();
	if (!c.live) return;
	float turb = 0.28f + c.gust * 0.55f;
	if (turb < 0.2f) turb = 0.2f;
	bx *= turb;
	bz *= turb;
	mx *= turb * 0.65f;
	mz *= turb * 0.65f;
	y *= 0.45f + c.gust * 0.25f;
	float mean = c.speed / 9.f;
	if (mean > 2.15f) mean = 2.15f;
	float dirx = 1.f, dirz = 0.f;
	float sp = sqrtf(c.windX * c.windX + c.windZ * c.windZ);
	if (sp > 0.05f) { dirx = c.windX / sp; dirz = c.windZ / sp; }
	mx += dirx * mean;
	mz += dirz * mean;
	y += c.lift * 0.08f;
	float h = sqrtf(mx * mx + mz * mz);
	if (h > 2.35f) {
		float s = 2.35f / h;
		mx *= s;
		mz *= s;
	}
	if (y > 1.2f) y = 1.2f;
	if (y < -1.2f) y = -1.2f;
}

inline TacAir TacAirAt(float time)
{
	const float breeze = 0.62f + 0.38f * sinf(time * 0.31f);
	const float strong = TacGate(sinf(time * 0.17f + 0.6f), 0.55f);
	const float gale = TacGate(sinf(time * 0.083f + 2.4f), 0.90f);
	const float down = TacGate(sinf(time * 0.13f + 1.2f), 0.72f);
	const float up = TacGate(sinf(time * 0.19f + 3.6f), 0.78f);
	const float aB = time * 0.11f;
	const float aS = time * 0.047f + 1.9f;
	const float aG = time * 0.031f + 4.4f;
	TacAir a;
	a.bx = cosf(aB) * (0.40f * breeze);
	a.bz = sinf(aB) * (0.40f * breeze);
	a.mx = cosf(aS) * strong * 1.30f + cosf(aG) * gale * 2.70f;
	a.mz = sinf(aS) * strong * 1.30f + sinf(aG) * gale * 2.70f;
	a.y = up * 0.95f - down * 1.15f;
	TacClimateMod(a.bx, a.bz, a.mx, a.mz, a.y);
	const float h = sqrtf(a.mx * a.mx + a.mz * a.mz);
	const float hb = sqrtf(a.bx * a.bx + a.bz * a.bz);
	a.sway = h * 0.22f + hb * 0.35f + fabsf(a.y) * 0.18f;
	if (a.sway > 1.f) a.sway = 1.f;
	return a;
}

// 直近 32 フレーム（約 0.5 秒）の平均。一瞬の突風で木も服も跳ねない。
// 同じ時刻は粒の数だけ呼ばれても一度だけ計算する。値は変えない。
inline TacAir TacAirHeld(float time)
{
	struct Cache { float time; int valid; TacAir a; };
	static Cache c;
	if (c.valid && c.time == time) return c.a;
	TacAir a = {};
	const int N = 32;
	for (int i = 0; i < N; ++i) {
		const TacAir s = TacAirAt(time - i * (1.f / 60.f));
		a.bx += s.bx; a.bz += s.bz;
		a.mx += s.mx; a.mz += s.mz;
		a.y += s.y;
	}
	const float n = (float)N;
	a.bx /= n; a.bz /= n; a.mx /= n; a.mz /= n; a.y /= n;
	const float h = sqrtf(a.mx * a.mx + a.mz * a.mz);
	const float hb = sqrtf(a.bx * a.bx + a.bz * a.bz);
	a.sway = h * 0.22f + hb * 0.35f + fabsf(a.y) * 0.18f;
	if (a.sway > 1.f) a.sway = 1.f;
	c.time = time; c.a = a; c.valid = 1;
	return a;
}

// 古い呼び出し。強風と暴風の強さだけ返す。
inline float TacBurst(float time)
{
	TacAir a = TacAirAt(time);
	const float h = sqrtf(a.mx * a.mx + a.mz * a.mz);
	float b = h / 2.70f;
	if (b > 1.f) b = 1.f;
	return b;
}

struct GpuMesh {
	ID3D11Buffer* vb;
	ID3D11Buffer* ib;
	UINT nIdx;
	UINT stride;
	int tex;       // テクスチャ番号（-1=白）
	int mat;       // Skin 配列スロット（-1=なし）
	int glow;
	int i32;       // 32bit インデックス
	UINT iBase;   // DrawIndexed の開始インデックス。0 なら先頭から
	GpuMesh() : vb(NULL), ib(NULL), nIdx(0), stride(0), tex(-1), mat(-1), glow(0), i32(0), iBase(0) {}
	void Release();
};

enum { MAXJ = 64, TAC_CLIPN = 96 };
// 物を持つ手の指の型。人体の Grip クリップのコマ（値 − 1）と同じ並び（pack_mon.py の UAL_GRIPS）。
// GRIP_NONE は持たない手で、クリップに捕った指の動きのまま。
enum { GRIP_NONE, GRIP_FIST, GRIP_STAFF, GRIP_WAND, GRIP_BOW, GRIP_TRIGGER, GRIP_BOOK, GRIP_SHIELD, GRIP_PINCH };
// 髪を出す頭蓋の表。シェーダの HairCloth と同じ並び。
enum { SKULL_NA = 16, SKULL_NE = 8 };

struct Clip {
	char name[32];
	int nFrames;
	float fps;
	Buf<Q4> q;    // nFrames*nJ
	Buf<V3> hips; // nFrames
	float Duration() const { return nFrames > 1 ? (nFrames - 1) / fps : 0.f; }
};

struct Rig {
	int nJ;
	char names[MAXJ][24];
	int parent[MAXJ];
	int hips;
	Fix<Clip, TAC_CLIPN> clips;
	int Find(const char* n) const;
	int FindClip(const char* n) const;
	Rig() : nJ(0), hips(0) { memset(names, 0, sizeof(names)); memset(parent, 0, sizeof(parent)); }
};

struct Model {
	char name[32];
	int rig;         // -1=手続きモデル
	int tex;
	int nJ;
	int parent[MAXJ];
	V3 restT[MAXJ];
	Q4 restR[MAXJ];
	V3 restS[MAXJ];
	M4 top;
	M4 invBind[MAXJ];
	Buf<GpuMesh> parts;
	float headMin[3], headMax[3];  // 頭部（頭ボーン基準）
	int headJ, chestJ, handR, handL, hipsJ;
	// 拳メッシュの中心と、肘から拳へ抜ける柄の向き。手の骨の空間。骨の原点は拳からずれている。
	float palmR[3], palmL[3];
	float axisR[3], axisL[3];
	int palmOk;   // bit0=右 bit1=左
	volatile long live;   // 1 は読み終わった体。予約しただけの枠は 0
};

struct Attach {
	char name[32];
	char joint[24];
	int tex;
	GpuMesh mesh;
};

struct StaticSrc {
	char name[32];
	int tex;
	float bb[6];
	Buf<VtxS> v;
	Buf<WORD> i;
};

struct Pose {
	int nJ;
	M4 local[MAXJ];
	M4 global[MAXJ];
	M4 palette[MAXJ];
};

// 骨単位の追加変換（女性体型・飛行の翼など）
struct PoseMods {
	V3 scale[MAXJ];      // 子骨にも伝播
	V3 own[MAXJ];        // その骨のスキン頂点のみ（子へ伝播しない）
	int any;
	void Reset(int n) { any = 0; for (int i = 0; i < n && i < MAXJ; i++) scale[i] = own[i] = v3(1, 1, 1); }
};

struct DrawParams {
	DWORD tint;          // RGBA
	float outline;       // 0=なし
	float mode;
	float emissive;
	float hue;
	float dissolve;
	float flash;
	float rim;
	float sway;
	DWORD outlineColor;
	int twoSided;
	int hairJoint;
	int hideMeshHair;    // 1 ならメッシュに焼き込まれた髪を描かない（選んだ髪型を被せる）
	DWORD hairTint;
	float clothHue;      // 人間の服の染め色だけを CPU スキニング時に回す
	int face;            // 人間の顔の型（0=既定）
	float bodyScale;     // 身長。CS がスキン後の位置へ掛ける
	DWORD clothTint;     // 0 以外なら服をこの色へ。元の明暗と色相差は残す
	int skinTone;        // 0無し 1白人 2アジア人 3黒人 4ラテン系 5中東系 6南アジア系 7ポリネシア系。服と髪は変えない
	float blink;         // 0開 1閉。人間のまぶた
	float mouth;         // -1への字 0閉じ 1開き。詠唱・叫び・被弾
	float brow;          // -1寄せる 1上げる
	float squint;        // 0..1 狙い・痛みで目を細める
	int sex;             // 0不明 1男 2女。肌の質感
	int noTess;          // 1 ならテッセレーションしない。重ね着や髪は数 mm の隙間しかなく、曲面化と変位で層が入れ替わる
	float fly;           // 0〜1。宙に浮いている人間。スカートは脚から離れて世界の下へ垂れる
	int cape;            // 1 なら背中にマントがある。髪はマントの厚みの外を流す
	float girth;         // 体型の胴の太さ（標準 1）。髪は太った胴・首・腕の外を流す
	float gait;          // 0=止まっている 歩き・走り・飛行移動。その場の見本でも向かい風を足す
	int matSlice;        // Skin 配列。-1=使わない。noTess の武具・敵で OutlineColor.a に載せる
	float wetHit;        // 0..1 雨粒の直撃密度（降り始めで立ち上がり、止むと収まる）
	float wetSoak;       // 0..1 体・衣装への浸潤度（濡れ濡れ感の中心）
	float wetHem;        // 0..1 下半身・裾への流下保水量（ポタポタ滴下の源・最後まで湿りが残る）
	float wetSeed;       // 個体ごとの雨滴・気候パターン位相
	float climChill;     // 0..1 寒さによる肌の赤らみ・冷え
	float climHeat;      // 0..1 暑さによる火照り・発汗・汗じみ
	float climAsh;       // 0..1 降灰による煤・黒ずみ付着
	float climSand;      // 0..1 砂嵐による砂塵付着
	float climSnow;      // 0..1 雪・霜の付着（暖気で解けて濡れへ遷移）
	float climMist;      // 0..1 濃霧の微細結露
	float dryTop;        // 0..1 上半身・日向から進む乾燥境界
	float mudWash;       // 0..1 灰・砂の雨洗い流し水筋
	DrawParams() : tint(0xFFFFFFFF), outline(0), mode(0), emissive(0), hue(0), dissolve(0), flash(0), rim(.35f), sway(0), outlineColor(0xFF201814), twoSided(0), hairJoint(-1), hideMeshHair(0), hairTint(0xFFFFFFFF), clothHue(0), face(0), bodyScale(1.f), clothTint(0), skinTone(0), blink(0), mouth(0), brow(0), squint(0), sex(0), noTess(0), fly(0), cape(0), girth(1.f), gait(0), matSlice(-1), wetHit(0), wetSoak(0), wetHem(0), wetSeed(0), climChill(0), climHeat(0), climAsh(0), climSand(0), climSnow(0), climMist(0), dryTop(0), mudWash(0) {}
};

enum Pass { PASS_SHADOW, PASS_MAIN, PASS_PORTRAIT };

struct TextSprite {
	ID3D11Texture2D* tex;
	ID3D11ShaderResourceView* srv;
	int w, h;           // テクスチャ寸法
	int cw, ch;         // 使用領域
	DWORD lastFrame;
};

struct Particle {
	V3 p, v;
	float life, max;
	float size, size1;
	float r, g, b, a;
	int shape;
	int add;
	float grav;
	float stretch;      // 速度方向に伸ばす。羽根は回転速度
	float spin;         // 羽根のひねり
	float drag;
	int wxHit;          // 0=床と判定しない。1雨 2豪雨 3雪 4灰 5雹 6砂 7花 9羽根
	int nHit;
};

class Renderer {
public:
	Renderer();
	~Renderer();
	BOOL Init(HWND hwnd, int quality);
	void Release();
	BOOL Resize(int w, int h);
	BOOL SetExclusive(BOOL on);
	BOOL Exclusive() const { return m_exclusive; }
	BOOL Ready() const { return m_dev != NULL && m_swap != NULL; }
	BOOL AssetsReady() const { return m_assetsOk; }
	int W() const { return m_w; }
	int H() const { return m_h; }
	ID3D11Device* Dev() { return m_dev; }
	BOOL SetQuality(int q);
	void SetQualityPlus(int plus);
	int QualityPlus() const { return m_qPlus; }

	// アセット
	typedef void (*TacLoadPulseFn)(int cur, int total, void* user);
	void SetLoadPulse(TacLoadPulseFn fn, void* user) { m_loadFn = fn; m_loadUser = user; }
	void LoadPulse(int cur, int total) {
		extern void OmakeTacticsPumpInput();
		OmakeTacticsPumpInput();
		if (m_loadFn && total > 0) m_loadFn(cur, total, m_loadUser);
	}
	BOOL LoadAssets();
	int CountAssetPulses() const;
	int CountGearMeshes() const;
	void FlashAvaPct(int pct);
	void NoteAvaPhase(int phase, int phases, int i, int n);
	void FlashAvaLocal(int local);
	void BeginAvaBatch(int n);
	void SetAvaBuildOnly(BOOL on) { m_avaBuildOnly = on ? 1 : 0; }
	void SetAvaLoadFull(BOOL on) { m_avaLoadFull = on ? 1 : 0; }
	void GrabAvaPlate();
	int CountPendingAvatars(int n, const int* model, const int* avatar, const int* cup) const;
	BOOL ConsumeAvaFlash() { BOOL f = m_avaFlashed; m_avaFlashed = FALSE; return f; }
	void LoadCreaturePack();
	void LoadGearPack();
	Fix<Rig, 192> rigs;
	Fix<Model, 192> models;
	Fix<Attach, 64> attaches;
	Fix<StaticSrc, 48> statics;
	Fix<GpuMesh, 160> m_creatures;
	// カタログは索引だけ。起動時に読む人型はパーティのもの。残りは作成・戦闘・図鑑でその時に読む。
	enum { MON_CATALOG = 2048 };
	int m_monN;
	int m_monOff[MON_CATALOG];
	int m_monModel[MON_CATALOG];
	unsigned char m_monBody[MON_CATALOG];
	int m_bodySlot[MON_CATALOG];   // 人型パック番号 → 予約した枠。それ以外は -1
	int m_body0M, m_body0R, m_body0C, m_bodyN;
	int m_keepModels, m_keepRigs, m_keepCreatures;
	int m_pinMesh[32];
	int m_pinMeshN;
	volatile long m_gearShown, m_avaReady;
	void EnsureBody(const char* name);
	void PinMeshes(const int* pack, int n);
	void EnsureMesh(int pack);
	const BYTE* m_monBytes;
	DWORD m_monBytesN;
	void LoadBattleCreatures(const int* pack, int n);
	Fix<GpuMesh, 1024> m_gear;
	Fix<BYTE, 1024> m_gearGrip;   // GRIP_*。名前から読込時に決める
	struct CSkinV { float p[3], n[3]; DWORD c; unsigned char j[4], w[4]; };
	struct CreatureSkin {
		int model; Buf<CSkinV> bind; Buf<BYTE> cloth;
		int faceSet, faceStart, faceN; float faceLin[9];   // 顔の型を載せる頭の頂点範囲
		int faceSynth;                                   // 1 = デジット頭。顔の型は目印から作る
		float faceEye[2][3], faceNose[3], faceChin[3], faceHalf, faceCx;
		Buf<WORD> headTri;   // このメッシュ自身の頭と髪。アバターは素体の頭を隠してこれを載せる
		Buf<BYTE> meshHair;  // 1 = 焼き込みの髪。髪型を選んだときはこの頂点を含む面を描かない
		ID3D11Buffer* baldIB = NULL;
		UINT baldN = 0;
		float extX, extY, extZ, extR;   // バインド頂点の中心と半径
		ID3D11Buffer* bindSB = NULL;
		ID3D11ShaderResourceView* bindSRV = NULL;
		ID3D11Buffer* outVB = NULL;
		ID3D11UnorderedAccessView* outUAV = NULL;
		ID3D11Buffer* faceSB = NULL;
		ID3D11ShaderResourceView* faceSRV = NULL;
		int faceGot = -1;
		int gpuNv = 0;
		float bustLag[3] = {};
		float bustVel[3] = {};
		float bustPrev[3] = {};
		float bustTime = 0.f;
		int bustPrevOk = 0;
		unsigned bustFrame = 0;
		unsigned gpuSkinFrame = 0;
		unsigned gpuSkinKey = 0;
		const void* gpuSkinOwner = NULL;
		float crown[3]; // 頭ボーン頂点の天辺。読み込み時に一度測り、描画中はバインドを読み直さない
		int crownOk;
		// 頭蓋の外形。中心 skullC から方位 16 × 仰角 8 の向きごとの最大半径。髪のカードをこの外へ出す。
		float skullC[3];
		float skullR[SKULL_NA * SKULL_NE];
		CreatureSkin() : model(-1), faceSet(-1), faceStart(0), faceN(0), faceSynth(0), faceHalf(0), faceCx(0), extX(0), extY(0), extZ(0), extR(0), crownOk(0) {
			crown[0] = crown[1] = crown[2] = 0;
			skullC[0] = skullC[1] = skullC[2] = 0;
			memset(skullR, 0, sizeof(skullR));
			memset(faceEye, 0, sizeof(faceEye));
			memset(faceNose, 0, sizeof(faceNose));
			memset(faceChin, 0, sizeof(faceChin));
			memset(faceLin, 0, sizeof(faceLin));
		}
	};
	Fix<CreatureSkin, 160> m_skins;
	enum { TAC_SKIN_OUT = 128, TAC_HAIR_OUT = 72 };
	struct SkinOut {
		const void* owner;
		CreatureSkin* src;
		ID3D11Buffer* vb;
		ID3D11UnorderedAccessView* uav;
		int nv;
		DWORD frame;
		unsigned key;
		DWORD stamp;
		float bustLag[3], bustVel[3], bustPrev[3];
		float bustTime;
		int bustPrevOk;
		unsigned bustFrame;
	};
	struct HairOut {
		const void* owner;
		ID3D11Buffer* vb;
		ID3D11UnorderedAccessView* uav;
		int nv;
		DWORD frame;
		unsigned key;
		DWORD stamp;
	};
	SkinOut m_skinOut[TAC_SKIN_OUT];
	HairOut m_hairOut[TAC_HAIR_OUT];
	DWORD m_outStamp;
	SkinOut* TakeSkinOut(const void* owner, CreatureSkin& src);
	HairOut* TakeHairOut(const void* owner);
	// 顔の型（性別ごと）。頭の頂点ごとの位置差・法線・色
	struct FaceSet { int nFace, nv; Buf<short> d; Buf<signed char> n; Buf<DWORD> c; FaceSet() : nFace(0), nv(0) {} };
	FaceSet m_faces[2];
	void LoadFacePack();
	void BindFaceSynth(CreatureSkin& s, int first, int count);
	void UpdateFaceSynth(CreatureSkin& src, int face);
	int FaceCount(int gender) const { return (gender >= 0 && gender < 2 && m_faces[gender].nFace > 0) ? m_faces[gender].nFace : 1; }
	// アバター（人間の体と衣装を丸ごと差し替える）。頂点は共通の体の空間で持ち、j は区間番号。
	// モデルごとの区間行列で各人間の骨へ移し、初回の描画で頂点を作って保持する。
	struct AvaMesh { Buf<CSkinV> v; Buf<BYTE> cloth; Buf<float> dmax, dmin; };
	struct AvaBody { int nFace; AvaMesh m; Buf<WORD> bodyTri, extraTri; AvaBody() : nFace(0) {} };
	struct AvaCos { char name[32]; int gender; AvaMesh m; Buf<WORD> tri; Buf<BYTE> keep; const BYTE* pending; UINT pendingN; };
	struct AvaModel { char name[32]; int gender; Buf<float> M; char joint[64][24]; int nJoint; AvaModel() : gender(0), nJoint(0) { name[0] = 0; memset(joint, 0, sizeof(joint)); } };
	// 衣装の布を押し出す脚の形。太もも・すね・足の左右 6 本。骨に沿って CLOTH_PT 段・まわり CLOTH_PF 分割の半径。
	// スカートは腰を囲む格子（周 CLOTH_SECT × 縦およそ 5cm）。点は CLOTH_NODES まで（シェーダの NMAX）。
	// 胸と袖は別の SOFT_MAX 点。髪の案内は髪型ごとに HAIR_G 点。
	enum { CLOTH_SEGS = 6, CLOTH_PT = 10, CLOTH_PF = 16, CLOTH_INST = 80, CLOTH_SECT = 32, CLOTH_NODES = 512, SOFT_MAX = 96, HAIR_A = 24, HAIR_L = 8, HAIR_G = 192, HAIR_INST = 80 };
	// cup は胸の大きさ（0=A〜7=H）。形は作るときに焼き、jig は焼いた差分（胸の揺れの重み）。
	struct AvaCache {
		int model, cos, cup; CreatureSkin skin; Buf<float> jig; GpuMesh gm;
		// 衣装の背中の外面。髪をこの Z より後ろへ出す。
		float backY0, backDy, backZ[32];
		int backN;
		// 布（omake_tactics_cloth.hlsl）。[0] は格子の点 ClothN、[1] は動かす頂点 ClothV、[2] は脚の形の半径。clothN=0 は布を動かさない。
		// clothAxis はスカートの中心軸（バインドの x, z）。脚が布に入ったら、この軸から外へ押し出す。
		ID3D11Buffer* clothSB[3]; ID3D11ShaderResourceView* clothSRV[3]; int clothN, clothVN, clothHip; float clothAxis[2]; float clothY0;
		// 胸と袖。softN=0 はタイト（体に沿ったまま）。softBone は 0 胸、1 上腕左、2 前腕左、3 上腕右、4 前腕右。
		ID3D11Buffer* softSB[2]; ID3D11ShaderResourceView* softSRV[2]; int softN, softVN;
		int softBone[6];
		// 腰から下腹の断面。角度 16。体の中へ布を入れない。0 は未計測。
		float torsoR[16];
		float torsoC[3];
		int armJ[4][2];
		float bustA[2][4];
		float armA[4][4];
		float armB[4][4];
		// 脚の形の骨。segJ は [根元の骨, 先の骨]、segG は [0]=根元（xyz と長さ） [1]=骨の向き [2]=前 [3]=横（バインド）。
		// 0・1 は太もも左右（座ったかどうかもこれで見る）。4・5 は足。
		int segN; int segJ[CLOTH_SEGS][2]; float segG[CLOTH_SEGS][4][4];
		int brief; // 1 = 水着とズボン以外。股にパンツを足す
		int pants; // 1 = 脚ごとの筒。パンツは足さない
		// 1/2 系の手足の骨は肉の芯から数 cm ずれる。当たりの軸はバインドの関節にこれを足す（0 系は 0）。
		float jOff[64][3];
		AvaCache() : model(0), cos(0), cup(0), backY0(0), backDy(0), backN(0), clothN(0), clothVN(0), clothHip(-1), softN(0), softVN(0), segN(0), brief(0), pants(0) {
			memset(jOff, 0, sizeof(jOff));
			for (int i = 0; i < 32; i++) backZ[i] = 0;
			for (int b = 0; b < 3; b++) { clothSB[b] = NULL; clothSRV[b] = NULL; }
			softSB[0] = softSB[1] = NULL; softSRV[0] = softSRV[1] = NULL;
			clothAxis[0] = clothAxis[1] = clothY0 = 0.f;
			memset(torsoR, 0, sizeof(torsoR));
			torsoC[0] = torsoC[1] = torsoC[2] = 0.f;
			for (int i = 0; i < 6; i++) softBone[i] = -1;
			for (int i = 0; i < 4; i++) armJ[i][0] = armJ[i][1] = -1;
			memset(bustA, 0, sizeof(bustA));
			memset(armA, 0, sizeof(armA));
			memset(armB, 0, sizeof(armB));
			for (int i = 0; i < 4; i++) armB[i][3] = -1.f;
			memset(segJ, 0, sizeof(segJ)); memset(segG, 0, sizeof(segG));
		}
	};
	char m_avaSeg[64][24];
	int m_avaSegN;
	int m_avaHide;
	int m_avaLoading;
	int m_avaBuildOnly;
	int m_avaLoadFull;
	int m_avaPct;
	int m_avaShown;
	int m_avaBatchN;
	int m_avaBatchI;
	int m_avaBatchFrame;
	BOOL m_avaFlashed;
	int AvatarLoadPct() const { return m_avaPct; }
	// 衣装ごとに、最初に頼んだフレーム。別のキャラが待ちを消さない。
	struct AvaWait { int model, cos, cup, frame; };
	AvaWait m_avaWait[32];
	AvaBody m_avaBody[2];
	Fix<AvaCos, 256> m_avaCos;
	Fix<AvaModel, 64> m_avaModels;
	Fix<AvaCache, 128> m_avaCache;
	void LoadAvatarPack();
	void ReleaseAvatarCache();
	int AvatarCount(int gender) const;
	// avatar は性別ごとに 1 から。作れないときは FALSE（呼び手が元の体を描く）。
	// cup は 0=A〜BUST_N-1=H。owner は布の揺れを持つキャラ（NULL なら体に沿わせたまま）。
	BOOL DrawAvatar(int model, int avatar, int cup, const Pose& pose, const M4& world, const DrawParams& dp, const void* owner = NULL);
	// 直前の DrawAvatar が、裸の体を出さず次のフレームで着せるとき TRUE。
	BOOL AvatarHide() const { return m_avaHide; }
	// 衣装の作り直しや arena の開放で、このフレームは時間がかかると分かっている。
	BOOL AvatarLoading() const { return m_avaLoading; }
	// 着ている衣装の、その高さでの背中の外面（モデル空間の +Z）。無ければ -1e9。
	float AvatarClothBack(int model, int avatar, float y);
	BOOL DrawHumanHair(int model, int style, int headJ, const Pose& pose, const M4& world, const DrawParams& dp, int avatar, const void* owner = NULL);
	void EnsureScalp(int model, int headJ, const void* hostSk = NULL);
	void LoadHairPack();
	void ReleaseHair();
	// jig は頂点ごとの胸の揺れの重み（焼いた差分）。amt は揺れの倍率。cloth を渡すと、その衣装の布を owner の状態で動かす。
	void SkinAndDraw(CreatureSkin& src, GpuMesh& base, const float* jig, float amt, const Pose& pose, const M4& world, const DrawParams& dp,
		AvaCache* cloth = NULL, const void* owner = NULL);
	int FindModel(const char* n) const;
	int FindAttach(const char* n) const;
	int FindStatic(const char* n) const;
	void DrawStaticNamed(const char* name, const M4& world, const DrawParams& dp);
	void SetGustHide(const float* xz8);
	int CreatureCount() const { return (int)m_creatures.size(); }
	BOOL CreatureExtent(int model, float& cx, float& cy, float& cz, float& rad) const;
	// 今のポーズでスキンしたメッシュの中心と半径（モデル空間）。肖像の枠はこれをワールドへ変換して使う。
	BOOL CreaturePosedExtent(int model, const Pose& pose, float& cx, float& cy, float& cz, float& rad) const;
	int CreatureModel(int i) const {
		if (m_monN > 0) return (i >= 0 && i < m_monN) ? m_monModel[i] : -1;
		return (i >= 0 && i < (int)m_skins.size()) ? m_skins[i].model : -1;
	}
	void DrawSkinnedCreature(int i, const Pose& pose, const M4& world, const DrawParams& dp, const void* owner = NULL);
	int GearCount() const { return (int)m_gearShown; }
	BOOL GearIsBow(int i) const { return i >= 0 && i < (int)m_gearGrip.size() && m_gearGrip[i] == GRIP_BOW; }
	int GearGrip(int i) const { return i >= 0 && i < (int)m_gearGrip.size() ? m_gearGrip[i] : GRIP_NONE; }
	void DrawCreature(int i, const M4& world, const DrawParams& dp);
	void DrawGear(int i, const M4& world, const DrawParams& dp);
	int AddProcModel(const Model& m, const Buf<VtxK>& v, const Buf<WORD>& idx);
	BOOL MakeMesh(GpuMesh& out, const void* v, UINT stride, UINT nv, const WORD* idx, UINT ni, BOOL dynamic = FALSE);
	BOOL LoadPngTex(const BYTE* data, UINT len, int slot);
	BOOL MakeMesh32(GpuMesh& out, const void* v, UINT stride, UINT nv, const UINT* idx, UINT ni);

	// ポーズ
	void EvalPose(const Model& m, int clipA, float tA, int loopA, int clipB, float tB, int loopB, float blend, const PoseMods* mods, Pose& out, const Q4* holdQ = NULL, const V3* holdP = NULL, int holdN = 0) const;
	void EvalPoseLocal(const Model& m, const Q4* rot, const V3* trans, const PoseMods* mods, Pose& out) const;
	void FinishPose(const Model& m, Pose& p, const PoseMods* mods = NULL) const;

	// フレーム
	void BeginFrame();
	void SetCamera(const M4& view, const M4& proj, V3 eye, float time);
	void SetLight(V3 dirToLight, V3 focus, float radius);
	void SetFog(float start, float end, float heightFog, DWORD color);
	void SetSight(const float* xz, int n, float radius);
	void SetVeilMask(int on);
	void SetTheme(int theme) { m_theme = theme; }
	void SetSky(int wx, int hour) { m_wx = wx; m_hour = hour; }
	int CurWeather() const { return m_wx; }
	int CurTheme() const { return m_theme; }
	int CurHour() const { return m_hour; }
	float CurGroundWet() const { return m_fcb.fxMore[0]; }
	unsigned CurFrame() const { return m_frame; }
	BOOL CurFlood(float& surfY) const { surfY = m_fcb.flood[0]; return m_fcb.flood[1] > 0.5f; }
	void SetFloodPlane(float surfaceY, int on, float oceanSpan = 1.f)
	{
		m_fcb.flood[0] = surfaceY;
		m_fcb.flood[1] = on ? 1.f : 0.f;
		float under = 0.f;
		if (on) under = Clampf((surfaceY - m_eye.y + 0.14f) / 1.45f, 0.f, 1.f);
		m_fcb.flood[2] = under;
		m_fcb.flood[3] = on ? Clampf(oceanSpan, 0.f, 1.f) : 0.f;
	}
	void SetFieldGrade(float grav, float recoil, float fault, float frost)
	{
		m_fcb.field[0] = grav;
		m_fcb.field[1] = recoil;
		m_fcb.field[2] = fault;
		m_fcb.field[3] = frost;
	}
	void SetScreenFx(float crit, float fairy, float lightning, float quake, float wet, BOOL cutScene, BOOL hasMarks, float hit = 0.f)
	{
		m_fcb.fxNow[0] = crit;
		m_fcb.fxNow[1] = fairy;
		m_fcb.fxNow[2] = lightning;
		m_fcb.fxNow[3] = hasMarks ? 1.f : 0.f;
		m_fcb.fxMore[0] = wet;
		m_fcb.fxMore[1] = quake;
		m_fcb.fxMore[2] = cutScene ? 1.f : 0.f;
		m_fcb.fxMore[3] = m_inPortrait ? 1.f : 0.f;
		m_fcb.camFwd[3] = hit;
	}
	void UploadGroundMarks(const BYTE* rgba256);
	void SetAmbient(DWORD sky, DWORD ground, float strength, float hard);
	void BeginShadowPass();
	void BeginMainPass();
	// 標準以上。床へキャラ・敵・上位レイヤーを映す。失敗したら本描画だけ。
	BOOL BeginReflectPass(float planeY, V3 lookAt);
	void EndReflectPass();
	void ReuseReflect(float planeY);
	void DrawSky(DWORD top, DWORD bottom, int speedLines, DWORD lineColor);
	void SetPortraitBg(DWORD c)
	{
		m_ptClear[0] = (c & 255) / 255.f;
		m_ptClear[1] = ((c >> 8) & 255) / 255.f;
		m_ptClear[2] = ((c >> 16) & 255) / 255.f;
		m_ptClear[3] = 1.f;
	}
	// 描き直さない枠があるときだけ、前の面を写す。全員描くなら写さない。
	void SetPortraitPreserve(BOOL keep) { m_ptPreserve = keep ? 1 : 0; }
	void SetChrome(int tier) { m_chrome = tier < 0 ? 0 : (tier > 4 ? 4 : tier); }
	unsigned PortraitVisKey(const Pose& pose, const DrawParams& dp) const;
	BOOL PortraitCanSkip(int slot, unsigned key, unsigned extra) const;
	void PortraitDidDraw(int slot, unsigned key, unsigned extra);
	void PortraitHoldClear(int slot);
	void PortraitHoldReset();
	void ClearDepth();
	void CommitFrame() { UpdateFrameCB(); }
	void SetShadowEnabled(BOOL on) { m_fcb.light[3] = (on && m_shSrv) ? 1.f : 0.f; }
	Pass CurPass() const { return m_pass; }

	void DrawStatic(const GpuMesh& m, const M4& world, const DrawParams& dp);
	void BeginInstBatch();
	void EndInstBatch();
	void FeedInst();
	// カットシーンのキャラ描画前。滝の定数と分割を捨て、布も置き直す。
	void ResetActorPipe();
	void SetCutActors(BOOL on) { m_cutActors = on; }
	BOOL CutActors() const { return m_cutActors; }
	// 作成プレビューは布の見え方をそのままにする。戦闘・カット・拠点は 1。
	void SetStageWind(BOOL on) { m_stageWind = on; }
	BOOL StageWind() const { return m_stageWind; }
	void SetPreviewPost(BOOL on) { m_previewPost = on; }
	BOOL InPortrait() const { return m_inPortrait; }
	// m の索引で、頂点だけ v に差し替えて描く（毎フレーム CPU で動かす髪など）。
	void DrawStaticVerts(const GpuMesh& m, const VtxS* v, UINT nv, const M4& world, const DrawParams& dp);
	void DrawSkinned(const Model& m, const Pose& p, const M4& world, const DrawParams& dp);
	void DrawAttach(const Attach& a, const Pose& p, int joint, const M4& world, const DrawParams& dp, const M4* extra = NULL);
	void SetSceneShift(const M4& m) { m_sceneShift = m; }
	void SetCamNear(float hide, float solid, float ghost = 0.f) { m_fcb.camNear[0] = hide; m_fcb.camNear[1] = solid; m_fcb.camNear[2] = ghost; }
	void SetCamFwd(float x, float y, float z) { m_fcb.camFwd[0] = x; m_fcb.camFwd[1] = y; m_fcb.camFwd[2] = z; }
	void SetCoverGhost(float ax, float ay, float az, float cx, float cy, float cz, int haveCursor, float radius, float focusY, int layerFade, float yLo = -1e8f, float yHi = -1e8f);
	void ClearCoverGhost();
	void DrawTerrain();
	void DrawTerrainGhost();
	BOOL GroundChunkVisible() const;
	void SetFadeAbove(int layer, int x = -1, int z = -1, float y = -999.f) { m_fadeAbove = layer; m_fadeX = x; m_fadeZ = z; m_fadeY = y; }
	void SetCutDeck(int deck) { m_cutDeck = deck; }
	void SetDepthWrite(BOOL on) { if (m_ctx) m_ctx->OMSetDepthStencilState(on ? m_dsWrite : m_dsRead, 0); }
	void SetDepthTest(BOOL on) { if (m_ctx) m_ctx->OMSetDepthStencilState(on ? m_dsWrite : m_dsOff, 0); }
	// キューに積む描画へ深度を残す。SetDepthTest は直後の DrawStatic に届かない。
	void SetDepthWant(BOOL on) { m_dsWant = on ? m_dsWrite : m_dsOff; if (m_ctx) m_ctx->OMSetDepthStencilState(m_dsWant, 0); }
	void DrawWater();
	void DrawWaterTris(const VtxS* v, int n, DWORD waterCol);
	// 水没の水面。地形が変わるまで GPU 側のバッファを使い、毎フレーム組み直さない。
	BOOL FloodMeshReady(unsigned key) const;
	void UploadFloodMesh(unsigned key, const VtxS* v, int n);
	void DrawFloodMesh(DWORD waterCol);
	void DropFloodMesh();
	void SetLiquidRipples(const float* rip, int n);
	void SetStageId(int stage);
	void DrawOverlayQuads(const VtxS* q, int n, int cursorStyle);
	void DrawParticles(const Particle* ps, int n, const M4* mapXform = NULL);
	void DrawCutFx(const CutFxPt* fx, int n);
	void PortraitFeatherReset();
	void PortraitFeatherAdd(int slot, const Particle* ps, int n);
	void PortraitFeatherUpload();
	void PortraitFeatherDraw(int slot);
	void DrawRibbon(const Buf<VtxP>& v);
	enum { WX_GPU_MAX = 8192, WX_GPU_ACT = 80 };
	BOOL WxGpuReady() const { return m_csWx != NULL && m_wxGpuUAV[0] != NULL && m_wxGpuUAV[1] != NULL && m_vsPWx != NULL && m_gsP != NULL; }
	void TickWxGpu(float dt, int wx, const V3& fwd, const V3& side, const V3& wind, float gust, int nAct, const float* act4, const float* height64, float heat, float camDist = 10.f);
	void DrawWxGpu();
	V3 LastEye() const { return m_eye; }
	V3 LastCamFwd() const { return Norm(v3(m_view.m[2], m_view.m[6], m_view.m[10])); }
	void QueryBodySway(const void* owner, const V3& pos, float time, int seed, float& swayX, float& swayZ, float& skirtAmt) const;

	// 地形
	BOOL BuildTerrain(Map& m);
	float SolidTop(float x, float z) const;
	BOOL SolidBumpy(int x, int z, float floorY) const;
	void BuildMinimap(const Map& m);
	// 拠点の地形を戦闘の地形と別に残す。段・気候・種が同じなら、帰るときに作り直さない。
	void ParkHomeLand(int stage, int theme, DWORD seed);
	BOOL HomeLandParked(int stage, int theme, DWORD seed) const;
	void RestoreHomeLand();
	void DropHomeLand();
	ID3D11ShaderResourceView* MinimapSrv(int layer = 0) {
		if (layer < 0 || layer >= LAY_N) layer = 0;
		return m_srvMiniL[layer] ? m_srvMiniL[layer] : m_srvMiniL[0];
	}
	int MinimapLayers() const { return m_miniN < 1 ? 1 : m_miniN; }
	struct SceneryPuff { float x, y, z; int kind; };
	int SceneryPuffCount() const { return m_puffN; }
	SceneryPuff SceneryPuffAt(int i) const
	{
		SceneryPuff s = {};
		if (i >= 0 && i < m_puffN && i < 24) s = m_puff[i];
		return s;
	}

	// ポートレート
	enum { PORTRAIT_N = 24, PORTRAIT_PX = 512 };
	BOOL BeginPortrait(int slot);
	void EndPortrait();
	void FinishPortraits();
	ID3D11ShaderResourceView* PortraitSrv() { return m_srvPortrait; }

	// HUD
	void BeginHud();
	// 読み込み中は時刻が止まっている。空と後処理を一度描いた絵を、進捗の塗り直しに使う。
	BOOL LoadSkyReady() const;
	void RememberLoadSky();
	void ShowLoadSky();
	void DropLoadSky();
	void HudRect(float x, float y, float w, float h, DWORD c);
	void HudRectGrad(float x, float y, float w, float h, DWORD top, DWORD bottom);
	void HudFrame(float x, float y, float w, float h, float t, DWORD c);
	void HudPanel(float x, float y, float w, float h, DWORD fill, DWORD border, float alpha = 1.f);
	void HudGlass(float x, float y, float w, float h, DWORD fill, DWORD border, float alpha = 1.f);
	void HudImage(ID3D11ShaderResourceView* srv, float x, float y, float w, float h, float u0, float v0, float u1, float v1, DWORD c);
	void HudQuad(ID3D11ShaderResourceView* srv, const float* xy, const float* uv, DWORD c);
	// align: 0=左 1=中央 2=右。戻り値: 描画幅
	float HudText(const wchar_t* s, float x, float y, float px, DWORD c, int align = 0, int bold = 0, int shadow = 1, float alpha = 1.f);
	float TextWidth(const wchar_t* s, float px, int bold = 0);
	void HudTextBox(const wchar_t* s, float x, float y, float w, float h, float px, DWORD c, int bold = 0);
	void EndHud();
	void Present();
	void Present(int slots, int wantHz);
	void MarkGpuBegin();
	void MarkGpuEnd();
	float GpuMs() const { return m_gpuMs; }
	void EndFrameTextGc();
	BOOL FrameReady();             // 待機オブジェクト（ブロックしない）
	void WaitFrame();              // V-Sync / スロット待ち。描画時間には入れない
	BOOL PresentBusy() const { return m_presentBusy; }
	BOOL RefreshSurface();         // 表示後にスワップチェインを付け直す
	BOOL DeviceLost() const { return m_lost; }

	BOOL ProjectToScreen(V3 p, float& sx, float& sy) const;
	// 揺れを混ぜない視点。コマンドメニューはこちらへ出す。
	void SetMenuCamera(const M4& view, const M4& proj);
	BOOL ProjectMenu(V3 p, float& sx, float& sy) const;
	BOOL InView(V3 p, float radius) const;
	BOOL InLight(V3 p, float radius) const;
	BOOL BoundVisible(float cx, float cy, float cz, float rad) const;
	void ScreenRay(float sx, float sy, V3& org, V3& dir) const;

	HRESULT LastError() const { return m_lastHr; }
	int FailStage() const { return m_failStage; }

	DWORD m_frame;
	M4 m_view, m_proj, m_vp, m_sceneShift;
	M4 m_menuVp;
	BOOL m_menuCam;
	V3 m_eye;
	float m_time;

private:
	BOOL CreateShaders();
	BOOL CreateStates();
	BOOL CreateTargets();
	void ReleaseTargets();
	void ParkTargets(int fp);
	BOOL TakeTargets(int fp);
	void DropTargetCache();
	void WarmTargets();
	void WarmLooks(int theme);
	void BindLooks();
	void DropLooks();
	BOOL ApplyPost();
	BOOL CreateProcTextures();
	void PollStageLook();
	TextSprite* GetText(const wchar_t* s, float px, int bold, int shadow, int box, float boxW, float boxH);
	void FlushHud();
	void UpdateFrameCB();
	void SetObj(const M4& world, const DrawParams& dp, float outlineW);
	void BindForPass(BOOL skinned, BOOL outline);
	void ClearTess();
	void FlushQueuedDraws();
	void EnqueueStatic(const GpuMesh& m, const M4& world, const DrawParams& dp, float outlineW, BOOL outline);
	void DrawStaticNow(const GpuMesh& m, const M4& world, const DrawParams& dp);
	void ReleaseSkinGpu(CreatureSkin& src);
	BOOL EnsureSkinGpu(CreatureSkin& src, const float* jig);
	void UpdateFaceGpu(CreatureSkin& src, int face);
	BOOL GpuSkinAndDraw(CreatureSkin& src, const float* jig, float amt, const Pose& pose, const M4& world, const DrawParams& dp, GpuMesh& base,
		AvaCache* cloth, const void* owner);
	// 布の状態はキャラごと。同じ衣装の人が並んでも、影と本描画で二度描いても、1 フレームに 1 歩だけ進める。
	struct ClothInst {
		const void* owner; int model, cos, cup, n;
		ID3D11Buffer* sb; ID3D11UnorderedAccessView* uav;
		ID3D11Buffer* softSb; ID3D11UnorderedAccessView* softUav;
		DWORD frame; float time; M4 world; int valid;
		float limbPrev[CLOTH_SEGS][3];
		float handPrev[2][3];
		float clothHandPrev[2][3];
		float vel[3];
		int limbOk;
		int clothHandOk;
		int slot;
		float hipPrev[3];
		int hipPrevOk;
		float prevFly, prevGait;
		// そよ風・強風・暴風・上風・下風は足す前に別々に覚える。ゲートが落ちても数十フレーム残す。
		struct Chan { float d[3]; float amp; float env; int hold; };
		Chan breeze, strong, gale, up, down;
		ClothInst() : owner(NULL), model(-1), cos(-1), cup(-1), n(0), sb(NULL), uav(NULL), softSb(NULL), softUav(NULL), frame(0), time(0), valid(0), limbOk(0), clothHandOk(0), slot(-1), hipPrevOk(0), prevFly(-1.f), prevGait(-1.f) {
			world = MIdent();
			memset(limbPrev, 0, sizeof(limbPrev));
			memset(handPrev, 0, sizeof(handPrev));
			memset(clothHandPrev, 0, sizeof(clothHandPrev));
			vel[0] = vel[1] = vel[2] = 0.f;
			hipPrev[0] = hipPrev[1] = hipPrev[2] = 0.f;
			memset(&breeze, 0, sizeof(breeze));
			memset(&strong, 0, sizeof(strong));
			memset(&gale, 0, sizeof(gale));
			memset(&up, 0, sizeof(up));
			memset(&down, 0, sizeof(down));
		}
	};
	Fix<ClothInst, CLOTH_INST> m_clothInst;
	void RunCloth(AvaCache& ac, const void* owner, CreatureSkin& src, const Pose& pose, const M4& world, const DrawParams& dp, const float* bustLag = NULL);
	void FlushClothPend();
	void FlushHairPend();
	void ReleaseClothInst();
	void HudPush(float x, float y, float w, float h, float u0, float v0, float u1, float v1, DWORD c0, DWORD c1, ID3D11ShaderResourceView* srv);

	HWND m_hwnd;
	HANDLE m_wait;
	ID3D11Query* m_qDisjoint;
	ID3D11Query* m_qTs0;
	ID3D11Query* m_qTs1;
	float m_gpuMs;
	BOOL m_gpuArmed;
	BOOL m_lost;
	BOOL m_exclusive;
	BOOL m_presented;
	BOOL m_presentBusy;
	BOOL m_tear;
	BOOL m_occluded;
	DWORD m_waitStuck;   // 退役待ちが始まった時刻。0 は待ちなし
	DWORD m_lastRebind;  // 未合成のまま付け直した時刻
	int m_w, m_h;
	int m_quality;
	int m_qPlus;
	int m_gpu; // 0不明 1NVIDIA 2AMD 3Intel
	BOOL m_allowTess;
	BOOL m_tessOn;
	int m_bindKey;
	int m_hudPipe;
	ID3D11ShaderResourceView* m_lastPsSrv;
	ID3D11DepthStencilState* m_dsWant;
	int m_msaa;
	HRESULT m_lastHr;
	int m_failStage;
	BOOL m_assetsOk;
	TacLoadPulseFn m_loadFn;
	void* m_loadUser;
	Pass m_pass;

	ID3D11Device* m_dev;
	ID3D11DeviceContext* m_ctx;
	ID3D11DeviceContext1* m_ctx1;
	IDXGISwapChain1* m_swap;
	ID3D11RenderTargetView* m_bbRtv;
	ID3D11Texture2D* m_bb;
	ID3D11Texture2D* m_loadSky;
	int m_loadSkyW, m_loadSkyH;
	ID3D11Texture2D* m_avaPlate;
	int m_avaPlateW, m_avaPlateH;
	void RestoreAvaPlate();
	ID3D11Texture2D* m_msTex;
	ID3D11RenderTargetView* m_msRtv;
	ID3D11Texture2D* m_dsTex;
	ID3D11DepthStencilView* m_dsv;
	ID3D11Texture2D* m_sceneTex;
	ID3D11RenderTargetView* m_sceneRtv;
	ID3D11ShaderResourceView* m_sceneSrv;
	ID3D11Texture2D* m_refTex;
	ID3D11RenderTargetView* m_refRtv;
	ID3D11ShaderResourceView* m_refSrv;
	ID3D11Texture2D* m_refDs;
	ID3D11DepthStencilView* m_refDsv;
	int m_refW, m_refH;
	float m_refBlur;
	int m_reflecting;
	M4 m_refSavedVp;
	M4 m_refSavedCull;
	float m_refSavedEyeY, m_refSavedSx, m_refSavedSy;
	float m_refSavedNear0, m_refSavedNear1;
	int m_refSavedDeck;
	ID3D11Texture2D* m_blA;
	ID3D11RenderTargetView* m_blARtv;
	ID3D11ShaderResourceView* m_blASrv;
	ID3D11Texture2D* m_blB;
	ID3D11RenderTargetView* m_blBRtv;
	ID3D11ShaderResourceView* m_blBSrv;
	ID3D11Texture2D* m_zTex;
	ID3D11RenderTargetView* m_zRtv;
	ID3D11Texture2D* m_zRes;
	ID3D11ShaderResourceView* m_zSrv;
	ID3D11Texture2D* m_dofTex;
	ID3D11RenderTargetView* m_dofRtv;
	ID3D11ShaderResourceView* m_dofSrv;
	int m_blW, m_blH;
	ID3D11Texture2D* m_shTex;
	ID3D11DepthStencilView* m_shDsv;
	ID3D11ShaderResourceView* m_shSrv;
	int m_shSize;
	ID3D11Texture2D* m_ptTex;
	ID3D11RenderTargetView* m_ptRtv;
	ID3D11ShaderResourceView* m_srvPortrait;
	ID3D11Texture2D* m_ptDs;
	ID3D11DepthStencilView* m_ptDsv;

	ID3D11VertexShader* m_vsS;
	ID3D11VertexShader* m_vsSh;
	ID3D11VertexShader* m_vsB;
	ID3D11VertexShader* m_vsBSh;
	ID3D11VertexShader* m_vsKSh;
	ID3D11VertexShader* m_vsK;
	ID3D11PixelShader* m_psM;
	ID3D11PixelShader* m_psO;
	ID3D11PixelShader* m_psOV;
	ID3D11VertexShader* m_vsH;
	ID3D11PixelShader* m_psH;
	ID3D11VertexShader* m_vsP;
	ID3D11VertexShader* m_vsPT;
	ID3D11GeometryShader* m_gsP;
	ID3D11PixelShader* m_psP;
	ID3D11VertexShader* m_vsCutFx;
	ID3D11GeometryShader* m_gsCutFx;
	ID3D11PixelShader* m_psCutFx;
	ID3D11InputLayout* m_ilCutFx;
	ID3D11VertexShader* m_vsQ;
	ID3D11PixelShader* m_psSky;
	ID3D11PixelShader* m_psSkyT[TH_COUNT];
	ID3D11PixelShader* m_psBloom;
	ID3D11PixelShader* m_psBlur;
	ID3D11PixelShader* m_psGrade;
	ID3D11PixelShader* m_psGradeTiny;
	ID3D11PixelShader* m_psCut;
	ID3D11PixelShader* m_psDofH;
	ID3D11PixelShader* m_psDofU;
	ID3D11VertexShader* m_vsT;
	ID3D11HullShader* m_hsT;
	ID3D11DomainShader* m_dsT;
	ID3D11PixelShader* m_psUi;
	ID3D11PixelShader* m_psGround[TH_COUNT];
	ID3D11PixelShader* m_psTheme;
	ID3D11PixelShader* m_psProp;
	ID3D11PixelShader* m_psWater;
	ID3D11PixelShader* m_psLava;
	ID3D11PixelShader* m_psOverride;
	ID3D11Texture2D* m_groundTex;
	ID3D11ShaderResourceView* m_groundSrv;
	ID3D11Texture2D* m_photoTex;
	ID3D11ShaderResourceView* m_photoSrv;
	ID3D11Texture2D* m_sphereTex;
	ID3D11ShaderResourceView* m_sphereSrv;
	ID3D11Texture2D* m_envTex;
	ID3D11ShaderResourceView* m_envSrv;
	int m_envTheme, m_envBucket, m_photoSide, m_photoLive;
	ID3D11Texture2D* m_matTex;
	ID3D11ShaderResourceView* m_matSrv;
	ID3D11Texture2D* m_skinArr;
	ID3D11ShaderResourceView* m_skinArrSrv;
	ID3D11Texture2D* m_gndX;
	ID3D11ShaderResourceView* m_gndXSrv;
	ID3D11Texture2D* m_marksTex;
	ID3D11ShaderResourceView* m_marksSrv;
	ID3D11ComputeShader* m_csSkin;
	ID3D11ComputeShader* m_csCloth[3];   // 格子を進める・辺を保って押し出す・頂点へ書く
	ID3D11ComputeShader* m_csSoft[2];    // 胸と袖を進める・頂点へ書く
	ID3D11Buffer* m_cbCloth;
	ID3D11Buffer* m_cbSoft;
	ID3D11Buffer* m_cbSkinBone;
	ID3D11Buffer* m_cbSkinParm;
	ID3D11Buffer* m_cbHairCloth;
	ID3D11Buffer* m_faceDummy;
	ID3D11ShaderResourceView* m_faceDummySRV;
	ID3D11Buffer* m_hairSB;
	ID3D11ShaderResourceView* m_hairBind;
	ID3D11Buffer* m_hairVB;
	ID3D11UnorderedAccessView* m_hairUAV;
	ID3D11Texture2D* m_hairTex;
	ID3D11ShaderResourceView* m_hairSrv;
	GpuMesh m_hairDraw;
	UINT m_hairNv;
	float m_hairCap[16][3];
	int m_hairCapN[16];
	ID3D11ComputeShader* m_csHair[2];
	ID3D11Buffer* m_cbHairSim;
	ID3D11ComputeShader* m_csWx;
	ID3D11VertexShader* m_vsPWx;
	ID3D11Buffer* m_wxGpuSB[2];
	ID3D11UnorderedAccessView* m_wxGpuUAV[2];
	ID3D11ShaderResourceView* m_wxGpuSRV[2];
	int m_wxGpuFlip;
	ID3D11Buffer* m_wxActSB;
	ID3D11ShaderResourceView* m_wxActSRV;
	ID3D11Buffer* m_wxHgtSB;
	ID3D11ShaderResourceView* m_wxHgtSRV;
	ID3D11Buffer* m_cbWx;
	int m_wxGpuN;
	int m_wxGpuWx;
	float m_wxHeat;
	ID3D11Buffer* m_hairGuideSB;
	ID3D11ShaderResourceView* m_hairGuide;
	ID3D11Buffer* m_hairVertSB;
	ID3D11ShaderResourceView* m_hairVert;
	int m_hairV0[16], m_hairVN[16];
	int m_hairI0[16], m_hairIN[16];
	int m_hairVMin[16], m_hairVMax[16];
	struct HairInst {
		const void* owner; int model, style;
		ID3D11Buffer* sb; ID3D11UnorderedAccessView* uav; ID3D11ShaderResourceView* srv;
		DWORD frame; float time; M4 world; int valid;
		float vel[3];
		int slot;
		int capeBit;
		float prevFly, prevGait;
		M4 place; int placeOk;
		HairInst() : owner(NULL), model(-1), style(-1), sb(NULL), uav(NULL), srv(NULL), frame(0), time(0), valid(0), slot(-1), capeBit(-1), prevFly(-1.f), prevGait(-1.f), placeOk(0) {
			world = MIdent();
			place = MIdent();
			vel[0] = vel[1] = vel[2] = 0.f;
		}
	};
	Fix<HairInst, HAIR_INST> m_hairInst;
	ID3D11Buffer* m_hairScratchSB;
	ID3D11UnorderedAccessView* m_hairScratchUAV;
	ID3D11ShaderResourceView* m_hairScratchSRV;
	void RunHair(int model, int style, int headJ, const Pose& pose, const M4& world, const void* owner, const M4& place, const M4& pal, ID3D11UnorderedAccessView* vertUAV, float cape, float girth = 1.f, float gait = 0.f, float fly = 0.f, const void* clothMem = NULL);
	void ReleaseHairInst();
	int m_scalpModel; // m_capDraw を作った体
	DWORD m_capC;     // 笠の頂点色。髪テクスチャの平均の明るさを根元の影で 8 割にした灰色
	Buf<VtxS> m_capBind;
	GpuMesh m_capDraw;
	enum { TAC_SCALP_CACHE = 32 };
	struct ScalpEntry { int model; GpuMesh draw; Buf<VtxS> bind; };
	ScalpEntry m_scalps[TAC_SCALP_CACHE];
	ID3D11InputLayout* m_ilS;
	ID3D11InputLayout* m_ilB;
	ID3D11InputLayout* m_ilK;
	ID3D11InputLayout* m_ilH;
	ID3D11InputLayout* m_ilP;
	ID3D11InputLayout* m_ilPT;
	ID3D11Buffer* m_cbFrame;
	ID3D11Buffer* m_cbAir;
	ID3D11Buffer* m_cbRipple;
	ID3D11Buffer* m_cbObj;
	ID3D11Buffer* m_cbBones;
	ID3D11Buffer* m_vbHud;
	ID3D11Buffer* m_vbDyn;
	ID3D11Buffer* m_floodVB;
	UINT m_floodN;
	unsigned m_floodKey;
	int m_floodLive;
	ID3D11Buffer* m_vbInst;
	ID3D11Buffer* m_ibQuad;
	UINT m_vbDynBytes;
	UINT m_vbInstBytes;
	UINT m_dynPos, m_dynOff, m_hudPos, m_instPos;
	void* DynMap(UINT bytes, UINT& off);
	ID3D11SamplerState* m_sLin;
	ID3D11SamplerState* m_sCmp;
	ID3D11SamplerState* m_sClamp;
	ID3D11RasterizerState* m_rsBack;
	ID3D11RasterizerState* m_rsFront;
	ID3D11RasterizerState* m_rsNone;
	ID3D11RasterizerState* m_rsShadow;
	ID3D11RasterizerState* m_rsHud;
	ID3D11DepthStencilState* m_dsWrite;
	ID3D11DepthStencilState* m_dsRead;
	ID3D11DepthStencilState* m_dsOff;
	ID3D11BlendState* m_bsOpaque;
	ID3D11BlendState* m_bsAlpha;
	ID3D11BlendState* m_bsPremul;
	ID3D11BlendState* m_bsAdd;

	enum { TEX_MAX = 16, TEX_WHITE = 15, TEX_ATLAS = 14, TEX_PAL = 13 };
	ID3D11Texture2D* m_tex[TEX_MAX];
	ID3D11ShaderResourceView* m_srv[TEX_MAX];
	ID3D11ShaderResourceView* SrvFor(int tex) { return (tex >= 0 && tex < TEX_MAX && m_srv[tex]) ? m_srv[tex] : m_srv[TEX_WHITE]; }
public:
	int TexPalette() const { return TEX_PAL; }
	int TexAtlas() const { return TEX_ATLAS; }
	int TexWhite() const { return TEX_WHITE; }
	static void PaletteUV(int idx, float& u, float& v);  // 16x16 パレット
	static DWORD PaletteColor(int idx);
private:
	ID3D11Texture2D* m_texMiniL[LAY_N];
	ID3D11ShaderResourceView* m_srvMiniL[LAY_N];
	int m_miniN;

	// 地形
	GpuMesh m_terrain;
	GpuMesh m_terrainChunk[16];
	GpuMesh m_cover1[16];
	GpuMesh m_cover2[16];
	GpuMesh m_cover3[16];
	GpuMesh m_cover4[16];
	int m_fadeAbove, m_fadeX, m_fadeZ;
	float m_fadeY;
	int m_cutDeck;
	int m_coverGhost;
	GpuMesh m_water;
	struct BoundMesh { GpuMesh mesh; float cx, cy, cz, rad; };
	BoundMesh m_waterChunk[16];
	BoundMesh m_lavaChunk[16];
	BOOL m_cutActors;
	BOOL m_stageWind;
	BOOL m_previewPost;
	unsigned m_cutActorGen;
	GpuMesh m_lava;
	struct PropBatch { GpuMesh mesh; float hue; float mat; float cx, cy, cz, rad; };
	Fix<PropBatch, 192> m_props;
	DWORD m_waterColor;
	int m_theme;
	int m_stageId;
	int m_wx;
	int m_hour;
	SceneryPuff m_puff[24];
	int m_puffN;
	// 戦闘へ入る直前の拠点。live のとき GPU メッシュはこちらにあり、描画中の地形は戦闘側。
	struct HomeLand {
		BOOL live;
		int stage, theme, drawTheme;
		DWORD seed;
		DWORD waterColor;
		int puffN, miniN;
		GpuMesh terrain;
		GpuMesh terrainChunk[16];
		GpuMesh cover1[16], cover2[16], cover3[16], cover4[16];
		GpuMesh water, lava;
		BoundMesh waterChunk[16], lavaChunk[16];
		Fix<PropBatch, 192> props;
		SceneryPuff puff[24];
		ID3D11Texture2D* texMini[LAY_N];
		ID3D11ShaderResourceView* srvMini[LAY_N];
		HomeLand() : live(FALSE), stage(0), theme(0), drawTheme(0), seed(0), waterColor(0), puffN(0), miniN(0)
		{
			memset(puff, 0, sizeof(puff));
			for (int i = 0; i < LAY_N; i++) { texMini[i] = NULL; srvMini[i] = NULL; }
		}
	} m_homeLand;
	void SwapHomeLand();
	void ReleaseHomeLandGpu();

	// フレーム定数
	struct FrameCB {
		M4 vp, lvp;
		float eye[4], light[4], fog[4], fogColor[4], screen[4], skyAmb[4], gndAmb[4], q[4];
		float sight[4];
		float ally[16][4];
		float camNear[4];
		float camFwd[4];
		float wxPack[4];
		M4 reflectVP;
		float reflectInfo[4];
		M4 invVP;
		float hole0[4]; // xyz=キャラ世界座標 w=半径（0でオフ）
		float hole1[4]; // xyz=カーソル世界座標 w=1なら有効
		float hole2[4]; // x=不透明帯の下端 y=他レイヤー透かし z=ゴーストパス w=周辺半径
		float fxNow[4]; // x=クリティカル画面 y=妖精画面 z=稲妻光 w=地面跡有効
		float fxMore[4]; // x=地面濡れ y=地震 z=カット中 w=ポートレート
		float flood[4];  // x=水面の高さ y=有効 z=視点が水中
		float field[4];  // x=高重力 y=低反発 z=断層の閃き w=凍土
	} m_fcb;
	M4 m_lightVP;
	M4 m_refSavedInv;

	// HUD
	Fix<VtxH, 24576> m_hud;
	ID3D11ShaderResourceView* m_hudSrv;
	enum { TAC_TEXTN = 512, TAC_TEXTK = 192, TAC_TEXTH = 1024 };
	struct TextSlot { wchar_t key[TAC_TEXTK]; TextSprite sp; int live; };
	TextSlot m_text[TAC_TEXTN];
	UINT m_textHash[TAC_TEXTN];
	int m_textNext[TAC_TEXTN];
	int m_textHead[TAC_TEXTH];
	BOOL m_inPortrait;
	int m_ptPreserve;
	int m_chrome;
	BOOL m_instOn;
	int m_portraitSlot;
	float m_ptClear[4];
	BOOL PushInst(const GpuMesh& m, const M4& world, const DrawParams& dp);
	void FlushInst();
};

} // namespace otac
