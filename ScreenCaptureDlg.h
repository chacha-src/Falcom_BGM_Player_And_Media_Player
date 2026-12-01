#pragma once
#include "afxwin.h"
#include "CCustomControl.h"
#include "resource.h"

class CScreenCaptureDlg;

// プレビュー上で選択・移動・四隅リサイズ (XSplit風簡易)
// DDX で直接アタッチする (二重 Subclass 禁止 — 起動クラッシュ防止)
// 不透明パネル: アクリル下でも BufferedPaint+Opaque。SetAeroMode は Invalidate のみ。
class CScPreviewCtrl : public CStatic
{
	DECLARE_DYNAMIC(CScPreviewCtrl)
public:
	CScPreviewCtrl();
	virtual ~CScPreviewCtrl();
	void SetOwner(CScreenCaptureDlg* owner) { m_owner = owner; }
	void SetAeroMode(BOOL b) { m_bAeroMode = b; if (GetSafeHwnd()) Invalidate(FALSE); }
	void PaintToDC(CDC& dc);

protected:
	CScreenCaptureDlg* m_owner;
	BOOL m_bAeroMode;
	DECLARE_MESSAGE_MAP()
	afx_msg void OnPaint();
	afx_msg BOOL OnEraseBkgnd(CDC* pDC);
	afx_msg LRESULT OnPrintClient(WPARAM wParam, LPARAM lParam);
	afx_msg void OnLButtonDown(UINT nFlags, CPoint point);
	afx_msg void OnLButtonUp(UINT nFlags, CPoint point);
	afx_msg void OnRButtonUp(UINT nFlags, CPoint point);
	afx_msg void OnMouseMove(UINT nFlags, CPoint point);
	afx_msg BOOL OnSetCursor(CWnd* pWnd, UINT nHitTest, UINT message);
	afx_msg void OnCaptureChanged(CWnd* pWnd);
};

// エフェクト線形配線 (IN→最大8スロット→OUT) + パレットからドラッグ
// 不透明オーナー描画。アクリル時も自前バッファでちらつきなし。
class CScFxWireCtrl : public CStatic
{
	DECLARE_DYNAMIC(CScFxWireCtrl)
public:
	CScFxWireCtrl();
	virtual ~CScFxWireCtrl();
	void SetOwner(CScreenCaptureDlg* owner) { m_owner = owner; }
	void SetAeroMode(BOOL b) { m_bAeroMode = b; if (GetSafeHwnd()) Invalidate(FALSE); }
	void SetChain(const int* fx, int n, const BYTE str[][8] = NULL);
	void GetChain(int* fxOut, int* nOut, BYTE strOut[][8] = NULL) const;
	void PaintToDC(CDC& dc);

protected:
	CScreenCaptureDlg* m_owner;
	BOOL m_bAeroMode;
	int m_slots[8];
	BYTE m_str[8][8]; // S1..S8 per slot (0..8)
	int m_slotN;
	BOOL m_dragging;
	int m_dragFx;      // パレットから: SC_FX_* / スロットから: 負でスロットindex+1
	int m_dragFromSlot; // >=0 ならスロットドラッグ
	CPoint m_dragPt;
	int m_hoverFx;      // パレットホバー SC_FX_* / 0
	int m_hoverSlot;    // スロットホバー / -1
	BOOL m_trackLeave;
	DECLARE_MESSAGE_MAP()
	afx_msg void OnPaint();
	afx_msg BOOL OnEraseBkgnd(CDC* pDC);
	afx_msg LRESULT OnPrintClient(WPARAM wParam, LPARAM lParam);
	afx_msg void OnLButtonDown(UINT nFlags, CPoint point);
	afx_msg void OnLButtonUp(UINT nFlags, CPoint point);
	afx_msg void OnRButtonUp(UINT nFlags, CPoint point);
	afx_msg void OnMouseMove(UINT nFlags, CPoint point);
	afx_msg void OnMouseLeave();
	int HitPalette(CPoint pt) const;
	int HitSlot(CPoint pt) const;
	void NotifyChanged();
	void UpdateHover(CPoint pt);
	CRect SlotRect(int i) const;
	CRect PaletteRect(int fx) const;
	static void OnStrSlider(void* ctx, int v);
};

