// UpdateCheck.cpp - 起動時更新チェック・ダウンロード・展開
#include "stdafx.h"
#include "UpdateCheck.h"
#include "oggDlg.h"
#include "OmakeTacticsAudio.h"
#include "OmakeTactics.h"
#include "KpiHostClient.h"
#include "Render.h"
#include "CCustomControl.h"
#include "CCustomPopupMenu.h"
#include "DatArchive.h"
#include <wininet.h>
#include <ShlObj.h>
#include <ctime>

#pragma comment(lib, "wininet.lib")
#pragma comment(lib, "shell32.lib")

#include "minizip/unzip.h"  // ioapi.h を経由して zlib_filefunc64_def 等を定義
#ifdef USEWIN32IOAPI
#include "minizip/iowin32.h"
#endif
#include "SevenZipDec.h"
#include "ZpaqRun.h"
#include "Soft3DTexRes.h"

// 09a の oxz は v1 と v2 の Last-Modified が新しい方。無ければ 09a の 7z/zip、さらに 08g。展開は exe 内。
// 出荷済みの旧 ogg は VC2026.oxz しか取れない。その更新で入った本版が、v2.oxz の方が新しければ次の起動でもう一段更新する。
static const TCHAR* UPDATE_URL_PRIMARY_ZST = _T("https://ppp.oohara.jp/download/oggYSEDbgm09a_uni_avx2_VC2026_v2.oxz");
static const TCHAR* UPDATE_URL_PRIMARY_ZST_V1 = _T("https://ppp.oohara.jp/download/oggYSEDbgm09a_uni_avx2_VC2026.oxz");
static const TCHAR* UPDATE_URL_PRIMARY_7Z = _T("https://ppp.oohara.jp/download/oggYSEDbgm09a_uni_avx2_VC2026.7z");
static const TCHAR* UPDATE_URL_PRIMARY = _T("https://ppp.oohara.jp/download/oggYSEDbgm09a_uni_avx2_VC2026.zip");
static const TCHAR* UPDATE_URL_FALLBACK_ZST = _T("https://ppp.oohara.jp/download/oggYSEDbgm08g_uni_avx2_VC2026.oxz");
static const TCHAR* UPDATE_URL_FALLBACK_7Z = _T("https://ppp.oohara.jp/download/oggYSEDbgm08g_uni_avx2_VC2026.7z");
static const TCHAR* UPDATE_URL_FALLBACK = _T("https://ppp.oohara.jp/download/oggYSEDbgm08g_uni_avx2_VC2026.zip");
static const TCHAR* TARGET_EXE_NAME = _T("oggYSEDbgm_uni_avx2.exe");
static const TCHAR* TARGET_HOST_EXE_NAME = _T("ogghost32.exe");
static const TCHAR* TARGET_CHM_NAME = _T("oggYSEDbgm_uni_avx2.chm");
static const TCHAR* TARGET_README_NAME = _T("readme_avx2.txt");
static const TCHAR* TARGET_TAC_OGG = _T("tactics.ogg"); // 直下にあれば tacticsbgm へ入れる既知名の代表
static const TCHAR* TACTICS_OGG_URL_BASE = _T("https://ppp.oohara.jp/download/");
static const TCHAR* kTacOggNames[] = {
	_T("tactics.ogg"),
	_T("tacticsgame.ogg"),
	_T("tacticsgamewin.ogg"),
	_T("tacticsshop.ogg"),
	_T("tacticsmake.ogg"),
	_T("tacticsgameplains.ogg"),
	_T("tacticsgamecanyon.ogg"),
	_T("tacticsgameforest.ogg"),
	_T("tacticsgamesnow.ogg"),
	_T("tacticsgamedesert.ogg"),
	_T("tacticsgamevolcano.ogg"),
	_T("tacticsgameswamp.ogg"),
	_T("tacticsgameruins.ogg"),
	_T("tacticsgameseabed.ogg"),
	_T("tacticsgamewaterfall.ogg"),
	_T("tacticsgameorbit.ogg"),
	_T("tacticsgamestation.ogg"),
	_T("tacticsgamecitadel.ogg"),
	_T("tacticsgamelantern.ogg"),
	_T("tacticsgamemirror.ogg"),
	_T("tacticsgameheaven.ogg"),
	_T("tacticsgamemarchen.ogg"),
	_T("tacticsgamesummer.ogg"),
	_T("tacticsgamejapan.ogg"),
	_T("tacticsgameclock.ogg"),
	_T("tacticsgamedanger.ogg"),
	_T("tacticsgameclear.ogg"),
};
static const TCHAR* TARGET_D3D_NAME = _T("d3dcompiler_47.dll");

// 配布 ZIP / 展開 EXE の下限（空・404 HTML・途中切断を弾く）
// 本体は数MB級、KpiHost32 は ~100KB 未満もあり得るので別閾値
static const ULONGLONG UPDATE_ZIP_MIN_BYTES = 200000ULL;
static const ULONGLONG UPDATE_MAIN_EXE_MIN_BYTES = 1000000ULL; // oggYSEDbgm_uni_avx2.exe
static const ULONGLONG UPDATE_HOST_EXE_MIN_BYTES = 20000ULL;   // ogghost32.exe
static const ULONGLONG UPDATE_CHM_MIN_BYTES = 20000ULL;        // oggYSEDbgm_uni_avx2.chm（任意・無くても更新成功）
static const ULONGLONG UPDATE_README_MIN_BYTES = 64ULL;        // readme_avx2.txt（任意・無くても更新成功）
static const ULONGLONG UPDATE_D3D_MIN_BYTES = 100000ULL;       // d3dcompiler_47.dll（任意・無くても更新成功）
static const ULONGLONG UPDATE_TAC_OGG_MIN_BYTES = 256ULL;      // tactics.ogg（任意・無くても更新成功）

