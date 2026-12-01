#include "StdAfx.h"
#include "cemu_hard_ac.h"
#include "cemu_sei80bu.h"
#include "cemu_m68k_bus.h"
#include "../z80/cemu_z80_bus.h"
#include "../chip/cemu_chip_opl.h"
#include "../chip/cemu_chip_oki6295.h"
#include "../chip/cemu_chip_ay.h"
#include "../chip/cemu_chip_scsp.h"
#include "../chip/cemu_chip_rf5c400.h"
#include "../chip/cemu_chip_ym2612.h"
#include "../chip/cemu_chip_multipcm.h"
#define BLARGG_LITTLE_ENDIAN 1
#include "../z80/Ay_Cpu.h"
extern "C" {
#include "../vendor/musashi/m68k.h"
#include "../vendor/m6803/m6803.h"
}
#include <string.h>
#include <stdlib.h>
#include <windows.h>

/* CEmuAcIsCodeRomType の実装 */
static int CEmuAcIsCodeRomType(const char* t)
{
	if (!t || !t[0]) return 0;
	return (_stricmp(t, "code") == 0
		|| _stricmp(t, "sound") == 0
		|| _stricmp(t, "audiocpu") == 0
		|| _strnicmp(t, "code", 4) == 0) ? 1 : 0;
}

/* ---- SEI80BU ヘルパ ---- */

void CHardAc::SeibuSetBank(unsigned bank)
{
	seibuBank_ = (int)(bank & 1);
	SeibuRefreshOpcodes();
}

/* CHardAc::SeibuRefreshOpcodes の実装 */
void CHardAc::SeibuRefreshOpcodes()
{
	if (!soundRom_) return;
	if (seibuSongOr80_ == 5) {
		/* cabal: SEI80BU は 0000-1FFF のみ。8000-FFFF は平文曲 ROM。 */
		for (unsigned a = 0; a < 0x2000u; a++) {
			const uint8_t raw = (a < soundRomSize_) ? soundRom_[a] : 0xff;
			mem_[a] = seibuEnc_ ? CEmuSei80buOpcode((uint16_t)a, raw) : raw;
		}
		if (soundRomSize_ >= 0x10000u)
			memcpy(mem_ + 0x8000, soundRom_ + 0x8000, 0x8000);
		else if (soundRomSize_ > 0x8000u)
			memcpy(mem_ + 0x8000, soundRom_ + 0x8000, soundRomSize_ - 0x8000u);
		return;
	}
	if (!seibuEnc_) {
		const unsigned bankOff = seibuBank_ ? 0x18000u : 0x10000u;
		for (unsigned a = 0; a < 0x10000u; a++) {
			if (a >= 0x2000u && a <= 0x27ffu) continue; /* RAM（ワーク） */
			unsigned phys;
			if (a < 0x8000u)
				phys = a;
			else
				phys = bankOff + (a & 0x7fffu);
			mem_[a] = (phys < soundRomSize_) ? soundRom_[phys] : 0xff;
		}
		return;
	}
	const unsigned bankOff = seibuBank_ ? 0x18000u : 0x10000u;
	for (unsigned a = 0; a < 0x10000u; a++) {
		if (a >= 0x2000u && a <= 0x27ffu) continue; /* RAM（ワーク） */
		unsigned phys;
		if (a < 0x8000u)
			phys = a;
		else
			phys = bankOff + (a & 0x7fffu);
		if (phys >= soundRomSize_) {
			mem_[a] = 0xff;
			continue;
		}
		mem_[a] = CEmuSei80buOpcode((uint16_t)a, soundRom_[phys]);
	}
}

/* CEmuSeibuPhys の実装 */
static unsigned CEmuSeibuPhys(CHardAc* hw, uint16_t addr)
{
	(void)hw;
	if (addr < 0x8000)
		return addr;
	return 0x10000u + (addr & 0x7fffu);
}

/* データを載せる */
int CHardAc::LoadRomsSeibu(CEmuZipFs* fs, const CEmuGameEntry* ge)
{
	if (!fs || !ge || !cpu_ || !chip_) return 0;
	memset(mem_, 0, sizeof(mem_));
	if (soundRom_) { free(soundRom_); soundRom_ = NULL; soundRomSize_ = 0; }
	if (pcmRom_) { free(pcmRom_); pcmRom_ = NULL; pcmRomSize_ = 0; }
	if (pcmRom2_) { free(pcmRom2_); pcmRom2_ = NULL; pcmRom2Size_ = 0; }

	if (seibuSongOr80_ == 5) {
		/* cabal: 8K SEI80BU @0000 + 32K @8000。64K 68K／ADPCM はコードにしない。 */
		const uint8_t* intern = NULL;
		unsigned internSz = 0;
		const uint8_t* ext = NULL;
		unsigned extSz = 0;
		for (int i = 0; i < fs->fileCount; i++) {
			const unsigned sz = fs->files[i].size;
			const uint8_t* d = fs->files[i].data;
			if (!d || !sz) continue;
			if (sz == 0x2000u && d[0] == 0xf3) {
				intern = d;
				internSz = sz;
			} else if (sz == 0x8000u) {
				ext = d;
				extSz = sz;
			}
		}
		if (!intern || internSz < 0x1000u) return 0;
		uint8_t* p = (uint8_t*)calloc(1, 0x10000);
		if (!p) return 0;
		memcpy(p, intern, internSz < 0x2000u ? internSz : 0x2000u);
		if (ext && extSz)
			memcpy(p + 0x8000, ext, extSz < 0x8000u ? extSz : 0x8000u);
		soundRom_ = p;
		soundRomSize_ = 0x10000;
		seibuEnc_ = 1;
		seibuBank_ = 0;
		seibuMain2Sub_[0] = seibuMain2Sub_[1] = 0;
		seibuSub2Main_[0] = seibuSub2Main_[1] = 0;
		seibuMainPending_ = 0;
		seibuSubPending_ = 0;
		seibuRst10_ = 0;
		seibuRst18_ = 0;
		soundCmd_ = 0;
		soundCmdPending_ = 0;
		irqPulse_ = 0;
		opmWrites_ = 0;
		cpuCycles_ = 0;
		SeibuRefreshOpcodes();
		if (chip_) chip_->Reset();
		cpu_->reset(mem_);
		CEmuZ80BusSetActive(this);
		return 1;
	}

		/* コード ROM → 0x20000 MAME レイアウト。
	   raiden2.zip は 256K PCM×2 + 64K snd。カタログが PCM を code と先に列挙すると
	   先頭 00 埋めを Z80 に載せ、NOP アイドル（ADBCD7C5）になる。JP @$04 の 64K を選ぶ。 */
	{
		int pick = -1, best = -1;
		for (int pass = 0; pass < 2 && pick < 0; pass++) {
			const int n = pass ? fs->fileCount : ge->romCount;
			for (int i = 0; i < n; i++) {
				const uint8_t* data = NULL;
				unsigned sz = 0;
				if (pass == 0) {
					const CEmuRomEntry* r = &ge->rom[i];
					if (!CEmuAcIsCodeRomType(r->type)) continue;
					data = CEmuZipFsFind(fs, r->name, &sz);
				} else {
					data = fs->files[i].data;
					sz = fs->files[i].size;
				}
				if (!data || sz < 0x8000u) continue;
				if (sz > 0x10000u) continue; /* 256K PCM / 68K 主 CPU */
				int sc = 0;
				if (sz >= 5u && data[4] == 0xc3) sc = 3;
				else if (data[0] == 0xf3 && sz > 2u && data[1] == 0xed) sc = 2;
				else if (sz > 0x70u && data[0x70] == 0x31) sc = 1;
				if (sc > best) {
					best = sc;
					pick = (pass == 0) ? -2 - i : i;
					if (sc >= 3) break;
				}
			}
		}
		const uint8_t* data = NULL;
		unsigned sz = 0;
		if (pick <= -2) {
			const CEmuRomEntry* r = &ge->rom[-2 - pick];
			data = CEmuZipFsFind(fs, r->name, &sz);
		} else if (pick >= 0) {
			data = fs->files[pick].data;
			sz = fs->files[pick].size;
		}
		if (data && sz >= 0x8000u) {
			uint8_t* p = (uint8_t*)calloc(1, 0x20000);
			if (!p) return 0;
			if (sz >= 0x10000u) {
				memcpy(p, data, 0x8000);
				memcpy(p + 0x10000, data + 0x8000, 0x8000);
				memcpy(p + 0x18000, p, 0x8000);
			} else {
				memcpy(p, data, 0x8000u);
				memcpy(p + 0x18000, p, 0x8000);
			}
			soundRom_ = p;
			soundRomSize_ = 0x20000;
		}
	}
	if (!soundRomSize_) return 0;

	/* OKI PCM サンプル。raiden2: catalog offset 0 → oki1、>=0x40000 → oki2。YM3812 基板は 1 本目だけ。 */
	for (int i = 0; i < ge->romCount; i++) {
		const CEmuRomEntry* r = &ge->rom[i];
		if (!r->type || (_stricmp(r->type, "pcm") != 0 && _stricmp(r->type, "oki") != 0
			&& _strnicmp(r->type, "pcm", 3) != 0))
			continue;
		unsigned sz = 0;
		const unsigned char* data = CEmuZipFsFind(fs, r->name, &sz);
		if (!data || !sz) continue;
		const unsigned off = (r->offset > 0) ? (unsigned)r->offset : 0u;
		const int second = (pcm2_ && (off >= 0x40000u || (pcmRomSize_ && off == 0))) ? 1 : 0;
		uint8_t** dst = second ? &pcmRom2_ : &pcmRom_;
		unsigned* dstSize = second ? &pcmRom2Size_ : &pcmRomSize_;
		uint8_t* p = (uint8_t*)realloc(*dst, sz);
		if (!p) return 0;
		*dst = p;
		*dstSize = sz;
		memcpy(*dst, data, sz);
	}
	if (pcm2_ && !pcmRomSize_) {
		int idxs[4];
		int nIdx = 0;
		for (int i = 0; i < fs->fileCount && nIdx < 4; i++) {
			if (fs->files[i].size != 0x40000u) continue;
			idxs[nIdx++] = i;
		}
		for (int a = 0; a < nIdx; a++) {
			for (int b = a + 1; b < nIdx; b++) {
				char pa[CEMU_ZIP_PATH], pb[CEMU_ZIP_PATH];
				WideCharToMultiByte(CP_ACP, 0, fs->files[idxs[a]].path, -1,
					pa, (int)sizeof(pa), NULL, NULL);
				WideCharToMultiByte(CP_ACP, 0, fs->files[idxs[b]].path, -1,
					pb, (int)sizeof(pb), NULL, NULL);
				if (_stricmp(pa, pb) > 0) {
					int t = idxs[a]; idxs[a] = idxs[b]; idxs[b] = t;
				}
			}
		}
		if (nIdx >= 1) {
			pcmRomSize_ = fs->files[idxs[0]].size;
			pcmRom_ = (uint8_t*)malloc(pcmRomSize_);
			if (pcmRom_)
				memcpy(pcmRom_, fs->files[idxs[0]].data, pcmRomSize_);
			else
				pcmRomSize_ = 0;
		}
		if (nIdx >= 2) {
			pcmRom2Size_ = fs->files[idxs[1]].size;
			pcmRom2_ = (uint8_t*)malloc(pcmRom2Size_);
			if (pcmRom2_)
				memcpy(pcmRom2_, fs->files[idxs[1]].data, pcmRom2Size_);
			else
				pcmRom2Size_ = 0;
		}
	}
	if (pcm_ && pcmRomSize_) pcm_->SetPcmRom(pcmRom_, pcmRomSize_);
	if (pcm2_ && pcmRom2Size_) pcm2_->SetPcmRom(pcmRom2_, pcmRom2Size_);
	if (seibuSongOr80_ >= 3)
		SeibuOkiBank(0);

	seibuEnc_ = 1;
	seibuBank_ = 0;
	seibuMain2Sub_[0] = seibuMain2Sub_[1] = 0;
	seibuSub2Main_[0] = seibuSub2Main_[1] = 0;
	seibuMainPending_ = 0;
	seibuSubPending_ = 0;
	seibuRst10_ = 0;
	seibuRst18_ = 0;
	soundCmd_ = 0;
	soundCmdPending_ = 0;
	irqPulse_ = 0;
	opmWrites_ = 0;
	cpuCycles_ = 0;
	/* 手元の raiden/heatbrl ダンプは平文（JP @$04 / LD SP @$70）。sdgndmps は DI;IM1;JP 平文。 */
	seibuEnc_ = !(soundRom_[4] == 0xc3 || soundRom_[0x70] == 0x31
		|| (soundRom_[0] == 0xf3 && soundRom_[1] == 0xed));
	SeibuRefreshOpcodes();
	if (chip_) chip_->Reset();
	if (pcm_) pcm_->Reset();
	if (pcm2_) pcm2_->Reset();
	cpu_->reset(mem_);
	CEmuZ80BusSetActive(this);
	return 1;
}

