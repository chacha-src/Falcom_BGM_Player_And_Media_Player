// 本体 ogg.exe（x64）と KpiHost32（x86）が同じソースを使う。ホストは VstMidiEngine_k32.cpp 経由。
// 以前はホスト側にコピーがあり、VST2 修正が ogg.exe にしか入らなかった。
// KPIHOST32_BUILD 時は stdafx.h が MFC 無しヘッダへ切り替わる。
#include "stdafx.h"
#include "VstMidiEngine.h"
#include "Vst3Host.h"
#include "third_party/vst2/aeffect.h"
#include "Sf2Vst2.h"
#include "kb_sasami/source/sasami_midi.h"
#include "kb_sasami/source/sasami_file.h"

/* CRender の GS VST 欄。空なら .mpy/.mpw2 の自動マップは XG。 */
extern "C" int SasamiHostGsVstReady(void)
{
	return (savedata.vstMultiDll[0] != 0) ? 1 : 0;
}
#include <vector>
#include <string>

#include <math.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include <stdarg.h>
#include <shlobj.h>
#include <knownfolders.h>
#include <mmsystem.h>
#include <process.h>

#ifndef KPIHOST32_BUILD
#include "kpi_host_ipc.h"
#include "KpiHostClient.h"
#include "resource.h"
#include "VstHostDlg.h"
#include "ComposerConvert.h"
#include "MidiPack.h"
#else
#include "KpiHost32VstLive.h"
#endif
#pragma comment(lib, "winmm.lib")
static int ProbeLoadedEffectAudible(AEffect* effect);
static int ProbeLoadedVst3Audible(Vst3Inst* vst3, int drums);

#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shell32.lib")


static volatile LONG g_liveShuttingDown = 0;


static void MmCompactKey(const wchar_t* s, wchar_t* out, int outN)
{
	int j = 0;
	if (!out || outN <= 0) return;
	out[0] = 0;
	if (!s) return;
	for (; *s && j < outN - 1; ++s) {
		wchar_t c = *s;
		if (c >= L'a' && c <= L'z') c = (wchar_t)(c - 32);
		if (c == L'-' || c == L'_' || c == L' ' || c == L'\t' || c == L'.')
			continue;
		out[j++] = c;
	}
	out[j] = 0;
}

static int MmIsolated55(const wchar_t* s)
{
	if (!s || !s[0]) return 0;
	for (int i = 0; s[i]; ++i) {
		if (s[i] != L'5' || s[i + 1] != L'5') continue;
		const wchar_t prev = (i > 0) ? s[i - 1] : 0;
		const wchar_t next = s[i + 2];
		const int prevDig = (prev >= L'0' && prev <= L'9');
		const int nextDig = (next >= L'0' && next <= L'9');
		if (!prevDig && !nextDig) return 1;
		++i;
	}
	return 0;
}

static int MmIsAlnumW(wchar_t c)
{
	return (c >= L'0' && c <= L'9') || (c >= L'A' && c <= L'Z') || (c >= L'a' && c <= L'z');
}

static int MmHasToken(const wchar_t* s, const wchar_t* tok)
{
	if (!s || !tok || !tok[0]) return 0;
	const int tn = (int)wcslen(tok);
	for (int i = 0; s[i]; ++i) {
		int j = 0;
		for (; tok[j] && s[i + j]; ++j) {
			wchar_t a = s[i + j];
			wchar_t b = tok[j];
			if (a >= L'a' && a <= L'z') a = (wchar_t)(a - 32);
			if (b >= L'a' && b <= L'z') b = (wchar_t)(b - 32);
			if (a != b) break;
		}
		if (tok[j]) continue;
		const wchar_t prev = (i > 0) ? s[i - 1] : 0;
		const wchar_t next = s[i + tn];
		if (!MmIsAlnumW(prev) && !MmIsAlnumW(next)) return 1;
		i += tn - 1;
	}
	return 0;
}

static int MmKindFromCompact(const wchar_t* k)
{
	if (!k || !k[0]) return 0;
	if (wcsstr(k, L"8850") || wcsstr(k, L"SC8850") ||
		wcsstr(k, L"8820") || wcsstr(k, L"SC8820"))
		return 4;
	if (wcsstr(k, L"88PRO") || wcsstr(k, L"SC88PRO") || wcsstr(k, L"88PMAP"))
		return 3;
	if (wcsstr(k, L"88P"))
		return 3;
	if (wcsstr(k, L"88VL") || wcsstr(k, L"SC88VL") || wcsstr(k, L"88VALUE"))
		return 2;
	if (wcsstr(k, L"SC88") || wcsstr(k, L"88MAP"))
		return 2;
	if (wcsstr(k, L"LAMAP") || wcsstr(k, L"MT32") || wcsstr(k, L"CM32L") ||
		wcsstr(k, L"CM64") || wcsstr(k, L"LAPC") || wcsstr(k, L"LASYNTH") ||
		wcsstr(k, L"ROLANDLA") || wcsstr(k, L"CM32"))
		return 8;
	if (wcsstr(k, L"GM2") || wcsstr(k, L"GENERALMIDI2") || wcsstr(k, L"GMLEVEL2"))
		return 9;
	if (wcsstr(k, L"NS5R") || wcsstr(k, L"NX5R") || wcsstr(k, L"X5DR") ||
		wcsstr(k, L"X5D") || wcsstr(k, L"05RW") || wcsstr(k, L"AG10"))
		return 10;
	if (wcsstr(k, L"GMEGA") || wcsstr(k, L"GMEGALX") || wcsstr(k, L"KAWAIK11"))
		return 11;
	if (wcsstr(k, L"SG01") || wcsstr(k, L"SG01V") || wcsstr(k, L"SG01K"))
		return 12;
	if (wcsstr(k, L"KROSS"))
		return 13;
	if (wcsstr(k, L"KORGPA") || wcsstr(k, L"PA80") || wcsstr(k, L"PA50") ||
		wcsstr(k, L"PA60") || wcsstr(k, L"PA1X"))
		return 14;
	if (wcsstr(k, L"CS2X") || wcsstr(k, L"CASIOCS"))
		return 15;
	if (wcsstr(k, L"GEMGMX") || wcsstr(k, L"GENERALMUSIC"))
		return 16;
	if (wcsstr(k, L"CASIOLK") || wcsstr(k, L"LK93") || wcsstr(k, L"LK50"))
		return 17;
	if (wcsstr(k, L"PEAVEYDPM") || wcsstr(k, L"DPMV3"))
		return 18;
	if (wcsstr(k, L"SC55") || wcsstr(k, L"55MAP") || wcsstr(k, L"SC55MK") ||
		wcsstr(k, L"GS55"))
		return 1;
	if (wcsstr(k, L"SD90") || wcsstr(k, L"SD80") || wcsstr(k, L"SD20") ||
		wcsstr(k, L"SDMAP") || wcsstr(k, L"STUDIOCANVAS"))
		return 6;
	if (wcsstr(k, L"GENERALMIDI") || wcsstr(k, L"GMMAP") || wcsstr(k, L"GM1"))
		return 5;
	if (wcsstr(k, L"XGMAP") || wcsstr(k, L"SOFTXG") || wcsstr(k, L"SYXG") ||
		wcsstr(k, L"MU50") || wcsstr(k, L"MU10") || wcsstr(k, L"MU15") ||
		wcsstr(k, L"MU80") || wcsstr(k, L"MU90") || wcsstr(k, L"MU100") ||
		wcsstr(k, L"MU128") || wcsstr(k, L"MU500") || wcsstr(k, L"MU1000") ||
		wcsstr(k, L"MU2000") || wcsstr(k, L"YAMAHAXG") || wcsstr(k, L"XG50"))
		return 7;
	return 0;
}

static int MmKindFromText(const wchar_t* s)
{
	if (!s || !s[0]) return 0;
	wchar_t k[280];
	MmCompactKey(s, k, 280);
	int kind = MmKindFromCompact(k);
	if (!kind && MmHasToken(s, L"VL") && !wcsstr(k, L"VL1") && !wcsstr(k, L"VL70"))
		kind = 2;
	if (!kind && MmIsolated55(s)) kind = 1;
	if (!kind && MmHasToken(s, L"GM2")) kind = 9;
	if (!kind && MmHasToken(s, L"GM")) kind = 5;
	if (!kind && MmHasToken(s, L"XG")) kind = 7;
	if (!kind && (MmHasToken(s, L"LA") || MmHasToken(s, L"MT32") || MmHasToken(s, L"MT-32")))
		kind = 8;
	return kind;
}

extern "C" int VstMidiFoldGsMapHint(int cur, int kind)
{
	if (kind == 4) return 4;
	if (kind == 3 && cur != 4) return 3;
	if (kind == 2 && cur != 4 && cur != 3) return 2;
	if (kind == 8 && cur != 4 && cur != 3 && cur != 2) return 8;
	if (kind >= 9 && kind <= 18 && cur == 0) return kind;
	if (kind == 1 && cur == 0) return 1;
	if ((kind == 5 || kind == 6 || kind == 7) && cur == 0) return kind;
	return cur;
}

extern "C" int VstMidiGuessGsMapKind(const wchar_t* title, const wchar_t* path)
{
	int kind = MmKindFromText(title);
	const wchar_t* base = path;
	if (base && base[0]) {
		const wchar_t* sl = wcsrchr(base, L'\\');
		if (sl) base = sl + 1;
		const wchar_t* sl2 = wcsrchr(base, L'/');
		if (sl2) base = sl2 + 1;
	}
	if (!kind)
		kind = MmKindFromText(base);
	return kind;
}

static int MmReadDocWide(const wchar_t* path, wchar_t* out, int outChars)
{
	if (!path || !out || outChars < 8) return 0;
	out[0] = 0;
	HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL,
		OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, NULL);
	if (f == INVALID_HANDLE_VALUE) return 0;
	DWORD sz = GetFileSize(f, NULL), got = 0;
	if (sz == INVALID_FILE_SIZE || sz < 8 || sz > 256 * 1024) {
		CloseHandle(f);
		return 0;
	}
	std::vector<char> raw((size_t)sz + 1);
	if (!ReadFile(f, raw.data(), sz, &got, NULL)) {
		CloseHandle(f);
		return 0;
	}
	CloseHandle(f);
	raw[got] = 0;
	if (MultiByteToWideChar(932, 0, raw.data(), -1, out, outChars) <= 0)
		MultiByteToWideChar(CP_ACP, 0, raw.data(), -1, out, outChars);
	out[outChars - 1] = 0;
	return out[0] ? 1 : 0;
}

static int MmKindFromDocText(const wchar_t* w, const wchar_t* leaf, const wchar_t* leafStem)
{
	if (!w || !w[0]) return 0;
	if (leaf && leaf[0] && wcschr(w, L'[')) {
		wchar_t tag[280];
		const wchar_t* sec = NULL;
		_snwprintf_s(tag, _TRUNCATE, L"[%s]", leaf);
		sec = wcsstr(w, tag);
		if (!sec && leafStem && leafStem[0]) {
			_snwprintf_s(tag, _TRUNCATE, L"[%s]", leafStem);
			sec = wcsstr(w, tag);
		}
		if (sec) {
			wchar_t chunk[1200];
			const wchar_t* end = wcschr(sec + 1, L'[');
			size_t n = end ? (size_t)(end - sec) : wcslen(sec);
			if (n > 1199) n = 1199;
			wcsncpy_s(chunk, sec, n);
			chunk[n] = 0;
			int sk = MmKindFromDocText(chunk, NULL, NULL);
			if (sk) return sk;
		}
	}
	/* 明示 MAP を先に（「SC-88の人は55MAPで」は 55 が本命） */
	if (wcsstr(w, L"55MAP") || wcsstr(w, L"55map") || wcsstr(w, L"55Map"))
		return 1;
	if (wcsstr(w, L"88PROMAP") || wcsstr(w, L"88Promap") || wcsstr(w, L"88ProMAP"))
		return 3;
	if (wcsstr(w, L"8820MAP") || wcsstr(w, L"8820map"))
		return 4;
	if (wcsstr(w, L"88MAP") || wcsstr(w, L"88map"))
		return 2;
	int lineKind = 0;
	const wchar_t* p = w;
	while (*p) {
		const wchar_t* nl = wcschr(p, L'\n');
		wchar_t line[512];
		size_t n = nl ? (size_t)(nl - p) : wcslen(p);
		if (n >= 511) n = 511;
		wcsncpy_s(line, p, n);
		line[n] = 0;
		if (wcsstr(line, L"音源") || wcsstr(line, L"対応") || wcsstr(line, L"使用ハード")
			|| wcsstr(line, L"対応ハード") || wcsstr(line, L"MAP") || wcsstr(line, L"map")
			|| wcsstr(line, L"ModuleName")) {
			int k = MmKindFromText(line);
			if (k) lineKind = VstMidiFoldGsMapHint(lineKind, k);
		}
		p = nl ? nl + 1 : p + n;
		if (!nl) break;
	}
	if (lineKind) return lineKind;
	return MmKindFromText(w);
}

extern "C" int VstMidiGuessGsMapFromSidecar(const wchar_t* midPath)
{
	if (!midPath || !midPath[0]) return 0;
	wchar_t stem[VST_PATH_CHARS];
	wcsncpy_s(stem, midPath, _TRUNCATE);
	wchar_t* colon = wcsstr(stem, L"::");
	if (colon) *colon = 0;
	wchar_t* gt = wcschr(stem, L'>');
	if (gt) *gt = 0;
	wchar_t* dot = wcsrchr(stem, L'.');
	wchar_t* sl = wcsrchr(stem, L'\\');
	if (dot && (!sl || dot > sl)) *dot = 0;
	const wchar_t* leaf = midPath;
	for (const wchar_t* s = midPath; *s; ++s) {
		if (*s == L'\\' || *s == L'/' || *s == L'>' || (s[0] == L':' && s > midPath && s[-1] == L':'))
			leaf = s + 1;
	}
	wchar_t leafStem[260];
	wcsncpy_s(leafStem, leaf, _TRUNCATE);
	wchar_t* ld = wcsrchr(leafStem, L'.');
	if (ld) *ld = 0;
	static const wchar_t* kExt[] = {
		L".doc", L".txt", L".hed", L".tdf",
		L".DOC", L".TXT", L".HED", L".TDF"
	};
	wchar_t text[8192];
	int kind = 0;
	for (int i = 0; i < 8; i++) {
		wchar_t p[VST_PATH_CHARS];
		_snwprintf_s(p, _TRUNCATE, L"%s%s", stem, kExt[i]);
		if (!MmReadDocWide(p, text, 8192)) continue;
		int k = MmKindFromDocText(text, leaf, leafStem);
		if (k) kind = VstMidiFoldGsMapHint(kind, k);
	}
	if (kind) return kind;
	/* 同フォルダの他 DOC にファイル名が載っている場合（ED01V1.DOC → ED0101.MID） */
	wchar_t dir[VST_PATH_CHARS];
	wcsncpy_s(dir, stem, _TRUNCATE);
	wchar_t* dslash = wcsrchr(dir, L'\\');
	if (!dslash) return 0;
	dslash[1] = 0;
	wchar_t pat[VST_PATH_CHARS];
	_snwprintf_s(pat, _TRUNCATE, L"%s*.*", dir);
	WIN32_FIND_DATAW fd;
	HANDLE h = FindFirstFileW(pat, &fd);
	if (h == INVALID_HANDLE_VALUE) return 0;
	do {
		if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
		const wchar_t* ext = wcsrchr(fd.cFileName, L'.');
		if (!ext) continue;
		if (_wcsicmp(ext, L".doc") != 0 && _wcsicmp(ext, L".txt") != 0
			&& _wcsicmp(ext, L".hed") != 0 && _wcsicmp(ext, L".tdf") != 0) continue;
		wchar_t p[VST_PATH_CHARS];
		_snwprintf_s(p, _TRUNCATE, L"%s%s", dir, fd.cFileName);
		if (!MmReadDocWide(p, text, 8192)) continue;
		if (leafStem[0] && !wcsstr(text, leafStem) && !wcsstr(text, leaf))
			continue;
		int k = MmKindFromDocText(text, leaf, leafStem);
		if (k) kind = VstMidiFoldGsMapHint(kind, k);
	} while (FindNextFileW(h, &fd));
	FindClose(h);
	return kind;
}

extern "C" int VstMidiSysexIsGmOn(const unsigned char* d, int n)
{
	if (!d || n < 6 || d[0] != 0xf0 || d[1] != 0x7e || d[3] != 0x09) return 0;
	return (d[4] == 0x01 || d[4] == 0x03) ? 1 : 0;
}

extern "C" int VstMidiSysexIsGsReset(const unsigned char* d, int n)
{
	if (!d || n < 11 || d[0] != 0xf0 || d[1] != 0x41) return 0;
	if (d[3] != 0x42 || d[4] != 0x12) return 0;
	/* 40 00 7F だけが GS Reset。00 00 7F は SC-88 System Mode Set。 */
	if (d[5] == 0x40 && d[6] == 0x00 && d[7] == 0x7f) return 1;
	return 0;
}

extern "C" int VstMidiSysexIsGsSysMode(const unsigned char* d, int n)
{
	if (!d || n < 11 || d[0] != 0xf0 || d[1] != 0x41) return 0;
	if (d[3] != 0x42 || d[4] != 0x12) return 0;
	return (d[5] == 0x00 && d[6] == 0x00 && d[7] == 0x7f) ? 1 : 0;
}

extern "C" int VstMidiSysexIsXgOn(const unsigned char* d, int n)
{
	if (!d || n < 9 || d[0] != 0xf0 || d[1] != 0x43) return 0;
	return (d[3] == 0x4c && d[4] == 0x00 && d[5] == 0x00 && d[6] == 0x7e) ? 1 : 0;
}

extern "C" int VstMidiSysexIsMt32(const unsigned char* d, int n)
{
	/* Roland MT-32 family: F0 41 <dev> 16 … (model ID 0x16). */
	if (!d || n < 5 || d[0] != 0xf0 || d[1] != 0x41) return 0;
	return (d[3] == 0x16) ? 1 : 0;
}

extern "C" int VstMidiSysexMarksGs32(const unsigned char* d, int n)
{
	if (!d || n < 8 || d[0] != 0xf0) return 0;
	if (d[1] == 0x41 && n >= 11 && d[3] == 0x42 && d[4] == 0x12) {
		const BYTE a0 = d[5], a1 = d[6], a2 = d[7];
		// Port B / Port C part & system DT1 (40=A, 50=B, 60=C).
		if (a0 == 0x50 || a0 == 0x60) return 1;
		// Voice Reserve starts at 00 01 10. 16 bytes = 16 parts (very common
		// in ordinary GS). 32 bytes = parts 1–32. Treating any 00 01 10–1F
		// as 32ch used to mirror every 16ch song onto B01–B16.
		if (a0 == 0x00 && a1 == 0x01 && a2 == 0x10 && (n - 10) >= 32) return 1;
		return 0;
	}
	// XG Multi Part 17–32 (high address 09). 08 is parts 1–16.
	if (d[1] == 0x43 && n >= 8 && d[3] == 0x4c && d[4] == 0x09) return 1;
	return 0;
}

extern "C" int VstMidiBankMsbIsSdNative(int msb)
{
	return (msb == 80 || msb == 81 ||
		msb == 96 || msb == 97 || msb == 98 || msb == 99 ||
		msb == 104 || msb == 105 || msb == 106 || msb == 107) ? 1 : 0;
}

static BYTE g_gsBits[5][2048];
static int g_gsBitsReady;

static int GsBitsHas(int map, int bank, int pc)
{
	if (map < 1 || map > 4 || bank < 0 || bank > 127 || pc < 0 || pc > 127) return 0;
	const int bit = bank * 128 + pc;
	return (g_gsBits[map][bit >> 3] >> (bit & 7)) & 1;
}

static void GsBitsAddBuf(const BYTE* d, int n)
{
	if (!d || n < 20) return;
	const int rec = n / 20;
	for (int i = 0; i < rec; ++i) {
		const BYTE* r = d + i * 20;
		const int map = r[0], bank = r[1], pc = r[2];
		if (map < 1 || map > 4 || bank > 127 || pc > 127) continue;
		const int bit = bank * 128 + pc;
		g_gsBits[map][bit >> 3] = (BYTE)(g_gsBits[map][bit >> 3] | (BYTE)(1 << (bit & 7)));
	}
}

static int GsBitsLoadFile(const wchar_t* path)
{
	HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL,
		OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if (f == INVALID_HANDLE_VALUE) return 0;
	DWORD sz = GetFileSize(f, NULL), got = 0;
	if (sz < 20 || sz > 8 * 1024 * 1024) { CloseHandle(f); return 0; }
	BYTE* buf = new BYTE[sz];
	if (!ReadFile(f, buf, sz, &got, NULL) || got != sz) {
		CloseHandle(f); delete[] buf; return 0;
	}
	CloseHandle(f);
	GsBitsAddBuf(buf, (int)sz);
	delete[] buf;
	return 1;
}

static int GsBitsEnsure()
{
	if (g_gsBitsReady) return g_gsBitsReady > 0;
	g_gsBitsReady = -1;
#ifndef KPIHOST32_BUILD
	{
		HINSTANCE hi = GetModuleHandleW(NULL);
		HRSRC hr = FindResourceW(hi, MAKEINTRESOURCEW(IDR_SASAMI_GS), RT_RCDATA);
		if (hr) {
			HGLOBAL hg = LoadResource(hi, hr);
			DWORD sz = SizeofResource(hi, hr);
			const BYTE* p = (const BYTE*)LockResource(hg);
			if (p && sz >= 20) {
				GsBitsAddBuf(p, (int)sz);
				g_gsBitsReady = 1;
				return 1;
			}
		}
	}
#endif
	if (GsBitsLoadFile(L"C:\\Windows\\SASAMI_GS.DAT")) {
		g_gsBitsReady = 1;
		return 1;
	}
	wchar_t exe[MAX_PATH];
	exe[0] = 0;
	GetModuleFileNameW(NULL, exe, MAX_PATH);
	for (int up = 0; up < 8; ++up) {
		wchar_t dir[MAX_PATH];
		wcsncpy_s(dir, exe, _TRUNCATE);
		wchar_t* sl = wcsrchr(dir, L'\\');
		if (sl) *sl = 0;
		else break;
		wchar_t cand[MAX_PATH];
		_snwprintf_s(cand, _TRUNCATE, L"%s\\SASAMI_GS.DAT", dir);
		if (GsBitsLoadFile(cand)) { g_gsBitsReady = 1; return 1; }
		_snwprintf_s(cand, _TRUNCATE, L"%s\\res\\SASAMI_GS.DAT", dir);
		if (GsBitsLoadFile(cand)) { g_gsBitsReady = 1; return 1; }
		wcsncpy_s(exe, dir, _TRUNCATE);
	}
	return 0;
}

extern "C" int VstMidiGsMapDropFromUsed(const unsigned short* pairs, int nPairs, int cc32Max)
{
	/* CC32=4 は 8850/8820、3=88Pro、2=88、1=55。無いときは 55 から始め、
	   そのマップに無い CC0+PC があれば上のマップへ上げる。 */
	int kind = 1;
	if (cc32Max >= 1 && cc32Max <= 4)
		kind = cc32Max;
	if (!pairs || nPairs <= 0 || !GsBitsEnsure())
		return kind;
	for (int i = 0; i < nPairs; ++i) {
		const int bank = (pairs[i] >> 8) & 0x7f;
		const int pc = pairs[i] & 0x7f;
		int tm = 1;
		if (!GsBitsHas(1, bank, pc)) tm = 2;
		if (!GsBitsHas(2, bank, pc)) tm = 3;
		if (!GsBitsHas(3, bank, pc)) tm = 4;
		if (tm > kind) kind = tm;
	}
	return kind;
}

#ifndef KPIHOST32_BUILD
extern volatile LONG g_appExiting;
extern void COgg_DropPlaybackUiPostedMsg(UINT message);
extern int playy;
extern int endflg;
extern int playf;
#endif
static volatile LONG g_liveSkipProcess = 0;
static DWORD g_liveUiTid = 0;
static volatile LONG g_liveVst3Woken = 0;

static int LiveAudioAbort(void)
{
	if (InterlockedCompareExchange(&g_liveSkipProcess, 0, 0))
		return 1;
	if (InterlockedCompareExchange(&g_liveShuttingDown, 0, 0))
		return 1;
#ifndef KPIHOST32_BUILD
	if (InterlockedCompareExchange(&g_appExiting, 0, 0))
		return 1;
#endif
	return 0;
}

extern "C" void VstLiveProcessPause(int pause)
{
	InterlockedExchange(&g_liveSkipProcess, pause ? 1 : 0);
}

extern "C" int VstLiveShouldAbortProcess(void)
{
	return LiveAudioAbort();
}
static volatile LONG g_vstWaitPump = 0;
extern "C" int VstScanPumpIsBusy(void)
{
	return InterlockedCompareExchange(&g_vstWaitPump, 0, 0) != 0;
}

static int ResolveRolandScVaPath(const wchar_t* in, wchar_t* out, int outChars, int wantArch);
static void ScVaPrepareLoadDir(const wchar_t* stubPath, wchar_t* plugDir, int plugDirChars);

namespace {

static void GsFixChecksum(BYTE* d, int n)
{
	if (!d || n < 10 || d[0] != 0xf0 || d[n - 1] != 0xf7) return;
	unsigned sum = 0;
	for (int i = 5; i < n - 2; ++i)
		sum += d[i];
	d[n - 2] = (BYTE)((0x80 - (sum & 0x7f)) & 0x7f);
}

static void GsFillRhythmDt1(BYTE* d, BYTE aa)
{
	if (!d) return;
	d[0] = 0xf0; d[1] = 0x41; d[2] = 0x10; d[3] = 0x42; d[4] = 0x12;
	d[5] = aa; d[6] = 0x10; d[7] = 0x15; d[8] = 0x01; d[9] = 0; d[10] = 0xf7;
	GsFixChecksum(d, 11);
}

/* A11 MAP2。SC-88 二系統ドラム（POWER + ORCHESTRA）。40 1A 15 02。 */
static void GsFillRhythmDt1Map2(BYTE* d, BYTE aa)
{
	if (!d) return;
	d[0] = 0xf0; d[1] = 0x41; d[2] = 0x10; d[3] = 0x42; d[4] = 0x12;
	d[5] = aa; d[6] = 0x1A; d[7] = 0x15; d[8] = 0x02; d[9] = 0; d[10] = 0xf7;
	GsFixChecksum(d, 11);
}

static int GsDt1IsPortReset(const BYTE* d, int n)
{
	if (!d || n < 11 || d[0] != 0xf0 || d[1] != 0x41) return 0;
	if (d[3] != 0x42 || d[4] != 0x12) return 0;
	if (d[6] != 0x00 || d[7] != 0x7f) return 0;
	if (d[5] == 0x50 || d[5] == 0x60) return 1;
	return 0;
}

enum { SAMPLE_RATE = 44100, BLOCK_FRAMES = 512, MAX_MIDI_EVENTS = 500000 };
// Load 成功だけでは足りない。未認証・インストール途中の音源は MIDI を受けても無音。
// プローブ音を鳴らしてピークを見る。0.001 は無音フロア（~0.00002）より上、実音（~0.06）より下。
enum { PROBE_AUDIBLE_MILLI = 1 }; // ピーク ×1000
enum { CACHE_MAGIC = 0x43545356, CACHE_VERSION = 13 }; // + 本体アーキ。x86 キャッシュを x64 本体が食わない

// SMF をサンプル位置へ展開した 1 イベント。モニタの MmEv と同型に近い。
struct MidiItem {
	unsigned __int64 tick;
	__int64 sample;
	DWORD msg; // 0xff=テンポ、0xf0=SysEx、それ以外はチャンネルショート
	DWORD aux; // テンポ usec/qn、または SysEx バイト長
	int port; // SMF MIDI Port メタ（FF 21）: 0=ch1-16, 1=17-32, 2=33-48
	int sysexOff; // EngineState::sysexData へのオフセット。SysEx でなければ -1
	int seq; // パース順。同時 tick の qsort を安定させる
};

enum { LIVE_PEND_EVENTS = 512, LIVE_PEND_SYSEX_BYTES = 4096 };

struct LivePendEv {
	DWORD msg;
	int sysexOff; // 普通のショートなら <0
	int sysexLen;
};

// VST2 はブロックあたり effProcessEvents を 1 回、そのブロックの全イベントを載せる。
// 1 イベントずつ呼ぶと最後の 1 個しか残らず、note-off が落ちて鳴りっぱなしになる。
// ライブ入力はここに溜めて、パート描画直前にまとめて渡す。
struct LivePending {
	int count;
	int sysexUsed;
	int lostEvents;
	int lostSysex;
	LivePendEv ev[LIVE_PEND_EVENTS];
	BYTE sysex[LIVE_PEND_SYSEX_BYTES];
};

struct LivePart {
	HMODULE module;
	AEffect* effect;
	Vst3Inst* vst3;
	int isMulti;
	int remote; // 1=KpiHost32 がホスト（アーキが合わないプラグイン）
	int sendCh; // -1=届いたチャンネルのまま、0..15=強制
	int prog;   // スロットメニューで最後に選んだプログラム
	HWND edWnd;
	wchar_t path[VST_PATH_CHARS];
	LivePending pend;
};

struct LiveFxSlot {
	HMODULE module;
	AEffect* effect;
	Vst3Inst* vst3;
	int remote;
	int bypass;
	HWND edWnd;
	wchar_t path[VST_PATH_CHARS];
};

enum { MIX_SLOTS = 16 };
enum {
	FAM_DRUM = 0, FAM_PIANO, FAM_CHROME, FAM_ORGAN, FAM_GUITAR, FAM_BASS,
	FAM_STRINGS, FAM_ENSEMBLE, FAM_BRASS, FAM_REED, FAM_PIPE, FAM_LEAD,
	FAM_PAD, FAM_FX, FAM_ETHNIC, FAM_PERC, FAM_SFX, FAM_GENERIC, FAM_COUNT
};

struct MixSlot {
	HMODULE module;
	AEffect* effect;
	Vst3Inst* vst3;
	int family;
	int vstProg;
	int keepMidiCh;
	wchar_t path[VST_PATH_CHARS];
};

struct EngineState {
	CRITICAL_SECTION cs;
	int csReady;
	BYTE* fileData;
	DWORD fileBytes;
	MidiItem* events;
	int eventCount;
	int smfDiv;            // SMF PPQN（VstMidiTickAtSample と同系）
	int eventPos;          // 次に送るイベント。シークで巻き戻す
	__int64 playSample;
	__int64 lengthSamples;
	HMODULE module;
	AEffect* effect;
	Vst3Inst* vst3;
	// SMF ポート用の追加マルチ（SC-88 風 32/48ch）。
	// Port0 = effect/vst3、port1 = effectB（VST2）、port2+ = vst3C または effectC。
	HMODULE moduleB;
	AEffect* effectB;
	HMODULE moduleC;
	AEffect* effectC;
	Vst3Inst* vst3C;
	BYTE* sysexData;
	int sysexBytes;
	int maxMidiPort; // 見た FF 21 の最大（0=16ch のみ）
	int mirrorToB;   // GS/XG 32 パートで FF 21 無し: ch MIDI を unit B へコピー
	int useEnsemble;
	int useMapper;
	HMIDIOUT midiOut;
	MixSlot mix[MIX_SLOTS];
	int mixCount;
	int chSlot[16]; // -1=無音、それ以外は mix インデックス
	BYTE noteState[16][128];
	short ring[16384];
	int ringRead;
	int ringCount;
	__declspec(align(32)) float outL[BLOCK_FRAMES];
	__declspec(align(32)) float outR[BLOCK_FRAMES];
	__declspec(align(32)) float zero[BLOCK_FRAMES];
	__declspec(align(32)) float mixL[BLOCK_FRAMES];
	__declspec(align(32)) float mixR[BLOCK_FRAMES];
	LivePart live[32];
	LiveFxSlot liveFx[32][2];
	int gmResetMode; // 0=GM+GS, 1=GS, 2=XG（シーク巻き戻し時に再送）
	int gsMapLsb;    // 0=なし 1=SC-55 2=SC-88 3=88Pro 4=8820/50（CC#32）
	int songGm;      // 1=GM  2=GM2（GM On のみ。GM2 は ch10 に MSB120）
	int songLa;      // 1=MT-32/LA — Bank MSB 127（SC-VA Capital Tone）
	__int64 loopStartSample;
	__int64 loopEndSample;
	int autoWrapLoop; /* 1=ogg_kbsasami 変換 SMF（MPY J）。0=RCP/MID は本体のループ再生 */

	EngineState() : csReady(0), fileData(NULL), fileBytes(0), events(NULL),
		eventCount(0), eventPos(0), playSample(0), lengthSamples(0),
		module(NULL), effect(NULL), vst3(NULL),
		moduleB(NULL), effectB(NULL), moduleC(NULL), effectC(NULL), vst3C(NULL),
		sysexData(NULL), sysexBytes(0), maxMidiPort(0), mirrorToB(0),
		useEnsemble(0), useMapper(0), midiOut(NULL), mixCount(0),
		ringRead(0), ringCount(0), gmResetMode(0), gsMapLsb(0), songGm(0), songLa(0),
		loopStartSample(0), loopEndSample(0), autoWrapLoop(0)
	{
		InitializeCriticalSection(&cs);
		csReady = 1;
		ZeroMemory(noteState, sizeof(noteState));
		ZeroMemory(live, sizeof(live));
		ZeroMemory(zero, sizeof(zero));
		ZeroMemory(mix, sizeof(mix));
		for (int i = 0; i < 16; ++i) chSlot[i] = -1;
	}
	~EngineState() {
		if (csReady) DeleteCriticalSection(&cs);
	}
};

static EngineState g_engs[2];
static __declspec(thread) int t_vstIoSlot = 0;

static int VstIoSlot()
{
	int s = t_vstIoSlot;
	if (s < 0 || s >= 2) s = 0;
	return s;
}

static volatile LONG g_midiKeepAlive[2];

static void MidiKeepAliveIfCcSx(DWORD msg)
{
	const int st = (int)(msg & 0xf0);
	if (st == 0xb0 || (msg & 0xff) == 0xf0)
		InterlockedExchange(&g_midiKeepAlive[VstIoSlot()], 1);
}

extern "C" int VstMidiEventsPending(void)
{
	const int s = VstIoSlot();
	EnterCriticalSection(&g_engs[s].cs);
	const int p = (g_engs[s].events && g_engs[s].eventPos < g_engs[s].eventCount) ? 1 : 0;
	LeaveCriticalSection(&g_engs[s].cs);
	return p;
}

extern "C" int VstMidiTakeKeepAlive(void)
{
	return (int)InterlockedExchange(&g_midiKeepAlive[VstIoSlot()], 0);
}

extern "C" void VstMidiSetIoSlot(int slot)
{
	if (slot < 0 || slot >= 2) slot = 0;
	t_vstIoSlot = slot; // スレッドローカル。クロスフェード中に A 再生しながら B を開ける
}

extern "C" int VstMidiGetIoSlot(void)
{
	return VstIoSlot();
}

#define g_eng (g_engs[VstIoSlot()])
/* Host UI and mid/mp* share one live grid. SMF playhead stays per xf slot. */
static EngineState& LiveEng() { return g_engs[0]; }

static VstPluginInfo g_plugins[VST_MAX_PLUGINS];
static int g_pluginCount = 0;
static int g_scanReady = 0;
static int g_scanInvalid = 0;
static int g_ensLogBlocks = 0;

static void EnsLog(const wchar_t* fmt, ...)
{
	(void)fmt;
}

static int g_juicySong[2] = { 0, 0 };
static AEffect* g_sfPart[2][3][16];
static int g_sfPartN[2][3];
static BYTE g_sfDrum[2][3][16];
static BYTE g_sfDrumMsb[2][3][16];
/* ノートが切れたあとのリリース。無音のクローンは process しない。 */
static int g_sfRun[2][3][16];


static void SafeCopy(wchar_t* dst, int chars, const wchar_t* src)
{
	if (!dst || chars <= 0) return;
	if (!src) src = L"";
	wcsncpy_s(dst, chars, src, _TRUNCATE);
}

static const wchar_t* ExtOf(const wchar_t* path)
{
	const wchar_t* dot = path ? wcsrchr(path, L'.') : NULL;
	const wchar_t* slash = path ? wcsrchr(path, L'\\') : NULL;
	return (dot && (!slash || dot > slash)) ? dot : L"";
}

static int EqExt(const wchar_t* path, const wchar_t* ext)
{
	return _wcsicmp(ExtOf(path), ext) == 0;
}

static int PathIsSoundFont(const wchar_t* path)
{
	return Sf2PathIsSoundFont(path);
}

static int PathLooksLikeSfPlayer(const wchar_t* path);
static int FindCompanionSoundFont(const wchar_t* pluginPath, wchar_t* out, int outN);
static int ResolveSoundFontForPlugin(const wchar_t* pluginPath, wchar_t* out, int outN);
static void TryBindSoundFont(const wchar_t* pluginPath, AEffect* effect);
static void JuicySpawnParts(int unit, AEffect* primary, HMODULE mod, const wchar_t* path);
static void JuicyCloseParts(void);
static void JuicyResetRack(int unit, int preferGs);
static void JuicyAllOff(int unit);
static void JuicyRackSlice(int unit, __int64 t0, int done, int nfr, float* l, float* r);

static void ExeDir(wchar_t out[VST_PATH_CHARS])
{
	GetModuleFileNameW(NULL, out, VST_PATH_CHARS);
	wchar_t* p = wcsrchr(out, L'\\');
	if (p) *p = 0;
}

static void JoinPath(wchar_t out[VST_PATH_CHARS], const wchar_t* a, const wchar_t* b)
{
	SafeCopy(out, VST_PATH_CHARS, a);
	size_t n = wcslen(out);
	if (n && out[n - 1] != L'\\') wcscat_s(out, VST_PATH_CHARS, L"\\");
	wcscat_s(out, VST_PATH_CHARS, b);
}

static void BaseNameNoExt(const wchar_t* path, wchar_t out[VST_NAME_CHARS])
{
	const wchar_t* p = wcsrchr(path, L'\\');
	p = p ? p + 1 : path;
	SafeCopy(out, VST_NAME_CHARS, p);
	wchar_t* dot = wcsrchr(out, L'.');
	if (dot) *dot = 0;
}

// "LoopMash FX" / "Foo Effect" are processors, not part instruments.
static int IdentityLooksLikeFx(const wchar_t* name, const wchar_t* path)
{
	wchar_t t[VST_NAME_CHARS];
	t[0] = 0;
	if (name && name[0] && !wcschr(name, L'\\') && !wcschr(name, L'/'))
		wcsncpy_s(t, name, _TRUNCATE);
	else {
		const wchar_t* file = (path && path[0]) ? path : name;
		if (file && file[0]) BaseNameNoExt(file, t);
	}
	if (!t[0]) return 0;
	const wchar_t* last = t;
	for (const wchar_t* p = t; *p; ++p) {
		if (*p == L' ' || *p == L'\t' || *p == L'-' || *p == L'_')
			last = p + 1;
	}
	if (!last[0]) return 0;
	if (!_wcsicmp(last, L"FX") || !_wcsicmp(last, L"Effect") ||
		!_wcsicmp(last, L"Effects"))
		return 1;
	const size_t n = wcslen(last);
	if (n >= 3 && (last[n - 2] == L'F' || last[n - 2] == L'f') &&
		(last[n - 1] == L'X' || last[n - 1] == L'x'))
		return 1;
	return 0;
}

#ifndef WM_TIMERP_VSYNC_TICK
#define WM_TIMERP_VSYNC_TICK (WM_APP + 70)
#endif
#ifndef WM_SPEANA_TICK
#define WM_SPEANA_TICK (WM_APP + 73)
#endif

static HWND g_waitWnd = NULL;
static HFONT g_waitFont = NULL;
static int g_scanIndex = 0;
static int g_scanTotal = 0;

static int VstScanAborted(void)
{
#ifndef KPIHOST32_BUILD
	return InterlockedCompareExchange(&g_appExiting, 0, 0) != 0;
#else
	return 0;
#endif
}

static void VstPumpWaitMessages(HWND wnd)
{
	MSG m;
#ifndef KPIHOST32_BUILD
	/* 検索中に本体の PAINT/timerp を Dispatch するとアナライザの LineTo から
	   戻らず 0/N のまま固まる（x64 は Program Files 直下の DLL が多くて顕著）。 */
	while (PeekMessage(&m, NULL, WM_TIMERP_VSYNC_TICK, WM_TIMERP_VSYNC_TICK, PM_REMOVE))
		COgg_DropPlaybackUiPostedMsg(m.message);
	while (PeekMessage(&m, NULL, WM_SPEANA_TICK, WM_SPEANA_TICK, PM_REMOVE))
		COgg_DropPlaybackUiPostedMsg(m.message);
	if (PeekMessage(&m, NULL, WM_COMMAND, WM_COMMAND, PM_NOREMOVE)) {
		const WORD id = LOWORD(m.wParam);
		if (id == IDOK || id == IDC_MP_EXIT) {
			PeekMessage(&m, NULL, WM_COMMAND, WM_COMMAND, PM_REMOVE);
			InterlockedExchange(&g_appExiting, 1);
			if (m.hwnd)
				::PostMessage(m.hwnd, m.message, m.wParam, m.lParam);
		}
	}
#endif
	if (!wnd)
		return;
	while (PeekMessage(&m, wnd, 0, 0, PM_REMOVE)) {
		if (m.message == WM_QUIT) {
			::PostQuitMessage((int)m.wParam);
#ifndef KPIHOST32_BUILD
			InterlockedExchange(&g_appExiting, 1);
#endif
			break;
		}
		TranslateMessage(&m);
		DispatchMessage(&m);
		if (VstScanAborted())
			break;
	}
	UpdateWindow(wnd);
}

static UINT WaitDpi(HWND h)
{
	typedef UINT (WINAPI* PFN)(HWND);
	static PFN fn = NULL;
	static int got = 0;
	if (!got) {
		HMODULE u = GetModuleHandleW(L"user32.dll");
		if (u) fn = (PFN)GetProcAddress(u, "GetDpiForWindow");
		got = 1;
	}
	if (h && fn) {
		const UINT d = fn(h);
		if (d) return d;
	}
	HDC dc = GetDC(h);
	UINT d = dc ? (UINT)GetDeviceCaps(dc, LOGPIXELSX) : 96;
	if (dc) ReleaseDC(h, dc);
	return d ? d : 96;
}

static void DestroyWait(HWND wnd)
{
	InterlockedExchange(&g_vstWaitPump, 0);
	if (wnd) DestroyWindow(wnd);
	if (g_waitWnd == wnd) g_waitWnd = NULL;
	if (g_waitFont) {
		DeleteObject(g_waitFont);
		g_waitFont = NULL;
	}
}

static void SetWaitStatus(HWND wnd, const wchar_t* msg)
{
	if (!wnd || !msg) return;
	SetWindowTextW(wnd, msg);
	VstPumpWaitMessages(wnd);
}

static void SetScanWait(HWND wnd, int cur, int total, int found, const wchar_t* name)
{
	wchar_t msg[384];
	_snwprintf_s(msg, _TRUNCATE, LL14(
		L"VSTスキャン %d / %d（発見 %d）\n%s",
		L"Scanning VST %d / %d (%d found)\n%s",
		L"Analyse VST %d / %d (%d trouvés)\n%s",
		L"Scansione VST %d / %d (%d trovati)\n%s",
		L"Explorando VST %d / %d (%d hallados)\n%s",
		L"VST 검색 %d / %d (발견 %d)\n%s",
		L"正在扫描 VST %d / %d（发现 %d）\n%s",
		L"مسح VST %d / %d (%d عُثر عليها)\n%s",
		L"Сканирование VST %d / %d (найдено %d)\n%s",
		L"VST-Scan %d / %d (%d gefunden)\n%s",
		L"A varrer VST %d / %d (%d achados)\n%s",
		L"VST scannen %d / %d (%d gevonden)\n%s",
		L"Skan VST %d / %d (znaleziono %d)\n%s",
		L"VST tarama %d / %d (%d bulundu)\n%s"),
		cur, total, found, name ? name : L"");
	SetWaitStatus(wnd, msg);
}

static void SetVerifyWait(HWND wnd, int done, int todo, const wchar_t* name, const wchar_t* step)
{
	wchar_t msg[512];
	_snwprintf_s(msg, _TRUNCATE, LL14(
		L"D&D・発音確認 %d / %d\n%s\n%s",
		L"Drop & sound check %d / %d\n%s\n%s",
		L"Glisser-déposer / son %d / %d\n%s\n%s",
		L"Trascina e suono %d / %d\n%s\n%s",
		L"Arrastre y sonido %d / %d\n%s\n%s",
		L"D&D·발음 확인 %d / %d\n%s\n%s",
		L"拖放·发音确认 %d / %d\n%s\n%s",
		L"التحقق من الإفلات والصوت %d / %d\n%s\n%s",
		L"Проверка D&D / звука %d / %d\n%s\n%s",
		L"D&D- und Klangprüfung %d / %d\n%s\n%s",
		L"D&D e som %d / %d\n%s\n%s",
		L"D&D- en geluidscheck %d / %d\n%s\n%s",
		L"D&D i dźwięk %d / %d\n%s\n%s",
		L"D&D / ses kontrolü %d / %d\n%s\n%s"),
		done, todo, name ? name : L"", step ? step : L"");
	SetWaitStatus(wnd, msg);
}

static HWND MakeWait(HWND owner)
{
	if (owner && !IsWindow(owner)) owner = NULL;
	RECT r = {};
	if (owner) GetWindowRect(owner, &r);
	else {
		r.left = 0; r.top = 0;
		r.right = GetSystemMetrics(SM_CXSCREEN);
		r.bottom = GetSystemMetrics(SM_CYSCREEN);
	}
	const UINT dpi = WaitDpi(owner ? owner : NULL);
	LOGFONTW lf = {};
	HFONT stock = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
	if (stock) GetObjectW(stock, sizeof(lf), &lf);
	lf.lfHeight = -MulDiv(9, (int)dpi, 96);
	if (lf.lfHeight == 0) lf.lfHeight = -12;
	if (g_waitFont) { DeleteObject(g_waitFont); g_waitFont = NULL; }
	g_waitFont = CreateFontIndirectW(&lf);
	int lineH = MulDiv(16, (int)dpi, 96);
	int textW = MulDiv(360, (int)dpi, 96);
	HDC dc = GetDC(owner);
	if (dc) {
		HGDIOBJ old = SelectObject(dc, g_waitFont ? g_waitFont : stock);
		TEXTMETRICW tm = {};
		if (GetTextMetricsW(dc, &tm) && tm.tmHeight > 0)
			lineH = tm.tmHeight + tm.tmExternalLeading;
		SelectObject(dc, old);
		ReleaseDC(owner, dc);
	}
	const int padX = MulDiv(12, (int)dpi, 96);
	const int padY = MulDiv(8, (int)dpi, 96);
	const int w = textW + padX * 2;
	const int h = padY * 2 + lineH * 4;
	int x = r.left + ((r.right - r.left) - w) / 2;
	int y = r.top + ((r.bottom - r.top) - h) / 2;
	if (owner) {
		RECT cr = {};
		GetClientRect(owner, &cr);
		POINT tl = { cr.left, cr.top };
		POINT br = { cr.right, cr.bottom };
		ClientToScreen(owner, &tl);
		ClientToScreen(owner, &br);
		// Custom caption + toolbar live in the client; sit in the parts pane
		// (right of the palette) so the scan text is not glued to the title.
		const int skipTop = MulDiv(132, (int)dpi, 96);
		const int skipBot = MulDiv(36, (int)dpi, 96);
		const int paneL = tl.x + ((br.x - tl.x) * 38) / 100;
		const int paneH = (br.y - tl.y) - skipTop - skipBot;
		x = paneL + ((br.x - paneL) - w) / 2;
		y = tl.y + skipTop + (paneH - h) / 2;
		if (x + w > br.x - 4) x = br.x - w - 4;
		if (x < paneL) x = paneL;
		if (y + h > br.y - skipBot) y = br.y - skipBot - h;
		if (y < tl.y + skipTop) y = tl.y + skipTop;
	}
	HWND wnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, L"STATIC",
		LL14(L"VSTプラグインを検索しています…", L"Searching VST plug-ins…",
			L"Recherche des plug-ins VST…", L"Ricerca dei plug-in VST…",
			L"Buscando plug-ins VST…", L"VST 플러그인을 찾는 중…", L"正在搜索 VST 插件…",
			L"جارٍ البحث عن إضافات VST…", L"Поиск VST-плагинов…", L"VST-Plug-ins werden gesucht…",
			L"A procurar plug-ins VST…", L"VST-plug-ins zoeken…", L"Szukanie wtyczek VST…",
			L"VST eklentileri aranıyor…"),
		WS_POPUP | WS_BORDER | SS_CENTER | SS_NOPREFIX,
		x, y, w, h,
		owner, NULL, GetModuleHandleW(NULL), NULL);
	if (wnd) {
		SendMessage(wnd, WM_SETFONT, (WPARAM)(g_waitFont ? g_waitFont : stock), TRUE);
		ShowWindow(wnd, SW_SHOWNOACTIVATE);
		UpdateWindow(wnd);
	}
	g_waitWnd = wnd;
	InterlockedExchange(&g_vstWaitPump, 1);
	return wnd;
}

extern "C" void VstWaitShowLoad(HWND owner, const wchar_t* pluginName)
{
	wchar_t msg[512];
	_snwprintf_s(msg, _TRUNCATE, LL14(
		L"VST初期化中です。お待ちください\n%s",
		L"Initializing VST. Please wait…\n%s",
		L"Initialisation VST. Veuillez patienter…\n%s",
		L"Inizializzazione VST. Attendere…\n%s",
		L"Inicializando VST. Espere…\n%s",
		L"VST 초기화 중입니다. 잠시 기다려 주세요\n%s",
		L"正在初始化 VST，请稍候\n%s",
		L"جارٍ تهيئة VST. يرجى الانتظار…\n%s",
		L"Инициализация VST. Подождите…\n%s",
		L"VST wird initialisiert. Bitte warten…\n%s",
		L"A inicializar VST. Aguarde…\n%s",
		L"VST wordt gestart. Even geduld…\n%s",
		L"Inicjalizacja VST. Proszę czekać…\n%s",
		L"VST başlatılıyor. Lütfen bekleyin…\n%s"),
		pluginName && pluginName[0] ? pluginName : L"");
	HWND w = g_waitWnd;
	if (!w || !IsWindow(w))
		w = MakeWait(owner);
	SetWaitStatus(w, msg);
}

extern "C" void VstWaitHide(void)
{
	if (g_waitWnd) DestroyWait(g_waitWnd);
}

static void PumpWait(HWND wnd)
{
	VstPumpWaitMessages(wnd);
}

static int PeArch(const wchar_t* path)
{
	HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
		NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if (f == INVALID_HANDLE_VALUE) return 0;
	IMAGE_DOS_HEADER dos = {};
	DWORD got = 0;
	if (!ReadFile(f, &dos, sizeof(dos), &got, NULL) || got != sizeof(dos) ||
		dos.e_magic != IMAGE_DOS_SIGNATURE) {
		CloseHandle(f); return 0;
	}
	SetFilePointer(f, dos.e_lfanew, NULL, FILE_BEGIN);
	DWORD sig = 0;
	IMAGE_FILE_HEADER fh = {};
	if (!ReadFile(f, &sig, sizeof(sig), &got, NULL) || sig != IMAGE_NT_SIGNATURE ||
		!ReadFile(f, &fh, sizeof(fh), &got, NULL)) {
		CloseHandle(f); return 0;
	}
	CloseHandle(f);
	if (fh.Machine == IMAGE_FILE_MACHINE_I386) return 32;
	if (fh.Machine == IMAGE_FILE_MACHINE_AMD64) return 64;
	return 0;
}

static DWORD PeRvaToOffset(HANDLE f, DWORD rva, const IMAGE_SECTION_HEADER* sec, int nSec)
{
	for (int i = 0; i < nSec; i++) {
		const DWORD va = sec[i].VirtualAddress;
		const DWORD vs = (sec[i].Misc.VirtualSize > sec[i].SizeOfRawData)
			? sec[i].Misc.VirtualSize : sec[i].SizeOfRawData;
		if (rva >= va && rva < va + vs)
			return sec[i].PointerToRawData + (rva - va);
	}
	return 0;
}

static int PeHasExportName(const wchar_t* path, const char* exportName)
{
	if (!path || !exportName || !exportName[0]) return 0;
	HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
		NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if (f == INVALID_HANDLE_VALUE) return 0;
	IMAGE_DOS_HEADER dos = {};
	DWORD got = 0;
	if (!ReadFile(f, &dos, sizeof(dos), &got, NULL) || dos.e_magic != IMAGE_DOS_SIGNATURE) {
		CloseHandle(f); return 0;
	}
	SetFilePointer(f, dos.e_lfanew, NULL, FILE_BEGIN);
	DWORD sig = 0;
	IMAGE_FILE_HEADER fh = {};
	if (!ReadFile(f, &sig, sizeof(sig), &got, NULL) || sig != IMAGE_NT_SIGNATURE ||
		!ReadFile(f, &fh, sizeof(fh), &got, NULL)) {
		CloseHandle(f); return 0;
	}
	WORD optMagic = 0;
	if (!ReadFile(f, &optMagic, sizeof(optMagic), &got, NULL)) {
		CloseHandle(f); return 0;
	}
	SetFilePointer(f, (LONG)(dos.e_lfanew + sizeof(DWORD) + sizeof(IMAGE_FILE_HEADER)), NULL, FILE_BEGIN);
	DWORD exportRva = 0;
	IMAGE_SECTION_HEADER sec[96] = {};
	const int nSec = fh.NumberOfSections > 96 ? 96 : fh.NumberOfSections;
	if (optMagic == IMAGE_NT_OPTIONAL_HDR64_MAGIC) {
		IMAGE_OPTIONAL_HEADER64 oh = {};
		if (!ReadFile(f, &oh, sizeof(oh), &got, NULL)) { CloseHandle(f); return 0; }
		exportRva = oh.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT].VirtualAddress;
	} else {
		IMAGE_OPTIONAL_HEADER32 oh = {};
		if (!ReadFile(f, &oh, sizeof(oh), &got, NULL)) { CloseHandle(f); return 0; }
		exportRva = oh.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT].VirtualAddress;
	}
	if (!exportRva) { CloseHandle(f); return 0; }
	SetFilePointer(f, (LONG)(dos.e_lfanew + sizeof(DWORD) + sizeof(IMAGE_FILE_HEADER) +
		fh.SizeOfOptionalHeader), NULL, FILE_BEGIN);
	if (!ReadFile(f, sec, (DWORD)(nSec * sizeof(IMAGE_SECTION_HEADER)), &got, NULL)) {
		CloseHandle(f); return 0;
	}
	const DWORD expOff = PeRvaToOffset(f, exportRva, sec, nSec);
	if (!expOff) { CloseHandle(f); return 0; }
	IMAGE_EXPORT_DIRECTORY exp = {};
	SetFilePointer(f, (LONG)expOff, NULL, FILE_BEGIN);
	if (!ReadFile(f, &exp, sizeof(exp), &got, NULL) || !exp.NumberOfNames) {
		CloseHandle(f); return 0;
	}
	const DWORD namesOff = PeRvaToOffset(f, exp.AddressOfNames, sec, nSec);
	if (!namesOff) { CloseHandle(f); return 0; }
	int found = 0;
	const DWORD nNames = exp.NumberOfNames > 8192u ? 8192u : exp.NumberOfNames;
	for (DWORD i = 0; i < nNames && !found; i++) {
		DWORD nameRva = 0;
		SetFilePointer(f, (LONG)(namesOff + i * sizeof(DWORD)), NULL, FILE_BEGIN);
		if (!ReadFile(f, &nameRva, sizeof(nameRva), &got, NULL) || !nameRva) continue;
		const DWORD nameOff = PeRvaToOffset(f, nameRva, sec, nSec);
		if (!nameOff) continue;
		char nm[128] = {};
		SetFilePointer(f, (LONG)nameOff, NULL, FILE_BEGIN);
		if (!ReadFile(f, nm, sizeof(nm) - 1, &got, NULL)) continue;
		if (!strcmp(nm, exportName)) found = 1;
	}
	CloseHandle(f);
	return found;
}

static int PeLooksLikeVst2Module(const wchar_t* path)
{
	return PeHasExportName(path, "VSTPluginMain") || PeHasExportName(path, "main");
}

static int HostArch()
{
#ifdef _WIN64
	return 64;
#else
	return 32;
#endif
}

static int PathLooksLikeScVa(const wchar_t* path);

static VstTimeInfo g_vstTime = {};
static char g_vstHostDirA[VST_PATH_CHARS] = {};

static void InitHostDir() {
	if (!g_vstHostDirA[0]) {
		wchar_t path[MAX_PATH];
		GetModuleFileNameW(NULL, path, MAX_PATH);
		wchar_t* slash = wcsrchr(path, L'\\');
		if (slash) *slash = 0;
		WideCharToMultiByte(CP_ACP, 0, path, -1, g_vstHostDirA, VST_PATH_CHARS, NULL, NULL);
	}
}

// audioMasterGetDirectory has to hand back the *plug-in's* folder, not ours:
// that reply is how a VST2 instrument locates the tone data sitting next to its
// own DLL. Answering with the host's folder makes such a plug-in load cleanly,
// accept MIDI and then render pure silence, and makes the whole thing depend on
// where the host executable happens to be installed.
enum { VST_PLUG_DIR_SLOTS = 64 };

struct PlugDirEntry {
	AEffect* effect;
	char dir[VST_PATH_CHARS];
};

static PlugDirEntry g_plugDirs[VST_PLUG_DIR_SLOTS];
// Plug-ins ask during VSTPluginMain, before we hold an AEffect to key on.
static char g_plugDirLoading[VST_PATH_CHARS] = {};

static void VstPlugDirSet(const wchar_t* pluginPath)
{
	g_plugDirLoading[0] = 0;
	if (!pluginPath) return;
	wchar_t dir[VST_PATH_CHARS];
	SafeCopy(dir, VST_PATH_CHARS, pluginPath);
	wchar_t* slash = wcsrchr(dir, L'\\');
	if (!slash) return;
	*slash = 0;
	WideCharToMultiByte(CP_ACP, 0, dir, -1, g_plugDirLoading,
		VST_PATH_CHARS, NULL, NULL);
}

static void VstPlugDirBind(AEffect* e)
{
	if (!e || !g_plugDirLoading[0]) return;
	for (int i = 0; i < VST_PLUG_DIR_SLOTS; ++i) {
		if (g_plugDirs[i].effect && g_plugDirs[i].effect != e) continue;
		strcpy_s(g_plugDirs[i].dir, VST_PATH_CHARS, g_plugDirLoading);
		// Publish the key only once the string is complete: the audio thread
		// may read this table while a later part is still loading.
		InterlockedExchangePointer((void* volatile*)&g_plugDirs[i].effect, e);
		return;
	}
}

static void VstPlugDirUnbind(AEffect* e)
{
	if (!e) return;
	for (int i = 0; i < VST_PLUG_DIR_SLOTS; ++i) {
		if (g_plugDirs[i].effect != e) continue;
		InterlockedExchangePointer((void* volatile*)&g_plugDirs[i].effect, NULL);
		return;
	}
}

static const char* VstPlugDirFor(AEffect* e)
{
	if (e) {
		for (int i = 0; i < VST_PLUG_DIR_SLOTS; ++i)
			if (g_plugDirs[i].effect == e) return g_plugDirs[i].dir;
	}
	return g_plugDirLoading[0] ? g_plugDirLoading : NULL;
}

static VstIntPtr VSTCALLBACK HostCallback(AEffect* effect, VstInt32 opcode,
	VstInt32, VstIntPtr value, void* ptr, float)
{
	switch (opcode) {
	case audioMasterVersion: return 2400;
	case audioMasterWantMidi: return 1; // SC-VA / older GS plugs still query this
	case audioMasterGetSampleRate: return SAMPLE_RATE;
	case audioMasterGetBlockSize: return BLOCK_FRAMES;
	case audioMasterGetCurrentProcessLevel: return 2; // realtime
	case audioMasterGetVendorVersion: return 1;
	case audioMasterGetLanguage: return 1; // English
	case audioMasterGetVendorString:
		if (ptr) strcpy_s((char*)ptr, 64, "ogg");
		return 1;
	case audioMasterGetProductString:
		if (ptr) strcpy_s((char*)ptr, 64, "ogg VST MIDI Host");
		return 1;
	case audioMasterGetTime: {
		const double tempo = 120.0;
		g_vstTime.samplePos = (double)g_eng.playSample;
		g_vstTime.sampleRate = (double)SAMPLE_RATE;
		g_vstTime.nanoSeconds = g_vstTime.samplePos * (1.0e9 / (double)SAMPLE_RATE);
		g_vstTime.tempo = tempo;
		g_vstTime.ppqPos = (g_vstTime.samplePos / (double)SAMPLE_RATE) * (tempo / 60.0);
		g_vstTime.barStartPos = 0;
		g_vstTime.cycleStartPos = 0;
		g_vstTime.cycleEndPos = 0;
		g_vstTime.timeSigNumerator = 4;
		g_vstTime.timeSigDenominator = 4;
		g_vstTime.smpteOffset = 0;
		g_vstTime.smpteFrameRate = 1;
		g_vstTime.samplesToNextClock = 0;
		g_vstTime.flags = kVstTransportPlaying | kVstNanosValid | kVstPpqPosValid |
			kVstTempoValid | kVstTimeSigValid | kVstClockValid;
		(void)value; // filter mask from plug; we always fill common fields
		return (VstIntPtr)&g_vstTime;
	}
	case audioMasterGetDirectory: {
		const char* dir = VstPlugDirFor(effect);
		if (dir && dir[0]) return (VstIntPtr)dir;
		InitHostDir();
		if (g_vstHostDirA[0]) return (VstIntPtr)g_vstHostDirA;
		return 0;
	}
	case audioMasterNeedIdle:
	case audioMasterUpdateDisplay:
	case audioMasterIdle:
		return 1;
	case audioMasterCanDo:
		if (ptr && (
			!strcmp((char*)ptr, "sendVstMidiEvent") ||
			!strcmp((char*)ptr, "sendVstEvents") ||
			!strcmp((char*)ptr, "receiveVstMidiEvent") ||
			!strcmp((char*)ptr, "midiProgramNames") ||
			!strcmp((char*)ptr, "supplyIdle") ||
			!strcmp((char*)ptr, "timeInfo") ||
			!strcmp((char*)ptr, "tempo")))
			return 1;
		return 0;
	default: return 0;
	}
}

static int HasPluginPath(const wchar_t* path)
{
	for (int i = 0; i < g_pluginCount; ++i)
		if (_wcsicmp(g_plugins[i].path, path) == 0) return 1;
	return 0;
}

static void AddPlugin(const wchar_t* path, const wchar_t* name,
	int arch, int vst3, int instrument)
{
	if (g_pluginCount >= VST_MAX_PLUGINS || HasPluginPath(path)) return;
	VstPluginInfo& p = g_plugins[g_pluginCount++];
	ZeroMemory(&p, sizeof(p));
	SafeCopy(p.path, VST_PATH_CHARS, path);
	SafeCopy(p.name, VST_NAME_CHARS, name);
	p.arch = arch;
	p.isVst3 = vst3;
	p.isInstrument = instrument;
	p.isMultiTimbral = 0; // filled after ContainsI exists via RescoreMultiFlags
	p.isLiveOk = 0;
	p.isAudible = 0;
	p.probePeakMilli = 0;
}

static int SkipCompanionDll(const wchar_t* path)
{
	if (!path || !*path) return 1;
	const wchar_t* n = wcsrchr(path, L'\\');
	n = n ? n + 1 : path;
	return !_wcsicmp(n, L"SCCore.dll") || !_wcsicmp(n, L"Wrapper.dll");
}

static void ProbeVst2(const wchar_t* path)
{
	if (SkipCompanionDll(path)) return;
	int arch = PeArch(path);
	wchar_t base[VST_NAME_CHARS];
	BaseNameNoExt(path, base);
	if (PathLooksLikeScVa(path) || PathLooksLikeScVa(base))
		wcsncpy_s(base, VST_NAME_CHARS, L"SOUND Canvas VA", _TRUNCATE);
	if (!arch) return;
	/* 検索中に LoadLibrary すると x64 の Kontakt/HALion 等が DllMain で止まり、
	   カウンタが 0/N のまま終了も受け付けなくなる。PE の VST 入口だけ見る。
	   名前と isLiveOk は VstScanVerifyLiveList がドロップと同じ開き方で埋める。 */
	if (!PeLooksLikeVst2Module(path))
		return;
	const int instrument = IdentityLooksLikeFx(base, path) ? 0 : 1;
	AddPlugin(path, base, arch, 0, instrument);
}

static void ProbeSf2(const wchar_t* path)
{
	if (!Sf2ProbeHeader(path)) return;
	wchar_t base[VST_NAME_CHARS];
	BaseNameNoExt(path, base);
	AddPlugin(path, base, HostArch(), 0, 1);
}

static int DirExists(const wchar_t* path)
{
	DWORD a = GetFileAttributesW(path);
	return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

static int PathHasDirLeaf(const wchar_t* path, const wchar_t* leaf)
{
	if (!path || !leaf || !leaf[0]) return 0;
	const size_t ln = wcslen(leaf);
	for (const wchar_t* p = path; *p; ++p) {
		if (p != path && p[-1] != L'\\' && p[-1] != L'/') continue;
		if (_wcsnicmp(p, leaf, ln) != 0) continue;
		const wchar_t e = p[ln];
		if (!e || e == L'\\' || e == L'/') return 1;
	}
	return 0;
}

// Product Foo.vst3 often ships a sibling folder Foo\ with internal VST-MA
// modules. Recursing there registers helpers as if they were instruments.
static int IsVst3ProductSupportDir(const wchar_t* dir)
{
	if (!dir || !*dir) return 0;
	wchar_t parent[VST_PATH_CHARS];
	SafeCopy(parent, VST_PATH_CHARS, dir);
	wchar_t* slash = wcsrchr(parent, L'\\');
	if (!slash || !slash[1]) return 0;
	const wchar_t* leaf = slash + 1;
	if (EqExt(leaf, L".vst3")) return 0;
	*slash = 0;
	if (!parent[0]) return 0;
	wchar_t bundle[VST_PATH_CHARS];
	if (wcslen(leaf) + 6 >= VST_PATH_CHARS) return 0;
	wcscpy_s(bundle, VST_PATH_CHARS, leaf);
	wcscat_s(bundle, VST_PATH_CHARS, L".vst3");
	wchar_t sibling[VST_PATH_CHARS];
	JoinPath(sibling, parent, bundle);
	return GetFileAttributesW(sibling) != INVALID_FILE_ATTRIBUTES;
}

static int Vst3PathIsInsideProductSupport(const wchar_t* path)
{
	if (!path || !*path) return 0;
	wchar_t cur[VST_PATH_CHARS];
	SafeCopy(cur, VST_PATH_CHARS, path);
	for (;;) {
		wchar_t* slash = wcsrchr(cur, L'\\');
		if (!slash || slash == cur) return 0;
		*slash = 0;
		if (!cur[0]) return 0;
		if (IsVst3ProductSupportDir(cur)) return 1;
	}
}

static int Vst3IsInternalModule(const wchar_t* bundle)
{
	if (!bundle || !*bundle) return 1;
	if (PathHasDirLeaf(bundle, L"Shared Components")) return 1;
	if (PathHasDirLeaf(bundle, L"Contents")) return 1;
	return Vst3PathIsInsideProductSupport(bundle);
}

static int SkipVstScanDir(const wchar_t* dir)
{
	if (!dir || !*dir) return 1;
	const wchar_t* leaf = wcsrchr(dir, L'\\');
	leaf = leaf ? leaf + 1 : dir;
	if (!_wcsicmp(leaf, L"Contents")) return 1;
	if (!_wcsicmp(leaf, L"Shared Components")) return 1;
	if (!_wcsicmp(leaf, L"x86-win") || !_wcsicmp(leaf, L"x86_64-win")) return 1;
	return IsVst3ProductSupportDir(dir);
}

static int ProbeVst3Bundle(const wchar_t* bundle)
{
	if (Vst3IsInternalModule(bundle)) return 0;
	wchar_t base[VST_NAME_CHARS];
	BaseNameNoExt(bundle, base);
	if (PathLooksLikeScVa(bundle) || PathLooksLikeScVa(base))
		wcsncpy_s(base, VST_NAME_CHARS, L"SOUND Canvas VA", _TRUNCATE);
	const DWORD attr = GetFileAttributesW(bundle);
	if (attr == INVALID_FILE_ATTRIBUTES) return 0;
	int arch = 0;
	if (!(attr & FILE_ATTRIBUTE_DIRECTORY)) {
		// Native Instruments (Kontakt, Massive X, …) ships a single PE .vst3,
		// not a Contents\\x86_64-win bundle folder.
		arch = PeArch(bundle);
		if (!arch) return 0;
		AddPlugin(bundle, base, arch, 1, IdentityLooksLikeFx(base, bundle) ? 0 : 1);
		return 1;
	}
	wchar_t p32[VST_PATH_CHARS], p64[VST_PATH_CHARS];
	JoinPath(p32, bundle, L"Contents\\x86-win");
	JoinPath(p64, bundle, L"Contents\\x86_64-win");
	arch = DirExists(p64) ? 64 : (DirExists(p32) ? 32 : 0);
	if (!arch) arch = HostArch();
	// Registration is deliberately factory-free: some VST3 bundles perform
	// expensive initialization in GetPluginFactory. Playback falls through.
	AddPlugin(bundle, base, arch, 1, IdentityLooksLikeFx(base, bundle) ? 0 : 1);
	return 1;
}

static int CountDir(const wchar_t* dir, int depth)
{
	if (!dir || !*dir || depth > 4 || !DirExists(dir)) return 0;
	if (SkipVstScanDir(dir)) return 0;
	wchar_t pat[VST_PATH_CHARS];
	JoinPath(pat, dir, L"*");
	WIN32_FIND_DATAW fd = {};
	HANDLE h = FindFirstFileW(pat, &fd);
	if (h == INVALID_HANDLE_VALUE) return 0;
	int n = 0;
	do {
		if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
		wchar_t full[VST_PATH_CHARS];
		JoinPath(full, dir, fd.cFileName);
		if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
			if (EqExt(fd.cFileName, L".vst3")) {
				if (!Vst3IsInternalModule(full)) ++n;
			} else if (!SkipVstScanDir(full))
				n += CountDir(full, depth + 1);
		} else if (EqExt(fd.cFileName, L".vst3")) {
			if (!Vst3IsInternalModule(full)) ++n;
		} else if (EqExt(fd.cFileName, L".dll")) {
			++n;
		} else if (EqExt(fd.cFileName, L".sf2")) {
			++n;
		}
	} while (FindNextFileW(h, &fd) && n < VST_MAX_PLUGINS);
	FindClose(h);
	return n;
}

static void ScanDir(const wchar_t* dir, int depth, HWND wait)
{
	if (!dir || !*dir || depth > 4 || !DirExists(dir)) return;
	if (SkipVstScanDir(dir)) return;
	wchar_t pat[VST_PATH_CHARS];
	JoinPath(pat, dir, L"*");
	WIN32_FIND_DATAW fd = {};
	HANDLE h = FindFirstFileW(pat, &fd);
	if (h == INVALID_HANDLE_VALUE) return;
	do {
		if (VstScanAborted())
			break;
		if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
		wchar_t full[VST_PATH_CHARS];
		JoinPath(full, dir, fd.cFileName);
		if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
			if (EqExt(fd.cFileName, L".vst3")) {
				++g_scanIndex;
				SetScanWait(wait, g_scanIndex, g_scanTotal, g_pluginCount, fd.cFileName);
				ProbeVst3Bundle(full);
			} else if (!SkipVstScanDir(full))
				ScanDir(full, depth + 1, wait);
		} else if (EqExt(fd.cFileName, L".vst3")) {
			++g_scanIndex;
			SetScanWait(wait, g_scanIndex, g_scanTotal, g_pluginCount, fd.cFileName);
			ProbeVst3Bundle(full);
		} else if (EqExt(fd.cFileName, L".dll")) {
			++g_scanIndex;
			SetScanWait(wait, g_scanIndex, g_scanTotal, g_pluginCount, fd.cFileName);
			ProbeVst2(full);
		} else if (EqExt(fd.cFileName, L".sf2")) {
			++g_scanIndex;
			SetScanWait(wait, g_scanIndex, g_scanTotal, g_pluginCount, fd.cFileName);
			ProbeSf2(full);
		}
	} while (FindNextFileW(h, &fd) && g_pluginCount < VST_MAX_PLUGINS);
	FindClose(h);
}

static void ProbeUserSpecified(const wchar_t* src, HWND wait)
{
	if (!src || !src[0]) return;
	DWORD a = GetFileAttributesW(src);
	if (a == INVALID_FILE_ATTRIBUTES) {
		wchar_t dir[VST_PATH_CHARS];
		SafeCopy(dir, VST_PATH_CHARS, src);
		wchar_t* slash = wcsrchr(dir, L'\\');
		if (slash) { *slash = 0; if (DirExists(dir)) ScanDir(dir, 0, wait); }
		return;
	}
	if (a & FILE_ATTRIBUTE_DIRECTORY) {
		if (EqExt(src, L".vst3")) ProbeVst3Bundle(src);
		else ScanDir(src, 0, wait);
		return;
	}
	if (EqExt(src, L".vst3")) ProbeVst3Bundle(src);
	else if (PathIsSoundFont(src)) ProbeSf2(src);
	else ProbeVst2(src);
}

enum { VST_SCAN_ROOTS = 40 };

static void AddScanRoot(wchar_t roots[][VST_PATH_CHARS], int& count, int max,
	const wchar_t* path)
{
	if (!path || !*path || count >= max) return;
	wchar_t full[VST_PATH_CHARS];
	SafeCopy(full, VST_PATH_CHARS, path);
	size_t n = wcslen(full);
	while (n > 3 && (full[n - 1] == L'\\' || full[n - 1] == L'/'))
		full[--n] = 0;
	if (!DirExists(full)) return;
	for (int i = 0; i < count; ++i)
		if (_wcsicmp(roots[i], full) == 0) return;
	SafeCopy(roots[count++], VST_PATH_CHARS, full);
}

static void AddEnvRoot(const wchar_t* env, const wchar_t* suffix,
	wchar_t roots[][VST_PATH_CHARS], int& count, int max)
{
	wchar_t val[VST_PATH_CHARS] = {};
	DWORD n = GetEnvironmentVariableW(env, val, VST_PATH_CHARS);
	if (!n || n >= VST_PATH_CHARS) return;
	wchar_t full[VST_PATH_CHARS];
	if (suffix) JoinPath(full, val, suffix);
	else SafeCopy(full, VST_PATH_CHARS, val);
	AddScanRoot(roots, count, max, full);
}

static void AddKnownFolderVst3(REFKNOWNFOLDERID id,
	wchar_t roots[][VST_PATH_CHARS], int& count, int max)
{
	PWSTR base = NULL;
	if (FAILED(SHGetKnownFolderPath(id, 0, NULL, &base)) || !base) return;
	wchar_t full[VST_PATH_CHARS];
	JoinPath(full, base, L"VST3");
	CoTaskMemFree(base);
	AddScanRoot(roots, count, max, full);
}

static void AddRegVstPluginsPath(HKEY hive, REGSAM wow,
	wchar_t roots[][VST_PATH_CHARS], int& count, int max)
{
	HKEY key = NULL;
	if (RegOpenKeyExW(hive, L"SOFTWARE\\VST", 0,
		KEY_QUERY_VALUE | wow, &key) != ERROR_SUCCESS) return;
	wchar_t path[VST_PATH_CHARS] = {};
	DWORD type = 0, bytes = sizeof(path);
	if (RegQueryValueExW(key, L"VSTPluginsPath", NULL, &type,
		(BYTE*)path, &bytes) == ERROR_SUCCESS &&
		(type == REG_SZ || type == REG_EXPAND_SZ) && path[0])
		AddScanRoot(roots, count, max, path);
	RegCloseKey(key);
}

static void AddNiPluginRoots(HKEY hive, REGSAM wow,
	wchar_t roots[][VST_PATH_CHARS], int& count, int max)
{
	HKEY key = NULL;
	if (RegOpenKeyExW(hive, L"SOFTWARE\\Native Instruments", 0,
		KEY_ENUMERATE_SUB_KEYS | wow, &key) != ERROR_SUCCESS) return;
	for (DWORD i = 0; ; ++i) {
		wchar_t sub[256];
		DWORD subN = 256;
		if (RegEnumKeyExW(key, i, sub, &subN, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
			break;
		HKEY prod = NULL;
		if (RegOpenKeyExW(key, sub, 0, KEY_QUERY_VALUE, &prod) != ERROR_SUCCESS)
			continue;
		static const wchar_t* vals[] = {
			L"InstallVST364Dir", L"InstallVST3Dir",
			L"InstallVST64Dir", L"InstallVST32Dir"
		};
		for (int v = 0; v < (int)(sizeof(vals) / sizeof(vals[0])); ++v) {
			wchar_t path[VST_PATH_CHARS] = {};
			DWORD type = 0, bytes = sizeof(path);
			if (RegQueryValueExW(prod, vals[v], NULL, &type, (BYTE*)path, &bytes)
					== ERROR_SUCCESS &&
				(type == REG_SZ || type == REG_EXPAND_SZ) && path[0])
				AddScanRoot(roots, count, max, path);
		}
		RegCloseKey(prod);
	}
	RegCloseKey(key);
}

static int FillVstScanRoots(wchar_t roots[][VST_PATH_CHARS], int max)
{
	int count = 0;
	AddEnvRoot(L"ProgramFiles", L"VstPlugins", roots, count, max);
	AddEnvRoot(L"ProgramFiles", L"VSTPlugins", roots, count, max);
	AddEnvRoot(L"ProgramFiles(x86)", L"VstPlugins", roots, count, max);
	AddEnvRoot(L"ProgramFiles(x86)", L"VSTPlugins", roots, count, max);
	AddEnvRoot(L"CommonProgramFiles", L"VST3", roots, count, max);
	AddEnvRoot(L"CommonProgramFiles(x86)", L"VST3", roots, count, max);
	AddEnvRoot(L"CommonProgramFiles", L"VST2", roots, count, max);
	AddEnvRoot(L"CommonProgramFiles(x86)", L"VST2", roots, count, max);
	AddEnvRoot(L"ProgramFiles", L"Native Instruments\\VSTPlugins 64 bit",
		roots, count, max);
	AddEnvRoot(L"ProgramFiles", L"Native Instruments\\VSTPlugins 32 bit",
		roots, count, max);
	AddEnvRoot(L"ProgramFiles(x86)", L"Native Instruments\\VSTPlugins 32 bit",
		roots, count, max);
	AddEnvRoot(L"ProgramFiles", L"Steinberg\\VstPlugins", roots, count, max);
	AddEnvRoot(L"ProgramFiles", L"Steinberg\\VSTPlugins", roots, count, max);
	AddEnvRoot(L"ProgramFiles(x86)", L"Steinberg\\VstPlugins", roots, count, max);
	AddEnvRoot(L"ProgramFiles(x86)", L"Steinberg\\VSTPlugins", roots, count, max);
	static const wchar_t* fixed[] = {
		L"C:\\Program Files\\Common Files\\VST3",
		L"C:\\Program Files (x86)\\Common Files\\VST3",
		L"C:\\Program Files\\Common Files\\VST2",
		L"C:\\Program Files\\Common Files\\Steinberg\\VST2",
		L"C:\\Program Files\\Common Files\\Steinberg\\VST3",
		L"C:\\Program Files\\Native Instruments\\VSTPlugins 64 bit",
		L"C:\\Program Files\\Native Instruments\\VSTPlugins 32 bit",
		L"C:\\Program Files\\Roland\\SOUND Canvas VA",
		L"C:\\Program Files (x86)\\Roland\\SOUND Canvas VA",
		L"C:\\Roland VS",
		L"C:\\Roland VS\\64",
		L"C:\\Yamaha\\S-YXG50",
	};
	for (int i = 0; i < (int)(sizeof(fixed) / sizeof(fixed[0])); ++i)
		AddScanRoot(roots, count, max, fixed[i]);
	AddKnownFolderVst3(FOLDERID_UserProgramFilesCommon, roots, count, max);
	AddKnownFolderVst3(FOLDERID_Documents, roots, count, max);
	{
		wchar_t exe[VST_PATH_CHARS], local[VST_PATH_CHARS];
		ExeDir(exe);
		JoinPath(local, exe, L"VST");
		AddScanRoot(roots, count, max, local);
		JoinPath(local, exe, L"VST3");
		AddScanRoot(roots, count, max, local);
	}
	AddRegVstPluginsPath(HKEY_LOCAL_MACHINE, KEY_WOW64_32KEY, roots, count, max);
	AddRegVstPluginsPath(HKEY_LOCAL_MACHINE, KEY_WOW64_64KEY, roots, count, max);
	AddRegVstPluginsPath(HKEY_CURRENT_USER, KEY_WOW64_32KEY, roots, count, max);
	AddRegVstPluginsPath(HKEY_CURRENT_USER, KEY_WOW64_64KEY, roots, count, max);
	AddNiPluginRoots(HKEY_LOCAL_MACHINE, KEY_WOW64_32KEY, roots, count, max);
	AddNiPluginRoots(HKEY_LOCAL_MACHINE, KEY_WOW64_64KEY, roots, count, max);
	AddNiPluginRoots(HKEY_CURRENT_USER, KEY_WOW64_32KEY, roots, count, max);
	AddNiPluginRoots(HKEY_CURRENT_USER, KEY_WOW64_64KEY, roots, count, max);
	{
		wchar_t pd[MAX_PATH] = {};
		if (SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_COMMON_APPDATA, NULL, 0, pd))) {
			wchar_t cloud[VST_PATH_CHARS];
			_snwprintf_s(cloud, _TRUNCATE, L"%s\\Roland Cloud\\SOUND Canvas VA", pd);
			AddScanRoot(roots, count, max, cloud);
		}
	}
	return count;
}

// スキャン結果。%LOCALAPPDATA%\oggYSED\ （resume / libroots と同じ。TEMP より消えにくい）
static void CachePath(wchar_t path[VST_PATH_CHARS])
{
	wchar_t base[MAX_PATH] = {};
	DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", base, MAX_PATH);
	if (n > 0 && n < MAX_PATH && base[0]) {
		wchar_t dir[VST_PATH_CHARS];
		JoinPath(dir, base, L"oggYSED");
		CreateDirectoryW(dir, NULL);
		JoinPath(path, dir, L"vstscan.cache");
		return;
	}
	n = GetTempPathW(MAX_PATH, base);
	if (n > 0 && n < MAX_PATH && base[0]) {
		wchar_t dir[VST_PATH_CHARS];
		JoinPath(dir, base, L"oggYSED");
		CreateDirectoryW(dir, NULL);
		JoinPath(path, dir, L"vstscan.cache");
		return;
	}
	wchar_t exe[VST_PATH_CHARS];
	ExeDir(exe);
	JoinPath(path, exe, L"vstscan.cache");
}

static int ReadCacheFile(const wchar_t* path)
{
	if (!path || !path[0]) return 0;
	HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL,
		OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if (f == INVALID_HANDLE_VALUE) return 0;
	DWORD hdr[4] = {}, got = 0;
	int ok = ReadFile(f, hdr, sizeof(hdr), &got, NULL) &&
		got == sizeof(hdr) && hdr[0] == CACHE_MAGIC &&
		hdr[1] == CACHE_VERSION && hdr[2] <= VST_MAX_PLUGINS &&
		hdr[3] == (DWORD)HostArch();
	if (ok && hdr[2]) {
		DWORD bytes = hdr[2] * sizeof(VstPluginInfo);
		ok = ReadFile(f, g_plugins, bytes, &got, NULL) && got == bytes;
	}
	CloseHandle(f);
	if (!ok) return 0;
	g_pluginCount = (int)hdr[2];
	return 1;
}

static void SaveCache();

static int LoadCache()
{
	wchar_t path[VST_PATH_CHARS];
	CachePath(path);
	if (ReadCacheFile(path)) return 1;
	wchar_t oldp[VST_PATH_CHARS];
	{
		wchar_t dir[VST_PATH_CHARS];
		ExeDir(dir);
		JoinPath(oldp, dir, L"vstscan.cache");
		if (ReadCacheFile(oldp)) { SaveCache(); DeleteFileW(oldp); return 1; }
	}
	{
		wchar_t tmp[MAX_PATH] = {};
		DWORD n = GetTempPathW(MAX_PATH, tmp);
		if (n > 0 && n < MAX_PATH && tmp[0]) {
			JoinPath(oldp, tmp, L"vstscan.cache");
			if (ReadCacheFile(oldp)) { SaveCache(); DeleteFileW(oldp); return 1; }
		}
	}
	return 0;
}

static void SaveCache()
{
	wchar_t path[VST_PATH_CHARS];
	CachePath(path);
	HANDLE f = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
		FILE_ATTRIBUTE_NORMAL, NULL);
	if (f == INVALID_HANDLE_VALUE) return;
	DWORD hdr[4] = { CACHE_MAGIC, CACHE_VERSION, (DWORD)g_pluginCount, (DWORD)HostArch() }, put = 0;
	WriteFile(f, hdr, sizeof(hdr), &put, NULL);
	if (g_pluginCount)
		WriteFile(f, g_plugins, g_pluginCount * sizeof(VstPluginInfo), &put, NULL);
	CloseHandle(f);
}

static unsigned ReadBE(const BYTE* p, int n)
{
	unsigned v = 0;
	while (n--) v = (v << 8) | *p++;
	return v;
}

static int ReadVar(const BYTE*& p, const BYTE* end, unsigned& v)
{
	v = 0;
	/* MIDI uses ≤4 bytes; allow 5 so oversized stubs still parse. */
	for (int i = 0; i < 5 && p < end; ++i) {
		BYTE c = *p++;
		v = (v << 7) | (c & 0x7f);
		if (!(c & 0x80)) return 1;
	}
	return 0;
}

static int PathLooksLikePlugin(const wchar_t* p)
{
	if (!p || !p[0]) return 0;
	DWORD a = GetFileAttributesW(p);
	if (a == INVALID_FILE_ATTRIBUTES) return 0;
	if (a & FILE_ATTRIBUTE_DIRECTORY)
		return EqExt(p, L".vst3") ? 1 : 0;
	return 1;
}

static int SysexIsXgReset(const BYTE* d, int n)
{
	if (!d || n < 7 || d[0] != 0xf0) return 0;
	if (d[1] != 0x43) return 0;
	if ((d[2] & 0xf0) != 0x10) return 0;
	if (d[3] != 0x4c || d[4] != 0x00 || d[5] != 0x00 || d[6] != 0x7e)
		return 0;
	return 1;
}

static int SmfBytesHasXgReset(const BYTE* data, DWORD size)
{
	if (!data || size < 14) return 0;
	const BYTE* smf = data;
	DWORD smfSize = size;
	if (size >= 20 && memcmp(data, "RIFF", 4) == 0 && memcmp(data + 8, "RMID", 4) == 0) {
		DWORD off = 12;
		while (off + 8 <= size) {
			const DWORD cksz = (DWORD)data[off + 4] | ((DWORD)data[off + 5] << 8)
				| ((DWORD)data[off + 6] << 16) | ((DWORD)data[off + 7] << 24);
			if (memcmp(data + off, "data", 4) == 0) {
				if (off + 8 > size) break;
				smf = data + off + 8;
				smfSize = cksz;
				if (smf + smfSize > data + size)
					smfSize = (DWORD)(data + size - smf);
				break;
			}
			const DWORD step = 8 + ((cksz + 1) & ~1u);
			if (step < 8 || off + step < off) break;
			off += step;
		}
	}
	if (smfSize < 14 || memcmp(smf, "MThd", 4) || ReadBE(smf + 4, 4) < 6)
		return 0;
	const int tracks = (int)ReadBE(smf + 10, 2);
	const BYTE* p = smf + 8 + ReadBE(smf + 4, 4);
	const BYTE* fileEnd = smf + smfSize;
	for (int tr = 0; tr < tracks && p + 8 <= fileEnd; ++tr) {
		if (memcmp(p, "MTrk", 4)) break;
		DWORD len = ReadBE(p + 4, 4);
		const BYTE* q = p + 8;
		const BYTE* end = (q + len <= fileEnd) ? q + len : fileEnd;
		BYTE running = 0;
		while (q < end) {
			unsigned delta = 0;
			if (!ReadVar(q, end, delta)) break;
			if (q >= end) break;
			BYTE st = *q;
			if (st & 0x80) { ++q; if (st < 0xf0) running = st; }
			else if (running) st = running;
			else break;
			if (st == 0xff) {
				if (q >= end) break;
				++q;
				unsigned ml = 0;
				if (!ReadVar(q, end, ml) || q + ml > end) break;
				q += ml;
			} else if (st == 0xf0 || st == 0xf7) {
				unsigned sl = 0;
				if (!ReadVar(q, end, sl) || q + sl > end) break;
				if (st == 0xf0 && sl >= 6 && sl + 1 <= 24) {
					BYTE tmp[24];
					tmp[0] = 0xf0;
					memcpy(tmp + 1, q, sl);
					if (SysexIsXgReset(tmp, 1 + (int)sl))
						return 1;
				}
				q += sl;
			} else if (st >= 0xf1 && st <= 0xfe) {
				int extra = (st == 0xf2) ? 2 : (st == 0xf1 || st == 0xf3) ? 1 : 0;
				if (q + extra > end) break;
				q += extra;
			} else {
				const int kind = st & 0xf0;
				const int need = (kind == 0xc0 || kind == 0xd0) ? 1 : 2;
				if (q + need > end) break;
				q += need;
			}
		}
		p = end;
	}
	return 0;
}

static int SmfFileHasXgReset(const wchar_t* path)
{
	if (!path || !path[0]) return 0;
	HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL,
		OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, NULL);
	if (f == INVALID_HANDLE_VALUE) return 0;
	DWORD size = GetFileSize(f, NULL), got = 0;
	if (size < 14 || size > 64 * 1024 * 1024) { CloseHandle(f); return 0; }
	BYTE* data = new BYTE[size];
	if (!ReadFile(f, data, size, &got, NULL) || got != size) {
		CloseHandle(f); delete[] data; return 0;
	}
	CloseHandle(f);
	const int hit = SmfBytesHasXgReset(data, size);
	delete[] data;
	return hit;
}

static const BYTE* SmfUnwrapRmid(const BYTE* data, DWORD size, DWORD* smfSize)
{
	const BYTE* smf = data;
	DWORD n = size;
	if (size >= 20 && memcmp(data, "RIFF", 4) == 0 && memcmp(data + 8, "RMID", 4) == 0) {
		DWORD off = 12;
		while (off + 8 <= size) {
			const DWORD cksz = (DWORD)data[off + 4] | ((DWORD)data[off + 5] << 8)
				| ((DWORD)data[off + 6] << 16) | ((DWORD)data[off + 7] << 24);
			if (memcmp(data + off, "data", 4) == 0) {
				if (off + 8 > size) break;
				smf = data + off + 8;
				n = cksz;
				if (smf + n > data + size)
					n = (DWORD)(data + size - smf);
				break;
			}
			const DWORD step = 8 + ((cksz + 1) & ~1u);
			if (step < 8 || off + step < off) break;
			off += step;
		}
	}
	if (smfSize) *smfSize = n;
	return smf;
}

static int SmfBytesPeekListMarks(const BYTE* data, DWORD size, const wchar_t* path, VstMidiListPeek* out)
{
	if (!out) return 0;
	out->ch32 = 0;
	out->mapKind = 0;
	out->sysMode = 0;
	DWORD smfSize = 0;
	const BYTE* smf = SmfUnwrapRmid(data, size, &smfSize);
	if (smfSize < 14 || memcmp(smf, "MThd", 4) || ReadBE(smf + 4, 4) < 6)
		return 0;
	const int tracks = (int)ReadBE(smf + 10, 2);
	const BYTE* p = smf + 8 + ReadBE(smf + 4, 4);
	const BYTE* fileEnd = smf + smfSize;
	int hasXg = 0, hasGs = 0, hasGm = 0, hasGm2 = 0, hasSd = 0;
	int gs32 = 0, sawFf21 = 0, maxPort = 0, mapHint = 0, cc32Max = 0;
	BYTE msb[32];
	BYTE have[2048];
	unsigned short pairs[256];
	int nPairs = 0;
	memset(msb, 0, sizeof(msb));
	memset(have, 0, sizeof(have));
	wchar_t titleBuf[280];
	titleBuf[0] = 0;
	for (int tr = 0; tr < tracks && p + 8 <= fileEnd; ++tr) {
		if (memcmp(p, "MTrk", 4)) break;
		DWORD len = ReadBE(p + 4, 4);
		const BYTE* q = p + 8;
		const BYTE* end = (q + len <= fileEnd) ? q + len : fileEnd;
		BYTE running = 0;
		int curPort = 0;
		while (q < end) {
			unsigned delta = 0;
			if (!ReadVar(q, end, delta)) break;
			if (q >= end) break;
			BYTE st = *q;
			if (st & 0x80) { ++q; if (st < 0xf0) running = st; }
			else if (running) st = running;
			else break;
			if (st == 0xff) {
				if (q >= end) break;
				BYTE type = *q++;
				unsigned ml = 0;
				if (!ReadVar(q, end, ml) || q + ml > end) break;
				if (type == 0x21 && ml >= 1) {
					curPort = (int)q[0];
					if (curPort < 0) curPort = 0;
					if (curPort > 1) curPort = 1;
					sawFf21 = 1;
					if (curPort > maxPort) maxPort = curPort;
				} else if ((type == 0x01 || type == 0x02 || type == 0x03) && ml > 0) {
					char tmp[256];
					unsigned n = ml;
					if (n > 255) n = 255;
					memcpy(tmp, q, n);
					tmp[n] = 0;
					wchar_t w[256];
					w[0] = 0;
					if (!MultiByteToWideChar(932, 0, tmp, -1, w, 256))
						MultiByteToWideChar(CP_ACP, 0, tmp, -1, w, 256);
					w[255] = 0;
					if (w[0]) {
						mapHint = VstMidiFoldGsMapHint(mapHint, VstMidiGuessGsMapKind(w, NULL));
						int junk = 1;
						for (const wchar_t* p = w; *p; ++p) {
							const wchar_t c = *p;
							if (c == L' ' || c == L'\t' || c == L'\r' || c == L'\n') continue;
							if (c != L'?' && c != L'*' && c != L'.' && c != L'-' && c != L'_' && c != L'!') {
								junk = 0;
								break;
							}
						}
						if (!junk && (wcsstr(w, L"GM版") || wcscmp(w, L"GM曲") == 0))
							junk = 1;
						if (!junk && (type == 0x03 || !titleBuf[0])) {
							wcsncpy_s(titleBuf, w, _TRUNCATE);
						}
					}
				}
				q += ml;
			} else if (st == 0xf0 || st == 0xf7) {
				unsigned sl = 0;
				if (!ReadVar(q, end, sl) || q + sl > end) break;
				const int need = (st == 0xf0) ? (1 + (int)sl) : (int)sl;
				if (need >= 6 && need <= 1024) {
					BYTE sx[1024];
					int off = 0;
					if (st == 0xf0) sx[off++] = 0xf0;
					memcpy(sx + off, q, sl);
					off += (int)sl;
					if (VstMidiSysexIsXgOn(sx, off)) hasXg = 1;
					if (VstMidiSysexIsGsReset(sx, off)) hasGs = 1;
					if (VstMidiSysexIsGmOn(sx, off)) {
						hasGm = 1;
						if (off >= 5 && sx[4] == 0x03) hasGm2 = 1;
					}
					if (VstMidiSysexIsMt32(sx, off))
						mapHint = VstMidiFoldGsMapHint(mapHint, 8);
					if (VstMidiSysexMarksGs32(sx, off)) gs32 = 1;
				}
				q += sl;
			} else if (st >= 0xf1 && st <= 0xfe) {
				int extra = (st == 0xf2) ? 2 : (st == 0xf1 || st == 0xf3) ? 1 : 0;
				if (q + extra > end) break;
				q += extra;
			} else {
				const int kind = st & 0xf0;
				const int need = (kind == 0xc0 || kind == 0xd0) ? 1 : 2;
				if (q + need > end) break;
				BYTE d1 = q[0], d2 = (need == 2) ? q[1] : 0;
				q += need;
				if (kind >= 0x80 && kind <= 0xe0) {
					const int ch = st & 0x0f;
					int idx = curPort * 16 + ch;
					if (idx < 0) idx = ch;
					if (idx > 31) idx = 31;
					const int drum = (ch == 9) ? 1 : 0;
					if (kind == 0xb0 && d1 == 0) {
						msb[idx] = (BYTE)(d2 & 0x7f);
						if (VstMidiBankMsbIsSdNative(d2 & 0x7f)) hasSd = 1;
						if ((d2 & 0x7f) == 121) hasGm2 = 1;
					} else if (kind == 0xb0 && d1 == 32) {
						const int v = d2 & 0x7f;
						if (!drum && v >= 1 && v <= 4 && v > cc32Max) cc32Max = v;
					} else if (kind == 0xc0 && !drum) {
						const int bank = (int)msb[idx];
						const int pc = d1 & 0x7f;
						const int bit = bank * 128 + pc;
						if (bit >= 0 && bit < 16384) {
							const int bi = bit >> 3;
							const BYTE mask = (BYTE)(1 << (bit & 7));
							if (!(have[bi] & mask)) {
								have[bi] = (BYTE)(have[bi] | mask);
								if (nPairs < 256)
									pairs[nPairs++] = (unsigned short)((bank << 8) | pc);
							}
						}
					}
				}
			}
		}
		p = end;
	}
	if (!mapHint)
		mapHint = VstMidiGuessGsMapKind(titleBuf, path);
	else
		mapHint = VstMidiFoldGsMapHint(mapHint, VstMidiGuessGsMapKind(NULL, path));
	{
		/* DOC/TXT の音源指定。SMF タイトルが無いときはタイトル推測より優先 */
		const int side = VstMidiGuessGsMapFromSidecar(path);
		if (side) {
			if (!titleBuf[0] || !VstMidiGuessGsMapKind(titleBuf, NULL))
				mapHint = side;
			else
				mapHint = VstMidiFoldGsMapHint(mapHint, side);
		}
	}
	if (mapHint == 7) hasXg = 1;
	int resolved = 0;
	if (hasXg) resolved = 0;
	else if (mapHint == 8) resolved = 8;
	else if (mapHint >= 9 && mapHint <= 18) resolved = mapHint;
	else if (mapHint >= 1 && mapHint <= 4) resolved = mapHint;
	else if (hasGm2 && !hasGs) resolved = 9;
	else if ((mapHint == 5 || hasGm) && !hasGs) resolved = 5;
	else if (mapHint == 6 || hasSd) resolved = 6;
	else resolved = VstMidiGsMapDropFromUsed(pairs, nPairs, cc32Max);
	out->ch32 = (gs32 || maxPort >= 1) ? 1 : 0;
	out->mapKind = (resolved == 8 || (resolved >= 1 && resolved <= 6) ||
		(resolved >= 9 && resolved <= 18)) ? resolved : (hasXg ? 7 : 0);
	out->sysMode = hasXg ? 2 : (hasGs ? 1 : 0);
	UNREFERENCED_PARAMETER(sawFf21);
	return 1;
}

extern "C" int VstMidiPeekListMarks(const wchar_t* path, VstMidiListPeek* out)
{
	if (!out) return 0;
	out->ch32 = 0;
	out->mapKind = 0;
	out->sysMode = 0;
	if (!path || !path[0]) return 0;
	HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL,
		OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, NULL);
	if (f == INVALID_HANDLE_VALUE) return 0;
	DWORD size = GetFileSize(f, NULL), got = 0;
	if (size < 14 || size > 16 * 1024 * 1024) { CloseHandle(f); return 0; }
	BYTE* data = new BYTE[size];
	if (!ReadFile(f, data, size, &got, NULL) || got != size) {
		CloseHandle(f); delete[] data; return 0;
	}
	CloseHandle(f);
	const int ok = SmfBytesPeekListMarks(data, size, path, out);
	delete[] data;
	return ok;
}

extern "C" int ScStaffScorePreviewOut(void);

static int PickGsXgDll(const wchar_t* midPath, wchar_t* out, int outN)
{
	if (!out || outN <= 0) return 0;
	out[0] = 0;
	/* 譜面の音源コンボ。曲ファイルの自動判定より優先。未接続は下の通常選択。 */
	if (midPath && wcsstr(midPath, L"ogg_sasami_score")) {
		const int route = ScStaffScorePreviewOut();
		if (route == 4) return 0; /* MIDI Mapper */
		if (route == 1 || route == 2) {
			const wchar_t* forced = (route == 1) ? savedata.vstMultiDll : savedata.vstExtraPath;
			if (!PathLooksLikePlugin(forced)) return 0;
			SafeCopy(out, outN, forced);
			return 1;
		}
	}
	const int wantXg = (midPath && midPath[0] && SmfFileHasXgReset(midPath)) ? 1 : 0;
	const wchar_t* gs = savedata.vstMultiDll;
	const wchar_t* xg = savedata.vstExtraPath;
	const wchar_t* pick = NULL;
#ifdef KBSASAMI_HOST_BUILD
	/* kbsasami 専用ホストは指定された側だけ。GS が無い曲を XG DLL へ落とさない。 */
	if (wantXg) {
		if (PathLooksLikePlugin(xg)) pick = xg;
	} else {
		if (PathLooksLikePlugin(gs)) pick = gs;
	}
#else
	if (wantXg) {
		if (PathLooksLikePlugin(xg)) pick = xg;
		else if (PathLooksLikePlugin(gs)) pick = gs;
	} else {
		if (PathLooksLikePlugin(gs)) pick = gs;
		else if (PathLooksLikePlugin(xg)) pick = xg;
	}
#endif
	if (!pick) return 0;
	SafeCopy(out, outN, pick);
	return 1;
}

static int MidiStatusRank(DWORD msg)
{
	const BYTE st = (BYTE)(msg & 0xff);
	if (st == 0xff) return 0;
	if (st == 0xf0 || st == 0xf7) return 5; // SysEx before channel voice
	const BYTE type = st & 0xf0;
	if (type == 0xb0) {
		const BYTE cc = (BYTE)((msg >> 8) & 0x7f);
		if (cc == 0) return 10;
		if (cc == 32) return 11;
		return 20;
	}
	if (type == 0xc0) return 30;
	if (type == 0xe0) return 40;
	if (type == 0xd0) return 45;
	if (type == 0x80) return 50;
	if (type == 0x90) {
		const BYTE vel = (BYTE)((msg >> 16) & 0x7f);
		return vel ? 60 : 50;
	}
	return 70;
}

static int MidiCmp(const void* aa, const void* bb)
{
	const MidiItem* a = (const MidiItem*)aa;
	const MidiItem* b = (const MidiItem*)bb;
	if (a->tick < b->tick) return -1;
	if (a->tick > b->tick) return 1;
	/* Setup (tempo / sysex / CC / PC / bend) before notes at the same tick.
	 * Do not pull note-off ahead of note-on: a zero-length 9x/9x-vel0 pair
	 * then becomes off-then-on, the off kills the previous key, and the new
	 * on never sees its off — voices hang one by one on busy SMFs. */
	const int ga = (MidiStatusRank(a->msg) < 50) ? 0 : 1;
	const int gb = (MidiStatusRank(b->msg) < 50) ? 0 : 1;
	if (ga < gb) return -1;
	if (ga > gb) return 1;
	if (a->seq < b->seq) return -1;
	if (a->seq > b->seq) return 1;
	return 0;
}

static void RxListenInit();
static void RxChReset();

static int LoadSmf(const wchar_t* path)
{
	HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL,
		OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, NULL);
	if (f == INVALID_HANDLE_VALUE) return -1;
	DWORD size = GetFileSize(f, NULL), got = 0;
	if (size < 14 || size > 256 * 1024 * 1024) { CloseHandle(f); return -2; }
	BYTE* data = new BYTE[size];
	if (!ReadFile(f, data, size, &got, NULL) || got != size) {
		CloseHandle(f); delete[] data; return -3;
	}
	CloseHandle(f);
	const BYTE* smf = data;
	DWORD smfSize = size;
	if (size >= 20 && memcmp(data, "RIFF", 4) == 0 && memcmp(data + 8, "RMID", 4) == 0) {
		DWORD off = 12;
		while (off + 8 <= size) {
			const DWORD cksz = (DWORD)data[off + 4] | ((DWORD)data[off + 5] << 8)
				| ((DWORD)data[off + 6] << 16) | ((DWORD)data[off + 7] << 24);
			if (memcmp(data + off, "data", 4) == 0) {
				if (off + 8 > size) break;
				smf = data + off + 8;
				smfSize = cksz;
				if (smf + smfSize > data + size)
					smfSize = (DWORD)(data + size - smf);
				break;
			}
			const DWORD step = 8 + ((cksz + 1) & ~1u);
			if (step < 8 || off + step < off) break;
			off += step;
		}
	}
	if (smfSize < 14 || memcmp(smf, "MThd", 4) || ReadBE(smf + 4, 4) < 6) {
		delete[] data; return -4;
	}
	const int tracks = (int)ReadBE(smf + 10, 2);
	const int division = (int)ReadBE(smf + 12, 2);
	if (division <= 0 || (division & 0x8000)) { delete[] data; return -5; }
	MidiItem* ev = new MidiItem[MAX_MIDI_EVENTS];
	BYTE* sxData = new BYTE[size + 8 + 128];
	int sxUsed = 0;
	const int sxCap = (int)size + 8 + 128;
	int count = 0;
	int maxPort = 0;
	int sawFf21 = 0;
	int gs32 = 0;
	unsigned __int64 maxTick = 0;
	wchar_t metaTitle[280];
	metaTitle[0] = 0;
	int hasXg = 0;
	int mapHint = 0;
	const BYTE* p = smf + 8 + ReadBE(smf + 4, 4);
	const BYTE* fileEnd = smf + smfSize;
	for (int tr = 0; tr < tracks && p + 8 <= fileEnd; ++tr) {
		if (memcmp(p, "MTrk", 4)) break;
		DWORD len = ReadBE(p + 4, 4);
		const BYTE* q = p + 8;
		const BYTE* end = q + len <= fileEnd ? q + len : fileEnd;
		unsigned __int64 tick = 0;
		BYTE running = 0;
		int curPort = 0;
		while (q < end && count < MAX_MIDI_EVENTS) {
			unsigned delta = 0;
			if (!ReadVar(q, end, delta)) break;
			tick += delta;
			if (q >= end) break;
			BYTE st = *q;
			if (st & 0x80) { ++q; if (st < 0xf0) running = st; }
			else if (running) st = running;
			else break;
			if (st == 0xff) {
				if (q >= end) break;
				BYTE type = *q++;
				unsigned ml = 0;
				if (!ReadVar(q, end, ml) || q + ml > end) break;
				if (type == 0x51 && ml == 3) {
					ev[count].tick = tick;
					ev[count].sample = 0;
					ev[count].msg = 0xff;
					ev[count].aux = ReadBE(q, 3);
					ev[count].port = curPort;
					ev[count].sysexOff = -1;
					ev[count].seq = count;
					++count;
				} else if (type == 0x06 && ml > 0) {
					char tmp[64];
					unsigned n = ml;
					if (n > 63) n = 63;
					memcpy(tmp, q, n);
					tmp[n] = 0;
					int mark = 0;
					if (_stricmp(tmp, "loopStart") == 0) mark = -2;
					else if (_stricmp(tmp, "loopEnd") == 0) mark = -3;
					if (mark && count < MAX_MIDI_EVENTS) {
						ev[count].tick = tick;
						ev[count].sample = 0;
						ev[count].msg = 0xff;
						ev[count].aux = 0;
						ev[count].port = curPort;
						ev[count].sysexOff = mark;
						ev[count].seq = count;
						++count;
					}
				} else if (type == 0x21 && ml >= 1) {
					// RP-019 MIDI Port Prefix — port A/B/C for 16/32/48ch modules.
					curPort = (int)q[0];
					if (curPort < 0) curPort = 0;
					if (curPort > 2) curPort = 2;
					sawFf21 = 1;
					if (curPort > maxPort) maxPort = curPort;
				} else if ((type == 0x01 || type == 0x02 || type == 0x03) && ml > 0) {
					char tmp[256];
					unsigned n = ml;
					if (n > 255) n = 255;
					memcpy(tmp, q, n);
					tmp[n] = 0;
					wchar_t w[256];
					w[0] = 0;
					if (!MultiByteToWideChar(932, 0, tmp, -1, w, 256))
						MultiByteToWideChar(CP_ACP, 0, tmp, -1, w, 256);
					w[255] = 0;
					if (w[0]) {
						mapHint = VstMidiFoldGsMapHint(mapHint, VstMidiGuessGsMapKind(w, NULL));
						int junk = 1;
						for (const wchar_t* p = w; *p; ++p) {
							const wchar_t c = *p;
							if (c == L' ' || c == L'\t' || c == L'\r' || c == L'\n') continue;
							if (c != L'?' && c != L'*' && c != L'.' && c != L'-' && c != L'_' && c != L'!') {
								junk = 0;
								break;
							}
						}
						if (!junk && (wcsstr(w, L"GM版") || wcscmp(w, L"GM曲") == 0))
							junk = 1;
						if (!junk && (type == 0x03 || !metaTitle[0])) {
							if (!metaTitle[0] || type == 0x03)
								wcsncpy_s(metaTitle, w, _TRUNCATE);
						}
					}
				}
				q += ml;
			} else if (st == 0xf0 || st == 0xf7) {
				unsigned sl = 0;
				if (!ReadVar(q, end, sl) || q + sl > end) break;
				// Rebuild a full dump (F0 + payload). F7 escape is raw payload.
				const int need = (st == 0xf0) ? (1 + (int)sl) : (int)sl;
				if (need > 0 && sxUsed + need <= sxCap) {
					const int off = sxUsed;
					if (st == 0xf0) sxData[sxUsed++] = 0xf0;
					memcpy(sxData + sxUsed, q, sl);
					sxUsed += (int)sl;
					ev[count].tick = tick;
					ev[count].sample = 0;
					ev[count].msg = 0xf0;
					ev[count].aux = (DWORD)need;
					ev[count].port = curPort;
					ev[count].sysexOff = off;
					ev[count].seq = count;
					++count;
					if (need >= 6) {
						const BYTE* sx = sxData + off;
						if (VstMidiSysexIsXgOn(sx, need)) hasXg = 1;
						if (VstMidiSysexIsMt32(sx, need)) {
							mapHint = VstMidiFoldGsMapHint(mapHint, 8);
							/* VST へはそのまま渡す。マップ判定だけ LA にする。 */
						} else if (VstMidiSysexMarksGs32(sx, need)) {
							gs32 = 1;
						}
					}
				}
				q += sl;
			} else if (st >= 0xf1 && st <= 0xfe) {
				/* システムコモン / リアルタイム。バイト数を合わせて VST へ渡す。 */
				int extra = 0;
				if (st == 0xf2) extra = 2;
				else if (st == 0xf1 || st == 0xf3) extra = 1;
				if (q + extra > end) break;
				BYTE d1 = extra ? q[0] : 0;
				BYTE d2 = extra > 1 ? q[1] : 0;
				q += extra;
				ev[count].tick = tick;
				ev[count].sample = 0;
				ev[count].msg = st | ((DWORD)d1 << 8) | ((DWORD)d2 << 16);
				ev[count].aux = 0;
				ev[count].port = curPort;
				ev[count].sysexOff = -1;
				ev[count].seq = count;
				++count;
			} else {
				const int kind = st & 0xf0;
				const int need = (kind == 0xc0 || kind == 0xd0) ? 1 : 2;
				if (q + need > end) break;
				BYTE d1 = q[0], d2 = need == 2 ? q[1] : 0;
				q += need;
				if (kind >= 0x80 && kind <= 0xe0) {
					ev[count].tick = tick;
					ev[count].sample = 0;
					ev[count].msg = st | ((DWORD)d1 << 8) | ((DWORD)d2 << 16);
					ev[count].aux = 0;
					ev[count].port = curPort;
					ev[count].sysexOff = -1;
					ev[count].seq = count;
					++count;
				}
			}
		}
		if (tick > maxTick) maxTick = tick;
		p = end;
	}
	if (!count) {
		delete[] ev; delete[] data; delete[] sxData; return -6;
	}
	qsort(ev, count, sizeof(MidiItem), MidiCmp);
	unsigned __int64 lastTick = 0;
	unsigned tempo = 500000;
	__int64 sample = 0;
	unsigned __int64 rem = 0;
	const unsigned __int64 den = (unsigned __int64)division * 1000000ULL;
	for (int i = 0; i < count; ++i) {
		const unsigned __int64 dt = ev[i].tick - lastTick;
		rem += dt * (unsigned __int64)tempo * (unsigned __int64)SAMPLE_RATE;
		sample += (__int64)(rem / den);
		rem %= den;
		ev[i].sample = sample;
		lastTick = ev[i].tick;
		if ((ev[i].msg & 0xff) == 0xff && ev[i].aux) tempo = ev[i].aux;
	}
	if (maxTick > lastTick) {
		rem += (maxTick - lastTick) * (unsigned __int64)tempo * (unsigned __int64)SAMPLE_RATE;
		sample += (__int64)(rem / den);
	}
	if (!mapHint)
		mapHint = VstMidiGuessGsMapKind(metaTitle, path);
	else
		mapHint = VstMidiFoldGsMapHint(mapHint, VstMidiGuessGsMapKind(NULL, path));
	{
		/* DOC/TXT の音源指定。SMF タイトルが無いときはタイトル推測より優先 */
		const int side = VstMidiGuessGsMapFromSidecar(path);
		if (side) {
			if (!metaTitle[0] || !VstMidiGuessGsMapKind(metaTitle, NULL))
				mapHint = side;
			else
				mapHint = VstMidiFoldGsMapHint(mapHint, side);
		}
	}
	if (mapHint == 7) hasXg = 1;
	{
		BYTE msb[32];
		BYTE have[2048];
		unsigned short pairs[256];
		int nPairs = 0, hasGm = 0, hasGs = 0, hasSd = 0, hasGm2 = 0, cc32Max = 0;
		int laMsbCh = 0;
		BYTE laSeen[32];
		memset(msb, 0, sizeof(msb));
		memset(have, 0, sizeof(have));
		memset(laSeen, 0, sizeof(laSeen));
		for (int i = 0; i < count; ++i) {
			if ((ev[i].msg & 0xff) == 0xf0 && ev[i].sysexOff >= 0) {
				const int n = (int)ev[i].aux;
				if (ev[i].sysexOff + n <= sxUsed) {
					const BYTE* d = sxData + ev[i].sysexOff;
					if (VstMidiSysexIsXgOn(d, n)) hasXg = 1;
					if (VstMidiSysexIsGmOn(d, n)) {
						hasGm = 1;
						if (n >= 5 && d[4] == 0x03) hasGm2 = 1;
					}
					if (VstMidiSysexIsGsReset(d, n)) hasGs = 1;
					if (VstMidiSysexIsMt32(d, n))
						mapHint = VstMidiFoldGsMapHint(mapHint, 8);
				}
				continue;
			}
			const int st = (int)(ev[i].msg & 0xf0);
			const int ch = (int)(ev[i].msg & 0x0f);
			int idx = ev[i].port * 16 + ch;
			if (idx < 0) idx = ch;
			if (idx > 31) idx = 31;
			const int d1 = (int)((ev[i].msg >> 8) & 0x7f);
			const int d2 = (int)((ev[i].msg >> 16) & 0x7f);
			const int drum = (ch == 9) ? 1 : 0;
			if (st == 0xb0 && d1 == 0) {
				msb[idx] = (BYTE)d2;
				if (VstMidiBankMsbIsSdNative(d2)) hasSd = 1;
				if (d2 == 121) hasGm2 = 1;
				if (!drum && d2 == 127 && !laSeen[idx]) {
					laSeen[idx] = 1;
					laMsbCh++;
				}
			} else if (st == 0xb0 && d1 == 32) {
				if (!drum && d2 >= 1 && d2 <= 4 && d2 > cc32Max) cc32Max = d2;
			} else if (st == 0xc0 && !drum) {
				const int bank = (int)msb[idx];
				const int bit = bank * 128 + d1;
				if (bit >= 0 && bit < 16384) {
					const int bi = bit >> 3;
					const BYTE mask = (BYTE)(1 << (bit & 7));
					if (!(have[bi] & mask)) {
						have[bi] = (BYTE)(have[bi] | mask);
						if (nPairs < 256)
							pairs[nPairs++] = (unsigned short)((bank << 8) | d1);
					}
				}
			}
		}
		int resolved = 0;
		if (hasXg) resolved = 0;
		else if (mapHint == 8) resolved = 8;
		else if (mapHint >= 9 && mapHint <= 18) resolved = mapHint;
		else if (mapHint >= 1 && mapHint <= 4) resolved = mapHint;
		else if (hasGm2 && !hasGs) resolved = 9;
		else if ((mapHint == 5 || hasGm) && !hasGs) resolved = 5;
		else if (mapHint == 6 || hasSd) resolved = 6;
		else resolved = VstMidiGsMapDropFromUsed(pairs, nPairs, cc32Max);
		/* ささみ LA 変換は MT-32 SysEx を出さず MSB 127 を全メロディに載せる。
		   それで songLa を立て、再生開始の GS Reset のあとにもバンク 127 を出す。 */
		if (!hasXg && laMsbCh >= 8 && resolved != 8 &&
			!(resolved >= 1 && resolved <= 4))
			resolved = 8;
		g_eng.songGm = (resolved == 9) ? 2 : ((resolved == 5) ? 1 : 0);
		g_eng.songLa = (resolved == 8) ? 1 : 0;
		g_eng.gsMapLsb = (resolved >= 1 && resolved <= 4) ? resolved : 0;
	}
	/* ライブ MPU の空スタブ。ファイル名 cemu_mpu_sc88 から 88map を足すと
	   再生開始の CC32 が UART の Capital/PC とぶつかり、LAmap→88map で
	   Piano/STANDARD に戻る。マップは Open 時の SendGmGsReset 側。 */
	int liveStub = 0;
	if (path) {
		const wchar_t* base = wcsrchr(path, L'\\');
		if (!base) base = wcsrchr(path, L'/');
		base = base ? base + 1 : path;
		if (_wcsnicmp(base, L"cemu_mpu_", 9) == 0)
			liveStub = 1;
	}
	if (!liveStub && g_eng.gsMapLsb && count + 64 < MAX_MIDI_EVENTS) {
		auto isGsReset = [&](const MidiItem& e) -> int {
			if ((e.msg & 0xff) != 0xf0 || e.sysexOff < 0) return 0;
			const int n = (int)e.aux;
			if (e.sysexOff + n > sxUsed || n < 11) return 0;
			const BYTE* d = sxData + e.sysexOff;
			return VstMidiSysexIsGsReset(d, n);
		};
		auto appendMap = [&](MidiItem* dst, int w, unsigned __int64 tick, __int64 samp) -> int {
			const int lsb = g_eng.gsMapLsb;
			const int nPort = (gs32 || maxPort >= 1) ? 2 : 1;
			for (int port = 0; port < nPort && w < MAX_MIDI_EVENTS; ++port) {
				for (int ch = 0; ch < 16 && w < MAX_MIDI_EVENTS; ++ch) {
					if (ch == 9) continue;
					dst[w].tick = tick;
					dst[w].sample = samp;
					dst[w].msg = (0xb0 | ch) | (32u << 8) | ((DWORD)lsb << 16);
					dst[w].aux = 0;
					dst[w].port = port;
					dst[w].sysexOff = -1;
					dst[w].seq = w;
					++w;
				}
			}
			return w;
		};
		int anyReset = 0;
		for (int i = 0; i < count; ++i)
			if (isGsReset(ev[i])) { anyReset = 1; break; }
		MidiItem* tmp = new MidiItem[MAX_MIDI_EVENTS];
		int w = 0;
		if (!anyReset)
			w = appendMap(tmp, w, 0, 0);
		for (int i = 0; i < count && w < MAX_MIDI_EVENTS; ++i) {
			tmp[w++] = ev[i];
			if (isGsReset(ev[i]))
				w = appendMap(tmp, w, ev[i].tick, ev[i].sample);
		}
		delete[] ev;
		ev = tmp;
		count = w;
	}
	/* MT-32 / LA: SC-VA Capital Tone = Bank MSB 127. Native MT-32 streams have
	   no CC#0 — without this, PCs land in GM/GS bank 0 (all Piano 1). */
	if (!liveStub && g_eng.songLa && count + 64 < MAX_MIDI_EVENTS) {
		auto putLaBank = [&](MidiItem* dst, int w, unsigned __int64 tick, __int64 samp, int port) -> int {
			for (int ch = 0; ch < 16 && w + 2 <= MAX_MIDI_EVENTS; ++ch) {
				if (ch == 9) continue; /* keep GS rhythm kit on ch10 */
				dst[w].tick = tick; dst[w].sample = samp;
				dst[w].msg = (0xb0 | ch) | (0u << 8) | (127u << 16);
				dst[w].aux = 0; dst[w].port = port; dst[w].sysexOff = -1; dst[w].seq = w;
				++w;
				dst[w].tick = tick; dst[w].sample = samp;
				dst[w].msg = (0xb0 | ch) | (32u << 8);
				dst[w].aux = 0; dst[w].port = port; dst[w].sysexOff = -1; dst[w].seq = w;
				++w;
			}
			return w;
		};
		MidiItem* tmp = new MidiItem[MAX_MIDI_EVENTS];
		int w = putLaBank(tmp, 0, 0, 0, 0);
		if (gs32 || maxPort >= 1)
			w = putLaBank(tmp, w, 0, 0, 1);
		BYTE chBank[32];
		memset(chBank, 0xff, sizeof(chBank));
		for (int i = 0; i < count && w < MAX_MIDI_EVENTS; ++i) {
			const int st = (int)(ev[i].msg & 0xf0);
			const int ch = (int)(ev[i].msg & 0x0f);
			int idx = ev[i].port * 16 + ch;
			if (idx < 0) idx = ch;
			if (idx > 31) idx = 31;
			if (st == 0xb0 && ((ev[i].msg >> 8) & 0x7f) == 0)
				chBank[idx] = (BYTE)((ev[i].msg >> 16) & 0x7f);
			if (st == 0xc0 && ch != 9 && chBank[idx] != 127 && w + 2 < MAX_MIDI_EVENTS) {
				tmp[w].tick = ev[i].tick; tmp[w].sample = ev[i].sample;
				tmp[w].msg = (0xb0 | ch) | (0u << 8) | (127u << 16);
				tmp[w].aux = 0; tmp[w].port = ev[i].port; tmp[w].sysexOff = -1; tmp[w].seq = w;
				++w;
				tmp[w].tick = ev[i].tick; tmp[w].sample = ev[i].sample;
				tmp[w].msg = (0xb0 | ch) | (32u << 8);
				tmp[w].aux = 0; tmp[w].port = ev[i].port; tmp[w].sysexOff = -1; tmp[w].seq = w;
				++w;
				chBank[idx] = 127;
			}
			tmp[w++] = ev[i];
		}
		delete[] ev;
		ev = tmp;
		count = w;
	}
	if (!hasXg && g_eng.songGm == 0 && count + 8 < MAX_MIDI_EVENTS && sxUsed + 44 <= sxCap) {
		BYTE rhyA[11], rhyB[11];
		GsFillRhythmDt1(rhyA, 0x40);
		GsFillRhythmDt1(rhyB, 0x50);
		auto isRst = [&](const MidiItem& e) -> int {
			if ((e.msg & 0xff) != 0xf0 || e.sysexOff < 0) return 0;
			const int n = (int)e.aux;
			if (e.sysexOff + n > sxUsed || n < 11) return 0;
			const BYTE* d = sxData + e.sysexOff;
			if (VstMidiSysexIsGsReset(d, n)) return 1;
			if (GsDt1IsPortReset(d, n)) return (d[5] == 0x50) ? 2 : 3;
			return 0;
		};
		auto putRhy = [&](MidiItem* dst, int w, unsigned __int64 tick, __int64 samp, int which) -> int {
			if (w >= MAX_MIDI_EVENTS) return w;
			const BYTE* src = (which == 2) ? rhyB : rhyA;
			if (sxUsed + 11 > sxCap) return w;
			const int off = sxUsed;
			memcpy(sxData + sxUsed, src, 11);
			sxUsed += 11;
			dst[w].tick = tick;
			dst[w].sample = samp;
			dst[w].msg = 0xf0;
			dst[w].aux = 11;
			dst[w].port = (which == 2) ? 1 : 0;
			dst[w].sysexOff = off;
			dst[w].seq = w;
			return w + 1;
		};
		int any = 0;
		for (int i = 0; i < count; ++i)
			if (isRst(ev[i])) { any = 1; break; }
		const int wantB = (gs32 || maxPort >= 1) ? 1 : 0;
		MidiItem* tmp = new MidiItem[MAX_MIDI_EVENTS];
		int w = 0;
		if (!any) {
			w = putRhy(tmp, w, 0, 0, 1);
			if (wantB) w = putRhy(tmp, w, 0, 0, 2);
		}
		for (int i = 0; i < count && w < MAX_MIDI_EVENTS; ++i) {
			tmp[w++] = ev[i];
			const int k = isRst(ev[i]);
			if (k == 1) {
				w = putRhy(tmp, w, ev[i].tick, ev[i].sample, 1);
				if (wantB) w = putRhy(tmp, w, ev[i].tick, ev[i].sample, 2);
			} else if (k == 2)
				w = putRhy(tmp, w, ev[i].tick, ev[i].sample, 2);
			else if (k == 3)
				w = putRhy(tmp, w, ev[i].tick, ev[i].sample, 1);
		}
		delete[] ev;
		ev = tmp;
		count = w;
	}
	if (hasXg && count + 8 < MAX_MIDI_EVENTS) {
		auto isXg = [&](const MidiItem& e) -> int {
			if ((e.msg & 0xff) != 0xf0 || e.sysexOff < 0) return 0;
			const int n = (int)e.aux;
			if (e.sysexOff + n > sxUsed) return 0;
			return VstMidiSysexIsXgOn(sxData + e.sysexOff, n);
		};
		auto putXgDrum = [&](MidiItem* dst, int w, unsigned __int64 tick, __int64 samp, int port) -> int {
			if (w + 2 > MAX_MIDI_EVENTS) return w;
			dst[w].tick = tick; dst[w].sample = samp;
			dst[w].msg = 0xb9 | (0u << 8) | (127u << 16);
			dst[w].aux = 0; dst[w].port = port; dst[w].sysexOff = -1; dst[w].seq = w;
			++w;
			dst[w].tick = tick; dst[w].sample = samp;
			dst[w].msg = 0xb9 | (32u << 8);
			dst[w].aux = 0; dst[w].port = port; dst[w].sysexOff = -1; dst[w].seq = w;
			return w + 1;
		};
		int any = 0;
		for (int i = 0; i < count; ++i)
			if (isXg(ev[i])) { any = 1; break; }
		const int wantB = (gs32 || maxPort >= 1) ? 1 : 0;
		MidiItem* tmp = new MidiItem[MAX_MIDI_EVENTS];
		int w = 0;
		if (!any) {
			w = putXgDrum(tmp, w, 0, 0, 0);
			if (wantB) w = putXgDrum(tmp, w, 0, 0, 1);
		}
		for (int i = 0; i < count && w < MAX_MIDI_EVENTS; ++i) {
			tmp[w++] = ev[i];
			if (isXg(ev[i])) {
				w = putXgDrum(tmp, w, ev[i].tick, ev[i].sample, ev[i].port);
				if (wantB && ev[i].port == 0)
					w = putXgDrum(tmp, w, ev[i].tick, ev[i].sample, 1);
			}
		}
		delete[] ev;
		ev = tmp;
		count = w;
	}
	EnsLog(L"LoadSmf GS map lsb=%d xg=%d gm=%d la=%d title=[%s]",
		g_eng.gsMapLsb, hasXg, g_eng.songGm, g_eng.songLa, metaTitle[0] ? metaTitle : L"");
	g_eng.fileData = data;
	g_eng.fileBytes = size;
	g_eng.sysexData = sxData;
	g_eng.sysexBytes = sxUsed;
	g_eng.events = ev;
	g_eng.eventCount = count;
	g_eng.smfDiv = division;
	if (gs32 && maxPort < 1) maxPort = 1;
	g_eng.maxMidiPort = maxPort;
	g_eng.mirrorToB = (gs32 && !sawFf21) ? 1 : 0;
	RxListenInit();
	/* 最後のノートの残響を鳴らし切るための余白。クロスフェードは
	 * この余白を除いた「音の終わり」を基準にする（XfTailPadBytes）。 */
	g_eng.loopStartSample = 0;
	g_eng.loopEndSample = 0;
	{
		__int64 markS = 0, markE = 0, ccS = 0, ccE = 0;
		for (int i = 0; i < count; ++i) {
			if ((ev[i].msg & 0xff) == 0xff) {
				if (ev[i].sysexOff == -2) markS = ev[i].sample;
				if (ev[i].sysexOff == -3) markE = ev[i].sample;
			} else if ((ev[i].msg & 0xf0) == 0xb0 && ((ev[i].msg >> 8) & 0x7f) == 111) {
				const int v = (int)((ev[i].msg >> 16) & 0x7f);
				if (v == 0) ccS = ev[i].sample;
				else ccE = ev[i].sample;
			}
		}
		if (markE > markS) {
			g_eng.loopStartSample = markS;
			g_eng.loopEndSample = markE;
		} else if (ccE > ccS) {
			g_eng.loopStartSample = ccS;
			g_eng.loopEndSample = ccE;
		}
	}
	if (g_eng.loopEndSample > g_eng.loopStartSample)
		g_eng.lengthSamples = g_eng.loopEndSample;
	else
		g_eng.lengthSamples = sample + SAMPLE_RATE * VST_TAIL_PAD_SEC;
	EnsLog(L"LoadSmf events=%d maxPort=%d gs32=%d ff21=%d mirrorB=%d sysexBytes=%d (ports: %dch) loop=%lld..%lld",
		count, maxPort, gs32, sawFf21, g_eng.mirrorToB, sxUsed, (maxPort + 1) * 16,
		(long long)g_eng.loopStartSample, (long long)g_eng.loopEndSample);
	return 0;
}

enum { kVstMidiEventIsRealtime = 1 };
enum { VST_PEND_N = 2048, VST_PEND_SX = 1024, VST_SLICE = 64 };

struct VstPendBuf {
	struct {
		VstInt32 numEvents;
		VstIntPtr reserved;
		VstEvent* events[VST_PEND_N];
	} block;
	VstMidiEvent me[VST_PEND_N];
	VstMidiSysexEvent sx[VST_PEND_SX];
};
/* Must outlive processReplacing: SC-VA (and many VST2s) keep the VstEvent*
 * pointers from processEvents and read them in process. Stack arrays were
 * already gone, so note-offs vanished. A second MIDI player → virtual MIDI →
 * VST host keeps a heap buffer; we do the same here. */
static VstPendBuf g_vstPend[2][3];
static VstPendBuf g_livePend[32];
static MidiItem g_songEv[2][3][VST_PEND_N];
static BYTE g_songSx[2][3][8192];
static int g_songN[2][3];
static __int64 g_songT0[2];

static void SendVstEvents(AEffect* e, const MidiItem* ev, int count,
	__int64 blockStart, const BYTE* sxStore = 0, int frames = BLOCK_FRAMES,
	int unit = 0)
{
	if (!e || !e->dispatcher || count <= 0) return;
	if (unit < 0) unit = 0;
	if (unit > 2) unit = 2;
	VstPendBuf& p = g_vstPend[VstIoSlot()][unit];
	if (count > VST_PEND_N) count = VST_PEND_N;
	int n = 0, nsx = 0;
	const int last = frames > 0 ? frames - 1 : 0;
	for (int i = 0; i < count; ++i) {
		__int64 d = ev[i].sample - blockStart;
		const int delta = d < 0 ? 0 : (d > last ? last : (int)d);
		if ((ev[i].msg & 0xff) == 0xf0 && ev[i].sysexOff >= 0 && sxStore) {
			if (nsx >= VST_PEND_SX || n >= VST_PEND_N) continue;
			VstMidiSysexEvent& s = p.sx[nsx++];
			ZeroMemory(&s, sizeof(s));
			s.type = kVstSysExType;
			s.byteSize = sizeof(VstMidiSysexEvent);
			s.deltaFrames = delta;
			s.dumpBytes = (VstInt32)ev[i].aux;
			s.sysexDump = (char*)(sxStore + ev[i].sysexOff);
			p.block.events[n++] = (VstEvent*)&s;
			continue;
		}
		if (n >= VST_PEND_N) break;
		DWORD msg = ev[i].msg;
		if ((msg & 0xf0) == 0x90 && ((msg >> 16) & 0x7f) == 0)
			msg = (msg & ~0xf0u) | 0x80u;
		if ((msg & 0xf0) == 0x80 && ((msg >> 16) & 0x7f) == 0)
			msg |= (64u << 16);
		VstMidiEvent& m = p.me[n];
		ZeroMemory(&m, sizeof(m));
		m.type = kVstMidiType;
		m.byteSize = sizeof(VstMidiEvent);
		m.deltaFrames = delta;
		m.flags = kVstMidiEventIsRealtime;
		m.midiData[0] = (char)(msg & 0xff);
		m.midiData[1] = (char)((msg >> 8) & 0x7f);
		m.midiData[2] = (char)((msg >> 16) & 0x7f);
		p.block.events[n] = (VstEvent*)&m;
		++n;
	}
	p.block.numEvents = n;
	p.block.reserved = 0;
	if (n)
		e->dispatcher(e, effProcessEvents, 0, 0, &p.block, 0);
}

static void MapperSysex(HMIDIOUT h, const BYTE* data, DWORD bytes);
static void RenderEffect(AEffect* e, float* l, float* r, int frames);

static void SendVstSysex(AEffect* e, const BYTE* data, int len, int deltaFrames)
{
	if (!e || !e->dispatcher || !data || len < 2) return;
	VstMidiSysexEvent sx = {};
	sx.type = kVstSysExType;
	sx.byteSize = sizeof(VstMidiSysexEvent);
	sx.deltaFrames = deltaFrames;
	sx.dumpBytes = (VstInt32)len;
	sx.sysexDump = (char*)data;
	struct EventBlock {
		VstInt32 numEvents;
		VstIntPtr reserved;
		VstEvent* events[1];
	} block = {};
	block.numEvents = 1;
	block.events[0] = (VstEvent*)&sx;
	__try { e->dispatcher(e, effProcessEvents, 0, 0, &block, 0); }
	__except (EXCEPTION_EXECUTE_HANDLER) {}
}

static void SendUnitSysex(int unit, const BYTE* data, int len, int deltaFrames)
{
	if (!data || len < 2) return;
	if (unit == 0) {
		if (g_eng.effect) SendVstSysex(g_eng.effect, data, len, deltaFrames);
		if (g_eng.vst3) Vst3MidiSysex(g_eng.vst3, data, len, deltaFrames);
	} else if (unit == 1) {
		if (g_eng.effectB) SendVstSysex(g_eng.effectB, data, len, deltaFrames);
	} else if (unit == 2) {
		if (g_eng.effectC) SendVstSysex(g_eng.effectC, data, len, deltaFrames);
		if (g_eng.vst3C) Vst3MidiSysex(g_eng.vst3C, data, len, deltaFrames);
	}
}

// SC-88 32/48ch: block 40 = Port A (parts 1-16), 50 = Port B (17-32), 60 = Port C.
// Each VST instance is a 16-part module, so 50/60 must be rewritten to 40 and
// sent only to that instance. Broadcasting 40-block to B retunes Rx/rhythm and
// leaves notes hanging. Hardware SC-88 still gets the original dump.
// GS 40/50 1x 15 is USE FOR RHYTHM (0=OFF, 1=MAP1, 2=MAP2), not Rx CHANNEL
// (that is 1x 02). 1x 40 size 0C is SCALE TUNING; a fill of identical bytes is
// legal on SC-88 but some 16-part VSTs treat it as bank/PC and hang notes.
static int GsDt1UniformFill(const BYTE* d, int n)
{
	const int nd = n - 10;
	if (!d || nd < 8) return 0;
	const BYTE v = d[8];
	for (int i = 1; i < nd; ++i)
		if (d[8 + i] != v) return 0;
	return 1;
}

static int GsDt1SkipVstScaleFill(const BYTE* d, int n)
{
	if (!d || n < 18) return 0;
	if (d[0] != 0xf0 || d[1] != 0x41 || d[3] != 0x42 || d[4] != 0x12) return 0;
	const BYTE aa = d[5], bb = d[6], cc = d[7];
	if ((aa & 0xf0) != 0x40 && (aa & 0xf0) != 0x50 && (aa & 0xf0) != 0x60) return 0;
	if (bb < 0x10 || bb > 0x1f || cc != 0x40) return 0;
	return GsDt1UniformFill(d, n);
}

/* Open で System Mode Set を先に消化した。再生側で同じメッセージを
   もう一度出すと、切替がやり直されてまた無音になる。 */
static int g_sysModeConsumed[2];

// Two 16-part VSTs do not share Rx CHANNEL the way one SC-88 does. Host keeps
// the listen map. 1x 02 is sent (16-part remap: 11h–1Fh minus 10h). After 1x 15
// (USE FOR RHYTHM) the same block sends 1x 02 from that map, not a forced
// identity: extra drum parts often listen on a channel other than 10.
static BYTE g_rxCh[2][3][16];
static BYTE g_rxPort[2][3][16];
static BYTE g_rxExplicit[2][3][16];
static BYTE g_vstOn[2][3][16][128];
static BYTE g_vstHeldFlushed[2];
/* ループ折り返しの NoteOff は、次の Dispatch の先頭（Q の NoteOn と同じ
   processEvents）に載せる。ここで先に processEvents すると VST2 は
   最後の 1 回しか残さず、J が切れる前に Q が鳴る。 */
static int g_loopReleasePending[2];
/* 直近の CC0 / CC32。変動バンクを LSB 付きの 14bit にして空スロットへ
   落とす音源向けに、PC の直前だけ LSB を 0 に戻す。 */
static BYTE g_vstCc0[2][3][16];
static BYTE g_vstCc32[2][3][16];

static int GsPartXToCh(int bb)
{
	const int x = bb & 0x0f;
	if (x == 0) return 9;
	if (x <= 9) return x - 1;
	return x;
}

static void RxListenInit()
{
	const int s = VstIoSlot();
	g_vstHeldFlushed[s] = 0;
	for (int u = 0; u < 3; ++u) {
		for (int p = 0; p < 16; ++p) {
			g_rxCh[s][u][p] = (BYTE)p;
			g_rxPort[s][u][p] = (BYTE)u;
			g_rxExplicit[s][u][p] = 0;
		}
		ZeroMemory(g_vstOn[s][u], sizeof(g_vstOn[s][u]));
		ZeroMemory(g_vstCc0[s][u], sizeof(g_vstCc0[s][u]));
		ZeroMemory(g_vstCc32[s][u], sizeof(g_vstCc32[s][u]));
	}
	g_loopReleasePending[s] = 0;
}

static void RxChReset()
{
	const int s = VstIoSlot();
	g_vstHeldFlushed[s] = 0;
	for (int u = 0; u < 3; ++u) {
		for (int p = 0; p < 16; ++p) {
			g_rxCh[s][u][p] = (BYTE)p;
			g_rxPort[s][u][p] = (BYTE)u;
			g_rxExplicit[s][u][p] = 0;
		}
		ZeroMemory(g_vstOn[s][u], sizeof(g_vstOn[s][u]));
		ZeroMemory(g_vstCc0[s][u], sizeof(g_vstCc0[s][u]));
		ZeroMemory(g_vstCc32[s][u], sizeof(g_vstCc32[s][u]));
	}
	g_loopReleasePending[s] = 0;
}

static void RxListenSet(int unit, int bb, BYTE v)
{
	const int s = VstIoSlot();
	const int p = GsPartXToCh(bb);
	if (unit < 0 || unit > 2 || p < 0 || p > 15) return;
	g_rxExplicit[s][unit][p] = 1;
	if (v == 0x10) {
		g_rxCh[s][unit][p] = 16;
		return;
	}
	if (v <= 0x0f) {
		g_rxCh[s][unit][p] = v;
		g_rxPort[s][unit][p] = 0;
	} else if (v <= 0x1f) {
		g_rxCh[s][unit][p] = (BYTE)(v - 0x10);
		g_rxPort[s][unit][p] = 1;
	} else if (v <= 0x2f) {
		g_rxCh[s][unit][p] = (BYTE)(v - 0x20);
		g_rxPort[s][unit][p] = 2;
	}
}

static void RxBlockPortSet(int blk, BYTE portAB)
{
	const int unit = (blk >= 0x10) ? 1 : 0;
	const int p = GsPartXToCh(0x10 | (blk & 0x0f));
	const int s = VstIoSlot();
	if (p < 0 || p > 15) return;
	g_rxPort[s][unit][p] = portAB ? 1 : 0;
}

static int UnitHasPlug(int unit)
{
	if (unit == 0) return (g_eng.effect || g_eng.vst3) ? 1 : 0;
	if (unit == 1) return g_eng.effectB ? 1 : 0;
	return (g_eng.effectC || g_eng.vst3C) ? 1 : 0;
}

static int PushFanout(MidiItem* batch, int n, int cap, MidiItem e, int unit)
{
	const int st = (int)(e.msg & 0xf0);
	if (st < 0x80 || st > 0xe0) {
		if (n < cap) batch[n++] = e;
		return n;
	}
	const int src = (int)(e.msg & 0x0f);
	int sport = e.port;
	if (sport < 0) sport = 0;
	const int s = VstIoSlot();
	for (int p = 0; p < 16; ++p) {
		if (g_rxCh[s][unit][p] != (BYTE)src) continue;
		if (g_rxPort[s][unit][p] != (BYTE)sport) continue;
		if (n >= cap) break;
		MidiItem m = e;
		m.msg = (e.msg & ~0x0fu) | (DWORD)p;
		batch[n++] = m;
	}
	return n;
}

static int GsBuildRxDt1(BYTE* d, int unit, int bb)
{
	const int p = GsPartXToCh(bb);
	const int s = VstIoSlot();
	BYTE rv = (BYTE)p;
	if (unit >= 0 && unit <= 2 && p >= 0 && p <= 15) {
		const BYTE listen = g_rxCh[s][unit][p];
		rv = (listen >= 16) ? (BYTE)0x10 : listen;
	}
	d[0] = 0xf0; d[1] = 0x41; d[2] = 0x10; d[3] = 0x42; d[4] = 0x12;
	d[5] = 0x40; d[6] = (BYTE)bb; d[7] = 0x02;
	d[8] = rv;
	d[9] = 0; d[10] = 0xf7;
	GsFixChecksum(d, 11);
	return 11;
}

static int GsBuildRhythmFollowRx(BYTE* d, int unit, int bb, int isMap2)
{
	(void)isMap2;
	const int p = GsPartXToCh(bb);
	const int s = VstIoSlot();
	if (!d || unit < 0 || unit > 2 || p < 0 || p > 15) return 0;
	if (!g_rxExplicit[s][unit][p]) return 0;
	const BYTE listen = g_rxCh[s][unit][p];
	BYTE rv;
	if (listen >= 16) rv = 0x10;
	else if (listen == (BYTE)p) return 0;
	else rv = listen;
	d[0] = 0xf0; d[1] = 0x41; d[2] = 0x10; d[3] = 0x42; d[4] = 0x12;
	d[5] = 0x40; d[6] = (BYTE)bb; d[7] = 0x02;
	d[8] = rv;
	d[9] = 0; d[10] = 0xf7;
	GsFixChecksum(d, 11);
	return 11;
}

static int VstTrackPush(MidiItem* batch, int n, int cap, int unit, MidiItem e)
{
	const int s = VstIoSlot();
	const int st = (int)(e.msg & 0xf0);
	const int ch = (int)(e.msg & 0x0f);
	const int note = (int)((e.msg >> 8) & 0x7f);
	const int vel = (int)((e.msg >> 16) & 0x7f);
	if (unit < 0 || unit > 2) {
		if (n < cap) batch[n++] = e;
		return n;
	}
	const int retrig = (st == 0x90 && vel && g_vstOn[s][unit][ch][note]) ? 1 : 0;
	if (n + 1 + retrig > cap) return n;
	if (retrig) {
		MidiItem off = e;
		off.msg = (DWORD)(0x80 | ch) | ((DWORD)note << 8);
		batch[n++] = off;
	}
	if (st == 0x90 && vel)
		g_vstOn[s][unit][ch][note] = 1;
	else if (st == 0x80 || (st == 0x90 && vel == 0))
		g_vstOn[s][unit][ch][note] = 0;
	else if (st == 0xb0 && (note == 120 || note == 123))
		ZeroMemory(g_vstOn[s][unit][ch], 128);
	batch[n++] = e;
	return n;
}

static int VstFlushHeld(MidiItem* batch, int n, int cap, int unit, __int64 sample)
{
	const int s = VstIoSlot();
	if (unit < 0 || unit > 2) return n;
	for (int ch = 0; ch < 16; ++ch) {
		for (int note = 0; note < 128; ++note) {
			if (!g_vstOn[s][unit][ch][note]) continue;
			if (n >= cap) return n;
			MidiItem it = {};
			it.msg = (DWORD)(0x80 | ch) | ((DWORD)note << 8);
			it.sample = sample;
			it.sysexOff = -1;
			it.port = unit;
			batch[n++] = it;
			g_vstOn[s][unit][ch][note] = 0;
		}
	}
	return n;
}

static int VstPushCc123(MidiItem* batch, int n, int cap, int unit, __int64 sample)
{
	const int s = VstIoSlot();
	if (unit < 0 || unit > 2) return n;
	for (int ch = 0; ch < 16; ++ch) {
		if (n >= cap) break;
		MidiItem it = {};
		it.msg = (DWORD)(0xb0 | ch) | (123u << 8);
		it.sample = sample;
		it.sysexOff = -1;
		it.port = unit;
		batch[n++] = it;
		ZeroMemory(g_vstOn[s][unit][ch], 128);
	}
	return n;
}

static int PrepareSongSysex(const BYTE* data, int len, int smfPort,
	BYTE* out, int outMax, int* unitsOut, int* rhyBbOut)
{
	if (unitsOut) *unitsOut = 0;
	if (rhyBbOut) *rhyBbOut = -1;
	if (!data || len < 2 || !out || outMax < len) return 0;
	int units = 0;
	const BYTE* vstData = data;
	BYTE tmp[2048];
	int skipVst = GsDt1SkipVstScaleFill(data, len);
	int rhyBb = -1;

	const int gsDt1 = (len >= 11 && data[0] == 0xf0 && data[1] == 0x41 &&
		data[3] == 0x42 && data[4] == 0x12) ? 1 : 0;
	if (gsDt1) {
		const BYTE aa = data[5];
		const BYTE bb = data[6];
		const BYTE cc = data[7];
		const int partRx = (bb >= 0x10 && bb <= 0x1f && cc == 0x02 && len >= 11) ? 1 : 0;
		const int partRhy = (bb >= 0x10 && bb <= 0x1f && cc == 0x15 && len >= 11) ? 1 : 0;
		if (aa == 0x00 && bb == 0x00 && cc == 0x7f && g_sysModeConsumed[VstIoSlot()]) {
			skipVst = 1;
			units = 0;
		} else if (aa == 0x00 && bb == 0x01 && cc <= 0x1f && len >= 11) {
			RxBlockPortSet((int)cc, data[8]);
			skipVst = 1;
		} else if (aa == 0x40 && bb <= 0x01)
			units = 1 | 2 | 4;
		else if ((aa & 0xf0) == 0x40) {
			units = 1;
			if (partRx) {
				RxListenSet(0, bb, data[8]);
				BYTE rv = data[8];
				if (rv > 0x10 && rv <= 0x1f) rv = (BYTE)(rv - 0x10);
				if (rv != data[8] && len <= (int)sizeof(tmp)) {
					memcpy(tmp, data, (size_t)len);
					tmp[8] = rv;
					GsFixChecksum(tmp, len);
					vstData = tmp;
				}
			} else if (partRhy)
				rhyBb = (int)bb;
		} else if ((aa & 0xf0) == 0x50 || (aa & 0xf0) == 0x60) {
			const int u = ((aa & 0xf0) == 0x60) ? 2 : 1;
			units = 1 << u;
			if (partRhy)
				rhyBb = (int)bb;
			if (len <= (int)sizeof(tmp)) {
				memcpy(tmp, data, (size_t)len);
				tmp[5] = (BYTE)(0x40 | (aa & 0x0f));
				if (partRx && tmp[8] > 0x10 && tmp[8] <= 0x1f)
					tmp[8] = (BYTE)(tmp[8] - 0x10);
				GsFixChecksum(tmp, len);
				vstData = tmp;
			}
			if (partRx)
				RxListenSet(u, bb, data[8]);
		} else
			units = 1 | 2 | 4;
	} else if (VstMidiSysexIsGmOn(data, len) || VstMidiSysexIsGsReset(data, len) ||
		VstMidiSysexIsXgOn(data, len)) {
		units = 1 | 2 | 4;
		RxChReset();
	} else if (VstMidiSysexIsMt32(data, len)) {
		/* MT-32 DT1/display must not reach GS/SC-VA — it can mute the module
		   after Bank 127 (Capital/LA) is selected. LA map uses CC+PC only. */
		return 0;
	} else if (len >= 8 && data[1] == 0x43 && data[3] == 0x4c && data[4] == 0x09) {
		units = 2;
		if (len <= (int)sizeof(tmp)) {
			memcpy(tmp, data, (size_t)len);
			tmp[4] = 0x08;
			vstData = tmp;
		}
	} else if (len >= 8 && data[1] == 0x43 && data[3] == 0x4c && data[4] == 0x08) {
		units = 1;
	} else {
		int p = smfPort;
		if (p < 0) p = 0;
		if (p > 2) p = 2;
		units = 1 << p;
	}

	if (skipVst || !units) return 0;
	if (unitsOut) *unitsOut = units;
	if (rhyBbOut) *rhyBbOut = rhyBb;
	memcpy(out, vstData, (size_t)len);
	return len;
}

static void BroadcastSongSysex(const BYTE* data, int len, int deltaFrames, int smfPort)
{
	if (!data || len < 2) return;
	BYTE buf[2048];
	int units = 0, rhyBb = -1;
	const int n = PrepareSongSysex(data, len, smfPort, buf, (int)sizeof(buf), &units, &rhyBb);
	if (n > 0) {
		if (units & 1) SendUnitSysex(0, buf, n, deltaFrames);
		if (units & 2) SendUnitSysex(1, buf, n, deltaFrames);
		if (units & 4) SendUnitSysex(2, buf, n, deltaFrames);
		if (rhyBb >= 0) {
			const int map2 = (len >= 9 && data[8] == 0x02) ? 1 : 0;
			BYTE rx[11];
			if ((units & 1) && GsBuildRhythmFollowRx(rx, 0, rhyBb, map2))
				SendUnitSysex(0, rx, 11, deltaFrames);
			if ((units & 2) && GsBuildRhythmFollowRx(rx, 1, rhyBb, map2))
				SendUnitSysex(1, rx, 11, deltaFrames);
			if ((units & 4) && GsBuildRhythmFollowRx(rx, 2, rhyBb, map2))
				SendUnitSysex(2, rx, 11, deltaFrames);
		}
		if (VstMidiSysexIsGsReset(data, len) || GsDt1IsPortReset(data, len)) {
			BYTE rhy[11], map2[11];
			GsFillRhythmDt1(rhy, 0x40);
			GsFillRhythmDt1Map2(map2, 0x40);
			if (units & 1) {
				SendUnitSysex(0, rhy, 11, deltaFrames);
				SendUnitSysex(0, map2, 11, deltaFrames);
			}
			if (units & 2) {
				SendUnitSysex(1, rhy, 11, deltaFrames);
				SendUnitSysex(1, map2, 11, deltaFrames);
			}
			if (units & 4) {
				SendUnitSysex(2, rhy, 11, deltaFrames);
				SendUnitSysex(2, map2, 11, deltaFrames);
			}
		}
		if (VstMidiSysexIsXgOn(data, len)) {
			const DWORD msb = 0xb9 | (0u << 8) | (127u << 16);
			const DWORD lsb = 0xb9 | (32u << 8);
			MidiItem cc[2] = {};
			cc[0].msg = msb; cc[1].msg = lsb;
			if (units & 1) {
				if (g_eng.effect) SendVstEvents(g_eng.effect, cc, 2, 0);
				if (g_eng.vst3) {
					Vst3MidiShort(g_eng.vst3, msb, deltaFrames);
					Vst3MidiShort(g_eng.vst3, lsb, deltaFrames);
				}
			}
			if (units & 2 && g_eng.effectB) SendVstEvents(g_eng.effectB, cc, 2, 0);
			if (units & 4) {
				if (g_eng.effectC) SendVstEvents(g_eng.effectC, cc, 2, 0);
				if (g_eng.vst3C) {
					Vst3MidiShort(g_eng.vst3C, msb, deltaFrames);
					Vst3MidiShort(g_eng.vst3C, lsb, deltaFrames);
				}
			}
		}
	}
	if (g_eng.midiOut)
		MapperSysex(g_eng.midiOut, data, (DWORD)len);
}

static int MidiIsNoteMsg(DWORD msg)
{
	const int t = (int)(msg & 0xf0);
	return (t == 0x80 || t == 0x90) ? 1 : 0;
}

/* Only the same key needs a 1-sample gap. Spreading every note in the block
 * delayed an off past the next on of that key and made hangs worse. */
static void VstPrepareBatch(MidiItem* batch, int n, __int64 start, int frames)
{
	if (!batch || n <= 0 || frames < 1) return;
	const __int64 last = start + (frames - 1);
	__int64 hold[16][128];
	for (int ch = 0; ch < 16; ++ch)
		for (int note = 0; note < 128; ++note)
			hold[ch][note] = start - 1;
	for (int i = 0; i < n; ++i) {
		if (!MidiIsNoteMsg(batch[i].msg)) continue;
		const int ch = (int)(batch[i].msg & 15);
		const int note = (int)((batch[i].msg >> 8) & 0x7f);
		__int64 s = batch[i].sample;
		if (s <= hold[ch][note]) s = hold[ch][note] + 1;
		if (s < start) s = start;
		if (s > last) s = last;
		batch[i].sample = s;
		hold[ch][note] = s;
	}
	for (int i = 1; i < n; ++i) {
		MidiItem x = batch[i];
		int j = i;
		while (j > 0 && batch[j - 1].sample > x.sample) {
			batch[j] = batch[j - 1];
			--j;
		}
		batch[j] = x;
	}
}

static void FlushUnitShorts(AEffect* effect, Vst3Inst* vst3, MidiItem* batch,
	int& n, __int64 start, int frames, const BYTE* sxStore = 0, int unit = 0)
{
	if (!n) return;
	VstPrepareBatch(batch, n, start, frames);
	if (effect) SendVstEvents(effect, batch, n, start, sxStore, frames, unit);
	if (vst3) {
		for (int i = 0; i < n; ++i) {
			__int64 d = batch[i].sample - start;
			int offset = d < 0 ? 0 : (d >= frames ? frames - 1 : (int)d);
			if ((batch[i].msg & 0xff) == 0xf0 && batch[i].sysexOff >= 0 && sxStore) {
				Vst3MidiSysex(vst3, sxStore + batch[i].sysexOff, (int)batch[i].aux, offset);
				continue;
			}
			if ((batch[i].msg & 0xff) == 0xf0) continue;
			Vst3MidiShort(vst3, batch[i].msg, offset);
		}
	}
	n = 0;
}

enum { SONG_INJ_CAP = 8192, SONG_OV_PC = 6, SONG_OV_N = 7 };
static volatile LONG g_injW = 0;
static volatile LONG g_injR = 0;
static DWORD g_injMsg[SONG_INJ_CAP];
static BYTE g_injPort[SONG_INJ_CAP];
static int g_injOfs[SONG_INJ_CAP];
static LONGLONG g_injQpc[SONG_INJ_CAP];
enum { INJ_SX_N = 1024, INJ_SX_B = 2048 };
static BYTE g_injSx[INJ_SX_N][INJ_SX_B];
static int g_injSxLen[INJ_SX_N];
static BYTE g_injSxPort[INJ_SX_N];
static volatile LONG g_injSxW = 0;
static volatile LONG g_injSxR = 0;
static int g_liveTailFrames = 0;
static BYTE g_ovOn[3][16][SONG_OV_N];
static BYTE g_ovVal[3][16][SONG_OV_N];
static DWORD g_ovTick[3][16];

static int SongOvSlot(int cc)
{
	if (cc == 7) return 0;
	if (cc == 10) return 1;
	if (cc == 11) return 2;
	if (cc == 91) return 3;
	if (cc == 93) return 4;
	if (cc == 94) return 5;
	return -1;
}

static void SongOvClear()
{
	g_injR = g_injW;
	g_injSxR = g_injSxW;
	g_liveTailFrames = 0;
	ZeroMemory(g_ovOn, sizeof(g_ovOn));
	ZeroMemory(g_ovTick, sizeof(g_ovTick));
}

static void SongOvSet(int port, DWORD msg)
{
	if (port < 0) port = 0;
	if (port > 2) port = 2;
	const int st = (int)(msg & 0xf0);
	const int ch = (int)(msg & 0x0f);
	if (st == 0xb0) {
		const int slot = SongOvSlot((int)((msg >> 8) & 0x7f));
		if (slot < 0) return;
		g_ovOn[port][ch][slot] = 1;
		g_ovVal[port][ch][slot] = (BYTE)((msg >> 16) & 0x7f);
		g_ovTick[port][ch] = GetTickCount();
	} else if (st == 0xc0) {
		g_ovOn[port][ch][SONG_OV_PC] = 1;
		g_ovVal[port][ch][SONG_OV_PC] = (BYTE)((msg >> 8) & 0x7f);
		g_ovTick[port][ch] = GetTickCount();
	}
}

static void SongOvExpire()
{
	const DWORD now = GetTickCount();
	for (int p = 0; p < 3; ++p) {
		for (int c = 0; c < 16; ++c) {
			if (!g_ovTick[p][c]) continue;
			if (now - g_ovTick[p][c] < 2500) continue;
			memset(g_ovOn[p][c], 0, SONG_OV_N);
			g_ovTick[p][c] = 0;
		}
	}
}

static DWORD SongOverrideMsg(int port, DWORD msg)
{
	if (port < 0) port = 0;
	if (port > 2) port = 2;
	const int st = (int)(msg & 0xf0);
	const int ch = (int)(msg & 0x0f);
	if (st == 0xb0) {
		const int slot = SongOvSlot((int)((msg >> 8) & 0x7f));
		if (slot >= 0 && g_ovOn[port][ch][slot])
			return (msg & 0xFFFFu) | ((DWORD)g_ovVal[port][ch][slot] << 16);
	} else if (st == 0xc0) {
		if (g_ovOn[port][ch][SONG_OV_PC])
			return (msg & 0xFFu) | ((DWORD)g_ovVal[port][ch][SONG_OV_PC] << 8);
	}
	return msg;
}

} // namespace（無名名前空間の中で extern "C" を書いても内部リンケージのまま
  // シンボルが出ない。この2本は他モジュールから呼ばれるので外に出す）

extern "C" void VstMidiInjectShort(int portIndex0to2, DWORD shortMsg, int sampleOfs)
{
	int port = portIndex0to2;
	if (port < 0) port = 0;
	if (port > 2) port = 2;
	SongOvSet(port, shortMsg);
	/* マッパーは PCM ブロックを待たず、クリックした瞬間に短文を出す。
	 * 同じフラッシュで note on/off が潰れるのを避ける。VST へはキューする。
	 * プラグインが載っているときはマッパーへ出さない（別音源の PC が混ざる）。 */
	const int hasPlug = (g_eng.effect || g_eng.vst3 || g_eng.useEnsemble) ? 1 : 0;
	if (!hasPlug && g_eng.midiOut && (port <= 0 || !g_eng.effectB)) {
		EnterCriticalSection(&g_eng.cs);
		if (g_eng.midiOut)
			midiOutShortMsg(g_eng.midiOut, shortMsg);
		LeaveCriticalSection(&g_eng.cs);
	}
	const LONG w = g_injW;
	if ((w - g_injR) >= (SONG_INJ_CAP - 1)) {
		const int st = (int)(shortMsg & 0xf0);
		const int keep = (st == 0xb0 || st == 0xc0 || st == 0xe0
			|| st == 0x80 || (st == 0x90 && ((shortMsg >> 16) & 0x7f) == 0));
		if (!keep) return;
		const LONG r = g_injR;
		const int oi = (int)(r & (SONG_INJ_CAP - 1));
		const int ost = (int)(g_injMsg[oi] & 0xf0);
		if (ost == 0x90 && ((g_injMsg[oi] >> 16) & 0x7f) > 0)
			g_injR = r + 1;
		else
			return;
	}
	const int i = (int)(w & (SONG_INJ_CAP - 1));
	g_injMsg[i] = shortMsg;
	g_injPort[i] = (BYTE)port;
	g_injOfs[i] = sampleOfs;
	LARGE_INTEGER qpc;
	QueryPerformanceCounter(&qpc);
	g_injQpc[i] = qpc.QuadPart;
	MemoryBarrier();
	g_injW = w + 1;
	g_liveTailFrames = SAMPLE_RATE * 4;
}

extern "C" void VstMidiInjectSysex(int portIndex0to2, const unsigned char* data, int bytes)
{
	if (!data || bytes < 2 || bytes > INJ_SX_B) return;
	int port = portIndex0to2;
	if (port < 0) port = 0;
	if (port > 2) port = 2;
	const LONG w = g_injSxW;
	if ((w - g_injSxR) >= (INJ_SX_N - 1)) return;
	const int i = (int)(w & (INJ_SX_N - 1));
	memcpy(g_injSx[i], data, (size_t)bytes);
	g_injSxLen[i] = bytes;
	g_injSxPort[i] = (BYTE)port;
	MemoryBarrier();
	g_injSxW = w + 1;
	g_liveTailFrames = SAMPLE_RATE * 4;
}

extern "C" int VstMidiStealInjects(BYTE* ports, DWORD* msgs, int* sampleOfs, int maxCount)
{
	if (!ports || !msgs || maxCount < 1) return 0;
	int n = 0;
	LONG r = g_injR;
	const LONG w = g_injW;
	LARGE_INTEGER freq;
	QueryPerformanceFrequency(&freq);
	LONGLONG q0 = 0;
	int haveQ = 0;
	while (n < maxCount && r != w) {
		const int i = (int)(r & (SONG_INJ_CAP - 1));
		ports[n] = g_injPort[i];
		msgs[n] = g_injMsg[i];
		int ofs = g_injOfs[i];
		if (ofs < 0) {
			if (!haveQ) { q0 = g_injQpc[i]; haveQ = 1; }
			if (freq.QuadPart > 0)
				ofs = (int)((g_injQpc[i] - q0) * (LONGLONG)SAMPLE_RATE / freq.QuadPart);
			else
				ofs = 0;
		}
		if (ofs < 0) ofs = 0;
		if (sampleOfs) sampleOfs[n] = ofs;
		++n;
		++r;
	}
	g_injR = r;
	return n;
}

extern "C" int VstMidiStealSysex(BYTE* ports, BYTE* packed, int* lens, int maxMsgs, int packedCap)
{
	if (!ports || !packed || !lens || maxMsgs < 1 || packedCap < 2) return 0;
	int n = 0;
	int used = 0;
	LONG r = g_injSxR;
	const LONG w = g_injSxW;
	while (n < maxMsgs && r != w) {
		const int i = (int)(r & (INJ_SX_N - 1));
		const int nb = g_injSxLen[i];
		if (nb < 2) {
			++r;
			continue;
		}
		if (used + nb > packedCap)
			break;
		ports[n] = g_injSxPort[i];
		lens[n] = nb;
		memcpy(packed + used, g_injSx[i], (size_t)nb);
		used += nb;
		++n;
		++r;
	}
	g_injSxR = r;
	return n;
}

static INIT_ONCE g_liveScanOnce = INIT_ONCE_STATIC_INIT;
static CRITICAL_SECTION g_liveScanCs;
static volatile LONG g_liveSongRendering = 0;
static volatile LONG g_liveScanHold = 0;

static BOOL CALLBACK LiveScanCsInit(PINIT_ONCE, PVOID, PVOID*)
{
	InitializeCriticalSection(&g_liveScanCs);
	return TRUE;
}

static void LiveScanCsEnsure()
{
	InitOnceExecuteOnce(&g_liveScanOnce, LiveScanCsInit, NULL, NULL);
}

/* 1 = このブロックはプラグインを叩いてよい。スキャン側が掴んでいたら無音で返す。 */
static int LiveSongRenderEnter()
{
	LiveScanCsEnsure();
	EnterCriticalSection(&g_liveScanCs);
	if (g_liveScanHold) {
		LeaveCriticalSection(&g_liveScanCs);
		return 0;
	}
	InterlockedIncrement(&g_liveSongRendering);
	LeaveCriticalSection(&g_liveScanCs);
	return 1;
}

static void LiveSongRenderLeave()
{
	InterlockedDecrement(&g_liveSongRendering);
}

/* 無名名前空間の外。中だと extern "C" でもシンボルが出ない。 */
extern "C" int VstLiveScanTryHold(void)
{
	LiveScanCsEnsure();
	EnterCriticalSection(&g_liveScanCs);
	if (g_liveSongRendering) {
		LeaveCriticalSection(&g_liveScanCs);
		return 0;
	}
	g_liveScanHold = 1;
	LeaveCriticalSection(&g_liveScanCs);
	return 1;
}

extern "C" void VstLiveScanRelease(void)
{
	LiveScanCsEnsure();
	EnterCriticalSection(&g_liveScanCs);
	g_liveScanHold = 0;
	LeaveCriticalSection(&g_liveScanCs);
}

static void MapperShort(DWORD msg);

namespace {

static void EmitSongShort(int port, DWORD msg, __int64 start, int frames, int ofs)
{
	if (ofs < 0) ofs = 0;
	if (frames > 0 && ofs >= frames) ofs = frames - 1;
	MidiItem it = {};
	it.msg = msg;
	it.sample = start + ofs;
	it.port = port;
	it.sysexOff = -1;
	if (g_eng.useEnsemble) {
		const int ch = (int)(msg & 15);
		const int slot = g_eng.chSlot[ch];
		if (slot < 0 || slot >= g_eng.mixCount) return;
		MixSlot& ms = g_eng.mix[slot];
		MidiItem m = it;
		if (!ms.keepMidiCh)
			m.msg = (m.msg & ~0x0fu) | 0u;
		if (ms.effect) SendVstEvents(ms.effect, &m, 1, start);
		if (ms.vst3) Vst3MidiShort(ms.vst3, m.msg, ofs);
		return;
	}
	int n = 1;
	if (port <= 0) {
		if (g_eng.effect || g_eng.vst3)
			FlushUnitShorts(g_eng.effect, g_eng.vst3, &it, n, start, frames, 0, 0);
		if (g_eng.mirrorToB && g_eng.effectB) {
			int n1 = 1;
			FlushUnitShorts(g_eng.effectB, NULL, &it, n1, start, frames, 0, 1);
		}
	} else if (port == 1) {
		if (g_eng.effectB)
			FlushUnitShorts(g_eng.effectB, NULL, &it, n, start, frames, 0, 1);
	} else if (g_eng.effectC || g_eng.vst3C) {
		FlushUnitShorts(g_eng.effectC, g_eng.vst3C, &it, n, start, frames, 0, 2);
	}
}

static void FlushInjectQueue(__int64 start, int frames)
{
	SongOvExpire();
	{
		LONG r = g_injSxR;
		const LONG w = g_injSxW;
		while (r != w) {
			const int i = (int)(r & (INJ_SX_N - 1));
			MidiKeepAliveIfCcSx(0xf0);
			BroadcastSongSysex(g_injSx[i], g_injSxLen[i], 0, (int)g_injSxPort[i]);
			++r;
		}
		g_injSxR = r;
	}
	LONG r = g_injR;
	const LONG w = g_injW;
	LARGE_INTEGER freq;
	QueryPerformanceFrequency(&freq);
	LONGLONG q0 = 0;
	int haveQ = 0;
	while (r != w) {
		const int i = (int)(r & (SONG_INJ_CAP - 1));
		int ofs = g_injOfs[i];
		if (ofs < 0) {
			if (!haveQ) { q0 = g_injQpc[i]; haveQ = 1; }
			if (freq.QuadPart > 0)
				ofs = (int)((g_injQpc[i] - q0) * (LONGLONG)SAMPLE_RATE / freq.QuadPart);
			else
				ofs = 0;
		}
		if (ofs < 0) ofs = 0;
		/* Prefetch may inject with ofs spanning the whole IPC render (e.g. 16k
		 * frames) while we dispatch in BLOCK_FRAMES (512). Do NOT clamp to
		 * frames-1 — that crushed every note into ~12ms. Defer and shift. */
		if (frames > 0 && ofs >= frames) {
			for (LONG rr = r; rr != w; ++rr) {
				const int j = (int)(rr & (SONG_INJ_CAP - 1));
				if (g_injOfs[j] >= frames)
					g_injOfs[j] -= frames;
			}
			break;
		}
		MidiKeepAliveIfCcSx(g_injMsg[i]);
		EmitSongShort((int)g_injPort[i], g_injMsg[i], start, frames, ofs);
		++r;
	}
	g_injR = r;
}

static volatile LONG g_songUseLiveBinds = 0;

extern "C" void VstSongUseLiveBindsSet(int enable)
{
	InterlockedExchange(&g_songUseLiveBinds, enable ? 1 : 0);
}

extern "C" int VstSongUseLiveBinds(void)
{
	return (int)InterlockedCompareExchange(&g_songUseLiveBinds, 0, 0);
}

/* VST3 overlay MIDI/audio off the song DS callback. Groove Agent process()
   inside VstMidiRead made SC-VA underrun and left the kit silent. */
enum { VST3_QMAX = 1024 };
static SRWLOCK g_v3Lock = SRWLOCK_INIT;
static Vst3Inst* g_v3qV[VST3_QMAX];
static DWORD g_v3qM[VST3_QMAX];
static int g_v3qN;
static float g_v3MixL[BLOCK_FRAMES];
static float g_v3MixR[BLOCK_FRAMES];
static int g_v3MixN;

static void LiveVst3QPush(Vst3Inst* v, DWORD msg)
{
	if (!v) return;
	AcquireSRWLockExclusive(&g_v3Lock);
	if (g_v3qN < VST3_QMAX) {
		g_v3qV[g_v3qN] = v;
		g_v3qM[g_v3qN] = msg;
		++g_v3qN;
	}
	ReleaseSRWLockExclusive(&g_v3Lock);
}

static void LiveVst3QFlush(void)
{
	Vst3Inst* mv[VST3_QMAX];
	DWORD msgs[VST3_QMAX];
	int nm = 0;
	AcquireSRWLockExclusive(&g_v3Lock);
	nm = g_v3qN;
	if (nm > 0) {
		memcpy(mv, g_v3qV, (size_t)nm * sizeof(mv[0]));
		memcpy(msgs, g_v3qM, (size_t)nm * sizeof(msgs[0]));
		g_v3qN = 0;
	}
	ReleaseSRWLockExclusive(&g_v3Lock);
	for (int i = 0; i < nm; ++i)
		Vst3MidiShort(mv[i], msgs[i], 0);
}

static void LiveVst3MixAdd(float* L, float* R, int frames)
{
	if (!L || !R || frames <= 0) return;
	AcquireSRWLockShared(&g_v3Lock);
	const int n = (g_v3MixN < frames) ? g_v3MixN : frames;
	for (int i = 0; i < n; ++i) {
		L[i] += g_v3MixL[i];
		R[i] += g_v3MixR[i];
	}
	ReleaseSRWLockShared(&g_v3Lock);
}

extern "C" void VstLiveVst3HostPump(float* tmpL, float* tmpR, int frames)
{
	if (!tmpL || !tmpR || frames <= 0) return;
	Vst3Inst* vs[32];
	int nv = 0;
	LiveVst3QFlush();
	/* Snapshot without g_eng.cs — song holds that lock for SC-VA process. */
	for (int p = 0; p < 32; ++p)
		if (LiveEng().live[p].vst3)
			vs[nv++] = LiveEng().live[p].vst3;
	ZeroMemory(tmpL, (size_t)frames * sizeof(float));
	ZeroMemory(tmpR, (size_t)frames * sizeof(float));
	__declspec(align(32)) float tl[BLOCK_FRAMES];
	__declspec(align(32)) float tr[BLOCK_FRAMES];
	int remain = frames, pos = 0;
	while (remain > 0) {
		int n = remain;
		if (n > BLOCK_FRAMES) n = BLOCK_FRAMES;
		for (int i = 0; i < nv; ++i) {
			Vst3Process(vs[i], tl, tr, n);
			for (int s = 0; s < n; ++s) {
				tmpL[pos + s] += tl[s];
				tmpR[pos + s] += tr[s];
			}
		}
		pos += n;
		remain -= n;
	}
	int store = frames;
	if (store > BLOCK_FRAMES) store = BLOCK_FRAMES;
	AcquireSRWLockExclusive(&g_v3Lock);
	memcpy(g_v3MixL, tmpL, (size_t)store * sizeof(float));
	memcpy(g_v3MixR, tmpR, (size_t)store * sizeof(float));
	g_v3MixN = store;
	ReleaseSRWLockExclusive(&g_v3Lock);
}

static void DispatchDueEvents(__int64 start, int frames)
{
	/* VST2 keeps only the last processEvents in a processReplacing, so this
	 * callback may call it once per unit. Mid-block flush dropped note-offs. */
	enum { SONG_BATCH = 2048, SONG_SX = 65536 };
	MidiItem batch0[SONG_BATCH], batch1[SONG_BATCH], batch2[SONG_BATCH];
	BYTE sx0[SONG_SX], sx1[SONG_SX], sx2[SONG_SX];
	int n0 = 0, n1 = 0, n2 = 0;
	int u0 = 0, u1 = 0, u2 = 0;
	const __int64 end = start + frames;
	const int liveBinds = (int)InterlockedCompareExchange(&g_songUseLiveBinds, 0, 0);
	auto pushSx = [&](int unit, const BYTE* src, int srcLen, __int64 sample, int port) {
		if (!src || srcLen <= 0) return;
		MidiItem* batch = (unit == 0) ? batch0 : (unit == 1 ? batch1 : batch2);
		int* n = (unit == 0) ? &n0 : (unit == 1 ? &n1 : &n2);
		BYTE* store = (unit == 0) ? sx0 : (unit == 1 ? sx1 : sx2);
		int* used = (unit == 0) ? &u0 : (unit == 1 ? &u1 : &u2);
		if (*n >= SONG_BATCH || *used + srcLen > SONG_SX) return;
		memcpy(store + *used, src, (size_t)srcLen);
		MidiItem it = {};
		it.msg = 0xf0;
		it.aux = (DWORD)srcLen;
		it.sample = sample;
		it.port = port;
		it.sysexOff = *used;
		*used += srcLen;
		batch[(*n)++] = it;
	};
	auto pushUnit = [&](MidiItem e) {
		const int port = e.port < 0 ? 0 : e.port;
		if (port <= 0) {
			if (UnitHasPlug(0)) n0 = VstTrackPush(batch0, n0, SONG_BATCH, 0, e);
			if (g_eng.mirrorToB && UnitHasPlug(1))
				n1 = VstTrackPush(batch1, n1, SONG_BATCH, 1, e);
		} else if (port == 1) {
			if (UnitHasPlug(1)) n1 = VstTrackPush(batch1, n1, SONG_BATCH, 1, e);
		} else {
			if (UnitHasPlug(2)) n2 = VstTrackPush(batch2, n2, SONG_BATCH, 2, e);
		}
	};
	auto routeShort = [&](MidiItem e) {
		if ((e.msg & 0xff) == 0xff) return;
		if (liveBinds) {
			int port = e.port < 0 ? 0 : e.port;
			if (port > 1) port = 1;
			VstLiveMidiSongShort(port, e.msg);
			return;
		}
		if (g_eng.midiOut && (e.port <= 0 || !g_eng.effectB))
			MapperShort(e.msg);
		const int st = (int)(e.msg & 0xf0);
		const int ch = (int)(e.msg & 0x0f);
		int unit = e.port < 0 ? 0 : e.port;
		if (unit < 0) unit = 0;
		if (unit > 2) unit = 2;
		const int slot = VstIoSlot();
		if (st == 0xb0 && ch >= 0 && ch < 16) {
			const int cc = (int)((e.msg >> 8) & 0x7f);
			const int v = (int)((e.msg >> 16) & 0x7f);
			if (cc == 0) g_vstCc0[slot][unit][ch] = (BYTE)v;
			else if (cc == 32) g_vstCc32[slot][unit][ch] = (BYTE)v;
		} else if (st == 0xc0 && ch >= 0 && ch < 16) {
			/* SC-55 マップは CC32=1。変動 (CC0=1..125) をその LSB のまま
			   PC すると、LSB を 14bit バンクに畳む音源は空スロットで無音。
			   キャピタル (CC0=0) と LA/CM (126/127) はそのまま。
			   マッパーへはファイルの CC32 を出す。VST の PC 直前だけ LSB 0。 */
			const int msb = g_vstCc0[slot][unit][ch];
			const int lsb = g_vstCc32[slot][unit][ch];
			if (msb >= 1 && msb <= 125 && lsb == 1) {
				MidiItem z = e;
				z.msg = (DWORD)(0xb0 | ch) | (32u << 8);
				g_vstCc32[slot][unit][ch] = 0;
				pushUnit(z);
			}
		}
		pushUnit(e);
	};
	SongOvExpire();
	{
		LONG r = g_injSxR;
		const LONG w = g_injSxW;
		while (r != w) {
			const int i = (int)(r & (INJ_SX_N - 1));
			const BYTE* raw = g_injSx[i];
			const int rawLen = g_injSxLen[i];
			if (liveBinds) {
				int port = (int)g_injSxPort[i];
				if (port < 0) port = 0;
				if (port > 1) port = 1;
				if (raw && rawLen > 0) {
					MidiKeepAliveIfCcSx(0xf0);
					if (!(g_sysModeConsumed[VstIoSlot()] && VstMidiSysexIsGsSysMode(raw, rawLen)))
						VstLiveMidiSysex(port, raw, rawLen);
					if (VstMidiSysexIsGsReset(raw, rawLen)) {
						BYTE rhy[11], map2[11];
						GsFillRhythmDt1(rhy, 0x40);
						GsFillRhythmDt1Map2(map2, 0x40);
						VstLiveMidiSysex(port, rhy, 11);
						VstLiveMidiSysex(port, map2, 11);
					} else if (rawLen >= 11 && raw[0] == 0xf0 && raw[1] == 0x41
						&& raw[3] == 0x42 && raw[4] == 0x12
						&& raw[6] >= 0x10 && raw[6] <= 0x1f && raw[7] == 0x15
						&& raw[8] == 0x02) {
						BYTE rx[11];
						if (GsBuildRhythmFollowRx(rx, 0, (int)raw[6], 1))
							VstLiveMidiSysex(port, rx, 11);
					}
				}
			} else {
				BYTE buf[2048];
				int units = 0, rhyBb = -1;
				const int n = PrepareSongSysex(raw, rawLen, (int)g_injSxPort[i], buf,
					(int)sizeof(buf), &units, &rhyBb);
				if (n > 0) {
					MidiKeepAliveIfCcSx(0xf0);
					if (units & 1) pushSx(0, buf, n, start, (int)g_injSxPort[i]);
					if (units & 2) pushSx(1, buf, n, start, (int)g_injSxPort[i]);
					if (units & 4) pushSx(2, buf, n, start, (int)g_injSxPort[i]);
					if (rhyBb >= 0) {
						const int map2 = (rawLen >= 9 && raw[8] == 0x02) ? 1 : 0;
						BYTE rx[11];
						if ((units & 1) && GsBuildRhythmFollowRx(rx, 0, rhyBb, map2))
							pushSx(0, rx, 11, start, (int)g_injSxPort[i]);
						if ((units & 2) && GsBuildRhythmFollowRx(rx, 1, rhyBb, map2))
							pushSx(1, rx, 11, start, (int)g_injSxPort[i]);
						if ((units & 4) && GsBuildRhythmFollowRx(rx, 2, rhyBb, map2))
							pushSx(2, rx, 11, start, (int)g_injSxPort[i]);
					}
					if (VstMidiSysexIsGsReset(raw, rawLen) || GsDt1IsPortReset(raw, rawLen)) {
						BYTE rhy[11], map2[11];
						GsFillRhythmDt1(rhy, 0x40);
						GsFillRhythmDt1Map2(map2, 0x40);
						if (units & 1) {
							pushSx(0, rhy, 11, start, (int)g_injSxPort[i]);
							pushSx(0, map2, 11, start, (int)g_injSxPort[i]);
						}
						if (units & 2) {
							pushSx(1, rhy, 11, start, (int)g_injSxPort[i]);
							pushSx(1, map2, 11, start, (int)g_injSxPort[i]);
						}
						if (units & 4) {
							pushSx(2, rhy, 11, start, (int)g_injSxPort[i]);
							pushSx(2, map2, 11, start, (int)g_injSxPort[i]);
						}
					}
				}
			}
			++r;
		}
		g_injSxR = r;
	}
	{
		LONG r = g_injR;
		const LONG w = g_injW;
		LARGE_INTEGER freq;
		QueryPerformanceFrequency(&freq);
		LONGLONG q0 = 0;
		int haveQ = 0;
		while (r != w) {
			const int i = (int)(r & (SONG_INJ_CAP - 1));
			int ofs = g_injOfs[i];
			if (ofs < 0) {
				if (!haveQ) { q0 = g_injQpc[i]; haveQ = 1; }
				if (freq.QuadPart > 0)
					ofs = (int)((g_injQpc[i] - q0) * (LONGLONG)SAMPLE_RATE / freq.QuadPart);
				else
					ofs = 0;
			}
			if (ofs < 0) ofs = 0;
			/* Same as FlushInjectQueue: live MPU injects are timed across the
			 * full Host32 VstRender byte count, but we dispatch 512 frames at
			 * a time. Clamping made every note the same ~BLOCK length. */
			if (frames > 0 && ofs >= frames) {
				for (LONG rr = r; rr != w; ++rr) {
					const int j = (int)(rr & (SONG_INJ_CAP - 1));
					if (g_injOfs[j] >= frames)
						g_injOfs[j] -= frames;
				}
				break;
			}
			MidiItem it = {};
			it.msg = g_injMsg[i];
			it.sample = start + ofs;
			it.port = (int)g_injPort[i];
			it.sysexOff = -1;
			MidiKeepAliveIfCcSx(it.msg);
			routeShort(it);
			++r;
		}
		g_injR = r;
	}
	if (g_loopReleasePending[VstIoSlot()]) {
		/* Q の NoteOn より前。同じ processEvents で切ってから鳴らす。 */
		g_loopReleasePending[VstIoSlot()] = 0;
		const int slot = VstIoSlot();
		for (int unit = 0; unit < 3; ++unit) {
			for (int ch = 0; ch < 16; ++ch) {
				for (int n = 0; n < 128; ++n) {
					if (!g_vstOn[slot][unit][ch][n]) continue;
					MidiItem it = {};
					it.msg = (DWORD)(0x80 | ch) | ((DWORD)n << 8) | (64u << 16);
					it.sample = start;
					it.port = unit;
					it.sysexOff = -1;
					routeShort(it);
				}
				MidiItem cc = {};
				cc.msg = (DWORD)(0xb0 | ch) | (123u << 8);
				cc.sample = start;
				cc.port = unit;
				cc.sysexOff = -1;
				routeShort(cc);
			}
		}
	}
	while (g_eng.eventPos < g_eng.eventCount &&
		g_eng.events[g_eng.eventPos].sample < end) {
		MidiItem e = g_eng.events[g_eng.eventPos++];
		e.msg = SongOverrideMsg(e.port, e.msg);
		if ((e.msg & 0xff) == 0xff) continue;

		if ((e.msg & 0xff) == 0xf0 && e.sysexOff >= 0 && g_eng.sysexData) {
			MidiKeepAliveIfCcSx(0xf0);
			const int rawLen = (int)e.aux;
			if (e.sysexOff + rawLen > g_eng.sysexBytes) continue;
			const BYTE* raw = g_eng.sysexData + e.sysexOff;
			if (liveBinds) {
				int port = e.port < 0 ? 0 : e.port;
				if (port > 1) port = 1;
				if (!(g_sysModeConsumed[VstIoSlot()] && VstMidiSysexIsGsSysMode(raw, rawLen)))
					VstLiveMidiSysex(port, raw, rawLen);
				if (VstMidiSysexIsGsReset(raw, rawLen)) {
					BYTE rhy[11], map2[11];
					GsFillRhythmDt1(rhy, 0x40);
					GsFillRhythmDt1Map2(map2, 0x40);
					VstLiveMidiSysex(port, rhy, 11);
					VstLiveMidiSysex(port, map2, 11);
				}
				continue;
			}
			BYTE buf[2048];
			int units = 0, rhyBb = -1;
			const int n = PrepareSongSysex(raw, rawLen, e.port, buf, (int)sizeof(buf),
				&units, &rhyBb);
			if (g_eng.midiOut && !(g_sysModeConsumed[VstIoSlot()] && VstMidiSysexIsGsSysMode(raw, rawLen)))
				MapperSysex(g_eng.midiOut, raw, (DWORD)rawLen);
			if (n > 0) {
				if (units & 1) pushSx(0, buf, n, e.sample, e.port);
				if (units & 2) pushSx(1, buf, n, e.sample, e.port);
				if (units & 4) pushSx(2, buf, n, e.sample, e.port);
				if (rhyBb >= 0) {
					const int map2 = (rawLen >= 9 && raw[8] == 0x02) ? 1 : 0;
					BYTE rx[11];
					if ((units & 1) && GsBuildRhythmFollowRx(rx, 0, rhyBb, map2))
						pushSx(0, rx, 11, e.sample, e.port);
					if ((units & 2) && GsBuildRhythmFollowRx(rx, 1, rhyBb, map2))
						pushSx(1, rx, 11, e.sample, e.port);
					if ((units & 4) && GsBuildRhythmFollowRx(rx, 2, rhyBb, map2))
						pushSx(2, rx, 11, e.sample, e.port);
				}
				if (VstMidiSysexIsGsReset(raw, rawLen) || GsDt1IsPortReset(raw, rawLen)) {
					BYTE rhy[11], map2[11];
					GsFillRhythmDt1(rhy, 0x40);
					GsFillRhythmDt1Map2(map2, 0x40);
					if (units & 1) {
						pushSx(0, rhy, 11, e.sample, e.port);
						pushSx(0, map2, 11, e.sample, e.port);
					}
					if (units & 2) {
						pushSx(1, rhy, 11, e.sample, e.port);
						pushSx(1, map2, 11, e.sample, e.port);
					}
					if (units & 4) {
						pushSx(2, rhy, 11, e.sample, e.port);
						pushSx(2, map2, 11, e.sample, e.port);
					}
				}
			}
			if (VstMidiSysexIsXgOn(raw, rawLen)) {
				MidiItem cc0 = e, cc32 = e;
				cc0.msg = 0xb9 | (0u << 8) | (127u << 16);
				cc32.msg = 0xb9 | (32u << 8);
				routeShort(cc0);
				routeShort(cc32);
			}
			if (VstMidiSysexIsGmOn(raw, rawLen) || VstMidiSysexIsGsReset(raw, rawLen) ||
				VstMidiSysexIsXgOn(raw, rawLen)) {
				if (units & 1) n0 = VstPushCc123(batch0, n0, SONG_BATCH, 0, e.sample);
				if (units & 2) n1 = VstPushCc123(batch1, n1, SONG_BATCH, 1, e.sample);
				if (units & 4) n2 = VstPushCc123(batch2, n2, SONG_BATCH, 2, e.sample);
			}
			continue;
		}

		MidiKeepAliveIfCcSx(e.msg);
		routeShort(e);
	}
	if (g_eng.events && g_eng.eventCount > 0 && g_eng.eventPos >= g_eng.eventCount &&
		!g_vstHeldFlushed[VstIoSlot()] &&
		!(g_eng.loopEndSample > g_eng.loopStartSample)) {
		g_vstHeldFlushed[VstIoSlot()] = 1;
		const __int64 offAt = (end > start) ? (end - 1) : start;
		n0 = VstFlushHeld(batch0, n0, SONG_BATCH, 0, offAt);
		n1 = VstFlushHeld(batch1, n1, SONG_BATCH, 1, offAt);
		n2 = VstFlushHeld(batch2, n2, SONG_BATCH, 2, offAt);
		n0 = VstPushCc123(batch0, n0, SONG_BATCH, 0, offAt);
		n1 = VstPushCc123(batch1, n1, SONG_BATCH, 1, offAt);
		n2 = VstPushCc123(batch2, n2, SONG_BATCH, 2, offAt);
	}
	const int sl = VstIoSlot();
	g_songT0[sl] = start;
	auto stash = [&](int u, MidiItem* b, int n, BYTE* sx, int used) {
		if (n > VST_PEND_N) n = VST_PEND_N;
		g_songN[sl][u] = n;
		if (n) memcpy(g_songEv[sl][u], b, (size_t)n * sizeof(MidiItem));
		int su = used;
		if (su > 8192) su = 8192;
		if (su > 0) memcpy(g_songSx[sl][u], sx, (size_t)su);
	};
	stash(0, batch0, n0, sx0, u0);
	stash(1, batch1, n1, sx1, u1);
	stash(2, batch2, n2, sx2, u2);
}

static void VstFeedSlice(int unit, AEffect* effect, Vst3Inst* vst3,
	__int64 t0, int done, int nfr)
{
	const int sl = VstIoSlot();
	const MidiItem* src = g_songEv[sl][unit];
	const int n = g_songN[sl][unit];
	const BYTE* sx = g_songSx[sl][unit];
	const __int64 a = t0 + done;
	const __int64 b = a + nfr;
	MidiItem tmp[VST_PEND_N];
	int nt = 0;
	for (int i = 0; i < n && nt < VST_PEND_N; ++i)
		if (src[i].sample >= a && src[i].sample < b)
			tmp[nt++] = src[i];
	if (effect && nt)
		SendVstEvents(effect, tmp, nt, a, sx, nfr, unit);
	if (vst3) {
		for (int i = 0; i < nt; ++i) {
			int off = (int)(tmp[i].sample - a);
			if (off < 0) off = 0;
			if (off >= nfr) off = nfr - 1;
			if ((tmp[i].msg & 0xff) == 0xf0 && tmp[i].sysexOff >= 0) {
				Vst3MidiSysex(vst3, sx + tmp[i].sysexOff, (int)tmp[i].aux, off);
				continue;
			}
			if ((tmp[i].msg & 0xff) == 0xf0) continue;
			Vst3MidiShort(vst3, tmp[i].msg, off);
		}
	}
}

static void RenderSongUnits(int frames)
{
	ZeroMemory(g_eng.outL, frames * sizeof(float));
	ZeroMemory(g_eng.outR, frames * sizeof(float));
	/* .mpsmv with HALion etc.: mix live parts (local + KpiHost32 SHM), not GS/mapper. */
	if (InterlockedCompareExchange(&g_songUseLiveBinds, 0, 0)) {
		/* スキャンがプラグインを開閉しているあいだは描画しない。UI と process の待ちで固まる。 */
		if (!LiveSongRenderEnter())
			return;
		/* g_eng.cs is LiveEng().cs on slot 0. Holding it across process()
		   deadlocks Groove Agent when the UI takes the same lock. */
		LeaveCriticalSection(&g_eng.cs);
		VstLiveRenderMasked(g_eng.outL, g_eng.outR, frames, 3);
		EnterCriticalSection(&g_eng.cs);
		LiveSongRenderLeave();
		return;
	}
	const int sl = VstIoSlot();
	const __int64 t0 = g_songT0[sl];
	for (int u = 0; u < 3; ++u)
		VstPrepareBatch(g_songEv[sl][u], g_songN[sl][u], t0, frames);
	for (int done = 0; done < frames; ) {
		int nfr = frames - done;
		if (nfr > VST_SLICE) nfr = VST_SLICE;
		const int juicy0 = (g_sfPartN[sl][0] > 1) ? 1 : 0;
		const int juicy1 = (g_sfPartN[sl][1] > 1) ? 1 : 0;
		const int juicy2 = (g_sfPartN[sl][2] > 1) ? 1 : 0;
		if (juicy0)
			JuicyRackSlice(0, t0, done, nfr, g_eng.outL + done, g_eng.outR + done);
		else
			VstFeedSlice(0, g_eng.effect, g_eng.vst3, t0, done, nfr);
		if (!juicy1)
			VstFeedSlice(1, g_eng.effectB, NULL, t0, done, nfr);
		if (!juicy2)
			VstFeedSlice(2, g_eng.effectC, g_eng.vst3C, t0, done, nfr);
		if (!juicy0) {
			if (g_eng.vst3)
				Vst3Process(g_eng.vst3, g_eng.outL + done, g_eng.outR + done, nfr);
			else if (g_eng.effect)
				RenderEffect(g_eng.effect, g_eng.outL + done, g_eng.outR + done, nfr);
		}
		if (juicy1) {
			JuicyRackSlice(1, t0, done, nfr, g_eng.mixL, g_eng.mixR);
			for (int i = 0; i < nfr; ++i) {
				g_eng.outL[done + i] += g_eng.mixL[i];
				g_eng.outR[done + i] += g_eng.mixR[i];
			}
		} else if (g_eng.effectB) {
			RenderEffect(g_eng.effectB, g_eng.mixL, g_eng.mixR, nfr);
			for (int i = 0; i < nfr; ++i) {
				g_eng.outL[done + i] += g_eng.mixL[i];
				g_eng.outR[done + i] += g_eng.mixR[i];
			}
		}
		if (juicy2) {
			JuicyRackSlice(2, t0, done, nfr, g_eng.mixL, g_eng.mixR);
			for (int i = 0; i < nfr; ++i) {
				g_eng.outL[done + i] += g_eng.mixL[i];
				g_eng.outR[done + i] += g_eng.mixR[i];
			}
		} else if (g_eng.effectC) {
			RenderEffect(g_eng.effectC, g_eng.mixL, g_eng.mixR, nfr);
			for (int i = 0; i < nfr; ++i) {
				g_eng.outL[done + i] += g_eng.mixL[i];
				g_eng.outR[done + i] += g_eng.mixR[i];
			}
		} else if (g_eng.vst3C) {
			ZeroMemory(g_eng.mixL, nfr * sizeof(float));
			ZeroMemory(g_eng.mixR, nfr * sizeof(float));
			Vst3Process(g_eng.vst3C, g_eng.mixL, g_eng.mixR, nfr);
			for (int i = 0; i < nfr; ++i) {
				g_eng.outL[done + i] += g_eng.mixL[i];
				g_eng.outR[done + i] += g_eng.mixR[i];
			}
		}
		done += nfr;
	}
	g_songN[sl][0] = g_songN[sl][1] = g_songN[sl][2] = 0;
}

static wchar_t g_liveDllDirW[MAX_PATH];

static void LiveDllDirFromEffect(AEffect* e)
{
	const char* dirA = VstPlugDirFor(e);
	if (!dirA || !dirA[0]) return;
	wchar_t dirW[MAX_PATH];
	if (MultiByteToWideChar(CP_ACP, 0, dirA, -1, dirW, MAX_PATH) <= 0 || !dirW[0])
		return;
	if (_wcsicmp(g_liveDllDirW, dirW) == 0)
		return;
	wcsncpy_s(g_liveDllDirW, dirW, _TRUNCATE);
	SetDllDirectoryW(dirW);
	/* Do not SetCurrentDirectory here. The audio thread used to change the
	   process CWD every 512 frames; that locked the UI thread (VST3 load)
	   and came out as SC-VA underrun noise. */
}

static void RenderEffect(AEffect* e, float* l, float* r, int frames)
{
	LiveDllDirFromEffect(e);
	if (!e || !e->processReplacing || frames <= 0) {
		if (l && frames > 0) ZeroMemory(l, frames * sizeof(float));
		if (r && frames > 0) ZeroMemory(r, frames * sizeof(float));
		return;
	}
	enum { MAXB = 8 };
	if (frames > BLOCK_FRAMES) frames = BLOCK_FRAMES;
	int no = e->numOutputs;
	if (no < 1) no = 1;
	if (no > MAXB) no = MAXB;
	/* One silent buffer per bus. Aliasing every extra in/out onto g_eng.zero
	   made SC-VA mute its stereo when Groove Agent was also in the rack. */
	__declspec(align(32)) float extra[MAXB][BLOCK_FRAMES];
	ZeroMemory(extra, sizeof(extra));
	float* in[MAXB], *out[MAXB];
	for (int i = 0; i < MAXB; ++i) {
		in[i] = extra[i];
		out[i] = extra[i];
	}
	out[0] = l;
	if (no > 1) out[1] = r;
	ZeroMemory(l, frames * sizeof(float));
	ZeroMemory(r, frames * sizeof(float));
	__try { e->processReplacing(e, in, out, frames); }
	__except (EXCEPTION_EXECUTE_HANDLER) {
		ZeroMemory(l, frames * sizeof(float));
		ZeroMemory(r, frames * sizeof(float));
	}
	if (no == 1) memcpy(r, l, frames * sizeof(float));
}

static void RenderFxEffect(AEffect* e, float* l, float* r, int frames)
{
	if (!e || !e->processReplacing || frames <= 0) return;
	LiveDllDirFromEffect(e);
	memcpy(g_eng.mixL, l, frames * sizeof(float));
	memcpy(g_eng.mixR, r, frames * sizeof(float));
	float* in[32], *out[32];
	for (int i = 0; i < 32; ++i) {
		in[i] = g_eng.zero;
		out[i] = g_eng.zero;
	}
	in[0] = g_eng.mixL;
	in[1] = g_eng.mixR;
	out[0] = l;
	out[1] = r;
	ZeroMemory(g_eng.zero, frames * sizeof(float));
	__try { e->processReplacing(e, in, out, frames); }
	__except (EXCEPTION_EXECUTE_HANDLER) {
		memcpy(l, g_eng.mixL, frames * sizeof(float));
		memcpy(r, g_eng.mixR, frames * sizeof(float));
	}
	if (e->numOutputs == 1) memcpy(r, l, frames * sizeof(float));
}

static int LoadVst2(const wchar_t* path, HMODULE& module, AEffect*& effect)
{
	wchar_t loadPath[VST_PATH_CHARS];
	SafeCopy(loadPath, VST_PATH_CHARS, path);
	if (PathIsSoundFont(loadPath)) {
		module = NULL;
		effect = Sf2Vst2Open(loadPath, HostCallback);
		if (!effect || effect->magic != kEffectMagic || !effect->dispatcher ||
			!effect->processReplacing) {
			EnsLog(L"LoadVst2 FAIL sf2 path=%s", loadPath);
			if (effect && effect->dispatcher)
				__try { effect->dispatcher(effect, effClose, 0, 0, NULL, 0); }
				__except (EXCEPTION_EXECUTE_HANDLER) {}
			effect = NULL;
			return 0;
		}
		VstPlugDirSet(loadPath);
		VstPlugDirBind(effect);
		DWORD seh = 0;
		__try {
			effect->dispatcher(effect, effOpen, 0, 0, NULL, 0);
			effect->dispatcher(effect, effSetSampleRate, 0, 0, NULL, (float)SAMPLE_RATE);
			effect->dispatcher(effect, effSetBlockSize, 0, BLOCK_FRAMES, NULL, 0);
			if (effect->numOutputs > 0)
				effect->dispatcher(effect, effConnectOutput, 0, 1, NULL, 0);
			if (effect->numOutputs > 1)
				effect->dispatcher(effect, effConnectOutput, 1, 1, NULL, 0);
			effect->dispatcher(effect, effMainsChanged, 0, 1, NULL, 0);
			effect->dispatcher(effect, effStartProcess, 0, 0, NULL, 0);
		}
		__except (seh = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) {
			EnsLog(L"LoadVst2 FAIL sf2 init seh=0x%08X path=%s", seh, loadPath);
			VstPlugDirUnbind(effect);
			effect = NULL;
			return 0;
		}
		EnsLog(L"LoadVst2 OK sf2 path=%s ins=%d outs=%d flags=0x%X uid=0x%08X",
			loadPath, effect->numInputs, effect->numOutputs, (unsigned)effect->flags,
			(unsigned)effect->uniqueID);
		return 1;
	}
	// SC-VA.dll is a 3KB stub: DllMain LoadLibrary's SOUND Canvas VA.bin from
	// HKLM\SOFTWARE\Roland Cloud\SOUND Canvas VA, then R2RPluginMain. The .bin
	// and SCCore live in C:\Roland VS\64 (x64) / C:\Roland VS (x86). Loading
	// the VST3-folder copy without that engine dir on the search path yields
	// a valid AEffect* that stays silent.
	SafeCopy(loadPath, VST_PATH_CHARS, path);
	if (PathLooksLikeScVa(path)) {
		wchar_t resolved[VST_PATH_CHARS];
		if (ResolveRolandScVaPath(path, resolved, VST_PATH_CHARS, HostArch()) &&
			resolved[0])
			SafeCopy(loadPath, VST_PATH_CHARS, resolved);
	}
	wchar_t plugDir[VST_PATH_CHARS];
	SafeCopy(plugDir, VST_PATH_CHARS, loadPath);
	wchar_t* slash = wcsrchr(plugDir, L'\\');
	if (slash) *slash = 0; else plugDir[0] = 0;
	ScVaPrepareLoadDir(loadPath, plugDir, VST_PATH_CHARS);
	wchar_t oldCurDir[MAX_PATH] = {};
	GetCurrentDirectoryW(MAX_PATH, oldCurDir);
	// Two different lookups have to succeed: LoadLibrary of the .bin / SCCore
	// (DLL search path) and any relative file during init (current directory).
	wchar_t savedDllDir[MAX_PATH] = {};
	GetDllDirectoryW(MAX_PATH, savedDllDir);
	if (plugDir[0]) {
		SetDllDirectoryW(plugDir);
		SetCurrentDirectoryW(plugDir);
	}

	module = LoadLibraryExW(loadPath, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
	if (!module) {
		EnsLog(L"LoadVst2 FAIL LoadLibrary err=%lu path=%s",
			GetLastError(), loadPath);
		if (oldCurDir[0]) SetCurrentDirectoryW(oldCurDir);
		SetDllDirectoryW(savedDllDir[0] ? savedDllDir : NULL);
		return 0;
	}
	VSTPluginMainProc proc = (VSTPluginMainProc)GetProcAddress(module, "VSTPluginMain");
	if (!proc) proc = (VSTPluginMainProc)GetProcAddress(module, "main");
	if (!proc) {
		EnsLog(L"LoadVst2 FAIL no VSTPluginMain path=%s", loadPath);
		FreeLibrary(module); module = NULL;
		if (oldCurDir[0]) SetCurrentDirectoryW(oldCurDir);
		SetDllDirectoryW(savedDllDir[0] ? savedDllDir : NULL);
		return 0;
	}
	DWORD seh = 0;
	{
		wchar_t bindAs[VST_PATH_CHARS];
		if (plugDir[0]) JoinPath(bindAs, plugDir, L"SOUND Canvas VA.dll");
		else SafeCopy(bindAs, VST_PATH_CHARS, loadPath);
		VstPlugDirSet(bindAs);
	}
	{
		wchar_t sfEarly[VST_PATH_CHARS];
		if (ResolveSoundFontForPlugin(loadPath, sfEarly, VST_PATH_CHARS))
			SetEnvironmentVariableW(L"JUICY_SOUNDFONT_PATH", sfEarly);
	}
	__try { effect = proc(HostCallback); }
	__except (seh = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { effect = NULL; }
	if (!effect || effect->magic != kEffectMagic || !effect->dispatcher ||
		!effect->processReplacing) {
		EnsLog(L"LoadVst2 FAIL entry effect=%p seh=0x%08X path=%s",
			(void*)effect, seh, loadPath);
		if (effect && effect->dispatcher)
			__try { effect->dispatcher(effect, effClose, 0, 0, NULL, 0); }
			__except (EXCEPTION_EXECUTE_HANDLER) {}
		FreeLibrary(module); module = NULL; effect = NULL;
		if (oldCurDir[0]) SetCurrentDirectoryW(oldCurDir);
		SetDllDirectoryW(savedDllDir[0] ? savedDllDir : NULL);
		return 0;
	}
	// Bound before effOpen: that is where an instrument reads its tone data.
	VstPlugDirBind(effect);
	__try {
		effect->dispatcher(effect, effOpen, 0, 0, NULL, 0);
		effect->dispatcher(effect, effSetSampleRate, 0, 0, NULL, (float)SAMPLE_RATE);
		effect->dispatcher(effect, effSetBlockSize, 0, BLOCK_FRAMES, NULL, 0);
		if (effect->numOutputs > 0)
			effect->dispatcher(effect, effConnectOutput, 0, 1, NULL, 0);
		if (effect->numOutputs > 1)
			effect->dispatcher(effect, effConnectOutput, 1, 1, NULL, 0);
		effect->dispatcher(effect, effMainsChanged, 0, 1, NULL, 0);
		effect->dispatcher(effect, effStartProcess, 0, 0, NULL, 0);
	}
	__except (seh = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) {
		EnsLog(L"LoadVst2 FAIL init seh=0x%08X path=%s", seh, loadPath);
		VstPlugDirUnbind(effect);
		FreeLibrary(module); module = NULL; effect = NULL;
		if (oldCurDir[0]) SetCurrentDirectoryW(oldCurDir);
		SetDllDirectoryW(savedDllDir[0] ? savedDllDir : NULL);
		return 0;
	}
	// Keep this plug's folder on the DLL search path. SC-VA delay-loads
	// SCCore; CloseEffect must not clear it while any live instance remains.
	EnsLog(L"LoadVst2 OK path=%s ins=%d outs=%d flags=0x%X uid=0x%08X",
		loadPath, effect->numInputs, effect->numOutputs, (unsigned)effect->flags,
		(unsigned)effect->uniqueID);
	TryBindSoundFont(loadPath, effect);
	if (oldCurDir[0]) SetCurrentDirectoryW(oldCurDir);
	return 1;
}

static volatile LONG g_liveAbandonPlugins = 0;
/* 1 = a plug-in DLL was left mapped on purpose (effClose / terminate hang).
   Its DLL_PROCESS_DETACH would still run inside ExitProcess. */
static volatile LONG g_liveLeftMapped = 0;
extern "C" void VstLiveAbandonHostPlugins(int on)
{
	InterlockedExchange(&g_liveAbandonPlugins, on ? 1 : 0);
}

extern "C" int VstLiveLeftPluginsMapped(void)
{
	return (int)InterlockedCompareExchange(&g_liveLeftMapped, 0, 0);
}

static int LiveAbandonNow(void)
{
	/* App exit used to skip effClose / terminate and leave the DLL mapped.
	   ExitProcess then hung in DLL_PROCESS_DETACH. Abandon only when the
	   audio thread is still inside process() and a real close would deadlock. */
	if (InterlockedCompareExchange(&g_liveAbandonPlugins, 0, 0))
		return 1;
	return 0;
}

static void CloseEffect(HMODULE& module, AEffect*& effect)
{
	// SOUND Canvas VA's effClose / FreeLibrary can never return. Groove Agent
	// terminate hangs the same way. On app exit, drop the pointers and let
	// ExitProcess unmap the DLLs so DoModal can return.
	if (LiveAbandonNow()) {
		if (effect || module)
			InterlockedExchange(&g_liveLeftMapped, 1);
		effect = NULL;
		module = NULL;
		return;
	}
	if (effect && effect->dispatcher) {
		__try {
			effect->dispatcher(effect, effStopProcess, 0, 0, NULL, 0);
			effect->dispatcher(effect, effMainsChanged, 0, 0, NULL, 0);
			effect->dispatcher(effect, effClose, 0, 0, NULL, 0);
		} __except (EXCEPTION_EXECUTE_HANDLER) {}
	}
	VstPlugDirUnbind(effect);
	effect = NULL;
	if (module) FreeLibrary(module);
	module = NULL;
	// Do not SetDllDirectoryW(NULL) here. SC-VA delay-loads SCCore from its
	// folder; clearing the search path while another live instance is still
	// open leaves that instance silent until the host is closed and reopened.
}

static int ContainsI(const wchar_t* text, const wchar_t* needle)
{
	if (!text || !needle || !*needle) return 0;
	const size_t n = wcslen(needle);
	for (; *text; ++text)
		if (_wcsnicmp(text, needle, n) == 0) return 1;
	return 0;
}

static int PathLooksLikeSfPlayer(const wchar_t* path)
{
	if (!path || !path[0] || PathIsSoundFont(path)) return 0;
	return (ContainsI(path, L"juicy") || ContainsI(path, L"sfplugin")
		|| ContainsI(path, L"fluidsynth")) ? 1 : 0;
}

static int FileExistsW(const wchar_t* path)
{
	if (!path || !path[0]) return 0;
	const DWORD a = GetFileAttributesW(path);
	return (a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY)) ? 1 : 0;
}

static int FindCompanionSoundFont(const wchar_t* pluginPath, wchar_t* out, int outN)
{
	if (!pluginPath || !out || outN <= 0) return 0;
	out[0] = 0;
	wchar_t dir[VST_PATH_CHARS];
	SafeCopy(dir, VST_PATH_CHARS, pluginPath);
	wchar_t* slash = wcsrchr(dir, L'\\');
	if (slash) *slash = 0;
	else return 0;
	static const wchar_t* prefer[] = {
		L"SGM-V2.01.sf2", L"SGM-V2.sf2", L"SGM_V2.01.sf2", L"FluidR3_GM.sf2"
	};
	for (int i = 0; i < (int)(sizeof(prefer) / sizeof(prefer[0])); ++i) {
		wchar_t cand[VST_PATH_CHARS];
		JoinPath(cand, dir, prefer[i]);
		if (FileExistsW(cand)) { SafeCopy(out, outN, cand); return 1; }
	}
	wchar_t glob[VST_PATH_CHARS];
	JoinPath(glob, dir, L"*.sf2");
	WIN32_FIND_DATAW fd = {};
	HANDLE h = FindFirstFileW(glob, &fd);
	if (h == INVALID_HANDLE_VALUE) return 0;
	int ok = 0;
	do {
		if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
		JoinPath(out, dir, fd.cFileName);
		ok = 1;
		break;
	} while (FindNextFileW(h, &fd));
	FindClose(h);
	return ok;
}

static int SamePluginFile(const wchar_t* a, const wchar_t* b)
{
	if (!a || !b || !a[0] || !b[0]) return 0;
	if (_wcsicmp(a, b) == 0) return 1;
	const wchar_t* fa = wcsrchr(a, L'\\');
	const wchar_t* fb = wcsrchr(b, L'\\');
	fa = fa ? fa + 1 : a;
	fb = fb ? fb + 1 : b;
	return _wcsicmp(fa, fb) == 0;
}

static const wchar_t* ExplicitSoundFontForPlugin(const wchar_t* pluginPath)
{
	if (!pluginPath || !pluginPath[0]) return NULL;
	if (savedata.vstGsSoundFont[0] && savedata.vstMultiDll[0]
		&& SamePluginFile(pluginPath, savedata.vstMultiDll))
		return savedata.vstGsSoundFont;
	if (savedata.vstXgSoundFont[0] && savedata.vstExtraPath[0]
		&& SamePluginFile(pluginPath, savedata.vstExtraPath))
		return savedata.vstXgSoundFont;
	return NULL;
}

static int ResolveSoundFontForPlugin(const wchar_t* pluginPath, wchar_t* out, int outN)
{
	if (!out || outN <= 0) return 0;
	out[0] = 0;
	if (!PathLooksLikeSfPlayer(pluginPath)) return 0;
	const wchar_t* expl = ExplicitSoundFontForPlugin(pluginPath);
	if (expl && FileExistsW(expl)) { SafeCopy(out, outN, expl); return 1; }
	return FindCompanionSoundFont(pluginPath, out, outN);
}

static int XmlEscapeUtf8(char* dst, int dstN, const char* src)
{
	int o = 0;
	for (; src && *src && o + 8 < dstN; ++src) {
		const unsigned char c = (unsigned char)*src;
		const char* e = NULL;
		if (c == '&') e = "&amp;";
		else if (c == '<') e = "&lt;";
		else if (c == '>') e = "&gt;";
		else if (c == '"') e = "&quot;";
		if (e) {
			while (*e && o < dstN - 1) dst[o++] = *e++;
		} else
			dst[o++] = (char)c;
	}
	if (o < dstN) dst[o] = 0;
	return o;
}

static unsigned JuicyXmlDMagic(void)
{
	/* JUCE 6+ copyXmlToBinary。旧 "XmlD" ではない。 */
	return 0x21324356u;
}

static int JuicyIsStateMagic(unsigned m)
{
	if (m == 0x21324356u) return 1;
	const unsigned xmlD = (unsigned)'X' | ((unsigned)'m' << 8)
		| ((unsigned)'l' << 16) | ((unsigned)'D' << 24);
	return (m == xmlD) ? 1 : 0;
}

static int JuicyXmlSetPathAttr(char* xml, int cap, const char* pathEsc)
{
	if (!xml || cap < 64 || !pathEsc) return 0;
	char* sf = strstr(xml, "<soundFont");
	if (!sf) {
		char* end = strstr(xml, "</MYPLUGINSETTINGS>");
		if (!end) return 0;
		char ins[1400];
		const int nins = sprintf_s(ins, "<soundFont path=\"%s\" bookmark=\"\"/>", pathEsc);
		if (nins <= 0) return 0;
		const int tail = (int)strlen(end);
		if ((int)(end - xml) + nins + tail + 1 > cap) return 0;
		memmove(end + nins, end, (size_t)tail + 1);
		memcpy(end, ins, (size_t)nins);
		return 1;
	}
	char* p = strstr(sf, "path=\"");
	char* tagEnd = strchr(sf, '>');
	if (!p || (tagEnd && p > tagEnd)) {
		char* insAt = tagEnd ? tagEnd : sf + 10;
		if (tagEnd && tagEnd > sf && tagEnd[-1] == '/')
			insAt = tagEnd - 1;
		char ins[1300];
		const int nins = sprintf_s(ins, " path=\"%s\"", pathEsc);
		if (nins <= 0) return 0;
		const int tail = (int)strlen(insAt);
		if ((int)(insAt - xml) + nins + tail + 1 > cap) return 0;
		memmove(insAt + nins, insAt, (size_t)tail + 1);
		memcpy(insAt, ins, (size_t)nins);
		return 1;
	}
	p += 6;
	char* q = strchr(p, '"');
	if (!q) return 0;
	const int nval = (int)strlen(pathEsc);
	const int old = (int)(q - p);
	const int tail = (int)strlen(q);
	if ((int)(p - xml) + nval + tail + 1 > cap) return 0;
	if (nval != old)
		memmove(p + nval, q, (size_t)tail + 1);
	memcpy(p, pathEsc, (size_t)nval);
	return 1;
}

static int JuicyDispatchSetChunk(AEffect* e, void* blob, int bytes)
{
	if (!e || !e->dispatcher || !blob || bytes <= 0) return 0;
	/* VST2 は value=size。古い JUCE ラッパは opt（float）を size に使う。 */
	__try { e->dispatcher(e, effSetChunk, 0, bytes, blob, (float)bytes); }
	__except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
	return 1;
}

static int JuicySendXmlD(AEffect* e, const char* xml)
{
	if (!e || !xml) return 0;
	const int nxml = (int)strlen(xml);
	if (nxml <= 0) return 0;
	const int bytes = 8 + nxml + 1;
	unsigned char* blob = (unsigned char*)malloc((size_t)bytes);
	if (!blob) return 0;
	const unsigned magic = JuicyXmlDMagic();
	memcpy(blob, &magic, 4);
	const unsigned slen = (unsigned)nxml;
	memcpy(blob + 4, &slen, 4);
	memcpy(blob + 8, xml, (size_t)nxml);
	blob[8 + nxml] = 0;
	const int ok = JuicyDispatchSetChunk(e, blob, bytes);
	free(blob);
	return ok;
}

static void JuicyFillDefaultXml(char* xml, int cap, const char* pathEsc)
{
	sprintf_s(xml, (size_t)cap,
		"<MYPLUGINSETTINGS>"
		"<params bank=\"0\" preset=\"0\" attack=\"0\" decay=\"0\" "
		"sustain=\"0\" release=\"0\" filterCutOff=\"0\" filterResonance=\"0\"/>"
		"<uiState width=\"800\" height=\"600\"/>"
		"<soundFont path=\"%s\" bookmark=\"\"/>"
		"</MYPLUGINSETTINGS>", pathEsc);
}

static void JuicySetSoundFontChunk(AEffect* e, const wchar_t* sf2)
{
	if (!e || !e->dispatcher || !sf2 || !sf2[0]) return;
	char pathU8[1024] = {};
	if (!WideCharToMultiByte(CP_UTF8, 0, sf2, -1, pathU8, (int)sizeof(pathU8), NULL, NULL))
		return;
	char esc[1280] = {};
	XmlEscapeUtf8(esc, (int)sizeof(esc), pathU8);

	char xml[8192] = {};
	int have = 0;
	void* ptr = NULL;
	VstIntPtr sz = 0;
	__try { sz = e->dispatcher(e, effGetChunk, 0, 0, &ptr, 0); }
	__except (EXCEPTION_EXECUTE_HANDLER) { sz = 0; ptr = NULL; }
	if (sz > 8 && ptr) {
		unsigned magic = 0, slen = 0;
		memcpy(&magic, ptr, 4);
		memcpy(&slen, (char*)ptr + 4, 4);
		if (JuicyIsStateMagic(magic) && slen > 0 && slen < sizeof(xml) - 1
			&& (VstIntPtr)(8 + slen) <= sz) {
			memcpy(xml, (char*)ptr + 8, slen);
			xml[slen] = 0;
			have = 1;
		} else if (sz < (VstIntPtr)sizeof(xml) && ((char*)ptr)[0] == '<') {
			memcpy(xml, ptr, (size_t)sz);
			xml[sz] = 0;
			have = 1;
		}
	}
	if (!have)
		JuicyFillDefaultXml(xml, (int)sizeof(xml), esc);
	else if (!JuicyXmlSetPathAttr(xml, (int)sizeof(xml), esc))
		JuicyFillDefaultXml(xml, (int)sizeof(xml), esc);

	/* path 変化で valueTreePropertyChanged → fluid_synth_sfload。
	   同じ path だと通知されないので一度ダミーを書いてから本命。 */
	char dummy[8192];
	memcpy(dummy, xml, sizeof(dummy));
	if (JuicyXmlSetPathAttr(dummy, (int)sizeof(dummy), "."))
		JuicySendXmlD(e, dummy);
	JuicySendXmlD(e, xml);
}

static void TryBindSoundFont(const wchar_t* pluginPath, AEffect* effect)
{
	if (!effect || PathIsSoundFont(pluginPath) || !PathLooksLikeSfPlayer(pluginPath))
		return;
	wchar_t sf2[VST_PATH_CHARS];
	if (!ResolveSoundFontForPlugin(pluginPath, sf2, VST_PATH_CHARS)) {
		EnsLog(L"SF2 bind skip (no font) plugin=%s", pluginPath ? pluginPath : L"");
		return;
	}
	SetEnvironmentVariableW(L"JUICY_SOUNDFONT_PATH", sf2);
	JuicySetSoundFontChunk(effect, sf2);
	EnsLog(L"SF2 bind plugin=%s font=%s", pluginPath, sf2);
}

/* juicySF processBlock は MIDI チャンネルを無視して常に ch0 へ送る。
   DLL をパッチせず、ch ごとにインスタンスを 16（32ch なら 2 ポートで 32）作る。 */
static int JuicyInitClone(AEffect* effect)
{
	if (!effect || !effect->dispatcher) return 0;
	DWORD seh = 0;
	__try {
		effect->dispatcher(effect, effOpen, 0, 0, NULL, 0);
		effect->dispatcher(effect, effSetSampleRate, 0, 0, NULL, (float)SAMPLE_RATE);
		effect->dispatcher(effect, effSetBlockSize, 0, BLOCK_FRAMES, NULL, 0);
		if (effect->numOutputs > 0)
			effect->dispatcher(effect, effConnectOutput, 0, 1, NULL, 0);
		if (effect->numOutputs > 1)
			effect->dispatcher(effect, effConnectOutput, 1, 1, NULL, 0);
		effect->dispatcher(effect, effMainsChanged, 0, 1, NULL, 0);
		effect->dispatcher(effect, effStartProcess, 0, 0, NULL, 0);
	}
	__except (seh = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) {
		EnsLog(L"juicy clone init seh=0x%08X", seh);
		return 0;
	}
	return 1;
}

struct JuicyParm {
	AEffect* e;
	int bankI;
	int preI;
	int bank;
	int preset;
};
static JuicyParm g_jp[96];

static void JuicyParmDrop(AEffect* e)
{
	if (!e) return;
	for (int i = 0; i < 96; ++i) {
		if (g_jp[i].e == e) g_jp[i].e = NULL;
	}
}

static void JuicyCloseClone(AEffect* effect)
{
	JuicyParmDrop(effect);
	if (!effect || !effect->dispatcher) return;
	__try {
		effect->dispatcher(effect, effStopProcess, 0, 0, NULL, 0);
		effect->dispatcher(effect, effMainsChanged, 0, 0, NULL, 0);
		effect->dispatcher(effect, effClose, 0, 0, NULL, 0);
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {}
	VstPlugDirUnbind(effect);
}

static void JuicyGsRhythmCh0(BYTE* d, int on)
{
	if (!d) return;
	d[0] = 0xf0; d[1] = 0x41; d[2] = 0x10; d[3] = 0x42; d[4] = 0x12;
	d[5] = 0x40; d[6] = 0x11; d[7] = 0x15;
	d[8] = on ? 1 : 0; d[9] = 0; d[10] = 0xf7;
	GsFixChecksum(d, 11);
}

static int JuicyFindParam(AEffect* e, const char* name)
{
	if (!e || !e->dispatcher || !name || !*name) return -1;
	const int n = e->numParams;
	for (int i = 0; i < n && i < 128; ++i) {
		char nm[64] = {};
		__try { e->dispatcher(e, effGetParamName, i, 0, nm, 0); }
		__except (EXCEPTION_EXECUTE_HANDLER) { continue; }
		if (nm[0] && _stricmp(nm, name) == 0) return i;
	}
	return -1;
}

static void JuicySetIntParam(AEffect* e, int index, int lo, int hi, int val)
{
	if (!e || !e->setParameter || index < 0 || hi <= lo) return;
	if (index >= e->numParams) return;
	if (val < lo) val = lo;
	if (val > hi) val = hi;
	e->setParameter(e, index, (float)(val - lo) / (float)(hi - lo));
}

static JuicyParm* JuicyParmOf(AEffect* e)
{
	if (!e) return 0;
	int freeI = -1;
	for (int i = 0; i < 96; ++i) {
		if (g_jp[i].e == e) return &g_jp[i];
		if (!g_jp[i].e && freeI < 0) freeI = i;
	}
	if (freeI < 0) return 0;
	JuicyParm& p = g_jp[freeI];
	p.e = e;
	p.bankI = JuicyFindParam(e, "Bank");
	if (p.bankI < 0) p.bankI = JuicyFindParam(e, "bank");
	if (p.bankI < 0 && e->numParams > 0) p.bankI = 0;
	p.preI = JuicyFindParam(e, "Preset");
	if (p.preI < 0) p.preI = JuicyFindParam(e, "preset");
	if (p.preI < 0 && e->numParams > 1) p.preI = 1;
	p.bank = -9999;
	p.preset = -9999;
	return &p;
}

static void JuicySetDrumParams(AEffect* e, int bank, int preset)
{
	if (!e) return;
	if (bank < 0) bank = 0;
	if (bank > 128) bank = 128;
	JuicyParm* p = JuicyParmOf(e);
	const int bi = p ? p->bankI : JuicyFindParam(e, "Bank");
	if (!p || p->bank != bank) {
		JuicySetIntParam(e, bi, 0, 128, bank);
		if (p) p->bank = bank;
	}
	if (preset < 0) return;
	preset &= 127;
	const int pi = p ? p->preI : JuicyFindParam(e, "Preset");
	if (!p || p->preset != preset) {
		JuicySetIntParam(e, pi, 0, 127, preset);
		if (p) p->preset = preset;
	}
}

static void JuicyArmPart(AEffect* e, int drum, int bankMsb)
{
	if (!e) return;
	const int xg = (drum && bankMsb >= 127) ? 1 : 0;
	if (!xg) {
		BYTE gs[11];
		JuicyGsRhythmCh0(gs, drum);
		SendVstSysex(e, gs, 11, 0);
	}
	BYTE xgSx[9] = { 0xf0, 0x43, 0x10, 0x4c, 0x08, 0x00, 0x07,
		(BYTE)(drum ? 1 : 0), 0xf7 };
	SendVstSysex(e, xgSx, 9, 0);
	if (!drum) {
		JuicySetDrumParams(e, 0, -1);
		MidiItem cc[10] = {};
		cc[0].msg = 0xb0u | (0u << 8);
		cc[1].msg = 0xb0u | (32u << 8);
		cc[2].msg = 0xb0u | (7u << 8) | (100u << 16);
		cc[3].msg = 0xb0u | (11u << 8) | (127u << 16);
		cc[4].msg = 0xb0u | (71u << 8);
		cc[5].msg = 0xb0u | (72u << 8);
		cc[6].msg = 0xb0u | (73u << 8);
		cc[7].msg = 0xb0u | (74u << 8);
		cc[8].msg = 0xb0u | (75u << 8);
		cc[9].msg = 0xb0u | (79u << 8);
		SendVstEvents(e, cc, 10, 0);
		return;
	}
	const int bank = xg ? 127 : 128;
	JuicySetDrumParams(e, bank, 0);
	/* GS で CC0=0 を出すと Bank=128 を上書きしてキットが消える。
	   ノートは ch10。XG だけ MSB 127 を載せる。 */
	MidiItem cc[3] = {};
	int nc = 0;
	if (xg) {
		cc[nc++].msg = 0xb9u | (0u << 8) | (127u << 16);
		cc[nc++].msg = 0xb9u | (32u << 8);
	}
	cc[nc++].msg = 0xc9u;
	SendVstEvents(e, cc, nc, 0);
}

static int JuicyPartMsb(int sl, int unit, int p)
{
	if (g_sfDrumMsb[sl][unit][p]) return (int)g_sfDrumMsb[sl][unit][p];
	if (g_eng.gmResetMode == 2) return 127;
	return 128;
}

static void JuicyCloseParts(void)
{
	const int sl = VstIoSlot();
	for (int u = 0; u < 3; ++u) {
		const int n = g_sfPartN[sl][u];
		for (int p = 1; p < n && p < 16; ++p) {
			JuicyCloseClone(g_sfPart[sl][u][p]);
			g_sfPart[sl][u][p] = NULL;
		}
		g_sfPart[sl][u][0] = NULL;
		g_sfPartN[sl][u] = 0;
		ZeroMemory(g_sfDrum[sl][u], 16);
		ZeroMemory(g_sfDrumMsb[sl][u], 16);
		ZeroMemory(g_sfRun[sl][u], sizeof(g_sfRun[sl][u]));
	}
}

static void JuicySpawnParts(int unit, AEffect* primary, HMODULE mod, const wchar_t* path)
{
	const int sl = VstIoSlot();
	if (unit < 0 || unit > 2 || !primary || !mod || !PathLooksLikeSfPlayer(path))
		return;
	if (g_sfPartN[sl][unit] > 1) return;
	g_sfPart[sl][unit][0] = primary;
	g_sfPartN[sl][unit] = 1;
	for (int i = 0; i < 16; ++i) {
		g_sfDrum[sl][unit][i] = (i == 9) ? 1 : 0;
		g_sfDrumMsb[sl][unit][i] = 0;
	}
	VSTPluginMainProc proc = (VSTPluginMainProc)GetProcAddress(mod, "VSTPluginMain");
	if (!proc) proc = (VSTPluginMainProc)GetProcAddress(mod, "main");
	if (!proc) return;
	for (int p = 1; p < 16; ++p) {
		AEffect* e = NULL;
		DWORD seh = 0;
		__try { e = proc(HostCallback); }
		__except (seh = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { e = NULL; }
		if (!e || e->magic != kEffectMagic || !e->dispatcher || !e->processReplacing) {
			EnsLog(L"juicy clone %d fail seh=0x%08X", p, seh);
			continue;
		}
		VstPlugDirBind(e);
		if (!JuicyInitClone(e)) {
			JuicyCloseClone(e);
			EnsLog(L"juicy clone %d init fail", p);
			continue;
		}
		TryBindSoundFont(path, e);
		g_sfPart[sl][unit][p] = e;
	}
	if (!g_sfPart[sl][unit][9] && proc) {
		AEffect* e9 = NULL;
		DWORD seh9 = 0;
		__try { e9 = proc(HostCallback); }
		__except (seh9 = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { e9 = NULL; }
		if (e9 && e9->magic == kEffectMagic && e9->dispatcher && e9->processReplacing) {
			VstPlugDirBind(e9);
			if (JuicyInitClone(e9)) {
				TryBindSoundFont(path, e9);
				g_sfPart[sl][unit][9] = e9;
				EnsLog(L"juicy clone 9 retry ok");
			} else {
				JuicyCloseClone(e9);
				EnsLog(L"juicy clone 9 retry init fail seh=0x%08X", seh9);
			}
		} else {
			EnsLog(L"juicy clone 9 retry fail seh=0x%08X", seh9);
		}
	}
	g_sfPartN[sl][unit] = 16;
	int live = 0;
	for (int p = 0; p < 16; ++p)
		if (g_sfPart[sl][unit][p]) ++live;
	EnsLog(L"juicy rack unit=%d live=%d/16 (ch0-fixed instances, no DLL patch)",
		unit, live);
}

static void JuicyResetRack(int unit, int preferGs)
{
	const int sl = VstIoSlot();
	const int n = g_sfPartN[sl][unit];
	if (n <= 1) return;
	static const BYTE gmOn[] = { 0xf0, 0x7e, 0x7f, 0x09, 0x01, 0xf7 };
	static const BYTE gsReset[] = {
		0xf0, 0x41, 0x10, 0x42, 0x12, 0x40, 0x00, 0x7f, 0x00, 0x41, 0xf7
	};
	static const BYTE xgOn[] = {
		0xf0, 0x43, 0x10, 0x4c, 0x00, 0x00, 0x7e, 0x00, 0xf7
	};
	for (int p = 0; p < n; ++p) {
		AEffect* e = g_sfPart[sl][unit][p];
		if (!e) continue;
		if (preferGs == 2)
			SendVstSysex(e, xgOn, (int)sizeof(xgOn), 0);
		else if (g_eng.songGm)
			SendVstSysex(e, gmOn, (int)sizeof(gmOn), 0);
		else if (preferGs == 1)
			SendVstSysex(e, gsReset, (int)sizeof(gsReset), 0);
		else {
			SendVstSysex(e, gmOn, (int)sizeof(gmOn), 0);
			SendVstSysex(e, gsReset, (int)sizeof(gsReset), 0);
		}
		if (!g_sfDrum[sl][unit][p] && g_eng.songLa) {
			MidiItem la[2] = {};
			la[0].msg = 0xb0u | (0u << 8) | (127u << 16);
			la[1].msg = 0xb0u | (32u << 8);
			SendVstEvents(e, la, 2, 0);
		} else if (!g_sfDrum[sl][unit][p] && preferGs == 1 &&
			g_eng.gsMapLsb >= 1 && g_eng.gsMapLsb <= 4) {
			MidiItem cc = {};
			cc.msg = 0xb0u | (32u << 8) | ((DWORD)g_eng.gsMapLsb << 16);
			SendVstEvents(e, &cc, 1, 0);
		}
		if (g_sfDrum[sl][unit][p] && preferGs == 2)
			g_sfDrumMsb[sl][unit][p] = 127;
		JuicyArmPart(e, g_sfDrum[sl][unit][p],
			g_sfDrumMsb[sl][unit][p] ? g_sfDrumMsb[sl][unit][p] : (preferGs == 2 ? 127 : 128));
		{
			__declspec(align(32)) float pl[BLOCK_FRAMES];
			__declspec(align(32)) float pr[BLOCK_FRAMES];
			RenderEffect(e, pl, pr, BLOCK_FRAMES);
		}
	}
}

static void JuicyAllOff(int unit)
{
	const int sl = VstIoSlot();
	const int n = g_sfPartN[sl][unit];
	if (n <= 1) return;
	MidiItem it = {};
	it.msg = 0xb0u | (123u << 8);
	it.sysexOff = -1;
	for (int p = 1; p < n; ++p) {
		if (g_sfPart[sl][unit][p])
			SendVstEvents(g_sfPart[sl][unit][p], &it, 1, 0);
	}
}

static void JuicyRackSysex(int unit, const BYTE* d, int n)
{
	const int sl = VstIoSlot();
	const int np = g_sfPartN[sl][unit];
	if (!d || n < 2 || np <= 1) return;
	if (VstMidiSysexIsGmOn(d, n) || VstMidiSysexIsGsReset(d, n) ||
		VstMidiSysexIsXgOn(d, n)) {
		const int xg = VstMidiSysexIsXgOn(d, n);
		for (int p = 0; p < np; ++p) {
			if (g_sfPart[sl][unit][p])
				SendVstSysex(g_sfPart[sl][unit][p], d, n, 0);
			if (xg && g_sfDrum[sl][unit][p])
				g_sfDrumMsb[sl][unit][p] = 127;
		}
		for (int p = 0; p < np; ++p) {
			if (g_sfPart[sl][unit][p])
				JuicyArmPart(g_sfPart[sl][unit][p], g_sfDrum[sl][unit][p],
					JuicyPartMsb(sl, unit, p));
		}
		return;
	}
	if (n >= 11 && d[0] == 0xf0 && d[1] == 0x41 && d[3] == 0x42 && d[4] == 0x12
		&& (d[5] & 0xf0) == 0x40 && (d[6] & 0xf0) == 0x10) {
		const int p = GsPartXToCh(d[6]);
		const int cc = d[7];
		if (cc == 0x15) {
			const int on = (n > 8) ? (d[8] ? 1 : 0) : 0;
			/* ch10 も 15h=0 なら通常。固定で 1 にすると P&C1 の ch10 がドラムのまま。 */
			g_sfDrum[sl][unit][p] = (BYTE)on;
			if (on) g_sfDrumMsb[sl][unit][p] = 128;
			if (p >= 0 && p < np && g_sfPart[sl][unit][p])
				JuicyArmPart(g_sfPart[sl][unit][p], g_sfDrum[sl][unit][p],
					JuicyPartMsb(sl, unit, p));
			return;
		}
		if (cc == 0x02)
			return;
		if (p < 0 || p >= np || !g_sfPart[sl][unit][p] || n > 2048)
			return;
		BYTE tmp[2048];
		memcpy(tmp, d, (size_t)n);
		tmp[6] = 0x11;
		GsFixChecksum(tmp, n);
		SendVstSysex(g_sfPart[sl][unit][p], tmp, n, 0);
		return;
	}
	if (n >= 8 && d[0] == 0xf0 && d[1] == 0x43 && d[3] == 0x4c && d[4] == 0x08) {
		const int p = d[5] & 0x0f;
		if (n >= 9 && d[6] == 0x07) {
			const int on = d[7] ? 1 : 0;
			g_sfDrum[sl][unit][p] = (BYTE)on;
			if (on) g_sfDrumMsb[sl][unit][p] = 127;
			if (p >= 0 && p < np && g_sfPart[sl][unit][p])
				JuicyArmPart(g_sfPart[sl][unit][p], g_sfDrum[sl][unit][p],
					JuicyPartMsb(sl, unit, p));
			return;
		}
		if (p < 0 || p >= np || !g_sfPart[sl][unit][p] || n > 2048)
			return;
		BYTE tmp[2048];
		memcpy(tmp, d, (size_t)n);
		tmp[5] = 0x00;
		SendVstSysex(g_sfPart[sl][unit][p], tmp, n, 0);
		return;
	}
	if (n >= 7 && d[0] == 0xf0 && d[1] == 0x43 && d[3] == 0x4c
		&& (d[4] == 0x09 || d[4] == 0x0a)) {
		for (int p = 0; p < np; ++p) {
			if (g_sfDrum[sl][unit][p] && g_sfPart[sl][unit][p])
				SendVstSysex(g_sfPart[sl][unit][p], d, n, 0);
		}
		return;
	}
	for (int p = 0; p < np; ++p) {
		if (g_sfPart[sl][unit][p])
			SendVstSysex(g_sfPart[sl][unit][p], d, n, 0);
	}
}

static DWORD JuicyRemapCh0(DWORD msg)
{
	const int st = (int)(msg & 0xf0);
	if (st < 0x80 || st > 0xe0) return msg;
	return (msg & ~0x0fu);
}

static void JuicyMixAdd(float* dl, float* dr, const float* sl, const float* sr, int n)
{
	for (int i = 0; i < n; ++i) {
		dl[i] += sl[i];
		dr[i] += sr[i];
	}
}

static void JuicyRackSlice(int unit, __int64 t0, int done, int nfr, float* l, float* r)
{
	if (!l || nfr <= 0) return;
	if (nfr > VST_SLICE) nfr = VST_SLICE;
	ZeroMemory(l, (size_t)nfr * sizeof(float));
	if (r && r != l)
		ZeroMemory(r, (size_t)nfr * sizeof(float));
	const int sl = VstIoSlot();
	const int np = g_sfPartN[sl][unit];
	if (np <= 1) return;
	const MidiItem* src = g_songEv[sl][unit];
	const int n = g_songN[sl][unit];
	const BYTE* sx = g_songSx[sl][unit];
	const __int64 a = t0 + done;
	const __int64 b = a + nfr;
	int sliceSx = 0;
	for (int i = 0; i < n; ++i) {
		if (src[i].sample < a || src[i].sample >= b) continue;
		if ((src[i].msg & 0xff) == 0xf0 && src[i].sysexOff >= 0 && sx) {
			sliceSx = 1;
			JuicyRackSysex(unit, sx + src[i].sysexOff, (int)src[i].aux);
		}
	}
	__declspec(align(32)) float tl[VST_SLICE];
	__declspec(align(32)) float tr[VST_SLICE];
	MidiItem tmp[VST_PEND_N];
	for (int p = 0; p < np; ++p) {
		AEffect* e = g_sfPart[sl][unit][p];
		if (!e) continue;
		int nt = 0;
		int kit = -1;
		for (int i = 0; i < n && nt < VST_PEND_N; ++i) {
			if (src[i].sample < a || src[i].sample >= b) continue;
			if ((src[i].msg & 0xff) == 0xf0) continue;
			if ((int)(src[i].msg & 0x0f) != p) continue;
			const int st = (int)(src[i].msg & 0xf0);
			const int d1 = (int)((src[i].msg >> 8) & 0x7f);
			const int d2 = (int)((src[i].msg >> 16) & 0x7f);
			if (g_sfDrum[sl][unit][p] && st == 0xb0 && (d1 == 0 || d1 == 32)
				&& !(d1 == 0 && (d2 == 120 || d2 == 127)))
				continue;
			tmp[nt] = src[i];
			if (g_sfDrum[sl][unit][p])
				tmp[nt].msg = (src[i].msg & ~0x0fu) | 9u;
			else
				tmp[nt].msg = JuicyRemapCh0(src[i].msg);
			if (st == 0xb0 && d1 == 0 && (d2 == 120 || d2 == 127)) {
				const int was = g_sfDrum[sl][unit][p];
				g_sfDrum[sl][unit][p] = 1;
				g_sfDrumMsb[sl][unit][p] = 127;
				if (!was)
					JuicyArmPart(e, 1, 127);
			}
			if (st == 0xc0)
				kit = d1;
			++nt;
		}
		/* 鳴っていないクローンは process しない。切ったあとはリリースのあいだだけ回す。
		   同時に鳴るパートが増えるほど、ここを抜ける数が減る。 */
		int sounding = 0;
		if (p >= 0 && p < 16) {
			const BYTE* row = g_vstOn[sl][unit][p];
			for (int ni = 0; ni < 128; ++ni) {
				if (row[ni]) { sounding = 1; break; }
			}
		}
		if (sounding || nt || sliceSx)
			g_sfRun[sl][unit][p] = 44100 * 3;
		else if (g_sfRun[sl][unit][p] <= 0)
			continue;
		else {
			g_sfRun[sl][unit][p] -= nfr;
			if (g_sfRun[sl][unit][p] < 0) g_sfRun[sl][unit][p] = 0;
		}
		if (g_sfDrum[sl][unit][p])
			JuicySetDrumParams(e, JuicyPartMsb(sl, unit, p), kit);
		else if (kit >= 0)
			JuicySetDrumParams(e, 0, kit);
		int pos = 0;
		for (int i = 0; i < nt; ++i) {
			int off = (int)(tmp[i].sample - a);
			if (off < pos) off = pos;
			if (off > nfr) off = nfr;
			if (off > pos) {
				RenderEffect(e, tl, tr, off - pos);
				JuicyMixAdd(l + pos, r ? r + pos : l + pos, tl, tr, off - pos);
				pos = off;
			}
			SendVstEvents(e, &tmp[i], 1, tmp[i].sample, NULL, 1, unit);
		}
		if (pos < nfr) {
			RenderEffect(e, tl, tr, nfr - pos);
			JuicyMixAdd(l + pos, r ? r + pos : l + pos, tl, tr, nfr - pos);
		}
		if (g_sfDrum[sl][unit][p])
			JuicySetDrumParams(e, JuicyPartMsb(sl, unit, p), kit);
	}
}

static int PathLooksLikeScVa(const wchar_t* path)
{
	return ContainsI(path, L"SOUND Canvas") || ContainsI(path, L"SC-VA") ||
		ContainsI(path, L"SCVA") || ContainsI(path, L"SOUNDCanvas");
}

static int DetectMultiTimbralName(const wchar_t* text)
{
	if (!text || !*text) return 0;
	if (ContainsI(text, L".sf2") || ContainsI(text, L"SoundFont") ||
		ContainsI(text, L"SGM-V") || ContainsI(text, L"SGM_V"))
		return 1;
	static const wchar_t* keys[] = {
		L"SOUND Canvas VA", L"SOUNDCanvas VA", L"SoundCanvas VA",
		L"SC-VA", L"SCVA", L"SC8820", L"SC-8820", L"SC-88", L"SC88",
		L"SGP2", L"MidRadio", L"S-YXG50", L"SYXG50", L"S-YXG", L"YXG50",
		L"VSTSynthFont", L"SynthFont", L"VirtualMIDISynth",
		L"MultiTimbral", L"Multi-Timbral", L"multitimbral",
		L"GS SoftSynth", L"Roland SC", L"Canvas VA",
		L"TinySoundFont", L"GeneralUser", L"FluidR3",
		L"juicy", L"juicysf", L"FluidSynth"
	};
	for (int i = 0; i < (int)(sizeof(keys) / sizeof(keys[0])); ++i)
		if (ContainsI(text, keys[i])) return 1;
	return 0;
}

static int LiveIsMultiPath(const wchar_t* pluginPath)
{
	if (DetectMultiTimbralName(pluginPath)) return 1;
	for (int i = 0; i < g_pluginCount; ++i)
		if (g_plugins[i].isMultiTimbral && pluginPath &&
			!_wcsicmp(g_plugins[i].path, pluginPath))
			return 1;
	return 0;
}

static void RescoreMultiFlags(void)
{
	for (int i = 0; i < g_pluginCount; ++i) {
		VstPluginInfo& p = g_plugins[i];
		p.isMultiTimbral =
			(DetectMultiTimbralName(p.name) || DetectMultiTimbralName(p.path)) ? 1 : 0;
		// Other-arch multi stays pickable only when no HostArch copy exists
		// (x86 ogg + x64 SC-VA via KpiHost32, or x64 ogg + x86 via ogghost32).
		if (p.isMultiTimbral && p.arch != HostArch() &&
			!(p.isLiveOk && p.isAudible == 0)) {
			int haveHost = 0;
			for (int j = 0; j < g_pluginCount; ++j) {
				if (g_plugins[j].arch != HostArch() || !g_plugins[j].isInstrument)
					continue;
				if (_wcsicmp(g_plugins[j].name, p.name) == 0) {
					haveHost = 1;
					break;
				}
			}
			if (!haveHost)
				p.isInstrument = 1;
		}
	}
}

static int PluginScore(const VstPluginInfo& p,
	const wchar_t hints[][128], int hintCount)
{
	if (!p.isInstrument || p.arch != HostArch()) return -100000;
	int score = p.isVst3 ? -100 : 0;
	if (p.isMultiTimbral) score += 2000;
	if (savedata.vstMultiDll[0] &&
		(_wcsicmp(p.path, savedata.vstMultiDll) == 0 ||
		 ContainsI(p.path, savedata.vstMultiDll) ||
		 ContainsI(savedata.vstMultiDll, p.path)))
		score += 5000;
	if (savedata.vstExtraPath[0] &&
		(_wcsicmp(p.path, savedata.vstExtraPath) == 0 ||
		 ContainsI(p.path, savedata.vstExtraPath) ||
		 ContainsI(savedata.vstExtraPath, p.path)))
		score += 5000;
	if (savedata.vstMultiName[0] && ContainsI(p.name, savedata.vstMultiName))
		score += 1500;
	static const wchar_t* pref[] = {
		L"SOUND Canvas VA", L"SC-VA", L"SGP2", L"SC8820", L"SC-88",
		L"S-YXG50", L"SynthFont", L"YXG50", L"General MIDI",
		L"MT-32", L"S-YXG", L"Timidity", L"Bassmidi", L"Canvas VA"
	};
	for (int i = 0; i < (int)(sizeof(pref) / sizeof(pref[0])); ++i)
		if (ContainsI(p.name, pref[i]) || ContainsI(p.path, pref[i]))
			score += 200 - i;
	for (int i = 0; i < hintCount; ++i) {
		if (ContainsI(p.name, hints[i]) || ContainsI(hints[i], p.name))
			score += 500;
		else {
			const wchar_t* q = hints[i];
			while (*q) {
				wchar_t word[32] = {};
				int n = 0;
				while (*q && !iswalnum(*q)) ++q;
				while (*q && iswalnum(*q) && n < 31) word[n++] = *q++;
				if (n >= 4 && ContainsI(p.name, word)) score += 25;
			}
		}
	}
	return score;
}


static int GmProgramFamily(int pc)
{
	if (pc < 0) pc = 0;
	pc &= 127;
	if (pc <= 7) return FAM_PIANO;
	if (pc <= 15) return FAM_CHROME;
	if (pc <= 23) return FAM_ORGAN;
	if (pc <= 31) return FAM_GUITAR;
	if (pc <= 39) return FAM_BASS;
	if (pc <= 47) return FAM_STRINGS;
	if (pc <= 55) return FAM_ENSEMBLE;
	if (pc <= 63) return FAM_BRASS;
	if (pc <= 71) return FAM_REED;
	if (pc <= 79) return FAM_PIPE;
	if (pc <= 87) return FAM_LEAD;
	if (pc <= 95) return FAM_PAD;
	if (pc <= 103) return FAM_FX;
	if (pc <= 111) return FAM_ETHNIC;
	if (pc <= 119) return FAM_PERC;
	return FAM_SFX;
}

static int ClassifyPlugFamily(const wchar_t* name, const wchar_t* path)
{
	wchar_t t[VST_NAME_CHARS * 2];
	t[0] = 0;
	if (name && name[0] && !wcschr(name, L'\\') && !wcschr(name, L'/'))
		wcsncpy_s(t, name, _TRUNCATE);
	else {
		const wchar_t* file = (path && path[0]) ? path : name;
		if (file && file[0]) BaseNameNoExt(file, t);
	}
	struct KeyFam { const wchar_t* key; int fam; };
	static const KeyFam keys[] = {
		{ L"drum", FAM_DRUM }, { L"kit", FAM_DRUM }, { L"percussion", FAM_DRUM },
		{ L"battery", FAM_DRUM }, { L"groove", FAM_DRUM }, { L"addictive", FAM_DRUM },
		{ L"powerdrum", FAM_DRUM }, { L"mt-power", FAM_DRUM },
		{ L"bfd", FAM_DRUM }, { L"superior", FAM_DRUM }, { L"ezdrummer", FAM_DRUM },
		{ L"strik", FAM_DRUM }, { L"steven slate", FAM_DRUM },
		{ L"piano", FAM_PIANO }, { L"grandeur", FAM_PIANO }, { L"the gentleman", FAM_PIANO },
		{ L"the realist", FAM_PIANO }, { L"keyscape", FAM_PIANO }, { L"electric piano", FAM_PIANO },
		{ L"rhodes", FAM_PIANO }, { L"wurli", FAM_PIANO }, { L"epiano", FAM_PIANO },
		{ L"marimba", FAM_CHROME }, { L"vibraphone", FAM_CHROME }, { L"xylophone", FAM_CHROME },
		{ L"glockenspiel", FAM_CHROME }, { L"celesta", FAM_CHROME }, { L"music box", FAM_CHROME },
		{ L"organ", FAM_ORGAN }, { L"hammond", FAM_ORGAN }, { L"b3", FAM_ORGAN },
		{ L"guitar", FAM_GUITAR }, { L"strat", FAM_GUITAR }, { L"les paul", FAM_GUITAR },
		{ L"bass", FAM_BASS }, { L"trilian", FAM_BASS },
		{ L"string", FAM_STRINGS }, { L"violin", FAM_STRINGS }, { L"cello", FAM_STRINGS },
		{ L"viola", FAM_STRINGS }, { L"orchestra", FAM_ENSEMBLE }, { L"choir", FAM_ENSEMBLE },
		{ L"ensemble", FAM_ENSEMBLE }, { L"padshop", FAM_PAD },
		{ L"brass", FAM_BRASS }, { L"trumpet", FAM_BRASS }, { L"trombone", FAM_BRASS },
		{ L"horn", FAM_BRASS }, { L"sax", FAM_REED }, { L"clarinet", FAM_REED },
		{ L"oboe", FAM_REED }, { L"flute", FAM_PIPE }, { L"recorder", FAM_PIPE },
		{ L"lead", FAM_LEAD }, { L"retrologue", FAM_LEAD }, { L"synth", FAM_LEAD },
		{ L"pad", FAM_PAD }, { L"ambient", FAM_PAD },
		{ L"fx", FAM_FX }, { L"effect", FAM_FX },
		{ L"ethnic", FAM_ETHNIC }, { L"world", FAM_ETHNIC }, { L"sitar", FAM_ETHNIC },
		{ L"halion", FAM_GENERIC }, { L"kontakt", FAM_GENERIC }, { L"sampler", FAM_GENERIC },
		{ L"play", FAM_GENERIC }, { L"omnisphere", FAM_GENERIC },
	};
	for (int i = 0; i < (int)(sizeof(keys) / sizeof(keys[0])); ++i)
		if (ContainsI(t, keys[i].key)) return keys[i].fam;
	return FAM_GENERIC;
}

// Product family (HALion, Groove Agent, …) is the plug-in's own name, or the
// .vst3 / .dll stem. Searching the full path treated helpers that merely live
// under Steinberg's HALion folder (graphics2d, baios, Qt bits) as if they were
// HALion itself, so the palette listed modules that cannot occupy a part.
static int PlugIdentityHas(const wchar_t* name, const wchar_t* path, const wchar_t* key)
{
	if (name && name[0] && !wcschr(name, L'\\') && !wcschr(name, L'/') &&
		ContainsI(name, key))
		return 1;
	const wchar_t* file = (path && path[0]) ? path : name;
	if (!file || !file[0]) return 0;
	wchar_t stem[VST_NAME_CHARS];
	BaseNameNoExt(file, stem);
	return ContainsI(stem, key);
}

static int IsBundledToySynth(const wchar_t* name, const wchar_t* path)
{
	if (IdentityLooksLikeFx(name, path)) return 0;
	static const wchar_t* toys[] = {
		L"Padshop", L"Retrologue", L"Prologue", L"LoopMash", L"Trip"
	};
	for (int i = 0; i < (int)(sizeof(toys) / sizeof(toys[0])); ++i)
		if (PlugIdentityHas(name, path, toys[i])) return 1;
	return 0;
}

static int IsRomplerName(const wchar_t* name, const wchar_t* path)
{
	static const wchar_t* keys[] = {
		L"HALion", L"SampleTank", L"Kontakt", L"Omnisphere", L"Sforzando",
		L"Independence", L"Falcon", L"Engine 2", L"HALion Sonic"
	};
	for (int i = 0; i < (int)(sizeof(keys) / sizeof(keys[0])); ++i)
		if (PlugIdentityHas(name, path, keys[i])) return 1;
	return 0;
}

static int IsDrumPlugName(const wchar_t* name, const wchar_t* path)
{
	static const wchar_t* keys[] = {
		L"Groove Agent", L"Battery", L"Addictive Drums", L"Addictive",
		L"BFD", L"Superior Drummer", L"EZdrummer", L"Steven Slate",
		L"MT-Power", L"PowerDrum"
	};
	for (int i = 0; i < (int)(sizeof(keys) / sizeof(keys[0])); ++i)
		if (PlugIdentityHas(name, path, keys[i])) return 1;
	return 0;
}

// Romplers and kit players come up with an empty slot and expose no usable
// factory program, so they stay silent until the user picks a patch in the
// plug-in's own browser. Opening them during D&D / scan (HALion 7, HALion
// Sonic, Kontakt, Groove Agent, …) only burns time, and a failed open used
// to hide them from the palette.
static int NeedsUserPatch(const wchar_t* name, const wchar_t* path)
{
	if (PathIsSoundFont(path)) return 0;
	static const wchar_t* keys[] = {
		L"Groove Agent", L"Battery", L"BFD", L"Addictive Drums",
		L"Superior Drummer", L"EZdrummer", L"MT-PowerDrumKit"
	};
	if (IsRomplerName(name, path)) return 1;
	for (int i = 0; i < (int)(sizeof(keys) / sizeof(keys[0])); ++i)
		if (PlugIdentityHas(name, path, keys[i])) return 1;
	return 0;
}

static int IsFactoryRompler(const wchar_t* name, const wchar_t* path)
{
	return PlugIdentityHas(name, path, L"HALion Sonic") ||
		PlugIdentityHas(name, path, L"HALionSonic") ||
		PlugIdentityHas(name, path, L"SampleTank");
}

// Program lists bigger than a GM bank are a library browser, not a factory
// patch the host can safely load on drop.
enum { LIVE_FACTORY_PROG_MAX = 256 };

static int IsFxNotInstrument(const wchar_t* name, const wchar_t* path)
{
	if (IdentityLooksLikeFx(name, path)) return 1;
	static const wchar_t* fx[] = {
		L"Graillon", L"SpectraLayers", L"Replika", L"Supercharger",
		L"Pro-Q", L"Ozone", L"Imager", L"Vinyl", L"Raum", L"Trash",
		L"Guitar Rig", L"TONEX", L"AmpliTube", L"T-RackS", L"MixBox",
		L"qt", L"qgif", L"qjpeg", L"qsvg", L"qico",
		L"Cubase Plug-in Set", L"Omnivocal", L"SINE Player",
		L"VST Renderer", L"vintage-plugins", L"ModScripter",
		L"vstambiconverter"
	};
	for (int i = 0; i < (int)(sizeof(fx) / sizeof(fx[0])); ++i)
		if (ContainsI(name, fx[i]) || ContainsI(path, fx[i])) return 1;
	return 0;
}

static int ScorePlugForFamily(const VstPluginInfo& p, int fam)
{
	if (!p.isInstrument || p.arch != HostArch()) return -100000;
	if (p.isMultiTimbral) return -100000; // multi handled separately
	if (IsFxNotInstrument(p.name, p.path)) return -100000;
	const int got = ClassifyPlugFamily(p.name, p.path);
	int s = 10;
	if (p.isVst3) s -= 20;
	if (got == fam) s += 500;
	else if (fam == FAM_DRUM && got != FAM_DRUM)
		return -100000;
	else if (got == FAM_GENERIC) s += 40;
	else if (fam == FAM_PAD && got == FAM_LEAD) s += 80;
	else if (fam == FAM_LEAD && got == FAM_PAD) s += 60;
	else if (fam == FAM_ENSEMBLE && (got == FAM_STRINGS || got == FAM_PAD)) s += 120;
	else if (fam == FAM_STRINGS && got == FAM_ENSEMBLE) s += 120;
	else if (fam == FAM_SFX && got == FAM_FX) s += 100;
	else if (got != fam) s -= 50;
	if (PlugIdentityHas(p.name, p.path, L"HALion")) s += 80;
	if (PlugIdentityHas(p.name, p.path, L"SampleTank")) s += 70;
	if (PlugIdentityHas(p.name, p.path, L"Kontakt")) s += 30;
	if (IsBundledToySynth(p.name, p.path)) s -= 400;
	if (IsDrumPlugName(p.name, p.path) && fam == FAM_DRUM) s += 200;
	return s;
}

static const wchar_t* GmProgramName(int pc)
{
	static const wchar_t* n[128] = {
		L"Acoustic Grand Piano", L"Bright Acoustic Piano", L"Electric Grand Piano",
		L"Honky-tonk Piano", L"Electric Piano 1", L"Electric Piano 2", L"Harpsichord", L"Clavinet",
		L"Celesta", L"Glockenspiel", L"Music Box", L"Vibraphone", L"Marimba", L"Xylophone",
		L"Tubular Bells", L"Dulcimer",
		L"Drawbar Organ", L"Percussive Organ", L"Rock Organ", L"Church Organ", L"Reed Organ",
		L"Accordion", L"Harmonica", L"Tango Accordion",
		L"Nylon Guitar", L"Steel Guitar", L"Jazz Guitar", L"Clean Guitar", L"Muted Guitar",
		L"Overdriven Guitar", L"Distortion Guitar", L"Guitar Harmonics",
		L"Acoustic Bass", L"Finger Bass", L"Pick Bass", L"Fretless Bass", L"Slap Bass 1",
		L"Slap Bass 2", L"Synth Bass 1", L"Synth Bass 2",
		L"Violin", L"Viola", L"Cello", L"Contrabass", L"Tremolo Strings", L"Pizzicato Strings",
		L"Orchestral Harp", L"Timpani",
		L"String Ensemble 1", L"String Ensemble 2", L"Synth Strings 1", L"Synth Strings 2",
		L"Choir Aahs", L"Voice Oohs", L"Synth Choir", L"Orchestra Hit",
		L"Trumpet", L"Trombone", L"Tuba", L"Muted Trumpet", L"French Horn", L"Brass Section",
		L"Synth Brass 1", L"Synth Brass 2",
		L"Soprano Sax", L"Alto Sax", L"Tenor Sax", L"Baritone Sax", L"Oboe", L"English Horn",
		L"Bassoon", L"Clarinet",
		L"Piccolo", L"Flute", L"Recorder", L"Pan Flute", L"Blown Bottle", L"Shakuhachi",
		L"Whistle", L"Ocarina",
		L"Square Lead", L"Saw Lead", L"Calliope", L"Chiff Lead", L"Charang", L"Voice Lead",
		L"Fifths Lead", L"Bass Lead",
		L"New Age Pad", L"Warm Pad", L"Polysynth Pad", L"Choir Pad", L"Bowed Pad",
		L"Metallic Pad", L"Halo Pad", L"Sweep Pad",
		L"Rain FX", L"Soundtrack", L"Crystal", L"Atmosphere", L"Brightness", L"Goblins",
		L"Echoes", L"Sci-Fi",
		L"Sitar", L"Banjo", L"Shamisen", L"Koto", L"Kalimba", L"Bag pipe", L"Fiddle", L"Shanai",
		L"Tinkle Bell", L"Agogo", L"Steel Drums", L"Woodblock", L"Taiko", L"Melodic Tom",
		L"Synth Drum", L"Reverse Cymbal",
		L"Fret Noise", L"Breath Noise", L"Seashore", L"Bird Tweet", L"Telephone", L"Helicopter",
		L"Applause", L"Gunshot"
	};
	return n[pc & 127];
}

static int IsDummyProgName(const wchar_t* name)
{
	if (!name || !*name) return 1;
	if (ContainsI(name, L"MIDI Channel")) return 1;
	if (_wcsnicmp(name, L"Program ", 8) == 0) {
		const wchar_t* p = name + 8;
		if (*p) {
			int digits = 1;
			for (; *p; ++p) {
				if (*p < L'0' || *p > L'9') { digits = 0; break; }
			}
			if (digits) return 1;
		}
	}
	if (_wcsicmp(name, L"Default") == 0 || _wcsicmp(name, L"Init") == 0)
		return 1;
	return 0;
}

static int FamilyCompat(int plugFam, int wantFam, int isDrum, int rompler, int drumPlug, int toy)
{
	if (toy) return 5;
	if (isDrum) {
		if (drumPlug) return 900;
		if (rompler) return 420;
		if (plugFam == FAM_DRUM || plugFam == FAM_PERC) return 700;
		return 20;
	}
	if (rompler) {
		if (plugFam == wantFam) return 500;
		return 380;
	}
	if (plugFam == wantFam) return 220;
	if (plugFam == FAM_GENERIC) return 90;
	return 40;
}

static int ScoreNameForTarget(const wchar_t* name, int gmPc, int isDrum)
{
	if (!name || !*name) return 0;
	int s = 0;
	if (isDrum) {
		if (ContainsI(name, L"kit") || ContainsI(name, L"drum") ||
			ContainsI(name, L"perc") || ContainsI(name, L"groove") ||
			ContainsI(name, L"battery")) s += 500;
		if (ContainsI(name, L"standard") || ContainsI(name, L"acoustic") ||
			ContainsI(name, L"gm")) s += 80;
		if (ContainsI(name, L"piano") || ContainsI(name, L"pad") ||
			ContainsI(name, L"lead") || ContainsI(name, L"organ")) s -= 250;
		return s;
	}
	const wchar_t* gm = GmProgramName(gmPc);
	if (ContainsI(name, gm)) s += 1000;
	const int fam = GmProgramFamily(gmPc);
	static const wchar_t* famKey[FAM_COUNT] = {
		L"kit", L"piano", L"vibe", L"organ", L"guitar", L"bass",
		L"string", L"choir", L"brass", L"sax", L"flute", L"lead",
		L"pad", L"fx", L"sitar", L"perc", L"noise", L""
	};
	if (famKey[fam][0] && ContainsI(name, famKey[fam])) s += 220;
	if (ContainsI(name, L"kit") || ContainsI(name, L"drum")) s -= 280;
	return s;
}

static int PickProgramForTarget(Vst3Inst* v, int gmPc, int isDrum)
{
	if (!v) return 0;
	const int n = Vst3ProgramCount(v);
	if (n <= 0) return 0;
	int best = isDrum ? 0 : ((gmPc < n) ? gmPc : (gmPc % n));
	int bestS = (n >= 128 && !isDrum) ? 250 : 20;
	const int lim = n > 512 ? 512 : n;
	for (int i = 0; i < lim; ++i) {
		wchar_t nm[128];
		if (!Vst3ProgramName(v, i, nm, 128)) continue;
		if (IsDummyProgName(nm)) continue;
		int s = ScoreNameForTarget(nm, gmPc, isDrum);
		if (s > bestS) { bestS = s; best = i; }
	}
	return best;
}

static int MakeVst3Audible(Vst3Inst* v, int drums, int gmPc)
{
	if (!Vst3IsOk(v)) return 0;
	if (ProbeLoadedVst3Audible(v, drums)) return 1;
	const int n = Vst3ProgramCount(v);
	int cand[40];
	int nc = 0;
	auto add = [&](int x) {
		if (x < 0 || (n > 0 && x >= n)) return;
		for (int i = 0; i < nc; ++i) if (cand[i] == x) return;
		if (nc < 40) cand[nc++] = x;
	};
	add(PickProgramForTarget(v, gmPc, drums));
	add(0);
	if (n > 1) add(1);
	if (!drums && gmPc < n) add(gmPc);
	if (n > 0) {
		const int lim = n > 256 ? 256 : n;
		for (int i = 0; i < lim && nc < 24; ++i) {
			wchar_t nm[128];
			if (!Vst3ProgramName(v, i, nm, 128)) continue;
			if (ScoreNameForTarget(nm, gmPc, drums) >= 400) add(i);
		}
	}
	for (int k = 0; k < nc; ++k) {
		Vst3SetProgram(v, cand[k]);
		Vst3Process(v, g_eng.outL, g_eng.outR, BLOCK_FRAMES);
		if (ProbeLoadedVst3Audible(v, drums)) return 1;
	}
	return 0;
}

static void LogVst3Programs(Vst3Inst* v, const wchar_t* tag)
{
	if (!v) return;
	const int n = Vst3ProgramCount(v);
	const int lim = n > 16 ? 16 : n;
	EnsLog(L"%s programs=%d midiCh=%d", tag, n, Vst3MidiChannels(v));
	for (int i = 0; i < lim; ++i) {
		wchar_t nm[128] = {};
		Vst3ProgramName(v, i, nm, 128);
		EnsLog(L"  prog[%d] %s", i, nm);
	}
}

static void SettleVst3(Vst3Inst* v)
{
	if (!Vst3IsOk(v)) return;
	for (int i = 0; i < 16; ++i)
		Vst3Process(v, g_eng.outL, g_eng.outR, BLOCK_FRAMES);
	Sleep(100);
	MSG m;
	while (PeekMessage(&m, NULL, 0, 0, PM_REMOVE)) {
		TranslateMessage(&m);
		DispatchMessage(&m);
	}
}

static void CloseMixSlots()
{
	for (int i = 0; i < MIX_SLOTS; ++i) {
		CloseEffect(g_eng.mix[i].module, g_eng.mix[i].effect);
		Vst3Close(g_eng.mix[i].vst3);
		g_eng.mix[i].vst3 = NULL;
		g_eng.mix[i].family = FAM_GENERIC;
		g_eng.mix[i].vstProg = 0;
		g_eng.mix[i].keepMidiCh = 0;
		g_eng.mix[i].path[0] = 0;
	}
	g_eng.mixCount = 0;
	g_eng.useEnsemble = 0;
	for (int c = 0; c < 16; ++c) g_eng.chSlot[c] = -1;
}

static int TryOpenMixPath(MixSlot& slot, const wchar_t* path, int isVst3,
	int drums, int gmPc, int vstProg)
{
	CloseEffect(slot.module, slot.effect);
	Vst3Close(slot.vst3); slot.vst3 = NULL;
	slot.vstProg = 0;
	slot.keepMidiCh = 0;
	slot.path[0] = 0;
	if (!path || !*path) return 0;
	if (isVst3 || EqExt(path, L".vst3")) {
		slot.vst3 = Vst3Open(path);
		if (!Vst3IsOk(slot.vst3)) {
			EnsLog(L"ensemble Vst3Open FAIL %s (%s)", path,
				Vst3LastError() ? Vst3LastError() : L"?");
			Vst3Close(slot.vst3); slot.vst3 = NULL; return 0;
		}
		int useProg = vstProg;
		if (useProg < 0)
			useProg = PickProgramForTarget(slot.vst3, gmPc, drums);
		Vst3SetProgram(slot.vst3, useProg);
		Vst3Process(slot.vst3, g_eng.outL, g_eng.outR, BLOCK_FRAMES);
		const int keepSilent = IsRomplerName(path, path) || IsDrumPlugName(path, path);
		if (keepSilent) SettleVst3(slot.vst3);
		if (!MakeVst3Audible(slot.vst3, drums, gmPc)) {
			if (!keepSilent) {
				EnsLog(L"ensemble silent VST3 drop %s prog=%d", path, useProg);
				Vst3Close(slot.vst3); slot.vst3 = NULL;
				return 0;
			}
			EnsLog(L"ensemble silent VST3 keep (rompler/kit) %s prog=%d", path, useProg);
		}
		slot.vstProg = useProg;
		slot.keepMidiCh = (Vst3MidiChannels(slot.vst3) >= 16) ? 1 : 0;
		wcsncpy_s(slot.path, path, _TRUNCATE);
		return 1;
	}
	if (PeArch(path) != HostArch() && !PathIsSoundFont(path)) return 0;
	if (!LoadVst2(path, slot.module, slot.effect)) return 0;
	if (!ProbeLoadedEffectAudible(slot.effect)) {
		EnsLog(L"ensemble silent VST2 drop %s", path);
		CloseEffect(slot.module, slot.effect);
		return 0;
	}
	wcsncpy_s(slot.path, path, _TRUNCATE);
	return 1;
}

static int RomplerPickScore(const VstPluginInfo& p)
{
	if (!p.isInstrument || p.arch != HostArch()) return -1;
	if (IsFxNotInstrument(p.name, p.path)) return -1;
	if (IsBundledToySynth(p.name, p.path)) return -1;
	if (IsDrumPlugName(p.name, p.path)) return -1;
	if (ContainsI(p.name, L"HALion Sonic")) return 900;
	if (ContainsI(p.name, L"SampleTank")) return 850;
	if (ContainsI(p.name, L"HALion")) return 800;
	if (ContainsI(p.name, L"Kontakt")) return 700;
	if (ContainsI(p.name, L"Omnisphere")) return 680;
	if (ContainsI(p.name, L"Sforzando")) return 650;
	if (IsRomplerName(p.name, p.path)) return 500;
	return -1;
}

static int DrumPickScore(const VstPluginInfo& p)
{
	if (!p.isInstrument || p.arch != HostArch()) return -1;
	if (IsFxNotInstrument(p.name, p.path)) return -1;
	if (IsBundledToySynth(p.name, p.path)) return -1;
	if (ContainsI(p.name, L"Groove Agent") && !ContainsI(p.name, L"SE"))
		return 950;
	if (ContainsI(p.name, L"Groove Agent")) return 900;
	if (IsDrumPlugName(p.name, p.path)) return 800;
	if (IsRomplerName(p.name, p.path)) return 250;
	return -1;
}

static void ApplyGmPrograms(MixSlot& slot, const int* prog, const int* usedCh, int skipDrum)
{
	if (!slot.vst3) return;
	for (int ch = 0; ch < 16; ++ch) {
		if (!usedCh[ch]) continue;
		if (skipDrum && ch == 9) continue;
		const int drums = (ch == 9);
		int pick = PickProgramForTarget(slot.vst3, drums ? 0 : prog[ch], drums);
		if (drums && pick == 0) {
			wchar_t nm[128] = {};
			if (Vst3ProgramName(slot.vst3, 0, nm, 128) && IsDummyProgName(nm))
				continue;
		}
		Vst3SetChannelProgram(slot.vst3, ch, pick);
		wchar_t nm[128] = {};
		Vst3ProgramName(slot.vst3, pick, nm, 128);
		EnsLog(L"  map ch%d gm=%d -> vstProg=%d [%s]", ch + 1, prog[ch], pick, nm);
	}
	SettleVst3(slot.vst3);
}

static int FinishEnsembleOk(const int* usedCh, const int* prog)
{
	if (g_eng.mixCount <= 0) return 0;
	g_eng.useEnsemble = 1;
	g_ensLogBlocks = 0;
	EnsLog(L"BuildEnsemble OK mixCount=%d", g_eng.mixCount);
	for (int ch = 0; ch < 16; ++ch) {
		if (!usedCh[ch]) continue;
		EnsLog(L"  ch%d prog=%d -> slot=%d", ch + 1, prog[ch], g_eng.chSlot[ch]);
	}
	return 1;
}

static int BuildEnsembleFromSong()
{
	CloseMixSlots();
	if (!g_eng.events || g_eng.eventCount <= 0) return 0;

	int usedCh[16] = {};
	int prog[16];
	for (int i = 0; i < 16; ++i) prog[i] = 0;
	for (int i = 0; i < g_eng.eventCount; ++i) {
		const DWORD m = g_eng.events[i].msg;
		const BYTE st = (BYTE)(m & 0xff);
		if (st == 0xff) continue;
		const int ch = st & 15;
		const int type = st & 0xf0;
		if (type == 0x90 || type == 0x80 || type == 0xb0 || type == 0xc0 || type == 0xe0)
			usedCh[ch] = 1;
		if (type == 0xc0) prog[ch] = (int)((m >> 8) & 0x7f);
	}

	int bestR = -1, bestRS = -1, bestD = -1, bestDS = -1;
	for (int i = 0; i < g_pluginCount; ++i) {
		const VstPluginInfo& p = g_plugins[i];
		const int rs = RomplerPickScore(p);
		if (rs > bestRS) { bestRS = rs; bestR = i; }
		const int ds = DrumPickScore(p);
		if (ds > bestDS) { bestDS = ds; bestD = i; }
	}

	if (bestR >= 0) {
		SetWaitStatus(g_waitWnd, LL14(L"ロムプラーを開いています…", L"Opening rompler…",
			L"Ouverture du rompler…", L"Apertura del rompler…", L"Abriendo el rompler…",
			L"롬플러를 여는 중…", L"正在打开采样器…", L"جارٍ فتح العيّنة…",
			L"Открытие ромплера…", L"Rompler wird geöffnet…", L"A abrir o rompler…",
			L"Rompler openen…", L"Otwieranie romplera…", L"Rompler açılıyor…"));
		MixSlot& slot = g_eng.mix[0];
		int opened = TryOpenMixPath(slot, g_plugins[bestR].path, g_plugins[bestR].isVst3,
			0, 0, 0);
		if (!opened)
			opened = TryOpenMixPath(slot, g_plugins[bestR].path, g_plugins[bestR].isVst3,
				1, 0, 0);
		if (opened) {
			LogVst3Programs(slot.vst3, g_plugins[bestR].name);
			slot.family = FAM_GENERIC;
			slot.keepMidiCh = (slot.vst3 && Vst3MidiChannels(slot.vst3) >= 16) ? 1 : 0;
			g_eng.mixCount = 1;
			int drumSep = 0;
			if (usedCh[9] && bestD >= 0 &&
				_wcsicmp(g_plugins[bestD].path, g_plugins[bestR].path) != 0) {
				SetWaitStatus(g_waitWnd, LL14(L"ドラム音源を開いています…", L"Opening drum plug-in…",
					L"Ouverture de la batterie…", L"Apertura del kit…", L"Abriendo el kit…",
					L"드럼 음원을 여는 중…", L"正在打开鼓音源…", L"جارٍ فتح طقم الطبول…",
					L"Открытие ударных…", L"Drum-Plug-in wird geöffnet…", L"A abrir o kit…",
					L"Drumplug-in openen…", L"Otwieranie zestawu…", L"Davul eklentisi açılıyor…"));
				MixSlot& ds = g_eng.mix[1];
				int dok = TryOpenMixPath(ds, g_plugins[bestD].path, g_plugins[bestD].isVst3,
					1, 0, 0);
				if (!dok)
					dok = TryOpenMixPath(ds, g_plugins[bestD].path, g_plugins[bestD].isVst3,
						0, 0, 0);
				if (dok) {
					LogVst3Programs(ds.vst3, g_plugins[bestD].name);
					ds.family = FAM_DRUM;
					ds.keepMidiCh = (ds.vst3 && Vst3MidiChannels(ds.vst3) >= 16 &&
						IsDrumPlugName(g_plugins[bestD].name, g_plugins[bestD].path)) ? 1 : 0;
					if (!ds.keepMidiCh && ds.vst3) {
						int kit = PickProgramForTarget(ds.vst3, 0, 1);
						Vst3SetChannelProgram(ds.vst3, 0, kit);
						SettleVst3(ds.vst3);
					}
					g_eng.chSlot[9] = 1;
					g_eng.mixCount = 2;
					drumSep = 1;
					EnsLog(L"drum slot=%d %s keepMidi=%d", 1, g_plugins[bestD].name, ds.keepMidiCh);
				}
			}
			ApplyGmPrograms(slot, prog, usedCh, drumSep);
			if (slot.keepMidiCh) {
				for (int ch = 0; ch < 16; ++ch) {
					if (!usedCh[ch]) continue;
					if (drumSep && ch == 9) continue;
					g_eng.chSlot[ch] = 0;
				}
			} else {
				int firstMel = -1;
				for (int ch = 0; ch < 16; ++ch) {
					if (!usedCh[ch] || (drumSep && ch == 9)) continue;
					if (firstMel < 0) {
						firstMel = ch;
						int pick = PickProgramForTarget(slot.vst3, prog[ch], 0);
						Vst3SetProgram(slot.vst3, pick);
						slot.vstProg = pick;
						slot.family = GmProgramFamily(prog[ch]);
						g_eng.chSlot[ch] = 0;
						continue;
					}
					if (g_eng.mixCount >= MIX_SLOTS) break;
					if (prog[ch] == prog[firstMel]) {
						g_eng.chSlot[ch] = 0;
						continue;
					}
					int reuse = -1;
					for (int s = 0; s < g_eng.mixCount; ++s) {
						if (g_eng.mix[s].family == FAM_DRUM) continue;
						if (_wcsicmp(g_eng.mix[s].path, g_plugins[bestR].path) == 0 &&
							g_eng.mix[s].vstProg == prog[ch]) {
							reuse = s; break;
						}
					}
					if (reuse >= 0) { g_eng.chSlot[ch] = reuse; continue; }
					MixSlot& extra = g_eng.mix[g_eng.mixCount];
					int pick = slot.vst3 ? PickProgramForTarget(slot.vst3, prog[ch], 0) : prog[ch];
					if (!TryOpenMixPath(extra, g_plugins[bestR].path, g_plugins[bestR].isVst3,
						0, prog[ch], pick))
						continue;
					extra.family = GmProgramFamily(prog[ch]);
					extra.keepMidiCh = 0;
					g_eng.chSlot[ch] = g_eng.mixCount;
					EnsLog(L"rompler extra slot=%d ch=%d gm=%d vstProg=%d",
						g_eng.mixCount, ch + 1, prog[ch], extra.vstProg);
					g_eng.mixCount++;
				}
			}
			if (!drumSep && usedCh[9])
				g_eng.chSlot[9] = 0;
			EnsLog(L"rompler ensemble %s slots=%d keepMidi=%d",
				g_plugins[bestR].name, g_eng.mixCount, slot.keepMidiCh);
			return FinishEnsembleOk(usedCh, prog);
		}
	}

	int bestPlug[16];
	int bestProg[16];
	int bestScore[16];
	for (int ch = 0; ch < 16; ++ch) {
		bestPlug[ch] = -1;
		bestProg[ch] = 0;
		bestScore[ch] = -1;
	}

	for (int allowToy = 0; allowToy <= 1; ++allowToy) {
		int lastAudible = -1;
		int nCat = 0;
		for (int i = 0; i < g_pluginCount; ++i) {
			const VstPluginInfo& p = g_plugins[i];
			if (!p.isInstrument || p.arch != HostArch()) continue;
			if (IsFxNotInstrument(p.name, p.path)) continue;
			if (!allowToy && IsBundledToySynth(p.name, p.path)) continue;
			++nCat;
		}
		int nCatDone = 0;
		for (int i = 0; i < g_pluginCount; ++i) {
			const VstPluginInfo& p = g_plugins[i];
			if (!p.isInstrument || p.arch != HostArch()) continue;
			if (IsFxNotInstrument(p.name, p.path)) continue;
			if (!allowToy && IsBundledToySynth(p.name, p.path)) continue;
			++nCatDone;
			{
				wchar_t msg[384];
				_snwprintf_s(msg, _TRUNCATE, LL14(
					L"類似確認 %d / %d\n%s",
					L"Matching timbre %d / %d\n%s",
					L"Correspondance %d / %d\n%s",
					L"Corrispondenza %d / %d\n%s",
					L"Coincidencia %d / %d\n%s",
					L"유사 확인 %d / %d\n%s",
					L"音色匹配 %d / %d\n%s",
					L"مطابقة الجرس %d / %d\n%s",
					L"Подбор тембра %d / %d\n%s",
					L"Klangabgleich %d / %d\n%s",
					L"Correspondência %d / %d\n%s",
					L"Klankmatch %d / %d\n%s",
					L"Dobór barwy %d / %d\n%s",
					L"Tını eşleme %d / %d\n%s"),
					nCatDone, nCat, p.name);
				SetWaitStatus(g_waitWnd, msg);
			}
			MixSlot tmp = {};
			int opened = TryOpenMixPath(tmp, p.path, p.isVst3, 0, 0, 0);
			if (!opened)
				opened = TryOpenMixPath(tmp, p.path, p.isVst3, 1, 0, 0);
			if (!opened)
				continue;
			lastAudible = i;
			const int nprog = tmp.vst3 ? Vst3ProgramCount(tmp.vst3) : 0;
			const int plugFam = ClassifyPlugFamily(p.name, p.path);
			const int rompler = IsRomplerName(p.name, p.path);
			const int drumPlug = IsDrumPlugName(p.name, p.path);
			const int toy = IsBundledToySynth(p.name, p.path);
			LogVst3Programs(tmp.vst3, p.name);
			EnsLog(L"catalog %s programs=%d midiCh=%d fam=%d rompler=%d kit=%d",
				p.name, nprog, tmp.vst3 ? Vst3MidiChannels(tmp.vst3) : 0,
				plugFam, rompler, drumPlug);
			for (int ch = 0; ch < 16; ++ch) {
				if (!usedCh[ch]) continue;
				const int drums = (ch == 9);
				const int wantFam = drums ? FAM_DRUM : GmProgramFamily(prog[ch]);
				int pick = tmp.vst3 ? PickProgramForTarget(tmp.vst3, drums ? 0 : prog[ch], drums) : 0;
				int sc = FamilyCompat(plugFam, wantFam, drums, rompler, drumPlug, toy);
				if (tmp.vst3) {
					wchar_t nm[128];
					if (Vst3ProgramName(tmp.vst3, pick, nm, 128) && !IsDummyProgName(nm))
						sc += ScoreNameForTarget(nm, drums ? 0 : prog[ch], drums);
				}
				if (!drums && nprog >= 128) sc += 120;
				if (sc > bestScore[ch]) {
					bestScore[ch] = sc;
					bestPlug[ch] = i;
					bestProg[ch] = pick;
				}
			}
			CloseEffect(tmp.module, tmp.effect);
			Vst3Close(tmp.vst3);
		}

		int chOrder[16];
		int nOrd = 0;
		if (usedCh[9]) chOrder[nOrd++] = 9;
		for (int ch = 0; ch < 16; ++ch)
			if (usedCh[ch] && ch != 9) chOrder[nOrd++] = ch;

		for (int oi = 0; oi < nOrd; ++oi) {
			const int ch = chOrder[oi];
			if (g_eng.mixCount >= MIX_SLOTS) break;
			int pi = bestPlug[ch];
			int vstProg = bestProg[ch];
			if (pi < 0 && ch == 9 && lastAudible >= 0) {
				pi = lastAudible;
				vstProg = 0;
				EnsLog(L"drum fallback audible plug %s", g_plugins[pi].name);
			}
			if (pi < 0) continue;
			int reuse = -1;
			if (ch != 9) {
				for (int s = 0; s < g_eng.mixCount; ++s) {
					if (g_eng.mix[s].family == FAM_DRUM) continue;
					if (_wcsicmp(g_eng.mix[s].path, g_plugins[pi].path) == 0 &&
						g_eng.mix[s].vstProg == vstProg) {
						reuse = s; break;
					}
				}
			}
			if (reuse >= 0) {
				g_eng.chSlot[ch] = reuse;
				continue;
			}
			MixSlot& slot = g_eng.mix[g_eng.mixCount];
			const int drums = (ch == 9);
			if (!TryOpenMixPath(slot, g_plugins[pi].path, g_plugins[pi].isVst3,
				drums, drums ? 0 : prog[ch], vstProg)) {
				EnsLog(L"ensemble assign FAIL ch=%d %s", ch + 1, g_plugins[pi].path);
				continue;
			}
			const int plugFam = ClassifyPlugFamily(g_plugins[pi].name, g_plugins[pi].path);
			slot.family = drums ? FAM_DRUM : GmProgramFamily(prog[ch]);
			if (drums && !IsDrumPlugName(g_plugins[pi].name, g_plugins[pi].path) &&
				plugFam != FAM_DRUM && plugFam != FAM_PERC)
				slot.keepMidiCh = 0;
			g_eng.chSlot[ch] = g_eng.mixCount;
			wchar_t pnm[128] = {};
			if (slot.vst3) Vst3ProgramName(slot.vst3, slot.vstProg, pnm, 128);
			EnsLog(L"ensemble slot=%d ch=%d gm=%d vstProg=%d %s [%s]",
				g_eng.mixCount, ch + 1, prog[ch], slot.vstProg, g_plugins[pi].name, pnm);
			g_eng.mixCount++;
		}
		if (g_eng.mixCount > 0)
			return FinishEnsembleOk(usedCh, prog);
	}

	EnsLog(L"BuildEnsemble: no audible VST (plugins=%d hostArch=%d)",
		g_pluginCount, HostArch());
	return 0;
}

static void DispatchEnsemble(__int64 start, int frames)
{
	const __int64 end = start + frames;
	FlushInjectQueue(start, frames);
	while (g_eng.eventPos < g_eng.eventCount &&
		g_eng.events[g_eng.eventPos].sample < end) {
		MidiItem e = g_eng.events[g_eng.eventPos++];
		e.msg = SongOverrideMsg(e.port, e.msg);
		if ((e.msg & 0xff) == 0xff) continue;
		if ((e.msg & 0xff) == 0xf0 && e.sysexOff >= 0 && g_eng.sysexData) {
			MidiKeepAliveIfCcSx(0xf0);
			const int len = (int)e.aux;
			if (e.sysexOff + len <= g_eng.sysexBytes) {
				__int64 d = e.sample - start;
				int offset = d < 0 ? 0 : (d >= frames ? frames - 1 : (int)d);
				BroadcastSongSysex(g_eng.sysexData + e.sysexOff, len, offset, e.port);
			}
			continue;
		}
		MidiKeepAliveIfCcSx(e.msg);
		const int ch = (int)(e.msg & 15);
		const int slot = g_eng.chSlot[ch];
		if (slot < 0) continue;
		MixSlot& ms = g_eng.mix[slot];
		MidiItem m = e;
		if (!ms.keepMidiCh)
			m.msg = (m.msg & ~0x0fu) | 0u;
		if (ms.effect) SendVstEvents(ms.effect, &m, 1, start);
		if (ms.vst3) {
			__int64 d = m.sample - start;
			int offset = d < 0 ? 0 : (d >= frames ? frames - 1 : (int)d);
			Vst3MidiShort(ms.vst3, m.msg, offset);
		}
	}
}

static void RenderEnsemble(float* l, float* r, int frames)
{
	ZeroMemory(l, frames * sizeof(float));
	ZeroMemory(r, frames * sizeof(float));
	for (int s = 0; s < g_eng.mixCount; ++s) {
		MixSlot& ms = g_eng.mix[s];
		if (!ms.effect && !ms.vst3) continue;
		if (ms.vst3) {
			__try { Vst3Process(ms.vst3, g_eng.mixL, g_eng.mixR, frames); }
			__except (EXCEPTION_EXECUTE_HANDLER) {
				ZeroMemory(g_eng.mixL, frames * sizeof(float));
				ZeroMemory(g_eng.mixR, frames * sizeof(float));
			}
		} else {
			__try { RenderEffect(ms.effect, g_eng.mixL, g_eng.mixR, frames); }
			__except (EXCEPTION_EXECUTE_HANDLER) {
				ZeroMemory(g_eng.mixL, frames * sizeof(float));
				ZeroMemory(g_eng.mixR, frames * sizeof(float));
			}
		}
		for (int i = 0; i < frames; ++i) {
			l[i] += g_eng.mixL[i];
			r[i] += g_eng.mixR[i];
		}
	}
	// Soft clip after multi-plug sum
	const float gain = (g_eng.mixCount > 1) ? (0.85f / sqrtf((float)g_eng.mixCount)) : 0.85f;
	for (int i = 0; i < frames; ++i) {
		float x = l[i] * gain, y = r[i] * gain;
		l[i] = x / (1.0f + fabsf(x));
		r[i] = y / (1.0f + fabsf(y));
	}
}

static void MapperSysex(HMIDIOUT h, const BYTE* data, DWORD bytes)
{
	if (!h || !data || bytes < 2) return;
	BYTE stack[256];
	BYTE* tmp = stack;
	BYTE* heap = NULL;
	if (bytes > sizeof(stack)) {
		heap = new BYTE[bytes];
		tmp = heap;
	}
	memcpy(tmp, data, bytes);
	MIDIHDR hdr = {};
	hdr.lpData = (LPSTR)tmp;
	hdr.dwBufferLength = bytes;
	if (midiOutPrepareHeader(h, &hdr, sizeof(hdr)) != MMSYSERR_NOERROR) {
		delete[] heap;
		return;
	}
	midiOutLongMsg(h, &hdr, sizeof(hdr));
	for (int i = 0; i < 50 && !(hdr.dwFlags & MHDR_DONE); ++i)
		Sleep(1);
	midiOutUnprepareHeader(h, &hdr, sizeof(hdr));
	delete[] heap;
}

static void MapperClose()
{
	if (g_eng.midiOut) {
		midiOutReset(g_eng.midiOut);
		midiOutClose(g_eng.midiOut);
		g_eng.midiOut = NULL;
	}
	g_eng.useMapper = 0;
}

static UINT ResolveMidiOutDev()
{
	if (!savedata.midiOutName[0]) return MIDI_MAPPER;
	const UINT n = midiOutGetNumDevs();
	for (UINT i = 0; i < n; ++i) {
		MIDIOUTCAPS c = {};
		if (midiOutGetDevCaps(i, &c, sizeof(c)) != MMSYSERR_NOERROR) continue;
		if (_wcsicmp(c.szPname, savedata.midiOutName) == 0) return i;
	}
	return MIDI_MAPPER;
}

static int MapperOpen()
{
	MapperClose();
	HMIDIOUT h = NULL;
	UINT id = ResolveMidiOutDev();
	if (midiOutOpen(&h, id, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) {
		if (id == MIDI_MAPPER) return 0;
		if (midiOutOpen(&h, MIDI_MAPPER, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR)
			return 0;
	}
	g_eng.midiOut = h;
	g_eng.useMapper = 1;
	static const BYTE gmOn[] = { 0xf0, 0x7e, 0x7f, 0x09, 0x01, 0xf7 };
	static const BYTE gsReset[] = {
		0xf0, 0x41, 0x10, 0x42, 0x12, 0x40, 0x00, 0x7f, 0x00, 0x41, 0xf7
	};
	MapperSysex(h, gmOn, sizeof(gmOn));
	MapperSysex(h, gsReset, sizeof(gsReset));
	return 1;
}

static wchar_t g_loadedPlugPath[2][VST_PATH_CHARS];

static void FreeSongData()
{
	MapperClose();
	delete[] g_eng.events; g_eng.events = NULL;
	delete[] g_eng.fileData; g_eng.fileData = NULL;
	delete[] g_eng.sysexData; g_eng.sysexData = NULL;
	g_eng.fileBytes = 0; g_eng.sysexBytes = 0;
	g_eng.maxMidiPort = 0;
	g_eng.mirrorToB = 0;
	RxListenInit();
	g_eng.eventCount = g_eng.eventPos = 0;
	g_eng.smfDiv = 0;
	g_eng.playSample = g_eng.lengthSamples = 0;
	g_eng.ringRead = g_eng.ringCount = 0;
	ZeroMemory(g_eng.noteState, sizeof(g_eng.noteState));
	g_eng.gsMapLsb = 0;
	g_eng.songGm = 0;
	g_eng.songLa = 0;
	g_sysModeConsumed[VstIoSlot()] = 0;
	g_eng.loopStartSample = 0;
	g_eng.loopEndSample = 0;
	g_eng.autoWrapLoop = 0;
	g_vstHeldFlushed[VstIoSlot()] = 0;
	g_liveTailFrames = 0;
}

static void FreeSongPlugins()
{
	JuicyCloseParts();
	CloseEffect(g_eng.module, g_eng.effect);
	Vst3Close(g_eng.vst3); g_eng.vst3 = NULL;
	CloseEffect(g_eng.moduleB, g_eng.effectB);
	CloseEffect(g_eng.moduleC, g_eng.effectC);
	Vst3Close(g_eng.vst3C); g_eng.vst3C = NULL;
	CloseMixSlots();
	g_loadedPlugPath[VstIoSlot()][0] = 0;
	g_juicySong[VstIoSlot()] = 0;
}

static void FreeSong()
{
	FreeSongData();
	FreeSongPlugins();
}

static void ResetSequence()
{
	g_eng.eventPos = 0;
	g_eng.playSample = 0;
	g_eng.ringRead = g_eng.ringCount = 0;
	ZeroMemory(g_eng.noteState, sizeof(g_eng.noteState));
	SongOvClear();
	RxChReset();
	auto allOff = [](AEffect* effect, Vst3Inst* vst3) {
		if (effect) {
			MidiItem alloff[16] = {};
			for (int ch = 0; ch < 16; ++ch) {
				alloff[ch].msg = (0xb0 | ch) | (123 << 8);
				alloff[ch].sample = 0;
				alloff[ch].sysexOff = -1;
			}
			SendVstEvents(effect, alloff, 16, 0);
		}
		if (vst3) {
			for (int ch = 0; ch < 16; ++ch)
				Vst3MidiShort(vst3, (0xb0 | ch) | (123 << 8), 0);
		}
	};
	allOff(g_eng.effect, g_eng.vst3);
	allOff(g_eng.effectB, NULL);
	allOff(g_eng.effectC, g_eng.vst3C);
	JuicyAllOff(0);
	JuicyAllOff(1);
	JuicyAllOff(2);
	if (g_eng.midiOut) {
		midiOutReset(g_eng.midiOut);
		for (int ch = 0; ch < 16; ++ch) {
			midiOutShortMsg(g_eng.midiOut, (0xb0 | ch) | (123 << 8));
			midiOutShortMsg(g_eng.midiOut, (0xb0 | ch) | (120 << 8));
		}
	}
	// Do not send CC123 to ensemble VST3s here: several hosts hang on
	// kLegacyMIDICCOutEvent (SampleTank / LABS). Voices are already cleared.
}

static int FindSidecar(const wchar_t* in, wchar_t* out, int chars)
{
	wchar_t direct[VST_PATH_CHARS];
	SafeCopy(direct, VST_PATH_CHARS, in);
	wchar_t* dot = wcsrchr(direct, L'.');
	if (dot) wcscpy_s(dot, VST_PATH_CHARS - (int)(dot - direct), L".mid");
	if (GetFileAttributesW(direct) != INVALID_FILE_ATTRIBUTES) {
		SafeCopy(out, chars, direct); return 1;
	}
	wchar_t dir[VST_PATH_CHARS];
	SafeCopy(dir, VST_PATH_CHARS, in);
	wchar_t* slash = wcsrchr(dir, L'\\');
	if (!slash) return 0;
	*slash = 0;
	wchar_t pat[VST_PATH_CHARS];
	JoinPath(pat, dir, L"*.mid");
	WIN32_FIND_DATAW fd = {};
	HANDLE h = FindFirstFileW(pat, &fd);
	if (h == INVALID_HANDLE_VALUE) return 0;
	wchar_t found[VST_PATH_CHARS];
	JoinPath(found, dir, fd.cFileName);
	FindClose(h);
	SafeCopy(out, chars, found);
	return 1;
}

static void AddHint(wchar_t hints[][128], int maxHints, int& count,
	const char* s, int n)
{
	if (count >= maxHints || n < 4) return;
	if (n > 127) n = 127;
	char tmp[128] = {};
	memcpy(tmp, s, n);
	static const char* keys[] = {
		"VST", "VSTi", "HALion", "SampleTank", "Kontakt", "Canvas",
		"Synth", "SC-VA", "S-YXG", "BassMidi", "Timidity"
	};
	int useful = 0;
	for (int k = 0; k < (int)(sizeof(keys) / sizeof(keys[0])); ++k) {
		for (int i = 0; i + (int)strlen(keys[k]) <= n; ++i)
			if (_strnicmp(tmp + i, keys[k], strlen(keys[k])) == 0) useful = 1;
	}
	if (!useful) return;
	wchar_t w[128] = {};
	MultiByteToWideChar(CP_ACP, 0, tmp, -1, w, 128);
	for (int i = 0; i < count; ++i)
		if (_wcsicmp(hints[i], w) == 0) return;
	SafeCopy(hints[count++], 128, w);
}

static void ExtractHints(const wchar_t* path, wchar_t hints[][128],
	int maxHints, int& count)
{
	HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL,
		OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if (f == INVALID_HANDLE_VALUE) return;
	DWORD size = GetFileSize(f, NULL);
	if (size > 32 * 1024 * 1024) size = 32 * 1024 * 1024;
	BYTE* data = new BYTE[size + 1];
	DWORD got = 0;
	if (!ReadFile(f, data, size, &got, NULL)) got = 0;
	CloseHandle(f);
	data[got] = 0;
	for (DWORD i = 0; i < got && count < maxHints;) {
		while (i < got && (data[i] < 32 || data[i] > 126)) ++i;
		DWORD start = i;
		while (i < got && data[i] >= 32 && data[i] <= 126 && i - start < 256) ++i;
		DWORD n = i - start;
		if (n >= 4) AddHint(hints, maxHints, count, (char*)data + start, (int)n);
		if (i == start) ++i;
	}
	delete[] data;
}

static int FindReferencedMid(const wchar_t* path, wchar_t* out, int chars)
{
	HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL,
		OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if (f == INVALID_HANDLE_VALUE) return 0;
	DWORD size = GetFileSize(f, NULL);
	if (size > 16 * 1024 * 1024) size = 16 * 1024 * 1024;
	char* data = new char[size + 1];
	DWORD got = 0;
	ReadFile(f, data, size, &got, NULL);
	CloseHandle(f); data[got] = 0;
	int result = 0;
	for (DWORD i = 0; i + 4 < got && !result; ++i) {
		if (_strnicmp(data + i, ".mid", 4)) continue;
		DWORD a = i;
		while (a && data[a - 1] != '"' && data[a - 1] != '\'' &&
			data[a - 1] >= 32) --a;
		DWORD b = i + 4;
		if (b - a >= VST_PATH_CHARS) continue;
		char ref[VST_PATH_CHARS] = {};
		memcpy(ref, data + a, b - a);
		wchar_t wr[VST_PATH_CHARS] = {};
		MultiByteToWideChar(CP_UTF8, 0, ref, -1, wr, VST_PATH_CHARS);
		if (!wcschr(wr, L'\\') && !wcschr(wr, L'/')) {
			wchar_t dir[VST_PATH_CHARS];
			wchar_t leaf[VST_PATH_CHARS];
			SafeCopy(leaf, VST_PATH_CHARS, wr);
			SafeCopy(dir, VST_PATH_CHARS, path);
			wchar_t* s = wcsrchr(dir, L'\\');
			if (s) { *s = 0; JoinPath(wr, dir, leaf); }
		}
		for (wchar_t* x = wr; *x; ++x) if (*x == L'/') *x = L'\\';
		if (GetFileAttributesW(wr) != INVALID_FILE_ATTRIBUTES) {
			SafeCopy(out, chars, wr); result = 1;
		}
	}
	delete[] data;
	return result;
}

static int XmlTagInt(const char* begin, const char* end,
	const char* open, int fallback)
{
	const char* p = strstr(begin, open);
	if (!p || p >= end) return fallback;
	p += strlen(open);
	return atoi(p);
}

static int PutVlq(BYTE* dst, int cap, unsigned value)
{
	BYTE tmp[5];
	int n = 0;
	tmp[n++] = (BYTE)(value & 0x7f);
	while ((value >>= 7) != 0 && n < 5) tmp[n++] = (BYTE)((value & 0x7f) | 0x80);
	if (n > cap) return 0;
	for (int i = 0; i < n; ++i) dst[i] = tmp[n - i - 1];
	return n;
}

static void PutBE32(BYTE* p, DWORD v)
{
	p[0] = (BYTE)(v >> 24); p[1] = (BYTE)(v >> 16);
	p[2] = (BYTE)(v >> 8); p[3] = (BYTE)v;
}

static int ConvertMusicXml(const wchar_t* inPath, wchar_t* out, int outChars)
{
	HANDLE f = CreateFileW(inPath, GENERIC_READ, FILE_SHARE_READ, NULL,
		OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if (f == INVALID_HANDLE_VALUE) return 0;
	DWORD size = GetFileSize(f, NULL), got = 0;
	if (!size || size > 32 * 1024 * 1024) { CloseHandle(f); return 0; }
	char* xml = new char[size + 1];
	if (!ReadFile(f, xml, size, &got, NULL) || got != size) {
		CloseHandle(f); delete[] xml; return 0;
	}
	CloseHandle(f); xml[size] = 0;
	BYTE* track = new BYTE[size * 2 + 64];
	const int cap = (int)(size * 2 + 64);
	int pos = 0, notes = 0;
	// 120 BPM tempo.
	const BYTE tempo[] = { 0x00, 0xff, 0x51, 0x03, 0x07, 0xa1, 0x20 };
	memcpy(track + pos, tempo, sizeof(tempo)); pos += sizeof(tempo);
	int divisions = XmlTagInt(xml, xml + size, "<divisions>", 1);
	if (divisions < 1) divisions = 1;
	const char* p = xml;
	while ((p = strstr(p, "<note")) != NULL && pos + 16 < cap) {
		const char* end = strstr(p, "</note>");
		if (!end) break;
		if (!strstr(p, "<rest") || strstr(p, "<rest") >= end) {
			const char* sp = strstr(p, "<step>");
			const char* op = strstr(p, "<octave>");
			if (sp && sp < end && op && op < end) {
				static const int semis[7] = { 9, 11, 0, 2, 4, 5, 7 }; // A..G
				char step = sp[6];
				int base = (step >= 'A' && step <= 'G') ? semis[step - 'A'] : 0;
				int octave = atoi(op + 8);
				int alter = XmlTagInt(p, end, "<alter>", 0);
				int duration = XmlTagInt(p, end, "<duration>", divisions);
				int note = (octave + 1) * 12 + base + alter;
				if (note < 0) note = 0; if (note > 127) note = 127;
				unsigned ticks = (unsigned)((duration * 480) / divisions);
				if (!ticks) ticks = 1;
				track[pos++] = 0; track[pos++] = 0x90;
				track[pos++] = (BYTE)note; track[pos++] = 96;
				int vn = PutVlq(track + pos, cap - pos, ticks);
				if (!vn) break;
				pos += vn; track[pos++] = 0x80;
				track[pos++] = (BYTE)note; track[pos++] = 64;
				++notes;
			}
		}
		p = end + 7;
	}
	track[pos++] = 0; track[pos++] = 0xff; track[pos++] = 0x2f; track[pos++] = 0;
	delete[] xml;
	if (!notes) { delete[] track; return 0; }
	wchar_t temp[VST_PATH_CHARS] = {};
	DWORD tn = GetTempPathW(VST_PATH_CHARS, temp);
	if (!tn || tn >= VST_PATH_CHARS) { delete[] track; return 0; }
	wchar_t path[VST_PATH_CHARS];
	JoinPath(path, temp, L"ogg_vst_tmp.mid");
	HANDLE o = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ, NULL,
		CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY, NULL);
	if (o == INVALID_HANDLE_VALUE) { delete[] track; return 0; }
	BYTE hdr[22] = {
		'M','T','h','d', 0,0,0,6, 0,0, 0,1, 1,0xe0,
		'M','T','r','k', 0,0,0,0
	};
	PutBE32(hdr + 18, (DWORD)pos);
	DWORD put = 0;
	int ok = WriteFile(o, hdr, sizeof(hdr), &put, NULL) && put == sizeof(hdr) &&
		WriteFile(o, track, pos, &put, NULL) && put == (DWORD)pos;
	CloseHandle(o); delete[] track;
	if (!ok) { DeleteFileW(path); return 0; }
	SafeCopy(out, outChars, path);
	return 1;
}

} // namespace

static int CollapseLiveDuplicates(void);
static int LivePaletteDropCompanionModules(void);
static int LivePaletteReclassWrongPatch(void);

extern "C" int VstScanEnsure(HWND parentForWait)
{
	if (g_scanReady && !g_scanInvalid) return 0;
	if (!g_scanInvalid && LoadCache()) {
		RescoreMultiFlags();
		int cleaned = LivePaletteDropCompanionModules();
		cleaned += LivePaletteReclassWrongPatch();
		if (CollapseLiveDuplicates() || cleaned) SaveCache();
		g_scanReady = 1;
		return 0;
	}
	HWND wait = MakeWait(parentForWait);
	g_pluginCount = 0;
	wchar_t roots[VST_SCAN_ROOTS][VST_PATH_CHARS] = {};
	int count = FillVstScanRoots(roots, VST_SCAN_ROOTS);
	g_scanIndex = 0;
	g_scanTotal = 0;
	for (int i = 0; i < count; ++i)
		g_scanTotal += CountDir(roots[i], 0);
	if (savedata.vstMultiDll[0]) {
		DWORD a = GetFileAttributesW(savedata.vstMultiDll);
		if (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY))
			g_scanTotal += CountDir(savedata.vstMultiDll, 0);
		else
			++g_scanTotal;
	}
	if (savedata.vstExtraPath[0]) {
		DWORD a = GetFileAttributesW(savedata.vstExtraPath);
		if (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY))
			g_scanTotal += CountDir(savedata.vstExtraPath, 0);
		else
			++g_scanTotal;
	}
	{
		SetScanWait(wait, 0, g_scanTotal, 0, L"");
	}
	if (!VstScanAborted())
		ProbeUserSpecified(savedata.vstMultiDll, wait);
	if (!VstScanAborted())
		ProbeUserSpecified(savedata.vstExtraPath, wait);
	for (int i = 0; i < count && !VstScanAborted(); ++i)
		ScanDir(roots[i], 0, wait);
	RescoreMultiFlags();
	if (wait) DestroyWait(wait);
	if (!VstScanAborted())
		SaveCache();
	g_scanInvalid = 0; g_scanReady = 1;
	return 0;
}

extern "C" int VstScanGetCount(void) { return g_pluginCount; }

extern "C" const VstPluginInfo* VstScanGet(int i)
{
	return (i >= 0 && i < g_pluginCount) ? &g_plugins[i] : NULL;
}

extern "C" void VstScanInvalidate(void)
{
	g_scanInvalid = 1; g_scanReady = 0;
	wchar_t p[VST_PATH_CHARS];
	CachePath(p);
	DeleteFileW(p);
	{
		wchar_t dir[VST_PATH_CHARS];
		ExeDir(dir);
		JoinPath(p, dir, L"vstscan.cache");
		DeleteFileW(p);
	}
	{
		wchar_t tmp[MAX_PATH] = {};
		DWORD n = GetTempPathW(MAX_PATH, tmp);
		if (n > 0 && n < MAX_PATH && tmp[0]) {
			JoinPath(p, tmp, L"vstscan.cache");
			DeleteFileW(p);
		}
	}
}

extern "C" int VstDetectMultiTimbral(const wchar_t* nameOrPath)
{
	return DetectMultiTimbralName(nameOrPath);
}

extern "C" int VstPluginUsesSoundFontFile(const wchar_t* pluginPath)
{
	return PathLooksLikeSfPlayer(pluginPath);
}

extern "C" int VstFindCompanionSoundFont(const wchar_t* pluginPath, wchar_t* out, int outChars)
{
	return FindCompanionSoundFont(pluginPath, out, outChars);
}

extern "C" int VstScanGetMultiCount(void)
{
	int n = 0;
	for (int i = 0; i < g_pluginCount; ++i)
		if (g_plugins[i].isInstrument && g_plugins[i].isMultiTimbral &&
			g_plugins[i].arch == HostArch())
			++n;
	return n;
}

extern "C" const VstPluginInfo* VstScanGetMulti(int multiIndex)
{
	int n = 0;
	for (int i = 0; i < g_pluginCount; ++i) {
		if (!(g_plugins[i].isInstrument && g_plugins[i].isMultiTimbral &&
			g_plugins[i].arch == HostArch()))
			continue;
		if (n == multiIndex) return &g_plugins[i];
		++n;
	}
	return NULL;
}

extern "C" int VstPluginPeArch(const wchar_t* path)
{
	return PeArch(path);
}

static int ResolvePickedPluginArch(const wchar_t* src, wchar_t* outPath, int outChars)
{
	if (!outPath || outChars <= 0) return 0;
	outPath[0] = 0;
	if (!src || !src[0]) return 0;
	DWORD a = GetFileAttributesW(src);
	if (a == INVALID_FILE_ATTRIBUTES) return 0;
	const int isDir = (a & FILE_ATTRIBUTE_DIRECTORY) ? 1 : 0;
	if (isDir && !EqExt(src, L".vst3")) return 0;
	SafeCopy(outPath, outChars, src);
	if (EqExt(outPath, L".vst3")) {
		wchar_t p64[VST_PATH_CHARS], p32[VST_PATH_CHARS];
		JoinPath(p64, outPath, L"Contents\\x86_64-win");
		JoinPath(p32, outPath, L"Contents\\x86-win");
		const int has64 = DirExists(p64);
		const int has32 = DirExists(p32);
		if (has64 && !has32) return 64;
		if (has32 && !has64) return 32;
		if (has64 && has32) return 64;
		return HostArch();
	}
	wchar_t resolved[VST_PATH_CHARS];
	int want = PeArch(src);
	if (!want) want = HostArch();
	if (PathLooksLikeScVa(src)) want = HostArch();
	if (ResolveRolandScVaPath(src, resolved, VST_PATH_CHARS, want))
		SafeCopy(outPath, outChars, resolved);
	int arch = PeArch(outPath);
	return arch ? arch : want;
}

// savedata の GS/XG パスから再生に使う DLL を選ぶ。両方空なら 0（マッパー）。
extern "C" int VstPickPreferredPlugin(wchar_t* outPath, int outChars)
{
	wchar_t pick[VST_PATH_CHARS];
	pick[0] = 0;
	if (!PickGsXgDll(NULL, pick, VST_PATH_CHARS)) {
		if (outPath && outChars > 0) outPath[0] = 0;
		return 0;
	}
	return ResolvePickedPluginArch(pick, outPath, outChars);
}

// 1 = 本体と違うアーキの VSTi を IPC ホストで開く。ogg x64 なら 32bit プラグイン、
// 旧 x86 本体なら 64bit プラグイン。midPath で XG/GS を選ぶ。両方空なら 0。
extern "C" int VstShouldOpenRemote64(const wchar_t* midPath, wchar_t* outDll, int outChars)
{
	if (!outDll || outChars <= 0) return 0;
	outDll[0] = 0;
	wchar_t pick[VST_PATH_CHARS];
	pick[0] = 0;
	if (!PickGsXgDll(midPath, pick, VST_PATH_CHARS)) return 0;
	const int march = ResolvePickedPluginArch(pick, outDll, outChars);
	if (march && march != HostArch() && outDll[0])
		return 1;
	outDll[0] = 0;
	return 0;
}

extern "C" int VstHasX64Instruments(void)
{
	VstScanEnsure(NULL);
	for (int i = 0; i < g_pluginCount; ++i)
		if (g_plugins[i].isInstrument && g_plugins[i].arch == 64)
			return 1;
	return 0;
}

extern "C" int VstIsMidiExt(const wchar_t* path)
{
	if (EqExt(path, L".mid") || EqExt(path, L".midi") || EqExt(path, L".kar") || EqExt(path, L".rmi")
		|| EqExt(path, L".mpy") || EqExt(path, L".mpw2") || EqExt(path, L".mpsmv"))
		return 1;
#ifndef KPIHOST32_BUILD
	if (ComposerIsSeqExt(path))
		return 1;
#endif
	return 0;
}

extern "C" int VstIsProjectExt(const wchar_t* path)
{
	static const wchar_t* exts[] = {
		L".cpr", L".lt10", L".ss10", L".ssw", L".lt9", L".rpp",
		L".als", L".musicxml", L".xml", L".kar", L".mxl"
	};
	for (int i = 0; i < (int)(sizeof(exts) / sizeof(exts[0])); ++i)
		if (EqExt(path, exts[i])) return 1;
	return 0;
}

extern "C" int VstResolvePlayPath(const wchar_t* inPath, wchar_t* outMid,
	int outMidChars, wchar_t hints[][128], int maxHints, int* outHintCount)
{
	if (!inPath || !outMid || outMidChars <= 0) return 0;
	outMid[0] = 0;
	int hc = 0;
	if (outHintCount) *outHintCount = 0;
	if (SasamiPathIsMidi(inPath)) {
		if (SasamiConvertPathToMidiFile(inPath, outMid, outMidChars))
			return 1;
		/* Convert failed (corrupt/empty) — accept sibling .mid if present. */
		return FindSidecar(inPath, outMid, outMidChars);
	}
#ifndef KPIHOST32_BUILD
	wchar_t pack[MIDIPACK_PATH];
	pack[0] = 0;
	if (MidiPackMaterialize(inPath, pack, MIDIPACK_PATH))
		inPath = pack;
	else if (MidiPackIsVirtualPath(inPath))
		return 0;
#endif
	if (EqExt(inPath, L".mid") || EqExt(inPath, L".midi") || EqExt(inPath, L".kar") || EqExt(inPath, L".rmi")) {
		SafeCopy(outMid, outMidChars, inPath);
		return 1;
	}
#ifndef KPIHOST32_BUILD
	if (ComposerIsSeqExt(inPath)) {
		if (ComposerConvertToMidi(inPath, outMid, outMidChars))
			return 1;
		return 0;
	}
#endif
	if (!VstIsProjectExt(inPath)) return 0;
	if (hints && maxHints > 0) ExtractHints(inPath, hints, maxHints, hc);
	if (outHintCount) *outHintCount = hc;
	if (EqExt(inPath, L".rpp") &&
		FindReferencedMid(inPath, outMid, outMidChars)) return 1;
	if ((EqExt(inPath, L".musicxml") || EqExt(inPath, L".xml")) &&
		ConvertMusicXml(inPath, outMid, outMidChars)) return 1;
	// Compressed MXL and ALS need archive extraction; use a sidecar when no
	// plain MusicXML/MIDI reference is available.
	return FindSidecar(inPath, outMid, outMidChars);
}

/* 1 = MIDI 出力先を実機 MT-32 とみなす。バンクを出さない。
   VST（SC-VA 等）は常に MSB 127 / LSB 0。繋がっている実機は判定できない。 */
static int LaMapperIsNativeMt32(void)
{
	return savedata.laMapperMt32 ? 1 : 0;
}

static int MapperDropLaBank(DWORD msg)
{
	if (!g_eng.songLa || !LaMapperIsNativeMt32()) return 0;
	const int st = (int)(msg & 0xf0);
	if (st != 0xb0) return 0;
	const int ch = (int)(msg & 0x0f);
	if (ch == 9) return 0;
	const int cc = (int)((msg >> 8) & 0x7f);
	return (cc == 0 || cc == 32) ? 1 : 0;
}

static void MapperShort(DWORD msg)
{
	if (!g_eng.midiOut || MapperDropLaBank(msg)) return;
	midiOutShortMsg(g_eng.midiOut, msg);
}

static void PumpSilent(AEffect* effect, Vst3Inst* vst3, int blocks)
{
	__declspec(align(32)) float z[BLOCK_FRAMES];
	__declspec(align(32)) float l[BLOCK_FRAMES];
	__declspec(align(32)) float r[BLOCK_FRAMES];
	ZeroMemory(z, sizeof(z));
	for (int b = 0; b < blocks; ++b) {
		ZeroMemory(l, sizeof(l));
		ZeroMemory(r, sizeof(r));
		if (vst3) Vst3Process(vst3, l, r, BLOCK_FRAMES);
		else if (effect) RenderEffect(effect, l, r, BLOCK_FRAMES);
	}
}

static void SendGmGsReset(AEffect* effect, Vst3Inst* vst3, int preferGs)
{
	// Falcom / SC style: GS Reset only (GM On first can leave some plugs in GM
	// and ignore GS drum kits / variation banks).
	static const BYTE gmOn[] = { 0xf0, 0x7e, 0x7f, 0x09, 0x01, 0xf7 };
	static const BYTE gsReset[] = {
		0xf0, 0x41, 0x10, 0x42, 0x12, 0x40, 0x00, 0x7f, 0x00, 0x41, 0xf7
	};
	static const BYTE xgOn[] = {
		0xf0, 0x43, 0x10, 0x4c, 0x00, 0x00, 0x7e, 0x00, 0xf7
	};
	if (effect && effect->dispatcher) {
		if (preferGs == 2)
			SendVstSysex(effect, xgOn, (int)sizeof(xgOn), 0);
		else if (g_eng.songGm)
			SendVstSysex(effect, gmOn, (int)sizeof(gmOn), 0);
		else if (preferGs == 1)
			SendVstSysex(effect, gsReset, (int)sizeof(gsReset), 0);
		else {
			SendVstSysex(effect, gmOn, (int)sizeof(gmOn), 0);
			SendVstSysex(effect, gsReset, (int)sizeof(gsReset), 0);
		}
		PumpSilent(effect, NULL, 2);
	}
	if (vst3) {
		for (int ch = 0; ch < 16; ++ch) {
			Vst3MidiShort(vst3, (0xb0 | ch) | (121 << 8), 0);
			Vst3MidiShort(vst3, (0xb0 | ch) | (123 << 8), 0);
		}
		if (preferGs == 2)
			Vst3MidiSysex(vst3, xgOn, (int)sizeof(xgOn), 0);
		else if (g_eng.songGm)
			Vst3MidiSysex(vst3, gmOn, (int)sizeof(gmOn), 0);
		else if (preferGs == 1)
			Vst3MidiSysex(vst3, gsReset, (int)sizeof(gsReset), 0);
		else {
			Vst3MidiSysex(vst3, gmOn, (int)sizeof(gmOn), 0);
			Vst3MidiSysex(vst3, gsReset, (int)sizeof(gsReset), 0);
		}
		PumpSilent(NULL, vst3, 2);
	}
	if (preferGs != 2 && !g_eng.songGm) {
		BYTE rhy[11], map2[11];
		GsFillRhythmDt1(rhy, 0x40);
		GsFillRhythmDt1Map2(map2, 0x40);
		if (effect) {
			SendVstSysex(effect, rhy, 11, 0);
			SendVstSysex(effect, map2, 11, 0);
		}
		if (vst3) {
			Vst3MidiSysex(vst3, rhy, 11, 0);
			Vst3MidiSysex(vst3, map2, 11, 0);
		}
		if (g_eng.midiOut && effect == g_eng.effect) {
			MapperSysex(g_eng.midiOut, rhy, 11);
			MapperSysex(g_eng.midiOut, map2, 11);
		}
		PumpSilent(effect, vst3, 1);
	}
	if (preferGs == 2) {
		const DWORD msb = 0xb9 | (0u << 8) | (127u << 16);
		const DWORD lsb = 0xb9 | (32u << 8);
		if (effect) {
			MidiItem cc[2] = {};
			cc[0].msg = msb; cc[1].msg = lsb;
			SendVstEvents(effect, cc, 2, 0);
		}
		if (vst3) {
			Vst3MidiShort(vst3, msb, 0);
			Vst3MidiShort(vst3, lsb, 0);
		}
		if (g_eng.midiOut && effect == g_eng.effect) {
			midiOutShortMsg(g_eng.midiOut, msb);
			midiOutShortMsg(g_eng.midiOut, lsb);
		}
	} else if (g_eng.songGm == 2) {
		const DWORD msb = 0xb9 | (0u << 8) | (120u << 16);
		const DWORD lsb = 0xb9 | (32u << 8);
		if (effect) {
			MidiItem cc[2] = {};
			cc[0].msg = msb; cc[1].msg = lsb;
			SendVstEvents(effect, cc, 2, 0);
		}
		if (vst3) {
			Vst3MidiShort(vst3, msb, 0);
			Vst3MidiShort(vst3, lsb, 0);
		}
	} else if (g_eng.songLa) {
		/* Capital Tone / MT-32 map on SC-VA etc. */
		MidiItem la[32] = {};
		int nla = 0;
		for (int ch = 0; ch < 16 && nla + 2 <= 32; ++ch) {
			if (ch == 9) continue;
			la[nla++].msg = (0xb0 | ch) | (0u << 8) | (127u << 16);
			la[nla++].msg = (0xb0 | ch) | (32u << 8);
		}
		if (effect) SendVstEvents(effect, la, nla, 0);
		if (vst3) {
			for (int i = 0; i < nla; ++i)
				Vst3MidiShort(vst3, la[i].msg, 0);
		}
		if (g_eng.midiOut && effect == g_eng.effect && !LaMapperIsNativeMt32()) {
			for (int i = 0; i < nla; ++i)
				midiOutShortMsg(g_eng.midiOut, la[i].msg);
		}
	}
	if (preferGs == 1 && g_eng.gsMapLsb >= 1 && g_eng.gsMapLsb <= 4) {
		MidiItem mapcc[15] = {};
		int nmap = 0;
		for (int ch = 0; ch < 16; ++ch) {
			if (ch == 9) continue;
			mapcc[nmap++].msg = (0xb0 | ch) | (32 << 8) | ((DWORD)g_eng.gsMapLsb << 16);
		}
		if (effect) SendVstEvents(effect, mapcc, nmap, 0);
		if (vst3) {
			for (int i = 0; i < nmap; ++i)
				Vst3MidiShort(vst3, mapcc[i].msg, 0);
		}
		if (g_eng.midiOut && effect == g_eng.effect) {
			for (int i = 0; i < nmap; ++i)
				midiOutShortMsg(g_eng.midiOut, mapcc[i].msg);
		}
	}
}


static int ProbeLoadedEffectAudible(AEffect* effect)
{
	if (!effect) return 0;
	MidiItem on = {}, off = {};
	on.msg = 0x90 | (60 << 8) | (100 << 16);
	off.msg = 0x80 | (60 << 8) | (0 << 16);
	SendVstEvents(effect, &on, 1, 0);
	float peak = 0;
	for (int b = 0; b < 8; ++b) {
		RenderEffect(effect, g_eng.outL, g_eng.outR, BLOCK_FRAMES);
		for (int i = 0; i < BLOCK_FRAMES; ++i) {
			float a = fabsf(g_eng.outL[i]); if (a > peak) peak = a;
			a = fabsf(g_eng.outR[i]); if (a > peak) peak = a;
		}
	}
	SendVstEvents(effect, &off, 1, 0);
	PumpSilent(effect, NULL, 2);
	EnsLog(L"probe peak=%.6f", peak);
	return peak >= 1.0e-5f ? 1 : 0;
}

static int ProbeLoadedVst3Audible(Vst3Inst* vst3, int drums)
{
	if (!Vst3IsOk(vst3)) return 0;
	if (drums) {
		Vst3MidiShort(vst3, 0x90 | (36 << 8) | (100 << 16), 0);
		Vst3MidiShort(vst3, 0x90 | (38 << 8) | (100 << 16), 0);
		Vst3MidiShort(vst3, 0x90 | (42 << 8) | (100 << 16), 0);
		Vst3MidiShort(vst3, 0x99 | (36 << 8) | (100 << 16), 0);
		Vst3MidiShort(vst3, 0x99 | (38 << 8) | (100 << 16), 0);
		Vst3MidiShort(vst3, 0x99 | (42 << 8) | (100 << 16), 0);
	} else {
		Vst3MidiShort(vst3, 0x90 | (60 << 8) | (100 << 16), 0);
		Vst3MidiShort(vst3, 0x90 | (48 << 8) | (100 << 16), 0);
	}
	float peak = 0;
	for (int b = 0; b < 8; ++b) {
		Vst3Process(vst3, g_eng.outL, g_eng.outR, BLOCK_FRAMES);
		for (int i = 0; i < BLOCK_FRAMES; ++i) {
			float a = fabsf(g_eng.outL[i]); if (a > peak) peak = a;
			a = fabsf(g_eng.outR[i]); if (a > peak) peak = a;
		}
	}
	if (peak >= 1.0e-5f) {
		if (!drums) {
			Vst3MidiShort(vst3, 0x80 | (60 << 8), 0);
			Vst3MidiShort(vst3, 0x80 | (48 << 8), 0);
			Vst3DrainUntilQuiet(vst3, 64);
		} else {
			/* ワンショットはノートオフでは止まらない。無音の試し打ちでは捨てない。 */
			Vst3DrainUntilQuiet(vst3, 345);
		}
	}
	EnsLog(L"probe vst3 peak=%.6f", peak);
	return peak >= 1.0e-5f ? 1 : 0;
}

static int PathFileExistsW2(const wchar_t* path)
{
	DWORD a = GetFileAttributesW(path);
	return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

static int ScVaAcceptStub(const wchar_t* path, int wantArch, wchar_t* out, int outChars)
{
	if (!path || !*path || !PathFileExistsW2(path)) return 0;
	if (SkipCompanionDll(path)) return 0;
	const int a = PeArch(path);
	if (wantArch && a && a != wantArch) return 0;
	SafeCopy(out, outChars, path);
	return 1;
}

static int RolandCloudEngineDir(int wantArch, wchar_t* dir, int dirChars)
{
	if (!dir || dirChars <= 0) return 0;
	dir[0] = 0;
	HKEY key = NULL;
	REGSAM sam = KEY_READ;
	if (wantArch == 64) sam |= KEY_WOW64_64KEY;
	else if (wantArch == 32) sam |= KEY_WOW64_32KEY;
	if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "SOFTWARE\\Roland Cloud\\SOUND Canvas VA",
		0, sam, &key) != ERROR_SUCCESS &&
		RegOpenKeyExA(HKEY_LOCAL_MACHINE, "SOFTWARE\\Roland Cloud\\SOUND Canvas VA",
			0, KEY_READ, &key) != ERROR_SUCCESS)
		return 0;
	char val[MAX_PATH] = {};
	DWORD type = 0, cb = (DWORD)sizeof(val);
	const LONG q = RegQueryValueExA(key, "VST", NULL, &type, (BYTE*)val, &cb);
	RegCloseKey(key);
	if (q != ERROR_SUCCESS || !val[0]) return 0;
	wchar_t wval[MAX_PATH] = {};
	if (MultiByteToWideChar(CP_ACP, 0, val, -1, wval, MAX_PATH) <= 0)
		return 0;
	wchar_t* slash = wcsrchr(wval, L'\\');
	if (slash) *slash = 0;
	if (!wval[0] || !DirExists(wval)) return 0;
	if (wantArch) {
		wchar_t core[VST_PATH_CHARS];
		JoinPath(core, wval, L"SCCore.dll");
		const int ca = PathFileExistsW2(core) ? PeArch(core) : 0;
		if (ca && ca != wantArch) return 0;
	}
	SafeCopy(dir, dirChars, wval);
	return 1;
}

static int ScVaFlipProgramFiles(const wchar_t* in, wchar_t* out, int outChars)
{
	if (!in || !out || outChars <= 0) return 0;
	out[0] = 0;
	const wchar_t* x86 = L"\\Program Files (x86)\\";
	const wchar_t* x64 = L"\\Program Files\\";
	const wchar_t* hit = NULL;
	const wchar_t* repl = NULL;
	int hitLen = 0, replLen = 0;
	for (const wchar_t* p = in; *p; ++p) {
		if (_wcsnicmp(p, x86, 22) == 0) {
			hit = p; hitLen = 22; repl = x64; replLen = 16;
			break;
		}
		if (_wcsnicmp(p, x64, 16) == 0) {
			hit = p; hitLen = 16; repl = x86; replLen = 22;
			break;
		}
	}
	if (!hit) return 0;
	const int prefix = (int)(hit - in);
	const wchar_t* rest = hit + hitLen;
	if (prefix + replLen + (int)wcslen(rest) + 1 > outChars) return 0;
	memcpy(out, in, (size_t)prefix * sizeof(wchar_t));
	memcpy(out + prefix, repl, (size_t)replLen * sizeof(wchar_t));
	wcscpy_s(out + prefix + replLen, outChars - prefix - replLen, rest);
	return 1;
}

// SOUND Canvas VA.dll is a 3KB stub. The engine (.bin + SCCore) is next to
// C:\Roland VS\64\SOUND Canvas VA.dll (x64) / C:\Roland VS\ (x86). Prefer the
// HostArch stub so x64 ogg loads in-process instead of remoting the x86 copy.
static int ResolveRolandScVaPath(const wchar_t* in, wchar_t* out, int outChars, int wantArch)
{
	if (!out || outChars <= 0) return 0;
	out[0] = 0;
	if (!in || !*in) return 0;
	if (!PathLooksLikeScVa(in)) {
		SafeCopy(out, outChars, in);
		return PathFileExistsW2(out);
	}
	if (ScVaAcceptStub(in, wantArch, out, outChars)) {
		wchar_t eng[VST_PATH_CHARS];
		if (RolandCloudEngineDir(wantArch, eng, VST_PATH_CHARS)) {
			wchar_t stub[VST_PATH_CHARS];
			JoinPath(stub, eng, L"SOUND Canvas VA.dll");
			if (ScVaAcceptStub(stub, wantArch, out, outChars))
				return 1;
		}
		return 1;
	}
	wchar_t cand[VST_PATH_CHARS];
	if (RolandCloudEngineDir(wantArch, cand, VST_PATH_CHARS)) {
		wchar_t stub[VST_PATH_CHARS];
		JoinPath(stub, cand, L"SOUND Canvas VA.dll");
		if (ScVaAcceptStub(stub, wantArch, out, outChars))
			return 1;
	}
	if (wantArch == 64 || wantArch == 0) {
		if (ScVaAcceptStub(L"C:\\Roland VS\\64\\SOUND Canvas VA.dll", wantArch, out, outChars))
			return 1;
		if (ScVaAcceptStub(L"C:\\Program Files\\Common Files\\VST3\\SOUND Canvas VA.dll",
			wantArch, out, outChars))
			return 1;
	}
	if (wantArch == 32 || wantArch == 0) {
		if (ScVaAcceptStub(L"C:\\Roland VS\\SOUND Canvas VA.dll", wantArch, out, outChars))
			return 1;
	}
	if (ScVaFlipProgramFiles(in, cand, VST_PATH_CHARS) &&
		ScVaAcceptStub(cand, wantArch, out, outChars))
		return 1;
	SafeCopy(out, outChars, in);
	return PathFileExistsW2(out);
}

static void ScVaPrepareLoadDir(const wchar_t* stubPath, wchar_t* plugDir, int plugDirChars)
{
	if (!plugDir || plugDirChars <= 0) return;
	if (!PathLooksLikeScVa(stubPath) && !PathLooksLikeScVa(plugDir))
		return;
	wchar_t eng[VST_PATH_CHARS];
	eng[0] = 0;
	if (!RolandCloudEngineDir(HostArch(), eng, VST_PATH_CHARS) || !eng[0]) {
		if (stubPath && *stubPath) {
			SafeCopy(eng, VST_PATH_CHARS, stubPath);
			wchar_t* slash = wcsrchr(eng, L'\\');
			if (slash) *slash = 0;
		}
	}
	if (!eng[0] || !DirExists(eng)) return;
	SafeCopy(plugDir, plugDirChars, eng);
	static DLL_DIRECTORY_COOKIE s_scVaCookie = 0;
	typedef DLL_DIRECTORY_COOKIE (WINAPI* AddDllDirectoryFn)(PCWSTR);
	static AddDllDirectoryFn pAdd = NULL;
	static int resolvedAdd = 0;
	if (!resolvedAdd) {
		HMODULE k32 = GetModuleHandleW(L"kernel32.dll");
		if (k32) pAdd = (AddDllDirectoryFn)GetProcAddress(k32, "AddDllDirectory");
		resolvedAdd = 1;
	}
	if (pAdd) {
		if (s_scVaCookie) {
			typedef BOOL (WINAPI* RemoveDllDirectoryFn)(DLL_DIRECTORY_COOKIE);
			RemoveDllDirectoryFn pRem = NULL;
			HMODULE k32 = GetModuleHandleW(L"kernel32.dll");
			if (k32) pRem = (RemoveDllDirectoryFn)GetProcAddress(k32, "RemoveDllDirectory");
			if (pRem) pRem(s_scVaCookie);
			s_scVaCookie = 0;
		}
		s_scVaCookie = pAdd(eng);
	}
}

static int FindSiblingVst3(const wchar_t* anyPath, wchar_t* out, int outChars)
{
	if (!out || outChars <= 0) return 0;
	out[0] = 0;
	if (!anyPath || !*anyPath) return 0;
	wchar_t dir[VST_PATH_CHARS], base[VST_NAME_CHARS], cand[VST_PATH_CHARS];
	SafeCopy(dir, VST_PATH_CHARS, anyPath);
	wchar_t* slash = wcsrchr(dir, L'\\');
	if (!slash) return 0;
	*slash = 0;
	BaseNameNoExt(anyPath, base);
	swprintf_s(cand, L"%s\\%s.vst3", dir, base);
	if (PathFileExistsW2(cand)) {
		SafeCopy(out, outChars, cand);
		return 1;
	}
	// Same folder: any .vst3 whose name shares SC/Canvas/multi cues with primary.
	WIN32_FIND_DATAW fd = {};
	wchar_t pat[VST_PATH_CHARS];
	swprintf_s(pat, L"%s\\*.vst3", dir);
	HANDLE h = FindFirstFileW(pat, &fd);
	if (h == INVALID_HANDLE_VALUE) return 0;
	int best = 0;
	do {
		if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
		swprintf_s(cand, L"%s\\%s", dir, fd.cFileName);
		if (DetectMultiTimbralName(cand) || PathLooksLikeScVa(cand) ||
			ContainsI(fd.cFileName, base)) {
			SafeCopy(out, outChars, cand);
			best = 1;
			break;
		}
	} while (FindNextFileW(h, &fd));
	FindClose(h);
	return best;
}

static int ResolveVst2PathForPortB(const wchar_t* primary, wchar_t* out, int outChars)
{
	if (!out || outChars <= 0) return 0;
	out[0] = 0;
	if (primary && *primary && !EqExt(primary, L".vst3")) {
		wchar_t resolved[VST_PATH_CHARS];
		SafeCopy(resolved, VST_PATH_CHARS, primary);
		ResolveRolandScVaPath(primary, resolved, VST_PATH_CHARS, HostArch());
		if (PathFileExistsW2(resolved) &&
			(PathIsSoundFont(resolved) || PeArch(resolved) == HostArch())) {
			SafeCopy(out, outChars, resolved);
			return 1;
		}
	}
	if (savedata.vstMultiDll[0] && !EqExt(savedata.vstMultiDll, L".vst3")) {
		wchar_t resolved[VST_PATH_CHARS];
		SafeCopy(resolved, VST_PATH_CHARS, savedata.vstMultiDll);
		ResolveRolandScVaPath(savedata.vstMultiDll, resolved, VST_PATH_CHARS, HostArch());
		if (PathFileExistsW2(resolved) &&
			(PathIsSoundFont(resolved) || PeArch(resolved) == HostArch())) {
			SafeCopy(out, outChars, resolved);
			return 1;
		}
	}
	if (primary && *primary && EqExt(primary, L".vst3")) {
		wchar_t dll[VST_PATH_CHARS];
		SafeCopy(dll, VST_PATH_CHARS, primary);
		wchar_t* dot = wcsrchr(dll, L'.');
		if (dot) wcscpy_s(dot, VST_PATH_CHARS - (int)(dot - dll), L".dll");
		wchar_t resolved[VST_PATH_CHARS];
		SafeCopy(resolved, VST_PATH_CHARS, dll);
		ResolveRolandScVaPath(dll, resolved, VST_PATH_CHARS, HostArch());
		if (PathFileExistsW2(resolved) && PeArch(resolved) == HostArch()) {
			SafeCopy(out, outChars, resolved);
			return 1;
		}
		wchar_t dir[VST_PATH_CHARS], base[VST_NAME_CHARS], cand[VST_PATH_CHARS];
		SafeCopy(dir, VST_PATH_CHARS, primary);
		wchar_t* slash = wcsrchr(dir, L'\\');
		if (slash) {
			*slash = 0;
			BaseNameNoExt(primary, base);
			WIN32_FIND_DATAW fd = {};
			wchar_t pat[VST_PATH_CHARS];
			swprintf_s(pat, L"%s\\*.dll", dir);
			HANDLE h = FindFirstFileW(pat, &fd);
			if (h != INVALID_HANDLE_VALUE) {
				do {
					if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
					swprintf_s(cand, L"%s\\%s", dir, fd.cFileName);
					if (!(DetectMultiTimbralName(cand) || PathLooksLikeScVa(cand) ||
						ContainsI(fd.cFileName, base)))
						continue;
					if (PeArch(cand) != HostArch()) continue;
					SafeCopy(out, outChars, cand);
					FindClose(h);
					return 1;
				} while (FindNextFileW(h, &fd));
				FindClose(h);
			}
		}
	}
	return 0;
}

// Port1 (ch17-32) → 2nd VST2; port2+ (ch33-48) → VST3 (VST2 fallback).
static void LoadPortExtraUnits(const wchar_t* primaryPath, int resetMode)
{
	if (g_eng.maxMidiPort < 1 || g_eng.useMapper || g_eng.useEnsemble) return;

	wchar_t vst2Path[VST_PATH_CHARS];
	if (!ResolveVst2PathForPortB(primaryPath, vst2Path, VST_PATH_CHARS)) {
		EnsLog(L"portB: no VST2 path for maxPort=%d", g_eng.maxMidiPort);
		return;
	}
	if (!LoadVst2(vst2Path, g_eng.moduleB, g_eng.effectB)) {
		EnsLog(L"portB VST2 FAIL %s", vst2Path);
		return;
	}
	if (PathLooksLikeSfPlayer(vst2Path))
		JuicySpawnParts(1, g_eng.effectB, g_eng.moduleB, vst2Path);
	if (g_sfPartN[VstIoSlot()][1] > 1)
		JuicyResetRack(1, resetMode);
	else
		SendGmGsReset(g_eng.effectB, NULL, resetMode);
	EnsLog(L"portB VST2 OK (ch17-32) %s", vst2Path);

	if (g_eng.maxMidiPort < 2) return;

	wchar_t vst3Path[VST_PATH_CHARS];
	if (FindSiblingVst3(primaryPath ? primaryPath : vst2Path, vst3Path, VST_PATH_CHARS) ||
		FindSiblingVst3(vst2Path, vst3Path, VST_PATH_CHARS)) {
		g_eng.vst3C = Vst3Open(vst3Path);
		if (!Vst3IsOk(g_eng.vst3C)) {
			EnsLog(L"portC VST3 FAIL %s (%s)", vst3Path,
				Vst3LastError() ? Vst3LastError() : L"?");
			Vst3Close(g_eng.vst3C); g_eng.vst3C = NULL;
		} else {
			SendGmGsReset(NULL, g_eng.vst3C, resetMode);
			EnsLog(L"portC VST3 OK (ch33+) %s", vst3Path);
			return;
		}
	}
	// No usable VST3: third VST2 instance keeps 33+ from going silent.
	if (LoadVst2(vst2Path, g_eng.moduleC, g_eng.effectC)) {
		if (PathLooksLikeSfPlayer(vst2Path))
			JuicySpawnParts(2, g_eng.effectC, g_eng.moduleC, vst2Path);
		if (g_sfPartN[VstIoSlot()][2] > 1)
			JuicyResetRack(2, resetMode);
		else
			SendGmGsReset(g_eng.effectC, NULL, resetMode);
		EnsLog(L"portC VST2 fallback OK %s", vst2Path);
	} else {
		EnsLog(L"portC: no unit for maxPort=%d", g_eng.maxMidiPort);
	}
}

static int TryLoadPluginPath(const wchar_t* path, int isVst3)
{
	if (!path || !*path) return 0;
	wchar_t resolved[VST_PATH_CHARS];
	SafeCopy(resolved, VST_PATH_CHARS, path);
	if (!isVst3 && !EqExt(path, L".vst3"))
		ResolveRolandScVaPath(path, resolved, VST_PATH_CHARS, HostArch());
	path = resolved;
	if (isVst3 || EqExt(path, L".vst3")) {
		g_eng.vst3 = Vst3Open(path);
		if (!Vst3IsOk(g_eng.vst3)) {
			Vst3Close(g_eng.vst3); 		g_eng.vst3 = NULL;
			EnsLog(L"TryLoad VST3 FAIL %s (%s)", path,
				Vst3LastError() ? Vst3LastError() : L"?");
			return 0;
		}
		return 1;
	}
	// Wrong-arch DLL must go through KpiHost32 (x86 app + x64 SC-VA).
	if (!PathIsSoundFont(path) && PeArch(path) != HostArch()) return 0;
	if (!PathFileExistsW2(path)) return 0;
	if (LoadVst2(path, g_eng.module, g_eng.effect))
		return 1;
	return 0;
}

static int ResetModeForPath(const wchar_t* p)
{
	if (!p) return 0;
	if (ContainsI(p, L"YXG") || ContainsI(p, L"S-YXG") ||
		ContainsI(p, L"SGP2") || ContainsI(p, L"SoftXG") ||
		(ContainsI(p, L"XG") && !ContainsI(p, L"SC")))
		return 2;
	if (DetectMultiTimbralName(p) ||
		ContainsI(p, L"Canvas") || ContainsI(p, L"SC-") ||
		ContainsI(p, L"SCVA") || ContainsI(p, L"8820") ||
		ContainsI(p, L"SC88") || ContainsI(p, L"SGP"))
		return 1;
	return 0;
}

// SMF を読み、GS/XG 指定の VSTi（またはマッパー）で曲再生を始める。スロットは TLS。
static void LiveSongResetPart(struct LivePart& p);
static void LiveSongResetRemote();

static void ConsumeSystemModeBeforePlay()
{
	const BYTE* d = NULL;
	int n = 0;
	for (int i = 0; i < g_eng.eventCount; ++i) {
		const MidiItem& e = g_eng.events[i];
		if ((e.msg & 0xff) != 0xf0 || e.sysexOff < 0) continue;
		const int len = (int)e.aux;
		if (e.sysexOff + len > g_eng.sysexBytes || len < 11) continue;
		const BYTE* s = g_eng.sysexData + e.sysexOff;
		if (!VstMidiSysexIsGsSysMode(s, len)) continue;
		d = s;
		n = len;
		break;
	}
	if (!d) return;
	if (g_eng.effect) SendVstSysex(g_eng.effect, d, n, 0);
	if (g_eng.vst3) Vst3MidiSysex(g_eng.vst3, d, n, 0);
	if (g_eng.effectB) SendVstSysex(g_eng.effectB, d, n, 0);
	if (g_eng.effectC) SendVstSysex(g_eng.effectC, d, n, 0);
	if (g_eng.vst3C) Vst3MidiSysex(g_eng.vst3C, d, n, 0);
	g_sysModeConsumed[VstIoSlot()] = 1;
	for (int i = 0; i < 32; ++i) {
		if (g_eng.useEnsemble)
			RenderEnsemble(g_eng.outL, g_eng.outR, BLOCK_FRAMES);
		else
			RenderSongUnits(BLOCK_FRAMES);
	}
}

/* Groove Agent / HALion stream their kit on a background thread after
   setState and only become audible once loading completes (the plug then
   fires restartComponent). The song starts long before that, so the first
   play(s) were silent. The VST host UI "fixed" it only because opening the
   editor pumped the message loop long enough for the load to finish.
   Here we do the same deterministically: pump messages and silently probe
   each dedicated VST3 with a test note until it actually produces sound
   (kit ready) or a timeout. Probe audio goes into g_eng.outL/outR, which is
   NOT streamed during this load phase, so the user hears nothing. */
static void LivePanicPart(LivePart& p);
static int LiveVst3ReadyWait(int timeoutMs)
{
	struct Probe { int part; int drums; int ready; } pr[32];
	int n = 0;
	for (int i = 0; i < 32; ++i) {
		LivePart& p = LiveEng().live[i];
		if (p.vst3 && !p.isMulti) {
			pr[n].part = i;
			pr[n].drums = ((i & 15) == 9) ? 1 : 0; /* ch10 = drums */
			pr[n].ready = 0;
			++n;
		}
	}
	if (!n) return 1;
	const DWORD t0 = GetTickCount();
	for (;;) {
		/* キットのロード完了はプラグイン窓のタイマーと投稿で届く。
		   ここで止めるとプローブが鳴かず、20秒待ったあと VST3 が無音のまま曲が始まる。
		   play() は s_inPlay で再入を落とす。 */
		MSG msg;
		while (PeekMessage(&msg, NULL, 0, 0, PM_REMOVE)) {
			if (msg.message == WM_QUIT) { PostQuitMessage((int)msg.wParam); break; }
			TranslateMessage(&msg);
			DispatchMessage(&msg);
		}
		int allReady = 1;
		for (int k = 0; k < n; ++k) {
			if (pr[k].ready) continue;
			Vst3Inst* v = LiveEng().live[pr[k].part].vst3;
			if (!v) { pr[k].ready = 1; continue; }
			int aud = ProbeLoadedVst3Audible(v, pr[k].drums);
			if (!aud) aud = ProbeLoadedVst3Audible(v, pr[k].drums ? 0 : 1);
			if (aud) pr[k].ready = 1; else allReady = 0;
		}
		if (allReady || GetTickCount() - t0 >= (DWORD)timeoutMs) {
			for (int k = 0; k < n; ++k)
				LivePanicPart(LiveEng().live[pr[k].part]);
			return allReady ? 1 : 0;
		}
		Sleep(30);
	}
}

extern "C" int VstMidiOpen(const wchar_t* midPath,
	const wchar_t hints[][128], int hintCount, HWND parentForWait)
{
	(void)hints; (void)hintCount; (void)parentForWait;
	if (!midPath) return -1;
	EnterCriticalSection(&g_eng.cs);
	/* 曲データはここで捨て、プラグインは下で毎回 Load し直す。 */
	FreeSongData();
	int rc = LoadSmf(midPath);
	if (rc < 0) { LeaveCriticalSection(&g_eng.cs); return rc; }
	/* 変換先は .mid。MPY だけ ogg_kbsasami に置く。RCP は ogg_composer。 */
	g_eng.autoWrapLoop = ContainsI(midPath, L"ogg_kbsasami") ? 1 : 0;

	/* Score .mpsmv: HALion already in live slots — do not open MIDI Mapper (GM piano). */
	if (InterlockedCompareExchange(&g_songUseLiveBinds, 0, 0)) {
		int anyLive = 0;
		for (int i = 0; i < 32; ++i) {
			const LivePart& p = LiveEng().live[i];
			if (p.effect || p.vst3 || p.remote) { anyLive = 1; break; }
		}
		g_eng.gmResetMode = 0;
		g_eng.useEnsemble = 0;
		g_eng.eventPos = 0;
		g_eng.playSample = 0;
		g_eng.ringRead = g_eng.ringCount = 0;
		ZeroMemory(g_eng.noteState, sizeof(g_eng.noteState));
		/* VST2 only. VST3 kit CC here went through MapMidiCc and emptied
		   Groove Agent before the SMF notes arrived. */
		for (int i = 0; i < 32; ++i) {
			if (LiveEng().live[i].vst3 && NeedsUserPatch(LiveEng().live[i].path, LiveEng().live[i].path))
				continue;
			LiveSongResetPart(LiveEng().live[i]);
		}
		LiveSongResetRemote();
		LeaveCriticalSection(&g_eng.cs);
		g_liveUiTid = GetCurrentThreadId();
		InterlockedExchange(&g_liveVst3Woken, 0);
		/* Wait until each dedicated VST3 kit has finished its async load and
		   actually makes sound, pumping messages meanwhile. This replaces the
		   open/close-host workaround and makes mid/mp* sound on the FIRST
		   play. Cheap when already loaded (first probe is audible). */
		LiveVst3ReadyWait(20000);
		InterlockedExchange(&g_liveVst3Woken, 1);
		/* Probe and the previous song leave voices inside the kit.
		   Drain them before DirectSound starts calling process(). */
		VstLiveReleaseSoundingNotes();
		return anyLive ? 0 : -5;
	}

	int loaded = 0;
	int resetMode = 0;
	wchar_t pickDll[VST_PATH_CHARS];
	pickDll[0] = 0;
	const wchar_t* loadedPath = NULL;
	if (!PickGsXgDll(midPath, pickDll, VST_PATH_CHARS)) {
#ifdef KBSASAMI_HOST_BUILD
		/* 他アプリ向けホストは MIDI マッパーへ落とさない。DLL が無ければ失敗。 */
		LeaveCriticalSection(&g_eng.cs);
		return -5;
#else
		FreeSongPlugins();
		if (!MapperOpen()) {
			LeaveCriticalSection(&g_eng.cs);
			return -5;
		}
		loaded = 1;
#endif
	} else {
		wchar_t want[VST_PATH_CHARS];
		SafeCopy(want, VST_PATH_CHARS, pickDll);
		if (!EqExt(pickDll, L".vst3"))
			ResolveRolandScVaPath(pickDll, want, VST_PATH_CHARS, HostArch());
		const int slot = VstIoSlot();
		FreeSongPlugins();
		if (!TryLoadPluginPath(pickDll, 0)) {
			EnsLog(L"VstMidiOpen FAIL specified plugin [%s]", pickDll);
			LeaveCriticalSection(&g_eng.cs);
			return -5;
		}
		loaded = 1;
		loadedPath = pickDll;
		resetMode = ResetModeForPath(pickDll);
		SafeCopy(g_loadedPlugPath[slot], VST_PATH_CHARS, want);
		if (PathLooksLikeSfPlayer(pickDll)) {
			g_juicySong[slot] = 1;
			JuicySpawnParts(0, g_eng.effect, g_eng.module, pickDll);
		}
	}
	if (loadedPath) {
		g_eng.gmResetMode = resetMode;
		if (g_sfPartN[VstIoSlot()][0] > 1)
			JuicyResetRack(0, resetMode);
		else
			SendGmGsReset(g_eng.effect, g_eng.vst3, resetMode);
		if (g_eng.effectB || g_eng.effectC || g_eng.vst3C) {
			if (g_eng.effectB)
				SendGmGsReset(g_eng.effectB, NULL, resetMode);
			if (g_eng.effectC)
				SendGmGsReset(g_eng.effectC, NULL, resetMode);
			if (g_eng.vst3C)
				SendGmGsReset(NULL, g_eng.vst3C, resetMode);
		} else {
			LoadPortExtraUnits(loadedPath, resetMode);
		}
	} else {
		g_eng.gmResetMode = 0;
	}
	const int hasOut = (g_eng.useMapper || g_eng.effect || g_eng.vst3 ||
		g_eng.effectB || g_eng.effectC || g_eng.vst3C) ? 1 : 0;
	g_eng.useEnsemble = 0;
	g_eng.eventPos = 0;
	g_eng.playSample = 0;
	g_eng.ringRead = g_eng.ringCount = 0;
	ZeroMemory(g_eng.noteState, sizeof(g_eng.noteState));
	if (!g_eng.useMapper)
		ResetSequence();

	/* GM/GS/XGリセット後、プラグイン（特にSC-VAなど）が内部でリセット処理を
	 * 完了する前にCC/PCを送りつけると無視されてしまうため、少しだけ空レンダリングして
	 * リセットを消化させる。 */
	int settleN = 12;
	if (resetMode == 1 || PathLooksLikeScVa(pickDll))
		settleN = 32; /* GS/SC-VA: 12 では前曲 Close 直後にリセットが残ることがある */
	if (g_eng.effect || g_eng.vst3 || g_eng.effectB || g_eng.effectC || g_eng.vst3C || g_eng.useEnsemble) {
		for (int i = 0; i < settleN; ++i) {
			if (g_eng.useEnsemble)
				RenderEnsemble(g_eng.outL, g_eng.outR, BLOCK_FRAMES);
			else
				RenderSongUnits(BLOCK_FRAMES);
		}
	}
	/* yse12s8 は GS Reset を持たず System Mode Set だけ。再生中に出すと
	   切替がやり直されるので、開くときに一度だけ送る。 */
	if (loadedPath && !g_juicySong[VstIoSlot()] && !g_eng.useMapper)
		ConsumeSystemModeBeforePlay();
	EnsLog(L"VstMidiOpen pick=[%s] used=[%s] loaded=%d effect=%p "
		L"vst3=%p mapper=%d hasOut=%d reset=%d gs=[%s] xg=[%s]",
		pickDll[0] ? pickDll : L"(none)",
		loadedPath ? loadedPath : L"(none)", loaded,
		(void*)g_eng.effect, (void*)g_eng.vst3, g_eng.useMapper,
		hasOut, resetMode,
		savedata.vstMultiDll[0] ? savedata.vstMultiDll : L"(empty)",
		savedata.vstExtraPath[0] ? savedata.vstExtraPath : L"(empty)");
	LeaveCriticalSection(&g_eng.cs);
	return hasOut ? 0 : -5;
}

extern "C" void VstMidiLog(const wchar_t* msg)
{
	if (msg && msg[0]) EnsLog(L"%s", msg);
}

static int g_reportedLatencySamples[2] = { 0, 0 };

extern "C" void VstMidiClose(void)
{
	EnterCriticalSection(&g_eng.cs);
	/* stop / 自動停止で VSTi を破棄する。次の再生で Load し直す。 */
	FreeSong();
	LeaveCriticalSection(&g_eng.cs);
	g_reportedLatencySamples[VstIoSlot()] = 0;
	InterlockedExchange(&g_midiKeepAlive[VstIoSlot()], 0);
	/* Keep g_songUseLiveBinds. Clearing it here started the score monitor
	   while live SC-VA/GA stayed loaded; the next mid then process() twice
	   (noise) and re-applied the VST3 chunk (silent kit). oggDlg decides. */
}

extern "C" void VstMidiCloseSlot(int slot)
{
	const int prev = VstIoSlot();
	VstMidiSetIoSlot(slot);
	VstMidiClose();
	VstMidiSetIoSlot(prev);
}

static int SongHasLoop(void)
{
	return (g_eng.loopEndSample > g_eng.loopStartSample) ? 1 : 0;
}

extern "C" int VstMidiSongHasLoop(void)
{
	return SongHasLoop();
}

static int EventIsResetSysex(const MidiItem& e)
{
	if ((e.msg & 0xff) != 0xf0 || e.sysexOff < 0 || !g_eng.sysexData) return 0;
	const int n = (int)e.aux;
	if (e.sysexOff + n > g_eng.sysexBytes) return 0;
	const BYTE* d = g_eng.sysexData + e.sysexOff;
	if (VstMidiSysexIsGsReset(d, n) || VstMidiSysexIsXgOn(d, n) || VstMidiSysexIsGmOn(d, n))
		return 1;
	return 0;
}

static void WrapSongLoop(void)
{
	/* NoteOff はここでは出さない。VST2 は processReplacing の直前の
	   processEvents しか残さないので、先に切ると Q の NoteOn に上書きされ、
	   前の周の音が残る。次の DispatchDueEvents の先頭で同じバッチに載せる。
	   g_vstOn はそこまで残す。 */
	g_loopReleasePending[VstIoSlot()] = 1;
	ZeroMemory(g_eng.noteState, sizeof(g_eng.noteState));
	g_eng.playSample = g_eng.loopStartSample;
	g_eng.eventPos = 0;
	while (g_eng.eventPos < g_eng.eventCount &&
		g_eng.events[g_eng.eventPos].sample < g_eng.loopStartSample)
		g_eng.eventPos++;
	if (g_eng.loopStartSample == 0) {
		while (g_eng.eventPos < g_eng.eventCount &&
			g_eng.events[g_eng.eventPos].sample == 0 &&
			EventIsResetSysex(g_eng.events[g_eng.eventPos]))
			g_eng.eventPos++;
	}
	g_vstHeldFlushed[VstIoSlot()] = 0;
	g_eng.ringRead = g_eng.ringCount = 0;
}

// 現在スロットの PCM。注入キューと残響余白もここで進める。
extern "C" int VstMidiRead(BYTE* dst, int bytesWanted)
{
	if (!dst || bytesWanted <= 0) return 0;
	EnterCriticalSection(&g_eng.cs);
	const int injPending = (g_injW != g_injR) ? 1 : 0;
	if (!g_eng.events && !injPending && g_liveTailFrames <= 0) {
		LeaveCriticalSection(&g_eng.cs); return 0;
	}
	int written = 0;
	while (written < bytesWanted) {
		if (!g_eng.ringCount) {
			if (SongHasLoop() && g_eng.autoWrapLoop && g_eng.playSample > g_eng.loopEndSample)
				WrapSongLoop();
			const int looping = (SongHasLoop() && g_eng.autoWrapLoop) ? 1 : 0;
			/* ループ無しで長さちょうどで止めると、終端サンプルの NoteOff が
			   sample < end に入らず J が鳴り続ける。 */
			if (!looping && g_eng.events && g_eng.playSample >= g_eng.lengthSamples &&
				g_eng.eventPos < g_eng.eventCount &&
				g_eng.events[g_eng.eventPos].sample <= g_eng.lengthSamples)
				DispatchDueEvents(g_eng.lengthSamples, 1);
			const int past = (!g_eng.events || (!looping && g_eng.playSample >= g_eng.lengthSamples)) ? 1 : 0;
			if (past && (g_injW == g_injR) && g_liveTailFrames <= 0)
				break;
			int frames = BLOCK_FRAMES;
			if (!past) {
				__int64 lim = looping ? (g_eng.loopEndSample + 1) : g_eng.lengthSamples;
				if (lim - g_eng.playSample < frames)
					frames = (int)(lim - g_eng.playSample);
			}
			if (frames < 1) frames = BLOCK_FRAMES;
			if (g_eng.useEnsemble) {
				DispatchEnsemble(g_eng.playSample, frames);
				RenderEnsemble(g_eng.outL, g_eng.outR, frames);
			} else {
				DispatchDueEvents(g_eng.playSample, frames);
				RenderSongUnits(frames);
			}
			g_eng.ringRead = 0;
			g_eng.ringCount = frames * 2;
			for (int i = 0; i < frames; ++i) {
				float l = g_eng.outL[i] * 2.f, r = g_eng.outR[i] * 2.f;
				if (l < -1) l = -1; if (l > 1) l = 1;
				if (r < -1) r = -1; if (r > 1) r = 1;
				g_eng.ring[i * 2] = (short)(l * 32767.0f);
				g_eng.ring[i * 2 + 1] = (short)(r * 32767.0f);
			}
			g_eng.playSample += frames;
			if (g_liveTailFrames > 0) {
				g_liveTailFrames -= frames;
				if (g_liveTailFrames < 0) g_liveTailFrames = 0;
			}
		}
		int availBytes = g_eng.ringCount * (int)sizeof(short);
		int take = bytesWanted - written;
		if (take > availBytes) take = availBytes;
		// Preserve sample boundaries.
		take &= ~1;
		if (!take) break;
		memcpy(dst + written, g_eng.ring + g_eng.ringRead, take);
		const int samples = take / sizeof(short);
		g_eng.ringRead += samples;
		g_eng.ringCount -= samples;
		written += take;
	}
	LeaveCriticalSection(&g_eng.cs);
	return written;
}

// シーク先までの音色/音量/ノート状態を正しく作るため、MIDI を通常再生と同じ
// Dispatch+process 経路で超高速レンダし、PCM は破棄する（手抜きの CC だけ飛ばしはしない）。
static void VstRenderBlockDiscard(int frames)
{
	if (frames <= 0) return;
	if (frames > BLOCK_FRAMES) frames = BLOCK_FRAMES;
	if (g_eng.useEnsemble) {
		DispatchEnsemble(g_eng.playSample, frames);
		RenderEnsemble(g_eng.outL, g_eng.outR, frames);
	} else {
		DispatchDueEvents(g_eng.playSample, frames);
		RenderSongUnits(frames);
	}
	g_eng.playSample += frames;
}

/* 飛ばす区間は音を作らない。音色/音量/ベンド/ドラムマップを決める非ノート
 * イベントだけを塊で送り、プラグインに確定させる極小ブロックだけ process する。
 * 曲頭から目標まで丸ごとレンダしていた時間（6分の曲で数秒〜十数秒）が消える。
 * ノートは着地直前 preroll を通常レンダで鳴らすので、そこから普通に聞こえる。 */
static void SeekFastForwardEvents(__int64 ffEnd)
{
	enum { FF_BATCH = 256, FF_FRAMES = 64 };
	if (ffEnd <= 0 || !g_eng.events) return;
	MidiItem batch0[FF_BATCH], batch1[FF_BATCH], batch2[FF_BATCH];
	int n0 = 0, n1 = 0, n2 = 0;
	BYTE ensDirty[MIX_SLOTS] = {};
	int pending = 0;
	/* delta を 0 に揃えるため sample を start へ書き換えて送る */
	const __int64 start = 0;
	auto micro = [&]() {
		if (g_eng.useEnsemble)
			RenderEnsemble(g_eng.outL, g_eng.outR, FF_FRAMES);
		else
			RenderSongUnits(FF_FRAMES);
		ZeroMemory(ensDirty, sizeof(ensDirty));
		pending = 0;
	};
	auto flushAll = [&]() {
		FlushUnitShorts(g_eng.effect, g_eng.vst3, batch0, n0, start, FF_FRAMES, 0, 0);
		FlushUnitShorts(g_eng.effectB, NULL, batch1, n1, start, FF_FRAMES, 0, 1);
		FlushUnitShorts(g_eng.effectC, g_eng.vst3C, batch2, n2, start, FF_FRAMES, 0, 2);
	};
	while (g_eng.eventPos < g_eng.eventCount &&
		g_eng.events[g_eng.eventPos].sample < ffEnd) {
		MidiItem e = g_eng.events[g_eng.eventPos++];
		e.msg = SongOverrideMsg(e.port, e.msg);
		if ((e.msg & 0xff) == 0xff) continue;
		const int isSysex = ((e.msg & 0xff) == 0xf0 && e.sysexOff >= 0 && g_eng.sysexData) ? 1 : 0;
		const int type = (int)(e.msg & 0xf0);
		if (!isSysex && (type == 0x80 || type == 0x90))
			continue;
		e.sample = start;
		if (isSysex) {
			flushAll();
			if (pending) micro();
			const int len = (int)e.aux;
			if (e.sysexOff + len <= g_eng.sysexBytes)
				BroadcastSongSysex(g_eng.sysexData + e.sysexOff, len, 0, e.port);
			micro();
			continue;
		}
		if (g_eng.midiOut && (e.port <= 0 || !g_eng.effectB))
			MapperShort(e.msg);
		if (g_eng.useEnsemble) {
			const int ch = (int)(e.msg & 15);
			const int s = g_eng.chSlot[ch];
			if (s < 0 || s >= g_eng.mixCount) continue;
			MixSlot& ms = g_eng.mix[s];
			MidiItem m = e;
			if (!ms.keepMidiCh)
				m.msg = (m.msg & ~0x0fu) | 0u;
			/* VST2 は effProcessEvents を続けて呼ぶと最後の1件しか残らない */
			if (ms.effect && ensDirty[s]) micro();
			if (ms.effect) { SendVstEvents(ms.effect, &m, 1, start); ensDirty[s] = 1; }
			if (ms.vst3) Vst3MidiShort(ms.vst3, m.msg, 0);
			if (++pending >= FF_BATCH) micro();
			continue;
		}
		const int port = e.port < 0 ? 0 : e.port;
		if (port <= 0) {
			if (!UnitHasPlug(0)) continue;
			if (n0 >= FF_BATCH) { flushAll(); micro(); }
			batch0[n0++] = e;
			if (g_eng.mirrorToB && UnitHasPlug(1)) {
				if (n1 >= FF_BATCH) { flushAll(); micro(); }
				batch1[n1++] = e;
			}
		} else if (port == 1) {
			if (!UnitHasPlug(1)) continue;
			if (n1 >= FF_BATCH) { flushAll(); micro(); }
			batch1[n1++] = e;
		} else {
			if (!UnitHasPlug(2)) continue;
			if (n2 >= FF_BATCH) { flushAll(); micro(); }
			batch2[n2++] = e;
		}
		++pending;
	}
	flushAll();
	micro();
}

// サンプル絶対位置へ。VSTi は巻き戻してイベントを再送する。
extern "C" int VstMidiSeekSamples(__int64 samplePos)
{
	EnterCriticalSection(&g_eng.cs);
	if (!g_eng.events) { LeaveCriticalSection(&g_eng.cs); return -1; }
	if (samplePos < 0) samplePos = 0;
	if (samplePos > g_eng.lengthSamples) samplePos = g_eng.lengthSamples;

	g_eng.ringRead = g_eng.ringCount = 0;

	// 常に先頭へ戻してから目標まで進める。途中の PC/CC/ピッチベンド/sysex が
	// 欠けると「音色や音量が違う」になるため、前方シークでも飛ばさない。
	ResetSequence();
	if (g_eng.effect || g_eng.vst3)
		SendGmGsReset(g_eng.effect, g_eng.vst3, g_eng.gmResetMode);
	if (g_eng.effectB)
		SendGmGsReset(g_eng.effectB, NULL, g_eng.gmResetMode);
	if (g_eng.effectC || g_eng.vst3C)
		SendGmGsReset(g_eng.effectC, g_eng.vst3C, g_eng.gmResetMode);
	if (g_eng.useEnsemble) {
		for (int s = 0; s < g_eng.mixCount; ++s) {
			if (g_eng.mix[s].effect || g_eng.mix[s].vst3)
				SendGmGsReset(g_eng.mix[s].effect, g_eng.mix[s].vst3, g_eng.gmResetMode);
		}
	}
	
	/* GM/GS/XGリセット後、プラグイン（特にSC-VAなど）が内部でリセット処理を
	 * 完了する前にCC/PCを送りつけると無視されてしまうため、少しだけ空レンダリングして
	 * リセットを消化させる。 */
	if (g_eng.effect || g_eng.vst3 || g_eng.effectB || g_eng.effectC || g_eng.vst3C || g_eng.useEnsemble) {
		for (int i = 0; i < 12; ++i) { // 12 * 512 = 6144 frames (~139ms)
			if (g_eng.useEnsemble)
				RenderEnsemble(g_eng.outL, g_eng.outR, BLOCK_FRAMES);
			else
				RenderSongUnits(BLOCK_FRAMES);
		}
	}

	/* 着地の少し前までイベント早送り、そこから通常レンダ（鳴っているノート・残響用） */
	const __int64 preroll = SAMPLE_RATE / 2;
	__int64 ffEnd = samplePos - preroll;
	if (ffEnd > 0) {
		SeekFastForwardEvents(ffEnd);
		g_eng.playSample = ffEnd;
	}
	while (g_eng.playSample < samplePos) {
		int frames = BLOCK_FRAMES;
		const __int64 remain = samplePos - g_eng.playSample;
		if (remain < frames) frames = (int)remain;
		VstRenderBlockDiscard(frames);
	}

	// 着地時点で鳴っているノートはそのまま（通常再生と同じ）。リングは空。
	g_eng.ringRead = g_eng.ringCount = 0;
	LeaveCriticalSection(&g_eng.cs);
	return 0;
}

extern "C" int VstMidiHasPluginAudio(void)
{
	return (g_eng.effect || g_eng.vst3 || g_eng.effectB || g_eng.effectC ||
		g_eng.vst3C || g_eng.useEnsemble) ? 1 : 0;
}
extern "C" int VstMidiGetRate(void) { return SAMPLE_RATE; }
extern "C" int VstMidiGetChannels(void) { return 2; }
extern "C" int VstMidiGetBits(void) { return 16; }
extern "C" __int64 VstMidiGetLengthSamples(void) { return g_eng.lengthSamples; }

static double VstMidiTickAtSampleFUnlocked(__int64 sample)
{
	if (!g_eng.events || g_eng.eventCount <= 0) return 0;
	if (sample <= 0) return (double)g_eng.events[0].tick;
	int lo = 0, hi = g_eng.eventCount - 1, best = 0;
	while (lo <= hi) {
		const int mid = (lo + hi) >> 1;
		if (g_eng.events[mid].sample <= sample) {
			best = mid;
			lo = mid + 1;
		} else {
			hi = mid - 1;
		}
	}
	const MidiItem& a = g_eng.events[best];
	if (best + 1 >= g_eng.eventCount)
		return (double)a.tick;
	const MidiItem& b = g_eng.events[best + 1];
	if (b.sample <= a.sample)
		return (double)a.tick;
	const double tt = (double)(sample - a.sample) / (double)(b.sample - a.sample);
	double tick = (double)a.tick + ((double)b.tick - (double)a.tick) * tt;
	if (tick < 0.0) tick = 0;
	if (tick > 4000000000.0) tick = 4000000000.0;
	return tick;
}

static unsigned VstMidiTickAtSampleUnlocked(__int64 sample)
{
	const double tick = VstMidiTickAtSampleFUnlocked(sample);
	return (unsigned)(tick + 0.5);
}

extern "C" int VstMidiTickAtSample(__int64 sample, unsigned* outTick)
{
	if (!outTick) return 0;
	EnterCriticalSection(&g_eng.cs);
	if (!g_eng.events || g_eng.eventCount <= 0) {
		LeaveCriticalSection(&g_eng.cs);
		return 0;
	}
	*outTick = VstMidiTickAtSampleUnlocked(sample);
	LeaveCriticalSection(&g_eng.cs);
	return 1;
}

extern "C" int VstMidiTickAtSampleF(__int64 sample, double* outTick)
{
	if (!outTick) return 0;
	EnterCriticalSection(&g_eng.cs);
	if (!g_eng.events || g_eng.eventCount <= 0) {
		LeaveCriticalSection(&g_eng.cs);
		return 0;
	}
	*outTick = VstMidiTickAtSampleFUnlocked(sample);
	LeaveCriticalSection(&g_eng.cs);
	return 1;
}

extern "C" int VstMidiGetDivision(void)
{
	int d = 0;
	EnterCriticalSection(&g_eng.cs);
	d = g_eng.smfDiv;
	LeaveCriticalSection(&g_eng.cs);
	return d;
}

extern "C" __int64 VstMidiGetPlaySample(void)
{
	return g_eng.playSample;
}

extern "C" double VstMidiTailPadSec(void) { return (double)VST_TAIL_PAD_SEC; }

static int ClampLat(int d)
{
	if (d < 0) d = 0;
	if (d > SAMPLE_RATE * 2) d = SAMPLE_RATE * 2;
	return d;
}
static int MaxLat(int a, int b) { return a > b ? a : b; }

extern "C" void VstMidiSetReportedLatencySamples(int samples)
{
	if (samples < 0) samples = 0;
	if (samples > SAMPLE_RATE * 2) samples = SAMPLE_RATE * 2;
	g_reportedLatencySamples[VstIoSlot()] = samples;
}

extern "C" int VstMidiGetLatencySamples(void)
{
	int lat = 0;
	if (g_eng.effect) lat = MaxLat(lat, ClampLat(g_eng.effect->initialDelay));
	lat = MaxLat(lat, ClampLat(Vst3GetLatencySamples(g_eng.vst3)));
	if (g_eng.effectB) lat = MaxLat(lat, ClampLat(g_eng.effectB->initialDelay));
	if (g_eng.effectC) lat = MaxLat(lat, ClampLat(g_eng.effectC->initialDelay));
	lat = MaxLat(lat, ClampLat(Vst3GetLatencySamples(g_eng.vst3C)));
	if (g_eng.useEnsemble) {
		for (int s = 0; s < g_eng.mixCount; ++s) {
			if (g_eng.mix[s].effect)
				lat = MaxLat(lat, ClampLat(g_eng.mix[s].effect->initialDelay));
			lat = MaxLat(lat, ClampLat(Vst3GetLatencySamples(g_eng.mix[s].vst3)));
		}
	}
	if (lat > 0) return lat;
	return g_reportedLatencySamples[VstIoSlot()];
}

#ifndef KPIHOST32_BUILD

// ---------------------------------------------------------------------------
// Cross-architecture live parts
//
// The plug-in lives in whichever process matches its PE: x64 ogg loads x64
// SC-VA itself; a 32-bit copy goes to ogghost32 (and the reverse on an x86
// player used KpiHost32). The pipe carries only load/unload/editor: notes go
// through a MIDI ring and audio comes back through an audio ring.
// ---------------------------------------------------------------------------

extern KpiHost32Client g_kpiHost;

enum { LIVE_REMOTE_PREBUFFER = 512 };

struct LiveRemoteShm {
	HANDLE hAudioMap;
	HANDLE hMidiMap;
	HANDLE hWake;
	KPIHOST32_VstLiveAudioShm* audio;
	KPIHOST32_VstLiveMidiShm* midi;
	int parts;
	int primed; // 1 once the ring has reached LIVE_REMOTE_PREBUFFER
};

static LiveRemoteShm g_liveShm;
#ifndef KPIHOST32_BUILD
static HWND g_liveEdNotifyHwnd = NULL;
static HWND g_liveEdNotifyHwnd2 = NULL;
#endif

// The wave-out thread reads the rings while the UI thread can unload a part and
// unmap them, so the pointers themselves are published under this lock.
static SRWLOCK g_liveShmLock = SRWLOCK_INIT;

static float* LiveShmL(KPIHOST32_VstLiveAudioShm* s) { return (float*)(s + 1); }
static float* LiveShmR(KPIHOST32_VstLiveAudioShm* s)
{
	return LiveShmL(s) + s->capacity;
}

static void LiveRemoteCloseShm()
{
	AcquireSRWLockExclusive(&g_liveShmLock);
	LiveRemoteShm old = g_liveShm;
	g_liveShm.audio = NULL;
	g_liveShm.midi = NULL;
	g_liveShm.hWake = NULL;
	g_liveShm.hAudioMap = NULL;
	g_liveShm.hMidiMap = NULL;
	g_liveShm.primed = 0;
	ReleaseSRWLockExclusive(&g_liveShmLock);
	// Safe to release now: nobody can still be inside the ring, because every
	// reader holds the lock for as long as it touches these pointers.
	if (old.audio) UnmapViewOfFile(old.audio);
	if (old.hAudioMap) CloseHandle(old.hAudioMap);
	if (old.midi) UnmapViewOfFile(old.midi);
	if (old.hMidiMap) CloseHandle(old.hMidiMap);
	if (old.hWake) CloseHandle(old.hWake);
}

static int LiveRemoteOpenShm()
{
	if (g_liveShm.audio && g_liveShm.midi && g_liveShm.hWake) return 1;
	LiveRemoteCloseShm();
	if (!g_kpiHost.VstLiveAudioStart()) return 0;
	const SIZE_T audioBytes = sizeof(KPIHOST32_VstLiveAudioShm) +
		(SIZE_T)KPIHOST32_VST_LIVE_SHM_CAP * 2 * sizeof(float);
	const SIZE_T midiBytes = sizeof(KPIHOST32_VstLiveMidiShm) +
		(SIZE_T)KPIHOST32_VST_LIVE_MIDI_CAP * sizeof(KPIHOST32_VstLiveMidiEvent);
	LiveRemoteShm n = {};
	n.hAudioMap = OpenFileMappingW(FILE_MAP_ALL_ACCESS, FALSE,
		KPIHOST32_VST_LIVE_SHM_NAME);
	n.hMidiMap = OpenFileMappingW(FILE_MAP_ALL_ACCESS, FALSE,
		KPIHOST32_VST_LIVE_MIDI_SHM_NAME);
	n.hWake = OpenEventW(EVENT_MODIFY_STATE, FALSE,
		KPIHOST32_VST_LIVE_EVENT_NAME);
	if (n.hAudioMap)
		n.audio = (KPIHOST32_VstLiveAudioShm*)MapViewOfFile(
			n.hAudioMap, FILE_MAP_ALL_ACCESS, 0, 0, audioBytes);
	if (n.hMidiMap)
		n.midi = (KPIHOST32_VstLiveMidiShm*)MapViewOfFile(
			n.hMidiMap, FILE_MAP_ALL_ACCESS, 0, 0, midiBytes);
	if (!n.audio || !n.midi || !n.hWake) {
		if (n.audio) UnmapViewOfFile(n.audio);
		if (n.hAudioMap) CloseHandle(n.hAudioMap);
		if (n.midi) UnmapViewOfFile(n.midi);
		if (n.hMidiMap) CloseHandle(n.hMidiMap);
		if (n.hWake) CloseHandle(n.hWake);
		return 0;
	}
	AcquireSRWLockExclusive(&g_liveShmLock);
	n.parts = g_liveShm.parts;
	g_liveShm = n;
	ReleaseSRWLockExclusive(&g_liveShmLock);
	SetEvent(n.hWake);
	return 1;
}

static void LiveRemoteStop()
{
	g_kpiHost.VstLiveAudioStop();
	LiveRemoteCloseShm();
}

static void LiveRemoteMidiRaw(uint32_t portOrPart, DWORD msg)
{
	AcquireSRWLockExclusive(&g_liveShmLock);
	KPIHOST32_VstLiveMidiShm* m = g_liveShm.midi;
	if (!m || !m->capacity) { ReleaseSRWLockExclusive(&g_liveShmLock); return; }
	KPIHOST32_VstLiveMidiEvent* ev = (KPIHOST32_VstLiveMidiEvent*)(m + 1);
	const uint32_t cap = m->capacity;
	const uint32_t w = m->writePos;
	if (w - m->readPos < cap) { // else the host stopped draining
		ev[w & (cap - 1)].port = portOrPart;
		ev[w & (cap - 1)].msg = (uint32_t)msg;
		MemoryBarrier();
		InterlockedExchange((LONG*)&m->writePos, (LONG)(w + 1));
		if (g_liveShm.hWake) SetEvent(g_liveShm.hWake);
	}
	ReleaseSRWLockExclusive(&g_liveShmLock);
}

static void LiveRemoteMidi(int portIndex0to2, DWORD msg)
{
	if (portIndex0to2 < 0) portIndex0to2 = 0;
	if (portIndex0to2 > 2) portIndex0to2 = 2;
	LiveRemoteMidiRaw((uint32_t)portIndex0to2, msg);
}

static void LiveRemoteMidiToPart(int part1to32, DWORD msg)
{
	if (part1to32 < 1 || part1to32 > 32) return;
	LiveRemoteMidiRaw(0x80000000u | (uint32_t)part1to32, msg);
}

static int LiveRemoteEnsureForSong(void)
{
	if (g_liveShm.parts <= 0) return 0;
	if (g_liveShm.audio && g_liveShm.midi) return 1;
	return LiveRemoteOpenShm();
}

static LONG g_seenEditorCloseSeq = 0;
static LONG g_seenEdNotifySeq = 0;
static uint32_t g_seenEdOpenMask = 0;
static HANDLE g_edNotifyMap = NULL;
static KPIHOST32_VstLiveEdNotifyShm* g_edNotify = NULL;

static void LiveEdNotifyOpen(void)
{
	if (g_edNotify) return;
	/* Must be read-write: poll uses Interlocked* on seq/openMask. */
	g_edNotifyMap = OpenFileMappingW(FILE_MAP_ALL_ACCESS, FALSE, KPIHOST32_VST_LIVE_EDNOTIFY_NAME);
	if (!g_edNotifyMap) return;
	g_edNotify = (KPIHOST32_VstLiveEdNotifyShm*)MapViewOfFile(
		g_edNotifyMap, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(KPIHOST32_VstLiveEdNotifyShm));
	if (!g_edNotify) {
		CloseHandle(g_edNotifyMap);
		g_edNotifyMap = NULL;
	}
}

/* Caller should hold g_liveShmLock (shared or exclusive). */
static void LiveRemoteDeliverEditorClosedUnlocked(void)
{
	KPIHOST32_VstLiveAudioShm* s = g_liveShm.audio;
	if (!s) return;
	const LONG seq = (LONG)InterlockedCompareExchange((LONG*)&s->editorClosedSeq, 0, 0);
	if (seq == 0 || seq == g_seenEditorCloseSeq) return;
	g_seenEditorCloseSeq = seq;
	const int part = (int)s->editorClosedPart;
	const int prog = (int)s->editorClosedProg;
	if (part >= 1 && part <= 32) {
		if (g_liveEdNotifyHwnd && IsWindow(g_liveEdNotifyHwnd))
			PostMessageW(g_liveEdNotifyHwnd, WM_VST_LIVE_EDITOR_CLOSED,
				(WPARAM)part, (LPARAM)prog);
		if (g_liveEdNotifyHwnd2 && IsWindow(g_liveEdNotifyHwnd2))
			PostMessageW(g_liveEdNotifyHwnd2, WM_VST_LIVE_EDITOR_CLOSED,
				(WPARAM)part, (LPARAM)prog);
	}
}

static void LiveEdNotifyPoll(void)
{
	LiveEdNotifyOpen();
	if (!g_edNotify) return;
	const LONG seq = (LONG)InterlockedCompareExchange((LONG*)&g_edNotify->seq, 0, 0);
	const uint32_t mask = (uint32_t)InterlockedCompareExchange((LONG*)&g_edNotify->openMask, 0, 0);
	/* Only seq bumps mean a real close (NotifyEditorClosed). Mask-only diffs
	   fired false WM_VST_LIVE_EDITOR_CLOSED while HALion was still open →
	   GET_STATE mid-edit / PushDocToText → crash; also killed monitor drain. */
	if (seq == 0 || seq == g_seenEdNotifySeq) {
		g_seenEdOpenMask = mask;
		return;
	}
	g_seenEdNotifySeq = seq;
	g_seenEdOpenMask = mask;
	const int part = (int)g_edNotify->part;
	const int prog = (int)g_edNotify->prog;
	if (part >= 1 && part <= 32) {
		if (g_liveEdNotifyHwnd && IsWindow(g_liveEdNotifyHwnd))
			PostMessageW(g_liveEdNotifyHwnd, WM_VST_LIVE_EDITOR_CLOSED,
				(WPARAM)part, (LPARAM)prog);
		if (g_liveEdNotifyHwnd2 && IsWindow(g_liveEdNotifyHwnd2))
			PostMessageW(g_liveEdNotifyHwnd2, WM_VST_LIVE_EDITOR_CLOSED,
				(WPARAM)part, (LPARAM)prog);
	}
}

extern "C" void VstLivePollRemoteEditorClosed(void)
{
	LiveEdNotifyPoll();
	if (!g_liveShm.audio && g_liveShm.parts > 0)
		LiveRemoteOpenShm();
	if (!g_liveShm.audio) return;
	AcquireSRWLockShared(&g_liveShmLock);
	LiveRemoteDeliverEditorClosedUnlocked();
	ReleaseSRWLockShared(&g_liveShmLock);
}

// Adds the host's output on top of whatever the local parts produced.
static void LiveRemoteMix(float* L, float* R, int frames)
{
	if (g_liveShm.parts <= 0) return;
	if (!VstLiveAnyRemotePart()) return;
	AcquireSRWLockExclusive(&g_liveShmLock);
	KPIHOST32_VstLiveAudioShm* s = g_liveShm.audio;
	if (!s || !s->capacity) { ReleaseSRWLockExclusive(&g_liveShmLock); return; }
	const uint32_t need = (uint32_t)frames;
	const uint32_t want = g_liveShm.primed ? need : (uint32_t)LIVE_REMOTE_PREBUFFER;
	const int spins = g_liveShm.primed ? 20 : 300;
	for (int spin = 0; spin < spins; ++spin) {
		s = g_liveShm.audio;
		if (!s || !s->capacity) { ReleaseSRWLockExclusive(&g_liveShmLock); return; }
		if (s->writePos - s->readPos >= want) break;
		HANDLE wake = g_liveShm.hWake;
		ReleaseSRWLockExclusive(&g_liveShmLock);
		if (wake) SetEvent(wake);
		Sleep(1);
		AcquireSRWLockExclusive(&g_liveShmLock);
	}
	s = g_liveShm.audio;
	if (!s || !s->capacity) { ReleaseSRWLockExclusive(&g_liveShmLock); return; }
	const uint32_t cap = s->capacity;
	uint32_t r = s->readPos;
	uint32_t avail = s->writePos - r;
	if (avail > cap) avail = 0;
	const uint32_t n = (avail < need) ? avail : need;
	const float* sl = LiveShmL(s);
	const float* sr = LiveShmR(s);
	for (uint32_t i = 0; i < n; ++i) {
		const uint32_t idx = (r + i) & (cap - 1);
		L[i] += sl[idx];
		R[i] += sr[idx];
	}
	if (n) {
		MemoryBarrier();
		InterlockedExchange((LONG*)&s->readPos, (LONG)(r + n));
		g_liveShm.primed = 1;
	}
	if (g_liveShm.hWake) SetEvent(g_liveShm.hWake);
	/* Host32 editor X → SHM seq; also polled from UI timer (no audio = no mix). */
	LiveRemoteDeliverEditorClosedUnlocked();
	ReleaseSRWLockExclusive(&g_liveShmLock);
}

static int LiveRemoteLoad(int part1to32, const wchar_t* pluginPath, int isVst3)
{
	const int prevParts = g_liveShm.parts;
	if (prevParts > 0 && g_liveShm.audio) {
		/* Adding a part while SampleTank/HALion already live: do NOT tear SHM
		   or LiveAudioStop (that remapped rings and crashed 再生確認). */
		if (!g_kpiHost.VstLiveLoad((uint32_t)part1to32, pluginPath, isVst3 != 0))
			return -3;
		g_liveShm.parts = prevParts + 1;
		return 0;
	}
	// KpiHost32 tears the rings down while it loads; drop our views first so
	// we reopen the mapping the host creates afterwards.
	LiveRemoteCloseShm();
	g_liveShm.parts = prevParts;
	if (!g_kpiHost.VstLiveLoad((uint32_t)part1to32, pluginPath, isVst3 != 0)) {
		if (prevParts > 0)
			LiveRemoteOpenShm();
		g_liveShm.parts = prevParts;
		return -3;
	}
	if (!LiveRemoteOpenShm()) {
		g_kpiHost.VstLiveUnload((uint32_t)part1to32);
		g_liveShm.parts = prevParts;
		return -4;
	}
	g_liveShm.parts = prevParts + 1;
	return 0;
}

static void LiveRemoteUnload(int part1to32)
{
	const int last = (g_liveShm.parts <= 1);
	// Stop the host audio thread before closing the last plug-in: otherwise
	// KpiHost32's UI thread waits on g_eng.cs while the audio thread is inside
	// processReplacing, and the pipe never returns.
	if (last) LiveRemoteStop();
	if (!InterlockedCompareExchange(&g_liveShuttingDown, 0, 0))
		g_kpiHost.VstLiveUnload((uint32_t)part1to32);
	if (g_liveShm.parts > 0) --g_liveShm.parts;
	if (g_liveShm.parts == 0) LiveRemoteStop();
}

static int LiveRemoteActive() { return g_liveShm.parts > 0 && g_liveShm.audio != NULL; }

#else  // KPIHOST32_BUILD: the plug-ins are already in-process here

static void LiveRemoteMidi(int, DWORD) {}
static void LiveRemoteMidiToPart(int, DWORD) {}
static void LiveRemoteMix(float*, float*, int) {}
static void LiveRemoteUnload(int) {}
static int LiveRemoteActive() { return 0; }
static int LiveRemoteEnsureForSong(void) { return 0; }
extern "C" void VstLivePollRemoteEditorClosed(void) {}

#endif

// File .vst3 is a PE. A bundle folder is not, so PeArch is 0; look at Contents.
static int PlugFileArch(const wchar_t* path, int isVst3)
{
	if (!path || !*path) return 0;
	if (PathIsSoundFont(path)) return HostArch();
	const DWORD attr = GetFileAttributesW(path);
	if (attr == INVALID_FILE_ATTRIBUTES) return 0;
	if (!(attr & FILE_ATTRIBUTE_DIRECTORY))
		return PeArch(path);
	if (!isVst3) return 0;
	wchar_t p32[VST_PATH_CHARS], p64[VST_PATH_CHARS];
	JoinPath(p32, path, L"Contents\\x86-win");
	JoinPath(p64, path, L"Contents\\x86_64-win");
	const int has32 = DirExists(p32);
	const int has64 = DirExists(p64);
	if (has64 && has32) return HostArch();
	if (has64) return 64;
	if (has32) return 32;
	return 0;
}

extern "C" int VstLiveLoadPart(int part1to32,
	const wchar_t* pluginPath, int isVst3)
{
	if (part1to32 < 1 || part1to32 > 32 || !pluginPath) return -1;
	EnterCriticalSection(&LiveEng().cs);
	LivePart& p = LiveEng().live[part1to32 - 1];
	const int wasRemote = p.remote;
	LeaveCriticalSection(&LiveEng().cs);
#ifndef KPIHOST32_BUILD
	/* Stop remote audio only when THIS was the sole remote part. Stopping while
	   other remotes (SampleTank) stay loaded remaps SHM and crashes preview. */
	if (wasRemote && g_liveShm.parts <= 1)
		LiveRemoteStop();
#endif
	/* Local editor: sync close before destroy (zombie SC-VA UI / Home clicks).
	   Remote: do NOT Post async EDITOR_CLOSE — it races the next Load and can
	   close the brand-new HALion window (empty MediaBay / "0 programs"). Host32
	   Sync UNLOAD closes the editor on its UI thread before destroy. */
	if (!wasRemote)
		VstLiveEditorClose(part1to32);
	EnterCriticalSection(&LiveEng().cs);
	LivePart& p2 = LiveEng().live[part1to32 - 1];
	CloseEffect(p2.module, p2.effect);
	Vst3Close(p2.vst3); p2.vst3 = NULL;
	p2.isMulti = 0;
	p2.remote = 0;
	p2.sendCh = -1;
	p2.prog = -1;
	p2.path[0] = 0;
	p2.edWnd = NULL;
	LeaveCriticalSection(&LiveEng().cs);
	if (wasRemote) LiveRemoteUnload(part1to32);

	wchar_t loadPath[VST_PATH_CHARS];
	SafeCopy(loadPath, VST_PATH_CHARS, pluginPath);
	int loadVst3 = isVst3;
	if (!loadVst3 && EqExt(loadPath, L".vst3"))
		loadVst3 = 1;
#ifndef KPIHOST32_BUILD
	// 本体（x64）と違うアーキは x86 の ogghost32（プロジェクト KpiHost32）へ。
	// SC-VA は HostArch のスタブ（C:\Roland VS\64 等）へ寄せてから判定する。
	// パイプがホスト起動まで待つので、オーディオロックの外でスロット状態を更新する。
	if (!loadVst3 && PathLooksLikeScVa(pluginPath)) {
		wchar_t resolved[VST_PATH_CHARS];
		if (ResolveRolandScVaPath(pluginPath, resolved, VST_PATH_CHARS, HostArch()) &&
			resolved[0])
			SafeCopy(loadPath, VST_PATH_CHARS, resolved);
	}
	const int arch = PlugFileArch(loadPath, loadVst3);
	if (arch != HostArch()) {
		const int rc = LiveRemoteLoad(part1to32, loadPath, loadVst3);
		EnsLog(L"LiveLoad part=%d remote rc=%d arch=%d vst3=%d path=%s",
			part1to32, rc, arch, loadVst3, loadPath);
		if (rc == 0) {
			EnterCriticalSection(&LiveEng().cs);
			LivePart& rp = LiveEng().live[part1to32 - 1];
			rp.remote = 1;
			rp.isMulti = LiveIsMultiPath(loadPath);
			/* Dedicated: keep the song's MIDI channel. sendCh=0 folded Groove
			   Agent drums (ch10) onto ch1 and the kit stayed silent. */
			rp.sendCh = -1;
			rp.prog = -1;
			wcsncpy_s(rp.path, loadPath, _TRUNCATE);
			LeaveCriticalSection(&LiveEng().cs);
			return 0;
		}
		/* x86 本体+x64 プラグインも、x64 本体+x86 プラグインも、失敗したら
		   ローカル LoadLibrary しない（PE マシンが違うと DllMain で止まる）。 */
		if (arch != 0)
			return rc;
	}
#endif
	pluginPath = loadPath;
	isVst3 = loadVst3;

	Vst3Inst* vst3 = NULL;
	HMODULE module = NULL;
	AEffect* effect = NULL;
	int ok = 0;
	int prog = -1;
	if (isVst3) {
		vst3 = Vst3Open(pluginPath);
		ok = Vst3IsOk(vst3);
		if (!ok) { Vst3Close(vst3); vst3 = NULL; }
		if (ok) {
			const int nprog = Vst3ProgramCount(vst3);
			const int factory = IsFactoryRompler(pluginPath, pluginPath);
			int setFirst = 0;
			if (nprog > 0) {
				if (NeedsUserPatch(pluginPath, pluginPath) && !factory)
					setFirst = 0;
				else if (nprog <= LIVE_FACTORY_PROG_MAX || factory)
					setFirst = 1;
			}
			if (setFirst) {
				Vst3SetProgram(vst3, 0);
				prog = 0;
			}
			if (!Vst3IsInstrument(vst3)) {
				Vst3Close(vst3);
				vst3 = NULL;
				ok = 0;
			}
		}
	} else {
		ok = LoadVst2(pluginPath, module, effect);
	}

	EnterCriticalSection(&LiveEng().cs);
	if (ok) {
		p.vst3 = vst3;
		p.module = module;
		p.effect = effect;
		p.prog = prog;
		p.isMulti = LiveIsMultiPath(pluginPath);
		p.sendCh = -1;
		wcsncpy_s(p.path, pluginPath, _TRUNCATE);
		vst3 = NULL;
		module = NULL;
		effect = NULL;
	}
	LeaveCriticalSection(&LiveEng().cs);
	if (!ok) {
		if (vst3) Vst3Close(vst3);
		if (effect || module) CloseEffect(module, effect);
		return -2;
	}
	return 0;
}

enum { LIVE_PEND_SYSEX_EVENTS = 32 };

static DWORD LiveSendMsg(const LivePart& p, DWORD msg);
static DWORD LiveOverlayMsg(const LivePart& p, DWORD msg);

static void LivePendPush(LivePart& p, DWORD msg)
{
	LivePending& q = p.pend;
	if (q.count >= LIVE_PEND_EVENTS) { ++q.lostEvents; return; }
	q.ev[q.count].msg = msg;
	q.ev[q.count].sysexOff = -1;
	q.ev[q.count].sysexLen = 0;
	++q.count;
}

static void LivePendPushSysex(LivePart& p, const BYTE* data, int bytes)
{
	LivePending& q = p.pend;
	if (q.count >= LIVE_PEND_EVENTS ||
		bytes <= 0 || q.sysexUsed + bytes > LIVE_PEND_SYSEX_BYTES) {
		++q.lostSysex;
		return;
	}
	memcpy(q.sysex + q.sysexUsed, data, (size_t)bytes);
	q.ev[q.count].msg = 0;
	q.ev[q.count].sysexOff = q.sysexUsed;
	q.ev[q.count].sysexLen = bytes;
	q.sysexUsed += bytes;
	++q.count;
}

// One dispatcher call for the whole block, notes and sysex together, in the
// order they arrived.
static void LivePendFlush(LivePart& p)
{
	LivePending& q = p.pend;
	if (!q.count) return;
	if (p.effect && p.effect->dispatcher) {
		LiveDllDirFromEffect(p.effect);
		const int pi = (int)(&p - LiveEng().live);
		VstPendBuf& buf = g_livePend[(pi >= 0 && pi < 32) ? pi : 0];
		buf.block.reserved = 0;
		int n = 0, nsx = 0;
		for (int i = 0; i < q.count; ++i) {
			if (q.ev[i].sysexOff >= 0) {
				if (nsx >= VST_PEND_SX || n >= VST_PEND_N) continue;
				VstMidiSysexEvent& s = buf.sx[nsx];
				ZeroMemory(&s, sizeof(s));
				s.type = kVstSysExType;
				s.byteSize = sizeof(VstMidiSysexEvent);
				s.dumpBytes = (VstInt32)q.ev[i].sysexLen;
				s.sysexDump = (char*)(q.sysex + q.ev[i].sysexOff);
				buf.block.events[n++] = (VstEvent*)&s;
				++nsx;
				continue;
			}
			if (n >= VST_PEND_N) break;
			VstMidiEvent& m = buf.me[n];
			ZeroMemory(&m, sizeof(m));
			m.type = kVstMidiType;
			m.byteSize = sizeof(VstMidiEvent);
			m.flags = kVstMidiEventIsRealtime;
			m.midiData[0] = (char)(q.ev[i].msg & 0xff);
			m.midiData[1] = (char)((q.ev[i].msg >> 8) & 0x7f);
			m.midiData[2] = (char)((q.ev[i].msg >> 16) & 0x7f);
			buf.block.events[n] = (VstEvent*)&m;
			++n;
		}
		buf.block.numEvents = n;
		if (n) {
			__try { p.effect->dispatcher(p.effect, effProcessEvents, 0, 0, &buf.block, 0); }
			__except (EXCEPTION_EXECUTE_HANDLER) {}
		}
	}
	if (p.vst3) {
		for (int i = 0; i < q.count; ++i) {
			if (q.ev[i].sysexOff >= 0) continue;
			Vst3MidiShort(p.vst3, LiveOverlayMsg(p, q.ev[i].msg), 0);
		}
	}
	q.count = 0;
	q.sysexUsed = 0;
}

// Channel-mode messages only: CC64=0 (sustain off), CC120 (all sound off),
// CC123 (all notes off). Data bytes live in bits 8..15 / 16..23, so a wrong
// shift here silently turns into Bank Select MSB and retunes the part.
static void LivePanicPart(LivePart& p)
{
	if (!p.effect && !p.vst3) return;
	// Drop anything still queued: it is stale the moment we panic, and a
	// note-on left in there would start a voice right after the all-notes-off.
	p.pend.count = 0;
	p.pend.sysexUsed = 0;
	/* Kit CC120 goes through MapMidiCc and retunes the MediaBay state.
	   Voices are cleared by Vst3ReleaseNotes, not channel mode. */
	if (p.vst3 && NeedsUserPatch(p.path, p.path))
		return;
	for (int ch = 0; ch < 16; ++ch) {
		LivePendPush(p, (DWORD)((0xb0 | ch) | (64 << 8) | (0 << 16)));
		LivePendPush(p, (DWORD)((0xb0 | ch) | (120 << 8)));
		LivePendPush(p, (DWORD)((0xb0 | ch) | (123 << 8)));
	}
	/* Do not process() while the UI thread holds g_eng.cs on the way out —
	   Groove Agent removed() then waits for the audio thread that is waiting
	   on this same lock. */
	if (InterlockedCompareExchange(&g_liveShuttingDown, 0, 0))
		return;
	// Panic also runs while unloading, where no render follows, so push it out
	// and give the plug-in the process call that acts on it.
	LivePendFlush(p);
	PumpSilent(p.effect, p.vst3, 1);
}

static void LivePanicRemote()
{
	if (!LiveRemoteActive()) return;
	for (int port = 0; port < 3; ++port)
		for (int ch = 0; ch < 16; ++ch) {
			LiveRemoteMidi(port, (DWORD)((0xb0 | ch) | (64 << 8)));
			LiveRemoteMidi(port, (DWORD)((0xb0 | ch) | (120 << 8)));
			LiveRemoteMidi(port, (DWORD)((0xb0 | ch) | (123 << 8)));
		}
}

/* 曲頭。CC121 でコントローラを戻し、音量は 127。CC120 は出さない
   （all sound off のまま次の NoteOn まで黙る音源がある）。 */
static void LiveSongResetPart(LivePart& p)
{
	if (!p.effect && !p.vst3 && !p.remote) return;
	/* Groove Agent / HALion: CC121 empties the kit. CC120 leaves some
	   plugs silent until a later replay — do not send either here. */
	if (p.vst3 && NeedsUserPatch(p.path, p.path)) {
		/* CC121 empties the kit. Voices are stopped by note-off in
		   VstLiveReleaseSoundingNotes, not by channel mode. */
		p.pend.count = 0;
		p.pend.sysexUsed = 0;
		return;
	}
	p.pend.count = 0;
	p.pend.sysexUsed = 0;
	/* CC121 はバンクセレクトも 0 に戻す。SC-VA はそこで全パートが Piano 1 になり、
	   続く曲の PC が同じ処理に飲み込まれると、2回目以降はずっとピアノになる。
	   マルチはノートの残りだけ切る。 */
	const int keepTone = (p.isMulti || DetectMultiTimbralName(p.path) || PathLooksLikeScVa(p.path)) ? 1 : 0;
	for (int ch = 0; ch < 16; ++ch) {
		if (!keepTone)
			LivePendPush(p, (DWORD)((0xb0 | ch) | (121 << 8)));
		else
			LivePendPush(p, (DWORD)((0xb0 | ch) | (123 << 8)));
		LivePendPush(p, (DWORD)((0xb0 | ch) | (7 << 8) | (127 << 16)));
		LivePendPush(p, (DWORD)((0xb0 | ch) | (11 << 8) | (127 << 16)));
	}
	LivePendFlush(p);
	PumpSilent(p.effect, p.vst3, 4);
}

static void LiveSongResetRemote()
{
	if (!LiveRemoteActive()) return;
	int keepTone = 0;
	for (int i = 0; i < 32; ++i) {
		const LivePart& p = LiveEng().live[i];
		if (!p.remote) continue;
		if (p.isMulti || DetectMultiTimbralName(p.path) || PathLooksLikeScVa(p.path))
			keepTone = 1;
	}
	for (int port = 0; port < 3; ++port)
		for (int ch = 0; ch < 16; ++ch) {
			LiveRemoteMidi(port, (DWORD)((0xb0 | ch) | ((keepTone ? 123 : 121) << 8)));
			LiveRemoteMidi(port, (DWORD)((0xb0 | ch) | (7 << 8) | (127 << 16)));
			LiveRemoteMidi(port, (DWORD)((0xb0 | ch) | (11 << 8) | (127 << 16)));
		}
}

// Live input monitor. Written from the audio thread as events are handed to
// the plug-ins and read by the UI timer, so the values are deliberately just
// interlocked scalars rather than a locked snapshot.
struct LiveActEntry {
	volatile LONG down[4]; // bit n of down[n/32] = note n is held
	volatile LONG note;
	volatile LONG vel;
	volatile LONG tick;
	volatile LONG seen;
};

static LiveActEntry g_liveAct[48]; // 3 ports x 16 channels
static wchar_t g_liveSysexText[160];
static volatile LONG g_liveSysexTick;
static volatile LONG g_liveSysexSeen;

static __declspec(thread) int tls_skipLiveAct = 0;

extern "C" void VstLiveActSuppress(int on)
{
	tls_skipLiveAct = on ? 1 : 0;
}

static void LiveActTrack(int port, DWORD msg)
{
	if (tls_skipLiveAct) return;
	const int idx = port * 16 + (int)(msg & 15);
	if (idx < 0 || idx >= 48) return;
	LiveActEntry& a = g_liveAct[idx];
	const int type = (int)(msg & 0xf0);
	const int d1 = (int)((msg >> 8) & 0x7f);
	const int d2 = (int)((msg >> 16) & 0x7f);
	if (type == 0x90 && d2) {
		InterlockedOr(&a.down[d1 >> 5], (LONG)(1u << (d1 & 31)));
		InterlockedExchange(&a.note, d1);
		InterlockedExchange(&a.vel, d2);
	} else if (type == 0x80 || type == 0x90) {
		InterlockedAnd(&a.down[d1 >> 5], (LONG)~(1u << (d1 & 31)));
	} else if (type == 0xb0 && (d1 == 120 || d1 == 123)) {
		for (int i = 0; i < 4; ++i) InterlockedExchange(&a.down[i], 0);
	}
	InterlockedExchange(&a.tick, (LONG)GetTickCount());
	InterlockedExchange(&a.seen, 1);
}

extern "C" void VstLiveActObserve(int port, DWORD msg)
{
	if (port < 0) port = 0;
	if (port > 2) port = 2;
	LiveActTrack(port, msg);
}

static void LiveActReset()
{
	for (int i = 0; i < 48; ++i)
		for (int b = 0; b < 4; ++b) InterlockedExchange(&g_liveAct[i].down[b], 0);
}

/* Timed taps sit here for the whole prefetch depth (seconds, not milliseconds),
   so the FIFO has to hold a dense song's events for that long or Note Offs get
   dropped on the floor. */
enum { LIVE_TAP_SHORT_N = 8192, LIVE_TAP_SX_N = 256, LIVE_TAP_SX_B = 2048 };
/* due < 0 = play-as-soon-as-seen (hardware MIDI in / monitor keyboard).
   due >= 0 = the frame this message is heard at, so a renderer that runs
   seconds ahead of the speakers can still be drawn in time. */
struct LiveTapShort { BYTE port; DWORD msg; __int64 due; };
static LiveTapShort g_liveTapShort[LIVE_TAP_SHORT_N];
static volatile LONG g_liveTapShortW = 0;
static volatile LONG g_liveTapShortR = 0;
struct LiveTapSx { BYTE port; unsigned short len; __int64 due; BYTE d[LIVE_TAP_SX_B]; };
static LiveTapSx g_liveTapSx[LIVE_TAP_SX_N];
static volatile LONG g_liveTapSxW = 0;
static volatile LONG g_liveTapSxR = 0;

extern "C" void VstLiveTapPushShortAt(int portIndex0to2, DWORD shortMsg, __int64 dueFrame)
{
	if (portIndex0to2 < 0) portIndex0to2 = 0;
	if (portIndex0to2 > 2) portIndex0to2 = 2;
	const LONG w = g_liveTapShortW;
	if ((LONG)(w - g_liveTapShortR) >= LIVE_TAP_SHORT_N - 1) return;
	const int i = (int)(w & (LIVE_TAP_SHORT_N - 1));
	g_liveTapShort[i].port = (BYTE)portIndex0to2;
	g_liveTapShort[i].msg = shortMsg;
	g_liveTapShort[i].due = dueFrame;
	MemoryBarrier();
	g_liveTapShortW = w + 1;
}

extern "C" void VstLiveTapPushShort(int portIndex0to2, DWORD shortMsg)
{
	VstLiveTapPushShortAt(portIndex0to2, shortMsg, -1);
}

/* Timed entries whose frame never arrives (stop/seek) would wedge the FIFO. */
extern "C" void VstLiveTapFlush(void)
{
	g_liveTapShortR = g_liveTapShortW;
	g_liveTapSxR = g_liveTapSxW;
}

extern "C" void VstLiveTapPushSysexAt(int portIndex0to2, const unsigned char* data, int bytes, __int64 dueFrame)
{
	if (!data || bytes < 2) return;
	if (portIndex0to2 < 0) portIndex0to2 = 0;
	if (portIndex0to2 > 2) portIndex0to2 = 2;
	if (bytes > LIVE_TAP_SX_B) bytes = LIVE_TAP_SX_B;
	const LONG w = g_liveTapSxW;
	if ((LONG)(w - g_liveTapSxR) >= LIVE_TAP_SX_N - 1) return;
	const int i = (int)(w & (LIVE_TAP_SX_N - 1));
	g_liveTapSx[i].port = (BYTE)portIndex0to2;
	g_liveTapSx[i].len = (unsigned short)bytes;
	g_liveTapSx[i].due = dueFrame;
	memcpy(g_liveTapSx[i].d, data, (size_t)bytes);
	MemoryBarrier();
	g_liveTapSxW = w + 1;
}

extern "C" void VstLiveTapPushSysex(int portIndex0to2, const unsigned char* data, int bytes)
{
	VstLiveTapPushSysexAt(portIndex0to2, data, bytes, -1);
}

extern "C" int VstLiveTapStealShortsDue(__int64 nowFrame, BYTE* ports, DWORD* msgs, int maxCount)
{
	if (!ports || !msgs || maxCount < 1) return 0;
	int n = 0;
	LONG r = g_liveTapShortR;
	const LONG w = g_liveTapShortW;
	while (n < maxCount && r != w) {
		const int i = (int)(r & (LIVE_TAP_SHORT_N - 1));
		const __int64 due = g_liveTapShort[i].due;
		/* FIFO order is also chronological, so the first not-yet-audible
		   entry ends this drain — later ones cannot be due either. */
		if (due >= 0 && nowFrame >= 0 && due > nowFrame) break;
		ports[n] = g_liveTapShort[i].port;
		msgs[n] = g_liveTapShort[i].msg;
		++n;
		++r;
	}
	MemoryBarrier();
	g_liveTapShortR = r;
	return n;
}

extern "C" int VstLiveTapStealShorts(BYTE* ports, DWORD* msgs, int maxCount)
{
	return VstLiveTapStealShortsDue(-1, ports, msgs, maxCount);
}

extern "C" int VstLiveTapStealSysexDue(__int64 nowFrame, int* portIndex0to2, unsigned char* data, int maxBytes)
{
	if (!portIndex0to2 || !data || maxBytes < 1) return 0;
	const LONG r = g_liveTapSxR;
	if (r == g_liveTapSxW) return 0;
	const int i = (int)(r & (LIVE_TAP_SX_N - 1));
	const __int64 due = g_liveTapSx[i].due;
	if (due >= 0 && nowFrame >= 0 && due > nowFrame) return 0;
	int n = (int)g_liveTapSx[i].len;
	if (n > maxBytes) n = maxBytes;
	*portIndex0to2 = (int)g_liveTapSx[i].port;
	if (n > 0) memcpy(data, g_liveTapSx[i].d, (size_t)n);
	MemoryBarrier();
	g_liveTapSxR = r + 1;
	return n;
}

extern "C" int VstLiveTapStealSysex(int* portIndex0to2, unsigned char* data, int maxBytes)
{
	return VstLiveTapStealSysexDue(-1, portIndex0to2, data, maxBytes);
}

extern "C" int VstLiveActivity(int part1to32, struct VstLiveActInfo* out)
{
	if (!out || part1to32 < 1 || part1to32 > 48) return 0;
	const LiveActEntry& a = g_liveAct[part1to32 - 1];
	int held = 0;
	for (int b = 0; b < 4; ++b) {
		const unsigned w = (unsigned)a.down[b];
		out->mask[b] = w;
		for (unsigned bit = w; bit; bit &= bit - 1) ++held;
	}
	out->held = held;
	out->note = (int)a.note;
	out->vel = (int)a.vel;
	out->ageMs = a.seen ? (int)(GetTickCount() - (DWORD)a.tick) : -1;
	return 1;
}

extern "C" int VstLiveSysexInfo(wchar_t* out, int chars, int* ageMs)
{
	if (!out || chars <= 0) return 0;
	out[0] = 0;
	if (!InterlockedCompareExchange(&g_liveSysexSeen, 0, 0)) {
		if (ageMs) *ageMs = -1;
		return 0;
	}
	wcsncpy_s(out, chars, g_liveSysexText, _TRUNCATE);
	if (ageMs) *ageMs = (int)(GetTickCount() - (DWORD)g_liveSysexTick);
	return 1;
}

// Names the resets everyone actually sends; anything else is shown raw.
static void LiveSysexDescribe(const unsigned char* d, int n)
{
	const wchar_t* known = NULL;
	if (n >= 6 && d[0] == 0xf0 && d[1] == 0x7e && d[3] == 0x09) {
		if (d[4] == 0x01) known = L"GM1 On";
		else if (d[4] == 0x03) known = L"GM2 On";
		else if (d[4] == 0x02) known = L"GM Off";
	} else if (n >= 10 && d[0] == 0xf0 && d[1] == 0x41 && d[3] == 0x42 &&
		d[4] == 0x12 && d[5] == 0x40 && d[6] == 0x00 && d[7] == 0x7f) {
		known = L"GS Reset";
	} else if (n >= 8 && d[0] == 0xf0 && d[1] == 0x43 && d[3] == 0x4c &&
		d[4] == 0x00 && d[5] == 0x00 && d[6] == 0x7e) {
		known = L"XG On";
	} else if (n >= 2 && d[0] == 0xf0 && d[1] == 0x41) {
		known = L"Roland";
	} else if (n >= 2 && d[0] == 0xf0 && d[1] == 0x43) {
		known = L"Yamaha";
	}
	wchar_t head[64] = {};
	const int show = n < 5 ? n : 5;
	for (int i = 0; i < show; ++i) {
		wchar_t b[8];
		_snwprintf_s(b, _TRUNCATE, i ? L" %02X" : L"%02X", d[i]);
		wcsncat_s(head, b, _TRUNCATE);
	}
	if (known)
		_snwprintf_s(g_liveSysexText, _TRUNCATE, L"%s (%dB: %s%s)", known, n,
			head, n > show ? L" …" : L"");
	else
		_snwprintf_s(g_liveSysexText, _TRUNCATE, L"SysEx %dB: %s%s", n, head,
			n > show ? L" …" : L"");
	InterlockedExchange(&g_liveSysexTick, (LONG)GetTickCount());
	InterlockedExchange(&g_liveSysexSeen, 1);
}

extern "C" void VstLiveAllNotesOff()
{
	EnterCriticalSection(&g_eng.cs);
	for (int i = 0; i < 32; ++i) LivePanicPart(LiveEng().live[i]);
	LeaveCriticalSection(&g_eng.cs);
	LiveActReset();
	LivePanicRemote();
}

extern "C" void VstLiveReleaseSoundingNotes(void)
{
	if (InterlockedCompareExchange(&g_liveShuttingDown, 0, 0))
		return;
	if (VstLiveShouldAbortProcess())
		return;
	Vst3Inst* v3[32];
	int drum[32];
	int n3 = 0;
	EnterCriticalSection(&g_eng.cs);
	for (int i = 0; i < 32; ++i) {
		LivePart& p = LiveEng().live[i];
		if (!p.vst3 || n3 >= 32) continue;
		v3[n3] = p.vst3;
		drum[n3] = NeedsUserPatch(p.path, p.path) ? 1 : 0;
		++n3;
	}
	LeaveCriticalSection(&g_eng.cs);
	/* process() must not run while g_eng.cs is held.
	   Drum kits ignore note-off, so only discard the tail. */
	for (int i = 0; i < n3; ++i) {
		if (drum[i])
			Vst3DrainUntilQuiet(v3[i], 345);
		else
			Vst3ReleaseNotes(v3[i]);
	}
}

extern "C" void VstLiveResetPartsForPlay(void)
{
	EnterCriticalSection(&g_eng.cs);
	for (int i = 0; i < 32; ++i)
		LiveSongResetPart(LiveEng().live[i]);
	LeaveCriticalSection(&g_eng.cs);
	LiveSongResetRemote();
}

/* Host UI has no SMF GS Reset. SC-VA stays silent on notes until it gets one.
   Song play is fine because the MID carries GS. Do not send this to VST3. */
extern "C" void VstLiveWakeHostVst2(void)
{
	static const BYTE gsReset[] = {
		0xf0, 0x41, 0x10, 0x42, 0x12, 0x40, 0x00, 0x7f, 0x00, 0x41, 0xf7
	};
	EnterCriticalSection(&g_eng.cs);
	for (int i = 0; i < 32; ++i) {
		LivePart& p = LiveEng().live[i];
		if (!p.effect || p.vst3) continue;
		LivePendPushSysex(p, gsReset, (int)sizeof(gsReset));
		BYTE rhy[11], map2[11];
		GsFillRhythmDt1(rhy, 0x40);
		GsFillRhythmDt1Map2(map2, 0x40);
		LivePendPushSysex(p, rhy, 11);
		LivePendPushSysex(p, map2, 11);
		LivePendFlush(p);
		PumpSilent(p.effect, NULL, 8);
	}
	LeaveCriticalSection(&g_eng.cs);
}

/* Soft-closed SampleTank keeps IPlugView on this hidden HWND until unload. */
static HWND g_liveSoftHiddenWnd[33];

extern "C" void VstLiveUnloadPart(int part1to32)
{
	if (part1to32 < 1 || part1to32 > 32) return;
	if (LiveAbandonNow()) {
		{
			const LivePart& q = LiveEng().live[part1to32 - 1];
			if (q.vst3 || q.effect || q.module)
				InterlockedExchange(&g_liveLeftMapped, 1);
		}
		if (TryEnterCriticalSection(&g_eng.cs)) {
			LivePart& p = LiveEng().live[part1to32 - 1];
			p.vst3 = NULL;
			p.effect = NULL;
			p.module = NULL;
			p.isMulti = 0;
			p.remote = 0;
			p.edWnd = NULL;
			LeaveCriticalSection(&g_eng.cs);
		}
		return;
	}
	int wasRemote = 0;
	EnterCriticalSection(&g_eng.cs);
	wasRemote = LiveEng().live[part1to32 - 1].remote;
	LeaveCriticalSection(&g_eng.cs);
#ifndef KPIHOST32_BUILD
	// effEditClose / effClose while KpiHost32 is inside processReplacing is
	// the usual "close the host and it hangs" path. Stop that thread first.
	if (wasRemote && g_liveShm.parts <= 1)
		LiveRemoteStop();
#endif
	/* Local: sync editor close. Remote: Sync UNLOAD on Host32 closes the editor
	   — avoid async EDITOR_CLOSE racing a following LoadPart. */
	if (!wasRemote)
		VstLiveEditorClose(part1to32);
	HMODULE dropMod = NULL;
	AEffect* dropFx = NULL;
	Vst3Inst* dropV3 = NULL;
	EnterCriticalSection(&g_eng.cs);
	LivePanicPart(LiveEng().live[part1to32 - 1]);
	LivePart& p = LiveEng().live[part1to32 - 1];
	wasRemote = p.remote;
	dropMod = p.module; p.module = NULL;
	dropFx = p.effect; p.effect = NULL;
	dropV3 = p.vst3; p.vst3 = NULL;
	p.isMulti = 0;
	p.remote = 0;
	p.edWnd = NULL;
	p.path[0] = 0;
	LeaveCriticalSection(&g_eng.cs);
	if (LiveAbandonNow()) {
		if (dropMod || dropFx || dropV3)
			InterlockedExchange(&g_liveLeftMapped, 1);
		dropMod = NULL;
		dropFx = NULL;
		dropV3 = NULL;
	} else {
		CloseEffect(dropMod, dropFx);
		Vst3Close(dropV3);
	}
	/* Soft-close left a hidden host HWND. DestroyWindow walks Groove Agent's
	   FrameWindowClass and hangs — leftover ogg.exe. Keep it hidden. */
	{
		HWND orphan = g_liveSoftHiddenWnd[part1to32];
		g_liveSoftHiddenWnd[part1to32] = NULL;
		if (orphan && IsWindow(orphan)) {
			SetWindowLongPtrW(orphan, GWLP_USERDATA, 0);
			ShowWindow(orphan, SW_HIDE);
			EnableWindow(orphan, FALSE);
		}
	}
	if (wasRemote) LiveRemoteUnload(part1to32);
#ifndef KPIHOST32_BUILD
	if (wasRemote && g_liveShm.parts > 0 &&
		!InterlockedCompareExchange(&g_liveShuttingDown, 0, 0))
		LiveRemoteOpenShm();
#endif
}

extern "C" void VstLiveEditorCloseAllRemote(void)
{
#ifndef KPIHOST32_BUILD
	if (InterlockedCompareExchange(&g_liveShuttingDown, 0, 0))
		return;
	/* Do not launch KpiHost32 on the way out. If it is already up, close its
	   editors; leaving them open keeps the host process, and the exe, alive. */
	if (!g_kpiHost.IsConnected())
		return;
	(void)g_kpiHost.VstLiveEditorCloseAll();
#endif
}

static BOOL CALLBACK LiveDestroyLeftoverEditorWnd(HWND h, LPARAM)
{
	DWORD pid = 0;
	GetWindowThreadProcessId(h, &pid);
	if (pid != GetCurrentProcessId()) return TRUE;
	wchar_t cls[80] = {};
	if (!GetClassNameW(h, cls, 80)) return TRUE;
	if (_wcsicmp(cls, L"OggVstLiveEditor") == 0
		|| _wcsicmp(cls, L"OggVstLiveFxEditor") == 0) {
		ShowWindow(h, SW_HIDE);
		EnableWindow(h, FALSE);
		return TRUE;
	}
	/* Groove Agent / HALion / VSTGUI / JUCE frames: Hide only.
	   DestroyWindow runs their WndProc and hangs like IPlugView::removed. */
	if (wcsstr(cls, L"FrameWindowClass") != NULL
		|| wcsstr(cls, L"VSTGUI") != NULL
		|| wcsstr(cls, L"JUCE") != NULL
		|| wcsstr(cls, L"Steinberg") != NULL)
		ShowWindow(h, SW_HIDE);
	return TRUE;
}

extern "C" void VstLivePrepareAppExit(void)
{
	InterlockedExchange(&g_liveShuttingDown, 1);
	/* Do not abandon yet. Shutdown joins the audio thread, then either
	   really closes the plug-ins or abandons only if that thread is stuck. */
}

extern "C" void VstLiveShutdown(void)
{
	VstLiveAbandonHostPlugins(1);
#ifndef KPIHOST32_BUILD
	VstLiveEditorOpenCancelPending();
	InterlockedExchange(&g_liveShuttingDown, 1);
	/* Audio threads first. Unload while process() holds g_eng.cs deadlocks
	   Groove Agent IPlugView::removed and leaves the exe running. */
	VstLiveMonitorStop();
	if (g_vstHostDlg)
		g_vstHostDlg->StopAudio();
	/* Real effClose / terminate only after process() has returned.
	   A stuck audio thread still abandons, so we do not close into it. */
	if (g_vstHostDlg && g_vstHostDlg->AudioThreadAlive())
		VstLiveAbandonHostPlugins(1);
	else
		VstLiveAbandonHostPlugins(0);
	LiveRemoteStop();
	g_liveShm.parts = 0;
#endif
	/* Tear down Steinberg frames BEFORE any plugin destructor. SC-VA
	   effClose never returns; if we UnloadPart first, AgentFrameWindowClass
	   stays and DoModal never ends. */
	for (int i = 1; i <= 32; ++i)
		VstLiveEditorClose(i);
	EnumWindows(LiveDestroyLeftoverEditorWnd, 0);
	for (int i = 1; i <= 32; ++i) {
		for (int sl = 0; sl < 2; ++sl)
			VstLiveUnloadFx(i, sl);
		VstLiveUnloadPart(i);
	}
	EnumWindows(LiveDestroyLeftoverEditorWnd, 0);
#ifndef KPIHOST32_BUILD
	if (InterlockedCompareExchange(&g_appExiting, 0, 0))
		g_kpiHost.RecycleHost();
	else {
		VstLiveAbandonHostPlugins(0);
		InterlockedExchange(&g_liveShuttingDown, 0);
	}
#endif
}

static int LivePartFreeForProbe(int part0)
{
	const LivePart& p = LiveEng().live[part0];
	return (!p.effect && !p.vst3 && !p.remote && !p.module && !p.edWnd) ? 1 : 0;
}

static double PeakOf(const float* l, const float* r, int n)
{
	double peak = 0.0;
	for (int i = 0; i < n; ++i) {
		const double a = fabs((double)l[i]), b = fabs((double)r[i]);
		if (a > peak) peak = a;
		if (b > peak) peak = b;
	}
	return peak;
}

// A part hosted in this process can be driven and rendered on its own, which
// keeps the measurement clean no matter what else is loaded. Note that feeding
// the note through VstLiveMidiShort would be wrong here: that routes by port,
// so during a rescan the note lands on whichever part owns the port instead of
// the one being tested.
static double LiveProbeLocal(int part1to32, int channel0, int note,
	int velocity, int honourSendCh)
{
	LivePart& p = LiveEng().live[part1to32 - 1];
	if (!p.effect && !p.vst3) return 0.0;

	int ch = channel0 & 15;
	if (honourSendCh && p.sendCh >= 0) ch = p.sendCh & 15;
	const DWORD noteOn = (DWORD)(0x90 | ch) |
		((DWORD)note << 8) | ((DWORD)velocity << 16);
	const DWORD noteOff = (DWORD)(0x80 | ch) | ((DWORD)note << 8);

	static __declspec(align(32)) float l[BLOCK_FRAMES];
	static __declspec(align(32)) float r[BLOCK_FRAMES];
	p.pend.count = 0;
	p.pend.sysexUsed = 0;
	LivePendPush(p, noteOn);

	double peak = 0.0;
	const int blocks = SAMPLE_RATE / BLOCK_FRAMES; // one second at most
	for (int b = 0; b < blocks; ++b) {
		LivePendFlush(p);
		if (p.vst3) Vst3Process(p.vst3, l, r, BLOCK_FRAMES);
		else RenderEffect(p.effect, l, r, BLOCK_FRAMES);
		const double got = PeakOf(l, r, BLOCK_FRAMES);
		if (got > peak) peak = got;
		if (peak * 1000.0 >= (double)PROBE_AUDIBLE_MILLI) break;
	}
	LivePendPush(p, noteOff);
	LivePendFlush(p);
	return peak;
}

// A remote part lives in KpiHost32 and only comes back inside the shared mix,
// so this one measures the mix and subtracts what it was already producing.
// The note is aimed with the channel that matches the slot, which is how the
// far side routes it to this part and not another.
static double LiveProbeRemote(int part1to32, int note, int velocity,
	double* outBaseline)
{
	static float l[BLOCK_FRAMES];
	static float r[BLOCK_FRAMES];
	const int ch = (part1to32 - 1) % 16;
	const DWORD blockMs = (DWORD)((BLOCK_FRAMES * 1000) / SAMPLE_RATE); // ~11ms

	// KpiHost32 fills the ring in real time; draining faster only yields
	// starved zeros, which would read as a dead plug-in.
	double base = 0.0;
	const DWORD baseEnd = GetTickCount() + 250;
	while (GetTickCount() < baseEnd) {
		if (VstLiveRender(l, r, BLOCK_FRAMES) <= 0) break;
		const double got = PeakOf(l, r, BLOCK_FRAMES);
		if (got > base) base = got;
		Sleep(blockMs);
	}
	if (outBaseline) *outBaseline = base;

	const DWORD noteOn = (DWORD)(0x90 | ch) |
		((DWORD)note << 8) | ((DWORD)velocity << 16);
	const DWORD noteOff = (DWORD)(0x80 | ch) | ((DWORD)note << 8);
	// Straight into the ring, deliberately not through VstLiveMidiShort: that
	// also pushes the note to the local part owning the port, so a plug-in
	// sitting in another slot would answer and get measured instead.
	const int port = (part1to32 - 1) / 16;
	LiveRemoteMidi(port, noteOn);

	double peak = 0.0;
	const DWORD deadline = GetTickCount() + 2000;
	__int64 rendered = 0;
	while (rendered < SAMPLE_RATE && GetTickCount() < deadline) {
		if (VstLiveRender(l, r, BLOCK_FRAMES) <= 0) break;
		rendered += BLOCK_FRAMES;
		const double got = PeakOf(l, r, BLOCK_FRAMES);
		if (got > peak) peak = got;
		if ((peak - base) * 1000.0 >= (double)PROBE_AUDIBLE_MILLI) break;
		Sleep(blockMs);
	}
	LiveRemoteMidi(port, noteOff);
	return peak;
}

// A melodic note first, then a drum hit on channel 10: a kit-only plug-in has
// nothing mapped at C4 and would otherwise be written off as broken.
static double LiveProbeBothStages(int part1to32, int remote, double* outBase)
{
	double base = 0.0;
	double rise = 0.0;
	if (remote) {
		double b1 = 0.0;
		const double mel = LiveProbeRemote(part1to32, 60, 100, &b1);
		rise = mel - b1;
		base = b1;
		if (rise * 1000.0 < (double)PROBE_AUDIBLE_MILLI) {
			double b2 = 0.0;
			const double drum = LiveProbeRemote(part1to32, 36, 110, &b2);
			if (drum - b2 > rise) { rise = drum - b2; base = b2; }
		}
	} else {
		EnterCriticalSection(&g_eng.cs);
		rise = LiveProbeLocal(part1to32, 0, 60, 100, 1);
		if (rise * 1000.0 < (double)PROBE_AUDIBLE_MILLI) {
			const double drum = LiveProbeLocal(part1to32, 9, 36, 110, 0);
			if (drum > rise) rise = drum;
		}
		LeaveCriticalSection(&g_eng.cs);
	}
	if (outBase) *outBase = base;
	return rise;
}

// Walk a few programs and stop at the first that speaks, for plug-ins whose
// patches really do come from the host-visible program list.
enum { PROBE_PROGRAM_TRIES = 6 };

static int LiveProbePartAudible(int part1to32, int* outPeakMilli,
	int* outBaseMilli, int* outProgram, int tryPrograms)
{
	if (part1to32 < 1 || part1to32 > 32) return 0;
	const int remote = LiveEng().live[part1to32 - 1].remote ? 1 : 0;
	double base = 0.0;
	double rise = LiveProbeBothStages(part1to32, remote, &base);
	int usedProgram = -1;

	if (tryPrograms && rise * 1000.0 < (double)PROBE_AUDIBLE_MILLI) {
		const int progs = VstLiveProgramCount(part1to32);
		const int tries = progs < PROBE_PROGRAM_TRIES ? progs : PROBE_PROGRAM_TRIES;
		for (int i = 0; i < tries; ++i) {
			if (!VstLiveSetProgram(part1to32, i)) continue;
			double b = 0.0;
			const double got = LiveProbeBothStages(part1to32, remote, &b);
			if (got > rise) { rise = got; base = b; usedProgram = i; }
			if (rise * 1000.0 >= (double)PROBE_AUDIBLE_MILLI) break;
		}
	}

	if (outPeakMilli) *outPeakMilli = (int)((rise + base) * 1000.0 + 0.5);
	if (outBaseMilli) *outBaseMilli = (int)(base * 1000.0 + 0.5);
	if (outProgram) *outProgram = usedProgram;
	return (rise * 1000.0 >= (double)PROBE_AUDIBLE_MILLI) ? 1 : 0;
}

static int LiveAlreadyDroppable(const VstPluginInfo& p, int beforeIndex)
{
	for (int i = 0; i < beforeIndex; ++i) {
		const VstPluginInfo& q = g_plugins[i];
		if (!q.isInstrument || !q.isLiveOk || q.isAudible == 0) continue;
		if (q.arch != p.arch) continue;
		if (_wcsicmp(q.name, p.name) == 0) return 1;
	}
	return 0;
}

static int LivePaletteListed(const VstPluginInfo& p)
{
	return (p.isInstrument && p.isLiveOk && p.isAudible != 0) ? 1 : 0;
}

#ifndef KPIHOST32_BUILD
void VstHostOnLiveListChanged(void);
#endif

static int CollapseLiveDuplicates(void);

static void LivePalettePushIfOk(const VstPluginInfo& p)
{
	if (IsFxNotInstrument(p.name, p.path)) return;
	if (!LivePaletteListed(p)) return;
	CollapseLiveDuplicates();
	if (!LivePaletteListed(p)) return;
#ifndef KPIHOST32_BUILD
	VstHostOnLiveListChanged();
#endif
	PumpWait(g_waitWnd);
}

// First droppable copy of a name+arch stays. Later copies are hidden even if
// they would also drop. A copy that failed to drop is not listed, so a later
// same-name that does drop can still take the tile.
static int CollapseLiveDuplicates(void)
{
	int n = 0;
	for (int i = 0; i < g_pluginCount; ++i) {
		if (!LivePaletteListed(g_plugins[i])) continue;
		for (int j = i + 1; j < g_pluginCount; ++j) {
			if (!LivePaletteListed(g_plugins[j])) continue;
			if (g_plugins[i].arch != g_plugins[j].arch) continue;
			if (_wcsicmp(g_plugins[i].name, g_plugins[j].name) != 0) continue;
			g_plugins[j].isInstrument = 0;
			g_plugins[j].isLiveOk = 1;
			g_plugins[j].isAudible = 0;
			++n;
		}
	}
	// HostArch copy of the same name wins (x64 ogg + x64 SC-VA in-process).
	for (int i = 0; i < g_pluginCount; ++i) {
		if (!LivePaletteListed(g_plugins[i])) continue;
		if (g_plugins[i].arch != HostArch()) continue;
		for (int j = 0; j < g_pluginCount; ++j) {
			if (i == j || !LivePaletteListed(g_plugins[j])) continue;
			if (g_plugins[j].arch == HostArch()) continue;
			if (_wcsicmp(g_plugins[i].name, g_plugins[j].name) != 0) continue;
			g_plugins[j].isInstrument = 0;
			g_plugins[j].isLiveOk = 1;
			g_plugins[j].isAudible = 0;
			++n;
		}
	}
	return n;
}

static int LivePaletteIsPatchFamily(const VstPluginInfo& p)
{
	return NeedsUserPatch(p.name, p.path) || IsBundledToySynth(p.name, p.path);
}

// Helpers that live under Foo\ next to Foo.vst3 are not droppable instruments.
static int LivePaletteDropCompanionModules(void)
{
	int n = 0;
	for (int i = 0; i < g_pluginCount; ++i) {
		VstPluginInfo& p = g_plugins[i];
		if (!p.isVst3 || !p.isInstrument) continue;
		if (!Vst3IsInternalModule(p.path)) continue;
		p.isInstrument = 0;
		p.isLiveOk = 1;
		p.isAudible = 0;
		++n;
	}
	return n;
}

// A previous verify listed helpers as <patch> because their folder said
// HALion. They still cannot occupy a part; send them through a real drop test.
static int LivePaletteReclassWrongPatch(void)
{
	int n = 0;
	for (int i = 0; i < g_pluginCount; ++i) {
		VstPluginInfo& p = g_plugins[i];
		if (p.isAudible != 2) continue;
		if (LivePaletteIsPatchFamily(p)) continue;
		p.isLiveOk = 0;
		p.isAudible = 0;
		++n;
	}
	return n;
}

// A previous verify hid samplers after a failed unattended open (HALion Sonic
// was the usual case). Put them back as "needs a patch" without opening.
static int LivePaletteReviveHiddenSamplers(void)
{
	int n = 0;
	for (int i = 0; i < g_pluginCount; ++i) {
		VstPluginInfo& p = g_plugins[i];
		if (p.isAudible != 0) continue;
		if (IsFxNotInstrument(p.name, p.path)) continue;
		if (!LivePaletteIsPatchFamily(p)) continue;
		p.isInstrument = 1;
		p.isAudible = 2;
		p.isLiveOk = 1;
		++n;
	}
	return n;
}

static int LivePaletteHideFx(void)
{
	int n = 0;
	for (int i = 0; i < g_pluginCount; ++i) {
		VstPluginInfo& p = g_plugins[i];
		if (!p.isInstrument) continue;
		if (!IsFxNotInstrument(p.name, p.path)) continue;
		p.isInstrument = 0;
		p.isLiveOk = 1;
		p.isAudible = 0;
		++n;
	}
	return n;
}

// Same open/close the part grid uses on a drop. A failed open is marked
// checked (isLiveOk, silent) so the palette never offers it again — except
// samplers, which LivePaletteReviveHiddenSamplers brings back as patch.
extern "C" void VstScanVerifyLiveList(HWND parentForWait)
{
	if (VstScanAborted())
		return;
	const int hidFx = LivePaletteHideFx();
	const int dropped = LivePaletteDropCompanionModules();
	const int reclass = LivePaletteReclassWrongPatch();
	const int revived = LivePaletteReviveHiddenSamplers();
	const int dups = CollapseLiveDuplicates();
#ifndef KPIHOST32_BUILD
	VstHostOnLiveListChanged();
#endif
	int todo = 0;
	for (int i = 0; i < g_pluginCount; ++i)
		if (g_plugins[i].isInstrument && !g_plugins[i].isLiveOk) ++todo;
	if (!todo) {
		if (hidFx || dups || revived || reclass || dropped) SaveCache();
		return;
	}

	HWND wait = g_waitWnd;
	int ownWait = 0;
	if (!wait || !IsWindow(wait)) {
		wait = MakeWait(parentForWait);
		ownWait = wait != NULL;
	}

	int done = 0;
	int changed = 0;
	for (int i = 0; i < g_pluginCount && !VstScanAborted(); ++i) {
		VstPluginInfo& p = g_plugins[i];
		if (!p.isInstrument || p.isLiveOk) continue;
		++done;
		if (LiveAlreadyDroppable(p, i)) {
			if (wait) SetVerifyWait(wait, done, todo, p.name,
				LL14(L"同名で既に載るものがあるので飛ばします", L"Same name already drops, skipping",
					L"Même nom déjà déposable, on passe", L"Stesso nome già trascinabile, salto",
					L"El mismo nombre ya se puede soltar, se omite", L"같은 이름이 이미 드롭되므로 건너뜁니다",
					L"同名已可拖放，跳过", L"نفس الاسم قابل للإفلات، يتم التخطي",
					L"То же имя уже ставится, пропуск", L"Gleicher Name schon ablegbar, übersprungen",
					L"O mesmo nome já larga, a saltar", L"Dezelfde naam is al te droppen, overgeslagen",
					L"Ta sama nazwa już się kładzie, pomijam", L"Aynı ad zaten bırakılabiliyor, atlanıyor"));
			p.isInstrument = 0;
			p.isLiveOk = 1;
			p.isAudible = 0;
			changed = 1;
			continue;
		}
		if (IsFxNotInstrument(p.name, p.path)) {
			if (wait) SetVerifyWait(wait, done, todo, p.name,
				LL14(L"エフェクトのため一覧から外します", L"FX, skipping",
					L"Effet, on passe", L"Effetto, salto", L"Efecto, se omite",
					L"이펙트라 목록에서 뺍니다", L"效果器，从列表去掉", L"تأثير، يتم التخطي",
					L"Эффект, пропуск", L"Effekt, übersprungen", L"Efeito, a saltar",
					L"Effect, overgeslagen", L"Efekt, pomijam", L"Efekt, atlanıyor"));
			p.isInstrument = 0;
			changed = 1;
			continue;
		}
		const int factory = IsFactoryRompler(p.name, p.path);
		if (NeedsUserPatch(p.name, p.path)) {
			// HALion Sonic used to be opened "because it has factory tones".
			// A failed open then hid it, while HALion 7 / Groove Agent stayed
			// listed. MediaBay samplers all belong on the palette as patch.
			if (wait) SetVerifyWait(wait, done, todo, p.name,
				LL14(L"音色選択として即確認", L"Needs a patch (instant)",
					L"Timbre à choisir (immédiat)", L"Serve una patch (subito)",
					L"Hay que elegir timbre (al instante)", L"음색 선택으로 즉시 확인",
					L"作为选音色立即确认", L"يحتاج رقعة (فوري)",
					L"Нужен патч (сразу)", L"Patch wählen (sofort)", L"Precisa de timbre (já)",
					L"Patch kiezen (meteen)", L"Trzeba barwy (od razu)", L"Yama gerekir (anında)"));
			p.isAudible = 2;
			p.probePeakMilli = 0;
			p.isLiveOk = 1;
			changed = 1;
			EnsLog(L"verify NEEDS-PATCH instant factory=%d path=%s", factory, p.path);
			LivePalettePushIfOk(p);
			continue;
		}
		int part = 0;
		for (int s = 0; s < 32; ++s)
			if (LivePartFreeForProbe(s)) { part = s + 1; break; }
		if (!part) {
			// Every slot is busy (rescan while the grid is full). Leave the
			// entry unchecked so a later verify can finish the job.
			continue;
		}
		if (wait) SetVerifyWait(wait, done, todo, p.name,
			LL14(L"音源を開いています…", L"Opening…",
				L"Ouverture…", L"Apertura…", L"Abriendo…", L"음원을 여는 중…",
				L"正在打开音源…", L"جارٍ الفتح…", L"Открытие…", L"Wird geöffnet…",
				L"A abrir…", L"Openen…", L"Otwieranie…", L"Açılıyor…"));
		if (VstLiveLoadPart(part, p.path, p.isVst3) != 0) {
			if (!IsFxNotInstrument(p.name, p.path) &&
				(IsBundledToySynth(p.name, p.path) || IsRomplerName(p.name, p.path)
				|| IsDrumPlugName(p.name, p.path))) {
				if (wait) SetVerifyWait(wait, done, todo, p.name,
					LL14(L"今は開けないので音色選択として残します", L"Could not open now; listed as patch",
						L"Ouverture ratée; listé comme timbre", L"Apertura fallita; in elenco come patch",
						L"No se pudo abrir; se deja como timbre", L"지금은 못 열어서 음색 선택으로 남깁니다",
						L"现在打不开，仍作为选音色留下", L"تعذر الفتح؛ يُدرج كرقعة",
						L"Сейчас не открылся; в списке как патч", L"Jetzt nicht öffenbar; als Patch gelistet",
						L"Não abriu agora; fica como timbre", L"Nu niet te openen; als patch gehouden",
						L"Teraz się nie otwiera; zostaje jako barwa", L"Şimdi açılamadı; yama olarak kalır"));
				p.isAudible = 2;
				p.probePeakMilli = 0;
				p.isLiveOk = 1;
				changed = 1;
				EnsLog(L"verify OPEN-FAIL keep-as-patch path=%s", p.path);
				LivePalettePushIfOk(p);
				continue;
			}
			if (wait) SetVerifyWait(wait, done, todo, p.name,
				LL14(L"載せられないため一覧から外します", L"Cannot drop, skipping",
					L"Non déposable, on passe", L"Non trascinabile, salto",
					L"No se puede soltar, se omite", L"드롭할 수 없어 목록에서 뺍니다",
					L"无法拖放，从列表去掉", L"تعذر الإفلات، يتم التخطي",
					L"Не ставится, пропуск", L"Nicht ablegbar, übersprungen",
					L"Não larga, a saltar", L"Niet te droppen, overgeslagen",
					L"Nie da się upuścić, pomijam", L"Bırakılamıyor, atlanıyor"));
			p.isInstrument = 0;
			p.isLiveOk = 1;
			p.isAudible = 0;
			changed = 1;
			continue;
		}
		int milli = 0, base = 0, prog = -1;
		const int wasRemote = LiveEng().live[part - 1].remote;
		int needsPatch = 0;
		if (!factory && !PathIsSoundFont(p.path)) {
			const int nprog = VstLiveProgramCount(part);
			if (nprog > LIVE_FACTORY_PROG_MAX) needsPatch = 1;
		}
		if (needsPatch) {
			if (wait) SetVerifyWait(wait, done, todo, p.name,
				LL14(L"音色選択として確認", L"Needs a patch",
					L"Timbre à choisir", L"Serve una patch", L"Hay que elegir timbre",
					L"음색 선택으로 확인", L"作为选音色确认", L"يحتاج رقعة",
					L"Нужен патч", L"Patch wählen", L"Precisa de timbre",
					L"Patch kiezen", L"Trzeba barwy", L"Yama gerekir"));
			p.isAudible = 2;
			p.probePeakMilli = 0;
			VstLiveUnloadPart(part);
			p.isLiveOk = 1;
			changed = 1;
			EnsLog(L"verify NEEDS-PATCH skip-probe part=%d remote=%d path=%s",
				part, wasRemote, p.path);
			LivePalettePushIfOk(p);
			continue;
		}
		if (wait) SetVerifyWait(wait, done, todo, p.name,
			LL14(L"発音を確認しています…", L"Checking sound…",
				L"Vérification du son…", L"Controllo del suono…", L"Comprobando el sonido…",
				L"발음을 확인하는 중…", L"正在确认发音…", L"جارٍ التحقق من الصوت…",
				L"Проверка звука…", L"Klang wird geprüft…", L"A verificar o som…",
				L"Geluid controleren…", L"Sprawdzanie dźwięku…", L"Ses kontrol ediliyor…"));
		p.isAudible = LiveProbePartAudible(part, &milli, &base, &prog, 0);
		p.probePeakMilli = milli;
		VstLiveUnloadPart(part);
		if (!p.isAudible && (factory || IsBundledToySynth(p.name, p.path)))
			p.isAudible = 2;
		p.isLiveOk = 1;
		changed = 1;
		if (wait && p.isAudible == 1)
			SetVerifyWait(wait, done, todo, p.name,
				LL14(L"発音OK", L"Sounds", L"Ça sonne", L"Suona", L"Suena",
					L"발음 OK", L"发音正常", L"يصدر صوتًا", L"Звучит", L"Klingt",
					L"Soa", L"Klinkt", L"Gra", L"Ses var"));
		EnsLog(L"verify %s part=%d remote=%d peak=%d base=%d prog=%d "
			L"(per 1000) path=%s",
			p.isAudible == 1 ? L"SOUND" :
			(p.isAudible == 2 ? L"NEEDS-PATCH" : L"SILENT"),
			part, wasRemote, milli, base, prog, p.path);
		LivePalettePushIfOk(p);
	}
	if (ownWait && wait) DestroyWait(wait);
	if (CollapseLiveDuplicates()) {
		changed = 1;
#ifndef KPIHOST32_BUILD
		VstHostOnLiveListChanged();
#endif
	}
	if (changed || revived || reclass || dropped || hidFx || dups) SaveCache();
}


static int LivePartLoaded(int part)
{
	if (part < 0 || part >= 32) return 0;
	const LivePart& p = LiveEng().live[part];
	return (p.effect || p.vst3 || p.remote) ? 1 : 0;
}

static VstIntPtr LiveVst2Dispatch(AEffect* e, VstInt32 op, VstInt32 index,
	VstIntPtr value, void* ptr);

static int LiveFxValid(int part1to32, int slot0to1)
{
	return part1to32 >= 1 && part1to32 <= 32 && slot0to1 >= 0 && slot0to1 < 2;
}

static void LiveFxCloseEditor(int part1to32, int slot0to1)
{
	if (!LiveFxValid(part1to32, slot0to1)) return;
	LiveFxSlot& fx = LiveEng().liveFx[part1to32 - 1][slot0to1];
	HWND h = fx.edWnd;
	fx.edWnd = NULL;
	if (h && IsWindow(h)) {
		KillTimer(h, 1);
		ShowWindow(h, SW_HIDE);
	}
	if (fx.vst3) Vst3EditorCloseEx(fx.vst3, 1);
	if (fx.effect && fx.effect->dispatcher) {
		__try { fx.effect->dispatcher(fx.effect, effEditClose, 0, 0, NULL, 0); }
		__except (EXCEPTION_EXECUTE_HANDLER) {}
	}
	if (h && IsWindow(h)) {
		SetWindowLongPtrW(h, GWLP_USERDATA, 0);
		DestroyWindow(h);
	}
}

static LRESULT CALLBACK LiveFxEditorWndProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
	const int code = (int)GetWindowLongPtrW(h, GWLP_USERDATA);
	const int part = (code >> 8) & 0xFF;
	const int slot = code & 0xFF;
	if (LiveFxValid(part, slot)) {
		LiveFxSlot& fx = LiveEng().liveFx[part - 1][slot];
		if (m == WM_TIMER && w == 1) {
			if (fx.effect && fx.effect->dispatcher) {
				__try { fx.effect->dispatcher(fx.effect, effEditIdle, 0, 0, NULL, 0); }
				__except (EXCEPTION_EXECUTE_HANDLER) {}
			}
			return 0;
		}
		if (m == WM_CLOSE) {
			LiveFxCloseEditor(part, slot);
			return 0;
		}
	}
	return DefWindowProcW(h, m, w, l);
}

static HWND LiveFxCreateEditorWnd(int part1to32, int slot0to1)
{
	static int registered = 0;
	if (!registered) {
		WNDCLASSEXW wc = {};
		wc.cbSize = sizeof(wc);
		wc.lpfnWndProc = LiveFxEditorWndProc;
		wc.hInstance = GetModuleHandleW(NULL);
		wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
		wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
		wc.lpszClassName = L"OggVstLiveFxEditor";
		RegisterClassExW(&wc);
		registered = 1;
	}
	wchar_t title[80];
	_snwprintf_s(title, _TRUNCATE, L"Insert FX %d.%d", part1to32, slot0to1 + 1);
	HWND h = CreateWindowExW(0, L"OggVstLiveFxEditor", title,
		WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
		CW_USEDEFAULT, CW_USEDEFAULT, 640, 480, NULL, NULL,
		GetModuleHandleW(NULL), NULL);
	if (h) SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)((part1to32 << 8) | slot0to1));
	return h;
}

extern "C" int VstLiveLoadFx(int part1to32, int slot0to1,
	const wchar_t* pluginPath, int isVst3)
{
	if (!LiveFxValid(part1to32, slot0to1) || !pluginPath || !pluginPath[0]) return -1;
	LiveFxCloseEditor(part1to32, slot0to1);
	LiveFxSlot& fx = LiveEng().liveFx[part1to32 - 1][slot0to1];
	EnterCriticalSection(&g_eng.cs);
	CloseEffect(fx.module, fx.effect);
	Vst3Close(fx.vst3); fx.vst3 = NULL;
	fx.remote = 0;
	fx.path[0] = 0;
	LeaveCriticalSection(&g_eng.cs);

	Vst3Inst* vst3 = NULL;
	HMODULE module = NULL;
	AEffect* effect = NULL;
	int ok = 0;
	if (isVst3) {
		vst3 = Vst3Open(pluginPath);
		ok = Vst3IsOk(vst3);
		if (!ok) { Vst3Close(vst3); vst3 = NULL; }
	} else {
		ok = LoadVst2(pluginPath, module, effect);
	}
	if (!ok) {
		if (vst3) Vst3Close(vst3);
		if (effect || module) CloseEffect(module, effect);
		return -2;
	}
	EnterCriticalSection(&g_eng.cs);
	fx.vst3 = vst3;
	fx.module = module;
	fx.effect = effect;
	fx.bypass = 0;
	wcsncpy_s(fx.path, pluginPath, _TRUNCATE);
	LeaveCriticalSection(&g_eng.cs);
	return 0;
}

extern "C" void VstLiveUnloadFx(int part1to32, int slot0to1)
{
	if (!LiveFxValid(part1to32, slot0to1)) return;
	LiveFxCloseEditor(part1to32, slot0to1);
	HMODULE dropMod = NULL;
	AEffect* dropFx = NULL;
	Vst3Inst* dropV3 = NULL;
	EnterCriticalSection(&g_eng.cs);
	LiveFxSlot& fx = LiveEng().liveFx[part1to32 - 1][slot0to1];
	dropMod = fx.module; fx.module = NULL;
	dropFx = fx.effect; fx.effect = NULL;
	dropV3 = fx.vst3; fx.vst3 = NULL;
	fx.bypass = 0;
	fx.path[0] = 0;
	LeaveCriticalSection(&g_eng.cs);
	if (LiveAbandonNow()) {
		if (dropMod || dropFx || dropV3)
			InterlockedExchange(&g_liveLeftMapped, 1);
		dropMod = NULL;
		dropFx = NULL;
		dropV3 = NULL;
	} else {
		CloseEffect(dropMod, dropFx);
		Vst3Close(dropV3);
	}
}

extern "C" int VstLiveFxIsLoaded(int part1to32, int slot0to1)
{
	if (!LiveFxValid(part1to32, slot0to1)) return 0;
	const LiveFxSlot& fx = LiveEng().liveFx[part1to32 - 1][slot0to1];
	return (fx.effect || fx.vst3) ? 1 : 0;
}

extern "C" int VstLiveFxGetPath(int part1to32, int slot0to1, wchar_t* outPath, int outCch)
{
	if (outPath && outCch > 0) outPath[0] = 0;
	if (!LiveFxValid(part1to32, slot0to1) || !outPath || outCch <= 0) return 0;
	wcsncpy_s(outPath, outCch, LiveEng().liveFx[part1to32 - 1][slot0to1].path, _TRUNCATE);
	return outPath[0] ? 1 : 0;
}

extern "C" int VstLiveFxParamCount(int part1to32, int slot0to1)
{
	if (!LiveFxValid(part1to32, slot0to1)) return 0;
	LiveFxSlot& fx = LiveEng().liveFx[part1to32 - 1][slot0to1];
	if (fx.vst3) return Vst3ParamCount(fx.vst3);
	if (fx.effect) return fx.effect->numParams > 0 ? fx.effect->numParams : 0;
	return 0;
}

extern "C" float VstLiveFxGetParam(int part1to32, int slot0to1, int paramIndex)
{
	if (!LiveFxValid(part1to32, slot0to1) || paramIndex < 0) return 0.0f;
	LiveFxSlot& fx = LiveEng().liveFx[part1to32 - 1][slot0to1];
	if (fx.vst3) return Vst3GetParam(fx.vst3, paramIndex);
	if (fx.effect && paramIndex < fx.effect->numParams && fx.effect->getParameter)
		return fx.effect->getParameter(fx.effect, paramIndex);
	return 0.0f;
}

extern "C" int VstLiveFxSetParam(int part1to32, int slot0to1, int paramIndex, float value01)
{
	if (!LiveFxValid(part1to32, slot0to1) || paramIndex < 0) return 0;
	if (value01 < 0.0f) value01 = 0.0f;
	if (value01 > 1.0f) value01 = 1.0f;
	LiveFxSlot& fx = LiveEng().liveFx[part1to32 - 1][slot0to1];
	if (fx.vst3) return Vst3SetParam(fx.vst3, paramIndex, value01);
	if (fx.effect && paramIndex < fx.effect->numParams && fx.effect->setParameter) {
		fx.effect->setParameter(fx.effect, paramIndex, value01);
		return 1;
	}
	return 0;
}

extern "C" int VstLiveFxParamName(int part1to32, int slot0to1, int paramIndex, wchar_t* out, int outChars)
{
	if (out && outChars > 0) out[0] = 0;
	if (!LiveFxValid(part1to32, slot0to1) || !out || outChars <= 0 || paramIndex < 0) return 0;
	LiveFxSlot& fx = LiveEng().liveFx[part1to32 - 1][slot0to1];
	if (fx.vst3) return Vst3ParamName(fx.vst3, paramIndex, out, outChars);
	if (fx.effect && fx.effect->dispatcher && paramIndex < fx.effect->numParams) {
		char nm[64] = {};
		LiveVst2Dispatch(fx.effect, effGetParamName, paramIndex, 0, nm);
		if (nm[0]) MultiByteToWideChar(CP_ACP, 0, nm, -1, out, outChars);
	}
	if (!out[0]) _snwprintf_s(out, outChars, _TRUNCATE, L"Param %d", paramIndex + 1);
	return 1;
}

extern "C" int VstLiveFxParamDisplay(int part1to32, int slot0to1, int paramIndex, wchar_t* out, int outChars)
{
	if (out && outChars > 0) out[0] = 0;
	if (!LiveFxValid(part1to32, slot0to1) || !out || outChars <= 0 || paramIndex < 0) return 0;
	LiveFxSlot& fx = LiveEng().liveFx[part1to32 - 1][slot0to1];
	if (fx.vst3) return Vst3ParamDisplay(fx.vst3, paramIndex, out, outChars);
	if (fx.effect && fx.effect->dispatcher && paramIndex < fx.effect->numParams) {
		char nm[64] = {};
		LiveVst2Dispatch(fx.effect, effGetParamDisplay, paramIndex, 0, nm);
		if (nm[0]) MultiByteToWideChar(CP_ACP, 0, nm, -1, out, outChars);
	}
	if (!out[0]) _snwprintf_s(out, outChars, _TRUNCATE, L"%.3f", VstLiveFxGetParam(part1to32, slot0to1, paramIndex));
	return 1;
}

extern "C" int VstLiveFxEditorOpen(int part1to32, int slot0to1)
{
	if (!LiveFxValid(part1to32, slot0to1)) return -1;
	LiveFxSlot& fx = LiveEng().liveFx[part1to32 - 1][slot0to1];
	if (!fx.effect && !fx.vst3) return -2;
	if (fx.edWnd && IsWindow(fx.edWnd)) {
		ShowWindow(fx.edWnd, SW_SHOW);
		SetForegroundWindow(fx.edWnd);
		return 0;
	}
	HWND host = LiveFxCreateEditorWnd(part1to32, slot0to1);
	if (!host) return -3;
	int cw = 640, ch = 420;
	if (fx.vst3) {
		if (Vst3EditorOpen(fx.vst3, host, &cw, &ch) != 0) {
			DestroyWindow(host);
			return -4;
		}
	} else if (fx.effect && fx.effect->dispatcher) {
		__try { fx.effect->dispatcher(fx.effect, effEditOpen, 0, 0, host, 0); }
		__except (EXCEPTION_EXECUTE_HANDLER) {}
		struct FxEditorRect { short top, left, bottom, right; };
		FxEditorRect* r = NULL;
		__try { fx.effect->dispatcher(fx.effect, effEditGetRect, 0, 0, &r, 0); }
		__except (EXCEPTION_EXECUTE_HANDLER) { r = NULL; }
		if (r && r->right > r->left) cw = r->right - r->left;
		if (r && r->bottom > r->top) ch = r->bottom - r->top;
		SetTimer(host, 1, 33, NULL);
	}
	SetWindowPos(host, NULL, 0, 0, cw + 16, ch + 39, SWP_NOMOVE | SWP_NOZORDER);
	ShowWindow(host, SW_SHOW);
	SetForegroundWindow(host);
	fx.edWnd = host;
	return 0;
}

extern "C" void VstLiveFxSetBypass(int part1to32, int slot0to1, int bypass)
{
	if (!LiveFxValid(part1to32, slot0to1)) return;
	LiveEng().liveFx[part1to32 - 1][slot0to1].bypass = bypass ? 1 : 0;
}

extern "C" int VstLiveFxGetBypass(int part1to32, int slot0to1)
{
	if (!LiveFxValid(part1to32, slot0to1)) return 0;
	return LiveEng().liveFx[part1to32 - 1][slot0to1].bypass ? 1 : 0;
}

extern "C" int VstLiveFxCaptureState(int part1to32, int slot0to1,
	unsigned char** outBytes, int* outLen)
{
	if (outBytes) *outBytes = NULL;
	if (outLen) *outLen = 0;
	if (!LiveFxValid(part1to32, slot0to1) || !outBytes || !outLen) return 0;
	LiveFxSlot& fx = LiveEng().liveFx[part1to32 - 1][slot0to1];
	int ok = 0;
	EnterCriticalSection(&g_eng.cs);
	if (fx.vst3) {
		ok = Vst3GetComponentState(fx.vst3, outBytes, outLen);
	} else if (fx.effect && fx.effect->dispatcher) {
		void* ptr = NULL;
		const VstIntPtr sz = fx.effect->dispatcher(fx.effect, effGetChunk, 0, 0, &ptr, 0.0f);
		if (sz > 0 && ptr) {
			unsigned char* mem = (unsigned char*)malloc((size_t)sz);
			if (mem) {
				memcpy(mem, ptr, (size_t)sz);
				*outBytes = mem;
				*outLen = (int)sz;
				ok = 1;
			}
		}
	}
	LeaveCriticalSection(&g_eng.cs);
	return ok;
}

extern "C" int VstLiveFxApplyState(int part1to32, int slot0to1,
	const unsigned char* bytes, int len)
{
	if (!LiveFxValid(part1to32, slot0to1) || !bytes || len <= 0) return 0;
	LiveFxSlot& fx = LiveEng().liveFx[part1to32 - 1][slot0to1];
	int ok = 0;
	EnterCriticalSection(&g_eng.cs);
	if (fx.vst3) {
		ok = Vst3SetComponentState(fx.vst3, bytes, len);
	} else if (fx.effect && fx.effect->dispatcher) {
		fx.effect->dispatcher(fx.effect, effSetChunk, 0, len, (void*)bytes, 0.0f);
		ok = 1;
	}
	LeaveCriticalSection(&g_eng.cs);
	return ok;
}

extern "C" int VstLivePartIsLoaded(int part1to32)
{
	if (part1to32 < 1 || part1to32 > 32) return 0;
	return LivePartLoaded(part1to32 - 1);
}

extern "C" int VstLiveAnyRemotePart(void)
{
	for (int s = 0; s < 2; ++s) {
		for (int i = 0; i < 32; ++i) {
			if (g_engs[s].live[i].remote)
				return 1;
		}
	}
	return 0;
}

extern "C" int VstLiveAnyLocalVst3(void)
{
	for (int i = 0; i < 32; ++i)
		if (LiveEng().live[i].vst3)
			return 1;
	return 0;
}

extern "C" int VstLivePartEditorIsOpen(int part1to32)
{
	if (part1to32 < 1 || part1to32 > 32) return 0;
#ifdef KPIHOST32_BUILD
	HWND h = LiveEng().live[part1to32 - 1].edWnd;
	return (h && IsWindow(h)) ? 1 : 0;
#else
	{
		HWND h = LiveEng().live[part1to32 - 1].edWnd;
		if (h && IsWindow(h)) return 1;
	}
	LiveEdNotifyOpen();
	if (g_edNotify) {
		const uint32_t mask = (uint32_t)InterlockedCompareExchange(
			(LONG*)&g_edNotify->openMask, 0, 0);
		if (mask & (1u << (part1to32 - 1))) return 1;
	}
	return 0;
#endif
}

extern "C" int VstLivePartGetPath(int part1to32, wchar_t* outPath, int outCch)
{
	if (part1to32 < 1 || part1to32 > 32 || !outPath || outCch < 2) return 0;
	outPath[0] = 0;
	EnterCriticalSection(&g_eng.cs);
	const LivePart& p = LiveEng().live[part1to32 - 1];
	if (p.path[0])
		wcsncpy_s(outPath, outCch, p.path, _TRUNCATE);
	LeaveCriticalSection(&g_eng.cs);
	return outPath[0] ? 1 : 0;
}

// Multi-timbral (SC-VA / SGP2 etc.): one instance receives all 16 channels
// of its port block. The VST host UI covers only that block (parts 1–16 or
// 17–32), so a module on A must not steal MIDI meant for empty B slots.
static int LiveMultiPart(int portIndex0to2)
{
	const int blockStart = portIndex0to2 * 16;
	for (int i = blockStart; i < blockStart + 16 && i < 32; ++i)
		if (LiveEng().live[i].isMulti && LivePartLoaded(i))
			return i;
	return -1;
}

/* Overlay slot: a dedicated plug (Groove Agent, HALion, …) replaces this
   MIDI channel. Every other channel stays on the VST2 multi (SC-VA).
   Up to 32 overlays; loading one VST3 must not take the port off SC-VA. */
static int LiveChannelDedicated(int chPart)
{
	if (chPart < 0 || chPart >= 32) return 0;
	if (!LivePartLoaded(chPart)) return 0;
	if (LiveEng().live[chPart].isMulti) return 0;
	return 1;
}

// The part decides which channel its plug-in sees. Status 0xF0 and above
// carries no channel, so it passes through untouched.
// A multi (SC-VA) must keep ch1-9 and ch11-16 distinct. Folding them onto
// sendCh would park every program change on one part and leave the rest
// on the default tone.
static DWORD LiveSendMsg(const LivePart& p, DWORD msg)
{
	const DWORD st = msg & 0xf0;
	if (p.isMulti || p.sendCh < 0 || st < 0x80 || st >= 0xf0) return msg;
	return (msg & ~(DWORD)0x0f) | (DWORD)(p.sendCh & 15);
}

/* Same channel the host MIDI IN uses. Folding song notes onto ch0 while the
   host kept the device channel left Groove Agent silent on mid/mp*. */
static DWORD LiveOverlayMsg(const LivePart& p, DWORD msg)
{
	const DWORD st = msg & 0xf0;
	if (st < 0x80 || st >= 0xf0) return msg;
	return LiveSendMsg(p, msg);
}

/* Host MIDI IN / 鍵盤 are notes (and AT / bend). SMF CC/PC go through
   MapMidiCc onto Groove Agent / HALion kit parameters and empty the
   MediaBay slot the host already loaded. Notes still reach the kit. */
static int LiveVst3SkipSongTone(DWORD msg)
{
	if (!InterlockedCompareExchange(&g_songUseLiveBinds, 0, 0))
		return 0;
	const DWORD st = msg & 0xf0;
	return (st == 0xb0 || st == 0xc0) ? 1 : 0;
}

/* Last bank select seen on the way into a live multi. SC-VA maps
   CC0=1..125 with CC32=1 onto an empty 14-bit slot, so the tone misses.
   The song engine inserts CC32=0 before that PC; the live grid must too. */
static BYTE g_liveBankMsb[3][16];
static BYTE g_liveBankLsb[3][16];

static void LiveRememberBank(int port, DWORD msg)
{
	if ((msg & 0xf0) != 0xb0) return;
	if (port < 0) port = 0;
	if (port > 2) port = 2;
	const int ch = (int)(msg & 15);
	const int cc = (int)((msg >> 8) & 0x7f);
	const int v = (int)((msg >> 16) & 0x7f);
	if (cc == 0) g_liveBankMsb[port][ch] = (BYTE)v;
	else if (cc == 32) g_liveBankLsb[port][ch] = (BYTE)v;
}

static void LiveBankClear()
{
	memset(g_liveBankMsb, 0, sizeof(g_liveBankMsb));
	memset(g_liveBankLsb, 0, sizeof(g_liveBankLsb));
}

/* 1 = pushed a CC32=0 that the multi needs before this program change. */
static int LiveBankFixBeforePc(LivePart& p, int port, DWORD msg)
{
	if (!p.isMulti || (msg & 0xf0) != 0xc0) return 0;
	if (port < 0) port = 0;
	if (port > 2) port = 2;
	const int ch = (int)(msg & 15);
	const int msb = g_liveBankMsb[port][ch];
	const int lsb = g_liveBankLsb[port][ch];
	if (msb < 1 || msb > 125 || lsb != 1) return 0;
	LivePendPush(p, (DWORD)(0xb0 | ch) | (32u << 8));
	g_liveBankLsb[port][ch] = 0;
	return 1;
}

static volatile LONG g_thruOn = 0;
static int g_thruUseEng = 0;
static MidiItem* g_thruEv = NULL;
static int g_thruCount = 0;
static BYTE* g_thruSx = NULL;
static int g_thruSxBytes = 0;
static int g_thruPos = 0;
static __int64 g_thruLastPb = -1;
static wchar_t g_thruPath[520] = {};

enum { THRU_RAW_SIZE = 1048576, THRU_RAW_MASK = 1048575 };
static BYTE g_thruRaw[THRU_RAW_SIZE];
static LONG g_thruRawWr = 0;
static LONG g_thruRawRd = 0;
static int g_thruFmtRate = 0;
static int g_thruFmtCh = 2;
static int g_thruFmtBits = 16;
static int g_thruFmtBpf = 4;
static CRITICAL_SECTION g_thruPcmCs;
static int g_thruPcmCsOn = 0;
static int g_thruPrimed = 0;
static int g_thruHaveCur = 0;
static int g_thruRsAcc = 0;
static float g_thruHoldL = 0.f, g_thruHoldR = 0.f;
static float g_thruCurL = 0.f, g_thruCurR = 0.f;
static __int64 g_thruPcmPb = -1;

static void ThruPcmCsEnsure()
{
	if (g_thruPcmCsOn) return;
	InitializeCriticalSection(&g_thruPcmCs);
	g_thruPcmCsOn = 1;
}

static void ThruPcmReset()
{
	if (g_thruPcmCsOn) EnterCriticalSection(&g_thruPcmCs);
	g_thruRawWr = 0;
	g_thruRawRd = 0;
	g_thruPcmPb = -1;
	g_thruRsAcc = 0;
	g_thruPrimed = 0;
	g_thruHaveCur = 0;
	g_thruHoldL = 0.f;
	g_thruHoldR = 0.f;
	g_thruCurL = 0.f;
	g_thruCurR = 0.f;
	if (g_thruPcmCsOn) LeaveCriticalSection(&g_thruPcmCs);
}

static float ThruPcmSamp(const BYTE* p, int bits)
{
	if (bits <= 8)
		return ((float)p[0] - 128.f) * (1.f / 128.f);
	if (bits <= 16) {
		short s;
		memcpy(&s, p, 2);
		return (float)s * (1.f / 32768.f);
	}
	if (bits <= 24) {
		const int v = (int)p[0] | ((int)p[1] << 8) | ((int)(signed char)p[2] << 16);
		return (float)v * (1.f / 8388608.f);
	}
	int v;
	memcpy(&v, p, 4);
	return (float)v * (1.f / 2147483648.f);
}

static void ThruCloneFree()
{
	delete[] g_thruEv; g_thruEv = NULL;
	delete[] g_thruSx; g_thruSx = NULL;
	g_thruCount = 0;
	g_thruSxBytes = 0;
}

static int ThruRawPopUnlocked(float* L, float* R)
{
	const int bpf = g_thruFmtBpf;
	const int ch = g_thruFmtCh;
	const int bits = g_thruFmtBits;
	if (bpf < 1 || bpf > 32) return 0;
	const LONG r = g_thruRawRd;
	if (g_thruRawWr - r < bpf) return 0;
	BYTE fr[32];
	const int off = (int)(r & THRU_RAW_MASK);
	if (off + bpf <= THRU_RAW_SIZE)
		memcpy(fr, g_thruRaw + off, (size_t)bpf);
	else {
		const int a = THRU_RAW_SIZE - off;
		memcpy(fr, g_thruRaw + off, (size_t)a);
		memcpy(fr + a, g_thruRaw, (size_t)(bpf - a));
	}
	g_thruRawRd = r + bpf;
	int bps = bits / 8;
	if (bps < 1) bps = 1;
	if (bps > 4) bps = 4;
	float l = ThruPcmSamp(fr, bits);
	float rc = l;
	if (ch >= 2)
		rc = ThruPcmSamp(fr + bps, bits);
	if (ch >= 3) {
		const float c = ThruPcmSamp(fr + bps * 2, bits) * 0.707f;
		l += c;
		rc += c;
	}
	if (ch >= 5) l += ThruPcmSamp(fr + bps * 4, bits) * 0.5f;
	if (ch >= 6) rc += ThruPcmSamp(fr + bps * 5, bits) * 0.5f;
	if (ch >= 7) l += ThruPcmSamp(fr + bps * 6, bits) * 0.5f;
	if (ch >= 8) rc += ThruPcmSamp(fr + bps * 7, bits) * 0.5f;
	*L = l;
	*R = rc;
	return 1;
}

static int ThruRawAvailFramesUnlocked()
{
	const int bpf = g_thruFmtBpf;
	if (bpf < 1) return 0;
	LONG n = g_thruRawWr - g_thruRawRd;
	if (n < 0) n = 0;
	return (int)(n / bpf);
}

static void ThruRawTakeOutUnlocked(float* L, float* R)
{
	const int rate = g_thruFmtRate;
	if (rate == SAMPLE_RATE) {
		if (ThruRawPopUnlocked(L, R)) {
			g_thruHoldL = *L;
			g_thruHoldR = *R;
			g_thruHaveCur = 1;
			g_thruRsAcc = 0;
			return;
		}
		*L = g_thruHoldL;
		*R = g_thruHoldR;
		return;
	}
	if (rate < 8000) {
		*L = g_thruHoldL;
		*R = g_thruHoldR;
		return;
	}
	g_thruRsAcc += rate;
	while (g_thruRsAcc >= SAMPLE_RATE) {
		g_thruRsAcc -= SAMPLE_RATE;
		g_thruHoldL = g_thruCurL;
		g_thruHoldR = g_thruCurR;
		if (!ThruRawPopUnlocked(&g_thruCurL, &g_thruCurR))
			break;
		g_thruHaveCur = 1;
	}
	const float t = (float)g_thruRsAcc / (float)rate;
	*L = g_thruHoldL + (g_thruCurL - g_thruHoldL) * t;
	*R = g_thruHoldR + (g_thruCurR - g_thruHoldR) * t;
}

extern "C" void VstLiveThruSet(int enable)
{
	if (!enable) {
		EnterCriticalSection(&g_eng.cs);
		g_thruOn = 0;
		g_thruUseEng = 0;
		g_thruPos = 0;
		g_thruLastPb = -1;
		g_thruPath[0] = 0;
		ThruCloneFree();
		LeaveCriticalSection(&g_eng.cs);
		ThruPcmReset();
		return;
	}
	ThruPcmCsEnsure();
	if (g_thruOn)
		return;
	EnterCriticalSection(&g_eng.cs);
	g_thruOn = 1;
	LeaveCriticalSection(&g_eng.cs);
	ThruPcmReset();
}

extern "C" int VstLiveThruIsOn(void)
{
	return g_thruOn ? 1 : 0;
}

extern "C" void VstLiveThruBind(const wchar_t* midPath)
{
	EnterCriticalSection(&g_eng.cs);
	if (!g_thruOn) {
		LeaveCriticalSection(&g_eng.cs);
		return;
	}
	if (!midPath || !midPath[0]) {
		g_thruUseEng = 0;
		g_thruPos = 0;
		g_thruLastPb = -1;
		g_thruPath[0] = 0;
		ThruCloneFree();
		LeaveCriticalSection(&g_eng.cs);
		return;
	}
	if (_wcsicmp(g_thruPath, midPath) == 0 &&
		(g_thruUseEng || g_thruEv)) {
		LeaveCriticalSection(&g_eng.cs);
		return;
	}
	wcsncpy_s(g_thruPath, midPath, _TRUNCATE);
	g_thruPos = 0;
	g_thruLastPb = -1;
	if (g_eng.events && g_eng.eventCount > 0) {
		ThruCloneFree();
		g_thruUseEng = 1;
		LeaveCriticalSection(&g_eng.cs);
		return;
	}
	g_thruUseEng = 0;
	ThruCloneFree();
	if (LoadSmf(midPath) < 0) {
		g_thruPath[0] = 0;
		LeaveCriticalSection(&g_eng.cs);
		return;
	}
	g_thruEv = g_eng.events;
	g_thruCount = g_eng.eventCount;
	g_thruSx = g_eng.sysexData;
	g_thruSxBytes = g_eng.sysexBytes;
	g_eng.events = NULL;
	g_eng.eventCount = 0;
	g_eng.eventPos = 0;
	g_eng.sysexData = NULL;
	g_eng.sysexBytes = 0;
	delete[] g_eng.fileData;
	g_eng.fileData = NULL;
	g_eng.fileBytes = 0;
	g_eng.lengthSamples = 0;
	g_eng.playSample = 0;
	LeaveCriticalSection(&g_eng.cs);
}

extern "C" void VstLiveThruPcmPush(const BYTE* pcm, int bytes, int rate, int ch, int bits)
{
	if (!g_thruOn || !pcm || bytes <= 0) return;
	if (rate < 8000 || rate > 384000) return;
	if (ch < 1 || ch > 8) return;
	int bps = bits / 8;
	if (bps < 1) bps = 1;
	if (bps > 4) bps = 4;
	const int bpf = ch * bps;
	if (bpf < 1 || bpf > 32 || bytes < bpf) return;
	const int n = (bytes / bpf) * bpf;
	if (n <= 0) return;
	ThruPcmCsEnsure();
	EnterCriticalSection(&g_thruPcmCs);
	if (rate != g_thruFmtRate || ch != g_thruFmtCh || bits != g_thruFmtBits || bpf != g_thruFmtBpf) {
		g_thruRawWr = 0;
		g_thruRawRd = 0;
		g_thruPrimed = 0;
		g_thruHaveCur = 0;
		g_thruRsAcc = 0;
		g_thruFmtRate = rate;
		g_thruFmtCh = ch;
		g_thruFmtBits = bits;
		g_thruFmtBpf = bpf;
	}
	LONG w = g_thruRawWr;
	LONG r = g_thruRawRd;
	LONG used = w - r;
	if (used < 0) used = 0;
	LONG space = (THRU_RAW_SIZE - 1) - used;
	if (space < n) {
		LONG drop = n - space;
		const int align = g_thruFmtBpf;
		if (align > 1) {
			const LONG rem = drop % align;
			if (rem) drop += align - rem;
		}
		if (drop < used)
			r += drop;
		else
			r = w;
		g_thruRawRd = r;
	}
	const int wi = (int)(w & THRU_RAW_MASK);
	int first = THRU_RAW_SIZE - wi;
	if (first > n) first = n;
	memcpy(g_thruRaw + wi, pcm, (size_t)first);
	if (n > first)
		memcpy(g_thruRaw, pcm + first, (size_t)(n - first));
	g_thruRawWr = w + n;
	LeaveCriticalSection(&g_thruPcmCs);
}

extern "C" void VstLiveThruPcmMix(float* L, float* R, int frames)
{
	if (!g_thruOn || !L || !R || frames <= 0 || !g_thruPcmCsOn) return;
	/* Live parts already render this SMF. Mixing the player's PCM on top is
	   the all-channel noise (and it steals Groove Agent's drum slot). */
	if (VstSongUseLiveBinds())
		return;
	{
		int any = 0;
		EnterCriticalSection(&g_eng.cs);
		for (int i = 0; i < 32; ++i)
			if (LivePartLoaded(i)) { any = 1; break; }
		LeaveCriticalSection(&g_eng.cs);
		if (any) return;
	}
	EnterCriticalSection(&g_thruPcmCs);
	const int rate = g_thruFmtRate;
	if (rate >= 8000 && g_thruFmtBpf >= 1) {
		int avail = ThruRawAvailFramesUnlocked();
		int need = rate * 60 / 1000;
		if (need < BLOCK_FRAMES * 2) need = BLOCK_FRAMES * 2;
		if (!g_thruPrimed) {
			if (avail < need) {
				LeaveCriticalSection(&g_thruPcmCs);
				return;
			}
			g_thruPrimed = 1;
		}
		avail = ThruRawAvailFramesUnlocked();
		const int high = rate / 4;
		if (avail > high) {
			int keep = rate * 80 / 1000;
			if (keep < BLOCK_FRAMES * 3) keep = BLOCK_FRAMES * 3;
			int dump = avail - keep;
			float zL, zR;
			while (dump-- > 0)
				ThruRawPopUnlocked(&zL, &zR);
		}
		for (int i = 0; i < frames; ++i) {
			float sL, sR;
			ThruRawTakeOutUnlocked(&sL, &sR);
			L[i] += sL;
			R[i] += sR;
		}
	}
	LeaveCriticalSection(&g_thruPcmCs);
}

extern "C" void VstLiveThruPoll(__int64 playSample)
{
	if (!g_thruOn) return;
	/* Song engine already feeds the same live parts. Polling the SMF here
	   doubles every note into SC-VA. */
	if (VstSongUseLiveBinds())
		return;
	if (g_thruPcmPb >= 0) {
		const __int64 d = playSample - g_thruPcmPb;
		if (d < -(SAMPLE_RATE / 5) || d > (__int64)SAMPLE_RATE * 2)
			ThruPcmReset();
	}
	g_thruPcmPb = playSample;
	MidiItem batch[64];
	int n = 0;
	EnterCriticalSection(&g_eng.cs);
	if (!g_thruOn) {
		LeaveCriticalSection(&g_eng.cs);
		return;
	}
	MidiItem* ev = g_thruUseEng ? g_eng.events : g_thruEv;
	const int count = g_thruUseEng ? g_eng.eventCount : g_thruCount;
	const BYTE* sxSrc = g_thruUseEng ? g_eng.sysexData : g_thruSx;
	const int sxBytes = g_thruUseEng ? g_eng.sysexBytes : g_thruSxBytes;
	BYTE sxCopy[4096];
	int sxCopyN = 0;
	if (sxSrc && sxBytes > 0 && sxBytes <= 4096) {
		memcpy(sxCopy, sxSrc, (size_t)sxBytes);
		sxCopyN = sxBytes;
	}
	if (!ev || count <= 0) {
		LeaveCriticalSection(&g_eng.cs);
		return;
	}
	if (playSample < g_thruLastPb) {
		g_thruPos = 0;
		g_thruLastPb = -1;
	}
	const int notesOk = (g_thruLastPb >= 0) ? 1 : 0;
	while (g_thruPos < count && ev[g_thruPos].sample <= playSample && n < 64) {
		MidiItem e = ev[g_thruPos++];
		const int st = (int)(e.msg & 0xf0);
		if (!notesOk && (st == 0x80 || st == 0x90 || st == 0xa0))
			continue;
		batch[n++] = e;
	}
	g_thruLastPb = playSample;
	LeaveCriticalSection(&g_eng.cs);
	for (int i = 0; i < n; ++i) {
		MidiItem e = batch[i];
		if ((e.msg & 0xff) == 0xff) continue;
		int port = e.port;
		if (port < 0) port = 0;
		if (port > 1) port = 1;
		if ((e.msg & 0xff) == 0xf0 && e.sysexOff >= 0 && sxCopyN > 0) {
			const int len = (int)e.aux;
			if (e.sysexOff + len <= sxCopyN)
				VstLiveMidiSysex(port, sxCopy + e.sysexOff, len);
			continue;
		}
		VstLiveMidiShort(port, e.msg);
	}
}

extern "C" void VstLiveMidiSongShort(int portIndex0to2, DWORD shortMsg)
{
	if (portIndex0to2 < 0) portIndex0to2 = 0;
	if (portIndex0to2 > 2) portIndex0to2 = 2;
	/* Dedicated plug on this channel, otherwise the shared multi. */
	VstLiveMidiShort(portIndex0to2, shortMsg);
}

extern "C" void VstLiveMidiToPart(int part1to32, DWORD shortMsg)
{
	if (part1to32 < 1 || part1to32 > 32) return;
	const int part = part1to32 - 1;
	const DWORD st = shortMsg & 0xf0;
	int loaded = 0;
	int remote = 0;
	int skipTone = 0;
	EnterCriticalSection(&LiveEng().cs);
	loaded = LivePartLoaded(part);
	if (loaded) {
		LivePart& lp = LiveEng().live[part];
		remote = lp.remote ? 1 : 0;
		/* VST2 multi keeps SMF channels. Overlay VST3 always hits part 1. */
		if (!lp.isMulti && (lp.effect || lp.vst3))
			shortMsg = LiveOverlayMsg(lp, shortMsg);
		skipTone = (!lp.isMulti && (lp.vst3 || lp.remote)
			&& NeedsUserPatch(lp.path, lp.path) && LiveVst3SkipSongTone(shortMsg)) ? 1 : 0;
		if (!skipTone && !remote && (lp.effect || lp.vst3)) {
			LivePendPush(lp, shortMsg);
			if (lp.vst3) {
				const DWORD m0 = shortMsg & ~(DWORD)0x0f;
				if (m0 != shortMsg)
					LivePendPush(lp, m0);
			}
		}
	}
	LeaveCriticalSection(&LiveEng().cs);
	if (!loaded) {
		if (st >= 0x80 && st < 0xf0)
			shortMsg = (shortMsg & ~(DWORD)0x0f) | (DWORD)(part & 15);
		/* Empty slot still belongs to the covering multi (SC-VA). */
		VstLiveMidiShort(part / 16, shortMsg);
		return;
	}
	const int port = part / 16;
	LiveActTrack(port, shortMsg);
#ifndef KPIHOST32_BUILD
	if (remote && !skipTone)
		LiveRemoteMidiToPart(part1to32, shortMsg);
#endif
}

extern "C" void VstLiveMidiShort(int portIndex0to2, DWORD shortMsg)
{
	if (portIndex0to2 < 0 || portIndex0to2 > 2) return;
	const int chPart = portIndex0to2 * 16 + (int)(shortMsg & 15);
	int remote = 0;
	EnterCriticalSection(&LiveEng().cs);
	if (LiveChannelDedicated(chPart)) {
		/* Overlay replaces this channel. Do not also feed SC-VA. */
		LivePart& ov = LiveEng().live[chPart];
		DWORD msg = LiveOverlayMsg(ov, shortMsg);
		const int skipTone = (ov.vst3 || ov.remote) && !ov.isMulti
			&& NeedsUserPatch(ov.path, ov.path) && LiveVst3SkipSongTone(msg);
		if (ov.remote)
			remote = 1;
		else if (!skipTone && (ov.effect || ov.vst3)) {
			LivePendPush(ov, msg);
			if (ov.vst3) {
				const DWORD m0 = msg & ~(DWORD)0x0f;
				if (m0 != msg)
					LivePendPush(ov, m0);
			}
		}
		LeaveCriticalSection(&LiveEng().cs);
		LiveActTrack(portIndex0to2, shortMsg);
#ifndef KPIHOST32_BUILD
		if (remote && !skipTone)
			LiveRemoteMidiToPart(chPart + 1, msg);
#endif
		return;
	}
	/* Default VST2 multi: keep the SMF channel as-is. */
	LiveRememberBank(portIndex0to2, shortMsg);
	const int multi = LiveMultiPart(portIndex0to2);
	int part = (multi >= 0) ? multi : chPart;
	if (part >= 0 && part < 32 && LivePartLoaded(part)) {
		LivePart& lp = LiveEng().live[part];
		if (lp.remote)
			remote = 1;
		else if (lp.effect || lp.vst3) {
			LiveBankFixBeforePc(lp, portIndex0to2, shortMsg);
			LivePendPush(lp, LiveSendMsg(lp, shortMsg));
		}
	}
	LeaveCriticalSection(&LiveEng().cs);
	LiveActTrack(portIndex0to2, shortMsg);
#ifndef KPIHOST32_BUILD
	if (remote)
		LiveRemoteMidi(portIndex0to2, shortMsg);
#endif
}

extern "C" int VstLiveSendChannel(int part1to32)
{
	if (part1to32 < 1 || part1to32 > 32) return -1;
	return LiveEng().live[part1to32 - 1].sendCh;
}

extern "C" void VstLiveSetSendChannel(int part1to32, int sendCh)
{
	if (part1to32 < 1 || part1to32 > 32) return;
	if (sendCh > 15) sendCh = 15;
	if (sendCh < 0) sendCh = -1;
	LivePart& p = LiveEng().live[part1to32 - 1];
	EnterCriticalSection(&g_eng.cs);
	// Whatever is held on the old channel would never get its note-off.
	if (p.sendCh != sendCh && (p.effect || p.vst3)) LivePanicPart(p);
	p.sendCh = sendCh;
	LeaveCriticalSection(&g_eng.cs);
#ifndef KPIHOST32_BUILD
	if (p.remote) g_kpiHost.VstLiveSetSendChannel((uint32_t)part1to32, sendCh);
#endif
}

// Channel the plug-in actually hears for this part, used to aim program
// changes at the right internal part of a multi-timbral instrument.
static int LivePartSendCh(const LivePart& p, int part1to32)
{
	return p.sendCh >= 0 ? p.sendCh : ((part1to32 - 1) & 15);
}

static VstIntPtr LiveVst2Dispatch(AEffect* e, VstInt32 op, VstInt32 index,
	VstIntPtr value, void* ptr)
{
	if (!e || !e->dispatcher) return 0;
	VstIntPtr rc = 0;
	__try { rc = e->dispatcher(e, op, index, value, ptr, 0.0f); }
	__except (EXCEPTION_EXECUTE_HANDLER) { rc = 0; }
	return rc;
}

/* SC-VA / Sound Canvas style: bank+PC MIDI only. Host32 PROGRAMS freezes UI. */
static int LivePartSkipProgramList(const LivePart& p)
{
	if (p.isMulti) return 1;
	if (p.path[0] && DetectMultiTimbralName(p.path)) return 1;
	return 0;
}

extern "C" int VstLiveProgramCount(int part1to32)
{
	if (part1to32 < 1 || part1to32 > 32) return 0;
	LivePart& p = LiveEng().live[part1to32 - 1];
	if (LivePartSkipProgramList(p)) return 0;
#ifndef KPIHOST32_BUILD
	if (p.remote) {
		uint32_t total = 0, cur = 0;
		std::vector<std::wstring> names;
		if (!g_kpiHost.VstLivePrograms((uint32_t)part1to32, 0, 0, total, cur, names))
			return 0;
		return (int)total;
	}
#endif
	if (p.vst3) return Vst3ProgramCount(p.vst3);
	if (p.effect) return p.effect->numPrograms > 0 ? p.effect->numPrograms : 0;
	return 0;
}

extern "C" int VstLiveProgramCurrent(int part1to32)
{
	if (part1to32 < 1 || part1to32 > 32) return -1;
	LivePart& p = LiveEng().live[part1to32 - 1];
	if (LivePartSkipProgramList(p))
		return p.prog >= 0 ? p.prog : -1;
#ifndef KPIHOST32_BUILD
	if (p.remote) {
		if (p.prog >= 0) return p.prog;
		uint32_t total = 0, cur = 0xFFFFFFFFu;
		std::vector<std::wstring> names;
		if (!g_kpiHost.VstLivePrograms((uint32_t)part1to32, 0, 0, total, cur, names))
			return -1;
		return cur == 0xFFFFFFFFu ? -1 : (int)cur;
	}
#endif
	if (p.effect && p.prog < 0)
		return (int)LiveVst2Dispatch(p.effect, effGetProgram, 0, 0, NULL);
	return p.prog;
}

extern "C" int VstLiveProgramName(int part1to32, int index, wchar_t* out,
	int outChars)
{
	if (!out || outChars <= 0) return 0;
	out[0] = 0;
	if (part1to32 < 1 || part1to32 > 32 || index < 0) return 0;
	LivePart& p = LiveEng().live[part1to32 - 1];
	if (LivePartSkipProgramList(p)) return 0;
#ifndef KPIHOST32_BUILD
	if (p.remote) {
		uint32_t total = 0, cur = 0;
		std::vector<std::wstring> names;
		if (!g_kpiHost.VstLivePrograms((uint32_t)part1to32, (uint32_t)index, 1,
			total, cur, names) || names.empty())
			return 0;
		wcsncpy_s(out, outChars, names[0].c_str(), _TRUNCATE);
		return out[0] ? 1 : 0;
	}
#endif
	if (p.vst3) return Vst3ProgramName(p.vst3, index, out, outChars);
	if (p.effect) {
		char nm[64] = {};
		if (LiveVst2Dispatch(p.effect, effGetProgramNameIndexed, index, -1, nm) ||
			nm[0]) {
			MultiByteToWideChar(CP_ACP, 0, nm, -1, out, outChars);
			out[outChars - 1] = 0;
		}
		if (!out[0]) _snwprintf_s(out, outChars, _TRUNCATE, L"Program %d", index + 1);
		return 1;
	}
	return 0;
}

extern "C" int VstLiveProgramNames(int part1to32, int first, int count,
	wchar_t* out, int stride)
{
	if (!out || stride <= 1 || count <= 0 || first < 0) return 0;
	if (part1to32 < 1 || part1to32 > 32) return 0;
	for (int i = 0; i < count; ++i) out[(size_t)i * stride] = 0;
	LivePart& p = LiveEng().live[part1to32 - 1];
	if (LivePartSkipProgramList(p)) return 0;
#ifndef KPIHOST32_BUILD
	if (p.remote) {
		uint32_t total = 0, cur = 0;
		std::vector<std::wstring> names;
		if (!g_kpiHost.VstLivePrograms((uint32_t)part1to32, (uint32_t)first,
			(uint32_t)count, total, cur, names))
			return 0;
		int n = 0;
		for (; n < count && n < (int)names.size(); ++n)
			wcsncpy_s(out + (size_t)n * stride, stride, names[n].c_str(), _TRUNCATE);
		return n;
	}
#endif
	int n = 0;
	for (; n < count; ++n)
		if (!VstLiveProgramName(part1to32, first + n, out + (size_t)n * stride, stride))
			break;
	return n;
}

extern "C" int VstLiveSetProgram(int part1to32, int index)
{
	if (part1to32 < 1 || part1to32 > 32 || index < 0) return 0;
	LivePart& p = LiveEng().live[part1to32 - 1];
#ifndef KPIHOST32_BUILD
	if (p.remote) {
		if (!g_kpiHost.VstLiveSetProgram((uint32_t)part1to32, (uint32_t)index))
			return 0;
		p.prog = index;
		return 1;
	}
#endif
	int ok = 0;
	EnterCriticalSection(&g_eng.cs);
	if (p.vst3) {
		// Aimed at the internal part that answers this slot's channel, which
		// is what HALion Sonic / SampleTank / Groove Agent key their program
		// lists off.
		ok = Vst3SetChannelProgram(p.vst3, LivePartSendCh(p, part1to32), index);
	} else if (p.effect) {
		LiveVst2Dispatch(p.effect, effSetProgram, 0, index, NULL);
		ok = 1;
	}
	if (ok) p.prog = index;
	LeaveCriticalSection(&g_eng.cs);
	return ok;
}

extern "C" int VstLivePartIsMulti(int part1to32)
{
	if (part1to32 < 1 || part1to32 > 32) return 0;
	return LiveEng().live[part1to32 - 1].isMulti ? 1 : 0;
}

static void LivePartPushShort(int part1to32, DWORD msg)
{
	if (part1to32 < 1 || part1to32 > 32) return;
	LivePart& p = LiveEng().live[part1to32 - 1];
	const DWORD out = LiveSendMsg(p, msg);
#ifndef KPIHOST32_BUILD
	/* Remote (SC-VA via Host32): SHM only — never wait on g_eng.cs held by
	   local VstLiveRender, or the tone-map UI freezes on every note/PC. */
	if (p.remote) {
		LiveRemoteMidiToPart(part1to32, out);
		return;
	}
#endif
	EnterCriticalSection(&g_eng.cs);
	LivePendPush(p, out);
	LeaveCriticalSection(&g_eng.cs);
}

extern "C" void VstLiveSendBankProgram(int part1to32, int bankMsb, int bankLsb, int prog0to127)
{
	if (part1to32 < 1 || part1to32 > 32) return;
	if (bankMsb < 0) bankMsb = 0;
	if (bankLsb < 0) bankLsb = 0;
	if (prog0to127 < 0) prog0to127 = 0;
	bankMsb &= 127;
	bankLsb &= 127;
	prog0to127 &= 127;
	if (!VstLivePartIsLoaded(part1to32)) {
		/* ポート先頭のマルチへ、このパートのチャンネルで渡す。 */
		const int ch = (part1to32 - 1) & 15;
		VstLiveMidiToPart(part1to32, (DWORD)(0xb0 | ch) | (0u << 8) | ((DWORD)bankMsb << 16));
		VstLiveMidiToPart(part1to32, (DWORD)(0xb0 | ch) | (32u << 8) | ((DWORD)bankLsb << 16));
		VstLiveMidiToPart(part1to32, (DWORD)(0xc0 | ch) | ((DWORD)prog0to127 << 8));
		return;
	}
	LivePart& p = LiveEng().live[part1to32 - 1];
	const int ch = LivePartSendCh(p, part1to32) & 15;
	LivePartPushShort(part1to32, (DWORD)(0xb0 | ch) | (0u << 8) | ((DWORD)bankMsb << 16));
	LivePartPushShort(part1to32, (DWORD)(0xb0 | ch) | (32u << 8) | ((DWORD)bankLsb << 16));
	LivePartPushShort(part1to32, (DWORD)(0xc0 | ch) | ((DWORD)prog0to127 << 8));
	p.prog = prog0to127;
	/* Multi (SC-VA) / remote: bank+PC MIDI is enough. Never call ProgramCount/
	   SetProgram here — Host32 PROGRAMS IPC freezes the UI after preview. */
	if (p.isMulti || p.remote)
		return;
	if (p.vst3 || p.effect)
		(void)VstLiveSetProgram(part1to32, prog0to127);
}

/* MIDI-only audition: note-on + delayed note-off on a message HWND (UI thread).
   Never waveOut/Render — that deadlocks SC-VA with monitor/preview. */
static int g_auditionPart = 0;
static int g_auditionCh = 0;
static int g_auditionViaPort = 0;
static DWORD g_auditionOff = 0;
enum { kAudHitMax = 12 };
static int g_audHitN = 0;
static int g_audHitPart[kAudHitMax];
static int g_audHitVia[kAudHitMax];
static DWORD g_audHitOff[kAudHitMax];
static HWND g_auditionWnd = NULL;
static UINT_PTR g_auditionTimer = 0;

static void AuditionKillTimer()
{
	if (g_auditionWnd && g_auditionTimer) {
		KillTimer(g_auditionWnd, g_auditionTimer);
		g_auditionTimer = 0;
	}
}

extern "C" void VstLiveAuditionStop(void)
{
	AuditionKillTimer();
	const int nHit = g_audHitN;
	int hitPart[kAudHitMax], hitVia[kAudHitMax];
	DWORD hitOff[kAudHitMax];
	for (int i = 0; i < nHit; i++) {
		hitPart[i] = g_audHitPart[i];
		hitVia[i] = g_audHitVia[i];
		hitOff[i] = g_audHitOff[i];
	}
	g_audHitN = 0;
	const int part = g_auditionPart;
	const int ch = g_auditionCh & 15;
	const DWORD off = g_auditionOff;
	g_auditionPart = 0;
	g_auditionOff = 0;
	g_auditionCh = 0;
	const int via = g_auditionViaPort;
	g_auditionViaPort = 0;
	auto pushAt = [&](int p, int v, DWORD msg) {
		if (p < 1 || p > 32 || !msg) return;
		if (v) VstLiveMidiToPart(p, msg);
		else LivePartPushShort(p, msg);
	};
	for (int i = 0; i < nHit; i++)
		pushAt(hitPart[i], hitVia[i], hitOff[i]);
	if (part < 1 || part > 32) return;
	auto push = [&](DWORD msg) {
		pushAt(part, via, msg);
	};
	if (off && nHit == 0)
		push(off);
	/* Soft panic on the audition channel (remote-safe MIDI, no local PumpSilent). */
	push((DWORD)(0xb0 | ch) | (64u << 8));
	push((DWORD)(0xb0 | ch) | (120u << 8));
	push((DWORD)(0xb0 | ch) | (123u << 8));
	for (int i = 0; i < nHit; i++) {
		if (hitPart[i] == part) continue;
		int seen = 0;
		for (int j = 0; j < i; j++) if (hitPart[j] == hitPart[i]) seen = 1;
		if (seen) continue;
		const int pch = (hitPart[i] - 1) & 15;
		pushAt(hitPart[i], hitVia[i], (DWORD)(0xb0 | pch) | (123u << 8));
	}
}

static LRESULT CALLBACK AuditionWndProc(HWND h, UINT msg, WPARAM w, LPARAM l)
{
	if (msg == WM_TIMER && w == 1) {
		VstLiveAuditionStop();
		return 0;
	}
	return DefWindowProcW(h, msg, w, l);
}

static HWND AuditionEnsureWnd(void)
{
	if (g_auditionWnd && IsWindow(g_auditionWnd)) return g_auditionWnd;
	static ATOM s_atom = 0;
	if (!s_atom) {
		WNDCLASSW wc = {};
		wc.lpfnWndProc = AuditionWndProc;
		wc.hInstance = GetModuleHandleW(NULL);
		wc.lpszClassName = L"OggVstAuditionMsg";
		s_atom = RegisterClassW(&wc);
	}
	g_auditionWnd = CreateWindowExW(0, L"OggVstAuditionMsg", L"", 0,
		0, 0, 0, 0, HWND_MESSAGE, NULL, GetModuleHandleW(NULL), NULL);
	return g_auditionWnd;
}
extern int playf;
int endflg = 0;
extern "C" void VstLiveAuditionNote(int part1to32, int noteMidi, int velocity, int durMs)
{
	if (part1to32 < 1 || part1to32 > 32) return;
	int portCover = VstLivePartIsLoaded(part1to32);
	if (!portCover) {
		const int b0 = ((part1to32 - 1) / 16) * 16 + 1;
		for (int p = b0; p < b0 + 16 && p <= 32; ++p) {
			if (VstLivePartIsLoaded(p)) { portCover = 1; break; }
		}
	}
	if (!portCover) return;
	/* 停止後（playf==0）はモニターが起きていない。再生中は曲の出力を奪わない。
	   playy==0 は Plays() の準備中なので、ここでは起こさない。 */
	if (playf == 0 || endflg != 0) {
		if (VstSongUseLiveBinds())
			VstSongUseLiveBindsSet(0);
		VstLiveMonitorEnsure();
	}
	if (noteMidi < 0) noteMidi = 60;
	if (noteMidi > 127) noteMidi = 127;
	if (velocity < 1) velocity = 100;
	if (velocity > 127) velocity = 127;
	if (durMs < 40) durMs = 40;
	if (durMs > 2000) durMs = 2000;
	const int self = VstLivePartIsLoaded(part1to32);
	LivePart& p = LiveEng().live[part1to32 - 1];
	const int ch = self ? (LivePartSendCh(p, part1to32) & 15) : ((part1to32 - 1) & 15);
	const DWORD noteOn = (DWORD)(0x90 | ch) | ((DWORD)noteMidi << 8) | ((DWORD)velocity << 16);
	const DWORD noteOff = (DWORD)(0x80 | ch) | ((DWORD)noteMidi << 8);
	/* Cut previous audition first. */
	VstLiveAuditionStop();
	if (self)
		LivePartPushShort(part1to32, noteOn);
	else
		VstLiveMidiToPart(part1to32, noteOn);
	g_auditionPart = part1to32;
	g_auditionCh = ch;
	g_auditionViaPort = self ? 0 : 1;
	g_auditionOff = noteOff;
	HWND wnd = AuditionEnsureWnd();
	if (wnd) {
		g_auditionTimer = 1;
		SetTimer(wnd, 1, (UINT)durMs, NULL);
	}
}

extern "C" void VstLiveAuditionHits(const int* parts, const int* notes, const int* vels, int n, int durMs)
{
	if (!parts || !notes || n < 1) return;
	if (n > kAudHitMax) n = kAudHitMax;
	int part1 = 0;
	for (int i = 0; i < n; i++) {
		if (parts[i] >= 1 && parts[i] <= 32) { part1 = parts[i]; break; }
	}
	if (!part1) return;
	if (durMs < 40) durMs = 40;
	if (durMs > 2000) durMs = 2000;
	if (playf == 0 || endflg != 0) {
		if (VstSongUseLiveBinds())
			VstSongUseLiveBindsSet(0);
		VstLiveMonitorEnsure();
	}
	VstLiveAuditionStop();
	g_audHitN = 0;
	g_auditionPart = part1;
	g_auditionOff = 0;
	for (int i = 0; i < n && g_audHitN < kAudHitMax; i++) {
		const int part = parts[i];
		if (part < 1 || part > 32) continue;
		int note = notes[i];
		if (note < 0) note = 60;
		if (note > 127) note = 127;
		int vel = vels ? vels[i] : 100;
		if (vel < 1) vel = 100;
		if (vel > 127) vel = 127;
		int dup = 0;
		for (int j = 0; j < g_audHitN; j++) {
			if (g_audHitPart[j] == part && (int)((g_audHitOff[j] >> 8) & 0x7F) == note)
				dup = 1;
		}
		if (dup) continue;
		const int self = VstLivePartIsLoaded(part);
		LivePart& p = LiveEng().live[part - 1];
		const int ch = self ? (LivePartSendCh(p, part) & 15) : ((part - 1) & 15);
		const DWORD noteOn = (DWORD)(0x90 | ch) | ((DWORD)note << 8) | ((DWORD)vel << 16);
		const DWORD noteOff = (DWORD)(0x80 | ch) | ((DWORD)note << 8);
		if (self) LivePartPushShort(part, noteOn);
		else VstLiveMidiToPart(part, noteOn);
		g_audHitPart[g_audHitN] = part;
		g_audHitVia[g_audHitN] = self ? 0 : 1;
		g_audHitOff[g_audHitN] = noteOff;
		g_audHitN++;
		if (part == part1) {
			g_auditionCh = ch;
			g_auditionViaPort = self ? 0 : 1;
		}
	}
	if (g_audHitN < 1) return;
	HWND wnd = AuditionEnsureWnd();
	if (wnd) {
		g_auditionTimer = 1;
		SetTimer(wnd, 1, (UINT)durMs, NULL);
	}
}

extern "C" void VstLiveMidiSysex(int portIndex0to2, const unsigned char* data,
	int bytes)
{
	if (portIndex0to2 < 0 || portIndex0to2 > 2 || !data || bytes <= 0) return;
	LiveSysexDescribe(data, bytes);
	if (VstMidiSysexIsGsReset(data, bytes) || VstMidiSysexIsGmOn(data, bytes) ||
		VstMidiSysexIsXgOn(data, bytes))
		LiveBankClear();
#ifndef KPIHOST32_BUILD
	if (LiveRemoteActive())
		g_kpiHost.VstLiveSysex((uint32_t)portIndex0to2, data, (uint32_t)bytes);
#endif
	EnterCriticalSection(&LiveEng().cs);
	int part = LiveMultiPart(portIndex0to2);
	if (part < 0) {
		const int b0 = portIndex0to2 * 16;
		for (int i = b0; i < b0 + 16 && i < 32; ++i)
			if (LivePartLoaded(i)) { part = i; break; }
	}
	/* GS/XG reset is for the VST2 multi (SC-VA). Overlay VST3 kits must not
	   see it — process() stalls and the song buffer underruns. */
	if (part >= 0 && part < 32 && !LiveEng().live[part].vst3)
		LivePendPushSysex(LiveEng().live[part], data, bytes);
	{
		const int b0 = portIndex0to2 * 16;
		for (int i = b0; i < b0 + 16 && i < 32; ++i) {
			if (i == part) continue;
			if (!LivePartLoaded(i)) continue;
			if (LiveEng().live[i].vst3) continue;
			LivePendPushSysex(LiveEng().live[i], data, bytes);
		}
	}
	LeaveCriticalSection(&LiveEng().cs);
}

// The plug-in draws its own editor, and VST2 requires effEditIdle for the
// meters and animations to advance. Both the window and the idle pump must
// belong to the thread that loaded the module, so KpiHost32 marshals every
// call here onto its plug-in UI thread.
struct LiveEditorRect { short top, left, bottom, right; };

/* Snapshot of getState taken while the editor is still open (before editClose).
   Host32 notifies ogg asynchronously AFTER close — without this, GET often
   returns empty/default HALion Home state. */
static unsigned char* g_closeSnapComp[33];
static int g_closeSnapCompLen[33];
static unsigned char* g_closeSnapCtrl[33];
static int g_closeSnapCtrlLen[33];

static void LiveCloseSnapClear(int part1to32)
{
	if (part1to32 < 1 || part1to32 > 32) return;
	if (g_closeSnapComp[part1to32]) { free(g_closeSnapComp[part1to32]); g_closeSnapComp[part1to32] = NULL; }
	if (g_closeSnapCtrl[part1to32]) { free(g_closeSnapCtrl[part1to32]); g_closeSnapCtrl[part1to32] = NULL; }
	g_closeSnapCompLen[part1to32] = g_closeSnapCtrlLen[part1to32] = 0;
}

static void LiveCloseSnapCapture(int part1to32)
{
	if (part1to32 < 1 || part1to32 > 32) return;
	LiveCloseSnapClear(part1to32);
	LivePart& p = LiveEng().live[part1to32 - 1];
	if (!p.vst3) return;
	/* Soft-close path holds editPause and keeps the view — getState here is OK.
	   (Old skip was for DestroyWindow/removed hang racing GET from ogg.) */
	unsigned char* comp = NULL; int compLen = 0;
	unsigned char* ctrl = NULL; int ctrlLen = 0;
	EnterCriticalSection(&g_eng.cs);
	__try {
		Vst3GetComponentState(p.vst3, &comp, &compLen);
		Vst3GetControllerState(p.vst3, &ctrl, &ctrlLen);
	} __except (EXCEPTION_EXECUTE_HANDLER) {
		if (comp) { free(comp); comp = NULL; compLen = 0; }
		if (ctrl) { free(ctrl); ctrl = NULL; ctrlLen = 0; }
	}
	LeaveCriticalSection(&g_eng.cs);
	g_closeSnapComp[part1to32] = comp;
	g_closeSnapCompLen[part1to32] = compLen > 0 ? compLen : 0;
	if (compLen <= 0 && comp) { free(comp); g_closeSnapComp[part1to32] = NULL; }
	g_closeSnapCtrl[part1to32] = ctrl;
	g_closeSnapCtrlLen[part1to32] = ctrlLen > 0 ? ctrlLen : 0;
	if (ctrlLen <= 0 && ctrl) { free(ctrl); g_closeSnapCtrl[part1to32] = NULL; }
}

static int LivePathSoftState(const wchar_t* path)
{
	return ContainsI(path, L"SampleTank") || ContainsI(path, L"Sample Tank") ||
		ContainsI(path, L"Kontakt") ? 1 : 0;
}

/* Isolated from VstLiveGetState/SetState: those use C++ objects (std::vector)
   and MSVC C2712 forbids __try in the same function. */
static int LiveVst2GetChunk(AEffect* e, unsigned char** outBytes, int* outLen)
{
	if (!e || !e->dispatcher || !outBytes || !outLen) return 0;
	void* ptr = NULL;
	VstIntPtr sz = 0;
	__try { sz = e->dispatcher(e, effGetChunk, 0, 0, &ptr, 0); }
	__except (EXCEPTION_EXECUTE_HANDLER) { sz = 0; ptr = NULL; }
	if (sz > 0 && ptr && sz < (VstIntPtr)(64 * 1024 * 1024)) {
		unsigned char* mem = (unsigned char*)malloc((size_t)sz);
		if (mem) {
			memcpy(mem, ptr, (size_t)sz);
			*outBytes = mem;
			*outLen = (int)sz;
			return 1;
		}
	}
	return 0;
}

static int LiveVst2SetChunk(AEffect* e, const unsigned char* bytes, int len)
{
	if (!e || !e->dispatcher || !bytes || len <= 0) return 0;
	VstIntPtr r = 0;
	__try {
		r = e->dispatcher(e, effSetChunk, 0, len, (void*)bytes, 0);
	} __except (EXCEPTION_EXECUTE_HANDLER) { r = 0; }
	(void)r;
	return 1;
}

extern "C" int VstLiveGetState(int part1to32, int which, unsigned char** outBytes, int* outLen)
{
	if (outBytes) *outBytes = NULL;
	if (outLen) *outLen = 0;
	if (part1to32 < 1 || part1to32 > 32 || which < 0 || which > 1 || !outBytes || !outLen)
		return 0;
	/* Prefer snapshot taken while the editor was still open (MediaBay patch). */
	if (which == 0 && g_closeSnapComp[part1to32] && g_closeSnapCompLen[part1to32] > 0) {
		unsigned char* mem = (unsigned char*)malloc((size_t)g_closeSnapCompLen[part1to32]);
		if (!mem) return 0;
		memcpy(mem, g_closeSnapComp[part1to32], (size_t)g_closeSnapCompLen[part1to32]);
		*outBytes = mem;
		*outLen = g_closeSnapCompLen[part1to32];
		return 1;
	}
	if (which == 1 && g_closeSnapCtrl[part1to32] && g_closeSnapCtrlLen[part1to32] > 0) {
		unsigned char* mem = (unsigned char*)malloc((size_t)g_closeSnapCtrlLen[part1to32]);
		if (!mem) return 0;
		memcpy(mem, g_closeSnapCtrl[part1to32], (size_t)g_closeSnapCtrlLen[part1to32]);
		*outBytes = mem;
		*outLen = g_closeSnapCtrlLen[part1to32];
		return 1;
	}
	LivePart& p = LiveEng().live[part1to32 - 1];
#ifndef KPIHOST32_BUILD
	if (p.remote) {
		/* Pipe returns Host32 close-snap when present; Host32 skips live getState
		   for SampleTank/Kontakt (those hang). */
		std::vector<uint8_t> blob;
		if (!g_kpiHost.VstLiveGetState((uint32_t)part1to32, (uint32_t)which, blob))
			return 0;
		if (blob.empty()) return 0;
		unsigned char* mem = (unsigned char*)malloc(blob.size());
		if (!mem) return 0;
		memcpy(mem, blob.data(), blob.size());
		*outBytes = mem;
		*outLen = (int)blob.size();
		return 1;
	}
#endif
	/* In-process soft plugs: close-snap only (above); never live getState. */
	if (LivePathSoftState(p.path))
		return 0;
	int ok = 0;
	EnterCriticalSection(&g_eng.cs);
	if (p.vst3) {
		if (which == 0)
			ok = Vst3GetComponentState(p.vst3, outBytes, outLen);
		else
			ok = Vst3GetControllerState(p.vst3, outBytes, outLen);
	} else if (p.effect && which == 0) {
		ok = LiveVst2GetChunk(p.effect, outBytes, outLen);
	}
	LeaveCriticalSection(&g_eng.cs);
	return ok;
}

/* Host32 Home-dismiss re-apply: SET_STATE must stash blobs in-process
   (ogg's pending heaps are a different address space). */
static void LivePendingStateStore(int part1to32,
	const unsigned char* comp, int compLen,
	const unsigned char* ctrl, int ctrlLen);
static void LivePendingStateStoreWhich(int part1to32, int which,
	const unsigned char* bytes, int len);

extern "C" int VstLiveSetState(int part1to32, int which, const unsigned char* bytes, int len)
{
	if (part1to32 < 1 || part1to32 > 32 || which < 0 || which > 1 || !bytes || len <= 0)
		return 0;
	LivePart& p = LiveEng().live[part1to32 - 1];
#ifndef KPIHOST32_BUILD
	if (p.remote) {
		return g_kpiHost.VstLiveSetState((uint32_t)part1to32, (uint32_t)which,
			bytes, (uint32_t)len) ? 1 : 0;
	}
#endif
	int ok = 0;
	EnterCriticalSection(&g_eng.cs);
	if (p.vst3) {
		if (which == 0)
			ok = Vst3SetComponentState(p.vst3, bytes, len);
		else
			ok = Vst3SetControllerState(p.vst3, bytes, len);
	} else if (p.effect && which == 0) {
		ok = LiveVst2SetChunk(p.effect, bytes, len);
	}
	LeaveCriticalSection(&g_eng.cs);
	if (ok)
		LivePendingStateStoreWhich(part1to32, which, bytes, len);
	return ok;
}

extern "C" int VstLiveApplyStates(int part1to32,
	const unsigned char* comp, int compLen,
	const unsigned char* ctrl, int ctrlLen)
{
	if (part1to32 < 1 || part1to32 > 32 || !comp || compLen <= 0) return 0;
	LivePart& p = LiveEng().live[part1to32 - 1];
#ifndef KPIHOST32_BUILD
	if (p.remote) {
		if (!g_kpiHost.VstLiveSetState((uint32_t)part1to32, 0, comp, (uint32_t)compLen))
			return 0;
		if (ctrl && ctrlLen > 0)
			g_kpiHost.VstLiveSetState((uint32_t)part1to32, 1, ctrl, (uint32_t)ctrlLen);
		return 1;
	}
#endif
	int ok = 0;
	EnterCriticalSection(&LiveEng().cs);
	if (p.vst3)
		ok = Vst3ApplyStates(p.vst3, comp, compLen, ctrl, ctrlLen);
	else if (p.effect)
		ok = LiveVst2SetChunk(p.effect, comp, compLen);
	LeaveCriticalSection(&LiveEng().cs);
	if (ok)
		LivePendingStateStore(part1to32, comp, compLen, ctrl, ctrlLen);
	return ok;
}

extern "C" int VstLiveCaptureStates(int part1to32,
	unsigned char** outComp, int* outCompLen,
	unsigned char** outCtrl, int* outCtrlLen)
{
	if (outComp) *outComp = NULL;
	if (outCompLen) *outCompLen = 0;
	if (outCtrl) *outCtrl = NULL;
	if (outCtrlLen) *outCtrlLen = 0;
	if (part1to32 < 1 || part1to32 > 32) return 0;
	int any = 0;
	if (outComp && outCompLen) {
		if (VstLiveGetState(part1to32, 0, outComp, outCompLen) && *outCompLen > 0)
			any = 1;
	}
	if (outCtrl && outCtrlLen) {
		if (VstLiveGetState(part1to32, 1, outCtrl, outCtrlLen) && *outCtrlLen > 0)
			any = 1;
	}
	return any;
}


enum { LIVE_EDITOR_IDLE_TIMER = 1, LIVE_EDITOR_HOME_TIMER = 2 };

static int g_liveHomeAttempt[33];
static int g_liveHomeApplyWait[33];
static unsigned char* g_pendComp[33];
static int g_pendCompLen[33];
static unsigned char* g_pendCtrl[33];
static int g_pendCtrlLen[33];

static void LivePendingStateClear(int part1to32)
{
	if (part1to32 < 1 || part1to32 > 32) return;
	if (g_pendComp[part1to32]) { free(g_pendComp[part1to32]); g_pendComp[part1to32] = NULL; }
	if (g_pendCtrl[part1to32]) { free(g_pendCtrl[part1to32]); g_pendCtrl[part1to32] = NULL; }
	g_pendCompLen[part1to32] = g_pendCtrlLen[part1to32] = 0;
}

static void LivePendingStateStoreWhich(int part1to32, int which,
	const unsigned char* bytes, int len)
{
	if (part1to32 < 1 || part1to32 > 32 || !bytes || len <= 0) return;
	unsigned char* c = (unsigned char*)malloc((size_t)len);
	if (!c) return;
	memcpy(c, bytes, (size_t)len);
	if (which == 0) {
		if (g_pendComp[part1to32]) free(g_pendComp[part1to32]);
		g_pendComp[part1to32] = c;
		g_pendCompLen[part1to32] = len;
	} else {
		if (g_pendCtrl[part1to32]) free(g_pendCtrl[part1to32]);
		g_pendCtrl[part1to32] = c;
		g_pendCtrlLen[part1to32] = len;
	}
}

static void LivePendingStateStore(int part1to32,
	const unsigned char* comp, int compLen,
	const unsigned char* ctrl, int ctrlLen)
{
	if (part1to32 < 1 || part1to32 > 32 || !comp || compLen <= 0) return;
	LivePendingStateClear(part1to32);
	unsigned char* c = (unsigned char*)malloc((size_t)compLen);
	if (!c) return;
	memcpy(c, comp, (size_t)compLen);
	g_pendComp[part1to32] = c;
	g_pendCompLen[part1to32] = compLen;
	if (ctrl && ctrlLen > 0) {
		unsigned char* u = (unsigned char*)malloc((size_t)ctrlLen);
		if (u) {
			memcpy(u, ctrl, (size_t)ctrlLen);
			g_pendCtrl[part1to32] = u;
			g_pendCtrlLen[part1to32] = ctrlLen;
		}
	}
}

static void LivePendingStateApply(int part1to32)
{
	if (part1to32 < 1 || part1to32 > 32) return;
	if (!g_pendComp[part1to32] || g_pendCompLen[part1to32] <= 0) return;
	VstLiveApplyStates(part1to32, g_pendComp[part1to32], g_pendCompLen[part1to32],
		g_pendCtrl[part1to32], g_pendCtrlLen[part1to32]);
}

static int LivePathNeedsHomeDismiss(const wchar_t* path)
{
	if (!path || !path[0]) return 0;
	if (ContainsI(path, L"SampleTank") || ContainsI(path, L"Sample Tank"))
		return 2;
	if (ContainsI(path, L"HALion") && !ContainsI(path, L"Sonic"))
		return 1;
	return 0;
}

static HWND LiveFindHomeClickTarget(HWND host)
{
	if (!host || !IsWindow(host)) return NULL;
	struct Ctx { HWND best; int bestArea; HWND empty; } ctx = {};
	ctx.bestArea = -1;
	EnumChildWindows(host, [](HWND c, LPARAM lp) -> BOOL {
		Ctx* x = (Ctx*)lp;
		wchar_t cls[128] = {}, title[256] = {};
		GetClassNameW(c, cls, 128);
		GetWindowTextW(c, title, 256);
		RECT r = {};
		GetClientRect(c, &r);
		const int area = r.right * r.bottom;
		const int stein = (wcsstr(cls, L"SteinbergWindow") != NULL) ? 1 : 0;
		if (stein && wcsstr(title, L"empty"))
			x->empty = c;
		if (stein && area > x->bestArea) {
			x->bestArea = area;
			x->best = c;
		}
		return TRUE;
	}, (LPARAM)&ctx);
	if (ctx.empty) return ctx.empty;
	return ctx.best;
}

static int LiveHomeTitleLooksOpen(HWND plug)
{
	if (!plug) return 0;
	wchar_t title[256] = {};
	GetWindowTextW(plug, title, 256);
	if (!title[0]) return 0;
	if (wcsstr(title, L"empty")) return 1;
	if (wcsstr(title, L"Home")) return 1;
	return 0;
}

static void LiveClickClientFrac(HWND hwnd, double fx, double fy)
{
	if (!hwnd || !IsWindow(hwnd)) return;
	RECT cr = {};
	if (!GetClientRect(hwnd, &cr) || cr.right < 8 || cr.bottom < 8) return;
	if (fx < 0) fx = 0; if (fx > 1) fx = 1;
	if (fy < 0) fy = 0; if (fy > 1) fy = 1;
	POINT pt = { (int)(cr.right * fx + 0.5), (int)(cr.bottom * fy + 0.5) };
	ClientToScreen(hwnd, &pt);
	HWND top = GetAncestor(hwnd, GA_ROOT);
	if (top) SetForegroundWindow(top);
	else SetForegroundWindow(hwnd);
	Sleep(40);
	SetCursorPos(pt.x, pt.y);
	for (int i = 0; i < 20; ++i) {
		Sleep(25);
		POINT cur = {};
		GetCursorPos(&cur);
		if (abs(cur.x - pt.x) <= 2 && abs(cur.y - pt.y) <= 2)
			break;
		SetCursorPos(pt.x, pt.y);
	}
	mouse_event(MOUSEEVENTF_LEFTDOWN, 0, 0, 0, 0);
	Sleep(40);
	mouse_event(MOUSEEVENTF_LEFTUP, 0, 0, 0, 0);
}

static BOOL CALLBACK LiveCloseMediaBayEnum(HWND h, LPARAM lp)
{
	HWND keepHost = (HWND)lp;
	if (!IsWindowVisible(h) || h == keepHost) return TRUE;
	wchar_t cls[128] = {}, title[256] = {};
	GetClassNameW(h, cls, 128);
	GetWindowTextW(h, title, 256);
	if (!cls[0]) return TRUE;
	if (wcscmp(cls, L"OggVstLiveEditor") == 0) return TRUE;
	RECT wr = {};
	GetWindowRect(h, &wr);
	if (wr.left < -10000) return TRUE;
	/* Never WM_CLOSE MediaBay / Library — user picks patches there; closing
	   mid-browse crashes HALion. Only poke first-run modal blockers. */
	if (wcsstr(title, L"MediaBay") || wcsstr(title, L"Media Bay") ||
		wcsstr(title, L"Library") || wcsstr(title, L"Content"))
		return TRUE;
	const int stein = (wcsstr(cls, L"SteinbergWindow") != NULL) ? 1 : 0;
	if (stein && (wcsstr(title, L"Select Media") || wcsstr(title, L"Missing") ||
		wcsstr(title, L"Activation") || wcsstr(title, L"License"))) {
		PostMessageW(h, WM_CLOSE, 0, 0);
	}
	return TRUE;
}

static void LiveDismissMediaBayObstructions(HWND host)
{
	EnumWindows(LiveCloseMediaBayEnum, (LPARAM)host);
	HWND plug = LiveFindHomeClickTarget(host);
	if (plug && IsWindow(plug) && LiveHomeTitleLooksOpen(plug)) {
		PostMessageW(plug, WM_KEYDOWN, VK_ESCAPE, 1);
		PostMessageW(plug, WM_KEYUP, VK_ESCAPE, 1 | (1u << 31));
		SetForegroundWindow(host);
	}
}

static void LiveEditorArmHomeDismiss(HWND host, int part1to32)
{
	if (!host || part1to32 < 1 || part1to32 > 32) return;
	const wchar_t* path = LiveEng().live[part1to32 - 1].path;
	if (LivePathNeedsHomeDismiss(path) != 1) return;
	/* Fresh tone assign: do NOT steal mouse / Esc / close dialogs — that races
	   MediaBay + UI keyboard and crashes HALion. Only auto-dismiss when we
	   must re-apply a pending song state after Home. */
	if (!g_pendComp[part1to32] || g_pendCompLen[part1to32] <= 0)
		return;
	g_liveHomeAttempt[part1to32] = 0;
	g_liveHomeApplyWait[part1to32] = 0;
	SetTimer(host, LIVE_EDITOR_HOME_TIMER, 1500, NULL);
}

static void LiveEditorHomeTimerTick(HWND host, int part1to32)
{
	if (!host || part1to32 < 1 || part1to32 > 32) return;
	/* Drop pending if user already cleared it / no blob left. */
	if (!g_pendComp[part1to32] || g_pendCompLen[part1to32] <= 0) {
		KillTimer(host, LIVE_EDITOR_HOME_TIMER);
		g_liveHomeApplyWait[part1to32] = 0;
		return;
	}
	HWND plug = LiveFindHomeClickTarget(host);
	if (!plug) {
		int& att = g_liveHomeAttempt[part1to32];
		++att;
		if (att <= 8) {
			SetTimer(host, LIVE_EDITOR_HOME_TIMER, 500, NULL);
			return;
		}
		LivePendingStateApply(part1to32);
		LivePendingStateClear(part1to32);
		g_liveHomeApplyWait[part1to32] = 0;
		KillTimer(host, LIVE_EDITOR_HOME_TIMER);
		return;
	}
	/* Home closed (or never shown): wait briefly then re-apply pending state. */
	if (!LiveHomeTitleLooksOpen(plug) || g_liveHomeApplyWait[part1to32]) {
		if (!g_liveHomeApplyWait[part1to32]) {
			g_liveHomeApplyWait[part1to32] = 1;
			SetTimer(host, LIVE_EDITOR_HOME_TIMER, 700, NULL);
			return;
		}
		LivePendingStateApply(part1to32);
		LivePendingStateClear(part1to32);
		g_liveHomeApplyWait[part1to32] = 0;
		KillTimer(host, LIVE_EDITOR_HOME_TIMER);
		return;
	}
	int& att = g_liveHomeAttempt[part1to32];
	++att;
	if (att == 1)
		LiveDismissMediaBayObstructions(host);
	/* Soft: Esc only (no mouse_event). Synthetic clicks fight the user. */
	if (att <= 3) {
		PostMessageW(plug, WM_KEYDOWN, VK_ESCAPE, 1);
		PostMessageW(plug, WM_KEYUP, VK_ESCAPE, 1 | (1u << 31));
		SetTimer(host, LIVE_EDITOR_HOME_TIMER, 1000, NULL);
		return;
	}
	g_liveHomeApplyWait[part1to32] = 1;
	SetTimer(host, LIVE_EDITOR_HOME_TIMER, 700, NULL);
}

static LRESULT CALLBACK LiveEditorWndProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
	const int part = (int)GetWindowLongPtrW(h, GWLP_USERDATA);
	if (part >= 1 && part <= 32) {
		if (m == WM_TIMER && w == LIVE_EDITOR_IDLE_TIMER) {
			AEffect* e = LiveEng().live[part - 1].effect;
			if (e && e->dispatcher) {
				__try { e->dispatcher(e, effEditIdle, 0, 0, NULL, 0); }
				__except (EXCEPTION_EXECUTE_HANDLER) {}
			}
			return 0;
		}
		if (m == WM_TIMER && w == LIVE_EDITOR_HOME_TIMER) {
			LiveEditorHomeTimerTick(h, part);
			return 0;
		}
		if (m == WM_CLOSE) {
			/* Do NOT LiveAudioStop here — tears down SHM while ogg drains and
			   freezes when SampleTank editClose is slow. editPause inside
			   VstLiveEditorClose is enough (same as EDITOR_OPEN path). */
			VstLiveEditorClose(part);
			return 0;
		}
	}
	return DefWindowProcW(h, m, w, l);
}


extern "C" int VstApplyMpw3Binds(const wchar_t* mpw3Path, int openEditor)
{
	if (!mpw3Path || !mpw3Path[0]) return 0;
	SasamiSong song;
	SasamiSongInit(&song);
	if (!SasamiLoadFileW(mpw3Path, &song) || !song.hasMpw3Trailer) {
		SasamiSongFree(&song);
		return 0;
	}
	int n = 0;
	HWND waitOwner = GetActiveWindow();
	if (!waitOwner) waitOwner = GetForegroundWindow();
	for (int i = 0; i < 32; i++) {
		if (!song.vstPath[i][0]) continue;
		const wchar_t* pp = song.vstPath[i];
		const size_t len = wcslen(pp);
		int is3 = 0;
		if (len >= 5 && _wcsicmp(pp + len - 5, L".vst3") == 0)
			is3 = 1;
		int already = 0;
		if (VstLivePartIsLoaded(i + 1)) {
			wchar_t cur[520];
			cur[0] = 0;
			if (VstLivePartGetPath(i + 1, cur, 520) && cur[0] && _wcsicmp(cur, pp) == 0)
				already = 1;
		}
		/* 同じポートに同じマルチが載っていれば 32 回ロードしない。ch はそのまま渡る。 */
		if (!already) {
			const int b0 = (i / 16) * 16;
			for (int j = b0; j < b0 + 16 && j < 32; ++j) {
				if (j == i || !VstLivePartIsLoaded(j + 1)) continue;
				wchar_t cur[520];
				cur[0] = 0;
				if (VstLivePartGetPath(j + 1, cur, 520) && cur[0] && _wcsicmp(cur, pp) == 0) {
					already = 1;
					break;
				}
			}
		}
		int loadedOk = already;
		if (!already) {
			const wchar_t* waitName = pp;
			if (const wchar_t* slash = wcsrchr(pp, L'\\')) waitName = slash + 1;
			VstWaitShowLoad(waitOwner, waitName);
			loadedOk = (VstLiveLoadPart(i + 1, pp, is3) == 0) ? 1 : 0;
			VstWaitHide();
		}
		if (!loadedOk) continue;
		++n;
		/* Keep the incoming MIDI channel. sendCh=0 remapped Groove Agent
		   drums (ch10) onto ch1 and the kit stayed silent. */
		{
			int force = song.vstForceCh[i];
			if (ContainsI(pp, L"Groove Agent") || force < 0)
				force = -1;
			VstLiveSetSendChannel(i + 1, force);
		}
		if (song.vstCompLen[i] > 0 && song.vstComp[i]) {
			VstLiveApplyStates(i + 1, song.vstComp[i], (int)song.vstCompLen[i],
				song.vstCtrl[i], (int)song.vstCtrlLen[i]);
			LivePendingStateStore(i + 1, song.vstComp[i], (int)song.vstCompLen[i],
				song.vstCtrl[i], (int)song.vstCtrlLen[i]);
			if (openEditor && !already)
				VstLiveEditorOpenAsync(i + 1);
		} else if (song.vstProg[i] >= 0 && !(is3 && NeedsUserPatch(pp, pp))) {
			VstLiveSetProgram(i + 1, song.vstProg[i]);
			if (openEditor && !already && LivePathNeedsHomeDismiss(pp))
				VstLiveEditorOpenAsync(i + 1);
		}
	}
	SasamiSongFree(&song);
	return n;
}

static HWND LiveEditorCreateHostWnd(int part1to32)
{
	static int registered = 0;
	if (!registered) {
		WNDCLASSEXW wc = {};
		wc.cbSize = sizeof(wc);
		wc.lpfnWndProc = LiveEditorWndProc;
		wc.hInstance = GetModuleHandleW(NULL);
		wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
		wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
		wc.lpszClassName = L"OggVstLiveEditor";
		RegisterClassExW(&wc);
		registered = 1;
	}
	wchar_t title[64];
	_snwprintf_s(title, _TRUNCATE, L"VST %d", part1to32);
	HWND h = CreateWindowExW(0, L"OggVstLiveEditor", title,
		WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
		CW_USEDEFAULT, CW_USEDEFAULT, 640, 480, NULL, NULL,
		GetModuleHandleW(NULL), NULL);
	if (h) SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)part1to32);
	return h;
}

// ---------------------------------------------------------------------------
// Live monitor audio (composer / tone map / editor).
// Mirrors CVstHostDlg::AudioThread: keep process() fed and waveOut draining.
// Without this, KpiHost32 SHM fills and HALionâs UI keyboard notes die instantly.
// ---------------------------------------------------------------------------
#ifndef KPIHOST32_BUILD
enum { LIVE_MON_FRAMES = 512, LIVE_MON_BUFS = 4 };

struct LiveMonitorState {
	HANDLE thread;
	HANDLE stop;
	HANDLE wake;
	HWAVEOUT wave;
	volatile LONG running;
	volatile LONG want;
};
static LiveMonitorState g_liveMon = {};

static int LiveAnyPartLoadedUnlocked(void)
{
	for (int i = 0; i < 32; ++i) {
		const LivePart& p = LiveEng().live[i];
		if (p.effect || p.vst3 || p.remote) return 1;
	}
	return 0;
}

static unsigned __stdcall LiveMonitorThreadProc(void*)
{
	WAVEHDR hdr[LIVE_MON_BUFS];
	BYTE* pcm[LIVE_MON_BUFS];
	memset(hdr, 0, sizeof(hdr));
	memset(pcm, 0, sizeof(pcm));
	const int bytes = LIVE_MON_FRAMES * 4;
	for (int b = 0; b < LIVE_MON_BUFS; ++b) {
		pcm[b] = (BYTE*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, (SIZE_T)bytes);
		if (!pcm[b]) goto done;
		hdr[b].lpData = (LPSTR)pcm[b];
		hdr[b].dwBufferLength = (DWORD)bytes;
		waveOutPrepareHeader(g_liveMon.wave, &hdr[b], sizeof(WAVEHDR));
		waveOutWrite(g_liveMon.wave, &hdr[b], sizeof(WAVEHDR));
	}
	InterlockedExchange(&g_liveMon.running, 1);
	float L[LIVE_MON_FRAMES], R[LIVE_MON_FRAMES];
	while (WaitForSingleObject(g_liveMon.stop, 0) != WAIT_OBJECT_0) {
		if (LiveAudioAbort())
			break;
		/* Yield when VST Host dialog owns playback. */
		if (g_vstHostDlg && ::IsWindow(g_vstHostDlg->GetSafeHwnd()))
			break;
		if (VstSongUseLiveBinds())
			break;
		if (!LiveAnyPartLoadedUnlocked() && !InterlockedCompareExchange(&g_liveMon.want, 0, 0))
			break;
		int queued = 0;
		for (int b = 0; b < LIVE_MON_BUFS; ++b) {
			if (!(hdr[b].dwFlags & WHDR_DONE)) { ++queued; continue; }
			waveOutUnprepareHeader(g_liveMon.wave, &hdr[b], sizeof(WAVEHDR));
			VstLiveRender(L, R, LIVE_MON_FRAMES);
			short* s = (short*)pcm[b];
			for (int i = 0; i < LIVE_MON_FRAMES; ++i) {
				float l = L[i], r = R[i];
				if (l < -1) l = -1; if (l > 1) l = 1;
				if (r < -1) r = -1; if (r > 1) r = 1;
				s[i * 2] = (short)(l * 32767.f);
				s[i * 2 + 1] = (short)(r * 32767.f);
			}
			hdr[b].dwFlags = 0;
			waveOutPrepareHeader(g_liveMon.wave, &hdr[b], sizeof(WAVEHDR));
			waveOutWrite(g_liveMon.wave, &hdr[b], sizeof(WAVEHDR));
			++queued;
		}
		if (!queued) WaitForSingleObject(g_liveMon.wake, 30);
		else WaitForSingleObject(g_liveMon.wake, 5);
	}
done:
	InterlockedExchange(&g_liveMon.running, 0);
	if (g_liveMon.wave) {
		waveOutReset(g_liveMon.wave);
		for (int b = 0; b < LIVE_MON_BUFS; ++b) {
			if (pcm[b]) {
				waveOutUnprepareHeader(g_liveMon.wave, &hdr[b], sizeof(WAVEHDR));
				HeapFree(GetProcessHeap(), 0, pcm[b]);
			}
		}
	}
	return 0;
}

extern "C" void VstLiveMonitorStop(void)
{
	InterlockedExchange(&g_liveMon.want, 0);
	if (g_liveMon.stop) SetEvent(g_liveMon.stop);
	if (g_liveMon.wake) SetEvent(g_liveMon.wake);
	if (g_liveMon.thread) {
		WaitForSingleObject(g_liveMon.thread, 4000);
		CloseHandle(g_liveMon.thread);
		g_liveMon.thread = NULL;
	}
	if (g_liveMon.wave) {
		waveOutClose(g_liveMon.wave);
		g_liveMon.wave = NULL;
	}
	if (g_liveMon.stop) { CloseHandle(g_liveMon.stop); g_liveMon.stop = NULL; }
	if (g_liveMon.wake) { CloseHandle(g_liveMon.wake); g_liveMon.wake = NULL; }
	InterlockedExchange(&g_liveMon.running, 0);
}

extern "C" void VstLiveMonitorEnsure(void)
{
	if (InterlockedCompareExchange(&g_liveShuttingDown, 0, 0)
		|| InterlockedCompareExchange(&g_appExiting, 0, 0))
		return;
	/* 譜面の試し再生中は曲 DS が process() する。終わったあともフラグが残ると
	   モニターが起きず、VST2/3 の音色クリック／MediaBay 鍵盤が無音になる。
	   playy==0 は Plays() の準備中。endflg==0 は曲がまだ鳴っている。
	   ここで waveOut を開くと、停止時に積んだ 1.5 秒タイマーが再生を奪い、
	   1小節だけ鳴ってから無音のまま終端まで進む。 */
	if (VstSongUseLiveBinds()) {
		/* 鳴っているあいだだけ戻す。停止（playy==0）や曲終了はモニターを起こす。 */
		if (playy != 0 && endflg == 0)
			return;
		VstSongUseLiveBindsSet(0);
	}
	InterlockedExchange(&g_liveMon.want, 1);
	if (g_vstHostDlg && ::IsWindow(g_vstHostDlg->GetSafeHwnd())) {
		/* ホスト窓があるときはそちらの AudioThread。曲が Pause したままだと無音。 */
		VstHostPauseForSong(0);
		if (g_vstHostDlg->AudioIsRunning())
			return;
	}
	if (InterlockedCompareExchange(&g_liveMon.running, 0, 0))
		return;
	if (g_liveMon.thread) {
		if (WaitForSingleObject(g_liveMon.thread, 800) == WAIT_OBJECT_0) {
			CloseHandle(g_liveMon.thread);
			g_liveMon.thread = NULL;
		} else {
			VstLiveMonitorStop();
		}
	}
	VstLiveMonitorStop(); /* clean handles */
	InterlockedExchange(&g_liveMon.want, 1);
	g_liveMon.stop = CreateEventW(NULL, TRUE, FALSE, NULL);
	g_liveMon.wake = CreateEventW(NULL, FALSE, FALSE, NULL);
	if (!g_liveMon.stop || !g_liveMon.wake) { VstLiveMonitorStop(); return; }
	WAVEFORMATEX wf = { WAVE_FORMAT_PCM, 2, SAMPLE_RATE, SAMPLE_RATE * 4, 4, 16, 0 };
	if (waveOutOpen(&g_liveMon.wave, WAVE_MAPPER, &wf,
		(DWORD_PTR)g_liveMon.wake, 0, CALLBACK_EVENT) != MMSYSERR_NOERROR) {
		g_liveMon.wave = NULL;
		VstLiveMonitorStop();
		return;
	}
	unsigned tid = 0;
	g_liveMon.thread = (HANDLE)_beginthreadex(NULL, 0, LiveMonitorThreadProc, NULL, 0, &tid);
	if (g_liveMon.thread)
		SetThreadPriority(g_liveMon.thread, THREAD_PRIORITY_ABOVE_NORMAL);
	else
		VstLiveMonitorStop();
}
#else
extern "C" void VstLiveMonitorEnsure(void) {}
extern "C" void VstLiveMonitorStop(void) {}
extern "C" void VstLiveMonitorEnsureDelayed(void) {}
extern "C" void VstLiveMonitorCancelDelayed(void) {}
#endif


static volatile LONG g_liveEditorClosing = 0;

extern "C" void VstLiveEditorSetNotifyHwnd(HWND hwnd)
{
#ifndef KPIHOST32_BUILD
	g_liveEdNotifyHwnd = hwnd;
#else
	(void)hwnd;
#endif
}

extern "C" void VstLiveEditorSetNotifyHwnd2(HWND hwnd)
{
#ifndef KPIHOST32_BUILD
	g_liveEdNotifyHwnd2 = hwnd;
#else
	(void)hwnd;
#endif
}

extern "C" void VstLiveEditorClearClosingQuiet(void)
{
	InterlockedExchange(&g_liveEditorClosing, 0);
}

#ifndef KPIHOST32_BUILD
enum { WM_VST_LIVE_ED_OPEN_ASYNC = WM_APP + 9101 };
enum { WM_VST_LIVE_MON_ENSURE_DELAYED = WM_APP + 9102 };
static HWND g_vstEdPumpWnd = NULL;
static volatile LONG g_vstEdOpenCancel = 0;

static LRESULT CALLBACK VstEdPumpWndProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
	if (m == WM_VST_LIVE_ED_OPEN_ASYNC) {
		if (InterlockedCompareExchange(&g_vstEdOpenCancel, 0, 0))
			return 0;
		(void)VstLiveEditorOpen((int)w);
		return 0;
	}
	if (m == WM_VST_LIVE_MON_ENSURE_DELAYED) {
		SetTimer(h, 1, 1500, NULL);
		return 0;
	}
	if (m == WM_TIMER && w == 1) {
		KillTimer(h, 1);
		VstLiveMonitorEnsure();
		return 0;
	}
	return DefWindowProcW(h, m, w, l);
}

static HWND VstEdPumpEnsure(void)
{
	if (g_vstEdPumpWnd && IsWindow(g_vstEdPumpWnd)) return g_vstEdPumpWnd;
	static int reg = 0;
	if (!reg) {
		WNDCLASSEXW wc = {};
		wc.cbSize = sizeof(wc);
		wc.lpfnWndProc = VstEdPumpWndProc;
		wc.hInstance = GetModuleHandleW(NULL);
		wc.lpszClassName = L"OggVstLiveEdPump";
		RegisterClassExW(&wc);
		reg = 1;
	}
	g_vstEdPumpWnd = CreateWindowExW(0, L"OggVstLiveEdPump", L"", 0,
		0, 0, 0, 0, HWND_MESSAGE, NULL, GetModuleHandleW(NULL), NULL);
	return g_vstEdPumpWnd;
}

#ifndef KPIHOST32_BUILD
extern "C" void VstLiveMonitorEnsureDelayed(void)
{
	HWND pump = VstEdPumpEnsure();
	if (pump)
		PostMessageW(pump, WM_VST_LIVE_MON_ENSURE_DELAYED, 0, 0);
}

extern "C" void VstLiveMonitorCancelDelayed(void)
{
	if (g_vstEdPumpWnd && IsWindow(g_vstEdPumpWnd))
		KillTimer(g_vstEdPumpWnd, 1);
}
#endif

extern "C" void VstLiveEditorOpenCancelPending(void)
{
	InterlockedExchange(&g_vstEdOpenCancel, 1);
	MSG msg;
	while (g_vstEdPumpWnd && PeekMessageW(&msg, g_vstEdPumpWnd,
		WM_VST_LIVE_ED_OPEN_ASYNC, WM_VST_LIVE_ED_OPEN_ASYNC, PM_REMOVE)) {
	}
}

extern "C" int VstLiveEditorOpenAsync(int part1to32)
{
	if (part1to32 < 1 || part1to32 > 32) return -1;
	InterlockedExchange(&g_vstEdOpenCancel, 0);
	LivePart& p = LiveEng().live[part1to32 - 1];
	if (p.remote) {
		/* Host-like: open editor + keep draining SHM so HALion UI keyboard sounds.
		   (Crash was ednotify FILE_MAP_READ+Interlocked, not MonitorEnsure.) */
		if (g_vstEdPumpWnd && IsWindow(g_vstEdPumpWnd))
			KillTimer(g_vstEdPumpWnd, 1);
		const int ok = g_kpiHost.VstLiveEditorOpen((uint32_t)part1to32) ? 0 : -5;
		if (ok == 0) VstLiveMonitorEnsure();
		return ok;
	}
	HWND pump = VstEdPumpEnsure();
	if (!pump) return -4;
	if (!PostMessageW(pump, WM_VST_LIVE_ED_OPEN_ASYNC, (WPARAM)part1to32, 0))
		return -4;
	return 0;
}
#else
extern "C" void VstLiveEditorOpenCancelPending(void) {}
extern "C" int VstLiveEditorOpenAsync(int part1to32)
{
	return VstLiveEditorOpen(part1to32);
}
#endif

extern "C" void VstLiveSoftTeardownPart(int part1to32, void* hwnd)
{
	/* SampleTank: never destroy view/HWND here — that raced LiveAudio process()
	   and crashed on 再生確認. Soft-close only hides; unload uses Vst3Close. */
	(void)hwnd;
#ifdef KPIHOST32_BUILD
	if (part1to32 >= 1 && part1to32 <= 32)
		VstHost32_ClearEditorOpenMask(part1to32);
#else
	(void)part1to32;
#endif
}

extern "C" int VstLiveEditorOpen(int part1to32)
{
	if (part1to32 < 1 || part1to32 > 32) return -1;
	LivePart& p = LiveEng().live[part1to32 - 1];
#ifndef KPIHOST32_BUILD
	if (p.remote) {
		const int ok = g_kpiHost.VstLiveEditorOpen((uint32_t)part1to32) ? 0 : -5;
		if (ok == 0) VstLiveMonitorEnsure();
		return ok;
	}
#endif
	if (p.edWnd && IsWindow(p.edWnd)) {
		ShowWindow(p.edWnd, SW_SHOW);
		SetForegroundWindow(p.edWnd);
		return 0;
	}
	/* Soft-close may have released IPlugView and left an empty host.
	   That class paints BLACK_BRUSH, so showing it again is a black editor.
	   Reuse only while the plug-in view and a real child window are both still there. */
	if (g_liveSoftHiddenWnd[part1to32] && IsWindow(g_liveSoftHiddenWnd[part1to32])) {
		HWND host = g_liveSoftHiddenWnd[part1to32];
		HWND child = GetWindow(host, GW_CHILD);
		RECT cr = {};
		const int childOk = (child && GetClientRect(child, &cr)
			&& cr.right > 16 && cr.bottom > 16) ? 1 : 0;
		const int viewOk = (!p.vst3 || Vst3EditorAttached(p.vst3)) ? 1 : 0;
		if (viewOk && childOk) {
			g_liveSoftHiddenWnd[part1to32] = NULL;
			p.edWnd = host;
			SetWindowLongPtrW(host, GWLP_USERDATA, (LONG_PTR)part1to32);
			SetTimer(host, LIVE_EDITOR_IDLE_TIMER, 30, NULL);
			ShowWindow(host, SW_SHOW);
			InvalidateRect(child, NULL, TRUE);
			SetForegroundWindow(host);
#ifdef KPIHOST32_BUILD
			VstHost32_NotifyEditorOpened(part1to32);
#endif
#ifndef KPIHOST32_BUILD
			VstLiveMonitorEnsure();
#endif
			return 0;
		}
		g_liveSoftHiddenWnd[part1to32] = NULL;
		KillTimer(host, LIVE_EDITOR_IDLE_TIMER);
		KillTimer(host, LIVE_EDITOR_HOME_TIMER);
		SetWindowLongPtrW(host, GWLP_USERDATA, 0);
		ShowWindow(host, SW_HIDE);
		if (p.vst3 && Vst3EditorAttached(p.vst3))
			Vst3EditorCloseEx(p.vst3, 1);
	}
	const int wantVst3 = p.vst3 != NULL;
	if (!wantVst3) {
		if (!p.effect || !p.effect->dispatcher) return -2;
		if (!(p.effect->flags & effFlagsHasEditor)) return -3;
	}
	HWND host = LiveEditorCreateHostWnd(part1to32);
	if (!host) return -4;
	int cw = 640, chh = 480;
	if (wantVst3) {
		// VST3 hands back its own IPlugView instead of drawing into ours.
		if (Vst3EditorOpen(p.vst3, host, &cw, &chh) != 0) {
			DestroyWindow(host);
			return -6;
		}
	} else {
		VstIntPtr opened = 0;
		__try { opened = p.effect->dispatcher(p.effect, effEditOpen, 0, 0, host, 0); }
		__except (EXCEPTION_EXECUTE_HANDLER) { opened = 0; }
		LiveEditorRect* r = NULL;
		__try { p.effect->dispatcher(p.effect, effEditGetRect, 0, 0, &r, 0); }
		__except (EXCEPTION_EXECUTE_HANDLER) { r = NULL; }
		if (r && r->right > r->left) cw = r->right - r->left;
		if (r && r->bottom > r->top) chh = r->bottom - r->top;
		(void)opened;
	}
	// The size the plug-in reports is in its own pixels, which are the screen's
	// physical ones when it scales itself for a high-DPI monitor. Sizing the
	// frame with that number in a process that is not DPI aware leaves a black
	// margin around the view, so prefer the size of the window the plug-in
	// actually created: it is measured in the same space as the frame.
	{
		RECT cr = {};
		HWND child = GetWindow(host, GW_CHILD);
		if (child && GetClientRect(child, &cr) && cr.right > 16 && cr.bottom > 16) {
			cw = cr.right;
			chh = cr.bottom;
		}
	}
	RECT wr = { 0, 0, cw, chh };
	AdjustWindowRect(&wr, (DWORD)GetWindowLongW(host, GWL_STYLE), FALSE);
	SetWindowPos(host, NULL, 0, 0, wr.right - wr.left, wr.bottom - wr.top,
		SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
	p.edWnd = host;
	SetTimer(host, LIVE_EDITOR_IDLE_TIMER, 30, NULL);
	ShowWindow(host, SW_SHOW);
	SetForegroundWindow(host);
	LiveCloseSnapClear(part1to32);
	LiveEditorArmHomeDismiss(host, part1to32);
#ifdef KPIHOST32_BUILD
	VstHost32_NotifyEditorOpened(part1to32);
#endif
#ifndef KPIHOST32_BUILD
	VstLiveMonitorEnsure();
#endif
	return 0;
}

extern "C" void VstLiveEditorClose(int part1to32)
{
	if (part1to32 < 1 || part1to32 > 32) return;
#ifdef KPIHOST32_BUILD
	if (InterlockedCompareExchange(&g_liveAbandonPlugins, 0, 0)) {
		LiveEng().live[part1to32 - 1].edWnd = NULL;
		return;
	}
#endif
	LivePart& p = LiveEng().live[part1to32 - 1];
	const int prog = p.prog;
#ifndef KPIHOST32_BUILD
	if (p.remote) {
		if (InterlockedCompareExchange(&g_liveShuttingDown, 0, 0))
			return;
		/* Host32 closes on its UI thread then bumps SHM editorClosedSeq;
		   LiveRemoteMix posts WM_VST_LIVE_EDITOR_CLOSED for score capture. */
		g_kpiHost.VstLiveEditorClose((uint32_t)part1to32);
		return;
	}
#endif
	HWND h = p.edWnd;
	if (!h) {
		/* Already soft-hidden — still allow hard close from unload. */
		h = g_liveSoftHiddenWnd[part1to32];
		if (!h) return;
	}
	/* VST3 IPlugView::removed() hangs if process() is still on the audio
	   thread. Once that thread has joined, removed() is the real close.
	   During playback, hide only. */
#ifndef KPIHOST32_BUILD
	const int exiting = InterlockedCompareExchange(&g_appExiting, 0, 0) != 0;
#else
	const int exiting = 0;
#endif
	const int softClose = LiveAbandonNow() || (p.vst3 != NULL && !exiting);
	/* Snapshot getState WHILE editor is still open (view kept on soft-close). */
	LiveCloseSnapCapture(part1to32);
#ifdef KPIHOST32_BUILD
	VstHost32_NotifyEditorSnapLens(part1to32,
		(uint32_t)(g_closeSnapCompLen[part1to32] > 0 ? g_closeSnapCompLen[part1to32] : 0),
		(uint32_t)(g_closeSnapCtrlLen[part1to32] > 0 ? g_closeSnapCtrlLen[part1to32] : 0));
#endif
#ifndef KPIHOST32_BUILD
	if (g_liveEdNotifyHwnd && IsWindow(g_liveEdNotifyHwnd))
		PostMessageW(g_liveEdNotifyHwnd, WM_VST_LIVE_EDITOR_CLOSED,
			(WPARAM)part1to32, (LPARAM)prog);
	if (g_liveEdNotifyHwnd2 && IsWindow(g_liveEdNotifyHwnd2))
		PostMessageW(g_liveEdNotifyHwnd2, WM_VST_LIVE_EDITOR_CLOSED,
			(WPARAM)part1to32, (LPARAM)prog);
	InterlockedExchange(&g_liveEditorClosing, 1);
	VstLiveMonitorStop();
#else
	VstHost32_EditorCloseBegin();
	if (softClose) {
		/* Hide only — do NOT setFrame/release/DestroyWindow (races process →
		   Host32 crash on 再生確認). Keep IPlugView on the hidden HWND. */
		VstHost32_NotifyEditorClosedEx(part1to32, prog, 1);
		KillTimer(h, LIVE_EDITOR_IDLE_TIMER);
		KillTimer(h, LIVE_EDITOR_HOME_TIMER);
		ShowWindow(h, SW_HIDE);
		g_liveSoftHiddenWnd[part1to32] = h;
		p.edWnd = NULL;
		VstHost32_EditorCloseEnd();
		return;
	}
#endif
	g_liveSoftHiddenWnd[part1to32] = NULL;
	p.edWnd = NULL;
	KillTimer(h, LIVE_EDITOR_IDLE_TIMER);
	KillTimer(h, LIVE_EDITOR_HOME_TIMER);
	ShowWindow(h, SW_HIDE);
	if (p.vst3)
		Vst3EditorCloseEx(p.vst3, softClose ? 1 : 0);
	if (p.effect && p.effect->dispatcher) {
		__try { p.effect->dispatcher(p.effect, effEditClose, 0, 0, NULL, 0); }
		__except (EXCEPTION_EXECUTE_HANDLER) {}
	}
	SetWindowLongPtrW(h, GWLP_USERDATA, 0);
	/* DestroyWindow on the host HWND walks Steinberg FrameWindowClass and
	   hangs IPlugView — leftover ogg.exe. Hide and leak the HWND on VST3;
	   ExitProcess reaps it. */
	if (p.vst3 || softClose) {
		/* In-process soft close drops IPlugView. Parking that HWND makes the
		   next open a black frame. Host32 keeps the view, so it can reshow. */
		if (p.vst3 && !Vst3EditorAttached(p.vst3)) {
			g_liveSoftHiddenWnd[part1to32] = NULL;
			ShowWindow(h, SW_HIDE);
		} else {
			g_liveSoftHiddenWnd[part1to32] = h;
			ShowWindow(h, SW_HIDE);
		}
	} else {
		DestroyWindow(h);
	}
#ifdef KPIHOST32_BUILD
	VstHost32_EditorCloseEnd();
	VstHost32_NotifyEditorClosed(part1to32, prog);
#else
	InterlockedExchange(&g_liveEditorClosing, 0);
	if (!InterlockedCompareExchange(&g_liveShuttingDown, 0, 0)
		&& !InterlockedCompareExchange(&g_appExiting, 0, 0)
		&& VstLivePartIsLoaded(part1to32))
		VstLiveMonitorEnsure();
#endif
}

extern "C" int VstLiveRenderMasked(float* L, float* R, int frames, int which)
{
	if (!L || !R || frames <= 0) return 0;
	if (LiveAudioAbort()) {
		ZeroMemory(L, frames * sizeof(float));
		ZeroMemory(R, frames * sizeof(float));
		return frames;
	}
	static volatile LONG s_busy = 0;
	if (InterlockedCompareExchange(&s_busy, 1, 0) != 0) {
		ZeroMemory(L, frames * sizeof(float));
		ZeroMemory(R, frames * sizeof(float));
		return frames;
	}
	if (LiveAudioAbort()) {
		ZeroMemory(L, frames * sizeof(float));
		ZeroMemory(R, frames * sizeof(float));
		InterlockedExchange(&s_busy, 0);
		return frames;
	}
	AEffect* v2[32] = {};
	Vst3Inst* v3[32] = {};
	AEffect* fxE[32][2] = {};
	const DWORD tid = GetCurrentThreadId();
	const int skipV3Ui = (g_liveUiTid && tid == g_liveUiTid
		&& !InterlockedCompareExchange(&g_liveVst3Woken, 0, 0)) ? 1 : 0;
	EnterCriticalSection(&LiveEng().cs);
	ZeroMemory(L, frames * sizeof(float));
	ZeroMemory(R, frames * sizeof(float));
	for (int p = 0; p < 32; ++p) {
		LivePart& lp = LiveEng().live[p];
		LivePendFlush(lp);
		if ((which & 1) && lp.effect && !lp.vst3)
			v2[p] = lp.effect;
		if ((which & 2) && lp.vst3 && !skipV3Ui)
			v3[p] = lp.vst3;
		for (int fx = 0; fx < 2; ++fx) {
			LiveFxSlot& fs = LiveEng().liveFx[p][fx];
			if (!fs.bypass && fs.effect)
				fxE[p][fx] = fs.effect;
		}
	}
	LeaveCriticalSection(&LiveEng().cs);
	__declspec(align(32)) float tl[BLOCK_FRAMES];
	__declspec(align(32)) float tr[BLOCK_FRAMES];
	for (int pos = 0; pos < frames;) {
		int n = frames - pos;
		if (n > BLOCK_FRAMES) n = BLOCK_FRAMES;
		for (int pass = 0; pass < 2; ++pass) {
			if (pass == 0 && !(which & 1)) continue;
			if (pass == 1 && !(which & 2)) continue;
			for (int p = 0; p < 32; ++p) {
				if (pass == 0) {
					if (!v2[p]) continue;
					RenderEffect(v2[p], tl, tr, n);
				} else {
					if (!v3[p]) continue;
					Vst3Process(v3[p], tl, tr, n);
					if (tid != g_liveUiTid)
						InterlockedExchange(&g_liveVst3Woken, 1);
				}
				for (int fx = 0; fx < 2; ++fx) {
					if (fxE[p][fx])
						RenderFxEffect(fxE[p][fx], tl, tr, n);
				}
				for (int i = 0; i < n; ++i) {
					L[pos + i] += tl[i];
					R[pos + i] += tr[i];
				}
			}
		}
		pos += n;
	}
	if (which & 1)
		LiveRemoteMix(L, R, frames);
	InterlockedExchange(&s_busy, 0);
	return frames;
}

extern "C" int VstLiveRender(float* L, float* R, int frames)
{
	return VstLiveRenderMasked(L, R, frames, 3);
}
