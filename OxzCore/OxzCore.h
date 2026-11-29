#pragma once
/*
  oxz 独自書庫 (OXZPKG)。7z とは別の印。
  ファイルごとに複数の公開コーデックを試し、小さい方を残す。
  フィルタは高速スコアとエントロピー判定で先にふるい、効くものだけ各コーデックへ渡す。
  レベル 4 以上は、まず速い設定で試し、有望な高圧縮方式だけを本番設定へ昇格する。大きいファイルの標本でも同じ。
  256KB 以下はファイル全体で方式を決める。それより大きいファイルは先頭から末尾まで等間隔に 8 箇所、合計 128KB を集めて決める。
  実行形式以外で標本が zstd でも元の 4% 未満まで小さくなるファイルは、遅い方式を試さず速い方式で全体を書く。
  16bit PCM は FLAC / ALAC / TTA、無圧縮の BMP・TGA・PPM・PGM・DDS は 2次元 MED + 色相関除去 (Pict2) や行フィルタ、無圧縮 AVI はフレーム差分を使う。
  64KB 以下の一般データには LZSS、構造化バイナリ・テキストには BCM (BWT+CM)・ROLZ (BALZ系)・rANS も試す。
  同一内容のファイルはデータ領域を共有 (重複排除) し、圧縮と保存の両方を省く。
  大きなファイルの圧縮と展開は、コーデックの内側でもスレッドに分ける。既存書庫 (v1) の展開互換は 100% 維持する。
  PPMd は展開が重いので 8MB を超えるファイルには使わない。それ以下でも他方式より 5% 以上小さいときだけ使う。
  同点なら展開の軽い方。拡張子では除外しない。サイズは 64 ビット。
  既存の 7z 形式 oxz は base としてそのまま持ち、変わったファイルだけ足す。

  Zstandard  https://github.com/facebook/zstd        BSD / GPLv2
  LZ4        https://github.com/lz4/lz4              BSD-2-Clause
  libdeflate https://github.com/ebiggers/libdeflate  MIT
  Brotli     https://github.com/google/brotli        MIT
  Lizard     https://github.com/inikep/lizard        BSD-2-Clause
  LZFSE      https://github.com/lzfse/lzfse          BSD
  bzip2      https://sourceware.org/bzip2/           bzip2 license
  LZMA2 / PPMd / BCJ-x86  Igor Pavlov, Dmitry Shkarin, public domain
  BCM / ROLZ (BALZ) / SA-IS / rANS / MED+YCoCg-R     public domain algorithms
*/
#include <stddef.h>
#include <stdint.h>
#include <wchar.h>

