#pragma once
#include "SasamiComposerDoc.h"
#include "CSasamiStaffCore.h"
#include "CSasamiScoreHist.h"

/* 既存の音符は消さない。イントロ／間奏は後ろへずらして空いた小節に足す。 */

enum ScAutoStyle : int {
	SC_AS_16BEAT = 0,
	SC_AS_8BEAT,
	SC_AS_REGGAE,
	SC_AS_TECHNO,
	SC_AS_HOUSE,
	SC_AS_TRANCE,
	SC_AS_DNB,
	SC_AS_HIPHOP,
	SC_AS_FUNK,
	SC_AS_DISCO,
	SC_AS_ROCK,
	SC_AS_METAL,
	SC_AS_BALLAD,
	SC_AS_WALTZ,
	SC_AS_BOSSA,
	SC_AS_SAMBA,
	SC_AS_SHUFFLE,
	SC_AS_MARCH,
	SC_AS_POLKA,
	SC_AS_CITYPOP,
	SC_AS_GAME,
	SC_AS_ORCH,
	SC_AS_AMBIENT,
	SC_AS_BREAKS,
	SC_AS_LATIN,
	SC_AS_ENKA,
	SC_AS_FUSION,
	SC_AS_ACOUSTIC,
	SC_AS_PIANO,
	SC_AS_FANFARE,
	SC_AS_SLOWROCK,
	/* --- v2 追加テーマ: コード運びのプロファイル付き（ジャズ/ブルース系ほか） --- */
	SC_AS_JAZZ,       /* スウィング 4ビート ii-V-I */
	SC_AS_SWINGJAZZ,  /* ビッグバンド寄りのスウィング */
	SC_AS_BEBOP,      /* 速いスウィング、細かいライド */
	SC_AS_BLUES,      /* 12 小節ブルース I7-IV7-V7 */
	SC_AS_SLOWBLUES,  /* 12/8 のスローブルース */
	SC_AS_ROCKNROLL,  /* 50s ロックンロール・シャッフル */
	SC_AS_GOSPEL,     /* ゴスペル/6-2-5-1 */
	SC_AS_SOUL,       /* モータウン・ソウル */
	SC_AS_RNB,        /* 現代 R&B */
	SC_AS_NEOSOUL,    /* ネオソウル、揺れたハット */
	SC_AS_COUNTRY,    /* カントリー・トレインビート */
	SC_AS_PUNK,       /* パンク、8 分全開 */
	SC_AS_GRUNGE,     /* グランジ、重いバックビート */
	SC_AS_SKA,        /* スカ、裏打ち */
	SC_AS_KAYOKYOKU,  /* 歌謡曲 */
	SC_AS_ANISON,     /* アニソン、疾走 16 ビート */
	SC_AS_CHIPTUNE,   /* チップチューン、アルペジオ */
	SC_AS_TRAP,       /* トラップ、ハットロール */
	SC_AS_DRILL,      /* ドリル、スライドベース */
	SC_AS_AFROBEAT,   /* アフロビート */
	SC_AS_SWING3,     /* ジャズワルツ 3/4 スウィング */
	SC_AS_TANGO,      /* タンゴ */
	SC_AS_FLAMENCO,   /* フラメンコ（ルンバ） */
	SC_AS_SURF,       /* サーフロック */
	SC_AS_LOFI,       /* ローファイ・ヒップホップ */
	SC_AS_DRUMSOLO,   /* ドラム主体、ブレイク連発 */
	SC_AS_EDM,        /* ビルドアップ付き EDM */
	SC_AS_DUBSTEP,    /* ダブステップ、ハーフタイム */
	SC_AS_SYNTHWAVE,  /* シンセウェイブ */
	/* --- v3 追加本格スタイル（全72スタイル） --- */
	SC_AS_FUTUREBASS, /* フューチャーベース、スーパーソー＆9th */
	SC_AS_EUROBEAT,   /* ユーロビート、高速オクターブベース＆シンセブラス */
	SC_AS_PROGROCK,   /* プログレロック、変則シンコペ＆オルガンユニゾン */
	SC_AS_KPOP,       /* K-POP モダンダンス、キレ16分＆ドロップ */
	SC_AS_CELTIC,     /* ケルト／アイリッシュ、笛＆ハープ疾走 */
	SC_AS_CINEMATIC,  /* シネマティック／トレーラー、重厚弦＆ホルン */
	SC_AS_VOCAROCK,   /* ボカロ高速ロック、超疾走ツービート＆ピアノ */
	SC_AS_CYBERPUNK,  /* サイバーパンク／ダークシンセ、歪み16分ベース */
	SC_AS_CHILLHOP,   /* チルホップ／ジャズホップ、緩めスウィング＆Rhodes */
	SC_AS_BIGBAND,    /* ミュージカル／ビッグバンド・ショー、華やかホーン */
	SC_AS_ACIDJAZZ,   /* アシッドジャズ／ファンクロック、クラビ＆スラップ */
	SC_AS_DEEPHOUSE,  /* ディープハウス／ミニマル、催眠サブ＆9thコード */
	/* --- v4 追加スタイル（エロティック・ムード・モード・沖縄／民族：全88スタイル） --- */
	SC_AS_TROPICALHOUSE, /* トロピカルハウス、温かなマリンバ＆艶4つ打ち */
	SC_AS_FUTURERNB,     /* フューチャーR&B、浮遊9thパッド＆スナップ揺れ */
	SC_AS_ALTRNB,        /* オルタナティブR&B、艶ダークスロー＆ベルベットEP */
	SC_AS_SLOWJAM,       /* スロウジャム／センシュアル、甘美スロー＆サックス */
	SC_AS_LOUNGE,        /* ミッドナイトラウンジ、夜のヴィブラフォン＆ボサ揺れ */
	SC_AS_NOIRJAZZ,      /* ノワールジャズ、煙たいミュート＆哀愁スウィング */
	SC_AS_DREAMPOP,      /* ドリームポップ、幻想リバーブギター＆シマーパッド */
	SC_AS_TRIPHOP,       /* トリップホップ、深いダウンテンポ＆ダークブレイク */
	SC_AS_DORIAN,        /* ドリアン・グルーヴ、洗練された i-IV モード進行 */
	SC_AS_PHRYGIAN,      /* フリジアン・ミステリー、妖艶な i-bII 異国進行 */
	SC_AS_LYDIAN,        /* リディアン・ドリーム、透明感あふれる #4 浮遊進行 */
	SC_AS_MIXOLYDIAN,    /* ミクソリディアン・ロック、爽快 I-bVII-IV 進行 */
	SC_AS_OKINAWA,       /* 沖縄・琉球、琉球音階＆三線・エイサー島唄ビート */
	SC_AS_WAFU,          /* 和風・雅、琴・尺八＆和太鼓・陰旋法 */
	SC_AS_ARABIAN,       /* アラビアン／中東、ヒジャーズ音階＆マクスーム律動 */
	SC_AS_NORDIC,        /* 北欧フォーク、ハープ＆フィドル・北方ドリアン */
	SC_AS_COUNT
};