// 画面キャプチャ → MP4 (H.264 + AAC)
class CScreenCaptureDlg : public CCustomBlurDialogBase
{
	DECLARE_DYNAMIC(CScreenCaptureDlg)
	friend class CScPreviewCtrl;
	friend class CScFxWireCtrl;

public:
	CScreenCaptureDlg(CWnd* pParent = NULL);
	virtual ~CScreenCaptureDlg();
	enum { IDD = IDD_SCREENCAPTURE };

	// savedata.cap_* を UI に反映（ゲーム録画プリセット等）。録画中は無視。
	void ApplySavedataToUi(BOOL gameGuide);

	enum { SC_LAYER_MAX = 16, SC_AVAIL_MAX = 128, SC_MON_MAX = 16 };
	enum { SC_MODE_PRIMARY = 0, SC_MODE_VIRTUAL = 1, SC_MODE_WINDOWS = 2, SC_MODE_MONITOR = 3 };
	enum {
		SC_HIT_NONE = 0, SC_HIT_BODY = 1,
		SC_HIT_TL = 2, SC_HIT_TR = 3, SC_HIT_BL = 4, SC_HIT_BR = 5
	};

	struct Layer {
		HWND hwnd;
		int x, y, w, h;
		int srcX, srcY, srcW, srcH; // ウィンドウ内切り出し(srcW/H<=0で全体)
		TCHAR title[128];
		BOOL isMp;   // MP画面レイヤ
		BOOL hidden; // プレビュー/録画の映像から除外(音はシステム音側で可)
		BOOL clientOnly; // キャプションと枠を除きクライアントだけ
	};

	struct ComposeSnap {
		int mode;
		int canvasW;
		int canvasH;
		int layerCnt;
		Layer layers[SC_LAYER_MAX];
		BOOL includeMp;
		BOOL mpHidden;
		HWND mpHwnd;
		int mpX, mpY, mpW, mpH;
		int mpSrcX, mpSrcY, mpSrcW, mpSrcH;
		HWND excludeHwnd; // キャプチャダイアログ自身（合成から除外）
		int monL, monT, monR, monB; // 特定モニタ矩形（mode=PRIMARY/MONITOR）
		HMONITOR monHandle;
		int fxN;
		int fx[8]; // SC_FX_* chain (max SC_FX_CHAIN_MAX)
		BYTE fxStr[8][8]; // S1..S8 (0..8)
		float fxTime;
		BOOL showCursor; // マウスカーソルを載せる
	};

protected:
	virtual void DoDataExchange(CDataExchange* pDX);
	virtual BOOL PreTranslateMessage(MSG* pMsg);
	virtual void PostNcDestroy();
	void CloseModeless();
	DECLARE_MESSAGE_MAP()