/* MAME darkmist: 外部曲 ROM のデータ線 D1↔D6, D2↔D5, D3↔D4。内部 t5182.rom は平文。 */
static uint8_t CEmuT5182Descramble(uint8_t r)
{
	return (uint8_t)((r & 0x81u)
		| ((r & 0x40u) >> 5)
		| ((r & 0x20u) >> 3)
		| ((r & 0x10u) >> 1)
		| ((r & 0x08u) << 1)
		| ((r & 0x04u) << 3)
		| ((r & 0x02u) << 5));
}

/* MAME t5182.cpp: 内部 8K @0000-1FFF、RAM 2000、共有 4000、外部 32K @8000。 */
int CHardAc::LoadRomsT5182(CEmuZipFs* fs, const CEmuGameEntry* ge)
{
	if (!fs || !cpu_ || !chip_) return 0;
	(void)ge;
	memset(mem_, 0, sizeof(mem_));
	if (soundRom_) { free(soundRom_); soundRom_ = NULL; soundRomSize_ = 0; }

	const uint8_t* intern = NULL;
	unsigned internSz = 0;
	const uint8_t* ext = NULL;
	unsigned extSz = 0;
	for (int i = 0; i < fs->fileCount; i++) {
		const unsigned sz = fs->files[i].size;
		const uint8_t* d = fs->files[i].data;
		if (!d || !sz) continue;
		char pathA[CEMU_ZIP_PATH];
		WideCharToMultiByte(CP_ACP, 0, fs->files[i].path, -1, pathA,
			(int)sizeof(pathA), NULL, NULL);
		if (sz == 8192u && d[0] == 0xf3 && sz > 1u && d[1] == 0xed) {
			intern = d;
			internSz = sz;
			continue;
		}
		if (strstr(pathA, "t5182") || strstr(pathA, "T5182")) {
			intern = d;
			internSz = sz;
			continue;
		}
		if (sz == 0x8000u && d[0] != 0xf3) {
			ext = d;
			extSz = sz;
		}
	}
	if (!intern || internSz < 0x1000u)
		return 0;
	unsigned nInt = internSz < 0x2000u ? internSz : 0x2000u;
	memcpy(mem_, intern, nInt);

	if (ext && extSz) {
		unsigned n = extSz < 0x8000u ? extSz : 0x8000u;
		if (vsIoKind_ == 1) {
			for (unsigned i = 0; i < n; i++)
				mem_[0x8000u + i] = CEmuT5182Descramble(ext[i]);
		} else {
			memcpy(mem_ + 0x8000, ext, n);
		}
		uint8_t* p = (uint8_t*)malloc(n);
		if (p) {
			memcpy(p, mem_ + 0x8000, n);
			soundRom_ = p;
			soundRomSize_ = n;
		}
	}

	seibuEnc_ = 0;
	seibuBank_ = 0;
	seibuMainPending_ = 0;
	seibuSubPending_ = 0;
	seibuRst10_ = 0;
	seibuRst18_ = 0;
	soundCmd_ = 0;
	soundCmdPending_ = 0;
	irqPulse_ = 0;
	opmWrites_ = 0;
	cpuCycles_ = 0;
	if (chip_) chip_->Reset();
	cpu_->reset(mem_);
	CEmuZ80BusSetActive(this);
	return 1;
}

/* MAME shangha3.cpp heberpop: 64K audiocpu @0000、OKI 512K。68K／blitter は載せない。 */
int CHardAc::LoadRomsHeberpop(CEmuZipFs* fs, const CEmuGameEntry* ge)
{
	if (!fs || !cpu_ || !chip_) return 0;
	(void)ge;
	memset(mem_, 0, sizeof(mem_));
	if (soundRom_) { free(soundRom_); soundRom_ = NULL; soundRomSize_ = 0; }
	if (pcmRom_) { free(pcmRom_); pcmRom_ = NULL; pcmRomSize_ = 0; }

	const uint8_t* code = NULL;
	unsigned codeSz = 0;
	const uint8_t* oki = NULL;
	unsigned okiSz = 0;
	for (int i = 0; i < fs->fileCount; i++) {
		const unsigned sz = fs->files[i].size;
		const uint8_t* d = fs->files[i].data;
		if (!d || !sz) continue;
		if (sz == 0x10000u && d[0] == 0xf3) {
			code = d;
			codeSz = sz;
			continue;
		}
		if (sz == 0x80000u && !oki) {
			oki = d;
			okiSz = sz;
		}
	}
	if (!code || codeSz < 0x100u)
		return 0;
	unsigned n = codeSz < 0x10000u ? codeSz : 0x10000u;
	memcpy(mem_, code, n);

	if (oki && okiSz && pcm_) {
		uint8_t* p = (uint8_t*)malloc(okiSz);
		if (p) {
			memcpy(p, oki, okiSz);
			pcmRom_ = p;
			pcmRomSize_ = okiSz;
			pcm_->SetPcmRom(pcmRom_, pcmRomSize_);
		}
	}

	soundCmd_ = 0;
	soundCmdPending_ = 0;
	irqPulse_ = 0;
	opmWrites_ = 0;
	cpuCycles_ = 0;
	if (chip_) chip_->Reset();
	if (pcm_) pcm_->Reset();
	cpu_->reset(mem_);
	CEmuZ80BusSetActive(this);
	return 1;
}