/* 曲の運び（ノードごとに指定可能な8パターン）。
   生成メロディだけでなく、そのノードのドラム・ベース・コード・上モノ全部に効く。
   形式が「伴奏のみ」でも差が聞こえる。 */
enum ScMelFlow : int {
	SC_MF_STYLE = 0,  /* スタイル標準（運びを足さない） */
	SC_MF_STEP,       /* なめらか順次（ベースは歩行、跳躍を隣音へ） */
	SC_MF_HOOK,       /* フック反復（小節の前半を後半でもう一度） */
	SC_MF_LEAP,       /* ドラマチック跳躍（余白を開けて5度・オクターブ） */
	SC_MF_CLIMB,      /* 上昇ビルド（ノード頭は薄く、後ろほど厚く高く） */
	SC_MF_CALLRESP,   /* コール＆レスポンス（偶数小節が問い、奇数小節が答え） */
	SC_MF_ORNATE,     /* 16分装飾（隙間に経過音、ハットを細かく） */
	SC_MF_MINIMAL,    /* 余白ミニマル（拍頭だけ残して引き算） */
	SC_MF_COUNT
};

/* アレンジのかけ方。 */
enum ScArrangeMode : int {
	SC_AM_OVERLAY = 0, /* 前のスタイルを土台に、ぶつかる音は外し、足りない音は足す（重ね） */
	SC_AM_REWRITE = 1  /* 対象パートの既存ノートを一旦消し、進行に沿って作り直す（書き換え） */
};

