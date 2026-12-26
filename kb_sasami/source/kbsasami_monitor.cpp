/* raira=0 かつ fmmidimonitor=1: 再生位置を共有メモリへ書き、kbsasami_host にモニタを出させる。
   raira=1 は Configure(0)。fmmidimonitor は見ない。ホストへは開かない。 */
#include <windows.h>
#include <stdint.h>
#include <string.h>
#include "kbsasami_monitor.h"
#include "kbsasami_monshm.h"
#include "kbsasami_vst.h"

static int g_enable = 0;
static void* g_owner = NULL;
static HANDLE g_map = NULL;
static KbsMonShm* g_shm = NULL;
static int g_fm = 0;
static int g_rate = 44100;
static wchar_t g_path[520];
static LARGE_INTEGER g_freq;
static LARGE_INTEGER g_t0;
static int g_clock = 0;
static __int64 g_origin = 0;
static __int64 g_lag = 0;
static __int64 g_lastDecode = 0;
static __int64 g_qpc = 0;
static int g_holdPlay = 0;
static int g_deviceLagMs = 1800;
static __int64 g_loopStart = 0;
static __int64 g_loopEnd = 0;
static CRITICAL_SECTION g_cs;
static LONG g_csReady = 0;
static HANDLE g_beatThread = NULL;
static HANDLE g_beatStop = NULL;

static void MonLock()
{
	if (InterlockedCompareExchange(&g_csReady, 1, 0) == 0) {
		InitializeCriticalSection(&g_cs);
		InterlockedExchange(&g_csReady, 2);
	} else {
		while (InterlockedCompareExchange(&g_csReady, 2, 2) != 2)
			Sleep(0);
	}
	EnterCriticalSection(&g_cs);
}

static void MonUnlock()
{
	LeaveCriticalSection(&g_cs);
}

static void ClockReset(__int64 sample)
{
	QueryPerformanceFrequency(&g_freq);
	QueryPerformanceCounter(&g_t0);
	g_origin = sample;
	g_lag = 0;
	g_lastDecode = sample;
	g_qpc = g_t0.QuadPart;
	g_clock = 1;
}

/* デコードが壁時計よりどれだけ先か。リングの実占有に合わせる。
   最大値のままだと、期限切れのあとバーストで満たしたとき針が戻る。 */
static void ClockNote(__int64 decode, int rate)
{
	if (rate < 8000) rate = 44100;
	if (!g_clock || decode + (__int64)rate / 5 < g_lastDecode)
		ClockReset(decode);
	LARGE_INTEGER now;
	QueryPerformanceCounter(&now);
	g_qpc = now.QuadPart;
	const __int64 wall = g_origin
		+ (now.QuadPart - g_t0.QuadPart) * (__int64)rate / g_freq.QuadPart;
	__int64 lead = decode - wall;
	if (lead < 0) lead = 0;
	g_lag = lead;
	g_lastDecode = decode;
}

static void OpenShm()
{
	if (g_shm) return;
	g_map = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE,
		0, sizeof(KbsMonShm), KBSMON_MAP_NAME);
	if (!g_map) return;
	g_shm = (KbsMonShm*)MapViewOfFile(g_map, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(KbsMonShm));
	if (!g_shm) {
		CloseHandle(g_map);
		g_map = NULL;
		return;
	}
	memset(g_shm, 0, sizeof(*g_shm));
	g_shm->magic = KBSMON_MAGIC;
}

static void Publish(int show, __int64 sample)
{
	OpenShm();
	if (!g_shm) return;
	const long s = g_shm->seq;
	g_shm->seq = s + 1;
	MemoryBarrier();
	g_shm->magic = KBSMON_MAGIC;
	g_shm->show = show ? 1 : 0;
	g_shm->fm = g_fm;
	g_shm->sampleRate = g_rate;
	g_shm->playf = show ? 1 : 0;
	g_shm->playSample = sample;
	g_shm->lagSamples = g_lag;
	g_shm->qpc = g_qpc;
	g_shm->qpcFreq = g_freq.QuadPart;
	g_shm->deviceLagMs = g_deviceLagMs;
	g_shm->loopStartSample = g_loopStart;
	g_shm->loopEndSample = g_loopEnd;
	wcsncpy_s(g_shm->path, g_path, _TRUNCATE);
	MemoryBarrier();
	g_shm->seq = s + 2;
}

/* Render や dump が途切れても、渡済み位置の lag を壁時計で減らして出す。
   これが無いとホストは 250ms で止め、tick がイベント単位で飛ぶ。 */
static void BeatOnce()
{
	MonLock();
	if (g_enable && g_owner && g_clock && !g_holdPlay) {
		ClockNote(g_lastDecode, g_rate);
		Publish(1, g_lastDecode);
	}
	MonUnlock();
}

static DWORD WINAPI BeatThreadProc(void*)
{
	for (;;) {
		const DWORD w = WaitForSingleObject(g_beatStop, 8);
		if (w == WAIT_OBJECT_0)
			break;
		BeatOnce();
	}
	return 0;
}

