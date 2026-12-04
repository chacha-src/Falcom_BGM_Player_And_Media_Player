// KpiPluginInstall.cpp — Plugins.zip を公式配布から取得し exe 隣へ展開
#include "stdafx.h"
#include "KpiPluginInstall.h"
#include "UpdateCheck.h"
#include <wininet.h>
#include "minizip/unzip.h"
#include "minizip/iowin32.h"
#include "SevenZipDec.h"
#include "ZpaqRun.h"

#pragma comment(lib, "wininet.lib")

static DWORD g_kpiPumpTick = 0;
static const DWORD kKpiUiMs = 250;
static const DWORD kKpiDlChunk = 256 * 1024;

static void KpiInstallPump()
{
	MSG msg;
	while (PeekMessage(&msg, NULL, 0, 0, PM_REMOVE)) {
		if (msg.message == WM_QUIT) {
			PostQuitMessage((int)msg.wParam);
			break;
		}
		if (msg.message == WM_TIMER)
			continue;
		TranslateMessage(&msg);
		DispatchMessage(&msg);
	}
}

static void KpiInstallPumpThrottled()
{
	const DWORD now = GetTickCount();
	if (now - g_kpiPumpTick < kKpiUiMs)
		return;
	g_kpiPumpTick = now;
	KpiInstallPump();
}

static void KpiInstallInetTune(HINTERNET h)
{
	if (!h)
		return;
	DWORD rbs = kKpiDlChunk;
	InternetSetOption(h, INTERNET_OPTION_READ_BUFFER_SIZE, &rbs, sizeof(rbs));
}

static BOOL KpiInstallMkDirDeep(const TCHAR* path)
{
	if (!path || !path[0]) return FALSE;
	TCHAR buf[MAX_PATH * 2] = {};
	_tcsncpy(buf, path, _countof(buf) - 1);
	for (TCHAR* p = buf; *p; ++p) {
		if (*p == L'/' || *p == L'\\') {
			const TCHAR c = *p;
			*p = 0;
			if (buf[0] && _tcslen(buf) > 2)
				CreateDirectory(buf, NULL);
			*p = c;
		}
	}
	CreateDirectory(buf, NULL);
	return TRUE;
}

static time_t KpiInstallFileMtimeUtc(LPCTSTR path);

static BOOL KpiInstallSafeRelPath(const char* nameInZip, CString& outRel)
{
	outRel.Empty();
	if (!nameInZip || !nameInZip[0]) return FALSE;
	CStringA a(nameInZip);
	a.Replace('/', '\\');
	if (a.Find("..") >= 0) return FALSE;
	if (a.GetLength() >= 2 && a[1] == ':') return FALSE;
	while (a.GetLength() > 0 && (a[0] == '\\' || a[0] == '/'))
		a = a.Mid(1);
	if (a.IsEmpty()) return FALSE;
	outRel = CString(a);
	return TRUE;
}

/* FILETIME(UTC) → time_t(UTC)。比較は常に UTC。 */
static time_t KpiInstallFileTimeUtcToTimeT(const FILETIME& ftUtc)
{
	ULARGE_INTEGER ull;
	ull.LowPart = ftUtc.dwLowDateTime;
	ull.HighPart = ftUtc.dwHighDateTime;
	if (ull.QuadPart < 116444736000000000ULL)
		return 0;
	return (time_t)((ull.QuadPart - 116444736000000000ULL) / 10000000ULL);
}

/* ZIP DOS/tmu は現地時間。LocalFileTimeToFileTime で UTC にして比較・SetFileTime する。
   SetFileTime は UTC を渡すと Explorer が現地時間で表示する。 */
static BOOL KpiInstallZipInfoToUtcFileTime(const unz_file_info64& fi, FILETIME* outUtc)
{
	if (!outUtc)
		return FALSE;
	outUtc->dwLowDateTime = 0;
	outUtc->dwHighDateTime = 0;
	FILETIME ftLocal = {};
	if (fi.dosDate != 0) {
		if (!DosDateTimeToFileTime((WORD)(fi.dosDate >> 16), (WORD)(fi.dosDate & 0xFFFF), &ftLocal))
			return FALSE;
	} else {
		if (fi.tmu_date.tm_year < 1980 || fi.tmu_date.tm_mon < 0 || fi.tmu_date.tm_mon > 11
			|| fi.tmu_date.tm_mday < 1 || fi.tmu_date.tm_mday > 31)
			return FALSE;
		SYSTEMTIME st = {};
		st.wYear = (WORD)fi.tmu_date.tm_year;
		st.wMonth = (WORD)(fi.tmu_date.tm_mon + 1);
		st.wDay = (WORD)fi.tmu_date.tm_mday;
		st.wHour = (WORD)fi.tmu_date.tm_hour;
		st.wMinute = (WORD)fi.tmu_date.tm_min;
		st.wSecond = (WORD)fi.tmu_date.tm_sec;
		if (!SystemTimeToFileTime(&st, &ftLocal))
			return FALSE;
	}
	return LocalFileTimeToFileTime(&ftLocal, outUtc) ? TRUE : FALSE;
}

static time_t KpiInstallZipInfoMtimeUtc(const unz_file_info64& fi)
{
	FILETIME ftUtc = {};
	if (!KpiInstallZipInfoToUtcFileTime(fi, &ftUtc))
		return 0;
	return KpiInstallFileTimeUtcToTimeT(ftUtc);
}

static BOOL KpiInstallFileExists(LPCTSTR path);

/* 退避・無効化ツリーは展開しない（重複 KPI/古い DLL を戻さない） */
static BOOL KpiInstallZipRelIsJunk(const CString& rel)
{
	CString u(rel);
	u.MakeLower();
	if (u.Find(L"_fmmon_bak") >= 0) return TRUE;
	if (u.Find(L"_fmmon_kpi_bak") >= 0) return TRUE;
	if (u.Find(L".ogg_unused") >= 0) return TRUE;
	return FALSE;
}

/* Yamaha リズム PCM。再配布著作があるのでサイレント展開しない */
static BOOL KpiInstallZipRelIsWav(const CString& rel)
{
	CString u(rel);
	u.MakeLower();
	const int n = u.GetLength();
	if (n >= 4 && u.Right(4) == L".wav") return TRUE;
	if (n >= 5 && u.Right(5) == L".wave") return TRUE;
	return FALSE;
}

/* YM2608 ADPCM-A ROM。Yamaha 著作のためサイレントでは出さない */
static BOOL KpiInstallZipRelIsYm2608Rom(const CString& rel)
{
	CString u(rel);
	u.MakeLower();
	u.Replace(L'/', L'\\');
	if (u.Find(L"ym2608_adpcm_rom.bin") >= 0) return TRUE;
	if (u.Find(L"2608_adpcm_rom.bin") >= 0) return TRUE;
	return FALSE;
}

/* kbsasami / kbfmmidi の .kpi / .txt / .wopn は新規展開してよい（音色バンク） */
static BOOL KpiInstallZipRelIsFmMidiSidecarNew(const CString& rel)
{
	CString u(rel);
	u.MakeLower();
	u.Replace(L'/', L'\\');
	while (u.Replace(L"\\\\", L"\\")) {}
	const BOOL inSas = (u.Find(L"\\kbsasami\\") >= 0 || u.Find(L"kbsasami\\") == 0);
	const BOOL inMidi = (u.Find(L"\\kbfmmidi\\") >= 0 || u.Find(L"kbfmmidi\\") == 0);
	if (!inSas && !inMidi)
		return FALSE;
	const int n = u.GetLength();
	return (n >= 4 && u.Right(4) == L".kpi")
		|| (n >= 4 && u.Right(4) == L".txt")
		|| (n >= 5 && u.Right(5) == L".wopn");
}

static CString KpiInstallZipRelBase(const CString& rel)
{
	CString u(rel);
	u.MakeLower();
	u.Replace(L'/', L'\\');
	const int slash = u.ReverseFind(L'\\');
	return (slash >= 0) ? u.Mid(slash + 1) : u;
}

/* 各自入手。サイレントでは出さない（既存があっても上書きしない） */
static BOOL KpiInstallZipRelIsC86ctl(const CString& rel)
{
	const CString b = KpiInstallZipRelBase(rel);
	return (b == L"c86ctl.dll" || b == L"c86ctl.ini") ? TRUE : FALSE;
}

/* Plugins.zip 同梱の kbsasami_host32.exe / kbsasami_host64.exe。c86ctl は含まない */
static BOOL KpiInstallZipRelIsSasamiHost(const CString& rel)
{
	const CString b = KpiInstallZipRelBase(rel);
	return (b == L"kbsasami_host32.exe" || b == L"kbsasami_host64.exe") ? TRUE : FALSE;
}

static BOOL KpiInstallZipRelSilentNewOk(const CString& rel)
{
	if (KpiInstallZipRelIsC86ctl(rel))
		return FALSE;
	return (KpiInstallZipRelIsFmMidiSidecarNew(rel) || KpiInstallZipRelIsSasamiHost(rel)) ? TRUE : FALSE;
}

static CString KpiInstallUrlLeaf(LPCTSTR url)
{
	CString u(url ? url : L"");
	int fileEq = u.Find(L"file=");
	if (fileEq >= 0) {
		CString f = u.Mid(fileEq + 5);
		const int amp = f.Find(L'&');
		if (amp >= 0)
			f = f.Left(amp);
		if (!f.IsEmpty())
			return f;
	}
	const int q = u.Find(L'?');
	if (q >= 0)
		u = u.Left(q);
	const int s = u.ReverseFind(L'/');
	if (s >= 0)
		u = u.Mid(s + 1);
	return u;
}

static BOOL KpiInstallSafeRelPathW(const wchar_t* nameInArc, CString& outRel)
{
	outRel.Empty();
	if (!nameInArc || !nameInArc[0]) return FALSE;
	CString w(nameInArc);
	w.Replace(L'/', L'\\');
	if (w.Find(L"..") >= 0) return FALSE;
	if (w.GetLength() >= 2 && w[1] == L':') return FALSE;
	while (w.GetLength() > 0 && (w[0] == L'\\' || w[0] == L'/'))
		w = w.Mid(1);
	if (w.IsEmpty()) return FALSE;
	outRel = w;
	return TRUE;
}

/* mergeNewerOnly: ZIP の方が新しい→上書き。ローカルが新しければスキップ。
   silentExistingOnly: 既存ファイルのみ更新。例外は kbsasami/kbfmmidi の kpi/txt/wopn と
   kbsasami_host32/64 の新規。wav / YM2608 ROM / c86ctl はサイレントでは出さない。 */
