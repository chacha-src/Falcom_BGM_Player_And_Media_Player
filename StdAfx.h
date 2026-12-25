// stdafx.h : 標準のシステム インクルード ファイルのインクルード ファイル、または
// 参照回数が多く、かつあまり変更されない、プロジェクト専用のインクルード ファイル
// を記述します。

// 本体 ogg.exe は x64（uni_avx2_vs2026 の x64）。IPC は別プロジェクト KpiHost32 を Win32 でビルドする（exe は ogghost32.exe、x86）。
// 関数名命名規則：分かりやすい短い関数とすること。
#pragma once
// KpiHost32（x86）は VstMidiEngine.cpp / Vst3Host.cpp をこのフォルダからそのままコンパイルする。
// 本体 ogg.exe（x64）と実装を共有する。ホストに MFC は無く、プリコンパイルヘッダの都合で
// エンジンソースは #include "stdafx.h" で始まるので、切り替えはここ。
#if defined(KBSASAMI_HOST_BUILD) && !defined(KPIHOST32_BUILD)
#include "kb_sasami/kbsasami_host_stdafx.h"
#include "PluginKinds.h"
#elif defined(KPIHOST32_BUILD)
#include "KpiHost32/kpihost_stdafx.h"
#include "PluginKinds.h"
#else
#pragma warning( disable : 4142 4091 )
#ifndef VC_EXTRALEAN
#define VC_EXTRALEAN            // Windows ヘッダーから使用されていない部分を除外します。
#endif
#define DIRECT3D_VERSION 0x900
#define DIRECTSOUND_VERSION 0x0900
#ifdef VLD_FORCE_ENABLE
//#include "vld.h"
#endif
#include <SDKDDKVer.h>
#define _ATL_CSTRING_EXPLICIT_CONSTRUCTORS      // 一部の CString コンストラクターは明示的です。

// 一般的で無視しても安全な MFC の警告メッセージの一部の非表示を解除します。
#define _AFX_ALL_WARNINGS

#include <afxwin.h>         // MFC のコアおよび標準コンポーネント
#include <afxext.h>         // MFC の拡張部分

//#include <afxdisp.h>        // MFC オートメーション クラス



#ifndef _AFX_NO_OLE_SUPPORT
#include <afxdtctl.h>           // MFC の Internet Explorer 4 コモン コントロール サポート
#endif
#ifndef _AFX_NO_AFXCMN_SUPPORT
#include <afxcmn.h>             // MFC の Windows コモン コントロール サポート
#endif // _AFX_NO_AFXCMN_SUPPORT

#if defined(__INTEL_LLVM_COMPILER)
/* icx は ON_MESSAGE(id, OnFoo) の非修飾メンバを呼べない。ThisClass は BEGIN_MESSAGE_MAP 内。 */
#undef ON_COMMAND
#define ON_COMMAND(id, memberFxn) \
	{ WM_COMMAND, CN_COMMAND, (WORD)id, (WORD)id, AfxSigCmd_v, \
		static_cast<AFX_PMSG> (&ThisClass::memberFxn) },
#undef ON_COMMAND_RANGE
#define ON_COMMAND_RANGE(id, idLast, memberFxn) \
	{ WM_COMMAND, CN_COMMAND, (WORD)id, (WORD)idLast, AfxSigCmd_RANGE, \
		(AFX_PMSG)(static_cast< void (AFX_MSG_CALL CCmdTarget::*)(UINT) >(&ThisClass::memberFxn)) },
#undef ON_COMMAND_EX
#define ON_COMMAND_EX(id, memberFxn) \
	{ WM_COMMAND, CN_COMMAND, (WORD)id, (WORD)id, AfxSigCmd_EX, \
		(AFX_PMSG)(static_cast< BOOL (AFX_MSG_CALL CCmdTarget::*)(UINT) >(&ThisClass::memberFxn)) },
#undef ON_COMMAND_EX_RANGE
#define ON_COMMAND_EX_RANGE(id, idLast, memberFxn) \
	{ WM_COMMAND, CN_COMMAND, (WORD)id, (WORD)idLast, AfxSigCmd_EX, \
		(AFX_PMSG)(static_cast< BOOL (AFX_MSG_CALL CCmdTarget::*)(UINT) >(&ThisClass::memberFxn)) },
#undef ON_UPDATE_COMMAND_UI
#define ON_UPDATE_COMMAND_UI(id, memberFxn) \
	{ WM_COMMAND, CN_UPDATE_COMMAND_UI, (WORD)id, (WORD)id, AfxSigCmdUI, \
		(AFX_PMSG)(static_cast< void (AFX_MSG_CALL CCmdTarget::*)(CCmdUI*) >(&ThisClass::memberFxn)) },
#undef ON_UPDATE_COMMAND_UI_RANGE
#define ON_UPDATE_COMMAND_UI_RANGE(id, idLast, memberFxn) \
	{ WM_COMMAND, CN_UPDATE_COMMAND_UI, (WORD)id, (WORD)idLast, AfxSigCmdUI, \
		(AFX_PMSG)(static_cast< void (AFX_MSG_CALL CCmdTarget::*)(CCmdUI*) >(&ThisClass::memberFxn)) },
#undef ON_NOTIFY
#define ON_NOTIFY(wNotifyCode, id, memberFxn) \
	{ WM_NOTIFY, (WORD)(int)wNotifyCode, (WORD)id, (WORD)id, AfxSigNotify_v, \
		(AFX_PMSG)(static_cast< void (AFX_MSG_CALL CCmdTarget::*)(NMHDR*, LRESULT*) >(&ThisClass::memberFxn)) },
#undef ON_NOTIFY_RANGE
#define ON_NOTIFY_RANGE(wNotifyCode, id, idLast, memberFxn) \
	{ WM_NOTIFY, (WORD)(int)wNotifyCode, (WORD)id, (WORD)idLast, AfxSigNotify_RANGE, \
		(AFX_PMSG)(static_cast< void (AFX_MSG_CALL CCmdTarget::*)(UINT, NMHDR*, LRESULT*) >(&ThisClass::memberFxn)) },
#undef ON_NOTIFY_EX
#define ON_NOTIFY_EX(wNotifyCode, id, memberFxn) \
	{ WM_NOTIFY, (WORD)(int)wNotifyCode, (WORD)id, (WORD)id, AfxSigNotify_EX, \
		(AFX_PMSG)(static_cast< BOOL (AFX_MSG_CALL CCmdTarget::*)(UINT, NMHDR*, LRESULT*) >(&ThisClass::memberFxn)) },
#undef ON_NOTIFY_EX_RANGE
#define ON_NOTIFY_EX_RANGE(wNotifyCode, id, idLast, memberFxn) \
	{ WM_NOTIFY, (WORD)(int)wNotifyCode, (WORD)id, (WORD)idLast, AfxSigNotify_EX, \
		(AFX_PMSG)(static_cast< BOOL (AFX_MSG_CALL CCmdTarget::*)(UINT, NMHDR*, LRESULT*) >(&ThisClass::memberFxn)) },
#undef ON_CONTROL
#define ON_CONTROL(wNotifyCode, id, memberFxn) \
	{ WM_COMMAND, (WORD)wNotifyCode, (WORD)id, (WORD)id, AfxSigCmd_v, \
		(static_cast< AFX_PMSG > (&ThisClass::memberFxn)) },
#undef ON_CONTROL_RANGE
#define ON_CONTROL_RANGE(wNotifyCode, id, idLast, memberFxn) \
	{ WM_COMMAND, (WORD)wNotifyCode, (WORD)id, (WORD)idLast, AfxSigCmd_RANGE, \
		(AFX_PMSG)(static_cast< void (AFX_MSG_CALL CCmdTarget::*)(UINT) >(&ThisClass::memberFxn)) },
#undef ON_CONTROL_REFLECT
#define ON_CONTROL_REFLECT(wNotifyCode, memberFxn) \
	{ WM_COMMAND+WM_REFLECT_BASE, (WORD)wNotifyCode, 0, 0, AfxSigCmd_v, \
		(static_cast<AFX_PMSG> (&ThisClass::memberFxn)) },
#undef ON_CONTROL_REFLECT_EX
#define ON_CONTROL_REFLECT_EX(wNotifyCode, memberFxn) \
	{ WM_COMMAND+WM_REFLECT_BASE, (WORD)wNotifyCode, 0, 0, AfxSigCmd_b, \
		(AFX_PMSG)(static_cast<BOOL (AFX_MSG_CALL CCmdTarget::*)(void)>(&ThisClass::memberFxn)) },
#undef ON_NOTIFY_REFLECT
#define ON_NOTIFY_REFLECT(wNotifyCode, memberFxn) \
	{ WM_NOTIFY+WM_REFLECT_BASE, (WORD)(int)wNotifyCode, 0, 0, AfxSigNotify_v, \
		(AFX_PMSG)(static_cast<void (AFX_MSG_CALL CCmdTarget::*)(NMHDR*, LRESULT*) >(&ThisClass::memberFxn)) },
#undef ON_NOTIFY_REFLECT_EX
#define ON_NOTIFY_REFLECT_EX(wNotifyCode, memberFxn) \
	{ WM_NOTIFY+WM_REFLECT_BASE, (WORD)(int)wNotifyCode, 0, 0, AfxSigNotify_b, \
		(AFX_PMSG)(static_cast<BOOL (AFX_MSG_CALL CCmdTarget::*)(NMHDR*, LRESULT*) >(&ThisClass::memberFxn)) },
#undef ON_UPDATE_COMMAND_UI_REFLECT
#define ON_UPDATE_COMMAND_UI_REFLECT(memberFxn) \
	{ WM_COMMAND+WM_REFLECT_BASE, (WORD)CN_UPDATE_COMMAND_UI, 0, 0, AfxSigCmdUI, \
		(AFX_PMSG)(static_cast<void (AFX_MSG_CALL CCmdTarget::*)(CCmdUI*)>(&ThisClass::memberFxn)) },
#undef ON_MESSAGE
#define ON_MESSAGE(message, memberFxn) \
	{ message, 0, 0, 0, AfxSig_lwl, \
		(AFX_PMSG)(AFX_PMSGW)(static_cast< LRESULT (AFX_MSG_CALL CWnd::*)(WPARAM, LPARAM) >(&ThisClass::memberFxn)) },
#undef ON_REGISTERED_MESSAGE
#define ON_REGISTERED_MESSAGE(nMessageVariable, memberFxn) \
	{ 0xC000, 0, 0, 0, (UINT_PTR)(UINT*)(&nMessageVariable), \
		(AFX_PMSG)(AFX_PMSGW)(static_cast< LRESULT (AFX_MSG_CALL CWnd::*)(WPARAM, LPARAM) >(&ThisClass::memberFxn)) },
#undef ON_THREAD_MESSAGE
#define ON_THREAD_MESSAGE(message, memberFxn) \
	{ message, 0, 0, 0, AfxSig_vwl, \
		(AFX_PMSG)(AFX_PMSGT)(static_cast< void (AFX_MSG_CALL CWinThread::*)(WPARAM, LPARAM) >(&ThisClass::memberFxn)) },
#endif

#include <atlimage.h> // CImage / GDI+（oggDlg を PCH から外したためここで確保）
#ifdef _OPENMP
#include <omp.h>
#endif