/* MAME bionicc.cpp: 32K audiocpu DI;IM1;SP=C800。68K／MCU／GFX は載せない。 */
int CHardAc::LoadRomsBionicc(CEmuZipFs* fs, const CEmuGameEntry* ge)
{
	if (!fs || !cpu_ || !chip_) return 0;
	(void)ge;
	memset(mem_, 0, sizeof(mem_));
	if (soundRom_) { free(soundRom_); soundRom_ = NULL; soundRomSize_ = 0; }

	const uint8_t* code = NULL;
	unsigned codeSz = 0;
	for (int i = 0; i < fs->fileCount; i++) {
		const unsigned sz = fs->files[i].size;
		const uint8_t* d = fs->files[i].data;
		if (!d || sz != 0x8000u) continue;
		if (d[0] == 0xf3 && d[1] == 0xed && d[2] == 0x56) {
			code = d;
			codeSz = sz;
			break;
		}
		if (!code) {
			code = d;
			codeSz = sz;
		}
	}
	if (!code || codeSz < 0x100u)
		return 0;
	memcpy(mem_, code, codeSz < 0x8000u ? codeSz : 0x8000u);

	soundCmd_ = 0;
	soundCmdPending_ = 0;
	irqPulse_ = 0;
	opmWrites_ = 0;
	cpuCycles_ = 0;
	if (chip_) chip_->Reset();
	cpu_->reset(mem_);
	CEmuZ80BusSetActive(this);
	return 1;
}

/* ---- Raizing / Eighting 基板 ---- */

/* 固定 ROM 窓。バンク窓より下（バンク窓が無い 2 基板では RAM より下）のすべて */
static unsigned CEmuRaizingFixedSize(int type)
{
	switch (type) {
	case 1: return 0xc000u; /* mahoudai マップ: 0000-BFFF ROM、C000-DFFF RAM */
	case 4: return 0xc000u; /* bbakraid マップ: 0000-BFFF ROM、C000-FFFF RAM */
	default: return 0x8000u; /* bgaregga / batrider: バンク窓は 8000 */
	}
}

/* カタログは Battle Garegga の snd.bin をオフセット 0x8000 に置く。Hoot が ROM ではなくバンク窓を記述するため、記録オフセットはここでの配置先ではない — イメージは常に 0 開始。 */
int CHardAc::LoadRomsRaizing(CEmuZipFs* fs, const CEmuGameEntry* ge)
{
	if (!fs || !ge || !cpu_ || !chip_) return 0;
	memset(mem_, 0, sizeof(mem_));
	if (soundRom_) { free(soundRom_); soundRom_ = NULL; soundRomSize_ = 0; }
	if (pcmRom_) { free(pcmRom_); pcmRom_ = NULL; pcmRomSize_ = 0; }
	if (pcmRom2_) { free(pcmRom2_); pcmRom2_ = NULL; pcmRom2Size_ = 0; }

	for (int i = 0; i < ge->romCount && !soundRomSize_; i++) {
		const CEmuRomEntry* r = &ge->rom[i];
		if (!CEmuAcIsCodeRomType(r->type)) continue;
		unsigned sz = 0;
		const unsigned char* data = CEmuZipFsFind(fs, r->name, &sz);
		if (!data || !sz) continue;
		uint8_t* p = (uint8_t*)malloc(sz);
		if (!p) return 0;
		memcpy(p, data, sz);
		soundRom_ = p;
		soundRomSize_ = sz;
	}
	if (!soundRomSize_) return 0;

	{
		unsigned n = CEmuRaizingFixedSize(raizingType_);
		if (n > soundRomSize_) n = soundRomSize_;
		memcpy(mem_, soundRom_, n);
	}

	/* サンプル ROM。Batrider の 2 OKI は各 1 イメージ（カタログ type adpcm1 / adpcm2）。Battle Bakraid の YMZ280B はカタログオフセットで連結した 4MB バンク×3。 */
	for (int i = 0; i < ge->romCount; i++) {
		const CEmuRomEntry* r = &ge->rom[i];
		if (!r->type || CEmuAcIsCodeRomType(r->type)) continue;
		unsigned sz = 0;
		const unsigned char* data = CEmuZipFsFind(fs, r->name, &sz);
		if (!data || !sz) continue;
		const int second = (_stricmp(r->type, "adpcm2") == 0);
		uint8_t** dst = second ? &pcmRom2_ : &pcmRom_;
		unsigned* dstSize = second ? &pcmRom2Size_ : &pcmRomSize_;
		const unsigned off = (r->offset > 0) ? (unsigned)r->offset : 0u;
		const unsigned need = off + sz;
		if (need > *dstSize) {
			uint8_t* p = (uint8_t*)realloc(*dst, need);
			if (!p) return 0;
			memset(p + *dstSize, 0, need - *dstSize);
			*dst = p;
			*dstSize = need;
		}
		memcpy(*dst + off, data, sz);
	}
	if (pcmRomSize_) {
		if (raizingType_ == 4) chip_->SetPcmRom(pcmRom_, pcmRomSize_);
		else if (pcm_) pcm_->SetPcmRom(pcmRom_, pcmRomSize_);
	}
	if (pcm2_ && pcmRom2Size_)
		pcm2_->SetPcmRom(pcmRom2_, pcmRom2Size_);

	memset(raizingOkiBank_, 0, sizeof(raizingOkiBank_));
	memset(raizingLatch_, 0, sizeof(raizingLatch_));
	memset(raizingLatchOut_, 0, sizeof(raizingLatchOut_));
	raizingLatchPending_ = 0;
	raizingNmiPending_ = 0;
	bank_ = 0;
	RaizingSetZ80Bank(0);
	soundCmd_ = 0;
	soundCmdPending_ = 0;
	irqPulse_ = 0;
	opmWrites_ = 0;
	cpuCycles_ = 0;
	if (chip_) chip_->Reset();
	if (pcm_) pcm_->Reset();
	if (pcm2_) pcm2_->Reset();
	cpu_->reset(mem_);
	cpu_->r.pc = 0;
	CEmuZ80BusSetActive(this);
	return 1;
}

/* ---- M62 / M6803 基板 ---- */

static uint8_t M62BusRead(struct m6800* cpu, uint16_t addr)
{
	CHardAc* hw = (CHardAc*)cpu->ctx;
	if (!hw) return 0xff;
	addr = (uint16_t)(addr & hw->M62BusMask());
	/* M62/M52-large: ROM 4000-FFFF。M52-small（mask 7FFF）: ROM 2000-7FFF マップ */
	if (addr >= 0x2000)
		return hw->Mem()[addr];
	/* 内部 6803 IRAM / IO はこれより前に m6800_do_read。オープンバス */
	return 0xff;
}

/* IRQ 配送 */
static void M62IrqAck(struct m6800* cpu, CHardAc* hw)
{
	/* MAME sound_irq_ack_w: ラッチ bit7 セット中だけ IRQ をクリア */
	if ((hw->SoundCommand() & 0x80) != 0)
		m6800_clear_interrupt(cpu, IRQ_IRQ1);
}

/* バス書込 */
static void M62BusWrite(struct m6800* cpu, uint16_t addr, uint8_t val)
{
	CHardAc* hw = (CHardAc*)cpu->ctx;
	if (!hw) return;
	addr = (uint16_t)(addr & hw->M62BusMask());
	/* M62: 0800 irq ack（ミラー f7fc）。0801/0802 ADPCM（AY BGM は無視） */
	if ((addr & 0xf7fc) == 0x0800) {
		M62IrqAck(cpu, hw);
		return;
	}
	/* M52-small: irq ack 1000-1fff。M52-large: 2000-3fff 応答 */
	if ((addr >= 0x1000 && addr <= 0x1fff) || (addr >= 0x2000 && addr <= 0x3fff)) {
		M62IrqAck(cpu, hw);
		return;
	}
	(void)val;
}

/* M62PortIn の実装 */
static uint8_t M62PortIn(struct m6800* cpu, int port)
{
	CHardAc* hw = (CHardAc*)cpu->ctx;
	if (!hw) return 0xff;
	if (port == 1) {
		/* MAME m6803_port1_r: 選択時 PSG データバス */
		if ((hw->M62Port2() & 0x08) && hw->SoundChip())
			return hw->SoundChip()->ReadData();
		if ((hw->M62Port2() & 0x10) && hw->Chip2())
			return hw->Chip2()->ReadData();
		return 0xff;
	}
	if (port == 2)
		return 0x00; /* 抵抗で High 固定 — MAME は 0 を返す */
	return 0xff;
}

/* M62PortOut の実装 */
static void M62PortOut(struct m6800* cpu, int port, uint8_t val)
{
	CHardAc* hw = (CHardAc*)cpu->ctx;
	if (!hw) return;
	if (port == 1) {
		hw->M62SetPort1(val);
		return;
	}
	if (port == 2)
		hw->M62OnPort2Write(val);
}