// コンパイル時間ではなく、現在動いている実行ファイルの実際の更新日時を取得するように変更いたしましたわ
// これにより、ファイルの一部だけをビルドした際の「時間が過去のままになる落とし穴」を完全に回避いたします
static time_t GetExecutableModificationTimeUtc()
{
	TCHAR exePath[MAX_PATH] = { 0 };
	GetModuleFileName(NULL, exePath, MAX_PATH);

	HANDLE hFile = CreateFile(exePath, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
	if (hFile == INVALID_HANDLE_VALUE) return 0;

	FILETIME ftWrite;
	bool bSuccess = GetFileTime(hFile, NULL, NULL, &ftWrite);
	CloseHandle(hFile);

	if (!bSuccess) return 0;

	// Windowsの時間をUTCのtime_tに変換いたします
	ULARGE_INTEGER ull;
	ull.LowPart = ftWrite.dwLowDateTime;
	ull.HighPart = ftWrite.dwHighDateTime;
	return (time_t)((ull.QuadPart - 116444736000000000ULL) / 10000000ULL);
}

static ULONGLONG GetPathFileSize(LPCTSTR path)
{
	WIN32_FILE_ATTRIBUTE_DATA fad;
	if (!GetFileAttributesEx(path, GetFileExInfoStandard, &fad))
		return 0;
	ULARGE_INTEGER ull;
	ull.LowPart = fad.nFileSizeLow;
	ull.HighPart = fad.nFileSizeHigh;
	return ull.QuadPart;
}

// PE 先頭 MZ と最低サイズを確認（展開破損・HTML誤保存を弾く）
static bool IsLikelyPeExe(LPCTSTR path, ULONGLONG minBytes)
{
	const ULONGLONG sz = GetPathFileSize(path);
	if (sz < minBytes)
		return false;
	HANDLE h = CreateFile(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
	if (h == INVALID_HANDLE_VALUE)
		return false;
	unsigned char mz[2] = { 0, 0 };
	DWORD rd = 0;
	const BOOL ok = ReadFile(h, mz, 2, &rd, NULL);
	CloseHandle(h);
	return ok && rd == 2 && mz[0] == 'M' && mz[1] == 'Z';
}

// 確認省略の自動更新はダイアログが無いので、DL〜展開〜再起動の待ちを
// 「固まった起動」に見せない。プロセス終了（exit）で窓は OS が消す。
static volatile LONG g_updateBusyCancelFlag = 0;
static BOOL g_updateBusyAllowCancel = FALSE;

static bool IsUpdateBusyCancelled()
{
	return InterlockedCompareExchange(&g_updateBusyCancelFlag, 0, 0) != 0;
}

static CString UpdateBusyCancelBtnText()
{
	return LL14(
		L"キャンセル", L"Cancel", L"Annuler", L"Annulla", L"Cancelar",
		L"취소", L"取消", L"إلغاء", L"Отмена", L"Abbrechen",
		L"Cancelar", L"Annuleren", L"Anuluj", L"İptal");
}

static CString UpdateBusyCancellingText()
{
	return LL14(
		L"中止しています…", L"Cancelling…", L"Annulation…", L"Annullamento…", L"Cancelando…",
		L"취소하는 중…", L"正在取消…", L"جارٍ الإلغاء…", L"Отмена…", L"Wird abgebrochen…",
		L"A cancelar…", L"Annuleren…", L"Anulowanie…", L"İptal ediliyor…");
}

class CUpdateBusyWnd : public CWnd
{
public:
	CCustomProgressCtrl m_progress;
	CCustomStandardButton m_cancelBtn;

	CUpdateBusyWnd()
		: m_bAero(FALSE), m_allowCancel(FALSE), m_lastPos(-1), m_memW(0), m_memH(0)
	{
	}

	virtual ~CUpdateBusyWnd()
	{
		if (m_memBmp.GetSafeHandle())
			m_memBmp.DeleteObject();
		if (m_hWnd != NULL)
			DestroyWindow();
	}

	BOOL AllowCancel() const { return m_allowCancel; }

	BOOL Create(BOOL allowCancel = FALSE)
	{
		m_allowCancel = allowCancel;
		CCC_NkArm();
#if CCUSTOM_AERO_SUPPORT
		m_bAero = CCC_IsAeroEnabled();
#else
		m_bAero = FALSE;
#endif
		CString strWndClass = AfxRegisterWndClass(
			CS_HREDRAW | CS_VREDRAW,
			::LoadCursor(NULL, allowCancel ? IDC_ARROW : IDC_WAIT),
			m_bAero ? (HBRUSH)NULL : (HBRUSH)(COLOR_WINDOW + 1),
			NULL);

		UINT dpi = GetDpi(NULL);
		int width = Scale(320, dpi);
		int height = Scale(allowCancel ? 154 : 120, dpi);
		HWND owner = OmakeTacticsFrameHwnd();
		if (owner && !::IsWindow(owner)) owner = NULL;
		RECT wr = {};
		int x, y;
		if (owner && ::GetWindowRect(owner, &wr) && (wr.right - wr.left) > 0 && (wr.bottom - wr.top) > 0) {
			x = wr.left + ((wr.right - wr.left) - width) / 2;
			y = wr.top + ((wr.bottom - wr.top) - height) / 2;
		} else {
			x = (GetSystemMetrics(SM_CXSCREEN) - width) / 2;
			y = (GetSystemMetrics(SM_CYSCREEN) - height) / 2;
		}

		BOOL result = CreateEx(
			WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
			strWndClass,
			_T(""),
			WS_POPUP | WS_BORDER | WS_CLIPCHILDREN | WS_CLIPSIBLINGS,
			x, y, width, height,
			owner,
			NULL);
		if (!result)
			return FALSE;

#if CCUSTOM_AERO_SUPPORT
		if (m_bAero) {
			::SetClassLongPtr(m_hWnd, GCLP_HBRBACKGROUND, 0);
			CCC_ApplyAero(m_hWnd, TRUE);
			CCC_PrepareDialogSurface(m_hWnd, TRUE);
		}
#endif
		if (m_font.GetSafeHandle() == NULL)
			m_font.CreatePointFont(110, _T("MS UI Gothic"));
		CRect progressRect(Scale(20, dpi), Scale(82, dpi), width - Scale(20, dpi), Scale(104, dpi));
		m_progress.Create(WS_CHILD | WS_VISIBLE, progressRect, this, 1);
		m_progress.SetRange(0, 100);
		m_progress.SetPos(0);
		m_progress.SetShowPercent(TRUE);
		m_progress.SetColors(RGB(255, 236, 246), RGB(255, 170, 200), RGB(200, 120, 220));
		m_progress.SetAeroMode(m_bAero);
		if (allowCancel) {
			const int btnW = Scale(124, dpi);
			CRect btnRect((width - btnW) / 2, Scale(114, dpi), (width + btnW) / 2, Scale(142, dpi));
			m_cancelBtn.Create(UpdateBusyCancelBtnText(),
				WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | BS_PUSHBUTTON,
				btnRect, this, IDCANCEL);
			m_cancelBtn.SetFont(&m_font);
			m_cancelBtn.SetAeroMode(m_bAero);
			m_cancelBtn.SetFlat(FALSE);
			if (IsUpdateBusyCancelled()) {
				m_cancelBtn.SetWindowText(UpdateBusyCancellingText());
				m_cancelBtn.EnableWindow(FALSE);
			}
		}
		SetWindowPos(&wndTopMost, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
		return TRUE;
	}

	void SetPos(int nPos)
	{
		if (m_lastPos == nPos)
			return;
		m_lastPos = nPos;
		if (m_progress.GetSafeHwnd())
			m_progress.SetPos(nPos);
	}

	void SetStatusText(const CString& text)
	{
		if (m_strText == text)
			return;
		m_strText = text;
		if (m_hWnd)
			Invalidate(FALSE);
	}

	void Show()
	{
		if (m_hWnd != NULL) {
#if CCUSTOM_AERO_SUPPORT
			if (m_bAero)
				CCC_RefreshDwmBlur(m_hWnd);
#endif
			ShowWindow(SW_SHOW);
			if (!::IsWindowEnabled(m_hWnd))
				::EnableWindow(m_hWnd, TRUE);
			if (m_cancelBtn.GetSafeHwnd() && !::IsWindowEnabled(m_cancelBtn.GetSafeHwnd()))
				::EnableWindow(m_cancelBtn.GetSafeHwnd(), TRUE);
			::SetWindowPos(m_hWnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
			::SetForegroundWindow(m_hWnd);
			UpdateWindow();
			if (m_cancelBtn.GetSafeHwnd())
				m_cancelBtn.UpdateWindow();
			Pump();
		}
	}

	void TriggerCancel()
	{
		if (!m_allowCancel)
			return;
		if (InterlockedExchange(&g_updateBusyCancelFlag, 1) == 0) {
			if (m_cancelBtn.GetSafeHwnd()) {
				m_cancelBtn.SetWindowText(UpdateBusyCancellingText());
				m_cancelBtn.EnableWindow(FALSE);
				m_cancelBtn.Invalidate(FALSE);
				m_cancelBtn.UpdateWindow();
			}
			SetStatusText(UpdateBusyCancellingText());
			if (m_hWnd)
				UpdateWindow();
		}
	}

	bool Pump()
	{
		HWND mine = GetSafeHwnd();
		if (!mine || !::IsWindow(mine))
			return false;
		if (::GetWindowThreadProcessId(mine, NULL) != ::GetCurrentThreadId())
			return false;

		bool didWork = false;
		MSG msg;
		// Cross-thread SendMessage を即時配送する
		::PeekMessage(&msg, NULL, WM_NULL, WM_NULL, PM_NOREMOVE);

		// 裏の再生 VSYNC tick を除去（全窓対象の無制限 PeekMessage は VBlank と噛み合い永久ループになる）
		for (int k = 0; k < 8 && ::PeekMessage(&msg, NULL, WM_TIMERP_VSYNC_TICK, WM_TIMERP_VSYNC_TICK, PM_REMOVE); ++k)
			COgg_DropPlaybackUiPostedMsg(msg.message);
		for (int k = 0; k < 8 && ::PeekMessage(&msg, NULL, WM_SPEANA_TICK, WM_SPEANA_TICK, PM_REMOVE); ++k)
			COgg_DropPlaybackUiPostedMsg(msg.message);

		if (m_allowCancel) {
			for (int k = 0; k < 8 && ::PeekMessage(&msg, NULL, WM_KEYDOWN, WM_KEYDOWN, PM_REMOVE); ++k) {
				didWork = true;
				if (msg.wParam == VK_ESCAPE)
					TriggerCancel();
			}
		}

		// 子コントロール（キャンセルボタン・進捗バー）→ 自身の順に上限付きで処理する
		HWND targets[3] = {
			m_cancelBtn.GetSafeHwnd(),
			m_progress.GetSafeHwnd(),
			mine
		};
		for (int t = 0; t < 3; ++t) {
			HWND hw = targets[t];
			if (!hw || !::IsWindow(hw))
				continue;
			for (int n = 0; n < 24 && ::PeekMessage(&msg, hw, 0, 0, PM_REMOVE); ++n) {
				didWork = true;
				if (msg.message == WM_QUIT) {
					::PostQuitMessage((int)msg.wParam);
					return true;
				}
				if (m_allowCancel && msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE) {
					TriggerCancel();
					continue;
				}
				::TranslateMessage(&msg);
				::DispatchMessage(&msg);
			}
		}
		return didWork;
	}

protected:
	CString m_strText;
	CFont m_font;
	BOOL m_bAero;
	BOOL m_allowCancel;
	int m_lastPos;
	CBitmap m_memBmp;
	int m_memW;
	int m_memH;

	afx_msg void OnCancelBtn()
	{
		TriggerCancel();
	}

	static int Scale(int value, UINT dpi)
	{
		return (int)(((float)value) * ((float)dpi) / 96.0f);
	}

	static UINT GetDpi(HWND hWnd)
	{
		HDC hdc = ::GetDC(hWnd);
		UINT dpi = GetDeviceCaps(hdc, LOGPIXELSX);
		::ReleaseDC(hWnd, hdc);
		return dpi;
	}

	afx_msg void OnPaint()
	{
		CPaintDC dc(this);
		CRect clientRect;
		GetClientRect(&clientRect);
		const int w = clientRect.Width();
		const int h = clientRect.Height();
		if (w <= 0 || h <= 0)
			return;

		CDC memDC;
		if (!memDC.CreateCompatibleDC(&dc))
			return;
		if (!m_memBmp.GetSafeHandle() || m_memW != w || m_memH != h) {
			if (m_memBmp.GetSafeHandle())
				m_memBmp.DeleteObject();
			if (!m_memBmp.CreateCompatibleBitmap(&dc, w, h))
				return;
			m_memW = w;
			m_memH = h;
		}
		CBitmap* pOldBmp = memDC.SelectObject(&m_memBmp);

#if CCUSTOM_AERO_SUPPORT
		if (m_bAero && CCC_IsWin11())
			CCC_ClearRectChroma(memDC.GetSafeHdc(), clientRect, CCC_AERO_CHROMA_KEY);
		else if (m_bAero)
			memDC.FillSolidRect(&clientRect, RGB(250, 250, 250));
		else
#endif
		{
			memDC.FillSolidRect(&clientRect, COLOR_DIALOG_BG);
		}

		CPen pen(PS_SOLID, 2, RGB(232, 170, 198));
		CPen* pOldPen = memDC.SelectObject(&pen);
		CBrush* pOldBr = (CBrush*)memDC.SelectStockObject(NULL_BRUSH);
		memDC.Rectangle(&clientRect);
		memDC.SelectObject(pOldBr);
		memDC.SelectObject(pOldPen);

		CFont* pOldFont = memDC.SelectObject(&m_font);
		memDC.SetBkMode(TRANSPARENT);
		memDC.SetTextColor(RGB(140, 60, 100));

		UINT dpi = GetDpi(m_hWnd);
		const int hPad = Scale(16, dpi);
		const int textAreaBottom = Scale(78, dpi);

		CString title = m_strText;
		CString subtitle;
		const int nl = m_strText.Find(L'\n');
		if (nl >= 0) {
			title = m_strText.Left(nl);
			subtitle = m_strText.Mid(nl + 1);
		}

		CSize titleSize = memDC.GetTextExtent(title);
		const int titleX = (clientRect.Width() - titleSize.cx) / 2;
		const int titleY = Scale(10, dpi);
		memDC.TextOut(titleX, titleY, title);

		if (!subtitle.IsEmpty()) {
			const int wrapWidth = clientRect.Width() - hPad * 2;
			CSize subSize = memDC.GetTextExtent(subtitle);
			if (wrapWidth < 32 || subSize.cx <= wrapWidth) {
				const int subX = (clientRect.Width() - subSize.cx) / 2;
				const int subY = titleY + titleSize.cy + Scale(4, dpi);
				memDC.TextOut(subX, subY, subtitle);
			} else {
				CRect calcRect(0, 0, wrapWidth, 400);
				memDC.DrawText(subtitle, &calcRect, DT_WORDBREAK | DT_CALCRECT | DT_NOPREFIX);
				CRect subRect(
					hPad,
					titleY + titleSize.cy + Scale(4, dpi),
					clientRect.right - hPad,
					titleY + titleSize.cy + Scale(4, dpi) + calcRect.Height());
				if (subRect.bottom > textAreaBottom)
					subRect.bottom = textAreaBottom;
				if (subRect.Height() > 0 && subRect.Width() > 8)
					memDC.DrawText(subtitle, &subRect, DT_WORDBREAK | DT_CENTER | DT_NOPREFIX);
			}
		}

		memDC.SelectObject(pOldFont);

		// 子コントロール領域を除外して一発転送（ちらつき完全防止）
		CCC_ClipNoChildren(dc, this);
		dc.BitBlt(0, 0, w, h, &memDC, 0, 0, SRCCOPY);
		memDC.SelectObject(pOldBmp);
	}

	afx_msg BOOL OnEraseBkgnd(CDC* pDC)
	{
		UNREFERENCED_PARAMETER(pDC);
		return TRUE;
	}

	DECLARE_MESSAGE_MAP()
};

BEGIN_MESSAGE_MAP(CUpdateBusyWnd, CWnd)
	ON_WM_PAINT()
	ON_WM_ERASEBKGND()
	ON_BN_CLICKED(IDCANCEL, OnCancelBtn)
END_MESSAGE_MAP()

static CUpdateBusyWnd* g_updateBusy = NULL;

HWND UpdateBusyHwnd()
{
	if (!g_updateBusy) return NULL;
	HWND h = g_updateBusy->GetSafeHwnd();
	return (h && ::IsWindow(h)) ? h : NULL;
}
static int g_updateBusyLastPct = -2;
static DWORD g_updateBusyLastTick = 0;
static CString g_updateBusyFile;
static const DWORD kUpdateBusyUiMs = 250;
static const DWORD kHttpDlChunk = 256 * 1024;

static CString UpdateBusyDlWaitText()
{
	return LL14(
		L"更新をダウンロードしています…\n（完了までしばらくかかります）",
		L"Downloading the update…\n(This may take a moment)",
		L"Telechargement de la mise a jour…\n(Cela peut prendre un moment)",
		L"Download dell'aggiornamento…\n(Potrebbe richiedere un attimo)",
		L"Descargando la actualizacion…\n(Puede tardar un momento)",
		L"업데이트를 다운로드하는 중…\n(잠시 걸릴 수 있습니다)",
		L"正在下载更新…\n（可能需要一些时间）",
		L"جارٍ تنزيل التحديث…\n(قد يستغرق هذا بعض الوقت)",
		L"Загрузка обновления…\n(Это может занять некоторое время)",
		L"Update wird heruntergeladen…\n(Dies kann einen Moment dauern)",
		L"A descarregar a atualizacao…\n(Isto pode demorar um pouco)",
		L"Update downloaden…\n(Dit kan even duren)",
		L"Pobieranie aktualizacji…\n(To moze chwile zajac)",
		L"Guncelleme indiriliyor…\n(Bu biraz zaman alabilir)");
}

static CString UpdateBusyExtractText()
{
	return LL14(
		L"更新を展開しています…",
		L"Extracting the update…",
		L"Extraction de la mise a jour…",
		L"Estrazione dell'aggiornamento…",
		L"Extrayendo la actualizacion…",
		L"업데이트를 압축 해제하는 중…",
		L"正在解压更新…",
		L"جارٍ استخراج التحديث…",
		L"Распаковка обновления…",
		L"Update wird entpackt…",
		L"A extrair a atualizacao…",
		L"Update uitpakken…",
		L"Rozpakowywanie aktualizacji…",
		L"Guncelleme aciliyor…");
}

static CString UpdateBusyRestartText()
{
	return LL14(
		L"再起動しています…",
		L"Restarting…",
		L"Redémarrage…",
		L"Riavvio…",
		L"Reiniciando…",
		L"다시 시작하는 중…",
		L"正在重新启动…",
		L"جارٍ إعادة التشغيل…",
		L"Перезапуск…",
		L"Neustart…",
		L"A reiniciar…",
		L"Opnieuw starten…",
		L"Ponowne uruchamianie…",
		L"Yeniden başlatiliyor…");
}

static CString UpdateBusyCheckText()
{
	return LL14(
		L"更新データチェック中…",
		L"Checking for updates…",
		L"Verification des mises a jour…",
		L"Controllo aggiornamenti…",
		L"Comprobando actualizaciones…",
		L"업데이트 확인 중…",
		L"正在检查更新…",
		L"جارٍ التحقق من التحديثات…",
		L"Проверка обновлений…",
		L"Suche nach Updates…",
		L"A verificar atualizacoes…",
		L"Updates controleren…",
		L"Sprawdzanie aktualizacji…",
		L"Guncellemeler denetleniyor…");
}

static CString UpdateBusyUrlLeaf(const CString& url)
{
	CString u = url;
	int fileEq = u.Find(_T("file="));
	if (fileEq >= 0) {
		CString f = u.Mid(fileEq + 5);
		const int amp = f.Find(_T('&'));
		if (amp >= 0)
			f = f.Left(amp);
		if (!f.IsEmpty())
			return f;
	}
	const int q = u.Find(_T('?'));
	if (q >= 0)
		u = u.Left(q);
	const int s = u.ReverseFind(_T('/'));
	if (s >= 0)
		u = u.Mid(s + 1);
	if (u.IsEmpty())
		u = _T("update");
	return u;
}

static CString UpdateBusyFileDlText(int pct)
{
	CString t;
	if (g_updateBusyFile.IsEmpty()) {
		if (pct >= 0) {
			t.Format(LL14(
				L"更新をダウンロードしています…\n%d%%",
				L"Downloading the update…\n%d%%",
				L"Telechargement de la mise a jour…\n%d%%",
				L"Download dell'aggiornamento…\n%d%%",
				L"Descargando la actualizacion…\n%d%%",
				L"업데이트를 다운로드하는 중…\n%d%%",
				L"正在下载更新…\n%d%%",
				L"جارٍ تنزيل التحديث…\n%d%%",
				L"Загрузка обновления…\n%d%%",
				L"Update wird heruntergeladen…\n%d%%",
				L"A descarregar a atualizacao…\n%d%%",
				L"Update downloaden…\n%d%%",
				L"Pobieranie aktualizacji…\n%d%%",
				L"Guncelleme indiriliyor…\n%d%%"), pct);
		} else {
			t = UpdateBusyDlWaitText();
		}
		return t;
	}
	if (pct >= 0) {
		t.Format(LL14(
			L"%s をダウンロードしています…\n%d%%",
			L"Downloading %s…\n%d%%",
			L"Telechargement de %s…\n%d%%",
			L"Download di %s…\n%d%%",
			L"Descargando %s…\n%d%%",
			L"%s 다운로드 중…\n%d%%",
			L"正在下载 %s…\n%d%%",
			L"جارٍ تنزيل %s…\n%d%%",
			L"Загрузка %s…\n%d%%",
			L"%s wird heruntergeladen…\n%d%%",
			L"A descarregar %s…\n%d%%",
			L"%s downloaden…\n%d%%",
			L"Pobieranie: %s…\n%d%%",
			L"%s indiriliyor…\n%d%%"), (LPCTSTR)g_updateBusyFile, pct);
	} else {
		t.Format(LL14(
			L"%s をダウンロードしています…",
			L"Downloading %s…",
			L"Telechargement de %s…",
			L"Download di %s…",
			L"Descargando %s…",
			L"%s 다운로드 중…",
			L"正在下载 %s…",
			L"جارٍ تنزيل %s…",
			L"Загрузка %s…",
			L"%s wird heruntergeladen…",
			L"A descarregar %s…",
			L"%s downloaden…",
			L"Pobieranie: %s…",
			L"%s indiriliyor…"), (LPCTSTR)g_updateBusyFile);
	}
	return t;
}

static CString UpdateBusyFileExtractText(int pct)
{
	CString t;
	if (g_updateBusyFile.IsEmpty()) {
		t = UpdateBusyExtractText();
		if (pct >= 0) {
			CString n;
			n.Format(_T("%s\n%d%%"), (LPCTSTR)t, pct);
			return n;
		}
		return t;
	}
	if (pct >= 0) {
		t.Format(LL14(
			L"%s を展開しています…\n%d%%",
			L"Extracting %s…\n%d%%",
			L"Extraction de %s…\n%d%%",
			L"Estrazione di %s…\n%d%%",
			L"Extrayendo %s…\n%d%%",
			L"%s 압축 해제 중…\n%d%%",
			L"正在解压 %s…\n%d%%",
			L"جارٍ استخراج %s…\n%d%%",
			L"Распаковка %s…\n%d%%",
			L"%s wird entpackt…\n%d%%",
			L"A extrair %s…\n%d%%",
			L"%s uitpakken…\n%d%%",
			L"Rozpakowywanie: %s…\n%d%%",
			L"%s aciliyor…\n%d%%"), (LPCTSTR)g_updateBusyFile, pct);
	} else {
		t.Format(LL14(
			L"%s を展開しています…",
			L"Extracting %s…",
			L"Extraction de %s…",
			L"Estrazione di %s…",
			L"Extrayendo %s…",
			L"%s 압축 해제 중…",
			L"正在解压 %s…",
			L"جارٍ استخراج %s…",
			L"Распаковка %s…",
			L"%s wird entpackt…",
			L"A extrair %s…",
			L"%s uitpakken…",
			L"Rozpakowywanie: %s…",
			L"%s aciliyor…"), (LPCTSTR)g_updateBusyFile);
	}
	return t;
}

extern DWORD g_oggUiThreadId;
static bool IsUiThread()
{
	return g_oggUiThreadId == 0 || ::GetCurrentThreadId() == g_oggUiThreadId;
}

static void UpdateBusyDiscardPopup()
{
	if (!g_updateBusy)
		return;
	if (g_updateBusy->GetSafeHwnd())
		g_updateBusy->DestroyWindow();
	delete g_updateBusy;
	g_updateBusy = NULL;
}

static void UpdateBusyPumpBoot()
{
	HWND tac = OmakeTacticsFrameHwnd();
	if (tac && ::IsWindow(tac) && !::IsWindowEnabled(tac))
		::EnableWindow(tac, TRUE);
	MSG msg;
	::PeekMessage(&msg, NULL, WM_NULL, WM_NULL, PM_NOREMOVE);
	for (int k = 0; k < 8 && ::PeekMessage(&msg, NULL, WM_TIMERP_VSYNC_TICK, WM_TIMERP_VSYNC_TICK, PM_REMOVE); ++k)
		COgg_DropPlaybackUiPostedMsg(msg.message);
	for (int k = 0; k < 8 && ::PeekMessage(&msg, NULL, WM_SPEANA_TICK, WM_SPEANA_TICK, PM_REMOVE); ++k)
		COgg_DropPlaybackUiPostedMsg(msg.message);
	if (g_updateBusyAllowCancel) {
		for (int k = 0; k < 8 && ::PeekMessage(&msg, NULL, WM_KEYDOWN, WM_KEYDOWN, PM_REMOVE); ++k) {
			if (msg.wParam == VK_ESCAPE && InterlockedExchange(&g_updateBusyCancelFlag, 1) == 0) {
				const CString stopping = UpdateBusyCancellingText();
				OmakeTacticsNoteDownload(stopping, g_updateBusyLastPct);
			}
		}
	}
	if (!tac)
		return;
	for (int n = 0; n < 32 && ::PeekMessage(&msg, tac, 0, 0, PM_REMOVE); ++n) {
		if (msg.message == WM_QUIT) {
			::PostQuitMessage((int)msg.wParam);
			return;
		}
		const bool closeReq = (msg.message == WM_CLOSE)
			|| (msg.message == WM_SYSCOMMAND && ((msg.wParam & 0xFFF0) == SC_CLOSE));
		if (closeReq && g_updateBusyAllowCancel)
			InterlockedExchange(&g_updateBusyCancelFlag, 1);
		if (g_updateBusyAllowCancel && msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE) {
			if (InterlockedExchange(&g_updateBusyCancelFlag, 1) == 0) {
				const CString stopping = UpdateBusyCancellingText();
				OmakeTacticsNoteDownload(stopping, g_updateBusyLastPct);
			}
			continue;
		}
		::TranslateMessage(&msg);
		::DispatchMessage(&msg);
	}
}

static void UpdateBusyClose()
{
	if (!IsUiThread()) return;
	g_updateBusyLastPct = -2;
	g_updateBusyLastTick = 0;
	g_updateBusyFile.Empty();
	OmakeTacticsNoteDownload(NULL, -2);
	UpdateBusyDiscardPopup();
}

static void UpdateBusyShow(const CString& text, int pct)
{
	if (!IsUiThread()) return;
	if (OmakeTacticsBootOwnsProgress()) {
		UpdateBusyDiscardPopup();
		g_updateBusyLastPct = pct;
		g_updateBusyLastTick = GetTickCount();
		const CString shown = IsUpdateBusyCancelled() ? UpdateBusyCancellingText() : text;
		OmakeTacticsNoteDownload(shown, pct);
		UpdateBusyPumpBoot();
		return;
	}
	if (g_updateBusy && g_updateBusy->GetSafeHwnd() && g_updateBusy->AllowCancel() != g_updateBusyAllowCancel) {
		g_updateBusy->DestroyWindow();
		delete g_updateBusy;
		g_updateBusy = NULL;
	}
	if (!g_updateBusy)
		g_updateBusy = new CUpdateBusyWnd();
	if (!g_updateBusy->GetSafeHwnd()) {
		if (!g_updateBusy->Create(g_updateBusyAllowCancel)) {
			delete g_updateBusy;
			g_updateBusy = NULL;
			return;
		}
	}
	g_updateBusyLastPct = pct;
	g_updateBusyLastTick = GetTickCount();
	if (!IsUpdateBusyCancelled())
		g_updateBusy->SetStatusText(text);
	if (pct >= 0) {
		if (g_updateBusy->m_progress.GetSafeHwnd())
			g_updateBusy->m_progress.SetShowPercent(TRUE);
		g_updateBusy->SetPos(pct);
	} else {
		if (g_updateBusy->m_progress.GetSafeHwnd())
			g_updateBusy->m_progress.SetShowPercent(FALSE);
		g_updateBusy->SetPos(0);
	}
	OmakeTacticsNoteDownload(text, pct);
	g_updateBusy->Show();
}

static BOOL UpdateBusyLiveDue(int pct)
{
	if (OmakeTacticsBootOwnsProgress()) {
		if (g_updateBusyLastPct < 0 || pct >= 100)
			return TRUE;
		return (GetTickCount() - g_updateBusyLastTick) >= kUpdateBusyUiMs;
	}
	if (!g_updateBusy || !g_updateBusy->GetSafeHwnd())
		return FALSE;
	if (g_updateBusyLastPct < 0 || pct >= 100)
		return TRUE;
	return (GetTickCount() - g_updateBusyLastTick) >= kUpdateBusyUiMs;
}

static void UpdateBusyPaintLive(const CString& text, int pct)
{
	if (!IsUiThread()) return;
	if (OmakeTacticsBootOwnsProgress()) {
		UpdateBusyDiscardPopup();
		g_updateBusyLastPct = pct;
		g_updateBusyLastTick = GetTickCount();
		if (!IsUpdateBusyCancelled())
			OmakeTacticsNoteDownload(text, pct);
		UpdateBusyPumpBoot();
		return;
	}
	if (!g_updateBusy || !g_updateBusy->GetSafeHwnd())
		return;
	g_updateBusyLastPct = pct;
	g_updateBusyLastTick = GetTickCount();
	if (!IsUpdateBusyCancelled())
		g_updateBusy->SetStatusText(text);
	if (pct >= 0) {
		if (g_updateBusy->m_progress.GetSafeHwnd())
			g_updateBusy->m_progress.SetShowPercent(TRUE);
		g_updateBusy->SetPos(pct);
	} else {
		if (g_updateBusy->m_progress.GetSafeHwnd())
			g_updateBusy->m_progress.SetShowPercent(FALSE);
		g_updateBusy->SetPos(0);
	}
	if (g_updateBusy->GetSafeHwnd())
		g_updateBusy->UpdateWindow();
	if (g_updateBusy->m_progress.GetSafeHwnd())
		g_updateBusy->m_progress.UpdateWindow();
	if (g_updateBusy->m_cancelBtn.GetSafeHwnd())
		g_updateBusy->m_cancelBtn.UpdateWindow();
	if (g_updateBusy->GetSafeHwnd())
		::SetWindowPos(g_updateBusy->GetSafeHwnd(), HWND_TOPMOST, 0, 0, 0, 0,
			SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
	OmakeTacticsNoteDownload(text, pct);
	g_updateBusy->Pump();
}

static void UpdateBusyShowBonusCheck(const wchar_t* subject)
{
	CString checkLine = LL14(
		L"最新があるか確認しています…",
		L"Checking for the latest files…",
		L"Vérification des fichiers les plus récents…",
		L"Controllo dei file più recenti…",
		L"Comprobando si hay archivos más recientes…",
		L"최신 파일이 있는지 확인 중…",
		L"正在检查是否有最新文件…",
		L"جارٍ التحقق من وجود أحدث الملفات…",
		L"Проверка наличия свежих файлов…",
		L"Suche nach aktuellen Dateien…",
		L"A verificar se há ficheiros mais recentes…",
		L"Controleren op nieuwste bestanden…",
		L"Sprawdzanie najnowszych plików…",
		L"En güncel dosyalar kontrol ediliyor…");
	CString full = (subject && subject[0])
		? (CString(subject) + _T("\n") + checkLine)
		: checkLine;
	if (g_updateBusy && g_updateBusy->GetSafeHwnd() && g_updateBusy->IsWindowVisible())
		UpdateBusyPaintLive(full, -1);
	else
		UpdateBusyShow(full, -1);
}

static volatile LONG g_bonusModalDepth = 0;

bool IsUpdateBonusBusy()
{
	return InterlockedCompareExchange(&g_bonusModalDepth, 0, 0) > 0;
}

namespace {
struct BonusDisableEnumCtx {
	HWND skipHwnd;
	HWND list[64];
	int count;
};

static BOOL CALLBACK BonusDisableThreadWndProc(HWND hWnd, LPARAM lParam)
{
	BonusDisableEnumCtx* ctx = (BonusDisableEnumCtx*)lParam;
	if (!ctx || ctx->count >= 64)
		return FALSE;
	if (hWnd == ctx->skipHwnd)
		return TRUE;
	if (::IsWindowVisible(hWnd) && ::IsWindowEnabled(hWnd)) {
		ctx->list[ctx->count++] = hWnd;
		::EnableWindow(hWnd, FALSE);
	}
	return TRUE;
}

class CScopedBonusModalGuard {
public:
	CScopedBonusModalGuard()
		: m_acquired(false)
	{
		m_ctx.skipHwnd = g_updateBusy ? g_updateBusy->GetSafeHwnd() : NULL;
		m_ctx.count = 0;
		if (InterlockedCompareExchange(&g_bonusModalDepth, 1, 0) != 0)
			return;
		m_acquired = true;
		CCC_ModalUiEnter();
		InterlockedExchange(&g_updateBusyCancelFlag, 0);
		g_updateBusyAllowCancel = TRUE;
		if (::GetCapture() != NULL)
			::ReleaseCapture();
		::EnumThreadWindows(::GetCurrentThreadId(), BonusDisableThreadWndProc, (LPARAM)&m_ctx);
	}

	~CScopedBonusModalGuard()
	{
		Release();
	}

	void Release()
	{
		if (!m_acquired)
			return;
		m_acquired = false;
		for (int i = 0; i < m_ctx.count; ++i) {
			if (::IsWindow(m_ctx.list[i]))
				::EnableWindow(m_ctx.list[i], TRUE);
		}
		UpdateBusyClose();
		MSG msg;
		for (int k = 0; k < 32 && ::PeekMessage(&msg, NULL, WM_LBUTTONDOWN, WM_MBUTTONDBLCLK, PM_REMOVE); ++k) {
		}
		g_updateBusyAllowCancel = FALSE;
		CCC_ModalUiLeave();
		InterlockedExchange(&g_bonusModalDepth, 0);
		extern void COgg_KickTimerp();
		COgg_KickTimerp();
	}

	bool Acquired() const { return m_acquired; }

private:
	bool m_acquired;
	BonusDisableEnumCtx m_ctx;
};
} // namespace

static void UpdateBusyAlert(const CString& msg)
{
	UpdateBusyClose();
	AfxMessageBox(msg);
}

static void UpdateBusyDlProgress(ULONGLONG done, ULONGLONG total)
{
	if (!g_updateBusy || !g_updateBusy->GetSafeHwnd())
		return;
	int pct = -1;
	if (total > 0) {
		pct = (int)((done * 100ULL) / total);
		if (pct > 100)
			pct = 100;
	}
	if (!UpdateBusyLiveDue(pct))
		return;
	if (g_updateBusy->m_progress.GetSafeHwnd())
		g_updateBusy->m_progress.SetShowPercent(TRUE);
	UpdateBusyPaintLive(UpdateBusyFileDlText(pct), pct);
}

void UpdateBusyShowCheck()
{
	if (!IsUiThread()) return;
	DWORD f = 0;
	if (!InternetGetConnectedState(&f, 0))
		return;
	g_updateBusyFile.Empty();
	g_updateBusyLastPct = -2;
	UpdateBusyShow(UpdateBusyCheckText(), 0);
	if (g_updateBusy && g_updateBusy->m_progress.GetSafeHwnd())
		g_updateBusy->m_progress.SetShowPercent(FALSE);
}

void UpdateBusyBeginFile(LPCTSTR fileName)
{
	if (!g_updateBusy || !g_updateBusy->GetSafeHwnd())
		return;
	g_updateBusyFile = fileName ? fileName : _T("");
	g_updateBusyLastPct = -2;
	if (g_updateBusy->m_progress.GetSafeHwnd())
		g_updateBusy->m_progress.SetShowPercent(TRUE);
	if (g_updateBusy->IsWindowVisible())
		UpdateBusyPaintLive(UpdateBusyFileDlText(-1), 0);
	else
		UpdateBusyShow(UpdateBusyFileDlText(-1), 0);
}

void UpdateBusyFileProgress(ULONGLONG done, ULONGLONG total)
{
	UpdateBusyDlProgress(done, total);
}

void UpdateBusyShowExtract(LPCTSTR fileName)
{
	if (!g_updateBusy || !g_updateBusy->GetSafeHwnd())
		return;
	if (fileName && fileName[0])
		g_updateBusyFile = fileName;
	g_updateBusyLastPct = -2;
	if (g_updateBusy->m_progress.GetSafeHwnd())
		g_updateBusy->m_progress.SetShowPercent(TRUE);
	if (g_updateBusy->IsWindowVisible())
		UpdateBusyPaintLive(UpdateBusyFileExtractText(-1), 0);
	else
		UpdateBusyShow(UpdateBusyFileExtractText(-1), 0);
}

void UpdateBusyExtractProgress(int done, int total)
{
	if (!g_updateBusy || !g_updateBusy->GetSafeHwnd())
		return;
	int pct = 0;
	if (total > 0) {
		pct = (int)(((long long)done * 100) / total);
		if (pct > 100)
			pct = 100;
	}
	if (!UpdateBusyLiveDue(pct))
		return;
	if (g_updateBusy->m_progress.GetSafeHwnd())
		g_updateBusy->m_progress.SetShowPercent(TRUE);
	UpdateBusyPaintLive(UpdateBusyFileExtractText(pct), pct);
}

void UpdateBusyCloseUi()
{
	if (!IsUiThread()) return;
	UpdateBusyClose();
}

static bool UpdateBusyPumpOwn()
{
	if (!g_updateBusy)
		return false;
	HWND hw = g_updateBusy->GetSafeHwnd();
	if (!hw || !::IsWindow(hw) || ::GetWindowThreadProcessId(hw, NULL) != ::GetCurrentThreadId())
		return false;
	return g_updateBusy->Pump();
}

void UpdateBusyPumpUi()
{
	UpdateBusyPumpOwn();
}

static bool WaitWorkerDone(HANDLE hThread)
{
	const DWORD wr = ::MsgWaitForMultipleObjects(1, &hThread, FALSE, 10, QS_ALLINPUT);
	if (wr == WAIT_OBJECT_0 || wr == WAIT_FAILED)
		return true;
	const bool pumpedOwn = UpdateBusyPumpOwn();
	if (::WaitForSingleObject(hThread, pumpedOwn ? 0 : 8) == WAIT_OBJECT_0)
		return true;
	return false;
}

static time_t ParseHttpHeaderUtc(HINTERNET hReq)
{
	char rawDate[256] = { 0 };
	DWORD rawLen = sizeof(rawDate);
	if (!HttpQueryInfoA(hReq, HTTP_QUERY_LAST_MODIFIED, rawDate, &rawLen, NULL))
		return 0;
	SYSTEMTIME st = { 0 };
	if (!InternetTimeToSystemTimeA(rawDate, &st, 0))
		return 0;
	FILETIME ft = { 0 };
	if (!SystemTimeToFileTime(&st, &ft))
		return 0;
	ULARGE_INTEGER ull;
	ull.LowPart = ft.dwLowDateTime;
	ull.HighPart = ft.dwHighDateTime;
	if (ull.QuadPart < 116444736000000000ULL)
		return 0;
	return (time_t)((ull.QuadPart - 116444736000000000ULL) / 10000000ULL);
}

struct HttpHeadSession {
	HINTERNET hInet;
	HINTERNET hConn;
	bool ownInet;
	CString host;
	INTERNET_PORT port;
	bool https;

	HttpHeadSession(HINTERNET sharedInet = NULL)
		: hInet(sharedInet), hConn(NULL), ownInet(sharedInet == NULL), port(0), https(false) {}
	~HttpHeadSession() { Close(); }

	void CloseConn()
	{
		if (hConn) { InternetCloseHandle(hConn); hConn = NULL; }
		host.Empty();
		port = 0;
		https = false;
	}
	void Close()
	{
		CloseConn();
		if (ownInet && hInet) { InternetCloseHandle(hInet); }
		hInet = NULL;
	}

	time_t Query(const CString& url, DWORD* outStatus = NULL, ULONGLONG* outBytes = NULL, bool* outReached = NULL, DWORD timeoutMs = 5000, bool honorCancel = false)
	{
		if (outStatus) *outStatus = 0;
		if (outBytes) *outBytes = 0;
		if (outReached) *outReached = false;
		if (honorCancel && IsUpdateBusyCancelled())
			return 0;
		UpdateBusyPumpUi();
		if (!hInet) {
			hInet = InternetOpen(_T("oggUpdateCheck/1.0"), INTERNET_OPEN_TYPE_PRECONFIG, NULL, NULL, 0);
			if (!hInet) return 0;
			ownInet = true;
			DWORD timeout = timeoutMs;
			InternetSetOption(hInet, INTERNET_OPTION_CONNECT_TIMEOUT, &timeout, sizeof(timeout));
			InternetSetOption(hInet, INTERNET_OPTION_RECEIVE_TIMEOUT, &timeout, sizeof(timeout));
			InternetSetOption(hInet, INTERNET_OPTION_SEND_TIMEOUT, &timeout, sizeof(timeout));
		}

		TCHAR hostBuf[256] = { 0 };
		TCHAR pathBuf[1024] = { 0 };
		TCHAR extraBuf[512] = { 0 };
		URL_COMPONENTS uc = { 0 };
		uc.dwStructSize = sizeof(uc);
		uc.lpszHostName = hostBuf;
		uc.dwHostNameLength = _countof(hostBuf);
		uc.lpszUrlPath = pathBuf;
		uc.dwUrlPathLength = _countof(pathBuf);
		uc.lpszExtraInfo = extraBuf;
		uc.dwExtraInfoLength = _countof(extraBuf);
		if (!InternetCrackUrl(url, 0, 0, &uc) || hostBuf[0] == 0)
			return 0;

		const bool isHttps = (uc.nScheme == INTERNET_SCHEME_HTTPS);
		const INTERNET_PORT usePort = uc.nPort ? uc.nPort : (isHttps ? INTERNET_DEFAULT_HTTPS_PORT : INTERNET_DEFAULT_HTTP_PORT);
		if (!hConn || host.CompareNoCase(hostBuf) != 0 || port != usePort || https != isHttps) {
			CloseConn();
			hConn = InternetConnect(hInet, hostBuf, usePort, NULL, NULL, INTERNET_SERVICE_HTTP, 0, 0);
			if (!hConn) return 0;
			host = hostBuf;
			port = usePort;
			https = isHttps;
		}

		CString obj = pathBuf[0] ? CString(pathBuf) : CString(_T("/"));
		if (extraBuf[0]) obj += extraBuf;
		CString noCacheObj;
		noCacheObj.Format(_T("%s%ct=%lld"), (LPCTSTR)obj, obj.Find(_T('?')) >= 0 ? _T('&') : _T('?'), (long long)time(NULL));

		DWORD flags = INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE | INTERNET_FLAG_PRAGMA_NOCACHE
			| INTERNET_FLAG_KEEP_CONNECTION | INTERNET_FLAG_NO_UI;
		if (isHttps) {
			flags |= INTERNET_FLAG_SECURE
				| INTERNET_FLAG_IGNORE_CERT_DATE_INVALID
				| INTERNET_FLAG_IGNORE_CERT_CN_INVALID;
		}

		for (int attempt = 0; attempt < 2; ++attempt) {
			if (honorCancel && IsUpdateBusyCancelled())
				return 0;
			const TCHAR* verb = (attempt == 0) ? _T("HEAD") : _T("GET");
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
				if (attempt == 0 && !(honorCancel && IsUpdateBusyCancelled())) {
					CloseConn();
					hConn = InternetConnect(hInet, hostBuf, usePort, NULL, NULL, INTERNET_SERVICE_HTTP, 0, 0);
					if (!hConn) return 0;
					host = hostBuf;
					port = usePort;
					https = isHttps;
					continue;
				}
				return 0;
			}
			DWORD statusCode = 0, statusLen = sizeof(statusCode);
			if (HttpQueryInfo(hReq, HTTP_QUERY_STATUS_CODE | HTTP_QUERY_FLAG_NUMBER, &statusCode, &statusLen, NULL)) {
				if (outReached) *outReached = true;
				if (outStatus) *outStatus = statusCode;
				if (statusCode == 405 && attempt == 0) {
					InternetCloseHandle(hReq);
					continue;
				}
				if (statusCode != 200) {
					InternetCloseHandle(hReq);
					return 0;
				}
			}
			if (outBytes) {
				char lenBuf[64] = { 0 };
				DWORD lenBufLen = sizeof(lenBuf);
				if (HttpQueryInfoA(hReq, HTTP_QUERY_CONTENT_LENGTH, lenBuf, &lenBufLen, NULL))
					*outBytes = (ULONGLONG)_atoi64(lenBuf);
			}
			const time_t mod = ParseHttpHeaderUtc(hReq);
			InternetCloseHandle(hReq);
			return mod;
		}
		return 0;
	}
};

// 固定配列ベースの並列 HTTP HEAD クエリ（std コンテナ不使用）
struct HttpHeadItem {
	wchar_t url[512];
	time_t lastModified;
	ULONGLONG contentLength;
	DWORD statusCode;
	bool reachedServer;
};

struct HttpHeadBatchShared {
	HINTERNET hInet;
	HttpHeadItem* items;
	int count;
	DWORD timeoutMs;
	bool honorCancel;
	volatile LONG nextSlot;
};

static DWORD WINAPI HttpHeadBatchWorkerProc(LPVOID param)
{
	HttpHeadBatchShared* sh = (HttpHeadBatchShared*)param;
	HttpHeadSession sess(sh->hInet);
	for (;;) {
		if (sh->honorCancel && IsUpdateBusyCancelled())
			break;
		const LONG slot = InterlockedIncrement(&sh->nextSlot) - 1;
		if (slot < 0 || slot >= sh->count)
			break;
		HttpHeadItem& it = sh->items[slot];
		if (!it.url[0])
			continue;
		it.lastModified = sess.Query(CString(it.url), &it.statusCode, &it.contentLength, &it.reachedServer, sh->timeoutMs, sh->honorCancel);
	}
	return 0;
}

static void HttpHeadBatchQuery(HttpHeadItem* items, int count, int maxWorkers, DWORD timeoutMs, bool honorCancel)
{
	if (!items || count <= 0)
		return;
	for (int i = 0; i < count; ++i) {
		items[i].lastModified = 0;
		items[i].contentLength = 0;
		items[i].statusCode = 0;
		items[i].reachedServer = false;
	}
	HINTERNET hInet = InternetOpenW(L"oggUpdateCheck/1.0", INTERNET_OPEN_TYPE_PRECONFIG, NULL, NULL, 0);
	if (!hInet)
		return;
	ULONG maxConns = 8;
	InternetSetOptionW(hInet, INTERNET_OPTION_MAX_CONNS_PER_SERVER, &maxConns, sizeof(maxConns));
	InternetSetOptionW(hInet, INTERNET_OPTION_MAX_CONNS_PER_1_0_SERVER, &maxConns, sizeof(maxConns));
	InternetSetOptionW(hInet, INTERNET_OPTION_CONNECT_TIMEOUT, &timeoutMs, sizeof(timeoutMs));
	InternetSetOptionW(hInet, INTERNET_OPTION_RECEIVE_TIMEOUT, &timeoutMs, sizeof(timeoutMs));
	InternetSetOptionW(hInet, INTERNET_OPTION_SEND_TIMEOUT, &timeoutMs, sizeof(timeoutMs));

	HttpHeadBatchShared sh = {};
	sh.hInet = hInet;
	sh.items = items;
	sh.count = count;
	sh.timeoutMs = timeoutMs;
	sh.honorCancel = honorCancel;
	sh.nextSlot = 0;

	int nWorkers = count;
	if (maxWorkers > 0 && nWorkers > maxWorkers) nWorkers = maxWorkers;
	if (nWorkers > 8) nWorkers = 8;

	HANDLE th[8] = {};
	int started = 0;
	for (int w = 0; w < nWorkers; ++w) {
		HANDLE h = CreateThread(NULL, 0, HttpHeadBatchWorkerProc, &sh, 0, NULL);
		if (h) th[started++] = h;
	}
	if (started == 0) {
		HttpHeadBatchWorkerProc(&sh);
	} else {
		const bool isUiThread = (g_updateBusy && g_updateBusy->GetSafeHwnd()
			&& ::GetWindowThreadProcessId(g_updateBusy->GetSafeHwnd(), NULL) == ::GetCurrentThreadId());
		if (isUiThread) {
			for (int waitIdx = 0; waitIdx < started; ) {
				if (WaitWorkerDone(th[waitIdx]))
					++waitIdx;
			}
		} else {
			::WaitForMultipleObjects((DWORD)started, th, TRUE, INFINITE);
		}
		for (int w = 0; w < started; ++w)
			CloseHandle(th[w]);
	}
	InternetCloseHandle(hInet);
}

static BOOL UpdateUrlIs7z(const CString& url)
{
	if (url.GetLength() >= 4 && url.Right(4).CompareNoCase(_T(".oxz")) == 0)
		return FALSE;
	return (url.GetLength() >= 3 && url.Right(3).CompareNoCase(_T(".7z")) == 0) ? TRUE : FALSE;
}

static const TCHAR* UpdateArchiveExt(const CString& url)
{
	if (url.GetLength() >= 4 && url.Right(4).CompareNoCase(_T(".oxz")) == 0)
		return _T(".oxz");
	if (UpdateUrlIs7z(url))
		return _T(".7z");
	return _T(".zip");
}

// 起動時並列プリフェッチキャッシュ（本体更新 + Plugins アーカイブの日付確認を 1 回の並列バッチで完了させる）
static const TCHAR* STARTUP_PLUGINS_OXZ_URL = _T("https://ppp.oohara.jp/download/Plugins.oxz");
static const TCHAR* STARTUP_PLUGINS_7Z_URL  = _T("https://ppp.oohara.jp/download/Plugins.7z");
static const TCHAR* STARTUP_PLUGINS_ZIP_URL = _T("https://ppp.oohara.jp/download/Plugins.zip");

struct StartupPrefetchState {
	volatile LONG done;
	bool offline;
	wchar_t updateUrl[512];
	time_t updateModified;
	wchar_t pluginsUrl[512];
	time_t pluginsModified;
};
static StartupPrefetchState g_startupPrefetch = {};

static CString ResolveUpdateUrlFallbackParallel(time_t* outModified, bool* outAnyReached)
{
	if (outModified) *outModified = 0;
	if (outAnyReached) *outAnyReached = false;
	static const TCHAR* cands[5] = {
		UPDATE_URL_PRIMARY_7Z, UPDATE_URL_PRIMARY,
		UPDATE_URL_FALLBACK_ZST, UPDATE_URL_FALLBACK_7Z, UPDATE_URL_FALLBACK
	};
	HttpHeadItem items[5] = {};
	for (int i = 0; i < 5; ++i)
		wcscpy_s(items[i].url, cands[i]);
	HttpHeadBatchQuery(items, 5, 5, 5000, false);
	for (int i = 0; i < 5; ++i) {
		if (items[i].reachedServer && outAnyReached)
			*outAnyReached = true;
	}
	for (int i = 0; i < 5; ++i) {
		if (items[i].lastModified != 0) {
			if (outModified) *outModified = items[i].lastModified;
			return CString(cands[i]);
		}
	}
	return CString();
}

// 09a の v1.oxz と v2.oxz は並列 HEAD で Last-Modified を比べ、新しい方を返す（同時刻なら v2）。
// どちらも無いときだけ 09a.7z / 09a.zip / 08g を並列 HEAD して優先順に返す。
static CString ResolveUpdateUrl(time_t* outModified)
{
	if (outModified)
		*outModified = 0;

	HttpHeadItem primary[2] = {};
	wcscpy_s(primary[0].url, UPDATE_URL_PRIMARY_ZST);
	wcscpy_s(primary[1].url, UPDATE_URL_PRIMARY_ZST_V1);
	HttpHeadBatchQuery(primary, 2, 2, 5000, false);

	const time_t tV2 = primary[0].lastModified;
	const time_t tV1 = primary[1].lastModified;
	if (tV1 != 0 || tV2 != 0) {
		const int useV2 = (tV2 != 0 && tV2 >= tV1);
		if (outModified)
			*outModified = useV2 ? tV2 : tV1;
		return useV2 ? CString(UPDATE_URL_PRIMARY_ZST) : CString(UPDATE_URL_PRIMARY_ZST_V1);
	}
	if (!primary[0].reachedServer && !primary[1].reachedServer)
		return CString();

	return ResolveUpdateUrlFallbackParallel(outModified, NULL);
}

void UpdateCheckPrefetchStartup()
{
	if (InterlockedCompareExchange(&g_startupPrefetch.done, 0, 0) != 0)
		return;

	DWORD dwFlags = 0;
	if (!InternetGetConnectedState(&dwFlags, 0)) {
		g_startupPrefetch.offline = true;
		InterlockedExchange(&g_startupPrefetch.done, 1);
		return;
	}

	// 本体 (v2.oxz / v1.oxz) と Plugins (oxz / 7z / zip) の計 5 URL を一斉に並列 HEAD
	HttpHeadItem items[5] = {};
	wcscpy_s(items[0].url, UPDATE_URL_PRIMARY_ZST);
	wcscpy_s(items[1].url, UPDATE_URL_PRIMARY_ZST_V1);
	wcscpy_s(items[2].url, STARTUP_PLUGINS_OXZ_URL);
	wcscpy_s(items[3].url, STARTUP_PLUGINS_7Z_URL);
	wcscpy_s(items[4].url, STARTUP_PLUGINS_ZIP_URL);
	HttpHeadBatchQuery(items, 5, 5, 4500, false);

	bool anyReached = false;
	for (int i = 0; i < 5; ++i) {
		if (items[i].reachedServer) {
			anyReached = true;
			break;
		}
	}
	if (!anyReached) {
		// サーバーに全く到達できない（ネット未接続）→ 自動/サイレント更新をスキップ
		g_startupPrefetch.offline = true;
		InterlockedExchange(&g_startupPrefetch.done, 1);
		return;
	}

	g_startupPrefetch.offline = false;

	// 本体 URL 決定
	const time_t tV2 = items[0].lastModified;
	const time_t tV1 = items[1].lastModified;
	if (tV1 != 0 || tV2 != 0) {
		const bool useV2 = (tV2 != 0 && tV2 >= tV1);
		wcscpy_s(g_startupPrefetch.updateUrl, useV2 ? UPDATE_URL_PRIMARY_ZST : UPDATE_URL_PRIMARY_ZST_V1);
		g_startupPrefetch.updateModified = useV2 ? tV2 : tV1;
	} else {
		time_t fbMod = 0;
		const CString fbUrl = ResolveUpdateUrlFallbackParallel(&fbMod, NULL);
		if (!fbUrl.IsEmpty() && fbMod != 0) {
			wcscpy_s(g_startupPrefetch.updateUrl, (LPCTSTR)fbUrl);
			g_startupPrefetch.updateModified = fbMod;
		}
	}

	// Plugins URL 決定（oxz -> 7z -> zip 優先）
	for (int i = 2; i <= 4; ++i) {
		if (items[i].lastModified != 0) {
			wcscpy_s(g_startupPrefetch.pluginsUrl, items[i].url);
			g_startupPrefetch.pluginsModified = items[i].lastModified;
			break;
		}
	}

	InterlockedExchange(&g_startupPrefetch.done, 1);
}

bool UpdateCheckGetStartupPluginsArchive(TCHAR* outUrl, int cchUrl, time_t* outModified, bool* outOffline)
{
	if (outUrl && cchUrl > 0) outUrl[0] = 0;
	if (outModified) *outModified = 0;
	if (outOffline) *outOffline = false;
	if (InterlockedCompareExchange(&g_startupPrefetch.done, 0, 0) == 0)
		return false;
	if (outOffline) *outOffline = g_startupPrefetch.offline;
	if (g_startupPrefetch.offline)
		return true;
	if (g_startupPrefetch.pluginsUrl[0] && g_startupPrefetch.pluginsModified != 0) {
		if (outUrl && cchUrl > 0)
			_tcscpy_s(outUrl, cchUrl, g_startupPrefetch.pluginsUrl);
		if (outModified)
			*outModified = g_startupPrefetch.pluginsModified;
	}
	return true;
}

bool UpdateCheckGetCachedUpdateUrl(TCHAR* outUrl, int cchUrl, time_t* outModified)
{
	if (outUrl && cchUrl > 0) outUrl[0] = 0;
	if (outModified) *outModified = 0;
	if (InterlockedCompareExchange(&g_startupPrefetch.done, 0, 0) == 0)
		return false;
	if (g_startupPrefetch.offline || !g_startupPrefetch.updateUrl[0])
		return false;
	if (outUrl && cchUrl > 0)
		_tcscpy_s(outUrl, cchUrl, g_startupPrefetch.updateUrl);
	if (outModified)
		*outModified = g_startupPrefetch.updateModified;
	return true;
}

/* サイトの DL カウンター（Top/abcd → dncont）を +1。
 * ブラウザで download/oggYSEDbgm09a_…zip をクリックしたときと同じキー（絶対 URL）。
 * CSRF は Web 側で abcd が除外済み。失敗しても更新処理は続行。
 * 前1日以内に自動アップデートで既に加算していれば送らない（失敗リトライで回数だけ増えるのを防ぐ）。 */
static const time_t UPDATE_DL_COUNT_COOLDOWN_SEC = 24 * 60 * 60;

static void NotifySiteDownloadCount(const CString& zipUrl)
{
	extern save savedata;
	if (zipUrl.IsEmpty())
		return;
	const time_t now = time(NULL);
	if (savedata.updateDlCountTime != 0 && now > 0)
	{
		const time_t last = (time_t)savedata.updateDlCountTime;
		if (last > 0 && now >= last && (now - last) < UPDATE_DL_COUNT_COOLDOWN_SEC)
			return;
	}
	CString file = zipUrl;
	const int q = file.Find(_T('?'));
	if (q >= 0)
		file = file.Left(q);
	if (file.IsEmpty())
		return;

	CStringA enc;
	{
		const CStringA raw((LPCSTR)CT2A(file, CP_UTF8));
		const int n = raw.GetLength();
		for (int i = 0; i < n; ++i) {
			const unsigned char c = (unsigned char)raw[i];
			if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')
				|| c == '-' || c == '_' || c == '.' || c == '~') {
				enc += (char)c;
			} else {
				char hex[8];
				sprintf_s(hex, "%%%02X", c);
				enc += hex;
			}
		}
	}
	CStringA body = "file=";
	body += enc;

	HINTERNET hInternet = InternetOpen(_T("oggUpdateCheck/1.0"), INTERNET_OPEN_TYPE_PRECONFIG, NULL, NULL, 0);
	if (!hInternet)
		return;
	DWORD timeout = 8000;
	InternetSetOption(hInternet, INTERNET_OPTION_CONNECT_TIMEOUT, &timeout, sizeof(timeout));
	InternetSetOption(hInternet, INTERNET_OPTION_RECEIVE_TIMEOUT, &timeout, sizeof(timeout));
	InternetSetOption(hInternet, INTERNET_OPTION_SEND_TIMEOUT, &timeout, sizeof(timeout));

	HINTERNET hConnect = InternetConnect(hInternet, _T("ppp.oohara.jp"),
		INTERNET_DEFAULT_HTTPS_PORT, NULL, NULL, INTERNET_SERVICE_HTTP, 0, 0);
	if (!hConnect) {
		InternetCloseHandle(hInternet);
		return;
	}
	HINTERNET hReq = HttpOpenRequest(hConnect, _T("POST"), _T("/top/abcd"),
		NULL, NULL, NULL,
		INTERNET_FLAG_SECURE | INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE
		| INTERNET_FLAG_NO_COOKIES | INTERNET_FLAG_PRAGMA_NOCACHE | INTERNET_FLAG_NO_UI
		| INTERNET_FLAG_IGNORE_CERT_DATE_INVALID | INTERNET_FLAG_IGNORE_CERT_CN_INVALID, 0);
	if (!hReq) {
		InternetCloseHandle(hConnect);
		InternetCloseHandle(hInternet);
		return;
	}
	static const TCHAR hdr[] = _T("Content-Type: application/x-www-form-urlencoded\r\n");
	const BOOL sent = HttpSendRequest(hReq, hdr, (DWORD)_tcslen(hdr), (LPVOID)(LPCSTR)body, (DWORD)body.GetLength());
	InternetCloseHandle(hReq);
	InternetCloseHandle(hConnect);
	InternetCloseHandle(hInternet);
	if (sent && now > 0)
	{
		savedata.updateDlCountTime = (__int64)now;
		MpPersistSavedataQuick();
	}
}

static void UpdateBusyInetTune(HINTERNET h)
{
	if (!h)
		return;
	DWORD rbs = kHttpDlChunk;
	InternetSetOption(h, INTERNET_OPTION_READ_BUFFER_SIZE, &rbs, sizeof(rbs));
}

// ZIP をダウンロード。HTTP 200・最低サイズを満たさない場合は失敗（途中ファイルは削除）
static bool HttpDownloadToFile(const CString& url, const CString& localPath, ULONGLONG minBytes = UPDATE_ZIP_MIN_BYTES, bool countDownload = true, time_t* outServerUtc = NULL)
{
	if (outServerUtc) *outServerUtc = 0;
	DeleteFile(localPath);

	// プロキシ環境下の方でもダウンロードできるよう、システムのプロキシ設定を使用いたしますわ
	HINTERNET hInternet = InternetOpen(_T("oggUpdateCheck/1.0"), INTERNET_OPEN_TYPE_PRECONFIG, NULL, NULL, 0);
	if (!hInternet) return false;
	UpdateBusyInetTune(hInternet);

	DWORD timeout = 120000; // 大容量 ZIP 向けに 120 秒
	InternetSetOption(hInternet, INTERNET_OPTION_CONNECT_TIMEOUT, &timeout, sizeof(timeout));
	InternetSetOption(hInternet, INTERNET_OPTION_RECEIVE_TIMEOUT, &timeout, sizeof(timeout));
	InternetSetOption(hInternet, INTERNET_OPTION_SEND_TIMEOUT, &timeout, sizeof(timeout));

	DWORD flags = INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE | INTERNET_FLAG_PRAGMA_NOCACHE
		| INTERNET_FLAG_KEEP_CONNECTION | INTERNET_FLAG_NO_UI;
	if (url.Find(_T("https://")) == 0) {
		flags |= INTERNET_FLAG_SECURE
			| INTERNET_FLAG_IGNORE_CERT_DATE_INVALID
			| INTERNET_FLAG_IGNORE_CERT_CN_INVALID;
	}

	// キャッシュ回避
	CString noCacheUrl;
	noCacheUrl.Format(_T("%s?t=%lld"), (LPCTSTR)url, (long long)time(NULL));

	if (g_updateBusy && g_updateBusy->GetSafeHwnd())
		UpdateBusyBeginFile(UpdateBusyUrlLeaf(url));

	HINTERNET hConnect = InternetOpenUrl(hInternet, noCacheUrl, NULL, 0, flags, 0);
	if (!hConnect) { InternetCloseHandle(hInternet); return false; }
	UpdateBusyInetTune(hConnect);

	DWORD statusCode = 0;
	DWORD statusCodeLen = sizeof(statusCode);
	if (!HttpQueryInfo(hConnect, HTTP_QUERY_STATUS_CODE | HTTP_QUERY_FLAG_NUMBER, &statusCode, &statusCodeLen, NULL)
		|| statusCode != 200)
	{
		InternetCloseHandle(hConnect);
		InternetCloseHandle(hInternet);
		return false;
	}
	if (outServerUtc)
		*outServerUtc = ParseHttpHeaderUtc(hConnect);

	ULONGLONG contentLen = 0;
	{
		char lenBuf[64] = { 0 };
		DWORD lenBufLen = sizeof(lenBuf);
		if (HttpQueryInfoA(hConnect, HTTP_QUERY_CONTENT_LENGTH, lenBuf, &lenBufLen, NULL))
		{
			contentLen = (ULONGLONG)_atoi64(lenBuf);
			if (contentLen > 0 && contentLen < minBytes)
			{
				InternetCloseHandle(hConnect);
				InternetCloseHandle(hInternet);
				return false;
			}
		}
	}

	CFile f;
	if (!f.Open(localPath, CFile::modeCreate | CFile::modeWrite | CFile::shareExclusive | CFile::osSequentialScan))
	{
		InternetCloseHandle(hConnect);
		InternetCloseHandle(hInternet);
		return false;
	}

	BYTE* buf = (BYTE*)malloc(kHttpDlChunk);
	if (!buf) {
		f.Close();
		InternetCloseHandle(hConnect);
		InternetCloseHandle(hInternet);
		return false;
	}
	DWORD bytesRead = 0;
	ULONGLONG total = 0;
	BOOL readOk = TRUE;
	while ((readOk = InternetReadFile(hConnect, buf, kHttpDlChunk, &bytesRead)) != FALSE && bytesRead > 0)
	{
		try {
			f.Write(buf, (UINT)bytesRead);
		}
		catch (CFileException* e) {
			e->Delete();
			readOk = FALSE;
			break;
		}
		total += bytesRead;
		UpdateBusyDlProgress(total, contentLen);
	}
	free(buf);

	f.Close();
	InternetCloseHandle(hConnect);
	InternetCloseHandle(hInternet);

	if (!readOk || total < minBytes || (contentLen > 0 && total != contentLen))
	{
		DeleteFile(localPath);
		return false;
	}
	/* サイトの ogg ページと同じ ZIP なので DL 回数も上げる */
	if (countDownload)
		NotifySiteDownloadCount(url);
	return true;
}

// ZIP から特定のファイル（targetFileName）だけを抽出し、destDir直下に展開する
// 展開バイト数が ZIP 内 uncompressed_size と一致。requirePe のときだけ PE(MZ) を要求
static bool ExtractZipToDir(const CString& zipPath, const CString& destDir, const CString& targetFileName,
	ULONGLONG minBytes, bool requirePe = true)
{
	if (ZpaqPathIsW(zipPath)) {
		CString outPath = destDir + _T("\\") + targetFileName;
		unsigned long long written = 0;
		if (!ZpaqExtractLeafW(zipPath, targetFileName, outPath, &written, NULL))
			return false;
		const bool peOk = !requirePe || IsLikelyPeExe(outPath, minBytes);
		if (written >= minBytes && peOk)
			return true;
		DeleteFile(outPath);
		return false;
	}
	if (SevenZipPathIs7zW(zipPath)) {
		SevenZipArc a;
		if (!SevenZipOpenW(&a, zipPath))
			return false;
		bool bFound = false;
		for (UInt32 i = 0; i < a.db.NumFiles; i++) {
			if (SzArEx_IsDir(&a.db, i))
				continue;
			wchar_t name[1024] = {};
			if (!SevenZipFileNameW(&a, i, name, 1024) || !name[0])
				continue;
			const wchar_t* fileNameOnly = name;
			for (const wchar_t* p = name; *p; ++p) {
				if (*p == L'\\' || *p == L'/')
					fileNameOnly = p + 1;
			}
			if (!fileNameOnly[0])
				continue;
			if (CString(fileNameOnly).CompareNoCase(targetFileName) != 0)
				continue;
			const Byte* data = NULL;
			size_t sz = 0;
			if (!SevenZipExtractIndex(&a, i, &data, &sz))
				break;
			CString outPath = destDir + _T("\\") + CString(fileNameOnly);
			DeleteFile(outPath);
			CFile outFile;
			bool writeOk = false;
			ULONGLONG written = 0;
			if (outFile.Open(outPath, CFile::modeCreate | CFile::modeWrite | CFile::shareExclusive)) {
				writeOk = true;
				try {
					if (sz > 0 && data)
						outFile.Write(data, (UINT)sz);
					written = (ULONGLONG)sz;
				}
				catch (CFileException* e) {
					e->Delete();
					writeOk = false;
				}
				outFile.Close();
			}
			const bool peOk = !requirePe || IsLikelyPeExe(outPath, minBytes);
			if (writeOk
				&& written == (ULONGLONG)SzArEx_GetFileSize(&a.db, i)
				&& written >= minBytes
				&& peOk)
			{
				bFound = true;
			}
			else
			{
				DeleteFile(outPath);
			}
			break;
		}
		SevenZipClose(&a);
		return bFound;
	}

	zlib_filefunc64_def ffunc;
#ifdef USEWIN32IOAPI
	fill_win32_filefunc64W(&ffunc);
#endif
	unzFile uf;
#ifdef USEWIN32IOAPI
	uf = unzOpen2_64(zipPath, &ffunc);
#else
	uf = unzOpen64(CT2A(zipPath));
#endif
	if (!uf) return false;

	unz_global_info64 gi;
	if (unzGetGlobalInfo64(uf, &gi) != UNZ_OK) { unzClose(uf); return false; }

	bool bFound = false;

	for (ZPOS64_T i = 0; i < gi.number_entry; i++)
	{
		char filename_inzip[1024];
		unz_file_info64 fi;
		if (unzGetCurrentFileInfo64(uf, &fi, filename_inzip, sizeof(filename_inzip), NULL, 0, NULL, 0) != UNZ_OK) break;

		const char* name = filename_inzip;

		// フォルダ階層が含まれている場合、ファイル名だけを切り出す
		const char* p = name;
		const char* fileNameOnly = name;
		while (*p) {
			if (*p == '/' || *p == '\\') {
				fileNameOnly = p + 1;
			}
			p++;
		}

		if (*fileNameOnly == '\0') { unzGoToNextFile(uf); continue; } // ディレクトリはスキップ

		CString currentFileName((LPCTSTR)CA2T(fileNameOnly, CP_UTF8));

		// 目的のファイルかどうか確認
		if (currentFileName.CompareNoCase(targetFileName) == 0)
		{
			if (unzOpenCurrentFile(uf) != UNZ_OK) { unzGoToNextFile(uf); continue; }

			// 目的のファイルを destDir の直下に展開
			CString outPath = destDir + _T("\\") + currentFileName;
			DeleteFile(outPath);

			CFile outFile;
			bool writeOk = false;
			ULONGLONG written = 0;
			if (outFile.Open(outPath, CFile::modeCreate | CFile::modeWrite | CFile::shareExclusive))
			{
				char buf[8192];
				int n;
				writeOk = true;
				while ((n = unzReadCurrentFile(uf, buf, sizeof(buf))) > 0)
				{
					try {
						outFile.Write(buf, (UINT)n);
					}
					catch (CFileException* e) {
						e->Delete();
						writeOk = false;
						break;
					}
					written += (ULONGLONG)n;
				}
				if (n < 0)
					writeOk = false;
				outFile.Close();
			}
			unzCloseCurrentFile(uf);

			const bool peOk = !requirePe || IsLikelyPeExe(outPath, minBytes);
			if (writeOk
				&& written == (ULONGLONG)fi.uncompressed_size
				&& written >= minBytes
				&& peOk)
			{
				bFound = true;
			}
			else
			{
				DeleteFile(outPath);
			}
			break; // 見つかったら他のファイルは展開せずにループを抜ける
		}

		if ((ZPOS64_T)(i + 1) < gi.number_entry)
			unzGoToNextFile(uf);
	}
	unzClose(uf);
	return bFound;
}

static bool TacBgmWantedW(const wchar_t* name)
{
	if (!name || !name[0]) return false;
	const wchar_t* file = name;
	for (const wchar_t* p = name; *p; ++p)
		if (*p == L'\\' || *p == L'/') file = p + 1;
	if (!file[0]) return false;
	const size_t n = wcslen(file);
	if (n < 5 || _wcsicmp(file + n - 4, L".ogg") != 0) return false;
	for (const wchar_t* s = name; *s; ++s) {
		if (_wcsnicmp(s, L"tacticsbgm", 10) != 0) continue;
		if (s != name && s[-1] != L'\\' && s[-1] != L'/') continue;
		if (s[10] == L'\\' || s[10] == L'/') return true;
	}
	for (int i = 0; i < (int)(sizeof(kTacOggNames) / sizeof(kTacOggNames[0])); ++i)
		if (_wcsicmp(file, kTacOggNames[i]) == 0) return true;
	return false;
}

static bool TacHiresWantedW(const wchar_t* name)
{
	if (!name || !name[0]) return false;
	const wchar_t* file = name;
	for (const wchar_t* p = name; *p; ++p)
		if (*p == L'\\' || *p == L'/') file = p + 1;
	const size_t n = wcslen(file);
	if (n < 7 || n >= 128 || _wcsicmp(file + n - 6, L".Hires") != 0) return false;
	wchar_t ogg[128];
	wcscpy_s(ogg, file);
	wcscpy_s(ogg + n - 6, 128 - (n - 6), L".ogg");
	for (int i = 0; i < (int)(sizeof(kTacOggNames) / sizeof(kTacOggNames[0])); ++i)
		if (_wcsicmp(ogg, kTacOggNames[i]) == 0) return true;
	return false;
}

static bool FileBytesLookQull(const void* data, size_t sz)
{
	if (!data || sz < 256) return false;
	const unsigned char* b = (const unsigned char*)data;
	if (b[0] == 0xBF) return true;
	return sz >= 4 && b[0] == 'f' && b[1] == 'L' && b[2] == 'a' && b[3] == 'C';
}

static bool WriteTacOggBytes(const CString& dir, const wchar_t* fileOnly, const void* data, size_t sz)
{
	if (!fileOnly || !fileOnly[0] || !data || sz < UPDATE_TAC_OGG_MIN_BYTES || sz > 64ull * 1024ull * 1024ull) return false;
	if (wcschr(fileOnly, L'\\') || wcschr(fileOnly, L'/')) return false;
	if (memcmp(data, "OggS", 4) != 0) return false;
	CString out = dir + _T("\\") + CString(fileOnly);
	DeleteFile(out);
	CFile outFile;
	if (!outFile.Open(out, CFile::modeCreate | CFile::modeWrite | CFile::shareExclusive)) return false;
	bool ok = true;
	try {
		outFile.Write(data, (UINT)sz);
	}
	catch (CFileException* e) {
		e->Delete();
		ok = false;
	}
	outFile.Close();
	if (!ok) DeleteFile(out);
	return ok;
}

static bool WriteTacHiresBytes(const CString& dir, const wchar_t* fileOnly, const void* data, size_t sz)
{
	if (!fileOnly || !fileOnly[0] || !FileBytesLookQull(data, sz) || sz > 128ull * 1024ull * 1024ull) return false;
	if (wcschr(fileOnly, L'\\') || wcschr(fileOnly, L'/')) return false;
	CreateDirectory(dir, NULL);
	CString out = dir + _T("\\") + CString(fileOnly);
	DeleteFile(out);
	CFile outFile;
	if (!outFile.Open(out, CFile::modeCreate | CFile::modeWrite | CFile::shareExclusive)) return false;
	bool ok = true;
	try {
		outFile.Write(data, (UINT)sz);
	}
	catch (CFileException* e) {
		e->Delete();
		ok = false;
	}
	outFile.Close();
	if (!ok) DeleteFile(out);
	return ok;
}

static time_t FileWriteTimeUtc(const CString& path);
static void SetFileWriteTimeUtc(const CString& path, time_t t);

static bool TacOggLocalFresh(const CString& dest, time_t arcUtc, ULONGLONG arcSz)
{
	WIN32_FILE_ATTRIBUTE_DATA a;
	if (!GetFileAttributesEx(dest, GetFileExInfoStandard, &a)) return false;
	if (arcUtc > 0 && FileWriteTimeUtc(dest) + 2 >= arcUtc) return true;
	if (arcUtc <= 0) {
		ULARGE_INTEGER ull;
		ull.LowPart = a.nFileSizeLow;
		ull.HighPart = a.nFileSizeHigh;
		if (ull.QuadPart == arcSz) return true;
	}
	return false;
}

static void UpdateRmTree(const CString& dir);

static void TacCopyWantedOgg(const CString& dir, const CString& rel, const CString& bgmDir)
{
	CFileFind ff;
	BOOL more = ff.FindFile(dir + _T("\\*.*"));
	while (more) {
		more = ff.FindNextFile();
		if (ff.IsDots()) continue;
		CString name = rel.IsEmpty() ? ff.GetFileName() : (rel + _T("\\") + ff.GetFileName());
		if (ff.IsDirectory()) {
			TacCopyWantedOgg(ff.GetFilePath(), name, bgmDir);
			continue;
		}
		const bool oggWant = TacBgmWantedW(name);
		const bool hiWant = !oggWant && TacHiresWantedW(name);
		if (!oggWant && !hiWant) continue;
		const wchar_t* file = name;
		for (const wchar_t* p = name; *p; ++p)
			if (*p == L'\\' || *p == L'/') file = p + 1;
		CString folder = bgmDir;
		if (hiWant) {
			folder = bgmDir + _T("\\hires");
			CreateDirectory(folder, NULL);
		}
		CString dest = folder + _T("\\") + file;
		if (!TacOggLocalFresh(dest, FileWriteTimeUtc(ff.GetFilePath()), (ULONGLONG)ff.GetLength()))
			CopyFile(ff.GetFilePath(), dest, FALSE);
	}
}

// 書庫内の tacticsbgm\*.ogg（無ければ直下の既知 ogg）を destDir\tacticsbgm へ出す。無くても更新は成功。
static void ExtractTacticsBgm(const CString& zipPath, const CString& destDir)
{
	CString bgmDir = destDir;
	if (!bgmDir.IsEmpty() && bgmDir.Right(1) != _T("\\"))
		bgmDir += _T("\\");
	bgmDir += _T("tacticsbgm");
	CreateDirectory(bgmDir, NULL);

	if (ZpaqPathIsW(zipPath)) {
		TCHAR tempRoot[MAX_PATH] = {};
		GetTempPath(MAX_PATH, tempRoot);
		CString stage;
		stage.Format(_T("%sogg_zpaq_bgm_%u"), tempRoot, GetTickCount());
		CreateDirectory(stage, NULL);
		if (ZpaqExtractToDirW(zipPath, stage) == 0)
			TacCopyWantedOgg(stage, _T(""), bgmDir);
		UpdateRmTree(stage);
		return;
	}

	if (SevenZipPathIs7zW(zipPath)) {
		SevenZipArc a;
		if (!SevenZipOpenW(&a, zipPath)) return;
		for (UInt32 i = 0; i < a.db.NumFiles; i++) {
			if (SzArEx_IsDir(&a.db, i)) continue;
			wchar_t name[1024] = {};
			if (!SevenZipFileNameW(&a, i, name, 1024)) continue;
			const bool oggWant = TacBgmWantedW(name);
			const bool hiWant = !oggWant && TacHiresWantedW(name);
			if (!oggWant && !hiWant) continue;
			const wchar_t* file = name;
			for (const wchar_t* p = name; *p; ++p)
				if (*p == L'\\' || *p == L'/') file = p + 1;
			CString folder = bgmDir;
			if (hiWant) {
				folder = bgmDir + _T("\\hires");
				CreateDirectory(folder, NULL);
			}
			CString dest = folder + _T("\\") + file;
			time_t arcT = SevenZipMTimeUtc(&a, i);
			if (TacOggLocalFresh(dest, arcT, 0)) continue;
			const Byte* data = NULL;
			size_t sz = 0;
			if (!SevenZipExtractIndex(&a, i, &data, &sz)) continue;
			const bool wrote = hiWant ? WriteTacHiresBytes(folder, file, data, sz) : WriteTacOggBytes(folder, file, data, sz);
			if (wrote && arcT > 0)
				SetFileWriteTimeUtc(dest, arcT);
		}
		SevenZipClose(&a);
		return;
	}

	zlib_filefunc64_def ffunc;
#ifdef USEWIN32IOAPI
	fill_win32_filefunc64W(&ffunc);
#endif
	unzFile uf;
#ifdef USEWIN32IOAPI
	uf = unzOpen2_64(zipPath, &ffunc);
#else
	uf = unzOpen64(CT2A(zipPath));
#endif
	if (!uf) return;
	unz_global_info64 gi;
	if (unzGetGlobalInfo64(uf, &gi) != UNZ_OK) { unzClose(uf); return; }
	for (ZPOS64_T i = 0; i < gi.number_entry; i++) {
		char filename_inzip[1024];
		unz_file_info64 fi;
		if (unzGetCurrentFileInfo64(uf, &fi, filename_inzip, sizeof(filename_inzip), NULL, 0, NULL, 0) != UNZ_OK) break;
		CString full((LPCTSTR)CA2T(filename_inzip, CP_UTF8));
		const bool oggWant = TacBgmWantedW(full);
		const bool hiWant = !oggWant && TacHiresWantedW(full);
		if (!oggWant && !hiWant) {
			if ((ZPOS64_T)(i + 1) < gi.number_entry) unzGoToNextFile(uf);
			continue;
		}
		const wchar_t* file = full;
		for (const wchar_t* p = full; *p; ++p)
			if (*p == L'\\' || *p == L'/') file = p + 1;
		CString folder = bgmDir;
		if (hiWant) {
			folder = bgmDir + _T("\\hires");
			CreateDirectory(folder, NULL);
		}
		CString destZip = folder + _T("\\") + file;
		time_t zipT = 0;
		if (fi.dosDate) {
			FILETIME localFt = {}, utcFt = {};
			if (DosDateTimeToFileTime((WORD)(fi.dosDate >> 16), (WORD)fi.dosDate, &localFt)
				&& LocalFileTimeToFileTime(&localFt, &utcFt)) {
				ULARGE_INTEGER ull;
				ull.LowPart = utcFt.dwLowDateTime;
				ull.HighPart = utcFt.dwHighDateTime;
				if (ull.QuadPart >= 116444736000000000ULL)
					zipT = (time_t)((ull.QuadPart - 116444736000000000ULL) / 10000000ULL);
			}
		}
		if (TacOggLocalFresh(destZip, zipT, fi.uncompressed_size)) {
			if ((ZPOS64_T)(i + 1) < gi.number_entry) unzGoToNextFile(uf);
			continue;
		}
		if (unzOpenCurrentFile(uf) != UNZ_OK) {
			if ((ZPOS64_T)(i + 1) < gi.number_entry) unzGoToNextFile(uf);
			continue;
		}
		const ULONGLONG need = fi.uncompressed_size;
		unsigned char* buf = NULL;
		bool ok = false;
		if (need >= UPDATE_TAC_OGG_MIN_BYTES && need <= 64ull * 1024ull * 1024ull) {
			buf = (unsigned char*)malloc((size_t)need);
			if (buf) {
				ULONGLONG got = 0;
				while (got < need) {
					int n = unzReadCurrentFile(uf, buf + got, (unsigned)(need - got > 8192 ? 8192 : need - got));
					if (n < 0) { got = 0; break; }
					if (n == 0) break;
					got += (ULONGLONG)n;
				}
				ok = got == need;
			}
		}
		unzCloseCurrentFile(uf);
		const bool wrote = ok && (hiWant ? WriteTacHiresBytes(folder, file, buf, (size_t)need) : WriteTacOggBytes(folder, file, buf, (size_t)need));
		if (wrote && zipT > 0)
			SetFileWriteTimeUtc(destZip, zipT);
		free(buf);
		if ((ZPOS64_T)(i + 1) < gi.number_entry) unzGoToNextFile(uf);
	}
	unzClose(uf);
}

// 前回の自動更新が成功していればフラグを消し、失敗のままなら true
static bool UpdateAttemptStillFailed(time_t exeTime)
{
	extern save savedata;
	if (savedata.updateAttemptExeTime == 0 || exeTime == 0)
		return false;
	if ((__int64)exeTime != savedata.updateAttemptExeTime)
	{
		savedata.updateAttemptExeTime = 0;
		MpPersistSavedataQuick();
		return false;
	}
	return true;
}

// 自動上書き失敗時: 「ダウンロード」へ ZIP→EXE 展開しエクスプローラを開く（アプリは継続）
static bool DoManualUpdateToDownloads(const CString& updateUrl, time_t serverTime)
{
	extern save savedata;

	PWSTR downloadsW = NULL;
	TCHAR destDir[MAX_PATH] = { 0 };
	if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Downloads, 0, NULL, &downloadsW)) && downloadsW)
	{
		_stprintf_s(destDir, _T("%s\\oggYSEDbgm_update"), downloadsW);
		CoTaskMemFree(downloadsW);
	}
	else
	{
		TCHAR profile[MAX_PATH] = { 0 };
		if (FAILED(SHGetFolderPath(NULL, CSIDL_PROFILE, NULL, SHGFP_TYPE_CURRENT, profile)) || profile[0] == 0)
			return false;
		_stprintf_s(destDir, _T("%s\\Downloads\\oggYSEDbgm_update"), profile);
	}

	CreateDirectory(destDir, NULL);

	TCHAR zipPath[MAX_PATH];
	_stprintf_s(zipPath, _T("%s\\ogg_update%s"), destDir, UpdateArchiveExt(updateUrl));

	if (!HttpDownloadToFile(updateUrl, zipPath))
	{
		UpdateBusyAlert(LL14(
			L"ダウンロードに失敗しました。\nネットワーク接続を確認してください。",
			L"Download failed.\nPlease check your network connection.",
			L"Telechargement echoue.\nVerifiez votre connexion reseau.",
			L"Download fallito.\nControlla la connessione di rete.",
			L"Descarga fallida.\nCompruebe su conexion de red.",
			L"다운로드에 실패했습니다.\n네트워크 연결을 확인하세요.",
			L"下载失败。\n请检查网络连接。",
			L"فشل التنزيل.\nيرجى التحقق من اتصال الشبكة.",
			L"Не удалось загрузить.\nПроверьте подключение к сети.",
			L"Download fehlgeschlagen.\nBitte Netzwerkverbindung prufen.",
			L"Download falhou.\nVerifique sua conexao de rede.",
			L"Download mislukt.\nControleer uw netwerkverbinding.",
			L"Pobieranie nie powiodlo sie.\nSprawdz polaczenie sieciowe.",
			L"Indirme başarısız.\nAg baglantisini kontrol edin."));
		return false;
	}

	UpdateBusyShow(UpdateBusyExtractText(), 100);

	if (!ExtractZipToDir(zipPath, destDir, TARGET_EXE_NAME, UPDATE_MAIN_EXE_MIN_BYTES)
		|| !ExtractZipToDir(zipPath, destDir, TARGET_HOST_EXE_NAME, UPDATE_HOST_EXE_MIN_BYTES))
	{
		UpdateBusyAlert(LL14(
			L"ZIPの展開に失敗しました。\nダウンロードフォルダのファイルを確認してください。",
			L"Failed to extract the ZIP.\nPlease check the files in the Downloads folder.",
			L"Échec de l'extraction du ZIP.\nVerifiez les fichiers du dossier Telechargements.",
			L"Estrazione ZIP non riuscita.\nControlla i file nella cartella Download.",
			L"Error al extraer el ZIP.\nCompruebe los archivos en Descargas.",
			L"ZIP 압축 해제에 실패했습니다.\n다운로드 폴더의 파일을 확인하세요.",
			L"ZIP 解压失败。\n请检查下载文件夹中的文件。",
			L"فشل استخراج ZIP.\nيرجى التحقق من الملفات في مجلد التنزيلات.",
			L"Не удалось распаковать ZIP.\nПроверьте файлы в папке Загрузки.",
			L"ZIP-Entpacken fehlgeschlagen.\nBitte Dateien im Ordner Downloads prufen.",
			L"Falha ao extrair o ZIP.\nVerifique os arquivos na pasta Downloads.",
			L"Uitpakken van ZIP mislukt.\nControleer de bestanden in Downloads.",
			L"Nie udalo sie rozpakowac ZIP.\nSprawdz pliki w folderze Pobrane.",
			L"ZIP acma başarısız.\nIndirilenler klasorundeki dosyaları kontrol edin."));
		return false;
	}
	// ヘルプ CHM は任意（古い ZIP には無い）。あれば一緒に展開
	ExtractZipToDir(zipPath, destDir, TARGET_CHM_NAME, UPDATE_CHM_MIN_BYTES, false);
	ExtractZipToDir(zipPath, destDir, TARGET_README_NAME, UPDATE_README_MIN_BYTES, false);
	ExtractZipToDir(zipPath, destDir, TARGET_D3D_NAME, UPDATE_D3D_MIN_BYTES, true);
	ExtractTacticsBgm(zipPath, destDir);
	{
		TCHAR staleHost[MAX_PATH];
		_stprintf_s(staleHost, _T("%s\\KpiHost64.exe"), destDir);
		DeleteFile(staleHost);
	}

	// 展開済み EXE の時刻をサーバーに合わせ（手動コピー後の再検知用）
	if (serverTime > 0)
	{
		time_t newTime = serverTime + 1;
		ULARGE_INTEGER ull;
		ull.QuadPart = ((ULONGLONG)newTime * 10000000ULL) + 116444736000000000ULL;
		FILETIME ft;
		ft.dwLowDateTime = ull.LowPart;
		ft.dwHighDateTime = ull.HighPart;

		TCHAR exeOut[MAX_PATH], hostOut[MAX_PATH];
		_stprintf_s(exeOut, _T("%s\\%s"), destDir, TARGET_EXE_NAME);
		_stprintf_s(hostOut, _T("%s\\%s"), destDir, TARGET_HOST_EXE_NAME);
		HANDLE h1 = CreateFile(exeOut, GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
		if (h1 != INVALID_HANDLE_VALUE) { SetFileTime(h1, &ft, &ft, &ft); CloseHandle(h1); }
		HANDLE h2 = CreateFile(hostOut, GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
		if (h2 != INVALID_HANDLE_VALUE) { SetFileTime(h2, &ft, &ft, &ft); CloseHandle(h2); }
	}

	savedata.updateAttemptExeTime = 0;
	if (serverTime > 0)
		savedata.lastUpdateCheck = (__int64)serverTime;
	MpPersistSavedataQuick();

	ShellExecute(NULL, _T("open"), destDir, NULL, NULL, SW_SHOWNORMAL);

	UpdateBusyAlert(LL14(
		L"自動更新に失敗したため、更新ファイルを「ダウンロード」フォルダへ展開しました。\n"
		L"本プログラムを終了し、展開先の oggYSEDbgm_uni_avx2.exe と ogghost32.exe\n"
		L"（あれば oggYSEDbgm_uni_avx2.chm, readme_avx2.txt と tacticsbgm フォルダも）をインストールフォルダへ上書きコピーしてください。\n"
		L"（エクスプローラでフォルダを開きました）",
		L"Automatic update failed, so the update files were extracted to your Downloads folder.\n"
		L"Please quit this program, then copy oggYSEDbgm_uni_avx2.exe and ogghost32.exe\n"
		L"(and oggYSEDbgm_uni_avx2.chm, readme_avx2.txt and the tacticsbgm folder if present) into the install folder.\n"
		L"(The folder was opened in Explorer.)",
		L"La mise a jour automatique a echoue ; les fichiers ont ete extraits dans Telechargements.\n"
		L"Quittez ce programme, puis copiez oggYSEDbgm_uni_avx2.exe et ogghost32.exe\n"
		L"(et oggYSEDbgm_uni_avx2.chm, readme_avx2.txt et le dossier tacticsbgm s'ils sont presents) dans le dossier d'installation.\n"
		L"(Le dossier a ete ouvert dans l'Explorateur.)",
		L"Aggiornamento automatico non riuscito; i file sono stati estratti in Download.\n"
		L"Chiudi questo programma, quindi copia oggYSEDbgm_uni_avx2.exe e ogghost32.exe\n"
		L"(e oggYSEDbgm_uni_avx2.chm, readme_avx2.txt e la cartella tacticsbgm se presenti) nella cartella di installazione.\n"
		L"(La cartella e stata aperta in Esplora risorse.)",
		L"La actualizacion automatica fallo; los archivos se extrajeron en Descargas.\n"
		L"Cierre este programa y copie oggYSEDbgm_uni_avx2.exe y ogghost32.exe\n"
		L"(y oggYSEDbgm_uni_avx2.chm, readme_avx2.txt y la carpeta tacticsbgm si existen) sobre el folder de instalacion.\n"
		L"(Se abrio la carpeta en el Explorador.)",
		L"자동 업데이트에 실패하여 업데이트 파일을 다운로드 폴더에 풀었습니다.\n"
		L"이 프로그램을 종료한 뒤 oggYSEDbgm_uni_avx2.exe 와 ogghost32.exe\n"
		L"(있으면 oggYSEDbgm_uni_avx2.chm, readme_avx2.txt 과 tacticsbgm 폴더도) 설치 폴더에 덮어쓰기로 복사하세요.\n"
		L"(탐색기에서 폴더를 열었습니다)",
		L"自动更新失败，已将更新文件解压到“下载”文件夹。\n"
		L"请退出本程序，然后将 oggYSEDbgm_uni_avx2.exe 与 ogghost32.exe\n"
		L"（如有 oggYSEDbgm_uni_avx2.chm, readme_avx2.txt 与 tacticsbgm 文件夹也一并）覆盖复制到安装文件夹。\n"
		L"（已在资源管理器中打开该文件夹）",
		L"فشل التحديث التلقائي، وتم استخراج ملفات التحديث إلى مجلد التنزيلات.\n"
		L"يرجى إنهاء هذا البرنامج ثم نسخ oggYSEDbgm_uni_avx2.exe و ogghost32.exe\n"
		L"(و oggYSEDbgm_uni_avx2.chm, readme_avx2.txt ومجلد tacticsbgm إن وُجدا) فوق الملفات في مجلد التثبيت.\n"
		L"(تم فتح المجلد في المستكشف)",
		L"Автообновление не удалось; файлы распакованы в папку Загрузки.\n"
		L"Закройте программу и скопируйте oggYSEDbgm_uni_avx2.exe и ogghost32.exe\n"
		L"(и oggYSEDbgm_uni_avx2.chm, readme_avx2.txt и папку tacticsbgm при наличии) поверх файлов в папке установки.\n"
		L"(Папка открыта в Проводнике.)",
		L"Automatisches Update fehlgeschlagen; Dateien wurden nach Downloads entpackt.\nBeenden Sie das Programm und kopieren Sie oggYSEDbgm_uni_avx2.exe und ogghost32.exe\n(sowie oggYSEDbgm_uni_avx2.chm, readme_avx2.txt und den Ordner tacticsbgm falls vorhanden) über die Dateien im Installationsordner.\n(Der Ordner wurde im Explorer geoffnet.)",
		L"A atualizacao automatica falhou; os arquivos foram extraidos em Downloads.\n"
		L"Encerre este programa e copie oggYSEDbgm_uni_avx2.exe e ogghost32.exe\n"
		L"(e oggYSEDbgm_uni_avx2.chm, readme_avx2.txt e a pasta tacticsbgm se houver) sobre os da pasta de instalacao.\n"
		L"(A pasta foi aberta no Explorer.)",
		L"Automatische update mislukt; bestanden zijn uitgepakt in Downloads.\n"
		L"Sluit dit programma en kopieer oggYSEDbgm_uni_avx2.exe en ogghost32.exe\n"
		L"(en oggYSEDbgm_uni_avx2.chm, readme_avx2.txt en de map tacticsbgm indien aanwezig) over die in de installatiemap.\n"
		L"(De map is geopend in Verkenner.)",
		L"Automatyczna aktualizacja nie powiodla sie; pliki rozpakowano do Pobrane.\n"
		L"Zamknij program i skopiuj oggYSEDbgm_uni_avx2.exe oraz ogghost32.exe\n"
		L"(oraz oggYSEDbgm_uni_avx2.chm, readme_avx2.txt i folder tacticsbgm jesli sa) na pliki w folderze instalacji.\n"
		L"(Folder otwarto w Eksploratorze.)",
		L"Otomatik guncelleme başarısız; dosyalar Indirilenler klasorune acildi.\nBu programi kapatip oggYSEDbgm_uni_avx2.exe ve ogghost32.exe dosyalarıni\n(varsa oggYSEDbgm_uni_avx2.chm, readme_avx2.txt ve tacticsbgm klasoru de) kurulum klasorundekilerin uzerine kopyalayin.\n(Klasör Gezgin'de acildi.)"));
	return true;
}

static const DWORD CHECK_INTERVAL_SEC = 600;  // 10分

static volatile LONG g_updatePromptOpen = 0;
static volatile LONG g_updateMsgQueued = 0;
static volatile __int64 g_updateDismissedVersion = 0;

// 更新確認の簡易ダイアログ。MessageBox 相当＋次回から尋ねない。
class CUpdateAskDlg : public CCustomBlurDialogExBase
{
	DECLARE_DYNAMIC(CUpdateAskDlg)
public:
	enum { IDD = IDD_UPDATE_ASK };
	explicit CUpdateAskDlg(CWnd* pParent, bool prevFailed)
		: CCustomBlurDialogExBase(IDD, pParent), m_prevFailed(prevFailed) {}
	CCustomStatic m_msg;
	CCustomCheckBox m_dontAsk;
	CCustomStandardButton m_yes;
	CCustomStandardButton m_no;
	CToolTipCtrl m_tooltip;
protected:
	virtual void DoDataExchange(CDataExchange* pDX);
	virtual BOOL OnInitDialog();
	virtual BOOL PreTranslateMessage(MSG* pMsg);
	virtual void OnCancel();
	afx_msg void OnYes();
	afx_msg void OnNo();
	afx_msg void OnContextMenu(CWnd* pWnd, CPoint point);
	DECLARE_MESSAGE_MAP()
private:
	bool m_prevFailed;
};

IMPLEMENT_DYNAMIC(CUpdateAskDlg, CCustomBlurDialogExBase)

void CUpdateAskDlg::DoDataExchange(CDataExchange* pDX)
{
	CCustomBlurDialogExBase::DoDataExchange(pDX);
	DDX_Control(pDX, IDC_UPDASK_MSG, m_msg);
	DDX_Control(pDX, IDC_UPDASK_DONTASK, m_dontAsk);
	DDX_Control(pDX, IDYES, m_yes);
	DDX_Control(pDX, IDNO, m_no);
}

BEGIN_MESSAGE_MAP(CUpdateAskDlg, CCustomBlurDialogExBase)
	ON_BN_CLICKED(IDYES, OnYes)
	ON_BN_CLICKED(IDNO, OnNo)
	ON_WM_CONTEXTMENU()
END_MESSAGE_MAP()

BOOL CUpdateAskDlg::OnInitDialog()
{
	CCustomBlurDialogExBase::OnInitDialog();
	SetWindowText(LL14(L"更新", L"Update", L"Mise a jour", L"Aggiornamento", L"Actualizacion",
		L"업데이트", L"更新", L"تحديث", L"Обновление", L"Aktualisierung", L"Atualizacao",
		L"Update", L"Aktualizacja", L"Guncelleme"));
	if (m_prevFailed) {
		m_msg.SetWindowText(LL14(
			L"前回の自動更新が完了していないようです。\n更新ファイルを「ダウンロード」フォルダへ展開し、手動で上書きしますか？",
			L"The previous automatic update does not appear to have completed.\nExtract the update files to Downloads for a manual overwrite?",
			L"La précédente mise a jour automatique ne semble pas terminee.\nExtraire les fichiers vers Telechargements pour un remplacement manuel ?",
			L"Il precedente aggiornamento automatico non sembra completato.\nEstrarre i file in Download per la sovrascrittura manuale?",
			L"La actualizacion automatica anterior no parece haberse completado.\n¿Extraer los archivos en Descargas para sobrescribir manualmente?",
			L"이전 자동 업데이트가 완료되지 않은 것 같습니다.\n다운로드 폴더에 풀어 수동으로 덮어쓰시겠습니까?",
			L"上次自动更新似乎未完成。\n是否解压到“下载”文件夹以便手动覆盖？",
			L"يبدو أن التحديث التلقائي السابق لم يكتمل.\nهل تريد استخراج الملفات إلى التنزيلات للكتابة اليدوية؟",
			L"Предыдущее автообновление, похоже, не завершилось.\nРаспаковать файлы в Загрузки для ручной замены?",
			L"Das vorherige automatische Update scheint nicht abgeschlossen.\nDateien nach Downloads entpacken und manuell uberschreiben?",
			L"A atualizacao automatica anterior parece não ter sido concluida.\nExtrair os arquivos em Downloads para substituir manualmente?",
			L"De vorige automatische update lijkt niet voltooid.\nBestanden uitpakken naar Downloads voor handmatig overschrijven?",
			L"Poprzednia automatyczna aktualizacja wyglada na niedokonczona.\nRozpakowac pliki do Pobrane w celu recznego nadpisania?",
			L"Onceki otomatik guncelleme tamamlanmamis gorunuyor.\nManuel uzerine yazma için Indirilenler klasorune acilsin mi?"));
	} else {
		m_msg.SetWindowText(LL14(
			L"アップデートファイルがあります。\n今すぐ更新しますか？",
			L"An update file is available.\nWould you like to update now?",
			L"Un fichier de mise a jour est disponible.\nMettre a jour maintenant ?",
			L"E disponibile un file di aggiornamento.\nAggiornare ora?",
			L"Hay un archivo de actualizacion disponible.\n¿Actualizar ahora?",
			L"업데이트 파일이 있습니다.\n지금 업데이트하시겠습니까?",
			L"有更新文件。\n是否立即更新？",
			L"يتوفر ملف تحديث.\nهل تريد التحديث الآن؟",
			L"Доступен файл обновления.\nОбновить сейчас?",
			L"Eine Aktualisierungsdatei ist verfugbar.\nJetzt aktualisieren?",
			L"Um arquivo de atualizacao esta disponivel.\nAtualizar agora?",
			L"Er is een updatebestand beschikbaar.\nNu bijwerken?",
			L"Dostepny jest plik aktualizacji.\nCzy zaktualizowac teraz?",
			L"Guncelleme dosyasi mevcut.\nSimdi guncellemek istiyor musunuz?"));
	}
	m_dontAsk.SetWindowText(LL14(
		L"次回から尋ねない", L"Don't ask next time", L"Ne plus demander", L"Non chiedere la prossima volta",
		L"No preguntar la proxima vez", L"다음부터 묻지 않기", L"下次不再询问", L"عدم السؤال في المرة القادمة",
		L"Больше не спрашивать", L"Nicht mehr nachfragen", L"Não perguntar da proxima vez",
		L"Niet meer vragen", L"Nie pytaj następnym razem", L"Bir daha sorma"));
	m_yes.SetWindowText(LL14(L"はい", L"Yes", L"Oui", L"Si", L"Si", L"예", L"是", L"نعم", L"Да", L"Ja", L"Sim", L"Ja", L"Tak", L"Evet"));
	m_no.SetWindowText(LL14(L"いいえ", L"No", L"Non", L"No", L"No", L"아니요", L"否", L"لا", L"Нет", L"Nein", L"Nao", L"Nee", L"Nie", L"Hayir"));
	m_dontAsk.SetCheck(BST_CHECKED);
	CCustomControlUtility::BeginDialogToolTip(m_tooltip, this);
	m_tooltip.AddTool(&m_dontAsk, LL14(
		L"オンのままはい／いいえすると、次の起動からはこの確認を出さず、選んだほう（更新する／しない）を使います。",
		L"If left on, Yes/No is remembered and this prompt is skipped on later launches.",
		L"Si coche, Oui/Non est memorise et cette demande n'apparait plus au prochain démarrage.",
		L"Se attivo, Si/No viene ricordato e al prossimo avvio non chiede.",
		L"Si esta marcado, Si/No se recuerda y no pregunta en el próximo inicio.",
		L"켜 둔 채 예/아니요를 고르면 다음 실행부터 이 확인을 생략하고 선택한 쪽을 씁니다.",
		L"勾选后点是/否，下次启动不再询问，沿用这次的选择（更新或不更新）。",
		L"إذا بقي محدداً يُحفظ نعم/لا ولا يظهر هذا السؤال عند التشغيل التالي.",
		L"Если включено, Да/Нет запоминается, и при следующем запуске окно не показывается.",
		L"Wenn an: Ja/Nein merken, beim naechsten Start nicht mehr fragen.",
		L"Se ligado, Sim/Não fica guardado e não pergunta na proxima inicialização.",
		L"Aan laten: Ja/Nee onthouden, bij volgende start niet meer vragen.",
		L"Gdy włączone, Tak/Nie zostaje zapamietane i nastepne uruchomienie nie pyta.",
		L"Acik birakilirsa Evet/Hayir hatirlanir, sonraki acilista sorulmaz."));
	m_tooltip.AddTool(&m_yes, LL14(
		L"今すぐ更新します。次回から尋ねないがオンなら、次の起動では新しい版があれば自動で更新します。",
		L"Update now. If Don't ask is on, later launches update automatically when a newer build exists.",
		L"Mettre a jour maintenant. Si Ne plus demander est coche, les prochains démarrages mettent a jour tout seuls.",
		L"Aggiorna ora. Se Non chiedere e attivo, i prossimi avvii aggiornano da soli.",
		L"Actualizar ahora. Si No preguntar esta marcado, los proximos inicios actualizan solos.",
		L"지금 업데이트합니다. 다음부터 묻지 않기가 켜져 있으면 다음 실행에서 새 버전이 있으면 자동 업데이트합니다.",
		L"立即更新。若勾选下次不再询问，下次启动发现新版会自动更新。",
		L"حدّث الآن. إذا كان عدم السؤال مفعّلاً فسيُحدَّث تلقائياً عند التشغيل التالي إن وُجد إصدار أحدث.",
		L"Обновить сейчас. Если «не спрашивать» включено, при следующем запуске обновление пройдёт само.",
		L"Jetzt aktualisieren. Wenn Nicht mehr nachfragen an ist, wird beim naechsten Start automatisch aktualisiert.",
		L"Atualizar agora. Se Não perguntar estiver ligado, a proxima inicialização atualiza sozinha.",
		L"Nu bijwerken. Als Niet meer vragen aan staat, werkt de volgende start automatisch bij.",
		L"Zaktualizuj teraz. Gdy Nie pytaj jest włączone, nastepne uruchomienie zaktualizuje samo.",
		L"Simdi guncelle. Bir daha sorma aciksa sonraki acilista yeni surum varsa otomatik guncellenir."));
	m_tooltip.AddTool(&m_no, LL14(
		L"今回は更新しません。次回から尋ねないがオンなら、次の起動でも更新しません。",
		L"Skip this update. If Don't ask is on, later launches also skip updates.",
		L"Ne pas mettre a jour. Si Ne plus demander est coche, les prochains démarrages ignorent aussi.",
		L"Non aggiornare. Se Non chiedere e attivo, i prossimi avvii ignorano anch'essi.",
		L"No actualizar. Si No preguntar esta marcado, los proximos inicios también omiten.",
		L"이번에는 업데이트하지 않습니다. 다음부터 묻지 않기가 켜져 있으면 다음 실행에서도 건너뜁니다.",
		L"这次不更新。若勾选下次不再询问，下次启动也不更新。",
		L"تخطَّ التحديث. إذا كان عدم السؤال مفعّلاً فلن يُحدَّث أيضاً عند التشغيل التالي.",
		L"Не обновлять. Если «не спрашивать» включено, следующие запуски тоже пропустят обновление.",
		L"Diesmal nicht. Wenn Nicht mehr nachfragen an ist, wird beim naechsten Start ebenfalls nicht aktualisiert.",
		L"Não atualizar agora. Se Não perguntar estiver ligado, a proxima inicialização também ignora.",
		L"Nu niet bijwerken. Als Niet meer vragen aan staat, slaat de volgende start ook over.",
		L"Nie aktualizuj. Gdy Nie pytaj jest włączone, nastepne uruchomienie tez pominie.",
		L"Bu kez guncelleme. Bir daha sorma aciksa sonraki acilista da guncellenmez."));
	CCustomControlUtility::FinalizeDialogToolTip(m_tooltip, 512, 10000);
	CCC_CaptionLayout(m_hWnd);
	return TRUE;
}

void CUpdateAskDlg::OnYes()
{
	extern save savedata;
	savedata.updateDontAsk = m_dontAsk.GetCheck() ? 1 : 0;
	savedata.updateAutoYes = 1;
	MpPersistSavedataQuick();
	EndDialog(IDYES);
}

void CUpdateAskDlg::OnNo()
{
	extern save savedata;
	savedata.updateDontAsk = m_dontAsk.GetCheck() ? 1 : 0;
	savedata.updateAutoYes = 0;
	MpPersistSavedataQuick();
	EndDialog(IDNO);
}

void CUpdateAskDlg::OnCancel()
{
	OnNo();
}

BOOL CUpdateAskDlg::PreTranslateMessage(MSG* pMsg)
{
	if (m_tooltip.GetSafeHwnd())
		m_tooltip.RelayEvent(pMsg);
	return CCustomBlurDialogExBase::PreTranslateMessage(pMsg);
}

void CUpdateAskDlg::OnContextMenu(CWnd*, CPoint point)
{
	CPoint sp = point;
	if (sp.x == -1 && sp.y == -1) {
		CRect wr;
		GetWindowRect(&wr);
		sp.x = wr.left + 40;
		sp.y = wr.top + 40;
	} else {
		CPoint cl = sp;
		ScreenToClient(&cl);
		if (cl.y < 0)
			return;
	}
	CCustomPopupMenu menu;
	menu.AddCommand(IDYES,
		LL14(L"はい", L"Yes", L"Oui", L"Si", L"Si", L"예", L"是", L"نعم", L"Да", L"Ja", L"Sim", L"Ja", L"Tak", L"Evet"),
		LL14(L"今すぐ更新します。", L"Update now.", L"Mettre a jour maintenant.", L"Aggiorna ora.", L"Actualizar ahora.",
			L"지금 업데이트합니다.", L"立即更新。", L"حدّث الآن.", L"Обновить сейчас.", L"Jetzt aktualisieren.",
			L"Atualizar agora.", L"Nu bijwerken.", L"Zaktualizuj teraz.", L"Simdi guncelle."));
	menu.AddCommand(IDNO,
		LL14(L"いいえ", L"No", L"Non", L"No", L"No", L"아니요", L"否", L"لا", L"Нет", L"Nein", L"Nao", L"Nee", L"Nie", L"Hayir"),
		LL14(L"今回は更新しません。", L"Skip this update.", L"Ne pas mettre a jour.", L"Non aggiornare.", L"No actualizar.",
			L"이번에는 업데이트하지 않습니다.", L"这次不更新。", L"تخطَّ التحديث.", L"Не обновлять.", L"Diesmal nicht.",
			L"Não atualizar agora.", L"Nu niet bijwerken.", L"Nie aktualizuj.", L"Bu kez guncelleme."));
	menu.AddCheck(IDC_UPDASK_DONTASK,
		LL14(L"次回から尋ねない", L"Don't ask next time", L"Ne plus demander", L"Non chiedere la prossima volta",
			L"No preguntar la proxima vez", L"다음부터 묻지 않기", L"下次不再询问", L"عدم السؤال في المرة القادمة",
			L"Больше не спрашивать", L"Nicht mehr nachfragen", L"Não perguntar da proxima vez",
			L"Niet meer vragen", L"Nie pytaj następnym razem", L"Bir daha sorma"),
		m_dontAsk.GetCheck() == BST_CHECKED,
		LL14(L"オンのままはい／いいえすると、次の起動からはこの確認を出さず、選んだほうを使います。",
			L"If left on, Yes/No is remembered and this prompt is skipped on later launches.",
			L"Si coche, Oui/Non est memorise et cette demande n'apparait plus au prochain démarrage.",
			L"Se attivo, Si/No viene ricordato e al prossimo avvio non chiede.",
			L"Si esta marcado, Si/No se recuerda y no pregunta en el próximo inicio.",
			L"켜 둔 채 예/아니요를 고르면 다음 실행부터 이 확인을 생략하고 선택한 쪽을 씁니다.",
			L"勾选后点是/否，下次启动不再询问，沿用这次的选择。",
			L"إذا بقي محدداً يُحفظ نعم/لا ولا يظهر هذا السؤال عند التشغيل التالي.",
			L"Если включено, Да/Нет запоминается, и при следующем запуске окно не показывается.",
			L"Wenn an: Ja/Nein merken, beim naechsten Start nicht mehr fragen.",
			L"Se ligado, Sim/Não fica guardado e não pergunta na proxima inicialização.",
			L"Aan laten: Ja/Nee onthouden, bij volgende start niet meer vragen.",
			L"Gdy włączone, Tak/Nie zostaje zapamietane i nastepne uruchomienie nie pyta.",
			L"Acik birakilirsa Evet/Hayir hatirlanir, sonraki acilista sorulmaz."));
	const UINT c = menu.Track(sp, this);
	if (c == IDYES)
		OnYes();
	else if (c == IDNO)
		OnNo();
	else if (c == IDC_UPDASK_DONTASK) {
		m_dontAsk.SetCheck(m_dontAsk.GetCheck() == BST_CHECKED ? BST_UNCHECKED : BST_CHECKED);
		m_dontAsk.Invalidate(FALSE);
	}
}

bool UpdateCheckIsNewerAvailable(__int64* outServerModified)
{
	if (outServerModified)
		*outServerModified = 0;
	DWORD dwFlags = 0;
	if (!InternetGetConnectedState(&dwFlags, 0))
		return false;
	const time_t exeTime = GetExecutableModificationTimeUtc();
	if (exeTime == 0)
		return false;
	time_t serverModified = 0;
	const CString updateUrl = ResolveUpdateUrl(&serverModified);
	if (updateUrl.IsEmpty() || serverModified == 0 || serverModified <= exeTime + 120)
		return false;
	if (outServerModified)
		*outServerModified = (__int64)serverModified;
	return true;
}

int UpdateCheckAskUser(CWnd* parent, __int64 serverModified)
{
	extern save savedata;
	bool prevFailed = false;
	if (savedata.updateAttemptExeTime != 0) {
		TCHAR exePath[MAX_PATH] = { 0 };
		GetModuleFileName(NULL, exePath, MAX_PATH);
		HANDLE hFile = CreateFile(exePath, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
		if (hFile != INVALID_HANDLE_VALUE) {
			FILETIME ftWrite;
			if (GetFileTime(hFile, NULL, NULL, &ftWrite)) {
				ULARGE_INTEGER ull;
				ull.LowPart = ftWrite.dwLowDateTime;
				ull.HighPart = ftWrite.dwHighDateTime;
				const __int64 exeTime = (__int64)((ull.QuadPart - 116444736000000000ULL) / 10000000ULL);
				if (exeTime == savedata.updateAttemptExeTime)
					prevFailed = true;
				else {
					savedata.updateAttemptExeTime = 0;
					MpPersistSavedataQuick();
				}
			}
			CloseHandle(hFile);
		}
	}

	UpdateCheckBeginPrompt();
	if (serverModified > 0)
		UpdateCheckDismissVersion(serverModified);

	CUpdateAskDlg dlg(parent, prevFailed);
	const INT_PTR ret = dlg.DoModal();
	UpdateCheckEndPrompt(ret == IDNO, serverModified);

	if (g_renderDlg && ::IsWindow(g_renderDlg->GetSafeHwnd()))
		g_renderDlg->SendMessage(WM_APP_UPDATE_PREFS, 0, 0);
	return (int)ret;
}

void RunStartupUpdateCheck()
{
	extern save savedata;

	// オフライン時は待たずに通常起動を続ける
	DWORD dwFlags = 0;
	if (!InternetGetConnectedState(&dwFlags, 0))
		return;

	const time_t exeTime = GetExecutableModificationTimeUtc();
	if (exeTime == 0)
		return;

	// 前回試行後に exe が新しくなっていれば成功扱い。同一なら失敗フラグを残す。
	UpdateAttemptStillFailed(exeTime);

	// 起動時並列プリフェッチが済んでいればその結果を使う（オフライン時は即スキップ）
	time_t serverModified = 0;
	CString updateUrl;
	if (InterlockedCompareExchange(&g_startupPrefetch.done, 0, 0) != 0) {
		if (g_startupPrefetch.offline)
			return;
		if (g_startupPrefetch.updateUrl[0]) {
			updateUrl = g_startupPrefetch.updateUrl;
			serverModified = g_startupPrefetch.updateModified;
		}
	} else {
		updateUrl = ResolveUpdateUrl(&serverModified);
	}
	if (updateUrl.IsEmpty() ||
		serverModified == 0 ||
		serverModified <= exeTime + 120)
	{
		return;
	}

	// 次回から尋ねない: 起動時だけ自動更新／スキップ。定期チェックでは走らせない。
	if (savedata.updateDontAsk) {
		UpdateCheckDismissVersion((__int64)serverModified);
		if (savedata.updateAutoYes) {
			if (DoUpdateAndRestart())
				return;
			UpdateBusyShowCheck();
		}
		return;
	}

	if (!IsUiThread()) {
		// バックグラウンドスレッドで実行中の場合、メインUIスレッド（COggDlgなど）に通知する
		// メインウィンドウが作成されるまで少し待機してポストする
		HWND hWndMain = NULL;
		for (int i = 0; i < 100; ++i) { // 最大10秒待機
			CWnd* pMain = AfxGetMainWnd();
			if (pMain && ::IsWindow(pMain->GetSafeHwnd())) {
				hWndMain = pMain->GetSafeHwnd();
				break;
			}
			Sleep(100);
		}
		if (hWndMain) {
			InterlockedExchange(&g_updateMsgQueued, 1);
			::PostMessage(hWndMain, WM_APP_UPDATE_AVAILABLE, (WPARAM)serverModified, 0);
		}
		return;
	}

	const BOOL hadBusy = (g_updateBusy && g_updateBusy->GetSafeHwnd()) ? TRUE : FALSE;
	UpdateBusyClose();
	if (UpdateCheckAskUser(NULL, (__int64)serverModified) == IDYES)
		DoUpdateAndRestart();
	else if (hadBusy)
		UpdateBusyShowCheck();
}

void UpdateCheckDismissVersion(__int64 serverModified)
{
	if (serverModified > 0)
		InterlockedExchange64(&g_updateDismissedVersion, serverModified);
}

void UpdateCheckBeginPrompt()
{
	InterlockedExchange(&g_updateMsgQueued, 0);
	InterlockedExchange(&g_updatePromptOpen, 1);
}

void UpdateCheckEndPrompt(bool dismissedNo, __int64 serverModified)
{
	InterlockedExchange(&g_updatePromptOpen, 0);
	if (dismissedNo && serverModified > 0)
		UpdateCheckDismissVersion(serverModified);
}

static DWORD WINAPI UpdateCheckThreadProc(LPVOID param)
{
	extern save savedata; // 保存データを参照できるように追加いたしましたわ
	HWND hWnd = (HWND)param;
	if (!hWnd || !IsWindow(hWnd)) return 0;

	// コンパイル時間ではなく、現在動いているプログラムの実際の更新時間を見ますわ
	time_t exeTime = GetExecutableModificationTimeUtc();
	if (exeTime == 0) return 0;

	// 起動直後に成功/失敗フラグを一度整理（成功ならクリア）
	UpdateAttemptStillFailed(exeTime);

	// プログラムの更新時刻 + 2分（120秒）に変更いたしましたわ
	time_t threshold = exeTime + 120;

	for (;;)
	{
		if (!IsWindow(hWnd)) break;

		// ネット未接続時はスキップ（タイムアウト待ちを避ける）
		DWORD dwFlags = 0;
		if (!InternetGetConnectedState(&dwFlags, 0))
		{
			for (DWORD i = 0; i < CHECK_INTERVAL_SEC; i++)
			{
				if (!IsWindow(hWnd)) return 0;
				Sleep(1000);
			}
			continue;
		}

		time_t serverModified = 0;
		const CString updateUrl = ResolveUpdateUrl(&serverModified);

		// サーバーの時間が「プログラム更新時間＋指定時間」より新しく、かつ、
		// 「保存データに記録された前回の更新時間」よりも新しい場合のみ更新通知を出しますわ
		// 09a 優先・なければ 08g。08g 適用後に 09a が出れば、その Last-Modified で再通知する。
		const __int64 dismissed = InterlockedCompareExchange64(&g_updateDismissedVersion, 0, 0);
		if (!savedata.updateDontAsk &&
			!updateUrl.IsEmpty() && serverModified != 0 && serverModified > threshold &&
			(__int64)serverModified > savedata.lastUpdateCheck &&
			(__int64)serverModified > dismissed &&
			InterlockedCompareExchange(&g_updatePromptOpen, 0, 0) == 0 &&
			InterlockedCompareExchange(&g_updateMsgQueued, 0, 0) == 0)
		{
			InterlockedExchange(&g_updateMsgQueued, 1);
			PostMessage(hWnd, WM_APP_UPDATE_AVAILABLE, (WPARAM)serverModified, 0);
		}

		// 10分待機（1秒ずつ分割してウィンドウ破棄を検知）
		for (DWORD i = 0; i < CHECK_INTERVAL_SEC; i++)
		{
			if (!IsWindow(hWnd)) return 0;
			Sleep(1000);
		}
	}
	return 0;
}

void StartUpdateCheckThread(HWND hNotifyWnd)
{
	CreateThread(NULL, 0, UpdateCheckThreadProc, hNotifyWnd, 0, NULL);
}

// 更新実行：ダウンロード→展開確認→バッチで置換→再起動
// 前回自動更新が失敗していた場合は「ダウンロード」へ手動展開してアプリは継続
bool DoUpdateAndRestart()
{
	extern TCHAR karento2[1024];
	extern save savedata;

	UpdateBusyShow(UpdateBusyDlWaitText(), 0);

	const time_t exeTimeNow = GetExecutableModificationTimeUtc();
	const bool prevFailed = (savedata.updateAttemptExeTime != 0
		&& exeTimeNow != 0
		&& (__int64)exeTimeNow == savedata.updateAttemptExeTime);

	// 現在実行しているファイルの名前を取得いたしますわ
	TCHAR exePath[MAX_PATH] = { 0 };
	GetModuleFileName(NULL, exePath, MAX_PATH);

	// コピー先のファイル名を必ず「oggYSEDbgm_uni_avx2.exe」にするための処理ですわ
	TCHAR targetExePath[MAX_PATH] = { 0 };
	_tcscpy_s(targetExePath, MAX_PATH, exePath);
	TCHAR* pSlash = _tcsrchr(targetExePath, _T('\\'));
	if (pSlash != NULL)
	{
		// フォルダの場所を残して、最後の円マークの後ろに正しいファイル名を連結いたします
		*(pSlash + 1) = _T('\0');
		_tcscat_s(targetExePath, MAX_PATH, TARGET_EXE_NAME);
	}
	else
	{
		_tcscpy_s(targetExePath, MAX_PATH, TARGET_EXE_NAME);
	}

	// ogghost32.exe も同じフォルダに配置する前提で上書き対象に含めますわ
	TCHAR targetHostExePath[MAX_PATH] = { 0 };
	_tcscpy_s(targetHostExePath, MAX_PATH, targetExePath);
	TCHAR* pSlashHost = _tcsrchr(targetHostExePath, _T('\\'));
	if (pSlashHost != NULL)
	{
		*(pSlashHost + 1) = _T('\0');
		_tcscat_s(targetHostExePath, MAX_PATH, TARGET_HOST_EXE_NAME);
	}
	else
	{
		_tcscpy_s(targetHostExePath, MAX_PATH, TARGET_HOST_EXE_NAME);
	}

	// ダウンロード直前にも再解決（09a 優先）。チェック時は 08g だけでも、この時点で 09a があれば 09a を取る。
	time_t serverTime = 0;
	const CString updateUrl = ResolveUpdateUrl(&serverTime);
	if (updateUrl.IsEmpty())
	{
		UpdateBusyAlert(LL14(
			L"ダウンロードに失敗しました。\nネットワーク接続を確認してください。",
			L"Download failed.\nPlease check your network connection.",
			L"Telechargement echoue.\nVerifiez votre connexion reseau.",
			L"Download fallito.\nControlla la connessione di rete.",
			L"Descarga fallida.\nCompruebe su conexion de red.",
			L"다운로드에 실패했습니다.\n네트워크 연결을 확인하세요.",
			L"下载失败。\n请检查网络连接。",
			L"فشل التنزيل.\nيرجى التحقق من اتصال الشبكة.",
			L"Не удалось загрузить.\nПроверьте подключение к сети.",
			L"Download fehlgeschlagen.\nBitte Netzwerkverbindung prufen.",
			L"Download falhou.\nVerifique sua conexao de rede.",
			L"Download mislukt.\nControleer uw netwerkverbinding.",
			L"Pobieranie nie powiodlo sie.\nSprawdz polaczenie sieciowe.",
			L"Indirme başarısız.\nAg baglantisini kontrol edin."));
		return false;
	}

	// 前回の自動上書きが失敗していた → 手動展開フォールバック（アプリは終了しない）
	if (prevFailed)
	{
		DoManualUpdateToDownloads(updateUrl, serverTime);
		UpdateBusyClose();
		return false;
	}

	TCHAR tempPath[MAX_PATH], zipPath[MAX_PATH], extractDir[MAX_PATH], batPath[MAX_PATH];
	GetTempPath(MAX_PATH, tempPath);
	_stprintf_s(zipPath, _T("%sogg_update%s"), tempPath, UpdateArchiveExt(updateUrl));
	_stprintf_s(extractDir, _T("%sogg_update_extract"), tempPath);
	_stprintf_s(batPath, _T("%sogg_updater.bat"), tempPath);

	CreateDirectory(extractDir, NULL);

	if (!HttpDownloadToFile(updateUrl, zipPath))
	{
		UpdateBusyAlert(LL14(
			L"ダウンロードに失敗しました。\nネットワーク接続を確認してください。",
			L"Download failed.\nPlease check your network connection.",
			L"Telechargement echoue.\nVerifiez votre connexion reseau.",
			L"Download fallito.\nControlla la connessione di rete.",
			L"Descarga fallida.\nCompruebe su conexion de red.",
			L"다운로드에 실패했습니다.\n네트워크 연결을 확인하세요.",
			L"下载失败。\n请检查网络连接。",
			L"فشل التنزيل.\nيرجى التحقق من اتصال الشبكة.",
			L"Не удалось загрузить.\nПроверьте подключение к сети.",
			L"Download fehlgeschlagen.\nBitte Netzwerkverbindung prufen.",
			L"Download falhou.\nVerifique sua conexao de rede.",
			L"Download mislukt.\nControleer uw netwerkverbinding.",
			L"Pobieranie nie powiodlo sie.\nSprawdz polaczenie sieciowe.",
			L"Indirme başarısız.\nAg baglantisini kontrol edin."));
		return false;
	}

	UpdateBusyShow(UpdateBusyExtractText(), 100);

	// 終了前に展開して内容を確認（ZIP破損・サイズ不一致・非PEはここで弾く）
	if (!ExtractZipToDir(zipPath, extractDir, TARGET_EXE_NAME, UPDATE_MAIN_EXE_MIN_BYTES)
		|| !ExtractZipToDir(zipPath, extractDir, TARGET_HOST_EXE_NAME, UPDATE_HOST_EXE_MIN_BYTES))
	{
		DeleteFile(zipPath);
		UpdateBusyAlert(LL14(
			L"ZIPの展開に失敗しました。\n一時フォルダへの書き込み権限やディスク容量を確認してください。",
			L"Failed to extract the ZIP.\nCheck write permission and disk space in the temp folder.",
			L"Échec de l'extraction du ZIP.\nVerifiez les droits d'ecriture et l'espace disque du dossier temporaire.",
			L"Estrazione ZIP non riuscita.\nControlla autorizzazioni e spazio nel folder temporaneo.",
			L"Error al extraer el ZIP.\nCompruebe permisos y espacio en la carpeta temporal.",
			L"ZIP 압축 해제에 실패했습니다.\n임시 폴더의 쓰기 권한과 디스크 용량을 확인하세요.",
			L"ZIP 解压失败。\n请检查临时文件夹的写入权限和磁盘空间。",
			L"فشل استخراج ZIP.\nيرجى التحقق من أذونات الكتابة ومساحة القرص في المجلد المؤقت.",
			L"Не удалось распаковать ZIP.\nПроверьте права записи и место на диске во временной папке.",
			L"ZIP-Entpacken fehlgeschlagen.\nBitte Schreibrechte und Speicherplatz im Temp-Ordner prufen.",
			L"Falha ao extrair o ZIP.\nVerifique permissao de escrita e espaco na pasta temporaria.",
			L"Uitpakken van ZIP mislukt.\nControleer schrijfrechten en schijfruimte in de temp-map.",
			L"Nie udalo sie rozpakowac ZIP.\nSprawdz uprawnienia i miejsce w folderze tymczasowym.",
			L"ZIP acma başarısız.\nGecici klasorde yazma izni ve disk alanini kontrol edin."));
		return false;
	}
	// オフラインヘルプ CHM（ZIP に含まれていれば展開。無くても更新は続行）
	ExtractZipToDir(zipPath, extractDir, TARGET_CHM_NAME, UPDATE_CHM_MIN_BYTES, false);
	ExtractZipToDir(zipPath, extractDir, TARGET_README_NAME, UPDATE_README_MIN_BYTES, false);
	ExtractZipToDir(zipPath, extractDir, TARGET_D3D_NAME, UPDATE_D3D_MIN_BYTES, true);
	ExtractTacticsBgm(zipPath, extractDir);
	{
		TCHAR staleHost[MAX_PATH];
		_stprintf_s(staleHost, _T("%s\\KpiHost64.exe"), extractDir);
		DeleteFile(staleHost);
	}

	CString extractedPath;
	extractedPath.Format(_T("%s\\%s"), extractDir, TARGET_EXE_NAME);
	CString extractedHostPath;
	extractedHostPath.Format(_T("%s\\%s"), extractDir, TARGET_HOST_EXE_NAME);

	// 二重確認（展開直後の PE / サイズ）
	if (!IsLikelyPeExe(extractedPath, UPDATE_MAIN_EXE_MIN_BYTES)
		|| !IsLikelyPeExe(extractedHostPath, UPDATE_HOST_EXE_MIN_BYTES))
	{
		DeleteFile(zipPath);
		DeleteFile(extractedPath);
		DeleteFile(extractedHostPath);
		UpdateBusyAlert(LL14(
			L"展開した更新ファイルが不正です。\nもう一度更新を試すか、ネットワークを確認してください。",
			L"The extracted update files are invalid.\nPlease retry the update or check your network.",
			L"Les fichiers extraits sont invalides.\nReessayez la mise a jour ou verifiez le reseau.",
			L"I file estratti non sono validi.\nRiprova l'aggiornamento o controlla la rete.",
			L"Los archivos extraidos no son validos.\nReintente la actualizacion o compruebe la red.",
			L"풀린 업데이트 파일이 올바르지 않습니다.\n다시 시도하거나 네트워크를 확인하세요.",
			L"解压后的更新文件无效。\n请重试更新或检查网络。",
			L"ملفات التحديث المستخرجة غير صالحة.\nأعد المحاولة أو تحقق من الشبكة.",
			L"Распакованные файлы обновления недействительны.\nПовторите обновление или проверьте сеть.",
			L"Die entpackten Update-Dateien sind ungultig.\nBitte erneut versuchen oder Netzwerk prufen.",
			L"Os arquivos extraidos sao invalidos.\nTente novamente ou verifique a rede.",
			L"De uitgepakte updatebestanden zijn ongeldig.\nProbeer opnieuw of controleer het netwerk.",
			L"Rozpakowane pliki aktualizacji sa nieprawidlowe.\nSprobuj ponownie lub sprawdz siec.",
			L"Acilan guncelleme dosyaları gecersiz.\nYeniden deneyin veya agi kontrol edin."));
		return false;
	}

	// 展開したファイルの時刻をサーバー時刻に合わせておきますわ。
	// copy コマンドは元ファイルの時刻を引き継ぐため、上書きが「実際に成功したファイルだけ」が
	// サーバー時刻になり、失敗したファイルは古いままとなります。
	// これにより、権限不足などで上書きに失敗した場合は次回に再検知される仕組みですわ。
	// （serverTime は上で ResolveUpdateUrl 済み。08g 適用後に 09a が出れば、その時刻で再検知される）
	if (serverTime > 0)
	{
		time_t newTime = serverTime + 1;

		// コンピューターの内部時間を変換いたします
		ULARGE_INTEGER ull;
		ull.QuadPart = ((ULONGLONG)newTime * 10000000ULL) + 116444736000000000ULL;
		FILETIME ft;
		ft.dwLowDateTime = ull.LowPart;
		ft.dwHighDateTime = ull.HighPart;

		// 時間を書き換えますわ（exe / host どちらも）
		HANDLE hFile = CreateFile(extractedPath, GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
		if (hFile != INVALID_HANDLE_VALUE)
		{
			// 作成日時、アクセス日時、更新日時の3つすべてを揃えますわ
			SetFileTime(hFile, &ft, &ft, &ft);
			CloseHandle(hFile);
		}
		HANDLE hFile2 = CreateFile(extractedHostPath, GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
		if (hFile2 != INVALID_HANDLE_VALUE)
		{
			SetFileTime(hFile2, &ft, &ft, &ft);
			CloseHandle(hFile2);
		}
	}

	// 命令書（バッチファイル）の作成
	CFile bat;
	if (!bat.Open(batPath, CFile::modeCreate | CFile::modeWrite | CFile::shareExclusive))
	{
		UpdateBusyAlert(LL14(
			L"更新用スクリプトの作成に失敗しました。\n一時フォルダへの書き込み権限を確認してください。",
			L"Failed to create the update script.\nCheck write permission in the temp folder.",
			L"Échec de la création du script de mise a jour.\nVerifiez les droits d'ecriture du dossier temporaire.",
			L"Creazione dello script di aggiornamento non riuscita.\nControlla i permessi della cartella temporanea.",
			L"No se pudo crear el script de actualizacion.\nCompruebe permisos de la carpeta temporal.",
			L"업데이트 스크립트 작성에 실패했습니다.\n임시 폴더 쓰기 권한을 확인하세요.",
			L"无法创建更新脚本。\n请检查临时文件夹的写入权限。",
			L"فشل إنشاء برنامج التحديث.\nيرجى التحقق من أذونات المجلد المؤقت.",
			L"Не удалось создать скрипт обновления.\nПроверьте права записи во временной папке.",
			L"Update-Skript konnte nicht erstellt werden.\nBitte Schreibrechte im Temp-Ordner prufen.",
			L"Falha ao criar o script de atualizacao.\nVerifique a permissao na pasta temporaria.",
			L"Kan updatescript niet maken.\nControleer schrijfrechten in de temp-map.",
			L"Nie udalo sie utworzyc skryptu aktualizacji.\nSprawdz uprawnienia folderu tymczasowego.",
			L"Guncelleme betigi olusturulamadi.\nGecici klasor yazma iznini kontrol edin."));
		return false;
	}

	// 文字化けを起こさないよう変換いたします
	CStringA extractDirA(extractDir);
	CStringA targetExeA(TARGET_EXE_NAME);
	CStringA targetHostExeA(TARGET_HOST_EXE_NAME);
	CStringA targetChmA(TARGET_CHM_NAME);
	CStringA targetReadmeA(TARGET_README_NAME);
	CStringA targetD3dA(TARGET_D3D_NAME);
	CStringA targetExePathA(targetExePath);  // 新しく作る正しい名前のファイル
	CStringA targetHostExePathA(targetHostExePath); // 新しいホストexe
	CStringA targetChmPathA = targetExePathA;
	{
		const int slashChm = targetChmPathA.ReverseFind('\\');
		if (slashChm >= 0)
			targetChmPathA = targetChmPathA.Left(slashChm + 1) + targetChmA;
		else
			targetChmPathA = targetChmA;
	}
	CStringA targetReadmePathA = targetExePathA;
	{
		const int slashReadme = targetReadmePathA.ReverseFind('\\');
		if (slashReadme >= 0)
			targetReadmePathA = targetReadmePathA.Left(slashReadme + 1) + targetReadmeA;
		else
			targetReadmePathA = targetReadmeA;
	}
	CStringA targetD3dPathA = targetExePathA;
	{
		const int slashD3d = targetD3dPathA.ReverseFind('\\');
		if (slashD3d >= 0)
			targetD3dPathA = targetD3dPathA.Left(slashD3d + 1) + targetD3dA;
		else
			targetD3dPathA = targetD3dA;
	}
	// 実行ファイルがある正しいフォルダのパスを抜き出しますわ
	CStringA exeDirA = targetExePathA;
	int slashPos = exeDirA.ReverseFind('\\');
	if (slashPos != -1)
	{
		exeDirA = exeDirA.Left(slashPos);
	}

	// 引数付き起動（ファイル関連付け等）なら、更新後の再起動へ同じ引数を引き継ぐ。
	// これで関連付けから開いたファイルが、アップデート後にそのまま演奏開始される。
	// バッチでは % が特殊文字のため %% にエスケープしておく。
	CStringA cmdArgsA;
	{
		CWinApp* pApp = AfxGetApp();
		if (pApp && pApp->m_lpCmdLine && pApp->m_lpCmdLine[0])
			cmdArgsA = CStringA(pApp->m_lpCmdLine);
		cmdArgsA.Trim();
		cmdArgsA.Replace("%", "%%");
	}

	// 宛先を「フォルダ\」にすると \" が引用を壊し、フォルダ新設時に曲がコピーされない。
	// 曲ごとにファイル名まで指定する。書庫に入っている分だけ後でコピーする。単体の取得はしない。
	CStringA tacCopyA;
	tacCopyA.Format(
		"if not exist \"%s\\tacticsbgm\" mkdir \"%s\\tacticsbgm\" >nul 2>&1\r\n",
		(LPCSTR)exeDirA, (LPCSTR)exeDirA);
	for (int ti = 0; ti < (int)(sizeof(kTacOggNames) / sizeof(kTacOggNames[0])); ++ti) {
		CStringA nm(kTacOggNames[ti]);
		CStringA one;
		one.Format(
			"if exist \"%s\\tacticsbgm\\%s\" copy /y \"%s\\tacticsbgm\\%s\" \"%s\\tacticsbgm\\%s\" >nul 2>&1\r\n",
			(LPCSTR)extractDirA, (LPCSTR)nm,
			(LPCSTR)extractDirA, (LPCSTR)nm,
			(LPCSTR)exeDirA, (LPCSTR)nm);
		tacCopyA += one;
	}

	// 命令書は二段構えでございます。
	//   ランチャー部（常に通常権限）… プロセス終了待ち→書込可否を判定→
	//                                 書込可なら worker を同じ権限で実行、
	//                                 書込不可なら worker だけを昇格（UAC）で実行し、
	//                                 最後に必ず通常権限でアプリを再起動して自身を削除。
	//   worker 部（昇格され得る）  … 対象の停止と上書きのみを担当し、再起動も削除も行いません。
	// これにより Program Files 等でも上書きでき、昇格を断られた場合でも必ず起動し直します。
	// 本体 exe も taskkill 対象に含め、ロック残存による上書き失敗を減らします。
	CStringA batContentA;
	batContentA.Format(
		"@echo off\r\n"
		"setlocal\r\n"
		"if \"%%~1\"==\"worker\" goto worker\r\n"
		"taskkill /IM %s /F >nul 2>&1\r\n"
		"taskkill /IM %s /F >nul 2>&1\r\n"
		"taskkill /IM KpiHost64.exe /F >nul 2>&1\r\n"
		"ping -n 4 127.0.0.1 >nul\r\n"
		"taskkill /IM %s /F >nul 2>&1\r\n"
		"taskkill /IM %s /F >nul 2>&1\r\n"
		"taskkill /IM KpiHost64.exe /F >nul 2>&1\r\n"
		"set \"PROBE=%s\\ogg_upd_probe.tmp\"\r\n"
		"type nul > \"%%PROBE%%\" 2>nul\r\n"
		"if exist \"%%PROBE%%\" (\r\n"
		"  del \"%%PROBE%%\" >nul 2>&1\r\n"
		"  call :worker\r\n"
		") else (\r\n"
		"  powershell -NoProfile -Command \"Start-Process -FilePath '%%~f0' -ArgumentList 'worker' -Verb RunAs -Wait\" >nul 2>&1\r\n"
		")\r\n"
		"cd /d \"%s\"\r\n"
		"start \"\" \"%s\" %s\r\n"
		"del \"%%~f0\"\r\n"
		"goto :eof\r\n"
		":worker\r\n"
		"set RETRY=0\r\n"
		":wait\r\n"
		"ping -n 4 127.0.0.1 >nul\r\n"
		"taskkill /IM %s /F >nul 2>&1\r\n"
		"taskkill /IM %s /F >nul 2>&1\r\n"
		"taskkill /IM KpiHost64.exe /F >nul 2>&1\r\n"
		"copy /y \"%s\\%s\" \"%s\" >nul 2>&1\r\n"
		"if errorlevel 1 goto retry\r\n"
		"copy /y \"%s\\%s\" \"%s\" >nul 2>&1\r\n"
		"if errorlevel 1 goto retry\r\n"
		"if exist \"%s\\%s\" copy /y \"%s\\%s\" \"%s\" >nul 2>&1\r\n"
		"if exist \"%s\\%s\" copy /y \"%s\\%s\" \"%s\" >nul 2>&1\r\n"
		"if exist \"%s\\%s\" copy /y \"%s\\%s\" \"%s\" >nul 2>&1\r\n"
		"%s"
		"del /f /q \"%s\\KpiHost64.exe\" >nul 2>&1\r\n"
		"goto :eof\r\n"
		":retry\r\n"
		"set /a RETRY+=1\r\n"
		"if %%RETRY%% geq 20 goto :eof\r\n"
		"goto wait\r\n",
		(LPCSTR)targetExeA,                                           // 起動直後の停止（本体）
		(LPCSTR)targetHostExeA,                                       // 起動直後の停止（host）
		(LPCSTR)targetExeA,                                           // 再度の停止（本体）
		(LPCSTR)targetHostExeA,                                       // 再度の停止（host）
		(LPCSTR)exeDirA,                                              // 書込可否テスト先フォルダ
		(LPCSTR)exeDirA,                                              // 再起動前の移動先
		(LPCSTR)targetExePathA,                                       // 再起動する本体
		(LPCSTR)cmdArgsA,                                             // 元の起動引数（関連付けファイル等）
		(LPCSTR)targetExeA,                                           // worker内の停止（本体）
		(LPCSTR)targetHostExeA,                                       // worker内の停止（host）
		(LPCSTR)extractDirA, (LPCSTR)targetHostExeA, (LPCSTR)targetHostExePathA, // host 上書き
		(LPCSTR)extractDirA, (LPCSTR)targetExeA, (LPCSTR)targetExePathA,          // 本体 上書き
		(LPCSTR)extractDirA, (LPCSTR)targetChmA, (LPCSTR)extractDirA, (LPCSTR)targetChmA, (LPCSTR)targetChmPathA, // CHM（あれば・失敗してもOK）
		(LPCSTR)extractDirA, (LPCSTR)targetD3dA, (LPCSTR)extractDirA, (LPCSTR)targetD3dA, (LPCSTR)targetD3dPathA,  // d3dcompiler（あれば）
		(LPCSTR)extractDirA, (LPCSTR)targetReadmeA, (LPCSTR)extractDirA, (LPCSTR)targetReadmeA, (LPCSTR)targetReadmePathA, // readme_avx2.txt（あれば）
		(LPCSTR)tacCopyA,                                            // tacticsbgm の各 ogg をファイル名指定で上書き
		(LPCSTR)exeDirA                                                   // 旧 KpiHost64.exe 削除
	);

	bat.Write(batContentA, batContentA.GetLength());
	bat.Close();

	// 終了前に「試行直前の exe 日時」を保存。次回起動で日時が変わっていなければ上書き失敗。
	if (exeTimeNow != 0)
	{
		savedata.updateAttemptExeTime = (__int64)exeTimeNow;
		MpPersistSavedataQuick();
	}

	// 命令書（バッチファイル）の実行
	UpdateBusyShow(UpdateBusyRestartText(), 100);
	const HINSTANCE hShell = ShellExecute(NULL, _T("open"), batPath, NULL, tempPath, SW_HIDE);
	if ((INT_PTR)hShell <= 32)
	{
		savedata.updateAttemptExeTime = 0;
		MpPersistSavedataQuick();
		UpdateBusyAlert(LL14(
			L"更新用スクリプトの起動に失敗しました。",
			L"Failed to start the update script.",
			L"Échec du démarrage du script de mise a jour.",
			L"Avvio dello script di aggiornamento non riuscito.",
			L"No se pudo iniciar el script de actualizacion.",
			L"업데이트 스크립트를 시작하지 못했습니다.",
			L"无法启动更新脚本。",
			L"فشل تشغيل برنامج التحديث.",
			L"Не удалось запустить скрипт обновления.",
			L"Update-Skript konnte nicht gestartet werden.",
			L"Falha ao iniciar o script de atualizacao.",
			L"Kan updatescript niet starten.",
			L"Nie udalo sie uruchomic skryptu aktualizacji.",
			L"Guncelleme betigi başlatilamadi."));
		return false;
	}

	// アプリケーションを終了させますわ
	exit(0);

	return true;
}

static bool D3dCompilerFileLooksOk(LPCTSTR path)
{
	return IsLikelyPeExe(path, UPDATE_D3D_MIN_BYTES);
}

static CString D3dCompilerExeBesidePath()
{
	TCHAR exePath[MAX_PATH] = { 0 };
	GetModuleFileName(NULL, exePath, MAX_PATH);
	CString dir(exePath);
	const int slash = dir.ReverseFind(_T('\\'));
	if (slash >= 0)
		dir = dir.Left(slash + 1);
	else
		dir.Empty();
	return dir + TARGET_D3D_NAME;
}

static const ULONGLONG TACTICS_OGG_MIN_BYTES = 1024ULL;

static bool FileStartsWithOggS(const CString& path)
{
	if (GetPathFileSize(path) < TACTICS_OGG_MIN_BYTES)
		return false;
	CFile f;
	if (!f.Open(path, CFile::modeRead | CFile::shareDenyNone))
		return false;
	char mag[4] = {};
	const UINT n = f.Read(mag, 4);
	f.Close();
	return n == 4 && memcmp(mag, "OggS", 4) == 0;
}

static CString ExeFolder()
{
	TCHAR exePath[MAX_PATH] = { 0 };
	GetModuleFileName(NULL, exePath, MAX_PATH);
	CString dir(exePath);
	const int slash = dir.ReverseFind(_T('\\'));
	if (slash >= 0)
		return dir.Left(slash);
	return CString();
}

static CString TacticsBgmFolder()
{
	const CString exe = ExeFolder();
	if (exe.IsEmpty()) return CString();
	return exe + _T("\\tacticsbgm");
}

static CString TacticsOggInBgmFolder()
{
	const CString dir = TacticsBgmFolder();
	if (dir.IsEmpty()) return CString();
	return dir + _T("\\tactics.ogg");
}

static time_t FileWriteTimeUtc(const CString& path)
{
	WIN32_FILE_ATTRIBUTE_DATA a;
	if (!GetFileAttributesEx(path, GetFileExInfoStandard, &a))
		return 0;
	ULARGE_INTEGER ull;
	ull.LowPart = a.ftLastWriteTime.dwLowDateTime;
	ull.HighPart = a.ftLastWriteTime.dwHighDateTime;
	return (time_t)((ull.QuadPart - 116444736000000000ULL) / 10000000ULL);
}

static void SetFileWriteTimeUtc(const CString& path, time_t t)
{
	if (t <= 0) return;
	HANDLE h = CreateFile(path, FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
	if (h == INVALID_HANDLE_VALUE) return;
	ULARGE_INTEGER ull;
	ull.QuadPart = ((ULONGLONG)t * 10000000ULL) + 116444736000000000ULL;
	FILETIME ft;
	ft.dwLowDateTime = ull.LowPart;
	ft.dwHighDateTime = ull.HighPart;
	SetFileTime(h, &ft, &ft, &ft);
	CloseHandle(h);
}

static void EnsureTacticsBgmFolder()
{
	const CString dir = TacticsBgmFolder();
	const CString exe = ExeFolder();
	if (dir.IsEmpty()) return;
	CreateDirectory(dir, NULL);
	for (int i = 0; i < (int)(sizeof(kTacOggNames) / sizeof(kTacOggNames[0])); ++i) {
		const CString dest = dir + _T("\\") + kTacOggNames[i];
		const CString old = exe + _T("\\") + kTacOggNames[i];
		if (!FileStartsWithOggS(dest) && FileStartsWithOggS(old)) {
			DeleteFile(dest);
			if (!MoveFile(old, dest)) {
				if (CopyFile(old, dest, FALSE))
					DeleteFile(old);
			}
		}
	}
}

static bool FileLooksLikeQull(const CString& path)
{
	if (GetPathFileSize(path) < 1024)
		return false;
	CFile f;
	if (!f.Open(path, CFile::modeRead | CFile::shareDenyNone))
		return false;
	unsigned char mag[4] = {};
	const UINT n = f.Read(mag, 4);
	f.Close();
	if (n < 1) return false;
	if (mag[0] == 0xBF) return true;
	return n == 4 && mag[0] == 'f' && mag[1] == 'L' && mag[2] == 'a' && mag[3] == 'C';
}

static void TacQullNameOf(const TCHAR* ogg, TCHAR* out, int cch)
{
	if (!ogg || !out || cch < 8) {
		if (out && cch > 0) out[0] = 0;
		return;
	}
	_tcscpy_s(out, cch, ogg);
	const size_t n = _tcslen(out);
	if (n >= 4 && _tcsicmp(out + n - 4, _T(".ogg")) == 0)
		_tcscpy_s(out + n - 4, (size_t)cch - (n - 4), _T(".Hires"));
}

static const TCHAR* TACTICS_HIRES_URL_BASE = _T("https://ppp.oohara.jp/download/");
static const TCHAR* TACTICS_HIRES_URL_SUB = _T("https://ppp.oohara.jp/download/hires/");
static const TCHAR* TACTICS_BGM_OGG_OXZ_URL = _T("https://ppp.oohara.jp/download/tacticsbgm_ogg.oxz");
static const TCHAR* TACTICS_BGM_HIRES_OXZ_URL = _T("https://ppp.oohara.jp/download/tacticsbgm_hires.oxz");
static const int kTacBgmOxzHalfThreshold = 11;

static bool BonusDownload(const CString& url, const CString& localPath, const CString& title);
static int RunZpaqExtractCancelable(const CString& arcPath, const CString& stageDir);
static void UpdateRmTree(const CString& dir);
static bool TacBgmLocalReady(bool isHires);

struct TacBgmJob {
	bool isHires;
	bool haveLocal;
	bool needCheck;
	bool wantDl;
	bool dlOk;
	ULONGLONG minBytes;
	time_t localUtc;
	time_t serverUtc;
	ULONGLONG serverBytes;
	wchar_t fileName[64];
	wchar_t destPath[MAX_PATH];
	wchar_t tmpPath[MAX_PATH];
	wchar_t url[256];
	wchar_t altUrl[256];
};

struct TacInetPeer {
	HINTERNET hInet;
	HINTERNET hConn;
	wchar_t host[256];
	INTERNET_PORT port;
	bool https;

	TacInetPeer(HINTERNET inet) : hInet(inet), hConn(NULL), port(0), https(false) { host[0] = 0; }
	~TacInetPeer() { ResetConn(); }

	void ResetConn()
	{
		if (hConn) { InternetCloseHandle(hConn); hConn = NULL; }
		host[0] = 0;
		port = 0;
		https = false;
	}

	bool CrackAndConnect(const wchar_t* url, wchar_t* outObj, size_t objCch, bool& outHttps)
	{
		wchar_t hostBuf[256] = { 0 };
		wchar_t pathBuf[1024] = { 0 };
		wchar_t extraBuf[512] = { 0 };
		URL_COMPONENTSW uc = { 0 };
		uc.dwStructSize = sizeof(uc);
		uc.lpszHostName = hostBuf;
		uc.dwHostNameLength = _countof(hostBuf);
		uc.lpszUrlPath = pathBuf;
		uc.dwUrlPathLength = _countof(pathBuf);
		uc.lpszExtraInfo = extraBuf;
		uc.dwExtraInfoLength = _countof(extraBuf);
		if (!InternetCrackUrlW(url, 0, 0, &uc) || hostBuf[0] == 0)
			return false;
		const bool isHttps = (uc.nScheme == INTERNET_SCHEME_HTTPS);
		const INTERNET_PORT usePort = uc.nPort ? uc.nPort : (isHttps ? INTERNET_DEFAULT_HTTPS_PORT : INTERNET_DEFAULT_HTTP_PORT);
		if (!hConn || _wcsicmp(host, hostBuf) != 0 || port != usePort || https != isHttps) {
			ResetConn();
			hConn = InternetConnectW(hInet, hostBuf, usePort, NULL, NULL, INTERNET_SERVICE_HTTP, 0, 0);
			if (!hConn) return false;
			wcscpy_s(host, hostBuf);
			port = usePort;
			https = isHttps;
		}
		const wchar_t* pPath = pathBuf[0] ? pathBuf : L"/";
		const wchar_t sep = (wcschr(pPath, L'?') || wcschr(extraBuf, L'?')) ? L'&' : L'?';
		swprintf_s(outObj, objCch, L"%s%s%ct=%lld", pPath, extraBuf, sep, (long long)time(NULL));
		outHttps = isHttps;
		return true;
	}

	static void ApplyCertIgnore(HINTERNET hReq, bool isHttps)
	{
		if (!isHttps) return;
		DWORD secFlags = 0, secLen = sizeof(secFlags);
		if (InternetQueryOptionW(hReq, INTERNET_OPTION_SECURITY_FLAGS, &secFlags, &secLen)) {
			secFlags |= SECURITY_FLAG_IGNORE_UNKNOWN_CA
				| SECURITY_FLAG_IGNORE_CERT_CN_INVALID
				| SECURITY_FLAG_IGNORE_CERT_DATE_INVALID
				| SECURITY_FLAG_IGNORE_REVOCATION;
			InternetSetOptionW(hReq, INTERNET_OPTION_SECURITY_FLAGS, &secFlags, sizeof(secFlags));
		}
	}

	time_t Head(const wchar_t* url, DWORD* outStatus, ULONGLONG* outBytes)
	{
		if (outStatus) *outStatus = 0;
		if (outBytes) *outBytes = 0;
		wchar_t obj[1600] = { 0 };
		bool isHttps = false;
		if (!CrackAndConnect(url, obj, _countof(obj), isHttps))
			return 0;
		DWORD flags = INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE | INTERNET_FLAG_PRAGMA_NOCACHE
			| INTERNET_FLAG_KEEP_CONNECTION | INTERNET_FLAG_NO_UI;
		if (isHttps) {
			flags |= INTERNET_FLAG_SECURE
				| INTERNET_FLAG_IGNORE_CERT_DATE_INVALID
				| INTERNET_FLAG_IGNORE_CERT_CN_INVALID;
		}
		for (int attempt = 0; attempt < 2; ++attempt) {
			if (IsUpdateBusyCancelled())
				return 0;
			const wchar_t* verb = (attempt == 0) ? L"HEAD" : L"GET";
			HINTERNET hReq = HttpOpenRequestW(hConn, verb, obj, NULL, NULL, NULL, flags, 0);
			if (!hReq) break;
			ApplyCertIgnore(hReq, isHttps);
			if (!HttpSendRequestW(hReq, NULL, 0, NULL, 0)) {
				InternetCloseHandle(hReq);
				if (attempt == 0 && !IsUpdateBusyCancelled()) {
					ResetConn();
					if (!CrackAndConnect(url, obj, _countof(obj), isHttps))
						return 0;
					continue;
				}
				return 0;
			}
			DWORD sc = 0, scLen = sizeof(sc);
			if (HttpQueryInfoW(hReq, HTTP_QUERY_STATUS_CODE | HTTP_QUERY_FLAG_NUMBER, &sc, &scLen, NULL)) {
				if (outStatus) *outStatus = sc;
				if (sc == 405 && attempt == 0) {
					InternetCloseHandle(hReq);
					continue;
				}
				if (sc != 200) {
					InternetCloseHandle(hReq);
					return 0;
				}
			}
			if (outBytes) {
				char lenBuf[64] = { 0 };
				DWORD lenBufLen = sizeof(lenBuf);
				if (HttpQueryInfoA(hReq, HTTP_QUERY_CONTENT_LENGTH, lenBuf, &lenBufLen, NULL))
					*outBytes = (ULONGLONG)_atoi64(lenBuf);
			}
			const time_t mod = ParseHttpHeaderUtc(hReq);
			InternetCloseHandle(hReq);
			return mod;
		}
		return 0;
	}

	bool DownloadJob(TacBgmJob& job, BYTE* chunkBuf, DWORD chunkCap,
		volatile LONGLONG* pDoneBytes, volatile LONGLONG* pTotalBytes)
	{
		if (IsUpdateBusyCancelled())
			return false;
		DeleteFileW(job.tmpPath);
		wchar_t obj[1600] = { 0 };
		bool isHttps = false;
		if (!CrackAndConnect(job.url, obj, _countof(obj), isHttps))
			return false;
		DWORD flags = INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE | INTERNET_FLAG_PRAGMA_NOCACHE
			| INTERNET_FLAG_KEEP_CONNECTION | INTERNET_FLAG_NO_UI;
		if (isHttps) {
			flags |= INTERNET_FLAG_SECURE
				| INTERNET_FLAG_IGNORE_CERT_DATE_INVALID
				| INTERNET_FLAG_IGNORE_CERT_CN_INVALID;
		}
		HINTERNET hReq = NULL;
		for (int retry = 0; retry < 2; ++retry) {
			if (IsUpdateBusyCancelled())
				return false;
			hReq = HttpOpenRequestW(hConn, L"GET", obj, NULL, NULL, NULL, flags, 0);
			if (!hReq) return false;
			ApplyCertIgnore(hReq, isHttps);
			UpdateBusyInetTune(hReq);
			if (HttpSendRequestW(hReq, NULL, 0, NULL, 0))
				break;
			InternetCloseHandle(hReq);
			hReq = NULL;
			if (IsUpdateBusyCancelled())
				return false;
			ResetConn();
			if (!CrackAndConnect(job.url, obj, _countof(obj), isHttps))
				return false;
		}
		if (!hReq) return false;

		DWORD sc = 0, scLen = sizeof(sc);
		if (!HttpQueryInfoW(hReq, HTTP_QUERY_STATUS_CODE | HTTP_QUERY_FLAG_NUMBER, &sc, &scLen, NULL) || sc != 200) {
			InternetCloseHandle(hReq);
			return false;
		}
		ULONGLONG contentLen = 0;
		{
			char lenBuf[64] = { 0 };
			DWORD lenBufLen = sizeof(lenBuf);
			if (HttpQueryInfoA(hReq, HTTP_QUERY_CONTENT_LENGTH, lenBuf, &lenBufLen, NULL))
				contentLen = (ULONGLONG)_atoi64(lenBuf);
		}
		if (contentLen > 0 && contentLen < job.minBytes) {
			InternetCloseHandle(hReq);
			return false;
		}
		if (job.serverBytes == 0 && contentLen > 0) {
			job.serverBytes = contentLen;
			InterlockedExchangeAdd64(pTotalBytes, (LONGLONG)contentLen);
		}
		const time_t dlMod = ParseHttpHeaderUtc(hReq);
		if (job.serverUtc == 0 && dlMod != 0)
			job.serverUtc = dlMod;

		HANDLE hOut = CreateFileW(job.tmpPath, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, NULL);
		if (hOut == INVALID_HANDLE_VALUE) {
			InternetCloseHandle(hReq);
			return false;
		}

		ULONGLONG total = 0;
		BYTE head4[4] = { 0 };
		DWORD headHave = 0;
		DWORD bytesRead = 0;
		BOOL readOk = TRUE;
		while (!IsUpdateBusyCancelled() && (readOk = InternetReadFile(hReq, chunkBuf, chunkCap, &bytesRead)) != FALSE && bytesRead > 0) {
			if (headHave < 4) {
				for (DWORD k = 0; k < bytesRead && headHave < 4; ++k)
					head4[headHave++] = chunkBuf[k];
			}
			DWORD written = 0;
			if (!WriteFile(hOut, chunkBuf, bytesRead, &written, NULL) || written != bytesRead) {
				readOk = FALSE;
				break;
			}
			total += bytesRead;
			InterlockedExchangeAdd64(pDoneBytes, (LONGLONG)bytesRead);
		}
		if (IsUpdateBusyCancelled())
			readOk = FALSE;
		InternetCloseHandle(hReq);

		bool magOk = false;
		if (job.isHires) {
			magOk = (headHave >= 1 && head4[0] == 0xBF)
				|| (headHave >= 4 && head4[0] == 'f' && head4[1] == 'L' && head4[2] == 'a' && head4[3] == 'C');
		} else {
			magOk = (headHave >= 4 && head4[0] == 'O' && head4[1] == 'g' && head4[2] == 'g' && head4[3] == 'S');
		}
		if (!readOk || !magOk || total < job.minBytes || (contentLen > 0 && total != contentLen)) {
			CloseHandle(hOut);
			DeleteFileW(job.tmpPath);
			if (total > 0)
				InterlockedExchangeAdd64(pDoneBytes, -(LONGLONG)total);
			return false;
		}
		if (job.serverUtc > 0) {
			ULARGE_INTEGER ull;
			ull.QuadPart = ((ULONGLONG)job.serverUtc * 10000000ULL) + 116444736000000000ULL;
			FILETIME ft;
			ft.dwLowDateTime = ull.LowPart;
			ft.dwHighDateTime = ull.HighPart;
			SetFileTime(hOut, &ft, &ft, &ft);
		}
		CloseHandle(hOut);
		return true;
	}
};

struct TacBgmBatchShared {
	HINTERNET hInet;
	TacBgmJob* jobs;
	int nJobs;
	const int* queueIdx;
	int nQueue;
	volatile LONG nextSlot;
	volatile LONGLONG doneBytes;
	volatile LONGLONG totalBytes;
	volatile LONG doneFiles;
	volatile LONG anyReached;
};

static DWORD WINAPI TacBgmHeadWorker(LPVOID param)
{
	TacBgmBatchShared* s = (TacBgmBatchShared*)param;
	TacInetPeer peer(s->hInet);
	for (;;) {
		if (IsUpdateBusyCancelled())
			break;
		const LONG slot = InterlockedIncrement(&s->nextSlot) - 1;
		if (slot < 0 || slot >= s->nQueue)
			break;
		TacBgmJob& j = s->jobs[s->queueIdx[slot]];
		DWORD st = 0;
		ULONGLONG sz = 0;
		time_t mod = peer.Head(j.url, &st, &sz);
		if (st != 0)
			InterlockedIncrement(&s->anyReached);
		if (!IsUpdateBusyCancelled() && j.isHires && mod == 0 && st == 404 && j.altUrl[0]) {
			DWORD altSt = 0;
			ULONGLONG altSz = 0;
			const time_t altMod = peer.Head(j.altUrl, &altSt, &altSz);
			if (altSt != 0)
				InterlockedIncrement(&s->anyReached);
			if (altMod != 0 || altSt != 404) {
				wcscpy_s(j.url, j.altUrl);
				st = altSt;
				sz = altSz;
				mod = altMod;
			}
		}
		j.serverUtc = mod;
		j.serverBytes = sz;
		if (!j.haveLocal) {
			j.wantDl = (st != 404 && (st == 200 || mod != 0));
		} else {
			j.wantDl = (st == 200 && mod > 0 && mod > j.localUtc + 2);
		}
	}
	return 0;
}

static DWORD WINAPI TacBgmDlWorker(LPVOID param)
{
	TacBgmBatchShared* s = (TacBgmBatchShared*)param;
	const DWORD kChunk = 64 * 1024;
	BYTE* buf = (BYTE*)malloc(kChunk);
	if (!buf) return 0;
	TacInetPeer peer(s->hInet);
	for (;;) {
		if (IsUpdateBusyCancelled())
			break;
		const LONG slot = InterlockedIncrement(&s->nextSlot) - 1;
		if (slot < 0 || slot >= s->nQueue)
			break;
		TacBgmJob& j = s->jobs[s->queueIdx[slot]];
		j.dlOk = peer.DownloadJob(j, buf, kChunk, &s->doneBytes, &s->totalBytes);
		InterlockedIncrement(&s->doneFiles);
	}
	free(buf);
	return 0;
}

static CString TacFormatBgmReceiveText(const wchar_t* title, int pct)
{
	CString t;
	t.Format(LL14(
		L"%sを受け取っています…\n%d%%",
		L"Receiving %s…\n%d%%",
		L"Réception de %s…\n%d%%",
		L"Ricezione di %s…\n%d%%",
		L"Recibiendo %s…\n%d%%",
		L"%s 받는 중…\n%d%%",
		L"正在接收%s…\n%d%%",
		L"جارٍ استلام %s…\n%d%%",
		L"Получение «%s»…\n%d%%",
		L"%s wird empfangen…\n%d%%",
		L"A receber %s…\n%d%%",
		L"%s ontvangen…\n%d%%",
		L"Odbieranie: %s…\n%d%%",
		L"%s alınıyor…\n%d%%"), title, pct);
	return t;
}

static const wchar_t* TacBgmModeTitle(bool isHires)
{
#ifdef RAIRAXX_APP
	return isHires
		? LL14(
			L"タクティクス「らいらXX - シクロネーションムートス-リアダクト」のハイレゾ曲",
			L"hi-res music for Tactics \"Raira XX - Cyclonation Mootos-Reduct\"",
			L"les musiques hi-res de Tactique « Raira XX - Cyclonation Mootos-Réduit »",
			L"le musiche hi-res di Tattica \"Raira XX - Cyclonation Mootos-Ridotto\"",
			L"la música hi-res de Tácticas \"Raira XX - Cyclonation Mootos-Reducido\"",
			L"택틱스 「라이라 XX - 사이클로네이션 무토스-리덕트」 하이레조 곡",
			L"战棋「莱拉XX - 环旋穆托斯-约化」的高解析曲目",
			L"موسيقى تكتيك \"رايرا XX - سيكلونيشن موتوس-ريدكت\" عالية الدقة",
			L"музыку высокого разрешения Тактики «Райра XX - Циклонейшн Мутос-Редукт»",
			L"Hi-Res-Musik für Taktik „Raira XX - Cyclonation Mootos-Redukt“",
			L"músicas hi-res de Táticas \"Raira XX - Cyclonation Mootos-Reducido\"",
			L"hi-resmuziek van Tactiek \"Raira XX - Cyclonation Mootos-Gereduceerd\"",
			L"muzykę hi-res Taktyki „Raira XX - Cyclonation Mootos-Redukt”",
			L"Taktik \"Raira XX - Cyclonation Mootos-İndirgenmiş\" hi-res müzikleri")
		: LL14(
			L"タクティクス「らいらXX - シクロネーションムートス-リアダクト」の曲",
			L"music for Tactics \"Raira XX - Cyclonation Mootos-Reduct\"",
			L"les musiques de Tactique « Raira XX - Cyclonation Mootos-Réduit »",
			L"le musiche di Tattica \"Raira XX - Cyclonation Mootos-Ridotto\"",
			L"la música de Tácticas \"Raira XX - Cyclonation Mootos-Reducido\"",
			L"택틱스 「라이라 XX - 사이클로네이션 무토스-리덕트」 곡",
			L"战棋「莱拉XX - 环旋穆托斯-约化」曲目",
			L"موسيقى تكتيك \"رايرا XX - سيكلونيشن موتوس-ريدكت\"",
			L"музыку Тактики «Райра XX - Циклонейшн Мутос-Редукт»",
			L"Musik für Taktik „Raira XX - Cyclonation Mootos-Redukt“",
			L"músicas de Táticas \"Raira XX - Cyclonation Mootos-Reducido\"",
			L"muziek van Tactiek \"Raira XX - Cyclonation Mootos-Gereduceerd\"",
			L"muzykę Taktyki „Raira XX - Cyclonation Mootos-Redukt”",
			L"Taktik \"Raira XX - Cyclonation Mootos-İndirgenmiş\" müzikleri");
#else
	return isHires
		? LL14(
			L"タクティクス「らいらX-シクロネーションムートス-」のハイレゾ曲",
			L"hi-res music for Tactics \"Raira X - Cyclonation Mootos -\"",
			L"les musiques hi-res de Tactique « Raira X - Cyclonation Mootos - »",
			L"le musiche hi-res di Tattica \"Raira X - Cyclonation Mootos -\"",
			L"la música hi-res de Tácticas \"Raira X - Cyclonation Mootos -\"",
			L"택틱스 「라이라 X-사이클로네이션 무토스-」 하이레조 곡",
			L"战棋「莱拉X-环旋穆托斯-」的高解析曲目",
			L"موسيقى تكتيك \"رايرا X - سيكلونيشن موتوس -\" عالية الدقة",
			L"музыку высокого разрешения Тактики «Райра X - Циклонейшн Мутос -»",
			L"Hi-Res-Musik für Taktik „Raira X - Cyclonation Mootos -“",
			L"músicas hi-res de Táticas \"Raira X - Cyclonation Mootos -\"",
			L"hi-resmuziek van Tactiek \"Raira X - Cyclonation Mootos -\"",
			L"muzykę hi-res Taktyki „Raira X - Cyclonation Mootos -”",
			L"Taktik \"Raira X - Cyclonation Mootos -\" hi-res müzikleri")
		: LL14(
			L"タクティクス「らいらX-シクロネーションムートス-」の曲",
			L"music for Tactics \"Raira X - Cyclonation Mootos -\"",
			L"les musiques de Tactique « Raira X - Cyclonation Mootos - »",
			L"le musiche di Tattica \"Raira X - Cyclonation Mootos -\"",
			L"la música de Tácticas \"Raira X - Cyclonation Mootos -\"",
			L"택틱스 「라이라 X-사이클로네이션 무토스-」 곡",
			L"战棋「莱拉X-环旋穆托斯-」曲目",
			L"موسيقى تكتيك \"رايرا X - سيكلونيشن موتوس -\"",
			L"музыку Тактики «Райра X - Циклонейшн Мутос -»",
			L"Musik für Taktik „Raira X - Cyclonation Mootos -“",
			L"músicas de Táticas \"Raira X - Cyclonation Mootos -\"",
			L"muziek van Tactiek \"Raira X - Cyclonation Mootos -\"",
			L"muzykę Taktyki „Raira X - Cyclonation Mootos -”",
			L"Taktik \"Raira X - Cyclonation Mootos -\" müzikleri");
#endif
}

static void PlaceExtractedTacBgmRecursive(
	const CString& scanDir,
	bool isHires,
	const CString& targetDir,
	const wchar_t* tempDir,
	const TacBgmJob* jobs,
	int nJobs,
	CStringA& batMoves,
	int& placedCount,
	int& pendingBat)
{
	CFileFind ff;
	BOOL more = ff.FindFile(scanDir + _T("\\*.*"));
	while (more) {
		more = ff.FindNextFile();
		if (ff.IsDots())
			continue;
		if (ff.IsDirectory()) {
			PlaceExtractedTacBgmRecursive(ff.GetFilePath(), isHires, targetDir, tempDir,
				jobs, nJobs, batMoves, placedCount, pendingBat);
			continue;
		}
		const CString src = ff.GetFilePath();
		const CString fn = ff.GetFileName();
		const bool valid = isHires ? FileLooksLikeQull(src) : FileStartsWithOggS(src);
		if (!valid)
			continue;

		time_t headUtc = 0;
		if (jobs && nJobs > 0) {
			for (int m = 0; m < nJobs; ++m) {
				if (_wcsicmp(jobs[m].fileName, fn) == 0) {
					headUtc = jobs[m].serverUtc;
					break;
				}
			}
		}

		const CString dest = targetDir + _T("\\") + fn;
		SetFileAttributes(dest, FILE_ATTRIBUTE_NORMAL);
		const bool copied = CopyFile(src, dest, FALSE)
			&& (isHires ? FileLooksLikeQull(dest) : FileStartsWithOggS(dest));
		if (copied) {
			if (headUtc > 0) {
				const time_t curUtc = FileWriteTimeUtc(dest);
				if (headUtc > curUtc)
					SetFileWriteTimeUtc(dest, headUtc);
			}
			placedCount++;
			continue;
		}

		CString staged;
		staged.Format(_T("%stacoxz_%d_%s"), tempDir, pendingBat, (LPCTSTR)fn);
		DeleteFile(staged);
		if (CopyFile(src, staged, FALSE)) {
			if (headUtc > 0) {
				const time_t curUtc = FileWriteTimeUtc(staged);
				if (headUtc > curUtc)
					SetFileWriteTimeUtc(staged, headUtc);
			}
			CStringA srcA(staged);
			CStringA destA(dest);
			CStringA line;
			line.Format(
				"copy /y \"%s\" \"%s\" >nul 2>&1\r\n"
				"del /f /q \"%s\" >nul 2>&1\r\n",
				(LPCSTR)srcA, (LPCSTR)destA, (LPCSTR)srcA);
			batMoves += line;
			pendingBat++;
			placedCount++;
		}
	}
}

static CString BonusNoNetworkMessage(const wchar_t* subject)
{
	CString msg;
	if (subject && subject[0]) {
		msg.Format(LL14(
			L"ネット環境がありません。\n%sを取得できませんでした。",
			L"No internet connection.\nCould not download %s.",
			L"Aucune connexion Internet.\nImpossible de télécharger %s.",
			L"Nessuna connessione Internet.\nImpossibile scaricare %s.",
			L"Sin conexión a Internet.\nNo se pudo descargar %s.",
			L"인터넷에 연결되어 있지 않습니다.\n%s을(를) 받을 수 없습니다.",
			L"没有网络连接。\n无法获取%s。",
			L"لا يوجد اتصال بالإنترنت.\nتعذر تنزيل %s.",
			L"Нет подключения к Интернету.\nНе удалось загрузить «%s».",
			L"Keine Internetverbindung.\n%s konnte nicht heruntergeladen werden.",
			L"Sem ligação à Internet.\nNão foi possível transferir %s.",
			L"Geen internetverbinding.\nKan %s niet ophalen.",
			L"Brak połączenia z Internetem.\nNie można pobrać: %s.",
			L"İnternet bağlantısı yok.\n%s indirilemedi."), subject);
	} else {
		msg = LL14(
			L"ネット環境がありません。",
			L"No internet connection.",
			L"Aucune connexion Internet.",
			L"Nessuna connessione Internet.",
			L"Sin conexión a Internet.",
			L"인터넷에 연결되어 있지 않습니다.",
			L"没有网络连接。",
			L"لا يوجد اتصال بالإنترنت.",
			L"Нет подключения к Интернету.",
			L"Keine Internetverbindung.",
			L"Sem ligação à Internet.",
			L"Geen internetverbinding.",
			L"Brak połączenia z Internetem.",
			L"İnternet bağlantısı yok.");
	}
	return msg;
}

static bool ExtractTacBgmOxzFromFile(
	const CString& tmpOxz,
	bool isHires,
	const CString& baseDir,
	const CString& targetDir,
	const wchar_t* title,
	const TacBgmJob* jobs,
	int nJobs)
{
	if (IsUpdateBusyCancelled()) {
		DeleteFile(tmpOxz);
		return false;
	}
	TCHAR tempPath[MAX_PATH] = { 0 };
	GetTempPath(MAX_PATH, tempPath);

	CString extText;
	extText.Format(LL14(
		L"%sを展開しています…",
		L"Extracting %s…",
		L"Extraction de %s…",
		L"Estrazione di %s…",
		L"Extrayendo %s…",
		L"%s 푸는 중…",
		L"正在解压%s…",
		L"جارٍ استخراج %s…",
		L"Распаковка «%s»…",
		L"%s wird entpackt…",
		L"A extrair %s…",
		L"%s uitpakken…",
		L"Rozpakowywanie: %s…",
		L"%s açılıyor…"), title);
	UpdateBusyPaintLive(extText, -1);

	CString stage;
	stage.Format(_T("%sogg_zpaq_tacbgm_%u"), tempPath, GetTickCount());
	CreateDirectory(stage, NULL);

	const int zrc = RunZpaqExtractCancelable(tmpOxz, stage);
	DeleteFile(tmpOxz);
	if (zrc != 0 || IsUpdateBusyCancelled()) {
		UpdateRmTree(stage);
		return false;
	}

	CreateDirectory(baseDir, NULL);
	if (isHires)
		CreateDirectory(targetDir, NULL);

	CStringA batMoves;
	int placedCount = 0;
	int pendingBat = 0;
	PlaceExtractedTacBgmRecursive(stage, isHires, targetDir, tempPath,
		jobs, nJobs, batMoves, placedCount, pendingBat);
	UpdateRmTree(stage);

	if (pendingBat > 0) {
		CStringA dirA(baseDir);
		CStringA targetA(targetDir);
		CStringA batBody;
		batBody.Format(
			"@echo off\r\n"
			"if not exist \"%s\" mkdir \"%s\" >nul 2>&1\r\n"
			"if not exist \"%s\" mkdir \"%s\" >nul 2>&1\r\n",
			(LPCSTR)dirA, (LPCSTR)dirA, (LPCSTR)targetA, (LPCSTR)targetA);
		batBody += batMoves;
		batBody += "del \"%~f0\"\r\n";
		TCHAR batPath[MAX_PATH] = { 0 };
		_stprintf_s(batPath, _T("%stactics_bgm_oxz_place.bat"), tempPath);
		CFile bat;
		if (bat.Open(batPath, CFile::modeCreate | CFile::modeWrite | CFile::shareExclusive)) {
			bat.Write(batBody, batBody.GetLength());
			bat.Close();
			ShellExecute(NULL, _T("runas"), batPath, NULL, tempPath, SW_HIDE);
		}
	}
	return placedCount > 0;
}

static bool DownloadAndExtractTacBgmOxz(
	bool isHires,
	const CString& baseDir,
	const CString& targetDir,
	const wchar_t* title,
	const TacBgmJob* jobs,
	int nJobs)
{
	if (IsUpdateBusyCancelled())
		return false;
	TCHAR tempPath[MAX_PATH] = { 0 };
	GetTempPath(MAX_PATH, tempPath);

	const CString oxzUrl(isHires ? TACTICS_BGM_HIRES_OXZ_URL : TACTICS_BGM_OGG_OXZ_URL);
	CString tmpOxz;
	tmpOxz.Format(_T("%stacbgm_%s_pack.oxz"), tempPath, isHires ? _T("hires") : _T("ogg"));
	DeleteFile(tmpOxz);

	UpdateBusyPaintLive(TacFormatBgmReceiveText(title, 0), 0);
	const bool dlOk = BonusDownload(oxzUrl, tmpOxz, CString(title));
	if (!dlOk || IsUpdateBusyCancelled()) {
		DeleteFile(tmpOxz);
		return false;
	}
	return ExtractTacBgmOxzFromFile(tmpOxz, isHires, baseDir, targetDir, title, jobs, nJobs);
}

static void PlaceDownloadedTacBgmFiles(
	const CString& dir,
	const CString& hiresDir,
	const TCHAR* tempPath,
	const TacBgmJob* jobs,
	const int* dlQueue,
	int nWant)
{
	CStringA batMoves;
	int pending = 0;
	for (int k = 0; k < nWant; ++k) {
		const TacBgmJob& j = jobs[dlQueue[k]];
		if (!j.dlOk) continue;
		const CString tmp(j.tmpPath);
		const CString dest(j.destPath);
		SetFileAttributes(dest, FILE_ATTRIBUTE_NORMAL);
		const bool validCopied = CopyFile(tmp, dest, FALSE)
			&& (j.isHires ? FileLooksLikeQull(dest) : FileStartsWithOggS(dest));
		if (validCopied) {
			if (j.serverUtc > 0)
				SetFileWriteTimeUtc(dest, j.serverUtc);
			DeleteFile(tmp);
			continue;
		}
		CStringA srcA(tmp);
		CStringA destA(dest);
		CStringA line;
		line.Format(
			"copy /y \"%s\" \"%s\" >nul 2>&1\r\n"
			"del /f /q \"%s\" >nul 2>&1\r\n",
			(LPCSTR)srcA, (LPCSTR)destA, (LPCSTR)srcA);
		batMoves += line;
		pending++;
	}

	if (pending > 0) {
		CStringA dirA(dir);
		CStringA hiresA(hiresDir);
		CStringA batBody;
		batBody.Format(
			"@echo off\r\n"
			"if not exist \"%s\" mkdir \"%s\" >nul 2>&1\r\n"
			"if not exist \"%s\" mkdir \"%s\" >nul 2>&1\r\n",
			(LPCSTR)dirA, (LPCSTR)dirA, (LPCSTR)hiresA, (LPCSTR)hiresA);
		batBody += batMoves;
		batBody += "del \"%~f0\"\r\n";
		TCHAR batPath[MAX_PATH] = { 0 };
		_stprintf_s(batPath, _T("%stactics_bgm_place.bat"), tempPath);
		CFile bat;
		if (bat.Open(batPath, CFile::modeCreate | CFile::modeWrite | CFile::shareExclusive)) {
			bat.Write(batBody, batBody.GetLength());
			bat.Close();
			ShellExecute(NULL, _T("runas"), batPath, NULL, tempPath, SW_HIDE);
		}
	}
}

// 現在のモード（ogg または Hires）に対して更新確認・取得を行う。
// 0 個（または hires フォルダ不在）もしくは半数（11 曲）以上変化時は oxz 一括取得・展開、少数時は差分のみ並列 DL。
// 戻り値: false = キャンセルまたはオフラインで未取得、true = 完了
static bool SyncTacticsBgmMode(bool isHires, bool refreshIfNewer, bool* outOffline = NULL)
{
	if (outOffline)
		*outOffline = false;
	if (IsUpdateBusyCancelled())
		return false;
	EnsureTacticsBgmFolder();
	const CString dir = TacticsBgmFolder();
	if (dir.IsEmpty())
		return true;
	const CString hiresDir = dir + _T("\\hires");
	const CString targetDir = isHires ? hiresDir : dir;

	DWORD dwFlags = 0;
	if (!InternetGetConnectedState(&dwFlags, 0)) {
		if (outOffline) *outOffline = true;
		return false;
	}

	const wchar_t* title = TacBgmModeTitle(isHires);
	UpdateBusyShowBonusCheck(title);
	if (IsUpdateBusyCancelled())
		return false;

	TCHAR tempPath[MAX_PATH] = { 0 };
	GetTempPath(MAX_PATH, tempPath);

	const DWORD hiresAttr = isHires ? GetFileAttributes(hiresDir) : 0;
	const bool hiresFolderExists = !isHires
		|| (hiresAttr != INVALID_FILE_ATTRIBUTES && (hiresAttr & FILE_ATTRIBUTE_DIRECTORY) != 0);

	const int nName = (int)(sizeof(kTacOggNames) / sizeof(kTacOggNames[0]));
	TacBgmJob jobs[32] = {};
	int checkQueue[32] = {};
	int nJobs = 0;
	int nCheck = 0;
	int haveCount = 0;

	for (int i = 0; i < nName && nJobs < 32; ++i) {
		TacBgmJob& j = jobs[nJobs];
		j.isHires = isHires;
		if (isHires) {
			j.minBytes = 1024;
			TacQullNameOf(kTacOggNames[i], j.fileName, _countof(j.fileName));
			const CString dest = hiresDir + _T("\\") + j.fileName;
			wcscpy_s(j.destPath, dest);
			swprintf_s(j.tmpPath, L"%stachi_%d.Hires", tempPath, i);
			swprintf_s(j.url, L"%s%s", TACTICS_HIRES_URL_BASE, j.fileName);
			swprintf_s(j.altUrl, L"%s%s", TACTICS_HIRES_URL_SUB, j.fileName);
			j.haveLocal = hiresFolderExists && FileLooksLikeQull(dest);
		} else {
			j.minBytes = TACTICS_OGG_MIN_BYTES;
			wcscpy_s(j.fileName, kTacOggNames[i]);
			const CString dest = dir + _T("\\") + kTacOggNames[i];
			wcscpy_s(j.destPath, dest);
			swprintf_s(j.tmpPath, L"%stacbgm_%d.ogg", tempPath, i);
			swprintf_s(j.url, L"%s%s", TACTICS_OGG_URL_BASE, kTacOggNames[i]);
			j.altUrl[0] = 0;
			j.haveLocal = FileStartsWithOggS(dest);
		}
		if (j.haveLocal)
			haveCount++;
		j.localUtc = j.haveLocal ? FileWriteTimeUtc(j.destPath) : 0;
		j.needCheck = (!j.haveLocal || refreshIfNewer);
		if (j.needCheck)
			checkQueue[nCheck++] = nJobs;
		nJobs++;
	}

	// 1) ローカルに 1 個も無い場合（Hires 時は hires フォルダが無い場合も含む）は個別 HEAD せず即 oxz 一括取得
	if (!hiresFolderExists || haveCount == 0) {
		const bool oxzOk = DownloadAndExtractTacBgmOxz(isHires, dir, targetDir, title, NULL, 0);
		if (IsUpdateBusyCancelled())
			return false;
		if (oxzOk)
			return true;
	}

	if (nCheck < 1)
		return true;

	HINTERNET hInet = InternetOpenW(L"oggUpdateCheck/1.0", INTERNET_OPEN_TYPE_PRECONFIG, NULL, NULL, 0);
	if (!hInet)
		return true;
	UpdateBusyInetTune(hInet);
	{
		ULONG maxConns = 6;
		InternetSetOptionW(hInet, INTERNET_OPTION_MAX_CONNS_PER_SERVER, &maxConns, sizeof(maxConns));
		InternetSetOptionW(hInet, INTERNET_OPTION_MAX_CONNS_PER_1_0_SERVER, &maxConns, sizeof(maxConns));
		DWORD headTimeout = 5000;
		InternetSetOptionW(hInet, INTERNET_OPTION_CONNECT_TIMEOUT, &headTimeout, sizeof(headTimeout));
		InternetSetOptionW(hInet, INTERNET_OPTION_RECEIVE_TIMEOUT, &headTimeout, sizeof(headTimeout));
		InternetSetOptionW(hInet, INTERNET_OPTION_SEND_TIMEOUT, &headTimeout, sizeof(headTimeout));
	}

	// 2) HEAD 一括確認（最大 4 並列 Keep-Alive）
	bool headAnyReached = false;
	{
		TacBgmBatchShared sh = {};
		sh.hInet = hInet;
		sh.jobs = jobs;
		sh.nJobs = nJobs;
		sh.queueIdx = checkQueue;
		sh.nQueue = nCheck;
		const int nWorkers = (nCheck < 4) ? nCheck : 4;
		HANDLE th[4] = {};
		int started = 0;
		for (int w = 0; w < nWorkers; ++w) {
			HANDLE h = CreateThread(NULL, 0, TacBgmHeadWorker, &sh, 0, NULL);
			if (h) th[started++] = h;
		}
		if (started == 0) {
			TacBgmHeadWorker(&sh);
		} else {
			for (int waitIdx = 0; waitIdx < started; ) {
				if (WaitWorkerDone(th[waitIdx]))
					++waitIdx;
			}
			for (int w = 0; w < started; ++w)
				CloseHandle(th[w]);
		}
		headAnyReached = (InterlockedCompareExchange(&sh.anyReached, 0, 0) > 0);
	}

	if (IsUpdateBusyCancelled()) {
		InternetCloseHandle(hInet);
		return false;
	}
	if (!headAnyReached) {
		InternetCloseHandle(hInet);
		if (outOffline) *outOffline = true;
		return false;
	}

	int dlQueue[32] = {};
	int nWant = 0;
	LONGLONG totalBytes = 0;
	for (int i = 0; i < nJobs; ++i) {
		if (!jobs[i].wantDl) continue;
		dlQueue[nWant++] = i;
		totalBytes += (LONGLONG)jobs[i].serverBytes;
	}
	if (nWant < 1) {
		InternetCloseHandle(hInet);
		return true;
	}

	// 3) 半分（11 ファイル）以上変化・不足がある場合は oxz まとめアーカイブをダウンロードして展開
	if (nWant >= kTacBgmOxzHalfThreshold) {
		InternetCloseHandle(hInet);
		hInet = NULL;
		const bool oxzOk = DownloadAndExtractTacBgmOxz(isHires, dir, targetDir, title, jobs, nJobs);
		if (IsUpdateBusyCancelled())
			return false;
		if (oxzOk)
			return true;

		hInet = InternetOpenW(L"oggUpdateCheck/1.0", INTERNET_OPEN_TYPE_PRECONFIG, NULL, NULL, 0);
		if (!hInet)
			return true;
		UpdateBusyInetTune(hInet);
		ULONG maxConns = 6;
		InternetSetOptionW(hInet, INTERNET_OPTION_MAX_CONNS_PER_SERVER, &maxConns, sizeof(maxConns));
		InternetSetOptionW(hInet, INTERNET_OPTION_MAX_CONNS_PER_1_0_SERVER, &maxConns, sizeof(maxConns));
	}

	// 4) 少数（1〜10 曲）の更新時は対象曲のみ並列 Keep-Alive DL
	CreateDirectory(dir, NULL);
	if (isHires)
		CreateDirectory(hiresDir, NULL);
	{
		DWORD dlTimeout = 20000;
		InternetSetOptionW(hInet, INTERNET_OPTION_CONNECT_TIMEOUT, &dlTimeout, sizeof(dlTimeout));
		InternetSetOptionW(hInet, INTERNET_OPTION_RECEIVE_TIMEOUT, &dlTimeout, sizeof(dlTimeout));
		InternetSetOptionW(hInet, INTERNET_OPTION_SEND_TIMEOUT, &dlTimeout, sizeof(dlTimeout));
	}

	UpdateBusyPaintLive(TacFormatBgmReceiveText(title, 0), 0);

	{
		TacBgmBatchShared sh = {};
		sh.hInet = hInet;
		sh.jobs = jobs;
		sh.nJobs = nJobs;
		sh.queueIdx = dlQueue;
		sh.nQueue = nWant;
		sh.totalBytes = totalBytes;
		const int nWorkers = (nWant < 4) ? nWant : 4;
		HANDLE th[4] = {};
		int started = 0;
		for (int w = 0; w < nWorkers; ++w) {
			HANDLE h = CreateThread(NULL, 0, TacBgmDlWorker, &sh, 0, NULL);
			if (h) th[started++] = h;
		}
		int shownPct = 0;
		DWORD lastPaint = GetTickCount();
		if (started == 0) {
			TacBgmDlWorker(&sh);
		} else {
			for (int waitIdx = 0; waitIdx < started; ) {
				if (WaitWorkerDone(th[waitIdx])) {
					++waitIdx;
					continue;
				}
				const LONGLONG doneB = InterlockedCompareExchange64(&sh.doneBytes, 0, 0);
				const LONGLONG totB = InterlockedCompareExchange64(&sh.totalBytes, 0, 0);
				const LONG doneF = InterlockedCompareExchange(&sh.doneFiles, 0, 0);
				int pct = 0;
				if (totB > 0)
					pct = (int)((doneB * 100LL) / (totB > doneB ? totB : doneB));
				else if (nWant > 0)
					pct = (int)((doneF * 100L) / nWant);
				if (pct > 99) pct = 99;
				if (pct < shownPct) pct = shownPct;
				const DWORD now = GetTickCount();
				if (!IsUpdateBusyCancelled() && (pct != shownPct || (now - lastPaint) >= 120)) {
					shownPct = pct;
					lastPaint = now;
					UpdateBusyPaintLive(TacFormatBgmReceiveText(title, shownPct), shownPct);
				}
			}
			for (int w = 0; w < started; ++w)
				CloseHandle(th[w]);
		}
		if (!IsUpdateBusyCancelled())
			UpdateBusyPaintLive(TacFormatBgmReceiveText(title, 100), 100);
	}

	InternetCloseHandle(hInet);

	if (IsUpdateBusyCancelled()) {
		for (int k = 0; k < nWant; ++k)
			DeleteFileW(jobs[dlQueue[k]].tmpPath);
		return false;
	}

	PlaceDownloadedTacBgmFiles(dir, hiresDir, tempPath, jobs, dlQueue, nWant);
	return true;
}

void EnsureTacticsHiresAvailable(bool refreshIfNewer)
{
	CScopedBonusModalGuard modalGuard;
	if (!modalGuard.Acquired())
		return;
	SyncTacticsBgmMode(true, refreshIfNewer);
}

static bool TacBgmLocalReady(bool isHires);

void TacBgmQualitySet(int hires)
{
	CScopedBonusModalGuard modalGuard;
	if (!modalGuard.Acquired())
		return;
	hires = hires ? 1 : 0;
	const int prevHires = savedata.tacBgmHires ? 1 : 0;
	if (savedata.tacBgmHires != hires) {
		savedata.tacBgmHires = hires;
		MpPersistSavedataQuick();
	}
	TacAudioReleaseBgmForUpdate();
	bool offline = false;
	const bool ok = SyncTacticsBgmMode(hires != 0, true, &offline);
	if (!ok && (IsUpdateBusyCancelled() || (offline && !TacBgmLocalReady(hires != 0)))) {
		if (savedata.tacBgmHires != prevHires) {
			savedata.tacBgmHires = prevHires;
			MpPersistSavedataQuick();
		}
		if (offline && !IsUpdateBusyCancelled()) {
			modalGuard.Release();
			AfxMessageBox(BonusNoNetworkMessage(TacBgmModeTitle(hires != 0)));
		}
	}
	TacAudioApplyQuality();
}

void EnsureD3dCompilerAvailable()
{
	const CString destPath = D3dCompilerExeBesidePath();
	if (D3dCompilerFileLooksOk(destPath))
		return;

	TCHAR tempPath[MAX_PATH] = { 0 };
	GetTempPath(MAX_PATH, tempPath);
	CString extractDir;
	extractDir.Format(_T("%sogg_update_extract"), tempPath);
	CString extracted;
	extracted.Format(_T("%s\\%s"), (LPCTSTR)extractDir, TARGET_D3D_NAME);

	if (!D3dCompilerFileLooksOk(extracted)) {
		DWORD dwFlags = 0;
		if (!InternetGetConnectedState(&dwFlags, 0))
			return;
		if (InterlockedCompareExchange(&g_startupPrefetch.done, 0, 0) != 0 && g_startupPrefetch.offline)
			return;
		time_t serverTime = 0;
		CString updateUrl;
		if (InterlockedCompareExchange(&g_startupPrefetch.done, 0, 0) != 0 && g_startupPrefetch.updateUrl[0]) {
			updateUrl = g_startupPrefetch.updateUrl;
			serverTime = g_startupPrefetch.updateModified;
		} else {
			updateUrl = ResolveUpdateUrl(&serverTime);
		}
		if (updateUrl.IsEmpty())
			return;
		CString zipPath;
		zipPath.Format(_T("%sogg_d3d_fetch%s"), tempPath, UpdateArchiveExt(updateUrl));
		CreateDirectory(extractDir, NULL);
		if (!HttpDownloadToFile(updateUrl, zipPath))
			return;
		UpdateBusyShowExtract(NULL);
		ExtractZipToDir(zipPath, extractDir, TARGET_D3D_NAME, UPDATE_D3D_MIN_BYTES, true);
		DeleteFile(zipPath);
	}
	if (!D3dCompilerFileLooksOk(extracted))
		return;

	/* 直接コピーできるなら先に置く（書込不可なら bat+UAC 相当は更新と同様に bat 側） */
	CopyFile(extracted, destPath, FALSE);

	TCHAR batPath[MAX_PATH] = { 0 };
	_stprintf_s(batPath, _T("%sogg_d3d_place.bat"), tempPath);
	CFile bat;
	if (!bat.Open(batPath, CFile::modeCreate | CFile::modeWrite | CFile::shareExclusive))
		return;

	CStringA extractDirA(extractDir);
	CStringA destPathA(destPath);
	CStringA dllNameA(TARGET_D3D_NAME);
	TCHAR exePath[MAX_PATH] = { 0 };
	GetModuleFileName(NULL, exePath, MAX_PATH);
	CStringA exePathA(exePath);
	CStringA cmdArgsA;
	{
		CWinApp* pApp = AfxGetApp();
		if (pApp && pApp->m_lpCmdLine && pApp->m_lpCmdLine[0])
			cmdArgsA = CStringA(pApp->m_lpCmdLine);
		cmdArgsA.Trim();
		cmdArgsA.Replace("%", "%%");
	}
	CStringA exeDirA = destPathA;
	{
		const int slash = exeDirA.ReverseFind('\\');
		if (slash >= 0)
			exeDirA = exeDirA.Left(slash);
	}

	CStringA batContentA;
	batContentA.Format(
		"@echo off\r\n"
		"ping -n 3 127.0.0.1 >nul\r\n"
		"copy /y \"%s\\%s\" \"%s\" >nul 2>&1\r\n"
		"cd /d \"%s\"\r\n"
		"start \"\" \"%s\" %s\r\n"
		"del \"%%~f0\"\r\n",
		(LPCSTR)extractDirA, (LPCSTR)dllNameA, (LPCSTR)destPathA,
		(LPCSTR)exeDirA,
		(LPCSTR)exePathA, (LPCSTR)cmdArgsA);
	bat.Write(batContentA, batContentA.GetLength());
	bat.Close();

	const HINSTANCE hShell = ShellExecute(NULL, _T("open"), batPath, NULL, tempPath, SW_HIDE);
	if ((INT_PTR)hShell <= 32)
		return;
	exit(0);
}

static bool HostExeFileLooksOk(LPCTSTR path)
{
	return IsLikelyPeExe(path, UPDATE_HOST_EXE_MIN_BYTES);
}

static CString HostExeBesidePath()
{
	TCHAR exePath[MAX_PATH] = { 0 };
	GetModuleFileName(NULL, exePath, MAX_PATH);
	CString dir(exePath);
	const int slash = dir.ReverseFind(_T('\\'));
	if (slash >= 0)
		dir = dir.Left(slash + 1);
	else
		dir.Empty();
	return dir + TARGET_HOST_EXE_NAME;
}

static CString HostExeDirOf(const CString& destPath)
{
	CString dir = destPath;
	const int slash = dir.ReverseFind(_T('\\'));
	if (slash >= 0)
		dir = dir.Left(slash);
	else
		dir.Empty();
	return dir;
}

static CString UpdateDownloadsDir()
{
	CString destDir;
	PWSTR downloadsW = NULL;
	if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Downloads, 0, NULL, &downloadsW)) && downloadsW)
	{
		destDir.Format(_T("%s\\oggYSEDbgm_update"), downloadsW);
		CoTaskMemFree(downloadsW);
		return destDir;
	}
	TCHAR profile[MAX_PATH] = { 0 };
	if (FAILED(SHGetFolderPath(NULL, CSIDL_PROFILE, NULL, SHGFP_TYPE_CURRENT, profile)) || profile[0] == 0)
		return destDir;
	destDir.Format(_T("%s\\Downloads\\oggYSEDbgm_update"), profile);
	return destDir;
}

static bool CopyHostIfOk(const CString& src, const CString& dest)
{
	if (!HostExeFileLooksOk(src))
		return false;
	if (src.CompareNoCase(dest) == 0)
		return true;
	SetFileAttributes(dest, FILE_ATTRIBUTE_NORMAL);
	DeleteFile(dest);
	if (!CopyFile(src, dest, FALSE))
		return false;
	return HostExeFileLooksOk(dest);
}

static bool ExtractHostFromZipIfNeeded(const CString& zipPath, const CString& extractDir)
{
	if (GetPathFileSize(zipPath) < UPDATE_ZIP_MIN_BYTES)
		return false;
	CreateDirectory(extractDir, NULL);
	return ExtractZipToDir(zipPath, extractDir, TARGET_HOST_EXE_NAME, UPDATE_HOST_EXE_MIN_BYTES);
}

void EnsureOggHost32Available()
{
	const CString destPath = HostExeBesidePath();
	if (HostExeFileLooksOk(destPath)) {
		OggPurgeObsoleteKpiHost32();
		return;
	}

	TCHAR tempPath[MAX_PATH] = { 0 };
	GetTempPath(MAX_PATH, tempPath);
	CString extractDir;
	extractDir.Format(_T("%sogg_update_extract"), tempPath);
	CString extracted;
	extracted.Format(_T("%s\\%s"), (LPCTSTR)extractDir, TARGET_HOST_EXE_NAME);

	if (!HostExeFileLooksOk(extracted)) {
		CString leftoverZst;
		leftoverZst.Format(_T("%sogg_update.oxz"), tempPath);
		ExtractHostFromZipIfNeeded(leftoverZst, extractDir);
	}
	if (!HostExeFileLooksOk(extracted)) {
		CString leftover7z;
		leftover7z.Format(_T("%sogg_update.7z"), tempPath);
		ExtractHostFromZipIfNeeded(leftover7z, extractDir);
	}
	if (!HostExeFileLooksOk(extracted)) {
		CString leftoverZip;
		leftoverZip.Format(_T("%sogg_update.zip"), tempPath);
		ExtractHostFromZipIfNeeded(leftoverZip, extractDir);
	}
	if (!HostExeFileLooksOk(extracted)) {
		const CString dlDir = UpdateDownloadsDir();
		if (!dlDir.IsEmpty()) {
			CString dlHost;
			dlHost.Format(_T("%s\\%s"), (LPCTSTR)dlDir, TARGET_HOST_EXE_NAME);
			if (HostExeFileLooksOk(dlHost))
				extracted = dlHost;
			else {
				CString dlZst;
				dlZst.Format(_T("%s\\ogg_update.oxz"), (LPCTSTR)dlDir);
				if (ExtractHostFromZipIfNeeded(dlZst, extractDir))
					extracted.Format(_T("%s\\%s"), (LPCTSTR)extractDir, TARGET_HOST_EXE_NAME);
				if (!HostExeFileLooksOk(extracted)) {
					CString dl7z;
					dl7z.Format(_T("%s\\ogg_update.7z"), (LPCTSTR)dlDir);
					if (ExtractHostFromZipIfNeeded(dl7z, extractDir))
						extracted.Format(_T("%s\\%s"), (LPCTSTR)extractDir, TARGET_HOST_EXE_NAME);
				}
				if (!HostExeFileLooksOk(extracted)) {
					CString dlZip;
					dlZip.Format(_T("%s\\ogg_update.zip"), (LPCTSTR)dlDir);
					if (ExtractHostFromZipIfNeeded(dlZip, extractDir))
						extracted.Format(_T("%s\\%s"), (LPCTSTR)extractDir, TARGET_HOST_EXE_NAME);
				}
			}
		}
	}
	if (!HostExeFileLooksOk(extracted)) {
		DWORD dwFlags = 0;
		if (!InternetGetConnectedState(&dwFlags, 0))
			return;
		if (InterlockedCompareExchange(&g_startupPrefetch.done, 0, 0) != 0 && g_startupPrefetch.offline)
			return;
		time_t serverTime = 0;
		CString updateUrl;
		if (InterlockedCompareExchange(&g_startupPrefetch.done, 0, 0) != 0 && g_startupPrefetch.updateUrl[0]) {
			updateUrl = g_startupPrefetch.updateUrl;
			serverTime = g_startupPrefetch.updateModified;
		} else {
			updateUrl = ResolveUpdateUrl(&serverTime);
		}
		if (updateUrl.IsEmpty())
			return;
		CString zipPath;
		zipPath.Format(_T("%sogg_host_fetch%s"), tempPath, UpdateArchiveExt(updateUrl));
		CreateDirectory(extractDir, NULL);
		if (!HttpDownloadToFile(updateUrl, zipPath))
			return;
		UpdateBusyShowExtract(NULL);
		ExtractZipToDir(zipPath, extractDir, TARGET_HOST_EXE_NAME, UPDATE_HOST_EXE_MIN_BYTES);
		DeleteFile(zipPath);
		extracted.Format(_T("%s\\%s"), (LPCTSTR)extractDir, TARGET_HOST_EXE_NAME);
	}
	if (!HostExeFileLooksOk(extracted))
		return;

	CopyHostIfOk(extracted, destPath);

	TCHAR batPath[MAX_PATH] = { 0 };
	_stprintf_s(batPath, _T("%sogg_host_place.bat"), tempPath);
	CFile bat;
	if (!bat.Open(batPath, CFile::modeCreate | CFile::modeWrite | CFile::shareExclusive))
		return;

	CStringA extractSrcA(extracted);
	CStringA destPathA(destPath);
	CStringA hostNameA(TARGET_HOST_EXE_NAME);
	TCHAR exePath[MAX_PATH] = { 0 };
	GetModuleFileName(NULL, exePath, MAX_PATH);
	CStringA exePathA(exePath);
	CStringA cmdArgsA;
	{
		CWinApp* pApp = AfxGetApp();
		if (pApp && pApp->m_lpCmdLine && pApp->m_lpCmdLine[0])
			cmdArgsA = CStringA(pApp->m_lpCmdLine);
		cmdArgsA.Trim();
		cmdArgsA.Replace("%", "%%");
	}
	const CString exeDir = HostExeDirOf(destPath);
	CStringA exeDirA(exeDir);

	CStringA batContentA;
	batContentA.Format(
		"@echo off\r\n"
		"ping -n 3 127.0.0.1 >nul\r\n"
		"taskkill /IM %s /F >nul 2>&1\r\n"
		"taskkill /IM KpiHost64.exe /F >nul 2>&1\r\n"
		"copy /y \"%s\" \"%s\" >nul 2>&1\r\n"
		"del /f /q \"%s\\KpiHost64.exe\" >nul 2>&1\r\n"
		"cd /d \"%s\"\r\n"
		"start \"\" \"%s\" %s\r\n"
		"del \"%%~f0\"\r\n",
		(LPCSTR)hostNameA,
		(LPCSTR)extractSrcA, (LPCSTR)destPathA,
		(LPCSTR)exeDirA,
		(LPCSTR)exeDirA,
		(LPCSTR)exePathA, (LPCSTR)cmdArgsA);
	bat.Write(batContentA, batContentA.GetLength());
	bat.Close();

	OggPurgeObsoleteKpiHost32();

	const HINSTANCE hShell = ShellExecute(NULL, _T("open"), batPath, NULL, tempPath, SW_HIDE);
	if ((INT_PTR)hShell <= 32)
		return;
	exit(0);
}

static bool BonusMkDir(const CString& path)
{
	if (path.IsEmpty()) return false;
	DWORD a = GetFileAttributes(path);
	if (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY)) return true;
	int p = path.ReverseFind(_T('\\'));
	if (p > 2) BonusMkDir(path.Left(p));
	return CreateDirectory(path, NULL) != FALSE || GetLastError() == ERROR_ALREADY_EXISTS;
}

static __int64 BonusReadUtc(const CString& path)
{
	FILE* f = NULL;
	if (_tfopen_s(&f, path, _T("rb")) != 0 || !f) return 0;
	char buf[64] = {};
	size_t n = fread(buf, 1, 63, f);
	fclose(f);
	if (!n) return 0;
	return _atoi64(buf);
}

static void BonusWriteUtc(const CString& path, __int64 utc)
{
	FILE* f = NULL;
	if (_tfopen_s(&f, path, _T("wb")) != 0 || !f) return;
	fprintf(f, "%lld\n", (long long)utc);
	fclose(f);
}

namespace {
struct BonusDlShared {
	wchar_t url[512];
	wchar_t localPath[MAX_PATH * 2];
	volatile LONGLONG doneBytes;
	volatile LONGLONG totalBytes;
	volatile LONG ok;
};

static DWORD WINAPI BonusDlWorkerProc(LPVOID param)
{
	BonusDlShared* sh = (BonusDlShared*)param;
	sh->ok = 0;
	if (IsUpdateBusyCancelled())
		return 0;
	DeleteFileW(sh->localPath);
	HINTERNET hInternet = InternetOpenW(L"oggYSEDbgm-bonus/1.0", INTERNET_OPEN_TYPE_PRECONFIG, NULL, NULL, 0);
	if (!hInternet)
		return 0;
	UpdateBusyInetTune(hInternet);
	DWORD connTimeout = 10000;
	DWORD ioTimeout = 20000;
	InternetSetOptionW(hInternet, INTERNET_OPTION_CONNECT_TIMEOUT, &connTimeout, sizeof(connTimeout));
	InternetSetOptionW(hInternet, INTERNET_OPTION_RECEIVE_TIMEOUT, &ioTimeout, sizeof(ioTimeout));
	InternetSetOptionW(hInternet, INTERNET_OPTION_SEND_TIMEOUT, &connTimeout, sizeof(connTimeout));
	DWORD flags = INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE | INTERNET_FLAG_PRAGMA_NOCACHE
		| INTERNET_FLAG_KEEP_CONNECTION | INTERNET_FLAG_NO_UI
		| INTERNET_FLAG_SECURE | INTERNET_FLAG_IGNORE_CERT_DATE_INVALID | INTERNET_FLAG_IGNORE_CERT_CN_INVALID;
	wchar_t noCache[640] = {};
	swprintf_s(noCache, L"%s?t=%lld", sh->url, (long long)time(NULL));
	HINTERNET hConnect = InternetOpenUrlW(hInternet, noCache, NULL, 0, flags, 0);
	if (!hConnect) {
		InternetCloseHandle(hInternet);
		return 0;
	}
	if (IsUpdateBusyCancelled()) {
		InternetCloseHandle(hConnect);
		InternetCloseHandle(hInternet);
		return 0;
	}
	UpdateBusyInetTune(hConnect);
	DWORD statusCode = 0, statusLen = sizeof(statusCode);
	if (!HttpQueryInfoW(hConnect, HTTP_QUERY_STATUS_CODE | HTTP_QUERY_FLAG_NUMBER, &statusCode, &statusLen, NULL) || statusCode != 200) {
		InternetCloseHandle(hConnect);
		InternetCloseHandle(hInternet);
		return 0;
	}
	ULONGLONG contentLen = 0;
	char lenBuf[64] = {};
	DWORD lenBufLen = sizeof(lenBuf);
	if (HttpQueryInfoA(hConnect, HTTP_QUERY_CONTENT_LENGTH, lenBuf, &lenBufLen, NULL))
		contentLen = (ULONGLONG)_atoi64(lenBuf);
	InterlockedExchange64(&sh->totalBytes, (LONGLONG)contentLen);

	HANDLE hOut = CreateFileW(sh->localPath, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
		FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, NULL);
	if (hOut == INVALID_HANDLE_VALUE) {
		InternetCloseHandle(hConnect);
		InternetCloseHandle(hInternet);
		return 0;
	}
	const DWORD kChunk = 64 * 1024;
	BYTE* buf = (BYTE*)malloc(kChunk);
	if (!buf) {
		CloseHandle(hOut);
		DeleteFileW(sh->localPath);
		InternetCloseHandle(hConnect);
		InternetCloseHandle(hInternet);
		return 0;
	}
	DWORD bytesRead = 0;
	ULONGLONG total = 0;
	BOOL readOk = TRUE;
	while (!IsUpdateBusyCancelled() && (readOk = InternetReadFile(hConnect, buf, kChunk, &bytesRead)) != FALSE && bytesRead > 0) {
		DWORD written = 0;
		if (!WriteFile(hOut, buf, bytesRead, &written, NULL) || written != bytesRead) {
			readOk = FALSE;
			break;
		}
		total += bytesRead;
		InterlockedExchangeAdd64(&sh->doneBytes, (LONGLONG)bytesRead);
	}
	if (IsUpdateBusyCancelled())
		readOk = FALSE;
	free(buf);
	CloseHandle(hOut);
	InternetCloseHandle(hConnect);
	InternetCloseHandle(hInternet);
	if (!readOk || total < 1024 || (contentLen > 0 && total != contentLen)) {
		DeleteFileW(sh->localPath);
		return 0;
	}
	InterlockedExchange(&sh->ok, 1);
	return 0;
}

struct ZpaqWorkerShared {
	wchar_t arcPath[MAX_PATH * 2];
	wchar_t stageDir[MAX_PATH * 2];
	volatile LONG rc;
};

static DWORD WINAPI ZpaqExtractWorkerProc(LPVOID param)
{
	ZpaqWorkerShared* zp = (ZpaqWorkerShared*)param;
	zp->rc = ZpaqExtractToDirW(zp->arcPath, zp->stageDir);
	return 0;
}
} // namespace

static int RunZpaqExtractCancelable(const CString& arcPath, const CString& stageDir)
{
	if (IsUpdateBusyCancelled())
		return -1;
	ZpaqWorkerShared zp = {};
	wcscpy_s(zp.arcPath, arcPath);
	wcscpy_s(zp.stageDir, stageDir);
	zp.rc = -1;
	HANDLE hThread = CreateThread(NULL, 0, ZpaqExtractWorkerProc, &zp, 0, NULL);
	if (!hThread)
		return ZpaqExtractToDirW(arcPath, stageDir);
	while (!WaitWorkerDone(hThread)) {
	}
	CloseHandle(hThread);
	if (IsUpdateBusyCancelled())
		return -1;
	return (int)zp.rc;
}

static bool BonusDownload(const CString& url, const CString& localPath, const CString& title)
{
	if (IsUpdateBusyCancelled())
		return false;
	BonusDlShared sh = {};
	wcscpy_s(sh.url, url);
	wcscpy_s(sh.localPath, localPath);
	HANDLE hThread = CreateThread(NULL, 0, BonusDlWorkerProc, &sh, 0, NULL);
	if (!hThread) {
		BonusDlWorkerProc(&sh);
		return sh.ok != 0 && !IsUpdateBusyCancelled();
	}
	int shownPct = 0;
	DWORD lastPaint = GetTickCount();
	while (!WaitWorkerDone(hThread)) {
		const LONGLONG doneB = InterlockedCompareExchange64(&sh.doneBytes, 0, 0);
		const LONGLONG totB = InterlockedCompareExchange64(&sh.totalBytes, 0, 0);
		int pct = (totB > 0) ? (int)((doneB * 100LL) / totB) : 0;
		if (pct > 99) pct = 99;
		if (pct < shownPct) pct = shownPct;
		const DWORD now = GetTickCount();
		if (!IsUpdateBusyCancelled() && (pct != shownPct || (now - lastPaint) >= 120)) {
			shownPct = pct;
			lastPaint = now;
			UpdateBusyPaintLive(TacFormatBgmReceiveText(title, shownPct), shownPct);
		}
	}
	CloseHandle(hThread);
	if (IsUpdateBusyCancelled() || sh.ok == 0) {
		DeleteFile(localPath);
		return false;
	}
	UpdateBusyPaintLive(TacFormatBgmReceiveText(title, 100), 100);
	return true;
}

static bool BonusSafeRel(const wchar_t* name)
{
	if (!name || !name[0]) return false;
	if (name[0] == L'\\' || name[0] == L'/') return false;
	if (name[1] == L':') return false;
	for (const wchar_t* p = name; *p; ++p) {
		if (p[0] == L'.' && p[1] == L'.' && (p[2] == L'\\' || p[2] == L'/' || p[2] == 0)) return false;
	}
	return true;
}

static void UpdateRmTree(const CString& dir)
{
	CFileFind ff;
	BOOL more = ff.FindFile(dir + _T("\\*.*"));
	while (more) {
		more = ff.FindNextFile();
		if (ff.IsDots()) continue;
		if (ff.IsDirectory())
			UpdateRmTree(ff.GetFilePath());
		else
			DeleteFile(ff.GetFilePath());
	}
	RemoveDirectory(dir);
}

static void BonusMkDirDeep(const CString& path)
{
	for (int i = 3; i < path.GetLength(); ++i) {
		if (path[i] == _T('\\'))
			CreateDirectory(path.Left(i), NULL);
	}
	CreateDirectory(path, NULL);
}

static void BonusCopyTree(const CString& dir, const CString& rel, const CString& destRoot, bool* any)
{
	CFileFind ff;
	BOOL more = ff.FindFile(dir + _T("\\*.*"));
	while (more) {
		more = ff.FindNextFile();
		if (ff.IsDots()) continue;
		CString name = rel.IsEmpty() ? ff.GetFileName() : (rel + _T("\\") + ff.GetFileName());
		if (!BonusSafeRel(name)) continue;
		if (ff.IsDirectory()) {
			BonusMkDirDeep(destRoot + _T("\\") + name);
			BonusCopyTree(ff.GetFilePath(), name, destRoot, any);
			continue;
		}
		CString dest = destRoot + _T("\\") + name;
		const int slash = dest.ReverseFind(_T('\\'));
		if (slash > 0)
			BonusMkDirDeep(dest.Left(slash));
		if (CopyFile(ff.GetFilePath(), dest, FALSE))
			*any = true;
	}
}

static bool BonusExtract7z(const CString& arcPath, const CString& destRoot, const CString& title)
{
	if (IsUpdateBusyCancelled())
		return false;
	if (ZpaqPathIsW(arcPath)) {
		CString t;
		t.Format(LL14(
			L"%sを展開しています…",
			L"Extracting %s…",
			L"Extraction de %s…",
			L"Estrazione di %s…",
			L"Extrayendo %s…",
			L"%s 푸는 중…",
			L"正在解压%s…",
			L"جارٍ استخراج %s…",
			L"Распаковка «%s»…",
			L"%s wird entpackt…",
			L"A extrair %s…",
			L"%s uitpakken…",
			L"Rozpakowywanie: %s…",
			L"%s açılıyor…"), (LPCTSTR)title);
		UpdateBusyPaintLive(t, -1);
		TCHAR tempRoot[MAX_PATH] = {};
		GetTempPath(MAX_PATH, tempRoot);
		CString stage;
		stage.Format(_T("%sogg_zpaq_bonus_%u"), tempRoot, GetTickCount());
		CreateDirectory(stage, NULL);
		if (RunZpaqExtractCancelable(arcPath, stage) != 0 || IsUpdateBusyCancelled()) {
			UpdateRmTree(stage);
			return false;
		}
		bool any = false;
		BonusCopyTree(stage, _T(""), destRoot, &any);
		UpdateRmTree(stage);
		return any;
	}
	SevenZipArc a;
	if (!SevenZipOpenW(&a, arcPath)) return false;
	bool any = false;
	UInt32 n = a.db.NumFiles;
	for (UInt32 i = 0; i < n; i++) {
		if (IsUpdateBusyCancelled()) { SevenZipClose(&a); return false; }
		if (SzArEx_IsDir(&a.db, i)) continue;
		wchar_t name[1024] = {};
		if (!SevenZipFileNameW(&a, i, name, 1024) || !BonusSafeRel(name)) continue;
		const Byte* data = NULL;
		size_t sz = 0;
		if (!SevenZipExtractIndex(&a, i, &data, &sz) || !data) { SevenZipClose(&a); return false; }
		CString out = destRoot + _T("\\") + CString(name);
		int sl = out.ReverseFind(_T('\\'));
		if (sl > 0) BonusMkDir(out.Left(sl));
		CFile f;
		if (!f.Open(out, CFile::modeCreate | CFile::modeWrite | CFile::shareExclusive)) {
			const DWORD e = GetLastError();
			if (e == ERROR_SHARING_VIOLATION || e == ERROR_LOCK_VIOLATION || e == ERROR_USER_MAPPED_FILE)
				continue;
			SevenZipClose(&a);
			return false;
		}
		bool ok = true;
		try { if (sz) f.Write(data, (UINT)sz); }
		catch (CFileException* e) { e->Delete(); ok = false; }
		f.Close();
		if (!ok) { DeleteFile(out); SevenZipClose(&a); return false; }
		any = true;
		int pct = n ? (int)(((i + 1) * 100) / n) : 100;
		if (UpdateBusyLiveDue(pct)) {
			CString t;
			t.Format(LL14(
				L"%sを展開しています…\n%d%%",
				L"Extracting %s…\n%d%%",
				L"Extraction de %s…\n%d%%",
				L"Estrazione di %s…\n%d%%",
				L"Extrayendo %s…\n%d%%",
				L"%s 푸는 중…\n%d%%",
				L"正在解压%s…\n%d%%",
				L"جارٍ استخراج %s…\n%d%%",
				L"Распаковка «%s»…\n%d%%",
				L"%s wird entpackt…\n%d%%",
				L"A extrair %s…\n%d%%",
				L"%s uitpakken…\n%d%%",
				L"Rozpakowywanie: %s…\n%d%%",
				L"%s açılıyor…\n%d%%"), (LPCTSTR)title, pct);
			UpdateBusyPaintLive(t, pct);
		}
	}
	SevenZipClose(&a);
	return any && !IsUpdateBusyCancelled();
}

static bool BonusFileThere(const CString& path)
{
	return GetFileAttributes(path) != INVALID_FILE_ATTRIBUTES;
}

static bool BonusBinsThere(int kind, const CString& root)
{
	static const TCHAR* kPack[3][40] = {
		{
			_T("meiro\\m_pbr.bin"),
			_T("meiro\\m_wall0.png"), _T("meiro\\m_wall1.png"), _T("meiro\\m_wall2.png"), _T("meiro\\m_wall3.png"),
			_T("meiro\\m_wall0_d.png"), _T("meiro\\m_wall1_d.png"), _T("meiro\\m_wall2_d.png"), _T("meiro\\m_wall3_d.png"),
			_T("meiro\\m_floor0.png"), _T("meiro\\m_floor1.png"), _T("meiro\\m_floor2.png"), _T("meiro\\m_floor3.png"),
			_T("meiro\\m_floor0_d.png"), _T("meiro\\m_floor1_d.png"), _T("meiro\\m_floor2_d.png"), _T("meiro\\m_floor3_d.png"),
			_T("meiro\\m_mirwall.png"), _T("meiro\\m_mirfloor.png"), _T("meiro\\m_item.png"), _T("meiro\\m_gimmick.png"),
			_T("meiro\\m_glass.png"), _T("meiro\\m_brick2.png"), _T("meiro\\m_env.png"), _T("meiro\\m_sky.png"), _T("meiro\\m_sky2.png"),
			NULL
		},
		{
			_T("race\\r_pbr.bin"), _T("race\\r_craft.bin"),
			_T("race\\r_forest.png"), _T("race\\r_ruins.png"), _T("race\\r_oil.png"), _T("race\\r_night.png"),
			_T("race\\r_under.png"), _T("race\\r_grass.png"), _T("race\\r_mesa.png"), _T("race\\r_cloud.png"),
			_T("race\\r_craft.png"), _T("race\\r_band.png"),
			_T("race\\r_forest_d.png"), _T("race\\r_ruins_d.png"), _T("race\\r_oil_d.png"), _T("race\\r_night_d.png"),
			_T("race\\r_under_d.png"), _T("race\\r_grass_d.png"), _T("race\\r_mesa_d.png"), _T("race\\r_cloud_d.png"),
			_T("race\\r_craft_d.png"), _T("race\\r_water.png"), _T("race\\r_water_d.png"),
			_T("race\\r_obs.png"), _T("race\\r_obs_d.png"), _T("race\\r_env.png"), _T("race\\r_env2.png"),
			_T("race\\r_sky.png"), _T("race\\r_sky2.png"), _T("race\\r_sky3.png"), _T("race\\r_sky4.png"),
			_T("race\\r_item.png"), _T("race\\r_wood.png"),
			NULL
		},
		{
			_T("tactics\\tac_tex.bin"), _T("tactics\\tac_assets.bin"), _T("tactics\\tac_sfx.bin"),
			_T("tactics\\tac_mon.bin"), _T("tactics\\tac_gear.bin"), _T("tactics\\tac_ava.bin"),
			_T("tactics\\tac_face.bin"), _T("tactics\\tac_hair.bin"), _T("tactics\\props\\kit.bin"),
			_T("tactics\\cut_cc0.bin"), _T("tactics\\tac_world.bin"),
			NULL
		},
	};
	if (kind < 0 || kind > 2) return false;
	for (int i = 0; i < 40 && kPack[kind][i]; i++) {
		if (!BonusFileThere(root + _T("\\") + kPack[kind][i]))
			return false;
	}
	return true;
}

static bool TacBgmLocalReady(bool isHires)
{
	EnsureTacticsBgmFolder();
	const CString dir = TacticsBgmFolder();
	if (dir.IsEmpty()) return false;
	const CString hiresDir = dir + _T("\\hires");
	if (isHires) {
		const DWORD attr = GetFileAttributes(hiresDir);
		if (attr == INVALID_FILE_ATTRIBUTES || (attr & FILE_ATTRIBUTE_DIRECTORY) == 0)
			return false;
	}
	const int nName = (int)(sizeof(kTacOggNames) / sizeof(kTacOggNames[0]));
	for (int i = 0; i < nName; ++i) {
		if (isHires) {
			TCHAR qull[MAX_PATH] = {};
			TacQullNameOf(kTacOggNames[i], qull, _countof(qull));
			if (!FileLooksLikeQull(hiresDir + _T("\\") + qull))
				return false;
		} else if (!FileStartsWithOggS(dir + _T("\\") + kTacOggNames[i])) {
			return false;
		}
	}
	return true;
}

bool TacticsBgmLocalReady()
{
	return TacBgmLocalReady(savedata.tacBgmHires != 0);
}

static bool TacSyncBgmBeforeOpen(bool* outOffline = NULL)
{
	if (outOffline) *outOffline = false;
	TacAudioReleaseBgmForUpdate();
	const bool useHires = (savedata.tacBgmHires != 0);
	// 揃っているときは起動前の HEAD／モーダル確認を飛ばし、窓を先に出す
	if (TacBgmLocalReady(useHires))
		return true;
	return SyncTacticsBgmMode(useHires, true, outOffline);
}

bool EnsureTacticsBgmReadyForOpen()
{
	CScopedBonusModalGuard modalGuard;
	if (!modalGuard.Acquired())
		return false;
	bool offline = false;
	const bool ok = TacSyncBgmBeforeOpen(&offline);
	if (!ok && offline && !IsUpdateBusyCancelled()) {
		const bool useHires = (savedata.tacBgmHires != 0);
		modalGuard.Release();
		AfxMessageBox(BonusNoNetworkMessage(TacBgmModeTitle(useHires)));
		return false;
	}
	return ok;
}

static CString BonusResourceRoot()
{
	TCHAR exeBuf[MAX_PATH] = {};
	GetModuleFileName(NULL, exeBuf, MAX_PATH);
	CString exe = exeBuf;
	int slash = exe.ReverseFind(_T('\\'));
	if (slash >= 0) exe = exe.Left(slash);
	return exe + _T("\\tacticsbgm\\resource");
}

bool BonusImagesLocal(int kind)
{
	static const TCHAR* kKey[3] = { _T("meiro\\m_wall0.png"), _T("race\\r_forest.png"), _T("tactics\\tac_tex.bin") };
	if (kind < 0 || kind > 2) return false;
	const CString root = BonusResourceRoot();
	return BonusFileThere(root + _T("\\") + kKey[kind]) && BonusBinsThere(kind, root);
}

static const wchar_t* TacticsCombinedTitle()
{
#ifdef RAIRAXX_APP
	return LL14(
		L"タクティクス「らいらXX - シクロネーションムートス-リアダクト」のデータ・BGM",
		L"Tactics \"Raira XX - Cyclonation Mootos-Reduct\" data & BGM",
		L"données et BGM de Tactique « Raira XX - Cyclonation Mootos-Réduit »",
		L"dati e BGM di Tattica \"Raira XX - Cyclonation Mootos-Ridotto\"",
		L"datos y BGM de Tácticas \"Raira XX - Cyclonation Mootos-Reducido\"",
		L"택틱스 「라이라 XX - 사이클로네이션 무토스-리덕트」 데이터 및 BGM",
		L"战棋「莱拉XX - 环旋穆托斯-约化」的数据与BGM",
		L"بيانات وموسيقى تكتيك \"رايرا XX - سيكلونيشن موتوس-ريدكت\"",
		L"данные и музыку Тактики «Райра XX - Циклонейшн Мутоス-Редукт»",
		L"Daten & BGM für Taktik „Raira XX - Cyclonation Mootos-Redukt“",
		L"dados e BGM de Táticas \"Raira XX - Cyclonation Mootos-Reduzido\"",
		L"gegevens en BGM van Tactiek \"Raira XX - Cyclonation Mootos-Gereduceerd\"",
		L"dane i BGM Taktyki „Raira XX - Cyclonation Mootos-Redukt”",
		L"Taktik \"Raira XX - Cyclonation Mootos-İndirgenmiş\" verileri ve BGM");
#else
	return LL14(
		L"タクティクス「らいらX-シクロネーションムートス-」のデータ・BGM",
		L"Tactics \"Raira X - Cyclonation Mootos -\" data & BGM",
		L"données et BGM de Tactique « Raira X - Cyclonation Mootos - »",
		L"dati e BGM di Tattica \"Raira X - Cyclonation Mootos -\"",
		L"datos y BGM de Tácticas \"Raira X - Cyclonation Mootos -\"",
		L"택틱스 「라이라 X-사이클로네이션 무토스-」 데이터 및 BGM",
		L"战棋「莱拉X-环旋穆托斯-」的数据与BGM",
		L"بيانات وموسيقى تكتيك \"رايرا X - سيكلونيشن موتوس -\"",
		L"данные и музыку Тактики «Райра X - Циклонейшн Муто스 -»",
		L"Daten & BGM für Taktik „Raira X - Cyclonation Mootos -“",
		L"dados e BGM de Táticas \"Raira X - Cyclonation Mootos -\"",
		L"gegevens en BGM van Tactiek \"Raira X - Cyclonation Mootos -\"",
		L"dane i BGM Taktyki „Raira X - Cyclonation Mootos -”",
		L"Taktik \"Raira X - Cyclonation Mootos -\" verileri ve BGM");
#endif
}

// タクティクス専用: 単一進捗窓の中でアセットと BGM を並列 HEAD 確認＆並列ダウンロード＆展開する
static bool EnsureTacticsAssetsAndBgmParallel(
	CScopedBonusModalGuard& modalGuard,
	const CString& root,
	const CString& key,
	const CString& utcPath,
	const CString& urlZst,
	const CString& url7z,
	const wchar_t* assetTitle,
	bool& bonusCheckedSlot)
{
	const bool haveAsset = BonusFileThere(key) && BonusBinsThere(2, root);
	const __int64 savedAssetUtc = BonusReadUtc(utcPath);

	EnsureTacticsBgmFolder();
	const CString bgmDir = TacticsBgmFolder();
	const bool useHires = (savedata.tacBgmHires != 0);
	const CString hiresDir = bgmDir + _T("\\hires");
	const CString bgmTargetDir = useHires ? hiresDir : bgmDir;
	const wchar_t* bgmTitle = TacBgmModeTitle(useHires);
	const wchar_t* combinedTitle = TacticsCombinedTitle();

	const bool haveAllBgm = TacBgmLocalReady(useHires);
	if (haveAsset && savedAssetUtc > 0 && bonusCheckedSlot && haveAllBgm)
		return true;

	// オフライン即時判定
	DWORD dwFlags = 0;
	if (!InternetGetConnectedState(&dwFlags, 0)) {
		if (!haveAsset || !haveAllBgm) {
			modalGuard.Release();
			const wchar_t* errSubject = (!haveAsset && !haveAllBgm) ? combinedTitle : (!haveAsset ? assetTitle : bgmTitle);
			AfxMessageBox(BonusNoNetworkMessage(errSubject));
			return false;
		}
		bonusCheckedSlot = true;
		return true;
	}

	const bool needCheckAsset = !(haveAsset && savedAssetUtc > 0 && bonusCheckedSlot);
	const bool needCheckBgm = !haveAllBgm || needCheckAsset;

	const wchar_t* checkSubject = (needCheckAsset && needCheckBgm) ? combinedTitle
		: (needCheckAsset ? assetTitle : bgmTitle);
	UpdateBusyShowBonusCheck(checkSubject);
	if (IsUpdateBusyCancelled())
		return false;

	TCHAR tempPath[MAX_PATH] = { 0 };
	GetTempPath(MAX_PATH, tempPath);

	// BGM ジョブ配列を構築（固定配列・std 不使用）
	const DWORD hiresAttr = useHires ? GetFileAttributes(hiresDir) : 0;
	const bool hiresFolderExists = !useHires
		|| (hiresAttr != INVALID_FILE_ATTRIBUTES && (hiresAttr & FILE_ATTRIBUTE_DIRECTORY) != 0);
	const int nName = (int)(sizeof(kTacOggNames) / sizeof(kTacOggNames[0]));
	TacBgmJob jobs[32] = {};
	int checkQueue[32] = {};
	int nJobs = 0;
	int nCheckBgm = 0;
	int haveBgmCount = 0;

	if (!bgmDir.IsEmpty() && needCheckBgm) {
		for (int i = 0; i < nName && nJobs < 32; ++i) {
			TacBgmJob& j = jobs[nJobs];
			j.isHires = useHires;
			if (useHires) {
				j.minBytes = 1024;
				TacQullNameOf(kTacOggNames[i], j.fileName, _countof(j.fileName));
				const CString dest = hiresDir + _T("\\") + j.fileName;
				wcscpy_s(j.destPath, dest);
				swprintf_s(j.tmpPath, L"%stachi_%d.Hires", tempPath, i);
				swprintf_s(j.url, L"%s%s", TACTICS_HIRES_URL_BASE, j.fileName);
				swprintf_s(j.altUrl, L"%s%s", TACTICS_HIRES_URL_SUB, j.fileName);
				j.haveLocal = hiresFolderExists && FileLooksLikeQull(dest);
			} else {
				j.minBytes = TACTICS_OGG_MIN_BYTES;
				wcscpy_s(j.fileName, kTacOggNames[i]);
				const CString dest = bgmDir + _T("\\") + kTacOggNames[i];
				wcscpy_s(j.destPath, dest);
				swprintf_s(j.tmpPath, L"%stacbgm_%d.ogg", tempPath, i);
				swprintf_s(j.url, L"%s%s", TACTICS_OGG_URL_BASE, kTacOggNames[i]);
				j.altUrl[0] = 0;
				j.haveLocal = FileStartsWithOggS(dest);
			}
			if (j.haveLocal)
				haveBgmCount++;
			j.localUtc = j.haveLocal ? FileWriteTimeUtc(j.destPath) : 0;
			j.needCheck = true;
			checkQueue[nCheckBgm++] = nJobs;
			nJobs++;
		}
	}

	const bool bgmForceOxz = (!bgmDir.IsEmpty() && needCheckBgm && (!hiresFolderExists || haveBgmCount == 0));
	const wchar_t* bgmOxzUrl = useHires ? TACTICS_BGM_HIRES_OXZ_URL : TACTICS_BGM_OGG_OXZ_URL;

	// Phase 1: アセット HEAD (oxz/7z) + BGM HEAD (oxz または個別曲) を同時に完全並列実行！
	HttpHeadItem metaHeads[3] = {};
	int nMetaHeads = 0;
	int idxAssetZst = -1;
	int idxAsset7z = -1;
	int idxBgmOxz = -1;
	if (needCheckAsset) {
		idxAssetZst = nMetaHeads++;
		wcscpy_s(metaHeads[idxAssetZst].url, urlZst);
		idxAsset7z = nMetaHeads++;
		wcscpy_s(metaHeads[idxAsset7z].url, url7z);
	}
	if (!bgmDir.IsEmpty() && needCheckBgm) {
		idxBgmOxz = nMetaHeads++;
		wcscpy_s(metaHeads[idxBgmOxz].url, bgmOxzUrl);
	}

	bool bgmAnyReached = false;
	{
		HINTERNET hInetHead = InternetOpenW(L"oggUpdateCheck/1.0", INTERNET_OPEN_TYPE_PRECONFIG, NULL, NULL, 0);
		if (hInetHead) {
			UpdateBusyInetTune(hInetHead);
			ULONG maxConns = 8;
			InternetSetOptionW(hInetHead, INTERNET_OPTION_MAX_CONNS_PER_SERVER, &maxConns, sizeof(maxConns));
			InternetSetOptionW(hInetHead, INTERNET_OPTION_MAX_CONNS_PER_1_0_SERVER, &maxConns, sizeof(maxConns));
			DWORD headTimeout = 5000;
			InternetSetOptionW(hInetHead, INTERNET_OPTION_CONNECT_TIMEOUT, &headTimeout, sizeof(headTimeout));
			InternetSetOptionW(hInetHead, INTERNET_OPTION_RECEIVE_TIMEOUT, &headTimeout, sizeof(headTimeout));
			InternetSetOptionW(hInetHead, INTERNET_OPTION_SEND_TIMEOUT, &headTimeout, sizeof(headTimeout));

			HttpHeadBatchShared metaSh = {};
			metaSh.hInet = hInetHead;
			metaSh.items = metaHeads;
			metaSh.count = nMetaHeads;
			metaSh.timeoutMs = 5000;
			metaSh.honorCancel = true;

			TacBgmBatchShared bgmHeadSh = {};
			bgmHeadSh.hInet = hInetHead;
			bgmHeadSh.jobs = jobs;
			bgmHeadSh.nJobs = nJobs;
			bgmHeadSh.queueIdx = checkQueue;
			bgmHeadSh.nQueue = (!bgmForceOxz && needCheckBgm && !bgmDir.IsEmpty()) ? nCheckBgm : 0;

			HANDLE th[8] = {};
			int started = 0;

			const int nMetaWorkers = (nMetaHeads > 3) ? 3 : nMetaHeads;
			for (int w = 0; w < nMetaWorkers && started < 8; ++w) {
				HANDLE h = CreateThread(NULL, 0, HttpHeadBatchWorkerProc, &metaSh, 0, NULL);
				if (h) th[started++] = h;
			}
			const int nBgmHeadWorkers = (bgmHeadSh.nQueue > 0)
				? ((bgmHeadSh.nQueue < 4) ? bgmHeadSh.nQueue : 4)
				: 0;
			for (int w = 0; w < nBgmHeadWorkers && started < 8; ++w) {
				HANDLE h = CreateThread(NULL, 0, TacBgmHeadWorker, &bgmHeadSh, 0, NULL);
				if (h) th[started++] = h;
			}

			if (started == 0) {
				if (nMetaHeads > 0) HttpHeadBatchWorkerProc(&metaSh);
				if (bgmHeadSh.nQueue > 0) TacBgmHeadWorker(&bgmHeadSh);
			} else {
				for (int waitIdx = 0; waitIdx < started; ) {
					if (WaitWorkerDone(th[waitIdx]))
						++waitIdx;
				}
				for (int w = 0; w < started; ++w)
					CloseHandle(th[w]);
			}
			bgmAnyReached = (InterlockedCompareExchange(&bgmHeadSh.anyReached, 0, 0) > 0);
			InternetCloseHandle(hInetHead);
		}
	}

	if (IsUpdateBusyCancelled())
		return false;

	bool anyReached = bgmAnyReached;
	for (int i = 0; i < nMetaHeads; ++i) {
		if (metaHeads[i].reachedServer) {
			anyReached = true;
			break;
		}
	}
	if (!anyReached) {
		if (!haveAsset || !haveAllBgm) {
			modalGuard.Release();
			const wchar_t* errSubject = (!haveAsset && !haveAllBgm) ? combinedTitle : (!haveAsset ? assetTitle : bgmTitle);
			AfxMessageBox(BonusNoNetworkMessage(errSubject));
			return false;
		}
		bonusCheckedSlot = true;
		return true;
	}

	// アセット DL 要否判定
	__int64 remoteAsset = 0;
	ULONGLONG assetHeadBytes = 0;
	CString assetUrl = urlZst;
	const TCHAR* assetFetchName = _T("\\_fetch.oxz");
	if (needCheckAsset) {
		if (idxAssetZst >= 0 && metaHeads[idxAssetZst].lastModified > 0) {
			remoteAsset = (__int64)metaHeads[idxAssetZst].lastModified;
			assetHeadBytes = metaHeads[idxAssetZst].contentLength;
			assetUrl = urlZst;
			assetFetchName = _T("\\_fetch.oxz");
		} else if (idxAsset7z >= 0 && metaHeads[idxAsset7z].lastModified > 0) {
			remoteAsset = (__int64)metaHeads[idxAsset7z].lastModified;
			assetHeadBytes = metaHeads[idxAsset7z].contentLength;
			assetUrl = url7z;
			assetFetchName = _T("\\_fetch.7z");
		}
	}
	if (needCheckAsset && remoteAsset <= 0 && !haveAsset) {
		modalGuard.Release();
		AfxMessageBox(BonusNoNetworkMessage(assetTitle));
		return false;
	}
	const bool needAssetDl = needCheckAsset && (remoteAsset > 0) && (!haveAsset || savedAssetUtc <= 0 || remoteAsset > savedAssetUtc);

	// BGM DL 要否判定
	int dlQueue[32] = {};
	int nBgmWant = 0;
	LONGLONG bgmIndTotalBytes = 0;
	if (!bgmForceOxz && needCheckBgm && !bgmDir.IsEmpty()) {
		for (int i = 0; i < nJobs; ++i) {
			if (!jobs[i].wantDl) continue;
			dlQueue[nBgmWant++] = i;
			bgmIndTotalBytes += (LONGLONG)jobs[i].serverBytes;
		}
	}
	const bool bgmOxzAvailable = (idxBgmOxz >= 0 && (metaHeads[idxBgmOxz].statusCode == 200 || metaHeads[idxBgmOxz].lastModified > 0));
	const ULONGLONG bgmOxzHeadBytes = (idxBgmOxz >= 0) ? metaHeads[idxBgmOxz].contentLength : 0;
	bool needBgmDl = false;
	bool bgmUseOxz = false;
	if (!bgmDir.IsEmpty() && needCheckBgm) {
		if (bgmForceOxz) {
			needBgmDl = true;
			bgmUseOxz = bgmOxzAvailable;
			if (!bgmUseOxz) {
				// oxz がサーバーに無い場合は全曲を個別並列 DL
				for (int i = 0; i < nJobs; ++i)
					dlQueue[nBgmWant++] = i;
			}
		} else if (nBgmWant > 0) {
			needBgmDl = true;
			bgmUseOxz = (nBgmWant >= kTacBgmOxzHalfThreshold && bgmOxzAvailable);
		}
	}

	if (!needAssetDl && !needBgmDl) {
		bonusCheckedSlot = true;
		return true;
	}

	// Phase 2: アセットと BGM を同時に完全並列ダウンロード（単一進捗窓・合算進捗バー）
	if (needAssetDl)
		Soft3DReleaseBonusBins();
	if (needBgmDl) {
		TacAudioReleaseBgmForUpdate();
		CreateDirectory(bgmDir, NULL);
		if (useHires)
			CreateDirectory(hiresDir, NULL);
	}

	const wchar_t* dlTitle = (needAssetDl && needBgmDl) ? combinedTitle
		: (needAssetDl ? assetTitle : bgmTitle);
	UpdateBusyPaintLive(TacFormatBgmReceiveText(dlTitle, 0), 0);

	CString assetTmp = root + assetFetchName;
	CString bgmOxzTmp;
	bgmOxzTmp.Format(_T("%stacbgm_%s_pack.oxz"), tempPath, useHires ? _T("hires") : _T("ogg"));

	BonusDlShared assetDl = {};
	BonusDlShared bgmOxzDl = {};
	TacBgmBatchShared bgmBatch = {};
	HINTERNET hInetBgmDl = NULL;

	HANDLE dlThreads[8] = {};
	int dlStarted = 0;

	if (needAssetDl) {
		wcscpy_s(assetDl.url, assetUrl);
		wcscpy_s(assetDl.localPath, assetTmp);
		assetDl.totalBytes = (LONGLONG)assetHeadBytes;
		HANDLE h = CreateThread(NULL, 0, BonusDlWorkerProc, &assetDl, 0, NULL);
		if (h) dlThreads[dlStarted++] = h;
	}

	if (needBgmDl) {
		if (bgmUseOxz) {
			wcscpy_s(bgmOxzDl.url, bgmOxzUrl);
			wcscpy_s(bgmOxzDl.localPath, bgmOxzTmp);
			bgmOxzDl.totalBytes = (LONGLONG)bgmOxzHeadBytes;
			HANDLE h = CreateThread(NULL, 0, BonusDlWorkerProc, &bgmOxzDl, 0, NULL);
			if (h) dlThreads[dlStarted++] = h;
		} else if (nBgmWant > 0) {
			hInetBgmDl = InternetOpenW(L"oggUpdateCheck/1.0", INTERNET_OPEN_TYPE_PRECONFIG, NULL, NULL, 0);
			if (hInetBgmDl) {
				UpdateBusyInetTune(hInetBgmDl);
				ULONG maxConns = 6;
				InternetSetOptionW(hInetBgmDl, INTERNET_OPTION_MAX_CONNS_PER_SERVER, &maxConns, sizeof(maxConns));
				InternetSetOptionW(hInetBgmDl, INTERNET_OPTION_MAX_CONNS_PER_1_0_SERVER, &maxConns, sizeof(maxConns));
				DWORD dlTimeout = 20000;
				InternetSetOptionW(hInetBgmDl, INTERNET_OPTION_CONNECT_TIMEOUT, &dlTimeout, sizeof(dlTimeout));
				InternetSetOptionW(hInetBgmDl, INTERNET_OPTION_RECEIVE_TIMEOUT, &dlTimeout, sizeof(dlTimeout));
				InternetSetOptionW(hInetBgmDl, INTERNET_OPTION_SEND_TIMEOUT, &dlTimeout, sizeof(dlTimeout));

				bgmBatch.hInet = hInetBgmDl;
				bgmBatch.jobs = jobs;
				bgmBatch.nJobs = nJobs;
				bgmBatch.queueIdx = dlQueue;
				bgmBatch.nQueue = nBgmWant;
				bgmBatch.totalBytes = bgmIndTotalBytes;
				const int nBgmWorkers = (nBgmWant < 4) ? nBgmWant : 4;
				for (int w = 0; w < nBgmWorkers && dlStarted < 8; ++w) {
					HANDLE h = CreateThread(NULL, 0, TacBgmDlWorker, &bgmBatch, 0, NULL);
					if (h) dlThreads[dlStarted++] = h;
				}
			}
		}
	}

	int shownPct = 0;
	DWORD lastPaint = GetTickCount();
	for (int waitIdx = 0; waitIdx < dlStarted; ) {
		if (WaitWorkerDone(dlThreads[waitIdx])) {
			++waitIdx;
			continue;
		}
		LONGLONG doneB = 0;
		LONGLONG totB = 0;
		if (needAssetDl) {
			const LONGLONG aDone = InterlockedCompareExchange64(&assetDl.doneBytes, 0, 0);
			const LONGLONG aTot = InterlockedCompareExchange64(&assetDl.totalBytes, 0, 0);
			doneB += aDone;
			totB += (aTot > aDone) ? aTot : ((LONGLONG)assetHeadBytes > aDone ? (LONGLONG)assetHeadBytes : aDone);
		}
		if (needBgmDl) {
			if (bgmUseOxz) {
				const LONGLONG bDone = InterlockedCompareExchange64(&bgmOxzDl.doneBytes, 0, 0);
				const LONGLONG bTot = InterlockedCompareExchange64(&bgmOxzDl.totalBytes, 0, 0);
				doneB += bDone;
				totB += (bTot > bDone) ? bTot : ((LONGLONG)bgmOxzHeadBytes > bDone ? (LONGLONG)bgmOxzHeadBytes : bDone);
			} else {
				const LONGLONG bDone = InterlockedCompareExchange64(&bgmBatch.doneBytes, 0, 0);
				const LONGLONG bTot = InterlockedCompareExchange64(&bgmBatch.totalBytes, 0, 0);
				doneB += bDone;
				totB += (bTot > bDone) ? bTot : bDone;
			}
		}
		int pct = 0;
		if (totB > 0)
			pct = (int)((doneB * 100LL) / (totB > doneB ? totB : doneB));
		else if (needBgmDl && !bgmUseOxz && nBgmWant > 0)
			pct = (int)((InterlockedCompareExchange(&bgmBatch.doneFiles, 0, 0) * 100L) / nBgmWant);
		if (pct > 99) pct = 99;
		if (pct < shownPct) pct = shownPct;
		const DWORD now = GetTickCount();
		if (!IsUpdateBusyCancelled() && (pct != shownPct || (now - lastPaint) >= 120)) {
			shownPct = pct;
			lastPaint = now;
			UpdateBusyPaintLive(TacFormatBgmReceiveText(dlTitle, shownPct), shownPct);
		}
	}
	for (int w = 0; w < dlStarted; ++w)
		CloseHandle(dlThreads[w]);
	if (hInetBgmDl)
		InternetCloseHandle(hInetBgmDl);

	if (IsUpdateBusyCancelled()) {
		if (needAssetDl) DeleteFile(assetTmp);
		if (needBgmDl) {
			if (bgmUseOxz) DeleteFile(bgmOxzTmp);
			else {
				for (int k = 0; k < nBgmWant; ++k)
					DeleteFileW(jobs[dlQueue[k]].tmpPath);
			}
		}
		return false;
	}
	UpdateBusyPaintLive(TacFormatBgmReceiveText(dlTitle, 100), 100);

	// Phase 3: 単一進捗窓のまま閉じずに連続展開・配置
	if (needAssetDl) {
		bool assetOk = (assetDl.ok != 0);
		if (assetOk && !IsUpdateBusyCancelled())
			assetOk = BonusExtract7z(assetTmp, root, assetTitle);
		DeleteFile(assetTmp);
		if (IsUpdateBusyCancelled()) {
			if (needBgmDl && bgmUseOxz) DeleteFile(bgmOxzTmp);
			return false;
		}
		if (!assetOk || !BonusFileThere(key) || !BonusBinsThere(2, root)) {
			if (!haveAsset) {
				if (needBgmDl && bgmUseOxz) DeleteFile(bgmOxzTmp);
				modalGuard.Release();
				CString msg;
				msg.Format(LL14(
					L"%sを受け取れませんでした。",
					L"Could not receive %s.",
					L"Impossible de recevoir %s.",
					L"Impossibile ricevere %s.",
					L"No se pudo recibir %s.",
					L"%s를 받지 못했습니다.",
					L"未能接收%s。",
					L"تعذر استلام %s.",
					L"Не удалось получить «%s».",
					L"%s konnte nicht empfangen werden.",
					L"Não foi possível receber %s.",
					L"%s kon niet worden ontvangen.",
					L"Nie odebrano: %s.",
					L"%s alınamadı."), assetTitle);
				AfxMessageBox(msg);
				return false;
			}
		} else {
			BonusWriteUtc(utcPath, remoteAsset);
		}
	}

	if (needBgmDl) {
		if (bgmUseOxz) {
			bool oxzOk = (bgmOxzDl.ok != 0)
				&& ExtractTacBgmOxzFromFile(bgmOxzTmp, useHires, bgmDir, bgmTargetDir, bgmTitle, jobs, nJobs);
			DeleteFile(bgmOxzTmp);
			if (IsUpdateBusyCancelled())
				return false;
			if (!oxzOk && !TacBgmLocalReady(useHires)) {
				// oxz 展開失敗時は個別並列 DL で確実に補完
				if (!SyncTacticsBgmMode(useHires, true) && IsUpdateBusyCancelled())
					return false;
			}
		} else {
			PlaceDownloadedTacBgmFiles(bgmDir, hiresDir, tempPath, jobs, dlQueue, nBgmWant);
		}
	}

	bonusCheckedSlot = true;
	return true;
}

bool EnsureBonusImages(int kind)
{
	static const TCHAR* kStem[3] = { _T("oggmeiro"), _T("oggrace"), _T("oggtactics") };
	static const TCHAR* kUtc[3] = { _T("meiro.utc"), _T("race.utc"), _T("tactics.utc") };
	static const TCHAR* kKey[3] = { _T("meiro\\m_wall0.png"), _T("race\\r_forest.png"), _T("tactics\\tac_tex.bin") };
	if (kind < 0 || kind > 2) return false;

	CScopedBonusModalGuard modalGuard;
	if (!modalGuard.Acquired())
		return false;

	CString root = BonusResourceRoot();
	if (!BonusMkDir(root)) {
		modalGuard.Release();
		AfxMessageBox(LL14(
			L"画像フォルダを作れませんでした。",
			L"Could not create the image folder.",
			L"Impossible de créer le dossier d'images.",
			L"Impossibile creare la cartella delle immagini.",
			L"No se pudo crear la carpeta de imágenes.",
			L"이미지 폴더를 만들 수 없습니다.",
			L"无法创建图片文件夹。",
			L"تعذر إنشاء مجلد الصور.",
			L"Не удалось создать папку картинок.",
			L"Der Bildordner konnte nicht erstellt werden.",
			L"Não foi possível criar a pasta de imagens.",
			L"De afbeeldingenmap kon niet worden gemaakt.",
			L"Nie udało się utworzyć folderu obrazów.",
			L"Görsel klasörü oluşturulamadı."));
		return false;
	}
	CString key = root + _T("\\") + kKey[kind];
	CString utcPath = root + _T("\\") + kUtc[kind];
	const bool bins = BonusBinsThere(kind, root);
	CString urlZst = CString(_T("https://ppp.oohara.jp/download/")) + kStem[kind] + _T(".oxz");
	CString url7z = CString(_T("https://ppp.oohara.jp/download/")) + kStem[kind] + _T(".7z");
	const wchar_t* title = LL14(
		L"迷路「ワンダリングロード」のデータ",
		L"Maze \"Wandering Road\" data",
		L"données de Labyrinthe « Route Errante »",
		L"dati di Labirinto \"Strada Errante\"",
		L"datos de Laberinto \"Camino Errante\"",
		L"미로 「원더링 로드」 데이터",
		L"迷宫「漫游之路」数据",
		L"بيانات متاهة \"طريق التجوال\"",
		L"данные Лабиринта «Блуждающая дорога»",
		L"Daten für Labyrinth „Wandernder Pfad“",
		L"dados de Labirinto \"Estrada Errante\"",
		L"gegevens van Doolhof \"Dolende Weg\"",
		L"dane Labiryntu „Błądząca Droga”",
		L"Labirent \"Gezgin Yol\" verileri");
	if (kind == 1)
		title = LL14(
			L"スカイレーシング「シュリザングヴェルグ」のデータ",
			L"Sky Racing \"Shurizangvelg\" data",
			L"données de Sky Racing « Shurizangvelg »",
			L"dati di Sky Racing \"Shurizangvelg\"",
			L"datos de Sky Racing \"Shurizangvelg\"",
			L"스카이 레이싱 「슈리장그벨그」 데이터",
			L"天空竞速「修利赞格维尔格」数据",
			L"بيانات سباق السماء \"شوريزانغفيرغ\"",
			L"данные Небесных гонок «Шуризангверг»",
			L"Daten für Sky-Racing „Shurizangvelg“",
			L"dados de Sky Racing \"Shurizangvelg\"",
			L"gegevens van Sky Racing \"Shurizangvelg\"",
			L"dane Sky Racing „Shurizangvelg”",
			L"Gökyüzü Yarışı \"Shurizangvelg\" verileri");
	else if (kind == 2)
#ifdef RAIRAXX_APP
		title = LL14(
			L"タクティクス「らいらXX - シクロネーションムートス-リアダクト」のデータ",
			L"Tactics \"Raira XX - Cyclonation Mootos-Reduct\" data",
			L"données de Tactique « Raira XX - Cyclonation Mootos-Réduit »",
			L"dati di Tattica \"Raira XX - Cyclonation Mootos-Ridotto\"",
			L"datos de Tácticas \"Raira XX - Cyclonation Mootos-Reducido\"",
			L"택틱스 「라이라 XX - 사이클로네이션 무토스-리덕트」 데이터",
			L"战棋「莱拉XX - 环旋穆托斯-约化」数据",
			L"بيانات تكتيك \"رايرا XX - سيكلونيشن موتوس-ريدكت\"",
			L"данные Тактики «Райра XX - Ци클로нейшн Мутос-Редукт»",
			L"Daten für Taktik „Raira XX - Cyclonation Mootos-Redukt“",
			L"dados de Táticas \"Raira XX - Cyclonation Mootos-Reduzido\"",
			L"gegevens van Tactiek \"Raira XX - Cyclonation Mootos-Gereduceerd\"",
			L"dane Taktyki „Raira XX - Cyclonation Mootos-Redukt”",
			L"Taktik \"Raira XX - Cyclonation Mootos-İndirgenmiş\" verileri");
#else
		title = LL14(
			L"タクティクス「らいらX-シクロネーションムートス-」のデータ",
			L"Tactics \"Raira X - Cyclonation Mootos -\" data",
			L"données de Tactique « Raira X - Cyclonation Mootos - »",
			L"dati di Tattica \"Raira X - Cyclonation Mootos -\"",
			L"datos de Tácticas \"Raira X - Cyclonation Mootos -\"",
			L"택틱스 「라이라 X-사이클로네이션 무토스-」 데이터",
			L"战棋「莱拉X-环旋穆托斯-」数据",
			L"بيانات تكتيك \"رايرا X - سيكلونيشن موتوس -\"",
			L"данные Тактики «Райра X - Циклонейшн Мутоス -»",
			L"Daten für Taktik „Raira X - Cyclonation Mootos -“",
			L"dados de Táticas \"Raira X - Cyclonation Mootos -\"",
			L"gegevens van Tactiek \"Raira X - Cyclonation Mootos -\"",
			L"dane Taktyki „Raira X - Cyclonation Mootos -”",
			L"Taktik \"Raira X - Cyclonation Mootos -\" verileri");
#endif

	static bool s_bonusChecked[3] = { false, false, false };

	// タクティクスは単一進捗窓でアセット＋BGM を並列確認＆並列 DL
	if (kind == 2)
		return EnsureTacticsAssetsAndBgmParallel(modalGuard, root, key, utcPath, urlZst, url7z, title, s_bonusChecked[2]);

	const bool have = BonusFileThere(key) && bins;
	const __int64 saved = BonusReadUtc(utcPath);
	if (have && saved > 0 && s_bonusChecked[kind])
		return true;

	// オフライン即時判定
	DWORD dwFlags = 0;
	if (!InternetGetConnectedState(&dwFlags, 0)) {
		if (!have) {
			modalGuard.Release();
			AfxMessageBox(BonusNoNetworkMessage(title));
			return false;
		}
		s_bonusChecked[kind] = true;
		return true;
	}

	UpdateBusyShowBonusCheck(title);
	if (IsUpdateBusyCancelled())
		return false;

	// oxz と 7z を並列 HEAD 確認
	HttpHeadItem heads[2] = {};
	wcscpy_s(heads[0].url, urlZst);
	wcscpy_s(heads[1].url, url7z);
	HttpHeadBatchQuery(heads, 2, 2, 5000, true);
	if (IsUpdateBusyCancelled())
		return false;

	__int64 remote = 0;
	CString url = urlZst;
	const TCHAR* fetchName = _T("\\_fetch.oxz");
	if (heads[0].lastModified > 0) {
		remote = (__int64)heads[0].lastModified;
		url = urlZst;
		fetchName = _T("\\_fetch.oxz");
	} else if (heads[1].lastModified > 0) {
		remote = (__int64)heads[1].lastModified;
		url = url7z;
		fetchName = _T("\\_fetch.7z");
	}

	if (remote <= 0) {
		const bool anyReached = heads[0].reachedServer || heads[1].reachedServer;
		if (!anyReached) {
			if (!have) {
				modalGuard.Release();
				AfxMessageBox(BonusNoNetworkMessage(title));
				return false;
			}
			s_bonusChecked[kind] = true;
			return true;
		}
		if (have) {
			s_bonusChecked[kind] = true;
			return true;
		}
		modalGuard.Release();
		AfxMessageBox(BonusNoNetworkMessage(title));
		return false;
	}
	if (have && saved > 0 && remote <= saved) {
		s_bonusChecked[kind] = true;
		return true;
	}
	CString tmp = root + fetchName;
	Soft3DReleaseBonusBins();
	CString start;
	start.Format(LL14(
		L"%sを受け取っています…\n0%%",
		L"Receiving %s…\n0%%",
		L"Réception de %s…\n0%%",
		L"Ricezione di %s…\n0%%",
		L"Recibiendo %s…\n0%%",
		L"%s 받는 중…\n0%%",
		L"正在接收%s…\n0%%",
		L"جارٍ استلام %s…\n0%%",
		L"Получение «%s»…\n0%%",
		L"%s wird empfangen…\n0%%",
		L"A receber %s…\n0%%",
		L"%s ontvangen…\n0%%",
		L"Odbieranie: %s…\n0%%",
		L"%s alınıyor…\n0%%"), title);
	UpdateBusyPaintLive(start, 0);
	bool ok = BonusDownload(url, tmp, title);
	if (ok && !IsUpdateBusyCancelled())
		ok = BonusExtract7z(tmp, root, title);
	DeleteFile(tmp);
	if (IsUpdateBusyCancelled())
		return false;
	if (!ok || !BonusFileThere(key) || !BonusBinsThere(kind, root)) {
		if (have) {
			s_bonusChecked[kind] = true;
			return true;
		}
		modalGuard.Release();
		CString msg;
		msg.Format(LL14(
			L"%sを受け取れませんでした。",
			L"Could not receive %s.",
			L"Impossible de recevoir %s.",
			L"Impossibile ricevere %s.",
			L"No se pudo recibir %s.",
			L"%s를 받지 못했습니다.",
			L"未能接收%s。",
			L"تعذر استلام %s.",
			L"Не удалось получить «%s».",
			L"%s konnte nicht empfangen werden.",
			L"Não foi possível receber %s.",
			L"%s kon niet worden ontvangen.",
			L"Nie odebrano: %s.",
			L"%s alınamadı."), title);
		AfxMessageBox(msg);
		return false;
	}
	BonusWriteUtc(utcPath, remote);
	s_bonusChecked[kind] = true;
	return true;
}

void RunRairaStartupUpdateCheck()
{
#ifndef RAIRAX_APP
	return;
#else
	extern save savedata;

	DWORD dwFlags = 0;
	if (!InternetGetConnectedState(&dwFlags, 0))
		return;

	const time_t exeTime = GetExecutableModificationTimeUtc();
	if (exeTime == 0)
		return;
	if (UpdateAttemptStillFailed(exeTime))
		return;

#ifdef RAIRAXX_APP
	static const TCHAR* kUrlA = _T("https://ppp.oohara.jp/download/RairaXXexe.oxz");
	static const TCHAR* kUrlB = _T("https://ppp.oohara.jp/download/rairaXXexe.oxz");
	static const TCHAR* kExeName = _T("RairaXX.exe");
#else
	static const TCHAR* kUrlA = _T("https://ppp.oohara.jp/download/RairaXexe.oxz");
	static const TCHAR* kUrlB = _T("https://ppp.oohara.jp/download/rairaXexe.oxz");
	static const TCHAR* kExeName = _T("RairaX.exe");
#endif

	UpdateBusyShowCheck();

	HttpHeadItem heads[2] = {};
	wcscpy_s(heads[0].url, kUrlA);
	wcscpy_s(heads[1].url, kUrlB);
	HttpHeadBatchQuery(heads, 2, 2, 5000, false);

	int pick = -1;
	for (int i = 0; i < 2; ++i) {
		if (heads[i].lastModified <= 0)
			continue;
		if (heads[i].contentLength > 0 && heads[i].contentLength < UPDATE_ZIP_MIN_BYTES)
			continue;
		if (pick < 0 || heads[i].lastModified > heads[pick].lastModified)
			pick = i;
	}
	if (pick < 0 || heads[pick].lastModified <= exeTime + 120) {
		UpdateBusyClose();
		return;
	}

	const CString updateUrl(heads[pick].url);
	const time_t serverTime = heads[pick].lastModified;

	TCHAR exePath[MAX_PATH] = { 0 };
	GetModuleFileName(NULL, exePath, MAX_PATH);
	TCHAR exeDir[MAX_PATH] = { 0 };
	_tcscpy_s(exeDir, exePath);
	TCHAR* slash = _tcsrchr(exeDir, _T('\\'));
	const TCHAR* runLeaf = exePath;
	if (slash) {
		*slash = 0;
		runLeaf = slash + 1;
	}

	UpdateBusyShow(UpdateBusyDlWaitText(), 0);

	TCHAR tempPath[MAX_PATH] = { 0 };
	TCHAR oxzPath[MAX_PATH] = { 0 };
	TCHAR extractDir[MAX_PATH] = { 0 };
	TCHAR batPath[MAX_PATH] = { 0 };
	GetTempPath(MAX_PATH, tempPath);
	_stprintf_s(oxzPath, _T("%sraira_exe_update.oxz"), tempPath);
	_stprintf_s(extractDir, _T("%sraira_exe_update_extract"), tempPath);
	_stprintf_s(batPath, _T("%sraira_exe_updater.bat"), tempPath);
	CreateDirectory(extractDir, NULL);

	time_t dlTime = 0;
	if (!HttpDownloadToFile(updateUrl, oxzPath, UPDATE_ZIP_MIN_BYTES, false, &dlTime)) {
		UpdateBusyAlert(LL14(
			L"本体の更新をダウンロードできませんでした。\nネットワーク接続を確認してください。",
			L"Could not download the program update.\nPlease check your network connection.",
			L"Impossible de telecharger la mise a jour.\nVerifiez votre connexion reseau.",
			L"Impossibile scaricare l'aggiornamento.\nControlla la connessione di rete.",
			L"No se pudo descargar la actualizacion.\nCompruebe su conexion de red.",
			L"본체 업데이트를 다운로드하지 못했습니다.\n네트워크 연결을 확인하세요.",
			L"无法下载程序更新。\n请检查网络连接。",
			L"تعذر تنزيل تحديث البرنامج.\nيرجى التحقق من اتصال الشبكة.",
			L"Не удалось загрузить обновление.\nПроверьте подключение к сети.",
			L"Das Programmupdate konnte nicht geladen werden.\nBitte Netzwerkverbindung prufen.",
			L"Nao foi possivel baixar a atualizacao.\nVerifique sua conexao de rede.",
			L"Kan de programma-update niet downloaden.\nControleer uw netwerkverbinding.",
			L"Nie udalo sie pobrac aktualizacji.\nSprawdz polaczenie sieciowe.",
			L"Program guncellemesi indirilemedi.\nAg baglantisini kontrol edin."));
		return;
	}

	UpdateBusyShow(UpdateBusyExtractText(), 100);

	const TCHAR* packExe = kExeName;
	if (!ExtractZipToDir(oxzPath, extractDir, packExe, UPDATE_MAIN_EXE_MIN_BYTES)) {
		if (_tcsicmp(runLeaf, kExeName) != 0 && ExtractZipToDir(oxzPath, extractDir, runLeaf, UPDATE_MAIN_EXE_MIN_BYTES))
			packExe = runLeaf;
		else {
			DeleteFile(oxzPath);
			UpdateBusyAlert(LL14(
				L"更新ファイルを展開できませんでした。\n一時フォルダへの書き込み権限やディスク容量を確認してください。",
				L"Could not extract the update.\nCheck write permission and disk space in the temp folder.",
				L"Impossible d'extraire la mise a jour.\nVerifiez les droits et l'espace du dossier temporaire.",
				L"Impossibile estrarre l'aggiornamento.\nControlla permessi e spazio nella cartella temporanea.",
				L"No se pudo extraer la actualizacion.\nCompruebe permisos y espacio en la carpeta temporal.",
				L"업데이트 파일을 풀 수 없습니다.\n임시 폴더의 쓰기 권한과 디스크 용량을 확인하세요.",
				L"无法展开更新文件。\n请检查临时文件夹的写入权限和磁盘空间。",
				L"تعذر استخراج ملف التحديث.\nتحقق من أذونات الكتابة ومساحة القرص في المجلد المؤقت.",
				L"Не удалось распаковать обновление.\nПроверьте права записи и место во временной папке.",
				L"Das Update konnte nicht entpackt werden.\nBitte Schreibrechte und Speicherplatz im Temp-Ordner prufen.",
				L"Nao foi possivel extrair a atualizacao.\nVerifique permissao e espaco na pasta temporaria.",
				L"Kan de update niet uitpakken.\nControleer schrijfrechten en schijfruimte in de temp-map.",
				L"Nie udalo sie rozpakowac aktualizacji.\nSprawdz uprawnienia i miejsce w folderze tymczasowym.",
				L"Guncelleme acilamadi.\nGecici klasorde yazma izni ve disk alanini kontrol edin."));
			return;
		}
	}
	ExtractZipToDir(oxzPath, extractDir, TARGET_D3D_NAME, UPDATE_D3D_MIN_BYTES, true);

	CString extractedPath;
	extractedPath.Format(_T("%s\\%s"), extractDir, packExe);
	if (!IsLikelyPeExe(extractedPath, UPDATE_MAIN_EXE_MIN_BYTES)) {
		DeleteFile(oxzPath);
		DeleteFile(extractedPath);
		UpdateBusyAlert(LL14(
			L"展開した更新ファイルが不正です。\nもう一度起動して更新を試してください。",
			L"The extracted update file is invalid.\nPlease start again and retry the update.",
			L"Le fichier extrait est invalide.\nRelancez et reessayez la mise a jour.",
			L"Il file estratto non e valido.\nRiavvia e riprova l'aggiornamento.",
			L"El archivo extraido no es valido.\nVuelva a iniciar y reintente la actualizacion.",
			L"풀린 업데이트 파일이 올바르지 않습니다.\n다시 실행해 업데이트를 시도하세요.",
			L"解压后的更新文件无效。\n请重新启动后再试更新。",
			L"ملف التحديث المستخرج غير صالح.\nأعد التشغيل وحاول التحديث مرة أخرى.",
			L"Распакованный файл обновления недействителен.\nЗапустите снова и повторите обновление.",
			L"Die entpackte Update-Datei ist ungultig.\nBitte erneut starten und das Update wiederholen.",
			L"O arquivo extraido e invalido.\nInicie novamente e tente a atualizacao.",
			L"Het uitgepakte updatebestand is ongeldig.\nStart opnieuw en probeer de update opnieuw.",
			L"Rozpakowany plik aktualizacji jest nieprawidlowy.\nUruchom ponownie i sprobuj jeszcze raz.",
			L"Acilan guncelleme dosyasi gecersiz.\nYeniden baslatip guncellemeyi tekrar deneyin."));
		return;
	}

	const time_t stamp = (dlTime > 0 ? dlTime : serverTime) + 1;
	SetFileWriteTimeUtc(extractedPath, stamp);
	CString extractedD3d;
	extractedD3d.Format(_T("%s\\%s"), extractDir, TARGET_D3D_NAME);
	if (GetFileAttributes(extractedD3d) != INVALID_FILE_ATTRIBUTES)
		SetFileWriteTimeUtc(extractedD3d, stamp);

	CFile bat;
	if (!bat.Open(batPath, CFile::modeCreate | CFile::modeWrite | CFile::shareExclusive)) {
		UpdateBusyAlert(LL14(
			L"更新用スクリプトの作成に失敗しました。\n一時フォルダへの書き込み権限を確認してください。",
			L"Failed to create the update script.\nCheck write permission in the temp folder.",
			L"Echec de la creation du script de mise a jour.\nVerifiez les droits du dossier temporaire.",
			L"Creazione dello script di aggiornamento non riuscita.\nControlla i permessi della cartella temporanea.",
			L"No se pudo crear el script de actualizacion.\nCompruebe permisos de la carpeta temporal.",
			L"업데이트 스크립트 작성에 실패했습니다.\n임시 폴더 쓰기 권한을 확인하세요.",
			L"无法创建更新脚本。\n请检查临时文件夹的写入权限。",
			L"فشل إنشاء برنامج التحديث.\nيرجى التحقق من أذونات المجلد المؤقت.",
			L"Не удалось создать скрипт обновления.\nПроверьте права записи во временной папке.",
			L"Update-Skript konnte nicht erstellt werden.\nBitte Schreibrechte im Temp-Ordner prufen.",
			L"Falha ao criar o script de atualizacao.\nVerifique a permissao na pasta temporaria.",
			L"Kan updatescript niet maken.\nControleer schrijfrechten in de temp-map.",
			L"Nie udalo sie utworzyc skryptu aktualizacji.\nSprawdz uprawnienia folderu tymczasowego.",
			L"Guncelleme betigi olusturulamadi.\nGecici klasor yazma iznini kontrol edin."));
		return;
	}

	CStringA extractDirA(extractDir);
	CStringA packExeA(packExe);
	CStringA exePathA(exePath);
	CStringA exeDirA(exeDir);
	CStringA runLeafA(runLeaf);
	CStringA d3dA(TARGET_D3D_NAME);
	CStringA d3dPathA(exeDir);
	d3dPathA += "\\";
	d3dPathA += d3dA;

	CStringA cmdArgsA;
	{
		CWinApp* pApp = AfxGetApp();
		if (pApp && pApp->m_lpCmdLine && pApp->m_lpCmdLine[0])
			cmdArgsA = CStringA(pApp->m_lpCmdLine);
		cmdArgsA.Trim();
		cmdArgsA.Replace("%", "%%");
	}

	CStringA batContentA;
	batContentA.Format(
		"@echo off\r\n"
		"setlocal\r\n"
		"if \"%%~1\"==\"worker\" goto worker\r\n"
		"taskkill /IM %s /F >nul 2>&1\r\n"
		"ping -n 4 127.0.0.1 >nul\r\n"
		"taskkill /IM %s /F >nul 2>&1\r\n"
		"set \"PROBE=%s\\raira_upd_probe.tmp\"\r\n"
		"type nul > \"%%PROBE%%\" 2>nul\r\n"
		"if exist \"%%PROBE%%\" (\r\n"
		"  del \"%%PROBE%%\" >nul 2>&1\r\n"
		"  call :worker\r\n"
		") else (\r\n"
		"  powershell -NoProfile -Command \"Start-Process -FilePath '%%~f0' -ArgumentList 'worker' -Verb RunAs -Wait\" >nul 2>&1\r\n"
		")\r\n"
		"cd /d \"%s\"\r\n"
		"start \"\" \"%s\" %s\r\n"
		"del \"%%~f0\"\r\n"
		"goto :eof\r\n"
		":worker\r\n"
		"set RETRY=0\r\n"
		":wait\r\n"
		"ping -n 4 127.0.0.1 >nul\r\n"
		"taskkill /IM %s /F >nul 2>&1\r\n"
		"copy /y \"%s\\%s\" \"%s\" >nul 2>&1\r\n"
		"if errorlevel 1 goto retry\r\n"
		"if exist \"%s\\%s\" copy /y \"%s\\%s\" \"%s\" >nul 2>&1\r\n"
		"goto :eof\r\n"
		":retry\r\n"
		"set /a RETRY+=1\r\n"
		"if %%RETRY%% geq 20 goto :eof\r\n"
		"goto wait\r\n",
		(LPCSTR)runLeafA,
		(LPCSTR)runLeafA,
		(LPCSTR)exeDirA,
		(LPCSTR)exeDirA,
		(LPCSTR)exePathA,
		(LPCSTR)cmdArgsA,
		(LPCSTR)runLeafA,
		(LPCSTR)extractDirA, (LPCSTR)packExeA, (LPCSTR)exePathA,
		(LPCSTR)extractDirA, (LPCSTR)d3dA, (LPCSTR)extractDirA, (LPCSTR)d3dA, (LPCSTR)d3dPathA);

	bat.Write(batContentA, batContentA.GetLength());
	bat.Close();

	savedata.updateAttemptExeTime = (__int64)exeTime;
	MpPersistSavedataQuick();

	UpdateBusyShow(UpdateBusyRestartText(), 100);
	const HINSTANCE hShell = ShellExecute(NULL, _T("open"), batPath, NULL, tempPath, SW_HIDE);
	if ((INT_PTR)hShell <= 32) {
		savedata.updateAttemptExeTime = 0;
		MpPersistSavedataQuick();
		UpdateBusyAlert(LL14(
			L"更新用スクリプトの起動に失敗しました。",
			L"Failed to start the update script.",
			L"Echec du demarrage du script de mise a jour.",
			L"Avvio dello script di aggiornamento non riuscito.",
			L"No se pudo iniciar el script de actualizacion.",
			L"업데이트 스크립트를 시작하지 못했습니다.",
			L"无法启动更新脚本。",
			L"فشل تشغيل برنامج التحديث.",
			L"Не удалось запустить скрипт обновления.",
			L"Update-Skript konnte nicht gestartet werden.",
			L"Falha ao iniciar o script de atualizacao.",
			L"Kan updatescript niet starten.",
			L"Nie udalo sie uruchomic skryptu aktualizacji.",
			L"Guncelleme betigi baslatilamadi."));
		return;
	}

	DatArc_Shutdown();
	exit(0);
#endif
}