	void PersistUiToSavedata();
	void RefreshOpaqueUi();
	CString NormalizeOutPath(const CString& pathIn) const;
	void SetRecordingUi(BOOL recording);
	void UpdateElapsedUi();
	void PaintMetersFromPeaks();
	void StartPeakMonitor();
	void StopPeakMonitor();
	BOOL StartRecording();
	void StopRecording();
	static UINT __stdcall PeakMonitorThread(void* p);
	void UpdatePreview(BOOL forceCompose = FALSE);
	void PaintPreview(CDC& dc, const CRect& client);
	void RefreshComposeCache();
	BOOL GetPreviewMap(CRect& imageRect, float& scale, int& canvasW, int& canvasH) const;
	BOOL PreviewToCanvas(CPoint ptClient, int& cx, int& cy) const;
	CRect CanvasToPreview(int x, int y, int w, int h) const;
	int HitTestPreview(CPoint ptClient, int* outHandle) const;
	void BeginPreviewDrag(int layer, int handle, CPoint ptClient);
	void UpdatePreviewDrag(CPoint ptClient);
	void EndPreviewDrag();
	void DrawPreviewHud(CDC& dc, const CRect& imageRect, float scale, int canvasW, int canvasH);
	void RefreshAvailList();
	void RefreshLayerList();
	void SyncGeoEditsFromSel();
	void ApplyGeoEditsToSel();
	void EnableComposeUi(BOOL enable);
	void ResolveCanvasSize(int& outW, int& outH) const;
	void FitLayerIntoCanvas(Layer& L, int cw, int ch) const;
	void ClampLayerToCanvas(Layer& L, int cw, int ch) const;
	void FitAllLayersIntoCanvas();
	void ClampAllLayersToCanvas();
	void BuildComposeSnap(ComposeSnap& out) const;
	void AddLayerHwnd(HWND hwnd, BOOL isMp = FALSE);
	void SyncMpLayerFromCheck();
	void EnsureMpDefaultRect(Layer& L) const;
	HWND FindMediaPlayerHwnd() const;
	CString DefaultCaptureOutPath() const;
	CString RefreshCaptureOutPathTimestamp(const CString& pathIn) const;
	void TileLayers();
	void FitSelected(int scalePercent);
	void ToggleLayerHidden(int layerIdx);
	void ApplyPreviewTimer();
	int CurrentPreviewFps() const;
	void RefreshModeCombo();
	int ModeComboToSavedMode(int comboSel, int& outMonIdx) const;
	int SavedModeToComboSel(int mode, int monIdx) const;
	BOOL ResolveSelectedMonitorRect(int monIdx, RECT& outRc, HMONITOR* outMon) const;
	static UINT __stdcall CaptureThread(void* p);

	void SyncFxComboFromChain();
	void ApplyFxComboToChain();
	void OnFxWireChanged();
	void GetFxChain(int* fxOut, int* nOut, BYTE strOut[][8] = NULL) const;
	void FillFxPresetCombo();
	CString FxPresetDefaultName(int idx) const;
	void PersistFxPresetsToSavedata();
	void ApplyFxPreset(int idx);
	void SaveFxPreset(int idx);
	void LayoutHelpBtn();
	void ShowHelpSheet();
	void FitToWorkArea();
	static void ShiftChildrenBelow(CWnd* dlg, int yThresholdClient, int dy);

public:
	int FxParamCount(int fx) const;
	CString FxParamName(int fx, int si) const;
	CString FxName(int fx) const;
	CString FxDesc(int fx) const;
	BOOL IsWindowComposeMode() const;
	virtual BOOL OnInitDialog();
	afx_msg void OnBnClickedBrowse();
	afx_msg void OnBnClickedStart();
	afx_msg void OnBnClickedClose();
	afx_msg void OnBnClickedHelp();
	afx_msg void OnBnClickedRefresh();
	afx_msg void OnBnClickedAdd();
	afx_msg void OnBnClickedRemove();
	afx_msg void OnBnClickedZUp();
	afx_msg void OnBnClickedZDown();
	afx_msg void OnBnClickedPick();
	afx_msg void OnBnClickedApplyGeo();
	afx_msg void OnBnClickedFit();
	afx_msg void OnBnClickedScale50();
	afx_msg void OnBnClickedScale100();
	afx_msg void OnBnClickedTile();
	afx_msg void OnBnClickedIncludeMp();
	afx_msg void OnBnClickedShowCursor();
	afx_msg void OnBnClickedMic();
	afx_msg void OnBnClickedVcApply();
	afx_msg void OnBnClickedVcOpen();
	afx_msg void OnBnClickedLive();
	afx_msg void OnBnClickedLiveCfg();
	afx_msg void OnCbnSelchangeMicDev();
	afx_msg void OnMicDevRefresh();
	afx_msg void OnCbnSelchangeLoopDev();
	afx_msg void OnCbnSelchangeMode();
	afx_msg void OnCbnSelchangeCanvas();
	afx_msg void OnCbnSelchangeFps();
	afx_msg void OnCbnSelchangeEffect();
	afx_msg void OnBnClickedFxPreLoad();
	afx_msg void OnBnClickedFxPreSave();
	afx_msg void OnCbnSelchangeFxPre();
	afx_msg void OnBnClickedCropFull();
	afx_msg void OnBnClickedClientOnly();
	afx_msg void OnBnClickedRegion();
	afx_msg void OnLbnSelchangeLayer();
	afx_msg void OnLButtonDown(UINT nFlags, CPoint point);
	afx_msg void OnTimer(UINT_PTR nIDEvent);
	afx_msg void OnSize(UINT nType, int cx, int cy);
	afx_msg LRESULT OnDpiChanged(WPARAM wParam, LPARAM lParam);
	afx_msg void OnDestroy();
	virtual void OnCancel();
	virtual void OnOK();