static void StartBeat()
{
	if (g_beatThread) return;
	if (!g_beatStop)
		g_beatStop = CreateEventW(NULL, TRUE, FALSE, NULL);
	if (!g_beatStop) return;
	ResetEvent(g_beatStop);
	g_beatThread = CreateThread(NULL, 0, BeatThreadProc, NULL, 0, NULL);
}

static void StopBeat()
{
	if (g_beatStop)
		SetEvent(g_beatStop);
	if (g_beatThread) {
		WaitForSingleObject(g_beatThread, 2000);
		CloseHandle(g_beatThread);
		g_beatThread = NULL;
	}
}

__int64 KbsMonHostLagSamples()
{
	if (!g_enable) return -1;
	MonLock();
	const __int64 lag = g_lag;
	MonUnlock();
	return lag;
}

int KbsMonIsOn()
{
	return g_enable ? 1 : 0;
}

void KbsMonSetDeviceLag(int ms)
{
	if (ms < 0) ms = 0;
	if (ms > 10000) ms = 10000;
	MonLock();
	g_deviceLagMs = ms;
	MonUnlock();
}

void KbsMonSetLoop(__int64 startSample, __int64 endSample)
{
	MonLock();
	if (startSample < 0 || endSample <= startSample + 1) {
		g_loopStart = 0;
		g_loopEnd = 0;
	} else {
		g_loopStart = startSample;
		g_loopEnd = endSample;
	}
	MonUnlock();
}

void KbsMonConfigure(int enable)
{
	const int on = enable ? 1 : 0;
	if (!on && g_enable)
		KbVstMonCmd(0);
	if (!on)
		StopBeat();
	MonLock();
	g_enable = on;
	if (!on) {
		g_owner = NULL;
		Publish(0, 0);
	}
	MonUnlock();
}

void KbsMonBegin(void* owner, int fm, const wchar_t* path, const char*)
{
	if (!g_enable) return;
	MonLock();
	g_owner = owner;
	g_fm = fm ? 1 : 0;
	if (path && path[0])
		wcsncpy_s(g_path, path, _TRUNCATE);
	else
		g_path[0] = 0;
	/* 前曲の位置は残さない。時計は最初の Render で合わせる。
	   ここで止めて後の Seek に原点を置くと、再演奏だけモニタが遅れる。 */
	QueryPerformanceFrequency(&g_freq);
	{
		LARGE_INTEGER now;
		QueryPerformanceCounter(&now);
		g_qpc = now.QuadPart;
	}
	g_origin = 0;
	g_lag = 0;
	g_lastDecode = 0;
	g_clock = 0;
	g_holdPlay = 0;
	Publish(1, 0);
	MonUnlock();
	StartBeat();
	KbVstMonCmd(1);
}

void KbsMonForgetPos()
{
	MonLock();
	g_lastDecode = 0;
	g_lag = 0;
	g_holdPlay = 0;
	g_clock = 0;
	g_path[0] = 0;
	MonUnlock();
}

void KbsMonEnd(void* owner)
{
	MonLock();
	if (g_owner && owner && g_owner != owner) {
		MonUnlock();
		return;
	}
	g_owner = NULL;
	g_clock = 0;
	Publish(0, 0);
	MonUnlock();
	StopBeat();
	if (g_enable)
		KbVstMonCmd(0);
}

void KbsMonHold(int on)
{
	MonLock();
	g_holdPlay = on ? 1 : 0;
	MonUnlock();
}

void KbsMonPlay(__int64 sample, int rate)
{
	MonLock();
	if (!g_enable || !g_owner || g_holdPlay) {
		MonUnlock();
		return;
	}
	if (rate >= 8000) g_rate = rate;
	/* 原点は音を渡し始めた瞬間。Begin の時刻だと、開く前の待ちがモニタに入る。 */
	if (!g_clock)
		ClockReset(0);
	ClockNote(sample, g_rate);
	Publish(1, sample);
	MonUnlock();
}

void KbsMonSeek(__int64 sample, int rate)
{
	MonLock();
	if (!g_enable || !g_owner) {
		MonUnlock();
		return;
	}
	if (rate >= 8000) g_rate = rate;
	if (sample < 0) sample = 0;
	g_holdPlay = 0;
	const int sr = (g_rate >= 8000) ? g_rate : 44100;
	/* 開始直後の Seek(0) で原点を今にすると、先に渡したバッファ分だけモニタが遅れる。 */
	const int startup = (g_clock && sample < (__int64)sr && g_lastDecode < (__int64)sr) ? 1 : 0;
	if (!g_clock || !startup)
		ClockReset(sample);
	Publish(1, sample);
	MonUnlock();
}

void KbsMonPublishHeard(__int64 heard, int rate)
{
	MonLock();
	if (!g_enable || !g_owner) {
		MonUnlock();
		return;
	}
	if (rate >= 8000) g_rate = rate;
	if (heard < 0) heard = 0;
	/* ホストへ渡した位置。lag はリング先行分。Hold 中でも出す（KbsMonPlay は Hold で捨てる）。 */
	if (!g_clock)
		ClockReset(heard);
	ClockNote(heard, g_rate);
	Publish(1, heard);
	MonUnlock();
}

void KbsMonMidi(int, unsigned int) {}
void KbsMonNotesOff() {}