#pragma warning(disable : 4995)

#define _AFX_DISABLE_DEPRECATED
#ifndef _SECURE_ATL
#define _SECURE_ATL 1
#endif
typedef double REFTIME;
#include "yaneCriticalSection.h"
/*
typedef PUINT DWORD_PTR
#include	<d3d8.h>
#include	<d3dx8.h>
#include <dxerr8.h>
#include <dmusici.h>    // DirectAudioを使用可能にする
*/

#include "kmp_pi.h"
#include "dshow.h"

#include <mmdeviceapi.h>
#include <endpointvolume.h>

struct playlistdata0{
	TCHAR name[1024];
	TCHAR art[1024];
	TCHAR alb[1024];
	TCHAR fol[1024];
	int sub;
	TCHAR game[256];
	int loop1;
	int loop2;
	int ret2;
	int icon;
	int time;
};

// 必ず末尾に追加すること
struct save{
	TCHAR ysf[1024];
	TCHAR ys6[1024];
	TCHAR ed6fc[1024];
	TCHAR ed6sc[1024];
	int douga;
	int supe;
	int supe2;

	int random;
	int kaisuu;
	int gameflg[4];

	int xx,yy;
	int gx,gy;

	TCHAR yso[1024];
	int gameflg2;

	TCHAR ed6tc[1024];
	int gameflg3;

	TCHAR zweiii[1024];
	int gameflg4;

	int dsvol;
	int render;

	TCHAR ysc[1024];
	int gameflg5;
	int gameflg6;

	TCHAR xa[1024];
	int gameflg7;

	TCHAR ys12[1024];
	int gameflg8;
	int gameflg9;

	TCHAR sor[1024];
	int gameflg10;
	TCHAR ys122[1024];

	TCHAR zwei[1024];
	int gameflg11;

	TCHAR gurumin[1024];
	int gameflg12;

	TCHAR dino[1024];
	int gameflg13;

	RECT p;

	TCHAR br4[1024];
	int gameflg14;

	TCHAR ed3[1024];
	int gameflg15;

	TCHAR ed4[1024];
	int gameflg16;

	TCHAR ed5[1024];
	int gameflg17;

	TCHAR tuki[1024];
	TCHAR nishi[1024];
	TCHAR arc[1024];
	TCHAR san1[1024];
	TCHAR san2[1024];

	int fs;
	int evr;
	int con;
	int aero;
	int pl;
	int ffd;
	int vob;
	int haali;
	int spc;
	int mp3;
	int kpivol;

	TCHAR font1[1024];
	TCHAR font2[1024];

	int mp3orig;

	int audiost;

	int savecheck;
	int savecheck_mp3;
	int savecheck_dshow;

	int bit24;

	int m4a;

	int kakuVol;
	int kakuVal;

	int saveloop;
	int saverenzoku;

	int bit32;

	int ms;
	int ms2;

	GUID soundguid;
	int soundcur;

	TCHAR zero[1024];

	DWORD samples;

	double wup;

	int aerocheck;

	int playlistnum;
	TCHAR playlistname[1000][256*2];

	int speanamode;
	int speananum;

	int lrc_net;

	int eq[20];
	int eqsoundenv;
	int eqsoundeq;

	int eqx;
	int eqy;

	int eqsoundeffect;

	int eqwindow;
	int lang;
	int langselect;

	int upscale_enable;   // 1=設定優先のアップスケール有効（デフォルトON想定）
	int speaker_layout;   // 0=2ch 1=2.1ch 2=4ch 3=5.1ch 4=7.1ch 5=マッピングなし（ソースchのままレート/ビットのみ）

	__int64 lastUpdateCheck;  // update check: 0=not checked, else=last check time

	int pianorollwindow; // 1 = show, 0 = hide
	int pianorollx;
	int pianorolly;
	int pianorollw;
	int pianorollh;



	int saveversion; // 0=旧(ms2=スライダー1..60) 1=新(ms2=16..960ms) 2=MP修復済 3=書き出し秒がfloat

	int eq_reverb; // 0-100 リバーブ 101-200 パンリバーブ
	int eq_chorus; // 0-100 コーラス 101-200 コーラスディストーション
	int eq_delay; // 0-100 ディレイ 101-200 マルチディレイ

	// --- メディアプレイヤーモード関連(末尾追記。旧.datは部分読込のため0初期化される) ---
	int playerMode;    // 現在の画面モード 0=ファルコム特化型 1=メディアプレイヤー
	int startupAsk;    // 起動時にモード選択ダイアログを出すか 1=出す 0=出さない
	int mpHasPos;      // メディアプレイヤー画面の保存座標が有効か 0=未設定 1=設定済み
	int mpx;           // メディアプレイヤー画面の左座標
	int mpy;           // メディアプレイヤー画面の上座標
	int mpw;           // メディアプレイヤー画面の幅
	int mph;           // メディアプレイヤー画面の高さ

	int q4;

	int mpcol[5];      // MPリスト列幅の意味スロット: [0]名前 [1]ゲーム [2]時間 [3]アーティスト [4]未使用(★/最終列は永続化しない)

	// WAV出力オプション(末尾追記)。秒欄は同一オフセット: saveversion<3 は int、>=3 は float
	int wav_export_fade;           // 1=フェードアウト有効
	union { int wav_export_fade_sec_i; float wav_export_fade_sec; }; // フェード秒数(既定15)
	int wav_export_trim_lead;      // 1=先頭無音を指定秒に揃える（長い→カット／短い→パッド）
	union { int wav_export_trim_keep_sec_i; float wav_export_trim_keep_sec; }; // 先頭無音の目標秒数(既定1)

	// 最近再生履歴(ジャンプリスト)。analyzer 等の新規フィールドはさらに末尾へ追記すること
	int mpHistCnt;
	TCHAR mpHistName[8][200];
	TCHAR mpHistPath[8][1024];

	// --- 以降は必ず末尾追記(途中挿入は旧.datをずらして破壊する) ---
	int analyzerwindow; // 1 = show, 0 = hide
	int analyzerx;
	int analyzery;
	int analyzerw;
	int analyzerh;
	int analyzerspeclayout; // 0=重ね 1=上下 2=左右 3=2x2 4=2x4
	// 周波数表示モード(CAnalyzerDlg::SpecStyle と同じ)
	// 0=Ozone(塗+線) 1=線のみ 2=バー 3=Cubase Frequency 4=Voxengo SPAN
	// 5=Ableton Spectrum 6=FabFilter Pro-Q
	int analyzerspecstyle;
	int analyzerpeakhold;   // 1=ピークホールド ON
	int analyzereqoverlay;  // 1=EQ帯域/ゲイン曲線オーバーレイ
	int analyzerwavespeed;  // 波形スクロール速度(%) 25..200 (100=等倍)
	int pianorollscrollspeed; // 簡易ピアノロール表示速度(%) 25..200 (100=等倍)
	// --- 簡易ピアノロール右クリック設定(末尾追記) ---
	int pianorollexprlegend; // 1=記号凡例表示
	int pianorollexprmarks;  // 1=表現記号表示
	int pianorolllevelmeter; // 1=レベルメーター表示
	int pianorolltopmost;    // 1=常に手前
	int pianorollreattack;   // 1=再アタック検出
	int pianorollimpulse;    // 1=打撃音ゴースト抑制
	int pianorollharmghost;  // 1=倍音ゴースト抑制
	int pianorollharmprof;   // 1=音色プロファイル判定
	// --- アナライザー右クリック設定(末尾追記) ---
	int analyzerlevelmeter;  // 1=レベルメーター表示
	int analyzertopmost;     // 1=常に手前

	// --- メディアプレイヤー プロンプト(演奏アレンジ) ---
	TCHAR mpPromptText[2001];       // プロンプト本文(MAX2000文字+終端)
	int mpPromptBackupValid;        // 1=バックアップ有効(実行時に保存)
	int mpPromptBackupPitch;        // スライダー位置 0..400 (200=100%)
	int mpPromptBackupTempo;
	int mpPromptBackupDsvol;        // m_dsval と同じ -498..1
	int mpPromptBackupEq[20];
	int mpPromptBackupEqReverb;
	int mpPromptBackupEqChorus;
	int mpPromptBackupEqDelay;
	// --- プロンプト窓 位置・サイズ(末尾追記) ---
	int mpPromptHasPos;   // 1=保存座標あり
	int mpPromptX;
	int mpPromptY;
	int mpPromptW;
	int mpPromptH;

	// --- プロンプト履歴(末尾追記) 最大20件 ---
	int mpPromptHistCnt;              // 0..20
	TCHAR mpPromptHistText[20][2001]; // 新しい順 [0]=最新

	// --- ピアノロール検出パラメータ調整(100=組込み既定値, 25..400) ---
	int prTuneSilencePct;       // SILENCE_ABS
	int prTuneBandSilBassPct;   // BAND_SILENCE_BASS
	int prTuneBandSilMidPct;    // BAND_SILENCE_MID
	int prTuneBandSilTrePct;    // BAND_SILENCE_TRE
	int prTuneHoldBassPct;      // HOLD_ENV_BASS
	int prTuneHoldMidPct;       // HOLD_ENV_MID
	int prTuneHoldTrePct;       // HOLD_ENV_TRE
	int prTuneRetrigPct;        // RETRIGGER_RATIO
	int prTunePickBassPct;      // 低音帯ピック相対閾値
	int prTunePickLowMidPct;    // 低中域
	int prTunePickMelodyPct;    // メロディ帯 C4-C6
	int prTunePickTrePct;       // 高音域
	int prTuneHarmGhostPct;     // 倍音ゴースト margin
	int prTuneHarmRejectPct;    // 倍音棄却比率(0.78)
	int prTuneHarmProfPct;      // 音色プロファイル最低確信度
	int prTuneAbsFloorPct;      // 絶対ノイズフロア基準
	int prTuneOnsetDeltaPct;    // オンセット delta
	int prTunewindow;           // 1=検出パラメータ調整画面表示
	int prTunex;                // 左上X (-1=未設定)
	int prTuney;                // 左上Y (-1=未設定)

	// --- サブウィンドウ: メインウィンドウ位置ロック(1=追随) ---
	int eqMainLock;
	int pianorollMainLock;
	int analyzerMainLock;
	int playlistMainLock;
	int renderMainLock;
	int folderMainLock;
	int mpPromptMainLock;
	int prTuneMainLock;

	// --- KPIプラグイン チェック状態(末尾追記。旧 kpilist.dat から移行) ---
	// kpi一覧でチェックを外したプラグインは再生に使用しない。
	// kpiChkName は 64 TCHAR 制限のためフルパスは入れない。
	// 新形式: "#"+FNV1a64(小文字フルパス)+"_"+Arch (同名でもパス/Archが違えば別エントリ)
	// 旧形式: ベース名のみ。復元時は同名が1件だけのときだけ使う。
	int   kpiChkCnt;            // 保存済みエントリ数(0=未保存→旧 kpilist.dat から移行)
	TCHAR kpiChkName[200][64];  // 新=#指紋_Arch / 旧=ベース名
	int   kpiChkState[200];     // 1=使用する 0=使用しない