/* バス書込 */
void CHardAc::M62OnPort2Write(uint8_t val)
{
	/* MAME irem.cpp m6803_port2_w: BC1/PSG 選択は直前の port2 値。ストローブは `val` の bit0 立ち下がりだけ。 */
	const uint8_t prev = m62Port2_;
	if ((prev & 0x01) && !(val & 0x01)) {
		CChip* ayM = chip_;
		CChip* ayL = chip2_;
		if (prev & 0x04) {
			if ((prev & 0x08) && ayM) {
				ayM->Write(0, m62Port1_);
				m62AyMAddr_ = (uint8_t)(m62Port1_ & 0x0f);
			}
			if ((prev & 0x10) && ayL) ayL->Write(0, m62Port1_);
		} else {
			if ((prev & 0x08) && ayM) {
				ayM->Write(1, m62Port1_);
				opmWrites_++;
				/* AY#0 port B bit0 = MSM5205 #1 リセット（MAME ay8910_45M_portb_w） */
				if (m62AyMAddr_ == 0x0f)
					m62MsmReset_ = (m62Port1_ & 0x01) ? 1 : 0;
			}
			if ((prev & 0x10) && ayL) {
				ayL->Write(1, m62Port1_);
				opmWrites_++;
			}
		}
	}
	m62Port2_ = val;
}

/* データを載せる */
int CHardAc::LoadRomsM62(CEmuZipFs* fs, const CEmuGameEntry* ge)
{
	if (!fs || !ge || !chip_ || !m6803_) return 0;
	memset(mem_, 0xff, sizeof(mem_));
	/* MAME m52_small_sound_map は global_mask 0x7fff（mpatrol/travrusa） */
	m62BusMask_ = 0xffffu;
	if (ge->archive && (!_stricmp(ge->archive, "mpatrol")
		|| !_stricmp(ge->archive, "travrusa")))
		m62BusMask_ = 0x7fffu;
	int loaded = 0;
	for (int i = 0; i < ge->romCount; i++) {
		const CEmuRomEntry* r = &ge->rom[i];
		if (!CEmuAcIsCodeRomType(r->type)) continue;
		unsigned sz = 0;
		const unsigned char* data = CEmuZipFsFind(fs, r->name, &sz);
		if (!data || !sz || data == (const unsigned char*)1) continue;
		int off = r->offset;
		if (off < 0) off = 0;
		/* XML F000 + 15bit バス → 物理 7000（ベクタは 7FFx） */
		if (m62BusMask_ == 0x7fffu && (unsigned)off > m62BusMask_)
			off = (int)((unsigned)off & m62BusMask_);
		if ((unsigned)off >= 0x10000u) continue;
		unsigned n = sz;
		if ((unsigned)off + n > 0x10000u) n = 0x10000u - (unsigned)off;
		memcpy(mem_ + (unsigned)off, data, n);
		loaded++;
	}
	if (!loaded) {
		/* フォールバック: メンバを名前順で高番地へ置く */
		unsigned off = 0x10000u;
		for (int i = fs->fileCount - 1; i >= 0 && off > 0x4000u; i--) {
			const unsigned sz = fs->files[i].size;
			if (sz < 0x1000u || sz > 0x4000u) continue;
			if (!fs->files[i].data || fs->files[i].data == (unsigned char*)1)
				continue;
			if (off < sz) break;
			off -= sz;
			memcpy(mem_ + off, fs->files[i].data, sz);
			loaded++;
		}
	}
	if (!loaded) return 0;

	m62Port1_ = 0;
	m62Port2_ = 0;
	m62AyMAddr_ = 0;
	m62MsmReset_ = 1;
	/* アイドルラッチは bit7 セットで ack がクリアできる。IRQ はクリア開始し、ホストが曲を投げる前に init（FA22 周りの SEI/CLI）が終わる。 */
	soundCmd_ = 0x80;
	soundCmdPending_ = 0;
	irqPulse_ = 0;
	opmWrites_ = 0;
	cpuCycles_ = 0;
	if (chip_) chip_->Reset();
	if (chip2_) chip2_->Reset();
	if (chip_) CEmuChipAySetPortA(chip_, 0x80);

	/* m6800_reset は CPU を memset — リセット後にバスフックを入れる */
	m6800_reset(m6803_, CPU_6803, INTIO_6803, 2);
	m6803_->ctx = this;
	m6803_->read = M62BusRead;
	m6803_->write = M62BusWrite;
	m6803_->port_in = M62PortIn;
	m6803_->port_out = M62PortOut;
	m6803_->pc = ((uint16_t)M62BusRead(m6803_, 0xFFFE) << 8)
		| M62BusRead(m6803_, 0xFFFF);
	m6803_->s = 0x00ff; /* ファームが LDS するまで */
	m6803_->debug = 0;
	/* $BC はラッチした曲 ID。0 は「停止」。memset 済み IRAM だと最初のメインループがホスト投稿前に BGM を殺す。 */
	if (m6803_->iram_base <= 0xbc && 0xbc <= 0xff)
		m6803_->iram[0xbc - m6803_->iram_base] = 0xff;
	return 1;
}

/* ---- Sega Model1 / 初期 Model2 MultiPCM + 68000 MIDI ホスト ---- */

void CHardAc::SegaMidiPush(uint8_t b)
{
	const int next = (segaMidiTail_ + 1) & 63;
	if (next == segaMidiHead_) return;
	segaMidiFifo_[segaMidiTail_] = b;
	segaMidiTail_ = next;
	segaMidiIrq_ = 1;
}

/* CHardAc::SegaMidiInjectSong の実装 */
void CHardAc::SegaMidiInjectSong(uint16_t cmd)
{
	/* 既定: A0 + タイトルをビッグエンディアン（hi, lo）。ファーム @ $2AF2 は byte0 をバンク表添字、byte1 を曲添字。 */
	SegaMidiInjectSongMode(cmd, 1);
}

/* CHardAc::SegaMidiInjectSongMode の実装 */
void CHardAc::SegaMidiInjectSongMode(uint16_t cmd, int hiFirst)
{
	/* 68K MIDI フレーマをメッセージ途中で残さない: F01000 がデータバイト待ちのままホスト FIFO を消すと次ステータスがペイロードに見え、再注入で曲違い＋PCM 途切れ。 */
	if (ms1Ram_) {
		ms1Ram_[0x1000] = 0; /* 残り期待データバイト */
		ms1Ram_[0x1001] = 0;
		ms1Ram_[0x1008] = 0; /* ランニングステータス */
	}
	segaMidiHead_ = segaMidiTail_ = 0;
	segaMidiIrq_ = 0;
	const uint8_t lo = (uint8_t)(cmd & 0xff);
	const uint8_t hi = (uint8_t)((cmd >> 8) & 0xff);
	/* 非停止タイトル: 本物選択の前に同じ FIFO へ Stop（0x1000）をキューし MultiPCM ボイスをきれいに落とす（開始途切れ回避） */
	if (cmd != 0x1000u) {
		SegaMidiPush(0xa0);
		SegaMidiPush(0x10);
		SegaMidiPush(0x00);
	}
	SegaMidiPush(0xa0);
	if (hiFirst) {
		SegaMidiPush(hi);
		SegaMidiPush(lo);
	} else {
		SegaMidiPush(lo);
		SegaMidiPush(hi);
	}
}

/* バス読込 */
uint8_t CHardAc::SegaUartRead(unsigned reg)
{
	if (reg & 1) {
		/* 8251 ステータス: TxRDY 常時、FIFO にデータがあれば RxRDY */
		uint8_t st = 0x01; /* TxRDY（送信 ready） */
		if (segaMidiHead_ != segaMidiTail_) st |= 0x02; /* RxRDY（受信 ready） */
		return st;
	}
	if (segaMidiHead_ == segaMidiTail_) return 0x00;
	const uint8_t b = segaMidiFifo_[segaMidiHead_];
	segaMidiHead_ = (segaMidiHead_ + 1) & 63;
	if (segaMidiHead_ == segaMidiTail_) segaMidiIrq_ = 0;
	return b;
}

/* バス書込 */
void CHardAc::SegaUartWrite(unsigned reg, uint8_t data)
{
	(void)reg;
	(void)data; /* TX／モードは無視 */
}

/* バス読込 */
unsigned CHardAc::Sega68Read16(unsigned addr)
{
	addr &= 0xfffffeu;
	if (addr < 0x040000u || (addr >= 0x080000u && addr <= 0x09fffeu)) {
		unsigned o = addr;
		if (o >= 0x080000u) o = 0x020000u + (o & 0x1ffffu);
		if (!ms1Rom_ || o + 1u >= ms1RomSize_) return 0xffff;
		return ((unsigned)ms1Rom_[o] << 8) | ms1Rom_[o + 1];
	}
	if (addr >= 0xc20000u && addr <= 0xc20003u)
		return (unsigned)SegaUartRead((addr >> 1) & 1u);
	if (addr >= 0xc40000u && addr <= 0xc40007u)
		return pcm_ ? pcm_->ReadStatus() : 0;
	if (addr >= 0xc60000u && addr <= 0xc60007u)
		return pcm2_ ? pcm2_->ReadStatus() : 0;
	if (addr >= 0xd00000u && addr <= 0xd00007u)
		return chip_ ? chip_->ReadStatus() : 0;
	if (addr >= 0xf00000u && addr <= 0xf0ffffu) {
		if (!ms1Ram_) return 0xffff;
		const unsigned o = addr & 0xffffu;
		return ((unsigned)ms1Ram_[o] << 8) | ms1Ram_[o + 1];
	}
	return 0xffff;
}