#ifdef __cplusplus
extern "C" {
#endif

#define OXZ_CORE_OK 0
#define OXZ_CORE_ERR 2
#define OXZ_CORE_EMPTY 3
#define OXZ_CORE_CANCEL 4

/* Codec method IDs (0..18: v1 compatible, 19..22: v2 minor high-ratio codecs) */
enum {
	OXZ_M_STORE = 0,
	OXZ_M_ZSTD = 1,
	OXZ_M_LZ4 = 2,
	OXZ_M_DEFLATE = 3,
	OXZ_M_LZMA2 = 4,
	OXZ_M_BROTLI = 5,
	OXZ_M_TOMB = 6,
	OXZ_M_DIR = 7,
	OXZ_M_RAWDEFLATE = 8,
	OXZ_M_LIZARD = 9,
	OXZ_M_LZFSE = 10,
	OXZ_M_BZIP2 = 11,
	OXZ_M_PPMD = 12,
	OXZ_M_FLAC = 13,
	OXZ_M_ALAC = 14,
	OXZ_M_TTA = 15,
	OXZ_M_PICT = 16,
	OXZ_M_VID = 17,
	OXZ_M_LZSS = 18,
	OXZ_M_BCM = 19,
	OXZ_M_ROLZ = 20,
	OXZ_M_RANS = 21,
	OXZ_M_PICT2 = 22
};

/* Pre-filter bitmask flags (1,2,4: v1 compatible, 8,16,32: v2 filters) */
enum {
	OXZ_F_RIP = 1,
	OXZ_F_DELTA1 = 2,
	OXZ_F_DELTA4 = 4,
	OXZ_F_BCJ86 = 8,
	OXZ_F_SHUF4 = 16,
	OXZ_F_SHUF2 = 32
};

typedef void (*OxzCoreProgFn)(const wchar_t* name, unsigned index, unsigned total, int pct, void* user);
/* 埋め込み 7z を dest へ展開する。0 で成功。 */
typedef int (*OxzCoreBaseFn)(const wchar_t* sevenPath, const wchar_t* destDir, void* user);
typedef void (*OxzCoreVerifyFn)(const wchar_t* name, uint64_t unpacked, uint64_t packed,
    uint16_t method, uint16_t flags, uint32_t crc, int ok, void* user);

typedef struct OxzCoreInput {
	const wchar_t* rel;
	const wchar_t* disk;
	int isDir;
} OxzCoreInput;

int OxzCoreIsPkg(const wchar_t* path);
void OxzCoreForget(void);
/* 1 は速く、10 は小さい。未設定時は 10。 */
int OxzCoreSetLevel(int level);
int OxzCoreGetLevel(void);
void OxzCoreSetPpmd(int on);
int OxzCoreGetPpmd(void);
/* 1 にすると旧版 (v1: method 0..18, flags 0..7) のみで圧縮する。既定は 0 (新コーデック有効)。 */
void OxzCoreSetCompat(int v1Only);
int OxzCoreGetCompat(void);
/* 0 は自動。1 から 64 まで。 */
void OxzCoreSetThreads(int n);
int OxzCoreGetThreads(void);
/* 実行中の圧縮・展開・検査の中断要求。 */
void OxzCoreCancel(void);
void OxzCoreResetCancel(void);
int OxzCoreIsCancelled(void);
uint32_t OxzCoreCrc32(const void* data, size_t n);

/* 展開直後の作業フォルダを覚える。archive は 7z 形式 oxz、OXZPKG、または無い。 */
int OxzCoreRemember(const wchar_t* workDir, const wchar_t* archiveOrNull);
/* 覚えている一覧から rel を外す。フォルダなら中も外す。 */
int OxzCoreDrop(const wchar_t* rel);
/* 覚えている名前を付け替える。圧縮データはそのまま。 */
int OxzCoreRename(const wchar_t* oldRel, const wchar_t* newRel);
/* 覚えている圧縮ブロックを 1 ファイルだけ展開する。 */
int OxzCoreMaterialize(const wchar_t* rel, const wchar_t* destPath);
/* 作業フォルダを書庫にする。変わっていない圧縮済みデータはコピーする。 */
int OxzCoreSave(const wchar_t* workDir, const wchar_t* archive, unsigned long long* outBytes,
    OxzCoreProgFn prog, void* progUser);
/* 一時フォルダへコピーせず、元パス一覧から直接書庫を作成する (既存 OXZPKG への高速追記にも対応)。 */
int OxzCoreSaveInputs(const OxzCoreInput* inputs, size_t inputCount,
    const wchar_t* existingArchiveOrNull, const wchar_t* destArchive,
    unsigned long long* outBytes, OxzCoreProgFn prog, void* progUser);
int OxzCoreExtract(const wchar_t* archive, const wchar_t* dest,
    OxzCoreBaseFn baseFn, void* baseUser, OxzCoreProgFn prog, void* progUser);
/* ディスク書き出し無しでメモリマップ上から全エントリを並列展開・CRC検証する。 */
int OxzCoreVerify(const wchar_t* archive, OxzCoreBaseFn baseFn, void* baseUser,
    OxzCoreVerifyFn itemFn, void* itemUser, OxzCoreProgFn prog, void* progUser);

typedef struct OxzCoreItem {
	wchar_t* name;
	int isDir;
	int tomb;
	int overlay; /* ディレクトリ上の番号。overlay で無い項目は -1 */
	uint64_t unpacked;
	uint64_t mtime;
	uint16_t method;
	uint16_t flags;
	uint64_t packed;
	uint32_t attr;
} OxzCoreItem;

int OxzCoreReadDir(const wchar_t* archive, OxzCoreItem** items, int* count,
    uint64_t* baseOff, uint64_t* baseSize);
/* 開いている書庫の、削除していない項目。 */
int OxzCoreList(OxzCoreItem** items, int* count);
void OxzCoreFreeItems(OxzCoreItem* items, int count);
/* overlay を展開し、フィルタも戻したバイトを malloc する。 */
int OxzCoreReadOverlay(const wchar_t* archive, int overlay, void** data, size_t* size);
void OxzCoreFree(void* p);
int OxzSpeedSelfTest(void);

#ifdef __cplusplus
}
#endif