	// --- KPI一覧ウィンドウのサイズ・位置(末尾追記) ---
	// kpiWndW==0 のときは未保存とみなし、既定位置で表示する。
	int   kpiWndX;              // 左上 X(スクリーン座標)
	int   kpiWndY;              // 左上 Y(スクリーン座標)
	int   kpiWndW;              // 幅(0=未保存)
	int   kpiWndH;              // 高さ

	// --- 曲ごとのオーディオ/DSP パラメータ保存 有効フラグ(末尾追記) ---
	// 1=oggYSEDbgmu_AudioData.dat に曲ごとのパラメータを保存・復元する。0=無効。
	int   saveSongParams;

	// --- AudioData.dat キー形式の移行状態(末尾追記) ---
	// 0=未移行(path のみキーの旧形式の可能性あり)
	// 1=mode+ret2 付きキーへコンバート済み(または新規)
	int   audioDataVersion;

	// --- プロンプトバックアップ: 環境/かかり具合(末尾追記) ---
	int mpPromptBackupEqEnv;     // eqsoundenv 0..100
	int mpPromptBackupEqEffect;  // eqsoundeffect 内部0..100 (UIは0..200)

	// --- EQコード表示更新間隔(ms)。レンダリング画面で設定。16..500、既定25 ---
	int eqCodeMs;

	// --- 再生詳細 / ProAudio モジュール設定(末尾追記。旧.datは0初期化→起動時に妥当値へ正規化) ---
	int pro_gapless;       // 1=ギャップレス経路を使う
	int pro_xfade_ms;      // 撤去済み（常に0。互換のためフィールドのみ残す）
	int pro_rg_mode;       // 0=Off 1=Track 2=Album
	int pro_rg_target;     // 目標ラウドネス(負値 dB、既定-18)
	int pro_ms_width;      // Mid/Side 幅 0..200 (100=中立)
	int pro_ms_mono;       // 1=モノ互換チェック(Side=0)
	int pro_export_limit;  // 1=WAV書き出しでリミッター
	int pro_export_ceiling;// 天井% 50..100 (既定99)
	int pro_export_tp;     // 1=True Peak 判定
	int pro_corr_meter;    // 1=アナライザー／MPバナーの相関メーター

	// --- mp3/FLAC 書き出し(末尾追記) ---
	int tc_format;         // 0=mp3 1=FLAC
	int tc_mp3_kbps;       // 128..320
	int tc_flac_level;     // 0..8

	// --- メディアプレイヤー画面 UI(末尾追記。旧.datは0初期化) ---
	int mpLrcExpand;       // 1=歌詞パネル拡大
	int mpFindFilter;      // 1=検索語でリストを絞り込み(0=ジャンプのみ)
	int mpToolsOpen;       // 1=並べ替え/フォルダ追加の折りたたみ帯を開く
	int mpSortKey;         // 0=なし 1=名前 2=アーティスト 3=アルバム 4=時間
	int mpSortAsc;         // 1=昇順 0=降順
	int mpLibOpen;         // 1=ライブラリ(フォルダツリー+アルバム)ドロワーを開く
	int mpHistOpen;        // 1=再生履歴ドロワーを開く
	int mpSpeanaStyle;     // 0=バー 1=ミラー 2=波形(バナー右クリック切替)

	// --- アナライザー Pro 拡張(末尾追記。旧.datは0初期化→起動時に妥当値へ正規化) ---
	int analyzerwavemode;     // 0=スクロール 1=トリガー 2=エンベロープ 3=M/S 4=ラウドネス 5=残光
	int analyzerlowermode;    // 0=スペクトラム 1=WF 2=位相 3=ゴニオ 4=RTA 5=帯域相関 6=帯域位相
	int analyzerspecdiff;     // 1=スペクトラム差分表示
	int analyzerfreqzoom;     // 0=全帯域 1=低域 2=中域 3=高域
	int analyzermarkers[4];   // 固定周波数マーカー(Hz)。0=未使用

	// --- 書き出し時のタグ/ジャケット引き継ぎ(末尾追記。旧.datは1へ正規化) ---
	int wav_export_copy_tags; // 1=タグとジャケットを出力ファイルへコピー

	// --- プロンプト解析モード(末尾追記。0..19 = MpPromptAnalyzeMode) ---
	int mpPromptAnalyzeMode;

	// --- 簡易ピアノロール 表示拡張(末尾追記。旧.datは0初期化→起動時に既定へ正規化) ---
	int pianorollviewmode;   // 0=通常(2D) 1=簡易3D
	int pianorollkeyrange;   // 表示する鍵数 88 または 108(表示のみ。解析は常に108鍵)
	int pianorollnotename;   // 1=白鍵にノート名(C/D/E…)を表示
	int pianoroll3dyaw;      // 簡易3D 水平回転角(度×10, -1800..1800)
	int pianoroll3dpitch;    // 簡易3D 仰角(度×10, -850..850)

	// --- 動画画面(末尾追記。旧.datは0初期化=従来動作) ---
	int dougatopmost;        // 1=動画ウィンドウを常に手前に表示
	int dougaaspect;         // 1=アスペクト比を維持(レターボックス表示)

	// --- 簡易ピアノロール 3Dズーム(末尾追記) ---
	int pianoroll3dzoom;     // 簡易3D ズーム(×100, 35..400, 100=等倍)

	// --- プロンプト本文(拡張)。旧 mpPromptText[2001] は互換のため残し、長い本文はこちら ---
	TCHAR mpPromptTextLong[14001]; // MAX14000+終端。旧.datは0→Load時に短文側へフォールバック

	// --- プロンプトバックアップ: EQプリセット番号(末尾追記) ---
	int mpPromptBackupEqSoundEq; // eqsoundeq

	// --- KPI(mode==-3) 書き出し秒数(末尾追記。旧.datは0→起動時240=4分へ)。saveversion<3 は int ---
	union { int wav_export_kpi_sec_i; float wav_export_kpi_sec; };

	// --- 書き出しサンプリングレート(0=ソースのまま, 44100/48000/96000/192000) ---
	int wav_export_sample_rate;

	// --- プロンプト / コマンドロール 開閉・座標(末尾追記) ---
	int mpPromptwindow;     // 1=プロンプト表示
	int mpCmdRollwindow;    // 1=コマンドロール表示
	int mpCmdRollHasPos;    // 1=保存座標あり
	int mpCmdRollX;
	int mpCmdRollY;
	int mpCmdRollW;
	int mpCmdRollH;
	int mpCmdRollMainLock;  // 1=メインに追随
	int mpCmdRollPxPerSec10; // 拡大率: m_pxPerSec*10 (既定120=12px/s)
	int wav_export_apply_prompt; // 1=書き出し時にプロンプト実行を適用
	// --- 複数書き出しクロスフェード(末尾追記。旧.datは0/5へ) ---
	int wav_export_xfade;     // 1=複数選択時に1ファイルへクロスフェード結合
	union { int wav_export_xfade_sec_i; float wav_export_xfade_sec; }; // クロスフェード秒(既定5)。saveversion<3 は int
	// --- 同時ミックス書き出し(末尾追記) ---
	int wav_export_mix;       // 1=同時ミックス＋クロスフェード補充
	int wav_export_mix_n;     // 同時曲数(2..)

	// --- WAV保存時マイクミックス(末尾追記。旧.datは0初期化) ---
	int mic_mix;              // 1=WAVへ保存ON時にマイクをミックス
	int mic_mix_level;        // 0..200 (100=等倍)
	TCHAR mic_device[256];    // WASAPI キャプチャ端末 ID(空=既定)
	int mic_device_cur;       // CRender マイクコンボ選択(0=既定)

	// --- デバイス録音 / 画面キャプチャ(末尾追記。旧.datは0初期化) ---
	TCHAR loop_device[256];   // ループバック録音の再生端末 ID(空=既定)
	int loop_device_cur;      // 録音UIコンボ選択
	TCHAR cap_save_dir[1024]; // 画面キャプチャ保存先(空=曲と同じフォルダ等)
	int record_format;        // 0=WAV 1=mp3 2=FLAC
	int record_mp3_kbps;      // 128..320
	int record_mix_mic;       // 1=録音時にマイクもミックス
	TCHAR record_last_path[1024]; // 直近の出力パス
	int record_flac_level;    // 0..8
	int cap_with_audio;       // 1=画面キャプチャにシステム音
	int cap_with_mic;         // 1=画面キャプチャにマイク
	int cap_fps;              // 10..120 (録画＆プレビュー間隔)
	TCHAR cap_last_path[1024];

	// --- K-Lite Codec Pack 未導入の誘導(末尾追記。旧.datは0) ---
	// 0=未回答(未導入なら起動時に聞く) 1=いいえ済み(今後出さない)
	int kliteAskSkip;
	// 画面キャプチャモード(末尾追記)
	int cap_mode;          // 0=プライマリ 1=全モニタ 2=ウィンドウ合成 3=特定モニタ
	int cap_canvas_preset; // 0=自動 1=1280x720 2=1920x1080 3=1600x900 4=3840x2160
	int cap_canvas_w;      // 予備(将来カスタム)
	int cap_canvas_h;
	int cap_include_mp;    // 1=MP画面(慣らし中の曲)をキャプチャに載せる
	// 画面キャプチャ: 特定モニタ (末尾追記)
	int cap_monitor_idx;   // EnumDisplayMonitors 0始まり。mode=3(特定モニタ)で使用
	int cap_effect;        // SC_FX_* 画面キャプチャエフェクト（先頭スロット同期）
	// 画面キャプチャ: エフェクトチェーン (末尾追記)
	int cap_fx_n;          // 0..8
	int cap_fx0;
	int cap_fx1;
	int cap_fx2;
	int cap_fx3;
	int cap_fx4;
	int cap_fx5;
	int cap_fx6;
	int cap_fx7;

	// --- メディアプレイヤー シーク: ループつまみロック(末尾追記。旧.datは0=ロック) ---
	// 0=ロック(loop1/2つまみ固定) 1=解除(loop1/2つまみ可動)。A-Bつまみは常に可動。
	int mpSeekLoopUnlock;

	// --- シーク波形オーバービュー(末尾追記。旧.datは1へ正規化=表示) ---
	int mpSeekWave; // 1=波形表示 0=非表示

	// --- 練習用フレーズ幅(秒)。±N で A-B を張る(末尾追記。旧.datは4) ---
	int mpPhraseSec;

	// --- スリープタイマー(分)。0=Off。末尾追記 ---
	int mpSleepMin;

	// --- 再生履歴の時刻(当日0時からの分。不明は-1)。末尾追記 ---
	int mpHistTod[8];

	// --- シーク: 拍グリッド / 書き出しクロスフェード帯プレビュー(末尾追記) ---
	int mpBeatGrid;       // 1=表示
	int mpXfadePreview;   // 1=書き出しxfade帯をシークに表示