	void SyncLiveUiEnable();
	void PersistLiveFieldsFromUi();
	void ApplyLiveFieldsToUi();
	BOOL PrepareYouTubeLiveBeforeStart(CString& errOut);
	void FinishYouTubeLiveAfterStop();
	void TryYouTubeGoLiveTransition();
	BOOL ResolveFfmpegPath(TCHAR* outPath, int outCch) const;
	BOOL EnsureFfmpegAvailable(BOOL promptIfMissing);

	CScPreviewCtrl m_preview;
	CScFxWireCtrl m_fxWire;
	CCustomStatic m_fxPreLabel;
	CCustomComboBox m_fxPre;
	CCustomStandardButton m_fxPreLoad;
	CCustomStandardButton m_fxPreSave;
	CCustomStandardButton m_help;
	CCustomStatic m_modeLabel;
	CCustomComboBox m_mode;
	CCustomStatic m_canvasLabel;
	CCustomComboBox m_canvas;
	CCustomStatic m_fpsLabel;
	CCustomComboBox m_fps;
	CCustomStatic m_effectLabel;
	CCustomComboBox m_effect;
	CCustomCheckBox m_audio;
	CCustomCheckBox m_mic;
	CCustomStatic m_micDevLabel;
	CCustomComboBox m_micDev;
	CCustomStandardButton m_micDevRefresh;
	CCustomStatic m_loopDevLabel;
	CCustomComboBox m_loopDev;
	CCustomCheckBox m_includeMp;
	CCustomCheckBox m_showCursor;
	CCustomCheckBox m_clientOnly;
	CCustomStandardButton m_regionBtn;
	CCustomCheckBox m_vcApply;
	CCustomStandardButton m_vcOpen;
	CCustomCheckBox m_live;
	CCustomStandardButton m_liveCfg;
	CCustomStandardButton m_pick;
	CCustomStandardButton m_refresh;
	CCustomStatic m_availLabel;
	CCustomListBox m_avail;
	CCustomStatic m_layerLabel;
	CCustomListBox m_layer;
	CCustomStandardButton m_add;
	CCustomStandardButton m_remove;
	CCustomStandardButton m_zUp;
	CCustomStandardButton m_zDown;
	CCustomStatic m_geoLabel;
	CCustomEdit m_editX;
	CCustomEdit m_editY;
	CCustomEdit m_editW;
	CCustomEdit m_editH;
	CCustomStatic m_cropLabel;
	CCustomEdit m_editSX;
	CCustomEdit m_editSY;
	CCustomEdit m_editSW;
	CCustomEdit m_editSH;
	CCustomStandardButton m_cropFull;
	CCustomStandardButton m_applyGeo;
	CCustomStandardButton m_fit;
	CCustomStandardButton m_scale50;
	CCustomStandardButton m_scale100;
	CCustomStandardButton m_tile;
	CCustomStatic m_pathLabel;
	CCustomEdit m_path;
	CCustomStandardButton m_browse;
	CCustomStandardButton m_start;
	CCustomStandardButton m_close;
	CCustomStatic m_status;
	CCustomStatic m_time;
	CToolTipCtrl m_tooltip;

