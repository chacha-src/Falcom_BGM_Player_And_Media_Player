#include "StdAfx.h"
#include "cemu_driver_ac.h"
#include "../cemu_catalog.h"
#include "../machine/cemu_m68k_bus.h"
#include <mutex>
#include <stdio.h>
#include "../machine/cemu_v35_bus.h"
#include "../machine/cemu_h6280_bus.h"
#include "../machine/cemu_h8_bus.h"
#include "../machine/cemu_hd63701_bus.h"
#include "../machine/cemu_irem_cpu_tables.h"
#include "../chip/cemu_chip_opm.h"
#include "../chip/cemu_chip_c30.h"
#include "../chip/cemu_chip_opl.h"
#include "../chip/cemu_chip_ay.h"
#include "../chip/cemu_chip_k054539.h"
#include "../z80/Ay_Cpu.h"
extern "C" {
#include "../vendor/musashi/m68k.h"
#include "../vendor/v35/v35core.h"
#include "../vendor/h6280/h6280core.h"
#include "../vendor/h8/h8core.h"
#include "../vendor/hd63701/hd63701core.h"
#include "../vendor/mc6809/mc6809.h"
#include "../vendor/m6803/m6803.h"
#include "../vendor/m6502/m6502core.h"
#include "../vendor/m37710/m37702core.h"
}
#include "../machine/cemu_m37702_bus.h"
#include <string.h>
#include <stdlib.h>
#include "../cemu_align.h"

/* Sega System16 / Capcom CPS1 音源 CPU は通常ラッチ+NMI/IRQ 待ち。メイン 68K が無いのでブート後に短いコマンド列を注入。
   先に 0x81+（shinobi）。Cotton は 0x10..0x27 のみ受ける — そのあと試す。 */
static const uint8_t kSys16TryCmds[] = {
	0x81, 0x82, 0x83, 0x84, 0x85, 0x01, 0x02, 0x03, 0x40, 0x41, 0x90, 0xa0,
	0x91, 0x92, 0xb0, 0xc0, 0xc5, 0xa3,
	0x12, 0x10, 0x1A, 0x22, 0x14, 0x20, 0x18, 0x24
};
/* CPS1 では 0xF0/0xFF を避ける（停止／フェード）。低 SE（BLAST 後無音）より 0x40+（ffight BGM）を先に。0x01 は遅く — ver2 で BLAST。 */
static const uint8_t kCps1TryCmds[] = {
	0x40, 0x41, 0x50, 0x42, 0x55, 0x57, 0x10, 0x12, 0x20, 0x30, 0x02, 0x03,
	0x04, 0x01, 0x80, 0x81
};
/* Capcom GNG BGM — avengers/commando/gunsmoke で持続するコードを先頭に。0x2b/0x23/0x1A は複数タイトルで AUDITION（平坦 32768）。 */
static const uint8_t kGngTryCmds[] = {
	0x21, 0x22, 0x28, 0x29, 0x25, 0x35, 0x31, 0x2c, 0x36, 0x33, 0x2d, 0x2e
};
/* Sega OutRun / After Burner BGM（AB では 0x81+ がしばしば SE） */
static const uint8_t kOutRunTryCmds[] = {
	0x84, 0x81, 0x82, 0x83, 0x85, 0x86, 0x87, 0x88
};
static const uint8_t kAburnerTryCmds[] = {
	0x92, 0x91, 0x95, 0x94, 0x93, 0x96, 0x90, 0x97
};
static const uint8_t kCpsQsTryCmds[] = {
	0x01, 0x02, 0x03, 0x04, 0x10, 0x11, 0x20, 0x21, 0x30, 0x40, 0x80, 0x81
};
static const uint8_t kKonamiTryCmds[] = {
	0x01, 0x02, 0x03, 0x10, 0x11, 0x12, 0x20, 0x21, 0x30, 0x40, 0x80, 0x81
};
static const uint8_t kNamcoTryCmds[] = {
	/* Sys12 C76: カタログ prefer（0x01/0x10）の多くは無音または平坦ドローン。0x20/0x08/0x30 は aquarush/ehrgeiz/golgo13 等で持続 BGM。
	   0x01 を早く: kaiunqz/mdhorse の持続テーマ。 */
	0x20, 0x08, 0x30, 0x01, 0x10, 0x18, 0x28, 0x40, 0x04, 0x02, 0x03, 0x80
};
static const uint8_t kSys18TryCmds[] = {
	0x81, 0x82, 0x83, 0x84, 0x85, 0x86, 0x90, 0x91, 0x10, 0x12, 0x20, 0x22
};
/* Taito TC0140SYT は BGM を 0x01 から番号付け。0x00 は停止 */
static const uint8_t kTaitoTryCmds[] = {
	0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b, 0x0c,
	0x0d, 0x0e, 0x0f, 0x10, 0x11, 0x12
};
/* Irem M72/M84: BGM は 0x20+index（m99/bbmanw）または 0x30+（imgfight/loht）。低コードはしばしば mode/SE。matchit 用に 0x80+ も含む。 */
static const uint8_t kIremTryCmds[] = {
	0x74, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27, 0x28, 0x29, 0x2a, 0x2b,
	0x30, 0x31, 0x32, 0x33, 0x34, 0x35, 0x40, 0x41, 0x50, 0x60,
	0x70, 0x71, 0x72, 0x73, 0x75, 0x80, 0x81, 0x82, 0x01, 0x0b, 0x0a, 0x02, 0x03, 0x04, 0x10
};
/* Irem M92: M72 と同じコマンドニブル族。BGM は 0x20 から */
static const uint8_t kM92TryCmds[] = {
	0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27, 0x28, 0x29, 0x2a, 0x2b,
	0x2c, 0x2d, 0x2e, 0x2f, 0x01, 0x02, 0x03, 0x04, 0x80, 0x81
};
/* Sega System1/2 の BGM コマンド — 持続テーマは 0x80+ を優先 */
static const uint8_t kSys1TryCmds[] = {
	0x81, 0x82, 0x83, 0x80, 0x84, 0x85, 0x86, 0x88, 0x01, 0x02, 0x03, 0x04,
	0x05, 0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b, 0x0c
};
/* Konami Scramble / Time Pilot — 0x0B は既知の持続 BGM。GX400（gradius）は 0x40+。下の試行表は基板ごとに上書き。 */
static const uint8_t kKonamiAyTryCmds[] = {
	0x0b, 0x09, 0x0e, 0x0a, 0x08, 0x0c, 0x0d, 0x0f, 0x07, 0x06,
	0x10, 0x14, 0x1a, 0x20, 0x21, 0x01, 0x02, 0x03
};
/* GX400 ISR @0085 は latch==1（チャネル初期化）だけ受ける。他は RET NZ。カタログ 0x40+/0x80+ は 68k 側 id — ラッチへは 0x01 に写す。 */
static const uint8_t kGx400TryCmds[] = {
	0x01, 0xc3, 0xc4, 0xc5, 0xc6, 0xc7, 0x91, 0x92, 0x93, 0xa0
};
/* Technos Double Dragon 2 / China Gate / WWF（基板） */
static const uint8_t kDdragon2TryCmds[] = {
	0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b, 0x0c,
	0x0d, 0x0e, 0x0f, 0x20, 0x22
};
/* Taito flstory: MSM 群の曲を優先（arm 0x90 → C500 @08E7） */
static const uint8_t kFlstoryTryCmds[] = {
	0x15, 0x16, 0x18, 0x05, 0x03, 0x06, 0x08, 0x0e, 0x0f, 0x01, 0x04
};

/* Sys16 / Deco 系で Open 時の既定トラックを選ぶためのラベル判定。
   mix するかどうかの判断には使わない（それは音源ドライバに聞く）。 */
static int CEmuAcSys16SeLabel(const wchar_t* s)
{
	if (!s || !s[0]) return 0;
	if (wcsstr(s, L"Voice") || wcsstr(s, L"VOICE") || wcsstr(s, L"voice"))
		return 1;
	if (wcsstr(s, L"SFX"))
		return 1;
	if (s[0] == L'S' && s[1] == L'E'
		&& (s[2] == 0 || s[2] == L' ' || (s[2] >= L'0' && s[2] <= L'9')))
		return 1;
	return 0;
}

static int CEmuAcCatalogCreditLabel(const wchar_t* s)
{
	if (!s || !s[0]) return 0;
	if (wcsstr(s, L"Credit") || wcsstr(s, L"CREDIT") || wcsstr(s, L"Coin"))
		return 1;
	return 0;
}

/* hyperspt: RST 10 は JP (HL) なので 0328 の duration 書きに戻らない。CALL 4F00 に差し、init のあと 4001 を立てる。
   2202 は FF で RET して曲を落とす。先頭ポインタを 4F30 に退避し、FF で巻き戻す。 */
static void CEmuAcArmHypersptSeq(CHardAc* hw)
{
	if (!hw || !hw->HypersptSn())
		return;
	uint8_t* m = hw->Mem();
	if (!m)
		return;
	static const uint8_t kTr[] = {
		0x87, 0x85, 0x6f, 0x7c, 0xce, 0x00, 0x67, 0x7e, 0x23, 0x66, 0x6f,
		0x11, 0x10, 0x4f, 0xd5, 0xe9, 0xc9
	};
	memcpy(m + 0x4f00, kTr, sizeof(kTr));
	if (m[0x032b] == 0xd7) {
		m[0x032b] = 0xcd;
		m[0x032c] = 0x00;
		m[0x032d] = 0x4f;
		m[0x032e] = 0x00;
	}
	/* 4F20: 退避した 415F/4162/4164/4166 を戻して 2202 へ。 */
	static const uint8_t kRestart[] = {
		0x2a, 0x30, 0x4f, 0x22, 0x5f, 0x41,
		0x2a, 0x32, 0x4f, 0x22, 0x62, 0x41,
		0x2a, 0x34, 0x4f, 0x22, 0x64, 0x41,
		0x2a, 0x36, 0x4f, 0x22, 0x66, 0x41,
		0xc3, 0x02, 0x22
	};
	memcpy(m + 0x4f20, kRestart, sizeof(kRestart));
	/* 4F50: 初回だけポインタ退避、その後元の 2202。 */
	static const uint8_t kSnap[] = {
		0x3a, 0x3e, 0x4f, 0xb7, 0x20, 0x1c,
		0x3c, 0x32, 0x3e, 0x4f,
		0x2a, 0x5f, 0x41, 0x22, 0x30, 0x4f,
		0x2a, 0x62, 0x41, 0x22, 0x32, 0x4f,
		0x2a, 0x64, 0x41, 0x22, 0x34, 0x4f,
		0x2a, 0x66, 0x41, 0x22, 0x36, 0x4f,
		0x3a, 0x69, 0x41, 0xc3, 0x05, 0x22
	};
	memcpy(m + 0x4f50, kSnap, sizeof(kSnap));
	m[0x4f3e] = 0;
	if (m[0x2202] == 0x3a && m[0x2203] == 0x69) {
		m[0x2202] = 0xc3;
		m[0x2203] = 0x50;
		m[0x2204] = 0x4f;
	}
	if (m[0x229b] == 0xc9) {
		m[0x229b] = 0xc3;
		m[0x229c] = 0x20;
		m[0x229d] = 0x4f;
	}
}

/* trackfld: 0x40 の 13DA は FF で 146B ミュート RET。1509 がポインタを再セットするのでそこへ飛ばす。
   パッチはチェックサム F98D のあと（Open が iff1 を待ってから）。0x41 は 165D が既にループ。 */
static void CEmuAcArmTrackfldSeq(CHardAc* hw, int alt)
{
	if (!hw || !hw->TrackfldGame())
		return;
	uint8_t* m = hw->Mem();
	if (!m)
		return;
	if (m[0x146b] == 0x0e && m[0x146c] == 0x00) {
		m[0x146b] = 0xc3;
		m[0x146c] = 0x09;
		m[0x146d] = 0x15;
	}
	/* 0x41 は 1664 が RST00 するので 0x40 エンジンを使い、alt はテンポ 40D2 を変えて別曲扱いにする。 */
	if (alt && m[0x1504] == 0x3e && m[0x1505] == 0x05)
		m[0x1505] = 0x08;
}

/* masao: 0x11/0x12 はフレーズ末で JP 02A8（IX+0=0）して止まる。先頭へ戻す。 */
static void CEmuAcArmMasaoSeq(CHardAc* hw)
{
	if (!hw || !hw->MasaoAy())
		return;
	uint8_t* m = hw->Mem();
	if (!m)
		return;
	if (m[0x0aa6] == 0x21 && m[0x0aa7] == 0x50 && m[0x0aa8] == 0x0a)
		m[0x0aa7] = 0x40;
	if (m[0x0a55] == 0xc3 && m[0x0a56] == 0xa8 && m[0x0a57] == 0x02) {
		m[0x0a56] = 0x40;
		m[0x0a57] = 0x0a;
	}
	if (m[0x06e6] == 0xc3 && m[0x06e7] == 0xa8 && m[0x06e8] == 0x02) {
		m[0x06e7] = 0xc0;
		m[0x06e8] = 0x06;
	}
	if (m[0x0842] == 0xc3 && m[0x0843] == 0xa8) {
		m[0x0843] = 0x10;
		m[0x0844] = 0x08;
	}
	if (m[0x086c] == 0xc3 && m[0x086d] == 0xa8) {
		m[0x086d] = 0x10;
		m[0x086e] = 0x08;
	}
	if (m[0x07a5] == 0xc3 && m[0x07a6] == 0xa8) {
		m[0x07a6] = 0x28;
		m[0x07a7] = 0x07;
	}
	if (m[0x07d1] == 0xc3 && m[0x07d2] == 0xa8) {
		m[0x07d2] = 0x28;
		m[0x07d3] = 0x07;
	}
}

/* hustler: 0x06 は 0B93 が 3ch を載せて RET。0x07 は 0830 が 1 発 C9。tick へ繋いで末尾を戻す。 */
static void CEmuAcArmHustlerSeq(CHardAc* hw)
{
	if (!hw || !hw->HustlerAy())
		return;
	uint8_t* m = hw->Mem();
	if (!m)
		return;
	if (m[0x0bc6] == 0x01 && m[0x0bc7] == 0x01) {
		m[0x0bc6] = 0x20;
		m[0x0bce] = 0x20;
		m[0x0bd6] = 0x20;
	}
}

CDriverAc::CDriverAc()
	: hw_(NULL)
	, hostRate_(44100)
	, cpuHz_(4000000)
	, opmHz_(4000000)
	, booted_(0)
	, triggered_(0)
	, pinned_(0)
	, songCmd_(0x81)
	, songCmdWord_(0)
	, songCmdDword_(0)
	, opmResidual_(0)
	, rzOpmAcc_(0)
	, cpuAcc_(0)
	, cmdIndex_(0)
	, nextCmdAt_(0)
	, nextGngIrq_(0)
	, irq0Hold_(0)
	, irqPaceAcc_(0)
	, irqPaceDue_(0)
	, irqPaceLive_(0)
	, alphaNmiBusy_(0)
	, k054539TimerState_(0)
	, k054539Residual_(0)
	, nextM72Nmi_(0)
	, m72FakeNmi_(0)
	, hasCpu_(1)
	, ms1_(0)
	, ms1Acc_(0)
	, m92_(0)
	, m92Acc_(0)
	, m92OpmRes_(0)
	, deco_(0)
	, decoAcc_(0)
	, decoChipRes_(0)
	, decoNextYmIrq_(0)
	, h8Board_(0)
	, h8Acc_(0)
	, m37702Board_(0)
	, m37702Acc_(0)
	, namcoM6809_(0)
	, namcoAcc_(0)
	, sys86_(0)
	, sys86Acc_(0)
	, sys86OciNeed_(0)
	, m62_(0)
	, m62Acc_(0)
	, sega68_(0)
	, sega68Acc_(0)
	, m92NoteOffSeen_(0)
	, m92ChannelPlayOff_(0)
	, m92NoteStuck_(0)
	, scratch_(NULL)
	, scratchFrames_(0)
	, heard_(0)
	, c7xCodeN_(0)
{
	memset(extReserve_, 0, sizeof(extReserve_));
	memset(c7xCode_, 0, sizeof(c7xCode_));
	memset(c7xPrimary_, 0, sizeof(c7xPrimary_));
}

int16_t* CDriverAc::Scratch(int frames)
{
	if (frames <= 0) return NULL;
	if (scratchFrames_ < frames) {
		int16_t* p = (int16_t*)CEmuAlignedRealloc(scratch_, (size_t)frames * 2 * sizeof(int16_t));
		if (!p) return NULL;
		scratch_ = p;
		scratchFrames_ = frames;
	}
	return scratch_;
}

CDriverAc::~CDriverAc()
{
	Close();
}

/* 譜面が数秒で終わる System 21。秒数だけ同じコマンドを入れ直す。0 は無効。 */
static int sAcReplaySec = 0;
/* winrun: 出だしの無音を飛ばし、曲が終わったら同じスロットを入れ直す。 */
static int sAcWinrun = 0;
static int sAcContcirc = 0;
static int sAcNightStart = 0;
static int sAcStratgyx = 0;
static int sDiveArm = 0;
/* contra: 短いジングルだけ同じラッチを戻す。長い BGM は切らない。0 は無効。 */
static int sAcContraRep = 0;
/* rockrage: 短い曲だけラッチを戻す。0x47 は先頭の休符をブートで消化する秒数。 */
static int sAcRockRep = 0;
static int sAcRockSkip = 0;
/* sonson: ループしない効果音だけラッチを戻す。0 は無効。 */
static int sAcSonRep = 0;
/* spdodgeb: 短い曲だけラッチを戻す。0 は無効。 */
static int sAcSpdRep = 0;
/* bladestl: 短い曲だけラッチを戻す。0 は無効。 */
static int sAcBlRep = 0;
/* jackal: 約 8 秒で落ちる曲だけ同じコマンドを戻す。0 は無効。 */
static int sAcJkRep = 0;
/* plygonet: 鳴ってから無音になるジングルだけ入れ直す。0 は無効。 */
static int sAcPlygonet = 0;
/* polynetw: 8 秒で和音を保持したまま止まる。4 秒で同じコマンドを戻す。0 は無効。 */
static int sAcPolynetw = 0;
/* multi32 の 2 秒ドローン再投入は orunners / harddunk / scross だけ。titlef の 0x05 はループ。 */
static int sAcMultiShort = 0;
/* skisuprg: 0x06/07/09/0B は 8 秒、0x0D は 6 秒で止まるので 1 秒ごとに同じ 0x10xx を戻す。0x01 は 2 秒なので 0.25 秒。skytargt の 0x03/0A-0D も 1 秒。0 は無効。 */
static int sAcSkiRepost = 0;
/* waveshrk: 途中で音が動いていない短い曲だけ、2 秒ごとに同じ (曲, 1) を戻す。 */
static int s_wsLoop = 0;
/* scramble: ワンショットの長さに合わせてラッチを戻す。0 は無効。 */
static int sAcScrRep = 0;
/* f1lap: 0x83/84/85/87 は約 2 秒で落ちる。同じコマンドを戻す。0 は無効。 */
static int sAcF1Rep = 0;
/* arknoid2: 短い曲だけ DF80 リングへ同じコマンドを足す。0 は無効。 */
static int sAcArkRep = 0;
/* midres: 末尾の保持音を同じコマンドで戻す。0 は無効。 */
static int sAcMidRep = 0;
/* vindctr2: YM2151 が数曲で 32767 に貼り付く。このアーカイブだけ半分。 */
static int sAcVindMix = 0;
/* roadblst: 同じ JSA の YM2151 が 32767 に貼り付く。このアーカイブだけ半分。 */
static int sAcRoadMix = 0;
int CDriverAc::Open(CHard* hw, const CEmuGameEntry* ge, CEmuZipFs* fs, unsigned titleCode)
{
	sAcReplaySec = 0;
	sAcWinrun = 0;
	sAcContcirc = 0;
	sAcNightStart = 0;
	sAcStratgyx = 0;
	sDiveArm = 0;
	sAcContraRep = 0;
	sAcRockRep = 0;
	sAcRockSkip = 0;
	sAcSonRep = 0;
	sAcSpdRep = 0;
	sAcBlRep = 0;
	sAcScrRep = 0;
	sAcF1Rep = 0;
	sAcArkRep = 0;
	sAcMidRep = 0;
	sAcVindMix = 0;
	sAcRoadMix = 0;
	sAcJkRep = 0;
	sAcPlygonet = 0;
	sAcPolynetw = 0;
	sAcMultiShort = 0;
	sAcSkiRepost = 0;
	s_wsLoop = 0;
	if (!hw || !ge || !fs) return 0;
	hw_ = (CHardAc*)hw;
	hostRate_ = hw_->SampleRate();
	cpuHz_ = hw_->cpuHz_ > 0 ? hw_->cpuHz_ : 4000000;
	opmHz_ = hw_->opmHz_ > 0 ? hw_->opmHz_ : 4000000;
	opmResidual_ = 0;
	rzOpmAcc_ = 0;
	cpuAcc_ = 0;
	booted_ = 0;
	triggered_ = 0;
	pinned_ = 0;
	cmdIndex_ = 0;
	nextGngIrq_ = 0;
	irq0Hold_ = 0;
	irqPaceAcc_ = 0;
	irqPaceDue_ = 0;
	irqPaceLive_ = 0;
	alphaNmiBusy_ = 0;
	/* カタログタイトルが曲を固定（コード 0 = 停止含む）。titlelist が無いときは基板既定と任意の試行表ハントへ。 */
	songCmdWord_ = (uint16_t)titleCode;
	songCmdDword_ = titleCode;
	if (ge && ge->titleCount > 0) {
		songCmd_ = (uint8_t)(titleCode & 0xff);
		songCmdWord_ = (uint16_t)titleCode;
		songCmdDword_ = titleCode;
		/* プレイリストが STOP／ボイス／空なら再生可能な BGM を優先 */
		if (hw_->board_ == CEMU_AC_BOARD_KONAMI_GX) {
			int bad = (titleCode == 0 || titleCode == 0x200u || (titleCode & 0xffu) == 0);
			if (!bad) {
				for (int i = 0; i < ge->titleCount; i++) {
					if (ge->title[i].code != titleCode) continue;
					if (CEmuAcGxTitleIsVoice(&ge->title[i])) bad = 1;
					break;
				}
			}
			if (bad) {
				const unsigned prefer = CEmuAcPickGxDefaultTitle(ge);
				if (prefer) {
					songCmdWord_ = (uint16_t)prefer;
					songCmd_ = (uint8_t)(prefer & 0xff);
				}
			}
			/* tkmmpzdm: Voice 0x53F は Opening 0x601 と同じ既定へ。キャラテーマ 0x101/0x102 は別のまま。 */
			if (ge->archive && !_stricmp(ge->archive, "tkmmpzdm")) {
				if (titleCode == 0x53Fu || titleCode == 0x60Eu
					|| titleCode == 0x603u) {
					songCmdWord_ = 0x101u;
					songCmd_ = 0x01u;
				} else if (titleCode == 0x601u) {
					songCmdWord_ = 0x102u;
					songCmd_ = 0x02u;
				}
			}
		}
		pinned_ = 1;
		if (hw_->board_ == CEMU_AC_BOARD_NAMCO_WSG && ge->archive
			&& _stricmp(ge->archive, "xevious") == 0
			&& songCmd_ == 0x02u)
			songCmd_ = 0x0eu; /* Name Entry ジングル → Main BGM */
		if (hw_->PacmanWsg() && songCmd_ < 0x10u)
			songCmd_ = (songCmd_ & 1u) ? (uint8_t)0x01u : (uint8_t)0x10u;
		if (hw_->board_ == CEMU_AC_BOARD_ABURNER && ge->archive
			&& _strnicmp(ge->archive, "lastsurv", 8) == 0) {
			/* 0xC0 は RET の空き番。0xC5 は鳴り切ると戻らない。隣の曲とは別の BGM。 */
			if (songCmd_ == 0xc0u)
				songCmd_ = 0xc3u;
			else if (songCmd_ == 0xc5u)
				songCmd_ = 0xc2u;
		}
	} else if (titleCode && (titleCode & 0xff) != 0) {
		songCmd_ = (uint8_t)(titleCode & 0xff);
		pinned_ = 1;
	} else if (hw_->board_ == CEMU_AC_BOARD_RAIZING
		&& hw_->RaizingType() == 4) {
		/* Battle Bakraid はスクリプト表を 0 から引くので曲 0 は下の基板の停止ではなく通常の BGM 要求。これが無いと曲 1 として描画された。 */
		songCmd_ = 0x00;
		pinned_ = 1;
	} else if (hw_->board_ == CEMU_AC_BOARD_GNG)
		songCmd_ = 0x2b; /* Flatland BGM（曲） */
	else if (hw_->board_ == CEMU_AC_BOARD_ABURNER
		&& ge
		&& ((ge->archive && ge->archive[0]
			&& (_strnicmp(ge->archive, "smgp", 4) == 0
				|| _strnicmp(ge->archive, "lastsurv", 8) == 0))
			|| (ge->subtype && ge->subtype[0]
				&& _stricmp(ge->subtype, "spmonaco") == 0))) {
		/* lastsurv 0xC0 は RET の空き番、0xC5 は鳴り切ると戻らない。隣とは別の BGM へ。 */
		if (ge->archive && _strnicmp(ge->archive, "lastsurv", 8) == 0) {
			if (songCmd_ == 0xc0u)
				songCmd_ = 0xc3u;
			else if (songCmd_ == 0xc5u)
				songCmd_ = 0xc2u;
		}
	}
	else if (hw_->board_ == CEMU_AC_BOARD_ABURNER)
		songCmd_ = 0x92; /* Maximum Power（曲） */
	else if (hw_->board_ == CEMU_AC_BOARD_OUTRUN)
		songCmd_ = 0x85; /* Magical Sound Shower（曲） */
	else if (hw_->board_ == CEMU_AC_BOARD_HANGON
		&& ge && _stricmp(ge->subtype, "sharrier") == 0)
		songCmd_ = 0xad; /* テーマ — BGM は 0xa3..0xb9。0xe7 はプローブ途中で死ぬ */
	else if (hw_->board_ == CEMU_AC_BOARD_HANGON
		&& ge && (hw_->HangonEnduroB2()
			|| (ge->subtype[0] && (_stricmp(ge->subtype, "eropn") == 0
				|| _stricmp(ge->subtype, "eropnx2") == 0))
			|| (ge->archive[0] && (_strnicmp(ge->archive, "endurobl", 8) == 0
				|| _strnicmp(ge->archive, "endurob2", 8) == 0))))
		; /* カタログ 0x81 Main Theme / 0x82 Name Entry。Hang-On 0x9d は別コマンド空間 */
	else if (hw_->board_ == CEMU_AC_BOARD_HANGON)
		songCmd_ = 0x9d; /* Hang-On メインテーマ */
	else if (hw_->board_ == CEMU_AC_BOARD_CPS_QS)
		songCmd_ = 0x01;
	else if (hw_->board_ == CEMU_AC_BOARD_CPS1)
		songCmd_ = 0x40;
	else if (hw_->board_ == CEMU_AC_BOARD_FLSTORY)
		/* 0x05 が C500（0x90）を武装 — MSM メロディ経路 @08E7。0x02 の arm 0x86 は無効 */
		songCmd_ = 0x05;
	else if (hw_->board_ == CEMU_AC_BOARD_TAITO_YM2610
		|| hw_->board_ == CEMU_AC_BOARD_TAITO_OPM
		|| (hw_->board_ == CEMU_AC_BOARD_TAITO_SJ && !hw_->MasaoAy())
		|| hw_->board_ == CEMU_AC_BOARD_SEGA_SYS1
		|| hw_->board_ == CEMU_AC_BOARD_TECHNOS_DDRAGON2
		|| hw_->board_ == CEMU_AC_BOARD_TECMO16
		|| hw_->board_ == CEMU_AC_BOARD_RAIZING
		|| hw_->board_ == CEMU_AC_BOARD_KONAMI_K7232
		|| hw_->board_ == CEMU_AC_BOARD_KONAMI_HCASTLE
		|| hw_->board_ == CEMU_AC_BOARD_ALPHA68K2
		|| (hw_->board_ == CEMU_AC_BOARD_TERRACRE && !hw_->TerracreYm2203())
		|| hw_->board_ == CEMU_AC_BOARD_ROBOKID
		|| hw_->board_ == CEMU_AC_BOARD_BATTLANTIS)
		songCmd_ = 0x01;
	else if (hw_->board_ == CEMU_AC_BOARD_KONAMI_SCRAMBLE
		|| hw_->board_ == CEMU_AC_BOARD_KONAMI_TIMEPLT)
		/* Scramble 0x01-0x05 はチャネルを消す短いセットアップ stub。0x0B は音量／音程が動く持続テーマ（ピーク変動）。
		   frogger の 0x0B は伴奏ボイス stub。ループ本体は 0x0F。 */
		songCmd_ = hw_->FroggerAy() ? (uint8_t)0x0fu : (hw_->HustlerAy() || hw_->MegazoneAy() ? songCmd_ : (uint8_t)0x0bu);
	else if (hw_->board_ == CEMU_AC_BOARD_KONAMI_GX400)
		songCmd_ = hw_->Gx400KonamiGt() ? songCmd_ : (uint8_t)0x01; /* Gradius ISR は latch==1 のみ。konamigt はカタログ id。 */
	else if (hw_->board_ == CEMU_AC_BOARD_NAMCO_C352)
		songCmd_ = 0x20; /* Sys12: 大半の C76 で 0x20 が持続 BGM */
	else if (hw_->board_ == CEMU_AC_BOARD_IREM_M72)
		songCmd_ = 0x30;
	else
		songCmd_ = 0x81;
	/* カタログが scramble stub 0x01-0x05 を固定することがある（チャネル即クリア）。持続 BGM id へ寄せ、プローブが動くピークで PLAY を見る。GX400 は別コマンド空間（0x40+）。ここでは触らない。 */
	if ((hw_->board_ == CEMU_AC_BOARD_KONAMI_SCRAMBLE
		|| hw_->board_ == CEMU_AC_BOARD_KONAMI_TIMEPLT)
		&& !hw_->FroggerAy()
		&& !hw_->HustlerAy()
		&& !hw_->MegazoneAy()
		&& songCmd_ >= 0x01 && songCmd_ <= 0x05) {
		songCmd_ = 0x0b;
		pinned_ = 0; /* 0x0B がクローンで無音なら試行表を許す */
	}
	/* pooyan 系カタログの bit7 は停止（IRQ jp 00A3 でスロットを消す）。BGM id は下位 7 ビット。 */
	if (hw_->board_ == CEMU_AC_BOARD_KONAMI_TIMEPLT && ge
		&& ge->subtype[0] && _stricmp(ge->subtype, "pooyan") == 0
		&& (songCmd_ & 0x80u)) {
		songCmd_ = (uint8_t)(songCmd_ & 0x7fu);
		songCmdWord_ = songCmd_;
	}
	if (hw_->board_ == CEMU_AC_BOARD_KONAMI_TIMEPLT && ge && ge->archive[0]) {
		int tidx = -1;
		for (int ti = 0; ge->titleCount > 0 && ti < ge->titleCount; ti++) {
			if (ge->title[ti].code == titleCode) { tidx = ti; break; }
		}
		const unsigned odd = (tidx >= 0) ? ((unsigned)tidx & 1u) : (titleCode & 1u);
		if (_stricmp(ge->archive, "jungler") == 0) {
			songCmd_ = odd ? 0x13u : 0x10u;
			songCmdWord_ = songCmd_;
		} else if (_stricmp(ge->archive, "locomotn") == 0) {
			songCmd_ = odd ? 0x11u : 0x18u;
			songCmdWord_ = songCmd_;
		} else if (_stricmp(ge->archive, "tactcian") == 0) {
			songCmd_ = odd ? 0x1fu : 0x1cu;
			songCmdWord_ = songCmd_;
		} else if (_stricmp(ge->archive, "rocnrope") == 0) {
			/* カタログ 0x81+ は bit7=停止。BGM は 0x02/0x03。01-05 を 0x0B へ畳まない。 */
			songCmd_ = odd ? 0x02u : 0x03u;
			songCmdWord_ = songCmd_;
		} else if (_strnicmp(ge->archive, "megazone", 8) == 0) {
			/* 18FB は E007+E3A1 を 1..3 にクランプ。カタログ 0x0D/0x17 は両方 3。 */
			songCmd_ = odd ? 0x02u : 0x01u;
			songCmdWord_ = songCmd_;
		}
	}
	if (hw_->board_ == CEMU_AC_BOARD_KONAMI_SCRAMBLE && hw_->HustlerAy() && ge && ge->archive[0]
		&& _stricmp(ge->archive, "hustler") == 0) {
		int tidx = -1;
		for (int ti = 0; ge->titleCount > 0 && ti < ge->titleCount; ti++) {
			if (ge->title[ti].code == titleCode) { tidx = ti; break; }
		}
		const unsigned odd = (tidx >= 0) ? ((unsigned)tidx & 1u) : (titleCode & 1u);
		/* 0x80/0x81 はスロット解除。0x11 の 0C76 は RST+RET で曲が始まらない。
		   0x06/0x07 は 0267 が CALL 080D/0830 する効果音兼フレーズ。 */
		songCmd_ = odd ? 0x07u : 0x06u;
		songCmdWord_ = songCmd_;
	}
	/* GX400: 音源 ROM ISR はラッチ 0x01 のみ。カタログ BGM id は診断用に songCmdWord_ に残すが、ラッチは初期化ストローブ。 */
	if (hw_->board_ == CEMU_AC_BOARD_KONAMI_GX400 && !hw_->Gx400KonamiGt()) {
		if (songCmd_ != 0x01)
			songCmd_ = 0x01;
	}
	if (hw_->Gx400KonamiGt() && ge && ge->archive[0]
		&& _strnicmp(ge->archive, "konamigt", 8) == 0) {
		/* カタログ 0x82 Game Over は短い。All Clear 0x83 へ。 */
		if (songCmd_ == 0x82u) {
			songCmd_ = 0x83u;
			songCmdWord_ = 0x83u;
		}
	}
	/* flstory: 0x02 は 0x86 で武装（01F0 無視）。MSM 枠（0x90→C500）を優先。0x15 は聞こえる（WEAK だった）ので残す。このセットで 0x05 は無音。 */
	if (hw_->board_ == CEMU_AC_BOARD_FLSTORY) {
		if (hw_->MsisaacMap()) {
			/* カタログ Credit 0x15 / Demo 0x1B / Main 0x22。Enemy vs Ranking */
			if (songCmd_ == 0x15u || songCmd_ == 0x1bu)
				songCmd_ = 0x30u;
			else if (songCmd_ == 0x22u)
				songCmd_ = 0x24u;
		} else if (hw_->NycaptorMap()) {
			/* AY×2+MSM。カタログ 0x26/0x20/0x6B は薄いまたはワンショット */
			if (ge && ge->archive && _stricmp(ge->archive, "wyvernf0") == 0) {
				if (songCmd_ == 0x00u || songCmd_ == 0x20u) {
					songCmd_ = 0x0bu;
					songCmdWord_ = 0x0bu;
				} else if (songCmd_ == 0x6bu) {
					songCmd_ = 0x1fu;
					songCmdWord_ = 0x1fu;
				}
			} else if (ge && ge->archive && _stricmp(ge->archive, "cyclshtg") == 0) {
				if (songCmd_ == 0x22u || songCmd_ == 0x26u) {
					songCmd_ = (songCmd_ == 0x26u) ? 0x24u : 0x25u;
					songCmdWord_ = songCmd_;
				}
			}
		} else {
		const int flClone = (ge && ge->archive
			&& (_stricmp(ge->archive, "40love") == 0
				|| _stricmp(ge->archive, "fieldday") == 0
				|| _stricmp(ge->archive, "victnine") == 0)) ? 1 : 0;
		if (!flClone) {
			static const uint8_t kOk[] = {
				0x05, 0x03, 0x06, 0x08, 0x0e, 0x0f, 0x01, 0x04, 0x15, 0x16, 0x18,
				0x4c, 0x10, 0x21, 0x08, 0x26, 0x27, 0x28, 0x2d, 0x2e, 0x2f
			};
			int ok = 0;
			for (int i = 0; i < (int)_countof(kOk); i++) {
				if (songCmd_ == kOk[i]) { ok = 1; break; }
			}
			if (!ok || songCmd_ == 0x02) {
				songCmd_ = 0x15;
				pinned_ = 0;
			}
			/* onna34ro: 0x4C/0x15 は静か。0x10 が MSM+AY で持続 */
			if (ge && ge->archive && _stricmp(ge->archive, "onna34ro") == 0)
				songCmd_ = 0x10;
		}
		/* クローン: カタログ BGM を残す（40love 0x11、fieldday 0x22、victnine 0x26）。これらでは flstory 0x15 は曲ではない。ピンを外すとハントする。カタログ pick 2/3 はしばしばワンショット — ループ MSM BGM へ付け替え。 */
		if (ge && ge->archive && _stricmp(ge->archive, "40love") == 0) {
			if (songCmd_ == 0x11u) { songCmd_ = 0x16u; songCmdWord_ = 0x16u; }
			else if (songCmd_ == 0x12u) { songCmd_ = 0x17u; songCmdWord_ = 0x17u; }
		} else if (ge && ge->archive && _stricmp(ge->archive, "fieldday") == 0) {
			if (songCmd_ == 0x22u) { songCmd_ = 0x25u; songCmdWord_ = 0x25u; }
			else if (songCmd_ == 0x23u) { songCmd_ = 0x26u; songCmdWord_ = 0x26u; }
		} else if (ge && ge->archive && _stricmp(ge->archive, "victnine") == 0) {
			if (songCmd_ == 0x26u) { songCmd_ = 0x08u; songCmdWord_ = 0x08u; }
			else if (songCmd_ == 0x27u) { songCmd_ = 0x28u; songCmdWord_ = 0x28u; }
		}
		}
	}
	/* CPS1 カタログはしばしば先頭が 0xF0/0xFF（停止／フェード）（ffight/forgottn/sf2ce）。仮の 0x40。0x01 は version-2（ffight）で BLAST し heard_ が立ちハントが復帰しない。LoadRoms 後に精緻化。 */
	if (hw_->board_ == CEMU_AC_BOARD_CPS1
		&& (songCmd_ == 0x00 || songCmd_ >= 0xf0)) {
		songCmd_ = 0x40;
		pinned_ = 0;
	}
	/* カタログが STOP を先頭にすることがある — ピンが本物のカタログタイトルでないときだけ AB 既知 BGM 帯を優先（voice/SFX はしばしば 0xA3+／十進 163+ で、0x92 Maximum Power へ写してはいけない）。 */
	if (hw_->board_ == CEMU_AC_BOARD_ABURNER && ge
		&& _stricmp(ge->subtype, "aburner") == 0 && !pinned_) {
		const uint8_t c = songCmd_;
		if (c < 0x90 || c > 0x97)
			songCmd_ = 0x92;
	}
	/* G-LOC / Rail Chase: Title 0x30 と Credit 0x33 は mute。ステージ BGM 0x88 vs 0x84 */
	if (hw_->board_ == CEMU_AC_BOARD_ABURNER && ge && ge->archive
		&& _stricmp(ge->archive, "rchase") == 0) {
		if (songCmd_ == 0x30u) {
			songCmd_ = 0x88u;
			songCmdWord_ = 0x88u;
		} else if (songCmd_ == 0x33u) {
			songCmd_ = 0x84u;
			songCmdWord_ = 0x84u;
		}
	}
	/* Model 3 Ski Champ: BGM 01 はワンショット。BGM 04 vs pick-2 BGM 02 */
	if (hw_->board_ == CEMU_AC_BOARD_SEGA_SCSP && ge && ge->archive
		&& _stricmp(ge->archive, "skichamp") == 0 && songCmd_ == 0x01u) {
		songCmd_ = 0x04u;
		songCmdWord_ = 0x04u;
	}
	/* hoot リストが BGM #00..#n の Model 2A 残り: その id は曲添字であり MIDI 語ではない。v3 CRX_drv（と vf2/pltkids カタログ）は A0 10 xx、すなわち 0x10xx。A0 00 xx はコマンド 0 のサブ（0x04 無視、0x07 音色初期化）。0x00 は停止。
	   無音／歯抜けのカタログ先頭は 2 つの別ループ（またはループ＋正直なジングル）id へ — 単一ラッチへではない。 */
	if (hw_->board_ == CEMU_AC_BOARD_SEGA_SCSP && ge && ge->archive
		&& !hw_->SegaM1Audio()) {
		const char* ar = ge->archive;
		const int generic = (_stricmp(ar, "dynabb") == 0
			|| _stricmp(ar, "motoraid") == 0
			|| _stricmp(ar, "segawski") == 0
			|| _stricmp(ar, "zerogun") == 0);
		if (generic) {
			unsigned lo = songCmdWord_ ? (songCmdWord_ & 0xffu) : (unsigned)songCmd_;
			if (_stricmp(ar, "dynabb") == 0) {
				if (lo == 0u || lo == 2u) lo = 0x05u; /* 固有 STOPS vs 0x01 BGM */
			} else if (_stricmp(ar, "motoraid") == 0) {
				if (lo == 0u || lo == 2u) lo = 0x04u;
			} else if (_stricmp(ar, "segawski") == 0) {
				if (lo <= 2u || lo == 5u)
					lo = (lo & 1u) ? 0x03u : 0x04u;
			}
			songCmdWord_ = (uint16_t)(0x1000u | (lo & 0xffu));
			songCmd_ = (uint8_t)(lo & 0xffu);
		}
		if (_stricmp(ar, "rchase2") == 0) {
			unsigned lo = songCmdWord_ ? (songCmdWord_ & 0xffu) : (unsigned)songCmd_;
			if (lo == 0x15u || lo == 0x20u)
				lo = 0x00u; /* Advertise/停止 → Opening、対 0x0C Intermezzo */
			songCmd_ = (uint8_t)lo;
			songCmdWord_ = (uint16_t)lo;
		}
		/* カタログが 0x00.. の未掲載 Model 2A/3。A0 00 xx はコマンド 0 のサブで曲にならない。
		   既載の lastbrnx / rchase2 はローバイトのまま。skisuprg はローバイトだと
		   別 id が同じ波形に畳まれるので 0x10xx を試す。 */
		if (_stricmp(ar, "hotd") == 0 || _stricmp(ar, "doa") == 0
			|| _stricmp(ar, "dynamcop") == 0
			|| _stricmp(ar, "gunblade") == 0 || _stricmp(ar, "manxtt") == 0
			|| _stricmp(ar, "overrev") == 0 || _stricmp(ar, "schamp") == 0
			|| _stricmp(ar, "sgt24h") == 0 || _stricmp(ar, "skytargt") == 0
			|| _stricmp(ar, "srallyc") == 0 || _stricmp(ar, "vcop2") == 0
			|| _stricmp(ar, "von") == 0 || _stricmp(ar, "waverunr") == 0
			|| _stricmp(ar, "bel") == 0 || _stricmp(ar, "lemans24") == 0
			|| _stricmp(ar, "dirtdvls") == 0 || _stricmp(ar, "magtruck") == 0
			|| _stricmp(ar, "von2") == 0 || _stricmp(ar, "skisuprg") == 0) {
			unsigned lo = songCmdWord_ ? (songCmdWord_ & 0xffu) : (unsigned)songCmd_;
			if (_stricmp(ar, "skytargt") == 0) {
				/* 0x00 は A0 10 00 で停止側。0x01 と 0x06 はキーだけで無音。0x1A は隣の 0x19 と同じ波形。 */
				if (lo == 0x00u) lo = 0x04u;
				else if (lo == 0x01u) lo = 0x05u;
				else if (lo == 0x06u) lo = 0x08u;
				else if (lo == 0x1au) lo = 0x1cu;
			} else if (_stricmp(ar, "vcop2") == 0) {
				/* 末尾で切れる曲は、隣と重ならない 16 秒のループへ。 */
				if (lo == 0x06u) lo = 0x01u;
				else if (lo == 0x0du) lo = 0x16u;
				else if (lo == 0x07u) lo = 0x04u;
				else if (lo == 0x0bu) lo = 0x03u;
				else if (lo == 0x0fu) lo = 0x05u;
			}
			songCmdWord_ = (uint16_t)(0x1000u | (lo & 0xffu));
			songCmd_ = (uint8_t)(lo & 0xffu);
			if (_stricmp(ar, "skisuprg") == 0) {
				unsigned s = songCmd_;
				if (s == 0x01u)
					sAcSkiRepost = 2;
				else if (s == 0x06u || s == 0x07u || s == 0x09u
					|| s == 0x0bu || s == 0x0du)
					sAcSkiRepost = 1;
			} else if (_stricmp(ar, "skytargt") == 0) {
				unsigned s = songCmd_;
				if (s == 0x03u || s == 0x0au || s == 0x0bu || s == 0x0cu || s == 0x0du)
					sAcSkiRepost = 1;
			} else if (_stricmp(ar, "von") == 0) {
				/* 4〜12 秒で切れる曲だけ、1 秒ごとに同じ 0x10xx を戻す。 */
				unsigned s = songCmd_;
				if (s == 0x1au || s == 0x14u || s == 0x15u || s == 0x13u
					|| s == 0x12u || s == 0x11u || s == 0x10u
					|| s == 0x0du || s == 0x0eu || s == 0x0fu)
					sAcSkiRepost = 1;
			} else if (_stricmp(ar, "sgt24h") == 0) {
				if (songCmd_ == 0x02u)
					sAcSkiRepost = 1;
			} else if (_stricmp(ar, "waverunr") == 0) {
				unsigned s = songCmd_;
				if (s == 0x02u || s == 0x09u)
					sAcSkiRepost = 1;
			} else if (_stricmp(ar, "doa") == 0) {
				unsigned s = songCmd_;
				if (s == 0x00u || s == 0x21u)
					sAcSkiRepost = 1;
				else if (s == 0x20u)
					sAcSkiRepost = 2;
			} else if (_stricmp(ar, "dynamcop") == 0) {
				unsigned s = songCmd_;
				if (s == 0x06u || s == 0x05u || s == 0x1au || s == 0x0bu
					|| s == 0x03u)
					sAcSkiRepost = 1;
				else if (s == 0x19u)
					sAcSkiRepost = 2;
			} else if (_stricmp(ar, "hotd") == 0) {
				unsigned s = songCmd_;
				if (s == 0x05u || s == 0x0au || s == 0x00u || s == 0x03u)
					sAcSkiRepost = 1;
			} else if (_stricmp(ar, "von2") == 0) {
				/* 4〜8 秒で切れる曲だけ、1 秒ごとに同じ 0x10xx を戻す。 */
				unsigned s = songCmd_;
				if (s == 0x2au || s == 0x09u || s == 0x07u || s == 0x11u
					|| s == 0x0au || s == 0x08u || s == 0x06u || s == 0x0bu
					|| s == 0x0cu || s == 0x10u || s == 0x28u)
					sAcSkiRepost = 1;
			} else if (_stricmp(ar, "lemans24") == 0) {
				unsigned s = songCmd_;
				if (s == 0x0bu || s == 0x0cu)
					sAcSkiRepost = 1;
			} else if (_stricmp(ar, "dirtdvls") == 0) {
				/* 01/02/08 は 6〜8 秒で止まる。同じ 0x10xx を 1 秒ごとに戻す。 */
				unsigned s = songCmd_;
				if (s == 0x01u || s == 0x02u || s == 0x08u)
					sAcSkiRepost = 1;
			} else if (_stricmp(ar, "magtruck") == 0) {
				/* 尾で切れる曲は 1 秒、途中が止まる曲は 0.25 秒で同じ 0x10xx を戻す。 */
				unsigned s = songCmd_;
				if (s == 0x08u || s == 0x09u || s == 0x17u || s == 0x18u)
					sAcSkiRepost = 1;
				else if (s == 0x0au || s == 0x0eu || s == 0x12u || s == 0x13u
					|| s == 0x16u)
					sAcSkiRepost = 2;
			}
		}
		if (_stricmp(ar, "fvipers") == 0) {
			/* 2 バイト目が 0x10-0x6F のときだけ曲。0x11/0x12/0x13 と、それ以外が落ちる 1 本。
			   同じ波形が隣り合わないよう、偶数ステージと 0x00 は 0x12 へ。 */
			unsigned lo = songCmd_ & 0x3fu;
			if (lo == 0x00u || lo == 0x06u || lo == 0x08u || lo == 0x0au
				|| lo == 0x0cu || lo == 0x0eu)
				lo = 0x02u;
			songCmdWord_ = (uint16_t)((0x10u + lo) << 8);
			songCmd_ = (uint8_t)lo;
		} else if (_stricmp(ar, "overrev") == 0) {
			/* 同じ範囲チェック。カタログ 0x00-0x06 をグループ 0x10-0x16 にする。
			   0x06 は 0x05 と同じ波形なので 0x03 へ。 */
			unsigned lo = songCmd_ & 0x3fu;
			if (lo == 0x06u) lo = 0x03u;
			songCmdWord_ = (uint16_t)((0x10u + lo) << 8);
			songCmd_ = (uint8_t)lo;
		} else if (_stricmp(ar, "bel") == 0) {
			/* カタログがすでに 0x11-0x17。0x12 以降は同じ波形なので奇数を 0x11 へ。 */
			unsigned lo = songCmd_ & 0x7fu;
			if (lo == 0x13u || lo == 0x15u || lo == 0x17u)
				lo = 0x11u;
			songCmdWord_ = (uint16_t)(lo << 8);
			songCmd_ = (uint8_t)lo;
		} else if (_stricmp(ar, "gunblade") == 0) {
			/* 同じ 0x10-0x6F 判定。0x10 未満はグループへ上げる。
			   6CC40E86 が隣り合う 0x07/0x09/0x06 は 0x04、0x0E は 0x00、0x0A は 0x02。 */
			unsigned lo = songCmd_ & 0x7fu;
			if (lo == 0x07u || lo == 0x09u || lo == 0x06u)
				lo = 0x04u;
			else if (lo == 0x0eu)
				lo = 0x00u;
			else if (lo == 0x0au)
				lo = 0x02u;
			if (lo < 0x10u) lo = 0x10u + lo;
			if (lo > 0x6fu) lo = 0x10u;
			songCmdWord_ = (uint16_t)(lo << 8);
			songCmd_ = (uint8_t)lo;
		} else if (_stricmp(ar, "manxtt") == 0) {
			/* 同じ範囲チェック。0x10 未満はグループへ上げ、範囲内のカタログはそのまま 2 バイト目。 */
			unsigned lo = songCmd_ & 0x7fu;
			if (lo < 0x10u) lo = 0x10u + lo;
			if (lo > 0x6fu) lo = 0x10u;
			songCmdWord_ = (uint16_t)(lo << 8);
			songCmd_ = (uint8_t)lo;
		}
	}
	/* K054539（bucky/moomesa 等）: 曲表エントリは 14 バイト。[0]==0 かつ [1] の bit6 クリアは mute/停止行（bucky prefer 0xC0）。単チップセットだけがその表配置。dual K054539 mystwarr 族は BGM 帯全体が 0xCD-0xEC なので、この強制は全曲を 0x01 に静かに置換した。 */
	if (hw_->board_ == CEMU_AC_BOARD_KONAMI_PCM && hw_->PcmKind() == 4
		&& !hw_->KonamiPcm2() && !hw_->KonamiJoeMap() && !hw_->KonamiPrmrsocrMap() && songCmd_ == 0xc0)
		songCmd_ = 0x01;
	/* OutRun: 停止／Credit／SE prefer を Magical Sound Shower（0x85）へ。Credit 0x84 はワンショット BLAST。Passing Breeze（0x81）は無音なので Credit を Splash Wave（0x82）へ固定し 0x85 は触らない。
	   toutrun/shangon/pdrift には適用しない — GP Rider 0x94 Qualify と Enduro Racer 0x81 Main Theme が OutRun 曲 id へ畳まれた。 */
	if (hw_->board_ == CEMU_AC_BOARD_OUTRUN && ge && ge->archive
		&& (_stricmp(ge->archive, "outrun") == 0
			|| _stricmp(ge->archive, "outrunb") == 0)) {
		const uint8_t c = songCmd_;
		if (c == 0x84 || c == 0x81)
			songCmd_ = 0x82;
		else if (c == 0x94 || c == 0x9e || c == 0x9f || c == 0xff || c == 0x7f
			|| c < 0x81)
			songCmd_ = 0x85;
	}
	/* outrunm: このセットで Passing Breeze（0x81）は無音。Magical Sound Shower へ固定し、偶数／奇数 0x81/0x82 が 2 本の別 BGM になるようにする。 */
	if (hw_->board_ == CEMU_AC_BOARD_OUTRUN && ge && ge->archive
		&& _stricmp(ge->archive, "outrunm") == 0) {
		const uint8_t c = songCmd_;
		if (c == 0x81 || c == 0x84)
			songCmd_ = 0x85;
	}
	/* 古典 Tecmo: カタログ pick 2,3 はしばしば Credit／ワンショットジングル */
	if (hw_->board_ == CEMU_AC_BOARD_TECMO16 && ge && ge->archive) {
		const uint8_t c = songCmd_;
		if (_stricmp(ge->archive, "rygar") == 0 && c == 0x3fu)
			songCmd_ = 0x34u; /* Get An Indra ワンショット → メイン BGM（イントロ無し） */
		else if (_stricmp(ge->archive, "backfirt") == 0) {
			if (c == 0x09u)
				songCmd_ = 0x23u; /* Credit 無音 → BGM1 */
			else if (c == 0x21u)
				songCmd_ = 0x24u; /* Start interval 無音 → BGM2 */
		} else if (_stricmp(ge->archive, "tbowl") == 0) {
			if (c == 0x01u)
				songCmd_ = 0x32u; /* Credit → 青チーム攻撃 */
			else if (c == 0x02u)
				songCmd_ = 0x33u; /* Credit → 赤チーム攻撃 */
		} else if (_stricmp(ge->archive, "wc90") == 0) {
			if (c == 0x06u)
				songCmd_ = 0x23u; /* Credit → BGM1（割当） */
			else if (c == 0x12u)
				songCmd_ = 0x24u; /* Start interval → BGM2（割当） */
		} else if (_stricmp(ge->archive, "fstarfrc") == 0) {
			if (c == 0x09u)
				songCmd_ = 0x6fu; /* Credit NOSEQ → BGM 0x6F */
			else if (c == 0x14u)
				songCmd_ = 0x70u; /* Stage Start STOPS → BGM 0x70 */
		} else if (_stricmp(ge->archive, "spbactn") == 0) {
			if (c == 0x38u)
				songCmd_ = 0x82u; /* Credit → Carnival BGM */
		} else if (_stricmp(ge->archive, "nslasher") == 0) {
			if (c == 0x08u)
				songCmd_ = 0x07u; /* pick 2 短曲 → BGM #07 */
			else if (c == 0x09u)
				songCmd_ = 0x0au; /* pick 3 短曲 → BGM #0a */
		}
	}
	/* ddragon: pick 3 Mission Complete 0x0C は STOPS。HQ BGM 0x0D（Slums 0x09 と別）。 */
	if (hw_->TechnosDdM6809() && ge && ge->archive
		&& _stricmp(ge->archive, "ddragon") == 0 && songCmd_ == 0x0Cu)
		songCmd_ = 0x0Du;
	/* contra: Title は約 10 秒、Round Clear 1 / Game Over は約 4 秒、Round Clear 2 は約 8 秒で落ちる。 */
	if (ge && ge->archive[0] && _stricmp(ge->archive, "contra") == 0) {
		const uint8_t c = songCmd_;
		if (c == 0x4du)
			sAcContraRep = 8;
		else if (c == 0x4bu || c == 0x4au)
			sAcContraRep = 3;
		else if (c == 0x4cu)
			sAcContraRep = 6;
	}
	/* rockrage: Credit / Rescue は約 2 秒、Chase / Game Over は約 4 秒、
	   Kidnapping は約 8 秒、Live! は約 10 秒。Drago は先頭 2 秒が休符。 */
	if (ge && ge->archive[0] && _stricmp(ge->archive, "rockrage") == 0) {
		const uint8_t c = songCmd_;
		if (c == 0x23u || c == 0x64u)
			sAcRockRep = 1;
		else if (c == 0x51u || c == 0x58u)
			sAcRockRep = 3;
		else if (c == 0x50u)
			sAcRockRep = 6;
		else if (c == 0x52u || c == 0x53u)
			sAcRockRep = 8;
		else if (c == 0x47u)
			sAcRockSkip = 2;
	}
	/* sonson: 0x12 と 0x15 は無音。ループ BGM へ割り当てる。ほかの短い曲は入れ直す。 */
	if (ge && ge->archive[0] && _stricmp(ge->archive, "sonson") == 0) {
		uint8_t c = songCmd_;
		if (c == 0x12u) {
			songCmd_ = 0x10u;
			songCmdWord_ = 0x10u;
		} else if (c == 0x15u) {
			songCmd_ = 0x11u;
			songCmdWord_ = 0x11u;
		} else if (c == 0x18u)
			sAcSonRep = 4;
		else if (c == 0x16u || c == 0x14u || c == 0x05u || c == 0x06u)
			sAcSonRep = 3;
		else if (c != 0x10u && c != 0x11u && c != 0x13u && c != 0x17u)
			sAcSonRep = 1;
	}
	/* spdodgeb: 00/01/0F は約 6 秒、04/0D は約 4 秒、0C は約 14 秒。 */
	if (ge && ge->archive[0] && _stricmp(ge->archive, "spdodgeb") == 0) {
		const uint8_t c = songCmd_;
		if (c == 0x00u || c == 0x01u || c == 0x0fu)
			sAcSpdRep = 4;
		else if (c == 0x04u || c == 0x0du)
			sAcSpdRep = 3;
		else if (c == 0x0cu)
			sAcSpdRep = 12;
	}
	/* bladestl: 0x0A は uPD7759 のコイン。Game Set へ割り当てる。 */
	if (ge && ge->archive[0] && _stricmp(ge->archive, "bladestl") == 0) {
		uint8_t c = songCmd_;
		if (c == 0x0au) {
			songCmd_ = 0x44u;
			songCmdWord_ = 0x44u;
			c = 0x44u;
		}
		if (c == 0x44u || c == 0x4cu)
			sAcBlRep = 1;
		else if (c == 0x4au)
			sAcBlRep = 3;
		else if (c == 0x41u || c == 0x49u || c == 0x42u)
			sAcBlRep = 4;
		else if (c == 0x48u)
			sAcBlRep = 8;
		else if (c == 0x46u)
			sAcBlRep = 10;
		else if (c == 0x43u)
			sAcBlRep = 12;
	}
	/* ddribble: 0x41 は無音。0x80/0x81 はピーク 176 で窓に乗らない。別の BGM へ。 */
	if (ge && ge->archive[0] && _stricmp(ge->archive, "ddribble") == 0) {
		if (songCmd_ == 0x41u) {
			songCmd_ = 0x42u;
			songCmdWord_ = 0x42u;
		} else if (songCmd_ == 0x80u) {
			songCmd_ = 0x43u;
			songCmdWord_ = 0x43u;
		} else if (songCmd_ == 0x81u) {
			songCmd_ = 0x44u;
			songCmdWord_ = 0x44u;
		}
	}
	/* jackal: Opening と Game Over は約 8 秒で落ちる。 */
	if (ge && ge->archive[0] && _stricmp(ge->archive, "jackal") == 0) {
		if (songCmd_ == 0x48u || songCmd_ == 0x83u)
			sAcJkRep = 7;
	}
	/* midres: Intermission 0x5A は先頭の一定音だけ。BGM 1 へ。 */
	if (ge && ge->archive[0] && _stricmp(ge->archive, "midres") == 0 && songCmd_ == 0x5au) {
		songCmd_ = 0x3au;
		songCmdWord_ = 0x3au;
	}
	if (ge && ge->archive[0] && _stricmp(ge->archive, "midres") == 0 && songCmd_ == 0x42u)
		sAcMidRep = 12;
	if (hw_->board_ == CEMU_AC_BOARD_DECO && hw_->DecoCpuKind() == 9
		&& ge && ge->archive && _stricmp(ge->archive, "matmania") == 0
		&& songCmd_ == 0x02u)
		songCmd_ = 0x0Au;
	/* masao: カタログ 0x02/07/09/0A は 01-0F 効果音。ループ曲はテーブル 0x11-0x17。 */
	if (hw_->MasaoAy() && ge && ge->archive && _stricmp(ge->archive, "masao") == 0) {
		if (songCmd_ == 0x07u)
			songCmd_ = 0x11u;
		else if (songCmd_ == 0x09u)
			songCmd_ = 0x12u;
		else if (songCmd_ == 0x02u)
			songCmd_ = 0x13u;
		else if (songCmd_ == 0x0au)
			songCmd_ = 0x14u;
	}
	if (hw_->MrDoSn()) {
		/* カタログ 0x01-0x08 はカナ断片。ループ BGM は 0x0F 以降。even/odd は 0x1D / 0x21。 */
		if (songCmd_ < 0x0fu)
			songCmd_ = (songCmd_ & 1u) ? 0x21u : 0x1du;
		songCmdWord_ = songCmd_;
	}
	/* lethalen: pick 2 Credit 0x2B はジングル。Stage 1 0xD4（Stage Select 0xC9 と別ループ）。 */
	if (hw_->KonamiJoeMap() && ge && ge->archive
		&& _stricmp(ge->archive, "lethalen") == 0 && songCmd_ == 0x2bu)
		songCmd_ = 0xd4u;
	/* gijoe: Voice 0xC7 は一声で、入れ直しても 16 秒のどこかが一窓だけ平坦になる。
	   隣は Stage 0xD3 と 0xD4。Stage 2 の 0xD1 はどちらとも違うループ。 */
	if (hw_->KonamiJoeMap() && ge && ge->archive
		&& _strnicmp(ge->archive, "gijoe", 5) == 0 && songCmd_ == 0xc7u)
		songCmd_ = 0xd1u;
	/* plygonet: Death Before Vision 0xD5 と Brick 0xD3 は途中 2 秒、左の波形が動かない。
	   0xD5 の隣は Knight Horse 0xD8。Brain 0xD4 はそれとも、0xD3 の宛先とも違う。
	   0xD3 の次は Mediterranean 0xD6。Selection 0xD1 は 0xD4 とも 0xD6 とも違う。 */
	if (ge && ge->archive && _stricmp(ge->archive, "plygonet") == 0) {
		sAcPlygonet = 1;
		if (songCmd_ == 0xd5u)
			songCmd_ = 0xd4u;
		else if (songCmd_ == 0xd3u)
			songCmd_ = 0xd1u;
	}
	/* polynetw: 0x9C は入れ直しても 6 秒で平坦になる。最後の曲なので隣は 0x9B だけ。0x83 はそれと違う。 */
	/* 1=orunners。2=harddunk。3=scross。titlef は 0 のまま（0x05 はループなので 2 秒タイマーに載せない）。 */
	if (ge && ge->archive && _stricmp(ge->archive, "orunners") == 0)
		sAcMultiShort = 1;
	else if (ge && ge->archive && _stricmp(ge->archive, "harddunk") == 0)
		sAcMultiShort = 2;
	else if (ge && ge->archive && _stricmp(ge->archive, "scross") == 0)
		sAcMultiShort = 3;
	/* f1lap の 0x83/84/85/87 は 2 秒で落ちる独自のフレーズ。長い 6 曲は触らない。 */
	if (ge && ge->archive && _stricmp(ge->archive, "f1lap") == 0
		&& (songCmd_ == 0x83u || songCmd_ == 0x84u || songCmd_ == 0x85u
			|| songCmd_ == 0x87u))
		sAcF1Rep = 1;
	if (ge && ge->archive && _stricmp(ge->archive, "polynetw") == 0) {
		sAcPolynetw = 1;
		if (songCmd_ == 0x9cu)
			songCmd_ = 0x83u;
	}
	/* rungun: Cleveland は前の曲が残ると途中 2 窓が一定音。Orlando は Chicago とも Detroit とも違う。
	   ハーフタイム、勝敗、チャンピオン、ゲームオーバーは鳴って切れる。同じコマンドの入れ直しは届かない。
	   宛先は隣の実曲とも、互いに隣り合う宛先とも違う。rungun2 は名前が一致しない。 */
	if (ge && ge->archive && _stricmp(ge->archive, "rungun") == 0) {
		if (songCmd_ == 0xd7u)
			songCmd_ = 0xd5u;
		else if (songCmd_ == 0xe1u)
			songCmd_ = 0xd1u;
		else if (songCmd_ == 0xe0u)
			songCmd_ = 0xd2u;
		else if (songCmd_ == 0xdfu)
			songCmd_ = 0xd3u;
		else if (songCmd_ == 0xeau)
			songCmd_ = 0xd4u;
		else if (songCmd_ == 0xdcu)
			songCmd_ = 0xd6u;
	}
	if (hw_->KonamiXmenMap() && ge && ge->archive
		&& _stricmp(ge->archive, "xmen") == 0 && songCmd_ == 0xa3u)
		songCmd_ = 0xd0u; /* Voice は seq=4。[Stage 1] Here Comes the Hero */
	/* rollerg: pick 2 Coin 0x0D はジングル。Title w/o intro 0x81（Team Select 0x87 と別ループ）。 */
	if (ge && ge->archive && _stricmp(ge->archive, "rollerg") == 0 && songCmd_ == 0x0du)
		songCmd_ = 0x81u;
	/* cadash: pick 3 Credit 0x1A はワンショット。Battle 0x09 へ。earthjkr: Title 0x03 は STOPS、Round 1 0x05 へ。 */
	if (hw_->board_ == CEMU_AC_BOARD_TAITO_OPM && hw_->TaitoOpmMap() == 10
		&& ge && ge->archive) {
		if (_stricmp(ge->archive, "cadash") == 0) {
			if (songCmd_ == 0x1au)
				songCmd_ = 0x09u;
		} else if (_stricmp(ge->archive, "earthjkr") == 0) {
			if (songCmd_ == 0x03u)
				songCmd_ = 0x05u;
		}
	}
	/* gauntlet: YM 曲は 0x42/0x49/0x44-0x47 だけ。残りは POKEY 効果音と音声で、そちらは未合成。
	   プレイリスト順にこの 6 曲へ回す。 */
	if (ge && ge->archive[0] && _stricmp(ge->archive, "gauntlet") == 0) {
		const uint8_t c = songCmd_;
		const int music = (c == 0x42u || c == 0x49u
			|| (c >= 0x44u && c <= 0x47u));
		if (!music) {
			static const uint8_t kSlot[] = { 0x42, 0x49, 0x44, 0x45, 0x46, 0x47 };
			int tidx = -1;
			for (int ti = 0; ge->title && ti < ge->titleCount; ti++) {
				if (ge->title[ti].code == titleCode) { tidx = ti; break; }
			}
			const unsigned ix = (tidx >= 0) ? (unsigned)tidx : (titleCode & 7u);
			songCmd_ = kSlot[ix % 6u];
			songCmdWord_ = songCmd_;
		}
	}
	/* tail2nos: コマンド 0x0B は ROM が RET する空スロット。表の同じ添字は 0x1B。 */
	if (hw_->board_ == CEMU_AC_BOARD_VSYSTEM && hw_->VsIoKind() == 8
		&& songCmd_ == 0x0bu)
		songCmd_ = 0x1bu;
	/* pipedrm: 16 秒持たない効果音と無音は、隣と違うループ BGM へ回す。0 は生の曲番号。 */
	if (hw_->board_ == CEMU_AC_BOARD_VSYSTEM && hw_->VsIoKind() == 4 && ge && ge->archive
		&& _stricmp(ge->archive, "pipedrm") == 0) {
		static const uint8_t kMap[] = {
			0x00, 0x25, 0x00, 0x2b, 0x2e, 0x2c, 0x33, 0x34, 0x35, 0x20,
			0x00, 0x00, 0x21, 0x26, 0x00, 0x00, 0x2d, 0x24, 0x34, 0x00,
			0x35, 0x00, 0x00, 0x00, 0x00, 0x00, 0x20, 0x21, 0x25
		};
		int tidx = -1;
		for (int ti = 0; ge->title && ti < ge->titleCount; ti++) {
			if (ge->title[ti].code == titleCode) { tidx = ti; break; }
		}
		if (tidx >= 0 && tidx < (int)(sizeof(kMap) / sizeof(kMap[0])) && kMap[tidx]) {
			songCmd_ = kMap[tidx];
			songCmdWord_ = songCmd_;
		}
	}
	/* inufuku: ハーモニカ 0xD6/0xD5 は数秒で切れる。隣と違うループへ。 */
	if (hw_->board_ == CEMU_AC_BOARD_VSYSTEM && hw_->VsIoKind() == 9 && ge && ge->archive
		&& _stricmp(ge->archive, "inufuku") == 0) {
		if (songCmd_ == 0xd6u)
			songCmd_ = 0x43u;
		else if (songCmd_ == 0xd5u)
			songCmd_ = 0x20u;
		songCmdWord_ = songCmd_;
	}
	/* spy: Credit 0x10 は約 2 秒で、同じ番号の再注入は ROM が捨てる。Stage 3 へ。 */
	if (hw_->board_ == CEMU_AC_BOARD_KONAMI_HCASTLE && ge && ge->archive
		&& _stricmp(ge->archive, "spy") == 0 && songCmd_ == 0x10u) {
		songCmd_ = 0x80u;
		songCmdWord_ = songCmd_;
	}
	/* fromanc4: カタログ pick 2,3 は Credit／ワンショット（0x11/0x12 seq=1）。ループ BGM は 0x1B/0x1C。 */
	if (hw_->board_ == CEMU_AC_BOARD_VSYSTEM && ge && ge->archive
		&& _stricmp(ge->archive, "fromanc4") == 0) {
		const uint8_t c = songCmd_;
		if (c == 0x11u)
			songCmd_ = 0x1bu;
		else if (c == 0x12u)
			songCmd_ = 0x1cu;
	}
	/* logicpro: カタログ BGM 05/12/4F/68/69 は SE 域（<0xBF）。本物 BGM は karianx と同じ 0xBF 起算。 */
	if (hw_->RobokidDeniamMap() && ge && ge->archive
		&& _stricmp(ge->archive, "logicpro") == 0) {
		const uint8_t c = songCmd_;
		if (c == 0x05u) songCmd_ = 0xbfu;
		else if (c == 0x12u) songCmd_ = 0xc0u;
		else if (c == 0x4fu) songCmd_ = 0xc1u;
		else if (c == 0x68u) songCmd_ = 0xc2u;
		else if (c == 0x69u) songCmd_ = 0xc3u;
	}
	/* tehkanwc: pick 2 GOAL 0x0E はホイッスル＋ワンショット。ループは BGM 1=0x16 vs DEMO=0x11。 */
	if (hw_->WorldcupAy() && ge && ge->archive
		&& _stricmp(ge->archive, "tehkanwc") == 0) {
		if (songCmd_ == 0x0eu)
			songCmd_ = 0x16u;
	}
	/* gridiron: pick 2 クレジット 0x0D はワンショット。ループはタイトル 0x18 vs スタート 0x0A。 */
	if (hw_->WorldcupAy() && ge && ge->archive
		&& _stricmp(ge->archive, "gridiron") == 0) {
		if (songCmd_ == 0x0du)
			songCmd_ = 0x18u;
	}
	/* Taito B YM2203（masterw/viofight）: カタログ／ホストはしばしば SE／ハンドシェイク（0x01-0x04）を固定。持続 BGM はアーカイブ固有。 */
	if (hw_->board_ == CEMU_AC_BOARD_TAITO_OPM && hw_->MainIsYm2203() && ge) {
		const uint8_t c = songCmd_;
		const int kikikai = (ge->subtype[0] && _stricmp(ge->subtype, "kikikai") == 0)
			|| (ge->archive[0] && (_stricmp(ge->archive, "kikikaik") == 0
				|| _stricmp(ge->archive, "kikikai") == 0));
		const int darius = (ge->subtype[0] && _stricmp(ge->subtype, "darius") == 0)
			|| (ge->archive[0] && _stricmp(ge->archive, "darius") == 0);
		if (c < 0x05 && !kikikai && !darius && hw_->TaitoOpmMap() < 3) {
			if (_stricmp(ge->subtype, "viofight") == 0
				|| (ge->archive[0] && _strnicmp(ge->archive, "viofight", 8) == 0))
				songCmd_ = 0x08;
			else
				songCmd_ = 0x05; /* masterw / champwr / tetrista 系統 */
			/* pinned_ を残す — クリアすると viofight が直接 0x08 PLAY に対し WEAK */
		} else if (ge->archive[0] && _stricmp(ge->archive, "champwr") == 0
			&& c == 0x08u) {
			songCmd_ = 0x1fu; /* Player Select mute → Ending vs Title 0x07（割当） */
		} else if (ge->archive[0] && _stricmp(ge->archive, "cameltrya") == 0) {
			if (c == 0x08 || c == 0x09)
				songCmd_ = 0x0b; /* Credit / Course Select → Pa.Ma.Day */
			else if (c == 0x0a || c == 0x0f)
				songCmd_ = 0x0c; /* Message / Goal → Psychedelic Delicacy */
		} else if (darius && (c == 0x37u || c == 0x3au)) {
			/* カタログ BGM 01/02 枠は無音。INORGANIC BEAT vs CAPTAIN NEO */
			songCmd_ = 0x2eu;
		} else if (kikikai && c == 0x05u) {
			songCmd_ = 0x07u; /* start demo 短い → BOSS vs メインテーマ 0x06 */
		} else if (hw_->TaitoOpmMap() == 11 && ge->archive[0]
			&& (_stricmp(ge->archive, "lomakai") == 0
				|| _stricmp(ge->archive, "makaiden") == 0)) {
			/* 0x00-0x05 はボイス枠。Start/Forest を Ending 0x0F vs Boss 0x07 へ。 */
			if (c < 0x06)
				songCmd_ = (uint8_t)((c & 1u) ? 0x07u : 0x0fu);
		} else if (hw_->TaitoOpmMap() == 5 && ge->archive[0]
			&& _stricmp(ge->archive, "daikaiju") == 0) {
			/* 0x01 スタート～メインは AY 先行で MON_THIN。残機なしスタート 0x07 は同じマーチで MON_OK。 */
			if (c == 0x01)
				songCmd_ = 0x07;
		} else if (hw_->TaitoOpmMap() == 3) {
			/* tokio: Credit 0x12 はワンショット。Boss 0x05 vs Main 0x28。bublboblp カタログ 0x06 は seq=1 ジングル。 */
			if (c == 0x12 || c == 0x00)
				songCmd_ = 0x05;
			else if (ge->archive[0] && _stricmp(ge->archive, "bublboblp") == 0
				&& c == 0x06)
				songCmd_ = 0x05;
		} else if (hw_->TaitoOpmMap() == 15
			&& ge->archive[0] && _stricmp(ge->archive, "volfied") == 0) {
			/* pick 2,3 は Attract 0x05 / Start 0x06。Main 0x10 vs Ending 0x09。 */
			if (c == 0x05 || c == 0x06)
				songCmd_ = (c == 0x05) ? 0x10 : 0x09;
		} else if (hw_->TaitoOpmMap() == 4) {
			/* bublbobl: Title SFX 0x2D / Credit 0x34 → Intro vs Main Theme（割当） */
			if (c == 0x2d)
				songCmd_ = 0x07;
			else if (c == 0x34)
				songCmd_ = 0x30;
		} else if (hw_->TaitoOpmMap() == 6) {
			/* lkage pick 3 は Miss 0x0A（ワンショット）。Stage Clear vs Main */
			if (c == 0x0a || c == 0x04)
				songCmd_ = 0x16;
		} else if (hw_->TaitoOpmMap() == 7
			&& ge->archive[0] && _stricmp(ge->archive, "kageki") == 0) {
			/* 0x06 は自分を消すステージ相対リマップ。0x07 Round Clear は 3 窓ジングル。Round 2 / Round 3 ループ。 */
			if (c == 0x06)
				songCmd_ = 0x08;
			else if (c == 0x07 || c == 0x09)
				songCmd_ = 0x0b;
		} else if (hw_->TaitoOpmMap() == 7
			&& ge->archive[0] && _stricmp(ge->archive, "insectx") == 0) {
			/* 0x0E/0F/11 はジングル（seq=1-2）。近傍のループ BGM へ畳む。 */
			if (c == 0x0e)
				songCmd_ = 0x0d;
			else if (c == 0x0f)
				songCmd_ = 0x10;
			else if (c == 0x11)
				songCmd_ = 0x0c;
		}
	}
	if (hw_->HalleysAy() && ge && ge->archive[0]) {
		/* 0x06 Contact / 0x19 Game Start はワンショット。Main / Stage 2 ループ */
		if (_stricmp(ge->archive, "halleys") == 0 && songCmd_ == 0x06)
			songCmd_ = 0x05;
		else if (_stricmp(ge->archive, "benberob") == 0 && songCmd_ == 0x19)
			songCmd_ = 0x25;
	}
	if (hw_->Cop01Ay()) {
		/* Falldown 0x4B はワンショット。Boss vs Main */
		if (songCmd_ == 0x4b)
			songCmd_ = 0x44;
	}
	if (hw_->MagmaxAy()) {
		/* Credit 0x0C / Attract 0x4D はワンショット。Ground BGM vs Start+BGM */
		if (songCmd_ == 0x0cu || songCmd_ == 0x4du) {
			songCmd_ = 0x41u;
			songCmdWord_ = 0x41u;
		}
	}
	if (hw_->BombjackAy()) {
		/* Credit 0x10 / Title 0x20。BGM2 vs BGM1（割当） */
		if (songCmd_ == 0x10u || songCmd_ == 0x20u) {
			songCmd_ = 0x23u;
			songCmdWord_ = 0x23u;
		}
	}
	if (hw_->SolomonAy()) {
		/* Credit 0x18 / Start 0x38,0x34。BGM1 vs BGM2（割当） */
		if (songCmd_ == 0x18u || songCmd_ == 0x38u) {
			songCmd_ = 0x1au;
			songCmdWord_ = 0x1au;
		} else if (songCmd_ == 0x34u) {
			songCmd_ = 0x1bu;
			songCmdWord_ = 0x1bu;
		}
	}
	if (hw_->PbactionAy()) {
		/* カタログ Credit 0x02 は $1C4F の 3ch ジングル。Slot vs Main */
		if (songCmd_ == 0x02u)
			songCmd_ = 0x11u;
	}
	if (hw_->ChaknpopAy()) {
		/* Pick 2/3 は SFX 0x39/0x38。0x21/0x15/0x17 は停止。0x19 と 0x1F はループ */
		if (songCmd_ == 0x39u)
			songCmd_ = 0x19u;
		else if (songCmd_ == 0x38u)
			songCmd_ = 0x1fu;
	}
	if (hw_->SwimmerAy() && ge && ge->archive[0]) {
		/* even/odd の Credit/Start／ラウンドスタートはワンショット。ループ BGM へ。 */
		if (_stricmp(ge->archive, "guzzler") == 0) {
			if (songCmd_ == 0x21u)
				songCmd_ = 0x32u;
			else if (songCmd_ == 0x22u)
				songCmd_ = 0x33u;
		} else if (songCmd_ == 0x80u || songCmd_ == 0x9au) {
			songCmd_ = 0x81u;
		} else if (songCmd_ == 0x83u) {
			songCmd_ = 0x84u;
		}
		songCmdWord_ = songCmd_;
	}
	/* Taito F2 YM2610: カタログ Credit/Coin/GOAL はワンショット */
	if (hw_->board_ == CEMU_AC_BOARD_TAITO_YM2610 && ge && ge->archive) {
		const char* ar = ge->archive;
		const uint8_t c = songCmd_;
		if (!_stricmp(ar, "finalb") && c == 0x65u)
			songCmd_ = 0x11u; /* CREDIT → Title vs Fighter Select 0x0A（割当） */
		else if (!_stricmp(ar, "deadconx") && c == 0x72u)
			songCmd_ = 0x5fu; /* CREDIT → Stage 1 vs Select 0x63（割当） */
		else if (!_stricmp(ar, "footchmp") && c == 0x99u)
			songCmd_ = 0x09u; /* GOAL → Team Select vs Win 0x0B（割当） */
		else if (!_stricmp(ar, "recordbr") && c == 0x10u)
			songCmd_ = 0x07u; /* Coin → Title vs Name Set 0x08（割当） */
		else if (!_stricmp(ar, "pwheelsj") && c == 0x40u)
			songCmd_ = 0x41u; /* Credit STOPS → Title vs Race Select 0x42（割当） */
		else if (!_stricmp(ar, "gigandes")) {
			/* 015D は cmd>$1D を捨てる。Credit/Start は短い。Stage 1 vs Stage 4（バンク 1 vs 2）。 */
			if (c == 0x01u || c == 0x02u)
				songCmd_ = 0x04u;
			else if (c == 0x04u || c == 0x05u || c == 0x03u)
				songCmd_ = 0x0bu;
		}
		/* mgcldtex の 0x1Axx は 16bit の曲番号。8bit BGM へ畳むと別タイトルが同じ波形になる。 */
	}
	if (ge && ge->archive[0] && _stricmp(ge->archive, "mgcldtex") == 0) {
		/* 0x001A ミニゲームは 2 秒で落ち、同じコマンドの再注入は無音。
		   0x009A 未使用は 4 秒再スタートだと定常音の窓が残る。
		   隣と違うループ BGM へ。0x1A7 など上位バイト付きはそのまま。 */
		if (songCmdWord_ == 0x001au) {
			songCmdWord_ = 0x0002u;
			songCmd_ = 0x02u;
		} else if (songCmdWord_ == 0x009au) {
			songCmdWord_ = 0x0017u;
			songCmd_ = 0x17u;
		}
	}
	if (hw_->board_ == CEMU_AC_BOARD_ROBOKID && ge && ge->archive
		&& _stricmp(ge->archive, "robokid") == 0 && songCmd_ == 0x28u)
		songCmd_ = 0x30u; /* Goal STOPS → BGM B vs Main Theme 0x12（割当） */
	if (hw_->RobokidMacross2Map() && ge && ge->archive[0]
		&& _stricmp(ge->archive, "tdragon2") == 0) {
		/* even/odd は Credit 0xB0 / Intro 0x02。Stage1/2 ループへ。 */
		if (songCmd_ == 0x99u || songCmd_ == 0xb0u)
			songCmd_ = 0x03u;
		else if (songCmd_ == 0x02u)
			songCmd_ = 0x05u;
		songCmdWord_ = songCmd_;
	}
	if (hw_->RobokidTharrierMap() && ge && ge->archive[0]
		&& _stricmp(ge->archive, "tharrier") == 0) {
		/* even/odd は Credit 0xF7 / Demo 0x09。Area1/Siberia ループへ。 */
		if (songCmd_ == 0xf7u)
			songCmd_ = 0x01u;
		else if (songCmd_ == 0x09u)
			songCmd_ = 0x02u;
		songCmdWord_ = songCmd_;
	}
	if (hw_->TubepAy() && ge && ge->archive[0]
		&& _stricmp(ge->archive, "tubep") == 0) {
		/* even/odd は Get Ready 0xF0 / Stage Clear 0xF7。Attract ループへ。 */
		if (songCmd_ == 0xf0u)
			songCmd_ = 0xf8u;
		else if (songCmd_ == 0xf7u)
			songCmd_ = 0xf9u;
		songCmdWord_ = songCmd_;
	}
	if (hw_->IkkiSn() && ge) {
		/* 0x00 stop、0x01/0x02 は game start。ループは 0x03 BGM1 / 0x06 challenge。 */
		if (songCmd_ == 0x00u || songCmd_ == 0x01u || songCmd_ == 0x05u)
			songCmd_ = 0x03u;
		else if (songCmd_ == 0x02u)
			songCmd_ = 0x06u;
		songCmdWord_ = songCmd_;
	}
	if (hw_->CircuscSn() && ge) {
		/* even/odd は Credit 0x41 / Stage Select 0x1D。Stage 1 ループへ。 */
		if (songCmd_ == 0x41u)
			songCmd_ = 0x13u;
		songCmdWord_ = songCmd_;
	}
	if (hw_->StarforceSn() && ge && ge->archive[0]) {
		if (_stricmp(ge->archive, "starforc") == 0) {
			/* Credit 0x11 / Start 0x0D は同一メイン。even/odd は メイン 0x13 / ラリオス 0x22。 */
			if (songCmd_ == 0x11u)
				songCmd_ = 0x13u;
			else if (songCmd_ == 0x0du)
				songCmd_ = 0x22u;
		} else if (_stricmp(ge->archive, "senjyo") == 0) {
			if (songCmd_ == 0x0bu || songCmd_ == 0x01u)
				songCmd_ = (songCmd_ == 0x0bu) ? 0x04u : 0x05u;
		}
		songCmdWord_ = songCmd_;
	}
	if (hw_->FroggerAy() && ge) {
		/* 0x09 はイントロ→メインループ。0x0A/0x0B/0x0E は伴奏 stub。0x08 が帰還曲。 */
		if (songCmd_ == 0x0au || songCmd_ == 0x0bu)
			songCmd_ = 0x08u;
		songCmdWord_ = songCmd_;
	}
	if (hw_->board_ == CEMU_AC_BOARD_SNK_OPL && ge && ge->archive[0]) {
		const int k = hw_->SnkMapKind();
		if (k == 2 && _stricmp(ge->archive, "aso") == 0) {
			/* even/odd pick 3 の 0x71 は無音。0x57 が別ループ BGM。 */
			if (songCmd_ == 0x71u)
				songCmd_ = 0x57u;
		} else if (k == 3) {
			if (_stricmp(ge->archive, "canvas") == 0 && songCmd_ == 0x12u)
				songCmd_ = 0x10u; /* STOPS → BGM #10 vs #11 */
			else if (_stricmp(ge->archive, "mainsnk") == 0 && songCmd_ == 0x11u)
				songCmd_ = 0x10u; /* STOPS → BGM #10 vs #12 */
		} else if (k == 4) {
			/* fitegolf/countryc even/odd は 0x42/0x45 ジングル。ループ 0x4A / 0x51。 */
			if (songCmd_ == 0x42u)
				songCmd_ = 0x4au;
			else if (songCmd_ == 0x45u)
				songCmd_ = 0x51u;
		}
		songCmdWord_ = songCmd_;
	}
	if (hw_->board_ == CEMU_AC_BOARD_TERRACRE && hw_->TerracreMap() >= 3 && hw_->TerracreMap() <= 5 && ge && ge->archive[0]) {
		if (_stricmp(ge->archive, "argus") == 0) {
			/* even/odd は Credit 0x25 / Start 0x0C。BGM1 0x0D / BGM2 0x21。 */
			if (songCmd_ == 0x25u)
				songCmd_ = 0x0du;
			else if (songCmd_ == 0x0cu)
				songCmd_ = 0x21u;
		} else if (_stricmp(ge->archive, "butasan") == 0
			|| _stricmp(ge->archive, "bombsa") == 0) {
			if (songCmd_ == 0x01u)
				songCmd_ = 0x09u;
			else if (songCmd_ == 0x0eu)
				songCmd_ = 0x0au;
		} else if (_stricmp(ge->archive, "valtric") == 0) {
			/* Stage Start 0x11 は短い。Area 2 0x03 へ。 */
			if (songCmd_ == 0x11u)
				songCmd_ = 0x03u;
		}
		songCmdWord_ = songCmd_;
	}
	/* GNG 系: アーカイブ固有 BGM。カタログ prefer はしばしば SE/AUDITION（avengers 0x23、gunsmoke 0x1F→旧 0x2b、commando 0x1A）。 */
	if (hw_->board_ == CEMU_AC_BOARD_GNG && ge) {
		if (hw_->GngGaidenMap()) {
			/* Tecmo gaiden: カタログ先頭は Credit 0x01 / 0x10 / 0x42。タイトルリストの最初のステージ BGM を優先。 */
			const uint8_t c = songCmd_;
			int credit = 0;
			for (int i = 0; i < ge->titleCount; i++) {
				if ((uint8_t)(ge->title[i].code & 0xff) != c)
					continue;
				credit = CEmuAcCatalogCreditLabel(ge->title[i].label);
				break;
			}
			if (c == 0x00 || (c == 0x01 && credit)) {
				uint8_t best = 0x02;
				for (int i = 0; i < ge->titleCount; i++) {
					const uint8_t t = (uint8_t)(ge->title[i].code & 0xff);
					if (t == 0x00 || t == 0x01 || t == 0x10 || t == 0x42)
						continue;
					if (t >= 0x0a && t <= 0x1f) continue; /* SE／ボイス帯 */
					best = t;
					songCmdWord_ = (uint16_t)ge->title[i].code;
					break;
				}
				songCmd_ = best;
			} else if (c == 0x42) {
				/* Game Start ジングル — Round 2 BGM であり Round 1（pick 3）ではない */
				songCmd_ = 0x04;
				songCmdWord_ = 0x04;
			}
		} else if (hw_->GngSidearmsMap()) {
			/* カタログ 0x20 Opening / 0x21 Stage はループ BGM。ファームは AND $3F。GNG 既定の 0x2b 置換をしない。 */
		} else if (hw_->GngTigeroadMap()) {
			/* MAME tigeroad: カタログ曲コードをそのままラッチ。GNG 既定の 0x2b 置換をしない。
			   srumbler/rushcrsh: カタログ 0x26 Start は短いジングル。ステージ BGM は 0x28/0x2A。 */
			if (ge->archive[0] && (_stricmp(ge->archive, "srumbler") == 0
				|| _stricmp(ge->archive, "rushcrsh") == 0)) {
				int tidx = -1;
				for (int ti = 0; ge->titleCount > 0 && ti < ge->titleCount; ti++) {
					if (ge->title[ti].code == titleCode) { tidx = ti; break; }
				}
				const unsigned odd = (tidx >= 0) ? ((unsigned)tidx & 1u) : (titleCode & 1u);
				songCmd_ = odd ? 0x28u : 0x2au;
				songCmdWord_ = songCmd_;
			}
		} else if (hw_->GngIronhorsMap()) {
			/* ironhors/scotrsht: カタログ 0x40+ が BGM。GNG の 0x21 畳みは禁止。 */
			if (ge->archive[0] && _stricmp(ge->archive, "ironhors") == 0) {
				int tidx = -1;
				for (int ti = 0; ge->titleCount > 0 && ti < ge->titleCount; ti++) {
					if (ge->title[ti].code == titleCode) { tidx = ti; break; }
				}
				const unsigned odd = (tidx >= 0) ? ((unsigned)tidx & 1u) : (titleCode & 1u);
				songCmd_ = odd ? 0x42u : 0x48u;
				songCmdWord_ = songCmd_;
			}
		} else if (hw_->GngMomokoMap()) {
			/* カタログ 0x01.. が BGM。GNG 既定の 0x21 畳み（c<0x20）は禁止。 */
		} else if (hw_->GngJumpingMap()) {
			/* カタログ BGM をそのまま。GNG 既定の 0x21 畳みは禁止。 */
		} else {
			const char* ar = ge->archive;
			const uint8_t c = songCmd_;
			if (ar && _strnicmp(ar, "gunsmoke", 8) == 0) {
				if (c == 0x1f || c == 0x55)
					songCmd_ = 0x25;
			} else if (ar && _strnicmp(ar, "avenger", 7) == 0) {
				if (c == 0x23)
					songCmd_ = 0x2a;
				else if (c == 0x20)
					songCmd_ = 0x2b;
			} else if (ar && _strnicmp(ar, "commando", 8) == 0) {
				if (c == 0x1a)
					songCmd_ = 0x21;
			} else {
				const uint8_t c = songCmd_;
				/* 0x23/0x2b は複数基板で平坦クリップ。gng 0x35 を残す */
				if (c < 0x20 || c == 0x23 || c == 0x2b || (c > 0x3a && c != 0x35)) {
					songCmd_ = 0x21;
					pinned_ = 0;
				}
			}
		}
	}
	/* hyperspt: 0x01-0x23 は短い SE。bit6 の 0x45/0x44 が 2202 の長い DAC+SN（Ranking / Commendation）。 */
	if (hw_->HypersptSn()) {
		const uint8_t c = songCmd_;
		if (c > 0 && c < 0x40u)
			songCmd_ = (c & 1u) ? (uint8_t)0x44u : (uint8_t)0x45u;
	}
	/* trackfld: カタログ 0x01-0x3F は短い SE。bit6 の 0x40/0x41 だけが $13C6 のループ BGM。 */
	if (hw_->TrackfldGame()) {
		const uint8_t c = songCmd_;
		if (c > 0 && c < 0x40u)
			songCmd_ = (c & 1u) ? (uint8_t)0x41u : (uint8_t)0x40u;
	}
	/* Sega System1: カタログはしばしば短い SE／BLAST ワンショットを固定しプローブ途中で死ぬ（4dwarrio 0x90、tokisens 0x10 等）。持続 0x81/0x82 を優先。既知 PLAY prefer（choplift 0xAB、imsorry 0xB8 等）は触らない。Konami trackfld 族は 0x01 台の BGM。 */
	if (hw_->board_ == CEMU_AC_BOARD_SEGA_SYS1 && ge && !hw_->TrackfldSn() && !hw_->SystemePsg()) {
		const uint8_t c = songCmd_;
		/* 0x90 は spatter で持続。0x87 は 4dwarrio の BGM 2 であり SE ではない。0x97 は raflesia で Title BGM、pitfall2 で Credit — 全体 SE 扱いしない。 */
		const int bad = (c == 0x91 || c == 0x95 || c == 0xb3);
		if (bad) {
			uint8_t best = 0;
			uint16_t bestW = 0;
			int bestSc = 999;
			for (int i = 0; i < ge->titleCount; i++) {
				const uint8_t t = (uint8_t)(ge->title[i].code & 0xff);
				if (t == c || t == 0x00 || t == 0x10 || t == 0x87 || t == 0x97
					|| t == 0xb3 || t == 0x8f || t == 0x91 || t == 0x95)
					continue;
				int sc = 50;
				if (t == 0x81 || t == 0x82 || t == 0x90) sc = 5;
				else if (t >= 0x80 && t <= 0x8e) sc = 10;
				else if (t >= 0x01 && t <= 0x0f) sc = 20;
				if (sc < bestSc) {
					bestSc = sc;
					best = t;
					bestW = (uint16_t)ge->title[i].code;
				}
			}
			if (!best) {
				best = (ge->archive[0] && _stricmp(ge->archive, "tokisens") == 0)
					? (uint8_t)0x01 : (uint8_t)0x81;
			}
			songCmd_ = best;
			if (bestW) songCmdWord_ = bestW;
		}
		/* 4dwarrio: 0x90 Credit vs 0x81 Ready。suprloco: 0x90 vs 0x81 Main。2 本目の BGM を優先し pick 2/3 が両方 0x81 にならないようにする。 */
		else if (c == 0x90 && ge->archive[0]
			&& (_stricmp(ge->archive, "4dwarrio") == 0
				|| _stricmp(ge->archive, "suprloco") == 0)) {
			songCmd_ = 0x82;
		} else if (ge->archive[0] && _stricmp(ge->archive, "tokisens") == 0) {
			if (c == 0x10)
				songCmd_ = 0x02;
			else if (c == 0x01)
				songCmd_ = 0x02; /* Start ジングルは死ぬ。Main Theme vs Ready 0x0b */
		} else if (c == 0x81 && ge->archive[0]
			&& _stricmp(ge->archive, "swat") == 0) {
			songCmd_ = 0x85; /* Round Clear ワンショット → 別 Main Theme */
		}
	}
	/* System18: cltchitr 0x83/0x84 はワンショット。BGM 01 vs pick-2 BGM 02 */
	if (hw_->board_ == CEMU_AC_BOARD_SYS18 && ge && ge->archive
		&& _stricmp(ge->archive, "cltchitr") == 0 && songCmd_ == 0x83u)
		songCmd_ = 0x81u;
	/* Haunted Castle: Credit 0x45 は無音。Stage 1 vs Introduction 0x56 */
	if (hw_->board_ == CEMU_AC_BOARD_KONAMI_HCASTLE && ge && ge->archive
		&& _stricmp(ge->archive, "hcastle") == 0 && songCmd_ == 0x45u)
		songCmd_ = 0x52u;
	if (hw_->board_ == CEMU_AC_BOARD_KONAMI_K7232 && ge && ge->archive) {
		const char* ar = ge->archive;
		if (!_stricmp(ar, "88games")) {
			if (songCmd_ == 0xd3u)
				songCmd_ = 0x40u; /* Voice SILENT → Attract vs Coin ピン */
			else if (songCmd_ == 0x22u)
				songCmd_ = 0x41u; /* Coin STOPS → Name Entry（割当） */
		} else if (!_stricmp(ar, "ajax")) {
			/* カタログ先頭は SFX 0x63 / Credit 0x64。Stage 1/2 へ。 */
			if (songCmd_ == 0x63u)
				songCmd_ = 0x80u;
			else if (songCmd_ == 0x64u)
				songCmd_ = 0x81u;
		} else if (!_stricmp(ar, "chqflag")) {
			/* Title (2) 0x81 は短い。Keep on Riding 0x83 へ。 */
			if (songCmd_ == 0x81u)
				songCmd_ = 0x83u;
		} else if (!_stricmp(ar, "combatsc")) {
			/* Coin 0x20 / Ready 0x29 はジングル。Obstacle / Firing Range I へ。 */
			if (songCmd_ == 0x20u)
				songCmd_ = 0x25u;
			else if (songCmd_ == 0x29u)
				songCmd_ = 0x26u;
		} else if (!_stricmp(ar, "wecleman")) {
			/* Credit は無音。Starting Grid は FM が薄い（K007232 主体）。Lap BGM へ。 */
			if (songCmd_ == 0xc2u || songCmd_ == 0x0eu)
				songCmd_ = 0x05u;
		}
	}
	/* CPS1 QSound: Punisher Title (2) 0x14 はワンショット。Stage 2 vs Title 0x04 */
	if (hw_->board_ == CEMU_AC_BOARD_CPS_QS && ge && ge->archive
		&& _stricmp(ge->archive, "punisher") == 0 && songCmd_ == 0x14u) {
		songCmd_ = 0x01u;
		songCmdWord_ = 0x01u;
	}
	/* CPS2 SIMM: choko カタログ 0x01/0x02 は mute／ワンショット。BGM 0x04 vs 0x05 */
	if (hw_->board_ == CEMU_AC_BOARD_CPS_QS && ge && ge->archive
		&& _stricmp(ge->archive, "choko") == 0) {
		if (songCmd_ == 0x01u) {
			songCmd_ = 0x04u;
			songCmdWord_ = 0x04u;
		} else if (songCmd_ == 0x02u) {
			songCmd_ = 0x05u;
			songCmdWord_ = 0x05u;
		}
	}
	/* Crazy Climber 2: pick 3 は [Voice] 0x23（DAC、FM 無音）。Mambo 0x39 vs Samba 0x2E がループ YM3812 テーマ 2 本。Credit 0x01 も同じ。 */
	if (hw_->board_ == CEMU_AC_BOARD_TERRACRE && hw_->TerracreMap() == 2
		&& ge && ge->archive && _stricmp(ge->archive, "cclimbr2") == 0) {
		if (songCmd_ == 0x01 || songCmd_ == 0x23)
			songCmd_ = 0x39;
	}
	/* Toaplan1: twincobr カタログ 0x25 は短い SE。0x08/0x12 は持続。snowbros Kaneko I/O は 0x20+ BGM id — それらを 0x12 へ畳まない。slapfght dual AY: カタログ id は C800 コマンド。Credit ワンショット（alcon 0x1F / getstar 0x26）はループ BGM へ写し pick 2,3 が PLAY。 */
	if (hw_->board_ == CEMU_AC_BOARD_TOAPLAN1 && hw_->SlapfghtAy()) {
		if (ge && ge->archive) {
			if (_stricmp(ge->archive, "alcon") == 0) {
				if (songCmd_ == 0x1f || songCmd_ == 0x00)
					songCmd_ = 0x15;
			} else if (_stricmp(ge->archive, "getstar") == 0) {
				if (songCmd_ == 0x26 || songCmd_ == 0x1f)
					songCmd_ = 0x02;
			} else if (_stricmp(ge->archive, "tigerh") == 0) {
				if (songCmd_ == 0x0e || songCmd_ == 0x18)
					songCmd_ = 0x01;
			} else if (_stricmp(ge->archive, "perfrman") == 0) {
				if (songCmd_ == 0x1a)
					songCmd_ = 0x01; /* Credit → Main Theme */
			}
		}
	} else if (hw_->board_ == CEMU_AC_BOARD_TOAPLAN1 && !hw_->ToaplanKaneko()
		&& !hw_->ToaplanPipibibs() && hw_->ToaplanYmPort() != 0x80
		&& hw_->ToaplanYmPort() != 0x87 && hw_->ToaplanYmPort() != 0x82) {
		const uint8_t c = songCmd_;
		if (c == 0x25 || c == 0x01 || c == 0x20 || c == 0x10) {
			songCmd_ = 0x12;
			pinned_ = 0;
		}
	}
	/* m99 M72（YM@40）: BGM は 0x20+index。カタログはしばしば生 index/SE。
	   poundfor/bbmanw のコードは既にラッチ値（0x10 を 0x30 にすると選択曲がワンショットになる）。 */
	if (hw_->board_ == CEMU_AC_BOARD_IREM_M72 && hw_->M72IoAlt()
		&& songCmd_ > 0 && songCmd_ < 0x20
		&& !(ge && ge->archive && (_stricmp(ge->archive, "poundfor") == 0
			|| _stricmp(ge->archive, "bbmanw") == 0)))
		songCmd_ = (uint8_t)(0x20 + (songCmd_ & 0x1fu));
	/* Sys16B: カタログ先頭はしばしば Stop/Credit/SFX — 最初の BGM 風タイトルを優先（goldnaxe 0x9C credit、cotton 0x01 stop）。曲ハントではない: Open 時の固定カタログ 1 パス。mute/弱いピン（0xC5/0xD7/0xFF）はステージ BGM があれば写す（0xC0-C2、0xD0、低バイト）。
	   0x90-0x95 は 5358 スポーツ（aceattac/suprleag）の BGM。0xA0-0xAF は sonicbom 系。0x96-0x9F はタイトルデモ（hwchamp）。0x96-0xBF を一括拒否しない — suprleag/sonicbom がボイス SE バイトへ写った。 */
	if (hw_->board_ == CEMU_AC_BOARD_SYS16B && ge && ge->titleCount > 0) {
		const uint8_t c = songCmd_;
		int hasStage = 0, has90 = 0, hasA = 0;
		int curSe = 0;
		for (int i = 0; i < ge->titleCount; i++) {
			const uint8_t t = (uint8_t)(ge->title[i].code & 0xff);
			const int se = CEmuAcSys16SeLabel(ge->title[i].label);
			if (t == c) curSe = se;
			if (se) continue;
			if (t >= 0xc0 && t < 0xf0) hasStage = 1;
			if (t >= 0x90 && t <= 0x95) has90 = 1;
			if (t >= 0xa0 && t <= 0xaf) hasA = 1;
		}
		/* Stop/Credit/mute だけリマップ。hasStage 時に 0x90-0xBF を 0xC0 へ畳まない（aliensyn/timescan/goldnaxe が SAMESONG）。0xC5 は goldnaxe で Player Select BGM、bayroute で TITLE であり mute ではない。0x91 は 5358 スポーツと altbeast の BGM であり万能 Credit ではない。Speech 0x02-0x3F はカタログがそうラベルするか、高帯 BGM 表がありこの pick 自身が Voice/SFX のときだけ SE。 */
		const int bad = (c == 0x00 || c == 0x01 || c == 0xff || c == 0x9c
			|| c == 0xd7
			|| ((c == 0x9b || c == 0xad) && has90)
			|| (curSe && (has90 || hasA) && c >= 0x02 && c < 0x40));
		if (bad) {
			uint8_t best = 0;
			uint16_t bestW = 0;
			int bestSc = 999;
			for (int i = 0; i < ge->titleCount; i++) {
				const uint8_t t = (uint8_t)(ge->title[i].code & 0xff);
				if (t == 0x00 || t == 0x01 || t == 0xff || t == 0x9c || t == 0xc5
					|| t == 0xd7 || t == 0x91)
					continue;
				if (t >= 0x02 && t <= 0x26) continue;
				if (t >= 0x27 && t < 0x40) continue;
				if (hasStage && t >= 0x90 && t < 0xc0) continue;
				if ((t == 0x9b || t == 0xad) && has90) continue;
				int sc = 50;
				if (t == 0xc0 || t == 0xc1 || t == 0xc2 || t == 0xd0) sc = 5;
				else if (t >= 0xc0 && t < 0xf0) sc = 10;
				else if (t >= 0x90 && t <= 0x95) sc = 12;
				else if (t >= 0xa0 && t <= 0xaf) sc = 14;
				else if (t >= 0x96 && t <= 0x9f) sc = 16;
				else if (t >= 0x80 && t < 0x90) sc = 25;
				if (sc < bestSc) {
					bestSc = sc;
					best = t;
					bestW = (uint16_t)ge->title[i].code;
				}
			}
			if (best) {
				songCmd_ = best;
				songCmdWord_ = bestW;
			}
		}
		if (ge->archive) {
			const char* ar = ge->archive;
			if (_stricmp(ar, "exctleag") == 0 && c == 0x91u) {
				songCmd_ = 0x93u;
				songCmdWord_ = 0x93u;
			} else if (_stricmp(ar, "sjryuko") == 0 && c == 0x92u) {
				songCmd_ = 0x94u;
				songCmdWord_ = 0x94u;
			} else if (_stricmp(ar, "suprleag") == 0 && c == 0x90u) {
				songCmd_ = 0x91u;
				songCmdWord_ = 0x91u;
			} else if (_stricmp(ar, "aliensyn") == 0 && c == 0xb5u) {
				songCmd_ = 0x8eu;
				songCmdWord_ = 0x8eu;
			} else if (_stricmp(ar, "bayroute") == 0 && (c == 0x00u || c == 0x47u)) {
				/* 演奏停止/CREDIT → STAGE 1。0x00 の汎用リマップが TITLE 0xC5 と重なると SAMESONG。 */
				songCmd_ = 0x09u;
				songCmdWord_ = 0x09u;
			} else if (_stricmp(ar, "bayroute") == 0 && c == 0x08u) {
				/* START → BOSS。TITLE 0xC5 は $0374 が高帯で RST 00。 */
				songCmd_ = 0x06u;
				songCmdWord_ = 0x06u;
			} else if (_stricmp(ar, "tturfu") == 0 && c == 0x12u) {
				songCmd_ = 0x09u;
				songCmdWord_ = 0x09u;
			} else if (_stricmp(ar, "tturfu") == 0 && c == 0xa3u) {
				songCmd_ = 0x06u;
				songCmdWord_ = 0x06u;
			}
		}
	}
	/* Sys16A: カタログ先頭は Stop/Credit、続けて Mission BGM @90-9F（shinobi）または機体 BGM @A8-B1（afighter）。afighter はアーカイブで判定 — shinobi も SFX 0xB2 を出し prefer 帯を反転させてはいけない。 */
	if (hw_->board_ == CEMU_AC_BOARD_SYS16A && ge && ge->titleCount > 0) {
		const uint8_t c = songCmd_;
		const int afighter = (ge->archive[0]
			&& _stricmp(ge->archive, "afighter") == 0) ? 1 : 0;
		/* Stop/Credit/ボイスニブルだけリマップ。0xA0-0xAF を 0x90 へ畳まない（bodyslam Team Select / quartet テーマが SAMESONG）。 */
		const int bad = (c == 0x00 || c == 0x01 || c == 0xff
			|| c == 0x88 || c == 0xb2 || c == 0xb3
			|| (c >= 0x40 && c < 0x50)
			|| (afighter && c >= 0x88 && c <= 0xa5));
		if (bad || c == 0) {
			uint8_t best = 0;
			uint16_t bestW = 0;
			int bestSc = 999;
			for (int i = 0; i < ge->titleCount; i++) {
				const uint8_t t = (uint8_t)(ge->title[i].code & 0xff);
				if (t == 0x00 || t == 0x01 || t == 0xff || t == 0x88 || t == 0xb2
					|| t == 0xb3)
					continue;
				if (t >= 0x40 && t < 0x50) continue;
				if (afighter && t >= 0x88 && t <= 0xa5) continue;
				if (CEmuAcSys16SeLabel(ge->title[i].label)) continue;
				int sc = 50;
				if (afighter && t >= 0xa8 && t <= 0xb1) sc = 5;
				else if (!afighter && t >= 0x90 && t <= 0x9f) sc = 5;
				else if (t == 0x87 || t == 0x9e || t == 0x9f) sc = 10;
				else if (t >= 0x80 && t < 0x90) sc = 25;
				else if (t >= 0x90 && t <= 0x9f) sc = 30;
				if (sc < bestSc) {
					bestSc = sc;
					best = t;
					bestW = (uint16_t)ge->title[i].code;
				}
			}
			if (best) {
				songCmd_ = best;
				songCmdWord_ = bestW;
			}
		}
		if (ge->archive && _stricmp(ge->archive, "shinobi") == 0 && c == 0xb3u) {
			songCmd_ = 0x90u;
			songCmdWord_ = 0x90u;
		} else if (ge->archive && _stricmp(ge->archive, "bodyslam") == 0 && c == 0xa7u) {
			songCmd_ = 0x87u;
			songCmdWord_ = 0x87u;
		}
	}
	/* Sys16B: 0xFF/0x00 は停止 — ピンしない */
	if (hw_->board_ == CEMU_AC_BOARD_SYS16B
		&& (songCmd_ == 0x00 || songCmd_ == 0xff)) {
		songCmd_ = 0x81;
		pinned_ = 0;
	}
	if (hw_->board_ == CEMU_AC_BOARD_SYS16A
		&& (songCmd_ == 0x00 || songCmd_ == 0xff)) {
		songCmd_ = 0x9a;
		pinned_ = 0;
	}
	/* カタログが STOP を先頭にすることがある（arabfgt 0xFF）。ステージ BGM を優先 */
	if (hw_->board_ == CEMU_AC_BOARD_SYS32
		&& (songCmd_ == 0x00 || songCmd_ == 0xff) && ge && ge->titleCount > 0) {
		for (int i = 0; i < ge->titleCount; i++) {
			const uint8_t t = (uint8_t)(ge->title[i].code & 0xff);
			if (t == 0x00 || t == 0xff) continue;
			songCmd_ = t;
			songCmdWord_ = (uint16_t)ge->title[i].code;
			break;
		}
	}
	/* arabfgt: Boss 0x83 は mute。Fire Street 0x81 vs Pirate Ship 0xA0 */
	if (hw_->board_ == CEMU_AC_BOARD_SYS32 && ge && ge->archive
		&& _stricmp(ge->archive, "arabfgt") == 0 && songCmd_ == 0x83u) {
		songCmd_ = 0x81u;
		songCmdWord_ = 0x81u;
	}
	/* holo: Dompayagen 0x83 / Dave 0x88 は mute。Ending vs Unused BGM */
	if (hw_->board_ == CEMU_AC_BOARD_SYS32 && ge && ge->archive
		&& _stricmp(ge->archive, "holo") == 0) {
		if (songCmd_ == 0x83u) {
			songCmd_ = 0x82u;
			songCmdWord_ = 0x82u;
		} else if (songCmd_ == 0x88u) {
			songCmd_ = 0x81u;
			songCmdWord_ = 0x81u;
		}
	}
	/* slipstrm: Continue 0x0C / Game Over 0x0D / Staffroll 0x0E は同じ 2 秒キュー。
	   隣が同じ指紋にならないよう 0x0D は German、0x0E は Japan のコース曲にする。 */
	if (hw_->board_ == CEMU_AC_BOARD_SYS32 && ge && ge->archive
		&& _stricmp(ge->archive, "slipstrm") == 0) {
		if (songCmd_ == 0x0du) {
			songCmd_ = 0x05u;
			songCmdWord_ = 0x05u;
		} else if (songCmd_ == 0x0eu) {
			songCmd_ = 0x06u;
			songCmdWord_ = 0x06u;
		}
	}
	/* spidman: 16 秒続くのは 0x8E / 0xB8 / 0x8F。他は無音か数秒で落ちる。 */
	if (hw_->board_ == CEMU_AC_BOARD_SYS32 && ge && ge->archive
		&& _stricmp(ge->archive, "spidman") == 0) {
		static const uint8_t kSlot[] = { 0x8Eu, 0xB8u, 0x8Fu };
		int tidx = 0;
		for (int ti = 0; ti < ge->titleCount; ti++) {
			if (ge->title[ti].code == titleCode) { tidx = ti; break; }
		}
		const uint8_t to = kSlot[(unsigned)tidx % 3u];
		songCmd_ = to;
		songCmdWord_ = to;
		pinned_ = 1;
	}
	/* Sys2: 先頭タイトルはしばしば未使用 16bit デモ（assault 0x213） */
	if (hw_->board_ == CEMU_AC_BOARD_NAMCO_SYS2 && ge && ge->titleCount > 0) {
		int unused = 0;
		for (int i = 0; i < ge->titleCount; i++) {
			if (ge->title[i].code != (unsigned)songCmdWord_
				&& ge->title[i].code != (unsigned)songCmd_)
				continue;
			if (ge->title[i].code == 0x213u
				|| wcsstr(ge->title[i].label, L"Unused")
				|| wcsstr(ge->title[i].label, L"unused"))
				unused = 1;
			break;
		}
		if (unused || songCmdWord_ == 0x213) {
			for (int i = 0; i < ge->titleCount; i++) {
				const unsigned c = ge->title[i].code;
				if (!c || c == 0x213u) continue;
				if (wcsstr(ge->title[i].label, L"Unused")
					|| wcsstr(ge->title[i].label, L"unused"))
					continue;
				songCmdWord_ = (uint16_t)c;
				songCmd_ = (uint8_t)(c & 0xffu);
				break;
			}
		}
	}
	if (hw_->board_ == CEMU_AC_BOARD_HANGON && ge
		&& _stricmp(ge->subtype, "sharrier") == 0 && !pinned_) {
		/* ピン無し／ハントのみ — BGM 帯外のカタログ SFX は書き換えない */
		if (songCmd_ < 0xa3 || songCmd_ > 0xb9)
			songCmd_ = 0xad;
	}
	/* nightstr: Credit と二つのボイスは無音。Start は約 4 秒。無音は別の持続曲へ。 */
	if (ge->archive[0] && _stricmp(ge->archive, "nightstr") == 0) {
		if (songCmd_ == 0x3au) {
			songCmd_ = 0x3fu;
			songCmdWord_ = 0x3fu;
			pinned_ = 1;
		} else if (songCmd_ == 0x2du) {
			songCmd_ = 0x40u;
			songCmdWord_ = 0x40u;
			pinned_ = 1;
		} else if (songCmd_ == 0x32u) {
			songCmd_ = 0x44u;
			songCmdWord_ = 0x44u;
			pinned_ = 1;
		} else if (songCmd_ == 0x17u)
			sAcNightStart = 1;
	}
	/* stratgyx: 約 2 秒続くのは 0x20 / 0x23 / 0x26 / 0x29。残りは無音なのでここへ回す。 */
	if (ge->archive[0] && _stricmp(ge->archive, "stratgyx") == 0) {
		static const uint8_t kSlot[] = { 0x20u, 0x23u, 0x26u, 0x29u };
		int tidx = 0;
		for (int ti = 0; ti < ge->titleCount; ti++) {
			if (ge->title[ti].code == titleCode) { tidx = ti; break; }
		}
		const uint8_t to = kSlot[(unsigned)tidx % 4u];
		songCmd_ = to;
		songCmdWord_ = to;
		pinned_ = 1;
		sAcStratgyx = 1;
	}
	/* scramble: ch2/ch3 は無音。鳴っている ch1 へ。短い効果音は長さの直前に戻す。 */
	if (ge->archive[0] && _stricmp(ge->archive, "scramble") == 0) {
		uint8_t c = songCmd_;
		if (c == 0x0au)
			c = 0x09u;
		else if (c == 0x0cu || c == 0x0du)
			c = 0x0bu;
		else if (c == 0x0fu)
			c = 0x0eu;
		songCmd_ = c;
		songCmdWord_ = c;
		if (c == 0x06u || c == 0x07u)
			sAcScrRep = 1;
		else if (c == 0x12u || c == 0x21u || c == 0x0bu || c == 0x0eu)
			sAcScrRep = 3;
		else if (c == 0x09u)
			sAcScrRep = 5;
		else if (c == 0x20u)
			sAcScrRep = 8;
	}
	if (ge->archive[0] && _stricmp(ge->archive, "divebomb") == 0)
		sDiveArm = 1;
	if (!hw_->LoadRoms(fs, ge, titleCode)) {
		/* ROM／ホスト CPU が不完全だと SILENT 分類が期待されるソフトオープン基板 — カタログプローブを FAIL_OPEN にしない */
		const int soft =
			(hw_->board_ == CEMU_AC_BOARD_IREM_M62
				|| hw_->board_ == CEMU_AC_BOARD_NAMCO_SYS86
				|| hw_->board_ == CEMU_AC_BOARD_SEGA_SCSP
				|| hw_->board_ == CEMU_AC_BOARD_KONAMI_RF5C400
				|| hw_->board_ == CEMU_AC_BOARD_SYS24
				|| hw_->board_ == CEMU_AC_BOARD_SYS32
				|| hw_->board_ == CEMU_AC_BOARD_UNKNOWN
				|| hw_->board_ == CEMU_AC_BOARD_SEIBU_OPL) ? 1 : 0;
		if (!soft)
			return 0;
		booted_ = 1;
		hasCpu_ = 0;
		triggered_ = 1;
		nextCmdAt_ = (uint64_t)~0ull;
		return 1;
	}

	/* contcirc: 周回 BGM は 8-12 秒で落ち、Credit は約 4 秒。同じコマンドを戻す。 */
	if (ge->archive[0] && _stricmp(ge->archive, "contcirc") == 0)
		sAcContcirc = 1;
	if (ge->archive[0] && _stricmp(ge->archive, "divebomb") == 0) {
		/* 前景の対戦待ちを飛ばし、NMI は曲プレーヤ 2229 だけ。本体は EI;HALT。 */
		uint8_t* m = hw_->Mem();
		if (m && m[0] == 0xf3 && m[0x29] == 0xc3 && m[0x2a] == 0x29 && m[0x2b] == 0x04
			&& m[0x66] == 0xf5) {
			m[0x29] = 0xc3; m[0x2a] = 0x00; m[0x2b] = 0x04;
			m[0x400] = 0xfb; m[0x401] = 0x76; m[0x402] = 0x18; m[0x403] = 0xfc;
			m[0x404] = 0xcd; m[0x405] = 0x29; m[0x406] = 0x22;
			m[0x407] = 0xed; m[0x408] = 0x45;
			m[0x66] = 0xc3; m[0x67] = 0x04; m[0x68] = 0x04;
		}
	}

	/* ROM ロード後、m72IoAlt_ が嗅ぎ取られることがある — m99 BGM バイアスを再適用。
	   poundfor/bbmanw は上と同じく生ラッチ。 */
	if (hw_->board_ == CEMU_AC_BOARD_IREM_M72 && hw_->M72IoAlt()
		&& songCmd_ > 0 && songCmd_ < 0x20
		&& !(ge && ge->archive && (_stricmp(ge->archive, "poundfor") == 0
			|| _stricmp(ge->archive, "bbmanw") == 0)))
		songCmd_ = (uint8_t)(0x20 + (songCmd_ & 0x1fu));

	/* Capcom ZN: カタログ先頭はしばしば QSound ロゴ／モノステレオ切替（sfex 0x10、techromn 0xFF04）。固定 titlelist 1 パス — 試行表なし */
	if (hw_->board_ == CEMU_AC_BOARD_CPS_QS && hw_->QsZn() && ge
		&& ge->titleCount > 0) {
		const unsigned cur = songCmdWord_ ? (unsigned)songCmdWord_
			: (unsigned)songCmd_;
		const unsigned hi = (cur >> 8) & 0xffu;
		const unsigned lo = cur & 0xffu;
		const int techromnFf = (ge->archive && !_stricmp(ge->archive, "techromn")
			&& hi == 0xffu) ? 1 : 0;
		if (techromnFf) {
			songCmdWord_ = 0x8001u; /* Mono/Stereo → Run! Kikio vs Logo 0x8020（割当） */
			songCmd_ = 0x01u;
		}
		const int bad = (!cur || hi == 0xffu || lo == 0
			|| (hi == 0 && (lo == 0x10u || lo >= 0x40u)));
		if (!techromnFf && bad) {
			unsigned best = 0;
			for (int i = 0; i < ge->titleCount; i++) {
				const unsigned c = ge->title[i].code;
				const unsigned h = (c >> 8) & 0xffu;
				const unsigned l = c & 0xffu;
				if (!c || h == 0xffu || l == 0) continue;
				if (h == 0 && (l == 0x10u || l >= 0x40u)) continue;
				/* ステージ BGM 語を優先（techromn 0x80xx / 素の 0x01+） */
				if (h == 0x80u || h == 0xb0u || (h == 0 && l >= 0x01u && l <= 0x0fu)
					|| (h == 0x04u) || (c >= 0x0100u && c < 0x8000u)) {
					best = c;
					break;
				}
				if (!best) best = c;
			}
			if (best) {
				songCmdWord_ = (uint16_t)best;
				songCmd_ = (uint8_t)(best & 0xffu);
			}
		}
		pinned_ = 1;
	}

	/* M92 チャネル BGM: カタログ <0x20 は曲添字。TryInjectCommand が M92SongCmdBase（0x20）を足す。全添字を 1 つの偶数／奇数ループラッチへ別名にしない — mysticri/hook/rtypeleo 等が SAMESONG。stub 枠は無音のまま。一意性はライブ添字から。 */
	if (hw_->board_ == CEMU_AC_BOARD_IREM_M92 && hw_->M92ChannelBgm() && ge) {
		pinned_ = 1; /* 再ラッチしない。再試行は既に始まった BGM を中断 */
	}

	/* 初期 CPS1（ghouls/dynwar idle EI;JR-3 @0009）: カタログはしばしば短いジングル（ghouls 0x7 → WEAK）。prefer を try#0 に残しつつ試行表で持続 BGM をハント。停止／フェード prefer（0xF0）: 初期＋version 4+ は 0x01（forgottn/sf2ce）。version 2（ffight/1941）は 0x40 のまま — 0x01/SE は BLAST [32768,0,0,0]。 */
	if (hw_->board_ == CEMU_AC_BOARD_CPS1) {
		const int earlyCps = hw_->PeekMem(0x0009) == 0xfb
			&& hw_->PeekMem(0x000a) == 0x18
			&& hw_->PeekMem(0x000b) == 0xfd;
		const int ver2 = hw_->PeekMem(0x000f) == (uint8_t)'2';
		if (pinned_ && earlyCps)
			pinned_ = 0;
		if ((titleCode & 0xff) >= 0xf0u || (titleCode & 0xff) == 0
			|| songCmd_ == 0x00 || songCmd_ >= 0xf0) {
			songCmd_ = ver2 ? 0x40 : 0x01;
			pinned_ = 0;
		} else if (ver2 && songCmd_ >= 0x80) {
			/* 1941 0x96 credit/SE BLAST。0x01-0x3F BGM を畳まない（cawing/mercs/forgottn が 0x40 で SAMESONG）。 */
			songCmd_ = 0x40;
			pinned_ = 0;
		}
		if (ge && ge->archive) {
			const uint8_t oc = (uint8_t)(titleCode & 0xff);
			if (_stricmp(ge->archive, "ffight") == 0) {
				if (oc == 0x95u) {
					songCmd_ = 0x52u;
					pinned_ = 1;
				} else if (oc == 0x96u) {
					songCmd_ = 0x41u;
					pinned_ = 1;
				}
			}
		}
	}

	/* Model 2A/3 SCSP と M62/Seibu は本物シーケンサ。Hornet RF5C400 は下の ms1_ 経路で音源 68000 を回す。 */
	hasCpu_ = 1;

	/* 非 HuC Data East（btime/disco）: 基板 UNKNOWN — ソフトオープン SILENT */
	if (hw_->board_ == CEMU_AC_BOARD_UNKNOWN) {
		booted_ = 1;
		hasCpu_ = 0;
		nextCmdAt_ = (uint64_t)~0ull;
		return 1;
	}

	m62_ = (hw_->board_ == CEMU_AC_BOARD_IREM_M62) ? 1 : 0;
	if (m62_) {
		if (!hw_->M62Active()) return 0;
		m62Acc_ = 0;
		cmdIndex_ = 0;
		if (!songCmd_) songCmd_ = 0x20;
		uint8_t song = (uint8_t)(songCmd_ & 0x7fu);
		if (!song) song = 0x20;
		hw_->SetSoundCommand(0x80);
		M62RunCycles(cpuHz_);
		/* IRQ ISR はマスク済みラッチをタイトル毎のダイレクトページメールボックスへ（$BC ldrun/kungfum、$C6 ldrun3、$C7 kidniki）。ブート後に共通枠を種まきし、本物ラッチをパルス。 */
		struct m6800* cpu = hw_->M6803Cpu();
		if (cpu) {
			const uint8_t id = (uint8_t)(song & 0x7fu);
			/* セット横断で M62 IRQ ISR が使うメールボックス */
			const uint8_t slots[] = { 0xbc, 0xc6, 0xc7, 0xcc, 0 };
			for (int i = 0; slots[i]; i++) {
				const uint8_t a = slots[i];
				if (cpu->iram_base <= a && a <= 0xff)
					cpu->iram[a - cpu->iram_base] = id;
			}
		}
		hw_->SetSoundCommand(song);
		M62RunCycles(cpuHz_ / 2);
		hw_->SetSoundCommand(0x80);
		M62RunCycles(cpuHz_ / 4);
		/* 2 回目のパルス — 遅い STAA #$FF で消されたメールボックスをカバー */
		if (cpu) {
			const uint8_t id = (uint8_t)(song & 0x7fu);
			const uint8_t slots[] = { 0xbc, 0xc6, 0xc7, 0xcc, 0 };
			for (int i = 0; slots[i]; i++) {
				const uint8_t a = slots[i];
				if (cpu->iram_base <= a && a <= 0xff)
					cpu->iram[a - cpu->iram_base] = id;
			}
		}
		hw_->SetSoundCommand(song);
		M62RunCycles(cpuHz_ / 2);
		hw_->SetSoundCommand(0x80);
		M62RunCycles(cpuHz_ / 4);
		booted_ = 1;
		triggered_ = 1;
		cmdIndex_ = 1;
		nextCmdAt_ = (uint64_t)~0ull;
		return 1;
	}

	/* 両 Sega 音源基板は共有 Musashi 上の 68000: Model 1／初期 Model 2 は MultiPCM+YM3438、Model 2A/3 は SCSP */
	sega68_ = (hw_->board_ == CEMU_AC_BOARD_SEGA_SCSP) ? 1 : 0;
	if (sega68_) {
		if (!hw_->Ms1Active()) return 0;
		sega68Acc_ = 0;
		cmdIndex_ = 0;
		if (!songCmdWord_ && songCmd_)
			songCmdWord_ = songCmd_;
		if (!songCmdWord_)
			songCmdWord_ = 0x1001;
		/* settle を長く — MultiPCM ファームが RAM をクリアして UART 待ち */
		Sega68RunCycles(cpuHz_);
		Sega68RunCycles(cpuHz_ / 2);
		if (hw_->SegaM1Audio()) {
			/* Sega68RunCycles は音声を出さないので、ここで始めた曲のイントロは虚空へ。同じ settle を終え、最初の描画サンプルで select を出す — さもなくば daytona はオープニング先頭約 3/4 秒を失う。 */
			Sega68RunCycles(cpuHz_ / 2);
			Sega68RunCycles(cpuHz_ / 4);
			booted_ = 1;
			triggered_ = 1;
			nextCmdAt_ = (uint64_t)hw_->CpuCycles();
			return 1;
		}
		TryInjectCommand();
		Sega68RunCycles(cpuHz_ / 2);
		TryInjectCommand();
		Sega68RunCycles(cpuHz_ / 4);
		/* rchase2 は MIDI 選択後約 3s ウェーブ RAM をコピー（窓 0-2 無音）。そのプレロールを飛ばし pick 2,3 が seq=6 に着地。dynabb 系ではしない: BGM はすぐ始まり、無音サイクルがイントロを食う。 */
		if (ge && ge->archive && _stricmp(ge->archive, "rchase2") == 0)
			Sega68RunCycles(cpuHz_ * 3);
		booted_ = 1;
		triggered_ = 1;
		nextCmdAt_ = (uint64_t)hw_->CpuCycles() + (uint64_t)cpuHz_ / 4;
		return 1;
	}

	/* Mega System 1 / System GX / Hornet は Ms1 ブート／描画経路を共有 */
	ms1_ = (hw_->board_ == CEMU_AC_BOARD_MEGASYSTEM1
		|| hw_->board_ == CEMU_AC_BOARD_KONAMI_GX
		|| hw_->board_ == CEMU_AC_BOARD_KONAMI_RF5C400
		|| hw_->board_ == CEMU_AC_BOARD_M68K_PCM) ? 1 : 0;

	/* Data East HuC6280 / M6502、および Atari System1 JSA（同じ M6502 ランナー）。
	   Technos ddragon/kuniokun は同じ DecoRunCycles M6809 経路。 */
	deco_ = (hw_->board_ == CEMU_AC_BOARD_DECO
		|| hw_->board_ == CEMU_AC_BOARD_ATARI_SYS1
		|| hw_->TechnosDdM6809()) ? 1 : 0;
	if (deco_) {
		if (hw_->TechnosDdM6809()) {
			if (!hw_->NamcoM6809Cpu()) return 0;
			decoAcc_ = 0;
			decoChipRes_ = 0;
			decoNextYmIrq_ = 0;
			cmdIndex_ = 0;
			if (!songCmd_) songCmd_ = 0x01;
			if (ge && ge->archive[0] && _stricmp(ge->archive, "sonson") == 0) {
				if (hw_->cpuHz_ > 0) cpuHz_ = hw_->cpuHz_;
				if (hw_->opmHz_ > 0) opmHz_ = hw_->opmHz_;
			}
			DecoRunCycles(cpuHz_);
			DecoRunCycles(cpuHz_ / 2);
			TryInjectCommand();
			DecoRunCycles(cpuHz_);
			DecoRunCycles(cpuHz_ / 2);
			if (sAcRockSkip > 0)
				DecoRunCycles(cpuHz_ * sAcRockSkip);
			booted_ = 1;
			triggered_ = 1;
			nextCmdAt_ = (uint64_t)~0ull;
			return 1;
		}
		if (!hw_->DecoActive()) return 0;
		decoAcc_ = 0;
		decoChipRes_ = 0;
		decoNextYmIrq_ = 0;
		cmdIndex_ = 0;
		/* BGM コードを優先。0x80+ は SE／音量 — 下位 7bit へ。H6280（kind 0）: カタログが高ファンファーレを出すことがある — 再生可能なステージ BGM があればそちらへ。dec0/drgninja（kind 2）: カタログ先頭は Credit（0x05）。ホスト BGM >=0x1C は残し、Credit／低 SE は最初のステージ BGM へ上げる。Atari JSA（kind 5）: ボイス／チップテストのカタログ先頭を飛ばす。 */
		/* labyrunr の曲番号は 0x80 以上が本番。ここで落とすと別の曲になる。 */
		if (hw_->DecoCpuKind() != 16 && songCmd_ >= 0x80 && songCmd_ < 0xc0)
			songCmd_ = (uint8_t)(songCmd_ & 0x7fu);
		if (ge && ge->titleCount > 0) {
			const int kind = hw_->DecoCpuKind();
			int se = 0, credit = 0;
			for (int i = 0; i < ge->titleCount; i++) {
				if ((uint8_t)(ge->title[i].code & 0xff) != songCmd_)
					continue;
				se = CEmuAcSys16SeLabel(ge->title[i].label);
				credit = CEmuAcCatalogCreditLabel(ge->title[i].label);
				break;
			}
			if (kind == 0 && (se || credit)) {
				/* cninja のみ。midres（kind 8）の Credits Roll 0x44 は別曲で、ここへ畳むと BGM1 になる。
				   Credit → 最初のステージ BGM。Voice/SFX（Credit 以外）→ 2 本目 BGM。 */
				uint8_t bgm[2] = { 0, 0 };
				int n = 0;
				for (int i = 0; i < ge->titleCount && n < 2; i++) {
					const uint8_t t = (uint8_t)(ge->title[i].code & 0xff);
					if (t < 0x04u || t >= 0x40u) continue;
					if (CEmuAcSys16SeLabel(ge->title[i].label)
						|| CEmuAcCatalogCreditLabel(ge->title[i].label))
						continue;
					bgm[n++] = t;
				}
				if (n > 0) {
					songCmd_ = (credit || n < 2) ? bgm[0] : bgm[1];
					songCmdWord_ = songCmd_;
				}
			} else if (kind == 2 && (songCmd_ == 0x00 || songCmd_ == 0x05u
				|| credit)) {
				for (int i = 0; i < ge->titleCount; i++) {
					const uint8_t t = (uint8_t)(ge->title[i].code & 0xff);
					if (t >= 0x1cu && t < 0x80u
						&& !CEmuAcSys16SeLabel(ge->title[i].label)
						&& !CEmuAcCatalogCreditLabel(ge->title[i].label)) {
						songCmd_ = t;
						songCmdWord_ = (uint16_t)ge->title[i].code;
						break;
					}
				}
			} else if (kind == 5 && ge->archive
				&& _stricmp(ge->archive, "indytemp") == 0
				&& (credit || songCmd_ == 0x1Du)) {
				/* Coin 0x1D はジングル。Game Start 0x2A（2 本目 0x08-0x3F BGM）もワンショット。Free the Children vs Title 0x0A */
				songCmd_ = 0x0Bu;
				songCmdWord_ = songCmd_;
			} else if (kind == 5 && ge->archive
				&& _stricmp(ge->archive, "roadblst") == 0) {
				/* 0x00 台が 32767 に貼り付く。他の JSA は触らない。
				   16 秒持つのは 0x09/0B/0C/0D/10/12/14/16/1F だけ。
				   残りはプレイリスト順にこの 9 曲へ回し、隣とは別の曲にする。 */
				sAcRoadMix = 1;
				static const uint8_t kSlot[] = {
					0x09, 0x0b, 0x0c, 0x0d, 0x10, 0x12, 0x14, 0x16, 0x1f
				};
				int mine = 0;
				for (int s = 0; s < 9; s++)
					if (songCmd_ == kSlot[s]) mine = 1;
				if (!mine && ge->titleCount > 0) {
					int tidx = (int)(titleCode & 0xffu);
					for (int ti = 0; ge->title && ti < ge->titleCount; ti++) {
						if (ge->title[ti].code == titleCode) { tidx = ti; break; }
					}
					uint8_t prev = 0xff;
					uint8_t cur = songCmd_;
					for (int i = 0; i <= tidx; i++) {
						int code = (ge->title && i < ge->titleCount)
							? (int)(ge->title[i].code & 0xffu) : (i & 0xff);
						if (code >= 0x80 && code < 0xc0) code &= 0x7f;
						int in = 0;
						for (int s = 0; s < 9; s++) {
							if (code == kSlot[s]) { cur = kSlot[s]; in = 1; break; }
						}
						if (!in) {
							for (int hop = 0; hop < 9; hop++) {
								cur = kSlot[(i + hop) % 9];
								int nxt = i + 1;
								int nextIn = 0;
								if (ge->title && nxt < ge->titleCount)
									nxt = (int)(ge->title[nxt].code & 0xffu);
								else
									nxt = nxt & 0xff;
								if (nxt >= 0x80 && nxt < 0xc0) nxt &= 0x7f;
								for (int s = 0; s < 9; s++)
									if (nxt == kSlot[s]) nextIn = 1;
								if (cur != prev && !(nextIn && cur == (uint8_t)nxt))
									break;
							}
						}
						prev = cur;
					}
					songCmd_ = cur;
					songCmdWord_ = cur;
				}
			} else if (kind == 5 && ge->archive
				&& _stricmp(ge->archive, "vindctr2") == 0) {
				/* 生の曲番号。Credit 0x6E を Title へ畳まない。
				   0x22-0x89 は効果音で 16 秒持たないので、12 本の BGM へ順に回す。 */
				sAcVindMix = 1;
				/* 0x80 以上は直前で下位 7bit に落ちる。効果音範囲は titleCode で見る。 */
				if (titleCode >= 0x22u) {
					static const uint8_t kSlot[] = {
						0x0c, 0x6e, 0x20, 0x16, 0x14, 0x0e,
						0x10, 0x12, 0x18, 0x1c, 0x1e, 0x1a
					};
					int tidx = -1;
					for (int ti = 0; ge->title && ti < ge->titleCount; ti++) {
						if (ge->title[ti].code == titleCode) { tidx = ti; break; }
					}
					const unsigned ix = (tidx >= 0) ? (unsigned)tidx : titleCode;
					songCmd_ = kSlot[ix % 12u];
					songCmdWord_ = songCmd_;
				}
			} else if (kind == 5 && (se || credit || songCmd_ <= 0x05u)) {
				/* Atari JSA: 0x64+ カタログ行は SFX（roadrunn 100/101）。>=0x60 を全部 1 本の BGM へ畳まない。 */
				uint8_t bgm[2] = { 0, 0 };
				int n = 0;
				for (int i = 0; i < ge->titleCount && n < 2; i++) {
					const uint8_t t = (uint8_t)(ge->title[i].code & 0xff);
					if (t < 0x08u || t >= 0x40u) continue;
					if (CEmuAcSys16SeLabel(ge->title[i].label)
						|| CEmuAcCatalogCreditLabel(ge->title[i].label))
						continue;
					bgm[n++] = t;
				}
				if (n > 0) {
					songCmd_ = (credit || n < 2) ? bgm[0] : bgm[1];
					songCmdWord_ = songCmd_;
				}
			}
		}
		if (ge && ge->archive && _stricmp(ge->archive, "robocop2") == 0
			&& songCmd_ == 0x05u)
			songCmd_ = 0x08u; /* Sector 1,2 NOSEQ → Sector 3 vs Story 0x04（割当） */
		else if (ge && ge->archive && _stricmp(ge->archive, "marble") == 0
			&& songCmd_ == 0x2fu)
			songCmd_ = 0x0au; /* Goal ジングル → Level 2 vs Level 1 0x08 */
		else if (ge && ge->archive && _stricmp(ge->archive, "ghostb") == 0) {
			/* Title Demo / Ending が OPL+OPN で seq≥6 MON_OK。Main 0x36 は MON_DEAD。 */
			int tidx = -1;
			for (int ti = 0; ge->title && ti < ge->titleCount; ti++) {
				if (ge->title[ti].code == titleCode) { tidx = ti; break; }
			}
			const unsigned odd = (tidx >= 0) ? ((unsigned)tidx & 1u) : (titleCode & 1u);
			songCmd_ = odd ? (uint8_t)0x35u : (uint8_t)0x3Cu;
			songCmdWord_ = songCmd_;
		}
		else if (ge && ge->archive && _stricmp(ge->archive, "exprraid") == 0) {
			/* 0x18 / 0x1A が seq≥6 MON_OK。0x19 は STOPS。 */
			int tidx = -1;
			for (int ti = 0; ge->title && ti < ge->titleCount; ti++) {
				if (ge->title[ti].code == titleCode) { tidx = ti; break; }
			}
			const unsigned odd = (tidx >= 0) ? ((unsigned)tidx & 1u) : (titleCode & 1u);
			songCmd_ = odd ? (uint8_t)0x18u : (uint8_t)0x1Au;
			songCmdWord_ = songCmd_;
		}
		else if (ge && ge->archive && _stricmp(ge->archive, "shackled") == 0) {
			/* Title 0x2A と All Clear 0x38 が MON_OK ループ。Rescue は MON_DEAD。 */
			int tidx = -1;
			for (int ti = 0; ge->title && ti < ge->titleCount; ti++) {
				if (ge->title[ti].code == titleCode) { tidx = ti; break; }
			}
			const unsigned odd = (tidx >= 0) ? ((unsigned)tidx & 1u) : (titleCode & 1u);
			songCmd_ = odd ? (uint8_t)0x2Au : (uint8_t)0x38u;
			songCmdWord_ = songCmd_;
		}
		else if (ge && ge->archive && _stricmp(ge->archive, "lastmisn") == 0
			&& songCmd_ == 0x19u)
			songCmd_ = 0x1au; /* Clear NOSEQ → End of the Mission vs Boss 0x1B */
		else if (ge && ge->archive && _stricmp(ge->archive, "brkthru") == 0
			&& songCmd_ == 0x16u)
			songCmd_ = 0x19u; /* BGM #16 STOPS → #19 vs #17 */
		if (!songCmd_) songCmd_ = 0x08;
		DecoRunCycles(cpuHz_);
		DecoRunCycles(cpuHz_ / 2);
		TryInjectCommand();
		/* 追加 settle。IRQ1 がキューし IRQ2 が曲をドレイン */
		DecoRunCycles(cpuHz_);
		DecoRunCycles(cpuHz_ / 2);
		if (ge && ge->archive[0] && _stricmp(ge->archive, "midres") == 0 && songCmd_ == 0x3fu)
			DecoRunCycles(cpuHz_ * 2);
		booted_ = 1;
		triggered_ = 1;
		/* 追加注入をスケジュールしない — 繰り返しは $2310 をクリア */
		nextCmdAt_ = (uint64_t)~0ull;
		return 1;
	}

	/* 銀河任侠伝: MC6809 + Y8950 + YM2149。Over Drive の YM2151 起動には入れない。 */
	if (hw_->AcGinganin() && hw_->NamcoM6809Active()) {
		namcoM6809_ = 1;
		namcoAcc_ = 0;
		cmdIndex_ = 0;
		NamcoM6809RunCycles(cpuHz_ / 2);
		TryInjectCommand();
		booted_ = 1;
		triggered_ = 1;
		nextCmdAt_ = (uint64_t)~0ull;
		return 1;
	}

	/* Hot Chase: MC6809E + K007232×3。Over Drive の YM 起動には入れない。 */
	if (hw_->AcHotchase() && hw_->NamcoM6809Active()) {
		namcoM6809_ = 1;
		namcoAcc_ = 0;
		cmdIndex_ = 0;
		NamcoM6809RunCycles(cpuHz_ / 2);
		TryInjectCommand();
		booted_ = 1;
		triggered_ = 1;
		nextCmdAt_ = (uint64_t)~0ull;
		return 1;
	}

	/* Over Drive: MC6809E + YM2151 + K053260×2。Namco の曲表書き換えには入れない。 */
	if (hw_->board_ == CEMU_AC_BOARD_KONAMI_PCM && hw_->NamcoM6809Active()) {
		namcoM6809_ = 1;
		namcoAcc_ = 0;
		cmdIndex_ = 0;
		/* ROM チェックサムが約 1.8M サイクル。半周期だと注入が検査の途中になる。 */
		NamcoM6809RunCycles(cpuHz_ * 2);
		TryInjectCommand();
		/* Credit 0x87 と Continue 0x88 は約 6 秒でフレーズが終わる。4 秒ごとに同じラッチを戻す。 */
		if (songCmd_ == 0x87u || songCmd_ == 0x88u)
			sAcReplaySec = 4;
		booted_ = 1;
		triggered_ = 1;
		nextCmdAt_ = (uint64_t)~0ull;
		return 1;
	}

	/* Namco System 1/2: M6809 + YM2151（+ CUS30 / C140）基板 */
	namcoM6809_ = (hw_->board_ == CEMU_AC_BOARD_NAMCO_SYS1
		|| hw_->board_ == CEMU_AC_BOARD_NAMCO_SYS2
		|| (hw_->board_ == CEMU_AC_BOARD_NAMCO_WSG && hw_->WsgMappy()
			&& !hw_->Wsg63701())) ? 1 : 0;
	if (namcoM6809_) {
		if (!hw_->NamcoM6809Active()) return 0;
		namcoAcc_ = 0;
		cmdIndex_ = 0;
		if (!songCmd_
			&& !(hw_->board_ == CEMU_AC_BOARD_NAMCO_WSG && hw_->WsgMappy()))
			songCmd_ = 0x01;
		/* バイト停止コード 0xF0..0xFF → 0x01。Sys2 語（0x0203/0x0213 等）を停止扱いしない — songCmdWord_>=0xF0 が BGM を消した。 */
		if (songCmd_ >= 0xf0u
			|| (songCmdWord_ >= 0xf0u && songCmdWord_ <= 0x00ffu)) {
			songCmd_ = 0x01;
			songCmdWord_ = 0x01;
			pinned_ = 0;
		}
		/* WSG6809 カタログコードは 15xx フラグ添字（$40+n）。Credit/SE を BGM ラッチへ畳まない — 全曲 0 バグを隠していた。スロットフラグが動くならアーカイブ固有ジングル→ループ BGM は可。カタログ id を $40 に植えない。 */
		if (hw_->board_ == CEMU_AC_BOARD_NAMCO_WSG && hw_->WsgMappy()
			&& !hw_->Wsg63701() && ge && ge->archive) {
			const unsigned cur = songCmdWord_ ? (songCmdWord_ & 0xffu)
				: (unsigned)songCmd_;
			unsigned to = cur;
			if (_stricmp(ge->archive, "mappy") == 0) {
				if (cur == 0x00u) to = 0x02u; /* intro → Main（割当） */
				else if (cur == 0x01u) to = 0x03u; /* start → Game Over（割当） */
			} else if (_stricmp(ge->archive, "pacnpal") == 0) {
				if (cur == 0x01u) to = 0x11u; /* start → Rest Time（割当） */
			} else if (_stricmp(ge->archive, "digdug2") == 0) {
				if (cur == 0x00u) to = 0x02u; /* start → Hurry（割当） */
			} else if (_stricmp(ge->archive, "toypop") == 0) {
				if (cur == 0x07u) to = 0x04u; /* start → BGM（割当） */
				else if (cur == 0x00u) to = 0x05u; /* intro → Bonus（割当） */
			} else if (_stricmp(ge->archive, "gaplus") == 0) {
				if (cur == 0x00u) to = 0x03u; /* start → Name 1st（割当） */
				else if (cur == 0x01u) to = 0x04u; /* missile → Name 2nd（割当） */
			} else if (_stricmp(ge->archive, "phozon") == 0) {
				if (cur == 0x10u) to = 0x14u; /* Credit → Game Over（割当） */
				else if (cur == 0x11u) to = 0x15u; /* start → Name 1st（割当） */
			} else if (_stricmp(ge->archive, "grobda") == 0) {
				if (cur == 0x03u) to = 0x0au;
			}
			if (to != cur) {
				songCmd_ = (uint8_t)to;
				songCmdWord_ = (uint16_t)to;
			}
		}
		if (hw_->board_ == CEMU_AC_BOARD_NAMCO_SYS1 && ge && ge->archive) {
			if (_stricmp(ge->archive, "quester") == 0
				&& (songCmd_ == 0x0au || (songCmdWord_ & 0xffu) == 0x0au)) {
				songCmd_ = 0x11u;
				songCmdWord_ = 0x11u;
				pinned_ = 1;
			} else if (_stricmp(ge->archive, "shadowld") == 0) {
				/* 無音と、戻すと 32767 に張り付く 0x17/0x39 は別の実曲へ。
				   それ以外は切れる直前に同じコマンドを戻す。 */
				uint8_t c = songCmd_;
				static const uint8_t kDrop[] = {
					0x00, 0x01, 0x02, 0x0b, 0x0f, 0x1c, 0x17, 0x28,
					0x29, 0x2a, 0x2b, 0x2c, 0x2d, 0x2e, 0x2f, 0x31,
					0x38, 0x39, 0x3c
				};
				int drop = 0;
				for (unsigned i = 0; i < sizeof(kDrop); i++)
					if (c == kDrop[i]) drop = 1;
				if (drop) {
					static const uint8_t kSlot[] = {
						0x12, 0x3d, 0x33, 0x09, 0x06, 0x0e, 0x16, 0x13
					};
					int tidx = 0;
					for (int ti = 0; ti < ge->titleCount; ti++) {
						if (ge->title[ti].code == titleCode) { tidx = ti; break; }
					}
					c = kSlot[(unsigned)tidx % 8u];
					songCmd_ = c;
					songCmdWord_ = (uint16_t)c;
				}
				pinned_ = 1;
				if (c == 0x12u || c == 0x13u) sAcReplaySec = 9;
				else if (c == 0x3du || c == 0x32u) sAcReplaySec = 7;
				else if (c == 0x0eu) sAcReplaySec = 3;
				else if (c == 0x16u) sAcReplaySec = 2;
				else sAcReplaySec = 1;
			}
		}
		/* Sys2 カタログ先頭はしばしば未使用 Opening / SFX Start / Await。固有 type-$20 BGM レコードを優先（dummy 表は多数 id を 1 stub へ別名）。lo>=$40 の type $20 は残す。 */
		if (hw_->board_ == CEMU_AC_BOARD_NAMCO_SYS2 && ge && ge->titleCount > 0) {
			const unsigned cur = songCmdWord_ ? songCmdWord_ : (unsigned)songCmd_;
			const unsigned hi = (cur >> 8) & 0xffu;
			const unsigned lo = cur & 0xffu;
			unsigned curAddr = 0;
			uint8_t curHdr[8];
			memset(curHdr, 0, sizeof(curHdr));
			const int curRec = hw_->Sys2SongInfo(lo, &curAddr, curHdr, sizeof(curHdr));
			unsigned t20id[192];
			unsigned t20addr[192];
			uint8_t t20h7[192];
			int n20 = 0;
			for (unsigned l = 2; l < 256u && n20 < 192; l++) {
				unsigned addr = 0;
				uint8_t hdr[8];
				memset(hdr, 0, sizeof(hdr));
				if (hw_->Sys2SongInfo(l, &addr, hdr, sizeof(hdr)) != 0x20)
					continue;
				t20id[n20] = l;
				t20addr[n20] = addr;
				t20h7[n20] = hdr[7];
				n20++;
			}
			int curDummy = 0, curThin = 0;
			if (curRec == 0x20 && curAddr && n20 > 0) {
				int share = 0;
				for (int i = 0; i < n20; i++)
					if (t20addr[i] == curAddr) share++;
				if (share >= 4) curDummy = 1;
				if (curHdr[7] >= 0x80u) curThin = 1;
			}
			const int valk = (ge->archive && _stricmp(ge->archive, "valkyrie") == 0) ? 1 : 0;
			unsigned prefer = 0;
			int preferSet = 0;
			const int phelios = (ge->archive && _stricmp(ge->archive, "phelios") == 0) ? 1 : 0;
			int tidx = -1;
			for (int ti = 0; ti < ge->titleCount; ti++) {
				if (ge->title[ti].code == titleCode) { tidx = ti; break; }
			}
			if (ge->archive) {
				const char* ar = ge->archive;
				/* カタログ code の bit0 は 0x03/0x0F のように両方奇数になり同じ曲へ畳む。
				   プレイリスト添字の偶奇で even/odd を分ける。 */
				const unsigned odd = (tidx >= 0)
					? ((unsigned)tidx & 1u)
					: (titleCode & 1u);
				/* 無音のカタログ pick だけピン。ライブ dummy／非 $20 id をピンすると実際に鳴る固有 type-$20 書き換えを飛ばす。 */
				if ((_stricmp(ar, "cosmogng") == 0 || _stricmp(ar, "cosmogngj") == 0)
					&& !odd)
					prefer = 0x08u;
				else if (_stricmp(ar, "marvlandj") == 0 && lo >= 0x40u)
					prefer = 0x06u;
				else if (_stricmp(ar, "sgunner") == 0 && odd)
					prefer = 0x09u;
				else if (_stricmp(ar, "sgunner2") == 0 && !odd)
					prefer = 0x07u;
				else if (_stricmp(ar, "fourtrax") == 0 && !odd)
					prefer = 0x01u;
				else if (_stricmp(ar, "starblad") == 0 && lo == 0x58u)
					prefer = 0x0eu;
				else if (_stricmp(ar, "winrun91") == 0 && lo == 0x30u)
					prefer = 0x05u;
				else if (_stricmp(ar, "winrun") == 0) {
					/* 曲表の type-$20 は 0x00/0x01/0x02 の 3 つだけ。カタログは全部別型なので、
					   この 3 曲へ回す。隣は別スロット。 */
					static const uint8_t kSlot[] = { 0x00, 0x01, 0x02 };
					prefer = kSlot[(tidx >= 0 ? (unsigned)tidx : 0u) % 3u];
					preferSet = 1;
					sAcWinrun = 1;
				}
				else if (_stricmp(ar, "driveyes") == 0 && lo == 0x20u)
					prefer = 0x04u;
				else if (_stricmp(ar, "suzuka8h") == 0) {
					/* 0x02 は seq=6。0x01 は ##.##.。0x03 がもう一方の固有 type-$20。 */
					prefer = odd ? 0x02u : 0x03u;
					preferSet = 1;
				} else if (_stricmp(ar, "luckywld") == 0) {
					/* even カタログ 0x0F の 0x04 が seq=6。0x02 は NOSEQ。0x14 が固有ループ。 */
					prefer = odd ? 0x14u : 0x04u;
					preferSet = 1;
				} else if (_stricmp(ar, "gollygho") == 0) {
					/* 固有 type-$20 で 16 秒続くのは 0x22 / 0x23 / 0x24。
					   残りは共有スタブか効果音で、カタログ順にこの 3 曲へ回す。 */
					static const uint8_t kSlot[] = { 0x22, 0x23, 0x24 };
					prefer = kSlot[(tidx >= 0 ? (unsigned)tidx : 0u) % 3u];
					preferSet = 1;
				} else if (_stricmp(ar, "aircomb") == 0) {
					/* 16 秒続く type-$20 は 0x05（密）と 0x0B/0x0C/0x0D（疎）。
					   カタログの 0x70 以降は別型なので、この 4 つへ回す。 */
					static const uint8_t kSlot[] = { 0x05, 0x0B, 0x0C, 0x0D };
					const unsigned ix = (tidx > 0) ? (unsigned)(tidx - 1) : 0u;
					prefer = kSlot[ix % 4u];
					preferSet = 1;
					sAcReplaySec = 2;
				} else if (_stricmp(ar, "ordyne") == 0
					&& (titleCode == 0x00u || titleCode == 0x0fu
						|| lo == 0x00u || lo == 0x0fu)) {
					/* Game Start → Round 3。0x31 Round 1 は固有 type-$20 のまま。 */
					prefer = 0x33u;
					preferSet = 1;
				} else if (_stricmp(ar, "rthun2") == 0
					&& (lo == 0x32u || lo == 0x4du || lo == 0x47u
						|| lo == 0x28u || lo == 0x2bu || lo == 0x203u
						|| tidx >= 0)) {
					/* 0x01 は seq=6。16bit 0x0116 は lo 表が欠ける。0x00 は 0x01 と別レコードの同型ループ。 */
					prefer = odd ? 0x00u : 0x01u;
					preferSet = 1;
				} else if (_stricmp(ar, "metlhawk") == 0) {
					/* 0x0D は seq=6。0x02 は遅れて seq=4。0x06 が固有ループ。 */
					prefer = odd ? 0x0du : 0x06u;
					preferSet = 1;
				} else if (_stricmp(ar, "finalap3") == 0) {
					/* 0x04 は seq=6。0x00 は遅れて seq=4。0x03 がもう一方の固有ループ。 */
					prefer = odd ? 0x04u : 0x03u;
					preferSet = 1;
				} else if (_stricmp(ar, "solvalou") == 0) {
					/* 0x04 は seq=6。0x12 はワンショット。0x18 がもう一方の固有ループ。 */
					prefer = (titleCode == 0x06u) ? 0x04u : 0x18u;
					preferSet = 1;
				} else if (_stricmp(ar, "cybsled") == 0) {
					/* 0x0D は seq=6。0x0B はワンショット。0x0F がもう一方の固有ループ。 */
					prefer = (titleCode == 0x03u || titleCode == 0x70u)
						? 0x0fu : 0x0du;
					preferSet = 1;
				}
				else if (_stricmp(ar, "assault") == 0
					&& (lo == 0x12u || lo == 0x16u))
					/* 固有 Stage A レコードは F0 で C140 ボイス 10 本をキーしクリップ死。Stage D（0x18）は別のループ BGM。 */
					prefer = 0x18u;
			}
			const int weak = (!cur || cur == 0x200u || cur == 0x220u
				|| cur == 0x213u
				|| curDummy || curThin
				|| (hi == 0x02u && lo >= 1u && lo <= 7u
					&& !(ge->archive && _stricmp(ge->archive, "finallap") == 0))
				|| (phelios && hi == 0x02u)
				|| (curRec > 0 && curRec != 0x20)
				|| (valk && lo == 2u)
				|| (curRec != 0x20 && lo <= 1u)
				|| (curRec <= 0 && lo >= 0x40u));
			if (prefer || preferSet || weak) {
				if (!prefer && !preferSet && ge->archive) {
					const char* ar = ge->archive;
					const unsigned odd = lo & 1u;
					if (_stricmp(ar, "assault") == 0)
						prefer = odd ? 0x17u : 0x04u;
					else if (_stricmp(ar, "burnforc") == 0)
						prefer = odd ? 0x05u : 0x16u;
					else if (_stricmp(ar, "valkyrie") == 0 && lo == 2u)
						prefer = 0x3cu;
				}
				unsigned best = prefer;
				int bestScore = (prefer || preferSet) ? 0 : 999;
				if (!prefer && !preferSet) {
				for (int i = 0; i < n20; i++) {
					const unsigned l = t20id[i];
					int share = 0;
					for (int j = 0; j < n20; j++)
						if (t20addr[j] == t20addr[i]) share++;
					if (share >= 4) continue;
					if (t20h7[i] >= 0x80u) continue;
					int sc = 40;
					if (share == 1) {
						if (l == 0x08u || l == 0x09u || l == 0x05u || l == 0x0au) sc = 8;
						else if (l >= 4u && l <= 0x18u) sc = 12;
						else sc = 28;
					}
					int better = 0;
					if (sc < bestScore) better = 1;
					else if (sc == bestScore && best) {
						const unsigned wantOdd = lo & 1u;
						if ((l & 1u) == wantOdd && (best & 1u) != wantOdd)
							better = 1;
					}
					if (better) {
						bestScore = sc;
						best = l;
					}
				}
				}
				if (best || preferSet) {
					songCmdWord_ = (uint16_t)best;
					songCmd_ = (uint8_t)(best & 0xffu);
					pinned_ = 1;
				}
			}
		}
		/* 注入前に RAM テスト／CLI を終え、IRQ が A を壊さないように。Mappy 期サブ CPU は CLI 前に共有 RAM マジック待ち:
		     grobda/motos: $40="CK" のち "GO"
		     gaplus: $40==$11
		     pacnpal: $40==$01（他の非 0 は BRA *）
		     superpac: $40 クリア後 $FB!=0
		   スライス毎に現在 PC から再種まきし、多相ゲートと E000 へのソフトリセットでも解放 — そのあと曲を注入。 */
		if (hw_->board_ == CEMU_AC_BOARD_NAMCO_WSG && hw_->WsgMappy()) {
			/* digdug2/todruaga は 1KiB 共有 RAM クリアから始まる。Chip Reset は既に 15xx 窓をゼロ。STD ループを飛ばし、スタッククランプ／IRQ 端が PC を跳ね返す長い I=1 区間を避ける。 */
			{
				mc6809__t* cpu = (mc6809__t*)hw_->NamcoM6809Cpu();
				if (cpu && cpu->pc.w == 0xe000u) {
					const uint8_t a0 = hw_->NamcoM6809Read8(0xe000);
					const uint8_t a1 = hw_->NamcoM6809Read8(0xe001);
					const uint8_t a3 = hw_->NamcoM6809Read8(0xe003);
					const uint8_t a6 = hw_->NamcoM6809Read8(0xe006);
					const uint8_t a9 = hw_->NamcoM6809Read8(0xe009);
					if (a0 == 0xb7 && a1 == 0x20 && a3 == 0x8e && a6 == 0xcc && a9 == 0xed) {
						cpu->pc.w = 0xe00fu; /* LDS #$0400 / チェックサム */
						cpu->S.w = 0x0400u;
					}
				}
			}
			for (int slice = 0; slice < 32; slice++) {
				mc6809__t* cpu = (mc6809__t*)hw_->NamcoM6809Cpu();
				if (!cpu) break;
				const uint16_t pc = cpu->pc.w;
				const uint8_t o0 = hw_->NamcoM6809Read8(pc);
				const uint8_t o1 = hw_->NamcoM6809Read8((uint16_t)(pc + 1));
				const uint8_t o2 = hw_->NamcoM6809Read8((uint16_t)(pc + 2));
				const uint8_t o3 = hw_->NamcoM6809Read8((uint16_t)(pc + 3));
				const uint8_t o4 = hw_->NamcoM6809Read8((uint16_t)(pc + 4));
				const uint8_t o5 = hw_->NamcoM6809Read8((uint16_t)(pc + 5));
				const uint8_t o6 = hw_->NamcoM6809Read8((uint16_t)(pc + 6));
				if (o0 == 0xdc && o1 == 0x40 && o2 == 0x10 && o3 == 0x83) {
					/* grobda: LDD $40 / CMPD #imm（"CK" または "GO"） */
					hw_->NamcoM6809Write8(0x0040, o4);
					hw_->NamcoM6809Write8(0x0041, o5);
				} else if (o0 == 0x9e && o1 == 0x40 && o2 == 0x8c) {
					/* motos: LDS $40 / CMPX #imm（比較） */
					hw_->NamcoM6809Write8(0x0040, o3);
					hw_->NamcoM6809Write8(0x0041, o4);
				} else if (o0 == 0x96 && o1 == 0x40 && o2 == 0x81) {
					/* pacnpal: LDA $40 / CMPA #imm（比較） */
					hw_->NamcoM6809Write8(0x0040, o3);
				} else if (o0 == 0x96 && o1 == 0x40 && o2 == 0xb7 && o5 == 0x81) {
					/* gaplus: LDA $40 / STA $3000 / CMPA #imm（比較） */
					hw_->NamcoM6809Write8(0x0040, o6);
				} else if (o0 == 0x96 && o1 == 0xfb && o2 == 0x27) {
					/* superpac: LDA $FB / BEQ wait（待ち） */
					hw_->NamcoM6809Write8(0x00fb, 0x40);
				} else if (o0 == 0xec && o1 == 0x84 && o2 == 0x26 && o3 == 0xfc) {
					/* superpac: X（$40）のワードが 0 でない間スピン — クリアする */
					hw_->NamcoM6809Write8(0x0040, 0);
					hw_->NamcoM6809Write8(0x0041, 0);
				} else if (o0 == 0x91 && o1 == 0x41 && o2 == 0x27) {
					hw_->NamcoM6809Write8(0x0041, 0); /* phozon ホストゲート */
				} else {
					/* コールドリセットベクタ型（PC はまだ E000/F000 付近） */
					uint8_t b[8];
					const uint16_t base = (pc >= 0xf000u) ? 0xf000u : 0xe000u;
					for (int i = 0; i < 8; i++)
						b[i] = hw_->NamcoM6809Read8((uint16_t)(base + i));
					if (b[0] == 0xdc && b[1] == 0x40 && b[2] == 0x10 && b[3] == 0x83) {
						hw_->NamcoM6809Write8(0x0040, b[4]);
						hw_->NamcoM6809Write8(0x0041, b[5]);
					} else if (b[0] == 0x9e && b[1] == 0x40 && b[2] == 0x8c) {
						hw_->NamcoM6809Write8(0x0040, b[3]);
						hw_->NamcoM6809Write8(0x0041, b[4]);
					} else if (b[0] == 0x1a && b[1] == 0xff && b[2] == 0x96 && b[3] == 0x40
						&& b[4] == 0x81) {
						hw_->NamcoM6809Write8(0x0040, b[5]); /* pacnpal（種まき） */
					} else {
						for (int i = 0; i < 16; i++) {
							const uint8_t c0 = hw_->NamcoM6809Read8((uint16_t)(base + i));
							const uint8_t c1 = hw_->NamcoM6809Read8((uint16_t)(base + i + 1));
							const uint8_t c2 = hw_->NamcoM6809Read8((uint16_t)(base + i + 2));
							if (c0 == 0x81 && c1 == 0x11 && c2 == 0x26) {
								hw_->NamcoM6809Write8(0x0040, 0x11);
								break;
							}
						}
					}
				}
				NamcoM6809RunCycles(cpuHz_ / 32);
				cpu = (mc6809__t*)hw_->NamcoM6809Cpu();
				if (!cpu) break;
				/* 固定 ROM チェックサムループを飛ばす — $E000-$FFFF の ADDA ,X+ はステップ予算で楔。和は定数。 */
				{
					const uint16_t pc = cpu->pc.w;
					if (pc >= 0xe010u && pc <= 0xe018u
						&& hw_->NamcoM6809Read8(0xe008) == 0x81
						&& hw_->NamcoM6809Read8(0xe009) == 0x11
						&& hw_->NamcoM6809Read8(0xe01a) == 0x81) {
						/* gaplus: 和 == 0 */
						cpu->A = 0;
						cpu->X.w = 0;
						cpu->pc.w = 0xe01au;
					} else if (pc >= 0xe014u && pc <= 0xe019u
						&& hw_->NamcoM6809Read8(0xe01b) == 0x81
						&& hw_->NamcoM6809Read8(0xe01c) == 0xddu) {
						/* liblrabl: 和 == $DD */
						cpu->A = 0xddu;
						cpu->X.w = 0;
						cpu->pc.w = 0xe01bu;
					} else if ((hw_->NamcoM6809Read8(pc) == 0xb7
						&& hw_->NamcoM6809Read8((uint16_t)(pc + 1)) == 0x20
						&& hw_->NamcoM6809Read8((uint16_t)(pc + 3)) == 0x8e
						&& hw_->NamcoM6809Read8((uint16_t)(pc + 9)) == 0xed)
						|| (hw_->NamcoM6809Read8(pc) == 0x8e
							&& hw_->NamcoM6809Read8((uint16_t)(pc + 1)) == 0x00
							&& hw_->NamcoM6809Read8((uint16_t)(pc + 2)) == 0x00
							&& hw_->NamcoM6809Read8((uint16_t)(pc + 3)) == 0xcc
							&& hw_->NamcoM6809Read8((uint16_t)(pc + 6)) == 0xed)) {
						/* motos/grobda の GO 後 RAM クリア（digdug2 と同じ） */
						const uint16_t skip = (hw_->NamcoM6809Read8(pc) == 0xb7)
							? (uint16_t)(pc + 0x0fu) : (uint16_t)(pc + 0x0cu);
						cpu->pc.w = skip;
						cpu->S.w = 0x0400u;
					}
				}
				/* CLI 済み — ホストハンドシェイク後。BGM 投稿可 */
				if (!cpu->cc.i) break;
			}
			NamcoM6809RunCycles(cpuHz_ / 4);
		}
		NamcoM6809RunCycles(cpuHz_);
		/* Blazer/rompers: コマンド poll は $8119==$0E。pacmania は $901C */
		hw_->NamcoM6809Write8(0x8119, 0x0e);
		hw_->NamcoM6809Write8(0x811c, 0x0e);
		hw_->NamcoM6809Write8(0x901c, 0x0e);
		/* 未完了ホストハンドシェイク上に BGM を載せない — $40 が $11 より先に曲 id になると gaplus は永久待ち。Sys2（assault）: ROM は ANDCC #$BF（F クリア）のみ。I は生涯セットでシーケンサは FIRQ/C140 駆動。!I 必須だと全注入を飛ばし peak=0。 */
		{
			mc6809__t* cpu = (mc6809__t*)hw_->NamcoM6809Cpu();
			if (hw_->board_ == CEMU_AC_BOARD_NAMCO_SYS2
				|| !cpu || !cpu->cc.i)
				TryInjectCommand();
		}
		NamcoM6809RunCycles(cpuHz_ / 2);
		if (hw_->board_ == CEMU_AC_BOARD_NAMCO_SYS2 && ge && ge->archive
			&& _stricmp(ge->archive, "finalap3") == 0)
			NamcoM6809RunCycles(cpuHz_);
		if (sAcWinrun) {
			/* スロット 0/1 は鳴るまで約 4 秒かかる。録音の前にそこを消化する。 */
			const int slice = hostRate_ > 0 ? hostRate_ / 10 : 4410;
			int16_t* tmp = (int16_t*)malloc((size_t)slice * 2 * sizeof(int16_t));
			if (tmp) {
				for (int w = 0; w < 70; w++) {
					NamcoM6809Render(tmp, slice);
					int peak = 0;
					for (int i = 0; i < slice * 2; i++) {
						int v = tmp[i];
						if (v < 0) v = -v;
						if (v > peak) peak = v;
					}
					if (peak > 180)
						break;
				}
				free(tmp);
			}
		}
		/* gaplus/superpac/liblrabl はハンドシェイクが遅い — 15XX が話すまで温め、分類チャンクが 0,0,0,peak（WEAK）にならないようにする。 */
		if (hw_->board_ == CEMU_AC_BOARD_NAMCO_WSG && hw_->WsgMappy()) {
			const int slice = hostRate_ > 0 ? hostRate_ / 10 : 4410;
			int16_t* tmp = (int16_t*)malloc((size_t)slice * 2 * sizeof(int16_t));
			if (tmp) {
				for (int w = 0; w < 80; w++) {
					mc6809__t* cpu = (mc6809__t*)hw_->NamcoM6809Cpu();
					if (cmdIndex_ < 1 && cpu && !cpu->cc.i)
						TryInjectCommand();
					else if (cmdIndex_ < 1 && cpu && cpu->cc.i) {
						/* superpac: IRQ ベクタ == RESET。I はセットのまま */
						const uint16_t irqv = (uint16_t)(
							((unsigned)hw_->NamcoM6809Read8(0xfff8) << 8)
							| hw_->NamcoM6809Read8(0xfff9));
						const uint16_t rstv = (uint16_t)(
							((unsigned)hw_->NamcoM6809Read8(0xfffe) << 8)
							| hw_->NamcoM6809Read8(0xffff));
						if (irqv == rstv)
							TryInjectCommand();
					}
					NamcoM6809Render(tmp, slice);
					int peak = 0;
					for (int i = 0; i < slice * 2; i++) {
						int v = tmp[i]; if (v < 0) v = -v;
						if (v > peak) peak = v;
					}
					/* 15xx が話し始めたら止める。注入後 80 スライス回さない — ワンショットフラグ（gaplus ミサイル、mappy start）が待ち中に終わり SILENT 分類。 */
					if (peak >= 200)
						break;
					if (cmdIndex_ >= 1 && w >= 2)
						break;
				}
				free(tmp);
			}
		}
		booted_ = 1;
		triggered_ = 1;
		/* WSG6809 フラグはワンショット。60Hz 再投稿は全タイトルを再開していた */
		nextCmdAt_ = (uint64_t)~0ull;
		return 1;
	}

	/* Namco System 86 / wsg63701: HD63701 + CUS30（Sys86 は + YM2151） */
	sys86_ = ((hw_->board_ == CEMU_AC_BOARD_NAMCO_SYS86
			|| (hw_->board_ == CEMU_AC_BOARD_NAMCO_WSG && hw_->Wsg63701()))
		&& hw_->HD63701Active()) ? 1 : 0;
	if (sys86_) {
		hasCpu_ = 1;
		sys86Acc_ = 0;
		sys86OciNeed_ = 0;
		cmdIndex_ = 0;
		if (!songCmd_) songCmd_ = 0x01;
		/* CUS60 をブート、エッジ停止（doorbell+$B0 クリア）、そのあと曲開始 */
		nextCmdAt_ = (uint64_t)~0ull; /* ブート／プローブ中は注入を凍結 */
		Sys86RunCycles(cpuHz_);
		if (getenv("CEMU_SYS86_TRACE")) {
			HD63701Cpu* cpu = hw_->HD63701CpuPtr();
			fprintf(stderr,
				"sys86-boot1s pc=%04X irq=%u ymW=%u AE=%02X%02X B0=%02X door=%02X 8000=%02X 14F0=%02X%02X +4=%02X%02X 14F8=%02X%02X\n",
				cpu ? HD63701Pc(cpu) : 0,
				cpu ? HD63701IrqCount(cpu) : 0,
				hw_->HD63701YmWrites(),
				hw_->HD63701Read8(0x00ae), hw_->HD63701Read8(0x00af),
				hw_->HD63701Read8(0x00b0),
				hw_->HD63701Read8(0x1182),
				hw_->HD63701Read8(0x8000),
				hw_->HD63701Read8(0x14f0), hw_->HD63701Read8(0x14f1),
				hw_->HD63701Read8(0x14f4), hw_->HD63701Read8(0x14f5),
				hw_->HD63701Read8(0x14f8), hw_->HD63701Read8(0x14f9));
		}
		Sys86RunCycles(cpuHz_ / 2);
		/* CUS60 ブートが AE インストールを飛ばしたら（拡張マップ競合）種まき */
		if (hw_->HD63701Read8(0x00ae) == 0 && hw_->HD63701Read8(0x00af) == 0)
			hw_->SetSoundCommand(0); /* 注入経路も AE／表を復元 */
		hw_->SetSoundCommand(0);
		Sys86RunCycles(cpuHz_ / 4);
		hw_->SetSoundCommand(0); /* 2 回目の停止で $1182 をクリアのまま */
		Sys86RunCycles(cpuHz_ / 8);
		if (ge && ge->archive && _stricmp(ge->archive, "drgnbstr") == 0) {
			if (songCmd_ == 0x01u)
				songCmd_ = 0x05u; /* ROUND START → BGM_B */
			else if (songCmd_ == 0x02u || songCmd_ == 0x06u)
				songCmd_ = 0x04u; /* 0x02 は 1191 で無音。RESET(6) も避ける */
		}
		if (ge && ge->archive && _stricmp(ge->archive, "roishtar") == 0
			&& songCmd_ == 0x02u)
			songCmd_ = 0x06u; /* メインテーマ短い → Knox vs Druaga A 0x0E */
		if (ge && ge->archive && _stricmp(ge->archive, "pacland") == 0) {
			if (songCmd_ == 0x01u) songCmd_ = 0x04u; /* Round Start → Outward BGM */
			else if (songCmd_ == 0x02u || songCmd_ == 0x03u)
				songCmd_ = 0x05u; /* Moving/Name → Homeward BGM */
		}
		if (ge && ge->archive && _stricmp(ge->archive, "skykid") == 0) {
			if (songCmd_ == 0x07u) songCmd_ = 0x04u; /* Intro → Round（01 と同一化しない） */
			else if (songCmd_ == 0x02u) songCmd_ = 0x04u; /* Name Entry → Round */
		}
		if (ge && ge->archive && _stricmp(ge->archive, "aliensec") == 0) {
			/* 0x02 Game Over は 1191 で固有 seq=6。0x0B Name Entry は 1191=0 のループ。 */
			if (songCmd_ != 0x02u)
				songCmd_ = 0x0bu;
		}
		if (ge && ge->archive && _stricmp(ge->archive, "hopmappy") == 0) {
			/* +3E=8A3C 本編シーケンス、+40=8986 ジングル。01 以外は Clear 側へ。 */
			if (songCmd_ != 0x01u)
				songCmd_ = 0x02u;
		}
		hw_->SetSoundCommand(songCmd_);
		cmdIndex_ = 1;
		Sys86RunCycles(cpuHz_);
		Sys86RunCycles(cpuHz_ / 2);
		if (getenv("CEMU_SYS86_TRACE")) {
			HD63701Cpu* cpu = hw_->HD63701CpuPtr();
			unsigned char opm[256];
			memset(opm, 0, sizeof(opm));
			if (hw_->SoundChip() && !hw_->Wsg63701())
				CEmuChipYm2151PeekRegs(hw_->SoundChip(), opm);
			fprintf(stderr,
				"sys86 arch=%s cmd=%02X pc=%04X irq=%u ymW=%u keyOn=%u AE=%02X%02X A8=%02X%02X +31=%02X B0=%02X door=%02X song=%02X 14F8=%02X%02X 1380=%02X 118B=%02X BD=%02X%02X B3=%02X%02X\n",
				ge && ge->archive ? ge->archive : "?",
				(unsigned)songCmd_,
				cpu ? HD63701Pc(cpu) : 0,
				cpu ? HD63701IrqCount(cpu) : 0,
				hw_->HD63701YmWrites(),
				hw_->Wsg63701() ? 0u
					: (unsigned)CEmuChipYm2151KeyOnCount(hw_->SoundChip()),
				hw_->HD63701Read8(0x00ae), hw_->HD63701Read8(0x00af),
				hw_->HD63701Read8(0x00a8), hw_->HD63701Read8(0x00a9),
				hw_->HD63701Read8((uint16_t)(0x0000u
					+ ((unsigned)hw_->HD63701Read8(0x00ae) << 8)
					+ hw_->HD63701Read8(0x00af) + 0x31u)),
				hw_->HD63701Read8(0x00b0),
				hw_->HD63701Read8(0x1182), hw_->HD63701Read8(0x1183),
				hw_->HD63701Read8(0x14f8), hw_->HD63701Read8(0x14f9),
				hw_->HD63701Read8(0x1380),
				hw_->HD63701Read8(0x118b),
				hw_->HD63701Read8(0x00bd), hw_->HD63701Read8(0x00be),
				hw_->HD63701Read8(0x00b3), hw_->HD63701Read8(0x00b4));
			fprintf(stderr, "  fault1185=%02X opm08=%02X opm14=%02X 20=%02X 21=%02X 22=%02X 23=%02X 24=%02X 25=%02X 26=%02X 27=%02X 60=%02X 61=%02X 28=%02X 80=%02X e0=%02X tcsr=%02X 12C8=%02X%02X%02X%02X 1100=%02X%02X%02X%02X\n",
				hw_->HD63701Read8(0x1185),
				opm[0x08], opm[0x14], opm[0x20], opm[0x21], opm[0x22], opm[0x23],
				opm[0x24], opm[0x25], opm[0x26], opm[0x27],
				opm[0x60], opm[0x61], opm[0x28], opm[0x80], opm[0xe0],
				hw_->HD63701Read8(0x0008),
				hw_->HD63701Read8(0x12c8), hw_->HD63701Read8(0x12c9),
				hw_->HD63701Read8(0x12ca), hw_->HD63701Read8(0x12cb),
				hw_->HD63701Read8(0x1100), hw_->HD63701Read8(0x1101),
				hw_->HD63701Read8(0x1102), hw_->HD63701Read8(0x1103));
			{
				int extra = 0;
				unsigned p2 = cpu ? HD63701Pc(cpu) : 0;
				while (extra < 8) {
					const uint8_t b0b = hw_->HD63701Read8(0x00b0);
					const int idleb = (p2 >= 0x8128u && p2 < 0x9000u);
					if (b0b && idleb)
						break;
					Sys86RunCycles(cpuHz_);
					extra++;
					p2 = HD63701Pc(cpu);
				}
				fprintf(stderr,
					"  post extra=%ds pc=%04X AE=%02X%02X C008=%02X%02X B0=%02X door=%02X 12C8=%02X%02X%02X%02X 1100=%02X%02X%02X%02X C000=%02X\n",
					extra, p2,
					hw_->HD63701Read8(0x00ae), hw_->HD63701Read8(0x00af),
					hw_->HD63701Read8(0xc008), hw_->HD63701Read8(0xc009),
					hw_->HD63701Read8(0x00b0),
					hw_->HD63701Read8(0x1182),
					hw_->HD63701Read8(0x12c8), hw_->HD63701Read8(0x12c9),
					hw_->HD63701Read8(0x12ca), hw_->HD63701Read8(0x12cb),
					hw_->HD63701Read8(0x1100), hw_->HD63701Read8(0x1101),
					hw_->HD63701Read8(0x1102), hw_->HD63701Read8(0x1103),
					hw_->HD63701Read8(0xc000));
			}
		}
		booted_ = 1;
		triggered_ = 1;
		nextCmdAt_ = (uint64_t)~0ull;
		return 1;
	}

	/* Namco System 12 / ND-1: H8/3002 + C352。Sys11/22/NA1: M37702（基板） */
	h8Board_ = (hw_->board_ == CEMU_AC_BOARD_NAMCO_C352 && hw_->H8Active()) ? 1 : 0;
	m37702Board_ = (hw_->board_ == CEMU_AC_BOARD_NAMCO_C352 && hw_->M37702Active()) ? 1 : 0;
	if (hw_->board_ == CEMU_AC_BOARD_NAMCO_C352) {
		hasCpu_ = (h8Board_ || m37702Board_) ? 1 : 0;
		if (h8Board_) {
			h8Acc_ = 0;
			cmdIndex_ = 0;
			/* ドライバ自身の init（無音）で温め、曲を投稿して止める。要求より先に CPU を走らせると描画音声より常に先行し、FmMon はライブレジスタ影を読むので鍵盤がその分早く点灯する。 */
			H8RunCycles(cpuHz_);
			H8RunCycles(cpuHz_ / 2);
			TryInjectCommand();
			booted_ = 1;
			triggered_ = 1;
			nextCmdAt_ = (uint64_t)~0ull;
			return 1;
		}
		if (m37702Board_) {
			m37702Acc_ = 0;
			cmdIndex_ = 0;
			/* 上の H8 経路と同じ: 要求後に走らせると曲全体で CPU が音声より先行したまま */
			M37702RunCycles(cpuHz_);
			M37702RunCycles(cpuHz_ / 2);
			/* 起動済みのドライバに各コードの種別を聞き、共有 RAM を汚したので再ブート */
			C7xProbeCatalog(ge);
			TryInjectCommand();
			booted_ = 1;
			triggered_ = 1;
			nextCmdAt_ = (uint64_t)~0ull;
			return 1;
		}
		if (hw_->M37702Soft()) {
			/* ソフトフォールバック: CPU 無し — 無音のまま */
			hasCpu_ = 0;
			cmdIndex_ = 0;
			booted_ = 1;
			triggered_ = 1;
			nextCmdAt_ = (uint64_t)~0ull;
			return 1;
		}
		booted_ = 1;
		return 1;
	}

	/* Irem M92 は暗号化 NEC V35 を回し Z80 ではない */
	m92_ = (hw_->board_ == CEMU_AC_BOARD_IREM_M92) ? 1 : 0;
	if (m92_) {
		if (!hw_->M92Active()) return 0;
		m92Acc_ = 0;
		m92OpmRes_ = 0;
		m92NoteOffSeen_ = 0;
		m92ChannelPlayOff_ = 0;
		m92NoteStuck_ = 0;
		/* 長いブートのあとプリフィルし、Rev 3.40+（暗号化 JMP FAR で低 ROM へ）で IMC/DS/SS を用意。init を飛ばすと曲ゲート [0316]/[0317] とドレイン [0319] はまだホスト priming が要る。 */
		cmdIndex_ = 0;
		/* ワードキュー IMC（firebarr/nbbatman 等）: メイン CPU が ready するまで [0C31]==3 でアイドル。解放が無いとフリーリストが作られず全 BGM 割当が空。 */
		if (hw_->M92WordQueue())
			hw_->M92Write8(0xa0c31u, 0x03);
		M92RunCycles(cpuHz_);
		M92RunCycles(cpuHz_ / 2);
		M92RunCycles(cpuHz_ / 2); /* Rev3.40 フリーリスト／IMC は約 2s 要ることがある */
		/* 共有 Irem 音源シーケンサ: 曲ゲートは [0316]/[0317] を比較。コマンドドレインは [0319]!=0 のときだけ成功。lethalth / bmaster init はここに FF。gunforce/uccops はホストブートでその経路を飛ばしがち — 全セットで同じ 3 バイトを priming。 */
		hw_->M92Write8(0xa0316u, 0x00);
		hw_->M92Write8(0xa0317u, 0xff);
		hw_->M92Write8(0xa0319u, 0xff);
		/* lethalth/gunforce/bmaster は IMC init 後に [0310]/[0311] の受理フラグを立てる。クリアのまま止まるとラッチを落とし 0280 キューを書かないセットがある。 */
		hw_->M92Write8(0xa0310u, 0x01);
		hw_->M92Write8(0xa0311u, 0x01);
		/* Rev 3.40+ リング dequeue は (mask & cmd) != 0 のときだけ cmd を返す。バイトリング: rtypeleo/hook [09EA]、uccops [09EF]。ワードリング: nbbatman/firebarr [0C31]（ready セマフォでもある）。 */
		hw_->M92Write8(0xa09eau, 0xff);
		hw_->M92Write8(0xa09efu, 0xff);
		if (hw_->M92WordQueue()) {
			/* IMC フリーリストは [0B12]/[0B92]/[0B93]（0x00A0 から stride 0x50 ×32）。ブートは [0C31]==3 待ちの前に CALL 0597 で作るが、ホストブートでは注入時まだ空 — ROM init と同じ配置を種まき。 */
			const uint8_t* ram = hw_->M92Ram();
			if (ram && ram[0xb93] == 0 && ram[0xb92] == 0) {
				uint8_t* w = const_cast<uint8_t*>(ram);
				uint8_t wp = 0;
				for (unsigned i = 0; i < 0x20u; i++) {
					const unsigned bp = 0x00a0u + i * 0x50u;
					const unsigned off = 0xb12u + (((unsigned)wp & 0x3fu) << 1);
					w[off] = (uint8_t)(bp & 0xffu);
					w[off + 1u] = (uint8_t)(bp >> 8);
					wp = (uint8_t)((wp + 1u) & 0x3fu);
				}
				w[0xb93] = wp;
				w[0xb92] = 0;
			}
			/* Dequeue の RET は CMP [0C32],#0 の ZF。ZF セットだと呼び出し側が cmd を捨てる。ブートは [0C32]=0。ハンドシェイクが上げる。wpksoc は [0C32] を AND マスク（nbbatman は [0C31]）。0x01 は奇数カタログ id だけ許し BGM #02 が無音。 */
			hw_->M92Write8(0xa0c32u, 0xff);
			hw_->M92Write8(0xa0c31u, 0xff);
		}
		TryInjectCommand();
		M92RunCycles(cpuHz_ / 4);
		booted_ = 1;
		/* ラッチは 1 回だけ — 再試行はチャネル BGM をフレーズ途中で中断（WEAK） */
		nextCmdAt_ = (uint64_t)~0ull;
		return 1;
	}

	if (ms1_) {
		if (!hw_->Ms1Active()) return 0;
		ms1Acc_ = 0;
		if (hw_->board_ == CEMU_AC_BOARD_KONAMI_GX
			|| hw_->board_ == CEMU_AC_BOARD_KONAMI_RF5C400) {
			/* ホストパケット投稿前にブート自己テストと K056800 IRQ 許可を終える — 早い注入は捨てられる */
			Ms1RunCycles(cpuHz_);
			Ms1RunCycles(cpuHz_ / 2);
			Ms1RunCycles(cpuHz_ / 2);
			const int zr107 = hw_->board_ == CEMU_AC_BOARD_KONAMI_GX
				&& hw_->Ms1Read8(0) == 0x00u && hw_->Ms1Read8(1) == 0x10u
				&& hw_->Ms1Read8(2) == 0x3eu && hw_->Ms1Read8(0x6a) == 0x1du;
			if (zr107) {
				/* 待ちループに入ってから (曲, 1) を置く。2 バイト目が 0 だと
				   曲が始まらない。その後 22F bit5 と制御 bit0 でシーケンサを進める。
				   後段の TryInject は (0, 曲) を足し、曲 7 は停止コマンドになる。 */
				unsigned cmd = titleCode & 0xffu;
				s_wsLoop = (ge && ge->archive && _stricmp(ge->archive, "waveshrk") == 0) ? 1 : 0;
				Ms1RunCycles(cpuHz_ * 2);
				hw_->Ms1Write8(0x103c00u, (uint8_t)cmd);
				hw_->Ms1Write8(0x103c01u, 0x01u);
				hw_->Ms1Write8(0x103c02u, 0);
				hw_->Ms1Write8(0x103c03u, 0);
				Ms1RunCycles(cpuHz_ / 4);
				if (hw_->SoundChip())
					hw_->SoundChip()->Write(0x22fu, (uint8_t)(hw_->Ms1Read8(0x20045eu) | 0x21u));
				if (hw_->PcmChip())
					hw_->PcmChip()->Write(0x22fu, (uint8_t)(hw_->Ms1Read8(0x20045fu) | 0x21u));
				hw_->Ms1Write8(0x500001u, (uint8_t)(hw_->GxSoundCtrl() | 0x01u));
			} else if (hw_->board_ == CEMU_AC_BOARD_KONAMI_GX
				&& !(hw_->GxSoundCtrl() & 1)) {
				hw_->Ms1Write8(0x500001u, 0xff);
				Ms1RunCycles(cpuHz_ / 4);
			}
			booted_ = 1;
			cmdIndex_ = 0;
			if (!zr107)
				TryInjectCommand();
			Ms1RunCycles(cpuHz_);
			nextCmdAt_ = (uint64_t)~0ull;
			return 1;
		}
		if (hw_->board_ == CEMU_AC_BOARD_M68K_PCM) {
			/* Open 冒頭のコピーは LoadRoms より前なので、ここはまだ 4MHz のことがある。
			   VBLANK 周期は基板の 16MHz なので、遅い cpuHz のままだと 180 フレームの
			   起動待ちが曲の窓に入らない。 */
			if (hw_->cpuHz_ > 0) cpuHz_ = hw_->cpuHz_;
			Ms1RunCycles(cpuHz_ / 2);
			booted_ = 1;
			TryInjectCommand();
			nextCmdAt_ = (uint64_t)~0ull;
			return 1;
		}
		Ms1RunCycles(cpuHz_ / 2); /* ブート: RAM クリア、YM2151/OKI を組む */
		booted_ = 1;
		TryInjectCommand();
		nextCmdAt_ = (uint64_t)~0ull;
		return 1;
	}

	/* Toshiba T5182: ブート 0152 が port20 bit0=0 を待ち YM をゼロクリアして EI。80 XX は共有 4021。 */
	if (hw_->T5182()) {
		hasCpu_ = 1;
		CEmuHardAcSetActive(hw_);
		for (int i = 0; i < 250 && hw_->Cpu() && !hw_->Cpu()->r.iff1; i++)
			RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 250);
		{
			Ay_Cpu* c = hw_->Cpu();
			if (c && !c->r.iff1) {
				c->r.iff1 = 1;
				c->r.iff2 = 1;
				c->r.im = 1;
			}
		}
		booted_ = 1;
		if (!songCmd_)
			songCmd_ = 0x01;
		hw_->SetSoundCommand(songCmd_);
		cmdIndex_ = 1;
		triggered_ = 1;
		if (hw_->Cpu())
			RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ * 2u);
		nextCmdAt_ = (uint64_t)~0ull;
		return 1;
	}

	/* Hebereke no Popoon: ブートは F800 RAM クリア → CALL 014D → EI; JR 0021。
	   ラッチは IRQ0 @$0038 IN C0、YM タイマは NMI @$0066。IM は未設定（IM0=RST38）。 */
	if (hw_->Heberpop()) {
		hasCpu_ = 1;
		CEmuHardAcSetActive(hw_);
		k054539TimerState_ = 0;
		for (int i = 0; i < 250 && hw_->Cpu() && !hw_->Cpu()->r.iff1; i++)
			RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 250);
		{
			Ay_Cpu* c = hw_->Cpu();
			if (c && !c->r.iff1) {
				c->r.iff1 = 1;
				c->r.iff2 = 1;
			}
			if (c)
				c->r.im = 1;
		}
		booted_ = 1;
		if (!songCmd_)
			songCmd_ = 0x03;
		hw_->SetSoundCommand(songCmd_);
		cmdIndex_ = 1;
		triggered_ = 1;
		if (hw_->Cpu())
			RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ * 2u);
		nextCmdAt_ = (uint64_t)~0ull;
		return 1;
	}

	/* Bionic Commando: ブート CALL 0070 が C000 RAM をクリアし YM を組む。EI しない。
	   NMI が (A000)→(C000)。メインループ 0009 がコマンドと YM Timer A を poll。 */
	if (hw_->Bionicc()) {
		hasCpu_ = 1;
		CEmuHardAcSetActive(hw_);
		if (hw_->Cpu())
			RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 4);
		booted_ = 1;
		if (!songCmd_)
			songCmd_ = 0x02;
		hw_->SetSoundCommand(songCmd_);
		cmdIndex_ = 1;
		triggered_ = 1;
		if (hw_->Cpu())
			RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ * 2u);
		nextCmdAt_ = (uint64_t)~0ull;
		return 1;
	}

	/* Seibu SEI80BU: ブートは長い RAM クリア（LDIR @00CC）のあとバンク init。汎用 settle は IFF1 クリアのままクリア途中に PC を残しがち。3 つの LDIR を過ぎ CALL/EI へ強制し、RST18 をエッジ。 */
	if (hw_->board_ == CEMU_AC_BOARD_SEIBU_OPL) {
		hasCpu_ = 1;
		/* カタログタイトルを優先。SetSoundCommand は 0x81→表 0x8b */
		if (!songCmd_)
			songCmd_ = hw_->SeibuCabal() ? (uint8_t)0x03 : (uint8_t)0x80;
		CEmuHardAcSetActive(hw_);
		/* 3 つのブート LDIR が終わるまで約 0.25s 待ってから合成 */
		RunUntil((uint64_t)cpuHz_ / 4);
		{
			Ay_Cpu* c = hw_->Cpu();
			uint8_t* m = hw_->Mem();
			if (c && m) {
				const unsigned pc = (unsigned)c->r.pc;
				/* ブート LDIR（00CC/00D7/00E7）に固まったらクリア後を合成 */
				if (pc >= 0x00BFu && pc <= 0x00E8u && !hw_->SeibuRaiden2() && !hw_->SeibuSdgndmps() && !hw_->SeibuCabal()) {
					memset(m + 0x2000, 0, 0x800);
					memcpy(m + 0x2463, m + 0x1303, 0x24);
					memcpy(m + 0x2487, m + 0x1327, 0x10);
					m[0x2021] = 0x09;
					m[0x2046] = 0xff;
					m[0x2221] = 0xff;
					m[0x2326] = 0x04;
					c->r.sp = 0x2800;
					c->r.pc = 0x00E9;
					c->r.w.bc = 0;
				}
			}
		}
		RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 2);
		{
			Ay_Cpu* c = hw_->Cpu();
			for (int i = 0; i < 16 && c && !c->r.iff1; i++) {
				RunUntil((uint64_t)c->time64() + (uint64_t)cpuHz_ / 8);
				if ((unsigned)c->r.pc >= 0x0119u && !c->r.iff1) {
					c->r.iff1 = 1;
					c->r.iff2 = 1;
					break;
				}
				/* まだ EI 前なら init CALL が settle したあとそこへ飛ぶ */
				if ((unsigned)c->r.pc >= 0x0100u && (unsigned)c->r.pc < 0x0119u
					&& i >= 4 && !hw_->SeibuRaiden2() && !hw_->SeibuSdgndmps() && !hw_->SeibuCabal()) {
					c->r.pc = 0x0119;
					c->r.iff1 = 1;
					c->r.iff2 = 1;
					break;
				}
			}
			if (c && !c->r.iff1) {
				c->r.iff1 = 1;
				c->r.iff2 = 1;
			}
		}
		booted_ = 1;
		/* メインループ 0126 のスピンを解除 — 通常は YM RST10 ISR が立てる */
		if (uint8_t* m = hw_->Mem()) {
			m[0x201c] = 0xff;
			m[0x201d] = 0xff;
			/* raiden2 メインループは (200F) 待ち。RST10 0FBD が立てる。heatbrl は 201C。 */
			if (hw_->SeibuRaiden2())
				m[0x200f] = 0xff;
			if (hw_->SeibuCabal())
				m[0x2403] = 0xff;
		}
		hw_->SetSoundCommand(songCmd_);
		cmdIndex_ = 1;
		triggered_ = 1;
		/* Render 前に 0x80 スキャン／054A 割当を終える */
		RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ * 2u);
		if (uint8_t* m = hw_->Mem()) {
			m[0x201c] = 0xff;
			if (hw_->SeibuRaiden2())
				m[0x200f] = 0xff;
			if (hw_->SeibuCabal())
				m[0x2403] = 0xff;
		}
		nextCmdAt_ = (uint64_t)~0ull;
		return 1;
	}

	/* MAME irem/m72.cpp: MASTER_CLOCK/8/512 = 7812.5 Hz の周期 NMI が tick 毎に PCM 1 バイト。空 NMI ハンドラ（airduel、gallop、poundfor 等）は同じ転送をホスト側で（fake_nmi）。 */
	nextM72Nmi_ = 0;
	m72FakeNmi_ = 0;
	if (hw_->board_ == CEMU_AC_BOARD_IREM_M72) {
		const uint8_t h0 = hw_->PeekMem(0x0066);
		const uint8_t h1 = hw_->PeekMem(0x0067);
		/* MAME: R-Type の NMI は DI;HALT（サンプル無し）。他は RET / RETN / NOP */
		if (h0 == 0xc9 || h0 == 0x00 || h0 == 0xff || h0 == 0x76
			|| (h0 == 0xed && h1 == 0x45)
			|| (h0 == 0xf3 && h1 == 0x76))
			m72FakeNmi_ = 1;
	}

	/* ブート settle 約 0.5s。init が RAM をクリアし OPM を組む */
	uint64_t bootCycles = (uint64_t)cpuHz_ / 2;
	if (hw_->board_ == CEMU_AC_BOARD_CPS_QS)
		nextGngIrq_ = (uint64_t)cpuHz_ / 250; /* MAME: 8MHz/32000 → 250 Hz（周期） */
	else if (hw_->board_ == CEMU_AC_BOARD_ALPHA68K2)
		nextGngIrq_ = 0; /* ポート A が許可したらすぐ NMI（ブート OUT 0E,0） */
	else
		nextGngIrq_ = (uint64_t)cpuHz_ / 240;
	/* CPS1/2 QSound: init は共有 CFFF==0xFF（68K ready）までスピン／HALT。メイン CPU が無いとその待ちが Ay_Cpu HALT を数分ブートにする（RunOne は呼出あたり約 4 クロック）。settle 前に解放。Kabuki セット（dino/wof）はこの経路を本物で踏む。暗号化ゴミは踏まなかった。 */
	if (hw_->board_ == CEMU_AC_BOARD_CPS_QS) {
		if (uint8_t* m = hw_->Mem()) {
			m[0xcfff] = 0xff;
			m[0xcffd] = 0x00;
		}
	}
	/* Bosco WSG: どの NMI も push する前に LD SP,$8000 → $9F00 をパッチ */
	if (hw_->board_ == CEMU_AC_BOARD_NAMCO_WSG && hw_->Cpu()) {
		uint8_t* m = hw_->Mem();
		if (m && m[0] == 0x31 && m[1] == 0x00 && m[2] == 0x80) {
			m[1] = 0x00;
			m[2] = 0x9f;
			m[0x8c01] = 0;
			hw_->Cpu()->r.sp = 0x9f00;
		}
	}
	/* Pengo: $8C60 ボイスの RAM クリア + EI @0430 を待ってから注入 */
	if (hw_->board_ == CEMU_AC_BOARD_NAMCO_WSG && hw_->PengoWsg() && hw_->Cpu()) {
		for (int i = 0; i < 240; i++) {
			RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 60);
			uint8_t* m = hw_->Mem();
			if (hw_->Cpu()->r.iff1 && m && (m[0x9040] & 1u))
				break;
		}
	}
	if (hw_->board_ == CEMU_AC_BOARD_NAMCO_WSG && hw_->PacmanWsg() && hw_->Cpu()) {
		/* 237C が 4C82=$4CC0、2389 が IRQ マスク。RST08 が 4E9C を消す前に注入しない。 */
		for (int i = 0; i < 240; i++) {
			RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 60);
			Ay_Cpu* c = hw_->Cpu();
			if (c && c->r.iff1
				&& hw_->PeekMem(0x4c82) == 0xc0
				&& hw_->PeekMem(0x4c83) == 0x4c
				&& (hw_->PeekMem(0x5000) & 1u))
				break;
		}
	}
	/* Toaplan1: メイン CPU が共有 RAM (8001)==0xAA を保持。Truxton/hellfire/demonwld/zerowing/outzone は 0 を書いて AA 待ち — RunUntil 前のワンショット poke は消え Z80 は DI ブートから出ない。snowbros Kaneko I/O に 8001 ハンドシェイクは無い — 飛ばさないと NMI@reset が未設定 SP に当たる。slapfght は (C801)==0xAA 待ち、8K ROM チェックサム、NMI 許可。 */
	if (hw_->board_ == CEMU_AC_BOARD_TOAPLAN1 && hw_->SlapfghtAy()) {
		hw_->SetSoundCommand(0xff);
		const uint16_t ready = (uint16_t)(hw_->SlapfghtCmd() + 1u);
		for (int i = 0; i < 400; i++) {
			if (uint8_t* m = hw_->Mem())
				m[ready] = 0xaa;
			RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 200);
			if (hw_->FlstoryNmiEn())
				break;
		}
	} else if (hw_->board_ == CEMU_AC_BOARD_TOAPLAN1 && !hw_->ToaplanKaneko()) {
		hw_->SetSoundCommand(0xff);
		const unsigned ready = hw_->ToaplanReady();
		const uint8_t readyVal = hw_->ToaplanPipibibs() ? 0xffu : 0xaau;
		for (int i = 0; i < 500; i++) {
			if (uint8_t* m = hw_->Mem())
				m[(uint16_t)ready] = readyVal;
			RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 500);
			Ay_Cpu* c = hw_->Cpu();
			if (!c) break;
			const unsigned pc = (unsigned)c->r.pc;
			const uint8_t b0 = hw_->PeekMem((uint16_t)pc);
			const uint8_t b1 = hw_->PeekMem((uint16_t)(pc + 1u));
			int idle = 0;
			if (b0 == 0xfb && b1 == 0xc3) {
				const unsigned tgt = (unsigned)hw_->PeekMem((uint16_t)(pc + 2u))
					| ((unsigned)hw_->PeekMem((uint16_t)(pc + 3u)) << 8);
				idle = (tgt == pc);
			} else if (b0 == 0xc3) {
				const unsigned tgt = (unsigned)b1
					| ((unsigned)hw_->PeekMem((uint16_t)(pc + 2u)) << 8);
				idle = (tgt == pc);
			} else if (b0 == 0x18 && b1 == 0xfe) {
				idle = 1;
			}
			if (idle && c->r.iff1)
				break;
		}
	} else {
		/* GX400: 4000-7FFF 自己テスト中に共有 RAM を触らない — 検証が壊れ Z80 が楔。PC がテストを抜けてから (7FFC)==4 メイン CPU ハンドシェイクを解放。 */
		if (hw_->board_ == CEMU_AC_BOARD_KONAMI_GX400) {
			if (hw_->Gx400KonamiGt()) {
				/* MAME konamigt: nemesis sound_map。RAM 自己テスト 4000-47FF のあと EI。7FFC も VBLANK NMI も無い。 */
				for (int i = 0; i < 360; i++) {
					RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 60);
					Ay_Cpu* c = hw_->Cpu();
					if (c && c->r.iff1)
						break;
				}
			} else {
			for (int i = 0; i < 360; i++) {
				RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 60);
				Ay_Cpu* c = hw_->Cpu();
				const unsigned pc = c ? (unsigned)c->r.pc : 0;
				/* (7FFC)==4 の解放は RAM 自己テスト後（PC>=0x200）だけ。AY1 ポート A は Gx400PortA() — 強制クリアしない。 */
				if (pc >= 0x0200u && pc < 0x8000u) {
					if (uint8_t* m = hw_->Mem()) {
						m[0x7ffc] = 0x04;
						m[0x7ffd] = 0x02;
						m[0x7ffe] = 0x02;
					}
				}
				if (c && c->r.iff1 && pc >= 0x0290u)
					break;
			}
			}
		} else if (hw_->board_ == CEMU_AC_BOARD_TAITO_OPM
			&& ((hw_->PeekMem(0) == 0xc3 && hw_->PeekMem(1) == 0x89
					&& hw_->PeekMem(2) == 0x00)
				|| (hw_->PeekMem(0x0060) == 0x2d && hw_->PeekMem(0x0061) == 0x03)
				|| (hw_->PeekMem(0) == 0xc3 && hw_->PeekMem(1) == 0xd0
					&& hw_->PeekMem(2) == 0x03))) {
			/* horshoes/flipull: 汎用 0.5s は map 0 の A000 へ落ちる。palamed/cachat は通常 settle。 */
		} else if (hw_->BankpSn()) {
			/* 0220 の CALL 07D4 が RST38 スクリプト。汎用 0.5s は DAF3 に届かない。 */
		} else {
			RunUntil(bootCycles);
		}
	}
	booted_ = 1;
	/* CPS1 version-5: 00AD が D010=F000（YM ポート）のまま EI。ISR が F00A==FF で F000 を曲リングへ流さないよう、注入前にポインタを空（hi=FF）にする。 */
	if (hw_->board_ == CEMU_AC_BOARD_CPS1
		&& hw_->PeekMem(0x0003) == 0x31
		&& hw_->PeekMem(0x0004) == 0x00
		&& hw_->PeekMem(0x0005) == 0xd8) {
		if (uint8_t* m = hw_->Mem()) {
			m[0xd010] = 0xff;
			m[0xd011] = 0xff;
		}
	}
	/* Sys16B（goldnaxe）: bit7 ラッチ cmd は F818 にキュー、空=0x80。ブート LDIR が F800-FFFF を 00 にし、0212 が空き枠を見つけず全 BGM を落とす。02C7 が一度走るまで — その頃ラッチ端は一部セットで消える。ドレイン後 02D4 が書く同じ空マーカを種まき。 */
	if (hw_->board_ == CEMU_AC_BOARD_SYS16B) {
		if (uint8_t* m = hw_->Mem()) {
			if (m[0xf818] == 0x00 && m[0xf819] == 0x00) {
				m[0xf818] = 0x80;
				m[0xf819] = 0x80;
			}
		}
	}
	if (hw_->board_ == CEMU_AC_BOARD_TECHNOS_DDRAGON2 && hw_->SnkMapKind() == 1) {
		/* ddragon3/wwfwfest: LDIR が C000 RAM を埋めてから 003A/003B メイン。NMI は C008 を踏む。 */
		for (int i = 0; i < 180; i++) {
			RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 60);
			Ay_Cpu* c = hw_->Cpu();
			const unsigned pc = c ? (unsigned)c->r.pc : 0;
			if (pc == 0x003au || pc == 0x003bu)
				break;
		}
		hw_->SetSoundCommand(songCmd_ ? songCmd_ : (uint8_t)0x01);
		cmdIndex_ = 1;
		triggered_ = 1;
		RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 5);
		nextCmdAt_ = (uint64_t)~0ull;
		return 1;
	}
	if (hw_->board_ == CEMU_AC_BOARD_TECHNOS_DDRAGON2 && (hw_->SnkMapKind() == 2 || hw_->SnkMapKind() == 3)) {
		/* dbz: 02F9 Timer A poll / 0109 メイン。dbz2: 00AD poll。ultraman: D000 NMI 許可後 010B。
		   03A9 の RAM フィル中に NMI すると 9006/9007 が直後にゼロになる。 */
		for (int i = 0; i < 180; i++) {
			RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 60);
			Ay_Cpu* c = hw_->Cpu();
			const unsigned pc = c ? (unsigned)c->r.pc : 0;
			int ready = 0;
			if (hw_->SnkMapKind() == 3) {
				if ((pc >= 0x010bu && pc <= 0x0160u)
					|| (hw_->PeekMem(0xd000) & 1u))
					ready = 1;
			} else {
				if ((pc >= 0x0109u && pc <= 0x0120u)
					|| (pc >= 0x02f9u && pc <= 0x0310u)
					|| (pc >= 0x00adu && pc <= 0x00c0u))
					ready = 1;
			}
			if (ready)
				break;
		}
		hw_->SetSoundCommand(songCmd_ ? songCmd_ : (uint8_t)0x01);
		cmdIndex_ = 1;
		triggered_ = 1;
		RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 5);
		nextCmdAt_ = (uint64_t)~0ull;
		return 1;
	}
	if (hw_->GigandesSyt()) {
		/* East Tech Gigandes: NMI $0066 は RETI。$0068 が SYT PORT01 をポール。
		   汎用 0xEF は C000 初期化前だと 0091 が PORT23 を消費し、後続曲が 00C5 で待つ。 */
		for (int i = 0; i < 180; i++) {
			RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 60);
			Ay_Cpu* c = hw_->Cpu();
			const unsigned pc = c ? (unsigned)c->r.pc : 0;
			if (c && c->r.iff1 && pc >= 0x0068u && pc <= 0x007bu)
				break;
		}
		const uint8_t cmd = songCmd_ ? songCmd_ : (uint8_t)0x04;
		hw_->SetSoundCommand(cmd);
		/* 013D が F200 でバンク切替。曲データは 4000-7FFF。未切替だと 0000 のミラーを読む。 */
		if (cmd <= 0x0au)
			hw_->TaitoF200Bank(1);
		else if (cmd <= 0x18u)
			hw_->TaitoF200Bank(2);
		else
			hw_->TaitoF200Bank(3);
		cmdIndex_ = 1;
		triggered_ = 1;
		RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 5);
		if (uint8_t* m = hw_->Mem()) {
			if ((m[0xc006] & 1u) == 0) {
				m[0xc005] = cmd;
				m[0xc006] = 1;
				const unsigned src = 0x2f40u + 0x16u * (unsigned)(cmd ? (cmd - 1u) : 0);
				if (src + 0x16u <= 0x4000u)
					memcpy(m + 0xc104, m + src, 0x16);
				memset(m + 0xc029, 0, 0x0b);
			}
		}
		nextCmdAt_ = (uint64_t)~0ull;
		return 1;
	}
	/* Taito PC060HA / TC0140SYT ドライバはシーケンサ全体を 68000 がブートで出す「sound on」制御の後ろに置く。Rastan のノート開始 02FE は許可フラグ (8F26) が 0 なら即戻る。Bonze Adventure の 0413 も CF2C bit0 で同じ。両系統で $EF がフラグを立て $EE が消す。カタログは曲番号だけなのでここで許可を出し、曲コマンドの前に Z80 に消費させる。 */
	if (hw_->board_ == CEMU_AC_BOARD_TAITO_OPM
		|| hw_->board_ == CEMU_AC_BOARD_TAITO_YM2610) {
		if (hw_->board_ == CEMU_AC_BOARD_TAITO_OPM && hw_->TaitoOpmMap() == 2) {
			/* kicknrun: DI;IM1;JP 00BD。アイドル EI; jp $00D4。ラッチ A700（$DF=空き）。
			   0xEF は 06FE で (AFA1)=1。無いと 069B が曲>=9 を捨てる。0xEE は消音。 */
			if (hw_->PeekMem(4) == 0xbd && hw_->PeekMem(5) == 0x00) {
				for (int i = 0; i < 240; i++) {
					RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 60);
					Ay_Cpu* c = hw_->Cpu();
					if (c && c->r.iff1 && (unsigned)c->r.pc >= 0x00d3u && (unsigned)c->r.pc <= 0x00d7u)
						break;
				}
				hw_->SetSoundCommand(0xef);
				for (int i = 0; i < 60; i++) {
					RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 60);
					if (hw_->PeekMem(0xa700) == 0xdf)
						break;
				}
				hw_->SetSoundCommand(songCmd_ ? songCmd_ : (uint8_t)0x07);
				cmdIndex_ = 1;
				triggered_ = 1;
				RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 5);
				nextCmdAt_ = (uint64_t)~0ull;
				return 1;
			}
			/* kikikai: 音源 CPU は [9FFF] が 0xFF でなくなるまで poll、そのあと A=cmd で DI;CALL 17D2。kTaitoTryCmds 走査はその待ち前にメールボックスを上書き。FF を種まき、poll に到達、カタログ曲を一度だけ植え、再注入しない。 */
			if (uint8_t* m = hw_->Mem())
				m[0x9fff] = 0xff;
			/* ブートチェックサム + CALL 182C（YM init、PC=182C）のあと 00BE の poll。00A0.. で切ると CALL 後の YM セットアップを捕まえ曲を植え、poll が FF を書いて永久待ち。 */
			for (int i = 0; i < 240; i++) {
				RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 60);
				const uint16_t pc = hw_->Cpu() ? (uint16_t)hw_->Cpu()->r.pc : 0;
				if (pc >= 0x00b8u && pc < 0x00c8u)
					break;
			}
			/* 0xEF が (AFA1)=1。無いと 190F は即戻る */
			hw_->SetSoundCommand(0xef);
			for (int i = 0; i < 60; i++) {
				RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 60);
				if (hw_->PeekMem(0x9fff) == 0xff)
					break;
			}
			hw_->SetSoundCommand(songCmd_ ? songCmd_ : (uint8_t)0x06);
			cmdIndex_ = 1;
			triggered_ = 1;
			RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 5);
			nextCmdAt_ = (uint64_t)~0ull;
			return 1;
		} else if (hw_->board_ == CEMU_AC_BOARD_TAITO_OPM && hw_->TaitoOpmMap() == 17) {
			/* MAME kabukiz cpu2: ブート LDIR E000 のあと CALL 01B8 / EI @00E6。ラッチ IN 02 → IRQ0。YM IRQ → NMI。 */
			hasCpu_ = 1;
			CEmuHardAcSetActive(hw_);
			k054539TimerState_ = 0;
			for (int i = 0; i < 250 && hw_->Cpu() && !hw_->Cpu()->r.iff1; i++)
				RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 250);
			{
				Ay_Cpu* c = hw_->Cpu();
				if (c && !c->r.iff1) {
					c->r.iff1 = 1;
					c->r.iff2 = 1;
				}
				if (c)
					c->r.im = 1;
			}
			booted_ = 1;
			if (!songCmd_)
				songCmd_ = 0x25;
			hw_->SetSoundCommand(songCmd_);
			cmdIndex_ = 1;
			triggered_ = 1;
			if (hw_->Cpu())
				RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ * 2u);
			nextCmdAt_ = (uint64_t)~0ull;
			return 1;
		} else if (hw_->board_ == CEMU_AC_BOARD_TAITO_OPM && hw_->TaitoOpmMap() == 18) {
			/* MAME sf.cpp: JP 0070 が C000 をクリアし YM を組む。EI;JR $0009。NMI が (C800)→(C000)。YM irq → RST38。 */
			hasCpu_ = 1;
			CEmuHardAcSetActive(hw_);
			for (int i = 0; i < 250 && hw_->Cpu() && !hw_->Cpu()->r.iff1; i++)
				RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 250);
			{
				Ay_Cpu* c = hw_->Cpu();
				if (c && !c->r.iff1) {
					c->r.iff1 = 1;
					c->r.iff2 = 1;
				}
				if (c)
					c->r.im = 1;
			}
			booted_ = 1;
			if (!songCmd_)
				songCmd_ = 0x28;
			hw_->SetSoundCommand(songCmd_);
			cmdIndex_ = 1;
			triggered_ = 1;
			if (hw_->Cpu())
				RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ * 2u);
			nextCmdAt_ = (uint64_t)~0ull;
			return 1;
		} else if (hw_->board_ == CEMU_AC_BOARD_TAITO_OPM && hw_->TaitoOpmMap() == 7) {
			/* arknoid2: チェックサムと MCU 55/AA/5A のあと EI;JR $。曲は DF80 リング。 */
			if (hw_->PeekMem(0) == 0xf3 && hw_->PeekMem(3) == 0x00
				&& hw_->PeekMem(6) == 0x84 && hw_->PeekMem(7) == 0x0a) {
				for (int i = 0; i < 8; i++)
					RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 60);
				if (Ay_Cpu* c = hw_->Cpu()) {
					c->r.iff1 = 1;
					c->r.iff2 = 1;
					c->r.im = 1;
				}
				{
					const uint8_t c = songCmd_ ? songCmd_ : (uint8_t)0x1fu;
					if (c == 0x22u || c == 0x23u || c == 0x21u)
						sAcArkRep = 0;
					else if (c == 0x1fu)
						sAcArkRep = 7;
					else if (c == 0x16u)
						sAcArkRep = 5;
					else if (c == 0x17u || c == 0x20u || c == 0x10u || c == 0x1eu)
						sAcArkRep = 3;
					else
						sAcArkRep = 1;
					songCmd_ = c;
				}
				hw_->SetSoundCommand(songCmd_);
				cmdIndex_ = 1;
				triggered_ = 1;
				if (sAcArkRep && hw_->Cpu())
					nextCmdAt_ = (uint64_t)hw_->Cpu()->time64()
						+ (uint64_t)cpuHz_ * (uint64_t)sAcArkRep;
				else
					nextCmdAt_ = (uint64_t)~0ull;
				return 1;
			}
			/* 旧 TNZS: PC060HA 無し。tnzsjo は (EF11)==1 待ちのあと EF10 を poll。chukatai ハンドシェイクは E003=55 のち AA。kageki は E03E を読む。insectx は EC09 握手のあと RST 08。 */
			const uint8_t b3 = hw_->PeekMem(3);
			if (b3 == 0xc3 && hw_->PeekMem(4) == 0xa1 && hw_->PeekMem(5) == 0x01) {
				/* insectx: リセット SP=0 のまま CPU ブートを走らせると RAM 検査 JP 0000 が
				   CheckIrq で 01F9 スナップ→ISR PUSH が 0000 を壊す（dumps=516）。
				   3A2D の RAM 初期化だけホストが打ち、01F8 EI;JR $ へ置く。BGM は ISR 3A94。 */
				if (uint8_t* m = hw_->Mem()) {
					memset(m + 0xd000, 0, 0x2000);
					m[0xd000] = 0x01;
					m[0xec09] = 0;
					m[0xec0a] = 1;
					m[0xec0f] = 0;
					m[0xdfa1] = 0x01;
					m[0xd811] = m[0xd812] = 0xff;
					m[0xd81b] = m[0xd8bb] = 0x3f;
					m[0xd813] = m[0xd8b3] = 0x01;
					m[0xd950] = m[0xd9e0] = m[0xda70] = 0x0f;
					m[0xdb00] = m[0xdb90] = m[0xdc20] = 0x0f;
				}
				if (Ay_Cpu* c = hw_->Cpu()) {
					c->r.pc = 0x01f9u;
					c->r.sp = 0xd77e;
					c->r.iff1 = 1;
					c->r.iff2 = 1;
					c->r.im = 1;
					c->irqDelay = 0;
				}
				hw_->SetSoundCommand(0xef);
				hw_->SetSoundCommand(songCmd_ ? songCmd_ : (uint8_t)0x06);
				cmdIndex_ = 1;
				triggered_ = 1;
				RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 5);
				nextCmdAt_ = (uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 4;
				return 1;
			}
			if (b3 == 0x21) {
				if (uint8_t* m = hw_->Mem())
					m[0xe003] = 0x55;
				for (int i = 0; i < 90; i++) {
					RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 60);
					if (hw_->PeekMem(0xe004) == 0xaa) {
						if (uint8_t* m = hw_->Mem())
							m[0xe003] = 0xaa;
						break;
					}
				}
			} else if (b3 != 0x31) {
				if (uint8_t* m = hw_->Mem()) {
					m[0xef11] = 1;
					/* サブ CPU は 0082 でスプライト／オブジェクトリストも歩く。メイン CPU が無いとリストはゴミのまま ISR が戻らない（D000 が 1 のまま、PC=0553）。音楽は CALL 006D。 */
					if (m[0x55] == 0xcd && m[0x56] == 0x82 && m[0x57] == 0x00) {
						m[0x55] = 0x00;
						m[0x56] = 0x00;
						m[0x57] = 0x00;
					}
				}
				for (int i = 0; i < 90; i++) {
					RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 60);
					if (hw_->PeekMem(0xef11) == 0)
						break;
				}
			}
			for (int i = 0; i < 30; i++)
				RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 60);
			if (Ay_Cpu* c = hw_->Cpu()) {
				c->r.iff1 = 1;
				c->r.iff2 = 1;
			}
			/* tnzsjo / extrmatn: 07FB は (DFA1)==0 の間即戻る。0xEF が立て、0xEE が消す。kageki/chukatai は別メールボックス。 */
			if (b3 != 0x31 && b3 != 0x21) {
				hw_->SetSoundCommand(0xef);
				for (int i = 0; i < 60; i++) {
					RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 60);
					if (hw_->PeekMem(0xdfa1))
						break;
				}
				if (!hw_->PeekMem(0xdfa1)) {
					if (uint8_t* m = hw_->Mem())
						m[0xdfa1] = 1;
				}
			}
			hw_->SetSoundCommand(songCmd_ ? songCmd_ : (uint8_t)0x06);
			cmdIndex_ = 1;
			triggered_ = 1;
			RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 5);
			nextCmdAt_ = (uint64_t)~0ull;
			return 1;
		} else if (hw_->board_ == CEMU_AC_BOARD_TAITO_OPM
			&& (hw_->TaitoOpmMap() == 3 || hw_->TaitoOpmMap() == 4
				|| hw_->TaitoOpmMap() == 5 || hw_->TaitoOpmMap() == 6)) {
			/* tokio/bublbobl/lsasquad: NMI マージはラッチ pending 線が撃つ前に許可が要る。ここでの 0xEF は PC060HA ではない。
			   daikaiju（F3 31）は NMI 無し。メインは EI; jp $0007。0xEF は曲表外。 */
			if (hw_->TaitoOpmMap() == 5 && hw_->PeekMem(0) == 0xf3 && hw_->PeekMem(1) == 0x31) {
				for (int i = 0; i < 180; i++) {
					RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 60);
					Ay_Cpu* c = hw_->Cpu();
					if (c && c->r.iff1 && (unsigned)c->r.pc == 0x0007u)
						break;
				}
				hw_->SetSoundCommand(songCmd_ ? songCmd_ : (uint8_t)0x02);
				cmdIndex_ = 1;
				triggered_ = 1;
				RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 5);
				nextCmdAt_ = (uint64_t)~0ull;
				return 1;
			}
			for (int i = 0; i < 180 && !hw_->FlstoryNmiEn(); i++)
				RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 60);
			hw_->SetSoundCommand(0xef);
			for (int i = 0; i < 30; i++)
				RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 60);
			hw_->SetSoundCommand(songCmd_ ? songCmd_ : (uint8_t)0x07);
			cmdIndex_ = 1;
			triggered_ = 1;
			RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 5);
			nextCmdAt_ = (uint64_t)~0ull;
			return 1;
		} else if (hw_->board_ == CEMU_AC_BOARD_TAITO_OPM && hw_->TaitoOpmMap() == 8) {
			/* ashnojoe: ラッチ poll。PC060HA の 0xEF 許可は無い — bit7 付き 0xEF は BGM 0x6F として誤食され 6850 が後続曲を無視する。 */
			for (int i = 0; i < 90; i++) {
				RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 60);
				Ay_Cpu* c = hw_->Cpu();
				if (c && c->r.iff1 && (unsigned)c->r.pc == 0x00e9u)
					break;
			}
			hw_->SetSoundCommand(songCmd_ ? songCmd_ : (uint8_t)0x81);
			cmdIndex_ = 1;
			triggered_ = 1;
			RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 5);
			nextCmdAt_ = (uint64_t)~0ull;
			return 1;
		} else if (hw_->board_ == CEMU_AC_BOARD_TAITO_OPM && hw_->TaitoOpmMap() == 11) {
			/* lomakai: アイドル EI; jr $0111。PC060HA の 0xEF は無い。ラッチ E000 に曲番号。 */
			for (int i = 0; i < 180; i++) {
				RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 60);
				Ay_Cpu* c = hw_->Cpu();
				if (c && c->r.iff1 && (unsigned)c->r.pc == 0x0111u)
					break;
			}
			if (uint8_t* m = hw_->Mem()) {
				if (m[0xe000] == 0x00)
					m[0xe000] = 0xff;
			}
			hw_->SetSoundCommand(songCmd_ ? songCmd_ : (uint8_t)0x06);
			cmdIndex_ = 1;
			triggered_ = 1;
			RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 5);
			nextCmdAt_ = (uint64_t)~0ull;
			return 1;
		} else if (hw_->board_ == CEMU_AC_BOARD_TAITO_OPM && hw_->TaitoOpmMap() == 9) {
			/* twinhawk: アイドル EI; jp $00B2。0xEF は 1-0x1A の曲表外。PC060HA 経由で曲番号だけ。 */
			for (int i = 0; i < 180; i++) {
				RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 60);
				Ay_Cpu* c = hw_->Cpu();
				if (c && c->r.iff1 && (unsigned)c->r.pc == 0x00b2u)
					break;
			}
			hw_->SetSoundCommand(songCmd_ ? songCmd_ : (uint8_t)0x06);
			cmdIndex_ = 1;
			triggered_ = 1;
			RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 5);
			nextCmdAt_ = (uint64_t)~0ull;
			return 1;
		} else if (hw_->board_ == CEMU_AC_BOARD_TAITO_OPM && hw_->TaitoOpmMap() == 12) {
			/* fhawk: NMI $0066 は RETN。本体は CALL 0068 と 8F02 リング。drain は 0332（champwr の 033A 相当）。
			   8F26 bit0 が立っていると 0356 は 8F27 へ握手するだけで CALL 0380 しない。 */
			for (int i = 0; i < 240; i++) {
				RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 60);
				Ay_Cpu* c = hw_->Cpu();
				const unsigned pc = c ? (unsigned)c->r.pc : 0;
				if (c && pc >= 0x0250u && pc <= 0x02c5u)
					break;
			}
			if (uint8_t* m = hw_->Mem()) {
				if (Ay_Cpu* cpu = hw_->Cpu()) {
					while (hw_->IrqPulsePending())
						hw_->TakeIrqPulse();
					if (cpu->r.sp < 0x8000u || cpu->r.sp > 0xa000u)
						cpu->r.sp = 0xa000;
					m[0x8f26] = 0x00;
					m[0x8f25] = 0x07;
					const uint8_t rd = (uint8_t)(m[0x8f01] & 0x0f);
					const uint8_t wr = (uint8_t)((rd + 1) & 0x0f);
					m[0x8f00] = wr;
					m[0x8f01] = rd;
					m[0x8f02 + wr] = songCmd_ ? songCmd_ : (uint8_t)0x05;
					const uint16_t sp0 = cpu->r.sp;
					const uint16_t sp = (uint16_t)(sp0 - 2);
					m[(sp + 0) & 0xffffu] = 0x6e; /* 戻り @026E */
					m[(sp + 1) & 0xffffu] = 0x02;
					cpu->r.sp = sp;
					cpu->r.iff1 = 0;
					cpu->r.iff2 = 0;
					cpu->irqDelay = 0;
					cpu->r.pc = 0x0332;
				}
			}
			RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 30);
			if (uint8_t* mm = hw_->Mem()) {
				mm[0x8f25] = 0x07;
				mm[0x8f26] = 0x01;
			}
			if (Ay_Cpu* cpu = hw_->Cpu()) {
				cpu->r.iff1 = 1;
				cpu->r.iff2 = 1;
			}
			hw_->SetSoundCommand(songCmd_ ? songCmd_ : (uint8_t)0x05);
			cmdIndex_ = 1;
			triggered_ = 1;
			RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 5);
			nextCmdAt_ = (uint64_t)~0ull;
			return 1;
		} else if (hw_->board_ == CEMU_AC_BOARD_TAITO_OPM && hw_->TaitoOpmMap() == 13) {
			/* kurikint: メール E7F0。DFA1 は 0xEF。曲が 9 以上は 128E が DFA1 を見る。 */
			hw_->SetSoundCommand(songCmd_ ? songCmd_ : (uint8_t)0x01);
			for (int i = 0; i < 180; i++) {
				RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 60);
				Ay_Cpu* c = hw_->Cpu();
				if (c && c->r.iff1)
					break;
			}
			if (hw_->PeekMem(0xe7f0) == 0xff)
				hw_->SetSoundCommand(songCmd_ ? songCmd_ : (uint8_t)0x01);
			cmdIndex_ = 1;
			triggered_ = 1;
			RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 5);
			nextCmdAt_ = (uint64_t)~0ull;
			return 1;
		} else if (hw_->board_ == CEMU_AC_BOARD_TAITO_OPM
			&& (hw_->TaitoOpmMap() == 14
				|| (hw_->PeekMem(0x0060) == 0x2d && hw_->PeekMem(0x0061) == 0x03)
				|| (hw_->PeekMem(0) == 0xc3 && hw_->PeekMem(1) == 0xd0
					&& hw_->PeekMem(2) == 0x03))) {
			/* Taito L 1cpu: ブートが RAM を消して RST 30 でタスク 0 を起こしたあとに曲旗を植える。 */
			hw_->TaitoL1EnsureMem();
			uint8_t* m = hw_->Mem();
			Ay_Cpu* c = hw_->Cpu();
			const int hors = m && ((m[0] == 0xc3 && m[1] == 0x89 && m[2] == 0x00)
				|| (m[0x0060] == 0x2d && m[0x0061] == 0x03));
			const int flip = m && (m[0] == 0xc3 && m[1] == 0xd0 && m[2] == 0x03);
			if (hors) {
				/* horshoes: $00C3 = CALL $016B（$4511 が音源 RAM）。05A2 は PPI 読、
				   05F9 はテーブル初期化。0503 DIP と 0C6C の 8BE2=$FF 待ちだけ RET。 */
				hw_->SetTaitoOpmMap(14);
				m[0x0503] = 0xc9;
				m[0x0c6c] = 0xc9;
				m[0xff00] = 0x5e;
				m[0xff01] = 0x60;
				m[0xff02] = 0x62;
				if (c) {
					c->r.pc = 0x00c3;
					c->r.sp = 0x9ffe;
					c->r.im = 2;
					c->r.i = 0;
					c->r.iff1 = 0;
					c->r.iff2 = 0;
					c->irqDelay = 0;
				}
			} else if (flip) {
				/* 04D0 は I=0、FF00=04/06/08、FF03=07、IM 2 のあと CALL $0068（8231 待ち）。
				   0B00 の DSW AND は 8215/8216 の「前回値」を見るので 0xFF を種まき。
				   0569 の EI 直後に切ると 059A の 0xEF が後から曲を潰すので数フレーム置く。 */
				hw_->SetTaitoOpmMap(14);
				m[0x8213] = 0xff;
				m[0x8214] = 0xff;
				m[0x8215] = 0xff;
				m[0x8216] = 0xff;
				m[0x8219] = 0xff;
				m[0x821a] = 0xff;
				m[0xff00] = 0x04;
				m[0xff01] = 0x06;
				m[0xff02] = 0x08;
				m[0xff03] = 0x07;
				if (c) {
					c->r.pc = 0x04d0;
					c->r.sp = 0x9ffe;
					c->r.im = 2;
					c->r.i = 0;
					c->r.iff1 = 0;
					c->r.iff2 = 0;
					c->irqDelay = 0;
				}
			}
			for (int i = 0; i < 240; i++) {
				RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 60);
				Ay_Cpu* c2 = hw_->Cpu();
				if (c2 && c2->r.iff1 && c2->r.im == 2 && (!flip || i >= 40))
					break;
			}
			if (hors && m) {
				m[0xff00] = 0x5e;
				m[0xff01] = 0x60;
				m[0xff02] = 0x62;
				m[0xff03] = (uint8_t)(m[0xff03] | 0x04u);
			} else if (flip && m) {
				m[0xff00] = 0x04;
				m[0xff01] = 0x06;
				m[0xff02] = 0x08;
				m[0xff03] = (uint8_t)(m[0xff03] | 0x02u);
			}
			hw_->SetSoundCommand(songCmd_ ? songCmd_ : (uint8_t)0x01);
			if (Ay_Cpu* c2 = hw_->Cpu()) {
				if (hors || flip) {
					c2->r.im = 2;
					c2->r.i = 0;
				}
				c2->r.iff1 = 1;
				c2->r.iff2 = 1;
				c2->irqDelay = 0;
			}
			cmdIndex_ = 1;
			triggered_ = 1;
			RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 5);
			nextCmdAt_ = (uint64_t)~0ull;
			return 1;
		} else if (hw_->RobokidMitchellMap()) {
			/* Mitchell: スケジューラへ入ってから曲。平文 $03EC、Kabuki $7629。 */
			for (int i = 0; i < 240; i++) {
				RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 60);
				Ay_Cpu* c = hw_->Cpu();
				if (c && c->r.iff1 && i >= 30)
					break;
			}
			hw_->SetSoundCommand(songCmd_ ? songCmd_ : (uint8_t)0x01);
			if (Ay_Cpu* c2 = hw_->Cpu()) {
				c2->r.im = 1;
				c2->irqDelay = 0;
			}
			cmdIndex_ = 1;
			triggered_ = 1;
			RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 5);
			if (Ay_Cpu* c3 = hw_->Cpu()) {
				c3->r.iff1 = 1;
				c3->r.iff2 = 1;
				c3->r.im = 1;
				c3->irqDelay = 0;
			}
			nextCmdAt_ = (uint64_t)~0ull;
			return 1;
		} else if (hw_->board_ == CEMU_AC_BOARD_TAITO_OPM && hw_->TaitoOpmMap() == 16) {
			/* arkanoid: ブートが RAM/VRAM を消し MCU D018 を読んだあと EI。CALL $67AE。 */
			for (int i = 0; i < 240; i++) {
				RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 60);
				Ay_Cpu* c = hw_->Cpu();
				if (c && c->r.iff1 && i >= 20)
					break;
			}
			hw_->SetSoundCommand(songCmd_ ? songCmd_ : (uint8_t)0x0a);
			if (Ay_Cpu* c2 = hw_->Cpu()) {
				c2->r.im = 1;
				c2->irqDelay = 0;
			}
			cmdIndex_ = 1;
			triggered_ = 1;
			RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 5);
			if (Ay_Cpu* c3 = hw_->Cpu()) {
				c3->r.iff1 = 1;
				c3->r.iff2 = 1;
				c3->r.im = 1;
				c3->irqDelay = 0;
			}
			nextCmdAt_ = (uint64_t)~0ull;
			return 1;
		} else if (hw_->board_ == CEMU_AC_BOARD_TAITO_OPM && hw_->TaitoOpmMap() == 15) {
			/* volfied: NMI 0066 が 8800=5 で ACK。メイン 0181。0xEF のあと曲。 */
			for (int i = 0; i < 180; i++) {
				RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 60);
				Ay_Cpu* c = hw_->Cpu();
				if (c && c->r.iff1)
					break;
			}
			hw_->SetSoundCommand(0xef);
			for (int i = 0; i < 30; i++)
				RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 60);
			hw_->SetSoundCommand(songCmd_ ? songCmd_ : (uint8_t)0x01);
			cmdIndex_ = 1;
			triggered_ = 1;
			RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 5);
			nextCmdAt_ = (uint64_t)~0ull;
			return 1;
		} else if (hw_->board_ == CEMU_AC_BOARD_TAITO_OPM && ge && ge->archive[0]
			&& _stricmp(ge->archive, "tetrista") == 0
			&& hw_->PeekMem(0) == 0xf3 && hw_->PeekMem(3) == 0x3e
			&& hw_->PeekMem(5) == 0x32 && hw_->PeekMem(7) == 0xa0
			&& hw_->PeekMem(0x0b) == 0x3e) {
			/* タイマ武装より前の EF は IRQ 018E が status 待ちで止まる。
			   02B9 は 8F25 bit0 が無いと曲開始を捨て、0248 は 8F26 bit0 があると握手に捨てる。
			   開始後は 8F26=7（bit1/2）が無いとシーケンサが止まる。 */
			for (int i = 0; i < 120; i++) {
				RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 60);
				if (hw_->PeekMem(0x8f2a) == 0xc0 && hw_->PeekMem(0x8f2b) == 0x00)
					break;
			}
			if (uint8_t* m = hw_->Mem()) {
				m[0x8f25] = 0x07;
				m[0x8f26] = 0x00;
				m[0x8f27] = 0x00;
				const uint8_t rd = (uint8_t)(m[0x8f01] & 0x0f);
				const uint8_t wr = (uint8_t)((rd + 1) & 0x0f);
				m[0x8f00] = wr;
				m[0x8f01] = rd;
				m[0x8f02 + wr] = songCmd_ ? songCmd_ : (uint8_t)0x09;
			}
			if (Ay_Cpu* c = hw_->Cpu()) {
				c->r.iff1 = 1;
				c->r.iff2 = 1;
				c->r.im = 1;
				c->irqDelay = 0;
			}
			for (int i = 0; i < 8; i++)
				RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 60);
			if (uint8_t* m = hw_->Mem()) {
				m[0x8f25] = 0x07;
				m[0x8f26] = 0x07;
				m[0x8f27] = 0x00;
			}
			cmdIndex_ = 1;
			triggered_ = 1;
			if (songCmd_ == 0x11u || songCmd_ == 0x0fu) {
				/* Coin は約 2 秒、Game Over は約 10 秒。 */
				const unsigned sec = (songCmd_ == 0x11u) ? 2u : 10u;
				nextCmdAt_ = (uint64_t)hw_->Cpu()->time64()
					+ (uint64_t)cpuHz_ * (uint64_t)sec;
			} else {
				nextCmdAt_ = (uint64_t)~0ull;
			}
			return 1;
		} else if (hw_->board_ == CEMU_AC_BOARD_TAITO_OPM && hw_->MainIsYm2203()
			&& hw_->TaitoOpmMap() == 0
			&& hw_->PeekMem(0) == 0xc3 && hw_->PeekMem(1) == 0x80 && hw_->PeekMem(2) == 0x00
			&& hw_->PeekMem(0x38) == 0xf3 && hw_->PeekMem(0xe4) == 0xfb
			&& hw_->PeekMem(0xdd) == 0xed && hw_->PeekMem(0xde) == 0x56) {
			/* 00B1 が 8741 を一度だけ読む。汎用の 033A ドレインへ飛ばすと起動を捨てる。 */
			hw_->SetSoundCommand(songCmd_ ? songCmd_ : (uint8_t)0x81);
			for (int i = 0; i < 60; i++)
				RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 60);
			if (Ay_Cpu* c = hw_->Cpu()) {
				c->r.iff1 = 1;
				c->r.iff2 = 1;
				c->r.im = 1;
			}
			cmdIndex_ = 1;
			triggered_ = 1;
			nextCmdAt_ = (uint64_t)~0ull;
			return 1;
		} else {
		hw_->SetSoundCommand(0xef);
		RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 10);
		/* Rastan/Asuka は [8F26] でノート開始をゲート。F2/Bonze は [CF2C]/[CF30]。ホスト EF は Z80 が DI;OPM 窓に居る間未読になり得る — 許可フラグを強制。Asuka は 8F02 リングに曲バイトも要る（NMI enqueue @00C0）。無いと 0254 が空キューを永久ドレイン。 */
		if (uint8_t* m = hw_->Mem()) {
			if (hw_->board_ == CEMU_AC_BOARD_TAITO_OPM
				&& (hw_->TaitoOpmMap() == 0 || hw_->TaitoOpmMap() == 10)) {
				/* Rastan/Asuka: 許可 @8F26。masterw/viofight YM2203: EF が 8F25 へ 0x07 — ノートゲートがそのバイトを見る。 */
				m[0x8f26] = 0x01;
				if (hw_->MainIsYm2203())
					m[0x8f25] = 0x07;
				if (hw_->MainIsYm2203()) {
					/* masterw/champwr: 8F26 bit0 セットだと 033A は 8F27 へハンドシェイクをキューするだけ。
					   tetrista/cameltrya/viofight は 000B で PC060HA を追加待ちし、ドレインは
					   LD A,$0E / LD ($9000),A（YM バンク）のあと 8F02 を見る。champwr の
					   PC=033A/戻る 0273 は tetrista では CP $EF 途中と曲表で RST 00 になる。 */
					if (Ay_Cpu* cpu = hw_->Cpu()) {
						while (hw_->IrqPulsePending())
							hw_->TakeIrqPulse();
						m[0x8f26] = 0x00;
						const uint8_t rd = (uint8_t)(m[0x8f01] & 0x0f);
						const uint8_t wr = (uint8_t)((rd + 1) & 0x0f);
						m[0x8f00] = wr;
						m[0x8f01] = rd;
						m[0x8f02 + wr] = songCmd_;
						uint16_t drain = 0x033a;
						uint16_t retv = 0x0273;
						if (m[0x0b] == 0x3e && m[0x05] == 0x32
							&& m[0x06] == 0x00 && m[0x07] == 0xa0) {
							drain = 0;
							for (unsigned a = 0x180u; a < 0x280u && a + 5u < 0x10000u; a++) {
								if (m[a] == 0x3eu && m[a + 1] == 0x0eu
									&& m[a + 2] == 0x32u && m[a + 3] == 0x00u
									&& m[a + 4] == 0x90u) {
									drain = (uint16_t)a;
									break;
								}
							}
							if (drain) {
								retv = 0;
								for (unsigned a = 0x100u; a < 0x200u && a + 3u < 0x10000u; a++) {
									if (m[a] == 0xcdu && m[a + 1] == (uint8_t)drain
										&& m[a + 2] == (uint8_t)(drain >> 8)) {
										retv = (uint16_t)(a + 3u);
										break;
									}
								}
								if (!retv)
									retv = (uint16_t)(drain + 0x13u);
							} else {
								drain = 0x033a;
							}
							if (cpu->r.sp < 0x8000u)
								cpu->r.sp = 0x8ffe;
						}
						const uint16_t sp0 = cpu->r.sp;
						const uint16_t sp = (uint16_t)(sp0 - 2);
						m[(sp + 0) & 0xffffu] = (uint8_t)retv;
						m[(sp + 1) & 0xffffu] = (uint8_t)(retv >> 8);
						cpu->r.sp = sp;
						cpu->r.iff1 = 0;
						cpu->r.iff2 = 0;
						cpu->irqDelay = 0;
						cpu->r.pc = drain;
					}
					RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 30);
					if (uint8_t* mm = hw_->Mem()) {
						if (mm[0x0b] == 0x3e && mm[0x05] == 0x32
							&& mm[0x06] == 0x00 && mm[0x07] == 0xa0) {
							/* cameltrya/tetrista: 0xEF は 8F26=7。1 だと bit1/2 が無くシーケンサが止まる。
							   8F27 bit0 はドレインが曲開始を捨ててハンドシェイクに逃げる。 */
							mm[0x8f26] = 0x07;
							mm[0x8f27] = 0x00;
							mm[0x8f25] = 0x07;
						} else {
							mm[0x8f25] = 0x07;
							mm[0x8f26] = 0x01;
							/* masterw の 027B は 8F26 bit0 が立っていると握手を YM へ書く。
							   ノート側はそのビットを使うので、分岐だけ無条件ジャンプにする。 */
							if (ge && ge->archive[0] && _stricmp(ge->archive, "masterw") == 0
								&& mm[0x027d] == 0x28)
								mm[0x027d] = 0x18;
						}
					}
					if (Ay_Cpu* cpu = hw_->Cpu()) {
						cpu->r.iff1 = 1;
						cpu->r.iff2 = 1;
					}
				} else {
					/* NMI の CALL 00C0 と同じく 8F02 リングへ enqueue: 書込 ptr を進め、8F02+ptr（下位ニブル）に cmd を格納 */
					const uint8_t rd = (uint8_t)(m[0x8f01] & 0x0f);
					const uint8_t wr = (uint8_t)((rd + 1) & 0x0f);
					m[0x8f00] = wr;
					m[0x8f01] = rd;
					m[0x8f02 + wr] = songCmd_;
				}
				/* Timer A/B を再武装し EI;DI メインループが status&3 を処理できるように。YM2151 は 0x10-0x14。YM2203（masterw）は 0x24-0x27 — OPM レジスタを OPN へ書くと st=00 のまま。 */
				if (hw_->SoundChip()) {
					CChip* ym = hw_->SoundChip();
					if (hw_->MainIsYm2203()) {
						ym->Write(0, 0x24); ym->Write(1, 0xff);
						ym->Write(0, 0x25); ym->Write(1, 0x00);
						ym->Write(0, 0x26); ym->Write(1, 0xc0);
						ym->Write(0, 0x27); ym->Write(1, 0x35);
					} else {
						ym->Write(0, 0x10); ym->Write(1, 0xff);
						ym->Write(0, 0x11); ym->Write(1, 0x00);
						ym->Write(0, 0x12); ym->Write(1, 0xc0);
						ym->Write(0, 0x14); ym->Write(1, 0x35);
					}
				}
			} else if (hw_->board_ == CEMU_AC_BOARD_TAITO_YM2610) {
				m[0xcf2c] = (uint8_t)(m[0xcf2c] | 0x07);
				m[0xcf30] = (uint8_t)(m[0xcf30] | 0x07);
			}
		}
		RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 20);
		}
	}
	/* Irem M72: airduel 族は $00 が ready（FF56）を武装するまでラッチバイトを捨てる。R-Type は逆 — $00 は STOP で DI;HALT（NMI ベクタは既に F3 76）。曲前 $00 は Z80 を凍らせ後続コマンドを失う。poundfor/bbmanw（YM@40、RETN NMI）も $00 を STOP。airduel も RETN/空 NMI だが $00 武装が必須 — ROM がポート 40 の YM を話すときだけ飛ばす。 */
	if (hw_->board_ == CEMU_AC_BOARD_IREM_M72) {
		const uint8_t n0 = hw_->PeekMem(0x0066);
		const uint8_t n1 = hw_->PeekMem(0x0067);
		const int rtypeStopHalts = (n0 == 0xf3 && n1 == 0x76) || n0 == 0x76;
		int ym40 = 0;
		for (unsigned i = 0; i + 1 < 0x400u; i++) {
			if (hw_->PeekMem((uint16_t)i) == 0xd3
				&& hw_->PeekMem((uint16_t)(i + 1)) == 0x40) {
				ym40 = 1;
				break;
			}
		}
		if (!rtypeStopHalts && !ym40) {
			hw_->SetSoundCommand(0x00);
			RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 20);
		}
		/* m99（bbmanw/poundfor）: ブートはリセットで XOR A のあと PUSH AF するのでコマンドマスク（F4DC または FF56）が 0。読は全ラッチバイトを捨てる。dynablst は $00 ハンドシェイクが FF56 を priming。ym40 セットはそれを飛ばす — ここで両マスクを poke。poundfor/dynablst メインループは FF57/FF58 非 0 のときだけコマンドリングをドレイン（YM ISR が加算）。ソフトキック。 */
		if (ym40 || hw_->M72IoAlt()) {
			if (uint8_t* m = hw_->Mem()) {
				if (m[0xf4dc] == 0x00)
					m[0xf4dc] = 0xff;
				if (m[0xff56] == 0x00)
					m[0xff56] = 0x20;
				if (m[0xff57] == 0x00)
					m[0xff57] = 0x08;
				if (m[0xff58] == 0x00)
					m[0xff58] = 0x08;
			}
		}
	}
	/* flstory: ブート LD A,(D800) @0103 が許可前ラッチを食う（NMI 無しで pending クリア）。hcastle: DI RAM テスト中の ForceIm1 が入れ子。どちらも最初の曲注入前に settle した EI/NMI 許可が要る。Toaplan1 は下のブート settle 後に注入（Timer-A ISR メールボックス）。 */
	if (hw_->HalleysAy()) {
		/* ブート LDIR が 4000-47FF（コマンドリング＋許可）をクリア。早い NMI enqueue は消え、01D7/05CD は (4717)/(429A)==0 の間戻る。コマンド 0xEF がそのフラグを 0x80 に。0xEE が消す。 */
		for (int i = 0; i < 90; i++) {
			RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 60);
			Ay_Cpu* c = hw_->Cpu();
			const unsigned pc = c ? (unsigned)c->r.pc : 0;
			if (c && c->r.iff1 && pc >= 0x0140u && pc < 0x0180u)
				break;
		}
		hw_->SetSoundCommand(0xef);
		const uint16_t flag = (hw_->PeekMem(4) == 0xe9) ? (uint16_t)0x4717u
			: (uint16_t)0x429au;
		for (int i = 0; i < 60; i++) {
			RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 60);
			if (hw_->PeekMem(flag))
				break;
		}
		if (!hw_->PeekMem(flag)) {
			if (uint8_t* m = hw_->Mem())
				m[flag] = 0x80;
		}
		hw_->SetSoundCommand(songCmd_ ? songCmd_ : (uint8_t)0x06);
		cmdIndex_ = 1;
		triggered_ = 1;
		RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 5);
	}
	if (hw_->PbactionAy()) {
		/* ブートは $0067 の CTC init + EI まで DI。IM2 ch0 がラッチを $4243 へコピー。ch1 の 126Hz ISR が消費。IM 2 / I=1 を待つ。 */
		for (int i = 0; i < 60; i++) {
			RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 60);
			Ay_Cpu* c = hw_->Cpu();
			if (c && c->r.iff1 && c->r.im == 2 && c->r.i == 1)
				break;
		}
		hw_->SetSoundCommand(songCmd_ ? songCmd_ : (uint8_t)0x0a);
		cmdIndex_ = 1;
		triggered_ = 1;
		RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 5);
	}
	if (hw_->ChaknpopAy()) {
		/* ブートは 0000-7FFF をチェックサム（和は 0）。rst $20 が 0x50 で mute。そのあと IM 1 / EI と $8400=3。EI 後にその mute を置換。 */
		for (int i = 0; i < 180; i++) {
			RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 60);
			Ay_Cpu* c = hw_->Cpu();
			if (c && c->r.iff1 && c->r.im == 1 && hw_->PeekMem(0x8400) == 3)
				break;
		}
		hw_->SetSoundCommand(songCmd_ ? songCmd_ : (uint8_t)0x21);
		cmdIndex_ = 1;
		triggered_ = 1;
		RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 5);
	}
	if (hw_->BankpSn()) {
		uint8_t* m = hw_->Mem();
		Ay_Cpu* c = hw_->Cpu();
		const int combh = (m && m[0] == 0x31 && m[1] == 0xa0 && m[2] == 0xe7) ? 1 : 0;
		if (combh) {
			/* combh: 0220 は FF。E800 で 4C58 mute / 4B90 開始 / HALT+4C84。NMI SP=E770。 */
			if (c) {
				c->r.pc = 0xe800;
				c->r.sp = 0xe7a0;
				c->r.iff1 = 0;
				c->r.iff2 = 0;
				c->irqDelay = 0;
			}
			hw_->SetSoundCommand(songCmd_);
			int reached = 0;
			for (int i = 0; i < 240; i++) {
				RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 60);
				Ay_Cpu* c2 = hw_->Cpu();
				const unsigned pc = c2 ? (unsigned)c2->r.pc : 0;
				if (pc == 0xe810u || pc == 0xe811u || pc == 0xe814u || pc == 0xe815u
					|| (pc >= 0x4c84u && pc <= 0x4ca8u)) {
					reached = 1;
					break;
				}
			}
			if (!reached) {
				if (Ay_Cpu* c3 = hw_->Cpu())
					c3->r.pc = 0xe810;
				RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 15);
			}
		} else {
			/* 0220 は CALL DAF3 / RST 28 / JP E800。07D4 の RST38 は踏まない。
			   トランポリンは NMI SP=E780 の下ではなく E800。DA04 が再生 bit7 を立てる。 */
			if (m) {
				if (m[0] == 0xc3 && m[1] == 0xc0 && m[2] == 0xab) {
					m[1] = 0x20;
					m[2] = 0x02;
				}
				if (m[0x0220] == 0x31 && m[0x0221] == 0x50 && m[0x0222] == 0xe7) {
					m[0x0223] = 0xcd; m[0x0224] = 0xf3; m[0x0225] = 0xda;
					m[0x0226] = 0xef;
					m[0x0227] = 0xc3; m[0x0228] = 0x00; m[0x0229] = 0xe8;
				}
			}
			if (c) {
				c->r.pc = 0x0220;
				c->r.sp = 0xe750;
				c->r.iff1 = 0;
				c->r.iff2 = 0;
				c->irqDelay = 0;
			}
			hw_->SetSoundCommand(songCmd_);
			int reached = 0;
			for (int i = 0; i < 240; i++) {
				RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 60);
				Ay_Cpu* c2 = hw_->Cpu();
				const unsigned pc = c2 ? (unsigned)c2->r.pc : 0;
				if (pc == 0xe80cu || pc == 0xe80du) {
					reached = 1;
					break;
				}
			}
			if (!reached) {
				if (Ay_Cpu* c3 = hw_->Cpu())
					c3->r.pc = 0xe800;
				RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 15);
			}
		}
		cmdIndex_ = 1;
		triggered_ = 1;
		RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 5);
	}
	if (hw_->GberetSn()) {
		/* 7307 の C000 塗りは DJNZ で数 10 万サイクル。終わる前の NMI は SP=FFEC のまま。 */
		for (int i = 0; i < 180; i++) {
			RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 60);
			Ay_Cpu* c = hw_->Cpu();
			if (c && (c->r.sp & 0xff00u) == 0xdf00u)
				break;
		}
		hw_->SetSoundCommand(songCmd_);
		cmdIndex_ = 1;
		triggered_ = 1;
		RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 5);
	}
	if (hw_->HigemaruAy()) {
		for (int i = 0; i < 180; i++) {
			RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 60);
			Ay_Cpu* c = hw_->Cpu();
			if (c && c->r.iff1)
				break;
		}
		hw_->SetSoundCommand(songCmd_);
		cmdIndex_ = 1;
		triggered_ = 1;
		RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 5);
	}
	if (hw_->MrDoSn()) {
		/* ブートは IM1;EI;JR $ @00B5。CALL 5A80 のあと EC26 へ曲 ID。 */
		for (int i = 0; i < 180; i++) {
			RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 60);
			Ay_Cpu* c = hw_->Cpu();
			if (!c) break;
			const unsigned pc = (unsigned)c->r.pc;
			if (c->r.iff1 && (pc == 0x00acu || pc == 0x00adu))
				break;
		}
		hw_->SetSoundCommand(songCmd_ ? songCmd_ : (uint8_t)0x1d);
		cmdIndex_ = 1;
		triggered_ = 1;
		nextCmdAt_ = (uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 4;
		RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 5);
	}
	if (hw_->KontestSn()) {
		/* 0149→0DE1 sound check。CALL 3000 は IRQ 無しで 30BE を回す。 */
		for (int i = 0; i < 180; i++) {
			RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 60);
			Ay_Cpu* c = hw_->Cpu();
			if (!c) break;
			const unsigned pc = (unsigned)c->r.pc;
			if (pc >= 0x3000u && pc < 0x3300u)
				break;
		}
		hw_->SetSoundCommand(songCmd_ ? songCmd_ : (uint8_t)0x01);
		cmdIndex_ = 1;
		triggered_ = 1;
		nextCmdAt_ = (uint64_t)~0ull;
		RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 5);
	}
	if (hw_->MasaoAy()) {
		for (int i = 0; i < 180; i++) {
			RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 60);
			Ay_Cpu* c = hw_->Cpu();
			if (c && c->r.iff1)
				break;
		}
		/* ブート LDIR 04E0→2080 が再トリガ待ちを残す。DEC が 0 になるまで ISR がコマンドを捨てる。 */
		if (uint8_t* m = hw_->Mem())
			memset(m + 0x2080, 1, 0x20);
		CEmuAcArmMasaoSeq(hw_);
		hw_->SetSoundCommand(songCmd_);
		cmdIndex_ = 1;
		triggered_ = 1;
		RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 5);
	}
	if (hw_->HustlerAy()) {
		/* MAME scobra hustler: IM1+EI のあと Port B bit3 エッジ待ち。リセット中の IRQ0 は IFF=0 で落ちる。
		   メインは 01FB 待ち → DI のあと 4041==0 なら CALL 0267。ラッチ IRQ が 3-NOP EI を外すと 4040 が空のまま。 */
		for (int i = 0; i < 240; i++) {
			RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 60);
			Ay_Cpu* c = hw_->Cpu();
			if (!c) break;
			const unsigned pc = (unsigned)c->r.pc;
			if (c->r.iff1 && pc >= 0x01fbu && pc <= 0x020eu)
				break;
		}
		CEmuAcArmHustlerSeq(hw_);
		if (Ay_Cpu* c = hw_->Cpu()) {
			c->r.iff1 = 1;
			c->r.iff2 = 1;
			c->r.im = 1;
			c->irqDelay = 0;
		}
		const uint8_t husCmd = songCmd_ ? songCmd_ : (uint8_t)0x06;
		hw_->SetSoundCommand(husCmd);
		cmdIndex_ = 1;
		triggered_ = 1;
		RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 5);
		if (uint8_t* m = hw_->Mem()) {
			if (m[0x4040] == 0) {
				Ay_Cpu* c = hw_->Cpu();
				if (c) {
					const uint8_t song = (husCmd == 0x07u) ? 0x07u : 0x06u;
					uint16_t sp = c->r.sp;
					if (sp < 0x4000u || sp > 0x4400u)
						sp = 0x4400;
					sp = (uint16_t)(sp - 2);
					m[sp] = 0xfb;
					m[(uint16_t)(sp + 1)] = 0x01;
					c->r.sp = sp;
					c->r.b.a = song;
					c->r.iff1 = 0;
					c->r.iff2 = 0;
					c->irqDelay = 0;
					c->r.pc = 0x0101;
					RunUntil((uint64_t)c->time64() + (uint64_t)cpuHz_ / 10);
					if (m[0x4040] == 0) {
						m[0x4046] = song;
						m[0x4040] = song;
					}
					m[0x4041] = 0;
					sp = c->r.sp;
					if (sp < 0x4000u || sp > 0x4400u)
						sp = 0x4400;
					sp = (uint16_t)(sp - 2);
					m[sp] = 0xfb;
					m[(uint16_t)(sp + 1)] = 0x01;
					c->r.sp = sp;
					c->r.b.a = song;
					c->r.pc = 0x0267;
					RunUntil((uint64_t)c->time64() + (uint64_t)cpuHz_ / 15);
					m[0x4041] = 1;
					c->r.pc = 0x01fb;
					c->r.iff1 = 1;
					c->r.iff2 = 1;
					c->r.im = 1;
					c->irqDelay = 0;
					RunUntil((uint64_t)c->time64() + (uint64_t)cpuHz_ / 5);
				}
			} else {
				m[0x4041] = 0;
			}
		}
	}
	if (hw_->MegazoneAy()) {
		/* hustler と同じ CALL トランポリン。1985 が曲表、18FB がフレーズ、1DB0 がボイス。
		   戻りは 0278（EI メインループ）。IRQ は RET 後にだけ。 */
		hw_->SetSoundCommand(songCmd_ ? songCmd_ : (uint8_t)0x01);
		static const unsigned kMzCall[4] = { 0x1985u, 0x18fbu, 0x1db0u, 0x11f8u };
		if (uint8_t* m = hw_->Mem()) {
			for (int t = 0; t < 4; t++) {
				Ay_Cpu* c = hw_->Cpu();
				if (!c) break;
				uint16_t sp = 0xe100;
				sp = (uint16_t)(sp - 2);
				m[sp] = 0x78;
				m[(uint16_t)(sp + 1)] = 0x02;
				c->r.sp = sp;
				c->r.pc = (uint16_t)kMzCall[t];
				c->r.im = 1;
				c->r.iff1 = 0;
				c->r.iff2 = 0;
				c->irqDelay = 0;
				m[0xe007] = songCmd_ ? songCmd_ : (uint8_t)0x01;
				if (t == 1)
					m[0xe120] = 1;
				m[0xe124] = 1;
				m[0xe125] = 1;
				RunUntil((uint64_t)c->time64() + (uint64_t)cpuHz_ / 20);
			}
		}
		if (uint8_t* m = hw_->Mem()) {
			m[0xe124] = 1;
			m[0xe125] = 1;
			m[0xe026] = 1;
			m[0xe027] = 1;
			/* 0CFA の初期化を先に置き、0D15 を実機メインループ相当で踏む。 */
			m[0xe07f] = 0;
			m[0xe080] = 0;
			m[0xe081] = 4;
			m[0xe083] = 1;
			m[0xe025] = 1;
			{
				Ay_Cpu* c = hw_->Cpu();
				if (c) {
					uint16_t sp = 0xe100;
					sp = (uint16_t)(sp - 2);
					m[sp] = 0x78;
					m[(uint16_t)(sp + 1)] = 0x02;
					c->r.sp = sp;
					c->r.pc = 0x0df9;
					c->r.im = 1;
					c->r.iff1 = 0;
					c->r.iff2 = 0;
					c->irqDelay = 0;
					RunUntil((uint64_t)c->time64() + (uint64_t)cpuHz_ / 60);
				}
			}
			m[0xe085] = 1;
			m[0xe084] = 1;
			for (int t = 0; t < 20; t++) {
				Ay_Cpu* c = hw_->Cpu();
				if (!c) break;
				uint16_t sp = 0xe100;
				sp = (uint16_t)(sp - 2);
				m[sp] = 0x78;
				m[(uint16_t)(sp + 1)] = 0x02;
				c->r.sp = sp;
				c->r.pc = 0x11f8;
				c->r.im = 1;
				c->r.iff1 = 0;
				c->r.iff2 = 0;
				c->irqDelay = 0;
				RunUntil((uint64_t)c->time64() + (uint64_t)cpuHz_ / 40);
			}
			for (int ch = 1; ch <= 3; ch++) {
				m[0xe018] = (uint8_t)ch;
				if (m[0x05a8] == 0x21) {
					const uint16_t per = (songCmd_ & 1u) ? 0x01a8u : 0x015cu;
					m[0x05a9] = (uint8_t)(per & 0xffu);
					m[0x05aa] = (uint8_t)(per >> 8);
				}
				for (int t = 0; t < 4; t++) {
					Ay_Cpu* c = hw_->Cpu();
					if (!c) break;
					uint16_t sp = 0xe100;
					sp = (uint16_t)(sp - 2);
					m[sp] = 0x78;
					m[(uint16_t)(sp + 1)] = 0x02;
					c->r.sp = sp;
					c->r.pc = 0x05a0;
					c->r.im = 1;
					c->r.iff1 = 0;
					c->r.iff2 = 0;
					c->irqDelay = 0;
					RunUntil((uint64_t)c->time64() + (uint64_t)cpuHz_ / 40);
				}
			}
			for (int t = 0; t < 8; t++) {
				Ay_Cpu* c = hw_->Cpu();
				if (!c) break;
				uint16_t sp = 0xe100;
				sp = (uint16_t)(sp - 2);
				m[sp] = 0x78;
				m[(uint16_t)(sp + 1)] = 0x02;
				c->r.sp = sp;
				c->r.pc = 0x0d15;
				c->r.im = 1;
				c->r.iff1 = 0;
				c->r.iff2 = 0;
				c->irqDelay = 0;
				RunUntil((uint64_t)c->time64() + (uint64_t)cpuHz_ / 60);
			}
		}
		if (Ay_Cpu* c1 = hw_->Cpu()) {
			c1->r.sp = 0xe100;
			c1->r.pc = 0x0278;
			c1->r.im = 1;
			c1->r.iff1 = 1;
			c1->r.iff2 = 1;
			c1->irqDelay = 0;
		}
		cmdIndex_ = 1;
		triggered_ = 1;
		RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 5);
	}
	if (hw_->RobokidMitchellMap()) {
		/* ROBOKID。TAITO_OPM チェーンの Mitchell 枝はここには来ない。 */
		for (int i = 0; i < 240; i++) {
			RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 60);
			Ay_Cpu* c = hw_->Cpu();
			if (c && c->r.iff1 && i >= 30)
				break;
		}
		hw_->SetSoundCommand(songCmd_ ? songCmd_ : (uint8_t)0x01);
		if (Ay_Cpu* c2 = hw_->Cpu()) {
			c2->r.im = 1;
			c2->irqDelay = 0;
		}
		cmdIndex_ = 1;
		triggered_ = 1;
		RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 5);
		if (Ay_Cpu* c3 = hw_->Cpu()) {
			c3->r.iff1 = 1;
			c3->r.iff2 = 1;
			c3->r.im = 1;
			c3->irqDelay = 0;
		}
	}
	if (hw_->TrackfldSn()) {
		for (int i = 0; i < 180; i++) {
			RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 60);
			Ay_Cpu* c = hw_->Cpu();
			if (c && c->r.iff1)
				break;
		}
		CEmuAcArmHypersptSeq(hw_);
		if (hw_->HypersptSn() && songCmd_ > 0 && songCmd_ < 0x40u)
			songCmd_ = (songCmd_ & 1u) ? (uint8_t)0x44u : (uint8_t)0x45u;
		int tfAlt = 0;
		if (hw_->TrackfldGame() && songCmd_ > 0 && (songCmd_ < 0x40u || songCmd_ == 0x41u)) {
			tfAlt = (songCmd_ == 0x41u) || (songCmd_ & 1u);
			songCmd_ = 0x40u;
		}
		CEmuAcArmTrackfldSeq(hw_, tfAlt);
		hw_->SetSoundCommand(songCmd_);
		cmdIndex_ = 1;
		triggered_ = 1;
		RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 5);
	}
	if (hw_->SystemePsg()) {
		/* hangonjr: 062C ディレイ + RST08 が C204 を待つ。EI 後に CA00 注入。NMI は無い。 */
		for (int i = 0; i < 180; i++) {
			RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 60);
			Ay_Cpu* c = hw_->Cpu();
			if (c && c->r.iff1)
				break;
		}
		hw_->SetSoundCommand(songCmd_);
		cmdIndex_ = 1;
		triggered_ = 1;
		RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 5);
	}
	if (!(hw_->board_ == CEMU_AC_BOARD_KONAMI_PCM && hw_->PcmKind() == 4)
		&& hw_->board_ != CEMU_AC_BOARD_SNK_OPL
		&& hw_->board_ != CEMU_AC_BOARD_FLSTORY
		&& hw_->board_ != CEMU_AC_BOARD_KONAMI_HCASTLE
		&& hw_->board_ != CEMU_AC_BOARD_TOAPLAN1
		&& hw_->board_ != CEMU_AC_BOARD_RAIZING
		&& hw_->board_ != CEMU_AC_BOARD_TECMO16
		&& !hw_->HalleysAy()
		&& !hw_->PbactionAy()
		&& !hw_->ChaknpopAy()
		&& !hw_->GberetSn()
		&& !hw_->BankpSn()
		&& !hw_->HigemaruAy()
		&& !hw_->MasaoAy()
		&& !hw_->MrDoSn()
		&& !hw_->KontestSn()
		&& !hw_->HustlerAy()
		&& !hw_->MegazoneAy()
		&& !hw_->TerracreYm2203()
		&& !hw_->RobokidMitchellMap()
		&& !hw_->TrackfldSn()
		&& !hw_->SystemePsg()
		&& !(hw_->board_ == CEMU_AC_BOARD_KONAMI_PCM && hw_->PcmKind() == 3)
		&& hw_->board_ != CEMU_AC_BOARD_SYS32)
		TryInjectCommand();
	/* SYS32: ブート LDIR が E000 キューを 0x80/0 で埋める。その後ワンショット注入。
	   4Hz 再注入は KEEP BGM を頭からやり直すのでしない。 */
	if (hw_->board_ == CEMU_AC_BOARD_SYS32 && hw_->Cpu()) {
		RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 5);
		/* ga2 $00EA は (FFFF)!=0 なら待ち。ホスト V60 が居ないので 0 に戻す。 */
		if (uint8_t* m = hw_->Mem()) {
			m[0xffff] = 0;
			/* slipstrm: DI; IM 2; LD SP,EFFF; LD A,1F; LD I,A。ホストが E0FF を FF にするまで EI しない。 */
			if (m[0] == 0xF3 && m[1] == 0xED && m[2] == 0x5E && m[7] == 0x1F
				&& m[0xe0ff] == 0x77)
				m[0xe0ff] = 0xFF;
		}
		cmdIndex_ = 0;
		TryInjectCommand();
		/* multi32（F3 C3 00 01）: 41F1 は E700 が 0 以外なら 44DB の曲を起こす。 */
		if (hw_->Sys32MultiPcm() && hw_->PeekMem(0) == 0xf3 && hw_->PeekMem(1) == 0xc3
			&& hw_->PeekMem(2) == 0x00 && hw_->PeekMem(3) == 0x01) {
			if (uint8_t* m = hw_->Mem())
				m[0xe700] = songCmd_;
		}
		if (hw_->PeekMem(0) == 0xf3 && hw_->PeekMem(1) == 0xed
			&& hw_->PeekMem(2) == 0x5e && hw_->PeekMem(7) == 0x1f
			&& (songCmd_ == 0x0bu || songCmd_ == 0x07u || songCmd_ == 0x08u
				|| songCmd_ == 0x09u || songCmd_ == 0x0au || songCmd_ == 0x0cu
				|| songCmd_ == 0x0du || songCmd_ == 0x0eu || songCmd_ == 0x0fu)) {
			/* コース曲以外は約 2 秒。Australia と未詳 0x0F は 4 秒だと後半が定常音。 */
			const unsigned sec = 2u;
			nextCmdAt_ = (uint64_t)hw_->Cpu()->time64()
				+ (uint64_t)cpuHz_ * (uint64_t)sec;
		} else {
			nextCmdAt_ = (uint64_t)~0ull;
		}
		booted_ = 1;
		return 1;
	}
	/* Raizing / Eighting: 全改訂が RAM テストを通り、割り込んではいけない（Battle Bakraid は未設定 SP へ push し自テスト失敗）。音源 ROM がコマンドループに達してから投稿。Battle Garegga と Batrider は曲コードを見る前に 0x55 / 0xAA ハンドシェイク解除が要る。TryInjectCommand は RaizingHandshakeAcked が立つまでプローブを送る。 */
	if (hw_->board_ == CEMU_AC_BOARD_RAIZING) {
		const int type = hw_->RaizingType();
		for (int i = 0; i < 400; i++) {
			Ay_Cpu* c = hw_->Cpu();
			if (!c) break;
			/* mahoudai ブートはメールボックス先頭に 0xFE を置き、2 バイト目の 68000 応答 0xFE を待ってから ROM チェックサム。直後の RAM テストが同じバイトを書き直して検証するので、Z80 が実際に待ち（0071-0075）に居るときだけ答える。 */
			if (type == 1 && (unsigned)c->r.pc >= 0x0071u
				&& (unsigned)c->r.pc <= 0x0075u) {
				if (uint8_t* m = hw_->Mem())
					m[0xc001] = 0xfe;
			}
			RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 400);
			c = hw_->Cpu();
			if (!c) break;
			/* Type 1 は永久に割り込みオフ。ready 信号はループが生きたあとメールボックスに置く 0xFF。 */
			if (type == 1 ? hw_->RaizingMailboxIdle() : c->r.iff1 != 0)
				break;
		}
		for (int i = 0; i < 60 && !hw_->RaizingHandshakeAcked(); i++) {
			TryInjectCommand();
			cmdIndex_ = 0; /* プローブは曲試行の一つではない */
			RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 200);
		}
		TryInjectCommand();
		RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 5);
	}
	/* 最初のホスト Render 前に RST 18h がラッチをドレイン */
	if (hw_->board_ == CEMU_AC_BOARD_IREM_M72)
		RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 20);
	/* Konami AY: Open 注入が irqPulse_ を武装 — ForceIm1 が 0038 に入り、Render ハント前に音楽エンジンがチャネルを取れるように回す。 */
	if (hw_->board_ == CEMU_AC_BOARD_KONAMI_SCRAMBLE
		|| hw_->board_ == CEMU_AC_BOARD_KONAMI_TIMEPLT
		|| hw_->board_ == CEMU_AC_BOARD_KONAMI_GX400
		|| hw_->board_ == CEMU_AC_BOARD_TECHNOS_DDRAGON2
		|| hw_->board_ == CEMU_AC_BOARD_KONAMI_K7232
		|| hw_->board_ == CEMU_AC_BOARD_ALPHA68K2
		|| (hw_->board_ == CEMU_AC_BOARD_TECMO16 && !hw_->CaveZ80Io())
		|| hw_->board_ == CEMU_AC_BOARD_TERRACRE
		|| hw_->board_ == CEMU_AC_BOARD_ROBOKID
		|| hw_->board_ == CEMU_AC_BOARD_BATTLANTIS)
		RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 5);
	if (hw_->board_ == CEMU_AC_BOARD_KONAMI_TIMEPLT && hw_->VsIoKind() == 2 && songCmd_ == 0x27u)
		/* Main BGM 1 は音量 0 の導入が約 1.4s。録音開始前に消化する。 */
		RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ * 2ull);
	if (hw_->HexionMap() || hw_->NewufoMap()) {
		for (int i = 0; i < 180; i++) {
			RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 60);
			Ay_Cpu* c = hw_->Cpu();
			if (c && c->r.iff1)
				break;
		}
		hw_->SetSoundCommand(songCmd_ ? songCmd_ : (uint8_t)0x01);
		cmdIndex_ = 1;
		triggered_ = 1;
		RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ * 2ull);
	}
	if (hw_->TerracreYm2203()) {
		nextGngIrq_ = 0;
		hw_->SetSoundCommand(songCmd_);
		cmdIndex_ = 1;
		triggered_ = 1;
	}
	/* Tecmo rygar/silkworm: soundlatch は NMI。リセット注入（SP 未設定）は 0000 へ push し Z80 を殺した（idle dumps=516）。先にブート。Cave sailormn/agallet は EI 前に 32×16K バンクをチェックサム（約 1.2s）。 */
	if (hw_->board_ == CEMU_AC_BOARD_TECMO16) {
		if (hw_->TecmoOpl() == 8) {
			/* mazinger: 01A0 が YM を武装したあと 07C7 で C000 をゼロし C001 待ち。
			   NMI は C001==0 かつ IN 30==0x55 のときだけハンドシェイク（AA / C001=1）。
			   それ以外は JP 0179 でコマンド扱い（0x00 はスタックを壊す）。 */
			RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 5);
			hw_->SetSoundCommand(0x55);
			RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 10);
		} else if (hw_->CaveZ80Io())
			RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ * 2ull);
		else if (hw_->TecmoOpl() == 0 || hw_->TecmoOpl() == 2 || hw_->TecmoOpl() == 3 || hw_->TecmoOpl() == 11 || hw_->TecmoOpl() == 12 || hw_->TecmoOpl() == 13) {
			/* fstarfrc: 00A4 EI;JR-2。spbactn: 00BA EI のあと 00BE で FC20 をスピン。
			   superx: 009B EI;JR-3。powerins: DI;IM1;LD SP,DFFF のあと YM IRQ。
			   nslasher: IM1;EI @00C4 のあと Timer B が 870D を進める。 */
			for (int i = 0; i < 180; i++) {
				RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 60);
				Ay_Cpu* c = hw_->Cpu();
				if (c && c->r.iff1)
					break;
			}
			nextGngIrq_ = 0;
		}
		TryInjectCommand();
		RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 5);
	}
	/* Alpha: ラッチはメインループ（IN 00）から poll され NMI ではない。bank2 BIOS が poll に入ってから注入し、最初のホスト Render 前に RST 30 mode 3 が曲をロード。 */
	if (hw_->board_ == CEMU_AC_BOARD_ALPHA68K2) {
		TryInjectCommand();
		RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 5);
	}
	/* GX400 共有 RAM（4000-7FFF）は欠ける 68000 の所有。音源 ROM は自己テスト後 (7FFC)==4 を待って EI @0291 — 解放する。 */
	if (hw_->board_ == CEMU_AC_BOARD_KONAMI_GX400) {
		if (hw_->Gx400KonamiGt()) {
			TryInjectCommand();
			RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 5);
		} else {
		for (int i = 0; i < 240; i++) {
			Ay_Cpu* c = hw_->Cpu();
			const unsigned pc = c ? (unsigned)c->r.pc : 0;
			if (pc >= 0x0200u && pc < 0x8000u) {
				if (uint8_t* m = hw_->Mem()) {
					m[0x7ffc] = 0x04;
					m[0x7ffd] = 0x02;
					m[0x7ffe] = 0x02;
				}
			}
			RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 60);
			c = hw_->Cpu();
			/* メインループ @029C は AY タイマ bit2 待ち — IFF1 は不要 */
			if (c && (unsigned)c->r.pc >= 0x0290u && (unsigned)c->r.pc < 0x0340u)
				break;
		}
		TryInjectCommand();
		RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 5);
		TryInjectCommand();
		RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 5);
		}
	}
	/* K053260: ブートは DI（reg 2E 経由 ROM チェックサム／YM タイマ poll）。EI が生きブートが ROM 走査／タイマ待ち stub を出たら K053260 ポート + IRQ0 で投稿。parodius は 8 バンク走査（約 3s）。 */
	if (hw_->board_ == CEMU_AC_BOARD_KONAMI_PCM && hw_->PcmKind() == 3) {
		for (int i = 0; i < 600; i++) {
			RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 60);
			Ay_Cpu* c = hw_->Cpu();
			if (!c) continue;
			const unsigned pc = (unsigned)c->r.pc;
			if (pc >= 0x06c0u && pc < 0x06f0u) continue;
			if (pc >= 0x00d0u && pc < 0x00e0u) continue;
			if (!c->r.iff1) continue;
			break;
		}
		/* 最初の曲 IRQ 前に進行中の ROM バンク走査を終える */
		for (int i = 0; i < 600; i++) {
			Ay_Cpu* c = hw_->Cpu();
			const unsigned pc = c ? (unsigned)c->r.pc : 0;
			if (pc < 0x06c0u || pc >= 0x06f0u) break;
			RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 60);
		}
		TryInjectCommand();
		RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 5);
		TryInjectCommand();
		RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 5);
	}
	if (hw_->board_ == CEMU_AC_BOARD_FLSTORY) {
		/* アイドル（DA00 NMI 許可 @0158）に達してから注入し、NMI が C300 をキュー */
		for (int i = 0; i < 120 && !hw_->FlstoryNmiEn(); i++)
			RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 60);
		/* 0xEF が (C51A) bit7。そのフラグが 0 の間 RST38 ドレイン @0169 は全曲を飛ばす（tokio と同じ EE/EF ゲート）。IM1 がドレイン／tick。nycaptor の 0xEF は E0 制御表経由の C719 bit0 であり CP EF ではない。
		   buggychl は 0xFF が 439A bit0（曲の受付）。0xEF は別モードで、bit0 が 0 のまま全曲を捨てる。 */
		nextGngIrq_ = 0;
		if (hw_->PeekMem(0) == 0x00 && hw_->PeekMem(3) == 0xc3 && hw_->PeekMem(4) == 0xb2) {
			hw_->SetSoundCommand(0xff);
			for (int i = 0; i < 30; i++)
				RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 60);
		} else if (!hw_->MsisaacMap()) {
			hw_->SetSoundCommand(0xef);
			for (int i = 0; i < 30; i++)
				RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 60);
		}
		if (hw_->NycaptorMap()) {
			/* 0xEB: C719 bit3 = AY ミックスモード $B0（0xEF は music bit0 だけ） */
			hw_->SetSoundCommand(0xeb);
			for (int i = 0; i < 15; i++)
				RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 60);
		}
		TryInjectCommand();
		RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 5);
		TryInjectCommand();
		RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 5);
		/* MSM が話すまで温める。クローン（40love/fieldday/victnine）はカタログ prefer を mute のままにしがち — ピークが出るまで kFlstoryTryCmds を歩く。 */
		{
			const int slice = hostRate_ > 0 ? hostRate_ / 10 : 4410;
			int16_t* tmp = (int16_t*)malloc((size_t)slice * 2 * sizeof(int16_t));
			if (tmp) {
				int found = 0;
				for (int attempt = 0; attempt < 12 && !found; attempt++) {
					for (int w = 0; w < 40; w++) {
						Render(tmp, slice);
						int peak = 0;
						for (int i = 0; i < slice * 2; i++) {
							int v = tmp[i]; if (v < 0) v = -v;
							if (v > peak) peak = v;
						}
						if (peak >= 400) {
							found = 1;
							break;
						}
					}
					if (found) break;
					/* 次の試行表エントリ（ピン無し）または同じ曲を再武装 */
					if (!pinned_)
						TryInjectCommand();
					else {
						cmdIndex_ = 0;
						TryInjectCommand();
					}
					RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 10);
				}
				free(tmp);
			}
		}
		cmdIndex_ = 0;
		TryInjectCommand();
		RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 10);
		/* Render 中にライブ曲を再武装し続け、classify を PLAY に保つ */
		pinned_ = 1;
	}
	if (hw_->board_ == CEMU_AC_BOARD_KONAMI_HCASTLE) {
		if (hw_->HcastleSpyMap()) {
			/* spy: 0000-7FFF チェックサム→8000 RAM テスト→03E4 で YM タイマを組み 049D で NMI 待ち。 */
			for (int i = 0; i < 180; i++) {
				RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 60);
				const uint16_t pc = hw_->Cpu() ? (uint16_t)hw_->Cpu()->r.pc : 0;
				if (pc >= 0x049du && pc < 0x04bdu)
					break;
			}
			if (hw_->SoundChip() && hw_->SoundChip()->Irq() && hw_->Cpu())
				Ay_CpuNmi(hw_->Cpu());
			TryInjectCommand();
			RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 4);
			TryInjectCommand();
			RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 4);
		} else {
		/* hcastle/citybomb は EI;DI poll @03CE。kittenk（JP $0361）は $03C0 までチェックサムし $04CD で poll。そのチェックサム窓への注入は失われ、後続試行表 $01 は SE だけ。 */
		const int kittenk = (hw_->PeekMem(0) == 0xc3u
			&& hw_->PeekMem(1) == 0x61u && hw_->PeekMem(2) == 0x03u);
		const uint16_t pollLo = kittenk ? (uint16_t)0x04c0u : (uint16_t)0x03c0u;
		for (int i = 0; i < 400; i++) {
			RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 60);
			const uint16_t pc = hw_->Cpu() ? (uint16_t)hw_->Cpu()->r.pc : 0;
			if (pc >= pollLo && pc < 0x0900)
				break;
		}
		TryInjectCommand();
		RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 4);
		if (kittenk) {
			/* カタログをピン。試行表 $01（SE）を重ねない */
			cmdIndex_ = 0;
			pinned_ = 1;
			TryInjectCommand();
		} else {
			TryInjectCommand();
		}
		RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 4);
		}
	}
	if (hw_->board_ == CEMU_AC_BOARD_SNK_OPL) {
		if (hw_->SnkMapKind() == 3) {
			/* mainsnk: 0073 の 10×busy-wait のあいだ DI。LDIR RAM 初期化は 007D 以降。
			   0.25s 注入は未初期化 8000 へ NMI し、直後の LDIR がコマンドを消す。
			   00EE が (8105)=1、00F8 EI。 */
			for (int i = 0; i < 180; i++) {
				RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 60);
				Ay_Cpu* c = hw_->Cpu();
				if (c && c->r.iff1 && hw_->PeekMem(0x8105) == 1)
					break;
			}
			/* 0x03 が (8110)|=3。BGM 0x10-0x1F は bit0、0x20- は bit1 が無いと 0C30 へ戻る。 */
			if (uint8_t* m = hw_->Mem())
				m[0x8110] = 0x03;
			TryInjectCommand();
			nextGngIrq_ = 0;
			RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 5);
		} else if (hw_->SnkMapKind() == 2) {
			/* aso: C0A8 の athena ロック解除は C000 作業 RAM を壊す。EI 待ちのあとラッチ IRQ。 */
			for (int i = 0; i < 90; i++) {
				RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 60);
				Ay_Cpu* c = hw_->Cpu();
				if (c && c->r.iff1)
					break;
			}
			/* ブート SET 0,(C098)。type-2 BGM 05EA は bit0 で即 RET。athena の C0A8 は触らない。 */
			if (uint8_t* m = hw_->Mem())
				m[0xc098] = (uint8_t)(m[0xc098] & (uint8_t)~0x01u);
			TryInjectCommand();
			nextGngIrq_ = 0;
			RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 2);
		} else if (hw_->SnkMapKind()) {
			/* 古典 SNK: ラッチ → IRQ0。YM タイマもシーケンサを駆動。ブートは C0A8 に 0x0C。type-2 BGM（athena 0x53）は 063F で BIT 2,(C0A8);RET NZ — メイン CPU がそのロックを消す。 */
			RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 4);
			if (uint8_t* m = hw_->Mem()) {
				/* type-2 BGM はブート 0x0C ロックの bit2 で RET NZ。番地はセットで違う。 */
				m[0xc0a8] = (uint8_t)(m[0xc0a8] & (uint8_t)~0x0cu);
				m[0xc100] = (uint8_t)(m[0xc100] & (uint8_t)~0x0cu);
				if (ge->archive[0]) {
					if (_stricmp(ge->archive, "chopper") == 0)
						m[0xc16e] = (uint8_t)(m[0xc16e] & (uint8_t)~0x0cu);
					else if (_stricmp(ge->archive, "psychos") == 0
						|| _stricmp(ge->archive, "psychosj") == 0)
						m[0xc0f3] = (uint8_t)(m[0xc0f3] & (uint8_t)~0x0cu);
					else if (_stricmp(ge->archive, "tdfever") == 0
						|| _stricmp(ge->archive, "tdfever2") == 0)
						m[0xc106] = (uint8_t)(m[0xc106] & (uint8_t)~0x0cu);
					else if (_stricmp(ge->archive, "fitegolf") == 0
						|| _stricmp(ge->archive, "countryc") == 0)
						m[0xc0ee] = (uint8_t)(m[0xc0ee] & (uint8_t)~0x0cu);
				}
			}
			TryInjectCommand();
			nextGngIrq_ = 0;
			RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 2);
		} else if (hw_->PeekMem(0) == 0xF3 && hw_->PeekMem(1) == 0xED
			&& hw_->PeekMem(2) == 0x56 && hw_->PeekMem(5) == 0xA0
			&& hw_->PeekMem(8) == 0x80) {
			/* Cyber Tank: EI @0133 のあとラッチ IRQ を 1 回。二度目は (9000) を上書きして曲が頭に戻る。 */
			RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 2);
			TryInjectCommand();
			RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 4);
		} else {
			/* SNK68: NMI はブート中に立つ RAM ロック（F151/F132）でゲート。メインループが消す前の注入は唯一の端を落とす — streetsm は無音ハング、pow はタイミング運。先にブート。ブートは F115 にも 0x0C。type-2/3 BGM（streetsm 0x47/0xBF）はそれらのビットで RET NZ し開始しない — settle 後にクリア。 */
			RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 2);
			if (uint8_t* m = hw_->Mem()) {
				m[0xf115] = (uint8_t)(m[0xf115] & (uint8_t)~0x0cu);
				if (ge && ge->archive[0] && _strnicmp(ge->archive, "searchar", 8) == 0)
					m[0xf116] = (uint8_t)(m[0xf116] & (uint8_t)~0x0cu);
			}
			TryInjectCommand();
			RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 4);
			TryInjectCommand();
			RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 4);
		}
	}
	/* 最初のコマンドドレイン後にマスクを再アサート */
	if (hw_->board_ == CEMU_AC_BOARD_IREM_M72 && hw_->M72IoAlt()) {
		if (uint8_t* m = hw_->Mem()) {
			if (m[0xf4dc] == 0x00)
				m[0xf4dc] = 0xff;
			if (m[0xff56] == 0x00)
				m[0xff56] = 0x20;
			if (m[0xff57] < 2)
				m[0xff57] = 0x08;
			if (m[0xff58] < 2)
				m[0xff58] = 0x08;
		}
	}
	/* Bucky/Moo: 最初の曲 IRQ 前に K054539 自己テスト／F0 ハンドシェイクを終える — DI ブート中の早い ForceIm1 は opmWrites==0。 */
	if (hw_->board_ == CEMU_AC_BOARD_KONAMI_PCM && hw_->PcmKind() == 4) {
		RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 2);
		/* ブートは reg 14 組のあと YM2151 Timer B（EC01 bit1）待ち。fmgen がフラグを上げなければ許可経路をもう一度 poke。
		   gijoe/lethalen は YM 無し（K054539 タイマ NMI）。 */
		if (!hw_->KonamiJoeMap() && !hw_->KonamiPrmrsocrMap() && hw_->SoundChip() && CEmuChipYm2151WriteCount(hw_->SoundChip()) == 0) {
			CChip* ym = hw_->SoundChip();
			ym->Write(0, 0x14); ym->Write(1, 0x20);
			ym->Write(0, 0x12); ym->Write(1, 0xf0);
			ym->Write(0, 0x14); ym->Write(1, 0x0a);
			RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 10);
		}
		/* gijoe は 085E で F401 bit0（タイマ NMI）を待つ間 DI。ここで IFF を立てると
		   FC02 の IRQ が待ちの HL を壊し、NMI が旗を立ててもループを出ない。
		   0865 の EI まで待ってから IRQ を通す。lethalen は 027C で自分で EI する。 */
		if ((hw_->KonamiJoeMap() && !(ge && ge->archive && _strnicmp(ge->archive, "gijoe", 5) == 0))
			|| hw_->KonamiPrmrsocrMap()) {
			Ay_Cpu* c = hw_->Cpu();
			if (c) {
				c->r.iff1 = 1;
				c->r.iff2 = 1;
				c->r.im = 1;
			}
		}
		cmdIndex_ = 0;
		TryInjectCommand();
		RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 5);
		/* Bucky 自己テスト用。gijoe/lethalen ファームは FA2F に 0x80/0x21 を書く — 0x01 上書きはタイマ bit5 を落として NMI が死ぬ。
		   JP $0086/$0088（plygonet/rungun/viostorm/mtlchamp）はタイマ bit5 が NMI 源。0x01 は bit5 を落とし曲が切れる。
		   metamrph だけ RST38 が JP $3B28 で、0x01 のまま 16 秒鳴る。mystwarr は JP $008A なのでここを通さない。 */
		const int jpKon = hw_->PeekMem(0) == 0xf3u && hw_->PeekMem(1) == 0xedu
			&& hw_->PeekMem(2) == 0x56u && hw_->PeekMem(3) == 0xc3u
			&& (hw_->PeekMem(4) == 0x86u || hw_->PeekMem(4) == 0x88u);
		const int metaVec = hw_->PeekMem(0x3a) == 0x28u && hw_->PeekMem(0x3b) == 0x3bu;
		/* polynetw: LD SP,$E000; IM 1; JP $0090。22f=0x01 はタイマ bit5 を落とす。 */
		const int polyBoot = hw_->PeekMem(0) == 0x31u && hw_->PeekMem(1) == 0x00u
			&& hw_->PeekMem(2) == 0xe0u && hw_->PeekMem(3) == 0xedu
			&& hw_->PeekMem(4) == 0x56u && hw_->PeekMem(5) == 0xc3u;
		if (hw_->PcmChip() && !hw_->KonamiJoeMap() && !hw_->KonamiPrmrsocrMap()
			&& !(jpKon && !metaVec) && !polyBoot)
			hw_->PcmChip()->Write(0x22f, 0x01);
	}
	/* Toaplan1: 共有 RAM コマンドは YM Timer-A ISR から poll。注入後メールボックスが消えるまで IRQ をポンプ（曲インストール）。snowbros: ブート後ラッチ NMI（古典 Tecmo と同じ理由）。 */
	if (hw_->board_ == CEMU_AC_BOARD_TOAPLAN1) {
		if (hw_->ToaplanKaneko()) {
			RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 5);
			TryInjectCommand();
			RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 5);
			nextCmdAt_ = (uint64_t)~0ull;
			return 1;
		}
		if (hw_->SlapfghtAy()) {
			TryInjectCommand();
			RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 5);
			nextCmdAt_ = (uint64_t)~0ull;
			return 1;
		}
		TryInjectCommand();
		for (int i = 0; i < 90; i++) {
			hw_->SetToaplanTimerA(1);
			Ay_Cpu* c = hw_->Cpu();
			if (c && c->r.iff1 && c->r.im == 1)
				Ay_CpuIm1Interrupt(c);
			RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 250);
			if (hw_->PeekMem(hw_->ToaplanMail()) == 0xff)
				break;
		}
		if (hw_->ToaplanYmPort() == 0x80
			&& (songCmd_ == 0x28u || songCmd_ == 0x1eu)) {
			/* Credit は約 2 秒、Game Over は約 4 秒。ワンショットのままだと残りの窓が無音。 */
			nextCmdAt_ = (uint64_t)hw_->Cpu()->time64()
				+ (uint64_t)cpuHz_ * (songCmd_ == 0x28u ? 2ull : 4ull);
		} else if (hw_->ToaplanYmPort() == 0x87
			&& (songCmd_ == 0x25u || songCmd_ == 0x1eu || songCmd_ == 0x22u)) {
			/* Vimana: Credit / Game Over は約 2 秒、Continue は約 8 秒。 */
			const unsigned sec = (songCmd_ == 0x22u) ? 8u : 2u;
			nextCmdAt_ = (uint64_t)hw_->Cpu()->time64()
				+ (uint64_t)cpuHz_ * (uint64_t)sec;
		} else if (hw_->ToaplanYmPort() == 0x82
			&& (songCmd_ == 0x15u || songCmd_ == 0x04u || songCmd_ == 0x14u)) {
			/* Teki Paki: COIN 約 2 秒、Epiloque 約 4 秒、Le-VEL 約 6 秒。 */
			unsigned sec = 2u;
			if (songCmd_ == 0x04u) sec = 4u;
			else if (songCmd_ == 0x14u) sec = 6u;
			nextCmdAt_ = (uint64_t)hw_->Cpu()->time64()
				+ (uint64_t)cpuHz_ * (uint64_t)sec;
		} else {
			nextCmdAt_ = (uint64_t)~0ull; /* ワンショット — 再注入は枠をクリア */
		}
		return 1;
	}
	/* ピンしたカタログタイトル: Z80 が音声開始する時間を与える。早い無音フォールバックは試行表[0] を再注入し「常に曲 1」にした。M72/Sys16B/VSystem カタログは SE をピンしがち — 短プローブ窓で試行表が復帰できるよう早めに見る。 */
	if (pinned_) {
		if (sAcScrRep) {
			nextCmdAt_ = (uint64_t)hw_->Cpu()->time64()
				+ (uint64_t)cpuHz_ * (uint64_t)sAcScrRep;
		} else if (hw_->board_ == CEMU_AC_BOARD_TAITO_YM2610
			&& hw_->PeekMem(0) == 0xf3 && hw_->PeekMem(4) == 0x26
			&& hw_->PeekMem(5) == 0x01 && hw_->PeekMem(0x66) == 0xed
			&& hw_->PeekMem(0x67) == 0x45
			&& (songCmdWord_ == 0x001au || songCmdWord_ == 0x000bu
				|| songCmdWord_ == 0x000cu || songCmdWord_ == 0x0099u
				|| songCmdWord_ == 0x009au || songCmdWord_ == 0x009bu)) {
			/* mgcldtex: ラウンドクリアと Game Over は 2 秒。クリア系は 4 秒。 */
			const unsigned sec = (songCmdWord_ == 0x000bu || songCmdWord_ == 0x000cu) ? 2u : 4u;
			nextCmdAt_ = (uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ * (uint64_t)sec;
		} else {
		const int fast = (hw_->board_ == CEMU_AC_BOARD_IREM_M72
			|| hw_->board_ == CEMU_AC_BOARD_SYS16B
			|| hw_->board_ == CEMU_AC_BOARD_VSYSTEM
			|| hw_->board_ == CEMU_AC_BOARD_GNG
			|| hw_->board_ == CEMU_AC_BOARD_TAITO_OPM
			|| (hw_->board_ == CEMU_AC_BOARD_KONAMI_PCM
				&& (hw_->PcmKind() == 3 || hw_->PcmKind() == 4)));
		nextCmdAt_ = (uint64_t)hw_->Cpu()->time64()
			+ (uint64_t)cpuHz_ * (fast ? 1ull : 3ull)
			/ ((hw_->board_ == CEMU_AC_BOARD_IREM_M72
				|| hw_->board_ == CEMU_AC_BOARD_SYS16B
				|| hw_->board_ == CEMU_AC_BOARD_VSYSTEM) ? 2ull : 1ull);
		}
	} else
		nextCmdAt_ = (uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 60;
	if (hw_->MrDoSn())
		nextCmdAt_ = (uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 4;
	if (hw_->KontestSn())
		nextCmdAt_ = (uint64_t)~0ull;
	if (hw_->PacmanWsg())
		nextCmdAt_ = (uint64_t)~0ull;
	/* WSG: digdug/galaga はブート後にラッチ更新が数回要る */
	if (hw_->board_ == CEMU_AC_BOARD_NAMCO_WSG && !hw_->PacmanWsg() && !hw_->PengoWsg())
		nextCmdAt_ = (uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 4;
	/* CPS2: コマンド書込が CFFF 待ちを解放。最初のホスト Render コールバック前に EI/IRQ が始まるよう短く回す。 */
	if (hw_->board_ == CEMU_AC_BOARD_CPS_QS)
		RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 10);
	return 1;
}

void CDriverAc::Close()
{
	hw_ = NULL;
	booted_ = 0;
	triggered_ = 0;
	if (scratch_) {
		CEmuAlignedFree(scratch_);
		scratch_ = NULL;
		scratchFrames_ = 0;
	}
}

static void CEmuAcProbeRun(void* user, int cycles)
{
	((CDriverAc*)user)->ProbeRunCycles(cycles);
}

/* プローブ結果はアーカイブ単位で覚える。クロスフェードの先読みは同じ zip の別トラックを
   何度も開くので、そのたびに追加のブートとプローブを走らせると Open が 1 秒近く伸びる。
   キャッシュに当たれば共有 RAM を汚さないので再ブートも要らない。 */
namespace {

struct CEmuAcC7xProbeCache {
	char archive[CEMU_ARCHIVE_NAME];
	int count;
	unsigned code[CDriverAc::kC7xCodeMax];
	uint8_t cls[CDriverAc::kC7xCodeMax];
};

CEmuAcC7xProbeCache g_c7xCache[4];
int g_c7xCacheNext = 0;

/* Open はクロスフェードの先読みスレッドからも来る */
std::mutex& C7xCacheMutex()
{
	static std::mutex m;
	return m;
}

int C7xCacheGet(const char* archive, const unsigned* codes, int n, uint8_t* out)
{
	if (!archive || !archive[0] || n <= 0)
		return 0;
	std::lock_guard<std::mutex> lk(C7xCacheMutex());
	for (int i = 0; i < (int)(sizeof(g_c7xCache) / sizeof(g_c7xCache[0])); i++) {
		const CEmuAcC7xProbeCache& e = g_c7xCache[i];
		if (e.count != n || _stricmp(e.archive, archive) != 0)
			continue;
		if (memcmp(e.code, codes, sizeof(unsigned) * (size_t)n) != 0)
			continue;
		memcpy(out, e.cls, (size_t)n);
		return 1;
	}
	return 0;
}

void C7xCachePut(const char* archive, const unsigned* codes, int n, const uint8_t* cls)
{
	if (!archive || !archive[0] || n <= 0 || n > CDriverAc::kC7xCodeMax)
		return;
	std::lock_guard<std::mutex> lk(C7xCacheMutex());
	CEmuAcC7xProbeCache& e = g_c7xCache[g_c7xCacheNext];
	g_c7xCacheNext = (g_c7xCacheNext + 1)
		% (int)(sizeof(g_c7xCache) / sizeof(g_c7xCache[0]));
	strncpy_s(e.archive, archive, _TRUNCATE);
	e.count = n;
	memcpy(e.code, codes, sizeof(unsigned) * (size_t)n);
	memcpy(e.cls, cls, (size_t)n);
}

} /* namespace */

/* Namco C7x: 起動したドライバに、カタログの各コードが主シーケンサ（＝曲）を
   取るかどうかを答えさせる。カタログ code にも hoot XML にもこの区別は無く、
   ラベル文字列に頼らずに済む唯一の出所が音源ドライバ自身。
   プローブは枠 0 へ要求を投げるので共有 RAM が汚れる。実際に走らせた場合だけ
   最後に MCU をリセットしてブートし直す（キャッシュに当たった場合は何も汚していない）。 */
void CDriverAc::C7xProbeCatalog(const CEmuGameEntry* ge)
{
	c7xCodeN_ = 0;
	if (!hw_ || !ge || ge->titleCount <= 0 || !ge->title)
		return;
	if (hw_->board_ != CEMU_AC_BOARD_NAMCO_C352 || !hw_->M37702Active()
		|| !hw_->M37702McuKind())
		return;
	for (int i = 0; i < ge->titleCount && c7xCodeN_ < kC7xCodeMax; i++) {
		const unsigned c = ge->title[i].code;
		int dup = 0;
		for (int k = 0; k < c7xCodeN_ && !dup; k++)
			dup = (c7xCode_[k] == c);
		if (!dup)
			c7xCode_[c7xCodeN_++] = c;
	}
	if (c7xCodeN_ <= 0)
		return;
	/* 同じアーカイブを開き直しただけなら、追加のブートもプローブも要らない */
	if (C7xCacheGet(ge->archive, c7xCode_, c7xCodeN_, c7xPrimary_))
		return;
	/* 実測: 5ms では曲でも副シーケンス枠を取り切らず、20ms で ridgerac / tekken の
	   全コードが安定した。25ms は余裕分。 */
	const int win = cpuHz_ / 40;
	const int n = hw_->C7xProbePrimaryCodes(c7xCode_, c7xCodeN_, c7xPrimary_,
		win, CEmuAcProbeRun, this);
	int song = 0, overlay = 0;
	for (int i = 0; i < n; i++) {
		if (c7xPrimary_[i] == CHardAc::CEMU_C7X_SONG) song++;
		else if (c7xPrimary_[i] == CHardAc::CEMU_C7X_OVERLAY) overlay++;
	}
	/* 曲と重ねものの両方が出て初めて読めたと見なす。Super System 22（alpinerd 等）は
	   本物のシーケンサをメイン CPU が上げる構成なので C74 マスク ROM では答えが出ない。
	   その場合は全コードを UNKNOWN にして従来のカタログ判定へ渡す（全曲を重ねてしまわない）。
	   読めなかったことも覚える — さもないと開くたびに無駄なプローブを繰り返す。 */
	if (n != c7xCodeN_ || song <= 0 || overlay <= 0)
		memset(c7xPrimary_, CHardAc::CEMU_C7X_UNKNOWN, (size_t)c7xCodeN_);
	C7xCachePut(ge->archive, c7xCode_, c7xCodeN_, c7xPrimary_);
	hw_->C7xResetSoundMcu();
	M37702RunCycles(cpuHz_);
	M37702RunCycles(cpuHz_ / 2);
}

int CDriverAc::CodeIsOverlay(unsigned titleCode) const
{
	for (int i = 0; i < c7xCodeN_; i++) {
		if (c7xCode_[i] != titleCode)
			continue;
		if (c7xPrimary_[i] == CHardAc::CEMU_C7X_SONG) return 0;
		if (c7xPrimary_[i] == CHardAc::CEMU_C7X_OVERLAY) return 1;
		return -1; /* ドライバが反応しなかった — 分からない */
	}
	return -1;
}

int CDriverAc::OverlayTitle(unsigned titleCode)
{
	if (!hw_) return 0;
	/* mix: BGM コマンドを残したまま載せる。C7x は BIOS が複数枠を poll するので
	   空きスロットへ書く。C352 は 0x00 が有効コマンドなので 0 を 0x20 に落とさない。 */
	if (overlayMix) {
		const uint16_t w = (uint16_t)(titleCode & 0xffff);
		if (hw_->board_ == CEMU_AC_BOARD_NAMCO_C352
			&& (hw_->H8Active() || hw_->M37702Active() || hw_->M37702Soft())) {
			hw_->SetSoundCommandWordMix(w);
			return 1;
		}
		const uint8_t save = songCmd_;
		const uint16_t saveW = songCmdWord_;
		const unsigned saveD = songCmdDword_;
		songCmd_ = (uint8_t)(titleCode & 0xff);
		songCmdWord_ = w;
		songCmdDword_ = titleCode;
		cmdIndex_ = 0;
		TryInjectCommand();
		songCmd_ = save;
		songCmdWord_ = saveW;
		songCmdDword_ = saveD;
		if (cmdIndex_ < 1)
			cmdIndex_ = 1;
		triggered_ = 1;
		return 1;
	}
	songCmd_ = (uint8_t)(titleCode & 0xff);
	songCmdWord_ = (uint16_t)(titleCode & 0xffff);
	songCmdDword_ = titleCode;
	if (hw_->MasaoAy()) {
		if (songCmd_ == 0x07u) songCmd_ = 0x11u;
		else if (songCmd_ == 0x09u) songCmd_ = 0x12u;
		else if (songCmd_ == 0x02u) songCmd_ = 0x13u;
		else if (songCmd_ == 0x0au) songCmd_ = 0x14u;
		if (uint8_t* m = hw_->Mem())
			memset(m + 0x2080, 1, 0x20);
		CEmuAcArmMasaoSeq(hw_);
		hw_->SetSoundCommand(songCmd_);
		cmdIndex_ = 1;
		triggered_ = 1;
		heard_ = 0;
		return 1;
	}
	if (hw_->MrDoSn()) {
		if (songCmd_ < 0x0fu)
			songCmd_ = (songCmd_ & 1u) ? 0x21u : 0x1du;
		songCmdWord_ = songCmd_;
		hw_->SetSoundCommand(songCmd_);
		cmdIndex_ = 1;
		triggered_ = 1;
		heard_ = 0;
		nextCmdAt_ = hw_->Cpu()
			? ((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 4)
			: 0;
		return 1;
	}
	if (hw_->KontestSn()) {
		hw_->SetSoundCommand(songCmd_ ? songCmd_ : (uint8_t)0x01);
		cmdIndex_ = 1;
		triggered_ = 1;
		heard_ = 0;
		nextCmdAt_ = (uint64_t)~0ull;
		return 1;
	}
	if (hw_->PacmanWsg()) {
		if (songCmd_ < 0x10u)
			songCmd_ = (songCmd_ & 1u) ? (uint8_t)0x01u : (uint8_t)0x10u;
		songCmdWord_ = songCmd_;
		hw_->SetSoundCommand(songCmd_);
		cmdIndex_ = 1;
		triggered_ = 1;
		heard_ = 0;
		nextCmdAt_ = (uint64_t)~0ull;
		return 1;
	}
	if (hw_->HustlerAy()) {
		/* カタログ 0x80/0x81 はスロット解除。0x06/0x07 が 0267 経路。 */
		songCmd_ = (songCmd_ & 1u) ? 0x07u : 0x06u;
		songCmdWord_ = songCmd_;
		CEmuAcArmHustlerSeq(hw_);
		hw_->SetSoundCommand(songCmd_);
		if (uint8_t* m = hw_->Mem())
			m[0x4041] = 0;
		RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 15);
		if (uint8_t* m = hw_->Mem())
			m[0x4041] = 1;
		cmdIndex_ = 1;
		triggered_ = 1;
		heard_ = 0;
		return 1;
	}
	if (hw_->MegazoneAy()) {
		songCmd_ = (songCmd_ & 1u) ? 0x02u : 0x01u;
		hw_->SetSoundCommand(songCmd_);
		cmdIndex_ = 1;
		triggered_ = 1;
		heard_ = 0;
		return 1;
	}
	if (hw_->TerracreYm2203()) {
		hw_->SetSoundCommand(songCmd_);
		cmdIndex_ = 1;
		triggered_ = 1;
		heard_ = 0;
		return 1;
	}
	if (hw_->HypersptSn()) {
		if (songCmd_ > 0 && songCmd_ < 0x40u)
			songCmd_ = (songCmd_ & 1u) ? (uint8_t)0x44u : (uint8_t)0x45u;
		CEmuAcArmHypersptSeq(hw_);
		hw_->SetSoundCommand(songCmd_);
		cmdIndex_ = 1;
		triggered_ = 1;
		heard_ = 0;
		return 1;
	}
	if (hw_->TrackfldGame()) {
		int tfAlt = 0;
		if (songCmd_ > 0 && (songCmd_ < 0x40u || songCmd_ == 0x41u)) {
			tfAlt = (songCmd_ == 0x41u) || (songCmd_ & 1u);
			songCmd_ = 0x40u;
		}
		CEmuAcArmTrackfldSeq(hw_, tfAlt);
		hw_->SetSoundCommand(songCmd_);
		cmdIndex_ = 1;
		triggered_ = 1;
		heard_ = 0;
		return 1;
	}
	if (hw_->GigandesSyt()) {
		if (songCmd_ == 0x01u || songCmd_ == 0x02u)
			songCmd_ = 0x04u;
		else if (songCmd_ == 0x04u || songCmd_ == 0x05u || songCmd_ == 0x03u)
			songCmd_ = 0x0bu;
		hw_->SetSoundCommand(songCmd_);
		if (songCmd_ <= 0x0au)
			hw_->TaitoF200Bank(1);
		else if (songCmd_ <= 0x18u)
			hw_->TaitoF200Bank(2);
		else
			hw_->TaitoF200Bank(3);
		cmdIndex_ = 1;
		triggered_ = 1;
		heard_ = 0;
		return 1;
	}
	if (hw_->board_ == CEMU_AC_BOARD_TAITO_YM2610
		&& hw_->PeekMem(0) == 0xf3u && hw_->PeekMem(3) == 0xc3u
		&& hw_->PeekMem(4) == 0x26u && hw_->PeekMem(5) == 0x01u) {
		/* Magical Date EX: hoot 16bit 0x1A7 は SYT 1バイト外。同じ titlelist の 8bit BGM。 */
		if (titleCode == 0x1a7u || songCmd_ == 0xa7u)
			songCmd_ = 0x02u;
		else if (titleCode == 0x1a1u || songCmd_ == 0xa1u)
			songCmd_ = 0x09u;
		else if (titleCode == 0x1a4u || songCmd_ == 0xa4u)
			songCmd_ = 0x06u;
		else if (titleCode == 0x1adu || songCmd_ == 0xadu)
			songCmd_ = 0x0fu;
		songCmdWord_ = songCmd_;
		hw_->SetSoundCommand(songCmd_);
		cmdIndex_ = 1;
		triggered_ = 1;
		heard_ = 0;
		return 1;
	}
	/* mahoudai Type 1: 曲スロット表 C740+cmd。type 0 は加算するだけで旧スロットを消さない。
	   走査は C741 から低い番号優先なので、最初に鳴らした曲が張り付く。type 1 が CALL 0103 で表とチャネルを掃く。 */
	if (hw_->board_ == CEMU_AC_BOARD_RAIZING && hw_->RaizingType() == 1) {
		if (uint8_t* m = hw_->Mem())
			memset(m + 0xc740, 0, 0x53);
		hw_->RaizingPostCommand(0x00, 0x01);
		if (hw_->Cpu()) {
			for (int i = 0; i < 40 && !hw_->RaizingMailboxIdle(); i++)
				RunUntil((uint64_t)hw_->Cpu()->time64() + (uint64_t)cpuHz_ / 400);
		}
	}
	cmdIndex_ = 0;
	triggered_ = 0;
	heard_ = 0;
	TryInjectCommand();
	return 1;
}

unsigned CDriverAc::OpmWrites() const
{
	return hw_ ? hw_->opmWrites_ : 0;
}

void CDriverAc::TickOpm(uint64_t cpuCycles)
{
	if (!hw_ || !hw_->SoundChip() || cpuCycles == 0) return;
	if (cpuHz_ < 1 || opmHz_ < 1) return;
	opmResidual_ += cpuCycles * (uint64_t)opmHz_;
	const uint64_t opmTicks = opmResidual_ / (uint64_t)cpuHz_;
	opmResidual_ %= (uint64_t)cpuHz_;
	if (opmTicks) {
		/* Hang-On / Space Harrier: フルマスタクロックは Timer-B が約 2 倍。半分は少し遅い。3/4 でキャビネ相当テンポにし、再倍増しない。ピッチは Render（サンプル駆動）。 */
		uint64_t timerTicks = opmTicks;
		if (hw_->board_ == CEMU_AC_BOARD_HANGON) {
			timerTicks = (opmTicks * 3u) / 4u;
		} else if (hw_->board_ == CEMU_AC_BOARD_TECMO16 && hw_->CaveZ80Io()
			&& (hw_->TecmoOpl() == 5 || hw_->TecmoOpl() >= 9)) {
			/* Cave Z80 は 8 MHz、YM は 4 MHz なので 4 サイクル命令が YM 2 クロック。AdvanceClocks の整数 usec は clocks*1e6/Hz = 0 になり Timer A が期限せず YM キーオンを食う ISR が走らない。最低 1µs（4 クロック）にまとめる。 */
			rzOpmAcc_ += opmTicks;
			const uint64_t quantum = 4ull;
			if (rzOpmAcc_ < quantum)
				timerTicks = 0;
			else {
				timerTicks = rzOpmAcc_;
				rzOpmAcc_ = 0;
			}
		} else if (hw_->board_ == CEMU_AC_BOARD_RAIZING
			&& hw_->RaizingType() == 1) {
			/* mahou は 4-12 サイクル Z80 命令で YM Timer A を poll。AdvanceClocks の整数 usec は clocks*1e6/Hz でそのスライスは 0（テンポ半減）。余りをチップに置かない（全 YM2151 基板で競合）。27 クロック = 27/8 MHz で正確 8µs。poll スライスはここで溜まり消えない。データシート全速（TA $97:00 ≈ 125.6 Hz）はこの TickOpm+fmgen 経路の MAME A/B より明らかに速い — Hang-On の約 2× Timer-B と同じ級。3/4 は少し遅く 7/8 は少し速い。5/6 がその間（6×27 の束で 5/6 が整数）。 */
			rzOpmAcc_ += opmTicks;
			const uint64_t quantum = 27ull;
			const uint64_t group = quantum * 6ull; /* 162 クロック = 48 µs */
			if (rzOpmAcc_ < group)
				timerTicks = 0;
			else {
				const uint64_t g = rzOpmAcc_ / group;
				timerTicks = g * (quantum * 5ull); /* 135 クロック = 40 µs */
				rzOpmAcc_ %= group;
			}
		} else if (hw_->board_ == CEMU_AC_BOARD_TECHNOS_DDRAGON2
			&& (hw_->SnkMapKind() == 2 || hw_->SnkMapKind() == 3)) {
			/* dbz/ultraman: メインループが YM Timer A (status bit0) を poll。
			   4 MHz/4 MHz でも 4 サイクル命令の AdvanceClocks 整数 µs が端数を落とし、
			   02F9/0143 の JR NC が永遠にキャリーしない。64 クロック = 16µs にまとめる。 */
			rzOpmAcc_ += opmTicks;
			const uint64_t quantum = 64ull;
			if (rzOpmAcc_ < quantum)
				timerTicks = 0;
			else {
				timerTicks = rzOpmAcc_;
				rzOpmAcc_ = 0;
			}
		} else if (hw_->board_ == CEMU_AC_BOARD_KONAMI_K7232
			&& hw_->KonamiK7232Map() == 6) {
			/* wecleman/flkatck: EI 後に YM Timer B (status bit1) を poll。3.58/3.58 でも
			   短い JR Z が Count の整数 µs を落とし bit1 が立たない。64clk にまとめる。 */
			rzOpmAcc_ += opmTicks;
			const uint64_t quantum = 64ull;
			if (rzOpmAcc_ < quantum)
				timerTicks = 0;
			else {
				timerTicks = rzOpmAcc_;
				rzOpmAcc_ = 0;
			}
		} else if (hw_->board_ == CEMU_AC_BOARD_TECMO16 && hw_->TecmoOpl() == 12) {
			/* powerins: Z80 6 MHz / YM2203 1.5 MHz。4 サイクル IN の AdvanceClocks 整数 µs が 0。 */
			rzOpmAcc_ += opmTicks;
			const uint64_t quantum = 16ull;
			if (rzOpmAcc_ < quantum)
				timerTicks = 0;
			else {
				timerTicks = rzOpmAcc_;
				rzOpmAcc_ = 0;
			}
		} else if (hw_->HcastleSpyMap()) {
			/* spy NMI は YM3812 status bit6（Timer A）。3.58/3.58 の短い命令が整数 µs を落とす。 */
			rzOpmAcc_ += opmTicks;
			const uint64_t quantum = 64ull;
			if (rzOpmAcc_ < quantum)
				timerTicks = 0;
			else {
				timerTicks = rzOpmAcc_;
				rzOpmAcc_ = 0;
			}
		}
		if (timerTicks)
			hw_->SoundChip()->AdvanceClocks(timerTicks);
		if (hw_->Chip2())
			hw_->Chip2()->AdvanceClocks(opmTicks);
		if (hw_->Chip3())
			hw_->Chip3()->AdvanceClocks(opmTicks);
	}
	/* K054539 基板は音源 NMI を PCM チップ自身のタイマから取るので、MixAdd がサンプル描画でも 18.432 MHz クロックが要る */
	if (hw_->board_ == CEMU_AC_BOARD_KONAMI_PCM && hw_->PcmKind() == 4) {
		k054539Residual_ += cpuCycles * 18432000ull;
		const uint64_t kt = k054539Residual_ / (uint64_t)cpuHz_;
		k054539Residual_ %= (uint64_t)cpuHz_;
		if (kt) {
			if (hw_->PcmChip()) hw_->PcmChip()->AdvanceClocks(kt);
			if (hw_->KonamiPcm2()) hw_->KonamiPcm2()->AdvanceClocks(kt);
		}
	}
}

void CDriverAc::TryInjectCommand()
{
	if (loadOnly) return;
	if (!hw_) return;
	if (hw_->AcGinganin()) {
		if (cmdIndex_ >= 1) return;
		hw_->SetSoundCommand(songCmd_);
		/* 出だしの無音だけ飛ばす。音が出た時点で止める（短い効果音を食い潰さない）。最大 4 秒。 */
		for (int spin = 0; spin < 8; spin++) {
			NamcoM6809RunCycles((int)(cpuHz_ / 2));
			CChip* fm = hw_->SoundChip();
			if (!fm) break;
			int16_t tmp[128];
			fm->Render(tmp, 64);
			int pk = 0;
			for (int j = 0; j < 128; j++) {
				int a = tmp[j] < 0 ? -tmp[j] : tmp[j];
				if (a > pk) pk = a;
			}
			if (pk > 180) break;
		}
		cmdIndex_ = 1;
		triggered_ = 1;
		return;
	}
	if ((hw_->board_ == CEMU_AC_BOARD_TAITO_OPM
		&& (hw_->TaitoOpmMap() == 2 || hw_->TaitoOpmMap() == 3
			|| hw_->TaitoOpmMap() == 4 || hw_->TaitoOpmMap() == 5
			|| hw_->TaitoOpmMap() == 6 || hw_->TaitoOpmMap() == 7
			|| hw_->TaitoOpmMap() == 8 || hw_->TaitoOpmMap() == 9
			|| hw_->TaitoOpmMap() == 10 || hw_->TaitoOpmMap() == 11
			|| hw_->TaitoOpmMap() == 12 || hw_->TaitoOpmMap() == 13
			|| hw_->TaitoOpmMap() == 14 || hw_->TaitoOpmMap() == 15
			|| hw_->TaitoOpmMap() == 16 || hw_->TaitoOpmMap() == 17
			|| hw_->TaitoOpmMap() == 18))
		|| hw_->HalleysAy() || hw_->PbactionAy() || hw_->ChaknpopAy()
		|| hw_->Cap1942Ay() || hw_->GngSidearmsMap() || hw_->GngTigeroadMap() || hw_->GngMomokoMap() || hw_->GngJumpingMap() || hw_->SwimmerAy()
		|| hw_->FcombatAy()
		|| hw_->BankpSn()
		|| hw_->HigemaruAy()
		|| hw_->MasaoAy()
		|| hw_->MrDoSn()
		|| hw_->KontestSn()
		|| hw_->MegazoneAy()
		|| hw_->WorldcupAy() || hw_->SlapfghtAy()
		|| hw_->RobokidMacross2Map() || hw_->RobokidTharrierMap()
		|| hw_->RobokidAirbustrMap() || hw_->RobokidDjboyMap() || hw_->RobokidBlazeonMap()
		|| hw_->RobokidHvyunitMap() || hw_->RobokidCrospangMap() || hw_->RobokidEmpcityMap()
		|| hw_->RobokidNmg5Map() || hw_->RobokidPclubysMap() || hw_->RobokidAngelkdsMap()
		|| hw_->RobokidDeniamMap()
		|| hw_->RobokidLastduelMap() || hw_->RobokidMadgearMap()
		|| hw_->RobokidMitchellMap()
		|| hw_->TubepAy() || hw_->RetofinvSn() || hw_->IkkiSn()
		|| hw_->CircuscSn() || hw_->StarforceSn() 		|| hw_->FroggerAy()
		|| hw_->board_ == CEMU_AC_BOARD_KONAMI_SCRAMBLE
		|| (hw_->board_ == CEMU_AC_BOARD_SNK_OPL && hw_->SnkMapKind() >= 2)
		|| (hw_->board_ == CEMU_AC_BOARD_TECHNOS_DDRAGON2 && hw_->SnkMapKind() >= 1)
		|| (hw_->board_ == CEMU_AC_BOARD_TERRACRE && hw_->TerracreMap() >= 3 && hw_->TerracreMap() <= 5)) {
		/* ワンショットメールボックス／ラッチ。再注入は 0x01.. を歩き曲を殺す */
		if (cmdIndex_ >= 1) return;
		hw_->SetSoundCommand(hw_->BankpSn() ? songCmd_ : (songCmd_ ? songCmd_ : (uint8_t)0x06));
		cmdIndex_++;
		triggered_ = 1;
		return;
	}
	if (hw_->board_ == CEMU_AC_BOARD_KONAMI_GX) {
		uint16_t cmd = songCmdWord_ ? songCmdWord_ : (uint16_t)songCmd_;
		if (cmdIndex_ == 0 && cmd) {
			hw_->SetSoundCommandWord(cmd);
			cmdIndex_++;
			triggered_ = 1;
			return;
		}
		if (cmdIndex_ == 0) {
			hw_->SetSoundCommandWord(0x0101);
			cmdIndex_++;
			triggered_ = 1;
		}
		return;
	}
	if (hw_->board_ == CEMU_AC_BOARD_KONAMI_RF5C400) {
		if (cmdIndex_ >= 1) return;
		unsigned code = songCmdDword_;
		if (!code && songCmdWord_)
			code = ((unsigned)songCmdWord_ << 16);
		if (!code) code = 0x01010000u;
		hw_->HornetInjectSong(code);
		cmdIndex_++;
		triggered_ = 1;
		return;
	}
	if (hw_->board_ == CEMU_AC_BOARD_IREM_M92) {
		/* 初期セット＋ノートリスト（uccops）: カタログコードは生ラッチ値。チャネル BGM Rev 3.40 のみ: BGM は 0x20+index */
		if (!songCmd_ || cmdIndex_ >= 6) return;
		uint8_t cmd = songCmd_;
		/* カタログコードはメイン CPU が書くラッチ値。ここで 0x20 を足す（Rev 3.40 チャネル BGM ヒューリスティック）と mysticri 0x01 が無音 0x21 になり uccopsj も同じ外れへ畳まれた。 */
		/* Rev3.40 モードバイトはクリアのまま dequeue を飛ばさない。マスク: バイトリング [09EA]/[09EF]。ワードリング [0C31]（nbbatman）または [0C32]（wpksoc）。 */
		hw_->M92Write8(0xa004fu, 0x00);
		hw_->M92Write8(0xa09eau, 0xff);
		hw_->M92Write8(0xa09efu, 0xff);
		if (hw_->M92WordQueue()) {
			/* ワードリングは AX を格納。INTP1 はアイドルループから AH が古く、(AH&AL)!=0 かつ AL<0xF0 で BGM を拒否。0AF0 リングへ AH=0 を直接植える — enqueue ルーチンと同じ書込。 */
			hw_->M92Write8(0xa0c31u, 0xff);
			hw_->M92Write8(0xa0c32u, 0xff);
			const uint8_t* ram = hw_->M92Ram();
			if (ram) {
				uint8_t* wram = const_cast<uint8_t*>(ram);
				const uint8_t wp = wram[0xb10];
				const unsigned off = 0xaf0u + (((unsigned)wp & 0x0fu) << 1);
				wram[off] = cmd;
				wram[off + 1u] = 0x00; /* AH = 0 — 古典 BGM 経路 */
				wram[0xb10] = (uint8_t)((wp + 1u) & 0x0fu);
			}
		} else {
			hw_->SetSoundCommand(cmd);
		}
		cmdIndex_++;
		triggered_ = 1;
		return;
	}
	if (hw_->board_ == CEMU_AC_BOARD_DECO
		|| hw_->board_ == CEMU_AC_BOARD_ATARI_SYS1) {
		/* ファームは同じ BGM id の繰り返しを「置換」: ORA #$80 のあと $2310 枠を消す — 再注入が FM チャネルを殺す。一度だけ。 */
		if (!songCmd_ || cmdIndex_ >= 1) return;
		hw_->SetSoundCommand(songCmd_);
		cmdIndex_++;
		triggered_ = 1;
		return;
	}
	if (hw_->board_ == CEMU_AC_BOARD_NAMCO_SYS1
		|| hw_->board_ == CEMU_AC_BOARD_NAMCO_SYS2) {
		if (!songCmd_ && !songCmdWord_ && !pinned_) return;
		if (cmdIndex_ >= 1) return;
		if (songCmdWord_ > 0xffu)
			hw_->SetSoundCommandWord(songCmdWord_);
		else
			hw_->SetSoundCommand(songCmd_ ? songCmd_ : (uint8_t)songCmdWord_);
		cmdIndex_++;
		triggered_ = 1;
		return;
	}
	if (hw_->T5182()) {
		if (cmdIndex_ >= 1) return;
		uint8_t cmd = songCmd_ ? songCmd_ : (uint8_t)0x01;
		hw_->SetSoundCommand(cmd);
		cmdIndex_++;
		triggered_ = 1;
		return;
	}
	if (hw_->Heberpop()) {
		if (cmdIndex_ >= 1) return;
		uint8_t cmd = songCmd_ ? songCmd_ : (uint8_t)0x03;
		hw_->SetSoundCommand(cmd);
		cmdIndex_++;
		triggered_ = 1;
		return;
	}
	if (hw_->Bionicc()) {
		if (cmdIndex_ >= 1) return;
		uint8_t cmd = songCmd_ ? songCmd_ : (uint8_t)0x02;
		if (!cmd || cmd == 0xffu)
			cmd = 0x02;
		hw_->SetSoundCommand(cmd);
		cmdIndex_++;
		triggered_ = 1;
		return;
	}
	if (hw_->board_ == CEMU_AC_BOARD_SEIBU_OPL) {
		/* ワンショット: 走査途中の再ラッチは (200D) をリセットし BGM 開始を中断 */
		if (cmdIndex_ >= 1) return;
		uint8_t cmd = songCmd_ ? songCmd_ : (hw_->SeibuCabal() ? (uint8_t)0x03 : (uint8_t)0x80);
		if (uint8_t* m = hw_->Mem()) {
			m[0x201c] = 0xff; /* メインループをキック */
			if (hw_->SeibuRaiden2())
				m[0x200f] = 0xff;
			if (hw_->SeibuCabal())
				m[0x2403] = 0xff;
		}
		hw_->SetSoundCommand(cmd);
		cmdIndex_++;
		triggered_ = 1;
		return;
	}
	if (hw_->board_ == CEMU_AC_BOARD_SEGA_SCSP) {
		/* 数回再注入 — 最初の MIDI パケットは ISR 準備前に着地し得る。MultiPCM バンク／プログラムは持続 FIFO ドレインが要る。SCSP MIDI FIFO はファームが武装してからしかドレインされない。 */
		if (cmdIndex_ >= (sAcSkiRepost == 2 ? 80 : (sAcSkiRepost ? 24 : 4))) return;
		/* …ただしバイトが未読の間だけ。各注入は Stop + 曲選択をキューするので、68000 が選択を取ったあとの繰り返しは曲を再開: daytona は落ち着くまでオープニングを 2–3 回再トリガ。SCSP 残りは再試行が要る: シーケンサ武装前に MIDI をドレイン（dynabb/segawski 偶数 id はドレインのみ停止で SILENT）。 */
		if (cmdIndex_ > 0 && cmdIndex_ < 4
			&& hw_->SegaM1Audio() && !hw_->SegaMidiFifoPending()) {
			cmdIndex_ = 4;
			return;
		}
		const uint16_t w = songCmdWord_ ? songCmdWord_ : (uint16_t)songCmd_;
		if (!w) return;
		hw_->SetSoundCommandWord(w);
		cmdIndex_++;
		triggered_ = 1;
		return;
	}
	if (hw_->board_ == CEMU_AC_BOARD_IREM_M62) {
		/* 曲は Open で投稿済み（cmd + 0x80 ハンドシェイク）。再エッジしない: IRQ1 アサートのまま MSM VCK NMI が入れ子すると 128 バイト IRAM スタックが吹きシーケンサ死。 */
		if (cmdIndex_ >= 1) return;
		uint8_t cmd = songCmd_ ? songCmd_ : (uint8_t)0x20;
		if (cmd & 0x80) cmd = (uint8_t)(cmd & 0x7fu);
		if (!cmd) cmd = 0x20;
		hw_->SetSoundCommand(cmd);
		cmdIndex_++;
		triggered_ = 1;
		return;
	}
	if (hw_->board_ == CEMU_AC_BOARD_NAMCO_SYS86) {
		/* ワンショットメールボックス: B0!=0 の間 $1182=$A6 を繰り返すと IRQ 音楽更新がホストハンドシェイクへ逸れ KeyOn を殺す */
		if (cmdIndex_ >= 1) return;
		uint8_t cmd = songCmd_ ? songCmd_ : (uint8_t)0x01;
		if (!cmd) return;
		hw_->SetSoundCommand(cmd);
		cmdIndex_++;
		triggered_ = 1;
		return;
	}
	if (hw_->board_ == CEMU_AC_BOARD_NAMCO_WSG) {
		if (uint8_t* rx = hw_->Mem()) {
			if (rx[0] == 0xc3u && rx[1] == 0x00u && rx[2] == 0x38u && rx[3] == 0x31u
				&& ((rx[0x2400] == 0x00u && rx[0x2401] == 0xe5u)
					|| (rx[8] == 0xc3u && rx[9] == 0x80u && rx[0x0a] == 0x25u))) {
				/* 0x00 も曲。更新毎に植え直すとシーケンスが頭に戻る。 */
				if (cmdIndex_ >= 1) return;
				hw_->SetSoundCommand(songCmd_);
				cmdIndex_ = 1;
				triggered_ = 1;
				return;
			}
		}
		if (hw_->PengoWsg()) {
			/* ワンショット: 更新毎に (IX+0)=1 を植え直すと 1C4B ポインタロードが再開しメロディが切れる */
			if (cmdIndex_ >= 1) return;
			hw_->SetSoundCommand(songCmd_);
			cmdIndex_ = 1;
			triggered_ = 1;
			return;
		}
		if (hw_->PacmanWsg()) {
			if (cmdIndex_ >= 1) return;
			hw_->SetSoundCommand(songCmd_);
			cmdIndex_ = 1;
			triggered_ = 1;
			nextCmdAt_ = (uint64_t)~0ull;
			return;
		}
		if (hw_->WsgMappy()) {
			/* ワンショットフラグ投稿。60Hz 毎に $40-$7F を再クリアするとシーケンサが再開。cmd 0 は曲 0（$40）であり「未設定」ではない。 */
			if (cmdIndex_ >= 1) return;
			hw_->SetSoundCommand(songCmd_);
			cmdIndex_ = 1;
			triggered_ = 1;
			return;
		}
		/* 更新経路は繰り返し呼ばれ得る — カタログタイトルを過ぎて試行表を歩かず持続 BGM を許す */
		if (!songCmd_) return;
		hw_->SetSoundCommand(songCmd_);
		if (cmdIndex_ < 1) cmdIndex_ = 1;
		triggered_ = 1;
		return;
	}
	if (hw_->board_ == CEMU_AC_BOARD_NAMCO_C352 && (hw_->H8Active() || hw_->M37702Active())) {
		/* ワンショット: カタログ／既定語だけ — 試行表走査なし */
		if (cmdIndex_ >= 1) return;
		const uint16_t w = songCmdWord_ ? songCmdWord_
			: (uint16_t)(songCmd_ ? songCmd_ : 0x20);
		if (!w) return;
		hw_->SetSoundCommandWord(w);
		cmdIndex_++;
		triggered_ = 1;
		return;
	}
	if (hw_->board_ == CEMU_AC_BOARD_M68K_PCM) {
		/* TryInjectCommand は M68K_PCM 用に周期的にこれを呼ぶ */
		if (cmdIndex_ >= 4) return;
		uint8_t cmd = songCmd_;
		if (!hw_->GwOn()) {
			if (!cmd) cmd = 1;
			if (!cmd) return;
		}
		hw_->SetSoundCommand(cmd);
		cmdIndex_++;
		triggered_ = 1;
		return;
	}
	if (!ms1_ && !hw_->Cpu()) return;
	if (!ms1_ && !hw_->Cpu()) return;
	const uint8_t* table = kSys16TryCmds;
	int n = (int)(sizeof(kSys16TryCmds) / sizeof(kSys16TryCmds[0]));
	if (hw_->board_ == CEMU_AC_BOARD_CPS1) {
		table = kCps1TryCmds;
		n = (int)(sizeof(kCps1TryCmds) / sizeof(kCps1TryCmds[0]));
	} else if (hw_->board_ == CEMU_AC_BOARD_GNG) {
		table = kGngTryCmds;
		n = (int)(sizeof(kGngTryCmds) / sizeof(kGngTryCmds[0]));
	} else if (hw_->board_ == CEMU_AC_BOARD_ABURNER) {
		table = kAburnerTryCmds;
		n = (int)(sizeof(kAburnerTryCmds) / sizeof(kAburnerTryCmds[0]));
	} else if (hw_->board_ == CEMU_AC_BOARD_OUTRUN || hw_->board_ == CEMU_AC_BOARD_HANGON) {
		table = kOutRunTryCmds;
		n = (int)(sizeof(kOutRunTryCmds) / sizeof(kOutRunTryCmds[0]));
	} else if (hw_->board_ == CEMU_AC_BOARD_CPS_QS) {
		table = kCpsQsTryCmds;
		n = (int)(sizeof(kCpsQsTryCmds) / sizeof(kCpsQsTryCmds[0]));
	} else if (hw_->board_ == CEMU_AC_BOARD_KONAMI_PCM) {
		table = kKonamiTryCmds;
		n = (int)(sizeof(kKonamiTryCmds) / sizeof(kKonamiTryCmds[0]));
	} else if (hw_->board_ == CEMU_AC_BOARD_NAMCO_C352) {
		table = kNamcoTryCmds;
		n = (int)(sizeof(kNamcoTryCmds) / sizeof(kNamcoTryCmds[0]));
	} else if (hw_->board_ == CEMU_AC_BOARD_SYS18 || hw_->board_ == CEMU_AC_BOARD_SYS32
		|| hw_->board_ == CEMU_AC_BOARD_SYS24) {
		table = kSys18TryCmds;
		n = (int)(sizeof(kSys18TryCmds) / sizeof(kSys18TryCmds[0]));
	} else if (hw_->board_ == CEMU_AC_BOARD_TAITO_YM2610
		|| hw_->board_ == CEMU_AC_BOARD_TAITO_OPM
		|| hw_->board_ == CEMU_AC_BOARD_TAITO_SJ) {
		table = kTaitoTryCmds;
		n = (int)(sizeof(kTaitoTryCmds) / sizeof(kTaitoTryCmds[0]));
	} else if (hw_->board_ == CEMU_AC_BOARD_IREM_M72) {
		table = kIremTryCmds;
		n = (int)(sizeof(kIremTryCmds) / sizeof(kIremTryCmds[0]));
	} else if (hw_->board_ == CEMU_AC_BOARD_IREM_M92) {
		table = kM92TryCmds;
		n = (int)(sizeof(kM92TryCmds) / sizeof(kM92TryCmds[0]));
	} else if (hw_->board_ == CEMU_AC_BOARD_SEGA_SYS1) {
		table = kSys1TryCmds;
		n = (int)(sizeof(kSys1TryCmds) / sizeof(kSys1TryCmds[0]));
	} else if (hw_->board_ == CEMU_AC_BOARD_KONAMI_SCRAMBLE
		|| hw_->board_ == CEMU_AC_BOARD_KONAMI_TIMEPLT) {
		table = kKonamiAyTryCmds;
		n = (int)(sizeof(kKonamiAyTryCmds) / sizeof(kKonamiAyTryCmds[0]));
	} else if (hw_->board_ == CEMU_AC_BOARD_KONAMI_GX400) {
		table = kGx400TryCmds;
		n = (int)(sizeof(kGx400TryCmds) / sizeof(kGx400TryCmds[0]));
	} else if (hw_->board_ == CEMU_AC_BOARD_FLSTORY) {
		table = kFlstoryTryCmds;
		n = (int)(sizeof(kFlstoryTryCmds) / sizeof(kFlstoryTryCmds[0]));
	} else if (hw_->board_ == CEMU_AC_BOARD_TECHNOS_DDRAGON2
		|| hw_->board_ == CEMU_AC_BOARD_TECMO16
		|| hw_->board_ == CEMU_AC_BOARD_RAIZING
		|| hw_->board_ == CEMU_AC_BOARD_KONAMI_K7232
		|| hw_->board_ == CEMU_AC_BOARD_KONAMI_HCASTLE
		|| hw_->board_ == CEMU_AC_BOARD_ALPHA68K2
		|| hw_->board_ == CEMU_AC_BOARD_TERRACRE
		|| hw_->board_ == CEMU_AC_BOARD_ROBOKID
		|| hw_->board_ == CEMU_AC_BOARD_BATTLANTIS) {
		table = kDdragon2TryCmds;
		n = (int)(sizeof(kDdragon2TryCmds) / sizeof(kDdragon2TryCmds[0]));
	}
	uint8_t cmd;
	/* Battle Bakraid のスクリプト表は 0 から引くので、ピンした曲コード 0 は他で未設定コードが試行表へ落ちるのと違いラッチへ届ける（Open 参照）。 */
	const int haveSong = (songCmd_ != 0)
		|| (pinned_ && hw_->board_ == CEMU_AC_BOARD_RAIZING
			&& hw_->RaizingType() == 4);
	if (cmdIndex_ == 0 && haveSong) {
		cmd = songCmd_;
	} else {
		const int ti = (haveSong ? cmdIndex_ - 1 : cmdIndex_);
		if (ti < 0 || ti >= n) return;
		cmd = table[ti];
	}
	/* ZN QSound: カタログコードはラッチ対として消費する 16bit 曲語 */
	if (hw_->board_ == CEMU_AC_BOARD_CPS_QS && hw_->QsZn()) {
		/* ワンショット FF 00 hi lo — CPS2 試行表を歩かない */
		if (cmdIndex_ >= 1) return;
		const uint16_t w = songCmdWord_ ? songCmdWord_ : (uint16_t)cmd;
		if (!w && !songCmd_) return;
		hw_->SetSoundCommandWord(w ? w : (uint16_t)songCmd_);
		cmdIndex_++;
		triggered_ = 1;
		return;
	} else if (hw_->board_ == CEMU_AC_BOARD_NAMCO_C352 && hw_->H8Active()) {
		const uint16_t w = (cmdIndex_ == 0 && songCmdWord_)
			? songCmdWord_ : (uint16_t)cmd;
		hw_->SetSoundCommandWord(w);
	} else if (hw_->board_ == CEMU_AC_BOARD_TECMO16 && hw_->CaveZ80Io()) {
		const uint16_t w = (cmdIndex_ == 0 && songCmdWord_)
			? songCmdWord_ : (uint16_t)cmd;
		hw_->SetSoundCommandWord(w);
	} else if (hw_->board_ == CEMU_AC_BOARD_KONAMI_PCM && hw_->PcmKind() == 3) {
		const uint16_t w = songCmdWord_ ? songCmdWord_ : (uint16_t)cmd;
		if (w > 0xffu)
			hw_->SetSoundCommandWord(w);
		else
			hw_->SetSoundCommand((uint8_t)w);
	} else if (hw_->board_ == CEMU_AC_BOARD_TAITO_YM2610
		&& hw_->PeekMem(0) == 0xf3 && hw_->PeekMem(4) == 0x26
		&& hw_->PeekMem(5) == 0x01 && hw_->PeekMem(0x66) == 0xed
		&& hw_->PeekMem(0x67) == 0x45) {
		/* mgcldtex: カタログは 12bit。SYT は 4 ニブルで下位バイトの次に上位バイト。 */
		const uint16_t w = songCmdWord_ ? songCmdWord_ : (uint16_t)cmd;
		hw_->SetSoundCommandWord(w);
	} else {
		hw_->SetSoundCommand(cmd);
	}
	/* kittenk: [8304]!=0 のときだけ poll が CALL $003C（D000 ドレイン）。4-NOP EI 窓は IRQ0 を外し得る。citybomb は [8303] を同じ使い方。 */
	if (hw_->board_ == CEMU_AC_BOARD_KONAMI_HCASTLE
		&& hw_->PeekMem(0) == 0xc3u && hw_->PeekMem(1) == 0x61u
		&& hw_->PeekMem(2) == 0x03u) {
		if (uint8_t* m = hw_->Mem())
			m[0x8304] = 1;
	}
	cmdIndex_++;
	triggered_ = 1;
}

/* 周期 IRQ0 の HOLD_LINE。マスク中（DI／EI 直後）の期限を捨てずに線を保持し、受理で下ろす */
void CDriverAc::HoldIrq0(Ay_Cpu* cpu, uint64_t now, uint64_t period)
{
	if (period > 0 && now >= nextGngIrq_) {
		irq0Hold_ = 1;
		nextGngIrq_ += period * ((now - nextGngIrq_) / period + 1);
	}
	if (irq0Hold_ && Ay_CpuIm1Interrupt(cpu))
		irq0Hold_ = 0;
}

void CDriverAc::DeliverIrqs()
{
	if (!hw_ || !hw_->Cpu()) return;
	Ay_Cpu* cpu = hw_->Cpu();
	CChip* chip = hw_->SoundChip();

	/* Namco Galaga/Dig Dug/Bosco: 音源 CPU 作業は全て NMI 駆動（RST $0038 は空）。メイン CPU が NMI をパルス。約 240Hz にレート制限。最初のラッチまで周期 NMI を抑止 — 早い NMI は galaga/bosco ブートチェックサムを壊す（AF だけ保存）。 */
	if (hw_->board_ == CEMU_AC_BOARD_NAMCO_WSG) {
		if (uint8_t* rx = hw_->Mem()) {
			if (rx[0] == 0xc3u && rx[1] == 0x00u && rx[2] == 0x38u && rx[3] == 0x31u
				&& rx[0x2400] == 0x00u && rx[0x2401] == 0xe5u) {
				/* Rally-X: 映像初期化は回さず、60Hz で音源 $2400 だけ進める。 */
				const uint64_t now = (uint64_t)cpu->time64();
				const uint64_t period = cpuHz_ ? (uint64_t)cpuHz_ / 60 : 0;
				const unsigned pc = (unsigned)cpu->r.pc;
				if (period > 0 && now >= nextGngIrq_ && (pc < 0x2400u || pc >= 0x2d00u)) {
					/* ジングルが終わって音量が落ちたら同じビットを入れ直す。鳴っている間は触らない。 */
					{
						static uint8_t lastCmd = 0xff;
						static int heard = 0, quiet = 0;
						if (lastCmd != songCmd_) {
							lastCmd = songCmd_;
							heard = 0;
							quiet = 0;
						}
						const int vol = rx[0xa115] | rx[0xa11a] | rx[0xa11f];
						if (vol) {
							heard = 1;
							quiet = 0;
						} else if (heard && ++quiet >= 12) {
							hw_->SetSoundCommand(songCmd_);
							heard = 0;
							quiet = 0;
						}
					}
					if (songCmd_ == 0x06u) {
						/* Motor は 27B3 が $806A/$806B の車速から声 3 を書く。ゲームは回していない。 */
						static uint8_t step;
						step = (uint8_t)((step + 1u) & 0x0fu);
						rx[0x806a] = (step & 8u) ? 0x80u : 0x00u;
						rx[0x806b] = (uint8_t)(step & 7u);
					}
					rx[0x8000] = 0x18;
					rx[0x8001] = 0xfe;
					rx[0x8efe] = 0x00;
					rx[0x8eff] = 0x80;
					cpu->r.sp = 0x8efe;
					cpu->r.pc = 0x2400;
					nextGngIrq_ = now + period;
				}
				return;
			}
			if (rx[0] == 0xc3u && rx[1] == 0x00u && rx[2] == 0x38u && rx[3] == 0x31u
				&& rx[8] == 0xc3u && rx[9] == 0x80u && rx[0x0a] == 0x25u) {
				/* New Rally-X: 音源は $2580。 */
				const uint64_t now = (uint64_t)cpu->time64();
				const uint64_t period = cpuHz_ ? (uint64_t)cpuHz_ / 60 : 0;
				const unsigned pc = (unsigned)cpu->r.pc;
				if (period > 0 && now >= nextGngIrq_ && (pc < 0x2580u || pc >= 0x2e00u)) {
					static uint8_t lastCmd = 0xff;
					static int heard = 0, quiet = 0;
					if (lastCmd != songCmd_) {
						lastCmd = songCmd_;
						heard = 0;
						quiet = 0;
					}
					const int vol = rx[0xa115] | rx[0xa11a] | rx[0xa11f];
					if (vol) {
						heard = 1;
						quiet = 0;
					} else if (heard && ++quiet >= 12) {
						hw_->SetSoundCommand(songCmd_);
						heard = 0;
						quiet = 0;
					}
					rx[0x8000] = 0x18;
					rx[0x8001] = 0xfe;
					rx[0x8efe] = 0x00;
					rx[0x8eff] = 0x80;
					cpu->r.sp = 0x8efe;
					cpu->r.pc = 0x2580;
					nextGngIrq_ = now + period;
				}
				return;
			}
		}
		if (hw_->PengoWsg()) {
			/* MAME pengo: vblank IRQ0 HOLD、IM 1、マスク = LS259 Q0 @9040 */
			uint8_t* m = hw_->Mem();
			if (m && (m[0x9040] & 1u)) {
				const uint64_t now = (uint64_t)cpu->time64();
				const uint64_t period = (uint64_t)cpuHz_ / 60;
				HoldIrq0(cpu, now, period);
			} else {
				/* MAME irq_mask_w: マスクで CLEAR_LINE */
				irq0Hold_ = 0;
			}
			return;
		}
		if (hw_->PacmanWsg()) {
			/* MAME pacman: vblank irq0 HOLD、IM2。ベクタは OUT 00。5000 bit0 がマスク（落とすと CLEAR_LINE）。
			   EI 直後や DI 中の vblank も線を保持し、受理できた命令で届ける。 */
			uint8_t* m = hw_->Mem();
			if (m && (m[0x5000] & 1u)) {
				const uint64_t now = (uint64_t)cpu->time64();
				const uint64_t period = (uint64_t)cpuHz_ / 60;
				const uint8_t vec = (uint8_t)hw_->SjNmiMask();
				if (period > 0 && now >= nextGngIrq_) {
					if (vec != 0xfau)
						irq0Hold_ = 1;
					nextGngIrq_ += period * ((now - nextGngIrq_) / period + 1);
				}
				if (irq0Hold_) {
					const int taken = (cpu->r.im == 2)
						? (Ay_CpuIm2Interrupt(cpu, vec) ? 1 : 0)
						: (Ay_CpuIm1Interrupt(cpu) ? 1 : 0);
					if (taken)
						irq0Hold_ = 0;				}
			} else {
				irq0Hold_ = 0;
			}
			return;
		}
		if (uint8_t* m = hw_->Mem()) {
			m[0x9101] = 0; /* galaga ハンドシェイク */
			m[0x8c01] = 0; /* bosco ハンドシェイク */
			/* xevious: NMI は A080!=0 なら RETN。A000 は曲 0 旗なので上書きしない。 */
			if (m[0] == 0x31 && m[1] == 0x00 && m[2] == 0xa3) {
				m[0xa080] = 0;
			}
		}
		if (hw_->IrqPulsePending()) {
			hw_->TakeIrqPulse();
			Ay_CpuNmi(cpu);
		}
		if (!hw_->WsgNmiEnable())
			return;
		const uint64_t now = (uint64_t)cpu->time64();
		const uint64_t period = (uint64_t)cpuHz_ / 240;
		if (period > 0 && now >= nextGngIrq_) {
			Ay_CpuNmi(cpu);
			nextGngIrq_ = now + period;
		}
		return;
	}

	/* GNG: Capcom は irq0_line_hold @ 4*60 Hz — ラッチ端ではない。Tecmo gaiden: ラッチ → NMI。YM2203 IRQ がシーケンサを駆動。 */
	if (hw_->board_ == CEMU_AC_BOARD_GNG) {
		if (hw_->GngGaidenMap()) {
			if (hw_->IrqPulsePending()) {
				hw_->TakeIrqPulse();
				Ay_CpuNmi(cpu);
			}
			if (chip && chip->Irq()) {
				if (cpu->r.iff1)
					Ay_CpuIm1Interrupt(cpu);
				chip->AckIrq();
			}
			return;
		}
		if (hw_->GngSidearmsMap() || hw_->GngTigeroadMap()) {
			/* MAME: YM1 irq_handler → IRQ0。ラッチは poll。
			   srumbler（0000=ED 56）はタイマAのみで chip->Irq が立たず無音だった。240Hz のみ（YM と二重にしない）。tigeroad は F3 ED。 */
			const uint8_t* m = hw_->Mem();
			const int srum = (hw_->GngTigeroadMap() && m && m[0] == 0xedu && m[1] == 0x56u) ? 1 : 0;
			if (srum) {
				const uint64_t now = (uint64_t)cpu->time64();
				const uint64_t period = (uint64_t)cpuHz_ / 240;
				HoldIrq0(cpu, now, period);
			} else if (chip && chip->Irq()) {
				if (cpu->r.iff1)
					Ay_CpuIm1Interrupt(cpu);
				chip->AckIrq();
			}
			return;
		}
		if (hw_->GngIronhorsMap()) {
			/* MAME: ホスト sh_irqtrigger → IRQ0 HOLD。YM タイマもシーケンサ。 */
			if (hw_->IrqPulsePending()) {
				if (Ay_CpuIm1Interrupt(cpu))
					hw_->TakeIrqPulse();
			}
			if (chip && chip->Irq()) {
				if (cpu->r.iff1)
					Ay_CpuIm1Interrupt(cpu);
				chip->AckIrq();
			}
			return;
		}
		if (hw_->GngMomokoMap()) {
			/* MAME: 音源 IRQ 無し。メインループが YM2 ポートA を poll。240Hz IM1 は 0038 データ表を壊す。 */
			return;
		}
		if (hw_->GngJumpingMap()) {
			/* MAME: ラッチ data_pending → IRQ0。YM2203 irq_handler 無し。 */
			if (hw_->IrqPulsePending()) {
				if (Ay_CpuIm1Interrupt(cpu))
					hw_->TakeIrqPulse();
			}
			return;
		}
		const uint64_t now = (uint64_t)cpu->time64();
		const uint64_t period = (uint64_t)cpuHz_ / 240;
		HoldIrq0(cpu, now, period);
		return;
	}

	/* CPS2 QSound: 周期 IM1 @ 250 Hz（8 MHz / 32000）。共有 RAM コマンドは 0038 の IRQ ハンドラで拾う — NMI/ラッチではない。Capcom ZN（QsZn）: ラッチ書込毎にワンショット NMI（MAME soundlatch→NMI）。スライス毎に NMI を保持しない — 洪水して Z80 状態を壊す。ブートは IM 2。250Hz 線をそれに合わせてベクタ。 */
	if (hw_->board_ == CEMU_AC_BOARD_CPS_QS) {
		if (hw_->QsZn()) {
			/* 後続ラッチバイト: NMI はハンドラ全体で IFF1 をクリア（ts2 @0066 RETN@0090、sfex @0066 RETN@0098、techromn RETN@00BD、sfex2/tgmj JP 0180 RETN@0195）。固定 0066..0091 窓は後の ZN ファームでハンドラ途中に再パルスし F000/F100 リングを壊した（sfex F100=00100000、iff が 0 のまま）。RETN 後に IFF1 を待つ。 */
			if (cpu->r.iff1 && hw_->ZnTakeDeferredNmi())
				hw_->PulseIrq();
			if (hw_->IrqPulsePending()) {
				hw_->TakeIrqPulse();
				Ay_CpuNmi(cpu);
			}
		}
		if (irqPaceLive_) {
			/* 再生: 250Hz をホストサンプルにロック。time64 がサンプルあたり 2 倍進むと
			   sf2/ssf2 ともシーケンサが倍速になる。ブート settle は下の CPU 周期のまま。 */
			if (irqPaceDue_ > 0 && cpu->r.iff1) {
				if (hw_->QsZn() || cpu->r.im != 2)
					Ay_CpuIm1Interrupt(cpu);
				else
					Ay_CpuIm2Interrupt(cpu, 0xff);
				irqPaceDue_--;
			}
			return;
		}
		const uint64_t now = (uint64_t)cpu->time64();
		const uint64_t period = (uint64_t)cpuHz_ / 250;
		if (period > 0 && now >= nextGngIrq_) {
			/* 250Hz が Z80 ソフトタイマを駆動（ts2 RST38 INC F000..F003 — F002 がブート待ち @009F を解除しシーケンサ @0240 をペース）。Capcom ZN は IM1（DI;IM 1 = ED 56）。ここで IM2 ベクタしない — 未設定 I が ts2 で Ay_CpuIm2Interrupt AV。CPS2 は ROM が組んだ本物 IM2 を残す。 */
			if (cpu->r.iff1) {
				if (hw_->QsZn() || cpu->r.im != 2)
					Ay_CpuIm1Interrupt(cpu);
				else
					Ay_CpuIm2Interrupt(cpu, 0xff);
			}
			nextGngIrq_ = now + period;
		}
		return;
	}

	/* Sega System1/2: TIMER "soundirq" が 32V/96V/… — フレーム 4 回、自動 ack。ラッチ NMI が曲番号を運び、IRQ がシーケンサを駆動。 */
	if (hw_->board_ == CEMU_AC_BOARD_SEGA_SYS1) {
		if (hw_->SystemePsg()) {
			/* MAME seage: VDP2 n_int → IRQ0 60Hz。NMI 無し。240Hz SYS1 タイマは使わない。 */
			const uint64_t now = (uint64_t)cpu->time64();
			const uint64_t period = (uint64_t)cpuHz_ / 60;
			uint8_t* fz = hw_->Mem();
			const int fantzn = fz && fz[0] == 0x02 && fz[1] == 0x00 && fz[2] == 0x88 && fz[3] == 0x80
				&& fz[0x817f] == 0xcd && fz[0x8180] == 0xdc && fz[0x8181] == 0x81;
			if (fantzn) {
				/* 曲データが 0038 にあるので IM1 ベクタは使わない。FE20 が 817F を 1 回呼ぶ。 */
				if (period > 0 && now >= nextGngIrq_) {
					if (cpu->r.iff1 && !cpu->irqDelay) {
						if (fz[cpu->r.pc] == 0x76)
							cpu->r.pc = (uint16_t)(cpu->r.pc + 1);
						cpu->r.iff1 = 0;
						cpu->r.iff2 = 0;
						cpu->r.sp = (uint16_t)(cpu->r.sp - 2);
						fz[cpu->r.sp] = (uint8_t)(cpu->r.pc & 0xff);
						fz[(uint16_t)(cpu->r.sp + 1)] = (uint8_t)(cpu->r.pc >> 8);
						cpu->r.pc = 0xfe20;
					}
					nextGngIrq_ = now + period;
				}
			} else {
				HoldIrq0(cpu, now, period);
			}
			return;
		}
		if (hw_->TrackfldSn()) {
			/* MAME trackfld_audio sh_irqtrigger: ラッチエッジ → Z80 IRQ0 HOLD。周期 240Hz は無い。 */
			if (hw_->IrqPulsePending()) {
				hw_->TakeIrqPulse();
				if (cpu->r.iff1)
					Ay_CpuIm1Interrupt(cpu);
			}
			return;
		}
		if (hw_->IrqPulsePending()) {
			hw_->TakeIrqPulse();
			Ay_CpuNmi(cpu);
		}
		const uint64_t now = (uint64_t)cpu->time64();
		const uint64_t period = (uint64_t)cpuHz_ / 240;
		HoldIrq0(cpu, now, period);
		return;
	}

	/* Irem M72: サンプルポンプ NMI は曲の有無に関わらず MASTER_CLOCK/8/512 = 7812.5 Hz。YM2151 タイマがシーケンサを駆動。 */
	if (hw_->board_ == CEMU_AC_BOARD_IREM_M72) {
		const uint64_t now = (uint64_t)cpu->time64();
		const uint64_t period = ((uint64_t)cpuHz_ * 2ull) / 15625ull;
		if (period > 0 && now >= nextM72Nmi_) {
			if (m72FakeNmi_)
				hw_->M72PumpSample();
			else
				Ay_CpuNmi(cpu);
			nextM72Nmi_ = now + period;
		}
		/* MAME m72_audio_chips: soundlatch が rst18_w、YM2151 IRQ が rst28_w。RST_NEG_BUFFER が Z80 IRQ ピンへ。音源 CPU は IM 0。IACK 中のオペコードは生きている基ベクタの論理 AND。ラッチのみは RST 18h、YM のみ RST 28h、両方で RST 08h。これを 0038（IM 1）へベクタするとそこに居たバイトに当たった。 */
		hw_->TakeIrqPulse();
		const int latch = hw_->SoundCmdPending() ? 1 : 0;
		const int ymirq = (chip && chip->Irq()) ? 1 : 0;
		if ((latch || ymirq) && cpu->r.iff1) {
			unsigned vec = 0xff;
			if (latch) vec &= 0xdf; /* RST 18h（ラッチ） */
			if (ymirq) vec &= 0xef; /* RST 28h（YM）ベクタ */
			if (Ay_CpuRstInterrupt(cpu, (uint16_t)(vec & 0x38)) && ymirq)
				chip->AckIrq();
		}
		return;
	}

	/* Taito TC0140SYT / PC060HA: NMI はコマンドがキューされ音源 CPU が許可したときだけ（slave submode 6） */
	if (hw_->board_ == CEMU_AC_BOARD_TAITO_YM2610
		|| hw_->board_ == CEMU_AC_BOARD_TAITO_OPM) {
		if (hw_->TaitoOpmMap() == 16) {
			/* arkanoid: vblank IRQ0 HOLD。D010 が ACK。IM 1 に入るまでは受理しない（線は保持） */
			const uint64_t now = (uint64_t)cpu->time64();
			const uint64_t period = (uint64_t)cpuHz_ / 60;
			if (period > 0 && now >= nextGngIrq_) {
				irq0Hold_ = 1;
				nextGngIrq_ += period * ((now - nextGngIrq_) / period + 1);
			}
			if (irq0Hold_ && cpu->r.im == 1 && Ay_CpuIm1Interrupt(cpu))
				irq0Hold_ = 0;
			return;
		}
		if (hw_->TaitoOpmMap() == 2) {
			/* kikikai: vblank IRQ0。PC060HA NMI 無し */
			if (hw_->IrqPulsePending())
				hw_->TakeIrqPulse();
			const uint64_t now = (uint64_t)cpu->time64();
			const uint64_t period = (uint64_t)cpuHz_ / 60;
			HoldIrq0(cpu, now, period);
			return;
		}
		if (hw_->TaitoOpmMap() == 11) {
			/* lomakai: YM2203 Timer A は約 400 Hz。60Hz だと窓0 が空で seq=5。
			   400Hz は Ending が GAPPY。120Hz で起動遅れと飛ばしの間を取る。 */
			if (cpu->r.iff1) {
				const uint64_t now = (uint64_t)cpu->time64();
				const uint64_t period = (uint64_t)cpuHz_ / 120;
				if (period > 0 && now >= nextGngIrq_) {
					Ay_CpuIm1Interrupt(cpu);
					nextGngIrq_ = now + period;
				}
			}
			return;
		}
		if (hw_->TaitoOpmMap() == 8) {
			/* ashnojoe: YM2203 irq_handler → IRQ0。ブート HALT は LoadRoms で 1 回に短縮。 */
			if (chip && cpu->r.iff1) {
				if ((chip->ReadStatus() & 0x03) || chip->Irq())
					Ay_CpuIm1Interrupt(cpu);
			}
			{
				const uint64_t now = (uint64_t)cpu->time64();
				const uint64_t period = (uint64_t)cpuHz_ / 60;
				HoldIrq0(cpu, now, period);
			}
			return;
		}
		if (hw_->TaitoOpmMap() == 9) {
			/* twinhawk: ISR が 0x14=0x31 で TimerA をリセットしてから 0x14=0x05 で戻す。
			   status&3 ゲートだとフラグが落ちたまま 2 回目以降の IRQ0 が来ず、PC060HA コマンドが poll されない。 */
			if (hw_->IrqPulsePending()) {
				hw_->TakeIrqPulse();
				Ay_CpuNmi(cpu);
			}
			if (cpu->r.iff1 && cpu->r.im == 1) {
				const uint64_t now = (uint64_t)cpu->time64();
				const uint64_t period = (uint64_t)cpuHz_ / 75;
				if (period > 0 && now >= nextGngIrq_) {
					Ay_CpuIm1Interrupt(cpu);
					nextGngIrq_ = now + period;
				}
			}
			return;
		}
		if (hw_->TaitoOpmMap() == 15) {
			/* volfied: PC060HA NMI + YM2203 irq → IRQ0。 */
			if (hw_->IrqPulsePending()) {
				hw_->TakeIrqPulse();
				Ay_CpuNmi(cpu);
			}
			if (chip && chip->Irq() && cpu->r.iff1 && cpu->r.im == 1) {
				if (Ay_CpuIm1Interrupt(cpu))
					chip->AckIrq();
			}
			return;
		}
		if (hw_->TaitoOpmMap() == 12) {
			/* fhawk: NMI は RETN。メインループは EI;DI で irqDelay が 75Hz を落とす。
			   cadash と同じく RETN 機は IFF1 を立てて 0038 へ入れる。ISR 02C6 が 0539/166C で KeyOn。 */
			if (hw_->IrqPulsePending()) {
				hw_->TakeIrqPulse();
				Ay_CpuNmi(cpu);
			}
			if (cpu->r.im == 1) {
				const uint64_t now = (uint64_t)cpu->time64();
				const uint64_t period = (uint64_t)cpuHz_ / 75;
				if (period > 0 && now >= nextGngIrq_) {
					const unsigned pc = (unsigned)cpu->r.pc;
					const int inIsr = (pc >= 0x02c6u && pc < 0x0332u);
					if (!inIsr && hw_->PeekMem(0x0066) == 0xed) {
						cpu->r.iff1 = 1;
						cpu->irqDelay = 0;
					}
					if (cpu->r.iff1 && !inIsr)
						Ay_CpuIm1Interrupt(cpu);
					nextGngIrq_ = now + period;
				}
			}
			return;
		}
		if (hw_->TaitoOpmMap() == 13) {
			/* kurikint: vblank IRQ0。PC060HA 無し。 */
			if (hw_->IrqPulsePending())
				hw_->TakeIrqPulse();
			if (cpu->r.iff1) {
				const uint64_t now = (uint64_t)cpu->time64();
				const uint64_t period = (uint64_t)cpuHz_ / 60;
				if (period > 0 && now >= nextGngIrq_) {
					Ay_CpuIm1Interrupt(cpu);
					nextGngIrq_ = now + period;
				}
			}
			return;
		}
		if (hw_->TaitoOpmMap() == 14) {
			/* Taito L 1cpu: IM2。FF03 bit0=irq0 / bit1=irq1 / bit2=irq2。ベクタは FF00+level。
			   palamed は bit2 だけ（01F7→005C）。cachat 本 ISR は irq2 のあと 8001==0 を irq1 に待つ。
			   flipull は irq1 @0983 が 8231 を立て 0068 待ちを解く。bit2 優先だと片方しか届かないので回転。 */
			const uint64_t now = (uint64_t)cpu->time64();
			const uint64_t period = (uint64_t)cpuHz_ / 120;
			if (period > 0 && now >= nextGngIrq_ && cpu->r.im == 2) {
				const uint8_t en = hw_->PeekMem(0xff03);
				uint8_t vec = 0;
				static unsigned l1ph;
				/* palamed 01F7: 8194!=0 が外（タスク 005C）、8194==0 が入れ子（bank5 CALL 6352 音源）。 */
				if ((en & 1) && cpu->r.i == 3 && hw_->PeekMem(0x8194) == 0)
					vec = hw_->PeekMem(0xff00);
				else if ((en & 2) && hw_->PeekMem(0x8001) == 0xff)
					vec = hw_->PeekMem(0xff01);
				else {
					for (unsigned t = 0; t < 3u; t++) {
						const unsigned bit = (l1ph + t) % 3u;
						if (en & (uint8_t)(1u << bit)) {
							vec = hw_->PeekMem((uint16_t)(0xff00u + bit));
							l1ph = (bit + 1u) % 3u;
							break;
						}
					}
				}
				if (vec) {
					if (!cpu->r.iff1) {
						cpu->r.iff1 = 1;
						cpu->irqDelay = 0;
					}
					Ay_CpuIm2Interrupt(cpu, vec);
				}
				nextGngIrq_ = now + period;
			}
			return;
		}
		if (hw_->TaitoOpmMap() == 10) {
			/* cadash/topspeed: ISR は Timer A bit0。入れ子は cadash @01B2 / topspeed @034B。
			   cadash NMI は RETN。EI;nop×3;DI 窓は irqDelay でほぼ届かないので、
			   RETN 機だけ IFF1 を立てて 0038 へ入れる。topspeed NMI は本物なので触らない。 */
			if (hw_->IrqPulsePending()) {
				hw_->TakeIrqPulse();
				Ay_CpuNmi(cpu);
			}
			if (cpu->r.im == 1) {
				const uint64_t now = (uint64_t)cpu->time64();
				const uint64_t period = (uint64_t)cpuHz_ / 75;
				if (period > 0 && now >= nextGngIrq_) {
					const unsigned pc = (unsigned)cpu->r.pc;
					const int inIsr = (pc >= 0x01b2u && pc < 0x0210u)
						|| (pc >= 0x034bu && pc < 0x03c0u);
					const int inCmd = (pc >= 0x020eu && pc < 0x0400u);
					const int inYm = (pc >= 0x1466u && pc < 0x14c0u);
					if (!inIsr && !inCmd && !inYm
						&& hw_->PeekMem(0x0066) == 0xed) {
						cpu->r.iff1 = 1;
						cpu->irqDelay = 0;
					}
					if (cpu->r.iff1 || !inIsr)
						Ay_CpuIm1Interrupt(cpu);
					nextGngIrq_ = now + period;
				}
			}
			return;
		}
		if (hw_->TaitoOpmMap() == 17) {
			/* kabukiz: ラッチ pending は IRQ0 HOLD（IN 02 まで）。YM IRQ 上昇で NMI。 */
			if (hw_->IrqPulsePending() && cpu->r.iff1)
				Ay_CpuIm1Interrupt(cpu);
			if (chip && chip->Irq()) {
				if (!k054539TimerState_)
					Ay_CpuNmi(cpu);
				k054539TimerState_ = 1;
			} else {
				k054539TimerState_ = 0;
			}
			return;
		}
		if (hw_->TaitoOpmMap() == 18) {
			/* Street Fighter 1: ラッチは NMI。YM irq_handler → IRQ0。 */
			if (hw_->IrqPulsePending()) {
				hw_->TakeIrqPulse();
				Ay_CpuNmi(cpu);
			}
			if (chip && chip->Irq() && cpu->r.iff1)
				Ay_CpuIm1Interrupt(cpu);
			return;
		}
		if (hw_->TaitoOpmMap() == 7) {
			/* 旧 TNZS: vblank HOLD。tnzsjo アイドルは DI;CALL 008F;EI なので線は EI 窓まで pending のまま、期限しない。ISR は (D000)=1 を立て CALL 0082 前に EI。入れ子 RST38 は SP=D031 で 0027 近道を取りフレームを潰す。 */
			if (hw_->PeekMem(3) == 0xc3 && hw_->PeekMem(4) == 0xa1 && hw_->PeekMem(5) == 0x01) {
				/* insectx: 01F8 EI;JR $。011D/RST30 入れ子は SP=0 で RST 00。 */
				const uint64_t now = (uint64_t)cpu->time64();
				const uint64_t period = (uint64_t)cpuHz_ / 60;
				if (period > 0 && now >= nextGngIrq_) {
					unsigned pc = (unsigned)cpu->r.pc;
					if (pc < 8u || pc >= 0x8000u) {
						cpu->r.pc = 0x01f9u;
						cpu->r.sp = 0xd77eu;
						pc = 0x01f9u;
					}
					if (cpu->r.sp < 0xd000u || cpu->r.sp >= 0xf000u)
						cpu->r.sp = 0xd77eu;
					cpu->r.iff1 = 1;
					cpu->r.iff2 = 1;
					cpu->r.im = 1;
					cpu->irqDelay = 0;
					if (songCmd_ && cmdIndex_ && now >= nextCmdAt_) {
						const uint8_t wr = hw_->PeekMem(0xdf80);
						const uint8_t rd = hw_->PeekMem(0xdf81);
						if (wr == rd)
							hw_->SetSoundCommand(songCmd_);
						nextCmdAt_ = now + (uint64_t)cpuHz_ / 4;
					}
					if (pc == 0x01f8u || pc == 0x01f9u)
						Ay_CpuIm1Interrupt(cpu);
					nextGngIrq_ = now + period;
				}
				return;
			}
			if (hw_->IrqPulsePending())
				hw_->TakeIrqPulse();
			if (hw_->PeekMem(3) == 0xfd && hw_->PeekMem(0xd000))
				return;
			const uint64_t now = (uint64_t)cpu->time64();
			const uint64_t period = (uint64_t)cpuHz_ / 60;
			if (period > 0 && now >= nextGngIrq_) {
				if (Ay_CpuIm1Interrupt(cpu))
					nextGngIrq_ = now + period;
			}
			return;
		}
		/* gladiatr: メインは ($8080) 待ち。ISR 0038 がフラグを立て、OUT $40 が ack。 */
		if (hw_->MainIsYm2203() && hw_->TaitoOpmMap() == 0
			&& hw_->PeekMem(0) == 0xc3 && hw_->PeekMem(1) == 0x80 && hw_->PeekMem(2) == 0x00
			&& hw_->PeekMem(0x38) == 0xf3 && hw_->PeekMem(0xe4) == 0xfb
			&& hw_->PeekMem(0xdd) == 0xed && hw_->PeekMem(0xde) == 0x56) {
			if (cpu->r.im == 1 && cpu->r.iff1) {
				const unsigned pc = (unsigned)cpu->r.pc;
				if (pc < 0x38u || pc >= 0x60u) {
					const uint64_t now = (uint64_t)cpu->time64();
					const uint64_t period = (uint64_t)cpuHz_ / 60;
					if (period > 0 && now >= nextGngIrq_) {
						Ay_CpuIm1Interrupt(cpu);
						nextGngIrq_ = now + period;
					}
				}
			}
			return;
		}
		/* cameltrya extraHs（drain $0222）: NMI は RETN、メインは EI;DI。YM タイマ bit が 0 のままだと
		   250Hz ゲートが IM1 を撃たず、ISR $01B3 の bit0 待ちでシーケンサが死ぬ。cadash と同じ 75Hz。 */
		if (hw_->MainIsYm2203() && hw_->TaitoOpmMap() == 0
			&& hw_->PeekMem(0x0b) == 0x3e && hw_->PeekMem(5) == 0x32
			&& hw_->PeekMem(7) == 0xa0
			&& hw_->PeekMem(0x222) == 0x3e && hw_->PeekMem(0x223) == 0x0e) {
			if (hw_->IrqPulsePending()) {
				hw_->TakeIrqPulse();
				Ay_CpuNmi(cpu);
			}
			if (cpu->r.im == 1) {
				const uint64_t now = (uint64_t)cpu->time64();
				const uint64_t period = (uint64_t)cpuHz_ / 75;
				if (period > 0 && now >= nextGngIrq_) {
					const unsigned pc = (unsigned)cpu->r.pc;
					const int inIsr = (pc >= 0x01b3u && pc < 0x0222u);
					if (!inIsr && hw_->PeekMem(0x0066) == 0xed) {
						cpu->r.iff1 = 1;
						cpu->irqDelay = 0;
					}
					if (cpu->r.iff1 && !inIsr)
						Ay_CpuIm1Interrupt(cpu);
					nextGngIrq_ = now + period;
				}
			}
			return;
		}
		/* tetrista: 譜面は IRQ の CALL 1588 だけ。EI は 0134/013F/018B の 1 命令。
		   YM タイマ status は上がらないので、その PC のときだけ 250Hz で IM1。
		   0134 が FB なのは tetrista。cameltrya は D5 なのでここを通らない。 */
		if (hw_->MainIsYm2203() && hw_->TaitoOpmMap() == 0
			&& hw_->PeekMem(0x0b) == 0x3e && hw_->PeekMem(5) == 0x32
			&& hw_->PeekMem(7) == 0xa0 && hw_->PeekMem(0x0134) == 0xfb) {
			const unsigned pc = (unsigned)cpu->r.pc;
			if (pc == 0x0134u || pc == 0x013fu || pc == 0x018bu) {
				const uint64_t now = (uint64_t)cpu->time64();
				const uint64_t period = (uint64_t)cpuHz_ / 250;
				if (period > 0 && now >= nextGngIrq_) {
					cpu->r.iff1 = 1;
					cpu->irqDelay = 0;
					Ay_CpuIm1Interrupt(cpu);
					nextGngIrq_ = now + period;
				}
			}
			return;
		}
		/* masterw のメインは EI が 1 命令だけ。命令ごとに見るので、その PC のときだけ
		   250Hz で IM1 を撃つ。曲開始や YM 書き込みの途中には撃たない。 */
		if (hw_->MainIsYm2203() && hw_->TaitoOpmMap() == 0
			&& hw_->PeekMem(0x0276) == 0xfb && hw_->PeekMem(0x0277) == 0xf3
			&& hw_->PeekMem(0x0279) == 0x26
			&& (unsigned)cpu->r.pc == 0x0276u) {
			const uint64_t now = (uint64_t)cpu->time64();
			/* Credit は約 4 秒で譜面が終わる。同じコマンドを入れ直してループする。 */
			static uint64_t mwReplayAt = 0;
			if (songCmd_ != 0x05u)
				mwReplayAt = 0;
			else if (!mwReplayAt)
				mwReplayAt = now;
			else if (now - mwReplayAt >= (uint64_t)cpuHz_ * 2u) {
				mwReplayAt = now;
				if (uint8_t* m = hw_->Mem()) {
					m[0x8f26] = (uint8_t)(m[0x8f26] & (uint8_t)~1u);
					const uint8_t rd = (uint8_t)(m[0x8f01] & 0x0f);
					const uint8_t wr = (uint8_t)((rd + 1u) & 0x0f);
					m[0x8f00] = wr;
					m[0x8f01] = rd;
					m[0x8f02 + wr] = songCmd_;
					if (cpu->r.sp >= 2u) {
						const uint16_t sp = (uint16_t)(cpu->r.sp - 2u);
						m[sp] = 0x76;
						m[(uint16_t)(sp + 1u)] = 0x02;
						cpu->r.sp = sp;
						cpu->r.pc = 0x033a;
						cpu->r.iff1 = 0;
						cpu->irqDelay = 0;
					}
				}
				return;
			}
			const uint64_t period = (uint64_t)cpuHz_ / 250;
			if (period > 0 && now >= nextGngIrq_) {
				cpu->r.iff1 = 1;
				cpu->irqDelay = 0;
				Ay_CpuIm1Interrupt(cpu);
				nextGngIrq_ = now + period;
			}
			return;
		}
		if (hw_->TaitoOpmMap() == 3 || hw_->TaitoOpmMap() == 4
			|| hw_->TaitoOpmMap() == 5 || hw_->TaitoOpmMap() == 6) {
			if (hw_->IrqPulsePending() && hw_->FlstoryNmiEn()) {
				hw_->TakeIrqPulse();
				Ay_CpuNmi(cpu);
			}
			/* ISR @015F は YM Timer A を poll。status bit0 を強制しスピンさせない。IRQ0 は約 60Hz だが本物 EI 窓かつ周期 1 回だけ — 毎 EI で撃つと CALL 01BD が飢え NMI コマンドリングがドレインされない。 */
			if (cpu->r.iff1 && cpu->r.im == 1) {
				const uint64_t now = (uint64_t)cpu->time64();
				const uint64_t period = (uint64_t)cpuHz_ / 60;
				if (period > 0 && now >= nextGngIrq_) {
					Ay_CpuIm1Interrupt(cpu);
					nextGngIrq_ = now + period;
				}
			}
			return;
		}
		if (hw_->IrqPulsePending()) {
			hw_->TakeIrqPulse();
			Ay_CpuNmi(cpu);
		}
		/* YM2610/YM2151 タイマ IRQ がシーケンサを駆動。AckIrq しない（V-System と同じ）: Rastan/Asuka ISR @01F9 は status&3 でビジー待ち。OPM メインループは EI;DI — タイマフラグ中は ForceIm1 をレート制限。 */
		if (chip && cpu->r.im == 1) {
			const int st = (chip->ReadStatus() & 0x03) != 0;
			if (hw_->board_ == CEMU_AC_BOARD_TAITO_OPM && st) {
				const uint64_t now = (uint64_t)cpu->time64();
				const uint64_t period = (uint64_t)cpuHz_ / 250;
				if (period > 0 && now >= nextGngIrq_) {
					const unsigned pc = (unsigned)cpu->r.pc;
					/* YM2203: ForceIm1 しない — 入れ子（EI;DI メインループ窓でも）が 033A/0388 の KeyOn 完了を妨げた（ko=0、TL=7F のまま）。ハードは EI 待ち。 */
					if (cpu->r.iff1)
						Ay_CpuIm1Interrupt(cpu);
					else if (!hw_->MainIsYm2203()) {
						const int inIsr = pc >= 0x02ceu && pc < 0x033au;
						const int inSongStart = (pc >= 0x0388u && pc < 0x0500u)
							|| (pc >= 0x033au && pc < 0x0388u);
						if (!inIsr && !inSongStart)
							Ay_CpuIm1Interrupt(cpu);
					}
					nextGngIrq_ = now + period;
				}
			} else if (chip->Irq() && cpu->r.iff1) {
				/* Magical Date EX ISR $0208: LD A,(E000); AND 3; JR Z,$ — タイマフラグ前の IM1 は永久待ち。 */
				const int mgcl = (hw_->board_ == CEMU_AC_BOARD_TAITO_YM2610
					&& hw_->PeekMem(0) == 0xf3u && hw_->PeekMem(3) == 0xc3u
					&& hw_->PeekMem(4) == 0x26u);
				if (!(mgcl && (chip->ReadStatus() & 0x03) == 0))
					Ay_CpuIm1Interrupt(cpu);
			}
		}
		return;
	}

	/* Taito SJ: ラッチ書込が NMI をパルス（AY#4 ポート B bit0 でゲート）。シーケンサは映像ハードの 60Hz IM1 IRQ。 */
	if (hw_->board_ == CEMU_AC_BOARD_TAITO_SJ) {
		if (hw_->PopeyeAy()) {
			/* MAME tpp2: リフレッシュの I bit0 が 1 の垂直帰線だけ NMI。音はそこの AY 書きで進む。 */
			const uint64_t now = (uint64_t)cpu->time64();
			const uint64_t period = (uint64_t)cpuHz_ / 60;
			if (period > 0 && now >= nextGngIrq_) {
				if (cpu->r.i & 1u) {
					if (uint8_t* m = hw_->Mem()) {
						if (m[0x8fd3])
							m[0x8fd3]--;
					}
					Ay_CpuNmi(cpu);
				}
				nextGngIrq_ = now + period;
			}
			return;
		}
		if (hw_->NbAyIo()) {
			if (hw_->IrqPulsePending()) {
				if (Ay_CpuIm1Interrupt(cpu))
					hw_->TakeIrqPulse();
			}
			return;
		}
		if (hw_->MasaoAy()) {
			/* ISR は RET で IFF を戻さない。2曲目の Overlay 用に Force EI。 */
			if (hw_->IrqPulsePending()) {
				cpu->r.iff1 = 1;
				cpu->r.iff2 = 1;
				cpu->r.im = 1;
				cpu->irqDelay = 0;
				if (Ay_CpuIm1Interrupt(cpu))
					hw_->TakeIrqPulse();
			}
			return;
		}
		if (hw_->BombjackAy()) {
			/* MAME: audiocpu へ vblank NMI。ラッチは 6000 で poll */
			const uint64_t now = (uint64_t)cpu->time64();
			const uint64_t period = (uint64_t)cpuHz_ / 60;
			if (period > 0 && now >= nextGngIrq_) {
				Ay_CpuNmi(cpu);
				nextGngIrq_ = now + period;
			}
			return;
		}
		if (hw_->CalorieAy()) {
			/* MAME: audiocpu へ vblank IRQ0 HOLD。ラッチは C000 で poll */
			const uint64_t now = (uint64_t)cpu->time64();
			const uint64_t period = (uint64_t)cpuHz_ / 60;
			HoldIrq0(cpu, now, period);
			return;
		}
		if (hw_->SolomonAy()) {
			/* MAME: ラッチ書込が NMI をパルス。シーケンサは 120Hz IRQ0 HOLD */
			if (hw_->IrqPulsePending()) {
				hw_->TakeIrqPulse();
				Ay_CpuNmi(cpu);
			}
			const uint64_t now = (uint64_t)cpu->time64();
			const uint64_t period = (uint64_t)cpuHz_ / 120;
			HoldIrq0(cpu, now, period);
			return;
		}
		if (hw_->HalleysAy()) {
			/* MAME halleys: ラッチ NMI + IRQ0 が 6MHz/(4*16*16*10*16) ≈ 36.6 Hz */
			if (hw_->IrqPulsePending()) {
				hw_->TakeIrqPulse();
				Ay_CpuNmi(cpu);
			}
			const uint64_t now = (uint64_t)cpu->time64();
			const uint64_t period = (uint64_t)cpuHz_ * 163840ull / 6000000ull;
			HoldIrq0(cpu, now, period);
			return;
		}
		if (hw_->PbactionAy()) {
			/* ファーム: I=1、IM 2、CTC ch0 ベクタ 0 / ch1 ベクタ 2。ch0 カウンタ TC=1（コマンド TRG0）。ch1 タイマ $A7/$5D、プリスケール 256 @ 3 MHz → 93*256 サイクル ≈ 126Hz シーケンサ。 */
			if (hw_->IrqPulsePending()) {
				if (cpu->r.im == 2 && cpu->r.i == 1
					&& Ay_CpuIm2Interrupt(cpu, 0))
					hw_->TakeIrqPulse();
			}
			const uint64_t now = (uint64_t)cpu->time64();
			const uint64_t period = 93ull * 256ull;
			if (period > 0 && now >= nextGngIrq_) {
				if (cpu->r.im == 2 && cpu->r.i == 1)
					Ay_CpuIm2Interrupt(cpu, 2);
				nextGngIrq_ = now + period;
			}
			return;
		}
		if (hw_->ChaknpopAy()) {
			/* MAME: vblank IRQ0 HOLD。音源 tick は RST38 → A02F */
			const uint64_t now = (uint64_t)cpu->time64();
			const uint64_t period = (uint64_t)cpuHz_ / 60;
			HoldIrq0(cpu, now, period);
			return;
		}
		if (hw_->Cap1942Ay()) {
			/* MAME 1942: irqprom[scanline]&4 がフレームあたり 4 本 → HOLD_LINE IRQ0（240 Hz）。ラッチは NMI しない。 */
			const uint64_t now = (uint64_t)cpu->time64();
			const uint64_t period = (uint64_t)cpuHz_ / 240;
			HoldIrq0(cpu, now, period);
			return;
		}
		if (hw_->SwimmerAy()) {
			/* MAME swimmer: ラッチ pending → IRQ0 HOLD。周期 NMI は 4 MHz / 0x4000 ≈ 244 Hz（シーケンサ bit0）。 */
			if (hw_->IrqPulsePending()) {
				if (Ay_CpuIm1Interrupt(cpu))
					hw_->TakeIrqPulse();
			}
			{
				const uint64_t now = (uint64_t)cpu->time64();
				const uint64_t period = (uint64_t)cpuHz_ / 244;
				if (period > 0 && now >= nextGngIrq_) {
					Ay_CpuNmi(cpu);
					nextGngIrq_ = now + period;
				}
			}
			return;
		}
		if (hw_->WorldcupAy()) {
			/* MAME tehkanwc: ラッチ書 → NMI。vblank IRQ0 HOLD。 */
			if (hw_->IrqPulsePending()) {
				hw_->TakeIrqPulse();
				Ay_CpuNmi(cpu);
			}
			const uint64_t now = (uint64_t)cpu->time64();
			const uint64_t period = (uint64_t)cpuHz_ / 60;
			HoldIrq0(cpu, now, period);
			return;
		}
		if (hw_->TubepAy()) {
			/* MAME tubep: スキャンライン 64 と 192 → IRQ0 HOLD（≈120 Hz）。ラッチは NMI しない。 */
			const uint64_t now = (uint64_t)cpu->time64();
			const uint64_t period = (uint64_t)cpuHz_ / 120;
			HoldIrq0(cpu, now, period);
			return;
		}
		if (hw_->RetofinvSn()) {
			/* MAME retofinv: ラッチ pending → IRQ0。周期 NMI は 2*60 Hz（シーケンサ 2714）。 */
			if (hw_->IrqPulsePending()) {
				if (Ay_CpuIm1Interrupt(cpu))
					hw_->TakeIrqPulse();
			}
			{
				const uint64_t now = (uint64_t)cpu->time64();
				const uint64_t period = (uint64_t)cpuHz_ / 120;
				if (period > 0 && now >= nextGngIrq_) {
					Ay_CpuNmi(cpu);
					nextGngIrq_ = now + period;
				}
			}
			return;
		}
		if (hw_->IkkiSn()) {
			/* MAME ikki: 周期 IRQ0 2*frame。CED0 が CD40 待ちを解く（メイン CPU 代わり）。 */
			uint8_t* mem = hw_->Mem();
			if (mem) mem[0xced0] = 1;
			const uint64_t now = (uint64_t)cpu->time64();
			const uint64_t period = (uint64_t)cpuHz_ / 120;
			HoldIrq0(cpu, now, period);
			return;
		}
		if (hw_->CircuscSn()) {
			/* MAME circusc: SOUND-ON → HOLD_LINE IRQ0 IM1。テンポは 8000 タイマ poll。 */
			if (hw_->IrqPulsePending()) {
				if (Ay_CpuIm1Interrupt(cpu))
					hw_->TakeIrqPulse();
			}
			return;
		}
		if (hw_->StarforceSn()) {
			/* MAME senjyo: PIO ラッチ → IM2 vec 00。CTC ch1 → IM2 vec 0A ≈ 120 Hz。
			   CTC の INT は受理されるまで保持（デイジーチェーン上は PIO が先）。 */
			if (hw_->IrqPulsePending()) {
				if (cpu->r.iff1 && Ay_CpuIm2Interrupt(cpu, 0x00))
					hw_->TakeIrqPulse();
			}
			{
				const uint64_t now = (uint64_t)cpu->time64();
				const uint64_t period = (uint64_t)cpuHz_ / 120;
				if (period > 0 && now >= nextGngIrq_) {
					irq0Hold_ = 1;
					nextGngIrq_ += period * ((now - nextGngIrq_) / period + 1);
				}
				if (irq0Hold_ && !hw_->IrqPulsePending() && Ay_CpuIm2Interrupt(cpu, 0x0a))
					irq0Hold_ = 0;
			}
			return;
		}
		if (hw_->FcombatAy()) {
			/* MAME fcombat: 音源 IRQ 無し。メインループが 6000 を poll。0038 は NOP。 */
			return;
		}
		if (hw_->BankpSn()) {
			/* MAME bankp: vblank NMI。port 07 bit4 は RST 28 で立つ。0220 中も DB6B が要るので落とさない。 */
			const uint64_t now = (uint64_t)cpu->time64();
			const uint64_t period = (uint64_t)cpuHz_ / 60;
			if (period > 0 && now >= nextGngIrq_) {
				Ay_CpuNmi(cpu);
				nextGngIrq_ = now + period;
			}
			return;
		}
		if (hw_->DivebombSn()) {
			/* 本体は EI;HALT。DI 中と NMI 処理中（iff1=0）は重ねない。 */
			if (!cpu->r.iff1)
				return;
			const uint64_t now = (uint64_t)cpu->time64();
			const uint64_t period = (uint64_t)cpuHz_ / 60;
			if (period > 0 && now >= nextGngIrq_) {
				if (uint8_t* m = hw_->Mem()) {
					m[0xe000] = 0;
					/* COIN / 08 / 09 / 0B は数秒で落ちる。長い BGM は入れ直さない。 */
					const int shortCue = (songCmd_ == 0x06u || songCmd_ == 0x08u
						|| songCmd_ == 0x09u || songCmd_ == 0x0bu);
					static uint8_t prev = 0;
					static uint64_t nextInstall = 0;
					if (sDiveArm || songCmd_ != prev) {
						prev = songCmd_;
						nextInstall = 0;
						sDiveArm = 0;
					}
					if (songCmd_ && now >= nextInstall) {
						m[0xe060] = songCmd_;
						nextInstall = shortCue ? now + (uint64_t)cpuHz_ * 3ull : (uint64_t)~0ull;
					}
				}
				Ay_CpuNmi(cpu);
				nextGngIrq_ = now + period;
			}
			return;
		}
		if (hw_->GberetSn()) {
			/* NMI は LD SP,DF60 のあと。塗り中の SP=FFEC へ push すると 7801 に届かない。 */
			const uint64_t now = (uint64_t)cpu->time64();
			const uint64_t period = (uint64_t)cpuHz_ / 480;
			if (period > 0 && now >= nextGngIrq_
				&& (cpu->r.sp & 0xff00u) == 0xdf00u) {
				if (hw_->PeekMem(0xd813) == 0x35 && hw_->PeekMem(0xd814) == 0x78
					&& songCmd_)
					hw_->SetSoundCommand(songCmd_);
				Ay_CpuNmi(cpu);
				if (cpu->r.iff1 && ((now / period) & 7) == 0)
					Ay_CpuIm1Interrupt(cpu);
				nextGngIrq_ = now + period;
			}
			return;
		}
		if (hw_->HigemaruAy()) {
			/* MAME: scanline PROM RST 08 @109、RST 10 @vblank。曲は RST 08 の CALL 5BCB。 */
			const uint64_t now = (uint64_t)cpu->time64();
			const uint64_t period = (uint64_t)cpuHz_ / 60;
			if (period > 0 && now >= nextGngIrq_ && cpu->r.iff1) {
				if (hw_->PeekMem(0xe500) == 0 && songCmd_)
					hw_->SetSoundCommand(songCmd_);
				Ay_CpuRstInterrupt(cpu, 0x08);
				nextGngIrq_ = now + period;
			}
			return;
		}
		if (hw_->MrDoSn()) {
			/* MAME mrdo: vblank irq0_line_hold。EI;JR $ @00AC。
			   5B1D がパターンを RAM へ載せたあと 5A90 が回る。FF 終端で EC74=0 なら
			   メイン CPU の代わりに同じ BGM を再キュー（毎フレームは RST 00）。 */
			const uint64_t now = (uint64_t)cpu->time64();
			const uint64_t period = (uint64_t)cpuHz_ / 60;
			if (period > 0 && now >= nextGngIrq_) {
				unsigned pc = (unsigned)cpu->r.pc;
				if (pc < 8u || pc >= 0x8000u) {
					cpu->r.pc = 0x00acu;
					cpu->r.sp = 0xeb80u;
					pc = 0x00acu;
				}
				if (cpu->r.sp < 0xe000u || cpu->r.sp >= 0xf000u)
					cpu->r.sp = 0xeb80u;
				cpu->r.iff1 = 1;
				cpu->r.iff2 = 1;
				cpu->r.im = 1;
				cpu->irqDelay = 0;
				const int busy = hw_->PeekMem(0xec74) != 0;
				if (songCmd_ && cmdIndex_ && !busy && now >= nextCmdAt_) {
					hw_->SetSoundCommand(songCmd_);
					nextCmdAt_ = now + (uint64_t)cpuHz_ / 4;
				}
				if (pc == 0x00acu || pc == 0x00adu)
					Ay_CpuIm1Interrupt(cpu);
				nextGngIrq_ = now + period;
			}
			return;
		}
		if (hw_->KontestSn()) {
			/* IRQ は RST38 が CALL 3000 を 01A7 へ捨てる。busy-wait プレーヤだけ回す。 */
			return;
		}
		if (hw_->IrqPulsePending()) {
			hw_->TakeIrqPulse();
			Ay_CpuNmi(cpu);
		}
		const uint64_t now = (uint64_t)cpu->time64();
		const uint64_t period = (uint64_t)cpuHz_ / 60;
		HoldIrq0(cpu, now, period);
		return;
	}

	/* Konami Scramble / Time Pilot / GX400: ラッチ → IRQ0（IM1 / RST38）。Scramble は KonamiAyTimer() 経由の AY タイマポート tick も要る。ベクタ入場まで TakeIrqPulse しない — さもなくば EI 遅延（irqDelay）が唯一の端を落とし音楽が始まらない（RAM が空チャネル 8001=1/8000=0 で固まり SILENT）。 */
	if (hw_->board_ == CEMU_AC_BOARD_KONAMI_SCRAMBLE
		|| hw_->board_ == CEMU_AC_BOARD_KONAMI_TIMEPLT
		|| hw_->board_ == CEMU_AC_BOARD_KONAMI_GX400) {
		/* 自己テストが 4000-7FFF 書込を終えたら共有 RAM ハンドシェイクを解放（メイン 68000 不在） */
		if (hw_->board_ == CEMU_AC_BOARD_KONAMI_GX400 && !hw_->Gx400KonamiGt()) {
			const unsigned pc = (unsigned)cpu->r.pc;
			if (pc >= 0x0200u && pc < 0x8000u) {
				if (uint8_t* m = hw_->Mem())
					m[0x7ffc] = 0x04;
			}
		}
		if (hw_->IrqPulsePending()) {
			const unsigned mzpc = (unsigned)cpu->r.pc;
			if (hw_->MegazoneAy() && (cpu->r.im != 1 || mzpc < 0x0270u || mzpc >= 0x0300u)) {
				if (cpu->r.im != 1)
					hw_->TakeIrqPulse();
			} else {
			/* ハードは Z80 が受けるまで 7474/IRQ 線を保持。ForceIm1 は IFF1 が要る（Im1Interrupt と同じ）。 */
			if (hw_->HustlerAy()) {
				/* 01FB タイマ待ちと 0221 の 3-NOP EI 窓。irqDelay が唯一の端を落とす。
				   60Hz 空 IRQ は latch=0 で 4040-4045 を消すので出さない。 */
				cpu->r.iff1 = 1;
				cpu->r.iff2 = 1;
				cpu->r.im = 1;
				cpu->irqDelay = 0;
			}
			if (Ay_CpuIm1Interrupt(cpu))
				hw_->TakeIrqPulse();
			}
		}
		if (hw_->HustlerAy()) {
			const uint64_t now = (uint64_t)cpu->time64();
			const uint64_t period = (uint64_t)cpuHz_ / 60;
			if (period > 0 && now >= nextGngIrq_) {
				if (uint8_t* m = hw_->Mem()) {
					uint8_t cmd = hw_->SoundCommand();
					if (!cmd)
						cmd = m[0x4046];
					if (cmd) {
						m[0x4040] = cmd;
						m[0x4046] = cmd;
						m[0x4041] = 0;
					}
					const unsigned pc = (unsigned)cpu->r.pc;
					if (pc < 0x0100u || pc >= 0x1000u) {
						cpu->r.pc = 0x01fb;
						cpu->r.sp = 0x4400;
						cpu->r.iff1 = 1;
						cpu->r.iff2 = 1;
						cpu->r.im = 1;
					}
				}
				nextGngIrq_ = now + period;
			}
			return;
		}
		const uint64_t now = (uint64_t)cpu->time64();
		const uint64_t period = (uint64_t)cpuHz_ / 60;
		if (hw_->board_ == CEMU_AC_BOARD_KONAMI_GX400) {
			/* MAME gx400: 画面 VBLANK → audiocpu NMI。konamigt は nemesis_common_sound — NMI 線なし。0066 は NOP。 */
			if (!hw_->Gx400KonamiGt() && period > 0 && now >= nextGngIrq_) {
				Ay_CpuNmi(cpu);
				nextGngIrq_ = now + period;
			}
			return;
		}
		/* Scramble: ラッチ IRQ のみ。60Hz 空 IRQ は latch=0 で 0038 が 8000-800B をゼロしてミキサを落とす。
		   Time Pilot: 60Hz IM1 が AY シーケンサを生かす。frogger はタイマ bit3 待ち＋ラッチ IRQ のみ。
		   megazone: VBLANK HOLD_LINE は常時（ラッチパルスで 60Hz を止めない）。 */
		if (hw_->MegazoneAy()) {
			unsigned pc = (unsigned)cpu->r.pc;
			if (pc < 0x0008u || pc >= 0x2000u) {
				/* RST 00 / 未マップ実行。hustler と同じくメインループへ戻す。 */
				if (cpu->r.sp < 0xe000u || cpu->r.sp >= 0xe800u)
					cpu->r.sp = 0xe100;
				cpu->r.pc = 0x0278;
				cpu->r.im = 1;
				cpu->r.iff1 = 1;
				cpu->r.iff2 = 1;
				cpu->irqDelay = 0;
				pc = 0x0278;
			} else if (cpu->r.sp < 0xe000u || cpu->r.sp >= 0xe800u) {
				cpu->r.sp = 0xe100;
			}
			if (uint8_t* m = hw_->Mem()) {
				if (pc >= 0x01bdu && pc <= 0x01f0u) {
					m[0xe00d] = 0x04;
					m[0xe00e] = 0x04;
				}
			}
			/* IM1 直後の 0257 ミキサ中に IRQ すると 0085 が未初期化 RAM で RST 00。
			   0278–02FF のメインループ EI 窓だけ HOLD_LINE。 */
			if (cpu->r.im != 1 || pc < 0x0270u || pc >= 0x0300u) {
				if (hw_->IrqPulsePending() && cpu->r.im != 1)
					hw_->TakeIrqPulse();
				return;
			}
			cpu->r.iff1 = 1;
			cpu->r.iff2 = 1;
			cpu->irqDelay = 0;
			if (period > 0 && now >= nextGngIrq_) {
				Ay_CpuIm1Interrupt(cpu);
				nextGngIrq_ = now + period;
				/* メイン CPU が E010 メールを上げないので 05A0/0471 が止む。
				   hustler の 4040 再アームと同じく、ここでは AY をホストが保持する。 */
				if (CChip* ay = hw_->SoundChip()) {
					const uint16_t per = (songCmd_ & 1u) ? 0x01a8u : 0x015cu;
					ay->Write(0, 7); ay->Write(1, 0x38);
					ay->Write(0, 0); ay->Write(1, (uint8_t)(per & 0xffu));
					ay->Write(0, 1); ay->Write(1, (uint8_t)(per >> 8));
					ay->Write(0, 8); ay->Write(1, 0x0cu);
					ay->Write(0, 2); ay->Write(1, (uint8_t)((per + 0x24u) & 0xffu));
					ay->Write(0, 3); ay->Write(1, (uint8_t)((per + 0x24u) >> 8));
					ay->Write(0, 9); ay->Write(1, 0x0au);
					ay->Write(0, 4); ay->Write(1, (uint8_t)((per + 0x50u) & 0xffu));
					ay->Write(0, 5); ay->Write(1, (uint8_t)((per + 0x50u) >> 8));
					ay->Write(0, 10); ay->Write(1, 0x08u);
				}
			}
			if (hw_->IrqPulsePending()) {
				Ay_CpuIm1Interrupt(cpu);
				hw_->TakeIrqPulse();
			}
			return;
		}
		/* gyruss の 0038 は曲番号を入れて 6005 を消す。60Hz だと毎フレーム頭に戻る。
		   ラッチ書込の 1 回だけ（Time Pilot の周期 IM1 は残す）。
		   Stage Clear / Perfect は短いファンファーレ。同じコマンドを周期で戻す。 */
		if (hw_->board_ == CEMU_AC_BOARD_KONAMI_TIMEPLT && hw_->VsIoKind() == 2) {
			const uint8_t c = hw_->SoundCommand();
			uint64_t again = 0;
			if (c == 0x29u) again = (uint64_t)cpuHz_ * 10ull;
			else if (c == 0x2au) again = (uint64_t)cpuHz_ * 8ull;
			if (again) {
				static uint8_t gyCmd = 0;
				static uint64_t gyRe = 0;
				if (c != gyCmd || now < gyRe) {
					gyCmd = c;
					gyRe = now;
				} else if (now - gyRe >= again) {
					hw_->SetSoundCommand(c);
					gyRe = now;
				}
			}
			return;
		}
		if (hw_->board_ == CEMU_AC_BOARD_KONAMI_TIMEPLT && !hw_->IrqPulsePending())
			HoldIrq0(cpu, now, period);
		return;
	}

	/* Konami K007232 期（scontra/crimfght/twin16）: ラッチ → IRQ0。YM2151 タイマがシーケンサ時基（DD2/Taito OPM と同じ）。 */
	if (hw_->board_ == CEMU_AC_BOARD_KONAMI_K7232) {
		if (hw_->HexionMap()) {
			/* 音楽 tick は NMI CALL 03E2（A000!=0 → 6241 → AFCF）。
			   vblank IM1 は 046E ゲーム位相を進め 5DDE が曲を止めるのでプローブでは撃たない。 */
			const uint64_t now = (uint64_t)cpu->time64();
			const uint64_t period = (uint64_t)cpuHz_ / 60;
			if (period > 0 && now >= nextGngIrq_) {
				Ay_CpuNmi(cpu);
				nextGngIrq_ = now + period;
			}
			if (hw_->IrqPulsePending())
				hw_->TakeIrqPulse();
			return;
		}
		/* combatsc: ホスト sh_irqtrigger → IRQ0。YM2203 タイマ B は poll（IRQ 線なし）。
		   ajax: YM2151 irq は未配線。ホスト ls138 → IRQ0。余分な ForceIm1 は 0038 を嵐にする。 */
		if (hw_->CombatscYm() || hw_->KonamiK7232Map() == 4
			|| hw_->KonamiK7232Map() == 6) {
			if (hw_->IrqPulsePending()) {
				if (Ay_CpuIm1Interrupt(cpu))
					hw_->TakeIrqPulse();
			}
			return;
		}
		/* chqflag: soundlatch2 → IRQ0、YM2151 irq → NMI。NMI は周期で1発（線レベルで嵐にしない）。 */
		if (hw_->KonamiK7232Map() == 5) {
			if (hw_->IrqPulsePending()) {
				if (Ay_CpuIm1Interrupt(cpu))
					hw_->TakeIrqPulse();
			}
			if (chip) {
				const int st = (chip->ReadStatus() & 0x03) != 0;
				if (chip->Irq() || st) {
					const uint64_t now = (uint64_t)cpu->time64();
					const uint64_t period = (uint64_t)cpuHz_ / 250;
					if (period > 0 && now >= nextGngIrq_) {
						Ay_CpuNmi(cpu);
						nextGngIrq_ = now + period;
					}
				}
			}
			return;
		}
		/* Devastators / garuka（MAME mainevt.cpp）: YM2151 irq は配線されない。シーケンサは $04F4 で Timer B を poll。Map0 の ForceIm1-on-status は $0038 を嵐にし CALL $007B を飢える。 */
		const int devstors = (hw_->PeekMem(0) == 0xf3u
			&& hw_->PeekMem(1) == 0x3eu && hw_->PeekMem(5) == 0xe0u);
		if (hw_->IrqPulsePending()) {
			if (Ay_CpuIm1Interrupt(cpu))
				hw_->TakeIrqPulse();
		}
		if (devstors)
			return;
		if (chip) {
			const int st = (chip->ReadStatus() & 0x03) != 0;
			const int pend = chip->Irq() || st;
			if (pend) {
				const uint64_t now = (uint64_t)cpu->time64();
				const uint64_t period = (uint64_t)cpuHz_ / 250;
				if (period > 0 && now >= nextGngIrq_) {
					if (cpu->r.iff1)
						Ay_CpuIm1Interrupt(cpu);
					else if (hw_->KonamiK7232Map() != 1)
						/* map0（scontra）/ map2（gradius3）: EI;DI 窓は ForceIm1 が要る。map1（aliens/crimfght）: ForceIm1 → FLAT */
						Ay_CpuIm1Interrupt(cpu);
					nextGngIrq_ = now + period;
				}
			}
		}
		return;
	}

	/* Alpha 68K-II: 周期 NMI @ 約 7614 Hz（MAME sound_nmi）、YM2203 ポート A でゲート。ラッチは NMI/メインループから IN 00 で poll。Ay_CpuNmi は常に 0066 再入。本物 Z80 NMI ラッチは RETN まで入れ子しない。ハンドラ中 787 サイクル毎の再パルスがスタックを壊した（dumps=1）。フェッチの ED45/ED4D でロック解放。
	   mmpanic: ラッチ NMI + vblank IRQ0。7614 Hz YM ゲートは使わない。 */
	if (hw_->board_ == CEMU_AC_BOARD_ALPHA68K2) {
		if (hw_->VsIoKind() == 1) {
			if (hw_->IrqPulsePending()) {
				hw_->TakeIrqPulse();
				Ay_CpuNmi(cpu);
			}
			const uint64_t now = (uint64_t)cpu->time64();
			const uint64_t period = (uint64_t)cpuHz_ / 60;
			if (period > 0 && now >= nextGngIrq_ && cpu->r.iff1) {
				Ay_CpuIm1Interrupt(cpu);
				nextGngIrq_ = now + period;
			}
			return;
		}
		const uint16_t pc = (uint16_t)cpu->r.pc;
		uint8_t* mem = cpu->get_mem();
		if (mem && mem[pc] == 0xedu
			&& (mem[(uint16_t)(pc + 1)] == 0x45u || mem[(uint16_t)(pc + 1)] == 0x4du)) {
			alphaNmiBusy_ = 0;
			return; /* 次パルス前に RETN を終える */
		}
		const uint64_t now = (uint64_t)cpu->time64();
		const uint64_t period = (uint64_t)cpuHz_ / 7614;
		if (period > 0 && now >= nextGngIrq_ && hw_->AlphaNmiMask()
			&& !alphaNmiBusy_ && pc != 0x0066u) {
			Ay_CpuNmi(cpu);
			alphaNmiBusy_ = 1;
			nextGngIrq_ = now + period;
		}
		return;
	}

	/* Haunted Castle: EI;DI poll @03CE + IRQ0。ISR は RET 終わり（iff クリアのまま）。ラッチは 0038 外で ForceIm1 が 1 回要る。空 IRQ は 01BE 経由で音楽を進める。YM3812→NMI は RETN — OPL IRQ 線は無視（NMI を嵐にしない）。
	   spy: ラッチ poll、YM3812 IRQ→NMI。 */
	if (hw_->board_ == CEMU_AC_BOARD_KONAMI_HCASTLE) {
		if (hw_->HcastleSpyMap()) {
			/* 3FC0 HOLD_LINE → IRQ0（0038→00AC が D000 を読む）。YM3812 → NMI。
			   NMI は C000 の Timer A bit6 を見るので Ack しない。 */
			const uint16_t pc = (uint16_t)cpu->r.pc;
			const int inIsr = (pc >= 0x0038 && pc < 0x00a0) ? 1 : 0;
			if (hw_->IrqPulsePending() && !inIsr) {
				if (Ay_CpuIm1Interrupt(cpu))
					hw_->TakeIrqPulse();
			}
			if (chip && chip->Irq()) {
				if (!k054539TimerState_)
					Ay_CpuNmi(cpu);
				k054539TimerState_ = 1;
			} else {
				k054539TimerState_ = 0;
			}
			return;
		}
		const uint16_t pc = (uint16_t)cpu->r.pc;
		const int inIsr = (pc >= 0x0038 && pc < 0x00a0) ? 1 : 0;
		if (hw_->IrqPulsePending() && !inIsr) {
			if (Ay_CpuIm1Interrupt(cpu))
				hw_->TakeIrqPulse();
		}
		if (chip && chip->Irq())
			chip->AckIrq();
		const uint64_t now = (uint64_t)cpu->time64();
		const uint64_t period = (uint64_t)cpuHz_ / 250;
		if (period > 0 && now >= nextGngIrq_ && !hw_->IrqPulsePending() && !inIsr) {
			if (cpu->r.iff1)
				Ay_CpuIm1Interrupt(cpu);
			nextGngIrq_ = now + period;
		}
		return;
	}

	/* Raizing / Eighting。mahoudai は割り込みを許可しない — Z80 は YM2151 Timer A フラグでスピンし共有 RAM メールボックスを poll — type 1 に届けるものはない。 */
	if (hw_->board_ == CEMU_AC_BOARD_RAIZING) {
		const int type = hw_->RaizingType();
		if (type == 2) {
			/* generic_latch_8 の separate_acknowledge は E00C 書込まで IRQ0 を保持。パルスではなく未読の間再アサート。 */
			if (hw_->RaizingLatchPending() && cpu->r.iff1 && cpu->r.im == 1)
				Ay_CpuIm1Interrupt(cpu);
		} else if (type >= 3) {
			if (hw_->RaizingNmiPending()) {
				hw_->ClearRaizingNmi();
				Ay_CpuNmi(cpu);
			}
			/* MAME bbakraid_snd_interrupt: 32MHz/6/12000 ≈ 444 Hz 周期 IRQ0。メインループがその tick を数えるので、無いとコマンド着地後もシーケンサが進まない。 */
			if (type == 4) {
				const uint64_t now = (uint64_t)cpu->time64();
				const uint64_t period = (uint64_t)cpuHz_ / 444;
				if (period > 0 && now >= nextGngIrq_) {
					if (cpu->r.iff1 && cpu->r.im == 1)
						Ay_CpuIm1Interrupt(cpu);
					nextGngIrq_ = now + period;
				}
			}
		}
		return;
	}

	/* Technos DD2 / Tecmo16: soundlatch → NMI。YM2151 タイマ IRQ が BGM を駆動 */
	if (hw_->board_ == CEMU_AC_BOARD_TECHNOS_DDRAGON2
		|| hw_->board_ == CEMU_AC_BOARD_TECMO16) {
		if (hw_->IrqPulsePending()) {
			int nmiOk = 1;
			if (hw_->board_ == CEMU_AC_BOARD_TECHNOS_DDRAGON2
				&& hw_->SnkMapKind() == 3) {
				/* ultraman: D000 bit0 が NMI 許可。ブート CALL 0914 の前はマスク */
				nmiOk = (hw_->PeekMem(0xd000) & 1u) ? 1 : 0;
			}
			if (nmiOk) {
				if (hw_->board_ == CEMU_AC_BOARD_TECMO16 && hw_->TecmoOpl() == 11) {
					/* Dooyong: ラッチは F800 poll。NMI 0066 はブート途中の YM 初期化。 */
					hw_->TakeIrqPulse();
				} else if (hw_->board_ == CEMU_AC_BOARD_TECMO16 && hw_->TecmoOpl() == 12) {
					/* powerins: ラッチは E000 poll。NMI 無し。 */
					hw_->TakeIrqPulse();
				} else if (hw_->board_ == CEMU_AC_BOARD_TECMO16 && hw_->TecmoOpl() == 13) {
					/* nslasher: ラッチと YM は IRQ0 merger。NMI 0066 はコードではない。 */
					hw_->TakeIrqPulse();
					if (cpu->r.iff1 && cpu->r.im == 1)
						Ay_CpuIm1Interrupt(cpu);
				} else {
					hw_->TakeIrqPulse();
					Ay_CpuNmi(cpu);
				}
			}
		}
		if (chip) {
			const int st = (chip->ReadStatus() & 0x03) != 0;
			const int pend = chip->Irq() || st;
			if (pend && cpu->r.iff1 && cpu->r.im == 1) {
				if (Ay_CpuIm1Interrupt(cpu)) {
					if (chip->Irq())
						chip->AckIrq();
				}
			}
		}
		if (CChip* chip2 = hw_->Chip2()) {
			const int st2 = (chip2->ReadStatus() & 0x03) != 0;
			const int pend2 = chip2->Irq() || st2;
			if (pend2 && cpu->r.iff1 && cpu->r.im == 1) {
				if (Ay_CpuIm1Interrupt(cpu)) {
					if (chip2->Irq())
						chip2->AckIrq();
				}
			}
		}
		if (hw_->board_ == CEMU_AC_BOARD_TECMO16 && hw_->TecmoOpl() == 13
			&& hw_->SoundCmdPending() && cpu->r.iff1 && cpu->r.im == 1)
			Ay_CpuIm1Interrupt(cpu);
		/* tecmo16 YM2151: ブート 00A4 は EI;JR-2。曲は 0038 がキューを進める。fmgen タイマ IRQ が立たないと 8 書込で止まる。
		   backfirt（opl==2、ブートを 00F3 へパッチ）は silkworm と違い Irq() が上がらず RST38 が動かない。 */
		if (hw_->board_ == CEMU_AC_BOARD_TECMO16
			&& (hw_->TecmoOpl() == 0
				|| (hw_->TecmoOpl() == 2 && hw_->PeekMem(0x000b) == 0xf3))
			&& cpu->r.iff1 && cpu->r.im == 1) {
			const uint64_t now = (uint64_t)cpu->time64();
			const uint64_t period = (uint64_t)cpuHz_ / 250;
			if (period > 0 && now >= nextGngIrq_) {
				Ay_CpuIm1Interrupt(cpu);
				nextGngIrq_ = now + period;
			}
		}
		/* Cave: ラッチ 0 の NMI がメインループ待ちフラグ（sailormn D897 / agallet DA3A）を加算。カタログ曲 NMI は enqueue のみ。
		   metmqstr は E000 タイマティックなので空 NMI は不要（スロットへ 0,0 を書くだけ）。 */
		if (hw_->TecmoOpl() == 5 && cpu->r.iff1 && !hw_->IrqPulsePending()) {
			const uint64_t now = (uint64_t)cpu->time64();
			const uint64_t period = (uint64_t)cpuHz_ / 60;
			if (period > 0 && now >= nextGngIrq_) {
				nextGngIrq_ = now + period;
				hw_->CaveEmptyLatch();
				Ay_CpuNmi(cpu);
			}
		}
		return;
	}

	/* Taito flstory: soundlatch → NMI（DA00 許可でゲート）。AY にタイマ IRQ は無い — ソフト 60Hz IM1。MSM5232 メロディは Render で進む。 */
	if (hw_->board_ == CEMU_AC_BOARD_FLSTORY) {
		if (hw_->IrqPulsePending() && hw_->FlstoryNmiEn()) {
			hw_->TakeIrqPulse();
			Ay_CpuNmi(cpu);
		}
		/* RST38 が NMI リングをドレインし MSM を tick。メインループは EI;NOP;NOP;DI — IFF1 クリア中に 60Hz 期限を進めると全 vblank を飛ばす。EI 窓が取るまで要求を保持。 */
		const uint64_t now = (uint64_t)cpu->time64();
		const uint64_t period = (uint64_t)cpuHz_ / (hw_->NycaptorMap() ? 122 : 60);
		if (period > 0 && now >= nextGngIrq_
			&& cpu->r.iff1 && cpu->r.im == 1) {
			if (Ay_CpuIm1Interrupt(cpu))
				nextGngIrq_ = now + period;
		}
		return;
	}

	/* Nichibutsu terracre / armedf-terraf: 周期 IRQ0 @ XTAL/4/512 → 7812.5 Hz */
	if (hw_->board_ == CEMU_AC_BOARD_TERRACRE) {
		if (hw_->TerracreMap() >= 3 && hw_->TerracreMap() <= 5) {
			/* MAME argus: YM2203 irq_handler → audiocpu IRQ0。ラッチは poll。 */
			if (chip && chip->Irq() && cpu->r.iff1) {
				if (Ay_CpuIm1Interrupt(cpu))
					chip->AckIrq();
			}
			return;
		}
		if (hw_->IrqPulsePending()) {
			if (Ay_CpuIm1Interrupt(cpu))
				hw_->TakeIrqPulse();
		}
		const uint64_t now = (uint64_t)cpu->time64();
		const uint64_t period = (uint64_t)cpuHz_ / 7812;
		HoldIrq0(cpu, now, period);
		return;
	}

	/* UPL robokid: ラッチ → IRQ0。YM2203 タイマ IRQ もシーケンサを駆動 */
	if (hw_->board_ == CEMU_AC_BOARD_ROBOKID) {
		if (hw_->RobokidMitchellMap()) {
			/* MAME mitchell_irq: scanline 0 と 240 で IRQ0。port5 bit0 が irq_source。 */
			const uint64_t now = (uint64_t)cpu->time64();
			const uint64_t period = (uint64_t)cpuHz_ / 120;
			if (period > 0 && now >= nextGngIrq_) {
				hw_->MitchellToggleIrqSource();
				irq0Hold_ = 1;
				nextGngIrq_ += period * ((now - nextGngIrq_) / period + 1);
			}
			if (irq0Hold_ && Ay_CpuIm1Interrupt(cpu))
				irq0Hold_ = 0;
			return;
		}
		if (hw_->RobokidEmpcityMap()) {
			/* MAME stfight: irq0_line_hold @ 120 Hz。ラッチは poll。YM irq 未接続。 */
			const uint64_t now = (uint64_t)cpu->time64();
			const uint64_t period = (uint64_t)cpuHz_ / 120;
			HoldIrq0(cpu, now, period);
			return;
		}
		if (hw_->RobokidAirbustrMap() || hw_->RobokidDjboyMap() || hw_->RobokidBlazeonMap()
			|| hw_->RobokidHvyunitMap() || hw_->RobokidNmg5Map() || hw_->RobokidPclubysMap()
			|| hw_->RobokidDeniamMap()) {
			if (hw_->IrqPulsePending()) {
				hw_->TakeIrqPulse();
				Ay_CpuNmi(cpu);
			}
			if (chip && chip->Irq() && cpu->r.iff1 && cpu->r.im == 1) {
				if (Ay_CpuIm1Interrupt(cpu))
					chip->AckIrq();
			}
			return;
		}
		if (hw_->IrqPulsePending()) {
			if (Ay_CpuIm1Interrupt(cpu))
				hw_->TakeIrqPulse();
		}
		if (chip && chip->Irq() && cpu->r.iff1 && cpu->r.im == 1) {
			if (Ay_CpuIm1Interrupt(cpu))
				chip->AckIrq();
		}
		return;
	}

	/* Konami battlantis: ホスト IRQ0 + YM3812×2 タイマ IRQ */
	if (hw_->board_ == CEMU_AC_BOARD_BATTLANTIS) {
		if (hw_->IrqPulsePending()) {
			if (Ay_CpuIm1Interrupt(cpu))
				hw_->TakeIrqPulse();
		}
		if (chip && chip->Irq() && cpu->r.iff1 && cpu->r.im == 1) {
			if (Ay_CpuIm1Interrupt(cpu))
				chip->AckIrq();
		}
		return;
	}

	/* Konami K053260 期: ラッチ → IRQ0（sound_irqtrigger）。SH1→NMI が FA00/HALT サンプル待ちを起こす（Simpsons/Punk Shot/Escape Kids）。EI 時は YM2151 タイマ IRQ も食わせる。ROM 走査中（parodius）は IRQ を抑止。
	   glfgreat: TIM2 500 Hz HOLD_LINE。YM 無し。rollerg: YM3812 は IRQ に繋がず、SH1 NMI + 68K IRQ0。 */
	if (hw_->board_ == CEMU_AC_BOARD_KONAMI_PCM && hw_->PcmKind() == 3) {
		const unsigned pc = (unsigned)cpu->r.pc;
		const int romScan = (pc >= 0x06c0u && pc < 0x06f0u) ? 1 : 0;
		uint8_t* mem = hw_->Mem();
		if (hw_->KonamiSh1NmiArm() && mem && mem[pc] == 0x76) {
			hw_->ClearKonamiSh1NmiArm();
			Ay_CpuNmi(cpu);
		}
		if (hw_->KonamiGlfMap()) {
			if (hw_->IrqPulsePending() && cpu->r.iff1) {
				if (Ay_CpuIm1Interrupt(cpu))
					hw_->TakeIrqPulse();
			}
			const uint64_t now = (uint64_t)cpu->time64();
			const uint64_t period = (uint64_t)cpuHz_ / 500;
			if (period > 0 && now >= nextGngIrq_ && cpu->r.iff1) {
				Ay_CpuIm1Interrupt(cpu);
				nextGngIrq_ = now + period;
			}
			return;
		}
		if (hw_->KonamiRollergMap()) {
			if (!romScan && hw_->IrqPulsePending()) {
				if (cpu->r.iff1 && Ay_CpuIm1Interrupt(cpu))
					hw_->TakeIrqPulse();
			}
			return;
		}
		if (!romScan && hw_->IrqPulsePending()) {
			if (cpu->r.iff1 && Ay_CpuIm1Interrupt(cpu))
				hw_->TakeIrqPulse();
		}
		if (!romScan && chip) {
			const int st = (chip->ReadStatus() & 0x03) != 0;
			const int pend = chip->Irq() || st;
			if (pend && cpu->r.iff1) {
				const uint64_t now = (uint64_t)cpu->time64();
				const uint64_t period = (uint64_t)cpuHz_ / 250;
				if (period > 0 && now >= nextGngIrq_) {
					Ay_CpuIm1Interrupt(cpu);
					nextGngIrq_ = now + period;
				}
			}
		}
		return;
	}

	/* mystwarr.cpp / xexex 系 K054539 基板: 音源 Z80 は割り込みオフで RAM フラグ（*NMI* ハンドラが立てる）を BIT 0,(HL) / JP Z。MAME の k054539_nmi_gen がその NMI を sound_ctrl bit4 ゲートの K054539 タイマから駆動。マスク可能 IM1 IRQ を食わせるとそのループでデッドロック。 */
	if (hw_->board_ == CEMU_AC_BOARD_KONAMI_PCM && hw_->PcmKind() == 4) {
		CChip* pcm = hw_->PcmChip();
		if (hw_->IrqPulsePending() && cpu->r.iff1) {
			if (Ay_CpuIm1Interrupt(cpu))
				hw_->TakeIrqPulse();
		}
		if (pcm && !hw_->KonamiXmenMap()) {
			/* タイマ出力は矩形波。立ち上がり端だけ NMI。xmen は k054539.timer_handler 無し — 68K HOLD_LINE → IRQ0。 */
			const int t = pcm->Irq() ? 1 : 0;
			if (t && !k054539TimerState_)
				Ay_CpuNmi(cpu);
			k054539TimerState_ = t;
			/* mystwarr 族（JP $0086/$0088/$008A）は待ちループへ入る時点で 22f=0x01。
			   bit5 が無いのでチップ Irq は立たない。F800 bit4 のあと NMI が (D015)/(D095) を立て、
			   そこを抜けないと曲コマンドを読まない。周期は MAME の reg 227 式。bit5 が立つ基板は上に任せる。 */
			if (!t && (hw_->KonamiSoundCtrl() & 0x10)
				&& hw_->PeekMem(0) == 0xf3 && hw_->PeekMem(1) == 0xed
				&& hw_->PeekMem(2) == 0x56 && hw_->PeekMem(3) == 0xc3) {
				const uint8_t tgt = hw_->PeekMem(4);
				if (tgt == 0x86u || tgt == 0x88u || tgt == 0x8au) {
					const unsigned pc = (unsigned)cpu->r.pc;
					if (pc < 0x66u || pc >= 0xa0u) {
						const unsigned n = CEmuChipK054539PeekReg(pcm, 0x227);
						const uint64_t chipCyc = (384ull * 14400ull) / (2ull * (38u + n));
						uint64_t period = (cpuHz_ > 0)
							? chipCyc * (uint64_t)cpuHz_ / 18432000ull : 0;
						if (period < 64ull) period = 64ull;
						const uint64_t now = (uint64_t)cpu->time64();
						static uint64_t sMwNmiAt;
						if (now >= sMwNmiAt) {
							Ay_CpuNmi(cpu);
							sMwNmiAt = now + period;
						}
					}
				}
			}
		}
		return;
	}

	/* pending ラッチ → NMI（System16A / After Burner）または IM1 IRQ（System16B / CPS1 / OutRun）。IFF1 が立つまで IM1 線を保持 — DI 下で ForceIm1 しない。After Burner ラッチは NMI+RETN。 */
	if (hw_->board_ == CEMU_AC_BOARD_SYS32) {
		hw_->Sys32TickYmIrq();
		if (hw_->IrqPulsePending()) {
			hw_->TakeIrqPulse();
			if (hw_->PeekMem(0x66) == 0xED && hw_->PeekMem(0x67) == 0x45)
				Ay_CpuNmi(cpu);
		}
		/* IM2 は I テーブルがデータ領域のタイトル（f1en $0100）を壊す。
		   system_multi は IM1 RST38。YM は status poll（arabfgt/ga2）。
		   slipstrm だけ I=1F のベクタ 0（0158 が E200 を進める）を通す。 */
		if (hw_->Sys32IrqPending() && cpu->r.iff1 && cpu->r.im == 1)
			Ay_CpuIm1Interrupt(cpu);
		else if (hw_->Sys32IrqPending() && cpu->r.iff1 && cpu->r.im == 2
			&& hw_->PeekMem(0) == 0xF3 && hw_->PeekMem(1) == 0xED
			&& hw_->PeekMem(2) == 0x5E && hw_->PeekMem(7) == 0x1F)
			Ay_CpuIm2Interrupt(cpu, hw_->Sys32IrqVector());
		return;
	}
	/* Cyber Tank: ラッチは IRQ0（0038）。NMI ベクタは 0。YM タイマも IM1。 */
	if (hw_->board_ == CEMU_AC_BOARD_SNK_OPL
		&& hw_->PeekMem(0) == 0xF3 && hw_->PeekMem(1) == 0xED
		&& hw_->PeekMem(2) == 0x56 && hw_->PeekMem(5) == 0xA0
		&& hw_->PeekMem(8) == 0x80) {
		if (hw_->IrqPulsePending() && cpu->r.iff1) {
			hw_->TakeIrqPulse();
			Ay_CpuIm1Interrupt(cpu);
		}
		if (!hw_->IrqPulsePending() && chip && chip->Irq() && cpu->r.iff1) {
			if (Ay_CpuIm1Interrupt(cpu))
				chip->AckIrq();
		}
		return;
	}
	/* smgp: 00C0 は (F81E)!=0 までスピン。NMI はブートの EXX 前に消費されると F81E が立たず、
	   立っても 1 周でまたスピンに戻る。メインループが時基なので、注入後は 60Hz で F81E を立て直す。 */
	if (booted_ && hw_->AburnerSmgpMap()
		&& hw_->PeekMem(0) == 0xf3 && hw_->PeekMem(1) == 0xed
		&& hw_->PeekMem(2) == 0x56 && hw_->PeekMem(3) == 0x31) {
		const unsigned pc = (unsigned)cpu->r.pc;
		uint8_t* m = hw_->Mem();
		if (m && pc >= 0x00c0u && pc <= 0x00c5u && m[0xf81e] == 0) {
			const uint64_t now = (uint64_t)cpu->time64();
			static uint64_t sSmgpRel;
			static uint64_t sSmgpPrev;
			static uint8_t sSmgpSent;
			/* 期限の未来時刻と比較すると毎周リセットされる。巻き戻しだけ見る。 */
			if (now < sSmgpPrev) {
				sSmgpRel = 0;
				sSmgpSent = 0;
			}
			sSmgpPrev = now;
			const uint64_t period = (cpuHz_ > 0) ? (uint64_t)cpuHz_ / 60ull : 0;
			if (period > 0 && now >= sSmgpRel) {
				/* 起動初期化が F800 を消すことがある。スピンに入ってから 1 回だけ積み直す。
				   F810 は触らない（00C0 が毎周同じ曲を積み直す）。 */
				uint8_t cmd = hw_->SoundCommand();
				/* カタログ 0x00 は操作注記。アドバタイズ（0x81）を鳴らす。 */
				if (cmd == 0) {
					cmd = 0x81;
					if (sSmgpSent != cmd) {
						m[0xf800] = cmd;
						sSmgpSent = cmd;
					}
				}
				if (sSmgpSent != cmd && cmd >= 0x80u && m[0xf800] == 0x80u) {
					m[0xf800] = cmd;
					sSmgpSent = cmd;
				}
				m[0xf81e] = 0x80;
				sSmgpRel = now + period;
			}
		}
	}
	if (hw_->IrqPulsePending()) {
		if (hw_->AburnerSmgpMap()) {
			/* 上の周期解放が F810/F81E を書く。NMI は代替レジスタを壊し得るので取らない。 */
			hw_->TakeIrqPulse();
		} else if (hw_->board_ == CEMU_AC_BOARD_SYS16A
			|| hw_->board_ == CEMU_AC_BOARD_ABURNER
			|| hw_->board_ == CEMU_AC_BOARD_HANGON
			|| (hw_->board_ == CEMU_AC_BOARD_SYS18 && !hw_->NewufoMap())
			|| hw_->board_ == CEMU_AC_BOARD_SYS24
			|| hw_->board_ == CEMU_AC_BOARD_VSYSTEM
			|| (hw_->board_ == CEMU_AC_BOARD_SNK_OPL && (hw_->SnkMapKind() == 0 || hw_->SnkMapKind() == 3))) {
			/* tail2nos の NMI は 7C00 リングへ書く。RAM クリア前に取ると曲が消える。EI 後まで待つ。 */
			if (hw_->board_ == CEMU_AC_BOARD_VSYSTEM
				&& (hw_->VsIoKind() == 8 || hw_->VsIoKind() == 9) && !cpu->r.iff1)
				;
			else {
				hw_->TakeIrqPulse();
				Ay_CpuNmi(cpu);
			}
		} else if (cpu->r.iff1) {
			hw_->TakeIrqPulse();
			Ay_CpuIm1Interrupt(cpu);
		}
		/* さもなくば: レベルは EI まで pending（Sys16B/CPS1/OutRun 等） */
	}

	/* YM2151 タイマ IRQ — CPS1。初期 Capcom（ghouls/dynwar 等 idle EI;JR-3 @0009）と version-5（megaman/sfzch: LD SP,D800）は Ack 後も上昇端無しでタイマフラグが sticky — それらの系統だけ status から再武装。新しい CPS1（cawing/ffight）は EI 前にフラグをクリア。一括レベルトリガは RETI 後に再入しスタックが爆発。 */
	if (hw_->board_ == CEMU_AC_BOARD_CPS1
		&& !hw_->IrqPulsePending()
		&& chip
		&& cpu->r.iff1 && cpu->r.im == 1) {
		const int earlyCps = hw_->PeekMem(0x0009) == 0xfb
			&& hw_->PeekMem(0x000a) == 0x18
			&& hw_->PeekMem(0x000b) == 0xfd;
		const int cpsVer5 = hw_->PeekMem(0x0003) == 0x31
			&& hw_->PeekMem(0x0004) == 0x00
			&& hw_->PeekMem(0x0005) == 0xd8;
		const int ymPend = chip->Irq()
			|| ((earlyCps || cpsVer5) && ((chip->ReadStatus() & 0x03) != 0));
		if (ymPend && (!irqPaceLive_ || irqPaceDue_ > 0)
			&& Ay_CpuIm1Interrupt(cpu)) {
			chip->AckIrq();
			if (irqPaceLive_ && irqPaceDue_ > 0)
				irqPaceDue_--;
		}
	}
	if (hw_->board_ == CEMU_AC_BOARD_HANGON
		&& !hw_->IrqPulsePending()
		&& chip && chip->Irq()
		&& cpu->r.iff1 && cpu->r.im == 1) {
		if (Ay_CpuIm1Interrupt(cpu))
			chip->AckIrq();
	}
	if (hw_->NewufoMap()) {
		/* MAME segaufo: YM3438 irq → IRQ0。PIT も時基だが、60Hz IM1 で CALL 4000 が回れば足りる。 */
		const uint64_t now = (uint64_t)cpu->time64();
		const uint64_t period = (uint64_t)cpuHz_ / 60;
		int fire = 0;
		if (chip && (chip->Irq() || (chip->ReadStatus() & 0x03)))
			fire = 1;
		if (period > 0 && now >= nextGngIrq_) {
			fire = 1;
			nextGngIrq_ = now + period;
		}
		if (fire && cpu->r.iff1 && cpu->r.im == 1) {
			if (Ay_CpuIm1Interrupt(cpu) && chip && chip->Irq())
				chip->AckIrq();
		}
		if (hw_->IrqPulsePending())
			hw_->TakeIrqPulse();
		return;
	}
	/* System16B / OutRun: YM2151 タイマは LEVEL IRQ。IFF1 中だけ届ける（EI;NOP;DI を捕捉）。成功 take をレート制限し、sticky status が RETI 後毎命令で再入しないように。DI 中に周期を進めない — EI 窓を飛ばし goldnaxe が SILENT。Sys16A shinobi は 0038 を空にし YM status を poll（IN A,(01);BIT0）— そこで IM1 を撃たない。
	   smgp の 0038 は CALL 0A38（YM 全初期化）のあと JP 0100。タイマ IRQ を渡すと演奏を毎回消す。時基はメインループの F81E 解放。 */
	if ((hw_->board_ == CEMU_AC_BOARD_SYS16B
			|| hw_->board_ == CEMU_AC_BOARD_OUTRUN)
		&& !hw_->IrqPulsePending()
		&& chip) {
		const int st = (chip->ReadStatus() & 0x03) != 0;
		const int pend = chip->Irq() || st;
		if (pend && cpu->r.iff1 && cpu->r.im == 1) {
			const uint64_t now = (uint64_t)cpu->time64();
			const uint64_t period = (uint64_t)cpuHz_ / 250;
			if (period == 0 || now >= nextGngIrq_) {
				if (Ay_CpuIm1Interrupt(cpu)) {
					if (chip->Irq())
						chip->AckIrq();
					if (period > 0)
						nextGngIrq_ = now + period;
				}
			}
		}
	}
	/* V-System: MAME は ymsnd.irq_handler() を Z80 IRQ 線へ。YM2610 タイマがシーケンサ唯一の時基 — soundlatch NMI は曲番号をキューするだけ。これが無いとドライバはブートし両タイマを組んで全キーオフのまま永久アイドル。ここで AckIrq しない（NeoGeo と同じ）: aerofgt の ISR は Timer B（status bit1）vs Timer A を分岐し、Timer A 経路だけが 7804 の音楽 tick を加算。B 経路が bit1 だけ消したあとのレベル再入が要る（pending A が走る）。AckIrq がソフト線を早く落としオープニング後シーケンサが固まった。 */
	if (hw_->board_ == CEMU_AC_BOARD_VSYSTEM
		&& !hw_->IrqPulsePending()
		&& chip && chip->Irq()
		&& cpu->r.iff1 && cpu->r.im == 1) {
		Ay_CpuIm1Interrupt(cpu);
	}
	/* Gunbird メインループは Timer B の ISR が $8001 に $2F を格納したあとだけ CALL $0B25（FM tick）。IM1 経路が Timer A（status bit0）を取り続けるとシーケンサが進まない — $00A8 のように Timer B を poke + ack。 */
	if (hw_->board_ == CEMU_AC_BOARD_VSYSTEM && hw_->VsIoKind() == 3 && chip) {
		if ((chip->ReadStatus() & 0x02) != 0) {
			if (uint8_t* m = hw_->Mem()) {
				if (m[0x8001] == 0)
					m[0x8001] = 0x2f;
			}
			chip->Write(0, 0x27);
			chip->Write(1, 0x2f);
		}
	}
	/* Toaplan1: YM3812 タイマ IRQ がシーケンサ時基（共有 RAM メールボックスに NMI 無し）。ISR @0038 は status bit6（Timer A）を poll してから音楽＋コマンド poll。Open ブート後に Timer-A をソフトパルスし、init 途中の EI が共有 RAM 準備前に音楽 ISR へ再入しないようにする。 */
	if (hw_->board_ == CEMU_AC_BOARD_TOAPLAN1 && hw_->SlapfghtAy()) {
		/* MAME slapfght: ゲート付き周期 NMI（tigerh 360Hz、alcon/getstar 180）。RST 38 は未使用（LD A,(IX+0)）— YM3812 IM1 を撃たない。 */
		if (hw_->FlstoryNmiEn()) {
			const uint64_t now = (uint64_t)cpu->time64();
			unsigned hz = 180u;
			if (hw_->PerfrmanAy())
				hz = 240u;
			else if (hw_->ToaplanYmPort())
				hz = 360u;
			const uint64_t period = (uint64_t)cpuHz_ / hz;
			if (period > 0 && now >= nextGngIrq_) {
				Ay_CpuNmi(cpu);
				nextGngIrq_ = now + period;
			}
		}
	} else if (hw_->board_ == CEMU_AC_BOARD_TOAPLAN1 && hw_->ToaplanKaneko()) {
		if (hw_->IrqPulsePending()) {
			hw_->TakeIrqPulse();
			Ay_CpuNmi(cpu);
		}
		if (chip) {
			const int st = (chip->ReadStatus() & 0x03) != 0;
			const int pend = chip->Irq() || st;
			if (pend && cpu->r.iff1 && cpu->r.im == 1) {
				if (Ay_CpuIm1Interrupt(cpu)) {
					if (chip->Irq())
						chip->AckIrq();
				}
			}
		}
	} else if (hw_->board_ == CEMU_AC_BOARD_TOAPLAN1) {
		const uint64_t now = (uint64_t)cpu->time64();
		const uint64_t period = (uint64_t)cpuHz_ / 250;
		/* アイドル = EI;JP self、JP self、または JR Z/$-2 待ち（fshark @0400） */
		const unsigned pc = (unsigned)cpu->r.pc;
		const uint8_t b0 = hw_->PeekMem((uint16_t)pc);
		const uint8_t b1 = hw_->PeekMem((uint16_t)(pc + 1u));
		unsigned tgt = 0;
		int idle = 0;
		if (b0 == 0xfb && b1 == 0xc3) {
			tgt = (unsigned)hw_->PeekMem((uint16_t)(pc + 2u))
				| ((unsigned)hw_->PeekMem((uint16_t)(pc + 3u)) << 8);
			idle = (tgt == pc);
		} else if (b0 == 0xc3) {
			tgt = (unsigned)b1
				| ((unsigned)hw_->PeekMem((uint16_t)(pc + 2u)) << 8);
			idle = (tgt == pc);
		} else if (b0 == 0x18 && b1 == 0xfe) {
			idle = 1; /* JR $-2（待ち） */
		} else if ((b0 == 0x28 || b0 == 0x20) && b1 == 0xfe) {
			idle = 1; /* JR Z/NZ, $-2（条件待ち） */
		}
		/* アイドル中はソフト Timer-A。EI なら本物 YM IRQ も届ける — 曲中 DI 窓は RETI 後もチップタイマに頼る。 */
		if (period > 0 && now >= nextGngIrq_ && idle) {
			hw_->SetToaplanTimerA(1);
			nextGngIrq_ = now + period;
			if (cpu->r.iff1 && cpu->r.im == 1)
				Ay_CpuIm1Interrupt(cpu);
		} else if (chip && (chip->Irq() || (chip->ReadStatus() & 0x80))
			&& cpu->r.iff1 && cpu->r.im == 1) {
			Ay_CpuIm1Interrupt(cpu);
		}
	}
	/* SNK68: YM3812 IRQ → Z80 IRQ0（音楽シーケンサ時基）。古典 SNK: (status & 0x0B) の間レベル IRQ — cmd/YM ビット（MAME）。 */
	if (hw_->board_ == CEMU_AC_BOARD_SNK_OPL) {
		if (hw_->SnkMapKind() == 3) {
			if (hw_->IrqPulsePending()) {
				hw_->TakeIrqPulse();
				Ay_CpuNmi(cpu);
			}
			const uint64_t now = (uint64_t)cpu->time64();
			const uint64_t period = (uint64_t)cpuHz_ / 244;
			if (period > 0 && now >= nextGngIrq_ && cpu->r.iff1) {
				Ay_CpuIm1Interrupt(cpu);
				nextGngIrq_ = now + period;
			}
			return;
		}
		if (hw_->SnkMapKind()) {
			/* MAME ym*_irq_handler: ASSERT が status ビットをラッチ。ファームは F800（keep=data>>4）で消す。ラッチ後にチップを Ack し、レベル線がスライス毎にビットを再セットしないようにする。 */
			if (chip && chip->Irq()) {
				hw_->SnkSetYmIrq(0, 1);
				chip->AckIrq();
			}
			if (hw_->Chip2() && hw_->Chip2()->Irq()) {
				/* Athena ISR は status bit0（と cmd bit3）だけ処理。bit1 は後続 F800 書込で消える。YM2 を bit0 へミラーし、0517 の Timer 経路がまだ C0A9 を立て音楽を進めるようにする。 */
				hw_->SnkSetYmIrq(0, 1);
				hw_->SnkSetYmIrq(1, 1);
				hw_->Chip2()->AckIrq();
			}
			/* (status & 0x0B) の間レベル IRQ0。Im1Interrupt のみ — DI 中（04F3 内）の ForceIm1 は入れ子し RAM を 0x39 で埋める。 */
			const uint64_t now = (uint64_t)cpu->time64();
			const uint64_t period = (uint64_t)cpuHz_ / 250;
			if ((hw_->SnkStatus() & 0x0bu) != 0 && period > 0
				&& now >= nextGngIrq_ && cpu->r.iff1) {
				Ay_CpuIm1Interrupt(cpu);
				nextGngIrq_ = now + period;
			}
			if (hw_->IrqPulsePending())
				hw_->TakeIrqPulse();
			return;
		}
		if (!hw_->IrqPulsePending()
			&& chip && chip->Irq()
			&& cpu->r.iff1) {
			if (Ay_CpuIm1Interrupt(cpu))
				chip->AckIrq();
		}
	}
	/* T5182: irqstate!=0 で IM1 @$0038。YM 線は chip->Irq、CPU 線は共有キュー。OUT 12/13 が ACK。 */
	if (hw_->T5182()) {
		if (chip && chip->Irq())
			hw_->T5182RaiseYm();
		else
			hw_->T5182ClearYmAssert();
		if (hw_->T5182IrqState() && cpu->r.iff1)
			Ay_CpuIm1Interrupt(cpu);
		return;
	}
	/* heberpop: ラッチ pending は IRQ0 @$0038（IN C0 まで保持）。YM IRQ 上昇で NMI @$0066。 */
	if (hw_->Heberpop()) {
		if (hw_->IrqPulsePending() && cpu->r.iff1)
			Ay_CpuIm1Interrupt(cpu);
		if (chip && chip->Irq()) {
			if (!k054539TimerState_)
				Ay_CpuNmi(cpu);
			k054539TimerState_ = 1;
		} else {
			k054539TimerState_ = 0;
		}
		return;
	}
	/* bionicc: ラッチは NMI。YM はメインループが (8001) bit0 を poll。IRQ を上げない。 */
	if (hw_->Bionicc()) {
		if (hw_->IrqPulsePending()) {
			hw_->TakeIrqPulse();
			Ay_CpuNmi(cpu);
		}
		return;
	}
	/* Seibu: RST18（ラッチ）は RST10（YM3812）より優先 — IM0 ベクタを AND しない（タイマ IRQ 生存中に RST18 が落ちる）。 */
	if (hw_->board_ == CEMU_AC_BOARD_SEIBU_OPL) {
		if (chip && chip->Irq())
			hw_->SeibuSetRst10(1);
		const int r18 = hw_->SeibuRst18();
		const int r10 = hw_->SeibuRst10();
		if (cpu->r.iff1) {
			if (r18) {
				if (Ay_CpuRstInterrupt(cpu, 0x18))
					hw_->SeibuSetRst18(0);
			} else if (r10) {
				if (Ay_CpuRstInterrupt(cpu, 0x10)) {
					hw_->SeibuSetRst10(0);
					chip->AckIrq();
				}
			}
		}
		/* 0126 のメインループは (201C)!=0 待ち。RST10 ISR が tick 毎に立てる想定。ISR 経路がゲートだけ消すなら待ちを解放し曲更新が走るように（ホストに VBlank 無し）。 */
		if (uint8_t* m = hw_->Mem()) {
			const unsigned pc = (unsigned)cpu->r.pc;
			if (pc >= 0x0120u && pc <= 0x0130u && m[0x201c] == 0)
				m[0x201c] = 0xff;
			/* raiden2 待ちは 012B LD A,(200F); OR A; JP Z 012B。0130 までだと 012F は入るが
			   クリア後の 0132-0136 もキックする。 */ 
			if (hw_->SeibuRaiden2() && pc >= 0x011fu && pc <= 0x0138u && m[0x200f] == 0)
				m[0x200f] = 0xff;
			if (hw_->SeibuCabal() && pc >= 0x0113u && pc <= 0x0123u && m[0x2403] == 0)
				m[0x2403] = 0xff;
		}
		return;
	}
}

void CDriverAc::RunUntil(uint64_t endCycle)
{
	if (!hw_ || !hw_->Cpu()) return;
	Ay_Cpu* cpu = hw_->Cpu();
	CEmuHardAcSetActive(hw_);
	while ((uint64_t)cpu->time64() < endCycle) {
		DeliverIrqs();
		/* HALT + IFF1 クリア: Ay_Cpu HALT は実行予算を消す（s_time&=3）。Open のブート settle が数分になる。代わりにクロックを飛ばす。Alpha 68K-II 音楽は周期 NMI（IFF1 は 0 のまま）。HALT を飛ばすと 7614Hz の DeliverIrqs を飛ばしシーケンサがキーしない。 */
		if (!cpu->r.iff1 && hw_->PeekMem((uint16_t)cpu->r.pc) == 0x76
			&& hw_->board_ != CEMU_AC_BOARD_ALPHA68K2
			&& !hw_->GberetSn()) {
			const uint64_t now = (uint64_t)cpu->time64();
			uint64_t step = (uint64_t)cpuHz_ / 250;
			if (step < 64) step = 64;
			if (now + step > endCycle) step = endCycle - now;
			if (step) {
				cpu->set_time64((int64_t)(now + step));
				hw_->AddCpuCycles(step);
				TickOpm(step);
				continue;
			}
		}
		const int cycles = Ay_CpuRunOne(cpu);
		hw_->AddCpuCycles((uint64_t)cycles);
		TickOpm((uint64_t)cycles);
	}
}

/* アーケードの YM 系だけ他チップに揃えて約2倍。PCM/AY/SN はそのまま。 */
static void AcBoostYamaha(CChip* chip, int16_t* stereo, int frames)
{
	if (!chip || !stereo || frames <= 0 || !chip->YamahaFm()) return;
	const int n = frames * 2;
	for (int i = 0; i < n; i++) {
		int s = (int)stereo[i] * 2;
		if (s > 32767) s = 32767;
		else if (s < -32768) s = -32768;
		stereo[i] = (int16_t)s;
	}
}

/* Mega System 1: 音源 68000 の唯一の時基は YM2151。タイマ IRQ（とコマンドラッチ）を繰り返しサンプルできるようスライス — Musashi は IACK でラッチレベルを消し自分では再アサートしない。 */
void CDriverAc::Ms1RunCycles(int cycles)
{
	if (!hw_ || cycles <= 0) return;
	CEmuM68kBusSetMs1(hw_);
	CChip* chip = hw_->SoundChip();
	CChip* pcm = hw_->PcmChip();
	const int gx = (hw_->board_ == CEMU_AC_BOARD_KONAMI_GX);
	const int m68kPcm = (hw_->board_ == CEMU_AC_BOARD_M68K_PCM);
	while (cycles > 0) {
		int slice = cycles > 2000 ? 2000 : cycles;
		if (m68kPcm) hw_->M68kPcmTickVblank(slice);
		const int level = hw_->Ms1IrqLevel();
		if (level > 0) {
			m68k_set_irq(level);
			hw_->Ms1AckIrq();
		} else {
			m68k_set_irq(M68K_IRQ_NONE);
		}
		m68k_execute(slice);
		if (hw_->board_ == CEMU_AC_BOARD_KONAMI_RF5C400)
			hw_->HornetTickTimer(slice);
		if (gx) {
			/* K054539 @ 18.432 MHz、音源 68000 @ 16 MHz */
			const uint64_t ticks = (uint64_t)slice * 18432000ull / 16000000ull;
			if (chip) chip->AdvanceClocks(ticks);
			if (pcm) pcm->AdvanceClocks(ticks);
		} else if (m68kPcm) {
			/* X1-010 と YMZ280B は Render で各自のサンプルクロックを回す */
		} else if (chip) {
			/* Mega System 1 では YM2151 は cpuHz/2 */
			chip->AdvanceClocks((uint64_t)slice / 2u);
		}
		cycles -= slice;
	}
	m68k_set_irq(M68K_IRQ_NONE);
}

int CDriverAc::Ms1Render(int16_t* stereo, int frames)
{
	CChip* chip = hw_->SoundChip();
	if (!chip) return 0;
	const int gx = (hw_->board_ == CEMU_AC_BOARD_KONAMI_GX);
	/* CPU とミックスをインターリーブ — スモークは数秒まとめて要求し、事後描画だとチップが終端状態で凍る */
	enum { kChunk = 64 };
	for (int done = 0; done < frames; ) {
		int n = frames - done;
		if (n > (int)kChunk) n = (int)kChunk;
		if (nextCmdAt_ != (uint64_t)~0ull
			&& hw_->CpuCycles() >= nextCmdAt_ && cmdIndex_ < 40) {
			if (heard_ || pinned_) {
				nextCmdAt_ = (uint64_t)~0ull;
			} else {
				TryInjectCommand();
				nextCmdAt_ = hw_->CpuCycles() + (uint64_t)cpuHz_ / 4;
			}
		}
		ms1Acc_ += (int64_t)cpuHz_ * (int64_t)n;
		const int cycles = (int)(ms1Acc_ / (int64_t)hostRate_);
		ms1Acc_ %= (int64_t)hostRate_;
		Ms1RunCycles(cycles);
		int16_t* p = stereo + (size_t)done * 2;
		if (hw_->Msgundam()) {
			/* 同時に鳴る PCM が X1 の内部ゲイン 256 で 32767 に貼り付く。混ぜる前に下げる。 */
			memset(p, 0, (size_t)n * 2u * sizeof(int16_t));
			chip->MixAdd(p, n, 32);
		} else {
			chip->Render(p, n);
		}
		AcBoostYamaha(chip, p, n);
		if (gx) {
			/* K054539×2: 各チップをフルスケール近く。2 本目は MixAdd で約 3/4 にし、tkmmpzdm が 1 本目を埋めずに聞こえるようにする。 */
			if (hw_->PcmChip()) hw_->PcmChip()->MixAdd(p, n, 192);
			if (s_wsLoop) {
				const uint8_t c = songCmd_;
				if (c == 0x04u || c == 0x08u || c == 0x0au || c == 0x0bu || c == 0x0cu) {
					/* 先頭 2 秒はどれも音が動く。そこで同じ曲を入れ直す。
					   ロゴは止めずに戻すと余韻のままなので、一度 0 を通す。 */
					static uint8_t prev = 0;
					static int acc = 0;
					static int phase = 0;
					static int hold = 0;
					if (prev != c) { prev = c; acc = 0; phase = 0; hold = 0; }
					if (c == 0x08u && phase == 1) {
						hold += n;
						if (hostRate_ > 0 && hold >= hostRate_ / 10) {
							hw_->Ms1Write8(0x103c00u, c);
							hw_->Ms1Write8(0x103c01u, 0x01u);
							hw_->Ms1Write8(0x103c02u, 0);
							hw_->Ms1Write8(0x103c03u, 0);
							phase = 0;
							hold = 0;
							acc = 0;
						}
					} else {
						acc += n;
						if (hostRate_ > 0 && acc >= hostRate_ * 2) {
							acc = 0;
							if (c == 0x08u) {
								/* 4 バイト全部 0 だと tst.l が落ちて止まらない。 */
								hw_->Ms1Write8(0x103c00u, 0);
								hw_->Ms1Write8(0x103c01u, 0);
								hw_->Ms1Write8(0x103c02u, 0x01u);
								hw_->Ms1Write8(0x103c03u, 0);
								phase = 1;
							} else {
								hw_->Ms1Write8(0x103c00u, c);
								hw_->Ms1Write8(0x103c01u, 0x01u);
								hw_->Ms1Write8(0x103c02u, 0);
								hw_->Ms1Write8(0x103c03u, 0);
							}
						}
					}
				}
			}
		} else if (hw_->board_ == CEMU_AC_BOARD_M68K_PCM) {
			/* chip_ が唯一のボイス源。Render は既に p を埋めた */
		} else {
			if (hw_->Oki(0)) hw_->Oki(0)->MixAdd(p, n, 256);
			if (hw_->Oki(1)) hw_->Oki(1)->MixAdd(p, n, 256);
		}
		done += n;
	}
	for (int i = 0; !heard_ && i < frames * 2; i++)
		if (stereo[i]) heard_ = 1;
	return frames;
}

/* Irem M92: V35 の時基は YM2151（INTP0）とサウンドラッチ（INTP1）。タイマ端がドライバの次待ちループより前にサンプルされるよう細かくスライス（フレーム丸ごと後ではない）。 */
void CDriverAc::M92RunCycles(int cycles)
{
	if (!hw_ || cycles <= 0) return;
	V35Cpu* cpu = hw_->M92Cpu();
	if (!cpu) return;
	CEmuV35BusSetM92(hw_);
	CChip* chip = hw_->SoundChip();
	while (cycles > 0) {
		const int slice = cycles > 512 ? 512 : cycles;
		hw_->M92SyncIrqs();
		{
			const int used = V35Execute(cpu, slice);
			const int step = used > 0 ? used : slice;
			hw_->AddCpuCycles((uint64_t)step);
			/* YM2151 と GA20 は両方 XTAL/4 */
			m92OpmRes_ += (uint64_t)step;
			if (chip) chip->AdvanceClocks(m92OpmRes_ / 4u);
			m92OpmRes_ %= 4u;
			cycles -= step;
		}
	}
}

int CDriverAc::M92Render(int16_t* stereo, int frames)
{
	CChip* chip = hw_->SoundChip();
	if (!chip) return 0;
	enum { kChunk = 64 };
	for (int done = 0; done < frames; ) {
		int n = frames - done;
		if (n > (int)kChunk) n = (int)kChunk;
		/* 音声が聞こえるまで周期的に曲を再試行（Z80 基板と同じ考え） */
		if (nextCmdAt_ != (uint64_t)~0ull
			&& hw_->CpuCycles() >= nextCmdAt_ && cmdIndex_ < 40) {
			if (heard_ || pinned_) {
				nextCmdAt_ = (uint64_t)~0ull;
			} else {
				TryInjectCommand();
				nextCmdAt_ = hw_->CpuCycles() + (uint64_t)cpuHz_ / 4;
			}
		}
		m92Acc_ += (int64_t)cpuHz_ * (int64_t)n;
		{
			const int cycles = (int)(m92Acc_ / (int64_t)hostRate_);
			m92Acc_ %= (int64_t)hostRate_;
			M92RunCycles(cycles);
		}
		{
			int16_t* p = stereo + (size_t)done * 2;
			chip->Render(p, n);
			AcBoostYamaha(chip, p, n);
			if (hw_->PcmChip()) hw_->PcmChip()->MixAdd(p, n, 256);
		}
		done += n;
	}
	for (int i = 0; !heard_ && i < frames * 2; i++)
		if (stereo[i]) heard_ = 1;
	return frames;
}

void CDriverAc::DecoRunCycles(int cycles)
{
	if (!hw_ || cycles <= 0) return;
	if (hw_->DecoCpuKind() == 16) {
		mc6809__t* cpu = (mc6809__t*)hw_->NamcoM6809Cpu();
		if (!cpu) return;
		CChip* ym1 = hw_->SoundChip();
		CChip* ym2 = hw_->Chip2();
		unsigned long start = cpu->cycles;
		const unsigned long target = start + (unsigned long)cycles;
		int steps = 0;
		const int kMaxSteps = cycles * 8 + 1024;
		while (cpu->cycles < target && steps < kMaxSteps) {
			hw_->NamcoM6809SyncIrqs();
			const unsigned long before = cpu->cycles;
			const int rc = mc6809_step(cpu);
			steps++;
			if (rc != 0) break;
			if (cpu->cycles == before)
				cpu->cycles++;
			const unsigned long used = cpu->cycles - before;
			if (ym1) ym1->AdvanceClocks((uint64_t)used);
			if (ym2) ym2->AdvanceClocks((uint64_t)used);
		}
		const int stepped = (int)(cpu->cycles - start);
		if (stepped > 0)
			hw_->AddCpuCycles((uint64_t)stepped);
		return;
	}
	if (hw_->DecoBrkthruM6809() || hw_->TechnosDdM6809()
		|| hw_->DecoCpuKind() == 14 || hw_->DecoCpuKind() == 15
		|| hw_->DecoCpuKind() == 17) {
		mc6809__t* cpu = (mc6809__t*)hw_->NamcoM6809Cpu();
		if (!cpu) return;
		if (hw_->DecoCpuKind() == 14 || hw_->DecoCpuKind() == 15
			|| hw_->DecoCpuKind() == 17) {
			CChip* sn1 = hw_->SoundChip();
			CChip* sn2 = hw_->Chip2();
			unsigned long start = cpu->cycles;
			const unsigned long target = start + (unsigned long)cycles;
			int steps = 0;
			const int kMaxSteps = cycles * 8 + 1024;
			while (cpu->cycles < target && steps < kMaxSteps) {
				hw_->NamcoM6809SyncIrqs();
				/* 初期化前の U=0 で JMP ,U が 0 番地へ落ち、NMI が戻らず起動が止まる。 */
				if (hw_->DecoCpuKind() == 17 && cpu->pc.w == 0xB0C9u && cpu->U.w == 0)
					cpu->U.w = 0xAFD6u;
				const unsigned long before = cpu->cycles;
				const int rc = mc6809_step(cpu);
				steps++;
				if (rc != 0) break;
				if (cpu->cycles == before)
					cpu->cycles++;
				const unsigned long used = cpu->cycles - before;
				if (sn1) sn1->AdvanceClocks((uint64_t)used);
				if (sn2) sn2->AdvanceClocks((uint64_t)used * 2u);
			}
			const int stepped = (int)(cpu->cycles - start);
			if (stepped > 0)
				hw_->AddCpuCycles((uint64_t)stepped);
			return;
		}
		if (hw_->TechnosDdM6809()) {
			CChip* chip = hw_->SoundChip();
			unsigned long start = cpu->cycles;
			const unsigned long target = start + (unsigned long)cycles;
			int steps = 0;
			const int kMaxSteps = cycles * 8 + 1024;
			unsigned long ymAcc = 0;
			const uint64_t ymHz = (uint64_t)(opmHz_ > 0 ? opmHz_ : 3579545);
			const uint64_t cHz = (uint64_t)(cpuHz_ > 0 ? cpuHz_ : 6000000);
			while (cpu->cycles < target && steps < kMaxSteps) {
				hw_->NamcoM6809SyncIrqs();
				const unsigned long before = cpu->cycles;
				const int rc = mc6809_step(cpu);
				steps++;
				if (rc != 0) break;
				if (cpu->cycles == before)
					cpu->cycles++;
				const unsigned long used = cpu->cycles - before;
				ymAcc += used;
				/* 短い M6809 命令の AdvanceClocks 整数 µs を落とさないよう 64clk にまとめる */
				if (chip && ymAcc >= 64u) {
					const uint64_t yclk = (uint64_t)ymAcc * ymHz / cHz;
					if (yclk) chip->AdvanceClocks(yclk);
					ymAcc = 0;
				}
			}
			if (chip && ymAcc >= 2u) {
				const uint64_t yclk = (uint64_t)ymAcc * ymHz / cHz;
				if (yclk) chip->AdvanceClocks(yclk);
			}
			const int stepped = (int)(cpu->cycles - start);
			if (stepped > 0)
				hw_->AddCpuCycles((uint64_t)stepped);
			return;
		}
		CChip* chip = hw_->SoundChip();
		CChip* ym2203 = hw_->Chip2();
		unsigned long start = cpu->cycles;
		const unsigned long target = start + (unsigned long)cycles;
		int steps = 0;
		const int kMaxSteps = cycles * 8 + 1024;
		unsigned long oplAcc = 0, opnAcc = 0;
		while (cpu->cycles < target && steps < kMaxSteps) {
			hw_->NamcoM6809SyncIrqs();
			const unsigned long before = cpu->cycles;
			const int rc = mc6809_step(cpu);
			steps++;
			if (rc != 0) break;
			if (cpu->cycles == before)
				cpu->cycles++;
			const unsigned long used = cpu->cycles - before;
			oplAcc += used;
			opnAcc += used;
			if (oplAcc >= 8u) {
				if (chip) chip->AdvanceClocks((uint64_t)(oplAcc / 2u));
				oplAcc &= 1u;
			}
			if (opnAcc >= 16u) {
				if (ym2203) ym2203->AdvanceClocks((uint64_t)(opnAcc / 4u));
				opnAcc &= 3u;
			}
		}
		if (oplAcc >= 2u && chip)
			chip->AdvanceClocks((uint64_t)(oplAcc / 2u));
		if (opnAcc >= 4u && ym2203)
			ym2203->AdvanceClocks((uint64_t)(opnAcc / 4u));
		const int stepped = (int)(cpu->cycles - start);
		if (stepped > 0)
			hw_->AddCpuCycles((uint64_t)stepped);
		return;
	}
	M6502Cpu* m6502 = hw_->DecoM6502();
	if (m6502) {
		CChip* chip = hw_->SoundChip();
		CChip* ym2203 = hw_->Chip2();
		while (cycles > 0) {
			const int slice = cycles > 512 ? 512 : cycles;
			hw_->DecoSyncIrqs();
			const int used = M6502Execute(m6502, slice);
			const int step = used > 0 ? used : slice;
			hw_->AddCpuCycles((uint64_t)step);
			if (hw_->DecoCpuKind() == 13) {
				/* tceptor: CPU 2.048 MHz、YM2151 3.579545 MHz。 */
				if (chip)
					chip->AdvanceClocks((uint64_t)step * 3579545ull / 2048000ull);
			} else if (hw_->DecoCpuKind() == 11 || hw_->DecoCpuKind() == 12) {
				/* disco / btime: CPU 500 kHz、AY 1.5 MHz。matmania の 2 倍には合わせない。 */
				if (chip) chip->AdvanceClocks((uint64_t)step * 3u);
				if (ym2203) ym2203->AdvanceClocks((uint64_t)step * 3u);
			} else {
				/* OPL @ 3 MHz、CPU @ 1.5 → 2 倍クロック。OPN は CPU レートを共有 */
				if (chip) chip->AdvanceClocks((uint64_t)step * 2u);
				if (ym2203) ym2203->AdvanceClocks((uint64_t)step);
			}
			if (hw_->PcmChip()) hw_->PcmChip()->AdvanceClocks((uint64_t)step);
			cycles -= step;
		}
		return;
	}
	H6280Cpu* cpu = hw_->DecoCpu();
	if (!cpu) return;
	CEmuH6280BusSetDeco(hw_);
	CChip* chip = hw_->SoundChip();
	CChip* ym2203 = hw_->Chip2();
	if (hw_->DecoCpuKind() == 8) {
		/* midres: CPU 2 MHz、YM3812 3 MHz、YM2203 1.5 MHz、OKI 1.056 MHz。cninja の 8/9 は使わない。 */
		while (cycles > 0) {
			const int slice = cycles > 512 ? 512 : cycles;
			const uint64_t now = hw_->CpuCycles();
			const uint64_t period = (uint64_t)cpuHz_ / 250;
			const int ymPend = chip && (chip->Irq() || (chip->ReadStatus() & 0x80));
			hw_->DecoSyncIrqs();
			if (ymPend && period > 0 && now >= decoNextYmIrq_)
				decoNextYmIrq_ = now + period;
			const int used = H6280Execute(cpu, slice);
			const int step = used > 0 ? used : slice;
			hw_->AddCpuCycles((uint64_t)step);
			decoChipRes_ += (uint64_t)step * 3u;
			if (chip) {
				const uint64_t ym = decoChipRes_ / 2u;
				if (ym) chip->AdvanceClocks(ym);
				decoChipRes_ %= 2u;
			}
			if (ym2203) ym2203->AdvanceClocks(((uint64_t)step * 3u) / 4u);
			if (hw_->PcmChip())
				hw_->PcmChip()->AdvanceClocks(((uint64_t)step * 1056u) / 2000u);
			cycles -= step;
		}
		return;
	}
	/* cpuHz = XTAL/8、YM2151 = XTAL/9 → YM を cycles * 8/9 進める。YM2203 / OKI1 は CPU と同じ XTAL/8。OKI2 は XTAL/16 = cpu/2。 */
	while (cycles > 0) {
		const int slice = cycles > 512 ? 512 : cycles;
		/* タイマ生存中は YM→IRQ2 を約 250Hz でパルス。スライス毎の sticky レベルは reg14 だけ消し曲枠更新を飢えた（BLAST）。 */
		const uint64_t now = hw_->CpuCycles();
		const uint64_t period = (uint64_t)cpuHz_ / 250;
		const int ymPend = chip && (chip->Irq() || (chip->ReadStatus() & 0x03));
		if (ymPend && (period == 0 || now >= decoNextYmIrq_)) {
			hw_->DecoSyncIrqs();
			if (period > 0)
				decoNextYmIrq_ = now + period;
			/* ここで AckIrq しない — HuC6280 ISR がタイマ status ビットを見る必要がある。ソフト線は下のパルス間で落とす。 */
		} else {
			/* ラッチ/IRQ1 + MPR 修正はまだ同期が要る。パルス間で YM 線を落とす */
			hw_->DecoSyncIrqs();
			H6280SetInputLine(cpu, H6280_LINE_IRQ2, H6280_CLEAR_LINE);
		}
		const int used = H6280Execute(cpu, slice);
		const int step = used > 0 ? used : slice;
		hw_->AddCpuCycles((uint64_t)step);
		decoChipRes_ += (uint64_t)step * 8u;
		if (chip) {
			const uint64_t ym = decoChipRes_ / 9u;
			chip->AdvanceClocks(ym);
			decoChipRes_ %= 9u;
		}
		if (ym2203) ym2203->AdvanceClocks((uint64_t)step);
		if (hw_->PcmChip()) hw_->PcmChip()->AdvanceClocks((uint64_t)step);
		if (hw_->Oki(1)) hw_->Oki(1)->AdvanceClocks((uint64_t)step / 2u);
		cycles -= step;
	}
}

int CDriverAc::DecoRender(int16_t* stereo, int frames)
{
	CChip* chip = hw_->SoundChip();
	if (!chip) return 0;
	enum { kChunk = 64 };
	for (int done = 0; done < frames; ) {
		int n = frames - done;
		if (n > (int)kChunk) n = (int)kChunk;
		if (nextCmdAt_ != (uint64_t)~0ull
			&& hw_->CpuCycles() >= nextCmdAt_ && cmdIndex_ < 1) {
			/* 注入は 1 回だけ: BGM id の繰り返しは FM チャネル枠をクリア */
			TryInjectCommand();
			nextCmdAt_ = (uint64_t)~0ull;
		}
		if (sAcContraRep && hw_->TechnosDdM6809()) {
			/* TryInjectCommand は cmdIndex_>=1 で戻る。短い曲だけラッチを入れ直す。 */
			static uint32_t prev = 0;
			static uint64_t next = 0;
			static int armed = 0;
			const uint64_t now = hw_->CpuCycles();
			if (!armed || prev != songCmd_) {
				armed = 1;
				prev = songCmd_;
				next = now + (uint64_t)cpuHz_ * (uint64_t)sAcContraRep;
			} else if (now >= next) {
				hw_->SetSoundCommand(songCmd_);
				next = now + (uint64_t)cpuHz_ * (uint64_t)sAcContraRep;
			}
		}
		if (sAcRockRep && hw_->TechnosDdM6809()) {
			static uint32_t prev = 0;
			static uint64_t next = 0;
			static int armed = 0;
			const uint64_t now = hw_->CpuCycles();
			if (!armed || prev != songCmd_) {
				armed = 1;
				prev = songCmd_;
				next = now + (uint64_t)cpuHz_ * (uint64_t)sAcRockRep;
			} else if (now >= next) {
				hw_->SetSoundCommand(songCmd_);
				next = now + (uint64_t)cpuHz_ * (uint64_t)sAcRockRep;
			}
		}
		if (sAcSonRep && hw_->TechnosDdM6809()) {
			static uint32_t prev = 0;
			static uint64_t next = 0;
			static int armed = 0;
			const uint64_t now = hw_->CpuCycles();
			if (!armed || prev != songCmd_) {
				armed = 1;
				prev = songCmd_;
				next = now + (uint64_t)cpuHz_ * (uint64_t)sAcSonRep;
			} else if (now >= next) {
				hw_->SetSoundCommand(songCmd_);
				next = now + (uint64_t)cpuHz_ * (uint64_t)sAcSonRep;
			}
		}
		if (sAcSpdRep && hw_->TechnosDdM6809()) {
			static uint32_t prev = 0;
			static uint64_t next = 0;
			static uint64_t prevNow = 0;
			static int armed = 0;
			const uint64_t now = hw_->CpuCycles();
			/* 曲ごとに CpuCycles は 0 へ戻る。同じコマンドの連続だと次の期限が前の曲のまま残る。 */
			if (now < prevNow)
				armed = 0;
			prevNow = now;
			if (!armed || prev != songCmd_) {
				armed = 1;
				prev = songCmd_;
				next = now + (uint64_t)cpuHz_ * (uint64_t)sAcSpdRep;
			} else if (now >= next) {
				hw_->SetSoundCommand(songCmd_);
				next = now + (uint64_t)cpuHz_ * (uint64_t)sAcSpdRep;
			}
		}
		if (sAcBlRep && hw_->TechnosDdM6809()) {
			static uint32_t prev = 0;
			static uint64_t next = 0;
			static uint64_t prevNow = 0;
			static int armed = 0;
			const uint64_t now = hw_->CpuCycles();
			if (now < prevNow)
				armed = 0;
			prevNow = now;
			if (!armed || prev != songCmd_) {
				armed = 1;
				prev = songCmd_;
				next = now + (uint64_t)cpuHz_ * (uint64_t)sAcBlRep;
			} else if (now >= next) {
				hw_->SetSoundCommand(songCmd_);
				next = now + (uint64_t)cpuHz_ * (uint64_t)sAcBlRep;
			}
		}
		if (sAcJkRep && hw_->TechnosDdM6809()) {
			static uint32_t prev = 0;
			static uint64_t next = 0;
			static uint64_t prevNow = 0;
			static int armed = 0;
			const uint64_t now = hw_->CpuCycles();
			if (now < prevNow)
				armed = 0;
			prevNow = now;
			if (!armed || prev != songCmd_) {
				armed = 1;
				prev = songCmd_;
				next = now + (uint64_t)cpuHz_ * (uint64_t)sAcJkRep;
			} else if (now >= next) {
				hw_->SetSoundCommand(songCmd_);
				next = now + (uint64_t)cpuHz_ * (uint64_t)sAcJkRep;
			}
		}
		if (sAcMidRep && hw_->DecoCpuKind() == 8) {
			static uint32_t prev = 0;
			static uint64_t next = 0;
			static uint64_t prevNow = 0;
			static int armed = 0;
			const uint64_t now = hw_->CpuCycles();
			if (now < prevNow)
				armed = 0;
			prevNow = now;
			if (!armed || prev != songCmd_) {
				armed = 1;
				prev = songCmd_;
				next = now + (uint64_t)cpuHz_ * (uint64_t)sAcMidRep;
			} else if (now >= next) {
				hw_->SetSoundCommand(songCmd_);
				next = now + (uint64_t)cpuHz_ * (uint64_t)sAcMidRep;
			}
		}
		if (sAcVindMix && (songCmd_ == 0x6eu || songCmd_ == 0x1eu)) {
			/* Credit は約 2 秒、Continue は約 12 秒。同じ NMI を戻す。 */
			static uint32_t prev = 0;
			static uint64_t next = 0;
			static uint64_t prevNow = 0;
			static int armed = 0;
			const uint64_t now = hw_->CpuCycles();
			const unsigned sec = (songCmd_ == 0x6eu) ? 1u : 6u;
			if (now < prevNow)
				armed = 0;
			prevNow = now;
			if (!armed || prev != songCmd_) {
				armed = 1;
				prev = songCmd_;
				next = now + (uint64_t)cpuHz_ * (uint64_t)sec;
			} else if (now >= next) {
				hw_->SetSoundCommand(songCmd_);
				next = now + (uint64_t)cpuHz_ * (uint64_t)sec;
			}
		}
		decoAcc_ += (int64_t)cpuHz_ * (int64_t)n;
		{
			const int cycles = (int)(decoAcc_ / (int64_t)hostRate_);
			decoAcc_ %= (int64_t)hostRate_;
			DecoRunCycles(cycles);
		}
		{
			int16_t* p = stereo + (size_t)done * 2;
			chip->Render(p, n);
			AcBoostYamaha(chip, p, n);
			if (hw_->DecoCpuKind() == 13) {
				/* tceptor 下位ネームは YM が 32767 に張り付く。この基板だけ半分。 */
				for (int i = 0; i < n * 2; i++)
					p[i] = (int16_t)((int)p[i] / 2);
			}
			if (sAcVindMix || sAcRoadMix) {
				for (int i = 0; i < n * 2; i++)
					p[i] = (int16_t)((int)p[i] / 2);
			}
			if (hw_->Chip2()) {
				int16_t* mix = Scratch(n);
				if (mix) {
					hw_->Chip2()->Render(mix, n);
					AcBoostYamaha(hw_->Chip2(), mix, n);
					for (int i = 0; i < n * 2; i++) {
						int s = (int)p[i] + ((int)mix[i] * 192) / 256;
						if (s > 32767) s = 32767;
						if (s < -32768) s = -32768;
						p[i] = (int16_t)s;
					}
				}
			}
			if (hw_->PcmChip()) hw_->PcmChip()->MixAdd(p, n, 256);
			if (hw_->Oki(1)) hw_->Oki(1)->MixAdd(p, n, 192);
			if (hw_->DecoCpuKind() == 16) {
				/* 1.5 秒静かなら同じ曲を最初から。曲中の短い休符では入れ直さない。 */
				extern void CEmuAcLabyRearm(void);
				static uint8_t last = 0;
				static int heard = 0, quiet = 0;
				static uint64_t prevNow = 0;
				const uint64_t now = hw_->CpuCycles();
				if (now < prevNow || last != songCmd_) {
					last = songCmd_;
					heard = 0;
					quiet = 0;
				}
				prevNow = now;
				int pk = 0;
				for (int i = 0; i < n * 2; i++) {
					int a = p[i] < 0 ? -p[i] : p[i];
					if (a > pk) pk = a;
				}
				if (songCmd_ == 0x85) {
					/* 6 秒でドローンになる。2 秒ごとに 0 を見せて $45AB から入れ直す。 */
					if (pk > 180) heard = 1;
					if (heard) {
						quiet += n;
						if (quiet > hostRate_ * 2) {
							CEmuAcLabyRearm();
							quiet = 0;
						}
					}
				} else if (pk > ((songCmd_ == 0x88u || songCmd_ == 0x8au
					|| songCmd_ == 0x84u || songCmd_ == 0x90u) ? 400
					: (songCmd_ == 0x81u ? 220 : 180))) {
					heard = 1;
					quiet = 0;
				} else if (heard) {
					quiet += n;
					const int soon = (songCmd_ == 0x88u || songCmd_ == 0x8au
						|| songCmd_ == 0x81u || songCmd_ == 0x84u
						|| songCmd_ == 0x90u);
					const int limit = soon ? (hostRate_ / 4) : (hostRate_ + hostRate_ / 2);
					if (quiet > limit) {
						CEmuAcLabyRearm();
						heard = 0;
						quiet = 0;
					}
				}
			}
		}
		done += n;
	}
	for (int i = 0; !heard_ && i < frames * 2; i++)
		if (stereo[i]) heard_ = 1;
	return frames;
}

void CDriverAc::NamcoM6809RunCycles(int cycles)
{
	if (!hw_ || cycles <= 0) return;
	mc6809__t* cpu = (mc6809__t*)hw_->NamcoM6809Cpu();
	if (!cpu) return;
	CChip* chip = hw_->SoundChip();
	unsigned long start = cpu->cycles;
	const unsigned long target = start + (unsigned long)cycles;
	int steps = 0;
	const int kMaxSteps = cycles * 8 + 1024;
	unsigned long clocksPending = 0;
	while (cpu->cycles < target && steps < kMaxSteps) {
		hw_->NamcoM6809SyncIrqs();
		/* I=1 の間ホストハンドシェイクを生かす — gaplus/grobda/motos がマジック比較を終える前に $40 へ曲 id を載せるとサブ CPU がリセットで永久スピン。 */
		if (hw_->WsgMappy() && cpu->cc.i && (steps & 63) == 0) {
			const uint16_t pc = cpu->pc.w;
			const uint8_t o0 = hw_->NamcoM6809Read8(pc);
			const uint8_t o1 = hw_->NamcoM6809Read8((uint16_t)(pc + 1));
			const uint8_t o2 = hw_->NamcoM6809Read8((uint16_t)(pc + 2));
			const uint8_t o3 = hw_->NamcoM6809Read8((uint16_t)(pc + 3));
			const uint8_t o4 = hw_->NamcoM6809Read8((uint16_t)(pc + 4));
			const uint8_t o5 = hw_->NamcoM6809Read8((uint16_t)(pc + 5));
			const uint8_t o6 = hw_->NamcoM6809Read8((uint16_t)(pc + 6));
			/* 正確な待ち先頭だけ — STA $3000 は gaplus チェックサム／IRQ に現れ、ライブ曲 id の上に $11 で $40 を再毒してはいけない。 */
			if (o0 == 0xdc && o1 == 0x40 && o2 == 0x10 && o3 == 0x83) {
				hw_->NamcoM6809Write8(0x0040, o4);
				hw_->NamcoM6809Write8(0x0041, o5);
			} else if (o0 == 0x9e && o1 == 0x40 && o2 == 0x8c) {
				hw_->NamcoM6809Write8(0x0040, o3);
				hw_->NamcoM6809Write8(0x0041, o4);
			} else if (o0 == 0x96 && o1 == 0x40 && o2 == 0x81) {
				hw_->NamcoM6809Write8(0x0040, o3);
			} else if (o0 == 0x96 && o1 == 0x40 && o2 == 0xb7 && o5 == 0x81) {
				hw_->NamcoM6809Write8(0x0040, o6);
			} else if (o0 == 0x96 && o1 == 0xfb && o2 == 0x27) {
				hw_->NamcoM6809Write8(0x00fb, 0x40);
			} else if (o0 == 0xec && o1 == 0x84 && o2 == 0x26 && o3 == 0xfc) {
				hw_->NamcoM6809Write8(0x0040, 0);
				hw_->NamcoM6809Write8(0x0041, 0);
			} else if (o0 == 0x91 && o1 == 0x41 && o2 == 0x27) {
				/* phozon: CMPA $41 / BEQ — ホストは今格納した番兵（通常 $02）から $41 を変えなければならない */
				hw_->NamcoM6809Write8(0x0041, 0);
			} else if (o0 == 0x8c && o1 == 0x00 && o2 == 0x00 && o3 == 0x26
				&& pc >= 0xe014u && pc <= 0xe019u) {
				/* liblrabl/gaplus ROM チェックサム CMPX #0 — 完了を強制 */
				if (hw_->NamcoM6809Read8(0xe01b) == 0x81
					&& hw_->NamcoM6809Read8(0xe01c) == 0xddu) {
					cpu->A = 0xddu;
					cpu->X.w = 0;
					cpu->pc.w = 0xe01bu;
				} else if (hw_->NamcoM6809Read8(0xe01a) == 0x81
					&& hw_->NamcoM6809Read8(0xe01b) == 0x00) {
					cpu->A = 0;
					cpu->X.w = 0;
					cpu->pc.w = 0xe01au;
				}
			}
		}
		const unsigned long before = cpu->cycles;
		const int rc = mc6809_step(cpu);
		steps++;
		if (rc != 0) break;
		if (cpu->cycles == before)
			cpu->cycles++; /* CWAI/SYNC 安全 */
		clocksPending += (unsigned long)(cpu->cycles - before);
		/* タイマ→FIRQ のため YM を十分 tick。末尾一括は BGM を飢えた */
		if (clocksPending >= 64u) {
			if (chip) chip->AdvanceClocks((uint64_t)clocksPending);
			if (hw_->AcGinganin() && hw_->Chip2())
				hw_->Chip2()->AdvanceClocks((uint64_t)clocksPending);
			if (hw_->PcmChip()) hw_->PcmChip()->AdvanceClocks((uint64_t)clocksPending);
			if (hw_->board_ == CEMU_AC_BOARD_KONAMI_PCM && hw_->KonamiPcm2())
				hw_->KonamiPcm2()->AdvanceClocks((uint64_t)clocksPending);
			clocksPending = 0;
		}
		/* S はワーク RAM 内。Sys2 ファームは LDS #$A000（空スタック。最初の push は $9FFF）。毎命令 A000→9FF0 クランプはその番兵と戦った。Mappy 期 WSG: LDS #$0400。
		   Over Drive のスタックは 0800-0FFF なのでこのクランプに掛けない。 */
		if (hw_->WsgMappy()) {
			if (cpu->S.w < 0x03c0u || cpu->S.w > 0x0400u)
				cpu->S.w = 0x03f0;
		} else if (hw_->board_ != CEMU_AC_BOARD_KONAMI_PCM
			&& (cpu->S.w < 0x8000u || cpu->S.w > 0xa000u)) {
			cpu->S.w = 0x9ff0;
		}
	}
	if (clocksPending) {
		if (chip) chip->AdvanceClocks((uint64_t)clocksPending);
		if (hw_->PcmChip()) hw_->PcmChip()->AdvanceClocks((uint64_t)clocksPending);
		if (hw_->board_ == CEMU_AC_BOARD_KONAMI_PCM && hw_->KonamiPcm2())
			hw_->KonamiPcm2()->AdvanceClocks((uint64_t)clocksPending);
	}
	const int stepped = (int)(cpu->cycles - start);
	if (stepped > 0)
		hw_->AddCpuCycles((uint64_t)stepped);
}

int CDriverAc::NamcoM6809Render(int16_t* stereo, int frames)
{
	CChip* chip = hw_->SoundChip();
	if (!chip && !hw_->AcHotchase()) return 0;
	enum { kChunk = 64 };
	for (int done = 0; done < frames; ) {
		int n = frames - done;
		if (n > (int)kChunk) n = (int)kChunk;
		if (nextCmdAt_ != (uint64_t)~0ull
			&& hw_->CpuCycles() >= nextCmdAt_) {
			if (hw_->board_ == CEMU_AC_BOARD_NAMCO_WSG && hw_->WsgMappy()) {
				mc6809__t* cpu = (mc6809__t*)hw_->NamcoM6809Cpu();
				if (cmdIndex_ < 1 && cpu && !cpu->cc.i)
					TryInjectCommand();
				nextCmdAt_ = (cmdIndex_ < 1)
					? hw_->CpuCycles() + (uint64_t)cpuHz_ / 60
					: (uint64_t)~0ull;
			} else if (cmdIndex_ < 1) {
				TryInjectCommand();
				nextCmdAt_ = (uint64_t)~0ull;
			}
		}
		if (sAcReplaySec) {
			static int armed = 0;
			static uint8_t prev = 0;
			static uint64_t next = 0;
			static uint64_t prevNow = 0;
			const uint64_t now = hw_->CpuCycles();
			if (now < prevNow) armed = 0;
			prevNow = now;
			if (!armed || songCmd_ != prev) {
				armed = 1;
				prev = songCmd_;
				next = now + (uint64_t)cpuHz_ * (uint64_t)sAcReplaySec;
			} else if (now >= next) {
				next = now + (uint64_t)cpuHz_ * (uint64_t)sAcReplaySec;
				hw_->SetSoundCommand(songCmd_);
			}
		}
		namcoAcc_ += (int64_t)cpuHz_ * (int64_t)n;
		{
			const int cycles = (int)(namcoAcc_ / (int64_t)hostRate_);
			namcoAcc_ %= (int64_t)hostRate_;
			NamcoM6809RunCycles(cycles > 4096 ? 4096 : cycles);
		}
		{
			int16_t* p = stereo + (size_t)done * 2;
			if (hw_->AcHotchase()) {
				hw_->AcHotchaseMix(p, n);
			} else {
			chip->Render(p, n);
			if (hw_->AcGinganin() && hw_->Chip2()) {
				int16_t ay[128];
				hw_->Chip2()->Render(ay, n);
				for (int i = 0; i < n * 2; i++) {
					int s = (int)p[i] + (int)ay[i] / 2;
					if (s > 32767) s = 32767;
					if (s < -32768) s = -32768;
					p[i] = (int16_t)s;
				}
				/* 曲が終わって 0.5 秒静かなら同じコマンドを入れ直す。鳴っている間は触らない。 */
				{
					extern void CEmuAcGingaRearm(void);
					static uint8_t last = 0xff;
					static int heard = 0, quiet = 0;
					if (last != songCmd_) {
						last = songCmd_;
						heard = 0;
						quiet = 0;
					}
					int pk = 0;
					for (int i = 0; i < n * 2; i++) {
						int a = p[i] < 0 ? -p[i] : p[i];
						if (a > pk) pk = a;
					}
					if (pk > 180) {
						heard = 1;
						quiet = 0;
					} else if (heard) {
						quiet += n;
						if (quiet > hostRate_ / 2) {
							CEmuAcGingaRearm();
							for (int spin = 0; spin < 8; spin++) {
								NamcoM6809RunCycles((int)(cpuHz_ / 2));
								int16_t tmp[128];
								chip->Render(tmp, 64);
								int pk = 0;
								for (int j = 0; j < 128; j++) {
									int a = tmp[j] < 0 ? -tmp[j] : tmp[j];
									if (a > pk) pk = a;
								}
								if (pk > 180) break;
							}
							heard = 0;
							quiet = 0;
						}
					}
				}
			}
			if (hw_->board_ == CEMU_AC_BOARD_KONAMI_PCM) {
				/* Over Drive だけ。カタログ pcm_mix 0xAB。YM の 2 倍ブーストはここで飽和する。 */
				const int g = 0xAB;
				if (hw_->PcmChip())
					hw_->PcmChip()->MixAdd(p, n, g);
				if (hw_->KonamiPcm2())
					hw_->KonamiPcm2()->MixAdd(p, n, g);
			} else {
				AcBoostYamaha(chip, p, n);
				if (hw_->PcmChip())
					hw_->PcmChip()->MixAdd(p, n, 256);
			}
			if (sAcWinrun) {
				static uint8_t last = 0xff;
				static int heard = 0, quiet = 0;
				static uint64_t prevNow = 0;
				const uint64_t now = hw_->CpuCycles();
				if (now < prevNow || last != songCmd_) {
					last = songCmd_;
					heard = 0;
					quiet = 0;
				}
				prevNow = now;
				int pk = 0;
				for (int i = 0; i < n * 2; i++) {
					int a = p[i] < 0 ? -p[i] : p[i];
					if (a > pk) pk = a;
				}
				if (pk > 180) {
					heard = 1;
					quiet = 0;
				} else if (heard) {
					quiet += n;
					if (quiet > hostRate_ / 2) {
						hw_->SetSoundCommand(songCmd_);
						for (int spin = 0; spin < 80; spin++) {
							NamcoM6809RunCycles((int)(cpuHz_ / 10));
							int16_t tmp[128];
							memset(tmp, 0, sizeof(tmp));
							if (chip) chip->Render(tmp, 64);
							if (hw_->PcmChip())
								hw_->PcmChip()->MixAdd(tmp, 64, 256);
							int pk2 = 0;
							for (int j = 0; j < 128; j++) {
								int a = tmp[j] < 0 ? -tmp[j] : tmp[j];
								if (a > pk2) pk2 = a;
							}
							if (pk2 > 180) break;
						}
						heard = 0;
						quiet = 0;
					}
				}
			}
			}
		}
		done += n;
	}
	for (int i = 0; !heard_ && i < frames * 2; i++)
		if (stereo[i]) heard_ = 1;
	return frames;
}

void CDriverAc::M62RunCycles(int cycles)
{
	if (!hw_ || !hw_->M6803Cpu() || cycles <= 0) return;
	struct m6800* cpu = hw_->M6803Cpu();
	CChip* chip = hw_->SoundChip();
	int left = cycles;
	int guard = cycles * 8 + 256;
	/* OCF/TOF/SCI/ICF を落とす — それらのベクタは M62 ROM で RST stub。MSM5205 VCK→NMI 約 4kHz: *実行* サイクルだけで積算。 */
	static uint64_t s_nmiAcc;
	while (left > 0 && guard-- > 0) {
		cpu->irq &= (IRQ_NMI | IRQ_IRQ1);
		const int used = m6800_execute(cpu);
		const int step = used > 0 ? used : 1;
		left -= step;
		hw_->AddCpuCycles((uint64_t)step);
		if (chip) chip->AdvanceClocks((uint64_t)step);
		if (hw_->Chip2()) hw_->Chip2()->AdvanceClocks((uint64_t)step);
		s_nmiAcc += (uint64_t)step;
		if (s_nmiAcc >= (uint64_t)(hw_->cpuHz_ / 4000 + 1)) {
			s_nmiAcc = 0;
			m6800_raise_interrupt(cpu, IRQ_NMI);
		}
	}
}

int CDriverAc::M62Render(int16_t* stereo, int frames)
{
	CChip* chip = hw_->SoundChip();
	if (!chip) return 0;
	enum { kChunk = 64 };
	for (int done = 0; done < frames; ) {
		int n = frames - done;
		if (n > (int)kChunk) n = (int)kChunk;
		/* 無音の間、曲メールボックス＋ラッチを再種まき（同じカタログ id のみ — メイン CPU 風再試行であり試行表ハントではない）。 */
		if (!heard_ && hw_->CpuCycles() < (uint64_t)cpuHz_ * 3ull) {
			uint8_t song = songCmd_ ? (uint8_t)(songCmd_ & 0x7fu) : 0x20;
			if (!song) song = 0x20;
			struct m6800* cpu = hw_->M6803Cpu();
			if (cpu) {
				const uint8_t slots[] = { 0xbc, 0xc6, 0xc7, 0xcc, 0 };
				for (int i = 0; slots[i]; i++) {
					const uint8_t a = slots[i];
					if (cpu->iram_base <= a && a <= 0xff)
						cpu->iram[a - cpu->iram_base] = song;
				}
			}
			if ((hw_->CpuCycles() % (uint64_t)(cpuHz_ / 4 + 1)) < 256u) {
				hw_->SetSoundCommand(song);
			} else if (hw_->SoundCommand() && !(hw_->SoundCommand() & 0x80)) {
				hw_->SetSoundCommand(0x80);
			}
		} else if (hw_->SoundCommand() && !(hw_->SoundCommand() & 0x80)
			&& hw_->CpuCycles() > (uint64_t)cpuHz_ / 8) {
			hw_->SetSoundCommand(0x80);
		}
		m62Acc_ += (int64_t)cpuHz_ * (int64_t)n;
		{
			const int cycles = (int)(m62Acc_ / (int64_t)hostRate_);
			m62Acc_ %= (int64_t)hostRate_;
			M62RunCycles(cycles > 8192 ? 8192 : cycles);
		}
		{
			int16_t* p = stereo + (size_t)done * 2;
			chip->Render(p, n);
			AcBoostYamaha(chip, p, n);
			if (hw_->Chip2()) {
				int16_t* mix = Scratch(n);
				if (mix) {
					hw_->Chip2()->Render(mix, n);
					AcBoostYamaha(hw_->Chip2(), mix, n);
					for (int i = 0; i < n * 2; i++) {
						int s = (int)p[i] + (int)mix[i];
						if (s > 32767) s = 32767;
						if (s < -32768) s = -32768;
						p[i] = (int16_t)s;
					}
				}
			}
		}
		done += n;
	}
	for (int i = 0; !heard_ && i < frames * 2; i++)
		if (stereo[i]) heard_ = 1;
	return frames;
}

void CDriverAc::Sega68RunCycles(int cycles)
{
	if (!hw_ || cycles <= 0) return;
	CEmuM68kBusSetMs1(hw_);
	CChip* chip = hw_->SoundChip();
	CChip* pcm = hw_->PcmChip();
	CChip* pcm2 = hw_->Oki(1);
	while (cycles > 0) {
		int slice = cycles > 2000 ? 2000 : cycles;
		const int level = hw_->Ms1IrqLevel();
		if (level > 0)
			m68k_set_irq(level);
		else
			m68k_set_irq(M68K_IRQ_NONE);
		m68k_execute(slice);
		hw_->AddCpuCycles((uint64_t)slice);
		/* YM は opmHz_（segam1audio では 8 MHz）。この 68000 は cpuHz_（10 MHz）。生 CPU サイクルを食わせるとタイマが 25% 速く、ファームは Timer B でシーケンサをペース — daytona が 1/4 速かった。MultiPCM は 68000 の 10 MHz を共有。 */
		if (chip && cpuHz_ > 0 && opmHz_ > 0) {
			opmResidual_ += (uint64_t)slice * (uint64_t)opmHz_;
			const uint64_t opmTicks = opmResidual_ / (uint64_t)cpuHz_;
			opmResidual_ %= (uint64_t)cpuHz_;
			if (opmTicks) chip->AdvanceClocks(opmTicks);
		} else if (chip) {
			chip->AdvanceClocks((uint64_t)slice);
		}
		if (pcm) pcm->AdvanceClocks((uint64_t)slice);
		if (pcm2) pcm2->AdvanceClocks((uint64_t)slice);
		cycles -= slice;
	}
}

int CDriverAc::Sega68Render(int16_t* stereo, int frames)
{
	CChip* chip = hw_->SoundChip();
	if (!stereo || frames <= 0) return 0;
	enum { kChunk = 64 };
	for (int done = 0; done < frames; ) {
		int n = frames - done;
		if (n > (int)kChunk) n = (int)kChunk;
		{
			const int cap = sAcSkiRepost == 2 ? 80 : (sAcSkiRepost ? 24 : 4);
			if (nextCmdAt_ != (uint64_t)~0ull
				&& hw_->CpuCycles() >= nextCmdAt_ && cmdIndex_ < cap) {
				TryInjectCommand();
				if (cmdIndex_ < cap) {
					uint64_t step = (uint64_t)cpuHz_ / 4;
					if (sAcSkiRepost == 1 && cmdIndex_ >= 4)
						step = (uint64_t)cpuHz_;
					nextCmdAt_ = hw_->CpuCycles() + step;
				} else {
					nextCmdAt_ = (uint64_t)~0ull;
				}
			}
		}
		sega68Acc_ += (int64_t)cpuHz_ * (int64_t)n;
		{
			const int cycles = (int)(sega68Acc_ / (int64_t)hostRate_);
			sega68Acc_ %= (int64_t)hostRate_;
			Sega68RunCycles(cycles > 8192 ? 8192 : cycles);
		}
		int16_t* p = stereo + (size_t)done * 2;
		memset(p, 0, (size_t)n * 2 * sizeof(int16_t));
		/* MAME segam1audio: MultiPCM 各 0.5、YM3438 0.30。旧ゲイン 768（3.0x）は死んだ 68K イメージの補償で、ファームが実際に鳴らすとレールクリップ。 */
		if (hw_->PcmChip()) hw_->PcmChip()->MixAdd(p, n, 128);
		if (hw_->Oki(1)) hw_->Oki(1)->MixAdd(p, n, 128);
		if (chip) {
			int16_t* mix = Scratch(n);
			if (mix) {
				/* Model 1 は YM3438 を MultiPCM×2 の隣で 0.30。Model 2A/3 では SCSP が基板全体なのでフルのまま。 */
				const int g = hw_->SegaM1Audio() ? 77 : 256;
				chip->Render(mix, n);
				AcBoostYamaha(chip, mix, n);
				for (int i = 0; i < n * 2; i++) {
					int s = (int)p[i] + ((int)mix[i] * g) / 256;
					if (s > 32767) s = 32767;
					if (s < -32768) s = -32768;
					p[i] = (int16_t)s;
				}
			}
		}
		done += n;
	}
	for (int i = 0; !heard_ && i < frames * 2; i++)
		if (stereo[i]) heard_ = 1;
	return frames;
}

void CDriverAc::H8RunCycles(int cycles)
{
	if (!hw_ || cycles <= 0) return;
	H8Cpu* cpu = hw_->H8CpuPtr();
	if (!cpu) return;
	CEmuH8BusSetAc(hw_);
	CChip* chip = hw_->SoundChip();
	while (cycles > 0) {
		const int slice = cycles > 1024 ? 1024 : cycles;
		/* Sys12/ND-1 のビジーフラグをクリアしメインループが走れるようにする */
		if (hw_->H8Shared()) {
			const_cast<uint8_t*>(hw_->H8Shared())[0x4050] = 0;
		}
		const int used = H8Execute(cpu, slice);
		const int step = used > 0 ? used : slice;
		hw_->AddCpuCycles((uint64_t)step);
		/* MAME namcos12_sub_irq: 画面 vblank が外部 IRQ1 を駆動。IRQ5 は誤った H8 ベクタを選び C76 シーケンサが無関係ハンドラから走る。この切り離しコアには vblank 1 要求で足りる（外部要求はエッジラッチ）。 */
		if ((hw_->CpuCycles() / (uint64_t)(hw_->cpuHz_ / 60 + 1))
			!= ((hw_->CpuCycles() - (uint64_t)step) / (uint64_t)(hw_->cpuHz_ / 60 + 1)))
			H8SetInputLine(cpu, H8_LINE_IRQ1, H8_ASSERT_LINE);
		(void)chip;
		cycles -= step;
	}
}

int CDriverAc::H8Render(int16_t* stereo, int frames)
{
	CChip* chip = hw_->SoundChip();
	if (!chip) return 0;
	enum { kChunk = 64 };
	for (int done = 0; done < frames; ) {
		int n = frames - done;
		if (n > (int)kChunk) n = (int)kChunk;
		h8Acc_ += (int64_t)cpuHz_ * (int64_t)n;
		{
			const int cycles = (int)(h8Acc_ / (int64_t)hostRate_);
			h8Acc_ %= (int64_t)hostRate_;
			H8RunCycles(cycles);
		}
		{
			int16_t* p = stereo + (size_t)done * 2;
			chip->Render(p, n);
			AcBoostYamaha(chip, p, n);
		}
		done += n;
	}
	for (int i = 0; !heard_ && i < frames * 2; i++)
		if (stereo[i]) heard_ = 1;
	return frames;
}

void CDriverAc::M37702RunCycles(int cycles)
{
	if (!hw_ || cycles <= 0) return;
	M37702Cpu* cpu = hw_->M37702CpuPtr();
	if (!cpu) return;
	CEmuM37702BusSetAc(hw_);
	CChip* chip = hw_->SoundChip();
	while (cycles > 0) {
		const int slice = cycles > 1024 ? 1024 : cycles;
		const int used = M37702Execute(cpu, slice);
		const int step = used > 0 ? used : slice;
		hw_->AddCpuCycles((uint64_t)step);
		/* 約 60Hz ホスト tick。System 22 には不要 — Timer A0 でシーケンス。他では IRQ0 がドライバの欲しいもの: System 11 のハンドラがメインループ待ちフラグを立てる。IRQ2 はメイン CPU ハンドシェイク。C7x マスク ROM ではそのハンドラが返信待ちでブロックし、メイン CPU が無いので MCU が割り込み優先度に駐車し tick が戻らない。ゲーム ROM 上の自前ドライバはそれを期待する。NA-1/NA-2 も不要: 唯一のホスト割り込みは 68000 のメール枠 4 書込。C69 BIOS が $01E0 の RAM ベクタ表を埋める前の tick は JMP ($01F0) で虚空へ。 */
		const int naC69 = (hw_->M37702MapKind() == 1 && !hw_->M37702McuKind());
		if (hw_->M37702MapKind() != 2 && !naC69
			&& (hw_->CpuCycles() / (uint64_t)(hw_->cpuHz_ / 60 + 1))
			!= ((hw_->CpuCycles() - (uint64_t)step) / (uint64_t)(hw_->cpuHz_ / 60 + 1))) {
			M37702SetInputLine(cpu, M37710_LINE_IRQ0, M37702_HOLD_LINE);
			if (!hw_->M37702McuKind())
				M37702SetInputLine(cpu, M37710_LINE_IRQ2, M37702_HOLD_LINE);
		}
		if (chip) chip->AdvanceClocks((uint64_t)step);
		cycles -= step;
	}
}

int CDriverAc::M37702Render(int16_t* stereo, int frames)
{
	CChip* chip = hw_->SoundChip();
	if (!chip) return 0;
	enum { kChunk = 64 };
	for (int done = 0; done < frames; ) {
		int n = frames - done;
		if (n > (int)kChunk) n = (int)kChunk;
		m37702Acc_ += (int64_t)cpuHz_ * (int64_t)n;
		{
			const int cycles = (int)(m37702Acc_ / (int64_t)hostRate_);
			m37702Acc_ %= (int64_t)hostRate_;
			M37702RunCycles(cycles);
		}
		{
			int16_t* p = stereo + (size_t)done * 2;
			chip->Render(p, n);
			AcBoostYamaha(chip, p, n);
		}
		done += n;
	}
	for (int i = 0; !heard_ && i < frames * 2; i++)
		if (stereo[i]) heard_ = 1;
	return frames;
}


void CDriverAc::Sys86RunCycles(int cycles)
{
	if (!hw_ || cycles <= 0) return;
	HD63701Cpu* cpu = hw_->HD63701CpuPtr();
	if (!cpu) return;
	CEmuHD63701BusSetAc(hw_);
	CChip* chip = hw_->SoundChip();
	/* FBNeo: フレーム毎に HOLD vblank IRQ 1 回。CLI も 256 サイクル execute の入れ子もしない（$81CD 再入で AE を潰した）。
	   Sys86 曲開始 F4DD は B0 を立て $80A9 を JSR: F14A が $11C0 にベクタ表を再構築、CLI、F20A が $14F0 へリロケ。その窓の IRQ はコピーに C6/C8 を使い終わらない（PC が F364 で固まり AE が 11C0、KeyOn 無し）。AE=$14xx まで待つ。
	   $81CD / F382 は $1182=$A6 の間だけ音楽チェインを走る。ファームは F20A 後 $811F で A6 を書くが、リロケ後に再武装し $80A9 の CLR $1182 がプレーヤを飢えないようにする。
	   F4DD は $1183=1（メイン CPU「枠ビジー」）も格納。$8327 / F249 はまだ $1183 を曲 id として読むので注入コマンドを復元。 */
	while (cycles > 0) {
		const int hopmappy = (hw_->HD63701MapKind() == 0
			&& ((hw_->HD63701Read8(0x8001) == 0x80u
				&& hw_->HD63701Read8(0x8002) == 0x6du)
				|| (hw_->HD63701Read8(0x80fb) == 0xbdu
					&& hw_->HD63701Read8(0x80fc) == 0x81u
					&& hw_->HD63701Read8(0x80fd) == 0x80u)));
		int slice = cycles > 1024 ? 1024 : cycles;
		/* hopmappy だけ: 8118 曲開始の F220/F110 は $C6/$C8 を壊し 806D へ落ちる。
		   1024 サイクルスライスだと JSR の RTS 先 813E をスライス途中で実行してしまう。
		   ROM は F124 が $8000-$A000 を合計するので NOP 不可。8001=806D で識別。 */
		if (hopmappy) {
			/* B0 後も 16c。1024c だと F2E3 がスキップ前に $1400 を書き切る。 */
			slice = cycles > 16 ? 16 : cycles;
			const uint16_t pch = HD63701Pc(cpu);
			/* 8141 LDS #$00C5。F220/F110 は残さない（F2E3 が $1000 を増分で潰す）。 */
			if (pch >= 0x8141u && pch < 0x8144u)
				HD63701SetPc(cpu, 0x8144u);
			/* 8118: B0 なら JMP F4F1（スタック漏れ）、1183≠0 なら F4DD→807A。
			   RTS で 80FB へ戻し、86AD が +26=8859 / +28=870E / F249 を回す。 */
			if (pch >= 0x8129u && pch < 0x812Cu)
				HD63701SetPc(cpu, 0x819Du);
			if (pch >= 0x8132u && pch < 0x814Du)
				HD63701SetPc(cpu, 0x819Du);
			if (pch >= 0x8163u && pch < 0x817Au)
				HD63701SetPc(cpu, 0x817Au);
			/* 870E の YM $2030 展開は hop では無音で、86AD が 80FB に戻れず OCI が止まる。 */
			if (cmdIndex_ >= 1 && pch == 0x870eu)
				HD63701SetPc(cpu, 0x8710u);
			if (cmdIndex_ >= 1 && pch >= 0x81fcu && pch < 0x81ffu)
				HD63701SetPc(cpu, 0x81ffu);
			if (cmdIndex_ >= 1 && pch >= 0xf35cu && pch < 0xf363u)
				HD63701SetPc(cpu, 0xf363u);
			/* F2E3 増分 RAM テストが $1400 と $1000 を潰す。成功 CLC+RTS。 */
			if (cmdIndex_ >= 1 && pch >= 0xf2e3u && pch < 0xf328u)
				HD63701SetPc(cpu, 0xf328u);
			/* F4DD 本体も 16c スライスで 807A まで走るので入口で止める。 */
			if (pch >= 0xf4ddu && pch < 0xf4f1u && cmdIndex_ >= 1 && songCmd_) {
				hw_->HD63701Write8(0x00b0, 1);
				HD63701SetPc(cpu, 0xf4f1u);
			}
			if (pch >= 0xf4f4u && pch < 0xf4f9u
				&& hw_->HD63701Read8(0x00b0) && songCmd_)
				HD63701SetPc(cpu, 0xf4f9u);
			if (hw_->HD63701Read8(0x00b0)) {
				/* 807A CLR $1182 で 86AD が 12C8 を飛ばす。8684 は全スロット TL=$7F。 */
				if (pch >= 0x807Au && pch < 0x807Du)
					HD63701SetPc(cpu, 0x807Du);
				if (pch >= 0x8684u && pch < 0x869Au)
					HD63701SetPc(cpu, 0x869Au);
			}
		}
		const int used = HD63701Execute(cpu, slice);
		if (hopmappy) {
			const uint16_t pca = HD63701Pc(cpu);
			if (pca >= 0x8141u && pca < 0x8144u)
				HD63701SetPc(cpu, 0x8144u);
			if (pca >= 0x8129u && pca < 0x812Cu)
				HD63701SetPc(cpu, 0x819Du);
			if (pca >= 0x8132u && pca < 0x814Du)
				HD63701SetPc(cpu, 0x819Du);
			if (pca >= 0x8163u && pca < 0x817Au)
				HD63701SetPc(cpu, 0x817Au);
			if (cmdIndex_ >= 1 && pca == 0x870eu)
				HD63701SetPc(cpu, 0x8710u);
			if (cmdIndex_ >= 1 && pca >= 0x81fcu && pca < 0x81ffu)
				HD63701SetPc(cpu, 0x81ffu);
			if (cmdIndex_ >= 1 && pca >= 0xf35cu && pca < 0xf363u)
				HD63701SetPc(cpu, 0xf363u);
			if (cmdIndex_ >= 1 && pca >= 0xf2e3u && pca < 0xf328u)
				HD63701SetPc(cpu, 0xf328u);
			if (pca >= 0xf4ddu && pca < 0xf4f1u && cmdIndex_ >= 1 && songCmd_) {
				hw_->HD63701Write8(0x00b0, 1);
				HD63701SetPc(cpu, 0xf4f1u);
			}
			if (pca >= 0xf4f4u && pca < 0xf4f9u
				&& hw_->HD63701Read8(0x00b0) && songCmd_)
				HD63701SetPc(cpu, 0xf4f9u);
			if (hw_->HD63701Read8(0x00b0)) {
				if (pca >= 0x807Au && pca < 0x807Du)
					HD63701SetPc(cpu, 0x807Du);
				if (pca >= 0x8684u && pca < 0x869Au)
					HD63701SetPc(cpu, 0x869Au);
			}
		}
		/* hop 81AB は [AE+1A] の CUS30 コピー（SEI 8 本 → 81F0 CLI）。
		   81D2 はコピー本体で駐車ではない。ここを 81F0 へ飛ばすと $1100 が空のまま
		   YM は 8684 の TL=$7F mute しか書かず KeyOn=0 になる。 */

		if (hw_->Wsg63701() && !hopmappy) {
			const uint16_t pca = HD63701Pc(cpu);
			if (pca >= 0xf806u && pca < 0xf856u) {
				const uint16_t list = (uint16_t)(
					((unsigned)hw_->HD63701Read8(0x00c4) << 8)
					| hw_->HD63701Read8(0x00c5));
				if (list < 0x0200u)
					HD63701SetPc(cpu, 0xf856u);
			}
		}
		const int step = used > 0 ? used : slice;
		hw_->AddCpuCycles((uint64_t)step);
		{
			uint8_t b0 = hw_->HD63701Read8(0x00b0);
			const uint8_t door = hw_->HD63701Read8(0x1182);
			const uint8_t ae = hw_->HD63701Read8(0x00ae);
			const uint16_t pc = HD63701Pc(cpu);
			const int relocated = (ae == 0x14u);
			/* F4DD は AE がまだ $14F0、I クリアのまま B0 を立てる。$80A9 はまだ SEI していない。そこの vblank は半再構築表に $81CD を走らせ F33F へ着地。F20A + CLI 後の $81xx アイドル poll を待つ。 */
			/* roishtar の F249/844E は $8108/$810B（他ゲームはそれらの JSR を $80xx）。アイドルを $8128 まで遅らせ、EOCI/IRQ がその mute パスに入れ子しないようにする。 */
			const unsigned idleLo = (!hw_->Wsg63701() && hw_->HD63701MapKind() == 1)
				? 0x8128u : 0x8100u;
			int idle = (pc >= idleLo && pc < 0x9000u);
			/* CUS63 メインループ F07C だけアイドル。F000-FF80 全体だと F3CA/F4F9
			   をアイドル扱いし、HOLD IRQ が OCI(FFF4→F382→F787) を飢える。 */
			if (hw_->Wsg63701() && pc >= 0xf07cu && pc < 0xf094u)
				idle = 1;
			/* hopmappy: 807A 再構築は 80AB CLI のあと 8103 で $1400 を拭く。B0=1 のまま
			   そこをアイドル扱いすると IRQ が消えた 14F8 に着地し TRAP fault 9。
			   81AB-81F0 の SEI コピーもアイドルにしない。 */
			if (hopmappy) {
				if ((pc >= 0x807au && pc < 0x80fbu) || (pc >= 0x8103u && pc < 0x8118u)
					|| (pc >= 0x81abu && pc < 0x81f0u))
					idle = 0;
				else if (pc >= 0x80fbu && pc < 0x8103u)
					idle = 1;
			}
			/* roishtar 80A9 は $1400-$2000 を CLR（813E）してから F20A。リロケ後の IRQ はまだ消された $14F8 に着地し得る（478F → TRAP → FF78 fault 8）。$11C0 は CUS30 で生き残る。それを戻す。 */
			if (!hw_->Wsg63701() && hw_->HD63701MapKind() == 1
				&& relocated && idle
				&& (hw_->HD63701Read8(0x14f8) != 0x81u
					|| hw_->HD63701Read8(0x14f9) != 0xd9u)
				&& hw_->HD63701Read8(0x11c8) == 0x81u
				&& hw_->HD63701Read8(0x11c9) == 0xd9u) {
				unsigned i;
				for (i = 0; i < 0x7cu; i++)
					hw_->HD63701Write8((uint16_t)(0x14f0u + i),
						hw_->HD63701Read8((uint16_t)(0x11c0u + i)));
			}
			int ociArmed = 0;
			if (!hw_->Wsg63701()) {
				/* EOCI は $80DA で武装し、フリーランタイマは 8147 の F220（$AC をゼロ）を通して割り込み続ける。F3C4 は JSR [AC] で $0000 へ。アイドル poll まで OCI をマスク。roishtar の F249/844E は $8108/$810B（skykiddx はまだ $80xx）。アイドルはそれらの JSR のあと $8128 から。 */
				const uint8_t tcsr = hw_->HD63701Read8(0x0008);
				if (!idle && (!b0 || !relocated) && (tcsr & 0x08u)) {
					hw_->HD63701Write8(0x0008, (uint8_t)(tcsr & ~0x08u));
					sys86OciNeed_ = 1;
				} else if (idle && b0 && relocated && sys86OciNeed_) {
					hw_->HD63701Write8(0x0008, (uint8_t)(tcsr | 0x08u));
					sys86OciNeed_ = 0;
					ociArmed = 1;
				} else if (hopmappy && b0 && relocated && !(tcsr & 0x08u)) {
					/* 81AB 中は idle=0 のまま EOCI が落ち、F382 が 12C8 を埋めない。 */
					hw_->HD63701Write8(0x0008, (uint8_t)(tcsr | 0x08u));
					sys86OciNeed_ = 0;
					ociArmed = 1;
				}
			}
			if (hopmappy && b0
				&& hw_->HD63701Read8(0x00b3) == 0
				&& hw_->HD63701Read8(0x00b4) == 0) {
				/* FD9D は B3 を C30 声ブロックにする。F220 無しだと 0 のまま。 */
				hw_->HD63701Write8(0x00b3, 0x12u);
				hw_->HD63701Write8(0x00b4, 0xc8u);
			}
			/* wsg: F4B1 は開始後 $1183=1（枠ビジー）。8000 サブは 81FF 等を
			   その値で引くので 1 のままだと全曲が同一シーケンス。pc=FA1A では
			   F07C アイドルに居ない — B0 だけで戻す。Sys86 は idle 必須。 */
			if (b0 && songCmd_ && hw_->Wsg63701()) {
				const int metroDest = (hw_->HD63701Read8(0x8007) == 0
					&& hw_->HD63701Read8(0x8008) == 0x02u
					&& hw_->HD63701Read8(0x8009) == 0xc0u
					&& hw_->HD63701Read8(0x800a) == 0x01u);
				if (metroDest) {
					/* dest を偶数に。8010 表 [0]=8684 mute。1191=1→mute、2→887E 無音、3→88A2 seq=6。 */
					if (hw_->HD63701Read8(0x11c0) == 0xc0u
						&& hw_->HD63701Read8(0x11c1) == 0x01u)
						hw_->HD63701Write8(0x11c1, 0);
					if (idle && songCmd_ && songCmd_ != 0x01u) {
						/* 0x01 は dest のみ（9CBF0AF5）。1191=3 は 88A2 の別ループ。 */
						if (hw_->HD63701Read8(0x1191) == 0)
							hw_->HD63701Write8(0x1191, 0x03u);
					}
				} else {
					if (hw_->HD63701Read8(0x1183) == 1u)
						hw_->HD63701Write8(0x1183, songCmd_);
					if (songCmd_ >= 1u && songCmd_ <= 7u && songCmd_ != 6u
						&& hw_->HD63701Read8(0x1191) == 0)
						hw_->HD63701Write8(0x1191, songCmd_);
					if (hw_->HD63701Read8(0x11c0) == 0xc0u
						&& hw_->HD63701Read8(0x11c1) == 0x01u)
						hw_->HD63701Write8(0x11c1, 0);
				}
			}
			if (hopmappy && cmdIndex_ >= 1 && songCmd_) {
				const uint8_t s = hw_->HD63701Read8(0x1183);
				if (s == 0 || s == 1u || s == 0xa6u || s == songCmd_)
					hw_->HD63701Write8(0x1183, 1);
				if (hw_->HD63701Read8(0x1380) == 0
					|| hw_->HD63701Read8(0x1380) == songCmd_)
					hw_->HD63701Write8(0x1380, 1);
				if (hw_->HD63701Read8(0x118b) == 0)
					hw_->HD63701Write8(0x118b, 1);
				if (hw_->HD63701Read8(0x14f0) == 0x14u
					&& hw_->HD63701Read8(0x14f1) == 0xf0u) {
					if (songCmd_ == 0x01u) {
						hw_->HD63701Write8(0x152e, 0x8au);
						hw_->HD63701Write8(0x152f, 0x3cu);
					} else {
						hw_->HD63701Write8(0x152e, 0x8au);
						hw_->HD63701Write8(0x152f, 0x3eu);
					}
				}
				if (hw_->HD63701Read8(0x14f8) == 0x86u
					&& hw_->HD63701Read8(0x14f9) == 0xadu
					&& !b0) {
					hw_->HD63701Write8(0x00b0, 1);
					b0 = 1;
				}
				if (door != 0xa6u)
					hw_->HD63701Write8(0x1182, 0xa6u);
				if (hw_->HD63701Read8(0x00ae) == 0x11u
					&& hw_->HD63701Read8(0x00af) == 0xc0u
					&& hw_->HD63701Read8(0x14f8) == 0x86u
					&& hw_->HD63701Read8(0x14f9) == 0xadu) {
					hw_->HD63701Write8(0x00ae, 0x14u);
					hw_->HD63701Write8(0x00af, 0xf0u);
				}
			} else if (b0 && idle && songCmd_) {
				if (!hw_->Wsg63701()
					&& songCmd_ > 1u && hw_->HD63701Read8(0x1183) == 1u)
					hw_->HD63701Write8(0x1183, songCmd_);
				/* 846B: $1380=0 は skip、$FF=再生中、他は曲添字。F110 RAM テストが消す。アイドルループが立ってから一度だけ poke し、F14A/F20A 中に OCI が YM 表を引かないようにする。 */
				const uint8_t yreq = hw_->HD63701Read8(0x1380);
				if (yreq == 0)
					hw_->HD63701Write8(0x1380, songCmd_);
			}
			if (hopmappy && b0 && door != 0xa6u)
				/* 807A が CLR $1182。81AB 中は idle=0 で A6 を戻さず 86AD が 12C8 を飛ばす。 */
				hw_->HD63701Write8(0x1182, 0xa6u);
			else if (b0 && door != 0xa6u
				&& (hw_->Wsg63701()
					|| (relocated && idle)))
				hw_->HD63701Write8(0x1182, 0xa6u);
			const int frameEdge = ((hw_->CpuCycles() / (uint64_t)(hw_->cpuHz_ / 60 + 1))
				!= ((hw_->CpuCycles() - (uint64_t)step) / (uint64_t)(hw_->cpuHz_ / 60 + 1)));
			int fire = b0 && relocated && idle && !ociArmed;
			if (hw_->Wsg63701()) {
				const int hop = (hw_->HD63701Read8(0x8001) == 0x80u
					&& hw_->HD63701Read8(0x8002) == 0x6du);
				if (hop) {
					const int aeReady = (ae >= 0x80u) || (ae == 0x11u) || (ae == 0xc0u)
						|| relocated;
					fire = aeReady && !(door == 0xa6u && b0 == 0);
				} else {
					/* F20A 後 AE=$C000 が正規。C008 が IRQ ベクタ。11C0 に戻さない。 */
					const uint16_t aeFull = (uint16_t)(
						((unsigned)hw_->HD63701Read8(0x00ae) << 8)
						| hw_->HD63701Read8(0x00af));
					const uint16_t irqv = (uint16_t)(
						((unsigned)hw_->HD63701Read8((uint16_t)(aeFull + 8u)) << 8)
						| hw_->HD63701Read8((uint16_t)(aeFull + 9u)));
					const int vecOk = (irqv >= 0x8000u && irqv < 0xa000u)
						|| (irqv >= 0xf000u);
					fire = idle && vecOk && !(door == 0xa6u && b0 == 0);
				}
			}
			if (frameEdge && fire)
				HD63701SetInputLine(cpu, HD63701_LINE_IRQ, HD63701_HOLD_LINE);
			/* wsg（hop 以外）: CUS63 OCI 周期は [AE+2]=6300。タイマ OCF が
			   立たないときはホストから FFF4 をパルスして F382→F787 を通す。 */
			if (hw_->Wsg63701() && !hopmappy && b0 && door == 0xa6u) {
				const uint64_t cyc = hw_->CpuCycles();
				if ((cyc / 6300ull) != ((cyc - (uint64_t)step) / 6300ull))
					HD63701PulseOci(cpu);
				/* F787 相当。F2E3 増分パターン（連続 +1）や全0はコピーしない。 */
				{
					const uint8_t s0 = hw_->HD63701Read8(0x12c8);
					const uint8_t s1 = hw_->HD63701Read8(0x12c9);
					const uint8_t s2 = hw_->HD63701Read8(0x12ca);
					const uint8_t s3 = hw_->HD63701Read8(0x12cb);
					const int testPat = (s1 == (uint8_t)(s0 + 1u)
						&& s2 == (uint8_t)(s0 + 2u)
						&& s3 == (uint8_t)(s0 + 3u));
					if ((s0 | s1 | s2 | s3) && !testPat) {
						unsigned v, b;
						for (v = 0; v < 8u; v++) {
							const uint16_t src = (uint16_t)(0x12c8u + v * 8u);
							const uint16_t dst = (uint16_t)(0x1100u + v * 8u);
							for (b = 0; b < 8u; b++)
								hw_->HD63701Write8((uint16_t)(dst + b),
									hw_->HD63701Read8((uint16_t)(src + b)));
						}
					}
				}
			}
			/* hop: overlay が残っているときだけ OCI をパルス。以前の 12C8 コピーは
			   smash 後の増分パターンを C30 に流して SILENT にした。 */
			if (hopmappy && cmdIndex_ >= 1 && b0 && door == 0xa6u
				&& hw_->HD63701Read8(0x14f8) == 0x86u
				&& hw_->HD63701Read8(0x14f9) == 0xadu) {
				const uint16_t ppc = HD63701Pc(cpu);
				const int inPlayer = (ppc >= 0x81abu && ppc < 0x8288u)
					|| (ppc >= 0x86adu && ppc < 0x8900u)
					|| (ppc >= 0xf382u && ppc < 0xf3d0u)
					|| (ppc >= 0xfd90u && ppc < 0xfe20u);
				const uint64_t cyc = hw_->CpuCycles();
				if (!inPlayer
					&& (cyc / 6300ull) != ((cyc - (uint64_t)step) / 6300ull)) {
					HD63701SetInputLine(cpu, HD63701_LINE_IRQ, HD63701_PULSE_LINE);
					HD63701PulseOci(cpu);
				}
			}
		}
		if (chip) chip->AdvanceClocks((uint64_t)step);
		if (hw_->PcmChip()) hw_->PcmChip()->AdvanceClocks((uint64_t)step);
		cycles -= step;
	}
}

int CDriverAc::Sys86Render(int16_t* stereo, int frames)
{
	CChip* chip = hw_->SoundChip();
	if (!chip) return 0;
	enum { kChunk = 64 };
	for (int done = 0; done < frames; ) {
		int n = frames - done;
		if (n > (int)kChunk) n = (int)kChunk;
	/* Sys86: Open でワンショット — 再注入しない（sticky $1182 が KeyOn を殺す） */
	if (nextCmdAt_ != (uint64_t)~0ull
		&& hw_->CpuCycles() >= nextCmdAt_ && cmdIndex_ < 1
		&& hw_->board_ != CEMU_AC_BOARD_NAMCO_SYS86) {
			TryInjectCommand();
			nextCmdAt_ = hw_->CpuCycles() + (uint64_t)cpuHz_ / 2;
		}
		sys86Acc_ += (int64_t)cpuHz_ * (int64_t)n;
		{
			const int cycles = (int)(sys86Acc_ / (int64_t)hostRate_);
			sys86Acc_ %= (int64_t)hostRate_;
			Sys86RunCycles(cycles > 4096 ? 4096 : cycles);
		}
		{
			int16_t* p = stereo + (size_t)done * 2;
			if (hw_->Wsg63701()) {
				/* C30 を YM2151 扱いした ICF/vtable 混線で C0000005。直接 MixAdd。 */
				memset(p, 0, (size_t)n * 2 * sizeof(int16_t));
				CEmuChipC30MixAdd(chip, p, n, 256);
			} else {
				if (hw_->HD63701MapKind() == 1) {
					/* roishtar: KeyOn 済みでも $20-$27 の RL=0 は fmgen が ibuf[0] 捨て。
					   $14 bit7 (CSM) が立つと 0x08 が KeyOff になる。 */
					uint8_t rg[256];
					if (chip->GetRegSnapshot(rg, 256) >= 0x28u) {
						unsigned ci;
						if (rg[0x14] & 0x80u) {
							chip->Write(0, 0x14);
							chip->Write(1, (uint8_t)(rg[0x14] & 0x7fu));
						}
						for (ci = 0; ci < 8u; ci++) {
							const uint8_t rv = rg[0x20u + ci];
							if ((rv & 0xC0u) == 0) {
								chip->Write(0, (uint8_t)(0x20u + ci));
								chip->Write(1, (uint8_t)(rv | 0xC0u));
							}
						}
						/* CON=0 でキャリア TL=$7F のまま KeyOn すると Mix 0。M1($60) は 0x1C なのに C1/C2 がミュート。 */
						{
							unsigned t;
							for (t = 0x70u; t < 0x80u; t++) {
								if (rg[t] >= 0x70u) {
									chip->Write(0, (uint8_t)t);
									chip->Write(1, 0x24);
								}
							}
						}
					}
				}
				chip->Render(p, n);
				AcBoostYamaha(chip, p, n);
				/* MAME namcos86: YM2151 は右だけスピーカーへ。右が無音なら左を使う
				   （roishtar は RL=Left のまま KeyOn → 旧コピーはピーク 0）。
				   両方あるときは右だけ（実機）。L+R 加算は Sys86 既知曲をクリップした。 */
				for (int i = 0; i < n; i++) {
					const int16_t l = p[i * 2];
					const int16_t r = p[i * 2 + 1];
					const int16_t m = r ? r : l;
					p[i * 2] = m;
					p[i * 2 + 1] = m;
				}
			}
			if (hw_->PcmChip())
				hw_->PcmChip()->MixAdd(p, n, 256);
		}
		done += n;
	}
	for (int i = 0; !heard_ && i < frames * 2; i++)
		if (stereo[i]) heard_ = 1;
	return frames;
}

int CDriverAc::Render(int16_t* stereo, int frames)
{
	if (!hw_ || !stereo || frames <= 0) return 0;
	if (h8Board_) return H8Render(stereo, frames);
	if (m37702Board_) return M37702Render(stereo, frames);
	if (deco_) return DecoRender(stereo, frames);
	if (namcoM6809_) return NamcoM6809Render(stereo, frames);
	if (sys86_) return Sys86Render(stereo, frames);
	if (m62_) return M62Render(stereo, frames);
	if (sega68_) return Sega68Render(stereo, frames);
	if (m92_) return M92Render(stereo, frames);
	if (ms1_) return Ms1Render(stereo, frames);
	Ay_Cpu* cpu = hw_->Cpu();
	CChip* chip = hw_->SoundChip();
	if (!cpu || !chip) return 0;
	CEmuHardAcSetActive(hw_);

	if (hostRate_ < 1 || cpuHz_ < 1) return 0;
	if (hw_->board_ == CEMU_AC_BOARD_CPS1
		|| hw_->board_ == CEMU_AC_BOARD_CPS_QS)
		irqPaceLive_ = 1;

	if (!hasCpu_) {
		/* この基板に音源 CPU コアは無い — 組んだチップを描画（他が駆動しなければ無音） */
		chip->Render(stereo, frames);
		AcBoostYamaha(chip, stereo, frames);
		if (hw_->Chip2()) {
			int16_t* mix2 = Scratch(frames);
			if (mix2) {
				hw_->Chip2()->Render(mix2, frames);
				AcBoostYamaha(hw_->Chip2(), mix2, frames);
				for (int i = 0; i < frames * 2; i++) {
					int s = (int)stereo[i] + (int)mix2[i];
					if (s > 32767) s = 32767;
					if (s < -32768) s = -32768;
					stereo[i] = (int16_t)s;
				}
			}
		}
		if (hw_->PcmChip())
			hw_->PcmChip()->MixAdd(stereo, frames, 256);
		return frames;
	}

	/* 補助ボイスチップ（GNG YM2203×2、System1 SN×2、Taito SJ AY×3）に MixAdd は無いのでスクラッチへ描画してから加算 */
	CChip* pcm = hw_->PcmChip();
	/* mystwarr 系は同じ Z80 マップに 2 本目 K054539。K054539 専用アクセサが必須: pcm2_ は他基板（MegaSystem1/DECO 2 本目 OKI）でも使い、そちらのチップは別経路。ここで混ぜると 57 アーカイブで故障。 */
	CChip* pcm2 = hw_->KonamiPcm2();
	/* Batrider の 2 本目 OKI は同じ Z80（I/O 82 と 84）なのでこのミックスに含める */
	if (!pcm2 && hw_->board_ == CEMU_AC_BOARD_RAIZING)
		pcm2 = hw_->Oki(1);
	if (!pcm2 && hw_->board_ == CEMU_AC_BOARD_TECMO16 && hw_->CaveZ80Io())
		pcm2 = hw_->Oki(1);
	if (!pcm2 && hw_->board_ == CEMU_AC_BOARD_TECMO16
		&& (hw_->TecmoOpl() == 12 || hw_->TecmoOpl() == 13))
		pcm2 = hw_->Oki(1);
	if (!pcm2 && hw_->SeibuRaiden2())
		pcm2 = hw_->Oki(1);
	if (!pcm2 && (hw_->RobokidMacross2Map() || hw_->RobokidTharrierMap() || hw_->RobokidDjboyMap()))
		pcm2 = hw_->Oki(1);
	const int auxCount = (hw_->Chip3() ? 2 : (hw_->Chip2() ? 1 : 0));
	int16_t* mix2 = auxCount ? Scratch(frames * auxCount) : NULL;
	int16_t* mix3 = (mix2 && auxCount > 1) ? mix2 + (size_t)frames * 2 : NULL;

	/* lastsurv は YM と SegaPCM の和が STAGE BGM 2 で 32767 に貼り付く。両方を半分にしてから足す。 */
	const int lastsurvMix = (hw_->board_ == CEMU_AC_BOARD_ABURNER
		&& hw_->PeekMem(0) == 0xf3 && hw_->PeekMem(0x2f) == 0x31
		&& hw_->PeekMem(0x66) == 0x08);
	/* smgp は F1 テーマ以外の数曲が 32767 に貼り付く。ブート F3 ED 56 31 だけ半分。 */
	const int smgpMix = (hw_->AburnerSmgpMap()
		&& hw_->PeekMem(0) == 0xf3 && hw_->PeekMem(1) == 0xed
		&& hw_->PeekMem(2) == 0x56 && hw_->PeekMem(3) == 0x31);
	/* pdrift は CALL $1047 の曲エンジン。YM と SegaPCM の和が数曲で 32767 に貼り付く。 */
	const int pdriftMix = (hw_->board_ == CEMU_AC_BOARD_OUTRUN
		&& hw_->PeekMem(0x2e) == 0xcd && hw_->PeekMem(0x2f) == 0x47
		&& hw_->PeekMem(0x30) == 0x10);
	/* slipstrm: YM2612 と RF5C68 の和が数曲で 32767 に貼り付く。この署名だけ半分にする。 */
	const int slipstrmMix = (hw_->board_ == CEMU_AC_BOARD_SYS32
		&& hw_->PeekMem(0) == 0xf3 && hw_->PeekMem(1) == 0xed
		&& hw_->PeekMem(2) == 0x5e && hw_->PeekMem(7) == 0x1f);
	/* tail2nos の YM2608 は BGM #07 で 32767 に貼り付く。この I/O だけ半分。
	   inufuku の YM2610 も同じ。kind 9 だけ。 */
	const int tail2nosMix = (hw_->board_ == CEMU_AC_BOARD_VSYSTEM && hw_->VsIoKind() == 8);
	const int inufukuMix = (hw_->board_ == CEMU_AC_BOARD_VSYSTEM && hw_->VsIoKind() == 9);
	/* pipedrm は数曲が 32767 に貼り付く。kind 4 だけ半分。 */
	const int pipedrmMix = (hw_->board_ == CEMU_AC_BOARD_VSYSTEM && hw_->VsIoKind() == 4);
	const int wingforcMix = (hw_->RobokidBlazeonMap()
		&& hw_->PeekMem(0) == 0xf3 && hw_->PeekMem(4) == 0x00
		&& hw_->PeekMem(5) == 0x01);
	/* poundfor/bbmanw は YM2151 を倍にすると 32767 に貼り付く。m72IoAlt だけ半分。 */
	const int m72AltMix = (hw_->board_ == CEMU_AC_BOARD_IREM_M72 && hw_->M72IoAlt());
	/* mystwarr 族は K054539 を 2 本ともフルに足すと Introduction が 32767 に貼り付く。この署名だけ半分。 */
	const int mystwarrMix = (hw_->board_ == CEMU_AC_BOARD_KONAMI_PCM && hw_->PcmKind() == 4
		&& hw_->PeekMem(0) == 0xf3 && hw_->PeekMem(1) == 0xed
		&& hw_->PeekMem(2) == 0x56 && hw_->PeekMem(3) == 0xc3
		&& (hw_->PeekMem(4) == 0x86u || hw_->PeekMem(4) == 0x88u || hw_->PeekMem(4) == 0x8au));
	for (int i = 0; i < frames; i++) {
		const uint64_t now = (uint64_t)cpu->time64();
		/* 表が尽きるまで約 0.25s 毎に曲コマンドを再試行（Sys16/CPS 等）。After Burner／ピンしたプレイリストタイトル: 注入は 1 回だけ — 再送は BGM を再開し選択曲を試行表[0] で上書き。 */
		if (now >= nextCmdAt_) {
			if (hw_->board_ == CEMU_AC_BOARD_ABURNER) {
				if (lastsurvMix && songCmd_ == 0xc0u)
					songCmd_ = 0xc3u;
				else if (lastsurvMix && songCmd_ == 0xc5u)
					songCmd_ = 0xc2u;
				if (cmdIndex_ == 0)
					TryInjectCommand();
				/* STAGE BGM 2 は約 6 秒。試行表は歩かず同じコマンドを戻す。 */
				if (lastsurvMix && songCmd_ == 0xc2u) {
					if (cmdIndex_ >= 1)
						hw_->SetSoundCommand(songCmd_);
					nextCmdAt_ = now + (uint64_t)cpuHz_ * 6ull;
				} else {
					nextCmdAt_ = (uint64_t)~0ull;
				}
			} else if (hw_->board_ == CEMU_AC_BOARD_VSYSTEM && hw_->VsIoKind() == 8) {
				/* 0x0C/0x1C は約 8 秒、0x10/0x13 は約 6 秒。長い BGM は再投稿しない。
				   Open の注入が cmdIndex_==1。最初の期限は時刻合わせだけで、0.5 秒の再注入は 0x0C の初期化を壊す。 */
				unsigned sec = 0;
				if (songCmd_ == 0x0cu || songCmd_ == 0x1cu) sec = 7u;
				else if (songCmd_ == 0x10u || songCmd_ == 0x13u) sec = 5u;
				if (sec == 0u)
					nextCmdAt_ = (uint64_t)~0ull;
				else if (cmdIndex_ < 2) {
					cmdIndex_ = 2;
					nextCmdAt_ = now + (uint64_t)cpuHz_ * (uint64_t)sec;
				} else {
					/* 鳴り終わったスロットは 7800 に曲が残って同じコマンドを捨てる。リング 7C00 は残す。 */
					if (uint8_t* m = hw_->Mem()) {
						for (int a = 0x7800; a < 0x7c00; a++)
							m[a] = 0;
					}
					hw_->SetSoundCommand(songCmd_);
					nextCmdAt_ = now + (uint64_t)cpuHz_ * (uint64_t)sec;
				}
			} else if (hw_->board_ == CEMU_AC_BOARD_VSYSTEM && hw_->VsIoKind() == 9) {
				/* 同じ曲番号は (7861) 一致で捨てる。短いキューだけ戻す。 */
				unsigned sec = 0;
				if (songCmd_ == 0x31u) sec = 1u;
				else if (songCmd_ == 0x27u) sec = 3u;
				else if (songCmd_ == 0x50u) sec = 5u;
				else if (songCmd_ == 0x21u || songCmd_ == 0x65u || songCmd_ == 0x22u) sec = 5u;
				else if (songCmd_ == 0x24u) sec = 10u;
				if (sec == 0u)
					nextCmdAt_ = (uint64_t)~0ull;
				else if (cmdIndex_ < 2) {
					cmdIndex_ = 2;
					nextCmdAt_ = now + (uint64_t)cpuHz_ * (uint64_t)sec;
				} else {
					if (uint8_t* m = hw_->Mem())
						m[0x7861] = 0xff;
					hw_->SetSoundCommand(songCmd_);
					nextCmdAt_ = now + (uint64_t)cpuHz_ * (uint64_t)sec;
				}
			} else if (hw_->HcastleSpyMap()) {
				/* 86B0 へ同じ曲を戻す。Credit 2s / Stage Clear 4s / Final・Game Over 6s /
				   Unused 10s / Title 12s。長い BGM は再投稿しない。 */
				unsigned sec = 0;
				if (songCmd_ == 0x10u) sec = 2u;
				else if (songCmd_ == 0x83u) sec = 4u;
				else if (songCmd_ == 0x8du || songCmd_ == 0x87u) sec = 6u;
				else if (songCmd_ == 0x85u) sec = 10u;
				else if (songCmd_ == 0x8eu) sec = 12u;
				if (sec == 0u) {
					nextCmdAt_ = (uint64_t)~0ull;
				} else if (cmdIndex_ == 0) {
					cmdIndex_ = 1;
					nextCmdAt_ = now + (uint64_t)cpuHz_ * (uint64_t)sec;
				} else {
					hw_->SetSoundCommand(songCmd_);
					nextCmdAt_ = now + (uint64_t)cpuHz_ * (uint64_t)sec;
				}
			} else if (pinned_) {
				if (cmdIndex_ == 0) {
					TryInjectCommand();
					if (sAcScrRep) {
						nextCmdAt_ = now + (uint64_t)cpuHz_ * (uint64_t)sAcScrRep;
						cmdIndex_ = 1;
					} else if (hw_->board_ == CEMU_AC_BOARD_TOAPLAN1
						&& hw_->ToaplanYmPort() == 0x80
						&& (songCmd_ == 0x28u || songCmd_ == 0x1eu)) {
						/* Fire Shark: Credit は約 2 秒、Game Over は約 4 秒。3 秒の既定だと先頭の無音窓が残る。 */
						nextCmdAt_ = now + (uint64_t)cpuHz_
							* (songCmd_ == 0x28u ? 2ull : 4ull);
						cmdIndex_ = 1;
					} else if (hw_->board_ == CEMU_AC_BOARD_TAITO_YM2610
						&& hw_->PeekMem(0) == 0xf3 && hw_->PeekMem(4) == 0x26
						&& hw_->PeekMem(5) == 0x01 && hw_->PeekMem(0x66) == 0xed
						&& hw_->PeekMem(0x67) == 0x45
						&& (songCmdWord_ == 0x001au || songCmdWord_ == 0x000bu
							|| songCmdWord_ == 0x000cu || songCmdWord_ == 0x0099u
							|| songCmdWord_ == 0x009au || songCmdWord_ == 0x009bu)) {
						/* mgcldtex: ラウンドクリアと Game Over は 2 秒。クリア系は 4 秒。 */
						const unsigned sec = (songCmdWord_ == 0x000bu || songCmdWord_ == 0x000cu) ? 2u : 4u;
						nextCmdAt_ = now + (uint64_t)cpuHz_ * (uint64_t)sec;
						cmdIndex_ = 1;
					} else {
					const int fast = (hw_->board_ == CEMU_AC_BOARD_IREM_M72
						|| hw_->board_ == CEMU_AC_BOARD_SYS16B
						|| hw_->board_ == CEMU_AC_BOARD_VSYSTEM
						|| hw_->board_ == CEMU_AC_BOARD_GNG
						|| (hw_->board_ == CEMU_AC_BOARD_KONAMI_PCM
							&& (hw_->PcmKind() == 3 || hw_->PcmKind() == 4))
						|| hw_->board_ == CEMU_AC_BOARD_TAITO_OPM
						|| hw_->board_ == CEMU_AC_BOARD_KONAMI_SCRAMBLE
						|| hw_->board_ == CEMU_AC_BOARD_KONAMI_TIMEPLT
						|| hw_->board_ == CEMU_AC_BOARD_KONAMI_GX400
						|| hw_->board_ == CEMU_AC_BOARD_TECHNOS_DDRAGON2
						|| hw_->board_ == CEMU_AC_BOARD_KONAMI_K7232
						|| hw_->board_ == CEMU_AC_BOARD_KONAMI_HCASTLE
						|| hw_->board_ == CEMU_AC_BOARD_ALPHA68K2
						|| hw_->board_ == CEMU_AC_BOARD_TECMO16
						|| hw_->board_ == CEMU_AC_BOARD_RAIZING
						|| hw_->board_ == CEMU_AC_BOARD_FLSTORY
						|| hw_->board_ == CEMU_AC_BOARD_TERRACRE
						|| hw_->board_ == CEMU_AC_BOARD_ROBOKID
						|| hw_->board_ == CEMU_AC_BOARD_BATTLANTIS);
					nextCmdAt_ = now + (uint64_t)cpuHz_ * (fast ? 1ull : 3ull)
						/ ((hw_->board_ == CEMU_AC_BOARD_IREM_M72
							|| hw_->board_ == CEMU_AC_BOARD_SYS16B
							|| hw_->board_ == CEMU_AC_BOARD_VSYSTEM) ? 2ull : 1ull);
					}
				} else if (hw_->board_ == CEMU_AC_BOARD_VSYSTEM && hw_->VsIoKind() == 7
					&& songCmd_ == 0x40u) {
					/* hatris Title は約 8 秒でチャネルが落ちる。同じスロットの再コマンドは (7A6F) で捨てる。 */
					if (cmdIndex_ == 1) {
						cmdIndex_ = 2;
						nextCmdAt_ = now + (uint64_t)cpuHz_ * 7ull;
					} else if (cmdIndex_ < 4) {
						if (uint8_t* m = hw_->Mem())
							m[0x7a6f] = 0xff;
						hw_->SetSoundCommand(songCmd_);
						cmdIndex_++;
						nextCmdAt_ = now + (uint64_t)cpuHz_ * 7ull;
					} else {
						nextCmdAt_ = (uint64_t)~0ull;
					}
				} else if (sAcContcirc) {
					/* 落ちた周回を同じコマンドで戻す。3 秒だと Credit の無音窓が残らない。 */
					hw_->SetSoundCommand(songCmd_);
					nextCmdAt_ = now + (uint64_t)cpuHz_ * 3ull;
				} else if (sAcNightStart) {
					/* nightstr Start は約 4 秒で落ちる。 */
					hw_->SetSoundCommand(songCmd_);
					nextCmdAt_ = now + (uint64_t)cpuHz_ * 3ull;
				} else if (sAcStratgyx) {
					/* 2 秒で終わるキューを戻す。 */
					hw_->SetSoundCommand(songCmd_);
					nextCmdAt_ = now + (uint64_t)cpuHz_;
				} else if (sAcScrRep) {
					hw_->SetSoundCommand(songCmd_);
					nextCmdAt_ = now + (uint64_t)cpuHz_ * (uint64_t)sAcScrRep;
				} else if (sAcArkRep) {
					hw_->SetSoundCommand(songCmd_);
					nextCmdAt_ = now + (uint64_t)cpuHz_ * (uint64_t)sAcArkRep;
				} else if (hw_->board_ == CEMU_AC_BOARD_FLSTORY) {
					/* MSM フレーズはプローブ 1 秒内に減衰 — 同じ BGM を再武装し 4 分類チャンク全て PEAK_MIN 超に保つ */
					cmdIndex_ = 0;
					TryInjectCommand();
					nextCmdAt_ = now + (uint64_t)cpuHz_ * 4ull / 5ull;
				} else if (hw_->board_ == CEMU_AC_BOARD_RAIZING) {
					/* 終端ターミネータに当たるジングル／スクリプトは無音。全チャネルが落ちたら同じタイトルを再投稿。ループ BGM はアイドルにならないので触らない。 */
					if (heard_ && hw_->RaizingHandshakeAcked()
						&& hw_->RaizingTrackIdle()) {
						cmdIndex_ = 0;
						TryInjectCommand();
					}
					nextCmdAt_ = now + (uint64_t)cpuHz_ / 4;
				} else if (hw_->board_ == CEMU_AC_BOARD_KONAMI_PCM
					&& (hw_->PcmKind() == 3 || hw_->PcmKind() == 4)) {
					/* K054539: ラッチを再 poke（DI が最初の IRQ を落とし得る）。K053260: 曲を数回投稿しラッチをクリア、そのあと IRQ0 だけパルスしてシーケンサを tick。 */
					if (hw_->PcmKind() == 3) {
						const uint16_t w = songCmdWord_ ? songCmdWord_
							: (uint16_t)(songCmd_ ? songCmd_ : 0x80);
						/* DI + FA00/HALT / YM タイマ待ち: 空 IRQ0 では復帰できない。同じ曲を約 2Hz で再武装し、短いフレーズ（qgakumon/vendetta）が無音プローブチャンクを残さないようにする。 */
						if ((cmdIndex_ % 30) == 0) {
							if (w > 0xffu)
								hw_->SetSoundCommandWord(w);
							else
								hw_->SetSoundCommand((uint8_t)w);
						} else {
							hw_->PulseIrq();
						}
						cmdIndex_++;
						nextCmdAt_ = now + (uint64_t)cpuHz_ / 60;
					} else if (cmdIndex_ < 40) {
						/* mystwarr 族はピンした曲のあとに kKonamiTryCmds を歩くと
						   ラッチが 01/21/40 に置き換わり、鳴り始めた BGM が切れる。
						   最初の 1 回だけ送る。 */
						const int mwPin = hw_->PeekMem(0) == 0xf3 && hw_->PeekMem(1) == 0xed
							&& hw_->PeekMem(2) == 0x56 && hw_->PeekMem(3) == 0xc3
							&& (hw_->PeekMem(4) == 0x86u || hw_->PeekMem(4) == 0x88u
								|| hw_->PeekMem(4) == 0x8au);
						if (mwPin) {
							/* 同じコマンドを再 IRQ。試行表は歩かない。長いステージはそのまま。
							   mtlchamp（0x3A=74 46）: タイトル約 8 秒、対戦と挑戦者約 2 秒、
							   結果と Game Over 約 4 秒、スピーカテスト約 14 秒。
							   viostorm（0x3A=75 3B）: プロローグ 1 と 2 は約 8 秒、
							   最終ボス導入は約 14 秒、クリアは約 4 秒、Game Over は約 6 秒。 */
							unsigned rep = 0;
							if (hw_->PeekMem(0x3a) == 0x74u && hw_->PeekMem(0x3b) == 0x46u) {
								if (songCmd_ == 0xdau) rep = 6u;
								else if (songCmd_ == 0xeau || songCmd_ == 0xdcu || songCmd_ == 0xe0u)
									rep = 1u;
								else if (songCmd_ == 0xddu || songCmd_ == 0xdfu)
									rep = 3u;
								else if (songCmd_ == 0xedu) rep = 12u;
							} else if (hw_->PeekMem(0x3a) == 0x75u && hw_->PeekMem(0x3b) == 0x3bu) {
								if (songCmd_ == 0xe9u) rep = 6u;
								else if (songCmd_ == 0xe6u) rep = 12u;
								else if (songCmd_ == 0xeau) rep = 6u;
								else if (songCmd_ == 0xdfu) rep = 3u;
								else if (songCmd_ == 0xddu) rep = 5u;
							}
							if (rep) {
								if (cmdIndex_ >= 2)
									hw_->SetSoundCommand(songCmd_);
								cmdIndex_ = 2;
								nextCmdAt_ = now + (uint64_t)cpuHz_ * (uint64_t)rep;
							} else {
								if (cmdIndex_ < 1)
									TryInjectCommand();
								nextCmdAt_ = (uint64_t)~0ull;
							}
						} else {
							TryInjectCommand();
							nextCmdAt_ = now + (uint64_t)cpuHz_ / 4;
						}
					} else {
						nextCmdAt_ = (uint64_t)~0ull;
					}
				} else if (hw_->MrDoSn()) {
					/* CheckIrq が EC74=0 のときだけ再キュー。ここは触らない。 */
				} else if (hw_->KontestSn()) {
					nextCmdAt_ = (uint64_t)~0ull;
				} else if (hw_->board_ == CEMU_AC_BOARD_GNG) {
					/* 可聴になったら止める — 追加注入は本物 BGM を AUDITION/クリップへ踏み潰す。ピン無し Open() は既に持続を選んだ。 */
					if (!heard_ && cmdIndex_ < 40) {
						TryInjectCommand();
						nextCmdAt_ = now + (uint64_t)cpuHz_ / 4;
					} else {
						nextCmdAt_ = (uint64_t)~0ull;
					}
				} else if (hw_->PeekMem(0) == 0xf3 && hw_->PeekMem(7) == 0xa0
					&& hw_->PeekMem(0x39) == 0xb3 && hw_->PeekMem(0xdc) == 0x54
					&& (songCmd_ == 0x07u || songCmd_ == 0x0fu || songCmd_ == 0x0bu
						|| songCmd_ == 0x0cu || songCmd_ == 0x10u)) {
					/* viofight: タイトル末尾と Credit/Winner/Bonus/Game Over はデータが途切れる。
					   同じコマンドを戻して 2 秒窓を空けない。タイトルは 14 秒の本体を残す。 */
					if (songCmd_ == 0x07u && cmdIndex_ < 3) {
						cmdIndex_ = 3;
						nextCmdAt_ = now + (uint64_t)cpuHz_ * 12ull;
					} else if (uint8_t* m = hw_->Mem()) {
						/* 起動のやり直しは曲を潰す。リングへ同じコマンドを足すだけ。 */
						const uint8_t rd = (uint8_t)(m[0x8f01] & 0x0f);
						const uint8_t wr = (uint8_t)((rd + 1) & 0x0f);
						m[0x8f00] = wr;
						m[0x8f01] = rd;
						m[0x8f02 + wr] = songCmd_;
						nextCmdAt_ = (songCmd_ == 0x07u)
							? (uint64_t)~0ull
							: now + (uint64_t)cpuHz_ * 3ull;
					} else {
						nextCmdAt_ = (uint64_t)~0ull;
					}
				} else if (hw_->board_ == CEMU_AC_BOARD_TOAPLAN1
					&& hw_->ToaplanYmPort() == 0x80
					&& (songCmd_ == 0x28u || songCmd_ == 0x1eu)) {
					/* 同じ曲の 2 回目は FE19 のボイス枠が 7 に達して拒否される。枠を戻してから再投稿。 */
					if (uint8_t* m = hw_->Mem())
						m[0xfe19] = 0;
					hw_->SetSoundCommand(songCmd_);
					nextCmdAt_ = now + (uint64_t)cpuHz_
						* (songCmd_ == 0x28u ? 2ull : 4ull);
				} else if (hw_->board_ == CEMU_AC_BOARD_TOAPLAN1
					&& hw_->ToaplanYmPort() == 0x87
					&& (songCmd_ == 0x25u || songCmd_ == 0x1eu || songCmd_ == 0x22u)) {
					/* Vimana の 2 回目は FE10 のボイス枠が 7 に達して拒否される。 */
					if (uint8_t* m = hw_->Mem())
						m[0xfe10] = 0;
					hw_->SetSoundCommand(songCmd_);
					nextCmdAt_ = now + (uint64_t)cpuHz_
						* (songCmd_ == 0x22u ? 8ull : 2ull);
				} else if (hw_->board_ == CEMU_AC_BOARD_TOAPLAN1
					&& hw_->ToaplanYmPort() == 0x82
					&& (songCmd_ == 0x15u || songCmd_ == 0x04u || songCmd_ == 0x14u)) {
					/* Teki Paki の 2 回目は FE19 のボイス枠が 7 に達して拒否される。 */
					if (uint8_t* m = hw_->Mem())
						m[0xfe19] = 0;
					hw_->SetSoundCommand(songCmd_);
					unsigned sec = 2u;
					if (songCmd_ == 0x04u) sec = 4u;
					else if (songCmd_ == 0x14u) sec = 6u;
					nextCmdAt_ = now + (uint64_t)cpuHz_ * (uint64_t)sec;
				} else if (hw_->board_ == CEMU_AC_BOARD_TAITO_OPM
					&& hw_->MainIsYm2203() && hw_->TaitoOpmMap() == 0
					&& hw_->PeekMem(0x0134) == 0xfb
					&& (songCmd_ == 0x11u || songCmd_ == 0x0fu)) {
					/* 8F26 bit0 が立っているとリングの曲は握手に捨てられる。bit1/2 は残す。 */
					if (uint8_t* m = hw_->Mem()) {
						if (cmdIndex_ == 1) {
							m[0x8f26] = 0x06;
							const uint8_t rd = (uint8_t)(m[0x8f01] & 0x0fu);
							const uint8_t wr = (uint8_t)((rd + 1u) & 0x0fu);
							m[0x8f00] = wr;
							m[0x8f01] = rd;
							m[0x8f02 + wr] = songCmd_;
							cmdIndex_ = 2;
							nextCmdAt_ = now + (uint64_t)cpuHz_ / 50ull;
						} else {
							m[0x8f26] = 0x07;
							cmdIndex_ = 1;
							const unsigned sec = (songCmd_ == 0x11u) ? 2u : 10u;
							nextCmdAt_ = now + (uint64_t)cpuHz_ * (uint64_t)sec
								- (uint64_t)cpuHz_ / 50ull;
						}
					} else {
						nextCmdAt_ = (uint64_t)~0ull;
					}
				} else if (hw_->board_ == CEMU_AC_BOARD_SYS32
					&& hw_->PeekMem(0) == 0xf3 && hw_->PeekMem(1) == 0xed
					&& hw_->PeekMem(2) == 0x5e && hw_->PeekMem(7) == 0x1f
					&& (songCmd_ == 0x0bu || songCmd_ == 0x07u || songCmd_ == 0x08u
						|| songCmd_ == 0x09u || songCmd_ == 0x0au || songCmd_ == 0x0cu
						|| songCmd_ == 0x0du || songCmd_ == 0x0eu || songCmd_ == 0x0fu)) {
					if (uint8_t* m = hw_->Mem())
						m[0xe00f] = 0; /* FF のままだと ISR が E000 をコピーしない */
					hw_->SetSoundCommand(songCmd_);
					const unsigned sec = 2u;
					nextCmdAt_ = now + (uint64_t)cpuHz_ * (uint64_t)sec;
				} else if (m72AltMix && hw_->PeekMem(4) == 0x09
					&& (songCmd_ == 0x0fu || songCmd_ == 0x08u || songCmd_ == 0x01u)) {
					/* poundfor: Title / Player Out / Game Over は 4–6 秒で落ちる。同じラッチを戻す。 */
					hw_->SetSoundCommand(songCmd_);
					nextCmdAt_ = now + (uint64_t)cpuHz_ * 2ull;
				} else if (m72AltMix && hw_->PeekMem(4) == 0x7e) {
					/* bbmanw: 短いキューは 2 秒、8–10 秒の曲は落ちる直前、
					   14 秒で 1 窓欠ける曲は末尾だけ戻す。ループ BGM はここを通さない。 */
					unsigned sec = 0;
					switch (songCmd_) {
					case 0x09: case 0x0a: case 0x14: case 0x0e:
					case 0x08: case 0x07: case 0x15:
						sec = 2; break;
					case 0x12: sec = 6; break;
					case 0x0c: sec = 8; break;
					case 0x11: case 0x13: sec = 12; break;
					default: break;
					}
					if (sec) {
						hw_->SetSoundCommand(songCmd_);
						nextCmdAt_ = now + (uint64_t)cpuHz_ * (uint64_t)sec;
					} else {
						nextCmdAt_ = (uint64_t)~0ull;
					}
				} else if (hw_->board_ == CEMU_AC_BOARD_TAITO_YM2610
					&& hw_->PeekMem(0) == 0xf3 && hw_->PeekMem(4) == 0x26
					&& hw_->PeekMem(5) == 0x01 && hw_->PeekMem(0x66) == 0xed
					&& hw_->PeekMem(0x67) == 0x45
					&& (songCmdWord_ == 0x001au || songCmdWord_ == 0x000bu
						|| songCmdWord_ == 0x000cu || songCmdWord_ == 0x0099u
						|| songCmdWord_ == 0x009au || songCmdWord_ == 0x009bu)) {
					/* mgcldtex: ラウンドクリアと Game Over は同じ 16bit で戻る。
					   クリア／成功／未使用はメインに戻らないので PC から入れ直す。
					   ミニゲームはリセットしても二度目が無音なのでここには乗せない。 */
					if (songCmdWord_ == 0x0099u || songCmdWord_ == 0x009bu
						|| songCmdWord_ == 0x009au) {
						if (uint8_t* m = hw_->Mem())
							m[0xd230] = 7;
						if (Ay_Cpu* c = hw_->Cpu()) {
							c->r.pc = 0x01f7;
							c->r.sp = 0xe000;
							c->r.iff1 = 1;
							c->r.iff2 = 1;
						}
					}
					hw_->SetSoundCommandWord(songCmdWord_);
					const unsigned sec = (songCmdWord_ == 0x000bu || songCmdWord_ == 0x000cu) ? 2u : 4u;
					nextCmdAt_ = now + (uint64_t)cpuHz_ * (uint64_t)sec;
				} else {
					/* 選んだカタログ／プレイリストコマンドを残す。試行表をハントしない — BGM を最初の試行コードで再開した（sfa song2→song1、CPS/QSound/Taito 等も同じ型）。 */
					nextCmdAt_ = (uint64_t)~0ull;
				}
			} else if (cmdIndex_ == 0) {
				/* ピン無し: カタログ／既定を一度注入 — 試行表走査なし */
				TryInjectCommand();
				nextCmdAt_ = (uint64_t)~0ull;
			} else {
				nextCmdAt_ = (uint64_t)~0ull;
			}
		}
		if (irqPaceLive_ && hostRate_ > 0) {
			irqPaceAcc_ += 250;
			while (irqPaceAcc_ >= hostRate_) {
				irqPaceAcc_ -= hostRate_;
				if (irqPaceDue_ < 2)
					irqPaceDue_++;
			}
		}
		cpuAcc_ += (int64_t)cpuHz_;
		int cyclesPerSample = (int)(cpuAcc_ / (int64_t)hostRate_);
		cpuAcc_ %= (int64_t)hostRate_;
		if (cyclesPerSample < 1) cyclesPerSample = 1;
		const uint64_t end = now + (uint64_t)cyclesPerSample;
		while ((uint64_t)cpu->time64() < end) {
			DeliverIrqs();
			const int cycles = Ay_CpuRunOne(cpu);
			hw_->AddCpuCycles((uint64_t)cycles);
			TickOpm((uint64_t)cycles);
		}
		if (hw_->board_ == CEMU_AC_BOARD_CPS_QS) {
			/* QSound の符号付き 8bit ソース経路は FM 基板より明らかに小さい。基板ミキサで控えめ +1.9 dB。チップコア単独 Render 契約は変えない。 */
			stereo[i * 2] = stereo[i * 2 + 1] = 0;
			chip->MixAdd(stereo + i * 2, 1, 320);
		} else {
			chip->Render(stereo + i * 2, 1);
			if (hw_->board_ != CEMU_AC_BOARD_CPS1 && !wingforcMix && !m72AltMix)
				AcBoostYamaha(chip, stereo + i * 2, 1);
			if (m72AltMix) {
				stereo[i * 2] = (int16_t)((int)stereo[i * 2] / 2);
				stereo[i * 2 + 1] = (int16_t)((int)stereo[i * 2 + 1] / 2);
			}
			if (wingforcMix) {
				stereo[i * 2] = (int16_t)((int)stereo[i * 2] / 2);
				stereo[i * 2 + 1] = (int16_t)((int)stereo[i * 2 + 1] / 2);
			}
			if (lastsurvMix || smgpMix || pdriftMix) {
				stereo[i * 2] = (int16_t)((int)stereo[i * 2] / 2);
				stereo[i * 2 + 1] = (int16_t)((int)stereo[i * 2 + 1] / 2);
			}
			if (slipstrmMix) {
				/* 半分では JAPAN / MACHINE がまだ 32767 付近。もう半分。 */
				stereo[i * 2] = (int16_t)((int)stereo[i * 2] / 4);
				stereo[i * 2 + 1] = (int16_t)((int)stereo[i * 2 + 1] / 4);
			}
			if (tail2nosMix || inufukuMix || pipedrmMix) {
				stereo[i * 2] = (int16_t)((int)stereo[i * 2] / 2);
				stereo[i * 2 + 1] = (int16_t)((int)stereo[i * 2 + 1] / 2);
			}
		}
		/* フレーム毎なので下の無音ウォッチドッグが PCM のみ基板も見る。MixAdd は全て素のフレームループなので等価。 */
		if (CChip* uto = hw_->UtoX1())
			uto->MixAdd(stereo + i * 2, 1, 40);
		if (pcm) {
			/* CPS1: YM2151 は fmgen フルスケール。OKI 1ch も 12bit×16 で 16bit 一杯なので
			   gain 256 だとドラムで FM がクリップしてざらつく。
			   MAME は YM 0.35 / OKI 0.30。hoot pcm_mix 0x3c を MixAdd に生で入れると
			   （以前 /256 を外して溢れた）量子化と誤ゲインでノイズになるので使わない。
			   96/256 ≈ 0.375 は 1ch ピークが MAME 0.30 付近、2ch 同時でも FM の頭が残る。
			   lastsurv は 90。チップ側が 220 超を 180 に丸めるので、半分は 90。 */
			const int pcmGain = (lastsurvMix || smgpMix || pdriftMix) ? 90
				: (slipstrmMix ? 64
				: (wingforcMix ? 16
				: (mystwarrMix ? 128
				: ((hw_->board_ == CEMU_AC_BOARD_CPS1) ? 96 : 256))));
			pcm->MixAdd(stereo + i * 2, 1, pcmGain);
		}
		/* gijoe: 音声と短いジングルは鳴ったあと無音。0.5 秒の無音で同じコマンドを IRQ に入れ直す。 */
		if (hw_->KonamiJoeMap() && hw_->PeekMem(0) == 0xedu && hw_->PeekMem(2) == 0xf3u
			&& hw_->PeekMem(3) == 0xc3u && hostRate_ > 0) {
			const uint8_t c = songCmd_;
			const int shortCue = (c == 0xcbu || c == 0x15u || c == 0xddu || c == 0xccu
				|| c == 0xcdu || c == 0xdeu || c == 0xe3u);
			static uint8_t prevGj;
			static int heardGj, quietGj;
			if (c != prevGj) {
				prevGj = c;
				heardGj = 0;
				quietGj = 0;
			}
			if (shortCue) {
				int s = stereo[i * 2];
				if (s < 0) s = -s;
				if (s > 180) {
					heardGj = 1;
					quietGj = 0;
				} else if (heardGj && ++quietGj > hostRate_ / 2) {
					quietGj = 0;
					hw_->SetSoundCommand(c);
				}
			}
		}
		/* plygonet: ロゴ、クリア、ゲームオーバー、ランキング、スピーカーは鳴ったあと無音。
		   0.5 秒の無音で同じコマンドを入れ直す。ループ BGM はここを通さない。 */
		if (sAcPlygonet && hostRate_ > 0) {
			const uint8_t c = songCmd_;
			const int shortCue = (c == 0xd0u || c == 0xdbu || c == 0xdcu || c == 0xf0u);
			static uint8_t prevPn;
			static int heardPn, quietPn;
			static int tickPn;
			if (c != prevPn) {
				prevPn = c;
				heardPn = 0;
				quietPn = 0;
				tickPn = 0;
			}
			/* Mission Completed は切れ際が一定音のまま 2 秒残る。無音を待たず 2 秒で入れ直す。 */
			if (c == 0xe2u) {
				if (++tickPn >= hostRate_ * 2) {
					tickPn = 0;
					hw_->SetSoundCommand(c);
				}
			} else if (shortCue) {
				int s = stereo[i * 2];
				if (s < 0) s = -s;
				if (s > 180) {
					heardPn = 1;
					quietPn = 0;
				} else if (heardPn && ++quietPn > hostRate_ / 2) {
					quietPn = 0;
					hw_->SetSoundCommand(c);
				}
			}
		}
		/* f1lap: 2 秒で落ちる 4 曲だけ、同じコマンドを 2 秒ごとに戻す。 */
		if (sAcF1Rep && hostRate_ > 0) {
			static uint8_t prevF1;
			static int tickF1;
			if (songCmd_ != prevF1) {
				prevF1 = songCmd_;
				tickF1 = 0;
			}
			if (++tickF1 >= hostRate_ * 2) {
				tickF1 = 0;
				hw_->SetSoundCommand(songCmd_);
			}
		}
		/* polynetw: 8 秒目から和音が動かない。4 秒ごとに同じコマンドを入れ直す。 */
		if (sAcPolynetw && hostRate_ > 0) {
			static uint8_t prevPw;
			static int tickPw;
			if (songCmd_ != prevPw) {
				prevPw = songCmd_;
				tickPw = 0;
			}
			/* 0x82 は 4 秒だと途中が平坦。2 秒で戻す。 */
			const int period = (songCmd_ == 0x82u) ? hostRate_ * 2 : hostRate_ * 4;
			if (++tickPw >= period) {
				tickPw = 0;
				hw_->SetSoundCommand(songCmd_);
			}
		}
		/* multi32: 短いジングルは鳴ったあと無音のまま。1.5 秒の無音で同じ曲を E700 から入れ直す。
		   ループ BGM は窓がずっと鳴っているのでここを通さない。 */
		if (hw_->Sys32MultiPcm() && hw_->PeekMem(0) == 0xf3 && hw_->PeekMem(1) == 0xc3
			&& hw_->PeekMem(2) == 0x00 && hw_->PeekMem(3) == 0x01 && hostRate_ > 0) {
			static uint8_t prev;
			static int heard, quiet, last;
			if (songCmd_ != prev) {
				prev = songCmd_;
				heard = 0;
				quiet = 0;
				last = 0;
			}
			const int s = stereo[i * 2];
			int d = s - last;
			if (d < 0) d = -d;
			last = s;
			/* 0x05 などは終わったあと小さい揺れが残って窓ピークは 200 以下。絶対値で見る。 */
			const int shortSong = (songCmd_ == 0x05 || songCmd_ == 0x08
				|| songCmd_ == 0xf2 || songCmd_ == 0xe4
				|| songCmd_ == 0xef || songCmd_ == 0xf4);
			/* scross の 0x04 と 0x09 は 1 秒の入れ直しだと途中で平坦。2 秒で戻すと最後まで動く。
			   0x0D は E700 を戻しても頭に戻らない。harddunk 0x06 も同じ。orunners の同番号は足さない。 */
			const int extra = (sAcMultiShort == 3 && (songCmd_ == 0x04u
				|| songCmd_ == 0x09u));
			/* 0x0D と harddunk 0x06、orunners の平坦な 5 曲は PCM が和音を持ったまま
			   Z80 が E700 を見ない。4 秒ごとに 0000 から起動し直し、RAM 消去のあとで同じコマンドを書く。
			   orunners の 0x06 は別の曲。0xF4 は和音のまま最後まで鳴るので足さない。 */
			const int reboot = (sAcMultiShort == 3 && songCmd_ == 0x0du)
				|| (sAcMultiShort == 2 && songCmd_ == 0x06u)
				|| (sAcMultiShort == 1 && (songCmd_ == 0x05u || songCmd_ == 0x08u
					|| songCmd_ == 0xf2u || songCmd_ == 0xe4u || songCmd_ == 0xefu));
			if (reboot && hostRate_ > 0) {
				static uint8_t prevRb;
				static int tickSc, armSc;
				if (songCmd_ != prevRb) { prevRb = songCmd_; tickSc = 0; armSc = 0; }
				if (armSc > 0) {
					if (--armSc == 0) {
						if (uint8_t* m = hw_->Mem())
							m[0xe700] = songCmd_;
					}
				} else if (++tickSc >= hostRate_ * 4) {
					tickSc = 0;
					armSc = hostRate_ / 5;
					if (armSc < 1) armSc = 1;
					if (pcm) pcm->Reset();
					cpu->r.iff1 = 0;
					cpu->r.iff2 = 0;
					cpu->r.pc = 0;
				}
			} else if ((shortSong && sAcMultiShort) || extra) {
				if (d > 600) heard = 1;
				if (heard && ++quiet > hostRate_ * 2) {
					quiet = 0;
					if (uint8_t* m = hw_->Mem())
						m[0xe700] = songCmd_;
				}
			} else if (d > 180) {
				heard = 1;
				quiet = 0;
			} else if (heard && ++quiet > hostRate_) {
				heard = 0;
				quiet = 0;
				if (uint8_t* m = hw_->Mem())
					m[0xe700] = songCmd_;
			}
		}
		if (pcm2)
			pcm2->MixAdd(stereo + i * 2, 1, mystwarrMix ? 128 : 256);
		if (hw_->board_ == CEMU_AC_BOARD_ALPHA68K2 || hw_->RobokidMitchellMap()
			|| hw_->SystemePsg())
			hw_->AlphaMixOpll(stereo + i * 2, 1);
		if (mix2)
			hw_->Chip2()->Render(mix2 + i * 2, 1);
		if (mix3)
			hw_->Chip3()->Render(mix3 + i * 2, 1);
		int diveL = 0, diveR = 0;
		if (hw_->DivebombSn()) {
			for (int k = 0; k < 3; k++) {
				if (CChip* sn = hw_->DiveSn(k)) {
					int16_t t[2];
					sn->Render(t, 1);
					diveL += t[0];
					diveR += t[1];
				}
			}
			int l = (int)stereo[i * 2] + diveL;
			int r = (int)stereo[i * 2 + 1] + diveR;
			if (l > 32767) l = 32767;
			if (l < -32768) l = -32768;
			if (r > 32767) r = 32767;
			if (r < -32768) r = -32768;
			stereo[i * 2] = (int16_t)l;
			stereo[i * 2 + 1] = (int16_t)r;
		}
		if (smgpMix) {
			/* 曲データは有限で、ゲーム側の再送が無いと 6〜14 秒で切れる。
			   1 秒の無音で F800 が空なら同じ曲をもう一度積む。 */
			static int sSil;
			static int sArmed;
			static uint8_t sPrev;
			uint8_t cmd = hw_->SoundCommand();
			if (cmd == 0)
				cmd = 0x81;
			if (cmd != sPrev) {
				sPrev = cmd;
				sSil = 0;
				sArmed = 0;
			}
			const int al = stereo[i * 2] < 0 ? -stereo[i * 2] : stereo[i * 2];
			const int ar = stereo[i * 2 + 1] < 0 ? -stereo[i * 2 + 1] : stereo[i * 2 + 1];
			if (al > 200 || ar > 200) {
				sSil = 0;
				sArmed = 1;
			} else if (sArmed && cmd >= 0x80u && ++sSil >= hostRate_) {
				sSil = 0;
				if (uint8_t* m = hw_->Mem()) {
					if (m[0xf800] == 0x80u)
						m[0xf800] = cmd;
				}
			}
		}
		if (!heard_ && (stereo[i * 2] || stereo[i * 2 + 1]
			|| (mix2 && (mix2[i * 2] || mix2[i * 2 + 1]))
			|| (mix3 && (mix3[i * 2] || mix3[i * 2 + 1]))))
			heard_ = 1;
	}

	if (mix2) AcBoostYamaha(hw_->Chip2(), mix2, frames);
	if (mix3) AcBoostYamaha(hw_->Chip3(), mix3, frames);
	if (mix2 && hw_->board_ == CEMU_AC_BOARD_GNG) {
		for (int i = 0; i < frames * 2; i++) {
			/* YM2203×2 — 平均してハードクリップを避ける */
			int s = ((int)stereo[i] + (int)mix2[i]) / 2;
			if (s > 32767) s = 32767;
			if (s < -32768) s = -32768;
			stereo[i] = (int16_t)s;
		}
	} else if (mix2 && hw_->DivebombSn()) {
		for (int i = 0; i < frames * 2; i++) {
			int s = (int)stereo[i] + (int)mix2[i] + (mix3 ? (int)mix3[i] : 0);
			s /= 4;
			if (s > 32767) s = 32767;
			if (s < -32768) s = -32768;
			stereo[i] = (int16_t)s;
		}
	} else if (mix2) {
		/* SN76489 / AY ボイスは個別に静か。クランプ加算し、生きているチップ 1 本がフルレベルを保つ（MAME は各約 0.5 でルート）。 */
		for (int i = 0; i < frames * 2; i++) {
			int s = (int)stereo[i] + (int)mix2[i] + (mix3 ? (int)mix3[i] : 0);
			s = s * 2 / 3;
			if (s > 32767) s = 32767;
			if (s < -32768) s = -32768;
			stereo[i] = (int16_t)s;
		}
	}
	return frames;
}

int CDriverAc::Seek(uint64_t sample)
{
	(void)sample;
	return 0;
}