	// --- 附属機能(末尾追記。旧.datは offsetof で初期化) ---
	int mpLoopbackScore;     // 1=PC音(ループバック)をピアノロールへ(再生フィード抑制)
	int mpChordPanel;        // 1=ピアノロールにコード進行パネル
	int deskLrcOn;           // 1=歌詞ウィンドウ表示
	int deskLrcX, deskLrcY, deskLrcW, deskLrcH;
	int deskLrcAlpha;        // 40..255
	int mpVocalCenter;       // ボーカル: 100=中立, 0=キャンセル寄り, 200=強調(Midゲイン%)
	int mpMirrorOut;         // 1=二次デバイスへミラー出力
	int mpMirrorVol;         // 0..100 二次音量
	TCHAR mpMirrorDevice[256];
	int mpRemoteOn;          // 1=LAN/Wi-Fi 操作HTTP（同時最大3）
	int mpRemotePort;        // 例 8765
	int mpAlarmHour;         // -1=Off, 0..23
	int mpAlarmMin;          // 0..59
	int mpSsVizOn;           // 1=起動時にSS風ビジュアライザを開かない(実行時フラグは別)
	int mpDetectedBpm;       // 直近BPM推定(0=未)＝自動反映した主候補
	int mpDjPadwindow;       // 1=DJパッド表示
	int mpNormTargetLufs;    // バッチ正規化目標(負: 例 -14)
	int mpKeyEqSuggest;      // 1=キー検出からEQプリセット自動提案を許可
	int mpJacketRemOverlay;  // 1=ミニジャケに残時間リング+タイム表示
	int mpBpmCand[3];        // 計測時の候補(主+4:3/3:2等)。0=空き

	// --- 画面キャプチャ FX 強度 S1..S8（スロットごと。0..8、既定4。末尾追記）---
	BYTE cap_fx_str[8][8];

	// --- 画面キャプチャ 配線プリセット16（名前自由。末尾追記）---
	TCHAR cap_fx_pre_name[16][48];
	int cap_fx_pre_n[16];
	int cap_fx_pre_fx[16][8];
	BYTE cap_fx_pre_str[16][8][8];
	int cap_fx_pre_sel; // 0..15

	// --- コンテキストメニュー(CCustomPopupMenu)用フォント。末尾追記 ---
	TCHAR popupMenuFace[32]; // LOGFONT face（空=DEFAULT_GUI）
	int popupMenuPoint;      // 8..24（既定 9）
	int popupMenuBold;       // 0/1
	int popupMenuItalic;     // 0/1

	// --- 歌詞ウィンドウフォント。末尾追記（旧.datは offsetof で初期化）---
	int deskLrcFontAuto; // 1=ウィンドウ高さで表示行数フィット
	int deskLrcFontPt;   // CreatePointFont 用ポイント10倍（80..480）。手動時に使用／自動時は実効値を同期
	int deskLrcLines;    // 自動フィット時の目標表示行数（3..20、既定10）

	// --- 歌詞ウィンドウ位置・サイズ。末尾追記（旧 mid の deskLrcX..H から移行）---
	int deskLrcWinX, deskLrcWinY, deskLrcWinW, deskLrcWinH;

	// --- DJパッド スクラッチ。末尾追記（旧.datは offsetof で初期化）---
	int mpDjScratchEffect; // 効果 0..200（100=標準ゲイン）
	int mpDjScratchSpeed;  // 速度 0..200（100=標準感度）
	// --- DJパッド 本格デッキ。末尾追記 ---
	int mpDjEqLow;       // 3バンドEQ Low 0..200（100=中立）
	int mpDjEqMid;       // Mid
	int mpDjEqHigh;      // High
	int mpDjFilter;      // DJフィルタ 0..200（100=OFF、<100=LPF、>100=HPF）
	int mpDjEqKill;      // bit0=Low kill / bit1=Mid / bit2=High
	int mpDjPadMainLock; // 1=メインに追随
	int mpDjPadTopMost;  // 1=最前面

	// --- 自動アップデート失敗検知(末尾追記。旧.datは0) ---
	// 更新試行直前の exe 更新日時(UTC time_t)。0=未試行。
	// 次回起動で exe の更新日時がこれと同一なら上書き失敗とみなし、
	// 「ダウンロード」フォルダへ手動展開フォールバックする。
	__int64 updateAttemptExeTime;

	// --- 一時プレイリスト(末尾追記。旧.datは0) ---
	// 1=一時モードON(曲は非保存・アプリ終了で破棄)。ON/OFFのみ永続。
	int mpTempOpen;

	// --- MP底バー: ツール由来ショートカットボタン(末尾追記。旧.datは0→起動時既定) ---
	// mpBotToolsInited=1 なら mpBotToolsFlags 有効。ビットは MpBotToolBit。
	// 旧Race(512)はおまけ(256)へ統合。VST/MIDI/CD は mpBotToolsRev>=1 以降、常時強制しない。
	int mpBotToolsInited;
	int mpBotToolsFlags;

	// --- コンテキストメニュー描画方法(末尾追記。旧.datは0=クラシック) ---
	// 0=クラシック 1=上下伸び 2=カーテン 3=ワイプ 4=リップル 5=ビッグバン/ブラックホール
	int popupMenuAnim;

	// --- ローカルリモート AAC 聴く配信(末尾追記。旧.datは1=ON) ---
	int mpRemoteAac; // 1=GET /stream で ADTS AAC を配れる

	// --- キー / Camelot / グリッド位相 / 機能パック(末尾追記) ---
	int mpKeyRoot;            // -1=未, 0..11
	int mpKeyMinor;           // 0=maj 1=min
	int mpCamelot;            // 0=未, 1..24
	int mpBeatGridOffsetMs;   // 拍グリッド位相
	int confirmDanger;        // 1=危険操作で確認
	int mpFocusMode;          // 1=フォーカスモード
	int mpAacProfile;         // 0=標準128 1=高音質192 2=低遅延96
	int mpMirrorGain;         // 0..200 Mirror音量(100=等倍)
	int mpRemoteGain;         // 0..200 Remote AAC 音量相当(エンコード前ゲイン)
	int mpNowPlayingFile;     // 1=nowplaying.txt を書く
	int mpBotToolsUse[8];     // 下部ツール使用回数
	TCHAR mpMicMru[3][256];   // マイク端末 MRU
	TCHAR mpLoopMru[3][256];  // ループ端末 MRU
	int mpLayoutPreset;       // 0..2 選択中プリセット
	int mpLayoutX[3], mpLayoutY[3], mpLayoutW[3], mpLayoutH[3];
	int mpLayoutFlags[3];     // bot tools flags etc.
	int mpSetChapterFilter;   // 0=all 1=warmup 2=peak 3=cooldown
	int mpMidiLearn;          // 1=学習モード
	int mpMidiMapCc[4];       // CC for pitch/tempo/eqLow/eqHigh (-1=未)
	int mpMirrorCueMode;      // 0=本出力 1=CUEプレビュー
	int mpTransPreset;        // トランジション・プリセット index
	int mpPhraseSnapBeat;     // 1=フレーズ幅を拍スナップ

	// --- 画面キャプチャ: マウスカーソル(末尾追記。旧.datは0=載せない) ---
	int cap_show_cursor;      // 1=マウスカーソルを録画/プレビューに載せる

	// --- MPあいまい検索: 正規表現モード(末尾追記。旧.datは0=部分一致) ---
	int mpFindRegex;          // 1=正規表現検索

	// --- 画面キャプチャ Live配信(末尾追記。旧.datは録画のみ) ---
	int cap_live_mode;        // 1=ライブ配信(MP4なし) 0=従来MP4録画
	int cap_live_service;     // 0=YouTube 1=ニコニコ 2=カスタム
	int cap_live_privacy;     // 0=public 1=unlisted 2=private (YouTube API)
	TCHAR cap_live_title[256];
	TCHAR cap_live_desc[512];
	TCHAR cap_live_url[512];  // rtmp(s)://...
	TCHAR cap_live_key[256];
	TCHAR yt_client_id[128];
	TCHAR yt_client_secret[128];
	TCHAR yt_access_token[512];
	TCHAR yt_refresh_token[512];
	int yt_token_exp;         // access 失効時刻 (time_t 相当・秒)
	TCHAR yt_broadcast_id[64];
	TCHAR yt_stream_id[64];

	// --- GDI Soft3D Phase1（末尾追記。旧.datは offsetof で初期化）---
	// アナライザー上下ペイン独立: 0=通常2D 1=簡易3D
	int analyzerviewmodeTop;
	int analyzerviewmodeBot;
	int analyzer3dyawTop;    // 度×10
	int analyzer3dpitchTop;
	int analyzer3dzoomTop;   // ×100
	int analyzer3dyawBot;
	int analyzer3dpitchBot;
	int analyzer3dzoomBot;
	// コマンドロール
	int mpCmdRollviewmode;
	int mpCmdRoll3dyaw;
	int mpCmdRoll3dpitch;
	int mpCmdRoll3dzoom;
	// MP バナー／ジャケット／曲情報（同一カメラ）
	int mpBannerviewmode;
	int mpBanner3dyaw;
	int mpBanner3dpitch;
	int mpBanner3dzoom;

	// --- コンテキストメニュー Soft 立体アクセント(末尾追記。旧.datは1=強め) ---
	int popupMenuSoftBoost; // 0=標準 1=立体強め

	// --- KPI プラグイン自動取得(末尾追記。0=起動時に未検出なら尋ねる 1=いいえ済みで尋ねない) ---
	int kpi_plugin_dl_skip;

	// --- 異端5機能（末尾追記。旧.datは offsetof で初期化）---
	TCHAR sm_mic_device[256];   // 騒音計マイク
	int sm_response;            // 0=速 1=標準 2=遅
	TCHAR dig_cap_device[256];  // 起こし台キャプチャ
	TCHAR dig_mon_device[256];  // 起こし台モニタ出力
	int dig_monitor;            // 1=モニタON
	int dig_format;             // 0=WAV 1=mp3 2=FLAC
	int dig_mp3_kbps;
	int dig_flac_level;
	int dig_hpf_hz;             // 0=OFF, 40..400
	int dig_gain;               // 0..200 (100=等倍)
	int dig_gate;               // 0..100 (0=OFF, 相対ゲート閾値)
	TCHAR dig_last_path[1024];
	TCHAR vc_mic_device[256];
	TCHAR vc_out_device[256];   // 仮想ケーブル等 eRender
	int vc_pitch;               // 50..250 (100=等倍)
	int vc_formant;             // 50..200 (簡易)
	int vc_gain;                // 0..200
	int vc_monitor;             // 1=自分にもモニタ
	int vc_preset;              // ボイスチェンジャー・プリセット index（カタログは vc_preset_rev）
	TCHAR tn_mic_device[256];
	TCHAR tn_out_device[256];   // メトロノーム出力
	int tn_bpm;                 // 40..240
	int tn_beats;               // 2..8
	int tn_mute;                // 1=クリック無音
	int tn_a4_hz;               // 430..450 (既定440)
	TCHAR pf_folder[1024];
	int pf_interval_ms;         // 1000..60000
	int pf_shuffle;             // 1=シャッフル
	int pf_topmost;             // 1=最前面
	int pf_bgm;                 // 1=プレイリストBGM

	// --- Soft3D UX（末尾追記。旧.datは offsetof で初期化）---
	// bit0=MP banner bit1=Analyzer bit2=CmdRoll bit3=Piano
	int soft3dTourSeen;
	int soft3dPerfHintDismiss;