/* バス読込 */
unsigned CHardAc::Sega68Read8(unsigned addr)
{
	if (addr < 0x040000u || (addr >= 0x080000u && addr <= 0x09ffffu)) {
		unsigned o = addr;
		if (o >= 0x080000u) o = 0x020000u + (o & 0x1ffffu);
		if (!ms1Rom_ || o >= ms1RomSize_) return 0xff;
		return ms1Rom_[o];
	}
	if (addr >= 0xc20000u && addr <= 0xc20003u)
		return SegaUartRead((addr >> 1) & 1u);
	if (addr >= 0xc40000u && addr <= 0xc40007u && pcm_)
		return pcm_->ReadStatus();
	if (addr >= 0xc60000u && addr <= 0xc60007u && pcm2_)
		return pcm2_->ReadStatus();
	if (addr >= 0xd00000u && addr <= 0xd00007u && chip_) {
		const unsigned r = (addr >> 1) & 3u;
		if (r == 0) return chip_->ReadStatus();
		if (r == 1) return chip_->ReadData();
		if (r == 2) return chip_->ReadStatusHi();
		return chip_->ReadDataHi();
	}
	if (addr >= 0xf00000u && addr <= 0xf0ffffu) {
		if (!ms1Ram_) return 0xff;
		return ms1Ram_[addr & 0xffffu];
	}
	return 0xff;
}

/* バス書込 */
void CHardAc::Sega68Write16(unsigned addr, uint16_t v)
{
	addr &= 0xfffffeu;
	if (addr >= 0xf00000u && addr <= 0xf0ffffu) {
		if (!ms1Ram_) return;
		const unsigned o = addr & 0xffffu;
		ms1Ram_[o] = (uint8_t)(v >> 8);
		ms1Ram_[o + 1] = (uint8_t)v;
		return;
	}
	Sega68Write8(addr, (uint8_t)(v >> 8));
	Sega68Write8(addr + 1, (uint8_t)v);
}

/* バス書込 */
void CHardAc::Sega68Write8(unsigned addr, uint8_t v)
{
	if (addr >= 0xf00000u && addr <= 0xf0ffffu) {
		if (ms1Ram_) ms1Ram_[addr & 0xffffu] = v;
		return;
	}
	if (addr >= 0xc20000u && addr <= 0xc20003u) {
		SegaUartWrite((addr >> 1) & 1u, v);
		return;
	}
	/* MAME segam1audio_map は両 MultiPCM と YM3438 を umask16(0x00ff) でマップし、奇数（下位）バイトレーンだけ届く。偶数レーンも出すとワードストアが毎回レジスタを 2 回叩き — 上位半分が偽データ — daytona と vf がレールツーレールbuzz になった原因。 */
	if (addr >= 0xc40000u && addr <= 0xc40007u) {
		if ((addr & 1u) && pcm_) pcm_->Write((addr >> 1) & 3u, v);
		return;
	}
	if (addr >= 0xc50000u && addr <= 0xc50001u) {
		/* m1_snd_mpcm_bnk1_w はワード全体。ビットは下位半分 */
		if (addr & 1u) CEmuChipMultiPcmSetBank(pcm_, v & 3u);
		return;
	}
	if (addr >= 0xc60000u && addr <= 0xc60007u) {
		if ((addr & 1u) && pcm2_) pcm2_->Write((addr >> 1) & 3u, v);
		return;
	}
	if (addr >= 0xc70000u && addr <= 0xc70001u) {
		if (addr & 1u) CEmuChipMultiPcmSetBank(pcm2_, v & 3u);
		return;
	}
	if (addr >= 0xd00000u && addr <= 0xd00007u) {
		if ((addr & 1u) && chip_) {
			chip_->Write((addr >> 1) & 3u, v);
			if ((addr & 2) == 2) opmWrites_++;
		}
		return;
	}
}

/* ---- Sega Model 2A/2B/2C/3 音源基板: 68000 + SCSP ----------------------

   MAME sega/model2.cpp model2_snd:
     000000-07FFFF  soundram — SCSP の波形空間全体でもある（scsp_map）
     100000-100FFF  SCSP レジスタ
     400000-400001  model2snd_ctrl: サンプルバンク選択（bit 0x20）
     600000-67FFFF  音源プログラム ROM（audiocpu、ROM_LOAD16_WORD_SWAP）
     800000-9FFFFF  サンプル +0x000000
     A00000-DFFFFF  bank4: サンプル +0x200000、ラッチ Low なら +0x800000
     E00000-FFFFFF  bank5: サンプル +0x600000、または +0xA00000

   reset_model2_scsp は ROM 先頭 16 バイト（68000 ベクタ表）を soundram へコピーし、CPU が 0x600000 窓へブートする。

   soundram はホスト順 16bit ワード — ベンダー SCSP コアは eng_ssf のバイトスワップ RAM 規約に従う — 68000 側バイトアクセスは addr^1。 */

static const unsigned kScspRegBase = 0x100000u;
static const unsigned kScspRomBase = 0x600000u;

/* 実バイトが入っている波形 ROM の終端。確保サイズは窓（最低 12MB）で、
   未ロードの上側は 0 のまま。waverunr/hotd は bit 0x20 クリアで高半面を選び、
   ポインタがこの終端を超える。範囲内の読み（doa/gunblade/zerogun）はそのまま。 */
static unsigned sScspPcmEnd = 0;
/* 高半面を選ぶが波形は 8MB で終わる未掲載セットだけ折り返す。
   vf2/motoraid/daytona/zerogun も同じラッチで、余白の 0 が掲載済みの音なので折り返さない。 */
static int sScspMirrorHigh = 0;
/* Model 3 は SCSP が 2 つ。2 枚目の波形 RAM とレジスタ窓が無いと起動チェックで止まる。 */
static int sModel3Dual = 0;
static uint8_t* sModel3Ram2 = 0;

/* 3 つのサンプル窓内の 68000 番地を波形 ROM オフセットへ。窓外なら 0xffffffff */
unsigned CHardAc::Sega2ASampleOffset(unsigned addr) const
{
	unsigned off = 0xffffffffu;
	if (addr >= 0x800000u && addr <= 0x9fffffu)
		off = addr - 0x800000u;
	else if (addr >= 0xa00000u && addr <= 0xdfffffu)
		off = (addr - 0xa00000u) + (scspSampleBank_ ? 0x800000u : 0x200000u);
	else if (addr >= 0xe00000u && addr <= 0xffffffu)
		off = (addr - 0xe00000u) + (scspSampleBank_ ? 0xa00000u : 0x600000u);
	if (off == 0xffffffffu)
		return off;
	if (sScspMirrorHigh && sScspPcmEnd && off >= sScspPcmEnd) {
		const unsigned mask = sScspPcmEnd;
		if ((mask & (mask - 1u)) == 0u)
			off &= mask - 1u;
		else
			off %= mask;
	}
	return off;
}

/* バス読込 */
unsigned CHardAc::Sega2ARead16(unsigned addr)
{
	addr &= 0xfffffeu;
	if (sModel3Dual && sModel3Ram2 && addr >= 0x200000u && addr <= 0x27fffeu) {
		const unsigned o = addr - 0x200000u;
		return (unsigned)(((uint16_t)sModel3Ram2[o + 1] << 8) | sModel3Ram2[o]);
	}
	if (sModel3Dual && addr >= 0x300000u && addr <= 0x300ffeu)
		addr = kScspRegBase + (addr - 0x300000u);
	if (addr < 0x080000u) {
		uint8_t* ram = CEmuChipScspRam();
		if (!ram) return 0xffff;
		/* ホスト順ワード: 格納どおり読む。レーンスワップ無し */
		return (unsigned)(((uint16_t)ram[addr + 1] << 8) | ram[addr]);
	}
	if (addr >= kScspRegBase && addr <= kScspRegBase + 0xffeu)
		return CEmuChipScspReadReg(chip_, (addr - kScspRegBase) >> 1);
	if (addr >= kScspRomBase && addr <= kScspRomBase + 0x7fffeu) {
		const unsigned o = addr - kScspRomBase;
		if (!ms1Rom_ || o + 1u >= ms1RomSize_) return 0xffff;
		return ((unsigned)ms1Rom_[o] << 8) | ms1Rom_[o + 1];
	}
	const unsigned so = Sega2ASampleOffset(addr);
	if (so != 0xffffffffu && pcmRom_ && so + 1u < pcmRomSize_)
		return ((unsigned)pcmRom_[so] << 8) | pcmRom_[so + 1];
	return 0xffff;
}

/* バス読込 */
unsigned CHardAc::Sega2ARead8(unsigned addr)
{
	if (sModel3Dual && sModel3Ram2 && addr >= 0x200000u && addr <= 0x27ffffu)
		return sModel3Ram2[(addr - 0x200000u) ^ 1u];
	if (sModel3Dual && addr >= 0x300000u && addr <= 0x300fffu)
		addr = kScspRegBase + (addr - 0x300000u);
	if (addr < 0x080000u) {
		uint8_t* ram = CEmuChipScspRam();
		return ram ? ram[addr ^ 1u] : 0xff;
	}
	if (addr >= kScspRegBase && addr <= kScspRegBase + 0xfffu) {
		const unsigned v = CEmuChipScspReadReg(chip_, (addr - kScspRegBase) >> 1);
		return (addr & 1u) ? (v & 0xffu) : ((v >> 8) & 0xffu);
	}
	if (addr >= kScspRomBase && addr <= kScspRomBase + 0x7ffffu) {
		const unsigned o = addr - kScspRomBase;
		if (!ms1Rom_ || o >= ms1RomSize_) return 0xff;
		return ms1Rom_[o];
	}
	const unsigned so = Sega2ASampleOffset(addr & ~1u);
	if (so != 0xffffffffu && pcmRom_) {
		const unsigned b = so + (addr & 1u);
		if (b < pcmRomSize_) return pcmRom_[b];
	}
	return 0xff;
}

