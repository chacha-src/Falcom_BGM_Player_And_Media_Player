#include "StdAfx.h"
#include "cemu_driver_pc98.h"
#include "../machine/cemu_hard_pc98.h"
#include "../chip/cemu_chip_opna.h"
#include "../vendor/np2/np2ffi.h"
#include "../machine/cemu_np2ctx.h"

enum {
	/* Z80 PC-88 ウォッチドッグと同じ: レジスタが 2 秒完全静止なら演奏中ではない */
	PC98_WD_IDLE_MS = 2000
};

/* TriggerPlay 直後の OPN IRQ 回数。休符でキーオンが無いだけの曲を、2 秒で頭に戻さない。 */
static unsigned s_wdIrqAtTrigger;
/* adndds の導入休符は PIT で進み OPN IRQ は増えない。再キックすると R48 の途中へ戻り、最初のノートに届かない。
   最初のキーオン前の出力はキーオフのクリックだけで、休符の先頭窓が '.' になる。 */
static int s_wdPitSong;
/* shikumi の BGMDRV も PIT で進む。タイトルとメニューの導入休符は 2 秒を超え、再キックが最初のノートの前に曲頭へ戻す。
   鳴り始めの音は残す。adndds のキーオン前ミュートはここでは使わない。 */
static int s_wdRestSong;
static unsigned s_wdKeyAtTrigger;

/* PC-98 ドライバ */
CDriverPc98::CDriverPc98()
	: hw_(NULL)
	, hostRate_(44100)
	, cpuHz_(8000000)
	, opnHz_(3993600)
	, booted_(0)
	, triggered_(0)
	, opnResidual_(0)
	, cpuAcc_(0)
	, cpuDebt_(0)
	, titleCode_(0)
	, wdSamples_(0)
	, wdLastActive_(0)
	, wdMotion_(0)
	, wdReplays_(0)
	, wdEverActive_(0)
	, haveIdle_(0)
	, idleCs_(0)
	, idleIp_(0)
	, idleSs_(0)
	, idleSp_(0)
	, idleFlags_(0)
	, idleDs_(0)
	, idleEs_(0)
{
}

/* 後始末 */
CDriverPc98::~CDriverPc98()
{
	Close();
}

/* ROM 読込。bootcs 経路は約 1s settle。DOS は PumpCycles */
int CDriverPc98::Open(CHard* hw, const CEmuGameEntry* ge, CEmuZipFs* fs, unsigned titleCode)
{
	if (!hw || !ge || !fs) return 0;
	hw_ = (CHardPc98*)hw;
	hostRate_ = hw_->SampleRate();
	cpuHz_ = hw_->cpuHz_ > 0 ? hw_->cpuHz_ : 8000000;
	opnHz_ = hw_->opnHz_ > 0 ? hw_->opnHz_ : 3993600;
	opnResidual_ = 0;
	cpuAcc_ = 0;
	cpuDebt_ = 0;
	booted_ = 0;
	triggered_ = 0;
	titleCode_ = titleCode;
	wdSamples_ = 0;
	wdLastActive_ = 0;
	wdMotion_ = 0;
	wdReplays_ = 0;
	wdEverActive_ = 0;
	s_wdIrqAtTrigger = 0;
	s_wdPitSong = (ge->archive[0] && _stricmp(ge->archive, "adndds_98") == 0) ? 1 : 0;
	s_wdRestSong = (ge->archive[0] && _stricmp(ge->archive, "shikumi_98") == 0) ? 1 : 0;

	{
		CEmuNp2Guard np2;
		CEmuHardPc98SetActive(hw_);
		if (!hw_->LoadRoms(fs, ge, titleCode))
			return 0;
		if (!hw_->isDos_) {
			/* bootcs: 約 1s settle */
			const uint64_t bootCycles = (uint64_t)cpuHz_;
			RunUntil(hw_->cpuCycles_ + bootCycles);
			idleCs_ = np2_reg_get(NP2_R_CS);
			idleIp_ = np2_reg_get(NP2_R_IP);
			idleSs_ = np2_reg_get(NP2_R_SS);
			idleSp_ = np2_reg_get(NP2_R_SP);
			idleFlags_ = np2_reg_get(NP2_R_FLAGS);
			idleDs_ = np2_reg_get(NP2_R_DS);
			idleEs_ = np2_reg_get(NP2_R_ES);
			haveIdle_ = 1;
		}
	}

	booted_ = 1;
	return 1;
}

/* ハード参照を捨てる */
void CDriverPc98::Close()
{
	hw_ = NULL;
	booted_ = 0;
	triggered_ = 0;
}