static BOOL KpiInstallExtract7z(const TCHAR* zipPath, const TCHAR* destDir, CString& errOut,
	BOOL mergeNewerOnly, BOOL silentExistingOnly)
{
	errOut.Empty();
	SevenZipArc a;
	if (!SevenZipOpenW(&a, zipPath)) {
		errOut = LL14(L"7z を開けません。", L"Could not open 7z.", L"7z illisible.",
			L"7z non apribile.", L"No se pudo abrir el 7z.", L"7z를 열 수 없습니다.",
			L"无法打开 7z。", L"تعذر فتح 7z.", L"Не удалось открыть 7z.", L"7z nicht offenbar.",
			L"Nao foi possivel abrir o 7z.", L"7z openen mislukt.", L"Nie mozna otworzyc 7z.",
			L"7z acilamadi.");
		return FALSE;
	}

	int extracted = 0;
	const UInt32 nFiles = a.db.NumFiles;
	for (UInt32 i = 0; i < nFiles; i++) {
		UpdateBusyExtractProgress((int)(i + 1), (int)nFiles);
		KpiInstallPumpThrottled();
		wchar_t nameW[1024] = {};
		if (!SevenZipFileNameW(&a, i, nameW, 1024) || !nameW[0])
			continue;
		CString rel;
		if (!KpiInstallSafeRelPathW(nameW, rel) || KpiInstallZipRelIsJunk(rel))
			continue;
		const BOOL isDir = SzArEx_IsDir(&a.db, i) ? TRUE : FALSE;
		CString outPath;
		outPath.Format(L"%s\\%s", destDir, (LPCTSTR)rel);
		if (isDir) {
			if (!silentExistingOnly)
				KpiInstallMkDirDeep(outPath);
			continue;
		}
		if (silentExistingOnly) {
			if (KpiInstallZipRelIsWav(rel) || KpiInstallZipRelIsYm2608Rom(rel) || KpiInstallZipRelIsC86ctl(rel))
				continue;
			if (!KpiInstallFileExists(outPath) && !KpiInstallZipRelSilentNewOk(rel))
				continue;
		}
		if (mergeNewerOnly) {
			const time_t tDst = KpiInstallFileMtimeUtc(outPath);
			if (tDst != 0) {
				const time_t tArc = SevenZipMTimeUtc(&a, i);
				/* UTC 比較。アーカイブの方が新しいときだけ上書き */
				if (tArc == 0 || tArc <= tDst + 2)
					continue;
			}
		}
		{
			const int slash = outPath.ReverseFind(L'\\');
			if (slash > 0)
				KpiInstallMkDirDeep(outPath.Left(slash));
		}
		const Byte* data = NULL;
		size_t sz = 0;
		if (!SevenZipExtractIndex(&a, i, &data, &sz))
			continue;
		DeleteFile(outPath);
		HANDLE hOut = CreateFile(outPath, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
		BOOL writeOk = FALSE;
		ULONGLONG written = 0;
		if (hOut != INVALID_HANDLE_VALUE) {
			writeOk = TRUE;
			if (sz > 0 && data) {
				DWORD wr = 0;
				if (!WriteFile(hOut, data, (DWORD)sz, &wr, NULL) || wr != (DWORD)sz)
					writeOk = FALSE;
				else
					written = (ULONGLONG)sz;
			}
			CloseHandle(hOut);
		}
		const UInt64 want = SzArEx_GetFileSize(&a.db, i);
		if (!writeOk || (want > 0 && written != (ULONGLONG)want)) {
			DeleteFile(outPath);
		} else {
			extracted++;
			/* 7z MTime は NTFS UTC。SetFileTime に UTC を渡すと Explorer は現地時間で表示する */
			FILETIME ftUtc = {};
			if (SevenZipMTimeUtcFileTime(&a, i, &ftUtc)) {
				HANDLE h2 = CreateFile(outPath, FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ, NULL,
					OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
				if (h2 != INVALID_HANDLE_VALUE) {
					SetFileTime(h2, NULL, NULL, &ftUtc);
					CloseHandle(h2);
				}
			}
		}
	}
	SevenZipClose(&a);
	if (extracted <= 0 && !mergeNewerOnly) {
		errOut = LL14(L"7z からファイルを展開できませんでした。", L"Could not extract files from 7z.",
			L"Extraction 7z impossible.", L"Estrazione 7z non riuscita.", L"No se pudo extraer el 7z.",
			L"7z에서 파일을 펼 수 없습니다.", L"无法从 7z 解压文件。", L"تعذر استخراج الملفات من 7z.",
			L"Не удалось распаковать 7z.", L"7z konnte nicht entpackt werden.",
			L"Nao foi possivel extrair o 7z.", L"7z uitpakken mislukt.", L"Nie mozna rozpakowac 7z.",
			L"7z acilamadi.");
		return FALSE;
	}
	return TRUE;
}

static void KpiRmTree(const CString& dir)
{
	CFileFind ff;
	BOOL more = ff.FindFile(dir + L"\\*.*");
	while (more) {
		more = ff.FindNextFile();
		if (ff.IsDots()) continue;
		if (ff.IsDirectory())
			KpiRmTree(ff.GetFilePath());
		else
			DeleteFile(ff.GetFilePath());
	}
	RemoveDirectory(dir);
}

static void KpiZpaqSetMtime(const CString& path, const FILETIME* ft)
{
	HANDLE h;
	if (!ft) return;
	h = CreateFile(path, FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ, NULL,
		OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if (h == INVALID_HANDLE_VALUE) return;
	SetFileTime(h, NULL, NULL, ft);
	CloseHandle(h);
}

static void KpiZpaqCopyDir(const CString& stage, const CString& rel, const TCHAR* destDir,
	BOOL mergeNewerOnly, BOOL silentExistingOnly, int* extracted)
{
	CFileFind ff;
	BOOL more = ff.FindFile(stage + L"\\*.*");
	while (more) {
		more = ff.FindNextFile();
		CString childRel;
		CString safe;
		CString outPath;
		if (ff.IsDots()) continue;
		KpiInstallPumpThrottled();
		childRel = rel.IsEmpty() ? ff.GetFileName() : (rel + L"\\" + ff.GetFileName());
		if (!KpiInstallSafeRelPathW(childRel, safe) || KpiInstallZipRelIsJunk(safe))
			continue;
		outPath.Format(L"%s\\%s", destDir, (LPCTSTR)safe);
		if (ff.IsDirectory()) {
			if (!silentExistingOnly)
				KpiInstallMkDirDeep(outPath);
			KpiZpaqCopyDir(ff.GetFilePath(), childRel, destDir, mergeNewerOnly, silentExistingOnly, extracted);
			continue;
		}
		if (silentExistingOnly) {
			if (KpiInstallZipRelIsWav(safe) || KpiInstallZipRelIsYm2608Rom(safe) || KpiInstallZipRelIsC86ctl(safe))
				continue;
			if (!KpiInstallFileExists(outPath) && !KpiInstallZipRelSilentNewOk(safe))
				continue;
		}
		if (mergeNewerOnly) {
			FILETIME srcFt = {};
			time_t srcT;
			time_t tDst;
			ff.GetLastWriteTime(&srcFt);
			srcT = KpiInstallFileMtimeUtc(ff.GetFilePath());
			tDst = KpiInstallFileMtimeUtc(outPath);
			if (tDst != 0 && (srcT == 0 || srcT <= tDst + 2))
				continue;
			(void)srcFt;
		}
		{
			const int slash = outPath.ReverseFind(L'\\');
			if (slash > 0)
				KpiInstallMkDirDeep(outPath.Left(slash));
		}
		DeleteFile(outPath);
		if (CopyFile(ff.GetFilePath(), outPath, FALSE)) {
			FILETIME srcFt = {};
			ff.GetLastWriteTime(&srcFt);
			KpiZpaqSetMtime(outPath, &srcFt);
			(*extracted)++;
		}
	}
}

static BOOL KpiInstallExtractZpaq(const TCHAR* zipPath, const TCHAR* destDir, CString& errOut,
	BOOL mergeNewerOnly, BOOL silentExistingOnly)
{
	TCHAR temp[MAX_PATH] = {};
	CString stage;
	int extracted = 0;
	errOut.Empty();
	if (!GetTempPath(MAX_PATH, temp)) {
		errOut = LL14(L"一時フォルダを使えません。", L"Could not use the temp folder.",
			L"Dossier temporaire indisponible.", L"Cartella temporanea non disponibile.",
			L"No se pudo usar la carpeta temporal.", L"임시 폴더를 쓸 수 없습니다.",
			L"无法使用临时文件夹。", L"تعذر استخدام المجلد المؤقت.",
			L"Временная папка недоступна.", L"Temp-Ordner nicht verfuegbar.",
			L"Pasta temporaria indisponivel.", L"Tijdelijke map niet beschikbaar.",
			L"Folder tymczasowy niedostepny.", L"Gecici klasor kullanilamadi.");
		return FALSE;
	}
	stage.Format(L"%sogg_zpaq_kpi", temp);
	KpiRmTree(stage);
	CreateDirectory(stage, NULL);
	if (ZpaqExtractToDirW(zipPath, stage) != 0) {
		KpiRmTree(stage);
		errOut = LL14(L"zpaq を開けません。", L"Could not open zpaq.", L"zpaq illisible.",
			L"zpaq non apribile.", L"No se pudo abrir el zpaq.", L"zpaq를 열 수 없습니다.",
			L"无法打开 zpaq。", L"تعذر فتح zpaq.", L"Не удалось открыть zpaq.", L"zpaq nicht offenbar.",
			L"Nao foi possivel abrir o zpaq.", L"zpaq openen mislukt.", L"Nie mozna otworzyc zpaq.",
			L"zpaq acilamadi.");
		return FALSE;
	}
	KpiZpaqCopyDir(stage, L"", destDir, mergeNewerOnly, silentExistingOnly, &extracted);
	KpiRmTree(stage);
	if (extracted <= 0 && !mergeNewerOnly) {
		errOut = LL14(L"zpaq からファイルを展開できませんでした。", L"Could not extract files from zpaq.",
			L"Extraction zpaq impossible.", L"Estrazione zpaq non riuscita.", L"No se pudo extraer el zpaq.",
			L"zpaq에서 파일을 펼 수 없습니다.", L"无法从 zpaq 解压文件。", L"تعذر استخراج الملفات من zpaq.",
			L"Не удалось распаковать zpaq.", L"zpaq konnte nicht entpackt werden.",
			L"Nao foi possivel extrair o zpaq.", L"zpaq uitpakken mislukt.", L"Nie mozna rozpakowac zpaq.",
			L"zpaq acilamadi.");
		return FALSE;
	}
	return TRUE;
}

/* mergeNewerOnly: ZIP の方が新しい→上書き。ローカルが新しければスキップ。
   silentExistingOnly: 既存ファイルのみ更新。例外は kbsasami/kbfmmidi の kpi/txt/wopn と
   kbsasami_host32/64 の新規。wav / YM2608 ROM / c86ctl はサイレントでは出さない。 */
static BOOL KpiInstallExtractZip(const TCHAR* zipPath, const TCHAR* destDir, CString& errOut,
	BOOL mergeNewerOnly, BOOL silentExistingOnly = FALSE)
{
	if (ZpaqPathIsW(zipPath))
		return KpiInstallExtractZpaq(zipPath, destDir, errOut, mergeNewerOnly, silentExistingOnly);
	if (SevenZipPathIs7zW(zipPath))
		return KpiInstallExtract7z(zipPath, destDir, errOut, mergeNewerOnly, silentExistingOnly);
	errOut.Empty();
	zlib_filefunc64_def ffunc = {};
	fill_win32_filefunc64W(&ffunc);
	unzFile uf = unzOpen2_64(zipPath, &ffunc);
	if (!uf) {
		errOut = LL14(L"ZIP を開けません。", L"Could not open ZIP.", L"ZIP illisible.",
			L"ZIP non apribile.", L"No se pudo abrir el ZIP.", L"ZIP을 열 수 없습니다.",
			L"无法打开 ZIP。", L"تعذر فتح ZIP.", L"Не удалось открыть ZIP.", L"ZIP nicht offenbar.",
			L"Nao foi possivel abrir o ZIP.", L"ZIP openen mislukt.", L"Nie mozna otworzyc ZIP.",
			L"ZIP acilamadi.");
		return FALSE;
	}
	unz_global_info64 gi = {};
	if (unzGetGlobalInfo64(uf, &gi) != UNZ_OK) {
		unzClose(uf);
		errOut = LL14(L"ZIP が不正です。", L"Invalid ZIP.", L"ZIP invalide.", L"ZIP non valido.",
			L"ZIP invalido.", L"ZIP이 올바르지 않습니다.", L"ZIP 无效。", L"ZIP غير صالح.",
			L"Некорректный ZIP.", L"ZIP ungultig.", L"ZIP invalido.", L"Ongeldige ZIP.",
			L"Nieprawidlowy ZIP.", L"Gecersiz ZIP.");
		return FALSE;
	}

	int extracted = 0;
	for (ZPOS64_T i = 0; i < gi.number_entry; i++) {
		UpdateBusyExtractProgress((int)(i + 1), (int)gi.number_entry);
		KpiInstallPumpThrottled();
		char filename_inzip[1024] = {};
		unz_file_info64 fi = {};
		if (unzGetCurrentFileInfo64(uf, &fi, filename_inzip, sizeof(filename_inzip), NULL, 0, NULL, 0) != UNZ_OK)
			break;
		CString rel;
		if (!KpiInstallSafeRelPath(filename_inzip, rel) || KpiInstallZipRelIsJunk(rel)) {
			if ((ZPOS64_T)(i + 1) < gi.number_entry) unzGoToNextFile(uf);
			continue;
		}
		const BOOL isDir = (rel.Right(1) == L"\\" || rel.Right(1) == L"/"
			|| (fi.external_fa & FILE_ATTRIBUTE_DIRECTORY) != 0);
		CString outPath;
		outPath.Format(L"%s\\%s", destDir, (LPCTSTR)rel);
		if (isDir) {
			/* サイレントは空フォルダを作って Plugins 一式を復活させない */
			if (!silentExistingOnly)
				KpiInstallMkDirDeep(outPath);
			if ((ZPOS64_T)(i + 1) < gi.number_entry) unzGoToNextFile(uf);
			continue;
		}
		if (silentExistingOnly) {
			if (KpiInstallZipRelIsWav(rel) || KpiInstallZipRelIsYm2608Rom(rel) || KpiInstallZipRelIsC86ctl(rel)) {
				if ((ZPOS64_T)(i + 1) < gi.number_entry) unzGoToNextFile(uf);
				continue;
			}
			if (!KpiInstallFileExists(outPath) && !KpiInstallZipRelSilentNewOk(rel)) {
				if ((ZPOS64_T)(i + 1) < gi.number_entry) unzGoToNextFile(uf);
				continue;
			}
		}
		if (mergeNewerOnly) {
			const time_t tDst = KpiInstallFileMtimeUtc(outPath);
			if (tDst != 0) {
				const time_t tZip = KpiInstallZipInfoMtimeUtc(fi);
				/* UTC 比較。ZIP の方が新しいときだけ上書き（自前ビルド KPI/DLL を守る） */
				if (tZip == 0 || tZip <= tDst + 2) {
					if ((ZPOS64_T)(i + 1) < gi.number_entry) unzGoToNextFile(uf);
					continue;
				}
			}
		}
		{
			const int slash = outPath.ReverseFind(L'\\');
			if (slash > 0)
				KpiInstallMkDirDeep(outPath.Left(slash));
		}
		if (unzOpenCurrentFile(uf) != UNZ_OK) {
			if ((ZPOS64_T)(i + 1) < gi.number_entry) unzGoToNextFile(uf);
			continue;
		}
		DeleteFile(outPath);
		HANDLE hOut = CreateFile(outPath, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
		BOOL writeOk = FALSE;
		ULONGLONG written = 0;
		if (hOut != INVALID_HANDLE_VALUE) {
			writeOk = TRUE;
			char buf[8192];
			int n;
			while ((n = unzReadCurrentFile(uf, buf, sizeof(buf))) > 0) {
				DWORD wr = 0;
				if (!WriteFile(hOut, buf, (DWORD)n, &wr, NULL) || wr != (DWORD)n) {
					writeOk = FALSE;
					break;
				}
				written += (ULONGLONG)n;
			}
			if (n < 0) writeOk = FALSE;
			CloseHandle(hOut);
		}
		unzCloseCurrentFile(uf);
		if (!writeOk || (fi.uncompressed_size > 0 && written != (ULONGLONG)fi.uncompressed_size)) {
			DeleteFile(outPath);
		} else {
			extracted++;
			/* ZIP 現地時刻 → UTC で書き込み。Explorer は現地時間で表示する */
			FILETIME ftUtc = {};
			if (KpiInstallZipInfoToUtcFileTime(fi, &ftUtc)) {
				HANDLE h2 = CreateFile(outPath, FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ, NULL,
					OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
				if (h2 != INVALID_HANDLE_VALUE) {
					SetFileTime(h2, NULL, NULL, &ftUtc);
					CloseHandle(h2);
				}
			}
		}
		if ((ZPOS64_T)(i + 1) < gi.number_entry)
			unzGoToNextFile(uf);
	}
	unzClose(uf);
	/* マージ時は「全部スキップ」も成功（既に最新） */
	if (extracted <= 0 && !mergeNewerOnly) {
		errOut = LL14(L"ZIP からファイルを展開できませんでした。", L"Could not extract files from ZIP.",
			L"Extraction ZIP impossible.", L"Estrazione ZIP non riuscita.", L"No se pudo extraer el ZIP.",
			L"ZIP에서 파일을 펼 수 없습니다.", L"无法从 ZIP 解压文件。", L"تعذر استخراج الملفات من ZIP.",
			L"Не удалось распаковать ZIP.", L"ZIP konnte nicht entpackt werden.",
			L"Nao foi possivel extrair o ZIP.", L"ZIP uitpakken mislukt.", L"Nie mozna rozpakowac ZIP.",
			L"ZIP acilamadi.");
		return FALSE;
	}
	return TRUE;
}

BOOL KpiInstall_DownloadAndExtract(LPCTSTR exeDir, KpiInstallProgressFn progress, void* ctx, CString& errOut)
{
	errOut.Empty();
	if (!exeDir || !exeDir[0]) {
		errOut = LL14(L"配置先が不正です。", L"Invalid destination.", L"Destination invalide.",
			L"Destinazione non valida.", L"Destino invalido.", L"배치 위치가 올바르지 않습니다.",
			L"目标路径无效。", L"الوجهة غير صالحة.", L"Некорректный путь.", L"Ziel ungultig.",
			L"Destino invalido.", L"Ongeldige bestemming.", L"Nieprawidlowa sciezka.", L"Hedef gecersiz.");
		return FALSE;
	}

	TCHAR tmp[MAX_PATH] = {};
	GetTempPath(MAX_PATH, tmp);
	TCHAR zipPath[MAX_PATH] = {};
	DeleteFile(CString(tmp) + L"ogg_kpi_Plugins.oxz");
	DeleteFile(CString(tmp) + L"ogg_kpi_Plugins.7z");
	DeleteFile(CString(tmp) + L"ogg_kpi_Plugins.zip");

	if (progress) progress(0, ctx);

	HINTERNET hInet = InternetOpen(L"oggKpiPluginInstall/1.0", INTERNET_OPEN_TYPE_PRECONFIG, NULL, NULL, 0);
	if (!hInet) {
		errOut = LL14(L"ネットワークを初期化できません。", L"Could not init network.", L"Reseau indisponible.",
			L"Rete non disponibile.", L"Red no disponible.", L"네트워크 초기화 실패.", L"无法初始化网络。",
			L"تعذر تهيئة الشبكة.", L"Сеть недоступна.", L"Netzwerk nicht initialisierbar.",
			L"Nao foi possivel iniciar a rede.", L"Netwerk starten mislukt.", L"Nie mozna zainicjowac sieci.",
			L"Ag baslatilamadi.");
		return FALSE;
	}
	KpiInstallInetTune(hInet);
	DWORD timeout = 600000;
	InternetSetOption(hInet, INTERNET_OPTION_CONNECT_TIMEOUT, &timeout, sizeof(timeout));
	InternetSetOption(hInet, INTERNET_OPTION_RECEIVE_TIMEOUT, &timeout, sizeof(timeout));
	InternetSetOption(hInet, INTERNET_OPTION_SEND_TIMEOUT, &timeout, sizeof(timeout));

	const TCHAR* urls[3] = {
		L"https://ppp.oohara.jp/download/Plugins.oxz",
		L"https://ppp.oohara.jp/download/Plugins.7z",
		L"https://ppp.oohara.jp/download/Plugins.zip"
	};
	const TCHAR* exts[3] = { L".oxz", L".7z", L".zip" };
	const DWORD flags = INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE
		| INTERNET_FLAG_KEEP_CONNECTION | INTERNET_FLAG_NO_UI
		| INTERNET_FLAG_SECURE
		| INTERNET_FLAG_IGNORE_CERT_DATE_INVALID | INTERNET_FLAG_IGNORE_CERT_CN_INVALID;
	HINTERNET hUrl = NULL;
	DWORD status = 0, slen = sizeof(status);
	for (int ui = 0; ui < 3; ui++) {
		_sntprintf_s(zipPath, _TRUNCATE, L"%sogg_kpi_Plugins%s", tmp, exts[ui]);
		DeleteFile(zipPath);
		if (hUrl) InternetCloseHandle(hUrl);
		hUrl = InternetOpenUrl(hInet, urls[ui], NULL, 0, flags, 0);
		status = 0;
		slen = sizeof(status);
		if (hUrl && HttpQueryInfo(hUrl, HTTP_QUERY_STATUS_CODE | HTTP_QUERY_FLAG_NUMBER, &status, &slen, NULL)
			&& status >= 200 && status < 300)
			break;
		if (hUrl) {
			InternetCloseHandle(hUrl);
			hUrl = NULL;
		}
	}
	if (!hUrl) {
		InternetCloseHandle(hInet);
		errOut = LL14(L"ダウンロードに失敗しました。", L"Download failed.", L"Echec du telechargement.",
			L"Download non riuscito.", L"Fallo la descarga.", L"다운로드 실패.", L"下载失败。",
			L"فشل التنزيل.", L"Сбой загрузки.", L"Download fehlgeschlagen.",
			L"Falha no download.", L"Download mislukt.", L"Pobieranie nieudane.", L"Indirme basarisiz.");
		return FALSE;
	}
	KpiInstallInetTune(hUrl);

	status = 0;
	slen = sizeof(status);
	if (!HttpQueryInfo(hUrl, HTTP_QUERY_STATUS_CODE | HTTP_QUERY_FLAG_NUMBER, &status, &slen, NULL)
		|| status < 200 || status >= 300) {
		InternetCloseHandle(hUrl);
		InternetCloseHandle(hInet);
		errOut = LL14(L"ダウンロードに失敗しました（サーバー応答エラー）。",
			L"Download failed (server error).", L"Echec du telechargement (serveur).",
			L"Download non riuscito (server).", L"Fallo la descarga (servidor).",
			L"다운로드 실패(서버 오류).", L"下载失败（服务器错误）。", L"فشل التنزيل (خطأ بالخادم).",
			L"Сбой загрузки (ошибка сервера).", L"Download fehlgeschlagen (Server).",
			L"Falha no download (servidor).", L"Download mislukt (server).",
			L"Pobieranie nieudane (serwer).", L"Indirme basarisiz (sunucu).");
		return FALSE;
	}

	ULONGLONG contentLen = 0;
	{
		char lenBuf[64] = {};
		DWORD lenBufLen = sizeof(lenBuf);
		if (HttpQueryInfoA(hUrl, HTTP_QUERY_CONTENT_LENGTH, lenBuf, &lenBufLen, NULL))
			contentLen = (ULONGLONG)_atoi64(lenBuf);
	}

	HANDLE hFile = CreateFile(zipPath, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
		FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, NULL);
	if (hFile == INVALID_HANDLE_VALUE) {
		InternetCloseHandle(hUrl);
		InternetCloseHandle(hInet);
		errOut = LL14(L"一時ファイルを作成できません。", L"Could not create temp file.", L"Fichier temporaire impossible.",
			L"Impossibile creare file temporaneo.", L"No se pudo crear archivo temporal.",
			L"임시 파일을 만들 수 없습니다.", L"无法创建临时文件。", L"تعذر إنشاء ملف مؤقت.",
			L"Не удалось создать временный файл.", L"Temp-Datei nicht erstellbar.",
			L"Nao foi possivel criar arquivo temporario.", L"Tijdelijk bestand maken mislukt.",
			L"Nie mozna utworzyc pliku tymczasowego.", L"Gecici dosya olusturulamadi.");
		return FALSE;
	}

	BYTE* buf = (BYTE*)malloc(kKpiDlChunk);
	if (!buf) {
		CloseHandle(hFile);
		InternetCloseHandle(hUrl);
		InternetCloseHandle(hInet);
		errOut = LL14(L"メモリが足りません。", L"Out of memory.", L"Memoire insuffisante.",
			L"Memoria insufficiente.", L"Memoria insuficiente.", L"메모리가 부족합니다.",
			L"内存不足。", L"نفاد الذاكرة.", L"Недостаточно памяти.", L"Zu wenig Speicher.",
			L"Memoria insuficiente.", L"Onvoldoende geheugen.", L"Za malo pamieci.", L"Bellek yetersiz.");
		return FALSE;
	}
	DWORD read = 0;
	ULONGLONG total = 0;
	DWORD lastUi = GetTickCount();
	BOOL ok = TRUE;
	while (InternetReadFile(hUrl, buf, kKpiDlChunk, &read) && read > 0) {
		DWORD wr = 0;
		if (!WriteFile(hFile, buf, read, &wr, NULL) || wr != read) {
			ok = FALSE;
			break;
		}
		total += read;
		const DWORD now = GetTickCount();
		if (progress && (now - lastUi) >= kKpiUiMs) {
			lastUi = now;
			int pct = 0;
			if (contentLen > 0)
				pct = (int)((total * 90ULL) / contentLen);
			else
				pct = (int)((total / (256ULL * 1024ULL)) % 90);
			if (pct > 90) pct = 90;
			if (pct < 0) pct = 0;
			progress(pct, ctx);
			KpiInstallPumpThrottled();
		}
	}
	free(buf);
	CloseHandle(hFile);
	InternetCloseHandle(hUrl);
	InternetCloseHandle(hInet);

	if (!ok || total < 1000ULL) {
		DeleteFile(zipPath);
		errOut = LL14(L"ダウンロードが完了しませんでした。", L"Download incomplete.", L"Telechargement incomplet.",
			L"Download incompleto.", L"Descarga incompleta.", L"다운로드가 완료되지 않았습니다.",
			L"下载未完成。", L"التنزيل غير مكتمل.", L"Загрузка не завершена.", L"Download unvollstandig.",
			L"Download incompleto.", L"Download onvolledig.", L"Pobieranie niekompletne.", L"Indirme tamamlanmadi.");
		return FALSE;
	}

	if (progress) {
		progress(92, ctx);
		KpiInstallPump();
	}
	ok = KpiInstallExtractZip(zipPath, exeDir, errOut, FALSE);
	DeleteFile(zipPath);
	if (progress) {
		progress(ok ? 100 : 92, ctx);
		KpiInstallPump();
	}
	return ok;
}

// ---------------------------------------------------------------------------
// Plugins.zip サイレント更新（kbsasami / 既存 KPI の日付マージ）
// oxz → 7z → zip。展開は exe 内。
// https://ppp.oohara.jp/download/Plugins.oxz
// https://ppp.oohara.jp/download/Plugins.7z
// https://ppp.oohara.jp/download/Plugins.zip
// DL 条件: kbsasami.kpi が無い、または アーカイブ Last-Modified が exe より新しい
// 展開: kbsasami/kbfmmidi の kpi/txt/wopn と kbsasami_host32/64 は新規可。他は既存のみ。
// wav / リズム ROM / c86ctl は出さない。
// 一式（リズム含む）はメニューから Plugins.zip を手動取得したときだけ。
// ---------------------------------------------------------------------------

static const TCHAR* PLUGINS_ZST_URL = L"https://ppp.oohara.jp/download/Plugins.oxz";
static const TCHAR* PLUGINS_7Z_URL = L"https://ppp.oohara.jp/download/Plugins.7z";
static const TCHAR* PLUGINS_ZIP_URL = L"https://ppp.oohara.jp/download/Plugins.zip";

static const TCHAR* KpiArchiveExt(LPCTSTR url)
{
	size_t n = url ? _tcslen(url) : 0;
	if (n >= 4 && _tcsicmp(url + n - 4, L".oxz") == 0) return L".oxz";
	if (n >= 3 && _tcsicmp(url + n - 3, L".7z") == 0) return L".7z";
	return L".zip";
}

static time_t KpiInstallFileMtimeUtc(LPCTSTR path)
{
	if (!path || !path[0]) return 0;
	WIN32_FILE_ATTRIBUTE_DATA fad = {};
	if (!GetFileAttributesEx(path, GetFileExInfoStandard, &fad))
		return 0;
	ULARGE_INTEGER ull;
	ull.LowPart = fad.ftLastWriteTime.dwLowDateTime;
	ull.HighPart = fad.ftLastWriteTime.dwHighDateTime;
	if (ull.QuadPart < 116444736000000000ULL)
		return 0;
	return (time_t)((ull.QuadPart - 116444736000000000ULL) / 10000000ULL);
}

static ULONGLONG KpiInstallFileSize(LPCTSTR path)
{
	if (!path || !path[0]) return 0;
	WIN32_FILE_ATTRIBUTE_DATA fad = {};
	if (!GetFileAttributesEx(path, GetFileExInfoStandard, &fad))
		return 0;
	return ((ULONGLONG)fad.nFileSizeHigh << 32) | fad.nFileSizeLow;
}

// Last-Modified（UTC）。HTTP HEAD（405 時のみ GET）で高速取得。失敗は 0。
static time_t KpiInstallHttpLastModified(LPCTSTR url)
{
	if (!url || !url[0]) return 0;
	KpiInstallPumpThrottled();
	HINTERNET hInet = InternetOpen(L"oggKbsasamiUpdate/1.0", INTERNET_OPEN_TYPE_PRECONFIG, NULL, NULL, 0);
	if (!hInet) return 0;
	DWORD timeout = 3500;
	InternetSetOption(hInet, INTERNET_OPTION_CONNECT_TIMEOUT, &timeout, sizeof(timeout));
	InternetSetOption(hInet, INTERNET_OPTION_RECEIVE_TIMEOUT, &timeout, sizeof(timeout));
	InternetSetOption(hInet, INTERNET_OPTION_SEND_TIMEOUT, &timeout, sizeof(timeout));

	TCHAR hostBuf[256] = {};
	TCHAR pathBuf[1024] = {};
	TCHAR extraBuf[512] = {};
	URL_COMPONENTS uc = {};
	uc.dwStructSize = sizeof(uc);
	uc.lpszHostName = hostBuf;
	uc.dwHostNameLength = _countof(hostBuf);
	uc.lpszUrlPath = pathBuf;
	uc.dwUrlPathLength = _countof(pathBuf);
	uc.lpszExtraInfo = extraBuf;
	uc.dwExtraInfoLength = _countof(extraBuf);
	if (!InternetCrackUrl(url, 0, 0, &uc) || !hostBuf[0]) {
		InternetCloseHandle(hInet);
		return 0;
	}
	const bool isHttps = (uc.nScheme == INTERNET_SCHEME_HTTPS);
	const INTERNET_PORT port = uc.nPort ? uc.nPort : (isHttps ? INTERNET_DEFAULT_HTTPS_PORT : INTERNET_DEFAULT_HTTP_PORT);
	HINTERNET hConn = InternetConnect(hInet, hostBuf, port, NULL, NULL, INTERNET_SERVICE_HTTP, 0, 0);
	if (!hConn) {
		InternetCloseHandle(hInet);
		return 0;
	}
	CString obj = pathBuf[0] ? CString(pathBuf) : CString(L"/");
	if (extraBuf[0]) obj += extraBuf;
	CString noCacheObj;
	noCacheObj.Format(L"%s%ct=%lld", (LPCTSTR)obj, obj.Find(L'?') >= 0 ? L'&' : L'?', (long long)time(NULL));

	DWORD flags = INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE | INTERNET_FLAG_PRAGMA_NOCACHE
		| INTERNET_FLAG_KEEP_CONNECTION | INTERNET_FLAG_NO_UI;
	if (isHttps) {
		flags |= INTERNET_FLAG_SECURE
			| INTERNET_FLAG_IGNORE_CERT_DATE_INVALID
			| INTERNET_FLAG_IGNORE_CERT_CN_INVALID;
	}

	time_t result = 0;
	for (int attempt = 0; attempt < 2; ++attempt) {
		const TCHAR* verb = (attempt == 0) ? L"HEAD" : L"GET";
		HINTERNET hReq = HttpOpenRequest(hConn, verb, noCacheObj, NULL, NULL, NULL, flags, 0);
		if (!hReq) break;
		if (isHttps) {
			DWORD secFlags = 0, secLen = sizeof(secFlags);
			if (InternetQueryOption(hReq, INTERNET_OPTION_SECURITY_FLAGS, &secFlags, &secLen)) {
				secFlags |= SECURITY_FLAG_IGNORE_UNKNOWN_CA
					| SECURITY_FLAG_IGNORE_CERT_CN_INVALID
					| SECURITY_FLAG_IGNORE_CERT_DATE_INVALID
					| SECURITY_FLAG_IGNORE_REVOCATION;
				InternetSetOption(hReq, INTERNET_OPTION_SECURITY_FLAGS, &secFlags, sizeof(secFlags));
			}
		}
		if (!HttpSendRequest(hReq, NULL, 0, NULL, 0)) {
			InternetCloseHandle(hReq);
			break;
		}
		DWORD status = 0, slen = sizeof(status);
		if (HttpQueryInfo(hReq, HTTP_QUERY_STATUS_CODE | HTTP_QUERY_FLAG_NUMBER, &status, &slen, NULL)) {
			if (status == 405 && attempt == 0) {
				InternetCloseHandle(hReq);
				continue;
			}
			if (status != 200) {
				InternetCloseHandle(hReq);
				break;
			}
		}
		char rawDate[256] = {};
		DWORD rawLen = sizeof(rawDate);
		if (HttpQueryInfoA(hReq, HTTP_QUERY_LAST_MODIFIED, rawDate, &rawLen, NULL)) {
			SYSTEMTIME st = {};
			if (InternetTimeToSystemTimeA(rawDate, &st, 0)) {
				FILETIME ft;
				SystemTimeToFileTime(&st, &ft);
				ULARGE_INTEGER ull;
				ull.LowPart = ft.dwLowDateTime;
				ull.HighPart = ft.dwHighDateTime;
				result = (time_t)((ull.QuadPart - 116444736000000000ULL) / 10000000ULL);
			}
		}
		InternetCloseHandle(hReq);
		break;
	}
	InternetCloseHandle(hConn);
	InternetCloseHandle(hInet);
	return result;
}

struct KpiHeadProbeTask {
	LPCTSTR url;
	time_t mod;
};

static DWORD WINAPI KpiHeadProbeWorker(LPVOID param)
{
	KpiHeadProbeTask* t = (KpiHeadProbeTask*)param;
	if (t && t->url)
		t->mod = KpiInstallHttpLastModified(t->url);
	return 0;
}

static LPCTSTR KpiInstallPluginsArchiveUrl(time_t* outMod)
{
	if (outMod)
		*outMod = 0;

	// 起動時並列プリフェッチの結果があれば再 HEAD せず即座に使う（オフラインなら即スキップ）
	TCHAR cachedUrl[512] = {};
	time_t cachedMod = 0;
	bool cachedOffline = false;
	if (UpdateCheckGetStartupPluginsArchive(cachedUrl, _countof(cachedUrl), &cachedMod, &cachedOffline)) {
		if (cachedOffline)
			return NULL;
		if (cachedUrl[0] && cachedMod != 0) {
			if (outMod) *outMod = cachedMod;
			if (_tcsicmp(cachedUrl, PLUGINS_ZST_URL) == 0) return PLUGINS_ZST_URL;
			if (_tcsicmp(cachedUrl, PLUGINS_7Z_URL) == 0) return PLUGINS_7Z_URL;
			if (_tcsicmp(cachedUrl, PLUGINS_ZIP_URL) == 0) return PLUGINS_ZIP_URL;
		}
		return NULL;
	}

	// キャッシュ未使用時は 3 候補を並列 HEAD 確認（固定配列・std 不使用）
	KpiHeadProbeTask tasks[3] = {
		{ PLUGINS_ZST_URL, 0 },
		{ PLUGINS_7Z_URL, 0 },
		{ PLUGINS_ZIP_URL, 0 }
	};
	HANDLE th[3] = {};
	int started = 0;
	for (int i = 0; i < 3; ++i) {
		HANDLE h = CreateThread(NULL, 0, KpiHeadProbeWorker, &tasks[i], 0, NULL);
		if (h) th[started++] = h;
		else tasks[i].mod = KpiInstallHttpLastModified(tasks[i].url);
	}
	if (started > 0) {
		for (int i = 0; i < started; ) {
			const DWORD wr = ::MsgWaitForMultipleObjects(1, &th[i], FALSE, 15, QS_ALLINPUT);
			if (wr == WAIT_OBJECT_0 || wr == WAIT_FAILED) {
				++i;
			} else {
				UpdateBusyPumpUi();
			}
		}
		for (int i = 0; i < started; ++i)
			CloseHandle(th[i]);
	}
	for (int i = 0; i < 3; ++i) {
		if (tasks[i].mod != 0) {
			if (outMod) *outMod = tasks[i].mod;
			return tasks[i].url;
		}
	}
	return NULL;
}

static BOOL KpiInstallHttpDownloadFile(LPCTSTR url, LPCTSTR destPath)
{
	if (!url || !destPath) return FALSE;
	UpdateBusyBeginFile(KpiInstallUrlLeaf(url));
	DeleteFile(destPath);
	HINTERNET hInet = InternetOpen(L"oggKbsasamiUpdate/1.0", INTERNET_OPEN_TYPE_PRECONFIG, NULL, NULL, 0);
	if (!hInet) return FALSE;
	KpiInstallInetTune(hInet);
	DWORD timeout = 120000;
	InternetSetOption(hInet, INTERNET_OPTION_CONNECT_TIMEOUT, &timeout, sizeof(timeout));
	InternetSetOption(hInet, INTERNET_OPTION_RECEIVE_TIMEOUT, &timeout, sizeof(timeout));
	InternetSetOption(hInet, INTERNET_OPTION_SEND_TIMEOUT, &timeout, sizeof(timeout));

	CString noCache;
	noCache.Format(L"%s?t=%lld", url, (long long)time(NULL));
	const DWORD flags = INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE | INTERNET_FLAG_PRAGMA_NOCACHE
		| INTERNET_FLAG_SECURE | INTERNET_FLAG_KEEP_CONNECTION
		| INTERNET_FLAG_IGNORE_CERT_DATE_INVALID | INTERNET_FLAG_IGNORE_CERT_CN_INVALID
		| INTERNET_FLAG_NO_UI;
	HINTERNET hUrl = InternetOpenUrl(hInet, noCache, NULL, 0, flags, 0);
	if (!hUrl) {
		InternetCloseHandle(hInet);
		return FALSE;
	}
	KpiInstallInetTune(hUrl);
	DWORD status = 0, slen = sizeof(status);
	if (!HttpQueryInfo(hUrl, HTTP_QUERY_STATUS_CODE | HTTP_QUERY_FLAG_NUMBER, &status, &slen, NULL)
		|| status < 200 || status >= 300) {
		InternetCloseHandle(hUrl);
		InternetCloseHandle(hInet);
		return FALSE;
	}
	ULONGLONG contentLen = 0;
	{
		char lenBuf[64] = { 0 };
		DWORD lenBufLen = sizeof(lenBuf);
		if (HttpQueryInfoA(hUrl, HTTP_QUERY_CONTENT_LENGTH, lenBuf, &lenBufLen, NULL))
			contentLen = (ULONGLONG)_atoi64(lenBuf);
	}
	HANDLE hFile = CreateFile(destPath, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
		FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, NULL);
	if (hFile == INVALID_HANDLE_VALUE) {
		InternetCloseHandle(hUrl);
		InternetCloseHandle(hInet);
		return FALSE;
	}
	BYTE* buf = (BYTE*)malloc(kKpiDlChunk);
	if (!buf) {
		CloseHandle(hFile);
		InternetCloseHandle(hUrl);
		InternetCloseHandle(hInet);
		return FALSE;
	}
	DWORD read = 0;
	ULONGLONG total = 0;
	BOOL ok = TRUE;
	while (InternetReadFile(hUrl, buf, kKpiDlChunk, &read) && read > 0) {
		DWORD wr = 0;
		if (!WriteFile(hFile, buf, read, &wr, NULL) || wr != read) {
			ok = FALSE;
			break;
		}
		total += read;
		UpdateBusyFileProgress(total, contentLen);
	}
	free(buf);
	CloseHandle(hFile);
	InternetCloseHandle(hUrl);
	InternetCloseHandle(hInet);
	if (!ok || total < 1000ULL) {
		DeleteFile(destPath);
		return FALSE;
	}
	return TRUE;
}

static void KpiInstallEnsureRhythmAssets(LPCTSTR exeDir);
static BOOL KpiInstallEnsureFmMidiSidecars(LPCTSTR exeDir);
static BOOL KpiInstallFmMidiSidecarsStillMissing(LPCTSTR exeDir);
static BOOL KpiInstallEnsureSasamiHosts(LPCTSTR exeDir);
static BOOL KpiInstallSasamiHostsStillMissing(LPCTSTR exeDir);

/* 起動1回だけ Plugins.zip を検討（kbsasami / fmpmd の二重 DL 防止） */
static BOOL KpiInstallSilentMaybeFetchPluginsZip(LPCTSTR exeDir)
{
	static BOOL s_done = FALSE;
	static BOOL s_did = FALSE;
	if (s_done)
		return s_did;
	s_done = TRUE;

	if (!exeDir || !exeDir[0])
		return FALSE;

	DWORD netFlags = 0;
	if (!InternetGetConnectedState(&netFlags, 0))
		return FALSE;

	TCHAR sasKpi[MAX_PATH * 2] = {};
	TCHAR sasKpi64[MAX_PATH * 2] = {};
	_sntprintf_s(sasKpi, _TRUNCATE, L"%sPlugins\\kbsasami\\kbsasami.kpi", exeDir);
	_sntprintf_s(sasKpi64, _TRUNCATE, L"%sPlugins\\kbsasami\\x64\\kbsasami.kpi", exeDir);
	const BOOL needSasami =
		(!KpiInstallFileExists(sasKpi) && !KpiInstallFileExists(sasKpi64)) ? TRUE : FALSE;
	/* KPI はあるが gs/xg.wopn や programs.txt が無い → 音色が壊れるので ZIP も試す */
	const BOOL needSidecar = KpiInstallFmMidiSidecarsStillMissing(exeDir);
	/* KPI はあるが host32/64 が無い → G.I.M.I.C / 異アーキ VST が動かないので ZIP も試す */
	const BOOL needHost = KpiInstallSasamiHostsStillMissing(exeDir);

	TCHAR exePath[MAX_PATH] = {};
	GetModuleFileName(NULL, exePath, MAX_PATH);
	const time_t exeMt = KpiInstallFileMtimeUtc(exePath);

	BOOL doDownload = FALSE;
	time_t serverMod = 0;
	LPCTSTR pluginsUrl = NULL;
	if (needSasami || needSidecar || needHost) {
		doDownload = TRUE;
	} else {
		pluginsUrl = KpiInstallPluginsArchiveUrl(&serverMod);
		/* アーカイブが exe より新しければ既存分を更新。判定不能・古ければ DL しない */
		if (serverMod != 0 && exeMt != 0 && serverMod > exeMt + 120)
			doDownload = TRUE;
	}

	if (!doDownload)
		return FALSE;

	if (!pluginsUrl)
		pluginsUrl = KpiInstallPluginsArchiveUrl(NULL);
	if (!pluginsUrl)
		return FALSE;

	TCHAR tmp[MAX_PATH] = {};
	GetTempPath(MAX_PATH, tmp);
	TCHAR zipPath[MAX_PATH] = {};
	const TCHAR* ext = KpiArchiveExt(pluginsUrl);
	_sntprintf_s(zipPath, _TRUNCATE, L"%sogg_kpi_Plugins_silent%s", tmp, ext);
	if (!KpiInstallHttpDownloadFile(pluginsUrl, zipPath))
		return FALSE;

	UpdateBusyShowExtract(KpiInstallUrlLeaf(pluginsUrl));
	CString err;
	/* 既存のみ更新。kbsasami/kbfmmidi の kpi/txt/wopn と host32/64 は新規可。c86ctl は出さない */
	const BOOL ok = KpiInstallExtractZip(zipPath, exeDir, err, TRUE, TRUE);
	DeleteFile(zipPath);
	s_did = ok ? TRUE : FALSE;
	return s_did;
}

BOOL KpiInstall_SilentUpdateKbsasami(LPCTSTR exeDir)
{
	if (!exeDir || !exeDir[0])
		return FALSE;
	/* 手元の WOPN/programs.txt / host32/64 を先に埋める。足りなければ ZIP。リズム wav/bin と c86ctl は手動 */
	BOOL did = KpiInstallEnsureFmMidiSidecars(exeDir);
	did |= KpiInstallEnsureSasamiHosts(exeDir);
	did |= KpiInstallSilentMaybeFetchPluginsZip(exeDir);
	did |= KpiInstallEnsureFmMidiSidecars(exeDir);
	did |= KpiInstallEnsureSasamiHosts(exeDir);
	return did;
}


static const TCHAR* C60_WINFMP_ZIP_URL = L"https://c60.la.coocan.jp/download/WinFMP052.zip";
static const TCHAR* AOSOFT_PDZF_ZIP_URL = L"https://aosoft.jp/cgi-bin/download.cgi?file=pdzfz8x_Release_v2.0.1.zip";

#ifndef IMAGE_FILE_MACHINE_AMD64
#define IMAGE_FILE_MACHINE_AMD64 0x8664
#endif
#ifndef IMAGE_FILE_MACHINE_I386
#define IMAGE_FILE_MACHINE_I386 0x014c
#endif

static void KpiInstallEnsureFmpmdDirs(LPCTSTR exeDir)
{
	if (!exeDir || !exeDir[0]) return;
	TCHAR p[MAX_PATH * 2] = {};
	_sntprintf_s(p, _TRUNCATE, L"%sPlugins", exeDir);
	CreateDirectory(p, NULL);
	_sntprintf_s(p, _TRUNCATE, L"%sPlugins\\Kobarin", exeDir);
	CreateDirectory(p, NULL);
	_sntprintf_s(p, _TRUNCATE, L"%sPlugins\\Kobarin\\fmpmd", exeDir);
	CreateDirectory(p, NULL);
	_sntprintf_s(p, _TRUNCATE, L"%sPlugins\\Kobarin\\fmpmd\\Rhythm", exeDir);
	CreateDirectory(p, NULL);
	_sntprintf_s(p, _TRUNCATE, L"%sPlugins\\kbsasami", exeDir);
	CreateDirectory(p, NULL);
}

static BOOL KpiInstallFileExists(LPCTSTR path)
{
	return (path && path[0] && GetFileAttributes(path) != INVALID_FILE_ATTRIBUTES) ? TRUE : FALSE;
}

/* Plugins.zip 同梱のリズム資産（既存配布物）。欠落時のみ補完する */
static void KpiInstallCopyIfMissing(LPCTSTR src, LPCTSTR dst)
{
	if (!KpiInstallFileExists(src) || !dst || !dst[0]) return;
	if (KpiInstallFileExists(dst)) return;
	{
		const size_t n = _tcslen(dst);
		for (size_t i = n; i > 0; --i) {
			if (dst[i - 1] == L'\\' || dst[i - 1] == L'/') {
				TCHAR dir[MAX_PATH * 2] = {};
				_tcsncpy_s(dir, dst, i - 1);
				KpiInstallMkDirDeep(dir);
				break;
			}
		}
	}
	CopyFile(src, dst, TRUE);
}

static BOOL KpiInstallDirHasKpi(LPCTSTR dir, LPCTSTR kpiName)
{
	if (!dir || !dir[0] || !kpiName || !kpiName[0])
		return FALSE;
	TCHAR p[MAX_PATH * 2] = {};
	_sntprintf_s(p, _TRUNCATE, L"%s\\%s", dir, kpiName);
	return KpiInstallFileExists(p);
}

static BOOL KpiInstallDirMissingSidecar(LPCTSTR dir, LPCTSTR kpiName)
{
	if (!KpiInstallDirHasKpi(dir, kpiName))
		return FALSE;
	return FALSE;
}

static BOOL KpiInstallFmMidiSidecarsStillMissing(LPCTSTR exeDir)
{
	if (!exeDir || !exeDir[0])
		return FALSE;
	static const TCHAR* kRel[] = {
		L"Plugins\\kbsasami",
		L"Plugins\\kbsasami\\x64",
		L"Plugins\\Kobarin\\kbfmmidi",
		L"x64\\Plugins\\kbsasami",
		L"x64\\Plugins\\kbsasami\\x64",
		L"x64\\Plugins\\Kobarin\\kbfmmidi",
	};
	static const TCHAR* kKpi[] = {
		L"kbsasami.kpi", L"kbsasami.kpi", L"kbfmmidi.kpi",
		L"kbsasami.kpi", L"kbsasami.kpi", L"kbfmmidi.kpi",
	};
	for (int i = 0; i < (int)(sizeof(kRel) / sizeof(kRel[0])); ++i) {
		TCHAR d[MAX_PATH * 2] = {};
		_sntprintf_s(d, _TRUNCATE, L"%s%s", exeDir, kRel[i]);
		if (KpiInstallDirMissingSidecar(d, kKpi[i]))
			return TRUE;
	}
	return FALSE;
}

/* KPI があるフォルダへ、欠けている programs.txt / gs.wopn / xg.wopn を埋める */
static BOOL KpiInstallEnsureFmMidiSidecars(LPCTSTR exeDir)
{
	if (!exeDir || !exeDir[0])
		return FALSE;

	static const TCHAR* kSrcRel[] = {
		L"Plugins\\.ogg_kpi_fmmon\\x64",
		L"Plugins\\.ogg_kpi_fmmon",
		L"Plugins\\kbsasami",
		L"Plugins\\kbsasami\\x64",
		L"Plugins\\Kobarin\\kbfmmidi",
		L"x64\\Plugins\\kbsasami",
		L"x64\\Plugins\\kbsasami\\x64",
		L"x64\\Plugins\\Kobarin\\kbfmmidi",
	};
	TCHAR srcAbs[8][MAX_PATH * 2] = {};
	int nSrc = 0;
	for (int i = 0; i < (int)(sizeof(kSrcRel) / sizeof(kSrcRel[0])); ++i) {
		_sntprintf_s(srcAbs[nSrc], _TRUNCATE, L"%s%s", exeDir, kSrcRel[i]);
		if (GetFileAttributes(srcAbs[nSrc]) != INVALID_FILE_ATTRIBUTES)
			++nSrc;
	}

	static const TCHAR* kDstRel[] = {
		L"Plugins\\kbsasami",
		L"Plugins\\kbsasami\\x64",
		L"Plugins\\Kobarin\\kbfmmidi",
		L"x64\\Plugins\\kbsasami",
		L"x64\\Plugins\\kbsasami\\x64",
		L"x64\\Plugins\\Kobarin\\kbfmmidi",
	};
	static const TCHAR* kDstKpi[] = {
		L"kbsasami.kpi", L"kbsasami.kpi", L"kbfmmidi.kpi",
		L"kbsasami.kpi", L"kbsasami.kpi", L"kbfmmidi.kpi",
	};

	BOOL did = FALSE;
	for (int d = 0; d < (int)(sizeof(kDstRel) / sizeof(kDstRel[0])); ++d) {
		TCHAR destDir[MAX_PATH * 2] = {};
		_sntprintf_s(destDir, _TRUNCATE, L"%s%s", exeDir, kDstRel[d]);
		if (!KpiInstallDirHasKpi(destDir, kDstKpi[d]))
			continue;
	}
	return did;
}

static BOOL KpiInstallSasamiHostsStillMissing(LPCTSTR exeDir)
{
	if (!exeDir || !exeDir[0])
		return FALSE;
	static const TCHAR* kKpi[] = {
		L"Plugins\\kbsasami\\kbsasami.kpi",
		L"Plugins\\kbsasami\\x64\\kbsasami.kpi",
		L"x64\\Plugins\\kbsasami\\kbsasami.kpi",
		L"x64\\Plugins\\kbsasami\\x64\\kbsasami.kpi",
	};
	BOOL haveKpi = FALSE;
	for (int i = 0; i < (int)(sizeof(kKpi) / sizeof(kKpi[0])); ++i) {
		TCHAR p[MAX_PATH * 2] = {};
		_sntprintf_s(p, _TRUNCATE, L"%s%s", exeDir, kKpi[i]);
		if (KpiInstallFileExists(p)) {
			haveKpi = TRUE;
			break;
		}
	}
	if (!haveKpi)
		return FALSE;
	static const TCHAR* kDir[] = {
		L"Plugins\\kbsasami\\",
		L"Plugins\\kbsasami\\x64\\",
		L"x64\\Plugins\\kbsasami\\",
		L"x64\\Plugins\\kbsasami\\x64\\",
	};
	BOOL has32 = FALSE, has64 = FALSE;
	for (int i = 0; i < (int)(sizeof(kDir) / sizeof(kDir[0])); ++i) {
		TCHAR a[MAX_PATH * 2] = {};
		TCHAR b[MAX_PATH * 2] = {};
		_sntprintf_s(a, _TRUNCATE, L"%s%skbsasami_host32.exe", exeDir, kDir[i]);
		_sntprintf_s(b, _TRUNCATE, L"%s%skbsasami_host64.exe", exeDir, kDir[i]);
		if (KpiInstallFileExists(a)) has32 = TRUE;
		if (KpiInstallFileExists(b)) has64 = TRUE;
	}
	return (!has32 || !has64) ? TRUE : FALSE;
}

/* KPI がある kbsasami フォルダへ、欠けている host32/64 を隣フォルダから埋める。c86ctl は触らない */
static BOOL KpiInstallEnsureSasamiHosts(LPCTSTR exeDir)
{
	if (!exeDir || !exeDir[0])
		return FALSE;
	static const TCHAR* kDstRel[] = {
		L"Plugins\\kbsasami",
		L"Plugins\\kbsasami\\x64",
		L"x64\\Plugins\\kbsasami",
		L"x64\\Plugins\\kbsasami\\x64",
	};
	static const TCHAR* kHost[] = {
		L"kbsasami_host32.exe", L"kbsasami_host64.exe"
	};
	BOOL did = FALSE;
	for (int d = 0; d < (int)(sizeof(kDstRel) / sizeof(kDstRel[0])); ++d) {
		TCHAR destDir[MAX_PATH * 2] = {};
		_sntprintf_s(destDir, _TRUNCATE, L"%s%s", exeDir, kDstRel[d]);
		if (!KpiInstallDirHasKpi(destDir, L"kbsasami.kpi"))
			continue;
		for (int h = 0; h < (int)(sizeof(kHost) / sizeof(kHost[0])); ++h) {
			TCHAR dst[MAX_PATH * 2] = {};
			_sntprintf_s(dst, _TRUNCATE, L"%s\\%s", destDir, kHost[h]);
			if (KpiInstallFileExists(dst))
				continue;
			for (int s = 0; s < (int)(sizeof(kDstRel) / sizeof(kDstRel[0])); ++s) {
				TCHAR src[MAX_PATH * 2] = {};
				_sntprintf_s(src, _TRUNCATE, L"%s%s\\%s", exeDir, kDstRel[s], kHost[h]);
				if (!KpiInstallFileExists(src) || _tcsicmp(src, dst) == 0)
					continue;
				KpiInstallCopyIfMissing(src, dst);
				if (KpiInstallFileExists(dst)) {
					did = TRUE;
					break;
				}
			}
		}
	}
	return did;
}

/* 既にある rom/wav だけ揃える。ZIP から新規展開はしない */
static void KpiInstallEnsureRhythmAssets(LPCTSTR exeDir)
{
	if (!exeDir || !exeDir[0]) return;
	TCHAR fmpmd[MAX_PATH * 2] = {};
	TCHAR sasami[MAX_PATH * 2] = {};
	_sntprintf_s(fmpmd, _TRUNCATE, L"%sPlugins\\Kobarin\\fmpmd", exeDir);
	_sntprintf_s(sasami, _TRUNCATE, L"%sPlugins\\kbsasami", exeDir);
	if (!KpiInstallFileExists(fmpmd))
		return;
	CreateDirectory(fmpmd, NULL);
	{
		TCHAR rhy[MAX_PATH * 2] = {};
		_sntprintf_s(rhy, _TRUNCATE, L"%s\\Rhythm", fmpmd);
		CreateDirectory(rhy, NULL);
	}
	CreateDirectory(sasami, NULL);

	/* ルート ↔ Rhythm で足りない側へコピー */
	{
		TCHAR rom[MAX_PATH * 2] = {}, romR[MAX_PATH * 2] = {};
		_sntprintf_s(rom, _TRUNCATE, L"%s\\ym2608_adpcm_rom.bin", fmpmd);
		_sntprintf_s(romR, _TRUNCATE, L"%s\\Rhythm\\ym2608_adpcm_rom.bin", fmpmd);
		if (KpiInstallFileExists(rom) && !KpiInstallFileExists(romR))
			CopyFile(rom, romR, TRUE);
		else if (KpiInstallFileExists(romR) && !KpiInstallFileExists(rom))
			CopyFile(romR, rom, TRUE);
	}

	static const TCHAR* kNames[6] = { L"BD", L"SD", L"TOP", L"HH", L"TOM", L"RIM" };
	for (int i = 0; i < 6; i++) {
		TCHAR root[MAX_PATH * 2] = {}, rhy[MAX_PATH * 2] = {}, wav[MAX_PATH * 2] = {};
		TCHAR rimAlt[MAX_PATH * 2] = {};
		_sntprintf_s(root, _TRUNCATE, L"%s\\2608_%s.WAV", fmpmd, kNames[i]);
		_sntprintf_s(rhy, _TRUNCATE, L"%s\\Rhythm\\2608_%s.WAV", fmpmd, kNames[i]);
		_sntprintf_s(wav, _TRUNCATE, L"%s\\wav\\2608_%s.WAV", fmpmd, kNames[i]);
		if (i == 5)
			_sntprintf_s(rimAlt, _TRUNCATE, L"%s\\Rhythm\\2608_RiM.WAV", fmpmd);

		TCHAR src[MAX_PATH * 2] = {};
		if (KpiInstallFileExists(rhy)) _tcscpy_s(src, rhy);
		else if (KpiInstallFileExists(wav)) _tcscpy_s(src, wav);
		else if (KpiInstallFileExists(root)) _tcscpy_s(src, root);
		else if (i == 5 && KpiInstallFileExists(rimAlt)) _tcscpy_s(src, rimAlt);

		if (src[0]) {
			KpiInstallCopyIfMissing(src, rhy);
			KpiInstallCopyIfMissing(src, root);
			/* RiM → RIM 正規名も用意（探索名が RIM） */
			if (i == 5 && _tcsicmp(src, rhy) != 0)
				KpiInstallCopyIfMissing(src, rhy);
		}
	}

	/* SASAMI: Plugins\kbsasami にも欠落分だけ */
	{
		TCHAR romSrc[MAX_PATH * 2] = {}, romDst[MAX_PATH * 2] = {};
		_sntprintf_s(romSrc, _TRUNCATE, L"%s\\ym2608_adpcm_rom.bin", fmpmd);
		_sntprintf_s(romDst, _TRUNCATE, L"%s\\ym2608_adpcm_rom.bin", sasami);
		if (!KpiInstallFileExists(romSrc))
			_sntprintf_s(romSrc, _TRUNCATE, L"%s\\Rhythm\\ym2608_adpcm_rom.bin", fmpmd);
		KpiInstallCopyIfMissing(romSrc, romDst);

		TCHAR sasRhy[MAX_PATH * 2] = {};
		_sntprintf_s(sasRhy, _TRUNCATE, L"%s\\Rhythm", sasami);
		CreateDirectory(sasRhy, NULL);
		for (int i = 0; i < 6; i++) {
			TCHAR src[MAX_PATH * 2] = {}, dst[MAX_PATH * 2] = {}, dstR[MAX_PATH * 2] = {};
			_sntprintf_s(src, _TRUNCATE, L"%s\\Rhythm\\2608_%s.WAV", fmpmd, kNames[i]);
			if (!KpiInstallFileExists(src))
				_sntprintf_s(src, _TRUNCATE, L"%s\\2608_%s.WAV", fmpmd, kNames[i]);
			if (!KpiInstallFileExists(src) && i == 5)
				_sntprintf_s(src, _TRUNCATE, L"%s\\Rhythm\\2608_RiM.WAV", fmpmd);
			_sntprintf_s(dst, _TRUNCATE, L"%s\\2608_%s.WAV", sasami, kNames[i]);
			_sntprintf_s(dstR, _TRUNCATE, L"%s\\Rhythm\\2608_%s.WAV", sasami, kNames[i]);
			KpiInstallCopyIfMissing(src, dst);
			KpiInstallCopyIfMissing(src, dstR);
		}
	}
}

/* PE Machine（AMD64/I386）。失敗は 0 */
static WORD KpiInstallPeMachine(LPCTSTR path)
{
	if (!path || !path[0]) return 0;
	HANDLE h = CreateFile(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
		NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if (h == INVALID_HANDLE_VALUE) return 0;
	IMAGE_DOS_HEADER dos = {};
	DWORD rd = 0;
	WORD machine = 0;
	if (ReadFile(h, &dos, sizeof(dos), &rd, NULL) && rd == sizeof(dos)
		&& dos.e_magic == IMAGE_DOS_SIGNATURE && dos.e_lfanew > 0) {
		LARGE_INTEGER off;
		off.QuadPart = (LONGLONG)dos.e_lfanew;
		if (SetFilePointerEx(h, off, NULL, FILE_BEGIN)) {
			DWORD sig = 0;
			IMAGE_FILE_HEADER fh = {};
			if (ReadFile(h, &sig, sizeof(sig), &rd, NULL) && rd == sizeof(sig)
				&& sig == IMAGE_NT_SIGNATURE
				&& ReadFile(h, &fh, sizeof(fh), &rd, NULL) && rd == sizeof(fh))
				machine = fh.Machine;
		}
	}
	CloseHandle(h);
	return machine;
}

/* fmpmd 同梱 KPI の arch。kpi64 ホスト想定でデフォルト AMD64 */
static WORD KpiInstallWantedFmpmdMachine(LPCTSTR fmpmdDir)
{
	TCHAR pmd[MAX_PATH * 2] = {};
	TCHAR fmp[MAX_PATH * 2] = {};
	_sntprintf_s(pmd, _TRUNCATE, L"%s\\kbpmd.kpi", fmpmdDir);
	_sntprintf_s(fmp, _TRUNCATE, L"%s\\kbfmp.kpi", fmpmdDir);
	const WORD mPmd = KpiInstallPeMachine(pmd);
	const WORD mFmp = KpiInstallPeMachine(fmp);
	if (mPmd == IMAGE_FILE_MACHINE_AMD64 || mFmp == IMAGE_FILE_MACHINE_AMD64)
		return IMAGE_FILE_MACHINE_AMD64;
	if (mPmd == IMAGE_FILE_MACHINE_I386 || mFmp == IMAGE_FILE_MACHINE_I386)
		return IMAGE_FILE_MACHINE_I386;
	return IMAGE_FILE_MACHINE_AMD64;
}

static BOOL KpiInstallDllNeedsArchFix(LPCTSTR path, WORD want)
{
	if (GetFileAttributes(path) == INVALID_FILE_ATTRIBUTES)
		return TRUE;
	const WORD m = KpiInstallPeMachine(path);
	return (m == 0 || m != want) ? TRUE : FALSE;
}

/* PE をマップして export 名の有無だけ見る（x64 DLL を Win32 本体から LoadLibrary できない） */
static BOOL KpiInstallPeHasExportA(LPCTSTR path, const char* exportName)
{
	if (!path || !path[0] || !exportName || !exportName[0]) return FALSE;
	HANDLE h = CreateFile(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
		NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if (h == INVALID_HANDLE_VALUE) return FALSE;
	HANDLE map = CreateFileMapping(h, NULL, PAGE_READONLY, 0, 0, NULL);
	if (!map) { CloseHandle(h); return FALSE; }
	const BYTE* base = (const BYTE*)MapViewOfFile(map, FILE_MAP_READ, 0, 0, 0);
	BOOL found = FALSE;
	if (base) {
		const IMAGE_DOS_HEADER* dos = (const IMAGE_DOS_HEADER*)base;
		if (dos->e_magic == IMAGE_DOS_SIGNATURE && dos->e_lfanew > 0) {
			const BYTE* ntBase = base + dos->e_lfanew;
			const DWORD sig = *(const DWORD*)ntBase;
			if (sig == IMAGE_NT_SIGNATURE) {
				const IMAGE_FILE_HEADER* fh = (const IMAGE_FILE_HEADER*)(ntBase + 4);
				const WORD optMagic = *(const WORD*)(ntBase + 4 + sizeof(IMAGE_FILE_HEADER));
				DWORD expRva = 0;
				const IMAGE_SECTION_HEADER* sec = NULL;
				UINT nsec = fh->NumberOfSections;
				if (optMagic == IMAGE_NT_OPTIONAL_HDR64_MAGIC) {
					const IMAGE_NT_HEADERS64* n64 = (const IMAGE_NT_HEADERS64*)ntBase;
					if (n64->OptionalHeader.NumberOfRvaAndSizes > IMAGE_DIRECTORY_ENTRY_EXPORT)
						expRva = n64->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT].VirtualAddress;
					sec = (const IMAGE_SECTION_HEADER*)((const BYTE*)&n64->OptionalHeader
						+ n64->FileHeader.SizeOfOptionalHeader);
				} else if (optMagic == IMAGE_NT_OPTIONAL_HDR32_MAGIC) {
					const IMAGE_NT_HEADERS32* n32 = (const IMAGE_NT_HEADERS32*)ntBase;
					if (n32->OptionalHeader.NumberOfRvaAndSizes > IMAGE_DIRECTORY_ENTRY_EXPORT)
						expRva = n32->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT].VirtualAddress;
					sec = (const IMAGE_SECTION_HEADER*)((const BYTE*)&n32->OptionalHeader
						+ n32->FileHeader.SizeOfOptionalHeader);
				}
				auto rvaToPtr = [&](DWORD rva) -> const BYTE* {
					if (!sec) return NULL;
					for (UINT i = 0; i < nsec; i++) {
						if (rva >= sec[i].VirtualAddress
							&& rva < sec[i].VirtualAddress + sec[i].SizeOfRawData)
							return base + sec[i].PointerToRawData + (rva - sec[i].VirtualAddress);
					}
					return NULL;
				};
				if (expRva) {
					const IMAGE_EXPORT_DIRECTORY* exp =
						(const IMAGE_EXPORT_DIRECTORY*)rvaToPtr(expRva);
					if (exp && exp->NumberOfNames && exp->AddressOfNames) {
						const DWORD* names = (const DWORD*)rvaToPtr(exp->AddressOfNames);
						if (names) {
							for (DWORD i = 0; i < exp->NumberOfNames; i++) {
								const char* nm = (const char*)rvaToPtr(names[i]);
								if (nm && strcmp(nm, exportName) == 0) {
									found = TRUE;
									break;
								}
							}
						}
					}
				}
			}
		}
		UnmapViewOfFile(base);
	}
	CloseHandle(map);
	CloseHandle(h);
	return found;
}

static BOOL KpiInstallPmdWinNeedsReplace(LPCTSTR path, WORD want)
{
	if (KpiInstallDllNeedsArchFix(path, want))
		return TRUE;
	/* 公式 c60 はアーキ正しくても FMモニタ用 export が無い */
	return KpiInstallPeHasExportA(path, "pmdwin_fmmon_snapshot") ? FALSE : TRUE;
}

/* ZIP を temp に展開し、relSrc を destFile へ（上書き） */
static BOOL KpiInstallZipCopyOne(LPCTSTR zipUrl, LPCTSTR workDir, LPCTSTR relSrc, LPCTSTR destFile)
{
	if (!zipUrl || !workDir || !relSrc || !destFile) return FALSE;
	TCHAR zipPath[MAX_PATH * 2] = {};
	_sntprintf_s(zipPath, _TRUNCATE, L"%s\\_dl.zip", workDir);
	DeleteFile(zipPath);
	if (!KpiInstallHttpDownloadFile(zipUrl, zipPath))
		return FALSE;
	UpdateBusyShowExtract(KpiInstallUrlLeaf(zipUrl));
	TCHAR extractDir[MAX_PATH * 2] = {};
	_sntprintf_s(extractDir, _TRUNCATE, L"%s\\_ex", workDir);
	/* 展開先を空に近い状態へ */
	{
		TCHAR pat[MAX_PATH * 2] = {};
		_sntprintf_s(pat, _TRUNCATE, L"%s\\*", extractDir);
		WIN32_FIND_DATA fd = {};
		HANDLE hf = FindFirstFile(pat, &fd);
		if (hf != INVALID_HANDLE_VALUE) {
			do {
				if (fd.cFileName[0] == L'.') continue;
				TCHAR full[MAX_PATH * 2] = {};
				_sntprintf_s(full, _TRUNCATE, L"%s\\%s", extractDir, fd.cFileName);
				if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
					/* 浅い削除で足りない場合は Extract が上書きする */
				} else {
					DeleteFile(full);
				}
			} while (FindNextFile(hf, &fd));
			FindClose(hf);
		}
	}
	CreateDirectory(extractDir, NULL);
	CString err;
	const BOOL okEx = KpiInstallExtractZip(zipPath, extractDir, err, FALSE);
	DeleteFile(zipPath);
	if (!okEx) return FALSE;
	TCHAR src[MAX_PATH * 2] = {};
	_sntprintf_s(src, _TRUNCATE, L"%s\\%s", extractDir, relSrc);
	if (GetFileAttributes(src) == INVALID_FILE_ATTRIBUTES)
		return FALSE;
	{
		const int slash = (int)_tcslen(destFile);
		for (int i = slash - 1; i > 0; --i) {
			if (destFile[i] == L'\\' || destFile[i] == L'/') {
				TCHAR dir[MAX_PATH * 2] = {};
				_tcsncpy_s(dir, destFile, i);
				KpiInstallMkDirDeep(dir);
				break;
			}
		}
	}
	return CopyFile(src, destFile, FALSE) ? TRUE : FALSE;
}

static BOOL KpiInstallFetchOfficialFmpmdDlls(LPCTSTR fmpmdDir, WORD want)
{
	if (!fmpmdDir || !fmpmdDir[0] || want == 0) return FALSE;
	TCHAR tmp[MAX_PATH] = {};
	GetTempPath(MAX_PATH, tmp);
	TCHAR work[MAX_PATH * 2] = {};
	_sntprintf_s(work, _TRUNCATE, L"%sogg_fmpmd_dllfix", tmp);
	CreateDirectory(work, NULL);

	const BOOL want64 = (want == IMAGE_FILE_MACHINE_AMD64);
	TCHAR destPmd[MAX_PATH * 2] = {};
	TCHAR destWin[MAX_PATH * 2] = {};
	TCHAR destPdz[MAX_PATH * 2] = {};
	_sntprintf_s(destPmd, _TRUNCATE, L"%s\\PMDWin.dll", fmpmdDir);
	_sntprintf_s(destWin, _TRUNCATE, L"%s\\WinFMP.dll", fmpmdDir);
	_sntprintf_s(destPdz, _TRUNCATE, L"%s\\PDZFZ8XWin.dll", fmpmdDir);

	BOOL any = FALSE;
	/* PMDWin: arch 不一致、または fmmon export 無し（c60 公式など）→ Plugins.zip から */
	if (KpiInstallPmdWinNeedsReplace(destPmd, want)) {
		time_t ignored = 0;
		LPCTSTR pluginsUrl = KpiInstallPluginsArchiveUrl(&ignored);
		if (pluginsUrl) {
			TCHAR zipPath[MAX_PATH * 2] = {};
			const TCHAR* ext = KpiArchiveExt(pluginsUrl);
			_sntprintf_s(zipPath, _TRUNCATE, L"%s\\_plugins%s", work, ext);
			if (KpiInstallHttpDownloadFile(pluginsUrl, zipPath)) {
				UpdateBusyShowExtract(KpiInstallUrlLeaf(pluginsUrl));
				TCHAR exDir[MAX_PATH * 2] = {};
				_sntprintf_s(exDir, _TRUNCATE, L"%s\\_plex", work);
				CreateDirectory(exDir, NULL);
				CString err;
				if (KpiInstallExtractZip(zipPath, exDir, err, FALSE)) {
					TCHAR src[MAX_PATH * 2] = {};
					if (want64)
						_sntprintf_s(src, _TRUNCATE, L"%s\\Plugins\\Kobarin\\fmpmd\\PMDWin.dll", exDir);
					else
						_sntprintf_s(src, _TRUNCATE, L"%s\\Plugins\\Kobarin\\fmpmd\\PMDWinx86\\PMDWin.dll", exDir);
					if (KpiInstallFileExists(src) && CopyFile(src, destPmd, FALSE))
						any = TRUE;
				}
				DeleteFile(zipPath);
			}
		}
	}
	if (KpiInstallDllNeedsArchFix(destWin, want)) {
		const TCHAR* rel = want64 ? L"WinFMP052\\x64\\WinFMP.dll" : L"WinFMP052\\x86\\WinFMP.dll";
		if (KpiInstallZipCopyOne(C60_WINFMP_ZIP_URL, work, rel, destWin))
			any = TRUE;
	}
	if (KpiInstallDllNeedsArchFix(destPdz, want)) {
		const TCHAR* rel = want64 ? L"Release\\x64\\PDZFZ8XWin.dll" : L"Release\\x86\\PDZFZ8XWin.dll";
		if (KpiInstallZipCopyOne(AOSOFT_PDZF_ZIP_URL, work, rel, destPdz))
			any = TRUE;
	}
	return any;
}

static void KpiInstallDisableLegacyFmpmd(LPCTSTR fmpmdDir)
{
	if (!fmpmdDir || !fmpmdDir[0]) return;
	TCHAR src[MAX_PATH * 2] = {};
	TCHAR dst[MAX_PATH * 2] = {};
	_sntprintf_s(src, _TRUNCATE, L"%s\\fmpmd.kpi", fmpmdDir);
	if (GetFileAttributes(src) == INVALID_FILE_ATTRIBUTES)
		return;
	_sntprintf_s(dst, _TRUNCATE, L"%s\\fmpmd.kpi.ogg_unused", fmpmdDir);
	DeleteFile(dst);
	MoveFile(src, dst);
}

static int KpiInstallPathIsUnder(LPCTSTR path, LPCTSTR dir)
{
	if (!path || !dir || !path[0] || !dir[0]) return 0;
	const size_t n = _tcslen(dir);
	if (_tcsnicmp(path, dir, n) != 0) return 0;
	return (path[n] == 0 || path[n] == L'\\' || path[n] == L'/') ? 1 : 0;
}

static void KpiInstallPropagateOne(LPCTSTR srcFile, LPCTSTR dstFile)
{
	if (!srcFile || !dstFile || !srcFile[0] || !dstFile[0]) return;
	if (_tcsicmp(srcFile, dstFile) == 0) return;
	if (GetFileAttributes(srcFile) == INVALID_FILE_ATTRIBUTES) return;
	CopyFile(srcFile, dstFile, FALSE);
}

static void KpiInstallPropagateFmpmdRecurse(LPCTSTR dir, LPCTSTR srcDir,
	LPCTSTR srcFmp, LPCTSTR srcPmd, LPCTSTR srcDll, LPCTSTR srcWinFmp, LPCTSTR srcPdz)
{
	TCHAR pattern[MAX_PATH * 2] = {};
	_sntprintf_s(pattern, _TRUNCATE, L"%s\\*", dir);
	WIN32_FIND_DATA fd = {};
	HANDLE h = FindFirstFile(pattern, &fd);
	if (h == INVALID_HANDLE_VALUE) return;
	do {
		if (fd.cFileName[0] == L'.' && (fd.cFileName[1] == 0
			|| (fd.cFileName[1] == L'.' && fd.cFileName[2] == 0)))
			continue;
		TCHAR full[MAX_PATH * 2] = {};
		_sntprintf_s(full, _TRUNCATE, L"%s\\%s", dir, fd.cFileName);
		if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
			KpiInstallPropagateFmpmdRecurse(full, srcDir, srcFmp, srcPmd, srcDll, srcWinFmp, srcPdz);
			continue;
		}
		if (_tcsicmp(fd.cFileName, L"fmpmd.kpi") == 0) {
			TCHAR unused[MAX_PATH * 2] = {};
			_sntprintf_s(unused, _TRUNCATE, L"%s.ogg_unused", full);
			DeleteFile(unused);
			MoveFile(full, unused);
			continue;
		}
		if (KpiInstallPathIsUnder(full, srcDir))
			continue;
		if (_tcsicmp(fd.cFileName, L"kbfmp.kpi") == 0)
			KpiInstallPropagateOne(srcFmp, full);
		else if (_tcsicmp(fd.cFileName, L"kbpmd.kpi") == 0)
			KpiInstallPropagateOne(srcPmd, full);
		else if (_tcsicmp(fd.cFileName, L"PMDWin.dll") == 0)
			KpiInstallPropagateOne(srcDll, full);
		else if (_tcsicmp(fd.cFileName, L"WinFMP.dll") == 0 && srcWinFmp && srcWinFmp[0])
			KpiInstallPropagateOne(srcWinFmp, full);
		else if (_tcsicmp(fd.cFileName, L"PDZFZ8XWin.dll") == 0 && srcPdz && srcPdz[0])
			KpiInstallPropagateOne(srcPdz, full);
	} while (FindNextFile(h, &fd));
	FindClose(h);
}

/* Plugins.zip 展開後: 必要 arch の DLL を正規位置へ寄せる */
static void KpiInstallNormalizeFmpmdDllLayout(LPCTSTR fmpmdDir, WORD want)
{
	if (!fmpmdDir || !fmpmdDir[0] || want == 0) return;
	TCHAR rootPmd[MAX_PATH * 2] = {}, rootWin[MAX_PATH * 2] = {};
	TCHAR x86Pmd[MAX_PATH * 2] = {}, x86Win[MAX_PATH * 2] = {};
	_sntprintf_s(rootPmd, _TRUNCATE, L"%s\\PMDWin.dll", fmpmdDir);
	_sntprintf_s(rootWin, _TRUNCATE, L"%s\\WinFMP.dll", fmpmdDir);
	_sntprintf_s(x86Pmd, _TRUNCATE, L"%s\\PMDWinx86\\PMDWin.dll", fmpmdDir);
	_sntprintf_s(x86Win, _TRUNCATE, L"%s\\WinFMPx86\\WinFMP.dll", fmpmdDir);
	if (want == IMAGE_FILE_MACHINE_I386) {
		if (GetFileAttributes(x86Pmd) != INVALID_FILE_ATTRIBUTES)
			CopyFile(x86Pmd, rootPmd, FALSE);
		if (GetFileAttributes(x86Win) != INVALID_FILE_ATTRIBUTES)
			CopyFile(x86Win, rootWin, FALSE);
	}
}

static void KpiInstallFinalizeFmpmdLayout(LPCTSTR exeDir)
{
	if (!exeDir || !exeDir[0]) return;
	KpiInstallEnsureFmpmdDirs(exeDir);
	TCHAR fmpmdDir[MAX_PATH * 2] = {};
	TCHAR pluginsDir[MAX_PATH * 2] = {};
	TCHAR srcFmp[MAX_PATH * 2] = {};
	TCHAR srcPmd[MAX_PATH * 2] = {};
	TCHAR srcDll[MAX_PATH * 2] = {};
	TCHAR srcWin[MAX_PATH * 2] = {};
	TCHAR srcPdz[MAX_PATH * 2] = {};
	_sntprintf_s(fmpmdDir, _TRUNCATE, L"%sPlugins\\Kobarin\\fmpmd", exeDir);
	_sntprintf_s(pluginsDir, _TRUNCATE, L"%sPlugins", exeDir);
	_sntprintf_s(srcFmp, _TRUNCATE, L"%s\\kbfmp.kpi", fmpmdDir);
	_sntprintf_s(srcPmd, _TRUNCATE, L"%s\\kbpmd.kpi", fmpmdDir);
	_sntprintf_s(srcDll, _TRUNCATE, L"%s\\PMDWin.dll", fmpmdDir);
	_sntprintf_s(srcWin, _TRUNCATE, L"%s\\WinFMP.dll", fmpmdDir);
	_sntprintf_s(srcPdz, _TRUNCATE, L"%s\\PDZFZ8XWin.dll", fmpmdDir);
	KpiInstallDisableLegacyFmpmd(fmpmdDir);
	KpiInstallEnsureRhythmAssets(exeDir);
	if (GetFileAttributes(srcFmp) == INVALID_FILE_ATTRIBUTES
		&& GetFileAttributes(srcPmd) == INVALID_FILE_ATTRIBUTES)
		return;
	if (GetFileAttributes(pluginsDir) != INVALID_FILE_ATTRIBUTES) {
		const TCHAR* winSrc = (GetFileAttributes(srcWin) != INVALID_FILE_ATTRIBUTES) ? srcWin : NULL;
		const TCHAR* pdzSrc = (GetFileAttributes(srcPdz) != INVALID_FILE_ATTRIBUTES) ? srcPdz : NULL;
		KpiInstallPropagateFmpmdRecurse(pluginsDir, fmpmdDir, srcFmp, srcPmd, srcDll, winSrc, pdzSrc);
	}
}

BOOL KpiInstall_SilentUpdateFmpmd(LPCTSTR exeDir)
{
	if (!exeDir || !exeDir[0])
		return FALSE;

	DWORD netFlags = 0;
	const BOOL online = InternetGetConnectedState(&netFlags, 0) ? TRUE : FALSE;

	/* Plugins.zip はフォルダ作成前に判定（空 Plugins を先に作らない） */
	BOOL did = FALSE;
	if (online)
		did = KpiInstallSilentMaybeFetchPluginsZip(exeDir);

	TCHAR fmpmdDir[MAX_PATH * 2] = {};
	_sntprintf_s(fmpmdDir, _TRUNCATE, L"%sPlugins\\Kobarin\\fmpmd", exeDir);
	TCHAR kbfmp[MAX_PATH * 2] = {};
	TCHAR kbpmd[MAX_PATH * 2] = {};
	_sntprintf_s(kbfmp, _TRUNCATE, L"%s\\kbfmp.kpi", fmpmdDir);
	_sntprintf_s(kbpmd, _TRUNCATE, L"%s\\kbpmd.kpi", fmpmdDir);
	if (!KpiInstallFileExists(kbfmp) && !KpiInstallFileExists(kbpmd))
		return did;

	KpiInstallEnsureFmpmdDirs(exeDir);
	TCHAR localPmdDll[MAX_PATH * 2] = {};
	TCHAR localWinDll[MAX_PATH * 2] = {};
	TCHAR localPdzDll[MAX_PATH * 2] = {};
	_sntprintf_s(localPmdDll, _TRUNCATE, L"%s\\PMDWin.dll", fmpmdDir);
	_sntprintf_s(localWinDll, _TRUNCATE, L"%s\\WinFMP.dll", fmpmdDir);
	_sntprintf_s(localPdzDll, _TRUNCATE, L"%s\\PDZFZ8XWin.dll", fmpmdDir);

	const WORD want = KpiInstallWantedFmpmdMachine(fmpmdDir);
	if (online) {
		const BOOL dllBad =
			KpiInstallPmdWinNeedsReplace(localPmdDll, want)
			|| KpiInstallDllNeedsArchFix(localWinDll, want)
			|| KpiInstallDllNeedsArchFix(localPdzDll, want);
		/* arch 不一致は公式 ZIP（Plugins.zip 外）から補正 */
		if (dllBad) {
			if (KpiInstallFetchOfficialFmpmdDlls(fmpmdDir, want))
				did = TRUE;
		}
		if (did) {
			KpiInstallNormalizeFmpmdDllLayout(fmpmdDir, want);
			if (KpiInstallPmdWinNeedsReplace(localPmdDll, want)
				|| KpiInstallDllNeedsArchFix(localWinDll, want)
				|| KpiInstallDllNeedsArchFix(localPdzDll, want)) {
				KpiInstallFetchOfficialFmpmdDlls(fmpmdDir, want);
			}
		}
	}

	KpiInstallFinalizeFmpmdLayout(exeDir);
	return did;
}

/* dump 改造のしるし。SilentUpdate が新しいストックで上書きした先を bundle で戻すため */
static BOOL KpiInstallLooksLikeDump(LPCTSTR path)
{
	if (!path || !path[0]) return FALSE;
	HANDLE h = CreateFile(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
		NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if (h == INVALID_HANDLE_VALUE) return FALSE;
	LARGE_INTEGER sz = {};
	if (!GetFileSizeEx(h, &sz) || sz.QuadPart <= 0 || sz.QuadPart > (LONGLONG)(64 * 1024 * 1024)) {
		CloseHandle(h);
		return FALSE;
	}
	HANDLE map = CreateFileMapping(h, NULL, PAGE_READONLY, 0, 0, NULL);
	if (!map) { CloseHandle(h); return FALSE; }
	const BYTE* base = (const BYTE*)MapViewOfFile(map, FILE_MAP_READ, 0, 0, 0);
	BOOL hit = FALSE;
	if (base) {
		const size_t n = (size_t)sz.QuadPart;
		static const BYTE kLive[] = { 'f',0,'m',0,'m',0,'o',0,'n',0,'_',0,'l',0,'i',0,'v',0,'e',0 };
		static const char kFm[] = "ogg.FMmon";
		static const char kMid[] = "ogg.MIDmon";
		for (size_t i = 0; i + sizeof(kLive) <= n; i++) {
			if (memcmp(base + i, kLive, sizeof(kLive)) == 0) { hit = TRUE; break; }
		}
		if (!hit) {
			for (size_t i = 0; i + sizeof(kFm) - 1 <= n; i++) {
				if (memcmp(base + i, kFm, sizeof(kFm) - 1) == 0) { hit = TRUE; break; }
			}
		}
		if (!hit) {
			for (size_t i = 0; i + sizeof(kMid) - 1 <= n; i++) {
				if (memcmp(base + i, kMid, sizeof(kMid) - 1) == 0) { hit = TRUE; break; }
			}
		}
		UnmapViewOfFile(base);
	}
	CloseHandle(map);
	CloseHandle(h);
	return hit;
}

/* バンドル → 既存 Plugins / x64\Plugins のみ更新（無いものは触らない）。供給はアーキ別。 */
BOOL KpiInstall_SilentUpdateFmMonKpis(LPCTSTR exeDir)
{
	if (!exeDir || !exeDir[0])
		return FALSE;

	/* gateRel: 非 NULL なら「同ツリー上のゲートファイルがあるときだけ」更新
	   （付属 DLL/BIN 用。ゲート自体が無くても dst があれば従来どおり更新） */
	struct Entry {
		const TCHAR* relDst;     /* under <root>\ */
		const TCHAR* bundleName; /* under Plugins\.ogg_kpi_fmmon\ */
		const TCHAR* gateRel;    /* under <root>\ ; optional */
	};
	static const Entry kTab[] = {
		/* --- FM/MIDI モニタ既存 --- */
		{ L"kbsasami\\kbsasami.kpi", L"kbsasami.kpi", NULL },
		{ L"kbsasami\\programs.txt", L"programs.txt", L"kbsasami\\kbsasami.kpi" },
		{ L"kbsasami\\gs.wopn", L"gs.wopn", L"kbsasami\\kbsasami.kpi" },
		{ L"kbsasami\\xg.wopn", L"xg.wopn", L"kbsasami\\kbsasami.kpi" },
		{ L"kbsasami\\x64\\kbsasami.kpi", L"kbsasami.kpi", NULL },
		{ L"kbsasami\\x64\\programs.txt", L"programs.txt", L"kbsasami\\x64\\kbsasami.kpi" },
		{ L"kbsasami\\x64\\gs.wopn", L"gs.wopn", L"kbsasami\\x64\\kbsasami.kpi" },
		{ L"kbsasami\\x64\\xg.wopn", L"xg.wopn", L"kbsasami\\x64\\kbsasami.kpi" },
		{ L"Kobarin\\kbfmmidi\\kbfmmidi.kpi", L"kbfmmidi.kpi", NULL },
		{ L"Kobarin\\kbfmmidi\\programs.txt", L"programs.txt", L"Kobarin\\kbfmmidi\\kbfmmidi.kpi" },
		{ L"Kobarin\\kbfmmidi\\gs.wopn", L"gs.wopn", L"Kobarin\\kbfmmidi\\kbfmmidi.kpi" },
		{ L"Kobarin\\kbfmmidi\\xg.wopn", L"xg.wopn", L"Kobarin\\kbfmmidi\\kbfmmidi.kpi" },
		{ L"Kobarin\\fmpmd\\kbfmp.kpi", L"kbfmp.kpi", NULL },
		{ L"Kobarin\\fmpmd\\kbpmd.kpi", L"kbpmd.kpi", NULL },
		{ L"Kobarin\\fmpmd\\PMDWin.dll", L"PMDWin.dll", L"Kobarin\\fmpmd\\kbpmd.kpi" },
		{ L"Kobarin\\kbvgm\\kbvgm.kpi", L"kbvgm.kpi", NULL },
		{ L"kbvgm.kpi", L"kbvgm.kpi", NULL },
		{ L"Mamiya\\kbs98\\kbs98.kpi", L"kbs98.kpi", NULL },
		{ L"OK\\kbmsxplug\\kbmsxplug.kpi", L"kbmsxplug.kpi", NULL },
		/* MSXplug 付属ドライバ（DLLではないが FMPAC/OPX/MBM 再生に必要） */
		{ L"OK\\kbmsxplug\\FMPAC.ROM", L"FMPAC.ROM", L"OK\\kbmsxplug\\kbmsxplug.kpi" },
		{ L"OK\\kbmsxplug\\MPK.BIN", L"MPK.BIN", L"OK\\kbmsxplug\\kbmsxplug.kpi" },
		{ L"OK\\kbmsxplug\\MPK103.BIN", L"MPK103.BIN", L"OK\\kbmsxplug\\kbmsxplug.kpi" },
		{ L"OK\\kbmsxplug\\OPX4KSS.BIN", L"OPX4KSS.BIN", L"OK\\kbmsxplug\\kbmsxplug.kpi" },
		{ L"OK\\kbmsxplug\\MBR143.001", L"MBR143.001", L"OK\\kbmsxplug\\kbmsxplug.kpi" },
		{ L"OK\\kbmsxplug\\MBR143.000", L"MBR143.000", L"OK\\kbmsxplug\\kbmsxplug.kpi" },
		{ L"OK\\kbmsxplug\\MBR143.BAS", L"MBR143.BAS", L"OK\\kbmsxplug\\kbmsxplug.kpi" },
		{ L"z_5_Plugins\\OK\\kbmsxplug\\FMPAC.ROM", L"FMPAC.ROM", L"z_5_Plugins\\OK\\kbmsxplug\\kbmsxplug.kpi" },
		{ L"z_5_Plugins\\OK\\kbmsxplug\\MPK.BIN", L"MPK.BIN", L"z_5_Plugins\\OK\\kbmsxplug\\kbmsxplug.kpi" },
		{ L"z_5_Plugins\\OK\\kbmsxplug\\MPK103.BIN", L"MPK103.BIN", L"z_5_Plugins\\OK\\kbmsxplug\\kbmsxplug.kpi" },
		{ L"z_5_Plugins\\OK\\kbmsxplug\\OPX4KSS.BIN", L"OPX4KSS.BIN", L"z_5_Plugins\\OK\\kbmsxplug\\kbmsxplug.kpi" },
		{ L"z_5_Plugins\\OK\\kbmsxplug\\MBR143.001", L"MBR143.001", L"z_5_Plugins\\OK\\kbmsxplug\\kbmsxplug.kpi" },
		{ L"OK\\kbemidi\\kbemidi.kpi", L"kbemidi.kpi", NULL },
		{ L"Kobarin\\kbemidi\\kbemidi.kpi", L"kbemidi.kpi", NULL },
		{ L"Kobarin\\kbgme\\kbgme.kpi", L"kbgme.kpi", NULL },
		{ L"Kobarin\\kbgme\\kbzlib.dll", L"kbzlib.dll", L"Kobarin\\kbgme\\kbgme.kpi" },
		/* --- keys-only / チップ拡張（引用リスト） --- */
		{ L"Mamiya\\kbmdx\\kbmdx.kpi", L"kbmdx.kpi", NULL },
		{ L"Kobarin\\kbfmoplmidi\\kbfmoplmidi.kpi", L"kbfmoplmidi.kpi", NULL },
		{ L"Kobarin\\kbsc68\\kbsc68.kpi", L"kbsc68.kpi", NULL },
		/* --- dump 系: NSF → SPC → PSF / PSF2 --- */
		{ L"Kobarin\\kbnsfplug\\kbnsfplug.kpi", L"kbnsfplug.kpi", NULL },
		{ L"Kobarin\\kbsnesapu\\kbsnesapu.kpi", L"kbsnesapu.kpi", NULL },
		{ L"Kobarin\\kbsnesapu\\snesapu.dll", L"snesapu.dll", L"Kobarin\\kbsnesapu\\kbsnesapu.kpi" },
		/* PSF 系は Kobarin 内のみ更新（Plugins\kbpsf / kbpsf2 は触らない） */
		{ L"Kobarin\\kbpsf\\kbpsf.kpi", L"kbpsf.kpi", NULL },
		{ L"Kobarin\\kbpsf\\viopsf.bin", L"viopsf.bin", L"Kobarin\\kbpsf\\kbpsf.kpi" },
		{ L"Kobarin\\kbpsf\\kbzlib.dll", L"kbzlib.dll", L"Kobarin\\kbpsf\\kbpsf.kpi" },
		{ L"Kobarin\\kbpsf\\spuPeopsSound.dll", L"spuPeopsSound.dll", L"Kobarin\\kbpsf\\kbpsf.kpi" },
		{ L"Kobarin\\kbpsf\\spumednafen.dll", L"spumednafen.dll", L"Kobarin\\kbpsf\\kbpsf.kpi" },
		{ L"Kobarin\\kbpsf\\spumame.dll", L"spumame.dll", L"Kobarin\\kbpsf\\kbpsf.kpi" },
		{ L"Kobarin\\kbpsf2\\kbpsf2.kpi", L"kbpsf2.kpi", NULL },
		{ L"Kobarin\\kbpsf2\\viopsf2.bin", L"viopsf2.bin", L"Kobarin\\kbpsf2\\kbpsf2.kpi" },
		{ L"Kobarin\\kbpsf2\\kbzlib.dll", L"kbzlib.dll", L"Kobarin\\kbpsf2\\kbpsf2.kpi" },
		/* --- MIDI っぽく出せる / pitch+KON（対応中の枠） --- */
		{ L"Kobarin\\kbxsf\\kbncsf\\kbncsf.kpi", L"kbncsf.kpi", NULL },
		{ L"Kobarin\\kbum\\kbum.kpi", L"kbum.kpi", NULL },
		{ L"Kobarin\\kbmod\\kbmod.kpi", L"kbmod.kpi", NULL },
		{ L"Kobarin\\kbpxtone\\kbpxtone.kpi", L"kbpxtone.kpi", NULL },
		{ L"Kobarin\\kbxsf\\kb2sf\\kb2sf.kpi", L"kb2sf.kpi", NULL },
		{ L"Kobarin\\kbxsf\\kb2sf\\vio2sf.bin", L"vio2sf.bin", L"Kobarin\\kbxsf\\kb2sf\\kb2sf.kpi" },
		{ L"Kobarin\\kbxsf\\kb2sf\\kbzlib.dll", L"kbzlib.dll", L"Kobarin\\kbxsf\\kb2sf\\kb2sf.kpi" },
		{ L"kbvio2sf.kpi", L"kbvio2sf.kpi", NULL },
		{ L"Kobarin\\kbvio2sf\\kbvio2sf.kpi", L"kbvio2sf.kpi", NULL },
		{ L"Kobarin\\kbqsf\\kbqsf.kpi", L"kbqsf.kpi", NULL },
		{ L"Kobarin\\kbxsf\\kbusf\\kbusf.kpi", L"kbusf.kpi", NULL },
		{ L"kbvag\\kbvag.kpi", L"kbvag.kpi", NULL },
		{ L"Kobarin\\kbssf\\kbssf.kpi", L"kbssf.kpi", NULL },
		{ L"Kobarin\\kbdsf\\kbdsf.kpi", L"kbdsf.kpi", NULL },
		{ L"Mamiya\\kbsid\\kbsid.kpi", L"kbsid.kpi", NULL },
		{ L"Kobarin\\kbxsf\\kbgsf\\kbgsf.kpi", L"kbgsf.kpi", NULL },
		{ L"Kobarin\\kbxsf\\kbgsf\\viogsf.bin", L"viogsf.bin", L"Kobarin\\kbxsf\\kbgsf\\kbgsf.kpi" },
		{ L"Kobarin\\kbsap\\kbsap.kpi", L"kbsap.kpi", NULL },
		{ L"Kobarin\\kbwsr\\kbwsr.kpi", L"kbwsr.kpi", NULL },
		{ L"Kobarin\\kbwsr\\wsr_player_in_wsr.dll", L"wsr_player_in_wsr.dll", L"Kobarin\\kbwsr\\kbwsr.kpi" },
		{ L"Kobarin\\kbwsr\\wsr_player_mednafen.dll", L"wsr_player_mednafen.dll", L"Kobarin\\kbwsr\\kbwsr.kpi" },
		{ L"Kobarin\\kbwsr\\wsr_player_oswan.dll", L"wsr_player_oswan.dll", L"Kobarin\\kbwsr\\kbwsr.kpi" },
		{ L"Kobarin\\kbxsf\\kbqsf\\kbqsf.kpi", L"kbqsf.kpi", NULL },
		{ L"Kobarin\\kbxsf\\kbqsf\\aoqsf.bin", L"aoqsf.bin", L"Kobarin\\kbxsf\\kbqsf\\kbqsf.kpi" },
		{ L"Kobarin\\kbxsf\\kbssf\\kbssf.kpi", L"kbssf.kpi", NULL },
		{ L"Kobarin\\kbxsf\\kbssf\\aossf.bin", L"aossf.bin", L"Kobarin\\kbxsf\\kbssf\\kbssf.kpi" },
		{ L"Kobarin\\kbxsf\\kbdsf\\kbdsf.kpi", L"kbdsf.kpi", NULL },
		{ L"Kobarin\\kbxsf\\kbdsf\\aodsf.bin", L"aodsf.bin", L"Kobarin\\kbxsf\\kbdsf\\kbdsf.kpi" },
		{ L"Kobarin\\kbxsf\\kbsnsf\\kbsnsf.kpi", L"kbsnsf.kpi", NULL },
		{ L"Kobarin\\kbxsf\\kbsnsf\\snsf9x.bin", L"snsf9x.bin", L"Kobarin\\kbxsf\\kbsnsf\\kbsnsf.kpi" },
		{ L"Kobarin\\kbspu\\kbspu.kpi", L"kbspu.kpi", NULL },
		{ L"Kobarin\\kbspu\\kbzlib.dll", L"kbzlib.dll", L"Kobarin\\kbspu\\kbspu.kpi" },
		{ L"Kobarin\\kbspu\\spuPeopsSound.dll", L"spuPeopsSound.dll", L"Kobarin\\kbspu\\kbspu.kpi" },
		{ L"Kobarin\\kbbassmidi\\kbbassmidi.kpi", L"kbbassmidi.kpi", NULL },
		{ L"Kobarin\\kbvsti\\kbvsti_x64.kpi", L"kbvsti_x64.kpi", NULL },
		{ L"Mamiya\\kbnezplug\\kbnezplug.kpi", L"kbnezplug.kpi", NULL },
		{ L"Mamiya\\kbgym\\kbgym.kpi", L"kbgym.kpi", NULL },
		{ L"OK\\kbgym\\kbgym.kpi", L"kbgym.kpi", NULL },
		/* z_5 退避先 */
		{ L"z_5_Plugins\\kbsasami\\kbsasami.kpi", L"kbsasami.kpi", NULL },
		{ L"z_5_Plugins\\kbsasami\\programs.txt", L"programs.txt", L"z_5_Plugins\\kbsasami\\kbsasami.kpi" },
		{ L"z_5_Plugins\\kbsasami\\gs.wopn", L"gs.wopn", L"z_5_Plugins\\kbsasami\\kbsasami.kpi" },
		{ L"z_5_Plugins\\kbsasami\\xg.wopn", L"xg.wopn", L"z_5_Plugins\\kbsasami\\kbsasami.kpi" },
		{ L"z_5_Plugins\\Kobarin\\kbfmmidi\\kbfmmidi.kpi", L"kbfmmidi.kpi", NULL },
		{ L"z_5_Plugins\\Kobarin\\kbfmmidi\\programs.txt", L"programs.txt", L"z_5_Plugins\\Kobarin\\kbfmmidi\\kbfmmidi.kpi" },
		{ L"z_5_Plugins\\Kobarin\\kbfmmidi\\gs.wopn", L"gs.wopn", L"z_5_Plugins\\Kobarin\\kbfmmidi\\kbfmmidi.kpi" },
		{ L"z_5_Plugins\\Kobarin\\kbfmmidi\\xg.wopn", L"xg.wopn", L"z_5_Plugins\\Kobarin\\kbfmmidi\\kbfmmidi.kpi" },
		{ L"z_5_Plugins\\Kobarin\\fmpmd\\kbfmp.kpi", L"kbfmp.kpi", NULL },
		{ L"z_5_Plugins\\Kobarin\\fmpmd\\kbpmd.kpi", L"kbpmd.kpi", NULL },
		{ L"z_5_Plugins\\Kobarin\\kbvgm\\kbvgm.kpi", L"kbvgm.kpi", NULL },
		{ L"z_5_Plugins\\OK\\kbmsxplug\\kbmsxplug.kpi", L"kbmsxplug.kpi", NULL },
		{ L"z_5_Plugins\\OK\\kbemidi\\kbemidi.kpi", L"kbemidi.kpi", NULL },
		{ L"z_5_Plugins\\Kobarin\\kbgme\\kbgme.kpi", L"kbgme.kpi", NULL },
		{ L"z_5_Plugins\\Mamiya\\kbs98\\kbs98.kpi", L"kbs98.kpi", NULL },
		{ L"z_5_Plugins\\Mamiya\\kbmdx\\kbmdx.kpi", L"kbmdx.kpi", NULL },
		{ L"z_5_Plugins\\Kobarin\\kbfmoplmidi\\kbfmoplmidi.kpi", L"kbfmoplmidi.kpi", NULL },
		{ L"z_5_Plugins\\Kobarin\\kbsc68\\kbsc68.kpi", L"kbsc68.kpi", NULL },
		{ L"z_5_Plugins\\Kobarin\\kbnsfplug\\kbnsfplug.kpi", L"kbnsfplug.kpi", NULL },
		{ L"z_5_Plugins\\Kobarin\\kbsnesapu\\kbsnesapu.kpi", L"kbsnesapu.kpi", NULL },
		{ L"z_5_Plugins\\Kobarin\\kbpsf\\kbpsf.kpi", L"kbpsf.kpi", NULL },
		{ L"z_5_Plugins\\Kobarin\\kbpsf2\\kbpsf2.kpi", L"kbpsf2.kpi", NULL },
		{ L"z_5_Plugins\\Kobarin\\kbpsf2\\viopsf2.bin", L"viopsf2.bin", L"z_5_Plugins\\Kobarin\\kbpsf2\\kbpsf2.kpi" },
		{ L"z_5_Plugins\\Kobarin\\kbpsf2\\kbzlib.dll", L"kbzlib.dll", L"z_5_Plugins\\Kobarin\\kbpsf2\\kbpsf2.kpi" },
		{ L"z_5_Plugins\\Kobarin\\kbncsf\\kbncsf.kpi", L"kbncsf.kpi", NULL },
		{ L"z_5_Plugins\\Kobarin\\kbum\\kbum.kpi", L"kbum.kpi", NULL },
		{ L"z_5_Plugins\\Kobarin\\kbmod\\kbmod.kpi", L"kbmod.kpi", NULL },
		{ L"z_5_Plugins\\Kobarin\\kbpxtone\\kbpxtone.kpi", L"kbpxtone.kpi", NULL },
		{ L"z_5_Plugins\\Kobarin\\kb2sf\\kb2sf.kpi", L"kb2sf.kpi", NULL },
		{ L"z_5_Plugins\\Kobarin\\kbqsf\\kbqsf.kpi", L"kbqsf.kpi", NULL },
		{ L"z_5_Plugins\\Kobarin\\kbusf\\kbusf.kpi", L"kbusf.kpi", NULL },
		{ L"z_5_Plugins\\Kobarin\\kbxsf\\kbusf\\kbusf.kpi", L"kbusf.kpi", NULL },
		{ L"z_5_Plugins\\Kobarin\\kbssf\\kbssf.kpi", L"kbssf.kpi", NULL },
		{ L"z_5_Plugins\\Kobarin\\kbdsf\\kbdsf.kpi", L"kbdsf.kpi", NULL },
		{ L"z_5_Plugins\\Kobarin\\kbsid\\kbsid.kpi", L"kbsid.kpi", NULL },
		{ L"z_5_Plugins\\Kobarin\\kbgsf\\kbgsf.kpi", L"kbgsf.kpi", NULL },
		{ L"z_5_Plugins\\Kobarin\\kbsap\\kbsap.kpi", L"kbsap.kpi", NULL },
		{ L"z_5_Plugins\\Kobarin\\kbwsr\\kbwsr.kpi", L"kbwsr.kpi", NULL },
		{ L"z_5_Plugins\\Kobarin\\kbwsr\\wsr_player_in_wsr.dll", L"wsr_player_in_wsr.dll", L"z_5_Plugins\\Kobarin\\kbwsr\\kbwsr.kpi" },
		{ L"z_5_Plugins\\Kobarin\\kbwsr\\wsr_player_mednafen.dll", L"wsr_player_mednafen.dll", L"z_5_Plugins\\Kobarin\\kbwsr\\kbwsr.kpi" },
		{ L"z_5_Plugins\\Kobarin\\kbwsr\\wsr_player_oswan.dll", L"wsr_player_oswan.dll", L"z_5_Plugins\\Kobarin\\kbwsr\\kbwsr.kpi" },
		{ L"z_5_Plugins\\Kobarin\\kbxsf\\kbqsf\\kbqsf.kpi", L"kbqsf.kpi", NULL },
		{ L"z_5_Plugins\\Kobarin\\kbxsf\\kbqsf\\aoqsf.bin", L"aoqsf.bin", L"z_5_Plugins\\Kobarin\\kbxsf\\kbqsf\\kbqsf.kpi" },
		{ L"z_5_Plugins\\Kobarin\\kbxsf\\kbssf\\kbssf.kpi", L"kbssf.kpi", NULL },
		{ L"z_5_Plugins\\Kobarin\\kbxsf\\kbssf\\aossf.bin", L"aossf.bin", L"z_5_Plugins\\Kobarin\\kbxsf\\kbssf\\kbssf.kpi" },
		{ L"z_5_Plugins\\Kobarin\\kbxsf\\kbdsf\\kbdsf.kpi", L"kbdsf.kpi", NULL },
		{ L"z_5_Plugins\\Kobarin\\kbxsf\\kbdsf\\aodsf.bin", L"aodsf.bin", L"z_5_Plugins\\Kobarin\\kbxsf\\kbdsf\\kbdsf.kpi" },
		{ L"z_5_Plugins\\Kobarin\\kbxsf\\kbsnsf\\kbsnsf.kpi", L"kbsnsf.kpi", NULL },
		{ L"z_5_Plugins\\Kobarin\\kbxsf\\kbsnsf\\snsf9x.bin", L"snsf9x.bin", L"z_5_Plugins\\Kobarin\\kbxsf\\kbsnsf\\kbsnsf.kpi" },
		{ L"z_5_Plugins\\Kobarin\\kbspu\\kbspu.kpi", L"kbspu.kpi", NULL },
		{ L"z_5_Plugins\\Kobarin\\kbspu\\kbzlib.dll", L"kbzlib.dll", L"z_5_Plugins\\Kobarin\\kbspu\\kbspu.kpi" },
		{ L"z_5_Plugins\\Kobarin\\kbspu\\spuPeopsSound.dll", L"spuPeopsSound.dll", L"z_5_Plugins\\Kobarin\\kbspu\\kbspu.kpi" },
		{ L"z_5_Plugins\\Kobarin\\kbbassmidi\\kbbassmidi.kpi", L"kbbassmidi.kpi", NULL },
		{ L"z_5_Plugins\\Kobarin\\kbvsti\\kbvsti_x64.kpi", L"kbvsti_x64.kpi", NULL },
		{ L"z_5_Plugins\\Kobarin\\kbnezplug\\kbnezplug.kpi", L"kbnezplug.kpi", NULL },
		{ L"z_5_Plugins\\Mamiya\\kbgym\\kbgym.kpi", L"kbgym.kpi", NULL },
		{ L"z_5_Plugins\\OK\\kbgym\\kbgym.kpi", L"kbgym.kpi", NULL },
	};

	/* Plugins と x64\Plugins。供給は x64 バンドルのみ（x86 は plugins.zip 側で廃止予定） */
	static const TCHAR* kRoots[] = {
		L"Plugins",
		L"x64\\Plugins",
	};

	TCHAR bundleDir[MAX_PATH * 2] = {};
	_sntprintf_s(bundleDir, _TRUNCATE, L"%sPlugins\\.ogg_kpi_fmmon", exeDir);
	if (GetFileAttributes(bundleDir) == INVALID_FILE_ATTRIBUTES)
		return FALSE;

	BOOL did = FALSE;
	for (int r = 0; r < (int)(sizeof(kRoots) / sizeof(kRoots[0])); r++) {
		for (int i = 0; i < (int)(sizeof(kTab) / sizeof(kTab[0])); i++) {
			TCHAR dst[MAX_PATH * 2] = {};
			TCHAR src[MAX_PATH * 2] = {};
			_sntprintf_s(dst, _TRUNCATE, L"%s%s\\%s", exeDir, kRoots[r], kTab[i].relDst);

			/* 64bit プレイヤの Plugins は KpiHost32。x86 ストックで x64 dump を潰さない。
			   kbsnesapu だけ Win32。kbgme/kbnezplug は x64 dump 固定。 */
			{
				const BOOL isKbsnes = (_tcsicmp(kTab[i].bundleName, L"kbsnesapu.kpi") == 0
					|| _tcsicmp(kTab[i].bundleName, L"snesapu.dll") == 0);
				const BOOL wantDump64 = (_tcsicmp(kTab[i].bundleName, L"kbgme.kpi") == 0
					|| _tcsicmp(kTab[i].bundleName, L"kbnezplug.kpi") == 0);
				const WORD dstMach = KpiInstallFileExists(dst) ? KpiInstallPeMachine(dst) : 0;
				const TCHAR* sub = L"x64";
				if (isKbsnes || dstMach == IMAGE_FILE_MACHINE_I386)
					sub = L"x86";
				TCHAR prefer[MAX_PATH * 2] = {};
				_sntprintf_s(prefer, _TRUNCATE, L"%s\\%s\\%s", bundleDir, sub, kTab[i].bundleName);
				if (KpiInstallFileExists(prefer))
					_tcscpy_s(src, prefer);
				else
					_sntprintf_s(src, _TRUNCATE, L"%s\\%s", bundleDir, kTab[i].bundleName);
				if (wantDump64) {
					TCHAR dump64[MAX_PATH * 2] = {};
					TCHAR dumpRoot[MAX_PATH * 2] = {};
					_sntprintf_s(dump64, _TRUNCATE, L"%s\\x64\\%s", bundleDir, kTab[i].bundleName);
					_sntprintf_s(dumpRoot, _TRUNCATE, L"%s\\%s", bundleDir, kTab[i].bundleName);
					if (KpiInstallFileExists(dump64) && KpiInstallLooksLikeDump(dump64))
						_tcscpy_s(src, dump64);
					else if (KpiInstallFileExists(dumpRoot) && KpiInstallLooksLikeDump(dumpRoot))
						_tcscpy_s(src, dumpRoot);
				}
			}

			if (kTab[i].gateRel) {
				TCHAR gate[MAX_PATH * 2] = {};
				_sntprintf_s(gate, _TRUNCATE, L"%s%s\\%s", exeDir, kRoots[r], kTab[i].gateRel);
				if (!KpiInstallFileExists(gate))
					continue; /* 親 KPI が無い付属は触らない */
			} else if (!KpiInstallFileExists(dst)) {
				continue; /* KPI 本体は所持分のみ更新 */
			}

			if (!KpiInstallFileExists(src))
				continue;
			const time_t tDst = KpiInstallFileExists(dst) ? KpiInstallFileMtimeUtc(dst) : 0;
			const time_t tSrc = KpiInstallFileMtimeUtc(src);
			const BOOL dstDump = KpiInstallFileExists(dst) ? KpiInstallLooksLikeDump(dst) : FALSE;
			const BOOL srcDump = KpiInstallLooksLikeDump(src);
			const ULONGLONG szDst = KpiInstallFileExists(dst) ? KpiInstallFileSize(dst) : 0;
			const ULONGLONG szSrc = KpiInstallFileSize(src);
			/* ストック AVX2 の方が新しいと dump が戻らない。先に dump 無しなら bundle を強制。
			   dump 同士でもサイズが違う＝AVX2 kbgme(252416) が日時勝ちで残るので上書き。
			   ストックで dump を潰さない。kbgme は dump 以外を載せない（HES Open AV）。 */
			if (!srcDump && dstDump)
				continue;
			if ((_tcsicmp(kTab[i].bundleName, L"kbgme.kpi") == 0
				|| _tcsicmp(kTab[i].bundleName, L"kbnezplug.kpi") == 0) && !srcDump)
				continue;
			if (KpiInstallFileExists(dst) && KpiInstallPeMachine(dst) == IMAGE_FILE_MACHINE_AMD64
				&& KpiInstallPeMachine(src) == IMAGE_FILE_MACHINE_I386)
				continue; /* x86 ストックで x64 dump を潰さない */
			if (srcDump && !dstDump) {
				/* fall through copy */
			} else if (srcDump && dstDump && szSrc != szDst && szSrc > 0 && szDst > 0) {
				/* fall through copy */
			} else if (tSrc != 0 && tDst != 0 && tSrc <= tDst + 2)
				continue; /* 既に同等以上 */

			{
				TCHAR dir[MAX_PATH * 2] = {};
				_tcsncpy_s(dir, dst, _TRUNCATE);
				TCHAR* slash = _tcsrchr(dir, L'\\');
				if (slash) {
					*slash = 0;
					KpiInstallMkDirDeep(dir);
				}
			}
			if (CopyFile(src, dst, FALSE))
				did = TRUE;
		}
	}
	return did;
}

/* ---- KPI 一覧用: 改造 dump の有無（同名ストックと区別） ---- */

static BOOL KpiProbeMemHas(const BYTE* base, size_t n, const void* needle, size_t needleLen)
{
	if (!base || !needle || needleLen == 0 || n < needleLen) return FALSE;
	const BYTE* nd = (const BYTE*)needle;
	const BYTE* p = base;
	const BYTE* end = base + (n - needleLen + 1);
	while (p < end) {
		p = (const BYTE*)memchr(p, nd[0], (size_t)(end - p));
		if (!p) return FALSE;
		if (memcmp(p, nd, needleLen) == 0) return TRUE;
		++p;
	}
	return FALSE;
}

static BOOL KpiProbeStemIsKeysOnlyMid(LPCTSTR path)
{
	if (!path || !path[0]) return FALSE;
	const TCHAR* base = path;
	for (const TCHAR* p = path; *p; ++p) {
		if (*p == L'\\' || *p == L'/')
			base = p + 1;
	}
	TCHAR stem[128] = {};
	_tcsncpy_s(stem, base, _TRUNCATE);
	TCHAR* dot = _tcsrchr(stem, L'.');
	if (dot) *dot = 0;
	static const TCHAR* kKeys[] = {
		L"kbfmmidi", L"kbfmoplmidi", L"kbemidi", L"kbmdx", L"kbncsf", L"kbnsfplug",
		L"kbsnesapu", L"kbspc", L"kbsid", L"sidplay", L"kbpsf", L"kbpsf2",
		L"kbgsf", L"kbum", L"kbmod", L"kbpxtone", L"kb2sf", L"kbvio2sf",
		L"kbqsf", L"kbusf", L"kbssf", L"kbdsf", L"kbsap", L"kbwsr", L"kbsnsf",
		L"kbspu", L"kbbassmidi", L"kbvsti", L"kbvsti_x64", L"kbnezplug",
		L"nezplug",
	};
	for (int i = 0; i < (int)_countof(kKeys); ++i) {
		if (_tcsicmp(stem, kKeys[i]) == 0)
			return TRUE;
	}
	return FALSE;
}

static void KpiProbeOneFile(LPCTSTR path, BOOL* hasDump, BOOL* tagFm, BOOL* tagMid)
{
	if (!path || !path[0]) return;
	HANDLE h = CreateFile(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
		NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if (h == INVALID_HANDLE_VALUE) return;
	LARGE_INTEGER sz = {};
	if (!GetFileSizeEx(h, &sz) || sz.QuadPart <= 0 || sz.QuadPart > (LONGLONG)(64 * 1024 * 1024)) {
		CloseHandle(h);
		return;
	}
	HANDLE map = CreateFileMapping(h, NULL, PAGE_READONLY, 0, 0, NULL);
	if (!map) { CloseHandle(h); return; }
	const BYTE* base = (const BYTE*)MapViewOfFile(map, FILE_MAP_READ, 0, 0, 0);
	if (base) {
		const size_t n = (size_t)sz.QuadPart;
		/* UTF-16LE "fmmon_live" — dump 改造の共通しるし */
		static const BYTE kFmLiveUtf16[] = {
			'f',0,'m',0,'m',0,'o',0,'n',0,'_',0,'l',0,'i',0,'v',0,'e',0
		};
		static const char kTagFm[] = "ogg.FMmon";
		static const char kTagMid[] = "ogg.MIDmon";
		static const char kPmdSnap[] = "pmdwin_fmmon_snapshot";
		if (KpiProbeMemHas(base, n, kFmLiveUtf16, sizeof(kFmLiveUtf16)))
			*hasDump = TRUE;
		if (KpiProbeMemHas(base, n, kTagFm, sizeof(kTagFm) - 1))
			*tagFm = TRUE;
		if (KpiProbeMemHas(base, n, kTagMid, sizeof(kTagMid) - 1))
			*tagMid = TRUE;
		if (KpiProbeMemHas(base, n, kPmdSnap, sizeof(kPmdSnap) - 1)) {
			*hasDump = TRUE;
			*tagFm = TRUE;
		}
		UnmapViewOfFile(base);
	}
	CloseHandle(map);
	CloseHandle(h);
}

void KpiPlugin_ProbeMonitorCaps(LPCTSTR path, BOOL* outFmMon, BOOL* outMidMon)
{
	if (outFmMon) *outFmMon = FALSE;
	if (outMidMon) *outMidMon = FALSE;
	if (!path || !path[0]) return;

	/* path + mtime キャッシュ（フィルタ再描画で毎回全 PE を踏まない） */
	struct CapEnt {
		TCHAR path[MAX_PATH];
		FILETIME ft;
		BOOL fm, mid;
		BOOL used;
	};
	static CapEnt s_cache[96];
	WIN32_FILE_ATTRIBUTE_DATA fad = {};
	const BOOL haveFt = GetFileAttributesEx(path, GetFileExInfoStandard, &fad);
	if (haveFt) {
		for (int i = 0; i < (int)_countof(s_cache); ++i) {
			if (!s_cache[i].used) continue;
			if (_tcsicmp(s_cache[i].path, path) != 0) continue;
			if (CompareFileTime(&s_cache[i].ft, &fad.ftLastWriteTime) != 0) break;
			if (outFmMon) *outFmMon = s_cache[i].fm;
			if (outMidMon) *outMidMon = s_cache[i].mid;
			return;
		}
	}

	BOOL hasDump = FALSE, tagFm = FALSE, tagMid = FALSE;
	KpiProbeOneFile(path, &hasDump, &tagFm, &tagMid);

	/* fmpmd.kpi 本体に dump が無くても同フォルダ PMDWin.dll を見る */
	if (!hasDump) {
		TCHAR dir[MAX_PATH] = {};
		_tcsncpy_s(dir, path, _TRUNCATE);
		TCHAR* slash = _tcsrchr(dir, L'\\');
		if (slash) {
			*slash = 0;
			TCHAR sib[MAX_PATH];
			_sntprintf_s(sib, _TRUNCATE, L"%s\\PMDWin.dll", dir);
			KpiProbeOneFile(sib, &hasDump, &tagFm, &tagMid);
			if (!hasDump) {
				_sntprintf_s(sib, _TRUNCATE, L"%s\\PMDWinx86\\PMDWin.dll", dir);
				KpiProbeOneFile(sib, &hasDump, &tagFm, &tagMid);
			}
		}
	}

	BOOL fm = FALSE, mid = FALSE;
	if (tagFm || tagMid) {
		fm = tagFm;
		mid = tagMid;
		/* タグ無しの旧改造バイナリ向け: dump ありなら少なくとも片方は立てる */
		if (hasDump && !fm && !mid)
			fm = TRUE;
	} else if (hasDump) {
		/* 旧: fmmon_live のみ。keys-only 系は [MIDmon]、レジスタ系は [FMmon] */
		if (KpiProbeStemIsKeysOnlyMid(path))
			mid = TRUE;
		else
			fm = TRUE;
	}

	if (outFmMon) *outFmMon = fm;
	if (outMidMon) *outMidMon = mid;

	if (haveFt) {
		static int s_next = 0;
		CapEnt& e = s_cache[s_next++ % (int)_countof(s_cache)];
		_tcsncpy_s(e.path, path, _TRUNCATE);
		e.ft = fad.ftLastWriteTime;
		e.fm = fm;
		e.mid = mid;
		e.used = TRUE;
	}
}