	// --- Soft3D 迷路ゲーム ---
	int s3m_size;               // マス数 10..3000（実寸・偶数推奨）
	int s3m_seed;               // 0=時刻
	int s3m_minimap;            // 8/10/12/14/16（近傍マス数）
	int s3m_show_map;           // 1=ミニマップ表示
	int s3m_item_mask;          // bit0..=tempo↑…window… (ITEM_ALL=16383, -1=全OFF)
	int s3m_have_run;           // 1=自動保存された進行あり（本体は別ファイル）
	int s3m_run_n;
	float s3m_run_px, s3m_run_pz, s3m_run_yaw;
	int s3m_run_won;

	// --- ライブ再生クロスフェード(末尾追記。旧.datは0/500へ) ---
	int play_xfade;            // 1=有効（連続再生時のみ発動）
	int play_xfade_sec100;     // 秒×100（5.5秒→550、既定500）
	int s3m_bob;               // 1=歩行時カメラ揺れ
	int s3m_fov;               // 0=55°, 1=70°, 2=90°（基準。ホイールズームと合成）
	int s3m_basements;         // 地下階数 0..3（0=地上のみ）
	int s3m_zoom;              // 視点ズーム×100（50..250、100=等倍。大きいほど拡大＝狭いFOV）
	int s3m_map_zoom;          // 全体マップ／ミニマップ拡大×100（50..400、100=等倍）
	int s3m_difficulty;        // 0=超簡単 … 4=超難しい（2=普通）
	// Soft3D迷路ウィンドウ位置・サイズ（末尾追記。0幅=未保存）
	int s3m_win_x, s3m_win_y, s3m_win_w, s3m_win_h;

	// --- 連続再生: リスト終端 / リスト内ランダム / ループ回数64bit（末尾追記）---
	// plEndMode: 0=最後で停止 1=同じリストを先頭から 2=次のリストへ(最後のリストで停止) 3=次のリストへ(最後のあと先頭リスト)
	int plEndMode;
	int mpListRandom;          // 1=リストビューをランダム再生（ファルコムゲーム用 random とは別）
	__int64 loopKaisuu;        // 0 または -1=無制限。正の数=その回数。上限は __int64

	// --- Soft3D 空中レース（末尾追記）---
	int s3r_ai;                // 0=超弱い … 4=凶暴（2=普通）
	int s3r_opponents;         // 敵機数 1..11（合計最大12）
	int s3r_len;               // 0=自動 1=短い 2=普通 3=長い
	int s3r_laps;              // 0=自動 1..10=周回数
	int s3r_theme;             // 0=自動 1..8=テーマ
	int s3r_show_map;          // 1=ミニマップ表示
	int s3r_item_mask;         // アイテム種類ビット（迷路 ITEM_ALL 相当）
	int s3r_zoom;              // 視点ズーム×100（50..250）
	int s3r_win_x, s3r_win_y, s3r_win_w, s3r_win_h; // 0幅=未保存
	int s3r_invert_y;          // 0=通常 1=マウス/パッド上下反転

	// --- ボイスチェンジャー拡張（末尾追記。旧.datは offsetof で初期化）---
	int vc_bright;              // 50..150 (100=平坦。存在感/明るさ)
	int vc_breath;              // 0..100 (息成分)
	int vc_quality;             // 0=低遅延 1=高音質
	int vc_style;               // 0=通常 1=ロボット 2=ラジオ/電話
	int vc_mic_apply;           // 1=MP/画面キャプチャのマイクミックスにVC設定を適用
	int vc_preset_rev;          // プリセットカタログ版（0=旧10種, 1=現行）

	// --- BPM 拍子・音符価（末尾追記。旧.datは0）---
	int mpDetectedMeterNum;     // 0=未, 2..12
	int mpDetectedMeterDen;     // 0=未, 4 or 8
	int mpDetectedPulse;        // 0=未, 4/8/16/32/64

	// --- タグ一括編集ダイアログ(末尾追記。旧.datは offsetof で初期化) ---
	int teBatchHasPos;          // 1=保存座標あり
	int teBatchX;
	int teBatchY;
	int teBatchW;
	int teBatchH;
	int teBatchMainLock;        // 1=メインに追随

	// --- MIDI再生: KPI優先 / VST優先(末尾追記。旧.datは0=KPI) ---
	int midPlayPrefer;          // 0=KPIプラグイン優先 1=CRender GS/XG VST 2=VSTホストプリセット
	TCHAR vstExtraPath[520];    // XG用 明示VST DLL（空可。フォルダだった旧値は無視）
	int vstHostMainLock;        // 1=VSTホスト画面をメインに追随
	int vstHostWinX, vstHostWinY, vstHostWinW, vstHostWinH; // 0幅=未保存
	// --- マルチティンバー音源(SC-VA / SGP2 等。末尾追記) ---
	TCHAR vstMultiDll[520];     // GS用 明示DLL（空=XGがあればXG、両方空=MIDIマッパー）
	TCHAR vstMultiName[128];    // コンボ表示用名（空可）
	TCHAR midiOutName[32];      // 空=Windows MIDIマッパー。MIDIOUTCAPS.szPname
	int midimonwindow;
	int midimonx, midimony, midimonw, midimonh;
	int midimonMainLock;
	int midimontopmost;
	int midimonviewmode;
	int midimon3dyaw, midimon3dpitch, midimon3dzoom;

	// --- サラウンド化(末尾追記。旧.datは0)。0=OFF、1..100=効き目。
	// LR でもサウンドボード展開向けにマトリクス/位相を付け、
	// アップスケール多ch 時はリアを強調する（EQ後に全ルート適用）。 ---
	int surround;               // 0..100（0=オフ）
	// --- Soft3D レース／迷路 PCM効果音（末尾追記。旧.datは1=ON）---
	int s3_pcm_sfx;             // 1=PCM合成効果音ON 0=OFF
	// --- Soft3D メッシュ密度（末尾追記。旧.datは5）。0=軽量 1..9 10=緻密 11..19 20=美麗。描画量 1,8,..160 ---
	int s3_mesh_density;
	// --- Soft3D グラフィック品質 0..9（UI 1..10）。末尾追記 ---
	int s3_gfx_quality;          // 0..9（5≒旧既定）
	int s3_gfx_auto;             // 1=GPU自動 0=ユーザー固定
	TCHAR s3_gfx_gpu_tag[64];    // 前回自動適用時のアダプタ名
	// --- CDプレイヤー（末尾追記。旧.datは offsetof で初期化）---
	int cdWinX, cdWinY, cdWinW, cdWinH;
	int cdMainLock;
	TCHAR cdRipFolder[260];
	int cdRipFmt;   // 0=WAV 1=MP3 2=FLAC
	int cdRipQual;
	int cdRipAddPl;
	int cdRepeat;
	int cdShuffle;
	int cdVolume;   // 0..100
	int vstHostVol; // VSTホスト出力 0..100（旧.datは100）

	// --- 自動アップデートのサイトDL回数(末尾追記。旧.datは0) ---
	// 最後に /top/abcd へ回数を足した時刻(UTC time_t)。0=未加算。
	// 前1日以内に加算済みなら再加算しない（失敗リトライで回数だけ増えるのを防ぐ）。
	__int64 updateDlCountTime;

	// --- FMモニタ (SASAMI FPY / OPNA。末尾追記) ---
	int fmmonwindow;
	int fmmonx, fmmony, fmmonw, fmmonh;

	/* --- ささみ MIDI/FM 作曲UI 位置・サイズ・拡大（末尾追記。旧.datは offsetof 初期化）---
	   W=0 は未保存。譜面の拡大は pxBeat + staffScale、スクロールは scrollX/Y。 */
	int sasamiMidiX, sasamiMidiY, sasamiMidiW, sasamiMidiH;
	int sasamiMidiPxBeat, sasamiMidiStaffScale, sasamiMidiScrollX, sasamiMidiScrollY;
	int sasamiFmX, sasamiFmY, sasamiFmW, sasamiFmH;
	int sasamiFmPxBeat, sasamiFmStaffScale, sasamiFmScrollX, sasamiFmScrollY;
	int sasamiTextX, sasamiTextY, sasamiTextW, sasamiTextH;
	int sasamiNotePropsX, sasamiNotePropsY, sasamiNotePropsW, sasamiNotePropsH;
	int sasamiNotePalW, sasamiNotePalH; /* サイズ。位置は末尾 sasamiNotePalX/Y */
	int sasamiMarkStack; /* 0=置換(1重), 1=ネスト積み上げ */
	int sasamiFmVoiceX, sasamiFmVoiceY, sasamiFmVoiceW, sasamiFmVoiceH;
	int sasamiToneMapX, sasamiToneMapY, sasamiToneMapW, sasamiToneMapH;
	int sasamiVstPickX, sasamiVstPickY, sasamiVstPickW, sasamiVstPickH;
	/* 音パレット位置（末尾追記。W/H は既存 sasamiNotePalW/H。旧.dat / 未設定は x=-1 → OpenNear のカーソル位置） */
	int sasamiNotePalX, sasamiNotePalY;
	/* 譜表レイアウトパレット（拍子・記号）位置・サイズ */
	int sasamiLayoutPalW, sasamiLayoutPalH;
	int sasamiLayoutPalX, sasamiLayoutPalY;
	/* MIDI/FM score: bitmask of enabled parts (ch index). 0 = auto-detect from doc. */
	unsigned sasamiMidiPartMask;
	unsigned sasamiFmPartMask;
	/* Per-part strip layout (count 0..3, kind 0..14, height 0=wide 1=normal 2=narrow). */
	unsigned char sasamiPartStripCount[32];
	unsigned char sasamiPartStripKind[32][3];
	unsigned char sasamiPartStripHgt[32][3];
	/* Global tempo band + per-part CC band visibility/heights. */
	unsigned char sasamiGlobalTempoBandOn;
	unsigned char sasamiGlobalTempoBandHgt;
	unsigned sasamiPartBandMask[32];
	unsigned char sasamiPartBandHgt[32][8];
	/* 譜表レイアウトパレット位置（save 末尾。旧 sasamiLayoutPal* から移行） */
	int sasamiLayPalX, sasamiLayPalY, sasamiLayPalW, sasamiLayPalH;

	/* --- CEmu (hoot) データルート。空=exe\\data (末尾追記) --- */
	TCHAR cemuDataPath[1024];
	/* Cemu対応一覧ウィンドウ。W==0 は未保存 */
	int cemuListX, cemuListY, cemuListW, cemuListH;

	// --- 自動アップデート確認(末尾追記。旧.datは0=毎回尋ねる) ---
	// updateDontAsk: 1=次回から尋ねない（起動時はダイアログを出さない）
	// updateAutoYes: 1=はい（起動時に新しい版があれば自動更新） 0=いいえ（起動時も更新しない）
	// 定期チェックからは、このフラグが立っていても更新しない（演奏中の勝手な更新を避ける）。
	int updateDontAsk;
	int updateAutoYes;

	// --- WRD画面 (PC-98 MIMPI 歌詞。末尾追記) ---
	int wrdwindow;
	int wrdx, wrdy, wrdw, wrdh;
	int wrdMainLock;
	int wrdtopmost;

	/* --- ピアノロール／MIDIモニタ MIDI In 1/2（末尾追記。旧.datは空＝未選択）--- */
	TCHAR pcMidiIn1Name[32];
	TCHAR pcMidiIn2Name[32];
	TCHAR pcMidiOutName[32]; /* 空=なし。MIDI Mapper は pcMidiOutMode=1 */
	int pcMidiOutMode;       /* 0=なし 1=Mapper 2=名前指定 */