/* 同一 zip の別曲を TriggerPlay で切替 */
int CDriverPc98::OverlayTitle(unsigned titleCode)
{
	if (!hw_) return 0;
	CEmuNp2Guard np2;
	CEmuHardPc98SetActive(hw_);
	const unsigned lo = titleCode & 0xffu;
	const unsigned hi8 = (titleCode >> 8) & 0xffu;
	uint8_t* mem = hw_->Mem();
	if (mem && ((hi8 & 0xF0u) || (lo == 0xFFu && hw_->dummySndRom_))) {
		mem[0x60a5] ^= 0xff;
		return 1;
	}
	/* 演奏中のまま INT7F を撃つとコマンドを取りこぼし、Ys などは無音のまま止まる。
	   boot 直後の待ち位置へ戻してからその曲を渡す。 */
	if (haveIdle_ && !hw_->isDos_) {
		if (hw_->SoundChip())
			hw_->SoundChip()->Reset();
		np2_set_cs_ip(idleCs_, idleIp_);
		np2_set_ss_sp(idleSs_, idleSp_);
		np2_reg_set(NP2_R_FLAGS, idleFlags_);
		np2_reg_set(NP2_R_DS, idleDs_);
		np2_reg_set(NP2_R_ES, idleEs_);
	} else if (hw_->bootIp_ == 0x0600 && hw_->funcVect_ == 0x7f) {
		np2_set_cs_ip((uint16_t)hw_->bootCs_, 0x063C);
	}
	titleCode_ = titleCode;
	const int ok = hw_->TriggerPlay(titleCode_) ? 1 : 0;
	if (ok) triggered_ = 1;
	return ok;
}

/* OPN クロックを CPU 比で進める */
void CDriverPc98::TickOpn(uint64_t cpuCycles)
{
	if (!hw_ || !hw_->SoundChip() || cpuCycles == 0 || cpuHz_ <= 0) return;
	opnResidual_ += cpuCycles * (uint64_t)opnHz_;
	const uint64_t opnTicks = opnResidual_ / (uint64_t)cpuHz_;
	opnResidual_ %= (uint64_t)cpuHz_;
	if (opnTicks)
		hw_->SoundChip()->AdvanceClocks(opnTicks);
	hw_->BootPcmTick(cpuCycles);
}

/* i286 を endCycle まで進める。DOS は PumpCycles */
void CDriverPc98::RunUntil(uint64_t endCycle)
{
	if (!hw_) return;
	CEmuNp2Guard np2;
	CEmuHardPc98SetActive(hw_);
	if (hw_->isDos_) {
		hw_->PumpCycles(endCycle);
		return;
	}
	CEmuHardPc98SetActive(hw_);
	while (hw_->cpuCycles_ < endCycle) {
		hw_->ProfSample();
		const int32_t cyc = np2_step();
		const uint64_t u = (cyc > 0) ? (uint64_t)cyc : 1ull;
		hw_->cpuCycles_ += u;
		hw_->TickSide(u);
		TickOpn(u);
		hw_->DeliverIrqs();
	}
}

/* Z80 PC-88 と同じ停滞ウォッチドッグ。IRQ 源の修復は無し。V30 の再生トリガは
   BIOS 風の 1 コールなので、止まったリップは曲の再キックが唯一の手当て。
   生存信号はキーオン／F-num／SSG 周期。アイドルポーリングは演奏ではない。 */
/* 無音が続くリップを再キックする（一度鳴った後は触らない） */
void CDriverPc98::WatchdogTick()
{
	CChip* chip = hw_ ? hw_->SoundChip() : NULL;
	const int rate = hostRate_ > 0 ? hostRate_ : 44100;
	if (!chip) return;
	unsigned w = 0, k = 0, f = 0, s = 0, m = 0;
	CEmuChipYm2608GetPlayMetrics(chip, &w, &k, &f, &s, &m);
	const unsigned motion = k + f + s + hw_->BeepActivity()
		+ hw_->MidiByteCount() + hw_->MidiNoteOnCount();
	if (motion != wdMotion_) {
		wdMotion_ = motion;
		wdLastActive_ = wdSamples_;
		wdEverActive_ = 1;
		return;
	}
	if (wdSamples_ - wdLastActive_ < (uint64_t)rate * PC98_WD_IDLE_MS / 1000u)
		return;
	wdLastActive_ = wdSamples_;
	/* 一度も鳴っていないときだけ — CDriverPc88::WatchdogTick 参照。
	   既に動いているプレーヤを再キックすると RAM の途中状態から再開し、
	   直そうとした無音より耳障りになる。 */
	/* タイマ IRQ が TriggerPlay のあとにも届いているならシーケンサは休符中。
	   再キックは曲頭へ戻し、導入の休符が 2 秒を超える MDB（scldays NO_02）は
	   最初のノートに届かない。止まったドライバは IRQ が増えないので従来どおり再キックする。 */
	if (hw_->opnIrqDeliverCount_ > s_wdIrqAtTrigger + 16u) {
		wdEverActive_ = 1;
		return;
	}
	if (s_wdPitSong || s_wdRestSong) {
		wdEverActive_ = 1;
		return;
	}
	if (wdEverActive_ || wdReplays_ >= 4)
		return;
	if (loadOnly)
		return;
	wdReplays_++;
	hw_->TriggerPlay(titleCode_);
}