/* 対象パートに与える役割。AUTO は中身から自動判定。 */
enum ScPartRole : int {
	SC_PR_AUTO = 0,
	SC_PR_DRUM,
	SC_PR_BASS,
	SC_PR_CHORD,
	SC_PR_MELODY,
	SC_PR_HARMONY,
	SC_PR_ARPEGGIO,
	SC_PR_PAD,
	SC_PR_COUNTER,
	SC_PR_STAB,
	SC_PR_COLOR,
	SC_PR_ROLE_COUNT
};

/* アレンジA〜P。同じ番号はいつも同じ伴奏。乱数では変えない。 */
enum { SC_ARRANGE_COUNT = 16 };

enum ScAutoJob : int {
	SC_AJ_DRUM = 1,
	SC_AJ_BASS = 2,
	SC_AJ_CHORD = 4,
	SC_AJ_MEL_VOL = 8,
	SC_AJ_MEL_PITCH = 16,
	SC_AJ_INTRO = 32,
	SC_AJ_BREAK = 64,
	SC_AJ_ENDING = 128
};

enum ScAutoErr : int {
	SC_AE_OK = 0,
	SC_AE_NONOTES = 1,
	SC_AE_EMPTY = 2,
	SC_AE_OVERFLOW = 3
};

/* secSeq の要素。SC_SEC_BODY は本体、SC_SEC_LOOP はループ位相リセット区切り「|」。 */
enum ScSecKind : int {
	SC_SEC_NONE = 0,
	SC_SEC_INTRO = 1,
	SC_SEC_BODY = 2,
	SC_SEC_INTER = 3,
	SC_SEC_END = 4,
	SC_SEC_LOOP = 5
};

/* GDIノード1枚ごとの個別編曲設定（小節数・回数・アレンジA..P・伴奏⇔BGM・曲の運び） */
struct ScSecNodeOpt {
	uint8_t kind;     /* ScSecKind */
	uint8_t bars;     /* 1ループ小節数 (1..64) */
	uint8_t repeat;   /* 繰り返し回数 (1..8) */
	uint8_t arrange;  /* アレンジ A..P (0..15) */
	uint8_t form;     /* 形式 0(伴奏)..100(BGM) */
	uint8_t melFlow;  /* 曲の運び ScMelFlow (0..7) */
	uint8_t drumArrange; /* ドラム専用アレンジ D.Arr A..P (0..15)。伴奏アレンジとは独立 */
};

/* ノードグラフの矢印。a の次に b。1本なら直列、同じ a から複数本なら同時ミックス。 */
struct ScSecLink {
	uint8_t a;
	uint8_t b;
};

struct ScAutoArrangeOpt {
	int style;
	int jobs;
	int introBars;
	int breakBars;
	int endBars;
	int pitchMode; /* 0 off, 1 harmony, 2 +scoop, 3 +octave */
	int isFm;
	int curPart;
	int defMeterN;
	int defMeterD;
	int defKey;
	ScStaffUi* ui;
	/* --- v2 --- すべて 0 のとき従来（自動）動作に一致する。 */
	int mode;             /* ScArrangeMode: 重ね / 書き換え */
	int useProg;          /* 1=テーマのコード進行を空き・書き換え小節へ適用 */
	int seed;             /* 変化の種。0=時刻から自動（毎回違う結果） */
	int variation;        /* 0..N コード進行の番号 */
	int patVar;           /* 0=アレンジA … SC_ARRANGE_COUNT-1。同じ番号はいつも同じ */
	uint32_t targetMask;  /* 伴奏を書く ch。0=自動（メロディパートは除く） */
	uint32_t drumMask;    /* ドラム出力に使う ch ビットマスク。0=自動 */
	uint8_t drumSlot[32]; /* ドラム ch ごとの枠 0=ドラム1 1=ドラム2（VST2 用） */
	uint8_t partRole[32]; /* 対象 ch ごとの役割 ScPartRole（AUTO=自動判定） */
	int genBars;          /* 本体の小節数。0=既存の長さ（無音時は16、音程は C4 として扱う） */
	int loopBars;         /* 同じ形に戻るまでの小節。0=スタイル（16〜64） */
	int loopTimes;        /* そのループを何回入れるか。1〜20。24小節×3回=72小節 */
	int melBars;          /* メロディの長さ（16〜256小節。0=本体/ループに合わせる） */
	int form;             /* 0=伴奏（メロディなし） … 100=BGM（メロディ入り） */
	int* docTempoT;       /* 非NULLならスタイル BPM を譜面の tempoT へ */
	int gsMap;            /* 0自動 1=55 2=88 3=88Pro 4=8820/8850 5=XG */
	/* セクション順（グラフ状の自由構成）。先頭から順に並べる。secSeqN=0 のときは従来の
	   固定構造（イントロ＋本体＋間奏＋本体＋エンディング）に一致する＝非破壊。 */
	uint8_t secSeq[32];
	uint8_t secSeqN;
	/* --- v3 --- ノード個別設定（secNodeN > 0 のときは各ノードの bars/repeat/arrange/form/melFlow を使用） */
	ScSecNodeOpt secNodes[32];
	uint8_t secNodeN;
	/* 矢印。1本は直列、同じ元から複数本は同時ミックス。循環した先は鳴らさない。 */
	ScSecLink secLinks[64];
	uint8_t secLinkN;
	/* --- v4 --- Ch1 既存メロディ専用アレンジ（対象パートに Ch1 をチェックしたときに作動） */
	int melHarmMode;   /* 0:なし 1:スタイル自動 2:下3度 3:上3度 4:下6度 5:3声コーラス 6:強拍・長音だけ */
	int melOctMode;    /* 0:なし 1:強拍・長音+1oct 2:全音+1oct 3:全音-1oct 4:上下octサンド 5:サビ/後半+1oct */
	int melOrnMode;    /* 0:なし 1:しゃくり(前打音) 2:装飾+経過音+モルデント 3:フェイク/艶グリス 4:トリル+じゃらん */
	int melRhythmFit;  /* 0:原曲リズム維持 1:スタイルリズムへ合わせる(16ビート/スウィング/シンコペ等) */
	int melHarmChMode; /* 0:Ch1に直接重ねる 1:別ch(ハモリch)へ分離 2:Ch1＋別ch両方で分厚く */
};