	enum { SC_TIMER_UI = 81, SC_TIMER_PREV = 82 };

	HWND m_availHwnd[SC_AVAIL_MAX];
	int m_availCnt;
	Layer m_layers[SC_LAYER_MAX];
	int m_layerCnt;
	HMONITOR m_monHandles[SC_MON_MAX];
	int m_monCnt;
	int m_modeComboMap[SC_MON_MAX + 8]; // combo index → saved mode (or MONITOR marker)
	int m_modeComboMonIdx[SC_MON_MAX + 8];
	int m_modeComboCnt;

	ComposeSnap m_recSnap;
	CRITICAL_SECTION m_snapCs;
	BOOL m_snapCsInit;

	HBITMAP m_cacheBmp;
	int m_cacheW;
	int m_cacheH;
	HDC m_cacheDc;
	HGDIOBJ m_cacheOld;
	BYTE* m_cacheBits;

	int m_dragHandle;
	int m_dragLayer;
	BOOL m_dragging;
	int m_dragStartCx, m_dragStartCy;
	int m_dragOrigX, m_dragOrigY, m_dragOrigW, m_dragOrigH;
	int m_hoverHandle;
	int m_hoverLayer;

	volatile LONG m_stop;
	volatile LONG m_run;
	volatile LONG m_encodeGdi; // 録画中は WGC を使わず GDI で合成
	volatile LONG m_lastHr;
	volatile LONG m_lastStage; // 3=writer 4=video 40=AddStream 41=SetInput 5=audio 6=begin 7=write
	volatile LONG m_frameCnt;
	volatile LONG m_encFpsX10;   // 直近の録画(エンコード投入) FPS ×10
	volatile LONG m_prevFpsX10;  // 直近のプレビュー合成 FPS ×10
	DWORD m_prevFpsWinTick;
	int m_prevFpsWinCnt;
	HANDLE m_thread;
	HANDLE m_peakThread;
	volatile LONG m_peakStop;
	volatile LONG m_peakRun;
	BOOL m_uiLocked;
	BOOL m_stopping;
	BOOL m_everStarted;
	BOOL m_picking;
	BOOL m_regionActive;
	RECT m_regionRc;
	CString m_outPath;
	BOOL m_withAudio;
	BOOL m_withMic;
	BOOL m_liveMode;
	BOOL m_ytLiveTransitionDone;
	BOOL m_ytTestingRequested; // testing 遷移を一度投げた
	volatile LONG m_ytLivePhase; // 0=なし 1=RTMP待ち 2=遷移中 3=ライブ 4=遷移失敗 5=枠なし 6=ffmpeg死
	volatile LONG m_ytGoLiveRequest; // キャプチャ→ワーカ: ライブ遷移ポーリング要求
	DWORD m_ytGoLiveLastTick; // 前回キック時刻
	HANDLE m_ytGoLiveThread; // YouTube API は UI を止めない専用スレッド
	TCHAR m_ytStreamStatus[96]; // streamStatus / lifeCycle / api err
	int m_liveService;
	int m_fpsVal;
	DWORD m_startTick;

	volatile LONG m_peakMic;
	volatile LONG m_peakSys;
	volatile LONG m_peakMix;
	CCustomStatic m_meterMicL;
	CCustomStatic m_meterSysL;
	CCustomStatic m_meterMixL;
	CCustomLevelMeter m_meterMic;
	CCustomLevelMeter m_meterSys;
	CCustomLevelMeter m_meterMix;
};

extern CScreenCaptureDlg* g_screenCaptureDlg;

/* 再生中の VSYNC 洪水で WM_TIMER が飢える。プレビュー更新用の HWND。無ければ NULL。 */
HWND ScLivePreviewHwnd();

void OpenScreenCaptureModeless(CWnd* parent);
void CloseScreenCaptureIfOpen();
// 開いていれば savedata を UI へ同期。未開なら何もしない。
void ScreenCaptureApplySavedataToUi(BOOL gameGuide);