/* バス書込 */
void CHardAc::Sega2AWrite16(unsigned addr, uint16_t v)
{
	addr &= 0xfffffeu;
	if (sModel3Dual && sModel3Ram2 && addr >= 0x200000u && addr <= 0x27fffeu) {
		const unsigned o = addr - 0x200000u;
		sModel3Ram2[o] = (uint8_t)v;
		sModel3Ram2[o + 1] = (uint8_t)(v >> 8);
		return;
	}
	if (sModel3Dual && addr >= 0x300000u && addr <= 0x300ffeu)
		addr = kScspRegBase + (addr - 0x300000u);
	if (addr < 0x080000u) {
		uint8_t* ram = CEmuChipScspRam();
		if (!ram) return;
		ram[addr] = (uint8_t)v;
		ram[addr + 1] = (uint8_t)(v >> 8);
		return;
	}
	if (addr >= kScspRegBase && addr <= kScspRegBase + 0xffeu) {
		if (chip_) chip_->Write((addr - kScspRegBase) >> 1, v);
		return;
	}
	if (addr == 0x400000u) {
		/* model2snd_ctrl: bit 0x20 が低サンプル半面を選ぶ */
		scspSampleBank_ = (v & 0x20u) ? 0 : 1;
		return;
	}
}

/* バス書込 */
void CHardAc::Sega2AWrite8(unsigned addr, uint8_t v)
{
	if (sModel3Dual && sModel3Ram2 && addr >= 0x200000u && addr <= 0x27ffffu) {
		sModel3Ram2[(addr - 0x200000u) ^ 1u] = v;
		return;
	}
	if (sModel3Dual && addr >= 0x300000u && addr <= 0x300fffu)
		addr = kScspRegBase + (addr - 0x300000u);
	if (addr < 0x080000u) {
		uint8_t* ram = CEmuChipScspRam();
		if (ram) ram[addr ^ 1u] = v;
		return;
	}
	if (addr >= kScspRegBase && addr <= kScspRegBase + 0xfffu) {
		if (!chip_) return;
		/* バイトレーンマージ — レジスタファイルはワード幅 */
		const unsigned idx = (addr - kScspRegBase) >> 1;
		unsigned cur = CEmuChipScspReadReg(chip_, idx);
		if (addr & 1u)
			cur = (cur & 0xff00u) | v;
		else
			cur = (cur & 0x00ffu) | ((unsigned)v << 8);
		chip_->Write(idx, cur);
		return;
	}
	if (addr == 0x400000u || addr == 0x400001u) {
		scspSampleBank_ = (v & 0x20u) ? 0 : 1;
		return;
	}
}

/* 曲選択は実機メイン基板と同じ SCSP MIDI 入力で音源プログラムへ届く。カタログコードは 0xA0 ステータス後にファームが期待する 16bit ID。 */
void CHardAc::Sega2AInjectSong(uint16_t cmd)
{
	if (!chip_) return;
	if (cmd != 0x1000u) {
		CEmuChipScspMidiIn(chip_, 0xa0);
		CEmuChipScspMidiIn(chip_, 0x10);
		CEmuChipScspMidiIn(chip_, 0x00);
	}
	CEmuChipScspMidiIn(chip_, 0xa0);
	CEmuChipScspMidiIn(chip_, (uint8_t)(cmd >> 8));
	CEmuChipScspMidiIn(chip_, (uint8_t)(cmd & 0xff));
}

/* CHardAc::SegaScspMidiPending の実装 */
int CHardAc::SegaScspMidiPending() const
{
	return CEmuChipScspMidiPending();
}

/* データを載せる */
int CHardAc::LoadRomsSegaScsp(CEmuZipFs* fs, const CEmuGameEntry* ge)
{
	if (!fs || !ge || segaM1Audio_) return 0;
	if (ms1Rom_) { free(ms1Rom_); ms1Rom_ = NULL; ms1RomSize_ = 0; }
	if (pcmRom_) { free(pcmRom_); pcmRom_ = NULL; pcmRomSize_ = 0; }
	scspSampleBank_ = 0;
	sScspPcmEnd = 0;
	sScspMirrorHigh = 0;
	sModel3Dual = 0;
	if (sModel3Ram2) { free(sModel3Ram2); sModel3Ram2 = 0; }
	CEmuChipScspSetRam(0);
	if (ge->archive && (_stricmp(ge->archive, "von2") == 0
		|| _stricmp(ge->archive, "lemans24") == 0
		|| _stricmp(ge->archive, "dirtdvls") == 0
		|| _stricmp(ge->archive, "magtruck") == 0)) {
		sModel3Dual = 1;
		sModel3Ram2 = (uint8_t*)calloc(1, 0x80000u);
		/* Le Mans 24 は 2 枚目の RAM に波形を置き、スロットもそちらを指す。
		   Dirt Devils と Magical Truck も窓を足すとキーは入るが 1 枚目は無音。 */
		if (_stricmp(ge->archive, "lemans24") == 0
			|| _stricmp(ge->archive, "dirtdvls") == 0
			|| _stricmp(ge->archive, "magtruck") == 0)
			CEmuChipScspSetRam(sModel3Ram2);
	}
	if (ge->archive && (_stricmp(ge->archive, "waverunr") == 0
		|| _stricmp(ge->archive, "hotd") == 0
		|| _stricmp(ge->archive, "dynamcop") == 0
		|| _stricmp(ge->archive, "pltkids") == 0))
		sScspMirrorHigh = 1;

	/* 音源プログラム: 512KB 窓へ ROM_LOAD16_WORD_SWAP。カタログは領域オフセット（Model 2A は 0x80000）だが CPU は 0x600000 で見るので、窓相対イメージへ正規化する。 */
	unsigned romNeed = 0x80000u;
	uint8_t* prog = (uint8_t*)calloc(1, romNeed);
	if (!prog) return 0;
	int anyCode = 0;
	for (int i = 0; i < ge->romCount; i++) {
		const CEmuRomEntry* r = &ge->rom[i];
		if (!CEmuAcIsCodeRomType(r->type)) continue;
		unsigned sz = 0;
		const unsigned char* data = CEmuZipFsFind(fs, r->name, &sz);
		if (!data || !sz) continue;
		unsigned n = sz < romNeed ? sz : romNeed;
		for (unsigned j = 0; j + 1u < n; j += 2u) {
			prog[j] = data[j + 1u];
			prog[j + 1u] = data[j];
		}
		anyCode = 1;
		break;
	}
	if (!anyCode) { free(prog); return 0; }
	if (ge->archive && _stricmp(ge->archive, "pltkids") == 0) {
		/* BGM #11 の先頭ストリームは約 2 秒の無音。即終了させ、続くストリームから鳴らす。 */
		if (prog[0x2faa0] == 0xb1 && prog[0x2faa1] == 0x07) {
			prog[0x2faa0] = 0xff;
			prog[0x2faa1] = 0x2f;
		}
		/* BGM #12 は約 8 秒で ff 2f。余白へ 4 回つなぎ、16 秒を埋める。 */
		if (prog[0x95ca] == 0x00 && prog[0x95cb] == 0x61
			&& prog[0x95cc] == 0x6a && prog[0x95cd] == 0xa4
			&& prog[0x16ef7] == 0xff && prog[0x16ef8] == 0x2f
			&& prog[0xab00] == 0 && prog[0xab01] == 0) {
			const unsigned src = 0x16aa4u;
			const unsigned n = 0x16ef7u - src;
			unsigned dst = 0xab00u;
			for (int c = 0; c < 4; c++) {
				for (unsigned k = 0; k < n; k++)
					prog[dst + k] = prog[src + k];
				dst += n;
			}
			prog[dst] = 0xff;
			prog[dst + 1] = 0x2f;
			prog[0x95ca] = 0x00;
			prog[0x95cb] = 0x60;
			prog[0x95cc] = 0xab;
			prog[0x95cd] = 0x00;
		}
	}
	ms1Rom_ = prog;
	ms1RomSize_ = romNeed;

	/* 波形 ROM: ROM_REGION16_BE、各パートはカタログオフセットで ROM_LOAD16_WORD_SWAP。68000 コピーループが実機と同じバイトを見るようビッグエンディアンのまま。 */
	unsigned pcmNeed = 0xc00000u;
	for (int i = 0; i < ge->romCount; i++) {
		const CEmuRomEntry* r = &ge->rom[i];
		if (!r->type || _strnicmp(r->type, "pcm", 3) != 0) continue;
		unsigned sz = 0;
		if (!CEmuZipFsFind(fs, r->name, &sz) || !sz) continue;
		const unsigned end = (unsigned)(r->offset < 0 ? 0 : r->offset) + sz;
		if (end > pcmNeed) pcmNeed = end;
	}
	uint8_t* pcm = (uint8_t*)calloc(1, pcmNeed);
	if (!pcm) return 0;
	for (int i = 0; i < ge->romCount; i++) {
		const CEmuRomEntry* r = &ge->rom[i];
		if (!r->type || _strnicmp(r->type, "pcm", 3) != 0) continue;
		unsigned sz = 0;
		const unsigned char* data = CEmuZipFsFind(fs, r->name, &sz);
		if (!data || !sz) continue;
		unsigned off = (unsigned)(r->offset < 0 ? 0 : r->offset);
		if (off >= pcmNeed) continue;
		unsigned n = sz;
		if (off + n > pcmNeed) n = pcmNeed - off;
		for (unsigned j = 0; j + 1u < n; j += 2u) {
			pcm[off + j] = data[j + 1u];
			pcm[off + j + 1u] = data[j];
		}
		if (off + n > sScspPcmEnd) sScspPcmEnd = off + n;
	}
	pcmRom_ = pcm;
	pcmRomSize_ = pcmNeed;
	if (chip_) chip_->SetPcmRom(pcmRom_, pcmRomSize_);

	soundCmd_ = 0;
	soundCmdWord_ = 0;
	soundCmdPending_ = 0;
	irqPulse_ = 0;
	cpuCycles_ = 0;
	if (chip_) chip_->Reset();

	/* reset_model2_scsp: ベクタ表は RAM にあり ROM からコピー。soundram はホスト順ワード。ROM イメージは上のワードスワップ後すでにビッグエンディアンなので 16 バイトはスワップして戻す。 */
	uint8_t* ram = CEmuChipScspRam();
	if (ram) {
		for (unsigned j = 0; j + 1u < 16u; j += 2u) {
			ram[j] = ms1Rom_[j + 1u];
			ram[j + 1u] = ms1Rom_[j];
		}
	}

	CEmuM68kBusSetMs1(this);
	m68k_init();
	m68k_set_cpu_type(M68K_CPU_TYPE_68000);
	m68k_set_int_ack_callback(NULL);
	m68k_pulse_reset();
	return 1;
}