/* int16 へ飽和 */
static int CEmuPc98Clamp16(int v)
{
	if (v > 32767) return 32767;
	if (v < -32768) return -32768;
	return v;
}

/* CPU＋OPN を進め、BEEP/OPL を混成。定期的にウォッチドッグ */
int CDriverPc98::Render(int16_t* stereo, int frames)
{
	if (!hw_ || !stereo || frames <= 0 || !booted_) return 0;
	CChip* chip = hw_->SoundChip();
	if (!chip) return 0;
	CEmuNp2Guard np2;
	CChip* const opl = hw_->OplChip();
	CEmuHardPc98SetActive(hw_);
	if (!triggered_) {
		if (!loadOnly)
			hw_->TriggerPlay(titleCode_);
		s_wdIrqAtTrigger = hw_->opnIrqDeliverCount_;
		s_wdKeyAtTrigger = hw_->opnKeyOnCount_;
		triggered_ = 1;
	}
	hw_->BootPcmStopCapture();
	const int want = frames;
	const int drained = hw_->BootPcmDrain(stereo, frames);
	if (s_wdPitSong && hw_->opnKeyOnCount_ == s_wdKeyAtTrigger && drained > 0)
		memset(stereo, 0, (size_t)drained * 2u * sizeof(int16_t));
	if (drained >= want)
		return want;
	if (drained > 0) {
		stereo += drained * 2;
		frames -= drained;
	}
	const int rate = hostRate_ > 0 ? hostRate_ : 44100;
	if (cpuHz_ < 1 || rate < 1) return drained;
	for (int i = 0; i < frames; i++) {
		cpuAcc_ += (int64_t)cpuHz_;
		int cyclesPerSample = (int)(cpuAcc_ / (int64_t)rate);
		cpuAcc_ %= (int64_t)rate;
		if (cyclesPerSample < 1) cyclesPerSample = 1;
		cpuDebt_ += cyclesPerSample;
		if (cpuDebt_ > 0) {
			const uint64_t start = hw_->cpuCycles_;
			const uint64_t end = start + (uint64_t)cpuDebt_;
			if (hw_->isDos_) {
				hw_->PumpCycles(end);
			} else {
				while (hw_->cpuCycles_ < end) {
					hw_->ProfSample();
					const int32_t cyc = np2_step();
					const uint64_t u = (cyc > 0) ? (uint64_t)cyc : 1ull;
					hw_->cpuCycles_ += u;
					hw_->TickSide(u);
					TickOpn(u);
					hw_->DeliverIrqs();
				}
			}
			cpuDebt_ -= (int64_t)(hw_->cpuCycles_ - start);
		}
		if (s_wdPitSong && hw_->opnKeyOnCount_ == s_wdKeyAtTrigger) {
			int16_t dump[2];
			chip->Render(dump, 1);
			stereo[i * 2] = 0;
			stereo[i * 2 + 1] = 0;
		} else {
			chip->Render(stereo + i * 2, 1);
		}
		hw_->MixBeep(stereo + i * 2, 1);
		if (opl) {
			/* SOUND ORCHESTRA の売りは疑似ステレオ: OPL が左、YM2203 が右
			   （マニュアルは左右逆）。上の OPN 合成は両 ch モノなので、
			   OPN を右寄り・OPL を左に振ると分離を再現できる。 */
			int16_t o[2] = { 0, 0 };
			opl->Render(o, 1);
			int16_t* p = stereo + i * 2;
			const int oL = o[0], pL = p[0], pR = p[1];
			p[0] = (int16_t)CEmuPc98Clamp16(pL / 4 + oL);
			p[1] = (int16_t)CEmuPc98Clamp16(pR - pR / 4 + o[1] / 4);
		}
		if ((++wdSamples_ & 511) == 0)
			WatchdogTick();
	}
	return drained + frames;
}

/* Seek は未対応 */
int CDriverPc98::Seek(uint64_t sample)
{
	(void)sample;
	return 0;
}