struct ScAutoArrangeResult {
	int err;
	int added;
	int removed;      /* 書き換えで消した既存ノート数 */
	int chDrum, chBass, chChord, chHarm;
	uint32_t usedMask; /* 実際に鳴った通常 ch */
	uint32_t usedDrum; /* 実際に鳴ったドラム ch */
	wchar_t msg[256];
};

struct ScAutoArrangeHost {
	ScEvent* ev;
	int* evCount;
	int evMax;
	ScStaffUi* ui;
	ScScoreHist* hist;
	int isFm;
	int curPart;
	int defMeterN;
	int defMeterD;
	int defKey;
	int* tempoT; /* 非NULLならスタイルのテンポを譜面へ書く */
	int gsMap; /* 0自動 1=55 2=88 3=88Pro 4=8820/8850 5=XG */
	void* ctx;
	void (*refresh)(void* ctx);
	int (*preview)(void* ctx);
	void (*stop)(void* ctx);
};

int ScAutoArrangeCountNotes(const ScEvent* ev, int n);
const wchar_t* ScAutoStyleName(int style);
/* ダイアログ用: テーマのジャンル見出し（「ジャズ／ブルース」など）。 */
const wchar_t* ScAutoStyleGroupName(int style);
/* テーマのコード進行を「Dm7 - G7 - Cmaj7」のように説明。buf は十分な長さ。 */
void ScAutoStyleProgDesc(int style, int variation, int keySig, wchar_t* buf, int cch);
/* そのテーマが持つバリエーション数（コード進行の数）。 */
int ScAutoStyleVariationCount(int style);
/* 「アレンジA（標準）」のように、スタイルごとの注釈つき名前。 */
void ScAutoArrangeCaption(int style, int pat, wchar_t* buf, int cch);
/* 「D.Arr A（8分ハットの定番）」のように、スタイルごとのドラムアレンジ名。 */
void ScAutoDrumArrangeCaption(int style, int pat, wchar_t* buf, int cch);
/* 曲の運び（ScMelFlow 0..7）の表示名。 */
const wchar_t* ScAutoMelFlowName(int flow);
int ScAutoArrangeApply(ScEvent* ev, int* evCount, int evMax,
	const ScAutoArrangeOpt* opt, ScAutoArrangeResult* out);
/* モーダル。試し聴きは host->preview、決定でヒストリへ積む。 */
int ScAutoArrangeDlgRun(const ScAutoArrangeHost* host);
/* 音符の無いパートのソロは外す。アンドゥ後に空ソロが残らないようにする。 */
void ScAutoArrangeReleaseEmptySolo(ScStaffUi* ui, const ScEvent* ev, int n);