	// --- フォーマット別音量(末尾追記。旧.datは0→起動時1)。SPC/HES は spc のみ ---
	int winampvol; /* Winamp/XMPlay/AIMP 1..5 */
	int cemuvol;   /* CEmu PCM 1..5 */

	/* juicySF 等へ注入する SoundFont。空=プラグインと同じフォルダの SGM*.sf2 を自動探索。
	   GS/XG 欄が .sf2 直指定のときは使わない。 */
	TCHAR vstGsSoundFont[520];
	TCHAR vstXgSoundFont[520];
	int vstHostPlayPreset; /* VSTホスト優先で使う vstwire.dat プリセット番号。旧.datは0 */
	/* CRender のスクリーン座標。-1 は未設定（画面中央）。末尾追記。 */
	int renderX;
	int renderY;

	// --- メニュー／アクセントの見た目テーマ(末尾追記。旧.datは0=可愛い) ---
	// 0=可愛い 1=クール 2=中二 3=夜光 4=墨 5=森 6=キャンディ 7=鋼
	int popupMenuTheme;

	/* LA を MIDI マッパー／MIDI 出力へ出すとき。VST（SC-VA 等）は常にバンク 127。
	   0=SC モジュール（MSB 127 / LSB 0） 1=実機 MT-32（バンクを出さない）。
	   繋がっている実機は判定できないので、ここはユーザーの想定。末尾追記。 */
	int laMapperMt32;

	/* 再生テンポ／ピッチのスライダー位置。0..400、200=100%。
	   dsvol / kakuVol は既存フィールド。旧.datは未保存なので 200。末尾追記。 */
	int tempoPos;
	int pitchPos;
	/* CEmu の G.I.M.I.C。0=ソフトのまま（初期値） 1=対応チップを実機へ。末尾追記。 */
	int cemuGimic;

	/* MP とファルコムでサブUIの位置・開閉を別々に持つ。inited=0 は未設定。 */
	struct UiSubGeomBank {
		int inited;
		int eqwindow, eqx, eqy, eqMainLock;
		int pianorollwindow, pianorollx, pianorolly, pianorollw, pianorollh, pianorollMainLock;
		int analyzerwindow, analyzerx, analyzery, analyzerw, analyzerh, analyzerMainLock;
		int midimonwindow, midimonx, midimony, midimonw, midimonh, midimonMainLock;
		int wrdwindow, wrdx, wrdy, wrdw, wrdh, wrdMainLock;
		int prTunewindow, prTunex, prTuney, prTuneMainLock;
		int playlistMainLock;
	};
	UiSubGeomBank uiFc;
	UiSubGeomBank uiMp;

	// --- 底バー短縮ボタンの世代(末尾追記。旧.datは0) ---
	// 0→1 の一度だけ、らいらX・ささみ・録音・キャプチャを既定ONにし、VST/CD/MIDI の常時強制をやめる。
	int mpBotToolsRev;
	// らいらX の曲。0=ogg（多くは 48kHz） 1=Hires（96kHz/24bit）。末尾追記。旧.datは0
	int tacBgmHires;
};
extern save savedata;

// メディアプレイヤー底バーの表示ビット。savedata.mpBotToolsFlags。
enum MpBotToolBit {
	kMpBotDj = 1,
	kMpBotTag = 2,
	kMpBotBpm = 4,
	kMpBotSleep = 8,
	kMpBotMirror = 16,
	kMpBotSs = 32,
	kMpBotAlarm = 64,
	kMpBotRemote = 128,
	kMpBotOmake = 256,
	kMpBotRaceLegacy = 512,
	kMpBotVst = 1024,
	kMpBotCd = 2048,
	kMpBotMidi = 4096,
	kMpBotRairaX = 1 << 13,
	kMpBotSasami = 1 << 14,
	kMpBotRec = 1 << 15,
	kMpBotCap = 1 << 16,
	kMpBotSettings = 1 << 17,
	kMpBotFolder = 1 << 18,
	kMpBotLyrics = 1 << 19,
	kMpBotEq = 1 << 20
};

inline int MpBotToolsDefaultFlags()
{
	return kMpBotDj | kMpBotTag | kMpBotBpm | kMpBotSleep
		| kMpBotOmake | kMpBotVst | kMpBotCd | kMpBotMidi
		| kMpBotRairaX | kMpBotSasami | kMpBotRec | kMpBotCap;
}

// 旧.dat（rev 0）は起動のたびに VST/CD/MIDI を 1 に戻していた。世代を上げたあとはユーザーの表示切替を残す。
inline void MpBotToolsMigrate()
{
	if (!savedata.mpBotToolsInited) {
		savedata.mpBotToolsInited = 1;
		savedata.mpBotToolsFlags = MpBotToolsDefaultFlags();
		savedata.mpBotToolsRev = 1;
	} else if (savedata.mpBotToolsRev < 1) {
		savedata.mpBotToolsFlags |= kMpBotVst | kMpBotCd | kMpBotMidi
			| kMpBotRairaX | kMpBotSasami | kMpBotRec | kMpBotCap;
		savedata.mpBotToolsRev = 1;
	}
	if (savedata.mpBotToolsFlags & kMpBotRaceLegacy)
		savedata.mpBotToolsFlags = (savedata.mpBotToolsFlags & ~kMpBotRaceLegacy) | kMpBotOmake;
}

inline void UiSubGeomFromWorking(save::UiSubGeomBank& b)
{
	b.inited = 1;
	b.eqwindow = savedata.eqwindow; b.eqx = savedata.eqx; b.eqy = savedata.eqy; b.eqMainLock = savedata.eqMainLock;
	b.pianorollwindow = savedata.pianorollwindow;
	b.pianorollx = savedata.pianorollx; b.pianorolly = savedata.pianorolly;
	b.pianorollw = savedata.pianorollw; b.pianorollh = savedata.pianorollh;
	b.pianorollMainLock = savedata.pianorollMainLock;
	b.analyzerwindow = savedata.analyzerwindow;
	b.analyzerx = savedata.analyzerx; b.analyzery = savedata.analyzery;
	b.analyzerw = savedata.analyzerw; b.analyzerh = savedata.analyzerh;
	b.analyzerMainLock = savedata.analyzerMainLock;
	b.midimonwindow = savedata.midimonwindow;
	b.midimonx = savedata.midimonx; b.midimony = savedata.midimony;
	b.midimonw = savedata.midimonw; b.midimonh = savedata.midimonh;
	b.midimonMainLock = savedata.midimonMainLock;
	b.wrdwindow = savedata.wrdwindow;
	b.wrdx = savedata.wrdx; b.wrdy = savedata.wrdy;
	b.wrdw = savedata.wrdw; b.wrdh = savedata.wrdh;
	b.wrdMainLock = savedata.wrdMainLock;
	b.prTunewindow = savedata.prTunewindow;
	b.prTunex = savedata.prTunex; b.prTuney = savedata.prTuney;
	b.prTuneMainLock = savedata.prTuneMainLock;
	b.playlistMainLock = savedata.playlistMainLock;
}
inline void UiSubGeomToWorking(const save::UiSubGeomBank& b)
{
	if (!b.inited) return;
	savedata.eqwindow = b.eqwindow; savedata.eqx = b.eqx; savedata.eqy = b.eqy; savedata.eqMainLock = b.eqMainLock;
	savedata.pianorollwindow = b.pianorollwindow;
	savedata.pianorollx = b.pianorollx; savedata.pianorolly = b.pianorolly;
	savedata.pianorollw = b.pianorollw; savedata.pianorollh = b.pianorollh;
	savedata.pianorollMainLock = b.pianorollMainLock;
	savedata.analyzerwindow = b.analyzerwindow;
	savedata.analyzerx = b.analyzerx; savedata.analyzery = b.analyzery;
	savedata.analyzerw = b.analyzerw; savedata.analyzerh = b.analyzerh;
	savedata.analyzerMainLock = b.analyzerMainLock;
	savedata.midimonwindow = b.midimonwindow;
	savedata.midimonx = b.midimonx; savedata.midimony = b.midimony;
	savedata.midimonw = b.midimonw; savedata.midimonh = b.midimonh;
	savedata.midimonMainLock = b.midimonMainLock;
	savedata.wrdwindow = b.wrdwindow;
	savedata.wrdx = b.wrdx; savedata.wrdy = b.wrdy;
	savedata.wrdw = b.wrdw; savedata.wrdh = b.wrdh;
	savedata.wrdMainLock = b.wrdMainLock;
	savedata.prTunewindow = b.prTunewindow;
	savedata.prTunex = b.prTunex; savedata.prTuney = b.prTuney;
	savedata.prTuneMainLock = b.prTuneMainLock;
	savedata.playlistMainLock = b.playlistMainLock;
}
inline void UiSubGeomSeedIfNeeded()
{
	if (!savedata.uiFc.inited && !savedata.uiMp.inited) {
		UiSubGeomFromWorking(savedata.uiFc);
		UiSubGeomFromWorking(savedata.uiMp);
		return;
	}
	if (!savedata.uiFc.inited) UiSubGeomFromWorking(savedata.uiFc);
	if (!savedata.uiMp.inited) UiSubGeomFromWorking(savedata.uiMp);
}
inline void UiSubGeomFlushCurrent()
{
	if (savedata.playerMode == 1)
		UiSubGeomFromWorking(savedata.uiMp);
	else
		UiSubGeomFromWorking(savedata.uiFc);
}
inline void UiSubGeomApplyMode(int mp)
{
	if (mp)
		UiSubGeomToWorking(savedata.uiMp);
	else
		UiSubGeomToWorking(savedata.uiFc);
}

#define EQ_FMT_VOL_NONE   0
#define EQ_FMT_VOL_KPI    1
#define EQ_FMT_VOL_MP3    2
#define EQ_FMT_VOL_WINAMP 3
#define EQ_FMT_VOL_CEMU   4

/* MIDI/FM 系ダイアログの位置・サイズ保存／復元（savedata 末尾フィールド用） */
inline void ScSaveWndGeom(CWnd* w, int* x, int* y, int* ww, int* hh)
{
	if (!w || !::IsWindow(w->GetSafeHwnd()) || w->IsIconic()) return;
	CRect r;
	w->GetWindowRect(&r);
	if (x) *x = r.left;
	if (y) *y = r.top;
	if (ww) *ww = r.Width();
	if (hh) *hh = r.Height();
}
inline int ScRestoreWndGeom(CWnd* w, int x, int y, int ww, int hh, int minW, int minH)
{
	if (!w || !::IsWindow(w->GetSafeHwnd())) return 0;
	if (ww < minW || hh < minH || ww > 12000 || hh > 12000) return 0;
	RECT work = {};
	SystemParametersInfo(SPI_GETWORKAREA, 0, &work, 0);
	if (x < work.left - 80 || x > work.right - 40) x = work.left + 40;
	if (y < work.top - 10 || y > work.bottom - 40) y = work.top + 40;
	w->SetWindowPos(NULL, x, y, ww, hh, SWP_NOZORDER | SWP_NOACTIVATE);
	return 1;
}
/* コード間隔(ms)。16..500。旧.dat や未設定は 25。 */
inline int EqCodeIntervalMs()
{
	int ms = savedata.eqCodeMs;
	if (ms < 16 || ms > 500) ms = 25;
	return ms;
}
/* lang: 0=ja 1=en 2=fr 3=it 4=es 5=ko 6=zh 7=ar 8=ru 9=de 10=pt 11=nl 12=pl 13=tr */
const wchar_t* LangPick14(
	const wchar_t* s0, const wchar_t* s1, const wchar_t* s2, const wchar_t* s3,
	const wchar_t* s4, const wchar_t* s5, const wchar_t* s6, const wchar_t* s7,
	const wchar_t* s8, const wchar_t* s9, const wchar_t* s10, const wchar_t* s11,
	const wchar_t* s12, const wchar_t* s13);
