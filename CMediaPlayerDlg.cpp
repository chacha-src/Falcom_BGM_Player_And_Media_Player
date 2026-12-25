// CMediaPlayerDlg.cpp : メディアプレイヤーモード画面(張りぼて)とモード選択ダイアログ
//
// 実体は COggDlg(og->) と CPlayList(pl->)。ここは表示と操作の取り次ぎだけを行う。
// メディアプレイヤーモード中は og / pl のウィンドウを非表示にして裏で生かしておく。
//
#include "stdafx.h"
#include "ogg.h"
extern "C" int ScStaffPreviewIsRunning(void);
extern "C" int ScStaffPreviewStopFromHost(void);
#include "oggDlg.h"
#include "UpdateCheck.h"
#include "PlayList.h"
#include "CEqualizer.h"
#include "CPianoRoll.h"
#include "CAnalyzerDlg.h"
#include "CMediaPlayerDlg.h"
#include "AudioDevSync.h"
#include "CProToolsDlg.h"
#include "ProAudio.h"
#include "SongParams.h"
#include "CImageBase.h"
#include "Mp3Image.h"
#include "AudioUpscaler.h"
#include "XfadePlayback.h"
#include "CMpPlaylistIO.h"
#include "CMpM3uImportDlg.h"
#include "CMpDupesDlg.h"
#include "CMpFolderSyncDlg.h"
#include "CMpSmartPlaylistDlg.h"
#include "CMpQueueDlg.h"
#include "CMpCommandPaletteDlg.h"
#include "CMpHelpDlg.h"
#include "CEmuCatalogListDlg.h"
#include "CMissingFilesDlg.h"
#include "MpSidecar.h"
#include "CPromptDlg.h"
#include "CCommandRollDlg.h"
#include "DeviceRecordDlg.h"
#include "ScreenCaptureDlg.h"
#include "SoundMeterDlg.h"
#include "DigitizeDlg.h"
#include "VoiceChangerDlg.h"
#include "TunerPracticeDlg.h"
#include "PhotoFrameDlg.h"
#include "Soft3DMazeDlg.h"
#include "VstHostDlg.h"
#include "CdPlayerDlg.h"
#include "CSasamiTextDlg.h"
#include "CSasamiMidiScoreDlg.h"
#include "CSasamiFmScoreDlg.h"
#include "CSasamiPianoRollDlg.h"
#include "Soft3DRaceDlg.h"
#include "OmakeTactics.h"
#include "CDesktopLyricsWnd.h"
#include "Douga.h"
#include "MpPlayerAddons.h"
#include "MpFeatureExtras.h"
#include "TagEditDlg.h"
#include "TagGridDlg.h"
#include "TagBatchEditDlg.h"
#include "FileTagInfo.h"
#include "Render.h"
#include <direct.h>
#include <shobjidl.h>
#include <shlobj.h>
#include <math.h>

static void ResetInfoMarqueeClock();

extern void equaliser(void* data, int len, BOOL reset);
void MpSurroundAmountSliderCb(void* ctx, int value);
#ifdef _DEBUG
#define new DEBUG_NEW
#endif

/////////////////////////////////////////////////////////////////////////////
// 外部参照(既存のグローバル/メイン画面・プレイリストの状態を流用)
extern COggDlg* og;
extern CPlayList* pl;
extern BOOL plw;
extern int plcnt;
extern int gameon;
extern int killw1;
extern save savedata;
extern TCHAR karento2[1024];
extern CString filen, fnn, tagname, tagfile, tagalbum;
extern CString stitle;   // ゲーム内タイトル等(oggDlg.cpp)
extern CString tagtrack; // 曲番号(トラック番号。oggDlg.cpp)
extern int wavbit_sample_Hz; // サンプルレート Hz (oggDlg.cpp)
extern int wavchannel;       // チャンネル数 (oggDlg.cpp)
extern int wavsam_depth;     // ビット深度 (oggDlg.cpp)
extern int mode;         // 再生モード(タイトル解決に使用, oggDlg.cpp)
extern int tempo;        // テンポスライダー位置(oggDlg.cpp)
extern int pitch;        // ピッチスライダー位置(oggDlg.cpp)
extern int playy;   // 再生中フラグ(oggDlg.cpp)
extern int plf;          // 再生中(1=再生中。oggDlg.cpp)
extern int ps;           // 一時停止中(1=再開表示。oggDlg.cpp)
extern int videoonly;    // 動画のみ再生(oggDlg.cpp)
extern ITaskbarList3* ptl;   // タスクバー進捗(oggDlg.cpp で初期化)
extern void MpPushPlayHistory(LPCTSTR path, LPCTSTR displayName);
extern void MpTaskbarReplay();
extern void MpTaskbarNextTrack();
extern void MpTaskbarPrevTrack();
extern CDC dc;   // COggDlg のオフスクリーン合成面(スペアナ+ジャケ+時間)を流用
extern void ShowOggAboutDialog(CWnd* pParent);   // バージョン情報ダイアログ(oggDlg.cpp)
extern int spelv[400];

extern int g_mpExportStartFrame, g_mpExportEndFrame;

extern CString UrlEncode(const CString& str);
extern CStringA HttpGet(const CString& url, const CString& userAgent, const CString& headers, DWORD timeoutMs = 2000);
extern CStringA ExtractValueFromBlock(const CStringA& jsonObjectBlock, const CStringA& keyName, bool isString);
extern CStringA UnescapeJsonUnicode(const CStringA& src);
extern CStringA ExtractJsonStringSimple(const CStringA& json, const CStringA& key);

static const TCHAR* kMusicBrainzAgent = _T("oggPlayer-LyricsSearcher/1.0 ( ohimesama@example.com )");

// A-B 書き出し範囲(フレーム)。-1=未設定。ExportToWav が消費。
int g_mpExportStartFrame = -1;
int g_mpExportEndFrame = -1;

// og 側のオフスクリーン面のソース寸法(oggDlg.cpp の OnPaint と一致させる: srcW=MDCP+5)
static const int MP_SRCW = (88 * 2 + 175) * 4 + 5; // = 1409 (og の srcW と一致)
static const int MP_SRCH = (81 + 16) * 4;          // = 388

// 操作ガイド(モードレス)シングルトン。実装はファイル後半の CMpCheatSheetDlg。
static CDialog* g_mpHelpDlg = nullptr;

// ---- メディアプレイヤー拡張: 行↔pc 対応・ジャケット・ソート用(ファイル内 static) ----
static int MpDispToPc(CMediaPlayerDlg* self, int disp)
{
	if (!self || !pl) return disp;
	if (self->m_filtOn && self->m_fmap && disp >= 0 && disp < self->m_fcnt)
		return self->m_fmap[disp];
	return disp;
}

static int MpPcToDisp(CMediaPlayerDlg* self, int pcIdx)
{
	if (!self || !pl) return pcIdx;
	if (!self->m_filtOn)
		return (pcIdx >= 0 && pcIdx < pl->playcnt) ? pcIdx : -1;
	if (!self->m_fmap) return -1;
	for (int j = 0; j < self->m_fcnt; ++j)
		if (self->m_fmap[j] == pcIdx) return j;
	return -1;
}

static int MpRowMissGetCb(void* ctx, int disp)
{
	CMediaPlayerDlg* self = (CMediaPlayerDlg*)ctx;
	if (!self || !self->m_miss) return 0;
	const int pc = MpDispToPc(self, disp);
	if (pc < 0 || pc >= self->m_missCap) return 0;
	return self->m_miss[pc] == 1 ? 1 : 0;
}

static LPCTSTR MpCurListName()
{
	static CString s;
	s = SongParams_CurrentListName();
	return s;
}

static BOOL MpHourInRange(int hour, int from, int to)
{
	if (from < 0) from = 0;
	if (to < 0) to = 23;
	if (from <= to) return hour >= from && hour <= to;
	return hour >= from || hour <= to;
}

static BOOL MpTrackMatchesSmart(CMediaPlayerDlg* self, int pcIdx, const MpSmartRule& rule)
{
	if (!self || !pl || !pl->pc || pcIdx < 0 || pcIdx >= pl->playcnt) return FALSE;
	const playlistdata0& it = pl->pc[pcIdx];
	const int flags = rule.flags;
	if (flags & MP_SMART_UNPLAYED) {
		if (ProAudio_GetPlayCount(MpCurListName(), it.fol, it.sub, it.ret2) > 0)
			return FALSE;
	}
	if (flags & MP_SMART_MISSING) {
		if (!(self->m_miss && pcIdx < self->m_missCap && self->m_miss[pcIdx] == 1))
			return FALSE;
	}
	if (flags & MP_SMART_RATING_MIN) {
		const int r = ProAudio_GetRating(MpCurListName(), it.fol, it.sub, it.ret2);
		if (r < rule.ratingMin) return FALSE;
	}
	if (flags & MP_SMART_ARTIST) {
		CString a(it.art); a.MakeLower();
		CString needle(rule.artist); needle.MakeLower();
		if (needle.IsEmpty() || a.Find(needle) < 0) return FALSE;
	}
	if (flags & MP_SMART_PLAY_MAX) {
		const int pc = ProAudio_GetPlayCount(MpCurListName(), it.fol, it.sub, it.ret2);
		if (pc > rule.playCountMax) return FALSE;
	}
	if (flags & MP_SMART_BPM_RANGE) {
		SongParam e;
		if (!SongParams_FindCopy(MpCurListName(), it.fol, it.sub, it.ret2, e) || e.detectedBpm <= 0)
			return FALSE;
		if (e.detectedBpm < rule.bpmMin || e.detectedBpm > rule.bpmMax)
			return FALSE;
	}
	if (flags & MP_SMART_KEY) {
		SongParam e;
		if (!SongParams_FindCopy(MpCurListName(), it.fol, it.sub, it.ret2, e) || e.camelot < 1)
			return FALSE;
		if (rule.camelotWant > 0 && e.camelot != rule.camelotWant)
			return FALSE;
	}
	if (flags & MP_SMART_NO_JACKET) {
		if (it.fol[0] && PathFileExists(it.fol)) {
			// 簡易: cover.jpg 同梱無しを「欠損ジャケ」扱い
			CString dir(it.fol);
			const int slash = dir.ReverseFind(_T('\\'));
			if (slash >= 0) dir = dir.Left(slash + 1);
			if (PathFileExists(dir + L"cover.jpg") || PathFileExists(dir + L"folder.jpg"))
				return FALSE;
		}
	}
	if (flags & (MP_SMART_HOUR_RANGE | MP_SMART_LAST_HOUR)) {
		int hour = -1;
		if (flags & MP_SMART_LAST_HOUR) {
			FILETIME ft;
			if (ProAudio_GetLastPlay(MpCurListName(), it.fol, it.sub, it.ret2, ft)) {
				SYSTEMTIME st; ::FileTimeToSystemTime(&ft, &st);
				hour = (int)st.wHour;
			}
			else {
				// 未再生は LAST_HOUR 不一致（現在時刻へのフォールバック禁止）
				return FALSE;
			}
		}
		if (hour < 0) {
			SYSTEMTIME st; ::GetLocalTime(&st);
			hour = (int)st.wHour;
		}
		if (!MpHourInRange(hour, rule.hourFrom, rule.hourTo))
			return FALSE;
	}
	return TRUE;
}

// *.none 再抽出済み(起動セッション内)。GetCb / LoadVisible 共用。
// 固定長リング: 溢れで mark 失敗→同じ .none を 60ms 毎に叩き続けるのを防ぐ。
static const int kMpJakNoneCap = 512;
static TCHAR s_mpJakNoneDone[kMpJakNoneCap][1024];
static int s_mpJakNoneDoneN = 0;
static int s_mpJakNoneDoneW = 0;
static UINT s_mpJakTimerMs = 60;

static BOOL MpJakIsKnownNone(const TCHAR* path)
{
	if (!path || !path[0]) return FALSE;
	const int n = (s_mpJakNoneDoneN < kMpJakNoneCap) ? s_mpJakNoneDoneN : kMpJakNoneCap;
	for (int ni = 0; ni < n; ++ni) {
		if (_tcsicmp(s_mpJakNoneDone[ni], path) == 0) return TRUE;
	}
	return FALSE;
}
static void MpJakMarkNone(const TCHAR* path)
{
	if (!path || !path[0] || MpJakIsKnownNone(path)) return;
	_tcsncpy_s(s_mpJakNoneDone[s_mpJakNoneDoneW], path, _TRUNCATE);
	s_mpJakNoneDoneW = (s_mpJakNoneDoneW + 1) % kMpJakNoneCap;
	if (s_mpJakNoneDoneN < kMpJakNoneCap) ++s_mpJakNoneDoneN;
}

static HBITMAP MpJacketGetCb(void* ctx, int row)
{
	CMediaPlayerDlg* self = (CMediaPlayerDlg*)ctx;
	if (!self || !pl || !pl->pc) return NULL;
	const int pcIdx = MpDispToPc(self, row);
	if (pcIdx < 0 || pcIdx >= pl->playcnt) return NULL;
	const TCHAR* path = pl->pc[pcIdx].fol;
	if (!path || !path[0]) return NULL;

	// 描画(custom-draw)中はメモリキャッシュのみ。mtime/DeleteFile/CImage::Load は
	// MpJacketLoadVisible(Timer1/RefreshList)側で行う（起動直後の初回ペイント落ち防止）。
	DWORD now = GetTickCount();
	for (int i = 0; i < CMediaPlayerDlg::kMpJakN; ++i) {
		if (self->m_jakKey[i][0] && _tcsicmp(self->m_jakKey[i], path) == 0) {
			self->m_jakTick[i] = now;
			self->m_jakRow[i] = pcIdx;
			return self->m_jakBmp[i];
		}
	}
	return NULL;
}

static int MpNoteIconGetCb(void* ctx, int row)
{
	CMediaPlayerDlg* self = (CMediaPlayerDlg*)ctx;
	if (!self || !pl || !pl->pc) return 1;
	const int pcIdx = MpDispToPc(self, row);
	if (pcIdx < 0 || pcIdx >= pl->playcnt) return 1;
	return pl->pc[pcIdx].icon;
}

// 可視行のジャケット:
//  - ディスクキャッシュ(.b2 / 確定済み.n2)は一気にメモリへ
//  - 未キャッシュの LoadJacket はワーカスレッド(1件ずつ、UIを止めない)
static TCHAR s_mpJakNoDisk[96][1024];
static int s_mpJakNoDiskN = 0;

struct MpJakJob {
	HWND hwnd;
	LONG gen;
	TCHAR path[1024];
	int pcIdx;
	int disp;
	HBITMAP hb;
	char noneFlag;
	char bgOnly; // 1=非表示プリフェッチ。空きスロット無ならメモリへ載せない
};

static UINT AFX_CDECL MpJakLoadThread(LPVOID p)
{
	MpJakJob* job = (MpJakJob*)p;
	if (!job) return 0;
	job->hb = NULL;
	job->noneFlag = 1;
	::CoInitialize(NULL);
	extern COggDlg* og;
	const int px = CMediaPlayerDlg::kMpJakPx;
	CString diskBmp = PlJakDiskPath(job->path, FALSE);
	CString diskNone = PlJakDiskPath(job->path, TRUE);

	// 無し確定ファイルが先 → 抽出も Load もしない
	WIN32_FILE_ATTRIBUTE_DATA fadNone = {};
	if (!diskNone.IsEmpty() && ::GetFileAttributesEx(diskNone, GetFileExInfoStandard, &fadNone)) {
		job->noneFlag = 1;
		::CoUninitialize();
		if (job->hwnd && ::IsWindow(job->hwnd))
			::PostMessage(job->hwnd, WM_MP_JAK_DONE, (WPARAM)job->gen, (LPARAM)job);
		else
			free(job);
		return 0;
	}

	WIN32_FILE_ATTRIBUTE_DATA fadBmp = {};
	if (!diskBmp.IsEmpty() && ::GetFileAttributesEx(diskBmp, GetFileExInfoStandard, &fadBmp)) {
		// メディアより古いキャッシュは捨てて再抽出
		WIN32_FILE_ATTRIBUTE_DATA fadM = {};
		const CString media = PlPhysicalMediaPath(job->path);
		BOOL stale = FALSE;
		if (!media.IsEmpty() && ::GetFileAttributesEx(media, GetFileExInfoStandard, &fadM)) {
			ULARGE_INTEGER um = {}, uc = {};
			um.LowPart = fadM.ftLastWriteTime.dwLowDateTime; um.HighPart = fadM.ftLastWriteTime.dwHighDateTime;
			uc.LowPart = fadBmp.ftLastWriteTime.dwLowDateTime; uc.HighPart = fadBmp.ftLastWriteTime.dwHighDateTime;
			if (um.QuadPart > uc.QuadPart) {
				PlJakDiskForget(job->path);
				stale = TRUE;
			}
		}
		if (!stale) {
			CImage disk;
			if (disk.Load(diskBmp) == S_OK && !disk.IsNull() && disk.GetWidth() > 0) {
				HDC screen = ::GetDC(NULL);
				if (screen) {
					HDC mem = ::CreateCompatibleDC(screen);
					HBITMAP hbD = ::CreateCompatibleBitmap(screen, px, px);
					if (hbD && mem) {
						HGDIOBJ old = ::SelectObject(mem, hbD);
						RECT rc = { 0, 0, px, px };
						HBRUSH br = ::CreateSolidBrush(RGB(240, 240, 245));
						::FillRect(mem, &rc, br);
						::DeleteObject(br);
						::SetStretchBltMode(mem, COLORONCOLOR);
						disk.StretchBlt(mem, 0, 0, px, px, SRCCOPY);
						::SelectObject(mem, old);
						job->hb = hbD;
						job->noneFlag = 0;
						hbD = NULL;
					}
					if (hbD) ::DeleteObject(hbD);
					if (mem) ::DeleteDC(mem);
					::ReleaseDC(NULL, screen);
				}
				disk.Destroy();
			}
		}
	}
	if (!job->hb && og) {
		CImage tmp;
		og->LoadJacket(job->path, &tmp);
		if (!tmp.IsNull() && tmp.GetWidth() > 0 && tmp.GetHeight() > 0) {
			HDC screen = ::GetDC(NULL);
			if (screen) {
				HDC mem = ::CreateCompatibleDC(screen);
				HBITMAP hb = ::CreateCompatibleBitmap(screen, px, px);
				if (hb && mem) {
					HGDIOBJ old = ::SelectObject(mem, hb);
					RECT rc = { 0, 0, px, px };
					HBRUSH br = ::CreateSolidBrush(RGB(240, 240, 245));
					::FillRect(mem, &rc, br);
					::DeleteObject(br);
					::SetStretchBltMode(mem, COLORONCOLOR);
					tmp.StretchBlt(mem, 0, 0, px, px, SRCCOPY);
					::SelectObject(mem, old);
					job->hb = hb;
					job->noneFlag = 0;
					hb = NULL;
					if (!diskBmp.IsEmpty()) {
						try { tmp.Save(diskBmp, Gdiplus::ImageFormatBMP); } catch (...) {}
						if (!diskNone.IsEmpty()) ::DeleteFile(diskNone);
					}
				}
				if (hb) ::DeleteObject(hb);
				if (mem) ::DeleteDC(mem);
				::ReleaseDC(NULL, screen);
			}
		}
		tmp.Destroy();
	}
	if (job->noneFlag) {
		if (!diskNone.IsEmpty()) {
			HANDLE hf = ::CreateFile(diskNone, GENERIC_WRITE, FILE_SHARE_READ, NULL,
				CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
			if (hf != INVALID_HANDLE_VALUE) ::CloseHandle(hf);
		}
		if (!diskBmp.IsEmpty()) ::DeleteFile(diskBmp);
	}
	::CoUninitialize();
	if (job->hwnd && ::IsWindow(job->hwnd))
		::PostMessage(job->hwnd, WM_MP_JAK_DONE, (WPARAM)job->gen, (LPARAM)job);
	else {
		if (job->hb) ::DeleteObject(job->hb);
		free(job);
	}
	return 0;
}

// TRUE=未解決あり(高速タイマ維持) / FALSE=可視は温い(タイマを間引いてよい)
static BOOL MpJacketLoadVisible(CMediaPlayerDlg* self, BOOL allowExtract, BOOL bulkDisk = FALSE)
{
	if (!self || !::IsWindow(self->m_list.GetSafeHwnd()) || !pl || !pl->pc)
		return FALSE;
	const int nDisp = self->m_list.GetItemCount();
	if (nDisp <= 0) return FALSE;
	int top = self->m_list.GetTopIndex();
	if (top < 0) top = 0;
	int page = self->m_list.GetCountPerPage() + 2;
	if (page < 4) page = 4;
	const int px = CMediaPlayerDlg::kMpJakPx;
	const DWORD now = GetTickCount();

	auto findSlot = [&](const TCHAR* path, int& hit, int& freeSlot, int& lruSlot) {
		hit = -1; freeSlot = -1; lruSlot = 0;
		DWORD lruTick = 0xFFFFFFFF;
		for (int i = 0; i < CMediaPlayerDlg::kMpJakN; ++i) {
			if (self->m_jakKey[i][0] && path && _tcsicmp(self->m_jakKey[i], path) == 0) {
				hit = i;
				break;
			}
			if (!self->m_jakKey[i][0] && freeSlot < 0) freeSlot = i;
			if (self->m_jakTick[i] < lruTick) { lruTick = self->m_jakTick[i]; lruSlot = i; }
		}
	};
	auto isKnownNoDisk = [&](const TCHAR* path) -> BOOL {
		for (int ni = 0; ni < s_mpJakNoDiskN; ++ni) {
			if (_tcsicmp(s_mpJakNoDisk[ni], path) == 0) return TRUE;
		}
		return FALSE;
	};

	if (bulkDisk) {
		InterlockedIncrement(&self->m_jakGen);
		self->m_jakPend[0] = 0;
		InterlockedExchange(&self->m_jakBusy, 0);
		self->m_jakPrefetch = 0;
		s_mpJakNoDiskN = 0;
		for (int i = 0; i < CMediaPlayerDlg::kMpJakN; ++i) {
			if (self->m_jakBmp[i]) { ::DeleteObject(self->m_jakBmp[i]); self->m_jakBmp[i] = NULL; }
			self->m_jakKey[i][0] = 0;
			self->m_jakTick[i] = 0;
			self->m_jakRow[i] = -1;
		}
	}

	// UI はメモリ判定のみ。キャッシュファイルの再読込/属性チェックはしない。
	BOOL needJob = FALSE;
	int jobDisp = -1;
	BOOL jobBg = FALSE;
	for (int disp = top; disp < top + page && disp < nDisp; ++disp) {
		const int pcIdx = MpDispToPc(self, disp);
		if (pcIdx < 0 || pcIdx >= pl->playcnt) continue;
		const TCHAR* path = pl->pc[pcIdx].fol;
		if (!path || !path[0]) continue;
		int hit = -1, freeSlot = -1, lruSlot = 0;
		findSlot(path, hit, freeSlot, lruSlot);
		if (hit >= 0) {
			if (!self->m_jakBmp[hit]) {
				self->m_jakKey[hit][0] = 0;
				self->m_jakTick[hit] = 0;
				self->m_jakRow[hit] = -1;
				MpJakMarkNone(path);
				continue;
			}
			self->m_jakTick[hit] = now;
			self->m_jakRow[hit] = pcIdx;
			continue;
		}
		if (self->m_jakPend[0] && _tcsicmp(self->m_jakPend, path) == 0)
			return TRUE; // 抽出中
		if (MpJakIsKnownNone(path) || isKnownNoDisk(path))
			continue;
		needJob = TRUE;
		jobDisp = disp;
		jobBg = FALSE;
		break;
	}

	// 再生中プリフェッチは飢餓の元。停止時のみ画面外1件/tick。
	if (!needJob && allowExtract && plf == 0) {
		if (self->m_jakPrefetch < 0 || self->m_jakPrefetch >= nDisp)
			self->m_jakPrefetch = 0;
		const int disp = self->m_jakPrefetch;
		self->m_jakPrefetch = (disp + 1) % nDisp;
		if (disp < top || disp >= top + page) {
			const int pcIdx = MpDispToPc(self, disp);
			if (pcIdx >= 0 && pcIdx < pl->playcnt) {
				const TCHAR* path = pl->pc[pcIdx].fol;
				int hit = -1, freeSlot = -1, lruSlot = 0;
				if (path && path[0]) findSlot(path, hit, freeSlot, lruSlot);
				if (path && path[0] && hit < 0
					&& !MpJakIsKnownNone(path) && !isKnownNoDisk(path)
					&& !(self->m_jakPend[0] && _tcsicmp(self->m_jakPend, path) == 0)) {
					needJob = TRUE;
					jobDisp = disp;
					jobBg = TRUE;
				}
			}
		}
	}

	if (!needJob)
		return FALSE; // 可視解決済み・ディスク再監視なし
	if (!allowExtract || !og)
		return TRUE;
	if (InterlockedCompareExchange(&self->m_jakBusy, 1, 0) != 0)
		return TRUE;
	if (self->m_jakPend[0]) {
		InterlockedExchange(&self->m_jakBusy, 0);
		return TRUE;
	}

	const int pcIdx = MpDispToPc(self, jobDisp);
	if (pcIdx < 0 || pcIdx >= pl->playcnt) {
		InterlockedExchange(&self->m_jakBusy, 0);
		return FALSE;
	}
	const TCHAR* path = pl->pc[pcIdx].fol;
	if (!path || !path[0]) {
		InterlockedExchange(&self->m_jakBusy, 0);
		return FALSE;
	}

	// 再生中ジャケのメモリ流用のみ UI(ディスク無し)
	extern CString filen;
	if (!jobBg && !og->img.IsNull() && og->jx > 0 && filen.GetLength() > 0
		&& _tcsicmp(path, filen) == 0) {
		int hit = -1, freeSlot = -1, lruSlot = 0;
		findSlot(path, hit, freeSlot, lruSlot);
		int slot = (freeSlot >= 0) ? freeSlot : lruSlot;
		HDC screen = ::GetDC(NULL);
		if (screen && slot >= 0) {
			CDC mem; mem.CreateCompatibleDC(CDC::FromHandle(screen));
			HBITMAP hb0 = ::CreateCompatibleBitmap(screen, px, px);
			if (hb0) {
				if (self->m_jakBmp[slot]) { ::DeleteObject(self->m_jakBmp[slot]); self->m_jakBmp[slot] = NULL; }
				HGDIOBJ old0 = mem.SelectObject(hb0);
				mem.FillSolidRect(0, 0, px, px, RGB(240, 240, 245));
				mem.SetStretchBltMode(COLORONCOLOR);
				og->img.StretchBlt(mem.GetSafeHdc(), 0, 0, px, px, SRCCOPY);
				mem.SelectObject(old0);
				_tcsncpy_s(self->m_jakKey[slot], path, _TRUNCATE);
				self->m_jakBmp[slot] = hb0;
				self->m_jakTick[slot] = now;
				self->m_jakRow[slot] = pcIdx;
				CRect rIcon;
				if (self->m_list.GetItemRect(jobDisp, &rIcon, LVIR_BOUNDS)) {
					rIcon.right = rIcon.left + px + 28;
					self->m_list.RedrawWindow(&rIcon, NULL, RDW_INVALIDATE | RDW_NOERASE);
				}
				mem.DeleteDC();
				::ReleaseDC(NULL, screen);
				InterlockedExchange(&self->m_jakBusy, 0);
				return FALSE;
			}
			mem.DeleteDC();
		}
		if (screen) ::ReleaseDC(NULL, screen);
	}

	MpJakJob* job = (MpJakJob*)malloc(sizeof(MpJakJob));
	if (!job) {
		InterlockedExchange(&self->m_jakBusy, 0);
		return TRUE;
	}
	ZeroMemory(job, sizeof(*job));
	job->hwnd = self->m_hWnd;
	job->gen = InterlockedIncrement(&self->m_jakGen);
	job->pcIdx = pcIdx;
	job->disp = jobDisp;
	job->bgOnly = jobBg ? 1 : 0;
	_tcsncpy_s(job->path, path, _TRUNCATE);
	_tcsncpy_s(self->m_jakPend, path, _TRUNCATE);
	if (!AfxBeginThread(MpJakLoadThread, job, THREAD_PRIORITY_BELOW_NORMAL)) {
		self->m_jakPend[0] = 0;
		free(job);
		InterlockedExchange(&self->m_jakBusy, 0);
	}
	return TRUE;
}

LRESULT CMediaPlayerDlg::OnJakLoadDone(WPARAM wParam, LPARAM lParam)
{
	MpJakJob* job = (MpJakJob*)lParam;
	m_jakPend[0] = 0;
	InterlockedExchange(&m_jakBusy, 0);
	if (!job) return 0;
	const LONG gen = (LONG)wParam;
	const BOOL accept = (gen == m_jakGen) && job->path[0];
	if (accept) {
		int freeSlot = -1, lruSlot = 0;
		DWORD lruTick = 0xFFFFFFFF;
		int hit = -1;
		BOOL didImage = FALSE;
		for (int i = 0; i < kMpJakN; ++i) {
			if (m_jakKey[i][0] && _tcsicmp(m_jakKey[i], job->path) == 0) { hit = i; break; }
			if (!m_jakKey[i][0] && freeSlot < 0) freeSlot = i;
			if (m_jakTick[i] < lruTick) { lruTick = m_jakTick[i]; lruSlot = i; }
		}
		// 非表示プリフェッチは空きスロットのみ。可視を追い出さない(ディスクは書込済)
		// 無し確定はスロットに空ビットマップを載せない(無色サムネの原因)
		if (job->noneFlag || !job->hb) {
			MpJakMarkNone(job->path);
			if (hit >= 0) {
				if (m_jakBmp[hit]) { ::DeleteObject(m_jakBmp[hit]); m_jakBmp[hit] = NULL; }
				m_jakKey[hit][0] = 0;
				m_jakTick[hit] = 0;
				m_jakRow[hit] = -1;
			}
			if (job->hb) { ::DeleteObject(job->hb); job->hb = NULL; }
		}
		else {
			int slot = (hit >= 0) ? hit : freeSlot;
			if (slot < 0 && !job->bgOnly)
				slot = lruSlot;
			if (slot < 0) {
				if (job->hb) { ::DeleteObject(job->hb); job->hb = NULL; }
			}
			else {
				if (m_jakBmp[slot] && m_jakBmp[slot] != job->hb) {
					::DeleteObject(m_jakBmp[slot]);
					m_jakBmp[slot] = NULL;
				}
				_tcsncpy_s(m_jakKey[slot], job->path, _TRUNCATE);
				m_jakBmp[slot] = job->hb;
				job->hb = NULL;
				m_jakTick[slot] = GetTickCount();
				m_jakRow[slot] = job->pcIdx;
				didImage = TRUE;
			}
		}
		for (int ni = 0; ni < s_mpJakNoDiskN; ++ni) {
			if (_tcsicmp(s_mpJakNoDisk[ni], job->path) == 0) {
				s_mpJakNoDisk[ni][0] = 0;
				break;
			}
		}
		// 画像が載ったときだけ行更新(.none 完了の Redraw 連打で UI 飢餓しない)
		if (didImage && ::IsWindow(m_list.GetSafeHwnd()) && job->disp >= 0) {
			CRect rIcon;
			if (m_list.GetItemRect(job->disp, &rIcon, LVIR_BOUNDS)) {
				const int strip = m_list.m_mpJacketPx > 0
					? m_list.m_mpJacketPx + (int)(28 * hD2 + 0.5f)
					: (int)((kMpJakPx + 28) * hD2 + 0.5f);
				rIcon.right = rIcon.left + strip;
				m_list.RedrawWindow(&rIcon, NULL, RDW_INVALIDATE | RDW_NOERASE);
			}
		}
		// 本編ジャケの Adopt/LoadJacket はここではしない。
		// UI での CImage::Load がピアノ/アナライザ/EQ を飢餓させる。曲切替側に任せる。
	}
	else if (job->hb) {
		::DeleteObject(job->hb);
		job->hb = NULL;
	}
	free(job);
	// 次ジョブは Timer8(60ms)に任せる。完了直後の連鎖は .none 高速完了で
	// PostMessage 嵐になりピアノ/アナライザ/EQ が飢餓する。
	return 0;
}

#pragma comment(lib, "version.lib")

// 実行ファイルのバージョンリソースからキャプション末尾「 Ver 0.9a Rel.xxxx.xx.xx」を作る。
// Ver は FILEVERSION(0,9,1,x)の第3要素を英字化(1='a')、Rel. は FileDescription から取得し、
// 見つからなければ LegalCopyright の "Copyright (C) 日付" から組み立てる。
static CString MpBuildVersionCaptionSuffix()
{
	TCHAR exePath[MAX_PATH] = { 0 };
	GetModuleFileName(NULL, exePath, MAX_PATH);

	DWORD handle = 0;
	const DWORD size = GetFileVersionInfoSize(exePath, &handle);
	if (size == 0) return L"";

	BYTE* data = new BYTE[size];
	if (!GetFileVersionInfo(exePath, 0, size, data)) {
		delete[] data;
		return L"";
	}

	CString ver;
	VS_FIXEDFILEINFO* ffi = NULL;
	UINT len = 0;
	if (VerQueryValue(data, _T("\\"), (LPVOID*)&ffi, &len) && ffi && len >= sizeof(VS_FIXEDFILEINFO)) {
		const int major = HIWORD(ffi->dwFileVersionMS);
		const int minor = LOWORD(ffi->dwFileVersionMS);
		const int rev = HIWORD(ffi->dwFileVersionLS);
		if (rev >= 1 && rev <= 26)
			ver.Format(L" Ver %d.%d%c", major, minor, (wchar_t)(L'a' + rev - 1));
		else
			ver.Format(L" Ver %d.%d", major, minor);
	}

	CString rel;
	static const LPCTSTR strNames[] = { _T("FileDescription"), _T("LegalCopyright") };
	for (int i = 0; i < _countof(strNames) && rel.IsEmpty(); ++i) {
		CString query;
		query.Format(_T("\\StringFileInfo\\041104b0\\%s"), strNames[i]);
		LPVOID p = NULL;
		UINT l = 0;
		if (VerQueryValue(data, query, &p, &l) && p && l) {
			CString s((LPCTSTR)p);
			int pos = s.Find(L"Rel.");
			if (pos >= 0) {
				rel = L" " + s.Mid(pos);
				rel.TrimRight();
			}
			else if ((pos = s.Find(L"(C)")) >= 0) {
				CString d = s.Mid(pos + 3);
				d.Trim();
				if (!d.IsEmpty())
					rel = L" Rel." + d;
			}
		}
	}

	delete[] data;
	return ver + rel;
}

CMediaPlayerDlg* mp = NULL;
int g_mpBannerHover = 0;   // バナー(GDI)上にマウスがあるか(og の timerp がジャケットアニメに使用)
// 幅拡張時にジャケットを左余白へ分離表示しているか。1 の間は og の timerp が
// バナー内蔵ジャケット(半透明・タイトル背後)を描かない(二重表示・かぶり防止)。
int g_mpSideJacket = 0;

/////////////////////////////////////////////////////////////////////////////
// CModeSelectDlg
/////////////////////////////////////////////////////////////////////////////
IMPLEMENT_DYNAMIC(CModeSelectDlg, CCustomBlurDialogBase)

CModeSelectDlg::CModeSelectDlg(CWnd* pParent)
	: CCustomBlurDialogBase(CModeSelectDlg::IDD, pParent)
{
}

CModeSelectDlg::~CModeSelectDlg()
{
}

void CModeSelectDlg::DoDataExchange(CDataExchange* pDX)
{
	CCustomBlurDialogBase::DoDataExchange(pDX);
	DDX_Control(pDX, IDC_MODE_FALCOM, m_btnFalcom);
	DDX_Control(pDX, IDC_MODE_MEDIA, m_btnMedia);
	DDX_Control(pDX, IDC_MODE_ASK, m_ask);
}

BEGIN_MESSAGE_MAP(CModeSelectDlg, CCustomBlurDialogBase)
	ON_BN_CLICKED(IDC_MODE_FALCOM, OnFalcom)
	ON_BN_CLICKED(IDC_MODE_MEDIA, OnMedia)
	ON_WM_CTLCOLOR()
END_MESSAGE_MAP()

BOOL CModeSelectDlg::OnInitDialog()
{
	CCustomBlurDialogBase::OnInitDialog();

	SetWindowText(LL14(L"起動モードの選択", L"Select startup mode", L"Sélection du mode de démarrage", L"Selezione modalità di avvio", L"Selección del modo de inicio", L"시작 모드 선택", L"选择启动模式", L"اختيار وضع البدء", L"Выбор режима запуска", L"Startmodus auswählen", L"Selecionar modo de inicialização", L"Opstartmodus selecteren", L"Tryb uruchamiania", L"Başlangıç modunu seç"));
	SetDlgItemText(IDC_STATIC, LL14(L"どちらの画面で起動しますか？", L"Which screen to start with?", L"Quel écran au démarrage ?", L"Quale schermata avviare?", L"¿Con qué pantalla iniciar?", L"어느 화면으로 시작할까요?", L"以哪个画面启动？", L"بأي شاشة تبدأ؟", L"С какого экрана начать?", L"Mit welchem Bildschirm starten?", L"Qual tela iniciar?", L"Met welk scherm starten?", L"Którym ekranem uruchomić?", L"Hangi ekranla başlasın?"));
	m_btnFalcom.SetWindowText(LL14(L"ファルコムbgm特化型画面", L"Falcom BGM dedicated screen", L"Écran dédié BGM Falcom", L"Schermata BGM Falcom", L"Pantalla dedicada BGM Falcom", L"팔콤 BGM 전용 화면", L"Falcom BGM 专用画面", L"شاشة Falcom BGM المخصصة", L"Экран Falcom BGM", L"Falcom-BGM-Bildschirm", L"Tela dedicada Falcom BGM", L"Falcom BGM-scherm", L"Ekran Falcom BGM", L"Falcom BGM ekranı"));
	m_btnMedia.SetWindowText(LL14(L"メディアプレイヤー画面", L"Media player screen", L"Écran lecteur multimédia", L"Schermata lettore multimediale", L"Pantalla reproductor multimedia", L"미디어 플레이어 화면", L"媒体播放器画面", L"شاشة مشغل الوسائط", L"Экран медиаплеера", L"Media-Player-Bildschirm", L"Tela do reprodutor de mídia", L"Mediaspeler-scherm", L"Ekran odtwarzacza multimediów", L"Medya oynatıcı ekranı"));
	m_ask.SetWindowText(LL14(L"次回も起動時に確認する", L"Ask again next startup", L"Demander au prochain démarrage", L"Chiedi al prossimo avvio", L"Preguntar en el próximo inicio", L"다음에도 시작 시 확인", L"下次启动时也询问", L"اسأل في المرة القادمة", L"Спрашивать при следующем запуске", L"Beim nächsten Start fragen", L"Perguntar no próximo início", L"Volgende keer opnieuw vragen", L"Zapytaj przy następnym starcie", L"Sonraki açılışta tekrar sor"));
	// 既定はオフ（選んだら次回から出さない）。必要ならユーザーが付ける。
	m_ask.SetCheck(0);

	// 少し可愛い系: ボタンを大きめのフォントに
	m_btnFalcom.SetGradation(RGB(255, 210, 230), RGB(255, 170, 205), 0, TRUE);
	m_btnMedia.SetGradation(RGB(205, 230, 255), RGB(170, 205, 255), 0, TRUE);

	if (m_btnMedia.GetSafeHwnd())
		m_btnMedia.SetFocus();
	return FALSE; // TRUE だとフォーカスを既定コントロールへ戻す
}

void CModeSelectDlg::OnFalcom()
{
	savedata.playerMode = 0;
	savedata.startupAsk = m_ask.GetCheck() ? 1 : 0;
	EndDialog(IDOK);
}

void CModeSelectDlg::OnMedia()
{
	savedata.playerMode = 1;
	savedata.startupAsk = m_ask.GetCheck() ? 1 : 0;
	EndDialog(IDOK);
}

HBRUSH CModeSelectDlg::OnCtlColor(CDC* pDC, CWnd* pWnd, UINT nCtlColor)
{
	HBRUSH hbr = CCustomBlurDialogBase::OnCtlColor(pDC, pWnd, nCtlColor);
	if (savedata.aero != 1) {
		if (m_brDlg.GetSafeHandle() == NULL)
			m_brDlg.CreateSolidBrush(COLOR_DIALOG_BG);
		if (nCtlColor == CTLCOLOR_DLG)
			return m_brDlg;
		if (nCtlColor == CTLCOLOR_STATIC) {
			pDC->SetBkMode(TRANSPARENT);
			return m_brDlg;
		}
	}
	return hbr;
}

/////////////////////////////////////////////////////////////////////////////
// CMediaPlayerDlg
/////////////////////////////////////////////////////////////////////////////
IMPLEMENT_DYNAMIC(CMediaPlayerDlg, CCustomBlurDialogExBase)

namespace {
const UINT_PTR kTimerListHdrDrag = 7;
const UINT_PTR kMpListHdrSubclassId = 4207;
const UINT_PTR kMpDropFwdSubclassId = 4208;

#ifndef MSGFLT_ALLOW
#define MSGFLT_ALLOW 1
#endif

static void MpAllowDropMessages(HWND h)
{
	if (!h || !::IsWindow(h)) return;
	typedef BOOL(WINAPI* PFN_CWMFEx)(HWND, UINT, DWORD, void*);
	static PFN_CWMFEx s_fn = nullptr;
	static BOOL s_tried = FALSE;
	if (!s_tried) {
		s_tried = TRUE;
		HMODULE hUser = ::GetModuleHandleW(L"user32.dll");
		if (hUser)
			s_fn = (PFN_CWMFEx)::GetProcAddress(hUser, "ChangeWindowMessageFilterEx");
	}
	if (!s_fn) return;
	s_fn(h, WM_DROPFILES, MSGFLT_ALLOW, nullptr);
	s_fn(h, WM_COPYDATA, MSGFLT_ALLOW, nullptr);
	s_fn(h, 0x0049 /* WM_COPYGLOBALDATA */, MSGFLT_ALLOW, nullptr);
}

static void MpArmFileDrop(CWnd* w)
{
	if (!w || !w->GetSafeHwnd()) return;
	w->DragAcceptFiles(TRUE);
	MpAllowDropMessages(w->GetSafeHwnd());
}

// 空PL案内ボタン等: 子が WS_EX_ACCEPTFILES を持たないと Explorer が拒否する。
// 受け取った WM_DROPFILES を親ダイアログへ中継する。
static LRESULT CALLBACK MpDropForwardSubclassProc(
	HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam,
	UINT_PTR uIdSubclass, DWORD_PTR dwRefData)
{
	if (uMsg == WM_DROPFILES) {
		HWND hParent = reinterpret_cast<HWND>(dwRefData);
		if (hParent && ::IsWindow(hParent))
			return ::SendMessage(hParent, WM_DROPFILES, wParam, lParam);
	}
	return ::DefSubclassProc(hWnd, uMsg, wParam, lParam);
}

static void MpArmFileDropForward(CWnd* child, CWnd* parent)
{
	if (!child || !child->GetSafeHwnd() || !parent || !parent->GetSafeHwnd()) return;
	MpArmFileDrop(child);
	::RemoveWindowSubclass(child->GetSafeHwnd(), MpDropForwardSubclassProc, kMpDropFwdSubclassId);
	::SetWindowSubclass(child->GetSafeHwnd(), MpDropForwardSubclassProc, kMpDropFwdSubclassId,
		(DWORD_PTR)parent->GetSafeHwnd());
}

static void MpArmAllFileDrops(CMediaPlayerDlg* self)
{
	if (!self || !self->GetSafeHwnd()) return;
	MpArmFileDrop(self);
	MpArmFileDrop(&self->m_list);
	MpArmFileDropForward(&self->m_emptyFolder, self);
	MpArmFileDropForward(&self->m_emptyM3u, self);
	if (self->m_libAlbums.GetSafeHwnd())
		MpArmFileDrop(&self->m_libAlbums);
}
}

LRESULT CALLBACK CMediaPlayerDlg::ListHeaderNotifySubclassProc(
	HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam,
	UINT_PTR uIdSubclass, DWORD_PTR dwRefData)
{
	CMediaPlayerDlg* pDlg = reinterpret_cast<CMediaPlayerDlg*>(dwRefData);
	if (pDlg && uMsg == WM_NOTIFY) {
		NMHDR* pN = reinterpret_cast<NMHDR*>(lParam);
		const HWND hHdr = ListView_GetHeader(hWnd);
		if (hHdr && pN && pN->hwndFrom == hHdr) {
			switch (pN->code) {
			case HDN_BEGINTRACKA:
			case HDN_BEGINTRACKW:
			case HDN_TRACKA:
			case HDN_TRACKW:
			case HDN_ENDTRACKA:
			case HDN_ENDTRACKW: {
				LRESULT lr = 0;
				pDlg->OnPlaylistHeaderNotify(pN, &lr);
				break;
			}
			}
		}
	}
	return DefSubclassProc(hWnd, uMsg, wParam, lParam);
}

CMediaPlayerDlg::CMediaPlayerDlg(CWnd* pParent)
	: CCustomBlurDialogExBase(CMediaPlayerDlg::IDD, pParent)
{
	m_hIcon = AfxGetApp()->LoadIcon(IDR_MAINFRAME);
	m_lastCount = -1;
	m_lastPlcnt = -2;
	m_lastScroll = -2;
	m_lastFollowPnt = -2;
	m_lastComboCount = -1;
	m_plselDropExtent = 0;
	m_plselLayoutDpi = 0.f;
	m_endModeDropExtent = 0;
	m_endModeLayoutDpi = 0.f;
	m_lastMs2 = 0;
	m_seekDragging = 0;
	m_seekHoldPos = 0;
	m_seekHoldUntil = 0;
	m_lastPlayIcon = -999;
	m_savedEqVisible = 0;
	m_savedPianoVisible = 0;
	m_savedAnalyzerVisible = 0;
	m_inSizeMove = false;
	m_cascadePrevValid = false;
	m_mpWasMaximized = false;
	m_uiReady = false;
	m_bTooltipsInit = FALSE;
	m_dragging = 0;
	m_dragMoved = 0;
	m_dragSrc = -1;
	m_hDragImage = NULL;
	m_libDrag = 0;
	m_libDragFolder.Empty();
	hD2 = 1.0f;
	m_bannerRect.SetRectEmpty();
	m_jacketRect.SetRectEmpty();
	m_infoPanelRect.SetRectEmpty();
	m_plRailRect.SetRectEmpty();
	m_bannerCacheW = 0;
	m_bannerCacheH = 0;
	for (int i = 0; i < kInfoRows; i++) {
		m_isc[i] = 0; m_iscW[i] = 0;
		m_iscRowOldBmp[i] = nullptr;
		m_iscRowCacheW[i] = 0;
		m_iscRowCacheH[i] = 0;
		m_iscRowCacheClr[i] = 0;
		m_iscRowCacheBg[i] = 0;
	}
	m_iscActive    = false;
	m_iscScrollPosted = 0;
	m_lastInfoPanelW = 0;
	m_infoMemOldBmp = nullptr;
	m_infoMemW = m_infoMemH = 0;
	m_listHdrDragCol = -1;
	m_lastToggleSupe = -1;
	m_lastToggleSt = -1;
	m_lastToggleEq = -1;
	m_lastTogglePiano = -1;
	m_lastToggleAnalyzer = -1;
	m_lastTogglePrompt = -1;
	m_lastToggleCmdRoll = -1;
	m_lastToggleMidiMon = -1;
	m_lastToggleFmMon = -1;
	m_dsvolSlW = 0;
	m_mpBtnShort = -1;
	m_mpBotShort = -1;
	m_mpEditShort = -1;
	m_mpPromptShort = -1;
	m_mpCmdRollShort = -1;
	m_mpOptShort = -1;
	for (int i = 0; i < 6; ++i)
		m_mpChkShort[i] = -1;
	m_abApos = -1;
	m_abBpos = -1;
	m_abWrapBusy = 0;
	m_abLoopCount = 0;
	m_wavePeakN = 0;
	m_wavePath[0] = 0;
	m_waveGen = 0;
	m_waveBusy = 0;
	m_jacketRemBucket = -1;
	ZeroMemory(m_wavePeaks, sizeof(m_wavePeaks));
	m_libPathN = 0;
	m_albumN = 0;
	m_libTreeBuilt = 0;
	m_libBuildPosted = 0;
	m_hLibDragImage = NULL;
	m_histBuilt = 0;
	m_fmap = NULL;
	m_fmapCap = 0;
	m_fcnt = 0;
	m_filtOn = 0;
	m_smartFilt = 0;
	m_activeSmartId = -1;
	m_queueN = 0;
	m_sleepEndTick = 0;
	ZeroMemory(m_queue, sizeof(m_queue));
	m_miss = NULL;
	m_missCap = 0;
	m_missScan = 0;
	m_missGen = 0;
	m_missBusy = 0;
	m_jakGen = 0;
	m_jakBusy = 0;
	m_jakPend[0] = 0;
	m_jakPrefetch = 0;
	ZeroMemory(m_jakBmp, sizeof(m_jakBmp));
	ZeroMemory(m_jakKey, sizeof(m_jakKey));
	ZeroMemory(m_jakTick, sizeof(m_jakTick));
	for (int i = 0; i < kMpJakN; ++i)
		m_jakRow[i] = -1;
}

CMediaPlayerDlg::~CMediaPlayerDlg()
{
	if (m_hLibDragImage) {
		ImageList_Destroy(m_hLibDragImage);
		m_hLibDragImage = NULL;
	}
	if (m_fmap) { free(m_fmap); m_fmap = NULL; }
	if (m_miss) { free(m_miss); m_miss = NULL; }
	for (int i = 0; i < kMpJakN; ++i) {
		if (m_jakBmp[i]) {
			::DeleteObject(m_jakBmp[i]);
			m_jakBmp[i] = NULL;
		}
	}
}

// DDX_Control は GetDlgItem 失敗時や二重 Subclass で CInvalidArgException になる。
// RC 未反映・IDずれ・自動 Subclass 済みでも Create を落とさない。
static void MpDdxControl(CDataExchange* pDX, int nIDC, CWnd& wnd)
{
	if (!pDX || !pDX->m_pDlgWnd) return;
	// 既に Subclass 済みなら二度目の DDX_Control は CInvalidArgException
	if (wnd.GetSafeHwnd()) return;
	HWND hDlg = pDX->m_pDlgWnd->GetSafeHwnd();
	if (!hDlg) return;
	HWND hCtrl = ::GetDlgItem(hDlg, nIDC);
	if (!hCtrl) return;
	// 別 CWnd が既に Subclass 済みなら DDX_Control は投げない
	if (CWnd::FromHandlePermanent(hCtrl)) return;
	try {
		DDX_Control(pDX, nIDC, wnd);
	}
	catch (CException* e) {
		e->Delete();
	}
}

void CMediaPlayerDlg::DoDataExchange(CDataExchange* pDX)
{
	CCustomBlurDialogExBase::DoDataExchange(pDX);
	MpDdxControl(pDX, IDC_MP_TITLE, m_title);
	MpDdxControl(pDX, IDC_MP_ARTIST, m_artist);
	MpDdxControl(pDX, IDC_MP_ALBUM, m_album);
	MpDdxControl(pDX, IDC_MP_LRC, m_lrc);
	MpDdxControl(pDX, IDC_MP_LRC2, m_lrc2);
	MpDdxControl(pDX, IDC_MP_LRC3, m_lrc3);
	MpDdxControl(pDX, IDC_MP_LRC4, m_lrc4);
	MpDdxControl(pDX, IDC_MP_LRC5, m_lrc5);
	MpDdxControl(pDX, IDC_MP_OS, m_os);
	MpDdxControl(pDX, IDC_MP_CPU, m_cpu);
	MpDdxControl(pDX, IDC_MP_OS3, m_os3);
	MpDdxControl(pDX, IDC_MP_TIME, m_time);
	MpDdxControl(pDX, IDC_MP_VOLVAL, m_volval);
	MpDdxControl(pDX, IDC_MP_VOL_L, m_vollabel);
	MpDdxControl(pDX, IDC_MP_SEEK, m_seek);
	MpDdxControl(pDX, IDC_MP_VOL, m_vol);
	MpDdxControl(pDX, IDC_MP_PREV, m_prev);
	MpDdxControl(pDX, IDC_MP_PLAY, m_play);
	MpDdxControl(pDX, IDC_MP_PAUSE, m_pause);
	MpDdxControl(pDX, IDC_MP_STOP, m_stop);
	MpDdxControl(pDX, IDC_MP_NEXT, m_next);
	MpDdxControl(pDX, IDC_MP_EQ, m_eq);
	MpDdxControl(pDX, IDC_MP_PIANO, m_piano);
	// IDC_MP_ANALYZER は RC に置かず動的生成(テンプレート差分と DDX 欠落例外を避ける)
	MpDdxControl(pDX, IDC_MP_SWITCHMODE, m_switch);
	MpDdxControl(pDX, IDC_MP_SETTINGS, m_settings);
	MpDdxControl(pDX, IDC_MP_EXIT, m_exit);
	MpDdxControl(pDX, IDC_MP_JACK, m_jacket);
	MpDdxControl(pDX, IDC_MP_FADEOUT, m_fadeout);
	MpDdxControl(pDX, IDC_MP_FOLDER, m_folder);
	MpDdxControl(pDX, IDC_MP_DSVOL, m_dsvol);
	MpDdxControl(pDX, IDC_MP_DSVOL_L, m_dsvolL);
	MpDdxControl(pDX, IDC_MP_KVOL, m_kvol);
	MpDdxControl(pDX, IDC_MP_KVOL_L, m_kvolL);
	MpDdxControl(pDX, IDC_MP_TEMPO, m_tempo);
	MpDdxControl(pDX, IDC_MP_TEMPO_L, m_tempoL);
	MpDdxControl(pDX, IDC_MP_PITCH, m_pitch);
	MpDdxControl(pDX, IDC_MP_PITCH_L, m_pitchL);
	MpDdxControl(pDX, IDC_MP_RENZOKU, m_renzoku);
	MpDdxControl(pDX, IDC_MP_LOOP, m_loop);
	MpDdxControl(pDX, IDC_MP_RANDOM, m_random);
	MpDdxControl(pDX, IDC_MP_XFADE, m_xfade);
	MpDdxControl(pDX, IDC_MP_XFADE_SEC, m_xfadeSec);
	MpDdxControl(pDX, IDC_MP_XFADE_L, m_xfadeL);
	MpDdxControl(pDX, IDC_MP_PLSEL, m_plsel);
	MpDdxControl(pDX, IDC_MP_ENDMODE, m_endMode);
	MpDdxControl(pDX, IDC_MP_PLRENAME, m_plrename);
	MpDdxControl(pDX, IDC_MP_PLDELETE, m_pldelete);
	MpDdxControl(pDX, IDC_MP_LSUP, m_lsup);
	MpDdxControl(pDX, IDC_MP_UP, m_up);
	MpDdxControl(pDX, IDC_MP_DOWN, m_down);
	MpDdxControl(pDX, IDC_MP_LSDOWN, m_lsdown);
	MpDdxControl(pDX, IDC_MP_ITEMDEL, m_itemdel);
	MpDdxControl(pDX, IDC_MP_M3U_EXPORT, m_m3uExport);
	MpDdxControl(pDX, IDC_MP_M3U_IMPORT, m_m3uImport);
	MpDdxControl(pDX, IDC_MP_FIND, m_find);
	MpDdxControl(pDX, IDC_MP_FINDUP, m_findup);
	MpDdxControl(pDX, IDC_MP_FINDDOWN, m_finddown);
	MpDdxControl(pDX, IDC_MP_SUPE, m_supe);
	MpDdxControl(pDX, IDC_MP_ST, m_st);
	MpDdxControl(pDX, IDC_MP_TIP, m_tip);
	MpDdxControl(pDX, IDC_MP_MINI, m_mini);
	MpDdxControl(pDX, IDC_MP_SAVEMP3, m_savemp3);
	MpDdxControl(pDX, IDC_MP_SAVEDS, m_saveds);
	MpDdxControl(pDX, IDC_MP_SAVEWAV, m_savewav);
	MpDdxControl(pDX, IDC_MP_MICMIX, m_micmix);
	MpDdxControl(pDX, IDC_MP_VC_APPLY, m_vcApply);
	MpDdxControl(pDX, IDC_MP_VC_OPEN, m_vcOpen);
	MpDdxControl(pDX, IDC_MP_MICLEV, m_miclev);
	MpDdxControl(pDX, IDC_MP_MICLEV_L, m_miclevL);
	MpDdxControl(pDX, IDC_MP_MICMETER, m_micMeter);
	MpDdxControl(pDX, IDC_MP_MICDEV, m_micdev);
	MpDdxControl(pDX, IDC_MP_MICDEV_REFRESH, m_micdevRefresh);
	MpDdxControl(pDX, IDC_MP_LOOPDEV, m_loopdev);
	MpDdxControl(pDX, IDC_MP_LOOPDEV_REFRESH, m_loopdevRefresh);
	MpDdxControl(pDX, IDC_MP_SAVEPARAM, m_saveparam);
	MpDdxControl(pDX, IDC_MP_RECORD, m_record);
	MpDdxControl(pDX, IDC_MP_CAPTURE, m_capture);
	MpDdxControl(pDX, IDC_MP_RESETDATA, m_resetdata);
	MpDdxControl(pDX, IDC_MP_KAISUU_L, m_kaisuuL);
	MpDdxControl(pDX, IDC_MP_KAISUU, m_kaisuu);
	MpDdxControl(pDX, IDC_MP_GRP_INFO, m_grpInfo);
	MpDdxControl(pDX, IDC_MP_GRP_SND, m_grpSnd);
	MpDdxControl(pDX, IDC_MP_GRP_PL, m_grpPl);
	MpDdxControl(pDX, IDC_MP_LIST, m_list);
}

BEGIN_MESSAGE_MAP(CMediaPlayerDlg, CCustomBlurDialogExBase)
	ON_WM_SIZE()
	ON_WM_GETMINMAXINFO()
	ON_WM_TIMER()
	ON_WM_PAINT()
	ON_WM_ERASEBKGND()
	ON_WM_CTLCOLOR()
	ON_WM_DROPFILES()
	ON_WM_SHOWWINDOW()
	ON_WM_DESTROY()
	ON_WM_CLOSE()
	ON_WM_HSCROLL()
	ON_BN_CLICKED(IDC_MP_PREV, OnPrev)
	ON_BN_CLICKED(IDC_MP_PLAY, OnPlay)
	ON_MESSAGE(WM_OGG_RESUME_PROMPT, OnResumePrompt)
	ON_BN_CLICKED(IDC_MP_PAUSE, OnPauseBtn)
	ON_BN_CLICKED(IDC_MP_STOP, OnStopBtn)
	ON_BN_CLICKED(IDC_MP_NEXT, OnNext)
	ON_BN_CLICKED(IDC_MP_EQ, OnEq)
	ON_BN_CLICKED(IDC_MP_PIANO, OnPiano)
	ON_BN_CLICKED(IDC_MP_ANALYZER, OnAnalyzer)
	ON_BN_CLICKED(IDC_MP_PRO, OnProTools)
	ON_BN_CLICKED(IDC_MP_FADEOUT, OnFadeout)
	ON_BN_CLICKED(IDC_MP_FOLDER, OnFolder)
	ON_BN_CLICKED(IDC_MP_EXIT, OnExit)
	ON_BN_CLICKED(IDC_MP_JACK, OnJacket)
	ON_BN_CLICKED(IDC_MP_SETTINGS, OnSettings)
	ON_STN_CLICKED(IDC_MP_TEMPO_L, OnTempoReset)
	ON_STN_CLICKED(IDC_MP_PITCH_L, OnPitchReset)
	ON_BN_CLICKED(IDC_MP_SWITCHMODE, OnSwitch)
	ON_BN_CLICKED(IDC_MP_RENZOKU, OnRenzoku)
	ON_BN_CLICKED(IDC_MP_LOOP, OnLoop)
	ON_BN_CLICKED(IDC_MP_RANDOM, OnRandom)
	ON_BN_CLICKED(IDC_MP_XFADE, OnPlayXfade)
	ON_EN_KILLFOCUS(IDC_MP_XFADE_SEC, OnPlayXfadeSec)
	ON_CBN_SELCHANGE(IDC_MP_PLSEL, OnPlSel)
	ON_CBN_DROPDOWN(IDC_MP_PLSEL, OnPlselDropdown)
	ON_CBN_SELCHANGE(IDC_MP_ENDMODE, OnEndModeSelchange)
	ON_CBN_DROPDOWN(IDC_MP_ENDMODE, OnEndModeDropdown)
	ON_BN_CLICKED(IDC_MP_PLRENAME, OnPlRename)
	ON_BN_CLICKED(IDC_MP_PLDELETE, OnPlDelete)
	ON_BN_CLICKED(IDC_MP_LSUP, OnMoveTop)
	ON_BN_CLICKED(IDC_MP_UP, OnMoveUp)
	ON_BN_CLICKED(IDC_MP_DOWN, OnMoveDown)
	ON_BN_CLICKED(IDC_MP_LSDOWN, OnMoveBottom)
	ON_BN_CLICKED(IDC_MP_ITEMDEL, OnItemDel)
	ON_BN_CLICKED(IDC_MP_M3U_EXPORT, OnM3uExport)
	ON_BN_CLICKED(IDC_MP_M3U_IMPORT, OnM3uImport)
	ON_BN_CLICKED(IDC_MP_SUPE, OnSupe)
	ON_BN_CLICKED(IDC_MP_ST, OnSt)
	ON_BN_CLICKED(IDC_MP_PROMPT, OnPrompt)
	ON_BN_CLICKED(IDC_MP_CMDROLL, OnCmdRoll)
	ON_BN_CLICKED(IDC_MP_TIP, OnTip)
	ON_BN_CLICKED(IDC_MP_MINI, OnMini)
	ON_BN_CLICKED(IDC_MP_SAVEMP3, OnSaveMp3)
	ON_BN_CLICKED(IDC_MP_SAVEDS, OnSaveDs)
	ON_BN_CLICKED(IDC_MP_SAVEWAV, OnSaveWav)
	ON_BN_CLICKED(IDC_MP_MICMIX, OnMicMix)
	ON_BN_CLICKED(IDC_MP_VC_APPLY, OnVcApply)
	ON_BN_CLICKED(IDC_MP_VC_OPEN, OnVcOpen)
	ON_CBN_SELCHANGE(IDC_MP_MICDEV, OnCbnSelchangeMicDev)
	ON_BN_CLICKED(IDC_MP_MICDEV_REFRESH, OnMicDevRefresh)
	ON_CBN_SELCHANGE(IDC_MP_LOOPDEV, OnCbnSelchangeLoopDev)
	ON_BN_CLICKED(IDC_MP_LOOPDEV_REFRESH, OnLoopDevRefresh)
	ON_NOTIFY(NM_RELEASEDCAPTURE, IDC_MP_MICLEV, OnMicLevRelease)
	ON_BN_CLICKED(IDC_MP_RECORD, OnRecord)
	ON_BN_CLICKED(IDC_MP_CAPTURE, OnCapture)
	ON_BN_CLICKED(IDC_MP_BOT_DJ, OnMpDjPad)
	ON_BN_CLICKED(IDC_MP_BOT_TAG, OnTagEdit)
	ON_BN_CLICKED(IDC_MP_BOT_BPM, OnMpBpmDetect)
	ON_BN_CLICKED(IDC_MP_BOT_SLEEP, OnBotSleep)
	ON_BN_CLICKED(IDC_MP_BOT_MIRROR, OnMpMirror)
	ON_BN_CLICKED(IDC_MP_BOT_SSVIZ, OnMpSsViz)
	ON_BN_CLICKED(IDC_MP_BOT_ALARM, OnMpAlarm)
	ON_BN_CLICKED(IDC_MP_BOT_REMOTE, OnMpRemote)
	ON_BN_CLICKED(IDC_MP_BOT_VST, OnMpVstHost)
	ON_BN_CLICKED(IDC_MP_BOT_MIDI, OnMidiMonitor)
	ON_BN_CLICKED(IDC_MP_BOT_FM, OnFmMonitor)
	ON_BN_CLICKED(IDC_MP_BOT_CD, OnMpCdPlayer)
	ON_BN_CLICKED(IDC_MP_BOT_MAZE, OnBotOmake)
	ON_BN_CLICKED(IDC_MP_BOT_SHORTCFG, OnBotShortCfg)
	ON_BN_CLICKED(IDC_MP_BOT_RAIRAX, OnBotRairaX)
	ON_BN_CLICKED(IDC_MP_BOT_SASAMI, OnBotSasami)
	ON_BN_CLICKED(IDC_MP_BOT_SET, OnSettings)
	ON_BN_CLICKED(IDC_MP_BOT_FOLDER, OnFolder)
	ON_BN_CLICKED(IDC_MP_BOT_LRC, OnDeskLrcToggle)
	ON_BN_CLICKED(IDC_MP_BOT_EQ, OnEq)
	ON_COMMAND(ID_MP_BOTVIS_DJ, OnBotVisDj)
	ON_COMMAND(ID_MP_BOTVIS_TAG, OnBotVisTag)
	ON_COMMAND(ID_MP_BOTVIS_BPM, OnBotVisBpm)
	ON_COMMAND(ID_MP_BOTVIS_SLEEP, OnBotVisSleep)
	ON_COMMAND(ID_MP_BOTVIS_MIRROR, OnBotVisMirror)
	ON_COMMAND(ID_MP_BOTVIS_SSVIZ, OnBotVisSsViz)
	ON_COMMAND(ID_MP_BOTVIS_ALARM, OnBotVisAlarm)
	ON_COMMAND(ID_MP_BOTVIS_REMOTE, OnBotVisRemote)
	ON_COMMAND(ID_MP_BOTVIS_VST, OnBotVisVst)
	ON_COMMAND(ID_MP_BOTVIS_MAZE, OnBotVisMaze)
	ON_COMMAND(ID_MP_BOTVIS_REC, OnBotVisRec)
	ON_COMMAND(ID_MP_BOTVIS_CAP, OnBotVisCap)
	ON_COMMAND(ID_MP_BOTVIS_RAIRAX, OnBotVisRairaX)
	ON_COMMAND(ID_MP_BOTVIS_SASAMI, OnBotVisSasami)
	ON_COMMAND(ID_MP_BOTVIS_MIDI, OnBotVisMidi)
	ON_COMMAND(ID_MP_BOTVIS_CD, OnBotVisCd)
	ON_COMMAND(ID_MP_BOTVIS_SET, OnBotVisSet)
	ON_COMMAND(ID_MP_BOTVIS_FOLDER, OnBotVisFolder)
	ON_COMMAND(ID_MP_BOTVIS_LRC, OnBotVisLrc)
	ON_COMMAND(ID_MP_BOTVIS_EQ, OnBotVisEq)
	ON_BN_CLICKED(IDC_MP_SAVEPARAM, OnSaveParam)
	ON_BN_CLICKED(IDC_MP_RESETDATA, OnResetData)
	ON_EN_KILLFOCUS(IDC_MP_KAISUU, OnKaisuuKillFocus)
	ON_BN_CLICKED(IDC_MP_FINDUP, OnFindUp)
	ON_BN_CLICKED(IDC_MP_FINDDOWN, OnFindDown)
	ON_BN_CLICKED(IDC_MP_ABA, OnAbSetA)
	ON_BN_CLICKED(IDC_MP_ABB, OnAbSetB)
	ON_BN_CLICKED(IDC_MP_ABCLR, OnAbClear)
	ON_BN_CLICKED(IDC_MP_SEEKLOCK, OnSeekLock)
	ON_COMMAND(ID_MP_SEEK_LOCK, OnSeekLock)
	ON_COMMAND(ID_MP_SEEK_ABCLR, OnAbClear)
	ON_COMMAND(ID_MP_SEEK_SETA, OnAbSetA)
	ON_COMMAND(ID_MP_SEEK_SETB, OnAbSetB)
	ON_COMMAND(ID_MP_SEEK_WAVE, OnSeekWaveToggle)
	ON_COMMAND(ID_MP_SEEK_CUEADD, OnSeekCueAdd)
	ON_COMMAND(ID_MP_SEEK_CUECLR, OnSeekCueClear)
	ON_COMMAND(ID_MP_SEEK_CUE1, OnSeekCueJump1)
	ON_COMMAND(ID_MP_SEEK_CUE2, OnSeekCueJump2)
	ON_COMMAND(ID_MP_SEEK_CUE3, OnSeekCueJump3)
	ON_COMMAND(ID_MP_SEEK_CUE4, OnSeekCueJump4)
	ON_COMMAND(ID_MP_SEEK_CUE5, OnSeekCueJump5)
	ON_COMMAND(ID_MP_SEEK_CUE6, OnSeekCueJump6)
	ON_COMMAND(ID_MP_SEEK_CUE7, OnSeekCueJump7)
	ON_COMMAND(ID_MP_SEEK_CUE8, OnSeekCueJump8)
	ON_COMMAND(ID_MP_PRACTICE_T50, OnPracticeTempo50)
	ON_COMMAND(ID_MP_PRACTICE_T75, OnPracticeTempo75)
	ON_COMMAND(ID_MP_PRACTICE_T100, OnPracticeTempo100)
	ON_COMMAND(ID_MP_PHRASE_AB, OnPhraseAbNow)
	ON_COMMAND(ID_MP_FILT_UNPLAYED, OnFiltUnplayed)
	ON_COMMAND(ID_MP_FILT_MISSING, OnFiltMissing)
	ON_COMMAND(ID_MP_FILT_CLEAR, OnFiltClear)
	ON_COMMAND(ID_MP_MISS_MANAGE, OnMissManage)
	ON_COMMAND(ID_MP_SMART_EDIT, OnSmartEdit)
	ON_COMMAND(ID_MP_QUEUE_SHOW, OnQueueShow)
	ON_COMMAND(ID_MP_EXPORT_AB_NOW, OnExportAbNow)
	ON_COMMAND(ID_MP_NORM_SCAN, OnNormScan)
	ON_COMMAND(ID_MP_NORM_LUFS14, OnNormLufs14)
	ON_COMMAND(ID_MP_NORM_LUFS16, OnNormLufs16)
	ON_COMMAND(ID_MP_NORM_LUFS18, OnNormLufs18)
	ON_COMMAND(ID_MP_SLEEP_CUSTOM, OnSleepCustom)
	ON_COMMAND(ID_MP_JACKET_SAVE_COVER, OnJacketSaveCover)
	ON_COMMAND(ID_MP_TOOLS_PANEL, OnToolsPanelToggle)
	ON_COMMAND_RANGE(ID_MP_SMART_BASE, ID_MP_SMART_BASE + MP_SMART_MAX - 1, OnSmartApplyId)
	ON_COMMAND(ID_MP_QUEUE_ADD, OnQueueAdd)
	ON_COMMAND(ID_MP_QUEUE_PLAYNEXT, OnQueuePlayNext)
	ON_COMMAND(ID_MP_QUEUE_CLEAR, OnQueueClear)
	ON_COMMAND(ID_MP_DUPES, OnDupesScan)
	ON_COMMAND(ID_MP_FOLDER_SYNC, OnFolderSyncDiff)
	ON_COMMAND(ID_MP_LRC_PLUS50, OnLrcPlus50)
	ON_COMMAND(ID_MP_LRC_MINUS50, OnLrcMinus50)
	ON_COMMAND(ID_MP_LRC_PLUS10, OnLrcPlus10)
	ON_COMMAND(ID_MP_LRC_MINUS10, OnLrcMinus10)
	ON_COMMAND(ID_MP_LRC_PLUS100, OnLrcPlus100)
	ON_COMMAND(ID_MP_LRC_MINUS100, OnLrcMinus100)
	ON_COMMAND(ID_MP_LRC_SAVE, OnLrcSave)
	ON_COMMAND(ID_MP_DESK_LRC, OnDeskLrcToggle)
	ON_COMMAND(ID_MP_TAG_EDIT, OnTagEdit)
	ON_COMMAND(ID_MP_TAG_BATCH, OnTagBatch)
	ON_COMMAND(ID_MP_JACKET_RELOAD, OnJacketReloadAlt)
	ON_COMMAND(ID_MP_JACKET_COVERJPG, OnJacketPickCover)
	ON_COMMAND(ID_MP_EXPORT_AB, OnExportAb)
	ON_COMMAND(ID_MP_AB_PACK, OnAbPackExport)
	ON_COMMAND(ID_MP_NORM_BATCH, OnNormBatch)
	ON_COMMAND(ID_MP_MB_AUTOTAG, OnMbAutotag)
	ON_COMMAND(ID_MP_NORM_PREVIEW, OnNormPreview)
	ON_COMMAND(ID_MP_AB_SNAP_A, OnAbSnapA)
	ON_COMMAND(ID_MP_AB_SNAP_B, OnAbSnapB)
	ON_COMMAND(ID_MP_AB_APPLY_A, OnAbApplyA)
	ON_COMMAND(ID_MP_AB_APPLY_B, OnAbApplyB)
	ON_COMMAND(ID_MP_AB_TOGGLE, OnAbSnapToggle)
	ON_COMMAND(ID_MP_SLEEP_15, OnSleep15)
	ON_COMMAND(ID_MP_SLEEP_30, OnSleep30)
	ON_COMMAND(ID_MP_SLEEP_60, OnSleep60)
	ON_COMMAND(ID_MP_SLEEP_OFF, OnSleepOff)
	ON_COMMAND(ID_MP_XFADE_PREVIEW, OnXfadePreviewToggle)
	ON_COMMAND(ID_MP_BEAT_GRID, OnBeatGridToggle)
	ON_COMMAND(ID_MP_JACKET_REM_OVERLAY, OnJacketRemOverlayToggle)
	ON_COMMAND(ID_MP_BPM_DETECT, OnMpBpmDetect)
	ON_COMMAND(ID_MP_BPM_CAND1, OnMpBpmCand1)
	ON_COMMAND(ID_MP_BPM_CAND2, OnMpBpmCand2)
	ON_COMMAND(ID_MP_BPM_CAND3, OnMpBpmCand3)
	ON_COMMAND(ID_MP_DJPAD, OnMpDjPad)
	ON_COMMAND(ID_MP_ALARM, OnMpAlarm)
	ON_COMMAND(ID_MP_MIRROR, OnMpMirror)
	ON_COMMAND(ID_MP_REMOTE, OnMpRemote)
	ON_COMMAND(ID_MP_REMOTE_DLG, OnMpRemoteDlg)
	ON_COMMAND(ID_MP_REMOTE_BROWSER, OnMpRemoteBrowser)
	ON_COMMAND(ID_MP_SSVIZ, OnMpSsViz)
	ON_COMMAND(ID_MP_SOUNDMETER, OnMpSoundMeter)
	ON_COMMAND(ID_MP_DIGITIZE, OnMpDigitize)
	ON_COMMAND(ID_MP_VOICECHANGER, OnMpVoiceChanger)
	ON_COMMAND(ID_MP_TUNERPRACTICE, OnMpTunerPractice)
	ON_COMMAND(ID_MP_PHOTOFRAME, OnMpPhotoFrame)
	ON_COMMAND(ID_MP_SOFT3DMAZE, OnMpSoft3DMaze)
	ON_COMMAND(ID_MP_SOFT3DRACE, OnMpSoft3DRace)
	ON_COMMAND(ID_MP_OMAKETACTICS, OnMpOmakeTactics)
	ON_COMMAND(ID_MP_TAC_BGM_OGG, OnMpTacBgmOgg)
	ON_COMMAND(ID_MP_TAC_BGM_HIRES, OnMpTacBgmHires)
	ON_COMMAND(ID_MP_VIDEO_EXTRACT, OnMpVideoExtract)
	ON_COMMAND(ID_MP_VIDEO_REPLACE, OnMpVideoReplace)
	ON_COMMAND(ID_MP_GAME_PRESET, OnMpGamePreset)
	ON_COMMAND_RANGE(ID_MP_GCP_720_60, ID_MP_GCP_PLUS_WAV, OnMpGcpRange)
	ON_COMMAND(ID_MP_MIDI_IN, OnMpMidiIn)
	ON_BN_CLICKED(IDC_MP_LRCEXPAND, OnLrcExpand)
	ON_BN_CLICKED(IDC_MP_DESKLRC, OnDeskLrcToggle)
	ON_BN_CLICKED(IDC_MP_TOOLSTOGGLE, OnToolsToggle)
	ON_BN_CLICKED(IDC_MP_CHEATBTN, OnCheatSheetBtn)
	ON_COMMAND(ID_HELP_SHOWSHEET, OnCheatSheetBtn)
	ON_BN_CLICKED(IDC_MP_SORTNAME, OnSortName)
	ON_BN_CLICKED(IDC_MP_SORTART, OnSortArt)
	ON_BN_CLICKED(IDC_MP_SORTALB, OnSortAlb)
	ON_BN_CLICKED(IDC_MP_SORTTIME, OnSortTime)
	ON_BN_CLICKED(IDC_MP_ADDFOLDER, OnAddFolder)
	ON_BN_CLICKED(IDC_MP_EDIT_SELALL, OnEditSelAll)
	ON_BN_CLICKED(IDC_MP_EDIT_COPY, OnEditCopy)
	ON_BN_CLICKED(IDC_MP_EDIT_CUT, OnEditCut)
	ON_BN_CLICKED(IDC_MP_EDIT_PASTE, OnEditPaste)
	ON_BN_CLICKED(IDC_MP_EDIT_UNDO, OnEditUndo)
	ON_BN_CLICKED(IDC_MP_EDIT_REDO, OnEditRedo)
	ON_BN_CLICKED(IDC_MP_FINDFILTER, OnFindFilter)
	ON_BN_CLICKED(IDC_MP_FINDREGEX, OnFindRegex)
	ON_BN_CLICKED(IDC_MP_LIBTOGGLE, OnLibToggle)
	ON_BN_CLICKED(IDC_MP_HISTTOGGLE, OnHistToggle)
	ON_BN_CLICKED(IDC_MP_TEMPTOGGLE, OnTempToggle)
	ON_BN_CLICKED(IDC_MP_TEMPCLEAR, OnTempClear)
	ON_BN_CLICKED(IDC_MP_LIBADDROOT, OnLibAddRoot)
	ON_BN_CLICKED(IDC_MP_LIBADDPL, OnLibAddPl)
	ON_BN_CLICKED(IDC_MP_EMPTYFOLDER, OnEmptyAddFolder)
	ON_BN_CLICKED(IDC_MP_EMPTYM3U, OnEmptyM3u)
	ON_COMMAND(ID_MP_SPEANA_BAR, OnSpeanaStyleBar)
	ON_COMMAND(ID_MP_SPEANA_MIRROR, OnSpeanaStyleMirror)
	ON_COMMAND(ID_MP_SPEANA_WAVE, OnSpeanaStyleWave)
	ON_COMMAND(ID_MP_CORR_METER, OnCorrMeterToggle)
	ON_COMMAND(ID_MP_OPEN_ANALYZER, OnAnalyzer)
	ON_COMMAND(ID_MP_OPEN_PIANOROLL, OnPiano)
	ON_COMMAND(ID_MP_OPEN_MIDIMON, OnMidiMonitor)
	ON_COMMAND(ID_MP_OPEN_WRD, OnWrdView)
	ON_COMMAND(ID_MP_SASAMI_TEXT, OnMpSasamiText)
	ON_COMMAND(ID_MP_SASAMI_MIDI, OnMpSasamiMidi)
	ON_COMMAND(ID_MP_SASAMI_FM, OnMpSasamiFm)
	ON_COMMAND(ID_MP_SASAMI_MIDI_ROLL, OnMpSasamiMidiRoll)
	ON_COMMAND(ID_MP_SASAMI_FM_ROLL, OnMpSasamiFmRoll)
	ON_COMMAND(ID_MP_OPEN_EQ, OnEq)
	ON_COMMAND(ID_MP_OPEN_PROTOOLS, OnProTools)
	ON_COMMAND(ID_MP_LRC_EXPAND, OnLrcExpand)
	ON_COMMAND(ID_MP_MICMIX_TOGGLE, OnMicMixMenuToggle)
	ON_COMMAND_RANGE(ID_AUDIO_MIC_BASE, ID_AUDIO_LOOP_LAST, OnAudioDevMenuRange)
	ON_COMMAND(ID_MP_REFRESH_JACKET, OnRefreshJacket)
	ON_NOTIFY(TVN_SELCHANGED, IDC_MP_LIBTREE, OnLibTreeSel)
	ON_NOTIFY(TVN_ITEMEXPANDING, IDC_MP_LIBTREE, OnLibTreeExpanding)
	ON_NOTIFY(TVN_BEGINDRAG, IDC_MP_LIBTREE, OnLibTreeBeginDrag)
	ON_NOTIFY(NM_DBLCLK, IDC_MP_LIBALBUMS, OnLibAlbumDblClk)
	ON_NOTIFY(LVN_BEGINDRAG, IDC_MP_LIBALBUMS, OnLibAlbumBeginDrag)
	ON_NOTIFY(NM_DBLCLK, IDC_MP_HISTLIST, OnHistDblClk)
	ON_WM_RBUTTONUP()
	ON_WM_MOUSEMOVE()
	ON_WM_LBUTTONDOWN()
	ON_WM_LBUTTONUP()
	ON_WM_MOUSEWHEEL()
	ON_WM_ENTERSIZEMOVE()
	ON_WM_EXITSIZEMOVE()
	ON_NOTIFY(LVN_GETDISPINFO, IDC_MP_LIST, OnGetdispinfoList)
	ON_NOTIFY(LVN_ITEMCHANGED, IDC_MP_LIST, OnListItemChanged)
	ON_NOTIFY(NM_DBLCLK, IDC_MP_LIST, OnDblclkList)
	ON_NOTIFY(NM_CLICK, IDC_MP_LIST, OnClickList)
	ON_NOTIFY(NM_RCLICK, IDC_MP_LIST, OnRclickList)
	ON_NOTIFY(LVN_KEYDOWN, IDC_MP_LIST, OnKeydownList)
	ON_NOTIFY(LVN_BEGINDRAG, IDC_MP_LIST, OnBeginDragList)
	ON_NOTIFY(HDN_BEGINTRACKA, IDC_MP_LIST, OnListHeaderEndTrack)
	ON_NOTIFY(HDN_BEGINTRACKW, IDC_MP_LIST, OnListHeaderEndTrack)
	ON_NOTIFY(HDN_ENDTRACKA, IDC_MP_LIST, OnListHeaderEndTrack)
	ON_NOTIFY(HDN_ENDTRACKW, IDC_MP_LIST, OnListHeaderEndTrack)
	ON_NOTIFY(HDN_TRACKA, IDC_MP_LIST, OnListHeaderEndTrack)
	ON_NOTIFY(HDN_TRACKW, IDC_MP_LIST, OnListHeaderEndTrack)
	ON_MESSAGE(WM_MP_INFO_SCROLL, OnInfoScrollTick)
	ON_MESSAGE(WM_MP_PLSEL_EXPAND, OnPlselExpandPopup)
	ON_MESSAGE(WM_MP_MISS_DONE, OnMissScanDone)
	ON_MESSAGE(WM_MP_JAK_DONE, OnJakLoadDone)
	ON_MESSAGE(WM_MP_WAVE_DONE, OnWaveOverviewDone)
	ON_MESSAGE(WM_MP_LIB_BUILD, OnLibBuildLazy)
	ON_MESSAGE(WM_MP_DEFERRED_INIT, OnMpDeferredInit)
	ON_MESSAGE(WM_MP_TRANSPORT_CMD, OnMpTransportCmd)
	ON_MESSAGE(WM_MP_HELP_HIGHLIGHT, OnMpHelpHighlight)
	ON_WM_NCACTIVATE()
	ON_WM_SYSCOMMAND()
	ON_WM_MOVING()
END_MESSAGE_MAP()

static void MpMakePushToggle(CWnd* p)
{
	if (p && p->GetSafeHwnd())
		p->ModifyStyle(BS_TYPEMASK, BS_AUTOCHECKBOX | BS_PUSHLIKE | WS_TABSTOP);
}

static void MpSetPushToggle(CCustomStandardButton& btn, BOOL on,
	COLORREF onS, COLORREF onE, COLORREF offS, COLORREF offE)
{
	if (!btn.GetSafeHwnd()) return;
	btn.SetCheck(on ? BST_CHECKED : BST_UNCHECKED);
	btn.SetGradation(on ? onS : offS, on ? onE : offE, 0, TRUE);
	btn.EnsureAnimTimer();
	btn.RepaintClient();
}

int CMediaPlayerDlg::Create(CWnd* pParent)
{
	BOOL bret = CCustomBlurDialogExBase::Create(CMediaPlayerDlg::IDD, pParent);
	return bret;
}

BOOL CMediaPlayerDlg::OnInitDialog()
{
	// MFC の WindowProc 外側 CATCH に上げると ReportError で
	// 「引数が正しくありません」が出る。ここで必ず飲み込む。
	try {
	if (!CCustomBlurDialogExBase::OnInitDialog())
		return FALSE;
	SyncBannerSoft3DCamFromSave();

	// 子コントロールを親の再描画で塗り潰さない(スタティック消失・リスト欠け・ちらつき防止)
	ModifyStyle(0, WS_CLIPCHILDREN | WS_CLIPSIBLINGS);

	// アナライザーボタンは RC 非依存で動的生成(DoLayout 前に HWND を確保)
	if (!m_analyzer.GetSafeHwnd() && m_piano.GetSafeHwnd()) {
		CRect rc;
		m_piano.GetWindowRect(&rc);
		ScreenToClient(&rc);
		if (rc.Width() < 1) rc.right = rc.left + 28;
		if (rc.Height() < 1) rc.bottom = rc.top + 12;
		const int gap = max(2, rc.Height() / 8);
		rc.OffsetRect(rc.Width() + gap, 0);
		if (!m_analyzer.Create(_T("アナ"), WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | WS_TABSTOP,
			rc, this, IDC_MP_ANALYZER))
		{
			// 生成失敗時は以降のアナ操作をスキップ(Create 全体は落とさない)
		}
		else {
			// RC 由来の兄弟と違い Create はシステムフォントになるので、隣のボタンに揃える
			CFont* pFont = m_piano.GetFont();
			if (pFont)
				m_analyzer.SetFont(pFont);
		}
	}

	// 再生詳細(アナの右。EQ/ピアノ/アナと同列)
	if (!m_pro.GetSafeHwnd()) {
		CWnd* anchor = m_analyzer.GetSafeHwnd() ? (CWnd*)&m_analyzer
			: (m_piano.GetSafeHwnd() ? (CWnd*)&m_piano : NULL);
		if (anchor) {
			CRect rc;
			anchor->GetWindowRect(&rc);
			ScreenToClient(&rc);
			if (rc.Width() < 1) rc.right = rc.left + 28;
			if (rc.Height() < 1) rc.bottom = rc.top + 12;
			const int gap = max(2, rc.Height() / 8);
			rc.OffsetRect(rc.Width() + gap, 0);
			if (m_pro.Create(_T("Extra"), WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | WS_TABSTOP,
				rc, this, IDC_MP_PRO))
			{
				CFont* pFont = anchor->GetFont();
				if (pFont)
					m_pro.SetFont(pFont);
			}
		}
	}

	// プロンプトボタン(スペアナの左)
	if (!m_prompt.GetSafeHwnd() && m_supe.GetSafeHwnd()) {
		CRect rc;
		m_supe.GetWindowRect(&rc);
		ScreenToClient(&rc);
		if (rc.Width() < 1) rc.right = rc.left + 28;
		if (rc.Height() < 1) rc.bottom = rc.top + 12;
		const int gap = max(2, rc.Height() / 8);
		rc.OffsetRect(-(rc.Width() + gap), 0);
		if (!m_prompt.Create(LL14(L"プロンプト", L"Prompt", L"Prompt", L"Prompt", L"Prompt", L"프롬프트", L"提示", L"موجه", L"Промпт", L"Prompt", L"Prompt", L"Prompt", L"Prompt", L"İstem"),
			WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | WS_TABSTOP, rc, this, IDC_MP_PROMPT))
		{
		}
		else {
			CFont* pFont = m_supe.GetFont();
			if (pFont)
				m_prompt.SetFont(pFont);
			m_prompt.SetGradation(RGB(255, 225, 245), RGB(255, 180, 210), 0, TRUE);
		}
	}

	// コマンドロール(プロンプトの左・沈むトグル)
	if (!m_cmdroll.GetSafeHwnd() && m_prompt.GetSafeHwnd()) {
		CRect rc;
		m_prompt.GetWindowRect(&rc);
		ScreenToClient(&rc);
		if (rc.Width() < 1) rc.right = rc.left + 28;
		if (rc.Height() < 1) rc.bottom = rc.top + 12;
		const int gap = max(2, rc.Height() / 8);
		rc.OffsetRect(-(rc.Width() + gap), 0);
		if (!m_cmdroll.Create(LL14(L"ロール", L"Roll", L"Rouleau", L"Rotolo", L"Roll", L"롤", L"卷轴", L"رول", L"Ролл", L"Roll", L"Roll", L"Roll", L"Roll", L"Rulo"),
			WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | WS_TABSTOP, rc, this, IDC_MP_CMDROLL))
		{
		}
		else {
			CFont* pFont = m_prompt.GetFont();
			if (pFont)
				m_cmdroll.SetFont(pFont);
			m_cmdroll.SetGradation(RGB(230, 220, 255), RGB(200, 185, 250), 0, TRUE);
		}
	}

	// A-B / 歌詞拡大 / 折りたたみツール帯 / フィルタ(RC非依存の動的生成)
	{
		CRect rc(0, 0, 28, 18);
		if (!m_abA.GetSafeHwnd())
			m_abA.Create(_T("A"), WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | WS_TABSTOP, rc, this, IDC_MP_ABA);
		if (!m_abB.GetSafeHwnd())
			m_abB.Create(_T("B"), WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | WS_TABSTOP, rc, this, IDC_MP_ABB);
		if (!m_abClr.GetSafeHwnd())
			m_abClr.Create(_T("A-B×"), WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | WS_TABSTOP, rc, this, IDC_MP_ABCLR);
		if (!m_seekLock.GetSafeHwnd())
			m_seekLock.Create(_T("Lock"), WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX | WS_TABSTOP, rc, this, IDC_MP_SEEKLOCK);
		if (!m_lrcExpand.GetSafeHwnd())
			m_lrcExpand.Create(_T("▾"), WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | WS_TABSTOP, rc, this, IDC_MP_LRCEXPAND);
		if (!m_deskLrc.GetSafeHwnd())
			m_deskLrc.Create(_T("窓"), WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | WS_TABSTOP, rc, this, IDC_MP_DESKLRC);
		if (!m_toolsToggle.GetSafeHwnd())
			m_toolsToggle.Create(_T("ツール"), WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | WS_TABSTOP, rc, this, IDC_MP_TOOLSTOGGLE);
		if (!m_cheatBtn.GetSafeHwnd())
			m_cheatBtn.Create(_T("?"), WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | WS_TABSTOP, rc, this, IDC_MP_CHEATBTN);
		if (!m_sortName.GetSafeHwnd())
			m_sortName.Create(_T("Name"), WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | WS_TABSTOP, rc, this, IDC_MP_SORTNAME);
		if (!m_sortArt.GetSafeHwnd())
			m_sortArt.Create(_T("Art"), WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | WS_TABSTOP, rc, this, IDC_MP_SORTART);
		if (!m_sortAlb.GetSafeHwnd())
			m_sortAlb.Create(_T("Alb"), WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | WS_TABSTOP, rc, this, IDC_MP_SORTALB);
		if (!m_sortTime.GetSafeHwnd())
			m_sortTime.Create(_T("Time"), WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | WS_TABSTOP, rc, this, IDC_MP_SORTTIME);
		if (!m_addFolder.GetSafeHwnd())
			m_addFolder.Create(_T("Folder+"), WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | WS_TABSTOP, rc, this, IDC_MP_ADDFOLDER);
		if (!m_editSelAll.GetSafeHwnd())
			m_editSelAll.Create(_T("All"), WS_CHILD | BS_PUSHBUTTON | WS_TABSTOP, rc, this, IDC_MP_EDIT_SELALL);
		if (!m_editCopy.GetSafeHwnd())
			m_editCopy.Create(_T("Copy"), WS_CHILD | BS_PUSHBUTTON | WS_TABSTOP, rc, this, IDC_MP_EDIT_COPY);
		if (!m_editCut.GetSafeHwnd())
			m_editCut.Create(_T("Cut"), WS_CHILD | BS_PUSHBUTTON | WS_TABSTOP, rc, this, IDC_MP_EDIT_CUT);
		if (!m_editPaste.GetSafeHwnd())
			m_editPaste.Create(_T("Paste"), WS_CHILD | BS_PUSHBUTTON | WS_TABSTOP, rc, this, IDC_MP_EDIT_PASTE);
		if (!m_editUndo.GetSafeHwnd())
			m_editUndo.Create(_T("Undo"), WS_CHILD | BS_PUSHBUTTON | WS_TABSTOP, rc, this, IDC_MP_EDIT_UNDO);
		if (!m_editRedo.GetSafeHwnd())
			m_editRedo.Create(_T("Redo"), WS_CHILD | BS_PUSHBUTTON | WS_TABSTOP, rc, this, IDC_MP_EDIT_REDO);
		if (!m_botDj.GetSafeHwnd())
			m_botDj.Create(_T("DJ"), WS_CHILD | BS_PUSHBUTTON | WS_TABSTOP, rc, this, IDC_MP_BOT_DJ);
		if (!m_botTag.GetSafeHwnd())
			m_botTag.Create(_T("Tag"), WS_CHILD | BS_PUSHBUTTON | WS_TABSTOP, rc, this, IDC_MP_BOT_TAG);
		if (!m_botBpm.GetSafeHwnd())
			m_botBpm.Create(_T("BPM"), WS_CHILD | BS_PUSHBUTTON | WS_TABSTOP, rc, this, IDC_MP_BOT_BPM);
		if (!m_botSleep.GetSafeHwnd())
			m_botSleep.Create(_T("Sleep"), WS_CHILD | BS_PUSHBUTTON | WS_TABSTOP, rc, this, IDC_MP_BOT_SLEEP);
		if (!m_botMirror.GetSafeHwnd())
			m_botMirror.Create(_T("Mirror"), WS_CHILD | BS_PUSHBUTTON | WS_TABSTOP, rc, this, IDC_MP_BOT_MIRROR);
		if (!m_botSsViz.GetSafeHwnd())
			m_botSsViz.Create(_T("SS"), WS_CHILD | BS_PUSHBUTTON | WS_TABSTOP, rc, this, IDC_MP_BOT_SSVIZ);
		if (!m_botAlarm.GetSafeHwnd())
			m_botAlarm.Create(_T("Alarm"), WS_CHILD | BS_PUSHBUTTON | WS_TABSTOP, rc, this, IDC_MP_BOT_ALARM);
		if (!m_botRemote.GetSafeHwnd())
			m_botRemote.Create(_T("Remote"), WS_CHILD | BS_PUSHBUTTON | WS_TABSTOP, rc, this, IDC_MP_BOT_REMOTE);
		if (!m_botVst.GetSafeHwnd())
			m_botVst.Create(_T("VST"), WS_CHILD | BS_PUSHBUTTON | WS_TABSTOP, rc, this, IDC_MP_BOT_VST);
		if (!m_botMidi.GetSafeHwnd())
			m_botMidi.Create(_T("FM/MIDI"), WS_CHILD | BS_PUSHBUTTON | WS_TABSTOP, rc, this, IDC_MP_BOT_MIDI); // VST と CD のあいだ
		if (!m_botCd.GetSafeHwnd())
			m_botCd.Create(_T("CD"), WS_CHILD | BS_PUSHBUTTON | WS_TABSTOP, rc, this, IDC_MP_BOT_CD);
		if (!m_botOmake.GetSafeHwnd())
			m_botOmake.Create(_T("Extras"), WS_CHILD | BS_PUSHBUTTON | WS_TABSTOP, rc, this, IDC_MP_BOT_MAZE);
		{
			// ショートカットは色で役割が分かるようにする（水色一色は避ける）
			CCustomStandardButton* bots[12] = {
				&m_botDj, &m_botTag, &m_botBpm, &m_botSleep, &m_botMirror, &m_botSsViz, &m_botAlarm, &m_botRemote, &m_botVst, &m_botMidi, &m_botCd, &m_botOmake
			};
			const COLORREF botGrad[12][2] = {
				{ RGB(240, 225, 255), RGB(200, 170, 245) }, // DJ: 紫
				{ RGB(255, 235, 220), RGB(250, 195, 160) }, // Tag: 桃
				{ RGB(220, 250, 235), RGB(155, 220, 190) }, // BPM: ミント
				{ RGB(230, 225, 255), RGB(185, 180, 235) }, // Sleep: 薄藍紫
				{ RGB(220, 245, 255), RGB(160, 210, 240) }, // Mirror: 空
				{ RGB(255, 250, 220), RGB(240, 215, 150) }, // SS: 金
				{ RGB(255, 230, 240), RGB(245, 180, 205) }, // Alarm: 薔薇
				{ RGB(225, 250, 250), RGB(160, 215, 220) }, // Remote: 青緑
				{ RGB(245, 235, 255), RGB(190, 160, 230) }, // VST: 藤
				{ RGB(230, 245, 255), RGB(155, 195, 235) }, // MIDI: 水色
				{ RGB(250, 248, 240), RGB(200, 190, 160) }, // CD: 銀
				{ RGB(255, 236, 222), RGB(245, 165, 130) }, // おまけ: 珊瑚
			};
			for (int bi = 0; bi < 12; ++bi) {
				if (!bots[bi]->GetSafeHwnd()) continue;
				bots[bi]->SetGradation(botGrad[bi][0], botGrad[bi][1], 0, TRUE);
			}
			MpMakePushToggle(&m_botMidi);
			if (m_botMidi.GetSafeHwnd()) m_botMidi.SetIcon(0);
		}
		if (!m_botShortCfg.GetSafeHwnd())
			m_botShortCfg.Create(_T("短縮"), WS_CHILD | BS_PUSHBUTTON | WS_TABSTOP, rc, this, IDC_MP_BOT_SHORTCFG);
		if (!m_botRairaX.GetSafeHwnd())
			m_botRairaX.Create(_T("らいらX"), WS_CHILD | BS_PUSHBUTTON | WS_TABSTOP, rc, this, IDC_MP_BOT_RAIRAX);
		if (!m_botSasami.GetSafeHwnd())
			m_botSasami.Create(_T("ささみ"), WS_CHILD | BS_PUSHBUTTON | WS_TABSTOP, rc, this, IDC_MP_BOT_SASAMI);
		if (!m_botSet.GetSafeHwnd())
			m_botSet.Create(_T("設定"), WS_CHILD | BS_PUSHBUTTON | WS_TABSTOP, rc, this, IDC_MP_BOT_SET);
		if (!m_botFolder.GetSafeHwnd())
			m_botFolder.Create(_T("フォルダ"), WS_CHILD | BS_PUSHBUTTON | WS_TABSTOP, rc, this, IDC_MP_BOT_FOLDER);
		if (!m_botLrc.GetSafeHwnd())
			m_botLrc.Create(_T("歌詞"), WS_CHILD | BS_PUSHBUTTON | WS_TABSTOP, rc, this, IDC_MP_BOT_LRC);
		if (!m_botEq.GetSafeHwnd())
			m_botEq.Create(_T("EQ"), WS_CHILD | BS_PUSHBUTTON | WS_TABSTOP, rc, this, IDC_MP_BOT_EQ);
		if (m_botShortCfg.GetSafeHwnd())
			m_botShortCfg.SetGradation(RGB(255, 236, 190), RGB(240, 190, 110), 0, TRUE);
		if (m_botRairaX.GetSafeHwnd())
			m_botRairaX.SetGradation(RGB(255, 214, 226), RGB(230, 120, 155), 0, TRUE);
		if (m_botSasami.GetSafeHwnd())
			m_botSasami.SetGradation(RGB(214, 245, 222), RGB(140, 205, 165), 0, TRUE);
		if (m_botSet.GetSafeHwnd())
			m_botSet.SetGradation(RGB(255, 235, 205), RGB(255, 205, 150), 0, TRUE);
		if (m_botFolder.GetSafeHwnd())
			m_botFolder.SetGradation(RGB(220, 240, 230), RGB(180, 220, 200), 0, TRUE);
		if (m_botLrc.GetSafeHwnd())
			m_botLrc.SetGradation(RGB(235, 245, 255), RGB(190, 215, 245), 0, TRUE);
		if (m_botEq.GetSafeHwnd())
			m_botEq.SetGradation(RGB(230, 220, 255), RGB(200, 185, 250), 0, TRUE);
		if (!m_findFilter.GetSafeHwnd())
			m_findFilter.Create(_T("Filter"), WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX | WS_TABSTOP, rc, this, IDC_MP_FINDFILTER);
		if (!m_findRegex.GetSafeHwnd())
			m_findRegex.Create(_T("Regex"), WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX | WS_TABSTOP, rc, this, IDC_MP_FINDREGEX);
		if (!m_lrcBadge.GetSafeHwnd())
			m_lrcBadge.Create(_T(""), WS_CHILD | WS_VISIBLE | SS_LEFT | SS_ENDELLIPSIS, rc, this, IDC_MP_LRCBADGE);
		if (!m_lrcView.GetSafeHwnd())
			m_lrcView.Create(this, IDC_MP_LRCVIEW);
		EnsureLibControls();
		m_abA.SetGradation(RGB(220, 245, 255), RGB(160, 210, 240), 0, TRUE);
		m_abB.SetGradation(RGB(220, 245, 255), RGB(160, 210, 240), 0, TRUE);
		m_abClr.SetGradation(RGB(255, 230, 230), RGB(255, 180, 180), 0, TRUE);
		m_lrcExpand.SetGradation(RGB(240, 235, 255), RGB(210, 200, 245), 0, TRUE);
		UpdateDeskLrcBtnChrome();
		m_toolsToggle.SetGradation(RGB(220, 240, 255), RGB(180, 215, 250), 0, TRUE); // m3u と同系
		m_toolsToggle.SetFlat(TRUE); // 2px 白枠がメニュー後に白抜けに見えるのを防ぐ（Lib/Hist と同じ）
		if (m_cheatBtn.GetSafeHwnd()) {
			m_cheatBtn.SetFlat(TRUE);
			m_cheatBtn.SetGradation(RGB(255, 245, 220), RGB(240, 210, 160), 0, TRUE);
			CCC_CaptionPlaceHelpBtn(m_hWnd, &m_cheatBtn);
		}
		m_sortName.SetGradation(RGB(230, 245, 255), RGB(190, 220, 245), 0, TRUE);
		m_sortArt.SetGradation(RGB(230, 245, 255), RGB(190, 220, 245), 0, TRUE);
		m_sortAlb.SetGradation(RGB(230, 245, 255), RGB(190, 220, 245), 0, TRUE);
		m_sortTime.SetGradation(RGB(230, 245, 255), RGB(190, 220, 245), 0, TRUE);
		MpMakePushToggle(&m_sortName);
		MpMakePushToggle(&m_sortArt);
		MpMakePushToggle(&m_sortAlb);
		MpMakePushToggle(&m_sortTime);
		m_addFolder.SetGradation(RGB(220, 240, 230), RGB(180, 220, 200), 0, TRUE);
		if (m_editSelAll.GetSafeHwnd()) m_editSelAll.SetGradation(RGB(235, 245, 255), RGB(190, 215, 245), 0, TRUE);
		if (m_editCopy.GetSafeHwnd()) m_editCopy.SetGradation(RGB(235, 245, 255), RGB(190, 215, 245), 0, TRUE);
		if (m_editCut.GetSafeHwnd()) m_editCut.SetGradation(RGB(255, 240, 230), RGB(245, 200, 170), 0, TRUE);
		if (m_editPaste.GetSafeHwnd()) m_editPaste.SetGradation(RGB(230, 250, 235), RGB(175, 225, 195), 0, TRUE);
		if (m_editUndo.GetSafeHwnd()) m_editUndo.SetGradation(RGB(245, 235, 255), RGB(210, 185, 245), 0, TRUE);
		if (m_editRedo.GetSafeHwnd()) m_editRedo.SetGradation(RGB(245, 235, 255), RGB(210, 185, 245), 0, TRUE);
		if (m_findFilter.GetSafeHwnd())
			m_findFilter.SetCheck(savedata.mpFindFilter ? BST_CHECKED : BST_UNCHECKED);
		if (m_findRegex.GetSafeHwnd())
			m_findRegex.SetCheck(savedata.mpFindRegex ? BST_CHECKED : BST_UNCHECKED);
		if (m_seekLock.GetSafeHwnd())
			m_seekLock.SetCheck(savedata.mpSeekLoopUnlock ? BST_UNCHECKED : BST_CHECKED);
	}

	SetIcon(m_hIcon, TRUE);
	SetIcon(m_hIcon, FALSE);

	// "バージョン情報..." メニュー項目をシステム メニュー(左上アイコンのメニュー)へ追加。
	// ファルコム特化型画面(COggDlg)と同じ挙動にそろえる。
	ASSERT((IDM_ABOUTBOX & 0xFFF0) == IDM_ABOUTBOX);
	ASSERT(IDM_ABOUTBOX < 0xF000);
	CMenu* pSysMenu = GetSystemMenu(FALSE);
	if (pSysMenu != NULL)
	{
		CString strAboutMenu;
		strAboutMenu.LoadString(IDS_ABOUTBOX);
		if (!strAboutMenu.IsEmpty())
		{
			pSysMenu->AppendMenu(MF_SEPARATOR);
			pSysMenu->AppendMenu(MF_STRING, IDM_ABOUTBOX, strAboutMenu);
		}
	}

	CDC* dc = GetDC();
	if (dc) {
		hD2 = (float)GetDeviceCaps(dc->m_hDC, LOGPIXELSX) / 96.0f;
		ReleaseDC(dc);
	}
	if (hD2 < 1.0f) hD2 = 1.0f;

	{
		CString cap = LL14(L"メディアプレイヤー「らいら」", L"Media Player \"Raira\"", L"Lecteur multimédia « Raira »", L"Lettore multimediale \"Raira\"", L"Reproductor multimedia \"Raira\"", L"미디어 플레이어 「라이라」", L"媒体播放器「莱拉」", L"مشغل الوسائط \"رايرا\"", L"Медиаплеер «Райра»", L"Media-Player \"Raira\"", L"Reprodutor de mídia \"Raira\"", L"Mediaspeler \"Raira\"", L"Odtwarzacz multimediów \"Raira\"", L"Medya Oynatıcı \"Raira\"");
		cap += MpBuildVersionCaptionSuffix();
		SetWindowText(cap);
	}

	m_play.SetWindowText(LL14(L"再生", L"Play", L"Lire", L"Play", L"Play", L"재생", L"播放", L"تشغيل", L"Играть", L"Play", L"Play", L"Play", L"Odtwarzaj", L"Oynat"));
	m_pause.SetWindowText(LL14(L"一時停止", L"Pause", L"Pause", L"Pausa", L"Pausa", L"일시정지", L"暂停", L"إيقاف", L"Пауза", L"Pause", L"Pausar", L"Pauze", L"Pauza", L"Duraklat"));
	m_stop.SetWindowText(LL14(L"停止", L"Stop", L"Stop", L"Stop", L"Stop", L"정지", L"停止", L"إيقاف", L"Стоп", L"Stopp", L"Parar", L"Stop", L"Stop", L"Durdur"));
	m_prev.SetWindowText(L"");
	m_next.SetWindowText(L"");
	if (m_abA.GetSafeHwnd())
		m_abA.SetWindowText(L"A");
	if (m_abB.GetSafeHwnd())
		m_abB.SetWindowText(L"B");
	if (m_abClr.GetSafeHwnd())
		m_abClr.SetWindowText(_T("A-B×")); // 56px: 長い訳語は Tip 側(addTip)
	if (m_seekLock.GetSafeHwnd())
		m_seekLock.SetWindowText(LL14(L"ロック", L"Lock", L"Verrou", L"Blocco", L"Bloqueo", L"잠금", L"锁定", L"قفل", L"Блок", L"Sperre", L"Trava", L"Slot", L"Blokada", L"Kilit"));
	if (m_lrcExpand.GetSafeHwnd())
		m_lrcExpand.SetWindowText(savedata.mpLrcExpand ? L"▴" : L"▾");
	UpdateQueueChrome();
	if (m_libToggle.GetSafeHwnd())
		m_libToggle.SetWindowText(savedata.mpLibOpen ? L"≪" : CString(LL14(L"書庫", L"Lib", L"Lib", L"Lib", L"Lib", L"서고", L"库", L"مكتبة", L"Биб", L"Bib", L"Lib", L"Bib", L"Bib", L"Kit")));
	if (m_sortName.GetSafeHwnd())
		m_sortName.SetWindowText(LL14(L"名前", L"Name", L"Nom", L"Nome", L"Nombre", L"이름", L"名称", L"الاسم", L"Имя", L"Name", L"Nome", L"Naam", L"Nazwa", L"Ad"));
	if (m_sortArt.GetSafeHwnd())
		m_sortArt.SetWindowText(LL14(L"Art", L"Art", L"Art", L"Art", L"Art", L"Art", L"艺", L"فن", L"Исп", L"Art", L"Art", L"Art", L"Art", L"San"));
	if (m_sortAlb.GetSafeHwnd())
		m_sortAlb.SetWindowText(LL14(L"Alb", L"Alb", L"Alb", L"Alb", L"Alb", L"Alb", L"专", L"ألب", L"Альб", L"Alb", L"Alb", L"Alb", L"Alb", L"Alb"));
	if (m_sortTime.GetSafeHwnd())
		m_sortTime.SetWindowText(LL14(L"時間", L"Time", L"Durée", L"Durata", L"Tiempo", L"시간", L"时间", L"وقت", L"Время", L"Zeit", L"Tempo", L"Tijd", L"Czas", L"Sure"));
	SyncSortModeButtons();
	if (m_addFolder.GetSafeHwnd())
		m_addFolder.SetWindowText(LL14(L"フォルダ追加", L"Add folder", L"Ajouter dossier", L"Aggiungi cartella", L"Añadir carpeta", L"폴더 추가", L"添加文件夹", L"إضافة مجلد", L"Добавить папку", L"Ordner hinzu", L"Adicionar pasta", L"Map toevoegen", L"Dodaj folder", L"Klasör ekle"));
	m_mpEditShort = -1;
	m_mpPromptShort = -1;
	m_mpCmdRollShort = -1;
	m_mpOptShort = -1;
	if (m_editSelAll.GetSafeHwnd())
		m_editSelAll.SetWindowText(LL14(L"全選択", L"Select all", L"Tout", L"Tutto", L"Todo", L"모두", L"全选", L"الكل", L"Все", L"Alles", L"Tudo", L"Alles", L"Wszystko", L"Tumu"));
	if (m_editCopy.GetSafeHwnd())
		m_editCopy.SetWindowText(LL14(L"コピー", L"Copy", L"Copier", L"Copia", L"Copiar", L"복사", L"复制", L"نسخ", L"Копия", L"Kopieren", L"Copiar", L"Kopieren", L"Kopiuj", L"Kopyala"));
	if (m_editCut.GetSafeHwnd())
		m_editCut.SetWindowText(LL14(L"切り取り", L"Cut", L"Couper", L"Taglia", L"Cortar", L"잘라내기", L"剪切", L"قص", L"Вырезать", L"Ausschneiden", L"Recortar", L"Knippen", L"Wytnij", L"Kes"));
	if (m_editPaste.GetSafeHwnd())
		m_editPaste.SetWindowText(LL14(L"貼り付け", L"Paste", L"Coller", L"Incolla", L"Pegar", L"붙여넣기", L"粘贴", L"لصق", L"Вставка", L"Einfügen", L"Colar", L"Plakken", L"Wklej", L"Yapıştır"));
	if (m_editUndo.GetSafeHwnd())
		m_editUndo.SetWindowText(LL14(L"元に戻す", L"Undo", L"Annuler", L"Annulla", L"Deshacer", L"실행 취소", L"撤销", L"تراجع", L"Отмена", L"Rückgängig", L"Desfazer", L"Ongedaan", L"Cofnij", L"Geri al"));
	if (m_editRedo.GetSafeHwnd())
		m_editRedo.SetWindowText(LL14(L"やり直し", L"Redo", L"Rétablir", L"Ripeti", L"Rehacer", L"다시 실행", L"重做", L"إعادة", L"Повтор", L"Wiederholen", L"Refazer", L"Opnieuw", L"Ponow", L"Yinele"));
	if (m_findFilter.GetSafeHwnd())
		m_findFilter.SetWindowText(LL14(L"絞り込み", L"Filter", L"Filtrer", L"Filtra", L"Filtrar", L"필터", L"筛选", L"تصفية", L"Фильтр", L"Filter", L"Filtrar", L"Filteren", L"Filtruj", L"Filtrele"));
	if (m_findRegex.GetSafeHwnd())
		m_findRegex.SetWindowText(LL14(L"正規表現", L"Regex", L"Regex", L"Regex", L"Regex", L"정규식", L"正则", L"تعبير نمطي", L"Регулярка", L"Regex", L"Regex", L"Regex", L"Regex", L"Regex"));
	m_renzoku.SetWindowText(LL14(L"連続再生", L"Continuous", L"Lect. continue", L"Continua", L"Continua", L"연속 재생", L"连续播放", L"تشغيل متتابع", L"Подряд", L"Folge", L"Continuo", L"Doorlopend", L"Ciągłe", L"Sürekli çal"));
	m_loop.SetWindowText(LL14(L"ループ再生", L"Loop play", L"Lecture boucle", L"Riproduci loop", L"Repetir", L"루프 재생", L"循环播放", L"تشغيل متكرر", L"Цикл", L"Schleife", L"Repetir", L"Lus afspelen", L"Odtwarz. pętli", L"Döngüye al"));
	m_random.SetWindowText(LL14(L"ランダム再生", L"Random play", L"Lect. aléatoire", L"Casuale", L"Aleatorio", L"랜덤 재생", L"随机播放", L"تشغيل عشوائي", L"Случайно", L"Zufall", L"Aleatorio", L"Willekeurig", L"Losowo", L"Rastgele cal"));
	m_xfade.SetWindowText(LL14(L"クロスフェード", L"Crossfade", L"Fondu croisé", L"Crossfade", L"Fundido cruzado",
		L"크로스페이드", L"交叉淡化", L"تلاشي متقاطع", L"Кроссфейд", L"Crossfade",
		L"Crossfade", L"Crossfade", L"Przenikanie", L"Çapraz gechis"));
	m_xfadeL.SetWindowText(LL14(L"秒", L"sec", L"s", L"s", L"s", L"초", L"秒", L"ث", L"с", L"s", L"s", L"s", L"s", L"sn"));
	SyncPlayXfadeUi(TRUE);
	m_eq.SetWindowText(LL14(L"イコライザー", L"Equalizer", L"Égaliseur", L"Equalizzatore", L"Ecualizador", L"이퀄라이저", L"均衡器", L"المعادل", L"Эквалайзер", L"Equalizer", L"Equalizador", L"Equalizer", L"Korektor", L"Ekolayzer"));
	m_piano.SetWindowText(LL14(L"ピアノロール", L"Piano Roll", L"Rouleau piano", L"Piano roll", L"Rollo piano", L"피아노 롤", L"钢琴卷帘", L"لوحة البيانو", L"Пианоролл", L"Klavierrolle", L"Piano roll", L"Pianorol", L"Rolka pianina", L"Piyano rulosu"));
	if (m_analyzer.GetSafeHwnd())
		m_analyzer.SetWindowText(LL14(L"アナライザー", L"Analyzer", L"Analyseur", L"Analizzatore", L"Analizador", L"분석기", L"分析器", L"المحلل", L"Анализатор", L"Analysator", L"Analisador", L"Analyser", L"Analizator", L"Analizor"));
	if (m_pro.GetSafeHwnd())
		m_pro.SetWindowText(LL14(L"詳細", L"Extra", L"Extra", L"Extra", L"Extra", L"상세", L"详情", L"تفاصيل", L"Доп.", L"Extra", L"Extra", L"Extra", L"Extra", L"Ek"));
	m_switch.SetWindowText(LL14(L"ファルコム特化型へ", L"To Falcom screen", L"Vers écran Falcom", L"Alla schermata Falcom", L"A pantalla Falcom", L"팔콤 화면으로", L"切换到Falcom画面", L"إلى شاشة Falcom", L"К экрану Falcom", L"Zum Falcom-Bildschirm", L"Para tela Falcom", L"Naar Falcom-scherm", L"Do ekranu Falcom", L"Falcom ekranına"));
	m_settings.SetWindowText(LL14(L"設定", L"Settings", L"Réglages", L"Impostazioni", L"Ajustes", L"설정", L"设置", L"إعدادات", L"Настройки", L"Einstellungen", L"Config.", L"Instellingen", L"Ustawienia", L"Ayarlar"));
	m_jacket.SetWindowText(LL14(L"ジャケット", L"Jacket", L"Pochette", L"Copertina", L"Carátula", L"자켓", L"封面", L"الغلاف", L"Обложка", L"Cover", L"Capa", L"Omslag", L"Okładka", L"Kapak"));
	m_exit.SetWindowText(LL14(L"終了", L"Exit", L"Quitter", L"Esci", L"Salir", L"종료", L"退出", L"خروج", L"Выход", L"Beenden", L"Sair", L"Afsluiten", L"Zakończ", L"Çıkış"));
	m_fadeout.SetWindowText(LL14(L"フェードアウト", L"Fade out", L"Fondu", L"Dissolvenza", L"Desvanecer", L"페이드 아웃", L"淡出", L"تلاشي", L"Затухание", L"Ausblenden", L"Desvanecer", L"Uitfaden", L"Zanikanie", L"Soluklaştır"));
	m_folder.SetWindowText(LL14(L"フォルダ", L"Folder", L"Dossier", L"Cartella", L"Carpeta", L"폴더", L"文件夹", L"مجلد", L"Папка", L"Ordner", L"Pasta", L"Map", L"Folder", L"Klasör"));
	m_jacket.SetGradation(RGB(255, 235, 245), RGB(255, 200, 225), 0, TRUE);
	m_exit.SetGradation(RGB(255, 210, 210), RGB(255, 160, 160), 0, TRUE);
	m_fadeout.SetGradation(RGB(255, 235, 215), RGB(255, 200, 150), 0, TRUE);
	m_folder.SetGradation(RGB(220, 240, 230), RGB(180, 220, 200), 0, TRUE);
	m_vollabel.SetWindowText(LL14(L"!@C406848!@B主音量", L"!@C406848!@BVolume", L"!@C406848!@BVolume", L"!@C406848!@BVolume", L"!@C406848!@BVolumen", L"!@C406848!@B음량", L"!@C406848!@B音量", L"!@C406848!@Bالصوت", L"!@C406848!@BГромкость", L"!@C406848!@BLautstärke", L"!@C406848!@BVolume", L"!@C406848!@BVolume", L"!@C406848!@BGłośność", L"!@C406848!@BSes"));
	m_plrename.SetWindowText(LL14(L"名前変更", L"Rename", L"Renommer", L"Rinomina", L"Renombrar", L"이름변경", L"重命名", L"إعادة تسمية", L"Переименовать", L"Umbenennen", L"Renomear", L"Hernoemen", L"Zmień nazwę", L"Yeniden adlandır"));
	m_pldelete.SetWindowText(LL14(L"リスト削除", L"Delete list", L"Suppr. liste", L"Elimina lista", L"Eliminar lista", L"목록삭제", L"删除列表", L"حذف القائمة", L"Удалить список", L"Liste löschen", L"Excluir lista", L"Lijst wissen", L"Usuń listę", L"Listeyi sil"));
	m_itemdel.SetWindowText(LL14(L"曲削除", L"Remove", L"Retirer", L"Rimuovi", L"Quitar", L"곡삭제", L"删除曲目", L"حذف", L"Удалить", L"Entfernen", L"Remover", L"Verwijder", L"Usuń utwór", L"Parçayı sil"));
	m_m3uExport.SetWindowText(LL14(L"m3u出力", L"m3u export", L"Export m3u", L"Esporta m3u", L"Exportar m3u", L"m3u 내보내기", L"m3u导出", L"تصدير m3u", L"Экспорт m3u", L"m3u exportieren", L"Exportar m3u", L"m3u exporteren", L"Eksport m3u", L"m3u disa aktar"));
	m_m3uImport.SetWindowText(LL14(L"m3u入力", L"m3u import", L"Import m3u", L"Importa m3u", L"Importar m3u", L"m3u 가져오기", L"m3u导入", L"استيراد m3u", L"Импорт m3u", L"m3u importieren", L"Importar m3u", L"m3u importeren", L"Import m3u", L"m3u ice aktar"));
	m_supe.SetWindowText(LL14(L"スペアナ", L"Spectrum", L"Spectre", L"Spettro", L"Espectro", L"스펙트럼", L"频谱", L"الطيف", L"Спектр", L"Spektrum", L"Espectro", L"Spectrum", L"Widmo", L"Spektrum"));
	m_st.SetWindowText(LL14(L"ステレオ表示", L"Stereo view", L"Vue stéréo", L"Vista stereo", L"Vista estereo", L"스테레오 표시", L"立体声显示", L"عرض ستيريو", L"Стерео", L"Stereo", L"Visao stereo", L"Stereo", L"Widok stereo", L"Stereo gösterim"));
	m_tip.SetWindowText(LL14(L"ツールチップ", L"Tooltips", L"Info-bulles", L"Suggerimenti", L"Sugerencias", L"툴팁", L"工具提示", L"تلميحات", L"Подсказки", L"Tooltips", L"Dicas", L"Tooltips", L"Etykiety", L"İpuçları"));
	m_mini.SetWindowText(LL14(L"最小化連動", L"Min. sync", L"Sync. min.", L"Sinc. min.", L"Sincr. min.", L"최소화 연동", L"最小化联动", L"تزامن التصغير", L"Синхр. сверт.", L"Min.-Sync", L"Sinc. min.", L"Min. koppelen", L"Synch. min.", L"Min. eşitle"));
	m_savemp3.SetWindowText(LL14(L"途中保存", L"Resume save", L"Reprise", L"Ripresa", L"Reanudar", L"위치저장", L"续播保存", L"حفظ الموضع", L"Позиция", L"Position", L"Retomar", L"Hervatten", L"Wznowienie", L"Konum kaydet"));
	m_saveds.SetWindowText(LL14(L"DShow途中保存", L"DShow resume", L"DShow reprise", L"DShow ripresa", L"DShow reanudar", L"DShow 위치저장", L"DShow续播", L"حفظ موضع DShow", L"DShow позиция", L"DShow Position", L"DShow retomar", L"DShow hervat", L"DShow wznow", L"DShow sürdür"));
	m_savewav.SetWindowText(LL14(L"WAVファイルへ保存", L"Save to WAV file", L"Enregistrer en WAV", L"Salva come WAV", L"Guardar como WAV", L"WAV 파일로 저장", L"保存到WAV文件", L"حفظ كـ WAV", L"Сохранить в WAV", L"Als WAV speichern", L"Salvar como WAV", L"Opslaan als WAV", L"Zapisz jako WAV", L"WAV olarak kaydet"));
	m_micmix.SetWindowText(LL14(L"マイクミックス", L"Mic mix", L"Mix micro", L"Mix microfono", L"Mezcla micro", L"마이크 믹스", L"麦克风混音", L"مزج الميكروفون", L"Микс микрофона", L"Mikrofon-Mix", L"Mix microfone", L"Mic-mix", L"Mix mikrofonu", L"Mikrofon karışımı"));
	if (m_vcApply.GetSafeHwnd())
		m_vcApply.SetWindowText(LL14(L"VC", L"VC", L"VC", L"VC", L"VC", L"VC", L"VC", L"VC", L"VC", L"VC", L"VC", L"VC", L"VC", L"VC"));
	if (m_vcOpen.GetSafeHwnd())
		m_vcOpen.SetWindowText(LL14(L"VC…", L"VC…", L"VC…", L"VC…", L"VC…", L"VC…", L"VC…", L"VC…", L"VC…", L"VC…", L"VC…", L"VC…", L"VC…", L"VC…"));
	m_miclevL.SetWindowText(LL14(L"マイク", L"Mic", L"Micro", L"Micro", L"Micro", L"마이크", L"麦克风", L"ميكروفون", L"Микрофон", L"Mikrofon", L"Microfone", L"Microfoon", L"Mikrofon", L"Mikrofon"));
	AudioMicDevFillCombo(m_micdev);
	AudioLoopDevFillCombo(m_loopdev);
	if (m_micdevRefresh.GetSafeHwnd())
		AudioDevApplyRescanButton(&m_micdevRefresh);
	if (m_loopdevRefresh.GetSafeHwnd())
		AudioDevApplyRescanButton(&m_loopdevRefresh);
	m_record.SetWindowText(LL14(L"録音", L"Record", L"Enreg.", L"Registra", L"Grabar", L"녹음", L"录音", L"تسجيل", L"Запись", L"Aufnahme", L"Gravar", L"Opnemen", L"Nagraj", L"Kaydet"));
	m_capture.SetWindowText(LL14(L"キャプチャ", L"Capture", L"Capture", L"Cattura", L"Captura", L"캡처", L"捕获", L"التقاط", L"Захват", L"Aufnahme", L"Captura", L"Opname", L"Przechwyt", L"Yakala"));
	m_saveparam.SetWindowText(LL14(L"曲ごとに設定保存", L"Save per-song", L"Réglages/morceau", L"Impost. per brano", L"Ajustes por pista", L"곡별 설정 저장", L"逐曲保存设置", L"حفظ لكل أغنية", L"Настройки на трек", L"Pro Titel speichern", L"Config. por faixa", L"Per nummer opslaan", L"Ustaw. na utwor", L"Parça başına kaydet"));
	m_resetdata.SetWindowText(LL14(L"保存をリセット", L"Reset saved", L"Réinitialiser", L"Reimposta salvati", L"Restablecer", L"저장 초기화", L"重置已存", L"إعادة تعيين", L"Сброс сохран.", L"Zurücksetzen", L"Redefinir", L"Reset opgeslagen", L"Resetuj zapis", L"Kayıtı sıfırla"));
	m_kaisuuL.SetWindowText(LL14(L"ループ回数", L"Loop count", L"Nombre de boucles", L"Conteggio loop", L"Cuenta de bucle", L"루프 횟수", L"循环次数", L"عدد الحلقات", L"Количество повторов", L"Schleifenzähler", L"Contagem de loop", L"Loopaantal", L"Liczba petli", L"Döngü sayisi"));
	{
		CString ks;
		if (savedata.loopKaisuu <= 0)
			ks.Empty();
		else
			ks.Format(_T("%I64d"), savedata.loopKaisuu);
		m_kaisuu.SetWindowText(ks);
	}
	m_grpInfo.SetWindowText(LL14(L"情報", L"Info", L"Info", L"Info", L"Info", L"정보", L"信息", L"معلومات", L"Инфо", L"Info", L"Info", L"Info", L"Info", L"Bilgi"));
	m_grpSnd.SetWindowText(LL14(L"サウンド調整", L"Sound", L"Son", L"Audio", L"Sonido", L"사운드", L"声音", L"الصوت", L"Звук", L"Sound", L"Som", L"Geluid", L"Dźwięk", L"Ses"));
	m_grpPl.SetWindowText(LL14(L"プレイリスト", L"Playlist", L"Liste", L"Playlist", L"Lista", L"재생목록", L"播放列表", L"قائمة", L"Плейлист", L"Playlist", L"Lista", L"Playlist", L"Lista", L"Liste"));
	// グループ枠は最背面 + WS_CLIPSIBLINGS で、内側のコントロールを塗り潰さない
	m_grpInfo.ModifyStyle(0, WS_CLIPSIBLINGS);
	m_grpSnd.ModifyStyle(0, WS_CLIPSIBLINGS);
	m_grpPl.ModifyStyle(0, WS_CLIPSIBLINGS);
	// 一番上=線+矢印 / 上=山形1つ / 下=山形1つ / 一番下=線+矢印。検索上/下は1段移動の山形のまま
	m_lsup.SetIcon(CCC_LoadSharedIcon(IDI_CTL_CHEVTOP), NULL);    m_lsup.SetFlat(TRUE);
	m_up.SetIcon(CCC_LoadSharedIcon(IDI_CTL_CHEVUP), NULL);       m_up.SetFlat(TRUE);
	m_down.SetIcon(CCC_LoadSharedIcon(IDI_CTL_CHEVDOWN), NULL);   m_down.SetFlat(TRUE);
	m_lsdown.SetIcon(CCC_LoadSharedIcon(IDI_CTL_CHEVBOTTOM), NULL); m_lsdown.SetFlat(TRUE);
	m_findup.SetIcon(CCC_LoadSharedIcon(IDI_CTL_CHEVUP), NULL); m_findup.SetFlat(TRUE);
	m_finddown.SetIcon(CCC_LoadSharedIcon(IDI_CTL_CHEVDOWN), NULL); m_finddown.SetFlat(TRUE);

	// サウンド調整スライダー(og の各スライダーと同じ範囲に合わせる)
	// 位置は savedata から。未設定の 0 のまま timer が走ると、本体側の復元値を上書きして保存まで戻る。
	m_dsvol.SetRange(-498, 1);
	{
		int ds = savedata.dsvol;
		if (ds == 0 || ds > 1 || ds < -498) ds = 1;
		m_dsvol.SetPos(ds);
	}
	m_kvol.SetRange(100, 900);
	{
		int kv = savedata.kakuVol;
		if (kv < 100 || kv > 900) kv = 100;
		m_kvol.SetPos(kv);
	}
	m_tempo.SetRange(0, 400);   m_tempo.SetMode(1);
	{
		int tp = savedata.tempoPos;
		if (tp < 0 || tp > 400) tp = 200;
		m_tempo.SetPos(tp);
	}
	m_pitch.SetRange(0, 400);   m_pitch.SetMode(1);
	{
		int pp = savedata.pitchPos;
		if (pp < 0 || pp > 400) pp = 200;
		m_pitch.SetPos(pp);
	}

	// シークスライダーに選択範囲(緑)を有効化。リソースでは付いていないため
	// ここで付与しないと MirrorSeekVol の SetSelection(ループ範囲/緑追随)が描画されない。
	m_seek.ModifyStyle(0, TBS_ENABLESELRANGE);
	m_seek.SetSelectionLocked(savedata.mpSeekLoopUnlock ? FALSE : TRUE);
	m_seek.SetAB(m_abApos, m_abBpos);

	// 少し可愛い系の配色
	m_prev.SetGradation(RGB(215, 235, 255), RGB(165, 205, 245), 0, TRUE);
	m_play.SetGradation(RGB(200, 240, 200), RGB(140, 210, 150), 0, TRUE);
	m_pause.SetGradation(RGB(255, 240, 200), RGB(255, 210, 140), 0, TRUE);
	m_stop.SetGradation(RGB(255, 215, 220), RGB(255, 170, 185), 0, TRUE);
	m_next.SetGradation(RGB(215, 235, 255), RGB(165, 205, 245), 0, TRUE);
	m_eq.SetGradation(RGB(230, 220, 255), RGB(200, 185, 250), 0, TRUE);
	m_piano.SetGradation(RGB(230, 220, 255), RGB(200, 185, 250), 0, TRUE);
	if (m_analyzer.GetSafeHwnd())
		m_analyzer.SetGradation(RGB(230, 220, 255), RGB(200, 185, 250), 0, TRUE);
	if (m_pro.GetSafeHwnd())
		m_pro.SetGradation(RGB(230, 220, 255), RGB(200, 185, 250), 0, TRUE);
	m_switch.SetGradation(RGB(225, 210, 255), RGB(190, 170, 255), 0, TRUE);
	m_settings.SetGradation(RGB(255, 235, 205), RGB(255, 205, 150), 0, TRUE);
	m_plrename.SetGradation(RGB(220, 240, 255), RGB(180, 215, 250), 0, TRUE);
	m_pldelete.SetGradation(RGB(255, 220, 225), RGB(255, 180, 190), 0, TRUE);
	m_itemdel.SetGradation(RGB(255, 220, 225), RGB(255, 180, 190), 0, TRUE);
	m_m3uExport.SetGradation(RGB(220, 240, 255), RGB(180, 215, 250), 0, TRUE);
	m_m3uImport.SetGradation(RGB(220, 240, 255), RGB(180, 215, 250), 0, TRUE);
	MpMakePushToggle(&m_supe);
	MpMakePushToggle(&m_st);
	MpMakePushToggle(&m_eq);
	MpMakePushToggle(&m_piano);
	if (m_analyzer.GetSafeHwnd())
		MpMakePushToggle(&m_analyzer);
	if (m_prompt.GetSafeHwnd())
		MpMakePushToggle(&m_prompt);
	if (m_cmdroll.GetSafeHwnd())
		MpMakePushToggle(&m_cmdroll);
	MpSetPushToggle(m_supe, FALSE, RGB(140, 220, 160), RGB(80, 180, 110), RGB(215, 240, 220), RGB(175, 215, 190));
	MpSetPushToggle(m_st, FALSE, RGB(160, 200, 255), RGB(100, 150, 230), RGB(215, 230, 255), RGB(175, 200, 245));
	MpSetPushToggle(m_eq, FALSE, RGB(200, 170, 255), RGB(160, 120, 240), RGB(230, 220, 255), RGB(200, 185, 250));
	MpSetPushToggle(m_piano, FALSE, RGB(200, 170, 255), RGB(160, 120, 240), RGB(230, 220, 255), RGB(200, 185, 250));
	if (m_analyzer.GetSafeHwnd())
		MpSetPushToggle(m_analyzer, FALSE, RGB(200, 170, 255), RGB(160, 120, 240), RGB(230, 220, 255), RGB(200, 185, 250));
	if (m_prompt.GetSafeHwnd())
		MpSetPushToggle(m_prompt, FALSE, RGB(255, 180, 210), RGB(255, 120, 170), RGB(255, 225, 245), RGB(255, 180, 210));
	if (m_cmdroll.GetSafeHwnd())
		MpSetPushToggle(m_cmdroll, FALSE, RGB(200, 170, 255), RGB(160, 120, 240), RGB(230, 220, 255), RGB(200, 185, 250));
	CCustomControlUtility::SetControlBackgroundColor(&m_plsel, COLOR_COMBO_BG);
	if (m_endMode.GetSafeHwnd()) {
		PlaylistEndModeFillCombo(m_endMode);
		CCustomControlUtility::SetControlBackgroundColor(&m_endMode, COLOR_COMBO_BG);
	}
	if (m_random.GetSafeHwnd())
		m_random.SetCheck(savedata.mpListRandom ? BST_CHECKED : BST_UNCHECKED);
	// タイトルに淡いドロップシャドウで可愛く強調
	m_title.SetDropShadow(RGB(255, 220, 235), 0, 1, 0, TRUE);

	// リスト列(プレイリストと同じ並び)
	DWORD ex = m_list.GetExtendedStyle();
	ex |= LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES | LVS_EX_INFOTIP;
	m_list.SetExtendedStyle(ex);
	// Create 失敗後の Add は ENSURE→CInvalidArgException（「引数が正しくありません」）
	if (il.m_hImageList)
		il.DeleteImageList();
	// 行高は ♪ 相当(16px@96dpi)。ジャケ描画も同サイズに揃える。
	// 24*hD2 を ImageList に使うと高 DPI で行が間延びし、見える曲が半分近くになる。
	const int jakPx = max(16, (int)(16 * hD2 + 0.5f));
	if (il.Create(jakPx, jakPx, ILC_COLOR32 | ILC_MASK, 0, 1)) {
		HICON h1 = AfxGetApp()->LoadIcon(IDI_ICON1);
		HICON h2 = AfxGetApp()->LoadIcon(IDI_ICON2);
		HICON h3 = AfxGetApp()->LoadIcon(IDI_ICON3);
		if (h1) il.Add(h1);
		if (h2) il.Add(h2);
		if (h3) il.Add(h3);
		m_list.SetImageList(&il, LVSIL_SMALL);
	}
	m_list.m_mpJacketPx = jakPx;
	m_list.m_mpJacketGet = MpJacketGetCb;
	m_list.m_mpJacketCtx = this;
	m_list.m_mpNoteIconGet = MpNoteIconGetCb;
	m_list.m_mpRowMissGet = MpRowMissGetCb;
	m_list.m_bCol1IsRating = true;
	m_list.InsertColumn(0, LL14(L"名前", L"Name", L"Nom", L"Nome", L"Nombre", L"이름", L"名称", L"الاسم", L"Имя", L"Name", L"Nome", L"Naam", L"Nazwa", L"Ad"), LVCFMT_LEFT, (int)(220 * hD2));
	// 列1はレーティング(クリックで0〜5)。曲ごと保存[SAV] / 歌詞[LRC] / ch[MONO|LR|2.1…]は名前列先頭の印。
	m_list.InsertColumn(1, LL14(L"評価", L"Rate", L"Note", L"Voto", L"Nota", L"평점", L"评分", L"تقييم", L"Оценка", L"Bew.", L"Nota", L"Cijfer", L"Ocena", L"Puan"), LVCFMT_CENTER, (int)(42 * hD2));
	m_list.InsertColumn(2, LL14(L"ゲーム", L"Game", L"Jeu", L"Gioco", L"Juego", L"게임", L"游戏", L"لعبة", L"Игра", L"Spiel", L"Jogo", L"Spel", L"Gra", L"Oyun"), LVCFMT_LEFT, (int)(60 * hD2));
	m_list.InsertColumn(3, LL14(L"時間", L"Time", L"Durée", L"Durata", L"Duracion", L"시간", L"时间", L"الوقت", L"Время", L"Zeit", L"Duração", L"Tijd", L"Czas", L"Sure"), LVCFMT_RIGHT, (int)(72 * hD2));
	m_list.InsertColumn(4, LL14(L"アーティスト", L"Artist", L"Artiste", L"Artista", L"Artista", L"아티스트", L"艺术家", L"الفنان", L"Исполнитель", L"Kunstler", L"Artista", L"Artiest", L"Artysta", L"Sanatçı"), LVCFMT_LEFT, (int)(160 * hD2));
	m_list.InsertColumn(5, LL14(L"アルバム/コメント", L"Album/Comment", L"Album/Comm.", L"Album/Comm.", L"Album/Com.", L"앨범/댓글", L"专辑/注释", L"الألبوم/تعليق", L"Альбом/Комм.", L"Album/Komm.", L"Album/Coment.", L"Album/Opm.", L"Album/Komentarz", L"Album/Yorum"), LVCFMT_LEFT, (int)(160 * hD2));

	// メディアプレイヤー側リストも pl->pc を参照してツールチップに保存パラメータを付記
	if (pl) m_list.pc = pl->pc;
	m_list.m_bSongParamTip = true;
	// リスト／空案内／UIPI をまとめて武装（キャプション後にも再武装する）
	MpArmAllFileDrops(this);

	// 保存済みの列幅を復元(0=未設定なら上で設定した既定値のまま)
	// mpcol の意味スロットは ★挿入前と同じ: [0]=名前 [1]=ゲーム [2]=時間 [3]=アーティスト [4]=未使用
	// ★列は狭固定のため永続化しない。最終列(5=アルバム)は FitPlaylistLastColumn で右端フィット。
	savedata.mpcol[4] = 0;
	if (savedata.mpcol[0] > 0) {
		int w = savedata.mpcol[0];
		if (w > (int)(2000 * hD2)) w = (int)(2000 * hD2);
		m_list.SetColumnWidth(0, w); // 名前
	}
	if (savedata.mpcol[1] > 0) {
		int w = savedata.mpcol[1];
		if (w > (int)(2000 * hD2)) w = (int)(2000 * hD2);
		m_list.SetColumnWidth(2, w); // ゲーム
	}
	if (savedata.mpcol[2] > 0) {
		int w = savedata.mpcol[2];
		if (w > (int)(2000 * hD2)) w = (int)(2000 * hD2);
		if (w < (int)(72 * hD2))
			w = (int)(72 * hD2);   // 「取得不能」等が切れない最小幅
		m_list.SetColumnWidth(3, w); // 時間
	}
	if (savedata.mpcol[3] > 0) {
		int w = savedata.mpcol[3];
		if (w > (int)(2000 * hD2)) w = (int)(2000 * hD2);
		m_list.SetColumnWidth(4, w); // アーティスト
	}
	FitPlaylistLastColumn();
	// 列ドラッグ中も幅をライブ反映(HDN_TRACK + ヘッダー幅ポーリング)
	if (CHeaderCtrl* pHdr = m_list.GetHeaderCtrl()) {
		pHdr->ModifyStyle(0, HDS_FULLDRAG);
		pHdr->ModifyStyle(HDS_DRAGDROP, 0); // 列並べ替え中は幅追随不要
	}
	if (::IsWindow(m_list.GetSafeHwnd()))
		SetWindowSubclass(m_list.GetSafeHwnd(), ListHeaderNotifySubclassProc, kMpListHdrSubclassId, (DWORD_PTR)this);

	// フォント(.dat ずれで顔名が壊れていると CreateFont が失敗し得るため LF_FACESIZE に収める)
	TCHAR faceSafe[LF_FACESIZE];
	{
		LPCTSTR src = _tcslen(savedata.font2) ? savedata.font2
			: (_tcslen(savedata.font1) ? savedata.font1 : _T("メイリオ"));
		bool bad = false;
		for (LPCTSTR p = src; *p; ++p) {
			if ((unsigned short)*p < 0x20) { bad = true; break; }
		}
		if (bad || _tcslen(src) == 0 || _tcslen(src) >= LF_FACESIZE)
			src = _T("メイリオ");
		_tcsncpy_s(faceSafe, src, _TRUNCATE);
		auto makeFont = [&](CFont& f, int px, int weight) {
			if (f.GetSafeHandle()) f.DeleteObject();
			const int h = max(8, (int)(px * hD2 + 0.5f));
			if (!f.CreateFont(-h, 0, 0, 0, weight, 0, 0, 0, SHIFTJIS_CHARSET,
				OUT_TT_PRECIS, CLIP_CHARACTER_PRECIS, CLEARTYPE_QUALITY,
				DEFAULT_PITCH | FF_SWISS, faceSafe))
			{
				f.CreateFont(-h, 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET,
					OUT_TT_PRECIS, CLIP_CHARACTER_PRECIS, CLEARTYPE_QUALITY,
					DEFAULT_PITCH | FF_SWISS, _T("Segoe UI"));
			}
		};
		makeFont(m_fontTitle, 20, FW_BOLD);
		makeFont(m_fontInfo, 13, FW_NORMAL);
		// 技術行(OS/ビット/RG/アップスケール)は長いので一段小さくして横スクロールを抑える
		makeFont(m_fontTech, 10, FW_NORMAL);
		// リスト・連続/ループ/回数/下部チェックは同一サイズ(拡大・縮小描画で差が出ないよう)
		makeFont(m_fontList, 12, FW_NORMAL);
		makeFont(m_fontChk, 12, FW_NORMAL);
	}
	m_tip.SetFont(&m_fontChk, FALSE);
	m_mini.SetFont(&m_fontChk, FALSE);
	m_savemp3.SetFont(&m_fontChk, FALSE);
	m_saveds.SetFont(&m_fontChk, FALSE);
	m_savewav.SetFont(&m_fontChk, FALSE);
	m_saveparam.SetFont(&m_fontChk, FALSE);
	m_renzoku.SetFont(&m_fontChk, FALSE);
	m_loop.SetFont(&m_fontChk, FALSE);
	m_random.SetFont(&m_fontChk, FALSE);
	if (m_seekLock.GetSafeHwnd())
		m_seekLock.SetFont(&m_fontChk, FALSE);
	m_kaisuuL.SetFont(&m_fontChk, FALSE);
	// PreferWideMode は縦に引き伸ばして「ループ回数」だけ巨大化するので使わない。
	// 行高さいっぱいへの拡大も同じ理由で止める（連続再生などと同じ字の高さ）。
	m_kaisuuL.SetPreferWideMode(FALSE);
	m_kaisuuL.SetKeepFontHeight(TRUE);
	m_kaisuu.SetFont(&m_fontChk, FALSE);
	// 「秒」も同じ静的ラベルなので、行高さへ伸ばさず回数ラベルと揃える
	if (m_xfadeL.GetSafeHwnd()) {
		m_xfadeL.SetFont(&m_fontChk, FALSE);
		m_xfadeL.SetKeepFontHeight(TRUE);
		m_xfadeL.SetPreferWideMode(FALSE);
	}
	if (m_toolsToggle.GetSafeHwnd())
		m_toolsToggle.SetFont(&m_fontChk, FALSE);
	if (m_plrename.GetSafeHwnd())
		m_plrename.SetFont(&m_fontChk, FALSE);
	if (m_endMode.GetSafeHwnd())
		m_endMode.SetFont(&m_fontChk, FALSE);
	// Create() 動的ボタンはダイアログフォントを継がない → システム既定になり見た目がずれる
	if (m_sortName.GetSafeHwnd()) m_sortName.SetFont(&m_fontChk, FALSE);
	if (m_sortArt.GetSafeHwnd()) m_sortArt.SetFont(&m_fontChk, FALSE);
	if (m_sortAlb.GetSafeHwnd()) m_sortAlb.SetFont(&m_fontChk, FALSE);
	if (m_sortTime.GetSafeHwnd()) m_sortTime.SetFont(&m_fontChk, FALSE);
	if (m_addFolder.GetSafeHwnd()) m_addFolder.SetFont(&m_fontChk, FALSE);
	if (m_editSelAll.GetSafeHwnd()) m_editSelAll.SetFont(&m_fontChk, FALSE);
	if (m_editCopy.GetSafeHwnd()) m_editCopy.SetFont(&m_fontChk, FALSE);
	if (m_editCut.GetSafeHwnd()) m_editCut.SetFont(&m_fontChk, FALSE);
	if (m_editPaste.GetSafeHwnd()) m_editPaste.SetFont(&m_fontChk, FALSE);
	if (m_editUndo.GetSafeHwnd()) m_editUndo.SetFont(&m_fontChk, FALSE);
	if (m_editRedo.GetSafeHwnd()) m_editRedo.SetFont(&m_fontChk, FALSE);
	if (m_libToggle.GetSafeHwnd()) m_libToggle.SetFont(&m_fontChk, FALSE);
	if (m_histToggle.GetSafeHwnd()) m_histToggle.SetFont(&m_fontChk, FALSE);
	if (m_tempToggle.GetSafeHwnd()) m_tempToggle.SetFont(&m_fontChk, FALSE);
	if (m_botDj.GetSafeHwnd()) m_botDj.SetFont(&m_fontChk, FALSE);
	if (m_botTag.GetSafeHwnd()) m_botTag.SetFont(&m_fontChk, FALSE);
	if (m_botBpm.GetSafeHwnd()) m_botBpm.SetFont(&m_fontChk, FALSE);
	if (m_botSleep.GetSafeHwnd()) m_botSleep.SetFont(&m_fontChk, FALSE);
	if (m_botMirror.GetSafeHwnd()) m_botMirror.SetFont(&m_fontChk, FALSE);
	if (m_botSsViz.GetSafeHwnd()) m_botSsViz.SetFont(&m_fontChk, FALSE);
	if (m_botAlarm.GetSafeHwnd()) m_botAlarm.SetFont(&m_fontChk, FALSE);
	if (m_botRemote.GetSafeHwnd()) m_botRemote.SetFont(&m_fontChk, FALSE);
	if (m_botVst.GetSafeHwnd()) m_botVst.SetFont(&m_fontChk, FALSE);
	if (m_botMidi.GetSafeHwnd()) m_botMidi.SetFont(&m_fontChk, FALSE);
	if (m_botFm.GetSafeHwnd()) m_botFm.SetFont(&m_fontChk, FALSE);
	if (m_botCd.GetSafeHwnd()) m_botCd.SetFont(&m_fontChk, FALSE);
	if (m_botOmake.GetSafeHwnd()) m_botOmake.SetFont(&m_fontChk, FALSE);
	if (m_botShortCfg.GetSafeHwnd()) m_botShortCfg.SetFont(&m_fontChk, FALSE);
	if (m_botRairaX.GetSafeHwnd()) m_botRairaX.SetFont(&m_fontChk, FALSE);
	if (m_botSasami.GetSafeHwnd()) m_botSasami.SetFont(&m_fontChk, FALSE);
	if (m_botSet.GetSafeHwnd()) m_botSet.SetFont(&m_fontChk, FALSE);
	if (m_botFolder.GetSafeHwnd()) m_botFolder.SetFont(&m_fontChk, FALSE);
	if (m_botLrc.GetSafeHwnd()) m_botLrc.SetFont(&m_fontChk, FALSE);
	if (m_botEq.GetSafeHwnd()) m_botEq.SetFont(&m_fontChk, FALSE);
	if (m_abA.GetSafeHwnd()) m_abA.SetFont(&m_fontChk, FALSE);
	if (m_abB.GetSafeHwnd()) m_abB.SetFont(&m_fontChk, FALSE);
	if (m_abClr.GetSafeHwnd()) m_abClr.SetFont(&m_fontChk, FALSE);
	if (m_lrcExpand.GetSafeHwnd()) m_lrcExpand.SetFont(&m_fontChk, FALSE);
	if (m_deskLrc.GetSafeHwnd()) m_deskLrc.SetFont(&m_fontChk, FALSE);
	if (m_cheatBtn.GetSafeHwnd()) m_cheatBtn.SetFont(&m_fontChk, FALSE);
	if (m_libAddRoot.GetSafeHwnd()) m_libAddRoot.SetFont(&m_fontChk, FALSE);
	if (m_libAddPl.GetSafeHwnd()) m_libAddPl.SetFont(&m_fontChk, FALSE);
	if (m_emptyFolder.GetSafeHwnd()) m_emptyFolder.SetFont(&m_fontChk, FALSE);
	if (m_emptyM3u.GetSafeHwnd()) m_emptyM3u.SetFont(&m_fontChk, FALSE);
	if (m_findFilter.GetSafeHwnd()) m_findFilter.SetFont(&m_fontChk, FALSE);
	if (m_findRegex.GetSafeHwnd()) m_findRegex.SetFont(&m_fontChk, FALSE);
	// タイトル/アーティスト/アルバムはバナーGDIに表示されるのでスタティックは隠す(縦幅節約)
	m_title.ShowWindow(SW_HIDE);
	m_artist.ShowWindow(SW_HIDE);
	m_album.ShowWindow(SW_HIDE);
	m_lrc.SetFont(&m_fontInfo, FALSE);
	m_lrc2.SetFont(&m_fontInfo, FALSE);
	m_lrc3.SetFont(&m_fontInfo, FALSE);
	m_lrc4.SetFont(&m_fontInfo, FALSE);
	m_lrc5.SetFont(&m_fontInfo, FALSE);
	m_dsvolL.SetFont(&m_fontInfo, FALSE);
	m_kvolL.SetFont(&m_fontInfo, FALSE);
	m_tempoL.SetFont(&m_fontInfo, FALSE);
	m_pitchL.SetFont(&m_fontInfo, FALSE);
	// テンポ/ピッチ%はクリックで100%。SS_NOTIFY が無いと STN_CLICKED もツールチップも届かない。
	if (m_tempoL.GetSafeHwnd()) m_tempoL.ModifyStyle(0, SS_NOTIFY);
	if (m_pitchL.GetSafeHwnd()) m_pitchL.ModifyStyle(0, SS_NOTIFY);
	m_vollabel.SetFont(&m_fontInfo, FALSE);
	m_volval.SetFont(&m_fontInfo, FALSE);
	m_time.SetFont(&m_fontInfo, FALSE);
	m_list.SetFont(&m_fontList, FALSE);
	// ツールチップは SyncFromMain が m_tip を確定した後に ApplyListTooltipState で設定

	// タイトルは可愛くピンク強調
	m_title.SetGradation(RGB(255, 105, 180), RGB(150, 60, 160), 0, TRUE);

	m_vol.SetRange(0, 100);
	m_vol.SetPos(100);
	if (m_miclev.GetSafeHwnd()) {
		m_miclev.SetRange(0, 200);
		int lv = savedata.mic_mix_level;
		if (lv < 0) lv = 0;
		if (lv > 200) lv = 200;
		m_miclev.SetPos(lv);
	}
	if (m_micmix.GetSafeHwnd())
		m_micmix.SetCheck(savedata.mic_mix ? BST_CHECKED : BST_UNCHECKED);
	if (m_vcApply.GetSafeHwnd())
		m_vcApply.SetCheck(savedata.vc_mic_apply ? BST_CHECKED : BST_UNCHECKED);
	if (m_micmix.GetSafeHwnd()) m_micmix.SetFont(&m_fontChk, FALSE);
	if (m_vcApply.GetSafeHwnd()) m_vcApply.SetFont(&m_fontChk, FALSE);
	if (m_miclevL.GetSafeHwnd()) {
		m_miclevL.SetFont(&m_fontChk, FALSE);
		m_miclevL.SetKeepFontHeight(TRUE);
		m_miclevL.SetPreferWideMode(FALSE);
	}
	auto keepInfoLabel = [](CCustomStatic& s) {
		if (!s.GetSafeHwnd()) return;
		s.SetKeepFontHeight(TRUE);
		s.SetPreferWideMode(FALSE);
	};
	keepInfoLabel(m_dsvolL);
	keepInfoLabel(m_kvolL);
	keepInfoLabel(m_tempoL);
	keepInfoLabel(m_pitchL);
	keepInfoLabel(m_vollabel);
	keepInfoLabel(m_volval);
	keepInfoLabel(m_time);
	keepInfoLabel(m_lrc);
	keepInfoLabel(m_lrc2);
	keepInfoLabel(m_lrc3);
	keepInfoLabel(m_lrc4);
	keepInfoLabel(m_lrc5);
	keepInfoLabel(m_lrcBadge);
	keepInfoLabel(m_title);
	keepInfoLabel(m_artist);
	keepInfoLabel(m_album);
	keepInfoLabel(m_os);
	keepInfoLabel(m_cpu);
	keepInfoLabel(m_os3);
	keepInfoLabel(m_tempHint);
	if (m_os.GetSafeHwnd()) m_os.SetFont(&m_fontTech, FALSE);
	if (m_cpu.GetSafeHwnd()) m_cpu.SetFont(&m_fontTech, FALSE);
	if (m_os3.GetSafeHwnd()) m_os3.SetFont(&m_fontTech, FALSE);
	// マイクミックスONなら起動時からキャプチャ（メーター確認用）。OFFなら止める。
	if (og && ::IsWindow(og->GetSafeHwnd())) {
		if (og->m_micmix.GetSafeHwnd())
			og->m_micmix.SetCheck(savedata.mic_mix ? BST_CHECKED : BST_UNCHECKED);
		og->OnMicMixCheck();
	}

	// 初期座標: 保存座標があればそれ、なければファルコム画面の位置・プレイリストの大きさ
	{
		int x = savedata.mpx, y = savedata.mpy, w = savedata.mpw, h = savedata.mph;
		if (!savedata.mpHasPos || w < 100 || h < 100 || w > 10000 || h > 10000) {
			RECT ro = { 0,0,0,0 };
			if (og && ::IsWindow(og->GetSafeHwnd()))
				og->GetWindowRect(&ro);
			x = (ro.left != 0 || ro.right != 0) ? ro.left : 100;
			y = (ro.top != 0 || ro.bottom != 0) ? ro.top : 100;
			w = (int)(580 * hD2);
			h = (int)(620 * hD2);
			if (pl && ::IsWindow(pl->GetSafeHwnd())) {
				RECT rp; pl->GetWindowRect(&rp);
				int pw = rp.right - rp.left, ph = rp.bottom - rp.top;
				if (pw > 200) w = pw;
				if (ph > 200) h = ph + (int)(360 * hD2); // プレイリスト分+情報/操作部
			}
		}
		// 最小サイズを下回らないようにクランプ(レイアウト崩れ防止)
		if (w < (int)(620 * hD2)) w = (int)(620 * hD2);
		if (h < (int)(560 * hD2)) h = (int)(560 * hD2);
		// どのモニタにも無ければ最近傍へ。サブモニタ上の x<0/y<0 は許可。
		CCC_ClampWindowPos(x, y, w, h);
		MoveWindow(x, y, w, h);
	}

	m_find.SetFont(&m_fontList, FALSE);

	DoLayout();
	CCC_GroupBoxesBack(GetSafeHwnd());   // 区分け枠を最背面へ(兄弟コントロールを覆わない)
	ReloadPlaylistCombo();
	// 起動時 Temp ON: 通常 Load 済みの pl を一時モードへ(空・非保存)
	if (savedata.mpTempOpen && pl && ::IsWindow(pl->GetSafeHwnd()) && !pl->m_tempMode) {
		pl->Save();
		if (pl->pc) { free(pl->pc); pl->pc = NULL; }
		pl->playcnt = 0;
		pl->pnt = -1;
		pl->pnt1 = -1;
		plcnt = -1;
		pl->pc = (playlistdata0*)malloc(sizeof(playlistdata0));
		if (pl->m_lc.GetSafeHwnd())
			pl->m_lc.SetItemCount(0);
		pl->m_tempMode = 1;
		m_queueN = 0;
	}
	if (savedata.mpTempOpen) {
		if (m_grpPl.GetSafeHwnd())
			m_grpPl.SetWindowText(LL14(L"一時プレイリスト", L"Temporary playlist", L"Liste temporaire", L"Playlist temporanea", L"Lista temporal", L"임시 재생목록", L"临时播放列表", L"قائمة مؤقتة", L"Временный плейлист", L"Temporaere Playlist", L"Lista temporaria", L"Tijdelijke playlist", L"Lista tymczasowa", L"Gecici liste"));
		if (m_plsel.GetSafeHwnd()) m_plsel.EnableWindow(FALSE);
		if (m_plrename.GetSafeHwnd()) m_plrename.EnableWindow(FALSE);
		if (m_pldelete.GetSafeHwnd()) m_pldelete.EnableWindow(FALSE);
	}
	RefreshList(TRUE);
	MpArmAllFileDrops(this);
	// SyncFromMain / Timer の GetCheck 前に立てる。これより前の WM_SIZE は抑止のまま。
	m_uiReady = true;
	SyncFromMain();
	ApplyListTooltipState(); // 行詳細 ON/OFF とリスト・バルーン切替を初期確定
	// 80個超のツールチップ登録は初回表示直後の PostMessage で実行（初回表示を最速化）
	PostMessage(WM_MP_DEFERRED_INIT, 0, 0);
	// 非表示中の RefreshAeroMode は EnterMediaPlayerMode() 側の ShowWindow 直後に1回まとめて実施する

	// 描画タイマーは og のスレッド基準(16ms=60fps)に合わせて固定する。
	// 実際のスペアナ等の更新頻度は og 側が savedata.ms2 で律速しており(ms2カウンタ)、
	// mp はそれを 60fps で Blit して pending を解除するだけ。ここで savedata.ms2 を
	// そのまま間隔に使うと描画全体がその間隔まで律速され遅くなる(=不具合の原因)。
	m_lastMs2 = 16;
	SetTimer(1, 250, NULL);          // 低速: テキスト/リスト/コンボ/チェックの同期
	SetTimer(2, 100, NULL);          // 安全網: 取りこぼし時のみバナー再描画(通常はtimerpが駆動)
	SetTimer(3, 33, NULL);           // 高速: シーク(playb追従)/時間/音量のミラー
	SetTimer(8, 60, NULL);           // ミニジャケ: 未解決時60ms、温いと500msに間引き
	if (savedata.mpSleepMin > 0) {
		SetTimer(9, (UINT)savedata.mpSleepMin * 60 * 1000, NULL);
		m_sleepEndTick = GetTickCount64() + (ULONGLONG)savedata.mpSleepMin * 60ULL * 1000ULL;
	}
	s_mpJakTimerMs = 60;
#if CCUSTOM_AERO_SUPPORT
	if (savedata.aero == 1)
		SetTimer(4, 250, NULL);  // 遅延でアクリル再適用(ウィンドウ合成確定後)。一回で止める。
#endif
	// 起動直後はリスト項目を不可視時に設定したためスクロールバーが未実現。
	// 表示確定後にリストの非クライアント(枠/スクロールバー)を再描画して確実に表示
	// (アクリル時は OpaqueFixer の WM_NCPAINT で不透明化される)。一回限り。
	SetTimer(6, 120, NULL);
	MpRemoteEnsureRunning(m_hWnd);
	MpAlarmEnsureTimer(this);
	if (savedata.mpMirrorOut)
		MpMirrorOnFormatReady();
	if (savedata.deskLrcOn)
		OpenDesktopLyricsModeless(this);
	UpdateDeskLrcBtnChrome();
	return TRUE;
	}
	catch (CException* e)
	{
		// 診断: 実行フォルダに残す(次回から原因切り分け用)
		{
			TCHAR msg[512] = {};
			e->GetErrorMessage(msg, _countof(msg) - 1);
			CStdioFile f;
			if (f.Open(_T("mp_init_exception.log"),
				CFile::modeCreate | CFile::modeWrite | CFile::typeText))
			{
				CString line;
				line.Format(_T("CMediaPlayerDlg::OnInitDialog caught %hs: %s\n"),
					e->GetRuntimeClass()->m_lpszClassName, msg);
				f.WriteString(line);
				f.Close();
			}
		}
		e->Delete();
		return TRUE;
	}
}

LRESULT CMediaPlayerDlg::OnMpDeferredInit(WPARAM, LPARAM)
{
	InitTooltipsDeferred();
	return 0;
}

void CMediaPlayerDlg::InitTooltipsDeferred()
{
	if (m_bTooltipsInit || !GetSafeHwnd()) return;
	m_bTooltipsInit = TRUE;
	CCustomControlUtility::BeginDialogToolTip(m_tooltip, this, TTS_BALLOON | TTS_NOPREFIX);
	auto addTip = [this](CWnd& w, LPCTSTR text) {
		if (!m_tooltip.GetSafeHwnd() || !text) return;
		HWND hw = w.GetSafeHwnd();
		if (!hw || !::IsWindow(hw)) return;
		m_tooltip.AddTool(&w, text);
	};
	addTip(m_switch, LL14(L"ファルコムbgm特化型画面へ戻します。", L"Return to the Falcom BGM dedicated screen.", L"Revenir à l'écran Falcom.", L"Torna alla schermata Falcom.", L"Volver a la pantalla Falcom.", L"팔콤 전용 화면으로 돌아갑니다.", L"返回Falcom专用画面。", L"العودة إلى شاشة Falcom.", L"Вернуться к экрану Falcom.", L"Zum Falcom-Bildschirm zurück.", L"Voltar para a tela Falcom.", L"Terug naar Falcom-scherm.", L"Powrot do ekranu Falcom.", L"Falcom ekranına dön."));
	addTip(m_prev, LL14(L"前の曲へ。再生中で曲頭から3秒以上なら今の曲の先頭へ、3秒未満なら前の曲へ。", L"Previous track. Restarts current if 3+ seconds in; otherwise goes to previous.", L"Piste précédente. Relance si >=3s, sinon précédente.", L"Traccia precedente. Riavvia se >=3s, altrimenti precedente.", L"Pista anterior. Reinicia si >=3s; si no, anterior.", L"이전 곡. 3초 이상이면 현재 곡 처음으로, 미만이면 이전 곡.", L"上一曲。开场3秒以上则从头，未满则上一曲。", L"المقطع السابق. إعادة إن >=3 ثوانٍ وإلا السابق.", L"Предыдущий. Сначала если >=3с, иначе предыдущий.", L"Vorheriger Titel. Neustart bei >=3s, sonst vorheriger.", L"Faixa anterior. Reinicia se >=3s; senão anterior.", L"Vorige track. Herstart bij >=3s, anders vorige.", L"Poprzedni. Od poczatku gdy >=3s, inaczej poprzedni.", L"Onceki parca. >=3 sn ise bastan, degilse onceki."));
	addTip(m_play, LL14(L"再生 / 選択曲を再生します。", L"Play / play the selected track.", L"Lire la piste sélectionnée.", L"Riproduci la traccia selezionata.", L"Reproducir la pista seleccionada.", L"선택한 곡을 재생합니다.", L"播放所选曲目。", L"تشغيل المقطع المحدد.", L"Воспроизвести выбранный трек.", L"Ausgewählten Titel abspielen.", L"Reproduzir a faixa selecionada.", L"Geselecteerde track afspelen.", L"Odtwórz wybrany utwor.", L"Seçili parçayı çal."));
	addTip(m_pause, LL14(L"一時停止 / 再開します。", L"Pause / resume.", L"Pause / reprise.", L"Pausa / riprendi.", L"Pausar / reanudar.", L"일시정지 / 재개.", L"暂停/继续。", L"إيقاف مؤقت / استئناف.", L"Пауза / продолжить.", L"Pause / Fortsetzen.", L"Pausar / retomar.", L"Pauze / hervatten.", L"Pauza / wznow.", L"Duraklat / surdur."));
	addTip(m_stop, LL14(L"停止します。", L"Stop.", L"Arrêter.", L"Ferma.", L"Detener.", L"정지합니다.", L"停止。", L"إيقاف.", L"Остановить.", L"Stoppen.", L"Parar.", L"Stoppen.", L"Zatrzymaj.", L"Durdur."));
	addTip(m_next, LL14(L"次の曲へ。", L"Next track.", L"Piste suivante.", L"Traccia successiva.", L"Pista siguiente.", L"다음 곡.", L"下一曲。", L"المقطع التالي.", L"Следующий трек.", L"Nachster Titel.", L"Proxima faixa.", L"Volgende track.", L"Następny utwór.", L"Sonraki parca."));
	addTip(m_renzoku, LL14(L"プレイリストを順番に連続再生します。", L"Play the playlist continuously in order.", L"Lecture continue dans l'ordre.", L"Riproduzione continua in ordine.", L"Reproducción continua en orden.", L"순서대로 연속 재생.", L"按顺序连续播放。", L"تشغيل متواصل بالترتيب.", L"Непрерывное воспроизведение по порядку.", L"Fortlaufend in Reihenfolge abspielen.", L"Reprodução continua em ordem.", L"Doorlopend afspelen op volgorde.", L"Odtwarzaj po kolei.", L"Sırayla sürekli çal."));
	addTip(m_loop, LL14(L"選択した曲をループ再生します。", L"Loop the selected track.", L"Lire la piste en boucle.", L"Ripeti la traccia.", L"Repetir la pista.", L"선택한 곡을 반복 재생.", L"循环播放所选曲目。", L"تكرار المقطع المحدد.", L"Зациклить выбранный трек.", L"Ausgewählten Titel wiederholen.", L"Repetir a faixa selecionada.", L"Geselecteerde track herhalen.", L"Zapętl wybrany utwór.", L"Seçili parçayı döngüye al."));
	addTip(m_random, LL14(L"リスト内の曲をランダムに再生します（同じ曲が連続しないようにします）。", L"Play tracks in the list at random (avoids repeating the same track).", L"Lire les pistes au hasard (sans repetter la meme).", L"Riproduce i brani a caso (evita lo stesso brano di seguito).", L"Reproduce pistas al azar (evita repetir la misma).", L"목록의 곡을 무작위로 재생합니다(같은 곡이 연속되지 않음).", L"随机播放列表中的曲目（避免连续同一曲）。", L"تشغيل عشوائي من القائمة (بدون تكرار نفس المقطع).", L"Случайное воспроизведение списка (без повтора того же трека).", L"Titel der Liste zufaellig (nicht denselben hintereinander).", L"Tocar faixas da lista aleatóriamente (sem repetir a mesma).", L"Speel nummers willekeurig (niet hetzelfde achter elkaar).", L"Odtwarzaj utwory z listy losowo (bez powtarzania tego samego).", L"Listedeki parçayı rastgele cal (aynı parçayı ust uste getirme)."));
	addTip(m_xfade, LL14(L"連続再生時、曲のつなぎでフェードアウト／インします。ループ曲は5分時点でもクロスフェードします。", L"During continuous play, fade between tracks. Looped tracks also crossfade at 5 minutes.", L"En lecture continue, fondu entre pistes. Pistes en boucle: fondu a 5 min.", L"In riproduzione continua, dissolve tra brani. Loop: crossfade a 5 min.", L"En reproducción continua, fundido entre pistas. Bucles: fundido a 5 min.", L"연속 재생 시 곡 전환 페이드. 루프 곡은 5분에도 크로스페이드.", L"连续播放时曲间淡入淡出。循环曲在5分钟时也交叉淡化。", L"تلاشي بين المقاطع أثناء التشغيل المتتابع. الحلقات عند 5 دقائق أيضاً.", L"При непрерывном воспроизведении — кроссфейд. Зацикленные — также на 5-й минуте.", L"Bei Dauerwiedergabe zwischen Titeln überblenden. Loops auch nach 5 Min.", L"Na reprodução continua, crossfade entre faixas. Loops também aos 5 min.", L"Bij doorlopend afspelen crossfaden. Loops ook na 5 min.", L"Przy ciaglym odtwarzaniu przenikanie. Petle tez po 5 min.", L"Surekli çalmada parcilar arasi crossfade. Döngülu parcilar 5 dakikada da."));
	addTip(m_seek, LL14(L"再生位置。ピンク帯=ループ。青つまみ=A-B。⇔カーソルでつまみ移動、他はシーク。右クリックで loop1/loop2/A/B サンプル数をコピー。", L"Position. Pink=loop. Blue thumbs=A-B. Size cursor moves thumbs; else seek. RMB copies loop1/loop2/A/B sample counts.", L"Position. Rose=boucle. Bleu=A-B. Clic droit copie loop1/loop2/A/B.", L"Posizione. Rosa=loop. Blu=A-B. Tasto destro copia loop1/loop2/A/B.", L"Posicion. Rosa=bucle. Azul=A-B. Clic der. copia loop1/loop2/A/B.", L"재생 위치. 분홍=루프. 파랑=A-B. 우클릭으로 loop1/loop2/A/B 샘플 수 복사.", L"播放位置。粉=循环。蓝=A-B。右键复制 loop1/loop2/A/B 采样数。", L"الموضع. وردي=حلقة. أزرق=A-B. زر أيمن ينسخ loop1/loop2/A/B.", L"Позиция. Розовый=цикл. Синий=A-B. ПКМ копирует loop1/loop2/A/B.", L"Position. Rosa=Schleife. Blau=A-B. RMB kopiert loop1/loop2/A/B.", L"Posição. Rosa=loop. Azul=A-B. Botao dir. copia loop1/loop2/A/B.", L"Positie. Roze=lus. Blauw=A-B. RMB kopieert loop1/loop2/A/B.", L"Pozycja. Rozowy=petla. Niebieski=A-B. PPM kopiuje loop1/loop2/A/B.", L"Konum. Pembe=dongu. Mavi=A-B. Sag tik loop1/loop2/A/B örnek sayisini kopyalar."));
	addTip(m_time, _T("%"));
	if (m_seekLock.GetSafeHwnd())
		addTip(m_seekLock, LL14(L"ONでループ(loop1/2)つまみを固定。OFFで可動。A-Bつまみは常に動かせます。", L"ON locks loop thumbs. OFF unlocks them. A-B thumbs always move.", L"ON verrouille les poignees de boucle. A-B toujours mobiles.", L"ON blocca le maniglie loop. A-B sempre mobili.", L"ON bloque asas de bucle. A-B siempre moviles.", L"ON이면 루프 손잡이 고정. A-B는 항상 이동 가능.", L"ON锁定循环端点。A-B端点始终可调。", L"ON يقفل مقابض الحلقة. A-B دائماً قابلة للتحريك.", L"ON блокирует ручки цикла. A-B всегда подвижны.", L"ON sperrt Schleifengriffe. A-B immer beweglich.", L"ON trava alças de loop. A-B sempre moveis.", L"ON vergrendelt lusgrepen. A-B altijd beweegbaar.", L"ON blokuje uchwyty petli. A-B zawsze ruchome.", L"ON dongu tutamaclarini kilitler. A-B her zaman hareket eder."));
	if (m_abA.GetSafeHwnd())
		addTip(m_abA, LL14(L"現在の再生位置をA点に設定します。[ キーでも可。", L"Set A point to the current position. Also [ key.", L"Definir le point A. Touche [ aussi.", L"Imposta il punto A. Anche tasto [.", L"Fijar el punto A. También tecla [.", L"현재 위치를 A로. [ 키도 가능.", L"将当前位置设为A点。也可用 [ 键。", L"تعيين النقطة A. أيضاً مفتاح [.", L"Задать точку A. Также клавиша [.", L"Punkt A setzen. Auch Taste [.", L"Definir ponto A. Também tecla [.", L"Punt A instellen. Ook toets [.", L"Ustaw punkt A. Takze klawisz [.", L"A noktasini ayarla. [ tusu da olur."));
	if (m_abB.GetSafeHwnd())
		addTip(m_abB, LL14(L"現在の再生位置をB点に設定し、A-Bリピートを有効にします。] キーでも可。", L"Set B point and enable A-B repeat. Also ] key.", L"Definir B et activer A-B. Touche ] aussi.", L"Imposta B e attiva A-B. Anche tasto ].", L"Fijar B y activar A-B. También tecla ].", L"B로 설정 후 A-B 반복. ] 키도 가능.", L"设置B点并启用A-B重复。也可用 ] 键。", L"تعيين B وتفعيل A-B. أيضاً مفتاح ].", L"Задать B и включить A-B. Также клавиша ].", L"Punkt B setzen und A-B aktivieren. Auch Taste ].", L"Definir B e ativar A-B. Também tecla ].", L"Punt B en A-B inschakelen. Ook toets ].", L"Ustaw B i włącz A-B. Takze klawisz ].", L"B ayarla ve A-B ac. ] tusu da olur."));
	if (m_abClr.GetSafeHwnd())
		addTip(m_abClr, LL14(L"A-Bリピートを解除します。[ または ] でも解除。", L"Clear A-B repeat. Also [ or ] while looping.", L"Effacer A-B. Aussi [ ou ] en boucle.", L"Cancella A-B. Anche [ o ] in loop.", L"Borrar A-B. También [ o ] en bucle.", L"A-B 반복 해제. 루프 중 [ 또는 ] 로도 해제.", L"清除A-B重复。循环中也可用 [ 或 ]。", L"مسح تكرار A-B. أيضاً [ أو ] أثناء الحلقة.", L"Сбросить A-B. Также [ или ] во время цикла.", L"A-B aufheben. Auch [ oder ] wahrend Loop.", L"Limpar A-B. Também [ ou ] em loop.", L"A-B wissen. Ook [ of ] tijdens lus.", L"Wyczyść A-B. Takze [ lub ] w petli.", L"A-B temizle. Döngüde [ veya ] de olur."));
	addTip(m_vol, LL14(L"音量を調整します。", L"Adjust volume.", L"Regler le volume.", L"Regola il volume.", L"Ajustar el volumen.", L"음량을 조절합니다.", L"调整音量。", L"ضبط مستوى الصوت.", L"Регулировка громкости.", L"Lautstärke einstellen.", L"Ajustar o volume.", L"Volume aanpassen.", L"Reguluj głośność.", L"Sesi ayarla."));
	addTip(m_eq, LL14(L"イコライザーを開きます。右クリックでプリセット等。", L"Open the equalizer. Right-click for presets.", L"Ouvrir l'égaliseur. Clic droit: presets.", L"Apri l'equalizzatore. Tasto destro: preset.", L"Abrir el ecualizador. Clic derecho: presets.", L"이퀄라이저를 엽니다. 우클릭으로 프리셋.", L"打开均衡器。右键预设。", L"فتح المعادل. زر يمين: إعدادات.", L"Открыть эквалайзер. ПКМ — пресеты.", L"Equalizer öffnen. RMB: Presets.", L"Abrir o equalizador. Clique direito: presets.", L"Equalizer openen. Rechtsklik: presets.", L"Otworz korektor. PPM: presety.", L"Ekolayzeri ac. Sag tik: onayarlar."));
	addTip(m_piano, LL14(L"ピアノロールを開きます。", L"Open the piano roll.", L"Ouvrir le rouleau piano.", L"Apri il piano roll.", L"Abrir el rollo de piano.", L"피아노 롤을 엽니다.", L"打开钢琴卷帘。", L"فتح لوحة البيانو.", L"Открыть пианоролл.", L"Klavierrolle öffnen.", L"Abrir o piano roll.", L"Pianorol openen.", L"Otworz rolke pianina.", L"Piyano rulosunu ac."));
	if (m_analyzer.GetSafeHwnd())
		addTip(m_analyzer, LL14(L"アナライザーを開きます。", L"Open the analyzer.", L"Ouvrir l'analyseur.", L"Apri l'analizzatore.", L"Abrir el analizador.", L"분석기를 엽니다.", L"打开分析器。", L"فتح المحلل.", L"Открыть анализатор.", L"Analysator öffnen.", L"Abrir o analisador.", L"Analyser openen.", L"Otworz analizator.", L"Analizoru ac."));
	if (m_pro.GetSafeHwnd())
		addTip(m_pro, LL14(L"再生詳細(ギャップレス/RG/M/S/ループ/タグ/キュー)を開きます。", L"Open playback details (gapless/RG/M/S/loop/tags/cues).", L"Ouvrir les details de lecture.", L"Apri dettagli riproduzione.", L"Abrir detalles de reproducción.", L"재생 상세를 엽니다.", L"打开播放详情。", L"فتح تفاصيل التشغيل.", L"Открыть параметры воспроизведения.", L"Wiedergabedetails öffnen.", L"Abrir detalhes de reprodução.", L"Afspeeldetails openen.", L"Otworz szczegoly odtwarzania.", L"Oynatma ayrintilarini ac."));
	addTip(m_jacket, LL14(L"ジャケット画像を別窓で表示します。", L"Show cover art in a separate window.", L"Afficher la pochette.", L"Mostra la copertina.", L"Mostrar la caratula.", L"커버 이미지를 표시합니다.", L"在单独窗口显示封面。", L"عرض صورة الغلاف.", L"Показать обложку.", L"Cover anzeigen.", L"Mostrar a capa.", L"Toon hoes.", L"Pokaż okładkę.", L"Kapak resmini göster."));
	addTip(m_exit, LL14(L"アプリケーションを終了します。", L"Exit the application.", L"Quitter l'application.", L"Esci dall'applicazione.", L"Salir de la aplicacion.", L"앱을 종료합니다.", L"退出应用程序。", L"إنهاء التطبيق.", L"Выйти из приложения.", L"Anwendung beenden.", L"Sair do aplicativo.", L"Toepassing afsluiten.", L"Zamknij aplikację.", L"Uygulamadan çık."));
	// m_list のバルーンは「ツールチップ」OFF時のみ。ON時は行詳細ツールチップへ切替(ApplyListTooltipState)。
	addTip(m_settings, LL14(L"設定画面を開きます。右クリックでよく使う項目を即変更。", L"Open settings. Right-click for quick toggles.", L"Ouvrir les réglages. Clic droit pour raccourcis.", L"Apri le impostazioni. Tasto destro per scelte rapide.", L"Abrir ajustes. Clic derecho para atajos.", L"설정 화면을 엽니다. 우클릭으로 바로 변경.", L"打开设置。右键可快速切换常用项。", L"فتح الإعدادات. زر يمين للتبديل السريع.", L"Открыть настройки. ПКМ — быстрые переключатели.", L"Einstellungen öffnen. RMB für Schnelloptionen.", L"Abrir configurações. Clique direito para atalhos.", L"Instellingen openen. Rechtsklik voor snelle opties.", L"Otworz ustawienia. PPM = szybkie opcje.", L"Ayarları aç. Sağ tık ile hızlı degistir."));
	addTip(m_fadeout, LL14(L"再生中の曲をフェードアウトして停止します。右クリックで関連オプション。", L"Fade out and stop. Right-click for related options.", L"Fondu et arret. Clic droit pour options.", L"Dissolvenza e stop. Tasto destro per opzioni.", L"Desvanecer y detener. Clic derecho para opciónes.", L"페이드 아웃하여 정지. 우클릭으로 관련 옵션.", L"淡出并停止。右键相关选项。", L"تلاشي وإيقاف. زر يمين للخيارات.", L"Затухание и остановка. ПКМ — опции.", L"Ausblenden und stoppen. RMB für Optionen.", L"Desvanecer e parar. Clique direito para opcoes.", L"Uitfaden en stoppen. Rechtsklik voor opties.", L"Wycisz i zatrzymaj. PPM = opcje.", L"Soluklastirip durdur. Sag tik ile seçenekler."));
	addTip(m_folder, LL14(L"フォルダ設定画面を開きます。右クリックで追加/同期ショートカット。", L"Open folder settings. Right-click for add/sync shortcuts.", L"Paramètres dossier. Clic droit: ajouter/sync.", L"Impostazioni cartella. Tasto destro: aggiungi/sync.", L"Config. carpeta. Clic derecho: añadir/sync.", L"폴더 설정. 우클릭으로 추가/동기화.", L"打开文件夹设置。右键添加/同步。", L"إعدادات المجلد. زر يمين: إضافة/مزامنة.", L"Настройки папки. ПКМ — добавить/синхр.", L"Ordnereinstellungen. RMB: hinzufügen/sync.", L"Config. de pasta. Clique direito: adicionar/sync.", L"Mapinstellingen. Rechtsklik: toevoegen/sync.", L"Ustawienia folderu. PPM: dodaj/sync.", L"Klasör ayarları. Sag tik: ekle/senkron."));
	addTip(m_dsvol, LL14(L"DirectSound音量を調整します。", L"Adjust DirectSound volume.", L"Reglez le volume DirectSound.", L"Regola il volume DirectSound.", L"Ajustar volumen DirectSound.", L"DirectSound 음량 조절.", L"调整DirectSound音量。", L"ضبط مستوى صوت DirectSound.", L"Громкость DirectSound.", L"DirectSound-Lautstärke.", L"Volume DirectSound.", L"DirectSound-volume.", L"Głośność DirectSound.", L"DirectSound sesi."));
	addTip(m_kvol, LL14(L"拡張音量(ブースト)を調整します。", L"Adjust extended (boost) volume.", L"Volume étendu (boost).", L"Volume esteso (boost).", L"Volumen extendido (boost).", L"확장(부스트) 음량 조절.", L"调整扩展(增益)音量。", L"ضبط الصوت الموسع (التعزيز).", L"Расширенная громкость (буст).", L"Erweiterte Lautstärke (Boost).", L"Volume estendido (boost).", L"Uitgebreid (boost) volume.", L"Rozszerzona głośność.", L"Genişletilmiş ses."));
	addTip(m_tempo, LL14(L"再生テンポを調整します(ラベルをクリックで100%に戻す)。", L"Adjust playback tempo (click label to reset to 100%).", L"Tempo de lecture (clic sur le label = 100%).", L"Tempo (clic sull'etichetta = 100%).", L"Tempo (clic en etiqueta = 100%).", L"재생 템포 조절(라벨 클릭 시 100%).", L"调整播放速度(点击标签恢复100%)。", L"ضبط الإيقاع (انقر التسمية لإعادة 100%).", L"Темп (клик по метке = 100%).", L"Tempo (Label klicken = 100%).", L"Tempo (clique no rotulo = 100%).", L"Tempo (klik label = 100%).", L"Tempo (etykieta = 100%).", L"Tempo (etikete tıkla = %100)."));
	addTip(m_pitch, LL14(L"再生ピッチ(音程)を調整します(ラベルをクリックで100%に戻す)。", L"Adjust playback pitch (click label to reset to 100%).", L"Hauteur (clic sur le label = 100%).", L"Altezza (clic sull'etichetta = 100%).", L"Tono (clic en etiqueta = 100%).", L"재생 피치 조절(라벨 클릭 시 100%).", L"调整音高(点击标签恢复100%)。", L"ضبط طبقة الصوت (انقر التسمية لإعادة 100%).", L"Высота (клик по метке = 100%).", L"Tonhöhe (Label klicken = 100%).", L"Tom (clique no rotulo = 100%).", L"Toonhoogte (klik label = 100%).", L"Wysokość (klik = 100%).", L"Perde (etikete tıkla = %100)."));
	addTip(m_tempoL, LL14(L"クリックでテンポを100%に戻します。", L"Click to reset tempo to 100%.", L"Clic pour remettre le tempo a 100%.", L"Clic per riportare il tempo al 100%.", L"Clic para restablecer el tempo al 100%.", L"클릭하면 템포를 100%로 되돌립니다.", L"点击将速度恢复为100%。", L"انقر لإعادة الإيقاع إلى 100%.", L"Клик — темп 100%.", L"Klick setzt Tempo auf 100%.", L"Clique para repor o tempo em 100%.", L"Klik zet tempo op 100%.", L"Klik przywraca tempo 100%.", L"Tikla tempo %100 olsun."));
	addTip(m_pitchL, LL14(L"クリックでピッチを100%に戻します。", L"Click to reset pitch to 100%.", L"Clic pour remettre la hauteur a 100%.", L"Clic per riportare l'altezza al 100%.", L"Clic para restablecer el tono al 100%.", L"클릭하면 피치를 100%로 되돌립니다.", L"点击将音高恢复为100%。", L"انقر لإعادة طبقة الصوت إلى 100%.", L"Клик — высота 100%.", L"Klick setzt Tonhöhe auf 100%.", L"Clique para repor o tom em 100%.", L"Klik zet toonhoogte op 100%.", L"Klik przywraca wysokość 100%.", L"Tikla perde %100 olsun."));
	addTip(m_plsel, LL14(L"プレイリストを切り替え/新規追加します。", L"Switch / add a playlist.", L"Changer / ajouter une liste.", L"Cambia / aggiungi playlist.", L"Cambiar / añadir lista.", L"재생목록 전환/추가.", L"切换/新建播放列表。", L"تبديل / إضافة قائمة.", L"Сменить / добавить плейлист.", L"Playlist wechseln / hinzufügen.", L"Trocar / adicionar lista.", L"Playlist wisselen/toevoegen.", L"Zmień/dodaj listę.", L"Liste değiştir/ekle."));
	if (m_endMode.GetSafeHwnd())
		addTip(m_endMode, LL14(L"リストの最後まで行ったときの動作。停止／同じリストを繰返し／次のリストへ／全リスト循環。", L"When the list ends: stop, repeat this list, go to the next list, or cycle all lists.", L"En fin de liste: arret, repetter, liste suivante, ou toutes en boucle.", L"A fine lista: stop, ripeti, lista successiva, o cicla tutte.", L"Al final: parar, repetir, lista siguiente, o ciclar todas.", L"목록 끝에서: 정지 / 같은 목록 반복 / 다음 목록 / 전체 순환.", L"列表结束时：停止／重复本列表／下一列表／循环全部。", L"عند نهاية القائمة: توقف / تكرار / التالية / تدوير الكل.", L"В конце списка: стоп / повтор / следующий / цикл всех.", L"Am Listenende: Stopp / wiederholen / naechste / alle zyklisch.", L"No fim da lista: parar, repetir, proxima, ou ciclar todas.", L"Aan het einde: stoppen, herhalen, volgende, of alle cyclisch.", L"Na koncu listy: stop / powtorz / nastepna / cykl wszystkich.", L"Liste sonunda: dur / tekrarla / sonraki / tümünü dongule."));
	addTip(m_plrename, LL14(L"現在のプレイリスト名を変更します。", L"Rename the current playlist.", L"Renommer la liste.", L"Rinomina la playlist.", L"Renombrar la lista.", L"현재 재생목록 이름 변경.", L"重命名当前播放列表。", L"إعادة تسمية القائمة.", L"Переименовать плейлист.", L"Playlist umbenennen.", L"Renomear a lista.", L"Lijst hernoemen.", L"Zmień nazwę listy.", L"Listeyi yeniden adlandır."));
	addTip(m_pldelete, LL14(L"現在のプレイリストを削除します。", L"Delete the current playlist.", L"Supprimer la liste.", L"Elimina la playlist.", L"Eliminar la lista.", L"현재 재생목록 삭제.", L"删除当前播放列表。", L"حذف القائمة.", L"Удалить плейлист.", L"Playlist löschen.", L"Excluir a lista.", L"Lijst verwijderen.", L"Usuń listę.", L"Listeyi sil."));
	addTip(m_m3uExport, LL14(L"現在のプレイリストをM3U形式で書き出します。", L"Export the current playlist as M3U.", L"Exporter la liste en M3U.", L"Esporta la playlist in M3U.", L"Exportar la lista como M3U.", L"현재 재생목록을 M3U로 내보냅니다.", L"将当前播放列表导出为M3U。", L"تصدير القائمة ك M3U.", L"Экспорт плейлиста в M3U.", L"Playlist als M3U exportieren.", L"Exportar lista como M3U.", L"Playlist exporteren als M3U.", L"Eksportuj liste do M3U.", L"Listeyi M3U olarak disa aktar."));
	addTip(m_m3uImport, LL14(L"プレイリストファイル(M3U/PLS等)を読み込みます。", L"Import a playlist file (M3U/PLS etc.).", L"Importer un fichier de liste.", L"Importa un file playlist.", L"Importar archivo de lista.", L"재생목록 파일을 가져옵니다.", L"导入播放列表文件。", L"استيراد ملف قائمة.", L"Импорт файла плейлиста.", L"Playlist-Datei importieren.", L"Importar arquivo de lista.", L"Playlistbestand importeren.", L"Importuj plik listy.", L"Oynatma listesi dosyasi ice aktar."));
	addTip(m_up, LL14(L"選択した曲を上へ移動します。", L"Move selected track up.", L"Monter la piste.", L"Sposta su.", L"Subir pista.", L"선택 곡을 위로.", L"上移所选曲目。", L"تحريك لأعلى.", L"Переместить вверх.", L"Nach oben.", L"Mover para cima.", L"Omhoog verplaatsen.", L"Przesuń w górę.", L"Yukarı taşı."));
	addTip(m_down, LL14(L"選択した曲を下へ移動します。", L"Move selected track down.", L"Descendre la piste.", L"Sposta giu.", L"Bajar pista.", L"선택 곡을 아래로.", L"下移所选曲目。", L"تحريك لأسفل.", L"Переместить вниз.", L"Nach unten.", L"Mover para baixo.", L"Omlaag verplaatsen.", L"Przesuń w dół.", L"Aşağı taşı."));
	addTip(m_itemdel, LL14(L"選択した曲をリストから削除します（確認あり）。リスト右上・上下移動の左。", L"Remove selected track(s) from the list (with confirm). Top-right of the list, left of move buttons.", L"Retirer les pistes (avec confirmation).", L"Rimuovi le tracce (con conferma).", L"Quitar pistas (con confirmacion).", L"선택 곡을 목록에서 삭제(확인). 목록 오른쪽 위.", L"从列表删除所选（有确认）。列表右上。", L"حذف المقاطع (مع تأكيد).", L"Удалить выбранные (с подтверждением).", L"Ausgewahlte Titel entfernen (mit Nachfrage).", L"Remover faixas (com confirmacao).", L"Geselecteerde tracks verwijderen (met bevestiging).", L"Usuń zaznaczone (z potwierdzeniem).", L"Seçili parçaları sil (onaylı)."));
	addTip(m_supe, LL14(L"スペアナ表示を切り替えます。", L"Toggle spectrum display.", L"Afficher le spectre.", L"Mostra spettro.", L"Mostrar espectro.", L"스펙트럼 표시 전환.", L"切换频谱显示。", L"تبديل عرض الطيف.", L"Спектр вкл/выкл.", L"Spektrum umschalten.", L"Alternar espectro.", L"Spectrum wisselen.", L"Przełącz widmo.", L"Spektrumu değiştir."));
	if (m_prompt.GetSafeHwnd())
		addTip(m_prompt, LL14(L"演奏アレンジ用プロンプト(テキスト編集)を開きます。", L"Open the performance prompt (text editor).", L"Ouvrir le prompt (édition texte).", L"Apri prompt (editor testo).", L"Abrir prompt (editor de texto).", L"연주 프롬프트(텍스트 편집)를 엽니다.", L"打开演奏提示(文本编辑)。", L"فتح الموجه (تحرير النص).", L"Открыть промпт (текст).", L"Prompt (Texteditor) öffnen.", L"Abrir prompt (editor de texto).", L"Prompt (teksteditor) openen.", L"Otworz prompt (edytor tekstu).", L"İstem (metin duzenleyici) ac."));
	if (m_cmdroll.GetSafeHwnd())
		addTip(m_cmdroll, LL14(L"プロンプトロールを開きます。時間軸でコマンドを配置・編集します。", L"Open the prompt roll. Place and edit timed commands on a timeline.", L"Ouvrir le rouleau de prompt.", L"Apri il prompt roll.", L"Abrir el prompt roll.", L"프롬프트 롤을 엽니다. 시간축에서 명령을 배치·편집합니다.", L"打开提示卷轴。在时间轴上放置/编辑命令。", L"فتح لفة الموجه.", L"Открыть prompt roll.", L"Prompt-Roll öffnen.", L"Abrir prompt roll.", L"Prompt-roll openen.", L"Otworz prompt roll.", L"Prompt rulosunu ac."));
	addTip(m_st, LL14(L"スペアナのステレオ(L/R)表示を切り替えます。", L"Toggle stereo (L/R) spectrum view.", L"Afficher le spectre stéréo L/R.", L"Mostra spettro stereo L/R.", L"Mostrar espectro estereo L/R.", L"스테레오(L/R) 스펙트럼 표시 전환.", L"切换立体声(L/R)频谱显示。", L"تبديل عرض الطيف الستيريو.", L"Переключить стерео-спектр.", L"Stereo-Spektrum umschalten.", L"Alternar espectro stereo.", L"Stereo spectrum wisselen.", L"Przelacz widmo stereo.", L"Stereo spektrumu degistir."));
	addTip(m_find, LL14(L"検索キーワード。絞り込みONで一致曲のみ表示、OFF時は▲▼で前後検索。正規表現ONでECMAScript正規表現(大小無視)。", L"Search keyword. Filter ON shows matches; OFF uses up/down jump. Regex ON = ECMAScript (case-insensitive).", L"Mot-cle. Filtre ON = liste. Regex ON = ECMAScript.", L"Parola. Filtro ON = elenco. Regex ON = ECMAScript.", L"Palabra. Filtro ON = lista. Regex ON = ECMAScript.", L"검색어. 필터 ON=일치만. 정규식 ON=ECMAScript.", L"关键字。筛选ON仅匹配。正则ON=ECMAScript。", L"كلمة. التصفية ON. Regex ON=ECMAScript.", L"Слово. Фильтр ON. Regex ON=ECMAScript.", L"Suchbegriff. Filter ON. Regex ON=ECMAScript.", L"Palavra. Filtro ON. Regex ON=ECMAScript.", L"Zoekterm. Filter ON. Regex ON=ECMAScript.", L"Slowo. Filtr ON. Regex ON=ECMAScript.", L"Kelime. Filtre ON. Regex ON=ECMAScript."));
	if (m_findFilter.GetSafeHwnd())
		addTip(m_findFilter, LL14(L"ONで検索語に一致する曲だけ表示します。OFFはジャンプ検索のみ。", L"ON: show only matching tracks. OFF: jump search only.", L"ON: filtrer. OFF: recherche seule.", L"ON: filtra. OFF: solo salto.", L"ON: filtrar. OFF: solo saltar.", L"ON: 일치 곡만. OFF: 점프만.", L"ON:仅显示匹配。OFF:仅跳转。", L"ON: تصفية. OFF: قفز فقط.", L"ON: фильтр. OFF: только переход.", L"ON: filtern. OFF: nur springen.", L"ON: filtrar. OFF: so saltar.", L"ON: filteren. OFF: alleen springen.", L"ON: filtruj. OFF: tylko skok.", L"ON: filtrele. OFF: sadece atla."));
	if (m_findRegex.GetSafeHwnd())
		addTip(m_findRegex, LL14(
			L"ONで正規表現検索(大小文字無視)。例: ^Ys|空の軌跡$  無効な式は一致なし。",
			L"ON: regex search (case-insensitive). e.g. ^Ys|Sky$  Invalid pattern matches nothing.",
			L"ON: recherche regex (insensible). Ex: ^Ys|Ciel$  Motif invalide = aucun match.",
			L"ON: ricerca regex (senza maiuscole). Es: ^Ys|Cielo$  Pattern non valido = nessun match.",
			L"ON: busqueda regex (sin mayusculas). Ej: ^Ys|Cielo$  Patron invalido = sin coincidencias.",
			L"ON: 정규식 검색(대소문자 무시). 예: ^Ys|궤적$  잘못된 식은 일치 없음.",
			L"ON:正则搜索(忽略大小写)。例: ^Ys|轨迹$  无效表达式不匹配。",
			L"ON: بحث regex (بدون حالة). مثال: ^Ys$  النمط غير صالح = لا تطابق.",
			L"ON: regex (без регистра). Пример: ^Ys$  Неверное выражение = нет совпадений.",
			L"ON: Regex-Suche (ohne Gross/Klein). z.B. ^Ys$  Ungueltig = kein Treffer.",
			L"ON: busca regex (sem maiusculas). Ex: ^Ys$  Padrao invalido = sem match.",
			L"ON: regex-zoeken (hoofdletterongevoelig). Bijv. ^Ys$  Ongeldig = geen treffer.",
			L"ON: wyszukiwanie regex (bez wielkości liter). Np. ^Ys$  Błędny wzorzec = brak.",
			L"ON: regex arama (büyük/küçük duyarsız). Örn: ^Ys$  Geçersiz ifade = eşleşme yok."));
	if (m_lrcExpand.GetSafeHwnd())
		addTip(m_lrcExpand, LL14(L"左クリック: 歌詞パネル拡大（カラオケ風）。右クリック: 歌詞メニュー。", L"Left-click: expand lyrics (karaoke). Right-click: lyrics menu.", L"Clic gauche: agrandir. Clic droit: menu paroles.", L"Clic sinistro: espandi. Clic destro: menu testi.", L"Clic izq.: ampliar. Clic der.: menu letra.", L"왼쪽 클릭: 가사 확대. 오른쪽 클릭: 가사 메뉴.", L"左键：扩大歌词。右键：歌词菜单。", L"نقر يسار: توسيع. نقر يمين: قائمة الكلمات.", L"ЛКМ: расширить. ПКМ: меню текста.", L"Linksklick: erweitern. Rechtsklick: Textmenue.", L"Clique esq.: ampliar. Clique dir.: menu de letra.", L"Linksklik: uitklappen. Rechtsklik: tekstmenu.", L"LPM: rozszerz. PPM: menu tekstu.", L"Sol tik: genislet. Sag tik: soz menüsü."));
	if (m_deskLrc.GetSafeHwnd())
		addTip(m_deskLrc, LL14(L"歌詞ウィンドウ（常時最前面）の表示切替。右クリックで歌詞メニュー。", L"Toggle always-on-top lyrics window. Right-click for lyrics menu.", L"Afficher/masquer la fenêtre paroles. Clic droit: menu.", L"Mostra/nascondi finestra testi. Tasto destro: menu.", L"Mostrar/ocultar ventana de letra. Clic der.: menu.", L"항상 위 가사 창 표시 전환. 우클릭: 가사 메뉴.", L"切换置顶歌词窗口。右键：歌词菜单。", L"إظهار/إخفاء نافذة الكلمات. زر يمين: القائمة.", L"Показать/скрыть окно текста. ПКМ: меню.", L"Textfenster ein/aus. RMB: Textmenue.", L"Mostrar/ocultar janela de letra. Clique dir.: menu.", L"Songtekstvenster aan/uit. Rechtsklik: menu.", L"Pokaz/ukryj okno tekstu. PPM: menu.", L"Soz penceresini ac/kapat. Sag tik: menu."));
	if (m_toolsToggle.GetSafeHwnd())
		addTip(m_toolsToggle, LL14(L"クリックでメニュー（並べ替え・欠損整理など）。", L"Click for menu (sort, missing manage, etc.).", L"Clic = menu.", L"Clic = menu.", L"Clic = menu.", L"클릭=메뉴.", L"点击打开菜单。", L"انقر للقائمة.", L"Клик = меню.", L"Klick = Menue.", L"Clique = menu.", L"Klik = menu.", L"Klik = menu.", L"Tikla = menu."));
	if (m_cheatBtn.GetSafeHwnd())
		addTip(m_cheatBtn, LL14(L"操作ガイドを表示", L"Show operation guide", L"Afficher le guide", L"Mostra guida", L"Mostrar guía", L"조작 가이드 표시", L"显示操作指南", L"إظهار الدليل", L"Показать руководство", L"Bedienungsanleitung", L"Mostrar guia", L"Handleiding tonen", L"Pokaż przewodnik", L"İşlem kılavuzunu göster"));
	if (m_lrcBadge.GetSafeHwnd())
		addTip(m_lrcBadge, LL14(L"歌詞の有無。LRC●=ローカル、net=取得、—=なし。", L"Lyrics status. LRC●=local, net=fetched, —=none.", L"Paroles: LRC●/net/—.", L"Testi: LRC●/net/—.", L"Letra: LRC●/net/—.", L"가사: LRC●/net/—.", L"歌词: LRC●/net/—.", L"كلمات: LRC●/net/—.", L"Текст: LRC●/net/—.", L"Text: LRC●/net/—.", L"Letra: LRC●/net/—.", L"Tekst: LRC●/net/—.", L"Tekst: LRC●/net/—.", L"Soz: LRC●/net/—."));
	if (m_addFolder.GetSafeHwnd())
		addTip(m_addFolder, LL14(L"フォルダを選んで配下の音源をプレイリストへ追加します。", L"Browse a folder and add audio files under it.", L"Ajouter les fichiers audio d'un dossier.", L"Aggiungi audio da cartella.", L"Añadir audio de una carpeta.", L"폴더의 음원을 목록에 추가.", L"选择文件夹并添加其下音频。", L"إضافة ملفات الصوت من مجلد.", L"Добавить аудио из папки.", L"Audio aus Ordner hinzufügen.", L"Adicionar audio de pasta.", L"Audio uit map toevoegen.", L"Dodaj audio z folderu.", L"Klasörden ses ekle."));
	if (m_editSelAll.GetSafeHwnd())
		addTip(m_editSelAll, LL14(L"一覧の全曲を選択します（Ctrl+A）。", L"Select all tracks in the list (Ctrl+A).", L"Tout sélectionner (Ctrl+A).", L"Seleziona tutto (Ctrl+A).", L"Seleccionar todo (Ctrl+A).", L"목록 전체 선택(Ctrl+A).", L"全选列表曲目（Ctrl+A）。", L"تحديد الكل (Ctrl+A).", L"Выбрать все (Ctrl+A).", L"Alles auswählen (Ctrl+A).", L"Selecionar tudo (Ctrl+A).", L"Alles selecteren (Ctrl+A).", L"Zaznacz wszystko (Ctrl+A).", L"Tümünü seç (Ctrl+A)."));
	if (m_editCopy.GetSafeHwnd())
		addTip(m_editCopy, LL14(L"選択曲をクリップボードへコピーします（Ctrl+C）。", L"Copy selected tracks to the clipboard (Ctrl+C).", L"Copier la sélection (Ctrl+C).", L"Copia selezione (Ctrl+C).", L"Copiar selección (Ctrl+C).", L"선택 곡 복사(Ctrl+C).", L"复制所选曲目（Ctrl+C）。", L"نسخ التحديد (Ctrl+C).", L"Копировать выбранное (Ctrl+C).", L"Auswahl kopieren (Ctrl+C).", L"Copiar selecao (Ctrl+C).", L"Selectie kopieren (Ctrl+C).", L"Kopiuj zaznaczenie (Ctrl+C).", L"Secimi kopyala (Ctrl+C)."));
	if (m_editCut.GetSafeHwnd())
		addTip(m_editCut, LL14(L"選択曲を切り取ります（Ctrl+X）。ファイルは残ります。", L"Cut selected tracks (Ctrl+X). Files are kept.", L"Couper la sélection (Ctrl+X).", L"Taglia selezione (Ctrl+X).", L"Cortar selección (Ctrl+X).", L"선택 곡 잘라내기(Ctrl+X). 파일은 유지.", L"剪切所选曲目（Ctrl+X）。文件保留。", L"قص التحديد (Ctrl+X).", L"Вырезать выбранное (Ctrl+X).", L"Auswahl ausschneiden (Ctrl+X).", L"Recortar selecao (Ctrl+X).", L"Selectie knippen (Ctrl+X).", L"Wytnij zaznaczenie (Ctrl+X).", L"Secimi kes (Ctrl+X)."));
	if (m_editPaste.GetSafeHwnd())
		addTip(m_editPaste, LL14(L"クリップボードの曲を貼り付けます（Ctrl+V）。", L"Paste tracks from the clipboard (Ctrl+V).", L"Coller depuis le presse-papiers (Ctrl+V).", L"Incolla dagli appunti (Ctrl+V).", L"Pegar desde el portapapeles (Ctrl+V).", L"클립보드에서 붙여넣기(Ctrl+V).", L"从剪贴板粘贴曲目（Ctrl+V）。", L"لصق من الحافظة (Ctrl+V).", L"Вставить из буфера (Ctrl+V).", L"Aus Zwischenablage einfugen (Ctrl+V).", L"Colar da área de transferência (Ctrl+V).", L"Plakken uit klembord (Ctrl+V).", L"Wklej ze schowka (Ctrl+V).", L"Panodan yapıştır (Ctrl+V)."));
	if (m_editUndo.GetSafeHwnd())
		addTip(m_editUndo, LL14(L"直前の削除／貼り付けを元に戻します（Ctrl+Z）。", L"Undo the last delete/paste (Ctrl+Z).", L"Annuler la derniere suppression/collage (Ctrl+Z).", L"Annulla ultima elimina/incolla (Ctrl+Z).", L"Deshacer ultimo eliminar/pegar (Ctrl+Z).", L"직전 삭제/붙여넣기 취소(Ctrl+Z).", L"撤销上次删除/粘贴（Ctrl+Z）。", L"تراجع عن آخر حذف/لصق (Ctrl+Z).", L"Отменить последнее удаление/вставку (Ctrl+Z).", L"Letztes Löschen/Einfügen ruckgangig (Ctrl+Z).", L"Desfazer ultima exclusao/cola (Ctrl+Z).", L"Laatste verwijderen/plakken ongedaan (Ctrl+Z).", L"Cofnij ostatnie usuniecie/wklejenie (Ctrl+Z).", L"Son silme/yapıştırmayi geri al (Ctrl+Z)."));
	if (m_editRedo.GetSafeHwnd())
		addTip(m_editRedo, LL14(L"元に戻した操作をやり直します（Ctrl+Y / Ctrl+Shift+Z）。", L"Redo the undone edit (Ctrl+Y / Ctrl+Shift+Z).", L"Rétablir (Ctrl+Y / Ctrl+Shift+Z).", L"Ripeti (Ctrl+Y / Ctrl+Shift+Z).", L"Rehacer (Ctrl+Y / Ctrl+Shift+Z).", L"실행 취소한 작업을 다시(Ctrl+Y / Ctrl+Shift+Z).", L"重做已撤销的操作（Ctrl+Y / Ctrl+Shift+Z）。", L"إعادة (Ctrl+Y / Ctrl+Shift+Z).", L"Повторить (Ctrl+Y / Ctrl+Shift+Z).", L"Wiederholen (Ctrl+Y / Ctrl+Shift+Z).", L"Refazer (Ctrl+Y / Ctrl+Shift+Z).", L"Opnieuw (Ctrl+Y / Ctrl+Shift+Z).", L"Ponow (Ctrl+Y / Ctrl+Shift+Z).", L"Yinele (Ctrl+Y / Ctrl+Shift+Z)."));
	if (m_libToggle.GetSafeHwnd())
		addTip(m_libToggle, LL14(L"ライブラリ(フォルダツリー＋アルバム)を開閉します。", L"Toggle library (folder tree + albums).", L"Afficher/masquer la bibliotheque.", L"Apri/chiudi libreria.", L"Abrir/cerrar biblioteca.", L"라이브러리 열기/닫기.", L"打开/关闭库。", L"فتح/إغلاق المكتبة.", L"Открыть/закрыть библиотеку.", L"Bibliothek ein-/ausblenden.", L"Abrir/fechar biblioteca.", L"Bibliotheek openen/sluiten.", L"Otwórz/zamknij bibliotekę.", L"Kitapligi ac/kapat."));
	if (m_histToggle.GetSafeHwnd())
		addTip(m_histToggle, LL14(L"再生履歴を開閉します。ダブルクリックで再生。", L"Toggle play history. Double-click to play.", L"Historique de lecture.", L"Cronologia di riproduzione.", L"Historial de reproducción.", L"재생 기록 열기/닫기.", L"打开/关闭播放历史。", L"فتح/إغلاق سجل التشغيل.", L"История воспроизведения.", L"Wiedergabehistorie.", L"Historico de reprodução.", L"Afspeelgeschiedenis.", L"Historia odtwarzania.", L"Çalma gecmisi."));
	if (m_libAddRoot.GetSafeHwnd())
		addTip(m_libAddRoot, LL14(L"ライブラリのルートフォルダを追加します。", L"Add a library root folder.", L"Ajouter une racine.", L"Aggiungi radice.", L"Añadir raiz.", L"라이브러리 루트 추가.", L"添加库根文件夹。", L"إضافة جذر المكتبة.", L"Добавить корень библиотеки.", L"Bibliothekswurzel hinzufügen.", L"Adicionar raiz.", L"Wortel toevoegen.", L"Dodaj korzen.", L"Kok klasor ekle."));
	if (m_libAddPl.GetSafeHwnd())
		addTip(m_libAddPl, LL14(L"選択中のアルバム/フォルダをプレイリストへ追加します。", L"Add selected album/folder to the playlist.", L"Ajouter l album/dossier à la liste.", L"Aggiungi album/cartella alla playlist.", L"Añadir album/carpeta a la lista.", L"선택 앨범/폴더를 목록에 추가.", L"将所选专辑/文件夹加入播放列表。", L"إضافة الألبوم/المجلد للقائمة.", L"Добавить альбом/папку в плейлист.", L"Album/Ordner zur Playlist.", L"Adicionar album/pasta a lista.", L"Album/map aan playlist.", L"Dodaj album/folder do listy.", L"Seçili album/klasoru listeye ekle."));
	if (m_tempToggle.GetSafeHwnd())
		addTip(m_tempToggle, LL14(L"一時プレイリスト。ON(凹み)中の曲は保存されず、アプリ終了で破棄されます。", L"Temporary playlist. While pressed(ON), tracks are not saved and are discarded when the app closes.", L"Liste temporaire. Enfonce(ON): non enregistree, effacee à la fermeture.", L"Playlist temporanea. Premuto(ON): non salvata, scartata alla chiusura.", L"Lista temporal. Hundido(ON): no se guarda; se descarta al cerrar.", L"임시 재생목록. 눌림(ON) 중에는 저장되지 않으며 종료 시 버려집니다.", L"临时播放列表。按下(ON)时不保存，关闭应用后丢弃。", L"قائمة مؤقتة. مضغوط(ON): لا تُحفظ وتُهمل عند الإغلاق.", L"Временный плейлист. Нажат(ON): не сохраняется, сбрасывается при выходе.", L"Temporaere Playlist. Gedrueckt(ON): wird nicht gespeichert und beim Beenden verworfen.", L"Lista temporaria. Pressionado(ON): não e salva; descartada ao fechar.", L"Tijdelijke playlist. Ingedrukt(ON): niet opgeslagen; weg bij afsluiten.", L"Lista tymczasowa. Wcisniety(ON): bez zapisu; znika po zamknieciu.", L"Gecici liste. Basili(ON): kaydedilmez; kapaninca silinir."));
	if (m_sortName.GetSafeHwnd())
		addTip(m_sortName, LL14(L"名前で並べ替え。押下中=有効。再クリックで昇順→降順→解除。", L"Sort by name. Pressed=active. Click again: asc→desc→off.", L"Trier par nom. Enfonce=actif. Reclic: asc→desc→off.", L"Ordina per nome. Premuto=attivo. Di nuovo: asc→desc→off.", L"Ordenar por nombre. Hundido=activo. Clic otra vez: asc→desc→off.", L"이름 정렬. 눌림=유효. 다시 클릭: 오름→내림→해제.", L"按名称排序。按下=有效。再点：升→降→关。", L"ترتيب بالاسم. مضغوط=نشط. إعادة النقر: تصاعدي→تنازلي→إيقاف.", L"Сортировка по имени. Нажат=вкл. Снова: возр→убыв→выкл.", L"Nach Name. Gedrueckt=aktiv. Nochmal: auf→ab→aus.", L"Ordenar por nome. Pressionado=ativo. Clique de novo: asc→desc→off.", L"Sorteren op naam. Ingedrukt=actief. Opnieuw: oplopend→aflopend→uit.", L"Sortuj wg nazwy. Wcisniety=wl. Ponownie: rosn→malej→off.", L"Ada gore sirala. Basili=aktif. Tekrar: artan→azalan→kapat."));
	if (m_sortArt.GetSafeHwnd())
		addTip(m_sortArt, LL14(L"アーティストで並べ替え。押下中=有効。再クリックで昇順→降順→解除。", L"Sort by artist. Pressed=active. Click again: asc→desc→off.", L"Trier par artiste. Enfonce=actif. Reclic: asc→desc→off.", L"Ordina per artista. Premuto=attivo. Di nuovo: asc→desc→off.", L"Ordenar por artista. Hundido=activo. Clic otra vez: asc→desc→off.", L"아티스트 정렬. 눌림=유효. 다시 클릭: 오름→내림→해제.", L"按艺术家排序。按下=有效。再点：升→降→关。", L"ترتيب بالفنان. مضغوط=نشط. إعادة النقر: تصاعدي→تنازلي→إيقاف.", L"Сортировка по исполнителю. Нажат=вкл. Снова: возр→убыв→выкл.", L"Nach Interpret. Gedrueckt=aktiv. Nochmal: auf→ab→aus.", L"Ordenar por artista. Pressionado=ativo. Clique de novo: asc→desc→off.", L"Sorteren op artiest. Ingedrukt=actief. Opnieuw: oplopend→aflopend→uit.", L"Sortuj wg artysty. Wcisniety=wl. Ponownie: rosn→malej→off.", L"Sanatciya gore sirala. Basili=aktif. Tekrar: artan→azalan→kapat."));
	if (m_sortAlb.GetSafeHwnd())
		addTip(m_sortAlb, LL14(L"アルバムで並べ替え。押下中=有効。再クリックで昇順→降順→解除。", L"Sort by album. Pressed=active. Click again: asc→desc→off.", L"Trier par album. Enfonce=actif. Reclic: asc→desc→off.", L"Ordina per album. Premuto=attivo. Di nuovo: asc→desc→off.", L"Ordenar por album. Hundido=activo. Clic otra vez: asc→desc→off.", L"앨범 정렬. 눌림=유효. 다시 클릭: 오름→내림→해제.", L"按专辑排序。按下=有效。再点：升→降→关。", L"ترتيب بالألبوم. مضغوط=نشط. إعادة النقر: تصاعدي→تنازلي→إيقاف.", L"Сортировка по альбому. Нажат=вкл. Снова: возр→убыв→выкл.", L"Nach Album. Gedrueckt=aktiv. Nochmal: auf→ab→aus.", L"Ordenar por album. Pressionado=ativo. Clique de novo: asc→desc→off.", L"Sorteren op album. Ingedrukt=actief. Opnieuw: oplopend→aflopend→uit.", L"Sortuj wg albumu. Wcisniety=wl. Ponownie: rosn→malej→off.", L"Albume gore sirala. Basili=aktif. Tekrar: artan→azalan→kapat."));
	if (m_sortTime.GetSafeHwnd())
		addTip(m_sortTime, LL14(L"時間で並べ替え。押下中=有効。再クリックで昇順→降順→解除。", L"Sort by duration. Pressed=active. Click again: asc→desc→off.", L"Trier par durée. Enfonce=actif. Reclic: asc→desc→off.", L"Ordina per durata. Premuto=attivo. Di nuovo: asc→desc→off.", L"Ordenar por duracion. Hundido=activo. Clic otra vez: asc→desc→off.", L"시간 정렬. 눌림=유효. 다시 클릭: 오름→내림→해제.", L"按时长排序。按下=有效。再点：升→降→关。", L"ترتيب بالمدة. مضغوط=نشط. إعادة النقر: تصاعدي→تنازلي→إيقاف.", L"Сортировка по длительности. Нажат=вкл. Снова: возр→убыв→выкл.", L"Nach Dauer. Gedrueckt=aktiv. Nochmal: auf→ab→aus.", L"Ordenar por duração. Pressionado=ativo. Clique de novo: asc→desc→off.", L"Sorteren op duur. Ingedrukt=actief. Opnieuw: oplopend→aflopend→uit.", L"Sortuj wg czasu. Wcisniety=wl. Ponownie: rosn→malej→off.", L"Sureye gore sirala. Basili=aktif. Tekrar: artan→azalan→kapat."));
	addTip(m_findup, LL14(L"下方向(リスト後方)に検索します。", L"Search downward in the list.", L"Chercher vers le bas.", L"Cerca in basso.", L"Buscar abajo.", L"아래로 검색.", L"向下搜索。", L"بحث للأسفل.", L"Искать вниз.", L"Abwarts suchen.", L"Buscar abaixo.", L"Omlaag zoeken.", L"Szukaj w dol.", L"Asagi ara."));
	addTip(m_finddown, LL14(L"上方向(リスト前方)に検索します。", L"Search upward in the list.", L"Chercher vers le haut.", L"Cerca in alto.", L"Buscar arriba.", L"위로 검색.", L"向上搜索。", L"بحث للأعلى.", L"Искать вверх.", L"Aufwarts suchen.", L"Buscar acima.", L"Omhoog zoeken.", L"Szukaj w gore.", L"Yukari ara."));
	addTip(m_lsup, LL14(L"選択曲を一番上へ移動。", L"Move to top.", L"Tout en haut.", L"In cima.", L"Al principio.", L"맨 위로.", L"移到顶部。", L"إلى الأعلى.", L"В начало.", L"Ganz nach oben.", L"Para o topo.", L"Naar boven.", L"Na gore.", L"En uste."));
	addTip(m_up, LL14(L"選択曲を上へ移動。", L"Move up.", L"Monter.", L"Su.", L"Subir.", L"위로.", L"上移。", L"لأعلى.", L"Вверх.", L"Hoch.", L"Cima.", L"Omhoog.", L"W gore.", L"Yukarı."));
	addTip(m_down, LL14(L"選択曲を下へ移動。", L"Move down.", L"Descendre.", L"Giu.", L"Bajar.", L"아래로.", L"下移。", L"لأسفل.", L"Вниз.", L"Runter.", L"Baixo.", L"Omlaag.", L"W dół.", L"Aşağı."));
	addTip(m_lsdown, LL14(L"選択曲を一番下へ移動。", L"Move to bottom.", L"Tout en bas.", L"In fondo.", L"Al final.", L"맨 아래로.", L"移到底部。", L"إلى الأسفل.", L"В конец.", L"Ganz nach unten.", L"Para o final.", L"Naar beneden.", L"Na dol.", L"En alta."));
	addTip(m_tip, LL14(L"行ツールチップの表示を切り替えます。", L"Toggle row tooltips.", L"Info-bulles des lignes.", L"Suggerimenti righe.", L"Sugerencias de filas.", L"행 툴팁 표시 전환.", L"切换行工具提示。", L"تبديل تلميحات الصفوف.", L"Подсказки строк.", L"Zeilen-Tooltips.", L"Dicas de linha.", L"Rij-tooltips.", L"Etykiety wierszy.", L"Satır ipuçları."));
	addTip(m_mini, LL14(L"最小化/復帰をメイン画面と連動させます。", L"Sync minimize/restore with main window.", L"Synchroniser min./rest.", L"Sincronizza min./rip.", L"Sincronizar min./rest.", L"최소화/복원 연동.", L"最小化/还原联动。", L"تزامن التصغير/الاستعادة.", L"Синхр. сверт./восст.", L"Min./Wiederh. synchron.", L"Sincronizar min./rest.", L"Min./herstel synch.", L"Synch. min./przywr.", L"Min./geri yükleme eşitle."));
	addTip(m_savemp3, LL14(L"内蔵音源の再生時に途中保存を有効にします。", L"Enable resume save for built-in audio formats.", L"Reprise pour les formats audio integres.", L"Ripresa per i formati audio interni.", L"Reanudar para formatos de audio internos.", L"내장 음원 재생 시 위치 저장.", L"内置音源续播保存。", L"حفظ موضع للصيغ الصوتية المدمجة.", L"Сохранение позиции для встроенных форматов.", L"Position für eingebaute Audioformate speichern.", L"Retomar formatos de audio internos.", L"Hervatten voor ingebouwde audio.", L"Wznawianie wbudowanych formatow.", L"Dahili ses formatlari için konum kaydi."));
	addTip(m_saveds, LL14(L"DirectShow(動画等)で途中保存を有効にします。", L"Enable resume save for DirectShow.", L"Reprise pour DirectShow.", L"Ripresa per DirectShow.", L"Reanudar para DirectShow.", L"DirectShow 위치 저장.", L"DirectShow续播保存。", L"حفظ موضع DirectShow.", L"Сохранение позиции DirectShow.", L"DirectShow-Position.", L"Retomar DirectShow.", L"DirectShow hervatten.", L"Wznawianie DirectShow.", L"DirectShow surdurme."));
	addTip(m_savewav, LL14(L"再生中の音声をWAVファイルへ保存します。", L"Save playback audio to a WAV file.", L"Enregistrer l'audio en WAV.", L"Salva l'audio in WAV.", L"Guardar audio en WAV.", L"재생 음을 WAV로 저장.", L"将播放音频保存为WAV。", L"حفظ الصوت كـ WAV.", L"Сохранить звук в WAV.", L"Audio als WAV speichern.", L"Salvar audio em WAV.", L"Audio opslaan als WAV.", L"Zapis audio jako WAV.", L"Sesi WAV olarak kaydet."));
	addTip(m_micmix, LL14(L"WAV保存ONのとき、マイクを再生PCMにミックスして書き出します。VCチェックONならボイスチェンジャー設定も適用。", L"With Save WAV on, mix microphone into the saved PCM. VC check applies Voice Changer settings.", L"Si Sauver WAV est ON, mixer le micro dans le PCM. Case VC = réglages changeur de voix.", L"Con Salva WAV, mixa il microfono nel PCM. Spunta VC = impostazioni cambia voce.", L"Con Guardar WAV, mezcla el micro en el PCM. Casilla VC = ajustes del cambiador.", L"WAV 저장 ON이면 마이크를 PCM에 믹스. VC 체크 시 보이스 체인저 적용.", L"WAV保存开启时将麦克风混入PCM。勾选VC则应用变声设置。", L"مع حفظ WAV يُمزج الميكروفون في PCM. تأشير VC يطبق إعدادات مغير الصوت.", L"При WAV — микс микрофона в PCM. Галочка VC — настройки изменения голоса.", L"Bei WAV-Speichern Mikrofon in PCM mischen. VC-Haken = Stimmenwandler.", L"Com Salvar WAV, misturar microfone no PCM. Marca VC = ajustes do modificador.", L"Bij WAV-opslaan microfoon in PCM mixen. VC-vink = stemvervormer.", L"Przy zapisie WAV zmiksuj mikrofon do PCM. Zaznaczenie VC = zmiana głosu.", L"WAV kaydı açıkken mikrofonu PCM'e karıştır. VC işareti ses değiştirici ayarlarını uygular."));
	if (m_vcApply.GetSafeHwnd())
		addTip(m_vcApply, LL14(L"ONでボイスチェンジャー設定をマイクミックスへ適用", L"When ON, apply Voice Changer settings to mic mix", L"ON = appliquer les réglages VC au mix micro", L"ON = applica impostazioni VC al mix micro", L"ON = aplicar ajustes VC a la mezcla de mic", L"ON이면 VC 설정을 마이크 믹스에 적용", L"开启后将变声设置应用到麦克风混音", L"عند التشغيل تُطبق إعدادات VC على مزج الميك", L"ON — применить настройки VC к миксу микрофона", L"EIN = VC-Einstellungen auf Mic-Mix anwenden", L"ON = aplicar ajustes de VC ao mix do micro", L"AAN = VC-instellingen op mic-mix toepassen", L"ON = zastosuj ustawienia VC do miksu mikrofonu", L"Açıkken VC ayarlarını mik karışımına uygula"));
	if (m_vcOpen.GetSafeHwnd())
		addTip(m_vcOpen, LL14(L"ボイスチェンジャー設定画面を開く", L"Open Voice Changer settings", L"Ouvrir les réglages du changeur de voix", L"Apri impostazioni cambia voce", L"Abrir ajustes del cambiador de voz", L"보이스 체인저 설정 열기", L"打开变声器设置", L"فتح إعدادات مغير الصوت", L"Открыть настройки изменения голоса", L"Stimmenwandler-Einstellungen öffnen", L"Abrir ajustes do modificador de voz", L"Stemvervormer-instellingen openen", L"Otwórz ustawienia zmiany głosu", L"Ses değiştirici ayarlarını aç"));
	addTip(m_miclev, LL14(L"マイクのミックスレベル(0〜200%)。端末は設定画面で選択。", L"Mic mix level (0-200%). Device is selected in Settings.", L"Niveau mix micro (0-200%). Périphérique dans Paramètres.", L"Livello mix micro (0-200%). Dispositivo in Impostazioni.", L"Nivel mix micro (0-200%). Dispositivo en Ajustes.", L"마이크 믹스 레벨(0~200%). 장치는 설정에서 선택.", L"麦克风混音电平(0–200%)。设备在设置中选择。", L"مستوى مزج الميكروفون (0-200%). الجهاز من الإعدادات.", L"Уровень микса (0–200%). Устройство — в настройках.", L"Mikrofon-Mixpegel (0–200%). Gerät in den Einstellungen.", L"Nível de mix (0-200%). Dispositivo em Configurações.", L"Microfoon-mixniveau (0-200%). Apparaat in Instellingen.", L"Poziom miksu (0–200%). Urządzenie w Ustawieniach.", L"Mikrofon karışım seviyesi (0-200%). Aygıt Ayarlar'da."));
	addTip(m_micMeter, LL14(L"マイク入力レベル。マイクミックスONで反応します（音量確認用）。", L"Mic level. Moves when Mic mix is ON (for level check).", L"Niveau micro. Réagit si Mix micro ON (contrôle niveau).", L"Livello micro. Reagisce con Mix micro ON (controllo livello).", L"Nivel de micro. Reaccióna con Mezcla micro ON (comprobar nivel).", L"마이크 레벨. 마이크 믹스 ON이면 반응(음량 확인용).", L"麦克风电平。麦克风混音开启时会动（用于确认音量）。", L"مستوى الميكروفون. يتحرك عند مزج الميكروفون (لفحص المستوى).", L"Уровень микрофона. Реагирует при микс ON (проверка уровня).", L"Mikrofonpegel. Reagiert bei Mix ON (Pegelprufung).", L"Nível do microfone. Reage com Mix ON (checagem de nível).", L"Microfoonniveau. Reageert bij Mix ON (niveaucheck).", L"Poziom mikrofonu. Reaguje przy Mix ON (kontrola poziomu).", L"Mikrofon seviyesi. Karışım açıkken tepki verir (seviye kontrolü)."));
	addTip(m_micdevRefresh, LL14(L"マイク端末を再列挙します。挿抜が反映されないとき用（通常は自動）。", L"Rescan mic devices. Use if hot-plug was missed (usually automatic).", L"Rescanner le micro si le branche a ete rate (sinon auto).", L"Rileva micro se l'inserimento e stato perso (di solito auto).", L"Redetectar micro si fallo el hot-plug (normalmente auto).",
		L"마이크 장치를 다시 검색. 자동 반영이 안 될 때.", L"重新枚举麦克风。热插拔未反映时用（通常自动）。", L"إعادة تعداد الميكروفون إن فات الإدراج (عادة تلقائي).", L"Пересканировать микрофон, если вставка не подхватилась.", L"Mikrofon neu auflisten, falls Hotplug verpasst (sonst auto).",
		L"Reenumerar microfone se o hot-plug falhou (normalmente auto).", L"Micro opnieuw scannen als hot-plug miste (meestal auto).", L"Wykryj mikrofon ponownie, gdy hot-plug nie zadziałał.", L"Mikrofon hot-plug kaçtıysa yeniden tara (genelde otomatik)."));
	if (m_loopdev.GetSafeHwnd())
		addTip(m_loopdev, LL14(L"システム音／録音の再生端末（ループバック元）。挿抜は自動反映。", L"Playback device for system/loopback capture. Hot-plug updates automatically.", L"Périphérique de lecture pour la capture système. Hot-plug auto.", L"Dispositivo di riproduzione per cattura di sistema. Hot-plug auto.", L"Dispositivo de reproducción para captura del sistema. Hot-plug auto.",
			L"시스템/루프백 녹음용 재생 장치. 삽탈 자동 반영.", L"系统音/环回录音的播放设备。热插拔自动更新。", L"جهاز التشغيل لالتقاط صوت النظام. تحديث تلقائي.", L"Устройство воспроизведения для системного захвата. Авто-обновление.", L"Wiedergabegerät für System-/Loopback-Aufnahme. Hotplug automatisch.",
			L"Dispositivo de reprodução para captura do sistema. Hot-plug auto.", L"Afspeelapparaat voor systeem/loopback-opname. Hot-plug auto.", L"Urządzenie odtwarzania do przechwytywania systemu. Hot-plug auto.", L"Sistem/loopback kayıt için oynatma aygıtı. Hot-plug otomatik."));
	if (m_loopdevRefresh.GetSafeHwnd())
		addTip(m_loopdevRefresh, LL14(L"再生端末を再列挙します。挿抜が反映されないとき用（通常は自動）。", L"Rescan playback devices. Use if hot-plug was missed (usually automatic).", L"Rescanner la lecture si le branche a ete rate (sinon auto).", L"Rileva riproduzione se l'inserimento e stato perso (di solito auto).", L"Redetectar reproducción si fallo el hot-plug (normalmente auto).",
			L"재생 장치를 다시 검색. 자동 반영이 안 될 때.", L"重新枚举播放设备。热插拔未反映时用（通常自动）。", L"إعادة تعداد التشغيل إن فات الإدراج (عادة تلقائي).", L"Пересканировать вывод, если вставка не подхватилась.", L"Wiedergabe neu auflisten, falls Hotplug verpasst (sonst auto).",
			L"Reenumerar reprodução se o hot-plug falhou (normalmente auto).", L"Afspeel opnieuw scannen als hot-plug miste (meestal auto).", L"Wykryj odtwarzanie ponownie, gdy hot-plug nie zadziałał.", L"Oynatma hot-plug kaçtıysa yeniden tara (genelde otomatik)."));
	addTip(m_record, LL14(L"他デバイスの音を録音して WAV/mp3/FLAC を作ります。", L"Record other device audio to WAV/mp3/FLAC.", L"Enregistrer l'audio d'un autre périphérique en WAV/mp3/FLAC.", L"Registra audio da altro dispositivo in WAV/mp3/FLAC.", L"Grabar audio de otro dispositivo a WAV/mp3/FLAC.", L"다른 장치 음을 WAV/mp3/FLAC로 녹음.", L"录制其他设备音频为 WAV/mp3/FLAC。", L"تسجيل صوت جهاز آخر إلى WAV/mp3/FLAC.", L"Запись звука другого устройства в WAV/mp3/FLAC.", L"Audio eines anderen Geräts als WAV/mp3/FLAC aufnehmen.", L"Gravar áudio de outro dispositivo em WAV/mp3/FLAC.", L"Audio van ander apparaat opnemen als WAV/mp3/FLAC.", L"Nagraj dźwięk innego urządzenia do WAV/mp3/FLAC.", L"Başka aygıt sesini WAV/mp3/FLAC olarak kaydet."));
	addTip(m_capture, LL14(L"画面と音声をキャプチャします（プレビュー付き）。", L"Capture screen and audio (with preview).", L"Capturer l'écran et l'audio (avec aperçu).", L"Cattura schermo e audio (con anteprima).", L"Capturar pantalla y audio (con vista previa).", L"화면과 음성을 캡처합니다(미리보기 포함).", L"捕获画面与音频（含预览）。", L"التقاط الشاشة والصوت (مع معاينة).", L"Захват экрана и звука (с предпросмотром).", L"Bildschirm und Audio aufnehmen (mit Vorschau).", L"Capturar tela e áudio (com prévia).", L"Scherm en audio opnemen (met voorbeeld).", L"Przechwyć ekran i dźwięk (z podglądem).", L"Ekran ve sesi yakala (önizlemeli)."));
	if (m_botDj.GetSafeHwnd())
		addTip(m_botDj, LL14(L"DJパッドを開きます。", L"Open DJ Pad.", L"Ouvrir le pad DJ.", L"Apri pad DJ.", L"Abrir pad DJ.", L"DJ 패드 열기.", L"打开 DJ 垫。", L"فتح لوحة DJ.", L"Открыть DJ-панель.", L"DJ-Pad öffnen.", L"Abrir pad DJ.", L"DJ-pad openen.", L"Otworz pad DJ.", L"DJ panelini ac."));
	if (m_botTag.GetSafeHwnd())
		addTip(m_botTag, LL14(L"タグのメニューを開きます。選択曲の編集と、プレイリスト外の一覧編集 (F2 は選択曲)。", L"Open the tag menu. Edit the selection, or a grid that is not tied to the playlist (F2 edits the selection).", L"Ouvre le menu des tags. Édition de la sélection, ou une grille hors liste (F2 = sélection).", L"Apre il menu tag. Modifica la selezione, o una griglia fuori playlist (F2 = selezione).", L"Abre el menu de etiquetas. Editar la selección, o una tabla fuera de la lista (F2 = selección).", L"태그 메뉴를 엽니다. 선택 곡 편집과, 재생목록과 무관한 목록 (F2는 선택 곡).", L"打开标签菜单。可编辑所选，或与播放列表无关的一览 (F2 为所选)。", L"يفتح قائمة الوسوم. تحرير التحديد، أو جدول خارج القائمة (F2 للتحديد).", L"Открыть меню тегов. Правка выбора или таблица вне плейлиста (F2 — выбор).", L"Tag-Menue. Auswahl bearbeiten oder eine Tabelle ausserhalb der Playlist (F2 = Auswahl).", L"Abre o menu de tags. Editar a selecao, ou uma grelha fora da lista (F2 = selecao).", L"Tagmenu. Selectie bewerken, of een tabel los van de afspeellijst (F2 = selectie).", L"Menu tagów. Edycja zaznaczenia albo tabela poza playlista (F2 = zaznaczenie).", L"Etiket menüsü. Secimi duzenle, veya liste disi tablo (F2 = seçim)."));
	if (m_botBpm.GetSafeHwnd())
		addTip(m_botBpm, LL14(L"BPM を多段計測します（拍子・音符価も推定）。", L"Multipass BPM measure (also meter and note value).", L"Mesure BPM multipasse (mesure et valeur de note).", L"Misura BPM multipass (metro e valore nota).", L"Medir BPM multipase (compas y valor de nota).", L"BPM 다단 측정(박자·음표도 추정).", L"多段测量 BPM（并估计拍号与音符）。", L"قياس BPM متعدد (وميزان وقيمة نغمة).", L"Многопроходное BPM (также размер и длительность).", L"BPM mehrfach messen (auch Taktart und Notenwert).", L"Medir BPM multipasse (compasso e valor de nota).", L"BPM multipass meten (ook maatsoort en nootwaarde).", L"Wieloprzebiegowy BPM (tez metrum i wartosc nuty).", L"Cok gecisli BPM olc (olcu ve nota degeri de)."));
	if (m_botSleep.GetSafeHwnd())
		addTip(m_botSleep, LL14(L"スリープタイマーを設定します。", L"Set sleep timer.", L"Regler la minuterie de veille.", L"Imposta timer sleep.", L"Configurar temporizador de sueño.", L"슬립 타이머 설정.", L"设置睡眠定时器。", L"ضبط مؤقت النوم.", L"Настроить таймер сна.", L"Schlaf-Timer setzen.", L"Definir temporizador de sono.", L"Slaaptimer instellen.", L"Ustaw timer snu.", L"Uyku zamanlayicisini ayarla."));
	if (m_botMirror.GetSafeHwnd())
		addTip(m_botMirror, LL14(L"ミラー出力設定を開きます。", L"Open mirror output settings.", L"Ouvrir la sortie miroir.", L"Apri uscita mirror.", L"Abrir salida espejo.", L"미러 출력 설정.", L"打开镜像输出。", L"فتح خرج المرآة.", L"Открыть зеркальный выход.", L"Spiegelausgabe öffnen.", L"Abrir saída espelho.", L"Spiegelaudio openen.", L"Otworz wyjscie lustrzane.", L"Ayna çıkış ayarlarıni ac."));
	if (m_botSsViz.GetSafeHwnd())
		addTip(m_botSsViz, LL14(L"SS ビジュアライザを開きます。", L"Open SS visualizer.", L"Ouvrir le visualiseur SS.", L"Apri visualizzatore SS.", L"Abrir visualizador SS.", L"SS 비주얼 열기.", L"打开 SS 可视化。", L"فتح عارض SS.", L"Открыть SS-визуализатор.", L"SS-Visualizer öffnen.", L"Abrir visual SS.", L"SS-visualizer openen.", L"Otworz wizual SS.", L"SS gorseli ac."));
	if (m_botAlarm.GetSafeHwnd())
		addTip(m_botAlarm, LL14(L"アラームのON/OFFを切り替えます。", L"Toggle alarm on/off.", L"Activer/desactiver l'alarme.", L"Attiva/disattiva sveglia.", L"Activar/desactivar alarma.", L"알람 ON/OFF.", L"开关闹钟。", L"تشغيل/إيقاف المنبه.", L"Вкл/выкл будильник.", L"Wecker ein/aus.", L"Ligar/desligar alarme.", L"Wekker aan/uit.", L"Włącz/wylacz budzik.", L"Alarm ac/kapa."));
	if (m_botRemote.GetSafeHwnd())
		addTip(m_botRemote, LL14(L"ローカルリモート (HTTP) を切り替えます。", L"Toggle local remote (HTTP).", L"Basculer la telecommande locale (HTTP).", L"Attiva/disattiva remote locale (HTTP).", L"Alternar remoto local (HTTP).", L"로컬 리모트(HTTP) 전환.", L"切换本地遥控 (HTTP)。", L"تبديل التحكم المحلي (HTTP).", L"Переключить локальный пульт (HTTP).", L"Lokalfernbedienung (HTTP) umschalten.", L"Alternar remoto local (HTTP).", L"Lokale bediening (HTTP) wisselen.", L"Przelacz pilot lokalny (HTTP).", L"Yerel uzaktan (HTTP) ac/kapa."));
	if (m_botVst.GetSafeHwnd())
		addTip(m_botVst, LL14(L"VSTホスト（配線・MIDI入力）", L"VST host (wiring / MIDI in)", L"Hote VST (cablage / entree MIDI)", L"Host VST (cablaggio / MIDI in)", L"Host VST (cableado / MIDI in)", L"VST 호스트(배선/MIDI 입력)", L"VST主机（接线/MIDI输入）", L"مضيف VST (توصيل/إدخال MIDI)", L"Хост VST (коммутация/MIDI in)", L"VST-Host (Verdrahtung/MIDI-In)", L"Host VST (cabos/MIDI in)", L"VST-host (bedrading/MIDI in)", L"Host VST (okablowanie/MIDI in)", L"VST host (kablolama/MIDI giris)"));
	if (m_botMidi.GetSafeHwnd())
		addTip(m_botMidi, LL14(
			L"FM/MIDIモニタを開閉します（開いているあいだ凹みます）。",
			L"Toggle the FM/MIDI monitor (stays depressed while open).",
			L"Afficher/masquer le moniteur FM/MIDI (enfonce tant qu'il est ouvert).",
			L"Apri/chiudi il monitor FM/MIDI (premuto mentre e aperto).",
			L"Abrir/cerrar el monitor FM/MIDI (hundido mientras esta abierto).",
			L"FM/MIDI 모니터 열기/닫기(열려 있는 동안 눌림).",
			L"打开/关闭 FM/MIDI 监视器（打开时保持按下）。",
			L"فتح/إغلاق مراقب FM/MIDI (يبقى مضغوطاً وهو مفتوح).",
			L"Открыть/закрыть FM/MIDI-монитор (утоплен, пока открыт).",
			L"FM/MIDI-Monitor ein/aus (eingedruckt solange offen).",
			L"Abrir/fechar o monitor FM/MIDI (afundado enquanto aberto).",
			L"FM/MIDI-monitor aan/uit (ingedrukt zolang open).",
			L"Włącz/wylacz monitor FM/MIDI (wcisniety gdy otwarty).",
			L"FM/MIDI monitoru ac/kapa (acikken basili kalir)."));
	if (m_botCd.GetSafeHwnd())
		addTip(m_botCd, LL14(L"CDプレイヤー（再生・取り込み・曲目検索・書き込み）", L"CD player (play / rip / lookup / burn)", L"Lecteur CD (lecture / extraction / recherche / gravure)", L"Lettore CD (play / estrazione / ricerca / masterizza)", L"Reproductor CD (reproducir / extraer / buscar / grabar)", L"CD 플레이어(재생/추출/검색/굽기)", L"CD播放器（播放/抓轨/检索/刻录）", L"مشغل CD (تشغيل/استخراج/بحث/حرق)", L"CD-плеер (воспроизведение/извлечение/поиск/запись)", L"CD-Player (Play/Rip/Suche/Brennen)", L"Leitor de CD (play / extrair / pesquisa / gravar)", L"CD-speler (afspelen / rippen / zoeken / branden)", L"Odtwarzacz CD (odtwarzanie / zgrywanie / szukanie / nagranie)", L"CD oynatıcı (oynat / aktar / ara / yaz)"));
	if (m_botOmake.GetSafeHwnd())
		addTip(m_botOmake, LL14(
			L"おまけゲーム（スカイレーシング「シュリザングヴェルグ」・迷路「ワンダリングロード」・タクティクス「らいらX-シクロネーションムートス-」）を選んで遊びます。",
			L"Pick a bonus game (Sky Racing \"Shurizangvelg\", Maze \"Wandering Road\", Tactics \"Raira X - Cyclonation Mootos -\").",
			L"Choisir un jeu bonus (Sky Racing « Shurizangvelg », Labyrinthe « Route Errante », Tactique « Raira X - Cyclonation Mootos - »).",
			L"Scegli un gioco extra (Sky Racing \"Shurizangvelg\", Labirinto \"Strada Errante\", Tattica \"Raira X - Cyclonation Mootos -\").",
			L"Elegir un juego extra (Sky Racing \"Shurizangvelg\", Laberinto \"Camino Errante\", Tácticas \"Raira X - Cyclonation Mootos -\").",
			L"보너스 게임(스카이 레이싱 「슈리장그벨그」·미로 「원더링 로드」·택틱스 「라이라 X-사이클로네이션 무토스-」)을 골라 플레이합니다.",
			L"选择附赠游戏（天空竞速「修利赞格维尔格」、迷宫「漫游之路」、战棋「莱拉X-环旋穆托斯-」）。",
			L"اختر لعبة إضافية (سباق السماء \"شوريزانغفيرغ\"، متاهة \"طريق التجوال\"، تكتيك \"رايرا X - سيكلونيشن موتوس -\").",
			L"Выбрать бонусную игру (Небесные гонки «Шуризангверг», Лабиринт «Блуждающая дорога», Тактика «Райра X - Циклонейшн Мутос -»).",
			L"Bonusspiel wählen (Sky-Racing „Shurizangvelg“, Labyrinth „Wandernder Pfad“, Taktik „Raira X - Cyclonation Mootos -“).",
			L"Escolher um jogo extra (Sky Racing \"Shurizangvelg\", Labirinto \"Estrada Errante\", Táticas \"Raira X - Cyclonation Mootos -\").",
			L"Kies een bonusspel (Sky Racing \"Shurizangvelg\", Doolhof \"Dolende Weg\", Tactiek \"Raira X - Cyclonation Mootos -\").",
			L"Wybierz grę dodatkową (Sky Racing „Shurizangvelg”, Labirynt „Błądząca Droga”, Taktyka „Raira X - Cyclonation Mootos -”).",
			L"Ekstra oyun seç (Gökyüzü Yarışı \"Shurizangvelg\", Labirent \"Gezgin Yol\", Taktik \"Raira X - Cyclonation Mootos -\")."));
	if (m_botShortCfg.GetSafeHwnd())
		addTip(m_botShortCfg, LL14(L"下部ショートカットの表示を切り替えます。ファルコム特化画面と保存のリセットもここから開けます。", L"Show or hide the bottom shortcuts. Falcom screen and reset-saved are here too.", L"Afficher ou masquer les raccourcis du bas. Écran Falcom et reinitialisation aussi.", L"Mostra o nascondi le scorciatoie in basso. Anche schermata Falcom e reset.", L"Mostrar u ocultar los atajos de abajo. También pantalla Falcom y restablecer.", L"하단 단축 버튼 표시를 바꿉니다. 팔콤 화면과 저장 초기화도 여기.", L"切换底栏快捷按钮。Falcom画面和重置已存也在这里。", L"إظهار أو إخفاء اختصارات الأسفل. شاشة Falcom وإعادة التعيين أيضاً.", L"Показать или скрыть нижние кнопки. Экран Falcom и сброс тоже здесь.", L"Untere Kurzbefehle ein/aus. Falcom-Bildschirm und Zurücksetzen auch hier.", L"Mostrar ou ocultar os atalhos de baixo. Tela Falcom e redefinir também.", L"Onderste snelknoppen tonen of verbergen. Falcom-scherm en reset ook hier.", L"Pokaż lub ukryj dolne skroty. Ekran Falcom i reset tez tutaj.", L"Alt kisayollari göster veya gizle. Falcom ekrani ve sifirlama da burada."));
	if (m_botRairaX.GetSafeHwnd())
		addTip(m_botRairaX, LL14(
			L"タクティクス「らいらX-シクロネーションムートス-」を開きます。おまけメニューにも残しています。",
			L"Open Tactics \"Raira X - Cyclonation Mootos -\". It also stays in the Extras menu.",
			L"Ouvre Tactique « Raira X - Cyclonation Mootos - ». Il reste aussi dans Extras.",
			L"Apre Tattica \"Raira X - Cyclonation Mootos -\". Resta anche nel menu Extra.",
			L"Abre Tácticas \"Raira X - Cyclonation Mootos -\". También sigue en Extras.",
			L"택틱스 「라이라 X-사이클로네이션 무토스-」를 엽니다. 보너스 메뉴에도 남아 있습니다.",
			L"打开战棋「莱拉X-环旋穆托斯-」。附赠菜单里也还在。",
			L"يفتح تكتيك \"رايرا X - سيكلونيشن موتوس -\". يبقى أيضاً في الإضافات.",
			L"Открыть Тактику «Райра X - Циклонейшн Мутос -». Она также в меню бонусов.",
			L"Öffnet Taktik „Raira X - Cyclonation Mootos -“. Bleibt auch im Extra-Menü.",
			L"Abre Táticas \"Raira X - Cyclonation Mootos -\". Continua também em Extras.",
			L"Opent Tactiek \"Raira X - Cyclonation Mootos -\". Blijft ook in Extra's.",
			L"Otwiera Taktykę „Raira X - Cyclonation Mootos -”. Zostaje też w Dodatkach.",
			L"Taktik \"Raira X - Cyclonation Mootos -\" açar. Ekstralar menüsünde de durur."));
	if (m_botSasami.GetSafeHwnd())
		addTip(m_botSasami, LL14(L"ささみコンポーザ。MML・譜面・ロールのそれぞれで MIDI と FM を選べます。", L"Sasami Composer. Pick MIDI or FM under MML, score, and roll.", L"Compositeur Sasami. Choisir MIDI ou FM sous MML, partition et roll.", L"Compositore Sasami. Scegli MIDI o FM sotto MML, partitura e roll.", L"Compositor Sasami. Elige MIDI o FM en MML, partitura y roll.", L"사사미 컴포저. MML·악보·롤에서 MIDI와 FM을 고릅니다.", L"笹见作曲。MML、乐谱、卷帘里分别选 MIDI 或 FM。", L"ملحن ساسامي. اختر MIDI أو FM تحت MML والنوتة والرول.", L"Композитор Sasami. MIDI или FM в MML, партитуре и ролле.", L"Sasami-Komponist. MIDI oder FM unter MML, Partitur und Rolle.", L"Compositor Sasami. Escolha MIDI ou FM em MML, partitura e roll.", L"Sasami-componist. Kies MIDI of FM onder MML, partituur en roll.", L"Kompozytor Sasami. MIDI albo FM w MML, partyturze i rolce.", L"Sasami besteci. MML, skor ve ruloda MIDI veya FM seç."));
	if (m_botSet.GetSafeHwnd())
		addTip(m_botSet, LL14(L"設定画面を開きます。", L"Open settings.", L"Ouvrir les réglages.", L"Apri le impostazioni.", L"Abrir ajustes.", L"설정 화면을 엽니다.", L"打开设置。", L"فتح الإعدادات.", L"Открыть настройки.", L"Einstellungen öffnen.", L"Abrir configurações.", L"Instellingen openen.", L"Otworz ustawienia.", L"Ayarlari ac."));
	if (m_botFolder.GetSafeHwnd())
		addTip(m_botFolder, LL14(L"フォルダ設定画面を開きます。", L"Open folder settings.", L"Ouvrir les paramètres de dossier.", L"Apri le impostazioni cartella.", L"Abrir la configuración de carpeta.", L"폴더 설정을 엽니다.", L"打开文件夹设置。", L"فتح إعدادات المجلد.", L"Открыть настройки папки.", L"Ordnereinstellungen öffnen.", L"Abrir configurações de pasta.", L"Mapinstellingen openen.", L"Otworz ustawienia folderu.", L"Klasör ayarlarıni ac."));
	if (m_botLrc.GetSafeHwnd())
		addTip(m_botLrc, LL14(L"常時最前面の歌詞ウィンドウを開閉します。", L"Toggle the always-on-top lyrics window.", L"Afficher ou masquer la fenêtre de paroles au premier plan.", L"Mostra o nascondi la finestra testi in primo piano.", L"Mostrar u ocultar la ventana de letra siempre visible.", L"항상 위 가사 창을 여닫습니다.", L"打开或关闭置顶歌词窗口。", L"فتح أو إغلاق نافذة الكلمات الأمامية.", L"Открыть или закрыть окно текста поверх всех.", L"Textfenster im Vordergrund ein/aus.", L"Abrir ou fechar a janela de letra no topo.", L"Songtekstvenster bovenop aan/uit.", L"Otworz lub zamknij okno tekstu na wierzchu.", L"Her zaman ustte soz penceresini ac veya kapat."));
	if (m_botEq.GetSafeHwnd())
		addTip(m_botEq, LL14(L"イコライザーを開きます。", L"Open the equalizer.", L"Ouvrir l'égaliseur.", L"Apri l'equalizzatore.", L"Abrir el ecualizador.", L"이퀄라이저를 엽니다.", L"打开均衡器。", L"فتح المعادل.", L"Открыть эквалайзер.", L"Equalizer öffnen.", L"Abrir o equalizador.", L"Equalizer openen.", L"Otworz korektor.", L"Ekolayzeri ac."));
	addTip(m_saveparam, LL14(L"曲ごとに音量・EQ・テンポ等の全パラメータを記憶し、その曲を再生する度に自動で復元します。", L"Remember all parameters (volume, EQ, tempo, etc.) per song and auto-restore them each time the song plays.", L"Memoriser tous les paramètres par morceau et les restaurer automatiquement.", L"Memorizza tutti i parametri per brano e li ripristina automaticamente.", L"Recuerda todos los parametros por pista y los restaura automaticamente.", L"곡별로 볼륨·EQ·템포 등 모든 파라미터를 기억하고 재생할 때마다 자동 복원합니다.", L"逐曲记忆音量、EQ、速度等所有参数，每次播放该曲时自动恢复。", L"تذكر كل المعلمات لكل أغنية واستعادتها تلقائيًا.", L"Запоминать все параметры для каждого трека и восстанавливать автоматически.", L"Alle Parameter pro Titel merken und automatisch wiederherstellen.", L"Memoriza todos os parametros por faixa e restaura automaticamente.", L"Onthoud alle parameters per nummer en herstel automatisch.", L"Zapamietaj wszystkie parametry na utwor i przywracaj automatycznie.", L"Her parça için tüm parametreleri hatırla ve otomatik geri yükle."));
	addTip(m_resetdata, LL14(L"曲ごとに保存した設定を全削除し、音量50%・拡張100%・EQ等を初期状態へ戻します。", L"Delete all per-song saved settings and reset volume to 50%, ext to 100%, EQ etc. to defaults.", L"Supprimer tous les réglages par morceau et réinitialiser les paramètres.", L"Elimina tutte le impostazioni per brano e ripristina i parametri.", L"Elimina todos los ajustes por pista y restablece los parametros.", L"곡별 저장 설정을 모두 삭제하고 볼륨 50%·확장 100%·EQ 등을 초기화합니다.", L"删除所有逐曲保存的设置，并将音量重置为50%、扩展100%、EQ等为默认。", L"حذف كل الإعدادات المحفوظة لكل أغنية وإعادة الضبط.", L"Удалить все сохранённые настройки треков и сбросить параметры.", L"Alle pro-Titel-Einstellungen löschen und Parameter zurücksetzen.", L"Excluir todas as configurações por faixa e redefinir os parametros.", L"Verwijder alle per-nummer-instellingen en reset de parameters.", L"Usuń wszystkie ustawienia na utwor i zresetuj parametry.", L"Tüm parça ayarlarıni sil ve parametreleri sifirla."));
	addTip(m_kaisuu, LL14(L"連続再生時のループ回数。空欄・0・-1は無制限（ループ曲は5分で次へ）。数字を入れるとその回数。上限は64bit整数。", L"Loop count for continuous play. Empty/0/-1 = unlimited (looped tracks advance at 5 min). A number sets the count (64-bit max).", L"Nombre de boucles. Vide/0/-1 = illimite (5 min pour les boucles). Un nombre = ce compte (max 64 bits).", L"Conteggio loop. Vuoto/0/-1 = illimitato (5 min per i loop). Un numero = il conteggio (max 64 bit).", L"Cuenta de bucle. Vacio/0/-1 = ilimitado (5 min en bucles). Un número = la cuenta (max 64 bits).", L"연속 재생 루프 횟수. 공백·0·-1=무제한(루프 곡은 5분). 숫자=횟수(64비트 상한).", L"连续播放循环次数。空/0/-1=无限（循环曲5分钟后下一首）。数字=次数（64位上限）。", L"عدد الحلقات. فارغ/0/-1=غير محدود (5 دقائق للحلقات). رقم=العدد (حد 64 بت).", L"Число повторов. Пусто/0/-1=без лимита (зацикленные — через 5 мин). Число=счётчик (макс. 64 бит).", L"Schleifenzahl. Leer/0/-1=unbegrenzt (Loops nach 5 Min.). Zahl=Anzahl (64-Bit-Maximum).", L"Contagem de loop. Vazio/0/-1=ilimitado (loops aos 5 min). Número=contagem (max 64 bits).", L"Loopaantal. Leeg/0/-1=onbeperkt (loops na 5 min). Getal=aantal (64-bits max).", L"Liczba petli. Puste/0/-1=bez limitu (petle po 5 min). Liczba=ilosc (max 64 bity).", L"Döngü sayisi. Bos/0/-1=sinirsiz (dongulu 5 dk). Sayi=adet (64-bit ust sinir)."));
	CCustomControlUtility::FinalizeDialogToolTip(m_tooltip, 360, 10000);
	ApplyListTooltipState();
}

// og 所有のまま(EQ/簡易ピアノロールと同じアクリルグループ)にして非アクティブでも
// アクリルを維持しつつ、WS_EX_APPWINDOW でタスクバーに単独ボタンを出す。
BOOL CMediaPlayerDlg::PreCreateWindow(CREATESTRUCT& cs)
{
	if (!CCustomBlurDialogExBase::PreCreateWindow(cs))
		return FALSE;
	cs.dwExStyle |= WS_EX_APPWINDOW;
	cs.style |= WS_MAXIMIZEBOX;
	/* テンプレートの WS_VISIBLE だと Create 完了前に MP だけ先に出る。
	   表示は EnterMediaPlayerMode が、保存済みサブ画面の生成後に行う。 */
	cs.style &= ~WS_VISIBLE;
	return TRUE;
}

BOOL CMediaPlayerDlg::RelayPreTranslateMessage(MSG* pMsg)
{
	// 途中再生確認中は Space/Enter を再生に流さない（確認ダイアログが前面ならここへ来ない）
	if (OggIsResumePromptActive() && pMsg
		&& pMsg->message >= WM_KEYFIRST && pMsg->message <= WM_KEYLAST)
		return TRUE;
	if (pMsg) {
		const HWND hw = pMsg->hwnd;
		if (pMsg->message == WM_MOUSEMOVE || pMsg->message == WM_SETCURSOR) {
			if ((m_tempoL.GetSafeHwnd() && hw == m_tempoL.GetSafeHwnd())
				|| (m_pitchL.GetSafeHwnd() && hw == m_pitchL.GetSafeHwnd()))
				::SetCursor(::LoadCursor(NULL, IDC_HAND));
		}
		if (pMsg->message == WM_LBUTTONDOWN || pMsg->message == WM_LBUTTONDBLCLK) {
			if (m_tempoL.GetSafeHwnd() && hw == m_tempoL.GetSafeHwnd()) {
				OnTempoReset();
				return TRUE;
			}
			if (m_pitchL.GetSafeHwnd() && hw == m_pitchL.GetSafeHwnd()) {
				OnPitchReset();
				return TRUE;
			}
		}
	}
	if (HandlePlaylistItemDragMsg(pMsg))
		return TRUE;
	// 子ボタン上の右クリックは親 OnRButtonUp に届かない → ここでクイックメニュー。
	auto relayBtn = [&](CWnd& btn, void (CMediaPlayerDlg::*fn)(CPoint)) -> BOOL {
		if (!btn.GetSafeHwnd()) return FALSE;
		if (pMsg->message != WM_RBUTTONUP && pMsg->message != WM_CONTEXTMENU) return FALSE;
		if (pMsg->hwnd != btn.GetSafeHwnd()) return FALSE;
		CPoint sp;
		if (pMsg->message == WM_CONTEXTMENU) {
			sp.x = (short)LOWORD(pMsg->lParam);
			sp.y = (short)HIWORD(pMsg->lParam);
			if (sp.x == -1 && sp.y == -1)
				::GetCursorPos(&sp);
		} else {
			sp.x = (short)LOWORD(pMsg->lParam);
			sp.y = (short)HIWORD(pMsg->lParam);
			btn.ClientToScreen(&sp);
		}
		(this->*fn)(sp);
		return TRUE;
	};
	if (relayBtn(m_toolsToggle, &CMediaPlayerDlg::ShowToolsExtrasMenu)) return TRUE;
	if (relayBtn(m_lrcExpand, &CMediaPlayerDlg::ShowLyricsExtrasMenu)) return TRUE;
	if (relayBtn(m_deskLrc, &CMediaPlayerDlg::ShowLyricsExtrasMenu)) return TRUE;
	if (relayBtn(m_settings, &CMediaPlayerDlg::ShowSettingsExtrasMenu)) return TRUE;
	if (relayBtn(m_folder, &CMediaPlayerDlg::ShowFolderExtrasMenu)) return TRUE;
	if (relayBtn(m_eq, &CMediaPlayerDlg::ShowEqButtonExtrasMenu)) return TRUE;
	if (relayBtn(m_fadeout, &CMediaPlayerDlg::ShowFadeExtrasMenu)) return TRUE;
	if (relayBtn(m_renzoku, &CMediaPlayerDlg::ShowPlayModeExtrasMenu)) return TRUE;
	if (relayBtn(m_loop, &CMediaPlayerDlg::ShowPlayModeExtrasMenu)) return TRUE;
	if (relayBtn(m_random, &CMediaPlayerDlg::ShowPlayModeExtrasMenu)) return TRUE;
	if (m_botMirror.GetSafeHwnd() && relayBtn(m_botMirror, &CMediaPlayerDlg::ShowMirrorExtrasMenu)) return TRUE;
	if (m_botRairaX.GetSafeHwnd() && relayBtn(m_botRairaX, &CMediaPlayerDlg::ShowRairaXMenu)) return TRUE;
	if (m_botSleep.GetSafeHwnd()
		&& (pMsg->message == WM_RBUTTONUP || pMsg->message == WM_CONTEXTMENU)
		&& pMsg->hwnd == m_botSleep.GetSafeHwnd()) {
		// LMB と同じスリープメニュー
		OnBotSleep();
		return TRUE;
	}
	if (pMsg->message == WM_RBUTTONUP || pMsg->message == WM_CONTEXTMENU) {
		HWND hw = pMsg->hwnd;
		if (hw && (hw == m_hWnd || ::IsChild(m_hWnd, hw))) {
			const BOOL skipList = (m_list.GetSafeHwnd() && (hw == m_list.GetSafeHwnd() || ::IsChild(m_list.GetSafeHwnd(), hw)));
			const BOOL skipSeek = (m_seek.GetSafeHwnd() && hw == m_seek.GetSafeHwnd());
			TCHAR cls[32] = {};
			::GetClassName(hw, cls, 32);
			const BOOL skipEdit = (_tcsicmp(cls, _T("Edit")) == 0 || _tcsicmp(cls, _T("ComboBox")) == 0);
			const BOOL skipLib = (m_libTree.GetSafeHwnd() && (hw == m_libTree.GetSafeHwnd() || ::IsChild(m_libTree.GetSafeHwnd(), hw)))
				|| (m_libAlbums.GetSafeHwnd() && (hw == m_libAlbums.GetSafeHwnd() || ::IsChild(m_libAlbums.GetSafeHwnd(), hw)))
				|| (m_histList.GetSafeHwnd() && (hw == m_histList.GetSafeHwnd() || ::IsChild(m_histList.GetSafeHwnd(), hw)));
			if (!skipList && !skipSeek && !skipEdit && !skipLib) {
				CPoint sp;
				if (pMsg->message == WM_CONTEXTMENU) {
					sp.x = (short)LOWORD(pMsg->lParam);
					sp.y = (short)HIWORD(pMsg->lParam);
					if (sp.x == -1 && sp.y == -1)
						::GetCursorPos(&sp);
				} else {
					sp.x = (short)LOWORD(pMsg->lParam);
					sp.y = (short)HIWORD(pMsg->lParam);
					::ClientToScreen(hw, &sp);
				}
				CPoint client = sp;
				ScreenToClient(&client);
				OnRButtonUp(0, client);
				return TRUE;
			}
		}
	}
	if (pMsg->message == WM_KEYDOWN && pMsg->wParam == VK_RETURN) {
		CWnd* pFocus = GetFocus();
		if (pFocus && pFocus->GetSafeHwnd() == m_find.GetSafeHwnd()) {
			OnFindUp();  // Enter = 次の候補へ(og の IDOK/終了へ流さない)
			return TRUE;
		}
	}
	if (pMsg->message == WM_KEYDOWN
		&& m_list.GetSafeHwnd() && pMsg->hwnd == m_list.GetSafeHwnd()
		&& pl && ::IsWindow(pl->GetSafeHwnd())
		&& (GetKeyState(VK_CONTROL) & 0x8000) != 0
		&& (GetKeyState(VK_MENU) & 0x8000) == 0) {
		HWND fg = ::GetForegroundWindow();
		DWORD fgPid = 0;
		if (fg) ::GetWindowThreadProcessId(fg, &fgPid);
		if (fgPid && fgPid != ::GetCurrentProcessId())
			return FALSE;
		const WPARAM k = pMsg->wParam;
		if (k == 'A' || k == 'a' || k == 'C' || k == 'c' || k == 'X' || k == 'x' || k == 'V' || k == 'v'
			|| k == 'Z' || k == 'z' || k == 'Y' || k == 'y') {
			if (k == 'A' || k == 'a') {
				OnEditSelAll();
				return TRUE;
			}
			if (pl->HandleListEditKeys(pMsg)) {
				if (k == 'X' || k == 'x' || k == 'V' || k == 'v'
					|| k == 'Z' || k == 'z' || k == 'Y' || k == 'y')
					RefreshList(TRUE);
				return TRUE;
			}
		}
	}
	// ? / で操作ガイド(入力欄フォーカス時は文字入力を優先)
	if (pMsg->message == WM_KEYDOWN && (pMsg->wParam == '?' || pMsg->wParam == VK_OEM_2)) {
		CWnd* pFocus = GetFocus();
		const BOOL inEdit = (pFocus && (pFocus->GetSafeHwnd() == m_find.GetSafeHwnd()
			|| pFocus->IsKindOf(RUNTIME_CLASS(CEdit))));
		if (!inEdit) {
			const BOOL shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
			if (pMsg->wParam == '?' || (pMsg->wParam == VK_OEM_2 && shift)) {
				ShowCheatSheet();
				return TRUE;
			}
		}
	}
	// Ctrl+K = コマンドパレット（入力欄フォーカス時は文字入力を優先）
	if (pMsg->message == WM_KEYDOWN && (pMsg->wParam == 'K' || pMsg->wParam == 'k')
		&& (GetKeyState(VK_CONTROL) & 0x8000) != 0
		&& (GetKeyState(VK_MENU) & 0x8000) == 0) {
		CWnd* pFocus = GetFocus();
		const BOOL inEdit = (pFocus && (pFocus->GetSafeHwnd() == m_find.GetSafeHwnd()
			|| pFocus->IsKindOf(RUNTIME_CLASS(CEdit))));
		if (!inEdit) {
			OpenCommandPalette();
			return TRUE;
		}
	}
	// Soft3D 中 0 = 視点リセット
	if (pMsg->message == WM_KEYDOWN && IsBannerSoft3D()
		&& (pMsg->wParam == '0' || pMsg->wParam == VK_NUMPAD0)) {
		CWnd* pFocus = GetFocus();
		const BOOL inEdit = (pFocus && (pFocus->GetSafeHwnd() == m_find.GetSafeHwnd()
			|| pFocus->IsKindOf(RUNTIME_CLASS(CEdit))));
		if (!inEdit) {
			savedata.mpBanner3dyaw = -220;
			savedata.mpBanner3dpitch = 260;
			savedata.mpBanner3dzoom = 100;
			SyncBannerSoft3DCamFromSave();
			Invalidate(FALSE);
			return TRUE;
		}
	}
	// Space = 再生/一時停止。og(非表示)の IsDialogMessage がフォーカスボタン(Ys6等)を押すのを防ぐ
	// 迷路／空中レースが開いている間は SPACE を再生に使わない
	if (pMsg->message == WM_KEYDOWN && pMsg->wParam == VK_SPACE) {
		/* 譜面の再生確認中は本体の再生／一時停止にしない。 */
		if (ScStaffPreviewIsRunning()) {
			ScStaffPreviewStopFromHost();
			return TRUE;
		}
		if (IsSoft3DMazeOpen() || IsSoft3DMazeActive() || IsSoft3DRaceOpen() || IsSoft3DRaceActive()
			|| IsOmakeTacticsOpen())
			return TRUE;
		CWnd* pFocus = GetFocus();
		const BOOL inEdit = (pFocus && (pFocus->GetSafeHwnd() == m_find.GetSafeHwnd()
			|| pFocus->IsKindOf(RUNTIME_CLASS(CEdit))));
		if (!inEdit) {
			if (plf)
				OnPauseBtn();
			else
				OnPlay();
			return TRUE;
		}
	}
	// R = 現在±フレーズ秒を A-B に（練習用ワンキー）
	if (pMsg->message == WM_KEYDOWN && (pMsg->wParam == 'R' || pMsg->wParam == 'r')) {
		CWnd* pFocus = GetFocus();
		const BOOL inEdit = (pFocus && (pFocus->GetSafeHwnd() == m_find.GetSafeHwnd()
			|| pFocus->IsKindOf(RUNTIME_CLASS(CEdit))));
		if (!inEdit) {
			SetPhraseAbAroundNow();
			return TRUE;
		}
	}
	// [ = A、] = B→A-B開始。有効中にもう一度で解除
	if (pMsg->message == WM_KEYDOWN
		&& (pMsg->wParam == VK_OEM_4 || pMsg->wParam == VK_OEM_6
			|| pMsg->wParam == '[' || pMsg->wParam == ']')) {
		CWnd* pFocus = GetFocus();
		const BOOL inEdit = (pFocus && (pFocus->GetSafeHwnd() == m_find.GetSafeHwnd()
			|| pFocus->IsKindOf(RUNTIME_CLASS(CEdit))));
		if (!inEdit && HandleAbBracketKey(pMsg->wParam))
			return TRUE;
	}
	// 1-8 = キュージャンプ（編集中以外）
	if (pMsg->message == WM_KEYDOWN && pMsg->wParam >= '1' && pMsg->wParam <= '8') {
		CWnd* pFocus = GetFocus();
		const BOOL inEdit = (pFocus && (pFocus->GetSafeHwnd() == m_find.GetSafeHwnd()
			|| pFocus->IsKindOf(RUNTIME_CLASS(CEdit))));
		if (!inEdit) {
			JumpToCueIndex((int)(pMsg->wParam - '1'));
			return TRUE;
		}
	}
	// F2 = タグ編集
	if (pMsg->message == WM_KEYDOWN && pMsg->wParam == VK_F2) {
		CWnd* pFocus = GetFocus();
		const BOOL inEdit = (pFocus && (pFocus->GetSafeHwnd() == m_find.GetSafeHwnd()
			|| pFocus->IsKindOf(RUNTIME_CLASS(CEdit))));
		if (!inEdit) {
			OpenTagEditForSelection();
			return TRUE;
		}
	}
	/* メディアプレイヤー前面時は og の RegisterHotKey が Unregister されている。
	   ←→ を og のホットキーと同じ経路へ渡す（昇格後シークが死ぬのを防ぐ） */
	if (pMsg->message == WM_KEYDOWN
		&& (pMsg->wParam == VK_LEFT || pMsg->wParam == VK_RIGHT)
		&& og && ::IsWindow(og->GetSafeHwnd())) {
		const WPARAM hotId = (pMsg->wParam == VK_RIGHT) ? (WPARAM)8002 : (WPARAM)8003;
		og->SendMessage(WM_HOTKEY, hotId, 0);
		return TRUE;
	}
	return FALSE;
}

BOOL CMediaPlayerDlg::PreTranslateMessage(MSG* pMsg)
{
	if (RelayPreTranslateMessage(pMsg))
		return TRUE;
	// リスト行ツールチップ (CListCtrlA 実装): ツールチップ表示ON時のみリレー
	if (m_list.GetSafeHwnd() && m_tip.GetCheck())
		if (m_list.PreTranslateMessage(pMsg))
			return TRUE;
	// シークホバー時刻ツールチップ
	if (m_seek.GetSafeHwnd())
		m_seek.PreTranslateMessage(pMsg);
	if (m_tooltip.GetSafeHwnd())
		m_tooltip.RelayEvent(pMsg);
	return CCustomBlurDialogExBase::PreTranslateMessage(pMsg);
}

void CMediaPlayerDlg::RequestAppShutdown()
{
	extern volatile LONG g_appExiting;
	InterlockedExchange(&g_appExiting, 1);
	CCC_NkDis();
	/* timerp スタック上で DestroyWindow(レイヤード歌詞)すると ULW/DWM 待ちで戻らない。
	   ここでは描画だけ止め、破棄は og::OnOK に任せる。 */
	DesktopLyricsAbortPaintForExit();
	MpDjPadPrepareAppExit();
	CloseRenderIfOpen();
	SavePos();
	if (og && ::IsWindow(og->GetSafeHwnd()))
		og->PostMessage(WM_COMMAND, MAKEWPARAM(IDOK, BN_CLICKED), 0);
}

BOOL CMediaPlayerDlg::DestroyWindow()
{
	StopMissScan();
	InterlockedIncrement(&m_waveGen);
	SavePos();
	CloseDesktopLyricsIfOpen();
	// バナー内蔵ジャケ(ファルコム特化型のミニジャケ)抑止フラグを必ず解除する。
	// これを残すと、ファルコム特化型へ戻した後もミニジャケが表示されなくなる。
	g_mpSideJacket = 0;
	EndPlaylistItemDrag(FALSE, CPoint(0, 0));
	KillTimer(1);
	KillTimer(2);
	KillTimer(3);
	KillTimer(4);
	KillTimer(6);
	KillTimer(7);
	KillTimer(8);
	KillTimer(9);
	if (::IsWindow(m_list.GetSafeHwnd()))
		RemoveWindowSubclass(m_list.GetSafeHwnd(), ListHeaderNotifySubclassProc, kMpListHdrSubclassId);
	if (m_emptyFolder.GetSafeHwnd())
		RemoveWindowSubclass(m_emptyFolder.GetSafeHwnd(), MpDropForwardSubclassProc, kMpDropFwdSubclassId);
	if (m_emptyM3u.GetSafeHwnd())
		RemoveWindowSubclass(m_emptyM3u.GetSafeHwnd(), MpDropForwardSubclassProc, kMpDropFwdSubclassId);
	if (m_bmpBanner.GetSafeHandle()) m_bmpBanner.DeleteObject();
	if (m_memBanner.GetSafeHdc()) m_memBanner.DeleteDC();
	for (int i = 0; i < kInfoRows; i++) {
		if (m_iscRowDC[i].GetSafeHdc()) {
			if (m_iscRowOldBmp[i]) m_iscRowDC[i].SelectObject(m_iscRowOldBmp[i]);
			m_iscRowDC[i].DeleteDC();
		}
		m_iscRowBmp[i].DeleteObject();
		m_iscRowOldBmp[i] = nullptr;
		m_iscRowCacheW[i] = m_iscRowCacheH[i] = 0;
		m_iscRowCacheText[i].Empty();
	}
	InterlockedExchange(&m_iscScrollPosted, 0);
	if (m_infoMemDC.GetSafeHdc()) {
		if (m_infoMemOldBmp) m_infoMemDC.SelectObject(m_infoMemOldBmp);
		m_infoMemDC.DeleteDC();
	}
	m_infoMemBmp.DeleteObject();
	m_infoMemOldBmp = nullptr;
	m_infoMemW = m_infoMemH = 0;
	return CCustomBlurDialogExBase::DestroyWindow();
}

// リサイズドラッグ中: DeferWindowPos + NOREDRAW で一括移動し、毎 WM_SIZE の同期描画を避ける。
static HDWP s_mpLayoutDefer = nullptr;
static BOOL s_mpLayoutLive = FALSE;

// 1コントロールを移動するヘルパ。
// w/h が 0 以下だと MoveWindow/SetWindowPos が ERROR_INVALID_PARAMETER
// （「引数が正しくありません」）を立てるため、その場合は移動しない。
static void MoveCtl(CWnd* p, int x, int y, int w, int h)
{
	if (!p || !p->GetSafeHwnd()) return;
	if (w <= 0 || h <= 0) return;
	const UINT flags = SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOREDRAW;
	if (s_mpLayoutDefer) {
		HDWP next = ::DeferWindowPos(s_mpLayoutDefer, p->m_hWnd, nullptr, x, y, w, h, flags);
		if (next)
			s_mpLayoutDefer = next;
		else {
			s_mpLayoutDefer = nullptr;
			p->SetWindowPos(nullptr, x, y, w, h, flags);
		}
		return;
	}
	p->SetWindowPos(nullptr, x, y, w, h, flags);
}

// m_plsel: CBS_DROPDOWNLIST の MoveWindow 高さはドロップダウン領域。毎回 tbH を渡すと潰れる。
// 初回だけ RC 相当の dropExtent を設定し、以降のリサイズは位置・幅のみ変更する。
#ifndef CB_SETMINVISIBLE
#define CB_SETMINVISIBLE 0x1702
#endif

static int MpPlselClosedH(float s)
{
	return max(1, (int)(19 * s + 0.5f));
}

static int MpPlselListRowH(float s)
{
	return max(1, (int)(28 * s + 0.5f));
}

static int MpPlselQueryRowH(HWND hCombo)
{
	int h = (int)(INT_PTR)::SendMessage(hCombo, CB_GETITEMHEIGHT, 0, 0);
	if (h <= 1)
		h = (int)(INT_PTR)::SendMessage(hCombo, CB_GETITEMHEIGHT, (WPARAM)-1, 0);
	if (h <= 1) {
		UINT dpi = 96;
		if (hCombo) {
			if (HDC hdc = ::GetDC(hCombo)) {
				dpi = (UINT)::GetDeviceCaps(hdc, LOGPIXELSX);
				::ReleaseDC(hCombo, hdc);
			}
		}
		if (dpi == 0) dpi = 96;
		h = max(1, MulDiv(28, (int)dpi, 96));
	}
	return h;
}

// listRowH = ドロップダウン行の高さ(MeasureItem と同じ 28px@96dpi)
// closedH  = 選択欄の高さ(MoveCtl の tbH と同じ)。CBS_OWNERDRAWFIXED では
//            wParam=-1 が選択欄、-1 以外の 0 がリスト行。index 1 は無効。
static void FixPlselDropList(CCustomComboBox& cb, int listRowH, int closedH)
{
	if (!cb.GetSafeHwnd() || listRowH <= 0 || closedH <= 0) return;
	const HWND h = cb.GetSafeHwnd();
	const auto setH = [&](WPARAM idx, int ht) -> LRESULT {
		return ::SendMessage(h, CB_SETITEMHEIGHT, idx, (LPARAM)ht);
	};
	if (cb.GetStyle() & CBS_OWNERDRAWVARIABLE)
	{
		const int n = (int)::SendMessage(h, CB_GETCOUNT, 0, 0);
		for (int i = 0; i < n; ++i)
			setH((WPARAM)i, listRowH);
	}
	else
	{
		setH(0, listRowH);
	}
	// 選択欄は必ず -1。ここを listRowH のままにすると tbH より縦に伸びて下段ボタンに被る。
	setH((WPARAM)-1, closedH);
	const int cnt = (int)::SendMessage(h, CB_GETCOUNT, 0, 0);
	if (cnt > 0)
		::SendMessage(h, CB_SETMINVISIBLE, (WPARAM)min(cnt, 12), 0);
}

static void ExpandPlselDropListPopup(HWND hCombo)
{
	if (!hCombo) return;
	COMBOBOXINFO ci = { sizeof(ci) };
	if (!::GetComboBoxInfo(hCombo, &ci) || !ci.hwndList)
		return;
	const int cnt = (int)::SendMessage(hCombo, CB_GETCOUNT, 0, 0);
	if (cnt <= 0) return;
	const int vis = min(cnt, 12);
	// 行高はリストボックス自身から取得(コンボの CB_GETITEMHEIGHT とずれる環境がある)
	int rowH = (int)(INT_PTR)::SendMessage(ci.hwndList, LB_GETITEMHEIGHT, 0, 0);
	if (rowH <= 1)
		rowH = MpPlselQueryRowH(hCombo);
	// リストボックスの実際の枠(非クライアント)ぶんを実測して足す。SM_CYEDGE 固定だと
	// テーマ/DPI により誤差が出て下に空白が残る。
	CRect wr, cr;
	::GetWindowRect(ci.hwndList, &wr);
	::GetClientRect(ci.hwndList, &cr);
	const int ncH = max(0, wr.Height() - cr.Height());
	const int needH = rowH * vis + ncH;
	::SetWindowPos(ci.hwndList, NULL, 0, 0, wr.Width(), needH,
		SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
}

void CMediaPlayerDlg::LayoutPlselCombo(CCustomComboBox& cb, int& dropExtent, float& layoutDpi, int x, int y, int w, int tbH, float s)
{
	if (!::IsWindow(cb.GetSafeHwnd())) return;
	if (dropExtent > 0 && fabs(layoutDpi - s) > 0.01f)
		dropExtent = 0;

	const int closedH = MpPlselClosedH(s);
	const int listRowH = MpPlselListRowH(s);
	const int dropExt = max((int)(182 * s + 0.5f), listRowH * 12);

	if (dropExtent <= 0)
	{
		cb.MoveWindow(x, y, w, dropExt);
		dropExtent = dropExt;
		layoutDpi = s;
		FixPlselDropList(cb, listRowH, closedH);
	}
	else
	{
		cb.SetWindowPos(NULL, x, y, w, 0, SWP_NOZORDER | SWP_NOSIZE | SWP_NOACTIVATE);
		FixPlselDropList(cb, listRowH, closedH);
	}

	CRect cr;
	cb.GetWindowRect(&cr);
	ScreenToClient(&cr);
	const int dy = y + max(0, (tbH - cr.Height()) / 2);
	if (cr.left != x || cr.top != dy)
		cb.SetWindowPos(NULL, x, dy, w, 0, SWP_NOZORDER | SWP_NOSIZE | SWP_NOACTIVATE);
}

static int MpMeasureTextPx(CWnd* w, const CString& t)
{
	if (!w || !w->GetSafeHwnd() || t.IsEmpty())
		return 0;
	CClientDC dc(w);
	CFont* f = w->GetFont();
	CFont* old = f ? dc.SelectObject(f) : NULL;
	const CSize sz = dc.GetTextExtent(t);
	if (old) dc.SelectObject(old);
	return sz.cx;
}

static BOOL MpIsaFitsWidth(CWnd* w, const CString& t, int widthPx)
{
	if (!w || !w->GetSafeHwnd() || widthPx < 16)
		return FALSE;
	if (t.IsEmpty())
		return TRUE;
	const int cx = MpMeasureTextPx(w, t);
	if (cx <= 0)
		return TRUE;
	return ((float)(widthPx - 4) / (float)cx) >= 0.90f;
}

static void MpSplitOsCpu(int iw, int osNeed, int cpuNeed, int& osW, int& cpuW)
{
	const int pad = 8;
	osNeed += pad;
	cpuNeed += pad;
	if (osNeed < 48) osNeed = 48;
	if (cpuNeed < 48) cpuNeed = 48;
	if (osNeed + cpuNeed <= iw) {
		osW = osNeed;
		cpuW = iw - osW;
		return;
	}
	osW = (int)((long long)iw * osNeed / (osNeed + cpuNeed));
	if (osW < iw / 5) osW = iw / 5;
	if (osW > iw * 3 / 5) osW = iw * 3 / 5;
	cpuW = iw - osW;
	if (cpuW < 1) cpuW = 1;
}

// DPI/リサイズ対応の手動レイアウト。RC で固定配置すると高 DPI で壊れるため
// OnInitDialog 後・OnSize ごとに呼ぶ。コントロール座標は hD2 スケールで計算する。
// バナー領域の計算はアスペクト維持(MP_SRCW:MP_SRCH)で行い、余白は DoLayout
// 内で m_jacketRect / m_infoPanelRect に割り当てる。
void CMediaPlayerDlg::DoLayout()
{
	if (!::IsWindow(GetSafeHwnd())) return;
	CRect rc; GetClientRect(&rc);
	const int W = rc.Width(), H = rc.Height();
	if (W < 32 || H < 32) return;   // 初期化途中の極小クライアントでは触らない
	const bool liveResize = m_inSizeMove;
	s_mpLayoutLive = liveResize ? TRUE : FALSE;
	s_mpLayoutDefer = ::BeginDeferWindowPos(160);
	const float s = hD2;
	const int M = (int)(10 * s);             // マージン
	const int topM = M + CCC_GetCustomCaptionHeight(m_hWnd);

	// 上部: ビジュアライザ(スペアナ+ジャケ+時間)の帯。
	// アスペクト比(MP_SRCW:MP_SRCH)を保ったまま、高さを上限に抑えて幅を決める。
	// 横に伸ばしすぎると文字や隠れジャケットが見にくいため、最大幅を超えたら
	// それ以上ストレッチせず中央寄せにし、左右の余白は背景色/アクリルにする(OnPaintが処理)。
	int avail = W - M * 2;
	int bannerH = (int)(96 * s);                                  // 既定の帯高さ(上限)
	int bannerW = (int)((double)bannerH * (double)MP_SRCW / (double)MP_SRCH);  // 高さからアスペクト幅
	if (bannerW > avail) {                                        // 幅が足りない狭い窓では幅に合わせて縮小
		bannerW = avail;
		bannerH = (int)((double)bannerW * (double)MP_SRCH / (double)MP_SRCW);
		int bannerMin = (int)(54 * s);
		if (bannerH < bannerMin) bannerH = bannerMin;
	}

	// ===== 余白(左右)の有効活用 =====
	// バナーはアスペクト維持のため幅に上限があり、窓を広げると左右に余白ができる。
	// その余白へ: 左=ジャケット(ミニ・正方形), 右=曲情報パネル を順に展開する。
	// 余白が少ない狭い窓では従来どおりバナーを中央寄せするだけ(サイドパネル無し)。
	m_jacketRect.SetRectEmpty();
	m_infoPanelRect.SetRectEmpty();
	const int sideGap = (int)(10 * s);
	int freeSpace = avail - bannerW;                              // 左右に使える余白の合計
	int jacketSide = bannerH;                                     // ジャケットは帯と同じ高さの正方形
	bool showJacket = (freeSpace >= jacketSide + sideGap * 2);
	int leftZone = showJacket ? (jacketSide + sideGap) : 0;       // [ジャケ][gap] の占有幅
	int minInfo = (int)(130 * s);                                 // 情報パネルを出す最小幅
	int remainFree = freeSpace - leftZone;                        // ジャケ配置後に残る余白
	bool showInfo = showJacket && (remainFree >= minInfo + sideGap);

	int bannerX;
	if (!showJacket) {
		bannerX = M + freeSpace / 2;                              // 従来: 中央寄せのみ
	}
	else if (!showInfo) {
		// ジャケ+バナーのみ: 左右に余白を均等配分して塊を中央寄せ(空白を最小化)
		int pad = remainFree / 2;
		int jacketX = M + pad;
		m_jacketRect.SetRect(jacketX, topM, jacketX + jacketSide, topM + bannerH);
		bannerX = jacketX + leftZone;
	}
	else {
		// ジャケ(左端)+ バナー + 情報パネル(右端まで)で余白を埋め切る
		int jacketX = M;
		m_jacketRect.SetRect(jacketX, topM, jacketX + jacketSide, topM + bannerH);
		bannerX = jacketX + leftZone;
		int infoX = bannerX + bannerW + sideGap;
		m_infoPanelRect.SetRect(infoX, topM, M + avail, topM + bannerH);
	}
	m_bannerRect.SetRect(bannerX, topM, bannerX + bannerW, topM + bannerH);

	// og の timerp 側: ジャケットを左へ分離している間はバナー内蔵ジャケ描画を抑止
	// （ホバー前面化アルファも不要なので、分離中はバナーホバーも落とす）
	g_mpSideJacket = showJacket ? 1 : 0;
	if (g_mpSideJacket)
		g_mpBannerHover = 0;

	const int gTitle = (int)(14 * s);   // グループ枠のタイトル分の高さ
	const int gPad = (int)(5 * s);      // グループ内側の余白

	// ===== 情報グループ(歌詞5行 or 歌詞3行+OS/CPU) + 拡大時はカラオケ風ビュー =====
	// 歌詞有無で中身は切替えるが、枠の高さは固定(5行分)＋拡大分にしてプレイリスト位置が暴れないようにする。
	int infoTop = topM + bannerH + (int)(2 * s);
	int ix = M + gPad, iw = W - M * 2 - gPad * 2;
	if (iw < 1) iw = 1;
	int y = infoTop + gTitle;
	int lh = (int)(17 * s);   // 情報フォント13px が収まる行高
	const int lrcExtra = (savedata.mpLrcExpand ? 5 : 0); // 拡大時 +5行分の高さ
	const int infoInnerH = lh * (5 + lrcExtra) + (int)(1 * s);
	const bool hasLyrics = (og && og->lrcnum >= 2);
	// 拡大時は歌詞なしでも LRC ビュー(空GDI)を出す
	const bool lrcScroll = (savedata.mpLrcExpand && m_lrcView.GetSafeHwnd());
	// バッジ + 歌詞窓 + 拡大ボタンをグループ右上へ
	{
		const int badgeW = (int)(78 * s);
		const int deskW = (int)(52 * s); // 「歌詞窓」/「窓●」が切れない幅
		const int expW = (int)(22 * s);
		const int gap = (int)(2 * s);
		const int right = M + W - M * 2 - gap;
		const int topY = infoTop + (int)(1 * s);
		MoveCtl(&m_lrcExpand, right - expW, topY, expW, (int)(14 * s));
		MoveCtl(&m_deskLrc, right - expW - gap - deskW, topY, deskW, (int)(14 * s));
		MoveCtl(&m_lrcBadge, right - expW - gap - deskW - gPad - badgeW, topY, badgeW, (int)(12 * s));
	}
	if (lrcScroll) {
		const int viewTop = y + (int)(2 * s);
		const int viewH = infoInnerH - (int)(4 * s);
		MoveCtl(&m_lrcView, ix, viewTop, iw, viewH > 1 ? viewH : 1);
		m_lrcView.ShowWindow(SW_SHOW);
		m_lrcView.SetWindowPos(&CWnd::wndTop, 0, 0, 0, 0,
			SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
		m_lrcView.EnsureFonts((int)(90 * s), _T("Segoe UI"));
		MoveCtl(&m_lrc, ix, infoTop, 0, 0);
		MoveCtl(&m_lrc2, ix, infoTop, 0, 0);
		MoveCtl(&m_lrc3, ix, infoTop, 0, 0);
		MoveCtl(&m_lrc4, ix, infoTop, 0, 0);
		MoveCtl(&m_lrc5, ix, infoTop, 0, 0);
		m_lrc.ShowWindow(SW_HIDE);
		m_lrc2.ShowWindow(SW_HIDE);
		m_lrc3.ShowWindow(SW_HIDE);
		m_lrc4.ShowWindow(SW_HIDE);
		m_lrc5.ShowWindow(SW_HIDE);
		MoveCtl(&m_os, ix, infoTop, 0, 0);
		MoveCtl(&m_cpu, ix, infoTop, 0, 0);
		MoveCtl(&m_os3, ix, infoTop, 0, 0);
		m_os.ShowWindow(SW_HIDE);
		m_cpu.ShowWindow(SW_HIDE);
		m_os3.ShowWindow(SW_HIDE);
		y = infoTop + gTitle + infoInnerH;
	}
	else if (hasLyrics) {
		if (m_lrcView.GetSafeHwnd()) {
			MoveCtl(&m_lrcView, ix, infoTop, 0, 0);
			m_lrcView.ShowWindow(SW_HIDE);
		}
		MoveCtl(&m_lrc, ix, y, iw, lh); y += lh;
		MoveCtl(&m_lrc2, ix, y, iw, lh); y += lh;
		MoveCtl(&m_lrc3, ix, y, iw, lh); y += lh;
		MoveCtl(&m_lrc4, ix, y, iw, lh); y += lh;
		MoveCtl(&m_lrc5, ix, y, iw, lh); y += lh;
		m_lrc.ShowWindow(SW_SHOW);
		m_lrc2.ShowWindow(SW_SHOW);
		m_lrc3.ShowWindow(SW_SHOW);
		m_lrc4.ShowWindow(SW_SHOW);
		m_lrc5.ShowWindow(SW_SHOW);
		MoveCtl(&m_os, ix, infoTop, 0, 0);
		MoveCtl(&m_cpu, ix, infoTop, 0, 0);
		MoveCtl(&m_os3, ix, infoTop, 0, 0);
		m_os.ShowWindow(SW_HIDE);
		m_cpu.ShowWindow(SW_HIDE);
		m_os3.ShowWindow(SW_HIDE);
	}
	else {
		if (m_lrcView.GetSafeHwnd()) {
			MoveCtl(&m_lrcView, ix, infoTop, 0, 0);
			m_lrcView.ShowWindow(SW_HIDE);
		}
		const CString extras = OggCpuIsaExtrasTokens();
		int extraN = 0;
		if (!extras.IsEmpty()) {
			extraN = 1;
			CWnd* meas = m_lrc4.GetSafeHwnd() ? (CWnd*)&m_lrc4 : (CWnd*)&m_os3;
			if (meas->GetSafeHwnd() && !MpIsaFitsWidth(meas, extras, iw))
				extraN = 2;
		}
		const int rowH = lh;
		if (extraN < 2) {
			MoveCtl(&m_lrc, ix, y, iw, rowH); y += rowH;
			m_lrc.ShowWindow(SW_SHOW);
		} else {
			MoveCtl(&m_lrc, ix, infoTop, 0, 0);
			m_lrc.ShowWindow(SW_HIDE);
		}
		MoveCtl(&m_lrc2, ix, y, iw, rowH); y += rowH;
		m_lrc2.ShowWindow(SW_SHOW);
		if (extraN == 0) {
			MoveCtl(&m_lrc3, ix, y, iw, rowH); y += rowH;
			m_lrc3.ShowWindow(SW_SHOW);
		} else {
			MoveCtl(&m_lrc3, ix, infoTop, 0, 0);
			m_lrc3.ShowWindow(SW_HIDE);
		}
		CString osT, cpuT;
		m_os.GetWindowText(osT);
		m_cpu.GetWindowText(cpuT);
		int osW = 0, cpuW = 0;
		MpSplitOsCpu(iw, MpMeasureTextPx(&m_os, osT), MpMeasureTextPx(&m_cpu, cpuT), osW, cpuW);
		MoveCtl(&m_os, ix, y, osW, rowH);
		MoveCtl(&m_cpu, ix + osW, y, cpuW, rowH); y += rowH;
		MoveCtl(&m_os3, ix, y, iw, rowH); y += rowH;
		m_os.ShowWindow(SW_SHOW);
		m_cpu.ShowWindow(SW_SHOW);
		m_os3.ShowWindow(SW_SHOW);
		if (extraN >= 1) {
			MoveCtl(&m_lrc4, ix, y, iw, rowH); y += rowH;
			m_lrc4.ShowWindow(SW_SHOW);
		} else {
			MoveCtl(&m_lrc4, ix, infoTop, 0, 0);
			m_lrc4.ShowWindow(SW_HIDE);
		}
		if (extraN >= 2) {
			MoveCtl(&m_lrc5, ix, y, iw, rowH);
			m_lrc5.ShowWindow(SW_SHOW);
		} else {
			MoveCtl(&m_lrc5, ix, infoTop, 0, 0);
			m_lrc5.ShowWindow(SW_HIDE);
		}
		OggCpuIsaApplyPlayerRows(&m_os3, &m_lrc4, extraN >= 2 ? (CWnd*)&m_lrc5 : NULL);
		if (extraN >= 2) {
			CString e5;
			m_lrc5.GetWindowText(e5);
			if (e5.IsEmpty()) {
				MoveCtl(&m_lrc5, ix, infoTop, 0, 0);
				m_lrc5.ShowWindow(SW_HIDE);
			}
		}
	}
	const int infoBottom = infoTop + gTitle + infoInnerH + gPad;
	MoveCtl(&m_grpInfo, M, infoTop, W - M * 2, infoBottom - infoTop);

	// ===== シーク: ロック + 範囲スライダー + 時間% + A-B =====
	int seekY = infoBottom + (int)(5 * s);
	int timeW = (int)(42 * s);
	int lockW = (int)(58 * s);
	int seekH = savedata.mpSeekWave ? (int)(28 * s) : (int)(16 * s);
	if (seekH < 16) seekH = 16;
	int abW = (int)(28 * s), abClrW = (int)(56 * s), abGap = (int)(3 * s);
	int abBlock = abW + abGap + abW + abGap + abClrW + abGap;
	int seekW = W - M * 2 - lockW - (int)(4 * s) - timeW - (int)(4 * s) - abBlock;
	if (seekW < 1) seekW = 1;
	MoveCtl(&m_seekLock, M, seekY + (seekH - (int)(16 * s)) / 2, lockW, (int)(16 * s));
	MoveCtl(&m_seek, M + lockW + (int)(4 * s), seekY, seekW, seekH);
	MoveCtl(&m_time, M + lockW + (int)(4 * s) + seekW + (int)(2 * s), seekY + (seekH - (int)(14 * s)) / 2, timeW, (int)(14 * s));
	int abX = M + lockW + (int)(4 * s) + seekW + timeW + (int)(4 * s);
	const int abY = seekY + (seekH - (int)(16 * s)) / 2;
	MoveCtl(&m_abA, abX, abY, abW, (int)(16 * s)); abX += abW + abGap;
	MoveCtl(&m_abB, abX, abY, abW, (int)(16 * s)); abX += abW + abGap;
	MoveCtl(&m_abClr, abX, abY, abClrW, (int)(16 * s));

	// ===== 操作行: 前/再生/一時停止/停止/フェードアウト/次 + ジャケ/EQ/ロール/アナ + 主音量(右) =====
	int by = seekY + seekH + (int)(6 * s);
	int bh = (int)(24 * s), gap = (int)(3 * s);
	if (bh < 1) bh = 1;

	int volValW = (int)(44 * s), volLblW = (int)(38 * s);
	const int volSlW = max(1, (int)(100 * s));
	int volvalX = W - M - volValW;
	int volSlX = volvalX - (int)(4 * s) - volSlW;
	int volLblX = volSlX - volLblW;
	const int freeEnd = volLblX - gap;

	// 幅に応じて 0=フル全文 / 1=EQ系を約半分幅(全文を横縮小) / 2=フェード等も半分幅 / 3=半分未満で3段階(短縮)
	// 各段階は「その段階の幅でもまだ主音量に食い込むか」で次へ進む。
	// ラベル付きは左に約16pxのアイコンを置くので、その分を幅に乗せる。前/次はアイコンのみ。
	const int icoAdd = (int)(20 * s);
	const int prevW = max(1, (int)(40 * s));
	const int playW = max(1, (int)(48 * s) + icoAdd);
	const int stopW = max(1, (int)(44 * s) + icoAdd);
	const int nextW = max(1, (int)(40 * s));
	const int pauseFull = max(1, (int)(68 * s) + icoAdd), pauseShort = max(1, (int)(48 * s) + icoAdd), pauseTiny = max(1, (int)(32 * s));
	const int fadeFull = max(1, (int)(92 * s) + icoAdd), fadeShort = max(1, (int)(56 * s) + icoAdd), fadeTiny = max(1, (int)(32 * s));
	const int jkFull = max(1, (int)(62 * s) + icoAdd), jkShort = max(1, (int)(40 * s) + icoAdd), jkTiny = max(1, (int)(32 * s));
	const int ebwFull = max(1, (int)(84 * s) + icoAdd), pbwFull = max(1, (int)(128 * s) + icoAdd), abwFull = max(1, (int)(88 * s) + icoAdd), prbwFull = max(1, (int)(56 * s) + icoAdd);
	const int ebwShort = max(1, (int)(52 * s) + icoAdd), pbwShort = max(1, (int)(72 * s) + icoAdd), abwShort = max(1, (int)(54 * s) + icoAdd), prbwShort = max(1, (int)(44 * s) + icoAdd);
	const int ebwTiny = max(1, (int)(32 * s)), pbwTiny = max(1, (int)(32 * s)), abwTiny = max(1, (int)(32 * s)), prbwTiny = max(1, (int)(32 * s));

	const int baseLeft = M + prevW + gap + playW + gap + stopW + gap + nextW + (int)(8 * s);
	// 各候補レイアウトの右端(Pro右端)。freeEnd を超えたら一段短い段階へ。
	const int endLv0 = baseLeft + pauseFull + gap + fadeFull + gap + jkFull + gap
		+ ebwFull + gap + pbwFull + gap + abwFull + gap + prbwFull;
	const int endLv1 = baseLeft + pauseFull + gap + fadeFull + gap + jkFull + gap
		+ ebwShort + gap + pbwShort + gap + abwShort + gap + prbwShort;
	const int endLv2 = baseLeft + pauseShort + gap + fadeShort + gap + jkShort + gap
		+ ebwShort + gap + pbwShort + gap + abwShort + gap + prbwShort;

	int shortLv = 0;
	if (endLv0 > freeEnd)
		shortLv = 1;
	if (endLv1 > freeEnd)
		shortLv = 2;
	if (endLv2 > freeEnd)
		shortLv = 3;

	const int pauseW = (shortLv >= 3) ? pauseTiny : (shortLv >= 2) ? pauseShort : pauseFull;
	const int fadeW = (shortLv >= 3) ? fadeTiny : (shortLv >= 2) ? fadeShort : fadeFull;
	const int jkw = (shortLv >= 3) ? jkTiny : (shortLv >= 2) ? jkShort : jkFull;
	const int ebw = (shortLv >= 3) ? ebwTiny : (shortLv >= 1) ? ebwShort : ebwFull;
	const int pbw = (shortLv >= 3) ? pbwTiny : (shortLv >= 1) ? pbwShort : pbwFull;
	const int abw = (shortLv >= 3) ? abwTiny : (shortLv >= 1) ? abwShort : abwFull;
	const int prbw = (shortLv >= 3) ? prbwTiny : (shortLv >= 1) ? prbwShort : prbwFull;

	if (shortLv != m_mpBtnShort) {
		m_mpBtnShort = shortLv;
		if (shortLv >= 3) {
			m_fadeout.SetWindowText(LL14(L"FO", L"FO", L"Fd", L"Fd", L"Fd", L"페", L"淡", L"تل", L"Зт", L"AO", L"Fd", L"Fo", L"Zan", L"So"));
			m_jacket.SetWindowText(LL14(L"JK", L"JK", L"Poc", L"Cop", L"Car", L"JK", L"封", L"غل", L"Обл", L"Cov", L"Cap", L"Oms", L"Okł", L"Kap"));
			if (m_eq.GetSafeHwnd())
				m_eq.SetWindowText(LL14(L"EQ", L"EQ", L"Égal.", L"EQ", L"Ecual.", L"EQ", L"均衡", L"معادل", L"Экв.", L"EQ", L"Equal.", L"EQ", L"Kor.", L"Ekol."));
			if (m_piano.GetSafeHwnd())
				m_piano.SetWindowText(LL14(L"ロ", L"PR", L"PR", L"PR", L"PR", L"롤", L"卷", L"رول", L"Рл", L"PR", L"PR", L"PR", L"PR", L"PR"));
			if (m_analyzer.GetSafeHwnd())
				m_analyzer.SetWindowText(LL14(L"ア", L"A", L"A", L"A", L"A", L"아", L"析", L"أ", L"А", L"A", L"A", L"A", L"A", L"A"));
			if (m_pro.GetSafeHwnd())
				m_pro.SetWindowText(LL14(L"詳", L"E", L"E", L"E", L"E", L"상", L"详", L"ت", L"Д", L"E", L"E", L"E", L"E", L"E"));
		}
		else {
			m_fadeout.SetWindowText(LL14(L"フェードアウト", L"Fade out", L"Fondu", L"Dissolvenza", L"Desvanecer", L"페이드 아웃", L"淡出", L"تلاشي", L"Затухание", L"Ausblenden", L"Desvanecer", L"Uitfaden", L"Zanikanie", L"Soluklaştır"));
			m_jacket.SetWindowText(LL14(L"ジャケット", L"Jacket", L"Pochette", L"Copertina", L"Carátula", L"자켓", L"封面", L"الغلاف", L"Обложка", L"Cover", L"Capa", L"Omslag", L"Okładka", L"Kapak"));
			if (m_eq.GetSafeHwnd())
				m_eq.SetWindowText(LL14(L"イコライザー", L"Equalizer", L"Égaliseur", L"Equalizzatore", L"Ecualizador", L"이퀄라이저", L"均衡器", L"المعادل", L"Эквалайзер", L"Equalizer", L"Equalizador", L"Equalizer", L"Korektor", L"Ekolayzer"));
			if (m_piano.GetSafeHwnd())
				m_piano.SetWindowText(LL14(L"ピアノロール", L"Piano Roll", L"Rouleau piano", L"Piano roll", L"Rollo piano", L"피아노 롤", L"钢琴卷帘", L"لوحة البيانو", L"Пианоролл", L"Klavierrolle", L"Piano roll", L"Pianorol", L"Rolka pianina", L"Piyano rulosu"));
			if (m_analyzer.GetSafeHwnd())
				m_analyzer.SetWindowText(LL14(L"アナライザー", L"Analyzer", L"Analyseur", L"Analizzatore", L"Analizador", L"분석기", L"分析器", L"المحلل", L"Анализатор", L"Analysator", L"Analisador", L"Analyser", L"Analizator", L"Analizor"));
			if (m_pro.GetSafeHwnd())
				m_pro.SetWindowText(LL14(L"詳細", L"Extra", L"Extra", L"Extra", L"Extra", L"상세", L"详情", L"تفاصيل", L"Доп.", L"Extra", L"Extra", L"Extra", L"Extra", L"Ek"));
		}
		ApplyPauseButtonLabel();
	}

	int bx = M;
	MoveCtl(&m_prev, bx, by, prevW, bh); bx += prevW + gap;
	MoveCtl(&m_play, bx, by, playW, bh); bx += playW + gap;
	MoveCtl(&m_pause, bx, by, pauseW, bh); bx += pauseW + gap;
	MoveCtl(&m_stop, bx, by, stopW, bh); bx += stopW + gap;
	MoveCtl(&m_fadeout, bx, by, fadeW, bh); bx += fadeW + gap;
	MoveCtl(&m_next, bx, by, nextW, bh); bx += nextW + (int)(8 * s);
	MoveCtl(&m_jacket, bx, by, jkw, bh); bx += jkw + gap;
	MoveCtl(&m_eq, bx, by, ebw, bh); bx += ebw + gap;
	MoveCtl(&m_piano, bx, by, pbw, bh); bx += pbw + gap;
	if (m_analyzer.GetSafeHwnd()) {
		MoveCtl(&m_analyzer, bx, by, abw, bh);
		bx += abw + gap;
	}
	if (m_pro.GetSafeHwnd()) {
		MoveCtl(&m_pro, bx, by, prbw, bh);
		bx += prbw + gap;
	}
	MoveCtl(&m_vollabel, volLblX, by + (int)(5 * s), volLblW, (int)(15 * s));
	MoveCtl(&m_vol, volSlX, by + (int)(4 * s), volSlW, (int)(16 * s));
	MoveCtl(&m_volval, volvalX, by + (int)(5 * s), volValW, (int)(16 * s));

	// ===== オプション行(1段): 連続/ループ/…/クロスフェード + 巻/指示/スペアナ/ST/フォルダ =====
	// 左固定＋右固定だと狭幅で秒数と「巻」が重なる。左右まとめて短縮レベルを選ぶ。
	int by2 = by + bh + (int)(4 * s);
	int ch = (int)(24 * s);
	int chkRowH = (int)(20 * s);
	int optY = by2 + (ch - chkRowH) / 2;
	int btnRowH = (int)(24 * s);
	int btnY1 = by2 + (ch - btnRowH) / 2;
	const int optGap = (int)(4 * s);
	const int optAvail = W - M * 2;
	const int midGap = (int)(8 * s);

	auto leftNeed = [&](int lv) -> int {
		// renzoku, loop, kaisuuL, kaisuu, random, xfade, xfadeSec, xfadeL
		const int w0[] = { 86, 92, 80, 52, 88, 100, 40, 24 };
		const int w1[] = { 86, 92, 80, 52, 88, 100, 40, 24 }; // 右だけ縮む段階では左は据え置き
		const int w2[] = { 56, 56, 44, 40, 56, 48, 36, 16 };
		const int* ww = (lv >= 2) ? w2 : (lv >= 1) ? w1 : w0;
		int sum = 0;
		for (int i = 0; i < 8; ++i)
			sum += (int)(ww[i] * s) + ((i < 7) ? optGap : 0);
		return sum;
	};
	auto rightNeed = [&](int lv) -> int {
		// folder, st, supe, prompt?, cmdroll?
		const int fol = (int)((lv >= 2 ? 40 : 54) * s) + icoAdd;
		const int st = (int)((lv >= 2 ? 36 : lv >= 1 ? 48 : 72) * s) + icoAdd;
		const int supe = (int)((lv >= 2 ? 40 : lv >= 1 ? 50 : 62) * s) + icoAdd;
		const int pr = m_prompt.GetSafeHwnd() ? (int)((lv >= 2 ? 36 : lv >= 1 ? 52 : 76) * s) + icoAdd : 0;
		const int roll = m_cmdroll.GetSafeHwnd() ? (int)((lv >= 2 ? 36 : lv >= 1 ? 44 : 56) * s) + icoAdd : 0;
		int n = 1 + (st > 0 ? 1 : 0) + (supe > 0 ? 1 : 0) + (pr > 0 ? 1 : 0) + (roll > 0 ? 1 : 0);
		return fol + st + supe + pr + roll + optGap * max(0, n - 1);
	};
	int optLv = 0;
	while (optLv < 2 && leftNeed(optLv) + midGap + rightNeed(optLv) > optAvail)
		++optLv;

	if (!liveResize && optLv != m_mpOptShort) {
		m_mpOptShort = optLv;
		m_mpPromptShort = (optLv >= 2) ? 1 : 0;
		m_mpCmdRollShort = (optLv >= 2) ? 1 : 0;
		if (optLv >= 2) {
			m_renzoku.SetWindowText(LL14(L"連続", L"Cont", L"Cont", L"Cont", L"Cont", L"연속", L"连续", L"متتابع", L"Подр.", L"Folge", L"Cont", L"Doorl.", L"Ciagle", L"Surekli"));
			m_loop.SetWindowText(LL14(L"ループ", L"Loop", L"Boucle", L"Loop", L"Bucle", L"루프", L"循环", L"حلقة", L"Цикл", L"Loop", L"Loop", L"Lus", L"Petla", L"Döngü"));
			m_random.SetWindowText(LL14(L"ランダム", L"Random", L"Aleat.", L"Casuale", L"Aleat.", L"랜덤", L"随机", L"عشوائي", L"Случ.", L"Zufall", L"Aleat.", L"Willek.", L"Losowo", L"Rastgele"));
			m_xfade.SetWindowText(LL14(L"XF", L"XF", L"XF", L"XF", L"XF", L"XF", L"XF", L"XF", L"XF", L"XF", L"XF", L"XF", L"XF", L"XF"));
			m_kaisuuL.SetWindowText(LL14(L"回数", L"Count", L"Fois", L"Volte", L"Veces", L"횟수", L"次数", L"مرات", L"Раз", L"Anz.", L"Vezes", L"Aantal", L"Razy", L"Sayi"));
			m_xfadeL.SetWindowText(LL14(L"秒", L"s", L"s", L"s", L"s", L"초", L"秒", L"ث", L"с", L"s", L"s", L"s", L"s", L"sn"));
		} else {
			m_renzoku.SetWindowText(LL14(L"連続再生", L"Continuous", L"Lect. continue", L"Continua", L"Continua", L"연속 재생", L"连续播放", L"تشغيل متتابع", L"Подряд", L"Folge", L"Continuo", L"Doorlopend", L"Ciągłe", L"Sürekli çal"));
			m_loop.SetWindowText(LL14(L"ループ再生", L"Loop play", L"Lecture boucle", L"Riproduci loop", L"Repetir", L"루프 재생", L"循环播放", L"تشغيل متكرر", L"Цикл", L"Schleife", L"Repetir", L"Lus afspelen", L"Odtwarz. pętli", L"Döngüye al"));
			m_random.SetWindowText(LL14(L"ランダム再生", L"Random play", L"Lect. aléatoire", L"Casuale", L"Aleatorio", L"랜덤 재생", L"随机播放", L"تشغيل عشوائي", L"Случайно", L"Zufall", L"Aleatorio", L"Willekeurig", L"Losowo", L"Rastgele cal"));
			m_xfade.SetWindowText(LL14(L"クロスフェード", L"Crossfade", L"Fondu croisé", L"Crossfade", L"Fundido cruzado",
				L"크로스페이드", L"交叉淡化", L"تلاشي متقاطع", L"Кроссфейд", L"Crossfade",
				L"Crossfade", L"Crossfade", L"Przenikanie", L"Çapraz gechis"));
			m_kaisuuL.SetWindowText(LL14(L"ループ回数", L"Loop count", L"Nb boucles", L"N. loop", L"N. bucles", L"루프 횟수", L"循环次数", L"عدد الحلقات", L"Число циклов", L"Schleifenanzahl", L"N. loops", L"Aantal lussen", L"Liczba petli", L"Döngü sayisi"));
			m_xfadeL.SetWindowText(LL14(L"秒", L"sec", L"s", L"s", L"s", L"초", L"秒", L"ث", L"с", L"s", L"s", L"s", L"s", L"sn"));
		}
		if (m_st.GetSafeHwnd()) {
			m_st.SetWindowText(optLv >= 2
				? CString(LL14(L"ST", L"ST", L"ST", L"ST", L"ST", L"ST", L"立体", L"ST", L"СТ", L"ST", L"ST", L"ST", L"ST", L"ST"))
				: CString(LL14(L"ステレオ表示", L"Stereo view", L"Vue stéréo", L"Vista stereo", L"Vista estereo", L"스테레오 표시", L"立体声显示", L"عرض ستيريو", L"Стерео", L"Stereo", L"Visao stereo", L"Stereo", L"Widok stereo", L"Stereo gösterim")));
		}
		if (m_supe.GetSafeHwnd()) {
			m_supe.SetWindowText(optLv >= 2
				? CString(LL14(L"SPA", L"SPA", L"SPA", L"SPA", L"SPA", L"SPA", L"频谱", L"SPA", L"СП", L"SPA", L"SPA", L"SPA", L"SPA", L"SPA"))
				: CString(LL14(L"スペアナ", L"Spectrum", L"Spectre", L"Spettro", L"Espectro", L"스펙트럼", L"频谱", L"الطيف", L"Спектр", L"Spektrum", L"Espectro", L"Spectrum", L"Widmo", L"Spektrum")));
		}
		if (m_folder.GetSafeHwnd() && optLv >= 2)
			m_folder.SetWindowText(LL14(L"Fol", L"Fol", L"Dos", L"Cart", L"Carp", L"폴더", L"文件夹", L"مجلد", L"Пап", L"Ord", L"Past", L"Map", L"Fol", L"Klas"));
		else if (m_folder.GetSafeHwnd())
			m_folder.SetWindowText(LL14(L"フォルダ", L"Folder", L"Dossier", L"Cartella", L"Carpeta", L"폴더", L"文件夹", L"مجلد", L"Папка", L"Ordner", L"Pasta", L"Map", L"Folder", L"Klasör"));
		if (m_prompt.GetSafeHwnd()) {
			m_prompt.SetWindowText(optLv >= 2
				? CString(LL14(L"指示", L"Pmt", L"Pmt", L"Pmt", L"Pmt", L"지시", L"指示", L"توجيه", L"Прм", L"Pmt", L"Pmt", L"Pmt", L"Pmt", L"Pmt"))
				: CString(LL14(L"プロンプト", L"Prompt", L"Prompt", L"Prompt", L"Prompt", L"프롬프트", L"提示", L"موجه", L"Промпт", L"Prompt", L"Prompt", L"Prompt", L"Prompt", L"İstem")));
		}
		if (m_cmdroll.GetSafeHwnd()) {
			m_cmdroll.SetWindowText(optLv >= 2
				? CString(LL14(L"巻", L"Rol", L"Rol", L"Rol", L"Rol", L"롤", L"卷", L"Rol", L"Rol", L"Rol", L"Rol", L"Rol", L"Rol", L"Rol"))
				: CString(LL14(L"ロール", L"Roll", L"Rouleau", L"Rotolo", L"Roll", L"롤", L"卷轴", L"رول", L"Ролл", L"Roll", L"Roll", L"Roll", L"Roll", L"Rulo")));
		}
	}

	const int lw[] = {
		(int)((optLv >= 2 ? 56 : 86) * s),
		(int)((optLv >= 2 ? 56 : 92) * s),
		(int)((optLv >= 2 ? 44 : 80) * s),
		(int)((optLv >= 2 ? 40 : 52) * s),
		(int)((optLv >= 2 ? 56 : 88) * s),
		(int)((optLv >= 2 ? 48 : 100) * s),
		(int)((optLv >= 2 ? 36 : 40) * s),
		(int)((optLv >= 2 ? 16 : 24) * s)
	};
	int cx = M;
	MoveCtl(&m_renzoku, cx, optY, lw[0], chkRowH); cx += lw[0] + optGap;
	MoveCtl(&m_loop, cx, optY, lw[1], chkRowH); cx += lw[1] + optGap;
	MoveCtl(&m_kaisuuL, cx, optY, lw[2], chkRowH); cx += lw[2] + optGap;
	MoveCtl(&m_kaisuu, cx, optY, lw[3], chkRowH); cx += lw[3] + optGap;
	MoveCtl(&m_random, cx, optY, lw[4], chkRowH); cx += lw[4] + optGap;
	MoveCtl(&m_xfade, cx, optY, lw[5], chkRowH); cx += lw[5] + optGap;
	MoveCtl(&m_xfadeSec, cx, optY, lw[6], chkRowH); cx += lw[6] + optGap;
	MoveCtl(&m_xfadeL, cx, optY, lw[7], chkRowH);

	const int folW = (int)((optLv >= 2 ? 40 : 54) * s) + icoAdd;
	const int stW = (int)((optLv >= 2 ? 36 : optLv >= 1 ? 48 : 72) * s) + icoAdd;
	const int supeW = (int)((optLv >= 2 ? 40 : optLv >= 1 ? 50 : 62) * s) + icoAdd;
	const int prW = (int)((optLv >= 2 ? 36 : optLv >= 1 ? 52 : 76) * s) + icoAdd;
	const int rollW = (int)((optLv >= 2 ? 36 : optLv >= 1 ? 44 : 56) * s) + icoAdd;
	int rcx = W - M - folW;
	MoveCtl(&m_folder, rcx, by2, folW, ch);
	rcx -= optGap + stW;
	MoveCtl(&m_st, rcx, btnY1, stW, btnRowH);
	rcx -= optGap + supeW;
	MoveCtl(&m_supe, rcx, btnY1, supeW, btnRowH);
	if (m_prompt.GetSafeHwnd()) {
		rcx -= optGap + prW;
		MoveCtl(&m_prompt, rcx, btnY1, prW, btnRowH);
	}
	if (m_cmdroll.GetSafeHwnd()) {
		rcx -= optGap + rollW;
		MoveCtl(&m_cmdroll, rcx, btnY1, rollW, btnRowH);
	}

	// ===== サウンドグループ: 設定 + DS/拡張/テンポ/ピッチ(1段で省スペース) =====
	int sndTop = by2 + ch + (int)(5 * s);
	int sy = sndTop + gTitle;
	int slLabelH = (int)(15 * s), slH = (int)(16 * s);   // ラベル(13px)が収まる高さ
	MoveCtl(&m_settings, M + gPad, sy + (int)(4 * s), (int)(48 * s) + icoAdd, (int)(24 * s));
	int slX = M + gPad + (int)(54 * s) + icoAdd;
	int slGap = (int)(8 * s);
	int slW = (W - M - gPad - slX - slGap * 3) / 4;
	if (slW < (int)(56 * s)) slW = (int)(56 * s);
	struct { CCustomStatic* lbl; CCustomSliderCtrl* sl; } snd[4] = {
		{ &m_dsvolL, &m_dsvol }, { &m_kvolL, &m_kvol }, { &m_tempoL, &m_tempo }, { &m_pitchL, &m_pitch }
	};
	for (int i = 0; i < 4; i++) {
		int cxs = slX + i * (slW + slGap);
		MoveCtl(snd[i].lbl, cxs, sy, slW, slLabelH);
		MoveCtl(snd[i].sl, cxs, sy + slLabelH + (int)(1 * s), slW, slH);
		if (i == 0) m_dsvolSlW = slW;
	}
	int sndBottom = sy + slLabelH + slH + (int)(1 * s) + gPad;
	MoveCtl(&m_grpSnd, M, sndTop, W - M * 2, sndBottom - sndTop);

	// ===== プレイリストグループ: ツールバー + リスト + 下部チェック =====
	int plTop = sndBottom + (int)(5 * s);
	int by4 = plTop + gTitle;
	int tbH = (int)(24 * s);
	int comboW = (int)(100 * s);
	LayoutPlselCombo(m_plsel, m_plselDropExtent, m_plselLayoutDpi, M + gPad, by4, comboW, tbH, s);
	int endW = (int)(136 * s);
	LayoutPlselCombo(m_endMode, m_endModeDropExtent, m_endModeLayoutDpi, M + gPad + comboW + (int)(4 * s), by4, endW, tbH, s);
	int tx = M + gPad + comboW + (int)(4 * s) + endW + (int)(5 * s);
	int tbw = (int)(56 * s);
	MoveCtl(&m_plrename, tx, by4, tbw, tbH); tx += tbw + (int)(3 * s);
	int tbwDel = (int)(50 * s) + icoAdd;
	MoveCtl(&m_pldelete, tx, by4, tbwDel, tbH); tx += tbwDel + (int)(4 * s);
	int m3uw = (int)(44 * s) + icoAdd;
	MoveCtl(&m_m3uExport, tx, by4, m3uw, tbH); tx += m3uw + (int)(2 * s);
	MoveCtl(&m_m3uImport, tx, by4, m3uw, tbH); tx += m3uw + (int)(6 * s);
	// 「ツール」はツールバー上の明示ボタン（左クリックでメニュー）。▾単独は発見不能だった。
	const int toolsBtnW = (int)(88 * s);
	MoveCtl(&m_toolsToggle, tx, by4, toolsBtnW, tbH); tx += toolsBtnW + (int)(6 * s);
	int ibw = (int)(20 * s);
	int filtW = (int)(56 * s);
	int regexW = (int)(64 * s);
	int findW = (int)(64 * s);
	MoveCtl(&m_find, tx, by4 + (int)(1 * s), findW, tbH - (int)(2 * s)); tx += findW + (int)(2 * s);
	MoveCtl(&m_findFilter, tx, by4, filtW, tbH); tx += filtW + (int)(2 * s);
	MoveCtl(&m_findRegex, tx, by4, regexW, tbH); tx += regexW + (int)(2 * s);
	MoveCtl(&m_finddown, tx, by4, ibw, tbH); tx += ibw + (int)(1 * s);
	MoveCtl(&m_findup, tx, by4, ibw, tbH);
	int moveRight = W - M - gPad;
	const int moveClusterW = ibw * 4 + (int)(3 * s);
	// 行削除は1段目の右端（上下ボタンの左）。ツール行に左詰めすると幅次第でリスト/窓の外へ出る。
	const int delGap = (int)(4 * s);
	const int findRight = tx + ibw;
	const int delWFull = (int)(60 * s) + icoAdd;
	const int delWMid = (int)(40 * s) + icoAdd;
	const int delWTiny = (int)(22 * s);
	int delRoom = moveRight - moveClusterW - delGap - findRight - (int)(4 * s);
	int delW = delWFull;
	int delLv = 0;
	if (delRoom < delWFull) { delW = delWMid; delLv = 1; }
	if (delRoom < delWMid) { delW = delWTiny; delLv = 2; }
	if (delRoom >= (int)(16 * s) && delW > delRoom) delW = delRoom;
	if (delW < (int)(16 * s)) delW = (int)(16 * s);
	int delX = moveRight - moveClusterW - delGap - delW;
	if (delX < 0) delX = 0;
	extern int OggInPlayOpen();
	const BOOL holdOpenFace = OggInPlayOpen();
	if (m_itemdel.GetSafeHwnd() && !holdOpenFace) {
		MoveCtl(&m_itemdel, delX, by4, delW, tbH);
		m_itemdel.ShowWindow(SW_SHOW);
		if (!liveResize) {
			if (delLv >= 2)
				m_itemdel.SetWindowText(L"×");
			else if (delLv >= 1)
				m_itemdel.SetWindowText(LL14(L"削除", L"Del", L"Suppr.", L"Elim.", L"Elim.", L"삭제", L"删除", L"حذف", L"Удал.", L"Entf.", L"Excl.", L"Verw.", L"Usuń", L"Sil"));
			else
				m_itemdel.SetWindowText(LL14(L"曲削除", L"Remove", L"Retirer", L"Rimuovi", L"Quitar", L"곡삭제", L"删除曲目", L"حذف", L"Удалить", L"Entfernen", L"Remover", L"Verwijder", L"Usuń utwór", L"Parçayı sil"));
		}
	}
	MoveCtl(&m_lsdown, moveRight - ibw, by4, ibw, tbH);
	MoveCtl(&m_down, moveRight - ibw * 2 - (int)(1 * s), by4, ibw, tbH);
	MoveCtl(&m_up, moveRight - ibw * 3 - (int)(2 * s), by4, ibw, tbH);
	MoveCtl(&m_lsup, moveRight - ibw * 4 - (int)(3 * s), by4, ibw, tbH);

	// 折りたたみ: 並べ替え / フォルダ追加 / 編集ボタン（開閉はツールメニューから）
	int toolsH = 0;
	int byTools = by4 + tbH + (int)(2 * s);
	{
		if (m_cheatBtn.GetSafeHwnd())
			CCC_CaptionPlaceHelpBtn(m_hWnd, &m_cheatBtn);
		CCustomStandardButton* editBtns[6] = {
			&m_editSelAll, &m_editCopy, &m_editCut, &m_editPaste, &m_editUndo, &m_editRedo
		};
		if (savedata.mpToolsOpen) {
			toolsH = tbH + (int)(2 * s);
			int sx = M + gPad;
			int sw = (int)(48 * s);
			MoveCtl(&m_sortName, sx, byTools, sw, tbH); sx += sw + (int)(2 * s);
			MoveCtl(&m_sortArt, sx, byTools, sw, tbH); sx += sw + (int)(2 * s);
			MoveCtl(&m_sortAlb, sx, byTools, sw, tbH); sx += sw + (int)(2 * s);
			MoveCtl(&m_sortTime, sx, byTools, sw, tbH); sx += sw + (int)(6 * s);
			const int addW = (int)(88 * s);
			MoveCtl(&m_addFolder, sx, byTools, addW, tbH);
			sx += addW + (int)(8 * s);
			if (m_sortName.GetSafeHwnd()) m_sortName.ShowWindow(SW_SHOW);
			if (m_sortArt.GetSafeHwnd()) m_sortArt.ShowWindow(SW_SHOW);
			if (m_sortAlb.GetSafeHwnd()) m_sortAlb.ShowWindow(SW_SHOW);
			if (m_sortTime.GetSafeHwnd()) m_sortTime.ShowWindow(SW_SHOW);
			if (m_addFolder.GetSafeHwnd()) m_addFolder.ShowWindow(SW_SHOW);

			// フォルダ追加より右: 全選択/コピー/切取/貼付/戻す/やり直し（曲削除は1段目右端へ固定）
			const int editRight = W - M - gPad;
			const int editGap = (int)(2 * s);
			const int wFull[6] = {
				(int)(56 * s), (int)(52 * s), (int)(60 * s), (int)(60 * s), (int)(68 * s), (int)(60 * s)
			};
			const int wMid[6] = {
				(int)(48 * s), (int)(48 * s), (int)(48 * s), (int)(48 * s), (int)(52 * s), (int)(48 * s)
			};
			const int wTiny[6] = {
				(int)(26 * s), (int)(26 * s), (int)(26 * s), (int)(26 * s), (int)(26 * s), (int)(26 * s)
			};
			int needFull = 0, needMid = 0, needTiny = 0;
			for (int i = 0; i < 6; ++i) {
				needFull += wFull[i] + editGap;
				needMid += wMid[i] + editGap;
				needTiny += wTiny[i] + editGap;
			}
			const int avail = editRight - sx;
			int editLv = 0;
			if (needFull > avail) editLv = 1;
			if (needMid > avail) editLv = 2;
			const int* ww = (editLv >= 2) ? wTiny : (editLv >= 1) ? wMid : wFull;
			if (!liveResize && editLv != m_mpEditShort) {
				m_mpEditShort = editLv;
				if (editLv >= 2) {
					if (m_editSelAll.GetSafeHwnd()) m_editSelAll.SetWindowText(L"A");
					if (m_editCopy.GetSafeHwnd()) m_editCopy.SetWindowText(L"C");
					if (m_editCut.GetSafeHwnd()) m_editCut.SetWindowText(L"X");
					if (m_editPaste.GetSafeHwnd()) m_editPaste.SetWindowText(L"V");
					if (m_editUndo.GetSafeHwnd()) m_editUndo.SetWindowText(L"↶");
					if (m_editRedo.GetSafeHwnd()) m_editRedo.SetWindowText(L"↷");
				}
				else {
					if (m_editSelAll.GetSafeHwnd())
						m_editSelAll.SetWindowText(LL14(L"全選択", L"Select all", L"Tout", L"Tutto", L"Todo", L"모두", L"全选", L"الكل", L"Все", L"Alles", L"Tudo", L"Alles", L"Wszystko", L"Tumu"));
					if (m_editCopy.GetSafeHwnd())
						m_editCopy.SetWindowText(LL14(L"コピー", L"Copy", L"Copier", L"Copia", L"Copiar", L"복사", L"复制", L"نسخ", L"Копия", L"Kopieren", L"Copiar", L"Kopieren", L"Kopiuj", L"Kopyala"));
					if (m_editCut.GetSafeHwnd())
						m_editCut.SetWindowText(LL14(L"切り取り", L"Cut", L"Couper", L"Taglia", L"Cortar", L"잘라내기", L"剪切", L"قص", L"Вырезать", L"Ausschneiden", L"Recortar", L"Knippen", L"Wytnij", L"Kes"));
					if (m_editPaste.GetSafeHwnd())
						m_editPaste.SetWindowText(LL14(L"貼り付け", L"Paste", L"Coller", L"Incolla", L"Pegar", L"붙여넣기", L"粘贴", L"لصق", L"Вставка", L"Einfügen", L"Colar", L"Plakken", L"Wklej", L"Yapıştır"));
					if (m_editUndo.GetSafeHwnd())
						m_editUndo.SetWindowText(LL14(L"元に戻す", L"Undo", L"Annuler", L"Annulla", L"Deshacer", L"실행 취소", L"撤销", L"تراجع", L"Отмена", L"Rückgängig", L"Desfazer", L"Ongedaan", L"Cofnij", L"Geri al"));
					if (m_editRedo.GetSafeHwnd())
						m_editRedo.SetWindowText(LL14(L"やり直し", L"Redo", L"Rétablir", L"Ripeti", L"Rehacer", L"다시 실행", L"重做", L"إعادة", L"Повтор", L"Wiederholen", L"Refazer", L"Opnieuw", L"Ponow", L"Yinele"));
				}
			}
			for (int i = 0; i < 6; ++i) {
				CCustomStandardButton* b = editBtns[i];
				if (!b->GetSafeHwnd()) continue;
				MoveCtl(b, sx, byTools, ww[i], tbH);
				if (!b->IsWindowVisible()) b->ShowWindow(SW_SHOW);
				sx += ww[i] + editGap;
			}
		}
		else {
			toolsH = 0;
			if (m_sortName.GetSafeHwnd()) m_sortName.ShowWindow(SW_HIDE);
			if (m_sortArt.GetSafeHwnd()) m_sortArt.ShowWindow(SW_HIDE);
			if (m_sortAlb.GetSafeHwnd()) m_sortAlb.ShowWindow(SW_HIDE);
			if (m_sortTime.GetSafeHwnd()) m_sortTime.ShowWindow(SW_HIDE);
			if (m_addFolder.GetSafeHwnd()) m_addFolder.ShowWindow(SW_HIDE);
			for (int i = 0; i < 6; ++i) {
				if (editBtns[i]->GetSafeHwnd() && editBtns[i]->IsWindowVisible())
					editBtns[i]->ShowWindow(SW_HIDE);
			}
		}
	}

	int swH = (int)(24 * s);
	int listY = by4 + tbH + toolsH + (int)(4 * s);
	// UXステータス帯（操作ヒント）を画面最下端に確保。ボタンと重ねない
	const int uxBandH = max(16, (int)(18 * s));
	const int uxBandPad = max(2, (int)(3 * s));
	const int botY = H - swH - M - uxBandH - uxBandPad;
	const int micRowH = chkRowH + (int)(2 * s);
	const int ckY = botY - (int)(8 * s) - chkRowH;
	const int micY = ckY - micRowH;
	int listH = micY - (int)(3 * s) - listY;
	// 下限で押し広げるとマイク行に食い込み末尾が黒く潰れるので、空きが足りないときは縮めるだけ
	if (listH < 1) listH = 1;

	// ===== ライブラリ/履歴 左ドロワー + Tempトグル(レール) =====
	// Lib/Hist のみドロワー展開。Temp は押しボタン凹み=ON（パネル無し）。
	EnsureLibControls();
	const int libRail = (int)(26 * s);
	const int libPanel = (int)(280 * s);
	const int libGap = (int)(4 * s);
	const BOOL libOpen = (savedata.mpLibOpen != 0);
	const BOOL histOpen = (savedata.mpHistOpen != 0);
	const BOOL tempOn = (savedata.mpTempOpen != 0);
	const int libW = (libOpen || histOpen) ? libPanel : libRail;
	const int listX = M + gPad + libW + libGap;
	int listW = W - M - gPad - listX;
	if (listW < (int)(80 * s)) listW = (int)(80 * s);

	const int togH = (int)(22 * s);
	const int headerH = (libOpen || histOpen) ? (togH + (int)(4 * s)) : (togH * 3 + (int)(6 * s));
	if (libOpen || histOpen) {
		const int gapT = (int)(3 * s);
		const int third = (libPanel - gapT * 2) / 3;
		if (m_libToggle.GetSafeHwnd() && !holdOpenFace) {
			MoveCtl(&m_libToggle, M + gPad, listY, third, togH);
			m_libToggle.ShowWindow(SW_SHOW);
			m_libToggle.SetWindowText(libOpen ? L"≪ Lib" : L"Lib");
		}
		if (m_histToggle.GetSafeHwnd() && !holdOpenFace) {
			MoveCtl(&m_histToggle, M + gPad + third + gapT, listY, third, togH);
			m_histToggle.ShowWindow(SW_SHOW);
			m_histToggle.SetWindowText(histOpen ? L"≪ Hist" : L"Hist");
		}
		if (m_tempToggle.GetSafeHwnd() && !holdOpenFace) {
			MoveCtl(&m_tempToggle, M + gPad + (third + gapT) * 2, listY, third, togH);
			m_tempToggle.ShowWindow(SW_SHOW);
			m_tempToggle.SetWindowText(L"Temp");
			if (m_tempToggle.GetCheck() != (tempOn ? BST_CHECKED : BST_UNCHECKED))
				m_tempToggle.SetCheck(tempOn ? BST_CHECKED : BST_UNCHECKED);
		}
	}
	else {
		if (m_libToggle.GetSafeHwnd() && !holdOpenFace) {
			MoveCtl(&m_libToggle, M + gPad, listY, libRail, togH);
			m_libToggle.ShowWindow(SW_SHOW);
			m_libToggle.SetWindowText(L"Lib");
		}
		if (m_histToggle.GetSafeHwnd() && !holdOpenFace) {
			MoveCtl(&m_histToggle, M + gPad, listY + togH + (int)(2 * s), libRail, togH);
			m_histToggle.ShowWindow(SW_SHOW);
			m_histToggle.SetWindowText(L"Hist");
		}
		if (m_tempToggle.GetSafeHwnd() && !holdOpenFace) {
			MoveCtl(&m_tempToggle, M + gPad, listY + (togH + (int)(2 * s)) * 2, libRail, togH);
			m_tempToggle.ShowWindow(SW_SHOW);
			m_tempToggle.SetWindowText(L"Temp");
			if (m_tempToggle.GetCheck() != (tempOn ? BST_CHECKED : BST_UNCHECKED))
				m_tempToggle.SetCheck(tempOn ? BST_CHECKED : BST_UNCHECKED);
		}
	}

	const int bodyTop = listY + headerH;
	if (libOpen) {
		const int btnH = (int)(20 * s);
		const int bodyH = listH - headerH - btnH - (int)(4 * s);
		const int treeW = (int)(libPanel * 0.46);
		const int albX = M + gPad + treeW + (int)(3 * s);
		const int albW = libPanel - treeW - (int)(3 * s);
		if (bodyH > 10) {
			MoveCtl(&m_libTree, M + gPad, bodyTop, treeW, bodyH);
			MoveCtl(&m_libAlbums, albX, bodyTop, albW, bodyH);
			if (m_libAlbums.GetSafeHwnd() && m_libAlbums.GetHeaderCtrl()) {
				CRect arc; m_libAlbums.GetClientRect(&arc);
				m_libAlbums.SetColumnWidth(0, max(40, arc.Width() - 4));
			}
		}
		const int btnY = listY + listH - btnH;
		const int half = (libPanel - (int)(4 * s)) / 2;
		MoveCtl(&m_libAddRoot, M + gPad, btnY, half, btnH);
		MoveCtl(&m_libAddPl, M + gPad + half + (int)(4 * s), btnY, half, btnH);
		if (m_libTree.GetSafeHwnd()) m_libTree.ShowWindow(SW_SHOW);
		if (m_libAlbums.GetSafeHwnd()) m_libAlbums.ShowWindow(SW_SHOW);
		if (m_libAddRoot.GetSafeHwnd()) m_libAddRoot.ShowWindow(SW_SHOW);
		if (m_libAddPl.GetSafeHwnd()) m_libAddPl.ShowWindow(SW_SHOW);
		if (m_libAlbums.GetSafeHwnd())
			if (!liveResize) LibFitNoHScroll(&m_libAlbums);
		if (!m_libTreeBuilt && !m_libBuildPosted) {
			m_libBuildPosted = 1;
			if (m_libTree.GetSafeHwnd() && m_libTree.GetCount() == 0) {
				m_libTree.InsertItem(LL14(L"読み込み中…", L"Loading...", L"Chargement...", L"Caricamento...", L"Cargando...", L"로딩 중...", L"加载中…", L"جارٍ التحميل...", L"Загрузка...", L"Laden...", L"Carregando...", L"Laden...", L"Wczytywanie...", L"Yukleniyor..."), TVI_ROOT, TVI_LAST);
			}
			PostMessage(WM_MP_LIB_BUILD, 0, 0);
		}
		if (m_histList.GetSafeHwnd()) { MoveCtl(&m_histList, M + gPad, listY, 0, 0); m_histList.ShowWindow(SW_HIDE); }
	}
	else if (histOpen) {
		const int bodyH = listH - headerH;
		if (bodyH > 10)
			MoveCtl(&m_histList, M + gPad, bodyTop, libPanel, bodyH);
		if (m_histList.GetSafeHwnd()) {
			m_histList.ShowWindow(SW_SHOW);
			if (!liveResize) LibFitNoHScroll(&m_histList);
		}
		if (!m_histBuilt)
			HistRebuildList();
		if (m_libTree.GetSafeHwnd()) { MoveCtl(&m_libTree, M + gPad, listY, 0, 0); m_libTree.ShowWindow(SW_HIDE); }
		if (m_libAlbums.GetSafeHwnd()) { MoveCtl(&m_libAlbums, M + gPad, listY, 0, 0); m_libAlbums.ShowWindow(SW_HIDE); }
		if (m_libAddRoot.GetSafeHwnd()) { MoveCtl(&m_libAddRoot, M + gPad, listY, 0, 0); m_libAddRoot.ShowWindow(SW_HIDE); }
		if (m_libAddPl.GetSafeHwnd()) { MoveCtl(&m_libAddPl, M + gPad, listY, 0, 0); m_libAddPl.ShowWindow(SW_HIDE); }
	}
	else {
		if (m_libTree.GetSafeHwnd()) { MoveCtl(&m_libTree, M + gPad, listY, 0, 0); m_libTree.ShowWindow(SW_HIDE); }
		if (m_libAlbums.GetSafeHwnd()) { MoveCtl(&m_libAlbums, M + gPad, listY, 0, 0); m_libAlbums.ShowWindow(SW_HIDE); }
		if (m_libAddRoot.GetSafeHwnd()) { MoveCtl(&m_libAddRoot, M + gPad, listY, 0, 0); m_libAddRoot.ShowWindow(SW_HIDE); }
		if (m_libAddPl.GetSafeHwnd()) { MoveCtl(&m_libAddPl, M + gPad, listY, 0, 0); m_libAddPl.ShowWindow(SW_HIDE); }
		if (m_histList.GetSafeHwnd()) { MoveCtl(&m_histList, M + gPad, listY, 0, 0); m_histList.ShowWindow(SW_HIDE); }
	}
	if (m_tempHint.GetSafeHwnd()) { MoveCtl(&m_tempHint, M + gPad, listY, 0, 0); m_tempHint.ShowWindow(SW_HIDE); }
	if (m_tempClear.GetSafeHwnd()) { MoveCtl(&m_tempClear, M + gPad, listY, 0, 0); m_tempClear.ShowWindow(SW_HIDE); }

	MoveCtl(&m_list, listX, listY, listW, listH);

	// Lib/Hist 左レール矩形（アクリル時はグループのクロマ透過に任せる。不透明下地は敷かない）
	m_plRailRect.SetRect(M + gPad, listY, listX - (int)(1 * s), listY + listH);
	if (m_plRailRect.Width() < 1 || m_plRailRect.Height() < 1)
		m_plRailRect.SetRectEmpty();
	if (m_plRailBg.GetSafeHwnd()) {
		MoveCtl(&m_plRailBg, M + gPad, listY, 0, 0);
		m_plRailBg.ShowWindow(SW_HIDE);
	}

	// 空PL案内(本当に0曲のときだけ)。リストより前面にして「ドロップ」表記どおり受け取れるようにする
	{
		const BOOL emptyPl = (pl == NULL || pl->pc == NULL || pl->playcnt <= 0);
		const int btnW = (int)(200 * s);
		const int btnH = (int)(40 * s);
		const int gap = (int)(12 * s);
		const int totalH = btnH * 2 + gap;
		const int ex = listX + (listW - btnW) / 2;
		const int ey = listY + (listH - totalH) / 2;
		if (m_emptyFolder.GetSafeHwnd()) {
			MoveCtl(&m_emptyFolder, ex, ey, btnW, btnH);
			m_emptyFolder.ShowWindow(emptyPl ? SW_SHOW : SW_HIDE);
			if (emptyPl)
				m_emptyFolder.SetWindowPos(&CWnd::wndTop, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
		}
		if (m_emptyM3u.GetSafeHwnd()) {
			MoveCtl(&m_emptyM3u, ex, ey + btnH + gap, btnW, btnH);
			m_emptyM3u.ShowWindow(emptyPl ? SW_SHOW : SW_HIDE);
			if (emptyPl)
				m_emptyM3u.SetWindowPos(&CWnd::wndTop, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
		}
		if (emptyPl) {
			MpArmFileDropForward(&m_emptyFolder, this);
			MpArmFileDropForward(&m_emptyM3u, this);
		}
	}

	// アルバム/コメント列(最終列=4)をリスト右端へぴたりとフィットさせる
	// ドラッグ中はヘッダの UPDATENOW 再描画が重いので、確定時(ExitSizeMove)に任せる
	if (!liveResize)
		FitPlaylistLastColumn();

	// 下部チェック(ツールチップ〜曲保存): 均等スロット幅に収まる最長ラベルを実測で選ぶ
	// CCustomCheckBox::OnDrawLayer と同じ箱サイズ/余白で必要幅 = 箱 + 8 + 文字幅 + 右余白
	int availCk = W - (M + gPad) * 2;
	int gapCk = (int)(5 * s);
	int ckW = (availCk - gapCk * 5) / 6;
	if (ckW < 1) ckW = 1;
	int boxS = chkRowH - 4;
	if (boxS > 18) boxS = 18;
	if (boxS < 14) boxS = 14;
	const int ckExtra = boxS + 8 + 4;

	if (!liveResize) {
	CClientDC cdc(this);
	CFont* pOldChkF = nullptr;
	if (m_fontChk.GetSafeHandle())
		pOldChkF = cdc.SelectObject(&m_fontChk);
	auto ckNeed = [&](LPCTSTR t) -> int {
		if (!t || !*t) return ckExtra;
		return ckExtra + cdc.GetTextExtent(t).cx;
	};
	auto ckApply = [&](CCustomCheckBox& ctl, int idx, LPCTSTR full, LPCTSTR mid, LPCTSTR sh) {
		LPCTSTR use = sh;
		int lv = 2;
		if (ckNeed(full) <= ckW) { use = full; lv = 0; }
		else if (ckNeed(mid) <= ckW) { use = mid; lv = 1; }
		if (m_mpChkShort[idx] != lv) {
			m_mpChkShort[idx] = lv;
			ctl.SetWindowText(use);
		}
	};

	// tip: ツールチップ → チップ → チ
	ckApply(m_tip, 0,
		LL14(L"ツールチップ", L"Tooltips", L"Info-bulles", L"Suggerimenti", L"Sugerencias", L"툴팁", L"工具提示", L"تلميحات", L"Подсказки", L"Tooltips", L"Dicas", L"Tooltips", L"Etykiety", L"İpuçları"),
		LL14(L"チップ", L"Tips", L"Bulles", L"Sugger.", L"Tips", L"팁", L"提示", L"تلميح", L"Подск.", L"Tips", L"Dicas", L"Tips", L"Etyk.", L"İpucu"),
		LL14(L"チ", L"Tip", L"Tip", L"Tip", L"Tip", L"팁", L"提", L"تل", L"Пд", L"Tip", L"Dic", L"Tip", L"Et", L"İp"));
	// mini: 最小化連動 → 最小化 → 最小
	ckApply(m_mini, 1,
		LL14(L"最小化連動", L"Min. sync", L"Sync. min.", L"Sinc. min.", L"Sincr. min.", L"최소화 연동", L"最小化联动", L"تزامن التصغير", L"Синхр. сверт.", L"Min.-Sync", L"Sinc. min.", L"Min. koppelen", L"Synch. min.", L"Min. eşitle"),
		LL14(L"最小化", L"Minimize", L"Réduire", L"Riduci", L"Minimizar", L"최소화", L"最小化", L"تصغير", L"Свернуть", L"Minimieren", L"Minimizar", L"Minimaliseren", L"Minimalizuj", L"Küçült"),
		LL14(L"最小", L"Min", L"Min", L"Min", L"Min", L"최소", L"最小", L"تص", L"Свр", L"Min", L"Min", L"Min", L"Min", L"Min"));
	// 途中保存 → 途中 → 途
	ckApply(m_savemp3, 2,
		LL14(L"途中保存", L"Resume save", L"Reprise", L"Ripresa", L"Reanudar", L"위치저장", L"续播保存", L"حفظ الموضع", L"Позиция", L"Position", L"Retomar", L"Hervatten", L"Wznowienie", L"Konum kaydet"),
		LL14(L"途中", L"Resume", L"Reprise", L"Ripresa", L"Reanudar", L"위치", L"续播", L"موضع", L"Поз.", L"Pos.", L"Retomar", L"Hervat", L"Wznow", L"Konum"),
		LL14(L"途", L"Res", L"Rep", L"Rip", L"Rea", L"위", L"续", L"مو", L"Пз", L"Pos", L"Ret", L"Her", L"Wz", L"Kon"));
	// DShow途中保存 → DShow保存 → DS
	ckApply(m_saveds, 3,
		LL14(L"DShow途中保存", L"DShow resume", L"DShow reprise", L"DShow ripresa", L"DShow reanudar", L"DShow 위치저장", L"DShow续播", L"حفظ موضع DShow", L"DShow позиция", L"DShow Position", L"DShow retomar", L"DShow hervat", L"DShow wznow", L"DShow sürdür"),
		LL14(L"DShow保存", L"DShow save", L"DShow sauver", L"DShow salva", L"DShow guardar", L"DShow 저장", L"DShow保存", L"حفظ DS", L"DShow сохр.", L"DShow speichern", L"DShow salvar", L"DShow opslaan", L"DShow zapis", L"DShow kaydet"),
		LL14(L"DS", L"DS", L"DS", L"DS", L"DS", L"DS", L"DS", L"DS", L"DS", L"DS", L"DS", L"DS", L"DS", L"DS"));
	// WAVファイルへ保存 → WAV保存 → WAV
	ckApply(m_savewav, 4,
		LL14(L"WAVファイルへ保存", L"Save to WAV file", L"Enregistrer en WAV", L"Salva come WAV", L"Guardar como WAV", L"WAV 파일로 저장", L"保存到WAV文件", L"حفظ كـ WAV", L"Сохранить в WAV", L"Als WAV speichern", L"Salvar como WAV", L"Opslaan als WAV", L"Zapisz jako WAV", L"WAV olarak kaydet"),
		LL14(L"WAV保存", L"Save WAV", L"Sauver WAV", L"Salva WAV", L"Guardar WAV", L"WAV 저장", L"WAV保存", L"حفظ WAV", L"WAV сохр.", L"WAV speichern", L"Salvar WAV", L"WAV opslaan", L"Zapis WAV", L"WAV kaydet"),
		LL14(L"WAV", L"WAV", L"WAV", L"WAV", L"WAV", L"WAV", L"WAV", L"WAV", L"WAV", L"WAV", L"WAV", L"WAV", L"WAV", L"WAV"));
	// 曲ごとに設定保存 → 曲ごと保存 → 曲保存
	ckApply(m_saveparam, 5,
		LL14(L"曲ごとに設定保存", L"Save per-song", L"Réglages/morceau", L"Impost. per brano", L"Ajustes por pista", L"곡별 설정 저장", L"逐曲保存设置", L"حفظ لكل أغنية", L"Настройки на трек", L"Pro Titel speichern", L"Config. por faixa", L"Per nummer opslaan", L"Ustaw. na utwor", L"Parça başına kaydet"),
		LL14(L"曲ごと保存", L"Per-song", L"Par morceau", L"Per brano", L"Por pista", L"곡별 저장", L"逐曲保存", L"لكل أغنية", L"На трек", L"Pro Titel", L"Por faixa", L"Per nummer", L"Na utwor", L"Parça kaydet"),
		LL14(L"曲保存", L"Song save", L"Mém. piste", L"Salva brano", L"Guarda pista", L"곡저장", L"曲保存", L"أغنية", L"Трек", L"Titel", L"Faixa", L"Nummer", L"Utwór", L"Parça"));

	if (pOldChkF)
		cdc.SelectObject(pOldChkF);
	}

	int ckx = M + gPad;
	// マイクミックス行(チェック帯の直上)。端末コンボも同じ行に並べる
	{
		int mx = M + gPad;
		const int micChkW = (int)(88 * s);
		const int vcChkW = (m_vcApply.GetSafeHwnd()) ? (int)(36 * s) : 0;
		const int vcBtnW = (m_vcOpen.GetSafeHwnd()) ? (int)(36 * s) : 0;
		const int micLabW = (int)(44 * s);
		const int micSlW = (int)(88 * s);
		const int micMeterW = (int)(10 * s);
		const int gapMic = (int)(4 * s);
		MoveCtl(&m_micmix, mx, micY, micChkW, chkRowH); mx += micChkW + gapCk;
		if (vcChkW > 0) {
			MoveCtl(&m_vcApply, mx, micY, vcChkW, chkRowH);
			mx += vcChkW + (int)(2 * s);
		}
		if (vcBtnW > 0) {
			MoveCtl(&m_vcOpen, mx, micY, vcBtnW, chkRowH);
			mx += vcBtnW + gapMic;
		}
		MoveCtl(&m_miclevL, mx, micY, micLabW, chkRowH); mx += micLabW + (int)(2 * s);
		MoveCtl(&m_miclev, mx, micY, micSlW - micMeterW - (int)(4 * s), chkRowH);
		mx += micSlW - micMeterW - (int)(2 * s);
		MoveCtl(&m_micMeter, mx, micY, micMeterW, chkRowH);
		mx += micMeterW + gapMic;
		// マイク端末 | 再検出 | 出力(ループ)端末 | 再検出
		const int micDevRight = W - M - gPad;
		const int refreshW = (m_micdevRefresh.GetSafeHwnd()) ? (int)(48 * s) : 0;
		const int refreshGap = refreshW ? gapMic : 0;
		const int loopRefreshW = (m_loopdevRefresh.GetSafeHwnd()) ? (int)(48 * s) : 0;
		const int loopRefreshGap = loopRefreshW ? gapMic : 0;
		int remain = micDevRight - mx - refreshW - refreshGap - loopRefreshW - loopRefreshGap;
		int micDevW = remain * 45 / 100;
		int loopDevW = remain - micDevW - gapMic;
		if (micDevW < (int)(56 * s)) micDevW = (int)(56 * s);
		if (loopDevW < (int)(56 * s)) loopDevW = (int)(56 * s);
		if (mx + micDevW + refreshW + refreshGap + gapMic + loopDevW + loopRefreshW + loopRefreshGap > micDevRight) {
			remain = micDevRight - mx - refreshW - refreshGap - loopRefreshW - loopRefreshGap - gapMic;
			if (remain < (int)(100 * s)) remain = (int)(100 * s);
			micDevW = remain / 2;
			loopDevW = remain - micDevW;
		}
		if (micDevW > (int)(40 * s) && m_micdev.GetSafeHwnd())
			MoveCtl(&m_micdev, mx, micY, micDevW, chkRowH);
		mx += micDevW + refreshGap;
		if (refreshW > 0 && m_micdevRefresh.GetSafeHwnd())
			MoveCtl(&m_micdevRefresh, mx, micY, refreshW, chkRowH);
		mx += refreshW + gapMic;
		if (loopDevW > (int)(40 * s) && m_loopdev.GetSafeHwnd())
			MoveCtl(&m_loopdev, mx, micY, loopDevW, chkRowH);
		mx += loopDevW + loopRefreshGap;
		if (loopRefreshW > 0 && m_loopdevRefresh.GetSafeHwnd())
			MoveCtl(&m_loopdevRefresh, mx, micY, loopRefreshW, chkRowH);
	}
	MoveCtl(&m_tip, ckx, ckY, ckW, chkRowH); ckx += ckW + gapCk;
	MoveCtl(&m_mini, ckx, ckY, ckW, chkRowH); ckx += ckW + gapCk;
	MoveCtl(&m_savemp3, ckx, ckY, ckW, chkRowH); ckx += ckW + gapCk;
	MoveCtl(&m_saveds, ckx, ckY, ckW, chkRowH); ckx += ckW + gapCk;
	MoveCtl(&m_savewav, ckx, ckY, ckW, chkRowH); ckx += ckW + gapCk;
	MoveCtl(&m_saveparam, ckx, ckY, ckW, chkRowH);
	int plBottom = ckY + chkRowH + gPad;
	MoveCtl(&m_grpPl, M, plTop, W - M * 2, plBottom - plTop);

	// 最下部: 短縮ボタン設定、らいらX、ささみ、録音〜おまけ、任意ショートカット、終了。
	// 幅で 0=フル / 1=中 / 2=短。座標は DPI の s とアイコン余白 icoAdd。
	const int gapBot = (int)(2 * s);
	int exW = (int)(80 * s);
	const int exitLeft = W - M - exW;

	EnsureBotToolsFlags();
	const int botFl = savedata.mpBotToolsFlags;
	const int cfgF = max(1, (int)(132 * s) + icoAdd), cfgM = max(1, (int)(84 * s) + icoAdd), cfgS = max(1, (int)(48 * s));
	const int rxF = max(1, (int)(80 * s) + icoAdd), rxM = max(1, (int)(64 * s) + icoAdd), rxS = max(1, (int)(40 * s));
	const int saF = max(1, (int)(132 * s) + icoAdd), saM = max(1, (int)(72 * s) + icoAdd), saS = max(1, (int)(44 * s));
	const int recF = max(1, (int)(64 * s) + icoAdd), recM = max(1, (int)(44 * s) + icoAdd), recS = max(1, (int)(32 * s));
	const int capF = max(1, (int)(80 * s) + icoAdd), capM = max(1, (int)(48 * s) + icoAdd), capS = max(1, (int)(32 * s));
	const int setF = max(1, (int)(64 * s) + icoAdd), setM = max(1, (int)(48 * s) + icoAdd), setS = max(1, (int)(32 * s));
	const int folF = max(1, (int)(76 * s) + icoAdd), folM = max(1, (int)(52 * s) + icoAdd), folS = max(1, (int)(32 * s));
	const int lrcF = max(1, (int)(52 * s) + icoAdd), lrcM = max(1, (int)(40 * s) + icoAdd), lrcS = max(1, (int)(32 * s));
	const int eqF = max(1, (int)(96 * s) + icoAdd), eqM = max(1, (int)(48 * s) + icoAdd), eqS = max(1, (int)(32 * s));
	struct BotSlot {
		CCustomStandardButton* b;
		int bit;
		int wf, wm, ws;
	};
	const BotSlot slots[] = {
		{ &m_botShortCfg, 0, cfgF, cfgM, cfgS },
		{ &m_botRairaX, kMpBotRairaX, rxF, rxM, rxS },
		{ &m_botSasami, kMpBotSasami, saF, saM, saS },
		{ &m_record, kMpBotRec, recF, recM, recS },
		{ &m_capture, kMpBotCap, capF, capM, capS },
		{ &m_botDj, kMpBotDj, (int)(56 * s) + icoAdd, (int)(40 * s) + icoAdd, (int)(28 * s) },
		{ &m_botTag, kMpBotTag, (int)(52 * s) + icoAdd, (int)(40 * s) + icoAdd, (int)(28 * s) },
		{ &m_botBpm, kMpBotBpm, (int)(48 * s) + icoAdd, (int)(40 * s) + icoAdd, (int)(28 * s) },
		{ &m_botSleep, kMpBotSleep, (int)(56 * s) + icoAdd, (int)(40 * s) + icoAdd, (int)(28 * s) },
		{ &m_botMirror, kMpBotMirror, (int)(60 * s) + icoAdd, (int)(40 * s) + icoAdd, (int)(28 * s) },
		{ &m_botSsViz, kMpBotSs, (int)(40 * s) + icoAdd, (int)(36 * s) + icoAdd, (int)(28 * s) },
		{ &m_botAlarm, kMpBotAlarm, (int)(56 * s) + icoAdd, (int)(40 * s) + icoAdd, (int)(28 * s) },
		{ &m_botRemote, kMpBotRemote, (int)(64 * s) + icoAdd, (int)(44 * s) + icoAdd, (int)(28 * s) },
		{ &m_botVst, kMpBotVst, (int)(48 * s) + icoAdd, (int)(40 * s) + icoAdd, (int)(28 * s) },
		{ &m_botMidi, kMpBotMidi, (int)(64 * s) + icoAdd, (int)(52 * s) + icoAdd, (int)(28 * s) },
		{ &m_botCd, kMpBotCd, (int)(48 * s) + icoAdd, (int)(40 * s) + icoAdd, (int)(28 * s) },
		{ &m_botOmake, kMpBotOmake, (int)(60 * s) + icoAdd, (int)(44 * s) + icoAdd, (int)(28 * s) },
		{ &m_botSet, kMpBotSettings, setF, setM, setS },
		{ &m_botFolder, kMpBotFolder, folF, folM, folS },
		{ &m_botLrc, kMpBotLyrics, lrcF, lrcM, lrcS },
		{ &m_botEq, kMpBotEq, eqF, eqM, eqS },
	};
	int needFull = 0, needMid = 0, needShort = 0;
	for (int i = 0; i < (int)(sizeof(slots) / sizeof(slots[0])); ++i) {
		if (slots[i].bit != 0 && !(botFl & slots[i].bit)) continue;
		needFull += slots[i].wf + gapBot;
		needMid += slots[i].wm + gapBot;
		needShort += slots[i].ws + gapBot;
	}
	const int freeBot = exitLeft - M - gapBot;
	int botShortLv = 0;
	if (needFull > freeBot)
		botShortLv = 1;
	if (needMid > freeBot)
		botShortLv = 2;

	if (!liveResize && botShortLv != m_mpBotShort) {
		m_mpBotShort = botShortLv;
		if (botShortLv >= 2) {
			m_switch.SetWindowText(LL14(L"特化", L"Flc", L"Fal", L"Fal", L"Fal", L"팔콤", L"Fal", L"فل", L"Флк", L"Fal", L"Fal", L"Fal", L"Fal", L"Fal"));
			m_resetdata.SetWindowText(LL14(L"リセ", L"Rst", L"Raz", L"Rst", L"Rst", L"초기", L"重置", L"صف", L"Сбр", L"Rst", L"Rst", L"Rst", L"Rst", L"Rst"));
			m_record.SetWindowText(LL14(L"録", L"Rec", L"Enr", L"Reg", L"Gra", L"녹", L"录", L"تس", L"Зп", L"Auf", L"Grv", L"Opn", L"Nag", L"Kay"));
			m_capture.SetWindowText(LL14(L"キャプ", L"Cap", L"Cap", L"Cat", L"Cap", L"캡", L"捕", L"الت", L"Зхв", L"Cap", L"Cap", L"Cap", L"Prz", L"Yak"));
			if (m_botDj.GetSafeHwnd()) m_botDj.SetWindowText(L"DJ");
			if (m_botTag.GetSafeHwnd()) m_botTag.SetWindowText(L"Tag");
			if (m_botBpm.GetSafeHwnd()) m_botBpm.SetWindowText(L"BPM");
			if (m_botSleep.GetSafeHwnd()) m_botSleep.SetWindowText(L"Slp");
			if (m_botMirror.GetSafeHwnd()) m_botMirror.SetWindowText(L"Mir");
			if (m_botSsViz.GetSafeHwnd()) m_botSsViz.SetWindowText(L"SS");
			if (m_botAlarm.GetSafeHwnd()) m_botAlarm.SetWindowText(L"Alm");
			if (m_botRemote.GetSafeHwnd()) m_botRemote.SetWindowText(L"Rem");
			if (m_botVst.GetSafeHwnd()) m_botVst.SetWindowText(L"VST");
			if (m_botMidi.GetSafeHwnd()) m_botMidi.SetWindowText(L"F/M");
			if (m_botCd.GetSafeHwnd()) m_botCd.SetWindowText(L"CD");
			if (m_botOmake.GetSafeHwnd()) m_botOmake.SetWindowText(LL14(L"他", L"Ex", L"Bn", L"Ex", L"Ex", L"보", L"附", L"إض", L"Бн", L"Ex", L"Ex", L"Ex", L"Dod", L"Eks"));
		}
		else {
			m_switch.SetWindowText(LL14(L"ファルコム特化型へ", L"To Falcom screen", L"Vers écran Falcom", L"Alla schermata Falcom", L"A pantalla Falcom", L"팔콤 화면으로", L"切换到Falcom画面", L"إلى شاشة Falcom", L"К экрану Falcom", L"Zum Falcom-Bildschirm", L"Para tela Falcom", L"Naar Falcom-scherm", L"Do ekranu Falcom", L"Falcom ekranına"));
			m_resetdata.SetWindowText(LL14(L"保存をリセット", L"Reset saved", L"Réinitialiser", L"Reimposta salvati", L"Restablecer", L"저장 초기화", L"重置已存", L"إعادة تعيين", L"Сброс сохран.", L"Zurücksetzen", L"Redefinir", L"Reset opgeslagen", L"Resetuj zapis", L"Kayıtı sıfırla"));
			m_record.SetWindowText(LL14(L"録音", L"Record", L"Enreg.", L"Registra", L"Grabar", L"녹음", L"录音", L"تسجيل", L"Запись", L"Aufnahme", L"Gravar", L"Opnemen", L"Nagraj", L"Kaydet"));
			m_capture.SetWindowText(LL14(L"キャプチャ", L"Capture", L"Capture", L"Cattura", L"Captura", L"캡처", L"捕获", L"التقاط", L"Захват", L"Aufnahme", L"Captura", L"Opname", L"Przechwyt", L"Yakala"));
			if (m_botDj.GetSafeHwnd())
				m_botDj.SetWindowText(LL14(L"DJパッド", L"DJ Pad", L"Pad DJ", L"Pad DJ", L"Pad DJ", L"DJ", L"DJ垫", L"DJ", L"DJ", L"DJ-Pad", L"Pad DJ", L"DJ-pad", L"Pad DJ", L"DJ"));
			if (m_botTag.GetSafeHwnd())
				m_botTag.SetWindowText(LL14(L"タグ", L"Tags", L"Tags", L"Tag", L"Tags", L"태그", L"标签", L"وسوم", L"Теги", L"Tags", L"Tags", L"Tags", L"Tagi", L"Etiket"));
			if (m_botBpm.GetSafeHwnd()) m_botBpm.SetWindowText(L"BPM");
			if (m_botSleep.GetSafeHwnd())
				m_botSleep.SetWindowText(LL14(L"スリープ", L"Sleep", L"Veille", L"Sospensione", L"Sueño", L"슬립", L"睡眠", L"نوم", L"Сон", L"Schlaf", L"Sono", L"Slaap", L"Sen", L"Uyku"));
			if (m_botMirror.GetSafeHwnd())
				m_botMirror.SetWindowText(LL14(L"ミラー", L"Mirror", L"Miroir", L"Specchio", L"Espejo", L"미러", L"镜像", L"مرآة", L"Зеркало", L"Spiegel", L"Espelho", L"Spiegel", L"Lustro", L"Ayna"));
			if (m_botSsViz.GetSafeHwnd()) m_botSsViz.SetWindowText(L"SS");
			if (m_botAlarm.GetSafeHwnd())
				m_botAlarm.SetWindowText(LL14(L"アラーム", L"Alarm", L"Alarme", L"Sveglia", L"Alarma", L"알람", L"闹钟", L"منبه", L"Будильник", L"Wecker", L"Alarme", L"Wekker", L"Budzik", L"Alarm"));
			if (m_botRemote.GetSafeHwnd())
				m_botRemote.SetWindowText(LL14(L"リモート", L"Remote", L"Remote", L"Remote", L"Remoto", L"리모트", L"遥控", L"تحكم", L"Пульт", L"Remote", L"Remoto", L"Remote", L"Pilot", L"Uzaktan"));
			if (m_botVst.GetSafeHwnd())
				m_botVst.SetWindowText(LL14(L"VST", L"VST", L"VST", L"VST", L"VST", L"VST", L"VST", L"VST", L"VST", L"VST", L"VST", L"VST", L"VST", L"VST"));
			if (m_botMidi.GetSafeHwnd())
				m_botMidi.SetWindowText(L"FM/MIDI");
			if (m_botCd.GetSafeHwnd())
				m_botCd.SetWindowText(LL14(L"CD", L"CD", L"CD", L"CD", L"CD", L"CD", L"CD", L"CD", L"CD", L"CD", L"CD", L"CD", L"CD", L"CD"));
			if (m_botOmake.GetSafeHwnd())
				m_botOmake.SetWindowText(LL14(L"おまけ", L"Extras", L"Bonus", L"Extra", L"Extras", L"보너스", L"附赠", L"إضافات", L"Бонус", L"Extras", L"Extras", L"Extra's", L"Dodatki", L"Ekstralar"));
		}
		if (m_botShortCfg.GetSafeHwnd())
			m_botShortCfg.SetWindowText(botShortLv >= 2
				? LL14(L"短縮", L"Bar", L"Bar", L"Bar", L"Bar", L"단축", L"快捷", L"اخت", L"Низ", L"Leis", L"Atal", L"Balk", L"Pask", L"Kis")
				: botShortLv >= 1
					? LL14(L"短縮設定", L"Bar set", L"Regl. bar", L"Barra", L"Barra", L"단축설정", L"快捷设置", L"إعداد", L"Панель", L"Leiste", L"Atalhos", L"Balk", L"Pasek", L"Kisayol")
					: LL14(L"短縮ボタン設定", L"Shortcut buttons", L"Boutons raccourcis", L"Pulsanti rapidi", L"Botones atajo", L"단축 버튼 설정", L"快捷按钮设置", L"أزرار الاختصار", L"Кнопки панели", L"Kurzbefehle", L"Botoes de atalho", L"Snelknoppen", L"Skroty", L"Kisayol düğmeleri"));
		if (m_botRairaX.GetSafeHwnd())
			m_botRairaX.SetWindowText(botShortLv >= 2
				? LL14(L"らX", L"RX", L"RX", L"RX", L"RX", L"라X", L"莱X", L"رX", L"РX", L"RX", L"RX", L"RX", L"RX", L"RX")
				: LL14(L"らいらX", L"Raira X", L"Raira X", L"Raira X", L"Raira X", L"라이라 X", L"莱拉X", L"رايرا X", L"Райра X", L"Raira X", L"Raira X", L"Raira X", L"Raira X", L"Raira X"));
		if (m_botSasami.GetSafeHwnd())
			m_botSasami.SetWindowText(botShortLv >= 2
				? LL14(L"ささ", L"Sas", L"Sas", L"Sas", L"Sas", L"사사", L"笹", L"سا", L"Сас", L"Sas", L"Sas", L"Sas", L"Sas", L"Sas")
				: botShortLv >= 1
					? LL14(L"ささみ", L"Sasami", L"Sasami", L"Sasami", L"Sasami", L"사사미", L"笹见", L"ساسامي", L"Сасами", L"Sasami", L"Sasami", L"Sasami", L"Sasami", L"Sasami")
					: LL14(L"ささみコンポーザ", L"Sasami Composer", L"Compositeur Sasami", L"Compositore Sasami", L"Compositor Sasami", L"사사미 컴포저", L"笹见作曲", L"ملحن ساسامي", L"Композитор Sasami", L"Sasami-Komponist", L"Compositor Sasami", L"Sasami-componist", L"Kompozytor Sasami", L"Sasami besteci"));
		if (m_botSet.GetSafeHwnd())
			m_botSet.SetWindowText(botShortLv >= 2
				? LL14(L"設", L"Set", L"Reg", L"Imp", L"Aju", L"설", L"设", L"إع", L"Нас", L"Ein", L"Cfg", L"Ins", L"Ust", L"Aya")
				: LL14(L"設定", L"Settings", L"Réglages", L"Impostazioni", L"Ajustes", L"설정", L"设置", L"إعدادات", L"Настройки", L"Einstellungen", L"Config.", L"Instellingen", L"Ustawienia", L"Ayarlar"));
		if (m_botFolder.GetSafeHwnd())
			m_botFolder.SetWindowText(botShortLv >= 2
				? LL14(L"フ", L"Fol", L"Dos", L"Car", L"Car", L"폴", L"夹", L"مج", L"Пап", L"Ord", L"Pas", L"Map", L"Fol", L"Kla")
				: LL14(L"フォルダ", L"Folder", L"Dossier", L"Cartella", L"Carpeta", L"폴더", L"文件夹", L"مجلد", L"Папка", L"Ordner", L"Pasta", L"Map", L"Folder", L"Klasör"));
		if (m_botLrc.GetSafeHwnd())
			m_botLrc.SetWindowText(botShortLv >= 2
				? LL14(L"詞", L"Lrc", L"Par", L"Tes", L"Let", L"가", L"词", L"كل", L"Тек", L"Txt", L"Let", L"Tek", L"Tek", L"Soz")
				: LL14(L"歌詞", L"Lyrics", L"Paroles", L"Testi", L"Letra", L"가사", L"歌词", L"كلمات", L"Текст", L"Text", L"Letra", L"Songtekst", L"Tekst", L"Sozler"));
		if (m_botEq.GetSafeHwnd())
			m_botEq.SetWindowText(botShortLv >= 1
				? L"EQ"
				: LL14(L"イコライザー", L"Equalizer", L"Égaliseur", L"Equalizzatore", L"Ecualizador", L"이퀄라이저", L"均衡器", L"المعادل", L"Эквалайзер", L"Equalizer", L"Equalizador", L"Equalizer", L"Korektor", L"Ekolayzer"));
	}

	if (m_switch.GetSafeHwnd() && m_switch.IsWindowVisible())
		m_switch.ShowWindow(SW_HIDE);
	if (m_resetdata.GetSafeHwnd() && m_resetdata.IsWindowVisible())
		m_resetdata.ShowWindow(SW_HIDE);
	if (m_botFm.GetSafeHwnd() && m_botFm.IsWindowVisible())
		m_botFm.ShowWindow(SW_HIDE);
	bx = M;
	int botStop = 0;
	for (int i = 0; i < (int)(sizeof(slots) / sizeof(slots[0])); ++i) {
		CCustomStandardButton* b = slots[i].b;
		if (!b || !b->GetSafeHwnd()) continue;
		const int show = (slots[i].bit == 0) || ((botFl & slots[i].bit) != 0);
		if (!show) {
			if (b->IsWindowVisible()) b->ShowWindow(SW_HIDE);
			continue;
		}
		const int bw = (botShortLv >= 2) ? slots[i].ws : (botShortLv >= 1) ? slots[i].wm : slots[i].wf;
		if (bw < 1 || botStop || bx + bw > exitLeft - 2) {
			if (b->IsWindowVisible()) b->ShowWindow(SW_HIDE);
			botStop = 1;
			continue;
		}
		MoveCtl(b, bx, botY, bw, swH);
		if (!b->IsWindowVisible()) b->ShowWindow(SW_SHOW);
		bx += bw + gapBot;
	}
	MoveCtl(&m_exit, exitLeft, botY, exW, swH);

	if (s_mpLayoutDefer) {
		::EndDeferWindowPos(s_mpLayoutDefer);
		s_mpLayoutDefer = nullptr;
	}
	s_mpLayoutLive = FALSE;

	if (!liveResize)
		CCC_GroupBoxesBack(GetSafeHwnd());
	// 最大化も NOREDRAW 移動。UPDATENOW するとボタンが1個ずつ描画される。
	RedrawWindow(NULL, NULL, RDW_INVALIDATE | RDW_NOERASE | RDW_ALLCHILDREN);
}

void CMediaPlayerDlg::FitPlaylistLastColumn(int dragCol, int dragWidth)
{
	if (!::IsWindow(m_list.GetSafeHwnd())) return;
	CRect lcr;
	m_list.GetClientRect(&lcr);
	const int clientW = lcr.Width();
	if (clientW <= 0) return;

	// 最終列(5=アルバム)以外の幅合計。ドラッグ中の列は仮幅を使う。
	const BOOL bDragOther = (dragCol >= 0 && dragCol < 5 && dragWidth > 0);

	int used = 0;
	for (int ci = 0; ci < 5; ++ci) {
		if (bDragOther && ci == dragCol)
			used += dragWidth;
		else
			used += m_list.GetColumnWidth(ci);
	}

	const int minLast = (int)(80 * hD2);
	int last = clientW - used;
	if (last < minLast) last = minLast;

	if (bDragOther) {
		const int curDrag = m_list.GetColumnWidth(dragCol);
		if (curDrag != dragWidth)
			m_list.SetColumnWidth(dragCol, dragWidth);
	}

	if (m_list.GetColumnWidth(5) != last)
		m_list.SetColumnWidth(5, last);

	if (CHeaderCtrl* pHdr = m_list.GetHeaderCtrl())
		pHdr->RedrawWindow(NULL, NULL, RDW_INVALIDATE | RDW_FRAME | RDW_UPDATENOW);
	if (bDragOther)
		m_list.RedrawWindow(NULL, NULL, RDW_INVALIDATE | RDW_FRAME | RDW_NOERASE);
}

void CMediaPlayerDlg::TickListHdrDragFit()
{
	if (m_listHdrDragCol < 0 || m_listHdrDragCol >= 5) return;
	CHeaderCtrl* pHdr = m_list.GetHeaderCtrl();
	if (!pHdr) return;
	HDITEM hi = {};
	hi.mask = HDI_WIDTH;
	if (pHdr->GetItem(m_listHdrDragCol, &hi) && hi.cxy > 0)
		FitPlaylistLastColumn(m_listHdrDragCol, hi.cxy);
}

void CMediaPlayerDlg::OnPlaylistHeaderNotify(NMHDR* pNMHDR, LRESULT* pResult)
{
	if (pResult) *pResult = 0;
	if (!pNMHDR) {
		FitPlaylistLastColumn();
		return;
	}

	HD_NOTIFY* phd = reinterpret_cast<HD_NOTIFY*>(pNMHDR);
	const UINT code = pNMHDR->code;
	int dragCol = -1;
	int dragCx = -1;
	if (phd && phd->iItem >= 0 && phd->iItem < 5) {
		dragCol = phd->iItem;
		if (phd->pitem)
			dragCx = phd->pitem->cxy;
	}

	switch (code) {
	case HDN_BEGINTRACKA:
	case HDN_BEGINTRACKW:
		if (phd) {
			m_listHdrDragCol = phd->iItem;
			if (phd->iItem >= 0 && phd->iItem < 5)
				SetTimer(kTimerListHdrDrag, 16, NULL);
		}
		return;
	case HDN_TRACKA:
	case HDN_TRACKW:
		if (phd && phd->iItem == 5)
			return;
		if (dragCol >= 0 && dragCx > 0)
			FitPlaylistLastColumn(dragCol, dragCx);
		return;
	case HDN_ENDTRACKA:
	case HDN_ENDTRACKW:
		KillTimer(kTimerListHdrDrag);
		m_listHdrDragCol = -1;
		FitPlaylistLastColumn();
		return;
	default:
		break;
	}
}

void CMediaPlayerDlg::OnListHeaderEndTrack(NMHDR* pNMHDR, LRESULT* pResult)
{
	OnPlaylistHeaderNotify(pNMHDR, pResult);
}

void CMediaPlayerDlg::SyncPushToggleButtons()
{
	// OnInitDialog 完了前は GetCheck/Repaint しない(Create 途中の再入・例外防止)
	if (!m_uiReady) return;
	extern int g_oggSubUiRestoring;
	if (g_oggSubUiRestoring) return;
	if (!og || !::IsWindow(og->GetSafeHwnd())) return;
	const int supeOn = og->m_supe.GetCheck() ? 1 : 0;
	const int stOn = og->m_st.GetCheck() ? 1 : 0;
	// 破棄途中・未生成でもタイマーから呼ばれるためポインタを必ず確認する
	const int eqOpen = (og->m_EqualizerDlg
		&& ::IsWindow(og->m_EqualizerDlg->GetSafeHwnd())
		&& ::IsWindowVisible(og->m_EqualizerDlg->m_hWnd)) ? 1 : 0;
	const int pianoOpen = (og->m_PianoRollDlg
		&& ::IsWindow(og->m_PianoRollDlg->GetSafeHwnd())
		&& ::IsWindowVisible(og->m_PianoRollDlg->m_hWnd)) ? 1 : 0;
	const int analyzerOpen = (og->m_AnalyzerDlg
		&& ::IsWindow(og->m_AnalyzerDlg->GetSafeHwnd())
		&& ::IsWindowVisible(og->m_AnalyzerDlg->m_hWnd)) ? 1 : 0;
	const int promptOpen = MpIsPromptOpen() ? 1 : 0;
	const int cmdRollOpen = MpIsCommandRollOpen() ? 1 : 0;
	if (supeOn != m_lastToggleSupe) {
		MpSetPushToggle(m_supe, supeOn, RGB(140, 220, 160), RGB(80, 180, 110), RGB(215, 240, 220), RGB(175, 215, 190));
		m_lastToggleSupe = supeOn;
	}
	if (stOn != m_lastToggleSt) {
		MpSetPushToggle(m_st, stOn, RGB(160, 200, 255), RGB(100, 150, 230), RGB(215, 230, 255), RGB(175, 200, 245));
		m_lastToggleSt = stOn;
	}
	if (eqOpen != m_lastToggleEq) {
		MpSetPushToggle(m_eq, eqOpen, RGB(200, 170, 255), RGB(160, 120, 240), RGB(230, 220, 255), RGB(200, 185, 250));
		m_lastToggleEq = eqOpen;
	}
	if (pianoOpen != m_lastTogglePiano) {
		MpSetPushToggle(m_piano, pianoOpen, RGB(200, 170, 255), RGB(160, 120, 240), RGB(230, 220, 255), RGB(200, 185, 250));
		m_lastTogglePiano = pianoOpen;
	}
	if (m_analyzer.GetSafeHwnd() && analyzerOpen != m_lastToggleAnalyzer) {
		MpSetPushToggle(m_analyzer, analyzerOpen, RGB(200, 170, 255), RGB(160, 120, 240), RGB(230, 220, 255), RGB(200, 185, 250));
		m_lastToggleAnalyzer = analyzerOpen;
	}
	if (m_prompt.GetSafeHwnd() && promptOpen != m_lastTogglePrompt) {
		MpSetPushToggle(m_prompt, promptOpen, RGB(255, 180, 210), RGB(255, 120, 170), RGB(255, 225, 245), RGB(255, 180, 210));
		m_lastTogglePrompt = promptOpen;
	}
	if (m_cmdroll.GetSafeHwnd() && cmdRollOpen != m_lastToggleCmdRoll) {
		MpSetPushToggle(m_cmdroll, cmdRollOpen, RGB(200, 170, 255), RGB(160, 120, 240), RGB(230, 220, 255), RGB(200, 185, 250));
		m_lastToggleCmdRoll = cmdRollOpen;
	}
	const int midiOpen = (savedata.midimonwindow || savedata.fmmonwindow) ? 1 : 0;
	if (m_botMidi.GetSafeHwnd() && midiOpen != m_lastToggleMidiMon) {
		MpSetPushToggle(m_botMidi, midiOpen, RGB(90, 170, 230), RGB(50, 130, 200), RGB(230, 245, 255), RGB(155, 195, 235));
		m_lastToggleMidiMon = midiOpen;
	}
}

BOOL CMediaPlayerDlg::OnNotify(WPARAM wParam, LPARAM lParam, LRESULT* pResult)
{
	LPNMHDR pN = reinterpret_cast<LPNMHDR>(lParam);
	if (pN && ::IsWindow(m_list.GetSafeHwnd())) {
		HWND hHdr = m_list.GetHeaderCtrl() ? m_list.GetHeaderCtrl()->GetSafeHwnd() : NULL;
		if (hHdr && pN->hwndFrom == hHdr) {
			switch (pN->code) {
			case HDN_BEGINTRACKA:
			case HDN_BEGINTRACKW:
			case HDN_ENDTRACKA:
			case HDN_ENDTRACKW:
			case HDN_TRACKA:
			case HDN_TRACKW:
				OnPlaylistHeaderNotify(pN, pResult);
				return TRUE;
			}
		}
	}
	return CCustomBlurDialogExBase::OnNotify(wParam, lParam, pResult);
}

// 手動レイアウト後に仮想リストのスクロール範囲と Z 順を再確定する。
// OnSize では RedrawWindow するが、歌詞モード切替など DoLayout 単独呼び出し時は必要。
void CMediaPlayerDlg::RefreshListAfterLayout()
{
	if (!::IsWindow(m_list.GetSafeHwnd())) return;
	if (pl && pl->playcnt > 0) {
		int anchor = GetListScrollAnchor();
		int cnt = m_filtOn ? m_fcnt : pl->playcnt;
		m_list.SetItemCount(cnt);
		m_lastCount = cnt;
		if (!m_filtOn)
			RestoreListScrollAnchor(anchor);
	}
	m_list.SetWindowPos(&CWnd::wndTop, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
	// 空案内はリストより前（RefreshListAfterLayout が list を前面にしたあと戻す）
	{
		const BOOL emptyPl = (pl == NULL || pl->pc == NULL || pl->playcnt <= 0);
		if (emptyPl) {
			if (m_emptyFolder.GetSafeHwnd() && m_emptyFolder.IsWindowVisible())
				m_emptyFolder.SetWindowPos(&CWnd::wndTop, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
			if (m_emptyM3u.GetSafeHwnd() && m_emptyM3u.IsWindowVisible())
				m_emptyM3u.SetWindowPos(&CWnd::wndTop, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
		}
	}
	m_list.RedrawWindow(NULL, NULL, RDW_INVALIDATE | RDW_FRAME | RDW_UPDATENOW);
}

// プレイリスト(pl)と同じく仮想リスト(LVS_OWNERDATA)としてミラーする。
// 仮想リストは SetItemCount でスクロール範囲(=スクロールバー)が直接確定するため、
// アクリル時に OpaqueFixer が WM_PAINT を横取りしてもスクロールバーが正しく表示される。
// (非仮想だと WM_PAINT 依存でスクロールバーが出ない/消える不具合になっていた。)
// 仮想リスト(LVS_OWNERDATA)の件数変化・再生中アイコン移動を反映する。
// Timer1(250ms)から呼ばれる。件数が同じなら SetItemCount は呼ばずコストを最小化する。
// bForce=TRUE は並べ替え/タグ更新時など表示内容が変わった場合に全行再取得を強制する。
void CMediaPlayerDlg::RefreshList(BOOL bForce)
{
	if (!::IsWindow(m_list.GetSafeHwnd())) return;
	if (!pl || pl->pc == NULL) {
		if (m_list.GetItemCount() > 0) { m_list.SetItemCount(0); m_lastCount = 0; }
		m_filtOn = 0; m_fcnt = 0;
		UpdateEmptyStateUi();
		return;
	}
	m_list.pc = pl->pc; // Load/realloc 後の実体ポインタを再同期

	// フィルタ再構築(キーワードが空 or OFFなら全件)。スマートフィルタも併用可。
	m_filtOn = 0;
	m_fcnt = 0;
	{
		CString kw;
		if (savedata.mpFindFilter && m_find.GetSafeHwnd()) {
			m_find.GetWindowText(kw);
			kw.Trim();
		}
		const BOOL wantKw = !kw.IsEmpty();
		PlaylistSearchCtx* searchCtx = NULL;
		if (wantKw)
			searchCtx = PlaylistSearchCtxCreate(kw, savedata.mpFindRegex != 0);
		MpSmartRule smartRule; ZeroMemory(&smartRule, sizeof(smartRule));
		BOOL wantSmartRule = FALSE;
		if (m_activeSmartId >= 0 && MpSmart_Get(m_activeSmartId, smartRule))
			wantSmartRule = TRUE;
		const BOOL wantQuick = (m_smartFilt == 1 || m_smartFilt == 2);
		if (wantKw || wantSmartRule || wantQuick) {
			if (m_fmapCap < pl->playcnt) {
				int* np = (int*)realloc(m_fmap, sizeof(int) * (size_t)pl->playcnt);
				if (np) { m_fmap = np; m_fmapCap = pl->playcnt; }
			}
			if (m_fmap && m_fmapCap >= pl->playcnt) {
				for (int i = 0; i < pl->playcnt; ++i) {
					const playlistdata0& it = pl->pc[i];
					bool hit = true;
					if (wantKw)
						hit = PlaylistSearchCtxMatch(searchCtx, it) ? true : false;
					if (hit && m_smartFilt == 2)
						hit = (m_miss && i < m_missCap && m_miss[i] == 1);
					if (hit && m_smartFilt == 1)
						hit = (ProAudio_GetPlayCount(MpCurListName(), it.fol, it.sub, it.ret2) <= 0);
					if (hit && wantSmartRule)
						hit = MpTrackMatchesSmart(this, i, smartRule) ? true : false;
					if (hit) m_fmap[m_fcnt++] = i;
				}
				m_filtOn = 1;
			}
		}
		PlaylistSearchCtxDestroy(searchCtx);
	}
	int cnt = m_filtOn ? m_fcnt : pl->playcnt;

	// 件数変化 or 強制(並べ替え/タグ更新/追加削除)時に範囲を再設定。
	const int prevCount = m_lastCount;
	if (bForce || cnt != m_lastCount) {
		if (bForce || (pl->playcnt != m_missCap)) {
			// 実体 PL が変わったら欠損フラグを再走査
			StopMissScan();
			m_missScan = 0;
		}
		int anchor = GetListScrollAnchor();
		m_list.SetItemCount(cnt);   // 仮想リスト: スクロール範囲を確定(pl と同じ仕組み)
		m_lastCount = cnt;
		if (cnt > 0 && !m_filtOn)
			RestoreListScrollAnchor(anchor);   // SetItemCount で先頭へ戻るのを防ぐ
		if (bForce) m_list.Invalidate(FALSE);   // 表示内容(順序/タグ)の変化を反映
	}

	// 再生中(♪)アイコンの点滅・移動を反映(該当行だけ再取得=GetDispInfo 再問合せ)。
	// Timer1(250ms)毎に無条件で RedrawItems すると、pl 側の点滅周期(1200ms)とずれて
	// 行が小刻みに再描画されちらつく(=ぎこちなく見える)。アイコン値が実際に
	// 変化したフレームだけ再描画して、pl 同様のなめらかな点滅にする。
	int pnt = pl->pnt;
	int pntDisp = pnt;
	if (m_filtOn && m_fmap) {
		pntDisp = -1;
		for (int j = 0; j < m_fcnt; ++j) if (m_fmap[j] == pnt) { pntDisp = j; break; }
	}
	// ♪ はジャケ右に描くため行左端ストリップを更新(NotifyPlayIconChanged と同範囲)
	auto redrawNoteStrip = [this](int d) {
		if (d < 0 || d >= m_list.GetItemCount()) return;
		CRect r;
		if (!m_list.GetItemRect(d, &r, LVIR_BOUNDS)) {
			m_list.RedrawItems(d, d);
			return;
		}
		r.right = r.left + (m_list.m_mpJacketPx > 0 ? m_list.m_mpJacketPx : kMpJakPx) + (int)(42 * hD2 + 0.5f);
		// UPDATENOW 禁止: スクロール中の Opaque 描画と競合し名前列だけ黒ちらつきする
		m_list.RedrawWindow(&r, NULL, RDW_INVALIDATE | RDW_NOERASE);
	};
	if (pntDisp != m_lastPlcnt) {
		if (m_lastPlcnt >= 0 && m_lastPlcnt < cnt) redrawNoteStrip(m_lastPlcnt);
		m_lastPlcnt = pntDisp;
		m_lastPlayIcon = -999;   // 行が変わったら次回必ず再描画
	}
	if (pntDisp >= 0 && pntDisp < cnt && pnt >= 0 && pnt < pl->playcnt) {
		int ic = pl->pc[pnt].icon;
		if (ic != m_lastPlayIcon) {
			redrawNoteStrip(pntDisp);
			m_lastPlayIcon = ic;
		}
	}

	FollowPlayingRow();   // ♪ 行へカーソル追従(曲変化時のみ)
	UpdateEmptyStateUi();
	// ジャケはパスキーのメモリキャッシュ。切替で捨てると同じ曲が毎回ディスクになる。
	if (bForce || cnt != prevCount)
		MpJacketLoadVisible(this, FALSE, FALSE);
	// 歌詞フラグ / チャンネル印はジャケTimerから外したので、ここ(低頻度)で可視分だけ Probe
	if (::IsWindow(m_list.GetSafeHwnd()) && pl && pl->pc) {
		const int nDisp = m_list.GetItemCount();
		int t = m_list.GetTopIndex();
		if (t < 0) t = 0;
		int pg = m_list.GetCountPerPage() + 2;
		if (pg < 4) pg = 4;
		BOOL markDirty = FALSE;
		int budget = 8;
		for (int disp = t; budget > 0 && disp < t + pg && disp < nDisp; ++disp) {
			const int pcIdx = MpDispToPc(this, disp);
			if (pcIdx < 0 || pcIdx >= pl->playcnt) continue;
			const TCHAR* path = pl->pc[pcIdx].fol;
			if (!path || !path[0]) continue;
			BOOL did = FALSE;
			if (PlLrcDiskGet(path) < 0) {
				PlLrcProbe(path);
				did = TRUE;
			}
			if (PlWrdDiskGet(path) < 0) {
				PlWrdProbe(path);
				did = TRUE;
			}
			if (PlChDiskGet(path) < 0) {
				PlChProbe(path);
				did = TRUE;
			}
			if (PlMidProbeIfNeeded(path)) {
				did = TRUE;
			}
			if (did) {
				markDirty = TRUE;
				--budget;
			}
		}
		if (markDirty) {
			CRect r0, r1;
			if (m_list.GetItemRect(t, &r0, LVIR_BOUNDS)) {
				int last = t + pg - 1;
				if (last >= nDisp) last = nDisp - 1;
				if (m_list.GetItemRect(last, &r1, LVIR_BOUNDS))
					r0.bottom = r1.bottom;
				m_list.RedrawWindow(&r0, NULL, RDW_INVALIDATE | RDW_NOERASE);
			}
			if (pl && ::IsWindow(pl->m_lc.GetSafeHwnd()))
				pl->m_lc.Invalidate(FALSE);
		}
	}
}

void CMediaPlayerDlg::PresentPlayingRowNow()
{
	if (!::IsWindow(m_list.GetSafeHwnd()) || !pl)
		return;
	HWND h = m_list.GetSafeHwnd();
	if (!::IsWindowVisible(h))
		return;
	HWND root = ::GetAncestor(h, GA_ROOT);
	if (root && ::IsIconic(root))
		return;
	MSG msg;
	if (::PeekMessage(&msg, h, WM_VSCROLL, WM_VSCROLL, PM_NOREMOVE))
		return;
	if (::PeekMessage(&msg, h, WM_MOUSEWHEEL, WM_MOUSEWHEEL, PM_NOREMOVE))
		return;
	static int s_lastDisp = -2;
	const int disp = MpPcToDisp(this, pl->pnt);
	const int changed = (disp != s_lastDisp);
	auto paint = [&](int d, int force) {
		if (d < 0 || d >= m_list.GetItemCount())
			return;
		CRect row;
		if (!m_list.GetItemRect(d, &row, LVIR_BOUNDS))
			return;
		if (!force) {
			RECT upd, hit;
			if (!::GetUpdateRect(h, &upd, FALSE) || !::IntersectRect(&hit, &upd, &row))
				return;
		}
		m_list.RedrawWindow(&row, NULL, RDW_INVALIDATE | RDW_UPDATENOW | RDW_NOERASE);
	};
	if (changed && s_lastDisp >= 0)
		paint(s_lastDisp, 1);
	paint(disp, changed ? 1 : 0);
	s_lastDisp = disp;
}

void CMediaPlayerDlg::NotifyPlayIconChanged()
{
	// PlayList::SIconTimer から呼ばれる。Timer1(250ms)待ちだと点滅が間引かれて飛び飛びに見える。
	if (!::IsWindow(m_list.GetSafeHwnd()) || !pl || pl->pc == NULL) return;
	const int cnt = pl->playcnt;
	const int pnt = pl->pnt;
	if (pnt < 0 || pnt >= cnt) return;
	const int disp = MpPcToDisp(this, pnt);
	if (disp < 0) return; // フィルタ外の再生曲はリストに出ない
	const int ic = pl->pc[pnt].icon;
	const int nDisp = m_list.GetItemCount();
	// ♪ はジャケ右に描くため LVIR_ICON だけでは足りない。行左端〜ジャケ+音符を更新する。
	auto redrawNote = [this](int d) {
		if (d < 0 || d >= m_list.GetItemCount()) return;
		CRect r;
		if (!m_list.GetItemRect(d, &r, LVIR_BOUNDS)) {
			m_list.RedrawItems(d, d);
			return;
		}
		r.right = r.left + (m_list.m_mpJacketPx > 0 ? m_list.m_mpJacketPx : kMpJakPx) + (int)(42 * hD2 + 0.5f);
		// UPDATENOW 禁止(名前列の Opaque 描画と競合してちらつく)
		m_list.RedrawWindow(&r, NULL, RDW_INVALIDATE | RDW_NOERASE);
	};
	if (disp != m_lastPlcnt) {
		if (m_lastPlcnt >= 0 && m_lastPlcnt < nDisp)
			redrawNote(m_lastPlcnt);
		m_lastPlcnt = disp;
		m_lastPlayIcon = -999;
	}
	if (ic != m_lastPlayIcon) {
		redrawNote(disp);
		m_lastPlayIcon = ic;
	}
}

// 仮想リスト(LVS_OWNERDATA)の表示内容を pl->pc から供給する(pl の同名処理と同等)。
void CMediaPlayerDlg::OnGetdispinfoList(NMHDR* pNMHDR, LRESULT* pResult)
{
	NMLVDISPINFO* di = reinterpret_cast<NMLVDISPINFO*>(pNMHDR);
	*pResult = 0;
	if (di == NULL || !pl || pl->pc == NULL || pl->playcnt <= 0) return;
	int disp = di->item.iItem;
	int i = MpDispToPc(this, disp);
	if (i < 0 || i >= pl->playcnt) i = 0;
	const playlistdata0& d = pl->pc[i];
	if (di->item.mask & LVIF_TEXT) {
		switch (di->item.iSubItem) {
		case 1: {
			const int rt = ProAudio_GetRating(MpCurListName(), d.fol, d.sub, d.ret2);
			CString marks;
			if (rt > 0 && rt <= 5)
				marks.Format(_T("★%d"), rt);
			_tcsncpy_s(di->item.pszText, di->item.cchTextMax, marks, _TRUNCATE);
		} break;
		case 0: {
			TCHAR buf[1100];
			buf[0] = 0;
			if (m_miss && i < m_missCap && m_miss[i] == 1)
				_tcscpy_s(buf, _T("⚠ "));
			{
				CString marks;
				PlFormatRowMarks(i, d.fol, marks);
				if (!marks.IsEmpty()) {
					_tcscat_s(buf, marks);
					_tcscat_s(buf, _T(" "));
				}
			}
			_tcscat_s(buf, d.name);
			_tcsncpy_s(di->item.pszText, di->item.cchTextMax, buf, _TRUNCATE);
		} break;
		case 2:
			PlEnsureGameName(pl->pc[i]);
			_tcscpy_s(di->item.pszText, di->item.cchTextMax, pl->pc[i].game);
			break;
		case 3: {
			CString s;
			if (d.time == 0) s = _T("");
			else if (d.time == -1) s = LL14(L"取得不能", L"N/A", L"N/D", L"N/D", L"N/D", L"해당 없음", L"不可用", L"غ/م", L"Н/Д", L"k. A.", L"N/D", L"N.v.t.", L"Brak", L"Yok");
			else if (d.time >= 3600) s.Format(_T("%d:%02d:%02d"), d.time / 3600, (d.time / 60) % 60, d.time % 60);
			else s.Format(_T("%d:%02d"), d.time / 60, d.time % 60);
			_tcsncpy_s(di->item.pszText, di->item.cchTextMax, s, _TRUNCATE);
		} break;
		case 4: _tcscpy_s(di->item.pszText, di->item.cchTextMax, d.art); break;
		case 5: _tcscpy_s(di->item.pszText, di->item.cchTextMax, d.alb); break;
		default: break;
		}
	}
	if (di->item.mask & LVIF_IMAGE)
		di->item.iImage = 1; // 空: 既定ILの♪先描きを抑止(自前CDで描く)
}

void CMediaPlayerDlg::OnListItemChanged(NMHDR* pNMHDR, LRESULT* pResult)
{
	*pResult = 0;
	if (plf) return;   // 再生中は表示を差し替えない
	const NMLISTVIEW* p = reinterpret_cast<NMLISTVIEW*>(pNMHDR);
	if (!p || !(p->uChanged & LVIF_STATE)) return;
	if (!((p->uNewState ^ p->uOldState) & LVIS_SELECTED)) return;
	if (!(p->uNewState & LVIS_SELECTED)) return;
	const int disp = p->iItem;
	const int i = MpDispToPc(this, disp);
	if (!pl || i < 0 || i >= pl->playcnt) return;
	// pl->Get は SIcon で♪(pnt)を選択行へ移すため呼ばない。
	// 次に再生する候補(plcnt)と、追従抑止用の pnt1 だけ更新する。
	plcnt = i;
	pl->pnt1 = i;
	m_lastScroll = disp;
}

int CMediaPlayerDlg::GetListScrollAnchor() const
{
	if (!pl || pl->playcnt <= 0) return 0;
	if (pl->pnt1 >= 0 && pl->pnt1 < pl->playcnt) return pl->pnt1;
	if (plcnt >= 0 && plcnt < pl->playcnt) return plcnt;
	if (::IsWindow(m_list.GetSafeHwnd())) {
		int sel = m_list.GetNextItem(-1, LVNI_SELECTED);
		if (sel >= 0 && sel < pl->playcnt) return sel;
	}
	if (::IsWindow(pl->m_lc.GetSafeHwnd())) {
		int sel = pl->m_lc.GetNextItem(-1, LVNI_SELECTED);
		if (sel >= 0 && sel < pl->playcnt) return sel;
		int top = pl->m_lc.GetTopIndex();
		if (top >= 0 && top < pl->playcnt) return top;
	}
	if (pl->pnt >= 0 && pl->pnt < pl->playcnt) return pl->pnt;
	return 0;
}

int CMediaPlayerDlg::GetSelectedPcIndex() const
{
	if (!pl || pl->playcnt <= 0) return -1;
	if (::IsWindow(m_list.GetSafeHwnd())) {
		const int sel = m_list.GetNextItem(-1, LVNI_SELECTED);
		if (sel >= 0) {
			const int pc = MpDispToPc(const_cast<CMediaPlayerDlg*>(this), sel);
			if (pc >= 0 && pc < pl->playcnt) return pc;
		}
	}
	if (pl->pnt1 >= 0 && pl->pnt1 < pl->playcnt) return pl->pnt1;
	if (plcnt >= 0 && plcnt < pl->playcnt) return plcnt;
	if (pl->pnt >= 0 && pl->pnt < pl->playcnt) return pl->pnt;
	return 0;
}

void CMediaPlayerDlg::CollectSelectedPcIndices(std::vector<int>& out) const
{
	out.clear();
	if (!pl || pl->playcnt <= 0) return;
	if (!::IsWindow(m_list.GetSafeHwnd())) return;
	CMediaPlayerDlg* self = const_cast<CMediaPlayerDlg*>(this);
	int k = -1;
	while ((k = self->m_list.GetNextItem(k, LVNI_SELECTED)) != -1) {
		const int pcIdx = MpDispToPc(self, k);
		if (pcIdx >= 0 && pcIdx < pl->playcnt)
			out.push_back(pcIdx);
	}
}

void CMediaPlayerDlg::RestoreListScrollAnchor(int anchor)
{
	if (!::IsWindow(m_list.GetSafeHwnd()) || !pl || pl->playcnt <= 0) return;
	if (anchor < 0) anchor = 0;
	if (anchor >= pl->playcnt) anchor = pl->playcnt - 1;
	for (int k = -1; (k = m_list.GetNextItem(k, LVNI_SELECTED)) != -1; )
		m_list.SetItemState(k, 0, LVIS_SELECTED | LVIS_FOCUSED);
	m_list.SetItemState(anchor, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
	m_list.EnsureVisible(anchor, FALSE);
	m_lastScroll = anchor;   // FollowPlayingRow が直後の選択を上書きしない
}

void CMediaPlayerDlg::InitListScrollPosition()
{
	if (!::IsWindow(m_list.GetSafeHwnd()) || !pl || pl->playcnt <= 0) return;
	int anchor = GetListScrollAnchor();
	RestoreListScrollAnchor(anchor);
	// FollowPlayingRow の初回強制追従を抑え、♪行が変わった時だけ追従する
	if (pl->pnt >= 0 && pl->pnt < pl->playcnt) {
		m_lastScroll = pl->pnt;
		m_lastFollowPnt = pl->pnt;
	}
	else
		m_lastScroll = anchor;
}

// 再生中(♪)の行へカーソル(選択)を移動して可視化する。
// ♪ の行は pl->pnt(SIcon が pc[pnt].icon を再生中アイコンへ切替えている)。
// 項目挿入後に呼ぶこと。pnt が変わった時のみ追従し、同一曲中のユーザー選択は邪魔しない。
// 再生中(♪)行へスクロールして選択する。pl->pnt が変化した場合のみ動作する。
// 起動時の位置復元は InitListScrollPosition() を使う。
void CMediaPlayerDlg::FollowPlayingRow()
{
	if (!::IsWindow(m_list.GetSafeHwnd())) return;
	if (!pl || pl->pc == NULL) return;
	int cnt = m_filtOn ? m_fcnt : pl->playcnt;
	int play = pl->pnt;
	if (play < 0 || play >= pl->playcnt) return;
	// 再生曲(pnt)が変わったときだけ追従。選択行変更では動かさない
	// (旧: m_lastScroll/pnt1 判定だと選択のたび♪行へ吸い付く／Get→SIconで♪が飛ぶ原因だった)
	if (play == m_lastFollowPnt) return;
	m_lastFollowPnt = play;
	pl->pnt1 = -1;
	int playDisp = play;
	if (m_filtOn && m_fmap) {
		playDisp = -1;
		for (int j = 0; j < m_fcnt; ++j) if (m_fmap[j] == play) { playDisp = j; break; }
		if (playDisp < 0) return; // フィルタ外の再生曲は追従しない
	}
	if (m_list.GetItemCount() < cnt) return;   // 項目未挿入なら何もしない
	int k = -1;
	while ((k = m_list.GetNextItem(k, LVNI_SELECTED)) != -1)
		m_list.SetItemState(k, 0, LVIS_SELECTED | LVIS_FOCUSED);
	m_list.SetItemState(playDisp, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
	m_list.EnsureVisible(playDisp, FALSE);
	m_lastScroll = playDisp;
}

// m_mpBtnShort と ps に応じて一時停止/再開ラベルを設定する。
// og->m_ps のフル文言をそのままミラーすると短縮段階が潰れるため、こちらで段階別文言を選ぶ。
void CMediaPlayerDlg::ApplyPauseButtonLabel()
{
	if (!::IsWindow(m_pause.GetSafeHwnd())) return;
	CString text;
	if (ps == 1) {
		if (m_mpBtnShort >= 3)
			text.Empty();
		else
			text = LL14(L"再開", L"Resume", L"Reprendre", L"Riprendi", L"Reanudar", L"재개", L"恢复", L"استئناف", L"Продолжить", L"Fortsetzen", L"Retomar", L"Hervatten", L"Wznów", L"Sürdür");
	}
	else if (m_mpBtnShort >= 3) {
		text.Empty();
	}
	else {
		text = LL14(L"一時停止", L"Pause", L"Pause", L"Pausa", L"Pausa", L"일시정지", L"暂停", L"إيقاف مؤقت", L"Пауза", L"Pause", L"Pausar", L"Pauze", L"Pauza", L"Duraklat");
	}
	HICON hIco = CCC_LoadSharedIcon(ps == 1 ? IDI_CTL_PLAY : IDI_CTL_PAUSE, 24);
	if (hIco)
		m_pause.SetIcon(hIco, NULL);
	CString cur;
	m_pause.GetWindowText(cur);
	if (cur != text) {
		m_pause.SetWindowText(text);
		m_pause.RepaintClient();
	}
}

/* Timer1(SyncFromMain) は再生中に飢える。歌詞の有無が変わった瞬間だけ
   ここから 5行 / 3行+OS を切り替える。毎フレーム DoLayout はしない。 */
static int s_mpLyricsLayout = -1;
static int s_mpLrcExpandLayout = -1;

void MpLyricsForceRelayout()
{
	s_mpLyricsLayout = -1;
	s_mpLrcExpandLayout = -1;
}

static CString MpLyricsPlaceholder()
{
	return CString(LL14(L"歌詞(.lrc)が表示されます", L"Lyrics (.lrc) will be displayed here", L"Paroles (.lrc) affichees ici", L"Testi (.lrc) visualizzati qui", L"Letra (.lrc) mostrada aqui", L"가사(.lrc)가 여기에 표시됩니다", L"歌词(.lrc)将在此显示", L"كلمات (.lrc) ستُعرض هنا", L"Текст (.lrc) отображается здесь", L"Liedtext (.lrc) wird hier angezeigt", L"Letra (.lrc) exibida aqui", L"Songtekst (.lrc) wordt hier getoond", L"Teksty (.lrc) wy?wietlone tutaj", L"Soz (.lrc) burada goruntulenir"));
}

static void MpPutLyricsText(CWnd& w, const CString& s)
{
	if (!w.GetSafeHwnd()) return;
	CString cur;
	w.GetWindowText(cur);
	if (cur != s) w.SetWindowText(s);
}

static void MpSwitchLyricsLayout(CMediaPlayerDlg* mp, int hasLyrics)
{
	if (!mp || !::IsWindow(mp->GetSafeHwnd()))
		return;
	if (mp->m_lrcBadge.GetSafeHwnd()) {
		CString badge;
		if (hasLyrics)
			badge = _T("LRC●");
		else if (savedata.lrc_net)
			badge = _T("net");
		else
			badge = _T("—");
		MpPutLyricsText(mp->m_lrcBadge, badge);
	}
	const int mode = hasLyrics ? 1 : 0;
	if (s_mpLyricsLayout == mode && s_mpLrcExpandLayout == savedata.mpLrcExpand)
		return;
	s_mpLyricsLayout = mode;
	s_mpLrcExpandLayout = savedata.mpLrcExpand;
	if (mp->m_lrc4.GetSafeHwnd() && mp->m_fontInfo.GetSafeHandle() && mp->m_fontTech.GetSafeHandle()) {
		if (hasLyrics) {
			mp->m_lrc4.SetFont(&mp->m_fontInfo, FALSE);
			mp->m_lrc5.SetFont(&mp->m_fontInfo, FALSE);
		} else {
			mp->m_lrc4.SetFont(&mp->m_fontTech, FALSE);
			mp->m_lrc5.SetFont(&mp->m_fontTech, FALSE);
		}
	}
	mp->DoLayout();
	CCC_GroupBoxesBack(mp->GetSafeHwnd());
	mp->RefreshListAfterLayout();
	mp->RedrawWindow(NULL, NULL,
		RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
}

void CMediaPlayerDlg::TickLyricsView()
{
	if (!m_uiReady)
		return;
	extern volatile LONG g_appExiting;
	if (InterlockedCompareExchange(&g_appExiting, 0, 0))
		return;
	if (!InterlockedCompareExchange(&g_xfLrcIgnoreMix, 0, 0)
		&& InterlockedCompareExchange(&g_xfLrcPlayCs, 0, 0) < 0
		&& InterlockedCompareExchange(&g_xfInProgress, 0, 0))
		return;
	if (!og || !::IsWindow(og->GetSafeHwnd()))
		return;
	const int hasLyrics = (og->lrcnum >= 2) ? 1 : 0;
	MpSwitchLyricsLayout(this, hasLyrics);
	if (!hasLyrics) {
		if (m_lrcView.GetSafeHwnd() && ::IsWindow(m_lrcView.GetSafeHwnd()))
			m_lrcView.Clear();
		if (m_lrc.GetSafeHwnd()) {
			MpPutLyricsText(m_lrc, CString());
			MpPutLyricsText(m_lrc2, MpLyricsPlaceholder());
			MpPutLyricsText(m_lrc3, CString());
			m_lrc3.SetSolidFill(FALSE, 0);
		}
		CString s, s2;
		og->m_OS.GetWindowText(s); m_os.GetWindowText(s2); if (s != s2) m_os.SetWindowText(s);
		og->m_cpu.GetWindowText(s); m_cpu.GetWindowText(s2); if (s != s2) m_cpu.SetWindowText(s);
		OggCpuIsaApplyPlayerRows(&m_os3, &m_lrc4, &m_lrc5);
		return;
	}
	/* 歌詞窓は timerp から動く。MP の5行は Timer1 待ちだと再生中に先頭で止まる。 */
	extern double OggGetLyricsPlaySec();
	double sec = OggGetLyricsPlaySec();
	if (sec < 0.0) sec = 0.0;
	const unsigned nowCs = (unsigned)(sec * 100.0 + 0.5);
	const int n = og->lrcnum;
	extern int OggPickLyricsLine(unsigned nowCs);
	int lp = OggPickLyricsLine(nowCs);
	if (lp < 0) lp = 0;
	if (lp >= n) lp = n - 1;
	og->lrccur = lp;
	const bool lrcScroll = (savedata.mpLrcExpand && m_lrcView.GetSafeHwnd()
		&& ::IsWindow(m_lrcView.GetSafeHwnd()));
	if (lrcScroll) {
		const int lines = (n > 1) ? (n - 1) : 0;
		m_lrcView.SetLines(og->lrc, lines, og->lrctm, n);
		m_lrcView.TickFrame();
		return;
	}
	if (!m_lrc.GetSafeHwnd())
		return;
	MpPutLyricsText(m_lrc, (lp >= 2) ? og->lrc[lp - 2] : CString());
	MpPutLyricsText(m_lrc2, (lp >= 1) ? og->lrc[lp - 1] : CString());
	CString hi;
	hi.Format(_T("!@C1E46AA%s"), (LPCTSTR)og->lrc[lp]);
	CString cur3;
	m_lrc3.GetWindowText(cur3);
	if (cur3 != hi) {
		m_lrc3.SetWindowText(hi);
		m_lrc3.SetSolidFill(TRUE, RGB(220, 232, 255));
	}
	MpPutLyricsText(m_lrc4, (lp + 1 < n && !og->lrc[lp + 1].IsEmpty()) ? og->lrc[lp + 1] : CString());
	MpPutLyricsText(m_lrc5, (lp + 2 < n - 1 && !og->lrc[lp + 2].IsEmpty()) ? og->lrc[lp + 2] : CString());
}

// DS/拡張/テンポ/ピッチの%は見える MP スライダーの GetPos から作る。
// 主音量(m_volval)と同じくドラッグ中も即更新する。og 隠れスライダーは timerp 側で追従。
void CMediaPlayerDlg::UpdateSoundAdjLabels()
{
	if (!::IsWindow(GetSafeHwnd())) return;
	CString l, s2;
	const int dsPos = m_dsvol.GetSafeHwnd() ? m_dsvol.GetPos()
		: (og && og->m_dsval.GetSafeHwnd() ? og->m_dsval.GetPos() : -200);
	const double dsp = (dsPos + 499) * 2.0 / 10.0;
	CString dsLbl = (m_dsvolSlW >= (int)(92 * hD2))
		? CString(LL14(L"DirectSound音量", L"DirectSound volume", L"Volume DirectSound", L"Volume DirectSound", L"Volumen DirectSound", L"DirectSound 음량", L"DirectSound音量", L"صوت DirectSound", L"DirectSound", L"DirectSound-Lautstärke", L"Volume DirectSound", L"DirectSound-volume", L"Głośność DirectSound", L"DirectSound sesi"))
		: CString(LL14(L"DS音量", L"DS volume", L"Volume DS", L"Volume DS", L"Volumen DS", L"DS 음량", L"DS音量", L"مستوى DS", L"Громкость DS", L"DS-Lautstärke", L"Volume DS", L"DS-volume", L"Głośność DS", L"DS sesi"));
	l.Format(_T("!@C606868%s!@C206088 %.1f%%"), (LPCTSTR)dsLbl, dsp);
	m_dsvolL.GetWindowText(s2); if (l != s2) m_dsvolL.SetWindowText(l);
	{
		const int kPos = m_kvol.GetSafeHwnd() ? m_kvol.GetPos()
			: (og && og->m_kakuVol.GetSafeHwnd() ? og->m_kakuVol.GetPos() : 100);
		CString lbl = LL14(L"拡張音量", L"Extended volume", L"Volume étendu", L"Volume esteso", L"Volumen extendido", L"확장 음량", L"扩展音量", L"الصوت الموسع", L"Расшир. громкость", L"Erweiterte Lautstärke", L"Volume estendido", L"Uitgebreid volume", L"Rozszerzona głośność", L"Genisletilmis ses");
		l.Format(_T("!@C606868%s!@C904820 %.1f%%"), (LPCTSTR)lbl, (double)kPos);
	}
	m_kvolL.GetWindowText(s2); if (l != s2) m_kvolL.SetWindowText(l);
	{
		const int tPos = m_tempo.GetSafeHwnd() ? m_tempo.GetPos()
			: (og && og->m_tempo_sl.GetSafeHwnd() ? og->m_tempo_sl.GetPos() : 200);
		CString lbl = LL14(L"テンポ", L"Tempo", L"Tempo", L"Tempo", L"Tempo", L"템포", L"速度", L"الإيقاع", L"Темп", L"Tempo", L"Tempo", L"Tempo", L"Tempo", L"Tempo");
		l.Format(_T("!@C606868%s!@C186878 %d%%"), (LPCTSTR)lbl, (int)TempoPercentFromPos(tPos));
	}
	m_tempoL.GetWindowText(s2); if (l != s2) m_tempoL.SetWindowText(l);
	{
		const int pPos = m_pitch.GetSafeHwnd() ? m_pitch.GetPos()
			: (og && og->m_pitch_sl.GetSafeHwnd() ? og->m_pitch_sl.GetPos() : 200);
		CString lbl = LL14(L"ピッチ", L"Pitch", L"Hauteur", L"Altezza", L"Tono", L"피치", L"音高", L"طبقة الصوت", L"Высота", L"Tonhöhe", L"Tom", L"Toonhoogte", L"Wysokość", L"Perde");
		l.Format(_T("!@C606868%s!@C704878 %d%%"), (LPCTSTR)lbl, (int)TempoPercentFromPos(pPos));
	}
	m_pitchL.GetWindowText(s2); if (l != s2) m_pitchL.SetWindowText(l);
}

// og/pl の UI 状態(歌詞・スライダー位置・チェック状態・コンボ選択)をこの画面へ反映する。
// 差分のみ SetWindowText / SetCheck するのはちらつき防止のため。
// Timer1(250ms)から定期呼び出しされるほか、コントロール操作直後にも都度呼ぶ。
void CMediaPlayerDlg::SyncFromMain()
{
	if (!::IsWindow(GetSafeHwnd())) return;

	// タイトル/アーティスト/アルバムはバナーGDIに表示されるためここでは更新しない。

	// 歌詞(5行) / 拡大時カラオケビュー / OS / CPU
	if (og && ::IsWindow(og->GetSafeHwnd())) {
		CString s, s2;
		const bool hasLyrics = (og->lrcnum >= 2);
		const bool lrcScroll = (savedata.mpLrcExpand && m_lrcView.GetSafeHwnd());
		if (lrcScroll) {
			if (hasLyrics) {
				const int n = (og->lrcnum > 1) ? (og->lrcnum - 1) : 0;
				m_lrcView.SetLines(og->lrc, n, og->lrctm, og->lrcnum);
				extern double OggGetLyricsPlaySec();
				m_lrcView.SetPlaySec(OggGetLyricsPlaySec());
			} else {
				m_lrcView.Clear();
			}
		}
		else if (hasLyrics) {
			og->m_lrc.GetWindowText(s); m_lrc.GetWindowText(s2); if (s != s2) m_lrc.SetWindowText(s);
			og->m_lrc2.GetWindowText(s); m_lrc2.GetWindowText(s2); if (s != s2) m_lrc2.SetWindowText(s);
			CString cur = og->lrc[og->lrccur];
			CString hi;
			hi.Format(_T("!@C1E46AA%s"), (LPCTSTR)cur);
			m_lrc3.GetWindowText(s2);
			if (hi != s2) m_lrc3.SetWindowText(hi);
			m_lrc3.SetSolidFill(TRUE, RGB(220, 232, 255));
			og->m_lrc4.GetWindowText(s); m_lrc4.GetWindowText(s2); if (s != s2) m_lrc4.SetWindowText(s);
			og->m_lrc5.GetWindowText(s); m_lrc5.GetWindowText(s2); if (s != s2) m_lrc5.SetWindowText(s);
		} else {
			MpPutLyricsText(m_lrc, CString());
			MpPutLyricsText(m_lrc2, MpLyricsPlaceholder());
			MpPutLyricsText(m_lrc3, CString());
			m_lrc3.SetSolidFill(FALSE, 0);
		}
		if (!hasLyrics) {
			og->m_OS.GetWindowText(s); m_os.GetWindowText(s2); if (s != s2) m_os.SetWindowText(s);
			og->m_cpu.GetWindowText(s); m_cpu.GetWindowText(s2); if (s != s2) m_cpu.SetWindowText(s);
			OggCpuIsaApplyPlayerRows(&m_os3, &m_lrc4, &m_lrc5);
		}
		// 拡大歌詞の有無に関係なく歌詞ウィンドウへ同期（以前は mpLrcExpand 時のみだった）
		SyncDesktopLyricsIfOpen();
		MpSwitchLyricsLayout(this, hasLyrics ? 1 : 0);

		// シーク/音量は timerp → MirrorSeekVol が駆動。ここは二重になるので呼ばない。

		// サウンド調整(DS音量/拡張/テンポ/ピッチ)を og からミラー。ドラッグ中のものは触らない。
		// %ラベルは MP スライダー位置を見る(UpdateSoundAdjLabels)。og 隠れスライダーは
		// ドラッグ中に追いつかないことがあり、数字だけ止まる原因だった。
		CWnd* pf2 = GetFocus();
		HWND hf = pf2 ? pf2->GetSafeHwnd() : NULL;
		if (hf != m_dsvol.GetSafeHwnd() && m_dsvol.GetPos() != og->m_dsval.GetPos())
			m_dsvol.SetPos(og->m_dsval.GetPos(), FALSE);
		if (hf != m_kvol.GetSafeHwnd() && m_kvol.GetPos() != og->m_kakuVol.GetPos())
			m_kvol.SetPos(og->m_kakuVol.GetPos(), FALSE);
		if (hf != m_tempo.GetSafeHwnd() && m_tempo.GetPos() != og->m_tempo_sl.GetPos())
			m_tempo.SetPos(og->m_tempo_sl.GetPos(), FALSE);
		if (hf != m_pitch.GetSafeHwnd() && m_pitch.GetPos() != og->m_pitch_sl.GetPos())
			m_pitch.SetPos(og->m_pitch_sl.GetPos(), FALSE);
		UpdateSoundAdjLabels();

		// 乱数/順次・スペアナ/ステレオ/EQ/簡易ピアノロールの押下見た目
		int v1;
		v1 = savedata.mpListRandom ? 1 : 0; if (m_random.GetCheck() != v1) m_random.SetCheck(v1);
		SyncPushToggleButtons();

		// ジャケット(ボタン/ミニジャケクリック)はデータがあるときのみ有効
		BOOL hasJacket = (og->jx > 0 && !og->img.IsNull());
		if (m_jacket.IsWindowEnabled() != hasJacket)
			m_jacket.EnableWindow(hasJacket);

		// 一時停止/再開ボタン表記(短縮段階を維持)
		ApplyPauseButtonLabel();

		v1 = og->m_c2.GetCheck() ? 1 : 0;
		if (m_savewav.GetCheck() != v1) m_savewav.SetCheck(v1);

		v1 = savedata.mic_mix ? 1 : 0;
		if (m_micMeter.GetSafeHwnd()) {
			// OFF 時は 0。ON でもキャプチャ未稼働ならピークは 0 のまま。
			if (v1)
				m_micMeter.SetLevel(MpMicPeakLevel());
			else
				m_micMeter.SetLevel(0);
		}
		if (m_micmix.GetSafeHwnd() && m_micmix.GetCheck() != v1) m_micmix.SetCheck(v1);
		if (m_miclev.GetSafeHwnd() && GetFocus() != (CWnd*)&m_miclev) {
			int lv = savedata.mic_mix_level;
			if (lv < 0) lv = 0;
			if (lv > 200) lv = 200;
			// UpdateWindow/親Invalidate するとアクリル全面再描画が走り重い
			if (m_miclev.GetPos() != lv) m_miclev.SetPos(lv, FALSE);
		}

		v1 = savedata.saveSongParams ? 1 : 0;
		if (m_saveparam.GetSafeHwnd() && m_saveparam.GetCheck() != v1) m_saveparam.SetCheck(v1);

		if (GetFocus() != (CWnd*)&m_kaisuu) {
			og->m_kaisuu.GetWindowText(s);
			m_kaisuu.GetWindowText(s2);
			if (s != s2) m_kaisuu.SetWindowText(s);
		}
	}

	if (pl && ::IsWindow(pl->GetSafeHwnd())) {
		int v2;
		v2 = pl->m_renzoku.GetCheck() ? 1 : 0; if (m_renzoku.GetCheck() != v2) m_renzoku.SetCheck(v2);
		v2 = pl->m_loop.GetCheck() ? 1 : 0; if (m_loop.GetCheck() != v2) m_loop.SetCheck(v2);
		v2 = pl->m_tool.GetCheck() ? 1 : 0;
		if (m_tip.GetCheck() != v2) { m_tip.SetCheck(v2); ApplyListTooltipState(); }
		v2 = pl->m_saisyo.GetCheck() ? 1 : 0; if (m_mini.GetCheck() != v2) m_mini.SetCheck(v2);
		v2 = pl->m_save_mp3.GetCheck() ? 1 : 0; if (m_savemp3.GetCheck() != v2) m_savemp3.SetCheck(v2);
		v2 = pl->m_save_kpi.GetCheck() ? 1 : 0; if (m_saveds.GetCheck() != v2) m_saveds.SetCheck(v2);
		// プレイリスト一覧の増減や選択変更を反映。
		// ただしユーザーがコンボを操作中(ドロップダウン展開中/フォーカス中)は
		// SetCurSel で選択を奪わない。さもないと「2を選んでも1に戻る」不具合になる。
		if (::IsWindow(pl->m_listchange.GetSafeHwnd())) {
			BOOL busy = m_plsel.GetDroppedState() ||
				(GetFocus() == (CWnd*)&m_plsel);
			int n = pl->m_listchange.GetCount();
			if (n != m_lastComboCount) {
				if (!busy) ReloadPlaylistCombo();
			}
			else if (!busy && m_plsel.GetCurSel() != savedata.playlistnum)
				m_plsel.SetCurSel(savedata.playlistnum);
		}
		if (m_endMode.GetSafeHwnd()) {
			BOOL ebusy = m_endMode.GetDroppedState() || (GetFocus() == (CWnd*)&m_endMode);
			int em = savedata.plEndMode;
			if (em < 0 || em > 3) em = 1;
			if (!ebusy && m_endMode.GetCurSel() != em)
				m_endMode.SetCurSel(em);
		}
	}

	// サイドパネル(左ジャケ/右曲情報)の表示内容が変わったら再描画。
	// 毎フレーム描画はせず、曲(タイトル/アーティスト/アルバム/ジャケ)変化時のみ更新。
	if (!m_jacketRect.IsRectEmpty() || !m_infoPanelRect.IsRectEmpty()) {
		CString fmt; if (::IsWindow(m_os.GetSafeHwnd())) m_os.GetWindowText(fmt);
		CString key;
		const int dispRate = XfDisplaySrcRate();
		const int dispCh = XfDisplaySrcCh();
		int dispBits = abs(XfDisplaySrcBits());
		if (!(dispBits == 8 || dispBits == 16 || dispBits == 24 || dispBits == 32))
			dispBits = 16;
		const int upVis = (dispRate > 0 && g_ds_pcm_rate > 0
			&& (dispRate != g_ds_pcm_rate || dispCh != g_ds_pcm_ch || dispBits != g_ds_pcm_bits)) ? 1 : 0;
		key.Format(_T("%s\x01%s\x01%s\x01%s\x01%s\x01%d\x01%d\x01%d\x01%d\x01%d\x01%d\x01%d"),
			(LPCTSTR)CurrentTrackTitle(), (LPCTSTR)tagname, (LPCTSTR)tagalbum,
			(LPCTSTR)tagtrack, (LPCTSTR)fmt, og ? og->jx : -1,
			upVis, dispRate, dispCh, dispBits,
			g_ds_pcm_rate, g_ds_pcm_ch, g_ds_pcm_bits);
		if (key != m_lastBannerKey) {
			m_lastBannerKey = key;
			extern volatile LONG g_xfInProgress, g_xfOpening, g_xfPrepared;
			extern ULONGLONG g_xfJacketStableUntil;
			/* xfade 開始(SoftOpenでHz等が一瞬変わる)／終了(昇格で jx/タグ更新)では
			 * 暗いトラックフェード＋ジャケ Invalidate を抑止（開始・終了の数回点滅の主因） */
			const bool xfBusy =
				InterlockedCompareExchange(&g_xfInProgress, 0, 0) != 0
				|| InterlockedCompareExchange(&g_xfOpening, 0, 0) != 0
				|| InterlockedCompareExchange(&g_xfPrepared, 0, 0) != 0
				|| (g_xfJacketStableUntil != 0 && GetTickCount64() < g_xfJacketStableUntil);
			if (xfBusy) {
				ResetInfoScroll();
				if (!m_infoPanelRect.IsRectEmpty())
					InvalidateRect(&m_infoPanelRect, FALSE);
			}
			else {
				m_trackFadeStart = GetTickCount();
				ResetInfoScroll();
				InvalidateSidePanels();
			}
		}
	}
}

void CMediaPlayerDlg::EnforceFalcomHidden()
{
	if (savedata.playerMode != 1) return;
	extern CImageBase* maini;
	extern CImageBase* playbase;
	if (og && ::IsWindow(og->GetSafeHwnd()) && ::IsWindowVisible(og->m_hWnd))
		::ShowWindow(og->m_hWnd, SW_HIDE);
	if (pl && ::IsWindow(pl->GetSafeHwnd()) && ::IsWindowVisible(pl->m_hWnd))
		::ShowWindow(pl->m_hWnd, SW_HIDE);
	if (maini && ::IsWindow(maini->GetSafeHwnd()) && ::IsWindowVisible(maini->m_hWnd))
		::ShowWindow(maini->m_hWnd, SW_HIDE);
	if (playbase && ::IsWindow(playbase->GetSafeHwnd()) && ::IsWindowVisible(playbase->m_hWnd))
		::ShowWindow(playbase->m_hWnd, SW_HIDE);
}

// 再生位置・時間表示・音量を og からミラーする高速ミラー関数。
// Timer3(100ms)と SyncFromMain から呼ばれる。og の timerp が playb(再生位置)を
// SetPos するため、それに合わせて m_seek と m_time を追従させる。
// タスクバー進捗(ITaskbarList3)も og ではなく mp のウィンドウに対して設定する。
void CMediaPlayerDlg::MirrorSeekVol()
{
	if (!og || !::IsWindow(og->GetSafeHwnd()) || !::IsWindow(GetSafeHwnd())) return;
	CString s2;
	// シーク(og->m_time=範囲スライダー。timerp が playb を SetPos するのでそれに追従)
	if (!m_seekDragging) {
		int mn = og->m_time.GetMinValue();
		int mx = og->m_time.GetMaxValue();
		if (mx <= mn) mx = mn + 1;
		int psPos = og->m_time.GetPos();
		// シーク直後: decode/timerp が1〜数フレ旧位置を返す間は確定位置を維持（一瞬戻るのを防ぐ）
		if (m_seekHoldUntil != 0) {
			const ULONGLONG now = GetTickCount64();
			int eps = (mx - mn) / 200;
			if (eps < 1) eps = 1;
			if (abs(psPos - m_seekHoldPos) <= eps || now >= m_seekHoldUntil)
				m_seekHoldUntil = 0;
			else
				psPos = m_seekHoldPos;
		}
		int selMn, selMx; og->m_time.GetSelection(selMn, selMx);
		// A-B 有効時は巻き戻しのみ（緑帯はループのまま。A-Bは別つまみ/帯）
		if (m_abApos >= 0 && m_abBpos > m_abApos) {
			// ユーザーがシーク操作中は巻き戻さない（離した直後の Mirror で旧位置へ戻る温床）
			if (!m_seekDragging && !m_abWrapBusy && plf && ps != 1 && psPos >= m_abBpos) {
				m_abWrapBusy = 1;
				m_abLoopCount++;
				og->m_time.SetPos(m_abApos);
				og->SendMessage(WM_HSCROLL, MAKEWPARAM(SB_THUMBPOSITION, m_abApos), (LPARAM)og->m_time.GetSafeHwnd());
				psPos = m_abApos;
				m_abWrapBusy = 0;
			}
		}
		// 一括更新+見た目変化時のみ Invalidate。ループ選択と A-B を分離して渡す。
		m_seek.SetPlaybackMirror(psPos, selMn, selMx, mn, mx, m_abApos, m_abBpos);
		// 開いているツールメニューのシーク／ループ／A-B も再生に追従
		if (CCustomPopupMenu* pop = CCustomPopupMenu::GetTrackingRoot())
			pop->LiveMirrorRange(0x00E01001u, psPos, selMn, selMx, mn, mx, m_abApos, m_abBpos);
		// MP3 等はスライダーが frames/100。動画系(aa*100)は centisec。それ以外は PCM フレーム。
		{
			int tb = wavbit_sample_Hz > 0 ? wavbit_sample_Hz : 44100;
			if (mode == -10)
				tb = max(1, tb / 100);
			else if (mode == -2 || videoonly)
				tb = 100;
			m_seek.SetTimeBaseHz(tb);
		}
		{
			const BOOL gridOn = (savedata.mpBeatGrid && savedata.mpDetectedBpm > 0) ? TRUE : FALSE;
			m_seek.SetBeatGrid(gridOn ? (float)savedata.mpDetectedBpm : 0.f, gridOn,
				savedata.mpBeatGridOffsetMs,
				savedata.mpDetectedMeterNum >= 2 ? savedata.mpDetectedMeterNum : 4);
		}
		{
			int xms = 0;
			if (savedata.mpXfadePreview)
				xms = (int)((savedata.wav_export_xfade_sec > 0.f ? savedata.wav_export_xfade_sec : 5.f) * 1000.f + 0.5f);
			m_seek.SetXfadePreviewMs(xms);
		}
		KickWaveOverview();
		RefreshSeekCues();
		{
			/* モノラルは spelv[0..87] がスペアナ本体。先頭64本をシークに載せるとのっかかる。
			   リボンは出さない。ピークは波形の穴埋めだけに使う（ST は 100/200 台）。 */
			float peak = 1.f;
			for (int i = 0; i < 88; ++i) {
				float v = (float)spelv[i];
				if ((float)spelv[100 + i] > v) v = (float)spelv[100 + i];
				if ((float)spelv[200 + i] > v) v = (float)spelv[200 + i];
				if (v > peak) peak = v;
			}
			if (peak < 1.f) peak = 1.f;
			m_seek.SetMeterRibbon(NULL, 0);
			// #1: PCM ライブピーク優先(スペアナOFFでも埋まる)。WAVは後からフル概観で置換
			if (savedata.mpSeekWave && plf) {
				float amp = ProAudio_LivePeak();
				if (amp < 0.02f && peak > 1.f) {
					float a = peak / 96.f;
					if (a > 1.f) a = 1.f;
					amp = a;
				}
				m_seek.AccumulateWaveAtPos(psPos, amp, 512);
			}
		}
		double pct = (double)(psPos - mn) * 100.0 / (double)(mx - mn);
		if (pct < 0.0) pct = 0.0; if (pct > 100.0) pct = 100.0;
		// m_time は ~42px。L%d を押し込むと DrawSmartText で潰れる → % のみ、周回は Tip へ。
		CString t;
		t.Format(_T("!@C206830%.1f%%"), pct);
		m_time.GetWindowText(s2); if (t != s2) m_time.SetWindowText(t);
		if (m_tooltip.GetSafeHwnd()) {
			CString tip;
			if (m_abApos >= 0 && m_abBpos > m_abApos && m_abLoopCount > 0)
				tip.Format(_T("%.1f%%  A-B L%d"), pct, m_abLoopCount);
			else
				tip.Format(_T("%.1f%%"), pct);
			m_tooltip.UpdateTipText(tip, &m_time);
		}

		// #6: ジャケット残時間リングを進捗に合わせて更新(1%刻みで Invalidate)
		if (savedata.mpJacketRemOverlay && !m_jacketRect.IsRectEmpty() && plf) {
			extern ULONGLONG g_xfJacketStableUntil;
			if (!(g_xfJacketStableUntil != 0 && GetTickCount64() < g_xfJacketStableUntil)) {
				const int bucket = (int)(pct + 0.5);
				if (bucket != m_jacketRemBucket) {
					m_jacketRemBucket = bucket;
					/* Invalidate せず直接提示（黒→描画の点滅を避ける） */
					CClientDC dc(this);
					PresentJacketCached(&dc);
				}
			}
		}

		// タスクバー進捗。og は非表示なのでこの MP 画面 HWND に設定。
		// 再生=緑 / 一時停止=黄 / 読み込み=不定 / 停止=消す
		// 状態またはパーミル(0..1000)が変化した時だけ送る（毎フレームCOM IPC連打を抑止）
		if (ptl) {
			extern int g_oggKpiLoading;
			static HWND s_tbHwnd = nullptr;
			static int s_tbState = -1;
			static int s_tbPermille = -1;
			if (s_tbHwnd != m_hWnd) {
				s_tbHwnd = m_hWnd;
				s_tbState = -1;
				s_tbPermille = -1;
			}
			if (g_oggKpiLoading) {
				if (s_tbState != (int)TBPF_INDETERMINATE) {
					ptl->SetProgressState(m_hWnd, TBPF_INDETERMINATE);
					s_tbState = (int)TBPF_INDETERMINATE;
					s_tbPermille = -1;
				}
			}
			else if (plf && mx > mn) {
				const TBPFLAG wantState = (ps == 1) ? TBPF_PAUSED : TBPF_NORMAL;
				const ULONGLONG cur = (ULONGLONG)(psPos - mn);
				const ULONGLONG tot = (ULONGLONG)(mx - mn);
				const int pm = (tot > 0) ? (int)((cur * 1000ULL) / tot) : 0;
				if (s_tbState != (int)wantState) {
					ptl->SetProgressState(m_hWnd, wantState);
					s_tbState = (int)wantState;
					s_tbPermille = -1;
				}
				if (s_tbPermille != pm) {
					ptl->SetProgressValue(m_hWnd, cur, tot);
					s_tbPermille = pm;
				}
			}
			else {
				if (s_tbState != (int)TBPF_NOPROGRESS) {
					ptl->SetProgressState(m_hWnd, TBPF_NOPROGRESS);
					s_tbState = (int)TBPF_NOPROGRESS;
					s_tbPermille = -1;
				}
			}
		}
	}
	// 音量(og->m_sl 0..100000 を 0..100 でミラー)
	int v = og->m_sl.GetPos() / 1000;
	if (v < 0) v = 0; if (v > 100) v = 100;
	CWnd* pf = GetFocus();
	if (!(pf && pf->GetSafeHwnd() == m_vol.GetSafeHwnd()) && m_vol.GetPos() != v)
		m_vol.SetPos(v, FALSE);
	double vpct = (double)og->m_sl.GetPos() / 1000.0;
	if (!og->deve) vpct *= 100.0;
	CString vs; vs.Format(_T("!@C206830%.1f%%"), vpct); m_volval.GetWindowText(s2); if (vs != s2) m_volval.SetWindowText(vs);
	UpdateSoundAdjLabels();
}

void CMediaPlayerDlg::SavePos()
{
	if (!::IsWindow(GetSafeHwnd())) return;
	if (IsIconic() || IsZoomed()) return; // 最大化中は通常サイズを潰さない
	RECT r; GetWindowRect(&r);
	int x = r.left, y = r.top;
	int w = r.right - r.left, h = r.bottom - r.top;
	CCC_ClampWindowPos(x, y, w, h);
	if (x != r.left || y != r.top)
		::SetWindowPos(m_hWnd, NULL, x, y, 0, 0,
			SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
	savedata.mpx = x;
	savedata.mpy = y;
	savedata.mpw = w;
	savedata.mph = h;
	savedata.mpHasPos = 1;
	// リストの列幅も保存(最終列と★は起動時フィット/既定のため意味スロット 0..3 のみ)
	// mpcol: [0]=名前 [1]=ゲーム [2]=時間 [3]=アーティスト (列index 0,2,3,4)
	if (::IsWindow(m_list.GetSafeHwnd())) {
		int w = m_list.GetColumnWidth(0);
		if (w > 0) savedata.mpcol[0] = w;
		w = m_list.GetColumnWidth(2);
		if (w > 0) savedata.mpcol[1] = w;
		w = m_list.GetColumnWidth(3);
		if (w > 0) savedata.mpcol[2] = w;
		w = m_list.GetColumnWidth(4);
		if (w > 0) savedata.mpcol[3] = w;
	}
}

// 欠損走査スナップショット(UIスレッドで確保→ワーカが解放/結果ごと Post)
struct MpMissJob {
	HWND hwnd;
	LONG gen;
	int count;       // 走査対象件数(全曲ではなく要チェック分)
	int* indices;    // pc インデックス
	int* subs;
	TCHAR* fols;     // count * 1024
	char* result;
};

static UINT AFX_CDECL MpMissScanThread(LPVOID p)
{
	MpMissJob* job = (MpMissJob*)p;
	if (!job) return 0;
	for (int i = 0; i < job->count; ++i) {
		const TCHAR* fol = job->fols + (size_t)i * 1024;
		// ディスクキャッシュ読込もワーカ側(UIで全曲 CreateFile しない)
		const int cached = PlMissDiskGet(fol);
		if (cached == 0) {
			job->result[i] = 0;
			continue;
		}
		job->result[i] = PlTrackLooksMissing(job->subs[i], fol) ? 1 : 0;
		PlMissDiskSet(fol, job->result[i] ? 1 : 0);
	}
	if (job->hwnd && ::IsWindow(job->hwnd))
		::PostMessage(job->hwnd, WM_MP_MISS_DONE, (WPARAM)job->gen, (LPARAM)job);
	else {
		free(job->indices);
		free(job->subs);
		free(job->fols);
		free(job->result);
		free(job);
	}
	return 0;
}

void CMediaPlayerDlg::StopMissScan()
{
	InterlockedIncrement(&m_missGen);
	InterlockedIncrement(&m_jakGen);
	m_jakPend[0] = 0;
	// 稼働中スレッドは古い gen の結果を OnMissScanDone / OnJakLoadDone で破棄する
}

void CMediaPlayerDlg::KickMissScan()
{
	if (!::IsWindow(GetSafeHwnd()) || !pl || !pl->pc || pl->playcnt <= 0)
		return;

	const int n = pl->playcnt;
	if (m_missCap < n) {
		char* np = (char*)realloc(m_miss, (size_t)n);
		if (!np) return;
		if (m_missCap > 0)
			memset(np + m_missCap, 0, (size_t)(n - m_missCap));
		else
			memset(np, 0, (size_t)n);
		m_miss = np;
		m_missCap = n;
		m_missScan = 0; // 未完了
	}
	else if (m_missCap > n) {
		m_missCap = n;
		m_missScan = 0;
	}

	// 既に完了済み、または走査中なら何もしない
	if (m_missScan >= n) return;
	if (InterlockedCompareExchange(&m_missBusy, 1, 0) != 0) return;

	// UI では PlMissDiskGet しない。全曲スナップショットをワーカへ渡す。
	MpMissJob* job = (MpMissJob*)malloc(sizeof(MpMissJob));
	if (!job) {
		InterlockedExchange(&m_missBusy, 0);
		return;
	}
	ZeroMemory(job, sizeof(*job));
	job->hwnd = m_hWnd;
	job->gen = InterlockedIncrement(&m_missGen);
	job->count = n;
	job->indices = (int*)malloc(sizeof(int) * (size_t)n);
	job->subs = (int*)malloc(sizeof(int) * (size_t)n);
	job->fols = (TCHAR*)malloc(sizeof(TCHAR) * 1024 * (size_t)n);
	job->result = (char*)malloc((size_t)n);
	if (!job->indices || !job->subs || !job->fols || !job->result) {
		free(job->indices); free(job->subs); free(job->fols); free(job->result); free(job);
		InterlockedExchange(&m_missBusy, 0);
		return;
	}
	for (int i = 0; i < n; ++i) {
		job->indices[i] = i;
		job->subs[i] = pl->pc[i].sub;
		_tcsncpy_s(job->fols + (size_t)i * 1024, 1024, pl->pc[i].fol, _TRUNCATE);
	}
	if (!AfxBeginThread(MpMissScanThread, job, THREAD_PRIORITY_BELOW_NORMAL)) {
		free(job->indices); free(job->subs); free(job->fols); free(job->result); free(job);
		InterlockedExchange(&m_missBusy, 0);
	}
}

LRESULT CMediaPlayerDlg::OnMissScanDone(WPARAM wParam, LPARAM lParam)
{
	MpMissJob* job = (MpMissJob*)lParam;
	InterlockedExchange(&m_missBusy, 0);
	if (!job) return 0;
	const LONG gen = (LONG)wParam;
	const BOOL accept = (gen == m_missGen) && m_miss && pl && pl->pc
		&& job->count > 0 && job->indices && job->result;
	if (accept) {
		for (int k = 0; k < job->count; ++k) {
			const int i = job->indices[k];
			if (i >= 0 && i < m_missCap && i < pl->playcnt)
				m_miss[i] = job->result[k] ? 1 : 0;
		}
		m_missScan = pl->playcnt;
		if (::IsWindow(m_list.GetSafeHwnd()))
			m_list.Invalidate(FALSE);
		// プレイリスト窓の⚠も同じ結果を参照するため再描画
		if (pl && ::IsWindow(pl->m_lc.GetSafeHwnd()))
			pl->m_lc.Invalidate(FALSE);
		UpdateMissChrome();
	}
	else {
		// PL が変わっていたら次の Kick でやり直す
		m_missScan = 0;
	}
	free(job->indices);
	free(job->subs);
	free(job->fols);
	free(job->result);
	free(job);
	return 0;
}

#if defined(_WIN64)
void CMediaPlayerDlg::OnTimer(UINT_PTR nIDEvent)
#else
void CMediaPlayerDlg::OnTimer(UINT nIDEvent)
#endif
{
	extern BOOL IsOmakeTacticsOpen();
	if (IsOmakeTacticsOpen())
		return;
	if (nIDEvent == IDT_OGG_RESUME_PROMPT) {
		KillTimer(IDT_OGG_RESUME_PROMPT);
		OggRunResumePrompt();
		return;
	}
	if (nIDEvent == IDT_OGG_RESUME_RESTART) {
		KillTimer(IDT_OGG_RESUME_RESTART);
		RequestPlaybackRestart(NULL);
		return;
	}
	if (nIDEvent == 1) {
		// 低速: テキスト/リスト/シーク/音量を同期(変化時のみ更新)
		SyncFromMain();
		RefreshList(FALSE);
		// 欠損判定はワーカスレッド(KickMissScan)。UI で PathFileExists しない。
		KickMissScan();
		EnforceFalcomHidden();
		if (m_sleepEndTick != 0)
			UpdateQueueChrome();
		// 描画タイマー(2)は 60fps 固定。更新頻度の律速は og 側(ms2カウンタ)が行うため、
		// ここで張り直す必要はない。
	}
	else if (nIDEvent == 8) {
		// ミニジャケ: 温いときは 500ms に間引き(毎60msの空監視をやめる)。
		// スクロール/未解決で 60ms に戻す。ディスク再読込はしない。
		extern LONG COgg_GetGdiPaintPending();
		static int s_jakLastTop = -1;
		const int topNow = ::IsWindow(m_list.GetSafeHwnd()) ? m_list.GetTopIndex() : -1;
		if (topNow != s_jakLastTop) {
			s_jakLastTop = topNow;
			if (s_mpJakTimerMs != 60) {
				s_mpJakTimerMs = 60;
				SetTimer(8, 60, NULL);
			}
		}
		BOOL work = FALSE;
		if (COgg_GetGdiPaintPending() == 0)
			work = MpJacketLoadVisible(this, TRUE, FALSE);
		else
			work = TRUE; // pending 中は高速側を維持し描画回復後すぐ再開
		const UINT want = work ? 60u : 500u;
		if (want != s_mpJakTimerMs) {
			s_mpJakTimerMs = want;
			SetTimer(8, want, NULL);
		}
	}
	else if (nIDEvent == 2) {
		// 安全網: pending 中に 100ms 毎 Invalidate すると重い OnPaint と重なって約2倍になる。
		// 取りこぼし(80ms以上残存)のときだけ、200ms に1回促す。
		extern LONG COgg_GetGdiPaintPending();
		extern DWORD COgg_GetGdiPaintPendingAgeMs();
		if (::IsWindowVisible(GetSafeHwnd()) && !IsIconic()
			&& COgg_GetGdiPaintPending() && COgg_GetGdiPaintPendingAgeMs() >= 80u) {
			static DWORD s_lastBannerNudge = 0;
			const DWORD now = GetTickCount();
			if (s_lastBannerNudge == 0 || (now - s_lastBannerNudge) >= 200u) {
				s_lastBannerNudge = now;
				InvalidateRect(&m_bannerRect, FALSE);
			}
		}
	}
	else if (nIDEvent == 3) {
		extern int playy;
		/* 停止中は 33ms BPM/LRC/リモートを回さない。ホバーだけ残してバナー前面化の種は維持。 */
		if (playy == 0) {
			if (::IsWindowVisible(GetSafeHwnd()) && !IsIconic()) {
				CPoint pt; ::GetCursorPos(&pt); ScreenToClient(&pt);
				g_mpBannerHover = (!g_mpSideJacket && m_bannerRect.PtInRect(pt)) ? 1 : 0;
			}
			else g_mpBannerHover = 0;
		}
		else {
		MpBpmOnTimerTick();
		if (savedata.mpRemoteOn)
			MpRemoteUiTick(this);
		// シーク/音量ミラーは timerp 側(同一UIターン)に一本化。
		// 歌詞は 16ms 1本（拡大ビュー自身 / 歌詞ウィンドウ親）。ここから重ねない。
		// EQ/ピアノ/スペアナ/ST を X ボタン等で閉じたときも押下見た目を追従
		SyncPushToggleButtons();
		// バナーのホバー状態を再計算(カーソルが帯の上にあれば前面化アニメ継続)。
		// 前面ウィンドウ条件は付けない(再生でフォーカスが移ってもアニメを止めない)。
		if (::IsWindowVisible(GetSafeHwnd()) && !IsIconic()) {
			CPoint pt; ::GetCursorPos(&pt); ScreenToClient(&pt);
			// ジャケットを左へ分離している間はバナー内蔵ジャケが無いので
			// ホバー演出(タイトル減光・ジャケ前面化)は無効化する。
			g_mpBannerHover = (!g_mpSideJacket && m_bannerRect.PtInRect(pt)) ? 1 : 0;
			{
				/* 停止中、ホバーが変わったフレームだけバナー合成を起こす。 */
				static int s_hov = -1;
				extern int playf;
				extern int plf;
				extern void COgg_RequestStoppedBanner();
				if (s_hov != g_mpBannerHover) {
					s_hov = g_mpBannerHover;
					if (plf == 0 && playf == 0)
						COgg_RequestStoppedBanner();
				}
			}

			// info パネルスクロールは TheadLoop から vblank で駆動（60fps・1px）
			// Timer3 では行わない（精度不足のため TheadLoop ベースに移植済み）
		}
		else g_mpBannerHover = 0;
		} /* playy != 0 */
	}
	else if (nIDEvent == 4) {
		// 遅延アクリル再適用(合成確定後)。一度きり。
		KillTimer(4);
#if CCUSTOM_AERO_SUPPORT
		if (savedata.aero == 1) {
			RefreshAeroMode();
			if (CCC_IsWin11()) {
				BOOL comp = FALSE;
				if (SUCCEEDED(::DwmIsCompositionEnabled(&comp)) && comp) {
					int bt = 3;  // DWMSBT_TRANSIENTWINDOW(アクリル)
					::DwmSetWindowAttribute(m_hWnd, DWMWA_SYSTEMBACKDROP_TYPE, &bt, sizeof(bt));
					MARGINS mg = { -1, -1, -1, -1 };
					::DwmExtendFrameIntoClientArea(m_hWnd, &mg);
				}
			}
			RedrawWindow(NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
			// ExtendFrame 直後は子の α が落ちる。ボタンは即不透明再描画。
			for (HWND h = ::GetWindow(m_hWnd, GW_CHILD); h; h = ::GetWindow(h, GW_HWNDNEXT))
				CCC_ForceRepaintHwnd(h);
		}
#endif
	}
	else if (nIDEvent == 6) {
		// 起動直後のスクロールバー未表示対策(両モード)。モード切替時と同じく
		// 子の非クライアント(枠/スクロールバー)を再描画させる。RDW_FRAME により
		// リストへ WM_NCPAINT が飛び、アクリル時は OpaqueFixer が不透明化する。
		KillTimer(6);
		if (::IsWindow(m_list.GetSafeHwnd())) {
			if (pl && pl->playcnt > 0) {
				int anchor = GetListScrollAnchor();
				m_list.SetItemCount(pl->playcnt);   // 可視状態で範囲を再確定
				RestoreListScrollAnchor(anchor);    // SetItemCount で先頭へ戻るのを防ぐ
			}
			m_list.RedrawWindow(NULL, NULL, RDW_FRAME | RDW_NOERASE);
		}
	}
	else if (nIDEvent == kTimerListHdrDrag) {
		TickListHdrDragFit();
	}
	else if (nIDEvent == 9) {
		KillTimer(9);
		savedata.mpSleepMin = 0;
		MpPersistSavedataQuick();
		OnFadeout();
		if (og && ::IsWindow(og->GetSafeHwnd()))
			og->SendMessage(WM_COMMAND, MAKEWPARAM(IDC_BUTTON1, BN_CLICKED), 0); // stop
	}
	else if (nIDEvent == 7) {
		MpAlarmTick(this);
	}
	CCustomBlurDialogExBase::OnTimer(nIDEvent);
}

void CMediaPlayerDlg::OnSize(UINT nType, int cx, int cy)
{
	CCustomBlurDialogExBase::OnSize(nType, cx, cy);
	// Create/MoveWindow 中の WM_SIZE は列作成前などに来る。
	// 未準備の GetCheck/DoLayout は ENSURE→「引数が正しくありません」。
	if (!m_uiReady)
		return;
	extern void COgg_RequestStoppedBanner();
	if (nType != SIZE_MINIMIZED)
		COgg_RequestStoppedBanner();
	try {
	if (nType == SIZE_MINIMIZED) {
		if (m_mini.GetSafeHwnd() && m_mini.GetCheck() && og && ::IsWindow(og->GetSafeHwnd())) {
			if (og->m_EqualizerDlg && ::IsWindow(og->m_EqualizerDlg->GetSafeHwnd())) {
				m_savedEqVisible = ::IsWindowVisible(og->m_EqualizerDlg->m_hWnd) ? 1 : 0;
				if (m_savedEqVisible) ::ShowWindow(og->m_EqualizerDlg->m_hWnd, SW_HIDE);
			}
			if (og->m_PianoRollDlg && ::IsWindow(og->m_PianoRollDlg->GetSafeHwnd())) {
				m_savedPianoVisible = ::IsWindowVisible(og->m_PianoRollDlg->m_hWnd) ? 1 : 0;
				if (m_savedPianoVisible) ::ShowWindow(og->m_PianoRollDlg->m_hWnd, SW_HIDE);
			}
			if (og->m_AnalyzerDlg && ::IsWindow(og->m_AnalyzerDlg->GetSafeHwnd())) {
				m_savedAnalyzerVisible = ::IsWindowVisible(og->m_AnalyzerDlg->m_hWnd) ? 1 : 0;
				if (m_savedAnalyzerVisible) ::ShowWindow(og->m_AnalyzerDlg->m_hWnd, SW_HIDE);
			}
		}
		if (og && ::IsWindow(og->GetSafeHwnd()))
			og->HideMidiMonitorForMinimize();
		return;
	}
	if (::IsWindow(m_hWnd)) {
		if (nType == SIZE_RESTORED || nType == SIZE_MAXIMIZED) {
			extern void COgg_ResetBannerMarqueeClock();
			COgg_ResetBannerMarqueeClock();
			ResetInfoMarqueeClock();
		}
		if (nType == SIZE_RESTORED && og && ::IsWindow(og->GetSafeHwnd()))
			og->RestoreMidiMonitorAfterMinimize();
		if (nType == SIZE_RESTORED && m_mini.GetSafeHwnd() && m_mini.GetCheck() && og && ::IsWindow(og->GetSafeHwnd())) {
			if (m_savedEqVisible && og->m_EqualizerDlg && ::IsWindow(og->m_EqualizerDlg->GetSafeHwnd()))
				::ShowWindow(og->m_EqualizerDlg->m_hWnd, SW_SHOW);
			if (m_savedPianoVisible && og->m_PianoRollDlg && ::IsWindow(og->m_PianoRollDlg->GetSafeHwnd()))
				::ShowWindow(og->m_PianoRollDlg->m_hWnd, SW_SHOW);
			if (m_savedAnalyzerVisible && og->m_AnalyzerDlg && ::IsWindow(og->m_AnalyzerDlg->GetSafeHwnd()))
				::ShowWindow(og->m_AnalyzerDlg->m_hWnd, SW_SHOW);
			m_savedEqVisible = 0;
			m_savedPianoVisible = 0;
			m_savedAnalyzerVisible = 0;
		}
		DoLayout();
		// リサイズ: 四辺連鎖は ENTERSIZEMOVE 無しでも pOld→pNew 増分で動く
		// （左辺リサイズで右の UI を動かさない）
		// 最大化中はメイン追随・リサイズ追随を動かさない（最大化窓は移動不可のため）
		{
			CRect wr;
			GetWindowRect(&wr);
			if (nType == SIZE_MAXIMIZED) {
				m_mpWasMaximized = true;
				m_cascadePrevRc = wr;
				m_cascadePrevValid = true;
			} else if (nType == SIZE_RESTORED && m_mpWasMaximized) {
				// 最大化解除（ボタン／タイトルドラッグ）→ 追随を再開
				m_mpWasMaximized = false;
				CCC_MainLockRefreshOffsetsFor(this, NULL);
				CCC_MainLockOnMainMoving(&wr);
				m_cascadePrevRc = wr;
				m_cascadePrevValid = true;
			} else if (!IsZoomed()) {
				if (m_cascadePrevValid) {
					const int dw = wr.Width() - m_cascadePrevRc.Width();
					const int dh = wr.Height() - m_cascadePrevRc.Height();
					if (dw != 0 || dh != 0)
						CCC_NeighborCascadeOnMainResize(&m_cascadePrevRc, &wr);
					else if (wr.left != m_cascadePrevRc.left || wr.top != m_cascadePrevRc.top)
						CCC_MainLockOnMainMoving(&wr);
				}
				m_cascadePrevRc = wr;
				m_cascadePrevValid = true;
			} else {
				m_cascadePrevRc = wr;
				m_cascadePrevValid = true;
			}
		}
		if (!m_inSizeMove) {
			if (::IsWindow(m_list.GetSafeHwnd()))
				m_list.RedrawWindow(NULL, NULL, RDW_FRAME | RDW_NOERASE);
		}
	}
	}
	catch (CException* e)
	{
		OutputDebugString(_T("[CMediaPlayerDlg::OnSize] CException swallowed\n"));
		e->Delete();
	}
}

void CMediaPlayerDlg::OnEnterSizeMove()
{
	m_inSizeMove = true;
	GetWindowRect(&m_cascadePrevRc);
	m_cascadePrevValid = true;
	CCC_NeighborCascadeBegin(m_hWnd);
	Default();
}

void CMediaPlayerDlg::OnExitSizeMove()
{
	m_inSizeMove = false;
	if (::IsWindow(m_hWnd) && !IsIconic()) {
		DoLayout();
		{
			CRect wr;
			GetWindowRect(&wr);
			if (IsZoomed()) {
				m_mpWasMaximized = true;
				m_cascadePrevRc = wr;
			} else if (m_mpWasMaximized) {
				m_mpWasMaximized = false;
				CCC_MainLockRefreshOffsetsFor(this, NULL);
				CCC_MainLockOnMainMoving(&wr);
				m_cascadePrevRc = wr;
			} else if (m_cascadePrevValid) {
				CCC_NeighborCascadeOnMainResize(&m_cascadePrevRc, &wr);
				m_cascadePrevRc = wr;
			} else {
				CCC_MainLockOnMainMoving(&wr);
				m_cascadePrevRc = wr;
			}
		}
		CCC_NeighborCascadeEnd();
		m_cascadePrevValid = false;
		// 確定時に一度だけ無効化。UPDATENOW はボタンが逐次描画されるので使わない。
		RedrawWindow(NULL, NULL,
			RDW_INVALIDATE | RDW_NOERASE | RDW_ALLCHILDREN);
		if (::IsWindow(m_list.GetSafeHwnd()))
			m_list.RedrawWindow(NULL, NULL, RDW_FRAME | RDW_NOERASE);
	}
	Default();
}

void CMediaPlayerDlg::OnMoving(UINT fwSide, LPRECT pRect)
{
	CCustomBlurDialogExBase::OnMoving(fwSide, pRect);
	// 最大化中は追随しない（解除後の OnSize / 通常移動で再開）
	if (!IsZoomed())
		CCC_MainLockOnMainMoving(pRect);
	SavePos();
}

void CMediaPlayerDlg::OnGetMinMaxInfo(MINMAXINFO* lpMMI)
{
	lpMMI->ptMinTrackSize.x = (int)(620 * hD2);
	lpMMI->ptMinTrackSize.y = (int)(560 * hD2);
	CCustomBlurDialogExBase::OnGetMinMaxInfo(lpMMI);
}

// クリップが帯の一部だけのとき、画面へ出す矩形を集める。不明なら -1（全面提示）。
static int CollectBannerClip(HDC hdc, const CRect& banner, RECT* out, int cap)
{
	if (!hdc || !out || cap <= 0 || banner.IsRectEmpty()) return -1;
	HRGN rgn = ::CreateRectRgn(0, 0, 0, 0);
	if (!rgn) return -1;
	const int kind = ::GetClipRgn(hdc, rgn);
	if (kind != 1) {
		::DeleteObject(rgn);
		return -1;
	}
	alignas(16) BYTE buf[8192];
	const DWORD got = ::GetRegionData(rgn, sizeof(buf), (RGNDATA*)buf);
	::DeleteObject(rgn);
	if (got == 0) return -1;
	RGNDATA* data = (RGNDATA*)buf;
	if (data->rdh.nCount > 64) return -1;
	RECT* rs = (RECT*)data->Buffer;
	int n = 0;
	for (DWORD i = 0; i < data->rdh.nCount; ++i) {
		RECT h;
		if (!::IntersectRect(&h, &rs[i], (const RECT*)&banner)) continue;
		if (h.right <= h.left || h.bottom <= h.top) continue;
		if (n >= cap) return -1;
		out[n++] = h;
	}
	return n;
}

// og のオフスクリーン合成面(スペアナ+ジャケ+時間)を帯に描画(同一UIスレッドなので安全)
void CMediaPlayerDlg::BlitVisualizer(CDC* pDC)
{
	if (!pDC || m_bannerRect.IsRectEmpty()) return;
	if (dc.GetSafeHdc() == NULL) return;
	int dw = m_bannerRect.Width(), dh = m_bannerRect.Height();
	if (dw <= 0 || dh <= 0) return;

	// 常にメモリDCへ1枚合成してから画面へ1回だけ Blit。
	// メーターを後段で重ねるとアクリルでちらつく。
	if (m_memBanner.GetSafeHdc() == NULL)
		m_memBanner.CreateCompatibleDC(pDC);
	if (m_bannerCacheW != dw || m_bannerCacheH != dh || m_bmpBanner.GetSafeHandle() == NULL) {
		if (m_bmpBanner.GetSafeHandle()) m_bmpBanner.DeleteObject();
		m_bmpBanner.CreateCompatibleBitmap(pDC, dw, dh);
		m_bannerCacheW = dw; m_bannerCacheH = dh;
	}
	HGDIOBJ oldBmp = ::SelectObject(m_memBanner.GetSafeHdc(), m_bmpBanner.GetSafeHandle());
	int oldMode = ::SetStretchBltMode(m_memBanner.GetSafeHdc(), COLORONCOLOR);
	::SetBrushOrgEx(m_memBanner.GetSafeHdc(), 0, 0, NULL);
	::StretchBlt(m_memBanner.GetSafeHdc(), 0, 0, dw, dh, dc.GetSafeHdc(), 0, 0, MP_SRCW, MP_SRCH, SRCCOPY);
	::SetStretchBltMode(m_memBanner.GetSafeHdc(), oldMode);
	// φ/LR は og GDI バナー側で右上予約帯に描画済み（二重描画・高域隠れ防止）

	RECT parts[32];
	const int nPart = CollectBannerClip(pDC->GetSafeHdc(), m_bannerRect, parts, 32);
	const bool fullClip = (nPart < 0) || (nPart == 1
		&& parts[0].left <= m_bannerRect.left && parts[0].top <= m_bannerRect.top
		&& parts[0].right >= m_bannerRect.right && parts[0].bottom >= m_bannerRect.bottom);

#if CCUSTOM_AERO_SUPPORT
	if (savedata.aero == 1 && CCC_IsWin11() && !fullClip && nPart > 0) {
		static CCC_ChromaBlitCache s_part;
		bool ok = s_part.Ensure(pDC->m_hDC, dw, dh) ? true : false;
		for (int i = 0; ok && i < nPart; ++i) {
			const int sx = parts[i].left - m_bannerRect.left;
			const int sy = parts[i].top - m_bannerRect.top;
			const int sw = parts[i].right - parts[i].left;
			const int sh = parts[i].bottom - parts[i].top;
			if (sw <= 0 || sh <= 0) continue;
			if (!s_part.UpdateRect(m_memBanner.GetSafeHdc(), sx, sy, sx, sy, sw, sh, RGB(0, 0, 0))
				|| !s_part.BlitAt(pDC->m_hDC, parts[i].left, parts[i].top, sw, sh, sx, sy))
				ok = false;
		}
		if (!ok) {
			CCC_BlitStretchNF(pDC->m_hDC, m_bannerRect.left, m_bannerRect.top, dw, dh,
				m_memBanner.GetSafeHdc(), 0, 0, dw, dh, RGB(0, 0, 0));
		}
	}
	else if (savedata.aero == 1 && CCC_IsWin11()) {
		// 黒透過＋非黒(メーター含む)は不透明。1回の NF Blit で完結
		CCC_BlitStretchNF(pDC->m_hDC, m_bannerRect.left, m_bannerRect.top, dw, dh,
			m_memBanner.GetSafeHdc(), 0, 0, dw, dh, RGB(0, 0, 0));
	}
	else if (CCC_AcrylicCaption(m_hWnd) && CCC_IsWin11() && !CCC_IsAeroEnabled()) {
		CCC_BlitStretchOpaque(pDC->m_hDC, m_bannerRect.left, m_bannerRect.top, dw, dh,
			m_memBanner.GetSafeHdc(), 0, 0, dw, dh);
	}
	else
#endif
	{
		::BitBlt(pDC->m_hDC, m_bannerRect.left, m_bannerRect.top, dw, dh,
			m_memBanner.GetSafeHdc(), 0, 0, SRCCOPY);
	}
	::SelectObject(m_memBanner.GetSafeHdc(), oldBmp);
}

void CMediaPlayerDlg::SyncBannerSoft3DCamFromSave()
{
	GdiSoft3D::CamFromSaved(m_bannerCam3d, savedata.mpBanner3dyaw, savedata.mpBanner3dpitch, savedata.mpBanner3dzoom);
}

void CMediaPlayerDlg::PersistBannerSoft3DCam()
{
	GdiSoft3D::CamToSaved(m_bannerCam3d, savedata.mpBanner3dyaw, savedata.mpBanner3dpitch, savedata.mpBanner3dzoom);
}

void CMediaPlayerDlg::BannerSoft3dYawCb(void* ctx, int value)
{
	auto* self = (CMediaPlayerDlg*)ctx;
	if (!self) return;
	self->m_bannerCam3d.yawDeg = (float)value / 10.f;
	GdiSoft3D::ClampCam(self->m_bannerCam3d);
	self->PersistBannerSoft3DCam();
	if (::IsWindow(self->m_hWnd)) self->Invalidate(FALSE);
}
void CMediaPlayerDlg::BannerSoft3dPitchCb(void* ctx, int value)
{
	auto* self = (CMediaPlayerDlg*)ctx;
	if (!self) return;
	self->m_bannerCam3d.pitchDeg = (float)value / 10.f;
	GdiSoft3D::ClampCam(self->m_bannerCam3d);
	self->PersistBannerSoft3DCam();
	if (::IsWindow(self->m_hWnd)) self->Invalidate(FALSE);
}
void CMediaPlayerDlg::BannerSoft3dZoomCb(void* ctx, int value)
{
	auto* self = (CMediaPlayerDlg*)ctx;
	if (!self) return;
	self->m_bannerCam3d.zoom = (float)value / 100.f;
	GdiSoft3D::ClampCam(self->m_bannerCam3d);
	self->PersistBannerSoft3DCam();
	if (::IsWindow(self->m_hWnd)) self->Invalidate(FALSE);
}

void CMediaPlayerDlg::PresentBannerSoft3D(CDC* pDC)
{
	if (!pDC || m_bannerRect.IsRectEmpty()) return;
	/* メニュー中も Soft3D を回す。出現アニメはメニュー側が重い描画を1通で切るので、
	   ここで抜けるとバナーだけが最後の GDI フレームで止まる。 */
	// アナライザ/ピアノと同様: Soft3D はバナー矩形だけ。ジャケ/情報は 2D サイドパネル。
	// （旧: 3領域を1枚に載せてバーがジャケ・情報の下に食い込み、クリップで中心帯だけ見えて壊れて見えた）
	const int sw = m_bannerRect.Width(), sh = m_bannerRect.Height();
	if (sw < 40 || sh < 24) return;

	// 毎フレ CreateCompatibleBitmap しない（2D BlitVisualizer と同じ永続面）
	if (m_memBanner.GetSafeHdc() == NULL)
		m_memBanner.CreateCompatibleDC(pDC);
	if (m_bannerCacheW != sw || m_bannerCacheH != sh || m_bmpBanner.GetSafeHandle() == NULL) {
		if (m_bmpBanner.GetSafeHandle()) m_bmpBanner.DeleteObject();
		if (!m_bmpBanner.CreateCompatibleBitmap(pDC, sw, sh)) return;
		m_bannerCacheW = sw; m_bannerCacheH = sh;
	}
	HGDIOBJ oldBmp = ::SelectObject(m_memBanner.GetSafeHdc(), m_bmpBanner.GetSafeHandle());
	m_memBanner.FillSolidRect(0, 0, sw, sh, RGB(8, 10, 16));

	{
		static DWORD s_fftMs = 0;
		const DWORD now = GetTickCount();
		if (og && plf == 1 && (now - s_fftMs) >= 33u) {
			s_fftMs = now;
			og->Speana(FALSE, TRUE);
		}
	}

	extern int speanaInst[400];
	extern int speanaLiveStereo;
	extern int speanaFftL[88];
	extern int speanaFftR[88];
	extern int speanaFftStereo;
	extern int speanaFftValid;

	float levL[64] = {}, levR[64] = {};
	const int barN = 64;
	bool stereo = false;
	bool have = false;

	// 2Dバナーと同じ speanaInst を最優先（FFT 経路だけが低域偏り／枯死しやすい）
	{
		int nz = 0;
		if (speanaLiveStereo) {
			stereo = true;
			for (int i = 0; i < barN; ++i) {
				const int src = (i * 88) / barN;
				levL[i] = (float)speanaInst[100 + src] / 96.f;
				levR[i] = (float)speanaInst[200 + src] / 96.f;
				if (levL[i] > 0.01f || levR[i] > 0.01f) ++nz;
			}
		} else {
			for (int i = 0; i < barN; ++i) {
				const int src = (i * 88) / barN;
				levL[i] = (float)speanaInst[src] / 96.f;
				if (levL[i] > 0.01f) ++nz;
			}
		}
		have = (nz > 0);
	}

	// フォールバック: Soft3D 用 FFT
	if (!have && speanaFftValid) {
		stereo = (speanaFftStereo != 0);
		int nz = 0;
		for (int i = 0; i < barN; ++i) {
			const int i0 = (i * 88) / barN;
			const int i1 = ((i + 1) * 88) / barN;
			float aL = 0.f, aR = 0.f;
			for (int k = i0; k < i1 && k < 88; ++k) {
				float vL = (float)speanaFftL[k] / 96.f;
				float vR = (float)speanaFftR[k] / 96.f;
				if (vL > aL) aL = vL;
				if (vR > aR) aR = vR;
			}
			levL[i] = (aL > 1.f) ? 1.f : aL;
			levR[i] = (aR > 1.f) ? 1.f : aR;
			if (levL[i] > 0.01f || levR[i] > 0.01f) ++nz;
		}
		have = (nz > 0);
	}

	const float boxes[1][6] = { { -1.15f, 1.15f, -0.02f, 0.72f, 0.0f, 0.95f } };
	GdiSoft3D::View v;
	GdiSoft3D::BuildView(sw, sh, m_bannerCam3d, boxes, 1, v);

	const DWORD softT0 = GetTickCount();
	if (!m_bannerSoftCtx.Create(sw, sh)) {
		::SelectObject(m_memBanner.GetSafeHdc(), oldBmp);
		return;
	}
	GdiSoft3D::Context& ctx = m_bannerSoftCtx;
	ctx.view = v;
	ctx.depthTest = true;
	ctx.depthWrite = true;
	ctx.BeginFrame(RGB(8, 10, 16));
	ctx.DrawGrid(-1.05f, 1.05f, 0.05f, 0.90f, 0.0f, 6, RGB(40, 44, 58));

	if (have) {
		// 左半分=L全帯域 / 右半分=R全帯域（同じZ。bin内交互や手前奥は使わない）
		const float z0 = 0.22f, z1 = 0.55f, maxY = 0.58f;
		const float gapFrac = (savedata.mpSpeanaStyle == 1) ? 0.08f : 0.18f;
		const COLORREF cL = RGB(80, 210, 255);
		const COLORREF cR = RGB(255, 140, 90);
		if (stereo)
			ctx.DrawStereoBarsLR(-1.0f, 1.0f, barN, levL, levR, z0, z1, maxY, gapFrac, cL, cR);
		else
			ctx.DrawStereoBarsLR(-1.0f, 1.0f, barN, levL, nullptr, z0, z1, maxY, gapFrac, cL, cL);
	}

	if (savedata.pro_corr_meter) {
		const float corr = ProAudio_CorrValue();
		const float bal = ProAudio_CorrBalance();
		ctx.DrawBox(0.92f, 1.02f, 0.30f + corr * 0.25f, 0.15f, 0.35f, RGB(100, 230, 150), 0.f);
		const float bx = 1.08f + bal * 0.06f;
		ctx.DrawBox(bx - 0.025f, bx + 0.025f, 0.12f, 0.15f, 0.35f, RGB(255, 190, 90), 0.f);
	}

	ctx.EndFrame();
	ctx.Present(m_memBanner, 0, 0);

	// CPU 描画なので面積次第で遅くなる。連続で重かったら 2D に戻す案内を出す。
	{
		const DWORD spent = GetTickCount() - softT0;
		if (spent >= 24) {
			if (++m_soft3dSlowFrames >= 30) {
				m_soft3dSlowFrames = 0;
				m_soft3dPerfHintUntil = GetTickCount() + 4000;
			}
		} else if (m_soft3dSlowFrames > 0) {
			--m_soft3dSlowFrames;
		}
	}

	// ツアー中(操作ガイドの Soft3D 章から)はバナー左上にヒントを重ねる
	{
		const DWORD now = GetTickCount();
		if (now < m_soft3dTourUntil || now < m_soft3dPerfHintUntil) {
			const int oldMode = m_memBanner.SetBkMode(TRANSPARENT);
			CFont* oldFont = m_memBanner.SelectObject(GetFont());
			if (now < m_soft3dTourUntil) {
				m_memBanner.SetTextColor(RGB(255, 236, 180));
				m_memBanner.TextOut(8, 6, LL14(
					L"ドラッグで視点、ホイールでズーム、0 で戻る",
					L"Drag to orbit, wheel to zoom, 0 to reset",
					L"Glisser = orbite, molette = zoom, 0 = reset",
					L"Trascina = orbita, rotella = zoom, 0 = reset",
					L"Arrastrar = órbita, rueda = zoom, 0 = reiniciar",
					L"드래그로 시점, 휠로 줌, 0 으로 복귀",
					L"拖动旋转视角，滚轮缩放，0 复位",
					L"اسحب للدوران، العجلة للتكبير، 0 للتصفير",
					L"Тянуть — облёт, колесо — зум, 0 — сброс",
					L"Ziehen = Orbit, Rad = Zoom, 0 = Reset",
					L"Arraste = órbita, roda = zoom, 0 = redefinir",
					L"Slepen = orbit, wiel = zoom, 0 = reset",
					L"Przeciąganie = orbita, kółko = zoom, 0 = reset",
					L"Sürükle = yörünge, teker = zoom, 0 = sıfırla"));
			}
			if (now < m_soft3dPerfHintUntil) {
				m_memBanner.SetTextColor(RGB(255, 190, 160));
				m_memBanner.TextOut(8, 6 + 18, LL14(
					L"重いときは右クリックから 2D に戻せます",
					L"Feeling heavy? Switch back to 2D from the context menu",
					L"Trop lourd ? Revenez en 2D via le menu contextuel",
					L"Troppo pesante? Torna al 2D dal menu contestuale",
					L"¿Va lento? Vuelva a 2D desde el menú contextual",
					L"무거우면 우클릭에서 2D로 돌릴 수 있습니다",
					L"若觉得卡，可从右键菜单切回 2D",
					L"ثقيل؟ عد إلى 2D من قائمة السياق",
					L"Тяжело? Вернитесь в 2D через контекстное меню",
					L"Zu zäh? Über das Kontextmenü zurück zu 2D",
					L"Pesado? Volte ao 2D pelo menu de contexto",
					L"Te zwaar? Ga terug naar 2D via het contextmenu",
					L"Za ciężko? Wróć do 2D z menu kontekstowego",
					L"Ağır mı? Bağlam menüsünden 2B'ye dönün"));
			}
			if (oldFont) m_memBanner.SelectObject(oldFont);
			m_memBanner.SetBkMode(oldMode);
		}
	}

#if CCUSTOM_AERO_SUPPORT
	if (savedata.aero == 1 && CCC_IsWin11())
		CCC_BlitStretchNF(pDC->m_hDC, m_bannerRect.left, m_bannerRect.top, sw, sh, m_memBanner.GetSafeHdc(), 0, 0, sw, sh, RGB(0, 0, 0));
	else if (CCC_AcrylicCaption(m_hWnd) && CCC_IsWin11() && !CCC_IsAeroEnabled())
		CCC_BlitStretchOpaque(pDC->m_hDC, m_bannerRect.left, m_bannerRect.top, sw, sh, m_memBanner.GetSafeHdc(), 0, 0, sw, sh);
	else
#endif
		pDC->BitBlt(m_bannerRect.left, m_bannerRect.top, sw, sh, &m_memBanner, 0, 0, SRCCOPY);

	::SelectObject(m_memBanner.GetSafeHdc(), oldBmp);
}


CString CMediaPlayerDlg::CurrentTrackTitle() const
{
	CString t = fnn;
	if (mode == -10 || mode == -9 || mode == -8 || mode == -7) {
		if (!tagfile.IsEmpty()) t = tagfile;
	}
	if ((stitle != _T("") && mode == -1) || mode == 21 || mode == -6 || mode == 33 || mode == 34 || mode == 35) t = stitle;
	// wav 等もタグのタイトルがあれば優先(無ければファイル名のまま)
	if (mode == 999 && !stitle.IsEmpty()) t = stitle;
	return t;
}

void CMediaPlayerDlg::InvalidateSidePanels()
{
	if (!::IsWindow(GetSafeHwnd())) return;
	extern ULONGLONG g_xfJacketStableUntil;
	const bool holdJak = (g_xfJacketStableUntil != 0 && GetTickCount64() < g_xfJacketStableUntil);
	if (!holdJak && !m_jacketRect.IsRectEmpty())
		InvalidateRect(&m_jacketRect, FALSE);
	if (!m_infoPanelRect.IsRectEmpty()) InvalidateRect(&m_infoPanelRect, FALSE);
}

// m_tip チェックボックスの状態を m_list のツールチップ設定に反映。
// ON : 行詳細ツールチップ(CListCtrlA)のみ。ダイアログ側バルーンは外す。
// OFF: 行詳細を止め、「ダブルクリックで再生…」バルーンを出す。
void CMediaPlayerDlg::ApplyListTooltipState()
{
	if (!::IsWindow(m_list.GetSafeHwnd())) return;
	const bool on = (m_tip.GetCheck() != 0);
	m_list.EnableToolTips(on ? TRUE : FALSE);
	DWORD exStyle = m_list.GetExtendedStyle();
	if (on)
		exStyle &= ~LVS_EX_INFOTIP;   // カスタムツールチップ使用中はシステム infotip を無効
	else
		exStyle |= LVS_EX_INFOTIP;
	m_list.SetExtendedStyle(exStyle);

	if (m_tooltip.GetSafeHwnd()) {
		const CString balloon = LL14(
			L"ダブルクリックで再生。ファイルをドロップして追加できます。",
			L"Double-click to play. Drop files to add.",
			L"Double-clic pour lire. Glissez des fichiers.",
			L"Doppio clic per riprodurre. Trascina file.",
			L"Doble clic para reproducir. Suelta archivos.",
			L"더블 클릭으로 재생. 파일을 드롭해 추가.",
			L"双击播放。拖入文件添加。",
			L"انقر مزدوجاً للتشغيل. أفلت الملفات.",
			L"Двойной клик — воспроизведение. Перетащите файлы.",
			L"Doppelklick zum Abspielen. Dateien ablegen.",
			L"Clique duplo para tocar. Solte arquivos.",
			L"Dubbelklik om af te spelen. Sleep bestanden.",
			L"Kliknij dwukrotnie. Upuść pliki.",
			L"Çift tıkla çal. Dosya bırak.");
		// いったん外してから、OFF のときだけ付け直す(ON 時の二重表示防止)
		m_tooltip.DelTool(&m_list);
		if (!on)
			m_tooltip.AddTool(&m_list, balloon);
	}
}

// WM_MP_INFO_SCROLL ハンドラ。TheadLoop から vblank で PostMessage される。
// 1px/tick（60px/s）。バナーと同じ位相。
// m_iscActive が true なら右曲情報パネルを無効化 → DrawSidePanels がスクロールを1段進めて
// 再び true にセットする(→次 tick でまた無効化)。スクロール不要なら m_iscActive は
// false のままで再描画は発生しない。
LRESULT CMediaPlayerDlg::OnInfoScrollTick(WPARAM, LPARAM)
{
	// posted は描画完了まで保持。先に降ろすと TheadLoop が連投する。
	// ピアノ/アナライザが開いていると Invalidate だけの WM_PAINT は後回しになるため、
	// 情報パネルだけ UPDATENOW でこのターンに描画してスクロールを守る。
	if (m_iscActive && !m_infoPanelRect.IsRectEmpty()) {
		m_iscActive = false;
		RedrawWindow(&m_infoPanelRect, NULL,
			RDW_INVALIDATE | RDW_UPDATENOW | RDW_NOERASE | RDW_NOCHILDREN);
	}
	// DrawSidePanels が走らなくても次の vblank で再ポストできるように必ず解放する。
	InterlockedExchange(&m_iscScrollPosted, 0);
	return 0;
}

// 非アクティブ化でアクリル背景が落ちる対策。
// mp はタスクバー表示のためトップレベル化(オーナー解除)されており、
// EQ/簡易ピアノロール等の og 所有ウィンドウと違い、非アクティブ時に DWM の
// アクリルバックドロップが維持されない。活性が変わるたびに backdrop 属性と
// フレーム拡張を再適用して、非アクティブでもアクリルを保つ。
BOOL CMediaPlayerDlg::OnNcActivate(BOOL bActive)
{
	BOOL r = CCustomBlurDialogExBase::OnNcActivate(bActive);
#if CCUSTOM_AERO_SUPPORT
	if (savedata.aero == 1 && CCC_IsWin11())
		CCC_RefreshDwmBlur(m_hWnd);   // backdrop=acrylic + フレーム拡張を再適用
#endif
	return r;
}

void CMediaPlayerDlg::OnSysCommand(UINT nID, LPARAM lParam)
{
	if ((nID & 0xFFF0) == IDM_ABOUTBOX)
	{
		ShowOggAboutDialog(this);
		return;
	}
	if ((nID & 0xFFF0) == SC_CLOSE)
	{
		OnClose();
		return;
	}
	CCustomBlurDialogExBase::OnSysCommand(nID, lParam);
}

void CMediaPlayerDlg::ResetInfoScroll()
{
	for (int i = 0; i < kInfoRows; i++) {
		m_isc[i] = 0; m_iscW[i] = 0;
		if (m_iscRowDC[i].GetSafeHdc()) {
			if (m_iscRowOldBmp[i]) m_iscRowDC[i].SelectObject(m_iscRowOldBmp[i]);
			m_iscRowDC[i].DeleteDC();
		}
		m_iscRowBmp[i].DeleteObject();
		m_iscRowOldBmp[i] = nullptr;
		m_iscRowCacheW[i] = m_iscRowCacheH[i] = 0;
		m_iscRowCacheText[i].Empty();
		m_iscRowSrcText[i].Empty();
		m_iscRowCacheTw[i] = 0;
		m_iscRowCacheFont[i] = nullptr;
		m_iscRowCacheFits[i] = -1;
	}
	m_infoStaticReady = false;
	m_infoStaticSig.Empty();
#if CCUSTOM_AERO_SUPPORT
	m_infoChromaReady = false;
#endif
	m_iscActive = false;
	InterlockedExchange(&m_iscScrollPosted, 0);
}

//
// 1行のテキストをスクロール対応で mem DC へ描画する。
//
// 収まる場合: DrawText で静止描画して false を返す(スクロール不要)。
// はみ出す場合: 「テキスト + セパレータ」2連続のワイド DC を行キャッシュし、
// m_isc[rowIdx] オフセットで可視幅(tw)分だけ BitBlt する。
//
// （旧実装は毎フレーム CreateCompatibleBitmap/CreatePen → 長時間で GDI が死ぬ）
// rowIdx: m_isc/m_iscW のインデックス(0=タイトル行, 1〜5=サブ行)
static volatile LONG s_infoMarqueeReset = 0;

static void ResetInfoMarqueeClock()
{
	InterlockedExchange(&s_infoMarqueeReset, 1);
}

static int InfoMarqueeScreenStep()
{
	static LARGE_INTEGER s_last = {};
	static double s_acc = 0.0;
	static LARGE_INTEGER s_freq = {};
	static double s_winStart = 0.0;
	static int s_winPx = 0;
	if (s_freq.QuadPart < 1)
		QueryPerformanceFrequency(&s_freq);
	LARGE_INTEGER now = {};
	QueryPerformanceCounter(&now);
	if (InterlockedExchange(&s_infoMarqueeReset, 0) != 0) {
		s_last = now;
		s_acc = 0.0;
		s_winStart = 0.0;
		s_winPx = 0;
		return 0;
	}
	if (s_last.QuadPart == 0 || s_freq.QuadPart < 1) {
		s_last = now;
		return 0;
	}
	double dt = (double)(now.QuadPart - s_last.QuadPart) / (double)s_freq.QuadPart;
	s_last = now;
	if (dt < 0.0) dt = 0.0;
	if (dt > 0.12) {
		s_acc = 0.0;
		return 0;
	}
	s_acc += dt * 60.0;
	int n = (int)s_acc;
	if (n < 0) n = 0;
	if (n > 2) {
		n = 2;
		s_acc = 0.0;
	}
	else {
		s_acc -= n;
	}
	const double t = (double)now.QuadPart / (double)s_freq.QuadPart;
	if (s_winStart <= 0.0 || (t - s_winStart) >= 1.0) {
		s_winStart = t;
		s_winPx = 0;
	}
	if (s_winPx >= 90)
		return 0;
	s_winPx += n;
	return n;
}

bool CMediaPlayerDlg::DrawInfoScrollRow(CDC& mem, int tx, int y, int tw, int lineH,
	const CString& text, COLORREF clr, int rowIdx, COLORREF kBg, CFont* font, int scrollPx)
{
	if (text.IsEmpty() || tw <= 0 || lineH <= 0) return false;
	if (rowIdx < 0 || rowIdx >= kInfoRows) return false;

	const bool metaSame =
		m_iscRowCacheFits[rowIdx] >= 0
		&& m_iscRowCacheTw[rowIdx] == tw
		&& m_iscRowCacheH[rowIdx] == lineH
		&& m_iscRowCacheClr[rowIdx] == clr
		&& m_iscRowCacheBg[rowIdx] == kBg
		&& m_iscRowCacheFont[rowIdx] == font
		&& m_iscRowSrcText[rowIdx] == text;

	if (metaSame && m_iscRowCacheFits[rowIdx] == 1) {
		m_isc[rowIdx] = 0;
		m_iscW[rowIdx] = 0;
		CFont* oldFont = mem.SelectObject(font);
		mem.SetTextColor(clr);
		CRect rr(tx, y, tx + tw, y + lineH);
		mem.DrawText(text, &rr, DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
		mem.SelectObject(oldFont);
		return false;
	}

	if (metaSame && m_iscRowCacheFits[rowIdx] == 0
		&& m_iscRowDC[rowIdx].GetSafeHdc() && m_iscW[rowIdx] > tw) {
		const int fullW = m_iscW[rowIdx];
		int off = m_isc[rowIdx] % fullW;
		if (off < 0) off = 0;
		mem.BitBlt(tx, y, tw, lineH, &m_iscRowDC[rowIdx], off, 0, SRCCOPY);
		m_isc[rowIdx] += (scrollPx > 0) ? scrollPx : 0;
		if (m_isc[rowIdx] >= fullW) m_isc[rowIdx] -= fullW;
		return true;
	}

	CFont* oldFont = mem.SelectObject(font);
	CSize szText = mem.GetTextExtent(text);
	mem.SelectObject(oldFont);

	if (szText.cx <= tw) {
		m_isc[rowIdx]  = 0;
		m_iscW[rowIdx] = 0;
		m_iscRowSrcText[rowIdx] = text;
		m_iscRowCacheTw[rowIdx] = tw;
		m_iscRowCacheH[rowIdx] = lineH;
		m_iscRowCacheClr[rowIdx] = clr;
		m_iscRowCacheBg[rowIdx] = kBg;
		m_iscRowCacheFont[rowIdx] = font;
		m_iscRowCacheFits[rowIdx] = 1;
		mem.SelectObject(font);
		mem.SetTextColor(clr);
		CRect rr(tx, y, tx + tw, y + lineH);
		mem.DrawText(text, &rr, DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
		mem.SelectObject(oldFont);
		return false;
	}

	const CString kSep = _T("　　 ");
	CString scrollText = text + kSep;
	mem.SelectObject(font);
	CSize szFull = mem.GetTextExtent(scrollText);
	mem.SelectObject(oldFont);

	if (szFull.cx <= 0) return false;
	m_iscW[rowIdx] = szFull.cx;

	const int wideW = szFull.cx * 2 + 4;
	const bool needRebuild =
		!m_iscRowDC[rowIdx].GetSafeHdc()
		|| m_iscRowCacheW[rowIdx] != wideW
		|| m_iscRowCacheH[rowIdx] != lineH
		|| m_iscRowCacheClr[rowIdx] != clr
		|| m_iscRowCacheBg[rowIdx] != kBg
		|| m_iscRowCacheText[rowIdx] != scrollText;

	if (needRebuild) {
		if (m_iscRowDC[rowIdx].GetSafeHdc()) {
			if (m_iscRowOldBmp[rowIdx]) m_iscRowDC[rowIdx].SelectObject(m_iscRowOldBmp[rowIdx]);
			m_iscRowDC[rowIdx].DeleteDC();
		}
		m_iscRowBmp[rowIdx].DeleteObject();
		m_iscRowOldBmp[rowIdx] = nullptr;
		m_iscRowCacheW[rowIdx] = m_iscRowCacheH[rowIdx] = 0;

		if (!m_iscRowDC[rowIdx].CreateCompatibleDC(&mem))
			return false;
		if (!m_iscRowBmp[rowIdx].CreateCompatibleBitmap(&mem, wideW, lineH)) {
			m_iscRowDC[rowIdx].DeleteDC();
			return false;
		}
		m_iscRowOldBmp[rowIdx] = m_iscRowDC[rowIdx].SelectObject(&m_iscRowBmp[rowIdx]);
		CDC& wdc = m_iscRowDC[rowIdx];
		wdc.FillSolidRect(0, 0, wideW, lineH, kBg);
		wdc.SetBkMode(TRANSPARENT);
		wdc.SetTextColor(clr);

		CFont* wf = wdc.SelectObject(font);
		CRect wr1(0, 0, szFull.cx + 4, lineH);
		wdc.DrawText(scrollText, &wr1, DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
		CRect wr2(szFull.cx, 0, szFull.cx * 2 + 4, lineH);
		wdc.DrawText(scrollText, &wr2, DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);

		CSize szTextOnly = wdc.GetTextExtent(text);
		int sx = szTextOnly.cx;
		int sw = szFull.cx - szTextOnly.cx;
		if (sw > 8) {
			int cy = lineH / 2;
			int dr = max(2, lineH / 10);
			HDC hdc = wdc.GetSafeHdc();
			HGDIOBJ oldPen = ::SelectObject(hdc, ::GetStockObject(NULL_PEN));
			HGDIOBJ oldBrush = ::SelectObject(hdc, ::GetStockObject(DC_BRUSH));
			::SetDCBrushColor(hdc, clr);

			int lx = sx + sw / 3;
			wdc.Ellipse(lx - dr, cy - dr, lx + dr, cy + dr);
			int rx = sx + sw * 2 / 3;
			wdc.Ellipse(rx - dr, cy - dr, rx + dr, cy + dr);
			int mx = sx + sw / 2;
			int mr = max(2, lineH / 8);
			POINT diaPts[4] = { {mx, cy - mr}, {mx + mr, cy}, {mx, cy + mr}, {mx - mr, cy} };
			wdc.Polygon(diaPts, 4);

			::SelectObject(hdc, ::GetStockObject(DC_PEN));
			::SetDCPenColor(hdc, clr);
			::SelectObject(hdc, ::GetStockObject(NULL_BRUSH));
			wdc.MoveTo(sx + 2, cy); wdc.LineTo(lx - dr - 1, cy);
			wdc.MoveTo(rx + dr + 1, cy); wdc.LineTo(sx + sw - 2, cy);

			int sx2 = sx + szFull.cx;
			int lx2 = sx2 + sw / 3, rx2 = sx2 + sw * 2 / 3, mx2 = sx2 + sw / 2;
			::SelectObject(hdc, ::GetStockObject(NULL_PEN));
			::SelectObject(hdc, ::GetStockObject(DC_BRUSH));
			::SetDCBrushColor(hdc, clr);
			wdc.Ellipse(lx2 - dr, cy - dr, lx2 + dr, cy + dr);
			wdc.Ellipse(rx2 - dr, cy - dr, rx2 + dr, cy + dr);
			POINT diaPts2[4] = { {mx2, cy - mr}, {mx2 + mr, cy}, {mx2, cy + mr}, {mx2 - mr, cy} };
			wdc.Polygon(diaPts2, 4);
			::SelectObject(hdc, ::GetStockObject(DC_PEN));
			::SetDCPenColor(hdc, clr);
			::SelectObject(hdc, ::GetStockObject(NULL_BRUSH));
			wdc.MoveTo(sx2 + 2, cy); wdc.LineTo(lx2 - dr - 1, cy);
			wdc.MoveTo(rx2 + dr + 1, cy); wdc.LineTo(sx2 + sw - 2, cy);

			::SelectObject(hdc, oldBrush);
			::SelectObject(hdc, oldPen);
		}
		wdc.SelectObject(wf);

		m_iscRowCacheW[rowIdx] = wideW;
		m_iscRowCacheH[rowIdx] = lineH;
		m_iscRowCacheClr[rowIdx] = clr;
		m_iscRowCacheBg[rowIdx] = kBg;
		m_iscRowCacheText[rowIdx] = scrollText;
	}
	m_iscRowSrcText[rowIdx] = text;
	m_iscRowCacheTw[rowIdx] = tw;
	m_iscRowCacheFont[rowIdx] = font;
	m_iscRowCacheFits[rowIdx] = 0;

	CDC& wdc = m_iscRowDC[rowIdx];
	if (!wdc.GetSafeHdc()) return false;

	int off = m_isc[rowIdx] % szFull.cx;
	if (off < 0) off = 0;

	mem.BitBlt(tx, y, tw, lineH, &wdc, off, 0, SRCCOPY);

	m_isc[rowIdx] += (scrollPx > 0) ? scrollPx : 0;
	if (m_isc[rowIdx] >= szFull.cx) m_isc[rowIdx] -= szFull.cx;

	return true;
}

// ジャケット無し下地。純黒(=アクリルのクロマキー)は使わない。
static COLORREF MpJakSafe(COLORREF c)
{
	int r = GetRValue(c), g = GetGValue(c), b = GetBValue(c);
	if (r < 1 && g < 1 && b < 1) return RGB(8, 8, 12);
	return c;
}
static COLORREF MpJakLerp(COLORREF a, COLORREF b, int t)
{
	if (t < 0) t = 0; if (t > 256) t = 256;
	const int r = (GetRValue(a) * (256 - t) + GetRValue(b) * t) / 256;
	const int g = (GetGValue(a) * (256 - t) + GetGValue(b) * t) / 256;
	const int bl = (GetBValue(a) * (256 - t) + GetBValue(b) * t) / 256;
	return MpJakSafe(RGB(r, g, bl));
}
static COLORREF MpJakField(const CCC_UiThemePal& th)
{
	/* bg0 が沈むテーマでもプレースホルダは地色が見える明るさ。喪服黒にしない */
	const COLORREF a = MpJakSafe(th.bg0);
	const COLORREF b = MpJakSafe(th.bg1);
	const int y = CCC_Luma(a);
	const int t = (y < 48) ? 200 : (y < 88) ? 130 : 72;
	COLORREF f = MpJakLerp(a, b, t);
	if (CCC_Luma(f) < 40)
		f = MpJakLerp(f, MpJakSafe(th.ribbon1), 90);
	return f;
}
static float MpJakPulse()
{
	extern int speanaInst[400];
	int s = 0;
	for (int i = 0; i < 16; ++i) s += speanaInst[i];
	float p = (float)s / (16.f * 96.f);
	if (p < 0.f) p = 0.f;
	if (p > 1.f) p = 1.f;
	return p;
}

static void MpJakThemeScene(GdiSoft3D::Context& ctx, int id, const CCC_UiThemePal& th, float t, float pulse)
{
	const COLORREF c0 = MpJakSafe(th.bg0);
	const COLORREF c1 = MpJakSafe(th.bg1);
	const COLORREF acc = MpJakSafe(th.accent);
	const COLORREF ac2 = MpJakSafe(th.accent2);
	const COLORREF rib = MpJakSafe(th.ribbon0);
	const COLORREF rib1 = MpJakSafe(th.ribbon1);
	const COLORREF sep = MpJakSafe(th.sep);
	const COLORREF face = MpJakSafe(th.face);
	const COLORREF hot = MpJakSafe(th.hotTop);
	const COLORREF ink = MpJakSafe(th.text);
	const float bob = 0.05f * sinf(t * 1.15f) + 0.07f * pulse;
	const float orb = t * 0.72f;
	ctx.DrawGrid(-1.15f, 1.15f, 0.02f, 1.10f, 0.0f, 6, MpJakLerp(c1, sep, 110));
	ctx.DrawMirrorFloor(-1.10f, 1.10f, 0.04f, 1.08f, MpJakLerp(c1, rib1, 90), 0.32f);

	switch (id) {
	case CCC_UI_THEME_CUTE: {
		ctx.postGlow = true;
		ctx.DrawTorus(0.05f * cosf(orb), 0.34f + bob, 0.52f, 0.34f + 0.04f * pulse, 0.07f, acc, 12, 8);
		ctx.DrawSphere(-0.62f + 0.08f * cosf(t * 1.3f), 0.42f + bob, 0.40f, 0.16f, ac2, 8, 6);
		ctx.DrawSphere(0.68f + 0.07f * sinf(t * 1.1f), 0.38f, 0.48f, 0.14f, rib, 8, 6);
		ctx.DrawSphere(0.10f, 0.22f + 0.06f * sinf(t * 1.7f), 0.72f, 0.11f, face, 8, 6);
		break;
	}
	case CCC_UI_THEME_COOL: {
		/* メンズ: 見える紺＋象牙＋金＋ワイン。黒にも秋色にもしない */
		ctx.DrawBox(-1.12f, 1.12f, 0.58f, 0.82f, 1.12f, c1, 0.f);
		ctx.DrawBox(-0.62f, 0.62f, 0.46f, 0.16f, 0.58f, ink, 0.f);
		ctx.DrawTorus(0.02f, 0.40f + bob, 0.42f, 0.30f, 0.07f, ac2, 12, 8);
		ctx.DrawBox(-0.11f, 0.11f, 0.70f + pulse * 0.14f, 0.30f, 0.52f, acc, 0.f);
		ctx.DrawBox(0.70f, 1.05f, 0.28f, 0.20f, 0.48f, hot, 0.f);
		break;
	}
	case CCC_UI_THEME_DRAMATIC: {
		ctx.DrawNeonBox(-0.28f, 0.28f, 0.72f + bob, 0.30f, 0.70f, acc, 0.f);
		ctx.DrawBox(-0.70f, -0.22f, 0.40f, 0.18f, 0.55f, ac2, 0.f);
		ctx.DrawBox(0.22f, 0.70f, 0.40f, 0.18f, 0.55f, ac2, 0.f);
		ctx.DrawTorus(0.f, 0.22f, 0.48f, 0.22f, 0.05f, rib1, 10, 7);
		break;
	}
	case CCC_UI_THEME_NEON: {
		ctx.postGlow = true;
		ctx.DrawNeonBox(-0.85f + 0.12f * cosf(orb),  -0.25f + 0.12f * cosf(orb),
			0.55f + bob, 0.20f, 0.58f, acc, 0.f);
		ctx.DrawNeonBox(0.22f + 0.10f * sinf(orb), 0.88f + 0.10f * sinf(orb),
			0.48f, 0.22f, 0.62f, ac2, 0.f);
		ctx.DrawTorus(0.02f, 0.32f + pulse * 0.12f, 0.50f, 0.28f, 0.06f, rib1, 12, 8);
		break;
	}
	case CCC_UI_THEME_INK: {
		ctx.fillMode = GdiSoft3D::FillWire;
		ctx.DrawBox(-0.70f, 0.70f, 0.55f, 0.18f, 0.85f, acc, 0.f);
		ctx.fillMode = GdiSoft3D::FillSolid;
		ctx.DrawTorus(0.05f * sinf(t * 0.6f), 0.36f, 0.48f, 0.32f, 0.05f, ink, 14, 8);
		ctx.DrawBox(-1.05f, 1.05f, 0.10f, 0.10f, 0.90f, face, 0.f);
		break;
	}
	case CCC_UI_THEME_FOREST: {
		ctx.DrawBox(-0.12f, 0.12f, 0.38f, 0.40f, 0.62f, MpJakLerp(c0, rib, 160), 0.f);
		ctx.DrawSphere(-0.55f, 0.48f + bob, 0.42f, 0.22f, acc, 8, 6);
		ctx.DrawSphere(0.58f, 0.44f, 0.50f, 0.20f, ac2, 8, 6);
		ctx.DrawSphere(0.05f, 0.58f + 0.05f * pulse, 0.38f, 0.26f, rib1, 8, 6);
		break;
	}
	case CCC_UI_THEME_CANDY: {
		ctx.postGlow = true;
		ctx.postSaturate = true;
		ctx.postSatAmount = 1.18f;
		const float bx = 0.55f * cosf(orb);
		ctx.DrawBox(bx - 0.28f, bx + 0.28f, 0.42f + bob, 0.22f, 0.58f, acc, 0.f);
		ctx.DrawBox(-bx - 0.22f, -bx + 0.22f, 0.30f, 0.40f, 0.72f, ac2, 0.f);
		ctx.DrawSphere(0.05f, 0.22f + pulse * 0.16f, 0.48f, 0.14f, face, 8, 6);
		break;
	}
	case CCC_UI_THEME_STEEL: {
		ctx.DrawBox(-0.95f, 0.95f, 0.22f, 0.12f, 0.88f, face, 0.f);
		ctx.DrawTorus(0.f, 0.38f + bob * 0.5f, 0.48f, 0.36f, 0.08f, acc, 14, 8);
		ctx.DrawBox(-0.18f, 0.18f, 0.22f, 0.70f, 0.92f, ac2, 0.f);
		ctx.DrawBox(-1.05f, -0.55f, 0.40f, 0.20f, 0.50f, c1, 0.f);
		break;
	}
	case CCC_UI_THEME_GAL: {
		ctx.postGlow = true;
		ctx.postSaturate = true;
		for (int i = 0; i < 6; ++i) {
			const float a = orb * 1.4f + i * 1.047f;
			ctx.DrawSphere(0.62f * cosf(a), 0.28f + 0.16f * sinf(t * 1.8f + i), 0.40f + 0.28f * sinf(a),
				0.08f + 0.03f * pulse, (i & 1) ? acc : ac2, 7, 5);
		}
		break;
	}
	case CCC_UI_THEME_ULTRA: {
		/* 超メンズ: 深い紺に金を厚く。黒金の喪服にしない */
		ctx.DrawBox(-1.12f, 1.12f, 0.16f, 0.10f, 1.05f, c1, 0.f);
		ctx.DrawNeonBox(-0.72f, 0.72f, 0.22f, 0.18f, 0.70f, acc, 0.f);
		ctx.DrawTorus(0.f, 0.40f + bob * 0.4f, 0.48f, 0.36f, 0.07f, acc, 14, 8);
		ctx.DrawBox(-0.08f, 0.08f, 0.62f + pulse * 0.10f, 0.78f, 0.98f, ac2, 0.f);
		ctx.DrawBox(0.78f, 1.08f, 0.34f, 0.22f, 0.50f, rib1, 0.f);
		break;
	}
	case CCC_UI_THEME_SPRING: {
		ctx.DrawSphere(-0.55f + 0.06f * cosf(t), 0.40f + bob, 0.42f, 0.14f, acc, 8, 6);
		ctx.DrawSphere(0.58f, 0.36f, 0.52f, 0.13f, rib, 8, 6);
		ctx.DrawSphere(0.02f, 0.52f + 0.05f * sinf(t * 1.4f), 0.38f, 0.16f, ac2, 8, 6);
		ctx.DrawBox(-0.10f, 0.10f, 0.28f, 0.44f, 0.60f, rib1, 0.f);
		break;
	}
	case CCC_UI_THEME_SUMMER: {
		ctx.DrawSphere(0.08f * sinf(t * 0.4f), 0.62f + 0.04f * pulse, 0.42f, 0.28f, acc, 10, 7);
		ctx.DrawBox(-1.05f, 1.05f, 0.12f, 0.08f, 0.95f, ac2, 0.f);
		ctx.DrawTorus(0.55f * cosf(orb * 0.6f), 0.22f, 0.62f, 0.18f, 0.04f, rib1, 10, 6);
		break;
	}
	case CCC_UI_THEME_AUTUMN: {
		ctx.DrawBox(-0.70f + 0.08f * sinf(t),  -0.28f + 0.08f * sinf(t),
			0.22f + 0.18f * fabsf(sinf(t * 0.9f)), 0.22f, 0.50f, acc, 0.f);
		ctx.DrawBox(0.18f, 0.62f, 0.18f + 0.20f * fabsf(sinf(t * 0.9f + 1.2f)), 0.30f, 0.62f, ac2, 0.f);
		ctx.DrawBox(-0.18f, 0.16f, 0.16f + 0.16f * fabsf(sinf(t * 0.7f + 2.1f)), 0.55f, 0.82f, rib1, 0.f);
		break;
	}
	case CCC_UI_THEME_WINTER: {
		for (int i = 0; i < 7; ++i) {
			float fy = 0.85f - fmodf(t * 0.35f + i * 0.13f, 0.95f);
			ctx.DrawSphere(-0.85f + i * 0.26f, fy, 0.28f + 0.08f * sinf(t + i), 0.055f, face, 6, 5);
		}
		ctx.DrawBox(-1.05f, 1.05f, 0.10f, 0.10f, 0.90f, c1, 0.f);
		break;
	}
	case CCC_UI_THEME_DUSK: {
		ctx.postGlow = true;
		ctx.DrawSphere(-0.15f, 0.22f + 0.04f * sinf(t * 0.5f), 0.70f, 0.22f, acc, 9, 6);
		ctx.DrawBox(-0.95f, -0.45f, 0.32f, 0.18f, 0.48f, c1, 0.f);
		ctx.DrawBox(-0.28f, 0.12f, 0.44f, 0.22f, 0.50f, rib, 0.f);
		ctx.DrawBox(0.28f, 0.85f, 0.28f, 0.16f, 0.52f, ac2, 0.f);
		break;
	}
	case CCC_UI_THEME_DAWN: {
		ctx.postGlow = true;
		const float rise = 0.22f + 0.28f * (0.5f + 0.5f * sinf(t * 0.45f));
		ctx.DrawSphere(0.05f, rise, 0.48f, 0.24f, acc, 10, 7);
		ctx.DrawBox(-1.05f, 1.05f, 0.12f, 0.10f, 0.90f, ac2, 0.f);
		break;
	}
	case CCC_UI_THEME_RAIN: {
		for (int i = 0; i < 11; ++i) {
			const float x = -1.0f + i * 0.19f + 0.03f * sinf(t * 1.4f + i);
			const float y0 = 0.88f - fmodf(t * 1.15f + i * 0.11f, 1.05f);
			ctx.DrawLine(x, y0, 0.28f, x - 0.02f, y0 - 0.20f, 0.52f, ac2);
		}
		ctx.DrawBox(-1.05f, 1.05f, 0.10f, 0.12f, 0.88f, c1, 0.f);
		break;
	}
	case CCC_UI_THEME_SEA: {
		float wave[32];
		for (int i = 0; i < 32; ++i)
			wave[i] = sinf(t * 2.1f + i * 0.38f) * (0.55f + 0.45f * pulse);
		ctx.DrawWaveRibbon(-1.10f, 1.10f, 0.42f, 0.28f, 0.20f, wave, 32, acc, 0.025f);
		ctx.DrawWaveRibbon(-1.10f, 1.10f, 0.58f, 0.22f, 0.14f, wave, 32, ac2, 0.018f);
		ctx.DrawTorus(0.55f * cosf(orb * 0.5f), 0.18f, 0.55f, 0.16f, 0.04f, rib1, 10, 6);
		break;
	}
	case CCC_UI_THEME_MOON: {
		ctx.DrawSphere(0.08f, 0.46f + bob * 0.4f, 0.46f, 0.32f, acc, 10, 7);
		ctx.DrawSphere(-0.72f, 0.62f, 0.32f, 0.06f, ink, 6, 5);
		ctx.DrawSphere(0.78f, 0.28f, 0.62f, 0.05f, ac2, 6, 5);
		ctx.DrawSphere(0.42f, 0.70f, 0.30f, 0.04f, rib1, 6, 5);
		ctx.DrawBox(-1.05f, 1.05f, 0.10f, 0.12f, 0.90f, c1, 0.f);
		break;
	}
	case CCC_UI_THEME_AMBER: {
		ctx.DrawBox(-0.72f, 0.72f, 0.42f, 0.22f, 0.78f, MpJakLerp(c1, acc, 80), 0.f);
		ctx.DrawSphere(-0.22f, 0.28f + bob, 0.48f, 0.12f, acc, 8, 6);
		ctx.DrawSphere(0.28f, 0.24f, 0.55f, 0.10f, ac2, 8, 6);
		ctx.DrawTorus(0.f, 0.18f, 0.46f, 0.22f, 0.04f, rib1, 10, 6);
		break;
	}
	case CCC_UI_THEME_WISTERIA: {
		for (int i = 0; i < 5; ++i) {
			const float x = -0.70f + i * 0.35f + 0.05f * sinf(t * 1.1f + i);
			const float hang = 0.62f - 0.08f * i + 0.04f * sinf(t * 1.3f + i * 0.7f);
			ctx.DrawSphere(x, hang, 0.40f + 0.06f * i, 0.09f, (i & 1) ? acc : ac2, 7, 5);
			ctx.DrawSphere(x, hang - 0.16f, 0.42f, 0.07f, rib1, 6, 5);
		}
		break;
	}
	case CCC_UI_THEME_RETRO: {
		ctx.DrawBox(-0.85f, 0.85f, 0.18f, 0.16f, 0.82f, face, 0.f);
		ctx.DrawTorus(0.f, 0.36f + bob, 0.48f, 0.32f, 0.08f, acc, 12, 8);
		ctx.DrawNeonBox(-0.55f, 0.55f, 0.14f, 0.70f, 0.92f, ac2, 0.f);
		break;
	}
	case CCC_UI_THEME_PURE_F: {
		ctx.DrawSphere(0.f, 0.42f + bob, 0.46f, 0.12f, face, 8, 6);
		ctx.DrawSphere(-0.22f, 0.52f, 0.40f, 0.14f, acc, 8, 6);
		ctx.DrawSphere(0.22f, 0.52f, 0.40f, 0.14f, acc, 8, 6);
		ctx.DrawSphere(0.f, 0.66f, 0.36f, 0.13f, ac2, 8, 6);
		ctx.DrawSphere(-0.18f, 0.30f, 0.50f, 0.12f, rib1, 8, 6);
		ctx.DrawSphere(0.18f, 0.30f, 0.50f, 0.12f, rib1, 8, 6);
		ctx.DrawBox(-0.04f, 0.04f, 0.22f, 0.42f, 0.58f, rib, 0.f);
		break;
	}
	case CCC_UI_THEME_PURE_M: {
		ctx.DrawBox(-1.05f, 1.05f, 0.18f, 0.12f, 0.90f, c1, 0.f);
		ctx.DrawBox(-0.55f, 0.55f, 0.62f, 0.22f, 0.55f, face, 0.f);
		ctx.DrawBox(-0.08f, 0.08f, 0.58f, 0.28f, 0.48f, acc, 0.f);
		ctx.DrawTorus(0.f, 0.28f, 0.50f, 0.18f, 0.03f, ac2, 12, 6);
		break;
	}
	case CCC_UI_THEME_BREAK_F: {
		ctx.postGlow = true;
		const float sh = 0.16f * sinf(t * 7.5f);
		ctx.DrawNeonBox(-0.70f + sh, -0.10f + sh, 0.55f, 0.20f, 0.58f, acc, 0.f);
		ctx.DrawNeonBox(0.05f - sh, 0.72f, 0.28f, 0.30f, 0.70f, ac2, 0.f);
		ctx.DrawBox(-0.20f, 0.35f + sh, 0.18f, 0.55f, 0.82f, rib1, 0.f);
		ctx.DrawSphere(0.40f * cosf(t * 3.2f), 0.48f + bob, 0.42f, 0.10f, face, 7, 5);
		break;
	}
	case CCC_UI_THEME_BREAK_M: {
		ctx.postGlow = true;
		const float sh = 0.18f * sinf(t * 6.2f);
		ctx.DrawBox(-0.90f, -0.15f + sh, 0.48f, 0.18f, 0.55f, acc, 0.f);
		ctx.DrawBox(0.05f - sh, 0.85f, 0.22f, 0.28f, 0.62f, ac2, 0.f);
		ctx.DrawBox(-0.30f + sh, 0.25f, 0.12f, 0.60f, 0.88f, rib, 0.f);
		ctx.DrawTorus(sh, 0.36f, 0.46f, 0.20f, 0.04f, face, 8, 5);
		break;
	}
	case CCC_UI_THEME_GOTH_F: {
		ctx.DrawTorus(0.f, 0.40f + bob, 0.48f, 0.34f, 0.05f, acc, 14, 8);
		ctx.DrawTorus(0.f, 0.40f, 0.48f, 0.20f, 0.03f, ac2, 12, 6);
		ctx.DrawSphere(0.f, 0.40f, 0.55f, 0.08f, rib1, 8, 6);
		ctx.DrawBox(-1.05f, 1.05f, 0.12f, 0.10f, 0.90f, c1, 0.f);
		break;
	}
	case CCC_UI_THEME_GOTH_M: {
		ctx.DrawBox(-0.55f, 0.55f, 0.70f, 0.22f, 0.70f, face, 0.f);
		ctx.DrawBox(-0.12f, 0.12f, 0.62f, 0.30f, 0.55f, acc, 0.f);
		ctx.DrawBox(-0.85f, -0.40f, 0.36f, 0.18f, 0.48f, ac2, 0.f);
		ctx.DrawBox(0.40f, 0.85f, 0.36f, 0.18f, 0.48f, ac2, 0.f);
		ctx.DrawTorus(0.f, 0.22f, 0.50f, 0.16f, 0.03f, rib1, 10, 6);
		break;
	}
	case CCC_UI_THEME_SCHOOL_F: {
		ctx.DrawSphere(-0.28f, 0.42f + bob, 0.42f, 0.16f, acc, 8, 6);
		ctx.DrawSphere(0.28f, 0.42f, 0.46f, 0.16f, acc, 8, 6);
		ctx.DrawBox(-0.08f, 0.08f, 0.28f, 0.40f, 0.58f, ac2, 0.f);
		ctx.DrawBox(-1.05f, 1.05f, 0.14f, 0.10f, 0.88f, c1, 0.f);
		break;
	}
	case CCC_UI_THEME_SCHOOL_M: {
		ctx.DrawBox(-0.70f, 0.70f, 0.55f, 0.18f, 0.70f, c1, 0.f);
		ctx.DrawBox(-0.10f, 0.10f, 0.48f, 0.28f, 0.52f, acc, 0.f);
		ctx.DrawTorus(0.f, 0.30f, 0.48f, 0.22f, 0.04f, ac2, 12, 6);
		ctx.DrawBox(-1.05f, -0.72f, 0.32f, 0.16f, 0.40f, rib, 0.f);
		ctx.DrawBox(0.72f, 1.05f, 0.32f, 0.16f, 0.40f, rib, 0.f);
		break;
	}
	case CCC_UI_THEME_HEAVEN: {
		ctx.postGlow = true;
		ctx.DrawTorus(0.f, 0.62f + bob * 0.3f, 0.46f, 0.28f, 0.04f, acc, 14, 6);
		ctx.DrawBox(-0.85f, -0.15f, 0.28f, 0.22f, 0.48f, face, 0.f);
		ctx.DrawBox(0.15f, 0.85f, 0.28f, 0.22f, 0.48f, face, 0.f);
		ctx.DrawSphere(0.f, 0.36f, 0.55f, 0.14f, ac2, 8, 6);
		ctx.DrawSphere(-0.55f, 0.72f, 0.32f, 0.08f, rib1, 6, 5);
		ctx.DrawSphere(0.62f, 0.68f, 0.36f, 0.07f, rib1, 6, 5);
		break;
	}
	case CCC_UI_THEME_RUINS: {
		ctx.DrawBox(-0.95f, -0.45f, 0.55f, 0.16f, 0.55f, face, 0.f);
		ctx.DrawBox(0.35f, 0.85f, 0.38f, 0.18f, 0.62f, c1, 0.f);
		ctx.DrawBox(-0.20f, 0.25f, 0.16f, 0.40f, 0.70f, sep, 0.f);
		ctx.DrawSphere(-0.15f, 0.48f + bob, 0.42f, 0.10f, acc, 7, 5);
		ctx.DrawSphere(0.55f, 0.42f, 0.48f, 0.08f, ac2, 7, 5);
		break;
	}
	case CCC_UI_THEME_SHRINE: {
		ctx.DrawBox(-0.72f, -0.48f, 0.62f, 0.16f, 0.48f, acc, 0.f);
		ctx.DrawBox(0.48f, 0.72f, 0.62f, 0.16f, 0.48f, acc, 0.f);
		ctx.DrawBox(-0.95f, 0.95f, 0.58f, 0.22f, 0.40f, ac2, 0.f);
		ctx.DrawBox(-0.78f, 0.78f, 0.48f, 0.28f, 0.42f, acc, 0.f);
		ctx.DrawBox(-1.05f, 1.05f, 0.10f, 0.10f, 0.90f, c1, 0.f);
		break;
	}
	case CCC_UI_THEME_STARRY: {
		ctx.postGlow = true;
		for (int i = 0; i < 9; ++i) {
			const float a = t * 0.35f + i * 0.7f;
			ctx.DrawSphere(0.85f * cosf(a), 0.22f + 0.42f * sinf(a * 1.3f), 0.30f + 0.2f * sinf(a),
				0.04f + 0.02f * (i & 1), (i & 1) ? acc : ac2, 6, 5);
		}
		ctx.DrawSphere(0.05f, 0.48f + bob * 0.4f, 0.55f, 0.16f, rib1, 8, 6);
		break;
	}
	case CCC_UI_THEME_ABYSS: {
		ctx.postGlow = true;
		ctx.DrawSphere(0.05f * sinf(t), 0.48f + bob, 0.42f, 0.22f, acc, 9, 6);
		ctx.DrawBox(-0.10f, 0.02f, 0.22f, 0.28f, 0.55f, ac2, 0.f);
		ctx.DrawBox(0.04f, 0.16f, 0.18f, 0.22f, 0.62f, rib, 0.f);
		ctx.DrawSphere(-0.55f, 0.22f, 0.55f, 0.06f, face, 6, 5);
		ctx.DrawSphere(0.62f, 0.30f, 0.60f, 0.05f, ac2, 6, 5);
		ctx.DrawBox(-1.05f, 1.05f, 0.08f, 0.10f, 0.90f, c1, 0.f);
		break;
	}
	case CCC_UI_THEME_GARDEN: {
		ctx.DrawSphere(-0.55f, 0.46f + bob, 0.42f, 0.16f, acc, 8, 6);
		ctx.DrawSphere(0.48f, 0.40f, 0.48f, 0.14f, ac2, 8, 6);
		ctx.DrawSphere(0.02f, 0.28f, 0.55f, 0.12f, rib1, 8, 6);
		ctx.DrawSphere(-0.22f, 0.62f, 0.36f, 0.10f, hot, 7, 5);
		ctx.DrawBox(-0.04f, 0.04f, 0.22f, 0.40f, 0.58f, rib, 0.f);
		ctx.DrawBox(-1.05f, 1.05f, 0.10f, 0.10f, 0.88f, c1, 0.f);
		break;
	}
	case CCC_UI_THEME_ROSE: {
		ctx.DrawSphere(0.f, 0.48f + bob, 0.46f, 0.22f, acc, 10, 7);
		ctx.DrawSphere(0.f, 0.48f, 0.58f, 0.12f, rib1, 8, 6);
		ctx.DrawBox(-0.04f, 0.04f, 0.28f, 0.36f, 0.55f, ac2, 0.f);
		ctx.DrawSphere(-0.42f, 0.30f, 0.40f, 0.08f, ac2, 6, 5);
		ctx.DrawSphere(0.46f, 0.26f, 0.42f, 0.07f, ac2, 6, 5);
		break;
	}
	case CCC_UI_THEME_BUTTERFLY: {
		const float flap = 0.18f * sinf(t * 3.2f);
		ctx.DrawSphere(-0.38f - flap, 0.40f + bob, 0.42f, 0.22f, acc, 8, 6);
		ctx.DrawSphere(0.38f + flap, 0.40f, 0.46f, 0.22f, ac2, 8, 6);
		ctx.DrawBox(-0.05f, 0.05f, 0.55f, 0.22f, 0.40f, ink, 0.f);
		ctx.DrawSphere(-0.22f, 0.22f, 0.55f, 0.08f, rib1, 6, 5);
		ctx.DrawSphere(0.22f, 0.22f, 0.55f, 0.08f, rib1, 6, 5);
		break;
	}
	default:
		ctx.DrawTorus(0.f, 0.34f + bob, 0.50f, 0.30f, 0.07f, acc, 12, 8);
		ctx.DrawSphere(-0.55f, 0.38f, 0.42f, 0.14f, ac2, 8, 6);
		break;
	}
}

static void MpJakBrandText(CDC& dc, int w, int h, const CCC_UiThemePal& th)
{
	const COLORREF mid = MpJakField(th);
	const COLORREF ink = CCC_InkOn(mid);
	COLORREF sml = MpJakSafe(th.accent);
	if (abs(CCC_Luma(sml) - CCC_Luma(mid)) < 48) sml = ink;
	const COLORREF ol = (CCC_Luma(mid) >= 148) ? RGB(255, 255, 255) : RGB(16, 14, 20);
	const int hbig = max(11, h / 4);
	const int hsml = max(9, h / 9);
	LOGFONT lf; ZeroMemory(&lf, sizeof(lf));
	lstrcpyn(lf.lfFaceName, _T("Yu Gothic UI"), LF_FACESIZE);
	lf.lfQuality = CLEARTYPE_QUALITY;
	lf.lfWeight = FW_SEMIBOLD;
	struct HeldFont { int h; int weight; CFont font; int live; };
	static HeldFont sSml, sBig;
	auto hold = [&](HeldFont& slot, int hh, int weight) {
		if (slot.live && slot.h == hh && slot.weight == weight) return;
		slot.font.DeleteObject();
		LOGFONT f = lf;
		f.lfHeight = -hh;
		f.lfWeight = weight;
		slot.live = slot.font.CreateFontIndirect(&f) ? 1 : 0;
		slot.h = hh;
		slot.weight = weight;
	};
	hold(sSml, hsml, FW_SEMIBOLD);
	hold(sBig, hbig, FW_BOLD);
	const int totalH = hsml + hbig + max(1, h / 40);
	int y0 = (h - totalH) / 2; if (y0 < 0) y0 = 0;
	dc.SetBkMode(TRANSPARENT);
	auto outlined = [&](CFont& f, int yy, int hh, LPCTSTR s, COLORREF fg) {
		CFont* of = dc.SelectObject(&f);
		CRect rt(0, yy, w, yy + hh);
		for (int dy = -1; dy <= 1; ++dy) {
			for (int dx = -1; dx <= 1; ++dx) {
				if (dx == 0 && dy == 0) continue;
				CRect rs = rt; rs.OffsetRect(dx, dy);
				dc.SetTextColor(ol);
				dc.DrawText(s, -1, &rs, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
			}
		}
		dc.SetTextColor(fg);
		dc.DrawText(s, -1, &rt, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
		dc.SelectObject(of);
	};
	outlined(sSml.font, y0, hsml, _T("Media Player"), sml);
	outlined(sBig.font, y0 + hsml + max(1, h / 40), hbig,
		LL14(L"らいら", L"Raira", L"Raira", L"Raira", L"Raira", L"라이라", L"莱拉", L"رايرا", L"Райра", L"Raira", L"Raira", L"Raira", L"Raira", L"Raira"),
		ink);
}

static void MpJakThemeSoft2D(CDC& dc, int w, int h, int id, const CCC_UiThemePal& th, float t)
{
	const COLORREF c0 = MpJakField(th);
	const COLORREF c1 = MpJakSafe(th.bg1);
	const bool horiz = (id == CCC_UI_THEME_SUMMER || id == CCC_UI_THEME_DUSK
		|| id == CCC_UI_THEME_DAWN || id == CCC_UI_THEME_SEA);
	if (horiz) {
		for (int x = 0; x < w; ++x) {
			int u = (w > 1) ? x * 256 / (w - 1) : 0;
			dc.FillSolidRect(x, 0, 1, h, MpJakLerp(c0, c1, u));
		}
	} else {
		for (int y = 0; y < h; ++y) {
			int u = (h > 1) ? y * 256 / (h - 1) : 0;
			dc.FillSolidRect(0, y, w, 1, MpJakLerp(c0, c1, u));
		}
	}
	dc.SetBkMode(TRANSPARENT);
	CGdiObject* opn = dc.SelectStockObject(NULL_PEN);
	const int ms = max(8, min(w, h) / 8);
	auto motifAt = [&](int cx, int cy) {
		CRect r(cx - ms, cy - ms, cx + ms, cy + ms);
		CCC_DrawThemeMotif(&dc, r, MpJakSafe(th.accent));
	};
	const int ox = (int)(6.f * sinf(t * 1.1f));
	const int oy = (int)(5.f * cosf(t * 0.9f));
	if (id == CCC_UI_THEME_CUTE) {
		int step = max(12, h / 5);
		int dot = max(2, step / 6);
		const int off = ((int)(t * 18.f) % step);
		CBrush brDot(MpJakSafe(th.borderLite));
		CBrush* ob = dc.SelectObject(&brDot);
		for (int gy = -step + off, row = 0; gy <= h + step; gy += step, ++row) {
			int offx = (row & 1) ? step / 2 : 0;
			for (int gx = -step; gx <= w + step; gx += step)
				dc.Ellipse(gx + offx - dot, gy - dot, gx + offx + dot, gy + dot);
		}
		dc.SelectObject(ob);
		/* お花＋キラ。ハートは使わない */
		int hs = max(3, h / 12), fs = max(3, h / 14);
		auto sparkle = [&](int cx, int cy, int s, COLORREF c) {
			CBrush br(c); CBrush* o = dc.SelectObject(&br);
			POINT v[4] = { { cx, cy - s }, { cx + max(1, s / 4), cy }, { cx, cy + s }, { cx - max(1, s / 4), cy } };
			POINT hz[4] = { { cx - s, cy }, { cx, cy - max(1, s / 4) }, { cx + s, cy }, { cx, cy + max(1, s / 4) } };
			dc.Polygon(v, 4); dc.Polygon(hz, 4); dc.SelectObject(o);
		};
		auto flower = [&](int cx, int cy, int s, COLORREF petal, COLORREF core) {
			CBrush brP(petal); CBrush* o = dc.SelectObject(&brP);
			int pr = max(2, s * 2 / 3);
			dc.Ellipse(cx - pr, cy - s - pr / 3, cx + pr, cy - s / 4);
			dc.Ellipse(cx - pr, cy + s / 4, cx + pr, cy + s + pr / 3);
			dc.Ellipse(cx - s - pr / 3, cy - pr, cx - s / 4, cy + pr);
			dc.Ellipse(cx + s / 4, cy - pr, cx + s + pr / 3, cy + pr);
			CBrush brC(core); dc.SelectObject(&brC);
			int cr = max(1, s / 3);
			dc.Ellipse(cx - cr, cy - cr, cx + cr, cy + cr);
			dc.SelectObject(o);
		};
		sparkle(w * 18 / 100 + ox, h * 22 / 100 + oy, hs, MpJakSafe(th.accent2));
		flower(w * 80 / 100 - ox, h * 28 / 100 + oy, fs, MpJakSafe(th.accent), MpJakSafe(th.accent2));
		flower(w * 22 / 100 + ox, h * 78 / 100 - oy, fs, MpJakSafe(th.ribbon0), MpJakSafe(th.face));
		sparkle(w * 78 / 100 - ox, h * 82 / 100 - oy, hs, MpJakSafe(th.accent));
	} else {
		const int gx = (id == CCC_UI_THEME_BREAK_F || id == CCC_UI_THEME_BREAK_M)
			? (int)(14.f * sinf(t * 6.4f)) : 0;
		motifAt(w * 18 / 100 + ox + gx, h * 22 / 100 + oy);
		motifAt(w * 80 / 100 - ox - gx, h * 28 / 100);
		motifAt(w * 22 / 100 + gx, h * 78 / 100 - oy);
		motifAt(w * 78 / 100 + ox, h * 82 / 100 - gx);
		if (gx) {
			CRect r(w / 2 - ms + gx, h / 2 - ms, w / 2 + ms + gx, h / 2 + ms);
			CCC_DrawThemeMotif(&dc, r, MpJakSafe(th.accent2));
		}
	}
	dc.SelectObject(opn);
}

bool CMediaPlayerDlg::JacketShowsPlaceholder() const
{
	if (m_jacketRect.IsRectEmpty()) return false;
	return !(og && og->jx >= 64 && !og->img.IsNull());
}

void CMediaPlayerDlg::DrawNoJacketPlaceholder(CDC& dc, int w, int h)
{
	if (w <= 0 || h <= 0) return;
	const int id = CCC_UiThemeId();
	const CCC_UiThemePal& th = CCC_UiTheme();
	const COLORREF field = MpJakField(th);
	const float t = (float)(::GetTickCount64() % 120000ull) * 0.001f;
	const float pulse = MpJakPulse();
	dc.FillSolidRect(0, 0, w, h, field);

	const BOOL menuTrack = (CCustomPopupMenu::GetTrackingRoot() != NULL);
	bool drew3d = false;
	if (!menuTrack && w >= 40 && h >= 40 && m_jacketSoftCtx.Create(w, h)) {
		GdiSoft3D::Context& ctx = m_jacketSoftCtx;
		float yawJ = 0.f;
		if (id == CCC_UI_THEME_BREAK_F || id == CCC_UI_THEME_BREAK_M)
			yawJ = 18.f * sinf(t * 6.0f);
		ctx.cam.yawDeg = -24.f + yawJ + 16.f * sinf(t * 0.42f);
		ctx.cam.pitchDeg = 22.f + 9.f * cosf(t * 0.31f);
		ctx.cam.zoom = 1.08f + 0.06f * sinf(t * 0.22f) + 0.04f * pulse;
		GdiSoft3D::ClampCam(ctx.cam);
		const float boxes[1][6] = { { -1.20f, 1.20f, -0.05f, 0.90f, -0.05f, 1.15f } };
		ctx.SetViewportFit(boxes, 1);
		ctx.depthTest = true;
		ctx.depthWrite = true;
		ctx.fillMode = GdiSoft3D::FillSolid;
		ctx.dofEnable = false;
		ctx.edgeOverlay = false;
		ctx.postGlow = false;
		ctx.postVignette = false;
		ctx.postSaturate = false;
		ctx.SetFog(GdiSoft3D::FogLinear, field, 0.45f, 1.55f, 0.45f);
		ctx.BeginFrame(field);
		MpJakThemeScene(ctx, id, th, t, pulse);
		ctx.EndFrame();
		ctx.Present(dc, 0, 0);
		drew3d = true;
	}
	if (!drew3d)
		MpJakThemeSoft2D(dc, w, h, id, th, t);

	MpJakBrandText(dc, w, h, th);
}

void CMediaPlayerDlg::PresentJacketCached(CDC* pDC)
{
	if (!pDC || m_jacketRect.IsRectEmpty()) return;
	const int w = m_jacketRect.Width(), h = m_jacketRect.Height();
	if (w <= 0 || h <= 0) return;
	const COLORREF kBg = RGB(0, 0, 0);

	CString key;
	if (og && og->jx >= 64 && !og->img.IsNull())
		key.Format(_T("%d:%d:%d"), og->jx, og->jy, (int)(og->jxy * 10000.0));
	else
		key.Format(_T("none:%d"), CCC_UiThemeId());

	const bool need = (m_jacketMemDC.GetSafeHdc() == NULL || m_jacketMemW != w || m_jacketMemH != h
		|| key != m_jacketCacheKey || m_jacketCacheJx != (og ? og->jx : -1));
	if (need) {
		if (m_jacketMemDC.GetSafeHdc()) {
			if (m_jacketMemOldBmp) m_jacketMemDC.SelectObject(m_jacketMemOldBmp);
			m_jacketMemDC.DeleteDC();
		}
		m_jacketMemBmp.DeleteObject();
		m_jacketMemOldBmp = nullptr;
		m_jacketMemW = m_jacketMemH = 0;
		if (!m_jacketMemDC.CreateCompatibleDC(pDC)
			|| !m_jacketMemBmp.CreateCompatibleBitmap(pDC, w, h)) {
			if (m_jacketMemDC.GetSafeHdc()) m_jacketMemDC.DeleteDC();
			m_jacketMemBmp.DeleteObject();
			return;
		}
		m_jacketMemOldBmp = m_jacketMemDC.SelectObject(&m_jacketMemBmp);
		m_jacketMemW = w;
		m_jacketMemH = h;
		m_jacketCacheKey = key;
		m_jacketCacheJx = og ? og->jx : -1;
	}

	m_jacketMemDC.FillSolidRect(0, 0, w, h, kBg);
	if (og && og->jx >= 64 && !og->img.IsNull()) {
		double jr = og->jxy; if (jr <= 0.0) jr = 1.0;
		int dw = w, dh = h;
		if (jr >= 1.0) { dw = w; dh = (int)((double)w / jr); }
		else { dh = h; dw = (int)((double)h * jr); }
		if (dw > w) { dw = w; dh = (int)((double)w / jr); }
		if (dh > h) { dh = h; dw = (int)((double)h * jr); }
		if (dw < 1) dw = 1; if (dh < 1) dh = 1;
		const int dx = (w - dw) / 2, dy = (h - dh) / 2;
		const int om = ::SetStretchBltMode(m_jacketMemDC.GetSafeHdc(), HALFTONE);
		::SetBrushOrgEx(m_jacketMemDC.GetSafeHdc(), 0, 0, NULL);
		og->img.Draw(m_jacketMemDC.GetSafeHdc(), dx, dy, dw, dh, 0, 0, og->jx, og->jy);
		::SetStretchBltMode(m_jacketMemDC.GetSafeHdc(), om);
	}
	else {
		DrawNoJacketPlaceholder(m_jacketMemDC, w, h);
	}
	DrawJacketHeroOverlay(m_jacketMemDC, w, h);

	bool aero = false;
#if CCUSTOM_AERO_SUPPORT
	aero = (savedata.aero == 1 && CCC_IsWin11());
#endif
	if (aero)
		CCC_BlitStretchNF(pDC->m_hDC, m_jacketRect.left, m_jacketRect.top, w, h,
			m_jacketMemDC.GetSafeHdc(), 0, 0, w, h, kBg);
#if CCUSTOM_AERO_SUPPORT
	else if (CCC_AcrylicCaption(m_hWnd) && CCC_IsWin11() && !CCC_IsAeroEnabled())
		CCC_BlitStretchOpaque(pDC->m_hDC, m_jacketRect.left, m_jacketRect.top, w, h,
			m_jacketMemDC.GetSafeHdc(), 0, 0, w, h);
#endif
	else
		pDC->BitBlt(m_jacketRect.left, m_jacketRect.top, w, h, &m_jacketMemDC, 0, 0, SRCCOPY);
}

void CMediaPlayerDlg::InvalidateJacketImageOnly()
{
	if (!::IsWindow(GetSafeHwnd()) || m_jacketRect.IsRectEmpty()) return;
	m_jacketCacheKey.Empty();
	m_jacketCacheJx = -2;
	m_trackFadeStart = 0;
	CClientDC dc(this);
	PresentJacketCached(&dc);
}

void CMediaPlayerDlg::CancelTrackFade()
{
	m_trackFadeStart = 0;
}

// 左ジャケット / 右曲情報 パネルを描画。バナーと同じ黒地に統一し、上部の帯全体が
// ひとつのメディアバー(左:ジャケ / 中央:スペアナ / 右:曲情報)に見えるようにする。
// 内容は曲変更/リサイズ時のみ再描画されるため(毎フレームではない)ちらつかない。
void CMediaPlayerDlg::DrawSidePanels(CDC* pDC)
{
	if (!pDC) return;
	if (m_jacketRect.IsRectEmpty() && m_infoPanelRect.IsRectEmpty()) return;

	bool aero = false;
#if CCUSTOM_AERO_SUPPORT
	aero = (savedata.aero == 1 && CCC_IsWin11());
#endif
	// アクリル時は黒 = クロマキー(ガラス透過)。非アクリル時も黒背景でバナーと統一。
	const COLORREF kBg = RGB(0, 0, 0);

	// 更新領域(クリップ)に重なるパネルだけ再構築する。バナーは毎フレーム無効化
	// されるが、その際クリップはバナー矩形のみなので、ここでの重い描画(画像縮小/
	// 文字描画)は走らない(=サイドパネルは曲変更/リサイズ時のみ再描画)。
	CRect clip; pDC->GetClipBox(&clip);

	// ---- 左: ジャケット(ミニ・余白へ分離) — オフスクリーン完成後に1回 BitBlt ----
	if (!m_jacketRect.IsRectEmpty() && CRect().IntersectRect(&clip, &m_jacketRect))
		PresentJacketCached(pDC);

	// ---- 右: 曲情報パネル(タイトル/アーティスト/アルバム/形式, スクロール対応) ----
	if (!m_infoPanelRect.IsRectEmpty() && CRect().IntersectRect(&clip, &m_infoPanelRect)) {
		int w = m_infoPanelRect.Width(), h = m_infoPanelRect.Height();

		// リサイズ検出: パネル幅変化時はスクロールをリセット
		if (w != m_lastInfoPanelW) { ResetInfoScroll(); m_lastInfoPanelW = w; }

		if (w > 0 && h > 0) {
			bool memOk = (m_infoMemDC.GetSafeHdc() && m_infoMemW == w && m_infoMemH == h);
			if (!memOk) {
				if (m_infoMemDC.GetSafeHdc()) {
					if (m_infoMemOldBmp) m_infoMemDC.SelectObject(m_infoMemOldBmp);
					m_infoMemDC.DeleteDC();
				}
				m_infoMemBmp.DeleteObject();
				m_infoMemOldBmp = nullptr;
				m_infoMemW = m_infoMemH = 0;
				if (m_infoMemDC.CreateCompatibleDC(pDC)
					&& m_infoMemBmp.CreateCompatibleBitmap(pDC, w, h)) {
					m_infoMemOldBmp = m_infoMemDC.SelectObject(&m_infoMemBmp);
					m_infoMemW = w;
					m_infoMemH = h;
					memOk = true;
				}
				else {
					if (m_infoMemDC.GetSafeHdc()) m_infoMemDC.DeleteDC();
					m_infoMemBmp.DeleteObject();
				}
			}
			if (memOk) {
			CDC& mem = m_infoMemDC;
			const int pad = (int)(8 * hD2);
			int tx = pad, tw = w - pad * 2;
			if (tw < 1) tw = 1;

			// ---- 情報収集 ----
			CString title = CurrentTrackTitle();
			CString artist = tagname, album = tagalbum;
			CString track = tagtrack;
			if (mode == -3)
				track.Empty();

			// 曲番号行
			CString trackLine;
			if (!track.IsEmpty())
				trackLine.Format(LL14(L"曲番号 %s", L"Track %s", L"Piste %s", L"Traccia %s", L"Pista %s", L"곡번호 %s", L"曲号 %s", L"المقطع %s", L"Трек %s", L"Titel %s", L"Faixa %s", L"Nummer %s", L"Utwór %s", L"Parça %s"), (LPCTSTR)track);

			// 形式・Hz・ch・ビット・RG を1行に統合(アップスケール時は ✦)
			CString techLine = MpTechFormatLine();

			// ---- 行高・縦中央寄せ ----
			int titleH  = (int)(24 * hD2);
			int lineH   = (int)(17 * hD2);
			if (lineH < 12) lineH = 12;
			// 技術行は文字が多いので行高も一段低く
			int techH   = (int)(13 * hD2);
			if (techH < 10) techH = 10;
			int ruleGap = (int)(6 * hD2);
			int totalH = titleH + ruleGap;
			if (!artist.IsEmpty())    totalH += lineH;
			if (!album.IsEmpty())     totalH += lineH;
			if (!trackLine.IsEmpty()) totalH += lineH;
			if (!techLine.IsEmpty())  totalH += techH;
			int y = (h - totalH) / 2; if (y < 0) y = 0;

			// 静的ベースの変化検出（変化なしなら静止行・罫線の再描画をスキップし、スクロール行だけ更新）
			CString sig;
			sig.Format(_T("%d|%d|%d|%u|%s\n%s\n%s\n%s\n%s"), w, h, pad, (unsigned)kBg,
				(LPCTSTR)title, (LPCTSTR)artist, (LPCTSTR)album, (LPCTSTR)trackLine, (LPCTSTR)techLine);
			const bool fullRebuild = (!m_infoStaticReady || m_infoStaticSig != sig);
			if (fullRebuild) {
				mem.FillSolidRect(0, 0, w, h, kBg);
				m_infoStaticSig = sig;
				m_infoStaticReady = true;
#if CCUSTOM_AERO_SUPPORT
				m_infoChromaReady = false;
#endif
			}
			mem.SetBkMode(TRANSPARENT);
			const int infoStep = InfoMarqueeScreenStep();

			RECT dirtyBands[kInfoRows];
			int dirtyBandN = 0;

			// ---- タイトル行(スクロール対応) ----
			const bool titleScrollCached = (!fullRebuild && m_iscRowCacheFits[0] == 0);
			if (fullRebuild || titleScrollCached) {
				bool titleScrolled = DrawInfoScrollRow(mem, tx, y, tw, titleH,
					title.IsEmpty() ? CString(_T("‐")) : title,
					RGB(255, 255, 255), 0, kBg, &m_fontTitle, infoStep);
				if (titleScrolled) {
					m_iscActive = true;
					if (dirtyBandN < kInfoRows)
						dirtyBands[dirtyBandN++] = { tx, y, tx + tw, y + titleH };
				}
			}
			y += titleH;

			// アクセント罫線（グリーン系でスペアナと調和）
			if (fullRebuild)
				mem.FillSolidRect(tx, y + ruleGap / 2, tw, max(1, (int)(1 * hD2 + 0.5)), RGB(0, 160, 0));
			y += ruleGap;

			// ---- サブ行（アーティスト/アルバム/曲番号/技術情報、各スクロール対応） ----
			struct SubRow { CString s; COLORREF c; int idx; int h; CFont* font; };
			SubRow items[4]; int n = 0;
			if (!artist.IsEmpty())    { items[n] = { artist,    RGB(225, 225, 225), 1, lineH, &m_fontInfo }; n++; }
			if (!album.IsEmpty())     { items[n] = { album,     RGB(190, 190, 190), 2, lineH, &m_fontInfo }; n++; }
			if (!trackLine.IsEmpty()) { items[n] = { trackLine, RGB(180, 180, 210), 3, lineH, &m_fontInfo }; n++; }
			if (!techLine.IsEmpty())  { items[n] = { techLine,  RGB(130, 210, 230), 4, techH, &m_fontTech }; n++; }

			for (int i = 0; i < n; i++) {
				const int idx = items[i].idx;
				const bool rowScrollCached = (!fullRebuild && m_iscRowCacheFits[idx] == 0);
				if (fullRebuild || rowScrollCached) {
					bool scrolled = DrawInfoScrollRow(mem, tx, y, tw, items[i].h,
						items[i].s, items[i].c, idx, kBg, items[i].font, infoStep);
					if (scrolled) {
						m_iscActive = true;
						if (dirtyBandN < kInfoRows)
							dirtyBands[dirtyBandN++] = { tx, y, tx + tw, y + items[i].h };
					}
				}
				y += items[i].h;
			}

			if (aero) {
#if CCUSTOM_AERO_SUPPORT
				if (m_infoChromaCache.Ensure(pDC->m_hDC, w, h)) {
					if (!m_infoChromaReady || fullRebuild) {
						m_infoChromaCache.UpdateRect(mem.GetSafeHdc(), 0, 0, 0, 0, w, h, kBg);
						m_infoChromaReady = true;
					} else {
						for (int bi = 0; bi < dirtyBandN; ++bi) {
							const RECT& db = dirtyBands[bi];
							const int bw = db.right - db.left;
							const int bh = db.bottom - db.top;
							if (bw > 0 && bh > 0 && db.left >= 0 && db.top >= 0 && db.right <= w && db.bottom <= h)
								m_infoChromaCache.UpdateRect(mem.GetSafeHdc(), db.left, db.top, db.left, db.top, bw, bh, kBg);
						}
					}
					m_infoChromaCache.BlitFull(pDC->m_hDC, m_infoPanelRect.left, m_infoPanelRect.top, w, h);
				} else {
					CCC_BlitStretchNF(pDC->m_hDC, m_infoPanelRect.left, m_infoPanelRect.top, w, h, mem.GetSafeHdc(), 0, 0, w, h, kBg);
				}
#else
				CCC_BlitStretchNF(pDC->m_hDC, m_infoPanelRect.left, m_infoPanelRect.top, w, h, mem.GetSafeHdc(), 0, 0, w, h, kBg);
#endif
			}
#if CCUSTOM_AERO_SUPPORT
			else if (CCC_AcrylicCaption(m_hWnd) && CCC_IsWin11() && !CCC_IsAeroEnabled())
				CCC_BlitStretchOpaque(pDC->m_hDC, m_infoPanelRect.left, m_infoPanelRect.top, w, h, mem.GetSafeHdc(), 0, 0, w, h);
#endif
			else
				pDC->BitBlt(m_infoPanelRect.left, m_infoPanelRect.top, w, h, &mem, 0, 0, SRCCOPY);
			} // memOk
		}
		// スクロール tick の背圧を解放（描画完了後に次の Post を許可）
		InterlockedExchange(&m_iscScrollPosted, 0);
	}
}

BOOL CMediaPlayerDlg::OnEraseBkgnd(CDC* pDC)
{
	// 描画は OnPaint / Blit で完結させ、ここでは消去しない(チラつき防止)
	return TRUE;
}

void CMediaPlayerDlg::OnPaint()
{
	/* PrintWindow / スクショ再入で CPaintDC・BeginBufferedPaint すると EXECUTE AV になる */
	if (CCC_PrintBusy()) {
		ValidateRect(NULL);
		CCC_PostRefreshKids(m_hWnd);
		return;
	}
	CCC_InvalidateKidsIfHostFullPaint(this);
	extern void COgg_ClearGdiPaintPending();
	/* バナー／ジャケ／曲情報だけの更新では、クライアント全面のバッファ塗りと
	   ステータス帯を作らない。再生中はバナーが毎 vblank 来るので、ここが CPU の本体。 */
	auto clipIn = [](const CRect& outer, const CRect& inner) -> bool {
		return !outer.IsRectEmpty() && !inner.IsRectEmpty()
			&& inner.left >= outer.left && inner.top >= outer.top
			&& inner.right <= outer.right && inner.bottom <= outer.bottom;
	};
	auto chromeClip = [&](const CRect& clip) -> bool {
		if (clip.IsRectEmpty()) return false;
		CRect u(0, 0, 0, 0);
		bool any = false;
		auto add = [&](const CRect& r) {
			if (r.IsRectEmpty()) return;
			if (!any) { u = r; any = true; }
			else { CRect t; t.UnionRect(&u, &r); u = t; }
		};
		add(m_bannerRect);
		add(m_jacketRect);
		add(m_infoPanelRect);
		return any && clipIn(u, clip);
	};
	auto paintChrome = [&](CDC* pdc, const CRect& clip) {
		CRect hit;
		const bool hitBanner = !m_bannerRect.IsRectEmpty() && hit.IntersectRect(&clip, &m_bannerRect);
		if (hitBanner) {
			if (IsBannerSoft3D())
				PresentBannerSoft3D(pdc);
			else
				BlitVisualizer(pdc);
		}
		DrawSidePanels(pdc);
		if (!m_infoPanelRect.IsRectEmpty() && hit.IntersectRect(&clip, &m_infoPanelRect))
			DrawTrackFadeOverlay(pdc, m_infoPanelRect);
		if (hitBanner)
			COgg_ClearGdiPaintPending();
	};
#if CCUSTOM_AERO_SUPPORT
	// アクリル(Win11) パス
	// CCC_PaintAeroGaps は SelectClipRgn を書き換えるため SaveDC/RestoreDC で挟む。
	// preserve=&m_bannerRect でバナーを保護(毎フレームのクリアを防いで点滅なし)。
	// グループボックスは CCC_ClipNoChildren で除外されて白くなるため、
	// RestoreDC 後に個別で CCC_ClearRectChroma を呼んで明示的にクロマクリアする。
	if (savedata.aero == 1 && CCC_IsWin11()) {
		CPaintDC dc(this);
		CRect clipBox; dc.GetClipBox(&clipBox);
		if (chromeClip(clipBox)) {
			paintChrome(&dc, clipBox);
			return;
		}
		// PtInRect は右下端が外れる。パネル矩形そのものの Invalidate だと
		// 「中だけ」判定が外れ、スクロール毎にステータス帯まで塗り直していた。
		auto clipInside = [](const CRect& clip, const CRect& rect) -> bool {
			return !rect.IsRectEmpty() && !clip.IsRectEmpty()
				&& clip.left >= rect.left && clip.top >= rect.top
				&& clip.right <= rect.right && clip.bottom <= rect.bottom;
		};
		// サイドパネルだけの再描画(曲情報スクロール等)では gap クリアをしない。
		// アクリル gap クリア→再描画の1フレーム空白が曲番号 GDI のちらつきになる。
		const bool sidePanelOnly =
			clipInside(clipBox, m_infoPanelRect) || clipInside(clipBox, m_jacketRect);
		bool hitBanner = !m_bannerRect.IsRectEmpty() && CRect().IntersectRect(&clipBox, &m_bannerRect);
		if (!sidePanelOnly) {
			int saved = dc.SaveDC();
			// ジャケット/曲情報パネルは直後の DrawSidePanels の Blit が全ピクセルを
			// 書き直すため gap クリア不要。バナー無効化(毎フレーム)とパネル無効化
			// (スクロール/曲変更)が同じ WM_PAINT に合流したとき、ここでクリアすると
			// クリア→再描画の1フレーム空白が曲番号 GDI のちらつきになる。
			if (!m_jacketRect.IsRectEmpty())    dc.ExcludeClipRect(&m_jacketRect);
			if (!m_infoPanelRect.IsRectEmpty()) dc.ExcludeClipRect(&m_infoPanelRect);
			CCC_PaintAeroGaps(dc, this, &m_bannerRect);
			dc.RestoreDC(saved);
		}
		if (IsBannerSoft3D()) {
			PresentBannerSoft3D(&dc);
			DrawSidePanels(&dc);
		} else {
			if (hitBanner) BlitVisualizer(&dc);
			DrawSidePanels(&dc);
		}
		DrawHighlightPulse(&dc);
		/* ジャケットにはトラックフェードを掛けない（黒半透明の点滅になる） */
		if (!m_infoPanelRect.IsRectEmpty())
			DrawTrackFadeOverlay(&dc, m_infoPanelRect);
		else if (!m_bannerRect.IsRectEmpty())
			DrawTrackFadeOverlay(&dc, m_bannerRect);
		UpdateUxStatusAndChips();
		DrawUxStatusBand(&dc);
		CCC_CaptionPaint(dc, m_hWnd);
		COgg_ClearGdiPaintPending();
		return;
	}
#endif
	CPaintDC pdc(this);
	CRect clipBox; pdc.GetClipBox(&clipBox);
	if (chromeClip(clipBox)) {
		paintChrome(&pdc, clipBox);
		return;
	}
	bool hitBanner = !m_bannerRect.IsRectEmpty() && CRect().IntersectRect(&clipBox, &m_bannerRect);
	// 非アクリル時は背景をベース色で塗る。バナー/サイドパネルは直後の Blit/GDI で
	// 完全に上書きするため除外する（先に塗ると一瞬フラッシュしてちらつく）。
	{
		CRect rcc; GetClientRect(&rcc);
		int saved = pdc.SaveDC();
		pdc.ExcludeClipRect(&m_bannerRect);
		if (!m_jacketRect.IsRectEmpty())   pdc.ExcludeClipRect(&m_jacketRect);
		if (!m_infoPanelRect.IsRectEmpty()) pdc.ExcludeClipRect(&m_infoPanelRect);
		const int capH = CCC_GetCustomCaptionHeight(m_hWnd);
		if (capH > 0) {
			CRect cap(0, 0, rcc.right, capH);
			pdc.ExcludeClipRect(&cap);
		}
		CBrush bg(COLOR_DIALOG_BG);
#if CCUSTOM_AERO_SUPPORT
		if (capH > 0 && CCC_IsWin11()) {
			CRect body = rcc;
			body.top = capH;
			RECT rc = body;
			BP_PAINTPARAMS params = { sizeof(BP_PAINTPARAMS) };
			HDC hdcBuf = NULL;
			HPAINTBUFFER hBP = ::BeginBufferedPaint(pdc.GetSafeHdc(), &rc, BPBF_TOPDOWNDIB, &params, &hdcBuf);
			if (hdcBuf && hBP) {
				::FillRect(hdcBuf, &rc, (HBRUSH)bg.GetSafeHandle());
				::BufferedPaintMakeOpaque(hBP, &rc);
				::EndBufferedPaint(hBP, TRUE);
			}
			else {
				pdc.FillRect(&rcc, &bg);
			}
		}
		else
#endif
		{
			pdc.FillRect(&rcc, &bg);
		}
		pdc.RestoreDC(saved);
	}
	if (IsBannerSoft3D()) {
		PresentBannerSoft3D(&pdc);
		DrawSidePanels(&pdc);
	} else {
		if (hitBanner) BlitVisualizer(&pdc);
		DrawSidePanels(&pdc);
	}
	DrawHighlightPulse(&pdc);
	if (!m_infoPanelRect.IsRectEmpty())
		DrawTrackFadeOverlay(&pdc, m_infoPanelRect);
	else if (!m_bannerRect.IsRectEmpty())
		DrawTrackFadeOverlay(&pdc, m_bannerRect);
	UpdateUxStatusAndChips();
	DrawUxStatusBand(&pdc);
	CCC_CaptionPaint(pdc, m_hWnd);
	COgg_ClearGdiPaintPending();
}

HBRUSH CMediaPlayerDlg::OnCtlColor(CDC* pDC, CWnd* pWnd, UINT nCtlColor)
{
	HBRUSH hbr = CCustomBlurDialogExBase::OnCtlColor(pDC, pWnd, nCtlColor);

#if CCUSTOM_AERO_SUPPORT
	if (savedata.aero == 1 && CCC_IsWin11()) {
		// アクリル/Win11: リスト・エディットを暗色で統一(ベースクラスの薄ピンクを上書き)。
		// CTLCOLOR_STATIC/BTN はベースクラスが NULL_BRUSH+黒テキストを返す(そのまま使う)。
		static CBrush s_brListAero(RGB(25, 25, 30));
		static CBrush s_brEditAero(RGB(22, 22, 28));
		if (nCtlColor == CTLCOLOR_LISTBOX) {
			pDC->SetBkColor(RGB(25, 25, 30));
			pDC->SetTextColor(RGB(200, 200, 210));
			return (HBRUSH)s_brListAero.GetSafeHandle();
		}
		if (nCtlColor == CTLCOLOR_EDIT) {
			pDC->SetBkColor(RGB(22, 22, 28));
			pDC->SetTextColor(RGB(200, 200, 210));
			return (HBRUSH)s_brEditAero.GetSafeHandle();
		}
		// CTLCOLOR_STATIC / CTLCOLOR_BTN (グループボックス含む):
		// ベースクラスは黒テキスト+NULL_BRUSH だが、アクリル越しでは見えない場合がある。
		// 白テキストに変更(ガラス上でどんな背景でも視認可)。
		if (nCtlColor == CTLCOLOR_STATIC || nCtlColor == CTLCOLOR_BTN) {
			pDC->SetBkMode(TRANSPARENT);
			pDC->SetTextColor(RGB(230, 230, 230));
			return (HBRUSH)GetStockObject(NULL_BRUSH);
		}
		return hbr;
	}
#endif

	// 非アクリル: ダイアログ背景色で統一
	if (savedata.aero != 1) {
		if (m_brDlg.GetSafeHandle() == NULL)
			m_brDlg.CreateSolidBrush(COLOR_DIALOG_BG);
		if (nCtlColor == CTLCOLOR_DLG)
			return m_brDlg;
		if (nCtlColor == CTLCOLOR_STATIC) {
			pDC->SetBkMode(TRANSPARENT);
			return m_brDlg;
		}
	}
	return hbr;
}

void CMediaPlayerDlg::OnDropFiles(HDROP hDropInfo)
{
	UINT n = ::DragQueryFile(hDropInfo, 0xFFFFFFFF, NULL, 0);
	for (UINT i = 0; i < n; i++) {
		TCHAR path[MAX_PATH];
		if (::DragQueryFile(hDropInfo, i, path, MAX_PATH) > 0) {
			if (MpIsPlaylistExtension(path)) {
				MpShowM3uImportDialog(this, path);
				::DragFinish(hDropInfo);
				return;
			}
		}
	}
	if (pl) {
		// pl->OnDropFiles 内で DragFinish まで完結する（ここで二重解放しない）
		pl->OnDropFiles(hDropInfo);
		RefreshList(TRUE);
		// ドロップで選ばれた再生曲へ MP リストも追従
		if (pl->pnt >= 0 && pl->pnt < pl->playcnt) {
			m_lastFollowPnt = -1;
			FollowPlayingRow();
		}
		return;
	}
	RefreshList(TRUE);
	::DragFinish(hDropInfo);
}

void CMediaPlayerDlg::OnShowWindow(BOOL bShow, UINT nStatus)
{
	CCustomBlurDialogExBase::OnShowWindow(bShow, nStatus);
	// キャプション／アクリル適用後に ACCEPTFILES が落ちることがあるので再武装
	if (bShow)
		MpArmAllFileDrops(this);
}

void CMediaPlayerDlg::OnDestroy()
{
	SavePos();
	KillTimer(1);
	KillTimer(2);
	KillTimer(3);
	KillTimer(4);
	KillTimer(6);
	KillTimer(7);
	KillTimer(8);
	KillTimer(9);
	if (::IsWindow(m_list.GetSafeHwnd()))
		RemoveWindowSubclass(m_list.GetSafeHwnd(), ListHeaderNotifySubclassProc, kMpListHdrSubclassId);
	if (m_emptyFolder.GetSafeHwnd())
		RemoveWindowSubclass(m_emptyFolder.GetSafeHwnd(), MpDropForwardSubclassProc, kMpDropFwdSubclassId);
	if (m_emptyM3u.GetSafeHwnd())
		RemoveWindowSubclass(m_emptyM3u.GetSafeHwnd(), MpDropForwardSubclassProc, kMpDropFwdSubclassId);
	if (g_mpHelpDlg && ::IsWindow(g_mpHelpDlg->GetSafeHwnd()))
		g_mpHelpDlg->DestroyWindow();
	if (CMpHelpDlg* help = CMpHelpDlg::Instance()) {
		if (::IsWindow(help->GetSafeHwnd()))
			help->DestroyWindow();
	}
	CEmuCatalogListDlg::CloseIfOpen();
	CMpCommandPaletteDlg::CloseIfOpen();
	MpAddonsShutdownAll();
	CloseDeviceRecordIfOpen();
	AudioMicDevUnregisterCombo(&m_micdev);
	AudioLoopDevUnregisterCombo(&m_loopdev);
	CCustomBlurDialogExBase::OnDestroy();
}

void CMediaPlayerDlg::OnClose()
{
	// メディアプレイヤー画面の×はアプリ終了(メイン画面を閉じる)
	RequestAppShutdown();
}

void CMediaPlayerDlg::OnHScroll(UINT nSBCode, UINT nPos, CScrollBar* pScrollBar)
{
	CSliderCtrl* r = (CSliderCtrl*)pScrollBar;
	if (r && r->GetSafeHwnd() == m_seek.GetSafeHwnd()) {
		const int tgt = m_seek.GetDragTarget();
		extern int hsc;
		if (nSBCode == SB_THUMBTRACK) {
			m_seekDragging = 1;
			m_seekHoldUntil = 0; // 新しいドラッグでホールド解除
			// ドラッグ中に timerp が og->m_time を旧 playb で上書き→離した瞬間に棒が戻るのを防ぐ
			if (tgt == 3 && hsc == 0)
				hsc = 1;
			if (tgt == 4 || tgt == 5) {
				// A-B つまみドラッグ中 → 別変数へ即反映
				m_seek.GetAB(m_abApos, m_abBpos);
			}
			else if (tgt == 1 || tgt == 2) {
				// loop1/2 つまみドラッグ中 → グローバル/プレイリストへ即反映
				int a = 0, b = 0;
				m_seek.GetSelection(a, b);
				extern int loop1, loop2;
				loop1 = a;
				loop2 = (b > a) ? (b - a) : 0;
				if (og && ::IsWindow(og->GetSafeHwnd()))
					og->m_time.SetSelection(a, b);
				if (pl && plcnt >= 0 && plcnt < pl->playcnt) {
					pl->pc[plcnt].loop1 = loop1;
					pl->pc[plcnt].loop2 = loop2;
				}
			}
			CCustomBlurDialogExBase::OnHScroll(nSBCode, nPos, pScrollBar);
			return;
		}
		if (nSBCode == TB_ENDTRACK) {
			const int cueHit = m_seek.GetCueClick();
			if (cueHit >= 0) {
				m_seek.ClearCueClick();
				JumpToCueIndex(cueHit);
				m_seekDragging = 0;
				if (hsc == 1) hsc = 0;
				CCustomBlurDialogExBase::OnHScroll(nSBCode, nPos, pScrollBar);
				return;
			}
			const int lrcHit = m_seek.GetLrcClick();
			if (lrcHit >= 0) {
				m_seek.ClearLrcClick();
				const int fr = m_seek.GetLrcFrame(lrcHit);
				if (fr >= 0 && og && ::IsWindow(og->GetSafeHwnd())) {
					og->m_time.SetPos(fr);
					og->SendMessage(WM_HSCROLL, MAKEWPARAM(SB_THUMBPOSITION, fr), (LPARAM)og->m_time.GetSafeHwnd());
					if (m_abApos < 0)
						m_abApos = fr;
					else if (m_abBpos <= m_abApos)
						m_abBpos = fr;
					m_seek.SetAB(m_abApos, m_abBpos);
				}
				m_seekDragging = 0;
				if (hsc == 1) hsc = 0;
				CCustomBlurDialogExBase::OnHScroll(nSBCode, nPos, pScrollBar);
				return;
			}
			if (tgt == 99) {
				savedata.mpBeatGridOffsetMs = m_seek.GetBeatGridOffsetMs();
				SongParams_SaveKeyGridForCurrentSong();
			}
			else if (tgt == 4 || tgt == 5) {
				m_seek.GetAB(m_abApos, m_abBpos);
			}
			else if (tgt == 1 || tgt == 2) {
				int a = 0, b = 0;
				m_seek.GetSelection(a, b);
				extern int loop1, loop2;
				loop1 = a;
				loop2 = (b > a) ? (b - a) : 0;
				if (og && ::IsWindow(og->GetSafeHwnd()))
					og->m_time.SetSelection(a, b);
				if (pl && plcnt >= 0 && plcnt < pl->playcnt) {
					pl->pc[plcnt].loop1 = loop1;
					pl->pc[plcnt].loop2 = loop2;
				}
			}
			m_seekDragging = 0;
			if (hsc == 1) hsc = 0;
			CCustomBlurDialogExBase::OnHScroll(nSBCode, nPos, pScrollBar);
			return;
		}
		if (nSBCode == SB_THUMBPOSITION || nSBCode == SB_ENDSCROLL ||
			nSBCode == SB_PAGELEFT || nSBCode == SB_PAGERIGHT ||
			nSBCode == SB_LINELEFT || nSBCode == SB_LINERIGHT) {
			// クリックのみ(THUMBTRACK無し)でもシーク中ミラーを止め、timerp 上書きを抑止
			m_seekDragging = 1;
			if (hsc == 0) hsc = 1;
			int p = m_seek.GetPos();
			if (og && ::IsWindow(og->GetSafeHwnd())) {
				// og 側の m_time を動かして og の既存シーク処理を流用
				og->m_time.SetPos(p);
				og->SendMessage(WM_HSCROLL, MAKEWPARAM(SB_THUMBPOSITION, p), (LPARAM)og->m_time.GetSafeHwnd());
			}
			// decode が追いつくまで棒を確定位置に固定（離した直後の一瞬戻り対策）
			m_seekHoldPos = p;
			m_seekHoldUntil = GetTickCount64() + 800;
			m_seekDragging = 0;
			if (hsc == 1) hsc = 0;
		}
	}
	else if (r && r->GetSafeHwnd() == m_vol.GetSafeHwnd()) {
		int v = m_vol.GetPos();
		if (og && ::IsWindow(og->GetSafeHwnd()))
			og->m_sl.SetPos(v * 1000);
		CString vs; vs.Format(_T("!@C206830%.1f%%"), (double)v); m_volval.SetWindowText(vs);
	}
	else if (r && m_miclev.GetSafeHwnd() && r->GetSafeHwnd() == m_miclev.GetSafeHwnd()) {
		int lv = m_miclev.GetPos();
		if (lv < 0) lv = 0;
		if (lv > 200) lv = 200;
		savedata.mic_mix_level = lv;
		if (og && ::IsWindow(og->GetSafeHwnd()) && og->m_miclev.GetSafeHwnd()) {
			og->m_miclev.SetPos(lv);
			og->ApplyMicMixLevelLabel();
		}
		if (nSBCode == SB_ENDSCROLL || nSBCode == SB_THUMBPOSITION)
			MpPersistSavedataQuick();
	}
	else if (og && ::IsWindow(og->GetSafeHwnd()) && r) {
		// サウンド調整スライダー → og の対応スライダーへ反映(timerp がライブ取得)
		HWND h = r->GetSafeHwnd();
		if (h == m_dsvol.GetSafeHwnd())      og->m_dsval.SetPos(m_dsvol.GetPos());
		else if (h == m_kvol.GetSafeHwnd())  og->m_kakuVol.SetPos(m_kvol.GetPos());
		else if (h == m_tempo.GetSafeHwnd()) {
			const int p = m_tempo.GetPos();
			og->m_tempo_sl.SetPos(p);
			tempo = p; // timerp 待ちにせず RB/予想時間と一致させる
			DougaApplyTempoToVideoRate();
		}
		else if (h == m_pitch.GetSafeHwnd()) {
			const int p = m_pitch.GetPos();
			og->m_pitch_sl.SetPos(p);
			pitch = p;
		}
		if (h == m_dsvol.GetSafeHwnd() || h == m_kvol.GetSafeHwnd()
			|| h == m_tempo.GetSafeHwnd() || h == m_pitch.GetSafeHwnd())
			UpdateSoundAdjLabels();
	}
	CCustomBlurDialogExBase::OnHScroll(nSBCode, nPos, pScrollBar);
}

// ----- プレイリスト操作(og/pl 流用) -----
static void MP_PlayIndex(int idx)
{
	if (!pl || idx < 0 || idx >= pl->playcnt) return;
	pl->Get(idx);          // fnn/filen/modesub/loop1/loop2/ret2 をセット + 選択
	plcnt = idx;
	gameon = 0;
	// 前曲の A-B / 緑帯を持ち越さない
	if (mp) {
		mp->m_abApos = -1;
		mp->m_abBpos = -1;
		mp->m_abLoopCount = 0;
		mp->m_seekHoldUntil = 0;
		if (mp->m_seek.GetSafeHwnd())
			mp->m_seek.SetAB(-1, -1);
		mp->ClearWaveOverview();
	}
	MpPushPlayHistory(pl->pc[idx].fol, pl->pc[idx].name);
	if (!OggPrepareResumeBeforePlayback(pl->pc[idx].fol))
		return;
	if (og && ::IsWindow(og->GetSafeHwnd()))
		RequestPlaybackRestart(og->GetSafeHwnd());  // 再生(再演奏)
}

void CMediaPlayerDlg::OnPrev()
{
	MpTaskbarPrevTrack();
}

void CMediaPlayerDlg::OnNext()
{
	MpTaskbarNextTrack();
}

LRESULT CMediaPlayerDlg::OnResumePrompt(WPARAM, LPARAM)
{
	OggRunResumePrompt();
	return 0;
}

void CMediaPlayerDlg::OnPlay()
{
	int sel = m_list.GetNextItem(-1, LVNI_SELECTED);
	if (sel >= 0 && pl) {
		int pcIdx = MpDispToPc(this, sel);
		if (pcIdx >= 0 && pcIdx < pl->playcnt)
			MP_PlayIndex(pcIdx);
		else
			MpTaskbarReplay();
	}
	else
		MpTaskbarReplay();
}

void CMediaPlayerDlg::OnPauseBtn()
{
	if (og && ::IsWindow(og->GetSafeHwnd()))
		og->OnPause();
	// OnPause は og->m_ps のみ更新するため、表示中の mp ボタンへ即反映
	if (og && ::IsWindow(og->GetSafeHwnd()))
		og->SyncPauseButtonUi();
}

void CMediaPlayerDlg::OnStopBtn()
{
	if (og && ::IsWindow(og->GetSafeHwnd()))
		og->SendMessage(WM_COMMAND, MAKEWPARAM(IDC_BUTTON1, BN_CLICKED), 0);
}

void CMediaPlayerDlg::OnEq()
{
	// Create/Destroy をボタンハンドラ＋Timer3 にネストさせない(稀なクラッシュ対策)
	if (og && ::IsWindow(og->GetSafeHwnd()))
		og->PostMessage(WM_COMMAND, MAKEWPARAM(IDC_BUTTON59, BN_CLICKED), 0);
}

void CMediaPlayerDlg::OnPiano()
{
	if (og && ::IsWindow(og->GetSafeHwnd()))
		og->PostMessage(WM_OGG_TOGGLE_SUBUI, 1, 0);  // 1=piano
}

void CMediaPlayerDlg::OnAnalyzer()
{
	if (og && ::IsWindow(og->GetSafeHwnd()))
		og->PostMessage(WM_OGG_TOGGLE_SUBUI, 2, 0);  // 2=analyzer
}

void CMediaPlayerDlg::OnMidiMonitor()
{
	if (og && ::IsWindow(og->GetSafeHwnd()))
		og->PostMessage(WM_OGG_TOGGLE_SUBUI, 3, 0);  // 3=MIDI モニタ
}

void CMediaPlayerDlg::OnWrdView()
{
	if (og && ::IsWindow(og->GetSafeHwnd()))
		og->PostMessage(WM_OGG_TOGGLE_SUBUI, 5, 0);  // 5=WRD
}

void CMediaPlayerDlg::OnFmMonitor()
{
	OnMidiMonitor();
}

void CMediaPlayerDlg::OnProTools()
{
	extern CProToolsDlg* g_proToolsDlg;
	extern void CloseProToolsIfOpen();
	if (g_proToolsDlg && ::IsWindow(g_proToolsDlg->GetSafeHwnd()))
		CloseProToolsIfOpen();
	else
		OpenProToolsForSelection();
}

void CMediaPlayerDlg::OnFadeout()
{
	if (og && ::IsWindow(og->GetSafeHwnd()))
		og->SendMessage(WM_COMMAND, MAKEWPARAM(IDC_BUTTON5, BN_CLICKED), 0);  // フェードアウト
}

void CMediaPlayerDlg::OnFolder()
{
	if (og && ::IsWindow(og->GetSafeHwnd()))
		og->SendMessage(WM_COMMAND, MAKEWPARAM(IDC_BUTTON9, BN_CLICKED), 0);  // フォルダ設定
}

void CMediaPlayerDlg::OnSettings()
{
	if (og && ::IsWindow(og->GetSafeHwnd()))
		og->SendMessage(WM_COMMAND, MAKEWPARAM(IDC_BUTTON21, BN_CLICKED), 0);  // 設定
}

void CMediaPlayerDlg::OnJacket()
{
	if (og && ::IsWindow(og->GetSafeHwnd()))
		og->OnBnmp3jake();   // ジャケット表示(別窓)
}

void CMediaPlayerDlg::OnExit()
{
	RequestAppShutdown();
}

void CMediaPlayerDlg::OnTempoReset()
{
	// ラベルクリックでテンポを 100%(200) に戻す(og の既存処理を流用)
	if (og && ::IsWindow(og->GetSafeHwnd())) {
		og->OnTempoStatic();
		m_tempo.SetPos(og->m_tempo_sl.GetPos());
		tempo = 200;
		UpdateSoundAdjLabels();
	}
}

void CMediaPlayerDlg::OnPitchReset()
{
	if (og && ::IsWindow(og->GetSafeHwnd())) {
		og->OnPitchStatic();
		m_pitch.SetPos(og->m_pitch_sl.GetPos());
		pitch = 200;
		UpdateSoundAdjLabels();
	}
}

void CMediaPlayerDlg::OnSwitch()
{
	// mp 自身を破棄する処理(EnterFalcomMode)を mp のハンドラ内で直接呼ばず、og へ委ねる
	if (og && ::IsWindow(og->GetSafeHwnd()))
		og->PostMessage(WM_MP_ENTER_FALCOM, 0, 0);
}

void CMediaPlayerDlg::OnRenzoku()
{
	if (!pl) return;
	int st = m_renzoku.GetCheck() ? 1 : 0;
	pl->m_renzoku.SetCheck(st);
	pl->OnBnClickedCheck1();   // 既存処理(保存)
}

void CMediaPlayerDlg::OnLoop()
{
	if (!pl) return;
	int st = m_loop.GetCheck() ? 1 : 0;
	pl->m_loop.SetCheck(st);
	pl->OnBnClickedCheck4();   // 既存処理(保存)
}

void CMediaPlayerDlg::OnRandom()
{
	savedata.mpListRandom = m_random.GetCheck() ? 1 : 0;
	MpPersistSavedataQuick();
}

void CMediaPlayerDlg::SyncPlayXfadeUi(BOOL fromSavedata)
{
	if (fromSavedata) {
		if (m_xfade.GetSafeHwnd())
			m_xfade.SetCheck(savedata.play_xfade ? BST_CHECKED : BST_UNCHECKED);
		if (m_xfadeSec.GetSafeHwnd()) {
			CString s;
			s.Format(_T("%.2f"), (double)savedata.play_xfade_sec100 / 100.0);
			m_xfadeSec.SetWindowText(s);
		}
	}
	if (og && ::IsWindow(og->GetSafeHwnd())) {
		if (og->m_xfade.GetSafeHwnd())
			og->m_xfade.SetCheck(savedata.play_xfade ? BST_CHECKED : BST_UNCHECKED);
		if (og->m_xfadeSec.GetSafeHwnd()) {
			CString s;
			s.Format(_T("%.2f"), (double)savedata.play_xfade_sec100 / 100.0);
			og->m_xfadeSec.SetWindowText(s);
		}
	}
}

void CMediaPlayerDlg::OnPlayXfade()
{
	savedata.play_xfade = m_xfade.GetCheck() ? 1 : 0;
	TCHAR tmp_savedir[1024];
	_tgetcwd(tmp_savedir, 1000);
	DatArc_Chdir();
	CFile ab;
	if (ab.Open(UserDatNameW(), CFile::modeCreate | CFile::modeWrite | CFile::shareExclusive, NULL) == TRUE) {
		ab.Write(&savedata, sizeof(save));
		ab.Close();
		DatArc_Commit(UserDatNameW());
	}
	_tchdir(tmp_savedir);
	SyncPlayXfadeUi(TRUE);
}

void CMediaPlayerDlg::OnPlayXfadeSec()
{
	CString s;
	m_xfadeSec.GetWindowText(s);
	double sec = _tstof(s);
	if (sec < 0.1) sec = 0.1;
	if (sec > 120.0) sec = 120.0;
	savedata.play_xfade_sec100 = (int)(sec * 100.0 + 0.5);
	TCHAR tmp_savedir[1024];
	_tgetcwd(tmp_savedir, 1000);
	DatArc_Chdir();
	CFile ab;
	if (ab.Open(UserDatNameW(), CFile::modeCreate | CFile::modeWrite | CFile::shareExclusive, NULL) == TRUE) {
		ab.Write(&savedata, sizeof(save));
		ab.Close();
		DatArc_Commit(UserDatNameW());
	}
	_tchdir(tmp_savedir);
	SyncPlayXfadeUi(TRUE);
}

void CMediaPlayerDlg::OnDblclkList(NMHDR* pNMHDR, LRESULT* pResult)
{
	*pResult = 0;
	int sel = m_list.GetNextItem(-1, LVNI_SELECTED);
	if (sel >= 0)
		MP_PlayIndex(MpDispToPc(this, sel));
}

// pl のプレイリスト一覧コンボをそのままミラー(全項目 enabled / 論理=物理)
void CMediaPlayerDlg::ReloadPlaylistCombo()
{
	if (!pl || !::IsWindow(pl->m_listchange.GetSafeHwnd()) || !::IsWindow(m_plsel.GetSafeHwnd()))
		return;
	int n = pl->m_listchange.GetCount();
	m_plsel.ResetContent();
	for (int i = 0; i < n; i++) {
		CString s;
		pl->m_listchange.GetLBText(i, s);
		m_plsel.AddString(s);
	}
	m_plsel.SetCurSel(savedata.playlistnum);
	FixPlselDropList(m_plsel, MpPlselListRowH(hD2), MpPlselClosedH(hD2));
	m_lastComboCount = n;
}

void CMediaPlayerDlg::OnPlselDropdown()
{
	FixPlselDropList(m_plsel, MpPlselListRowH(hD2), MpPlselClosedH(hD2));
	ExpandPlselDropListPopup(m_plsel.GetSafeHwnd());
	PostMessage(WM_MP_PLSEL_EXPAND, 0, 0);
}

void CMediaPlayerDlg::OnEndModeSelchange()
{
	if (!m_endMode.GetSafeHwnd()) return;
	int s = m_endMode.GetCurSel();
	if (s < 0 || s > 3) s = 1;
	savedata.plEndMode = s;
	if (pl && ::IsWindow(pl->GetSafeHwnd()) && pl->m_endMode.GetSafeHwnd()) {
		if (!pl->m_endMode.GetDroppedState() && pl->m_endMode.GetCurSel() != s)
			pl->m_endMode.SetCurSel(s);
	}
	MpPersistSavedataQuick();
}

void CMediaPlayerDlg::OnEndModeDropdown()
{
	if (!m_endMode.GetSafeHwnd()) return;
	FixPlselDropList(m_endMode, MpPlselListRowH(hD2), MpPlselClosedH(hD2));
	ExpandPlselDropListPopup(m_endMode.GetSafeHwnd());
}

LRESULT CMediaPlayerDlg::OnPlselExpandPopup(WPARAM, LPARAM)
{
	if (!::IsWindow(m_plsel.GetSafeHwnd())) return 0;
	ExpandPlselDropListPopup(m_plsel.GetSafeHwnd());
	return 0;
}

// mp リストの選択状態を pl リストへ反映(上下移動/削除を pl の既存処理へ委譲するため)
void CMediaPlayerDlg::SyncSelectionToPlaylist()
{
	if (!pl || !::IsWindow(pl->m_lc.GetSafeHwnd())) return;
	for (int i = 0; i < pl->playcnt; i++)
		pl->m_lc.SetItemState(i, 0, LVIS_SELECTED);
	int n = m_list.GetItemCount();
	for (int i = 0; i < n; i++) {
		UINT st = m_list.GetItemState(i, LVIS_SELECTED);
		if (!(st & LVIS_SELECTED)) continue;
		int pcIdx = MpDispToPc(this, i);
		if (pcIdx >= 0 && pcIdx < pl->playcnt)
			pl->m_lc.SetItemState(pcIdx, LVIS_SELECTED, LVIS_SELECTED);
	}
}

extern BOOL changeflg;

void CMediaPlayerDlg::OnPlSel()
{
	if (!pl || !::IsWindow(pl->m_listchange.GetSafeHwnd())) return;
	if (pl->m_tempMode) return;
	int sel = m_plsel.GetCurSel();
	if (sel < 0) return;
	const int fileCnt = pl->GetPlaylistFileCount();
	if (sel == savedata.playlistnum && sel < fileCnt && pl->pc != NULL && pl->playcnt > 0)
		return;
	changeflg = TRUE;
	pl->m_listchange.SetCurSel(sel);
	changeflg = FALSE;
	pl->OnCbnSelchangeCombo1();
}

void CMediaPlayerDlg::OnPlRename()
{
	if (!pl) return;
	if (pl->m_tempMode) return;
	pl->OnBnClickedButton3();
	ReloadPlaylistCombo();
}

void CMediaPlayerDlg::OnPlDelete()
{
	if (!pl) return;
	if (pl->m_tempMode) return;
	pl->OnBnClickedPlaydelete();
	ReloadPlaylistCombo();
	RefreshList(TRUE);
}

// 選択行の並べ替え。mp リストの選択を基準に pl->pc を直接並べ替える。
// 旧実装は pl->m_lc(裏側の隠しリスト)の選択状態に依存していたため、
// 選択同期のズレや一番上/上ボタンの取り違え、OnSDOWN のヒープ範囲外書込みで
// 「位置がおかしい / 行が消える / 以降の曲が消える」不具合が発生していた。
// ここでは配列を直接操作し、再生インデックスと選択を確実に追従させる。
void CMediaPlayerDlg::MoveSelected(int mode)
{
	if (!pl || pl->pc == NULL || pl->playcnt <= 0) return;
	if (!::IsWindow(m_list.GetSafeHwnd())) return;
	const int n = pl->playcnt;

	// mp リストの選択フラグを取得(表示行→pc へマップ。フィルタ時も正しい)
	char* sel = (char*)calloc((size_t)n, 1);
	if (!sel) return;
	int selCount = 0;
	int k = -1;
	while ((k = m_list.GetNextItem(k, LVNI_SELECTED)) != -1) {
		int pcIdx = MpDispToPc(this, k);
		if (pcIdx >= 0 && pcIdx < n) { sel[pcIdx] = 1; selCount++; }
	}
	if (selCount == 0 || selCount == n) { free(sel); return; }  // 何もない/全選択は移動不要

	// arr[新しい位置] = 元のインデックス
	int* arr = (int*)malloc(sizeof(int) * (size_t)n);
	if (!arr) { free(sel); return; }
	int idx = 0;
	if (mode == 0) {                       // 一番上
		for (int i = 0; i < n; i++) if (sel[i]) arr[idx++] = i;
		for (int i = 0; i < n; i++) if (!sel[i]) arr[idx++] = i;
	} else if (mode == 3) {                // 一番下
		for (int i = 0; i < n; i++) if (!sel[i]) arr[idx++] = i;
		for (int i = 0; i < n; i++) if (sel[i]) arr[idx++] = i;
	} else {
		for (int i = 0; i < n; i++) arr[i] = i;
		if (mode == 1) {                   // 上へ1つ(選択ブロックは結合したまま)
			for (int i = 1; i < n; i++)
				if (sel[arr[i]] && !sel[arr[i - 1]]) { int t = arr[i]; arr[i] = arr[i - 1]; arr[i - 1] = t; }
		} else {                           // 下へ1つ
			for (int i = n - 2; i >= 0; i--)
				if (sel[arr[i]] && !sel[arr[i + 1]]) { int t = arr[i]; arr[i] = arr[i + 1]; arr[i + 1] = t; }
		}
	}

	BOOL changed = FALSE;
	for (int i = 0; i < n; i++) if (arr[i] != i) { changed = TRUE; break; }
	if (!changed) { free(arr); free(sel); return; }

	// 並べ替え後の pc を作成し、元→新の位置写像 pos を作る
	playlistdata0* np = (playlistdata0*)malloc(sizeof(playlistdata0) * (size_t)n);
	int* pos = (int*)malloc(sizeof(int) * (size_t)n);
	if (!np || !pos) { free(np); free(pos); free(arr); free(sel); return; }
	for (int i = 0; i < n; i++) { np[i] = pl->pc[arr[i]]; pos[arr[i]] = i; }   // 再生中アイコン等もそのまま追従
	memcpy(pl->pc, np, sizeof(playlistdata0) * (size_t)n);
	free(np);

	// 再生インデックスを追従
	if (plcnt >= 0 && plcnt < n) plcnt = pos[plcnt];
	if (pl->pnt >= 0 && pl->pnt < n) pl->pnt = pos[pl->pnt];
	if (pl->pnt1 >= 0 && pl->pnt1 < n) pl->pnt1 = pos[pl->pnt1];

	// 裏の pl->m_lc の選択も合わせておく(Falcom 画面との整合)
	if (::IsWindow(pl->m_lc.GetSafeHwnd())) {
		for (int i = 0; i < n; i++)
			pl->m_lc.SetItemState(i, sel[arr[i]] ? LVIS_SELECTED : 0, LVIS_SELECTED);
	}

	pl->Save();
	RefreshList(TRUE);

	// mp リストの選択を移動後の行へ追従させる
	int total = m_list.GetItemCount();
	for (int i = total - 1; i >= 0; i--)
		m_list.SetItemState(i, 0, LVIS_SELECTED | LVIS_FOCUSED);
	int firstSel = -1;
	for (int i = 0; i < n && i < total; i++) {
		if (sel[arr[i]]) {
			m_list.SetItemState(i, LVIS_SELECTED | (firstSel < 0 ? LVIS_FOCUSED : 0), LVIS_SELECTED | LVIS_FOCUSED);
			if (firstSel < 0) firstSel = i;
		}
	}
	if (firstSel >= 0) m_list.EnsureVisible(firstSel, FALSE);
	// FollowPlayingRow が選択を奪わないように、再生行の追従基準を更新しておく
	m_lastScroll = (pl->pnt >= 0 && pl->pnt < n) ? pl->pnt : firstSel;

	free(pos); free(arr); free(sel);
}

void CMediaPlayerDlg::OnMoveTop()
{
	MoveSelected(0);
}

void CMediaPlayerDlg::OnMoveUp()
{
	MoveSelected(1);
}

void CMediaPlayerDlg::OnMoveDown()
{
	MoveSelected(2);
}

void CMediaPlayerDlg::OnMoveBottom()
{
	MoveSelected(3);
}

void CMediaPlayerDlg::OnItemDel()
{
	if (!pl) return;
	std::vector<int> sel;
	pl->CollectSelectedIndices(sel);
	const int selCount = (int)sel.size();
	if (selCount <= 0) return;
	CString msg;
	if (selCount >= pl->playcnt && pl->playcnt > 0)
		msg = LL14(L"全件削除しますか？", L"Delete all items?", L"Tout supprimer ?", L"Eliminare tutto?", L"¿Eliminar todo?", L"모두 삭제할까요?", L"要全部删除吗？", L"حذف الكل؟", L"Удалить все?", L"Alles löschen?", L"Excluir todos?", L"Alles verwijderen?", L"Usunac wszystko?", L"Tümünü sil?");
	else if (selCount == 1)
		msg = LL14(L"削除しますか？", L"Delete?", L"Supprimer ?", L"Eliminare?", L"¿Eliminar?", L"삭제할까요?", L"要删除吗？", L"حذف؟", L"Удалить?", L"Löschen?", L"Excluir?", L"Verwijderen?", L"Usunac?", L"Sil?");
	else
		msg.Format(LL14(L"%d件削除しますか？", L"Delete %d items?", L"Supprimer %d ?", L"Eliminare %d?", L"¿Eliminar %d?", L"%d개 삭제할까요?", L"要删除 %d 项吗？", L"حذف %d؟", L"Удалить %d?", L"%d löschen?", L"Excluir %d?", L"%d verwijderen?", L"Usunac %d?", L"%d öğeyi sil?"), selCount);
	LPCTSTR cap = AfxGetAppName();
	if (!cap || !cap[0])
		cap = _T("ogg");
	if (MessageBox(msg, cap, MB_YESNO | MB_ICONQUESTION | MB_SETFOREGROUND) != IDYES)
		return;
	pl->DelByIndices(sel);
	RefreshList(TRUE);
}

void CMediaPlayerDlg::OnSupe()
{
	if (og && ::IsWindow(og->m_supe.GetSafeHwnd())) {
		int st = (m_supe.GetCheck() == BST_CHECKED) ? 1 : 0;
		og->m_supe.SetCheck(st);
	}
	SyncPushToggleButtons();
}

void CMediaPlayerDlg::OnSt()
{
	if (og && ::IsWindow(og->m_st.GetSafeHwnd())) {
		int st = (m_st.GetCheck() == BST_CHECKED) ? 1 : 0;
		og->m_st.SetCheck(st);
	}
	SyncPushToggleButtons();
}

void CMediaPlayerDlg::OnPrompt()
{
	MpTogglePromptDialog(this);
	SyncPushToggleButtons();
}

void CMediaPlayerDlg::OnCmdRoll()
{
	MpToggleCommandRollDialog(this);
	SyncPushToggleButtons();
}

void CMediaPlayerDlg::OnM3uExport()
{
	if (!pl || pl->playcnt <= 0) {
		AfxMessageBox(LL14(L"書き出す曲がありません。", L"No tracks to export.", L"Aucune piste.", L"Nessuna traccia.", L"Sin pistas.", L"내보낼 곡이 없습니다.", L"没有可导出的曲目。", L"لا مقاطع.", L"Нет треков.", L"Keine Titel.", L"Sem faixas.", L"Geen nummers.", L"Brak utworów.", L"Disa aktarilacak parça yok."));
		return;
	}
	CFileDialog fd(FALSE, _T("m3u"), _T("playlist.m3u"),
		OFN_HIDEREADONLY | OFN_OVERWRITEPROMPT,
		LL14(L"M3U プレイリスト (*.m3u)|*.m3u|UTF-8 M3U (*.m3u8)|*.m3u8|すべて (*.*)|*.*||",
			L"M3U playlist (*.m3u)|*.m3u|UTF-8 M3U (*.m3u8)|*.m3u8|All (*.*)|*.*||",
			L"Liste M3U (*.m3u)|*.m3u|UTF-8 M3U (*.m3u8)|*.m3u8|Tous (*.*)|*.*||",
			L"Playlist M3U (*.m3u)|*.m3u|UTF-8 M3U (*.m3u8)|*.m3u8|Tutti (*.*)|*.*||",
			L"Lista M3U (*.m3u)|*.m3u|UTF-8 M3U (*.m3u8)|*.m3u8|Todos (*.*)|*.*||",
			L"M3U 재생목록 (*.m3u)|*.m3u|UTF-8 M3U (*.m3u8)|*.m3u8|모든 (*.*)|*.*||",
			L"M3U 播放列表 (*.m3u)|*.m3u|UTF-8 M3U (*.m3u8)|*.m3u8|全部 (*.*)|*.*||",
			L"قوائم M3U (*.m3u)|*.m3u|UTF-8 M3U (*.m3u8)|*.m3u8|الكل (*.*)|*.*||",
			L"Плейлист M3U (*.m3u)|*.m3u|UTF-8 M3U (*.m3u8)|*.m3u8|Все (*.*)|*.*||",
			L"M3U-Playlist (*.m3u)|*.m3u|UTF-8 M3U (*.m3u8)|*.m3u8|Alle (*.*)|*.*||",
			L"Lista M3U (*.m3u)|*.m3u|UTF-8 M3U (*.m3u8)|*.m3u8|Todos (*.*)|*.*||",
			L"M3U-playlist (*.m3u)|*.m3u|UTF-8 M3U (*.m3u8)|*.m3u8|Alle (*.*)|*.*||",
			L"Lista M3U (*.m3u)|*.m3u|UTF-8 M3U (*.m3u8)|*.m3u8|Wszystkie (*.*)|*.*||",
			L"M3U listesi (*.m3u)|*.m3u|UTF-8 M3U (*.m3u8)|*.m3u8|Tumu (*.*)|*.*||"),
		this);
	if (fd.DoModal() != IDOK) return;
	CString ext = fd.GetFileExt(); ext.MakeLower();
	// .m3u も UTF-8 BOM で出力(日本語パス/曲名を正しく保持)。.m3u8 も同様。
	BOOL utf8 = TRUE;
	UNREFERENCED_PARAMETER(ext);
	if (!MpExportPlaylistM3U(fd.GetPathName(), utf8))
		AfxMessageBox(LL14(L"書き出しに失敗しました。", L"Export failed.", L"Échec export.", L"Esportazione fallita.", L"Error al exportar.", L"내보내기 실패.", L"导出失败。", L"فشل التصدير.", L"Ошибка экспорта.", L"Export fehlgeschlagen.", L"Falha na exportacao.", L"Exporteren mislukt.", L"Eksport nieudany.", L"Disa aktarma başarısız."));
}

void CMediaPlayerDlg::OnM3uImport()
{
	MpShowM3uImportDialog(this);
}

BOOL CMediaPlayerDlg::OnCommand(WPARAM wParam, LPARAM lParam)
{
	if (HIWORD(wParam) == THBN_CLICKED) {
		UINT id = LOWORD(wParam);
		if (id == 0) OnPlay();
		else if (id == 1) OnPauseBtn();
		else if (id == 2) OnStopBtn();
		else if (id == 3) OnNext();
		return TRUE;
	}
	const UINT cmd = LOWORD(wParam);
	if (MpFeatHandleKeyMenuCmd(cmd)) return TRUE;
	if (MpFeatHandleChapterMenuCmd(cmd, GetSelectedPcIndex())) return TRUE;
	if (cmd == ID_MP_FOCUS_MODE) {
		MpFeatApplyFocusMode(this, savedata.mpFocusMode ? FALSE : TRUE);
		MpPersistSavedataQuick();
		return TRUE;
	}
	if (cmd == ID_MP_CONFIRM_DANGER) {
		savedata.confirmDanger = savedata.confirmDanger ? 0 : 1;
		MpPersistSavedataQuick();
		return TRUE;
	}
	if (cmd == ID_MP_LIVE_SET_REC) {
		MpFeatLiveSetRecordStart(this);
		return TRUE;
	}
	if (cmd == ID_MP_NOWPLAYING_FILE) {
		savedata.mpNowPlayingFile = savedata.mpNowPlayingFile ? 0 : 1;
		if (savedata.mpNowPlayingFile) MpFeatWriteNowPlaying();
		MpPersistSavedataQuick();
		return TRUE;
	}
	if (cmd == ID_MP_MIDI_LEARN) {
		savedata.mpMidiLearn = savedata.mpMidiLearn ? 0 : 1;
		MpPersistSavedataQuick();
		return TRUE;
	}
	if (cmd == ID_MP_MIRROR_CUE) {
		savedata.mpMirrorCueMode = savedata.mpMirrorCueMode ? 0 : 1;
		MpPersistSavedataQuick();
		return TRUE;
	}
	if (cmd == ID_MP_PHRASE_SNAP) {
		savedata.mpPhraseSnapBeat = savedata.mpPhraseSnapBeat ? 0 : 1;
		MpPersistSavedataQuick();
		return TRUE;
	}
	if (cmd >= ID_MP_TRANS_PRE_0 && cmd <= ID_MP_TRANS_PRE_2) {
		savedata.mpTransPreset = (int)(cmd - ID_MP_TRANS_PRE_0);
		// プリセット: EQ ハイパス気味 / ローカット / クロスフェード秒
		if (savedata.mpTransPreset == 0) {
			savedata.wav_export_xfade_sec = 4.f;
			savedata.eq[0] = 70; savedata.eq[1] = 80; // 低域下げスイープ開始相当
		} else if (savedata.mpTransPreset == 1) {
			savedata.wav_export_xfade_sec = 8.f;
			savedata.eq[18] = 60; // フィルタ寄り
		} else {
			savedata.wav_export_xfade_sec = 2.f;
		}
		MpPersistSavedataQuick();
		MessageBox(LL14(L"次曲へトランジション設定を適用しました（クロスフェード秒・EQヒント）。",
			L"Transition preset applied for next track (xfade sec / EQ hint).",
			L"Preset transition applique.", L"Preset transizione applicato.", L"Preset de transicion aplicado.",
			L"다음 곡 전환 프리셋 적용.", L"已将过渡预设应用到下一曲。", L"تم تطبيق إعداد الانتقال.",
			L"Пресет перехода применён.", L"Übergangs-Preset angewendet.", L"Preset de transicao aplicado.",
			L"Overgangs-preset toegepast.", L"Preset przejscia zastosowany.", L"Gecis onayari uygulandi."),
			LL14(L"トランジション", L"Transition", L"Transition", L"Transizione", L"Transicion", L"전환", L"过渡", L"انتقال", L"Переход", L"Übergang", L"Transicao", L"Overgang", L"Przejscie", L"Gecis"),
			MB_OK | MB_ICONINFORMATION);
		return TRUE;
	}
	if (cmd >= ID_MP_LAYOUT_SAVE0 && cmd < ID_MP_LAYOUT_SAVE0 + 3) {
		const int slot = (int)(cmd - ID_MP_LAYOUT_SAVE0);
		CRect wr; GetWindowRect(&wr);
		savedata.mpLayoutX[slot] = wr.left;
		savedata.mpLayoutY[slot] = wr.top;
		savedata.mpLayoutW[slot] = wr.Width();
		savedata.mpLayoutH[slot] = wr.Height();
		savedata.mpLayoutFlags[slot] = savedata.mpBotToolsFlags;
		savedata.mpLayoutPreset = slot;
		MpPersistSavedataQuick();
		return TRUE;
	}
	if (cmd >= ID_MP_LAYOUT_LOAD0 && cmd < ID_MP_LAYOUT_LOAD0 + 3) {
		const int slot = (int)(cmd - ID_MP_LAYOUT_LOAD0);
		if (savedata.mpLayoutW[slot] > 100 && savedata.mpLayoutH[slot] > 100) {
			SetWindowPos(NULL, savedata.mpLayoutX[slot], savedata.mpLayoutY[slot],
				savedata.mpLayoutW[slot], savedata.mpLayoutH[slot], SWP_NOZORDER);
			savedata.mpBotToolsFlags = savedata.mpLayoutFlags[slot];
			savedata.mpLayoutPreset = slot;
			DoLayout();
			MpPersistSavedataQuick();
		}
		return TRUE;
	}
	if (cmd == ID_MP_WEEKLY_SUMMARY) {
		int plays = 0;
		FILETIME newest = {};
		for (int i = 0; pl && i < pl->playcnt; ++i) {
			plays += ProAudio_GetPlayCount(MpCurListName(), pl->pc[i].fol, pl->pc[i].sub, pl->pc[i].ret2);
			FILETIME ft;
			if (ProAudio_GetLastPlay(MpCurListName(), pl->pc[i].fol, pl->pc[i].sub, pl->pc[i].ret2, ft)) {
				if (CompareFileTime(&ft, &newest) > 0) newest = ft;
			}
		}
		CString msg;
		msg.Format(LL14(L"プレイリスト再生回数合計: %d\n（簡易週次サマリ）",
			L"Total playlist play count: %d\n(simple weekly summary)",
			L"Total lectures: %d", L"Totale riproduzioni: %d", L"Total reproducciónes: %d",
			L"재생 횟수 합계: %d", L"播放次数合计: %d", L"إجمالي التشغيل: %d",
			L"Сумма проигрываний: %d", L"Summe Wiedergaben: %d", L"Total de plays: %d",
			L"Totaal plays: %d", L"Suma odtwórzen: %d", L"Toplam çalma: %d"), plays);
		MessageBox(msg, LL14(L"週次サマリ", L"Weekly summary", L"Resume hebdo", L"Riepilogo settimanale", L"Resumen semanal",
			L"주간 요약", L"周汇总", L"ملخص أسبوعي", L"Недельная сводка", L"Wochenübersicht", L"Resumo semanal", L"Weekoverzicht", L"Podsumowanie tygodnia", L"Haftalik ozet"), MB_OK);
		return TRUE;
	}
	if (cmd == ID_MP_AAC_PROF0 || cmd == ID_MP_AAC_PROF1 || cmd == ID_MP_AAC_PROF2) {
		savedata.mpAacProfile = (int)(cmd - ID_MP_AAC_PROF0);
		MpPersistSavedataQuick();
		return TRUE;
	}
	if (cmd == ID_MP_PRACTICE_LOG) {
		CString path;
		TCHAR dir[MAX_PATH] = {};
		if (::GetModuleFileName(NULL, dir, MAX_PATH)) {
			CString base(dir);
			const int slash = base.ReverseFind(_T('\\'));
			if (slash >= 0) base = base.Left(slash + 1);
			path = base + L"practice_log.txt";
			CString line;
			line.Format(L"%d%% tempo, loops=%d\r\n", (int)TempoPercentFromPos(tempo), m_abLoopCount);
			CFile f;
			if (f.Open(path, CFile::modeCreate | CFile::modeNoTruncate | CFile::modeWrite | CFile::shareDenyWrite, NULL) == TRUE) {
				f.SeekToEnd();
				const CStringA a((LPCSTR)CW2A(line, CP_UTF8));
				f.Write((LPCSTR)a, a.GetLength());
				f.Close();
			}
		}
		return TRUE;
	}
	if (cmd == ID_MP_PRACTICE_PACK) {
		OnAbPackExport();
		return TRUE;
	}
	return CCustomBlurDialogExBase::OnCommand(wParam, lParam);
}

void CMediaPlayerDlg::OnTip()
{
	if (pl && ::IsWindow(pl->m_tool.GetSafeHwnd()))
		pl->m_tool.SetCheck(m_tip.GetCheck() ? 1 : 0);   // pl のタイマーが反映
	ApplyListTooltipState();   // m_list にも即時反映
}

void CMediaPlayerDlg::OnMini()
{
	if (pl && ::IsWindow(pl->m_saisyo.GetSafeHwnd()))
		pl->m_saisyo.SetCheck(m_mini.GetCheck() ? 1 : 0);
}

void CMediaPlayerDlg::OnSaveMp3()
{
	if (!pl) return;
	pl->m_save_mp3.SetCheck(m_savemp3.GetCheck() ? 1 : 0);
	pl->OnBnClickedCheck6mp3();   // savedata へ保存(既存処理)
}

void CMediaPlayerDlg::OnSaveDs()
{
	if (!pl) return;
	pl->m_save_kpi.SetCheck(m_saveds.GetCheck() ? 1 : 0);
	pl->OnBnClickedCheck7dshow();
}

void CMediaPlayerDlg::OnSaveWav()
{
	if (!og || !::IsWindow(og->GetSafeHwnd())) return;
	og->m_c2.SetCheck(m_savewav.GetCheck() ? 1 : 0);
}

void CMediaPlayerDlg::OnCbnSelchangeMicDev()
{
	AudioMicDevApplyFromCombo(m_micdev);
}

void CMediaPlayerDlg::OnMicDevRefresh()
{
	AudioDevRebuildAll();
}

void CMediaPlayerDlg::OnCbnSelchangeLoopDev()
{
	AudioLoopDevApplyFromCombo(m_loopdev);
}

void CMediaPlayerDlg::OnLoopDevRefresh()
{
	AudioDevRebuildAll();
}

void CMediaPlayerDlg::OnAudioDevMenuRange(UINT nID)
{
	if (!AudioMicDevHandleMenuCmd(nID))
		AudioLoopDevHandleMenuCmd(nID);
}

void CMediaPlayerDlg::OnMicMix()
{
	savedata.mic_mix = (m_micmix.GetCheck() == BST_CHECKED) ? 1 : 0;
	if (og && ::IsWindow(og->GetSafeHwnd())) {
		if (og->m_micmix.GetSafeHwnd())
			og->m_micmix.SetCheck(savedata.mic_mix ? BST_CHECKED : BST_UNCHECKED);
		og->OnMicMixCheck();
	} else {
		MpPersistSavedataQuick();
	}
}

void CMediaPlayerDlg::OnVcApply()
{
	savedata.vc_mic_apply = (m_vcApply.GetCheck() == BST_CHECKED) ? 1 : 0;
	MpPersistSavedataQuick();
}

void CMediaPlayerDlg::OnVcOpen()
{
	OpenVoiceChangerModeless(this);
}

void CMediaPlayerDlg::OnMicMixMenuToggle()
{
	savedata.mic_mix = savedata.mic_mix ? 0 : 1;
	if (m_micmix.GetSafeHwnd())
		m_micmix.SetCheck(savedata.mic_mix ? BST_CHECKED : BST_UNCHECKED);
	if (og && ::IsWindow(og->GetSafeHwnd())) {
		if (og->m_micmix.GetSafeHwnd())
			og->m_micmix.SetCheck(savedata.mic_mix ? BST_CHECKED : BST_UNCHECKED);
		og->OnMicMixCheck();
	} else {
		MpPersistSavedataQuick();
	}
}

void CMediaPlayerDlg::OnMicLevRelease(NMHDR*, LRESULT* pResult)
{
	if (pResult) *pResult = 0;
	int lv = m_miclev.GetPos();
	if (lv < 0) lv = 0;
	if (lv > 200) lv = 200;
	savedata.mic_mix_level = lv;
	if (og && ::IsWindow(og->GetSafeHwnd()) && og->m_miclev.GetSafeHwnd()) {
		og->m_miclev.SetPos(lv);
		og->ApplyMicMixLevelLabel();
	}
	MpPersistSavedataQuick();
}

void CMediaPlayerDlg::OnRecord()
{
	OpenDeviceRecordModeless(this);
}

void CMediaPlayerDlg::OnCapture()
{
	OpenScreenCaptureModeless(this);
}

void CMediaPlayerDlg::OnBotSleep()
{
	CCustomPopupMenu menu;
	menu.SetAeroMode(FALSE);
	menu.SetSkipChrome(TRUE);
	menu.AddCommand(ID_MP_SLEEP_15,
		LL14(L"15 分", L"15 min", L"15 min", L"15 min", L"15 min", L"15분", L"15 分钟", L"15 د", L"15 мин", L"15 Min", L"15 min", L"15 min", L"15 min", L"15 dk"),
		LL14(L"15分後に再生を停止します", L"Stop playback after 15 minutes", L"Arrête la lecture après 15 min", L"Ferma la riproduzione dopo 15 min", L"Detiene la reproducción tras 15 min", L"15분 후 재생을 중지합니다", L"15 分钟后停止播放", L"يوقف التشغيل بعد 15 دقيقة", L"Остановить воспроизведение через 15 мин", L"Wiedergabe nach 15 Min stoppen", L"Para a reprodução após 15 min", L"Stopt afspelen na 15 min", L"Zatrzymaj odtwarzanie po 15 min", L"15 dk sonra çalmayi durdurur"));
	menu.AddCommand(ID_MP_SLEEP_30,
		LL14(L"30 分", L"30 min", L"30 min", L"30 min", L"30 min", L"30분", L"30 分钟", L"30 د", L"30 мин", L"30 Min", L"30 min", L"30 min", L"30 min", L"30 dk"),
		LL14(L"30分後に再生を停止します", L"Stop playback after 30 minutes", L"Arrête la lecture après 30 min", L"Ferma la riproduzione dopo 30 min", L"Detiene la reproducción tras 30 min", L"30분 후 재생을 중지합니다", L"30 分钟后停止播放", L"يوقف التشغيل بعد 30 دقيقة", L"Остановить воспроизведение через 30 мин", L"Wiedergabe nach 30 Min stoppen", L"Para a reprodução após 30 min", L"Stopt afspelen na 30 min", L"Zatrzymaj odtwarzanie po 30 min", L"30 dk sonra çalmayi durdurur"));
	menu.AddCommand(ID_MP_SLEEP_60,
		LL14(L"60 分", L"60 min", L"60 min", L"60 min", L"60 min", L"60분", L"60 分钟", L"60 د", L"60 мин", L"60 Min", L"60 min", L"60 min", L"60 min", L"60 dk"),
		LL14(L"60分後に再生を停止します", L"Stop playback after 60 minutes", L"Arrête la lecture après 60 min", L"Ferma la riproduzione dopo 60 min", L"Detiene la reproducción tras 60 min", L"60분 후 재생을 중지합니다", L"60 分钟后停止播放", L"يوقف التشغيل بعد 60 دقيقة", L"Остановить воспроизведение через 60 мин", L"Wiedergabe nach 60 Min stoppen", L"Para a reprodução após 60 min", L"Stopt afspelen na 60 min", L"Zatrzymaj odtwarzanie po 60 min", L"60 dk sonra çalmayi durdurur"));
	menu.AddCommand(ID_MP_SLEEP_CUSTOM,
		LL14(L"カスタム…", L"Custom…", L"Perso…", L"Personalizzato…", L"Personalizado…",
			L"사용자…", L"自定义…", L"مخصص…", L"Своё…", L"Eigene…",
			L"Personalizado…", L"Aangepast…", L"Wlasne…", L"Ozel…"),
			LL14(L"分単位でスリープ時間を指定します（1〜240）", L"Set a custom sleep time in minutes (1–240)", L"Definir une durée personnalisee (1–240 min)", L"Imposta durata personalizzata (1–240 min)", L"Definir tiempo personalizado (1–240 min)", L"분 단위로 슬립 시간 지정(1–240)", L"自定义睡眠分钟数（1–240）", L"تعيين مدة نوم مخصصة (1–240)", L"Задать своё время сна (1–240 мин)", L"Eigene Schlafzeit in Minuten (1–240)", L"Definir sono personalizado (1–240 min)", L"Aangepaste slaaptijd in minuten (1–240)", L"Ustaw wlasny czas snu (1–240 min)", L"Ozel uyku suresi (1–240 dk)"));
	menu.AddSeparator();
	menu.AddCommand(ID_MP_SLEEP_OFF,
		LL14(L"スリープ解除", L"Sleep off", L"Veille off", L"Sospensione off", L"Suspensión off",
			L"슬립 해제", L"关闭睡眠", L"إيقاف النوم", L"Сон выкл", L"Schlaf aus",
			L"Sono off", L"Slaap uit", L"Sen wyl", L"Uyku kapat"),
			LL14(L"スリープタイマーを解除して通常再生に戻します", L"Cancel the sleep timer and keep playing", L"Annuler la minuterie de veille", L"Annulla il timer sleep", L"Cancelar el temporizador de sueño", L"슬립 타이머를 해제합니다", L"取消睡眠定时器", L"إلغاء مؤقت النوم", L"Отменить таймер сна", L"Schlaf-Timer abschalten", L"Cancelar o temporizador de sono", L"Slaaptimer uitzetten", L"Wylacz timer snu", L"Uyku zamanlayicisini kapat"));
	CRect r;
	if (m_botSleep.GetSafeHwnd())
		m_botSleep.GetWindowRect(&r);
	else
		GetCursorPos(&r.TopLeft());
	const UINT cmd = menu.Track(CPoint(r.left, r.bottom), this);
	if (cmd)
		PostMessage(WM_COMMAND, cmd);
}

void CMediaPlayerDlg::EnsureBotToolsFlags()
{
	const int beforeRev = savedata.mpBotToolsRev;
	const int beforeFl = savedata.mpBotToolsFlags;
	const int beforeIn = savedata.mpBotToolsInited;
	MpBotToolsMigrate();
	if (beforeRev != savedata.mpBotToolsRev || beforeFl != savedata.mpBotToolsFlags || beforeIn != savedata.mpBotToolsInited)
		MpPersistSavedataQuick();
}

void CMediaPlayerDlg::ToggleBotVisFlag(int bit)
{
	if (bit == 0) return;
	EnsureBotToolsFlags();
	savedata.mpBotToolsFlags ^= bit;
	MpPersistSavedataQuick();
	m_mpBotShort = -1;
	DoLayout();
}

void CMediaPlayerDlg::OnBotVisDj() { ToggleBotVisFlag(1); }
void CMediaPlayerDlg::OnBotVisTag() { ToggleBotVisFlag(2); }
void CMediaPlayerDlg::OnBotVisBpm() { ToggleBotVisFlag(4); }
void CMediaPlayerDlg::OnBotVisSleep() { ToggleBotVisFlag(8); }
void CMediaPlayerDlg::OnBotVisMirror() { ToggleBotVisFlag(16); }
void CMediaPlayerDlg::OnBotVisSsViz() { ToggleBotVisFlag(32); }
void CMediaPlayerDlg::OnBotVisAlarm() { ToggleBotVisFlag(64); }
void CMediaPlayerDlg::OnBotVisRemote() { ToggleBotVisFlag(128); }
void CMediaPlayerDlg::OnBotVisMaze() { ToggleBotVisFlag(kMpBotOmake); }
void CMediaPlayerDlg::OnBotVisVst() { ToggleBotVisFlag(kMpBotVst); }
void CMediaPlayerDlg::OnBotVisRec() { ToggleBotVisFlag(kMpBotRec); }
void CMediaPlayerDlg::OnBotVisCap() { ToggleBotVisFlag(kMpBotCap); }
void CMediaPlayerDlg::OnBotVisRairaX() { ToggleBotVisFlag(kMpBotRairaX); }
void CMediaPlayerDlg::OnBotVisSasami() { ToggleBotVisFlag(kMpBotSasami); }
void CMediaPlayerDlg::OnBotVisMidi() { ToggleBotVisFlag(kMpBotMidi); }
void CMediaPlayerDlg::OnBotVisCd() { ToggleBotVisFlag(kMpBotCd); }
void CMediaPlayerDlg::OnBotVisSet() { ToggleBotVisFlag(kMpBotSettings); }
void CMediaPlayerDlg::OnBotVisFolder() { ToggleBotVisFlag(kMpBotFolder); }
void CMediaPlayerDlg::OnBotVisLrc() { ToggleBotVisFlag(kMpBotLyrics); }
void CMediaPlayerDlg::OnBotVisEq() { ToggleBotVisFlag(kMpBotEq); }

void CMediaPlayerDlg::OnSaveParam()
{
	savedata.saveSongParams = m_saveparam.GetCheck() ? 1 : 0;
	// チェック状態はすぐ .dat へ(再起動でフラグが消えるとツールチップも出ない)
	MpPersistSavedataQuick();
	// ON: ★付きなら保存パラメータを読んで反映 / OFF: 現行値をその曲へ保存反映
	SongParams_Sync(false);
}

void CMediaPlayerDlg::OnResetData()
{
	CString msg = LL14(
		L"曲ごとに保存した設定をすべて削除し、音量・EQ など各種パラメータを初期状態に戻します。よろしいですか？",
		L"Delete all per-song saved settings and reset volume, EQ and other parameters to defaults. Continue?",
		L"Supprimer tous les réglages par morceau et réinitialiser les paramètres ?",
		L"Eliminare tutte le impostazioni per brano e ripristinare i parametri?",
		L"¿Eliminar todos los ajustes por pista y restablecer los parámetros?",
		L"곡별 저장 설정을 모두 삭제하고 볼륨·EQ 등 파라미터를 초기화합니다. 계속할까요?",
		L"删除所有逐曲保存的设置，并将音量、EQ等参数重置为默认。是否继续？",
		L"حذف كل الإعدادات المحفوظة لكل أغنية وإعادة الضبط؟",
		L"Удалить все сохранённые настройки для треков и сбросить параметры?",
		L"Alle pro-Titel-Einstellungen löschen und Parameter zurücksetzen?",
		L"Excluir todas as configurações por faixa e redefinir os parametros?",
		L"Alle per-nummer-instellingen verwijderen en parameters resetten?",
		L"Usunąć wszystkie ustawienia na utwór i zresetować parametry?",
		L"Tüm parça ayarlarını silip parametreleri sıfırlansın mı?");
	if (savedata.confirmDanger) {
		if (!MpFeatConfirmDanger(GetSafeHwnd(), msg))
			return;
	}

	// 保存ファイルとメモリ内テーブルを破棄
	SongParams_ResetAll();

	// ライブのパラメータを既定へ: DS音量50% / 拡張音量100% / その他デフォルト
	SongParam d;
	ZeroMemory(&d, sizeof(d));
	d.dsvol = -249;       // 50%
	d.kakuVol = 100;      // 100%
	d.pitchPos = 200;     // 100%
	d.tempoPos = 200;     // 100%
	for (int i = 0; i < 20; i++) d.eq[i] = 100; // フラット/中立
	d.eqsoundenv = 0;
	d.eqsoundeq = 0;
	d.eqsoundeffect = 50; // 環境のかかり具合 既定
	d.eq_reverb = 0;
	d.eq_chorus = 0;
	d.eq_delay = 0;
	d.analyzerspecstyle = 0;
	SongParams_ApplyEntryToMain(d);
}

void CMediaPlayerDlg::OnKaisuuKillFocus()
{
	if (!og || !::IsWindow(og->GetSafeHwnd())) return;
	CString s;
	m_kaisuu.GetWindowText(s);
	s.Trim();
	__int64 n = s.IsEmpty() ? 0 : _tstoi64(s);
	if (n < -1) n = -1;
	savedata.loopKaisuu = n;
	if (n <= 0) savedata.kaisuu = 0;
	else if (n > 2147483647) savedata.kaisuu = 2147483647;
	else savedata.kaisuu = (int)n;
	if (n > 0) {
		s.Format(_T("%I64d"), n);
		m_kaisuu.SetWindowText(s);
	}
	og->m_kaisuu.SetWindowText(s);
	MpPersistSavedataQuick();
}

// リスト右クリック: 詳細編集 / WAV保存 / 削除 / 記憶パラメータ削除 / 他リスト移動・コピー / 存在しないファイル削除
void CMediaPlayerDlg::OnRclickList(NMHDR* pNMHDR, LRESULT* pResult)
{
	*pResult = 0;
	if (!pl) return;
	CPoint pt;
	::GetCursorPos(&pt);
	CPoint clientPt = pt;
	m_list.ScreenToClient(&clientPt);
	const int hit = m_list.HitTest(clientPt, NULL);
	if (hit >= 0 && !(m_list.GetItemState(hit, LVIS_SELECTED) & LVIS_SELECTED)) {
		const int n = m_list.GetItemCount();
		for (int i = 0; i < n; ++i)
			m_list.SetItemState(i, 0, LVIS_SELECTED);
		m_list.SetItemState(hit, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
	}
	SyncSelectionToPlaylist();
	if (hit >= 0)
		pl->m_ctxHit = MpDispToPc(this, hit);
	const int cmd = pl->ShowTrackContextMenu(pt, this);
	if (cmd == 0) return;
	if (IsSeekExtrasCommand((UINT)cmd)) {
		SendMessage(WM_COMMAND, (WPARAM)cmd, 0);
		return;
	}
	if (cmd == PL_CTX_MICMIX) {
		savedata.mic_mix = savedata.mic_mix ? 0 : 1;
		if (m_micmix.GetSafeHwnd())
			m_micmix.SetCheck(savedata.mic_mix ? BST_CHECKED : BST_UNCHECKED);
		OnMicMix();
		return;
	}
	if (cmd == PL_CTX_AB_SET_A) { OnAbSetA(); return; }
	if (cmd == PL_CTX_AB_SET_B) { OnAbSetB(); return; }
	if (cmd == PL_CTX_AB_CLEAR) { OnAbClear(); return; }
	if (cmd == PL_CTX_SORT_NAME) { OnSortName(); return; }
	if (cmd == PL_CTX_SORT_ART) { OnSortArt(); return; }
	if (cmd == PL_CTX_SORT_ALB) { OnSortAlb(); return; }
	if (cmd == PL_CTX_SORT_TIME) { OnSortTime(); return; }
	if (cmd == PL_CTX_ADD_FOLDER) { OnAddFolder(); return; }
	if (cmd == PL_CTX_EDIT_SELALL) { OnEditSelAll(); return; }
	if (cmd == PL_CTX_EDIT_COPY) { OnEditCopy(); return; }
	if (cmd == PL_CTX_EDIT_CUT) { OnEditCut(); return; }
	if (cmd == PL_CTX_EDIT_PASTE) { OnEditPaste(); return; }
	if (cmd == PL_CTX_EDIT_REDO) { OnEditRedo(); return; }
	if (cmd == PL_CTX_COPY_TITLEART) {
		int sel = m_list.GetNextItem(-1, LVNI_SELECTED);
		int i = MpDispToPc(this, sel);
		if (pl && i >= 0 && i < pl->playcnt) {
			CString s; s.Format(_T("%s - %s"), pl->pc[i].name, pl->pc[i].art);
			if (OpenClipboard()) {
				EmptyClipboard();
				size_t bytes = ((size_t)s.GetLength() + 1) * sizeof(TCHAR);
				HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, bytes);
				if (h) {
					memcpy(GlobalLock(h), (LPCTSTR)s, bytes);
					GlobalUnlock(h);
#ifdef _UNICODE
					SetClipboardData(CF_UNICODETEXT, h);
#else
					SetClipboardData(CF_TEXT, h);
#endif
				}
				CloseClipboard();
			}
		}
		return;
	}
	if (cmd == PL_CTX_TAG_EDIT) {
		OpenTagEditForSelection();
		return;
	}
	if (cmd == PL_CTX_TAG_BATCH) {
		OpenTagBatchForSelection();
		return;
	}
	if (cmd == PL_CTX_MB_AUTOTAG) { OnMbAutotag(); return; }
	if (cmd == PL_CTX_BPM) { OnMpBpmDetect(); return; }
	if (cmd == PL_CTX_BPM_CAND1) { OnMpBpmCand1(); return; }
	if (cmd == PL_CTX_BPM_CAND2) { OnMpBpmCand2(); return; }
	if (cmd == PL_CTX_BPM_CAND3) { OnMpBpmCand3(); return; }
	if (cmd == PL_CTX_NORM_SCAN) { OnNormScan(); return; }
	if (cmd == PL_CTX_EXPORT_AB) { OnExportAbNow(); return; }
	if (cmd == PL_CTX_SSVIZ) { OnMpSsViz(); return; }
	if (cmd == PL_CTX_DESK_LRC) { OnDeskLrcToggle(); return; }
	if (cmd == PL_CTX_DUPES) { OnDupesScan(); return; }
	if (cmd == PL_CTX_FOLDER_SYNC) { OnFolderSyncDiff(); return; }
	if (cmd == PL_CTX_QUEUE_ADD) { OnQueueAdd(); return; }
	if (cmd == PL_CTX_QUEUE_PLAYNEXT) { OnQueuePlayNext(); return; }
	if (cmd == PL_CTX_QUEUE_CLEAR) { OnQueueClear(); return; }
	if (MpFeatHandleChapterMenuCmd((UINT)cmd, GetSelectedPcIndex())) return;
	pl->HandleTrackContextCmd(cmd);
}

void CMediaPlayerDlg::OnClickList(NMHDR* pNMHDR, LRESULT* pResult)
{
	*pResult = 0;
	LPNMITEMACTIVATE p = reinterpret_cast<LPNMITEMACTIVATE>(pNMHDR);
	if (!p || p->iItem < 0) return;
	if (p->iSubItem == 1)
		CycleRatingForDisp(p->iItem);
}

// リストでの DELETE キー押下: 選択曲を削除（プレイリスト本体の Del を流用）
void CMediaPlayerDlg::OnKeydownList(NMHDR* pNMHDR, LRESULT* pResult)
{
	LPNMLVKEYDOWN pLVKeyDown = reinterpret_cast<LPNMLVKEYDOWN>(pNMHDR);
	*pResult = 0;
	if (!pl) return;
	if (pLVKeyDown && pLVKeyDown->wVKey == VK_DELETE) {
		pl->Del();
		RefreshList(TRUE);
	}
}

// あいまい検索: pl のキーワード欄へ転記して pl の検索処理を流用し、結果を mp リストへ反映
void CMediaPlayerDlg::OnFindUp()
{
	if (!pl || !::IsWindow(pl->GetSafeHwnd())) return;
	CString s; m_find.GetWindowText(s);
	if (savedata.mpFindFilter) {
		RefreshList(TRUE);
		if (m_find.GetSafeHwnd()) m_find.SetFocus();
		return;
	}
	pl->m_find.SetWindowText(s);
	pl->OnFindUp();
	int i = pl->pnt1;
	if (i >= 0 && i < pl->playcnt && i < m_list.GetItemCount()) {
		for (int k = m_list.GetItemCount() - 1; k >= 0; k--)
			m_list.SetItemState(k, 0, LVIS_SELECTED);
		m_list.SetItemState(i, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
		m_list.EnsureVisible(i, FALSE);
		m_lastScroll = i;
	}
	if (m_find.GetSafeHwnd()) m_find.SetFocus();
}

void CMediaPlayerDlg::OnFindDown()
{
	if (!pl || !::IsWindow(pl->GetSafeHwnd())) return;
	CString s; m_find.GetWindowText(s);
	if (savedata.mpFindFilter) {
		RefreshList(TRUE);
		if (m_find.GetSafeHwnd()) m_find.SetFocus();
		return;
	}
	pl->m_find.SetWindowText(s);
	pl->OnFindDown();
	int i = pl->pnt1;
	if (i >= 0 && i < pl->playcnt && i < m_list.GetItemCount()) {
		for (int k = m_list.GetItemCount() - 1; k >= 0; k--)
			m_list.SetItemState(k, 0, LVIS_SELECTED);
		m_list.SetItemState(i, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
		m_list.EnsureVisible(i, FALSE);
		m_lastScroll = i;
	}
	if (m_find.GetSafeHwnd()) m_find.SetFocus();
}

void CMediaPlayerDlg::OnAbSetA()
{
	if (!og || !::IsWindow(og->GetSafeHwnd())) return;
	m_abApos = og->m_time.GetPos();
	if (m_abBpos >= 0 && m_abBpos <= m_abApos) m_abBpos = -1;
	m_abLoopCount = 0;
	m_seek.SetAB(m_abApos, m_abBpos);
	MirrorSeekVol();
}

BOOL CMediaPlayerDlg::HandleAbBracketKey(WPARAM vk)
{
	const BOOL isA = (vk == VK_OEM_4 || vk == (WPARAM)'[');
	const BOOL isB = (vk == VK_OEM_6 || vk == (WPARAM)']');
	if (!isA && !isB) return FALSE;
	if (!og || !::IsWindow(og->GetSafeHwnd())) return FALSE;
	// A-B ループ中なら [ でも ] でも解除
	if (m_abApos >= 0 && m_abBpos > m_abApos) {
		OnAbClear();
		return TRUE;
	}
	if (isA) {
		OnAbSetA();
		return TRUE;
	}
	// ] → B 設定と同時に A-B ループ開始
	OnAbSetB();
	return TRUE;
}

void CMediaPlayerDlg::OnAbSetB()
{
	if (!og || !::IsWindow(og->GetSafeHwnd())) return;
	m_abBpos = og->m_time.GetPos();
	if (m_abApos < 0) m_abApos = og->m_time.GetMinValue();
	if (m_abBpos <= m_abApos) {
		int t = m_abApos; m_abApos = m_abBpos; m_abBpos = t;
	}
	m_abLoopCount = 0;
	m_seek.SetAB(m_abApos, m_abBpos);
	MirrorSeekVol();
}

void CMediaPlayerDlg::OnAbClear()
{
	m_abApos = -1;
	m_abBpos = -1;
	m_abLoopCount = 0;
	m_seek.SetAB(-1, -1);
	MirrorSeekVol();
}

void CMediaPlayerDlg::OnSeekLock()
{
	if (!m_seekLock.GetSafeHwnd()) return;
	// メニューからの呼び出しはチェックをトグル。BN_CLICKED は既にトグル済み。
	const MSG* msg = GetCurrentMessage();
	if (msg && msg->message == WM_COMMAND && LOWORD(msg->wParam) == ID_MP_SEEK_LOCK)
		m_seekLock.SetCheck((m_seekLock.GetCheck() == BST_CHECKED) ? BST_UNCHECKED : BST_CHECKED);
	const BOOL locked = (m_seekLock.GetCheck() == BST_CHECKED);
	savedata.mpSeekLoopUnlock = locked ? 0 : 1;
	m_seek.SetSelectionLocked(locked);
	MpPersistSavedataQuick();
}

void CMediaPlayerDlg::OnSeekWaveToggle()
{
	savedata.mpSeekWave = savedata.mpSeekWave ? 0 : 1;
	if (!savedata.mpSeekWave) {
		ClearWaveOverview();
	} else {
		m_wavePath[0] = 0; // 強制再構築
		KickWaveOverview();
	}
	// seekH が変わるので DoLayout 単独では残像・位置ずれが残る（歌詞拡大切替と同方針）
	DoLayout();
	CCC_GroupBoxesBack(GetSafeHwnd());
	RefreshListAfterLayout();
	RedrawWindow(NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
	MpPersistSavedataQuick();
}

void CMediaPlayerDlg::RefreshSeekCues()
{
	if (!m_seek.GetSafeHwnd()) return;
	extern int loop2;
	int frames[CCustomRangeSliderCtrl::kCueMax];
	int n = ProAudio_CueCount();
	if (n > CCustomRangeSliderCtrl::kCueMax) n = CCustomRangeSliderCtrl::kCueMax;
	const int mn = m_seek.GetMinValue();
	const int mx = m_seek.GetMaxValue();
	for (int i = 0; i < n; ++i) {
		ProCue c;
		if (!ProAudio_CueGet(i, c)) { n = i; break; }
		int pos = c.frame;
		if (mx > mn && pos > mx) {
			const int scaled100 = pos / 100;
			if (scaled100 >= mn && scaled100 <= mx)
				pos = scaled100;
			else if (loop2 > 0)
				pos = (int)((__int64)c.frame * (__int64)(mx - mn) / (__int64)loop2) + mn;
		}
		if (pos < mn) pos = mn;
		if (pos > mx) pos = mx;
		frames[i] = pos;
	}
	m_seek.SetCues(frames, n);

	int lrcFr[CCustomRangeSliderCtrl::kLrcMarkMax];
	int ln = 0;
	if (og && og->lrcnum > 0 && og->lrctm) {
		extern int wavbit_sample_Hz;
		const int hz = (wavbit_sample_Hz > 0) ? wavbit_sample_Hz : 44100;
		for (int i = 0; i < og->lrcnum && ln < CCustomRangeSliderCtrl::kLrcMarkMax; ++i) {
			const int cs = og->lrctm[i];
			int fr = (int)((__int64)cs * ( __int64)hz / 100);
			if (mx > mn) {
				if (fr < mn) fr = mn;
				if (fr > mx) fr = mx;
			}
			lrcFr[ln++] = fr;
		}
	}
	m_seek.SetLrcMarkers(lrcFr, ln);
}

void CMediaPlayerDlg::JumpToCueIndex(int idx)
{
	ProCue c;
	if (!ProAudio_CueGet(idx, c)) return;
	if (og && ::IsWindow(og->GetSafeHwnd()))
		og->PostMessage(WM_APP_PROAUDIO_CUESEEK, 0, (LPARAM)c.frame);
}

void CMediaPlayerDlg::OnSeekCueAdd()
{
	if (!og || !::IsWindow(og->GetSafeHwnd())) return;
	const int pos = og->m_time.GetPos();
	TCHAR lab[32];
	_stprintf_s(lab, _T("C%d"), ProAudio_CueCount() + 1);
	if (ProAudio_CueAdd(pos, lab) < 0) return;
	RefreshSeekCues();
}

void CMediaPlayerDlg::OnSeekCueClear()
{
	ProAudio_CueClearAll();
	RefreshSeekCues();
}

void CMediaPlayerDlg::OnSeekCueJump1() { JumpToCueIndex(0); }
void CMediaPlayerDlg::OnSeekCueJump2() { JumpToCueIndex(1); }
void CMediaPlayerDlg::OnSeekCueJump3() { JumpToCueIndex(2); }
void CMediaPlayerDlg::OnSeekCueJump4() { JumpToCueIndex(3); }
void CMediaPlayerDlg::OnSeekCueJump5() { JumpToCueIndex(4); }
void CMediaPlayerDlg::OnSeekCueJump6() { JumpToCueIndex(5); }
void CMediaPlayerDlg::OnSeekCueJump7() { JumpToCueIndex(6); }
void CMediaPlayerDlg::OnSeekCueJump8() { JumpToCueIndex(7); }

static void MpPracticeTempoSliderCb(void* ctx, int value);
static void MpPhraseSecSliderCb(void* ctx, int value);
static void MpMicLevSliderCb(void* ctx, int value);
static void MpAbRangeCb(void* ctx, int pos, int selMin, int selMax, int abA, int abB, UINT nSBCode, int dragTarget);

BOOL CMediaPlayerDlg::IsSeekExtrasCommand(UINT cmd)
{
	if (cmd >= ID_MP_SEEK_LOCK && cmd <= ID_MP_PHRASE_AB) return TRUE;
	if (cmd >= ID_MP_AB_SNAP_A && cmd <= ID_MP_AB_TOGGLE) return TRUE;
	if (cmd == ID_MP_BEAT_GRID || cmd == ID_MP_XFADE_PREVIEW) return TRUE;
	if (cmd == ID_MP_VIDEO_REPLACE || cmd == ID_MP_MICMIX_TOGGLE) return TRUE;
	if (AudioMicDevHandleMenuCmd(cmd) || AudioLoopDevHandleMenuCmd(cmd)) return TRUE;
	if (cmd == ID_MP_EXPORT_AB_NOW || cmd == ID_MP_EXPORT_AB || cmd == ID_MP_AB_PACK) return TRUE;
	if (cmd == ID_MP_QUEUE_SHOW) return TRUE;
	if (cmd == ID_MP_LRC_PLUS10 || cmd == ID_MP_LRC_MINUS10
		|| cmd == ID_MP_LRC_PLUS50 || cmd == ID_MP_LRC_MINUS50
		|| cmd == ID_MP_LRC_PLUS100 || cmd == ID_MP_LRC_MINUS100
		|| cmd == ID_MP_LRC_SAVE)
		return TRUE;
	return FALSE;
}

void CMediaPlayerDlg::AppendSeekExtrasToMenu(CCustomPopupMenu& menu, UINT flags)
{
	BOOL needSep = FALSE;
	auto sep = [&]() {
		if (needSep) menu.AddSeparator();
		needSep = TRUE;
	};

	if (flags & MP_SEEK_MENU_VIDEO) {
		menu.AddCommand(ID_MP_VIDEO_REPLACE,
			LL14(L"動画の音声を差し替え…", L"Replace video audio…", L"Remplacer audio video…", L"Sostituisci audio video…", L"Reemplazar audio video…", L"동영상 오디오 교체…", L"替换视频音频…", L"استبدال صوت الفيديو…", L"Заменить звук видео…", L"Video-Audio ersetzen…", L"Substituir audio do video…", L"Video-audio vervangen…", L"Zastap audio wideo…", L"Video sesini degistir…"),
			LL14(L"動画ファイルの音声トラックを WAV で差し替えます", L"Replace the video file audio track with a WAV", L"Remplacer la piste audio video par un WAV", L"Sostituisci la traccia audio del video con WAV", L"Reemplazar la pista de audio del video con WAV", L"동영상 오디오 트랙을 WAV로 교체", L"用 WAV 替换视频音轨", L"استبدال مسار صوت الفيديو بـ WAV", L"Заменить звуковую дорожку видео на WAV", L"Video-Tonspur durch WAV ersetzen", L"Substituir a faixa de audio do video por WAV", L"Vervang de video-audiotrack door WAV", L"Zastap sciezke audio wideo plikiem WAV", L"Video ses izini WAV ile degistir"));
		needSep = TRUE;
	}
	if (flags & MP_SEEK_MENU_LOCK) {
		sep();
		const BOOL lockOn = (m_seekLock.GetSafeHwnd() && m_seekLock.GetCheck() == BST_CHECKED);
		menu.AddCheck(ID_MP_SEEK_LOCK,
			LL14(L"ループつまみをロック", L"Lock loop thumbs", L"Verrouiller poignees boucle", L"Blocca maniglie loop",
				L"Bloquear asas de bucle", L"루프 손잡이 잠금", L"锁定循环端点", L"قفل مقابض الحلقة",
				L"Блокировать ручки цикла", L"Schleifengriffe sperren", L"Travar alças de loop",
				L"Lusgrepen vergrendelen", L"Blokuj uchwyty petli", L"Döngü tutamaclarini kilitle"),
			lockOn,
			LL14(L"ループ端のつまみを動かないようにロックします", L"Lock the loop-end thumbs so they cannot be dragged", L"Verrouiller les poignees de boucle", L"Blocca le maniglie del loop", L"Bloquear las asas del bucle", L"루프 끝 손잡이를 잠급니다", L"锁定循环端点把手，防止误拖", L"قفل مقابض طرفي الحلقة", L"Заблокировать ручки границ цикла", L"Schleifengriffe sperren", L"Travar as alcas do loop", L"Lusgrepen vergrendelen", L"Zablokuj uchwyty petli", L"Döngü tutamaclarini kilitle"));
	}
	if (flags & MP_SEEK_MENU_AB_POINTS) {
		sep();
		menu.AddCommand(ID_MP_SEEK_SETA,
			LL14(L"A点を現在位置に", L"Set A to now", L"Definir A ici", L"Imposta A qui",
				L"Fijar A aqui", L"A를 현재 위치로", L"将A设为当前位置", L"تعيين A هنا",
				L"Задать A здесь", L"A hier setzen", L"Definir A aqui", L"A hier instellen",
				L"Ustaw A tutaj", L"A'yi buraya ayarla"),
				LL14(L"現在の再生位置を A 点（ループ／区間の始点）にします", L"Set point A to the current playback position", L"Definir le point A à la position actuelle", L"Imposta il punto A alla posizione attuale", L"Fijar el punto A en la posición actual", L"현재 재생 위치를 A점으로 설정", L"将当前位置设为 A 点", L"تعيين النقطة A إلى الموضع الحالي", L"Задать точку A в текущей позиции", L"Punkt A auf aktuelle Position setzen", L"Definir o ponto A na posição atual", L"Punt A op huidige positie zetten", L"Ustaw punkt A na biezacej pozycji", L"A noktasini su anki konuma ayarla"));
		menu.AddCommand(ID_MP_SEEK_SETB,
			LL14(L"B点を現在位置に", L"Set B to now", L"Definir B ici", L"Imposta B qui",
				L"Fijar B aqui", L"B를 현재 위치로", L"将B设为当前位置", L"تعيين B هنا",
				L"Задать B здесь", L"B hier setzen", L"Definir B aqui", L"B hier instellen",
				L"Ustaw B tutaj", L"B'yi buraya ayarla"),
				LL14(L"現在の再生位置を B 点（ループ／区間の終点）にします", L"Set point B to the current playback position", L"Definir le point B à la position actuelle", L"Imposta il punto B alla posizione attuale", L"Fijar el punto B en la posición actual", L"현재 재생 위치를 B점으로 설정", L"将当前位置设为 B 点", L"تعيين النقطة B إلى الموضع الحالي", L"Задать точку B в текущей позиции", L"Punkt B auf aktuelle Position setzen", L"Definir o ponto B na posição atual", L"Punt B op huidige positie zetten", L"Ustaw punkt B na biezacej pozycji", L"B noktasini su anki konuma ayarla"));
		menu.AddCommand(ID_MP_SEEK_ABCLR,
			LL14(L"A-B解除", L"Clear A-B", L"Effacer A-B", L"Cancella A-B", L"Borrar A-B", L"A-B 해제", L"清除A-B", L"مسح A-B", L"Сброс A-B", L"A-B aus", L"Limpar A-B", L"A-B uit", L"Wyczyść A-B", L"A-B sil"),
			LL14(L"A-B 区間とループ選択を解除します", L"Clear the A-B range and loop selection", L"Effacer la plage A-B et la boucle", L"Cancella l'intervallo A-B e il loop", L"Borrar el rango A-B y el bucle", L"A-B 구간과 루프 선택을 해제", L"清除 A-B 区间和循环选择", L"مسح نطاق A-B والحلقة", L"Сбросить диапазон A-B и цикл", L"A-B-Bereich und Loop löschen", L"Limpar o intervalo A-B e o loop", L"A-B-bereik en lus wissen", L"Wyczyść zakres A-B i petle", L"A-B aralığıni ve donguyu temizle"));
	}
	if (flags & MP_SEEK_MENU_RANGE) {
		sep();
		if (og && ::IsWindow(og->GetSafeHwnd())) {
			MirrorSeekVol();
			const int mn = og->m_time.GetMinValue();
			int mx = og->m_time.GetMaxValue();
			if (mx <= mn) mx = mn + 1;
			if (mx > mn) {
				int selMn = 0, selMx = 0;
				og->m_time.GetSelection(selMn, selMx);
				menu.AddRangeSlider(
					LL14(L"シーク / ループ / A-B", L"Seek / loop / A-B", L"Seek / boucle / A-B", L"Cursore / loop / A-B",
						L"Seek / bucle / A-B", L"시크 / 루프 / A-B", L"定位 / 循环 / A-B", L"تقديم / حلقة / A-B",
						L"Поиск / цикл / A-B", L"Suche / Loop / A-B", L"Busca / loop / A-B", L"Zoek / lus / A-B",
						L"Seek / petla / A-B", L"Seek / dongu / A-B"),
					mn, mx, og->m_time.GetPos(), selMn, selMx, m_abApos, m_abBpos,
					MpAbRangeCb, this,
					LL14(L"再生位置・ループ・A-B をメニュー上で調整", L"Adjust position, loop and A-B in the menu",
						L"Regler position, boucle et A-B dans le menu", L"Regola posizione, loop e A-B dal menu",
						L"Ajustar posicion, bucle y A-B en el menu", L"메뉴에서 위치/루프/A-B 조정", L"在菜单中调整位置、循环与 A-B",
						L"ضبط الموضع والحلقة و A-B من القائمة", L"Настройка позиции, цикла и A-B в меню",
						L"Position, Loop und A-B im Menü", L"Ajustar posição, loop e A-B no menu",
						L"Positie, lus en A-B in het menu", L"Pozycja, petla i A-B w menu", L"Menude konum, dongu ve A-B"),
					0x00E01001u);
			}
		} else if (m_seek.GetSafeHwnd()) {
			const int mn = m_seek.GetMinValue();
			const int mx = m_seek.GetMaxValue();
			if (mx > mn) {
				int selMn = 0, selMx = 0;
				m_seek.GetSelection(selMn, selMx);
				menu.AddRangeSlider(
					LL14(L"シーク / ループ / A-B", L"Seek / loop / A-B", L"Seek / boucle / A-B", L"Cursore / loop / A-B",
						L"Seek / bucle / A-B", L"시크 / 루프 / A-B", L"定位 / 循环 / A-B", L"تقديم / حلقة / A-B",
						L"Поиск / цикл / A-B", L"Suche / Loop / A-B", L"Busca / loop / A-B", L"Zoek / lus / A-B",
						L"Seek / petla / A-B", L"Seek / dongu / A-B"),
					mn, mx, m_seek.GetPos(), selMn, selMx, m_abApos, m_abBpos,
					MpAbRangeCb, this,
					LL14(L"再生位置・ループ・A-B をメニュー上で調整", L"Adjust position, loop and A-B in the menu",
						L"Regler position, boucle et A-B dans le menu", L"Regola posizione, loop e A-B dal menu",
						L"Ajustar posicion, bucle y A-B en el menu", L"메뉴에서 위치/루프/A-B 조정", L"在菜单中调整位置、循环与 A-B",
						L"ضبط الموضع والحلقة و A-B من القائمة", L"Настройка позиции, цикла и A-B в меню",
						L"Position, Loop und A-B im Menü", L"Ajustar posição, loop e A-B no menu",
						L"Positie, lus en A-B in het menu", L"Pozycja, petla i A-B w menu", L"Menude konum, dongu ve A-B"),
					0x00E01001u);
			}
		}
	}
	if (flags & MP_SEEK_MENU_WAVE) {
		sep();
		menu.AddCheck(ID_MP_SEEK_WAVE,
			LL14(L"波形オーバービュー", L"Waveform overview", L"Apercu forme d'onde", L"Panoramica forma d'onda",
				L"Vista de forma de onda", L"파형 오버뷰", L"波形概览", L"نظرة الموجة",
				L"Обзор волны", L"Wellenform-Uberblick", L"Visao da forma de onda",
				L"Golfvorm-overzicht", L"Podglad fali", L"Dalga formu onizleme"),
			savedata.mpSeekWave != 0,
			LL14(L"シークバーに曲全体の波形オーバービューを表示します", L"Show a full-track waveform overview on the seek bar", L"Afficher un apercu d'onde sur la barre", L"Mostra panoramica forma d'onda sulla barra", L"Mostrar vista de forma de onda en la barra", L"시크바에 전체 파형 오버뷰를 표시", L"在进度条显示整曲波形概览", L"عرض نظرة موجة على شريط التقديم", L"Показать обзор волны на полосе", L"Wellenform-Uberblick auf der Suchleiste", L"Mostrar visao da forma de onda na barra", L"Golfvorm-overzicht op de zoekbalk", L"Pokaż podglad fali na pasku", L"Seek cubugunda dalga formu onizleme"));
	}
	if (flags & MP_SEEK_MENU_CUES) {
		sep();
		menu.AddCommand(ID_MP_SEEK_CUEADD,
			LL14(L"キューを現在位置に追加", L"Add cue at now", L"Ajouter cue ici", L"Aggiungi cue qui",
				L"Añadir cue aqui", L"현재 위치에 큐 추가", L"在当前位置添加标记", L"إضافة إشارة هنا",
				L"Добавить метку здесь", L"Cue hier hinzufügen", L"Adicionar cue aqui",
				L"Cue hier toevoegen", L"Dodaj cue tutaj", L"Buraya cue ekle"),
				LL14(L"現在位置にキュー（ジャンプ用マーカー）を追加します", L"Add a cue marker at the current position", L"Ajouter un marqueur cue à la position actuelle", L"Aggiungi un cue alla posizione attuale", L"Añadir un cue en la posición actual", L"현재 위치에 큐 마커 추가", L"在当前位置添加标记", L"إضافة إشارة عند الموضع الحالي", L"Добавить метку в текущей позиции", L"Cue an aktueller Position hinzufügen", L"Adicionar um cue na posição atual", L"Cue op huidige positie toevoegen", L"Dodaj cue w biezacej pozycji", L"Su anki konuma cue ekle"));
		const int cn = ProAudio_CueCount();
		if (cn > 0) {
			CCustomPopupMenu* sub = menu.AddSubMenu(
				LL14(L"キューへジャンプ", L"Jump to cue", L"Aller au cue", L"Vai al cue",
					L"Ir al cue", L"큐로 이동", L"跳到标记", L"الانتقال إلى إشارة",
					L"К метке", L"Zum Cue", L"Ir ao cue", L"Naar cue", L"Do cue", L"Cue'ya git"),
					LL14(L"登録したキュー位置の一覧からジャンプします", L"Jump to a registered cue from the list", L"Aller a un cue enregistre dans la liste", L"Vai a un cue registrato dall'elenco", L"Ir a un cue registrado de la lista", L"등록된 큐 목록에서 이동합니다", L"从已注册标记列表跳转", L"الانتقال إلى إشارة مسجلة من القائمة", L"Перейти к метке из списка", L"Zu einem Cue aus der Liste springen", L"Ir a um cue registrado da lista", L"Naar een geregistreerde cue in de lijst springen", L"Skocz do cue z listy", L"Listeden kayitli cue'ya git"));
			if (sub) {
				for (int i = 0; i < cn && i < 8; ++i) {
					ProCue c; ProAudio_CueGet(i, c);
					CString s; s.Format(_T("%d: %s"), i + 1, c.label[0] ? c.label : _T("Cue"));
					sub->AddCommand(ID_MP_SEEK_CUE1 + i, s);
				}
			}
			menu.AddCommand(ID_MP_SEEK_CUECLR,
				LL14(L"キュー全削除", L"Clear all cues", L"Effacer tous les cues", L"Cancella tutti i cue",
					L"Borrar todos los cues", L"모든 큐 삭제", L"清除全部标记", L"مسح كل الإشارات",
					L"Очистить метки", L"Alle Cues löschen", L"Limpar todos os cues",
					L"Alle cues wissen", L"Wyczyść cue", L"Tüm cue'lari sil"),
					LL14(L"登録したキューをすべて削除します", L"Delete all registered cue markers", L"Supprimer tous les marqueurs cue", L"Elimina tutti i cue", L"Eliminar todos los cues", L"등록된 큐를 모두 삭제", L"删除全部标记", L"حذف كل الإشارات", L"Удалить все метки", L"Alle Cues löschen", L"Excluir todos os cues", L"Alle cues verwijderen", L"Usuń wszystkie cue", L"Tüm cue işaretlerini sil"));
		}
	}
	if (flags & MP_SEEK_MENU_PRACTICE) {
		sep();
		CCustomPopupMenu* prac = menu.AddSubMenu(
			LL14(L"練習", L"Practice", L"Pratique", L"Pratica", L"Practica", L"연습", L"练习", L"تدريب",
				L"Практика", L"Ubung", L"Pratica", L"Oefenen", L"Cwiczenie", L"Alistirma"),
				LL14(L"テンポ変更やフレーズ A-B など練習用ツールです", L"Practice tools: tempo change and phrase A-B", L"Outils de pratique: tempo et phrase A-B", L"Strumenti pratica: tempo e frase A-B", L"Herramientas de practica: tempo y frase A-B", L"템포 변경·프레이즈 A-B 등 연습 도구", L"练习工具：变速与乐句 A-B", L"أدوات التدريب: الإيقاع وعبارة A-B", L"Инструменты практики: темп и фраза A-B", L"Ubungswerkzeuge: Tempo und Phrase A-B", L"Ferramentas de pratica: tempo e frase A-B", L"Oefenhulpmiddelen: tempo en frase A-B", L"Narzedzia cwiczen: tempo i fraza A-B", L"Alistirma araclari: tempo ve cumle A-B"));
		if (prac) {
			int pct = tempo / 2;
			if (pct < 50) pct = 50;
			if (pct > 200) pct = 200;
			prac->AddSlider(
				LL14(L"テンポ", L"Tempo", L"Tempo", L"Tempo", L"Tempo", L"템포", L"速度", L"الإيقاع",
					L"Темп", L"Tempo", L"Tempo", L"Tempo", L"Tempo", L"Tempo"),
				50, 200, pct, MpPracticeTempoSliderCb, this,
				LL14(L"練習テンポ 50%〜200%（ドラッグ中に反映）", L"Practice tempo 50%–200% (live)",
					L"Tempo pratique 50%–200% (direct)", L"Tempo pratica 50%–200% (live)",
					L"Tempo practica 50%–200% (en vivo)", L"연습 템포 50%–200% (즉시)", L"练习速度 50%–200%（即时）",
					L"إيقاع التدريب 50%–200% (مباشر)", L"Темп практики 50%–200% (сразу)",
					L"Ubungstempo 50%–200% (live)", L"Tempo pratica 50%–200% (ao vivo)",
					L"Oefentempo 50%–200% (live)", L"Tempo cwiczen 50%–200% (na żywo)", L"Alistirma temposu 50%–200% (anlik)"));
			prac->AddCommand(ID_MP_PRACTICE_T50,
				LL14(L"テンポ 50%", L"Tempo 50%", L"Tempo 50%", L"Tempo 50%", L"Tempo 50%",
					L"템포 50%", L"速度 50%", L"إيقاع 50%", L"Темп 50%", L"Tempo 50%",
					L"Tempo 50%", L"Tempo 50%", L"Tempo 50%", L"Tempo 50%"));
			prac->AddCommand(ID_MP_PRACTICE_T75,
				LL14(L"テンポ 75%", L"Tempo 75%", L"Tempo 75%", L"Tempo 75%", L"Tempo 75%",
					L"템포 75%", L"速度 75%", L"إيقاع 75%", L"Темп 75%", L"Tempo 75%",
					L"Tempo 75%", L"Tempo 75%", L"Tempo 75%", L"Tempo 75%"));
			prac->AddCommand(ID_MP_PRACTICE_T100,
				LL14(L"テンポ 100%", L"Tempo 100%", L"Tempo 100%", L"Tempo 100%", L"Tempo 100%",
					L"템포 100%", L"速度 100%", L"إيقاع 100%", L"Темп 100%", L"Tempo 100%",
					L"Tempo 100%", L"Tempo 100%", L"Tempo 100%", L"Tempo 100%"));
			prac->AddSeparator();
			int phSec = savedata.mpPhraseSec;
			if (phSec < 1) phSec = 4;
			if (phSec > 60) phSec = 60;
			prac->AddSlider(
				LL14(L"フレーズ幅 (秒)", L"Phrase width (sec)", L"Largeur phrase (s)", L"Larghezza frase (s)", L"Ancho frase (s)",
					L"프레이즈 폭 (초)", L"乐句宽度 (秒)", L"عرض العبارة (ث)", L"Ширина фразы (с)", L"Phrasenbreite (s)",
					L"Largura da frase (s)", L"Frasebreedte (s)", L"Szerokosc frazy (s)", L"Cumle genisligi (sn)"),
				1, 60, phSec, MpPhraseSecSliderCb, this,
				LL14(L"フレーズA-Bの±秒（ドラッグ中に反映）", L"Phrase A-B ±seconds (live)", L"±secondes de la phrase A-B (direct)", L"±secondi frase A-B (live)", L"±segundos frase A-B (en vivo)",
					L"프레이즈 A-B ±초(즉시)", L"乐句 A-B ±秒（即时）", L"±ثوانٍ لعبارة A-B (مباشر)", L"±секунды фразы A-B (сразу)", L"±Sekunden Phrase A-B (live)",
					L"±segundos da frase A-B (ao vivo)", L"±seconden frase A-B (live)", L"±sekundy frazy A-B (na żywo)", L"A-B cumle ±saniye (anlik)"));
			CString ph;
			ph.Format(LL14(L"フレーズA-B (±%d秒) [R]", L"Phrase A-B (±%d sec) [R]", L"Phrase A-B (±%d s) [R]", L"Frase A-B (±%d s) [R]",
				L"Frase A-B (±%d s) [R]", L"프레이즈 A-B (±%d초) [R]", L"乐句A-B (±%d秒) [R]", L"عبارة A-B (±%d ث) [R]",
				L"Фраза A-B (±%d с) [R]", L"Phrase A-B (±%d s) [R]", L"Frase A-B (±%d s) [R]", L"Frase A-B (±%d s) [R]",
				L"Fraza A-B (±%d s) [R]", L"Cumle A-B (±%d sn) [R]"),
				phSec);
			prac->AddCommand(ID_MP_PHRASE_AB, ph);
		}
	}
	if (flags & MP_SEEK_MENU_MIC) {
		sep();
		menu.AddCheck(ID_MP_MICMIX_TOGGLE,
			LL14(L"マイクミックス", L"Mic mix", L"Mix micro", L"Mix microfono", L"Mezcla micro",
				L"마이크 믹스", L"麦克风混音", L"مزج الميكروفون", L"Микс микрофона", L"Mikrofon-Mix",
				L"Mix microfone", L"Mic-mix", L"Mix mikrofonu", L"Mikrofon karisimi"),
			savedata.mic_mix != 0,
			LL14(L"再生／書き出し時にマイク入力をミックスします", L"Mix microphone input into playback/export", L"Mixer le micro dans la lecture/export", L"Mixa il microfono in riproduzione/export", L"Mezclar el microfono en reproducción/exportacion", L"재생/내보내기에 마이크 입력을 믹스", L"在播放/导出时混合麦克风", L"مزج الميكروفون في التشغيل/التصدير", L"Микшировать микрофон при воспроизведении/экспорте", L"Mikrofon in Wiedergabe/Export mischen", L"Misturar microfone na reprodução/exportacao", L"Microfoon mixen bij afspelen/export", L"Miksuj mikrofon przy odtwarzaniu/eksporcie", L"Calma/disa aktarmada mikrofonu karistir"));
		int lv = savedata.mic_mix_level;
		if (lv < 0) lv = 0;
		if (lv > 200) lv = 200;
		menu.AddSlider(
			LL14(L"マイクレベル", L"Mic level", L"Niveau micro", L"Livello microfono", L"Nivel micro",
				L"마이크 레벨", L"麦克风电平", L"مستوى الميكروفون", L"Уровень микрофона", L"Mikrofonpegel",
				L"Nivel do microfone", L"Mic-niveau", L"Poziom mikrofonu", L"Mikrofon seviyesi"),
			0, 200, lv, MpMicLevSliderCb, this,
			LL14(L"マイクミックスの音量 0〜200（ドラッグ中に反映）", L"Mic mix level 0–200 (live)", L"Niveau mix micro 0–200 (direct)", L"Livello mix microfono 0–200 (live)", L"Nivel mezcla micro 0–200 (en vivo)",
				L"마이크 믹스 볼륨 0–200(즉시)", L"麦克风混音音量 0–200（即时）", L"مستوى مزج الميكروفون 0–200 (مباشر)", L"Громкость микса микрофона 0–200 (сразу)", L"Mikrofon-Mix-Pegel 0–200 (live)",
				L"Nivel do mix de microfone 0–200 (ao vivo)", L"Mic-mixniveau 0–200 (live)", L"Poziom mixu mikrofonu 0–200 (na żywo)", L"Mikrofon mix seviyesi 0–200 (anlik)"));
		AudioMicDevAppendMenu(menu);
		AudioLoopDevAppendMenu(menu);
	}
	if (flags & MP_SEEK_MENU_SNAPS) {
		sep();
		menu.AddCommand(ID_MP_AB_SNAP_A,
			LL14(L"スナップショット A", L"Snapshot A", L"Instantane A", L"Istantanea A", L"Instantanea A", L"스냅샷 A", L"快照 A", L"لقطة A", L"Снимок A", L"Schnappschuss A", L"Instantaneo A", L"Momentopname A", L"Migawka A", L"Anlik goruntu A"),
			LL14(L"現在の EQ／エフェクト設定をスロット A に保存します", L"Save current EQ/effect settings to slot A", L"Enregistrer les réglages EQ/FX dans le slot A", L"Salva EQ/FX attuali nello slot A", L"Guardar EQ/FX actuales en la ranura A", L"현재 EQ/효과 설정을 슬롯 A에 저장", L"将当前 EQ/效果保存到插槽 A", L"حفظ إعدادات EQ/FX الحالية في الفتحة A", L"Сохранить текущие EQ/FX в слот A", L"Aktuelle EQ/FX-Einstellungen in Slot A speichern", L"Salvar EQ/FX atuais no slot A", L"Huidige EQ/FX-instellingen in slot A opslaan", L"Zapisz biezace EQ/FX w slocie A", L"Geçerli EQ/FX ayarlarıni A yuvasina kaydet"));
		menu.AddCommand(ID_MP_AB_SNAP_B,
			LL14(L"スナップショット B", L"Snapshot B", L"Instantane B", L"Istantanea B", L"Instantanea B", L"스냅샷 B", L"快照 B", L"لقطة B", L"Снимок B", L"Schnappschuss B", L"Instantaneo B", L"Momentopname B", L"Migawka B", L"Anlik goruntu B"),
			LL14(L"現在の EQ／エフェクト設定をスロット B に保存します", L"Save current EQ/effect settings to slot B", L"Enregistrer les réglages EQ/FX dans le slot B", L"Salva EQ/FX attuali nello slot B", L"Guardar EQ/FX actuales en la ranura B", L"현재 EQ/효과 설정을 슬롯 B에 저장", L"将当前 EQ/效果保存到插槽 B", L"حفظ إعدادات EQ/FX الحالية في الفتحة B", L"Сохранить текущие EQ/FX в слот B", L"Aktuelle EQ/FX-Einstellungen in Slot B speichern", L"Salvar EQ/FX atuais no slot B", L"Huidige EQ/FX-instellingen in slot B opslaan", L"Zapisz biezace EQ/FX w slocie B", L"Geçerli EQ/FX ayarlarıni B yuvasina kaydet"));
		menu.AddCommand(ID_MP_AB_APPLY_A,
			LL14(L"A を適用", L"Apply A", L"Appliquer A", L"Applica A", L"Aplicar A", L"A 적용", L"应用 A", L"تطبيق A", L"Применить A", L"A anwenden", L"Aplicar A", L"A toepassen", L"Zastosuj A", L"A uygula"),
			LL14(L"スロット A の設定を再生に適用します", L"Apply slot A settings to playback", L"Appliquer les réglages du slot A", L"Applica le impostazioni dello slot A", L"Aplicar la configuración de la ranura A", L"슬롯 A 설정을 재생에 적용", L"将插槽 A 设置应用到播放", L"تطبيق إعدادات الفتحة A", L"Применить настройки слота A", L"Einstellungen aus Slot A anwenden", L"Aplicar as configurações do slot A", L"Instellingen van slot A toepassen", L"Zastosuj ustawienia slotu A", L"A yuvasi ayarlarıni uygula"));
		menu.AddCommand(ID_MP_AB_APPLY_B,
			LL14(L"B を適用", L"Apply B", L"Appliquer B", L"Applica B", L"Aplicar B", L"B 적용", L"应用 B", L"تطبيق B", L"Применить B", L"B anwenden", L"Aplicar B", L"B toepassen", L"Zastosuj B", L"B uygula"),
			LL14(L"スロット B の設定を再生に適用します", L"Apply slot B settings to playback", L"Appliquer les réglages du slot B", L"Applica le impostazioni dello slot B", L"Aplicar la configuración de la ranura B", L"슬롯 B 설정을 재생에 적용", L"将插槽 B 设置应用到播放", L"تطبيق إعدادات الفتحة B", L"Применить настройки слота B", L"Einstellungen aus Slot B anwenden", L"Aplicar as configurações do slot B", L"Instellingen van slot B toepassen", L"Zastosuj ustawienia slotu B", L"B yuvasi ayarlarıni uygula"));
		menu.AddCommand(ID_MP_AB_TOGGLE,
			LL14(L"A/B 切替", L"Toggle A/B", L"Basculer A/B", L"Commuta A/B", L"Alternar A/B", L"A/B 전환", L"切换 A/B", L"تبديل A/B", L"Переключить A/B", L"A/B umschalten", L"Alternar A/B", L"A/B wisselen", L"Przelacz A/B", L"A/B degistir"),
			LL14(L"スロット A と B の設定を交互に切り替えます", L"Toggle between slot A and B settings", L"Basculer entre les slots A et B", L"Commuta tra gli slot A e B", L"Alternar entre las ranuras A y B", L"슬롯 A/B 설정을 번갈아 전환", L"在插槽 A 与 B 之间切换", L"التبديل بين الفتحات A و B", L"Переключить между слотами A и B", L"Zwischen Slot A und B umschalten", L"Alternar entre os slots A e B", L"Wisselen tussen slot A en B", L"Przelacz miedzy slotami A i B", L"A ve B yuvalari arasinda gec"));
	}
	if (flags & MP_SEEK_MENU_EXPORT) {
		sep();
		menu.AddCommand(ID_MP_EXPORT_AB_NOW,
			LL14(L"A-Bを今すぐWAVへ…", L"Export A-B to WAV now…", L"Exporter A-B en WAV…", L"Esporta A-B in WAV…", L"Exportar A-B a WAV…", L"A-B를 지금 WAV로…", L"立即将 A-B 导出为 WAV…", L"تصدير A-B إلى WAV الآن…", L"Экспорт A-B в WAV сейчас…", L"A-B jetzt als WAV…", L"Exportar A-B para WAV agora…", L"A-B nu naar WAV…", L"Eksportuj A-B do WAV teraz…", L"A-B simdi WAV…"),
			LL14(L"設定した A-B 区間を今すぐ WAV ファイルへ書き出します", L"Export the A-B range to a WAV file right now", L"Exporter la plage A-B en WAV maintenant", L"Esporta subito l'intervallo A-B in WAV", L"Exportar ya el rango A-B a WAV", L"설정한 A-B 구간을 지금 WAV로 내보내기", L"立即将 A-B 区间导出为 WAV", L"تصدير نطاق A-B إلى WAV الآن", L"Сразу экспортировать диапазон A-B в WAV", L"A-B-Bereich jetzt als WAV exportieren", L"Exportar agora o intervalo A-B para WAV", L"A-B-bereik nu naar WAV exporteren", L"Eksportuj teraz zakres A-B do WAV", L"A-B aralığıni simdi WAV olarak disa aktar"));
		menu.AddCommand(ID_MP_EXPORT_AB,
			LL14(L"A-Bを書き出し範囲に", L"Export A-B range", L"Exporter plage A-B", L"Esporta intervallo A-B", L"Exportar rango A-B", L"A-B를 내보내기 범위로", L"将 A-B 设为导出范围", L"تصدير نطاق A-B", L"Экспорт диапазона A-B", L"A-B-Bereich exportieren", L"Exportar faixa A-B", L"A-B-bereik exporteren", L"Eksport zakresu A-B", L"A-B aralığıni disa aktar"),
			LL14(L"A-B 区間を以降の書き出し範囲として設定します", L"Use the A-B range for the next export", L"Utiliser la plage A-B pour le prochain export", L"Usa l'intervallo A-B per il prossimo export", L"Usar el rango A-B para la proxima exportacion", L"A-B 구간을 다음 내보내기 범위로 설정", L"将 A-B 设为下次导出范围", L"استخدام نطاق A-B للتصدير التالي", L"Использовать A-B для следующего экспорта", L"A-B als nächsten Exportbereich setzen", L"Usar o intervalo A-B na proxima exportacao", L"A-B gebruiken voor de volgende export", L"Uzyj zakresu A-B do nastepnego eksportu", L"Sonraki disa aktarma için A-B kullan"));
		menu.AddCommand(ID_MP_AB_PACK,
			LL14(L"A-B/キューを一括書き出し…", L"Export A-B/cue pack…", L"Exporter pack A-B/cues…", L"Esporta pack A-B/cue…", L"Exportar pack A-B/cues…", L"A-B/큐 일괄 내보내기…", L"批量导出 A-B/标记…", L"تصدير حزمة A-B/cues…", L"Пакетный экспорт A-B/cue…", L"A-B/Cue-Paket export…", L"Exportar pacote A-B/cues…", L"A-B/cue-pakket…", L"Pakiet A-B/cue…", L"A-B/cue paketi…"),
			LL14(L"A-B 区間とキューをまとめて書き出します", L"Batch-export the A-B range and cue markers", L"Exporter en lot la plage A-B et les cues", L"Esporta in batch intervallo A-B e cue", L"Exportar por lotes el rango A-B y cues", L"A-B 구간과 큐를 일괄 내보내기", L"批量导出 A-B 区间与标记", L"تصدير نطاق A-B والإشارات دفعة واحدة", L"Пакетно экспортировать A-B и метки", L"A-B und Cues als Paket exportieren", L"Exportar em lote o intervalo A-B e cues", L"A-B en cues als pakket exporteren", L"Eksportuj pakietowo zakres A-B i cue", L"A-B ve cue'lari toplu disa aktar"));
	}
	if (flags & MP_SEEK_MENU_GRID) {
		sep();
		menu.AddCheck(ID_MP_BEAT_GRID,
			LL14(L"拍グリッド", L"Beat grid", L"Grille de battements", L"Griglia beat", L"Cuadricula de beats", L"비트 그리드", L"节拍网格", L"شبكة الإيقاع", L"Сетка битов", L"Beat-Raster", L"Grade de batidas", L"Beatraster", L"Siatka beatow", L"Vurus izgarasi"),
			savedata.mpBeatGrid != 0,
			LL14(L"シーク上に拍グリッドを重ねて表示します（BPM 計測後に有効）", L"Show a beat grid on the seek bar (after BPM measure)", L"Afficher une grille de temps sur la barre (après BPM)", L"Mostra griglia beat sulla barra (dopo BPM)", L"Mostrar cuadricula de beats en la barra (tras BPM)", L"시크바에 비트 그리드 표시(BPM 측정 후)", L"在进度条显示节拍网格（测 BPM 后）", L"عرض شبكة الإيقاع على الشريط (بعد قياس BPM)", L"Показать сетку долей на полосе (после BPM)", L"Beat-Raster auf der Suchleiste (nach BPM)", L"Mostrar grade de batidas na barra (apos BPM)", L"Beatraster op de zoekbalk (na BPM)", L"Pokaż siatke beatow na pasku (po BPM)", L"Seekte vurus izgarasi göster (BPM sonrasi)"));
		menu.AddCheck(ID_MP_XFADE_PREVIEW,
			LL14(L"書き出しクロスフェード帯", L"Export xfade band", L"Bande xfade export", L"Banda xfade export", L"Banda xfade export", L"내보내기 크로스페이드 띠", L"导出交叉淡化带", L"شريط xfade للتصدير", L"Полоса xfade экспорта", L"Export-Xfade-Band", L"Faixa xfade export", L"Export-xfade-band", L"Pasmo xfade eksportu", L"Disa aktarma xfade seridi"),
			savedata.mpXfadePreview != 0,
			LL14(L"書き出しクロスフェードの重なり帯をシークに表示します", L"Show the export crossfade overlap band on the seek bar", L"Afficher la bande de chevauchement xfade sur la barre", L"Mostra la banda di sovrapposizione xfade sulla barra", L"Mostrar la banda de solape xfade en la barra", L"내보내기 크로스페이드 겹침을 시크바에 표시", L"在进度条显示导出交叉淡化重叠带", L"عرض شريط تداخل xfade على الشريط", L"Показать полосу перекрытия xfade на сике", L"Export-Xfade-Uberlappung auf der Suchleiste zeigen", L"Mostrar a faixa de sobreposição xfade na barra", L"Export-xfade-overlap op de zoekbalk tonen", L"Pokaż pasmo nakladania xfade na pasku", L"Disa aktarma xfade bindirme bandini seekte göster"));
	}
}

static void MpPracticeTempoSliderCb(void* ctx, int value)
{
	CMediaPlayerDlg* p = (CMediaPlayerDlg*)ctx;
	if (p) p->ApplyPracticeTempoPercent(value);
}

static void MpPhraseSecSliderCb(void* ctx, int value)
{
	if (value < 1) value = 1;
	if (value > 60) value = 60;
	if (value == savedata.mpPhraseSec) return;
	savedata.mpPhraseSec = value;
	MpPersistSavedataQuick();
	// ツールチップどおりドラッグ中に現在位置基準のフレーズ A-B を張り直す
	CMediaPlayerDlg* p = (CMediaPlayerDlg*)ctx;
	if (p) p->SetPhraseAbAroundNow();
}

static void MpMicLevSliderCb(void* ctx, int value)
{
	CMediaPlayerDlg* p = (CMediaPlayerDlg*)ctx;
	if (value < 0) value = 0;
	if (value > 200) value = 200;
	savedata.mic_mix_level = value;
	if (p && ::IsWindow(p->GetSafeHwnd()) && p->m_miclev.GetSafeHwnd())
		p->m_miclev.SetPos(value);
	extern COggDlg* og;
	if (og && ::IsWindow(og->GetSafeHwnd()) && og->m_miclev.GetSafeHwnd()) {
		og->m_miclev.SetPos(value);
		og->ApplyMicMixLevelLabel();
	}
	MpPersistSavedataQuick();
}

struct MpLrcSliderCtx {
	CMediaPlayerDlg* dlg;
	int lastMs;
	int pendingMs; // lrctm は 10ms 単位。端数を捨てると小刻みドラッグが無反映になる
};

static void MpLrcOffsetSliderCb(void* ctx, int value)
{
	MpLrcSliderCtx* c = (MpLrcSliderCtx*)ctx;
	if (!c || !c->dlg) return;
	const int delta = value - c->lastMs;
	if (delta == 0) return;
	c->lastMs = value;
	c->pendingMs += delta;
	const int dCentis = c->pendingMs / 10;
	if (dCentis == 0) return;
	c->pendingMs -= dCentis * 10;
	c->dlg->ShiftLrcMs(dCentis * 10);
}

static void MpLufsSliderCb(void* /*ctx*/, int value)
{
	if (value > -14) value = -14;
	if (value < -18) value = -18;
	savedata.mpNormTargetLufs = value;
	savedata.pro_rg_target = value;
	MpPersistSavedataQuick();
}

static void MpSleepSliderCb(void* ctx, int value)
{
	CMediaPlayerDlg* p = (CMediaPlayerDlg*)ctx;
	if (!p) return;
	if (value < 0) value = 0;
	if (value > 240) value = 240;
	if (value == savedata.mpSleepMin) return;
	p->ApplySleepTimer(value);
}

static void MpAbRangeCb(void* ctx, int pos, int selMin, int selMax, int abA, int abB, UINT nSBCode, int dragTarget)
{
	CMediaPlayerDlg* p = (CMediaPlayerDlg*)ctx;
	if (!p) return;

	p->m_abApos = abA;
	p->m_abBpos = abB;
	extern int loop1, loop2;
	loop1 = selMin;
	loop2 = (selMax > selMin) ? (selMax - selMin) : 0;
	if (pl && plcnt >= 0 && plcnt < pl->playcnt) {
		pl->pc[plcnt].loop1 = loop1;
		pl->pc[plcnt].loop2 = loop2;
	}
	if (og && ::IsWindow(og->GetSafeHwnd()))
		og->m_time.SetSelection(selMin, selMax);
	if (p->m_seek.GetSafeHwnd()) {
		p->m_seek.SetSelection(selMin, selMax);
		p->m_seek.SetAB(abA, abB);
	}

	// 注意: TB_ENDTRACK == SB_ENDSCROLL。loop/A-B 確定も ENDTRACK なので SEEK 条件に含めない。
	const BOOL seekCommit =
		nSBCode == SB_THUMBPOSITION
		|| nSBCode == SB_PAGELEFT || nSBCode == SB_PAGERIGHT
		|| nSBCode == SB_LINELEFT || nSBCode == SB_LINERIGHT;

	if (nSBCode == TB_THUMBTRACK || nSBCode == SB_THUMBTRACK) {
		// 再生位置つまみ中のみミラーを止め、見た目を追従
		if (dragTarget == 3 || dragTarget == 0) {
			p->m_seekDragging = 1;
			extern int hsc;
			if (hsc == 0) hsc = 1;
			if (p->m_seek.GetSafeHwnd())
				p->m_seek.SetPos(pos);
		}
		return;
	}

	if (seekCommit) {
		// 位置つまみ／クリックシークのみ。loop(1,2) / A-B(4,5) は上で反映済み。
		if (dragTarget == 1 || dragTarget == 2 || dragTarget == 4 || dragTarget == 5) {
			p->m_seekDragging = 0;
			return;
		}
		if (p->m_seek.GetSafeHwnd())
			p->m_seek.SetPos(pos);
		if (og && ::IsWindow(og->GetSafeHwnd())) {
			extern int hsc;
			if (hsc == 0) hsc = 1;
			og->m_time.SetPos(pos);
			og->SendMessage(WM_HSCROLL, MAKEWPARAM(SB_THUMBPOSITION, pos), (LPARAM)og->m_time.GetSafeHwnd());
			if (hsc == 1) hsc = 0;
		}
		p->m_seekHoldPos = pos;
		p->m_seekHoldUntil = GetTickCount64() + 800;
		p->m_seekDragging = 0;
		return;
	}

	if (nSBCode == TB_ENDTRACK || nSBCode == SB_ENDSCROLL) {
		extern int hsc;
		if (hsc == 1) hsc = 0;
		p->m_seekDragging = 0;
	}
}

static void MpSleepEditCb(void* ctx, LPCTSTR text)
{
	CMediaPlayerDlg* p = (CMediaPlayerDlg*)ctx;
	if (!p || !text || !text[0]) return;
	int mins = _ttoi(text);
	if (mins < 1) return;
	if (mins > 240) mins = 240;
	// 同じ値の再通知（初期 SetWindowText / KILLFOCUS）でタイマーを振り直さない
	if (mins == savedata.mpSleepMin) return;
	p->ApplySleepTimer(mins);
}

static void MpSleepChoiceCb(void* ctx, int /*index*/, LPCTSTR text)
{
	CMediaPlayerDlg* p = (CMediaPlayerDlg*)ctx;
	if (!p || !text || !text[0]) return;
	// 「—」等のプレースホルダ（現在値が長めリスト外のとき）
	if (text[0] < _T('0') || text[0] > _T('9')) return;
	int mins = _ttoi(text);
	if (mins < 1) return;
	if (mins > 240) mins = 240;
	if (mins == savedata.mpSleepMin) return;
	p->ApplySleepTimer(mins);
}

// メニュー内アラーム用（無効中もコンボの選択を保持）
static int g_mpMenuAlarmH = 8;
static int g_mpMenuAlarmM = 0;
static BOOL g_mpMenuAlarmDraftValid = FALSE;

static void MpAlarmHourCb(void* ctx, int index, LPCTSTR /*text*/)
{
	CMediaPlayerDlg* p = (CMediaPlayerDlg*)ctx;
	if (!p || index < 0 || index > 23) return;
	g_mpMenuAlarmH = index;
	g_mpMenuAlarmDraftValid = TRUE;
	// OFF 中も選択を保持。ON 中は即保存してタイマー更新。
	if (savedata.mpAlarmHour >= 0) {
		savedata.mpAlarmHour = index;
		MpPersistSavedataQuick();
		MpAlarmEnsureTimer(p);
	}
}

static void MpAlarmMinCb(void* ctx, int index, LPCTSTR /*text*/)
{
	CMediaPlayerDlg* p = (CMediaPlayerDlg*)ctx;
	if (!p || index < 0 || index > 59) return;
	g_mpMenuAlarmM = index;
	g_mpMenuAlarmDraftValid = TRUE;
	if (savedata.mpAlarmHour >= 0) {
		savedata.mpAlarmMin = index;
		MpPersistSavedataQuick();
		MpAlarmEnsureTimer(p);
	}
}

static void MpRemotePortCb(void* ctx, LPCTSTR text)
{
	CMediaPlayerDlg* p = (CMediaPlayerDlg*)ctx;
	if (!p || !text || !text[0]) return;
	int port = _ttoi(text);
	if (port < 1024 || port > 65535) return;
	if (savedata.mpRemotePort == port) return;
	savedata.mpRemotePort = port;
	MpPersistSavedataQuick();
	if (savedata.mpRemoteOn)
		MpRemoteEnsureRunning(p->GetSafeHwnd());
}

void CMediaPlayerDlg::ApplyPracticeTempoPercent(int pct)
{
	if (!og || !::IsWindow(og->GetSafeHwnd())) return;
	if (pct < 25) pct = 25;
	if (pct > 200) pct = 200;
	// スライダー 0..400、200=100%
	const int pos = pct * 2;
	og->m_tempo_sl.SetPos(pos, FALSE);
	if (m_tempo.GetSafeHwnd())
		m_tempo.SetPos(pos, FALSE);
	tempo = pos;
	DougaApplyTempoToVideoRate();
	UpdateSoundAdjLabels();
}

void CMediaPlayerDlg::OnPracticeTempo50() { ApplyPracticeTempoPercent(50); }
void CMediaPlayerDlg::OnPracticeTempo75() { ApplyPracticeTempoPercent(75); }
void CMediaPlayerDlg::OnPracticeTempo100() { ApplyPracticeTempoPercent(100); }

void CMediaPlayerDlg::SetPhraseAbAroundNow()
{
	if (!og || !::IsWindow(og->GetSafeHwnd())) return;
	int sec = savedata.mpPhraseSec;
	if (sec < 1) sec = 4;
	if (sec > 60) sec = 60;
	const int mn = og->m_time.GetMinValue();
	const int mx = og->m_time.GetMaxValue();
	const int now = og->m_time.GetPos();
	int half = 0;
	if (wavbit_sample_Hz > 0) {
		half = wavbit_sample_Hz * sec;
		// mode==-10 は /100 縮尺のスライダー
		if (mode == -10) half /= 100;
	} else {
		half = (mx - mn) / 40; // フォールバック: 全長の約2.5%
		if (half < 1) half = 1;
	}
	int a = now - half;
	int b = now + half;
	if (a < mn) a = mn;
	if (b > mx) b = mx;
	if (savedata.mpPhraseSnapBeat && savedata.mpDetectedBpm > 0 && wavbit_sample_Hz > 0) {
		const double beatFrames = (60.0 * (double)wavbit_sample_Hz) / (double)savedata.mpDetectedBpm;
		auto snap = [&](int v) -> int {
			const double rel = (double)(v - mn) / beatFrames;
			const int n = (int)floor(rel + 0.5);
			int out = mn + (int)(n * beatFrames + 0.5);
			if (out < mn) out = mn;
			if (out > mx) out = mx;
			return out;
		};
		a = snap(a);
		b = snap(b);
		if (b <= a) b = min(mx, a + (int)(beatFrames + 0.5));
	}
	if (b <= a) b = (a < mx) ? (a + 1) : a;
	m_abApos = a;
	m_abBpos = b;
	m_abLoopCount = 0;
	m_seek.SetAB(m_abApos, m_abBpos);
	MirrorSeekVol();
}

void CMediaPlayerDlg::OnPhraseAbNow()
{
	SetPhraseAbAroundNow();
}

void CMediaPlayerDlg::ClearWaveOverview()
{
	InterlockedIncrement(&m_waveGen);
	m_wavePeakN = 0;
	m_wavePath[0] = 0;
	m_jacketRemBucket = -1;
	ZeroMemory(m_wavePeaks, sizeof(m_wavePeaks));
	if (m_seek.GetSafeHwnd())
		m_seek.ClearWavePeaks();
}

struct MpWaveJob {
	HWND hwnd;
	LONG gen;
	TCHAR path[1024];
	float peaksL[PRO_WAVE_PEAKS];
	float peaksR[PRO_WAVE_PEAKS];
	int peakN;
};

static UINT AFX_CDECL MpWaveOverviewThread(LPVOID p)
{
	MpWaveJob* job = (MpWaveJob*)p;
	if (!job) return 0;
	int total = 0;
	job->peakN = ProAudio_BuildWaveOverview(job->path, job->peaksL, job->peaksR, PRO_WAVE_PEAKS, total);
	(void)total;
	if (job->hwnd && ::IsWindow(job->hwnd))
		::PostMessage(job->hwnd, WM_MP_WAVE_DONE, (WPARAM)job->gen, (LPARAM)job);
	else
		free(job);
	return 0;
}

void CMediaPlayerDlg::KickWaveOverview()
{
	if (!savedata.mpSeekWave || !::IsWindow(GetSafeHwnd()) || !m_seek.GetSafeHwnd())
		return;
	if (filen.IsEmpty()) return;
	// 同じ曲は再走査しない（トグルや Clear で path を空にする）。失敗時もライブ波形は別途積む。
	if (m_wavePath[0] && _tcscmp(m_wavePath, filen) == 0)
		return;
	if (InterlockedCompareExchange(&m_waveBusy, 1, 0) != 0)
		return;

	_tcsncpy(m_wavePath, filen, 1023);
	m_wavePath[1023] = 0;
	// ライブ充填を消さない（WAV 成功時のみ SetWavePeaks で置換）
	m_wavePeakN = 0;

	MpWaveJob* job = (MpWaveJob*)malloc(sizeof(MpWaveJob));
	if (!job) {
		InterlockedExchange(&m_waveBusy, 0);
		return;
	}
	ZeroMemory(job, sizeof(*job));
	job->hwnd = m_hWnd;
	job->gen = InterlockedIncrement(&m_waveGen);
	_tcsncpy(job->path, m_wavePath, 1023);
	job->path[1023] = 0;
	if (!AfxBeginThread(MpWaveOverviewThread, job, THREAD_PRIORITY_BELOW_NORMAL)) {
		free(job);
		InterlockedExchange(&m_waveBusy, 0);
	}
}

LRESULT CMediaPlayerDlg::OnWaveOverviewDone(WPARAM wParam, LPARAM lParam)
{
	MpWaveJob* job = (MpWaveJob*)lParam;
	InterlockedExchange(&m_waveBusy, 0);
	if (!job) return 0;
	const LONG gen = (LONG)wParam;
	if (gen != m_waveGen || !savedata.mpSeekWave) {
		free(job);
		return 0;
	}
	// L/R の大きい方をモノピークに畳む → スライダー上限 1024 に間引き
	const int srcN = job->peakN;
	if (srcN <= 0) {
		// 非WAV等: ライブ波形を消さない
		free(job);
		return 0;
	}
	int dstN = srcN;
	if (dstN > 1024) dstN = 1024;
	if (dstN > CCustomRangeSliderCtrl::kWavePeaksMax)
		dstN = CCustomRangeSliderCtrl::kWavePeaksMax;
	ZeroMemory(m_wavePeaks, sizeof(m_wavePeaks));
	for (int i = 0; i < dstN; ++i) {
		int a = (srcN <= dstN) ? i : (i * srcN / dstN);
		int b = (srcN <= dstN) ? (i + 1) : ((i + 1) * srcN / dstN);
		if (b <= a) b = a + 1;
		if (b > srcN) b = srcN;
		float mx = 0.f;
		for (int j = a; j < b; ++j) {
			float v = job->peaksL[j];
			if (job->peaksR[j] > v) v = job->peaksR[j];
			if (v > mx) mx = v;
		}
		m_wavePeaks[i] = mx;
	}
	m_wavePeakN = dstN;
	if (m_seek.GetSafeHwnd())
		m_seek.SetWavePeaks(m_wavePeaks, m_wavePeakN);
	free(job);
	return 0;
}

void CMediaPlayerDlg::OnLrcExpand()
{
	savedata.mpLrcExpand = savedata.mpLrcExpand ? 0 : 1;
	if (m_lrcExpand.GetSafeHwnd())
		m_lrcExpand.SetWindowText(savedata.mpLrcExpand ? L"▴" : L"▾");
	DoLayout();
	CCC_GroupBoxesBack(GetSafeHwnd());
	if (savedata.mpLrcExpand && m_lrcView.GetSafeHwnd()) {
		// グループより前面へ(不透明GBがGDI歌詞を覆わないよう z を確保)
		m_lrcView.SetWindowPos(&CWnd::wndTop, 0, 0, 0, 0,
			SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
		if (og && og->lrcnum >= 2) {
			const int n = og->lrcnum - 1;
			m_lrcView.SetLines(og->lrc, n > 0 ? n : 0, og->lrctm, og->lrcnum);
			extern double OggGetLyricsPlaySec();
			m_lrcView.SetPlaySec(OggGetLyricsPlaySec());
			m_lrcView.BeginCatchFromTop(); // 途中拡大: 頭から該当行へ高速 chase
		} else {
			m_lrcView.Clear();
		}
		m_lrcView.Invalidate(FALSE);
		m_lrcView.UpdateWindow();
	}
	RefreshListAfterLayout();
	RedrawWindow(NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
	if (savedata.mpLrcExpand && m_lrcView.GetSafeHwnd()) {
		// 全面再描画後に歌詞GDIを最後に載せ直す(追従スクロールが消えるのを防ぐ)
		m_lrcView.Invalidate(FALSE);
		m_lrcView.UpdateWindow();
	}
	MpPersistSavedataQuick();
}

void CMediaPlayerDlg::OnToolsToggle()
{
	// 左クリックでメニュー（並べ替えパネル・欠損整理などを一覧）
	if (!m_toolsToggle.GetSafeHwnd()) return;
	CRect r; m_toolsToggle.GetWindowRect(&r);
	ShowToolsExtrasMenu(CPoint(r.left, r.bottom));
}

void CMediaPlayerDlg::OnToolsPanelToggle()
{
	savedata.mpToolsOpen = savedata.mpToolsOpen ? 0 : 1;
	UpdateQueueChrome();
	DoLayout();
	CCC_GroupBoxesBack(GetSafeHwnd());
	RefreshListAfterLayout();
	RedrawWindow(NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
	MpPersistSavedataQuick();
}

void CMediaPlayerDlg::OnFindFilter()
{
	savedata.mpFindFilter = (m_findFilter.GetCheck() == BST_CHECKED) ? 1 : 0;
	RefreshList(TRUE);
	MpPersistSavedataQuick();
}

void CMediaPlayerDlg::OnFindRegex()
{
	savedata.mpFindRegex = (m_findRegex.GetCheck() == BST_CHECKED) ? 1 : 0;
	RefreshList(TRUE);
	MpPersistSavedataQuick();
}

void CMediaPlayerDlg::OnSortName() { MpSortPlaylistByKey(1); RefreshList(TRUE); MpPersistSavedataQuick(); }
void CMediaPlayerDlg::OnSortArt()  { MpSortPlaylistByKey(2); RefreshList(TRUE); MpPersistSavedataQuick(); }
void CMediaPlayerDlg::OnSortAlb()  { MpSortPlaylistByKey(3); RefreshList(TRUE); MpPersistSavedataQuick(); }
void CMediaPlayerDlg::OnSortTime() { MpSortPlaylistByKey(4); RefreshList(TRUE); MpPersistSavedataQuick(); }

void CMediaPlayerDlg::SyncSortModeButtons()
{
	const int key = savedata.mpSortKey;
	const BOOL asc = savedata.mpSortAsc != 0;
	const COLORREF onS = RGB(120, 190, 255), onE = RGB(60, 140, 230);
	const COLORREF offS = RGB(230, 245, 255), offE = RGB(190, 220, 245);
	auto base = [](int k) -> CString {
		if (k == 1) return LL14(L"名前", L"Name", L"Nom", L"Nome", L"Nombre", L"이름", L"名称", L"الاسم", L"Имя", L"Name", L"Nome", L"Naam", L"Nazwa", L"Ad");
		if (k == 2) return LL14(L"Art", L"Art", L"Art", L"Art", L"Art", L"Art", L"艺", L"فن", L"Исп", L"Art", L"Art", L"Art", L"Art", L"San");
		if (k == 3) return LL14(L"Alb", L"Alb", L"Alb", L"Alb", L"Alb", L"Alb", L"专", L"ألب", L"Альб", L"Alb", L"Alb", L"Alb", L"Alb", L"Alb");
		return LL14(L"時間", L"Time", L"Durée", L"Durata", L"Tiempo", L"시간", L"时间", L"وقت", L"Время", L"Zeit", L"Tempo", L"Tijd", L"Czas", L"Sure");
	};
	auto apply = [&](CCustomStandardButton& btn, int k) {
		if (!btn.GetSafeHwnd()) return;
		const BOOL on = (key == k);
		CString t = base(k);
		if (on) t += asc ? _T("↑") : _T("↓");
		CString cur; btn.GetWindowText(cur);
		if (cur != t) btn.SetWindowText(t);
		MpSetPushToggle(btn, on, onS, onE, offS, offE);
	};
	apply(m_sortName, 1);
	apply(m_sortArt, 2);
	apply(m_sortAlb, 3);
	apply(m_sortTime, 4);
}

void CMediaPlayerDlg::OnAddFolder()
{
	if (!pl) return;
	BROWSEINFO bi; ZeroMemory(&bi, sizeof(bi));
	TCHAR path[MAX_PATH] = { 0 };
	bi.hwndOwner = GetSafeHwnd();
	bi.pszDisplayName = path;
	bi.lpszTitle = LL14(L"追加するフォルダを選んでください", L"Select a folder to add", L"Choisir un dossier", L"Scegli una cartella", L"Elija una carpeta", L"추가할 폴더 선택", L"选择要添加的文件夹", L"اختر مجلدًا للإضافة", L"Выберите папку", L"Ordner zum Hinzufugen", L"Selecione uma pasta", L"Selecteer een map", L"Wybierz folder", L"Eklenecek klasoru seçin");
	bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
	LPITEMIDLIST pidl = SHBrowseForFolder(&bi);
	if (!pidl) return;
	if (SHGetPathFromIDList(pidl, path))
		pl->Fol(path);
	CoTaskMemFree(pidl);
	RefreshList(TRUE);
}

void CMediaPlayerDlg::OnEditSelAll()
{
	if (!m_list.GetSafeHwnd()) return;
	const int n = m_list.GetItemCount();
	m_list.SetRedraw(FALSE);
	for (int i = 0; i < n; ++i)
		m_list.SetItemState(i, LVIS_SELECTED, LVIS_SELECTED);
	m_list.SetRedraw(TRUE);
	m_list.Invalidate(FALSE);
	SyncSelectionToPlaylist();
}

void CMediaPlayerDlg::OnEditCopy()
{
	if (!pl || !::IsWindow(pl->GetSafeHwnd())) return;
	pl->CopySelectionToClipboard();
}

void CMediaPlayerDlg::OnEditCut()
{
	if (!pl || !::IsWindow(pl->GetSafeHwnd())) return;
	if (pl->CopySelectionToClipboard())
		pl->Del();
}

void CMediaPlayerDlg::OnEditPaste()
{
	if (!pl || !::IsWindow(pl->GetSafeHwnd())) return;
	pl->PasteFromClipboard();
}

void CMediaPlayerDlg::OnEditUndo()
{
	if (!pl || !::IsWindow(pl->GetSafeHwnd())) return;
	pl->UndoLastDelete();
}

void CMediaPlayerDlg::OnEditRedo()
{
	if (!pl || !::IsWindow(pl->GetSafeHwnd())) return;
	pl->RedoLastEdit();
}

void MpInvalidateOpeningButtons()
{
	extern CMediaPlayerDlg* mp;
	if (!mp || !::IsWindow(mp->GetSafeHwnd())) return;
	CWnd* w[4] = { &mp->m_libToggle, &mp->m_histToggle, &mp->m_tempToggle, &mp->m_itemdel };
	for (int i = 0; i < 4; ++i) {
		if (w[i]->GetSafeHwnd())
			w[i]->Invalidate(FALSE);
	}
}

void CMediaPlayerDlg::EnsureLibControls()
{
	CRect rc(0, 0, 40, 20);
	BOOL createdLibChild = FALSE;
	if (!m_plRailBg.GetSafeHwnd()) {
		m_plRailBg.Create(_T(""), WS_CHILD | SS_NOTIFY, rc, this, IDC_MP_PLRAILBG);
		m_plRailBg.SetAeroMode(FALSE);
		m_plRailBg.SetSolidFill(TRUE, COLOR_DIALOG_BG);
		m_plRailBg.ShowWindow(SW_HIDE);
		createdLibChild = TRUE;
	}
	if (!m_libToggle.GetSafeHwnd()) {
		m_libToggle.Create(_T("Lib"), WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | WS_TABSTOP, rc, this, IDC_MP_LIBTOGGLE);
		createdLibChild = TRUE;
	}
	if (m_libToggle.GetSafeHwnd()) {
		m_libToggle.SetGradation(RGB(230, 240, 255), RGB(190, 210, 240), 0, TRUE);
		m_libToggle.SetFlat(FALSE);
		m_libToggle.SetAeroMode(FALSE);
	}
	if (!m_histToggle.GetSafeHwnd()) {
		m_histToggle.Create(_T("Hist"), WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | WS_TABSTOP, rc, this, IDC_MP_HISTTOGGLE);
		createdLibChild = TRUE;
	}
	if (m_histToggle.GetSafeHwnd()) {
		m_histToggle.SetGradation(RGB(255, 240, 230), RGB(240, 200, 170), 0, TRUE);
		m_histToggle.SetFlat(FALSE);
		m_histToggle.SetAeroMode(FALSE);
	}
	if (!m_tempToggle.GetSafeHwnd()) {
		m_tempToggle.Create(_T("Temp"), WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | WS_TABSTOP, rc, this, IDC_MP_TEMPTOGGLE);
		MpMakePushToggle(&m_tempToggle);
		m_tempToggle.SetCheck(savedata.mpTempOpen ? BST_CHECKED : BST_UNCHECKED);
		createdLibChild = TRUE;
	}
	if (m_tempToggle.GetSafeHwnd()) {
		m_tempToggle.SetGradation(RGB(235, 255, 235), RGB(180, 230, 180), 0, TRUE);
		m_tempToggle.SetFlat(FALSE);
		m_tempToggle.SetAeroMode(FALSE);
	}
	if (!m_libAddRoot.GetSafeHwnd()) {
		m_libAddRoot.Create(LL14(L"ルート追加", L"Add root", L"Aj. racine", L"Agg. radice", L"Añadir raiz", L"루트 추가", L"添加根", L"إضافة جذر", L"Добавить корень", L"Wurzel +", L"Add raiz", L"Wortel +", L"Dodaj korzen", L"Kok +"),
			WS_CHILD | BS_PUSHBUTTON | WS_TABSTOP, rc, this, IDC_MP_LIBADDROOT);
		m_libAddRoot.SetGradation(RGB(220, 240, 230), RGB(180, 220, 200), 0, TRUE);
		createdLibChild = TRUE;
	}
	if (!m_libAddPl.GetSafeHwnd()) {
		m_libAddPl.Create(LL14(L"PLへ追加", L"Add to PL", L"Aj. a liste", L"Agg. a PL", L"Aadir a PL", L"목록에 추가", L"加入列表", L"إضافة للقائمة", L"В плейлист", L"Zur PL", L"Para PL", L"Naar PL", L"Do listy", L"Listeye"),
			WS_CHILD | BS_PUSHBUTTON | WS_TABSTOP, rc, this, IDC_MP_LIBADDPL);
		m_libAddPl.SetGradation(RGB(255, 240, 220), RGB(240, 200, 160), 0, TRUE);
		createdLibChild = TRUE;
	}
	if (!m_libTree.GetSafeHwnd()) {
#ifndef TVS_NOHSCROLL
#define TVS_NOHSCROLL 0x8000
#endif
		m_libTree.Create(WS_CHILD | WS_BORDER | TVS_HASLINES | TVS_LINESATROOT | TVS_HASBUTTONS | TVS_SHOWSELALWAYS | TVS_INFOTIP | TVS_NOHSCROLL,
			rc, this, IDC_MP_LIBTREE);
		m_libTree.SetAeroMode(FALSE);
		createdLibChild = TRUE;
	}
	if (!m_libAlbums.GetSafeHwnd()) {
		m_libAlbums.Create(WS_CHILD | WS_BORDER | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS | LVS_NOCOLUMNHEADER,
			rc, this, IDC_MP_LIBALBUMS);
		m_libAlbums.SetExtendedStyle(LVS_EX_FULLROWSELECT | LVS_EX_LABELTIP);
		m_libAlbums.InsertColumn(0, _T("Album"), LVCFMT_LEFT, 120);
		m_libAlbums.SetAeroMode(FALSE);
		m_libAlbums.DragAcceptFiles(TRUE);
		createdLibChild = TRUE;
	}
	if (!m_histList.GetSafeHwnd()) {
		m_histList.Create(WS_CHILD | WS_BORDER | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS | LVS_NOCOLUMNHEADER,
			rc, this, IDC_MP_HISTLIST);
		m_histList.SetExtendedStyle(LVS_EX_FULLROWSELECT | LVS_EX_LABELTIP);
		m_histList.InsertColumn(0, _T("History"), LVCFMT_LEFT, 200);
		m_histList.SetAeroMode(FALSE);
		createdLibChild = TRUE;
	}
	if (!m_emptyFolder.GetSafeHwnd()) {
		m_emptyFolder.Create(LL14(L"フォルダをドロップ / 開く", L"Drop or open a folder", L"Deposer/ouvrir un dossier", L"Trascina/apri cartella", L"Soltar/abrir carpeta", L"폴더 드롭 / 열기", L"拖放/打开文件夹", L"إسقاط/فتح مجلد", L"Перетащите/откройте папку", L"Ordner ablegen/öffnen", L"Soltar/abrir pasta", L"Map neerzetten/openen", L"Upuść/otwórz folder", L"Klasör birak/ac"),
			WS_CHILD | BS_PUSHBUTTON | WS_TABSTOP, rc, this, IDC_MP_EMPTYFOLDER);
		m_emptyFolder.SetGradation(RGB(220, 245, 230), RGB(170, 220, 190), 0, TRUE);
		MpArmFileDropForward(&m_emptyFolder, this);
		createdLibChild = TRUE;
	}
	if (!m_emptyM3u.GetSafeHwnd()) {
		m_emptyM3u.Create(LL14(L"m3u を開く", L"Open m3u", L"Ouvrir m3u", L"Apri m3u", L"Abrir m3u", L"m3u 열기", L"打开 m3u", L"فتح m3u", L"Открыть m3u", L"m3u öffnen", L"Abrir m3u", L"m3u openen", L"Otwórz m3u", L"m3u ac"),
			WS_CHILD | BS_PUSHBUTTON | WS_TABSTOP, rc, this, IDC_MP_EMPTYM3U);
		m_emptyM3u.SetGradation(RGB(230, 240, 255), RGB(180, 205, 240), 0, TRUE);
		MpArmFileDropForward(&m_emptyM3u, this);
		createdLibChild = TRUE;
	}
	if (m_fontChk.GetSafeHandle()) {
		if (m_libToggle.GetSafeHwnd()) m_libToggle.SetFont(&m_fontChk);
		if (m_histToggle.GetSafeHwnd()) m_histToggle.SetFont(&m_fontChk);
		if (m_tempToggle.GetSafeHwnd()) m_tempToggle.SetFont(&m_fontChk);
		if (m_libAddRoot.GetSafeHwnd()) m_libAddRoot.SetFont(&m_fontChk);
		if (m_libAddPl.GetSafeHwnd()) m_libAddPl.SetFont(&m_fontChk);
		if (m_emptyFolder.GetSafeHwnd()) m_emptyFolder.SetFont(&m_fontChk);
		if (m_emptyM3u.GetSafeHwnd()) m_emptyM3u.SetFont(&m_fontChk);
	}
	if (m_fontList.GetSafeHandle()) {
		if (m_libTree.GetSafeHwnd()) m_libTree.SetFont(&m_fontList);
		if (m_libAlbums.GetSafeHwnd()) m_libAlbums.SetFont(&m_fontList);
		if (m_histList.GetSafeHwnd()) m_histList.SetFont(&m_fontList);
	}
	// FinishBlur/CaptionApply より後に作られる子は OpaqueFixer が乗らない。
	// 再適用しないと Win11 アクリル上でツリー/アルバム/履歴が透ける。
	// 未表示時は初回 OnShowWindow の ApplyGlass が載せるので、表示後の追加分だけ再適用。
	if (createdLibChild && IsWindowVisible())
		PostMessage(CCC_MSG_REAPPLY_OPAQUE_FIXERS, 0, 0);
}

CString CMediaPlayerDlg::LibRootsFilePath() const
{
	TCHAR base[MAX_PATH] = { 0 };
	if (FAILED(SHGetFolderPath(NULL, CSIDL_LOCAL_APPDATA, NULL, SHGFP_TYPE_CURRENT, base)))
		return CString();
	CString dir = base;
	dir += _T("\\oggYSED");
	CreateDirectory(dir, NULL);
	return dir + _T("\\libroots.txt");
}

void CMediaPlayerDlg::LibLoadUserRoots(CString* outs, int maxN, int& outN)
{
	outN = 0;
	if (!outs || maxN <= 0) return;
	const CString fp = LibRootsFilePath();
	if (fp.IsEmpty()) return;
	CStdioFile f;
	if (!f.Open(fp, CFile::modeRead | CFile::typeText | CFile::shareDenyWrite))
		return;
	CString line;
	while (f.ReadString(line) && outN < maxN) {
		line.Trim();
		if (line.IsEmpty()) continue;
		if (PathIsDirectory(line))
			outs[outN++] = line;
	}
	f.Close();
}

void CMediaPlayerDlg::LibSaveUserRoots(const CString* roots, int n)
{
	const CString fp = LibRootsFilePath();
	if (fp.IsEmpty() || !roots) return;
	CStdioFile f;
	if (!f.Open(fp, CFile::modeCreate | CFile::modeWrite | CFile::typeText | CFile::shareExclusive))
		return;
	for (int i = 0; i < n; i++) {
		if (!roots[i].IsEmpty())
			f.WriteString(roots[i] + _T("\n"));
	}
	f.Close();
}

int CMediaPlayerDlg::LibAllocPath(LPCTSTR path)
{
	if (!path || !path[0]) return -1;
	if (m_libPathN >= kLibPathMax) return -1;
	m_libPathBag[m_libPathN] = path;
	return m_libPathN++;
}

CString CMediaPlayerDlg::LibItemPath(HTREEITEM h) const
{
	if (!h || !m_libTree.GetSafeHwnd()) return CString();
	const LPARAM lp = m_libTree.GetItemData(h);
	const int idx = (int)lp - 1;
	if (idx < 0 || idx >= m_libPathN) return CString();
	return m_libPathBag[idx];
}

static BOOL LibDirHasSubdir(LPCTSTR folder)
{
	if (!folder || !folder[0]) return FALSE;
	CString pat = folder;
	if (pat.Right(1) != _T("\\")) pat += _T("\\");
	pat += _T("*.*");
	CFileFind ff;
	BOOL b = ff.FindFile(pat);
	while (b) {
		b = ff.FindNextFile();
		if (ff.IsDots()) continue;
		if (ff.IsDirectory()) { ff.Close(); return TRUE; }
	}
	ff.Close();
	return FALSE;
}

static int LibCountAudioFiles(LPCTSTR folder)
{
	if (!folder || !folder[0]) return 0;
	static const TCHAR* exts[] = {
		_T(".mp3"), _T(".ogg"), _T(".flac"), _T(".wav"), _T(".m4a"), _T(".aac"),
		_T(".opus"), _T(".wma"), _T(".aif"), _T(".aiff"), _T(".dsf"), _T(".dff"),
		_T(".tta"), NULL
	};
	CString pat = folder;
	if (pat.Right(1) != _T("\\")) pat += _T("\\");
	pat += _T("*.*");
	int n = 0;
	CFileFind ff;
	BOOL b = ff.FindFile(pat);
	while (b) {
		b = ff.FindNextFile();
		if (ff.IsDots() || ff.IsDirectory()) continue;
		CString name = ff.GetFileName();
		name.MakeLower();
		for (int i = 0; exts[i]; i++) {
			const int el = (int)_tcslen(exts[i]);
			if (name.GetLength() >= el && name.Right(el) == exts[i]) { n++; break; }
		}
	}
	ff.Close();
	return n;
}

void CMediaPlayerDlg::LibFitNoHScroll(CWnd* pList)
{
	if (!pList || !pList->GetSafeHwnd()) return;
	HWND h = pList->GetSafeHwnd();
	CRect rc; ::GetClientRect(h, &rc);
	int w = rc.Width() - 4;
	if (w < 40) w = 40;
	ListView_SetColumnWidth(h, 0, w);
	::ShowScrollBar(h, SB_HORZ, FALSE);
}

// 操作ガイドのミニマップクリック → 該当パーツを 0.8 秒だけ枠で光らせる
LRESULT CMediaPlayerDlg::OnMpHelpHighlight(WPARAM wParam, LPARAM lParam)
{
	if (!::IsWindow(GetSafeHwnd())) return 0;
	m_pulseHighlightId = (int)wParam;
	m_pulseUntil = GetTickCount() + 800;
	// lParam==1: ガイドの Soft3D 章を開いた合図。バナー上でツアーヒントを流す。
	if (lParam == 1 && IsBannerSoft3D())
		m_soft3dTourUntil = GetTickCount() + 6000;
	Invalidate(FALSE);
	return 0;
}

void CMediaPlayerDlg::DrawHighlightPulse(CDC* pDC)
{
	if (!pDC || m_pulseHighlightId < 0) return;
	const DWORD now = GetTickCount();
	if (now >= m_pulseUntil) {
		m_pulseHighlightId = -1;
		return;
	}
	CRect rc;
	switch (m_pulseHighlightId) {
	case 0: // Lib
		if (m_plRailRect.IsRectEmpty()) return;
		rc = m_plRailRect;
		break;
	case 1: // Banner
		if (m_bannerRect.IsRectEmpty()) return;
		rc = m_bannerRect;
		break;
	case 2: // Play
		if (m_play.GetSafeHwnd()) m_play.GetWindowRect(&rc);
		else return;
		ScreenToClient(&rc);
		break;
	case 3: // Sound
		if (m_vol.GetSafeHwnd()) m_vol.GetWindowRect(&rc);
		else return;
		ScreenToClient(&rc);
		break;
	case 4: // List
		if (m_list.GetSafeHwnd()) m_list.GetWindowRect(&rc);
		else return;
		ScreenToClient(&rc);
		break;
	case 5: // Lyrics
		if (m_lrc.GetSafeHwnd()) m_lrc.GetWindowRect(&rc);
		else if (!m_infoPanelRect.IsRectEmpty()) rc = m_infoPanelRect;
		else return;
		if (m_lrc.GetSafeHwnd()) ScreenToClient(&rc);
		break;
	case 6: // Tools
		if (m_toolsToggle.GetSafeHwnd()) m_toolsToggle.GetWindowRect(&rc);
		else return;
		ScreenToClient(&rc);
		break;
	default:
		return;
	}
	rc.InflateRect(2, 2);
	CPen pen(PS_SOLID, 2, RGB(255, 160, 60));
	CPen* old = pDC->SelectObject(&pen);
	CBrush* oldBr = (CBrush*)pDC->SelectStockObject(NULL_BRUSH);
	pDC->Rectangle(&rc);
	if (oldBr) pDC->SelectObject(oldBr);
	pDC->SelectObject(old);
	// パルス中は次フレームも再描画
	InvalidateRect(&rc, FALSE);
}

void CMediaPlayerDlg::DrawTrackFadeOverlay(CDC* pDC, const CRect& rc)
{
	if (!pDC || rc.IsRectEmpty() || m_trackFadeStart == 0) return;
	/* ジャケット矩形への適用は呼び出し側で除外済み。念のため拒否 */
	if (!m_jacketRect.IsRectEmpty() && rc.EqualRect(m_jacketRect))
		return;
	extern volatile LONG g_xfInProgress, g_xfOpening;
	extern ULONGLONG g_xfJacketStableUntil;
	if (InterlockedCompareExchange(&g_xfInProgress, 0, 0)
		|| InterlockedCompareExchange(&g_xfOpening, 0, 0)
		|| (g_xfJacketStableUntil != 0 && GetTickCount64() < g_xfJacketStableUntil)) {
		m_trackFadeStart = 0;
		return;
	}
	const DWORD el = GetTickCount() - m_trackFadeStart;
	if (el >= 260) {
		m_trackFadeStart = 0;
		return;
	}
	const int a = 220 - (int)(el * 220 / 260);
	if (a <= 0) return;
	const int w = rc.Width(), h = rc.Height();
	if (w < 2 || h < 2) return;
	BITMAPINFO bi = {};
	bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
	bi.bmiHeader.biWidth = w;
	bi.bmiHeader.biHeight = -h;
	bi.bmiHeader.biPlanes = 1;
	bi.bmiHeader.biBitCount = 32;
	bi.bmiHeader.biCompression = BI_RGB;
	void* bits = nullptr;
	HBITMAP dib = ::CreateDIBSection(pDC->GetSafeHdc(), &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
	if (!dib || !bits) return;
	CDC mem;
	mem.CreateCompatibleDC(pDC);
	HGDIOBJ old = ::SelectObject(mem.GetSafeHdc(), dib);
	mem.FillSolidRect(0, 0, w, h, RGB(12, 14, 22));
	BLENDFUNCTION bf = {};
	bf.BlendOp = AC_SRC_OVER;
	bf.SourceConstantAlpha = (BYTE)a;
	bf.AlphaFormat = 0;
	::AlphaBlend(pDC->GetSafeHdc(), rc.left, rc.top, w, h, mem.GetSafeHdc(), 0, 0, w, h, bf);
	::SelectObject(mem.GetSafeHdc(), old);
	::DeleteObject(dib);
	InvalidateRect(&rc, FALSE);
}

void CMediaPlayerDlg::UpdateUxStatusAndChips()
{
	CString status;
	CString chip;
	CWnd* pFocus = GetFocus();
	if (pFocus && ::IsWindow(pFocus->GetSafeHwnd())) {
		const int id = pFocus->GetDlgCtrlID();
		if (id == IDC_MP_FIND)
			status = LL14(L"検索欄: Enter で次候補", L"Find: Enter = next hit", L"Recherche: Entree = suivant", L"Cerca: Invio = successivo", L"Buscar: Enter = siguiente", L"검색: Enter=다음", L"搜索：Enter 下一个", L"بحث: Enter التالي", L"Поиск: Enter — далее", L"Suche: Enter = naechster", L"Busca: Enter = proximo", L"Zoeken: Enter = volgende", L"Szukaj: Enter = następny", L"Ara: Enter = sonraki");
		else if (id == IDC_MP_PLAY || id == IDC_MP_PAUSE)
			status = LL14(L"再生操作: Space でも切替", L"Playback: Space also toggles", L"Lecture: Espace bascule aussi", L"Play: Spazio alterna", L"Play: Espacio también", L"재생: Space로도 전환", L"播放：也可用 Space 切换", L"تشغيل: Space أيضاً", L"Воспроизведение: Space тоже", L"Wiedergabe: Leertaste wechselt", L"Play: Espaco também", L"Play: Spatie wisselt ook", L"Play: Spacja tez", L"Play: Space de degistirir");
	}
	if (status.IsEmpty()) {
		if (IsBannerSoft3D())
			status = LL14(L"簡易3D: ドラッグ=回転 / ホイール=ズーム / 0=リセット / Ctrl+K=パレット", L"Soft 3D: drag=orbit / wheel=zoom / 0=reset / Ctrl+K=palette", L"Soft 3D: glisser=orbite / molette=zoom / 0=reset / Ctrl+K", L"Soft 3D: trascina=orbita / rotella=zoom / 0=reset / Ctrl+K", L"Soft 3D: arrastrar=órbita / rueda=zoom / 0=reset / Ctrl+K", L"간이3D: 드래그=회전 / 휠=줌 / 0=리셋 / Ctrl+K", L"简易3D：拖=旋转 / 轮=缩放 / 0=复位 / Ctrl+K", L"Soft 3D: سحب=دوران / عجلة=تكبير / 0=تصفير / Ctrl+K", L"Soft 3D: тянуть=облёт / колесо=зум / 0=сброс / Ctrl+K", L"Soft 3D: Ziehen=Orbit / Rad=Zoom / 0=Reset / Ctrl+K", L"Soft 3D: arraste=orbita / roda=zoom / 0=reset / Ctrl+K", L"Soft 3D: slepen=orbit / wiel=zoom / 0=reset / Ctrl+K", L"Soft 3D: przeciągnij=orbita / kółko=zoom / 0=reset / Ctrl+K", L"Soft 3D: sürükle=yörünge / teker=zoom / 0=sıfırla / Ctrl+K");
		else
			status = LL14(L"?:操作ガイド  Ctrl+K:コマンドパレット  Space:再生/一時停止", L"?: guide  Ctrl+K: command palette  Space: play/pause", L"?: guide  Ctrl+K: palette  Espace: lecture/pause", L"?: guida  Ctrl+K: palette  Spazio: play/pausa", L"?: guía  Ctrl+K: paleta  Espacio: play/pausa", L"?:가이드  Ctrl+K:팔레트  Space:재생/일시정지", L"?:指南  Ctrl+K:命令面板  Space:播放/暂停", L"?:دليل  Ctrl+K:لوحة أوامر  Space:تشغيل/إيقاف", L"?:руководство  Ctrl+K:палитра  Space:play/пауза", L"?:Guide  Ctrl+K:Palette  Leertaste:Play/Pause", L"?:guia  Ctrl+K:paleta  Espaco:play/pausa", L"?:gids  Ctrl+K:palet  Spatie:play/pauze", L"?:przewodnik  Ctrl+K:paleta  Spacja:play/pauza", L"?:kılavuz  Ctrl+K:palet  Space:play/duraklat");
	}
	{
		const CString extra = MpFeatStatusLine();
		if (!extra.IsEmpty()) {
			status += L"  ·  ";
			status += extra;
		}
	}
	if (plf)
		chip = LL14(L"Space=一時停止", L"Space=Pause", L"Espace=Pause", L"Spazio=Pausa", L"Espacio=Pausa", L"Space=일시정지", L"Space=暂停", L"Space=إيقاف", L"Space=Пауза", L"Leertaste=Pause", L"Espaco=Pausa", L"Spatie=Pauze", L"Spacja=Pauza", L"Space=Duraklat");
	else
		chip = LL14(L"Space=再生", L"Space=Play", L"Espace=Lecture", L"Spazio=Play", L"Espacio=Play", L"Space=재생", L"Space=播放", L"Space=تشغيل", L"Space=Play", L"Leertaste=Play", L"Espaco=Play", L"Spatie=Play", L"Spacja=Play", L"Space=Play");
	if (IsBannerSoft3D()) {
		chip += L"  |  ";
		chip += LL14(L"0=視点リセット", L"0=Reset view", L"0=Reset vue", L"0=Reset vista", L"0=Restablecer", L"0=시점 리셋", L"0=重置视角", L"0=تصفير العرض", L"0=Сброс вида", L"0=Ansicht zurück", L"0=Redefinir vista", L"0=Weergave reset", L"0=Reset widoku", L"0=Görünüm sifirla");
	}
	if (m_soft3dPerfHintUntil && GetTickCount() < m_soft3dPerfHintUntil
		&& (savedata.soft3dPerfHintDismiss & 1) == 0) {
		chip += L"  |  ";
		chip += LL14(L"クリックで2Dへ", L"Click→2D", L"Clic→2D", L"Clic→2D", L"Clic→2D", L"클릭→2D", L"点击→2D", L"نقر→2D", L"Клик→2D", L"Klick→2D", L"Clique→2D", L"Klik→2D", L"Klik→2D", L"Tik→2D");
	}
	const bool changed = (status != m_uxStatusText) || (chip != m_uxChipText);
	m_uxStatusText = status;
	m_uxChipText = chip;
	if (changed)
		Invalidate(FALSE);
}

void CMediaPlayerDlg::DrawUxStatusBand(CDC* pDC)
{
	if (!pDC) return;
	CRect rc;
	GetClientRect(&rc);
	const int capH = CCC_GetCustomCaptionHeight(m_hWnd);
	const float s = (hD2 > 0.f) ? hD2 : 1.f;
	const int bandH = max(16, (int)(18 * s));
	const int bandPad = max(2, (int)(2 * s));
	CRect band(rc.left + 6, rc.bottom - bandH - bandPad, rc.right - 6, rc.bottom - bandPad);
	if (band.top <= capH) return;
	const int bw = band.Width();
	const int bh = band.Height();
	if (bw <= 0 || bh <= 0) return;

	CDC mem;
	CBitmap bmp;
	if (!mem.CreateCompatibleDC(pDC) || !bmp.CreateCompatibleBitmap(pDC, bw, bh)) {
		pDC->FillSolidRect(&band, RGB(248, 248, 252));
		return;
	}
	CBitmap* oldBmp = mem.SelectObject(&bmp);
	mem.FillSolidRect(0, 0, bw, bh, RGB(248, 248, 252));
	mem.SetBkMode(TRANSPARENT);
	CFont* old = mem.SelectObject(GetFont());
	mem.SetTextColor(RGB(70, 70, 90));
	CString left = m_uxStatusText;
	CString right = m_uxChipText;
	CRect leftRc(0, 0, bw, bh);
	if (!right.IsEmpty()) {
		CSize sz = mem.GetTextExtent(right);
		CRect chipRc(bw - sz.cx - 10, 1, bw - 2, bh - 1);
		mem.FillSolidRect(&chipRc, RGB(255, 236, 210));
		mem.SetTextColor(RGB(120, 70, 20));
		mem.DrawText(right, &chipRc, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
		leftRc.right = chipRc.left - 6;
		mem.SetTextColor(RGB(70, 70, 90));
	}
	mem.DrawText(left, &leftRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
	if (old) mem.SelectObject(old);

#if CCUSTOM_AERO_SUPPORT
	if (CCC_IsWin11() && (CCC_IsAeroEnabled() || CCC_AcrylicCaption(m_hWnd))) {
		CCC_BlitStretchOpaque(pDC->GetSafeHdc(), band.left, band.top, bw, bh,
			mem.GetSafeHdc(), 0, 0, bw, bh);
	}
	else
#endif
	{
		pDC->BitBlt(band.left, band.top, bw, bh, &mem, 0, 0, SRCCOPY);
	}
	mem.SelectObject(oldBmp);
}

LRESULT CMediaPlayerDlg::OnLibBuildLazy(WPARAM, LPARAM)
{
	if (!::IsWindow(GetSafeHwnd())) return 0;
	if (!savedata.mpLibOpen) { m_libBuildPosted = 0; return 0; }
	if (!m_libTreeBuilt)
		LibRebuildTree();
	else
		m_libBuildPosted = 0;
	return 0;
}

void CMediaPlayerDlg::LibRebuildTree()
{
	EnsureLibControls();
	if (!m_libTree.GetSafeHwnd()) return;
	m_libTree.SetRedraw(FALSE);
	m_libTree.DeleteAllItems();
	m_libPathN = 0;
	m_libSelFolder.Empty();
	m_albumN = 0;
	if (m_libAlbums.GetSafeHwnd())
		m_libAlbums.DeleteAllItems();

	auto insertNode = [&](HTREEITEM parent, LPCTSTR title, LPCTSTR path, BOOL lazy) -> HTREEITEM {
		const int idx = path ? LibAllocPath(path) : -1;
		HTREEITEM h = m_libTree.InsertItem(title, parent, TVI_LAST);
		m_libTree.SetItemData(h, (idx >= 0) ? (LPARAM)(idx + 1) : 0);
		if (lazy && path)
			m_libTree.InsertItem(_T("…"), h, TVI_LAST);
		return h;
	};

	HTREEITEM hLib = m_libTree.InsertItem(
		LL14(L"ライブラリ", L"Library", L"Bibliotheque", L"Libreria", L"Biblioteca", L"라이브러리", L"库", L"المكتبة", L"Библиотека", L"Bibliothek", L"Biblioteca", L"Bibliotheek", L"Biblioteka", L"Kitaplik"),
		TVI_ROOT, TVI_LAST);
	m_libTree.SetItemData(hLib, 0);
	CString roots[64];
	int rootN = 0;
	LibLoadUserRoots(roots, 64, rootN);
	if (rootN == 0) {
		HTREEITEM hHint = m_libTree.InsertItem(
			LL14(L"(ルート追加で登録)", L"(Add roots)", L"(Ajoutez des racines)", L"(Aggiungi radici)", L"(Anada raices)", L"(루트 추가)", L"(请添加根)", L"(أضف جذوراً)", L"(Добавьте корни)", L"(Wurzeln hinzufügen)", L"(Adicione raizes)", L"(Voeg wortels toe)", L"(Dodaj korzenie)", L"(Kok ekle)"),
			hLib, TVI_LAST);
		m_libTree.SetItemData(hHint, 0);
	}
	else {
		for (int i = 0; i < rootN; i++) {
			CString leaf = roots[i];
			const int slash = max(leaf.ReverseFind(_T('\\')), leaf.ReverseFind(_T('/')));
			if (slash >= 0 && slash + 1 < leaf.GetLength())
				leaf = leaf.Mid(slash + 1);
			if (leaf.IsEmpty()) leaf = roots[i];
			insertNode(hLib, leaf, roots[i], TRUE);
		}
	}
	m_libTree.Expand(hLib, TVE_EXPAND);

	HTREEITEM hPc = m_libTree.InsertItem(
		LL14(L"PC", L"This PC", L"Ce PC", L"Questo PC", L"Este PC", L"내 PC", L"此电脑", L"هذا الكمبيوتر", L"Этот ПК", L"Dieser PC", L"Este PC", L"Deze pc", L"Ten komputer", L"Bu PC"),
		TVI_ROOT, TVI_LAST);
	m_libTree.SetItemData(hPc, 0);
	TCHAR drives[256] = { 0 };
	GetLogicalDriveStrings(255, drives);
	for (TCHAR* p = drives; *p; p += _tcslen(p) + 1) {
		const UINT dtype = GetDriveType(p);
		if (dtype != DRIVE_FIXED && dtype != DRIVE_REMOVABLE && dtype != DRIVE_REMOTE && dtype != DRIVE_CDROM)
			continue;
		CString label = p;
		if (label.Right(1) == _T("\\")) label = label.Left(label.GetLength() - 1);
		insertNode(hPc, label, p, TRUE);
	}
	// ドライブ列挙は済んでいるので PC 展開は軽い。展開直後の再描画不足を防ぐ。
	m_libTree.Expand(hPc, TVE_EXPAND);

	HTREEITEM hSmart = m_libTree.InsertItem(
		LL14(L"スマート", L"Smart", L"Smart", L"Smart", L"Smart", L"스마트", L"智能", L"ذكي", L"Умные", L"Smart", L"Smart", L"Smart", L"Smart", L"Akilli"),
		TVI_ROOT, TVI_LAST);
	m_libTree.SetItemData(hSmart, (DWORD_PTR)0x7FFFFFFE);
	for (int si = 0; si < MpSmart_Count(); ++si) {
		MpSmartRule r;
		if (!MpSmart_Get(si, r)) continue;
		HTREEITEM hR = m_libTree.InsertItem(MpSmart_UiLabel(r), hSmart, TVI_LAST);
		m_libTree.SetItemData(hR, (DWORD_PTR)(0x80000000u | (unsigned)(si + 1)));
	}
	m_libTree.Expand(hSmart, TVE_EXPAND);

	m_libTree.SetRedraw(TRUE);
	m_libTree.Invalidate(FALSE);
	m_libTree.UpdateWindow();
	m_libTree.ScheduleOpaqueRepaint();
	m_libTreeBuilt = 1;
	m_libBuildPosted = 0;
}

void CMediaPlayerDlg::LibFillChildren(HTREEITEM hParent)
{
	if (!hParent || !m_libTree.GetSafeHwnd()) return;
	const CString folder = LibItemPath(hParent);
	if (folder.IsEmpty()) return;

	BOOL hasDummy = FALSE;
	BOOL hasReal = FALSE;
	HTREEITEM hChild = m_libTree.GetChildItem(hParent);
	while (hChild) {
		const CString t = m_libTree.GetItemText(hChild);
		if (t == _T("…")) hasDummy = TRUE;
		else if (!LibItemPath(hChild).IsEmpty()) hasReal = TRUE;
		hChild = m_libTree.GetNextSiblingItem(hChild);
	}
	if (hasReal && !hasDummy) return;

	m_libTree.SetRedraw(FALSE);
	// 子を全削除して再構築
	hChild = m_libTree.GetChildItem(hParent);
	while (hChild) {
		HTREEITEM hNext = m_libTree.GetNextSiblingItem(hChild);
		m_libTree.DeleteItem(hChild);
		hChild = hNext;
	}

	CString pat = folder;
	if (pat.Right(1) != _T("\\")) pat += _T("\\");
	pat += _T("*.*");
	CFileFind ff;
	BOOL b = ff.FindFile(pat);
	CString names[256];
	CString paths[256];
	int n = 0;
	while (b && n < 256) {
		b = ff.FindNextFile();
		if (ff.IsDots() || !ff.IsDirectory()) continue;
		names[n] = ff.GetFileName();
		paths[n] = ff.GetFilePath();
		n++;
	}
	ff.Close();
	for (int i = 0; i < n; i++) {
		for (int j = i + 1; j < n; j++) {
			if (names[j].CompareNoCase(names[i]) < 0) {
				CString tn = names[i]; names[i] = names[j]; names[j] = tn;
				CString tp = paths[i]; paths[i] = paths[j]; paths[j] = tp;
			}
		}
	}
	for (int i = 0; i < n; i++) {
		const int idx = LibAllocPath(paths[i]);
		HTREEITEM h = m_libTree.InsertItem(names[i], hParent, TVI_LAST);
		m_libTree.SetItemData(h, (idx >= 0) ? (LPARAM)(idx + 1) : 0);
		m_libTree.InsertItem(_T("…"), h, TVI_LAST);
	}
	m_libTree.SetRedraw(TRUE);
	m_libTree.Invalidate(FALSE);
	m_libTree.UpdateWindow();
	m_libTree.ScheduleOpaqueRepaint();
}

void CMediaPlayerDlg::LibFillAlbums(LPCTSTR folder)
{
	EnsureLibControls();
	if (!m_libAlbums.GetSafeHwnd()) return;
	m_libAlbums.SetRedraw(FALSE);
	m_libAlbums.DeleteAllItems();
	m_albumN = 0;
	ZeroMemory(m_albumIsFile, sizeof(m_albumIsFile));
	m_libSelFolder = folder ? folder : _T("");
	if (m_libSelFolder.IsEmpty() || !PathIsDirectory(m_libSelFolder)) {
		m_libAlbums.SetRedraw(TRUE);
		return;
	}

	static const TCHAR* exts[] = {
		_T(".mp3"), _T(".ogg"), _T(".flac"), _T(".wav"), _T(".m4a"), _T(".aac"),
		_T(".opus"), _T(".wma"), _T(".aif"), _T(".aiff"), _T(".dsf"), _T(".dff"),
		_T(".tta"), _T(".mp4"), _T(".mkv"), _T(".avi"), _T(".wmv"), NULL
	};
	auto isAudio = [&](CString name) -> BOOL {
		name.MakeLower();
		for (int i = 0; exts[i]; i++) {
			const int el = (int)_tcslen(exts[i]);
			if (name.GetLength() >= el && name.Right(el) == exts[i]) return TRUE;
		}
		return FALSE;
	};

	CString pat = m_libSelFolder;
	if (pat.Right(1) != _T("\\")) pat += _T("\\");
	pat += _T("*.*");
	CFileFind ff;
	BOOL b = ff.FindFile(pat);
	while (b && m_albumN < kLibAlbumMax) {
		b = ff.FindNextFile();
		if (ff.IsDots() || !ff.IsDirectory()) continue;
		m_albumPathBag[m_albumN] = ff.GetFilePath();
		m_albumIsFile[m_albumN] = 0;
		CString title = ff.GetFileName();
		const int row = m_libAlbums.InsertItem(m_albumN, title);
		m_libAlbums.SetItemData(row, (DWORD_PTR)m_albumN);
		m_albumN++;
	}
	ff.Close();

	b = ff.FindFile(pat);
	while (b && m_albumN < kLibAlbumMax) {
		b = ff.FindNextFile();
		if (ff.IsDots() || ff.IsDirectory()) continue;
		CString name = ff.GetFileName();
		if (!isAudio(name)) continue;
		m_albumPathBag[m_albumN] = ff.GetFilePath();
		m_albumIsFile[m_albumN] = 1;
		CString title = CString(_T("♪ ")) + name;
		const int row = m_libAlbums.InsertItem(m_albumN, title);
		m_libAlbums.SetItemData(row, (DWORD_PTR)m_albumN);
		m_albumN++;
	}
	ff.Close();

	if (m_albumN == 0) {
		m_albumPathBag[m_albumN] = m_libSelFolder;
		m_albumIsFile[m_albumN] = 0;
		CString title = LL14(L"このフォルダを追加", L"Add this folder", L"Ajouter ce dossier", L"Aggiungi cartella", L"Añadir carpeta", L"이 폴더 추가", L"添加此文件夹", L"إضافة هذا المجلد", L"Добавить папку", L"Diesen Ordner", L"Adicionar pasta", L"Deze map", L"Dodaj folder", L"Bu klasoru ekle");
		const int row = m_libAlbums.InsertItem(0, title);
		m_libAlbums.SetItemData(row, (DWORD_PTR)m_albumN);
		m_albumN++;
	}
	m_libAlbums.SetRedraw(TRUE);
	m_libAlbums.Invalidate(FALSE);
	LibFitNoHScroll(&m_libAlbums);
}

void CMediaPlayerDlg::LibAddToPlaylist(LPCTSTR folder)
{
	LibAddPath(folder, FALSE);
}

void CMediaPlayerDlg::LibAddPath(LPCTSTR path, BOOL playAfter)
{
	if (!pl || !path || !path[0]) return;
	CWaitCursor wc;
	const int before = pl->playcnt;
	const CString want = NormalizePlaylistPath(path);
	pl->Fol(path);
	RefreshList(TRUE);
	UpdateEmptyStateUi();
	if (!playAfter) return;
	int idx = pl->FindByPath(path);
	if (idx < 0 && !want.IsEmpty())
		idx = pl->FindByPath(want);
	if (idx < 0 && pl->playcnt > before)
		idx = before;
	if (idx >= 0)
		MP_PlayIndex(idx);
}

BOOL CMediaPlayerDlg::LibDropHitTestPlaylist(CPoint ptClient) const
{
	if (!m_list.GetSafeHwnd()) return FALSE;
	CPoint sp = ptClient;
	const_cast<CMediaPlayerDlg*>(this)->ClientToScreen(&sp);
	HWND h = ::WindowFromPoint(sp);
	while (h) {
		if (h == m_list.GetSafeHwnd()) return TRUE;
		h = ::GetParent(h);
	}
	return FALSE;
}

void CMediaPlayerDlg::OnLibToggle()
{
	if (savedata.mpLibOpen) {
		savedata.mpLibOpen = 0;
	}
	else {
		// Temp 中なら先に退出(保存済みPLへ戻す)
		if (savedata.mpTempOpen && pl) {
			savedata.mpTempOpen = 0;
			pl->m_tempMode = 0;
			pl->Load(TRUE);
			if (pl->m_lc.GetSafeHwnd())
				pl->m_lc.SetItemCount(pl->playcnt);
			m_queueN = 0;
			RefreshList(TRUE);
			if (m_grpPl.GetSafeHwnd())
				m_grpPl.SetWindowText(LL14(L"プレイリスト", L"Playlist", L"Liste", L"Playlist", L"Lista", L"재생목록", L"播放列表", L"قائمة", L"Плейлист", L"Playlist", L"Lista", L"Playlist", L"Lista", L"Liste"));
			if (m_plsel.GetSafeHwnd()) m_plsel.EnableWindow(TRUE);
			if (m_plrename.GetSafeHwnd()) m_plrename.EnableWindow(TRUE);
			if (m_pldelete.GetSafeHwnd()) m_pldelete.EnableWindow(TRUE);
		}
		savedata.mpLibOpen = 1;
		savedata.mpHistOpen = 0;
		savedata.mpTempOpen = 0;
		m_libTreeBuilt = 0;
		m_libBuildPosted = 0;
	}
	if (m_libToggle.GetSafeHwnd())
		m_libToggle.SetWindowText(savedata.mpLibOpen ? L"≪" : L"Lib");
	if (m_histToggle.GetSafeHwnd())
		m_histToggle.SetWindowText(savedata.mpHistOpen ? L"≪" : L"Hist");
	if (m_tempToggle.GetSafeHwnd()) {
		m_tempToggle.SetWindowText(L"Temp");
		m_tempToggle.SetCheck(savedata.mpTempOpen ? BST_CHECKED : BST_UNCHECKED);
		m_tempToggle.EnsureAnimTimer();
		m_tempToggle.RepaintClient();
	}
	DoLayout();
	CCC_GroupBoxesBack(GetSafeHwnd());
	RefreshListAfterLayout();
	// 開いた直後にツリー/リストがアクリル穴になるのを防ぐ（遅延生成子向け）
	PostMessage(CCC_MSG_REAPPLY_OPAQUE_FIXERS, 0, 0);
	if (m_libTree.GetSafeHwnd() && savedata.mpLibOpen)
		m_libTree.ScheduleOpaqueRepaint();
	RedrawWindow(NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
	MpPersistSavedataQuick();
}

void CMediaPlayerDlg::OnLibAddRoot()
{
	BROWSEINFO bi; ZeroMemory(&bi, sizeof(bi));
	TCHAR path[MAX_PATH] = { 0 };
	bi.hwndOwner = GetSafeHwnd();
	bi.pszDisplayName = path;
	bi.lpszTitle = LL14(L"ライブラリのルートフォルダを選んでください", L"Select a library root folder", L"Choisir une racine", L"Scegli una radice", L"Elija una raiz", L"라이브러리 루트 선택", L"选择库根文件夹", L"اختر جذر المكتبة", L"Выберите корень библиотеки", L"Bibliothekswurzel wählen", L"Selecione a raiz", L"Selecteer een wortel", L"Wybierz korzen", L"Kok klasoru seçin");
	bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
	LPITEMIDLIST pidl = SHBrowseForFolder(&bi);
	if (!pidl) return;
	if (SHGetPathFromIDList(pidl, path)) {
		CString roots[64];
		int n = 0;
		LibLoadUserRoots(roots, 64, n);
		BOOL dup = FALSE;
		for (int i = 0; i < n; i++) {
			if (roots[i].CompareNoCase(path) == 0) { dup = TRUE; break; }
		}
		if (!dup && n < 64) {
			roots[n++] = path;
			LibSaveUserRoots(roots, n);
		}
		m_libTreeBuilt = 0;
		LibRebuildTree();
	}
	CoTaskMemFree(pidl);
}

void CMediaPlayerDlg::OnLibAddPl()
{
	CString folder;
	if (m_libAlbums.GetSafeHwnd()) {
		POSITION pos = m_libAlbums.GetFirstSelectedItemPosition();
		if (pos) {
			const int row = m_libAlbums.GetNextSelectedItem(pos);
			const int idx = (int)m_libAlbums.GetItemData(row);
			if (idx >= 0 && idx < m_albumN)
				folder = m_albumPathBag[idx];
		}
	}
	if (folder.IsEmpty())
		folder = m_libSelFolder;
	LibAddToPlaylist(folder);
}

void CMediaPlayerDlg::OnLibTreeSel(NMHDR* pNMHDR, LRESULT* pResult)
{
	*pResult = 0;
	LPNMTREEVIEW p = reinterpret_cast<LPNMTREEVIEW>(pNMHDR);
	if (!p) return;
	const DWORD_PTR data = m_libTree.GetItemData(p->itemNew.hItem);
	if (data & 0x80000000u) {
		const int sid = (int)(data & 0x7FFFFFFFu) - 1;
		m_activeSmartId = sid;
		m_smartFilt = 0;
		RefreshList(TRUE);
		return;
	}
	if (data == 0x7FFFFFFE) {
		// smart root: open editor
		OnSmartEdit();
		return;
	}
	const CString path = LibItemPath(p->itemNew.hItem);
	LibFillAlbums(path);
}

void CMediaPlayerDlg::OnLibTreeExpanding(NMHDR* pNMHDR, LRESULT* pResult)
{
	*pResult = 0;
	LPNMTREEVIEW p = reinterpret_cast<LPNMTREEVIEW>(pNMHDR);
	if (!p) return;
	if ((p->action & TVE_EXPAND) == 0) return;
	LibFillChildren(p->itemNew.hItem);
	if (m_libTree.GetSafeHwnd()) {
		m_libTree.Invalidate(FALSE);
		m_libTree.ScheduleOpaqueRepaint();
	}
}

void CMediaPlayerDlg::OnLibAlbumDblClk(NMHDR* pNMHDR, LRESULT* pResult)
{
	*pResult = 0;
	LPNMITEMACTIVATE p = reinterpret_cast<LPNMITEMACTIVATE>(pNMHDR);
	if (!p || p->iItem < 0) return;
	const int idx = (int)m_libAlbums.GetItemData(p->iItem);
	if (idx < 0 || idx >= m_albumN) return;
	LibAddPath(m_albumPathBag[idx], TRUE);
}

void CMediaPlayerDlg::LibStartFolderDrag(LPCTSTR path, CPoint ptClient)
{
	if (!path || !path[0]) return;
	if (!PathFileExists(path) && !PathIsDirectory(path)) return;
	m_libDragFolder = path;
	m_libDrag = 1;
	if (m_hLibDragImage) {
		ImageList_Destroy(m_hLibDragImage);
		m_hLibDragImage = NULL;
	}
	CString leaf = path;
	const int slash = max(leaf.ReverseFind(_T('\\')), leaf.ReverseFind(_T('/')));
	if (slash >= 0 && slash + 1 < leaf.GetLength())
		leaf = leaf.Mid(slash + 1);
	if (leaf.GetLength() > 28)
		leaf = leaf.Left(25) + _T("...");
	CClientDC dc(this);
	CFont* oldF = NULL;
	if (m_fontList.GetSafeHandle())
		oldF = dc.SelectObject(&m_fontList);
	CSize sz = dc.GetTextExtent(leaf);
	if (oldF) dc.SelectObject(oldF);
	int bw = sz.cx + 24;
	int bh = max(22, sz.cy + 8);
	if (bw > 220) bw = 220;
	CBitmap bmp;
	bmp.CreateCompatibleBitmap(&dc, bw, bh);
	CDC mem; mem.CreateCompatibleDC(&dc);
	CBitmap* ob = mem.SelectObject(&bmp);
	mem.FillSolidRect(0, 0, bw, bh, RGB(255, 245, 230));
	mem.Draw3dRect(0, 0, bw, bh, RGB(200, 140, 80), RGB(160, 100, 40));
	if (m_fontList.GetSafeHandle())
		mem.SelectObject(&m_fontList);
	mem.SetBkMode(TRANSPARENT);
	mem.SetTextColor(RGB(40, 40, 40));
	mem.TextOut(8, (bh - sz.cy) / 2, leaf);
	mem.SelectObject(ob);
	mem.DeleteDC();
	m_hLibDragImage = ImageList_Create(bw, bh, ILC_COLOR24, 1, 1);
	if (m_hLibDragImage) {
		ImageList_Add(m_hLibDragImage, (HBITMAP)bmp.GetSafeHandle(), NULL);
		CPoint sp = ptClient;
		ClientToScreen(&sp);
		ImageList_BeginDrag(m_hLibDragImage, 0, 8, 8);
		ImageList_DragEnter(::GetDesktopWindow(), sp.x, sp.y);
	}
	SetCapture();
	SetCursor(::LoadCursor(NULL, IDC_HAND));
}

void CMediaPlayerDlg::OnLibTreeBeginDrag(NMHDR* pNMHDR, LRESULT* pResult)
{
	*pResult = 0;
	LPNMTREEVIEW p = reinterpret_cast<LPNMTREEVIEW>(pNMHDR);
	if (!p || !p->itemNew.hItem) return;
	const CString path = LibItemPath(p->itemNew.hItem);
	if (path.IsEmpty()) return;
	LibStartFolderDrag(path, p->ptDrag);
}

void CMediaPlayerDlg::OnLibAlbumBeginDrag(NMHDR* pNMHDR, LRESULT* pResult)
{
	*pResult = 0;
	LPNMLISTVIEW p = reinterpret_cast<LPNMLISTVIEW>(pNMHDR);
	if (!p || p->iItem < 0) return;
	const int idx = (int)m_libAlbums.GetItemData(p->iItem);
	if (idx < 0 || idx >= m_albumN) return;
	LibStartFolderDrag(m_albumPathBag[idx], p->ptAction);
}

void CMediaPlayerDlg::OnHistToggle()
{
	if (savedata.mpHistOpen) {
		savedata.mpHistOpen = 0;
	}
	else {
		if (savedata.mpTempOpen && pl) {
			savedata.mpTempOpen = 0;
			pl->m_tempMode = 0;
			pl->Load(TRUE);
			if (pl->m_lc.GetSafeHwnd())
				pl->m_lc.SetItemCount(pl->playcnt);
			m_queueN = 0;
			RefreshList(TRUE);
			if (m_grpPl.GetSafeHwnd())
				m_grpPl.SetWindowText(LL14(L"プレイリスト", L"Playlist", L"Liste", L"Playlist", L"Lista", L"재생목록", L"播放列表", L"قائمة", L"Плейлист", L"Playlist", L"Lista", L"Playlist", L"Lista", L"Liste"));
			if (m_plsel.GetSafeHwnd()) m_plsel.EnableWindow(TRUE);
			if (m_plrename.GetSafeHwnd()) m_plrename.EnableWindow(TRUE);
			if (m_pldelete.GetSafeHwnd()) m_pldelete.EnableWindow(TRUE);
		}
		savedata.mpHistOpen = 1;
		savedata.mpLibOpen = 0;
		savedata.mpTempOpen = 0;
		m_histBuilt = 0;
	}
	if (m_libToggle.GetSafeHwnd())
		m_libToggle.SetWindowText(savedata.mpLibOpen ? L"≪" : L"Lib");
	if (m_histToggle.GetSafeHwnd())
		m_histToggle.SetWindowText(savedata.mpHistOpen ? L"≪" : L"Hist");
	if (m_tempToggle.GetSafeHwnd()) {
		m_tempToggle.SetWindowText(L"Temp");
		m_tempToggle.SetCheck(savedata.mpTempOpen ? BST_CHECKED : BST_UNCHECKED);
		m_tempToggle.EnsureAnimTimer();
		m_tempToggle.RepaintClient();
	}
	DoLayout();
	CCC_GroupBoxesBack(GetSafeHwnd());
	RefreshListAfterLayout();
	PostMessage(CCC_MSG_REAPPLY_OPAQUE_FIXERS, 0, 0);
	RedrawWindow(NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
	MpPersistSavedataQuick();
}

void CMediaPlayerDlg::OnTempToggle()
{
	if (savedata.mpTempOpen) {
		// OFF: 一時破棄 → ディスクのPLへ戻す
		savedata.mpTempOpen = 0;
		if (pl) {
			pl->m_tempMode = 0;
			pl->Load(TRUE);
			if (pl->m_lc.GetSafeHwnd())
				pl->m_lc.SetItemCount(pl->playcnt);
		}
		m_queueN = 0;
		if (m_grpPl.GetSafeHwnd())
			m_grpPl.SetWindowText(LL14(L"プレイリスト", L"Playlist", L"Liste", L"Playlist", L"Lista", L"재생목록", L"播放列表", L"قائمة", L"Плейлист", L"Playlist", L"Lista", L"Playlist", L"Lista", L"Liste"));
		if (m_plsel.GetSafeHwnd()) m_plsel.EnableWindow(TRUE);
		if (m_plrename.GetSafeHwnd()) m_plrename.EnableWindow(TRUE);
		if (m_pldelete.GetSafeHwnd()) m_pldelete.EnableWindow(TRUE);
	}
	else {
		// ON: 現行PLを保存してから空の一時へ
		savedata.mpTempOpen = 1;
		savedata.mpLibOpen = 0;
		savedata.mpHistOpen = 0;
		if (pl && !pl->m_tempMode) {
			pl->Save();
			if (pl->pc) { free(pl->pc); pl->pc = NULL; }
			pl->playcnt = 0;
			pl->pnt = -1;
			pl->pnt1 = -1;
			pl->pc = (playlistdata0*)malloc(sizeof(playlistdata0));
			if (pl->m_lc.GetSafeHwnd())
				pl->m_lc.SetItemCount(0);
			pl->m_tempMode = 1;
		}
		m_queueN = 0;
		if (m_grpPl.GetSafeHwnd())
			m_grpPl.SetWindowText(LL14(L"一時プレイリスト", L"Temporary playlist", L"Liste temporaire", L"Playlist temporanea", L"Lista temporal", L"임시 재생목록", L"临时播放列表", L"قائمة مؤقتة", L"Временный плейлист", L"Temporaere Playlist", L"Lista temporaria", L"Tijdelijke playlist", L"Lista tymczasowa", L"Gecici liste"));
		if (m_plsel.GetSafeHwnd()) m_plsel.EnableWindow(FALSE);
		if (m_plrename.GetSafeHwnd()) m_plrename.EnableWindow(FALSE);
		if (m_pldelete.GetSafeHwnd()) m_pldelete.EnableWindow(FALSE);
	}
	if (m_libToggle.GetSafeHwnd())
		m_libToggle.SetWindowText(savedata.mpLibOpen ? L"≪" : L"Lib");
	if (m_histToggle.GetSafeHwnd())
		m_histToggle.SetWindowText(savedata.mpHistOpen ? L"≪" : L"Hist");
	if (m_tempToggle.GetSafeHwnd()) {
		m_tempToggle.SetWindowText(L"Temp");
		m_tempToggle.SetCheck(savedata.mpTempOpen ? BST_CHECKED : BST_UNCHECKED);
		m_tempToggle.EnsureAnimTimer();
		m_tempToggle.RepaintClient();
	}
	RefreshList(TRUE);
	DoLayout();
	CCC_GroupBoxesBack(GetSafeHwnd());
	RefreshListAfterLayout();
	PostMessage(CCC_MSG_REAPPLY_OPAQUE_FIXERS, 0, 0);
	RedrawWindow(NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
	MpPersistSavedataQuick();
}

void CMediaPlayerDlg::OnTempClear()
{
	if (!pl || !pl->m_tempMode) return;
	if (pl->playcnt <= 0) return;
	if (MessageBox(LL14(
		L"一時リストをすべてクリアしますか？", L"Clear the entire temporary list?", L"Vider toute la liste temporaire ?", L"Svuotare tutta la lista temporanea?", L"¿Vaciar toda la lista temporal?",
		L"임시 목록을 모두 비울까요?", L"清空整个临时列表？", L"مسح القائمة المؤقتة بالكامل؟", L"Очистить весь временный список?", L"Gesamte Templiste leeren?",
		L"Limpar toda a lista temporaria?", L"Hele tijdelijke lijst wissen?", L"Wyczyśćic cala liste tymczasowa?", L"Tüm gecici liste temizlensin mi?"),
		LL14(L"確認", L"Confirm", L"Confirmer", L"Conferma", L"Confirmar", L"확인", L"确认", L"تأكيد",
			L"Подтверждение", L"Bestätigen", L"Confirmar", L"Bevestigen", L"Potwierdzenie", L"Onay"),
		MB_YESNO | MB_ICONQUESTION) != IDYES)
		return;
	if (pl->pc) { free(pl->pc); pl->pc = NULL; }
	pl->playcnt = 0;
	pl->pnt = -1;
	pl->pnt1 = -1;
	pl->pc = (playlistdata0*)malloc(sizeof(playlistdata0));
	if (pl->m_lc.GetSafeHwnd())
		pl->m_lc.SetItemCount(0);
	m_queueN = 0;
	RefreshList(TRUE);
	UpdateEmptyStateUi();
}

void CMediaPlayerDlg::HistRebuildList()
{
	EnsureLibControls();
	if (!m_histList.GetSafeHwnd()) return;
	m_histList.DeleteAllItems();

	SYSTEMTIME now; ::GetLocalTime(&now);
	auto dayKeyOf = [](const SYSTEMTIME& st) -> CString {
		CString k; k.Format(_T("%04u-%02u-%02u"), st.wYear, st.wMonth, st.wDay);
		return k;
	};
	const CString todayKey = dayKeyOf(now);
	SYSTEMTIME yest = now;
	{
		FILETIME ft; ::SystemTimeToFileTime(&now, &ft);
		ULARGE_INTEGER u; u.LowPart = ft.dwLowDateTime; u.HighPart = ft.dwHighDateTime;
		u.QuadPart -= 24ULL * 60ULL * 60ULL * 10000000ULL;
		ft.dwLowDateTime = u.LowPart; ft.dwHighDateTime = u.HighPart;
		::FileTimeToSystemTime(&ft, &yest);
	}
	const CString yestKey = dayKeyOf(yest);

	CString lastKey;
	const int n = MpHist_Count();
	for (int i = 0; i < n; ++i) {
		MpHistEntry e;
		if (!MpHist_Get(i, e)) continue;
		SYSTEMTIME st; ::FileTimeToSystemTime(&e.ft, &st);
		const CString key = dayKeyOf(st);
		if (key != lastKey) {
			lastKey = key;
			CString hdr;
			if (key == todayKey)
				hdr = LL14(L"— 今日 —", L"— Today —", L"— Aujourd'hui —", L"— Oggi —", L"— Hoy —", L"— 오늘 —", L"— 今天 —", L"— اليوم —", L"— Сегодня —", L"— Heute —", L"— Hoje —", L"— Vandaag —", L"— Dzisiaj —", L"— Bugun —");
			else if (key == yestKey)
				hdr = LL14(L"— 昨日 —", L"— Yesterday —", L"— Hier —", L"— Ieri —", L"— Ayer —", L"— 어제 —", L"— 昨天 —", L"— أمس —", L"— Вчера —", L"— Gestern —", L"— Ontem —", L"— Gisteren —", L"— Wczoraj —", L"— Dun —");
			else
				hdr.Format(_T("— %02u/%02u —"), st.wMonth, st.wDay);
			const int row = m_histList.InsertItem(m_histList.GetItemCount(), hdr);
			m_histList.SetItemData(row, (DWORD_PTR)-2);
		}
		CString title = e.name;
		if (title.IsEmpty()) title = e.path;
		CString line;
		line.Format(_T("%02d:%02d  %s"), st.wHour, st.wMinute, (LPCTSTR)title);
		const int row = m_histList.InsertItem(m_histList.GetItemCount(), line);
		m_histList.SetItemData(row, (DWORD_PTR)i);
	}
	LibFitNoHScroll(&m_histList);
	m_histList.Invalidate(FALSE);
	m_histBuilt = 1;
}

static int MpFindTrackInPlaylistDat(int plIdx, LPCTSTR wantPath)
{
	if (!wantPath || !wantPath[0]) return -1;
	const CString want = NormalizePlaylistPath(wantPath);
	if (want.IsEmpty()) return -1;
	TCHAR tmp[1024] = { 0 };
	_tgetcwd(tmp, 1000);
	DatArc_Chdir();
	CString fname;
	if (plIdx == 0) fname = _T("playlistu.dat");
	else fname.Format(_T("playlistu%d.dat"), plIdx);
	CFile f;
	if (!f.Open(fname, CFile::modeRead | CFile::shareDenyWrite, NULL)) {
		_tchdir(tmp);
		return -1;
	}
	int cnt = 0;
	if (f.Read(&cnt, 4) != 4 || cnt < 0 || cnt > 100000) {
		f.Close(); _tchdir(tmp); return -1;
	}
	int skip = 0;
	for (int i = 0; i < 9; ++i) {
		if (f.Read(&skip, 4) != 4) { f.Close(); _tchdir(tmp); return -1; }
	}
	playlistdata pld;
	int found = -1;
	for (int i = 0; i < cnt; ++i) {
		if (f.Read(&pld, sizeof(pld)) != sizeof(pld)) break;
		if (NormalizePlaylistPath(pld.fol).CompareNoCase(want) == 0) {
			found = i;
			break;
		}
	}
	f.Close();
	_tchdir(tmp);
	return found;
}

void CMediaPlayerDlg::HistPlayIndex(int histIdx)
{
	if (histIdx < 0 || histIdx >= MpHist_Count()) return;
	MpHistEntry he;
	if (!MpHist_Get(histIdx, he)) return;
	const CString path = he.path;
	if (path.IsEmpty() || !pl) return;

	// 1) current playlist
	int idx = pl->FindByPath(path);
	if (idx >= 0) {
		MP_PlayIndex(idx);
		return;
	}

	// 2) scan all playlist files; switch + play when found
	const int plCnt = pl->GetPlaylistFileCount();
	for (int pi = 0; pi < plCnt; ++pi) {
		if (pi == savedata.playlistnum) continue;
		const int ti = MpFindTrackInPlaylistDat(pi, path);
		if (ti < 0) continue;
		if (::IsWindow(m_plsel.GetSafeHwnd()))
			m_plsel.SetCurSel(pi);
		OnPlSel();
		idx = pl->FindByPath(path);
		if (idx >= 0) {
			MP_PlayIndex(idx);
			return;
		}
		break;
	}

	// 3) not in any PL -> append to current PL end and play
	CString leaf = path;
	const int slash = max(leaf.ReverseFind(_T('\\')), leaf.ReverseFind(_T('/')));
	if (slash >= 0 && slash + 1 < leaf.GetLength())
		leaf = leaf.Mid(slash + 1);
	CString disp = he.name;
	if (disp.IsEmpty()) disp = leaf;
	pl->Fol(path);
	idx = pl->FindByPath(path);
	if (idx < 0) {
		pl->Add(disp, 0, 0, 0, _T(""), _T(""), path, 0, 0);
		idx = pl->FindByPath(path);
		if (idx < 0 && pl->playcnt > 0)
			idx = pl->playcnt - 1;
	}
	RefreshList(TRUE);
	UpdateEmptyStateUi();
	if (idx >= 0)
		MP_PlayIndex(idx);
}

void CMediaPlayerDlg::OnHistDblClk(NMHDR* pNMHDR, LRESULT* pResult)
{
	*pResult = 0;
	LPNMITEMACTIVATE p = reinterpret_cast<LPNMITEMACTIVATE>(pNMHDR);
	if (!p || p->iItem < 0) return;
	const int histIdx = (int)m_histList.GetItemData(p->iItem);
	if (histIdx < 0) return; // day header
	HistPlayIndex(histIdx);
}

void CMediaPlayerDlg::OnEmptyAddFolder()
{
	OnAddFolder();
	UpdateEmptyStateUi();
}

void CMediaPlayerDlg::OnEmptyM3u()
{
	OnM3uImport();
	UpdateEmptyStateUi();
}

void CMediaPlayerDlg::UpdateEmptyStateUi()
{
	const BOOL emptyPl = (pl == NULL || pl->pc == NULL || pl->playcnt <= 0);
	if (m_emptyFolder.GetSafeHwnd())
		m_emptyFolder.ShowWindow(emptyPl ? SW_SHOW : SW_HIDE);
	if (m_emptyM3u.GetSafeHwnd())
		m_emptyM3u.ShowWindow(emptyPl ? SW_SHOW : SW_HIDE);
}

void CMediaPlayerDlg::OnRButtonUp(UINT nFlags, CPoint point)
{
	// ツールボタン上は PreTranslate でも処理。ここはフォールバック。
	auto hitBtn = [&](CWnd& btn, void (CMediaPlayerDlg::*fn)(CPoint)) -> BOOL {
		if (!btn.GetSafeHwnd()) return FALSE;
		CRect r; btn.GetWindowRect(&r); ScreenToClient(&r);
		if (!r.PtInRect(point)) return FALSE;
		CPoint sp = point; ClientToScreen(&sp);
		(this->*fn)(sp);
		return TRUE;
	};
	if (hitBtn(m_toolsToggle, &CMediaPlayerDlg::ShowToolsExtrasMenu)) return;
	if (hitBtn(m_lrcExpand, &CMediaPlayerDlg::ShowLyricsExtrasMenu)) return;
	if (hitBtn(m_deskLrc, &CMediaPlayerDlg::ShowLyricsExtrasMenu)) return;
	if (hitBtn(m_settings, &CMediaPlayerDlg::ShowSettingsExtrasMenu)) return;
	if (hitBtn(m_folder, &CMediaPlayerDlg::ShowFolderExtrasMenu)) return;
	if (hitBtn(m_eq, &CMediaPlayerDlg::ShowEqButtonExtrasMenu)) return;
	if (hitBtn(m_fadeout, &CMediaPlayerDlg::ShowFadeExtrasMenu)) return;
	if (hitBtn(m_renzoku, &CMediaPlayerDlg::ShowPlayModeExtrasMenu)) return;
	if (hitBtn(m_loop, &CMediaPlayerDlg::ShowPlayModeExtrasMenu)) return;
	if (hitBtn(m_random, &CMediaPlayerDlg::ShowPlayModeExtrasMenu)) return;
	if (hitBtn(m_botMirror, &CMediaPlayerDlg::ShowMirrorExtrasMenu)) return;
	if (m_botSleep.GetSafeHwnd()) {
		CRect sr; m_botSleep.GetWindowRect(&sr); ScreenToClient(&sr);
		if (sr.PtInRect(point)) { OnBotSleep(); return; }
	}
	const BOOL onBanner = m_bannerRect.PtInRect(point);
	const BOOL onJacket = (g_mpSideJacket && !m_jacketRect.IsRectEmpty() && m_jacketRect.PtInRect(point));
	BOOL onSeek = FALSE;
	if (m_seek.GetSafeHwnd()) {
		CRect sr; m_seek.GetWindowRect(&sr); ScreenToClient(&sr);
		onSeek = sr.PtInRect(point);
	}
	if (onSeek) {
		// 右クリックで loop1 / loop2(長さ) / A / B のサンプル位置をクリップボードへ
		{
			extern int loop1, loop2;
			int l1 = loop1, l2 = loop2, abA = m_abApos, abB = m_abBpos;
			if (m_seek.GetSafeHwnd()) {
				int selMn = 0, selMx = 0;
				m_seek.GetSelection(selMn, selMx);
				l1 = selMn;
				l2 = (selMx > selMn) ? (selMx - selMn) : 0;
				m_seek.GetAB(abA, abB);
			}
			CString s;
			s.Format(_T("%d\t%d\t%d\t%d"), l1, l2, abA, abB);
			if (OpenClipboard()) {
				EmptyClipboard();
				const size_t bytes = ((size_t)s.GetLength() + 1) * sizeof(TCHAR);
				HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, bytes);
				if (h) {
					void* p = GlobalLock(h);
					if (p) {
						memcpy(p, (LPCTSTR)s, bytes);
						GlobalUnlock(h);
#ifdef _UNICODE
						SetClipboardData(CF_UNICODETEXT, h);
#else
						SetClipboardData(CF_TEXT, h);
#endif
					} else {
						GlobalFree(h);
					}
				}
				CloseClipboard();
			}
		}
		CCustomPopupMenu menu;
		menu.SetAeroMode(FALSE);
		AppendSeekExtrasToMenu(menu, MP_SEEK_MENU_BAR);
		CPoint sp = point;
		ClientToScreen(&sp);
		const UINT cmd = menu.Track(sp, this);
		if (cmd)
			PostMessage(WM_COMMAND, cmd);
		return;
	}
	if (onBanner || onJacket) {
		CCustomPopupMenu menu;
		menu.SetAeroMode(FALSE);
		if (onBanner) {
			enum { IDM_MP_BANNER_2D = 42340, IDM_MP_BANNER_3D = 42341 };
			CCustomPopupMenu* subView = menu.AddSubMenu(
				LL14(L"表示モード", L"View mode", L"Mode d'affichage", L"Modalità di visualizzazione", L"Modo de visualización", L"표시 모드", L"显示模式", L"وضع العرض", L"Режим отображения", L"Anzeigemodus", L"Modo de exibição", L"Weergavemodus", L"Tryb wyświetlania", L"Görüntüleme modu"),
				LL14(L"バナー／ジャケット／曲情報の表示モード（通常2D／簡易3D）を選びます。", L"Choose banner/jacket/info view mode (normal 2D / soft 3D).", L"Choisir le mode banniere/pochette/infos (2D / 3D).", L"Scegli modalità banner/copertina/info (2D / 3D).", L"Elegir modo banner/caratula/info (2D / 3D).", L"배너/재킷/정보 표시 모드(일반 2D/간이 3D).", L"选择横幅/封面/信息显示模式（普通2D/简易3D）。", L"اختر وضع الشريط/الغلاف/المعلومات (2D / 3D).", L"Режим баннера/обложки/инфо (2D / 3D).", L"Banner-/Cover-/Info-Modus (2D / 3D).", L"Modo banner/capa/info (2D / 3D).", L"Banner-/hoes-/infomodus (2D / 3D).", L"Tryb banera/okladki/info (2D / 3D).", L"Banner/kapak/bilgi modu (2D / 3D)."));
			if (subView) {
				subView->AddCheck(IDM_MP_BANNER_2D,
					LL14(L"通常 (2D)", L"Normal (2D)", L"Normal (2D)", L"Normale (2D)", L"Normal (2D)", L"일반 (2D)", L"普通 (2D)", L"عادي (2D)", L"Обычный (2D)", L"Normal (2D)", L"Normal (2D)", L"Normaal (2D)", L"Zwykły (2D)", L"Normal (2D)"),
					!IsBannerSoft3D());
				subView->AddCheck(IDM_MP_BANNER_3D,
					LL14(L"簡易3D", L"Soft 3D", L"3D simplifié", L"3D semplificato", L"3D simple", L"간이 3D", L"简易3D", L"ثلاثي الأبعاد مبسط", L"Простой 3D", L"Einfaches 3D", L"3D simples", L"Eenvoudig 3D", L"Uproszczone 3D", L"Basit 3B"),
					IsBannerSoft3D());
				if (IsBannerSoft3D()) {
					int yaw10 = (int)(m_bannerCam3d.yawDeg * 10.f);
					int pit10 = (int)(m_bannerCam3d.pitchDeg * 10.f);
					int zoomPct = (int)(m_bannerCam3d.zoom * 100.f + 0.5f);
					if (yaw10 < -1800) yaw10 = -1800; if (yaw10 > 1800) yaw10 = 1800;
					if (pit10 < -850) pit10 = -850; if (pit10 > 850) pit10 = 850;
					if (zoomPct < 35) zoomPct = 35; if (zoomPct > 400) zoomPct = 400;
					subView->AddSeparator();
					subView->AddSlider(LL14(L"Yaw (0.1°)", L"Yaw (0.1°)", L"Lacet (0.1°)", L"Imbardata (0.1°)", L"Guiñada (0.1°)", L"요 (0.1°)", L"偏航 (0.1°)", L"انعراج (0.1°)", L"Рыскание (0.1°)", L"Gier (0.1°)", L"Guinada (0.1°)", L"Gieren (0.1°)", L"Odchylenie (0.1°)", L"Sapma (0.1°)"),
						-1800, 1800, yaw10, &CMediaPlayerDlg::BannerSoft3dYawCb, this,
						LL14(L"水平回転（ドラッグ中に反映）", L"Horizontal rotation (live)", L"Rotation horizontale (direct)", L"Rotazione orizzontale (live)", L"Rotación horizontal (en vivo)", L"수평 회전(즉시)", L"水平旋转（即时）", L"دوران أفقي (مباشر)", L"Горизонтальный поворот (сразу)", L"Horizontale Drehung (live)", L"Rotação horizontal (ao vivo)", L"Horizontale rotatie (live)", L"Obrót poziomy (na żywo)", L"Yatay donus (anlik)"));
					subView->AddSlider(LL14(L"Pitch (0.1°)", L"Pitch (0.1°)", L"Tangage (0.1°)", L"Beccheggio (0.1°)", L"Cabeceo (0.1°)", L"피치 (0.1°)", L"俯仰 (0.1°)", L"انحدار (0.1°)", L"Тангаж (0.1°)", L"Nick (0.1°)", L"Arfagem (0.1°)", L"Stampen (0.1°)", L"Pochylenie (0.1°)", L"Yunuslama (0.1°)"),
						-850, 850, pit10, &CMediaPlayerDlg::BannerSoft3dPitchCb, this,
						LL14(L"仰角（ドラッグ中に反映）", L"Elevation angle (live)", L"Angle d'élévation (direct)", L"Angolo di elevazione (live)", L"Ángulo de elevacion (en vivo)", L"앙각(즉시)", L"仰角（即时）", L"زاوية الارتفاع (مباشر)", L"Угол наклона (сразу)", L"Neigungswinkel (live)", L"Ângulo de elevação (ao vivo)", L"Elevatiehoek (live)", L"Kat nachylenia (na żywo)", L"Yukselis acisi (anlik)"));
					subView->AddSlider(LL14(L"Zoom (%)", L"Zoom (%)", L"Zoom (%)", L"Zoom (%)", L"Zoom (%)", L"확대 (%)", L"缩放 (%)", L"تكبير (%)", L"Масштаб (%)", L"Zoom (%)", L"Zoom (%)", L"Zoom (%)", L"Zoom (%)", L"Zoom (%)"),
						35, 400, zoomPct, &CMediaPlayerDlg::BannerSoft3dZoomCb, this,
						LL14(L"拡大縮小（ドラッグ中に反映）", L"Zoom (live)", L"Zoom (direct)", L"Zoom (live)", L"Zoom (en vivo)", L"확대/축소(즉시)", L"缩放（即时）", L"تكبير (مباشر)", L"Масштаб (сразу)", L"Zoom (live)", L"Zoom (ao vivo)", L"Zoom (live)", L"Powiększenie (na żywo)", L"Yakınlaştırma (anlik)"));
					subView->AddSeparator();
					subView->AddCommand(42342,
						LL14(L"視点をリセット", L"Reset view", L"Réinitialiser la vue", L"Reimposta vista", L"Restablecer vista",
							L"시점 재설정", L"重置视角", L"إعادة ضبط العرض", L"Сбросить вид", L"Ansicht zurücksetzen",
							L"Redefinir vista", L"Weergave resetten", L"Resetuj widok", L"Görünümu sifirla"),
						LL14(L"簡易3Dのカメラを既定（Yaw/Pitch/Zoom）に戻します。ショートカット 0。", L"Restore Soft 3D camera to defaults (Yaw/Pitch/Zoom). Shortcut 0.", L"Remettre la caméra 3D par défaut. Raccourci 0.", L"Ripristina la camera Soft 3D ai valori predefiniti. Scorciatoia 0.", L"Restaurar la cámara Soft 3D a valores por defecto. Atajo 0.", L"간이 3D 카메라를 기본값으로. 단축키 0.", L"将简易3D相机恢复为默认。快捷键 0。", L"إعادة كاميرا Soft 3D للافتراضي. اختصار 0.", L"Вернуть Soft 3D камеру к умолчанию. Клавиша 0.", L"Soft-3D-Kamera auf Standard. Taste 0.", L"Restaurar camera Soft 3D ao padrao. Atalho 0.", L"Soft 3D-camera terugzetten. Sneltoets 0.", L"Przywróć kamere Soft 3D do domyslnych. Skrot 0.", L"Soft 3D kamerayi varsayilana al. Kisayol 0."));
				}
			}
			menu.AddSeparator();
			{
				CCustomPopupMenu* disp = menu.AddSubMenu(
					LL14(L"表示", L"Display", L"Affichage", L"Visualizzazione", L"Visualización", L"표시", L"显示", L"عرض", L"Отображение", L"Anzeige", L"Exibição", L"Weergave", L"Wyswietlanie", L"Görünüm"),
					LL14(L"バナースペアナと位相相関メーターの表示", L"Banner spectrum and correlation meter", L"Spectre banniere et correlometre", L"Spettro banner e correlometro", L"Espectro del banner y correlometro", L"배너 스펙트럼과 위상 상관 미터", L"横幅频谱与相位相关表", L"طيف الشريط ومقياس الترابط", L"Спектр баннера и коррелометр", L"Banner-Spektrum und Korrelationsmesser", L"Espectro do banner e medidor de correlacao", L"Banner-spectrum en correlatiemeter", L"Widmo banera i miernik korelacji", L"Banner spektrumu ve korelasyon olceri"));
				if (disp) {
					disp->AddCheck(ID_MP_SPEANA_BAR,
						LL14(L"スペアナ: バー", L"Spectrum: Bars", L"Spectre: Barres", L"Spettro: Barre", L"Espectro: Barras", L"스펙트럼: 막대", L"频谱: 柱状", L"الطيف: أشرطة", L"Спектр: Столбцы", L"Spektrum: Balken", L"Espectro: Barras", L"Spectrum: Balken", L"Widmo: Slupki", L"Spektrum: Cubuk"),
						savedata.mpSpeanaStyle == 0,
						LL14(L"バナースペアナを棒グラフ表示にします", L"Show the banner spectrum as bars", L"Afficher le spectre en barres", L"Mostra lo spettro a barre", L"Mostrar el espectro en barras", L"배너 스펙트럼을 막대 표시로", L"将横幅频谱显示为柱状", L"عرض طيف الشريط كأعمدة", L"Показать спектр баннера столбцами", L"Banner-Spektrum als Balken anzeigen", L"Mostrar o espectro do banner em barras", L"Banner-spectrum als staven tonen", L"Pokaż widmo banera jako slupki", L"Banner spektrumunu cubuk olarak göster"));
					disp->AddCheck(ID_MP_SPEANA_MIRROR,
						LL14(L"スペアナ: ミラー", L"Spectrum: Mirror", L"Spectre: Miroir", L"Spettro: Specchio", L"Espectro: Espejo", L"스펙트럼: 미러", L"频谱: 镜像", L"الطيف: مرآة", L"Спектр: Зеркало", L"Spektrum: Spiegel", L"Espectro: Espelho", L"Spectrum: Spiegel", L"Widmo: Lustro", L"Spektrum: Ayna"),
						savedata.mpSpeanaStyle == 1,
						LL14(L"バナースペアナを左右ミラー表示にします", L"Show the banner spectrum as a mirror view", L"Afficher le spectre en miroir", L"Mostra lo spettro a specchio", L"Mostrar el espectro en espejo", L"배너 스펙트럼을 미러 표시로", L"将横幅频谱显示为镜像", L"عرض طيف الشريط كمرآة", L"Показать спектр баннера зеркально", L"Banner-Spektrum als Spiegel anzeigen", L"Mostrar o espectro do banner em espelho", L"Banner-spectrum als spiegel tonen", L"Pokaż widmo banera jako lustro", L"Banner spektrumunu ayna olarak göster"));
					disp->AddCheck(ID_MP_SPEANA_WAVE,
						LL14(L"スペアナ: 波形", L"Spectrum: Waveform", L"Spectre: Forme d'onde", L"Spettro: Forma d'onda", L"Espectro: Forma de onda", L"스펙트럼: 파형", L"频谱: 波形", L"الطيف: موجة", L"Спектр: Волна", L"Spektrum: Wellenform", L"Espectro: Forma de onda", L"Spectrum: Golfvorm", L"Widmo: Fala", L"Spektrum: Dalga"),
						savedata.mpSpeanaStyle == 2,
						LL14(L"バナースペアナを波形表示にします", L"Show the banner spectrum as a waveform", L"Afficher le spectre en forme d'onde", L"Mostra lo spettro come forma d'onda", L"Mostrar el espectro como forma de onda", L"배너 스펙트럼을 파형 표시로", L"将横幅频谱显示为波形", L"عرض طيف الشريط كموجة", L"Показать спектр баннера волной", L"Banner-Spektrum als Wellenform anzeigen", L"Mostrar o espectro do banner como forma de onda", L"Banner-spectrum als golfvorm tonen", L"Pokaż widmo banera jako fale", L"Banner spektrumunu dalga olarak göster"));
					disp->AddCheck(ID_MP_CORR_METER,
						LL14(L"位相相関メーター (φ/LR)", L"Correlation meter (φ/LR)", L"Corrélomètre (φ/LR)", L"Misuratore correlazione (φ/LR)", L"Medidor de correlacion (φ/LR)", L"위상 상관 미터 (φ/LR)", L"相位相关表 (φ/LR)", L"مقياس الترابط (φ/LR)", L"Корреляция (φ/LR)", L"Korrelationsmesser (φ/LR)", L"Medidor de correlação (φ/LR)", L"Correlatiemeter (φ/LR)", L"Miernik korelacji (φ/LR)", L"Faz korelasyon (φ/LR)"),
						savedata.pro_corr_meter != 0,
						LL14(L"左右位相の相関メーターをバナーに表示します", L"Show a L/R phase correlation meter on the banner", L"Afficher le correlometre L/R sur la banniere", L"Mostra il correlometro L/R sul banner", L"Mostrar el medidor de correlacion L/R en el banner", L"배너에 L/R 위상 상관 미터 표시", L"在横幅显示左右相位相关表", L"عرض مقياس ترابط الطور L/R على الشريط", L"Показать коррелометр L/R на баннере", L"L/R-Korrelationsmesser auf dem Banner zeigen", L"Mostrar o medidor de correlacao L/R no banner", L"L/R-correlatiemeter op de banner tonen", L"Pokaż miernik korelacji L/R na banerze", L"Bannerda L/R faz korelasyon olcerini göster"));
				}
			}
			menu.AddSeparator();
			{
				CCustomPopupMenu* wins = menu.AddSubMenu(
					LL14(L"ウィンドウ", L"Windows", L"Fenêtres", L"Finestre", L"Ventanas", L"창", L"窗口", L"نوافذ", L"Окна", L"Fenster", L"Janelas", L"Vensters", L"Okna", L"Pencereler"),
					LL14(L"アナライザー／ピアノロール／EQ／再生詳細を開閉", L"Open or close Analyzer / Piano roll / EQ / Playback details", L"Ouvrir/fermer Analyseur / Piano roll / EQ / Details", L"Apri/chiudi Analizzatore / Piano roll / EQ / Dettagli", L"Abrir/cerrar Analizador / Piano roll / EQ / Detalles", L"애널라이저/피아노 롤/EQ/재생 상세 여닫기", L"打开或关闭分析器/钢琴卷帘/均衡器/播放详情", L"فتح/إغلاق المحلل ولفة البيانو والمعادل وتفاصيل التشغيل", L"Открыть/закрыть анализатор / пианоролл / EQ / подробности", L"Analyzer / Piano-Roll / EQ / Wiedergabedetails öffnen/schließen", L"Abrir/fechar Analisador / Piano roll / EQ / Detalhes", L"Analyser / Piano-roll / EQ / Afspeeldetails openen/sluiten", L"Otworz/zamknij Analizator / Piano roll / EQ / Szczegoly", L"Analizor / Piano roll / EQ / Çalma ayrintilarini ac/kapat"));
				if (wins) {
					wins->AddCheck(ID_MP_OPEN_ANALYZER,
						LL14(L"アナライザー...", L"Analyzer...", L"Analyseur...", L"Analizzatore...", L"Analizador...", L"애널라이저...", L"分析器...", L"المحلل...", L"Анализатор...", L"Analyzer...", L"Analisador...", L"Analyser...", L"Analizator...", L"Analizor..."),
						savedata.analyzerwindow != 0,
						LL14(L"周波数アナライザーウィンドウを開閉します", L"Open or close the frequency analyzer window", L"Ouvrir/fermer la fenêtre analyseur", L"Apri/chiudi la finestra analizzatore", L"Abrir/cerrar la ventana del analizador", L"주파수 애널라이저 창을 여닫기", L"打开或关闭频率分析器窗口", L"فتح/إغلاق نافذة المحلل", L"Открыть/закрыть окно анализатора", L"Frequenz-Analyzer-Fenster öffnen/schließen", L"Abrir/fechar a janela do analisador", L"Frequentie-analyservenster openen/sluiten", L"Otworz/zamknij okno analizatora", L"Frekans analizor penceresini ac/kapat"));
					wins->AddCheck(ID_MP_OPEN_PIANOROLL,
						LL14(L"ピアノロール...", L"Piano roll...", L"Rouleau piano...", L"Rullo piano...", L"Rollo de piano...", L"피아노 롤...", L"钢琴卷帘...", L"لفة البيانو...", L"Пианоролл...", L"Piano Roll...", L"Rolo de piano...", L"Pianorol...", L"Rolka pianina...", L"Piyano rulosu..."),
						savedata.pianorollwindow != 0,
						LL14(L"ピアノロールウィンドウを開閉します", L"Open or close the piano-roll window", L"Ouvrir/fermer la fenêtre piano roll", L"Apri/chiudi la finestra piano roll", L"Abrir/cerrar la ventana piano roll", L"피아노 롤 창을 여닫기", L"打开或关闭钢琴卷帘窗口", L"فتح/إغلاق نافذة لفة البيانو", L"Открыть/закрыть окно пианоролла", L"Piano-Roll-Fenster öffnen/schließen", L"Abrir/fechar a janela do piano roll", L"Piano-rollvenster openen/sluiten", L"Otworz/zamknij okno piano roll", L"Piano roll penceresini ac/kapat"));
					wins->AddCheck(ID_MP_OPEN_MIDIMON,
						LL14(L"FM/MIDIモニタ...", L"FM/MIDI monitor...", L"Moniteur FM/MIDI...", L"Monitor FM/MIDI...", L"Monitor FM/MIDI...", L"FM/MIDI 모니터...", L"FM/MIDI监视器...", L"مراقب FM/MIDI...", L"FM/MIDI-монитор...", L"FM/MIDI-Monitor...", L"Monitor FM/MIDI...", L"FM/MIDI-monitor...", L"Monitor FM/MIDI...", L"FM/MIDI izleyici..."),
						(savedata.midimonwindow || savedata.fmmonwindow) != 0,
						LL14(L"FM/MIDIモニタを開閉します（MIDI の GS/XG と FM の OPNA）", L"Open or close the 32-part MIDI monitor (GS/XG state of the playing .mid)", L"Ouvrir/fermer le moniteur MIDI 32 parties (etat GS/XG du .mid)", L"Apri/chiudi il monitor MIDI a 32 parti (stato GS/XG del .mid)", L"Abrir/cerrar el monitor MIDI de 32 partes (estado GS/XG del .mid)", L"MIDI 32파트 모니터를 여닫기(재생 중 .mid의 GS/XG 상태)", L"打开或关闭 MIDI 32 声部监视器（正在播放的 .mid 的 GS/XG 状态）", L"فتح/إغلاق مراقب MIDI ذا 32 جزءاً", L"Открыть/закрыть MIDI-монитор на 32 партии (состояние GS/XG у .mid)", L"32-Part-MIDI-Monitor öffnen/schließen (GS/XG des .mid)", L"Abrir/fechar o monitor MIDI de 32 partes (estado GS/XG do .mid)", L"MIDI-monitor met 32 partijen openen/sluiten (GS/XG van .mid)", L"Otworz/zamknij monitor MIDI 32 partii (stan GS/XG pliku .mid)", L"32 part MIDI izleyiciyi ac/kapat (.mid GS/XG durumu)"));
					wins->AddCheck(ID_MP_OPEN_WRD,
						LL14(L"WRD画面...", L"WRD screen...", L"Écran WRD...", L"Schermo WRD...", L"Pantalla WRD...", L"WRD 화면...", L"WRD画面...", L"شاشة WRD...", L"Экран WRD...", L"WRD-Bildschirm...", L"Tela WRD...", L"WRD-scherm...", L"Ekran WRD...", L"WRD ekrani..."),
						savedata.wrdwindow != 0,
						LL14(L"PC-98 MIMPI 歌詞・画面（.wrd）を開閉します", L"Open or close the PC-98 MIMPI WRD lyric screen", L"Ouvrir/fermer l'écran WRD MIMPI PC-98", L"Apri/chiudi lo schermo WRD MIMPI PC-98", L"Abrir/cerrar la pantalla WRD MIMPI PC-98", L"PC-98 MIMPI WRD 가사 화면을 여닫기", L"打开或关闭 PC-98 MIMPI WRD 歌词画面", L"فتح/إغلاق شاشة كلمات WRD MIMPI لـ PC-98", L"Открыть/закрыть экран текстов WRD MIMPI PC-98", L"PC-98-MIMPI-WRD-Textschirm öffnen/schließen", L"Abrir/fechar a tela de letra WRD MIMPI PC-98", L"PC-98 MIMPI WRD-lyricsscherm openen/sluiten", L"Otworz/zamknij ekran tekstow WRD MIMPI PC-98", L"PC-98 MIMPI WRD soz ekranini ac/kapat"));
					wins->AddCheck(ID_MP_OPEN_EQ,
						LL14(L"イコライザー...", L"Equalizer...", L"Égaliseur...", L"Equalizzatore...", L"Ecualizador...",
							L"이퀄라이저...", L"均衡器...", L"المعادل...", L"Эквалайзер...", L"Equalizer...",
							L"Equalizador...", L"Equalizer...", L"Equalizer...", L"Equalizer..."),
						savedata.eqwindow != 0,
						LL14(L"イコライザーウィンドウを開閉します", L"Open or close the equalizer window", L"Ouvrir/fermer la fenêtre égaliseur", L"Apri/chiudi la finestra equalizzatore", L"Abrir/cerrar la ventana del ecualizador", L"이퀄라이저 창을 여닫기", L"打开或关闭均衡器窗口", L"فتح/إغلاق نافذة المعادل", L"Открыть/закрыть окно эквалайзера", L"Equalizer-Fenster öffnen/schließen", L"Abrir/fechar a janela do equalizador", L"Equalizervenster openen/sluiten", L"Otworz/zamknij okno equalizera", L"Equalizer penceresini ac/kapat"));
					{
						extern CProToolsDlg* g_proToolsDlg;
						const BOOL ptOpen = (g_proToolsDlg && ::IsWindow(g_proToolsDlg->GetSafeHwnd())) ? TRUE : FALSE;
						wins->AddCheck(ID_MP_OPEN_PROTOOLS,
							LL14(L"再生詳細...", L"Playback details...", L"Details lecture...", L"Dettagli riproduzione...", L"Detalles de reproducción...",
								L"재생 상세...", L"播放详情...", L"تفاصيل التشغيل...", L"Подробности воспроизведения...", L"Wiedergabedetails...",
								L"Detalhes de reprodução...", L"Afspeeldetails...", L"Szczegoly odtwarzania...", L"Çalma ayrintilari..."),
							ptOpen,
							LL14(L"再生詳細（Pro Tools 風）パネルを開閉します", L"Open or close the playback-details panel", L"Ouvrir/fermer le panneau details de lecture", L"Apri/chiudi il pannello dettagli riproduzione", L"Abrir/cerrar el panel de detalles de reproducción", L"재생 상세 패널을 여닫기", L"打开或关闭播放详情面板", L"فتح/إغلاق لوحة تفاصيل التشغيل", L"Открыть/закрыть панель подробностей", L"Wiedergabedetails-Panel öffnen/schließen", L"Abrir/fechar o painel de detalhes", L"Afspeeldetailsvenster openen/sluiten", L"Otworz/zamknij panel szczegolow", L"Çalma ayrintilari panelini ac/kapat"));
					}
				}
			}
			menu.AddSeparator();
			{
				CCustomPopupMenu* lrc = menu.AddSubMenu(
					LL14(L"歌詞", L"Lyrics", L"Paroles", L"Testi", L"Letra", L"가사", L"歌词", L"كلمات", L"Текст", L"Text", L"Letra", L"Songtekst", L"Tekst", L"Sozler"),
					LL14(L"歌詞パネル拡大と歌詞ウィンドウ", L"Expand lyrics panel and lyrics window", L"Agrandir paroles et fenêtre paroles", L"Espandi testi e finestra testi", L"Expandir letra y ventana de letra", L"가사 패널 확대와 가사 창", L"扩大歌词面板与歌词窗口", L"توسيع لوحة الكلمات ونافذة الكلمات", L"Развернуть панель текста и окно текста", L"Textpanel vergrößern und Textfenster", L"Expandir painel de letra e janela de letra", L"Songtekstpaneel vergroten en songtekstvenster", L"Rozszerz panel tekstu i okno tekstu", L"Soz panelini genislet ve soz penceresi"));
				if (lrc) {
					lrc->AddCheck(ID_MP_LRC_EXPAND,
						LL14(L"歌詞パネル拡大", L"Expand lyrics panel", L"Agrandir paroles", L"Espandi testi", L"Expandir letra",
							L"가사 패널 확대", L"扩大歌词面板", L"توسيع لوحة الكلمات", L"Развернуть панель текста", L"Textpanel vergrößern",
							L"Expandir painel de letra", L"Songtekstpaneel vergroten", L"Rozszerz panel tekstu", L"Soz panelini genislet"),
						savedata.mpLrcExpand != 0,
						LL14(L"プレイヤー内の歌詞をカラオケ風に拡大表示します", L"Expand in-player lyrics to karaoke-style view", L"Agrandir les paroles en style karaoke", L"Espandi i testi in stile karaoke", L"Expandir la letra al estilo karaoke", L"플레이어 내 가사를 가라오케풍으로 확대", L"将播放器内歌词扩大为卡拉OK样式", L"توسيع الكلمات داخل المشغّل بأسلوب كاريوكي", L"Развернуть текст в плеере в стиле караоке", L"Liedtext im Player karaokeartig vergrößern", L"Expandir a letra no player em estilo karaoke", L"Songtekst in speler karaoke-achtig vergroten", L"Rozszerz tekst w odtwarzaczu jak karaoke", L"Oynaticida sozleri karaoke gibi genislet"));
					lrc->AddCheck(ID_MP_DESK_LRC,
						LL14(L"歌詞ウィンドウを表示", L"Show lyrics window", L"Afficher fenêtre paroles", L"Mostra finestra testi", L"Mostrar ventana de letra",
							L"가사 창 표시", L"显示歌词窗口", L"عرض نافذة الكلمات", L"Показать окно текста", L"Textfenster anzeigen",
							L"Mostrar janela de letra", L"Songtekstvenster tonen", L"Pokaż okno tekstu", L"Soz penceresini göster"),
						IsDesktopLyricsOpen(),
						LL14(L"常時最前面の歌詞ウィンドウを開閉します（不透明度などは右クリック）", L"Toggle the always-on-top lyrics window (RMB for opacity etc.)", L"Basculer la fenêtre de paroles au premier plan (clic droit pour opacité)", L"Attiva/disattiva la finestra testi in primo piano (tasto destro per opacita)", L"Alternar la ventana de letra siempre visible (clic der. para opacidad)", L"항상 위 가사 창을 여닫기(불투명도 등은 우클릭)", L"打开/关闭置顶歌词窗口（右键调不透明度等）", L"فتح/إغلاق نافذة كلمات أمامية (زر يمين للعتامة)", L"Открыть/закрыть окно текста поверх всех (ПКМ — непрозрачность)", L"Textfenster im Vordergrund ein/aus (RMB für Deckkraft)", L"Abrir/fechar janela de letra no topo (botao dir. para opacidade)", L"Songtekstvenster bovenop aan/uit (RMB voor dekking)", L"Otworz/zamknij okno tekstu na wierzchu (PPM: nieprzezroczystosc)", L"Her zaman ustte soz penceresini ac/kapat (opaklik için sağ tık)"));
				}
			}
			menu.AddSeparator();
		}
		{
			CCustomPopupMenu* jack = menu.AddSubMenu(
				LL14(L"ジャケット", L"Jacket", L"Pochette", L"Copertina", L"Carátula", L"재킷", L"封面", L"غلاف", L"Обложка", L"Cover", L"Capa", L"Hoes", L"Okladka", L"Kapak"),
				LL14(L"ジャケット画像の再取得・代替・保存", L"Refresh, alternate, and save jacket art", L"Rafraichir, alternatives et enregistrer la pochette", L"Aggiorna, alternative e salva copertina", L"Actualizar, alternativas y guardar caratula", L"재킷 다시 가져오기·대체·저장", L"重新获取、备选与保存封面", L"تحديث وحفظ أغلفة بديلة", L"Обновить, альтернативы и сохранить обложку", L"Cover neu laden, Alternativen und speichern", L"Atualizar, alternativas e salvar capa", L"Hoes vernieuwen, alternatieven en opslaan", L"Odswiez, alternatywy i zapisz okladke", L"Kapagi yenile, alternatifler ve kaydet"));
			if (jack) {
				jack->AddCommand(ID_MP_REFRESH_JACKET,
					LL14(L"再生中のジャケを再取得", L"Refresh playing jacket", L"Rafraichir la pochette en lecture", L"Aggiorna copertina in riproduzione",
						L"Actualizar caratula en reproducción", L"재생 중 재킷 다시 가져오기", L"重新获取正在播放的封面", L"تحديث غلاف التشغيل",
						L"Обновить обложку текущего", L"Aktuelles Cover neu laden", L"Atualizar capa em reprodução",
						L"Huidige hoes vernieuwen", L"Odswiez okladke odtwarzanego", L"Oynatilan kapagi yenile"),
						LL14(L"再生中の曲のジャケット画像を再取得します", L"Re-fetch the jacket art for the playing track", L"Retrouver la pochette du titre en lecture", L"Ricarica la copertina del brano in riproduzione", L"Volver a obtener la caratula de la pista actual", L"재생 중 곡의 재킷을 다시 가져오기", L"重新获取正在播放曲目的封面", L"إعادة جلب غلاف المقطع الحالي", L"Заново получить обложку текущего трека", L"Cover des aktuellen Titels neu laden", L"Buscar de novo a capa da faixa atual", L"Hoes van het huidige nummer opnieuw ophalen", L"Pobierz ponownie okladke biezacego utworu", L"Calan parcanin kapagini yeniden al"));
				if (onJacket) {
					jack->AddCheck(ID_MP_JACKET_REM_OVERLAY,
						LL14(L"残時間リングとタイム", L"Remaining ring and time", L"Anneau restant et temps", L"Anello rest. e tempo",
							L"Anillo restante y tiempo", L"남은 시간 링과 타임", L"剩余时间环与时间", L"حلقة الوقت المتبقي والزمن",
							L"Кольцо остатка и время", L"Restzeit-Ring und Zeit", L"Anel restante e tempo",
							L"Resttijd-ring en tijd", L"Piermien pozostaly i czas", L"Kalan sure halkasi ve zaman"),
						savedata.mpJacketRemOverlay != 0,
						LL14(L"ジャケット上に残時間リングとタイムを重ねます", L"Overlay remaining-time ring and clock on the jacket", L"Superposer anneau de temps restant et horloge sur la pochette", L"Sovrapponi anello tempo restante e orologio sulla copertina", L"Superponer anillo de tiempo restante y reloj en la caratula", L"재킷 위에 남은 시간 링과 타임 표시", L"在封面上叠加剩余时间环与时间", L"عرض حلقة الوقت المتبقي والساعة على الغلاف", L"Наложить кольцо остатка и время на обложку", L"Restzeit-Ring und Uhr auf dem Cover anzeigen", L"Sobrepor anel de tempo restante e relogio na capa", L"Resttijd-ring en tijd op de hoes tonen", L"Nałóż pierścień pozostałego czasu i zegar na okladke", L"Kapak uzerine kalan sure halkasi ve zamani göster"));
					jack->AddCommand(ID_MP_JACKET_RELOAD,
						LL14(L"代替ジャケを再読込", L"Reload jacket alternatives", L"Recharger alternatives", L"Ricarica alternative",
							L"Recargar alternativas", L"대체 재킷 다시 읽기", L"重新加载备选封面", L"إعادة تحميل البدائل",
							L"Перечитать альтернативы", L"Alternativen neu laden", L"Recarregar alternativas",
							L"Alternatieven herladen", L"Przeladuj alternatywy", L"Alternatif kapaklari yenile"),
							LL14(L"代替ジャケット候補をフォルダから再読込します", L"Reload alternate jacket candidates from the folder", L"Recharger les pochettes alternatives du dossier", L"Ricarica le copertine alternative dalla cartella", L"Recargar caratulas alternativas de la carpeta", L"폴더에서 대체 재킷 후보를 다시 읽기", L"从文件夹重新加载备选封面", L"إعادة تحميل أغلفة بديلة من المجلد", L"Перечитать альтернативные обложки из папки", L"Alternative Cover aus dem Ordner neu laden", L"Recarregar capas alternativas da pasta", L"Alternatieve hoezen uit de map herladen", L"Przeladuj alternatywne okladki z folderu", L"Klasörden alternatif kapaklari yeniden yukle"));
					jack->AddCommand(ID_MP_JACKET_COVERJPG,
						LL14(L"フォルダの cover.jpg を選ぶ", L"Pick cover.jpg in folder", L"Choisir cover.jpg", L"Scegli cover.jpg",
							L"Elegir cover.jpg", L"폴더의 cover.jpg 선택", L"选择文件夹 cover.jpg", L"اختيار cover.jpg",
							L"Выбрать cover.jpg", L"cover.jpg waehlen", L"Escolher cover.jpg",
							L"Kies cover.jpg", L"Wybierz cover.jpg", L"cover.jpg seç"),
							LL14(L"曲フォルダ内の cover.jpg をジャケットに選びます", L"Use cover.jpg from the track folder as jacket", L"Utiliser cover.jpg du dossier comme pochette", L"Usa cover.jpg della cartella come copertina", L"Usar cover.jpg de la carpeta como caratula", L"곡 폴더의 cover.jpg를 재킷으로 선택", L"使用曲目文件夹中的 cover.jpg 作为封面", L"استخدام cover.jpg من مجلد المقطع كغلاف", L"Взять cover.jpg из папки трека как обложку", L"cover.jpg aus dem Ordner als Cover wählen", L"Usar cover.jpg da pasta como capa", L"cover.jpg uit de map als hoes gebruiken", L"Uzyj cover.jpg z folderu jako okladki", L"Klasördeki cover.jpg'yi kapak olarak seç"));
					jack->AddCommand(ID_MP_JACKET_SAVE_COVER,
						LL14(L"画像を cover.jpg として保存…", L"Save image as cover.jpg…", L"Enregistrer en cover.jpg…", L"Salva come cover.jpg…",
							L"Guardar como cover.jpg…", L"이미지를 cover.jpg로 저장…", L"另存为 cover.jpg…", L"حفظ كـ cover.jpg…",
							L"Сохранить как cover.jpg…", L"Als cover.jpg speichern…", L"Salvar como cover.jpg…",
							L"Opslaan als cover.jpg…", L"Zapisz jako cover.jpg…", L"cover.jpg olarak kaydet…"),
							LL14(L"表示中の画像を cover.jpg としてフォルダに保存します", L"Save the displayed image as cover.jpg in the folder", L"Enregistrer l'image affichee comme cover.jpg", L"Salva l'immagine visualizzata come cover.jpg", L"Guardar la imagen mostrada como cover.jpg", L"표시 중인 이미지를 cover.jpg로 저장", L"将当前显示的图像另存为 cover.jpg", L"حفظ الصورة المعروضة كـ cover.jpg", L"Сохранить отображаемое изображение как cover.jpg", L"Angezeigtes Bild als cover.jpg speichern", L"Salvar a imagem exibida como cover.jpg", L"Getoonde afbeelding opslaan als cover.jpg", L"Zapisz wyświetlany obraz jako cover.jpg", L"Gorunen gorseli cover.jpg olarak kaydet"));
				}
			}
		}
		menu.AddSeparator();
		{
			CCustomPopupMenu* seek = menu.AddSubMenu(
				LL14(L"シーク", L"Seek", L"Seek", L"Seek", L"Seek", L"시크", L"定位", L"تقديم", L"Поиск", L"Suche", L"Seek", L"Zoeken", L"Seek", L"Seek"),
				LL14(L"波形オーバービュー・キュー・フレーズ A-B", L"Waveform overview, cue, phrase A-B", L"Apercu onde, cue, phrase A-B", L"Panoramica onda, cue, frase A-B", L"Vista de onda, cue, frase A-B", L"파형 오버뷰·큐·프레이즈 A-B", L"波形概览、标记、乐句 A-B", L"نظرة الموجة والإشارة وعبارة A-B", L"Обзор волны, метка, фраза A-B", L"Wellenform-Uberblick, Cue, Phrase A-B", L"Visao da forma de onda, cue, frase A-B", L"Golfvorm-overzicht, cue, frase A-B", L"Podglad fali, cue, fraza A-B", L"Dalga formu onizleme, cue, cumle A-B"));
			if (seek) {
				seek->AddCheck(ID_MP_SEEK_WAVE,
					LL14(L"波形オーバービュー", L"Waveform overview", L"Apercu forme d'onde", L"Panoramica forma d'onda",
						L"Vista de forma de onda", L"파형 오버뷰", L"波形概览", L"نظرة الموجة",
						L"Обзор волны", L"Wellenform-Uberblick", L"Visao da forma de onda",
						L"Golfvorm-overzicht", L"Podglad fali", L"Dalga formu onizleme"),
					savedata.mpSeekWave != 0,
					LL14(L"シークバーに曲全体の波形オーバービューを表示します", L"Show a full-track waveform overview on the seek bar", L"Afficher un apercu d'onde sur la barre", L"Mostra panoramica forma d'onda sulla barra", L"Mostrar vista de forma de onda en la barra", L"시크바에 전체 파형 오버뷰를 표시", L"在进度条显示整曲波形概览", L"عرض نظرة موجة على شريط التقديم", L"Показать обзор волны на полосе", L"Wellenform-Uberblick auf der Suchleiste", L"Mostrar visao da forma de onda na barra", L"Golfvorm-overzicht op de zoekbalk", L"Pokaż podglad fali na pasku", L"Seek cubugunda dalga formu onizleme"));
				seek->AddCommand(ID_MP_SEEK_CUEADD,
					LL14(L"キューを現在位置に追加", L"Add cue at now", L"Ajouter cue ici", L"Aggiungi cue qui",
						L"Añadir cue aqui", L"현재 위치에 큐 추가", L"在当前位置添加标记", L"إضافة إشارة هنا",
						L"Добавить метку здесь", L"Cue hier hinzufügen", L"Adicionar cue aqui",
						L"Cue hier toevoegen", L"Dodaj cue tutaj", L"Buraya cue ekle"),
						LL14(L"現在位置にキュー（ジャンプ用マーカー）を追加します", L"Add a cue marker at the current position", L"Ajouter un marqueur cue à la position actuelle", L"Aggiungi un cue alla posizione attuale", L"Añadir un cue en la posición actual", L"현재 위치에 큐 마커 추가", L"在当前位置添加标记", L"إضافة إشارة عند الموضع الحالي", L"Добавить метку в текущей позиции", L"Cue an aktueller Position hinzufügen", L"Adicionar um cue na posição atual", L"Cue op huidige positie toevoegen", L"Dodaj cue w biezacej pozycji", L"Su anki konuma cue ekle"));
				seek->AddCommand(ID_MP_PHRASE_AB,
					LL14(L"フレーズA-B [R]", L"Phrase A-B [R]", L"Phrase A-B [R]", L"Frase A-B [R]", L"Frase A-B [R]",
						L"프레이즈 A-B [R]", L"乐句 A-B [R]", L"جملة A-B [R]", L"Фраза A-B [R]", L"Phrase A-B [R]",
						L"Frase A-B [R]", L"Frase A-B [R]", L"Fraza A-B [R]", L"Cümle A-B [R]"),
						LL14(L"現在位置を中心にフレーズ幅で A-B を設定します（ショートカット R）", L"Set A-B around now by phrase width (shortcut R)", L"Definir A-B autour de maintenant selon la phrase (R)", L"Imposta A-B attorno ad ora per larghezza frase (R)", L"Fijar A-B alrededor de ahora segun frase (R)", L"현재 위치 기준으로 프레이즈 폭 A-B 설정(단축키 R)", L"以当前位置为中心按乐句宽度设 A-B（快捷键 R）", L"تعيين A-B حول الموضع بعرض العبارة (اختصار R)", L"Задать A-B вокруг текущей позиции по ширине фразы (R)", L"A-B um Jetzt mit Phrasenbreite setzen (Kurzbefehl R)", L"Definir A-B em torno de agora pela largura da frase (R)", L"A-B rond nu zetten op frasebreedte (sneltoets R)", L"Ustaw A-B wokol teraz wg szerokosci frazy (R)", L"Su anin etrafinda cumle genisligiyle A-B ayarla (R)"));
			}
		}
		menu.AddSeparator();
		menu.AddCommand(ID_HELP_SHOWSHEET,
			LL14(L"操作ガイド", L"Operation guide", L"Guide d'utilisation", L"Guida operativa",
				L"Guía de operación", L"조작 가이드", L"操作指南", L"دليل التشغيل",
				L"Руководство", L"Bedienungsanleitung", L"Guia de operação", L"Handleiding",
				L"Przewodnik", L"İşlem kılavuzu"),
				LL14(L"この画面の操作ガイド（ヘルプシート）を表示します", L"Show the operation guide (help sheet) for this view", L"Afficher le guide d'utilisation de cette vue", L"Mostra la guida operativa di questa vista", L"Mostrar la guía de operación de esta vista", L"이 화면의 조작 가이드를 표시", L"显示此界面的操作指南", L"عرض دليل التشغيل لهذه الشاشة", L"Показать руководство по этой панели", L"Bedienungsanleitung für diese Ansicht zeigen", L"Mostrar o guia de operacao desta tela", L"Handleiding voor dit scherm tonen", L"Pokaż przewodnik po tym widoku", L"Bu ekranin islem kılavuzunu göster"));
		{
			int sv = savedata.surround;
			if (sv < 0) sv = 0;
			if (sv > 100) sv = 100;
			menu.AddSlider(
				LL14(L"サラウンド", L"Surround", L"Surround", L"Surround", L"Surround",
					L"서라운드", L"环绕声", L"محيطي", L"Объём", L"Surround",
					L"Surround", L"Surround", L"Surround", L"Surround"),
				0, 100, sv, MpSurroundAmountSliderCb, NULL,
				LL14(L"サラウンド効き目 0=オフ〜100（LRでも展開向け処理）", L"Surround amount 0=off..100 (LR expander friendly)", L"Niveau surround 0=off..100", L"Intensita surround 0=off..100", L"Intensidad surround 0=off..100", L"서라운드 세기 0=끔..100", L"环绕量 0=关..100", L"مقدار المحيطي 0=إيقاف..100", L"Уровень surround 0=выкл..100", L"Surround-Staerke 0=aus..100", L"Intensidade surround 0=off..100", L"Surround-sterkte 0=uit..100", L"Sila surround 0=wyl..100", L"Surround seviyesi 0=kapalı..100"),
				ID_MP_SURROUND_SLIDER);
		}
		menu.AddCommand(42343,
			LL14(L"コマンドパレット… Ctrl+K", L"Command palette… Ctrl+K", L"Palette de commandes… Ctrl+K", L"Palette comandi… Ctrl+K",
				L"Paleta de comandos… Ctrl+K", L"명령 팔레트… Ctrl+K", L"命令面板… Ctrl+K", L"لوحة الأوامر… Ctrl+K",
				L"Палитра команд… Ctrl+K", L"Befehlspalette… Ctrl+K", L"Paleta de comandos… Ctrl+K", L"Opdrachtpalet… Ctrl+K",
				L"Paleta polecen… Ctrl+K", L"Komut paleti… Ctrl+K"),
				LL14(L"入力して絞り込み、Enter で実行できるコマンド一覧を開きます（Ctrl+K）", L"Open a searchable command list; Enter runs the selection (Ctrl+K)", L"Ouvrir la liste de commandes filtrable ; Entree execute (Ctrl+K)", L"Apri l'elenco comandi filtrabile; Invio esegue (Ctrl+K)", L"Abrir la lista de comandos filtrable; Enter ejecuta (Ctrl+K)", L"입력으로 좁히고 Enter 로 실행하는 명령 목록을 엽니다(Ctrl+K)", L"打开可筛选的命令列表，Enter 执行（Ctrl+K）", L"فتح قائمة أوامر قابلة للتصفية وينفذ Enter التحديد (Ctrl+K)", L"Открыть список команд с фильтром; Enter выполняет (Ctrl+K)", L"Durchsuchbare Befehlsliste öffnen; Enter fuehrt aus (Ctrl+K)", L"Abrir a lista de comandos filtravel; Enter executa (Ctrl+K)", L"Zoekbare opdrachtenlijst openen; Enter voert uit (Ctrl+K)", L"Otworz filtrowana liste polecen; Enter uruchamia (Ctrl+K)", L"Filtrelenebilir komut listesini ac; Enter çalıştırir (Ctrl+K)"));
		CPoint sp = point;
		ClientToScreen(&sp);
		const UINT cmd = menu.Track(sp, this);
		if (cmd == 42340) {
			savedata.mpBannerviewmode = 0;
			Invalidate(FALSE);
		}
		else if (cmd == 42341) {
			savedata.mpBannerviewmode = 1;
			SyncBannerSoft3DCamFromSave();
			if ((savedata.soft3dTourSeen & 1) == 0) {
				savedata.soft3dTourSeen |= 1;
				m_soft3dTourUntil = ::GetTickCount() + 3000;
			}
			Invalidate(FALSE);
		}
		else if (cmd == 42342) {
			savedata.mpBanner3dyaw = -220;
			savedata.mpBanner3dpitch = 260;
			savedata.mpBanner3dzoom = 100;
			SyncBannerSoft3DCamFromSave();
			Invalidate(FALSE);
		}
		else if (cmd == 42343) {
			OpenCommandPalette();
		}
		else if (cmd)
			PostMessage(WM_COMMAND, cmd);
		return;
	}
	// キャプション帯はシステムメニュー。地の右クリックは共通カスタムメニュー。
	const int capH = GetCustomCaptionHeight();
	if (capH > 0 && point.y >= 0 && point.y < capH) {
		CCustomBlurDialogExBase::OnRButtonUp(nFlags, point);
		return;
	}
	{
		CCustomPopupMenu menu;
		menu.SetAeroMode(FALSE);
		CPoint sp = point;
		ClientToScreen(&sp);
		menu.Track(sp, this);
	}
}

void CMediaPlayerDlg::OnSpeanaStyleBar()
{
	savedata.mpSpeanaStyle = 0;
	MpPersistSavedataQuick();
	InvalidateRect(&m_bannerRect, FALSE);
}

void CMediaPlayerDlg::OnSpeanaStyleMirror()
{
	savedata.mpSpeanaStyle = 1;
	MpPersistSavedataQuick();
	InvalidateRect(&m_bannerRect, FALSE);
}

void CMediaPlayerDlg::OnSpeanaStyleWave()
{
	savedata.mpSpeanaStyle = 2;
	MpPersistSavedataQuick();
	InvalidateRect(&m_bannerRect, FALSE);
}

void CMediaPlayerDlg::OnCorrMeterToggle()
{
	savedata.pro_corr_meter = savedata.pro_corr_meter ? 0 : 1;
	MpPersistSavedataQuick();
	InvalidateRect(&m_bannerRect, FALSE);
	if (og && og->m_AnalyzerDlg && ::IsWindow(og->m_AnalyzerDlg->GetSafeHwnd()))
		og->m_AnalyzerDlg->Invalidate(FALSE);
}

void CMediaPlayerDlg::OnRefreshJacket()
{
	extern CString filen;
	if (!og || filen.IsEmpty()) return;
	PlJakDiskForget(filen);
	for (int j = 0; j < kMpJakN; ++j) {
		if (m_jakKey[j][0] && _tcsicmp(m_jakKey[j], filen) == 0) {
			if (m_jakBmp[j]) { ::DeleteObject(m_jakBmp[j]); m_jakBmp[j] = NULL; }
			m_jakKey[j][0] = 0;
			m_jakTick[j] = 0;
			m_jakRow[j] = -1;
		}
	}
	og->LoadJacket(filen);
	if (!m_jacketRect.IsRectEmpty())
		InvalidateRect(&m_jacketRect, FALSE);
	InvalidateRect(&m_bannerRect, FALSE);
	m_list.Invalidate(FALSE);
}

void CMediaPlayerDlg::DrawJacketHeroOverlay(CDC& mem, int w, int h)
{
	if (!savedata.mpJacketRemOverlay) return;
	if (!plf || !og) return;
	const int mn = m_seek.GetMinValue();
	const int mx = m_seek.GetMaxValue();
	if (mx <= mn) return;
	const int pos = m_seek.GetPos();
	const double rem = (double)(mx - pos) / (double)(mx - mn);
	int hz = (wavbit_sample_Hz > 0) ? wavbit_sample_Hz : 44100;
	if (mode == -10)
		hz = max(1, hz / 100);
	else if (mode == -2 || videoonly)
		hz = 100;
	int remSec = (mx - pos) / hz;
	if (remSec < 0) remSec = 0;

	const int pad = max(4, w / 24);
	const int rw = max(18, min(w, h) / 4);
	const int cx = w - pad - rw / 2;
	const int cy = pad + rw / 2;
	CRect rr(cx - rw / 2, cy - rw / 2, cx + rw / 2, cy + rw / 2);
	CPen penBg(PS_SOLID, max(2, rw / 10), RGB(60, 60, 70));
	CPen penFg(PS_SOLID, max(2, rw / 10), RGB(80, 220, 140));
	CPen* op = mem.SelectObject(&penBg);
	mem.SelectStockObject(NULL_BRUSH);
	mem.Ellipse(&rr);
	mem.SelectObject(&penFg);
	const double start = -90.0;
	const double sweep = 360.0 * rem;
	if (sweep > 0.5) {
		POINT cpt = { cx, cy };
		const double r = rw / 2.0 - 1.0;
		const double a0 = start * 3.141592653589793 / 180.0;
		const double a1 = (start + sweep) * 3.141592653589793 / 180.0;
		POINT p0 = { (LONG)(cx + r * cos(a0)), (LONG)(cy + r * sin(a0)) };
		POINT p1 = { (LONG)(cx + r * cos(a1)), (LONG)(cy + r * sin(a1)) };
		mem.Arc(&rr, p0, p1);
	}
	mem.SelectObject(op);

	CString ts;
	ts.Format(_T("%d:%02d"), remSec / 60, remSec % 60);
	mem.SetBkMode(TRANSPARENT);
	mem.SetTextColor(RGB(255, 255, 255));
	CFont* of = mem.SelectObject(&m_fontTech);
	CRect tr(pad, h - pad - 16, w - pad, h - pad);
	mem.DrawText(ts, &tr, DT_RIGHT | DT_SINGLELINE | DT_BOTTOM);
	mem.SelectObject(of);
}

// バナー右上: アナライザーと同じ意味の φ(相関針) / LR(バランス位置)。
// pDC はバナー局部座標(0,0)=左上。BlitVisualizer のメモリ面に描き込み、画面へは1回だけ出す。
void CMediaPlayerDlg::DrawBannerMeters(CDC* pDC, int bannerW, int bannerH)
{
	if (!pDC || bannerW < 40 || bannerH < 24) return;
	if (!savedata.pro_corr_meter) return;
	const float corr = ProAudio_CorrValue(); // -1..+1 上=+1 下=-1
	const float bal = ProAudio_CorrBalance(); // -1..+1 左L..右R
	const int mw = max(10, (int)(12 * hD2));
	const int lblH = max(11, (int)(12 * hD2));
	const int gap = 2;
	const int mh = max(22, bannerH / 3);
	const int pad = max(4, (int)(6 * hD2));
	const int x1 = bannerW - mw * 2 - pad;
	const int y0 = pad;
	const int x2 = x1 + mw + 2;
	if (x1 < 0 || y0 + mh + gap + lblH > bannerH) return;

	const COLORREF bg = RGB(28, 32, 44);
	const COLORREF edgeHi = RGB(70, 80, 100);
	const COLORREF edgeLo = RGB(40, 45, 60);
	pDC->FillSolidRect(x1, y0, mw, mh, bg);
	pDC->FillSolidRect(x2, y0, mw, mh, bg);
	pDC->Draw3dRect(x1, y0, mw, mh, edgeHi, edgeLo);
	pDC->Draw3dRect(x2, y0, mw, mh, edgeHi, edgeLo);

	// φ: 中央線 + 緑の針（アナライザーと同式）
	const int midY = y0 + mh / 2;
	pDC->FillSolidRect(x1 + 2, midY, mw - 4, 1, RGB(90, 100, 120));
	int cy = midY - (int)(corr * ((mh / 2) - 5));
	if (cy < y0 + 3) cy = y0 + 3;
	if (cy > y0 + mh - 4) cy = y0 + mh - 4;
	pDC->FillSolidRect(x1 + 2, cy - 2, mw - 4, 5, RGB(100, 230, 150));

	// LR: 下端の横位置がバランス（アナライザーの橙マーカと同じ）
	pDC->FillSolidRect(x2 + 2, midY, mw - 4, 1, RGB(90, 100, 120));
	int bx = x2 + mw / 2 + (int)(bal * (mw / 2 - 3));
	if (bx < x2 + 2) bx = x2 + 2;
	if (bx > x2 + mw - 3) bx = x2 + mw - 3;
	pDC->FillSolidRect(bx - 1, y0 + mh - 6, 3, 5, RGB(255, 180, 80));

	pDC->SetBkMode(TRANSPARENT);
	pDC->SetTextColor(RGB(200, 220, 210));
	CFont* oldF = nullptr;
	if (m_fontTech.GetSafeHandle())
		oldF = pDC->SelectObject(&m_fontTech);
	CRect r1(x1, y0 + mh + gap, x1 + mw, y0 + mh + gap + lblH);
	CRect r2(x2, y0 + mh + gap, x2 + mw, y0 + mh + gap + lblH);
	pDC->DrawText(_T("φ"), &r1, DT_CENTER | DT_TOP | DT_SINGLELINE | DT_NOPREFIX);
	pDC->DrawText(_T("LR"), &r2, DT_CENTER | DT_TOP | DT_SINGLELINE | DT_NOPREFIX);
	if (oldF)
		pDC->SelectObject(oldF);
}

BOOL CMediaPlayerDlg::TryPlayFromQueue()
{
	if (m_queueN <= 0 || !pl || !pl->pc) return FALSE;
	int idx = m_queue[0];
	for (int i = 1; i < m_queueN; ++i) m_queue[i - 1] = m_queue[i];
	m_queueN--;
	UpdateQueueChrome();
	if (idx < 0 || idx >= pl->playcnt) return FALSE;
	MP_PlayIndex(idx);
	return TRUE;
}

void CMediaPlayerDlg::UpdateQueueChrome()
{
	if (!m_toolsToggle.GetSafeHwnd()) return;
	// ツールバー上の明示ラベル。欠損件数があれば併記。
	CString base = LL14(L"ツール", L"Tools", L"Outils", L"Strumenti", L"Herramientas", L"도구", L"工具", L"أدوات", L"Инструменты", L"Extras", L"Ferramentas", L"Extra", L"Narzedzia", L"Araclar");
	const int missN = CountMissing();
	CString s = base;
	if (InterlockedCompareExchange(&m_missBusy, 0, 0) != 0)
		s = base + _T("…");
	else if (missN > 0) {
		CString n; n.Format(_T("%s・%d"), (LPCTSTR)base, missN);
		s = n;
	}
	else if (m_queueN > 0) {
		CString n; n.Format(_T("%s ▾"), (LPCTSTR)base);
		s = n;
	}
	else
		s = base + _T(" ▾");
	CString cur;
	m_toolsToggle.GetWindowText(cur);
	if (cur != s) {
		m_toolsToggle.SetWindowText(s);
		m_toolsToggle.RepaintClient();
	}

	CString tip = LL14(L"クリックでメニュー（並べ替えパネル・欠損整理・Up Next など）。", L"Click for menu (sort panel, missing, Up Next, etc.).", L"Clic = menu (tri, manquants, Up Next…).", L"Clic = menu (ordina, mancanti, Up Next…).", L"Clic = menu (ordenar, faltantes, Up Next…).", L"클릭=메뉴(정렬/결손/Up Next 등).", L"点击打开菜单（排序/缺失/Up Next等）。", L"انقر للقائمة.", L"Клик = меню.", L"Klick = Menue.", L"Clique = menu.", L"Klik = menu.", L"Klik = menu.", L"Tikla = menu.");
	if (m_queueN > 0) {
		CString q; q.Format(_T("\nUp Next: %d"), m_queueN);
		tip += q;
	}
	if (InterlockedCompareExchange(&m_missBusy, 0, 0) != 0)
		tip += LL14(L"\n欠損スキャン中…", L"\nScanning missing…", L"\nScan manquants…", L"\nScansione mancanti…", L"\nEscaneando faltantes…", L"\n결손 스캔 중…", L"\n正在扫描缺失…", L"\nجارٍ فحص المفقود…", L"\nСканирование отсутствующих…", L"\nFehlende werden gescannt…", L"\nVarrendo ausentes…", L"\nOntbrekende scannen…", L"\nSkanowanie brakujacych…", L"\nEksikler taraniyor…");
	else if (missN > 0) {
		CString m; m.Format(LL14(L"\n欠損: %d → メニューの「欠損を整理…」", L"\nMissing: %d → Manage missing… in menu", L"\nManquants: %d → Gerer…", L"\nMancanti: %d → Gestisci…", L"\nFaltantes: %d → Gestionar…", L"\n결손: %d → 메뉴에서 정리", L"\n缺失: %d → 菜单中整理", L"\nمفقود: %d", L"\nОтсутствует: %d", L"\nFehlend: %d", L"\nAusentes: %d", L"\nOntbrekend: %d", L"\nBrakujace: %d", L"\nEksik: %d"), missN);
		tip += m;
	}
	if (m_sleepEndTick != 0) {
		const ULONGLONG now = GetTickCount64();
		if (now < m_sleepEndTick) {
			const int sec = (int)((m_sleepEndTick - now) / 1000ULL);
			CString t; t.Format(_T("\nSleep %d:%02d"), sec / 60, sec % 60);
			tip += t;
		}
	}
	const int ab = ProAudio_AbActiveSlot();
	if (ab == 0) tip += _T("\nSnap: A");
	else if (ab == 1) tip += _T("\nSnap: B");

	if (m_tooltip.GetSafeHwnd())
		m_tooltip.UpdateTipText(tip, &m_toolsToggle);
}

int CMediaPlayerDlg::CountMissing() const
{
	if (!m_miss || m_missCap <= 0 || !pl) return 0;
	const int n = (m_missCap < pl->playcnt) ? m_missCap : pl->playcnt;
	int c = 0;
	for (int i = 0; i < n; ++i)
		if (m_miss[i] == 1) ++c;
	return c;
}

void CMediaPlayerDlg::UpdateMissChrome()
{
	UpdateQueueChrome();
}

int CMediaPlayerDlg::QueueCount() const
{
	return m_queueN;
}

int CMediaPlayerDlg::QueueAt(int i) const
{
	if (i < 0 || i >= m_queueN) return -1;
	return m_queue[i];
}

void CMediaPlayerDlg::QueueMove(int from, int to)
{
	if (from < 0 || to < 0 || from >= m_queueN || to >= m_queueN || from == to) return;
	const int v = m_queue[from];
	if (from < to) {
		for (int i = from; i < to; ++i) m_queue[i] = m_queue[i + 1];
	} else {
		for (int i = from; i > to; --i) m_queue[i] = m_queue[i - 1];
	}
	m_queue[to] = v;
	UpdateQueueChrome();
}

void CMediaPlayerDlg::QueueRemoveAt(int i)
{
	if (i < 0 || i >= m_queueN) return;
	for (int j = i + 1; j < m_queueN; ++j) m_queue[j - 1] = m_queue[j];
	m_queueN--;
	UpdateQueueChrome();
}

void CMediaPlayerDlg::QueueClear()
{
	m_queueN = 0;
	UpdateQueueChrome();
}

void CMediaPlayerDlg::QueueAdd(int pcIdx, BOOL playNext)
{
	if (!pl || pcIdx < 0 || pcIdx >= pl->playcnt) return;
	if (m_queueN >= 64) return;
	if (playNext) {
		for (int i = m_queueN; i > 0; --i) m_queue[i] = m_queue[i - 1];
		m_queue[0] = pcIdx;
		m_queueN++;
	}
	else {
		m_queue[m_queueN++] = pcIdx;
	}
	UpdateQueueChrome();
}

void CMediaPlayerDlg::ShowLyricsExtrasMenu(CPoint screenPt)
{
	CCustomPopupMenu menu;
	menu.SetAeroMode(FALSE);

	menu.AddCheck(ID_MP_LRC_EXPAND,
		LL14(L"歌詞パネル拡大（カラオケ風）", L"Expand lyrics panel (karaoke)", L"Agrandir paroles (karaoke)", L"Espandi testi (karaoke)", L"Expandir letra (karaoke)",
			L"가사 패널 확대(가라오케)", L"扩大歌词面板（卡拉OK）", L"توسيع لوحة الكلمات (كاريوكي)", L"Развернуть панель текста (караоке)", L"Textpanel vergrößern (Karaoke)",
			L"Expandir painel de letra (karaoke)", L"Songtekstpaneel vergroten (karaoke)", L"Rozszerz panel tekstu (karaoke)", L"Soz panelini genislet (karaoke)"),
		savedata.mpLrcExpand != 0,
		LL14(L"プレイヤー内の歌詞をカラオケ風スクロール表示にします。", L"Show in-player lyrics as karaoke-style scrolling text.", L"Afficher les paroles en defilement karaoke.", L"Mostra i testi a scorrimento karaoke.", L"Mostrar letra con desplazamiento karaoke.",
			L"플레이어 내 가사를 가라오케풍 스크롤로 표시.", L"将播放器内歌词显示为卡拉OK滚动。", L"عرض الكلمات داخل المشغّل بأسلوب كاريوكي.", L"Показывать текст в плеере в стиле караоке.", L"Liedtext im Player karaokeartig scrollen.",
			L"Mostrar letra no player em estilo karaoke.", L"Songtekst in speler karaoke-achtig tonen.", L"Pokaż tekst w odtwarzaczu jak karaoke.", L"Oynaticida sozleri karaoke kaydirmali göster."));

	menu.AddCheck(ID_MP_DESK_LRC,
		LL14(L"歌詞ウィンドウを表示", L"Show lyrics window", L"Afficher fenêtre paroles", L"Mostra finestra testi", L"Mostrar ventana de letra",
			L"가사 창 표시", L"显示歌词窗口", L"عرض نافذة الكلمات", L"Показать окно текста", L"Textfenster anzeigen",
			L"Mostrar janela de letra", L"Songtekstvenster tonen", L"Pokaż okno tekstu", L"Soz penceresini göster"),
		IsDesktopLyricsOpen(),
		LL14(L"常時最前面の歌詞ウィンドウを開きます（不透明度・行数・フォントはウィンドウ右クリック）。", L"Open an always-on-top lyrics window (opacity/lines/font via window RMB).", L"Ouvre une fenêtre de paroles au premier plan (opacité/lignes/police au clic droit).", L"Apre una finestra testi in primo piano (opacita/righe/font col destro).", L"Abre una ventana de letra siempre visible (opacidad/lineas/fuente con clic der.).",
			L"항상 위 가사 창을 엽니다(불투명도·행수·글꼴은 창 우클릭).", L"打开置顶歌词窗口（不透明度/行数/字体在窗口右键）。", L"يفتح نافذة كلمات في المقدمة (العتامة/الأسطر/الخط بزر يمين النافذة).", L"Открывает окно текста поверх всех (непрозрачность/строки/шрифт — ПКМ по окну).", L"Oeffnet ein Textfenster im Vordergrund (Deckkraft/Zeilen/Schrift per RMB).",
			L"Abre janela de letra no topo (opacidade/linhas/fonte no botao dir. da janela).", L"Opent songtekstvenster bovenop (dekking/regels/lettertype via RMB).", L"Otwiera okno tekstu na wierzchu (nieprzezroczystosc/wiersze/czcionka przez PPM).", L"Her zaman ustte soz penceresi acar (opaklik/satir/yazi pencere sağ tık)."));

	menu.AddSeparator();
	{
		CCustomPopupMenu* lrcSub = menu.AddSubMenu(
			LL14(L"LRC 微調整", L"LRC fine adjust", L"Réglage fin LRC", L"Regolazione fine LRC",
				L"Ajuste fino LRC", L"LRC 미세 조정", L"LRC 微调", L"ضبط دقيق LRC",
				L"Тонкая настройка LRC", L"LRC Feineinstellung", L"Ajuste fino LRC", L"LRC fijnafstellen",
				L"Dostrojenie LRC", L"LRC ince ayar"),
				LL14(L"歌詞タイミングを ±10/50/100 ms 単位でずらします", L"Nudge lyric timing by ±10/50/100 ms", L"Decaler le timing par ±10/50/100 ms", L"Sposta il timing di ±10/50/100 ms", L"Desplazar el timing ±10/50/100 ms", L"가사 타이밍을 ±10/50/100 ms 단위로 이동", L"按 ±10/50/100 ms 微调歌词时间", L"إزاحة توقيت الكلمات بمقدار ±10/50/100 مللي ثانية", L"Сдвинуть тайминг текста на ±10/50/100 мс", L"Text-Timing um ±10/50/100 ms verschieben", L"Deslocar o timing da letra em ±10/50/100 ms", L"Teksttiming met ±10/50/100 ms verschuiven", L"Przesun timing tekstu o ±10/50/100 ms", L"Soz zamanlamasini ±10/50/100 ms kaydir"));
		if (lrcSub) {
			lrcSub->AddCommand(ID_MP_LRC_MINUS100, L"-100 ms");
			lrcSub->AddCommand(ID_MP_LRC_MINUS50, L"-50 ms");
			lrcSub->AddCommand(ID_MP_LRC_MINUS10, L"-10 ms");
			lrcSub->AddCommand(ID_MP_LRC_PLUS10, L"+10 ms");
			lrcSub->AddCommand(ID_MP_LRC_PLUS50, L"+50 ms");
			lrcSub->AddCommand(ID_MP_LRC_PLUS100, L"+100 ms");
		}
	}
	menu.AddCommand(ID_MP_LRC_SAVE,
		LL14(L"LRC を保存…", L"Save LRC…", L"Enregistrer LRC…", L"Salva LRC…", L"Guardar LRC…", L"LRC 저장…", L"保存 LRC…", L"حفظ LRC…", L"Сохранить LRC…", L"LRC speichern…", L"Salvar LRC…", L"LRC opslaan…", L"Zapisz LRC…", L"LRC kaydet…"),
		LL14(L"調整した歌詞タイミングを LRC ファイルに保存します", L"Save adjusted lyric timing to an LRC file", L"Enregistrer le timing ajuste dans un LRC", L"Salva il timing regolato in un file LRC", L"Guardar el timing ajustado en un LRC", L"조정한 가사 타이밍을 LRC로 저장", L"将调整后的歌词时间保存为 LRC", L"حفظ توقيت الكلمات المضبوط في ملف LRC", L"Сохранить скорректированный тайминг в LRC", L"Angepasstes Text-Timing als LRC speichern", L"Salvar o timing ajustado em um LRC", L"Aangepaste teksttiming als LRC opslaan", L"Zapisz skorygowany timing do LRC", L"Ayarlanan söz zamanlamasını LRC olarak kaydet"));
	menu.AddSeparator();
	menu.AddCommand(ID_MP_PHRASE_AB,
		LL14(L"フレーズA-B [R]", L"Phrase A-B [R]", L"Phrase A-B [R]", L"Frase A-B [R]", L"Frase A-B [R]",
			L"프레이즈 A-B [R]", L"乐句 A-B [R]", L"جملة A-B [R]", L"Фраза A-B [R]", L"Phrase A-B [R]",
			L"Frase A-B [R]", L"Frase A-B [R]", L"Fraza A-B [R]", L"Cümle A-B [R]"),
			LL14(L"現在位置を中心にフレーズ幅で A-B を設定します（ショートカット R）", L"Set A-B around now by phrase width (shortcut R)", L"Definir A-B autour de maintenant selon la phrase (R)", L"Imposta A-B attorno ad ora per larghezza frase (R)", L"Fijar A-B alrededor de ahora segun frase (R)", L"현재 위치 기준으로 프레이즈 폭 A-B 설정(단축키 R)", L"以当前位置为中心按乐句宽度设 A-B（快捷键 R）", L"تعيين A-B حول الموضع بعرض العبارة (اختصار R)", L"Задать A-B вокруг текущей позиции по ширине фразы (R)", L"A-B um Jetzt mit Phrasenbreite setzen (Kurzbefehl R)", L"Definir A-B em torno de agora pela largura da frase (R)", L"A-B rond nu zetten op frasebreedte (sneltoets R)", L"Ustaw A-B wokol teraz wg szerokosci frazy (R)", L"Su anin etrafinda cumle genisligiyle A-B ayarla (R)"));
	menu.AddCommand(ID_MP_SEEK_ABCLR,
		LL14(L"A-B解除", L"Clear A-B", L"Effacer A-B", L"Cancella A-B", L"Borrar A-B", L"A-B 해제", L"清除A-B", L"مسح A-B", L"Сброс A-B", L"A-B aus", L"Limpar A-B", L"A-B uit", L"Wyczyść A-B", L"A-B sil"),
		LL14(L"A-B 区間とループ選択を解除します", L"Clear the A-B range and loop selection", L"Effacer la plage A-B et la boucle", L"Cancella l'intervallo A-B e il loop", L"Borrar el rango A-B y el bucle", L"A-B 구간과 루프 선택을 해제", L"清除 A-B 区间和循环选择", L"مسح نطاق A-B والحلقة", L"Сбросить диапазон A-B и цикл", L"A-B-Bereich und Loop löschen", L"Limpar o intervalo A-B e o loop", L"A-B-bereik en lus wissen", L"Wyczyść zakres A-B i petle", L"A-B aralığıni ve donguyu temizle"));
	menu.AddCommand(ID_MP_SEEK_CUEADD,
		LL14(L"キューを現在位置に追加", L"Add cue at now", L"Ajouter cue ici", L"Aggiungi cue qui",
			L"Añadir cue aqui", L"현재 위치에 큐 추가", L"在当前位置添加标记", L"إضافة إشارة هنا",
			L"Добавить метку здесь", L"Cue hier hinzufügen", L"Adicionar cue aqui",
			L"Cue hier toevoegen", L"Dodaj cue tutaj", L"Buraya cue ekle"),
			LL14(L"現在位置にキュー（ジャンプ用マーカー）を追加します", L"Add a cue marker at the current position", L"Ajouter un marqueur cue à la position actuelle", L"Aggiungi un cue alla posizione attuale", L"Añadir un cue en la posición actual", L"현재 위치에 큐 마커 추가", L"在当前位置添加标记", L"إضافة إشارة عند الموضع الحالي", L"Добавить метку в текущей позиции", L"Cue an aktueller Position hinzufügen", L"Adicionar um cue na posição atual", L"Cue op huidige positie toevoegen", L"Dodaj cue w biezacej pozycji", L"Su anki konuma cue ekle"));

	const UINT cmd = menu.Track(screenPt, this);
	if (cmd)
		PostMessage(WM_COMMAND, cmd);
}

void CMediaPlayerDlg::ShowSettingsExtrasMenu(CPoint screenPt)
{
	MpShowSettingsExtrasMenu(this, screenPt);
}

void MpSurroundAmountSliderCb(void* /*ctx*/, int value)
{
	if (value < 0) value = 0;
	if (value > 100) value = 100;
	savedata.surround = value;
	extern CRender* g_renderDlg;
	if (g_renderDlg && ::IsWindow(g_renderDlg->GetSafeHwnd()) && g_renderDlg->m_surround.GetSafeHwnd()) {
		g_renderDlg->m_surround.SetPos(value);
		CString ss; ss.Format(L"%d", value);
		if (g_renderDlg->m_surroundVal.GetSafeHwnd())
			g_renderDlg->m_surroundVal.SetWindowText(ss);
	}
	extern COggDlg* og;
	if (og && og->m_EqualizerDlg && ::IsWindow(og->m_EqualizerDlg->GetSafeHwnd())
		&& og->m_EqualizerDlg->m_surround.GetSafeHwnd()) {
		og->m_EqualizerDlg->m_surround.SetPos(value);
		CString ss; ss.Format(L"%d", value);
		if (og->m_EqualizerDlg->m_surroundVal.GetSafeHwnd())
			og->m_EqualizerDlg->m_surroundVal.SetWindowText(ss);
	}
	MpPersistSavedataQuick();
}

void MpShowSettingsExtrasMenu(CWnd* owner, CPoint screenPt)
{
	if (!owner) return;
	CCustomPopupMenu menu;
	menu.SetAeroMode(FALSE);

	menu.AddCheck(ID_MP_SET_UPSCALE,
		LL14(L"アップスケール出力", L"Upscale output", L"Sortie upscale", L"Uscita upscale", L"Salida upscale",
			L"업스케일 출력", L"升频输出", L"خرج التكبير", L"Апскейл выход", L"Upscale-Ausgabe",
			L"Saída upscale", L"Upscale-uitvoer", L"Wyjscie upscale", L"Upscale cikis"),
		savedata.upscale_enable != 0,
		LL14(L"出力を高サンプルレートへアップスケールします（再初期化あり）", L"Upscale output to a higher sample rate (re-inits audio)", L"Upscaler la sortie (reinit audio)", L"Upscale dell'uscita (reiniz. audio)", L"Escalar la salida (reinicia audio)", L"출력을 고샘플레이트로 업스케일(오디오 재초기화)", L"将输出升频到更高采样率（会重新初始化）", L"رفع معدل العينات للخرج (إعادة تهيئة)", L"Апскейл выхода к более высокой ЧД (реинит.)", L"Ausgabe auf hoehere Samplerate (Audio-Reinit)", L"Fazer upscale da saída (reinicia audio)", L"Uitvoer upscalen (audio-herinit)", L"Upscale wyjscia (reinicjalizacja audio)", L"Cikisi yuksek örnekleme hizina cikar (ses yeniden)"));
	{
		int sv = savedata.surround;
		if (sv < 0) sv = 0;
		if (sv > 100) sv = 100;
		menu.AddSlider(
			LL14(L"サラウンド", L"Surround", L"Surround", L"Surround", L"Surround",
				L"서라운드", L"环绕声", L"محيطي", L"Объём", L"Surround",
				L"Surround", L"Surround", L"Surround", L"Surround"),
			0, 100, sv, MpSurroundAmountSliderCb, NULL,
			LL14(L"サラウンド効き目 0=オフ〜100（LRでも展開向け処理）", L"Surround amount 0=off..100 (LR expander friendly)", L"Niveau surround 0=off..100", L"Intensita surround 0=off..100", L"Intensidad surround 0=off..100", L"서라운드 세기 0=끔..100", L"环绕量 0=关..100", L"مقدار المحيطي 0=إيقاف..100", L"Уровень surround 0=выкл..100", L"Surround-Staerke 0=aus..100", L"Intensidade surround 0=off..100", L"Surround-sterkte 0=uit..100", L"Sila surround 0=wyl..100", L"Surround seviyesi 0=kapalı..100"),
			ID_MP_SURROUND_SLIDER);
	}

	{
		CCustomPopupMenu* bitSub = menu.AddSubMenu(
			LL14(L"ビット深度", L"Bit depth", L"Profondeur bits", L"Profondita bit", L"Profundidad de bits",
				L"비트 심도", L"位深", L"عمق البت", L"Разрядность", L"Bittiefe",
				L"Profundidade de bits", L"Bitdiepte", L"Glebia bitowa", L"Bit derinligi"),
				LL14(L"出力のビット深度を選びます（変更時は再初期化）", L"Choose output bit depth (re-inits on change)", L"Choisir la profondeur de bits (reinit)", L"Scegli la profondita bit (reiniz.)", L"Elegir profundidad de bits (reinicia)", L"출력 비트 심도를 선택(변경 시 재초기화)", L"选择输出位深（更改会重新初始化）", L"اختيار عمق بت الخرج (إعادة تهيئة عند التغيير)", L"Выбрать разрядность выхода (реинит.)", L"Ausgangsbittiefe wählen (Reinit bei Anderung)", L"Escolher profundidade de bits (reinicia)", L"Uitvoerbitdiepte kiezen (herinit bij wijziging)", L"Wybierz glebie bitowa (reinicj. przy zmianie)", L"Cikis bit derinligini seç (degisince yeniden)"));
		if (bitSub) {
			const int bits = savedata.bit32 ? 32 : (savedata.bit24 ? 24 : 16);
			bitSub->AddCheck(ID_MP_SET_BIT16, L"16 bit", bits == 16);
			bitSub->AddCheck(ID_MP_SET_BIT24, L"24 bit", bits == 24);
			bitSub->AddCheck(ID_MP_SET_BIT32, L"32 bit", bits == 32);
		}
	}
	{
		CCustomPopupMenu* spkSub = menu.AddSubMenu(
			LL14(L"出力チャンネル", L"Output channels", L"Canaux de sortie", L"Canali di uscita", L"Canales de salida",
				L"출력 채널", L"输出声道", L"قنوات الخرج", L"Каналы выхода", L"Ausgangskanäle",
				L"Canais de saída", L"Uitgangskanalen", L"Kanaly wyjściowe", L"Cikis kanallari"),
				LL14(L"出力スピーカー配置を選びます（変更時は再初期化）", L"Choose output speaker layout (re-inits on change)", L"Choisir la disposition des enceintes (reinit)", L"Scegli il layout degli altoparlanti (reiniz.)", L"Elegir disposicion de altavoces (reinicia)", L"출력 스피커 배치를 선택(변경 시 재초기화)", L"选择输出扬声器布局（更改会重新初始化）", L"اختيار تخطيط مكبرات الخرج (إعادة تهيئة)", L"Выбрать раскладку колонок (реинит.)", L"Lautsprecherlayout wählen (Reinit bei Anderung)", L"Escolher layout de alto-falantes (reinicia)", L"Luidsprekerlayout kiezen (herinit bij wijziging)", L"Wybierz uklad glosnikow (reinicj. przy zmianie)", L"Cikis hoparlor yerlesimini seç (degisince yeniden)"));
		if (spkSub) {
			const int sp = (savedata.speaker_layout >= 0 && savedata.speaker_layout <= 5) ? savedata.speaker_layout : 0;
			spkSub->AddCheck(ID_MP_SET_SPK0, LL14(L"ステレオ (2ch)", L"Stereo (2ch)", L"Stéréo (2ch)", L"Stereo (2ch)", L"Estereo (2ch)", L"스테레오 (2ch)", L"立体声 (2ch)", L"ستيريو (2ch)", L"Стерео (2ch)", L"Stereo (2ch)", L"Estereo (2ch)", L"Stereo (2ch)", L"Stereo (2ch)", L"Stereo (2ch)"), sp == 0);
			spkSub->AddCheck(ID_MP_SET_SPK1, L"2.1ch", sp == 1);
			spkSub->AddCheck(ID_MP_SET_SPK2, L"4ch", sp == 2);
			spkSub->AddCheck(ID_MP_SET_SPK3, L"5.1ch", sp == 3);
			spkSub->AddCheck(ID_MP_SET_SPK4, L"7.1ch", sp == 4);
			spkSub->AddCheck(ID_MP_SET_SPK5, LL14(L"オリジナル（マッピングなし）", L"Original (no mapping)", L"Original (sans mappage)", L"Originale (no mapping)", L"Original (sin mapeo)", L"원본(매핑 없음)", L"原始（不映射）", L"أصلي", L"Исходный", L"Original", L"Original", L"Origineel", L"Oryginal", L"Orijinal"), sp == 5);
		}
	}
	{
		CCustomPopupMenu* rateSub = menu.AddSubMenu(
			LL14(L"サンプルレート", L"Sample rate", L"Frequence d'echantillonnage", L"Frequenza di campionamento", L"Frecuencia de muestreo",
				L"샘플레이트", L"采样率", L"معدل العينات", L"Частота дискретизации", L"Samplerate",
				L"Taxa de amostragem", L"Samplefrequentie", L"Czestotliwosc", L"Örnekleme hizi"),
				LL14(L"出力サンプルレートを選びます（変更時は再初期化）", L"Choose output sample rate (re-inits on change)", L"Choisir la frequence d'echantillonnage (reinit)", L"Scegli la frequenza di campionamento (reiniz.)", L"Elegir frecuencia de muestreo (reinicia)", L"출력 샘플레이트를 선택(변경 시 재초기화)", L"选择输出采样率（更改会重新初始化）", L"اختيار معدل عينات الخرج (إعادة تهيئة)", L"Выбрать частоту дискретизации (реинит.)", L"Samplerate wählen (Reinit bei Anderung)", L"Escolher taxa de amostragem (reinicia)", L"Samplefrequentie kiezen (herinit bij wijziging)", L"Wybierz czestotliwosc (reinicj. przy zmianie)", L"Cikis örnekleme hizini seç (degisince yeniden)"));
		if (rateSub) {
			rateSub->AddCheck(ID_MP_SET_RATE_44100, L"44100 Hz", savedata.samples == 44100);
			rateSub->AddCheck(ID_MP_SET_RATE_48000, L"48000 Hz", savedata.samples == 48000);
			rateSub->AddCheck(ID_MP_SET_RATE_96000, L"96000 Hz", savedata.samples == 96000);
			rateSub->AddCheck(ID_MP_SET_RATE_192000, L"192000 Hz", savedata.samples == 192000);
		}
	}

	menu.AddSeparator();
	menu.AddCheck(ID_MP_SET_AERO,
		LL14(L"アクリルモード", L"Acrylic mode", L"Mode acrylique", L"Modalità acrilico", L"Modo acrilico",
			L"아크릴 모드", L"亚克力模式", L"وضع الأكريليك", L"Акриловый режим", L"Acryl-Modus",
			L"Modo acrilico", L"Acrylmodus", L"Tryb akrylowy", L"Akrilik mod"),
		savedata.aero != 0,
		LL14(L"ウィンドウ背景をアクリル／半透明スタイルにします", L"Use acrylic/translucent window backgrounds", L"Utiliser un fond acrylique/translucide", L"Usa sfondo acrilico/traslucido", L"Usar fondo acrilico/translucido", L"창 배경을 아크릴/반투명으로", L"使用亚克力/半透明窗口背景", L"استخدام خلفية أكريليك/شفافة", L"Акриловый/полупрозрачный фон окна", L"Acryl-/Halbtransparenten Fensterhintergrund nutzen", L"Usar fundo acrilico/translucido", L"Acryl-/doorschijnende vensterachtergrond", L"Uzyj akrylowego/polprzezroczystego tla", L"Pencere arka planini akrilik/yarisaydam yap"));
	menu.AddCheck(ID_MP_SET_LRC_NET,
		LL14(L"ネットから LRC 取得", L"Fetch LRC from network", L"Télécharger LRC reseau", L"Scarica LRC rete", L"Obtener LRC de red",
			L"네트워크에서 LRC 가져오기", L"从网络获取 LRC", L"جلب LRC من الشبكة", L"Загрузить LRC из сети", L"LRC aus dem Netz laden",
			L"Buscar LRC na rede", L"LRC van netwerk ophalen", L"Pobierz LRC z sieci", L"Agdan LRC al"),
		savedata.lrc_net != 0,
		LL14(L"ネットから歌詞（LRC）を自動取得します", L"Automatically fetch lyrics (LRC) from the network", L"Télécharger automatiquement les paroles (LRC)", L"Scarica automaticamente i testi (LRC)", L"Obtener automaticamente la letra (LRC) de la red", L"네트워크에서 가사(LRC) 자동 가져오기", L"自动从网络获取歌词（LRC）", L"جلب الكلمات (LRC) تلقائياً من الشبكة", L"Автоматически загружать текст (LRC) из сети", L"Liedtexte (LRC) automatisch aus dem Netz laden", L"Buscar letra (LRC) automaticamente na rede", L"Songtekst (LRC) automatisch van het netwerk ophalen", L"Automatycznie pobieraj tekst (LRC) z sieci", L"Agdan sozleri (LRC) otomatik al"));
	menu.AddCheck(ID_MP_SET_SPEANA,
		LL14(L"スペアナモード", L"Spectrum analyzer mode", L"Mode speana", L"Modalità speana", L"Modo speana",
			L"스펙애너 모드", L"频谱模式", L"وضع speana", L"Режим speana", L"Speana-Modus",
			L"Modo speana", L"Speana-modus", L"Tryb speana", L"Speana modu"),
		savedata.speanamode != 0,
		LL14(L"バナー／ジャケット周辺のスペクトラム表示を有効にします", L"Enable spectrum display around the banner/jacket", L"Activer l'affichage spectre autour de la banniere", L"Abilita lo spettro intorno al banner/copertina", L"Activar el espectro alrededor del banner/caratula", L"배너/재킷 주변 스펙트럼 표시를 켭니다", L"启用横幅/封面附近的频谱显示", L"تفعيل عرض الطيف حول الشريط/الغلاف", L"Включить спектр у баннера/обложки", L"Spektrum um Banner/Cover aktivieren", L"Ativar espectro ao redor do banner/capa", L"Spectrum rond banner/hoes inschakelen", L"Włącz widmo wokol banera/okladki", L"Banner/kapak cevresinde spektrum gösterimini ac"));

	menu.AddSeparator();
	{
		CCustomPopupMenu* mp3Sub = menu.AddSubMenu(LL14(L"mp3 音量", L"mp3 volume", L"Volume mp3", L"Volume mp3", L"Volumen mp3", L"mp3 볼륨", L"mp3 音量", L"مستوى mp3", L"Громкость mp3", L"mp3-Lautstärke", L"Volume mp3", L"mp3-volume", L"Głośność mp3", L"mp3 ses"), LL14(L"mp3 再生時の内部ゲイン倍率を選びます", L"Choose internal gain multiplier for mp3 playback", L"Choisir le gain interne pour la lecture mp3", L"Scegli il gain interno per la riproduzione mp3", L"Elegir la ganancia interna para mp3", L"mp3 재생 내부 게인 배율을 선택", L"选择 mp3 播放的内部增益倍率", L"اختيار مضاعف الكسب الداخلي لتشغيل mp3", L"Выбрать внутренний коэффициент для mp3", L"Internen Gain-Faktor für mp3 wählen", L"Escolher o ganho interno para mp3", L"Interne gain-factor voor mp3 kiezen", L"Wybierz wewnetrzny wspolczynnik gain dla mp3", L"mp3 çalma dahili kazanc carpanini seç"));
		if (mp3Sub) {
			mp3Sub->AddCheck(ID_MP_SET_MP3_1, L"1.0x", savedata.mp3 == 1);
			mp3Sub->AddCheck(ID_MP_SET_MP3_2, L"1.5x", savedata.mp3 == 2);
			mp3Sub->AddCheck(ID_MP_SET_MP3_3, L"2.0x", savedata.mp3 == 3);
			mp3Sub->AddCheck(ID_MP_SET_MP3_4, L"2.5x", savedata.mp3 == 4);
			mp3Sub->AddCheck(ID_MP_SET_MP3_5, L"3.0x", savedata.mp3 == 5);
		}
		CCustomPopupMenu* spcSub = menu.AddSubMenu(LL14(L"SPC/HES 音量", L"SPC/HES volume", L"Volume SPC/HES", L"Volume SPC/HES", L"Volumen SPC/HES", L"SPC/HES 볼륨", L"SPC/HES 音量", L"مستوى SPC/HES", L"Громкость SPC/HES", L"SPC/HES-Lautstärke", L"Volume SPC/HES", L"SPC/HES-volume", L"Głośność SPC/HES", L"SPC/HES ses"), LL14(L"SPC/HES 再生時の内部ゲイン倍率を選びます", L"Choose internal gain multiplier for SPC/HES", L"Choisir le gain interne pour SPC/HES", L"Scegli il gain interno per SPC/HES", L"Elegir la ganancia interna para SPC/HES", L"SPC/HES 재생 내부 게인 배율을 선택", L"选择 SPC/HES 播放的内部增益倍率", L"اختيار مضاعف الكسب الداخلي لـ SPC/HES", L"Выбрать внутренний коэффициент для SPC/HES", L"Internen Gain-Faktor für SPC/HES wählen", L"Escolher o ganho interno para SPC/HES", L"Interne gain-factor voor SPC/HES kiezen", L"Wybierz wewnetrzny wspolczynnik gain dla SPC/HES", L"SPC/HES çalma dahili kazanc carpanini seç"));
		if (spcSub) {
			spcSub->AddCheck(ID_MP_SET_SPC_1, L"1x", savedata.spc == 1);
			spcSub->AddCheck(ID_MP_SET_SPC_2, L"2x", savedata.spc == 2);
			spcSub->AddCheck(ID_MP_SET_SPC_4, L"4x", savedata.spc == 4);
			spcSub->AddCheck(ID_MP_SET_SPC_8, L"8x", savedata.spc == 8);
			spcSub->AddCheck(ID_MP_SET_SPC_16, L"16x", savedata.spc == 16);
		}
		CCustomPopupMenu* kpiSub = menu.AddSubMenu(LL14(L"その他 kpi 音量", L"Other kpi volume", L"Volume kpi autres", L"Volume kpi altri", L"Volumen kpi otros", L"기타 kpi 볼륨", L"其他 kpi 音量", L"مستوى kpi أخرى", L"Громкость прочих kpi", L"Sonstige kpi-Lautstärke", L"Volume kpi outros", L"Overig kpi-volume", L"Głośność innych kpi", L"Diger kpi ses"), LL14(L"その他 kpi 再生時の内部ゲイン倍率を選びます", L"Choose internal gain multiplier for other kpi formats", L"Choisir le gain interne pour les autres kpi", L"Scegli il gain interno per altri kpi", L"Elegir la ganancia interna para otros kpi", L"기타 kpi 재생 내부 게인 배율을 선택", L"选择其他 kpi 播放的内部增益倍率", L"اختيار مضاعف الكسب الداخلي لـ kpi الأخرى", L"Выбрать внутренний коэффициент для прочих kpi", L"Internen Gain-Faktor für sonstige kpi wählen", L"Escolher o ganho interno para outros kpi", L"Interne gain-factor voor overige kpi kiezen", L"Wybierz wewnetrzny wspolczynnik gain dla innych kpi", L"Diger kpi çalma dahili kazanc carpanini seç"));
		if (kpiSub) {
			kpiSub->AddCheck(ID_MP_SET_KPI_1, L"1.0x", savedata.kpivol == 1);
			kpiSub->AddCheck(ID_MP_SET_KPI_2, L"2.0x", savedata.kpivol == 2);
			kpiSub->AddCheck(ID_MP_SET_KPI_3, L"3.0x", savedata.kpivol == 3);
			kpiSub->AddCheck(ID_MP_SET_KPI_4, L"4.0x", savedata.kpivol == 4);
			kpiSub->AddCheck(ID_MP_SET_KPI_5, L"5.0x", savedata.kpivol == 5);
		}
		CCustomPopupMenu* waSub = menu.AddSubMenu(LL14(L"Winamp/XMPlay/AIMP 音量", L"Winamp/XMPlay/AIMP volume", L"Volume Winamp/XMPlay/AIMP", L"Volume Winamp/XMPlay/AIMP", L"Volumen Winamp/XMPlay/AIMP", L"Winamp/XMPlay/AIMP 볼륨", L"Winamp/XMPlay/AIMP 音量", L"مستوى Winamp/XMPlay/AIMP", L"Громкость Winamp/XMPlay/AIMP", L"Winamp/XMPlay/AIMP-Lautstärke", L"Volume Winamp/XMPlay/AIMP", L"Winamp/XMPlay/AIMP-volume", L"Głośność Winamp/XMPlay/AIMP", L"Winamp/XMPlay/AIMP ses"), LL14(L"Winamp/XMPlay/AIMP 再生時の内部ゲイン倍率を選びます", L"Choose internal gain multiplier for Winamp/XMPlay/AIMP", L"Choisir le gain interne pour Winamp/XMPlay/AIMP", L"Scegli il gain interno per Winamp/XMPlay/AIMP", L"Elegir la ganancia interna para Winamp/XMPlay/AIMP", L"Winamp/XMPlay/AIMP 재생 내부 게인 배율을 선택", L"选择 Winamp/XMPlay/AIMP 播放的内部增益倍率", L"اختيار مضاعف الكسب الداخلي لـ Winamp/XMPlay/AIMP", L"Выбрать внутренний коэффициент для Winamp/XMPlay/AIMP", L"Internen Gain-Faktor für Winamp/XMPlay/AIMP wählen", L"Escolher o ganho interno para Winamp/XMPlay/AIMP", L"Interne gain-factor voor Winamp/XMPlay/AIMP kiezen", L"Wybierz wewnetrzny wspolczynnik gain dla Winamp/XMPlay/AIMP", L"Winamp/XMPlay/AIMP çalma dahili kazanc carpanini seç"));
		if (waSub) {
			waSub->AddCheck(ID_MP_SET_WA_1, L"1.0x", savedata.winampvol == 1);
			waSub->AddCheck(ID_MP_SET_WA_2, L"2.0x", savedata.winampvol == 2);
			waSub->AddCheck(ID_MP_SET_WA_3, L"3.0x", savedata.winampvol == 3);
			waSub->AddCheck(ID_MP_SET_WA_4, L"4.0x", savedata.winampvol == 4);
			waSub->AddCheck(ID_MP_SET_WA_5, L"5.0x", savedata.winampvol == 5);
		}
		CCustomPopupMenu* cemuSub = menu.AddSubMenu(LL14(L"CEmu 音量", L"CEmu volume", L"Volume CEmu", L"Volume CEmu", L"Volumen CEmu", L"CEmu 볼륨", L"CEmu 音量", L"مستوى CEmu", L"Громкость CEmu", L"CEmu-Lautstärke", L"Volume CEmu", L"CEmu-volume", L"Głośność CEmu", L"CEmu ses"), LL14(L"CEmu 再生時の内部ゲイン倍率を選びます", L"Choose internal gain multiplier for CEmu", L"Choisir le gain interne pour CEmu", L"Scegli il gain interno per CEmu", L"Elegir la ganancia interna para CEmu", L"CEmu 재생 내부 게인 배율을 선택", L"选择 CEmu 播放的内部增益倍率", L"اختيار مضاعف الكسب الداخلي لـ CEmu", L"Выбрать внутренний коэффициент для CEmu", L"Internen Gain-Faktor für CEmu wählen", L"Escolher o ganho interno para CEmu", L"Interne gain-factor voor CEmu kiezen", L"Wybierz wewnetrzny wspolczynnik gain dla CEmu", L"CEmu çalma dahili kazanc carpanini seç"));
		if (cemuSub) {
			cemuSub->AddCheck(ID_MP_SET_CEMU_1, L"1.0x", savedata.cemuvol == 1);
			cemuSub->AddCheck(ID_MP_SET_CEMU_2, L"2.0x", savedata.cemuvol == 2);
			cemuSub->AddCheck(ID_MP_SET_CEMU_3, L"3.0x", savedata.cemuvol == 3);
			cemuSub->AddCheck(ID_MP_SET_CEMU_4, L"4.0x", savedata.cemuvol == 4);
			cemuSub->AddCheck(ID_MP_SET_CEMU_5, L"5.0x", savedata.cemuvol == 5);
		}
	}
	menu.AddCheck(ID_MP_SET_M4A,
		LL14(L"m4a 内蔵エンジン", L"Built-in m4a engine", L"Moteur m4a integre", L"Motore m4a interno", L"Motor m4a integrado",
			L"m4a 내장 엔진", L"内置 m4a 引擎", L"محرك m4a مدمج", L"Встроенный m4a", L"Integrierte m4a-Engine",
			L"Motor m4a interno", L"Ingebouwde m4a-engine", L"Wbudowany silnik m4a", L"Dahili m4a motoru"),
		savedata.m4a != 0,
		LL14(L"m4a/AAC を内蔵エンジンでデコードします", L"Decode m4a/AAC with the built-in engine", L"Decoder m4a/AAC avec le moteur integre", L"Decodifica m4a/AAC con il motore interno", L"Decodificar m4a/AAC con el motor integrado", L"m4a/AAC를 내장 엔진으로 디코드", L"用内置引擎解码 m4a/AAC", L"فك m4a/AAC بالمحرك المدمج", L"Декодировать m4a/AAC встроенным движком", L"m4a/AAC mit integrierter Engine dekodieren", L"Decodificar m4a/AAC com o motor interno", L"m4a/AAC decoderen met de ingebouwde engine", L"Dekoduj m4a/AAC wbudowanym silnikiem", L"m4a/AAC'yi dahili motorla coz"));
	menu.AddCheck(ID_MP_SET_MP3ORIG,
		LL14(L"mp3 オリジナルデコーダ", L"Original mp3 decoder", L"Decodeur mp3 original", L"Decoder mp3 originale", L"Decodificador mp3 original",
			L"mp3 원본 디코더", L"原始 mp3 解码器", L"مفكك mp3 أصلي", L"Оригинальный mp3-декодер", L"Originaler mp3-Decoder",
			L"Decoder mp3 original", L"Originele mp3-decoder", L"Oryginalny dekoder mp3", L"Orijinal mp3 cozucu"),
		savedata.mp3orig != 0,
		LL14(L"mp3 をオリジナル互換デコーダで再生します", L"Play mp3 with the original-compatible decoder", L"Lire le mp3 avec le decodeur original", L"Riproduci mp3 con il decoder originale", L"Reproducir mp3 con el decodificador original", L"mp3를 원본 호환 디코더로 재생", L"用原始兼容解码器播放 mp3", L"تشغيل mp3 بمفكك متوافق أصلي", L"Воспроизводить mp3 оригинальным декодером", L"mp3 mit originalem Decoder wiedergeben", L"Reproduzir mp3 com o decoder original", L"mp3 afspelen met de originele decoder", L"Odtwarzaj mp3 oryginalnym dekoderem", L"mp3'u orijinal uyumlu cozucuyle cal"));

	menu.AddSeparator();
	menu.AddCommand(ID_MP_SET_OPEN,
		LL14(L"設定画面を開く…", L"Open settings…", L"Ouvrir les réglages…", L"Apri impostazioni…", L"Abrir ajustes…",
			L"설정 화면 열기…", L"打开设置…", L"فتح الإعدادات…", L"Открыть настройки…", L"Einstellungen öffnen…",
			L"Abrir configurações…", L"Instellingen openen…", L"Otworz ustawienia…", L"Ayarlari ac…"),
			LL14(L"詳細な設定ダイアログを開きます", L"Open the full settings dialog", L"Ouvrir la boite de dialogue des réglages", L"Apri la finestra delle impostazioni", L"Abrir el dialogo de ajustes", L"상세 설정 대화상자를 엽니다", L"打开详细设置对话框", L"فتح مربع حوار الإعدادات", L"Открыть диалог настроек", L"Einstellungsdialog öffnen", L"Abrir o dialogo de configurações", L"Instellingendialoog openen", L"Otworz okno ustawien", L"Ayarlar penceresini ac"));

	const UINT cmd = menu.Track(screenPt, owner);
	if (!cmd) return;

	BOOL needSound = FALSE;
	BOOL needPersist = TRUE;
	if (cmd == ID_MP_SET_OPEN) {
		if (mp && ::IsWindow(mp->GetSafeHwnd()))
			mp->PostMessage(WM_COMMAND, MAKEWPARAM(IDC_MP_SETTINGS, BN_CLICKED), 0);
		else if (og && ::IsWindow(og->GetSafeHwnd()))
			og->PostMessage(WM_COMMAND, MAKEWPARAM(IDC_BUTTON21, BN_CLICKED), 0);
		return;
	} else if (cmd == ID_MP_SET_UPSCALE) {
		savedata.upscale_enable = savedata.upscale_enable ? 0 : 1;
		needSound = TRUE;
	} else if (cmd == ID_MP_SET_BIT16) {
		savedata.bit24 = 0; savedata.bit32 = 0; needSound = TRUE;
	} else if (cmd == ID_MP_SET_BIT24) {
		savedata.bit24 = 1; savedata.bit32 = 0; needSound = TRUE;
	} else if (cmd == ID_MP_SET_BIT32) {
		savedata.bit32 = 1; needSound = TRUE;
	} else if (cmd >= ID_MP_SET_SPK0 && cmd <= ID_MP_SET_SPK5) {
		savedata.speaker_layout = (int)(cmd - ID_MP_SET_SPK0);
		needSound = TRUE;
	} else if (cmd == ID_MP_SET_RATE_44100) { savedata.samples = 44100; needSound = TRUE; }
	else if (cmd == ID_MP_SET_RATE_48000) { savedata.samples = 48000; needSound = TRUE; }
	else if (cmd == ID_MP_SET_RATE_96000) { savedata.samples = 96000; needSound = TRUE; }
	else if (cmd == ID_MP_SET_RATE_192000) { savedata.samples = 192000; needSound = TRUE; }
	else if (cmd == ID_MP_SET_AERO) {
		savedata.aero = savedata.aero ? 0 : 1;
		MpPersistSavedataQuick();
		CCC_NotifyAeroSettingChanged();
		return;
	} else if (cmd == ID_MP_SET_LRC_NET) {
		savedata.lrc_net = savedata.lrc_net ? 0 : 1;
	} else if (cmd == ID_MP_SET_SPEANA) {
		savedata.speanamode = savedata.speanamode ? 0 : 1;
	} else if (cmd == ID_MP_SET_M4A) {
		savedata.m4a = savedata.m4a ? 0 : 1;
	} else if (cmd == ID_MP_SET_MP3ORIG) {
		savedata.mp3orig = savedata.mp3orig ? 0 : 1;
	} else if (cmd >= ID_MP_SET_MP3_1 && cmd <= ID_MP_SET_MP3_5) {
		savedata.mp3 = (int)(cmd - ID_MP_SET_MP3_1) + 1;
	} else if (cmd == ID_MP_SET_SPC_1) savedata.spc = 1;
	else if (cmd == ID_MP_SET_SPC_2) savedata.spc = 2;
	else if (cmd == ID_MP_SET_SPC_4) savedata.spc = 4;
	else if (cmd == ID_MP_SET_SPC_8) savedata.spc = 8;
	else if (cmd == ID_MP_SET_SPC_16) savedata.spc = 16;
	else if (cmd >= ID_MP_SET_KPI_1 && cmd <= ID_MP_SET_KPI_5) {
		savedata.kpivol = (int)(cmd - ID_MP_SET_KPI_1) + 1;
	} else if (cmd >= ID_MP_SET_WA_1 && cmd <= ID_MP_SET_WA_5) {
		savedata.winampvol = (int)(cmd - ID_MP_SET_WA_1) + 1;
	} else if (cmd >= ID_MP_SET_CEMU_1 && cmd <= ID_MP_SET_CEMU_5) {
		savedata.cemuvol = (int)(cmd - ID_MP_SET_CEMU_1) + 1;
	} else {
		needPersist = FALSE;
	}

	if (needPersist)
		MpPersistSavedataQuick();
	if (needSound)
		MpRecreatePlaybackOutput();
}

void CMediaPlayerDlg::ShowFolderExtrasMenu(CPoint screenPt)
{
	CCustomPopupMenu menu;
	menu.SetAeroMode(FALSE);
	menu.AddCommand(ID_MP_FOLDER_OPEN,
		LL14(L"フォルダ設定を開く…", L"Open folder settings…", L"Ouvrir paramètres dossier…", L"Apri impostazioni cartella…", L"Abrir config. carpeta…",
			L"폴더 설정 열기…", L"打开文件夹设置…", L"فتح إعدادات المجلد…", L"Открыть настройки папки…", L"Ordnereinstellungen öffnen…",
			L"Abrir config. pasta…", L"Mapinstellingen openen…", L"Otworz ustawienia folderu…", L"Klasör ayarlarıni ac…"),
			LL14(L"監視フォルダなどのフォルダ設定を開きます", L"Open folder settings (watched folders, etc.)", L"Ouvrir les paramètres de dossiers", L"Apri le impostazioni cartelle", L"Abrir la configuración de carpetas", L"감시 폴더 등 폴더 설정을 엽니다", L"打开文件夹设置（监视文件夹等）", L"فتح إعدادات المجلدات", L"Открыть настройки папок", L"Ordnereinstellungen öffnen", L"Abrir as configurações de pastas", L"Mapinstellingen openen", L"Otworz ustawienia folderow", L"Klasör ayarlarıni ac"));
	menu.AddCommand(ID_MP_FOLDER_ADD,
		LL14(L"フォルダを追加…", L"Add folder…", L"Ajouter un dossier…", L"Aggiungi cartella…", L"Añadir carpeta…",
			L"폴더 추가…", L"添加文件夹…", L"إضافة مجلد…", L"Добавить папку…", L"Ordner hinzufügen…",
			L"Adicionar pasta…", L"Map toevoegen…", L"Dodaj folder…", L"Klasör ekle…"),
			LL14(L"ライブラリへ新しいフォルダを追加します", L"Add a new folder to the library", L"Ajouter un nouveau dossier à la bibliotheque", L"Aggiungi una nuova cartella alla libreria", L"Añadir una carpeta nueva a la biblioteca", L"라이브러리에 새 폴더를 추가", L"向媒体库添加新文件夹", L"إضافة مجلد جديد إلى المكتبة", L"Добавить новую папку в библиотеку", L"Neuen Ordner zur Bibliothek hinzufügen", L"Adicionar uma nova pasta a biblioteca", L"Een nieuwe map aan de bibliotheek toevoegen", L"Dodaj nowy folder do biblioteki", L"Kitapliga yeni klasor ekle"));
	menu.AddCommand(ID_MP_FOLDER_SYNC,
		LL14(L"フォルダ同期差分…", L"Folder sync diff…", L"Diff sync dossier…", L"Diff sync cartella…", L"Diff sync carpeta…",
			L"폴더 동기화 차이…", L"文件夹同步差异…", L"فرق مزامنة المجلد…", L"Разница синхр. папки…", L"Ordner-Sync-Diff…",
			L"Diff sync pasta…", L"Map-sync-diff…", L"Roznica sync folderu…", L"Klasör senkron fark…"),
			LL14(L"監視フォルダとリストの差分を確認・同期します", L"Review and sync differences vs watched folders", L"Verifier/synchroniser les differences des dossiers", L"Controlla/sincronizza le differenze delle cartelle", L"Revisar/sincronizar diferencias de carpetas", L"감시 폴더와 목록 차이를 확인하고 동기화", L"查看并同步监视文件夹与列表的差异", L"مراجعة ومزامنة فروق المجلدات", L"Проверить и синхронизировать различия папок", L"Differenzen zu Uberwachungsordnern prufen/synchronisieren", L"Revisar e sincronizar diferencas das pastas", L"Mapverschillen controleren/synchroniseren", L"Sprawdz i zsynchronizuj roznice folderow", L"Klasör farklarini incele ve senkronize et"));
	const UINT cmd = menu.Track(screenPt, this);
	if (cmd == ID_MP_FOLDER_OPEN) OnFolder();
	else if (cmd == ID_MP_FOLDER_ADD) OnAddFolder();
	else if (cmd == ID_MP_FOLDER_SYNC) OnFolderSyncDiff();
}

void CMediaPlayerDlg::ShowEqButtonExtrasMenu(CPoint screenPt)
{
	CCustomPopupMenu menu;
	menu.SetAeroMode(FALSE);
	menu.AddCommand(ID_MP_OPEN_EQ,
		LL14(L"イコライザを開く", L"Open equalizer", L"Ouvrir l'égaliseur", L"Apri equalizzatore", L"Abrir ecualizador",
			L"이퀄라이저 열기", L"打开均衡器", L"فتح المعادل", L"Открыть эквалайзер", L"Equalizer öffnen",
			L"Abrir equalizador", L"Equalizer openen", L"Otworz equalizer", L"Equalizeri ac"),
			LL14(L"イコライザーウィンドウを開閉します", L"Open or close the equalizer window", L"Ouvrir/fermer la fenêtre égaliseur", L"Apri/chiudi la finestra equalizzatore", L"Abrir/cerrar la ventana del ecualizador", L"이퀄라이저 창을 여닫기", L"打开或关闭均衡器窗口", L"فتح/إغلاق نافذة المعادل", L"Открыть/закрыть окно эквалайзера", L"Equalizer-Fenster öffnen/schließen", L"Abrir/fechar a janela do equalizador", L"Equalizervenster openen/sluiten", L"Otworz/zamknij okno equalizera", L"Equalizer penceresini ac/kapat"));
	menu.AddCommand(ID_MP_EQBTN_FLAT,
		LL14(L"デフォルト（フラット）", L"Default (flat)", L"Par défaut (plat)", L"Predefinito (piatto)", L"Predeterminado (plano)",
			L"기본(플랫)", L"默认（平直）", L"افتراضي (مسطح)", L"По умолчанию (ровный)", L"Standard (flach)",
			L"Padrao (plano)", L"Standaard (vlak)", L"Domyslny (plaski)", L"Varsayilan (duz)"),
			LL14(L"EQ をフラット（効果なし）に戻します", L"Reset EQ to flat (no boost/cut)", L"Remettre l'EQ a plat", L"Ripristina EQ piatto", L"Restablecer el EQ a plano", L"EQ를 플랫(효과 없음)으로 되돌림", L"将 EQ 重置为平直", L"إعادة EQ إلى المستوى المسطح", L"Сбросить EQ в ровный", L"EQ auf flach zurücksetzen", L"Redefinir o EQ para plano", L"EQ terugzetten naar vlak", L"Przywróć EQ do plaskiego", L"EQ'yu duz (etkisiz) yap"));
	menu.AddCommand(ID_MP_EQBTN_SUGGEST,
		LL14(L"キーからEQを提案", L"Suggest EQ from key", L"Suggérer EQ depuis la tonalité", L"Suggerisci EQ dalla tonalità", L"Sugerir EQ desde tonalidad",
			L"키에서 EQ 제안", L"根据调性建议 EQ", L"اقتراح EQ من المفتاح", L"Предложить EQ по тональности", L"EQ aus Tonart vorschlagen",
			L"Sugerir EQ pela tonalidade", L"EQ voorstellen uit toonsoort", L"Zaproponuj EQ z tonacji", L"Anahtardan EQ oner"),
			LL14(L"検出キーに基づく EQ カーブを提案します", L"Suggest an EQ curve from the detected key", L"Suggérer une courbe EQ selon la tonalite", L"Suggerisci una curva EQ dalla tonalita", L"Sugerir una curva EQ segun la tonalidad", L"감지된 키 기반 EQ 커브 제안", L"根据检测到的调性建议 EQ 曲线", L"اقتراح منحنى EQ حسب المفتاح", L"Предложить кривую EQ по тональности", L"EQ-Kurve aus erkannter Tonart vorschlagen", L"Sugerir uma curva EQ pela tonalidade", L"EQ-curve voorstellen uit gedetecteerde toonsoort", L"Zaproponuj krzywa EQ z tonacji", L"Algilanan anahtara gore EQ egrisi oner"));
	menu.AddCheck(ID_MP_EQBTN_AUTO,
		LL14(L"キー検出時に自動提案", L"Auto-suggest on key detect", L"Suggestion auto sur détection", L"Suggerimento auto su rilevamento", L"Sugerencia auto al detectar",
			L"키 검출 시 자동 제안", L"检测到调性时自动建议", L"اقتراح تلقائي عند الكشف", L"Авто-предложение по ключу", L"Auto-Vorschlag bei Erkennung",
			L"Sugestao auto na deteccao", L"Auto-voorstel bij detectie", L"Auto-propozycja przy wykryciu", L"Algilamada otomatik oneri"),
		savedata.mpKeyEqSuggest != 0,
		LL14(L"キー検出時に EQ 提案を自動適用します", L"Auto-apply EQ suggestions when a key is detected", L"Appliquer auto les suggestions EQ à la detection", L"Applica auto i suggerimenti EQ al rilevamento", L"Aplicar auto sugerencias EQ al detectar", L"키 검출 시 EQ 제안을 자동 적용", L"检测到调性时自动应用 EQ 建议", L"تطبيق اقتراحات EQ تلقائياً عند الكشف", L"Автоприменять предложения EQ при детекции", L"EQ-Vorschlage bei Tonarterkennung automatisch anwenden", L"Aplicar auto sugestoes de EQ na deteccao", L"EQ-voorstellen automatisch toepassen bij detectie", L"Auto-stosuj propozycję EQ przy wykryciu", L"Anahtar algilaninca EQ onerisini otomatik uygula"));
	const UINT cmd = menu.Track(screenPt, this);
	if (cmd == ID_MP_OPEN_EQ) {
		OnEq();
	} else if (cmd == ID_MP_EQBTN_FLAT) {
		savedata.eqsoundeq = 0;
		equaliser(0, 0, 2);
		MpPersistSavedataQuick();
	} else if (cmd == ID_MP_EQBTN_SUGGEST) {
		OnEq();
	} else if (cmd == ID_MP_EQBTN_AUTO) {
		savedata.mpKeyEqSuggest = savedata.mpKeyEqSuggest ? 0 : 1;
		MpPersistSavedataQuick();
	}
}

void CMediaPlayerDlg::ShowFadeExtrasMenu(CPoint screenPt)
{
	CCustomPopupMenu menu;
	menu.SetAeroMode(FALSE);
	menu.AddCommand(ID_MP_FADE_NOW,
		LL14(L"今すぐフェードアウト", L"Fade out now", L"Fondu maintenant", L"Dissolvenza ora", L"Desvanecer ahora",
			L"지금 페이드 아웃", L"立即淡出", L"تلاشي الآن", L"Затухание сейчас", L"Jetzt ausblenden",
			L"Desvanecer agora", L"Nu uitfaden", L"Wycisz teraz", L"Simdi soluklastir"),
			LL14(L"いま再生中の曲をすぐにフェードアウトします", L"Fade out the current track immediately", L"Faire un fondu immediat de la piste", L"Esegui dissolvenza immediata del brano", L"Desvanecer inmediatamente la pista actual", L"현재 곡을 바로 페이드 아웃", L"立即淡出当前曲目", L"تلاشي المقطع الحالي فوراً", L"Сразу затушить текущий трек", L"Aktuellen Titel sofort ausblenden", L"Desvanecer a faixa atual imediatamente", L"Huidige nummer meteen uitfaden", L"Wycisz bieżący utwor natychmiast", L"Calan parçayı hemen soluklastir"));
	menu.AddCheck(ID_MP_XFADE_PREVIEW,
		LL14(L"クロスフェード帯をシークに表示", L"Show crossfade band on seek", L"Afficher bande xfade sur seek", L"Mostra banda xfade sul seek", L"Mostrar banda xfade en seek",
			L"시크에 크로스페이드 대역 표시", L"在进度条显示交叉淡入淡出带", L"إظهار نطاق xfade على الشريط", L"Показывать полосу xfade на сике", L"Xfade-Band auf Seek zeigen",
			L"Mostrar faixa xfade no seek", L"Xfade-band op seek tonen", L"Pokaż pasmo xfade na seek", L"Seekte xfade bandini göster"),
		savedata.mpXfadePreview != 0,
		LL14(L"書き出しクロスフェードの重なり帯をシークに表示します", L"Show the export crossfade overlap band on the seek bar", L"Afficher la bande de chevauchement xfade sur la barre", L"Mostra la banda di sovrapposizione xfade sulla barra", L"Mostrar la banda de solape xfade en la barra", L"내보내기 크로스페이드 겹침을 시크바에 표시", L"在进度条显示导出交叉淡化重叠带", L"عرض شريط تداخل xfade على الشريط", L"Показать полосу перекрытия xfade на сике", L"Export-Xfade-Uberlappung auf der Suchleiste zeigen", L"Mostrar a faixa de sobreposição xfade na barra", L"Export-xfade-overlap op de zoekbalk tonen", L"Pokaż pasmo nakladania xfade na pasku", L"Disa aktarma xfade bindirme bandini seekte göster"));
	const UINT cmd = menu.Track(screenPt, this);
	if (cmd == ID_MP_FADE_NOW) OnFadeout();
	else if (cmd == ID_MP_XFADE_PREVIEW) OnXfadePreviewToggle();
}

void CMediaPlayerDlg::ShowPlayModeExtrasMenu(CPoint screenPt)
{
	CCustomPopupMenu menu;
	menu.SetAeroMode(FALSE);
	const BOOL cont = m_renzoku.GetSafeHwnd() ? (m_renzoku.GetCheck() != 0) : FALSE;
	const BOOL loop = m_loop.GetSafeHwnd() ? (m_loop.GetCheck() != 0) : FALSE;
	const BOOL rnd = m_random.GetSafeHwnd() ? (m_random.GetCheck() != 0) : FALSE;
	menu.AddCheck(ID_MP_MODE_CONT,
		LL14(L"連続再生", L"Continuous", L"Lecture continue", L"Continua", L"Continua",
			L"연속 재생", L"连续播放", L"تشغيل متتابع", L"Подряд", L"Folge",
			L"Continuo", L"Doorlopend", L"Ciagle", L"Surekli"),
		cont,
		LL14(L"リストを最後まで連続再生します", L"Play through the list continuously", L"Lire la liste en continu", L"Riproduci l'elenco in continuo", L"Reproducir la lista de forma continua", L"목록을 끝까지 연속 재생", L"连续播放列表直到结束", L"تشغيل القائمة بشكل متتابع", L"Воспроизводить список подряд", L"Liste durchgehend abspielen", L"Reproduzir a lista continuamente", L"Lijst doorlopend afspelen", L"Odtwarzaj liste ciagle", L"Listeyi surekli cal"));
	menu.AddCheck(ID_MP_MODE_LOOP,
		LL14(L"ループ再生", L"Loop", L"Boucle", L"Loop", L"Repetir",
			L"루프", L"循环", L"تكرار", L"Цикл", L"Schleife",
			L"Repetir", L"Lus", L"Petla", L"Döngü"),
		loop,
		LL14(L"現在の曲または選択区間をループ再生します", L"Loop the current track or selected range", L"Boucler la piste ou la plage sélectionnée", L"Ripeti il brano o l'intervallo selezionato", L"Repetir la pista o el rango seleccionado", L"현재 곡 또는 선택 구간을 루프", L"循环当前曲目或所选区间", L"تكرار المقطع أو النطاق المحدد", L"Зациклить текущий трек или диапазон", L"Aktuellen Titel oder Bereich in Schleife", L"Repetir a faixa ou o intervalo selecionado", L"Huidige nummer of bereik herhalen", L"Zapętl bieżący utwor lub zakres", L"Geçerli parçayı veya aralığı döngüye al"));
	menu.AddCheck(ID_MP_MODE_RAND,
		LL14(L"ランダム再生", L"Random", L"Aléatoire", L"Casuale", L"Aleatorio",
			L"랜덤", L"随机", L"عشوائي", L"Случайно", L"Zufall",
			L"Aleatorio", L"Willekeurig", L"Losowo", L"Rastgele"),
		rnd,
		LL14(L"リストをランダム順で再生します", L"Play the list in random order", L"Lire la liste dans un ordre aléatoire", L"Riproduci l'elenco in ordine casuale", L"Reproducir la lista en orden aleatorio", L"목록을 무작위 순서로 재생", L"按随机顺序播放列表", L"تشغيل القائمة بترتيب عشوائي", L"Воспроизводить список в случайном порядке", L"Liste in Zufallsreihenfolge abspielen", L"Reproduzir a lista em ordem aleatória", L"Lijst in willekeurige volgorde afspelen", L"Odtwarzaj liste losowo", L"Listeyi rastgele sirada cal"));
	const BOOL xf = savedata.play_xfade != 0;
	menu.AddCheck(ID_MP_MODE_XFADE,
		LL14(L"クロスフェード", L"Crossfade", L"Fondu croisé", L"Crossfade", L"Fundido cruzado",
			L"크로스페이드", L"交叉淡化", L"تلاشي متقاطع", L"Кроссфейд", L"Crossfade",
			L"Crossfade", L"Crossfade", L"Przenikanie", L"Çapraz gechis"),
		xf,
		LL14(L"連続再生時、曲のつなぎでフェードアウト／インします。ループ曲は5分時点でもクロスフェードします", L"During continuous play, fade out/in between tracks. Looped tracks also crossfade at 5 minutes", L"En lecture continue, enchainement en fondu. Boucles aussi a 5 min", L"In riproduzione continua, dissolve tra brani. Loop anche a 5 min", L"En reproducción continua, fundido entre pistas. Bucles también a 5 min", L"연속 재생 시 곡 전환에 페이드. 루프 곡은 5분에도 크로스페이드", L"连续播放时曲间淡入淡出。循环曲在5分钟时也交叉淡化", L"تلاشي عند الانتقال أثناء التشغيل المتتابع. الحلقات عند 5 دقائق أيضاً", L"При непрерывном воспроизведении — кроссфейд. Зацикленные — также на 5-й минуте", L"Bei Dauerwiedergabe zwischen Titeln überblenden. Loops auch nach 5 Min.", L"Na reprodução continua, crossfade entre faixas. Loops também aos 5 min", L"Bij doorlopend afspelen crossfaden tussen nummers. Loops ook na 5 min", L"Przy ciaglym odtwarzaniu przenikanie miedzy utworami. Petle tez po 5 min", L"Surekli çalmada parcilar arasi crossfade. Döngülu parcilar 5 dakikada da"));
	menu.AddSeparator();
	{
		const int em = (savedata.plEndMode >= 0 && savedata.plEndMode <= 3) ? savedata.plEndMode : 1;
		CCustomPopupMenu* endSub = menu.AddSubMenu(
			LL14(L"終了動作", L"End behavior", L"Action de fin", L"Comportamento fine", L"Comportamiento al final",
				L"종료 동작", L"结束行为", L"سلوك النهاية", L"Поведение в конце", L"Endverhalten",
				L"Comportamento no fim", L"Gedrag aan einde", L"Zachowanie na koncu", L"Bitiş davranisi"),
			LL14(L"プレイリスト終端での停止／繰返し／次リスト／循環", L"Stop, repeat, next list, or cycle at playlist end", L"Arrêt, repetition, liste suivante ou cycle en fin", L"Stop, ripeti, playlist succ. o ciclo a fine", L"Parar, repetir, lista siguiente o ciclar al final", L"목록 끝에서 정지/반복/다음 목록/순환", L"列表结束时停止/重复/下一列表/循环", L"توقف أو تكرار أو قائمة تالية أو تدوير عند النهاية", L"Стоп, повтор, следующий список или цикл в конце", L"Stoppen, wiederholen, naechste Liste oder Zyklus am Ende", L"Parar, repetir, proxima lista ou ciclar no fim", L"Stoppen, herhalen, volgende lijst of cyclus aan einde", L"Stop, powtorz, nastepna lista lub cykl na koncu", L"Sonda dur, tekrarla, sonraki liste veya dongu"));
		if (endSub) {
			endSub->AddCheck(ID_MP_MODE_END_STOP,
				LL14(L"最後で停止", L"Stop at end", L"Arrêt en fin", L"Stop a fine", L"Parar al final",
					L"끝에서 정지", L"结束时停止", L"توقف عند النهاية", L"Стоп в конце", L"Am Ende stoppen",
					L"Parar no fim", L"Stoppen aan einde", L"Stop na koncu", L"Sonda dur"),
				em == 0,
				LL14(L"プレイリストの最後の曲のあと再生を止めます", L"Stop playback after the last track", L"Arrêter après la derniere piste", L"Ferma dopo l'ultimo brano", L"Detener tras la ultima pista", L"마지막 곡 후 재생 정지", L"最后一首后停止", L"إيقاف بعد آخر مقطع", L"Остановить после последнего трека", L"Nach dem letzten Titel stoppen", L"Parar apos a ultima faixa", L"Stoppen na het laatste nummer", L"Zatrzymaj po ostatnim utworze", L"Son parcadan sonra dur"));
			endSub->AddCheck(ID_MP_MODE_END_REPEAT,
				LL14(L"同じリストを繰返し", L"Repeat list", L"Repeter la liste", L"Ripeti lista", L"Repetir lista",
					L"같은 목록 반복", L"重复同一列表", L"تكرار القائمة", L"Повтор списка", L"Liste wiederholen",
					L"Repetir lista", L"Lijst herhalen", L"Powtorz liste", L"Listeyi tekrarla"),
				em == 1,
				LL14(L"最後のあと、同じプレイリストを先頭から繰り返します", L"After the last track, repeat this playlist from the start", L"Après la fin, recommencer cette liste", L"Dopo l'ultimo, ripeti questa playlist", L"Tras el final, repetir esta lista", L"마지막 후 같은 목록을 처음부터", L"结束后从本列表开头重复", L"بعد النهاية أعد هذه القائمة من البداية", L"После конца повторить этот список с начала", L"Nach dem Ende diese Liste von vorn", L"Apos o fim, repetir esta lista do inicio", L"Na het einde deze lijst vanaf het begin", L"Po koncu powtorz te liste od poczatku", L"Sondan sonra bu listeyi bastan tekrarla"));
			endSub->AddCheck(ID_MP_MODE_END_NEXT,
				LL14(L"次のリストへ", L"Next playlist", L"Liste suivante", L"Playlist succ.", L"Lista siguiente",
					L"다음 목록으로", L"下一播放列表", L"القائمة التالية", L"Следующий список", L"Naechste Liste",
					L"Proxima lista", L"Volgende lijst", L"Nastepna lista", L"Sonraki liste"),
				em == 2,
				LL14(L"最後のあと次のプレイリストへ。最後のリストでは停止します", L"After the last track, go to the next playlist. Stop on the last playlist", L"Après la fin, liste suivante. Stop à la derniere", L"Dopo l'ultimo, playlist successiva. Stop sull'ultima", L"Tras el final, lista siguiente. Parar en la ultima", L"마지막 후 다음 목록. 마지막 목록에서는 정지", L"结束后进入下一列表。最后一个列表则停止", L"بعد النهاية القائمة التالية. توقف عند الأخيرة", L"После конца — следующий список. На последнем — стоп", L"Nach dem Ende naechste Liste. Letzte Liste stoppt", L"Apos o fim, proxima lista. Parar na ultima", L"Na het einde volgende lijst. Stoppen bij de laatste", L"Po koncu nastepna lista. Stop na ostatniej", L"Sondan sonra sonraki liste. Son listede dur"));
			endSub->AddCheck(ID_MP_MODE_END_CYCLE,
				LL14(L"全リストを循環", L"Cycle all lists", L"Boucler toutes", L"Cicla tutte", L"Ciclar todas",
					L"모든 목록 순환", L"循环全部列表", L"تدوير كل القوائم", L"Цикл всех списков", L"Alle Listen zyklisch",
					L"Ciclar todas", L"Alle lijsten cyclisch", L"Cykl wszystkich", L"Tüm listeleri dongule"),
				em == 3,
				LL14(L"最後のリストのあと、先頭のプレイリストから続けます", L"After the last playlist, continue from the first playlist", L"Après la derniere liste, reprendre à la premiere", L"Dopo l'ultima playlist, riprendi dalla prima", L"Tras la ultima lista, continuar desde la primera", L"마지막 목록 후 첫 목록부터 계속", L"最后一个列表后从第一个继续", L"بعد آخر قائمة تابع من الأولى", L"После последнего списка продолжить с первого", L"Nach der letzten Liste mit der ersten weiter", L"Apos a ultima lista, continuar da primeira", L"Na de laatste lijst verder vanaf de eerste", L"Po ostatniej liscie kontynuuj od pierwszej", L"Son listeden sonra ilk listeden devam"));
		}
	}
	const UINT cmd = menu.Track(screenPt, this);
	if (cmd == ID_MP_MODE_CONT) {
		if (m_renzoku.GetSafeHwnd()) { m_renzoku.SetCheck(cont ? BST_UNCHECKED : BST_CHECKED); OnRenzoku(); }
	} else if (cmd == ID_MP_MODE_LOOP) {
		if (m_loop.GetSafeHwnd()) { m_loop.SetCheck(loop ? BST_UNCHECKED : BST_CHECKED); OnLoop(); }
	} else if (cmd == ID_MP_MODE_RAND) {
		if (m_random.GetSafeHwnd()) { m_random.SetCheck(rnd ? BST_UNCHECKED : BST_CHECKED); OnRandom(); }
	} else if (cmd == ID_MP_MODE_XFADE) {
		if (m_xfade.GetSafeHwnd()) { m_xfade.SetCheck(xf ? BST_UNCHECKED : BST_CHECKED); OnPlayXfade(); }
	} else if (cmd == ID_MP_MODE_END_STOP || cmd == ID_MP_MODE_END_REPEAT
		|| cmd == ID_MP_MODE_END_NEXT || cmd == ID_MP_MODE_END_CYCLE) {
		int ns = 1;
		if (cmd == ID_MP_MODE_END_STOP) ns = 0;
		else if (cmd == ID_MP_MODE_END_REPEAT) ns = 1;
		else if (cmd == ID_MP_MODE_END_NEXT) ns = 2;
		else ns = 3;
		savedata.plEndMode = ns;
		if (m_endMode.GetSafeHwnd()) m_endMode.SetCurSel(ns);
		if (pl && ::IsWindow(pl->GetSafeHwnd()) && pl->m_endMode.GetSafeHwnd())
			pl->m_endMode.SetCurSel(ns);
		MpPersistSavedataQuick();
	}
}

void CMediaPlayerDlg::ShowMirrorExtrasMenu(CPoint screenPt)
{
	CCustomPopupMenu menu;
	menu.SetAeroMode(FALSE);
	menu.AddCheck(ID_MP_MIRROR_TOGGLE,
		LL14(L"ミラー出力を有効", L"Enable mirror output", L"Activer sortie miroir", L"Abilita uscita mirror", L"Activar salida espejo",
			L"미러 출력 사용", L"启用镜像输出", L"تفعيل خرج المرآة", L"Включить зеркальный выход", L"Spiegelausgabe aktivieren",
			L"Ativar saída espelho", L"Spiegelaudio inschakelen", L"Włącz wyjscie lustrzane", L"Ayna cikisi etkin"),
		savedata.mpMirrorOut != 0,
		LL14(L"別デバイスへのミラー音声出力を有効／無効にします", L"Enable/disable mirrored audio to another device", L"Activer/desactiver la sortie miroir", L"Abilita/disabilita l'uscita mirror", L"Activar/desactivar la salida espejo", L"다른 장치로의 미러 출력을 켜거나 끔", L"启用/禁用镜像到另一设备的音频输出", L"تفعيل/تعطيل خرج المرآة لجهاز آخر", L"Вкл/выкл зеркальный вывод на другое устройство", L"Spiegelausgabe auf anderes Gerat ein/aus", L"Ativar/desativar saída espelho para outro dispositivo", L"Spiegelaudio naar ander apparaat aan/uit", L"Włącz/wylacz wyjscie lustrzane na inne urządzenie", L"Baska cihaza ayna cikisini ac/kapat"));
	menu.AddCommand(ID_MP_MIRROR_OPEN,
		LL14(L"ミラー設定を開く…", L"Open mirror settings…", L"Ouvrir réglages miroir…", L"Apri impostazioni mirror…", L"Abrir ajustes espejo…",
			L"미러 설정 열기…", L"打开镜像设置…", L"فتح إعدادات المرآة…", L"Открыть настройки зеркала…", L"Spiegeleinstellungen öffnen…",
			L"Abrir config. espelho…", L"Spiegelinstellingen openen…", L"Otworz ustawienia lustra…", L"Ayna ayarlarıni ac…"),
			LL14(L"ミラー出力デバイスや遅延などの設定を開きます", L"Open mirror output device and latency settings", L"Ouvrir les réglages du miroir (périphérique/latence)", L"Apri impostazioni mirror (dispositivo/latenza)", L"Abrir ajustes de espejo (dispositivo/latencia)", L"미러 출력 장치·지연 설정을 엽니다", L"打开镜像输出设备与延迟设置", L"فتح إعدادات جهاز المرآة والتأخير", L"Открыть настройки зеркала (устройство/задержка)", L"Spiegeleinstellungen (Gerat/Latenz) öffnen", L"Abrir configurações do espelho (dispositivo/latencia)", L"Spiegelinstellingen (apparaat/latentie) openen", L"Otworz ustawienia lustra (urządzenie/opoznienie)", L"Ayna çıkış cihaz/gecikme ayarlarıni ac"));
	const UINT cmd = menu.Track(screenPt, this);
	if (cmd == ID_MP_MIRROR_TOGGLE) {
		savedata.mpMirrorOut = savedata.mpMirrorOut ? 0 : 1;
		MpPersistSavedataQuick();
		MpMirrorOnFormatReady();
	} else if (cmd == ID_MP_MIRROR_OPEN) {
		OnMpMirror();
	}
}

void CMediaPlayerDlg::ShowToolsExtrasMenu(CPoint screenPt)
{
	CCustomPopupMenu menu;
	menu.SetAeroMode(FALSE);
	MpLrcSliderCtx lrcCtx;
	lrcCtx.dlg = this;
	lrcCtx.lastMs = 0;
	lrcCtx.pendingMs = 0;

	{
		CCustomPopupMenu* sub = menu.AddSubMenu(
			LL14(L"パネル", L"Panel", L"Panneau", L"Pannello", L"Panel", L"패널", L"面板", L"لوحة", L"Панель", L"Panel", L"Painel", L"Paneel", L"Panel", L"Panel"),
			LL14(L"ツールパネル・底バーボタン・欠損整理", L"Tools panel, bottom-bar buttons, manage missing", L"Panneau outils, boutons bas, manquants", L"Pannello strumenti, pulsanti in basso, mancanti", L"Panel herramientas, botones abajo, faltantes", L"도구 패널·하단 버튼·결손 정리", L"工具面板、底栏按钮、整理缺失", L"لوحة الأدوات وأزرار الشريط وإدارة المفقود", L"Панель инструментов, кнопки снизу, отсутствующие", L"Werkzeugpanel, untere Tasten, Fehlende", L"Painel de ferramentas, botoes inferiores, ausentes", L"Gereedschapspaneel, onderste knoppen, ontbrekende", L"Panel narzedzi, dolne przyciski, brakujace", L"Arac paneli, alt düğmeler, eksikler"));
		if (sub) {
		sub->AddCheck(ID_MP_TOOLS_PANEL,
			LL14(L"並べ替え・フォルダ追加パネル", L"Sort / add-folder panel", L"Panneau tri / dossier", L"Pannello ordina / cartella", L"Panel ordenar / carpeta", L"정렬/폴더 추가 패널", L"排序/添加文件夹面板", L"لوحة الترتيب/المجلد", L"Панель сортировки/папки", L"Sortier-/Ordnerpanel", L"Painel ordenar/pasta", L"Sorteer-/mappaneel", L"Panel sortowania/folderu", L"Sirala/klasor paneli"),
			savedata.mpToolsOpen != 0,
			LL14(L"並べ替えやフォルダ追加などのツールパネルを開閉します", L"Show/hide the sort and add-folder tools panel", L"Afficher/masquer le panneau tri/dossier", L"Mostra/nascondi il pannello ordina/cartella", L"Mostrar/ocultar el panel ordenar/carpeta", L"정렬·폴더 추가 도구 패널을 여닫기", L"打开/关闭排序与添加文件夹工具面板", L"إظهار/إخفاء لوحة الترتيب وإضافة المجلد", L"Показать/скрыть панель сортировки/папки", L"Sortier-/Ordnerpanel ein-/ausblenden", L"Mostrar/ocultar o painel ordenar/pasta", L"Sorteer-/mappaneel tonen/verbergen", L"Pokaz/ukryj panel sortowania/folderu", L"Sirala/klasor arac panelini ac/kapat"));
		{
			CCustomPopupMenu* botSub = sub->AddSubMenu(
				LL14(L"底バーのツールボタン", L"Bottom bar tool buttons", L"Boutons outils bas", L"Pulsanti strumenti in basso", L"Botones de herramientas abajo",
					L"하단 도구 버튼", L"底栏工具按钮", L"أزرار أدوات الشريط السفلي", L"Кнопки панели снизу", L"Werkzeugtasten unten",
					L"Botoes de ferramentas embaixo", L"Werkknoppen onderaan", L"Przyciski narzedzi na dole", L"Alt cubuk arac düğmeleri"),
				LL14(L"左端の「短縮ボタン設定」と同じ表示切替です", L"Same show/hide list as the Shortcut buttons control at the left", L"La meme liste que le bouton Raccourcis à gauche", L"La stessa lista del pulsante Scorciatoie a sinistra", L"La misma lista que el boton Atajos a la izquierda",
					L"왼쪽 「단축 버튼 설정」과 같은 표시 전환", L"与左端「快捷按钮设置」相同的显示切换", L"نفس قائمة زر الاختصارات في اليسار", L"Тот же список, что у кнопки слева", L"Dieselbe Liste wie Kurzbefehle links",
					L"A mesma lista do botao Atalhos a esquerda", L"Dezelfde lijst als Snelknoppen links", L"Ta sama lista co Skroty po lewej", L"Soldaki Kisayol düğmeleri ile aynı liste"));
			if (botSub)
				AddBotVisChecks(botSub);
		}
		sub->AddCommand(ID_MP_MISS_MANAGE,
			LL14(L"欠損を整理…", L"Manage missing…", L"Gerer manquants…", L"Gestisci mancanti…", L"Gestionar faltantes…", L"결손 정리…", L"整理缺失…", L"إدارة المفقود…", L"Управление отсутствующими…", L"Fehlende verwalten…", L"Gerir ausentes…", L"Ontbrekende beheren…", L"Zarzadzaj brakujacymi…", L"Eksikleri yonnet…"),
			LL14(L"見つからないファイルを一覧し整理します", L"List and clean up missing files", L"Lister et nettoyer les fichiers manquants", L"Elenca e sistema i file mancanti", L"Listar y limpiar archivos faltantes", L"없는 파일을 목록으로 정리", L"列出并整理缺失文件", L"سرد وتنظيف الملفات المفقودة", L"Показать и упорядочить отсутствующие файлы", L"Fehlende Dateien auflisten und bereinigen", L"Listar e limpar arquivos ausentes", L"Ontbrekende bestanden tonen en opruimen", L"Wyswietl i uporzadkuj brakujace pliki", L"Eksik dosyaları listele ve duzenle"));
		}
	}
	menu.AddSeparator();
	{
		CCustomPopupMenu* sub = menu.AddSubMenu(
			LL14(L"ライブラリ", L"Library", L"Bibliotheque", L"Libreria", L"Biblioteca", L"라이브러리", L"媒体库", L"المكتبة", L"Библиотека", L"Bibliothek", L"Biblioteca", L"Bibliotheek", L"Biblioteka", L"Kitaplik"),
			LL14(L"スマートプレイリスト・フィルタ・重複・フォルダ同期", L"Smart playlists, filters, duplicates, folder sync", L"Playlists intelligentes, filtres, doublons, sync", L"Playlist smart, filtri, duplicati, sync cartella", L"Listas inteligentes, filtros, duplicados, sync", L"스마트 재생목록·필터·중복·폴더 동기화", L"智能播放列表、筛选、重复、文件夹同步", L"قوائم ذكية وتصفية ومكررات ومزامنة المجلد", L"Умные списки, фильтры, дубликаты, синхр. папок", L"Smart-Playlists, Filter, Duplikate, Ordner-Sync", L"Playlists inteligentes, filtros, duplicatas, sync", L"Slimme lijsten, filters, duplicaten, map-sync", L"Inteligentne listy, filtry, duplikaty, sync folderu", L"Akilli listeler, filtreler, yinelenenler, klasor senkron"));
		if (sub) {
		sub->AddCommand(ID_MP_SMART_EDIT,
			LL14(L"スマートプレイリスト…", L"Smart playlists…", L"Playlists intelligentes…", L"Playlist smart…", L"Listas inteligentes…", L"스마트 재생목록…", L"智能播放列表…", L"قوائم ذكية…", L"Умные списки…", L"Smart-Playlists…", L"Playlists inteligentes…", L"Slimme afspeellijsten…", L"Inteligentne listy…", L"Akilli listeler…"),
			LL14(L"条件付きスマートプレイリストを作成・編集します", L"Create or edit conditional smart playlists", L"Creer/éditer des playlists intelligentes", L"Crea/modifica playlist smart", L"Crear/editar listas inteligentes", L"조건 기반 스마트 재생목록 만들기/편집", L"创建或编辑条件智能播放列表", L"إنشاء/تحرير قوائم ذكية", L"Создать/править умные списки", L"Smart-Playlists erstellen/bearbeiten", L"Criar/editar playlists inteligentes", L"Slimme afspeellijsten maken/bewerken", L"Tworz/edytuj inteligentne listy", L"Kosullu akilli listeleri olustur/duzenle"));
		for (int si = 0; si < MpSmart_Count() && si < MP_SMART_MAX; ++si) {
			MpSmartRule r;
			if (!MpSmart_Get(si, r)) continue;
			sub->AddCheck(ID_MP_SMART_BASE + si, MpSmart_UiLabel(r), m_activeSmartId == si, LL14(L"このスマートプレイリストを適用／解除します", L"Apply or clear this smart playlist", L"Appliquer/effacer cette playlist intelligente", L"Applica/cancella questa playlist smart", L"Aplicar/quitar esta lista inteligente", L"이 스마트 재생목록을 적용/해제", L"应用或清除此智能播放列表", L"تطبيق/مسح هذه القائمة الذكية", L"Применить/сбросить этот умный список", L"Diese Smart-Playlist anwenden/entfernen", L"Aplicar/limpar esta playlist inteligente", L"Deze slimme afspeellijst toepassen/wissen", L"Zastosuj/wyczyść te inteligentna liste", L"Bu akilli listeyi uygula/temizle"));
		}
		sub->AddCommand(ID_MP_FILT_CLEAR,
			LL14(L"フィルタ解除", L"Clear filter", L"Effacer filtre", L"Cancella filtro", L"Borrar filtro", L"필터 해제", L"清除筛选", L"مسح التصفية", L"Сбросить фильтр", L"Filter aus", L"Limpar filtro", L"Filter wissen", L"Wyczyść filtr", L"Filtreyi temizle"),
			LL14(L"リストにかかっているフィルタをすべて解除します", L"Clear all active list filters", L"Effacer tous les filtres actifs", L"Cancella tutti i filtri attivi", L"Borrar todos los filtros activos", L"적용 중인 필터를 모두 해제", L"清除所有活动列表筛选", L"مسح كل عوامل التصفية النشطة", L"Сбросить все активные фильтры", L"Alle aktiven Filter entfernen", L"Limpar todos os filtros ativos", L"Alle actieve filters wissen", L"Wyczyść wszystkie aktywne filtry", L"Tüm etkin filtreleri temizle"));
		sub->AddCommand(ID_MP_DUPES,
			LL14(L"重複を検出…", L"Find duplicates…", L"Trouver doublons…", L"Trova duplicati…", L"Buscar duplicados…", L"중복 찾기…", L"查找重复…", L"البحث عن مكررات…", L"Найти дубликаты…", L"Duplikate finden…", L"Localizar duplicatas…", L"Duplicaten zoeken…", L"Znajdz duplikaty…", L"Yinelenenleri bul…"),
			LL14(L"ライブラリ内の重複曲を検出します", L"Find duplicate tracks in the library", L"Trouver les doublons dans la bibliotheque", L"Trova i duplicati nella libreria", L"Buscar duplicados en la biblioteca", L"라이브러리에서 중복 곡을 찾습니다", L"在媒体库中查找重复曲目", L"البحث عن مكررات في المكتبة", L"Найти дубликаты в библиотеке", L"Duplikate in der Bibliothek finden", L"Localizar duplicatas na biblioteca", L"Duplicaten in de bibliotheek zoeken", L"Znajdz duplikaty w bibliotece", L"Kitaplikta yinelenenleri bul"));
		sub->AddCommand(ID_MP_FOLDER_SYNC,
			LL14(L"フォルダ同期差分…", L"Folder sync diff…", L"Diff sync dossier…", L"Diff sync cartella…", L"Diff sync carpeta…", L"폴더 동기화 차이…", L"文件夹同步差异…", L"فرق مزامنة المجلد…", L"Разница синхр. папки…", L"Ordner-Sync-Diff…", L"Diff sync pasta…", L"Map-sync-diff…", L"Roznica sync folderu…", L"Klasör senkron fark…"),
			LL14(L"監視フォルダとリストの差分を確認・同期します", L"Review and sync differences vs watched folders", L"Verifier/synchroniser les differences des dossiers", L"Controlla/sincronizza le differenze delle cartelle", L"Revisar/sincronizar diferencias de carpetas", L"감시 폴더와 목록 차이를 확인하고 동기화", L"查看并同步监视文件夹与列表的差异", L"مراجعة ومزامنة فروق المجلدات", L"Проверить и синхронизировать различия папок", L"Differenzen zu Uberwachungsordnern prufen/synchronisieren", L"Revisar e sincronizar diferencas das pastas", L"Mapverschillen controleren/synchroniseren", L"Sprawdz i zsynchronizuj roznice folderow", L"Klasör farklarini incele ve senkronize et"));
		}
	}
	menu.AddSeparator();
	{
		CCustomPopupMenu* sub = menu.AddSubMenu(
			LL14(L"キュー", L"Queue", L"File", L"Coda", L"Cola", L"큐", L"队列", L"طابور", L"Очередь", L"Warteschlange", L"Fila", L"Wachtrij", L"Kolejka", L"Kuyruk"),
			LL14(L"Up Next の表示・追加・次に再生・クリア", L"Show, add, play next, and clear Up Next", L"Afficher, ajouter, lire ensuite, vider Up Next", L"Mostra, aggiungi, riproduci dopo, svuota Up Next", L"Mostrar, añadir, reproducir despues, vaciar Up Next", L"Up Next 표시·추가·다음 재생·비우기", L"显示、添加、下一首、清空 Up Next", L"عرض وإضافة وتشغيل تالي ومسح Up Next", L"Показать, добавить, играть следующим, очистить Up Next", L"Up Next anzeigen, hinzufügen, als Nachstes, leeren", L"Mostrar, adicionar, tocar a seguir, limpar Up Next", L"Up Next tonen, toevoegen, speel hierna, wissen", L"Pokaz, dodaj, odtwórz nastepnie, wyczyść Up Next", L"Up Next göster, ekle, sonraki oynat, temizle"));
		if (sub) {
		sub->AddCommand(ID_MP_QUEUE_SHOW,
			LL14(L"Up Next を表示…", L"Show Up Next…", L"Afficher Up Next…", L"Mostra Up Next…", L"Mostrar Up Next…", L"Up Next 표시…", L"显示 Up Next…", L"عرض Up Next…", L"Показать Up Next…", L"Up Next anzeigen…", L"Mostrar Up Next…", L"Up Next tonen…", L"Pokaż Up Next…", L"Up Next göster…"),
			LL14(L"Up Next（次に再生するキュー）を表示します", L"Show the Up Next playback queue", L"Afficher la file Up Next", L"Mostra la coda Up Next", L"Mostrar la cola Up Next", L"Up Next 재생 큐를 표시", L"显示 Up Next 播放队列", L"عرض طابور Up Next", L"Показать очередь Up Next", L"Up-Next-Warteschlange anzeigen", L"Mostrar a fila Up Next", L"Up Next-wachtrij tonen", L"Pokaż kolejke Up Next", L"Up Next kuyrugunu göster"));
		sub->AddCommand(ID_MP_QUEUE_ADD,
			LL14(L"Up Next に追加", L"Add to Up Next", L"Ajouter a Up Next", L"Aggiungi a Up Next", L"Añadir a Up Next", L"Up Next에 추가", L"加入 Up Next", L"إضافة إلى Up Next", L"В Up Next", L"Zu Up Next", L"Adicionar a Up Next", L"Toevoegen aan Up Next", L"Dodaj do Up Next", L"Up Next'e ekle"),
			LL14(L"選択曲を Up Next の末尾に追加します", L"Append the selection to the end of Up Next", L"Ajouter la sélection à la fin de Up Next", L"Aggiungi la selezione in coda a Up Next", L"Añadir la selección al final de Up Next", L"선택 곡을 Up Next 끝에 추가", L"将所选追加到 Up Next 末尾", L"إضافة التحديد إلى نهاية Up Next", L"Добавить выбор в конец Up Next", L"Auswahl ans Ende von Up Next anhangen", L"Acrescentar a selecao ao fim de Up Next", L"Selectie aan het einde van Up Next toevoegen", L"Dodaj wybor na koniec Up Next", L"Secimi Up Next sonuna ekle"));
		sub->AddCommand(ID_MP_QUEUE_PLAYNEXT,
			LL14(L"次に再生", L"Play Next", L"Lire ensuite", L"Riproduci dopo", L"Reproducir despues", L"다음에 재생", L"下一首播放", L"تشغيل التالي", L"Играть следующим", L"Als Nachstes", L"Tocar a seguir", L"Speel hierna", L"Odtwórz nastepnie", L"Sonraki oynat"),
			LL14(L"選択曲を次に再生する位置へ挿入します", L"Insert the selection to play next", L"Insérer la sélection pour lire ensuite", L"Inserisci la selezione da riprodurre dopo", L"Insertar la selección para reproducir despues", L"선택 곡을 다음에 재생되도록 삽입", L"将所选插入为下一首播放", L"إدراج التحديد للتشغيل التالي", L"Вставить выбор следующим", L"Auswahl als Nachstes einfugen", L"Inserir a selecao para tocar a seguir", L"Selectie als volgende invoegen", L"Wstaw wybor jako następny", L"Secimi sonraki olarak ekle"));
		sub->AddCommand(ID_MP_QUEUE_CLEAR,
			LL14(L"キューをクリア", L"Clear Queue", L"Vider la file", L"Svuota coda", L"Vaciar cola", L"큐 비우기", L"清空队列", L"مسح الطابور", L"Очистить очередь", L"Warteschlange leeren", L"Limpar fila", L"Wachtrij wissen", L"Wyczyść kolejke", L"Kuyrugu temizle"),
			LL14(L"Up Next キューを空にします", L"Clear the entire Up Next queue", L"Vider toute la file Up Next", L"Svuota tutta la coda Up Next", L"Vaciar toda la cola Up Next", L"Up Next 큐를 비웁니다", L"清空整个 Up Next 队列", L"مسح طابور Up Next بالكامل", L"Очистить всю очередь Up Next", L"Gesamte Up-Next-Warteschlange leeren", L"Limpar toda a fila Up Next", L"Hele Up Next-wachtrij wissen", L"Wyczyść cala kolejke Up Next", L"Tüm Up Next kuyrugunu temizle"));
		}
	}
	menu.AddSeparator();
	{
		CCustomPopupMenu* sub = menu.AddSubMenu(
			LL14(L"歌詞とタグ", L"Lyrics & tags", L"Paroles et tags", L"Testi e tag", L"Letra y etiquetas", L"가사와 태그", L"歌词与标签", L"كلمات ووسوم", L"Текст и теги", L"Text und Tags", L"Letra e tags", L"Songtekst en tags", L"Tekst i tagi", L"Sozler ve etiketler"),
			LL14(L"LRC 調整・保存・歌詞ウィンドウ・タグ・MusicBrainz", L"LRC adjust/save, lyrics window, tags, MusicBrainz", L"Réglage/sauver LRC, fenêtre paroles, tags, MusicBrainz", L"Regola/salva LRC, finestra testi, tag, MusicBrainz", L"Ajuste/guardar LRC, ventana letra, etiquetas, MusicBrainz", L"LRC 조정·저장·가사 창·태그·MusicBrainz", L"LRC 调整/保存、歌词窗口、标签、MusicBrainz", L"ضبط/حفظ LRC ونافذة الكلمات والوسوم وMusicBrainz", L"Настройка/сохранение LRC, окно текста, теги, MusicBrainz", L"LRC anpassen/speichern, Textfenster, Tags, MusicBrainz", L"Ajustar/salvar LRC, janela de letra, tags, MusicBrainz", L"LRC aanpassen/opslaan, songtekstvenster, tags, MusicBrainz", L"Dostroj/zapisz LRC, okno tekstu, tagi, MusicBrainz", L"LRC ayarla/kaydet, soz penceresi, etiketler, MusicBrainz"));
		if (sub) {
		sub->AddSlider(
			LL14(L"LRC オフセット (ms)", L"LRC offset (ms)", L"Décalage LRC (ms)", L"Offset LRC (ms)",
				L"Desfase LRC (ms)", L"LRC 오프셋 (ms)", L"LRC 偏移 (ms)", L"إزاحة LRC (ms)",
				L"Смещение LRC (ms)", L"LRC-Versatz (ms)", L"Offset LRC (ms)", L"LRC-offset (ms)",
				L"Przesuniecie LRC (ms)", L"LRC ofset (ms)"),
			-500, 500, 0, MpLrcOffsetSliderCb, &lrcCtx,
			LL14(L"歌詞タイミングを ms 単位でずらす（ドラッグ中に反映）", L"Shift lyric timing in ms (live)",
				L"Decaler le timing (ms, direct)", L"Sposta timing (ms, live)",
				L"Desplazar timing (ms, en vivo)", L"가사 타이밍 ms 이동 (즉시)", L"歌词时间偏移 ms（即时）",
				L"إزاحة توقيت الكلمات بالميلي ثانية (مباشر)", L"Сдвиг текста в мс (сразу)",
				L"Text-Timing in ms (live)", L"Deslocar timing em ms (ao vivo)",
				L"Teksttiming in ms (live)", L"Przesun timing w ms (na żywo)", L"Soz zamanini ms kaydir (anlik)"));
		{
			CCustomPopupMenu* lrcSub = sub->AddSubMenu(
				LL14(L"LRC 微調整", L"LRC fine adjust", L"Réglage fin LRC", L"Regolazione fine LRC",
					L"Ajuste fino LRC", L"LRC 미세 조정", L"LRC 微调", L"ضبط دقيق LRC",
					L"Тонкая настройка LRC", L"LRC Feineinstellung", L"Ajuste fino LRC", L"LRC fijnafstellen",
					L"Dostrojenie LRC", L"LRC ince ayar"),
					LL14(L"歌詞タイミングを ±10/50/100 ms 単位でずらします", L"Nudge lyric timing by ±10/50/100 ms", L"Decaler le timing par ±10/50/100 ms", L"Sposta il timing di ±10/50/100 ms", L"Desplazar el timing ±10/50/100 ms", L"가사 타이밍을 ±10/50/100 ms 단위로 이동", L"按 ±10/50/100 ms 微调歌词时间", L"إزاحة توقيت الكلمات بمقدار ±10/50/100 مللي ثانية", L"Сдвинуть тайминг текста на ±10/50/100 мс", L"Text-Timing um ±10/50/100 ms verschieben", L"Deslocar o timing da letra em ±10/50/100 ms", L"Teksttiming met ±10/50/100 ms verschuiven", L"Przesun timing tekstu o ±10/50/100 ms", L"Soz zamanlamasini ±10/50/100 ms kaydir"));
			if (lrcSub) {
				lrcSub->AddCommand(ID_MP_LRC_MINUS100, L"-100 ms");
				lrcSub->AddCommand(ID_MP_LRC_MINUS50, L"-50 ms");
				lrcSub->AddCommand(ID_MP_LRC_MINUS10, L"-10 ms");
				lrcSub->AddCommand(ID_MP_LRC_PLUS10, L"+10 ms");
				lrcSub->AddCommand(ID_MP_LRC_PLUS50, L"+50 ms");
				lrcSub->AddCommand(ID_MP_LRC_PLUS100, L"+100 ms");
			}
		}
		sub->AddCommand(ID_MP_LRC_SAVE,
			LL14(L"LRC を保存…", L"Save LRC…", L"Enregistrer LRC…", L"Salva LRC…", L"Guardar LRC…", L"LRC 저장…", L"保存 LRC…", L"حفظ LRC…", L"Сохранить LRC…", L"LRC speichern…", L"Salvar LRC…", L"LRC opslaan…", L"Zapisz LRC…", L"LRC kaydet…"),
			LL14(L"調整した歌詞タイミングを LRC ファイルに保存します", L"Save adjusted lyric timing to an LRC file", L"Enregistrer le timing ajuste dans un LRC", L"Salva il timing regolato in un file LRC", L"Guardar el timing ajustado en un LRC", L"조정한 가사 타이밍을 LRC로 저장", L"将调整后的歌词时间保存为 LRC", L"حفظ توقيت الكلمات المضبوط في ملف LRC", L"Сохранить скорректированный тайминг в LRC", L"Angepasstes Text-Timing als LRC speichern", L"Salvar o timing ajustado em um LRC", L"Aangepaste teksttiming als LRC opslaan", L"Zapisz skorygowany timing do LRC", L"Ayarlanan söz zamanlamasını LRC olarak kaydet"));
		sub->AddCheck(ID_MP_DESK_LRC,
			LL14(L"歌詞ウィンドウを表示", L"Show lyrics window", L"Afficher fenêtre paroles", L"Mostra finestra testi", L"Mostrar ventana de letra",
				L"가사 창 표시", L"显示歌词窗口", L"عرض نافذة الكلمات", L"Показать окно текста", L"Textfenster anzeigen",
				L"Mostrar janela de letra", L"Songtekstvenster tonen", L"Pokaż okno tekstu", L"Soz penceresini göster"),
			IsDesktopLyricsOpen(),
			LL14(L"常時最前面の歌詞ウィンドウを開閉します（不透明度などは右クリック）", L"Toggle the always-on-top lyrics window (RMB for opacity etc.)", L"Basculer la fenêtre de paroles au premier plan (clic droit pour opacité)", L"Attiva/disattiva la finestra testi in primo piano (tasto destro per opacita)", L"Alternar la ventana de letra siempre visible (clic der. para opacidad)", L"항상 위 가사 창을 여닫기(불투명도 등은 우클릭)", L"打开/关闭置顶歌词窗口（右键调不透明度等）", L"فتح/إغلاق نافذة كلمات أمامية (زر يمين للعتامة)", L"Открыть/закрыть окно текста поверх всех (ПКМ — непрозрачность)", L"Textfenster im Vordergrund ein/aus (RMB für Deckkraft)", L"Abrir/fechar janela de letra no topo (botao dir. para opacidade)", L"Songtekstvenster bovenop aan/uit (RMB voor dekking)", L"Otworz/zamknij okno tekstu na wierzchu (PPM: nieprzezroczystosc)", L"Her zaman ustte soz penceresini ac/kapat (opaklik için sağ tık)"));
		sub->AddCommand(ID_MP_TAG_EDIT,
			LL14(L"タグ編集 (F2)", L"Edit tags (F2)", L"Éditer tags (F2)", L"Modifica tag (F2)", L"Editar etiquetas (F2)", L"태그 편집 (F2)", L"编辑标签 (F2)", L"تحرير الوسوم (F2)", L"Правка тегов (F2)", L"Tags bearbeiten (F2)", L"Editar tags (F2)", L"Tags bewerken (F2)", L"Edytuj tagi (F2)", L"Etiket duzenle (F2)"),
			LL14(L"選択曲のタグを編集します（F2）", L"Edit tags for the selection (F2)", L"Éditer les tags de la sélection (F2)", L"Modifica i tag della selezione (F2)", L"Editar etiquetas de la selección (F2)", L"선택 곡의 태그를 편집(F2)", L"编辑所选曲目的标签（F2）", L"تحرير وسوم التحديد (F2)", L"Редактировать теги выбора (F2)", L"Tags der Auswahl bearbeiten (F2)", L"Editar tags da selecao (F2)", L"Tags van de selectie bewerken (F2)", L"Edytuj tagi wyboru (F2)", L"Secimin etiketlerini duzenle (F2)"));
		if (::IsWindow(m_list.GetSafeHwnd()) && m_list.GetSelectedCount() >= 2) {
			sub->AddCommand(ID_MP_TAG_BATCH,
				LL14(L"まとめて編集…", L"Batch edit...", L"Édition groupée...", L"Modifica in blocco...",
					L"Edición por lote...", L"일괄 편집...", L"批量编辑…", L"تحرير دفعي...",
					L"Пакетное правки...", L"Sammelbearbeitung...", L"Edição em lote...", L"Batch bewerken...",
					L"Edycja zbiorcza...", L"Toplu düzenleme..."),
				LL14(L"選択曲のファイル名・アーティスト・アルバムを連動テキストで一括書き換え", L"Rewrite filename, artist, and album for the selection as linked text",
					L"Reecrire nom, artiste et album de la sélection en texte lie", L"Riscrivi nome, artista e album della selezione come testo collegato",
					L"Reescribir nombre, artista y album de la selección como texto enlazado", L"선택 곡의 파일명·아티스트·앨범을 연동 텍스트로 한꺼번에 고칩니다",
					L"用联动文本一次改写所选的文件名、艺术家、专辑", L"إعادة كتابة الاسم والفنان والألبوم كنص مرتبط",
					L"Правка имени, исполнителя и альбома выбора связанным текстом", L"Dateiname, Artist und Album der Auswahl als gekoppelten Text ändern",
					L"Reescrever nome, artista e album da selecao como texto ligado", L"Bestandsnaam, artiest en album van de selectie als gekoppelde tekst",
					L"Zmien nazwe, artyste i album zaznaczenia jako powiazany tekst", L"Secimin ad, sanatci ve albumunu bagli metinle toplu duzenle"));
		}
		sub->AddCommand(ID_MP_MB_AUTOTAG,
			LL14(L"MusicBrainz 自動タグ…", L"MusicBrainz auto-tag…", L"Étiquetage auto MusicBrainz…", L"Tag automatici MusicBrainz…", L"Etiquetado auto MusicBrainz…", L"MusicBrainz 자동 태그…", L"MusicBrainz 自动标签…", L"وسم تلقائي MusicBrainz…", L"Автотеги MusicBrainz…", L"MusicBrainz Auto-Tag…", L"Tag automático MusicBrainz…", L"MusicBrainz auto-tag…", L"Auto-tagi MusicBrainz…", L"MusicBrainz otomatik etiket…"),
			LL14(L"MusicBrainz からタグ情報を自動取得します", L"Auto-fill tags from MusicBrainz", L"Remplir auto les tags via MusicBrainz", L"Compila auto i tag da MusicBrainz", L"Rellenar auto etiquetas desde MusicBrainz", L"MusicBrainz에서 태그 자동 가져오기", L"从 MusicBrainz 自动填充标签", L"ملء الوسوم تلقائياً من MusicBrainz", L"Автозаполнить теги из MusicBrainz", L"Tags automatisch von MusicBrainz holen", L"Preencher tags automaticamente pelo MusicBrainz", L"Tags automatisch van MusicBrainz invullen", L"Uzupelnij tagi automatycznie z MusicBrainz", L"MusicBrainz'den etiketleri otomatik doldur"));
		}
	}
	menu.AddSeparator();
	{
		CCustomPopupMenu* sub = menu.AddSubMenu(
			LL14(L"ラウドネス", L"Loudness", L"Loudness", L"Loudness", L"Loudness", L"라우드니스", L"响度", L"الجهارة", L"Громкость", L"Loudness", L"Loudness", L"Loudness", L"Głośność", L"Seslilik"),
			LL14(L"正規化プレビュー／計測・LUFS・A-B 書き出し・一括正規化", L"Normalize preview/scan, LUFS, A-B export, batch normalize", L"Apercu/mesure normalisation, LUFS, export A-B, lot", L"Anteprima/misura normalizza, LUFS, export A-B, batch", L"Vista previa/medida normalizar, LUFS, export A-B, lote", L"정규화 미리보기/측정·LUFS·A-B 내보내기·일괄", L"标准化预览/测量、LUFS、A-B 导出、批量标准化", L"معاينة/قياس التطبيع وLUFS وتصدير A-B والتطبيع الدفعي", L"Превью/замер нормализации, LUFS, экспорт A-B, пакет", L"Normalisierungsvorschau/-messung, LUFS, A-B-Export, Batch", L"Previa/medição normalizacao, LUFS, export A-B, lote", L"Normalisatie-voorbeeld/meten, LUFS, A-B-export, batch", L"Podglad/pomiar normalizacji, LUFS, eksport A-B, wsad", L"Normalizasyon onizleme/olcum, LUFS, A-B disa aktar, toplu"));
		if (sub) {
		sub->AddCommand(ID_MP_NORM_PREVIEW,
			LL14(L"正規化プレビュー…", L"Normalize preview…", L"Apercu normalisation…", L"Anteprima normalizza…", L"Vista previa normalizar…", L"정규화 미리보기…", L"标准化预览…", L"معاينة التطبيع…", L"Превью нормализации…", L"Normalisierungsvorschau…", L"Previa normalizacao…", L"Normalisatie-voorbeeld…", L"Podglad normalizacji…", L"Normalizasyon onizleme…"),
			LL14(L"正規化後の音量感をプレビューします", L"Preview how normalization will sound", L"Apercu du rendu après normalisation", L"Anteprima del suono dopo normalizzazione", L"Vista previa del sonido tras normalizar", L"정규화 후 음량을 미리 듣기", L"预览标准化后的音量效果", L"معاينة الصوت بعد التطبيع", L"Превью звучания после нормализации", L"Vorschau des normalisierten Klangs", L"Previa do som apos normalizacao", L"Voorbeeld van genormaliseerd geluid", L"Podglad brzmienia po normalizacji", L"Normalizasyon sonrasi sesi onizle"));
		sub->AddCommand(ID_MP_NORM_SCAN,
			LL14(L"計測して表示…", L"Measure & show…", L"Mesurer et afficher…", L"Misura e mostra…", L"Medir y mostrar…", L"측정하여 표시…", L"测量并显示…", L"قياس وعرض…", L"Измерить и показать…", L"Messen und anzeigen…", L"Medir e mostrar…", L"Meten en tonen…", L"Zmierz i pokaz…", L"Olç ve göster…"),
			LL14(L"選択曲のラウドネスを計測して表示します", L"Measure and display loudness for the selection", L"Mesurer et afficher le loudness de la sélection", L"Misura e mostra il loudness della selezione", L"Medir y mostrar el loudness de la selección", L"선택 곡의 라우드니스를 측정·표시", L"测量并显示所选的响度", L"قياس وعرض جهارة التحديد", L"Измерить и показать громкость выбора", L"Loudness der Auswahl messen und anzeigen", L"Medir e mostrar o loudness da selecao", L"Loudness van de selectie meten en tonen", L"Zmierz i pokaz głośność wyboru", L"Secimin seslilik olcumunu yap ve göster"));
		{
			int lufs = savedata.mpNormTargetLufs;
			if (lufs > -14) lufs = -14;
			if (lufs < -18) lufs = -18;
			sub->AddSlider(
				LL14(L"LUFS 目標", L"LUFS target", L"Cible LUFS", L"Target LUFS", L"Objetivo LUFS",
					L"LUFS 목표", L"LUFS 目标", L"هدف LUFS", L"Цель LUFS", L"LUFS-Ziel",
					L"Alvo LUFS", L"LUFS-doel", L"Cel LUFS", L"LUFS hedef"),
				-18, -14, lufs, MpLufsSliderCb, this,
				LL14(L"正規化ターゲット LUFS -18…-14（ドラッグ中に反映）", L"Normalize target LUFS -18…-14 (live)",
					L"Cible normalisation LUFS -18…-14 (direct)", L"Target normalizza LUFS -18…-14 (live)",
					L"Objetivo normalizar LUFS -18…-14 (en vivo)", L"정규화 목표 LUFS -18…-14 (즉시)", L"标准化目标 LUFS -18…-14（即时）",
					L"هدف التطبيع LUFS -18…-14 (مباشر)", L"Цель нормализации LUFS -18…-14 (сразу)",
					L"Normalisierungsziel LUFS -18…-14 (live)", L"Alvo de normalizacao LUFS -18…-14 (ao vivo)",
					L"Normalisatiedoel LUFS -18…-14 (live)", L"Cel normalizacji LUFS -18…-14 (na żywo)", L"Normalizasyon hedefi LUFS -18…-14 (anlik)"));
			sub->AddCommand(ID_MP_NORM_LUFS14, L"-14 LUFS", LL14(L"正規化ターゲットを -14 LUFS（やや大きめ）にします", L"Set normalize target to -14 LUFS (louder)", L"Cible de normalisation -14 LUFS (plus fort)", L"Target normalizzazione -14 LUFS (piu forte)", L"Objetivo de normalizacion -14 LUFS (mas alto)", L"정규화 목표를 -14 LUFS(조금 크게)", L"将标准化目标设为 -14 LUFS（偏响）", L"تعيين هدف التطبيع إلى -14 LUFS (أعلى)", L"Цель нормализации -14 LUFS (громче)", L"Normalisierungsziel -14 LUFS (lauter)", L"Definir alvo de normalizacao -14 LUFS (mais alto)", L"Normalisatiedoel -14 LUFS (luider)", L"Cel normalizacji -14 LUFS (glosniej)", L"Normalizasyon hedefi -14 LUFS (daha yuksek)"));
			sub->AddCommand(ID_MP_NORM_LUFS16, L"-16 LUFS", LL14(L"正規化ターゲットを -16 LUFS（標準）にします", L"Set normalize target to -16 LUFS (standard)", L"Cible de normalisation -16 LUFS (standard)", L"Target normalizzazione -16 LUFS (standard)", L"Objetivo de normalizacion -16 LUFS (estandar)", L"정규화 목표를 -16 LUFS(표준)", L"将标准化目标设为 -16 LUFS（标准）", L"تعيين هدف التطبيع إلى -16 LUFS (قياسي)", L"Цель нормализации -16 LUFS (стандарт)", L"Normalisierungsziel -16 LUFS (Standard)", L"Definir alvo de normalizacao -16 LUFS (padrao)", L"Normalisatiedoel -16 LUFS (standaard)", L"Cel normalizacji -16 LUFS (standard)", L"Normalizasyon hedefi -16 LUFS (standart)"));
			sub->AddCommand(ID_MP_NORM_LUFS18, L"-18 LUFS", LL14(L"正規化ターゲットを -18 LUFS（控えめ）にします", L"Set normalize target to -18 LUFS (quieter)", L"Cible de normalisation -18 LUFS (plus bas)", L"Target normalizzazione -18 LUFS (piu basso)", L"Objetivo de normalizacion -18 LUFS (mas bajo)", L"정규화 목표를 -18 LUFS(낮게)", L"将标准化目标设为 -18 LUFS（偏轻）", L"تعيين هدف التطبيع إلى -18 LUFS (أخفض)", L"Цель нормализации -18 LUFS (тише)", L"Normalisierungsziel -18 LUFS (leiser)", L"Definir alvo de normalizacao -18 LUFS (mais baixo)", L"Normalisatiedoel -18 LUFS (zachter)", L"Cel normalizacji -18 LUFS (ciszej)", L"Normalizasyon hedefi -18 LUFS (daha dusuk)"));
		}
		sub->AddCommand(ID_MP_EXPORT_AB_NOW,
			LL14(L"A-Bを今すぐWAVへ…", L"Export A-B to WAV now…", L"Exporter A-B en WAV…", L"Esporta A-B in WAV…", L"Exportar A-B a WAV…", L"A-B를 지금 WAV로…", L"立即将 A-B 导出为 WAV…", L"تصدير A-B إلى WAV الآن…", L"Экспорт A-B в WAV сейчас…", L"A-B jetzt als WAV…", L"Exportar A-B para WAV agora…", L"A-B nu naar WAV…", L"Eksportuj A-B do WAV teraz…", L"A-B simdi WAV…"),
			LL14(L"設定した A-B 区間を今すぐ WAV ファイルへ書き出します", L"Export the A-B range to a WAV file right now", L"Exporter la plage A-B en WAV maintenant", L"Esporta subito l'intervallo A-B in WAV", L"Exportar ya el rango A-B a WAV", L"설정한 A-B 구간을 지금 WAV로 내보내기", L"立即将 A-B 区间导出为 WAV", L"تصدير نطاق A-B إلى WAV الآن", L"Сразу экспортировать диапазон A-B в WAV", L"A-B-Bereich jetzt als WAV exportieren", L"Exportar agora o intervalo A-B para WAV", L"A-B-bereik nu naar WAV exporteren", L"Eksportuj teraz zakres A-B do WAV", L"A-B aralığıni simdi WAV olarak disa aktar"));
		sub->AddCommand(ID_MP_EXPORT_AB,
			LL14(L"A-Bを書き出し範囲に", L"Export A-B range", L"Exporter plage A-B", L"Esporta intervallo A-B", L"Exportar rango A-B", L"A-B를 내보내기 범위로", L"将 A-B 设为导出范围", L"تصدير نطاق A-B", L"Экспорт диапазона A-B", L"A-B-Bereich exportieren", L"Exportar faixa A-B", L"A-B-bereik exporteren", L"Eksport zakresu A-B", L"A-B aralığıni disa aktar"),
			LL14(L"A-B 区間を以降の書き出し範囲として設定します", L"Use the A-B range for the next export", L"Utiliser la plage A-B pour le prochain export", L"Usa l'intervallo A-B per il prossimo export", L"Usar el rango A-B para la proxima exportacion", L"A-B 구간을 다음 내보내기 범위로 설정", L"将 A-B 设为下次导出范围", L"استخدام نطاق A-B للتصدير التالي", L"Использовать A-B для следующего экспорта", L"A-B als nächsten Exportbereich setzen", L"Usar o intervalo A-B na proxima exportacao", L"A-B gebruiken voor de volgende export", L"Uzyj zakresu A-B do nastepnego eksportu", L"Sonraki disa aktarma için A-B kullan"));
		sub->AddCommand(ID_MP_AB_PACK,
			LL14(L"A-B/キューを一括書き出し…", L"Export A-B/cue pack…", L"Exporter pack A-B/cues…", L"Esporta pack A-B/cue…", L"Exportar pack A-B/cues…", L"A-B/큐 일괄 내보내기…", L"批量导出 A-B/标记…", L"تصدير حزمة A-B/cues…", L"Пакетный экспорт A-B/cue…", L"A-B/Cue-Paket export…", L"Exportar pacote A-B/cues…", L"A-B/cue-pakket…", L"Pakiet A-B/cue…", L"A-B/cue paketi…"),
			LL14(L"A-B 区間とキューをまとめて書き出します", L"Batch-export the A-B range and cue markers", L"Exporter en lot la plage A-B et les cues", L"Esporta in batch intervallo A-B e cue", L"Exportar por lotes el rango A-B y cues", L"A-B 구간과 큐를 일괄 내보내기", L"批量导出 A-B 区间与标记", L"تصدير نطاق A-B والإشارات دفعة واحدة", L"Пакетно экспортировать A-B и метки", L"A-B und Cues als Paket exportieren", L"Exportar em lote o intervalo A-B e cues", L"A-B en cues als pakket exporteren", L"Eksportuj pakietowo zakres A-B i cue", L"A-B ve cue'lari toplu disa aktar"));
		sub->AddCommand(ID_MP_NORM_BATCH,
			LL14(L"選択曲をLUFS正規化書き出し…", L"Batch normalize export (LUFS)…", L"Export normalise LUFS…", L"Esporta normalizzazione LUFS…", L"Exportar normalizar LUFS…", L"선택곡 LUFS 정규화…", L"批量 LUFS 标准化导出…", L"تصدير تطبيع LUFS…", L"Пакетная нормализация LUFS…", L"Batch-Normalisierung LUFS…", L"Exportar normalizacao LUFS…", L"Batch LUFS normaliseren…", L"Normalizacja LUFS…", L"LUFS toplu normalizasyon…"),
			LL14(L"選択曲を LUFS 正規化して一括書き出します", L"Batch-export the selection with LUFS normalization", L"Exporter la sélection normalisee en LUFS", L"Esporta la selezione normalizzata LUFS", L"Exportar la selección normalizada LUFS", L"선택 곡을 LUFS 정규화하여 일괄 내보내기", L"将所选按 LUFS 标准化后批量导出", L"تصدير التحديد بعد تطبيع LUFS", L"Пакетно экспортировать выбор с нормализацией LUFS", L"Auswahl mit LUFS-Normalisierung batch-exportieren", L"Exportar a selecao com normalizacao LUFS", L"Selectie batch-exporteren met LUFS-normalisatie", L"Eksportuj wybor z normalizacja LUFS", L"Secimi LUFS normalizasyonuyla toplu disa aktar"));
		}
	}
	menu.AddSeparator();
	{
		CCustomPopupMenu* sub = menu.AddSubMenu(
			LL14(L"再生", L"Playback", L"Lecture", L"Riproduzione", L"Reproducción", L"재생", L"播放", L"تشغيل", L"Воспроизведение", L"Wiedergabe", L"Reprodução", L"Afspelen", L"Odtwarzanie", L"Calma"),
			LL14(L"シーク／A-B・スナップショット・シーク拡張", L"Seek/A-B, snapshots, seek extras", L"Seek/A-B, instantanes, seek avance", L"Seek/A-B, istantanee, seek extra", L"Seek/A-B, instantaneas, seek extra", L"시크/A-B·스냅샷·시크 확장", L"定位/A-B、快照、定位扩展", L"تقديم/A-B واللقطات وتوسيع التقديم", L"Поиск/A-B, снимки, доп. поиск", L"Suche/A-B, Schnappschusse, Suche extra", L"Seek/A-B, instantaneos, seek extra", L"Zoek/A-B, momentopnamen, zoek extra", L"Seek/A-B, migawki, seek ekstra", L"Seek/A-B, anlik goruntuler, seek ekstra"));
		if (sub) {
		// 本体シークと同系統の値を og->m_time から取る（メニュー開時の (0) ズレ防止）
		if (og && ::IsWindow(og->GetSafeHwnd())) {
			MirrorSeekVol();
			const int mn = og->m_time.GetMinValue();
			int mx = og->m_time.GetMaxValue();
			if (mx <= mn) mx = mn + 1;
			if (mx > mn) {
				int selMn = 0, selMx = 0;
				og->m_time.GetSelection(selMn, selMx);
				const int pos = og->m_time.GetPos();
				sub->AddRangeSlider(
					LL14(L"シーク / ループ / A-B", L"Seek / loop / A-B", L"Seek / boucle / A-B", L"Cursore / loop / A-B",
						L"Seek / bucle / A-B", L"시크 / 루프 / A-B", L"定位 / 循环 / A-B", L"تقديم / حلقة / A-B",
						L"Поиск / цикл / A-B", L"Suche / Loop / A-B", L"Busca / loop / A-B", L"Zoek / lus / A-B",
						L"Seek / petla / A-B", L"Seek / dongu / A-B"),
					mn, mx, pos, selMn, selMx, m_abApos, m_abBpos,
					MpAbRangeCb, this,
					LL14(L"再生位置・ループ・A-B をメニュー上で調整", L"Adjust position, loop and A-B in the menu",
						L"Regler position, boucle et A-B dans le menu", L"Regola posizione, loop e A-B dal menu",
						L"Ajustar posicion, bucle y A-B en el menu", L"메뉴에서 위치/루프/A-B 조정", L"在菜单中调整位置、循环与 A-B",
						L"ضبط الموضع والحلقة و A-B من القائمة", L"Настройка позиции, цикла и A-B в меню",
						L"Position, Loop und A-B im Menü", L"Ajustar posição, loop e A-B no menu",
						L"Positie, lus en A-B in het menu", L"Pozycja, petla i A-B w menu", L"Menude konum, dongu ve A-B"),
					0x00E01001u);
				sub->AddSeparator();
			}
		} else if (m_seek.GetSafeHwnd()) {
			const int mn = m_seek.GetMinValue();
			const int mx = m_seek.GetMaxValue();
			if (mx > mn) {
				int selMn = 0, selMx = 0;
				m_seek.GetSelection(selMn, selMx);
				sub->AddRangeSlider(
					LL14(L"シーク / ループ / A-B", L"Seek / loop / A-B", L"Seek / boucle / A-B", L"Cursore / loop / A-B",
						L"Seek / bucle / A-B", L"시크 / 루프 / A-B", L"定位 / 循环 / A-B", L"تقديم / حلقة / A-B",
						L"Поиск / цикл / A-B", L"Suche / Loop / A-B", L"Busca / loop / A-B", L"Zoek / lus / A-B",
						L"Seek / petla / A-B", L"Seek / dongu / A-B"),
					mn, mx, m_seek.GetPos(), selMn, selMx, m_abApos, m_abBpos,
					MpAbRangeCb, this,
					LL14(L"再生位置・ループ・A-B をメニュー上で調整", L"Adjust position, loop and A-B in the menu",
						L"Regler position, boucle et A-B dans le menu", L"Regola posizione, loop e A-B dal menu",
						L"Ajustar posicion, bucle y A-B en el menu", L"메뉴에서 위치/루프/A-B 조정", L"在菜单中调整位置、循环与 A-B",
						L"ضبط الموضع والحلقة و A-B من القائمة", L"Настройка позиции, цикла и A-B в меню",
						L"Position, Loop und A-B im Menü", L"Ajustar posição, loop e A-B no menu",
						L"Positie, lus en A-B in het menu", L"Pozycja, petla i A-B w menu", L"Menude konum, dongu ve A-B"),
					0x00E01001u);
				sub->AddSeparator();
			}
		}
		sub->AddCommand(ID_MP_AB_SNAP_A,
			LL14(L"スナップショット A", L"Snapshot A", L"Instantane A", L"Istantanea A", L"Instantanea A", L"스냅샷 A", L"快照 A", L"لقطة A", L"Снимок A", L"Schnappschuss A", L"Instantaneo A", L"Momentopname A", L"Migawka A", L"Anlik goruntu A"),
			LL14(L"現在の EQ／エフェクト設定をスロット A に保存します", L"Save current EQ/effect settings to slot A", L"Enregistrer les réglages EQ/FX dans le slot A", L"Salva EQ/FX attuali nello slot A", L"Guardar EQ/FX actuales en la ranura A", L"현재 EQ/효과 설정을 슬롯 A에 저장", L"将当前 EQ/效果保存到插槽 A", L"حفظ إعدادات EQ/FX الحالية في الفتحة A", L"Сохранить текущие EQ/FX в слот A", L"Aktuelle EQ/FX-Einstellungen in Slot A speichern", L"Salvar EQ/FX atuais no slot A", L"Huidige EQ/FX-instellingen in slot A opslaan", L"Zapisz biezace EQ/FX w slocie A", L"Geçerli EQ/FX ayarlarıni A yuvasina kaydet"));
		sub->AddCommand(ID_MP_AB_SNAP_B,
			LL14(L"スナップショット B", L"Snapshot B", L"Instantane B", L"Istantanea B", L"Instantanea B", L"스냅샷 B", L"快照 B", L"لقطة B", L"Снимок B", L"Schnappschuss B", L"Instantaneo B", L"Momentopname B", L"Migawka B", L"Anlik goruntu B"),
			LL14(L"現在の EQ／エフェクト設定をスロット B に保存します", L"Save current EQ/effect settings to slot B", L"Enregistrer les réglages EQ/FX dans le slot B", L"Salva EQ/FX attuali nello slot B", L"Guardar EQ/FX actuales en la ranura B", L"현재 EQ/효과 설정을 슬롯 B에 저장", L"将当前 EQ/效果保存到插槽 B", L"حفظ إعدادات EQ/FX الحالية في الفتحة B", L"Сохранить текущие EQ/FX в слот B", L"Aktuelle EQ/FX-Einstellungen in Slot B speichern", L"Salvar EQ/FX atuais no slot B", L"Huidige EQ/FX-instellingen in slot B opslaan", L"Zapisz biezace EQ/FX w slocie B", L"Geçerli EQ/FX ayarlarıni B yuvasina kaydet"));
		sub->AddCommand(ID_MP_AB_APPLY_A,
			LL14(L"A を適用", L"Apply A", L"Appliquer A", L"Applica A", L"Aplicar A", L"A 적용", L"应用 A", L"تطبيق A", L"Применить A", L"A anwenden", L"Aplicar A", L"A toepassen", L"Zastosuj A", L"A uygula"),
			LL14(L"スロット A の設定を再生に適用します", L"Apply slot A settings to playback", L"Appliquer les réglages du slot A", L"Applica le impostazioni dello slot A", L"Aplicar la configuración de la ranura A", L"슬롯 A 설정을 재생에 적용", L"将插槽 A 设置应用到播放", L"تطبيق إعدادات الفتحة A", L"Применить настройки слота A", L"Einstellungen aus Slot A anwenden", L"Aplicar as configurações do slot A", L"Instellingen van slot A toepassen", L"Zastosuj ustawienia slotu A", L"A yuvasi ayarlarıni uygula"));
		sub->AddCommand(ID_MP_AB_APPLY_B,
			LL14(L"B を適用", L"Apply B", L"Appliquer B", L"Applica B", L"Aplicar B", L"B 적용", L"应用 B", L"تطبيق B", L"Применить B", L"B anwenden", L"Aplicar B", L"B toepassen", L"Zastosuj B", L"B uygula"),
			LL14(L"スロット B の設定を再生に適用します", L"Apply slot B settings to playback", L"Appliquer les réglages du slot B", L"Applica le impostazioni dello slot B", L"Aplicar la configuración de la ranura B", L"슬롯 B 설정을 재생에 적용", L"将插槽 B 设置应用到播放", L"تطبيق إعدادات الفتحة B", L"Применить настройки слота B", L"Einstellungen aus Slot B anwenden", L"Aplicar as configurações do slot B", L"Instellingen van slot B toepassen", L"Zastosuj ustawienia slotu B", L"B yuvasi ayarlarıni uygula"));
		sub->AddCommand(ID_MP_AB_TOGGLE,
			LL14(L"A/B 切替", L"Toggle A/B", L"Basculer A/B", L"Commuta A/B", L"Alternar A/B", L"A/B 전환", L"切换 A/B", L"تبديل A/B", L"Переключить A/B", L"A/B umschalten", L"Alternar A/B", L"A/B wisselen", L"Przelacz A/B", L"A/B degistir"),
			LL14(L"スロット A と B の設定を交互に切り替えます", L"Toggle between slot A and B settings", L"Basculer entre les slots A et B", L"Commuta tra gli slot A e B", L"Alternar entre las ranuras A y B", L"슬롯 A/B 설정을 번갈아 전환", L"在插槽 A 与 B 之间切换", L"التبديل بين الفتحات A و B", L"Переключить между слотами A и B", L"Zwischen Slot A und B umschalten", L"Alternar entre os slots A e B", L"Wisselen tussen slot A en B", L"Przelacz miedzy slotami A i B", L"A ve B yuvalari arasinda gec"));
		{
			CCustomPopupMenu* seekMore = sub->AddSubMenu(
				LL14(L"シーク拡張", L"Seek extras", L"Seek avance", L"Seek extra", L"Seek extra",
					L"시크 확장", L"定位扩展", L"تقديم إضافي", L"Доп. поиск", L"Suche extra",
					L"Seek extra", L"Zoek extra", L"Seek ekstra", L"Seek ekstra"),
				LL14(L"シークバー右クリックのロック／波形／キュー／練習など", L"Seek-bar RMB: lock / wave / cues / practice", L"Clic droit barre: verrou / onde / cues / pratique", L"RMB barra: blocco / onda / cue / pratica",
					L"Clic der. barra: bloqueo / onda / cues / practica", L"시크바 우클릭: 잠금/파형/큐/연습", L"定位条右键：锁定/波形/标记/练习", L"زر يمين الشريط: قفل/موجة/إشارات/تدريب",
					L"ПКМ полосы: блокировка / волна / метки / практика", L"RMB Suchleiste: Sperre / Welle / Cues / Ubung",
					L"Botao dir. barra: trava / onda / cues / pratica", L"RMB zoekbalk: slot / golf / cues / oefenen",
					L"PPM paska: blokada / fala / cue / cwiczenie", L"Seek sağ tık: kilit / dalga / cue / alistirma"));
			if (seekMore)
				AppendSeekExtrasToMenu(*seekMore, MP_SEEK_MENU_TOOLS_MORE);
		}
		}
	}
	menu.AddSeparator();
	{
		CCustomPopupMenu* sub = menu.AddSubMenu(
			LL14(L"スリープ", L"Sleep", L"Veille", L"Sospensione", L"Suspensión", L"슬립", L"睡眠", L"نوم", L"Сон", L"Schlaf", L"Sono", L"Slaap", L"Sen", L"Uyku"),
			LL14(L"スリープタイマーの設定と解除", L"Set and cancel the sleep timer", L"Regler et annuler la minuterie de veille", L"Imposta e annulla il timer sleep", L"Configurar y cancelar el temporizador de sueño", L"슬립 타이머 설정과 해제", L"设置与取消睡眠定时器", L"ضبط وإلغاء مؤقت النوم", L"Настроить и отменить таймер сна", L"Schlaf-Timer setzen und abschalten", L"Definir e cancelar o temporizador de sono", L"Slaaptimer instellen en uitzetten", L"Ustaw i wylacz timer snu", L"Uyku zamanlayicisini ayarla ve kapat"));
		if (sub) {
		{
			int sleepMin = savedata.mpSleepMin;
			if (sleepMin < 0) sleepMin = 0;
			if (sleepMin > 240) sleepMin = 240;
			sub->AddSlider(
				LL14(L"スリープ (分)", L"Sleep (min)", L"Veille (min)", L"Sospensione (min)", L"Suspensión (min)",
					L"슬립 (분)", L"睡眠 (分)", L"نوم (د)", L"Сон (мин)", L"Schlaf (Min)",
					L"Sono (min)", L"Slaap (min)", L"Sen (min)", L"Uyku (dk)"),
				0, 240, sleepMin, MpSleepSliderCb, this,
				LL14(L"0=解除 … 240分。ドラッグ中にタイマー反映", L"0=off … 240 min. Live timer while dragging",
					L"0=off … 240 min. Timer en direct", L"0=off … 240 min. Timer live",
					L"0=off … 240 min. Temporizador en vivo", L"0=해제 … 240분. 드래그 중 타이머 반영", L"0=关闭 … 240 分钟。拖动即时计时",
					L"0=إيقاف … 240 د. مؤقت مباشر", L"0=выкл … 240 мин. Таймер сразу",
					L"0=aus … 240 Min. Timer live", L"0=off … 240 min. Timer ao vivo",
					L"0=uit … 240 min. Timer live", L"0=wyl … 240 min. Timer na żywo", L"0=kapalı … 240 dk. Suruklerken anlik"));
			{
				wchar_t init[16];
				// 解除中は空欄（旧: 45 を仮表示 → SetWindowText/EN_CHANGE で 45 分スリープが武装する表記バグ）
				if (savedata.mpSleepMin > 0)
					_snwprintf_s(init, _TRUNCATE, L"%d", savedata.mpSleepMin);
				else
					init[0] = 0;
				sub->AddEdit(
					LL14(L"カスタム分 (1–240)", L"Custom min (1–240)", L"Min perso (1–240)", L"Min personalizzati (1–240)",
						L"Min personalizados (1–240)", L"사용자 분 (1–240)", L"自定义分钟 (1–240)", L"دقائق مخصصة (1–240)",
						L"Свои мин (1–240)", L"Eigene Min (1–240)", L"Min personalizados (1–240)", L"Aangepaste min (1–240)",
						L"Wlasne min (1–240)", L"Ozel dk (1–240)"),
					init, MpSleepEditCb, this,
					LL14(L"1–240分。入力中に反映（空は無視）", L"1–240 min. Applies while typing (empty ignored)",
						L"1–240 min. Applique en saisissant", L"1–240 min. Applica mentre digiti",
						L"1–240 min. Se aplica al escribir", L"1–240분. 입력 중 반영", L"1–240 分钟。输入即反映",
						L"1–240 د. يطبق أثناء الكتابة", L"1–240 мин. При вводе", L"1–240 Min. Beim Tippen",
						L"1–240 min. Ao digitar", L"1–240 min. Tijdens typen", L"1–240 min. Podczas wpisywania",
						L"1–240 dk. Yazarken uygula"));
				static const LPCTSTR kSleepLongNums[] = { L"75", L"90", L"120", L"180", L"240" };
				// 現在値がリスト外だと先頭が誤選択され、同じ値を選んでも選択イベントが飛ばず無反映になる
				static wchar_t s_sleepDash[] = L"—";
				LPCTSTR sleepLongItems[6];
				sleepLongItems[0] = s_sleepDash;
				for (int i = 0; i < 5; ++i)
					sleepLongItems[i + 1] = kSleepLongNums[i];
				int longSel = 0;
				for (int i = 0; i < 5; ++i) {
					if (_ttoi(kSleepLongNums[i]) == savedata.mpSleepMin) { longSel = i + 1; break; }
				}
				sub->AddCombo(
					LL14(L"長めプリセット", L"Long presets", L"Presets longs", L"Preset lunghi", L"Presets largos",
						L"긴 프리셋", L"较长预设", L"إعدادات طويلة", L"Длинные пресеты", L"Lange Vorgaben",
						L"Presets longos", L"Lange presets", L"Dlugie preset", L"Uzun onayar"),
					sleepLongItems, 6, longSel, MpSleepChoiceCb, this,
					LL14(L"61分超はここから。選択で即タイマー", L"Over 60 min from here. Applies on select",
						L"Au-dela de 60 min. Applique à la sélection", L"Oltre 60 min. Applica alla selezione",
						L"Mas de 60 min. Aplica al elegir", L"60분 초과는 여기. 선택 즉시", L"超过 60 分钟从这里。选择即应用",
						L"أكثر من 60 د. يطبق عند الاختيار", L"Больше 60 мин. При выборе", L"Über 60 Min. Bei Auswahl",
						L"Acima de 60 min. Ao selecionar", L"Boven 60 min. Bij selectie", L"Powyzej 60 min. Po wyborze",
						L"60 dk ustu. Secince uygula"));
			}
			sub->AddCommand(ID_MP_SLEEP_OFF,
				LL14(L"スリープ解除", L"Sleep off", L"Veille off", L"Sospensione off", L"Suspensión off",
					L"슬립 해제", L"关闭睡眠", L"إيقاف النوم", L"Сон выкл", L"Schlaf aus",
					L"Sono off", L"Slaap uit", L"Sen wyl", L"Uyku kapat"),
					LL14(L"スリープタイマーを解除して通常再生に戻します", L"Cancel the sleep timer and keep playing", L"Annuler la minuterie de veille", L"Annulla il timer sleep", L"Cancelar el temporizador de sueño", L"슬립 타이머를 해제합니다", L"取消睡眠定时器", L"إلغاء مؤقت النوم", L"Отменить таймер сна", L"Schlaf-Timer abschalten", L"Cancelar o temporizador de sono", L"Slaaptimer uitzetten", L"Wylacz timer snu", L"Uyku zamanlayicisini kapat"));
			sub->AddCommand(ID_MP_SLEEP_15,
				LL14(L"15 分", L"15 min", L"15 min", L"15 min", L"15 min", L"15분", L"15 分钟", L"15 د", L"15 мин", L"15 Min", L"15 min", L"15 min", L"15 min", L"15 dk"),
				LL14(L"15分後に再生を停止します", L"Stop playback after 15 minutes", L"Arrête la lecture après 15 min", L"Ferma la riproduzione dopo 15 min", L"Detiene la reproducción tras 15 min", L"15분 후 재생을 중지합니다", L"15 分钟后停止播放", L"يوقف التشغيل بعد 15 دقيقة", L"Остановить воспроизведение через 15 мин", L"Wiedergabe nach 15 Min stoppen", L"Para a reprodução após 15 min", L"Stopt afspelen na 15 min", L"Zatrzymaj odtwarzanie po 15 min", L"15 dk sonra çalmayi durdurur"));
			sub->AddCommand(ID_MP_SLEEP_30,
				LL14(L"30 分", L"30 min", L"30 min", L"30 min", L"30 min", L"30분", L"30 分钟", L"30 د", L"30 мин", L"30 Min", L"30 min", L"30 min", L"30 min", L"30 dk"),
				LL14(L"30分後に再生を停止します", L"Stop playback after 30 minutes", L"Arrête la lecture après 30 min", L"Ferma la riproduzione dopo 30 min", L"Detiene la reproducción tras 30 min", L"30분 후 재생을 중지합니다", L"30 分钟后停止播放", L"يوقف التشغيل بعد 30 دقيقة", L"Остановить воспроизведение через 30 мин", L"Wiedergabe nach 30 Min stoppen", L"Para a reprodução após 30 min", L"Stopt afspelen na 30 min", L"Zatrzymaj odtwarzanie po 30 min", L"30 dk sonra çalmayi durdurur"));
			sub->AddCommand(ID_MP_SLEEP_60,
				LL14(L"60 分", L"60 min", L"60 min", L"60 min", L"60 min", L"60분", L"60 分钟", L"60 د", L"60 мин", L"60 Min", L"60 min", L"60 min", L"60 min", L"60 dk"),
				LL14(L"60分後に再生を停止します", L"Stop playback after 60 minutes", L"Arrête la lecture après 60 min", L"Ferma la riproduzione dopo 60 min", L"Detiene la reproducción tras 60 min", L"60분 후 재생을 중지합니다", L"60 分钟后停止播放", L"يوقف التشغيل بعد 60 دقيقة", L"Остановить воспроизведение через 60 мин", L"Wiedergabe nach 60 Min stoppen", L"Para a reprodução após 60 min", L"Stopt afspelen na 60 min", L"Zatrzymaj odtwarzanie po 60 min", L"60 dk sonra çalmayi durdurur"));
		}
		}
	}
	menu.AddSeparator();
	{
		CCustomPopupMenu* sub = menu.AddSubMenu(
			LL14(L"アプリ", L"Apps", L"Applis", L"App", L"Apps", L"앱", L"应用", L"تطبيقات", L"Приложения", L"Apps", L"Apps", L"Apps", L"Aplikacje", L"Uygulamalar"),
			LL14(L"BPM・DJ・動画・キャプチャ・ミラー・各種ツール", L"BPM, DJ, video, capture, mirror, and other tools", L"BPM, DJ, video, capture, miroir et autres outils", L"BPM, DJ, video, cattura, mirror e altri strumenti", L"BPM, DJ, video, captura, espejo y otras herramientas", L"BPM·DJ·동영상·캡처·미러·기타 도구", L"BPM、DJ、视频、捕获、镜像及其他工具", L"BPM وDJ والفيديو والالتقاط والمرآة وأدوات أخرى", L"BPM, DJ, видео, захват, зеркало и другие инструменты", L"BPM, DJ, Video, Capture, Spiegel und weitere Tools", L"BPM, DJ, video, captura, espelho e outras ferramentas", L"BPM, DJ, video, capture, spiegel en andere tools", L"BPM, DJ, wideo, przechwytywanie, lustro i inne narzedzia", L"BPM, DJ, video, yakalama, ayna ve diger araclar"));
		if (sub) {
		{
			CString bpmItem;
			if (MpBpmIsMeasuring()) {
				bpmItem = LL14(L"BPM 計測中…（再クリックで確定）", L"Measuring BPM… (click again to finish)", L"Mesure BPM… (recliquer pour finir)", L"Misura BPM… (clic di nuovo)", L"Midiendo BPM… (clic otra vez)", L"BPM 측정 중… (다시 클릭으로 확정)", L"正在测 BPM…（再点确定）", L"قياس BPM… (انقر مجدداً)", L"Измерение BPM… (клик снова)", L"BPM messen… (nochmals klicken)", L"Medindo BPM… (clique de novo)", L"BPM meten… (opnieuw klikken)", L"Pomiar BPM… (klik ponownie)", L"BPM olculuyor… (bitirmek için tekrar)");
			}
			else if (savedata.mpDetectedBpm > 0) {
				if (savedata.mpDetectedMeterNum >= 2)
					bpmItem.Format(LL14(L"BPM 再計測（現在 %d・%d/%d）", L"Remeasure BPM (now %d · %d/%d)", L"Remesurer BPM (actuel %d · %d/%d)", L"Rimisura BPM (ora %d · %d/%d)", L"Volver a medir BPM (ahora %d · %d/%d)", L"BPM 재측정 (현재 %d·%d/%d)", L"重新测 BPM（当前 %d·%d/%d）", L"إعادة قياس BPM (الآن %d · %d/%d)", L"Перемерить BPM (сейчас %d · %d/%d)", L"BPM neu messen (jetzt %d · %d/%d)", L"Remedir BPM (agora %d · %d/%d)", L"BPM opnieuw (nu %d · %d/%d)", L"Ponownie BPM (teraz %d · %d/%d)", L"BPM yeniden olc (simdi %d · %d/%d)"),
						savedata.mpDetectedBpm, savedata.mpDetectedMeterNum, savedata.mpDetectedMeterDen > 0 ? savedata.mpDetectedMeterDen : 4);
				else
					bpmItem.Format(LL14(L"BPM 再計測（現在 %d）", L"Remeasure BPM (now %d)", L"Remesurer BPM (actuel %d)", L"Rimisura BPM (ora %d)", L"Volver a medir BPM (ahora %d)", L"BPM 재측정 (현재 %d)", L"重新测 BPM（当前 %d）", L"إعادة قياس BPM (الآن %d)", L"Перемерить BPM (сейчас %d)", L"BPM neu messen (jetzt %d)", L"Remedir BPM (agora %d)", L"BPM opnieuw (nu %d)", L"Ponownie BPM (teraz %d)", L"BPM yeniden olc (simdi %d)"),
						savedata.mpDetectedBpm);
			}
			else {
				bpmItem = LL14(L"BPM 計測開始（再生/PC音で数秒→再クリック）", L"Start BPM measure (play/PC audio a few sec → click again)", L"Demarrer BPM (lecture/PC quelques sec → recliquer)", L"Avvia BPM (riproduci/PC pochi sec → clic)", L"Iniciar BPM (reproducción/PC unos seg → clic)", L"BPM 측정 시작 (재생/PC 소리 수초→다시 클릭)", L"开始测 BPM（播放/PC声数秒→再点）", L"بدء قياس BPM (تشغيل/صوت الجهاز ثم انقر)", L"Начать BPM (воспроизведение/ПК сек → клик)", L"BPM starten (Wiedergabe/PC einige Sek → Klick)", L"Iniciar BPM (reprodução/PC alguns seg → clique)", L"Start BPM (afspelen/pc enkele sec → klik)", L"Start BPM (odtwarzanie/PC kilka sek → klik)", L"BPM başlat (cal/PC birkac sn → tekrar)");
			}
			sub->AddCheck(ID_MP_BPM_DETECT, bpmItem, MpBpmIsMeasuring(), LL14(L"アタックと拍子を多段計測します（再クリックで確定）", L"Multipass onset/meter measure (click again to confirm)", L"Mesure multipasse attaque/mesure (recliquer)", L"Misura multipass attacco/metro (clic di nuovo)", L"Medición multipase ataque/compas (clic otra vez)", L"어택·박자 다단 측정(다시 클릭으로 확정)", L"多段起音/拍号测量（再点确认）", L"قياس هجوم/ميزان متعدد (انقر مجدداً)", L"Многопроходная атака/размер (клик снова)", L"Mehrfach Anschlag/Taktart messen (nochmals klicken)", L"Medição multipasse ataque/compasso (clique de novo)", L"Multipass aanslag/maatsoort (opnieuw klikken)", L"Wieloprzebiegowy atak/metrum (klik ponownie)", L"Cok gecisli atak/olcu olcumu (tekrar tikla)"));
			if (!MpBpmIsMeasuring() && (savedata.mpDetectedBpm > 0 || savedata.mpBpmCand[0] > 0)) {
				MpBpmEnsureCandList();
				CCustomPopupMenu* candSub = NULL;
				for (int ci = 0; ci < 3; ++ci) {
					const int cb = savedata.mpBpmCand[ci];
					if (cb <= 0) continue;
					if (!candSub) {
						candSub = sub->AddSubMenu(
							LL14(L"BPM 候補", L"BPM candidates", L"Candidats BPM", L"Candidati BPM",
								L"Candidatos BPM", L"BPM 후보", L"BPM 候选", L"مرشحو BPM",
								L"Кандидаты BPM", L"BPM-Kandidaten", L"Candidatos BPM", L"BPM-kandidaten",
								L"Kandydaci BPM", L"BPM adaylari"),
								LL14(L"計測で得た BPM 候補から採用値を選びます", L"Pick the adopted BPM from measured candidates", L"Choisir le BPM retenu parmi les candidats", L"Scegli il BPM adottato tra i candidati", L"Elegir el BPM adoptado entre candidatos", L"측정된 BPM 후보에서 채택값을 선택", L"从测得的 BPM 候选中选择采用值", L"اختيار BPM المعتمد من المرشحين", L"Выбрать принятый BPM из кандидатов", L"Erkanntes BPM aus Kandidaten wählen", L"Escolher o BPM adotado entre candidatos", L"Gekozen BPM uit kandidaten kiezen", L"Wybierz przyjete BPM sposrod kandydatow", L"Olcum adaylarindan BPM degerini seç"));
						if (!candSub) break;
					}
					CString candItem;
					candItem.Format(L"%d", cb);
					const UINT id = (ci == 0) ? ID_MP_BPM_CAND1 : (ci == 1) ? ID_MP_BPM_CAND2 : ID_MP_BPM_CAND3;
					candSub->AddCheck(id, candItem, savedata.mpDetectedBpm == cb);
				}
			}
		}
		sub->AddCommand(ID_MP_DJPAD,
			LL14(L"DJ パッド", L"DJ Pad", L"Pad DJ", L"Pad DJ", L"Pad DJ", L"DJ 패드", L"DJ 垫", L"لوحة DJ", L"DJ-панель", L"DJ-Pad", L"Pad DJ", L"DJ-pad", L"Pad DJ", L"DJ paneli"),
			LL14(L"DJ パッド（ホットキュー／エフェクト）を開きます", L"Open the DJ pad (hotcues/effects)", L"Ouvrir le pad DJ (hotcues/effets)", L"Apri il pad DJ (hotcue/effetti)", L"Abrir el pad DJ (hotcues/efectos)", L"DJ 패드(핫큐/이펙트)를 엽니다", L"打开 DJ 垫（热键标记/效果）", L"فتح لوحة DJ (إشارات/تأثيرات)", L"Открыть DJ-панель (hotcue/эффекты)", L"DJ-Pad (Hotcues/Effekte) öffnen", L"Abrir o pad DJ (hotcues/efeitos)", L"DJ-pad (hotcues/effecten) openen", L"Otworz pad DJ (hotcue/efekty)", L"DJ panelini ac (hotcue/efekt)"));
		sub->AddCommand(ID_MP_VIDEO_EXTRACT,
			LL14(L"動画→音声抽出…", L"Extract audio from video…", L"Extraire audio de la video…", L"Estrai audio dal video…", L"Extraer audio del video…", L"동영상→오디오 추출…", L"从视频提取音频…", L"استخراج صوت من الفيديو…", L"Извлечь аудио из видео…", L"Audio aus Video…", L"Extrair audio do video…", L"Audio uit video…", L"Wyodrebnij audio z wideo…", L"Videodan ses cikar…"),
			LL14(L"動画ファイルから音声だけを抽出します", L"Extract audio only from a video file", L"Extraire uniquement l'audio d'une video", L"Estrai solo l'audio da un video", L"Extraer solo el audio de un video", L"동영상에서 오디오만 추출", L"仅从视频文件提取音频", L"استخراج الصوت فقط من فيديو", L"Извлечь только аудио из видео", L"Nur Audio aus einer Videodatei extrahieren", L"Extrair apenas o audio de um video", L"Alleen audio uit een videobestand halen", L"Wyodrebnij tylko audio z wideo", L"Videodan yalnizca sesi cikar"));
		sub->AddCommand(ID_MP_VIDEO_REPLACE,
			LL14(L"動画の音声を差し替え…", L"Replace video audio…", L"Remplacer audio video…", L"Sostituisci audio video…", L"Reemplazar audio video…", L"동영상 오디오 교체…", L"替换视频音频…", L"استبدال صوت الفيديو…", L"Заменить звук видео…", L"Video-Audio ersetzen…", L"Substituir audio do video…", L"Video-audio vervangen…", L"Zastap audio wideo…", L"Video sesini degistir…"),
			LL14(L"動画ファイルの音声トラックを WAV で差し替えます", L"Replace the video file audio track with a WAV", L"Remplacer la piste audio video par un WAV", L"Sostituisci la traccia audio del video con WAV", L"Reemplazar la pista de audio del video con WAV",
				L"동영상 오디오 트랙을 WAV로 교체", L"用 WAV 替换视频音轨", L"استبدال مسار صوت الفيديو بـ WAV", L"Заменить звуковую дорожку видео на WAV", L"Video-Tonspur durch WAV ersetzen",
				L"Substituir a faixa de audio do video por WAV", L"Vervang de video-audiotrack door WAV", L"Zastap sciezke audio wideo plikiem WAV", L"Video ses izini WAV ile degistir"));
		{
			CCustomPopupMenu* gcp = sub->AddSubMenu(
				LL14(L"ゲーム録画プリセット", L"Game capture preset", L"Preset capture jeu", L"Preset cattura gioco", L"Preset captura juego",
					L"게임 캡처 프리셋", L"游戏录制预设", L"إعداد التقاط اللعبة", L"Пресет записи игры", L"Game-Capture-Preset",
					L"Preset captura jogo", L"Game-capturepreset", L"Preset nagrywania gry", L"Oyun kayıt on ayari"),
				LL14(L"画質を選んで画面キャプチャを開きます（1080p60推奨）", L"Pick quality and open screen capture (1080p60 recommended)", L"Choisir la qualité et ouvrir la capture (1080p60 recommande)", L"Scegli qualita e apri cattura (1080p60 consigliato)", L"Elija calidad y abra captura (1080p60 recomendado)",
					L"화질을 고르고 화면 캡처를 엽니다(1080p60 권장)", L"选择画质并打开画面捕获（推荐1080p60）", L"اختر الجودة وافتح الالتقاط (يُفضل 1080p60)", L"Выберите качество и откройте захват (рекомендуется 1080p60)", L"Qualität wählen und Capture öffnen (1080p60 empfohlen)",
					L"Escolha qualidade e abra a captura (1080p60 recomendado)", L"Kies kwaliteit en open capture (1080p60 aanbevolen)", L"Wybierz jakosc i otworz przechwytywanie (zalecane 1080p60)", L"Kalite seçip ekran yakalamayi ac (onerilen 1080p60)"));
			if (gcp) {
				gcp->AddCommand(ID_MP_GCP_720_60,
					LL14(L"720p / 60fps（軽量）", L"720p / 60fps (light)", L"720p / 60fps (leger)", L"720p / 60fps (leggero)", L"720p / 60fps (ligero)",
						L"720p / 60fps (가벼움)", L"720p / 60fps（轻量）", L"720p / 60fps (خفيف)", L"720p / 60fps (лёгкий)", L"720p / 60fps (leicht)",
						L"720p / 60fps (leve)", L"720p / 60fps (licht)", L"720p / 60fps (lekki)", L"720p / 60fps (hafif)"),
					LL14(L"負荷を抑えたゲーム録画。まずはこれで試せます。", L"Lower-load game capture. Good starting point.", L"Capture jeu legere. Bon point de depart.", L"Cattura gioco leggera. Buon inizio.", L"Captura ligera. Buen punto de partida.",
						L"부하를 낮춘 게임 녹화. 먼저 이것부터.", L"低负载游戏录制。可先试这个。", L"تسجيل لعبة خفيف. نقطة بداية جيدة.", L"Лёгкая запись игры. Хороший старт.", L"Leichte Game-Aufnahme. Guter Start.",
						L"Captura leve. Bom ponto de partida.", L"Lichte game-opname. Goed startpunt.", L"Lekkie nagrywanie gry. Dobry start.", L"Hafif oyun kaydi. Iyi baslangic."));
				gcp->AddCommand(ID_MP_GCP_1080_60,
					LL14(L"1080p / 60fps（推奨・高品位）", L"1080p / 60fps (recommended)", L"1080p / 60fps (recommande)", L"1080p / 60fps (consigliato)", L"1080p / 60fps (recomendado)",
						L"1080p / 60fps (권장·고화질)", L"1080p / 60fps（推荐·高画质）", L"1080p / 60fps (موصى به)", L"1080p / 60fps (рекомендуется)", L"1080p / 60fps (empfohlen)",
						L"1080p / 60fps (recomendado)", L"1080p / 60fps (aanbevolen)", L"1080p / 60fps (zalecane)", L"1080p / 60fps (onerilen)"),
					LL14(L"フルHD・60fps・高ビットレート。多くのゲーム向けの標準高品位。", L"Full HD 60fps high bitrate. Standard high quality for most games.", L"Plein HD 60fps debit eleve. Qualité standard pour la plupart des jeux.", L"Full HD 60fps bitrate alto. Qualita standard per molti giochi.", L"Full HD 60fps alto bitrate. Calidad estandar para la mayoria.",
						L"풀HD 60fps 고비트레이트. 대부분 게임에 맞는 표준 고화질.", L"全高清60fps高码率。多数游戏的标准高画质。", L"Full HD 60 إطار بمعدل بت عالٍ. جودة قياسية لمعظم الألعاب.", L"Full HD 60fps высокий битрейт. Стандарт для большинства игр.", L"Full HD 60fps hohe Bitrate. Standard-Qualität für die meisten Spiele.",
						L"Full HD 60fps alto bitrate. Qualidade padrao para a maioria.", L"Full HD 60fps hoge bitrate. Standaardkwaliteit voor de meeste games.", L"Full HD 60fps wysoki bitrate. Standard dla wiekszosci gier.", L"Full HD 60fps yuksek bitrate. Cogu oyun için standart kalite."));
				gcp->AddCommand(ID_MP_GCP_1080_120,
					LL14(L"1080p / 120fps（滑らか・高負荷）", L"1080p / 120fps (smooth·heavy)", L"1080p / 120fps (fluide·lourd)", L"1080p / 120fps (fluido·pesante)", L"1080p / 120fps (suave·pesado)",
						L"1080p / 120fps (부드러움·고부하)", L"1080p / 120fps（流畅·高负载）", L"1080p / 120fps (سلس·ثقيل)", L"1080p / 120fps (плавно·тяжело)", L"1080p / 120fps (flüssig·schwer)",
						L"1080p / 120fps (suave·pesado)", L"1080p / 120fps (soepel·zwaar)", L"1080p / 120fps (plynnie·ciezkie)", L"1080p / 120fps (akici·agir)"),
					LL14(L"高リフレッシュ向け。PC性能が必要です。", L"For high-refresh games. Needs a strong PC.", L"Pour écrans haute frequence. PC puissant requis.", L"Per alti Hz. Serve un PC potente.", L"Para alto refresco. Requiere PC potente.",
						L"고주사율용. 강한 PC 필요.", L"适合高刷新。需要较强电脑。", L"لشاشات عالية التردد. يحتاج جهاز قوي.", L"Для высокого Гц. Нужен мощный ПК.", L"Für hohe Hz. Starker PC nötig.",
						L"Para alto refresh. Precisa de PC forte.", L"Voor hoge Hz. Sterke PC nodig.", L"Dla wysokiego Hz. Potrzebny mocny PC.", L"Yuksek Hz icin. Guclu PC gerekir."));
				gcp->AddCommand(ID_MP_GCP_4K_60,
					LL14(L"4K / 60fps（最高画質）", L"4K / 60fps (max quality)", L"4K / 60fps (qualité max)", L"4K / 60fps (qualita max)", L"4K / 60fps (max calidad)",
						L"4K / 60fps (최고화질)", L"4K / 60fps（最高画质）", L"4K / 60fps (أقصى جودة)", L"4K / 60fps (макс. качество)", L"4K / 60fps (max. Qualität)",
						L"4K / 60fps (qualidade max)", L"4K / 60fps (max kwaliteit)", L"4K / 60fps (max jakosc)", L"4K / 60fps (en yuksek kalite)"),
					LL14(L"3840×2160。容量と負荷が最大。強力なGPU向け。", L"3840×2160. Largest size/load. For strong GPUs.", L"3840×2160. Taille/charge max. GPU puissant.", L"3840×2160. Dimensione/carico max. GPU potente.", L"3840×2160. Tamano/carga max. GPU potente.",
						L"3840×2160. 용량·부하 최대. 강한 GPU용.", L"3840×2160。体积与负载最大。需强GPU。", L"3840×2160. أكبر حجم/حمل. لوحدة GPU قوية.", L"3840×2160. Макс. размер/нагрузка. Для мощных GPU.", L"3840×2160. Max. Größe/Last. Für starke GPUs.",
						L"3840×2160. Tamanho/carga max. Para GPU forte.", L"3840×2160. Max. formaat/belasting. Voor sterke GPU.", L"3840×2160. Max. rozmiar/obciazenie. Dla mocnego GPU.", L"3840×2160. En buyuk boyut/yuk. Guclu GPU icin."));
				gcp->AddSeparator();
				gcp->AddCommand(ID_MP_GCP_PLUS_WAV,
					LL14(L"1080p60 + 高音質WAV録音も開く", L"1080p60 + open HQ WAV recorder", L"1080p60 + ouvrir enregistreur WAV HQ", L"1080p60 + apri registratore WAV HQ", L"1080p60 + abrir grabador WAV HQ",
						L"1080p60 + 고음질 WAV 녹음도 열기", L"1080p60 + 同时打开高音质WAV录音", L"1080p60 + فتح مسجل WAV عالي الجودة", L"1080p60 + открыть WAV-запись HQ", L"1080p60 + WAV-Rekorder HQ öffnen",
						L"1080p60 + abrir gravador WAV HQ", L"1080p60 + WAV-recorder HQ openen", L"1080p60 + otworz rejestrator WAV HQ", L"1080p60 + yuksek kaliteli WAV ac"),
					LL14(L"画面キャプチャに加え、システム音を別途WAVで残します。", L"Screen capture plus a separate WAV of system audio.", L"Capture écran plus WAV separe du son système.", L"Cattura piu WAV separato dell'audio di sistema.", L"Captura mas WAV aparte del audio del sistema.",
						L"화면 캡처와 함께 시스템 음을 별도 WAV로 남김.", L"画面捕获并另存系统声为WAV。", L"التقاط الشاشة مع WAV منفصل لصوت النظام.", L"Захват экрана плюс отдельный WAV системного звука.", L"Bildschirmaufnahme plus separates System-WAV.",
						L"Captura mais WAV separado do audio do sistema.", L"Schermopname plus apart systeemaudio-WAV.", L"Nagranie ekranu plus osobny WAV dzwieku systemu.", L"Ekran yakalama artı ayri sistem sesi WAV."));
			}
		}
		sub->AddCommand(ID_MP_MIRROR,
			LL14(L"ミラー出力…", L"Mirror output…", L"Sortie miroir…", L"Uscita mirror…", L"Salida espejo…", L"미러 출력…", L"镜像输出…", L"خرج مرآة…", L"Зеркальный выход…", L"Spiegelausgabe…", L"Saída espelho…", L"Spiegelaudio…", L"Wyjscie lustrzane…", L"Ayna cikis…"),
			LL14(L"ミラー出力の設定ダイアログを開きます", L"Open the mirror-output settings dialog", L"Ouvrir la boite de sortie miroir", L"Apri la finestra di uscita mirror", L"Abrir el dialogo de salida espejo", L"미러 출력 설정 대화상자를 엽니다", L"打开镜像输出设置对话框", L"فتح مربع حوار خرج المرآة", L"Открыть диалог зеркального выхода", L"Dialog der Spiegelausgabe öffnen", L"Abrir o dialogo de saída espelho", L"Dialoog van spiegelaudio openen", L"Otworz okno wyjscia lustrzanego", L"Ayna çıkış ayar penceresini ac"));
		sub->AddSeparator();
		sub->AddCommand(ID_MP_SOUNDMETER,
			LL14(L"騒音計…", L"Sound meter…", L"Sonomètre…", L"Fonometro…", L"Medidor de sonido…",
				L"소음계…", L"声级计…", L"مقياس الصوت…", L"Шумомер…", L"Schallpegelmesser…",
				L"Medidor de som…", L"Geluidsmeter…", L"Miernik dźwięku…", L"Ses ölçer…"),
			LL14(L"マイクの相対 dBFS を表示します（校正 SPL ではありません）", L"Shows relative mic dBFS (not calibrated SPL)", L"Affiche le dBFS micro relatif (pas SPL calibré)", L"Mostra dBFS micro relativo (non SPL calibrato)", L"Muestra dBFS de mic relativo (no SPL calibrado)",
				L"마이크 상대 dBFS 표시(교정 SPL 아님)", L"显示麦克风相对 dBFS（非校准 SPL）", L"يعرض dBFS نسبي للميكروفون (ليس SPL معايرًا)", L"Показывает относительный dBFS микрофона (не калибр. SPL)", L"Zeigt relativen Mikrofon-dBFS (kein kalibrierter SPL)",
				L"Mostra dBFS relativo do micro (não SPL calibrado)", L"Toont relatief micro-dBFS (geen gekalibreerde SPL)", L"Pokazuje względne dBFS mikrofonu (nie skalibrowany SPL)", L"Mikrofon göreli dBFS gösterir (kalibre SPL değil)"));
		sub->AddCommand(ID_MP_DIGITIZE,
			LL14(L"アナログ起こし台…", L"Analog digitizer…", L"Numériseur analogique…", L"Digitalizzatore analogico…", L"Digitalizador analógico…",
				L"아날로그 디지타이저…", L"模拟数字化…", L"محول تماثلي…", L"Оцифровка аналога…", L"Analog-Digitalisierer…",
				L"Digitalizador analógico…", L"Analoge digitizer…", L"Digitalizacja analogowa…", L"Analog dijitalleştirici…"),
			LL14(L"ライン／マイク入力を録り、モニタしながら WAV/mp3/FLAC に保存します", L"Record line/mic input to WAV/mp3/FLAC with monitoring", L"Enregistre entrée ligne/micro vers WAV/mp3/FLAC avec monitoring", L"Registra ingresso linea/micro in WAV/mp3/FLAC con monitor", L"Graba entrada de línea/mic a WAV/mp3/FLAC con monitor",
				L"라인/마이크 입력을 모니터하며 WAV/mp3/FLAC로 녹음", L"录制线路/麦克风输入为 WAV/mp3/FLAC（可监听）", L"يسجّل دخل الخط/الميك إلى WAV/mp3/FLAC مع مراقبة", L"Запись линейного/микрофонного входа в WAV/mp3/FLAC с монитором", L"Line-/Mikrofon-Eingang als WAV/mp3/FLAC mit Monitor aufnehmen",
				L"Grava entrada de linha/micro em WAV/mp3/FLAC com monitor", L"Neemt lijn/micro-invoer op naar WAV/mp3/FLAC met monitor", L"Nagrywa wejście liniowe/mikrofon do WAV/mp3/FLAC z monitorem", L"Hat/mikrofon girişini monitörleyerek WAV/mp3/FLAC kaydeder"));
		sub->AddCommand(ID_MP_VOICECHANGER,
			LL14(L"ボイスチェンジャー…", L"Voice changer…", L"Changeur de voix…", L"Cambia voce…", L"Cambiador de voz…",
				L"보이스 체인저…", L"变声器…", L"مغير الصوت…", L"Изменение голоса…", L"Stimmenwandler…",
				L"Modificador de voz…", L"Stemvervormer…", L"Zmiana głosu…", L"Ses değiştirici…"),
			LL14(L"マイクを加工して仮想ケーブル等の出力へ送ります", L"Process the mic and send it to a virtual-cable output", L"Traite le micro vers une sortie câble virtuel", L"Elabora il microverso un'uscita cavo virtuale", L"Procesa el micrófono hacia una salida de cable virtual",
				L"마이크를 가공해 가상 케이블 등으로 출력", L"处理麦克风并送到虚拟线缆等输出", L"يعالج الميكروفون ويرسله لخرج كابل افتراضي", L"Обрабатывает микрофон и выводит на виртуальный кабель", L"Verarbeitet Mikrofon und sendet an virtuelles Kabel",
				L"Processa o microfone e envia a um cabo virtual", L"Verwerkt microfoon en stuurt naar virtuele kabel", L"Przetwarza mikrofon i wysyła na kabel wirtualny", L"Mikrofonu işleyip sanal kablo çıkışına yollar"));
		sub->AddCommand(ID_MP_TUNERPRACTICE,
			LL14(L"チューナー道場…", L"Tuner practice…", L"Entraînement accordeur…", L"Pratica accordatore…", L"Práctica de afinación…",
				L"튜너 연습…", L"调音练习…", L"تدريب الموالف…", L"Практика с тюнером…", L"Stimmtraining…",
				L"Prática de afinação…", L"Stemoefening…", L"Ćwiczenie strojenia…", L"Akort alıştırması…"),
			LL14(L"単音チューナーとメトロノーム（趣味用途）", L"Monophonic tuner and metronome (hobby use)", L"Accordeur monophonique et métronome (loisir)", L"Accordatore monofonico e metronomo (hobbistico)", L"Afinador monofónico y metrónomo (aficionado)",
				L"단음 튜너와 메트로놈(취미용)", L"单音调音器与节拍器（爱好用途）", L"موالف أحادي ومترونوم (للهواية)", L"Монофонический тюнер и метроном (хобби)", L"Monophones Stimmgerät und Metronom (Hobby)",
				L"Afinador monofónico e metrónomo (amador)", L"Monofoon stemapparaat en metronoom (hobby)", L"Stroik monofoniczny i metronom (hobby)", L"Tek ses akort aleti ve metronom (hobi)"));
		sub->AddCommand(ID_MP_PHOTOFRAME,
			LL14(L"フォトフレーム…", L"Photo frame…", L"Cadre photo…", L"Cornice foto…", L"Marco de fotos…",
				L"포토 프레임…", L"照片框…", L"إطار الصور…", L"Фоторамка…", L"Fotorahmen…",
				L"Moldura…", L"Fotolijst…", L"Ramka zdjęć…", L"Fotoğraf çerçevesi…"),
			LL14(L"画像スライドショー。プレイリストを BGM にできます", L"Image slideshow; can use the playlist as BGM", L"Diaporama d'images; playlist en BGM possible", L"Presentazione immagini; playlist come BGM", L"Diapositivas de imágenes; playlist como BGM",
				L"이미지 슬라이드쇼. 플레이리스트를 BGM으로 사용 가능", L"图片幻灯片；可用播放列表作 BGM", L"عرض شرائح للصور؛ يمكن استخدام قائمة التشغيل كـ BGM", L"Слайд-шоу изображений; плейлист как BGM", L"Bild-Diashow; Playlist als BGM möglich",
				L"Apresentação de imagens; playlist como BGM", L"Afbeeldingsdiavoorstelling; afspeellijst als BGM", L"Pokaż obrazów; playlista jako BGM", L"Görüntü slayt gösterisi; çalma listesi BGM olabilir"));
		AddOmakeMenuItems(sub->AddSubMenu(LL14(L"おまけ", L"Extras", L"Bonus", L"Extra", L"Extras", L"보너스", L"附赠", L"إضافات", L"Бонус", L"Extras", L"Extras", L"Extra's", L"Dodatki", L"Ekstralar"),
			LL14(
				L"おまけゲーム（スカイレーシング「シュリザングヴェルグ」・迷路「ワンダリングロード」・タクティクス「らいらX-シクロネーションムートス-」）",
				L"Bonus games (Sky Racing \"Shurizangvelg\", Maze \"Wandering Road\", Tactics \"Raira X - Cyclonation Mootos -\")",
				L"Jeux bonus (Sky Racing « Shurizangvelg », Labyrinthe « Route Errante », Tactique « Raira X - Cyclonation Mootos - »)",
				L"Giochi extra (Sky Racing \"Shurizangvelg\", Labirinto \"Strada Errante\", Tattica \"Raira X - Cyclonation Mootos -\")",
				L"Juegos extra (Sky Racing \"Shurizangvelg\", Laberinto \"Camino Errante\", Tácticas \"Raira X - Cyclonation Mootos -\")",
				L"보너스 게임(스카이 레이싱 「슈리장그벨그」·미로 「원더링 로드」·택틱스 「라이라 X-사이클로네이션 무토스-」)",
				L"附赠游戏（天空竞速「修利赞格维尔格」、迷宫「漫游之路」、战棋「莱拉X-环旋穆托斯-」）",
				L"ألعاب إضافية (سباق السماء \"شوريزانغفيرغ\"، متاهة \"طريق التجوال\"، تكتيك \"رايرا X - سيكلونيشن موتوس -\")",
				L"Бонусные игры (Небесные гонки «Шуризангверг», Лабиринт «Блуждающая дорога», Тактика «Райра X - Циклонейшн Мутос -»)",
				L"Bonusspiele (Sky-Racing „Shurizangvelg“, Labyrinth „Wandernder Pfad“, Taktik „Raira X - Cyclonation Mootos -“)",
				L"Jogos extra (Sky Racing \"Shurizangvelg\", Labirinto \"Estrada Errante\", Táticas \"Raira X - Cyclonation Mootos -\")",
				L"Bonusspellen (Sky Racing \"Shurizangvelg\", Doolhof \"Dolende Weg\", Tactiek \"Raira X - Cyclonation Mootos -\")",
				L"Gry dodatkowe (Sky Racing „Shurizangvelg”, Labirynt „Błądząca Droga”, Taktyka „Raira X - Cyclonation Mootos -”)",
				L"Ekstra oyunlar (Gökyüzü Yarışı \"Shurizangvelg\", Labirent \"Gezgin Yol\", Taktik \"Raira X - Cyclonation Mootos -\")")));
		sub->AddCommand(ID_MP_SSVIZ,
			LL14(L"SS ビジュアライザ", L"SS visualizer", L"Visualiseur SS", L"Visualizzatore SS", L"Visualizador SS", L"SS 비주얼", L"SS 可视化", L"عارض SS", L"SS-визуализатор", L"SS-Visualizer", L"Visual SS", L"SS-visualizer", L"Wizual SS", L"SS gorsel"),
			LL14(L"スクリーンセーバー風ビジュアライザを開きます", L"Open the screensaver-style visualizer", L"Ouvrir le visualiseur type écran de veille", L"Apri il visualizzatore stile screensaver", L"Abrir el visualizador tipo protector", L"화면보호기풍 비주얼라이저를 엽니다", L"打开屏保风格可视化器", L"فتح العارض بأسلوب شاشة التوقف", L"Открыть визуализатор в стиле заставки", L"Screensaver-Visualizer öffnen", L"Abrir o visualizador estilo protetor", L"Screensaver-achtige visualizer openen", L"Otworz wizualizer w stylu wygaszacza", L"Ekran koruyucu tarzi gorseli ac"));
		{
			static wchar_t s_hh[24][4];
			static wchar_t s_mm[60][4];
			static LPCTSTR s_hhItems[24];
			static LPCTSTR s_mmItems[60];
			static BOOL s_hmInit = FALSE;
			if (!s_hmInit) {
				for (int h = 0; h < 24; ++h) {
					_snwprintf_s(s_hh[h], _TRUNCATE, L"%02d", h);
					s_hhItems[h] = s_hh[h];
				}
				for (int m = 0; m < 60; ++m) {
					_snwprintf_s(s_mm[m], _TRUNCATE, L"%02d", m);
					s_mmItems[m] = s_mm[m];
				}
				s_hmInit = TRUE;
			}
			if (savedata.mpAlarmHour >= 0 && savedata.mpAlarmHour <= 23) {
				g_mpMenuAlarmH = savedata.mpAlarmHour;
				g_mpMenuAlarmM = savedata.mpAlarmMin;
				if (g_mpMenuAlarmM < 0) g_mpMenuAlarmM = 0;
				if (g_mpMenuAlarmM > 59) g_mpMenuAlarmM = 59;
				g_mpMenuAlarmDraftValid = TRUE;
			} else if (!g_mpMenuAlarmDraftValid) {
				SYSTEMTIME st = {};
				::GetLocalTime(&st);
				g_mpMenuAlarmH = (int)st.wHour;
				g_mpMenuAlarmM = (int)st.wMinute;
				g_mpMenuAlarmDraftValid = TRUE;
			}
			sub->AddCombo(
				LL14(L"アラーム時", L"Alarm hour", L"Heure alarme", L"Ora sveglia", L"Hora alarma",
					L"알람 시", L"闹钟时", L"ساعة المنبه", L"Час будильника", L"Wecker-Stunde",
					L"Hora alarme", L"Wekker-uur", L"Godzina budzika", L"Alarm saati"),
				s_hhItems, 24, g_mpMenuAlarmH, MpAlarmHourCb, this,
				LL14(L"0–23。有効中は選択ですぐ反映", L"0–23. Applies immediately while alarm is on",
					L"0–23. Applique tout de suite si active", L"0–23. Subito se attiva",
					L"0–23. Al instante si activa", L"0–23. 켜져 있으면 즉시", L"0–23。开启时立即生效",
					L"0–23. فوري إن كان مفعلاً", L"0–23. Сразу если включён", L"0–23. Sofort wenn aktiv",
					L"0–23. Imediato se ligado", L"0–23. Meteen als aan", L"0–23. Od razu gdy wl",
					L"0–23. Aciksa hemen"));
			sub->AddCombo(
				LL14(L"アラーム分", L"Alarm minute", L"Minute alarme", L"Minuto sveglia", L"Minuto alarma",
					L"알람 분", L"闹钟分", L"دقيقة المنبه", L"Минута будильника", L"Wecker-Minute",
					L"Minuto alarme", L"Wekker-minuut", L"Minuta budzika", L"Alarm dakikasi"),
				s_mmItems, 60, g_mpMenuAlarmM, MpAlarmMinCb, this,
				LL14(L"0–59。有効中は選択ですぐ反映", L"0–59. Applies immediately while alarm is on",
					L"0–59. Applique tout de suite si active", L"0–59. Subito se attiva",
					L"0–59. Al instante si activa", L"0–59. 켜져 있으면 즉시", L"0–59。开启时立即生效",
					L"0–59. فوري إن كان مفعلاً", L"0–59. Сразу если включён", L"0–59. Sofort wenn aktiv",
					L"0–59. Imediato se ligado", L"0–59. Meteen als aan", L"0–59. Od razu gdy wl",
					L"0–59. Aciksa hemen"));
			sub->AddCheck(ID_MP_ALARM,
				LL14(L"アラーム有効", L"Alarm on", L"Alarme active", L"Sveglia attiva", L"Alarma activa",
					L"알람 켜기", L"闹钟开启", L"المنبه مفعل", L"Будильник вкл", L"Wecker an",
					L"Alarme ligado", L"Wekker aan", L"Budzik wl", L"Alarm acik"),
				savedata.mpAlarmHour >= 0 ? TRUE : FALSE,
				LL14(L"指定時刻に再生開始。先に時分を選んでからON", L"Start playback at set time. Set hour/min first, then ON",
					L"Lecture à l'heure. Regler H/M puis ON", L"Avvia all'ora. Imposta H/M poi ON",
					L"Reproduce a la hora. Elija H/M luego ON", L"지정 시각에 재생. 시/분 후 ON",
					L"到点播放。先选时/分再开启", L"تشغيل في الوقت. عيّن الساعة/الدقيقة ثم تشغيل",
					L"Старт в заданное время. Сначала Ч/М, потом Вкл", L"Wiedergabe zur Zeit. Zuerst H/M, dann AN",
					L"Toca no horario. Defina H/M depois ON", L"Afspelen op tijd. Eerst U/M, dan AAN",
					L"Odtwarzanie o godzinie. Najpierw G/M, potem WL", L"Saatte cal. Once saat/dk, sonra AC"));
		}
		{
			wchar_t portInit[16];
			// 無効値は空欄（旧: 8765 仮表示 → KILLFOCUS で保存される表記寄りバグ）
			if (savedata.mpRemotePort >= 1024 && savedata.mpRemotePort <= 65535)
				_snwprintf_s(portInit, _TRUNCATE, L"%d", savedata.mpRemotePort);
			else
				portInit[0] = 0;
			sub->AddEdit(
				LL14(L"リモートポート", L"Remote port", L"Port remote", L"Porta remote", L"Puerto remoto",
					L"리모트 포트", L"遥控端口", L"منفذ التحكم", L"Порт пульта", L"Remote-Port",
					L"Porta remota", L"Remote-poort", L"Port pilota", L"Uzaktan port"),
				portInit, MpRemotePortCb, this,
				LL14(L"1024–65535。有効中は入力で再起動（空は無視）", L"1024–65535. Restarts while remote is on (empty ignored)",
					L"1024–65535. Redemarre si actif (vide ignore)", L"1024–65535. Riavvia se attivo (vuoto ignorato)",
					L"1024–65535. Reinicia si activo (vacio ignorado)", L"1024–65535. 켜져 있으면 재시작(빈칸 무시)", L"1024–65535。开启时会重启（空忽略）",
					L"1024–65535. يعاد التشغيل إن كان مفعلاً (فارغ يُتجاهل)", L"1024–65535. Перезапуск если включён (пусто игнор)", L"1024–65535. Neustart wenn aktiv (leer ignoriert)",
					L"1024–65535. Reinicia se ligado (vazio ignorado)", L"1024–65535. Herstart als aan (leeg genegeerd)", L"1024–65535. Restart gdy wl (puste ignoruj)",
					L"1024–65535. Aciksa yeniden baslar (bos yok sayilir)"));
			sub->AddCheck(ID_MP_REMOTE,
				LL14(L"ローカルリモート (HTTP)", L"Local remote (HTTP)", L"Telecommande locale (HTTP)", L"Remote locale (HTTP)", L"Remoto local (HTTP)",
					L"로컬 리모트 (HTTP)", L"本地遥控 (HTTP)", L"تحكم محلي (HTTP)", L"Локальный пульт (HTTP)", L"Lokalfernbedienung (HTTP)",
					L"Remoto local (HTTP)", L"Lokale bediening (HTTP)", L"Pilot lokalny (HTTP)", L"Yerel uzaktan (HTTP)"),
				savedata.mpRemoteOn ? TRUE : FALSE,
				LL14(L"同じ Wi-Fi のスマホ／PC から操作（同時3台まで）。先にポートを確認", L"Control from phones/PCs on same Wi-Fi (max 3). Confirm port first",
					L"Contrôle depuis telephones/PC sur le meme Wi-Fi (max 3). Verifier le port", L"Controllo da telefoni/PC sulla stessa Wi-Fi (max 3). Controlla porta",
					L"Control desde moviles/PC en la misma Wi-Fi (máx. 3). Confirme puerto", L"같은 Wi-Fi의 폰/PC에서 조작(최대 3). 포트 먼저 확인",
					L"同一 Wi-Fi 下手机/PC 控制（最多3）。先确认端口", L"تحكم من الهواتف/أجهزة الكمبيوتر على نفس Wi-Fi (حد 3). أكد المنفذ",
					L"Управление с телефонов/ПК в той же Wi-Fi (до 3). Сначала порт", L"Steuerung von Telefonen/PCs im gleichen WLAN (max. 3). Zuerst Port",
					L"Controlo de telemoveis/PCs na mesma Wi-Fi (máx. 3). Confirme a porta", L"Bediening vanaf telefoons/pc's op hetzelfde Wi-Fi (max 3). Eerst poort",
					L"Sterowanie z telefonow/PC w tej samej Wi-Fi (max 3). Najpierw port", L"Ayni Wi-Fi'deki telefon/PC'den kontrol (en fazla 3). Once port"));
			sub->AddCommand(ID_MP_REMOTE_DLG,
				LL14(L"リモート設定…", L"Remote settings…", L"Réglages remote…", L"Impostazioni remote…", L"Ajustes remoto…",
					L"리모트 설정…", L"遥控设置…", L"إعدادات التحكم…", L"Настройки пульта…", L"Remote-Einstellungen…",
					L"Definicoes remotas…", L"Remote-instellingen…", L"Ustawienia pilota…", L"Uzaktan ayarlar…"),
				LL14(L"URL表示・ブラウザ起動などの設定画面", L"Settings: URL, open in browser", L"Réglages: URL, navigateur", L"Impostazioni: URL, browser", L"Ajustes: URL, navegador",
					L"URL/브라우저 설정", L"URL、浏览器设置", L"الإعدادات: الرابط والمتصفح", L"Настройки: URL, браузер", L"Einstellungen: URL, Browser",
					L"Definicoes: URL, navegador", L"Instellingen: URL, browser", L"Ustawienia: URL, przegladarka", L"Ayarlar: URL, tarayici"));
			sub->AddCommand(ID_MP_REMOTE_BROWSER,
				LL14(L"ブラウザで開く", L"Open in browser", L"Ouvrir dans le navigateur", L"Apri nel browser", L"Abrir en el navegador",
					L"브라우저에서 열기", L"在浏览器打开", L"فتح في المتصفح", L"Открыть в браузере", L"Im Browser öffnen",
					L"Abrir no navegador", L"Openen in browser", L"Otworz w przegladarce", L"Tarayicida ac"),
				LL14(L"既定ブラウザでリモコンページを開く（必要なら有効化）", L"Open remote page in default browser (enables if needed)", L"Ouvrir la page dans le navigateur (active si besoin)", L"Apri la pagina nel browser (attiva se serve)", L"Abrir la página en el navegador (activa si hace falta)",
					L"기본 브라우저로 리모트 페이지(필요시 켜기)", L"用默认浏览器打开遥控页（必要时启用）", L"فتح صفحة التحكم (تفعيل إن لزم)", L"Открыть страницу пульта (включить при необходимости)", L"Remote-Seite im Browser (bei Bedarf aktivieren)",
					L"Abrir página remota (ativa se preciso)", L"Remote-pagina openen (indien nodig aan)", L"Otworz strone pilota (włącz gdy trzeba)", L"Uzaktan sayfasini ac (gerekirse ac)"));
		}
		sub->AddCheck(ID_MP_MIDI_IN,
			LL14(L"MIDI In", L"MIDI In", L"MIDI In", L"MIDI In", L"MIDI In", L"MIDI In", L"MIDI 输入", L"MIDI In", L"MIDI In", L"MIDI In", L"MIDI In", L"MIDI In", L"MIDI In", L"MIDI In"),
			MpMidiInIsActive(),
			LL14(L"MIDI 入力デバイスからの操作を受け付けます", L"Accept control from a MIDI input device", L"Accepter les commandes d'un périphérique MIDI", L"Accetta comandi da un dispositivo MIDI In", L"Aceptar control desde un dispositivo MIDI", L"MIDI 입력 장치의 조작을 받습니다", L"接受来自 MIDI 输入设备的控制", L"قبول التحكم من جهاز إدخال MIDI", L"Принимать управление с MIDI-входа", L"Steuerung über MIDI-Eingabegerat annehmen", L"Aceitar controle de um dispositivo MIDI", L"Bediening vanaf een MIDI-invoerapparaat", L"Przyjmuj sterowanie z urzadzenia MIDI", L"MIDI giris cihazindan kontrol kabul et"));
		sub->AddSeparator();
		MpFeatAppendKeyMenu(*sub);
		sub->AddCheck(ID_MP_FOCUS_MODE,
			LL14(L"フォーカスモード", L"Focus mode", L"Mode focus", L"Modalità focus", L"Modo foco",
				L"포커스 모드", L"专注模式", L"وضع التركيز", L"Режим фокуса", L"Fokusmodus",
				L"Modo foco", L"Focusmodus", L"Tryb focus", L"Odak modu"),
			savedata.mpFocusMode != 0,
			LL14(L"作業に集中できるよう UI の装飾を控えめにします", L"Simplify UI chrome for a calmer focus mode", L"Simplifiér l'interface pour se concentrer", L"Semplifica l'interfaccia in modalità focus", L"Simplificar la interfaz en modo foco", L"집중을 위해 UI 장식을 줄입니다", L"简化界面装饰以便专注", L"تبسيط واجهة المستخدم لوضع التركيز", L"Упростить интерфейс для режима фокуса", L"UI beruhigen für Fokusmodus", L"Simplificar a interface no modo foco", L"UI vereenvoudigen voor focusmodus", L"Uprosc interfejs w trybie focus", L"Odak için arayuzu sadeleştir"));
		sub->AddCheck(ID_MP_CONFIRM_DANGER,
			LL14(L"危険操作の確認", L"Confirm dangerous ops", L"Confirmer ops dangereuses", L"Conferma ops rischiose", L"Confirmar ops peligrosas",
				L"위험 작업 확인", L"危险操作确认", L"تأكيد العمليات الخطرة", L"Подтверждать опасные", L"Gefährliche bestätigen",
				L"Confirmar ops perigosas", L"Bevestig gevaarlijke", L"Potwierdzaj niebezpieczne", L"Tehlikeli islem onayi"),
			savedata.confirmDanger != 0,
			LL14(L"削除など危険な操作の前に確認ダイアログを出します", L"Ask for confirmation before dangerous actions", L"Demander confirmation avant les actions dangereuses", L"Chiedi conferma prima delle azioni rischiose", L"Pedir confirmacion antes de acciónes peligrosas", L"삭제 등 위험 작업 전에 확인", L"危险操作前弹出确认", L"طلب تأكيد قبل العمليات الخطرة", L"Спрашивать подтверждение перед опасными действиями", L"Vor gefahrlichen Aktionen nachfragen", L"Pedir confirmacao antes de acoes perigosas", L"Om bevestiging vragen bij gevaarlijke acties", L"Pytaj o potwierdzenie przed niebezpiecznymi", L"Tehlikeli islemlerden once onay iste"));
		sub->AddCommand(ID_MP_LIVE_SET_REC,
			LL14(L"ライブセット録画（画面+録音）", L"Live-set record (capture+audio)", L"Enreg. set live", L"Registra set live", L"Grabar set en vivo",
				L"라이브 세트 녹화", L"现场套录制", L"تسجيل المجموعة", L"Запись сета", L"Live-Set aufnehmen",
				L"Gravar set ao vivo", L"Live-set opnemen", L"Nagraj set live", L"Canli set kaydi"),
				LL14(L"画面キャプチャと録音を同時に開始します", L"Start screen capture and audio recording together", L"Demarrer capture écran et enregistrement ensemble", L"Avvia cattura schermo e registrazione insieme", L"Iniciar captura de pantalla y grabacion juntas", L"화면 캡처와 녹음을 함께 시작", L"同时开始画面捕获与录音", L"بدء التقاط الشاشة والتسجيل معاً", L"Запустить захват экрана и запись вместе", L"Bildschirm- und Audioaufnahme zusammen starten", L"Iniciar captura de tela e gravacao juntas", L"Schermopname en audio-opname samen starten", L"Uruchom przechwytywanie i nagrywanie razem", L"Ekran yakalama ve kaydi birlikte başlat"));
		sub->AddCheck(ID_MP_NOWPLAYING_FILE, L"nowplaying.txt", savedata.mpNowPlayingFile != 0, LL14(L"再生中の曲情報を nowplaying.txt に書き出します（配信連携）", L"Write now-playing info to nowplaying.txt (for streaming)", L"Ecrire les infos en cours dans nowplaying.txt", L"Scrivi le info in riproduzione su nowplaying.txt", L"Escribir la info en reproducción en nowplaying.txt", L"재생 정보를 nowplaying.txt에 기록(방송 연동)", L"将正在播放信息写入 nowplaying.txt（直播联动）", L"كتابة معلومات التشغيل إلى nowplaying.txt", L"Писать текущий трек в nowplaying.txt", L"Aktuelle Titelinfo in nowplaying.txt schreiben", L"Gravar info atual em nowplaying.txt", L"Huidige info naar nowplaying.txt schrijven", L"Zapisz biezace info do nowplaying.txt", L"Calan bilgiyi nowplaying.txt'ye yaz"));
		sub->AddCheck(ID_MP_MIDI_LEARN,
			LL14(L"MIDI 学習", L"MIDI learn", L"Apprentissage MIDI", L"Apprendimento MIDI", L"Aprendizaje MIDI",
				L"MIDI 학습", L"MIDI 学习", L"تعلم MIDI", L"Обучение MIDI", L"MIDI lernen",
				L"Aprendizado MIDI", L"MIDI leren", L"Nauka MIDI", L"MIDI ogren"),
			savedata.mpMidiLearn != 0,
			LL14(L"次の操作を MIDI コントローラに割り当てる学習モードです", L"Learn mode: map the next action to a MIDI control", L"Mode apprentissage: associer l'action suivante au MIDI", L"Modalità learn: associa l'azione successiva al MIDI", L"Modo aprendizaje: asignar la siguiente acción a MIDI", L"다음 동작을 MIDI에 할당하는 학습 모드", L"学习模式：将下一操作映射到 MIDI", L"وضع التعلم: ربط الإجراء التالي بـ MIDI", L"Режим обучения: назначить следующее действие MIDI", L"Lernmodus: nächste Aktion einem MIDI-Regler zuweisen", L"Modo aprendizado: mapear a proxima acao ao MIDI", L"Leermodus: volgende actie aan MIDI koppelen", L"Tryb nauki: mapuj nastepna akcje na MIDI", L"Ogrenme modu: sonraki islemi MIDI'ye ata"));
		sub->AddCheck(ID_MP_MIRROR_CUE,
			LL14(L"Mirror CUE プレビュー", L"Mirror CUE preview", L"Apercu CUE miroir", L"Anteprima CUE mirror", L"Vista previa CUE espejo",
				L"미러 CUE 미리보기", L"镜像 CUE 预览", L"معاينة CUE المرآة", L"Превью CUE зеркала", L"Mirror-CUE-Vorschau",
				L"Previa CUE espelho", L"Mirror-CUE-voorbeeld", L"Podglad CUE lustra", L"Ayna CUE onizleme"),
			savedata.mpMirrorCueMode != 0,
			LL14(L"ミラー出力側で CUE プレビューを使えるようにします", L"Enable CUE preview on the mirror output", L"Activer l'apercu CUE sur la sortie miroir", L"Abilita anteprima CUE sull'uscita mirror", L"Activar vista previa CUE en la salida espejo", L"미러 출력에서 CUE 미리보기를 사용", L"在镜像输出上启用 CUE 预览", L"تفعيل معاينة CUE على خرج المرآة", L"Включить превью CUE на зеркальном выходе", L"CUE-Vorschau auf der Spiegelausgabe aktivieren", L"Ativar previa CUE na saída espelho", L"CUE-voorbeeld op spiegelaudio inschakelen", L"Włącz podglad CUE na wyjsciu lustrzanym", L"Ayna cikisinda CUE onizlemeyi ac"));
		sub->AddCheck(ID_MP_PHRASE_SNAP,
			LL14(L"フレーズを拍スナップ", L"Snap phrases to beats", L"Accrocher phrases aux temps", L"Aggancia frasi ai beat", L"Ajustar frases al beat",
				L"프레이즈 비트 스냅", L"乐句对齐拍", L"محاذاة العبارات للنبض", L"Привязка фраз к долям", L"Phrasen an Beats",
				L"Ajustar frases aos beats", L"Frases aan beats", L"Frazy do beatow", L"Cumleleri vuruslara"),
			savedata.mpPhraseSnapBeat != 0,
			LL14(L"フレーズ A-B を拍グリッドにスナップします", L"Snap phrase A-B points to the beat grid", L"Accrocher les points A-B de phrase à la grille", L"Aggancia i punti A-B della frase alla griglia", L"Ajustar los puntos A-B de frase a la cuadricula", L"프레이즈 A-B를 비트 그리드에 스냅", L"将乐句 A-B 对齐到节拍网格", L"محاذاة نقاط عبارة A-B لشبكة الإيقاع", L"Привязать точки фразы A-B к сетке долей", L"Phrasen-A-B an das Beat-Raster snappen", L"Ajustar pontos A-B da frase a grade", L"Frase-A-B aan het beatraster snappen", L"Przypnij punkty frazy A-B do siatki", L"Cumle A-B noktalarini vurus izgarasina yapıştır"));
		{
			CCustomPopupMenu* tr = sub->AddSubMenu(LL14(L"トランジション・プリセット", L"Transition presets", L"Presets transition", L"Preset transizione", L"Presets de transicion",
				L"전환 프리셋", L"过渡预设", L"إعدادات الانتقال", L"Пресеты перехода", L"Übergangs-Presets",
				L"Presets de transicao", L"Overgangs-presets", L"Preset przejsc", L"Gecis onayarları"),
				LL14(L"曲間トランジションのプリセットを適用します", L"Apply a between-track transition preset", L"Appliquer un preset de transition", L"Applica un preset di transizione", L"Aplicar un preset de transicion", L"곡 사이 전환 프리셋을 적용", L"应用曲间过渡预设", L"تطبيق إعداد انتقال بين المقاطع", L"Применить пресет перехода между треками", L"Ubergangs-Preset zwischen Titeln anwenden", L"Aplicar um preset de transicao entre faixas", L"Overgangs-preset tussen nummers toepassen", L"Zastosuj preset przejscia miedzy utworami", L"Parcalar arasi gecis onayarisini uygula"));
			if (tr) {
				tr->AddCommand(ID_MP_TRANS_PRE_0, L"EQ sweep / 4s");
				tr->AddCommand(ID_MP_TRANS_PRE_1, L"Filter / 8s");
				tr->AddCommand(ID_MP_TRANS_PRE_2, L"Quick xfade / 2s");
			}
			CCustomPopupMenu* lay = sub->AddSubMenu(LL14(L"レイアウト", L"Layout", L"Disposition", L"Layout", L"Diseno",
				L"레이아웃", L"布局", L"تخطيط", L"Макет", L"Layout", L"Layout", L"Layout", L"Uklad", L"Duzen"),
				LL14(L"ウィンドウ配置の保存／読込スロットです", L"Save/load window layout slots", L"Slots pour enregistrer/charger la disposition", L"Slot per salvare/caricare il layout", L"Ranuras para guardar/cargar el diseno", L"창 배치 저장/불러오기 슬롯", L"窗口布局的保存/加载插槽", L"فتحات حفظ/تحميل تخطيط النوافذ", L"Слоты сохранения/загрузки макета", L"Slots zum Speichern/Laden des Layouts", L"Slots para salvar/carregar o layout", L"Slots om de indeling op te slaan/laden", L"Sloty zapisu/wczytania ukladu", L"Pencere duzeni kaydet/yukle yuvalari"));
			if (lay) {
				lay->AddCommand(ID_MP_LAYOUT_SAVE0, L"Save slot 1");
				lay->AddCommand(ID_MP_LAYOUT_SAVE0 + 1, L"Save slot 2");
				lay->AddCommand(ID_MP_LAYOUT_SAVE0 + 2, L"Save slot 3");
				lay->AddCommand(ID_MP_LAYOUT_LOAD0, L"Load slot 1");
				lay->AddCommand(ID_MP_LAYOUT_LOAD0 + 1, L"Load slot 2");
				lay->AddCommand(ID_MP_LAYOUT_LOAD0 + 2, L"Load slot 3");
			}
			CCustomPopupMenu* aac = sub->AddSubMenu(L"AAC profile", LL14(L"AAC 書き出しのビットレート／プロファイルを選びます", L"Choose AAC export bitrate/profile", L"Choisir le debit/profil AAC", L"Scegli bitrate/profilo AAC", L"Elegir bitrate/perfil AAC", L"AAC 내보내기 비트레이트/프로필 선택", L"选择 AAC 导出码率/配置", L"اختيار معدل بت/ملف تعريف AAC", L"Выбрать битрейт/профиль AAC", L"AAC-Bitrate/Profil wählen", L"Escolher bitrate/perfil AAC", L"AAC-bitrate/profiel kiezen", L"Wybierz bitrate/profil AAC", L"AAC bitrate/profili seç"));
			if (aac) {
				aac->AddCheck(ID_MP_AAC_PROF0, L"128 kbps", savedata.mpAacProfile == 0);
				aac->AddCheck(ID_MP_AAC_PROF1, L"192 kbps", savedata.mpAacProfile == 1);
				aac->AddCheck(ID_MP_AAC_PROF2, L"96 kbps low-latency", savedata.mpAacProfile == 2);
			}
		}
		sub->AddCommand(ID_MP_WEEKLY_SUMMARY,
			LL14(L"週次サマリ…", L"Weekly summary…", L"Resume hebdo…", L"Riepilogo…", L"Resumen…",
				L"주간 요약…", L"周汇总…", L"ملخص…", L"Сводка…", L"Wochenübersicht…", L"Resumo…", L"Weekoverzicht…", L"Podsumowanie…", L"Haftalik ozet…"),
				LL14(L"今週の再生・練習状況のサマリを表示します", L"Show this week's playback/practice summary", L"Afficher le resume de lecture/pratique de la semaine", L"Mostra il riepilogo di riproduzione/pratica della settimana", L"Mostrar el resumen de reproducción/practica de la semana", L"이번 주 재생·연습 요약을 표시", L"显示本周播放/练习汇总", L"عرض ملخص التشغيل/التدريب لهذا الأسبوع", L"Показать сводку воспроизведения/практики за неделю", L"Wochenubersicht von Wiedergabe/Ubung anzeigen", L"Mostrar o resumo de reprodução/pratica da semana", L"Weekoverzicht van afspelen/oefenen tonen", L"Pokaż podsumowanie odtwarzania/cwiczen tygodnia", L"Bu haftanin çalma/alisirma ozetini göster"));
		sub->AddCommand(ID_MP_PRACTICE_LOG, LL14(L"練習ログ追記", L"Append practice log", L"Journal pratique", L"Log pratica", L"Registro practica",
			L"연습 로그", L"练习日志", L"سجل التمرين", L"Журнал практики", L"Übungsprotokoll", L"Log de pratica", L"Oefenlog", L"Dziennik cwiczen", L"Alisirma gunlugu"),
			LL14(L"現在の練習内容をログに追記します", L"Append the current practice session to the log", L"Ajouter la session de pratique au journal", L"Aggiungi la sessione di pratica al log", L"Añadir la sesion de practica al registro", L"현재 연습 내용을 로그에 추가", L"将当前练习内容追加到日志", L"إلحاق جلسة التدريب بالسجل", L"Добавить текущую практику в журнал", L"Aktuelle Ubungseinheit ins Protokoll schreiben", L"Acrescentar a sessao de pratica ao log", L"Huidige oefensessie aan het log toevoegen", L"Dopisz biezaca sesje cwiczen do dziennika", L"Geçerli alistirmayi gunluge ekle"));
		sub->AddCommand(ID_MP_PRACTICE_PACK, LL14(L"練習パック書き出し…", L"Export practice pack…", L"Exporter pack pratique…", L"Esporta pack pratica…", L"Exportar pack practica…",
			L"연습 팩 내보내기…", L"导出练习包…", L"تصدير حزمة…", L"Экспорт пакета…", L"Übungspaket…", L"Exportar pacote…", L"Oefenpakket…", L"Pakiet cwiczen…", L"Alisirma paketi…"),
			LL14(L"練習用の区間・設定をパックとして書き出します", L"Export practice ranges and settings as a pack", L"Exporter plages/réglages de pratique en pack", L"Esporta intervalli/impostazioni pratica come pack", L"Exportar rangos/ajustes de practica como pack", L"연습 구간·설정을 팩으로 내보내기", L"将练习区间与设置导出为包", L"تصدير نطاقات/إعدادات التدريب كحزمة", L"Экспортировать диапазоны/настройки практики пакетом", L"Ubungsbereiche/-einstellungen als Paket exportieren", L"Exportar intervalos/ajustes de pratica como pacote", L"Oefenbereiken/-instellingen als pakket exporteren", L"Eksportuj zakresy/ustawienia cwiczen jako pakiet", L"Alisirma aralik/ayarlarıni paket olarak disa aktar"));
		}
	}
	menu.AddSeparator();
	{
		CCustomPopupMenu* sub = menu.AddSubMenu(
			LL14(L"ささみ関連コンポーザ", L"Sasami-related composer", L"Compositeur Sasami", L"Compositore Sasami", L"Compositor Sasami",
				L"사사미 관련 컴포저", L"笹见相关作曲器", L"ملحن ساسامي", L"Композитор Sasami", L"Sasami-Komponist",
				L"Compositor Sasami", L"Sasami-componist", L"Kompozytor Sasami", L"Sasami besteci"),
			LL14(L"SASAMI Composer（テキスト／MIDI・FMスコア／ピアノロール）", L"SASAMI Composer (text / MIDI·FM score / piano roll)", L"SASAMI Composer (texte / partition MIDI·FM / piano roll)", L"SASAMI Composer (testo / partitura MIDI·FM / piano roll)", L"SASAMI Composer (texto / partitura MIDI·FM / piano roll)",
				L"SASAMI Composer (텍스트/MIDI·FM/피아노 롤)", L"SASAMI Composer（文本/MIDI·FM/钢琴卷帘）", L"SASAMI Composer (نص/MIDI·FM/رول)", L"SASAMI Composer (текст/MIDI·FM/ролл)", L"SASAMI Composer (Text/MIDI·FM/Klavierrolle)",
				L"SASAMI Composer (texto/MIDI·FM/piano roll)", L"SASAMI Composer (tekst/MIDI·FM/piano-roll)", L"SASAMI Composer (tekst/MIDI·FM/rolka)", L"SASAMI Composer (metin/MIDI·FM/piyano rulosu)"));
		if (sub) {
			sub->AddCommand(ID_MP_SASAMI_TEXT,
				LL14(L"テキスト作曲…", L"Text compose…", L"Composer texte…", L"Componi testo…", L"Componer texto…", L"텍스트 작곡…", L"文本作曲…", L"تأليف نص…", L"Текст…", L"Text komponieren…", L"Compor texto…", L"Tekst componeren…", L"Komponuj tekst…", L"Metin bestele…"));
			sub->AddCommand(ID_MP_SASAMI_MIDI,
				LL14(L"MIDIスコア…", L"MIDI score…", L"Partition MIDI…", L"Partitura MIDI…", L"Partitura MIDI…", L"MIDI 스코어…", L"MIDI 乐谱…", L"نوتة MIDI…", L"MIDI-партитура…", L"MIDI-Partitur…", L"Partitura MIDI…", L"MIDI-partituur…", L"Partytura MIDI…", L"MIDI skor…"));
			sub->AddCommand(ID_MP_SASAMI_FM,
				LL14(L"FMスコア…", L"FM score…", L"Partition FM…", L"Partitura FM…", L"Partitura FM…", L"FM 스코어…", L"FM 乐谱…", L"نوتة FM…", L"FM-партитура…", L"FM-Partitur…", L"Partitura FM…", L"FM-partituur…", L"Partytura FM…", L"FM skor…"));
			sub->AddCommand(ID_MP_SASAMI_MIDI_ROLL,
				LL14(L"MIDIピアノロール…", L"MIDI piano roll…", L"Piano roll MIDI…", L"Piano roll MIDI…", L"Piano roll MIDI…",
					L"MIDI 피아노 롤…", L"MIDI 钢琴卷帘…", L"رول بيانو MIDI…", L"MIDI-пианоролл…", L"MIDI-Klavierrolle…",
					L"Piano roll MIDI…", L"MIDI-piano-roll…", L"Rolka MIDI…", L"MIDI piyano rulosu…"));
			sub->AddCommand(ID_MP_SASAMI_FM_ROLL,
				LL14(L"FMピアノロール…", L"FM piano roll…", L"Piano roll FM…", L"Piano roll FM…", L"Piano roll FM…",
					L"FM 피아노 롤…", L"FM 钢琴卷帘…", L"رول بيانو FM…", L"FM-пианоролл…", L"FM-Klavierrolle…",
					L"Piano roll FM…", L"FM-piano-roll…", L"Rolka FM…", L"FM piyano rulosu…"));
		}
	}
	const UINT cmd = menu.Track(screenPt, this);
	// メニュー閉鎖時に LRC オフセットの端数(1–9ms)を捨てない
	if (lrcCtx.pendingMs != 0) {
		const int rem = lrcCtx.pendingMs;
		lrcCtx.pendingMs = 0;
		// 四捨五入相当: ±5ms 以上なら 10ms 単位へ繰り上げ
		int apply = 0;
		if (rem >= 5) apply = 10;
		else if (rem <= -5) apply = -10;
		if (apply) ShiftLrcMs(apply);
	}
	if (cmd)
		PostMessage(WM_COMMAND, cmd);
	// メニュー後はカスタム再描画のみ（BM_SETSTATE はテーマ無効時に空塗り→完全透過の原因）
	if (m_toolsToggle.GetSafeHwnd()) {
		m_toolsToggle.Invalidate(FALSE);
		m_toolsToggle.UpdateWindow();
	}
}

void CMediaPlayerDlg::ApplySleepTimer(int minutes)
{
	if (minutes < 0) minutes = 0;
	if (minutes > 240) minutes = 240;
	// 同値の再適用で残り時間をフルに振り直さない（武装中の同分数）
	if (minutes == savedata.mpSleepMin && minutes > 0 && m_sleepEndTick != 0)
		return;
	if (minutes == 0 && savedata.mpSleepMin == 0 && m_sleepEndTick == 0)
		return;
	savedata.mpSleepMin = minutes;
	KillTimer(9);
	m_sleepEndTick = 0;
	if (minutes > 0) {
		SetTimer(9, (UINT)minutes * 60 * 1000, NULL);
		m_sleepEndTick = GetTickCount64() + (ULONGLONG)minutes * 60ULL * 1000ULL;
	}
	MpPersistSavedataQuick();
	UpdateQueueChrome();
}

void CMediaPlayerDlg::OpenTagEditForSelection()
{
	if (!pl || !pl->pc) return;
	int cap = 0;
	if (::IsWindow(m_list.GetSafeHwnd()))
		cap = m_list.GetSelectedCount();
	int n = 0;
	int* idx = NULL;
	if (cap > 0) {
		idx = (int*)malloc(sizeof(int) * (size_t)cap);
		if (idx) {
			for (int d = -1; (d = m_list.GetNextItem(d, LVNI_SELECTED)) != -1; ) {
				const int pc = MpDispToPc(this, d);
				if (pc >= 0 && pc < pl->playcnt)
					idx[n++] = pc;
			}
		}
	}
	CTagEditDlg dlg(this);
	if (n <= 0) {
		if (idx) { free(idx); idx = NULL; }
		const int pc = GetSelectedPcIndex();
		if (pc < 0) return;
		dlg.pc = pl->pc[pc];
		dlg.multiFile = false;
		if (dlg.DoModal() != IDOK) return;
		if (pc >= 0 && pc < pl->playcnt) {
			_tcscpy(pl->pc[pc].name, dlg.pc.name);
			_tcscpy(pl->pc[pc].art, dlg.pc.art);
			_tcscpy(pl->pc[pc].alb, dlg.pc.alb);
		}
		pl->Save();
		RefreshList(TRUE);
		return;
	}
	dlg.pc = pl->pc[idx[0]];
	if (n == 1) {
		dlg.multiFile = false;
		const int pc0 = idx[0];
		free(idx); idx = NULL;
		if (dlg.DoModal() != IDOK) return;
		if (pc0 >= 0 && pc0 < pl->playcnt) {
			_tcscpy(pl->pc[pc0].name, dlg.pc.name);
			_tcscpy(pl->pc[pc0].art, dlg.pc.art);
			_tcscpy(pl->pc[pc0].alb, dlg.pc.alb);
		}
		pl->Save();
		RefreshList(TRUE);
		return;
	}
	dlg.multiFile = true;
	dlg.pcs.reserve((size_t)n);
	for (int i = 0; i < n; ++i)
		dlg.pcs.push_back(pl->pc[idx[i]]);
	dlg.m_selN = n;
	dlg.m_selIdx = idx;
	idx = NULL;
	const INT_PTR ret = dlg.DoModal();
	if (ret == IDOK && dlg.m_selIdx) {
		const int nn = (dlg.m_selN < (int)dlg.pcs.size()) ? dlg.m_selN : (int)dlg.pcs.size();
		for (int i = 0; i < nn; ++i) {
			const int pc = dlg.m_selIdx[i];
			if (pc < 0 || pc >= pl->playcnt) continue;
			_tcscpy(pl->pc[pc].name, dlg.pcs[(size_t)i].name);
			_tcscpy(pl->pc[pc].art, dlg.pcs[(size_t)i].art);
			_tcscpy(pl->pc[pc].alb, dlg.pcs[(size_t)i].alb);
		}
		pl->Save();
		RefreshList(TRUE);
	}
}

void CMediaPlayerDlg::OpenTagBatchForSelection()
{
	if (!pl || !pl->pc) return;
	int cap = 0;
	if (::IsWindow(m_list.GetSafeHwnd()))
		cap = m_list.GetSelectedCount();
	if (cap < 2)
		return;
	int* idx = (int*)malloc(sizeof(int) * (size_t)cap);
	if (!idx)
		return;
	int n = 0;
	for (int d = -1; (d = m_list.GetNextItem(d, LVNI_SELECTED)) != -1; ) {
		const int pc = MpDispToPc(this, d);
		if (pc >= 0 && pc < pl->playcnt)
			idx[n++] = pc;
	}
	if (n < 2) {
		free(idx);
		return;
	}
	CTagBatchEditDlg dlg(this);
	dlg.m_idx = idx;
	dlg.m_n = n;
	dlg.m_te = NULL;
	dlg.DoModal();
	free(idx);
}

void CMediaPlayerDlg::CycleRatingForDisp(int disp)
{
	const int pc = MpDispToPc(this, disp);
	if (pc < 0 || !pl || pc >= pl->playcnt) return;
	const playlistdata0& d = pl->pc[pc];
	int r = ProAudio_GetRating(MpCurListName(), d.fol, d.sub, d.ret2);
	r = (r + 1) % 6;
	ProAudio_SetRating(MpCurListName(), d.fol, d.sub, d.ret2, r);
	m_list.RedrawItems(disp, disp);
}

void CMediaPlayerDlg::ShiftLrcMs(int deltaMs)
{
	if (!og || og->lrcnum <= 0) return;
	const int dCentis = deltaMs / 10; // lrctm は 1/100 秒
	for (int i = 0; i < og->lrcnum; ++i) {
		int t = (int)og->lrctm[i] + dCentis;
		if (t < 0) t = 0;
		og->lrctm[i] = (DWORD)t;
	}
	if (m_lrcView.GetSafeHwnd()) {
		const int n = og->lrcnum;
		m_lrcView.SetLines(og->lrc, n, og->lrctm, og->lrcnum);
		m_lrcView.Invalidate(FALSE);
	}
	SyncDesktopLyricsIfOpen();
}

void CMediaPlayerDlg::OnFiltUnplayed() { m_activeSmartId = -1; m_smartFilt = (m_smartFilt == 1) ? 0 : 1; RefreshList(TRUE); }
void CMediaPlayerDlg::OnFiltMissing() { m_activeSmartId = -1; m_smartFilt = (m_smartFilt == 2) ? 0 : 2; RefreshList(TRUE); }
void CMediaPlayerDlg::OnFiltClear() { m_smartFilt = 0; m_activeSmartId = -1; RefreshList(TRUE); }

void CMediaPlayerDlg::OnMissManage()
{
	if (!pl || !pl->pc || pl->playcnt <= 0) return;
	KickMissScan();
	std::vector<int> missing;
	const int n = (m_missCap < pl->playcnt) ? m_missCap : pl->playcnt;
	for (int i = 0; i < n; ++i)
		if (m_miss && m_miss[i] == 1) missing.push_back(i);
	if (missing.empty()) {
		MessageBox(LL14(L"欠損ファイルはありません。", L"No missing files.", L"Aucun fichier manquant.", L"Nessun file mancante.", L"Sin archivos faltantes.", L"결손 파일 없음.", L"没有缺失文件。", L"لا ملفات مفقودة.", L"Нет отсутствующих.", L"Keine fehlenden Dateien.", L"Sem arquivos ausentes.", L"Geen ontbrekende bestanden.", L"Brak brakujacych.", L"Eksik dosya yok."), LL14(L"欠損", L"Missing", L"Manquants", L"Mancanti", L"Faltantes", L"결손", L"缺失", L"مفقود", L"Отсутствующие", L"Fehlend", L"Ausentes", L"Ontbrekend", L"Brakujace", L"Eksik"), MB_OK);
		return;
	}
	CMissingFilesDlg dlg(pl, missing, this);
	if (dlg.DoModal() == IDOK && !dlg.m_toDelete.empty()) {
		pl->DelByIndices(dlg.m_toDelete);
		RefreshList(TRUE);
	}
}

void CMediaPlayerDlg::OnSmartEdit()
{
	CMpSmartPlaylistDlg dlg(this);
	if (dlg.DoModal() == IDOK && dlg.m_appliedIndex >= 0) {
		m_activeSmartId = dlg.m_appliedIndex;
		m_smartFilt = 0;
		RefreshList(TRUE);
	}
	if (m_libTreeBuilt) LibRebuildTree();
}

void CMediaPlayerDlg::OnSmartApplyId(UINT nID)
{
	const int sid = (int)(nID - ID_MP_SMART_BASE);
	if (sid < 0 || sid >= MpSmart_Count()) return;
	if (m_activeSmartId == sid) m_activeSmartId = -1;
	else m_activeSmartId = sid;
	m_smartFilt = 0;
	RefreshList(TRUE);
}

void CMediaPlayerDlg::OnQueueShow()
{
	CMpQueueDlg dlg(this);
	dlg.DoModal();
	UpdateQueueChrome();
}

void CMediaPlayerDlg::OnExportAbNow()
{
	if (m_abApos < 0 || m_abBpos <= m_abApos) {
		MessageBox(LL14(L"先に A-B を設定してください。", L"Set A-B first.", L"Definissez A-B d'abord.", L"Imposta prima A-B.", L"Configure A-B primero.", L"먼저 A-B를 설정하세요.", L"请先设置 A-B。", L"عيّن A-B أولاً.", L"Сначала задайте A-B.", L"Zuerst A-B setzen.", L"Defina A-B primeiro.", L"Stel eerst A-B in.", L"Najpierw ustaw A-B.", L"Once A-B ayarlayin."), LL14(L"A-B書き出し", L"Export A-B", L"Exporter A-B", L"Esporta A-B", L"Exportar A-B", L"A-B보내기", L"导出A-B", L"تصدير A-B", L"Экспорт A-B", L"A-B exportieren", L"Exportar A-B", L"A-B exporteren", L"Eksport A-B", L"A-B disa aktar"), MB_OK);
		return;
	}
	if (!og || !pl || !pl->pc) return;
	// A-B フレームは演奏中曲のもの。選択行が違うと誤書き出しになるので演奏中行を使う。
	extern int plcnt;
	int pc = -1;
	if (plcnt >= 0 && plcnt < pl->playcnt)
		pc = plcnt;
	else if (pl->pnt >= 0 && pl->pnt < pl->playcnt)
		pc = pl->pnt;
	const int sel = GetSelectedPcIndex();
	if (sel >= 0 && sel < pl->playcnt && pc >= 0 && sel != pc) {
		MessageBox(LL14(
			L"A-B は演奏中の曲に対するものです。\n選択行が違うため書き出しを中止しました。",
			L"A-B belongs to the playing track.\nSelection differs; export cancelled.",
			L"A-B concerne la piste en lecture.\nSélection differente; export annule.",
			L"A-B e della traccia in riproduzione.\nSelezione diversa; esportazione annullata.",
			L"A-B es de la pista en reproducción.\nSelección distinta; exportacion cancelada.",
			L"A-B는 재생 중인 곡 기준입니다.\n선택 행이 달라 내보내기를 취소했습니다.",
			L"A-B 属于正在播放的曲目。\n选择行不同，已取消导出。",
			L"A-B للمسار قيد التشغيل.\nالتحديد مختلف؛ أُلغي التصدير.",
			L"A-B относится к играющему треку.\nВыбор другой; экспорт отменён.",
			L"A-B gehoert zum spielenden Titel.\nAuswahl weicht ab; Export abgebrochen.",
			L"A-B e da faixa em reprodução.\nSelecao diferente; exportacao cancelada.",
			L"A-B hoort bij het spelende nummer.\nSelectie wijkt af; export geannuleerd.",
			L"A-B nalezy do odtwarzanej sciezki.\nInny wybor; anulowano eksport.",
			L"A-B calinan parcaya aittir.\nSecim farkli; disa aktarma iptal."),
			LL14(L"A-B書き出し", L"Export A-B", L"Exporter A-B", L"Esporta A-B", L"Exportar A-B", L"A-B보내기", L"导出A-B", L"تصدير A-B", L"Экспорт A-B", L"A-B exportieren", L"Exportar A-B", L"A-B exporteren", L"Eksport A-B", L"A-B disa aktar"),
			MB_OK | MB_ICONWARNING);
		return;
	}
	if (pc < 0 || pc >= pl->playcnt) {
		if (sel >= 0 && sel < pl->playcnt) pc = sel;
		else return;
	}
	playlistdata0& item = pl->pc[pc];
	CString path = item.fol;
	const int dot = path.ReverseFind(_T('.'));
	CString out = (dot > 0) ? (path.Left(dot) + _T("_ab.wav")) : (path + _T("_ab.wav"));
	if (PathFileExists(out)) {
		CString ask;
		ask.Format(LL14(L"%s は既に存在します。上書きしますか？", L"%s already exists. Overwrite?", L"%s existe deja. Ecraser ?", L"%s esiste gia. Sovrascrivere?", L"%s ya existe. ¿Sobrescribir?", L"%s 이(가) 이미 있습니다. 덮어쓸까요?", L"%s 已存在。要覆盖吗？", L"%s موجود بالفعل. هل تريد الاستبدال؟", L"%s уже существует. Перезаписать?", L"%s existiert bereits. Ueberschreiben?", L"%s ja existe. Sobrescrever?", L"%s bestaat al. Overschrijven?", L"%s juz istnieje. Nadpisac?", L"%s zaten var. Üzerine yazılsın mi?"), (LPCTSTR)out);
		if (MessageBox(ask, LL14(L"A-B書き出し", L"Export A-B", L"Exporter A-B", L"Esporta A-B", L"Exportar A-B", L"A-B보내기", L"导出A-B", L"تصدير A-B", L"Экспорт A-B", L"A-B exportieren", L"Exportar A-B", L"A-B exporteren", L"Eksport A-B", L"A-B disa aktar"), MB_YESNO | MB_ICONQUESTION) != IDYES)
			return;
	}
	WavExportOptions opts = {};
	opts.startFrame = m_abApos;
	opts.endFrame = m_abBpos;
	const BOOL ok = og->ExportToWav(&item, out, 1, &opts, TRUE);
	MessageBox(ok
		? CString(LL14(L"A-B を WAV に書き出しました。", L"Exported A-B to WAV.", L"A-B exporte en WAV.", L"A-B esportato in WAV.", L"A-B exportado a WAV.", L"A-B를 WAV로 내보냄.", L"已将 A-B 导出为 WAV。", L"تم تصدير A-B إلى WAV.", L"A-B экспортирован в WAV.", L"A-B als WAV exportiert.", L"A-B exportado para WAV.", L"A-B geexporteerd naar WAV.", L"Wyeksportowano A-B do WAV.", L"A-B WAV olarak disa aktarildi."))
		: CString(LL14(L"書き出しに失敗しました。", L"Export failed.", L"Échec export.", L"Esportazione non riuscita.", L"Error al exportar.", L"내보내기 실패.", L"导出失败。", L"فشل التصدير.", L"Ошибка экспорта.", L"Export fehlgeschlagen.", L"Falha na exportacao.", L"Export mislukt.", L"Eksport nie powiodl sie.", L"Disa aktarma başarısız.")),
		LL14(L"A-B書き出し", L"Export A-B", L"Exporter A-B", L"Esporta A-B", L"Exportar A-B", L"A-B보내기", L"导出A-B", L"تصدير A-B", L"Экспорт A-B", L"A-B exportieren", L"Exportar A-B", L"A-B exporteren", L"Eksport A-B", L"A-B disa aktar"), ok ? MB_OK : MB_OK | MB_ICONWARNING);
}

void CMediaPlayerDlg::OnNormScan()
{
	if (!og || !pl || !pl->pc) return;
	const int pc = GetSelectedPcIndex();
	if (pc < 0 || pc >= pl->playcnt) return;
	playlistdata0& item = pl->pc[pc];
	if (item.sub == -2) {
		MessageBox(LL14(
			L"動画の正規化計測には対応していません。\n先に音声抽出してください。",
			L"Normalize measure is not supported for video.\nExtract audio first.",
			L"Mesure non prise en charge pour la video.\nExtrayez l'audio d'abord.",
			L"Misura non supportata per video.\nEstrarre prima l'audio.",
			L"Medición no compatible con video.\nExtraiga el audio primero.",
			L"동영상 정규화 측정은 지원되지 않습니다.\n먼저 오디오를 추출하세요.",
			L"不支持对视频做标准化测量。\n请先提取音频。",
			L"القياس غير مدعوم للفيديو.\nاستخرج الصوت أولاً.",
			L"Измерение для видео не поддерживается.\nСначала извлеките аудио.",
			L"Messung für Video nicht unterstuetzt.\nZuerst Audio extrahieren.",
			L"Medição não suportada para video.\nExtraia o audio primeiro.",
			L"Meting niet ondersteund voor video.\nExtraheer eerst audio.",
			L"Pomiar nieobslugiwany dla wideo.\nNajpierw wyodrebnij audio.",
			L"Video için olcum desteklenmiyor.\nOnce sesi cikarin."),
			LL14(L"ノーマライズ", L"Normalize", L"Normaliser", L"Normalizza", L"Normalizar", L"정규화", L"标准化", L"تطبيع", L"Нормализация", L"Normalisieren", L"Normalizar", L"Normaliseren", L"Normalizuj", L"Normalleştir"),
			MB_OK | MB_ICONINFORMATION);
		return;
	}
	const int rgTargetBak = savedata.pro_rg_target;
	savedata.pro_rg_target = savedata.mpNormTargetLufs;
	ProAudio_SetCurrentSongKey(MpCurListName(), item.fol, item.sub, item.ret2);
	ProAudio_LoudnessReset();
	CString path = item.fol;
	const int dot = path.ReverseFind(_T('.'));
	const CString tmp = (dot > 0) ? (path.Left(dot) + _T("_normscan.tmp.wav")) : (path + _T("_normscan.tmp.wav"));
	const BOOL ok = og->ExportToWav(&item, tmp, 1, NULL, FALSE);
	ProAudio_LoudnessCommitCurrentSong();
	::DeleteFile(tmp);
	savedata.pro_rg_target = rgTargetBak;
	ProSongExtra e;
	CString msg;
	if (ok && ProAudio_GetExtra(MpCurListName(), item.fol, item.sub, item.ret2, e) && e.rgValid)
		msg.Format(_T("peak=%.3f  gain=%.2f dB  target=%d LUFS"), e.trackPeak, e.trackGainDb, savedata.mpNormTargetLufs);
	else
		msg = LL14(L"計測に失敗しました。", L"Measure failed.", L"Échec mesure.", L"Misura non riuscita.", L"Medición fallida.", L"측정 실패.", L"测量失败。", L"فشل القياس.", L"Измерение не удалось.", L"Messung fehlgeschlagen.", L"Medição falhou.", L"Meting mislukt.", L"Pomiar nieudany.", L"Olcum başarısız.");
	MessageBox(msg, LL14(L"ノーマライズ", L"Normalize", L"Normaliser", L"Normalizza", L"Normalizar", L"정규화", L"标准化", L"تطبيع", L"Нормализация", L"Normalisieren", L"Normalizar", L"Normaliseren", L"Normalizuj", L"Normalleştir"), MB_OK | MB_ICONINFORMATION);
}

void CMediaPlayerDlg::OnNormLufs14() { savedata.mpNormTargetLufs = -14; savedata.pro_rg_target = -14; MpPersistSavedataQuick(); }
void CMediaPlayerDlg::OnNormLufs16() { savedata.mpNormTargetLufs = -16; savedata.pro_rg_target = -16; MpPersistSavedataQuick(); }
void CMediaPlayerDlg::OnNormLufs18() { savedata.mpNormTargetLufs = -18; savedata.pro_rg_target = -18; MpPersistSavedataQuick(); }

void CMediaPlayerDlg::OnSleepCustom()
{
	class CSleepMinDlg : public CDialog {
	public:
		int m_mins;
		CSleepMinDlg(CWnd* p) : CDialog(IDD_FILENAME, p), m_mins(30) {}
		virtual BOOL OnInitDialog() {
			CDialog::OnInitDialog();
			SetWindowText(LL14(L"スリープ", L"Sleep", L"Veille", L"Sospensione", L"Suspensión", L"슬립", L"睡眠", L"نوم", L"Сон", L"Schlaf", L"Sono", L"Slaap", L"Sen", L"Uyku"));
			CString s; s.Format(_T("%d"), m_mins);
			SetDlgItemText(IDC_EDIT1, s);
			if (CWnd* w = GetDlgItem(IDC_EDIT2)) w->ShowWindow(SW_HIDE);
			if (CWnd* w = GetDlgItem(IDC_EDIT3)) w->ShowWindow(SW_HIDE);
			if (CWnd* w = GetDlgItem(IDC_EDIT4)) w->ShowWindow(SW_HIDE);
			if (CWnd* w = GetDlgItem(IDC_FILENAME_LBL_ART)) w->ShowWindow(SW_HIDE);
			if (CWnd* w = GetDlgItem(IDC_FILENAME_LBL_ALB)) w->ShowWindow(SW_HIDE);
			if (CWnd* w = GetDlgItem(IDC_FILENAME_LBL_FOL)) w->ShowWindow(SW_HIDE);
			SetDlgItemText(IDC_FILENAME_LBL_NAME, LL14(L"分 (1–240)", L"min (1–240)", L"min (1–240)", L"min (1–240)", L"min (1–240)", L"분 (1–240)", L"分钟 (1–240)", L"دقيقة (1–240)", L"мин (1–240)", L"Min (1–240)", L"min (1–240)", L"min (1–240)", L"min (1–240)", L"dk (1–240)"));
			return TRUE;
		}
		virtual BOOL OnCommand(WPARAM wParam, LPARAM lParam) {
			if (LOWORD(wParam) == ID_OK) {
				CString s; GetDlgItemText(IDC_EDIT1, s);
				m_mins = _ttoi(s);
				EndDialog(IDOK);
				return TRUE;
			}
			return CDialog::OnCommand(wParam, lParam);
		}
	};
	CSleepMinDlg dlg(this);
	dlg.m_mins = (savedata.mpSleepMin > 0) ? savedata.mpSleepMin : 30;
	if (dlg.DoModal() != IDOK) return;
	int mins = dlg.m_mins;
	if (mins < 1) mins = 1;
	if (mins > 240) mins = 240;
	ApplySleepTimer(mins);
}

void CMediaPlayerDlg::OnJacketSaveCover()
{
	if (!pl) return;
	const int pc = GetSelectedPcIndex();
	if (pc < 0 || pc >= pl->playcnt) return;
	CString fol = pl->pc[pc].fol;
	const int slash = max(fol.ReverseFind(_T('\\')), fol.ReverseFind(_T('/')));
	if (slash < 0) return;
	CString dir = fol.Left(slash + 1);
	CFileDialog fd(TRUE, _T("jpg"), NULL, OFN_FILEMUSTEXIST | OFN_HIDEREADONLY,
		_T("Images (*.jpg;*.jpeg;*.png;*.bmp)|*.jpg;*.jpeg;*.png;*.bmp|All (*.*)|*.*||"), this);
	if (fd.DoModal() != IDOK) return;
	CString dest = dir + _T("cover.jpg");
	if (!::CopyFile(fd.GetPathName(), dest, FALSE))
		MessageBox(LL14(L"cover.jpg の保存に失敗しました。", L"Failed to save cover.jpg.", L"Échec enregistrement cover.jpg.", L"Salvataggio cover.jpg non riuscito.", L"Error al guardar cover.jpg.", L"cover.jpg 저장 실패.", L"保存 cover.jpg 失败。", L"فشل حفظ cover.jpg.", L"Не удалось сохранить cover.jpg.", L"cover.jpg speichern fehlgeschlagen.", L"Falha ao salvar cover.jpg.", L"cover.jpg opslaan mislukt.", L"Nie udalo sie zapisac cover.jpg.", L"cover.jpg kaydedilemedi."), LL14(L"カバー", L"Cover", L"Pochette", L"Copertina", L"Carátula", L"커버", L"封面", L"غلاف", L"Обложка", L"Cover", L"Capa", L"Omslag", L"Okladka", L"Kapak"), MB_OK | MB_ICONWARNING);
	else {
		OnJacketReloadAlt();
		MessageBox(LL14(L"cover.jpg を保存しました。", L"Saved cover.jpg.", L"cover.jpg enregistre.", L"cover.jpg salvato.", L"cover.jpg guardado.", L"cover.jpg 저장됨.", L"已保存 cover.jpg。", L"تم حفظ cover.jpg.", L"cover.jpg сохранён.", L"cover.jpg gespeichert.", L"cover.jpg salvo.", L"cover.jpg opgeslagen.", L"Zapisano cover.jpg.", L"cover.jpg kaydedildi."), LL14(L"カバー", L"Cover", L"Pochette", L"Copertina", L"Carátula", L"커버", L"封面", L"غلاف", L"Обложка", L"Cover", L"Capa", L"Omslag", L"Okladka", L"Kapak"), MB_OK);
	}
}

void CMediaPlayerDlg::OnQueueAdd() { QueueAdd(GetSelectedPcIndex(), FALSE); }
void CMediaPlayerDlg::OnQueuePlayNext() { QueueAdd(GetSelectedPcIndex(), TRUE); }
void CMediaPlayerDlg::OnQueueClear() { QueueClear(); }

void CMediaPlayerDlg::OnDupesScan()
{
	CMpDupesDlg dlg(this);
	dlg.DoModal();
	RefreshList(TRUE);
}

void CMediaPlayerDlg::OnFolderSyncDiff()
{
	CString folder = m_libSelFolder;
	if (folder.IsEmpty()) {
		MessageBox(LL14(L"ライブラリでフォルダを選択してください。", L"Select a library folder first.", L"Sélectionnez un dossier.", L"Seleziona una cartella.", L"Seleccióne una carpeta.", L"라이브러리에서 폴더를 선택하세요.", L"请先选择媒体库文件夹。", L"حدد مجلدًا أولاً.", L"Сначала выберите папку.", L"Zuerst Ordner waehlen.", L"Selecione uma pasta.", L"Selecteer eerst een map.", L"Najpierw wybierz folder.", L"Once bir klasor seçin."), LL14(L"同期", L"Sync", L"Sync", L"Sinc", L"Sincr.", L"동기화", L"同步", L"مزامنة", L"Синхр.", L"Sync", L"Sinc.", L"Sync", L"Sync", L"Senkron"), MB_OK);
		return;
	}
	CMpFolderSyncDlg dlg(this, folder);
	dlg.DoModal();
	RefreshList(TRUE);
}

void CMediaPlayerDlg::OnLrcPlus50() { ShiftLrcMs(50); }
void CMediaPlayerDlg::OnLrcMinus50() { ShiftLrcMs(-50); }
void CMediaPlayerDlg::OnLrcPlus10() { ShiftLrcMs(10); }
void CMediaPlayerDlg::OnLrcMinus10() { ShiftLrcMs(-10); }
void CMediaPlayerDlg::OnLrcPlus100() { ShiftLrcMs(100); }
void CMediaPlayerDlg::OnLrcMinus100() { ShiftLrcMs(-100); }

void CMediaPlayerDlg::OnLrcSave()
{
	if (!og || og->lrcnum < 2) {
		MessageBox(LL14(L"保存する歌詞がありません。", L"No lyrics to save.", L"Aucune parole a enregistrer.", L"Nessun testo da salvare.", L"No hay letra que guardar.", L"저장할 가사가 없습니다.", L"没有可保存的歌词。", L"لا كلمات للحفظ.", L"Нет текста для сохранения.", L"Kein Text zum Speichern.", L"Sem letra para salvar.", L"Geen tekst om op te slaan.", L"Brak tekstu do zapisu.", L"Kaydedilecek soz yok."), LL14(L"LRC", L"LRC", L"LRC", L"LRC", L"LRC", L"LRC", L"LRC", L"LRC", L"LRC", L"LRC", L"LRC", L"LRC", L"LRC", L"LRC"), MB_OK | MB_ICONINFORMATION);
		return;
	}
	extern CString filen;
	CString path;
	if (!filen.IsEmpty()) {
		const int dot = filen.ReverseFind(_T('.'));
		path = (dot > 0) ? (filen.Left(dot) + _T(".lrc")) : (filen + _T(".lrc"));
	}
	CFileDialog fd(FALSE, _T("lrc"), path,
		OFN_OVERWRITEPROMPT | OFN_HIDEREADONLY | OFN_ENABLESIZING,
		_T("Lyrics (*.lrc)|*.lrc|All (*.*)|*.*||"), this);
	if (fd.DoModal() != IDOK) return;

	CString body;
	const int lastLine = og->lrcnum - 1;
	for (int i = 0; i < lastLine; ++i) {
		if (og->lrc[i] == _T("...")) continue;
		const DWORD t = og->lrctm[i];
		const int mm = (int)(t / 6000);
		const int rem = (int)(t % 6000);
		const int ss = rem / 100;
		const int xx = rem % 100;
		CString line;
		line.Format(_T("[%02d:%02d.%02d]%s\r\n"), mm, ss, xx, (LPCTSTR)og->lrc[i]);
		body += line;
	}
	try {
		CFile out;
		if (!out.Open(fd.GetPathName(), CFile::modeCreate | CFile::modeWrite | CFile::shareExclusive))
			throw 0;
		const unsigned char bom[] = { 0xEF, 0xBB, 0xBF };
		out.Write(bom, 3);
		CStringA utf8((LPCSTR)CW2A(body, CP_UTF8));
		if (utf8.GetLength() > 0)
			out.Write(utf8, utf8.GetLength());
		out.Close();
	}
	catch (...) {
		MessageBox(LL14(L"LRC の書き込みに失敗しました。", L"Failed to write LRC file.", L"Échec ecriture LRC.", L"Scrittura LRC non riuscita.", L"Error al escribir LRC.", L"LRC 저장 실패.", L"写入 LRC 失败。", L"فشل كتابة LRC.", L"Не удалось записать LRC.", L"LRC schreiben fehlgeschlagen.", L"Falha ao gravar LRC.", L"LRC schrijven mislukt.", L"Zapis LRC nie powiódł się.", L"LRC yazilamadi."), LL14(L"LRC", L"LRC", L"LRC", L"LRC", L"LRC", L"LRC", L"LRC", L"LRC", L"LRC", L"LRC", L"LRC", L"LRC", L"LRC", L"LRC"), MB_OK | MB_ICONWARNING);
		return;
	}
	MessageBox(LL14(L"LRC を保存しました。", L"LRC saved.", L"LRC enregistre.", L"LRC salvato.", L"LRC guardado.", L"LRC 저장됨.", L"LRC 已保存。", L"تم حفظ LRC.", L"LRC сохранён.", L"LRC gespeichert.", L"LRC salvo.", L"LRC opgeslagen.", L"Zapisano LRC.", L"LRC kaydedildi."), LL14(L"LRC", L"LRC", L"LRC", L"LRC", L"LRC", L"LRC", L"LRC", L"LRC", L"LRC", L"LRC", L"LRC", L"LRC", L"LRC", L"LRC"), MB_OK | MB_ICONINFORMATION);
}

void CMediaPlayerDlg::OnDeskLrcToggle()
{
	if (IsDesktopLyricsOpen()) {
		CloseDesktopLyricsIfOpen();
		savedata.deskLrcOn = 0;
	}
	else {
		OpenDesktopLyricsModeless(this);
		savedata.deskLrcOn = 1;
	}
	MpPersistSavedataQuick();
	UpdateDeskLrcBtnChrome();
}

void CMediaPlayerDlg::UpdateDeskLrcBtnChrome()
{
	if (!m_deskLrc.GetSafeHwnd()) return;
	// 実ウィンドウの有無だけを見る（閉じ処理中は deskLrcOn=0 でも HWND が残っているため）
	const BOOL on = IsDesktopLyricsOpen();
	m_deskLrc.SetWindowText(LL14(
		on ? L"窓●" : L"歌詞窓",
		on ? L"Win●" : L"Lyrics",
		on ? L"Par●" : L"Paroles",
		on ? L"Tes●" : L"Testi",
		on ? L"Let●" : L"Letra",
		on ? L"창●" : L"가사창",
		on ? L"窗●" : L"歌词窗",
		on ? L"ناف●" : L"كلمات",
		on ? L"Ок●" : L"Текст",
		on ? L"Fn●" : L"Text",
		on ? L"Jan●" : L"Letra",
		on ? L"Ven●" : L"Tekst",
		on ? L"Ok●" : L"Tekst",
		on ? L"Pen●" : L"Soz"));
	if (on)
		m_deskLrc.SetGradation(RGB(200, 255, 230), RGB(120, 220, 180), 0, TRUE);
	else
		m_deskLrc.SetGradation(RGB(235, 245, 255), RGB(190, 215, 245), 0, TRUE);
	m_deskLrc.Invalidate(FALSE);
}

void CMediaPlayerDlg::OnTagEdit()
{
	CCustomPopupMenu menu;
	menu.SetAeroMode(FALSE);
	menu.SetSkipChrome(TRUE);
	menu.AddCommand(1,
		LL14(L"選択曲のタグ編集", L"Edit selection", L"Éditer la sélection", L"Modifica selezione", L"Editar selección", L"선택 곡 편집", L"编辑所选", L"تحرير التحديد", L"Править выбор", L"Auswahl bearbeiten", L"Editar selecao", L"Selectie bewerken", L"Edytuj zaznaczenie", L"Secimi duzenle"),
		LL14(L"今選んでいる曲のタグを開きます。F2 と同じです。", L"Open tags for the current selection. Same as F2.", L"Ouvre les tags de la sélection. Comme F2.", L"Apre i tag della selezione. Come F2.", L"Abre las etiquetas de la selección. Igual que F2.", L"지금 고른 곡의 태그를 엽니다. F2 와 같습니다.", L"打开所选曲目的标签。与 F2 相同。", L"يفتح وسوم التحديد. مثل F2.", L"Открыть теги выбора. Как F2.", L"Tags der Auswahl öffnen. Wie F2.", L"Abre as tags da selecao. Igual a F2.", L"Tags van de selectie openen. Hetzelfde als F2.", L"Otwiera tagi zaznaczenia. Jak F2.", L"Secimin etiketlerini acar. F2 ile ayni."));
	menu.AddCommand(2,
		LL14(L"タグ一覧（ドロップで追加）", L"Tag grid (drop to add)", L"Grille de tags (deposer)", L"Griglia tag (trascina)", L"Tabla de etiquetas (soltar)", L"태그 목록 (드롭으로 추가)", L"标签表（拖入添加）", L"جدول الوسوم (أفلت للإضافة)", L"Сетка тегов (перетащите)", L"Tag-Tabelle (ablegen)", L"Grelha de tags (largar)", L"Tagtabel (neerzetten)", L"Tabela tagów (upusc)", L"Etiket tablosu (birak)"),
		LL14(L"プレイリストとは別に、右クリックで型や連番やジャケットをまとめて直します。", L"A grid apart from the playlist. Right-click for patterns, numbers, and covers.", L"Une grille hors liste. Clic droit pour modele, numéros et pochettes.", L"Una griglia fuori playlist. Clic destro per modello, numeri e copertine.", L"Una tabla fuera de la lista. Clic derecho para patron, números y portadas.", L"재생목록과 별개로, 오른쪽 클릭으로 형식·번호·재킷을 한꺼번에 고칩니다.", L"与播放列表分开。右键可改格式、编号和封面。", L"جدول خارج القائمة. النقرة اليمنى للنمط والترقيم والغلاف.", L"Таблица вне плейлиста. Правый щелчок — шаблон, номера, обложки.", L"Tabelle ausserhalb der Playlist. Rechtsklick für Muster, Nummern, Cover.", L"Uma grelha fora da lista. Clique direito para padrao, números e capas.", L"Een tabel los van de afspeellijst. Rechtsklik voor patroon, nummers en hoezen.", L"Tabela poza playlista. Prawy przycisk: wzor, numery, okladki.", L"Çalma listesinden ayri tablo. Sag tik: kalip, numara, kapak."));
	CRect r;
	if (m_botTag.GetSafeHwnd()) m_botTag.GetWindowRect(&r);
	else GetWindowRect(&r);
	const UINT cmd = menu.Track(CPoint(r.left, r.top), this);
	if (cmd == 1) OpenTagEditForSelection();
	else if (cmd == 2) OpenTagGrid();
}

void CMediaPlayerDlg::OpenTagGrid()
{
	std::vector<CString> paths;
	if (pl && pl->pc && ::IsWindow(m_list.GetSafeHwnd())) {
		for (int d = -1; (d = m_list.GetNextItem(d, LVNI_SELECTED)) != -1; ) {
			const int pc = MpDispToPc(this, d);
			if (pc < 0 || pc >= pl->playcnt) continue;
			CString p = PlPhysicalMediaPath(pl->pc[pc].fol);
			if (p.IsEmpty()) p = pl->pc[pc].fol;
			if (!p.IsEmpty()) paths.push_back(p);
		}
	}
	CTagGridDlg dlg(this);
	dlg.Seed(paths);
	dlg.DoModal();
	RefreshList(TRUE);
}
void CMediaPlayerDlg::OnTagBatch() { OpenTagBatchForSelection(); }

void CMediaPlayerDlg::OnJacketReloadAlt()
{
	extern CString filen;
	if (!og || filen.IsEmpty()) return;
	PlJakDiskForget(filen);
	og->LoadJacket(filen);
	InvalidateSidePanels();
	InvalidateRect(&m_bannerRect, FALSE);
}

void CMediaPlayerDlg::OnJacketPickCover()
{
	extern CString filen;
	if (!og || filen.IsEmpty()) return;
	CString dir = filen;
	const int slash = max(dir.ReverseFind(_T('\\')), dir.ReverseFind(_T('/')));
	if (slash > 0) dir = dir.Left(slash + 1);
	else dir.Empty();
	CFileDialog fd(TRUE, _T("jpg"), dir + _T("cover.jpg"),
		OFN_FILEMUSTEXIST | OFN_HIDEREADONLY,
		_T("Images (*.jpg;*.jpeg;*.png;*.bmp)|*.jpg;*.jpeg;*.png;*.bmp|All|*.*||"), this);
	if (fd.DoModal() != IDOK) return;
	if (!og->img.IsNull()) og->img.Destroy();
	if (SUCCEEDED(og->img.Load(fd.GetPathName())) && !og->img.IsNull()) {
		og->jx = og->img.GetWidth();
		og->jy = og->img.GetHeight();
		og->jxy = (og->jy > 0) ? ((double)og->jx / (double)og->jy) : 1.0;
	}
	InvalidateSidePanels();
	InvalidateRect(&m_bannerRect, FALSE);
}

void CMediaPlayerDlg::OnExportAb()
{
	// 旧実装はグローバルに範囲だけ置いて未消費だった。即 A-B WAV 書き出しへ。
	OnExportAbNow();
}

void CMediaPlayerDlg::OnAbPackExport()
{
	if (!og || !pl || !pl->pc) return;
	const int pc = GetSelectedPcIndex();
	if (pc < 0 || pc >= pl->playcnt) return;
	playlistdata0& item = pl->pc[pc];

	struct MpSeg { int start; int end; } segs[16];
	int nSeg = 0;
	if (m_abApos >= 0 && m_abBpos > m_abApos && nSeg < 16) {
		segs[nSeg].start = m_abApos;
		segs[nSeg].end = m_abBpos;
		nSeg++;
	}

	ProAudio_SetCurrentSongKey(MpCurListName(), item.fol, item.sub, item.ret2);
	ProAudio_CueLoadForCurrent();
	int cueFrames[PRO_CUE_MAX];
	int cueN = 0;
	for (int i = 0; i < ProAudio_CueCount() && cueN < PRO_CUE_MAX; ++i) {
		ProCue c;
		if (ProAudio_CueGet(i, c) && c.frame >= 0)
			cueFrames[cueN++] = c.frame;
	}
	for (int i = 0; i < cueN - 1; ++i) {
		for (int j = i + 1; j < cueN; ++j) {
			if (cueFrames[j] < cueFrames[i]) {
				const int t = cueFrames[i]; cueFrames[i] = cueFrames[j]; cueFrames[j] = t;
			}
		}
	}
	int endHz = wavbit_sample_Hz > 0 ? wavbit_sample_Hz : 44100;
	int endDefault = item.loop2 > 0 ? (item.loop1 + item.loop2) : (item.time > 0 ? item.time * endHz : 0);
	if (endDefault <= 0) endDefault = endHz * 300;
	for (int i = 0; i < cueN && nSeg < 16; ++i) {
		segs[nSeg].start = cueFrames[i];
		segs[nSeg].end = (i + 1 < cueN) ? cueFrames[i + 1] : endDefault;
		if (segs[nSeg].end > segs[nSeg].start) nSeg++;
	}
	if (nSeg <= 0) {
		MessageBox(LL14(L"A-B またはキューがありません。", L"No A-B or cues to export.", L"Pas de plage A-B ou cues.", L"Nessun A-B o cue.", L"Sin A-B o cues.", L"A-B 또는 큐 없음.", L"无 A-B 或标记。", L"لا A-B أو cues.", L"Нет A-B или cue.", L"Kein A-B oder Cues.", L"Sem A-B ou cues.", L"Geen A-B of cues.", L"Brak A-B lub cue.", L"A-B veya cue yok."), LL14(L"書き出しパック", L"Export pack", L"Pack export", L"Pacchetto export", L"Paquete export", L"내보내기 팩", L"导出包", L"حزمة تصدير", L"Пакет экспорта", L"Export-Paket", L"Pacote export", L"Exportpakket", L"Pakiet eksportu", L"Disa aktarma paketi"), MB_OK);
		return;
	}

	CString path = item.fol;
	int dot = path.ReverseFind(_T('.'));
	CString stem = (dot > 0) ? path.Left(dot) : path;
	BOOL ok = TRUE;
	BOOL overwriteAsked = FALSE;
	BOOL overwriteAll = TRUE;
	for (int i = 0; i < nSeg; ++i) {
		WavExportOptions opts = {};
		opts.startFrame = segs[i].start;
		opts.endFrame = segs[i].end;
		CString out;
		out.Format(_T("%s_seg%02d.wav"), (LPCTSTR)stem, i + 1);
		if (PathFileExists(out)) {
			if (!overwriteAsked) {
				overwriteAsked = TRUE;
				CString ask;
				ask.Format(LL14(L"既存の区間 WAV があります。上書きしますか？\n例: %s", L"Segment WAV files already exist. Overwrite?\nE.g. %s", L"Des WAV de segments existent. Ecraser ?\nEx. %s", L"WAV segmenti gia presenti. Sovrascrivere?\nEs. %s", L"Ya hay WAV de segmentos. ¿Sobrescribir?\nEj. %s", L"구간 WAV가 이미 있습니다. 덮어쓸까요?\n예: %s", L"已有区间 WAV。要覆盖吗？\n例: %s", L"ملفات WAV للمقاطع موجودة. هل تريد الاستبدال؟\nمثال: %s", L"Файлы сегментов уже есть. Перезаписать?\nНапр. %s", L"Segment-WAVs existieren bereits. Ueberschreiben?\nZ.B. %s", L"WAVs de segmentos ja existem. Sobrescrever?\nEx. %s", L"Segment-WAVs bestaan al. Overschrijven?\nBv. %s", L"Pliki segmentow juz istnieja. Nadpisac?\nNp. %s", L"Bölüm WAV dosyaları var. Üzerine yazılsın mi?\nOrn. %s"), (LPCTSTR)out);
				overwriteAll = (MessageBox(ask, LL14(L"書き出しパック", L"Export pack", L"Pack export", L"Pacchetto export", L"Paquete export", L"내보내기 팩", L"导出包", L"حزمة تصدير", L"Пакет экспорта", L"Export-Paket", L"Pacote export", L"Exportpakket", L"Pakiet eksportu", L"Disa aktarma paketi"), MB_YESNO | MB_ICONQUESTION) == IDYES);
			}
			if (!overwriteAll) continue;
		}
		ok = og->ExportToWav(&item, out, 1, &opts, TRUE) && ok;
	}
	CString msg;
	msg.Format(LL14(L"%d 区間を書き出しました。", L"Exported %d segments.", L"%d segments exportes.", L"%d segmenti esportati.", L"%d segmentos exportados.", L"%d 구간 내보냄.", L"已导出 %d 段。", L"%d مقاطع.", L"Экспорт %d сегм.", L"%d Segmente exportiert.", L"%d segmentos.", L"%d segmenten.", L"Wyeksportowano %d.", L"%d bolum disa aktarildi."), nSeg);
	MessageBox(msg, ok ? CString(LL14(L"書き出しパック", L"Export pack", L"Pack export", L"Pacchetto export", L"Paquete export", L"내보내기 팩", L"导出包", L"حزمة تصدير", L"Пакет экспорта", L"Export-Paket", L"Pacote export", L"Exportpakket", L"Pakiet eksportu", L"Disa aktarma paketi")) : CString(LL14(L"書き出しパック", L"Export pack", L"Pack export", L"Pacchetto export", L"Paquete export", L"내보내기 팩", L"导出包", L"حزمة تصدير", L"Пакет экспорта", L"Export-Paket", L"Pacote export", L"Exportpakket", L"Pakiet eksportu", L"Disa aktarma paketi")), ok ? MB_OK : MB_OK | MB_ICONWARNING);
}

void CMediaPlayerDlg::OnNormBatch()
{
	if (!og || !pl || !pl->pc) return;
	int pcs[256];
	int nPc = 0;
	for (int d = -1; (d = m_list.GetNextItem(d, LVNI_SELECTED)) != -1 && nPc < 256; ) {
		const int pc = MpDispToPc(this, d);
		if (pc >= 0 && pc < pl->playcnt) pcs[nPc++] = pc;
	}
	if (nPc == 0) {
		const int one = GetSelectedPcIndex();
		if (one >= 0) pcs[nPc++] = one;
	}
	if (nPc <= 0) return;

	const int rgModeBak = savedata.pro_rg_mode;
	const int rgTargetBak = savedata.pro_rg_target;
	const int limitBak = savedata.pro_export_limit;
	savedata.pro_rg_mode = 1;
	savedata.pro_rg_target = savedata.mpNormTargetLufs;
	savedata.pro_export_limit = 1;

	BOOL ok = TRUE;
	BOOL overwriteAsked = FALSE;
	BOOL overwriteAll = TRUE;
	for (int i = 0; i < nPc; ++i) {
		playlistdata0& item = pl->pc[pcs[i]];
		ProAudio_SetCurrentSongKey(MpCurListName(), item.fol, item.sub, item.ret2);
		ProSongExtra ex;
		const BOOL hadRg = ProAudio_GetExtra(MpCurListName(), item.fol, item.sub, item.ret2, ex) && ex.rgValid;
		CString path = item.fol;
		const int dot = path.ReverseFind(_T('.'));
		const CString out = (dot > 0) ? (path.Left(dot) + _T("_norm.wav")) : (path + _T("_norm.wav"));
		if (PathFileExists(out)) {
			if (!overwriteAsked) {
				overwriteAsked = TRUE;
				CString ask;
				ask.Format(LL14(L"%s など既存の正規化 WAV を上書きしますか？", L"Overwrite existing normalized WAVs such as %s?", L"Ecraser les WAV normalises existants (ex. %s) ?", L"Sovrascrivere i WAV normalizzati esistenti (es. %s)?", L"¿Sobrescribir WAV normalizados existentes (ej. %s)?", L"기존 정규화 WAV를 덮어쓸까요? (예: %s)", L"是否覆盖已有的标准化 WAV（如 %s）？", L"هل تريد استبدال ملفات WAV المطبّعة الموجودة (مثل %s)؟", L"Перезаписать существующие нормализованные WAV (напр. %s)?", L"Vorhandene normalisierte WAVs ueberschreiben (z.B. %s)?", L"Sobrescrever WAVs normalizados existentes (ex. %s)?", L"Bestaande genormaliseerde WAVs overschrijven (bv. %s)?", L"Nadpisac istniejace znormalizowane WAV (np. %s)?", L"Mevcut normalize edilmiş WAV uzerine yazılsın mi (orn. %s)?"), (LPCTSTR)out);
				overwriteAll = (MessageBox(ask, LL14(L"ノーマライズ", L"Normalize", L"Normaliser", L"Normalizza", L"Normalizar", L"정규화", L"标准化", L"تطبيع", L"Нормализация", L"Normalisieren", L"Normalizar", L"Normaliseren", L"Normalizuj", L"Normalleştir"), MB_YESNO | MB_ICONQUESTION) == IDYES);
			}
			if (!overwriteAll) continue;
		}
		if (!hadRg) {
			// 計測パスは最終名に書かない（失敗時に未正規化ファイルが残るのを防ぐ）
			const CString tmp = (dot > 0) ? (path.Left(dot) + _T("_normscan.tmp.wav")) : (path + _T("_normscan.tmp.wav"));
			ProAudio_LoudnessReset();
			ok = og->ExportToWav(&item, tmp, 1, NULL, FALSE) && ok;
			ProAudio_LoudnessCommitCurrentSong();
			::DeleteFile(tmp);
		}
		ok = og->ExportToWav(&item, out, 1, NULL, TRUE) && ok;
	}
	savedata.pro_rg_mode = rgModeBak;
	savedata.pro_rg_target = rgTargetBak;
	savedata.pro_export_limit = limitBak;

	MessageBox(ok
		? CString(LL14(L"LUFS 正規化書き出しが完了しました。", L"Batch LUFS export finished.", L"Export LUFS termine.", L"Export LUFS completato.", L"Exportacion LUFS lista.", L"LUFS 정규화 완료.", L"LUFS 批量导出完成。", L"اكتمل تصدير LUFS.", L"Пакетный экспорт LUFS готов.", L"Batch-LUFS-Export fertig.", L"Exportacao LUFS concluida.", L"Batch LUFS klaar.", L"Normalizacja LUFS zakonczona.", L"LUFS toplu aktarim bitti."))
		: CString(LL14(L"一部の書き出しに失敗しました。", L"Some exports failed.", L"Certains exports ont echoue.", L"Alcune esportazioni fallite.", L"Algunas exportaciones fallaron.", L"일부 내보내기 실패.", L"部分导出失败。", L"فشل بعض التصدير.", L"Часть экспорта не удалась.", L"Einige Exporte fehlgeschlagen.", L"Algumas exportacoes falharam.", L"Sommige exports mislukt.", L"Czesc eksportow nieudana.", L"Bazi disa aktarimlar başarısız.")),
		_T("Normalize batch"), ok ? MB_OK : MB_OK | MB_ICONWARNING);
}

static CString MpMbUtf8TopField(const CStringA& obj, LPCSTR key)
{
	// ネスト内の同名キーを拾わない（releases[].title / track.title 対策）
	CStringA raw = ExtractValueFromBlock(obj, CStringA(key), true);
	if (raw.IsEmpty()) return _T("");
	raw = UnescapeJsonUnicode(raw);
	return CString(CA2T(raw, CP_UTF8));
}

static int MpMbJsonObjectEnd(const CStringA& json, int objStart)
{
	const char* p = json.GetString();
	const int len = json.GetLength();
	if (objStart < 0 || objStart >= len || p[objStart] != '{') return -1;
	int depth = 0;
	bool inQuote = false;
	for (int k = objStart; k < len; ++k) {
		const char c = p[k];
		if (c == '"') {
			int bs = 0;
			for (int j = k - 1; j >= 0 && p[j] == '\\'; --j) ++bs;
			if ((bs % 2) == 0) inQuote = !inQuote;
			continue;
		}
		if (inQuote) continue;
		if (c == '{') depth++;
		else if (c == '}') {
			depth--;
			if (depth == 0) return k;
		}
	}
	return -1;
}

static CString MpMbLuceneQuote(CString s)
{
	s.Trim();
	s.Replace(_T("\\"), _T("\\\\"));
	s.Replace(_T("\""), _T("\\\""));
	return s;
}

static CString MpMbStripAnimeSuffix(CString title)
{
	title.Trim();
	if (title.IsEmpty()) return title;
	// ファイル名に多い「作品名OP/ED」は MB にそのまま無いことが多い
	static const TCHAR* kSuf[] = {
		_T("オープニング"), _T("エンディング"), _T("オープニングテーマ"), _T("エンディングテーマ"),
		_T("主題歌"), _T("挿入歌"), _T("挿入曲"), _T("イメージソング"),
		_T("opening"), _T("ending"), _T("opening theme"), _T("ending theme"),
		_T("OPテーマ"), _T("EDテーマ"), _T("OP曲"), _T("ED曲"),
		_T("OP"), _T("ED"), _T("IN"), _T("inst"), _T("Instrumental"),
	};
	CString low = title;
	low.MakeLower();
	for (int i = 0; i < (int)(sizeof(kSuf) / sizeof(kSuf[0])); ++i) {
		CString s = kSuf[i];
		CString sl = s; sl.MakeLower();
		if (low.GetLength() > sl.GetLength() && low.Right(sl.GetLength()) == sl) {
			CString t = title.Left(title.GetLength() - s.GetLength());
			t.TrimRight(_T(" 　-_~〜・:：()（）[]【】"));
			t.Trim();
			if (t.GetLength() >= 2)
				return t;
		}
	}
	return title;
}

static CString MpMbCleanSearchTitle(CString title)
{
	title.Trim();
	// パス葉だけ
	const int slashL = title.ReverseFind(_T('\\'));
	const int slashR = title.ReverseFind(_T('/'));
	const int slash = (slashL > slashR) ? slashL : slashR;
	if (slash >= 0 && slash + 1 < title.GetLength())
		title = title.Mid(slash + 1);
	// 拡張子除去
	const int dot = title.ReverseFind(_T('.'));
	if (dot > 0) {
		CString ext = title.Mid(dot + 1);
		ext.MakeLower();
		if (ext == _T("mp3") || ext == _T("flac") || ext == _T("ogg") || ext == _T("wav")
			|| ext == _T("m4a") || ext == _T("aac") || ext == _T("wma") || ext == _T("opus")
			|| ext == _T("aiff") || ext == _T("aif") || ext == _T("wv"))
			title = title.Left(dot);
	}
	// 先頭の曲番 "01 - " / "01." / "1 "
	int i = 0;
	while (i < title.GetLength() && title[i] >= _T('0') && title[i] <= _T('9')) ++i;
	if (i > 0 && i < title.GetLength()) {
		TCHAR c = title[i];
		if (c == _T('.') || c == _T('-') || c == _T('_') || c == _T(' ') || c == _T(')')) {
			while (i < title.GetLength() && (title[i] == _T('.') || title[i] == _T('-')
				|| title[i] == _T('_') || title[i] == _T(' ') || title[i] == _T(')')))
				++i;
			if (i < title.GetLength())
				title = title.Mid(i);
		}
	}
	title.Trim();
	return title;
}

static BOOL MpMbIsUselessArtist(const CString& artist)
{
	if (artist.IsEmpty()) return TRUE;
	CString a = artist;
	a.Trim();
	a.MakeLower();
	return a == _T("various artists") || a == _T("various") || a == _T("va")
		|| a == _T("unknown") || a == _T("unknown artist") || a == _T("アーティスト未設定");
}

static CStringA MpMbHttpGet(const CString& query)
{
	CString url;
	url.Format(_T("https://musicbrainz.org/ws/2/recording?query=%s&fmt=json&limit=10"),
		(LPCTSTR)UrlEncode(query));
	return HttpGet(url, kMusicBrainzAgent, _T("Accept: application/json\r\n"), 20000);
}

struct MpMbHit {
	CString title;
	CString artist;
	CString album;
};
enum { kMpMbHitMax = 12 };

static BOOL MpMbHitDup(const MpMbHit* hits, int nHits, const CString& t, const CString& art)
{
	for (int i = 0; i < nHits; ++i) {
		if (hits[i].title.CompareNoCase(t) == 0 && hits[i].artist.CompareNoCase(art) == 0)
			return TRUE;
	}
	return FALSE;
}

// nHits は呼び出し側が初期化。既存候補へ追記（重複スキップ）
static BOOL MpMbParseHitsAll(const CStringA& resp, MpMbHit* hits, int& nHits)
{
	if (!hits) return FALSE;
	int recPos = resp.Find("\"recordings\"");
	if (recPos < 0) return FALSE;
	int arrayStart = resp.Find('[', recPos);
	if (arrayStart < 0) return FALSE;
	int i = arrayStart + 1;
	while (i < resp.GetLength() && (resp[i] == ' ' || resp[i] == '\n' || resp[i] == '\r' || resp[i] == '\t'))
		++i;
	if (i < resp.GetLength() && resp[i] == ']')
		return TRUE;

	int scan = arrayStart + 1;
	while (nHits < kMpMbHitMax) {
		const int objStart = resp.Find('{', scan);
		if (objStart < 0) break;
		const int objEnd = MpMbJsonObjectEnd(resp, objStart);
		if (objEnd < 0) break;
		scan = objEnd + 1;
		CStringA block = resp.Mid(objStart, objEnd - objStart + 1);
		CString t = MpMbUtf8TopField(block, "title");
		if (t.IsEmpty()) continue;

		CString art;
		int ap = block.Find("\"artist-credit\"");
		if (ap >= 0) {
			int arr = block.Find('[', ap);
			if (arr >= 0) {
				int creditObj = block.Find('{', arr);
				if (creditObj >= 0) {
					int creditEnd = MpMbJsonObjectEnd(block, creditObj);
					if (creditEnd > creditObj) {
						CStringA credit = block.Mid(creditObj, creditEnd - creditObj + 1);
						art = MpMbUtf8TopField(credit, "name");
						if (art.IsEmpty()) {
							int artistKey = credit.Find("\"artist\"");
							if (artistKey >= 0) {
								int aObj = credit.Find('{', artistKey);
								if (aObj >= 0) {
									int aEnd = MpMbJsonObjectEnd(credit, aObj);
									if (aEnd > aObj)
										art = MpMbUtf8TopField(credit.Mid(aObj, aEnd - aObj + 1), "name");
								}
							}
						}
					}
				}
			}
		}
		if (MpMbHitDup(hits, nHits, t, art)) continue;
		CString alb;
		int rp = block.Find("\"releases\"");
		if (rp >= 0) {
			int relArr = block.Find('[', rp);
			int relObj = (relArr >= 0) ? block.Find('{', relArr) : -1;
			if (relObj >= 0) {
				int relEnd = MpMbJsonObjectEnd(block, relObj);
				if (relEnd > relObj)
					alb = MpMbUtf8TopField(block.Mid(relObj, relEnd - relObj + 1), "title");
			}
		}
		hits[nHits].title = t;
		hits[nHits].artist = art;
		hits[nHits].album = alb;
		nHits++;
	}
	return TRUE;
}

// 「ゆるゆりOP」等: Wikipedia 主題歌欄から正式曲名を拾う
static void MpMbAddThemeTitle(CString* out, int& n, int maxOut, CString t)
{
	t.Trim();
	t.Replace(_T("[["), _T(""));
	t.Replace(_T("]]"), _T(""));
	const int pipe = t.Find(_T('|'));
	if (pipe >= 0) t = t.Mid(pipe + 1);
	t.Trim();
	if (t.GetLength() < 2 || t.GetLength() > 80) return;
	if (t.Find(_T("{{")) >= 0 || t.Find(_T("http")) >= 0) return;
	for (int i = 0; i < n; ++i) {
		if (out[i].CompareNoCase(t) == 0) return;
	}
	if (n < maxOut) out[n++] = t;
}

static int MpMbWikiThemeSongs(const CString& workTitle, CString* out, int maxOut)
{
	if (!out || maxOut <= 0 || workTitle.IsEmpty()) return 0;
	CString url;
	url.Format(_T("https://ja.wikipedia.org/w/api.php?action=parse&page=%s&prop=wikitext&format=json&formatversion=2&redirects=1"),
		(LPCTSTR)UrlEncode(workTitle));
	CStringA resp = HttpGet(url, kMusicBrainzAgent, _T("Accept: application/json\r\n"), 15000);
	if (resp.IsEmpty()) return 0;
	CStringA wtUtf8 = ExtractJsonStringSimple(resp, "wikitext");
	if (wtUtf8.IsEmpty()) return 0;
	CString wt = CString(CA2T(wtUtf8, CP_UTF8));
	int n = 0;
	static const TCHAR* kKeys[] = {
		_T("オープニングテーマ"), _T("エンディングテーマ"), _T("オープニング"), _T("エンディング"),
		_T("主題歌"), _T("OPテーマ"), _T("EDテーマ"), _T("OP"), _T("ED"),
	};
	for (int k = 0; k < (int)(sizeof(kKeys) / sizeof(kKeys[0])); ++k) {
		const CString key = kKeys[k];
		int pos = 0;
		while (n < maxOut) {
			pos = wt.Find(key, pos);
			if (pos < 0) break;
			const int from = pos;
			const int to = min(wt.GetLength(), from + 220);
			CString win = wt.Mid(from, to - from);
			pos = from + (int)_tcslen(kKeys[k]);
			for (int qi = 0; qi < win.GetLength() && n < maxOut; ++qi) {
				const TCHAR oq = win[qi];
				TCHAR cq = 0;
				if (oq == 0x300C) cq = 0x300D; // 「」
				else if (oq == 0x300E) cq = 0x300F; // 『』
				else continue;
				const int qe = win.Find(cq, qi + 1);
				if (qe <= qi + 1) continue;
				MpMbAddThemeTitle(out, n, maxOut, win.Mid(qi + 1, qe - qi - 1));
				qi = qe;
			}
		}
	}
	return n;
}

class CMpMbPickDlg : public CCustomBlurDialogBase
{
public:
	MpMbHit* m_hits;
	int m_nHits;
	int m_sel;
	CCustomListCtrl m_lc;
	CCustomStandardButton m_apply, m_cancel;
	CMpMbPickDlg(CWnd* p, MpMbHit* hits, int n)
		: CCustomBlurDialogBase(IDD_MP_MBPICK, p), m_hits(hits), m_nHits(n), m_sel(-1) {}
	virtual void DoDataExchange(CDataExchange* pDX)
	{
		CCustomBlurDialogBase::DoDataExchange(pDX);
		DDX_Control(pDX, IDC_MMP_LIST, m_lc);
		DDX_Control(pDX, IDC_MMP_APPLY, m_apply);
		DDX_Control(pDX, IDC_MMP_CANCEL, m_cancel);
	}
	virtual BOOL OnInitDialog()
	{
		CCustomBlurDialogBase::OnInitDialog();
		CCC_BringDialogToForeground(this);
		SetWindowText(LL14(L"MusicBrainz 候補", L"MusicBrainz candidates", L"Candidats MusicBrainz", L"Candidati MusicBrainz", L"Candidatos MusicBrainz", L"MusicBrainz 후보", L"MusicBrainz 候选", L"مرشحات MusicBrainz", L"Кандидаты MusicBrainz", L"MusicBrainz-Treffer", L"Candidatos MusicBrainz", L"MusicBrainz-kandidaten", L"Kandydaci MusicBrainz", L"MusicBrainz adaylari"));
		SetDlgItemText(IDC_MMP_APPLY, LL14(L"適用", L"Apply", L"Appliquer", L"Applica", L"Aplicar", L"적용", L"应用", L"تطبيق", L"Применить", L"Anwenden", L"Aplicar", L"Toepassen", L"Zastosuj", L"Uygula"));
		SetDlgItemText(IDC_MMP_CANCEL, LL14(L"キャンセル", L"Cancel", L"Annuler", L"Annulla", L"Cancelar", L"취소", L"取消", L"إلغاء", L"Отмена", L"Abbrechen", L"Cancelar", L"Annuleren", L"Anuluj", L"Iptal"));
		m_apply.SetGradation(RGB(220, 245, 230), RGB(160, 220, 180), 0, TRUE);
		m_cancel.SetGradation(RGB(235, 235, 240), RGB(200, 200, 210), 0, TRUE);
		m_lc.SetExtendedStyle(m_lc.GetExtendedStyle() | LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP);
		m_lc.InsertColumn(0, _T("#"), LVCFMT_RIGHT, 28);
		m_lc.InsertColumn(1, LL14(L"タイトル", L"Title", L"Titre", L"Titolo", L"Título", L"제목", L"标题", L"العنوان", L"Название", L"Titel", L"Título", L"Titel", L"Tytul", L"Baslik"), LVCFMT_LEFT, 180);
		m_lc.InsertColumn(2, LL14(L"アーティスト", L"Artist", L"Artiste", L"Artista", L"Artista", L"아티스트", L"艺术家", L"الفنان", L"Исполнитель", L"Interpret", L"Artista", L"Artiest", L"Artysta", L"Sanatci"), LVCFMT_LEFT, 140);
		m_lc.InsertColumn(3, LL14(L"アルバム", L"Album", L"Album", L"Album", L"Album", L"앨범", L"专辑", L"الألبوم", L"Альбом", L"Album", L"Album", L"Album", L"Album", L"Album"), LVCFMT_LEFT, 140);
		for (int i = 0; i < m_nHits; ++i) {
			CString num; num.Format(_T("%d"), i + 1);
			const int row = m_lc.InsertItem(i, num);
			m_lc.SetItemText(row, 1, m_hits[i].title);
			m_lc.SetItemText(row, 2, m_hits[i].artist);
			m_lc.SetItemText(row, 3, m_hits[i].album);
			m_lc.SetItemData(row, (DWORD_PTR)i);
		}
		if (m_nHits > 0) {
			m_lc.SetItemState(0, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
			m_sel = 0;
		}
		return TRUE;
	}
	afx_msg void OnApply()
	{
		POSITION pos = m_lc.GetFirstSelectedItemPosition();
		if (!pos) { EndDialog(IDCANCEL); return; }
		m_sel = (int)m_lc.GetItemData(m_lc.GetNextSelectedItem(pos));
		EndDialog(IDOK);
	}
	afx_msg void OnCancelBtn() { EndDialog(IDCANCEL); }
	afx_msg void OnDblClk(NMHDR*, LRESULT* p) { *p = 0; OnApply(); }
	DECLARE_MESSAGE_MAP()
};

BEGIN_MESSAGE_MAP(CMpMbPickDlg, CCustomBlurDialogBase)
	ON_BN_CLICKED(IDC_MMP_APPLY, OnApply)
	ON_BN_CLICKED(IDC_MMP_CANCEL, OnCancelBtn)
	ON_NOTIFY(NM_DBLCLK, IDC_MMP_LIST, OnDblClk)
END_MESSAGE_MAP()

static BOOL MpMbParseHits(const CStringA& resp, CString& pickTitle, CString& pickArtist, CString& pickAlbum, int& hits)
{
	hits = 0;
	pickTitle.Empty(); pickArtist.Empty(); pickAlbum.Empty();
	int recPos = resp.Find("\"recordings\"");
	if (recPos < 0) return FALSE;
	int arrayStart = resp.Find('[', recPos);
	if (arrayStart < 0) return FALSE;
	int i = arrayStart + 1;
	while (i < resp.GetLength() && (resp[i] == ' ' || resp[i] == '\n' || resp[i] == '\r' || resp[i] == '\t'))
		++i;
	if (i < resp.GetLength() && resp[i] == ']')
		return TRUE; // 空配列=一致なし（解析失敗ではない）

	int scan = arrayStart + 1;
	while (hits < 5) {
		const int objStart = resp.Find('{', scan);
		if (objStart < 0) break;
		const int objEnd = MpMbJsonObjectEnd(resp, objStart);
		if (objEnd < 0) break;
		scan = objEnd + 1;
		CStringA block = resp.Mid(objStart, objEnd - objStart + 1);
		CString t = MpMbUtf8TopField(block, "title");
		if (t.IsEmpty()) continue;

		CString art;
		int ap = block.Find("\"artist-credit\"");
		if (ap >= 0) {
			int arr = block.Find('[', ap);
			if (arr >= 0) {
				int creditObj = block.Find('{', arr);
				if (creditObj >= 0) {
					int creditEnd = MpMbJsonObjectEnd(block, creditObj);
					if (creditEnd > creditObj) {
						CStringA credit = block.Mid(creditObj, creditEnd - creditObj + 1);
						art = MpMbUtf8TopField(credit, "name");
						if (art.IsEmpty()) {
							int artistKey = credit.Find("\"artist\"");
							if (artistKey >= 0) {
								int aObj = credit.Find('{', artistKey);
								if (aObj >= 0) {
									int aEnd = MpMbJsonObjectEnd(credit, aObj);
									if (aEnd > aObj)
										art = MpMbUtf8TopField(credit.Mid(aObj, aEnd - aObj + 1), "name");
								}
							}
						}
					}
				}
			}
		}
		CString alb;
		int rp = block.Find("\"releases\"");
		if (rp >= 0) {
			int relArr = block.Find('[', rp);
			int relObj = (relArr >= 0) ? block.Find('{', relArr) : -1;
			if (relObj >= 0) {
				int relEnd = MpMbJsonObjectEnd(block, relObj);
				if (relEnd > relObj)
					alb = MpMbUtf8TopField(block.Mid(relObj, relEnd - relObj + 1), "title");
			}
		}
		if (hits == 0) {
			pickTitle = t; pickArtist = art; pickAlbum = alb;
		}
		hits++;
	}
	return TRUE;
}

void CMediaPlayerDlg::OnMbAutotag()
{
	if (!pl || !pl->pc) return;
	const int pc = GetSelectedPcIndex();
	if (pc < 0 || pc >= pl->playcnt) return;
	playlistdata0& item = pl->pc[pc];

	FileTagFields tags;
	ReadFileTagFields(item.fol, tags);
	CString title = tags.title.IsEmpty() ? item.name : tags.title;
	CString artist = tags.artist.IsEmpty() ? item.art : tags.artist;
	title = MpMbCleanSearchTitle(title);
	artist.Trim();
	if (title.IsEmpty()) {
		MessageBox(LL14(L"タイトルがありません。", L"No title to search.", L"Pas de titre.", L"Nessun titolo.", L"Sin título.", L"제목 없음.", L"无标题。", L"لا عنوان.", L"Нет названия.", L"Kein Titel.", L"Sem título.", L"Geen titel.", L"Brak tytulu.", L"Baslik yok."), LL14(L"MusicBrainz", L"MusicBrainz", L"MusicBrainz", L"MusicBrainz", L"MusicBrainz", L"MusicBrainz", L"MusicBrainz", L"MusicBrainz", L"MusicBrainz", L"MusicBrainz", L"MusicBrainz", L"MusicBrainz", L"MusicBrainz", L"MusicBrainz"), MB_OK);
		return;
	}

	// MusicBrainz レート制限（1 req/sec）
	static DWORD s_mbLast = 0;
	{
		const DWORD now = GetTickCount();
		if (s_mbLast && now - s_mbLast < 1100)
			Sleep(1100 - (now - s_mbLast));
		s_mbLast = GetTickCount();
	}

	CString q1;
	q1.Format(_T("recording:\"%s\""), (LPCTSTR)MpMbLuceneQuote(title));
	const BOOL useArtist = !MpMbIsUselessArtist(artist);
	if (useArtist) {
		CString a;
		a.Format(_T(" AND artist:\"%s\""), (LPCTSTR)MpMbLuceneQuote(artist));
		q1 += a;
	}

	MpMbHit hitBuf[kMpMbHitMax];
	int hits = 0;
	CStringA resp = MpMbHttpGet(q1);
	BOOL parsed = !resp.IsEmpty() && MpMbParseHitsAll(resp, hitBuf, hits);
	BOOL anyHttp = !resp.IsEmpty();

	auto mbWait = [&]() {
		const DWORD now = GetTickCount();
		if (s_mbLast && now - s_mbLast < 1100)
			Sleep(1100 - (now - s_mbLast));
		s_mbLast = GetTickCount();
	};

	auto mbQueryMerge = [&](const CString& q) {
		if (hits >= kMpMbHitMax || q.IsEmpty()) return;
		mbWait();
		resp = MpMbHttpGet(q);
		if (resp.IsEmpty()) return;
		anyHttp = TRUE;
		if (MpMbParseHitsAll(resp, hitBuf, hits))
			parsed = TRUE;
	};

	// アーティスト付きで空ならタイトルのみ
	if (hits == 0 && useArtist) {
		CString q2;
		q2.Format(_T("recording:\"%s\""), (LPCTSTR)MpMbLuceneQuote(title));
		mbQueryMerge(q2);
	}

	const CString stripped = MpMbStripAnimeSuffix(title);
	const BOOL animeSuffix = (stripped != title && !stripped.IsEmpty());

	// 「ゆるゆりOP」→ Wikipedia 主題歌から正式曲名（ゆりゆららららゆるゆり大事件 等）を先頭候補に
	if (animeSuffix && hits < kMpMbHitMax) {
		CString themes[8];
		const int nTheme = MpMbWikiThemeSongs(stripped, themes, 8);
		for (int ti = 0; ti < nTheme && hits < kMpMbHitMax; ++ti) {
			if (themes[ti].CompareNoCase(stripped) == 0) continue;
			CString qt;
			qt.Format(_T("recording:\"%s\""), (LPCTSTR)MpMbLuceneQuote(themes[ti]));
			mbQueryMerge(qt);
		}
	}

	if (animeSuffix)
		mbQueryMerge(CString(_T("recording:\"")) + MpMbLuceneQuote(stripped) + _T("\""));
	mbQueryMerge(stripped.IsEmpty() ? title : stripped);
	{
		CString q4;
		q4.Format(_T("release:\"%s\""), (LPCTSTR)MpMbLuceneQuote(stripped.IsEmpty() ? title : stripped));
		mbQueryMerge(q4);
	}

	if (!anyHttp) {
		MessageBox(LL14(L"MusicBrainz に接続できませんでした。", L"Could not reach MusicBrainz.", L"MusicBrainz injoignable.", L"MusicBrainz non raggiungibile.", L"No se pudo contactar MusicBrainz.", L"MusicBrainz 연결 실패.", L"无法连接 MusicBrainz。", L"تعذر الوصول.", L"MusicBrainz недоступен.", L"MusicBrainz nicht erreichbar.", L"MusicBrainz inacessivel.", L"MusicBrainz onbereikbaar.", L"Brak polaczenia z MusicBrainz.", L"MusicBrainz ulasilamadi."), LL14(L"MusicBrainz", L"MusicBrainz", L"MusicBrainz", L"MusicBrainz", L"MusicBrainz", L"MusicBrainz", L"MusicBrainz", L"MusicBrainz", L"MusicBrainz", L"MusicBrainz", L"MusicBrainz", L"MusicBrainz", L"MusicBrainz", L"MusicBrainz"), MB_OK | MB_ICONWARNING);
		return;
	}
	if (!parsed && hits <= 0) {
		MessageBox(LL14(L"タグ候補を解析できませんでした。", L"Could not parse tag candidates.", L"Analyse impossible.", L"Impossibile analizzare.", L"No se pudo analizar.", L"후보 파싱 실패.", L"无法解析候选。", L"تعذر التحليل.", L"Не удалось разобрать.", L"Analyse fehlgeschlagen.", L"Falha ao analisar.", L"Parseren mislukt.", L"Nie udalo sie odczytac.", L"Adaylar cozulemedi."), LL14(L"MusicBrainz", L"MusicBrainz", L"MusicBrainz", L"MusicBrainz", L"MusicBrainz", L"MusicBrainz", L"MusicBrainz", L"MusicBrainz", L"MusicBrainz", L"MusicBrainz", L"MusicBrainz", L"MusicBrainz", L"MusicBrainz", L"MusicBrainz"), MB_OK);
		return;
	}
	if (hits <= 0) {
		CString msg;
		msg.Format(LL14(L"一致する録音がありません。\n検索: %s", L"No matching recordings.\nQuery: %s", L"Aucun enregistrement.\nRequete: %s", L"Nessuna registrazione.\nQuery: %s", L"Sin coincidencias.\nConsulta: %s", L"일치 녹음 없음.\n검색: %s", L"无匹配录音。\n搜索: %s", L"لا تطابق.\nاستعلام: %s", L"Нет совпадений.\nЗапрос: %s", L"Keine Treffer.\nSuche: %s", L"Sem resultados.\nConsulta: %s", L"Geen matches.\nZoek: %s", L"Brak dopasowan.\nSzukaj: %s", L"Eslesme yok.\nArama: %s"),
			(LPCTSTR)title);
		MessageBox(msg, LL14(L"MusicBrainz", L"MusicBrainz", L"MusicBrainz", L"MusicBrainz", L"MusicBrainz", L"MusicBrainz", L"MusicBrainz", L"MusicBrainz", L"MusicBrainz", L"MusicBrainz", L"MusicBrainz", L"MusicBrainz", L"MusicBrainz", L"MusicBrainz"), MB_OK);
		return;
	}

	CMpMbPickDlg pick(this, hitBuf, hits);
	if (pick.DoModal() != IDOK || pick.m_sel < 0 || pick.m_sel >= hits)
		return;
	const CString pickTitle = hitBuf[pick.m_sel].title;
	const CString pickArtist = hitBuf[pick.m_sel].artist;
	const CString pickAlbum = hitBuf[pick.m_sel].album;

	FileTagFields out = tags;
	if (!pickTitle.IsEmpty()) out.title = pickTitle;
	if (!pickArtist.IsEmpty()) out.artist = pickArtist;
	if (!pickAlbum.IsEmpty()) out.album = pickAlbum;
	if (!WriteFileTagFields(item.fol, out)) {
		MessageBox(LL14(L"タグの書き込みに失敗しました。", L"Failed to write tags.", L"Ecriture tags echouee.", L"Scrittura tag fallita.", L"Error al escribir tags.", L"태그 저장 실패.", L"写入标签失败。", L"فشل الكتابة.", L"Не удалось записать теги.", L"Tags schreiben fehlgeschlagen.", L"Falha ao gravar tags.", L"Tags schrijven mislukt.", L"Zapis tagów nieudany.", L"Etiket yazilamadi."), LL14(L"MusicBrainz", L"MusicBrainz", L"MusicBrainz", L"MusicBrainz", L"MusicBrainz", L"MusicBrainz", L"MusicBrainz", L"MusicBrainz", L"MusicBrainz", L"MusicBrainz", L"MusicBrainz", L"MusicBrainz", L"MusicBrainz", L"MusicBrainz"), MB_OK | MB_ICONWARNING);
		return;
	}
	if (!out.title.IsEmpty()) _tcsncpy(item.name, out.title, 1023);
	if (!out.artist.IsEmpty()) _tcsncpy(item.art, out.artist, 1023);
	if (!out.album.IsEmpty()) _tcsncpy(item.alb, out.album, 1023);
	item.name[1023] = item.art[1023] = item.alb[1023] = 0;
	RefreshList(TRUE);
	MessageBox(LL14(L"MusicBrainz タグを適用しました。", L"Applied MusicBrainz tags.", L"Tags MusicBrainz appliques.", L"Tag MusicBrainz applicati.", L"Etiquetas MusicBrainz aplicadas.", L"MusicBrainz 태그 적용됨.", L"已应用 MusicBrainz 标签。", L"تم تطبيق وسوم MusicBrainz.", L"Теги MusicBrainz применены.", L"MusicBrainz-Tags angewendet.", L"Tags MusicBrainz aplicadas.", L"MusicBrainz-tags toegepast.", L"Zastosowano tagi MusicBrainz.", L"MusicBrainz etiketleri uygulandi."), LL14(L"MusicBrainz", L"MusicBrainz", L"MusicBrainz", L"MusicBrainz", L"MusicBrainz", L"MusicBrainz", L"MusicBrainz", L"MusicBrainz", L"MusicBrainz", L"MusicBrainz", L"MusicBrainz", L"MusicBrainz", L"MusicBrainz", L"MusicBrainz"), MB_OK);
}

void CMediaPlayerDlg::OnNormPreview()
{
	const int pc = GetSelectedPcIndex();
	if (pc < 0 || !pl) return;
	ProSongExtra e;
	CString msg;
	if (ProAudio_GetExtra(MpCurListName(), pl->pc[pc].fol, pl->pc[pc].sub, pl->pc[pc].ret2, e) && e.rgValid)
		msg.Format(_T("trackPeak=%.4f\ntrackGainDb=%.2f dB\nalbumGainDb=%.2f dB"), e.trackPeak, e.trackGainDb, e.albumGainDb);
	else
		msg = LL14(L"この曲の正規化データはありません。", L"No normalize data for this track.", L"Pas de données de normalisation.", L"Nessun dato di normalizzazione.", L"Sin datos de normalizacion.", L"이 곡의 정규화 데이터 없음.", L"此曲无标准化数据。", L"لا بيانات تطبيع.", L"Нет данных нормализации.", L"Keine Normalisierungsdaten.", L"Sem dados de normalizacao.", L"Geen normalisatiegegevens.", L"Brak danych normalizacji.", L"Normalizasyon verisi yok.");
	MessageBox(msg, LL14(L"ノーマライズ", L"Normalize", L"Normaliser", L"Normalizza", L"Normalizar", L"정규화", L"标准化", L"تطبيع", L"Нормализация", L"Normalisieren", L"Normalizar", L"Normaliseren", L"Normalizuj", L"Normalleştir"), MB_OK | MB_ICONINFORMATION);
}

void CMediaPlayerDlg::OnAbSnapA() { ProAudio_AbCapture(0); }
void CMediaPlayerDlg::OnAbSnapB() { ProAudio_AbCapture(1); }
void CMediaPlayerDlg::OnAbApplyA()
{
	ProAudio_AbApply(0);
	if (m_tempo.GetSafeHwnd()) m_tempo.SetPos(tempo);
	if (m_pitch.GetSafeHwnd()) m_pitch.SetPos(pitch);
}
void CMediaPlayerDlg::OnAbApplyB()
{
	ProAudio_AbApply(1);
	if (m_tempo.GetSafeHwnd()) m_tempo.SetPos(tempo);
	if (m_pitch.GetSafeHwnd()) m_pitch.SetPos(pitch);
}
void CMediaPlayerDlg::OnAbSnapToggle()
{
	ProAudio_AbToggle();
	if (m_tempo.GetSafeHwnd()) m_tempo.SetPos(tempo);
	if (m_pitch.GetSafeHwnd()) m_pitch.SetPos(pitch);
}
void CMediaPlayerDlg::OnSleep15() { ApplySleepTimer(15); }
void CMediaPlayerDlg::OnSleep30() { ApplySleepTimer(30); }
void CMediaPlayerDlg::OnSleep60() { ApplySleepTimer(60); }
void CMediaPlayerDlg::OnSleepOff() { ApplySleepTimer(0); }
void CMediaPlayerDlg::OnXfadePreviewToggle()
{
	savedata.mpXfadePreview = savedata.mpXfadePreview ? 0 : 1;
	MpPersistSavedataQuick();
	if (m_seek.GetSafeHwnd()) {
		int xms = 0;
		if (savedata.mpXfadePreview)
			xms = (int)((savedata.wav_export_xfade_sec > 0.f ? savedata.wav_export_xfade_sec : 5.f) * 1000.f + 0.5f);
		m_seek.SetXfadePreviewMs(xms);
		m_seek.Invalidate(FALSE);
	}
}
void CMediaPlayerDlg::OnBeatGridToggle()
{
	savedata.mpBeatGrid = savedata.mpBeatGrid ? 0 : 1;
	MpPersistSavedataQuick();
	if (m_seek.GetSafeHwnd()) {
		const BOOL gridOn = (savedata.mpBeatGrid && savedata.mpDetectedBpm > 0) ? TRUE : FALSE;
		m_seek.SetBeatGrid(gridOn ? (float)savedata.mpDetectedBpm : 0.f, gridOn, savedata.mpBeatGridOffsetMs,
			savedata.mpDetectedMeterNum >= 2 ? savedata.mpDetectedMeterNum : 4);
		m_seek.Invalidate(FALSE);
	}
	if (savedata.mpDetectedBpm > 0)
		SongParams_SaveBpmForCurrentSong();
}

void CMediaPlayerDlg::OnJacketRemOverlayToggle()
{
	savedata.mpJacketRemOverlay = savedata.mpJacketRemOverlay ? 0 : 1;
	MpPersistSavedataQuick();
	m_jacketRemBucket = -1;
	if (!m_jacketRect.IsRectEmpty())
		InvalidateRect(&m_jacketRect, FALSE);
}

void CMediaPlayerDlg::OnMpBpmDetect() { MpOnBpmDetect(this); }
void CMediaPlayerDlg::OnMpBpmCand1() { MpOnBpmCandPick(0); }
void CMediaPlayerDlg::OnMpBpmCand2() { MpOnBpmCandPick(1); }
void CMediaPlayerDlg::OnMpBpmCand3() { MpOnBpmCandPick(2); }
void CMediaPlayerDlg::OnMpDjPad() { OpenMpDjPadModeless(this); }
void CMediaPlayerDlg::OnMpAlarm()
{
	CloseMpAlarmDlgIfOpen();
	if (savedata.mpAlarmHour >= 0) {
		// OFF にしても時分下書きは残す（メニュー再オープンで現在時刻に戻さない）
		g_mpMenuAlarmH = savedata.mpAlarmHour;
		g_mpMenuAlarmM = savedata.mpAlarmMin;
		if (g_mpMenuAlarmM < 0) g_mpMenuAlarmM = 0;
		if (g_mpMenuAlarmM > 59) g_mpMenuAlarmM = 59;
		g_mpMenuAlarmDraftValid = TRUE;
		savedata.mpAlarmHour = -1;
	} else {
		if (g_mpMenuAlarmH < 0 || g_mpMenuAlarmH > 23) g_mpMenuAlarmH = 8;
		if (g_mpMenuAlarmM < 0 || g_mpMenuAlarmM > 59) g_mpMenuAlarmM = 0;
		savedata.mpAlarmHour = g_mpMenuAlarmH;
		savedata.mpAlarmMin = g_mpMenuAlarmM;
	}
	MpPersistSavedataQuick();
	MpAlarmEnsureTimer(this);
}
void CMediaPlayerDlg::OnMpMirror() { OpenMpMirrorDlgModeless(this); }

void CMediaPlayerDlg::OnMpSoundMeter() { OpenSoundMeterModeless(this); }
void CMediaPlayerDlg::OnMpDigitize() { OpenDigitizeModeless(this); }
void CMediaPlayerDlg::OnMpVoiceChanger() { OpenVoiceChangerModeless(this); }
void CMediaPlayerDlg::OnMpTunerPractice() { OpenTunerPracticeModeless(this); }
void CMediaPlayerDlg::OnMpPhotoFrame() { OpenPhotoFrameModeless(this); }
void CMediaPlayerDlg::OnMpSoft3DMaze() { if (IsUpdateBonusBusy()) return; CloseOmakeTacticsIfOpen(); OpenSoft3DMazeModeless(this); }
void CMediaPlayerDlg::OnMpVstHost() { OpenVstHostModeless(this); }
void CMediaPlayerDlg::OnMpSasamiText() { CSasamiTextDlg::OpenOwned(this); }
void CMediaPlayerDlg::OnMpSasamiMidi() { CSasamiMidiScoreDlg::OpenOwned(this); }
void CMediaPlayerDlg::OnMpSasamiFm() { CSasamiFmScoreDlg::OpenOwned(this); }
void CMediaPlayerDlg::OnMpSasamiMidiRoll()
{
	CSasamiMidiScoreDlg::OpenOwned(this);
	CSasamiMidiScoreDlg* sc = CSasamiMidiScoreDlg::Instance();
	if (sc)
		CSasamiPianoRollDlg::OpenForMidi(sc);
}
void CMediaPlayerDlg::OnMpSasamiFmRoll()
{
	CSasamiFmScoreDlg::OpenOwned(this);
	CSasamiFmScoreDlg* sc = CSasamiFmScoreDlg::Instance();
	if (sc)
		CSasamiPianoRollDlg::OpenForFm(sc);
}
void CMediaPlayerDlg::OnMpCdPlayer() { OpenCdPlayerModeless(this); }
void CMediaPlayerDlg::OnMpSoft3DRace() { if (IsUpdateBonusBusy()) return; CloseOmakeTacticsIfOpen(); OpenSoft3DRaceModeless(this); }
void CMediaPlayerDlg::OnMpOmakeTactics() { if (IsUpdateBonusBusy()) return; OpenOmakeTacticsModeless(this); }

void CMediaPlayerDlg::AddBotVisChecks(CCustomPopupMenu* menu)
{
	if (!menu) return;
	EnsureBotToolsFlags();
	const int bf = savedata.mpBotToolsFlags;
	auto chk = [&](UINT id, int bit, LPCTSTR label, LPCTSTR tip) {
		menu->AddCheck(id, label, (bf & bit) != 0, tip);
	};
	chk(ID_MP_BOTVIS_REC, kMpBotRec,
		LL14(L"録音", L"Record", L"Enreg.", L"Registra", L"Grabar", L"녹음", L"录音", L"تسجيل", L"Запись", L"Aufnahme", L"Gravar", L"Opnemen", L"Nagraj", L"Kaydet"),
		LL14(L"下部に録音ボタンを出します", L"Show the Record button on the bottom bar", L"Afficher Enregistrer sur la barre du bas", L"Mostra Registra sulla barra in basso", L"Mostrar Grabar en la barra inferior", L"하단에 녹음 버튼을 표시", L"在底栏显示录音", L"إظهار التسجيل في الشريط السفلي", L"Показать Запись на нижней панели", L"Aufnahme unten anzeigen", L"Mostrar Gravar na barra inferior", L"Opnemen onderaan tonen", L"Pokaż Nagraj na dolnym pasku", L"Altta Kaydet düğmesini göster"));
	chk(ID_MP_BOTVIS_CAP, kMpBotCap,
		LL14(L"キャプチャ", L"Capture", L"Capture", L"Cattura", L"Captura", L"캡처", L"捕获", L"التقاط", L"Захват", L"Aufnahme", L"Captura", L"Opname", L"Przechwyt", L"Yakala"),
		LL14(L"下部にキャプチャボタンを出します", L"Show the Capture button on the bottom bar", L"Afficher Capture sur la barre du bas", L"Mostra Cattura sulla barra in basso", L"Mostrar Captura en la barra inferior", L"하단에 캡처 버튼을 표시", L"在底栏显示捕获", L"إظهار الالتقاط في الشريط السفلي", L"Показать Захват на нижней панели", L"Capture unten anzeigen", L"Mostrar Captura na barra inferior", L"Opname onderaan tonen", L"Pokaż Przechwyt na dolnym pasku", L"Altta Yakala düğmesini göster"));
	chk(ID_MP_BOTVIS_RAIRAX, kMpBotRairaX,
		LL14(L"らいらX", L"Raira X", L"Raira X", L"Raira X", L"Raira X", L"라이라 X", L"莱拉X", L"رايرا X", L"Райра X", L"Raira X", L"Raira X", L"Raira X", L"Raira X", L"Raira X"),
		LL14(
			L"短縮ボタン設定の右に、タクティクス「らいらX-シクロネーションムートス-」を出します",
			L"Show Tactics \"Raira X - Cyclonation Mootos -\" just right of Shortcut buttons",
			L"Afficher Tactique « Raira X - Cyclonation Mootos - » à droite des raccourcis",
			L"Mostra Tattica \"Raira X - Cyclonation Mootos -\" a destra delle scorciatoie",
			L"Mostrar Tácticas \"Raira X - Cyclonation Mootos -\" a la derecha de los atajos",
			L"단축 버튼 설정 오른쪽에 택틱스 「라이라 X-사이클로네이션 무토스-」를 표시",
			L"在快捷按钮设置右侧显示战棋「莱拉X-环旋穆托斯-」",
			L"إظهار تكتيك \"رايرا X - سيكلونيشن موتوس -\" يمين الاختصارات",
			L"Показать Тактику «Райра X - Циклонейшн Мутос -» справа от кнопок",
			L"Taktik „Raira X - Cyclonation Mootos -“ rechts von den Kurzbefehlen anzeigen",
			L"Mostrar Táticas \"Raira X - Cyclonation Mootos -\" à direita dos atalhos",
			L"Toon Tactiek \"Raira X - Cyclonation Mootos -\" rechts van de snelknoppen",
			L"Pokaż Taktykę „Raira X - Cyclonation Mootos -” na prawo od skrótów",
			L"Kısayolların sağına Taktik \"Raira X - Cyclonation Mootos -\" göster"));
	chk(ID_MP_BOTVIS_SASAMI, kMpBotSasami,
		LL14(L"ささみコンポーザ", L"Sasami Composer", L"Compositeur Sasami", L"Compositore Sasami", L"Compositor Sasami", L"사사미 컴포저", L"笹见作曲", L"ملحن ساسامي", L"Композитор Sasami", L"Sasami-Komponist", L"Compositor Sasami", L"Sasami-componist", L"Kompozytor Sasami", L"Sasami besteci"),
		LL14(L"下部にささみコンポーザ（MML・譜面・ロール）を出します", L"Show Sasami Composer (MML, score, roll) on the bottom bar", L"Afficher le compositeur Sasami (MML, partition, roll) en bas", L"Mostra il compositore Sasami (MML, spartito, roll) in basso", L"Mostrar el compositor Sasami (MML, partitura, roll) abajo", L"하단에 사사미 컴포저(MML·악보·롤)를 표시", L"在底栏显示笹见作曲（MML、乐谱、卷帘）", L"إظهار ملحن ساسامي (MML والنوتة والرول) بالأسفل", L"Показать композитор Sasami (MML, партитура, ролл) внизу", L"Sasami-Komponist (MML, Partitur, Rolle) unten anzeigen", L"Mostrar o compositor Sasami (MML, partitura, roll) embaixo", L"Sasami-componist (MML, partituur, roll) onderaan tonen", L"Pokaż kompozytor Sasami (MML, partytura, rolka) na dole", L"Altta Sasami besteci (MML, skor, rulo) göster"));
	chk(ID_MP_BOTVIS_DJ, kMpBotDj,
		LL14(L"DJパッド", L"DJ Pad", L"Pad DJ", L"Pad DJ", L"Pad DJ", L"DJ 패드", L"DJ 垫", L"لوحة DJ", L"DJ-панель", L"DJ-Pad", L"Pad DJ", L"DJ-pad", L"Pad DJ", L"DJ paneli"),
		LL14(L"下部にDJパッドを出します", L"Show the DJ pad on the bottom bar", L"Afficher le pad DJ en bas", L"Mostra il pad DJ in basso", L"Mostrar el pad DJ abajo", L"하단에 DJ 패드를 표시", L"在底栏显示DJ垫", L"إظهار لوحة DJ بالأسفل", L"Показать DJ-панель внизу", L"DJ-Pad unten anzeigen", L"Mostrar o pad DJ embaixo", L"DJ-pad onderaan tonen", L"Pokaż pad DJ na dole", L"Altta DJ paneli göster"));
	chk(ID_MP_BOTVIS_TAG, kMpBotTag,
		LL14(L"タグ", L"Tags", L"Tags", L"Tag", L"Tags", L"태그", L"标签", L"وسوم", L"Теги", L"Tags", L"Tags", L"Tags", L"Tagi", L"Etiket"),
		LL14(L"下部にタグ編集を出します", L"Show tag editing on the bottom bar", L"Afficher l'édition des tags en bas", L"Mostra la modifica tag in basso", L"Mostrar la edición de etiquetas abajo", L"하단에 태그 편집을 표시", L"在底栏显示标签编辑", L"إظهار تحرير الوسوم بالأسفل", L"Показать правку тегов внизу", L"Tag-Bearbeitung unten anzeigen", L"Mostrar edição de tags embaixo", L"Tagbewerking onderaan tonen", L"Pokaż edycję tagów na dole", L"Altta etiket düzenlemeyi göster"));
	chk(ID_MP_BOTVIS_BPM, kMpBotBpm, L"BPM",
		LL14(L"下部にBPMを出します", L"Show BPM on the bottom bar", L"Afficher BPM en bas", L"Mostra BPM in basso", L"Mostrar BPM abajo", L"하단에 BPM을 표시", L"在底栏显示BPM", L"إظهار BPM بالأسفل", L"Показать BPM внизу", L"BPM unten anzeigen", L"Mostrar BPM embaixo", L"BPM onderaan tonen", L"Pokaż BPM na dole", L"Altta BPM göster"));
	chk(ID_MP_BOTVIS_SLEEP, kMpBotSleep,
		LL14(L"スリープ", L"Sleep", L"Veille", L"Sospensione", L"Sueño", L"슬립", L"睡眠", L"نوم", L"Сон", L"Schlaf", L"Sono", L"Slaap", L"Sen", L"Uyku"),
		LL14(L"下部にスリープを出します", L"Show Sleep on the bottom bar", L"Afficher Veille en bas", L"Mostra Sospensione in basso", L"Mostrar Sueño abajo", L"하단에 슬립을 표시", L"在底栏显示睡眠", L"إظهار النوم بالأسفل", L"Показать Сон внизу", L"Schlaf unten anzeigen", L"Mostrar Sono embaixo", L"Slaap onderaan tonen", L"Pokaż Sen na dole", L"Altta Uyku göster"));
	chk(ID_MP_BOTVIS_MIRROR, kMpBotMirror,
		LL14(L"ミラー", L"Mirror", L"Miroir", L"Specchio", L"Espejo", L"미러", L"镜像", L"مرآة", L"Зеркало", L"Spiegel", L"Espelho", L"Spiegel", L"Lustro", L"Ayna"),
		LL14(L"下部にミラーを出します", L"Show Mirror on the bottom bar", L"Afficher Miroir en bas", L"Mostra Specchio in basso", L"Mostrar Espejo abajo", L"하단에 미러를 표시", L"在底栏显示镜像", L"إظهار المرآة بالأسفل", L"Показать Зеркало внизу", L"Spiegel unten anzeigen", L"Mostrar Espelho embaixo", L"Spiegel onderaan tonen", L"Pokaż Lustro na dole", L"Altta Ayna göster"));
	chk(ID_MP_BOTVIS_SSVIZ, kMpBotSs,
		LL14(L"SS ビジュアライザ", L"SS visualizer", L"Visualiseur SS", L"Visualizzatore SS", L"Visualizador SS", L"SS 비주얼", L"SS 可视化", L"عارض SS", L"SS-визуализатор", L"SS-Visualizer", L"Visual SS", L"SS-visualizer", L"Wizual SS", L"SS gorsel"),
		LL14(L"下部にSSビジュアライザを出します", L"Show the SS visualizer on the bottom bar", L"Afficher le visualiseur SS en bas", L"Mostra il visualizzatore SS in basso", L"Mostrar el visualizador SS abajo", L"하단에 SS 비주얼을 표시", L"在底栏显示SS可视化", L"إظهار عارض SS بالأسفل", L"Показать SS-визуализатор внизу", L"SS-Visualizer unten anzeigen", L"Mostrar o visual SS embaixo", L"SS-visualizer onderaan tonen", L"Pokaż wizual SS na dole", L"Altta SS gorseli göster"));
	chk(ID_MP_BOTVIS_ALARM, kMpBotAlarm,
		LL14(L"アラーム", L"Alarm", L"Alarme", L"Sveglia", L"Alarma", L"알람", L"闹钟", L"منبه", L"Будильник", L"Wecker", L"Alarme", L"Wekker", L"Budzik", L"Alarm"),
		LL14(L"下部にアラームを出します", L"Show Alarm on the bottom bar", L"Afficher Alarme en bas", L"Mostra Sveglia in basso", L"Mostrar Alarma abajo", L"하단에 알람을 표시", L"在底栏显示闹钟", L"إظهار المنبه بالأسفل", L"Показать Будильник внизу", L"Wecker unten anzeigen", L"Mostrar Alarme embaixo", L"Wekker onderaan tonen", L"Pokaż Budzik na dole", L"Altta Alarm göster"));
	chk(ID_MP_BOTVIS_REMOTE, kMpBotRemote,
		LL14(L"リモート", L"Remote", L"Remote", L"Remote", L"Remoto", L"리모트", L"遥控", L"تحكم", L"Пульт", L"Remote", L"Remoto", L"Remote", L"Pilot", L"Uzaktan"),
		LL14(L"下部にリモートを出します", L"Show Remote on the bottom bar", L"Afficher Remote en bas", L"Mostra Remote in basso", L"Mostrar Remoto abajo", L"하단에 리모트를 표시", L"在底栏显示遥控", L"إظهار التحكم بالأسفل", L"Показать Пульт внизу", L"Remote unten anzeigen", L"Mostrar Remoto embaixo", L"Remote onderaan tonen", L"Pokaż Pilot na dole", L"Altta Uzaktan göster"));
	chk(ID_MP_BOTVIS_VST, kMpBotVst, L"VST",
		LL14(L"下部にVSTホストを出します", L"Show the VST host on the bottom bar", L"Afficher l'hote VST en bas", L"Mostra l'host VST in basso", L"Mostrar el host VST abajo", L"하단에 VST 호스트를 표시", L"在底栏显示VST宿主", L"إظهار مضيف VST بالأسفل", L"Показать VST-хост внизу", L"VST-Host unten anzeigen", L"Mostrar o host VST embaixo", L"VST-host onderaan tonen", L"Pokaż host VST na dole", L"Altta VST host göster"));
	chk(ID_MP_BOTVIS_MIDI, kMpBotMidi, L"FM/MIDI",
		LL14(L"下部にFM/MIDIモニタを出します", L"Show the FM/MIDI monitor on the bottom bar", L"Afficher le moniteur FM/MIDI en bas", L"Mostra il monitor FM/MIDI in basso", L"Mostrar el monitor FM/MIDI abajo", L"하단에 FM/MIDI 모니터를 표시", L"在底栏显示FM/MIDI监视", L"إظهار مراقب FM/MIDI بالأسفل", L"Показать монитор FM/MIDI внизу", L"FM/MIDI-Monitor unten anzeigen", L"Mostrar o monitor FM/MIDI embaixo", L"FM/MIDI-monitor onderaan tonen", L"Pokaż monitor FM/MIDI na dole", L"Altta FM/MIDI monitoru göster"));
	chk(ID_MP_BOTVIS_CD, kMpBotCd, L"CD",
		LL14(L"下部にCDプレイヤーを出します", L"Show the CD player on the bottom bar", L"Afficher le lecteur CD en bas", L"Mostra il lettore CD in basso", L"Mostrar el reproductor CD abajo", L"하단에 CD 플레이어를 표시", L"在底栏显示CD播放器", L"إظهار مشغل CD بالأسفل", L"Показать CD-плеер внизу", L"CD-Player unten anzeigen", L"Mostrar o leitor de CD embaixo", L"CD-speler onderaan tonen", L"Pokaż odtwarzacz CD na dole", L"Altta CD oynatıcı göster"));
	chk(ID_MP_BOTVIS_MAZE, kMpBotOmake,
		LL14(L"おまけ", L"Extras", L"Bonus", L"Extra", L"Extras", L"보너스", L"附赠", L"إضافات", L"Бонус", L"Extras", L"Extras", L"Extra's", L"Dodatki", L"Ekstralar"),
		LL14(
			L"下部におまけ（スカイレーシング「シュリザングヴェルグ」・迷路「ワンダリングロード」・タクティクス「らいらX-シクロネーションムートス-」）を出します",
			L"Show Extras (Sky Racing \"Shurizangvelg\", Maze \"Wandering Road\", Tactics \"Raira X - Cyclonation Mootos -\") on the bottom bar",
			L"Afficher Extras (Sky Racing « Shurizangvelg », Labyrinthe « Route Errante », Tactique « Raira X - Cyclonation Mootos - ») en bas",
			L"Mostra Extra (Sky Racing \"Shurizangvelg\", Labirinto \"Strada Errante\", Tattica \"Raira X - Cyclonation Mootos -\") in basso",
			L"Mostrar Extras (Sky Racing \"Shurizangvelg\", Laberinto \"Camino Errante\", Tácticas \"Raira X - Cyclonation Mootos -\") abajo",
			L"하단에 보너스(스카이 레이싱 「슈리장그벨그」·미로 「원더링 로드」·택틱스 「라이라 X-사이클로네이션 무토스-」)를 표시",
			L"在底栏显示附赠（天空竞速「修利赞格维尔格」、迷宫「漫游之路」、战棋「莱拉X-环旋穆托斯-」）",
			L"إظهار الإضافات (سباق السماء \"شوريزانغفيرغ\"، متاهة \"طريق التجوال\"، تكتيك \"رايرا X - سيكلونيشن موتوس -\") بالأسفل",
			L"Показать бонус (Небесные гонки «Шуризангверг», Лабиринт «Блуждающая дорога», Тактика «Райра X - Циклонейшн Мутос -») внизу",
			L"Extras (Sky-Racing „Shurizangvelg“, Labyrinth „Wandernder Pfad“, Taktik „Raira X - Cyclonation Mootos -“) unten anzeigen",
			L"Mostrar Extras (Sky Racing \"Shurizangvelg\", Labirinto \"Estrada Errante\", Táticas \"Raira X - Cyclonation Mootos -\") embaixo",
			L"Extra's (Sky Racing \"Shurizangvelg\", Doolhof \"Dolende Weg\", Tactiek \"Raira X - Cyclonation Mootos -\") onderaan tonen",
			L"Pokaż Dodatki (Sky Racing „Shurizangvelg”, Labirynt „Błądząca Droga”, Taktyka „Raira X - Cyclonation Mootos -”) na dole",
			L"Altta Ekstralar (Gökyüzü Yarışı \"Shurizangvelg\", Labirent \"Gezgin Yol\", Taktik \"Raira X - Cyclonation Mootos -\") göster"));
	menu->AddSeparator();
	chk(ID_MP_BOTVIS_SET, kMpBotSettings,
		LL14(L"設定", L"Settings", L"Réglages", L"Impostazioni", L"Ajustes", L"설정", L"设置", L"إعدادات", L"Настройки", L"Einstellungen", L"Config.", L"Instellingen", L"Ustawienia", L"Ayarlar"),
		LL14(L"下部に設定を出します（既定はオフ）", L"Show Settings on the bottom bar (off by default)", L"Afficher Réglages en bas (desactive par défaut)", L"Mostra Impostazioni in basso (spento di default)", L"Mostrar Ajustes abajo (apagado por defecto)", L"하단에 설정을 표시(기본은 끔)", L"在底栏显示设置（默认关闭）", L"إظهار الإعدادات بالأسفل (مغلق افتراضياً)", L"Показать Настройки внизу (выкл. по умолчанию)", L"Einstellungen unten anzeigen (standard aus)", L"Mostrar Config. embaixo (desligado por padrao)", L"Instellingen onderaan tonen (standaard uit)", L"Pokaż Ustawienia na dole (domyslnie wyl.)", L"Altta Ayarlar göster (varsayilan kapalı)"));
	chk(ID_MP_BOTVIS_FOLDER, kMpBotFolder,
		LL14(L"フォルダ", L"Folder", L"Dossier", L"Cartella", L"Carpeta", L"폴더", L"文件夹", L"مجلد", L"Папка", L"Ordner", L"Pasta", L"Map", L"Folder", L"Klasör"),
		LL14(L"下部にフォルダ設定を出します（既定はオフ）", L"Show Folder on the bottom bar (off by default)", L"Afficher Dossier en bas (desactive par défaut)", L"Mostra Cartella in basso (spento di default)", L"Mostrar Carpeta abajo (apagado por defecto)", L"하단에 폴더를 표시(기본은 끔)", L"在底栏显示文件夹（默认关闭）", L"إظهار المجلد بالأسفل (مغلق افتراضياً)", L"Показать Папку внизу (выкл. по умолчанию)", L"Ordner unten anzeigen (standard aus)", L"Mostrar Pasta embaixo (desligado por padrao)", L"Map onderaan tonen (standaard uit)", L"Pokaż Folder na dole (domyslnie wyl.)", L"Altta Klasör göster (varsayilan kapalı)"));
	chk(ID_MP_BOTVIS_LRC, kMpBotLyrics,
		LL14(L"歌詞", L"Lyrics", L"Paroles", L"Testi", L"Letra", L"가사", L"歌词", L"كلمات", L"Текст", L"Text", L"Letra", L"Songtekst", L"Tekst", L"Sozler"),
		LL14(L"下部に歌詞ウィンドウの開閉を出します（既定はオフ）", L"Show the lyrics-window toggle on the bottom bar (off by default)", L"Afficher l'ouverture des paroles en bas (desactive par défaut)", L"Mostra l'apertura testi in basso (spento di default)", L"Mostrar la ventana de letra abajo (apagado por defecto)", L"하단에 가사 창 전환을 표시(기본은 끔)", L"在底栏显示歌词窗口开关（默认关闭）", L"إظهار تبديل نافذة الكلمات بالأسفل (مغلق افتراضياً)", L"Показать переключатель текста внизу (выкл. по умолчанию)", L"Textfenster-Schalter unten anzeigen (standard aus)", L"Mostrar a janela de letra embaixo (desligado por padrao)", L"Songtekstknop onderaan tonen (standaard uit)", L"Pokaż okno tekstu na dole (domyslnie wyl.)", L"Altta soz penceresi düğmesini göster (varsayilan kapalı)"));
	chk(ID_MP_BOTVIS_EQ, kMpBotEq,
		LL14(L"イコライザー", L"Equalizer", L"Égaliseur", L"Equalizzatore", L"Ecualizador", L"이퀄라이저", L"均衡器", L"المعادل", L"Эквалайзер", L"Equalizer", L"Equalizador", L"Equalizer", L"Korektor", L"Ekolayzer"),
		LL14(L"下部にイコライザーを出します（既定はオフ）", L"Show the equalizer on the bottom bar (off by default)", L"Afficher l'égaliseur en bas (desactive par défaut)", L"Mostra l'equalizzatore in basso (spento di default)", L"Mostrar el ecualizador abajo (apagado por defecto)", L"하단에 이퀄라이저를 표시(기본은 끔)", L"在底栏显示均衡器（默认关闭）", L"إظهار المعادل بالأسفل (مغلق افتراضياً)", L"Показать эквалайзер внизу (выкл. по умолчанию)", L"Equalizer unten anzeigen (standard aus)", L"Mostrar o equalizador embaixo (desligado por padrao)", L"Equalizer onderaan tonen (standaard uit)", L"Pokaż korektor na dole (domyslnie wyl.)", L"Altta ekolayzer göster (varsayilan kapalı)"));
}

void CMediaPlayerDlg::OnBotShortCfg()
{
	CCustomPopupMenu menu;
	menu.SetAeroMode(FALSE);
	menu.SetSkipChrome(TRUE);
	menu.AddCommand(IDC_MP_SWITCHMODE,
		LL14(L"ファルコム特化画面へ", L"To the Falcom screen", L"Vers l'écran Falcom", L"Alla schermata Falcom", L"A la pantalla Falcom", L"팔콤 특화 화면으로", L"前往Falcom特化画面", L"إلى شاشة Falcom", L"К экрану Falcom", L"Zum Falcom-Bildschirm", L"Para a tela Falcom", L"Naar het Falcom-scherm", L"Do ekranu Falcom", L"Falcom ekranina"),
		LL14(L"ファルコムbgm特化型画面へ切り替えます。", L"Switch to the Falcom BGM screen.", L"Passer à l'écran Falcom.", L"Passa alla schermata Falcom.", L"Cambiar a la pantalla Falcom.", L"팔콤 BGM 특화 화면으로 전환합니다.", L"切换到Falcom BGM特化画面。", L"التبديل إلى شاشة Falcom.", L"Перейти к экрану Falcom.", L"Zum Falcom-BGM-Bildschirm wechseln.", L"Mudar para a tela Falcom.", L"Overschakelen naar het Falcom-scherm.", L"Przelacz na ekran Falcom.", L"Falcom BGM ekranina gec."));
	menu.SetLastItemBold(TRUE);
	menu.AddCommand(IDC_MP_RESETDATA,
		LL14(L"保存をリセット", L"Reset saved", L"Réinitialiser", L"Reimposta salvati", L"Restablecer", L"저장 초기화", L"重置已存", L"إعادة تعيين", L"Сброс сохран.", L"Zurücksetzen", L"Redefinir", L"Reset opgeslagen", L"Resetuj zapis", L"Kaydi sifirla"),
		LL14(L"曲ごとに保存した設定を削除し、音量・EQなどを初期状態へ戻します。", L"Delete per-song saved settings and reset volume, EQ and the rest to defaults.", L"Supprimer les réglages par morceau et réinitialiser volume, EQ, etc.", L"Elimina le impostazioni per brano e ripristina volume, EQ, ecc.", L"Eliminar ajustes por pista y restablecer volumen, EQ, etc.", L"곡별 저장 설정을 지우고 볼륨·EQ 등을 초기화합니다.", L"删除逐曲保存的设置，并将音量、EQ等恢复默认。", L"حذف إعدادات كل أغنية وإعادة ضبط الصوت والمعادل.", L"Удалить настройки треков и сбросить громкость, EQ и прочее.", L"Pro-Titel-Einstellungen löschen und Lautstärke, EQ usw. zurücksetzen.", L"Excluir ajustes por faixa e redefinir volume, EQ, etc.", L"Per-nummer-instellingen wissen en volume, EQ enz. resetten.", L"Usuń ustawienia na utwor i zresetuj głośność, EQ itd.", L"Parça ayarlarıni sil, ses ve EQ'yu varsayilana dondur."));
	menu.AddSeparator();
	AddBotVisChecks(&menu);
	CRect r;
	if (m_botShortCfg.GetSafeHwnd())
		m_botShortCfg.GetWindowRect(&r);
	else
		GetCursorPos(&r.TopLeft());
	const UINT cmd = menu.Track(CPoint(r.left, r.bottom), this);
	if (cmd == IDC_MP_SWITCHMODE)
		OnSwitch();
	else if (cmd == IDC_MP_RESETDATA)
		OnResetData();
	else if (cmd)
		PostMessage(WM_COMMAND, cmd);
	if (m_botShortCfg.GetSafeHwnd()) {
		m_botShortCfg.Invalidate(FALSE);
		m_botShortCfg.UpdateWindow();
	}
}

void CMediaPlayerDlg::OnBotRairaX()
{
	OnMpOmakeTactics();
}

void CMediaPlayerDlg::OnBotSasami()
{
	// メニュー内だけ。メッセージマップには載せず、ここで FM テキストへ振り分ける。
	const UINT idMmlFm = 33339;
	CCustomPopupMenu menu;
	menu.SetAeroMode(FALSE);
	menu.SetSkipChrome(TRUE);
	CCustomPopupMenu* mml = menu.AddSubMenu(
		LL14(L"MML", L"MML", L"MML", L"MML", L"MML", L"MML", L"MML", L"MML", L"MML", L"MML", L"MML", L"MML", L"MML", L"MML"),
		LL14(L"テキスト作曲。MIDI か FM を選びます。", L"Text compose. Choose MIDI or FM.", L"Composition texte. Choisir MIDI ou FM.", L"Composizione testo. Scegli MIDI o FM.", L"Composicion de texto. Elige MIDI o FM.", L"텍스트 작곡. MIDI 또는 FM.", L"文本作曲。选择 MIDI 或 FM。", L"تأليف نص. اختر MIDI أو FM.", L"Текстовая композиция. MIDI или FM.", L"Text komponieren. MIDI oder FM.", L"Composição de texto. Escolha MIDI ou FM.", L"Tekst componeren. Kies MIDI of FM.", L"Kompozycja tekstowa. MIDI albo FM.", L"Metin bestele. MIDI veya FM."));
	if (mml) {
		mml->AddCommand(ID_MP_SASAMI_TEXT, L"MIDI",
			LL14(L"MIDI / MICP の MML を開きます。", L"Open MIDI / MICP MML.", L"Ouvrir le MML MIDI / MICP.", L"Apri MML MIDI / MICP.", L"Abrir MML MIDI / MICP.", L"MIDI / MICP MML을 엽니다.", L"打开 MIDI / MICP 的 MML。", L"فتح MML لـ MIDI / MICP.", L"Открыть MML MIDI / MICP.", L"MIDI- / MICP-MML öffnen.", L"Abrir MML MIDI / MICP.", L"MIDI- / MICP-MML openen.", L"Otworz MML MIDI / MICP.", L"MIDI / MICP MML ac."));
		mml->AddCommand(idMmlFm, L"FM",
			LL14(L"FM / OPNA の MML を開きます。", L"Open FM / OPNA MML.", L"Ouvrir le MML FM / OPNA.", L"Apri MML FM / OPNA.", L"Abrir MML FM / OPNA.", L"FM / OPNA MML을 엽니다.", L"打开 FM / OPNA 的 MML。", L"فتح MML لـ FM / OPNA.", L"Открыть MML FM / OPNA.", L"FM- / OPNA-MML öffnen.", L"Abrir MML FM / OPNA.", L"FM- / OPNA-MML openen.", L"Otworz MML FM / OPNA.", L"FM / OPNA MML ac."));
	}
	CCustomPopupMenu* score = menu.AddSubMenu(
		LL14(L"譜面", L"Score", L"Partition", L"Partitura", L"Partitura", L"악보", L"乐谱", L"نوتة", L"Партитура", L"Partitur", L"Partitura", L"Partituur", L"Partytura", L"Skor"),
		LL14(L"譜面。MIDI か FM を選びます。", L"Score. Choose MIDI or FM.", L"Partition. Choisir MIDI ou FM.", L"Partitura. Scegli MIDI o FM.", L"Partitura. Elige MIDI o FM.", L"악보. MIDI 또는 FM.", L"乐谱。选择 MIDI 或 FM。", L"النوتة. اختر MIDI أو FM.", L"Партитура. MIDI или FM.", L"Partitur. MIDI oder FM.", L"Partitura. Escolha MIDI ou FM.", L"Partituur. Kies MIDI of FM.", L"Partytura. MIDI albo FM.", L"Skor. MIDI veya FM."));
	if (score) {
		score->AddCommand(ID_MP_SASAMI_MIDI, L"MIDI",
			LL14(L"MIDI譜面を開きます。", L"Open the MIDI score.", L"Ouvrir la partition MIDI.", L"Apri la partitura MIDI.", L"Abrir la partitura MIDI.", L"MIDI 악보를 엽니다.", L"打开MIDI乐谱。", L"فتح نوتة MIDI.", L"Открыть MIDI-партитуру.", L"MIDI-Partitur öffnen.", L"Abrir a partitura MIDI.", L"MIDI-partituur openen.", L"Otworz partyture MIDI.", L"MIDI skoru ac."));
		score->AddCommand(ID_MP_SASAMI_FM, L"FM",
			LL14(L"FM譜面を開きます。", L"Open the FM score.", L"Ouvrir la partition FM.", L"Apri la partitura FM.", L"Abrir la partitura FM.", L"FM 악보를 엽니다.", L"打开FM乐谱。", L"فتح نوتة FM.", L"Открыть FM-партитуру.", L"FM-Partitur öffnen.", L"Abrir a partitura FM.", L"FM-partituur openen.", L"Otworz partyture FM.", L"FM skoru ac."));
	}
	CCustomPopupMenu* roll = menu.AddSubMenu(
		LL14(L"ロール", L"Roll", L"Roll", L"Rotolo", L"Roll", L"롤", L"卷帘", L"رول", L"Ролл", L"Rolle", L"Roll", L"Roll", L"Rolka", L"Rulo"),
		LL14(L"ピアノロール。MIDI か FM を選びます。", L"Piano roll. Choose MIDI or FM.", L"Piano roll. Choisir MIDI ou FM.", L"Piano roll. Scegli MIDI o FM.", L"Piano roll. Elige MIDI o FM.", L"피아노 롤. MIDI 또는 FM.", L"钢琴卷帘。选择 MIDI 或 FM。", L"بيانو رول. اختر MIDI أو FM.", L"Пианоролл. MIDI или FM.", L"Klavierrolle. MIDI oder FM.", L"Piano roll. Escolha MIDI ou FM.", L"Piano-roll. Kies MIDI of FM.", L"Rolka. MIDI albo FM.", L"Piyano rulosu. MIDI veya FM."));
	if (roll) {
		roll->AddCommand(ID_MP_SASAMI_MIDI_ROLL, L"MIDI",
			LL14(L"MIDIピアノロールを開きます。", L"Open the MIDI piano roll.", L"Ouvrir le piano roll MIDI.", L"Apri il piano roll MIDI.", L"Abrir el piano roll MIDI.", L"MIDI 피아노 롤을 엽니다.", L"打开MIDI钢琴卷帘。", L"فتح بيانو رول MIDI.", L"Открыть MIDI-пианоролл.", L"MIDI-Klavierrolle öffnen.", L"Abrir o piano roll MIDI.", L"MIDI-piano-roll openen.", L"Otworz rolke MIDI.", L"MIDI piyano rulosunu ac."));
		roll->AddCommand(ID_MP_SASAMI_FM_ROLL, L"FM",
			LL14(L"FMピアノロールを開きます。", L"Open the FM piano roll.", L"Ouvrir le piano roll FM.", L"Apri il piano roll FM.", L"Abrir el piano roll FM.", L"FM 피아노 롤을 엽니다.", L"打开FM钢琴卷帘。", L"فتح بيانو رول FM.", L"Открыть FM-пианоролл.", L"FM-Klavierrolle öffnen.", L"Abrir o piano roll FM.", L"FM-piano-roll openen.", L"Otworz rolke FM.", L"FM piyano rulosunu ac."));
	}
	CRect r;
	if (m_botSasami.GetSafeHwnd())
		m_botSasami.GetWindowRect(&r);
	else
		GetCursorPos(&r.TopLeft());
	const UINT cmd = menu.Track(CPoint(r.left, r.bottom), this);
	if (cmd == ID_MP_SASAMI_TEXT || cmd == idMmlFm) {
		CSasamiTextDlg::OpenOwned(this);
		CSasamiTextDlg* t = CSasamiTextDlg::Instance();
		if (t && ::IsWindow(t->GetSafeHwnd())) {
			if (cmd == idMmlFm) {
				if (CSasamiFmScoreDlg* sc = CSasamiFmScoreDlg::Instance()) {
					if (::IsWindow(sc->GetSafeHwnd()))
						sc->PushDocToText();
				}
				t->UseMode(1);
			} else {
				if (CSasamiMidiScoreDlg* sc = CSasamiMidiScoreDlg::Instance()) {
					if (::IsWindow(sc->GetSafeHwnd()))
						sc->PushDocToText();
				}
				t->UseMode(0);
			}
		}
	} else if (cmd)
		PostMessage(WM_COMMAND, cmd);
	if (m_botSasami.GetSafeHwnd()) {
		m_botSasami.Invalidate(FALSE);
		m_botSasami.UpdateWindow();
	}
}

static void AddTacBgmQualityItems(CCustomPopupMenu* menu);

void CMediaPlayerDlg::AddOmakeMenuItems(CCustomPopupMenu* menu)
{
	if (!menu) return;
	menu->AddCommand(ID_MP_SOFT3DRACE,
		LL14(
			L"スカイレーシング「シュリザングヴェルグ」…",
			L"Sky Racing \"Shurizangvelg\"…",
			L"Course céleste « Shurizangvelg »…",
			L"Corsa celeste \"Shurizangvelg\"…",
			L"Carrera celeste \"Shurizangvelg\"…",
			L"스카이 레이싱 「슈리장그베르그」…",
			L"天空竞速「舒里藏格维尔格」…",
			L"سباق السماء \"شوريزانغفيرغ\"…",
			L"Небесная гонка «Шуризангверг»…",
			L"Himmelsrennen „Shurizangvelg“…",
			L"Corrida celeste \"Shurizangvelg\"…",
			L"Hemelrace \"Shurizangvelg\"…",
			L"Wyścig nieba „Shurizangvelg”…",
			L"Gökyüzü yarışı \"Shurizangvelg\"…"),
		LL14(L"空中コースを飛ぶスカイレーシング。アイテムで再生とブースト等に干渉します", L"Fly an aerial course in Sky Racing; items tweak playback and boosts", L"Sky Racing sur un parcours aérien ; objets affectent lecture et boosts", L"Sky Racing su un percorso aereo; oggetti influenzano riproduzione e boost", L"Sky Racing en un recorrido aéreo; objetos afectan reproducción y boosts",
			L"공중 코스를 나는 스카이 레이싱. 아이템이 재생·부스트에 개입", L"空中赛道天空竞速；道具干预播放与加速等", L"سباق سماء على مسار جوي؛ العناصر تؤثر على التشغيل والدفع", L"Небесные гонки по воздушной трассе; предметы влияют на воспроизведение и бусты", L"Sky-Racing auf einer Luftstrecke; Items greifen in Wiedergabe und Boosts ein",
			L"Sky Racing em um percurso aéreo; itens afetam reprodução e boosts", L"Sky Racing op een luchtracecircuit; items grijpen in op afspelen en boosts", L"Sky Racing na torze powietrznym; przedmioty wpływają na odtwarzanie i boosty", L"Hava pistinde Gökyüzü Yarışı; öğeler çalma ve boost’a müdahale eder"));
	menu->AddCommand(ID_MP_SOFT3DMAZE,
		LL14(
			L"迷路「ワンダリングロード」…",
			L"Maze \"Wandering Road\"…",
			L"Labyrinthe « Route Errante »…",
			L"Labirinto \"Strada Errante\"…",
			L"Laberinto \"Camino Errante\"…",
			L"미로 「원더링 로드」…",
			L"迷宫「漫游之路」…",
			L"متاهة \"طريق التجوال\"…",
			L"Лабиринт «Блуждающая дорога»…",
			L"Labyrinth „Wandernder Pfad“…",
			L"Labirinto \"Estrada Errante\"…",
			L"Doolhof \"Dolende Weg\"…",
			L"Labirynt „Błądząca Droga”…",
			L"Labirent \"Gezgin Yol\"…"),
		LL14(L"大きさで迷路を生成。アイテムでテンポ・ピッチ・次曲・EQ に干渉します", L"Generate a maze by size; items tweak tempo, pitch, next track, EQ", L"Labyrinthe par taille ; objets affectent tempo, hauteur, piste, EQ", L"Labirinto per dimensione; oggetti influenzano tempo, pitch, brano, EQ", L"Laberinto por tamaño; objetos afectan tempo, tono, pista, EQ",
			L"크기로 미로 생성. 아이템이 템포·피치·다음 곡·EQ에 개입", L"按大小生成迷宫；道具干预速度、音高、下一曲、EQ", L"متاهة حسب الحجم؛ العناصر تؤثر على الإيقاع والطبقة والمسار وEQ", L"Лабиринт по размеру; предметы влияют на темп, высоту, трек, EQ", L"Labyrinth nach Größe; Items greifen in Tempo, Tonhöhe, Titel, EQ ein",
			L"Labirinto por tamanho; itens afetam tempo, tom, faixa, EQ", L"Doolhof op grootte; items grijpen in op tempo, toon, nummer, EQ", L"Labirynt wg rozmiaru; przedmioty wpływają na tempo, wysokość, utwór, EQ", L"Boyuta göre labirent; öğeler tempo, perde, parça, EQ’ye müdahale eder"));
	menu->AddCommand(ID_MP_OMAKETACTICS,
		LL14(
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
			L"Taktik simülasyon RPG \"Raira X - Cyclonation Mootos -\""),
		LL14(L"ファンタジー風のターン制シミュレーション。キャラを育てて全100ステージに挑みます", L"Fantasy turn-based tactics; train characters and take on 100 stages", L"Tactique au tour par tour fantasy ; entraînez vos héros sur 100 niveaux", L"Tattica a turni fantasy; allena i personaggi in 100 livelli", L"Táctica por turnos de fantasía; entrena personajes en 100 fases",
			L"판타지 턴제 시뮬레이션. 캐릭터를 키워 100스테이지에 도전", L"奇幻回合制战棋；培养角色挑战全100关", L"تكتيكات فانتازيا بالأدوار؛ درّب الشخصيات وتحدَّ 100 مرحلة", L"Фэнтезийная пошаговая тактика; развивайте героев и пройдите 100 этапов", L"Rundenbasierte Fantasy-Taktik; Figuren trainieren, 100 Stufen meistern",
			L"Tática por turnos de fantasia; treine personagens em 100 fases", L"Fantasy-tactiek in beurten; train personages in 100 levels", L"Fantastyczna taktyka turowa; rozwijaj postacie przez 100 etapów", L"Fantastik sıra tabanlı taktik; karakter geliştir, 100 bölüme meydan oku"));
	menu->SetLastItemBold(TRUE);
	AddTacBgmQualityItems(menu);
}

static void AddTacBgmQualityItems(CCustomPopupMenu* menu)
{
	if (!menu) return;
	menu->AddSeparator();
	menu->AddCheck(ID_MP_TAC_BGM_OGG,
		LL14(L"音質  ogg", L"Quality  ogg", L"Qualité  ogg", L"Qualità  ogg", L"Calidad  ogg",
			L"음질  ogg", L"音质  ogg", L"الجودة  ogg", L"Качество  ogg", L"Qualität  ogg",
			L"Qualidade  ogg", L"Kwaliteit  ogg", L"Jakość  ogg", L"Kalite  ogg"),
		savedata.tacBgmHires == 0,
		LL14(L"曲ファイルのレートで再生します。多くは 48kHz で、敗北曲は別のレートです",
			L"Plays at the file rate. Most tracks are 48 kHz; the defeat track differs",
			L"Lecture au taux du fichier. La plupart sont en 48 kHz ; la défaite diffère",
			L"Riproduce alla frequenza del file. Quasi tutto è a 48 kHz; la sconfitta differisce",
			L"Reproduce a la tasa del archivo. Casi todo es a 48 kHz; la derrota difiere",
			L"파일 레이트로 재생합니다. 대개 48kHz이고 패배곡은 다릅니다",
			L"按文件采样率播放。多为 48kHz，败北曲不同",
			L"التشغيل بمعدل الملف. الغالب 48 كيلوهرتز، وأغنية الهزيمة تختلف",
			L"Воспроизведение с частотой файла. Чаще 48 кГц, тема поражения иная",
			L"Wiedergabe mit der Dateirate. Meist 48 kHz, das Niederlage-Stück anders",
			L"Toca na taxa do arquivo. Quase tudo é 48 kHz; a derrota difere",
			L"Speelt op de bestandssnelheid. Meestal 48 kHz, het nederlaagstuk wijkt af",
			L"Odtwarzanie z częstotliwością pliku. Zwykle 48 kHz, utwór porażki jest inny",
			L"Dosya hızında çalar. Çoğu 48 kHz, yenilgi parçası farklıdır"),
		TRUE);
	menu->AddCheck(ID_MP_TAC_BGM_HIRES,
		LL14(L"音質  HiRes", L"Quality  HiRes", L"Qualité  HiRes", L"Qualità  HiRes", L"Calidad  HiRes",
			L"음질  HiRes", L"音质  HiRes", L"الجودة  HiRes", L"Качество  HiRes", L"Qualität  HiRes",
			L"Qualidade  HiRes", L"Kwaliteit  HiRes", L"Jakość  HiRes", L"Kalite  HiRes"),
		savedata.tacBgmHires != 0,
		LL14(L"96kHz / 24bit の暗号 FLAC。無いときは受け取り、効果音も 96kHz になります",
			L"Encrypted 96 kHz / 24-bit FLAC. Missing files are downloaded, and effects also run at 96 kHz",
			L"FLAC chiffré 96 kHz / 24 bits. Télécharge si absent, effets aussi à 96 kHz",
			L"FLAC cifrato a 96 kHz / 24 bit. Scarica se manca, effetti anche a 96 kHz",
			L"FLAC cifrado a 96 kHz / 24 bits. Descarga si falta, efectos también a 96 kHz",
			L"96kHz / 24bit 암호 FLAC. 없으면 받고, 효과음도 96kHz가 됩니다",
			L"96kHz / 24bit 加密 FLAC。没有就下载，音效也变为 96kHz",
			L"FLAC مشفر 96 كيلوهرتز / 24 بت. يُنزّل إن غاب، والمؤثرات 96 كيلوهرتز أيضا",
			L"Шифрованный FLAC 96 кГц / 24 бит. Скачивается при отсутствии, эффекты тоже 96 кГц",
			L"Verschlüsseltes 96-kHz/24-Bit-FLAC. Wird bei Fehlen geladen, Effekte ebenfalls 96 kHz",
			L"FLAC cifrado a 96 kHz / 24 bits. Baixa se faltar, efeitos também a 96 kHz",
			L"Versleutelde 96 kHz / 24-bit FLAC. Wordt opgehaald als het ontbreekt, effecten ook 96 kHz",
			L"Szyfrowany FLAC 96 kHz / 24 bit. Pobierany gdy brak, efekty też 96 kHz",
			L"96 kHz / 24 bit şifreli FLAC. Yoksa indirilir, efektler de 96 kHz olur"),
		TRUE);
}

void CMediaPlayerDlg::ShowRairaXMenu(CPoint screenPt)
{
	if (IsUpdateBonusBusy())
		return;
	CCustomPopupMenu menu;
	menu.SetAeroMode(FALSE);
	menu.SetSkipChrome(TRUE);
	menu.AddCommand(ID_MP_OMAKETACTICS,
		LL14(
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
			L"Taktik simülasyon RPG \"Raira X - Cyclonation Mootos -\""),
		LL14(L"ファンタジー風のターン制シミュレーションを開きます", L"Open the fantasy turn-based tactics", L"Ouvre la tactique fantasy au tour par tour", L"Apre la tattica fantasy a turni", L"Abre la táctica fantástica por turnos",
			L"판타지 턴제 시뮬레이션을 엽니다", L"打开奇幻回合制战棋", L"يفتح التكتيك الخيالي بالأدوار", L"Открыть фэнтезийную пошаговую тактику", L"Öffnet die rundenbasierte Fantasy-Taktik",
			L"Abre a tática de fantasia por turnos", L"Opent de fantasy-tactiek in beurten", L"Otwiera fantastyczną taktykę turową", L"Fantastik sıra tabanlı taktiği açar"));
	menu.SetLastItemBold(TRUE);
	AddTacBgmQualityItems(&menu);
	const UINT cmd = menu.Track(screenPt, this);
	if (cmd)
		PostMessage(WM_COMMAND, cmd);
}

void CMediaPlayerDlg::OnMpTacBgmOgg()
{
	if (IsUpdateBonusBusy())
		return;
	TacBgmQualitySet(0);
}

void CMediaPlayerDlg::OnMpTacBgmHires()
{
	if (IsUpdateBonusBusy())
		return;
	TacBgmQualitySet(1);
}

void CMediaPlayerDlg::OnBotOmake()
{
	if (IsUpdateBonusBusy())
		return;
	CCustomPopupMenu menu;
	menu.SetAeroMode(FALSE);
	menu.SetSkipChrome(TRUE);
	AddOmakeMenuItems(&menu);
	CRect r;
	if (m_botOmake.GetSafeHwnd())
		m_botOmake.GetWindowRect(&r);
	else
		GetCursorPos(&r.TopLeft());
	const UINT cmd = menu.Track(CPoint(r.left, r.bottom), this);
	if (cmd)
		PostMessage(WM_COMMAND, cmd);
}
void CMediaPlayerDlg::OnMpRemote()
{
	CloseMpRemoteDlgIfOpen();
	savedata.mpRemoteOn = savedata.mpRemoteOn ? 0 : 1;
	if (savedata.mpRemotePort < 1024 || savedata.mpRemotePort > 65535)
		savedata.mpRemotePort = 8765;
	MpPersistSavedataQuick();
	MpRemoteEnsureRunning(GetSafeHwnd());
}
void CMediaPlayerDlg::OnMpRemoteDlg() { OpenMpRemoteDlgModeless(this); }
void CMediaPlayerDlg::OnMpRemoteBrowser() { MpRemoteOpenInBrowser(); }
void CMediaPlayerDlg::OnMpSsViz() { OpenMpSsVizModeless(this); }
void CMediaPlayerDlg::OnMpVideoExtract() { MpOnVideoExtract(this); }
void CMediaPlayerDlg::OnMpVideoReplace() { MpOnVideoReplaceAudio(this); }
void CMediaPlayerDlg::OnMpGamePreset() { MpOnGameCapturePreset(this, ID_MP_GCP_1080_60); }
void CMediaPlayerDlg::OnMpGcpRange(UINT nID) { MpOnGameCapturePreset(this, nID); }
void CMediaPlayerDlg::OnMpMidiIn() { MpOnMidiInToggle(this); }
LRESULT CMediaPlayerDlg::OnMpTransportCmd(WPARAM wParam, LPARAM lParam)
{
	return MpAddonsOnTransportCmd(this, wParam, lParam);
}

static CString MpCompactRate(int hz)
{
	CString s;
	if (hz <= 0) return s;
	if (hz % 1000 == 0)
		s.Format(L"%dkHz", hz / 1000);
	else if (hz % 100 == 0)
		s.Format(L"%.1fkHz", hz / 1000.0);
	else
		s.Format(L"%dHz", hz);
	return s;
}

static CString MpCompactAudioPiece(int rate, int ch, int bits)
{
	CString out;
	const int b = abs(bits);
	const CString rateS = MpCompactRate(rate);
	const CString chS = ChannelLayoutLabel(ch);
	if (b > 0 && !rateS.IsEmpty())
		out.Format(L"%dbit · %s · %s", b, (LPCTSTR)rateS, (LPCTSTR)chS);
	else if (!rateS.IsEmpty())
		out.Format(L"%s · %s", (LPCTSTR)rateS, (LPCTSTR)chS);
	return out;
}

CString CMediaPlayerDlg::MpTechFormatLine() const
{
	CString fmt;
	if (::IsWindow(m_os.GetSafeHwnd()))
		m_os.GetWindowText(fmt);
	fmt.Trim();

	CString audio = MpCompactAudioPiece(XfDisplaySrcRate(), XfDisplaySrcCh(), XfDisplaySrcBits());
	{
		const int sr = XfDisplaySrcRate();
		const int sc = XfDisplaySrcCh();
		int sb = abs(XfDisplaySrcBits());
		if (!(sb == 8 || sb == 16 || sb == 24 || sb == 32))
			sb = 16;
		const int upVis = (sr > 0 && g_ds_pcm_rate > 0
			&& (sr != g_ds_pcm_rate || sc != g_ds_pcm_ch || sb != g_ds_pcm_bits));
		if (upVis) {
			const CString dst = MpCompactAudioPiece(g_ds_pcm_rate, g_ds_pcm_ch, g_ds_pcm_bits);
			if (!dst.IsEmpty() && dst.CompareNoCase(audio) != 0) {
				CString both;
				both.Format(L"%s  %s  %s", (LPCTSTR)audio, AudioUpscaleFlowSymbol(), (LPCTSTR)dst);
				audio = both;
			}
		}
	}

	CString rg;
	if (savedata.pro_rg_mode == 1)
		rg = LL14(L"音量補正:曲", L"ReplayGain:Track", L"ReplayGain:Piste", L"ReplayGain:Traccia", L"ReplayGain:Pista", L"재생볼륨:곡", L"音量补偿:曲", L"تصحيح الصوت:مقطع", L"ReplayGain:Трек", L"ReplayGain:Titel", L"ReplayGain:Faixa", L"ReplayGain:Track", L"ReplayGain:Utwór", L"ReplayGain:Parça");
	else if (savedata.pro_rg_mode == 2)
		rg = LL14(L"音量補正:アルバム", L"ReplayGain:Album", L"ReplayGain:Album", L"ReplayGain:Album", L"ReplayGain:Álbum", L"재생볼륨:앨범", L"音量补偿:专辑", L"تصحيح الصوت:ألبوم", L"ReplayGain:Альбом", L"ReplayGain:Album", L"ReplayGain:Álbum", L"ReplayGain:Album", L"ReplayGain:Album", L"ReplayGain:Albüm");
	else
		rg = LL14(L"音量補正:オフ", L"ReplayGain:Off", L"ReplayGain:Off", L"ReplayGain:Off", L"ReplayGain:Off", L"재생볼륨:끔", L"音量补偿:关", L"تصحيح الصوت:إيقاف", L"ReplayGain:Выкл", L"ReplayGain:Aus", L"ReplayGain:Off", L"ReplayGain:Uit", L"ReplayGain:Wył", L"ReplayGain:Kapalı");

	CString line;
	if (!fmt.IsEmpty() && !audio.IsEmpty())
		line.Format(L"%s · %s · %s", (LPCTSTR)fmt, (LPCTSTR)audio, (LPCTSTR)rg);
	else if (!fmt.IsEmpty())
		line.Format(L"%s · %s", (LPCTSTR)fmt, (LPCTSTR)rg);
	else if (!audio.IsEmpty())
		line.Format(L"%s · %s", (LPCTSTR)audio, (LPCTSTR)rg);
	else
		line = rg;

	extern int kbps;
	if (kbps > 0) {
		CString bp;
		bp.Format(L"%dkbps", kbps);
		line += L" · ";
		line += bp;
	}
	{
		const CString extra = MpFeatStatusLine();
		if (!extra.IsEmpty()) {
			line += L" · ";
			line += extra;
		}
	}
	return line;
}

namespace {

class CMpCheatSheetDlg : public CDialog
{
public:
	enum { IDD = IDD_MP_CHEATSHEET };
	explicit CMpCheatSheetDlg(CWnd* pParent = nullptr) : CDialog(IDD, pParent) {}
protected:
	virtual BOOL OnInitDialog();
	virtual void PostNcDestroy();
	virtual void OnOK();
	virtual void OnCancel();
	afx_msg void OnPaint();
	afx_msg BOOL OnEraseBkgnd(CDC* pDC);
	afx_msg void OnClose();
	DECLARE_MESSAGE_MAP()
};

BEGIN_MESSAGE_MAP(CMpCheatSheetDlg, CDialog)
	ON_WM_PAINT()
	ON_WM_ERASEBKGND()
	ON_WM_CLOSE()
END_MESSAGE_MAP()

BOOL CMpCheatSheetDlg::OnInitDialog()
{
	CDialog::OnInitDialog();
	CCC_ApplyWindowIconFromTemplate(this, IDD);
	ModifyStyleEx(0, WS_EX_DLGMODALFRAME, SWP_FRAMECHANGED);
	SetWindowText(LL14(
		L"メディアプレイヤー操作ガイド", L"Media Player Guide", L"Guide lecteur", L"Guida Media Player",
		L"Guía Media Player", L"미디어 플레이어 가이드", L"媒体播放器指南", L"دليل المشغّل",
		L"Руководство плеера", L"Media-Player-Anleitung", L"Guia Media Player", L"Mediaspeler-gids",
		L"Przewodnik Media Player", L"Medya Oynatıcı kılavuzu"));
	if (CWnd* pOk = GetDlgItem(IDOK))
		pOk->SetWindowText(LL14(L"閉じる", L"Close", L"Fermer", L"Chiudi", L"Cerrar", L"닫기", L"关闭", L"إغلاق",
			L"Закрыть", L"Schließen", L"Fechar", L"Sluiten", L"Zamknij", L"Kapat"));
	return TRUE;
}

void CMpCheatSheetDlg::OnOK() { DestroyWindow(); }
void CMpCheatSheetDlg::OnCancel() { DestroyWindow(); }
void CMpCheatSheetDlg::OnClose() { DestroyWindow(); }

void CMpCheatSheetDlg::PostNcDestroy()
{
	CDialog::PostNcDestroy();
	if (g_mpHelpDlg == this)
		g_mpHelpDlg = nullptr;
	delete this;
}

BOOL CMpCheatSheetDlg::OnEraseBkgnd(CDC* pDC)
{
	CRect rc; GetClientRect(&rc);
	pDC->FillSolidRect(rc, RGB(248, 248, 252));
	return TRUE;
}

void CMpCheatSheetDlg::OnPaint()
{
	CPaintDC pdc(this);
	CCC_GdiHelpPaint hp;
	if (!CCC_GdiHelpBeginPaint(this, pdc, hp))
		return;
	CDC& dc = hp.mem;
	CRect rc = hp.rc;
	const int footerH = hp.footerH;
	dc.SetBkMode(TRANSPARENT);
	CFont* oldFont = dc.SelectObject(GetFont());

	TEXTMETRIC tm{};
	dc.GetTextMetrics(&tm);
	const int lh = max(13, tm.tmHeight + tm.tmExternalLeading);
	const int titleLh = lh + 1;
	CBrush frameBrush(RGB(130, 130, 150));

	auto title = [&](int x, int y, LPCTSTR t) {
		dc.SetTextColor(RGB(55, 45, 85));
		dc.TextOut(x, y, t);
	};
	auto body = [&](int x, int y, LPCTSTR t) {
		dc.SetTextColor(RGB(65, 65, 80));
		dc.TextOut(x, y, t);
	};
	auto muted = [&](int x, int y, LPCTSTR t) {
		dc.SetTextColor(RGB(100, 100, 115));
		dc.TextOut(x, y, t);
	};

	int y = 4;
	const int L = 10;
	const int R = rc.Width() / 2 + 4;
	title(L, y, LL14(L"メディアプレイヤー操作ガイド（詳細）", L"Media Player — Detailed Guide", L"Guide détaillé Media Player", L"Guida dettagliata Media Player",
		L"Guía detallada Media Player", L"미디어 플레이어 상세 가이드", L"媒体播放器详细指南", L"دليل المشغّل التفصيلي",
		L"Подробное руководство плеера", L"Media-Player — ausführliche Anleitung", L"Guia detalhado Media Player", L"Gedetailleerde mediaspeler-gids",
		L"Szczegółowy przewodnik Media Player", L"Medya Oynatıcı ayrıntılı kılavuz"));
	y += titleLh;
	muted(L, y, LL14(
		L"らいら向け再生画面。バナー・リスト・歌詞・連携ツールの全体像です。キャプション右の ? からも開けます。",
		L"Raira playback screen. Overview of banner, list, lyrics, linked tools. Also from caption ?.",
		L"Écran Raira. Aperçu bannière, liste, paroles, outils. Aussi via ? de la légende.",
		L"Schermata Raira. Panoramica banner, lista, testi, strumenti. Anche da ? didascalia.",
		L"Pantalla Raira. Resumen banner, lista, letras, herramientas. También desde ? del título.",
		L"라이라 재생 화면. 배너·목록·가사·연동 도구 개요. 캡션 ? 로도 열립니다.",
		L"面向莱拉的播放界面。横幅、列表、歌词与联动工具总览。也可从标题栏 ? 打开。",
		L"شاشة رايرا. نظرة على البانر والقائمة والكلمات والأدوات. أيضاً من ? الشريط.",
		L"Экран Райра. Обзор баннера, списка, текста и окон. Также с ? в заголовке.",
		L"Raira-Fenster. Überblick Banner, Liste, Text, Tools. Auch per ? in der Titelleiste.",
		L"Tela Raira. Visão de banner, lista, letras e ferramentas. Também pelo ? da legenda.",
		L"Raira-scherm. Overzicht banner, lijst, tekst, tools. Ook via ? in de titel.",
		L"Ekran Raira. Przegląd banera, listy, tekstu i narzędzi. Też z ? na belce.",
		L"Raira ekranı. Banner, liste, söz ve araçların özeti. Başlıktaki ? ile de açılır."));
	y += lh + 3;
	y = CCC_GdiHelpDrawSoftDemoPair(dc, L, y, rc.Width() - L * 2, min(140, max(112, rc.Height() / 5)),
		CCC_HELPDEMO_KSPECTRUM);

	// mini map
	{
		const int gx = L, gy = y, gw = min(520, rc.Width() - L * 2), gh = lh * 2 + 10;
		dc.FillSolidRect(gx, gy, gw, gh, RGB(245, 246, 250));
		dc.FillSolidRect(gx + 4, gy + 5, 40, gh - 10, RGB(160, 195, 240));
		dc.FillSolidRect(gx + 50, gy + 5, 70, gh - 10, RGB(255, 210, 160));
		dc.FillSolidRect(gx + 126, gy + 5, 48, gh - 10, RGB(130, 205, 140));
		dc.FillSolidRect(gx + 180, gy + 5, 52, gh - 10, RGB(240, 210, 160));
		dc.FillSolidRect(gx + 238, gy + 5, 48, gh - 10, RGB(220, 190, 245));
		dc.FillSolidRect(gx + 292, gy + 5, 56, gh - 10, RGB(255, 180, 120));
		dc.FillSolidRect(gx + 354, gy + 5, 44, gh - 10, RGB(180, 220, 200));
		dc.SetTextColor(RGB(35, 35, 50));
		dc.TextOut(gx + 10, gy + 7, L"Lib");
		dc.TextOut(gx + 58, gy + 7, L"Banner");
		dc.TextOut(gx + 134, gy + 7, L"Play");
		dc.TextOut(gx + 188, gy + 7, L"Sound");
		dc.TextOut(gx + 246, gy + 7, L"List");
		dc.TextOut(gx + 300, gy + 7, L"Lyrics");
		dc.TextOut(gx + 360, gy + 7, L"Tools");
		dc.FrameRect(CRect(gx, gy, gx + gw, gy + gh), &frameBrush);
		y = gy + gh + 4;
	}

	int yL = y, yR = y;

	title(L, yL, LL14(L"バナー / ジャケット", L"Banner / Jacket", L"Bannière / Pochette", L"Banner / Copertina",
		L"Banner / Carátula", L"배너 / 자켓", L"横幅 / 封面", L"البانر / الغلاف",
		L"Баннер / Обложка", L"Banner / Cover", L"Banner / Capa", L"Banner / Omslag",
		L"Baner / Okładka", L"Banner / Kapak")); yL += titleLh;
	body(L, yL, LL14(L"・中央バナー …… スペアナ＋曲情報。幅を広げると左にジャケット分離", L"· Center banner …… spectrum + info. Wider window splits jacket left", L"· Bannière …… spectre + infos. Largeur → pochette à gauche", L"· Banner …… spettro + info. Largo → copertina a sinistra",
		L"· Banner …… espectro + info. Ancho → carátula a la izq.", L"· 중앙 배너 …… 스펙트럼+정보. 넓히면 왼쪽 자켓 분리", L"· 中央横幅 …… 频谱+信息。加宽后左侧分离封面", L"· البانر …… طيف+معلومات. التوسيع يفصل الغلاف يساراً",
		L"· Баннер …… спектр + инфо. Шире — обложка слева", L"· Banner …… Spektrum+Info. Breiter → Cover links", L"· Banner …… espectro+info. Mais largo → capa à esquerda", L"· Banner …… spectrum+info. Breder → omslag links",
		L"· Baner …… widmo+info. Szersze → okładka z lewej", L"· Banner …… spektrum+bilgi. Genişleyince kapak sola")); yL += lh;
	body(L, yL, LL14(L"・右クリック …… スペアナ様式(バー/ミラー/波形)・連携起動・本ガイド", L"· Right-click …… spectrum style, linked tools, this guide", L"· Clic droit …… style spectre, outils, ce guide", L"· Destro …… stile spettro, strumenti, guida",
		L"· Clic der. …… estilo espectro, herramientas, guía", L"· 우클릭 …… 스펙트럼 양식·연동·이 가이드", L"· 右键 …… 频谱样式、联动、本指南", L"· يمين …… نمط الطيف والأدوات وهذا الدليل",
		L"· ПКМ …… стиль спектра, окна, это руководство", L"· Rechtsklick …… Spektrumstil, Tools, Guide", L"· Direito …… estilo espectro, ferramentas, guia", L"· Rechtsklik …… spectrumstijl, tools, gids",
		L"· PPM …… styl widma, narzędzia, przewodnik", L"· Sağ tık …… spektrum stili, araçlar, kılavuz")); yL += lh;
	body(L, yL, LL14(L"・ジャケットボタン …… 埋め込み/外部画像の表示切替", L"· Jacket button …… toggle embedded/external cover art", L"· Pochette …… bascule image intégrée/externe", L"· Copertina …… alterna arte incorporata/esterna",
		L"· Carátula …… alternar arte embebida/externa", L"· 자켓 버튼 …… 내장/외부 커버 전환", L"· 封面按钮 …… 切换内嵌/外部封面", L"· زر الغلاف …… تبديل غلاف مضمّن/خارجي",
		L"· Обложка …… встроенное/внешнее изображение", L"· Cover-Taste …… eingebettet/extern umschalten", L"· Capa …… alternar arte embutida/externa", L"· Omslag …… wissel ingebed/extern",
		L"· Okładka …… przełącz osadzoną/zewnętrzną", L"· Kapak …… gömülü/dış kapak geçişi")); yL += lh;
	body(L, yL, LL14(L"・残時間リング …… ジャケット上に残り時間と弧", L"· Remaining ring …… time+arc on jacket", L"· Anneau restant …… temps+arc sur pochette", L"· Anello rest …… tempo+arco su copertina",
		L"· Anillo resto …… tiempo+arco en carátula", L"· 남은시간 링 …… 자켓에 시간+호", L"· 剩余环 …… 封面上时间+弧", L"· حلقة المتبقي …… وقت+قوس على الغلاف",
		L"· Кольцо остатка …… время+дуга на обложке", L"· Restzeit-Ring …… Zeit+Bogen auf Cover", L"· Anel restante …… tempo+arco na capa", L"· Restring …… tijd+boog op omslag",
		L"· Pierścień …… czas+łuk na okładce", L"· Kalan halka …… kapakta süre+yay")); yL += lh;
	body(L, yL, LL14(L"・バナー右上 …… φ/LR相関。右クリック「位相相関メーター」でON/OFF（アナライザーと共通）", L"· Banner top-right …… φ/LR corr. RMB toggle (shared with Analyzer)", L"· Bannière …… φ/LR. Clic droit ON/OFF (partagé Analyseur)", L"· Banner …… φ/LR. Destro ON/OFF (condiviso Analizzatore)",
		L"· Banner …… φ/LR. Clic der. ON/OFF (compartido Analizador)", L"· 배너 우측 …… φ/LR. 우클릭 ON/OFF(애널라이저 공통)", L"· 横幅右上 …… φ/LR。右键开/关（与分析器共用）", L"· البانر …… φ/LR. يمين ON/OFF (مشترك مع المحلل)",
		L"· Баннер …… φ/LR. ПКМ ON/OFF (общее с анализатором)", L"· Banner …… φ/LR. RMB ON/OFF (geteilt mit Analyzer)", L"· Banner …… φ/LR. Direito ON/OFF (compartilhado)", L"· Banner …… φ/LR. Rechtsklik ON/OFF (gedeeld)",
		L"· Baner …… φ/LR. PPM ON/OFF (wspólne z Analizatorem)", L"· Banner …… φ/LR. Sağ tık ON/OFF (Analyzer ile ortak)")); yL += lh + 2;

	title(R, yR, LL14(L"再生 / シーク / A-B", L"Play / Seek / A-B", L"Lecture / curseur / A-B", L"Play / cursore / A-B",
		L"Reproducir / búsqueda / A-B", L"재생 / 시크 / A-B", L"播放 / 定位 / A-B", L"تشغيل / بحث / A-B",
		L"Воспр. / поиск / A-B", L"Play / Suche / A-B", L"Reproduzir / busca / A-B", L"Afspelen / zoeken / A-B",
		L"Odtwórz / przewijanie / A-B", L"Çal / atlama / A-B")); yR += titleLh;
	body(R, yR, LL14(L"・▶ / ⏸ / ■ / |◀ ▶| …… 再生・一時停止・停止・前後曲", L"· ▶ / ⏸ / ■ / |◀ ▶| …… play, pause, stop, prev/next", L"· ▶ / ⏸ / ■ …… lire, pause, stop, préc/suiv", L"· ▶ / ⏸ / ■ …… play, pausa, stop, prec/succ",
		L"· ▶ / ⏸ / ■ …… play, pausa, stop, ant/sig", L"· ▶ / ⏸ / ■ …… 재생·일시정지·정지·이전/다음", L"· ▶ / ⏸ / ■ …… 播放、暂停、停止、上一/下一", L"· ▶ / ⏸ / ■ …… تشغيل، إيقاف مؤقت، إيقاف، سابق/تالٍ",
		L"· ▶ / ⏸ / ■ …… play, пауза, стоп, пред/след", L"· ▶ / ⏸ / ■ …… Play, Pause, Stop, zurück/weiter", L"· ▶ / ⏸ / ■ …… play, pausa, parar, ant/prox", L"· ▶ / ⏸ / ■ …… play, pauze, stop, vorige/volgende",
		L"· ▶ / ⏸ / ■ …… play, pauza, stop, poprz/nast", L"· ▶ / ⏸ / ■ …… play, duraklat, dur, önceki/sonraki")); yR += lh;
	body(R, yR, LL14(L"・シークバー …… ピンク帯=ループ。青つまみ=A-B。⇔でつまみ、他はシーク。左のロックでloop固定", L"· Seek …… pink=loop; blue=A-B; size-cursor moves thumbs. Lock pins loop", L"· Seek …… rose=boucle; bleu=A-B; verrou fixe la boucle", L"· Seek …… rosa=loop; blu=A-B; blocco fissa il loop",
		L"· Seek …… rosa=bucle; azul=A-B; bloqueo fija el bucle", L"· 시크 …… 분홍=루프; 파랑=A-B; 잠금으로 루프 고정", L"· 进度条 …… 粉=循环；蓝=A-B；锁定固定循环", L"· Seek …… وردي=حلقة؛ أزرق=A-B؛ القفل يثبت الحلقة",
		L"· Seek …… розовый=цикл; синий=A-B; блок фиксирует цикл", L"· Seek …… rosa=Schleife; blau=A-B; Sperre fixiert Schleife", L"· Seek …… rosa=loop; azul=A-B; trava fixa o loop", L"· Seek …… roze=lus; blauw=A-B; slot fixeert lus",
		L"· Seek …… rozowy=petla; niebieski=A-B; blokada pinuje petle", L"· Seek …… pembe=dongu; mavi=A-B; kilit donguyu sabitler")); yR += lh;
	body(R, yR, LL14(L"・Alt+ドラッグ …… 拍グリッドの位相(オフセット)をずらす。曲ごとに記憶", L"· Alt+drag …… shift beat-grid phase (offset). Saved per song", L"· Alt+glisser …… décaler la phase de grille. Par morceau", L"· Alt+trascina …… sfasa griglia. Per brano",
		L"· Alt+arrastrar …… desplaza fase de rejilla. Por pista", L"· Alt+드래그 …… 비트 그리드 위상 이동. 곡별 저장", L"· Alt+拖 …… 移动拍网格相位。按曲记忆", L"· Alt+سحب …… إزاحة طور الشبكة. لكل أغنية",
		L"· Alt+перетаскивание …… сдвиг фазы сетки. На трек", L"· Alt+Ziehen …… Beat-Raster-Phase. Pro Titel", L"· Alt+arrastar …… desloca fase da grade. Por faixa", L"· Alt+slepen …… verschuif beatrasterfase. Per nummer",
		L"· Alt+przeciągnij …… przesuń fazę siatki. Na utwór", L"· Alt+sürükle …… vuruş ızgarası fazını kaydır. Parça başına")); yR += lh;
	body(R, yR, LL14(L"・水色の下線 …… LRC時刻マーカー。クリックでシーク／A-B候補", L"· Cyan ticks …… LRC time marks. Click to seek / A-B candidate", L"· Traits cyan …… marques LRC. Clic = seek / A-B", L"· Tratti ciano …… marche LRC. Clic = seek / A-B",
		L"· Marcas cian …… LRC. Clic = seek / A-B", L"· 청록 눈금 …… LRC 시각. 클릭으로 시크/A-B", L"· 青色刻度 …… LRC 时刻。点击定位/A-B", L"· علامات سماوية …… LRC. نقر=seek/A-B",
		L"· Голубые метки …… LRC. Клик = seek / A-B", L"· Cyan-Striche …… LRC. Klick = Seek / A-B", L"· Marcas ciano …… LRC. Clique = seek / A-B", L"· Cyaan tikken …… LRC. Klik = seek / A-B",
		L"· Cyan znaczniki …… LRC. Klik = seek / A-B", L"· Camgöbeği işaret …… LRC. Tık = seek / A-B")); yR += lh;
	body(R, yR, LL14(L"・ホバー …… 波形があるとき拡大ルーペ（局所拡大）", L"· Hover …… local waveform magnifier when peaks exist", L"· Survol …… loupe d'onde locale", L"· Passaggio …… lente sull'onda",
		L"· Pasar …… lupa de onda local", L"· 호버 …… 파형 확대 루페", L"· 悬停 …… 局部波形放大镜", L"· مرور …… عدسة موجة محلية",
		L"· Наведение …… лупа волны", L"· Hover …… Wellen-Lupe", L"· Hover …… lupa de onda local", L"· Hover …… lokale golflens",
		L"· Najechanie …… lupa fali", L"· Üzerine gel …… yerel dalga büyüteci")); yR += lh;
	body(R, yR, LL14(L"・波形 …… 最奥に表示。再生で埋まり、WAVは全体概観に置換。右クリックでON/OFF", L"· Wave …… backmost layer; fills live, WAV gets full overview. RMB toggle", L"· Onde …… couche arrière; se remplit en live. Clic droit ON/OFF", L"· Onda …… strato posteriore; si riempie in live. Destro ON/OFF",
		L"· Onda …… capa trasera; se llena en vivo. Clic der. ON/OFF", L"· 파형 …… 최후층. 재생으로 채워지고 WAV는 전체 개요. 우클릭 ON/OFF", L"· 波形 …… 最底层；播放中填充，WAV换全曲概览。右键开/关", L"· الموجة …… أبعد طبقة؛ تُملأ أثناء التشغيل. يمين ON/OFF",
		L"· Волна …… самый задний слой; заполняется live. ПКМ ON/OFF", L"· Welle …… hinterste Ebene; fuellt sich live. RMB ON/OFF", L"· Onda …… camada de fundo; preenche ao vivo. Direito ON/OFF", L"· Golf …… achterste laag; vult live. Rechtsklik ON/OFF",
		L"· Fala …… najdalsza warstwa; wypełnia się live. PPM ON/OFF", L"· Dalga …… en arkadaki katman; canlı dolar. Sağ tık ON/OFF")); yR += lh;
	body(R, yR, LL14(L"・A / B / A-B解除 …… 区間ループ。フェードアウトも下部にあり", L"· A / B / Clear …… section loop. Fade-out is at the bottom", L"· A / B / Effacer …… boucle de section. Fondu en bas", L"· A / B / Cancella …… loop di sezione. Fade in basso",
		L"· A / B / Borrar …… bucle de sección. Fade abajo", L"· A / B / 해제 …… 구간 루프. 페이드는 하단", L"· A / B / 清除 …… 区间循环。淡出在底部", L"· A / B / مسح …… حلقة مقطع. التلاشي في الأسفل",
		L"· A / B / Сброс …… петля участка. Затухание внизу", L"· A / B / Aus …… Abschnittsloop. Fade unten", L"· A / B / Limpar …… loop de seção. Fade embaixo", L"· A / B / Uit …… sectielus. Fade onderaan",
		L"· A / B / Wyczyść …… pętla odcinka. Fade na dole", L"· A / B / Sil …… bölüm döngüsü. Fade altta")); yR += lh;
	body(R, yR, LL14(L"・R …… 現在±フレーズ秒をA-B。1-8 …… キュージャンプ。F2 …… タグ編集（複数選択はまとめて編集）", L"· R …… phrase A-B. 1-8 …… cue jump. F2 …… edit tags (multi-select: batch edit)", L"· R …… phrase A-B. 1-8 …… cues. F2 …… tags (multi: édition groupée)", L"· R …… frase A-B. 1-8 …… cue. F2 …… tag (multi: modifica in blocco)",
		L"· R …… frase A-B. 1-8 …… cues. F2 …… etiquetas (multi: edición por lote)", L"· R …… 프레이즈 A-B. 1-8 …… 큐. F2 …… 태그 (다중: 일괄 편집)", L"· R …… 乐句A-B。1-8 …… 标记。F2 …… 标签（多选：批量编辑）", L"· R …… عبارة A-B. 1-8 …… إشارات. F2 …… وسوم (متعدد: تحرير دفعي)",
		L"· R …… фраза A-B. 1-8 …… метки. F2 …… теги (несколько: пакетное правки)", L"· R …… Phrase A-B. 1-8 …… Cues. F2 …… Tags (Mehrfach: Sammelbearbeitung)", L"· R …… frase A-B. 1-8 …… cues. F2 …… tags (multi: edição em lote)", L"· R …… frase A-B. 1-8 …… cues. F2 …… tags (multi: batch bewerken)",
		L"· R …… fraza A-B. 1-8 …… cue. F2 …… tagi (wiele: edycja zbiorcza)", L"· R …… cumle A-B. 1-8 …… cue. F2 …… etiket (çoklu: toplu düzenleme)")); yR += lh;
	body(R, yR, LL14(L"・Sleep(ツール右クリック) …… 15/30/60分後にフェード停止", L"· Sleep (tools RMB) …… fade-stop after 15/30/60 min", L"· Sleep …… arret après 15/30/60 min", L"· Sleep …… stop dopo 15/30/60 min",
		L"· Sleep …… parar tras 15/30/60 min", L"· Sleep …… 15/30/60분 후 페이드 정지", L"· Sleep …… 15/30/60分钟后淡出停止", L"· Sleep …… توقف بعد 15/30/60 د",
		L"· Sleep …… стоп через 15/30/60 мин", L"· Sleep …… Stop nach 15/30/60 Min", L"· Sleep …… parar apos 15/30/60 min", L"· Sleep …… stop na 15/30/60 min",
		L"· Sleep …… stop po 15/30/60 min", L"· Sleep …… 15/30/60 dk sonra dur")); yR += lh + 2;

	y = max(yL, yR) + 2;
	yL = y; yR = y;

	title(L, yL, LL14(L"サウンド調整", L"Sound controls", L"Réglages son", L"Controlli audio",
		L"Controles de sonido", L"사운드 조절", L"声音调节", L"ضبط الصوت",
		L"Звук", L"Soundregler", L"Controles de som", L"Geluidsregelaars",
		L"Regulacja dźwięku", L"Ses ayarları")); yL += titleLh;
	body(L, yL, LL14(L"・主音量 / DS音量 / KPI音量 …… 系統別レベル", L"· Master / DS / KPI volume …… per-path levels", L"· Volume maître / DS / KPI", L"· Volume master / DS / KPI",
		L"· Volumen máster / DS / KPI", L"· 주음량 / DS / KPI …… 경로별 레벨", L"· 主音量 / DS / KPI …… 各通路电平", L"· مستوى رئيسي / DS / KPI",
		L"· Громкость master / DS / KPI", L"· Master / DS / KPI-Lautstaerke", L"· Volume master / DS / KPI", L"· Master / DS / KPI-volume",
		L"· Głośność master / DS / KPI", L"· Ana / DS / KPI ses")); yL += lh;
	body(L, yL, LL14(L"・テンポ / ピッチ …… 再生速度と音程（曲ごと保存可）", L"· Tempo / Pitch …… speed and pitch (can save per song)", L"· Tempo / Hauteur …… vitesse et hauteur (par morceau)", L"· Tempo / Pitch …… velocità e altezza (per brano)",
		L"· Tempo / Tono …… velocidad y tono (por pista)", L"· 템포 / 피치 …… 속도·음정(곡별 저장 가능)", L"· 速度 / 音高 …… 可按曲保存", L"· الإيقاع / الطبقة …… السرعة والطبقة (لكل أغنية)",
		L"· Темп / Высота …… скорость и тон (на трек)", L"· Tempo / Pitch …… Tempo und Tonhoehe (pro Titel)", L"· Tempo / Tom …… velocidade e tom (por faixa)", L"· Tempo / Pitch …… snelheid en toonhoogte (per nummer)",
		L"· Tempo / Pitch …… prędkość i wysokość (na utwór)", L"· Tempo / Pitch …… hız ve perde (parça başına)")); yL += lh;
	body(L, yL, LL14(L"・マイクミックス / レベル …… WAV保存時などにマイクを混ぜる", L"· Mic mix / level …… blend mic (e.g. while saving WAV)", L"· Mix micro …… mélanger le micro (ex. WAV)", L"· Mix micro …… mescola microfono (es. WAV)",
		L"· Mezcla micro …… mezclar micro (p. ej. WAV)", L"· 마이크 믹스 …… WAV 저장 등에 마이크 혼합", L"· 麦克风混音 …… 如保存 WAV 时混入麦克风", L"· مزج الميك …… خلط الميك (مثل حفظ WAV)",
		L"· Микс микрофона …… подмешать (напр. при WAV)", L"· Mikrofon-Mix …… Mikro beim WAV-Speichern mischen", L"· Mix micro …… misturar micro (ex. WAV)", L"· Mic-mix …… microfoon mengen (bijv. WAV)",
		L"· Mix mikrofonu …… zmieszaj mik (np. przy WAV)", L"· Mikrofon karışımı …… WAV kaydında mik karıştır")); yL += lh + 2;

	title(R, yR, LL14(L"プレイリスト操作", L"Playlist ops", L"Opérations liste", L"Operazioni playlist",
		L"Operaciones de lista", L"재생목록 조작", L"播放列表操作", L"عمليات القائمة",
		L"Операции плейлиста", L"Playlist-Aktionen", L"Operações de lista", L"Afspeellijst-acties",
		L"Operacje listy", L"Liste işlemleri")); yR += titleLh;
	body(R, yR, LL14(L"・連続 / ループ / ランダム …… 再生モード。ランダムはリスト内を無作為（同曲連続なし）", L"· Continuous / Loop / Random …… modes. Random picks in-list (no same-track twice)", L"· Continue / Boucle / Aléatoire …… modes. Aléatoire dans la liste", L"· Continua / Loop / Casuale …… modalità. Casuale nella lista",
		L"· Continua / Bucle / Aleatorio …… modos. Aleatorio en la lista", L"· 연속 / 루프 / 랜덤 …… 모드. 랜덤은 목록 내(같은 곡 연속 없음)", L"· 连续 / 循环 / 随机 …… 模式。随机为列表内（不连续同一曲）", L"· متتابع / حلقة / عشوائي …… أوضاع. عشوائي من القائمة",
		L"· Подряд / Цикл / Случайно …… режимы. Случайно в списке", L"· Folge / Schleife / Zufall …… Modi. Zufall in der Liste", L"· Contínuo / Loop / Aleatório …… modos. Aleatório na lista", L"· Doorlopend / Lus / Willekeurig …… modi. Willekeurig in de lijst",
		L"· Ciągłe / Pętla / Losowo …… tryby. Losowo na liscie", L"· Sürekli / Döngü / Rastgele …… modlar. Listeden rastgele")); yR += lh;
	body(R, yR, LL14(L"・終端コンボ …… 最後で停止 / 同じリスト繰返し / 次リスト / 全リスト循環", L"· End combo …… stop / repeat list / next list / cycle all", L"· Combo fin …… arret / repetter / suivante / toutes", L"· Combo fine …… stop / ripeti / successiva / cicla",
		L"· Combo final …… parar / repetir / siguiente / ciclar", L"· 끝 콤보 …… 정지 / 같은 목록 반복 / 다음 목록 / 전체 순환", L"· 结束组合框 …… 停止／重复本列表／下一列表／循环全部", L"· قائمة النهاية …… توقف / تكرار / التالية / تدوير الكل",
		L"· Комбо конца …… стоп / повтор / следующий / цикл всех", L"· End-Combo …… Stopp / wiederholen / naechste / alle", L"· Combo fim …… parar / repetir / proxima / ciclar", L"· Eind-combo …… stoppen / herhalen / volgende / alle",
		L"· Combo konca …… stop / powtorz / nastepna / cykl", L"· Bitiş kombosu …… dur / tekrarla / sonraki / dongule")); yR += lh;
	body(R, yR, LL14(L"・ループ回数 …… 空・0・-1=無制限（ループ曲は5分で次へ）。数字=回数（64bit上限）", L"· Loop count …… empty/0/-1=unlimited (looped tracks at 5 min). Number=count (64-bit max)", L"· Boucles …… vide/0/-1=illimite (5 min). Nombre=compte (64 bits)", L"· Loop …… vuoto/0/-1=illimitato (5 min). Numero=conteggio (64 bit)",
		L"· Bucles …… vacio/0/-1=ilimitado (5 min). Número=cuenta (64 bits)", L"· 루프 횟수 …… 공백·0·-1=무제한(루프 곡 5분). 숫자=횟수(64비트)", L"· 循环次数 …… 空/0/-1=无限（循环曲5分钟）。数字=次数（64位）", L"· عدد الحلقات …… فارغ/0/-1=غير محدود (5 دقائق). رقم=العدد",
		L"· Циклы …… пусто/0/-1=без лимита (5 мин). Число=счётчик (64 бит)", L"· Schleifen …… leer/0/-1=unbegrenzt (5 Min.). Zahl=Anzahl (64 Bit)", L"· Loops …… vazio/0/-1=ilimitado (5 min). Número=contagem (64 bits)", L"· Lussen …… leeg/0/-1=onbeperkt (5 min). Getal=aantal (64 bits)",
		L"· Petle …… puste/0/-1=bez limitu (5 min). Liczba=ilosc (64 bity)", L"· Döngü …… bos/0/-1=sinirsiz (5 dk). Sayi=adet (64 bit)")); yR += lh;
	body(R, yR, LL14(L"・名前変更 / リスト削除 / 曲削除 …… PL管理。D&Dで並べ替え", L"· Rename / Delete list / Remove …… manage PL. D&D to reorder", L"· Renommer / Suppr. liste / Retirer …… D&D pour trier", L"· Rinomina / Elimina lista / Rimuovi …… D&D per ordine",
		L"· Renombrar / Eliminar lista / Quitar …… D&D para ordenar", L"· 이름변경 / 목록삭제 / 곡삭제 …… D&D로 정렬", L"· 重命名 / 删列表 / 删曲 …… 拖放排序", L"· إعادة تسمية / حذف قائمة / حذف …… سحب للترتيب",
		L"· Переименовать / Удалить список / Удалить …… D&D порядок", L"· Umbenennen / Liste löschen / Entfernen …… D&D sortieren", L"· Renomear / Excluir lista / Remover …… D&D ordenar", L"· Hernoemen / Lijst wissen / Verwijder …… D&D ordenen",
		L"· Zmień nazwę / Usuń listę / Usuń …… D&D kolejność", L"· Yeniden adlandır / Liste sil / Parça sil …… D&D sırala")); yR += lh;
	body(R, yR, LL14(L"・m3u入出力 / 検索 / 絞り込み / 正規表現 / ▾ツール …… 並べ替え・Folder+", L"· m3u I/O / Find / Filter / Regex / ▾ tools …… sort & Folder+", L"· m3u / Recherche / Filtre / Regex / ▾ …… tri et Folder+", L"· m3u / Cerca / Filtro / Regex / ▾ …… ordina e Folder+",
		L"· m3u / Buscar / Filtro / Regex / ▾ …… orden y Folder+", L"· m3u / 검색 / 필터 / 정규식 / ▾ …… 정렬·Folder+", L"· m3u / 搜索 / 筛选 / 正则 / ▾ …… 排序与 Folder+", L"· m3u / بحث / تصفية / Regex / ▾ …… فرز و Folder+",
		L"· m3u / Поиск / Фильтр / Regex / ▾ …… сорт и Folder+", L"· m3u / Suche / Filter / Regex / ▾ …… Sort und Folder+", L"· m3u / Busca / Filtro / Regex / ▾ …… ordem e Folder+", L"· m3u / Zoeken / Filter / Regex / ▾ …… sorteren en Folder+",
		L"· m3u / Szukaj / Filtr / Regex / ▾ …… sort i Folder+", L"· m3u / Ara / Filtre / Regex / ▾ …… sırala ve Folder+")); yR += lh;
	body(R, yR, LL14(L"・名前の印 …… 橙SAV=曲ごと保存 / 青LRC=歌詞 / 桃WRD=MIMPI画面 / 緑MONO·LR·2.1…=ch / 藤16ch·32ch=MIDI / 金XG·88…=マップ。色タグ（PLの印列も同じ）", L"· Name marks …… amber SAV=per-song / blue LRC=lyrics / pink WRD=MIMPI screen / green MONO·LR·2.1…=ch / lavender 16ch·32ch=MIDI / gold XG·88…=map (same in PL Mark col)", L"· Marques …… orange SAV / bleu LRC / rose WRD=MIMPI / vert ch / parme 16ch·32ch=MIDI / or XG·88…=carte", L"· Segni …… arancio SAV / blu LRC / rosa WRD=MIMPI / verde ch / lilla 16ch·32ch=MIDI / oro XG·88…=mappa",
		L"· Marcas …… naranja SAV / azul LRC / rosa WRD=MIMPI / verde ch / lila 16ch·32ch=MIDI / oro XG·88…=mapa", L"· 이름 표시 …… 주황 SAV / 파랑 LRC / 분홍 WRD=MIMPI / 초록 ch / 연보라 16ch·32ch=MIDI / 금 XG·88…=맵", L"· 名称标记 …… 橙SAV / 蓝LRC / 桃WRD=MIMPI画面 / 绿ch / 藤16ch·32ch=MIDI / 金XG·88…=映射", L"· علامات …… برتقالي SAV / أزرق LRC / وردي WRD=MIMPI / أخضر ch / بنفسجي 16ch·32ch=MIDI / ذهبي XG·88…=خريطة",
		L"· Метки …… оранж. SAV / син. LRC / роз. WRD=MIMPI / зел. ch / сирен. 16ch·32ch=MIDI / зол. XG·88…=карта", L"· Zeichen …… orange SAV / blau LRC / rosa WRD=MIMPI / gruen ch / lila 16ch·32ch=MIDI / gold XG·88…=Karte", L"· Marcas …… laranja SAV / azul LRC / rosa WRD=MIMPI / verde ch / lilas 16ch·32ch=MIDI / ouro XG·88…=mapa", L"· Tekens …… oranje SAV / blauw LRC / roze WRD=MIMPI / groen ch / lila 16ch·32ch=MIDI / goud XG·88…=kaart",
		L"· Znaki …… pomarańcz. SAV / nieb. LRC / róż. WRD=MIMPI / ziel. ch / fiolet. 16ch·32ch=MIDI / złote XG·88…=mapa", L"· İşaret …… turuncu SAV / mavi LRC / pembe WRD=MIMPI / yeşil ch / eflatun 16ch·32ch=MIDI / altın XG·88…=harita")); yR += lh + 2;

	y = max(yL, yR) + 2;
	yL = y; yR = y;

	title(L, yL, LL14(L"ライブラリ / 履歴", L"Library / History", L"Bibliothèque / Historique", L"Libreria / Cronologia",
		L"Biblioteca / Historial", L"라이브러리 / 기록", L"媒体库 / 历史", L"المكتبة / السجل",
		L"Библиотека / История", L"Bibliothek / Verlauf", L"Biblioteca / Histórico", L"Bibliotheek / Geschiedenis",
		L"Biblioteka / Historia", L"Kitaplık / Geçmiş")); yL += titleLh;
	body(L, yL, LL14(L"・Lib …… 左ドロワー。ルート追加でフォルダを登録し曲を収集", L"· Lib …… left drawer. Add roots to register folders and collect tracks", L"· Lib …… tiroir. Ajouter des racines pour collecter", L"· Lib …… cassetto. Aggiungi root per raccogliere",
		L"· Lib …… cajón. Añadir raíces para recopilar", L"· Lib …… 왼쪽 드로어. 루트 추가로 폴더 등록", L"· Lib …… 左侧抽屉。添加根目录收集曲目", L"· Lib …… درج أيسر. أضف جذوراً لجمع المقاطع",
		L"· Lib …… левый ящик. Корни для сбора треков", L"· Lib …… linke Schublade. Roots zum Sammeln", L"· Lib …… gaveta. Adicionar raízes para coletar", L"· Lib …… lade. Roots toevoegen om te verzamelen",
		L"· Lib …… lewa szuflada. Dodaj korzenie by zbierać", L"· Lib …… sol çekmece. Kök ekleyip parça topla")); yL += lh;
	body(L, yL, LL14(L"・Hist …… 日付つき再生履歴(最大64)。ダブルクリックで再生（該当PLへ切替）", L"· Hist …… dated play history (max 64). Double-click to play (switch PL when found)", L"· Hist …… historique date (max 64). Double-clic pour lire", L"· Hist …… cronologia datata (max 64). Doppio clic",
		L"· Hist …… historial con fecha (max 64). Doble clic", L"· Hist …… 날짜 재생기록(최대64). 더블클릭으로 재생", L"· Hist …… 带日期历史(最多64)。双击播放", L"· Hist …… سجل بتاريخ (حتى 64). نقر مزدوج للتشغيل",
		L"· Hist …… история с датой (до 64). Двойной щелчок", L"· Hist …… datierte Historie (max 64). Doppelklick", L"· Hist …… histórico datado (max 64). Duplo clique", L"· Hist …… geschiedenis met datum (max 64)",
		L"· Hist …… historia z data (max 64). Dwuklik", L"· Hist …… tarihli geçmiş (max 64). Çift tıkla çal")); yL += lh + 2;

	title(R, yR, LL14(L"歌詞パネル", L"Lyrics panel", L"Panneau paroles", L"Pannello testi",
		L"Panel de letras", L"가사 패널", L"歌词面板", L"لوحة الكلمات",
		L"Панель текста", L"Textfenster", L"Painel de letras", L"Tekstpaneel",
		L"Panel tekstu", L"Söz paneli")); yR += titleLh;
	body(R, yR, LL14(L"・▾/▴ …… 左クリックで拡大。右クリックで歌詞メニュー（ウィンドウ表示・LRC微調整）", L"· ▾/▴ …… left-click expands. Right-click lyrics menu (window, LRC nudge)", L"· ▾/▴ …… clic gauche agrandit. Clic droit = menu paroles", L"· ▾/▴ …… clic sinistro espande. Clic destro = menu testi",
		L"· ▾/▴ …… clic izq. amplía. Clic der. = menú letra", L"· ▾/▴ …… 왼쪽 클릭 확대. 오른쪽 클릭=가사 메뉴", L"· ▾/▴ …… 左键扩大。右键=歌词菜单", L"· ▾/▴ …… نقر يسار للتوسيع. يمين=قائمة الكلمات",
		L"· ▾/▴ …… ЛКМ расширяет. ПКМ = меню текста", L"· ▾/▴ …… Linksklick erweitert. Rechtsklick = Textmenue", L"· ▾/▴ …… clique esq. amplia. Dir. = menu de letra", L"· ▾/▴ …… linksklik vergroot. Rechtsklik = tekstmenu",
		L"· ▾/▴ …… LPM rozszerza. PPM = menu tekstu", L"· ▾/▴ …… sol tik genisletir. Sag tik = soz menüsü")); yR += lh;
	body(R, yR, LL14(L"・拡大時はカラオケ風ビュー。同期LRCがあれば追従表示", L"· Expanded = karaoke-style view; follows synced LRC when present", L"· Agrandi = vue karaoké; suit LRC synchronisé", L"· Espanso = vista karaoke; segue LRC sincronizzato",
		L"· Ampliado = vista karaoke; sigue LRC sincronizado", L"· 확대 시 노래방 뷰. 동기 LRC 추종", L"· 扩大为卡拉OK风；有同步 LRC 则跟随", L"· موسّع = عرض كاريوكي؛ يتبع LRC المتزامن",
		L"· Расширение = караоке; следует за синхронным LRC", L"· Erweitert = Karaoke-Ansicht; folgt sync-LRC", L"· Ampliado = vista karaokê; segue LRC sincronizado", L"· Uitgeklapt = karaokeweergave; volgt sync-LRC",
		L"· Rozszerzony = widok karaoke; śledzi zsynchronizowane LRC", L"· Geniş = karaoke görünümü; senkron LRC izler")); yR += lh;
	body(R, yR, LL14(L"・歌詞ウィンドウ …… 常時最前面。不透明度・表示行数・フォントはウィンドウ右クリック", L"· Lyrics window …… always on top. Opacity/lines/font via window RMB", L"· Fenêtre paroles …… premier plan. Opacité/lignes/police au clic droit", L"· Finestra testi …… in primo piano. Opacita/righe/font col destro",
		L"· Ventana letra …… siempre visible. Opacidad/lineas/fuente con clic der.", L"· 가사 창 …… 항상 위. 불투명도·행수·글꼴은 창 우클릭", L"· 歌词窗口 …… 置顶。不透明度/行数/字体在窗口右键", L"· نافذة الكلمات …… في المقدمة. العتامة/الأسطر/الخط بزر يمين",
		L"· Окно текста …… поверх всех. Непрозрачность/строки/шрифт — ПКМ", L"· Textfenster …… Vordergrund. Deckkraft/Zeilen/Schrift per RMB", L"· Janela de letra …… no topo. Opacidade/linhas/fonte no botao dir.", L"· Songtekstvenster …… bovenop. Dekking/regels/lettertype via RMB",
		L"· Okno tekstu …… na wierzchu. Nieprzezroczystosc/wiersze/czcionka przez PPM", L"· Soz penceresi …… her zaman ustte. Opaklik/satir/yazi pencere sağ tık")); yR += lh + 2;

	y = max(yL, yR) + 2;
	yL = y; yR = y;

	title(L, yL, LL14(L"連携ツール", L"Linked tools", L"Outils liés", L"Strumenti collegati",
		L"Herramientas vinculadas", L"연동 도구", L"联动工具", L"أدوات مرتبطة",
		L"Связанные окна", L"Verknuepfte Tools", L"Ferramentas ligadas", L"Gekoppelde tools",
		L"Powiązane narzędzia", L"Bağlı araçlar")); yL += titleLh;
	body(L, yL, LL14(L"・EQ / ピアノロール / アナライザー / 詳細 …… 各窓に ? ガイドあり", L"· EQ / Piano roll / Analyzer / Extra …… each has its own ? guide", L"· EQ / Piano / Analyseur / Extra …… chacun a un guide ?", L"· EQ / Piano / Analizzatore / Extra …… ciascuno ha guida ?",
		L"· EQ / Piano / Analizador / Extra …… cada uno tiene guía ?", L"· EQ / 피아노 / 분석기 / 상세 …… 각 창에 ? 가이드", L"· EQ / 钢琴卷 / 分析器 / 详情 …… 各窗有 ? 指南", L"· EQ / بيانو / محلل / تفاصيل …… لكل منها دليل ?",
		L"· EQ / Пианоролл / Анализатор / Доп. …… у каждого свой ?", L"· EQ / Piano / Analyzer / Extra …… jeweils eigener ?-Guide", L"· EQ / Piano / Analisador / Extra …… cada um tem guia ?", L"· EQ / Piano / Analyser / Extra …… elk heeft ?-gids",
		L"· EQ / Piano / Analizator / Extra …… każde ma przewodnik ?", L"· EQ / Piano / Analizör / Extra …… her birinin ? kılavuzu var")); yL += lh;
	body(L, yL, LL14(L"・プロンプト / ロール …… 時刻付きコマンドで再生中パラメータ変更", L"· Prompt / Roll …… timed commands change params during play", L"· Prompt / Rouleau …… commandes horodatées", L"· Prompt / Roll …… comandi a tempo",
		L"· Prompt / Roll …… comandos temporizados", L"· 프롬프트 / 롤 …… 시간 명령으로 재생 중 변경", L"· 提示 / 卷轴 …… 定时命令改播放参数", L"· الموجه / الرول …… أوامر موقوتة",
		L"· Промпт / Ролл …… команды по времени", L"· Prompt / Roll …… Zeitbefehle ändern Parameter", L"· Prompt / Roll …… comandos com tempo", L"· Prompt / Roll …… getimede opdrachten",
		L"· Prompt / Roll …… komendy czasowe", L"· Prompt / Rulo …… zamanlı komutlar")); yL += lh;
	body(L, yL, LL14(L"・録音 / キャプチャ / WAV保存 …… デバイス録音・画面録画・書き出し", L"· Record / Capture / WAV …… device record, screen capture, export", L"· Enreg. / Capture / WAV …… enregistrement et export", L"· Registra / Cattura / WAV …… registrazione ed export",
		L"· Grabar / Captura / WAV …… grabación y exportación", L"· 녹음 / 캡처 / WAV …… 장치 녹음·화면 녹화·내보내기", L"· 录音 / 捕获 / WAV …… 设备录音、屏录、导出", L"· تسجيل / التقاط / WAV …… تسجيل وتصدير",
		L"· Запись / Захват / WAV …… запись и экспорт", L"· Aufnahme / Capture / WAV …… Aufnahme und Export", L"· Gravar / Captura / WAV …… gravação e exportação", L"· Opnemen / Capture / WAV …… opname en export",
		L"· Nagraj / Capture / WAV …… nagrywanie i eksport", L"· Kaydet / Yakalama / WAV …… kayıt ve dışa aktarma")); yL += lh;
	body(L, yL, LL14(
		L"・騒音計 / 起こし台 / ボイスチェンジャー / チューナー道場 / フォトフレーム / CD / VST / 迷路「ワンダリングロード」 / スカイレーシング「シュリザングヴェルグ」",
		L"· Sound meter / Digitizer / Voice changer / Tuner practice / Photo frame / CD / VST / Maze \"Wandering Road\" / Sky Racing \"Shurizangvelg\"",
		L"· Sonomètre / Numériseur / Changeur de voix / Accordeur / Cadre photo / CD / VST / Labyrinthe « Route Errante » / Sky Racing « Shurizangvelg »",
		L"· Fonometro / Digitalizzatore / Cambia voce / Accordatore / Cornice / CD / VST / Labirinto \"Strada Errante\" / Sky Racing \"Shurizangvelg\"",
		L"· Medidor / Digitalizador / Cambiador / Afinador / Marco / CD / VST / Laberinto \"Camino Errante\" / Sky Racing \"Shurizangvelg\"",
		L"· 소음계 / 디지타이저 / 보이스체인저 / 튜너 / 포토프레임 / CD / VST / 미로 「원더링 로드」 / 스카이 레이싱 「슈리장그벨그」",
		L"· 声级计 / 数字化 / 变声器 / 调音练习 / 照片框 / CD / VST / 迷宫「漫游之路」 / 天空竞速「修利赞格维尔格」",
		L"· مقياس صوت / محول / مغير صوت / موالف / إطار صور / CD / VST / متاهة \"طريق التجوال\" / سباق السماء \"شوريزانغفيرغ\"",
		L"· Шумомер / Оцифровка / Голос / Тюнер / Фоторамка / CD / VST / Лабиринт «Блуждающая дорога» / Небесные гонки «Шуризангверг»",
		L"· Schallpegel / Digitalisierer / Stimmenwandler / Stimmtraining / Fotorahmen / CD / VST / Labyrinth „Wandernder Pfad“ / Sky-Racing „Shurizangvelg“",
		L"· Medidor / Digitalizador / Modificador / Afinador / Moldura / CD / VST / Labirinto \"Estrada Errante\" / Sky Racing \"Shurizangvelg\"",
		L"· Geluidsmeter / Digitizer / Stemvervormer / Stemtrainer / Fotolijst / CD / VST / Doolhof \"Dolende Weg\" / Sky Racing \"Shurizangvelg\"",
		L"· Miernik / Digitalizacja / Zmiana głosu / Stroik / Ramka / CD / VST / Labirynt „Błądząca Droga” / Sky Racing „Shurizangvelg”",
		L"· Ses ölçer / Dijitalleştirici / Ses değiştirici / Akort / Çerçeve / CD / VST / Labirent \"Gezgin Yol\" / Gökyüzü Yarışı \"Shurizangvelg\"")); yL += lh + 2;

	title(R, yR, LL14(L"保存 / 設定 / 切替", L"Save / Settings / Switch", L"Sauver / Réglages / Basculer", L"Salva / Impostazioni / Passa",
		L"Guardar / Ajustes / Cambiar", L"저장 / 설정 / 전환", L"保存 / 设置 / 切换", L"حفظ / إعدادات / تبديل",
		L"Сохранить / Настройки / Переключить", L"Speichern / Einstellungen / Wechsel", L"Salvar / Config. / Alternar", L"Opslaan / Instellingen / Wisselen",
		L"Zapisz / Ustawienia / Przełącz", L"Kaydet / Ayarlar / Geçiş")); yR += titleLh;
	body(R, yR, LL14(L"・途中保存 / DShow途中保存 / 曲ごとに設定保存 …… 位置・音量等", L"· Resume / DShow resume / per-song save …… position, volume, etc.", L"· Reprise / DShow / par morceau …… position, volume…", L"· Ripresa / DShow / per brano …… posizione, volume…",
		L"· Reanudar / DShow / por pista …… posición, volumen…", L"· 위치저장 / DShow / 곡별 …… 위치·음량 등", L"· 续播 / DShow / 逐曲 …… 位置、音量等", L"· استئناف / DShow / لكل أغنية …… موضع ومستوى…",
		L"· Позиция / DShow / на трек …… позиция, громкость…", L"· Position / DShow / pro Titel …… Position, Lautstaerke…", L"· Retomar / DShow / por faixa …… posição, volume…", L"· Hervatten / DShow / per nummer …… positie, volume…",
		L"· Wznowienie / DShow / na utwór …… pozycja, głośność…", L"· Konum / DShow / parça …… konum, ses…")); yR += lh;
	body(R, yR, LL14(L"・設定 / フォルダ / ファルコム特化型へ …… 出力設定・パス・本窓切替", L"· Settings / Folder / To Falcom …… output, paths, switch main UI", L"· Réglages / Dossier / Falcom …… sortie, chemins, bascule", L"· Impostazioni / Cartella / Falcom …… uscita, percorsi, passa",
		L"· Ajustes / Carpeta / Falcom …… salida, rutas, cambiar", L"· 설정 / 폴더 / 팔콤 …… 출력·경로·화면 전환", L"· 设置 / 文件夹 / Falcom …… 输出、路径、切主界面", L"· إعدادات / مجلد / Falcom …… إخراج ومسارات وتبديل",
		L"· Настройки / Папка / Falcom …… вывод, пути, переключение", L"· Einstellungen / Ordner / Falcom …… Ausgabe, Pfade, Wechsel", L"· Config. / Pasta / Falcom …… saída, caminhos, alternar", L"· Instellingen / Map / Falcom …… uitvoer, paden, wisselen",
		L"· Ustawienia / Folder / Falcom …… wyjście, ścieżki, przełącz", L"· Ayarlar / Klasör / Falcom …… çıkış, yollar, geçiş")); yR += lh;
	body(R, yR, LL14(L"・ツールチップ / ステレオ / 最小化連動 / スペアナ …… 表示オプション", L"· Tooltips / Stereo / Min.sync / Spectrum …… display options", L"· Infobulles / Stéréo / Sync.min / Spectre …… affichage", L"· Suggerimenti / Stereo / Sinc.min / Spettro …… visualizzazione",
		L"· Sugerencias / Estéreo / Sincr.min / Espectro …… visualización", L"· 툴팁 / 스테레오 / 최소화연동 / 스펙트럼 …… 표시 옵션", L"· 工具提示 / 立体声 / 最小化联动 / 频谱 …… 显示选项", L"· تلميحات / ستيريو / تزامن تصغير / طيف …… خيارات العرض",
		L"· Подсказки / Стерео / Синхр.сверт. / Спектр …… отображение", L"· Tooltips / Stereo / Min.-Sync / Spektrum …… Anzeige", L"· Dicas / Stereo / Sinc.min / Espectro …… exibição", L"· Tooltips / Stereo / Min.koppel / Spectrum …… weergave",
		L"· Etykiety / Stereo / Synch.min / Widmo …… wyświetlanie", L"· İpuçları / Stereo / Min.eşit / Spektrum …… görünüm")); yR += lh + 2;

	y = max(yL, yR) + 2;
	
	title(L, y, LL14(L"附属ツール（続き）", L"Add-on tools (more)", L"Outils annexes (suite)", L"Strumenti extra",
		L"Herramientas extra", L"부가 도구(계속)", L"附属工具（续）", L"أدوات إضافية",
		L"Доп. инструменты", L"Zusatztools", L"Ferramentas extras", L"Extra tools",
		L"Dodatkowe narzędzia", L"Ek araçlar"));
	y += titleLh;
	body(L, y, LL14(L"・A-B素材パック / 正規化バッチ / MusicBrainz自動タグ …… リスト右クリック", L"· A-B pack / normalize batch / MusicBrainz auto-tag …… list RMB", L"· Pack A-B / normalisation / MusicBrainz …… clic droit liste", L"· Pack A-B / normalizza / MusicBrainz …… destro lista",
		L"· Pack A-B / normalizar / MusicBrainz …… clic der. lista", L"· A-B 팩 / 정규화 배치 / MusicBrainz …… 목록 우클릭", L"· A-B素材包 / 标准化批处理 / MusicBrainz …… 列表右键", L"· حزمة A-B / تطبيع / MusicBrainz …… يمين القائمة",
		L"· Пакет A-B / нормализация / MusicBrainz …… ПКМ списка", L"· A-B-Pack / Norm-Batch / MusicBrainz …… Listen-RMB", L"· Pacote A-B / normalizar / MusicBrainz …… direito lista", L"· A-B-pak / normalisatie / MusicBrainz …… lijst-RMB",
		L"· Pakiet A-B / normalizacja / MusicBrainz …… PPM listy", L"· A-B paketi / normalizasyon / MusicBrainz …… liste sağ tık")); y += lh;
	body(L, y, LL14(L"・DJパッド / アラーム / ミラー出力 / localhost操作 / SSビジュアライザ", L"· DJ pad / alarm / mirror out / localhost remote / SS visualizer", L"· Pad DJ / alarme / miroir / remote local / visualiseur SS", L"· Pad DJ / sveglia / mirror / remote locale / visualizzatore SS",
		L"· Pad DJ / alarma / espejo / remoto local / visualizador SS", L"· DJ 패드 / 알람 / 미러 / localhost / SS 비주얼", L"· DJ垫 / 闹钟 / 镜像输出 / 本机遥控 / SS可视化", L"· لوحة DJ / منبّه / مرآة / تحكم محلي / عارض SS",
		L"· DJ-пад / будильник / зеркало / localhost / SS-виз", L"· DJ-Pad / Wecker / Spiegel / localhost / SS-Viz", L"· Pad DJ / alarme / espelho / remoto local / visual SS", L"· DJ-pad / wekker / spiegel / localhost / SS-viz",
		L"· Pad DJ / budzik / lustro / localhost / wizual SS", L"· DJ pad / alarm / ayna / localhost / SS gorsel")); y += lh;
	body(L, y, LL14(L"・動画→WAV抽出 / 動画の音声差し替え(WAV→MP4) / ゲーム録画プリセット(画質選択→画面キャプチャ)", L"· Video→WAV extract / replace video audio (WAV→MP4) / game-capture preset (pick quality → screen capture)", L"· Video→WAV / remplacer audio (WAV→MP4) / preset jeu (qualité → capture)", L"· Video→WAV / sostituisci audio (WAV→MP4) / preset gioco (qualita → cattura)",
		L"· Video→WAV / reemplazar audio (WAV→MP4) / preset captura (calidad → captura)", L"· 동영상→WAV / 오디오 교체(WAV→MP4) / 게임 녹화 프리셋(화질 선택→화면 캡처)", L"· 视频→WAV / 替换音频(WAV→MP4) / 游戏录制预设(选画质→画面捕获)", L"· فيديو→WAV / استبدال الصوت (WAV→MP4) / إعداد لعبة (جودة → التقاط)",
		L"· Видео→WAV / замена звука (WAV→MP4) / пресет игры (качество → захват)", L"· Video→WAV / Audio ersetzen (WAV→MP4) / Game-Preset (Qualität → Capture)", L"· Video→WAV / substituir audio (WAV→MP4) / preset jogo (qualidade → captura)", L"· Video→WAV / audio vervangen (WAV→MP4) / game-preset (kwaliteit → capture)",
		L"· Wideo→WAV / zamiana audio (WAV→MP4) / preset gry (jakosc → przechwytywanie)", L"· Video→WAV / ses degistir (WAV→MP4) / oyun on ayari (kalite → yakalama)")); y += lh + 2;


	title(L, y, LL14(L"キーボードショートカット", L"Keyboard shortcuts", L"Raccourcis clavier", L"Scorciatoie",
		L"Atajos de teclado", L"키보드 단축키", L"键盘快捷键", L"اختصارات لوحة المفاتيح",
		L"Горячие клавиши", L"Tastenkuerzel", L"Atalhos de teclado", L"Sneltoetsen",
		L"Skróty klawiszowe", L"Klavye kısayolları"));
	y += titleLh;
	body(L, y, LL14(L"・Space …… 再生/一時停止　　←/→ …… シーク　　Home/End …… 曲頭/曲末付近", L"· Space …… Play/Pause　　←/→ …… Seek　　Home/End …… start/near end", L"· Espace …… Lecture/Pause　　←/→ …… Seek　　Home/End …… début/fin", L"· Spazio …… Play/Pausa　　←/→ …… Seek　　Home/End …… inizio/fine",
		L"· Espacio …… Play/Pausa　　←/→ …… Seek　　Home/End …… inicio/fin", L"· Space …… 재생/일시정지　　←/→ …… 시크　　Home/End …… 곡처음/끝", L"· Space …… 播放/暂停　　←/→ …… 定位　　Home/End …… 曲头/近曲末", L"· Space …… تشغيل/إيقاف　　←/→ …… Seek　　Home/End …… بداية/نهاية",
		L"· Space …… Play/Пауза　　←/→ …… Seek　　Home/End …… начало/конец", L"· Leertaste …… Play/Pause　　←/→ …… Seek　　Home/End …… Anfang/Ende", L"· Espaço …… Play/Pausa　　←/→ …… Seek　　Home/End …… início/fim", L"· Spatie …… Play/Pauze　　←/→ …… Seek　　Home/End …… begin/einde",
		L"· Spacja …… Play/Pauza　　←/→ …… Seek　　Home/End …… początek/koniec", L"· Space …… Play/Duraklat　　←/→ …… Seek　　Home/End …… baş/son")); y += lh;
	body(L, y, LL14(L"・PgUp/PgDn …… 前/次曲　　Enter …… 検索次候補　　? …… 本ガイド（入力欄優先）", L"· PgUp/PgDn …… Prev/Next　　Enter …… next find　　? …… this guide (typing wins in edits)", L"· PgUp/PgDn …… Préc/Suiv　　Entrée …… recherche　　? …… ce guide", L"· PgUp/PgDn …… Prec/Succ　　Invio …… cerca　　? …… questa guida",
		L"· PgUp/PgDn …… Ant/Sig　　Enter …… buscar　　? …… esta guía", L"· PgUp/PgDn …… 이전/다음　　Enter …… 검색　　? …… 이 가이드", L"· PgUp/PgDn …… 上一/下一　　Enter …… 搜索　　? …… 本指南", L"· PgUp/PgDn …… سابق/تالٍ　　Enter …… بحث　　? …… هذا الدليل",
		L"· PgUp/PgDn …… Пред/След　　Enter …… поиск　　? …… это руководство", L"· PgUp/PgDn …… Zurück/Weiter　　Enter …… Suche　　? …… dieser Guide", L"· PgUp/PgDn …… Ant/Prox　　Enter …… busca　　? …… este guia", L"· PgUp/PgDn …… Vorige/Volgende　　Enter …… zoeken　　? …… deze gids",
		L"· PgUp/PgDn …… Poprz/Nast　　Enter …… szukaj　　? …… ten przewodnik", L"· PgUp/PgDn …… Önceki/Sonraki　　Enter …… ara　　? …… bu kılavuz")); y += lh + 2;

	yL = y; yR = y;
	title(L, yL, LL14(L"シーク拡張（右クリック）", L"Seek extras (RMB)", L"Extras Seek (clic droit)", L"Extra Seek (destro)",
		L"Extras Seek (clic der.)", L"시크 확장(우클릭)", L"进度条扩展（右键）", L"إضافات Seek (يمين)",
		L"Доп. Seek (ПКМ)", L"Seek-Extras (RMB)", L"Extras Seek (direito)", L"Seek-extra's (rechtsklik)",
		L"Dodatki Seek (PPM)", L"Seek ekleri (sağ tık)")); yL += titleLh;
	body(L, yL, LL14(L"・細いスペアナリボン / 拍グリッド / 書き出しxfade帯プレビュー", L"· Thin spectrum ribbon / beat grid / export xfade-band preview", L"· Ruban spectre / grille / aperçu bande xfade", L"· Nastro spettro / griglia / anteprima xfade",
		L"· Cinta espectro / rejilla / vista previa xfade", L"· 얇은 스펙트럼 리본 / 박자 그리드 / xfade 미리보기", L"· 细频谱带 / 拍网格 / 导出交叉淡入预览", L"· شريط طيف / شبكة نبض / معاينة xfade",
		L"· Лента спектра / сетка / превью xfade", L"· Spektrum-Band / Beat-Raster / Xfade-Vorschau", L"· Fita espectro / grade / prévia xfade", L"· Spectrumlint / beatraster / xfade-voorbeeld",
		L"· Wstęga widma / siatka / podgląd xfade", L"· İnce spektrum şeridi / vuruş ızgarası / xfade önizleme")); yL += lh;
	body(L, yL, LL14(L"・ホバーで時刻チップ。キュー追加／1–8でジャンプ", L"· Hover time tip. Add cues / jump with 1–8", L"· Infobulle temps au survol. Cues / saut 1–8", L"· Suggerimento tempo al passaggio. Cue / salto 1–8",
		L"· Tip de tiempo al pasar. Cues / salto 1–8", L"· 호버 시각 팁. 큐 추가 / 1–8 점프", L"· 悬停显示时刻。添加标记 / 1–8 跳转", L"· تلميح الوقت عند المرور. إشارات / قفز 1–8",
		L"· Подсказка времени при наведении. Метки / прыжок 1–8", L"· Hover-Zeit-Tipp. Cues / Sprung 1–8", L"· Dica de tempo no hover. Cues / salto 1–8", L"· Hover-tijdtip. Cues / spring 1–8",
		L"· Podpowiedź czasu przy najechaniu. Cue / skok 1–8", L"· Üzerine gelince zaman ipucu. Cue / 1–8 atla")); yL += lh + 2;

	title(R, yR, LL14(L"ツール拡張（▾ / リスト右クリック）", L"Tools extras (▾ / list RMB)", L"Extras outils (▾ / liste)", L"Extra strumenti (▾ / lista)",
		L"Extras herramientas (▾ / lista)", L"도구 확장(▾ / 목록 우클릭)", L"工具扩展（▾ / 列表右键）", L"إضافات الأدوات (▾ / قائمة)",
		L"Доп. инструменты (▾ / список)", L"Tool-Extras (▾ / Liste RMB)", L"Extras ferramentas (▾ / lista)", L"Tool-extra's (▾ / lijst RMB)",
		L"Dodatki narzędzi (▾ / lista)", L"Araç ekleri (▾ / liste sağ tık)")); yR += titleLh;
	body(R, yR, LL14(L"・スマートPL / Up Next一覧 / 欠損整理 / 重複ダイアログ / フォルダ同期リスト", L"· Smart PL / Up Next panel / missing manage / dupes dlg / folder sync lists", L"· Smart PL / Up Next / manquants / doublons / sync dossier", L"· Smart PL / Up Next / mancanti / duplicati / sync",
		L"· Smart PL / Up Next / faltantes / duplicados / sync", L"· 스마트PL / Up Next / 결손정리 / 중복 / 폴더동기", L"· 智能PL / Up Next / 缺失整理 / 重复 / 文件夹同步", L"· قوائم ذكية / Up Next / مفقود / مكررات / مزامنة",
		L"· Умные списки / Up Next / отсутствующие / дубли / sync", L"· Smart-PL / Up Next / Fehlende / Duplikate / Sync", L"· Smart PL / Up Next / ausentes / duplicatas / sync", L"· Slimme PL / Up Next / ontbrekend / duplicaten / sync",
		L"· Smart PL / Up Next / brakujace / duplikaty / sync", L"· Akilli PL / Up Next / eksik / yinelenen / sync")); yR += lh;
	body(R, yR, LL14(L"・★レーティング / 練習テンポ50·75·100% / A-Bスナップ / 正規化プレビュー", L"· ★ rating / practice tempo 50·75·100% / A-B snap / normalize preview", L"· ★ note / tempo 50·75·100% / snap A-B / aperçu normalisation", L"· ★ voto / tempo 50·75·100% / snap A-B / anteprima normalizza",
		L"· ★ nota / tempo 50·75·100% / snap A-B / vista normalizar", L"· ★ 평점 / 연습 템포 50·75·100% / A-B 스냅 / 정규화 미리보기", L"· ★评分 / 练习速度50·75·100% / A-B快照 / 标准化预览", L"· ★ تقييم / إيقاع 50·75·100% / لقطة A-B / معاينة تطبيع",
		L"· ★ рейтинг / темп 50·75·100% / снимок A-B / превью нормализации", L"· ★ Bewertung / Tempo 50·75·100% / A-B-Snap / Normalisierungsvorschau", L"· ★ nota / tempo 50·75·100% / snap A-B / prévia normalizar", L"· ★ beoordeling / tempo 50·75·100% / A-B-snap / normalisatie-voorbeeld",
		L"· ★ ocena / tempo 50·75·100% / snap A-B / podgląd normalizacji", L"· ★ puan / tempo 50·75·100% / A-B anlık / normalizasyon önizleme")); yR += lh;
	body(R, yR, LL14(L"・LRC ±10/50/100ms・保存 / 歌詞ウィンドウ(不透明度・表示行数・フォント・右クリック) / A-Bを書き出し範囲に", L"· LRC ±10/50/100ms·save / lyrics window (opacity·visible lines·font·RMB) / export A-B range", L"· LRC ±ms·sauver / fenêtre paroles (opacité·lignes·police·clic droit) / exporter plage A-B", L"· LRC ±ms·salva / finestra testi (opacita·righe·font·tasto destro) / esporta intervallo A-B",
		L"· LRC ±ms·guardar / ventana letra (opacidad·lineas·fuente·clic der.) / exportar rango A-B", L"· LRC ±ms·저장 / 가사 창(불투명도·표시행수·글꼴·우클릭) / A-B 내보내기 범위", L"· LRC ±ms·保存 / 歌词窗口(不透明度·显示行数·字号·右键) / 将A-B设为导出范围", L"· LRC ±ms·حفظ / نافذة الكلمات (عتامة·أسطر·خط·يمين) / تصدير نطاق A-B",
		L"· LRC ±мс·сохранить / окно текста (непрозрачность·строки·шрифт·ПКМ) / экспорт A-B", L"· LRC ±ms·speichern / Textfenster (Deckkraft·Zeilen·Schrift·RMB) / A-B exportieren", L"· LRC ±ms·salvar / janela de letra (opacidade·linhas·fonte·botao dir.) / exportar faixa A-B", L"· LRC ±ms·opslaan / songtekstvenster (dekking·regels·lettertype·RMB) / A-B-bereik exporteren",
		L"· LRC ±ms·zapisz / okno tekstu (nieprzezroczystosc·wiersze·czcionka·PPM) / eksport zakresu A-B", L"· LRC ±ms·kaydet / soz penceresi (opaklik·satir·yazi·sağ tık) / A-B aralığını dışa aktar")); yR += lh;
	body(R, yR, LL14(L"・BPM計測 …… 開始→再生数秒→ダイアログで多段合意。拍子・音符価も推定し拍グリッドへ", L"· BPM …… start → play → multipass dialog. Estimates meter/note value → beat grid", L"· BPM …… demarrer → lire → dialogue multipasse. Mesure/valeur → grille", L"· BPM …… avvia → riproduci → dialogo multipass. Metro/valore → griglia",
		L"· BPM …… iniciar → reproducir → dialogo multipase. Compas/valor → rejilla", L"· BPM 측정 …… 시작→재생→다단 합의 대화상자. 박자·음표 추정→비트 그리드", L"· BPM测量 …… 开始→播放→多段合意对话框。估计拍号/音符→拍网格", L"· قياس BPM …… ابدأ→شغّل→حوار متعدد. ميزان/نغمة→شبكة",
		L"· BPM …… старт→воспроизведение→многопроходный диалог. Размер/длительность→сетка", L"· BPM …… Start→Wiedergabe→Mehrfach-Dialog. Taktart/Notenwert→Raster", L"· BPM …… iniciar→reproduzir→dialogo multipasse. Compasso/valor→grade", L"· BPM …… start→afspelen→multipass-dialoog. Maatsoort/noot→raster",
		L"· BPM …… start→odtwarzanie→dialog wieloprzebiegowy. Metrum/nuta→siatka", L"· BPM …… başlat→cal→cok gecisli diyalog. Olcu/nota→izgara")); yR += lh;
	body(R, yR, LL14(L"・MIDI In …… 鍵盤/CCで再生操作。譜面のMIDI録りはピアノロール右クリック", L"· MIDI In …… keys/CC control playback. Score MIDI capture is piano-roll RMB", L"· MIDI In …… touches/CC. Enreg. partition = clic droit piano roll", L"· MIDI In …… tasti/CC. Registrazione partitura = destro piano roll",
		L"· MIDI In …… teclas/CC. Captura de partitura = clic der. piano", L"· MIDI In …… 건반/CC로 재생 조작. 악보 MIDI 녹음은 피아노롤 우클릭", L"· MIDI In …… 琴键/CC 控制播放。谱面 MIDI 录制在钢琴卷右键", L"· MIDI In …… مفاتيح/CC. تسجيل النوتة = يمين لفة البيانو",
		L"· MIDI In …… клавиши/CC. Запись партитуры = ПКМ пианоролла", L"· MIDI In …… Tasten/CC. Partitur-Aufnahme = RMB Klavierrolle", L"· MIDI In …… teclas/CC. Captura de partitura = direito no piano", L"· MIDI In …… toetsen/CC. Partituuropname = RMB pianorol",
		L"· MIDI In …… klawisze/CC. Zapis partytury = PPM rolki", L"· MIDI In …… tuş/CC. Parti kaydı = piyano rulosu sağ tık")); yR += lh + 2;

	y = max(yL, yR) + 2;

	// ---- 図解: シーク階層 ----
	title(L, y, LL14(L"シークバーの層（図）", L"Seek bar layers (diagram)", L"Couches Seek (schéma)", L"Livelli Seek (schema)",
		L"Capas Seek (diagrama)", L"시크 바 계층(그림)", L"进度条分层（图）", L"طبقات Seek (رسم)",
		L"Слои Seek (схема)", L"Seek-Ebenen (Diagramm)", L"Camadas Seek (diagrama)", L"Seek-lagen (diagram)",
		L"Warstwy Seek (schemat)", L"Seek katmanları (şekil)"));
	y += titleLh;
	{
		const int gx = L, gy = y, gw = min(560, rc.Width() - L * 2), gh = lh * 5 + 18;
		dc.FillSolidRect(gx, gy, gw, gh, RGB(248, 249, 252));
		dc.FrameRect(CRect(gx, gy, gx + gw, gy + gh), &frameBrush);
		// 波形帯
		dc.FillSolidRect(gx + 8, gy + 6, gw - 16, lh + 2, RGB(210, 225, 240));
		dc.SetTextColor(RGB(40, 50, 70));
		dc.TextOut(gx + 14, gy + 7, LL14(L"波形オーバービュー（最奥）", L"Wave overview (backmost)", L"Onde (arrière)", L"Onda (fondo)",
			L"Onda (fondo)", L"파형 개요(최후)", L"波形概览（最底）", L"موجة (خلف)", L"Волна (сзади)", L"Welle (hinten)", L"Onda (fundo)", L"Golf (achter)", L"Fala (tył)", L"Dalga (arka)"));
		// 拍グリッド
		dc.FillSolidRect(gx + 8, gy + lh + 10, gw - 16, lh + 2, RGB(230, 235, 250));
		for (int i = 0; i < 8; ++i) {
			const int x = gx + 20 + i * ((gw - 40) / 8);
			dc.FillSolidRect(x, gy + lh + 12, 2, lh - 2, RGB(120, 140, 200));
		}
		dc.TextOut(gx + 14, gy + lh + 11, LL14(L"拍グリッド（BPM）  ←Alt+ドラッグで位相→", L"Beat grid (BPM)  ←Alt+drag phase→", L"Grille BPM  ←Alt+glisser→", L"Griglia BPM  ←Alt+trascina→",
			L"Rejilla BPM  ←Alt+arrastrar→", L"비트 그리드  ←Alt+드래그 위상→", L"拍网格  ←Alt+拖相位→", L"شبكة BPM  ←Alt+سحب→",
			L"Сетка BPM  ←Alt+сдвиг→", L"Beat-Raster  ←Alt+Phase→", L"Grade BPM  ←Alt+arrastar→", L"Beatraster  ←Alt+fase→",
			L"Siatka BPM  ←Alt+faza→", L"Vuruş ızgarası  ←Alt+faz→"));
		// LRC
		dc.FillSolidRect(gx + 8, gy + 2 * lh + 14, gw - 16, lh + 2, RGB(220, 240, 255));
		for (int i = 0; i < 5; ++i) {
			const int x = gx + 40 + i * ((gw - 80) / 5);
			dc.FillSolidRect(x, gy + 2 * lh + 16, 2, lh - 2, RGB(80, 180, 255));
		}
		dc.TextOut(gx + 14, gy + 2 * lh + 15, LL14(L"水色マーカー = LRC 時刻（クリックでシーク）", L"Cyan marks = LRC times (click to seek)", L"Traits cyan = LRC", L"Marche ciano = LRC",
			L"Marcas cian = LRC", L"청록 = LRC 시각(클릭)", L"青色 = LRC 时刻（点击）", L"سماوي = LRC", L"Голубые = LRC", L"Cyan = LRC", L"Ciano = LRC", L"Cyaan = LRC", L"Cyan = LRC", L"Camgöbeği = LRC"));
		// ループ / A-B / 再生
		dc.FillSolidRect(gx + 30, gy + 3 * lh + 18, gw / 3, lh, RGB(255, 180, 200));
		dc.FillSolidRect(gx + 30 + gw / 4, gy + 3 * lh + 18, 6, lh, RGB(80, 120, 255));
		dc.FillSolidRect(gx + 30 + gw / 3, gy + 3 * lh + 18, 6, lh, RGB(80, 120, 255));
		dc.FillSolidRect(gx + gw / 2, gy + 3 * lh + 18, 4, lh, RGB(255, 80, 120));
		dc.SetTextColor(RGB(50, 40, 60));
		dc.TextOut(gx + 14, gy + 4 * lh + 8, LL14(L"ピンク=ループ　青つまみ=A-B　♥=再生位置　三角=キュー", L"Pink=loop  Blue=A-B  ♥=playhead  Tri=cues", L"Rose=boucle  Bleu=A-B  ♥=tête  Tri=cues", L"Rosa=loop  Blu=A-B  ♥=testina  Tri=cue",
			L"Rosa=bucle  Azul=A-B  ♥=cabeza  Tri=cues", L"분홍=루프  파랑=A-B  ♥=재생  삼각=큐", L"粉=循环  蓝=A-B  ♥=播放头  三角=标记", L"وردي=حلقة  أزرق=A-B  ♥=رأس  مثلث=إشارات",
			L"Розовый=цикл  Синий=A-B  ♥=голова  ▲=метки", L"Rosa=Schleife  Blau=A-B  ♥=Kopf  Dreieck=Cues", L"Rosa=loop  Azul=A-B  ♥=cabeça  Tri=cues", L"Roze=lus  Blauw=A-B  ♥=kop  Driehoek=cues",
			L"Różowy=pętla  Niebieski=A-B  ♥=głowica  Trój=cue", L"Pembe=döngü  Mavi=A-B  ♥=kafa  Üçgen=cue"));
		y = gy + gh + 4;
	}

	// ---- 図解: Camelot ----
	title(L, y, LL14(L"キー / Camelot 相性（図）", L"Key / Camelot compatibility (diagram)", L"Clé / Camelot (schéma)", L"Tonalità / Camelot (schema)",
		L"Tonalidad / Camelot (diagrama)", L"키 / Camelot 호환(그림)", L"调性 / Camelot 相容（图）", L"مفتاح / Camelot (رسم)",
		L"Тональность / Camelot (схема)", L"Tonart / Camelot (Diagramm)", L"Tom / Camelot (diagrama)", L"Toonsoort / Camelot (diagram)",
		L"Tonacja / Camelot (schemat)", L"Ton / Camelot (şekil)"));
	y += titleLh;
	{
		const int gx = L, gy = y, gw = min(560, rc.Width() - L * 2), gh = lh * 4 + 14;
		dc.FillSolidRect(gx, gy, gw, gh, RGB(252, 248, 255));
		dc.FrameRect(CRect(gx, gy, gx + gw, gy + gh), &frameBrush);
		// 中心
		dc.FillSolidRect(gx + gw / 2 - 28, gy + lh + 4, 56, lh + 4, RGB(200, 170, 230));
		dc.SetTextColor(RGB(40, 30, 60));
		dc.TextOut(gx + gw / 2 - 18, gy + lh + 6, L"8A");
		// 隣接
		auto box = [&](int x, int by, LPCTSTR t, COLORREF c) {
			dc.FillSolidRect(x, by, 44, lh, c);
			dc.SetTextColor(RGB(30, 30, 40));
			dc.TextOut(x + 10, by + 1, t);
		};
		box(gx + gw / 2 - 28 - 56, gy + lh + 4, L"7A", RGB(180, 210, 255));
		box(gx + gw / 2 - 28 + 62, gy + lh + 4, L"9A", RGB(180, 210, 255));
		box(gx + gw / 2 - 28, gy + 4, L"8B", RGB(255, 210, 170));
		box(gx + gw / 2 - 28 - 56, gy + 4, L"7B", RGB(255, 230, 200));
		box(gx + gw / 2 - 28 + 62, gy + 4, L"9B", RGB(255, 230, 200));
		dc.SetTextColor(RGB(60, 50, 80));
		dc.TextOut(gx + 10, gy + 2 * lh + 10, LL14(
			L"ツール「キー確定」→曲に記憶。相性候補=隣接±1＋相対長/短。未検出曲はスキップ。",
			L"Tools “Capture key” → save per song. Compatible = ±1 neighbors + relative major/minor. Skip unknown.",
			L"« Capturer clé » → par morceau. Compatibles = ±1 + relatif. Inconnus ignorés.",
			L"« Cattura chiave » → per brano. Compatibili = ±1 + relativo. Sconosciuti saltati.",
			L"« Capturar tonalidad » → por pista. Compatibles = ±1 + relativo. Desconocidos omitidos.",
			L"「키 확정」→곡별 저장. 호환=±1+상대. 미검출 건너뜀.",
			L"「确定调性」→按曲保存。相容=±1+关系大小调。未检测跳过。",
			L"«تأكيد المفتاح» → لكل أغنية. متوافق=±1+نسبي. مجهول يُتخطى.",
			L"«Зафиксировать тональность» → на трек. Совместимые = ±1 + относительные. Неизвестные пропускаются.",
			L"„Tonart speichern“ → pro Titel. Passend = ±1 + relativ. Unbekannte übersprungen.",
			L"«Capturar tom» → por faixa. Compatíveis = ±1 + relativo. Desconhecidos ignorados.",
			L"„Toonsoort vastleggen“ → per nummer. Compatibel = ±1 + relatief. Onbekend overgeslagen.",
			L"«Zapisz tonację» → na utwór. Kompatybilne = ±1 + względne. Nieznane pomijane.",
			L"«Ton kaydet» → parça. Uyumlu = ±1 + göreli. Bilinmeyen atlanır."));
		y = gy + gh + 4;
	}

	yL = y; yR = y;
	title(L, yL, LL14(L"セット章 / フィルタ（図）", L"Set chapters / filter (diagram)", L"Chapitres set (schéma)", L"Capitoli set (schema)",
		L"Capítulos set (diagrama)", L"세트 구간/필터(그림)", L"套章节/筛选（图）", L"فصول المجموعة (رسم)",
		L"Главы сета (схема)", L"Set-Kapitel (Diagramm)", L"Capítulos do set (diagrama)", L"Set-hoofdstukken (diagram)",
		L"Rozdziały setu (schemat)", L"Set bölümleri (şekil)")); yL += titleLh;
	{
		const int bx = L, by = yL, bw = min(250, (rc.Width() / 2) - 20);
		dc.FillSolidRect(bx, by, bw, lh * 3 + 8, RGB(250, 250, 245));
		dc.FrameRect(CRect(bx, by, bx + bw, by + lh * 3 + 8), &frameBrush);
		dc.FillSolidRect(bx + 6, by + 4, bw - 12, lh, RGB(200, 230, 200));
		dc.FillSolidRect(bx + 6, by + lh + 6, bw - 12, lh, RGB(255, 210, 160));
		dc.FillSolidRect(bx + 6, by + 2 * lh + 8, bw - 12, lh, RGB(180, 200, 240));
		dc.SetTextColor(RGB(40, 40, 50));
		dc.TextOut(bx + 12, by + 5, L"Warmup");
		dc.TextOut(bx + 12, by + lh + 7, L"Peak");
		dc.TextOut(bx + 12, by + 2 * lh + 9, L"Cooldown");
		yL = by + lh * 3 + 14;
	}
	body(L, yL, LL14(L"・リスト右クリック「セット章」で曲にタグ。色分けの目安に。", L"· List RMB “Set chapter” tags a track for set planning.", L"· Clic droit liste « Chapitre ».", L"· Destro lista « Capitolo ».",
		L"· Clic der. lista « Capítulo ».", L"· 목록 우클릭 「세트 구간」.", L"· 列表右键「套章节」。", L"· يمين القائمة «فصل».",
		L"· ПКМ списка «Глава сета».", L"· Listen-RMB „Set-Kapitel“.", L"· Direito lista «Capítulo».", L"· Lijst-RMB „Set-hoofdstuk“.",
		L"· PPM listy «Rozdział setu».", L"· Liste sağ tık «Set bölümü».")); yL += lh + 2;

	title(R, yR, LL14(L"ツール追加メニュー（図）", L"Tools menu additions (diagram)", L"Extras menu (schéma)", L"Menu extra (schema)",
		L"Menú extra (diagrama)", L"도구 추가 메뉴(그림)", L"工具新增菜单（图）", L"قائمة إضافية (رسم)",
		L"Доп. меню (схема)", L"Zusatzmenü (Diagramm)", L"Menu extra (diagrama)", L"Extra-menu (diagram)",
		L"Menu ekstra (schemat)", L"Ek menü (şekil)")); yR += titleLh;
	body(R, yR, LL14(L"▾ツール下段あたり:", L"Near bottom of ▾ Tools:", L"Bas du menu ▾:", L"Fondo menu ▾:",
		L"Final del menú ▾:", L"▾도구 하단:", L"▾工具靠下:", L"أسفل ▾:", L"Низ ▾:", L"Unten in ▾:", L"Fim do ▾:", L"Onder in ▾:", L"Dół ▾:", L"▾ altı:")); yR += lh;
	body(R, yR, LL14(L"・キー確定／相性候補　・フォーカス　・危険操作確認", L"· Capture key / Compatible　· Focus　· Confirm danger", L"· Clé / Compatibles　· Focus　· Confirmer", L"· Chiave / Compatibili　· Focus　· Conferma",
		L"· Tonalidad / Compatibles　· Foco　· Confirmar", L"· 키 확정/호환　· 포커스　· 위험 확인", L"· 确定调性/相容　· 专注　· 危险确认", L"· مفتاح/متوافق　· تركيز　· تأكيد",
		L"· Тональность/совмест.　· Фокус　· Подтверждение", L"· Tonart/Passend　· Fokus　· Bestätigen", L"· Tom/Compatíveis　· Foco　· Confirmar", L"· Toonsoort/Compatibel　· Focus　· Bevestigen",
		L"· Tonacja/Kompat.　· Focus　· Potwierdź", L"· Ton/Uyumlu　· Odak　· Onay")); yR += lh;
	body(R, yR, LL14(L"・ライブセット録画(画面+録音)　・nowplaying.txt　・MIDI学習", L"· Live-set record (cap+audio)　· nowplaying.txt　· MIDI learn", L"· Enreg. set　· nowplaying　· MIDI learn", L"· Registra set　· nowplaying　· MIDI learn",
		L"· Grabar set　· nowplaying　· MIDI learn", L"· 라이브 세트 녹화　· nowplaying　· MIDI 학습", L"· 现场套录制　· nowplaying　· MIDI学习", L"· تسجيل المجموعة　· nowplaying　· تعلم MIDI",
		L"· Запись сета　· nowplaying　· MIDI learn", L"· Live-Set　· nowplaying　· MIDI lernen", L"· Gravar set　· nowplaying　· MIDI learn", L"· Live-set　· nowplaying　· MIDI leren",
		L"· Nagraj set　· nowplaying　· Nauka MIDI", L"· Canlı set　· nowplaying　· MIDI öğren")); yR += lh;
	body(R, yR, LL14(L"・トランジション・プリセット　・レイアウト1–3　・週次サマリ", L"· Transition presets　· Layout slots 1–3　· Weekly summary", L"· Presets transition　· Layout 1–3　· Résumé", L"· Preset transizione　· Layout 1–3　· Riepilogo",
		L"· Presets transición　· Layout 1–3　· Resumen", L"· 전환 프리셋　· 레이아웃1–3　· 주간 요약", L"· 过渡预设　· 布局1–3　· 周汇总", L"· إعدادات انتقال　· تخطيط 1–3　· ملخص",
		L"· Пресеты перехода　· Макет 1–3　· Сводка", L"· Übergangs-Presets　· Layout 1–3　· Wochenübersicht", L"· Presets transição　· Layout 1–3　· Resumo", L"· Overgangs-presets　· Layout 1–3　· Weekoverzicht",
		L"· Preset przejść　· Układ 1–3　· Podsumowanie", L"· Geçiş önayarları　· Düzen 1–3　· Haftalık özet")); yR += lh;
	body(R, yR, LL14(L"・AACプロファイル　・Mirror CUE　・フレーズ拍スナップ　・練習ログ", L"· AAC profile　· Mirror CUE　· Phrase beat-snap　· Practice log", L"· Profil AAC　· CUE miroir　· Accrochage　· Journal", L"· Profilo AAC　· CUE mirror　· Snap　· Log",
		L"· Perfil AAC　· CUE espejo　· Snap　· Registro", L"· AAC 프로필　· 미러 CUE　· 비트 스냅　· 연습 로그", L"· AAC配置　· 镜像CUE　· 拍对齐　· 练习日志", L"· ملف AAC　· CUE مرآة　· محاذاة　· سجل",
		L"· Профиль AAC　· CUE зеркала　· Привязка　· Журнал", L"· AAC-Profil　· Mirror-CUE　· Beat-Snap　· Übungsprotokoll", L"· Perfil AAC　· CUE espelho　· Snap　· Log", L"· AAC-profiel　· Mirror-CUE　· Snap　· Oefenlog",
		L"· Profil AAC　· CUE lustra　· Snap　· Dziennik", L"· AAC profil　· Ayna CUE　· Snap　· Günlük")); yR += lh + 2;

	y = max(yL, yR) + 2;
	title(L, y, LL14(L"Remote / OBS（図）", L"Remote / OBS (diagram)", L"Remote / OBS (schéma)", L"Remote / OBS (schema)",
		L"Remote / OBS (diagrama)", L"Remote / OBS(그림)", L"Remote / OBS（图）", L"Remote / OBS (رسم)",
		L"Remote / OBS (схема)", L"Remote / OBS (Diagramm)", L"Remote / OBS (diagrama)", L"Remote / OBS (schema)",
		L"Remote / OBS (schemat)", L"Remote / OBS (şekil)"));
	y += titleLh;
	{
		const int gx = L, gy = y, gw = min(560, rc.Width() - L * 2), gh = lh * 3 + 12;
		dc.FillSolidRect(gx, gy, gw, gh, RGB(245, 250, 255));
		dc.FrameRect(CRect(gx, gy, gx + gw, gy + gh), &frameBrush);
		dc.FillSolidRect(gx + 8, gy + 6, 90, lh * 2, RGB(160, 200, 240));
		dc.FillSolidRect(gx + 110, gy + 6, 100, lh * 2, RGB(180, 220, 180));
		dc.FillSolidRect(gx + 222, gy + 6, 110, lh * 2, RGB(240, 210, 160));
		dc.FillSolidRect(gx + 344, gy + 6, 120, lh * 2, RGB(220, 190, 245));
		dc.SetTextColor(RGB(30, 40, 50));
		dc.TextOut(gx + 16, gy + 10, L"/");
		dc.TextOut(gx + 16, gy + lh + 4, L"remote UI");
		dc.TextOut(gx + 118, gy + 10, L"/overlay");
		dc.TextOut(gx + 118, gy + lh + 4, L"OBS HTML");
		dc.TextOut(gx + 230, gy + 10, L"/api/queue-add");
		dc.TextOut(gx + 230, gy + lh + 4, L"?i=row");
		dc.TextOut(gx + 352, gy + 10, L"nowplaying.txt");
		dc.TextOut(gx + 352, gy + lh + 4, L"exe folder");
		dc.TextOut(gx + 10, gy + 2 * lh + 6, LL14(
			L"同一LANのみ。認証なし（既存Remoteと同水準）。オーバーレイは透過タイトル用。",
			L"Same LAN only. No auth (same as existing Remote). Overlay is transparent title for OBS.",
			L"LAN uniquement. Sans auth. Overlay = titre transparent OBS.",
			L"Solo LAN. Senza auth. Overlay = titolo trasparente OBS.",
			L"Solo LAN. Sin auth. Overlay = título transparente OBS.",
			L"동일 LAN만. 인증 없음. 오버레이=OBS 투명 타이틀.",
			L"仅同一局域网。无认证。overlay=OBS透明标题。",
			L"LAN فقط. بلا مصادقة. Overlay لعنوان شفاف.",
			L"Только LAN. Без auth. Overlay — прозрачный заголовок OBS.",
			L"Nur LAN. Keine Auth. Overlay = transparenter OBS-Titel.",
			L"Só LAN. Sem auth. Overlay = título transparente OBS.",
			L"Alleen LAN. Geen auth. Overlay = transparante OBS-titel.",
			L"Tylko LAN. Bez auth. Overlay = przezroczysty tytuł OBS.",
			L"Yalnızca LAN. Kimlik yok. Overlay = OBS şeffaf başlık."));
		y = gy + gh + 4;
	}

	body(L, y, LL14(L"・リスト削除の「削除を元に戻す」 …… 直近1回分のみ（フルUndoではない）", L"· List “Undo delete” …… last delete only (not full undo stack)", L"· « Annuler suppression » …… dernier seul", L"· « Annulla elimina » …… solo ultimo",
		L"· « Deshacer eliminar » …… solo el último", L"· 「삭제 실행 취소」 …… 직전 1회만", L"·「撤销删除」……仅最近一次", L"· «تراجع عن الحذف» …… الأخير فقط",
		L"· «Отменить удаление» …… только последний", L"· „Löschen rückgängig“ …… nur letzter", L"· «Desfazer exclusão» …… só o último", L"· „Verwijderen ongedaan“ …… alleen laatste",
		L"· «Cofnij usuwanie» …… tylko ostatnie", L"· «Silmeyi geri al» …… yalnızca son")); y += lh + 2;

	muted(L, y, LL14(
		L"各サブ窓の ? も同様に操作ガイドを開きます。キャプションの「メインに追随」はサブ窓の位置追従です。",
		L"Each sub-window ? opens its own guide. Caption “Follow main” keeps sub-windows attached.",
		L"Chaque ? de sous-fenêtre ouvre son guide. « Suivre principal » attache les fenêtres.",
		L"Ogni ? delle sottofinestre apre la guida. « Segui principale » le tiene agganciate.",
		L"Cada ? de subventana abre su guía. « Seguir principal » las mantiene unidas.",
		L"각 하위 창 ? 도 가이드를 엽니다. 「메인 추종」은 하위 창 위치 추종입니다.",
		L"各子窗口的 ? 也会打开指南。标题栏「跟随主窗口」用于子窗位置跟随。",
		L"كل ? في النوافذ الفرعية يفتح دليله. «اتبع الرئيسي» يلصق النوافذ.",
		L"Каждый ? дочернего окна открывает своё руководство. «Следовать за главным» держит окна.",
		L"Jedes Unterfenster-? oeffnet seinen Guide. «Hauptfenster folgen» haelt Fenster angeheftet.",
		L"Cada ? de subjanela abre seu guia. «Seguir principal» mantém janelas anexadas.",
		L"Elke subvenster-? opent zijn gids. «Volg hoofd» houdt vensters vast.",
		L"Każde ? okna podrzędnego otwiera przewodnik. «Podążaj za głównym» przykleja okna.",
		L"Her alt pencere ? kendi kılavuzunu açar. «Ana pencereyi takip» konumları yapıştırır."));

	dc.SelectObject(oldFont);
	CCC_GdiHelpEndPaint(hp);
}

} // namespace

void CMediaPlayerDlg::OnCheatSheetBtn()
{
	ShowCheatSheet();
}

void CMediaPlayerDlg::ShowCheatSheet()
{
	// アクリルキャプション＋Soft3D 実演つきの新ガイド(CMpHelpDlg)を開く。
	CMpHelpDlg* dlg = CMpHelpDlg::Instance();
	if (dlg && ::IsWindow(dlg->GetSafeHwnd())) {
		CCC_PresentOwnedHelp(dlg, this);
		return;
	}
	// オーナー付きモードレス。ヘルプはオーナー上、他UI前面時は下へ（TOPMOSTしない）
	dlg = new CMpHelpDlg(this);
	if (!dlg->Create(IDD_MP_CHEATSHEET, this)) {
		delete dlg;
		return;
	}
	CCC_PresentOwnedHelp(dlg, this);
}

void CMediaPlayerDlg::OpenCommandPalette()
{
	// オーナー付きモードレス。シングルトン管理と自己破棄はパレット側で行う。
	CMpCommandPaletteDlg::OpenPalette(this);
}

// pc[] を src→dst へ移動(リスト内ドラッグ移動)。再生インデックスも追従。
static void MP_MovePlaylistItem(int src, int dst)
{
	if (!pl) return;
	pl->MoveTrack(src, dst, TRUE);
}

static int MpDragSlop()
{
	int x = GetSystemMetrics(SM_CXDRAG);
	int y = GetSystemMetrics(SM_CYDRAG);
	if (x < 4) x = 4;
	if (y < 4) y = 4;
	return (x > y) ? x : y;
}

void CMediaPlayerDlg::StartPlaylistItemDragVisual()
{
	if (!m_dragging || m_dragSrc < 0 || !m_list.GetSafeHwnd())
		return;
	if (m_hDragImage)
		return;
	POINT ptHot = { 0, 0 };
	m_hDragImage = ListView_CreateDragImage(m_list.m_hWnd, m_dragSrc, &ptHot);
	if (m_hDragImage) {
		ImageList_BeginDrag(m_hDragImage, 0, 0, 0);
		POINT pc;
		GetCursorPos(&pc);
		ScreenToClient(&pc);
		ImageList_DragEnter(GetSafeHwnd(), pc.x, pc.y);
	}
	SetCapture();
}

void CMediaPlayerDlg::EndPlaylistItemDrag(BOOL commit, POINT screenPt)
{
	if (!m_dragging)
		return;
	const int srcDisp = m_dragSrc;
	m_dragging = 0;
	m_dragSrc = -1;
	m_dragMoved = 0;
	if (::GetCapture() == m_hWnd)
		ReleaseCapture();
	if (m_hDragImage) {
		ImageList_DragLeave(GetSafeHwnd());
		ImageList_EndDrag();
		ImageList_Destroy(m_hDragImage);
		m_hDragImage = NULL;
	}
	if (!commit || !pl || srcDisp < 0 || !m_list.GetSafeHwnd())
		return;
	CPoint lp(screenPt);
	m_list.ScreenToClient(&lp);
	UINT fl = 0;
	int dst = m_list.HitTest(lp, &fl);
	if (dst < 0) {
		CRect rc;
		m_list.GetClientRect(&rc);
		if (lp.y >= rc.bottom)
			dst = m_list.GetItemCount() - 1;
	}
	if (dst < 0 || dst == srcDisp)
		return;
	int srcPc = MpDispToPc(this, srcDisp);
	int dstPc = MpDispToPc(this, dst);
	if (srcPc >= 0 && dstPc >= 0 && srcPc < pl->playcnt && dstPc < pl->playcnt && srcPc != dstPc) {
		MP_MovePlaylistItem(srcPc, dstPc);
		RefreshList(TRUE);
		if (dst < m_list.GetItemCount()) {
			m_list.SetItemState(dst, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
			m_list.EnsureVisible(dst, FALSE);
		}
	}
}

BOOL CMediaPlayerDlg::HandlePlaylistItemDragMsg(MSG* pMsg)
{
	if (!m_dragging || !pMsg)
		return FALSE;
	if (pMsg->message == WM_MOUSEMOVE) {
		if (!m_dragMoved) {
			const int slop = MpDragSlop();
			if (abs((int)pMsg->pt.x - m_dragStart.x) < slop
				&& abs((int)pMsg->pt.y - m_dragStart.y) < slop)
				return FALSE;
			m_dragMoved = 1;
			StartPlaylistItemDragVisual();
		}
		if (m_hDragImage) {
			CPoint pc(pMsg->pt);
			ScreenToClient(&pc);
			ImageList_DragMove(pc.x, pc.y);
		}
		return FALSE;
	}
	if (pMsg->message == WM_LBUTTONUP) {
		const BOOL moved = m_dragMoved;
		EndPlaylistItemDrag(moved, pMsg->pt);
		return moved ? TRUE : FALSE;
	}
	if (pMsg->message == WM_RBUTTONDOWN || pMsg->message == WM_MBUTTONDOWN
		|| (pMsg->message == WM_KEYDOWN && pMsg->wParam == VK_ESCAPE)) {
		EndPlaylistItemDrag(FALSE, pMsg->pt);
		return TRUE;
	}
	if (pMsg->message == WM_LBUTTONDOWN) {
		EndPlaylistItemDrag(FALSE, pMsg->pt);
		return FALSE;
	}
	return FALSE;
}

void CMediaPlayerDlg::OnBeginDragList(NMHDR* pNMHDR, LRESULT* pResult)
{
	*pResult = 0;
	LPNMLISTVIEW nm = reinterpret_cast<LPNMLISTVIEW>(pNMHDR);
	if (m_dragging)
		EndPlaylistItemDrag(FALSE, CPoint(0, 0));
	if ((GetKeyState(VK_LBUTTON) & 0x8000) == 0)
		return;
	if (!nm || nm->iItem < 0)
		return;
	m_dragSrc = nm->iItem;
	m_dragging = 1;
	m_dragMoved = 0;
	GetCursorPos(&m_dragStart);
}

// ミニジャケット(幅拡張時に左へ分離表示する正方形ジャケ)クリックで、
// ジャケボタンと同じくジャケット拡大表示を開く。座標は DoLayout が m_jacketRect を
// 毎リサイズ更新するので、リサイズで位置が変わっても追従する。
// ジャケ分離していない狭い窓ではバナー内蔵ジャケなので、バナー領域クリックでも開く。
void CMediaPlayerDlg::OnLButtonDown(UINT nFlags, CPoint point)
{
	// Soft3D 負荷ヒント表示中にバナーをクリック → 2D に戻す（案内どおり）
	if (IsBannerSoft3D()
		&& m_soft3dPerfHintUntil != 0
		&& GetTickCount() < m_soft3dPerfHintUntil
		&& (savedata.soft3dPerfHintDismiss & 1) == 0
		&& !m_bannerRect.IsRectEmpty()
		&& m_bannerRect.PtInRect(point)
		&& point.y < m_bannerRect.top + 44) {
		savedata.mpBannerviewmode = 0;
		savedata.soft3dPerfHintDismiss |= 1;
		m_soft3dPerfHintUntil = 0;
		Invalidate(FALSE);
		return;
	}
	if (IsBannerSoft3D()) {
		const bool hit =
			(!m_bannerRect.IsRectEmpty() && m_bannerRect.PtInRect(point)) ||
			(!m_jacketRect.IsRectEmpty() && m_jacketRect.PtInRect(point)) ||
			(!m_infoPanelRect.IsRectEmpty() && m_infoPanelRect.PtInRect(point));
		if (hit) {
			m_bannerRotDragging = true;
			m_bannerRotOrigin = point;
			m_bannerRotYaw0 = m_bannerCam3d.yawDeg;
			m_bannerRotPitch0 = m_bannerCam3d.pitchDeg;
			SetCapture();
			return;
		}
	}
	BOOL hasJacket = (og && og->jx > 0 && !og->img.IsNull());
	if (g_mpSideJacket && !m_jacketRect.IsRectEmpty() && m_jacketRect.PtInRect(point)) {
		if (hasJacket) OnJacket();
		return;
	}
	if (!g_mpSideJacket && !m_bannerRect.IsRectEmpty() && m_bannerRect.PtInRect(point)) {
		if (hasJacket) OnJacket();
		return;
	}
	CCustomBlurDialogExBase::OnLButtonDown(nFlags, point);
}

void CMediaPlayerDlg::OnMouseMove(UINT nFlags, CPoint point)
{
	if (m_bannerRotDragging) {
		if (!(nFlags & MK_LBUTTON)) {
			m_bannerRotDragging = false;
			if (::GetCapture() == m_hWnd) ::ReleaseCapture();
			PersistBannerSoft3DCam();
			return;
		}
		GdiSoft3D::OrbitDrag(m_bannerCam3d, m_bannerRotYaw0, m_bannerRotPitch0, m_bannerRotOrigin, point);
		PersistBannerSoft3DCam();
		Invalidate(FALSE);
		return;
	}
	// バナー上ホバーで og と同じジャケットアニメを発火(ジャケ分離中は無効)
	g_mpBannerHover = (!g_mpSideJacket && m_bannerRect.PtInRect(point)) ? 1 : 0;
	// ジャケ拡大できる領域(ミニジャケ or バナー内蔵ジャケ)では手のひらカーソル
	if (!m_dragging && !m_libDrag) {
		BOOL hasJacket = (og && og->jx > 0 && !og->img.IsNull());
		const bool overJacket = hasJacket && (
			(g_mpSideJacket && !m_jacketRect.IsRectEmpty() && m_jacketRect.PtInRect(point)) ||
			(!g_mpSideJacket && !m_bannerRect.IsRectEmpty() && m_bannerRect.PtInRect(point)));
		if (overJacket)
			::SetCursor(::LoadCursor(NULL, IDC_HAND));
	}
	if (m_dragging) {
		if (!m_dragMoved) {
			CPoint sp;
			GetCursorPos(&sp);
			const int slop = MpDragSlop();
			if (abs(sp.x - m_dragStart.x) >= slop || abs(sp.y - m_dragStart.y) >= slop) {
				m_dragMoved = 1;
				StartPlaylistItemDragVisual();
			}
		}
		if (m_dragMoved)
			::SetCursor(::LoadCursor(NULL, IDC_HAND));
		if (m_hDragImage)
			ImageList_DragMove(point.x, point.y);
	}
	if (m_libDrag) {
		CPoint sp = point; ClientToScreen(&sp);
		if (m_hLibDragImage)
			ImageList_DragMove(sp.x, sp.y);
		const BOOL overPl = LibDropHitTestPlaylist(point);
		::SetCursor(::LoadCursor(NULL, overPl ? IDC_HAND : IDC_NO));
	}
	CCustomBlurDialogExBase::OnMouseMove(nFlags, point);
}

void CMediaPlayerDlg::OnLButtonUp(UINT nFlags, CPoint point)
{
	if (m_bannerRotDragging) {
		m_bannerRotDragging = false;
		if (::GetCapture() == m_hWnd) ::ReleaseCapture();
		PersistBannerSoft3DCam();
		return;
	}
	if (m_libDrag) {
		m_libDrag = 0;
		ReleaseCapture();
		if (m_hLibDragImage) {
			ImageList_DragLeave(::GetDesktopWindow());
			ImageList_EndDrag();
			ImageList_Destroy(m_hLibDragImage);
			m_hLibDragImage = NULL;
		}
		const CString path = m_libDragFolder;
		m_libDragFolder.Empty();
		if (!path.IsEmpty() && LibDropHitTestPlaylist(point))
			LibAddPath(path, TRUE);
		CDialog::OnLButtonUp(nFlags, point);
		return;
	}
	if (m_dragging) {
		CPoint sp = point;
		ClientToScreen(&sp);
		EndPlaylistItemDrag(m_dragMoved != 0, sp);
	}
	CCustomBlurDialogExBase::OnLButtonUp(nFlags, point);
}

BOOL CMediaPlayerDlg::OnMouseWheel(UINT nFlags, short zDelta, CPoint pt)
{
	if (IsBannerSoft3D()) {
		CPoint client = pt;
		ScreenToClient(&client);
		const bool hit =
			(!m_bannerRect.IsRectEmpty() && m_bannerRect.PtInRect(client)) ||
			(!m_jacketRect.IsRectEmpty() && m_jacketRect.PtInRect(client)) ||
			(!m_infoPanelRect.IsRectEmpty() && m_infoPanelRect.PtInRect(client));
		if (hit) {
			GdiSoft3D::WheelZoom(m_bannerCam3d, zDelta);
			PersistBannerSoft3DCam();
			Invalidate(FALSE);
			return TRUE;
		}
	}
	return CCustomBlurDialogExBase::OnMouseWheel(nFlags, zDelta, pt);
}

/////////////////////////////////////////////////////////////////////////////
// モード切替
/////////////////////////////////////////////////////////////////////////////
// ファルコム特化型 → メディアプレイヤーモードへ切替。
// mp を新規生成し og/pl を非表示にする。og は再生エンジンとして裏で動き続ける。
// DWM アクリル問題対策として mp をトップレベル化(オーナー解除)してから RefreshAeroMode する。
extern void OggStartupLoadPos(int pos);
extern void OggFinishStartupLoading();
extern int g_oggSkipCemuTitleRefresh;
extern void PlRefreshCemuSongTitlesNow();
extern void PlStartCemuTitleRefresh();

void EnterMediaPlayerMode(BOOL bConvertCoords)
{
	if (!og || !::IsWindow(og->GetSafeHwnd())) return;
	if (mp && ::IsWindow(mp->GetSafeHwnd())) {  // 既に MP モード
		mp->ShowWindow(SW_SHOW);
		return;
	}

	// 中途切替時のみ旧メイン矩形を取る。起動時は絶対に変換しない
	// (起動のたびに (mp-og) を足すと斜め上へドリフトする)。
	// 子UIの画面位置は Create の OnSize より前に撮る。後から足すと二度掛けでずれる。
	CRect oldMainRc;
	if (bConvertCoords)
		og->GetWindowRect(&oldMainRc);
	CCC_MainLockSnapshotForSwitch(bConvertCoords ? (const RECT*)&oldMainRc : NULL);

	// プレイリストを必ず生成(裏で生かす)。再生はプレイリスト方式にする。
	if (!pl) {
		killw1 = 0;
		OggStartupLoadPos(36);
		g_oggSkipCemuTitleRefresh = 1;
		pl = new CPlayList;
		BOOL made = pl->Create(og);
		g_oggSkipCemuTitleRefresh = 0;
		if (!made) {
			delete pl;
			pl = NULL;
		}
	}
	if (!pl || !::IsWindow(pl->GetSafeHwnd())) {
		CCC_MainLockCancelSwitch();
		return;
	}
	plw = 1;
	if (savedata.playerMode == 0)
		UiSubGeomFromWorking(savedata.uiFc);
	savedata.playerMode = 1;
	UiSubGeomSeedIfNeeded();
	UiSubGeomApplyMode(1);

	// メディアプレイヤー画面を生成・表示。
	// オーナーは og のまま(EQ/簡易ピアノロールと同じアクリルグループ)にして、
	// 非アクティブ時もアクリルが維持されるようにする。トップレベル化(オーナー解除)は
	// 孤立窓となり非アクティブでアクリルが落ちるため行わない。タスクバー単独表示は
	// PreCreateWindow の WS_EX_APPWINDOW で確保する。
	// TheadLoop が mp メンバを触るため、Create 完了後に初めてグローバルへ載せる。
	OggStartupLoadPos(58);
	CMediaPlayerDlg* creating = new CMediaPlayerDlg;
	if (!creating->Create(og) || !::IsWindow(creating->GetSafeHwnd())) {
		delete creating;
		CCC_MainLockCancelSwitch();
		return;
	}
	mp = creating;
	OggStartupLoadPos(78);

	// 重複防止: プレイリスト/メイン画面/aeroオーバーレイの単独ウィンドウを隠す
	extern CImageBase* maini;
	extern CImageBase* playbase;
	if (pl && ::IsWindow(pl->GetSafeHwnd()))
		::ShowWindow(pl->m_hWnd, SW_HIDE);
	if (maini && ::IsWindow(maini->GetSafeHwnd()))
		::ShowWindow(maini->m_hWnd, SW_HIDE);
	if (playbase && ::IsWindow(playbase->GetSafeHwnd()))
		::ShowWindow(playbase->m_hWnd, SW_HIDE);
	// イコライザー/簡易ピアノロールはオプション窓なので閉じない(そのまま維持)
	::ShowWindow(og->m_hWnd, SW_HIDE);

	/* TOPMOST の読込窓を残したまま MP を前面にすると、降りないまま本画面の描画と喧嘩する。
	   生成が終わった時点で閉じてから出す。 */
	OggFinishStartupLoading();

	if (mp && ::IsWindow(mp->GetSafeHwnd())) {
		mp->ShowWindow(SW_SHOW);
		// 非表示のままでは EnsureVisible が効かない。表示後に選択行へ戻す。
		mp->InitListScrollPosition();
		::SetForegroundWindow(mp->m_hWnd);
		mp->SetFocus();
		SetupTaskbarThumbButtons(mp->m_hWnd, TRUE);
		RefreshTaskbarJumpList(TRUE);
		// mp->ShowWindow(SW_SHOW) で初回 OnShowWindow(TRUE) がキャプション・アクリル・
		// OpaqueFixer を1回完結で適用済み。直後の二重 RefreshAeroMode() は不要（Timer4 が安全網）。
		// 初回描画を完了してからサブUI群を1窓ずつ非同期段階復元する
		// （起動時は COggDlg::OnInitDialog 末尾で DeferredHeavy の後に投入、中途切替時はここで投入）
		mp->UpdateWindow();
		if (bConvertCoords && og && ::IsWindow(og->GetSafeHwnd()))
			og->PostMessage(WM_OGG_TOGGLE_SUBUI, 100, 0);
		if (bConvertCoords) {
			// 中途切替: og基準の相対位置を保ったまま mp 基準へ座標変換
			CCC_MainLockRefreshOffsetsFor(mp, &oldMainRc);
		}
		else {
			// 起動時: 現位置のまま mp 基準でオフセットだけ取り直す(窓は動かさない)
			CCC_MainLockRefreshOffsetsFor(mp, NULL);
		}
		// PlaceChild は WM_MOVING を飛ばないため、aero==2 グラス背面を親に合わせる
		if (pl && playbase && ::IsWindow(pl->GetSafeHwnd()) && ::IsWindow(playbase->GetSafeHwnd())) {
			CRect pr;
			pl->GetWindowRect(&pr);
			playbase->MoveWindow(&pr);
		}
		::SetCursor(::LoadCursor(NULL, IDC_ARROW));
		PlStartCemuTitleRefresh();
	}
}

// メディアプレイヤー → ファルコム特化型モードへ切替。
// mp を破棄して og を再表示する。EnterFalcomMode 自体は og->m_hWnd の OnReceive
// (WM_MP_ENTER_FALCOM)から遅延呼び出しされるため、mp のハンドラ内で mp を破棄
// してしまう問題を避けられる。
void EnterFalcomMode()
{
	if (savedata.playerMode == 1)
		UiSubGeomFromWorking(savedata.uiMp);
	savedata.playerMode = 0;
	UiSubGeomSeedIfNeeded();
	UiSubGeomApplyMode(0);

	// ファルコム特化型では内蔵(ミニ)ジャケを必ず表示するため抑止フラグを解除。
	g_mpSideJacket = 0;

	// 切替前メイン(mp)矩形。破棄前に取得する。
	// 他UIの位置も破棄・再表示の OnSize より前に撮る。
	CRect oldMainRc;
	BOOL haveOldMain = FALSE;
	CMediaPlayerDlg* dying = mp;
	mp = NULL;
	if (dying) {
		if (::IsWindow(dying->GetSafeHwnd())) {
			dying->GetWindowRect(&oldMainRc);
			haveOldMain = TRUE;
			CCC_MainLockSnapshotForSwitch(&oldMainRc);
			dying->SavePos();
			dying->DestroyWindow();
		}
		delete dying;
	}

	// ファルコム特化型: タスクバーを og 用に戻す
	if (og && ::IsWindow(og->m_hWnd)) {
		SetupTaskbarThumbButtons(og->m_hWnd, FALSE);
		RefreshTaskbarJumpList(FALSE);
	}

	// メイン画面を表示し、aero/全コントロールを確実に再反映(▲▼の開閉状態は保持=Resizeは呼ばない)
	if (og && ::IsWindow(og->GetSafeHwnd())) {
		og->EnsureFalcomTooltipsInit();
		::ShowWindow(og->m_hWnd, SW_SHOW);
		::SetForegroundWindow(og->m_hWnd);
		CCC_GroupBoxesBack(og->m_hWnd);   // 枠を最背面へ(チェックボックスを覆わない)
#if CCUSTOM_AERO_SUPPORT
		og->RefreshAeroMode();                   // アクリル/非アクリルを再適用
#endif
		CCC_RefreshKids(og->m_hWnd);   // 再表示時の子コントロール再描画
		og->RedrawWindow(NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
		og->PostRefreshAllAeroWindows();         // EQ/ピアノ/プレイリスト等も再反映
		// 切替前に撮った (x',y') を og の (xx,yy) からの同じ相対へ一度だけ載せる
		CCC_MainLockRefreshOffsetsFor(og, haveOldMain ? &oldMainRc : NULL);
	}
	else if (haveOldMain) {
		CCC_MainLockCancelSwitch();
	}

	// プレイリストは savedata.pl に従って表示/非表示
	if (pl && ::IsWindow(pl->GetSafeHwnd())) {
		if (savedata.pl) {
			::ShowWindow(pl->m_hWnd, SW_SHOW);
			pl->EnsureOnScreen();
			// EnsureOnScreen が退避位置から戻した場合、追随オフセットを実位置で取り直す
			if (savedata.playlistMainLock) {
				CRect pr;
				pl->GetWindowRect(&pr);
				CCC_MainLockOnChildMoving(pl, &pr);
				savedata.p.left = pr.left;
				savedata.p.top = pr.top;
				savedata.p.right = pr.right;
				savedata.p.bottom = pr.bottom;
			}
			plw = 1;
		}
		else {
			::ShowWindow(pl->m_hWnd, SW_HIDE);
			plw = 0;
		}
	}

	// aero オーバーレイを復帰(aero==2 のときのみ存在)
	extern CImageBase* maini;
	extern CImageBase* playbase;
	if (maini && ::IsWindow(maini->GetSafeHwnd()))
		::ShowWindow(maini->m_hWnd, SW_SHOW);
	if (playbase && ::IsWindow(playbase->GetSafeHwnd()) && savedata.pl) {
		// PlaceChild/EnsureOnScreen 後の pl にグラスを合わせる(WM_MOVING 非発火対策)
		if (pl && ::IsWindow(pl->GetSafeHwnd())) {
			CRect pr;
			pl->GetWindowRect(&pr);
			playbase->MoveWindow(&pr);
		}
		::ShowWindow(playbase->m_hWnd, SW_SHOW);
	}
}