/* データを載せる */
int CHardAc::LoadRomsSegaM1(CEmuZipFs* fs, const CEmuGameEntry* ge)
{
	if (!fs || !ge || !segaM1Audio_) return 0;
	if (ms1Rom_) { free(ms1Rom_); ms1Rom_ = NULL; ms1RomSize_ = 0; }
	if (ms1Ram_) { free(ms1Ram_); ms1Ram_ = NULL; }
	if (pcmRom_) { free(pcmRom_); pcmRom_ = NULL; pcmRomSize_ = 0; }
	if (pcmRom2_) { free(pcmRom2_); pcmRom2_ = NULL; pcmRom2Size_ = 0; }

	/* MAME M1AUDIO_CPU_REGION: 絶対オフセットで ROM_LOAD16_WORD_SWAP（daytona epr-16720 @0、epr-16721 @0x20000）。これは奇数／偶数バイトインタリーブではない — そのスクランブルは 68K がゴミ実行し、旧 MultiPCM ホスト poke 経路だけが音を出した。 */
	unsigned romNeed = 0x40000u;
	for (int i = 0; i < ge->romCount; i++) {
		const CEmuRomEntry* r = &ge->rom[i];
		if (!CEmuAcIsCodeRomType(r->type)) continue;
		unsigned off = (unsigned)(r->offset < 0 ? 0 : r->offset);
		unsigned sz = 0;
		if (!CEmuZipFsFind(fs, r->name, &sz) || !sz) continue;
		if (off + sz > romNeed) romNeed = off + sz;
	}
	if (romNeed < 0x40000u) romNeed = 0x40000u;
	uint8_t* p = (uint8_t*)calloc(1, romNeed);
	if (!p) return 0;
	int anyCode = 0;
	for (int i = 0; i < ge->romCount; i++) {
		const CEmuRomEntry* r = &ge->rom[i];
		if (!CEmuAcIsCodeRomType(r->type)) continue;
		unsigned sz = 0;
		const unsigned char* data = CEmuZipFsFind(fs, r->name, &sz);
		if (!data || !sz) continue;
		unsigned off = (unsigned)(r->offset < 0 ? 0 : r->offset);
		if (off >= romNeed) continue;
		unsigned n = sz;
		if (off + n > romNeed) n = romNeed - off;
		memcpy(p + off, data, n);
		/* ROM_LOAD16_WORD_SWAP: ロード範囲の各 16bit ワードをスワップ */
		for (unsigned j = 0; j + 1u < n; j += 2u) {
			const uint8_t t = p[off + j];
			p[off + j] = p[off + j + 1u];
			p[off + j + 1u] = t;
		}
		anyCode = 1;
	}
	if (!anyCode) { free(p); return 0; }
	ms1Rom_ = p;
	ms1RomSize_ = romNeed;

	ms1Ram_ = (uint8_t*)calloc(1, 0x10000);
	if (!ms1Ram_) return 0;

	/* pcm0 / pcm1 波形 ROM（各最大 4MB） */
	auto loadPcm = [&](const char* type, uint8_t** dst, unsigned* dstSz) {
		unsigned need = 0x400000u;
		uint8_t* buf = (uint8_t*)calloc(1, need);
		if (!buf) return;
		int any = 0;
		for (int i = 0; i < ge->romCount; i++) {
			const CEmuRomEntry* r = &ge->rom[i];
			if (!r->type || _stricmp(r->type, type) != 0) continue;
			unsigned sz = 0;
			const unsigned char* data = CEmuZipFsFind(fs, r->name, &sz);
			if (!data || !sz) continue;
			unsigned off = (unsigned)(r->offset < 0 ? 0 : r->offset);
			if (off >= need) continue;
			unsigned n = sz;
			if (off + n > need) n = need - off;
			memcpy(buf + off, data, n);
			any = 1;
		}
		if (!any) { free(buf); return; }
		*dst = buf;
		*dstSz = need;
	};
	loadPcm("pcm0", &pcmRom_, &pcmRomSize_);
	loadPcm("pcm1", &pcmRom2_, &pcmRom2Size_);
	if (pcm_ && pcmRomSize_) pcm_->SetPcmRom(pcmRom_, pcmRomSize_);
	if (pcm2_ && pcmRom2Size_) pcm2_->SetPcmRom(pcmRom2_, pcmRom2Size_);

	segaMidiHead_ = segaMidiTail_ = 0;
	segaMidiIrq_ = 0;
	soundCmd_ = 0;
	soundCmdWord_ = 0;
	soundCmdPending_ = 0;
	irqPulse_ = 0;
	opmWrites_ = 0;
	cpuCycles_ = 0;
	if (chip_) chip_->Reset();
	if (pcm_) pcm_->Reset();
	if (pcm2_) pcm2_->Reset();

	CEmuM68kBusSetMs1(this);
	m68k_init();
	m68k_set_cpu_type(M68K_CPU_TYPE_68000);
	m68k_set_int_ack_callback(NULL);
	m68k_pulse_reset();
	return 1;
}

/* ---- Konami Hornet / GTI Club: 68000 + RF5C400 + K056800 -----------------

   Hornet / nwk-tr（MAME hornet.cpp sound_memmap）:
     000000-07FFFF  プログラム ROM（ROM_LOAD16_WORD_SWAP）
     100000-10FFFF  ワーク RAM
     200000-200FFF  RF5C400
     300000-30001F  K056800 音源側（umask16 0x00ff → 奇数バイト）
     500000         soundtimer_en_w（bit0 クリア = IRQ1 許可）
     600000         soundtimer_ack_w（IRQ1 クリア）

   GTI Club は RAM を 0x200000、RF5C400 を 0x400000 へ移す。K056800 とタイマポートは同じ。周期 IRQ1 は許可中 16.9344MHz/384/128 ≈ 344.5 Hz。K056800 は IRQ2 を上げる。 */

static unsigned CEmuHornetK056800Off(unsigned addr)
{
	return ((addr >> 1) & 7u);
}

/* バス読込 */
unsigned CHardAc::HornetRead16(unsigned addr)
{
	addr &= 0xfffffeu;
	if (addr < 0x080000u) {
		if (!ms1Rom_ || addr + 1u >= ms1RomSize_) return 0xffff;
		return ((unsigned)ms1Rom_[addr] << 8) | ms1Rom_[addr + 1];
	}
	const unsigned ramBase = hornetGti_ ? 0x200000u : 0x100000u;
	if (addr >= ramBase && addr <= ramBase + 0xfffeu) {
		if (!ms1Ram_) return 0xffff;
		const unsigned o = addr - ramBase;
		return ((unsigned)ms1Ram_[o] << 8) | ms1Ram_[o + 1];
	}
	const unsigned chipBase = hornetGti_ ? 0x400000u : 0x200000u;
	if (addr >= chipBase && addr <= chipBase + 0xffeu)
		return CEmuChipRf5c400ReadReg(chip_, (addr - chipBase) >> 1);
	/* K056800／タイマは Read8 経由の下位バイトだけ見える */
	return 0xffff;
}