#define LL14(ja,en,fr,it,es,ko,zh,ar,ru,de,pt,nl,pl,tr) \
	LangPick14(ja,en,fr,it,es,ko,zh,ar,ru,de,pt,nl,pl,tr)

/* 本体設定 .dat。らいらX / らいらXX はプレイヤーの oggYSEDbgmu.dat を共有しない。 */
#if defined(RAIRAXX_APP)
inline const wchar_t* UserDatNameW() { return L"RairaXXu.dat"; }
#elif defined(RAIRAX_APP)
inline const wchar_t* UserDatNameW() { return L"RairaXu.dat"; }
#else
inline const wchar_t* UserDatNameW() { return L"oggYSEDbgmu.dat"; }
#endif
/* savedata.lang と OGG_UI_LANG を同時に更新する。画面の再描画は呼び出し側。 */
void ApplyUiLanguage(int lang);
// LL2は使用しないこと。LL14のみ。翻訳は手抜きしない。
#define LL2(ja, en) LL14(ja, en, en, en, en, en, en, en, en, en, en, en, en, en)

// おまけ三本の正式タイトル（造語は各言語で意味／音写。ボタン名「らいらX」「おまけ」は変えない）
inline const wchar_t* Soft3DMazeGameTitle()
{
	return LL14(
		L"迷路「ワンダリングロード」",
		L"Maze \"Wandering Road\"",
		L"Labyrinthe « Route Errante »",
		L"Labirinto \"Strada Errante\"",
		L"Laberinto \"Camino Errante\"",
		L"미로 「원더링 로드」",
		L"迷宫「漫游之路」",
		L"متاهة \"طريق التجوال\"",
		L"Лабиринт «Блуждающая дорога»",
		L"Labyrinth „Wandernder Pfad“",
		L"Labirinto \"Estrada Errante\"",
		L"Doolhof \"Dolende Weg\"",
		L"Labirynt „Błądząca Droga”",
		L"Labirent \"Gezgin Yol\"");
}
inline const wchar_t* Soft3DRaceGameTitle()
{
	return LL14(
		L"スカイレーシング「シュリザングヴェルグ」",
		L"Sky Racing \"Shurizangvelg\"",
		L"Course céleste « Shurizangvelg »",
		L"Corsa celeste \"Shurizangvelg\"",
		L"Carrera celeste \"Shurizangvelg\"",
		L"스카이 레이싱 「슈리장그베르그」",
		L"天空竞速「舒里藏格维尔格」",
		L"سباق السماء \"شوريزانغفيرغ\"",
		L"Небесная гонка «Шуризангверг»",
		L"Himmelsrennen „Shurizangvelg“",
		L"Corrida celeste \"Shurizangvelg\"",
		L"Hemelrace \"Shurizangvelg\"",
		L"Wyścig nieba „Shurizangvelg”",
		L"Gökyüzü yarışı \"Shurizangvelg\"");
}
inline const wchar_t* OmakeTacticsGameTitle()
{
#ifdef RAIRAXX_APP
	return LL14(
		L"タクティクス「らいらXX - シクロネーションムートス-リアダクト」",
		L"Tactics simulation RPG \"Raira XX - Cyclonation Mootos-Reduct\"",
		L"RPG tactique de simulation « Raira XX - Cyclonation Mootos-Réduit »",
		L"RPG tattico di simulazione \"Raira XX - Cyclonation Mootos-Ridotto\"",
		L"SRPG táctico \"Raira XX - Cyclonation Mootos-Reducido\"",
		L"택틱스 시뮬레이션 RPG 「라이라 XX - 사이클로네이션 무토스-리덕트」",
		L"战术模拟RPG「莱拉XX - 环旋穆托斯-约化」",
		L"لعبة تقمص أدوار تكتيكية محاكاة \"رايرا XX - سيكلونيشن موتوس-ريدكت\"",
		L"Тактическая симуляционная RPG «Райра XX - Циклонейшн Мутос-Редукт»",
		L"Taktik-Simulations-RPG „Raira XX - Cyclonation Mootos-Redukt“",
		L"RPG tático de simulação \"Raira XX - Cyclonation Mootos-Reduzido\"",
		L"Tactische simulatie-RPG \"Raira XX - Cyclonation Mootos-Gereduceerd\"",
		L"Taktyczne RPG symulacyjne „Raira XX - Cyclonation Mootos-Redukt”",
		L"Taktik simülasyon RPG \"Raira XX - Cyclonation Mootos-İndirgenmiş\"");
#else
	return LL14(
		L"タクティクス「らいらX-シクロネーションムートス-」",
		L"Tactics simulation RPG \"Raira X - Cyclonation Mootos -\"",
		L"RPG tactique de simulation « Raira X - Cyclonation Mootos - »",
		L"RPG tattico di simulazione \"Raira X - Cyclonation Mootos -\"",
		L"SRPG táctico \"Raira X - Cyclonation Mootos -\"",
		L"택틱스 시뮬레이션 RPG 「라이라 X-사이클로네이션 무토스-」",
		L"战术模拟RPG「莱拉X-环旋穆托斯-」",
		L"لعبة تقمص أدوار تكتيكية محاكاة \"رايرا X - سيكلونيشن موتوس -\"",
		L"Тактическая симуляционная RPG «Райра X - Циклонейшн Мутос -»",
		L"Taktik-Simulations-RPG „Raira X - Cyclonation Mootos -“",
		L"RPG tático de simulação \"Raira X - Cyclonation Mootos -\"",
		L"Tactische simulatie-RPG \"Raira X - Cyclonation Mootos -\"",
		L"Taktyczne RPG symulacyjne „Raira X - Cyclonation Mootos -”",
		L"Taktik simülasyon RPG \"Raira X - Cyclonation Mootos -\"");
#endif
}

enum { S3_MESH_DENSITY_MAX = 20 };
inline int S3MeshDensityLevel()
{
	int v = savedata.s3_mesh_density;
	if (v < 0 || v > S3_MESH_DENSITY_MAX) v = 5;
	return v;
}
inline int S3MeshDensityMul()
{
	int v = S3MeshDensityLevel();
	return (v <= 0) ? 1 : v * 8;
}
inline int S3MeshAxisMul()
{
	int m = S3MeshDensityMul();
	if (m <= 1) return 1;
	int a = 1;
	while ((a + 1) * (a + 1) <= m) a++;
	const int lo = a * a;
	const int hi = (a + 1) * (a + 1);
	if (hi - m < m - lo) a++;
	if (a < 1) a = 1;
	return a;
}
inline int S3MeshScaleCount(int base, int cap)
{
	int v = base * S3MeshAxisMul();
	if (v < 1) v = 1;
	if (cap > 0 && v > cap) v = cap;
	return v;
}
inline const wchar_t* S3MeshDensityLabel()
{
	return LL14(L"密度", L"Density", L"Densité", L"Densità", L"Densidad",
		L"밀도", L"密度", L"كثافة", L"Плотность", L"Dichte", L"Densidade", L"Dichtheid", L"Gęstość", L"Yoğunluk");
}
inline const wchar_t* S3MeshDensityItemText(int i)
{
	if (i <= 0)
		return LL14(L"軽量", L"Light", L"Léger", L"Leggero", L"Ligero",
			L"가벼움", L"轻量", L"خفيف", L"Лёгкий", L"Leicht", L"Leve", L"Licht", L"Lekki", L"Hafif");
	if (i == 10)
		return LL14(L"緻密", L"Dense", L"Dense", L"Denso", L"Denso",
			L"치밀", L"致密", L"كثيف", L"Плотный", L"Dicht", L"Denso", L"Dicht", L"Gęsty", L"Yoğun");
	if (i >= S3_MESH_DENSITY_MAX)
		return LL14(L"美麗", L"Fine", L"Fin", L"Fine", L"Fino",
			L"미려", L"美丽", L"فاخر", L"Изящный", L"Fein", L"Belo", L"Fijn", L"Piękny", L"Güzel");
	static const wchar_t* const kNum[20] = {
		L"0", L"1", L"2", L"3", L"4", L"5", L"6", L"7", L"8", L"9",
		L"10", L"11", L"12", L"13", L"14", L"15", L"16", L"17", L"18", L"19"
	};
	if (i >= 1 && i <= 19) return kNum[i];
	return kNum[5];
}
inline void S3MeshFillCombo(CComboBox& cb)
{
	if (!cb.GetSafeHwnd()) return;
	cb.ResetContent();
	for (int i = 0; i <= S3_MESH_DENSITY_MAX; ++i)
		cb.AddString(S3MeshDensityItemText(i));
	cb.SetCurSel(S3MeshDensityLevel());
}

extern int loop1;
extern int loop1_2;
char *b64_decode(char *s, int size,int &len);

#define LL L

int b64_ctoi(char c);

