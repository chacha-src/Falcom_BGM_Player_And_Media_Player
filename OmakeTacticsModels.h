#pragma once
// おまけタクティクス: 表示用アクター（KayKit 人型＋手続きモンスター・髪・翼）

#include "OmakeTacticsRender.h"

namespace otac {

enum ClipId {
	CL_IDLE, CL_WALK, CL_RUN, CL_1H_CHOP, CL_1H_SLICE, CL_1H_STAB, CL_2H_CHOP, CL_2H_SPIN, CL_1H_SHOOT, CL_2H_SHOOT,
	CL_CAST_SHOOT, CL_CAST_RAISE, CL_CAST_LONG, CL_HIT_A, CL_HIT_B, CL_DEATH, CL_CHEER, CL_BLOCK, CL_DODGE, CL_2H_IDLE,
	CL_THROW, CL_PUNCH, CL_JUMP, CL_INTERACT, CL_TAUNT, CL_SPAWN, CL_USE,
	CL_IDLE_GLANCE_L, CL_IDLE_GLANCE_R, CL_IDLE_LOOK, CL_IDLE_STRETCH, CL_IDLE_SHIFT, CL_IDLE_CROSS,
	CL_STUN, CL_CONFUSE,
	CL_COUNT
};

struct Library {
	int bodyModel[B_COUNT];
	int skelModel[4];
	int procModel[5];
	int clipMap[4][CL_COUNT];
	GpuMesh hair[B_COUNT][HAIR_STYLES];
	GpuMesh humHair[HUM_HAIR_N][HAIR_STYLES];
	Buf<VtxS> humHairV[HUM_HAIR_N][HAIR_STYLES]; // 頭の骨の空間。αが小さいほど根元から遠い
	V3 humHairPivot[HUM_HAIR_N][HAIR_STYLES];            // 垂れる髪の付け根（後頭部の生え際）
	int humHairModel[HUM_HAIR_N];
	int humHairN;
	GpuMesh wing[2][2];     // [羽根/竜][0=右(-X) / 1=左(+X)]
	GpuMesh crown;
	GpuMesh ring;
	GpuMesh pyr;
	GpuMesh sq;
	GpuMesh orb;
	GpuMesh ice;
	GpuMesh cutCc0[8]; // 0-2岩 3氷 4葉 5金属 6小石 7柱。CC0写真付き
	int ready;
};

BOOL BuildLibrary(Renderer& r, Library& lib);
void ReleaseLibrary(Library& lib);
DWORD HairColor(int i);
float OutfitHue(int i);

struct Actor {
	int proc;           // 0=KayKit 1=手続き
	int model;
	int rig;
	int look;
	int body;
	int att[6], attJ[6], nAtt;
	int gearM[4], gearJ[4], nGear;
	int wepAtt, wepGear;  // att/gear のうち先頭から武器の数（アバター時はこれだけ描く）
	int hair;
	DWORD hairCol;
	int wings;
	int wingGrade;      // 0通常 1改 2聖 3女神。羽ばたきで羽根を散らす
	float wingPh;       // 羽ばたきの位相。降りた拍で羽根を出す
	float wingTear;     // 0付いている 1もげて落ちた
	float wingHop;      // 起き上がりのあと、飛び立つまでの残り秒
	int female;
	int face;           // 顔の型
	int avatar;         // アバター。人間は 1 から。0 は人間以外
	int bust;           // 胸の大きさ 0=A〜7=H
	float htScale;      // 身長。体は CS、武具と髪は同じ倍率
	float girth;        // 体型の胴の太さ。標準の体型で 1
	DWORD avaTint;      // 0 は服の染め色のまま
	float scale, hue;
	DWORD tint;
	float height;       // 頭上（ワールド）
	float hover;        // 浮遊高さ
	float flap;         // 1 で移動中のはばたき。0 は待機の羽ばたき
	float flyLean;      // 0=脚はクリップのまま 1=飛行で下半身が後ろへ流れる
	float crouch;       // 0..1 上レイヤーが低いときの屈み量
	float underRoof;    // 0..1 頭上に上レイヤーがあるとき翼を畳み気味にする
	int crouchRig;      // 骨格側で屈みを適用済みなら 1
	float legQ[7], legV[7]; // 浮いている人の脚の角度と速さ（左右の股・膝・足首、腰の前傾）。ActorUpdate のばねで積む
	float legT;         // 脚の揺れの時刻
	int legOk;          // legQ が入っているか
	int gait;           // Gait。移動の足取り
	PoseMods mods;
	int clip, prev;
	float t, pt, blend, blendDur;
	Q4 holdQ[MAXJ];     // 切替直前に出ていた骨。次のモーションへ補間する
	V3 holdP[MAXJ];
	int holdN;
	int loop, ploop;
	float animSpeed;
	float idleOfs;      // 待機の開始位置（秒）。全員が同じ拍で動かないようにする
	float idleSeed;     // 次の待機の種類を決める
	float blinkSeed;    // 瞬きの間隔。0 は瞬かない
	float recoil;       // 被ダメの仰け反り 0..1
	float recoilX, recoilZ;
	int skillPose;      // 再生中のスキル。人体はスキル別の型を引く。0 未満は通常攻撃
	int prevSkill;      // 混ぜ元のクリップを始めたときのスキル
	int grip[2];        // [右/左] 持ち物の指の型 GRIP_*。GRIP_NONE の手はクリップの指のまま
	unsigned long long gripMask[2];   // その手の指の骨（ビット = 関節番号）
	int gripClip;       // 人体の Grip クリップ。無ければ -1
	Pose pose;
	int poseValid;
	unsigned poseFrame;     // ActorPose した描画フレーム。同じフレームの再評価を省く
	float frameC[3], frameR; // 肖像の枠。同じクリップでは使い回す
	int frameClip, frameModel;
	const void* modelPtr;   // ActorPose 時に設定
	int poseHold;           // 0なし 1座り 2寝 3凍結（動き止め）
	float blinkSave;        // 0未満は未保存。凍結中は瞬きを止める
	int fallKind;           // 0未決 1.. 死亡の倒れ方。倒れたままでは変えない
	int riseKind;           // 起き上がりの種類
	int motPick;            // 回避・被弾・攻撃の型を振る番号
	float wetHit;           // 0..1 雨粒の直撃密度（降り始め・雨中で上昇、止むと真っ先に収まる）
	float wetSoak;          // 0..1 体・アバター衣装への浸潤度（濡れ濡れ感の中心。雨上がりは日差し・風・体温で乾燥）
	float wetHem;           // 0..1 下半身・スカート裾への流下保水量（上から下へ乾くため最後まで湿りが残る）
	float dryTop;           // 0..1 雨上がりの乾燥進行度（頭・肩・日向から下へ向かって乾いていく境界）
	float climChill;        // 0..1 寒冷反応（頬・鼻先・耳・肩・指先・膝が寒さで赤らみ、肌が引き締まる＋白い吐息）
	float climHeat;         // 0..1 猛暑・火照り・発汗反応（上気した紅潮＋汗の艶・玉の汗＋襟や胸元の汗じみ）
	float climAsh;          // 0..1 降灰の煤・黒ずみ付着（髪・肌・アバター裾が少し黒ずみ、雨で泥水として洗い流される）
	float climSand;         // 0..1 砂嵐の黄土砂塵付着（ブーツ・裾・肩に砂が積もり、風や雨で落ちる）
	float climSnow;         // 0..1 雪・霜の付着（頭頂・肩・胸元・ひだに積もり、晴天や暖気で解けて濡れへ変わる）
	float climMist;         // 0..1 濃霧のしっとり朝露・結露（髪先や産毛に微細な水滴が結ぶ）
	float mudWash;          // 0..1 灰や砂が雨で洗い流される最中の濁り水筋
	float wetLastT;         // 前回気候・濡れシミュレーション時刻
	unsigned wetFrame;      // 気候・濡れ更新済みフレーム番号
};

inline void ActorZeroEnvSim(Actor& a)
{
	a.wetHit = a.wetSoak = a.wetHem = a.dryTop = 0.f;
	a.climChill = a.climHeat = a.climAsh = a.climSand = a.climSnow = a.climMist = a.mudWash = 0.f;
	a.wetLastT = 0.f;
	a.wetFrame = 0;
}

inline void ActorCopyEnvSim(Actor& dst, const Actor& src)
{
	dst.wetHit = src.wetHit; dst.wetSoak = src.wetSoak; dst.wetHem = src.wetHem; dst.dryTop = src.dryTop;
	dst.climChill = src.climChill; dst.climHeat = src.climHeat;
	dst.climAsh = src.climAsh; dst.climSand = src.climSand;
	dst.climSnow = src.climSnow; dst.climMist = src.climMist;
	dst.mudWash = src.mudWash;
	dst.wetLastT = src.wetLastT; dst.wetFrame = src.wetFrame;
}

void ActorFromChar(Actor& a, Library& lib, Renderer& r, const CharData& c);
void ActorFromMonster(Actor& a, const Library& lib, const Renderer& r, int monster, int boss);
void ActorPlay(Actor& a, int clip, int loop, float blendTime = .15f);
// kind: 0待機 1歩き 2走り 3構え 4攻撃 5別の攻撃。飛行の歩きと走りは翼を大きく動かす。
// giveWings は人型だけ。飛行メッシュに翼を足すと体が二重になる。restart は同じループを頭からやり直す。
void ActorPreview(Actor& a, const Library& lib, const Renderer& r, int kind, int style, int idleClip, BOOL fly, BOOL giveWings, BOOL restart = FALSE);
void ActorUpdate(Actor& a, float dt);
float HumanBlinkSeed(int model, int face, int gender, int bust);
float HumanBlink(float time, float seed);
// 顔枠の「同じ絵」判定。表情・肌・服色を DrawParams に入れる。体の輪郭や歩行は触らない。
void PortraitVisFill(const Renderer& r, const Actor& a, float time, DrawParams& d);
float ActorClipLen(const Actor& a, const Library& lib, const Renderer& r, int clip);
// 構えで止める割合。人体のスキル別の型はその型の構えの時刻。
float ActorWindup(const Actor& a, const Renderer& r, int clip);
BOOL ActorClipDone(const Actor& a, const Library& lib, const Renderer& r);
void ActorPose(Actor& a, const Library& lib, const Renderer& r);
BOOL ActorDraw(Renderer& r, const Library& lib, Actor& a, const M4& world, const DrawParams& dp, float time);
M4 ActorWorld(const Actor& a, V3 pos, float face);
// 翼の羽根が付いている位置。along は 0 が根元、1 が先端。outDir は翼の外向き。
// phase を渡すとその羽ばたき角で測る。省略時は今の位相。
BOOL WingSpanPoint(Renderer& r, const Actor& a, const M4& world, int side, float along, V3& pos, V3& outDir, float phase = 1e9f);
// 翼がその瞬間に動いている向き（秒速）。羽根はこの方向へ離れ、その後は重力で落ちる。
BOOL WingSweepDir(Renderer& r, const Actor& a, const M4& world, int side, float along, V3& pos, V3& outDir, V3& sweep);
V3 ActorJointWorld(const Actor& a, const M4& world, int which);   // 0=頭 1=右手 2=胸

int AttackClipFor(int style, int variant, int skill = -1);
int CastClipFor(int skillKind, int skill = -1);

} // namespace otac