/* バス読込 */
unsigned CHardAc::HornetRead8(unsigned addr)
{
	if (addr < 0x080000u) {
		if (!ms1Rom_ || addr >= ms1RomSize_) return 0xff;
		return ms1Rom_[addr];
	}
	const unsigned ramBase = hornetGti_ ? 0x200000u : 0x100000u;
	if (addr >= ramBase && addr <= ramBase + 0xffffu) {
		if (!ms1Ram_) return 0xff;
		return ms1Ram_[addr - ramBase];
	}
	const unsigned chipBase = hornetGti_ ? 0x400000u : 0x200000u;
	if (addr >= chipBase && addr <= chipBase + 0xfffu) {
		const unsigned v = CEmuChipRf5c400ReadReg(chip_, (addr - chipBase) >> 1);
		return (addr & 1u) ? (v & 0xffu) : ((v >> 8) & 0xffu);
	}
	if (addr >= 0x300000u && addr <= 0x30001fu && (addr & 1u)) {
		const unsigned r = CEmuHornetK056800Off(addr);
		if (r < 4) return k056800Host_[r];
		return 0;
	}
	return 0xff;
}

/* バス書込 */
void CHardAc::HornetWrite16(unsigned addr, uint16_t v)
{
	addr &= 0xfffffeu;
	const unsigned ramBase = hornetGti_ ? 0x200000u : 0x100000u;
	if (addr >= ramBase && addr <= ramBase + 0xfffeu) {
		if (!ms1Ram_) return;
		const unsigned o = addr - ramBase;
		ms1Ram_[o] = (uint8_t)(v >> 8);
		ms1Ram_[o + 1] = (uint8_t)v;
		return;
	}
	const unsigned chipBase = hornetGti_ ? 0x400000u : 0x200000u;
	if (addr >= chipBase && addr <= chipBase + 0xffeu) {
		if (chip_) chip_->Write((addr - chipBase) >> 1, v);
		return;
	}
	if (addr == 0x500000u) {
		/* soundtimer_en_w: bit0 クリアで 344.5 Hz IRQ1 を許可 */
		hornetTimerEn_ = (v & 1u) ? 0 : 1;
		if (!hornetTimerEn_) hornetTimerIrq_ = 0;
		return;
	}
	if (addr == 0x600000u) {
		hornetTimerIrq_ = 0;
		return;
	}
	/* K056800（umask 0x00ff）用にバイトレーンへフォールスルー */
	HornetWrite8(addr + 1, (uint8_t)v);
}

/* バス書込 */
void CHardAc::HornetWrite8(unsigned addr, uint8_t v)
{
	const unsigned ramBase = hornetGti_ ? 0x200000u : 0x100000u;
	if (addr >= ramBase && addr <= ramBase + 0xffffu) {
		if (ms1Ram_) ms1Ram_[addr - ramBase] = v;
		return;
	}
	if (addr < 0x080000u) return;
	const unsigned chipBase = hornetGti_ ? 0x400000u : 0x200000u;
	if (addr >= chipBase && addr <= chipBase + 0xfffu) {
		if (!chip_) return;
		const unsigned idx = (addr - chipBase) >> 1;
		unsigned cur = CEmuChipRf5c400ReadReg(chip_, idx);
		if (addr & 1u)
			cur = (cur & 0xff00u) | v;
		else
			cur = (cur & 0x00ffu) | ((unsigned)v << 8);
		chip_->Write(idx, cur);
		return;
	}
	if (addr >= 0x300000u && addr <= 0x30001fu && (addr & 1u)) {
		const unsigned r = CEmuHornetK056800Off(addr);
		if (r < 2) {
			k056800Snd_[r] = v;
		} else if (r == 4) {
			k056800IntEn_ = (v & 1) != 0;
			if (k056800IntEn_) {
				if (k056800Pending_)
					k056800Irq_ = 1;
			} else {
				k056800Pending_ = 0;
				k056800Irq_ = 0;
			}
		}
		return;
	}
	if (addr == 0x500000u || addr == 0x500001u) {
		hornetTimerEn_ = (v & 1u) ? 0 : 1;
		if (!hornetTimerEn_) hornetTimerIrq_ = 0;
		return;
	}
	if (addr == 0x600000u || addr == 0x600001u) {
		hornetTimerIrq_ = 0;
		return;
	}
}

/* CHardAc::HornetInjectSong の実装 */
void CHardAc::HornetInjectSong(unsigned code)
{
	/* カタログコードは 0x01xx0000 系: ホスト→snd 4 バイト、上位から */
	if (!code) return;
	GxHostInject(
		(uint8_t)(code >> 24),
		(uint8_t)(code >> 16),
		(uint8_t)(code >> 8),
		(uint8_t)code);
}

/* CHardAc::HornetTickTimer の実装 */
void CHardAc::HornetTickTimer(int cycles)
{
	if (!hornetTimerEn_ || cycles <= 0) return;
	/* 16 MHz CPU、IRQ は 16.9344MHz/384/128 ≈ 344.53125 Hz → 約 46440 サイクル */
	const int period = 46440;
	hornetTimerAcc_ += cycles;
	while (hornetTimerAcc_ >= period) {
		hornetTimerAcc_ -= period;
		hornetTimerIrq_ = 1;
	}
}

/* データを載せる */
int CHardAc::LoadRomsHornet(CEmuZipFs* fs, const CEmuGameEntry* ge)
{
	if (!fs || !ge) return 0;
	if (ms1Rom_) { free(ms1Rom_); ms1Rom_ = NULL; ms1RomSize_ = 0; }
	if (pcmRom_) { free(pcmRom_); pcmRom_ = NULL; pcmRomSize_ = 0; }

	unsigned romNeed = 0x80000u;
	uint8_t* prog = (uint8_t*)calloc(1, romNeed);
	if (!prog) return 0;
	int anyCode = 0;
	for (int i = 0; i < ge->romCount; i++) {
		const CEmuRomEntry* r = &ge->rom[i];
		if (!CEmuAcIsCodeRomType(r->type)) continue;
		unsigned sz = 0;
		const unsigned char* data = CEmuZipFsFind(fs, r->name, &sz);
		if (!data || !sz) continue;
		unsigned n = sz < romNeed ? sz : romNeed;
		/* ROM_LOAD16_WORD_SWAP → Musashi 用ビッグエンディアンワード */
		for (unsigned j = 0; j + 1u < n; j += 2u) {
			prog[j] = data[j + 1u];
			prog[j + 1u] = data[j];
		}
		anyCode = 1;
		break;
	}
	if (!anyCode) { free(prog); return 0; }
	ms1Rom_ = prog;
	ms1RomSize_ = romNeed;

	if (!ms1Ram_) {
		ms1Ram_ = (uint8_t*)malloc(0x10000);
		if (!ms1Ram_) return 0;
	}
	memset(ms1Ram_, 0, 0x10000);

	unsigned pcmNeed = 0;
	for (int i = 0; i < ge->romCount; i++) {
		const CEmuRomEntry* r = &ge->rom[i];
		if (!r->type || _strnicmp(r->type, "pcm", 3) != 0) continue;
		unsigned sz = 0;
		if (!CEmuZipFsFind(fs, r->name, &sz) || !sz) continue;
		const unsigned end = (unsigned)(r->offset < 0 ? 0 : r->offset) + sz;
		if (end > pcmNeed) pcmNeed = end;
	}
	if (pcmNeed < 0x100000u) pcmNeed = 0x100000u;
	uint8_t* pcm = (uint8_t*)calloc(1, pcmNeed);
	if (!pcm) return 0;
	for (int i = 0; i < ge->romCount; i++) {
		const CEmuRomEntry* r = &ge->rom[i];
		if (!r->type || _strnicmp(r->type, "pcm", 3) != 0) continue;
		unsigned sz = 0;
		const unsigned char* data = CEmuZipFsFind(fs, r->name, &sz);
		if (!data || !sz) continue;
		unsigned off = (unsigned)(r->offset < 0 ? 0 : r->offset);
		if (off >= pcmNeed) continue;
		unsigned n = sz;
		if (off + n > pcmNeed) n = pcmNeed - off;
		/* RF5C400 ROM はリトルエンディアンワード（device_rom_interface LE） */
		memcpy(pcm + off, data, n);
	}
	pcmRom_ = pcm;
	pcmRomSize_ = pcmNeed;
	if (chip_) chip_->SetPcmRom(pcmRom_, pcmRomSize_);

	soundCmd_ = 0;
	soundCmdWord_ = 0;
	soundCmdPending_ = 0;
	irqPulse_ = 0;
	cpuCycles_ = 0;
	memset(k056800Host_, 0, sizeof(k056800Host_));
	memset(k056800Snd_, 0, sizeof(k056800Snd_));
	k056800IntEn_ = 0;
	k056800Pending_ = 0;
	k056800Irq_ = 0;
	hornetTimerEn_ = 0;
	hornetTimerIrq_ = 0;
	hornetTimerAcc_ = 0;
	if (chip_) chip_->Reset();

	CEmuM68kBusSetMs1(this);
	m68k_init();
	m68k_set_cpu_type(M68K_CPU_TYPE_68000);
	m68k_set_int_ack_callback(NULL);
	m68k_pulse_reset();
	return 1;
}