// サブウィンドウを表示中メイン(COggDlg/CMediaPlayerDlg)の移動に追随させる
// （UI 表記は「メインに追従」）
CWnd* CCC_GetActiveMainWindow();
void CCC_MainLockSetup(CWnd* pDlg, int* pSavedLockFlag, BOOL bOverlayPaint = FALSE);
void CCC_MainLockUnregister(HWND hWnd);
void CCC_MainLockOnMainMoving(LPRECT pMainRect);
// メインの右/下辺リサイズで隣接サブ窓を連鎖移動（追従ON/OFF無関係）。Enter/Exitと対で使う。
void CCC_NeighborCascadeBegin(HWND hMain);
void CCC_NeighborCascadeOnMainResize(const RECT* pOldMain, const RECT* pNewMain);
void CCC_NeighborCascadeEnd();
// pOldMain==NULL: 現位置からオフセットだけ取り直す(窓は動かさない)
// pOldMain!=NULL: 切替前に撮った画面位置から xx'=xx+(x'-x) を一度だけ載せ、相対をセットし直す
void CCC_MainLockSnapshotForSwitch(const RECT* pOldMain);
void CCC_MainLockCancelSwitch();
void CCC_MainLockRefreshOffsetsFor(CWnd* pMain, const RECT* pOldMain = NULL);
// 窓座標をモニタ作業領域内へ。サブモニタ上の x<0/y<0 は許可。どのモニタにも無ければ最近傍へ。
void CCC_ClampWindowPos(int& x, int& y, int w, int h);
void CCC_MainLockRefreshOffsets();
void CCC_MainLockOnChildMoving(CWnd* pDlg, LPRECT pRect);
void CCC_MainLockPaintClient(CDC& dc, HWND hDlg);
BOOL CCC_MainLockOverlayHitTest(HWND hDlg, CPoint ptClient);
void CCC_MainLockOverlayToggle(HWND hDlg);
BOOL CCC_MainLockPreferQuickPresent();
void CCC_MainLockBringToFront(HWND hDlg);
int CCC_MainLockGetReserveWidth(HWND hDlg);
void CCC_MainLockGetOverlayRect(HWND hDlg, CRect& rc);
void CCC_MainLockSetHeaderRow(HWND hDlg, int top, int height);
void CCC_MainLockClearHeaderRow(HWND hDlg);
void CCC_InvalidateRectMinusOverlay(HWND hDlg, const CRect& area);
int  CCC_GetCustomCaptionHeight(HWND hDlg);
void CCC_CaptionShow(HWND hDlg, BOOL show);
// キャプション帯のアクリルは savedata.aero と完全独立。インストール済みなら常に TRUE(1)
BOOL CCC_AcrylicCaption(HWND hWnd);
void CCC_CaptionDisableHostGlass(HWND hWnd);
// AcrylicCaption ホストの帯ガラスを再適用（WS_EX_LAYERED を剥がしてから）
void CCC_CaptionEnsureHostAcrylic(HWND hWnd);
void CCC_CaptionPaint(CDC& dc, HWND hDlg);
// 帯だけ無効化。paint キャッシュも落とす（最小化復帰で画素が消えてもタイトルを描き直す）
void CCC_InvalidateCaptionBar(HWND hDlg);
// CCC_PostRefreshKids の保留フラグを外す。同期 Redraw をしない窓が使う
void CCC_AckRefreshChildren(HWND hWnd);
void CCC_NkBlitR(CDC* pDC, const CRect& rc);
void CCC_NkBlitW(CDC* pDC, HWND hWnd);
void CCC_CaptionPaintGdi(CDC& dc, HWND hDlg);
void CCC_CaptionLayout(HWND hDlg);
void CCC_CaptionUnregister(HWND hDlg);
// キャプション隣の「?」を、実在する CAP ボタンと「メインに追随」の左へ置く（欠けるボタン分の空きを作らない）
void CCC_CaptionPlaceHelpBtn(HWND hDlg, CWnd* pHelp);
// オーナー付きヘルプを前面へ。TOPMOST は使わない（他UIがメインになったら下に回る）
void CCC_PresentOwnedHelp(CWnd* help, CWnd* owner);
// GDIヘルプ: 実描画の MAX 座標を測り、DPI／ワークエリアに収まるよう窓を縮小フィット
struct CCC_GdiHelpPaint {
	CWnd* wnd;
	CDC* pPaintDc;
	CDC mem;
	CBitmap bmp;
	CBitmap* oldBmp;
	void* bits;
	int bw;
	int bh;
	int footerH;
	CRect rc; // フッター除く描画領域
	BOOL ok;
	CCC_GdiHelpPaint()
		: wnd(NULL), pPaintDc(NULL), oldBmp(NULL), bits(NULL)
		, bw(0), bh(0), footerH(26), ok(FALSE) {}
};
BOOL CCC_GdiHelpBeginPaint(CWnd* wnd, CDC& paintDc, CCC_GdiHelpPaint& hp);
void CCC_GdiHelpEndPaint(CCC_GdiHelpPaint& hp);

// ヘルプ Soft3D 実演（CPU）。2D 概念も Soft3D で箱／リボンとして描き、タイマーでアニメする。
enum {
	CCC_HELPDEMO_KGENERIC = 0,
	CCC_HELPDEMO_KSPECTRUM,
	CCC_HELPDEMO_KWAVE,
	CCC_HELPDEMO_KPIANO,
	CCC_HELPDEMO_KEQ,
	CCC_HELPDEMO_KCAPTURE,
	CCC_HELPDEMO_KCMDROLL,
	CCC_HELPDEMO_KLIST,
	CCC_HELPDEMO_KTRANSPORT,
	CCC_HELPDEMO_KMAZE,
	CCC_HELPDEMO_KRACE,
	CCC_HELPDEMO_KMIDIMON
};
int CCC_GdiHelpDrawSoft3DDemo(CDC& dc, int x, int y, int maxW, int maxH, int kind);
int CCC_GdiHelpDrawSoftDemoPair(CDC& dc, int x, int y, int totalW, int demoH, int kind);

// Per-Monitor DPI 変更時にキャプション帯高さを再計算してレイアウト
void CCC_CaptionRefreshDpi(HWND hDlg);

#define cmnh() 	CBrush m_brDlg; \
afx_msg int OnCreate(LPCREATESTRUCT lpCreateStruct); \
afx_msg void OnMouseMove(UINT nFlags, CPoint point); \
afx_msg void OnLButtonDown(UINT nFlags, CPoint point); \
afx_msg void OnLButtonUp(UINT nFlags, CPoint point); \
virtual BOOL DestroyWindow(); \
afx_msg HBRUSH OnCtlColor(CDC* pDC, CWnd* pWnd, UINT nCtlColor); \
afx_msg void OnTimer(UINT_PTR nIDEvent); \
afx_msg BOOL OnNcActivate(BOOL bActive); \
afx_msg void OnMoving(UINT fwSide, LPRECT pRect); \
int m_bMoving1; \
CPoint m_pointOld1;
// ogg.h / oggDlg.h / PlayList.h は PCH に入れない(ピアノロール等の変更で全TU再ビルドになるため)。
// 必要な .cpp 側で個別 include すること。
class CImageBase;
#define cmn(xxx) 	ON_WM_CREATE()  \
ON_WM_MOUSEMOVE()  \
ON_WM_LBUTTONDOWN() \
ON_WM_MOVING() \
ON_WM_LBUTTONUP() \
ON_WM_CTLCOLOR()  \
ON_WM_TIMER() \
ON_WM_NCACTIVATE() \
END_MESSAGE_MAP() \
extern save savedata; \
extern CImageBase* Games; \
extern int gameon; \
extern int ip1; \
int xxx::OnCreate(LPCREATESTRUCT lpCreateStruct) \
{ \
	if (CCustomBlurDialogBase::OnCreate(lpCreateStruct) == -1) \
		return -1; \
	if (savedata.aero == 1) { \
		ModifyStyleEx(0, WS_EX_LAYERED); \
		SetLayeredWindowAttributes(RGB(255, 0, 0), 0, LWA_COLORKEY); \
		m_brDlg.CreateSolidBrush(RGB(255, 0, 0)); \
	} \
Games = NULL; \
	SetTimer(500, 100, NULL); \
    m_bMoving1 = 0; \
	return 0; \
} \
void xxx::OnMoving(UINT fwSide, LPRECT pRect) \
{ \
	CCustomBlurDialogBase::OnMoving(fwSide, pRect); \
	CRect r; \
	GetWindowRect(&r); \
	if (Games) \
		Games->MoveWindow(&r); \
} \
void xxx::OnLButtonDown(UINT nFlags, CPoint point) \
{ \
	m_bMoving1 = TRUE; \
	SetCapture(); \
	m_pointOld1 = point; \
	CCustomBlurDialogBase::OnLButtonDown(nFlags, point); \
} \
void xxx::OnLButtonUp(UINT nFlags, CPoint point) \
{ \
	if (m_bMoving1 == TRUE) { \
		m_bMoving1 = FALSE; \
		::ReleaseCapture(); \
	} \
	CCustomBlurDialogBase::OnLButtonUp(nFlags, point); \
} \
void xxx::OnMouseMove(UINT nFlags, CPoint point) \
{ \
	if (m_bMoving1 == TRUE) { \
		CRect rect; \
		GetWindowRect(&rect); \
		rect.left += (point.x - m_pointOld1.x); \
		rect.right += (point.x - m_pointOld1.x); \
		rect.top += (point.y - m_pointOld1.y); \
		rect.bottom += (point.y - m_pointOld1.y); \
		SetWindowPos(NULL, rect.left, rect.top, \
			rect.right - rect.left, rect.bottom - rect.top, \
			SWP_NOOWNERZORDER); \
		if (Games) \
			Games->MoveWindow(&rect); \
	} \
	CCustomBlurDialogBase::OnMouseMove(nFlags, point); \
} \
HBRUSH xxx::OnCtlColor(CDC* pDC, CWnd* pWnd, UINT nCtlColor) \
{ \
	HBRUSH hbr = CCustomBlurDialogBase::OnCtlColor(pDC, pWnd, nCtlColor); \
	if (savedata.aero == 1) { \
		if (nCtlColor == CTLCOLOR_DLG) \
		{ \
			return m_brDlg; \
		} \
		if (nCtlColor == CTLCOLOR_STATIC) \
		{ \
			SetBkMode(pDC->m_hDC, TRANSPARENT); \
			return m_brDlg; \
		} \
	} \
	return hbr; \
} \
void xxx::OnTimer(UINT_PTR nIDEvent) \
{ \
    if(nIDEvent==500 && savedata.aero){ \
	KillTimer(500); \
    if(ip1 != 0) return; \
    if(Games == NULL){ \
	Games = new CImageBase; \
	Games->oya = this; \
	Games->Create(this); \
     } \
	CRect r; \
	GetWindowRect(&r); \
	if (Games) \
		Games->MoveWindow(&r); \
	::SetWindowPos(m_hWnd, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE); \
	if (Games) \
		::SetWindowPos(Games->m_hWnd, m_hWnd, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE); \
    ip1 = 3; \
    SetTimer(501,10,NULL); \
    } \
    if(nIDEvent==501 && savedata.aero){ \
        ip1--; \
        if(ip1 <= 0){ ip1 = 0; KillTimer(501); }\
    } \
	CCustomBlurDialogBase::OnTimer(nIDEvent); \
} \
BOOL xxx::DestroyWindow() \
{ \
	if (Games){ \
		delete Games; \
    } \
    Games = NULL; \
	return CCustomBlurDialogBase::DestroyWindow(); \
} \
BOOL xxx::OnNcActivate(BOOL bActive) \
{ \
	SetTimer(500, 30, NULL); \
	return CCustomBlurDialogBase::OnNcActivate(bActive); \
} 




// Game dialog: /utf-8 char[] track titles, or existing TCHAR/L"..." tables
inline CString GameTrackTitle(const char* utf8)
{
	if (!utf8 || !*utf8)
		return CString();
	const int wlen = ::MultiByteToWideChar(CP_UTF8, 0, utf8, -1, NULL, 0);
	if (wlen <= 0)
		return CString();
	CString s;
	LPWSTR buf = s.GetBuffer(wlen - 1);
	::MultiByteToWideChar(CP_UTF8, 0, utf8, -1, buf, wlen);
	s.ReleaseBuffer();
	return s;
}

inline CString GameTrackTitle(LPCTSTR wide)
{
	return CString(wide);
}

#ifdef _UNICODE
#if defined _M_IX86
#pragma comment(linker,"/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='x86' publicKeyToken='6595b64144ccf1df' language='*'\"")
#elif defined _M_X64
#pragma comment(linker,"/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='amd64' publicKeyToken='6595b64144ccf1df' language='*'\"")
#else
#pragma comment(linker,"/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")
#endif
#endif

#include "DatArchive.h"

#endif // KPIHOST32_BUILD

//{{AFX_INSERT_LOCATION}}
// Microsoft Visual C++ は前行の直前に追加の宣言を挿入します。
